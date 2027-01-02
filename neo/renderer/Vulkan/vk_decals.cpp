/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The back end's half of the decal volumes (renderer/DecalVolumes.h).
//
// The records live in one buffer on the graphics card, and only new and changed ones are sent. Each view then sorts them
// into its blocks and puts them into the G-buffer; shaders/decals_common.glsl lists the passes.
//
// Cost: the sorting grows with the decals on screen, the shading with the pixels that have some. Memory: 128 bytes per decal,
// 13 MB for the blocks, and 12 bytes per vertex of each kind of body with blood on it. With r_decalVolumes 0, or
// before the first decal, nothing here runs.

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/DecalVolumes.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_decalVolumesPerBlock( "r_decalVolumesPerBlock", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_decalVolumes: decals that a block of the view (32 pixels wide) can have, the newest are kept. Higher = no gaps in piles of blood, lower = a fixed cost for the worst pixel", 8, 256 );
idCVar r_decalVolumesAngleFade( "r_decalVolumesAngleFade", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_decalVolumes: decals fade out on surfaces that turn away from them by more than this cosine, so they don't smear across corners. 0 = only not on back sides", 0.0f, 1.0f );
idCVar r_decalVolumesGroups( "r_decalVolumesGroups", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_decalVolumes: each 8x8 pixels drop the decals that don't reach them first. The picture is the same, 0 is only for comparing the speed" );
idCVar r_decalVolumesRays( "r_decalVolumesRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_decalVolumes: decals are in reflections and tint the bounce light" );
idCVar r_decalLevelRays( "r_decalLevelRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_decalVolumesRays: so are the ones that id put on the walls, like the blood of Mars City. 0 = only those of the fights" );
idCVar r_decalRayLimit( "r_decalRayLimit", "48", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_decalVolumesRays: decals that a ray can find in 64 units of a wall, the newest are kept. A fight leaves dozens: with few of them the wall bounces white light where it looks red", 8, 128 );
idCVar r_vkShowDecalBlocks( "r_vkShowDecalBlocks", "0", CVAR_RENDERER | CVAR_INTEGER,
	"r_decalVolumes: 1 = color the view by the decals per block, blue = few, red = at the limit, 2 = the level's own decals by their numbers (r_decalLevelIds)", 0, 2 );

extern idCVar r_vkDecalJoinDeepen, r_vkLiquidMinLight, r_vkLiquidBody;

const uint32_t DECAL_TILE			= 32;			// pixels, decals_common.glsl
const uint32_t DECAL_SLICES			= 24;
const uint32_t VIEW_PAIRS			= 1024 * 1024;
const uint32_t WORLD_PAIRS			= 256 * 1024;
const uint32_t WORLD_SIDE			= 48;			// cubes
const float WORLD_CUBE				= 64.0f;		// units
const uint32_t SLOT_STEP			= 1024;			// the level's own decals lie behind the slots and move when those grow by this
const uint32_t MAX_REST_VERTS		= 6 * 1024 * 1024;	// 72 MB, dozens of kinds of remade monsters
const uint32_t DECALS_HZB			= 1;
const uint32_t APPLY_CONSTANTS		= 8;			// bindings of decals_apply.comp's own set
const uint32_t APPLY_BUFFERS		= 32;

// mirrors of the structures in shaders/decals_common.glsl
typedef struct {
	vkGpuSurface_t		surface;
	float				start[4], end[4];
	int					stayTime, fadeTime;
	uint32_t			mode;
	uint32_t			filterSource;
} vkDecalMaterial_t;

typedef struct {
	float				invRows[3][4];
	uint32_t			grid[4];
	float				slices[4];
	uint32_t			counts[4];
	float				worldGrid[4];
	uint32_t			worldSize[4];
	int					time;
	float				joinDeepen;
	float				liquidDeepen;
	float				liquidBody;
} vkDecalConstants_t;

// what a ray's hit needs: found through its address in the constants of the bounce light, decals_rays.glsl
typedef struct {
	vkDecalConstants_t	constants;
	uint64_t			volumes, materials, blocks, indexes, restVertices, pad;
} vkDecalRays_t;

typedef struct {
	uint32_t			worldGrid;
	uint32_t			numBlocks;
	uint32_t			limit;
	uint32_t			pad;
} vkDecalBinParms_t;

enum { DECALPASS_CULL, DECALPASS_ALLOC, DECALPASS_ARGS, DECALPASS_FILL, DECALPASS_SORT, NUM_DECALPASSES };
static const char *decalPassNames[NUM_DECALPASSES] = { "decals_cull.comp", "decals_alloc.comp", "decals_args.comp", "decals_fill.comp", "decals_sort.comp" };

// one of the two grids
typedef struct {
	uint32_t					numBlocks, numPairs;
	nvrhi::BufferHandle			blocks, indexes, pairs, active, counters, constants;
	nvrhi::BindingSetHandle		set;
	const void *				setKey[6];
	vkDecalConstants_t			parms;
} decalGrid_t;

typedef struct {
	int							first, count;
} decalRun_t;

static struct {
	bool									initialized;
	nvrhi::BindingLayoutHandle				binLayout, applyLayout;
	nvrhi::ComputePipelineHandle			binPipelines[NUM_DECALPASSES], applyPipeline;
	nvrhi::BufferHandle						volumeBuffer, boxBuffer, spaceBuffer, materialBuffer, restBuffer, rayBuffer;
	nvrhi::BindingSetHandle					applySet;
	const void *							applyKey[6];
	decalGrid_t								view, world;

	// what the buffers hold
	uint32_t								store, serial;
	std::vector<decalVolume_t>				volumes;
	std::vector<decalBox_t>					boxes;
	bool									sendAll;
	std::vector<decalRun_t>					runs;		// changed since the last view
	std::vector<vkDecalMaterial_t>			materials;
	std::vector<vkDecalMaterial_t>			levelMaterials;	// at the end of the same table, from its last place down
	std::vector<float>						spaces;

	const idLevelDecals *					level;		// NULL = not for this view's rays
	uint32_t								levelId;
	size_t									levelFirst;	// where they begin in the buffers

	std::unordered_map<uint32_t, uint32_t>	restFirst;	// decalRestMesh_t::id -> first vertex
	uint32_t								restUsed;
	std::vector<std::pair<uint32_t, decalRestMesh_t>>	restUploads;
	std::unordered_map<const glIndex_t *, std::pair<uint32_t, int>>	viewRest;	// this view's

	// the world's grid is kept until something in it changes
	bool									worldValid, worldDirty;
	uint32_t								worldSerial;
	std::vector<float>						worldSpaces;
	bool									raysReady;

	const decalVolumesView_t *				current;
	int										renderWidth, renderHeight;
	bool									useHzb;
} vkdv;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Decals_Available
====================
*/
bool VK_Decals_Available( void ) {
	return vkdv.initialized;
}

/*
====================
VK_DecalLayoutDesc
====================
*/
static nvrhi::BindingLayoutDesc VK_DecalLayoutDesc( void ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	return desc;
}

/*
====================
VK_DecalPipeline
====================
*/
static nvrhi::ComputePipelineHandle VK_DecalPipeline( const char *name, const nvrhi::BindingLayoutVector &layouts ) {
	nvrhi::ComputePipelineDesc desc;
	desc.CS = VK_LoadShader( name );
	desc.bindingLayouts = layouts;
	return VK_CreateComputePipeline( desc );
}

/*
====================
VK_Decals_Init
====================
*/
void VK_Decals_Init( void ) {
	nvrhi::BindingLayoutDesc bin = VK_DecalLayoutDesc();
	bin.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	bin.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 1 ) );
	for ( int i = 0; i < 3; i++ ) {
		bin.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	bin.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 3 ) );
	for ( int i = 0; i < 5; i++ ) {
		bin.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( i ) );
	}
	bin.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkDecalBinParms_t ) ) );
	vkdv.binLayout = vkr.device->createBindingLayout( bin );

	nvrhi::BindingLayoutDesc apply = VK_DecalLayoutDesc();
	apply.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( APPLY_CONSTANTS ) );
	for ( int i = 0; i < 5; i++ ) {
		apply.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( APPLY_BUFFERS + i ) );
	}
	vkdv.applyLayout = vkr.device->createBindingLayout( apply );

	vkdv.initialized = VK_Material_Layout() != NULL;
	for ( int i = 0; i < NUM_DECALPASSES; i++ ) {
		vkdv.binPipelines[i] = VK_DecalPipeline( decalPassNames[i], { vkdv.binLayout } );
		vkdv.initialized &= vkdv.binPipelines[i] != nullptr;
	}
	if ( vkdv.initialized ) {
		vkdv.applyPipeline = VK_DecalPipeline( "decals_apply.comp", { VK_Material_Layout(), VK_BindlessLayout(), vkdv.applyLayout } );
		vkdv.initialized = vkdv.applyPipeline != nullptr;
	}
	if ( !vkdv.initialized ) {
		common->Warning( "Vulkan: no decal volumes, decals are cut from the meshes" );
	}
}

/*
====================
VK_Decals_Shutdown
====================
*/
void VK_Decals_Shutdown( void ) {
	vkdv.initialized = false;
	vkdv.applySet = nullptr;
	vkdv.applyPipeline = nullptr;
	for ( int i = 0; i < NUM_DECALPASSES; i++ ) {
		vkdv.binPipelines[i] = nullptr;
	}
	vkdv.binLayout = vkdv.applyLayout = nullptr;
	vkdv.volumeBuffer = vkdv.boxBuffer = vkdv.spaceBuffer = vkdv.materialBuffer = vkdv.restBuffer = vkdv.rayBuffer = nullptr;
	vkdv.view = decalGrid_t();
	vkdv.world = decalGrid_t();
	vkdv.store = vkdv.serial = 0;
	vkdv.volumes.clear();
	vkdv.boxes.clear();
	vkdv.runs.clear();
	vkdv.materials.clear();
	vkdv.levelMaterials.clear();
	vkdv.level = NULL;
	vkdv.levelId = 0;
	vkdv.levelFirst = 0;
	vkdv.spaces.clear();
	vkdv.worldSpaces.clear();
	vkdv.restFirst.clear();
	vkdv.restUploads.clear();
	vkdv.viewRest.clear();
	vkdv.restUsed = 0;
	vkdv.worldValid = vkdv.raysReady = false;
	vkdv.current = NULL;
	R_DecalVolumes_SetSent( 0, 0 );		// a new device starts with empty buffers
}

/*
====================
VK_DecalBuffer

	true = it is a new one, with nothing in it
====================
*/
static bool VK_DecalBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride, bool uav ) {
	if ( buffer && buffer->getDesc().byteSize >= bytes ) {
		return false;
	}
	nvrhi::BufferDesc desc;
	desc.byteSize = Max( bytes, (uint64_t)stride * 16 );
	desc.structStride = stride;
	desc.debugName = name;
	desc.canHaveUAVs = uav;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	buffer = vkr.device->createBuffer( desc );
	return true;
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

/*
====================
VK_Decals_TakeRestMeshes
====================
*/
static void VK_Decals_TakeRestMeshes( const decalVolumesView_t *v ) {
	vkdv.viewRest.clear();
	vkdv.restUploads.clear();
	for ( int round = 0; round < 2; round++ ) {
		bool full = false;
		for ( int i = 0; i < v->numRestMeshes && !full; i++ ) {
			const decalRestMesh_t &mesh = v->restMeshes[i];
			std::unordered_map<uint32_t, uint32_t>::const_iterator known = vkdv.restFirst.find( mesh.id );
			uint32_t first;
			if ( known != vkdv.restFirst.end() ) {
				first = known->second;
			} else {
				const uint64_t room = vkdv.restBuffer ? vkdv.restBuffer->getDesc().byteSize / sizeof( idVec3 ) : 0;
				if ( vkdv.restUsed + (uint64_t)mesh.numVerts > room ) {
					full = true;
					break;
				}
				first = vkdv.restUsed;
				vkdv.restUsed += mesh.numVerts;
				vkdv.restFirst[mesh.id] = first;
				vkdv.restUploads.push_back( std::make_pair( first, mesh ) );
			}
			vkdv.viewRest[mesh.indexes] = std::make_pair( first, mesh.numVerts );
		}
		if ( !full || round > 0 ) {
			return;
		}
		// start again with the bodies of this view: in a larger buffer, or without the ones that are gone
		uint64_t needed = 0;
		for ( int i = 0; i < v->numRestMeshes; i++ ) {
			needed += v->restMeshes[i].numVerts;
		}
		const uint64_t size = Min( (uint64_t)MAX_REST_VERTS, Max( (uint64_t)vkdv.restUsed * 2, Max( needed * 2, (uint64_t)256 * 1024 ) ) );
		VK_DecalBuffer( vkdv.restBuffer, "decal rest vertexes", size * sizeof( idVec3 ), sizeof( float ), false );
		vkdv.restFirst.clear();
		vkdv.restUploads.clear();
		vkdv.viewRest.clear();
		vkdv.restUsed = 0;
	}
}

/*
====================
VK_Decals_Level

	The level's own decals for the rays of this view, NULL = none. The views that no rays start in don't need them.
====================
*/
static const idLevelDecals *VK_Decals_Level( const viewDef_t *view, const decalVolumesView_t *v ) {
	if ( !vkdv.initialized || !r_decalVolumesRays.GetBool() || !r_decalLevelRays.GetBool() || !idDecalVolumes::Enabled()
			|| !view->renderWorld || !VK_Backend_IsHistoryView() ) {
		return NULL;
	}
	const idLevelDecals &level = static_cast<const idRenderWorldLocal *>( view->renderWorld )->levelDecals;
	const int taken = v ? v->numMaterials : 0;
	return level.RayVolumes().Num() > 0 && taken + level.RayMaterials().Num() <= MAX_DECAL_MATERIALS ? &level : NULL;
}

/*
====================
VK_Decals_BeginView

	Before the GPU scene is built, which asks for the rest poses.
====================
*/
void VK_Decals_BeginView( const viewDef_t *view ) {
	const decalVolumesView_t *v = view->decalVolumes;
	vkdv.current = vkdv.initialized && v && v->numSlots > 0 ? v : NULL;
	vkdv.viewRest.clear();
	vkdv.raysReady = false;
	vkdv.runs.clear();
	vkdv.level = VK_Decals_Level( view, vkdv.current );
	if ( !vkdv.current && !vkdv.level ) {
		return;
	}
	if ( vkdv.current && v->store != vkdv.store ) {
		vkdv.store = v->store;
		vkdv.volumes.clear();
		vkdv.boxes.clear();
		vkdv.levelId = 0;
		vkdv.worldValid = false;
	}
	decalVolume_t none;
	memset( &none, 0, sizeof( none ) );
	none.info = DECAL_FREE;
	decalBox_t noBox;
	memset( &noBox, 0, sizeof( noBox ) );
	const size_t numSlots = vkdv.current ? v->numSlots : 0;
	const size_t ownSlots = vkdv.levelId ? Min( vkdv.levelFirst, vkdv.volumes.size() ) : vkdv.volumes.size();
	if ( !vkdv.level && vkdv.levelId && vkdv.levelFirst < numSlots ) {
		vkdv.levelId = 0;		// the slots grow over them, and the next view with rays brings them again
		vkdv.volumes.resize( ownSlots );
		vkdv.boxes.resize( ownSlots );
	}
	if ( vkdv.level && ( vkdv.levelId != vkdv.level->RayId() || vkdv.levelFirst < numSlots ) ) {
		vkdv.levelId = vkdv.level->RayId();
		vkdv.volumes.resize( ownSlots );
		vkdv.boxes.resize( ownSlots );
		vkdv.levelFirst = ( Max( numSlots, ownSlots ) + SLOT_STEP - 1 ) / SLOT_STEP * SLOT_STEP;
		vkdv.volumes.resize( vkdv.levelFirst, none );
		vkdv.boxes.resize( vkdv.levelFirst, noBox );
		const idList<decalVolume_t> &volumes = vkdv.level->RayVolumes();
		const idList<decalBox_t> &boxes = vkdv.level->RayBoxes();
		vkdv.volumes.insert( vkdv.volumes.end(), volumes.Ptr(), volumes.Ptr() + volumes.Num() );
		vkdv.boxes.insert( vkdv.boxes.end(), boxes.Ptr(), boxes.Ptr() + boxes.Num() );
		vkdv.sendAll = true;
		vkdv.worldValid = false;
	} else if ( vkdv.volumes.size() < numSlots ) {
		vkdv.volumes.resize( numSlots, none );
		vkdv.boxes.resize( numSlots, noBox );
	}
	for ( int i = 0; vkdv.current && i < v->numUpdates; i++ ) {
		const int slot = v->updateSlots[i];
		vkdv.volumes[slot] = v->updateVolumes[i];
		vkdv.boxes[slot] = v->updateBoxes[i];
		// a few unchanged ones in between are cheaper than another copy
		if ( !vkdv.runs.empty() && slot <= vkdv.runs.back().first + vkdv.runs.back().count + 16 ) {
			vkdv.runs.back().count = slot + 1 - vkdv.runs.back().first;
		} else {
			const decalRun_t run = { slot, 1 };
			vkdv.runs.push_back( run );
		}
	}
	const uint64_t room = Max( vkdv.volumes.size(), (size_t)4096 );
	const uint64_t slots = vkdv.volumeBuffer && vkdv.volumeBuffer->getDesc().byteSize >= vkdv.volumes.size() * sizeof( decalVolume_t ) ? 0 : room + room / 2;
	if ( slots > 0 ) {
		VK_DecalBuffer( vkdv.volumeBuffer, "decal volumes", slots * sizeof( decalVolume_t ), sizeof( decalVolume_t ), false );
		VK_DecalBuffer( vkdv.boxBuffer, "decal boxes", slots * sizeof( decalBox_t ), sizeof( decalBox_t ), false );
		vkdv.sendAll = true;
	}
	if ( vkdv.sendAll ) {
		vkdv.sendAll = false;
		vkdv.runs.clear();
		const decalRun_t all = { 0, (int)vkdv.volumes.size() };
		vkdv.runs.push_back( all );
	}
	if ( vkdv.current ) {
		vkdv.serial = v->serial;
		R_DecalVolumes_SetSent( v->store, v->serial );
		VK_Decals_TakeRestMeshes( v );
	}
}

/*
====================
VK_Decals_RestVertex

	Where the rest pose of an animated surface begins + 1, 0 = there is no blood on it
====================
*/
uint32_t VK_Decals_RestVertex( const srfTriangles_t *tri ) {
	if ( vkdv.viewRest.empty() ) {
		return 0;
	}
	std::unordered_map<const glIndex_t *, std::pair<uint32_t, int>>::const_iterator it = vkdv.viewRest.find( tri->indexes );
	return it != vkdv.viewRest.end() && it->second.second == tri->numVerts ? it->second.first + 1 : 0;
}

/*
====================
VK_DecalGrid
====================
*/
static void VK_DecalGrid( decalGrid_t &grid, const char *name, uint32_t numBlocks, uint32_t numPairs ) {
	grid.numBlocks = numBlocks;
	grid.numPairs = numPairs;
	VK_DecalBuffer( grid.blocks, va( "decal %s blocks", name ), (uint64_t)numBlocks * 8, 8, true );
	VK_DecalBuffer( grid.active, va( "decal %s active blocks", name ), (uint64_t)numBlocks * 4, 4, true );
	VK_DecalBuffer( grid.indexes, va( "decal %s indexes", name ), (uint64_t)numPairs * 4, 4, true );
	VK_DecalBuffer( grid.pairs, va( "decal %s pairs", name ), (uint64_t)numPairs * 8, 8, true );
	if ( !grid.counters ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = 48;
		desc.structStride = 4;
		desc.debugName = "decal counters";
		desc.canHaveUAVs = true;
		desc.isDrawIndirectArgs = true;
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		grid.counters = vkr.device->createBuffer( desc );
		nvrhi::BufferDesc constants;
		constants.byteSize = sizeof( vkDecalConstants_t );
		constants.isConstantBuffer = true;
		constants.debugName = "decal constants";
		constants.initialState = nvrhi::ResourceStates::ConstantBuffer;
		constants.keepInitialState = true;
		grid.constants = vkr.device->createBuffer( constants );
	}
	const void *key[6] = { grid.blocks.Get(), grid.active.Get(), vkdv.volumeBuffer.Get(), vkdv.spaceBuffer.Get(), VK_VisBuffer_HZB(), VK_VisBuffer_ViewConstants() };
	if ( grid.set && !memcmp( key, grid.setKey, sizeof( key ) ) ) {
		return;
	}
	memcpy( grid.setKey, key, sizeof( key ) );
	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, VK_VisBuffer_ViewConstants() ) );
	set.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, grid.constants ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkdv.volumeBuffer ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkdv.boxBuffer ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vkdv.spaceBuffer ) );
	set.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_VisBuffer_HZB(), nvrhi::Format::UNKNOWN, nvrhi::AllSubresources ) );
	nvrhi::IBuffer *uavs[5] = { grid.blocks, grid.indexes, grid.pairs, grid.active, grid.counters };
	for ( int i = 0; i < 5; i++ ) {
		set.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( i, uavs[i] ) );
	}
	set.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkDecalBinParms_t ) ) );
	grid.set = vkr.device->createBindingSet( set, vkdv.binLayout );
}

/*
====================
VK_DecalBarriers

	written: what the next dispatch reads. NVRHI places barriers only when the bindings change.
====================
*/
static void VK_DecalBarriers( nvrhi::ICommandList *cmd, const decalGrid_t &grid ) {
	nvrhi::IBuffer *uavs[5] = { grid.blocks, grid.indexes, grid.pairs, grid.active, grid.counters };
	for ( int i = 0; i < 5; i++ ) {
		nvrhi::utils::BufferUavBarrier( cmd, uavs[i] );
	}
}

/*
====================
VK_DecalSort
====================
*/
static void VK_DecalSort( nvrhi::ICommandList *cmd, const decalGrid_t &grid, bool world ) {
	cmd->writeBuffer( grid.constants, &grid.parms, sizeof( grid.parms ) );
	cmd->clearBufferUInt( grid.blocks, 0 );
	cmd->clearBufferUInt( grid.counters, 0 );
	const vkDecalBinParms_t parms = { world ? 1u : 0u, grid.numBlocks, world ? grid.parms.worldSize[1] : grid.parms.grid[3], 0 };
	for ( int pass = 0; pass < NUM_DECALPASSES; pass++ ) {
		const bool indirect = pass == DECALPASS_FILL || pass == DECALPASS_SORT;
		nvrhi::ComputeState state;
		state.pipeline = vkdv.binPipelines[pass];
		state.bindings = { grid.set };
		if ( indirect ) {
			state.indirectParams = grid.counters;
		}
		cmd->setComputeState( state );
		cmd->setPushConstants( &parms, sizeof( parms ) );
		switch ( pass ) {
			case DECALPASS_CULL:	cmd->dispatch( ( grid.parms.counts[0] + 15 ) / 16 ); break;
			case DECALPASS_ALLOC:	cmd->dispatch( ( grid.numBlocks + 63 ) / 64 ); break;
			case DECALPASS_ARGS:	cmd->dispatch( 1 ); break;
			case DECALPASS_FILL:	cmd->dispatchIndirect( 16 ); break;
			case DECALPASS_SORT:	cmd->dispatchIndirect( 32 ); break;
		}
		VK_DecalBarriers( cmd, grid );
	}
}

/*
====================
VK_DecalSortPass
====================
*/
static void VK_DecalSortPass( nvrhi::ICommandList *cmd, void * ) {
	for ( size_t i = 0; i < vkdv.runs.size(); i++ ) {
		const decalRun_t &run = vkdv.runs[i];
		cmd->writeBuffer( vkdv.volumeBuffer, &vkdv.volumes[run.first], run.count * sizeof( decalVolume_t ), run.first * sizeof( decalVolume_t ) );
		cmd->writeBuffer( vkdv.boxBuffer, &vkdv.boxes[run.first], run.count * sizeof( decalBox_t ), run.first * sizeof( decalBox_t ) );
	}
	cmd->writeBuffer( vkdv.spaceBuffer, vkdv.spaces.data(), vkdv.spaces.size() * sizeof( float ) );
	if ( !vkdv.materials.empty() ) {
		cmd->writeBuffer( vkdv.materialBuffer, vkdv.materials.data(), vkdv.materials.size() * sizeof( vkDecalMaterial_t ) );
	}
	if ( !vkdv.levelMaterials.empty() ) {
		cmd->writeBuffer( vkdv.materialBuffer, vkdv.levelMaterials.data(), vkdv.levelMaterials.size() * sizeof( vkDecalMaterial_t ),
			( MAX_DECAL_MATERIALS - vkdv.levelMaterials.size() ) * sizeof( vkDecalMaterial_t ) );
	}
	for ( size_t i = 0; i < vkdv.restUploads.size(); i++ ) {
		const decalRestMesh_t &mesh = vkdv.restUploads[i].second;
		cmd->writeBuffer( vkdv.restBuffer, mesh.xyz, mesh.numVerts * sizeof( idVec3 ), (uint64_t)vkdv.restUploads[i].first * sizeof( idVec3 ) );
	}
	if ( vkdv.current ) {
		VK_DecalSort( cmd, vkdv.view, false );
	}
	if ( vkdv.raysReady ) {
		if ( vkdv.worldDirty ) {
			VK_DecalSort( cmd, vkdv.world, true );
		}
		vkDecalRays_t rays;
		memset( &rays, 0, sizeof( rays ) );
		rays.constants = vkdv.world.parms;
		rays.volumes = vkdv.volumeBuffer->getGpuVirtualAddress();
		rays.materials = vkdv.materialBuffer->getGpuVirtualAddress();
		rays.blocks = vkdv.world.blocks->getGpuVirtualAddress();
		rays.indexes = vkdv.world.indexes->getGpuVirtualAddress();
		rays.restVertices = vkdv.restBuffer->getGpuVirtualAddress();
		cmd->writeBuffer( vkdv.rayBuffer, &rays, sizeof( rays ) );
		// NVRHI can't see what is read through an address, so it has to be told that the writing ends here
		nvrhi::IBuffer *read[6] = { vkdv.rayBuffer, vkdv.volumeBuffer, vkdv.materialBuffer, vkdv.restBuffer, vkdv.world.blocks, vkdv.world.indexes };
		for ( int i = 0; i < 6; i++ ) {
			cmd->setBufferState( read[i], nvrhi::ResourceStates::ShaderResource );
		}
		cmd->commitBarriers();
	}
}

/*
====================
VK_DecalApplyPass
====================
*/
static void VK_DecalApplyPass( nvrhi::ICommandList *cmd, void * ) {
	nvrhi::ComputeState state;
	state.pipeline = vkdv.applyPipeline;
	state.bindings = { VK_Material_Set(), VK_BindlessTable(), vkdv.applySet };
	cmd->setComputeState( state );
	// the layout is the material passes', and all of its block has to be set
	std::vector<uint32_t> block( VK_Material_PushBytes() / sizeof( uint32_t ), 0 );
	block[0] = r_vkShowDecalBlocks.GetInteger() == 1 ? 1 : 0;
	block[1] = r_decalVolumesGroups.GetBool() ? 1 : 0;
	cmd->setPushConstants( block.data(), block.size() * sizeof( uint32_t ) );
	cmd->dispatch( ( vkdv.renderWidth + 7 ) / 8, ( vkdv.renderHeight + 7 ) / 8 );
}

/*
====================
VK_DecalUnproject

	Clip x, y and w back to the world, DecalPosition()
====================
*/
void VK_DecalUnproject( const float m[16], float rows[3][4] ) {
	const idMat3 a( m[0], m[4], m[8], m[1], m[5], m[9], m[3], m[7], m[11] );	// rows x, y, w
	const idMat3 inverse = a.Inverse();
	const float offsets[3] = { m[12], m[13], m[15] };
	for ( int i = 0; i < 3; i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			rows[i][k] = inverse[i][k];
		}
		rows[i][3] = offsets[i];
	}
}

/*
====================
VK_DecalMaterial
====================
*/
static void VK_DecalMaterial( const idMaterial *material, const float *registers, vkDecalMaterial_t &m ) {
	memset( &m, 0, sizeof( m ) );
	const decalMode_t mode = R_DecalVolumeMode( material );
	m.mode = (uint32_t)Max( 0, (int)mode );
	m.filterSource = VK_Scene_DecalSurface( material, registers, mode == DECALMODE_FILTER, m.surface ) ? 1 : 0;
	const decalInfo_t info = material->GetDecalInfo();
	memcpy( m.start, info.start, sizeof( m.start ) );
	memcpy( m.end, info.end, sizeof( m.end ) );
	m.stayTime = info.stayTime;
	m.fadeTime = info.fadeTime;
}

/*
====================
VK_Decals_AddPasses

	After the materials and the decals of the level are in the G-buffer.
====================
*/
void VK_Decals_AddPasses( const viewDef_t *view ) {
	const decalVolumesView_t *v = vkdv.current;
	if ( !v && !vkdv.level ) {
		return;
	}
	vkdv.materials.resize( v ? v->numMaterials : 0 );
	for ( size_t i = 0; i < vkdv.materials.size(); i++ ) {
		VK_DecalMaterial( v->materials[i], v->registers[i], vkdv.materials[i] );
	}
	const int numLevel = vkdv.level ? vkdv.level->RayMaterials().Num() : 0;
	vkdv.levelMaterials.resize( numLevel );
	for ( int i = 0; i < numLevel; i++ ) {
		const idMaterial *material = vkdv.level->RayMaterials()[i];
		VK_DecalMaterial( material, material->ConstantRegisters(), vkdv.levelMaterials[numLevel - 1 - i] );
	}
	static const float world[12] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
	if ( v ) {
		vkdv.spaces.assign( v->spaces[0], v->spaces[0] + v->numSpaces * 12 );
	} else {
		vkdv.spaces.assign( world, world + 12 );
	}
	VK_DecalBuffer( vkdv.spaceBuffer, "decal spaces", (uint64_t)Max( (int)vkdv.spaces.size() / 12, 256 ) * 3 / 2 * 48, 16, false );
	VK_DecalBuffer( vkdv.materialBuffer, "decal materials", MAX_DECAL_MATERIALS * sizeof( vkDecalMaterial_t ), sizeof( vkDecalMaterial_t ), false );
	if ( !vkdv.restBuffer ) {
		VK_DecalBuffer( vkdv.restBuffer, "decal rest vertexes", 192, sizeof( float ), false );
	}

	VK_VisBuffer_RenderSize( &vkdv.renderWidth, &vkdv.renderHeight );
	vkDecalConstants_t &c = vkdv.view.parms;
	memset( &c, 0, sizeof( c ) );
	float viewProj[16];
	VK_ViewProjection( view, viewProj );
	VK_DecalUnproject( viewProj, c.invRows );
	c.grid[0] = ( vkdv.renderWidth + DECAL_TILE - 1 ) / DECAL_TILE;
	c.grid[1] = ( vkdv.renderHeight + DECAL_TILE - 1 ) / DECAL_TILE;
	c.grid[2] = DECAL_SLICES;
	c.grid[3] = r_decalVolumesPerBlock.GetInteger();
	c.slices[0] = 32.0f;
	c.slices[1] = 2.2f;		// the last slice begins at 32,000 units
	c.slices[2] = r_decalVolumesAngleFade.GetFloat();
	c.counts[0] = v ? v->numSlots : 0;
	c.counts[1] = c.counts[2] = VIEW_PAIRS;
	c.counts[3] = VK_Backend_IsHistoryView() && VK_VisBuffer_HZB() ? DECALS_HZB : 0;
	c.time = view->renderView.time;
	c.joinDeepen = r_vkDecalJoinDeepen.GetFloat();
	c.liquidDeepen = r_vkLiquidMinLight.GetFloat() > 0.0f ? -idMath::Log( Max( r_vkLiquidMinLight.GetFloat(), 0.001f ) ) / idMath::Log( 2.0f ) : 0.0f;
	c.liquidBody = r_vkLiquidBody.GetFloat();
	VK_DecalGrid( vkdv.view, "view", c.grid[0] * c.grid[1] * c.grid[2], VIEW_PAIRS );

	// the world around the camera, for the rays
	vkdv.raysReady = r_decalVolumesRays.GetBool() && VK_Backend_IsHistoryView();
	if ( vkdv.raysReady ) {
		vkDecalConstants_t w = c;
		const float step = WORLD_CUBE * 4;
		for ( int i = 0; i < 3; i++ ) {
			w.worldGrid[i] = idMath::Floor( view->renderView.vieworg[i] / step ) * step - ( WORLD_SIDE / 2 - 2 ) * WORLD_CUBE;
		}
		w.worldGrid[3] = WORLD_CUBE;
		w.worldSize[0] = WORLD_SIDE;
		w.worldSize[1] = r_decalRayLimit.GetInteger();
		if ( vkdv.level ) {
			w.counts[0] = (uint32_t)vkdv.volumes.size();
		}
		w.counts[1] = w.counts[2] = WORLD_PAIRS;
		w.counts[3] = 0;
		vkdv.worldDirty = !vkdv.worldValid || vkdv.worldSerial != vkdv.serial || w.counts[0] != vkdv.world.parms.counts[0] || w.worldSize[1] != vkdv.world.parms.worldSize[1] || memcmp( w.worldGrid, vkdv.world.parms.worldGrid, sizeof( w.worldGrid ) )
			|| vkdv.worldSpaces != vkdv.spaces;
		vkdv.worldValid = true;
		vkdv.worldSerial = vkdv.serial;
		vkdv.worldSpaces = vkdv.spaces;
		vkdv.world.parms = w;
		VK_DecalGrid( vkdv.world, "world", WORLD_SIDE * WORLD_SIDE * WORLD_SIDE, WORLD_PAIRS );
		VK_DecalBuffer( vkdv.rayBuffer, "decals for rays", sizeof( vkDecalRays_t ), 16, false );
	}

	if ( !v ) {
		VK_Graph_AddPass( "decal blocks", VKQ_GRAPHICS, VK_DecalSortPass, NULL );
		return;
	}
	const void *key[6] = { vkdv.volumeBuffer.Get(), vkdv.materialBuffer.Get(), vkdv.view.blocks.Get(), vkdv.view.indexes.Get(), vkdv.restBuffer.Get(), vkdv.view.constants.Get() };
	if ( !vkdv.applySet || memcmp( key, vkdv.applyKey, sizeof( key ) ) ) {
		memcpy( vkdv.applyKey, key, sizeof( key ) );
		nvrhi::BindingSetDesc set;
		set.addItem( nvrhi::BindingSetItem::ConstantBuffer( APPLY_CONSTANTS, vkdv.view.constants ) );
		nvrhi::IBuffer *buffers[5] = { vkdv.volumeBuffer, vkdv.materialBuffer, vkdv.view.blocks, vkdv.view.indexes, vkdv.restBuffer };
		for ( int i = 0; i < 5; i++ ) {
			set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( APPLY_BUFFERS + i, buffers[i] ) );
		}
		vkdv.applySet = vkr.device->createBindingSet( set, vkdv.applyLayout );
	}
	VK_Graph_AddPass( "decal blocks", VKQ_GRAPHICS, VK_DecalSortPass, NULL );
	VK_Graph_AddPass( "decal volumes", VKQ_GRAPHICS, VK_DecalApplyPass, NULL );
}

/*
====================
VK_Decals_RayAddress

	Address of the vkDecalRays_t for this view's rays, 0 = there are no decals in them
====================
*/
uint64_t VK_Decals_RayAddress( void ) {
	return vkdv.raysReady ? vkdv.rayBuffer->getGpuVirtualAddress() : 0;
}
