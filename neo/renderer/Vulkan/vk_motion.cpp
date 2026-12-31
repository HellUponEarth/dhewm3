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
// Motion vectors of vertexes that move inside their model (r_vkVertexMotion).
//
// The G-buffer's motion vector of a pixel (MotionVector() in material_eval.glsl) came from the camera and
// from the entity's transform of the last frame. A vertex that moves inside its model had none: the limbs
// of animated monsters and characters, the weapon in the hand, hair, cloth and water, and the plants and
// banners that deform.comp moves in the wind. Everything that carries a picture over from the last frame
// (TAA, FSR, the filters of the ray traced light, motion blur) looked for such a pixel in the wrong place
// and smeared it.
//
// Here the scene names the meshes of a view whose vertexes move (VK_Motion_Track). Each keeps its object
// space positions of the frame before in a buffer on the graphics card, 12 bytes a vertex, and the
// geometry record says where (prevVertex). MotionVector() then interpolates last frame's position of the
// pixel's point from them instead of taking this frame's.
//
// A mesh has room for two sets of positions. A frame in which it changed writes the set that is not the
// newest (motion_save.comp, at the end of the scene upload pass) and reads the other one; a frame in
// which it did not change (a body at rest, a monster the game updates every few frames) reads and writes
// nothing, its points are where they were. So nothing has to be copied after the picture is drawn, and
// the views in between (mirrors, screens) can't disturb it: only the history view tracks.
//
// A mesh is known again in the next frame by a key the scene makes of its entity, its material and its
// mesh. The number of vertexes has to stay; a mesh that gets a new shape with other vertexes (blood,
// a body after a cut) starts over and has the entity's motion alone for that frame, as before.
//
// Cost: GPU a copy of 12 bytes for every vertex that moved, and three reads more per pixel of such a
// mesh; video memory 24 bytes per tracked vertex while it moves, given back half a second after it came
// to rest (r_vkVertexMotionMB at most); CPU a table lookup per moving surface. With r_vkVertexMotion 0
// nothing is tracked, copied or kept, and the vectors are the former ones.
//

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkVertexMotion( "r_vkVertexMotion", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"motion vectors follow vertexes that move inside their model: animated models, cloth, plants and banners in the wind. 0 = only the camera's and the entity's motion, as before" );
idCVar r_vkVertexMotionMB( "r_vkVertexMotionMB", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most video memory for last frame's vertex positions, in MB; meshes that find no room keep the entity's motion alone", 1, 1024 );
idCVar r_vkShowVertexMotion( "r_vkShowVertexMotion", "0", CVAR_RENDERER | CVAR_BOOL,
	"print how many meshes and vertexes have motion vectors of their own in every frame" );

// mirrored in motion_save.comp
struct vkMotionChunk_t {
	uint32_t	source, dest, count, unused;
};
struct vkMotionPush_t {
	uint32_t	numChunks, groupsPerRow;
};

const uint32_t VK_MOTION_CHUNK = 64;				// vertexes, the workgroup size
const uint32_t VK_MOTION_GROUPS_PER_ROW = 1024;
const uint32_t VK_MOTION_FIRST_VERTEXES = 64 * 1024;	// positions to start with
const uint32_t VK_MOTION_POSITION_BYTES = 3 * sizeof( float );
const int VK_MOTION_IDLE_FRAMES = 30;				// unchanged for so long: its room goes to others
const int VK_MOTION_UNSEEN_FRAMES = 30;

struct vkMotionEntry_t {
	vkRange_t	range[2];		// count 0 = none
	int			newest;			// the set that holds savedVersion, -1 = neither
	uint32_t	numVerts;
	uint64_t	version;		// what the mesh was drawn with when it was seen last
	uint64_t	savedVersion;
	uint64_t	seenSerial;		// frame of that
	uint64_t	savedSerial;
};

struct vkMotionRequest_t {
	int			geometry;		// index in the view's table
	uint64_t	key, version;
};

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				history;		// 3 floats a position
	nvrhi::BufferHandle				chunks;
	uint64_t						chunkCapacity;
	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;		// what the set was made from

	idVkRangeAllocator				alloc;			// of positions in the history
	uint32_t						missing;		// what found no room in the last view
	std::unordered_map<uint64_t, vkMotionEntry_t>	entries;
	uint64_t						sweepSerial;
	uint64_t						unique;			// versions of meshes that change in every frame

	// this view's
	bool							active;
	std::vector<vkMotionRequest_t>	requests;
	std::unordered_map<uint64_t, int>	occurrences;	// key -> how many surfaces of the view had it
	std::vector<vkMotionChunk_t>	viewChunks;
	bool							ready;			// the view's set and buffers exist
	int								numTracked, numRead;
	uint32_t						numSaved;
} vkmo;

/*
====================
VK_Motion_CreateHistory

	The contents of an older one are lost: every mesh starts over
====================
*/
static void VK_Motion_CreateHistory( uint32_t positions ) {
	vkmo.history = VK_CreateBuffer( "vertex motion history", (uint64_t)positions * VK_MOTION_POSITION_BYTES, sizeof( float ), true );
	for ( std::unordered_map<uint64_t, vkMotionEntry_t>::iterator it = vkmo.entries.begin(); it != vkmo.entries.end(); ++it ) {
		it->second.newest = -1;
	}
}

/*
====================
VK_Motion_Clear
====================
*/
static void VK_Motion_Clear( void ) {
	vkmo.entries.clear();
	vkmo.alloc.Init( VK_MOTION_FIRST_VERTEXES );
	vkmo.missing = 0;
	vkmo.sweepSerial = 0;
}

/*
====================
VK_Motion_Init
====================
*/
void VK_Motion_Init( void ) {
	vkmo.initialized = false;
	vkmo.active = false;
	vkmo.ready = false;
	vkmo.set = nullptr;
	vkmo.chunks = nullptr;
	vkmo.chunkCapacity = 0;
	vkmo.unique = 0;
	vkmo.requests.clear();
	vkmo.viewChunks.clear();
	VK_Motion_Clear();
	// the material passes bind the history whether anything is tracked or not
	VK_Motion_CreateHistory( VK_MOTION_FIRST_VERTEXES );
	vkmo.shader = VK_LoadShader( "motion_save.comp" );
	if ( !vkmo.shader || !vkmo.history ) {
		return;
	}

	nvrhi::BindingLayoutDesc layout = VK_LayoutDesc();
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkMotionPush_t ) ) );
	vkmo.layout = vkr.device->createBindingLayout( layout );

	vkmo.pipeline = VK_CreateComputePipeline( vkmo.shader, vkmo.layout );
	if ( !vkmo.pipeline ) {
		common->Warning( "Vulkan: the vertex motion pipeline failed" );
		return;
	}
	vkmo.initialized = true;
}

/*
====================
VK_Motion_Shutdown
====================
*/
void VK_Motion_Shutdown( void ) {
	vkmo.initialized = false;
	vkmo.active = false;
	vkmo.ready = false;
	vkmo.set = nullptr;
	vkmo.chunks = nullptr;
	vkmo.chunkCapacity = 0;
	vkmo.history = nullptr;
	vkmo.pipeline = nullptr;
	vkmo.layout = nullptr;
	vkmo.shader = nullptr;
	vkmo.entries.clear();
	vkmo.requests.clear();
	vkmo.viewChunks.clear();
}

/*
====================
VK_Motion_History
====================
*/
nvrhi::IBuffer *VK_Motion_History( void ) {
	return vkmo.history;
}

/*
====================
VK_Motion_FreeRanges
====================
*/
static void VK_Motion_FreeRanges( vkMotionEntry_t &e ) {
	for ( int i = 0; i < 2; i++ ) {
		vkmo.alloc.Free( e.range[i] );
		e.range[i].first = e.range[i].count = 0;
	}
	e.newest = -1;
}

/*
====================
VK_Motion_Sweep

	Once a frame: meshes that left the view go, meshes that came to rest give their room back
====================
*/
static void VK_Motion_Sweep( void ) {
	for ( std::unordered_map<uint64_t, vkMotionEntry_t>::iterator it = vkmo.entries.begin(); it != vkmo.entries.end(); ) {
		vkMotionEntry_t &e = it->second;
		if ( e.seenSerial + VK_MOTION_UNSEEN_FRAMES < vkr.frameSerial ) {
			VK_Motion_FreeRanges( e );
			it = vkmo.entries.erase( it );
			continue;
		}
		if ( e.range[0].count > 0 && e.savedSerial + VK_MOTION_IDLE_FRAMES < vkr.frameSerial ) {
			VK_Motion_FreeRanges( e );
		}
		++it;
	}
}

/*
====================
VK_Motion_BeginView

	Only the history view (the first main view of a frame) has a picture of the frame before to find
====================
*/
void VK_Motion_BeginView( bool historyView ) {
	vkmo.requests.clear();
	vkmo.occurrences.clear();
	vkmo.viewChunks.clear();
	vkmo.ready = false;
	vkmo.numTracked = vkmo.numRead = 0;
	vkmo.numSaved = 0;
	vkmo.active = false;
	if ( !vkmo.initialized ) {
		return;
	}
	if ( !r_vkVertexMotion.GetBool() ) {
		if ( !vkmo.entries.empty() || vkmo.alloc.Capacity() != VK_MOTION_FIRST_VERTEXES ) {
			VK_Motion_Clear();
			VK_Motion_CreateHistory( VK_MOTION_FIRST_VERTEXES );	// gives the memory back
		}
		return;
	}
	if ( !historyView ) {
		return;
	}
	vkmo.active = true;
	if ( vkmo.sweepSerial != vkr.frameSerial ) {
		vkmo.sweepSerial = vkr.frameSerial;
		VK_Motion_Sweep();
	}
	const uint32_t most = (uint32_t)( (uint64_t)r_vkVertexMotionMB.GetInteger() * 1024 * 1024 / VK_MOTION_POSITION_BYTES );
	if ( vkmo.missing > 0 && vkmo.alloc.Capacity() < most ) {
		vkRange_t added;
		added.first = vkmo.alloc.Capacity();
		added.count = Min( Max( vkmo.missing, vkmo.alloc.Capacity() / 2 ), most - vkmo.alloc.Capacity() );
		nvrhi::BufferHandle old = vkmo.history;
		VK_Motion_CreateHistory( added.first + added.count );
		if ( vkmo.history ) {
			vkmo.alloc.Grow( added );
		} else {
			vkmo.history = old;		// the positions in it are still good, but nobody was told: they are saved again
		}
	}
	vkmo.missing = 0;
}

/*
====================
VK_Motion_Track

	The view draws geometry (an index in its table, from the dynamic pool) whose vertexes move inside the
	model. key: the same for the same mesh of the same entity in every frame. version: changes when the
	positions do; 0 = they do in every frame.
====================
*/
void VK_Motion_Track( int geometry, uint64_t key, uint64_t version ) {
	if ( !vkmo.active ) {
		return;
	}
	// two surfaces of an entity with the same material and size are told apart by their order
	const int occurrence = vkmo.occurrences[key]++;
	vkMotionRequest_t r;
	r.geometry = geometry;
	r.key = key + (uint64_t)occurrence * 0x9E3779B97F4A7C15ull;
	r.version = version ? version : ( ++vkmo.unique | ( 1ull << 63 ) );
	vkmo.requests.push_back( r );
}

/*
====================
VK_Motion_EndView

	The geometries of the view have their place in the dynamic pool: says where each tracked one finds
	last frame's positions, and lists what the upload pass has to save for the next frame
====================
*/
void VK_Motion_EndView( std::vector<vkGpuGeometry_t> &geometries ) {
	for ( size_t i = 0; i < vkmo.requests.size(); i++ ) {
		const vkMotionRequest_t &r = vkmo.requests[i];
		vkGpuGeometry_t &g = geometries[r.geometry];
		g.prevVertex = 0;
		if ( g.numVerts == 0 ) {
			continue;
		}
		std::unordered_map<uint64_t, vkMotionEntry_t>::iterator it = vkmo.entries.find( r.key );
		if ( it != vkmo.entries.end() && it->second.numVerts != g.numVerts ) {
			// another shape (cut, torn, another model at the entity): no vertex is the one it was
			VK_Motion_FreeRanges( it->second );
			vkmo.entries.erase( it );
			it = vkmo.entries.end();
		}
		if ( it == vkmo.entries.end() ) {
			vkMotionEntry_t fresh;
			memset( &fresh, 0, sizeof( fresh ) );
			fresh.newest = -1;
			fresh.numVerts = g.numVerts;
			it = vkmo.entries.insert( std::make_pair( r.key, fresh ) ).first;
		}
		vkMotionEntry_t &e = it->second;
		const bool drawnLastFrame = e.seenSerial != 0 && e.seenSerial + 1 == vkr.frameSerial;
		const bool changed = e.seenSerial == 0 || e.version != r.version;
		const uint64_t lastVersion = e.version;
		e.seenSerial = vkr.frameSerial;
		e.version = r.version;
		vkmo.numTracked++;
		if ( !changed ) {
			continue;	// every point is where it was: the entity's motion is all there is
		}
		if ( e.range[0].count == 0 ) {
			if ( !vkmo.alloc.Alloc( g.numVerts, e.range[0] ) ) {
				e.range[0].first = e.range[0].count = 0;
				vkmo.missing += g.numVerts * 2;
				continue;
			}
			if ( !vkmo.alloc.Alloc( g.numVerts, e.range[1] ) ) {
				vkmo.alloc.Free( e.range[0] );
				e.range[0].first = e.range[0].count = 0;
				e.range[1].first = e.range[1].count = 0;
				vkmo.missing += g.numVerts * 2;
				continue;
			}
			e.newest = -1;
		}
		// the newest set has what the last frame drew, unless the mesh was out of view or found no room then
		if ( e.newest >= 0 && drawnLastFrame && e.savedVersion == lastVersion ) {
			g.prevVertex = e.range[e.newest].first + 1;
			vkmo.numRead++;
		}
		const int target = e.newest < 0 ? 0 : e.newest ^ 1;
		for ( uint32_t v = 0; v < g.numVerts; v += VK_MOTION_CHUNK ) {
			vkMotionChunk_t chunk;
			chunk.source = g.firstVertex + v;
			chunk.dest = e.range[target].first + v;
			chunk.count = Min( VK_MOTION_CHUNK, g.numVerts - v );
			chunk.unused = 0;
			vkmo.viewChunks.push_back( chunk );
		}
		e.newest = target;
		e.savedVersion = r.version;
		e.savedSerial = vkr.frameSerial;
		vkmo.numSaved += g.numVerts;
	}
	if ( vkmo.active && r_vkShowVertexMotion.GetBool() ) {
		common->Printf( "vertex motion: %d meshes, %d with last frame's positions, %u vertexes saved, %.1f of %.1f MB\n",
			vkmo.numTracked, vkmo.numRead, vkmo.numSaved,
			(float)vkmo.alloc.Used() * VK_MOTION_POSITION_BYTES / ( 1024.0f * 1024.0f ),
			(float)vkmo.alloc.Capacity() * VK_MOTION_POSITION_BYTES / ( 1024.0f * 1024.0f ) );
	}
}

/*
====================
VK_Motion_PrepareView

	Main thread, after the view's scene is built: buffers and the binding set for the upload pass
====================
*/
void VK_Motion_PrepareView( nvrhi::IBuffer *dynamicVertices ) {
	vkmo.ready = false;
	if ( vkmo.viewChunks.empty() ) {
		return;
	}
	if ( !vkmo.chunks || vkmo.chunkCapacity < vkmo.viewChunks.size() ) {
		uint64_t capacity = 1024;
		while ( capacity < vkmo.viewChunks.size() ) {
			capacity *= 2;
		}
		vkmo.chunks = VK_CreateBuffer( "vertex motion chunks", capacity * sizeof( vkMotionChunk_t ), sizeof( vkMotionChunk_t ), false );
		vkmo.chunkCapacity = vkmo.chunks ? capacity : 0;
	}
	if ( vkmo.chunks ) {
		nvrhi::BindingSetDesc desc;
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkmo.chunks ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, dynamicVertices ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkmo.history ) );
		desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkMotionPush_t ) ) );
		vkmo.ready = VK_KeepSet( vkmo.set, vkmo.setDesc, desc, vkmo.layout ) != NULL;
	}
	if ( !vkmo.ready ) {
		// nothing gets saved: what EndView promised the next frame isn't there
		for ( std::unordered_map<uint64_t, vkMotionEntry_t>::iterator it = vkmo.entries.begin(); it != vkmo.entries.end(); ++it ) {
			it->second.newest = -1;
		}
	}
}

/*
====================
VK_Motion_Record

	In the scene upload pass, after everything that writes this frame's positions into the dynamic pool
====================
*/
void VK_Motion_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkmo.ready || vkmo.viewChunks.empty() ) {
		return;
	}
	cmd->writeBuffer( vkmo.chunks, vkmo.viewChunks.data(), vkmo.viewChunks.size() * sizeof( vkMotionChunk_t ) );
	vkMotionPush_t push;
	push.numChunks = (uint32_t)vkmo.viewChunks.size();
	push.groupsPerRow = VK_MOTION_GROUPS_PER_ROW;
	const uint32_t rows = ( push.numChunks + VK_MOTION_GROUPS_PER_ROW - 1 ) / VK_MOTION_GROUPS_PER_ROW;
	nvrhi::ComputeState state;
	state.pipeline = vkmo.pipeline;
	state.bindings = { vkmo.set };
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( rows > 1 ? VK_MOTION_GROUPS_PER_ROW : push.numChunks, rows, 1 );
}
