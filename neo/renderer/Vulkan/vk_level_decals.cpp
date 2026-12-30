/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The level's own decals by number (renderer/LevelDecals.h): grime, edge wear, signs.
//
//  1. decal_id.frag		each piece in view writes its number into one of the four bytes that each pixel has
//  2. decals_level.comp	each pixel with a number looks up the piece in a table, samples its textures and changes the G-buffer
//
// Drawn as a mesh (decal.frag) a decal blends four targets of 28 bytes per pixel together, which then all have to go into the
// G-buffer. Here it is one byte, and textures are read only for what is seen. What can't have a number is left to the meshes,
// which are drawn over it. Memory: 8 MB at 1080p.

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_decalLevelIds( "r_decalLevelIds", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_decalVolumes: the level's own decals are drawn through one byte per pixel and layer, 0 = as meshes that are blended together" );
extern idCVar r_vkShowDecalBlocks;

const int MAX_NUMBERS			= 254;		// of a byte: 0 is no decal, 255 stays free
const uint32_t LEVEL_BUFFERS	= 40;		// binding numbers no other set of the material passes has

// mirror of LevelDecal in shaders/decals_level.comp
typedef struct {
	float			s[4], t[4], plane[4];
	uint32_t		instance;		// for its surface
	uint32_t		pad[3];
} vkLevelDecal_t;

typedef struct {
	float			invRows[3][4];	// VK_DecalUnproject()
	vkLevelDecal_t	decals[1 + MAX_NUMBERS];
} vkLevelDecalTable_t;

typedef struct {
	bool							initialized;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ShaderHandle				vs, ps;
	nvrhi::GraphicsPipelineHandle	idPipelines[LEVEL_DECAL_LAYERS];	// each writes one of the bytes
	nvrhi::ComputePipelineHandle	applyPipeline;
	nvrhi::TextureHandle			ids;
	nvrhi::FramebufferHandle		framebuffer;
	nvrhi::BufferHandle				tableBuffer;
	nvrhi::BindingSetHandle			set;

	// the view
	vkLevelDecalTable_t				table;
	std::vector<vkDecalDraw_t>		draws;		// the number of each is its place + 1
	std::vector<int>				layers;		// of the draws
	vkDecalParms_t					parms;
	int								renderWidth, renderHeight;
} vkLevelDecals_t;

static vkLevelDecals_t vkld;

/*
====================
VK_LevelDecalShader
====================
*/
static nvrhi::ShaderHandle VK_LevelDecalShader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

/*
====================
VK_LevelDecals_Init
====================
*/
void VK_LevelDecals_Init( void ) {
	vkld.initialized = false;
	if ( !VK_Material_Layout() ) {
		return;
	}
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	desc.addItem( nvrhi::BindingLayoutItem::Texture_SRV( LEVEL_BUFFERS ) );
	desc.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( LEVEL_BUFFERS + 1 ) );
	vkld.layout = vkr.device->createBindingLayout( desc );
	vkld.vs = VK_LevelDecalShader( "decal.vert", nvrhi::ShaderType::Vertex );
	vkld.ps = VK_LevelDecalShader( "decal_id.frag", nvrhi::ShaderType::Pixel );
	nvrhi::ComputePipelineDesc apply;
	apply.CS = VK_LevelDecalShader( "decals_level.comp", nvrhi::ShaderType::Compute );
	apply.bindingLayouts = { VK_Material_Layout(), VK_BindlessLayout(), vkld.layout };
	if ( vkld.layout && vkld.vs && vkld.ps && apply.CS ) {
		vkld.applyPipeline = vkr.device->createComputePipeline( apply );
	}
	nvrhi::BufferDesc table;
	table.byteSize = sizeof( vkLevelDecalTable_t );
	table.structStride = 16;
	table.debugName = "level decals";
	table.initialState = nvrhi::ResourceStates::ShaderResource;
	table.keepInitialState = true;
	vkld.tableBuffer = vkr.device->createBuffer( table );
	vkld.initialized = vkld.applyPipeline && vkld.tableBuffer;
	if ( !vkld.initialized ) {
		common->Warning( "Vulkan: no decals by number, the level's are drawn as meshes" );
	}
}

/*
====================
VK_LevelDecals_Shutdown
====================
*/
void VK_LevelDecals_Shutdown( void ) {
	vkld = vkLevelDecals_t();
}

/*
====================
VK_LevelDecalTargets
====================
*/
static bool VK_LevelDecalTargets( void ) {
	if ( vkld.ids && (int)vkld.ids->getDesc().width == vkr.width && (int)vkld.ids->getDesc().height == vkr.height ) {
		return true;
	}
	nvrhi::TextureDesc desc;
	desc.width = vkr.width;
	desc.height = vkr.height;
	desc.format = nvrhi::Format::RGBA8_UINT;
	desc.isRenderTarget = true;
	desc.debugName = "decal numbers";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	desc.setClearValue( nvrhi::Color( 0.0f ) );
	vkld.ids = vkr.device->createTexture( desc );
	if ( !vkld.ids ) {
		return false;
	}
	vkld.framebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkld.ids ) );
	for ( int i = 0; i < LEVEL_DECAL_LAYERS && !vkld.idPipelines[i]; i++ ) {
		nvrhi::GraphicsPipelineDesc pd;
		pd.VS = vkld.vs;
		pd.PS = vkld.ps;
		pd.primType = nvrhi::PrimitiveType::TriangleList;
		pd.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		pd.renderState.rasterState.setCullNone();
		pd.renderState.blendState.targets[0].setColorWriteMask( (nvrhi::ColorMask)( 1 << i ) );
		pd.bindingLayouts = { VK_Material_Layout(), VK_BindlessLayout() };
		vkld.idPipelines[i] = vkr.device->createGraphicsPipeline( pd, vkld.framebuffer->getFramebufferInfo() );
		if ( !vkld.idPipelines[i] ) {
			return false;
		}
	}
	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::Texture_SRV( LEVEL_BUFFERS, vkld.ids ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( LEVEL_BUFFERS + 1, vkld.tableBuffer ) );
	vkld.set = vkr.device->createBindingSet( set, vkld.layout );
	return vkld.set != nullptr;
}

/*
====================
VK_LevelDecalPass
====================
*/
static void VK_LevelDecalPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkld.tableBuffer, &vkld.table, offsetof( vkLevelDecalTable_t, decals ) + ( 1 + vkld.draws.size() ) * sizeof( vkLevelDecal_t ) );
	cmd->clearTextureUInt( vkld.ids, nvrhi::AllSubresources, 0 );
	nvrhi::GraphicsState state;
	state.framebuffer = vkld.framebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkld.renderWidth, (float)vkld.renderHeight ) );
	state.bindings = { VK_Material_Set(), VK_BindlessTable() };
	// the layout is the material passes', and all of its block has to be set
	std::vector<byte> block( VK_Material_PushBytes(), 0 );
	for ( int layer = 0; layer < LEVEL_DECAL_LAYERS; layer++ ) {
		if ( std::find( vkld.layers.begin(), vkld.layers.end(), layer ) == vkld.layers.end() ) {
			continue;
		}
		state.pipeline = vkld.idPipelines[layer];
		cmd->setGraphicsState( state );
		for ( size_t i = 0; i < vkld.draws.size(); i++ ) {
			if ( vkld.layers[i] != layer ) {
				continue;
			}
			vkld.parms.instance = vkld.draws[i].instance;
			vkld.parms.join = (uint32_t)i + 1;
			memcpy( block.data(), &vkld.parms, sizeof( vkld.parms ) );
			cmd->setPushConstants( block.data(), block.size() );
			cmd->draw( nvrhi::DrawArguments().setStartVertexLocation( vkld.draws[i].firstIndex ).setVertexCount( vkld.draws[i].numIndexes ) );
		}
	}

	nvrhi::ComputeState cs;
	cs.pipeline = vkld.applyPipeline;
	cs.bindings = { VK_Material_Set(), VK_BindlessTable(), vkld.set };
	cmd->setComputeState( cs );
	std::fill( block.begin(), block.end(), (byte)0 );
	const uint32_t show = r_vkShowDecalBlocks.GetInteger() == 2 ? 1 : 0;
	memcpy( block.data(), &show, sizeof( show ) );
	cmd->setPushConstants( block.data(), block.size() );
	cmd->dispatch( ( vkld.renderWidth + 7 ) / 8, ( vkld.renderHeight + 7 ) / 8 );
}

/*
====================
VK_LevelDecalVisible
====================
*/
static bool VK_LevelDecalVisible( const viewDef_t *view, const idBounds &bounds ) {
	for ( int i = 0; i < 5; i++ ) {
		if ( bounds.PlaneSide( view->frustum[i] ) == PLANESIDE_FRONT ) {
			return false;
		}
	}
	return true;
}

/*
====================
VK_AddDecalRun

	The same run of triangles goes on, or a new one starts
====================
*/
static void VK_AddDecalRun( std::vector<vkDecalDraw_t> &draws, uint32_t instance, uint32_t firstIndex, uint32_t numIndexes ) {
	if ( !draws.empty() && draws.back().instance == instance && draws.back().firstIndex + draws.back().numIndexes == firstIndex ) {
		draws.back().numIndexes += numIndexes;
		return;
	}
	const vkDecalDraw_t draw = { instance, firstIndex, numIndexes };
	draws.push_back( draw );
}

/*
====================
VK_LevelDecals_AddPass

	Takes the pieces that get a number out of the stacked decals, which are the first numStacked of the list, and the ones that are
	out of view.
====================
*/
void VK_LevelDecals_AddPass( const viewDef_t *view, const vkDecalParms_t &parms, std::vector<vkDecalDraw_t> &draws, size_t numStacked ) {
	vkld.draws.clear();
	vkld.layers.clear();
	if ( !vkld.initialized || numStacked == 0 || !r_decalLevelIds.GetBool() || !idDecalVolumes::Enabled() || !view->renderWorld ) {
		return;
	}
	const idLevelDecals &level = static_cast<const idRenderWorldLocal *>( view->renderWorld )->levelDecals;
	const std::vector<const srfTriangles_t *> &meshes = VK_Scene_DecalMeshes();
	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuGeometry_t> &geometries = VK_Scene_GeometryTable();
	std::vector<vkDecalDraw_t> rest;
	for ( size_t i = 0; i < numStacked; i++ ) {
		const vkDecalDraw_t &draw = draws[i];
		const vkGpuInstance_t &inst = instances[draw.instance];
		const vkGpuGeometry_t &geo = geometries[inst.geometry];
		int numPieces = 0;
		const levelDecalPiece_t *pieces = ( inst.flags & VK_INSTANCE_LEVEL ) && !( geo.flags & VK_GEOMETRY_DYNAMIC )
			&& (int)geo.numIndexes == meshes[i]->numIndexes ? level.Find( meshes[i], numPieces ) : NULL;
		if ( !pieces ) {
			rest.push_back( draw );
			continue;
		}
		for ( int p = 0; p < numPieces; p++ ) {
			const levelDecalPiece_t &piece = pieces[p];
			if ( !VK_LevelDecalVisible( view, piece.bounds ) ) {
				continue;
			}
			if ( piece.layer < 0 || vkld.draws.size() >= (size_t)MAX_NUMBERS ) {
				VK_AddDecalRun( rest, draw.instance, piece.firstIndex, piece.numIndexes );
				continue;
			}
			const vkDecalDraw_t numbered = { draw.instance, (uint32_t)piece.firstIndex, (uint32_t)piece.numIndexes };
			vkld.draws.push_back( numbered );
			vkld.layers.push_back( piece.layer );
			vkLevelDecal_t &d = vkld.table.decals[vkld.draws.size()];
			memcpy( d.s, piece.s, sizeof( d.s ) );
			memcpy( d.t, piece.t, sizeof( d.t ) );
			memcpy( d.plane, piece.plane, sizeof( d.plane ) );
			d.instance = draw.instance;
		}
	}
	if ( !vkld.draws.empty() ) {
		if ( !VK_LevelDecalTargets() ) {
			vkld.initialized = false;
			return;
		}
		float viewProj[16];
		VK_ViewProjection( view, viewProj );
		VK_DecalUnproject( viewProj, vkld.table.invRows );
		vkld.parms = parms;
		VK_VisBuffer_RenderSize( &vkld.renderWidth, &vkld.renderHeight );
		VK_Graph_AddPass( "level decals", VKQ_GRAPHICS, VK_LevelDecalPass, NULL );
	}
	rest.insert( rest.end(), draws.begin() + numStacked, draws.end() );
	draws.swap( rest );
}
