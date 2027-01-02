/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// AMD's FidelityFX Denoiser 1.3 for ray traced light (r_vkDenoiser). Our own denoisers trust last frame's light for as long
// as the surface is the same, so light that is gone stays behind as a trail. AMD's holds the old light within the colors
// that are around the pixel now, and follows a mirror image instead of the mirror.
//
// The filters are AMD's GLSL (MIT, neo/libs/fsr3upscaler/denoiser, unchanged), wrapped by shaders/ffx_denoise_*.comp. This
// file is what AMD's C++ part (ffx_denoiser.cpp) does, on NVRHI: the images, the constants and the order of the passes.
// AMD made it for reflections. The path tracer's light on surfaces goes through the same passes as a very rough reflection
// that moves with its surface. AMD's second denoiser, for the shadows of one lamp, is not used: our lamps share their rays.
//
// To denoise something else with it: add a DENOISE_*, call VK_Denoiser_Prepare() while the view's passes are built and
// VK_Denoiser_Dispatch() in the pass.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkDenoiser( "r_vkDenoiser", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: AMD FidelityFX Denoiser for ray traced light, less ghosting. 0 = our own denoisers, 1 = path tracing and reflections, "
	"2 = path tracing only", 0, 2, idCmdSystem::ArgCompletion_Integer<0, 2> );
idCVar r_vkDenoiserStability( "r_vkDenoiserStability", "0.7", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"AMD denoiser: how far last frame's light may be from this frame's. Less = less ghosting, more = less noise", 0.0f, 1.0f );
idCVar r_vkDenoiserFrames( "r_vkDenoiserFrames", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "AMD denoiser: most frames it averages", 8, 128 );
static idCVar r_vkDenoiserReact( "r_vkDenoiserReact", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"AMD denoiser: where the light changes, last frames' light is dropped. 0 = it fades out, as before" );
static idCVar r_vkDenoiserDark( "r_vkDenoiserDark", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"AMD denoiser: dark places are averaged with their surroundings as well as bright ones. 0 = they keep their noise, as before" );
idCVar r_vkDenoiserLight( "r_vkDenoiserLight", "0.5", CVAR_RENDERER | CVAR_FLOAT,
	"AMD denoiser: scale of the light while it is filtered. AMD's filter leaves out what is much brighter than its surroundings. "
	"Less = keeps more of it and of the room's light, more = fewer bright dots", 0.01f, 1000.0f );

static const float VK_DENOISER_METERS = 0.0254f;	// a Doom 3 unit is an inch

// std140, mirrors DenoiseConstants in ffx_denoise.glsl
typedef struct {
	float		invProjection[16];
	float		invView[16];
	float		prevViewProjection[16];
	int32_t		size[4];
	int32_t		pixel[4];
	float		params[4];
} vkDenoiseConstants_t;

const int VK_DENOISE_HISTORY	= 1;
const int VK_DENOISE_DIFFUSE	= 2;
const int VK_DENOISE_REACT		= 4;
const int VK_DENOISE_DARK		= 8;

enum {
	DNP_REPROJECT,
	DNP_PREFILTER,
	DNP_RESOLVE,
	DNP_COUNT
};

static const char *vkDenoiseShaders[DNP_COUNT] = { "ffx_denoise_reproject.comp", "ffx_denoise_prefilter.comp", "ffx_denoise_resolve.comp" };

typedef struct {
	vkDenoiserInputs_t				in;
	vkDenoiseConstants_t			frameConstants;
	nvrhi::BufferHandle				constants;
	nvrhi::TextureHandle			reprojected, prefiltered, average, change, history[2], count[2];
	int								targetWidth, targetHeight;
	int								cur;
	bool							haveHistory;
	int								historyWidth, historyHeight;
	idMat3							lastScreen;			// direction from last frame's camera -> its screen position * distance, distance
	idVec3							lastOrigin;
	nvrhi::BindingSetHandle			sets[DNP_COUNT][2];
	nvrhi::BindingSetDesc			setDescs[DNP_COUNT][2];
} vkDenoiseSignal_t;

static struct {
	bool							initialized;
	nvrhi::BindingLayoutHandle		layouts[DNP_COUNT];
	nvrhi::ComputePipelineHandle	pipelines[DNP_COUNT];
	vkDenoiseSignal_t				signals[DENOISE_COUNT];
} vkdn;

/*
====================
VK_Denoiser_Fill
====================
*/
static void VK_Denoiser_Fill( int pass, const vkDenoiseSignal_t &s, nvrhi::BindingSetDesc &d ) {
	const int cur = s.cur, prev = cur ^ 1;
	int srv = 0, uav = 0;
	const auto in = [&]( nvrhi::ITexture *t ) { d.addItem( nvrhi::BindingSetItem::Texture_SRV( srv++, t ) ); };
	const auto out = [&]( nvrhi::ITexture *t ) { d.addItem( nvrhi::BindingSetItem::Texture_UAV( uav++, t ) ); };

	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, s.constants ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( VK_SAMPLER_LINEAR_CLAMP ) ) );
	switch ( pass ) {
		case DNP_REPROJECT:
			in( s.in.signal );
			in( s.in.guide );
			in( s.in.prevGuide );
			in( VK_Material_GBuffer( VK_GBUFFER_MOTION ) );
			in( s.history[prev] );
			in( s.count[prev] );
			out( s.reprojected );
			out( s.average );
			out( s.count[cur] );
			out( s.change );
			break;
		case DNP_PREFILTER:
			in( s.in.signal );
			in( s.in.guide );
			in( s.average );
			in( s.reprojected );	// for its variance
			out( s.prefiltered );
			break;
		case DNP_RESOLVE:
			in( s.prefiltered );
			in( s.in.guide );
			in( s.average );
			in( s.reprojected );
			in( s.change );
			out( s.history[cur] );
			out( s.count[cur] );
			break;
	}
}

/*
====================
VK_Denoiser_Init
====================
*/
void VK_Denoiser_Init( void ) {
	vkdn.initialized = false;
	for ( int p = 0; p < DNP_COUNT; p++ ) {
		nvrhi::BindingSetDesc probe;
		VK_Denoiser_Fill( p, vkDenoiseSignal_t(), probe );
		vkdn.layouts[p] = VK_LayoutFromSet( probe );
		vkdn.pipelines[p] = VK_CreateComputePipeline( VK_LoadShader( vkDenoiseShaders[p] ), vkdn.layouts[p] );
		if ( !vkdn.pipelines[p] ) {
			common->Warning( "Vulkan: denoiser pipeline %s failed, our own denoisers are used", vkDenoiseShaders[p] );
			return;
		}
	}
	vkdn.initialized = true;
}

/*
====================
VK_Denoiser_Shutdown
====================
*/
void VK_Denoiser_Shutdown( void ) {
	vkdn.initialized = false;
	for ( int i = 0; i < DENOISE_COUNT; i++ ) {
		vkdn.signals[i] = vkDenoiseSignal_t();
	}
	for ( int p = 0; p < DNP_COUNT; p++ ) {
		vkdn.pipelines[p] = nullptr;
		vkdn.layouts[p] = nullptr;
	}
}

/*
====================
VK_Denoiser_Active
====================
*/
bool VK_Denoiser_Active( denoiseSignal_t signal ) {
	return vkdn.initialized && ( r_vkDenoiser.GetInteger() == 1 || ( r_vkDenoiser.GetInteger() == 2 && signal != DENOISE_REFLECTIONS ) );
}

/*
====================
VK_Denoiser_Free

	Gives a signal's memory back when something else denoises it
====================
*/
void VK_Denoiser_Free( denoiseSignal_t signal ) {
	if ( vkdn.signals[signal].reprojected ) {
		vkdn.signals[signal] = vkDenoiseSignal_t();
	}
}

/*
====================
VK_Denoiser_EnsureTargets

	36 bytes per texel, 71 MB at 1080p
====================
*/
static void VK_Denoiser_EnsureTargets( vkDenoiseSignal_t &s, int width, int height ) {
	if ( s.reprojected && s.targetWidth == width && s.targetHeight == height ) {
		return;
	}
	if ( !s.constants ) {
		s.constants = VK_CreateConstants( "denoiser constants", sizeof( vkDenoiseConstants_t ) );
	}
	s.reprojected = VK_CreateImage( "denoiser reprojected", width, height, nvrhi::Format::RGBA16_FLOAT );
	s.prefiltered = VK_CreateImage( "denoiser prefiltered", width, height, nvrhi::Format::RGBA16_FLOAT );
	s.average = VK_CreateImage( "denoiser average", ( width + 7 ) / 8, ( height + 7 ) / 8, nvrhi::Format::RGBA16_FLOAT );
	s.change = VK_CreateImage( "denoiser change", ( width + 7 ) / 8, ( height + 7 ) / 8, nvrhi::Format::RGBA16_FLOAT );
	for ( int i = 0; i < 2; i++ ) {
		s.history[i] = VK_CreateImage( "denoiser history", width, height, nvrhi::Format::RGBA16_FLOAT );
		s.count[i] = VK_CreateImage( "denoiser frames", width, height, nvrhi::Format::R16_FLOAT );
	}
	s.targetWidth = width;
	s.targetHeight = height;
	s.haveHistory = false;
}

/*
====================
VK_Denoiser_SetCamera

	AMD's three matrices from what our shaders have to rebuild a position (VK_SetReconstruction). Everything is relative to
	this frame's camera: 32 bit floats are too coarse for a hundredth of a pixel at the far end of a level.
====================
*/
static void VK_Denoiser_SetCamera( vkDenoiseSignal_t &s ) {
	vkDenoiseConstants_t &c = s.frameConstants;
	const float *inv = s.in.invRows;	// rows of 4: ( ndc x, ndc y, 1 ) * distance -> position - camera
	idVec3 toRight, toTop, center;
	idMat3 toWorld;
	for ( int r = 0; r < 3; r++ ) {
		toRight[r] = inv[r * 4 + 0];
		toTop[r] = inv[r * 4 + 1];
		center[r] = inv[r * 4 + 2];
		toWorld[r].Set( toRight[r], toTop[r], center[r] );
	}
	// the camera's axes; view distance is measured along forward
	idVec3 right = toRight, forward = toRight.Cross( toTop );
	right.Normalize();
	forward.Normalize();
	if ( forward * center < 0.0f ) {
		forward = -forward;
	}
	const idVec3 up = forward.Cross( right );
	const idVec3 axis[3] = { right, up, forward };

	// column major, m[col * 4 + row]
	memset( c.invProjection, 0, sizeof( c.invProjection ) );
	memset( c.invView, 0, sizeof( c.invView ) );
	memset( c.prevViewProjection, 0, sizeof( c.prevViewProjection ) );
	for ( int r = 0; r < 3; r++ ) {
		c.invProjection[0 * 4 + r] = toRight * axis[r];
		c.invProjection[1 * 4 + r] = toTop * axis[r];
		c.invProjection[3 * 4 + r] = center * axis[r];
		for ( int col = 0; col < 3; col++ ) {
			c.invView[col * 4 + r] = axis[col][r];
		}
	}
	c.invProjection[2 * 4 + 3] = 1.0f;		// w = 1 / distance
	c.invView[3 * 4 + 3] = 1.0f;

	const idVec3 origin( s.in.viewOrigin[0], s.in.viewOrigin[1], s.in.viewOrigin[2] );
	idMat3 screen = toWorld;
	if ( !screen.InverseSelf() ) {
		screen.Identity();
		s.haveHistory = false;
	}
	const idMat3 &last = s.haveHistory ? s.lastScreen : screen;
	const idVec3 moved = s.haveHistory ? origin - s.lastOrigin : vec3_origin;
	const int rows[3] = { 0, 1, 3 };		// clip x, y and w
	for ( int r = 0; r < 3; r++ ) {
		for ( int col = 0; col < 3; col++ ) {
			c.prevViewProjection[col * 4 + rows[r]] = last[r][col] / VK_DENOISER_METERS;
		}
		c.prevViewProjection[3 * 4 + rows[r]] = last[r] * moved;
	}
	s.lastScreen = screen;
	s.lastOrigin = origin;
}

/*
====================
VK_Denoiser_Prepare

	While the passes of the view are built. Returns the image that will hold the result (rgb), NULL when it can't be done.
====================
*/
nvrhi::ITexture *VK_Denoiser_Prepare( denoiseSignal_t signal, const vkDenoiserInputs_t &in ) {
	if ( !VK_Denoiser_Active( signal ) ) {
		return NULL;
	}
	vkDenoiseSignal_t &s = vkdn.signals[signal];
	VK_Denoiser_EnsureTargets( s, in.signal->getDesc().width, in.signal->getDesc().height );
	s.haveHistory = s.haveHistory && in.history && s.historyWidth == in.width && s.historyHeight == in.height;
	s.in = in;
	s.cur ^= 1;

	vkDenoiseConstants_t &c = s.frameConstants;
	VK_Denoiser_SetCamera( s );
	c.size[0] = in.width;
	c.size[1] = in.height;
	c.size[2] = s.targetWidth;
	c.size[3] = s.targetHeight;
	c.pixel[0] = in.scale;
	c.pixel[1] = in.cell % in.scale;
	c.pixel[2] = in.cell / in.scale;
	c.pixel[3] = ( s.haveHistory ? VK_DENOISE_HISTORY : 0 ) | ( signal == DENOISE_PT_DIFFUSE ? VK_DENOISE_DIFFUSE : 0 )
		| ( r_vkDenoiserReact.GetBool() ? VK_DENOISE_REACT : 0 ) | ( r_vkDenoiserDark.GetBool() ? VK_DENOISE_DARK : 0 );
	c.params[0] = r_vkDenoiserLight.GetFloat();
	c.params[1] = VK_DENOISER_METERS;
	c.params[2] = r_vkDenoiserStability.GetFloat();
	c.params[3] = (float)r_vkDenoiserFrames.GetInteger();

	for ( int p = 0; p < DNP_COUNT; p++ ) {
		nvrhi::BindingSetDesc desc;
		VK_Denoiser_Fill( p, s, desc );
		if ( !VK_KeepSet( s.sets[p][s.cur], s.setDescs[p][s.cur], desc, vkdn.layouts[p] ) ) {
			s.haveHistory = false;
			return NULL;
		}
	}
	s.haveHistory = true;
	s.historyWidth = in.width;
	s.historyHeight = in.height;
	return s.history[s.cur];
}

/*
====================
VK_Denoiser_Dispatch

	Recorded on a worker thread
====================
*/
void VK_Denoiser_Dispatch( nvrhi::ICommandList *cmd, denoiseSignal_t signal ) {
	const vkDenoiseSignal_t &s = vkdn.signals[signal];
	cmd->writeBuffer( s.constants, &s.frameConstants, sizeof( s.frameConstants ) );
	for ( int p = 0; p < DNP_COUNT; p++ ) {
		nvrhi::ComputeState state;
		state.pipeline = vkdn.pipelines[p];
		state.bindings = { s.sets[p][s.cur] };
		cmd->setComputeState( state );
		cmd->dispatch( ( s.in.width + 7 ) / 8, ( s.in.height + 7 ) / 8 );
	}
}
