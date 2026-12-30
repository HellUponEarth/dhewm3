/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Ray traced ambient occlusion (r_vkRTAO): takes the place of the screen space search (gtao.comp, r_vkSSAO) and
// fills the same half resolution image, so the lighting pass doesn't know the difference. Radius, strength and multi
// bounce are r_vkSSAO's, both darken the same light (the bounce light and Doom 3's ambient lights) by about as much.
//
//   rtao.comp            r_vkRTAORays short rays per pixel into the ray tracing world
//   rtao_temporal.comp   average with the last frames (r_vkRTAOFrames)
//   gtao_blur.comp       the depth aware blur of the screen space version
//
// To change what blocks the light, see "mask" in VK_RTAO_AddPass(); to change how, RayGetsAway() in rtao.comp.
//
// Cost: at 1080p and 2 rays a million rays of 32 units per frame, plus about 40 texture reads per half resolution
// pixel. Off (the default), no pass is recorded and only the pipelines exist; the images (9 MB at 1080p) are made
// when it is turned on.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkRTAO( "r_vkRTAO", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: ambient occlusion with rays instead of a search on the screen: also finds what is off screen or behind something; 0 = r_vkSSAO" );
idCVar r_vkRTAORays( "r_vkRTAORays", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: r_vkRTAO rays per half resolution pixel and frame", 1, 16 );
idCVar r_vkRTAOFrames( "r_vkRTAOFrames", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: most frames that r_vkRTAO averages, 1 = none but this one", 1, 64 );

// mirrors RTAOParms in shaders/rtao_common.glsl
typedef struct {
	float		prevForward[4];
	float		prevSize[2];
	uint32_t	rays;
	uint32_t	mask;
	float		mostFrames;
} vkRTAOPush_t;

enum {
	RTAO_TRACE,
	RTAO_TEMPORAL,
	RTAO_BLUR,
	RTAO_NUM_PASSES
};

typedef struct {
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;	// what set was made of
} vkRTAOPass_t;

static struct vkRTAOState_t {
	bool						initialized;
	// two of each, as the TLAS and the history take turns
	vkRTAOPass_t				passes[RTAO_NUM_PASSES][2];
	nvrhi::TextureHandle		rays;			// this frame's, R8
	nvrhi::TextureHandle		history[2];		// visibility, frames in it, view distance
	int							current;		// the history that was written last
	uint64_t					serial;			// the frame that wrote it
	float						forward[4];		// ... its view distance plane
	int							size[2];		// ... its render size

	// this view, for the recording thread
	bool						temporal;
	int							turn;
	int							groups[2];
	vkRTAOPush_t				push;
} vkao;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_RTAO_LayoutDesc
====================
*/
static nvrhi::BindingLayoutDesc VK_RTAO_LayoutDesc( void ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	desc.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	return desc;
}

/*
====================
VK_RTAO_Pipeline
====================
*/
static void VK_RTAO_Pipeline( int pass, const char *shader, const nvrhi::BindingLayoutDesc &layout, bool bindless ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( shader );
	if ( !bin ) {
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	vkRTAOPass_t &p = vkao.passes[pass][0];
	p.layout = vkr.device->createBindingLayout( layout );
	if ( !cs || !p.layout ) {
		return;
	}
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( p.layout );
	if ( bindless ) {
		desc.addBindingLayout( VK_BindlessLayout() );
	}
	p.pipeline = vkr.device->createComputePipeline( desc );
	vkao.passes[pass][1].layout = p.layout;
	vkao.passes[pass][1].pipeline = p.pipeline;
}

/*
====================
VK_RTAO_Init
====================
*/
void VK_RTAO_Init( void ) {
	vkao.initialized = false;
	vkao.serial = 0;
	vkao.current = 0;
	if ( !vkr.rayQuery ) {
		return;
	}
	nvrhi::BindingLayoutDesc trace = VK_RTAO_LayoutDesc();
	for ( int i = 1; i <= 3; i++ ) {
		trace.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	trace.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 4 ) );
	for ( int i = 11; i <= 16; i++ ) {
		trace.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	trace.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
	trace.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	trace.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	trace.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkRTAOPush_t ) ) );
	VK_RTAO_Pipeline( RTAO_TRACE, "rtao.comp", trace, true );

	nvrhi::BindingLayoutDesc temporal = VK_RTAO_LayoutDesc();
	temporal.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	temporal.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 2 ) );
	for ( int i = 4; i <= 6; i++ ) {
		temporal.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	temporal.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	temporal.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkRTAOPush_t ) ) );
	VK_RTAO_Pipeline( RTAO_TEMPORAL, "rtao_temporal.comp", temporal, false );

	nvrhi::BindingLayoutDesc blur = VK_RTAO_LayoutDesc();
	blur.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	blur.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 4 ) );
	blur.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	VK_RTAO_Pipeline( RTAO_BLUR, "gtao_blur.comp", blur, false );

	vkao.initialized = vkao.passes[RTAO_TRACE][0].pipeline && vkao.passes[RTAO_TEMPORAL][0].pipeline && vkao.passes[RTAO_BLUR][0].pipeline;
	if ( !vkao.initialized ) {
		common->Warning( "Vulkan: the ray traced ambient occlusion pipelines couldn't be created, r_vkRTAO does nothing" );
	}
}

/*
====================
VK_RTAO_Shutdown
====================
*/
void VK_RTAO_Shutdown( void ) {
	vkao = vkRTAOState_t();
}

/*
================================================================================================

	Resources

================================================================================================
*/

/*
====================
VK_RTAO_Target
====================
*/
static nvrhi::TextureHandle VK_RTAO_Target( const char *name, nvrhi::Format format ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( ( vkr.width + 1 ) / 2, 1 );
	desc.height = Max( ( vkr.height + 1 ) / 2, 1 );
	desc.format = format;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

/*
====================
VK_RTAO_EnsureTargets
====================
*/
static bool VK_RTAO_EnsureTargets( void ) {
	if ( !vkao.rays || (int)vkao.rays->getDesc().width != ( vkr.width + 1 ) / 2 || (int)vkao.rays->getDesc().height != ( vkr.height + 1 ) / 2 ) {
		vkao.rays = VK_RTAO_Target( "RTAO rays", nvrhi::Format::R8_UNORM );
		vkao.history[0] = VK_RTAO_Target( "RTAO history 0", nvrhi::Format::RGBA16_FLOAT );
		vkao.history[1] = VK_RTAO_Target( "RTAO history 1", nvrhi::Format::RGBA16_FLOAT );
		vkao.serial = 0;
	}
	return vkao.rays && vkao.history[0] && vkao.history[1];
}

/*
====================
VK_RTAO_EnsureSet

	Makes a pass's binding set again when something in it was replaced
====================
*/
static bool VK_RTAO_EnsureSet( int pass, int turn, const nvrhi::BindingSetDesc &desc ) {
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( !item.resourceHandle && item.type != nvrhi::ResourceType::PushConstants ) {
			return false;
		}
	}
	vkRTAOPass_t &p = vkao.passes[pass][turn];
	if ( !p.set || p.setDesc != desc ) {
		p.set = vkr.device->createBindingSet( desc, p.layout );
		p.setDesc = desc;
	}
	return p.set != nullptr;
}

/*
================================================================================================

	Passes

================================================================================================
*/

/*
====================
VK_RTAO_Dispatch
====================
*/
static void VK_RTAO_Dispatch( nvrhi::ICommandList *cmd, int pass, int turn ) {
	nvrhi::ComputeState state;
	state.pipeline = vkao.passes[pass][turn].pipeline;
	state.bindings = { vkao.passes[pass][turn].set };
	if ( pass == RTAO_TRACE ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	if ( pass != RTAO_BLUR ) {
		cmd->setPushConstants( &vkao.push, sizeof( vkao.push ) );
	}
	cmd->dispatch( vkao.groups[0], vkao.groups[1] );
}

/*
====================
VK_RTAOPass
====================
*/
static void VK_RTAOPass( nvrhi::ICommandList *cmd, void * ) {
	VK_RTAO_Dispatch( cmd, RTAO_TRACE, vkr.frameSerial & 1 );
	if ( vkao.temporal ) {
		VK_RTAO_Dispatch( cmd, RTAO_TEMPORAL, vkao.turn );
	}
	VK_RTAO_Dispatch( cmd, RTAO_BLUR, vkao.turn );
}

/*
====================
VK_RTAO_AddPass

	Fills in.output, half the render resolution, 1 = open. False: r_vkRTAO is off or there is no ray tracing world, and the
	caller has to do without.
====================
*/
bool VK_RTAO_AddPass( const viewDef_t *view, const vkRTAOInputs_t &in ) {
	if ( !r_vkRTAO.GetBool() || !vkao.initialized || in.tlasPass < 0 || !in.tlas || !VK_RTAO_EnsureTargets() ) {
		return false;
	}
	vkRTAOPush_t &push = vkao.push;
	memset( &push, 0, sizeof( push ) );
	push.rays = (uint32_t)r_vkRTAORays.GetInteger();
	push.mostFrames = (float)r_vkRTAOFrames.GetInteger();
	// what the bounce light bounces off, on screen or not. Without its surroundings (r_vkGIMode 0, r_vkGIWorld 0) all that
	// is solid, which includes the invisible shadow casters
	push.mask = view->giSurroundings ? VK_RT_MASK_GI_WORLD : VK_RT_MASK_SOLID;

	// Only the main view comes back every frame. The others (mirrors, cameras) do with the blur, on the history that isn't theirs
	// they would only spoil it
	vkao.temporal = VK_Backend_IsHistoryView() && r_vkRTAOFrames.GetInteger() > 1;
	if ( vkao.temporal ) {
		if ( vkao.serial != 0 && vkao.serial + 1 == vkr.historySerial ) {
			memcpy( push.prevForward, vkao.forward, sizeof( push.prevForward ) );
			push.prevSize[0] = (float)vkao.size[0];
			push.prevSize[1] = (float)vkao.size[1];
		}
		vkao.current ^= 1;
		vkao.serial = vkr.historySerial;
		vkao.size[0] = in.renderWidth;
		vkao.size[1] = in.renderHeight;
		const idVec3 &forward = view->renderView.viewaxis[0];
		for ( int i = 0; i < 3; i++ ) {
			vkao.forward[i] = forward[i];
		}
		vkao.forward[3] = -( forward * view->renderView.vieworg );
	}
	vkao.turn = vkao.current;
	vkao.groups[0] = ( ( in.renderWidth + 1 ) / 2 + 7 ) / 8;
	vkao.groups[1] = ( ( in.renderHeight + 1 ) / 2 + 7 ) / 8;

	nvrhi::BindingSetDesc trace;
	trace.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, in.lightingConstants ) );
	trace.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	trace.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	trace.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
	trace.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 4, VK_VisBuffer_Clusters() ) );
	nvrhi::IBuffer *scene[6] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
		VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
	for ( int i = 0; i < 6; i++ ) {
		trace.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, scene[i] ) );
	}
	trace.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, in.tlas ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		trace.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	trace.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkao.rays ) );
	trace.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkRTAOPush_t ) ) );

	nvrhi::BindingSetDesc temporal;
	temporal.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, in.lightingConstants ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkao.rays ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_SRV( 5, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, vkao.history[vkao.turn ^ 1] ) );
	temporal.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkao.history[vkao.turn] ) );
	temporal.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkRTAOPush_t ) ) );

	nvrhi::BindingSetDesc blur;
	blur.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, in.lightingConstants ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkao.temporal ? vkao.history[vkao.turn] : vkao.rays ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, in.output ) );

	if ( !VK_RTAO_EnsureSet( RTAO_TRACE, vkr.frameSerial & 1, trace ) || !VK_RTAO_EnsureSet( RTAO_TEMPORAL, vkao.turn, temporal )
		|| !VK_RTAO_EnsureSet( RTAO_BLUR, vkao.turn, blur ) ) {
		vkao.serial = 0;
		return false;
	}
	VK_Graph_DependsOn( VK_Graph_AddPass( "RTAO", VKQ_GRAPHICS, VK_RTAOPass, NULL ), in.tlasPass );
	return true;
}
