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

// Code Modification - Vulkan Renderer Stage 5 ////////////////////////////////////////////////////////
// The ray tracing world: bottom level acceleration structures of the scene's geometry and the top level
// structure of each frame. See "Ray tracing world" in vk_local.h.
//
// Why this split: static geometry (map surfaces, idle models) keeps its vertex cache block for many
// frames, so its BLAS is built once, when the slot first shows up (the first frame of a level builds most
// of them), and is dropped when the vertex cache frees the slot. Frame temporary geometry (CPU deformed
// or skinned surfaces) changes every frame and gets a fast build from a per frame pool of BLASes, which
// costs less than tracking which ones could be refit. The TLAS is rebuilt every frame from the instance
// table (moving entities just change their transforms), on the async compute queue when there is one;
// each frame slot has its own TLAS, so a frame in flight never sees the next one's build.
// Code Modification - Animated Geometry: skinned meshes are the exception: they keep topology, so their
// BLAS is refit each frame (VK_RefitBlas), which was measured far cheaper than a build per surface.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Ray Tracing Statistics: mars_city1 spent 10 to 45 ms per frame in BLAS builds
idCVar r_vkShowBlas( "r_vkShowBlas", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print the BLAS builds of every view (static / dynamic counts and triangles, instances)" );
// End of Code Modification - Ray Tracing Statistics
// Code Modification - Animated Geometry: skinned meshes (r_vkStreamAnimated) keep one BLAS per entity surface
// and frame slot and refit it to the new pose. 33 zombies on screen spent 19 to 35 ms a frame in full BLAS
// builds (delta1, 1080p, 2026-12-23); a refit only moves the bounding boxes of the existing tree.
idCVar r_vkBlasRefit( "r_vkBlasRefit", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: refit the BLASes of animated models from frame to frame instead of building new ones" );
idCVar r_vkBlasRefitRebuild( "r_vkBlasRefitRebuild", "30", CVAR_RENDERER | CVAR_INTEGER,
	"Vulkan renderer: refits of an animated model's BLAS before a full rebuild (a tree refit for poses far from the one "
	"it was built for traces slower)", 1, 1000 );
// End of Code Modification - Animated Geometry
// Code Modification - Cheaper Monsters: NVRHI puts a barrier in front of every BLAS build, so the GPU ran a crowd's
// refits (one per monster surface) strictly one after another. No build of the pass reads another one's result.
idCVar r_vkBlasBatch( "r_vkBlasBatch", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: one barrier for all BLAS builds of a view, so the GPU runs them side by side; 0 = a barrier per build" );
// End of Code Modification - Cheaper Monsters
// Code Modification - Async BLAS Builds: for a crowd of monsters the builds are among the longest passes of a frame, and the
// graphics queue could do nothing else meanwhile. No graphics work needs them before the lighting. Both queues share the
// card's memory bandwidth, so the passes beside them get a little slower; without a compute only queue nothing changes.
idCVar r_vkAsyncBlas( "r_vkAsyncBlas", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: build the ray tracing structures on the async compute queue, while the graphics queue draws the visibility buffer and the materials; 0 = one after the other" );
// End of Code Modification - Async BLAS Builds
idCVar r_vkRayTracing( "r_vkRayTracing", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: build the ray tracing world (needed by the ray traced shadows); 0 turns every ray traced "
	"effect off" );

const int VK_REFIT_AFTER = 4 * VK_MAX_FRAMES;	// Code Modification - Changing Meshes: frames a mesh is seen before it gets a BLAS of its own
const uint32_t VK_REFIT_FIRST_TRIS = 60000;	// Code Modification - Changing Meshes: most triangles per view in such first builds; a larger mesh goes alone
const int VK_DRAWVERT_BYTES = 15 * sizeof( float );	// idDrawVert, as the scene pools store it

typedef struct {
	nvrhi::rt::AccelStructHandle	as;
	uint32_t						maxTriangles;
	uint32_t						maxVertexes;
	uint64_t						lastSerial;		// Code Modification - Changing Meshes
} vkDynamicBlas_t;

// Code Modification - Changing Meshes: the BLASes of one size, see VK_DynamicBlas
struct vkDynamicBlasPool_t {
	std::vector<vkDynamicBlas_t>	entries;
	size_t							used;			// by this view
	vkDynamicBlasPool_t( void ) : used( 0 ) {}
};
// End of Code Modification - Changing Meshes

typedef struct {
	nvrhi::rt::IAccelStruct *		as;
	nvrhi::rt::GeometryDesc			geometry;
	nvrhi::rt::AccelStructBuildFlags	flags;		// Code Modification - Animated Geometry: PerformUpdate for a refit
} vkBlasBuild_t;

// Code Modification - Animated Geometry: the refittable BLAS of an animated entity surface
typedef struct {
	nvrhi::rt::AccelStructHandle	as;
	uint32_t						numVerts;
	uint32_t						numIndexes;
	int								refits;			// since the last full build
	uint64_t						lastSerial;		// frame that last built, refit or used it
	uint64_t						version;		// Code Modification - Kept Pose Streaming: snapshot it was built from
} vkRefitBlas_t;
// Code Modification - Monster Crowds: there was one BLAS per frame slot, so a pose that lasts two frames (distant monsters,
// a crowd) was refit twice all the same. Now a frame may use the one of an earlier frame while the pose is the same, and
// refits one that no frame in flight uses.
struct vkRefitGroup_t {
	vkRefitBlas_t					entries[VK_MAX_FRAMES + 1];
	int								current;		// of the last frame that wanted it, -1 = none
	uint64_t						lastSerial;
	int								seen;			// Code Modification - Changing Meshes: frames it was wanted before it got a BLAS
	vkRefitGroup_t( void ) : current( -1 ), lastSerial( 0 ), seen( 0 ) {
		for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
			entries[i].numVerts = entries[i].numIndexes = 0;
			entries[i].refits = 0;
			entries[i].lastSerial = entries[i].version = 0;
		}
	}
};
// End of Code Modification - Monster Crowds
// End of Code Modification - Animated Geometry

static struct {
	bool										initialized;

	std::unordered_map<int, nvrhi::rt::AccelStructHandle>	staticBlas;		// geometry slot -> BLAS

	nvrhi::rt::AccelStructHandle				tlas[VK_MAX_FRAMES];
	uint32_t									tlasCapacity[VK_MAX_FRAMES];
	std::unordered_map<uint32_t, vkDynamicBlasPool_t>	dynamicBlas[VK_MAX_FRAMES];	// Code Modification - Changing Meshes: by size
	// Code Modification - Animated Geometry
	std::unordered_map<uint64_t, vkRefitGroup_t>	refitBlas;	// Code Modification - Monster Crowds: was one per frame slot
	// End of Code Modification - Animated Geometry

	// this frame, captured on the main thread for the recording threads
	std::vector<vkBlasBuild_t>					builds;
	std::vector<nvrhi::rt::InstanceDesc>		instances;
	nvrhi::rt::IAccelStruct *					frameTlas;
	uint32_t									firstBuildTris;	// Code Modification - Changing Meshes: this view, see VK_RefitBlas
	nvrhi::rt::IAccelStruct *					builtTlas;		// what VK_RT_TLAS() returns
} vkrt;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

void VK_RT_Init( void ) {
	vkrt.initialized = vkr.rayQuery;
	vkrt.frameTlas = vkrt.builtTlas = NULL;
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkrt.tlasCapacity[i] = 0;
	}
	if ( !vkrt.initialized ) {
		common->Warning( "Vulkan: no ray query support, the ray traced effects are off" );
	}
}

void VK_RT_Shutdown( void ) {
	vkrt.initialized = false;
	vkrt.builds.clear();
	vkrt.instances.clear();
	VK_BlasCompact_Shutdown();	// Code Modification - Ray Tracing Memory
	VK_Micromap_Shutdown();	// Code Modification - Opacity Micromaps
	vkrt.staticBlas.clear();
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkrt.tlas[i] = nullptr;
		vkrt.tlasCapacity[i] = 0;
		vkrt.dynamicBlas[i].clear();
	}
	vkrt.refitBlas.clear();	// Code Modification - Animated Geometry
	vkrt.frameTlas = vkrt.builtTlas = NULL;
}

void VK_RT_FreeSlot( int slot ) {
	// NVRHI keeps the structure alive until the command lists that use it have finished
	vkrt.staticBlas.erase( slot );
	VK_BlasCompact_Free( slot );	// Code Modification - Ray Tracing Memory
	VK_Micromap_Free( slot );	// Code Modification - Opacity Micromaps
	// Code Modification - Mesh LOD: and the BLASes of its simplified levels
	for ( int lod = 1; lod <= VK_SLOT_MAX_LODS; lod++ ) {
		vkrt.staticBlas.erase( slot | ( lod << VK_SLOT_LOD_SHIFT ) );
		VK_BlasCompact_Free( slot | ( lod << VK_SLOT_LOD_SHIFT ) );	// Code Modification - Ray Tracing Memory
		VK_Micromap_Free( slot | ( lod << VK_SLOT_LOD_SHIFT ) );	// Code Modification - Opacity Micromaps
	}
	// End of Code Modification - Mesh LOD
}

// Code Modification - Ray Tracing Memory: the compacted copy takes the place of the structure it was made from,
// unless the slot was freed (or freed and used again) while the size was on its way back from the GPU
bool VK_RT_ReplaceStaticBlas( int key, nvrhi::rt::IAccelStruct *from, nvrhi::rt::IAccelStruct *to ) {
	std::unordered_map<int, nvrhi::rt::AccelStructHandle>::iterator it = vkrt.staticBlas.find( key );
	if ( it == vkrt.staticBlas.end() || it->second.Get() != from ) {
		return false;
	}
	if ( to ) {
		it->second = to;
	}
	return true;
}
// End of Code Modification - Ray Tracing Memory

// Code Modification - Opacity Micromaps: the slot's BLAS is built anew at its next use. Views of this frame that were set
// up already still point to the old one.
static void VK_RT_DropStaticBlas( int key ) {
	std::unordered_map<int, nvrhi::rt::AccelStructHandle>::iterator it = vkrt.staticBlas.find( key );
	if ( it != vkrt.staticBlas.end() ) {
		VK_BlasCompact_Keep( it->second );
		VK_BlasCompact_Free( key );
		vkrt.staticBlas.erase( it );
	}
}
// End of Code Modification - Opacity Micromaps

nvrhi::rt::IAccelStruct *VK_RT_TLAS( void ) {
	return vkrt.builtTlas;
}

/*
================================================================================================

	Building

================================================================================================
*/

static nvrhi::rt::GeometryDesc VK_BlasGeometry( const vkGpuGeometry_t &geo, bool opaque ) {
	bool dynamic = ( geo.flags & VK_GEOMETRY_DYNAMIC ) != 0;
	nvrhi::rt::GeometryTriangles tris;
	tris.setVertexBuffer( dynamic ? VK_Scene_DynamicVertices() : VK_Scene_StaticVertices() )
		.setVertexOffset( (uint64_t)geo.firstVertex * VK_DRAWVERT_BYTES )
		.setVertexCount( geo.numVerts )
		.setVertexStride( VK_DRAWVERT_BYTES )
		.setVertexFormat( nvrhi::Format::RGB32_FLOAT )
		.setIndexBuffer( dynamic ? VK_Scene_DynamicIndexes() : VK_Scene_StaticIndexes() )
		.setIndexOffset( (uint64_t)geo.firstIndex * sizeof( uint32_t ) )
		.setIndexCount( geo.numIndexes )
		.setIndexFormat( nvrhi::Format::R32_UINT );
	nvrhi::rt::GeometryDesc desc;
	desc.setTriangles( tris );
	// alpha tested instances override this per instance (ForceNonOpaque), so the any hit candidates
	// reach the shaders' alpha test only for them
	desc.setFlags( opaque ? nvrhi::rt::GeometryFlags::Opaque : nvrhi::rt::GeometryFlags::None );
	return desc;
}

static uint32_t VK_RoundUpPow2( uint32_t v ) {
	uint32_t p = 64;
	while ( p < v ) {
		p <<= 1;
	}
	return p;
}

// a BLAS of the frame slot's pool big enough for this geometry (each one is used once per frame)
// Code Modification - Changing Meshes: one pool per power of two size. With a single list, a large body moving through
// the positions left a BLAS of its size at each of them, and every change of order made new ones.
static nvrhi::rt::IAccelStruct *VK_DynamicBlas( const vkGpuGeometry_t &geo ) {
	const uint32_t maxTriangles = VK_RoundUpPow2( Max( geo.numIndexes / 3, 256u ) );
	const uint32_t maxVertexes = VK_RoundUpPow2( Max( geo.numVerts, 256u ) );
	uint32_t size = 0;
	while ( ( 1u << size ) < maxTriangles ) {
		size++;
	}
	size <<= 8;
	while ( ( 1u << ( size & 255 ) ) < maxVertexes ) {
		size++;
	}
	vkDynamicBlasPool_t &pool = vkrt.dynamicBlas[vkr.frameIndex][size];
	if ( pool.used < pool.entries.size() ) {
		pool.entries[pool.used].lastSerial = vkr.frameSerial;
		return pool.entries[pool.used++].as;
	}
	vkDynamicBlas_t entry;
	entry.maxTriangles = maxTriangles;
	entry.maxVertexes = maxVertexes;
	entry.lastSerial = vkr.frameSerial;
	nvrhi::rt::GeometryTriangles sizing;
	sizing.setVertexCount( entry.maxVertexes ).setVertexStride( VK_DRAWVERT_BYTES ).setVertexFormat( nvrhi::Format::RGB32_FLOAT )
		.setIndexCount( entry.maxTriangles * 3 ).setIndexFormat( nvrhi::Format::R32_UINT );
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName( "dynamic BLAS" );
	desc.addBottomLevelGeometry( nvrhi::rt::GeometryDesc().setTriangles( sizing ) );
	desc.setBuildFlags( nvrhi::rt::AccelStructBuildFlags::PreferFastBuild );
	entry.as = vkr.device->createAccelStruct( desc );
	if ( !entry.as ) {
		return NULL;
	}
	pool.entries.push_back( entry );
	pool.used++;
	return entry.as;
}
// End of Code Modification - Changing Meshes

static nvrhi::rt::IAccelStruct *VK_StaticBlas( int slot, const vkGpuGeometry_t &geo, bool opaque ) {
	std::unordered_map<int, nvrhi::rt::AccelStructHandle>::iterator it = vkrt.staticBlas.find( slot );
	if ( it != vkrt.staticBlas.end() ) {
		return it->second;
	}
	nvrhi::rt::GeometryDesc geometry = VK_BlasGeometry( geo, opaque );
	const bool micromap = VK_Micromap_Attach( slot, geometry );	// Code Modification - Opacity Micromaps
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName( "static BLAS" );
	desc.addBottomLevelGeometry( geometry );
	// Code Modification - Ray Tracing Memory: + AllowCompaction
	const bool compact = VK_BlasCompact_Enabled();
	desc.setBuildFlags( compact ? ( nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowCompaction )
		: nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
	// End of Code Modification - Ray Tracing Memory
	// Code Modification - Opacity Micromaps: another instance of the mesh may have a different picture
	if ( micromap ) {
		desc.setBuildFlags( desc.buildFlags | nvrhi::rt::AccelStructBuildFlags::AllowDisableOMMs );
	}
	// End of Code Modification - Opacity Micromaps
	nvrhi::rt::AccelStructHandle as = vkr.device->createAccelStruct( desc );
	if ( !as ) {
		return NULL;
	}
	vkrt.staticBlas[slot] = as;
	vkBlasBuild_t build = { as, geometry, desc.buildFlags };
	vkrt.builds.push_back( build );
	// Code Modification - Ray Tracing Memory
	if ( compact ) {
		VK_BlasCompact_Add( slot, as );
	}
	// End of Code Modification - Ray Tracing Memory
	return as;
}

// Code Modification - Animated Geometry: this frame slot's BLAS of an animated entity surface, refit when the
// topology is the one it was built with, else built anew. Another view of the same frame reuses it as is
// (same pose). NULL when r_vkBlasRefit is off, so the caller uses the per frame pool.
static nvrhi::rt::IAccelStruct *VK_RefitBlas( uint64_t key, uint64_t version, const vkGpuGeometry_t &geo ) {
	if ( !key || !r_vkBlasRefit.GetBool() ) {
		return NULL;
	}
	// Code Modification - Monster Crowds
	vkRefitGroup_t &group = vkrt.refitBlas[key];
	if ( group.current >= 0 && group.lastSerial == vkr.frameSerial ) {
		return group.entries[group.current].as;
	}
	group.lastSerial = vkr.frameSerial;
	// the one with this pose, else one that no frame in flight uses; one more than those frames always has a free one
	int pick = -1;
	for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
		const vkRefitBlas_t &e = group.entries[i];
		if ( e.as && version != 0 && e.version == version && e.numVerts == geo.numVerts && e.numIndexes == geo.numIndexes ) {
			pick = i;
			break;
		}
		if ( e.as && e.lastSerial + VK_MAX_FRAMES > vkr.frameSerial ) {
			continue;
		}
		if ( pick < 0 || ( e.as && !group.entries[pick].as ) ) {
			pick = i;
		}
	}
	group.current = -1;
	if ( pick < 0 ) {
		return NULL;
	}
	vkRefitBlas_t &entry = group.entries[pick];
	// End of Code Modification - Monster Crowds
	// Code Modification - Kept Pose Streaming: the snapshot this slot's BLAS was built from is unchanged (a
	// corpse at rest), so it is used as it is, without a refit
	if ( entry.as && version != 0 && entry.version == version && entry.numVerts == geo.numVerts && entry.numIndexes == geo.numIndexes ) {
		entry.lastSerial = vkr.frameSerial;
		group.current = pick;
		return entry.as;
	}
	// End of Code Modification - Kept Pose Streaming
	// Code Modification - Changing Meshes: blood and torn flesh change their triangles all the time, and the key
	// with them. Each change got a new BLAS here (20 to 40 per frame with one bleeding monster, each with memory of
	// its own from the driver, dropped a few frames later). A mesh starts in the per frame pool, which allocates
	// nothing once it is warm, and gets a BLAS to refit when it has kept its triangles for a while.
	// The first builds are also spread over frames, because everything a blast tore settles at the same time.
	const bool firstBuild = !entry.as;
	if ( firstBuild ) {
		const uint32_t tris = geo.numIndexes / 3;
		if ( ++group.seen < VK_REFIT_AFTER || ( vkrt.firstBuildTris > 0 && vkrt.firstBuildTris + tris > VK_REFIT_FIRST_TRIS ) ) {
			return NULL;
		}
		vkrt.firstBuildTris += tris;
	}
	// End of Code Modification - Changing Meshes
	nvrhi::rt::GeometryDesc geometry = VK_BlasGeometry( geo, true );
	geometry.setFlags( nvrhi::rt::GeometryFlags::None );
	const nvrhi::rt::AccelStructBuildFlags base = nvrhi::rt::AccelStructBuildFlags::AllowUpdate
		| nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;
	bool update = entry.as && entry.numVerts == geo.numVerts && entry.numIndexes == geo.numIndexes
		&& entry.refits < r_vkBlasRefitRebuild.GetInteger();
	if ( !entry.as || entry.numVerts != geo.numVerts || entry.numIndexes != geo.numIndexes ) {
		nvrhi::rt::AccelStructDesc desc;
		desc.setDebugName( "animated BLAS" );
		desc.addBottomLevelGeometry( geometry );
		desc.setBuildFlags( base );
		entry.as = vkr.device->createAccelStruct( desc );
		entry.numVerts = geo.numVerts;
		entry.numIndexes = geo.numIndexes;
		if ( !entry.as ) {
			entry.version = 0;
			return NULL;
		}
	}
	// Code Modification - Cheaper Monsters: monsters that came into view together would all reach
	// r_vkBlasRefitRebuild in the same frame, a hitch every 30 frames; a start value from the key spreads them out
	if ( update ) {
		entry.refits++;
	} else if ( firstBuild ) {	// Code Modification - Changing Meshes: lastSerial is set before the first build now
		entry.refits = (int)( ( key >> 32 ) % (uint64_t)r_vkBlasRefitRebuild.GetInteger() );
	} else {
		entry.refits = 0;
	}
	// End of Code Modification - Cheaper Monsters
	entry.lastSerial = vkr.frameSerial;
	entry.version = version;	// Code Modification - Kept Pose Streaming
	group.current = pick;
	vkBlasBuild_t build = { entry.as, geometry, update ? ( base | nvrhi::rt::AccelStructBuildFlags::PerformUpdate ) : base };
	vkrt.builds.push_back( build );
	return entry.as;
}

// the BLASes of entities that left the view (or died and settled) for a few frames are dropped; NVRHI keeps
// each alive until the command lists that use it have finished
static void VK_EvictRefitBlas( void ) {
	std::unordered_map<uint64_t, vkRefitGroup_t> &pool = vkrt.refitBlas;
	const uint64_t keepFrames = 8 * VK_MAX_FRAMES;
	for ( std::unordered_map<uint64_t, vkRefitGroup_t>::iterator it = pool.begin(); it != pool.end(); ) {
		if ( it->second.lastSerial + keepFrames < vkr.frameSerial ) {
			it = pool.erase( it );
		} else {
			++it;
		}
	}
}
// End of Code Modification - Animated Geometry

static void VK_BlasPass( nvrhi::ICommandList *cmd, void * ) {
	VK_Micromap_Record( cmd );	// Code Modification - Opacity Micromaps: the BLASes below read them
	// Code Modification - Cheaper Monsters: all transitions first, then the builds with nothing between them.
	// Safe because a BLAS is in the list at most once and every build gets scratch memory of its own.
	const bool batch = r_vkBlasBatch.GetBool() && vkrt.builds.size() > 1;
	if ( batch ) {
		nvrhi::IBuffer *lastVertices = NULL, *lastIndexes = NULL;
		for ( size_t i = 0; i < vkrt.builds.size(); i++ ) {
			const vkBlasBuild_t &b = vkrt.builds[i];
			const nvrhi::rt::GeometryTriangles &tris = b.geometry.geometryData.triangles;
			if ( tris.vertexBuffer != lastVertices ) {
				lastVertices = tris.vertexBuffer;
				cmd->setBufferState( lastVertices, nvrhi::ResourceStates::AccelStructBuildInput );
			}
			if ( tris.indexBuffer != lastIndexes ) {
				lastIndexes = tris.indexBuffer;
				cmd->setBufferState( lastIndexes, nvrhi::ResourceStates::AccelStructBuildInput );
			}
			cmd->setAccelStructState( b.as, nvrhi::ResourceStates::AccelStructWrite );
		}
		cmd->commitBarriers();
		cmd->setEnableAutomaticBarriers( false );
	}
	// End of Code Modification - Cheaper Monsters
	for ( size_t i = 0; i < vkrt.builds.size(); i++ ) {
		const vkBlasBuild_t &b = vkrt.builds[i];
		cmd->buildBottomLevelAccelStruct( b.as, &b.geometry, 1, b.flags );	// Code Modification - Animated Geometry: per build flags
	}
	// Code Modification - Cheaper Monsters
	if ( batch ) {
		cmd->setEnableAutomaticBarriers( true );
	}
	// End of Code Modification - Cheaper Monsters
	VK_BlasCompact_Record( cmd );	// Code Modification - Ray Tracing Memory
}

static void VK_TlasPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->buildTopLevelAccelStruct( vkrt.frameTlas, vkrt.instances.data(), vkrt.instances.size(),
		nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

int VK_RT_AddPasses( int scenePass ) {
	vkrt.builds.clear();
	vkrt.instances.clear();
	if ( !vkrt.initialized || !r_vkRayTracing.GetBool() || scenePass < 0 ) {
		vkrt.builtTlas = NULL;
		return -1;
	}

	VK_EvictRefitBlas();	// Code Modification - Animated Geometry
	VK_BlasCompact_BeginView();	// Code Modification - Ray Tracing Memory: before the instances take their BLASes
	VK_Micromap_BeginView();	// Code Modification - Opacity Micromaps

	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuGeometry_t> &geometries = VK_Scene_GeometryTable();
	// Code Modification - Changing Meshes
	vkrt.firstBuildTris = 0;
	std::unordered_map<uint32_t, vkDynamicBlasPool_t> &dynamicPools = vkrt.dynamicBlas[vkr.frameIndex];
	for ( std::unordered_map<uint32_t, vkDynamicBlasPool_t>::iterator it = dynamicPools.begin(); it != dynamicPools.end(); ++it ) {
		it->second.used = 0;
		// entries are handed out from the front, so the ones no longer needed collect at the end
		while ( !it->second.entries.empty() && it->second.entries.back().lastSerial + 300 < vkr.frameSerial ) {
			it->second.entries.pop_back();
		}
	}
	// End of Code Modification - Changing Meshes
	std::unordered_map<uint32_t, nvrhi::rt::IAccelStruct *> frameDynamic;	// geometry index -> this frame's BLAS
	for ( size_t i = 0; i < instances.size(); i++ ) {
		const vkGpuInstance_t &inst = instances[i];
		if ( !( inst.flags & ( VK_INSTANCE_OPAQUE | VK_INSTANCE_PERFORATED ) ) || ( inst.flags & VK_INSTANCE_DECAL ) ) {
			continue;	// translucent surfaces and decals don't block light
		}
		if ( inst.geometry >= geometries.size() ) {
			continue;
		}
		const vkGpuGeometry_t &geo = geometries[inst.geometry];
		if ( geo.numIndexes < 3 || geo.numVerts == 0 ) {
			continue;
		}
		bool opaque = ( inst.flags & VK_INSTANCE_PERFORATED ) == 0;
		nvrhi::rt::IAccelStruct *blas = NULL;
		vkMicromapUse_t micromap = VK_MICROMAP_NONE;	// Code Modification - Opacity Micromaps
		if ( geo.flags & VK_GEOMETRY_DYNAMIC ) {
			std::unordered_map<uint32_t, nvrhi::rt::IAccelStruct *>::iterator it = frameDynamic.find( inst.geometry );
			if ( it != frameDynamic.end() ) {
				blas = it->second;
			} else {
				// Code Modification - Animated Geometry: skinned meshes refit their own BLAS
				blas = VK_RefitBlas( VK_Scene_GeometryRefitKey( (int)inst.geometry ), VK_Scene_GeometryRefitVersion( (int)inst.geometry ), geo );	// Code Modification - Kept Pose Streaming: + version
				if ( !blas ) {
				// End of Code Modification - Animated Geometry
				blas = VK_DynamicBlas( geo );
				if ( blas ) {
					vkBlasBuild_t build = { blas, VK_BlasGeometry( geo, true ), nvrhi::rt::AccelStructBuildFlags::PreferFastBuild };
					build.geometry.setFlags( nvrhi::rt::GeometryFlags::None );
					vkrt.builds.push_back( build );
				}
				}	// Code Modification - Animated Geometry
				frameDynamic[inst.geometry] = blas;
			}
		} else {
			int slot = VK_Scene_GeometrySlot( (int)inst.geometry );
			if ( slot < 0 ) {
				continue;
			}
			// Code Modification - Opacity Micromaps: a new one is part of the BLAS, so that is built again
			if ( !opaque ) {
				bool rebuild;
				micromap = VK_Micromap_Instance( slot, inst, geo, rebuild );
				if ( rebuild ) {
					VK_RT_DropStaticBlas( slot );
				}
			}
			// End of Code Modification - Opacity Micromaps
			// the geometry flag only matters for the any hit candidates; instance flags decide per instance
			blas = VK_StaticBlas( slot, geo, false );
		}
		if ( !blas ) {
			continue;
		}

		nvrhi::rt::InstanceDesc desc;
		memcpy( desc.transform, inst.model, sizeof( desc.transform ) );
		desc.instanceID = (uint32_t)i;		// the scene instance: the shaders' alpha test reads it
		desc.instanceMask = ( ( inst.flags & VK_INSTANCE_CASTS_SHADOWS ) ? VK_RT_MASK_SHADOW : 0 )
			| ( ( inst.flags & VK_INSTANCE_RT_ONLY ) ? 0 : VK_RT_MASK_VISIBLE )
			// Code Modification - Vulkan Renderer Stage 7b: what particles collide with
			| ( ( inst.flags & ( VK_INSTANCE_TRANSLUCENT | VK_INSTANCE_WEAPON | VK_INSTANCE_MODEL_HACK | VK_INSTANCE_DECAL | VK_INSTANCE_GLASS_ONLY ) ) ? 0 : VK_RT_MASK_SOLID )
			// Code Modification - Glass Reflections: the view weapon hangs in the air without its owner
			| ( ( inst.flags & ( VK_INSTANCE_WEAPON | VK_INSTANCE_MODEL_HACK | VK_INSTANCE_NOT_MIRRORED ) ) ? 0 : VK_RT_MASK_GLASS )
			| ( ( inst.flags & VK_INSTANCE_GLASS_SHADOW ) ? VK_RT_MASK_GLASS_SHADOW : 0 )
			// Code Modification - Lumen GI
			| ( ( inst.flags & VK_INSTANCE_GI_WORLD ) ? VK_RT_MASK_GI_WORLD : 0 )
			| ( ( inst.flags & VK_INSTANCE_GI_SHADOW ) ? VK_RT_MASK_GI_SHADOW : 0 );
			// End of Code Modification - Lumen GI
			// End of Code Modification - Glass Reflections
		// Code Modification - Quake 4 Vulkan: world geometry also answers lights that only take world shadows,
		// and an entity past its renderEntity_t::q4.shadowLODDistance casts no shadow (it is still seen by
		// reflections and GI)
		if ( desc.instanceMask & VK_RT_MASK_SHADOW ) {
			const viewEntity_t *space = VK_Scene_InstanceSpace( (int)i );
			if ( space && space->hModel && space->hModel->IsStaticWorldModel() ) {
				desc.instanceMask |= VK_RT_MASK_WORLD_SHADOW;
			} else if ( space && space->q4ShadowLODDistance > 0.0f && backEnd.viewDef
				&& ( space->origin - backEnd.viewDef->renderView.vieworg ).LengthSqr()
					> space->q4ShadowLODDistance * space->q4ShadowLODDistance ) {
				desc.instanceMask &= ~VK_RT_MASK_SHADOW;
			}
		}
		// End of Code Modification - Quake 4 Vulkan
		desc.instanceContributionToHitGroupIndex = 0;
		// Doom 3 shadows don't depend on facing (shadow volumes cap both sides)
		// Code Modification - Alpha Textures: surfaces with a reversed copy in the same plane keep triangle culling, which only
		// the closest hit rays ask for (RT_CLOSEST_HIT_FLAGS in rt_shadow.glsl), shadow rays still see both sides
		desc.flags = ( inst.flags & VK_INSTANCE_BACK_TWIN ) ? nvrhi::rt::InstanceFlags::None : nvrhi::rt::InstanceFlags::TriangleCullDisable;
		desc.flags = desc.flags | ( opaque ? nvrhi::rt::InstanceFlags::ForceOpaque : nvrhi::rt::InstanceFlags::ForceNonOpaque );
		// Code Modification - Opacity Micromaps: "non opaque" would send the solid parts to the shader too, the BLAS isn't
		// marked opaque itself. An instance the states weren't made for must not use them.
		if ( micromap == VK_MICROMAP_USE ) {
			desc.flags = ( inst.flags & VK_INSTANCE_BACK_TWIN ) ? nvrhi::rt::InstanceFlags::None : nvrhi::rt::InstanceFlags::TriangleCullDisable;
		} else if ( micromap == VK_MICROMAP_IGNORE ) {
			desc.flags = desc.flags | nvrhi::rt::InstanceFlags::DisableOMMs;
		}
		// End of Code Modification - Opacity Micromaps
		// End of Code Modification - Alpha Textures
		desc.bottomLevelAS = blas;
		vkrt.instances.push_back( desc );
	}
	if ( vkrt.instances.empty() ) {
		vkrt.builtTlas = NULL;
		return -1;
	}

	// this frame slot's TLAS, grown as needed
	int slot = vkr.frameIndex;
	if ( !vkrt.tlas[slot] || vkrt.tlasCapacity[slot] < vkrt.instances.size() ) {
		uint32_t capacity = VK_RoundUpPow2( (uint32_t)vkrt.instances.size() );
		nvrhi::rt::AccelStructDesc desc;
		desc.setDebugName( "TLAS" );
		desc.setIsTopLevel( true );
		desc.setTopLevelMaxInstances( capacity );
		desc.setBuildFlags( nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
		vkrt.tlas[slot] = vkr.device->createAccelStruct( desc );
		vkrt.tlasCapacity[slot] = vkrt.tlas[slot] ? capacity : 0;
		if ( !vkrt.tlas[slot] ) {
			vkrt.builtTlas = NULL;
			return -1;
		}
	}
	vkrt.frameTlas = vkrt.tlas[slot];
	vkrt.builtTlas = vkrt.frameTlas;

	// Code Modification - Ray Tracing Statistics
	if ( r_vkShowBlas.GetBool() ) {
		int staticBuilds = 0, dynamicBuilds = 0, refits = 0, animatedBuilds = 0;
		uint64_t staticTris = 0, dynamicTris = 0, refitTris = 0;
		for ( size_t i = 0; i < vkrt.builds.size(); i++ ) {
			const nvrhi::rt::GeometryTriangles &t = vkrt.builds[i].geometry.geometryData.triangles;
			// Code Modification - Animated Geometry: refits and full builds of the animated BLASes
			const nvrhi::rt::AccelStructBuildFlags f = vkrt.builds[i].flags;
			if ( ( f & nvrhi::rt::AccelStructBuildFlags::AllowUpdate ) != nvrhi::rt::AccelStructBuildFlags::None ) {
				if ( ( f & nvrhi::rt::AccelStructBuildFlags::PerformUpdate ) != nvrhi::rt::AccelStructBuildFlags::None ) {
					refits++;
				} else {
					animatedBuilds++;
				}
				refitTris += t.indexCount / 3;
				continue;
			}
			// End of Code Modification - Animated Geometry
			if ( f == nvrhi::rt::AccelStructBuildFlags::PreferFastBuild ) {
				dynamicBuilds++;
				dynamicTris += t.indexCount / 3;
			} else {
				staticBuilds++;
				staticTris += t.indexCount / 3;
			}
		}
		common->Printf( "BLAS %s view: %d static builds (%llu tris), %d dynamic builds (%llu tris), %d instances, %d static BLASes kept\n",
			VK_Backend_IsHistoryView() ? "main" : "sub", staticBuilds, (unsigned long long)staticTris, dynamicBuilds,
			(unsigned long long)dynamicTris, (int)vkrt.instances.size(), (int)vkrt.staticBlas.size() );
		// Code Modification - Animated Geometry
		common->Printf( "BLAS %s view: animated %d refits + %d full builds (%llu tris), %d animated BLASes kept\n",
			VK_Backend_IsHistoryView() ? "main" : "sub", refits, animatedBuilds, (unsigned long long)refitTris,
			(int)vkrt.refitBlas.size() );
		VK_BlasCompact_Print();	// Code Modification - Ray Tracing Memory
		VK_Micromap_Print();	// Code Modification - Opacity Micromaps
		// End of Code Modification - Animated Geometry
	}
	// End of Code Modification - Ray Tracing Statistics

	// BLAS builds read the scene pools the scene pass uploads; the TLAS reads the BLASes
	int blasPass = -1;
	const bool compacting = VK_BlasCompact_EndView();	// Code Modification - Ray Tracing Memory
	if ( !vkrt.builds.empty() || compacting || VK_Micromap_HasWork() ) {	// Code Modification - Opacity Micromaps: + HasWork
		// Code Modification - Async BLAS Builds
		const bool async = r_vkAsyncBlas.GetBool() && vkr.asyncCompute && !VK_Micromap_HasWork();	// micromaps sample textures the graphics queue owns
		blasPass = VK_Graph_AddPass( "BLAS builds", async ? VKQ_ASYNC : VKQ_GRAPHICS, VK_BlasPass, NULL );
		if ( async ) {
			VK_Graph_CountAsync( blasPass );
		}
		// End of Code Modification - Async BLAS Builds
		VK_Graph_DependsOn( blasPass, scenePass );
	}
	int tlasPass = VK_Graph_AddPass( "TLAS build", VKQ_ASYNC, VK_TlasPass, NULL );
	VK_Graph_DependsOn( tlasPass, scenePass );
	if ( blasPass >= 0 ) {
		VK_Graph_DependsOn( tlasPass, blasPass );
	}
	return tlasPass;
}
// End of Code Modification - Vulkan Renderer Stage 5 /////////////////////////////////////////////////
