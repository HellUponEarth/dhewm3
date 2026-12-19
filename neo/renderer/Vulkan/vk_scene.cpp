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

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkSceneVertexMB( "r_vkSceneVertexMB", "256", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static vertex pool of the GPU scene in MB (needs vid_restart)", 16, 4096 );
idCVar r_vkSceneIndexMB( "r_vkSceneIndexMB", "96", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: size of the static index pool of the GPU scene in MB (needs vid_restart)", 8, 2048 );
idCVar r_vkShowScene( "r_vkShowScene", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print GPU scene statistics every frame (visible count lags a few frames)" );

// a range of a pool, in elements
typedef struct {
	uint32_t	first;
	uint32_t	count;
} vkRange_t;

// first fit allocator of element ranges (vertexes or indexes) of a pool
class vkRangeAllocator {
public:
	void		Init( uint32_t capacity );
	bool		Alloc( uint32_t count, vkRange_t &out );
	void		Free( const vkRange_t &range );
	uint32_t	Used() const { return used; }
	uint32_t	Capacity() const { return capacity; }

private:
	idList<vkRange_t> freeRanges;	// sorted by first, never adjacent
	uint32_t	capacity;
	uint32_t	used;
};

void vkRangeAllocator::Init( uint32_t cap ) {
	capacity = cap;
	used = 0;
	freeRanges.Clear();
	vkRange_t all = { 0, cap };
	freeRanges.Append( all );
}

bool vkRangeAllocator::Alloc( uint32_t count, vkRange_t &out ) {
	if ( count == 0 ) {
		return false;
	}
	for ( int i = 0; i < freeRanges.Num(); i++ ) {
		vkRange_t &r = freeRanges[i];
		if ( r.count >= count ) {
			out.first = r.first;
			out.count = count;
			r.first += count;
			r.count -= count;
			if ( r.count == 0 ) {
				freeRanges.RemoveIndex( i );
			}
			used += count;
			return true;
		}
	}
	return false;
}

void vkRangeAllocator::Free( const vkRange_t &range ) {
	if ( range.count == 0 ) {
		return;
	}
	used -= range.count;
	int i = 0;
	while ( i < freeRanges.Num() && freeRanges[i].first < range.first ) {
		i++;
	}
	freeRanges.Insert( range, i );
	// merge with the next and the previous range
	if ( i + 1 < freeRanges.Num() && freeRanges[i].first + freeRanges[i].count == freeRanges[i + 1].first ) {
		freeRanges[i].count += freeRanges[i + 1].count;
		freeRanges.RemoveIndex( i + 1 );
	}
	if ( i > 0 && freeRanges[i - 1].first + freeRanges[i - 1].count == freeRanges[i].first ) {
		freeRanges[i - 1].count += freeRanges[i].count;
		freeRanges.RemoveIndex( i );
	}
}

// a static geometry slot (one vertex cache block with the index list it was first drawn with)
typedef struct {
	bool			inUse;
	vkRange_t		vertexes;
	vkRange_t		indexes;
	const void *	indexSource;	// the index data it was registered with; another list is dynamic
	int				numIndexes;
	idBounds		bounds;
	uint64_t		freedSerial;	// frame that freed it; ranges return once that frame finished
} vkStaticGeometry_t;

typedef struct {
	float			rows[12];
	uint64_t		serial;			// frame it was last seen
} vkPrevTransform_t;

// what the culling pass needs, copied on the main thread
typedef struct {
	float			planes[5][4];
	uint32_t		numInstances;
	uint32_t		numPlanes;
	uint32_t		pad[2];
} vkCullParms_t;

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
	vkRangeAllocator				vertexAlloc;
	vkRangeAllocator				indexAlloc;
	idList<vkStaticGeometry_t>		slots;
	idList<int>						freeSlots;
	idList<int>						pendingFree;	// slots freed by the vertex cache, waiting for the GPU
	bool							poolFullWarned;

	// per view data, built on the main thread, uploaded by the upload pass
	std::vector<vkGpuInstance_t>	instances;
	std::vector<vkGpuGeometry_t>	geometries;
	std::vector<idDrawVert>			dynamicVertices;
	std::vector<uint32_t>			dynamicIndexes;
	std::unordered_map<int, int>	slotToGeometry;		// static slot -> index in geometries

	nvrhi::BufferHandle				instanceBuffer;
	nvrhi::BufferHandle				geometryBuffer;
	nvrhi::BufferHandle				dynamicVertexBuffer;
	nvrhi::BufferHandle				dynamicIndexBuffer;
	nvrhi::BufferHandle				visibleBuffer;
	nvrhi::BufferHandle				readback[VK_MAX_FRAMES];
	bool							readbackPending[VK_MAX_FRAMES];

	// last frame's transforms, by render entity index
	std::unordered_map<int, vkPrevTransform_t> prevTransforms;
	uint64_t						lastViewSerial;

	// culling pass
	nvrhi::ShaderHandle				cullShader;
	nvrhi::BindingLayoutHandle		cullLayout;
	nvrhi::ComputePipelineHandle	cullPipeline;
	nvrhi::BindingSetHandle			cullSet;
	vkCullParms_t					cullParms;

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
static void VK_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride, bool vertex, bool index, bool uav ) {
	bytes = Max( bytes, (uint64_t)stride * 256 );
	if ( buffer && buffer->getDesc().byteSize >= bytes ) {
		return;
	}
	uint64_t size = bytes + bytes / 2;
	size = ( size + 65535 ) & ~(uint64_t)65535;
	buffer = VK_CreateSceneBuffer( name, size, stride, vertex, index, uav );
	vks.cullSet = nullptr;	// references the old buffers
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
	vks.slots.Clear();
	vks.freeSlots.Clear();
	vks.pendingFree.Clear();
	vks.poolFullWarned = false;
	vks.prevTransforms.clear();
	vks.lastViewSerial = 0;

	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = 4;
		desc.cpuAccess = nvrhi::CpuAccessMode::Read;
		desc.debugName = "scene visible count readback";
		desc.initialState = nvrhi::ResourceStates::CopyDest;
		desc.keepInitialState = true;
		vks.readback[i] = vkr.device->createBuffer( desc );
		vks.readbackPending[i] = false;
	}

	const vkShaderBinary_t *bin = VK_FindShaderBinary( "instance_cull.comp" );
	if ( bin ) {
		vks.cullShader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	}
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( 0, sizeof( vkCullParms_t ) ) );
	vks.cullLayout = vkr.device->createBindingLayout( layout );
	if ( vks.cullShader && vks.cullLayout ) {
		nvrhi::ComputePipelineDesc pdesc;
		pdesc.CS = vks.cullShader;
		pdesc.bindingLayouts = { vks.cullLayout };
		vks.cullPipeline = vkr.device->createComputePipeline( pdesc );
	}
	if ( !vks.cullPipeline ) {
		common->Warning( "Vulkan: creating the instance culling pipeline failed" );
	}
	memset( &vks.stats, 0, sizeof( vks.stats ) );
	vks.initialized = true;
}

void VK_Scene_Shutdown( void ) {
	vks.initialized = false;
	vks.cullSet = nullptr;
	vks.cullPipeline = nullptr;
	vks.cullLayout = nullptr;
	vks.cullShader = nullptr;
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vks.readback[i] = nullptr;
		vks.readbackPending[i] = false;
	}
	vks.instanceBuffer = nullptr;
	vks.geometryBuffer = nullptr;
	vks.dynamicVertexBuffer = nullptr;
	vks.dynamicIndexBuffer = nullptr;
	vks.visibleBuffer = nullptr;
	vks.staticVertices = nullptr;
	vks.staticIndexes = nullptr;
	vks.slots.Clear();
	vks.freeSlots.Clear();
	vks.pendingFree.Clear();
	vks.prevTransforms.clear();
	vks.instances.clear();
	vks.geometries.clear();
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
		memset( &geo, 0, sizeof( geo ) );
		vks.freeSlots.Append( slot );
		vks.pendingFree.RemoveIndex( i );
	}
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

// index of the surface's geometry in this view's table, -1 = nothing to draw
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
	if ( block->tag != TAG_TEMP ) {
		int slot = VK_SlotOfBlock( block->vkSceneGeometry );
		if ( slot < 0 ) {
			slot = VK_RegisterStatic( block, tri, verts, indexes );
		}
		if ( slot >= 0 && vks.slots[slot].indexSource == indexes && vks.slots[slot].numIndexes == tri->numIndexes ) {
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
			VK_SetGeometryBounds( g, geo.bounds );
			int index = (int)vks.geometries.size();
			vks.geometries.push_back( g );
			vks.slotToGeometry[slot] = index;
			return index;
		}
		// another index list over the same vertexes (or the pools are full): stream it
	}

	// dynamic: copied into this frame's dynamic pool
	vkGpuGeometry_t g;
	memset( &g, 0, sizeof( g ) );
	g.firstVertex = (uint32_t)vks.dynamicVertices.size();
	g.numVerts = (uint32_t)tri->numVerts;
	g.firstIndex = (uint32_t)vks.dynamicIndexes.size();
	g.numIndexes = (uint32_t)tri->numIndexes;
	g.flags = VK_GEOMETRY_DYNAMIC;
	VK_SetGeometryBounds( g, tri->bounds );
	const idDrawVert *v = (const idDrawVert *)verts;
	vks.dynamicVertices.insert( vks.dynamicVertices.end(), v, v + tri->numVerts );
	const glIndex_t *ix = (const glIndex_t *)indexes;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		vks.dynamicIndexes.push_back( (uint32_t)ix[i] );
	}
	int index = (int)vks.geometries.size();
	vks.geometries.push_back( g );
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
	cmd->writeBuffer( vks.geometryBuffer, vks.geometries.data(), vks.geometries.size() * sizeof( vkGpuGeometry_t ) );
	if ( !vks.dynamicVertices.empty() ) {
		cmd->writeBuffer( vks.dynamicVertexBuffer, vks.dynamicVertices.data(), vks.dynamicVertices.size() * sizeof( idDrawVert ) );
		cmd->writeBuffer( vks.dynamicIndexBuffer, vks.dynamicIndexes.data(), vks.dynamicIndexes.size() * sizeof( uint32_t ) );
	}
}

// async compute: frustum culls the instances into the visible list
static void VK_InstanceCullPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->clearBufferUInt( vks.visibleBuffer, 0 );
	nvrhi::ComputeState state;
	state.pipeline = vks.cullPipeline;
	state.bindings = { vks.cullSet };
	cmd->setComputeState( state );
	cmd->setPushConstants( &vks.cullParms, sizeof( vks.cullParms ) );
	cmd->dispatch( ( vks.cullParms.numInstances + 63 ) / 64 );
	// the count, for statistics, read when this frame slot comes around again
	cmd->copyBuffer( vks.readback[vkr.frameIndex], 0, vks.visibleBuffer, 0, 4 );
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

// the visible count of the frame that last used this slot (finished, see VK_WaitForFrame)
static void VK_ReadStats( void ) {
	int slot = vkr.frameIndex;
	if ( !vks.readbackPending[slot] ) {
		return;
	}
	vks.readbackPending[slot] = false;
	const uint32_t *count = (const uint32_t *)vkr.device->mapBuffer( vks.readback[slot], nvrhi::CpuAccessMode::Read );
	if ( count ) {
		vks.stats.visibleInstances = (int)*count;
		vkr.device->unmapBuffer( vks.readback[slot] );
	}
}

int VK_Scene_BuildView( const viewDef_t *view ) {
	if ( !vks.initialized || !vks.cullPipeline || !view || view->numDrawSurfs <= 0 ) {
		return -1;
	}
	// one GPU scene per frame: the primary view. Subviews (mirrors, cameras, GUI 3D views) get theirs
	// with the subview stage of the renderer.
	if ( view->isSubview || vks.lastViewSerial == vkr.frameSerial ) {
		return -1;
	}
	vks.lastViewSerial = vkr.frameSerial;

	VK_ReadStats();
	VK_ReclaimSlots();

	vks.instances.clear();
	vks.geometries.clear();
	vks.dynamicVertices.clear();
	vks.dynamicIndexes.clear();
	vks.slotToGeometry.clear();

	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		const idMaterial *material = surf->material;
		if ( !material || !surf->space ) {
			continue;
		}
		int geometry = VK_SceneGeometry( surf );
		if ( geometry < 0 ) {
			continue;
		}
		const viewEntity_t *space = surf->space;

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
		if ( space->weaponDepthHack ) {
			inst.flags |= VK_INSTANCE_WEAPON;
		}
		if ( space->modelDepthHack != 0.0f ) {
			inst.flags |= VK_INSTANCE_MODEL_HACK;
		}
		const idRenderEntityLocal *def = space->entityDef;
		if ( def ) {
			inst.entity = (uint32_t)def->index + 1;
			if ( def->parms.noShadow ) {
				inst.flags |= VK_INSTANCE_NO_SHADOWS;
			}
			// last frame's transform for velocity; an entity seen first (or after a gap) has none
			std::unordered_map<int, vkPrevTransform_t>::iterator it = vks.prevTransforms.find( def->index );
			if ( it != vks.prevTransforms.end() ) {
				if ( it->second.serial + 1 >= vkr.frameSerial && it->second.serial != vkr.frameSerial ) {
					memcpy( inst.prevModel, it->second.rows, sizeof( inst.prevModel ) );
				}
			}
		}
		vks.instances.push_back( inst );
	}

	// remember this frame's transforms; entities gone for a while are dropped
	for ( size_t i = 0; i < vks.instances.size(); i++ ) {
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
	vks.stats.numGeometries = (int)vks.geometries.size();
	vks.stats.staticPoolBytes = (uint64_t)vks.vertexAlloc.Used() * sizeof( idDrawVert ) + (uint64_t)vks.indexAlloc.Used() * sizeof( uint32_t );
	vks.stats.dynamicPoolBytes = vks.dynamicVertices.size() * sizeof( idDrawVert ) + vks.dynamicIndexes.size() * sizeof( uint32_t );
	if ( r_vkShowScene.GetBool() ) {
		common->Printf( "GPU scene: %d instances, %d geometries, %d visible, static pools %.1f MB, dynamic %.1f MB\n",
			vks.stats.numInstances, vks.stats.numGeometries, vks.stats.visibleInstances,
			vks.stats.staticPoolBytes / ( 1024.0f * 1024.0f ), vks.stats.dynamicPoolBytes / ( 1024.0f * 1024.0f ) );
	}
	if ( vks.instances.empty() ) {
		return -1;
	}

	// buffers (main thread: creating resources is a device call)
	size_t numInstances = vks.instances.size();
	VK_EnsureBuffer( vks.instanceBuffer, "scene instances", numInstances * sizeof( vkGpuInstance_t ), sizeof( vkGpuInstance_t ), false, false, false );
	VK_EnsureBuffer( vks.geometryBuffer, "scene geometries", vks.geometries.size() * sizeof( vkGpuGeometry_t ), sizeof( vkGpuGeometry_t ), false, false, false );
	VK_EnsureBuffer( vks.dynamicVertexBuffer, "scene dynamic vertices", vks.dynamicVertices.size() * sizeof( idDrawVert ), sizeof( idDrawVert ), true, false, false );
	VK_EnsureBuffer( vks.dynamicIndexBuffer, "scene dynamic indexes", vks.dynamicIndexes.size() * sizeof( uint32_t ), sizeof( uint32_t ), false, true, false );
	VK_EnsureBuffer( vks.visibleBuffer, "scene visible instances", ( numInstances + 1 ) * sizeof( uint32_t ), sizeof( uint32_t ), false, false, true );
	if ( !vks.cullSet ) {
		nvrhi::BindingSetDesc set;
		set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vks.instanceBuffer ) );
		set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vks.geometryBuffer ) );
		set.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vks.visibleBuffer ) );
		set.addItem( nvrhi::BindingSetItem::PushConstants( 0, sizeof( vkCullParms_t ) ) );
		vks.cullSet = vkr.device->createBindingSet( set, vks.cullLayout );
	}

	memset( &vks.cullParms, 0, sizeof( vks.cullParms ) );
	vks.cullParms.numInstances = (uint32_t)numInstances;
	vks.cullParms.numPlanes = 5;
	for ( int i = 0; i < 5; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			vks.cullParms.planes[i][j] = view->frustum[i][j];
		}
	}

	int upload = VK_Graph_AddPass( "scene upload", VKQ_GRAPHICS, VK_SceneUploadPass, NULL );
	int cull = VK_Graph_AddPass( "instance culling", VKQ_ASYNC, VK_InstanceCullPass, NULL );
	VK_Graph_DependsOn( cull, upload );
	vks.readbackPending[vkr.frameIndex] = cull >= 0;
	return cull;
}

nvrhi::IBuffer *VK_Scene_Instances( void ) {
	return vks.instanceBuffer;
}

nvrhi::IBuffer *VK_Scene_Geometries( void ) {
	return vks.geometryBuffer;
}

nvrhi::IBuffer *VK_Scene_VisibleInstances( void ) {
	return vks.visibleBuffer;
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
