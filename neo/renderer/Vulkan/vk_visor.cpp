/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The visor (r_vkVisor): draws the finished view through the water, blood, frost and fogging on the glass in front of
// the player's eyes. renderer/Visor.cpp keeps the drops and paints them into a small picture; this file uploads that
// picture and runs one compute pass, shaders/post_visor.comp, between the edge anti-aliasing and the final pass of
// vk_post.cpp. Frost and fogging have no picture: the shader draws them from two numbers (shaders/visor_frost.glsl).
//
//   VK_Visor_BeginView   when the view begins: advances the drops, uploads the picture, decides whether the pass runs
//   VK_Visor_Resolve     on the frame's command list: the pass. Returns the image the final pass reads
//
// The pass has its own constants and writes its own image, so the rest of the post chain doesn't know about it.
//
// Cost: while the visor is clean, nothing: no pass, and the full size image (16 MB at 1080p) is only made when the
// first drop lands. With drops, one upload of 590 KB and four texture reads per pixel, thirteen where the glass is
// fogged or iced. Not measured on a real card yet.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"
#include "renderer/RenderWorld_local.h"	// mapName

#include "renderer/Vulkan/vk_local.h"

extern idCVar r_vkVisor;
extern idCVar r_vkVisorRefract;
extern idCVar r_vkVisorAim;
extern idCVar r_vkVisorFrost;
extern idCVar r_vkVisorMist;

// mirrors VisorParms in shaders/post_visor.comp
typedef struct {
	int32_t		outSize[2];
	float		texel[2];
	float		look[4];		// refraction, clear radius, time, aspect ratio
	float		room[4];		// frost, mist, drops
} vkVisorParms_t;

static struct {
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;
	nvrhi::TextureHandle			drops;			// the picture of Visor.cpp
	nvrhi::TextureHandle			out;			// window size
	int								outWidth, outHeight;
	int								serial;			// of the picture in drops
	bool							active;			// this view
	vkVisorParms_t					parms;
} vkvisor;

/*
====================
VK_Visor_Fill
====================
*/
static void VK_Visor_Fill( nvrhi::BindingSetDesc &d, nvrhi::ITexture *source ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, source ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkvisor.drops ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( 13 ) ) );	// linear, clamp
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkvisor.out ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkVisorParms_t ) ) );
}

/*
====================
VK_Visor_Init
====================
*/
void VK_Visor_Init( void ) {
	nvrhi::BindingSetDesc probe;
	VK_Visor_Fill( probe, NULL );
	vkvisor.layout = VK_LayoutFromSet( probe );
	vkvisor.pipeline = VK_CreateComputePipeline( VK_LoadShader( "post_visor.comp" ), vkvisor.layout );
	vkvisor.serial = -1;
	vkvisor.active = false;
}

/*
====================
VK_Visor_Shutdown
====================
*/
void VK_Visor_Shutdown( void ) {
	vkvisor.set = nullptr;
	vkvisor.setDesc = nvrhi::BindingSetDesc();
	vkvisor.pipeline = nullptr;
	vkvisor.layout = nullptr;
	vkvisor.drops = vkvisor.out = nullptr;
	vkvisor.outWidth = vkvisor.outHeight = 0;
	vkvisor.active = false;
}

/*
====================
VK_Visor_BeginView

	outRect: the view's area of the window, as in vk_post.cpp. Makes what the pass needs, which only this thread may.
====================
*/
void VK_Visor_BeginView( const viewDef_t *view, const int outRect[4] ) {
	vkvisor.active = false;
	// The glass belongs to the player's eyes: not to a menu's model, a cutscene's camera (view id 0) or a headset, where
	// a picture stuck to the eyes makes people sick.
	if ( !vkvisor.pipeline || view->renderWorld->mapName.IsEmpty() || view->renderView.viewID == 0 || R_Stats_Eyes() > 0 ) {
		return;
	}
	const float aspect = (float)outRect[2] / Max( outRect[3], 1 );
	const byte *texels;
	int serial;
	const bool drops = R_Visor_Frame( view->renderView.time, view->renderView.viewaxis, aspect, &texels, &serial );
	if ( !r_vkVisor.GetBool() ) {
		return;
	}
	const float frost = r_vkVisorFrost.GetFloat(), mist = r_vkVisorMist.GetFloat();
	if ( !drops && frost <= 0.0f && mist <= 0.0f ) {
		return;
	}

	if ( !vkvisor.drops ) {
		nvrhi::TextureDesc desc;
		desc.width = VISOR_WIDTH;
		desc.height = VISOR_HEIGHT;
		desc.format = nvrhi::Format::RGBA8_UNORM;
		desc.debugName = "visor drops";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkvisor.drops = vkr.device->createTexture( desc );
		vkvisor.serial = -1;
	}
	if ( !vkvisor.out || vkvisor.outWidth != vkr.width || vkvisor.outHeight != vkr.height ) {
		vkvisor.out = VK_CreateImage( "visor", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkvisor.outWidth = vkr.width;
		vkvisor.outHeight = vkr.height;
	}
	if ( !vkvisor.drops || !vkvisor.out ) {
		return;
	}
	// without drops the shader doesn't read the picture
	if ( drops && serial != vkvisor.serial ) {
		const size_t rowPitch = (size_t)VISOR_WIDTH * 4;
		VK_FrameList()->writeTexture( vkvisor.drops, 0, 0, texels, rowPitch, rowPitch * VISOR_HEIGHT );
		VK_NoteUpload( rowPitch * VISOR_HEIGHT );
		vkvisor.serial = serial;
	}

	vkVisorParms_t &p = vkvisor.parms;
	memset( &p, 0, sizeof( p ) );
	p.outSize[0] = outRect[2];
	p.outSize[1] = outRect[3];
	p.texel[0] = 1.0f / vkr.width;
	p.texel[1] = 1.0f / vkr.height;
	p.look[0] = r_vkVisorRefract.GetFloat();
	p.look[1] = r_vkVisorAim.GetFloat();
	p.look[2] = ( view->renderView.time % 3600000 ) * 0.001f;	// floats lose the milliseconds after an hour
	p.look[3] = aspect;
	p.room[0] = idMath::ClampFloat( 0.0f, 1.0f, frost );
	p.room[1] = idMath::ClampFloat( 0.0f, 1.0f, mist );
	p.room[2] = drops ? 1.0f : 0.0f;
	vkvisor.active = true;
}

/*
====================
VK_Visor_Resolve

	source: the tone mapped view. Returns what the final pass should read: the view through the visor, or source.
====================
*/
nvrhi::ITexture *VK_Visor_Resolve( nvrhi::ICommandList *cmd, nvrhi::ITexture *source ) {
	if ( !vkvisor.active ) {
		return source;
	}
	vkvisor.active = false;
	nvrhi::BindingSetDesc desc;
	VK_Visor_Fill( desc, source );
	nvrhi::IBindingSet *set = VK_KeepSet( vkvisor.set, vkvisor.setDesc, desc, vkvisor.layout );
	if ( !set ) {
		return source;
	}
	nvrhi::ComputeState state;
	state.pipeline = vkvisor.pipeline;
	state.bindings = { set };
	cmd->setComputeState( state );
	cmd->setPushConstants( &vkvisor.parms, sizeof( vkvisor.parms ) );
	cmd->dispatch( ( vkvisor.parms.outSize[0] + 7 ) / 8, ( vkvisor.parms.outSize[1] + 7 ) / 8 );
	return vkvisor.out;
}
