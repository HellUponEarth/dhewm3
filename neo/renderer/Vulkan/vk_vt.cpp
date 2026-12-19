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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Vulkan Renderer Stage 12: virtual texturing (MegaTexture) on the Vulkan renderer.
// VirtualTexture.cpp keeps doing the streaming: page residency, file reads, decompression on the job
// system and the CPU copy of every page table. Its cache layers are GL textures, which the GL texture
// emulation turns into bindless textures. This file holds what the OpenGL path did with GL objects:
//  - the page tables, all in one storage buffer (a region per virtual texture, 8 bytes per page, every
//    level), which the material pass reads; changed entries are uploaded once per frame
//  - the feedback: the material pass writes the page each pixel wants into a buffer of 1/vt_feedbackScale
//    the render size, which is copied to a readback buffer and handed to VirtualTexture.cpp when the GPU
//    has finished that frame (two or three frames later), like the OpenGL path's pixel buffer objects.
// There is no separate feedback geometry pass: the visibility buffer already knows every visible pixel.

#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/VirtualTexture.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_public.h"

extern idCVar r_virtualTexture;

static const int VK_VT_MAX_TEXTURES = 16;
static const int VK_VT_SLOTS = 4;			// feedback readbacks in flight

typedef struct {
	nvrhi::BufferHandle		readback;
	uint32_t				capacity;	// texels
	int						width, height;
	uint64_t				serial;		// frame the feedback was written in
	bool					busy;
} vkVTSlot_t;

static struct {
	bool					initialized;

	// page tables
	nvrhi::BufferHandle		table;
	uint32_t				capacity;		// entries
	std::vector<uint64_t>	mirror;			// what the buffer should hold
	uint32_t				base[VK_VT_MAX_TEXTURES];
	uint32_t				count[VK_VT_MAX_TEXTURES];	// 0 = no region
	uint32_t				dirtyFirst, dirtyEnd;		// entries to upload, first >= end = none

	// feedback
	nvrhi::BufferHandle		feedback;
	uint32_t				feedbackCapacity;
	vkVTSlot_t				slots[VK_VT_SLOTS];
	int						recordSlot;		// slot the current frame's feedback goes into, -1 = none
	uint64_t				polledSerial;
	uint64_t				surfaceSerial;	// last frame a virtual textured surface was in the scene
} vkvt;

static nvrhi::BufferHandle VK_VT_CreateBuffer( const char *name, uint64_t bytes, uint32_t stride, bool uav, bool readback ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = readback ? 0 : stride;
	desc.debugName = name;
	desc.canHaveUAVs = uav;
	if ( readback ) {
		desc.cpuAccess = nvrhi::CpuAccessMode::Read;
		desc.initialState = nvrhi::ResourceStates::CopyDest;
	} else {
		desc.initialState = uav ? nvrhi::ResourceStates::UnorderedAccess : nvrhi::ResourceStates::ShaderResource;
	}
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

void VK_VT_Init( void ) {
	memset( vkvt.base, 0, sizeof( vkvt.base ) );
	memset( vkvt.count, 0, sizeof( vkvt.count ) );
	vkvt.mirror.assign( 1, 0 );
	vkvt.capacity = 1;
	vkvt.dirtyFirst = 0;
	vkvt.dirtyEnd = 1;
	// placeholders so the material pass always has something bound
	vkvt.table = VK_VT_CreateBuffer( "virtual texture page tables", 8, 8, false, false );
	vkvt.feedbackCapacity = 1;
	vkvt.feedback = VK_VT_CreateBuffer( "virtual texture feedback", 4, 4, true, false );
	for ( int i = 0; i < VK_VT_SLOTS; i++ ) {
		vkvt.slots[i].readback = nullptr;
		vkvt.slots[i].capacity = 0;
		vkvt.slots[i].busy = false;
	}
	vkvt.recordSlot = -1;
	vkvt.polledSerial = 0;
	vkvt.surfaceSerial = 0;
	vkvt.initialized = vkvt.table && vkvt.feedback;
}

void VK_VT_Shutdown( void ) {
	vkvt.table = nullptr;
	vkvt.feedback = nullptr;
	for ( int i = 0; i < VK_VT_SLOTS; i++ ) {
		vkvt.slots[i].readback = nullptr;
		vkvt.slots[i].capacity = 0;
		vkvt.slots[i].busy = false;
	}
	vkvt.mirror.clear();
	vkvt.capacity = 0;
	memset( vkvt.count, 0, sizeof( vkvt.count ) );
	vkvt.initialized = false;
}

/*
================================================================================================

	Page tables (called by VirtualTexture.cpp)

================================================================================================
*/

static void VK_VT_MarkDirty( uint32_t first, uint32_t end ) {
	if ( vkvt.dirtyFirst >= vkvt.dirtyEnd ) {
		vkvt.dirtyFirst = first;
		vkvt.dirtyEnd = end;
	} else {
		vkvt.dirtyFirst = Min( vkvt.dirtyFirst, first );
		vkvt.dirtyEnd = Max( vkvt.dirtyEnd, end );
	}
}

bool VK_VT_CreateTable( int index, int numEntries ) {
	if ( !vkvt.initialized || index < 0 || index >= VK_VT_MAX_TEXTURES || numEntries <= 0 ) {
		return false;
	}
	VK_VT_FreeTable( index );
	// first fit between the regions in use, else after the last one
	uint32_t start = 0;
	for ( ;; ) {
		bool moved = false;
		for ( int i = 0; i < VK_VT_MAX_TEXTURES; i++ ) {
			if ( vkvt.count[i] && start < vkvt.base[i] + vkvt.count[i] && vkvt.base[i] < start + (uint32_t)numEntries ) {
				start = vkvt.base[i] + vkvt.count[i];
				moved = true;
			}
		}
		if ( !moved ) {
			break;
		}
	}
	const uint32_t end = start + (uint32_t)numEntries;
	if ( end > vkvt.capacity ) {
		// a bigger buffer: everything is uploaded again (only when a level loads a new virtual texture)
		uint32_t capacity = 4096;
		while ( capacity < end ) {
			capacity *= 2;
		}
		nvrhi::BufferHandle table = VK_VT_CreateBuffer( "virtual texture page tables", (uint64_t)capacity * 8, 8, false, false );
		if ( !table ) {
			return false;
		}
		vkvt.table = table;
		vkvt.capacity = capacity;
		vkvt.mirror.resize( capacity, 0 );
		VK_VT_MarkDirty( 0, capacity );
	}
	vkvt.base[index] = start;
	vkvt.count[index] = (uint32_t)numEntries;
	return true;
}

void VK_VT_WriteTable( int index, int firstEntry, int numEntries, const void *entries ) {
	if ( index < 0 || index >= VK_VT_MAX_TEXTURES || !vkvt.count[index] || numEntries <= 0 || firstEntry < 0
		|| (uint32_t)( firstEntry + numEntries ) > vkvt.count[index] ) {
		return;
	}
	const uint32_t first = vkvt.base[index] + (uint32_t)firstEntry;
	memcpy( &vkvt.mirror[first], entries, (size_t)numEntries * 8 );
	VK_VT_MarkDirty( first, first + (uint32_t)numEntries );
}

void VK_VT_FreeTable( int index ) {
	if ( index >= 0 && index < VK_VT_MAX_TEXTURES ) {
		vkvt.count[index] = 0;
	}
}

uint32_t VK_VT_TableBase( int index ) {
	return ( index >= 0 && index < VK_VT_MAX_TEXTURES ) ? vkvt.base[index] : 0;
}

nvrhi::IBuffer *VK_VT_TableBuffer( void ) {
	return vkvt.table;
}

nvrhi::IBuffer *VK_VT_FeedbackBuffer( void ) {
	return vkvt.feedback;
}

void VK_VT_NoteSurface( void ) {
	vkvt.surfaceSerial = vkr.frameSerial;
}

/*
================================================================================================

	Feedback

================================================================================================
*/

// finished feedback into the streaming code (once per frame, before the material pass reads the tables)
static void VK_VT_Poll( void ) {
	if ( vkvt.polledSerial == vkr.frameSerial ) {
		return;
	}
	vkvt.polledSerial = vkr.frameSerial;
	// oldest first, so the requests are processed in the order they were made
	for ( ;; ) {
		int oldest = -1;
		for ( int i = 0; i < VK_VT_SLOTS; i++ ) {
			const vkVTSlot_t &s = vkvt.slots[i];
			if ( s.busy && s.serial <= vkr.completedSerial && ( oldest < 0 || s.serial < vkvt.slots[oldest].serial ) ) {
				oldest = i;
			}
		}
		if ( oldest < 0 ) {
			break;
		}
		vkVTSlot_t &s = vkvt.slots[oldest];
		const byte *pixels = (const byte *)vkr.device->mapBuffer( s.readback, nvrhi::CpuAccessMode::Read );
		if ( pixels ) {
			if ( r_virtualTexture.GetBool() ) {
				R_VirtualTexture_VkFeedback( pixels, s.width, s.height );
			}
			vkr.device->unmapBuffer( s.readback );
		}
		s.busy = false;
	}
}

// the material pass's virtual texturing parameters for this view; starts a feedback for the history view
void VK_VT_BeginView( bool historyView, int renderWidth, int renderHeight, vkVTViewParms_t &out ) {
	memset( &out, 0, sizeof( out ) );
	vkvt.recordSlot = -1;
	if ( !vkvt.initialized ) {
		return;
	}
	VK_VT_Poll();

	float cache[4];
	unsigned int cacheTextures[4];
	float lodBias;
	bool showLevels;
	R_VirtualTexture_VkParms( cache, cacheTextures, &lodBias, &showLevels );
	for ( int i = 0; i < 4; i++ ) {
		out.cache[i] = cache[i];
		if ( cacheTextures[i] ) {
			const vkTextureRef_t ref = VK_GetTexture( cacheTextures[i] );
			out.cacheTextures[i] = (uint32_t)ref.slot | ( (uint32_t)VK_SAMPLER_LINEAR_CLAMP << 24 );
		} else {
			const vkTextureRef_t ref = VK_WhiteTexture( false );
			out.cacheTextures[i] = (uint32_t)ref.slot | ( (uint32_t)VK_SAMPLER_LINEAR_CLAMP << 24 );
		}
	}
	out.lodBias = lodBias;
	out.flags = showLevels ? VK_VT_SHOW_LEVELS : 0;

	// the page table entries the streaming changed since the last view (the upload list runs first)
	if ( vkvt.dirtyFirst < vkvt.dirtyEnd ) {
		const uint32_t end = Min( vkvt.dirtyEnd, vkvt.capacity );
		if ( vkvt.dirtyFirst < end ) {
			VK_UploadList()->writeBuffer( vkvt.table, &vkvt.mirror[vkvt.dirtyFirst], (size_t)( end - vkvt.dirtyFirst ) * 8, (uint64_t)vkvt.dirtyFirst * 8 );
			VK_NoteUpload( (uint64_t)( end - vkvt.dirtyFirst ) * 8 );
		}
		vkvt.dirtyFirst = vkvt.dirtyEnd = 0;
	}

	// feedback: the main view only (subviews use what it streamed in), and only with something to stream
	if ( !historyView || !r_virtualTexture.GetBool() || vkvt.surfaceSerial != vkr.frameSerial ) {
		return;
	}
	int slot = -1;
	for ( int i = 0; i < VK_VT_SLOTS; i++ ) {
		if ( !vkvt.slots[i].busy ) {
			slot = i;
			break;
		}
	}
	if ( slot < 0 ) {
		return;		// the GPU is behind: no new requests this frame
	}
	const int scale = Max( 1, R_VirtualTexture_VkFeedbackScale() );
	const int fw = Max( 1, ( renderWidth + scale - 1 ) / scale );
	const int fh = Max( 1, ( renderHeight + scale - 1 ) / scale );
	const uint32_t texels = (uint32_t)( fw * fh );
	if ( vkvt.feedbackCapacity < texels ) {
		nvrhi::BufferHandle feedback = VK_VT_CreateBuffer( "virtual texture feedback", (uint64_t)texels * 4, 4, true, false );
		if ( !feedback ) {
			return;
		}
		vkvt.feedback = feedback;	// the material binding set follows the new buffer
		vkvt.feedbackCapacity = texels;
	}
	vkVTSlot_t &s = vkvt.slots[slot];
	if ( s.capacity < texels ) {
		s.readback = VK_VT_CreateBuffer( "virtual texture feedback readback", (uint64_t)texels * 4, 0, false, true );
		s.capacity = s.readback ? texels : 0;
		if ( !s.capacity ) {
			return;
		}
	}
	s.width = fw;
	s.height = fh;
	s.serial = vkr.frameSerial;
	s.busy = true;
	vkvt.recordSlot = slot;
	out.feedbackWidth = (uint32_t)fw;
	out.feedbackScale = (uint32_t)scale;
	out.flags |= VK_VT_FEEDBACK;
}

// recorded by the material pass: before its dispatches (every texel "no request") and after them
void VK_VT_ClearFeedback( nvrhi::ICommandList *cmd ) {
	cmd->clearBufferUInt( vkvt.feedback, 0xffffffffu );
}

void VK_VT_CopyFeedback( nvrhi::ICommandList *cmd, int slot ) {
	if ( slot < 0 || slot >= VK_VT_SLOTS ) {
		return;
	}
	const vkVTSlot_t &s = vkvt.slots[slot];
	cmd->copyBuffer( s.readback, 0, vkvt.feedback, 0, (uint64_t)s.width * s.height * 4 );
}

int VK_VT_RecordSlot( void ) {
	return vkvt.recordSlot;
}
// End of Code Modification - Vulkan Renderer Stage 12
