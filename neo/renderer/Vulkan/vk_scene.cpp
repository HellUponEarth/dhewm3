/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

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
#include <algorithm>	// std::sort
#include <atomic>	// GpuSkinning.h needs it and <memory>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <meshoptimizer.h>
#include "framework/fluid/FluidGpu.h"

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/SurfaceShine.h"
#include "renderer/MarsSky.h"
#include "renderer/RenderWorld_local.h"	// mapName
#include "renderer/BlendLayers.h"
#include "renderer/DetailTextures.h"
#include "renderer/GpuSkinning.h"
#include "renderer/Eyes.h"
#include "renderer/RenderStats.h"	// R_Stats_VideoMemory
#include "renderer/VirtualTexture.h"

#include "framework/FrameTimes.h"
#include "renderer/Vulkan/vk_local.h"

idCVar r_vkSceneVertexMB( "r_vkSceneVertexMB", "256", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static vertex pool of the GPU scene in MB, it grows when needed (needs vid_restart)", 16, 4096 );
idCVar r_vkSceneIndexMB( "r_vkSceneIndexMB", "96", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static index pool of the GPU scene in MB, it grows when needed (needs vid_restart)", 8, 2048 );
idCVar r_vkSceneMeshletMB( "r_vkSceneMeshletMB", "160", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the meshlet pools of the GPU scene in MB, they grow when needed (needs vid_restart)", 16, 4096 );
// the pools had a fixed size. With remade props and monsters Alpha Labs 1 filled the
// vertex pool, and from then on every mesh seen for the first time was worked out and sent to the card again in every
// frame, so the game got slower the further the player went (user's log, 2026-12-25).
idCVar r_vkSceneMaxMB( "r_vkSceneMaxMB", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: the memory for level and model meshes may grow to this many MB, then meshes unseen for long make room. 0 = a quarter of the card's memory, 1 = never grow", 0, 16384 );
const int VK_EVICT_UNSEEN_FRAMES = 60;
// an animated model (md5 monsters and characters) gets a new vertex
// cache block from the front end every frame it moves. Each was copied into the static pools, had meshlets built
// on the CPU and got a new trace optimised static BLAS: 174 full BLAS builds a frame, 26-120 ms of GPU with 33
// zombies on screen (delta1, 2026-12-23). Such blocks are streamed like dynamic geometry instead (fast build BLAS,
// no meshlets); a model that stops moving (a corpse at rest) keeps its block and goes static after two frames.
// Their BLASes are refit, not rebuilt, from frame to frame (r_vkBlasRefit in vk_raytrace.cpp).
// 0 = register every static block, as before.
idCVar r_vkStreamAnimated( "r_vkStreamAnimated", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"stream the geometry of animated models that changed in the last two frames instead of copying it into the static pools" );
idCVar r_vkShowMeshCopies( "r_vkShowMeshCopies", "0", CVAR_RENDERER | CVAR_BOOL,
	"print how many new meshes were copied to the graphics card, and how long the frame's list of meshes and its acceleration structures took" );
idCVar r_vkShowScene( "r_vkShowScene", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print GPU scene statistics every frame (visible count lags a few frames)" );


// the tables of a view were worked out surface by surface and sent to the card whole in
// every frame, although most of a level is the same as in the frame before.
idCVar r_vkKeepScene( "r_vkKeepScene", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: send only the parts of the surface tables that changed, and work out materials and shadow casters once per view" );

/*
===============================================================================

	idVkViewMap

	( 64 bit key -> int ) for one view. std::unordered_map allocates and frees memory for every surface in it.

===============================================================================
*/

class idVkViewMap {
public:
	void					Clear() {
		used = 0;
		if ( ++stamp == 0 ) {
			entries.clear();
			stamp = 1;
		}
	}
	// the value of the key, -1 for one that is new
	int &					Get( uint64_t key ) {
		if ( ( used + 1 ) * 2 > entries.size() ) {
			Grow();
		}
		entry_t &e = Find( key );
		if ( e.stamp != stamp ) {
			e.key = key;
			e.stamp = stamp;
			e.value = -1;
			used++;
		}
		return e.value;
	}

private:
	struct entry_t {
		uint64_t	key;
		uint32_t	stamp;
		int			value;
	};

	std::vector<entry_t>	entries;
	size_t					used = 0;
	uint32_t				stamp = 1;	// entries of other views don't count, so clearing touches nothing

	entry_t &				Find( uint64_t key ) {
		const size_t mask = entries.size() - 1;		// a power of two
		size_t i = (size_t)( ( key * 0x9E3779B97F4A7C15ull ) >> 32 ) & mask;
		while ( entries[i].stamp == stamp && entries[i].key != key ) {
			i = ( i + 1 ) & mask;
		}
		return entries[i];
	}
	void					Grow() {
		std::vector<entry_t> old;
		old.swap( entries );
		const entry_t none = { 0, 0, -1 };
		entries.resize( old.empty() ? 1024 : old.size() * 2, none );
		for ( size_t i = 0; i < old.size(); i++ ) {
			if ( old[i].stamp == stamp ) {
				Find( old[i].key ) = old[i];
			}
		}
	}
};

// what a table buffer on the card holds
struct vkSentTable_t {
	nvrhi::IBuffer *		buffer;
	std::vector<uint8_t>	bytes;
};

// the record of a material whose values don't change, for surfaces of the level [0] and of moved things [1]
struct vkKeptSurface_t {
	uint32_t				view[2];
	vkGpuSurface_t			surface[2];
};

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
	uint32_t		lodTicket;		// names the mesh for the thread that makes its meshlets and levels, 0 = none wanted
	bool			clusterLod;		// levels wanted: whole mesh levels are not used
	uint32_t		numFullMeshlets;	// > 0: the meshlets hold levels, the first ones are the full mesh
	float			texCoordArea;	// mean area of a triangle in the picture
	vertCache_t *	owner;			// the block it was copied from, NULL = a relief mesh (never dropped here)
	uint64_t		usedSerial;		// last frame a view had it
	uint64_t		aheadView;		// the view during which the copy queue began to copy it, only later ones may read it; 0 = none
} vkStaticGeometry_t;

typedef struct {
	vkRange_t		meshlets, verts, tris;
	uint64_t		freedSerial;
} vkOldMeshlets_t;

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

struct vkPosedGeometry_t {
	int							geometry;	// index in the view's table
	const srfTriangles_t *		tri;
	int							keptVertex;	// where its vertexes stay in the dynamic pool, -1 = only for this view
	bool						pose;		// they are not up to date there
	uint64_t					key, version;
};

struct vkKeptPose_t {
	vkRange_t					range;
	uint64_t					version;	// the snapshot that was posed there, 0 = none
	uint64_t					lastSerial;
};
struct vkKeptIndexes_t {
	uint32_t					first, count;
	const void *				source;
};

static struct {
	bool								initialized;
	int									generation;				// of the pools, changes with every shutdown

	// static pools
	nvrhi::BufferHandle					staticVertices;
	nvrhi::BufferHandle					staticIndexes;
	nvrhi::BufferHandle					meshlets;
	nvrhi::BufferHandle					meshletVertices;
	nvrhi::BufferHandle					meshletTriangles;
	idVkRangeAllocator					vertexAlloc;
	idVkRangeAllocator					indexAlloc;
	idVkRangeAllocator					meshletAlloc;
	idVkRangeAllocator					meshletVertAlloc;
	idVkRangeAllocator					meshletTriAlloc;
	bool								meshletPoolFullWarned;
	idList<vkStaticGeometry_t>			slots;
	idList<int>							freeSlots;
	idList<int>							pendingFree;			// slots freed by the vertex cache, waiting for the GPU
	// the plain meshlets a slot had before its levels were ready
	std::vector<vkOldMeshlets_t>		oldMeshlets;
	uint32_t							nextLodTicket;
	bool								poolFullWarned;
	uint64_t							evictSerial;			// last frame that looked for unseen meshes

	// per view data, built on the main thread, uploaded by the upload pass
	std::vector<vkGpuInstance_t>		instances;
	std::vector<vkGpuSurface_t>			surfaces;				// per instance
	std::vector<const viewEntity_t *>	instanceSpaces;			// per instance
	std::vector<uint32_t>				decals;					// decal instances
	std::vector<std::pair<uint64_t, std::pair<uint32_t, const srfTriangles_t *>>>	decalOrder;	// sort key, instance, its mesh
	std::vector<const srfTriangles_t *>	decalMeshes;			// of decals
	int									numJoinedDecals;
	int									numTransmittingDecals;
	std::vector<vkGpuGeometry_t>		geometries;
	std::vector<int>					aheadGeometry;			// opaque meshes that nobody sees yet, their acceleration structures are made too
	std::vector<std::pair<int, uint64_t>>	copiedAhead;		// ( slot, aheadView ) of such meshes that are still on their way
	uint64_t							viewNum;				// counts the views, from 1
	bool								poolGrown;
	int									newMeshes;				// r_vkShowMeshCopies: since the last view
	uint64_t							newMeshBytes;
	std::vector<idDrawVert>				dynamicVertices;
	std::vector<vkPosedGeometry_t>		posedGeometry;
	uint32_t							numPosedVertices;		// after the dynamicVertices in the buffer
	// behind those, all of the blood's surface
	std::unordered_map<uint32_t, int>	fluidGeometry;			// srfTriangles_t::gpuMesh -> index in geometries
	uint32_t							fluidVertices, fluidIndexes;
	uint32_t							fluidFirstVertex, fluidFirstIndex;
	std::vector<uint32_t>				dynamicIndexes;
	// the front of the two dynamic buffers keeps its contents from frame to frame
	std::unordered_map<uint64_t, vkKeptPose_t>	keptPoses;		// ( entity, mesh, material ) -> posed vertexes
	idVkRangeAllocator					keptAlloc;
	uint32_t							keptVertices;			// size of the front part
	uint32_t							keptVerticesMissing;	// what didn't fit in the last view
	nvrhi::IBuffer *					keptVertexBuffer;		// the buffer that holds them
	std::unordered_map<uint64_t, vkKeptIndexes_t>	keptIndexes;	// ( mesh, level ) -> index list
	std::vector<uint32_t>				keptIndexData;
	uint32_t							keptIndexRoom, keptIndexMissing;
	uint32_t							keptIndexUpload, keptIndexUploadEnd;	// what this view's upload pass sends
	nvrhi::IBuffer *					keptIndexBuffer;
	uint64_t							keptSweepSerial;
	idVkViewMap							slotToGeometry;
	std::vector<int>					geometrySlots;			// geometries -> static slot, -1 dynamic
	std::unordered_map<uint64_t, int>	deformedGeometry;		// ( static slot, space ) -> index in geometries
	// streamed blocks of animated models this view, so a surface drawn
	// again (shadow casters, other passes) shares one copy, and the refit identity of each such geometry
	std::unordered_map<const vertCache_t *, int>	freshAnimated;	// block -> index in geometries
	std::unordered_set<uint64_t>		ownDepth;				// meshes a later pass draws over with an equal depth test
	std::vector<uint8_t>				depthInVisBuffer;		// per drawSurf of the view
	std::unordered_map<const vertCache_t *, int>	freshIndexCounts;	// block -> indexes of its full mesh
	std::unordered_map<int, uint64_t>	refitKeys;				// index in geometries -> ( entity, surface ) identity
	std::unordered_map<int, uint64_t>	refitVersions;			// index in geometries -> source snapshot
	std::unordered_map<uint64_t, int>	lodGeometry;			// ( static slot, level ) -> index in geometries

	nvrhi::BufferHandle					instanceBuffer;
	nvrhi::BufferHandle					surfaceBuffer;
	nvrhi::BufferHandle					geometryBuffer;
	nvrhi::BufferHandle					dynamicVertexBuffer;
	nvrhi::BufferHandle					dynamicIndexBuffer;

	// last frame's transforms, by render entity index
	std::unordered_map<int, vkPrevTransform_t>	prevTransforms;
	uint64_t							lastViewSerial;

	// persistent surface ids: key (entity, material, occurrence) -> id
	std::unordered_map<uint64_t, vkPersistentId_t>	persistentIds;
	idList<uint32_t>					freeIds;
	uint32_t							nextId;
	idVkViewMap							occurrences;			// per view scratch (was std::unordered_map)
	idVkViewMap							drawn;					// ( geometry, space ) -> instance
	idVkViewMap							casters;				// ( mesh, space, material ) of a static shadow caster -> instance
	vkSentTable_t						sentInstances, sentSurfaces, sentGeometries;
	std::vector<vkKeptSurface_t>		keptSurfaces;			// by material index
	uint32_t							keptSurfaceView;

	vkSceneStats_t						stats;
} vks;

/*
================================================================================================

	Buffers

================================================================================================
*/

/*
====================
VK_CreateSceneBuffer
====================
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

/*
====================
VK_EnsureBuffer
====================
*/
static void VK_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride, bool vertex, bool index, bool uav ) {
	bytes = Max( bytes, (uint64_t)stride * 256 );
	if ( buffer && buffer->getDesc().byteSize >= bytes ) {
		return;
	}
	uint64_t size = bytes + bytes / 2;
	size = ( size + 65535 ) & ~(uint64_t)65535;
	buffer = VK_CreateSceneBuffer( name, size, stride, vertex, index, uav );
}

static void VK_KeptPoses_Clear( void );

/*
====================
VK_PoolBytes
====================
*/
static uint64_t VK_PoolBytes( void ) {
	nvrhi::IBuffer *pools[5] = { vks.staticVertices, vks.staticIndexes, vks.meshlets, vks.meshletVertices, vks.meshletTriangles };
	uint64_t bytes = 0;
	for ( int i = 0; i < 5; i++ ) {
		bytes += pools[i] ? pools[i]->getDesc().byteSize : 0;
	}
	return bytes;
}

/*
====================
VK_PoolLimit
====================
*/
static uint64_t VK_PoolLimit( void ) {
	const uint64_t MB = 1024 * 1024;
	if ( r_vkSceneMaxMB.GetInteger() > 0 ) {
		return (uint64_t)r_vkSceneMaxMB.GetInteger() * MB;
	}
	int used, budget, card;
	R_Stats_VideoMemory( &used, &budget, &card );
	return (uint64_t)card * MB / 4;
}

/*
====================
VK_GrowPool

	A larger buffer with the same contents. The copy goes where the writes that filled the old buffer went, after them and
	in front of every pass that reads the new one; the binding sets follow, they are looked up by buffer.
====================
*/
static bool VK_GrowPool( nvrhi::BufferHandle &buffer, idVkRangeAllocator &alloc, uint32_t count ) {
	const uint64_t MB = 1024 * 1024;
	const nvrhi::BufferDesc old = buffer->getDesc();
	const uint64_t limit = VK_PoolLimit();
	const uint64_t bytes = VK_PoolBytes();
	if ( bytes >= limit ) {
		return false;
	}
	// one storage buffer binding holds 4 GB at most, on some cards 2
	const uint64_t most = Min( limit - bytes, 2048 * MB - Min( 2048 * MB, old.byteSize ) ) / old.structStride;
	const uint64_t added = Min( Max( (uint64_t)alloc.Capacity() / 2, (uint64_t)count ), most );
	if ( added < count ) {
		return false;
	}
	nvrhi::BufferDesc desc = old;
	desc.byteSize = ( (uint64_t)alloc.Capacity() + added ) * old.structStride;
	nvrhi::BufferHandle larger = vkr.device->createBuffer( desc );
	if ( !larger ) {
		return false;
	}
	VK_CopyList()->copyBuffer( larger, 0, buffer, 0, (uint64_t)alloc.Capacity() * old.structStride );
	buffer = larger;
	vks.poolGrown = true;
	const vkRange_t range = { alloc.Capacity(), (uint32_t)added };
	alloc.Grow( range );
	common->Printf( "Vulkan: %s grew from %d to %d MB\n", old.debugName.c_str(), (int)( old.byteSize / MB ), (int)( desc.byteSize / MB ) );
	return true;
}

/*
====================
VK_PoolAlloc
====================
*/
static bool VK_PoolAlloc( nvrhi::BufferHandle &buffer, idVkRangeAllocator &alloc, uint32_t count, vkRange_t &range ) {
	return alloc.Alloc( count, range ) || ( count > 0 && VK_GrowPool( buffer, alloc, count ) && alloc.Alloc( count, range ) );
}

/*
====================
VK_EvictUnseen

	The pools may not grow any more: the meshes that no view has had for longest leave. Their room returns when the frames
	in flight are done, until then the new mesh is streamed. One that comes back into view is copied again.
====================
*/
static void VK_EvictUnseen( uint32_t numVerts, uint32_t numIndexes ) {
	if ( vks.evictSerial == vkr.frameSerial ) {
		return;
	}
	vks.evictSerial = vkr.frameSerial;
	std::vector<std::pair<uint64_t, int>> unseen;
	for ( int i = 0; i < vks.slots.Num(); i++ ) {
		const vkStaticGeometry_t &geo = vks.slots[i];
		if ( geo.inUse && geo.owner && geo.usedSerial + VK_EVICT_UNSEEN_FRAMES < vkr.frameSerial ) {
			unseen.push_back( std::make_pair( geo.usedSerial, i ) );
		}
	}
	std::sort( unseen.begin(), unseen.end() );
	// more than asked for, the free ranges are rarely in one piece
	const uint64_t wantVerts = Max( (uint64_t)numVerts * 4, (uint64_t)vks.vertexAlloc.Capacity() / 16 );
	const uint64_t wantIndexes = Max( (uint64_t)numIndexes * 4, (uint64_t)vks.indexAlloc.Capacity() / 16 );
	uint64_t verts = 0, indexes = 0;
	for ( size_t i = 0; i < unseen.size() && ( verts < wantVerts || indexes < wantIndexes ); i++ ) {
		const vkStaticGeometry_t &geo = vks.slots[unseen[i].second];
		vertCache_t *owner = geo.owner;
		verts += geo.vertexes.count;
		indexes += geo.indexes.count;
		VK_Scene_FreeCacheBlock( owner->vkSceneGeometry );
		owner->vkSceneGeometry = -1;
	}
}

/*
====================
VK_StaticRoom

	Room for a mesh in the static pools, before any work is put into it
====================
*/
static bool VK_StaticRoom( uint32_t numVerts, uint32_t numIndexes ) {
	if ( ( vks.vertexAlloc.HasRoom( numVerts ) || VK_GrowPool( vks.staticVertices, vks.vertexAlloc, numVerts ) )
		&& ( vks.indexAlloc.HasRoom( numIndexes ) || VK_GrowPool( vks.staticIndexes, vks.indexAlloc, numIndexes ) ) ) {
		return true;
	}
	VK_EvictUnseen( numVerts, numIndexes );
	if ( !vks.poolFullWarned ) {
		common->Warning( "Vulkan: the memory for meshes is full (%d MB), raise r_vkSceneMaxMB", (int)( VK_PoolBytes() >> 20 ) );
		vks.poolFullWarned = true;
	}
	return false;
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Scene_Init
====================
*/
void VK_Scene_Init( void ) {
	if ( !vkr.device ) {
		return;
	}
	uint32_t numVerts = (uint32_t)( (uint64_t)r_vkSceneVertexMB.GetInteger() * 1024 * 1024 / VK_SceneVertexBytes() );
	uint32_t numIndexes = (uint32_t)( (uint64_t)r_vkSceneIndexMB.GetInteger() * 1024 * 1024 / sizeof( uint32_t ) );
	// room for the relief meshes on top of the original geometry. Half a vertex per
	// triangle inside a mesh, more along its cut outline (measured 0.51 to 0.55).
	const uint32_t reliefTris = VK_Relief_PoolTriangles();
	numVerts += reliefTris / 100 * 58;
	numIndexes += reliefTris * 3;
	vks.staticVertices = VK_CreateSceneBuffer( "scene static vertices", (uint64_t)numVerts * VK_SceneVertexBytes(), VK_SceneVertexBytes(), true, false, false );
	vks.staticIndexes = VK_CreateSceneBuffer( "scene static indexes", (uint64_t)numIndexes * sizeof( uint32_t ), sizeof( uint32_t ), false, true, false );
	vks.vertexAlloc.Init( numVerts );
	vks.indexAlloc.Init( numIndexes );

	// the meshlet budget is split: about 1 meshlet per 100 triangles, 0.75 vertex entries and 1 triangle
	// entry per triangle; sized from the MB budget with those ratios
	uint64_t meshletBytes = (uint64_t)r_vkSceneMeshletMB.GetInteger() * 1024 * 1024;
	uint64_t perTri = sizeof( vkGpuMeshlet_t ) / 100 + 3 + sizeof( uint32_t );	// ~ bytes per triangle (coarser versions count too)
	uint32_t numTris = (uint32_t)( meshletBytes / perTri ) + reliefTris;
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
	vks.oldMeshlets.clear();
	vks.poolFullWarned = false;
	vks.evictSerial = 0;
	VK_KeptPoses_Clear();
	vks.prevTransforms.clear();
	vks.lastViewSerial = 0;
	memset( &vks.stats, 0, sizeof( vks.stats ) );
	vks.initialized = true;
}

/*
====================
VK_ClearViewLists

	What is collected anew for every view
====================
*/
static void VK_ClearViewLists( void ) {
	vks.instances.clear();
	vks.instanceSpaces.clear();
	vks.surfaces.clear();
	vks.decals.clear();
	vks.decalMeshes.clear();
	vks.geometries.clear();
	vks.geometrySlots.clear();
	vks.freshAnimated.clear();
	vks.freshIndexCounts.clear();
	vks.refitKeys.clear();
	vks.refitVersions.clear();
	vks.dynamicVertices.clear();
	vks.dynamicIndexes.clear();
	vks.slotToGeometry.Clear();
}

/*
====================
VK_Scene_Shutdown
====================
*/
void VK_Scene_Shutdown( void ) {
	vks.initialized = false;
	VK_KeptPoses_Clear();
	vks.instanceBuffer = nullptr;
	vks.surfaceBuffer = nullptr;
	vks.geometryBuffer = nullptr;
	vks.sentInstances.buffer = vks.sentSurfaces.buffer = vks.sentGeometries.buffer = NULL;
	vks.dynamicVertexBuffer = nullptr;
	vks.dynamicIndexBuffer = nullptr;
	vks.staticVertices = nullptr;
	vks.staticIndexes = nullptr;
	vks.meshlets = nullptr;
	vks.meshletVertices = nullptr;
	vks.meshletTriangles = nullptr;
	vks.persistentIds.clear();
	vks.freeIds.Clear();
	vks.occurrences.Clear();
	vks.slots.Clear();
	vks.freeSlots.Clear();
	vks.pendingFree.Clear();
	vks.oldMeshlets.clear();
	vks.copiedAhead.clear();
	vks.prevTransforms.clear();
	VK_ClearViewLists();

	// a vid_restart keeps the vertex cache, whose blocks still name slots of the old pools: a new
	// generation makes those names invalid (see VK_SlotOfBlock)
	vks.generation = ( vks.generation + 1 ) & VK_SLOT_GENERATION_MASK;
}

/*
================================================================================================

	Static geometry

================================================================================================
*/

/*
====================
VK_SlotOfBlock

	The slot a vertex cache block occupies in the current pools, -1 = none
====================
*/
static int VK_SlotOfBlock( int blockValue ) {
	if ( blockValue < 0 || ( ( blockValue >> VK_SLOT_GENERATION_SHIFT ) & VK_SLOT_GENERATION_MASK ) != vks.generation ) {
		return -1;
	}
	const int slot = blockValue & VK_SLOT_MASK;
	if ( slot >= vks.slots.Num() || !vks.slots[slot].inUse ) {
		return -1;
	}
	return slot;
}

/*
====================
VK_Scene_FreeCacheBlock
====================
*/
void VK_Scene_FreeCacheBlock( int blockValue ) {
	if ( !vks.initialized ) {
		return;
	}
	const int geometrySlot = VK_SlotOfBlock( blockValue );
	if ( geometrySlot < 0 ) {
		return;
	}
	vks.slots[geometrySlot].inUse = false;
	VK_ClusterLod_Cancel( vks.slots[geometrySlot].lodTicket );
	vks.slots[geometrySlot].freedSerial = vkr.frameSerial;
	vks.pendingFree.Append( geometrySlot );
}

/*
====================
VK_ReclaimSlots

	Returns ranges of freed slots whose last possible reader finished
====================
*/
static void VK_ReclaimSlots( void ) {
	for ( size_t i = 0; i < vks.oldMeshlets.size(); ) {
		if ( vks.oldMeshlets[i].freedSerial > vkr.completedSerial ) {
			i++;
			continue;
		}
		vks.meshletAlloc.Free( vks.oldMeshlets[i].meshlets );
		vks.meshletVertAlloc.Free( vks.oldMeshlets[i].verts );
		vks.meshletTriAlloc.Free( vks.oldMeshlets[i].tris );
		vks.oldMeshlets[i] = vks.oldMeshlets.back();
		vks.oldMeshlets.pop_back();
	}
	for ( int i = 0; i < vks.pendingFree.Num(); ) {
		const int slot = vks.pendingFree[i];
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
		VK_RT_FreeSlot( slot );		// its BLAS goes too
		VK_Lod_FreeSlot( slot );
		memset( &geo, 0, sizeof( geo ) );
		vks.freeSlots.Append( slot );
		vks.pendingFree.RemoveIndex( i );
	}
}

/*
====================
VK_AppendMeshlet

	Split out of VK_ComputeMeshlets, shared with vk_clusterlod.cpp
====================
*/
void VK_AppendMeshlet( const void *verts, size_t stride, size_t numVerts, const unsigned int *clusterVerts, unsigned int numClusterVerts,
		const unsigned char *clusterTris, unsigned int numTris, vkMeshletData_t &out ) {
	// meshoptimizer's normal cone is for counter clockwise front faces; Doom 3 draws the clockwise side
	// of front sided materials, so the cone is computed with the winding reversed
	unsigned char reversed[VK_MESHLET_MAX_TRIS * 3];
	for ( unsigned int t = 0; t < numTris; t++ ) {
		reversed[t * 3 + 0] = clusterTris[t * 3 + 0];
		reversed[t * 3 + 1] = clusterTris[t * 3 + 2];
		reversed[t * 3 + 2] = clusterTris[t * 3 + 1];
	}
	const meshopt_Bounds b = meshopt_computeMeshletBounds( clusterVerts, reversed, numTris, (const float *)verts, numVerts, stride );	// the position is first
	vkGpuMeshlet_t g;
	memset( &g, 0, sizeof( g ) );
	g.vertexOffset = (uint32_t)out.verts.size();
	g.triangleOffset = (uint32_t)out.tris.size();
	g.vertexCount = numClusterVerts;
	g.triangleCount = numTris;
	for ( int k = 0; k < 3; k++ ) {
		g.sphere[k] = b.center[k];
		g.coneApex[k] = b.cone_apex[k];
		g.coneAxisCutoff[k] = b.cone_axis[k];
	}
	g.sphere[3] = b.radius;
	g.coneAxisCutoff[3] = b.cone_cutoff;
	out.meshlets.push_back( g );
	out.verts.insert( out.verts.end(), clusterVerts, clusterVerts + numClusterVerts );
	for ( unsigned int t = 0; t < numTris; t++ ) {
		const unsigned char *c = clusterTris + t * 3;
		out.tris.push_back( (uint32_t)c[0] | ( (uint32_t)c[1] << 8 ) | ( (uint32_t)c[2] << 16 ) );
	}
}

/*
====================
VK_ComputeMeshlets

	Splits static geometry into meshlets (meshoptimizer): per meshlet the bounding sphere and normal cone for
	culling, its vertex list and its triangles as packed 8 bit local indexes.
	apart from the upload, so that the relief's threads can do this part
====================
*/
void VK_ComputeMeshlets( const void *verts, size_t numVerts, const uint32_t *indexes, size_t numIndexes, vkMeshletData_t &out, size_t stride ) {
	out.meshlets.clear();
	out.verts.clear();
	out.tris.clear();
	size_t maxMeshlets = meshopt_buildMeshletsBound( numIndexes, VK_MESHLET_MAX_VERTS, VK_MESHLET_MAX_TRIS );
	std::vector<meshopt_Meshlet> meshlets( maxMeshlets );
	std::vector<unsigned int> meshletVertices( numIndexes );
	std::vector<unsigned char> meshletTriangles( numIndexes );
	const float *positions = (const float *)verts;		// the position is first
	size_t count = meshopt_buildMeshlets( meshlets.data(), meshletVertices.data(), meshletTriangles.data(), indexes, numIndexes,
		positions, numVerts, stride, VK_MESHLET_MAX_VERTS, VK_MESHLET_MAX_TRIS, 0.25f );
	if ( count == 0 ) {
		return;
	}
	for ( size_t i = 0; i < count; i++ ) {
		const meshopt_Meshlet &m = meshlets[i];
		meshopt_optimizeMeshlet( &meshletVertices[m.vertex_offset], &meshletTriangles[m.triangle_offset], m.triangle_count, m.vertex_count );
		VK_AppendMeshlet( verts, stride, numVerts, &meshletVertices[m.vertex_offset], m.vertex_count,
			&meshletTriangles[m.triangle_offset], m.triangle_count, out );
	}
}

/*
====================
VK_UploadMeshlets

	Uploads meshlets; when the pools are full the ranges stay empty and the geometry is drawn as linear clusters
====================
*/
static void VK_UploadMeshlets( const vkMeshletData_t &data, vkRange_t &meshletRange, vkRange_t &vertRange, vkRange_t &triRange ) {
	const size_t count = data.meshlets.size();
	if ( count == 0 ) {
		return;
	}
	if ( !VK_PoolAlloc( vks.meshlets, vks.meshletAlloc, (uint32_t)count, meshletRange ) ) {
		meshletRange.count = 0;
	} else if ( !VK_PoolAlloc( vks.meshletVertices, vks.meshletVertAlloc, (uint32_t)data.verts.size(), vertRange ) ) {
		vks.meshletAlloc.Free( meshletRange );
		meshletRange.count = 0;
	} else if ( !VK_PoolAlloc( vks.meshletTriangles, vks.meshletTriAlloc, (uint32_t)data.tris.size(), triRange ) ) {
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
	std::vector<vkGpuMeshlet_t> gpuMeshlets( data.meshlets );
	for ( size_t i = 0; i < count; i++ ) {
		gpuMeshlets[i].vertexOffset += vertRange.first;
		gpuMeshlets[i].triangleOffset += triRange.first;
	}
	nvrhi::ICommandList *cmd = VK_CopyList();
	cmd->writeBuffer( vks.meshlets, gpuMeshlets.data(), count * sizeof( vkGpuMeshlet_t ), (uint64_t)meshletRange.first * sizeof( vkGpuMeshlet_t ) );
	cmd->writeBuffer( vks.meshletVertices, data.verts.data(), data.verts.size() * sizeof( uint32_t ), (uint64_t)vertRange.first * sizeof( uint32_t ) );
	cmd->writeBuffer( vks.meshletTriangles, data.tris.data(), data.tris.size() * sizeof( uint32_t ), (uint64_t)triRange.first * sizeof( uint32_t ) );
}

/*
====================
VK_Scene_AddMeshlets
====================
*/
bool VK_Scene_AddMeshlets( const vkMeshletData_t &data, vkMeshletRanges_t &ranges ) {
	memset( &ranges, 0, sizeof( ranges ) );
	VK_UploadMeshlets( data, ranges.meshlets, ranges.verts, ranges.tris );
	return ranges.meshlets.count > 0;
}

/*
====================
VK_Scene_FreeMeshlets
====================
*/
void VK_Scene_FreeMeshlets( const vkMeshletRanges_t &ranges ) {
	if ( vks.initialized && ranges.meshlets.count > 0 ) {
		vks.meshletAlloc.Free( ranges.meshlets );
		vks.meshletVertAlloc.Free( ranges.verts );
		vks.meshletTriAlloc.Free( ranges.tris );
	}
}

// shaders/vertex_format.glsl has the format and reads it. Saves 40% of the memory of all meshes, and as much of what the graphics
// card reads per vertex. Costs a decode of three directions where a pixel is shaded and a pass over the vertexes that
// the processor still poses or builds in a frame.
idCVar r_vkPackedVertexes( "r_vkPackedVertexes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: keep the vertexes of walls, props and monsters in 36 instead of 60 bytes (needs vid_restart)" );
static bool vkPackedVertexes = false;

typedef struct {
	float		xyz[3];
	float		st[2];
	int16_t		normal[2];
	int16_t		tangents[2][2];
	byte		color[4];
} vkPackedVertex_t;
typedef char packedVertexSizeCheck_t[sizeof( vkPackedVertex_t ) == 36 ? 1 : -1];

/*
====================
VK_LatchVertexFormat
====================
*/
void VK_LatchVertexFormat( void ) {
	vkPackedVertexes = r_vkPackedVertexes.GetBool();
}

/*
====================
VK_SceneVertexBytes
====================
*/
uint32_t VK_SceneVertexBytes( void ) {
	return vkPackedVertexes ? sizeof( vkPackedVertex_t ) : sizeof( idDrawVert );
}

/*
====================
VK_PackDirection

	PackDirection() of vertex_format.glsl
====================
*/
static ID_INLINE void VK_PackDirection( const idVec3 &v, int16_t out[2] ) {
	const float sum = idMath::Fabs( v.x ) + idMath::Fabs( v.y ) + idMath::Fabs( v.z );
	if ( !( sum > 1e-20f ) ) {
		out[0] = out[1] = -32767;
		return;
	}
	const float scale = 1.0f / sum;
	float x = v.x * scale, y = v.y * scale;
	if ( v.z < 0.0f ) {
		const float ax = 1.0f - idMath::Fabs( y ), ay = 1.0f - idMath::Fabs( x );
		x = x >= 0.0f ? ax : -ax;
		y = y >= 0.0f ? ay : -ay;
	}
	out[0] = (int16_t)( x * 32767.0f + ( x >= 0.0f ? 0.5f : -0.5f ) );
	out[1] = (int16_t)( y * 32767.0f + ( y >= 0.0f ? 0.5f : -0.5f ) );
	if ( out[0] <= -32767 && out[1] <= -32767 ) {
		out[0] = out[1] = 32767;	// straight down has four corners, this one stands for no direction
	}
}

/*
====================
VK_WriteSceneVertexes
====================
*/
static void VK_WriteSceneVertexes( nvrhi::ICommandList *cmd, nvrhi::IBuffer *buffer, const idDrawVert *verts, size_t count, uint32_t first ) {
	if ( !vkPackedVertexes ) {
		cmd->writeBuffer( buffer, verts, count * sizeof( idDrawVert ), (uint64_t)first * sizeof( idDrawVert ) );
		return;
	}
	static thread_local std::vector<vkPackedVertex_t> packed;	// static meshes on the main thread, dynamic ones on a recording thread
	packed.resize( count );
	for ( size_t i = 0; i < count; i++ ) {
		const idDrawVert &v = verts[i];
		vkPackedVertex_t &p = packed[i];
		memcpy( p.xyz, &v.xyz, sizeof( p.xyz ) );
		memcpy( p.st, &v.st, sizeof( p.st ) );
		VK_PackDirection( v.normal, p.normal );
		VK_PackDirection( v.tangents[0], p.tangents[0] );
		VK_PackDirection( v.tangents[1], p.tangents[1] );
		memcpy( p.color, v.color, sizeof( p.color ) );
	}
	cmd->writeBuffer( buffer, packed.data(), count * sizeof( vkPackedVertex_t ), (uint64_t)first * sizeof( vkPackedVertex_t ) );
	if ( packed.capacity() > 262144 ) {
		std::vector<vkPackedVertex_t>().swap( packed );		// one huge mesh at level load
	}
}

/*
====================
VK_FindShaderBinary

	The shaders have the format as specialization constants. NVRHI would want them at every place that makes a pipeline, so the
	defaults in the byte code are changed instead: a boolean one is the instruction OpSpecConstantFalse or OpSpecConstantTrue.
	Some shaders come a second time with 16-bit maths (compile_shaders.py), for the cards that VK_UseHalfFloats() picks.
====================
*/
const vkShaderBinary_t *VK_FindShaderBinary( const char *name, bool packedInput ) {
	const vkShaderBinary_t *bin = vkr.halfFloats ? VK_FindGeneratedShader( va( "%s.16", name ) ) : NULL;
	if ( !bin ) {
		bin = VK_FindGeneratedShader( name );
	}
	if ( !bin || !vkPackedVertexes ) {
		return bin;
	}
	struct variant_t {
		std::vector<unsigned int>	code;
		vkShaderBinary_t			bin;
	};
	static std::mutex lock;
	static std::unordered_map<std::string, std::unique_ptr<variant_t>> variants;
	std::lock_guard<std::mutex> guard( lock );
	std::unique_ptr<variant_t> &variant = variants[std::string( bin->name ) + ( packedInput ? "+" : "" )];
	if ( variant ) {
		return &variant->bin;
	}
	variant.reset( new variant_t );
	variant->code.assign( bin->code, bin->code + bin->size / sizeof( unsigned int ) );
	std::vector<unsigned int> &code = variant->code;
	const unsigned int OP_DECORATE = 71, SPEC_ID = 1, OP_SPEC_FALSE = 49, OP_SPEC_TRUE = 48;
	unsigned int ids[2] = { 0, 0 };
	for ( size_t i = 5; i < code.size() && ( code[i] >> 16 ) != 0; i += code[i] >> 16 ) {
		const unsigned int op = code[i] & 0xffff;
		if ( op == OP_DECORATE && ( code[i] >> 16 ) == 4 && code[i + 2] == SPEC_ID ) {
			if ( code[i + 3] == 40 ) {
				ids[0] = code[i + 1];
			} else if ( code[i + 3] == 41 && packedInput ) {
				ids[1] = code[i + 1];
			}
		} else if ( op == OP_SPEC_FALSE && code[i + 2] != 0 && ( code[i + 2] == ids[0] || code[i + 2] == ids[1] ) ) {
			code[i] = ( code[i] & 0xffff0000u ) | OP_SPEC_TRUE;
		}
	}
	variant->bin.name = bin->name;
	variant->bin.code = code.data();
	variant->bin.size = bin->size;
	return &variant->bin;
}

/*
====================
VK_AddStaticSlot

	The pool part of VK_RegisterStatic, also for meshes without a cache block
====================
*/
static int VK_AddStaticSlot( const void *verts, uint32_t numVerts, const void *indexes, uint32_t numIndexes, const vkMeshletData_t &meshlets,
		const idBounds &bounds ) {
	vkRange_t vr, ir;
	// was a warning as soon as a pool was full
	if ( !VK_StaticRoom( numVerts, numIndexes ) || !vks.vertexAlloc.Alloc( numVerts, vr ) ) {
		return -1;
	}
	if ( !vks.indexAlloc.Alloc( numIndexes, ir ) ) {
		vks.vertexAlloc.Free( vr );
		return -1;
	}

	// executes in front of the frame graph
	nvrhi::ICommandList *cmd = VK_CopyList();
	VK_WriteSceneVertexes( cmd, vks.staticVertices, (const idDrawVert *)verts, numVerts, vr.first );
	cmd->writeBuffer( vks.staticIndexes, indexes, (size_t)numIndexes * sizeof( uint32_t ), (uint64_t)ir.first * sizeof( uint32_t ) );

	vkRange_t mr = { 0, 0 }, mvr = { 0, 0 }, mtr = { 0, 0 };
	VK_UploadMeshlets( meshlets, mr, mvr, mtr );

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
	geo.indexSource = NULL;
	geo.numIndexes = (int)numIndexes;
	geo.bounds = bounds;
	geo.freedSerial = 0;
	geo.owner = NULL;
	geo.usedSerial = vkr.frameSerial;
	geo.aheadView = 0;
	geo.lodTicket = 0;
	geo.clusterLod = false;
	geo.numFullMeshlets = 0;
	// the vertexes aren't kept on this side
	double area = 0.0;
	const idDrawVert *dv = (const idDrawVert *)verts;
	const uint32_t *ix = (const uint32_t *)indexes;
	for ( uint32_t i = 0; i + 2 < numIndexes; i += 3 ) {
		const idVec2 a = dv[ix[i + 1]].st - dv[ix[i]].st, b = dv[ix[i + 2]].st - dv[ix[i]].st;
		area += idMath::Fabs( a.x * b.y - a.y * b.x ) * 0.5f;
	}
	geo.texCoordArea = numIndexes >= 3 ? (float)( area / ( numIndexes / 3 ) ) : 0.0f;
	return slot;
}

/*
====================
VK_Scene_SetMeshlets

	The meshlets of a slot's mesh are ready, or later its levels, which replace them. Without room for them the slot
	keeps what it has.
====================
*/
void VK_Scene_SetMeshlets( int slot, uint32_t ticket, const vkMeshletData_t &data, uint32_t numFullMeshlets ) {
	if ( !vks.initialized || slot >= vks.slots.Num() || !vks.slots[slot].inUse || vks.slots[slot].lodTicket != ticket ) {
		return;
	}
	vkStaticGeometry_t &geo = vks.slots[slot];
	vkRange_t mr = { 0, 0 }, mvr = { 0, 0 }, mtr = { 0, 0 };
	VK_UploadMeshlets( data, mr, mvr, mtr );
	if ( mr.count == 0 ) {
		return;
	}
	if ( geo.meshlets.count ) {
		const vkOldMeshlets_t old = { geo.meshlets, geo.meshletVerts, geo.meshletTris, vkr.frameSerial };
		vks.oldMeshlets.push_back( old );
	}
	geo.meshlets = mr;
	geo.meshletVerts = mvr;
	geo.meshletTris = mtr;
	geo.numFullMeshlets = numFullMeshlets;
}

/*
====================
VK_RegisterStatic

	Copies a static block into the pools; -1 when they are full (the caller streams it instead)
====================
*/
static int VK_RegisterStatic( vertCache_t *block, const srfTriangles_t *tri, const void *verts, const void *indexes, bool withMeshlets ) {
	// without room the meshlets were worked out for nothing, in every frame
	if ( !VK_StaticRoom( (uint32_t)tri->numVerts, (uint32_t)tri->numIndexes ) ) {
		return -1;
	}
	vkMeshletData_t meshlets;
	if ( withMeshlets ) {
	// glIndex_t is a 32 bit int, the same bits as unsigned
	VK_ComputeMeshlets( verts, (size_t)tri->numVerts, (const uint32_t *)indexes, (size_t)tri->numIndexes, meshlets );
	}
	const int slot = VK_AddStaticSlot( verts, (uint32_t)tri->numVerts, indexes, (uint32_t)tri->numIndexes, meshlets, tri->bounds );
	if ( slot >= 0 ) {
		vks.slots[slot].indexSource = indexes;
		vks.slots[slot].owner = block;
		block->vkSceneGeometry = slot | ( vks.generation << VK_SLOT_GENERATION_SHIFT );
	}
	return slot;
}

/*
====================
VK_Scene_AddStaticMesh
====================
*/
int VK_Scene_AddStaticMesh( const void *drawVerts, uint32_t numVerts, const uint32_t *indexes, uint32_t numIndexes,
		const vkMeshletData_t &meshlets, const idBounds &bounds ) {
	if ( !vks.initialized ) {
		return -1;
	}
	return VK_AddStaticSlot( drawVerts, numVerts, indexes, numIndexes, meshlets, bounds );
}

/*
====================
VK_Scene_FreeStaticMesh

	The ranges return once the frames that may still read them finished
====================
*/
void VK_Scene_FreeStaticMesh( int slot ) {
	if ( !vks.initialized || slot < 0 || slot >= vks.slots.Num() || !vks.slots[slot].inUse ) {
		return;
	}
	vks.slots[slot].inUse = false;
	vks.slots[slot].freedSerial = vkr.frameSerial;
	vks.pendingFree.Append( slot );
}

static bool VK_IsKeptPoseBlock( const drawSurf_t *surf );

/*
====================
VK_Scene_StaticSurface

	The depth, glow, fog and decal draws of the frame list copied the vertexes
	and indexes of every surface to the graphics card in every frame, walls and props included. A surface that is in the
	static pools is drawn from there instead: the same vertexes and the same index list, so the depths stay equal.
	A light's list of the triangles it reaches (fog, blend lights) is another list for the same vertexes: indexRange.count is 0
	then, and the caller copies only its indexes.
====================
*/
bool VK_Scene_StaticSurface( const drawSurf_t *surf, const void *indexes, vkRange_t &vertexes, vkRange_t &indexRange ) {
	const srfTriangles_t *tri = surf->geo;
	const vertCache_t *block = tri->ambientCache;
	if ( !vks.initialized || !block || block->tag == TAG_TEMP || block->user == NULL || tri->pose != NULL
		 || ( r_vkStreamAnimated.GetBool() && VK_IsKeptPoseBlock( surf ) ) ) {
		return false;
	}
	const int slot = VK_SlotOfBlock( block->vkSceneGeometry );
	if ( slot < 0 || !vks.slots[slot].inUse || vks.slots[slot].aheadView == vks.viewNum ) {
		return false;
	}
	vertexes = vks.slots[slot].vertexes;
	indexRange = vks.slots[slot].indexes;
	if ( vks.slots[slot].indexSource != indexes || vks.slots[slot].numIndexes != tri->numIndexes ) {
		if ( tri->ambientSurface == NULL || vks.slots[slot].indexSource != tri->ambientSurface->indexes ) {
			return false;
		}
		indexRange.count = 0;
	}
	return true;
}

/*
====================
VK_Scene_StaticMeshRanges
====================
*/
bool VK_Scene_StaticMeshRanges( int slot, vkRange_t &vertexes, vkRange_t &indexes ) {
	if ( !vks.initialized || slot < 0 || slot >= vks.slots.Num() || !vks.slots[slot].inUse ) {
		return false;
	}
	vertexes = vks.slots[slot].vertexes;
	indexes = vks.slots[slot].indexes;
	return true;
}

/*
====================
VK_SetGeometryBounds
====================
*/
static void VK_SetGeometryBounds( vkGpuGeometry_t &g, const idBounds &b ) {
	for ( int i = 0; i < 3; i++ ) {
		g.boundsMin[i] = b[0][i];
		g.boundsMax[i] = b[1][i];
	}
}

/*
====================
VK_MotionKey

	Names a mesh whose vertexes move for vk_motion.cpp: the same value in every frame for the same mesh of
	the same entity. mesh: what tells the entity's meshes apart. indexes: of a mesh without a skeleton, whose
	vertexes are only the same ones as long as its triangles are (cloth and water keep them, blood doesn't).
====================
*/
static uint64_t VK_MotionKey( const drawSurf_t *surf, uint64_t mesh, const glIndex_t *indexes, int numIndexes ) {
	// only an identity: with r_renderThread the game may be freeing the entityDef right now
	uint64_t key = (uint64_t)(uintptr_t)surf->space->entityDef * 0x9E3779B97F4A7C15ull;
	key ^= (uint64_t)(uintptr_t)surf->material * 0xC2B2AE3D27D4EB4Full;
	key ^= ( mesh + 1 ) * 0x165667B19E3779F9ull;
	if ( indexes ) {
		// a sample is enough to notice another triangulation and cheap enough for every frame
		const int step = Max( 1, numIndexes / 61 );
		uint64_t hash = (uint64_t)numIndexes;
		for ( int i = 0; i < numIndexes; i += step ) {
			hash = ( hash ^ (uint64_t)(uint32_t)indexes[i] ) * 0x100000001B3ull;
		}
		key ^= hash * 0x9E3779B97F4A7C15ull;
	}
	return key;
}

/*
====================
VK_DeformedGeometry

	A wind deformed copy of a static geometry for one entity of this
	view: indexes copied into the dynamic pool, vertexes reserved there and written by deform.comp in the
	upload pass (vk_deform.cpp)
====================
*/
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
	g.firstVertex = vks.keptVertices + (uint32_t)vks.dynamicVertices.size();	// + the kept part
	g.numVerts = geo.vertexes.count;
	g.firstIndex = vks.keptIndexRoom + (uint32_t)vks.dynamicIndexes.size();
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
	const int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );
	vks.deformedGeometry[key] = index;
	// the wind moves it in every frame
	VK_Motion_Track( index, VK_MotionKey( surf, (uint64_t)slot, NULL, 0 ), 0 );
	return index;
}

static bool VK_IsGBufferDecal( const drawSurf_t *surf );

/*
====================
VK_LodGeometry

	A simplified level of a static geometry, far from the camera: the slot's
	vertexes with a shorter index list from the static index pool (vk_meshlod.cpp keeps it per mesh shape).
	The ray tracing world uses the same level (its BLAS is keyed by slot and level), so shadows match what is drawn.
====================
*/
static int VK_LodGeometry( const drawSurf_t *surf, int slot, const void *verts, const void *indexes ) {
	// renderEntity_t::q4.suppressLOD keeps the full mesh
	if ( surf->space && surf->space->q4SuppressLOD ) {
		return -1;
	}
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
	const int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( slot | ( lod << VK_SLOT_LOD_SHIFT ) );
	vks.lodGeometry[key] = index;
	return index;
}

/*
====================
VK_Scene_AllocIndexes
====================
*/
bool VK_Scene_AllocIndexes( const uint32_t *indexes, uint32_t count, vkRange_t &range ) {
	if ( !vks.initialized || !VK_PoolAlloc( vks.staticIndexes, vks.indexAlloc, count, range ) ) {
		return false;
	}
	VK_CopyList()->writeBuffer( vks.staticIndexes, indexes, (size_t)count * sizeof( uint32_t ), (uint64_t)range.first * sizeof( uint32_t ) );
	return true;
}

/*
====================
VK_Scene_FreeIndexes

	The caller makes sure no frame in flight still reads the range
====================
*/
void VK_Scene_FreeIndexes( const vkRange_t &range ) {
	if ( vks.initialized && range.count ) {
		vks.indexAlloc.Free( range );
	}
}

/*
====================
VK_StaticGeometryIndex

	Index of the surface's geometry in this view's table, -1 = nothing to draw
	the geometry table entry of a static slot, added once per view
====================
*/
static int VK_StaticGeometryIndex( int slot ) {
	const bool lod = VK_ClusterLod_Enabled();
	int &known = vks.slotToGeometry.Get( (uint64_t)slot );
	if ( known >= 0 ) {
		return known;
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
		// with the levels off, the full mesh at the start of the list is all there is
		if ( geo.numFullMeshlets ) {
			g.numFullMeshlets = geo.numFullMeshlets;
			if ( lod ) {
				g.flags |= VK_GEOMETRY_CLUSTER_LOD;
			} else {
				g.numMeshlets = geo.numFullMeshlets;
			}
		}
	} else {
		g.flags |= VK_GEOMETRY_LINEAR;
		g.numMeshlets = ( geo.indexes.count / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	}
	VK_SetGeometryBounds( g, geo.bounds );
	const int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( slot );
	known = index;
	return index;
}

/*
====================
VK_IsKeptPoseBlock

	A block a dynamic model allocated in the last two frames (the back end
	may run a frame behind the front end with r_renderThread)
	r_skipUnchangedPose keeps the skinned snapshot of an entity whose
	pose did not change (a corpse at rest), so its block grows old and the scene used to take it for a static
	mesh: copied into the static pools with meshlets, LOD levels and a static BLAS. Skinned surfaces never went
	down that path before, and resting corpses were reported vanishing on it (build 1224b). An entity the game
	still updates every frame stays on the animated path instead: streamed once per view as before, and its
	BLAS is reused without a refit while the snapshot is unchanged (vk_raytrace.cpp), so the saving of not
	re-skinning it is kept. An entity the game stopped updating ages into the static path as it always did.
====================
*/
static bool VK_IsKeptPoseBlock( const drawSurf_t *surf ) {
	// from the snapshot: with r_renderThread the game may be freeing the entityDef right now
	return surf->space && surf->space->entityDef && surf->space->keptPose;
}

/*
====================
VK_IsRemadeModel

	Dynamic models without joints, like the pieces of the blood's surface, get a whole
	new mesh when they change. Drops keep moving in most pieces, so one that looks settled usually changes again: it is
	streamed for some frames more before it is worth meshlets, static memory and a static BLAS.
====================
*/
static bool VK_IsRemadeModel( const drawSurf_t *surf ) {
	return surf->space->hModel->NumJoints() == 0;
}
const int VK_REMADE_SETTLE_FRAMES = 10;

/*
====================
VK_IsFreshAnimatedBlock
====================
*/
static bool VK_IsFreshAnimatedBlock( const drawSurf_t *surf, const vertCache_t *block ) {
	if ( !r_vkStreamAnimated.GetBool() || !surf->space || !surf->space->hModel ) {
		return false;
	}
	const int age = tr.frameCount - block->allocFrame;
	if ( surf->space->hModel->IsDynamicModel() == DM_STATIC ) {
		// a mesh the game makes anew in a callback (cloth) is no dynamic model, but it changes like one. It was
		// copied into the static pools with meshlets and a new BLAS in every frame, and nothing could follow its
		// vertexes from one frame to the next (vk_motion.cpp).
		return surf->space->callbackMesh && r_vkVertexMotion.GetBool() && age >= 0 && age <= VK_REMADE_SETTLE_FRAMES;
	}
	if ( age >= 0 && age <= VK_REMADE_SETTLE_FRAMES && VK_IsRemadeModel( surf ) ) {
		return true;
	}
	return ( age >= 0 && age <= surf->space->animatedAge ) || VK_IsKeptPoseBlock( surf );
}

// Every monster was posed again in every view, and its index list (600 KB for 50,000 triangles) copied and sent again in
// every frame. Now the vertexes stay where they were posed until the snapshot changes, which bodies at rest and distant
// monsters (r_monsterUpdateLod) make use of, and one copy of each index list serves all monsters of a kind.
// Memory: what the monsters took in the dynamic buffers before, plus the ones that left the view within half a second.
idCVar r_vkKeepPoses( "r_vkKeepPoses", "1", CVAR_RENDERER | CVAR_BOOL,
	"keep posed monsters and their index lists on the graphics card until the pose changes; 0 = send and pose them in every frame" );
const uint32_t VK_KEPT_MAX_VERTICES = 4 * 1024 * 1024;		// 240 MB, the rest is posed per view as before
const uint32_t VK_KEPT_MAX_INDEXES = 32 * 1024 * 1024;		// 128 MB
const int VK_KEPT_FRAMES = 30;

/*
====================
VK_KeptPoses_Clear
====================
*/
static void VK_KeptPoses_Clear( void ) {
	VK_PoseClusters_Clear();
	vks.keptPoses.clear();
	vks.keptAlloc.Init( 0 );
	vks.keptVertices = vks.keptVerticesMissing = 0;
	vks.keptVertexBuffer = NULL;
	vks.keptIndexes.clear();
	vks.keptIndexData.clear();
	vks.keptIndexRoom = vks.keptIndexMissing = 0;
	vks.keptIndexUpload = vks.keptIndexUploadEnd = 0;
	vks.keptIndexBuffer = NULL;
	vks.keptSweepSerial = 0;
}

/*
====================
VK_KeptPoses_BeginView

	The size of the kept parts only changes here, the offsets of a view's own data start behind them
====================
*/
static void VK_KeptPoses_BeginView( void ) {
	if ( !r_vkKeepPoses.GetBool() ) {
		if ( vks.keptVertices || vks.keptIndexRoom || vks.keptVerticesMissing || vks.keptIndexMissing ) {
			VK_KeptPoses_Clear();
		}
		return;
	}
	if ( vks.keptSweepSerial != vkr.frameSerial ) {
		vks.keptSweepSerial = vkr.frameSerial;
		for ( std::unordered_map<uint64_t, vkKeptPose_t>::iterator it = vks.keptPoses.begin(); it != vks.keptPoses.end(); ) {
			if ( it->second.lastSerial + VK_KEPT_FRAMES < vkr.frameSerial ) {
				vks.keptAlloc.Free( it->second.range );
				it = vks.keptPoses.erase( it );
			} else {
				++it;
			}
		}
	}
	if ( vks.keptVerticesMissing > 0 && vks.keptVertices < VK_KEPT_MAX_VERTICES ) {
		vkRange_t added;
		added.first = vks.keptVertices;
		added.count = Min( Max( vks.keptVerticesMissing, vks.keptVertices / 2 ), VK_KEPT_MAX_VERTICES - vks.keptVertices );
		vks.keptAlloc.Grow( added );
		vks.keptVertices += added.count;
	}
	vks.keptVerticesMissing = 0;
	if ( vks.keptIndexMissing > 0 ) {
		if ( (uint64_t)vks.keptIndexData.size() + vks.keptIndexMissing > VK_KEPT_MAX_INDEXES ) {
			vks.keptIndexes.clear();		// lists of monsters from long ago, the ones in view come back at once
			vks.keptIndexData.clear();
			vks.keptIndexUploadEnd = 0;
			VK_PoseClusters_Clear();	// made from those lists
		}
		vks.keptIndexRoom = Max( vks.keptIndexRoom, Min( (uint32_t)vks.keptIndexData.size() + vks.keptIndexMissing * 2, VK_KEPT_MAX_INDEXES ) );
		vks.keptIndexMissing = 0;
	}
}

/*
====================
VK_KeepPose
====================
*/
static void VK_KeepPose( const drawSurf_t *surf, vkPosedGeometry_t &p ) {
	p.keptVertex = -1;
	p.pose = true;
	p.key = p.version = 0;
	if ( !r_vkKeepPoses.GetBool() || !surf->space->entityDef ) {
		return;
	}
	const srfTriangles_t *tri = surf->geo;
	p.key = (uint64_t)(uintptr_t)surf->space->entityDef * 0x9E3779B97F4A7C15ull;
	p.key ^= (uint64_t)(uintptr_t)surf->material * 0xC2B2AE3D27D4EB4Full;
	p.key ^= (uint64_t)tri->pose->mesh->id << 32;
	p.version = ( (uint64_t)(uintptr_t)tri->ambientCache * 0x9E3779B97F4A7C15ull ^ (uint64_t)(uint32_t)tri->ambientCache->allocFrame ) | 1;
	std::unordered_map<uint64_t, vkKeptPose_t>::iterator it = vks.keptPoses.find( p.key );
	if ( it == vks.keptPoses.end() || it->second.range.count != (uint32_t)tri->numVerts ) {
		if ( it != vks.keptPoses.end() ) {
			vks.keptAlloc.Free( it->second.range );
			vks.keptPoses.erase( it );
		}
		vkKeptPose_t entry;
		entry.version = 0;
		if ( !vks.keptAlloc.Alloc( (uint32_t)tri->numVerts, entry.range ) ) {
			vks.keptVerticesMissing += (uint32_t)tri->numVerts;
			return;
		}
		it = vks.keptPoses.insert( std::make_pair( p.key, entry ) ).first;
	}
	it->second.lastSerial = vkr.frameSerial;
	p.keptVertex = (int)it->second.range.first;
	p.pose = it->second.version != p.version;
}

/*
====================
VK_KeepIndexes
====================
*/
static bool VK_KeepIndexes( uint32_t mesh, int lod, const void *indexes, uint32_t count, uint32_t &firstIndex ) {
	if ( !r_vkKeepPoses.GetBool() ) {
		return false;
	}
	const uint64_t key = ( (uint64_t)mesh << 32 ) | (uint32_t)lod;
	std::unordered_map<uint64_t, vkKeptIndexes_t>::iterator it = vks.keptIndexes.find( key );
	if ( it != vks.keptIndexes.end() && it->second.count == count ) {
		if ( it->second.source != indexes ) {
			// a list made again for the same level, or one that something cut holes into
			if ( memcmp( &vks.keptIndexData[it->second.first], indexes, count * sizeof( uint32_t ) ) != 0 ) {
				return false;
			}
			it->second.source = indexes;
		}
		firstIndex = it->second.first;
		return true;
	}
	if ( it != vks.keptIndexes.end() ) {
		return false;
	}
	if ( vks.keptIndexData.size() + count > vks.keptIndexRoom ) {
		vks.keptIndexMissing += count;
		return false;
	}
	vkKeptIndexes_t entry;
	entry.first = (uint32_t)vks.keptIndexData.size();
	entry.count = count;
	entry.source = indexes;
	const uint32_t *list = (const uint32_t *)indexes;	// glIndex_t is a 32 bit int, the same bits
	vks.keptIndexData.insert( vks.keptIndexData.end(), list, list + count );
	vks.keptIndexes[key] = entry;
	firstIndex = entry.first;
	return true;
}

/*
====================
VK_KeptPoses_EndView

	The buffers of the view exist and it will be drawn
====================
*/
static void VK_KeptPoses_EndView( void ) {
	if ( vks.keptVertexBuffer != vks.dynamicVertexBuffer.Get() ) {
		// a larger buffer without the old contents
		vks.keptVertexBuffer = vks.dynamicVertexBuffer.Get();
		for ( std::unordered_map<uint64_t, vkKeptPose_t>::iterator it = vks.keptPoses.begin(); it != vks.keptPoses.end(); ++it ) {
			it->second.version = 0;
		}
		for ( size_t i = 0; i < vks.posedGeometry.size(); i++ ) {
			vkPosedGeometry_t &p = vks.posedGeometry[i];
			if ( p.keptVertex >= 0 && !p.pose ) {
				p.pose = true;
				VK_Skin_AddJob( p.tri, (uint32_t)p.keptVertex );
			}
		}
	}
	for ( size_t i = 0; i < vks.posedGeometry.size(); i++ ) {
		const vkPosedGeometry_t &p = vks.posedGeometry[i];
		if ( p.keptVertex >= 0 && p.pose ) {
			vks.keptPoses[p.key].version = p.version;
		}
	}
	vks.keptIndexUpload = vks.keptIndexUploadEnd;
	if ( vks.keptIndexBuffer != vks.dynamicIndexBuffer.Get() ) {
		vks.keptIndexBuffer = vks.dynamicIndexBuffer.Get();
		vks.keptIndexUpload = 0;
	}
	vks.keptIndexUploadEnd = (uint32_t)vks.keptIndexData.size();
}

/*
====================
VK_FluidGeometry

	A piece of the blood's surface. All pieces are copied as one block behind the view's other dynamic geometry.
====================
*/
static int VK_FluidGeometry( const srfTriangles_t *tri ) {
	const std::unordered_map<uint32_t, int>::const_iterator it = vks.fluidGeometry.find( tri->gpuMesh );
	if ( it != vks.fluidGeometry.end() ) {
		return it->second;
	}
	const fluid::gpuRegion_t *region = VK_Fluid_FindRegion( tri->gpuMesh );
	if ( !region ) {
		return -1;		// gone since, or the renderer was restarted
	}
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = region->first[0];	// in the block, see VK_PlaceFluidGeometry
	g.numVerts = region->count[0];
	g.firstIndex = region->first[1];
	g.numIndexes = region->count[1];
	g.flags = VK_GEOMETRY_DYNAMIC | VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( g.numIndexes / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	idBounds bounds;	// of this very mesh: the game may be told about it only now
	for ( int i = 0; i < 3; i++ ) {
		bounds[0][i] = region->mins[i] * ( 1.0f / 16.0f ) - 0.1f;
		bounds[1][i] = region->maxs[i] * ( 1.0f / 16.0f ) + 0.1f;
	}
	VK_SetGeometryBounds( g, bounds );
	const int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );
	// Blood at rest has the same mesh for seconds: its BLAS is kept as long as the hash stays. Another mesh gets another key,
	// there is nothing to refit.
	const uint64_t key = ( (uint64_t)region->key << 32 | region->hash ) * 0x9E3779B97F4A7C15ull;
	vks.refitKeys[index] = key ? key : 1;
	vks.refitVersions[index] = (uint64_t)region->hash + 1;
	vks.fluidGeometry[tri->gpuMesh] = index;
	return index;
}

/*
====================
VK_PlaceFluidGeometry
====================
*/
static void VK_PlaceFluidGeometry( void ) {
	vks.fluidFirstVertex = vks.keptVertices + (uint32_t)vks.dynamicVertices.size() + vks.numPosedVertices;
	vks.fluidFirstIndex = vks.keptIndexRoom + (uint32_t)vks.dynamicIndexes.size();
	if ( vks.fluidGeometry.empty() ) {
		vks.fluidVertices = vks.fluidIndexes = 0;	// none in view, nothing to copy
	}
	for ( std::unordered_map<uint32_t, int>::const_iterator it = vks.fluidGeometry.begin(); it != vks.fluidGeometry.end(); ++it ) {
		vks.geometries[it->second].firstVertex += vks.fluidFirstVertex;
		vks.geometries[it->second].firstIndex += vks.fluidFirstIndex;
	}
}

/*
====================
VK_StaticSlot

	The surface's slot in the static pools. A new mesh is copied there now; -1 when they are full.
====================
*/
static int VK_StaticSlot( const drawSurf_t *surf, const void *verts ) {
	const srfTriangles_t *tri = surf->geo;
	const void *indexes = tri->indexes;
	vertCache_t *block = tri->ambientCache;
	int slot = VK_SlotOfBlock( block->vkSceneGeometry );
	if ( slot >= 0 ) {
		return slot;
	}
	R_MD5_PoseOnCpu( tri );
	// a dynamic model that came to rest, such as a severed limb, keeps the
	// plain clusters it had while it moved. Working out meshlets took 46 ms inside the frame for a monster of
	// 86,000 triangles, again for each piece torn off it. The picture is the same either way.
	const bool dynamicModel = surf->space && surf->space->hModel && surf->space->hModel->IsDynamicModel() != DM_STATIC;
	// Stains of blood get no meshlets either: they are made in the middle of a fight, and lie flat on what is drawn anyway.
	const bool meshlets = !dynamicModel && !( surf->dsFlags & DSF_PROJECTED_DECAL ) && !tri->cutGeometry;	// a wall with holes is new after every shot
	// what fits into one meshlet is quicker made than copied for the thread
	const bool onThread = meshlets && tri->numIndexes / 3 > VK_MESHLET_MAX_TRIS;
	slot = VK_RegisterStatic( block, tri, verts, indexes, meshlets && !onThread );
	// drawn as it is until a thread has made its meshlets, then the coarser versions of them
	if ( slot >= 0 && onThread ) {
		if ( ++vks.nextLodTicket == 0 ) {
			vks.nextLodTicket = 1;
		}
		vks.slots[slot].lodTicket = vks.nextLodTicket;
		vks.slots[slot].clusterLod = !VK_IsGBufferDecal( surf ) && VK_ClusterLod_Wanted( surf, tri->numIndexes );
		VK_ClusterLod_Request( slot, vks.nextLodTicket, (const idDrawVert *)verts, tri->numVerts, (const uint32_t *)indexes, tri->numIndexes,
			vks.slots[slot].clusterLod );
	}
	if ( slot >= 0 ) {
		vks.newMeshes++;
		vks.newMeshBytes += (uint64_t)tri->numVerts * VK_SceneVertexBytes() + (uint64_t)tri->numIndexes * sizeof( uint32_t );
	}
	return slot;
}

/*
====================
VK_AheadRoom

	A mesh that nobody sees yet must not push another one out, nor make the pools grow to the end
====================
*/
static bool VK_AheadRoom( const srfTriangles_t *tri ) {
	if ( vks.vertexAlloc.HasRoom( tri->numVerts ) && vks.indexAlloc.HasRoom( tri->numIndexes ) ) {
		return true;
	}
	return VK_PoolBytes() < VK_PoolLimit() / 2;
}

/*
====================
VK_Scene_MeshesAhead

	Meshes of the rooms around the player, see MeshesAhead.cpp. The list is short, the front end counts the bytes.
	The copy queue has until the next view to copy them, so their acceleration structures wait for the next frame.
====================
*/
static void VK_Scene_MeshesAhead( const viewDef_t *view ) {
	vks.aheadGeometry.clear();
	// a mirror's view may not trace any rays
	if ( VK_Backend_IsHistoryView() ) {
		for ( size_t i = 0; i < vks.copiedAhead.size(); i++ ) {
			const int slot = vks.copiedAhead[i].first;
			// the mesh may be gone since, and its slot another one's
			if ( vks.slots[slot].inUse && vks.slots[slot].aheadView == vks.copiedAhead[i].second ) {
				vks.aheadGeometry.push_back( VK_StaticGeometryIndex( slot ) );
			}
		}
		vks.copiedAhead.clear();
	}
	// what this view needs starts now, on its own
	VK_ExecuteCopies();
	vks.poolGrown = false;
	for ( const drawSurf_t *surf = view->aheadSurfs; surf; surf = surf->nextOnLight ) {
		const srfTriangles_t *tri = surf->geo;
		const vertCache_t *block = tri->ambientCache;
		if ( !block || block->tag == TAG_TEMP || block->user == NULL || !tri->indexes || VK_SlotOfBlock( block->vkSceneGeometry ) >= 0 ) {
			continue;
		}
		if ( !VK_AheadRoom( tri ) ) {
			break;
		}
		const int slot = VK_StaticSlot( surf, vertexCache.Position( tri->ambientCache ) );
		if ( slot < 0 ) {
			break;
		}
		vks.slots[slot].usedSerial = vkr.frameSerial;
		vks.slots[slot].aheadView = vkr.copyQueue ? vks.viewNum : 0;
		// what rays can hit needs its acceleration structure as well. A perforated surface may get a micromap first.
		if ( surf->material->Coverage() == MC_OPAQUE && !VK_IsGBufferDecal( surf ) ) {
			if ( vkr.copyQueue ) {
				vks.copiedAhead.push_back( std::make_pair( slot, vks.viewNum ) );
			} else {
				vks.aheadGeometry.push_back( VK_StaticGeometryIndex( slot ) );
			}
		}
	}
	// a pool that grew has moved, with everything this view draws
	if ( vks.poolGrown ) {
		VK_ExecuteCopies();
	} else {
		VK_ExecuteCopiesAhead();
	}
}

/*
====================
VK_Scene_AheadGeometry
====================
*/
const std::vector<int> &VK_Scene_AheadGeometry( void ) {
	return vks.aheadGeometry;
}

/*
====================
VK_FindSceneGeometry
====================
*/
static int VK_FindSceneGeometry( const drawSurf_t *surf ) {
	const srfTriangles_t *tri = surf->geo;
	if ( tri && tri->gpuMesh ) {
		return VK_FluidGeometry( tri );
	}
	if ( !tri || !tri->ambientCache || tri->numVerts <= 0 || tri->numIndexes <= 0 ) {
		return -1;
	}
	vertCache_t *block = tri->ambientCache;
	// such a surface has no vertexes here. The ways below that need them ask for them.
	const bool posed = tri->pose != NULL;
	const void *verts = posed ? (const void *)tri->verts : vertexCache.Position( block );
	const void *indexes = tri->indexes;
	if ( !verts || !indexes ) {
		return -1;
	}

	// static: in the pools already, or copied there now
	// a frame temp allocation that overflowed the temp area is a static
	// block freed at once (user cleared); it lives one frame, so it is streamed like the temp ones instead of
	// being copied into the static pools and given meshlets every frame.
	// + not a fresh block of an animated model
	// + a kept snapshot ignores a static slot it may have got earlier
	const bool keptPose = r_vkStreamAnimated.GetBool() && VK_IsKeptPoseBlock( surf );
	if ( block->tag != TAG_TEMP && block->user != NULL && !keptPose && ( VK_SlotOfBlock( block->vkSceneGeometry ) >= 0 || !VK_IsFreshAnimatedBlock( surf, block ) ) ) {
		const int slot = VK_StaticSlot( surf, verts );
		if ( slot >= 0 ) {
			vks.slots[slot].usedSerial = vkr.frameSerial;
		}
		if ( slot >= 0 && vks.slots[slot].indexSource == indexes && vks.slots[slot].numIndexes == tri->numIndexes ) {
			// sway / flutter materials draw a moved copy
			if ( surf->space && VK_Deform_Wanted( surf->material ) ) {
				return VK_DeformedGeometry( surf, slot, indexes );
			}
			// the surface's real 3D mesh, once a thread has made it. It is static
			// geometry like any other: drawn, traced and path traced with a BLAS that is built once.
			const int relief = VK_IsGBufferDecal( surf ) ? -1 : VK_Relief_Slot( surf, vks.slots[slot].bounds, verts, indexes );
			if ( relief >= 0 ) {
				return VK_StaticGeometryIndex( relief );
			}
			// takes the place of the whole mesh levels
			if ( vks.slots[slot].clusterLod && VK_ClusterLod_Enabled() ) {
				return VK_StaticGeometryIndex( slot );
			}
			// far away, a simplified level with fewer triangles
			const int lodGeometry = VK_LodGeometry( surf, slot, verts, indexes );
			if ( lodGeometry >= 0 ) {
				return lodGeometry;
			}
			return VK_StaticGeometryIndex( slot );
		}
		// another index list over the same vertexes (or the pools are full): stream it
	}

	// one streamed copy per block and view. Without this every draw
	// surface of a skinned mesh (its shadow casters too) got a copy and a BLAS of its own: 2.3x the triangles
	// of the static path with 33 zombies on screen (delta1, 2026-12-23).
	const bool freshAnimated = block->tag != TAG_TEMP && block->user != NULL && VK_IsFreshAnimatedBlock( surf, block );
	if ( freshAnimated ) {
		std::unordered_map<const vertCache_t *, int>::const_iterator it = vks.freshAnimated.find( block );
		if ( it != vks.freshAnimated.end() && vks.freshIndexCounts[block] == tri->numIndexes ) {	// the copy may be a simplified level
			return it->second;
		}
	}

	// far away, a simplified level's index list is streamed instead of the full
	// one: fewer triangles to rasterize, to trace and to refit the BLAS with. The vertexes stay complete.
	uint32_t numIndexes = (uint32_t)tri->numIndexes;
	const uint32_t *lodIndexes = NULL;
	int lod = 0;	// used below
	if ( freshAnimated && !surf->space->q4SuppressLOD && !VK_IsGBufferDecal( surf ) ) {
		uint32_t count;
		if ( VK_Lod_SelectStreamed( surf, tri->bounds, verts, tri->numVerts, indexes, tri->numIndexes, lod, lodIndexes, count ) ) {
			numIndexes = count;
		}
	}

	// dynamic: copied into this frame's dynamic pool
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = vks.keptVertices + (uint32_t)vks.dynamicVertices.size();	// + the kept part
	g.numVerts = (uint32_t)tri->numVerts;
	g.firstIndex = vks.keptIndexRoom + (uint32_t)vks.dynamicIndexes.size();
	g.numIndexes = numIndexes;
	g.flags = VK_GEOMETRY_DYNAMIC | VK_GEOMETRY_LINEAR;
	g.numMeshlets = ( numIndexes / 3 + VK_LINEAR_TRIS - 1 ) / VK_LINEAR_TRIS;
	VK_SetGeometryBounds( g, tri->bounds );
	// the posed vertexes come after all others, so nothing is uploaded for them;
	// VK_PlacePosedGeometry() sets the first vertex when the number of the others is known
	const bool gpuPose = posed && freshAnimated && VK_Skin_Accept( tri );
	if ( gpuPose ) {
		vkPosedGeometry_t p;
		p.geometry = (int)vks.geometries.size();
		p.tri = tri;
		VK_KeepPose( surf, p );
		vks.posedGeometry.push_back( p );
		if ( VK_Skin_Wrinkles( tri ) ) {
			g.flags |= VK_GEOMETRY_WRINKLES;
		}
	} else {
	R_MD5_PoseOnCpu( tri );
	const idDrawVert *v = (const idDrawVert *)verts;
	vks.dynamicVertices.insert( vks.dynamicVertices.end(), v, v + tri->numVerts );
	}
	if ( gpuPose && VK_KeepIndexes( tri->pose->mesh->id, lod, lodIndexes ? (const void *)lodIndexes : indexes, numIndexes, g.firstIndex ) ) {
		// all monsters of a kind share the list that is on the graphics card already
		const vkPosedGeometry_t &p = vks.posedGeometry.back();
		if ( p.keptVertex >= 0 ) {
			VK_PoseClusters_Use( tri, lod, lodIndexes ? lodIndexes : (const uint32_t *)indexes, numIndexes, p.key, p.version, (uint32_t)p.keptVertex, g );
		}
	} else
	if ( lodIndexes ) {
		vks.dynamicIndexes.insert( vks.dynamicIndexes.end(), lodIndexes, lodIndexes + numIndexes );
	} else {
	const glIndex_t *ix = (const glIndex_t *)indexes;
	// one growth check instead of one per index, this runs for every monster in every frame
	const size_t firstIndex = vks.dynamicIndexes.size();
	vks.dynamicIndexes.resize( firstIndex + tri->numIndexes );
	uint32_t *out = vks.dynamicIndexes.data() + firstIndex;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		out[i] = (uint32_t)ix[i];
	}
	}
	const int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
	vks.geometrySlots.push_back( -1 );
	// the same entity's surface next frame has the same topology, so
	// the ray tracing world refits its BLAS instead of building a new one (vk_raytrace.cpp)
	if ( freshAnimated ) {
		vks.freshAnimated[block] = index;
		vks.freshIndexCounts[block] = tri->numIndexes;
		const idRenderEntityLocal *def = surf->space->entityDef;
		uint64_t key = (uint64_t)(uintptr_t)def * 0x9E3779B97F4A7C15ull;
		key ^= (uint64_t)(uintptr_t)surf->material * 0xC2B2AE3D27D4EB4Full;
		key ^= ( (uint64_t)numIndexes << 32 ) | (uint32_t)tri->numVerts;	// each level has its own BLAS
		vks.refitKeys[index] = VK_IsRemadeModel( surf ) ? 0 : ( key ? key : 1 );	// 0 = nothing to refit, the per frame pool
		// which skinned snapshot the copy came from
		vks.refitVersions[index] = (uint64_t)(uintptr_t)block * 0x9E3779B97F4A7C15ull ^ (uint64_t)(uint32_t)block->allocFrame;
		// where its vertexes were in the last frame, for the motion vectors. A level of
		// detail only has another index list, the vertexes stay. What is see-through writes no vectors.
		if ( def && surf->material->Coverage() != MC_TRANSLUCENT ) {
			const bool skeleton = !VK_IsRemadeModel( surf );
			VK_Motion_Track( index, VK_MotionKey( surf, posed ? tri->pose->mesh->id : 0,
				skeleton ? NULL : (const glIndex_t *)indexes, tri->numIndexes ), vks.refitVersions[index] | 1 );
		}
	} else if ( block->tag == TAG_TEMP && surf->space && surf->space->entityDef
			&& ( surf->material->Deform() == DFRM_EXPAND || surf->material->Deform() == DFRM_MOVE ) ) {
		// id's deforms that keep every vertex and only push it (R_DeformDrawSurf)
		VK_Motion_Track( index, VK_MotionKey( surf, 0, (const glIndex_t *)indexes, tri->numIndexes ), 0 );
	}
	return index;
}

/*
====================
VK_SceneGeometry
====================
*/
static int VK_SceneGeometry( const drawSurf_t *surf ) {
	const bool measure = SlowLog_Measuring() && surf->space && surf->space->hModel;
	const double start = measure ? Sys_MillisecondsPrecise() : 0.0;
	const size_t vertexes = vks.dynamicVertices.size();
	const size_t indexes = vks.dynamicIndexes.size();
	const int geometry = VK_FindSceneGeometry( surf );
	if ( measure ) {
		SceneStep_Model( surf->space->hModel->Name(), Sys_MillisecondsPrecise() - start,
			( vks.dynamicVertices.size() - vertexes ) * sizeof( idDrawVert ) + ( vks.dynamicIndexes.size() - indexes ) * sizeof( uint32_t ) );
	}
	if ( geometry >= 0 && surf->geo->deformedSurface ) {
		vks.geometries[geometry].restVertex = VK_Decals_RestVertex( surf->geo );
	}
	return geometry;
}

/*
====================
VK_DecalFlags

	What the decal volumes need to know
====================
*/
static uint32_t VK_DecalFlags( const drawSurf_t *surf ) {
	return ( surf->material->AllowOverlays() ? 0 : VK_INSTANCE_NO_DECALS ) | ( surf->space->worldArea >= 0 ? VK_INSTANCE_LEVEL : 0 );
}

/*
================================================================================================

	Passes

================================================================================================
*/

/*
====================
VK_PlacePosedGeometry
====================
*/
static void VK_PlacePosedGeometry( void ) {
	const uint32_t base = vks.keptVertices + (uint32_t)vks.dynamicVertices.size();	// + keptVertices
	vks.numPosedVertices = 0;
	for ( size_t i = 0; i < vks.posedGeometry.size(); i++ ) {
		vkGpuGeometry_t &g = vks.geometries[vks.posedGeometry[i].geometry];
		if ( vks.posedGeometry[i].keptVertex >= 0 ) {
			g.firstVertex = (uint32_t)vks.posedGeometry[i].keptVertex;
			if ( vks.posedGeometry[i].pose ) {
				VK_Skin_AddJob( vks.posedGeometry[i].tri, g.firstVertex );
			}
			continue;
		}
		g.firstVertex = base + vks.numPosedVertices;
		vks.numPosedVertices += g.numVerts;
		VK_Skin_AddJob( vks.posedGeometry[i].tri, g.firstVertex );
	}
}

/*
====================
VK_Scene_PosedMesh
====================
*/
bool VK_Scene_PosedMesh( const drawSurf_t *surf, uint32_t &firstVertex, uint32_t &firstIndex, uint32_t &numIndexes ) {
	if ( surf->geo->gpuMesh ) {
		const std::unordered_map<uint32_t, int>::const_iterator f = vks.fluidGeometry.find( surf->geo->gpuMesh );
		if ( f == vks.fluidGeometry.end() ) {
			return false;
		}
		const vkGpuGeometry_t &g = vks.geometries[f->second];
		firstVertex = g.firstVertex;
		firstIndex = g.firstIndex;
		numIndexes = g.numIndexes;
		return true;
	}
	if ( vks.posedGeometry.empty() || !surf->geo->pose ) {
		return false;
	}
	std::unordered_map<const vertCache_t *, int>::const_iterator it = vks.freshAnimated.find( surf->geo->ambientCache );
	if ( it == vks.freshAnimated.end() ) {
		return false;
	}
	for ( size_t i = 0; i < vks.posedGeometry.size(); i++ ) {
		if ( vks.posedGeometry[i].geometry == it->second ) {
			const vkGpuGeometry_t &g = vks.geometries[it->second];
			firstVertex = g.firstVertex;
			firstIndex = g.firstIndex;
			numIndexes = g.numIndexes;
			return true;
		}
	}
	return false;		// it came from the CPU after all
}

/*
====================
VK_SendTable

	Graphics queue: copies this view's tables and dynamic geometry into GPU buffers
	only the blocks that differ from what the card has. Many small copies would cost more than
	they save, so a table that changed in many places goes whole.
====================
*/
static void VK_SendTable( nvrhi::ICommandList *cmd, nvrhi::IBuffer *buffer, vkSentTable_t &sent, const void *data, size_t bytes ) {
	if ( bytes == 0 ) {
		return;
	}
	const size_t block = 4096;
	const int maxRuns = 16;
	const uint8_t *now = (const uint8_t *)data;
	if ( !r_vkKeepScene.GetBool() ) {
		cmd->writeBuffer( buffer, data, bytes );
		sent.buffer = NULL;
		return;
	}
	size_t first[maxRuns], end[maxRuns];
	int runs = 0;
	bool whole = sent.buffer != buffer;
	for ( size_t at = 0; at < bytes && !whole; at += block ) {
		const size_t size = Min( block, bytes - at );
		if ( at + size <= sent.bytes.size() && memcmp( now + at, sent.bytes.data() + at, size ) == 0 ) {
			continue;
		}
		if ( runs > 0 && end[runs - 1] + block >= at ) {
			end[runs - 1] = at + size;
		} else if ( runs == maxRuns ) {
			whole = true;
		} else {
			first[runs] = at;
			end[runs++] = at + size;
		}
	}
	if ( whole ) {
		first[0] = 0;
		end[0] = bytes;
		runs = 1;
	}
	// what lies behind a table that got shorter is still on the card
	if ( sent.buffer != buffer ) {
		sent.buffer = buffer;
		sent.bytes.clear();
	}
	if ( sent.bytes.size() < bytes ) {
		sent.bytes.resize( bytes );
	}
	for ( int i = 0; i < runs; i++ ) {
		cmd->writeBuffer( buffer, now + first[i], end[i] - first[i], first[i] );
		memcpy( sent.bytes.data() + first[i], now + first[i], end[i] - first[i] );
	}
}

/*
====================
VK_SceneUploadPass
====================
*/
static void VK_SceneUploadPass( nvrhi::ICommandList *cmd, void * ) {
	VK_SendTable( cmd, vks.instanceBuffer, vks.sentInstances, vks.instances.data(), vks.instances.size() * sizeof( vkGpuInstance_t ) );
	VK_SendTable( cmd, vks.surfaceBuffer, vks.sentSurfaces, vks.surfaces.data(), vks.surfaces.size() * sizeof( vkGpuSurface_t ) );
	VK_SendTable( cmd, vks.geometryBuffer, vks.sentGeometries, vks.geometries.data(), vks.geometries.size() * sizeof( vkGpuGeometry_t ) );
	if ( !vks.dynamicVertices.empty() ) {
		VK_WriteSceneVertexes( cmd, vks.dynamicVertexBuffer, vks.dynamicVertices.data(), vks.dynamicVertices.size(),
			vks.keptVertices );	// behind the kept part
	}
	if ( vks.keptIndexUploadEnd > vks.keptIndexUpload ) {
		cmd->writeBuffer( vks.dynamicIndexBuffer, vks.keptIndexData.data() + vks.keptIndexUpload,
			(size_t)( vks.keptIndexUploadEnd - vks.keptIndexUpload ) * sizeof( uint32_t ), (uint64_t)vks.keptIndexUpload * sizeof( uint32_t ) );
	}
	if ( !vks.dynamicIndexes.empty() ) {	// there may be indexes only
		cmd->writeBuffer( vks.dynamicIndexBuffer, vks.dynamicIndexes.data(), vks.dynamicIndexes.size() * sizeof( uint32_t ),
			(uint64_t)vks.keptIndexRoom * sizeof( uint32_t ) );	// behind the kept part
	}
	VK_Deform_Record( cmd );	// fills the deformed copies' vertexes
	VK_Skin_Record( cmd );		// the same for animated models
	VK_PoseClusters_Record( cmd );
	if ( vks.fluidIndexes > 0 ) {
		VK_Fluid_CopySet( cmd, vks.dynamicVertexBuffer, vks.fluidFirstVertex, vks.dynamicIndexBuffer, vks.fluidFirstIndex );
	}
	VK_Motion_Record( cmd );	// keeps this frame's positions for the next one's motion vectors
}

/*
================================================================================================

	Building a view

================================================================================================
*/

/*
====================
VK_ModelRows
====================
*/
static void VK_ModelRows( const float m[16], float rows[12] ) {
	for ( int i = 0; i < 3; i++ ) {
		rows[i * 4 + 0] = m[i + 0];
		rows[i * 4 + 1] = m[i + 4];
		rows[i * 4 + 2] = m[i + 8];
		rows[i * 4 + 3] = m[i + 12];
	}
}

/*
====================
VK_PersistentId

	The persistent id of a surface: entity, material and how many surfaces with that material the entity
	had before it in this view. Survives the per frame rebuild of drawSurfs and frame temporary geometry.
====================
*/
static uint32_t VK_PersistentId( uint32_t entity, uint32_t material ) {
	uint64_t base = ( (uint64_t)entity << 32 ) | ( (uint64_t)material << 8 );
	int &occurrence = vks.occurrences.Get( base );
	occurrence = Max( occurrence, 0 );	// -1 = new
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

/*
====================
VK_RecyclePersistentIds

	Ids unused for a while are recycled; a recycled id starts with whatever visibility its last owner had,
	which costs at most one phase of culling accuracy, never correctness
====================
*/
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

// defined in RenderCommon.cpp (texture matrix and clamped color of an interaction stage)
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

/*
====================
VK_SetAlphaInfo

	The alpha tested stage of a perforated surface: texture, texture matrix and reference for the
	visibility buffer and the rays
====================
*/
static void VK_SetAlphaInfo( const drawSurf_t *surf, vkGpuInstance_t &inst ) {
	bool transparentStage = false;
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
		// like VK_FillDepth(), the stage's alpha scales the texture's (a fading
		// surface gets thinner), and a stage that has faded out covers nothing
		const float stageAlpha = regs[ stage->color.registers[3] ];
		if ( stageAlpha <= 0.0f ) {
			transparentStage = true;
			continue;
		}
		image->Bind();	// makes sure it is loaded (and in the bindless table)
		const vkTextureRef_t ref = VK_GetTexture( image->texnum );
		inst.alphaTexture = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
		// the holes were cut with the untransformed texture coordinates, so they
		// didn't line up with the picture of materials that scale or scroll the stage (wire_fence2)
		inst.alphaRef = regs[ stage->alphaTestRegister ] / stageAlpha;
		idImage *matrixImage;
		idVec4 matrix[2];
		R_SetDrawInteraction( stage, regs, &matrixImage, matrix, NULL );
		memcpy( inst.alphaMatrix[0], matrix[0].ToFloatPtr(), sizeof( inst.alphaMatrix[0] ) );
		memcpy( inst.alphaMatrix[1], matrix[1].ToFloatPtr(), sizeof( inst.alphaMatrix[1] ) );
		return;
	}
	// only faded out stages, the reference can't be passed
	if ( transparentStage ) {
		globalImages->whiteImage->Bind();
		const vkTextureRef_t ref = VK_GetTexture( globalImages->whiteImage->texnum );
		inst.alphaTexture = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
		inst.alphaRef = 2.0f;
		return;
	}
	// no usable stage: draw it like an opaque surface
	inst.flags = ( inst.flags & ~VK_INSTANCE_PERFORATED ) | VK_INSTANCE_OPAQUE;
}

// Material inputs of an instance for the compute material pass. The stage walk follows
// RB_CreateSingleDrawInteractions(): the first bump / diffuse / specular group is the surface (the
// G-buffer has room for one; the extra groups of layered materials come with the blend layer support).
// Only the light color is left out, which the lighting pass applies.

/*
====================
VK_TextureCode
====================
*/
uint32_t VK_TextureCode( idImage *image, idImage *fallback ) {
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

/*
====================
VK_SetMatrix
====================
*/
static void VK_SetMatrix( float dest[2][4], const idVec4 matrix[2] ) {
	for ( int i = 0; i < 2; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			dest[i][j] = matrix[i][j];
		}
	}
}

/*
====================
VK_IsEmissiveStage

	An ambient stage that ends up as emitted light in the G-buffer: added light (glow of lamps and
	screens), or the base stage of an unlit opaque material
====================
*/
static bool VK_IsEmissiveStage( const shaderStage_t *stage, bool unlitBase ) {
	if ( stage->lighting != SL_AMBIENT || stage->newStage || stage->texture.cinematic || !stage->texture.image ) {
		return false;
	}
	if ( stage->texture.texgen != TG_EXPLICIT ) {
		return false;	// screen / cube texgens are drawn by the forward passes
	}
	const int src = stage->drawStateBits & GLS_SRCBLEND_BITS;
	const int dst = stage->drawStateBits & GLS_DSTBLEND_BITS;
	if ( src == GLS_SRCBLEND_ONE && dst == GLS_DSTBLEND_ONE ) {
		return true;
	}
	return unlitBase && dst == GLS_DSTBLEND_ZERO;
}

/*
====================
VK_FindEmissiveStage

	The one stage VK_BuildSurface() takes as emissive, so the
	forward ambient passes can leave it out
====================
*/
static int VK_FindEmissiveStage( const idMaterial *material, const float *regs ) {
	if ( !regs ) {
		return -1;
	}
	// the picture of the iris is the color of a lit eye, and the forward passes must not multiply it over the eye again
	if ( R_Eye_IsLit( material ) ) {
		return material->EyeStage();
	}
	const bool unlit = !material->ReceivesLighting();
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( regs[ stage->conditionRegister ] && VK_IsEmissiveStage( stage, unlit ) ) {
			return i;
		}
	}
	return -1;
}

/*
====================
VK_BuildBlendLayers

	Blend layers (the OpenGL BL_BindLayers): the first bump,
	diffuse and specular map of each layer material, mixed in by the material pass with the weights of the
	painted volume. Only for surfaces that reach into the volume, so the others pay nothing.
====================
*/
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

// no measurable CPU cost (the names are searched once per material and level); a few noise
// lookups per pixel on wet materials, and their puddles trace reflection rays
idCVar r_vkWetness( "r_vkWetness", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"puddles and dripping walls where a level would have them (sewers, caves, machine rooms): 0 = dry, 2 = twice as much. "
	"The material keyword \"wetness <0-1>\" sets the amount for one material", 0.0f, 2.0f );
// no cost for the film; the scattering is r_sss
// the switch is r_vkSkinWrinkles (GpuSkinning.cpp), which also says what it costs
idCVar r_vkSkinWrinkleStrength( "r_vkSkinWrinkleStrength", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how deep the folds of pressed skin get: 0.5 = half as deep, 2 = twice. The material keyword \"wrinkles <depth> [<distance>]\" "
	"scales it for one material, \"noWrinkles\" keeps a material smooth", 0.0f, 4.0f );
idCVar r_vkSkinWrinkleSize( "r_vkSkinWrinkleSize", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance between two folds in units (an inch each); the folds of a place are between this and twice this apart", 0.05f, 4.0f );
idCVar r_vkShowSkinWrinkles( "r_vkShowSkinWrinkles", "0", CVAR_RENDERER | CVAR_BOOL,
	"tint animated models by what their skin is doing: red = pressed together in one direction, yellow = from all sides, blue = stretched" );
idCVar r_vkFlesh( "r_vkFlesh", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"wet film on the skin of monsters, on flesh and on eyes; with r_sss demons' skin also lets light through. 0 = off", 0.0f, 2.0f );

// one more texture read per pixel, and only where the eye is close enough to see it: nothing measurable in the cloud's
// renders; not timed on a real card yet. 0 skips the read and is the picture as it was.
idCVar r_vkDetail( "r_vkDetail", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"fine detail on surfaces seen from up close (scratches on metal, pores in concrete and skin, the weave of cloth), from a second "
	"texture the engine makes itself: strength, 0 = off. Materials choose with \"detailKind <kind> [strength]\" or \"detailMap <image> [size]\"", 0.0f, 2.0f );
idCVar r_vkDetailDistance( "r_vkDetailDistance", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"from how far the fine detail shows: 2 = from twice as far, 0.5 = only from half the distance", 0.25f, 4.0f );

struct vkMaterialLook_t {
	bool	known;
	bool	flesh;
	bool	stiff;		// nothing on it that folds
	float	floorWater, wallWater;
	float	sheen;
	int		detail;			// detailKind_t
	float	detailRepeat;	// units of the world one repeat of the base texture covers, 0 = not measured yet
	float	weather[3];		// dust, grime, rust (vk_weather.cpp)
};
static std::vector<vkMaterialLook_t>	vkMaterialLooks;	// by material index
static idStr							vkMaterialLookMap;

/*
====================
VK_NameHas
====================
*/
static bool VK_NameHas( const idStr &name, const char * const *parts ) {
	for ( int i = 0; parts[i]; i++ ) {
		if ( name.Find( parts[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
VK_BeginMaterialLooks

	A new level: how wet the same material is also depends on where it is
====================
*/
static void VK_BeginMaterialLooks( const viewDef_t *view ) {
	const idStr &map = view->renderWorld->mapName;
	if ( vkMaterialLookMap != map ) {
		vkMaterialLookMap = map;
		vkMaterialLooks.clear();
	}
}

static detailKind_t VK_DetailKind( const idMaterial *material, const idStr &name, bool flesh );

/*
====================
VK_MaterialLook
====================
*/
static const vkMaterialLook_t &VK_MaterialLook( const idMaterial *material ) {
	const size_t index = (size_t)material->Index();
	if ( index >= vkMaterialLooks.size() ) {
		const vkMaterialLook_t none = {};
		vkMaterialLooks.resize( index + 256, none );
	}
	vkMaterialLook_t &look = vkMaterialLooks[index];
	if ( look.known ) {
		return look;
	}
	look.known = true;
	const idStr name = material->GetName();
	VK_Weather_MaterialAmounts( material, vkMaterialLookMap, look.weather );
	if ( name.Icmpn( "textures/", 9 ) == 0 ) {
		// clean, or nothing that water lies on; and there is no rain on Mars
		static const char * const dry[] = { "carpet", "office", "tile_clean", "/glass", "/skies", "/outside", "/rock", "canyon", "marsrock",
			"light", "/sfx", "/decals", "monitor", "screen", "/lab", "sand", "/common", "door", NULL };
		static const char * const soaked[] = { "sewer", "sewage", "sludge", "water", NULL };
		static const char * const damp[] = { "cave", "recyc", "/hell", "bunker", "stone", NULL };
		static const char * const machine[] = { "enpro", "pipe", "base_floor", "base_wall", "base_trim", "alphalabs", "mcity", NULL };
		static const char * const cleanMaps[] = { "mars_city1", "admin", NULL };
		static const char * const wetMaps[] = { "recycling", "enpro", "caverns", "delta", "hell", "site3", "cpu", "mars_city2", "erebus", "phobos", NULL };
		if ( !VK_NameHas( name, dry ) ) {
			if ( VK_NameHas( name, soaked ) ) {
				look.floorWater = 0.9f;
				look.wallWater = 0.8f;
			} else if ( VK_NameHas( name, damp ) ) {
				look.floorWater = 0.55f;
				look.wallWater = 0.5f;
			} else if ( VK_NameHas( name, machine ) ) {
				look.floorWater = 0.3f;
				look.wallWater = 0.2f;
			}
			const float scale = VK_NameHas( vkMaterialLookMap, cleanMaps ) ? 0.4f : ( VK_NameHas( vkMaterialLookMap, wetMaps ) ? 1.25f : 1.0f );
			look.floorWater = Min( look.floorWater * scale, 1.0f );
			look.wallWater = Min( look.wallWater * scale, 1.0f );
		}
	}
	if ( material->GetWetness() >= 0.0f ) {
		look.floorWater = look.wallWater = material->GetWetness();
	}
	static const char * const living[] = { "models/monsters/", "flesh", "/gibs", "guts", "intestine", "tongue", NULL };
	static const char * const machinery[] = { "sentry", "turret", "commando", "security", "zsec", "armor", "metal", "weapon", "gun", "chain",
		"mech", "sawyer", "hammer", "visor", "helmet", "cloth", "glass", NULL };
	static const char * const eyes[] = { "eye", NULL };
	// what an animated model can be made of that never folds, however its joints bend it
	static const char * const stiff[] = { "sentry", "turret", "mech", "metal", "weapon", "gun", "chain", "hammer", "visor", "helmet", "glass",
		"eye", "teeth", "tooth", "bone", "skull", "skeleton", "horn", "claw", "hair", NULL };
	look.stiff = VK_NameHas( name, stiff );
	if ( !material->HasDecalTransmittance() && name.Icmpn( "models/", 7 ) == 0 ) {
		if ( VK_NameHas( name, eyes ) ) {
			look.sheen = 1.0f;
		} else if ( VK_NameHas( name, living ) && !VK_NameHas( name, machinery ) ) {
			look.flesh = true;
			look.sheen = 0.45f;
		}
	}
	look.detail = VK_DetailKind( material, name, look.flesh );
	return look;
}

/*
====================
VK_DetailKind

	What a material is made of, for the detail texture it gets: its own keyword, else its surface type and name
====================
*/
static detailKind_t VK_DetailKind( const idMaterial *material, const idStr &name, bool flesh ) {
	if ( material->GetDetailKind() != DETAIL_AUTOMATIC ) {
		return (detailKind_t)material->GetDetailKind();
	}
	if ( material->GetDetailImage() ) {
		return DETAIL_METAL;	// any kind: the picture is the material's own
	}
	// nothing to see up close, or not a solid surface: glass and liquids are smooth, decals and screens have no texels to run out of
	static const char * const smooth[] = { "/glass", "glass_", "/decals", "/sfx", "/skies", "/particles", "/common", "monitor", "screen", "gui",
		"eye", "teeth", "tooth", "tongue", "/lights", "blood", NULL };
	const surfTypes_t type = material->GetSurfaceType();
	if ( !material->ReceivesLighting() || material->Coverage() == MC_TRANSLUCENT || material->IsHair() || material->HasDecalTransmittance()
			|| material->Deform() != DFRM_NONE || material->GetSort() == SS_DECAL || material->TestMaterialFlag( MF_POLYGONOFFSET )
			|| type == SURFTYPE_GLASS || type == SURFTYPE_LIQUID || VK_NameHas( name, smooth ) ) {
		return DETAIL_NONE;
	}
	// the name says more than the surface type, which only knows "stone" for a cave and a concrete floor alike
	static const char * const rock[] = { "rock", "cave", "canyon", "cliff", "lava", "/hell", "boulder", NULL };
	static const char * const cloth[] = { "cloth", "fabric", "carpet", "canvas", "curtain", "sack", "bandage", "labcoat", "suit", "shirt", "pants", NULL };
	static const char * const concrete[] = { "concrete", "cement", "brick", "plaster", "stone", "marble", "bone", "skull", NULL };
	static const char * const wood[] = { "wood", "plank", "crate_wood", NULL };
	static const char * const skin[] = { "skin", "head", "face", "hand", NULL };
	static const char * const plastic[] = { "plastic", "rubber", "hose", "cable", "wire", "paint", "poster", "keyboard", "helmet", NULL };
	if ( VK_NameHas( name, rock ) ) {
		return DETAIL_ROCK;
	}
	if ( flesh ) {
		return DETAIL_SKIN;
	}
	if ( VK_NameHas( name, cloth ) ) {
		return DETAIL_CLOTH;
	}
	switch ( type ) {
		case SURFTYPE_METAL:
		case SURFTYPE_RICOCHET:		return DETAIL_METAL;
		case SURFTYPE_STONE:		return DETAIL_STONE;
		case SURFTYPE_FLESH:		return DETAIL_SKIN;
		case SURFTYPE_WOOD:			return DETAIL_WOOD;
		case SURFTYPE_CARDBOARD:	return DETAIL_CLOTH;	// fibres, as close as the kinds get
		case SURFTYPE_PLASTIC:		return DETAIL_PLASTIC;
		default:					break;
	}
	if ( VK_NameHas( name, concrete ) ) {
		return DETAIL_STONE;
	}
	if ( VK_NameHas( name, wood ) ) {
		return DETAIL_WOOD;
	}
	if ( VK_NameHas( name, plastic ) ) {
		return DETAIL_PLASTIC;
	}
	if ( name.Icmpn( "models/characters/", 18 ) == 0 ) {
		// people: one texture for the face and what they wear
		static const char * const armour[] = { "marine", "sarge", "security", "armor", "zsec", "commando", NULL };
		if ( VK_NameHas( name, skin ) && name.Find( "armor", false ) < 0 ) {
			return DETAIL_SKIN;
		}
		return VK_NameHas( name, armour ) ? DETAIL_PLASTIC : DETAIL_CLOTH;
	}
	// Mars City is built of sheet metal, and so are its machines, weapons and robots
	if ( name.Icmpn( "textures/", 9 ) == 0 || name.Icmpn( "models/", 7 ) == 0 ) {
		return DETAIL_METAL;
	}
	return DETAIL_NONE;
}

/*
====================
VK_DetailRepeat

	Units of the world that one repeat of the texture covers on this surface: the detail texture gets its size in the
	world from it, whatever scale the mapper or modeller gave the base texture. Measured once per material on the
	first surface that shows it; a later surface with another scale gets a detail that is finer or coarser with it,
	as its base texture is.
====================
*/
static float VK_DetailRepeat( const drawSurf_t *surf ) {
	const srfTriangles_t *tri = surf->geo;
	const float unknown = 64.0f;	// a wall panel, a monster's skin
	if ( !tri || !tri->verts || !tri->indexes ) {
		return unknown;
	}
	double world = 0.0, picture = 0.0;
	const int count = Min( tri->numIndexes, 3 * 512 );
	for ( int i = 0; i + 2 < count; i += 3 ) {
		const idDrawVert &a = tri->verts[tri->indexes[i]], &b = tri->verts[tri->indexes[i + 1]], &c = tri->verts[tri->indexes[i + 2]];
		world += ( b.xyz - a.xyz ).Cross( c.xyz - a.xyz ).Length();
		const idVec2 e0 = b.st - a.st, e1 = c.st - a.st;
		picture += idMath::Fabs( e0.x * e1.y - e0.y * e1.x );
	}
	if ( world < 1e-6 || picture < 1e-9 ) {
		return unknown;
	}
	return idMath::ClampFloat( 1.0f, 65536.0f, (float)idMath::Sqrt( (float)( world / picture ) ) );
}

/*
====================
VK_BuildDetail
====================
*/
static void VK_BuildDetail( const drawSurf_t *surf, bool hasDiffuse, vkGpuSurface_t &out ) {
	const idMaterial *material = surf->material;
	const float strength = r_vkDetail.GetFloat() * material->GetDetailStrength();
	if ( strength <= 0.0f || !hasDiffuse || !( out.flags & VK_SURFACE_LIT ) || ( out.flags & ( VK_SURFACE_WET | VK_SURFACE_HAIR ) ) ) {
		return;
	}
	VK_MaterialLook( material );
	vkMaterialLook_t &look = vkMaterialLooks[material->Index()];
	if ( look.detail == DETAIL_NONE ) {
		return;
	}
	idImage *image = material->GetDetailImage();
	if ( !image ) {
		image = R_DetailImage( (detailKind_t)look.detail );
	}
	if ( !image ) {
		return;
	}
	if ( look.detailRepeat <= 0.0f ) {
		look.detailRepeat = VK_DetailRepeat( surf );
	}
	const detailKindInfo_t &kind = R_DetailKindInfo( (detailKind_t)look.detail );
	const float size = material->GetDetailSize() > 0.0f ? material->GetDetailSize() : kind.size;
	const int scale = idMath::ClampInt( 0, 255, idMath::FtoiFast( 8.0f * idMath::Log( look.detailRepeat / size ) / idMath::Log( 2.0f ) + 128.5f ) );
	const int bias = idMath::ClampInt( 0, 63, idMath::FtoiFast( 8.0f * idMath::Log( r_vkDetailDistance.GetFloat() ) / idMath::Log( 2.0f ) + 32.5f ) );
	// an artist's own picture is as strong as it was painted
	const bool own = material->GetDetailImage() != NULL;
	const int normal = idMath::ClampInt( 0, 63, idMath::FtoiFast( ( own ? 1.0f : kind.normal ) * strength * 31.5f + 0.5f ) );
	const int shade = idMath::ClampInt( 0, 63, idMath::FtoiFast( ( own ? 1.0f : kind.shade ) * strength * 31.5f + 0.5f ) );
	const int roughness = idMath::ClampInt( 0, 63, idMath::FtoiFast( ( own ? 1.0f : kind.roughness ) * strength * 31.5f + 0.5f ) );
	out.detailTexture = VK_TextureCode( image, globalImages->blackImage );
	out.detailParms = ( (uint32_t)normal << VK_DETAIL_NORMAL_SHIFT ) | ( (uint32_t)shade << VK_DETAIL_SHADE_SHIFT ) | ( (uint32_t)roughness << VK_DETAIL_ROUGHNESS_SHIFT )
		| ( (uint32_t)bias << VK_DETAIL_BIAS_SHIFT ) | ( (uint32_t)scale << VK_DETAIL_SCALE_SHIFT );
}

// skin subsurface scattering (r_sss, vk_sss.cpp): the
// rules of the OpenGL skin mask pass. Lit, not translucent, with a diffuse map; the material sets the
// strength and width, or r_sssAutoMaterials picks it by name (then the skin tone test applies).
extern idCVar r_sss;
extern idCVar r_sssSkinTone;

/*
====================
VK_BuildSubsurface
====================
*/
static void VK_BuildSubsurface( const drawSurf_t *surf, bool hasDiffuse, vkGpuSurface_t &out ) {
	const idMaterial *material = surf->material;
	if ( !r_sss.GetBool() || !hasDiffuse || !( out.flags & VK_SURFACE_LIT ) || material->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	float strength = idMath::ClampFloat( 0.0f, 1.0f, material->GetSubsurfaceStrength() );
	// demons aren't skin coloured, so the skin tone test left them out
	const bool flesh = strength <= 0.0f && r_vkFlesh.GetFloat() > 0.0f && VK_MaterialLook( material ).flesh;
	if ( flesh ) {
		strength = idMath::ClampFloat( 0.0f, 1.0f, 0.6f * r_vkFlesh.GetFloat() );
	}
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

/*
====================
VK_BuildVirtualTexture

	Virtual texturing. The virtual texture coordinates are the
	first diffusemap stage's (VT_TextureMatrix in VirtualTexture.cpp), which is the diffuse matrix here;
	only lit surfaces, as the OpenGL path draws the virtual texture in the interaction pass.
====================
*/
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

// how materials with decalTransmittance (blood) look. New names (were
// r_vkDecalTintGamma, r_vkDecalTintMinLight), as the old defaults are saved in players' configs. No GPU cost.
// User, 2026-12-24: "a very dark red and make them reflective". The measured reflectance of blood is 0.022, which
// shows nothing in Doom 3's dark rooms, so the default is about five times that (r_vkLiquidReflect 0.2 before: washed the red
// out; renamed because it is saved in players' configs). It is grey, never tinted: a
// pink reflectance is what once made blood look like jam.
idCVar r_vkLiquidDepth( "r_vkLiquidDepth", "1.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"blood and other decalTransmittance materials: how strongly their thickness darkens the surface below, 1 = as measured, higher = darker", 0.0f, 10.0f );
idCVar r_vkLiquidGloss( "r_vkLiquidGloss", "0.12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"blood and other decalTransmittance materials: share of the light reflected when looked at straight on, 0 = the material's specular map (real blood: 0.022)", 0.0f, 1.0f );
// blood needs a red of its own, see gbuffer_update.comp. One setting for the stains and
// the 3D blood, so they always match. A few instructions per pixel under blood.
idCVar r_vkLiquidBody( "r_vkLiquidBody", "0.28", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the blood's own red, on stains and on the 3D blood: higher = brighter red, 0 = a clear liquid that only tints the surface below (looks colorless on dark floors)", 0.0f, 1.0f );
// User, 2027-01-02: "a little transmission and some refraction", the floor has to be visible underneath
idCVar r_vkLiquidClear( "r_vkLiquidClear", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much of the floor shows through blood where it is thin: 1 = the deep middle of a pool hides most of it, 0 = none of it. Needs r_vkLiquidBody. No cost", 0.0f, 1.0f );
idCVar r_vkLiquidBend( "r_vkLiquidBend", "1.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how deep the floor seems to lie under blood, in units: what shows through is bent like under water. 0 = straight, and saves the copies of the picture it takes (two textures, only while there is blood in view)", 0.0f, 4.0f );

static idCVar r_vkMarsSkyLight( "r_vkMarsSkyLight", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how strongly the sky of Mars (r_vkMarsSky) lights rooms and mirrors through the bounce light: 0 = not at all, 1 = as bright as it looks", 0.0f, 10.0f );

/*
====================
VK_WorkOutSurface
====================
*/
static void VK_WorkOutSurface( const drawSurf_t *surf, vkGpuSurface_t &out ) {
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
	const int emissiveStage = VK_FindEmissiveStage( material, regs );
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
				if ( i == emissiveStage && R_Eye_IsLit( material ) ) {
					R_SetDrawInteraction( stage, regs, &diffuse, matrix, out.diffuseColor );
					VK_SetMatrix( out.diffuseMatrix, matrix );
					out.flags |= VK_SURFACE_EYE;
				} else
				// the same stage the forward passes skip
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
	if ( material->ReceivesLighting() || ( out.flags & VK_SURFACE_EYE ) ) {
		out.flags |= VK_SURFACE_LIT;
	}
	if ( emissive ) {
		out.flags |= VK_SURFACE_EMISSIVE;
	}
	if ( material->IsHair() ) {
		out.flags |= VK_SURFACE_HAIR;
	}
	if ( R_DecalAdds( material ) ) {
		out.flags |= VK_LinearLight() ? VK_SURFACE_ADDS | VK_SURFACE_ADDS_LINEAR : VK_SURFACE_ADDS;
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
	if ( VK_Sky_View() && R_IsMarsSky( material ) ) {
		// not VK_SURFACE_EMISSIVE, which would put it into the lit image as well
		out.flags |= VK_SURFACE_SKY;
		out.emissiveTexture = VK_Sky_MapCode();
		out.emissiveColor[0] = out.emissiveColor[1] = out.emissiveColor[2] = r_vkMarsSkyLight.GetFloat();
	}
	VK_BuildBlendLayers( surf, out );
	const vkMaterialLook_t &look = VK_MaterialLook( material );
	if ( r_vkWetness.GetFloat() > 0.0f && ( look.floorWater > 0.0f || look.wallWater > 0.0f ) ) {
		// the level itself: the puddles are in world space and would slide over a lift
		const float *m = surf->space->modelMatrix;
		if ( m[0] == 1.0f && m[5] == 1.0f && m[10] == 1.0f && m[12] == 0.0f && m[13] == 0.0f && m[14] == 0.0f ) {
			const float floorWater = idMath::ClampFloat( 0.0f, 1.0f, look.floorWater * r_vkWetness.GetFloat() );
			const float wallWater = idMath::ClampFloat( 0.0f, 1.0f, look.wallWater * r_vkWetness.GetFloat() );
			out.wetness = (uint32_t)idMath::FtoiFast( floorWater * 65535.0f ) | ( (uint32_t)idMath::FtoiFast( wallWater * 65535.0f ) << 16 );
		}
	}
	out.weather = VK_Weather_Pack( look.weather );	// only what the visibility buffer draws is ever asked for it
	if ( look.sheen > 0.0f && !material->HasPBR() && !( out.flags & VK_SURFACE_EYE ) ) {	// an eye has a wet front of its own
		out.sheen = (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, look.sheen * r_vkFlesh.GetFloat() ) * 65535.0f );
	}
	// Whether the vertexes say anything is the geometry's business (VK_GEOMETRY_WRINKLES): a monster and the gibs
	// lying beside it share the material. Materials that use the vertex color keep it.
	if ( r_vkSkinWrinkles.GetBool() && ( out.flags & VK_SURFACE_LIT ) && !material->IsHair()
			&& !( out.flags & ( VK_SURFACE_VERTEX_COLOR | VK_SURFACE_INVERSE_VERTEX_COLOR | VK_SURFACE_EMISSIVE_VERTEX_COLOR ) ) ) {
		const float depth = ( material->GetWrinkleDepth() >= 0.0f ? material->GetWrinkleDepth() : ( look.stiff ? 0.0f : 1.0f ) )
			* r_vkSkinWrinkleStrength.GetFloat();
		const float distance = material->GetWrinkleDistance() * r_vkSkinWrinkleSize.GetFloat();
		const uint32_t packedDepth = (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, depth * 0.25f ) * 32767.0f );
		if ( packedDepth != 0 ) {
			out.wrinkle = packedDepth | ( r_vkShowSkinWrinkles.GetBool() ? 32768u : 0u )
				| ( (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, distance * 0.25f ) * 65535.0f ) << 16 );
		}
	}
	out.shine = R_Shine_Pack( material );	// brushed metal, lacquer, cloth
	VK_BuildSubsurface( surf, diffuse != NULL, out );
	VK_BuildVirtualTexture( surf, out );
	VK_BuildDetail( surf, diffuse != NULL, out );
	// decals have no blend layers, so their scales carry the optical depth
	// and the surface record doesn't grow for every surface in the view
	if ( R_DecalTransmits( material ) ) {
		const idVec3 depth = material->GetDecalOpticalDepth() * ( r_vkLiquidDepth.GetFloat() / 2.2f );	// 2.2: measured in linear light, the G-buffer is gamma encoded
		out.flags &= ~VK_SURFACE_BLEND;
		out.layerScale[0] = depth[0];
		out.layerScale[1] = depth[1];
		out.layerScale[2] = depth[2];
		out.layerScale[3] = 0.0f;
	}
	// the decals, and opaque materials with the keyword (the 3D blood)
	if ( material->HasDecalTransmittance() ) {
		out.flags |= VK_SURFACE_WET;
		// something solid with blood on it, or dried blood, keeps its own maps. White is what blood itself has: only pbrParms
		const idImage *maps = material->HasPBR() ? material->GetPBRImage() : NULL;
		const bool coated = maps != NULL && maps != globalImages->whiteImage;
		if ( out.roughness < 0.0f && !coated ) {
			out.roughness = 0.05f;	// without pbrParms or an ORM map: a fresh liquid
		}
		// the 3D blood is always deep: BODY_COLOR * BODY_DEEP of decal_blend.glsl
		if ( r_vkLiquidBody.GetFloat() > 0.0f && !coated && !R_DecalTransmits( material ) ) {
			const float deep = r_vkLiquidBody.GetFloat() * 0.65f;
			out.diffuseTexture = VK_TextureCode( globalImages->whiteImage, globalImages->whiteImage );
			const idVec3 depth = material->GetDecalOpticalDepth();
			const bool green = depth[1] < depth[0];		// it lets green through: BODY_GREEN
			out.diffuseColor[0] = deep * ( green ? 0.12f : 1.0f );
			out.diffuseColor[1] = deep * ( green ? 0.6f : 0.03f );
			out.diffuseColor[2] = deep * ( green ? 0.03f : 0.04f );
		}
		if ( r_vkLiquidGloss.GetFloat() > 0.0f ) {
			out.specularTexture = VK_TextureCode( globalImages->whiteImage, globalImages->whiteImage );
			// Whatever the material asks for: the blood of the levels had three times as much, and on light floors its pools
			// were mirrors without any red (user, 2027-01-02)
			for ( int i = 0; i < 3; i++ ) {
				out.specularColor[i] = r_vkLiquidGloss.GetFloat();
			}
			out.specularColor[3] = 1.0f;
		}
	}
	// burnt by the game's fire: soot has no colour of its own and no shine
	const float charred = surf->space->charred;
	if ( charred > 0.0f && ( out.flags & VK_SURFACE_LIT ) ) {
		for ( int i = 0; i < 3; i++ ) {
			out.diffuseColor[i] *= VK_CharredDiffuse( charred );
			out.specularColor[i] *= VK_CharredSpecular( charred );
			out.emissiveColor[i] *= 1.0f - charred;
		}
	}
}

/*
====================
VK_Scene_DecalSurface
====================
*/
bool VK_Scene_DecalSurface( const idMaterial *material, const float *registers, bool filter, vkGpuSurface_t &out ) {
	viewEntity_t space;
	memset( &space, 0, sizeof( space ) );
	space.modelMatrix[0] = space.modelMatrix[5] = space.modelMatrix[10] = space.modelMatrix[15] = 1.0f;
	drawSurf_t surf;
	memset( &surf, 0, sizeof( surf ) );
	surf.material = material;
	surf.shaderRegisters = registers;
	surf.space = &space;
	VK_WorkOutSurface( &surf, out );
	if ( !filter ) {
		return false;
	}
	const shaderStage_t *stage = material->GetStage( 0 );
	idImage *image;
	idVec4 matrix[2];
	R_SetDrawInteraction( stage, registers, &image, matrix, out.diffuseColor );
	VK_SetMatrix( out.diffuseMatrix, matrix );
	out.diffuseTexture = VK_TextureCode( image, globalImages->whiteImage );
	out.flags &= ~( VK_SURFACE_VERTEX_COLOR | VK_SURFACE_INVERSE_VERTEX_COLOR );
	if ( stage->vertexColor == SVC_MODULATE ) {
		out.flags |= VK_SURFACE_VERTEX_COLOR;
	} else if ( stage->vertexColor == SVC_INVERSE_MODULATE ) {
		out.flags |= VK_SURFACE_INVERSE_VERTEX_COLOR;
	}
	const bool inverse = ( stage->drawStateBits & GLS_DSTBLEND_BITS ) == GLS_DSTBLEND_ONE_MINUS_SRC_COLOR;
	if ( !registers[stage->conditionRegister] ) {	// switched off: changes nothing
		out.diffuseTexture = VK_TextureCode( globalImages->whiteImage, globalImages->whiteImage );
		for ( int i = 0; i < 4; i++ ) {
			out.diffuseColor[i] = inverse ? 0.0f : 1.0f;
		}
		out.flags &= ~( VK_SURFACE_VERTEX_COLOR | VK_SURFACE_INVERSE_VERTEX_COLOR );
	}
	return inverse;
}

/*
====================
VK_BuildScreen
====================
*/
static void VK_BuildScreen( const float *color, vkGpuSurface_t &out ) {
	memset( &out, 0, sizeof( out ) );
	const idVec4 identity[2] = { idVec4( 1, 0, 0, 0 ), idVec4( 0, 1, 0, 0 ) };
	VK_SetMatrix( out.diffuseMatrix, identity );
	VK_SetMatrix( out.bumpMatrix, identity );
	VK_SetMatrix( out.specularMatrix, identity );
	VK_SetMatrix( out.emissiveMatrix, identity );
	out.diffuseTexture = out.specularTexture = VK_TextureCode( NULL, globalImages->blackImage );
	out.bumpTexture = VK_TextureCode( NULL, globalImages->flatNormalMap );
	out.emissiveTexture = out.pbrTexture = VK_TextureCode( NULL, globalImages->whiteImage );
	// the shaders turn display values into light (x^2.2); w = what a reflection takes back
	const float boost = idMath::Pow( color[3], 1.0f / 2.2f );
	out.emissiveColor[0] = color[0] * boost;
	out.emissiveColor[1] = color[1] * boost;
	out.emissiveColor[2] = color[2] * boost;
	out.emissiveColor[3] = 1.0f / Max( color[3], 0.01f );
	out.roughness = out.metalness = -1.0f;
	out.flags = VK_SURFACE_EMISSIVE | VK_SURFACE_SCREEN;
}

/*
====================
VK_IsGBufferDecal

	Lit decals (blood, scorch marks): blended into the G-buffer instead of being drawn as geometry, like
	the mesh decal pass of the OpenGL renderer; the same materials qualify. Depth hacked spaces don't.
====================
*/
static bool VK_IsGBufferDecal( const drawSurf_t *surf ) {
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	return R_MeshDecals_IsDecalMaterial( surf->material );
}

/*
====================
VK_IsVisBufferSurface

	Opaque and alpha tested surfaces go into the visibility buffer; translucent ones, GUIs and post
	process surfaces stay with the forward passes
====================
*/
static bool VK_IsVisBufferSurface( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	// an entity overlay shader's copy of a surface has the same triangles;
	// in the visibility buffer it would fight the base surface for every pixel, so it draws on the forward
	// (stage) path over it instead, with a depth test that passes on equal depth
	if ( surf->dsFlags & DSF_Q4_OVERLAY ) {
		return false;
	}
	if ( !material->IsDrawn() || material->HasGui() || material->GetSort() >= SS_POST_PROCESS || material->GetSort() == SS_SUBVIEW ) {
		return false;
	}
	// a surface whose stages are all switched off by their
	// "if" conditions draws nothing, the same as in VK_FillDepth; without this the visibility buffer still
	// rasterised it (hidden limb stumps, switched off panels). The forward passes skip it stage by stage.
	const float *regs = surf->shaderRegisters;
	if ( regs && material->GetNumStages() > 0 ) {
		int stage;
		for ( stage = 0; stage < material->GetNumStages(); stage++ ) {
			if ( regs[ material->GetStage( stage )->conditionRegister ] != 0 ) {
				break;
			}
		}
		if ( stage == material->GetNumStages() ) {
			return false;
		}
	}
	// a lit eye is solid, whatever its material says: it covers the white painted on the head
	if ( R_Eye_IsLit( material ) && regs && regs[ material->GetStage( material->EyeStage() )->conditionRegister ] != 0 ) {
		return true;
	}
	return material->Coverage() == MC_OPAQUE || material->Coverage() == MC_PERFORATED;
}

extern idCVar r_vkDepthReuse;

/*
====================
VK_DepthKey
====================
*/
static uint64_t VK_DepthKey( const drawSurf_t *surf ) {
	return ( (uint64_t)(uintptr_t)surf->geo->ambientCache * 0x9e3779b97f4a7c15ull ) ^ (uint64_t)(uintptr_t)surf->space;
}

/*
====================
VK_BuildSurface

	Meshes that something draws over with an equal depth test: fog and blend lights, and surfaces outside the visibility
	buffer that share the mesh of one inside it (overlay shaders)
	hundreds of surfaces of a level share a material whose values never change. The first one in
	each view still works it out, which keeps its textures marked as used for the texture streaming.
====================
*/
static void VK_BuildSurface( const drawSurf_t *surf, vkGpuSurface_t &out ) {
	const idMaterial *material = surf->material;
	const float *constant = material->ConstantRegisters();
	if ( !r_vkKeepScene.GetBool() || !constant || surf->shaderRegisters != constant || material->GetNumBlendLayers() > 0 || surf->space->charred > 0.0f ) {
		VK_WorkOutSurface( surf, out );
		return;
	}
	const size_t index = (size_t)material->Index();
	if ( index >= vks.keptSurfaces.size() ) {
		vkKeptSurface_t none;
		memset( (void *)&none, 0, sizeof( none ) );
		vks.keptSurfaces.resize( index + 256, none );
	}
	const float *m = surf->space->modelMatrix;	// the same test as for the puddles
	const int moved = m[0] == 1.0f && m[5] == 1.0f && m[10] == 1.0f && m[12] == 0.0f && m[13] == 0.0f && m[14] == 0.0f ? 0 : 1;
	vkKeptSurface_t &kept = vks.keptSurfaces[index];
	if ( kept.view[moved] != vks.keptSurfaceView ) {
		VK_WorkOutSurface( surf, kept.surface[moved] );
		kept.view[moved] = vks.keptSurfaceView;
	}
	out = kept.surface[moved];
}

/*
====================
VK_CollectOwnDepth
====================
*/
static void VK_CollectOwnDepth( const viewDef_t *view ) {
	vks.ownDepth.clear();
	vks.depthInVisBuffer.assign( view->numDrawSurfs, 0 );
	for ( const viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
		if ( !vLight->lightShader || !( vLight->lightShader->IsFogLight() || vLight->lightShader->IsBlendLight() ) ) {
			continue;
		}
		const drawSurf_t *lists[2] = { vLight->globalInteractions, vLight->localInteractions };
		for ( int l = 0; l < 2; l++ ) {
			for ( const drawSurf_t *surf = lists[l]; surf; surf = surf->nextOnLight ) {
				if ( surf->geo ) {
					vks.ownDepth.insert( VK_DepthKey( surf ) );
				}
			}
		}
	}
	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		if ( surf->material && surf->space && surf->geo && !VK_IsVisBufferSurface( surf ) ) {
			vks.ownDepth.insert( VK_DepthKey( surf ) );
		}
	}
}

/*
====================
VK_HasForwardStage

	The stages VK_RenderShaderPasses will draw over the lit image
====================
*/
static bool VK_HasForwardStage( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	if ( R_IsReflectiveGlass( surf ) ) {
		return true;
	}
	const float *regs = surf->shaderRegisters;
	if ( !material->HasAmbient() || !regs ) {
		return false;
	}
	const int emissive = VK_Scene_EmissiveStage( surf );
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( i == emissive || stage->lighting != SL_AMBIENT || regs[ stage->conditionRegister ] == 0 ) {
			continue;
		}
		const int blend = stage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
		if ( blend == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE ) ) {
			continue;
		}
		const int *color = stage->color.registers;
		if ( !stage->newStage && blend == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) && regs[color[0]] <= 0 && regs[color[1]] <= 0 && regs[color[2]] <= 0 ) {
			continue;
		}
		return true;
	}
	return false;
}

/*
====================
VK_Scene_DepthInVisBuffer
====================
*/
bool VK_Scene_DepthInVisBuffer( int index ) {
	return (size_t)index < vks.depthInVisBuffer.size() && vks.depthInVisBuffer[index] != 0;
}

/*
====================
VK_RayOnlyInstance

	An instance that only rays see: something off screen that casts a shadow or is mirrored
====================
*/
static vkGpuInstance_t VK_RayOnlyInstance( const drawSurf_t *surf, int geometry, uint32_t flags ) {
	vkGpuInstance_t inst;
	memset( &inst, 0, sizeof( inst ) );
	VK_ModelRows( surf->space->modelMatrix, inst.model );
	memcpy( inst.prevModel, inst.model, sizeof( inst.model ) );
	inst.geometry = (uint32_t)geometry;
	inst.material = (uint32_t)surf->material->Index();
	inst.flags = VK_INSTANCE_RT_ONLY | flags;
	inst.flags |= surf->material->Coverage() == MC_PERFORATED ? VK_INSTANCE_PERFORATED : VK_INSTANCE_OPAQUE;
	if ( inst.flags & VK_INSTANCE_PERFORATED ) {
		VK_SetAlphaInfo( surf, inst );
	}
	// render snapshot, the entityDef may be gone (r_renderThread)
	inst.entity = surf->space->entityDef ? (uint32_t)surf->space->entityIndex + 1 : 0;
	// an id of its own (offset material key): the culling pass clears its visibility bit
	inst.persistentId = VK_PersistentId( inst.entity, inst.material | 0x800000u );
	return inst;
}

/*
====================
VK_Scene_BuildView
====================
*/
int VK_Scene_BuildView( const viewDef_t *view ) {
	vks.depthInVisBuffer.clear();
	if ( !vks.initialized || !view || view->numDrawSurfs <= 0 ) {
		return -1;
	}
	VK_BeginMaterialLooks( view );
	VK_Decals_BeginView( view );
	// every 3D view of a frame (mirrors, cameras and portal skies
	// before the main view, GUI 3D views after it) builds its own GPU scene; its passes are submitted before
	// the next view builds. Slot reclaiming and id recycling are per frame, and only the history view (the
	// first main view, see vk_backend.cpp) records the transforms that the next frame's velocity uses.
	const bool historyView = VK_Backend_IsHistoryView();
	VK_WaitForCopiesAhead();
	vks.viewNum++;
	if ( vks.lastViewSerial != vkr.frameSerial ) {
		vks.lastViewSerial = vkr.frameSerial;
		VK_ReclaimSlots();
		VK_RecyclePersistentIds();
		const double reliefStart = Sys_MillisecondsPrecise();
		VK_Relief_BeginFrame();
		RenderStep_Add( RENDERSTEP_RELIEF, Sys_MillisecondsPrecise() - reliefStart );
	}
	vks.occurrences.Clear();
	vks.stats.numScreens = 0;
	vks.stats.numShadowOnly = 0;
	vks.decalOrder.clear();
	vks.numJoinedDecals = 0;
	vks.numTransmittingDecals = 0;

	VK_ClearViewLists();
	vks.drawn.Clear();
	vks.casters.Clear();
	if ( ++vks.keptSurfaceView == 0 ) {
		vks.keptSurfaces.clear();
		vks.keptSurfaceView = 1;
	}
	vks.deformedGeometry.clear();
	VK_Deform_BeginView();
	VK_Motion_BeginView( historyView );
	vks.posedGeometry.clear();
	vks.numPosedVertices = 0;
	VK_Skin_BeginView();
	VK_KeptPoses_BeginView();
	VK_PoseClusters_BeginView();	// after the kept poses, which may drop the index lists
	vks.lodGeometry.clear();
	VK_Lod_BeginView( view );
	VK_ClusterLod_Collect();
	VK_Relief_BeginView( view, historyView );
	vks.fluidGeometry.clear();
	VK_Fluid_BeginView( &vks.fluidVertices, &vks.fluidIndexes );
	// the depth pass of a mirror's view cuts off what is behind the mirror, the visibility
	// buffer doesn't
	const bool depthReuse = r_vkDepthReuse.GetBool() && view->numClipPlanes == 0;
	if ( depthReuse ) {
		VK_CollectOwnDepth( view );
	}

	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		const idMaterial *material = surf->material;
		if ( !material || !surf->space ) {
			continue;
		}
		// the subview filters of RB_STD_DrawShaderPasses()
		if ( view->isSubview && material->SuppressInSubview() ) {
			continue;
		}
		// render snapshot, the entityDef may be gone (r_renderThread)
		if ( view->isXraySubview && surf->space->entityDef && surf->space->xrayIndex != 2 ) {
			continue;
		}
		// surfaces that neither the visibility buffer nor the decal pass draw don't need an instance: the forward passes draw
		// them from the drawSurfs. Those with vertexes for one frame only (smoke, sparks, text) don't need a copy here either.
		const bool isDecal = VK_IsGBufferDecal( surf );
		const bool isVisBuffer = !isDecal && VK_IsVisBufferSurface( surf );
		const srfTriangles_t *tri = surf->geo;
		if ( !isDecal && !isVisBuffer && tri && !tri->gpuMesh && !tri->pose && tri->ambientCache && tri->ambientCache->tag == TAG_TEMP ) {
			continue;
		}
		const int geometry = VK_SceneGeometry( surf );
		if ( geometry < 0 ) {
			continue;
		}
		const viewEntity_t *space = surf->space;
		if ( !isDecal && !isVisBuffer ) {
			continue;
		}

		vkGpuInstance_t inst;
		memset( &inst, 0, sizeof( inst ) );
		VK_ModelRows( space->modelMatrix, inst.model );
		memcpy( inst.prevModel, inst.model, sizeof( inst.model ) );
		inst.geometry = (uint32_t)geometry;
		inst.material = (uint32_t)material->Index();
		switch ( material->Coverage() ) {
			case MC_OPAQUE:			inst.flags |= VK_INSTANCE_OPAQUE; break;
			case MC_PERFORATED:		inst.flags |= VK_INSTANCE_PERFORATED; break;
			default:				inst.flags |= isVisBuffer ? VK_INSTANCE_OPAQUE : VK_INSTANCE_TRANSLUCENT; break;	// a lit eye
		}
		if ( material->GetCullType() == CT_TWO_SIDED ) {
			inst.flags |= VK_INSTANCE_TWO_SIDED;
		} else if ( material->GetCullType() == CT_BACK_SIDED ) {
			inst.flags |= VK_INSTANCE_BACK_SIDED;
		}
		// rays must not take the copy that faces away
		if ( material->ShouldCreateBackSides() ) {
			inst.flags |= VK_INSTANCE_BACK_TWIN;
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
		// overlay meshes that sit on another surface (character details, wall
		// trims) relied on glPolygonOffset; without it they z-fight with the surface under them
		if ( material->TestMaterialFlag( MF_POLYGONOFFSET ) ) {
			inst.flags |= VK_INSTANCE_POLYGON_OFFSET;
		}
		// characters walk through decals of the level that hang in doorways or
		// lie on walls and floors, which must not end up on them
		if ( surf->geo->deformedSurface ) {
			inst.flags |= VK_INSTANCE_ANIMATED;
		}
		// the render snapshot, the entityDef is only an identity here
		if ( space->entityDef ) {
			inst.entity = (uint32_t)space->entityIndex + 1;
			inst.area = (uint32_t)( space->worldArea + 1 );
			if ( space->noShadow ) {
				inst.flags |= VK_INSTANCE_NO_SHADOWS;
			}
			// last frame's transform for velocity; an entity seen first (or after a gap) has none
			std::unordered_map<int, vkPrevTransform_t>::iterator it = vks.prevTransforms.find( space->entityIndex );
			// other views have no velocity (no history to reproject)
			if ( historyView && it != vks.prevTransforms.end() ) {
				if ( it->second.serial + 1 >= vkr.frameSerial && it->second.serial != vkr.frameSerial ) {
					memcpy( inst.prevModel, it->second.rows, sizeof( inst.prevModel ) );
				}
			}
		}
		inst.persistentId = VK_PersistentId( inst.entity, inst.material );
		inst.flags |= VK_DecalFlags( surf );
		if ( material->IsHair() ) {
			inst.flags |= VK_INSTANCE_HAIR;
		}
		// pass flags and the material inputs
		if ( isDecal ) {
			inst.flags |= VK_INSTANCE_DECAL;
			// sorted below (was vks.decals.push_back)
			const bool joins = R_DecalJoins( material );
			vks.numJoinedDecals += joins ? 1 : 0;
			// 0 stacked, 1 joined, 2 joined and transmitting (was joins << 63
			// and the projected flag at 62)
			const bool transmits = R_DecalTransmits( material );
			vks.numTransmittingDecals += transmits ? 1 : 0;
			const uint64_t key = ( (uint64_t)( transmits ? 2 : ( joins ? 1 : 0 ) ) << 62 )
				| ( (uint64_t)( ( surf->dsFlags & DSF_PROJECTED_DECAL ) ? 1 : 0 ) << 61 )
				| ( (uint64_t)( inst.material & 0xffffffu ) << 32 ) | (uint64_t)inst.entity;
			vks.decalOrder.push_back( std::make_pair( key, std::make_pair( (uint32_t)vks.instances.size(), (const srfTriangles_t *)surf->geo ) ) );
		} else {
			inst.flags |= VK_INSTANCE_VISBUFFER;
			// what is on screen is part of the bounce light's world
			if ( view->giSurroundings && !( inst.flags & ( VK_INSTANCE_TRANSLUCENT | VK_INSTANCE_WEAPON | VK_INSTANCE_MODEL_HACK ) ) ) {
				inst.flags |= VK_INSTANCE_GI_WORLD;
				if ( material->SurfaceCastsShadow() && !space->noShadow ) {
					inst.flags |= VK_INSTANCE_GI_SHADOW;
				}
			}
			if ( depthReuse ) {
				if ( ( inst.flags & ( VK_INSTANCE_WEAPON | VK_INSTANCE_MODEL_HACK | VK_INSTANCE_POLYGON_OFFSET ) )
					|| vks.ownDepth.count( VK_DepthKey( surf ) ) || VK_HasForwardStage( surf ) ) {
					inst.flags |= VK_INSTANCE_OWN_DEPTH;
				} else {
					vks.depthInVisBuffer[i] = 1;
				}
			}
		}
		vkGpuSurface_t surface;
		VK_BuildSurface( surf, surface );
		vks.surfaces.push_back( surface );
		vks.instances.push_back( inst );
		vks.instanceSpaces.push_back( space );
	}

	// drawSurfs come in the order the view reaches their entities, which
	// changes as the camera moves through portals, so overlapping decals of different entities (each world area
	// is one) swapped places. A fixed order instead: the level's decals, then the ones made during play, then
	// wet decals, which merge; each by material and entity.
	std::sort( vks.decalOrder.begin(), vks.decalOrder.end() );
	for ( size_t i = 0; i < vks.decalOrder.size(); i++ ) {
		vks.decals.push_back( vks.decalOrder[i].second.first );
		vks.decalMeshes.push_back( vks.decalOrder[i].second.second );
	}

	// shadow casters for the ray tracing world. Every surface
	// in the view's caster list (the front end applies Doom 3's rules: noShadow, suppressShadowInViewID,
	// weapons, material flags) is marked; casters outside the view become ray tracing only instances.
	{
		idVkViewMap &drawn = vks.drawn;	// was a std::unordered_map
		const bool keep = r_vkKeepScene.GetBool();
		for ( size_t i = 0; i < vks.instances.size(); i++ ) {
			drawn.Get( ( (uint64_t)vks.instances[i].geometry << 40 ) ^ (uint64_t)(uintptr_t)vks.instanceSpaces[i] ) = (int)i;
		}
		for ( const drawSurf_t *surf = view->shadowCasters; surf; surf = surf->nextOnLight ) {
			if ( !surf->material || !surf->space ) {
				continue;
			}
			// lights whose work was split up can list a surface twice
			uint64_t caster = (uint64_t)(uintptr_t)surf->geo * 0x9E3779B97F4A7C15ull;
			caster = ( caster ^ ( caster >> 29 ) ^ (uint64_t)(uintptr_t)surf->space ) * 0xC2B2AE3D27D4EB4Full;
			caster = ( caster ^ ( caster >> 31 ) ^ (uint64_t)(uintptr_t)surf->material ) * 0x9E3779B97F4A7C15ull;
			if ( keep && vks.casters.Get( caster ) >= 0 ) {
				continue;
			}
			const int geometry = VK_SceneGeometry( surf );
			if ( geometry < 0 ) {
				continue;
			}
			uint64_t key = ( (uint64_t)geometry << 40 ) ^ (uint64_t)(uintptr_t)surf->space;
			int &known = drawn.Get( key );
			if ( keep && vks.geometrySlots[geometry] >= 0 ) {
				vks.casters.Get( caster ) = known >= 0 ? known : (int)vks.instances.size();
			}
			if ( known >= 0 ) {
				vks.instances[known].flags |= VK_INSTANCE_CASTS_SHADOWS;
				continue;
			}
			vkGpuInstance_t inst = VK_RayOnlyInstance( surf, geometry, VK_INSTANCE_CASTS_SHADOWS );
			// rays must not take the copy that faces away
			if ( surf->material->ShouldCreateBackSides() ) {
				inst.flags |= VK_INSTANCE_BACK_TWIN;
			}
			inst.flags |= VK_DecalFlags( surf );
			vkGpuSurface_t surface;
			// textures for the mirror image in glass
			if ( surf->space->notMirrored ) {
				inst.flags |= VK_INSTANCE_NOT_MIRRORED;
			}
			if ( view->glassReflections || view->giSurroundings ) {	// + giSurroundings
				VK_BuildSurface( surf, surface );
				surface.flags |= VK_SURFACE_RT_ONLY;
			} else {
				memset( &surface, 0, sizeof( surface ) );
			}
			known = (int)vks.instances.size();
			vks.instances.push_back( inst );
			vks.instanceSpaces.push_back( surf->space );
			vks.surfaces.push_back( surface );
			vks.stats.numShadowOnly++;
		}

		// what else a window on screen mirrors (GlassReflections.cpp). In the ray
		// tracing world only, and there only for the glass rays and the shadows of the mirrored room.
		for ( const drawSurf_t *surf = view->reflectionSurfs; surf; surf = surf->nextOnLight ) {
			const bool screen = ( surf->dsFlags & DSF_SCREEN ) != 0;
			if ( !screen && ( VK_IsGBufferDecal( surf ) || !VK_IsVisBufferSurface( surf ) ) ) {
				continue;
			}
			const int geometry = VK_SceneGeometry( surf );
			if ( geometry < 0 ) {
				continue;
			}
			// the flags of each user of the list (was: glass only)
			const bool forGlass = ( surf->dsFlags & DSF_FOR_GLASS ) != 0;
			const bool forGI = ( surf->dsFlags & DSF_FOR_GI ) != 0;
			const bool casts = !screen && surf->material->SurfaceCastsShadow() && !surf->space->noShadow;
			const uint32_t shadow = ( forGlass && casts ? VK_INSTANCE_GLASS_SHADOW : 0 ) | ( forGI ? VK_INSTANCE_GI_WORLD : 0 )
				| ( forGI && casts ? VK_INSTANCE_GI_SHADOW : 0 );
			const uint64_t key = ( (uint64_t)geometry << 40 ) ^ (uint64_t)(uintptr_t)surf->space;
			int &known = drawn.Get( key );
			if ( known >= 0 ) {
				vks.instances[known].flags |= shadow;
				continue;
			}
			vkGpuInstance_t inst = VK_RayOnlyInstance( surf, geometry, VK_INSTANCE_GLASS_ONLY | shadow
				| ( forGlass ? 0 : VK_INSTANCE_NOT_MIRRORED ) );
			inst.flags |= screen ? VK_INSTANCE_NO_DECALS : VK_DecalFlags( surf );
			vkGpuSurface_t surface;
			// a black sheet that shines in one colour
			if ( screen ) {
				VK_BuildScreen( surf->shaderRegisters, surface );
				vks.stats.numScreens++;
			} else {
				VK_BuildSurface( surf, surface );
			}
			surface.flags |= VK_SURFACE_RT_ONLY;
			known = (int)vks.instances.size();
			vks.instances.push_back( inst );
			vks.instanceSpaces.push_back( surf->space );
			vks.surfaces.push_back( surface );
		}
	}

	const int seenMeshes = vks.newMeshes;
	const uint64_t seenBytes = vks.newMeshBytes;
	VK_Scene_MeshesAhead( view );
	if ( r_vkShowMeshCopies.GetBool() ) {
		// the steps of this view aren't over yet, so its line is written by the next one
		static idStr line;
		static double lastScene, lastRays;
		const double scene = RenderStep_Ms( RENDERSTEP_SCENE ), rays = RenderStep_Ms( RENDERSTEP_RAYTRACING );
		common->Printf( "%s scene %.1f ms, ray tracing structures %.1f ms\n", line.c_str(), scene - lastScene, rays - lastRays );
		line = va( "mesh copies: %d at once (%d KB), %d ahead (%d KB), pools %d MB;", seenMeshes, (int)( seenBytes >> 10 ),
			vks.newMeshes - seenMeshes, (int)( ( vks.newMeshBytes - seenBytes ) >> 10 ), (int)( VK_PoolBytes() >> 20 ) );
		lastScene = scene;
		lastRays = rays;
	}
	vks.newMeshes = 0;
	vks.newMeshBytes = 0;

	const double reliefStart = Sys_MillisecondsPrecise();
	VK_Relief_EndView();
	RenderStep_Add( RENDERSTEP_RELIEF, Sys_MillisecondsPrecise() - reliefStart );
	VK_PlacePosedGeometry();
	VK_PlaceFluidGeometry();	// behind the posed vertexes
	VK_Motion_EndView( vks.geometries );	// every geometry has its place now

	// remember this frame's transforms; entities gone for a while are dropped
	// the history view only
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
	vks.stats.numDecals = (int)vks.decals.size();
	vks.stats.numPersistentIds = (int)vks.nextId;
	vks.stats.numMeshlets = (int)vks.meshletAlloc.Used();
	vks.stats.numGeometries = (int)vks.geometries.size();
	vks.stats.staticPoolBytes = (uint64_t)vks.vertexAlloc.Used() * VK_SceneVertexBytes() + (uint64_t)vks.indexAlloc.Used() * sizeof( uint32_t );
	vks.stats.dynamicPoolBytes = vks.dynamicVertices.size() * VK_SceneVertexBytes() + vks.dynamicIndexes.size() * sizeof( uint32_t );
	if ( r_vkShowScene.GetBool() && VK_Lod_Surfaces() > 0 ) {	// streamed levels are not in lodGeometry
		common->Printf( "GPU scene: %d simplified surfaces\n", VK_Lod_Surfaces() );
	}
	if ( r_vkShowScene.GetBool() && VK_Skin_ViewSurfaces() > 0 ) {
		// the kept ones too
		uint32_t posed = vks.numPosedVertices;
		for ( size_t i = 0; i < vks.posedGeometry.size(); i++ ) {
			const vkPosedGeometry_t &p = vks.posedGeometry[i];
			posed += p.keptVertex >= 0 && p.pose ? (uint32_t)p.tri->numVerts : 0;
		}
		common->Printf( "GPU scene: %d surfaces, %u vertexes posed on the graphics card, mesh pool %.1f of %.1f MB\n",
			VK_Skin_ViewSurfaces(), posed, VK_Skin_UsedBytes() / ( 1024.0f * 1024.0f ), VK_Skin_PoolBytes() / ( 1024.0f * 1024.0f ) );
	}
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
	VK_EnsureBuffer( vks.surfaceBuffer, "scene surfaces", numInstances * sizeof( vkGpuSurface_t ), sizeof( vkGpuSurface_t ), false, false, false );
	VK_EnsureBuffer( vks.geometryBuffer, "scene geometries", vks.geometries.size() * sizeof( vkGpuGeometry_t ), sizeof( vkGpuGeometry_t ), false, false, false );
	// deform.comp writes the dynamic pool (UAV)
	VK_EnsureBuffer( vks.dynamicVertexBuffer, "scene dynamic vertices", ( vks.fluidFirstVertex + vks.fluidVertices ) * (size_t)VK_SceneVertexBytes(), VK_SceneVertexBytes(), true, false, true );
	VK_EnsureBuffer( vks.dynamicIndexBuffer, "scene dynamic indexes", ( vks.fluidFirstIndex + vks.fluidIndexes ) * sizeof( uint32_t ), sizeof( uint32_t ), false, true, false );
	VK_KeptPoses_EndView();
	VK_Deform_PrepareView( view, vks.staticVertices, vks.dynamicVertexBuffer );
	VK_Skin_PrepareView( vks.dynamicVertexBuffer );
	VK_PoseClusters_PrepareView( vks.dynamicVertexBuffer );
	VK_Motion_PrepareView( vks.dynamicVertexBuffer );
	return VK_Graph_AddPass( "scene upload", VKQ_GRAPHICS, VK_SceneUploadPass, NULL );
}

/*
====================
VK_Scene_Surfaces
====================
*/
nvrhi::IBuffer *VK_Scene_Surfaces( void ) {
	return vks.surfaceBuffer;
}

/*
====================
VK_Scene_DecalInstances
====================
*/
const std::vector<uint32_t> &VK_Scene_DecalInstances( void ) {
	return vks.decals;
}

/*
====================
VK_Scene_DecalMeshes
====================
*/
const std::vector<const srfTriangles_t *> &VK_Scene_DecalMeshes( void ) {
	return vks.decalMeshes;
}

/*
====================
VK_Scene_NumJoinedDecals
====================
*/
int VK_Scene_NumJoinedDecals( void ) {
	return vks.numJoinedDecals;
}

/*
====================
VK_Scene_NumTransmittingDecals
====================
*/
int VK_Scene_NumTransmittingDecals( void ) {
	return vks.numTransmittingDecals;
}

/*
====================
VK_Scene_GeometryTable
====================
*/
const std::vector<vkGpuGeometry_t> &VK_Scene_GeometryTable( void ) {
	return vks.geometries;
}

/*
====================
VK_Scene_HasScreens

	The view entity of an instance of this view's table (NULL when unknown)
====================
*/
bool VK_Scene_HasScreens( void ) {
	return vks.stats.numScreens > 0;
}

/*
====================
VK_Scene_InstanceSpace
====================
*/
const viewEntity_t *VK_Scene_InstanceSpace( int instance ) {
	if ( instance < 0 || instance >= (int)vks.instanceSpaces.size() ) {
		return NULL;
	}
	return vks.instanceSpaces[instance];
}

/*
====================
VK_Scene_InstanceTable
====================
*/
const std::vector<vkGpuInstance_t> &VK_Scene_InstanceTable( void ) {
	return vks.instances;
}

/*
====================
VK_Scene_SurfaceTable
====================
*/
const std::vector<vkGpuSurface_t> &VK_Scene_SurfaceTable( void ) {
	return vks.surfaces;
}

/*
====================
VK_Scene_EmissiveStage
====================
*/
int VK_Scene_EmissiveStage( const drawSurf_t *surf ) {
	if ( !surf || !surf->material || !VK_Scene_IsVisBufferSurface( surf ) ) {
		return -1;
	}
	return VK_FindEmissiveStage( surf->material, surf->shaderRegisters );
}

/*
====================
VK_Scene_IsVisBufferSurface
====================
*/
bool VK_Scene_IsVisBufferSurface( const drawSurf_t *surf ) {
	return surf->space && !VK_IsGBufferDecal( surf ) && VK_IsVisBufferSurface( surf );
}

/*
====================
VK_Scene_GeometrySlot
====================
*/
int VK_Scene_GeometrySlot( int geometry ) {
	if ( geometry < 0 || geometry >= (int)vks.geometrySlots.size() ) {
		return -1;
	}
	return vks.geometrySlots[geometry];
}

/*
====================
VK_Scene_SlotTexCoordArea
====================
*/
float VK_Scene_SlotTexCoordArea( int slot ) {
	slot &= ( 1 << VK_SLOT_LOD_SHIFT ) - 1;
	return slot < vks.slots.Num() ? vks.slots[slot].texCoordArea : 0.0f;
}

/*
====================
VK_Scene_GeometryRefitKey

	0 = not a refittable geometry
====================
*/
uint64_t VK_Scene_GeometryRefitKey( int geometry ) {
	std::unordered_map<int, uint64_t>::const_iterator it = vks.refitKeys.find( geometry );
	return it != vks.refitKeys.end() ? it->second : 0;
}

/*
====================
VK_Scene_GeometryRefitVersion

	Identity of the skinned snapshot a refittable geometry was copied
	from; the same value next frame means the same vertexes
====================
*/
uint64_t VK_Scene_GeometryRefitVersion( int geometry ) {
	std::unordered_map<int, uint64_t>::const_iterator it = vks.refitVersions.find( geometry );
	return it != vks.refitVersions.end() ? it->second : 0;
}

/*
====================
VK_Scene_NumInstances
====================
*/
int VK_Scene_NumInstances( void ) {
	return (int)vks.instances.size();
}

/*
====================
VK_Scene_PersistentIdCapacity
====================
*/
int VK_Scene_PersistentIdCapacity( void ) {
	return (int)vks.nextId;
}

/*
====================
VK_Scene_Instances
====================
*/
nvrhi::IBuffer *VK_Scene_Instances( void ) {
	return vks.instanceBuffer;
}

/*
====================
VK_Scene_Geometries
====================
*/
nvrhi::IBuffer *VK_Scene_Geometries( void ) {
	return vks.geometryBuffer;
}

/*
====================
VK_Scene_Meshlets
====================
*/
nvrhi::IBuffer *VK_Scene_Meshlets( void ) {
	return vks.meshlets;
}

/*
====================
VK_Scene_MeshletVertices
====================
*/
nvrhi::IBuffer *VK_Scene_MeshletVertices( void ) {
	return vks.meshletVertices;
}

/*
====================
VK_Scene_MeshletTriangles
====================
*/
nvrhi::IBuffer *VK_Scene_MeshletTriangles( void ) {
	return vks.meshletTriangles;
}

/*
====================
VK_Scene_MutableStats
====================
*/
vkSceneStats_t &VK_Scene_MutableStats( void ) {
	return vks.stats;
}

/*
====================
VK_Scene_StaticVertices
====================
*/
nvrhi::IBuffer *VK_Scene_StaticVertices( void ) {
	return vks.staticVertices;
}

/*
====================
VK_Scene_StaticIndexes
====================
*/
nvrhi::IBuffer *VK_Scene_StaticIndexes( void ) {
	return vks.staticIndexes;
}

/*
====================
VK_Scene_DynamicVertices
====================
*/
nvrhi::IBuffer *VK_Scene_DynamicVertices( void ) {
	return vks.dynamicVertexBuffer;
}

/*
====================
VK_Scene_DynamicIndexes
====================
*/
nvrhi::IBuffer *VK_Scene_DynamicIndexes( void ) {
	return vks.dynamicIndexBuffer;
}

