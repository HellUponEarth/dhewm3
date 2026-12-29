/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

//
// The GPU side of the texture streaming's MIP feedback (renderer/ImageStreaming.cpp). The material passes
// (material_eval.glsl) write, for one pixel in 64 per frame, the texture size each sampled bindless texture
// wanted into a buffer with one uint per bindless slot (atomicMax). The buffer is cleared before the passes
// and copied to a readback buffer after them; when the GPU finished that frame the readback is copied into
// a CPU array that ImageStreaming.cpp reads at the start of a later frame. Only the history (main) view
// writes feedback, like the virtual texture feedback (vk_vt.cpp), which this follows.
// Cost: the clear and the copy of the buffer (4 bytes per bindless slot, at most 1 MB) and one atomic per
// sampled texture in the reporting pixels.

#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_public.h"

static const int		VK_STREAM_SLOTS = 3;			// readbacks in flight
static const uint32_t	VK_STREAM_MAX_ENTRIES = 1u << 18;

typedef struct {
	nvrhi::BufferHandle		readback;
	uint64_t				serial;		// frame the feedback was written in
	bool					busy;
} vkStreamSlot_t;

static struct {
	bool					initialized;
	bool					enabled;		// ImageStreaming.cpp has images that want feedback
	nvrhi::BufferHandle		feedback;
	uint32_t				entries;
	vkStreamSlot_t			slots[VK_STREAM_SLOTS];
	int						recordSlot;		// this view's readback, -1 = none
	uint64_t				polledSerial;

	std::vector<uint32_t>	latest;			// newest finished feedback
	uint64_t				sequence;
} vkst;

/*
====================
VK_Stream_Init
====================
*/
void VK_Stream_Init( void ) {
	// one entry per bindless slot the table can hold; slots past the buffer just give no feedback
	vkst.entries = (uint32_t)Min( (uint64_t)Max( vkr.maxBindlessTextures, 1 ), (uint64_t)VK_STREAM_MAX_ENTRIES );
	vkst.feedback = VK_CreateBuffer( "texture streaming feedback", (uint64_t)vkst.entries * 4, 4, true, nvrhi::ResourceStates::UnorderedAccess );
	for ( int i = 0; i < VK_STREAM_SLOTS; i++ ) {
		vkst.slots[i].readback = nullptr;
		vkst.slots[i].busy = false;
		vkst.slots[i].serial = 0;
	}
	vkst.recordSlot = -1;
	vkst.polledSerial = 0;
	vkst.latest.clear();
	vkst.sequence = 0;
	vkst.enabled = false;
	vkst.initialized = vkst.feedback != nullptr;
}

/*
====================
VK_Stream_Shutdown
====================
*/
void VK_Stream_Shutdown( void ) {
	vkst.feedback = nullptr;
	for ( int i = 0; i < VK_STREAM_SLOTS; i++ ) {
		vkst.slots[i].readback = nullptr;
		vkst.slots[i].busy = false;
	}
	vkst.latest.clear();
	vkst.initialized = false;
}

/*
====================
VK_Stream_FeedbackBuffer
====================
*/
nvrhi::IBuffer *VK_Stream_FeedbackBuffer( void ) {
	return vkst.feedback;
}

/*
====================
VK_Stream_Enable
====================
*/
void VK_Stream_Enable( bool enable ) {
	vkst.enabled = enable;
}

/*
====================
VK_Stream_Poll

	finished readbacks into the CPU copy, newest wins
====================
*/
static void VK_Stream_Poll( void ) {
	if ( vkst.polledSerial == vkr.frameSerial ) {
		return;
	}
	vkst.polledSerial = vkr.frameSerial;
	int newest = -1;
	for ( int i = 0; i < VK_STREAM_SLOTS; i++ ) {
		const vkStreamSlot_t &s = vkst.slots[i];
		if ( s.busy && s.serial <= vkr.completedSerial && ( newest < 0 || s.serial > vkst.slots[newest].serial ) ) {
			newest = i;
		}
	}
	if ( newest < 0 ) {
		return;
	}
	const vkStreamSlot_t &n = vkst.slots[newest];
	const uint32_t *data = (const uint32_t *)vkr.device->mapBuffer( n.readback, nvrhi::CpuAccessMode::Read );
	if ( data ) {
		vkst.latest.assign( data, data + vkst.entries );
		vkst.sequence++;
		vkr.device->unmapBuffer( n.readback );
	}
	// older finished readbacks are superseded
	for ( int i = 0; i < VK_STREAM_SLOTS; i++ ) {
		if ( vkst.slots[i].busy && vkst.slots[i].serial <= n.serial ) {
			vkst.slots[i].busy = false;
		}
	}
}

/*
====================
VK_Stream_BeginView
====================
*/
uint32_t VK_Stream_BeginView( bool historyView ) {
	vkst.recordSlot = -1;
	if ( !vkst.initialized ) {
		return 0;
	}
	VK_Stream_Poll();
	if ( !historyView || !vkst.enabled ) {
		return 0;
	}
	int slot = -1;
	for ( int i = 0; i < VK_STREAM_SLOTS; i++ ) {
		if ( !vkst.slots[i].busy ) {
			slot = i;
			break;
		}
	}
	if ( slot < 0 ) {
		return 0;	// the GPU is behind: no feedback this frame
	}
	vkStreamSlot_t &s = vkst.slots[slot];
	if ( !s.readback ) {
		s.readback = VK_CreateReadback( "texture streaming feedback readback", (uint64_t)vkst.entries * 4 );
		if ( !s.readback ) {
			return 0;
		}
	}
	s.serial = vkr.frameSerial;
	s.busy = true;
	vkst.recordSlot = slot;
	// the reporting pixel of each 8x8 block walks all 64 positions in 64 frames, scattered so that
	// neighbouring frames sample far apart
	const uint32_t step = (uint32_t)( vkr.frameSerial * 37u ) & 63u;
	return 1u | ( ( step & 7u ) << 8u ) | ( ( step >> 3u ) << 11u );
}

/*
====================
VK_Stream_ClearFeedback
====================
*/
void VK_Stream_ClearFeedback( nvrhi::ICommandList *cmd ) {
	if ( vkst.recordSlot >= 0 ) {
		cmd->clearBufferUInt( vkst.feedback, 0u );
	}
}

/*
====================
VK_Stream_CopyFeedback
====================
*/
void VK_Stream_CopyFeedback( nvrhi::ICommandList *cmd ) {
	if ( vkst.recordSlot >= 0 ) {
		cmd->copyBuffer( vkst.slots[vkst.recordSlot].readback, 0, vkst.feedback, 0, (uint64_t)vkst.entries * 4 );
	}
}

/*
====================
VK_Stream_Feedback
====================
*/
const uint32_t *VK_Stream_Feedback( int *count, uint64_t *sequence ) {
	*count = (int)vkst.latest.size();
	*sequence = vkst.sequence;
	return vkst.latest.empty() ? NULL : vkst.latest.data();
}
