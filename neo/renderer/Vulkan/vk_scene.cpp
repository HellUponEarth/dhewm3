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

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// GPU scene: geometry pools, per view instances and the instance culling pass. See "GPU scene" in
// vk_local.h.
//
// Why the CPU still builds the instance list: Doom 3's front end already decides per area / portal
// which entities and surfaces a view can see, and it hands every surface over as a drawSurf. That is
// cheap and keeps game code (GUIs, subviews, weapon models, depth hacks) working unchanged. The CPU
// only copies a transform and two indexes per surface; bounds tests, occlusion and everything per
// triangle runs on the GPU.
//
// Static geometry is copied into device local pools once. The pools are fixed size ranges allocated
// first fit; a block freed by the vertex cache returns its ranges once every frame that could still
// read them finished. Geometry that changes every frame (CPU deforms, CPU skinning) is copied into the
// dynamic pool each frame.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>
#include <meshoptimizer.h>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/BlendLayers.h"
#include "renderer/VirtualTexture.h"	// Code Modification - Vulkan Renderer Stage 12

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Tessellation Ray Tracing Proxy: rebuilding the BLASes of a million tessellated triangles
// every frame took 20-31 ms of GPU time at 1080p with the remaster mod (RTX 4060 Ti). Tracing the base meshes
// (static BLASes, built once) costs nothing per frame; the displacement's own small shadows are lost.
idCVar r_vkTessRayTrace( "r_vkTessRayTrace", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: ray trace tessellated surfaces as displaced (rebuilds their BLASes every frame, very "
	"expensive) instead of their base meshes" );
// End of Code Modification - Tessellation Ray Tracing Proxy
idCVar r_vkSceneVertexMB( "r_vkSceneVertexMB", "256", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static vertex pool of the GPU scene in MB (needs vid_restart)", 16, 4096 );
idCVar r_vkSceneIndexMB( "r_vkSceneIndexMB", "96", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static index pool of the GPU scene in MB (needs vid_restart)", 8, 2048 );
idCVar r_vkSceneMeshletMB( "r_vkSceneMeshletMB", "160", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the meshlet pools of the GPU scene in MB (needs vid_restart)", 16, 4096 );
// Code Modification - Animated Geometry: an animated model (md5 monsters and characters) gets a new vertex
// cache block from the front end every frame it moves. Each was copied into the static pools, had meshlets built
// on the CPU and got a new trace optimised static BLAS: 174 full BLAS builds a frame, 26-120 ms of GPU with 33
// zombies on screen (delta1, 2026-12-23). Such blocks are streamed like dynamic geometry instead (fast build BLAS,
// no meshlets); a model that stops moving (a corpse at rest) keeps its block and goes static after two frames.
// Their BLASes are refit, not rebuilt, from frame to frame (r_vkBlasRefit in vk_raytrace.cpp).
// 0 = register every static block, as before.
idCVar r_vkStreamAnimated( "r_vkStreamAnimated", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"stream the geometry of animated models that changed in the last two frames instead of copying it into the static pools" );
// End of Code Modification - Animated Geometry
idCVar r_vkShowScene( "r_vkShowScene", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print GPU scene statistics every frame (visible count lags a few frames)" );

// Code Modification - Displacement Tessellation: vkRange_t and vkRangeAllocator moved to vk_local.h (the
// tessellation pass keeps its topology pool with the same allocator)

// a static geometry slot (one vertex cache block with the index list it was first drawn with)
typedef struct {
	bool			inUse;
	vkRange_t		vertexes;
	vkRange_t		indexes;
	vkRange_t		meshlets;		// empty when the meshlet pools were full: drawn as linear clusters
	vkRange_t		meshletVerts;
	vkRange_t		meshletTris;
	const void *	indexSource;	// the index data it was registered with; another list is dynamic
	int				numIndexes;
	idBounds		bounds;
	uint64_t		freedSerial;	// frame that freed it; ranges return once that frame finished
} vkStaticGeometry_t;

typedef struct {
	float			rows[12];
	uint64_t		serial;			// frame it was last seen
} vkPrevTransform_t;

// a surface's identity across frames, for the last frame visibility of two phase occlusion culling
typedef struct {
	uint32_t		id;
	uint64_t		serial;			// last frame it was drawn
} vkPersistentId_t;

// vertCache_t::vkSceneGeometry holds slot | generation << VK_SLOT_GENERATION_SHIFT
const int VK_SLOT_GENERATION_SHIFT = 24;
const int VK_SLOT_GENERATION_MASK = 0x3f;
const int VK_SLOT_MASK = ( 1 << VK_SLOT_GENERATION_SHIFT ) - 1;

static struct {
	bool							initialized;
	int								generation;		// of the pools, changes with every shutdown

	// static pools
	nvrhi::BufferHandle				staticVertices;
	nvrhi::BufferHandle				staticIndexes;
	nvrhi::BufferHandle				meshlets;
	nvrhi::BufferHandle				meshletVertices;
	nvrhi::BufferHandle				meshletTriangles;
	vkRangeAllocator				vertexAlloc;
	vkRangeAllocator				indexAlloc;
	vkRangeAllocator				meshletAlloc;
	vkRangeAllocator				meshletVertAlloc;
	vkRangeAllocator				meshletTriAlloc;
	bool							meshletPoolFullWarned;
	idList<vkStaticGeometry_t>		slots;
	idList<int>						freeSlots;
	idList<int>						pendingFree;	// slots freed by the vertex cache, waiting for the GPU
	bool							poolFullWarned;

	// per view data, built on the main thread, uploaded by the upload pass
	std::vector<vkGpuInstance_t>	instances;
	std::vector<vkGpuSurface_t>		surfaces;		// Code Modification - Vulkan Renderer Stage 4: per instance
	std::vector<const viewEntity_t *>	instanceSpaces;	// Code Modification - Vulkan Renderer Stage 5: per instance
	std::vector<uint32_t>			decals;			// Code Modification - Vulkan Renderer Stage 4: decal instances
	std::vector<vkGpuGeometry_t>	geometries;
	std::vector<idDrawVert>			dynamicVertices;
	std::vector<uint32_t>			dynamicIndexes;
	std::unordered_map<int, int>	slotToGeometry;		// static slot -> index in geometries
	std::vector<int>				geometrySlots;		// Code Modification - Vulkan Renderer Stage 5: geometries -> static slot, -1 dynamic
	std::unordered_map<uint64_t, int>	deformedGeometry;	// Code Modification - GPU Deformation: ( static slot, space ) -> index in geometries
	// Code Modification - Displacement Tessellation: ( static slot, space, material ) -> index in geometries; the
	// tessellated copies' vertexes and indexes are counted from the start of the view's tessellation area,
	// which follows the CPU written part of the dynamic pool (so it is never uploaded from the CPU)
	std::unordered_map<uint64_t, int>	tessGeometry;
	std::vector<int>				tessGeometries;		// geometries whose ranges are relative to the area
	std::unordered_map<int, int>	tessBaseSlot;		// Code Modification - Tessellation Ray Tracing Proxy: tessellated geometry -> its static slot
	uint32_t						tessVertexes;
	// Code Modification - Animated Geometry: streamed blocks of animated models this view, so a surface drawn
	// again (shadow casters, other passes) shares one copy, and the refit identity of each such geometry
	std::unordered_map<const vertCache_t *, int>	freshAnimated;		// block -> index in geometries
	std::unordered_map<int, uint64_t>	refitKeys;			// index in geometries -> ( entity, surface ) identity
	std::unordered_map<int, uint64_t>	refitVersions;		// Code Modification - Kept Pose Streaming: index in geometries -> source snapshot
	// End of Code Modification - Animated Geometry
	uint32_t						tessIndexes;
	// End of Code Modification - Displacement Tessellation
	std::unordered_map<uint64_t, int>	lodGeometry;	// Code Modification - Tessellation LOD: ( static slot, level ) -> index in geometries

	nvrhi::BufferHandle				instanceBuffer;
	nvrhi::BufferHandle				surfaceBuffer;	// Code Modification - Vulkan Renderer Stage 4
	nvrhi::BufferHandle				geometryBuffer;
	nvrhi::BufferHandle				dynamicVertexBuffer;
	nvrhi::BufferHandle				dynamicIndexBuffer;

	// last frame's transforms, by render entity index
	std::unordered_map<int, vkPrevTransform_t> prevTransforms;
	uint64_t						lastViewSerial;

	// persistent surface ids: key (entity, material, occurrence) -> id
	std::unordered_map<uint64_t, vkPersistentId_t> persistentIds;
	idList<uint32_t>				freeIds;
	uint32_t						nextId;
	std::unordered_map<uint64_t, int> occurrences;	// per view scratch

	vkSceneStats_t					stats;
} vks;

/*
================================================================================================

	Buffers

================================================================================================
*/

static nvrhi::BufferHandle VK_CreateSceneBuffer( const char *name, uint64_t bytes, uint32_t stride, bool vertex, bool index, bool uav ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.debugName = name;
	desc.isVertexBuffer = vertex;
	desc.isIndexBuffer = index;
	desc.canHaveUAVs = uav;
	desc.canHaveRawViews = true;
	// the pools are inputs of the ray tracing acceleration structures (BLAS builds and refits)
	desc.isAccelStructBuildInput = vertex || index;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;	// shared by passes in different command lists (vk_local.h)
	return vkr.device->createBuffer( desc );
}

// makes sure a per view buffer holds bytes; recreated larger (with headroom) when it doesn't. A buffer
// still read by a frame in flight is kept alive by NVRHI until that frame finished.
// Code Modification - Tessellation Culling: the budget sizes the fixed tessellation pool
extern idCVar r_vkTessMaxVertices;
extern idCVar r_vkTessMaxTriangles;
// End of Code Modification - Tessellation Culling

// Code Modification - Tessellation Culling: fixedBytes is a fixed size area (the tessellation pool) that gets no headroom
static void VK_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride, bool vertex, bool index, bool uav, uint64_t fixedBytes = 0 ) {
	bytes = Max( bytes, (uint64_t)stride * 256 );
	if ( buffer && buffer->getDesc().byteSize >= bytes + fixedBytes ) {
		return;
	}
	uint64_t size = bytes + bytes / 2 + fixedBytes;
// End of Code Modification - Tessellation Culling
	size = ( size + 65535 ) & ~(uint64_t)65535;
	buffer = VK_CreateSceneBuffer( name, size, stride, vertex, index, uav );
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

void VK_Scene_Init( void ) {
	if ( !vkr.device ) {
		return;
	}
	uint32_t numVerts = (uint32_t)( (uint64_t)r_vkSceneVertexMB.GetInteger() * 1024 * 1024 / sizeof( idDrawVert ) );
	uint32_t numIndexes = (uint32_t)( (uint64_t)r_vkSceneIndexMB.GetInteger() * 1024 * 1024 / sizeof( uint32_t ) );
	vks.staticVertices = VK_CreateSceneBuffer( "scene static vertices", (uint64_t)numVerts * sizeof( idDrawVert ), sizeof( idDrawVert ), true, false, false );
	vks.staticIndexes = VK_CreateSceneBuffer( "scene static indexes", (uint64_t)numIndexes * sizeof( uint32_t ), sizeof( uint32_t ), false, true, false );
	vks.vertexAlloc.Init( numVerts );
	vks.indexAlloc.Init( numIndexes );

	// the meshlet budget is split: about 1 meshlet per 100 triangles, 0.75 vertex entries and 1 triangle
	// entry per triangle; sized from the MB budget with those ratios
	uint64_t meshletBytes = (uint64_t)r_vkSceneMeshletMB.GetInteger() * 1024 * 1024;
	uint64_t perTri = sizeof( vkGpuMeshlet_t ) / 100 + 3 + sizeof( uint32_t );	// ~ bytes per triangle
	uint32_t numTris = (uint32_t)( meshletBytes / perTri );
	uint32_t numMeshlets = numTris / 100 + 1024;
	uint32_t numMeshletVerts = numTris;		// generous: a meshlet's vertexes <= its triangles + 2
	vks.meshlets = VK_CreateSceneBuffer( "scene meshlets", (uint64_t)numMeshlets * sizeof( vkGpuMeshlet_t ), sizeof( vkGpuMeshlet_t ), false, false, false );
	vks.meshletVertices = VK_CreateSceneBuffer( "scene meshlet vertices", (uint64_t)numMeshletVerts * sizeof( uint32_t ), sizeof( uint32_t ), false, false, false );
	vks.meshletTriangles = VK_CreateSceneBuffer( "scene meshlet triangles", (uint64_t)numTris * sizeof( uint32_t ), sizeof( uint32_t ), false, false, false );
	vks.meshletAlloc.Init( numMeshlets );
	vks.meshletVertAlloc.Init( numMeshletVerts );
	vks.meshletTriAlloc.Init( numTris );
	vks.meshletPoolFullWarned = false;
	vks.persistentIds.clear();
	vks.freeIds.Clear();
	vks.nextId = 0;
	vks.slots.Clear();
	vks.freeSlots.Clear();
	vks.pendingFree.Clear();
	vks.poolFullWarned = false;
	vks.prevTransforms.clear();
	vks.lastViewSerial = 0;
	memset( &vks.stats, 0, sizeof( vks.stats ) );
	vks.initialized = true;
}

void VK_Scene_Shutdown( void ) {
	vks.initialized = false;
	vks.instanceBuffer = nullptr;
	vks.surfaceBuffer = nullptr;	// Code Modification - Vulkan Renderer Stage 4
	vks.geometryBuffer = nullptr;
	vks.dynamicVertexBuffer = nullptr;
	vks.dynamicIndexBuffer = nullptr;
	vks.staticVertices = nullptr;
	vks.staticIndexes = nullptr;
	vks.meshlets = nullptr;
	vks.meshletVertices = nullptr;
	vks.meshletTriangles = nullptr;
	vks.persistentIds.clear();
	vks.freeIds.Clear();
	vks.occurrences.clear();
	vks.slots.Clear();
	vks.freeSlots.Clear();
	vks.pendingFree.Clear();
	vks.prevTransforms.clear();
	vks.instances.clear();
	vks.instanceSpaces.clear();	// Code Modification - Vulkan Renderer Stage 5
	vks.surfaces.clear();	// Code Modification - Vulkan Renderer Stage 4
	vks.decals.clear();		// Code Modification - Vulkan Renderer Stage 4
	vks.geometries.clear();
	vks.geometrySlots.clear();	// Code Modification - Vulkan Renderer Stage 5
	vks.freshAnimated.clear();	// Code Modification - Animated Geometry
	vks.refitKeys.clear();		// Code Modification - Animated Geometry
	vks.refitVersions.clear();	// Code Modification - Kept Pose Streaming
	vks.dynamicVertices.clear();
	vks.dynamicIndexes.clear();
	vks.slotToGeometry.clear();

	// a vid_restart keeps the vertex cache, whose blocks still name slots of the old pools: a new
	// generation makes those names invalid (see VK_SlotOfBlock)
	vks.generation = ( vks.generation + 1 ) & VK_SLOT_GENERATION_MASK;
}

/*
================================================================================================

	Static geometry

================================================================================================
*/

// the slot a vertex cache block occupies in the current pools, -1 = none
static int VK_SlotOfBlock( int blockValue ) {
	if ( blockValue < 0 || ( ( blockValue >> VK_SLOT_GENERATION_SHIFT ) & VK_SLOT_GENERATION_MASK ) != vks.generation ) {
		return -1;
	}
	int slot = blockValue & VK_SLOT_MASK;
	if ( slot >= vks.slots.Num() || !vks.slots[slot].inUse ) {
		return -1;
	}
	return slot;
}

void VK_Scene_FreeCacheBlock( int blockValue ) {
	if ( !vks.initialized ) {
		return;
	}
	int geometrySlot = VK_SlotOfBlock( blockValue );
	if ( geometrySlot < 0 ) {
		return;
	}
	vks.slots[geometrySlot].inUse = false;
	vks.slots[geometrySlot].freedSerial = vkr.frameSerial;
	vks.pendingFree.Append( geometrySlot );
}

// returns ranges of freed slots whose last possible reader finished
static void VK_ReclaimSlots( void ) {
	for ( int i = 0; i < vks.pendingFree.Num(); ) {
		int slot = vks.pendingFree[i];
		vkStaticGeometry_t &geo = vks.slots[slot];
		if ( geo.freedSerial > vkr.completedSerial ) {
			i++;
			continue;
		}
		vks.vertexAlloc.Free( geo.vertexes );
		vks.indexAlloc.Free( geo.indexes );
		vks.meshletAlloc.Free( geo.meshlets );
		vks.meshletVertAlloc.Free( geo.meshletVerts );
		vks.meshletTriAlloc.Free( geo.meshletTris );
		VK_RT_FreeSlot( slot );		// Code Modification - Vulkan Renderer Stage 5: its BLAS goes too
		VK_Tess_FreeSlot( slot );	// Code Modification - Displacement Tessellation: its edge flags go too
		memset( &geo, 0, sizeof( geo ) );
		vks.freeSlots.Append( slot );
		vks.pendingFree.RemoveIndex( i );
	}
}

// Splits static geometry into meshlets (meshoptimizer) and uploads them: per meshlet the bounding sphere
// and normal cone for culling, its vertex list and its triangles as packed 8 bit local indexes. On
// failure (pools full) the ranges stay empty and the geometry is drawn as linear clusters.
static void VK_BuildMeshlets( const srfTriangles_t *tri, const void *verts, const void *indexes, const vkRange_t &vertexRange,
							  vkRange_t &meshletRange, vkRange_t &vertRange, vkRange_t &triRange ) {
	size_t numIndexes = (size_t)tri->numIndexes;
	size_t maxMeshlets = meshopt_buildMeshletsBound( numIndexes, VK_MESHLET_MAX_VERTS, VK_MESHLET_MAX_TRIS );
	std::vector<meshopt_Meshlet> meshlets( maxMeshlets );
	std::vector<unsigned int> meshletVertices( numIndexes );
	std::vector<unsigned char> meshletTriangles( numIndexes );
	// glIndex_t is a 32 bit int, the same bits as unsigned
	const unsigned int *ix = (const unsigned int *)indexes;
	const float *positions = (const float *)verts;		// idDrawVert::xyz is first
	size_t count = meshopt_buildMeshlets( meshlets.data(), meshletVertices.data(), meshletTriangles.data(), ix, numIndexes,
		positions, (size_t)tri->numVerts, sizeof( idDrawVert ), VK_MESHLET_MAX_VERTS, VK_MESHLET_MAX_TRIS, 0.25f );
	if ( count == 0 ) {
		return;
	}
	const meshopt_Meshlet &last = meshlets[count - 1];
	size_t totalVerts = last.vertex_offset + last.vertex_count;
	size_t totalTris = last.triangle_offset / 3 + last.triangle_count;

	if ( !vks.meshletAlloc.Alloc( (uint32_t)count, meshletRange ) ) {
		meshletRange.count = 0;
	} else if ( !vks.meshletVertAlloc.Alloc( (uint32_t)totalVerts, vertRange ) ) {
		vks.meshletAlloc.Free( meshletRange );
		meshletRange.count = 0;
	} else if ( !vks.meshletTriAlloc.Alloc( (uint32_t)totalTris, triRange ) ) {
		vks.meshletAlloc.Free( meshletRange );
		vks.meshletVertAlloc.Free( vertRange );
		meshletRange.count = 0;
	}
	if ( meshletRange.count == 0 ) {
		vertRange.count = 0;
		triRange.count = 0;
		if ( !vks.meshletPoolFullWarned ) {
			common->Warning( "Vulkan: GPU scene meshlet pool is full, raise r_vkSceneMeshletMB" );
			vks.meshletPoolFullWarned = true;
		}
		return;
	}

	std::vector<vkGpuMeshlet_t> gpuMeshlets( count );
	std::vector<uint32_t> packedTris( totalTris );
	for ( size_t i = 0; i < count; i++ ) {
		const meshopt_Meshlet &m = meshlets[i];
		meshopt_optimizeMeshlet( &meshletVertices[m.vertex_offset], &meshletTriangles[m.triangle_offset], m.triangle_count, m.vertex_count );
		// meshoptimizer's normal cone is for counter clockwise front faces; Doom 3 draws the clockwise side
		// of front sided materials, so the cone is computed with the winding reversed
		unsigned char reversed[VK_MESHLET_MAX_TRIS * 3];
		for ( unsigned int t = 0; t < m.triangle_count; t++ ) {
			const unsigned char *c = &meshletTriangles[m.triangle_offset + t * 3];
			reversed[t * 3 + 0] = c[0];
			reversed[t * 3 + 1] = c[2];
			reversed[t * 3 + 2] = c[1];
		}
		meshopt_Bounds b = meshopt_computeMeshletBounds( &meshletVertices[m.vertex_offset], reversed,
			m.triangle_count, positions, (size_t)tri->numVerts, sizeof( idDrawVert ) );
		vkGpuMeshlet_t &g = gpuMeshlets[i];
		g.vertexOffset = vertRange.first + m.vertex_offset;
		g.triangleOffset = triRange.first + m.triangle_offset / 3;
		g.vertexCount = m.vertex_count;
		g.triangleCount = m.triangle_count;
		for ( int k = 0; k < 3; k++ ) {
			g.sphere[k] = b.center[k];
			g.coneApex[k] = b.cone_apex[k];
			g.coneAxisCutoff[k] = b.cone_axis[k];
		}
		g.sphere[3] = b.radius;
		g.coneApex[3] = 0.0f;
		g.coneAxisCutoff[3] = b.cone_cutoff;
		for ( unsigned int t = 0; t < m.triangle_count; t++ ) {
			const unsigned char *c = &meshletTriangles[m.triangle_offset + t * 3];
			packedTris[m.triangle_offset / 3 + t] = (uint32_t)c[0] | ( (uint32_t)c[1] << 8 ) | ( (uint32_t)c[2] << 16 );
		}
	}

	nvrhi::ICommandList *cmd = VK_FrameList();
	cmd->writeBuffer( vks.meshlets, gpuMeshlets.data(), count * sizeof( vkGpuMeshlet_t ), (uint64_t)meshletRange.first * sizeof( vkGpuMeshlet_t ) );
	cmd->writeBuffer( vks.meshletVertices, meshletVertices.data(), totalVerts * sizeof( uint32_t ), (uint64_t)vertRange.first * sizeof( uint32_t ) );
	cmd->writeBuffer( vks.meshletTriangles, packedTris.data(), totalTris * sizeof( uint32_t ), (uint64_t)triRange.first * sizeof( uint32_t ) );
}

// copies a static block into the pools; -1 when they are full (the caller streams it instead)
static int VK_RegisterStatic( vertCache_t *block, const srfTriangles_t *tri, const void *verts, const void *indexes ) {
	vkRange_t vr, ir;
	if ( !vks.vertexAlloc.Alloc( (uint32_t)tri->numVerts, vr ) ) {
		if ( !vks.poolFullWarned ) {
			common->Warning( "Vulkan: GPU scene vertex pool is full, raise r_vkSceneVertexMB" );
			vks.poolFullWarned = true;
		}
		return -1;
	}
	if ( !vks.indexAlloc.Alloc( (uint32_t)tri->numIndexes, ir ) ) {
		vks.vertexAlloc.Free( vr );
		if ( !vks.poolFullWarned ) {
			common->Warning( "Vulkan: GPU scene index pool is full, raise r_vkSceneIndexMB" );
			vks.poolFullWarned = true;
		}
		return -1;
	}

	// uploads are recorded into the frame list, which executes in front of the frame graph
	nvrhi::ICommandList *cmd = VK_FrameList();
	cmd->writeBuffer( vks.staticVertices, verts, (size_t)tri->numVerts * sizeof( idDrawVert ), (uint64_t)vr.first * sizeof( idDrawVert ) );
	cmd->writeBuffer( vks.staticIndexes, indexes, (size_t)tri->numIndexes * sizeof( uint32_t ), (uint64_t)ir.first * sizeof( uint32_t ) );

	vkRange_t mr = { 0, 0 }, mvr = { 0, 0 }, mtr = { 0, 0 };
	VK_BuildMeshlets( tri, verts, indexes, vr, mr, mvr, mtr );

	int slot;
	if ( vks.freeSlots.Num() ) {
		slot = vks.freeSlots[vks.freeSlots.Num() - 1];
		vks.freeSlots.RemoveIndex( vks.freeSlots.Num() - 1 );
	} else {
		slot = vks.slots.Append( vkStaticGeometry_t() );
	}
	vkStaticGeometry_t &geo = vks.slots[slot];
	geo.inUse = true;
	geo.vertexes = vr;
	geo.indexes = ir;
	geo.meshlets = mr;
	geo.meshletVerts = mvr;
	geo.meshletTris = mtr;
	geo.indexSource = indexes;
	geo.numIndexes = tri->numIndexes;
	geo.bounds = tri->bounds;
	geo.freedSerial = 0;
	block->vkSceneGeometry = slot | ( vks.generation << VK_SLOT_GENERATION_SHIFT );
	return slot;
}

static void VK_SetGeometryBounds( vkGpuGeometry_t &g, const idBounds &b ) {
	for ( int i = 0; i < 3; i++ ) {
		g.boundsMin[i] = b[0][i];
		g.boundsMax[i] = b[1][i];
	}
}

// Code Modification - GPU Deformation: a wind deformed copy of a static geometry for one entity of this
// view: indexes copied into the dynamic pool, vertexes reserved there and written by deform.comp in the
// upload pass (vk_deform.cpp)
static int VK_DeformedGeometry( const drawSurf_t *surf, int slot, const void *indexes ) {
	const srfTriangles_t *tri = surf->geo;
	uint64_t key = ( (uint64_t)slot << 40 ) ^ (uint64_t)(uintptr_t)surf->space;
	std::unordered_map<uint64_t, int>::iterator it = vks.deformedGeometry.find( key );
	if ( it != vks.deformedGeometry.end() ) {
		return it->second;
	}
	const vkStaticGeometry_t &geo = vks.slots[slot];
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = (uint32_t)vks.dynamicVertices.size();
	g.numVerts = geo.vertexes.count;
	g.firstIndex = (uint32_t)vks.dynamicIndexes.size();
	g.numIndexes = (uint32_t)tri->numIndexes;
	// linear clusters: the meshlets' bounding spheres and normal cones don't follow the motion
	g.flags = VK_GEOMETRY_DYNAMIC | VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( (uint32_t)tri->numIndexes / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	idBounds bounds = geo.bounds;
	bounds.ExpandSelf( VK_Deform_MaxOffset( surf->material ) );
	VK_SetGeometryBounds( g, bounds );
	vks.dynamicVertices.resize( vks.dynamicVertices.size() + geo.vertexes.count );
	const glIndex_t *ix = (const glIndex_t *)indexes;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		vks.dynamicIndexes.push_back( (uint32_t)ix[i] );
	}
	VK_Deform_AddJob( surf->material, surf->space->modelMatrix, geo.bounds, geo.vertexes.first, g.firstVertex, geo.vertexes.count );
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );
	vks.deformedGeometry[key] = index;
	return index;
}
// End of Code Modification - GPU Deformation

// Code Modification - Displacement Tessellation: a tessellated, height map displaced copy of a static geometry
// for one entity of this view (vk_tessellation.cpp): vertexes and indexes reserved in the view's tessellation
// area and written by tess_vertices.comp / tess_indexes.comp in the upload pass. -1 = the surface is too far
// or the budget is spent: draw the original geometry.
static bool VK_IsGBufferDecal( const drawSurf_t *surf );
static uint32_t VK_TextureCode( idImage *image, idImage *fallback );

static int VK_TessellatedGeometry( const drawSurf_t *surf, int slot, const void *verts, const void *indexes ) {
	if ( VK_IsGBufferDecal( surf ) ) {
		return -1;	// decals sit on the surface below them; they are not displaced
	}
	uint64_t key = ( (uint64_t)slot << 40 ) ^ (uint64_t)(uintptr_t)surf->space ^ ( (uint64_t)(uintptr_t)surf->material << 1 );
	std::unordered_map<uint64_t, int>::iterator it = vks.tessGeometry.find( key );
	if ( it != vks.tessGeometry.end() ) {
		return it->second;
	}
	const vkStaticGeometry_t &geo = vks.slots[slot];
	idImage *height = surf->material->GetDisplacementImage();
	uint32_t heightCode = VK_TextureCode( height, globalImages->blackImage );	// loads it (Bind) before its size is read
	// Code Modification - Tessellation LOD: a level per base triangle (vk_tessellation.cpp); the output's ranges are
	// relative to the view's tessellation area
	vkTessOutput_t out;
	if ( !VK_Tess_Build( surf, slot, geo.bounds, geo.vertexes.first, geo.indexes.first, verts, (int)geo.vertexes.count, indexes,
			surf->geo->numIndexes, heightCode, height ? height->uploadWidth : 1, height ? height->uploadHeight : 1, out ) ) {
		vks.tessGeometry[key] = -1;
		return -1;
	}
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = out.firstVertex;
	g.numVerts = out.numVerts;
	g.firstIndex = out.firstIndex;
	g.numIndexes = out.numIndexes;
	// linear clusters: no meshlets are built for per view geometry
	g.flags = VK_GEOMETRY_DYNAMIC | VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( out.numIndexes / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	idBounds bounds = geo.bounds;
	bounds.ExpandSelf( out.maxOffset );
	VK_SetGeometryBounds( g, bounds );
	vks.tessVertexes = out.firstVertex + out.numVerts;
	vks.tessIndexes = out.firstIndex + out.numIndexes;
	// End of Code Modification - Tessellation LOD
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );
	vks.tessGeometries.push_back( index );
	vks.tessBaseSlot[index] = slot;	// Code Modification - Tessellation Ray Tracing Proxy
	vks.tessGeometry[key] = index;
	return index;
}

// Code Modification - Tessellation LOD: a simplified level of a static geometry, far from the camera: the slot's
// vertexes with a shorter index list from the static index pool (vk_tessellation.cpp keeps it per mesh shape).
// The ray tracing world uses the same level (its BLAS is keyed by slot and level), so shadows match what is drawn.
static int VK_LodGeometry( const drawSurf_t *surf, int slot, const void *verts, const void *indexes ) {
	// Code Modification - Quake 4 Vulkan: renderEntity_t::q4.suppressLOD keeps the full mesh
	if ( surf->space && surf->space->q4SuppressLOD ) {
		return -1;
	}
	// End of Code Modification - Quake 4 Vulkan
	if ( VK_IsGBufferDecal( surf ) ) {
		return -1;
	}
	const vkStaticGeometry_t &geo = vks.slots[slot];
	int lod;
	uint32_t firstIndex, count;
	if ( !VK_Lod_Select( surf, slot, geo.bounds, verts, (int)geo.vertexes.count, indexes, surf->geo->numIndexes, lod, firstIndex, count ) ) {
		return -1;
	}
	uint64_t key = (uint64_t)slot | ( (uint64_t)lod << 32 );
	std::unordered_map<uint64_t, int>::iterator it = vks.lodGeometry.find( key );
	if ( it != vks.lodGeometry.end() ) {
		return it->second;
	}
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = geo.vertexes.first;
	g.numVerts = geo.vertexes.count;
	g.firstIndex = firstIndex;
	g.numIndexes = count;
	g.flags = VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( count / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	VK_SetGeometryBounds( g, geo.bounds );
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( slot | ( lod << VK_SLOT_LOD_SHIFT ) );
	vks.lodGeometry[key] = index;
	return index;
}

bool VK_Scene_AllocIndexes( const uint32_t *indexes, uint32_t count, vkRange_t &range ) {
	if ( !vks.initialized || !vks.indexAlloc.Alloc( count, range ) ) {
		return false;
	}
	VK_FrameList()->writeBuffer( vks.staticIndexes, indexes, (size_t)count * sizeof( uint32_t ), (uint64_t)range.first * sizeof( uint32_t ) );
	return true;
}

// the caller makes sure no frame in flight still reads the range
void VK_Scene_FreeIndexes( const vkRange_t &range ) {
	if ( vks.initialized && range.count ) {
		vks.indexAlloc.Free( range );
	}
}
// End of Code Modification - Displacement Tessellation

// index of the surface's geometry in this view's table, -1 = nothing to draw
// Code Modification - Tessellation Ray Tracing Proxy: moved out of VK_SceneGeometry, which still uses it; the
// geometry table entry of a static slot, added once per view
static int VK_StaticGeometryIndex( int slot ) {
	std::unordered_map<int, int>::iterator it = vks.slotToGeometry.find( slot );
	if ( it != vks.slotToGeometry.end() ) {
		return it->second;
	}
	const vkStaticGeometry_t &geo = vks.slots[slot];
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = geo.vertexes.first;
	g.numVerts = geo.vertexes.count;
	g.firstIndex = geo.indexes.first;
	g.numIndexes = geo.indexes.count;
	if ( geo.meshlets.count ) {
		g.firstMeshlet = geo.meshlets.first;
		g.numMeshlets = geo.meshlets.count;
	} else {
		g.flags |= VK_GEOMETRY_LINEAR;
		g.numMeshlets = ( geo.indexes.count / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	}
	VK_SetGeometryBounds( g, geo.bounds );
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( slot );	// Code Modification - Vulkan Renderer Stage 5
	vks.slotToGeometry[slot] = index;
	return index;
}
// End of Code Modification - Tessellation Ray Tracing Proxy

// Code Modification - Animated Geometry: a block a dynamic model allocated in the last two frames (the back end
// may run a frame behind the front end with r_renderThread)
// Code Modification - Kept Pose Streaming: r_skipUnchangedPose keeps the skinned snapshot of an entity whose
// pose did not change (a corpse at rest), so its block grows old and the scene used to take it for a static
// mesh: copied into the static pools with meshlets, LOD levels and a static BLAS. Skinned surfaces never went
// down that path before, and resting corpses were reported vanishing on it (build 1224b). An entity the game
// still updates every frame stays on the animated path instead: streamed once per view as before, and its
// BLAS is reused without a refit while the snapshot is unchanged (vk_raytrace.cpp), so the saving of not
// re-skinning it is kept. An entity the game stopped updating ages into the static path as it always did.
static bool VK_IsKeptPoseBlock( const drawSurf_t *surf ) {
	const idRenderEntityLocal *def = surf->space ? surf->space->entityDef : NULL;
	if ( !def ) {
		return false;
	}
	const int since = tr.frameCount - def->keptPoseFrame;
	return since >= 0 && since <= 2;
}
// End of Code Modification - Kept Pose Streaming

static bool VK_IsFreshAnimatedBlock( const drawSurf_t *surf, const vertCache_t *block ) {
	if ( !r_vkStreamAnimated.GetBool() || !surf->space || !surf->space->hModel ) {
		return false;
	}
	if ( surf->space->hModel->IsDynamicModel() == DM_STATIC ) {
		return false;
	}
	const int age = tr.frameCount - block->allocFrame;
	return ( age >= 0 && age <= 2 ) || VK_IsKeptPoseBlock( surf );	// Code Modification - Kept Pose Streaming
}
// End of Code Modification - Animated Geometry

static int VK_SceneGeometry( const drawSurf_t *surf ) {
	const srfTriangles_t *tri = surf->geo;
	if ( !tri || !tri->ambientCache || tri->numVerts <= 0 || tri->numIndexes <= 0 ) {
		return -1;
	}
	vertCache_t *block = tri->ambientCache;
	const void *verts = vertexCache.Position( block );
	const void *indexes = tri->indexCache ? vertexCache.Position( tri->indexCache ) : tri->indexes;
	if ( !verts || !indexes ) {
		return -1;
	}

	// static: in the pools already, or copied there now
	// Code Modification - Decal Batching: a frame temp allocation that overflowed the temp area is a static
	// block freed at once (user cleared); it lives one frame, so it is streamed like the temp ones instead of
	// being copied into the static pools and given meshlets every frame.
	// Code Modification - Animated Geometry: + not a fresh block of an animated model
	// Code Modification - Kept Pose Streaming: + a kept snapshot ignores a static slot it may have got earlier
	const bool keptPose = r_vkStreamAnimated.GetBool() && VK_IsKeptPoseBlock( surf );
	if ( block->tag != TAG_TEMP && block->user != NULL && !keptPose && ( VK_SlotOfBlock( block->vkSceneGeometry ) >= 0 || !VK_IsFreshAnimatedBlock( surf, block ) ) ) {
	// End of Code Modification - Kept Pose Streaming
	// End of Code Modification - Animated Geometry
	// End of Code Modification - Decal Batching
		int slot = VK_SlotOfBlock( block->vkSceneGeometry );
		if ( slot < 0 ) {
			slot = VK_RegisterStatic( block, tri, verts, indexes );
		}
		if ( slot >= 0 && vks.slots[slot].indexSource == indexes && vks.slots[slot].numIndexes == tri->numIndexes ) {
			// Code Modification - GPU Deformation: sway / flutter materials draw a moved copy
			if ( surf->space && VK_Deform_Wanted( surf->material ) ) {
				return VK_DeformedGeometry( surf, slot, indexes );
			}
			// End of Code Modification - GPU Deformation
			// Code Modification - Displacement Tessellation: height mapped materials near the camera draw a
			// tessellated, displaced copy
			if ( VK_Tess_Wanted( surf ) ) {
				int tess = VK_TessellatedGeometry( surf, slot, verts, indexes );
				if ( tess >= 0 ) {
					return tess;
				}
			}
			// End of Code Modification - Displacement Tessellation
			// Code Modification - Tessellation LOD: far away, a simplified level with fewer triangles
			int lodGeometry = VK_LodGeometry( surf, slot, verts, indexes );
			if ( lodGeometry >= 0 ) {
				return lodGeometry;
			}
			// End of Code Modification - Tessellation LOD
			return VK_StaticGeometryIndex( slot );	// Code Modification - Tessellation Ray Tracing Proxy: shared with the proxies
		}
		// another index list over the same vertexes (or the pools are full): stream it
	}

	// Code Modification - Animated Geometry: one streamed copy per block and view. Without this every draw
	// surface of a skinned mesh (its shadow casters too) got a copy and a BLAS of its own: 2.3x the triangles
	// of the static path with 33 zombies on screen (delta1, 2026-12-23).
	const bool freshAnimated = block->tag != TAG_TEMP && block->user != NULL && VK_IsFreshAnimatedBlock( surf, block );
	if ( freshAnimated ) {
		std::unordered_map<const vertCache_t *, int>::const_iterator it = vks.freshAnimated.find( block );
		if ( it != vks.freshAnimated.end() && vks.geometries[it->second].numIndexes == (uint32_t)tri->numIndexes ) {
			return it->second;
		}
	}
	// End of Code Modification - Animated Geometry

	// dynamic: copied into this frame's dynamic pool
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = (uint32_t)vks.dynamicVertices.size();
	g.numVerts = (uint32_t)tri->numVerts;
	g.firstIndex = (uint32_t)vks.dynamicIndexes.size();
	g.numIndexes = (uint32_t)tri->numIndexes;
	g.flags = VK_GEOMETRY_DYNAMIC | VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( (uint32_t)tri->numIndexes / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	VK_SetGeometryBounds( g, tri->bounds );
	const idDrawVert *v = (const idDrawVert *)verts;
	vks.dynamicVertices.insert( vks.dynamicVertices.end(), v, v + tri->numVerts );
	const glIndex_t *ix = (const glIndex_t *)indexes;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		vks.dynamicIndexes.push_back( (uint32_t)ix[i] );
	}
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );	// Code Modification - Vulkan Renderer Stage 5
	// Code Modification - Animated Geometry: the same entity's surface next frame has the same topology, so
	// the ray tracing world refits its BLAS instead of building a new one (vk_raytrace.cpp)
	if ( freshAnimated ) {
		vks.freshAnimated[block] = index;
		const idRenderEntityLocal *def = surf->space->entityDef;
		uint64_t key = (uint64_t)(uintptr_t)def * 0x9E3779B97F4A7C15ull;
		key ^= (uint64_t)(uintptr_t)surf->material * 0xC2B2AE3D27D4EB4Full;
		key ^= ( (uint64_t)(uint32_t)tri->numIndexes << 32 ) | (uint32_t)tri->numVerts;
		vks.refitKeys[index] = key ? key : 1;
		// Code Modification - Kept Pose Streaming: which skinned snapshot the copy came from
		vks.refitVersions[index] = (uint64_t)(uintptr_t)block * 0x9E3779B97F4A7C15ull ^ (uint64_t)(uint32_t)block->allocFrame;
		// End of Code Modification - Kept Pose Streaming
	}
	// End of Code Modification - Animated Geometry
	return index;
}

/*
================================================================================================

	Passes

================================================================================================
*/

// graphics queue: copies this view's tables and dynamic geometry into GPU buffers
static void VK_SceneUploadPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vks.instanceBuffer, vks.instances.data(), vks.instances.size() * sizeof( vkGpuInstance_t ) );
	cmd->writeBuffer( vks.surfaceBuffer, vks.surfaces.data(), vks.surfaces.size() * sizeof( vkGpuSurface_t ) );	// Code Modification - Vulkan Renderer Stage 4
	cmd->writeBuffer( vks.geometryBuffer, vks.geometries.data(), vks.geometries.size() * sizeof( vkGpuGeometry_t ) );
	if ( !vks.dynamicVertices.empty() ) {
		cmd->writeBuffer( vks.dynamicVertexBuffer, vks.dynamicVertices.data(), vks.dynamicVertices.size() * sizeof( idDrawVert ) );
		cmd->writeBuffer( vks.dynamicIndexBuffer, vks.dynamicIndexes.data(), vks.dynamicIndexes.size() * sizeof( uint32_t ) );
	}
	VK_Deform_Record( cmd );	// Code Modification - GPU Deformation: fills the deformed copies' vertexes
	VK_Tess_Record( cmd );		// Code Modification - Displacement Tessellation: fills the tessellation area
}

/*
================================================================================================

	Building a view

================================================================================================
*/

static void VK_ModelRows( const float m[16], float rows[12] ) {
	for ( int i = 0; i < 3; i++ ) {
		rows[i * 4 + 0] = m[i + 0];
		rows[i * 4 + 1] = m[i + 4];
		rows[i * 4 + 2] = m[i + 8];
		rows[i * 4 + 3] = m[i + 12];
	}
}

// the persistent id of a surface: entity, material and how many surfaces with that material the entity
// had before it in this view. Survives the per frame rebuild of drawSurfs and frame temporary geometry.
static uint32_t VK_PersistentId( uint32_t entity, uint32_t material ) {
	uint64_t base = ( (uint64_t)entity << 32 ) | ( (uint64_t)material << 8 );
	int &occurrence = vks.occurrences[base];
	uint64_t key = base | (uint64_t)( occurrence & 0xff );
	occurrence++;
	std::unordered_map<uint64_t, vkPersistentId_t>::iterator it = vks.persistentIds.find( key );
	if ( it != vks.persistentIds.end() ) {
		it->second.serial = vkr.frameSerial;
		return it->second.id;
	}
	vkPersistentId_t pid;
	if ( vks.freeIds.Num() ) {
		pid.id = vks.freeIds[vks.freeIds.Num() - 1];
		vks.freeIds.RemoveIndex( vks.freeIds.Num() - 1 );
	} else {
		pid.id = vks.nextId++;
	}
	pid.serial = vkr.frameSerial;
	vks.persistentIds[key] = pid;
	return pid.id;
}

// ids unused for a while are recycled; a recycled id starts with whatever visibility its last owner had,
// which costs at most one phase of culling accuracy, never correctness
static void VK_RecyclePersistentIds( void ) {
	if ( ( vkr.frameSerial & 63 ) != 0 ) {
		return;
	}
	for ( std::unordered_map<uint64_t, vkPersistentId_t>::iterator it = vks.persistentIds.begin(); it != vks.persistentIds.end(); ) {
		if ( it->second.serial + 120 < vkr.frameSerial ) {
			vks.freeIds.Append( it->second.id );
			it = vks.persistentIds.erase( it );
		} else {
			++it;
		}
	}
}

// the alpha tested stage of a perforated surface: texture and reference for the visibility buffer
static void VK_SetAlphaInfo( const drawSurf_t *surf, vkGpuInstance_t &inst ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( !stage->hasAlphaTest || !regs || regs[ stage->conditionRegister ] <= 0 ) {
			continue;
		}
		idImage *image = stage->texture.image;
		if ( !image ) {
			continue;
		}
		image->Bind();	// makes sure it is loaded (and in the bindless table)
		vkTextureRef_t ref = VK_GetTexture( image->texnum );
		inst.alphaTexture = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
		inst.alphaRef = regs[ stage->alphaTestRegister ];
		return;
	}
	// no usable stage: draw it like an opaque surface
	inst.flags = ( inst.flags & ~VK_INSTANCE_PERFORATED ) | VK_INSTANCE_OPAQUE;
}

// Code Modification - Vulkan Renderer Stage 4 ////////////////////////////////////////////////////////
// Material inputs of an instance for the compute material pass. The stage walk follows
// RB_CreateSingleDrawInteractions(): the first bump / diffuse / specular group is the surface (the
// G-buffer has room for one; the extra groups of layered materials come with the blend layer support).
// Only the light color is left out, which the lighting pass applies.

// defined in tr_render.cpp (texture matrix and clamped color of an interaction stage)
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

static uint32_t VK_TextureCode( idImage *image, idImage *fallback ) {
	if ( !image ) {
		image = fallback;
	}
	image->Bind();	// loads it and puts it into the bindless table
	vkTextureRef_t ref = VK_GetTexture( image->texnum );
	if ( ref.cube || ref.is3D ) {
		// the material pass samples 2D textures only
		fallback->Bind();
		ref = VK_GetTexture( fallback->texnum );
	}
	return (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
}

static void VK_SetMatrix( float dest[2][4], const idVec4 matrix[2] ) {
	for ( int i = 0; i < 2; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			dest[i][j] = matrix[i][j];
		}
	}
}

// an ambient stage that ends up as emitted light in the G-buffer: added light (glow of lamps and
// screens), or the base stage of an unlit opaque material
static bool VK_IsEmissiveStage( const shaderStage_t *stage, bool unlitBase ) {
	if ( stage->lighting != SL_AMBIENT || stage->newStage || stage->texture.cinematic || !stage->texture.image ) {
		return false;
	}
	if ( stage->texture.texgen != TG_EXPLICIT ) {
		return false;	// screen / cube texgens are drawn by the forward passes
	}
	int src = stage->drawStateBits & GLS_SRCBLEND_BITS;
	int dst = stage->drawStateBits & GLS_DSTBLEND_BITS;
	if ( src == GLS_SRCBLEND_ONE && dst == GLS_DSTBLEND_ONE ) {
		return true;
	}
	return unlitBase && dst == GLS_DSTBLEND_ZERO;
}

// Code Modification - Vulkan Renderer Stage 5: the one stage VK_BuildSurface() takes as emissive, so the
// forward ambient passes can leave it out
static int VK_FindEmissiveStage( const idMaterial *material, const float *regs ) {
	if ( !regs ) {
		return -1;
	}
	bool unlit = !material->ReceivesLighting();
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( regs[ stage->conditionRegister ] && VK_IsEmissiveStage( stage, unlit ) ) {
			return i;
		}
	}
	return -1;
}
// End of Code Modification - Vulkan Renderer Stage 5

// Code Modification - Vulkan Renderer Stage 12: blend layers (the OpenGL BL_BindLayers): the first bump,
// diffuse and specular map of each layer material, mixed in by the material pass with the weights of the
// painted volume. Only for surfaces that reach into the volume, so the others pay nothing.
static void VK_BuildBlendLayers( const drawSurf_t *surf, vkGpuSurface_t &out ) {
	if ( !( out.flags & VK_SURFACE_LIT ) || !R_BlendLayers_SurfaceInVolume( surf ) ) {
		return;
	}
	const idMaterial *material = surf->material;
	int numLayers = 0;
	for ( int i = 0; i < material->GetNumBlendLayers() && numLayers < idMaterial::MAX_BLEND_LAYERS; i++ ) {
		const idMaterial *layer = material->GetBlendLayer( i );
		if ( !layer ) {
			break;	// layers are painted by index, so a missing one ends the list
		}
		idImage *bump = NULL, *diffuse = NULL, *specular = NULL;
		for ( int s = 0; s < layer->GetNumStages(); s++ ) {
			const shaderStage_t *stage = layer->GetStage( s );
			if ( stage->lighting == SL_BUMP && !bump ) {
				bump = stage->texture.image;
			} else if ( stage->lighting == SL_DIFFUSE && !diffuse ) {
				diffuse = stage->texture.image;
			} else if ( stage->lighting == SL_SPECULAR && !specular ) {
				specular = stage->texture.image;
			}
		}
		out.layerTextures[numLayers * 3 + 0] = VK_TextureCode( bump, globalImages->flatNormalMap );
		out.layerTextures[numLayers * 3 + 1] = VK_TextureCode( diffuse, globalImages->whiteImage );
		out.layerTextures[numLayers * 3 + 2] = VK_TextureCode( specular, globalImages->blackImage );
		out.layerScale[numLayers] = material->GetBlendLayerScale( i );
		numLayers++;
	}
	if ( !numLayers ) {
		return;
	}
	out.layerScale[3] = (float)numLayers;
	out.blendContrast = material->GetBlendContrast();
	out.flags |= VK_SURFACE_BLEND;
}
// End of Code Modification - Vulkan Renderer Stage 12

// Code Modification - Vulkan Renderer Stage 12: skin subsurface scattering (r_sss, vk_sss.cpp): the
// rules of the OpenGL skin mask pass. Lit, not translucent, with a diffuse map; the material sets the
// strength and width, or r_sssAutoMaterials picks it by name (then the skin tone test applies).
extern idCVar r_sss;
extern idCVar r_sssSkinTone;

static void VK_BuildSubsurface( const drawSurf_t *surf, bool hasDiffuse, vkGpuSurface_t &out ) {
	const idMaterial *material = surf->material;
	if ( !r_sss.GetBool() || !hasDiffuse || !( out.flags & VK_SURFACE_LIT ) || material->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float strength = idMath::ClampFloat( 0.0f, 1.0f, material->GetSubsurfaceStrength() );
	const float width = idMath::ClampFloat( 0.0f, 4.0f, material->GetSubsurfaceWidth() ) * 0.25f;
	if ( strength <= 0.0f || width <= 0.0f ) {
		return;
	}
	out.flags |= VK_SURFACE_SSS;
	if ( r_sssSkinTone.GetBool() && material->IsSubsurfaceAuto() ) {
		out.flags |= VK_SURFACE_SSS_TONE;
	}
	out.sssTexture = VK_TextureCode( material->GetSubsurfaceImage(), globalImages->whiteImage );
	out.sssParms = (uint32_t)idMath::FtoiFast( strength * 65535.0f ) | ( (uint32_t)idMath::FtoiFast( width * 65535.0f ) << 16 );
}
// End of Code Modification - Vulkan Renderer Stage 12

// Code Modification - Vulkan Renderer Stage 12: virtual texturing. The virtual texture coordinates are the
// first diffusemap stage's (VT_TextureMatrix in VirtualTexture.cpp), which is the diffuse matrix here;
// only lit surfaces, as the OpenGL path draws the virtual texture in the interaction pass.
static void VK_BuildVirtualTexture( const drawSurf_t *surf, vkGpuSurface_t &out ) {
	if ( !surf->material->GetVirtualTexture() || !( out.flags & VK_SURFACE_LIT ) ) {
		return;
	}
	vtVkSurface_t vt;
	if ( !R_VirtualTexture_VkSurface( surf->material, &vt ) ) {
		return;
	}
	out.flags |= VK_SURFACE_VT;
	out.vtBase = VK_VT_TableBase( vt.index );
	out.vtInfo = (uint32_t)vt.index | ( (uint32_t)( vt.numLevels - 1 ) << 4 ) | ( (uint32_t)vt.layerMask << 8 )
		| ( (uint32_t)idMath::ILog2( vt.pagesWide ) << 12 );
	VK_VT_NoteSurface();
}
// End of Code Modification - Vulkan Renderer Stage 12

static void VK_BuildSurface( const drawSurf_t *surf, vkGpuSurface_t &out ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	memset( &out, 0, sizeof( out ) );
	idVec4 identity[2] = { idVec4( 1, 0, 0, 0 ), idVec4( 0, 1, 0, 0 ) };
	VK_SetMatrix( out.diffuseMatrix, identity );
	VK_SetMatrix( out.bumpMatrix, identity );
	VK_SetMatrix( out.specularMatrix, identity );
	VK_SetMatrix( out.emissiveMatrix, identity );

	idImage *bump = NULL, *diffuse = NULL, *specular = NULL, *emissive = NULL;
	bool haveGroup = false;		// a complete bump group was seen: later stages belong to other groups
	int emissiveStage = VK_FindEmissiveStage( material, regs );	// Code Modification - Vulkan Renderer Stage 5
	for ( int i = 0; i < material->GetNumStages() && regs; i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( !regs[ stage->conditionRegister ] ) {
			continue;
		}
		idVec4 matrix[2];
		switch ( stage->lighting ) {
			case SL_BUMP:
				if ( bump ) {
					haveGroup = true;
				}
				if ( !haveGroup ) {
					R_SetDrawInteraction( stage, regs, &bump, matrix, NULL );
					VK_SetMatrix( out.bumpMatrix, matrix );
				}
				break;
			case SL_DIFFUSE:
				if ( diffuse ) {
					haveGroup = true;
				}
				if ( !haveGroup ) {
					R_SetDrawInteraction( stage, regs, &diffuse, matrix, out.diffuseColor );
					VK_SetMatrix( out.diffuseMatrix, matrix );
					if ( stage->vertexColor == SVC_MODULATE ) {
						out.flags |= VK_SURFACE_VERTEX_COLOR;
					} else if ( stage->vertexColor == SVC_INVERSE_MODULATE ) {
						out.flags |= VK_SURFACE_INVERSE_VERTEX_COLOR;
					}
				}
				break;
			case SL_SPECULAR:
				if ( specular ) {
					haveGroup = true;
				}
				if ( !haveGroup ) {
					R_SetDrawInteraction( stage, regs, &specular, matrix, out.specularColor );
					VK_SetMatrix( out.specularMatrix, matrix );
				}
				break;
			default:
				// Code Modification - Vulkan Renderer Stage 5: the same stage the forward passes skip
				if ( i == emissiveStage ) {
					R_SetDrawInteraction( stage, regs, &emissive, matrix, out.emissiveColor );
					VK_SetMatrix( out.emissiveMatrix, matrix );
					if ( stage->vertexColor == SVC_MODULATE ) {
						out.flags |= VK_SURFACE_EMISSIVE_VERTEX_COLOR;
					}
				}
				break;
		}
	}
	if ( material->ReceivesLighting() ) {
		out.flags |= VK_SURFACE_LIT;
	}
	if ( emissive ) {
		out.flags |= VK_SURFACE_EMISSIVE;
	}
	out.diffuseTexture = VK_TextureCode( diffuse, globalImages->blackImage );
	out.bumpTexture = VK_TextureCode( bump, globalImages->flatNormalMap );
	out.specularTexture = VK_TextureCode( specular, globalImages->blackImage );
	out.emissiveTexture = VK_TextureCode( emissive, globalImages->blackImage );
	out.roughness = -1.0f;
	out.metalness = -1.0f;
	if ( material->HasPBR() ) {
		out.flags |= VK_SURFACE_PBR;
		out.pbrTexture = VK_TextureCode( material->GetPBRImage(), globalImages->whiteImage );
		out.roughness = material->GetPBRRoughness();
		out.metalness = material->GetPBRMetalness();
	} else {
		out.pbrTexture = VK_TextureCode( NULL, globalImages->whiteImage );
	}
	VK_BuildBlendLayers( surf, out );	// Code Modification - Vulkan Renderer Stage 12
	VK_BuildSubsurface( surf, diffuse != NULL, out );	// Code Modification - Vulkan Renderer Stage 12
	VK_BuildVirtualTexture( surf, out );	// Code Modification - Vulkan Renderer Stage 12
}

// lit decals (blood, scorch marks): blended into the G-buffer instead of being drawn as geometry, like
// the mesh decal pass of the OpenGL renderer; the same materials qualify. Depth hacked spaces don't.
static bool VK_IsGBufferDecal( const drawSurf_t *surf ) {
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	return R_MeshDecals_IsDecalMaterial( surf->material );
}

// opaque and alpha tested surfaces go into the visibility buffer; translucent ones, GUIs and post
// process surfaces stay with the forward passes
static bool VK_IsVisBufferSurface( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	// Code Modification - Quake 4 Vulkan: an entity overlay shader's copy of a surface has the same triangles;
	// in the visibility buffer it would fight the base surface for every pixel, so it draws on the forward
	// (stage) path over it instead, with a depth test that passes on equal depth
	if ( surf->dsFlags & DSF_Q4_OVERLAY ) {
		return false;
	}
	// End of Code Modification - Quake 4 Vulkan
	if ( !material->IsDrawn() || material->HasGui() || material->GetSort() >= SS_POST_PROCESS || material->GetSort() == SS_SUBVIEW ) {
		return false;
	}
	return material->Coverage() == MC_OPAQUE || material->Coverage() == MC_PERFORATED;
}
// End of Code Modification - Vulkan Renderer Stage 4 /////////////////////////////////////////////////

int VK_Scene_BuildView( const viewDef_t *view ) {
	if ( !vks.initialized || !view || view->numDrawSurfs <= 0 ) {
		return -1;
	}
	// Code Modification - Vulkan Renderer Stage 6: every 3D view of a frame (mirrors, cameras and portal skies
	// before the main view, GUI 3D views after it) builds its own GPU scene; its passes are submitted before
	// the next view builds. Slot reclaiming and id recycling are per frame, and only the history view (the
	// first main view, see vk_backend.cpp) records the transforms that the next frame's velocity uses.
	const bool historyView = VK_Backend_IsHistoryView();
	if ( vks.lastViewSerial != vkr.frameSerial ) {
		vks.lastViewSerial = vkr.frameSerial;
		VK_ReclaimSlots();
		VK_RecyclePersistentIds();
	}
	// End of Code Modification - Vulkan Renderer Stage 6
	vks.occurrences.clear();
	vks.stats.numShadowOnly = 0;	// Code Modification - Vulkan Renderer Stage 5

	vks.instances.clear();
	vks.instanceSpaces.clear();	// Code Modification - Vulkan Renderer Stage 5
	vks.surfaces.clear();	// Code Modification - Vulkan Renderer Stage 4
	vks.decals.clear();		// Code Modification - Vulkan Renderer Stage 4
	vks.geometries.clear();
	vks.geometrySlots.clear();	// Code Modification - Vulkan Renderer Stage 5
	vks.freshAnimated.clear();	// Code Modification - Animated Geometry
	vks.refitKeys.clear();		// Code Modification - Animated Geometry
	vks.refitVersions.clear();	// Code Modification - Kept Pose Streaming
	vks.dynamicVertices.clear();
	vks.dynamicIndexes.clear();
	vks.slotToGeometry.clear();
	// Code Modification - GPU Deformation
	vks.deformedGeometry.clear();
	VK_Deform_BeginView();
	// End of Code Modification - GPU Deformation
	// Code Modification - Displacement Tessellation
	vks.tessGeometry.clear();
	vks.tessGeometries.clear();
	vks.tessBaseSlot.clear();	// Code Modification - Tessellation Ray Tracing Proxy
	vks.tessVertexes = 0;
	vks.tessIndexes = 0;
	vks.lodGeometry.clear();	// Code Modification - Tessellation LOD
	VK_Tess_BeginView( view );
	// End of Code Modification - Displacement Tessellation

	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		const idMaterial *material = surf->material;
		if ( !material || !surf->space ) {
			continue;
		}
		// Code Modification - Vulkan Renderer Stage 6: the subview filters of RB_STD_DrawShaderPasses()
		if ( view->isSubview && material->SuppressInSubview() ) {
			continue;
		}
		// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
		if ( view->isXraySubview && surf->space->entityDef && surf->space->xrayIndex != 2 ) {
			continue;
		}
		// End of Code Modification - Vulkan Renderer Stage 6
		int geometry = VK_SceneGeometry( surf );
		if ( geometry < 0 ) {
			continue;
		}
		const viewEntity_t *space = surf->space;
		// Code Modification - Vulkan Renderer Stage 4: surfaces that neither the visibility buffer nor the
		// decal pass draw don't need an instance (the forward passes draw them from the drawSurfs)
		bool isDecal = VK_IsGBufferDecal( surf );
		bool isVisBuffer = !isDecal && VK_IsVisBufferSurface( surf );
		if ( !isDecal && !isVisBuffer ) {
			continue;
		}
		// End of Code Modification - Vulkan Renderer Stage 4

		vkGpuInstance_t inst;
		memset( &inst, 0, sizeof( inst ) );
		VK_ModelRows( space->modelMatrix, inst.model );
		memcpy( inst.prevModel, inst.model, sizeof( inst.model ) );
		inst.geometry = (uint32_t)geometry;
		inst.material = (uint32_t)material->Index();
		switch ( material->Coverage() ) {
			case MC_OPAQUE:			inst.flags |= VK_INSTANCE_OPAQUE; break;
			case MC_PERFORATED:		inst.flags |= VK_INSTANCE_PERFORATED; break;
			default:				inst.flags |= VK_INSTANCE_TRANSLUCENT; break;
		}
		if ( material->GetCullType() == CT_TWO_SIDED ) {
			inst.flags |= VK_INSTANCE_TWO_SIDED;
		} else if ( material->GetCullType() == CT_BACK_SIDED ) {
			inst.flags |= VK_INSTANCE_BACK_SIDED;
		}
		if ( inst.flags & VK_INSTANCE_PERFORATED ) {
			VK_SetAlphaInfo( surf, inst );
		}
		if ( space->weaponDepthHack ) {
			inst.flags |= VK_INSTANCE_WEAPON;
		}
		if ( space->modelDepthHack != 0.0f ) {
			inst.flags |= VK_INSTANCE_MODEL_HACK;
		}
		// Code Modification - Vulkan Renderer Polygon Offset Fix: overlay meshes that sit on another surface (character details, wall
		// trims) relied on glPolygonOffset; without it they z-fight with the surface under them
		if ( material->TestMaterialFlag( MF_POLYGONOFFSET ) ) {
			inst.flags |= VK_INSTANCE_POLYGON_OFFSET;
		}
		// End of Code Modification - Vulkan Renderer Polygon Offset Fix
		// Code Modification - Render Thread: the render snapshot, the entityDef is only an identity here
		if ( space->entityDef ) {
			inst.entity = (uint32_t)space->entityIndex + 1;
			if ( space->noShadow ) {
				inst.flags |= VK_INSTANCE_NO_SHADOWS;
			}
			// last frame's transform for velocity; an entity seen first (or after a gap) has none
			std::unordered_map<int, vkPrevTransform_t>::iterator it = vks.prevTransforms.find( space->entityIndex );
			// Code Modification - Vulkan Renderer Stage 6: other views have no velocity (no history to reproject)
			if ( historyView && it != vks.prevTransforms.end() ) {
				if ( it->second.serial + 1 >= vkr.frameSerial && it->second.serial != vkr.frameSerial ) {
					memcpy( inst.prevModel, it->second.rows, sizeof( inst.prevModel ) );
				}
			}
		}
		// End of Code Modification - Render Thread
		inst.persistentId = VK_PersistentId( inst.entity, inst.material );
		// Code Modification - Vulkan Renderer Stage 4: pass flags and the material inputs
		if ( isDecal ) {
			inst.flags |= VK_INSTANCE_DECAL;
			vks.decals.push_back( (uint32_t)vks.instances.size() );
		} else {
			inst.flags |= VK_INSTANCE_VISBUFFER;
		}
		vkGpuSurface_t surface;
		VK_BuildSurface( surf, surface );
		vks.surfaces.push_back( surface );
		// End of Code Modification - Vulkan Renderer Stage 4
		vks.instances.push_back( inst );
		vks.instanceSpaces.push_back( space );	// Code Modification - Vulkan Renderer Stage 5
	}

	// Code Modification - Vulkan Renderer Stage 5: shadow casters for the ray tracing world. Every surface
	// in a view light's caster list (the front end applies Doom 3's rules: noShadow, suppressShadowInViewID,
	// weapons, material flags) is marked; casters outside the view become ray tracing only instances.
	{
		std::unordered_map<uint64_t, int> drawn;	// ( geometry, space ) -> instance
		for ( size_t i = 0; i < vks.instances.size(); i++ ) {
			drawn[( (uint64_t)vks.instances[i].geometry << 40 ) ^ (uint64_t)(uintptr_t)vks.instanceSpaces[i]] = (int)i;
		}
		for ( const viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
			const drawSurf_t *lists[2] = { vLight->shadowMapCasters, vLight->shadowMapLocalCasters };
			for ( int l = 0; l < 2; l++ ) {
				for ( const drawSurf_t *surf = lists[l]; surf; surf = surf->nextOnLight ) {
					if ( !surf->material || !surf->space ) {
						continue;
					}
					int geometry = VK_SceneGeometry( surf );
					if ( geometry < 0 ) {
						continue;
					}
					uint64_t key = ( (uint64_t)geometry << 40 ) ^ (uint64_t)(uintptr_t)surf->space;
					std::unordered_map<uint64_t, int>::iterator it = drawn.find( key );
					if ( it != drawn.end() ) {
						vks.instances[it->second].flags |= VK_INSTANCE_CASTS_SHADOWS;
						continue;
					}
					vkGpuInstance_t inst;
					memset( &inst, 0, sizeof( inst ) );
					VK_ModelRows( surf->space->modelMatrix, inst.model );
					memcpy( inst.prevModel, inst.model, sizeof( inst.model ) );
					inst.geometry = (uint32_t)geometry;
					inst.material = (uint32_t)surf->material->Index();
					inst.flags = VK_INSTANCE_RT_ONLY | VK_INSTANCE_CASTS_SHADOWS;
					inst.flags |= surf->material->Coverage() == MC_PERFORATED ? VK_INSTANCE_PERFORATED : VK_INSTANCE_OPAQUE;
					if ( inst.flags & VK_INSTANCE_PERFORATED ) {
						VK_SetAlphaInfo( surf, inst );
					}
					// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
					inst.entity = surf->space->entityDef ? (uint32_t)surf->space->entityIndex + 1 : 0;
					// an id of its own (offset material key): the culling pass clears its visibility bit
					inst.persistentId = VK_PersistentId( inst.entity, inst.material | 0x800000u );
					vkGpuSurface_t surface;
					memset( &surface, 0, sizeof( surface ) );
					drawn[key] = (int)vks.instances.size();
					vks.instances.push_back( inst );
					vks.instanceSpaces.push_back( surf->space );
					vks.surfaces.push_back( surface );
					vks.stats.numShadowOnly++;
				}
			}
		}
	}
	// End of Code Modification - Vulkan Renderer Stage 5

	// Code Modification - Tessellation Ray Tracing Proxy: tessellated instances are traced as their base meshes.
	// Alpha tested ones keep their displaced BLAS (their alphaRef is the alpha test's, not a margin).
	if ( !r_vkTessRayTrace.GetBool() && !vks.tessBaseSlot.empty() ) {
		// the base mesh is within the largest displacement of the drawn surface; grazing rays travel further
		const float margin = 3.0f * VK_Tess_DecalTolerance() + 0.5f;
		const size_t count = vks.instances.size();
		for ( size_t i = 0; i < count; i++ ) {
			std::unordered_map<int, int>::iterator it = vks.tessBaseSlot.find( (int)vks.instances[i].geometry );
			if ( it == vks.tessBaseSlot.end() || ( vks.instances[i].flags & VK_INSTANCE_PERFORATED ) ) {
				continue;
			}
			const int baseGeometry = VK_StaticGeometryIndex( it->second );
			vkGpuInstance_t &inst = vks.instances[i];
			if ( !( inst.flags & ( VK_INSTANCE_VISBUFFER | VK_INSTANCE_DECAL ) ) ) {
				// not drawn (a caster outside the view): trace the base mesh in place
				inst.geometry = (uint32_t)baseGeometry;
				inst.flags |= VK_INSTANCE_TESS_PROXY;
				inst.alphaRef = margin;
				continue;
			}
			vkGpuInstance_t proxy = inst;
			proxy.geometry = (uint32_t)baseGeometry;
			proxy.flags = ( inst.flags & ~( VK_INSTANCE_VISBUFFER | VK_INSTANCE_DECAL ) ) | VK_INSTANCE_TESS_PROXY;
			proxy.alphaRef = margin;
			// an id of its own (offset material key): the culling pass clears its visibility bit
			proxy.persistentId = VK_PersistentId( proxy.entity, proxy.material | 0x400000u );
			inst.flags |= VK_INSTANCE_NO_RT;
			const viewEntity_t *space = vks.instanceSpaces[i];
			const vkGpuSurface_t surface = vks.surfaces[i];
			vks.instances.push_back( proxy );
			vks.instanceSpaces.push_back( space );
			vks.surfaces.push_back( surface );
		}
	}
	// End of Code Modification - Tessellation Ray Tracing Proxy

	// remember this frame's transforms; entities gone for a while are dropped
	// Code Modification - Vulkan Renderer Stage 6: the history view only
	for ( size_t i = 0; historyView && i < vks.instances.size(); i++ ) {
		const vkGpuInstance_t &inst = vks.instances[i];
		if ( inst.entity == 0 ) {
			continue;
		}
		vkPrevTransform_t &prev = vks.prevTransforms[(int)inst.entity - 1];
		memcpy( prev.rows, inst.model, sizeof( prev.rows ) );
		prev.serial = vkr.frameSerial;
	}
	if ( vks.prevTransforms.size() > 4096 ) {
		for ( std::unordered_map<int, vkPrevTransform_t>::iterator it = vks.prevTransforms.begin(); it != vks.prevTransforms.end(); ) {
			if ( it->second.serial + 2 < vkr.frameSerial ) {
				it = vks.prevTransforms.erase( it );
			} else {
				++it;
			}
		}
	}

	vks.stats.numInstances = (int)vks.instances.size();
	vks.stats.numDecals = (int)vks.decals.size();	// Code Modification - Vulkan Renderer Stage 4
	vks.stats.numPersistentIds = (int)vks.nextId;
	vks.stats.numMeshlets = (int)vks.meshletAlloc.Used();
	vks.stats.numGeometries = (int)vks.geometries.size();
	vks.stats.staticPoolBytes = (uint64_t)vks.vertexAlloc.Used() * sizeof( idDrawVert ) + (uint64_t)vks.indexAlloc.Used() * sizeof( uint32_t );
	vks.stats.dynamicPoolBytes = vks.dynamicVertices.size() * sizeof( idDrawVert ) + vks.dynamicIndexes.size() * sizeof( uint32_t );
	// Code Modification - Displacement Tessellation: the tessellation area follows the CPU written part
	const uint32_t tessVertexBase = (uint32_t)vks.dynamicVertices.size();
	const uint32_t tessIndexBase = (uint32_t)vks.dynamicIndexes.size();
	for ( size_t i = 0; i < vks.tessGeometries.size(); i++ ) {
		vkGpuGeometry_t &g = vks.geometries[vks.tessGeometries[i]];
		g.firstVertex += tessVertexBase;
		g.firstIndex += tessIndexBase;
	}
	vks.stats.dynamicPoolBytes += (uint64_t)vks.tessVertexes * sizeof( idDrawVert ) + (uint64_t)vks.tessIndexes * sizeof( uint32_t );
	if ( r_vkShowScene.GetBool() && ( !vks.tessGeometries.empty() || !vks.lodGeometry.empty() ) ) {	// Code Modification - Tessellation LOD
		// Code Modification - Tessellation LOD
		int tessSurfaces, tessTris, lodSurfaces;
		VK_Tess_Stats( tessSurfaces, tessTris, lodSurfaces );
		common->Printf( "GPU scene: %d tessellated surfaces, %d triangles, %d simplified surfaces, %d base triangles culled\n", tessSurfaces, tessTris, lodSurfaces,
			VK_Tess_CulledTriangles() );	// Code Modification - Tessellation Culling
		// End of Code Modification - Tessellation LOD
	}
	// End of Code Modification - Displacement Tessellation
	if ( r_vkShowScene.GetBool() ) {
		common->Printf( "GPU scene: %d instances, %d geometries, %d meshlets, %d visible, static pools %.1f MB, dynamic %.1f MB\n",
			vks.stats.numInstances, vks.stats.numGeometries, vks.stats.numMeshlets, vks.stats.visibleInstances,
			vks.stats.staticPoolBytes / ( 1024.0f * 1024.0f ), vks.stats.dynamicPoolBytes / ( 1024.0f * 1024.0f ) );
	}
	if ( vks.instances.empty() ) {
		return -1;
	}

	// buffers (main thread: creating resources is a device call)
	size_t numInstances = vks.instances.size();
	VK_EnsureBuffer( vks.instanceBuffer, "scene instances", numInstances * sizeof( vkGpuInstance_t ), sizeof( vkGpuInstance_t ), false, false, false );
	VK_EnsureBuffer( vks.surfaceBuffer, "scene surfaces", numInstances * sizeof( vkGpuSurface_t ), sizeof( vkGpuSurface_t ), false, false, false );	// Code Modification - Vulkan Renderer Stage 4
	VK_EnsureBuffer( vks.geometryBuffer, "scene geometries", vks.geometries.size() * sizeof( vkGpuGeometry_t ), sizeof( vkGpuGeometry_t ), false, false, false );
	// Code Modification - GPU Deformation: deform.comp writes the dynamic pool (UAV)
	// Code Modification - Displacement Tessellation: plus room for the tessellation area
	// Code Modification - Tessellation Culling: user, 2026-12-20: a fixed tessellation pool. Once a view tessellates,
	// the area is reserved at the full budget (r_vkTessMaxVertices / r_vkTessMaxTriangles) instead of growing with
	// the busiest view so far, so a busy room never recreates the buffers mid game; the budget feedback in
	// vk_tessellation.cpp lengthens the small edges when a view comes near the ceiling.
	uint64_t tessPoolVertexes = 0, tessPoolIndexes = 0;
	if ( vks.tessVertexes ) {
		tessPoolVertexes = Max( (uint64_t)vks.tessVertexes, (uint64_t)Max( 0, r_vkTessMaxVertices.GetInteger() ) );
		tessPoolIndexes = Max( (uint64_t)vks.tessIndexes, (uint64_t)Max( 0, r_vkTessMaxTriangles.GetInteger() ) * 3 );
	}
	VK_EnsureBuffer( vks.dynamicVertexBuffer, "scene dynamic vertices", vks.dynamicVertices.size() * sizeof( idDrawVert ), sizeof( idDrawVert ), true, false, true,
		tessPoolVertexes * sizeof( idDrawVert ) );
	// End of Code Modification - Tessellation Culling
	// End of Code Modification - GPU Deformation
	// Code Modification - Displacement Tessellation: room for the tessellation area; tess_indexes.comp writes the
	// index pool (UAV)
	VK_EnsureBuffer( vks.dynamicIndexBuffer, "scene dynamic indexes", vks.dynamicIndexes.size() * sizeof( uint32_t ), sizeof( uint32_t ), false, true, true,
		tessPoolIndexes * sizeof( uint32_t ) );	// Code Modification - Tessellation Culling: fixed pool
	// End of Code Modification - Displacement Tessellation
	VK_Deform_PrepareView( view, vks.staticVertices, vks.dynamicVertexBuffer );	// Code Modification - GPU Deformation
	// Code Modification - Displacement Tessellation
	VK_Tess_PrepareView( vks.staticVertices, vks.staticIndexes, vks.dynamicVertexBuffer, vks.dynamicIndexBuffer, tessVertexBase, tessIndexBase );
	// End of Code Modification - Displacement Tessellation
	return VK_Graph_AddPass( "scene upload", VKQ_GRAPHICS, VK_SceneUploadPass, NULL );
}

// Code Modification - Vulkan Renderer Stage 4
nvrhi::IBuffer *VK_Scene_Surfaces( void ) {
	return vks.surfaceBuffer;
}

const std::vector<uint32_t> &VK_Scene_DecalInstances( void ) {
	return vks.decals;
}

const std::vector<vkGpuGeometry_t> &VK_Scene_GeometryTable( void ) {
	return vks.geometries;
}

// Code Modification - Quake 4 Vulkan: the view entity of an instance of this view's table (NULL when unknown)
const viewEntity_t *VK_Scene_InstanceSpace( int instance ) {
	if ( instance < 0 || instance >= (int)vks.instanceSpaces.size() ) {
		return NULL;
	}
	return vks.instanceSpaces[instance];
}
// End of Code Modification - Quake 4 Vulkan

const std::vector<vkGpuInstance_t> &VK_Scene_InstanceTable( void ) {
	return vks.instances;
}
// End of Code Modification - Vulkan Renderer Stage 4

// Code Modification - Vulkan Renderer Stage 5
int VK_Scene_EmissiveStage( const drawSurf_t *surf ) {
	if ( !surf || !surf->material || !VK_Scene_IsVisBufferSurface( surf ) ) {
		return -1;
	}
	return VK_FindEmissiveStage( surf->material, surf->shaderRegisters );
}

bool VK_Scene_IsVisBufferSurface( const drawSurf_t *surf ) {
	return surf->space && !VK_IsGBufferDecal( surf ) && VK_IsVisBufferSurface( surf );
}

int VK_Scene_GeometrySlot( int geometry ) {
	if ( geometry < 0 || geometry >= (int)vks.geometrySlots.size() ) {
		return -1;
	}
	return vks.geometrySlots[geometry];
}

// Code Modification - Animated Geometry: 0 = not a refittable geometry
uint64_t VK_Scene_GeometryRefitKey( int geometry ) {
	std::unordered_map<int, uint64_t>::const_iterator it = vks.refitKeys.find( geometry );
	return it != vks.refitKeys.end() ? it->second : 0;
}
// End of Code Modification - Animated Geometry

// Code Modification - Kept Pose Streaming: identity of the skinned snapshot a refittable geometry was copied
// from; the same value next frame means the same vertexes
uint64_t VK_Scene_GeometryRefitVersion( int geometry ) {
	std::unordered_map<int, uint64_t>::const_iterator it = vks.refitVersions.find( geometry );
	return it != vks.refitVersions.end() ? it->second : 0;
}
// End of Code Modification - Kept Pose Streaming
// End of Code Modification - Vulkan Renderer Stage 5

int VK_Scene_NumInstances( void ) {
	return (int)vks.instances.size();
}

int VK_Scene_PersistentIdCapacity( void ) {
	return (int)vks.nextId;
}

nvrhi::IBuffer *VK_Scene_Instances( void ) {
	return vks.instanceBuffer;
}

nvrhi::IBuffer *VK_Scene_Geometries( void ) {
	return vks.geometryBuffer;
}

nvrhi::IBuffer *VK_Scene_Meshlets( void ) {
	return vks.meshlets;
}

nvrhi::IBuffer *VK_Scene_MeshletVertices( void ) {
	return vks.meshletVertices;
}

nvrhi::IBuffer *VK_Scene_MeshletTriangles( void ) {
	return vks.meshletTriangles;
}

vkSceneStats_t &VK_Scene_MutableStats( void ) {
	return vks.stats;
}

nvrhi::IBuffer *VK_Scene_StaticVertices( void ) {
	return vks.staticVertices;
}

nvrhi::IBuffer *VK_Scene_StaticIndexes( void ) {
	return vks.staticIndexes;
}

nvrhi::IBuffer *VK_Scene_DynamicVertices( void ) {
	return vks.dynamicVertexBuffer;
}

nvrhi::IBuffer *VK_Scene_DynamicIndexes( void ) {
	return vks.dynamicIndexBuffer;
}

const vkSceneStats_t &VK_Scene_Stats( void ) {
	return vks.stats;
}

// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
