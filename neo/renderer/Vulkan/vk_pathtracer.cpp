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
// The path tracer of the Vulkan renderer (r_vkPathTracing, off by default): it replaces the deferred
// lighting, the GI final gather's use and the reflections of the main 3D view with one path per pixel and
// our own denoiser ("ray reconstruction" without NVIDIA's closed SDK). The visibility buffer, the material
// pass and everything after the lit image (composite with fog, forward surfaces, post chain) stay as they
// are. Per frame, at render resolution:
//
//   ReSTIR    light candidates from the world light grid, temporal reuse (reservoir of the same surface
//             last frame), spatial reuse (neighbors with a similar surface)
//   trace     the reservoir's light with one shadow ray; one indirect ray (diffuse or GGX specular), next
//             event estimation at the hits, 1 or 2 bounces, ended by the world radiance cache (multiple
//             bounces, SHaRC's idea) or the irradiance volumes
//             With r_vkPTReuse the indirect ray's path is shared as well: the best of this pixel's, last
//             frame's and the neighbors' (pt_reuse_common.glsl, after yuphin's Lumen, MIT)
//   denoise   temporal accumulation with moments (variance), a-trous wavelet filter (SVGF), demodulated
//             diffuse and specular signals. AMD's denoiser takes its place with r_vkDenoiser (vk_denoiser.cpp)
//   compose   into the lit image the deferred lighting pass would have written
//
// It needs the GI world (light grid, volumes, cache: r_vkGI) and the ray tracing world. Only the history
// view path traces; subviews and GUI 3D views keep the deferred lighting.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkPathTracing( "r_vkPathTracing", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path trace the main view's lighting (ReSTIR direct light, indirect bounces, own denoiser; Vulkan, needs r_vkGI)" );
idCVar r_vkPTBounces( "r_vkPTBounces", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "indirect bounces before the radiance cache ends a path", 1, 2 );
idCVar r_vkPTCandidates( "r_vkPTCandidates", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "light candidates per pixel (ReSTIR)", 1, 32 );
idCVar r_vkPTTemporal( "r_vkPTTemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "temporal reuse of the light reservoirs" );
idCVar r_vkPTHistory( "r_vkPTHistory", "20", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most samples a reused reservoir keeps, in multiples of this frame's candidates", 1.0f, 64.0f );
idCVar r_vkPTSpatial( "r_vkPTSpatial", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "spatial reuse of the light reservoirs" );
idCVar r_vkPTSpatialSamples( "r_vkPTSpatialSamples", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "neighbors merged by the spatial reuse", 1, 16 );
idCVar r_vkPTSpatialRadius( "r_vkPTSpatialRadius", "16", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "radius of the spatial reuse (pixels)", 1.0f, 64.0f );
idCVar r_vkPTCache( "r_vkPTCache", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "end paths at the world radiance cache where it has radiance" );
idCVar r_vkPTRayLength( "r_vkPTRayLength", "4096", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "length of the indirect rays (world units)" );
idCVar r_vkPTDenoise( "r_vkPTDenoise", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "denoise the path traced lighting (0 shows the raw samples)" );
idCVar r_vkPTFilterIterations( "r_vkPTFilterIterations", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "a-trous filter iterations of the denoiser", 0, 5 );
idCVar r_vkPTHistoryFrames( "r_vkPTHistoryFrames", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "most frames the denoiser accumulates", 1, 128 );
idCVar r_vkPTDiffuseAlpha( "r_vkPTDiffuseAlpha", "0.05", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "least share of a new frame in the diffuse history", 0.01f, 1.0f );
idCVar r_vkPTSpecularAlpha( "r_vkPTSpecularAlpha", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "least share of a new frame in the specular history (rough surfaces)", 0.01f, 1.0f );
idCVar r_vkPTPhiLuminance( "r_vkPTPhiLuminance", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "denoiser luminance edge stopping (standard deviations)" );
idCVar r_vkPTPhiNormal( "r_vkPTPhiNormal", "128", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "denoiser normal edge stopping (power of N.N)" );

// ReSTIR GI and ReSTIR PT, adapted from https://github.com/yuphin/Lumen
idCVar r_vkPTReuse( "r_vkPTReuse", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"pixels share the paths of their bounce light: 0 = each keeps its own, 1 = all but smooth reflections and near hits (ReSTIR GI), 2 = all (ReSTIR PT)", 0, 2 );
idCVar r_vkPTReuseTemporal( "r_vkPTReuseTemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "path reuse: keep good paths from the last frames" );
idCVar r_vkPTReuseHistory( "r_vkPTReuseHistory", "10", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"path reuse: a kept path counts as at most this many new ones; more = less noise, slower to follow changes", 1, 100 );
idCVar r_vkPTReuseCheck( "r_vkPTReuseCheck", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"path reuse: every this many frames a ray checks that a kept path's hit is still there", 1, 32 );
idCVar r_vkPTReuseNeighbors( "r_vkPTReuseNeighbors", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "path reuse: neighbors whose paths a pixel looks at, 0 = none", 0, 8 );
idCVar r_vkPTReuseRadius( "r_vkPTReuseRadius", "20", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "path reuse: how far away the neighbors may be (pixels)", 1.0f, 64.0f );
idCVar r_vkPTReuseRays( "r_vkPTReuseRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path reuse: ask with rays which neighbors see the chosen path; 0 = assume all do, faster, corners get a little too dark" );
idCVar r_vkPTReuseRoughness( "r_vkPTReuseRoughness", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"path reuse: reflections of smoother surfaces are traced again instead of sharing a hit", 0.0f, 1.0f );
idCVar r_vkPTReuseDistance( "r_vkPTReuseDistance", "8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"path reuse: hits nearer than this are traced again instead of shared (world units)", 0.0f, 256.0f );

idCVar r_vkPTAuto( "r_vkPTAuto", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path tracing uses fewer samples while the GPU needs more than 90% of r_vkPTAutoMs per frame, and hands over to the normal lighting when that isn't enough" );
idCVar r_vkPTAutoMs( "r_vkPTAutoMs", "16.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "GPU time per frame that r_vkPTAuto aims for", 4.0f, 100.0f );

static const int VK_PT_LOAD_OFF = 3;	// 0 = as set, 1 and 2 = fewer samples, 3 = the normal lighting

static struct vkPTLoad_t {
	int		load;
	int		frames;			// since the last step
	int		wait;			// frames of normal lighting before the next try
	float	ms;
} vkptLoad;

/*
====================
VK_PT_UpdateLoad

	Slower to come back each time: a room that is too much for the card must not flip between two kinds of lighting.
====================
*/
static int VK_PT_UpdateLoad( void ) {
	vkPTLoad_t &l = vkptLoad;
	if ( !r_vkPTAuto.GetBool() || VK_Graph_ResolutionHeld() ) {
		l = vkPTLoad_t();	// a benchmark compares equal work
		return 0;
	}
	if ( vkr.gpuFrameMs <= 0.0f ) {
		return l.load;
	}
	l.ms = l.ms > 0.0f ? l.ms + ( vkr.gpuFrameMs - l.ms ) * 0.15f : vkr.gpuFrameMs;
	l.frames++;
	const float target = r_vkPTAutoMs.GetFloat();
	if ( l.load == VK_PT_LOAD_OFF ) {
		if ( l.ms < target * 0.6f && l.frames > l.wait ) {
			l.load--;
			l.frames = 0;
		}
	} else if ( l.ms > target * 0.9f ) {
		if ( l.frames > 20 ) {
			l.load++;
			l.frames = 0;
			if ( l.load == VK_PT_LOAD_OFF ) {
				l.wait = idMath::ClampInt( 600, 7200, l.wait * 2 );
			}
		}
	} else if ( l.ms < target * 0.65f && l.load > 0 && l.frames > 180 ) {
		l.load--;
		l.frames = 0;
	}
	return l.load;
}

static const int VK_PT_MAX_ITERATIONS = 5;

// std140, mirrors PTConstants in pt_common.glsl
typedef struct {
	uint32_t	params[4];
	float		params2[4];
	float		denoise[4];
	uint32_t	denoise2[4];
	uint32_t	reuse[4];
	float		reuse2[4];
	float		prevInvRows[3][4];
	float		prevW0[4];
	float		prevViewOrigin[4];
} vkPTConstants_t;

const uint32_t VK_PT_HISTORY	= 1;
const uint32_t VK_PT_CACHE		= 2;
const uint32_t VK_PT_SPATIAL	= 4;
const uint32_t VK_PT_TEMPORAL	= 8;
const uint32_t VK_PT_VOLUMES	= 16;
const uint32_t VK_PT_DENOISE_HISTORY	= 32;

// REUSE_* in pt_reuse_common.glsl, and the size of a PackedPath
const uint32_t VK_PT_REUSE_REPLAY	= 1;
const uint32_t VK_PT_REUSE_ASK		= 2;
const uint32_t VK_PT_REUSE_SPATIAL	= 4;
const uint32_t VK_PT_REUSE_TEMPORAL	= 8;
const int VK_PT_PATH_BYTES			= 32;

enum {
	PTP_RESTIR,
	PTP_SPATIAL,
	PTP_TRACE,
	PTP_REUSE_TRACE,	// these two instead of PTP_TRACE
	PTP_REUSE_SPATIAL,
	PTP_TEMPORAL,
	PTP_ATROUS,		// variant: iteration * 2 + parity
	PTP_COMPOSE,	// variant: final source * 2 + parity
	PTP_COUNT
};

static const int VK_PT_VARIANTS = VK_PT_MAX_ITERATIONS * 2 + 2;

typedef struct {
	const char *					shader;
	bool							bindless;
	int								pushBytes;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_PT_VARIANTS];
	nvrhi::BindingSetDesc			setDescs[VK_PT_VARIANTS];
} vkPTPass_t;

static struct {
	bool							initialized;
	vkPTPass_t						passes[PTP_COUNT];
	nvrhi::BufferHandle				constants;

	// render resolution targets (window size)
	nvrhi::BufferHandle				resInitial, resFinal[2];
	nvrhi::BufferHandle				paths[2];		// while r_vkPTReuse is on
	nvrhi::TextureHandle			guide[2], noisyD, noisyS, accD, accS, pingD[2], pingS[2], histD[2], histS[2], moments[2], length[2];
	int								targetWidth, targetHeight;

	// this view (main thread -> recording thread)
	vkPathTracerInputs_t			in;
	vkPTConstants_t					frameConstants;
	int								cur;
	int								iterations;
	bool							denoise;
	nvrhi::ITexture *				ffxD, *ffxS;	// where AMD's denoiser leaves its result, NULL: our own does it
	int								width, height;

	// history
	uint64_t						historySerial;
	int								historyWidth, historyHeight;
	bool							historyDenoised;

	bool							reuse;
	bool							historyReused;
	float							prevInvRows[3][4], prevW0[4], prevViewOrigin[4];	// of the last path traced frame
} vkpt;

/*
================================================================================================

	Binding sets

================================================================================================
*/

/*
====================
VK_PT_Common
====================
*/
static void VK_PT_Common( nvrhi::BindingSetDesc &d, bool scene ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpt.in.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkpt.constants ) );
	VK_GI_WorldItems( d );	// GI constants (slot 1), surfaces, volumes, radiance cache
	VK_Refl_GBufferItems( d );
	if ( scene ) {
		VK_AddSceneItems( d, vkpt.in.tlas );
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkpt.in.lights ) );
		VK_GI_LightGridItems( d );	// slot 21
		VK_AddSamplers( d );
	}
}

/*
====================
VK_PT_Fill
====================
*/
static void VK_PT_Fill( int pass, int variant, nvrhi::BindingSetDesc &d ) {
	const int cur = variant & 1, prev = cur ^ 1;
	const vkPTPass_t &p = vkpt.passes[pass];
	VK_PT_Common( d, p.bindless );
	if ( p.pushBytes > 0 ) {
		d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, p.pushBytes ) );
	}
	switch ( pass ) {
		case PTP_RESTIR:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkpt.guide[prev] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[prev] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 10, vkpt.resInitial ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 11, vkpt.guide[cur] ) );
			break;
		case PTP_SPATIAL:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resInitial ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 10, vkpt.resFinal[cur] ) );
			break;
		case PTP_TRACE:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, vkpt.noisyD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkpt.noisyS ) );
			break;
		case PTP_REUSE_TRACE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkpt.guide[prev] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, vkpt.noisyD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkpt.noisyS ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 20, vkpt.paths[cur] ) );
			break;
		case PTP_REUSE_SPATIAL:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, vkpt.noisyD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkpt.noisyS ) );
			break;
		case PTP_TEMPORAL:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkpt.guide[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25, vkpt.noisyD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkpt.noisyS ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 27, vkpt.histD[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkpt.histS[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 29, vkpt.moments[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 30, vkpt.length[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 14, vkpt.accD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 15, vkpt.accS ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 16, vkpt.moments[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 17, vkpt.length[cur] ) );
			break;
		case PTP_ATROUS: {
			const int iteration = variant >> 1;
			nvrhi::ITexture *inD = iteration == 0 ? vkpt.accD.Get() : vkpt.pingD[( iteration - 1 ) & 1].Get();
			nvrhi::ITexture *inS = iteration == 0 ? vkpt.accS.Get() : vkpt.pingS[( iteration - 1 ) & 1].Get();
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 31, inD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 32, inS ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 14, vkpt.pingD[iteration & 1] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 15, vkpt.pingS[iteration & 1] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 18, vkpt.histD[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 19, vkpt.histS[cur] ) );
			break;
		}
		case PTP_COMPOSE: {
			// source: 0 raw samples, 1 temporal accumulation, 2 + n the n-th a-trous output
			const int source = variant >> 1;
			nvrhi::ITexture *d0 = vkpt.ffxD ? vkpt.ffxD : source == 0 ? vkpt.noisyD.Get() : source == 1 ? vkpt.accD.Get() : vkpt.pingD[( source - 2 ) & 1].Get();
			nvrhi::ITexture *s0 = vkpt.ffxS ? vkpt.ffxS : source == 0 ? vkpt.noisyS.Get() : source == 1 ? vkpt.accS.Get() : vkpt.pingS[( source - 2 ) & 1].Get();
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 8, VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 31, d0 ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 32, s0 ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpt.in.litImage ) );
			break;
		}
	}
}

/*
====================
VK_PT_Set
====================
*/
static nvrhi::IBindingSet *VK_PT_Set( int pass, int variant ) {
	vkPTPass_t &p = vkpt.passes[pass];
	nvrhi::BindingSetDesc desc;
	VK_PT_Fill( pass, variant, desc );
	return VK_KeepSet( p.sets[variant], p.setDescs[variant], desc, p.layout );
}

/*
====================
VK_PT_ForgetSets
====================
*/
static void VK_PT_ForgetSets( void ) {
	for ( int p = 0; p < PTP_COUNT; p++ ) {
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			vkpt.passes[p].sets[i] = nullptr;
			vkpt.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
		}
	}
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_PT_SetupPass
====================
*/
static void VK_PT_SetupPass( int index, const char *shader, bool bindless, int pushBytes ) {
	vkPTPass_t &pass = vkpt.passes[index];
	pass.shader = shader;
	pass.bindless = bindless;
	pass.pushBytes = pushBytes;
	nvrhi::ShaderHandle cs = VK_LoadShader( shader );
	if ( !cs ) {
		return;
	}
	// the layout comes from a description of the set (only slots and types count, resources may be missing)
	const vkPathTracerInputs_t saved = vkpt.in;
	memset( &vkpt.in, 0, sizeof( vkpt.in ) );
	nvrhi::BindingSetDesc probe;
	VK_PT_Fill( index, 2, probe );
	vkpt.in = saved;
	pass.layout = VK_LayoutFromSet( probe );
	pass.pipeline = VK_CreateComputePipeline( cs, pass.layout, bindless );
}

/*
====================
VK_PT_Init
====================
*/
void VK_PT_Init( void ) {
	vkpt.initialized = false;
	vkpt.targetWidth = vkpt.targetHeight = 0;
	vkpt.historySerial = 0;
	vkpt.historyWidth = vkpt.historyHeight = 0;
	vkpt.historyDenoised = false;
	vkpt.historyReused = false;
	vkpt.cur = 0;
	memset( &vkpt.in, 0, sizeof( vkpt.in ) );
	if ( !vkr.rayQuery ) {
		return;
	}
	VK_PT_SetupPass( PTP_RESTIR, "pt_restir.comp", true, 0 );
	VK_PT_SetupPass( PTP_SPATIAL, "pt_spatial.comp", true, 0 );
	VK_PT_SetupPass( PTP_TRACE, "pt_trace.comp", true, 0 );
	VK_PT_SetupPass( PTP_REUSE_TRACE, "pt_reuse_trace.comp", true, 0 );
	VK_PT_SetupPass( PTP_REUSE_SPATIAL, "pt_reuse_spatial.comp", true, 0 );
	VK_PT_SetupPass( PTP_TEMPORAL, "pt_temporal.comp", false, 0 );
	VK_PT_SetupPass( PTP_ATROUS, "pt_atrous.comp", false, 16 );
	VK_PT_SetupPass( PTP_COMPOSE, "pt_compose.comp", false, 0 );
	for ( int p = 0; p < PTP_COUNT; p++ ) {
		if ( !vkpt.passes[p].pipeline ) {
			common->Warning( "Vulkan: path tracing pipeline %s failed, path tracing is off", vkpt.passes[p].shader );
			return;
		}
	}
	vkpt.constants = VK_CreateConstants( "path tracing constants", sizeof( vkPTConstants_t ) );
	vkpt.initialized = true;
}

/*
====================
VK_PT_Shutdown
====================
*/
void VK_PT_Shutdown( void ) {
	vkpt.initialized = false;
	// the last view's inputs are raw pointers to resources of other modules,
	// which vid_restart destroys. The probe sets that Init() builds read them (BindingSetItem::ConstantBuffer
	// asks the buffer for its description), so a stale pointer crashed the second Init().
	memset( &vkpt.in, 0, sizeof( vkpt.in ) );
	VK_PT_ForgetSets();
	for ( int p = 0; p < PTP_COUNT; p++ ) {
		vkpt.passes[p].pipeline = nullptr;
		vkpt.passes[p].layout = nullptr;
	}
	vkpt.constants = nullptr;
	vkpt.ffxD = vkpt.ffxS = NULL;
	vkpt.resInitial = vkpt.resFinal[0] = vkpt.resFinal[1] = nullptr;
	vkpt.paths[0] = vkpt.paths[1] = nullptr;
	vkpt.noisyD = vkpt.noisyS = vkpt.accD = vkpt.accS = nullptr;
	for ( int i = 0; i < 2; i++ ) {
		vkpt.guide[i] = vkpt.pingD[i] = vkpt.pingS[i] = vkpt.histD[i] = vkpt.histS[i] = vkpt.moments[i] = vkpt.length[i] = nullptr;
	}
	vkpt.targetWidth = vkpt.targetHeight = 0;
	memset( &vkpt.in, 0, sizeof( vkpt.in ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

/*
====================
VK_PT_Reservoirs
====================
*/
static nvrhi::BufferHandle VK_PT_Reservoirs( const char *name, int bytes = 16 ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = (uint64_t)Max( vkr.width, 1 ) * Max( vkr.height, 1 ) * bytes;
	desc.structStride = bytes;
	desc.canHaveUAVs = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

/*
====================
VK_PT_EnsureTargets
====================
*/
static void VK_PT_EnsureTargets( void ) {
	if ( vkpt.resInitial && vkpt.targetWidth == vkr.width && vkpt.targetHeight == vkr.height ) {
		return;
	}
	vkpt.resInitial = VK_PT_Reservoirs( "light reservoirs" );
	vkpt.resFinal[0] = VK_PT_Reservoirs( "light reservoirs 0" );
	vkpt.resFinal[1] = VK_PT_Reservoirs( "light reservoirs 1" );
	vkpt.noisyD = VK_CreateImage( "path traced diffuse", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpt.noisyS = VK_CreateImage( "path traced specular", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	for ( int i = 0; i < 2; i++ ) {
		vkpt.guide[i] = VK_CreateImage( "path tracing guide", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	}
	vkpt.targetWidth = vkr.width;
	vkpt.targetHeight = vkr.height;
	vkpt.historySerial = 0;
	vkpt.paths[0] = vkpt.paths[1] = nullptr;	// the window has a new size
	vkpt.accD = nullptr;
}

/*
====================
VK_PT_EnsureDenoiser

	The images of our own denoiser, 100 bytes per pixel, 198 MB at 1080p. Not there while AMD's does the work.
====================
*/
static void VK_PT_EnsureDenoiser( bool wanted ) {
	if ( wanted == ( vkpt.accD != nullptr ) ) {
		return;
	}
	vkpt.historyDenoised = false;
	if ( !wanted ) {
		vkpt.accD = vkpt.accS = nullptr;
		for ( int i = 0; i < 2; i++ ) {
			vkpt.pingD[i] = vkpt.pingS[i] = vkpt.histD[i] = vkpt.histS[i] = vkpt.moments[i] = vkpt.length[i] = nullptr;
		}
		// the binding sets would keep the memory
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			for ( int p = PTP_TEMPORAL; p <= PTP_COMPOSE; p++ ) {
				vkpt.passes[p].sets[i] = nullptr;
				vkpt.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
			}
		}
		return;
	}
	vkpt.accD = VK_CreateImage( "accumulated diffuse", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpt.accS = VK_CreateImage( "accumulated specular", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	for ( int i = 0; i < 2; i++ ) {
		vkpt.pingD[i] = VK_CreateImage( "filtered diffuse", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkpt.pingS[i] = VK_CreateImage( "filtered specular", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkpt.histD[i] = VK_CreateImage( "diffuse history", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkpt.histS[i] = VK_CreateImage( "specular history", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkpt.moments[i] = VK_CreateImage( "denoiser moments", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkpt.length[i] = VK_CreateImage( "denoiser history length", vkr.width, vkr.height, nvrhi::Format::R16_FLOAT );
	}
}

/*
====================
VK_PT_PrepareFfx

	Hands the light over to AMD's denoiser. False: our own has to do it.
====================
*/
static bool VK_PT_PrepareFfx( bool history ) {
	vkpt.ffxD = vkpt.ffxS = NULL;
	if ( !vkpt.denoise || !VK_Denoiser_Active( DENOISE_PT_DIFFUSE ) ) {
		VK_Denoiser_Free( DENOISE_PT_DIFFUSE );
		VK_Denoiser_Free( DENOISE_PT_SPECULAR );
		return false;
	}
	vkDenoiserInputs_t in;
	memset( &in, 0, sizeof( in ) );
	in.guide = vkpt.guide[vkpt.cur];
	in.prevGuide = vkpt.guide[vkpt.cur ^ 1];
	in.width = vkpt.width;
	in.height = vkpt.height;
	in.scale = 1;
	in.history = history;
	in.invRows = vkpt.in.invRows;
	in.viewOrigin = vkpt.in.viewOrigin;
	in.signal = vkpt.noisyD;
	nvrhi::ITexture *diffuse = VK_Denoiser_Prepare( DENOISE_PT_DIFFUSE, in );
	in.signal = vkpt.noisyS;
	nvrhi::ITexture *specular = VK_Denoiser_Prepare( DENOISE_PT_SPECULAR, in );
	if ( !diffuse || !specular ) {
		return false;
	}
	vkpt.ffxD = diffuse;
	vkpt.ffxS = specular;
	return true;
}

/*
====================
VK_PT_EnsurePaths

	64 bytes per pixel, 127 MB at 1080p, that only its users pay for
====================
*/
static void VK_PT_EnsurePaths( void ) {
	if ( vkpt.reuse == ( vkpt.paths[0] != nullptr ) ) {
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		vkpt.paths[i] = vkpt.reuse ? VK_PT_Reservoirs( "shared paths", VK_PT_PATH_BYTES ) : nullptr;
	}
	vkpt.historyReused = false;
	if ( !vkpt.reuse ) {
		// the binding sets would keep the memory
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			for ( int p = PTP_REUSE_TRACE; p <= PTP_REUSE_SPATIAL; p++ ) {
				vkpt.passes[p].sets[i] = nullptr;
				vkpt.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
			}
		}
	}
}

/*
================================================================================================

	Pass (recorded on a worker thread)

================================================================================================
*/

/*
====================
VK_PT_Dispatch
====================
*/
static void VK_PT_Dispatch( nvrhi::ICommandList *cmd, int pass, int variant, bool bindless, const void *push = NULL, int pushBytes = 0 ) {
	nvrhi::IBindingSet *set = VK_PT_Set( pass, variant );
	if ( !set ) {
		return;
	}
	nvrhi::ComputeState state;
	state.pipeline = vkpt.passes[pass].pipeline;
	state.bindings = { set };
	if ( bindless ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	if ( push ) {
		cmd->setPushConstants( push, pushBytes );
	}
	cmd->dispatch( ( vkpt.width + 7 ) / 8, ( vkpt.height + 7 ) / 8 );
}

/*
====================
VK_PT_Pass
====================
*/
static void VK_PT_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkpt.constants, &vkpt.frameConstants, sizeof( vkpt.frameConstants ) );
	const int cur = vkpt.cur;
	VK_PT_Dispatch( cmd, PTP_RESTIR, cur, true );
	VK_PT_Dispatch( cmd, PTP_SPATIAL, cur, true );
	if ( vkpt.reuse ) {
		VK_PT_Dispatch( cmd, PTP_REUSE_TRACE, cur, true );
		VK_PT_Dispatch( cmd, PTP_REUSE_SPATIAL, cur, true );
	} else {
		VK_PT_Dispatch( cmd, PTP_TRACE, cur, true );
	}
	int source = 0;
	if ( vkpt.ffxD ) {
		VK_Denoiser_Dispatch( cmd, DENOISE_PT_DIFFUSE );
		VK_Denoiser_Dispatch( cmd, DENOISE_PT_SPECULAR );
	} else if ( vkpt.denoise ) {
		VK_PT_Dispatch( cmd, PTP_TEMPORAL, cur, false );
		source = 1;
		if ( vkpt.iterations == 0 ) {
			// no a-trous pass writes the history: the accumulation itself is next frame's history
			cmd->copyTexture( vkpt.histD[cur], nvrhi::TextureSlice(), vkpt.accD, nvrhi::TextureSlice() );
			cmd->copyTexture( vkpt.histS[cur], nvrhi::TextureSlice(), vkpt.accS, nvrhi::TextureSlice() );
		}
		for ( int i = 0; i < vkpt.iterations; i++ ) {
			int push[4] = { 1 << i, i == 0 ? 1 : 0, 0, 0 };
			VK_PT_Dispatch( cmd, PTP_ATROUS, i * 2 + cur, false, push, sizeof( push ) );
			source = 2 + i;
		}
	}
	// compose variants: the source's index into the ping-pong chain matters only by parity past the first two
	const int composeSource = source < 2 ? source : 2 + ( ( source - 2 ) & 1 );
	VK_PT_Dispatch( cmd, PTP_COMPOSE, composeSource * 2 + cur, false );
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

/*
====================
VK_PT_AddPasses
====================
*/
bool VK_PT_AddPasses( const viewDef_t *view, const vkPathTracerInputs_t &in ) {
	if ( !vkpt.initialized || !r_vkPathTracing.GetBool() || R_Stats_Eyes() > 0 || !VK_Backend_IsHistoryView() || !VK_GI_Active()
		|| !in.tlasReal || !in.lights || !in.litImage || in.renderWidth <= 0 || in.renderHeight <= 0 ) {
		vkpt.historySerial = 0;
		return false;
	}
	const int load = VK_PT_UpdateLoad();
	if ( load == VK_PT_LOAD_OFF ) {
		vkpt.historySerial = 0;
		return false;
	}
	VK_PT_EnsureTargets();
	vkpt.reuse = r_vkPTReuse.GetInteger() > 0;
	VK_PT_EnsurePaths();
	vkpt.in = in;
	vkpt.width = Min( in.renderWidth, vkpt.targetWidth );
	vkpt.height = Min( in.renderHeight, vkpt.targetHeight );
	vkpt.cur ^= 1;
	vkpt.denoise = r_vkPTDenoise.GetBool();
	vkpt.iterations = vkpt.denoise ? idMath::ClampInt( 0, VK_PT_MAX_ITERATIONS, r_vkPTFilterIterations.GetInteger() ) : 0;

	// last frame's reservoirs and history: same size, path traced the frame before; the denoiser's history
	// also needs the a-trous pass that writes it
	const bool history = vkpt.historySerial != 0 && vkpt.historySerial + 1 == vkr.frameSerial
		&& vkpt.historyWidth == vkpt.width && vkpt.historyHeight == vkpt.height;
	const bool ffx = VK_PT_PrepareFfx( history );
	VK_PT_EnsureDenoiser( vkpt.denoise && !ffx );

	vkPTConstants_t &c = vkpt.frameConstants;
	memset( &c, 0, sizeof( c ) );
	c.params[0] = (uint32_t)vkr.frameSerial;
	c.params[1] = (uint32_t)idMath::ClampInt( 1, load ? 1 : 2, r_vkPTBounces.GetInteger() );
	c.params[2] = ( history ? VK_PT_HISTORY : 0 )
		| ( r_vkPTCache.GetBool() ? VK_PT_CACHE : 0 )
		| ( r_vkPTSpatial.GetBool() ? VK_PT_SPATIAL : 0 )
		| ( r_vkPTTemporal.GetBool() ? VK_PT_TEMPORAL : 0 )
		| ( VK_GI_VolumesValid() ? VK_PT_VOLUMES : 0 );
	c.params[3] = (uint32_t)idMath::ClampInt( 1, 32, r_vkPTCandidates.GetInteger() >> load );
	c.params2[0] = r_vkPTRayLength.GetFloat();
	c.params2[1] = r_vkPTHistory.GetFloat();
	c.params2[2] = r_vkPTSpatialRadius.GetFloat();
	c.params2[3] = (float)idMath::ClampInt( 1, 16, r_vkPTSpatialSamples.GetInteger() >> load );
	c.denoise[0] = r_vkPTDiffuseAlpha.GetFloat();
	c.denoise[1] = r_vkPTSpecularAlpha.GetFloat();
	c.denoise[2] = r_vkPTPhiLuminance.GetFloat();
	c.denoise[3] = r_vkPTPhiNormal.GetFloat();
	c.denoise2[0] = (uint32_t)idMath::ClampInt( 1, 128, r_vkPTHistoryFrames.GetInteger() );
	c.denoise2[1] = (uint32_t)vkpt.iterations;
	// the denoiser's history exists when last frame denoised (the reservoirs' history doesn't need that)
	if ( history && vkpt.historyDenoised ) {
		c.params[2] |= VK_PT_DENOISE_HISTORY;
	}

	if ( vkpt.reuse ) {
		const int neighbors = r_vkPTReuseNeighbors.GetInteger() >> load;
		c.reuse[0] = ( r_vkPTReuse.GetInteger() > 1 ? VK_PT_REUSE_REPLAY : 0 )
			| ( r_vkPTReuseRays.GetBool() ? VK_PT_REUSE_ASK : 0 )
			| ( neighbors > 0 ? VK_PT_REUSE_SPATIAL : 0 )
			| ( r_vkPTReuseTemporal.GetBool() && vkpt.historyReused ? VK_PT_REUSE_TEMPORAL : 0 );
		c.reuse[1] = (uint32_t)neighbors;
		c.reuse[2] = (uint32_t)idMath::ClampInt( 1, 100, r_vkPTReuseHistory.GetInteger() );
		c.reuse[3] = (uint32_t)idMath::ClampInt( 1, 32, r_vkPTReuseCheck.GetInteger() );
		c.reuse2[0] = r_vkPTReuseRoughness.GetFloat();
		c.reuse2[1] = r_vkPTReuseDistance.GetFloat();
		c.reuse2[2] = r_vkPTReuseRadius.GetFloat();
		memcpy( c.prevInvRows, vkpt.prevInvRows, sizeof( c.prevInvRows ) );
		memcpy( c.prevW0, vkpt.prevW0, sizeof( c.prevW0 ) );
		memcpy( c.prevViewOrigin, vkpt.prevViewOrigin, sizeof( c.prevViewOrigin ) );
	}
	memcpy( vkpt.prevInvRows, in.invRows, sizeof( vkpt.prevInvRows ) );
	memcpy( vkpt.prevW0, in.w0, sizeof( vkpt.prevW0 ) );
	memcpy( vkpt.prevViewOrigin, in.viewOrigin, sizeof( vkpt.prevViewOrigin ) );
	vkpt.historyReused = vkpt.reuse;

	const int pass = VK_Graph_AddPass( "path tracing", VKQ_GRAPHICS, VK_PT_Pass, NULL );
	if ( in.tlasPass >= 0 ) {
		VK_Graph_DependsOn( pass, in.tlasPass );
	}
	VK_Graph_DependsOn( pass, in.giPass );

	vkpt.historySerial = vkr.frameSerial;
	vkpt.historyWidth = vkpt.width;
	vkpt.historyHeight = vkpt.height;
	vkpt.historyDenoised = vkpt.denoise && !ffx;
	return true;
}
