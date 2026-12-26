/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

// Code Modification - Ray Tracing Memory //////////////////////////////////////////////////////////////
// Compaction of the static BLASes. The driver has to size a BLAS for the worst case before it is built;
// what it needs is known afterwards. Remade levels hold millions of triangles, so on a card with 6 GB the
// difference decides if the textures still fit.
//
// A structure goes through three steps, a few frames apart, because the size comes back from the GPU:
//   1. built as before, with AllowCompaction; the same pass asks for the compacted size
//   2. when the frame slot comes round again its fence was waited for, so the size can be read without a stall;
//      a structure of that size is made inside a shared buffer and the pass copies into it
//   3. from that view on the instances use the copy; the large one is let go once no frame in flight uses it
// The copies share 16 MB buffers: a small BLAS with a buffer of its own takes a whole page (64 KB or more).
//
// NVRHI only offers compaction together with RTXMU, which we don't build, so this uses the Vulkan calls.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
#include <nvrhi/vulkan.h>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkBlasCompact( "r_vkBlasCompact", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: shrink the ray tracing structures of level geometry and props after they are built, which "
	"saves video memory; 0 = keep them as built (for structures built from then on)" );

static const uint32_t	COMPACT_QUERIES = 2048;				// sizes asked for per frame
static const uint32_t	COMPACT_COPIES = 512;				// copies per frame, a level start is spread over a few
static const uint64_t	COMPACT_CHUNK = 16 * 1024 * 1024;
static const uint64_t	COMPACT_ALIGN = 256;				// VkAccelerationStructureCreateInfoKHR::offset

typedef struct {
	nvrhi::BufferHandle				buffer;
	uint64_t						size;
	std::map<uint64_t, uint64_t>	free;		// offset -> size
} compactChunk_t;

typedef struct {
	compactChunk_t *				chunk;
	uint64_t						offset;
	uint64_t						size;
} compactRange_t;

typedef struct {
	int								key;
	nvrhi::rt::AccelStructHandle	as;
} compactItem_t;

typedef struct {
	nvrhi::rt::AccelStructHandle	from;
	nvrhi::rt::AccelStructHandle	to;
	uint64_t						size;
} compactCopy_t;

typedef struct {
	uint64_t						serial;		// last frame that may use it
	nvrhi::rt::AccelStructHandle	as;
	compactRange_t					range;
} compactRetired_t;

typedef struct {
	vk::QueryPool					pool;
	uint64_t						serial;		// frame the queries belong to
	std::vector<compactItem_t>		asked;		// query index -> structure
} compactSlot_t;

typedef struct {
	compactRange_t					range;
	nvrhi::rt::AccelStructHandle	as;
} compactLive_t;

typedef struct {
	std::vector<std::unique_ptr<compactChunk_t> >	chunks;
	std::unordered_map<int, compactLive_t>			live;		// geometry slot -> its compacted structure
	std::vector<compactRetired_t>					retired;
	std::vector<compactItem_t>						waiting;	// built, size not asked for yet
	std::vector<std::pair<compactItem_t, uint64_t> >	sized;		// size known, not copied yet
	compactSlot_t									slots[VK_MAX_FRAMES];

	// this view, read by the thread that records the pass
	std::vector<compactCopy_t>						copies;
	uint32_t										firstQuery;
	uint32_t										numQueries;
	uint32_t										frameCopies;
	uint64_t										copySerial;

	uint64_t										bytesBefore, bytesAfter;
	int												numCompacted;
} compactState_t;

static compactState_t vkCompact;

static vk::Device CompactDevice( void ) {
	return vk::Device( (VkDevice)vkr.device->getNativeObject( nvrhi::ObjectTypes::VK_Device ) );
}

static vk::AccelerationStructureKHR CompactNative( nvrhi::rt::IAccelStruct *as ) {
	return vk::AccelerationStructureKHR( (VkAccelerationStructureKHR)as->getNativeObject( nvrhi::ObjectTypes::VK_AccelerationStructureKHR ) );
}

bool VK_BlasCompact_Enabled( void ) {
	return r_vkBlasCompact.GetBool();
}

/*
====================
AllocateRange

first fit; the structures of a level are made in one go and freed in one go, so the buffers don't fragment much
====================
*/
static bool AllocateRange( uint64_t size, compactRange_t &range ) {
	size = ( size + COMPACT_ALIGN - 1 ) & ~( COMPACT_ALIGN - 1 );
	for ( size_t i = 0; i < vkCompact.chunks.size(); i++ ) {
		compactChunk_t *chunk = vkCompact.chunks[i].get();
		for ( std::map<uint64_t, uint64_t>::iterator it = chunk->free.begin(); it != chunk->free.end(); ++it ) {
			if ( it->second < size ) {
				continue;
			}
			range.chunk = chunk;
			range.offset = it->first;
			range.size = size;
			const uint64_t rest = it->second - size;
			chunk->free.erase( it );
			if ( rest ) {
				chunk->free[range.offset + size] = rest;
			}
			return true;
		}
	}
	std::unique_ptr<compactChunk_t> chunk( new compactChunk_t );
	chunk->size = Max( COMPACT_CHUNK, size );
	nvrhi::BufferDesc desc;
	desc.byteSize = chunk->size;
	desc.debugName = "compacted BLASes";
	desc.isAccelStructStorage = true;
	desc.initialState = nvrhi::ResourceStates::AccelStructBuildBlas;
	desc.keepInitialState = true;
	chunk->buffer = vkr.device->createBuffer( desc );
	if ( !chunk->buffer ) {
		return false;
	}
	range.chunk = chunk.get();
	range.offset = 0;
	range.size = size;
	if ( chunk->size > size ) {
		chunk->free[size] = chunk->size - size;
	}
	vkCompact.chunks.push_back( std::move( chunk ) );
	return true;
}

static void FreeRange( const compactRange_t &range ) {
	std::map<uint64_t, uint64_t> &holes = range.chunk->free;
	std::map<uint64_t, uint64_t>::iterator it = holes.insert( std::make_pair( range.offset, range.size ) ).first;
	std::map<uint64_t, uint64_t>::iterator next = it;
	++next;
	if ( next != holes.end() && it->first + it->second == next->first ) {
		it->second += next->second;
		holes.erase( next );
	}
	if ( it != holes.begin() ) {
		std::map<uint64_t, uint64_t>::iterator last = it;
		--last;
		if ( last->first + last->second == it->first ) {
			last->second += it->second;
			holes.erase( it );
		}
	}
	// an empty buffer goes back to the card: the next level may need the memory for something else
	if ( holes.size() == 1 && holes.begin()->second == range.chunk->size ) {
		for ( size_t i = 0; i < vkCompact.chunks.size(); i++ ) {
			if ( vkCompact.chunks[i].get() == range.chunk ) {
				vkCompact.chunks.erase( vkCompact.chunks.begin() + i );
				break;
			}
		}
	}
}

static void Retire( nvrhi::rt::IAccelStruct *as, const compactRange_t *range ) {
	compactRetired_t r;
	r.serial = vkr.frameSerial;
	r.as = as;
	if ( range ) {
		r.range = *range;
	} else {
		r.range.chunk = NULL;
		r.range.offset = r.range.size = 0;
	}
	vkCompact.retired.push_back( r );
}

/*
====================
VK_BlasCompact_Free

the geometry slot was freed: its place in the shared buffer can be used again when no frame in flight reads it
====================
*/
void VK_BlasCompact_Free( int key ) {
	std::unordered_map<int, compactLive_t>::iterator it = vkCompact.live.find( key );
	if ( it != vkCompact.live.end() ) {
		Retire( it->second.as, &it->second.range );
		vkCompact.live.erase( it );
	}
}

// Code Modification - Opacity Micromaps: a structure that is replaced while frames in flight still use it
void VK_BlasCompact_Keep( nvrhi::rt::IAccelStruct *as ) {
	Retire( as, NULL );
}
// End of Code Modification - Opacity Micromaps

void VK_BlasCompact_Add( int key, nvrhi::rt::IAccelStruct *as ) {
	compactItem_t item;
	item.key = key;
	item.as = as;
	vkCompact.waiting.push_back( item );
}

void VK_BlasCompact_Shutdown( void ) {
	// the caller waited for the device
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		if ( vkCompact.slots[i].pool ) {
			CompactDevice().destroyQueryPool( vkCompact.slots[i].pool );
		}
	}
	vkCompact = compactState_t();
}

/*
====================
VK_BlasCompact_BeginView

reads the sizes the frame slot asked for the last time it was used and sets up the copies of this view
====================
*/
void VK_BlasCompact_BeginView( void ) {
	vkCompact.copies.clear();
	vkCompact.numQueries = 0;

	if ( vkCompact.copySerial != vkr.frameSerial ) {
		vkCompact.copySerial = vkr.frameSerial;
		vkCompact.frameCopies = 0;
		size_t kept = 0;
		for ( size_t i = 0; i < vkCompact.retired.size(); i++ ) {
			// one frame more than the fence says: the async queue's passes of that frame are done by then too
			if ( vkCompact.retired[i].serial + VK_MAX_FRAMES < vkr.frameSerial ) {
				vkCompact.retired[i].as = nullptr;		// before its memory can go
				if ( vkCompact.retired[i].range.chunk ) {
					FreeRange( vkCompact.retired[i].range );
				}
			} else {
				if ( kept != i ) {
					vkCompact.retired[kept] = vkCompact.retired[i];
				}
				kept++;
			}
		}
		vkCompact.retired.resize( kept );
	}

	compactSlot_t &slot = vkCompact.slots[vkr.frameIndex];
	if ( slot.serial != vkr.frameSerial ) {
		if ( !slot.asked.empty() ) {
			std::vector<uint64_t> sizes( slot.asked.size() );
			const vk::Result res = CompactDevice().getQueryPoolResults( slot.pool, 0, (uint32_t)sizes.size(),
				sizes.size() * sizeof( uint64_t ), sizes.data(), sizeof( uint64_t ), vk::QueryResultFlagBits::e64 );
			if ( res == vk::Result::eSuccess ) {
				for ( size_t i = 0; i < sizes.size(); i++ ) {
					vkCompact.sized.push_back( std::make_pair( slot.asked[i], sizes[i] ) );
				}
			}
			slot.asked.clear();
		}
		slot.serial = vkr.frameSerial;
	}

	size_t done = 0;
	for ( ; done < vkCompact.sized.size() && vkCompact.frameCopies < COMPACT_COPIES; done++ ) {
		const compactItem_t &item = vkCompact.sized[done].first;
		const uint64_t size = vkCompact.sized[done].second;
		if ( !size || !VK_RT_ReplaceStaticBlas( item.key, item.as, NULL ) ) {
			continue;		// freed in the meantime
		}
		compactLive_t live;
		if ( !AllocateRange( size, live.range ) ) {
			continue;		// out of memory: the structure stays as it is
		}
		nvrhi::rt::AccelStructDesc desc;
		desc.setDebugName( "compacted BLAS" );
		desc.storageBuffer = live.range.chunk->buffer;
		desc.storageOffset = live.range.offset;
		desc.storageSize = size;
		live.as = vkr.device->createAccelStruct( desc );
		if ( !live.as ) {
			FreeRange( live.range );
			continue;
		}
		compactCopy_t copy;
		copy.from = item.as;
		copy.to = live.as;
		copy.size = size;
		vkCompact.copies.push_back( copy );
		vkCompact.frameCopies++;
		vkCompact.bytesBefore += vkr.device->getAccelStructMemoryRequirements( item.as ).size;
		vkCompact.bytesAfter += live.range.size;
		vkCompact.numCompacted++;
		VK_RT_ReplaceStaticBlas( item.key, item.as, live.as );
		VK_BlasCompact_Free( item.key );
		vkCompact.live[item.key] = live;
		Retire( item.as, NULL );
	}
	vkCompact.sized.erase( vkCompact.sized.begin(), vkCompact.sized.begin() + done );
}

/*
====================
VK_BlasCompact_EndView

all structures of the view are known: which sizes this view's pass asks for. True when the pass has work.
====================
*/
bool VK_BlasCompact_EndView( void ) {
	compactSlot_t &slot = vkCompact.slots[vkr.frameIndex];
	vkCompact.firstQuery = (uint32_t)slot.asked.size();
	const uint32_t count = Min( (uint32_t)vkCompact.waiting.size(), COMPACT_QUERIES - vkCompact.firstQuery );
	if ( count ) {
		if ( !slot.pool ) {
			vk::QueryPoolCreateInfo info;
			info.setQueryType( vk::QueryType::eAccelerationStructureCompactedSizeKHR ).setQueryCount( COMPACT_QUERIES );
			const vk::Result res = CompactDevice().createQueryPool( &info, nullptr, &slot.pool );
			if ( res != vk::Result::eSuccess ) {
				slot.pool = nullptr;
				vkCompact.waiting.clear();
				return !vkCompact.copies.empty();
			}
		}
		slot.asked.insert( slot.asked.end(), vkCompact.waiting.begin(), vkCompact.waiting.begin() + count );
		vkCompact.waiting.erase( vkCompact.waiting.begin(), vkCompact.waiting.begin() + count );
		vkCompact.numQueries = count;
	}
	return vkCompact.numQueries || !vkCompact.copies.empty();
}

/*
====================
VK_BlasCompact_Record

after the view's builds, in the same pass
====================
*/
void VK_BlasCompact_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkCompact.numQueries && vkCompact.copies.empty() ) {
		return;
	}
	const compactSlot_t &slot = vkCompact.slots[vkr.frameIndex];
	for ( size_t i = 0; i < vkCompact.copies.size(); i++ ) {
		cmd->setAccelStructState( vkCompact.copies[i].from, nvrhi::ResourceStates::AccelStructBuildBlas );
		cmd->setAccelStructState( vkCompact.copies[i].to, nvrhi::ResourceStates::AccelStructWrite );
	}
	std::vector<vk::AccelerationStructureKHR> natives( vkCompact.numQueries );
	for ( uint32_t i = 0; i < vkCompact.numQueries; i++ ) {
		nvrhi::rt::IAccelStruct *as = slot.asked[vkCompact.firstQuery + i].as;
		cmd->setAccelStructState( as, nvrhi::ResourceStates::AccelStructBuildBlas );	// the build is finished
		natives[i] = CompactNative( as );
	}
	cmd->commitBarriers();

	vk::CommandBuffer buffer( (VkCommandBuffer)cmd->getNativeObject( nvrhi::ObjectTypes::VK_CommandBuffer ) );
	for ( size_t i = 0; i < vkCompact.copies.size(); i++ ) {
		vk::CopyAccelerationStructureInfoKHR info;
		info.setSrc( CompactNative( vkCompact.copies[i].from ) ).setDst( CompactNative( vkCompact.copies[i].to ) )
			.setMode( vk::CopyAccelerationStructureModeKHR::eCompact );
		buffer.copyAccelerationStructureKHR( &info );
	}
	if ( vkCompact.numQueries ) {
		buffer.resetQueryPool( slot.pool, vkCompact.firstQuery, vkCompact.numQueries );
		buffer.writeAccelerationStructuresPropertiesKHR( vkCompact.numQueries, natives.data(),
			vk::QueryType::eAccelerationStructureCompactedSizeKHR, slot.pool, vkCompact.firstQuery );
	}
}

void VK_BlasCompact_Print( void ) {
	uint64_t held = 0;
	for ( size_t i = 0; i < vkCompact.chunks.size(); i++ ) {
		held += vkCompact.chunks[i]->size;
	}
	common->Printf( "BLAS compaction: %d structures, %.1f MB -> %.1f MB so far, %d waiting, %d shared buffers (%d MB)\n",
		vkCompact.numCompacted, vkCompact.bytesBefore / 1048576.0, vkCompact.bytesAfter / 1048576.0,
		(int)( vkCompact.waiting.size() + vkCompact.sized.size() ), (int)vkCompact.chunks.size(), (int)( held >> 20 ) );
}
// End of Code Modification - Ray Tracing Memory
