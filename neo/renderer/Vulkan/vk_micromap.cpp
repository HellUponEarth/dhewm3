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

// Code Modification - Opacity Micromaps ///////////////////////////////////////////////////////////////
//
// A ray that meets a grate or a fence stops at every triangle and lets the shader look up the picture, to see if it
// went through a hole. That is the slowest thing a ray can do, and most of it is needless: the middle of a hole and
// the middle of a bar never change. An opacity micromap stores that with the ray tracing structure: each triangle is
// cut into up to a few ten thousand parts, marked solid, hole or "ask the shader" (the parts an edge runs through).
//
// A static surface gets one when its alpha test stayed the same for half a second: same texture, reference and texture
// matrix. Until then, and for scrolling or fading ones, rays ask the shader as before. The states come from a compute
// pass over the texture that the rays read (micromap_bake.comp), so nothing is loaded or decoded on the CPU, and a
// streamed or replaced texture just starts the wait again. The surface's BLAS is then built anew with the micromap.
//
// Works where the driver has VK_EXT_opacity_micromap. RTX 4000 cards and later read micromaps in hardware.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// off until it has run on a real card: the driver used for the automatic tests doesn't have the extension
idCVar r_vkOpacityMicromaps( "r_vkOpacityMicromaps", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: store the holes of grates and fences with the ray tracing structures, so rays don't have to look "
	"them up in the texture; 0 = off, 1 = on where the driver supports it (needs a restart to turn on), "
	"2 = only work them out and print what they would hold", 0, 2 );

static const int		MICROMAP_WAIT = 30;						// frames the alpha test must stay the same
static const uint32_t	MICROMAP_MIN_LEVEL = 2;					// 16 parts, one word
static const uint32_t	MICROMAP_MAX_LEVEL = 9;
static const float		MICROMAP_PART_TEXELS = 1.0f;				// area of a part; most of a fence is known at that size
static const uint32_t	MICROMAP_MAX_WORDS = 128 * 1024;		// 512 KB per surface
static const uint32_t	MICROMAP_VIEW_WORDS = 128 * 1024;		// worked out per view, a level start is spread out
static const uint32_t	MICROMAP_GROUPS = 65535;				// smallest maximum a Vulkan device may have

typedef struct {
	const void *		texture;
	uint32_t			alphaTexture;
	float				alphaRef;
	float				matrix[2][4];
} micromapKey_t;

typedef struct {		// VkMicromapTriangleEXT
	uint32_t			dataOffset;
	uint16_t			level;
	uint16_t			format;
} micromapTriangle_t;

typedef struct {
	uint32_t			firstVertex, firstIndex, numWords, level;
	uint32_t			alphaTexture;
	float				alphaRef;
	uint32_t			firstWord, pad;
	float				matrix[2][4];
} micromapPush_t;

// the part of a micromap that only its build and the BLAS build read, and the micromap itself
struct micromapData_t {
	nvrhi::rt::OpacityMicromapDesc			desc;
	nvrhi::rt::OpacityMicromapHandle		micromap;
	nvrhi::BufferHandle						states, triangles, indexes;
	nvrhi::BufferHandle						readback;			// r_vkOpacityMicromaps 2
	nvrhi::BindingSetHandle					set;
	micromapPush_t							push;
	uint32_t								numTriangles;
	uint64_t								serial;
};
typedef std::shared_ptr<micromapData_t>		micromapRef_t;

struct micromapSlot_t {
	micromapKey_t		key;				// what the slot was drawn with
	int					same;				// frames in a row
	uint64_t			serial;
	bool				baked;
	micromapKey_t		bakedKey;
	micromapRef_t		data;
	micromapSlot_t( void ) : same( 0 ), serial( 0 ), baked( false ) {
		memset( &key, 0, sizeof( key ) );
		memset( &bakedKey, 0, sizeof( bakedKey ) );
	}
};

struct micromapState_t {
	bool										ready;
	nvrhi::BindingLayoutHandle					layout;
	nvrhi::ComputePipelineHandle				pipeline;
	std::unordered_map<int, micromapSlot_t>		slots;
	std::vector<micromapRef_t>					retired;
	std::vector<micromapRef_t>					finished;		// their build buffers can go
	std::vector<micromapRef_t>					view;			// to work out in this view's BLAS pass
	uint32_t									viewWords;
	micromapState_t( void ) : ready( false ), viewWords( 0 ) {}
};
static micromapState_t vkMicro;

void VK_Micromap_Init( void ) {
	vkMicro.ready = false;
	const int mode = r_vkOpacityMicromaps.GetInteger();
	if ( !vkr.rayQuery || !mode ) {
		return;
	}
	if ( mode == 1 && !vkr.maxMicromapLevel ) {
		common->Printf( "Vulkan: no opacity micromaps, the driver doesn't have them\n" );
		return;
	}
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "micromap_bake.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader micromap_bake.comp is missing" );
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( micromapPush_t ) ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vkMicro.layout = vkr.device->createBindingLayout( layout );
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( vkMicro.layout ).addBindingLayout( VK_BindlessLayout() );
	vkMicro.pipeline = cs && vkMicro.layout ? vkr.device->createComputePipeline( desc ) : nullptr;
	vkMicro.ready = vkMicro.pipeline != nullptr;
	if ( !vkMicro.ready ) {
		common->Warning( "Vulkan: the opacity micromap pipeline failed" );
	}
}

void VK_Micromap_Shutdown( void ) {
	// the caller waited for the device
	vkMicro = micromapState_t();
}

static void RetireData( micromapRef_t &data ) {
	if ( data ) {
		data->serial = vkr.frameSerial;
		vkMicro.retired.push_back( data );
		data.reset();
	}
}

// the geometry slot was freed
void VK_Micromap_Free( int key ) {
	std::unordered_map<int, micromapSlot_t>::iterator it = vkMicro.slots.find( key );
	if ( it != vkMicro.slots.end() ) {
		RetireData( it->second.data );
		vkMicro.slots.erase( it );
	}
}

// r_vkOpacityMicromaps 2: what the states of a surface hold
static void PrintStates( const micromapData_t &data ) {
	const uint32_t *words = (const uint32_t *)vkr.device->mapBuffer( data.readback, nvrhi::CpuAccessMode::Read );
	if ( !words ) {
		return;
	}
	uint64_t count[4] = { 0, 0, 0, 0 };
	for ( uint32_t i = 0; i < data.push.numWords; i++ ) {
		for ( int p = 0; p < 32; p += 2 ) {
			count[( words[i] >> p ) & 3]++;
		}
	}
	vkr.device->unmapBuffer( data.readback );
	const double total = data.push.numWords * 16.0 / 100.0;
	common->Printf( "opacity micromap: %u triangles, level %u, %u KB: %.1f%% solid, %.1f%% holes, %.1f%% left to the shader\n",
		data.numTriangles, data.push.level, data.push.numWords / 256, count[1] / total, count[0] / total, ( count[2] + count[3] ) / total );
}

void VK_Micromap_BeginView( void ) {
	vkMicro.view.clear();
	vkMicro.viewWords = 0;
	// one frame more than the fences say, as for the BLASes that point to them
	for ( size_t i = vkMicro.retired.size(); i-- > 0; ) {
		if ( vkMicro.retired[i]->serial + VK_MAX_FRAMES < vkr.frameSerial ) {
			vkMicro.retired.erase( vkMicro.retired.begin() + i );
		}
	}
	for ( size_t i = vkMicro.finished.size(); i-- > 0; ) {
		micromapData_t &data = *vkMicro.finished[i];
		if ( data.serial + VK_MAX_FRAMES < vkr.frameSerial ) {
			if ( data.readback ) {
				PrintStates( data );
			}
			data.states = data.triangles = data.indexes = data.readback = nullptr;
			data.set = nullptr;
			data.desc.inputBuffer = data.desc.perOmmDescs = nullptr;
			vkMicro.finished.erase( vkMicro.finished.begin() + i );
		}
	}
}

static nvrhi::BufferHandle MicromapBuffer( const char *name, uint64_t bytes, uint32_t stride, bool written, nvrhi::ResourceStates state ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.debugName = name;
	desc.canHaveUAVs = written;
	desc.isAccelStructBuildInput = true;
	desc.initialState = state;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

static micromapRef_t MakeData( int slot, const micromapKey_t &key, const vkGpuGeometry_t &geo, const nvrhi::TextureDesc &tex ) {
	const uint32_t numTriangles = geo.numIndexes / 3;
	const uint32_t deviceMax = vkr.maxMicromapLevel ? vkr.maxMicromapLevel : MICROMAP_MAX_LEVEL;
	const uint32_t maxLevel = Min( deviceMax, MICROMAP_MAX_LEVEL );
	if ( maxLevel < MICROMAP_MIN_LEVEL || numTriangles == 0 || numTriangles > MICROMAP_MAX_WORDS ) {
		return micromapRef_t();
	}
	const float scale = idMath::Fabs( key.matrix[0][0] * key.matrix[1][1] - key.matrix[0][1] * key.matrix[1][0] );
	const float texels = VK_Scene_SlotTexCoordArea( slot ) * scale * tex.width * tex.height;
	uint32_t level = MICROMAP_MIN_LEVEL;
	while ( level < maxLevel && texels / (float)( 1u << ( 2 * level ) ) > MICROMAP_PART_TEXELS
		&& (uint64_t)numTriangles << ( 2 * ( level - 1 ) ) <= MICROMAP_MAX_WORDS ) {
		level++;
	}

	micromapRef_t data( new micromapData_t );
	const uint32_t wordsPerTriangle = 1u << ( 2 * ( level - 2 ) );
	const uint32_t numWords = numTriangles * wordsPerTriangle;
	data->numTriangles = numTriangles;
	data->serial = vkr.frameSerial;
	memset( &data->push, 0, sizeof( data->push ) );
	data->push.firstVertex = geo.firstVertex;
	data->push.firstIndex = geo.firstIndex;
	data->push.numWords = numWords;
	data->push.level = level;
	data->push.alphaTexture = key.alphaTexture;
	data->push.alphaRef = key.alphaRef;
	memcpy( data->push.matrix, key.matrix, sizeof( key.matrix ) );
	data->states = MicromapBuffer( "micromap states", (uint64_t)numWords * 4, 4, true, nvrhi::ResourceStates::UnorderedAccess );
	if ( !data->states ) {
		return micromapRef_t();
	}
	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( micromapPush_t ) ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, VK_Scene_StaticVertices() ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, VK_Scene_StaticIndexes() ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		set.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, data->states ) );
	data->set = vkr.device->createBindingSet( set, vkMicro.layout );
	if ( !data->set ) {
		return micromapRef_t();
	}

	if ( r_vkOpacityMicromaps.GetInteger() == 2 ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = (uint64_t)numWords * 4;
		desc.debugName = "micromap readback";
		desc.cpuAccess = nvrhi::CpuAccessMode::Read;
		desc.initialState = nvrhi::ResourceStates::CopyDest;
		desc.keepInitialState = true;
		data->readback = vkr.device->createBuffer( desc );
		return data->readback ? data : micromapRef_t();
	}

	data->triangles = MicromapBuffer( "micromap triangles", (uint64_t)numTriangles * sizeof( micromapTriangle_t ), sizeof( micromapTriangle_t ),
		false, nvrhi::ResourceStates::AccelStructBuildInput );
	data->indexes = MicromapBuffer( "micromap indexes", (uint64_t)numTriangles * 4, 4, false, nvrhi::ResourceStates::AccelStructBuildInput );
	if ( !data->triangles || !data->indexes ) {
		return micromapRef_t();
	}
	nvrhi::rt::OpacityMicromapUsageCount usage;
	usage.count = numTriangles;
	usage.subdivisionLevel = level;
	usage.format = nvrhi::rt::OpacityMicromapFormat::OC1_4_State;
	data->desc.debugName = "opacity micromap";
	data->desc.flags = nvrhi::rt::OpacityMicromapBuildFlags::FastTrace;
	data->desc.counts.push_back( usage );
	data->desc.inputBuffer = data->states;
	data->desc.perOmmDescs = data->triangles;
	data->micromap = vkr.device->createOpacityMicromap( data->desc );
	return data->micromap ? data : micromapRef_t();
}

/*
====================
VK_Micromap_Instance

An alpha tested instance of a static slot is about to go into the ray tracing world. VK_MICROMAP_USE when the slot's BLAS
holds the states of exactly this alpha test. rebuild is set when the caller has to let go of the slot's BLAS and build it anew,
because a micromap was made for it just now.
====================
*/
vkMicromapUse_t VK_Micromap_Instance( int slot, const vkGpuInstance_t &inst, const vkGpuGeometry_t &geo, bool &rebuild ) {
	rebuild = false;
	if ( !vkMicro.ready ) {
		return VK_MICROMAP_NONE;
	}
	micromapKey_t key;
	memset( &key, 0, sizeof( key ) );
	nvrhi::ITexture *texture = VK_GLEmu_SlotTexture( (int)( inst.alphaTexture & 0xffffff ) );
	key.texture = texture;
	key.alphaTexture = inst.alphaTexture;
	key.alphaRef = inst.alphaRef;
	memcpy( key.matrix[0], inst.alphaMatrix[0], sizeof( key.matrix[0] ) );
	memcpy( key.matrix[1], inst.alphaMatrix[1], sizeof( key.matrix[1] ) );

	micromapSlot_t &s = vkMicro.slots[slot];
	if ( memcmp( &s.key, &key, sizeof( key ) ) ) {
		// also when two instances of the slot disagree: they take turns here and never reach the wait
		s.key = key;
		s.same = 0;
		s.serial = vkr.frameSerial;
	} else if ( s.serial != vkr.frameSerial ) {
		s.serial = vkr.frameSerial;
		s.same++;
	}
	if ( s.baked && !memcmp( &s.bakedKey, &key, sizeof( key ) ) ) {
		return s.data && s.data->micromap ? VK_MICROMAP_USE : VK_MICROMAP_NONE;
	}
	if ( s.same < MICROMAP_WAIT || !texture || vkMicro.viewWords >= MICROMAP_VIEW_WORDS ) {
		return s.data && s.data->micromap ? VK_MICROMAP_IGNORE : VK_MICROMAP_NONE;
	}
	const bool had = s.data && s.data->micromap;
	RetireData( s.data );		// the BLAS that points to it goes with this frame
	s.baked = true;				// a surface that can't have one isn't tried every frame
	s.bakedKey = key;
	s.data = MakeData( slot, key, geo, texture->getDesc() );
	rebuild = had;
	if ( !s.data ) {
		return VK_MICROMAP_NONE;
	}
	vkMicro.view.push_back( s.data );
	vkMicro.finished.push_back( s.data );
	vkMicro.viewWords += s.data->push.numWords;
	if ( !s.data->micromap ) {
		return VK_MICROMAP_NONE;
	}
	rebuild = true;
	return VK_MICROMAP_USE;
}

// the slot's BLAS is being built: with its micromap, if it has one whose build data is still there
bool VK_Micromap_Attach( int slot, nvrhi::rt::GeometryDesc &geometry ) {
	std::unordered_map<int, micromapSlot_t>::iterator it = vkMicro.slots.find( slot );
	if ( it == vkMicro.slots.end() || !it->second.data || !it->second.data->micromap || !it->second.data->indexes ) {
		return false;
	}
	const micromapData_t &data = *it->second.data;
	nvrhi::rt::GeometryTriangles &tris = geometry.geometryData.triangles;
	tris.setOpacityMicromap( data.micromap ).setOmmIndexBuffer( data.indexes ).setOmmIndexFormat( nvrhi::Format::R32_UINT )
		.setPOmmUsageCounts( data.desc.counts.data() ).setNumOmmUsageCounts( (uint32_t)data.desc.counts.size() );
	return true;
}

bool VK_Micromap_HasWork( void ) {
	return !vkMicro.view.empty();
}

/*
====================
VK_Micromap_Record

works out the states and builds the micromaps, in front of the view's BLAS builds in the same pass
====================
*/
void VK_Micromap_Record( nvrhi::ICommandList *cmd ) {
	if ( vkMicro.view.empty() ) {
		return;
	}
	bool built = false;
	for ( size_t i = 0; i < vkMicro.view.size(); i++ ) {
		micromapData_t &data = *vkMicro.view[i];
		nvrhi::ComputeState state;
		state.pipeline = vkMicro.pipeline;
		state.bindings = { data.set, VK_BindlessTable() };
		cmd->setComputeState( state );
		for ( uint32_t word = 0; word < data.push.numWords; word += MICROMAP_GROUPS * 64 ) {
			micromapPush_t push = data.push;
			push.firstWord = word;
			cmd->setPushConstants( &push, sizeof( push ) );
			cmd->dispatch( Min( ( data.push.numWords - word + 63 ) / 64, MICROMAP_GROUPS ), 1, 1 );
		}
		if ( data.readback ) {
			cmd->copyBuffer( data.readback, 0, data.states, 0, (uint64_t)data.push.numWords * 4 );
		}
		if ( !data.micromap ) {
			continue;
		}
		std::vector<micromapTriangle_t> triangles( data.numTriangles );
		std::vector<uint32_t> indexes( data.numTriangles );
		const uint32_t bytesPerTriangle = 4u << ( 2 * ( data.push.level - 2 ) );
		for ( uint32_t t = 0; t < data.numTriangles; t++ ) {
			triangles[t].dataOffset = t * bytesPerTriangle;
			triangles[t].level = (uint16_t)data.push.level;
			triangles[t].format = (uint16_t)nvrhi::rt::OpacityMicromapFormat::OC1_4_State;
			indexes[t] = t;
		}
		cmd->writeBuffer( data.triangles, triangles.data(), triangles.size() * sizeof( triangles[0] ) );
		cmd->writeBuffer( data.indexes, indexes.data(), indexes.size() * sizeof( indexes[0] ) );
	}
	// all states first, then all builds: one wait for the shader instead of one per surface
	for ( size_t i = 0; i < vkMicro.view.size(); i++ ) {
		micromapData_t &data = *vkMicro.view[i];
		if ( data.micromap ) {
			cmd->setBufferState( data.states, nvrhi::ResourceStates::OpacityMicromapBuildInput );
			cmd->setBufferState( data.triangles, nvrhi::ResourceStates::OpacityMicromapBuildInput );
			cmd->setBufferState( data.indexes, nvrhi::ResourceStates::AccelStructBuildInput );	// NVRHI forgets this one
		}
	}
	cmd->commitBarriers();
	for ( size_t i = 0; i < vkMicro.view.size(); i++ ) {
		micromapData_t &data = *vkMicro.view[i];
		if ( data.micromap ) {
			cmd->buildOpacityMicromap( data.micromap, data.desc );
			built = true;
		}
	}
	if ( built ) {
		// NVRHI doesn't know the access a BLAS build reads a micromap with, and VK_BlasPass turns its barriers off
		vk::MemoryBarrier2 barrier;
		barrier.setSrcStageMask( vk::PipelineStageFlagBits2::eMicromapBuildEXT ).setSrcAccessMask( vk::AccessFlagBits2::eMicromapWriteEXT )
			.setDstStageMask( vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR ).setDstAccessMask( vk::AccessFlagBits2::eMicromapReadEXT );
		vk::DependencyInfo info;
		info.setMemoryBarrierCount( 1 ).setPMemoryBarriers( &barrier );
		vk::CommandBuffer( (VkCommandBuffer)cmd->getNativeObject( nvrhi::ObjectTypes::VK_CommandBuffer ) ).pipelineBarrier2( &info );
	}
}

void VK_Micromap_Print( void ) {
	int num = 0;
	uint64_t bytes = 0;
	for ( std::unordered_map<int, micromapSlot_t>::const_iterator it = vkMicro.slots.begin(); it != vkMicro.slots.end(); ++it ) {
		if ( it->second.data && it->second.data->micromap ) {
			num++;
			bytes += (uint64_t)it->second.data->push.numWords * 4;
		}
	}
	if ( vkMicro.ready ) {
		common->Printf( "opacity micromaps: %d of %d alpha tested surfaces, %.1f MB\n", num, (int)vkMicro.slots.size(), bytes / 1048576.0 );
	}
}
// End of Code Modification - Opacity Micromaps ////////////////////////////////////////////////////////
