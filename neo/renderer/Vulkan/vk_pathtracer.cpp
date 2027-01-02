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
//   glow      the light of glowing surfaces, each triangle a light (r_vkGlowLights, vk_glow.cpp)
//   denoise   temporal accumulation with moments (variance), a-trous wavelet filter (SVGF), demodulated
//             diffuse and specular signals. AMD's denoiser takes its place with r_vkDenoiser (vk_denoiser.cpp)
//   compose   into the lit image the deferred lighting pass would have written
//
// Faster, each on its own switch:
//   r_vkPTHalfRes       the passes before the denoiser trace one pixel of every 2 x 2 block, a different one each frame (the
//                       "grid" of pt_common.glsl), and pt_upsample.comp fills the picture for the denoiser
//   r_vkPTPairs         the neighbors that share paths are partners by a table, with one ray a partner and the light of all
//                       their paths (pt_pair_common.glsl, after "ReSTIR PT Enhanced", Lin, Kettunen and Wyman 2026), with the
//                       paper's reconnection test (r_vkPTReuseFootprint) and its map of repeated paths (r_vkPTReuseRepeats)
//   r_vkPTSortRays      the trace pass runs as a ray generation shader that sorts its rays by what they hit before shading
//                       them (shader execution reordering, RTX 40 and newer). Neither was faster on a real card, see their cvars
// r_vkPassTimes lists the steps (PT lights, PT trace, PT share, PT glow, PT rebuild, PT denoise).
//
// It needs the GI world (light grid, volumes, cache: r_vkGI) and the ray tracing world. Only the history
// view path traces; subviews and GUI 3D views keep the deferred lighting.

#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkPathTracing( "r_vkPathTracing", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path trace the main view's lighting (ReSTIR direct light, indirect bounces, own denoiser; Vulkan, needs r_vkGI)" );
idCVar r_vkPTBounces( "r_vkPTBounces", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "indirect bounces before the radiance cache ends a path", 1, 2 );
idCVar r_vkPTCandidates( "r_vkPTCandidates", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "light candidates per pixel (ReSTIR)", 1, 32 );
idCVar r_vkPTTemporal( "r_vkPTTemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "temporal reuse of the light reservoirs" );
idCVar r_vkPTNewLights( "r_vkPTNewLights", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "a lamp that comes on or flickers is at full strength at once: the reservoirs it reaches forget what is older than it. 0 = it fades in over r_vkPTHistory frames, as before" );
idCVar r_vkPTLostLights( "r_vkPTLostLights", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "a room is at its new brightness at once when a strong lamp goes out, dims or moves on. 0 = its weaker lamps shine too brightly for r_vkPTHistory frames, as before" );
idCVar r_vkPTHistory( "r_vkPTHistory", "20", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most samples a reused reservoir keeps, in multiples of this frame's candidates", 1.0f, 64.0f );
idCVar r_vkPTSpatial( "r_vkPTSpatial", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "spatial reuse of the light reservoirs" );
idCVar r_vkPTSpatialSamples( "r_vkPTSpatialSamples", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "neighbors merged by the spatial reuse", 1, 16 );
idCVar r_vkPTSpatialRadius( "r_vkPTSpatialRadius", "16", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "radius of the spatial reuse (pixels)", 1.0f, 64.0f );
idCVar r_vkPTCache( "r_vkPTCache", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "end paths at the world radiance cache where it has radiance" );
idCVar r_vkPTRayLength( "r_vkPTRayLength", "4096", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "length of the indirect rays (world units)" );
idCVar r_vkPTGlowBright( "r_vkPTGlowBright", "12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"path tracing: how many times brighter than its picture a sign, panel or screen looks, with a halo around it (r_vkBloom); 1 = as its picture", 1.0f, 16.0f );
idCVar r_vkPTMetalMirror( "r_vkPTMetalMirror", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much more metal with a roughness map mirrors than its dark paint would; 0 = as painted, 1 = like a polished mirror", 0.0f, 1.0f );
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
idCVar r_vkPTReuseMIS( "r_vkPTReuseMIS", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"path reuse: how last frame's path and this frame's are weighted. 0 = by sample counts, 1 = by what each frame could find (less noise on shiny surfaces and fewer dark edges in motion, no rays), 2 = and a ray per pixel asks what last frame could find", 0, 2 );
idCVar r_vkPTReuseCompact( "r_vkPTReuseCompact", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path reuse with r_vkPTReuse 2: pixels that trace whole paths while sharing are done in a pass of their own, so that the others of their group on the graphics card don't wait for them. 0 = one pass, as before" );
idCVar r_vkPTDualMotion( "r_vkPTDualMotion", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path tracing: a surface that has just come out from behind a monster, a door or an edge takes over the paths of the strip beside it instead of starting from nothing (dual motion vectors). 0 = as before" );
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

// Not saved and not in the menu, like r_vkPTSortRays below: on an RTX 4060 Ti the sharing took 43 ms with pairs and 5 without.
// Their former names, r_vkPTReusePaired and r_vkPTSort, were saved as on by players who tried them, and must not come back.
idCVar r_vkPTPairs( "r_vkPTPairs", "0", CVAR_RENDERER | CVAR_BOOL,
	"path reuse: neighbors are partners by a table and every pixel shows the light of all their paths, with one ray a partner; "
	"0 = each pixel picks its own neighbors and shows one of their paths, with one ray more (as before)" );
idCVar r_vkPTReuseKeep( "r_vkPTReuseKeep", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"paired path reuse: a pixel starts the next frame from a path it took from its partners instead of from its own (experimental)" );
idCVar r_vkPTReuseFootprint( "r_vkPTReuseFootprint", "0.02", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"paired path reuse: a hit is shared when one ray stands for this many hundredths of a pixel's area at it; 0 = by r_vkPTReuseDistance", 0.0f, 10.0f );
idCVar r_vkPTReuseRepeats( "r_vkPTReuseRepeats", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"paired path reuse: where many pixels hold a copy of the same path it is kept for a shorter time, against blotches" );
idCVar r_vkPTReuseRepeatsHistory( "r_vkPTReuseRepeatsHistory", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"paired path reuse: what a kept path counts for where all pixels around hold a copy (r_vkPTReuseHistory where none does)", 1.0f, 100.0f );
idCVar r_vkPTReuseRepeatsPower( "r_vkPTReuseRepeatsPower", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"paired path reuse: how soon copies shorten the time a path is kept; 1 = in step with their number, less = at the first few", 0.01f, 1.0f );
idCVar r_vkPTHalfRes( "r_vkPTHalfRes", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"path tracing traces one pixel of four and fills in the rest: 0 = never, 1 = always, 2 = while the GPU needs more than 90% of r_vkPTAutoMs (needs r_vkPTAuto)", 0, 2 );

// for tests only: frames took about 90 ms on an RTX 4060 Ti while it sorted, the unsorted trace step takes 3
idCVar r_vkPTSortRays( "r_vkPTSortRays", "0", CVAR_RENDERER | CVAR_INTEGER,
	"path tracing lets the card sort its rays by what they hit before it shades them (shader execution reordering): 0 = no, "
	"1 = where the card sorts (RTX 40 and newer), 2 = the same shaders without sorting (to compare, any card with ray generation shaders)", 0, 2 );

idCVar r_vkPTAuto( "r_vkPTAuto", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path tracing uses fewer samples while the GPU needs more than 90% of r_vkPTAutoMs per frame, and hands over to the normal lighting when that isn't enough" );
idCVar r_vkPTAutoMs( "r_vkPTAutoMs", "16.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "GPU time per frame that r_vkPTAuto aims for", 4.0f, 100.0f );

extern idCVar r_vkGlowLights;

static const int VK_PT_LOAD_OFF = 3;	// 0 = as set, 1 and 2 = fewer samples, 3 = the normal lighting

static struct vkPTLoad_t {
	int		load;
	int		frames;			// since the last step
	int		wait;			// frames of normal lighting before the next try
	int		stuck;			// frames in a row that took far too long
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
	// Going down step by step takes 20 frames each. Where a frame takes several times too long that is seconds of standstill,
	// again at every try, and fewer samples wouldn't save it. One or two such frames are a hitch and not the path tracer.
	l.stuck = l.load < VK_PT_LOAD_OFF && vkr.gpuFrameMs > target * 2.5f ? l.stuck + 1 : 0;
	if ( l.stuck >= 3 ) {
		l.load = VK_PT_LOAD_OFF;
		l.frames = 0;
		l.stuck = 0;
		l.ms = 0.0f;		// what those frames took says nothing about the normal lighting
		l.wait = idMath::ClampInt( 1800, 7200, l.wait * 4 );
		return l.load;
	}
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
static const int VK_PT_MAX_LINKS = 4;	// PT_MAX_LINKS in pt_common.glsl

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
	uint32_t	grid[4];
	uint32_t	gridSize[4];
	uint32_t	pair[4];
	float		pair2[4];
	uint32_t	links[VK_PT_MAX_LINKS][4];
	float		lostMins[4];
	float		lostMaxs[4];
} vkPTConstants_t;

const uint32_t VK_PT_HISTORY	= 1;
const uint32_t VK_PT_CACHE		= 2;
const uint32_t VK_PT_SPATIAL	= 4;
const uint32_t VK_PT_TEMPORAL	= 8;
const uint32_t VK_PT_VOLUMES	= 16;
const uint32_t VK_PT_DENOISE_HISTORY	= 32;
const uint32_t VK_PT_NEW_LIGHTS	= 64;
const uint32_t VK_PT_DUAL		= 128;
const uint32_t VK_PT_LOST_LIGHTS	= 256;

// REUSE_* in pt_reuse_common.glsl, and the size of a PackedPath
const uint32_t VK_PT_REUSE_REPLAY	= 1;
const uint32_t VK_PT_REUSE_ASK		= 2;
const uint32_t VK_PT_REUSE_SPATIAL	= 4;
const uint32_t VK_PT_REUSE_TEMPORAL	= 8;
const uint32_t VK_PT_REUSE_MIS		= 16;
const uint32_t VK_PT_REUSE_MIS_RAYS	= 32;
const uint32_t VK_PT_REUSE_COMPACT	= 64;
const int VK_PT_PATH_BYTES			= 32;

// PAIR_* in pt_common.glsl
const uint32_t VK_PT_PAIR_FOOTPRINT	= 1;
const uint32_t VK_PT_PAIR_KEEP		= 2;
const uint32_t VK_PT_PAIR_REPEATS	= 4;

enum {
	PTP_RESTIR,
	PTP_SPATIAL,
	PTP_TRACE,
	PTP_REUSE_TRACE,	// these two instead of PTP_TRACE
	PTP_REUSE_SPATIAL,
	PTP_REUSE_HEAVY,	// pt_reuse_spatial.comp over the list of cells that trace paths (r_vkPTReuseCompact)
	PTP_PAIR_SHIFT,		// these two instead of PTP_REUSE_SPATIAL
	PTP_PAIR_RESOLVE,
	PTP_REPEATS,
	PTP_GLOW,
	PTP_UPSAMPLE,
	PTP_TEMPORAL,
	PTP_ATROUS,		// variant: iteration * 2 + parity
	PTP_COMPOSE,	// variant: final source * 2 + parity
	PTP_COUNT
};

// PTP_ATROUS and PTP_COMPOSE as above; the passes on the grid: parity | buffer the paths are written to << 1 | half resolution << 2
static const int VK_PT_VARIANTS = VK_PT_MAX_ITERATIONS * 2 + 2;

// the steps r_vkPassTimes shows inside the pass
enum {
	PTS_LIGHTS,
	PTS_TRACE,
	PTS_SHARE,
	PTS_GLOW,
	PTS_REBUILD,
	PTS_DENOISE,
	PTS_COUNT
};
static const char *const vkptStepNames[PTS_COUNT] = { "  PT lights", "  PT trace", "  PT share", "  PT glow", "  PT rebuild", "  PT denoise" };

typedef struct {
	const char *					shader;
	bool							bindless;
	int								pushBytes;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	// the pass as a ray generation shader, plain and with sorted rays (r_vkPTSortRays); the trace passes have them
	nvrhi::rt::PipelineHandle		rayPipelines[2];
	nvrhi::rt::ShaderTableHandle	rayTables[2];
	bool							rayFailed[2];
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
	nvrhi::BufferHandle				pairLinks, pairData;	// while r_vkPTPairs is too
	nvrhi::BufferHandle				heavyCells, heavyArgs;	// while r_vkPTReuse is on: the list of PTP_REUSE_HEAVY, its dispatch
	nvrhi::TextureHandle			seeds, repeats;
	nvrhi::BufferHandle				glow[2];		// while there are glow lights: the one each cell chose
	nvrhi::TextureHandle			tracedD, tracedS;	// half resolution: what pt_upsample.comp fills noisyD and noisyS from
	std::vector<uint32_t>			linkEntries;	// the pairing tables, one after the other
	int								linkStart[VK_PT_MAX_LINKS];
	float							linkSigma;
	bool							linksChanged;
	uint64_t						pairWords;		// what pairData holds
	nvrhi::TextureHandle			guide[2], noisyD, noisyS, accD, accS, pingD[2], pingS[2], histD[2], histS[2], moments[2], length[2];
	int								targetWidth, targetHeight;

	// this view (main thread -> recording thread)
	vkPathTracerInputs_t			in;
	vkPTConstants_t					frameConstants;
	int								cur;
	int								pathOut;		// the paths buffer this frame's trace pass writes
	int								gridWidth, gridHeight;
	bool							half;
	bool							paired, keep, countRepeats;
	bool							uploadLinks;
	int								rays;			// the trace pass: -1 = compute shader, 0 = ray generation shader, 1 = with sorted rays
	int								spans[PTS_COUNT];
	int								iterations;
	bool							denoise;
	nvrhi::ITexture *				ffxD, *ffxS;	// where AMD's denoiser leaves its result, NULL: our own does it
	int								width, height;

	// history
	uint64_t						historySerial;
	int								historyWidth, historyHeight;
	bool							historyDenoised;

	bool							reuse;
	bool							compact;		// PTP_REUSE_HEAVY runs
	bool							historyReused;
	bool							historyHalf;
	bool							historyRepeats;
	int								pathLatest;		// the paths buffer the next frame starts from
	uint32_t						gridStep, gridBlock;	// the block's pixel changes every frame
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
		VK_Glow_Items( d );
	}
}

/*
====================
VK_PT_Fill
====================
*/
static void VK_PT_Fill( int pass, int variant, nvrhi::BindingSetDesc &d ) {
	const int cur = variant & 1, prev = cur ^ 1;
	const int pathOut = ( variant >> 1 ) & 1, pathIn = pathOut ^ 1;
	// what the passes on the grid write: at half resolution images of their own, which PTP_UPSAMPLE reads
	const bool half = pass < PTP_UPSAMPLE && ( variant & 4 ) != 0;
	nvrhi::ITexture *outD = half ? vkpt.tracedD.Get() : vkpt.noisyD.Get();
	nvrhi::ITexture *outS = half ? vkpt.tracedS.Get() : vkpt.noisyS.Get();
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
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, outS ) );
			break;
		case PTP_REUSE_TRACE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkpt.guide[prev] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[pathIn] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 37, vkpt.repeats ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, outS ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 20, vkpt.paths[pathOut] ) );
			break;
		case PTP_REUSE_SPATIAL:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[pathOut] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, outS ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 24, vkpt.heavyCells ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 25, vkpt.heavyArgs ) );
			break;
		case PTP_REUSE_HEAVY:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[pathOut] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 41, vkpt.heavyCells ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, outS ) );
			break;
		case PTP_PAIR_SHIFT:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[pathOut] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 35, vkpt.pairLinks ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 21, vkpt.pairData ) );
			break;
		case PTP_PAIR_RESOLVE:
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkpt.resFinal[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 34, vkpt.paths[pathOut] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 35, vkpt.pairLinks ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 36, vkpt.pairData ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, outS ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 20, vkpt.paths[pathIn] ) );	// written with r_vkPTReuseKeep
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 22, vkpt.seeds ) );
			break;
		case PTP_REPEATS:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 38, vkpt.seeds ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 23, vkpt.repeats ) );
			break;
		case PTP_GLOW:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkpt.guide[prev] ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 46, vkpt.glow[prev] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, outD ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 29, vkpt.glow[cur] ) );
			break;
		case PTP_UPSAMPLE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkpt.guide[cur] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 39, vkpt.tracedD ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 40, vkpt.tracedS ) );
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
	// a trace pass can run as a ray generation shader with the same sets
	const bool rays = vkr.rayPipelines && ( index == PTP_TRACE || index == PTP_REUSE_TRACE );
	pass.layout = VK_LayoutFromSet( probe, rays ? nvrhi::ShaderType::Compute | nvrhi::ShaderType::RayGeneration : nvrhi::ShaderType::Compute );
	pass.pipeline = VK_CreateComputePipeline( cs, pass.layout, bindless );
}

/*
====================
VK_PT_EnsureRays

	The trace pass as a ray generation shader (r_vkPTSortRays). Made when first asked for: the game starts no slower without it,
	and a driver that has trouble with it is left alone. False: the compute shader has to do it.
====================
*/
static bool VK_PT_EnsureRays( int index, int sorted ) {
	vkPTPass_t &pass = vkpt.passes[index];
	if ( pass.rayTables[sorted] ) {
		return true;
	}
	if ( pass.rayFailed[sorted] || !vkr.rayPipelines || ( sorted && !vkr.raySorting ) || !pass.layout ) {
		return false;
	}
	idStr name = pass.shader;
	name.StripFileExtension();
	name += sorted ? ".sort.rgen" : ".rgen";
	nvrhi::ShaderHandle shader = VK_LoadShader( name.c_str(), nvrhi::ShaderType::RayGeneration );
	if ( shader ) {
		nvrhi::rt::PipelineDesc desc;
		desc.addShader( nvrhi::rt::PipelineShaderDesc().setExportName( "main" ).setShader( shader ) );
		desc.addBindingLayout( pass.layout ).addBindingLayout( VK_BindlessLayout() );
		desc.setMaxPayloadSize( 0 ).setMaxAttributeSize( 0 ).setMaxRecursionDepth( 1 );	// it asks with ray queries: no hit shaders
		pass.rayPipelines[sorted] = vkr.device->createRayTracingPipeline( desc );
		if ( pass.rayPipelines[sorted] ) {
			pass.rayTables[sorted] = pass.rayPipelines[sorted]->createShaderTable();
		}
	}
	if ( !pass.rayTables[sorted] ) {
		common->Warning( "Vulkan: no ray generation pipeline for %s, r_vkPTSortRays stays off", name.c_str() );
		pass.rayPipelines[sorted] = nullptr;
		pass.rayFailed[sorted] = true;
		return false;
	}
	pass.rayTables[sorted]->setRayGenerationShader( "main" );
	common->Printf( "Vulkan: path tracing traces with %s (%s)\n", name.c_str(), sorted ? "the card sorts the rays" : "rays not sorted" );
	return true;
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
	vkpt.historyHalf = false;
	vkpt.historyRepeats = false;
	vkpt.pathLatest = 0;
	vkpt.gridStep = vkpt.gridBlock = 0;
	vkpt.linkSigma = 0.0f;
	vkpt.pairWords = 0;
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
	VK_PT_SetupPass( PTP_REUSE_HEAVY, "pt_reuse_spatial.heavy.comp", true, 0 );
	VK_PT_SetupPass( PTP_PAIR_SHIFT, "pt_pair_shift.comp", true, 0 );
	VK_PT_SetupPass( PTP_PAIR_RESOLVE, "pt_pair_resolve.comp", true, 0 );
	VK_PT_SetupPass( PTP_REPEATS, "pt_repeats.comp", false, 0 );
	VK_PT_SetupPass( PTP_GLOW, "pt_glow.comp", true, 0 );
	VK_PT_SetupPass( PTP_UPSAMPLE, "pt_upsample.comp", false, 0 );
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
		for ( int i = 0; i < 2; i++ ) {
			vkpt.passes[p].rayTables[i] = nullptr;
			vkpt.passes[p].rayPipelines[i] = nullptr;
			vkpt.passes[p].rayFailed[i] = false;
		}
	}
	vkpt.constants = nullptr;
	vkpt.ffxD = vkpt.ffxS = NULL;
	vkpt.resInitial = vkpt.resFinal[0] = vkpt.resFinal[1] = nullptr;
	vkpt.paths[0] = vkpt.paths[1] = nullptr;
	vkpt.pairLinks = vkpt.pairData = nullptr;
	vkpt.heavyCells = vkpt.heavyArgs = nullptr;
	vkpt.seeds = vkpt.repeats = vkpt.tracedD = vkpt.tracedS = nullptr;
	vkpt.pairWords = 0;
	vkpt.glow[0] = vkpt.glow[1] = nullptr;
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
	vkpt.pairData = nullptr;
	vkpt.heavyCells = vkpt.heavyArgs = nullptr;
	vkpt.seeds = vkpt.repeats = vkpt.tracedD = vkpt.tracedS = nullptr;
	vkpt.pairWords = 0;
	vkpt.accD = nullptr;
	vkpt.glow[0] = vkpt.glow[1] = nullptr;
}

/*
====================
VK_PT_EnsureGlow

	32 bytes per pixel, 63 MB at 1080p, from the first glowing surface on until r_vkGlowLights is switched off
====================
*/
static void VK_PT_EnsureGlow( void ) {
	if ( VK_Glow_Active() && !vkpt.glow[0] ) {
		vkpt.glow[0] = VK_PT_Reservoirs( "glow choices 0" );
		vkpt.glow[1] = VK_PT_Reservoirs( "glow choices 1" );
	} else if ( !r_vkGlowLights.GetBool() && vkpt.glow[0] ) {
		vkpt.glow[0] = vkpt.glow[1] = nullptr;
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			vkpt.passes[PTP_GLOW].sets[i] = nullptr;
			vkpt.passes[PTP_GLOW].setDescs[i] = nvrhi::BindingSetDesc();
		}
	}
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

	64 bytes per pixel, 127 MB at 1080p, that only its users pay for. The map of repeated paths comes with them (5 bytes per
	pixel), because the trace pass has a slot for it, and the list of cells that trace while sharing (4 bytes per pixel).
====================
*/
static void VK_PT_EnsurePaths( void ) {
	if ( vkpt.reuse == ( vkpt.paths[0] != nullptr ) ) {
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		vkpt.paths[i] = vkpt.reuse ? VK_PT_Reservoirs( "shared paths", VK_PT_PATH_BYTES ) : nullptr;
	}
	vkpt.seeds = vkpt.reuse ? VK_CreateImage( "kept path seeds", vkr.width, vkr.height, nvrhi::Format::R32_UINT ) : nullptr;
	vkpt.repeats = vkpt.reuse ? VK_CreateImage( "repeated paths", vkr.width, vkr.height, nvrhi::Format::R8_UNORM ) : nullptr;
	// the count, then a cell each
	const uint64_t cells = (uint64_t)Max( vkr.width, 1 ) * Max( vkr.height, 1 ) + 1;
	vkpt.heavyCells = vkpt.reuse ? VK_CreateBuffer( "cells that trace while sharing", cells * sizeof( uint32_t ), sizeof( uint32_t ), true ) : nullptr;
	vkpt.heavyArgs = vkpt.reuse ? VK_CreateIndirectArgs( "dispatch of the cells that trace", 4 * sizeof( uint32_t ), nvrhi::ResourceStates::ShaderResource ) : nullptr;
	vkpt.historyReused = false;
	if ( !vkpt.reuse ) {
		vkpt.pairData = vkpt.pairLinks = nullptr;
		vkpt.pairWords = 0;
		// the binding sets would keep the memory
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			for ( int p = PTP_REUSE_TRACE; p <= PTP_REPEATS; p++ ) {
				vkpt.passes[p].sets[i] = nullptr;
				vkpt.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
			}
		}
	}
}

/*
====================
VK_PT_EnsureHalf

	The images the grid's passes write at half resolution, 4 bytes per pixel of the picture
====================
*/
static void VK_PT_EnsureHalf( void ) {
	if ( vkpt.half == ( vkpt.tracedD != nullptr ) ) {
		return;
	}
	const int w = ( vkr.width + 1 ) / 2, h = ( vkr.height + 1 ) / 2;
	vkpt.tracedD = vkpt.half ? VK_CreateImage( "half res diffuse", w, h, nvrhi::Format::RGBA16_FLOAT ) : nullptr;
	vkpt.tracedS = vkpt.half ? VK_CreateImage( "half res specular", w, h, nvrhi::Format::RGBA16_FLOAT ) : nullptr;
	if ( !vkpt.half ) {
		for ( int i = 0; i < VK_PT_VARIANTS; i++ ) {
			for ( int p = PTP_RESTIR; p <= PTP_UPSAMPLE; p++ ) {
				vkpt.passes[p].sets[i] = nullptr;
				vkpt.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
			}
		}
	}
}

/*
================================================================================================

	Pairing tables

	"ReSTIR PT Enhanced" (Lin, Kettunen and Wyman 2026), section 3.2, written from the paper's description: a table gives
	every cell one partner, and the partner's entry leads back. It starts with neighbors as partners. Then the table is cut
	into blocks of 2 x 2 cells, over and over, and the four ends of pairs that lie in a block change places at random; every
	other time the blocks are set off by one cell, so that the ends wander. After n rounds the partners are spread like a bell
	curve around each cell, which is what choosing neighbors at random gave, too.

================================================================================================
*/

static const int vkptLinkSizes[VK_PT_MAX_LINKS] = { 254, 230, 210, 190 };	// the paper's three and one more; none divides another
static const uint32_t VK_PT_NO_PARTNER = 0x8080;	// PAIR_NO_PARTNER in pt_pair_common.glsl

/*
====================
VK_PT_LinkRandom

	Tables have to be the same on every run, so not the game's random numbers
====================
*/
static ID_INLINE uint32_t VK_PT_LinkRandom( uint32_t &state ) {
	state = state * 747796405u + 2891336453u;
	const uint32_t word = ( ( state >> ( ( state >> 28 ) + 4 ) ) ^ state ) * 277803737u;
	return ( word >> 22 ) ^ word;
}

/*
====================
VK_PT_MakeLinkTable

	Appends one table to linkEntries: ( x step + 128 ) | ( y step + 128 ) << 8 for every cell
====================
*/
static void VK_PT_MakeLinkTable( int size, int rounds, uint32_t seed ) {
	const int cells = size * size;
	std::vector<int> mate( cells );
	// neighbors in a row
	for ( int i = 0; i < cells; i++ ) {
		mate[i] = i ^ 1;
	}
	uint32_t state = seed;
	for ( int round = 0; round < rounds; round++ ) {
		const int shift = round & 1;
		for ( int by = 0; by < size; by += 2 ) {
			for ( int bx = 0; bx < size; bx += 2 ) {
				int at[4], to[4], old[4];
				for ( int i = 0; i < 4; i++ ) {
					const int x = ( bx + shift + ( i & 1 ) ) % size;
					const int y = ( by + shift + ( i >> 1 ) ) % size;
					at[i] = y * size + x;
					to[i] = at[i];
					old[i] = mate[at[i]];
				}
				// the end of a pair that lay at at[i] moves to to[i]
				for ( int i = 3; i > 0; i-- ) {
					const int j = (int)( VK_PT_LinkRandom( state ) % (uint32_t)( i + 1 ) );
					const int t = to[i];
					to[i] = to[j];
					to[j] = t;
				}
				for ( int i = 0; i < 4; i++ ) {
					int other = old[i];
					bool inside = false;
					for ( int j = 0; j < 4; j++ ) {
						if ( old[i] == at[j] ) {
							other = to[j];
							inside = true;
							break;
						}
					}
					mate[to[i]] = other;
					if ( !inside ) {
						mate[other] = to[i];
					}
				}
			}
		}
	}
	const int half = size / 2;
	for ( int i = 0; i < cells; i++ ) {
		// the nearest way around the table; straight across it there are two, and the ends wouldn't agree on one
		int dx = ( mate[i] % size - i % size + size + half ) % size - half;
		int dy = ( mate[i] / size - i / size + size + half ) % size - half;
		vkpt.linkEntries.push_back( dx == -half || dy == -half ? VK_PT_NO_PARTNER : (uint32_t)( dx + 128 ) | ( (uint32_t)( dy + 128 ) << 8 ) );
	}
}

/*
====================
VK_PT_MakeLinks

	Tables for partners about radius cells away. They are made again when the radius changes (some milliseconds).
====================
*/
static void VK_PT_MakeLinks( float radius ) {
	// a bell curve with this deviation has the mean distance of a disk of the radius (the paper's choice)
	const float sigma = Max( 0.5f, idMath::Sqrt( 8.0f / ( 9.0f * idMath::PI ) ) * radius );
	if ( !vkpt.linkEntries.empty() && idMath::Fabs( sigma - vkpt.linkSigma ) < 0.01f ) {
		return;
	}
	// rounds for the deviation (the paper's fit, equation 4)
	const float inv = 1.0f / sigma;
	const int rounds = (int)( sigma * sigma * 0.5f + 1.46f * inv + 1.76f * inv * inv + 0.656f * inv * inv * inv + 0.5f );
	vkpt.linkEntries.clear();
	for ( int k = 0; k < VK_PT_MAX_LINKS; k++ ) {
		vkpt.linkStart[k] = (int)vkpt.linkEntries.size();
		VK_PT_MakeLinkTable( vkptLinkSizes[k], rounds, 0x9e3779b9u * ( k + 1 ) );
	}
	vkpt.linkSigma = sigma;
	vkpt.uploadLinks = true;
}

/*
====================
VK_PT_EnsurePairs

	The tables on the GPU (0.8 MB) and what the cells leave for their partners: 4 + 12 bytes a partner for every cell,
	83 MB at 1080p with three partners, a quarter of that at half resolution
====================
*/
static void VK_PT_EnsurePairs( int partners, float radius ) {
	VK_PT_MakeLinks( radius );
	if ( !vkpt.pairLinks ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = vkpt.linkEntries.size() * sizeof( uint32_t );
		desc.structStride = sizeof( uint32_t );
		desc.debugName = "pairing tables";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkpt.pairLinks = vkr.device->createBuffer( desc );
		vkpt.uploadLinks = true;
	}
	const uint64_t words = (uint64_t)vkpt.gridWidth * vkpt.gridHeight * ( partners * 3 + 1 );
	if ( !vkpt.pairData || words > vkpt.pairWords ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = words * sizeof( uint32_t );
		desc.structStride = sizeof( uint32_t );
		desc.canHaveUAVs = true;
		desc.debugName = "paired paths";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkpt.pairData = vkr.device->createBuffer( desc );
		vkpt.pairWords = words;
	}
}

/*
====================
VK_PT_Dispatch

	grid: over the traced cells, not over the picture
====================
*/
static void VK_PT_Dispatch( nvrhi::ICommandList *cmd, int pass, int variant, bool grid, const void *push = NULL, int pushBytes = 0 ) {
	nvrhi::IBindingSet *set = VK_PT_Set( pass, variant );
	if ( !set ) {
		return;
	}
	nvrhi::ComputeState state;
	state.pipeline = vkpt.passes[pass].pipeline;
	state.bindings = { set };
	if ( vkpt.passes[pass].bindless ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	if ( push ) {
		cmd->setPushConstants( push, pushBytes );
	}
	const int width = grid ? vkpt.gridWidth : vkpt.width;
	const int height = grid ? vkpt.gridHeight : vkpt.height;
	cmd->dispatch( ( width + 7 ) / 8, ( height + 7 ) / 8 );
}

/*
====================
VK_PT_Pass
====================
*/
static void VK_PT_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkpt.constants, &vkpt.frameConstants, sizeof( vkpt.frameConstants ) );
	if ( vkpt.uploadLinks && vkpt.pairLinks ) {
		cmd->writeBuffer( vkpt.pairLinks, vkpt.linkEntries.data(), vkpt.linkEntries.size() * sizeof( uint32_t ) );
		vkpt.uploadLinks = false;
	}
	const int cur = vkpt.cur;
	const int grid = cur | ( vkpt.pathOut << 1 ) | ( vkpt.half ? 4 : 0 );
	{
		const idVkSpanTimer timer( cmd, vkpt.spans[PTS_LIGHTS] );
		VK_PT_Dispatch( cmd, PTP_RESTIR, grid, true );
		VK_PT_Dispatch( cmd, PTP_SPATIAL, grid, true );
	}
	{
		const idVkSpanTimer timer( cmd, vkpt.spans[PTS_TRACE] );
		const int trace = vkpt.reuse ? PTP_REUSE_TRACE : PTP_TRACE;
		nvrhi::IBindingSet *set = vkpt.rays >= 0 ? VK_PT_Set( trace, grid ) : NULL;
		if ( set ) {
			nvrhi::rt::State state;
			state.shaderTable = vkpt.passes[trace].rayTables[vkpt.rays];
			state.bindings = { set, VK_BindlessTable() };
			cmd->setRayTracingState( state );
			cmd->dispatchRays( nvrhi::rt::DispatchRaysArguments().setWidth( vkpt.gridWidth ).setHeight( vkpt.gridHeight ) );
		} else {
			VK_PT_Dispatch( cmd, trace, grid, true );
		}
	}
	if ( vkpt.reuse ) {
		const idVkSpanTimer timer( cmd, vkpt.spans[PTS_SHARE] );
		if ( vkpt.paired ) {
			VK_PT_Dispatch( cmd, PTP_PAIR_SHIFT, grid, true );
			VK_PT_Dispatch( cmd, PTP_PAIR_RESOLVE, grid, true );
			if ( vkpt.countRepeats ) {
				VK_PT_Dispatch( cmd, PTP_REPEATS, grid, true );
			}
		} else {
			if ( vkpt.compact ) {
				// no cells yet; the pass counts them and the groups of 64 that the list's pass needs
				const uint32_t none = 0, args[4] = { 0, 1, 1, 0 };
				cmd->writeBuffer( vkpt.heavyCells, &none, sizeof( none ) );
				cmd->writeBuffer( vkpt.heavyArgs, args, sizeof( args ) );
			}
			VK_PT_Dispatch( cmd, PTP_REUSE_SPATIAL, grid, true );
			nvrhi::IBindingSet *set = vkpt.compact ? VK_PT_Set( PTP_REUSE_HEAVY, grid ) : NULL;
			if ( set ) {
				nvrhi::ComputeState state;
				state.pipeline = vkpt.passes[PTP_REUSE_HEAVY].pipeline;
				state.bindings = { set, VK_BindlessTable() };
				state.indirectParams = vkpt.heavyArgs;
				cmd->setComputeState( state );
				cmd->dispatchIndirect( 0 );
			}
		}
	}
	if ( VK_Glow_Active() ) {
		const idVkSpanTimer timer( cmd, vkpt.spans[PTS_GLOW] );
		VK_PT_Dispatch( cmd, PTP_GLOW, grid, true );
	}
	if ( vkpt.half ) {
		const idVkSpanTimer timer( cmd, vkpt.spans[PTS_REBUILD] );
		VK_PT_Dispatch( cmd, PTP_UPSAMPLE, cur, false );
	}
	const idVkSpanTimer timer( cmd, vkpt.spans[PTS_DENOISE] );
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
VK_PT_Wanted

	By the load of last frame. When it is wrong for one frame, that frame's bounce light goes without the glowing surfaces.
====================
*/
bool VK_PT_Wanted( void ) {
	return vkpt.initialized && r_vkPathTracing.GetBool() && R_Stats_Eyes() <= 0 && VK_Backend_IsHistoryView()
		&& !( r_vkPTAuto.GetBool() && vkptLoad.load == VK_PT_LOAD_OFF );
}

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
	VK_PT_EnsureGlow();
	vkpt.half = r_vkPTHalfRes.GetInteger() == 1 || ( r_vkPTHalfRes.GetInteger() == 2 && load > 0 );
	VK_PT_EnsureHalf();
	vkpt.in = in;
	vkpt.width = Min( in.renderWidth, vkpt.targetWidth );
	vkpt.height = Min( in.renderHeight, vkpt.targetHeight );
	const int scale = vkpt.half ? 2 : 1;
	vkpt.gridWidth = ( vkpt.width + scale - 1 ) / scale;
	vkpt.gridHeight = ( vkpt.height + scale - 1 ) / scale;
	vkpt.cur ^= 1;
	vkpt.denoise = r_vkPTDenoise.GetBool();
	vkpt.iterations = vkpt.denoise ? idMath::ClampInt( 0, VK_PT_MAX_ITERATIONS, r_vkPTFilterIterations.GetInteger() ) : 0;

	// last frame's reservoirs and history: same size, path traced the frame before; the denoiser's history
	// also needs the a-trous pass that writes it
	const bool history = vkpt.historySerial != 0 && vkpt.historySerial + 1 == vkr.frameSerial
		&& vkpt.historyWidth == vkpt.width && vkpt.historyHeight == vkpt.height;
	const bool ffx = VK_PT_PrepareFfx( history );
	VK_PT_EnsureDenoiser( vkpt.denoise && !ffx );
	// what is kept by cell is of no use after the grid changed; the denoiser's history is by pixel and stays
	const bool gridHistory = history && vkpt.historyHalf == vkpt.half;

	vkPTConstants_t &c = vkpt.frameConstants;
	memset( &c, 0, sizeof( c ) );
	c.params[0] = (uint32_t)vkr.frameSerial;
	c.params[1] = (uint32_t)idMath::ClampInt( 1, load ? 1 : 2, r_vkPTBounces.GetInteger() );
	c.params[2] = ( gridHistory ? VK_PT_HISTORY : 0 )
		| ( r_vkPTCache.GetBool() ? VK_PT_CACHE : 0 )
		| ( r_vkPTSpatial.GetBool() ? VK_PT_SPATIAL : 0 )
		| ( r_vkPTTemporal.GetBool() ? VK_PT_TEMPORAL : 0 )
		| ( VK_GI_VolumesValid() ? VK_PT_VOLUMES : 0 )
		| ( r_vkPTDualMotion.GetBool() ? VK_PT_DUAL : 0 )
		// only frames with a young light pay for the look through the cell's lights
		| ( r_vkPTNewLights.GetBool() && (float)VK_Lighting_YoungestLight() < r_vkPTHistory.GetFloat() ? VK_PT_NEW_LIGHTS : 0 )
		| ( VK_GI_LostLights( c.lostMins, c.lostMaxs ) && r_vkPTLostLights.GetBool() ? VK_PT_LOST_LIGHTS : 0 );
	c.params[3] = (uint32_t)idMath::ClampInt( 1, 32, r_vkPTCandidates.GetInteger() >> load );
	c.params2[0] = r_vkPTRayLength.GetFloat();
	c.params2[1] = r_vkPTHistory.GetFloat();
	c.params2[2] = r_vkPTSpatialRadius.GetFloat() / scale;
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

	// the block's pixel that is traced: all four in four frames, opposite corners one after the other
	static const uint32_t blockPixels[4] = { 0, 3, 1, 2 };
	const uint32_t block = vkpt.half ? blockPixels[vkpt.gridStep & 3] : 0;
	vkpt.gridStep++;
	c.grid[0] = (uint32_t)scale;
	c.grid[1] = block;
	c.grid[2] = vkpt.gridBlock;
	c.gridSize[0] = (uint32_t)vkpt.gridWidth;
	c.gridSize[1] = (uint32_t)vkpt.gridHeight;
	vkpt.gridBlock = block;

	// sorted rays: asked for, and the card sorts; 2 runs the ray generation shader without, to tell the two costs apart
	vkpt.rays = -1;
	if ( r_vkPTSortRays.GetInteger() > 0 ) {
		const int sorted = r_vkPTSortRays.GetInteger() == 1 ? 1 : 0;
		if ( ( !sorted || vkr.raySorting == 2 ) && VK_PT_EnsureRays( vkpt.reuse ? PTP_REUSE_TRACE : PTP_TRACE, sorted ) ) {
			vkpt.rays = sorted;
		}
	}

	vkpt.paired = vkpt.keep = vkpt.countRepeats = false;
	vkpt.compact = false;
	vkpt.pathOut = vkpt.pathLatest ^ 1;
	c.reuse2[3] = idMath::ClampFloat( 0.0f, 1.0f, r_vkPTMetalMirror.GetFloat() );
	c.pair2[3] = Max( r_vkPTGlowBright.GetFloat(), 1.0f );
	if ( vkpt.reuse ) {
		const int neighbors = r_vkPTReuseNeighbors.GetInteger() >> load;
		c.reuse[0] = ( r_vkPTReuse.GetInteger() > 1 ? VK_PT_REUSE_REPLAY : 0 )
			| ( r_vkPTReuseRays.GetBool() ? VK_PT_REUSE_ASK : 0 )
			| ( neighbors > 0 ? VK_PT_REUSE_SPATIAL : 0 )
			| ( r_vkPTReuseTemporal.GetBool() && vkpt.historyReused ? VK_PT_REUSE_TEMPORAL : 0 )
			| ( r_vkPTReuseMIS.GetInteger() > 0 ? VK_PT_REUSE_MIS : 0 )
			| ( r_vkPTReuseMIS.GetInteger() > 1 ? VK_PT_REUSE_MIS_RAYS : 0 );
		c.reuse[1] = (uint32_t)neighbors;
		c.reuse[2] = (uint32_t)idMath::ClampInt( 1, 100, r_vkPTReuseHistory.GetInteger() );
		c.reuse[3] = (uint32_t)idMath::ClampInt( 1, 32, r_vkPTReuseCheck.GetInteger() );
		c.reuse2[0] = r_vkPTReuseRoughness.GetFloat();
		c.reuse2[1] = r_vkPTReuseDistance.GetFloat();
		c.reuse2[2] = r_vkPTReuseRadius.GetFloat() / scale;
		if ( r_vkPTPairs.GetBool() && neighbors > 0 ) {
			const int partners = Min( neighbors, VK_PT_MAX_LINKS );
			VK_PT_EnsurePairs( partners, c.reuse2[2] );
			vkpt.paired = true;
			vkpt.keep = r_vkPTReuseKeep.GetBool();
			// copies only spread where cells keep what they took from their partners
			vkpt.countRepeats = vkpt.keep && r_vkPTReuseRepeats.GetBool();
			const float footprint = r_vkPTReuseFootprint.GetFloat();
			c.pair[0] = ( footprint > 0.0f ? VK_PT_PAIR_FOOTPRINT : 0 )
				| ( vkpt.keep ? VK_PT_PAIR_KEEP : 0 )
				| ( vkpt.countRepeats && vkpt.historyRepeats && gridHistory ? VK_PT_PAIR_REPEATS : 0 );
			c.pair[1] = (uint32_t)partners;
			c.pair2[0] = footprint * 0.01f;
			c.pair2[1] = r_vkPTReuseRepeatsHistory.GetFloat();
			c.pair2[2] = r_vkPTReuseRepeatsPower.GetFloat();
			// every table lies somewhere else and another way around each frame
			uint32_t state = (uint32_t)vkr.frameSerial * 0x9e3779b9u;
			for ( int k = 0; k < partners; k++ ) {
				const uint32_t size = (uint32_t)vkptLinkSizes[k];
				c.links[k][0] = (uint32_t)vkpt.linkStart[k];
				c.links[k][1] = size;
				c.links[k][2] = ( VK_PT_LinkRandom( state ) % size ) | ( ( VK_PT_LinkRandom( state ) % size ) << 16 );
				c.links[k][3] = VK_PT_LinkRandom( state ) & 7;
			}
		}
		// only replayed paths are traced while sharing, and the paired passes have an order of their own
		vkpt.compact = r_vkPTReuseCompact.GetBool() && r_vkPTReuse.GetInteger() > 1 && !vkpt.paired && vkpt.passes[PTP_REUSE_HEAVY].pipeline;
		c.reuse[0] |= vkpt.compact ? VK_PT_REUSE_COMPACT : 0;
		memcpy( c.prevInvRows, vkpt.prevInvRows, sizeof( c.prevInvRows ) );
		memcpy( c.prevW0, vkpt.prevW0, sizeof( c.prevW0 ) );
		memcpy( c.prevViewOrigin, vkpt.prevViewOrigin, sizeof( c.prevViewOrigin ) );
	}
	memcpy( vkpt.prevInvRows, in.invRows, sizeof( vkpt.prevInvRows ) );
	memcpy( vkpt.prevW0, in.w0, sizeof( vkpt.prevW0 ) );
	memcpy( vkpt.prevViewOrigin, in.viewOrigin, sizeof( vkpt.prevViewOrigin ) );
	vkpt.historyReused = vkpt.reuse;
	vkpt.historyRepeats = vkpt.paired && vkpt.countRepeats;
	vkpt.historyHalf = vkpt.half;
	// next frame starts from what the trace pass wrote, unless the pairs wrote what they kept into the other buffer
	if ( !( vkpt.paired && vkpt.keep ) ) {
		vkpt.pathLatest = vkpt.pathOut;
	}

	for ( int i = 0; i < PTS_COUNT; i++ ) {
		const bool runs = i == PTS_SHARE ? vkpt.reuse : i == PTS_REBUILD ? vkpt.half : i == PTS_GLOW ? VK_Glow_Active() : true;
		vkpt.spans[i] = runs ? VK_Graph_TakeDetailSpan( vkptStepNames[i] ) : -1;
	}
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
