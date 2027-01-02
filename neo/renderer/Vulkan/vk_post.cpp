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
// Resolve and post-processing of the Vulkan renderer (r_vkPost).
//
// The main 3D view of the frame (the history view) is drawn at render resolution (dynamic resolution) into
// the bottom left corner of its area of the window framebuffer, which is RGBA16F, with a sub pixel jitter
// (Halton 2, 3) in its projection. After all of the view's surfaces (the lit image, forward translucent
// surfaces, fog lights, the post process surfaces such as heat haze) these passes run on the frame's
// command list and write the view's whole area at output resolution:
//
//   TAA / upscale   3x3 reconstruction of the jittered samples at the output pixel, history reprojected by
//                   the motion vectors of the G-buffer (Catmull-Rom) and clipped to the samples' variance
//   motion blur     along the motion vectors, camera and objects (r_vkMotionBlur)
//   exposure        log average luminance of the image, adapted over time (r_vkAutoExposure), or manual
//   bloom           dual Kawase down and up chain with a soft threshold (r_vkBloom)
//   tone map        chromatic aberration, exposure, bloom, vignette, ACES (Narkowicz) or clamp, saturation
//                   and contrast
//   final           contrast adaptive sharpening, film grain and dither, drawn into the view's area
//
// Subviews (mirrors, cameras) and the GUI 3D views keep the output resolution path without post. The 2D
// GUI drawn after the view (HUD, menus) is at full output resolution over the result. HDR10 output, FSR and
// color grading LUT files are later work.
//
// three more effects, each with its own cvar,
// and none of their passes is recorded while it is off:
//   depth of field  after motion blur: auto focus (crosshair), half resolution circle of confusion and
//                   bokeh gather, full resolution composite (r_vkDOF, off by default)
//   god rays        before the tone map: the glow mask (emissive G-buffer, the void) blurred toward the
//                   brightest lights on screen, added before the exposure (r_vkGodRays)
//   edge AA         after the tone map: luma edge search and blend, before the final pass (r_vkEdgeAA)
//
// and what a camera lens does with a strong lamp, added before the tone map (r_vkLensFlare, r_vkLensStreak, r_vkLensDirt):
//   lens mask       what shines by itself and brightly, at half resolution, blurred down a chain of its own
//   lens            ghosts, a ring and a streak made from that chain, and the dirt on the glass that the lamp lights up
// and two that shape the finished picture:
//   local exposure  before the tone map: a small blurred image of the brightness tells it where the picture is
//                   bright as a whole; those places come down below white, the dark is not touched
//                   (r_vkLocalExposure)
//   colour mood     in the tone map: a tint for the shadows, middle tones and highlights of each level
//                   (r_vkLevelTint, renderer/LevelMood.h)

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "framework/GameProfile.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"
#include "renderer/RenderWorld_local.h"	// mapName
#include "renderer/LevelMood.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkPost( "r_vkPost", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"temporal upscaling and post-processing of the main 3D view (Vulkan)" );
idCVar r_vkTAA( "r_vkTAA", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"temporal anti-aliasing and upscaling (jittered frames accumulated); 0 = spatial upscale only" );
idCVar r_vkTAAFeedback( "r_vkTAAFeedback", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of the new frame in the temporal accumulation (smaller = smoother, more ghosting)", 0.02f, 1.0f );
static idCVar r_vkTAAReact( "r_vkTAAReact", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"temporal anti-aliasing lets go of the old light where the light changes. 0 = it trails behind for ten frames, as before" );
idCVar r_vkMotionBlur( "r_vkMotionBlur", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"motion blur shutter (share of a frame's motion, 0 = off)", 0.0f, 2.0f );
idCVar r_vkMotionBlurMax( "r_vkMotionBlurMax", "32", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"longest motion blur streak in output pixels", 1.0f, 128.0f );
idCVar r_vkMotionBlurSamples( "r_vkMotionBlurSamples", "12", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"motion blur samples per pixel", 4, 32 );
// The dark look: black where no lamp shines, so that the flashlight is needed. It is made of five values, r_vkExposure,
// r_vkContrast, r_vkFogDensity, r_vkLampOverlap and r_vkGIIntensity. Exposure and contrast are left out in pictures without
// a level (menus, vkpp.level). To change a default, add a version to VK_Post_Init, which moves older configs over.
idCVar r_vkExposure( "r_vkExposure", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "manual exposure (scale before tone mapping): lower = darker" );
// until the invasion the base still works and the player is learning the game, so Mars City and
// Mars City Underground are lit half way back to the former look. The fog stays thin: it greys the shadows instead of lighting the room.
idCVar r_vkPeaceLight( "r_vkPeaceLight", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of Mars City and Mars City Underground until the invasion: 0 = as dark as the other levels, 0.5 = half way, 1 = as bright as before the dark look", 0.0f, 1.0f );
// set by the game (Horror.cpp), because only it knows when the invasion begins
idCVar r_vkPeace( "r_vkPeace", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_NOCHEAT, "internal: 1 = before the invasion, falls to 0 when it begins", 0.0f, 1.0f );
idCVar r_vkDarkShine( "r_vkDarkShine", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"keeps the shine of blood and glass visible in dark levels: 0 = only as much as the dark room gives, 1 = full", 0.0f, 1.0f );
idCVar r_vkAutoExposure( "r_vkAutoExposure", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "eye adaptation to the scene's average luminance" );
idCVar r_vkExposureKey( "r_vkExposureKey", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "average luminance auto exposure aims for" );
idCVar r_vkExposureMin( "r_vkExposureMin", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "smallest auto exposure" );
// eye adaptation may darken bright scenes but never brightens
// a dark room above how the level was lit (4 turned Doom 3's dark corridors into grey ones)
idCVar r_vkExposureMax( "r_vkExposureMax", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "largest auto exposure (above 1 brightens dark scenes)" );
idCVar r_vkExposureSpeed( "r_vkExposureSpeed", "1.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "auto exposure adaptation speed (per second)" );
idCVar r_vkBloom( "r_vkBloom", "0.15", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "bloom intensity (0 = off)", 0.0f, 4.0f );
idCVar r_vkBloomThreshold( "r_vkBloomThreshold", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "brightness where bloom starts" );
idCVar r_vkBloomKnee( "r_vkBloomKnee", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "softness of the bloom threshold" );
// The lens: six small passes at half resolution and below, about 50 texture reads per half resolution pixel in all (some
// 0.15 ms at 1080p on an RTX 2060 by the count of reads, not measured), and 8 MB for its pictures and the dirt. With all
// three at 0 nothing of it runs. Only what shines by itself reaches it, a lamp, a screen, the sun, and only above
// r_vkLensThreshold: a wall is never bright enough, however much light falls on it, so a dark room stays as dark as it is.
idCVar r_vkLensFlare( "r_vkLensFlare", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"lens flares of strong lamps: faint copies of the lamp across the picture and a ring (0 = off)", 0.0f, 4.0f );
idCVar r_vkLensStreak( "r_vkLensStreak", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"lens: the bluish streak sideways through a strong lamp (0 = off)", 0.0f, 4.0f );
idCVar r_vkLensDirt( "r_vkLensDirt", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"lens: dust and smudges on the glass that light up around a strong lamp (0 = off)", 0.0f, 4.0f );
idCVar r_vkLensThreshold( "r_vkLensThreshold", "0.7", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"lens: how bright a lamp must glow before the lens shows it (1 = white; higher = only the strongest lamps)", 0.05f, 8.0f );
// the scene is in Doom 3's gamma space, where the ACES fit lifts
// the mid tones by about half (0.18 becomes 0.28) and washes out the dark. Mode 2 keeps every value below the
// knee as the old renderer showed it and only rolls the overbright highlights off; it is the default.
idCVar r_vkToneMap( "r_vkToneMap", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"tone mapping: 0 = clamp, 1 = ACES filmic (brighter mid tones), 2 = Doom 3 (unchanged below r_vkToneMapKnee, "
	"highlights rolled off)", 0, 2 );
idCVar r_vkToneMapKnee( "r_vkToneMapKnee", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkToneMap 2: brightness where the highlight roll off starts", 0.5f, 1.0f );
// Configs archive every cvar, so a changed default would never reach an existing config: this version moves
// the look cvars of older configs to the new defaults once.
// a few instructions in the tone map pass
idCVar r_vkLevelTint( "r_vkLevelTint", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"colour mood of each level (cold in Delta Labs, sickly in the recycling plant, red in hell): 0 = off, 1 = as written "
	"in levelmoods.txt, above = stronger", 0.0f, 3.0f );
// Three small passes at an eighth of the resolution: far below 0.1 ms at 1080p. Off: none of them is recorded.
idCVar r_vkLocalExposure( "r_vkLocalExposure", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"bright places of the picture (a lamp, the wall under it) are brought down so they show detail and don't burn out; "
	"the dark is never brightened: 0 = off, 1 = full", 0.0f, 1.0f );
idCVar r_vkLocalExposurePivot( "r_vkLocalExposurePivot", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"local exposure: places darker than this are left exactly as they are", 0.1f, 2.0f );
idCVar r_vkLocalExposureEdge( "r_vkLocalExposureEdge", "0.3", CVAR_RENDERER | CVAR_FLOAT,
	"local exposure: how much brighter or darker than its surroundings a pixel may be and still be treated like them (stops)", 0.0f, 3.0f );
idCVar r_vkLocalExposureRange( "r_vkLocalExposureRange", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"local exposure: how far above the pivot the brightest places may stay (stops, 1 = twice as bright)", 0.2f, 3.0f );
idCVar r_vkFearEffects( "r_vkFearEffects", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"colours drain and the edges close in when you are badly hurt or something is right on you: 0 = off, 1 = strong", 0.0f, 1.0f );
// set by the game every frame, 0..1 (Horror.cpp)
idCVar r_vkFear( "r_vkFear", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_NOCHEAT, "internal: how afraid the player is right now", 0.0f, 1.0f );
idCVar r_vkCinematicDOF( "r_vkCinematicDOF", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"depth of field in cutscenes only (about 0.4 ms there, nothing during play); r_vkDOF turns it on everywhere" );
static idCVar r_vkLookVersion( "r_vkLookVersion", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the default look settings this config was moved to" );
extern idCVar r_vkGIIntensity;
extern idCVar r_vkGIMode;
extern idCVar r_sss;
extern idCVar r_vkFogDensity, r_vkLampOverlap;
extern idCVar r_vkLiquidBody;
extern idCVar r_vkShadowSoftness;
extern idCVar r_vkShadowFilter;
extern idCVar r_vkLampScale;
extern idCVar r_vkDynResMin;
idCVar r_vkChromaticAberration( "r_vkChromaticAberration", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "chromatic aberration strength", 0.0f, 4.0f );
idCVar r_vkVignette( "r_vkVignette", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "vignette strength", 0.0f, 2.0f );
idCVar r_vkSaturation( "r_vkSaturation", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "color saturation after tone mapping", 0.0f, 2.0f );
idCVar r_vkContrast( "r_vkContrast", "1.35", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "contrast after tone mapping: above 1, dark grey falls to black", 0.5f, 2.0f );
idCVar r_vkFilmGrain( "r_vkFilmGrain", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "film grain strength", 0.0f, 1.0f );
idCVar r_vkSharpen( "r_vkSharpen", "0.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "contrast adaptive sharpening (0 = off)", 0.0f, 1.0f );

// Depth of field: about 0.4 ms at 1080p with the default 16 pixel blur (half resolution, ~40 samples per
// pixel at the largest blur; the cost grows with the square of r_vkDOFMaxBlur).
idCVar r_vkDOF( "r_vkDOF", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"bokeh depth of field (Vulkan): auto focus on what the crosshair is on, or r_vkDOFFocusDistance" );
idCVar r_vkDOFFocusDistance( "r_vkDOFFocusDistance", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field focus distance in world units (0 = auto focus)", 0.0f, 65536.0f );
idCVar r_vkDOFFocusRange( "r_vkDOFFocusRange", "96", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: world units around the focus that stay sharp", 0.0f, 8192.0f );
idCVar r_vkDOFStrength( "r_vkDOFStrength", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: aperture (how fast the blur grows away from the focus)", 0.0f, 4.0f );
idCVar r_vkDOFMaxBlur( "r_vkDOFMaxBlur", "16", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: largest blur radius in pixels at 1080p (scaled with the resolution)", 2.0f, 48.0f );
idCVar r_vkDOFBokeh( "r_vkDOFBokeh", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: how much bright highlights stand out as bokeh discs (0 = plain blur)", 0.0f, 16.0f );
idCVar r_vkDOFBokehThreshold( "r_vkDOFBokehThreshold", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: brightness above which highlights form bokeh discs", 0.0f, 8.0f );
idCVar r_vkDOFFocusSpeed( "r_vkDOFFocusSpeed", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"depth of field: auto focus speed (per second)", 0.1f, 50.0f );
// God rays: about 0.3 ms at 1080p with 4 sources and 48 samples (half resolution).
idCVar r_vkGodRays( "r_vkGodRays", "0.4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"screen space crepuscular rays from the brightest lights on screen (0 = off)", 0.0f, 4.0f );
idCVar r_vkGodRaysThreshold( "r_vkGodRaysThreshold", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"god rays: brightness of a glow (emissive surface, sky) where it starts to throw rays", 0.0f, 8.0f );
idCVar r_vkGodRaysDecay( "r_vkGodRaysDecay", "0.96", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"god rays: fade per sample along a ray (lower = shorter rays)", 0.5f, 1.0f );
idCVar r_vkGodRaysLength( "r_vkGodRaysLength", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"god rays: share of the way to the light a pixel looks for glow", 0.1f, 1.0f );
idCVar r_vkGodRaysSamples( "r_vkGodRaysSamples", "48", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"god rays: samples per ray", 8, 128 );
idCVar r_vkGodRaysSources( "r_vkGodRaysSources", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"god rays: most lights that throw rays at once", 1, 4 );
// Edge AA: about 0.15 ms at 1080p (only edge pixels search).
idCVar r_vkEdgeAA( "r_vkEdgeAA", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"post-process edge anti-aliasing after the tone map (on top of, or instead of, r_vkTAA)" );
idCVar r_vkEdgeAAThreshold( "r_vkEdgeAAThreshold", "0.125", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"edge AA: local contrast (share of the brightest neighbor) that counts as an edge (lower = more edges)", 0.03f, 0.5f );
idCVar r_vkEdgeAAMinContrast( "r_vkEdgeAAMinContrast", "0.04", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"edge AA: smallest contrast that counts as an edge (keeps dark noise out)", 0.0f, 0.2f );
idCVar r_vkEdgeAASubpixel( "r_vkEdgeAASubpixel", "0.75", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"edge AA: softening of single pixel details (0 = edges only)", 0.0f, 1.0f );

extern idCVar r_vkShowVisBuffer;
extern idCVar r_vkShowGBuffer;
extern idCVar r_vkShowLighting;

static const int VK_POST_BLOOM_MIPS = 6;
static const int VK_POST_LENS_MIPS = 5;		// of the lens chain; its levels have the bloom chain's sizes

// std140, mirrors PostConstants in post_common.glsl
typedef struct {
	int32_t		sceneRect[4];
	int32_t		outRect[4];
	float		jitter[4];
	float		taa[4];
	float		motionBlur[4];
	float		exposure[4];
	float		exposure2[4];
	float		bloom[4];
	float		lens[4];
	float		film[4];
	float		sizes[4];
	float		dof[4];				// on, manual focus distance, in focus range, strength
	float		dof2[4];			// largest blur (output pixels), highlight boost, highlight threshold, focus adaptation
	float		shafts[4];			// intensity, sources, threshold, decay
	float		shafts2[4];			// samples, length
	float		shaftSource[4][4];	// uv, reach, fade
	float		shaftColor[4][4];	// tint
	float		edgeAA[4];			// on, threshold, smallest contrast, sub pixel
	float		flare[4];			// ghosts and ring, streak, dirt, threshold
	float		flare2[4];			// levels of the lens chain, width / height, unused, on
	float		mood[4];			// tint of the shadows, on
	float		fear[4];			// fear, heart beat, time
	float		moodMids[4];		// tint of the middle tones, saturation
	float		moodHighs[4];		// tint of the highlights
	float		localExposure[4];	// strength, log2 of the pivot, stops kept above it, edge (stops)
	float		localExposure2[4];	// used area of the local brightness image, output pixel to its uv
} vkPostConstants_t;

// push constants of the half resolution passes
typedef struct {
	int32_t		halfSize[2];		// used area
	float		halfScale[2];		// half uv to texture uv
	float		halfTexel[2];
	float		pad[2];
} vkHalfParms_t;
static const int VK_POST_MAX_SHAFT_SOURCES = 4;

// push constants of the bloom passes (post_bloom_down / up)
typedef struct {
	int32_t		destSize[2];
	int32_t		level;
	int32_t		pad;
	float		sourceScale[2];
	float		sourceTexel[2];
} vkBloomParms_t;

enum {
	PP_TAA,
	PP_MOTION_BLUR,
	PP_EXPOSURE,
	PP_BLOOM_DOWN,		// one set per level
	PP_BLOOM_UP,		// one set per level
	PP_LENS_MASK,
	PP_LENS_DOWN,		// one set per level; the bloom's downsample shader
	PP_LENS,
	PP_TONEMAP,
	PP_DOF_FOCUS,
	PP_DOF_COC,
	PP_DOF_BLUR,
	PP_DOF_COMPOSITE,
	PP_SHAFT_MASK,
	PP_SHAFTS,
	PP_EDGE_AA,
	PP_LOCAL_DOWN,
	PP_LOCAL_BLUR,		// set 0 along x, set 1 along y
	PP_COUNT
};

typedef struct {
	const char *					shader;
	int								pushBytes;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_POST_BLOOM_MIPS];
	nvrhi::BindingSetDesc			setDescs[VK_POST_BLOOM_MIPS];
} vkPostPass_t;

static struct {
	bool							initialized;
	vkPostPass_t					passes[PP_COUNT];
	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				exposure;
	bool							clearExposure;

	// final pass (graphics, into the window framebuffer)
	nvrhi::ShaderHandle				finalVS, finalPS;
	nvrhi::BindingLayoutHandle		finalLayout;
	nvrhi::GraphicsPipelineHandle	finalPipeline;
	nvrhi::BindingSetHandle			finalSet;
	nvrhi::BindingSetDesc			finalSetDesc;

	// output resolution targets (window size)
	nvrhi::TextureHandle			history[2], blurred, toned, bloomDown, bloomUp;
	int								targetWidth, targetHeight;
	// made the first time each effect runs
	// (output size: 8 bytes per pixel each, so about 16 MB at 1080p for depth of field, 4 MB for god rays,
	// 16 MB for edge AA)
	nvrhi::TextureHandle			dofHalf, dofBlur, dofOut, shaftMask, shafts, edgeOut;
	// the lens: its light at half resolution, and the dirt on its glass (kept over a change of the window's size)
	nvrhi::TextureHandle			lens, lensMask, lensDirt;
	idList<byte>					lensDirtPixels;	// until they are uploaded
	bool							lensDirtPending;
	bool							useLens;
	nvrhi::TextureHandle			localLum[2];		// an eighth of the window, 2 bytes per pixel: the blurred one is [0]
	bool							useLocal;
	nvrhi::BufferHandle				focus;
	bool							clearFocus;
	bool							useDof, useShafts, useEdgeAA;
	bool							cinematicDof;
	float							mood[4], fear[4];
	levelMood_t						levelMood;
	bool							level;			// the view shows a level, not a menu's model
	int								numShaftSources;
	float							shaftSource[VK_POST_MAX_SHAFT_SOURCES][4];
	float							shaftColor[VK_POST_MAX_SHAFT_SOURCES][4];

	// this view
	bool							active;
	int								sceneRect[4];		// top down
	int								outRect[4];			// top down
	uint64_t						tonedSerial;		// the frame that toned belongs to
	int								tonedRect[4];
	float							jitter[2];			// render uv, top down
	int								current;			// history[current] is written this frame
	bool							useBlur;			// motion blur runs: later passes read its output
	int								bloomLevels;

	// history
	bool							haveHistory;
	uint64_t						historySerial;		// frame that wrote history[current ^ 1]
	int								historyOut[2];
	float							prevJitter[2];
	int								jitterIndex;
	int								lastTime;
} vkpp;

/*
================================================================================================

	Binding sets

================================================================================================
*/

/*
====================
VK_Post_Mip
====================
*/
static nvrhi::TextureSubresourceSet VK_Post_Mip( int mip ) {
	return nvrhi::TextureSubresourceSet( mip, 1, 0, 1 );
}

/*
====================
VK_Post_Common
====================
*/
static void VK_Post_Common( nvrhi::BindingSetDesc &d, int pushBytes ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( 13 ) ) );	// linear, clamp
	if ( pushBytes > 0 ) {
		d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, pushBytes ) );
	}
}

/*
====================
VK_Post_PreDofImage

	The input of the depth of field: motion blur's
	output, or the TAA output
====================
*/
static nvrhi::ITexture *VK_Post_PreDofImage( void ) {
	return vkpp.useBlur ? vkpp.blurred.Get() : vkpp.history[vkpp.current].Get();
}

/*
====================
VK_Post_Image

	The input of the exposure, bloom, god ray and tone map passes: the depth of field's output, or the above
====================
*/
static nvrhi::ITexture *VK_Post_Image( void ) {
	return vkpp.useDof ? vkpp.dofOut.Get() : VK_Post_PreDofImage();
}

/*
====================
VK_Post_SceneItems

	What the depth of field and god ray passes read of the visibility buffer (post_scene.glsl)
====================
*/
static void VK_Post_SceneItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, VK_VisBuffer_Clusters() ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 4, VK_Scene_Instances() ) );
}

/*
====================
VK_Post_Fill
====================
*/
static void VK_Post_Fill( int pass, int level, nvrhi::BindingSetDesc &d ) {
	VK_Post_Common( d, vkpp.passes[pass].pushBytes );
	switch ( pass ) {
		case PP_TAA:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkr.backColor ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkpp.history[vkpp.current ^ 1] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.history[vkpp.current] ) );
			break;
		case PP_MOTION_BLUR:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.history[vkpp.current] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_ViewDepth() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.blurred ) );
			break;
		case PP_EXPOSURE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkpp.exposure ) );
			break;
		case PP_BLOOM_DOWN:
			if ( level == 0 ) {
				d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			} else {
				d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level - 1 ) ) );
			}
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkpp.exposure ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			break;
		case PP_BLOOM_UP:
			// level: the level written; the first up step reads the smallest downsample
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, level + 1 >= vkpp.bloomLevels - 1 ? vkpp.bloomDown : vkpp.bloomUp,
				nvrhi::Format::UNKNOWN, VK_Post_Mip( Min( level + 1, VK_POST_BLOOM_MIPS - 1 ) ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.bloomUp, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			break;
		case PP_TONEMAP:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, level ? vkpp.bloomUp : vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( 0 ) ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vkpp.exposure ) );
			// the god rays (the TAA history stands in
			// before they are first made: the pass doesn't read it while r_vkGodRays is off)
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkpp.shafts ? vkpp.shafts.Get() : vkpp.history[0].Get() ) );
			// the lens light, with the same stand in
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkpp.lens ? vkpp.lens.Get() : vkpp.history[0].Get() ) );
			// the local brightness, with the same stand in while r_vkLocalExposure is off
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, vkpp.localLum[0] ? vkpp.localLum[0].Get() : vkpp.history[0].Get() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.toned ) );
			break;
		case PP_LENS_MASK:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) ) );
			VK_Post_SceneItems( d );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 5, vkpp.exposure ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.lensMask, nvrhi::Format::UNKNOWN, VK_Post_Mip( 0 ) ) );
			break;
		case PP_LENS_DOWN:
			// never level 0, where the shader would apply the bloom's threshold
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.lensMask, nvrhi::Format::UNKNOWN, VK_Post_Mip( Max( level, 1 ) - 1 ) ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkpp.exposure ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.lensMask, nvrhi::Format::UNKNOWN, VK_Post_Mip( Max( level, 1 ) ) ) );
			break;
		case PP_LENS:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.lensMask ) );	// every level
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkpp.lensDirt ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.lens ) );
			break;
		case PP_DOF_FOCUS:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			VK_Post_SceneItems( d );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkpp.focus ) );
			break;
		case PP_DOF_COC:
		case PP_DOF_COMPOSITE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_PreDofImage() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			VK_Post_SceneItems( d );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 5, vkpp.focus ) );
			if ( pass == PP_DOF_COMPOSITE ) {
				d.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, vkpp.dofBlur ) );
				d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.dofOut ) );
			} else {
				d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.dofHalf ) );
			}
			break;
		case PP_DOF_BLUR:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.dofHalf ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.dofBlur ) );
			break;
		case PP_SHAFT_MASK:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) ) );
			VK_Post_SceneItems( d );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.shaftMask ) );
			break;
		case PP_SHAFTS:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.shaftMask ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.shafts ) );
			break;
		case PP_EDGE_AA:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.toned ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.edgeOut ) );
			break;
		case PP_LOCAL_DOWN:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.localLum[0] ) );
			break;
		case PP_LOCAL_BLUR:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.localLum[level] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.localLum[level ^ 1] ) );
			break;
	}
}

/*
====================
VK_Post_Set
====================
*/
static nvrhi::IBindingSet *VK_Post_Set( int pass, int level ) {
	vkPostPass_t &p = vkpp.passes[pass];
	nvrhi::BindingSetDesc desc;
	VK_Post_Fill( pass, level, desc );
	return VK_KeepSet( p.sets[level], p.setDescs[level], desc, p.layout );
}

/*
====================
VK_Post_ForgetSets
====================
*/
static void VK_Post_ForgetSets( void ) {
	for ( int p = 0; p < PP_COUNT; p++ ) {
		for ( int i = 0; i < VK_POST_BLOOM_MIPS; i++ ) {
			vkpp.passes[p].sets[i] = nullptr;
			vkpp.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
		}
	}
	vkpp.finalSet = nullptr;
	vkpp.finalSetDesc = nvrhi::BindingSetDesc();
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Post_SetupPass
====================
*/
static void VK_Post_SetupPass( int index, const char *shader, int pushBytes ) {
	vkPostPass_t &pass = vkpp.passes[index];
	pass.shader = shader;
	pass.pushBytes = pushBytes;
	nvrhi::ShaderHandle cs = VK_LoadShader( shader );
	// the layout comes from a description of the set (resources may not exist yet: only slots and types count)
	nvrhi::BindingSetDesc probe;
	VK_Post_Fill( index, 1, probe );
	pass.layout = VK_LayoutFromSet( probe );
	pass.pipeline = VK_CreateComputePipeline( cs, pass.layout );
}

/*
====================
VK_Post_Init
====================
*/
void VK_Post_Init( void ) {
	// one time move of older configs to the darker defaults
	if ( r_vkLookVersion.GetInteger() < 1 ) {
		r_vkToneMap.SetInteger( 2 );
		r_vkGIIntensity.SetFloat( 0.4f );
		r_vkShadowSoftness.SetFloat( 4.0f );
		r_vkExposureMax.SetFloat( 1.0f );
		r_vkLookVersion.SetInteger( 1 );
		common->Printf( "Vulkan: look settings moved to the Doom 3 defaults (r_vkToneMap 2, r_vkGIIntensity 0.4, r_vkShadowSoftness 4, r_vkExposureMax 1)\n" );
	}
	// version 2 raises the smallest dynamic
	// resolution scale to 0.75 (half resolution read as a depth of field blur)
	if ( r_vkLookVersion.GetInteger() < 2 ) {
		if ( r_vkDynResMin.GetFloat() < 0.75f ) {
			r_vkDynResMin.SetFloat( 0.75f );
		}
		r_vkLookVersion.SetInteger( 2 );
	}
	// version 3 turns on what was built but off: skin that lets light through, eye adaptation
	// (darkens only, and by 15% at most, or bright rooms lose the look id gave them) and a little grain
	if ( r_vkLookVersion.GetInteger() < 3 ) {
		r_vkAutoExposure.SetBool( true );
		r_vkExposureMin.SetFloat( Max( r_vkExposureMin.GetFloat(), 0.85f ) );
		r_vkExposureMax.SetFloat( Min( r_vkExposureMax.GetFloat(), 1.0f ) );
		if ( r_vkFilmGrain.GetFloat() == 0.0f ) {
			r_vkFilmGrain.SetFloat( 0.15f );
		}
		r_sss.SetBool( true );
		r_vkLookVersion.SetInteger( 3 );
		common->Printf( "Vulkan: look settings version 3 (r_sss 1, r_vkAutoExposure 1, r_vkFilmGrain 0.15)\n" );
	}
	// version 4. Other games keep the picture they had, their levels were lit for it
	if ( r_vkLookVersion.GetInteger() < 4 ) {
		const bool dark = Com_IsDoom3Profile();
		r_vkExposure.SetFloat( dark ? 0.8f : 1.0f );
		r_vkContrast.SetFloat( dark ? 1.35f : 1.0f );
		r_vkFogDensity.SetFloat( dark ? 0.00002f : 0.0002f );
		r_vkLampOverlap.SetFloat( dark ? 0.0f : 0.8f );
		r_vkGIIntensity.SetFloat( dark ? 0.1f : 0.4f );
		r_vkLookVersion.SetInteger( 4 );
		common->Printf( "Vulkan: look settings version 4 (r_vkExposure %g, r_vkContrast %g, r_vkFogDensity %g, r_vkLampOverlap %g, r_vkGIIntensity %g)\n",
			r_vkExposure.GetFloat(), r_vkContrast.GetFloat(), r_vkFogDensity.GetFloat(), r_vkLampOverlap.GetFloat(), r_vkGIIntensity.GetFloat() );
	}
	// version 5. Mars City was brightened by hand (console) before r_vkPeaceLight did it,
	// and configs keep that for every level. Only exactly those values go back, any others are the player's own choice
	if ( r_vkLookVersion.GetInteger() < 5 ) {
		const float exposure = r_vkExposure.GetFloat(), contrast = r_vkContrast.GetFloat();
		if ( Com_IsDoom3Profile() && ( idMath::Fabs( contrast - 1.09f ) < 0.001f || idMath::Fabs( contrast - 1.02f ) < 0.001f
			|| ( idMath::Fabs( exposure - 1.4f ) < 0.001f && idMath::Fabs( contrast - 1.35f ) < 0.001f ) ) ) {
			r_vkExposure.SetFloat( 0.8f );
			r_vkContrast.SetFloat( 1.35f );
			r_vkLampOverlap.SetFloat( 0.0f );
			r_vkGIIntensity.SetFloat( 0.1f );
			common->Printf( "Vulkan: look settings version 5 (the dark look again, Mars City has r_vkPeaceLight)\n" );
		}
		r_vkLookVersion.SetInteger( 5 );
	}
	// version 6. At 0.45 blood looked like ketchup. Only that former default moves,
	// any other value is the player's own choice
	if ( r_vkLookVersion.GetInteger() < 6 ) {
		if ( idMath::Fabs( r_vkLiquidBody.GetFloat() - 0.45f ) < 0.001f ) {
			r_vkLiquidBody.SetFloat( 0.28f );
			common->Printf( "Vulkan: look settings version 6 (darker blood, r_vkLiquidBody 0.28)\n" );
		}
		r_vkLookVersion.SetInteger( 6 );
	}
	// version 7 (6 is the darker blood). The lamps are three times as large now; a slider that was turned up for the
	// small ones would dissolve the shadows completely
	if ( r_vkLookVersion.GetInteger() < 7 ) {
		r_vkShadowSoftness.SetFloat( Min( r_vkShadowSoftness.GetFloat(), 4.0f ) );
		if ( r_vkShadowFilter.GetFloat() == 24.0f ) {
			r_vkShadowFilter.SetFloat( 40.0f );
		}
		r_vkLookVersion.SetInteger( 7 );
		common->Printf( "Vulkan: look settings version 7 (r_vkShadowSoftness %g, r_vkShadowFilter %g, r_vkLampScale %g)\n",
			r_vkShadowSoftness.GetFloat(), r_vkShadowFilter.GetFloat(), r_vkLampScale.GetFloat() );
	}
	// version 8: the fast bounce light. Every saved config has the former default in it. Who wants the finer light back
	// sets 1 again, that stays
	if ( r_vkLookVersion.GetInteger() < 8 ) {
		if ( r_vkGIMode.GetInteger() == 1 ) {
			r_vkGIMode.SetInteger( 2 );
			common->Printf( "Vulkan: look settings version 8 (faster bounce light, r_vkGIMode 2; 1 = finer and slower)\n" );
		}
		r_vkLookVersion.SetInteger( 8 );
	}
	memset( vkpp.sceneRect, 0, sizeof( vkpp.sceneRect ) );
	vkpp.initialized = false;
	vkpp.active = false;
	vkpp.haveHistory = false;
	vkpp.historySerial = 0;
	vkpp.current = 0;
	vkpp.jitterIndex = 0;
	vkpp.lastTime = 0;
	vkpp.targetWidth = vkpp.targetHeight = 0;
	vkpp.useBlur = false;
	vkpp.bloomLevels = 0;

	vkpp.constants = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( sizeof( vkPostConstants_t ) ).setIsConstantBuffer( true )
		.setDebugName( "post constants" ).setInitialState( nvrhi::ResourceStates::ConstantBuffer ).setKeepInitialState( true ) );
	vkpp.exposure = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( 16 ).setStructStride( 16 ).setCanHaveUAVs( true )
		.setDebugName( "exposure" ).setInitialState( nvrhi::ResourceStates::ShaderResource ).setKeepInitialState( true ) );
	vkpp.clearExposure = true;

	VK_Post_SetupPass( PP_TAA, "post_taa.comp", 0 );
	VK_Post_SetupPass( PP_MOTION_BLUR, "post_motionblur.comp", 0 );
	VK_Post_SetupPass( PP_EXPOSURE, "post_exposure.comp", 0 );
	VK_Post_SetupPass( PP_BLOOM_DOWN, "post_bloom_down.comp", sizeof( vkBloomParms_t ) );
	VK_Post_SetupPass( PP_BLOOM_UP, "post_bloom_up.comp", sizeof( vkBloomParms_t ) );
	VK_Post_SetupPass( PP_TONEMAP, "post_tonemap.comp", 32 );	// + god ray scale
	vkpp.focus = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( 16 ).setStructStride( 16 ).setCanHaveUAVs( true )
		.setDebugName( "dof focus" ).setInitialState( nvrhi::ResourceStates::ShaderResource ).setKeepInitialState( true ) );
	vkpp.clearFocus = true;
	vkpp.useDof = vkpp.useShafts = vkpp.useEdgeAA = false;
	vkpp.useLens = vkpp.useLocal = false;
	vkpp.lensDirtPending = false;
	vkpp.numShaftSources = 0;
	VK_Post_SetupPass( PP_LENS_MASK, "post_lens_mask.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_LENS_DOWN, "post_bloom_down.comp", sizeof( vkBloomParms_t ) );
	VK_Post_SetupPass( PP_LENS, "post_lens.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_DOF_FOCUS, "post_dof_focus.comp", 0 );
	VK_Post_SetupPass( PP_DOF_COC, "post_dof_coc.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_DOF_BLUR, "post_dof_blur.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_DOF_COMPOSITE, "post_dof_composite.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_SHAFT_MASK, "post_shafts_mask.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_SHAFTS, "post_shafts.comp", sizeof( vkHalfParms_t ) );
	VK_Post_SetupPass( PP_EDGE_AA, "post_edgeaa.comp", 0 );
	VK_Post_SetupPass( PP_LOCAL_DOWN, "post_local_down.comp", 0 );
	VK_Post_SetupPass( PP_LOCAL_BLUR, "post_local_blur.comp", 8 );
	VK_Visor_Init();
	for ( int p = 0; p < PP_COUNT; p++ ) {
		if ( !vkpp.passes[p].pipeline ) {
			common->Warning( "Vulkan: post pipeline %s failed, post-processing is off", vkpp.passes[p].shader );
			return;
		}
	}

	vkpp.finalVS = VK_LoadShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkpp.finalPS = VK_LoadShader( "post_final.frag", nvrhi::ShaderType::Pixel );
	nvrhi::BindingSetDesc probe;
	probe.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	probe.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, NULL ) );
	vkpp.finalLayout = VK_LayoutFromSet( probe, nvrhi::ShaderType::Pixel );
	vkpp.finalPipeline = VK_CreateGraphicsPipeline( VK_FullscreenDesc( vkpp.finalVS, vkpp.finalPS, vkpp.finalLayout ), VK_BackTarget() );
	if ( !vkpp.finalPipeline ) {
		common->Warning( "Vulkan: post_final.frag failed, post-processing is off" );
		return;
	}
	vkpp.initialized = true;
}

/*
====================
VK_Post_Shutdown
====================
*/
void VK_Post_Shutdown( void ) {
	VK_Visor_Shutdown();
	vkpp.initialized = false;
	vkpp.active = false;
	VK_Post_ForgetSets();
	for ( int p = 0; p < PP_COUNT; p++ ) {
		vkpp.passes[p].pipeline = nullptr;
		vkpp.passes[p].layout = nullptr;
	}
	vkpp.finalPipeline = nullptr;
	vkpp.finalLayout = nullptr;
	vkpp.finalVS = vkpp.finalPS = nullptr;
	vkpp.constants = vkpp.exposure = nullptr;
	vkpp.history[0] = vkpp.history[1] = vkpp.blurred = vkpp.toned = vkpp.bloomDown = vkpp.bloomUp = nullptr;
	vkpp.dofHalf = vkpp.dofBlur = vkpp.dofOut = vkpp.shaftMask = vkpp.shafts = vkpp.edgeOut = nullptr;
	vkpp.lens = vkpp.lensMask = vkpp.lensDirt = nullptr;
	vkpp.lensDirtPixels.Clear();
	vkpp.lensDirtPending = false;
	vkpp.localLum[0] = vkpp.localLum[1] = nullptr;
	vkpp.focus = nullptr;
	vkpp.targetWidth = vkpp.targetHeight = 0;
	vkpp.haveHistory = false;
}

/*
================================================================================================

	Resources

================================================================================================
*/

/*
====================
VK_Post_EnsureTargets
====================
*/
static void VK_Post_EnsureTargets( void ) {
	if ( vkpp.history[0] && vkpp.targetWidth == vkr.width && vkpp.targetHeight == vkr.height ) {
		return;
	}
	vkpp.history[0] = VK_CreateImage( "post history 0", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpp.history[1] = VK_CreateImage( "post history 1", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpp.blurred = VK_CreateImage( "motion blur", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpp.toned = VK_CreateImage( "tone mapped", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	vkpp.bloomDown = VK_CreateImage( "bloom down", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::RGBA16_FLOAT, VK_POST_BLOOM_MIPS );
	vkpp.bloomUp = VK_CreateImage( "bloom up", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::RGBA16_FLOAT, VK_POST_BLOOM_MIPS );
	vkpp.targetWidth = vkr.width;
	vkpp.targetHeight = vkr.height;
	vkpp.haveHistory = false;
	// the optional targets follow the window size
	vkpp.dofHalf = vkpp.dofBlur = vkpp.dofOut = vkpp.shaftMask = vkpp.shafts = vkpp.edgeOut = nullptr;
	vkpp.lens = vkpp.lensMask = nullptr;
	vkpp.localLum[0] = vkpp.localLum[1] = nullptr;
}

/*
====================
VK_Post_LensDirtSpot

	Adds a round spot with a soft rim to the dirt. ring: how much brighter its edge is than its middle, as
	a grain of dust out of focus looks.
====================
*/
static void VK_Post_LensDirtSpot( float *dirt, int width, int height, float x, float y, float radius, float stretch, float angle,
								  float amount, float ring ) {
	const float c = idMath::Cos( angle ), s = idMath::Sin( angle );
	const int reach = (int)( radius * Max( stretch, 1.0f ) ) + 2;
	const int x1 = Max( (int)x - reach, 0 ), x2 = Min( (int)x + reach, width - 1 );
	const int y1 = Max( (int)y - reach, 0 ), y2 = Min( (int)y + reach, height - 1 );
	for ( int py = y1; py <= y2; py++ ) {
		for ( int px = x1; px <= x2; px++ ) {
			const float dx = px - x, dy = py - y;
			const float along = ( dx * c + dy * s ) / stretch, across = dy * c - dx * s;
			const float d = idMath::Sqrt( along * along + across * across ) / radius;
			if ( d >= 1.0f ) {
				continue;
			}
			const float rim = 1.0f - Square( Square( d ) );	// flat, then falling off at the edge
			dirt[py * width + px] += amount * rim * ( 1.0f + ring * Square( d ) );
		}
	}
}

/*
====================
VK_Post_MakeLensDirt

	The glass in front of the camera: grains of dust out of focus, a few smudges of a thumb and fine scratches.
	The same every time. 1 = this spot of the glass throws all the light that falls on it into the picture.
====================
*/
static const int VK_POST_DIRT_WIDTH = 1024;
static const int VK_POST_DIRT_HEIGHT = 576;

static void VK_Post_MakeLensDirt( idList<byte> &pixels ) {
	const int width = VK_POST_DIRT_WIDTH, height = VK_POST_DIRT_HEIGHT;
	idList<float> dirt;
	dirt.SetNum( width * height );
	memset( dirt.Ptr(), 0, width * height * sizeof( float ) );
	idRandom random( 1993 );
	// dust: many small grains, few large ones
	for ( int i = 0; i < 420; i++ ) {
		const float size = random.RandomFloat();
		const float radius = 2.5f + 30.0f * size * size * size;
		VK_Post_LensDirtSpot( dirt.Ptr(), width, height, random.RandomFloat() * width, random.RandomFloat() * height, radius, 1.0f, 0.0f,
			( 0.05f + 0.25f * random.RandomFloat() ) * ( 1.0f - 0.6f * size ), 0.8f );
	}
	// smudges: wide, faint and drawn out
	for ( int i = 0; i < 26; i++ ) {
		VK_Post_LensDirtSpot( dirt.Ptr(), width, height, random.RandomFloat() * width, random.RandomFloat() * height, 14.0f + 46.0f * random.RandomFloat(),
			1.5f + 3.0f * random.RandomFloat(), random.RandomFloat() * idMath::PI, 0.03f + 0.06f * random.RandomFloat(), 0.0f );
	}
	// scratches: rows of tiny spots along a slightly bent line
	for ( int i = 0; i < 36; i++ ) {
		float x = random.RandomFloat() * width, y = random.RandomFloat() * height;
		float angle = random.RandomFloat() * idMath::TWO_PI;
		const float bend = random.CRandomFloat() * 0.01f;
		const float amount = 0.04f + 0.10f * random.RandomFloat();
		const int steps = 30 + random.RandomInt( 150 );
		for ( int j = 0; j < steps; j++ ) {
			VK_Post_LensDirtSpot( dirt.Ptr(), width, height, x, y, 1.1f, 1.0f, 0.0f, amount, 0.0f );
			x += idMath::Cos( angle );
			y += idMath::Sin( angle );
			angle += bend;
		}
	}
	pixels.SetNum( width * height );
	for ( int i = 0; i < width * height; i++ ) {
		pixels[i] = (byte)idMath::ClampInt( 0, 255, (int)( dirt[i] * 255.0f + 0.5f ) );
	}
}

/*
====================
VK_Post_EnsureEffectTargets

	Made when an effect is first turned on
====================
*/
static void VK_Post_EnsureEffectTargets( bool dof, bool shafts, bool edgeAA, bool lens, bool local ) {
	const int halfW = ( vkr.width + 1 ) / 2, halfH = ( vkr.height + 1 ) / 2;
	if ( dof && !vkpp.dofOut ) {
		vkpp.dofHalf = VK_CreateImage( "dof half", halfW, halfH, nvrhi::Format::RGBA16_FLOAT );
		vkpp.dofBlur = VK_CreateImage( "dof bokeh", halfW, halfH, nvrhi::Format::RGBA16_FLOAT );
		vkpp.dofOut = VK_CreateImage( "dof", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	}
	if ( shafts && !vkpp.shafts ) {
		vkpp.shaftMask = VK_CreateImage( "god ray mask", halfW, halfH, nvrhi::Format::RGBA16_FLOAT );
		vkpp.shafts = VK_CreateImage( "god rays", halfW, halfH, nvrhi::Format::RGBA16_FLOAT );
	}
	if ( edgeAA && !vkpp.edgeOut ) {
		vkpp.edgeOut = VK_CreateImage( "edge aa", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	}
	if ( lens && !vkpp.lens ) {
		vkpp.lens = VK_CreateImage( "lens", halfW, halfH, nvrhi::Format::RGBA16_FLOAT );
		vkpp.lensMask = VK_CreateImage( "lens mask", halfW, halfH, nvrhi::Format::RGBA16_FLOAT, VK_POST_LENS_MIPS );
	}
	if ( lens && !vkpp.lensDirt ) {
		vkpp.lensDirt = VK_CreateImage( "lens dirt", VK_POST_DIRT_WIDTH, VK_POST_DIRT_HEIGHT, nvrhi::Format::R8_UNORM );
		// the render thread uploads them (VK_Post_Resolve): the flag last, it may be looking already
		VK_Post_MakeLensDirt( vkpp.lensDirtPixels );
		vkpp.lensDirtPending = true;
	}
	if ( local && !vkpp.localLum[0] ) {
		vkpp.localLum[0] = VK_CreateImage( "local brightness", ( vkr.width + 7 ) / 8, ( vkr.height + 7 ) / 8, nvrhi::Format::R16_FLOAT );
		vkpp.localLum[1] = VK_CreateImage( "local brightness blur", ( vkr.width + 7 ) / 8, ( vkr.height + 7 ) / 8, nvrhi::Format::R16_FLOAT );
	}
}

/*
====================
VK_Post_HalfParms

	The half resolution area of the view and its share of a half resolution texture
====================
*/
static vkHalfParms_t VK_Post_HalfParms( void ) {
	vkHalfParms_t hp;
	const int texW = ( vkpp.targetWidth + 1 ) / 2, texH = ( vkpp.targetHeight + 1 ) / 2;
	hp.halfSize[0] = Min( ( vkpp.outRect[2] + 1 ) / 2, texW );
	hp.halfSize[1] = Min( ( vkpp.outRect[3] + 1 ) / 2, texH );
	hp.halfScale[0] = (float)hp.halfSize[0] / texW;
	hp.halfScale[1] = (float)hp.halfSize[1] / texH;
	hp.halfTexel[0] = 1.0f / texW;
	hp.halfTexel[1] = 1.0f / texH;
	hp.pad[0] = hp.pad[1] = 0.0f;
	return hp;
}

/*
====================
VK_Post_FindShaftSources

	The lights that throw god rays this view: the brightest ones whose origin is in the view frustum
	(parallel lights: their origin is 100000 units along their direction, so the sun projects to its place)
====================
*/
static void VK_Post_FindShaftSources( const viewDef_t *view ) {
	vkpp.numShaftSources = 0;
	if ( r_vkGodRays.GetFloat() <= 0.0f ) {
		return;
	}
	float viewProj[16];
	VK_ViewProjection( view, viewProj );	// column major, Vulkan clip space (rows top down)
	const idVec3 &viewOrigin = view->renderView.vieworg;
	float score[VK_POST_MAX_SHAFT_SOURCES];
	const int maxSources = idMath::ClampInt( 1, VK_POST_MAX_SHAFT_SOURCES, r_vkGodRaysSources.GetInteger() );
	for ( const viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
		const idMaterial *shader = vLight->lightShader;
		const float *regs = vLight->shaderRegisters;
		if ( !shader || !regs || shader->IsFogLight() || shader->IsBlendLight() || shader->IsAmbientLight()
			|| !vLight->viewSeesGlobalLightOrigin || vLight->scissorRect.IsEmpty() ) {
			continue;
		}
		// the light's color: its brightest enabled stage (as the light list evaluates it)
		idVec3 color( 0.0f, 0.0f, 0.0f );
		for ( int s = 0; s < shader->GetNumStages(); s++ ) {
			const shaderStage_t *stage = shader->GetStage( s );
			if ( !regs[ stage->conditionRegister ] ) {
				continue;
			}
			for ( int c = 0; c < 3; c++ ) {
				color[c] = Max( color[c], regs[ stage->color.registers[c] ] );
			}
		}
		const float brightest = Max( color[0], Max( color[1], color[2] ) );
		if ( brightest <= 0.01f ) {
			continue;
		}
		const idVec3 &o = vLight->globalLightOrigin;
		float clip[4];
		for ( int r = 0; r < 4; r++ ) {
			clip[r] = viewProj[r] * o[0] + viewProj[4 + r] * o[1] + viewProj[8 + r] * o[2] + viewProj[12 + r];
		}
		if ( clip[3] <= 1.0f ) {
			continue;
		}
		const float u = clip[0] / clip[3] * 0.5f + 0.5f;
		const float v = 0.5f - clip[1] / clip[3] * 0.5f;
		// the reach on screen: a quarter of the light's radius at its distance (the sun: half the view)
		const float dist = ( o - viewOrigin ).Length();
		float radius = 256.0f;
		if ( vLight->frustumTris ) {
			radius = vLight->frustumTris->bounds.GetRadius() * 0.5f;
		}
		const float reach = vLight->parallel ? 0.5f : idMath::ClampFloat( 0.05f, 0.5f, 0.25f * radius / dist * view->projectionMatrix[5] * 0.5f );
		const float sc = brightest * ( vLight->parallel ? 1.0f : 1.0f / ( 1.0f + dist / Max( radius, 1.0f ) ) );
		// keep the strongest maxSources, sorted
		int at = vkpp.numShaftSources;
		while ( at > 0 && score[at - 1] < sc ) {
			at--;
		}
		if ( at >= maxSources ) {
			continue;
		}
		const int last = Min( vkpp.numShaftSources, maxSources - 1 );
		for ( int i = last; i > at; i-- ) {
			score[i] = score[i - 1];
			memcpy( vkpp.shaftSource[i], vkpp.shaftSource[i - 1], sizeof( vkpp.shaftSource[i] ) );
			memcpy( vkpp.shaftColor[i], vkpp.shaftColor[i - 1], sizeof( vkpp.shaftColor[i] ) );
		}
		score[at] = sc;
		vkpp.shaftSource[at][0] = u;
		vkpp.shaftSource[at][1] = v;
		vkpp.shaftSource[at][2] = reach;
		// fades in from the screen's edges so a light turning into view doesn't pop
		const float edge = Min( Min( u, 1.0f - u ), Min( v, 1.0f - v ) );
		vkpp.shaftSource[at][3] = idMath::ClampFloat( 0.0f, 1.0f, edge * 8.0f );
		for ( int c = 0; c < 3; c++ ) {
			vkpp.shaftColor[at][c] = color[c] / brightest;
		}
		vkpp.shaftColor[at][3] = 1.0f;
		vkpp.numShaftSources = Min( vkpp.numShaftSources + 1, maxSources );
	}
}

/*
====================
VK_Post_BloomLevel

	Size of a bloom mip level's texture, and the part of it this view uses
====================
*/
static void VK_Post_BloomLevel( int level, int *texW, int *texH, int *usedW, int *usedH ) {
	*texW = Max( 1, ( ( vkr.width + 1 ) / 2 ) >> level );
	*texH = Max( 1, ( ( vkr.height + 1 ) / 2 ) >> level );
	// rounded up: of an odd width the last column would stay unwritten, and whatever is in there, NaN too,
	// gets into the picture as soon as the filter touches it
	const int up = ( 2 << level ) - 1;
	*usedW = Min( Max( 1, ( vkpp.outRect[2] + up ) >> ( level + 1 ) ), *texW );
	*usedH = Min( Max( 1, ( vkpp.outRect[3] + up ) >> ( level + 1 ) ), *texH );
}

/*
================================================================================================

	Per view

================================================================================================
*/

/*
====================
VK_Post_Halton
====================
*/
static float VK_Post_Halton( int index, int base ) {
	float f = 1.0f, r = 0.0f;
	while ( index > 0 ) {
		f /= base;
		r += f * ( index % base );
		index /= base;
	}
	return r;
}

/*
====================
VK_Post_Active
====================
*/
bool VK_Post_Active( void ) {
	return vkpp.active;
}

/*
====================
VK_Post_TonedView
====================
*/
nvrhi::ITexture *VK_Post_TonedView( int rect[4] ) {
	if ( vkpp.tonedSerial != vkr.frameSerial || r_vkToneMap.GetInteger() != 2 ) {
		return NULL;	// other tone curves can't be undone
	}
	memcpy( rect, vkpp.tonedRect, sizeof( vkpp.tonedRect ) );
	return vkpp.toned;
}

/*
====================
VK_Post_SceneRect
====================
*/
void VK_Post_SceneRect( int rect[4] ) {
	memcpy( rect, vkpp.sceneRect, sizeof( vkpp.sceneRect ) );
}

/*
====================
VK_Look_Peace

	0 = the dark look as set, 1 = the former look
====================
*/
static float VK_Look_Peace( const viewDef_t *view ) {
	if ( r_vkPeaceLight.GetFloat() <= 0.0f || !Com_IsDoom3Profile() ) {
		return 0.0f;
	}
	idStr map = view->renderWorld->mapName;
	map.StripPath();
	map.StripFileExtension();
	// measured in the hangar: 0.5 gives half the brightness between the two looks, a straight line only a quarter
	const float light = 1.0f - Square( 1.0f - r_vkPeaceLight.GetFloat() );
	if ( map.Icmp( "mars_city1" ) == 0 ) {
		return light;
	}
	return map.Icmp( "mc_underground" ) == 0 ? light * r_vkPeace.GetFloat() : 0.0f;
}

/*
====================
VK_Look_Value
====================
*/
float VK_Look_Value( const viewDef_t *view, float value, float former ) {
	return value + ( former - value ) * VK_Look_Peace( view );
}

/*
====================
VK_Look_Exposure
====================
*/
static float VK_Look_Exposure( const viewDef_t *view ) {
	return VK_Look_Value( view, r_vkExposure.GetFloat(), Max( r_vkExposure.GetFloat(), 1.0f ) );
}

/*
====================
VK_Look_Contrast
====================
*/
static float VK_Look_Contrast( const viewDef_t *view ) {
	// twice, because the contrast hides far more than the other settings
	const float former = Min( r_vkContrast.GetFloat(), 1.0f );
	return VK_Look_Value( view, VK_Look_Value( view, r_vkContrast.GetFloat(), former ), former );
}

/*
====================
VK_Look_Shine

	The eye adaptation is left out: its value is only on the graphics card, and in a dark room it is at its maximum.
====================
*/
void VK_Look_Shine( const viewDef_t *view, float shine[4] ) {
	const bool graded = vkpp.active && vkpp.level;
	shine[0] = graded ? VK_Look_Contrast( view ) : 1.0f;
	shine[1] = graded ? VK_Look_Exposure( view ) : 1.0f;
	shine[2] = graded && Com_IsDoom3Profile() ? r_vkDarkShine.GetFloat() : 0.0f;
	shine[3] = 0.0f;
}

/*
====================
VK_Post_LensOn
====================
*/
static bool VK_Post_LensOn( void ) {
	return r_vkLensFlare.GetFloat() > 0.0f || r_vkLensStreak.GetFloat() > 0.0f || r_vkLensDirt.GetFloat() > 0.0f;
}

/*
====================
VK_Post_BeginView
====================
*/
bool VK_Post_BeginView( const viewDef_t *view, bool historyView ) {
	vkpp.active = false;
	if ( !vkpp.initialized || !historyView || !r_vkPost.GetBool() || r_vkShowVisBuffer.GetInteger() != 0
		|| r_vkShowGBuffer.GetInteger() != 0 || r_vkShowLighting.GetInteger() != 0 ) {
		vkpp.haveHistory = false;
		return false;
	}
	VK_Post_EnsureTargets();

	const idScreenRect &vp = view->viewport;
	const int viewW = vp.x2 + 1 - vp.x1, viewH = vp.y2 + 1 - vp.y1;
	if ( viewW <= 0 || viewH <= 0 ) {
		return false;
	}
	int renderW, renderH;
	VK_Graph_RenderSize( viewW, viewH, &renderW, &renderH );
	renderW = Min( renderW, viewW );
	renderH = Min( renderH, viewH );

	// output: the view's area; scene: its bottom left corner at render resolution (top down rows)
	const nvrhi::Rect rect = VK_GLRectToTopDown( vp.x1, vp.y1, viewW, viewH, vkr.height );
	vkpp.outRect[0] = rect.minX;
	vkpp.outRect[1] = rect.minY;
	vkpp.outRect[2] = rect.maxX - rect.minX;
	vkpp.outRect[3] = rect.maxY - rect.minY;
	vkpp.sceneRect[0] = rect.minX;
	vkpp.sceneRect[1] = rect.maxY - renderH;
	vkpp.sceneRect[2] = renderW;
	vkpp.sceneRect[3] = renderH;

	// history from the frame before, at the same output size
	vkpp.current ^= 1;
	bool historyValid = vkpp.haveHistory && vkpp.historySerial + 1 == vkr.historySerial
		&& vkpp.historyOut[0] == vkpp.outRect[2] && vkpp.historyOut[1] == vkpp.outRect[3];

	// the jitter: Halton (2, 3) over 8 frames per render pixel, scaled up when the render resolution is low
	// so every output pixel keeps getting samples
	float jx = 0.0f, jy = 0.0f;
	const bool fsr = VK_Fsr_BeginView( renderW, renderH, viewW );	// it needs the jitter too
	if ( r_vkTAA.GetBool() || fsr ) {
		const float ratio = (float)viewW / renderW;
		const int phases = idMath::ClampInt( 8, 32, (int)( 8.0f * ratio * ratio + 0.5f ) );
		vkpp.jitterIndex = ( vkpp.jitterIndex % phases ) + 1;
		jx = VK_Post_Halton( vkpp.jitterIndex, 2 ) - 0.5f;
		jy = VK_Post_Halton( vkpp.jitterIndex, 3 ) - 0.5f;
	} else {
		historyValid = false;
	}
	vkpp.prevJitter[0] = historyValid ? vkpp.prevJitter[0] : jx / renderW;
	vkpp.prevJitter[1] = historyValid ? vkpp.prevJitter[1] : jy / renderH;
	vkpp.jitter[0] = jx / renderW;
	vkpp.jitter[1] = jy / renderH;
	vkpp.haveHistory = historyValid;

	// OpenGL projection, column major: ndc x moves by +2 jitter.x, ndc y (up) by -2 jitter.y (top down uv);
	// everything that draws the view (visibility buffer, forward surfaces, motion vectors) reads this matrix
	float *proj = const_cast<viewDef_t *>( view )->projectionMatrix;
	proj[8] -= 2.0f * vkpp.jitter[0];
	proj[9] += 2.0f * vkpp.jitter[1];

	VK_Post_FindShaftSources( view );
	// cameras of cutscenes have the view id 0, players theirs. The render thread reads the copies.
	// While nothing is tinted and nobody is afraid the shader skips all of it.
	vkpp.cinematicDof = !r_vkDOF.GetBool() && r_vkCinematicDOF.GetBool() && view->renderView.viewID == 0 && Com_IsDoom3Profile()
		&& cvarSystem->GetCVarBool( "g_inCutscene" );
	vkpp.levelMood = R_LevelMood( view->renderWorld->mapName, r_vkLevelTint.GetFloat() );
	vkpp.level = !view->renderWorld->mapName.IsEmpty();
	vkpp.fear[0] = idMath::ClampFloat( 0.0f, 1.0f, r_vkFear.GetFloat() ) * r_vkFearEffects.GetFloat();
	vkpp.fear[2] = view->renderView.time * 0.001f;
	// two beats close together, then a pause; faster the worse it is
	const float beat = fmodf( vkpp.fear[2] * ( 1.0f + 0.7f * vkpp.fear[0] ), 1.0f );
	vkpp.fear[1] = Max( expf( -Square( ( beat - 0.15f ) / 0.07f ) ), 0.7f * expf( -Square( ( beat - 0.4f ) / 0.08f ) ) );
	vkpp.mood[3] = r_vkLevelTint.GetFloat() > 0.0f || vkpp.fear[0] > 0.0f ? 1.0f : 0.0f;	// neither: the shader skips both
	// a menu's picture of a model is no place with lamps
	VK_Post_EnsureEffectTargets( r_vkDOF.GetBool() || vkpp.cinematicDof, r_vkGodRays.GetFloat() > 0.0f, r_vkEdgeAA.GetBool(),
		VK_Post_LensOn(), vkpp.level && r_vkLocalExposure.GetFloat() > 0.0f );
	VK_Visor_BeginView( view, vkpp.outRect );

	vkpp.active = true;
	return true;
}

/*
====================
VK_Post_Dispatch
====================
*/
static void VK_Post_Dispatch( nvrhi::ICommandList *cmd, int pass, int level, int width, int height, int groupSize,
							  const void *push = NULL, int pushBytes = 0 ) {
	nvrhi::IBindingSet *set = VK_Post_Set( pass, level );
	if ( !set ) {
		return;
	}
	nvrhi::ComputeState state;
	state.pipeline = vkpp.passes[pass].pipeline;
	state.bindings = { set };
	cmd->setComputeState( state );
	if ( push ) {
		cmd->setPushConstants( push, pushBytes );
	}
	cmd->dispatch( ( width + groupSize - 1 ) / groupSize, ( height + groupSize - 1 ) / groupSize );
}

/*
====================
VK_Post_Resolve
====================
*/
void VK_Post_Resolve( nvrhi::ICommandList *cmd, const viewDef_t *view, bool lit ) {
	if ( !vkpp.active ) {
		return;
	}
	vkpp.active = false;
	if ( !VK_Material_ViewDepth() || !VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) {
		return;
	}
	if ( vkpp.clearExposure ) {
		cmd->clearBufferUInt( vkpp.exposure, 0 );
		vkpp.clearExposure = false;
	}

	const int outW = vkpp.outRect[2], outH = vkpp.outRect[3];
	vkpp.tonedSerial = vkr.frameSerial;
	memcpy( vkpp.tonedRect, vkpp.outRect, sizeof( vkpp.tonedRect ) );
	// bloom levels while the smallest stays at least 2 pixels
	int bloomLevels = 0;
	if ( r_vkBloom.GetFloat() > 0.0f ) {
		while ( bloomLevels < VK_POST_BLOOM_MIPS && ( outW >> ( bloomLevels + 1 ) ) >= 2 && ( outH >> ( bloomLevels + 1 ) ) >= 2 ) {
			bloomLevels++;
		}
	}

	// frame time for the exposure adaptation
	const int now = Sys_Milliseconds();
	const float frameTime = vkpp.lastTime ? Min( ( now - vkpp.lastTime ) * 0.001f, 0.25f ) : 0.0f;
	vkpp.lastTime = now;

	vkPostConstants_t c;
	memset( &c, 0, sizeof( c ) );
	memcpy( c.sceneRect, vkpp.sceneRect, sizeof( c.sceneRect ) );
	memcpy( c.outRect, vkpp.outRect, sizeof( c.outRect ) );
	c.jitter[0] = vkpp.jitter[0];
	c.jitter[1] = vkpp.jitter[1];
	c.jitter[2] = vkpp.prevJitter[0];
	c.jitter[3] = vkpp.prevJitter[1];
	c.taa[0] = r_vkTAAFeedback.GetFloat();
	// without the lit image this frame the depth and motion are stale: no history
	c.taa[1] = ( vkpp.haveHistory && lit ) ? 1.0f : 0.0f;
	// the reconstruction kernel widens with the upscale so it covers a render pixel
	c.taa[2] = Max( 1.0f, (float)outW / vkpp.sceneRect[2] );
	c.taa[3] = r_vkTAAReact.GetBool() ? 1.0f : 0.0f;
	const bool headset = R_Stats_Eyes() > 0;	// without what makes people sick in one
	c.motionBlur[0] = r_vkMotionBlur.GetFloat();
	c.motionBlur[1] = r_vkMotionBlurMax.GetFloat();
	c.motionBlur[2] = (float)r_vkMotionBlurSamples.GetInteger();
	c.motionBlur[3] = lit && !headset && r_vkMotionBlur.GetFloat() > 0.0f ? 1.0f : 0.0f;
	c.exposure[0] = vkpp.level ? VK_Look_Exposure( view ) : 1.0f;
	c.exposure[1] = r_vkAutoExposure.GetBool() ? 1.0f : 0.0f;
	c.exposure[2] = r_vkExposureKey.GetFloat();
	c.exposure[3] = 1.0f - expf( -frameTime * r_vkExposureSpeed.GetFloat() );
	c.exposure2[0] = r_vkExposureMin.GetFloat();
	c.exposure2[1] = Max( r_vkExposureMax.GetFloat(), r_vkExposureMin.GetFloat() );
	c.exposure2[2] = frameTime;
	// the up chain adds one level each step: the intensity is shared out over them
	c.bloom[0] = bloomLevels > 0 ? r_vkBloom.GetFloat() / bloomLevels : 0.0f;
	// the lens chain, like the bloom's: levels while the smallest stays at least 2 pixels
	int lensLevels = 0;
	while ( lensLevels < VK_POST_LENS_MIPS && ( outW >> ( lensLevels + 1 ) ) >= 2 && ( outH >> ( lensLevels + 1 ) ) >= 2 ) {
		lensLevels++;
	}
	vkpp.useLens = lit && !headset && VK_Post_LensOn() && vkpp.lens && vkpp.lensMask && vkpp.lensDirt && lensLevels > 0;
	c.flare[0] = r_vkLensFlare.GetFloat();
	c.flare[1] = r_vkLensStreak.GetFloat();
	c.flare[2] = r_vkLensDirt.GetFloat();
	c.flare[3] = r_vkLensThreshold.GetFloat();
	c.flare2[0] = (float)lensLevels;
	c.flare2[1] = (float)outW / Max( outH, 1 );
	c.flare2[3] = vkpp.useLens ? 1.0f : 0.0f;
	c.bloom[1] = r_vkBloomThreshold.GetFloat();
	c.bloom[2] = r_vkBloomKnee.GetFloat();
	c.bloom[3] = (float)bloomLevels;
	c.lens[0] = headset ? 0.0f : r_vkChromaticAberration.GetFloat();
	c.lens[1] = headset ? 0.0f : r_vkVignette.GetFloat();
	c.lens[2] = r_vkSaturation.GetFloat();
	c.lens[3] = 1.0f;
	if ( vkpp.level ) {
		c.lens[3] = VK_Look_Contrast( view );
	}
	c.film[0] = headset ? 0.0f : r_vkFilmGrain.GetFloat();
	c.film[1] = r_vkSharpen.GetFloat();
	c.film[2] = (float)( vkr.frameSerial & 1023 );
	c.film[3] = (float)r_vkToneMap.GetInteger();
	c.exposure2[3] = r_vkToneMapKnee.GetFloat();
	c.sizes[0] = (float)vkpp.targetWidth;
	c.sizes[1] = (float)vkpp.targetHeight;
	c.sizes[2] = (float)vkr.width;
	c.sizes[3] = (float)vkr.height;
	c.mood[3] = vkpp.mood[3];
	for ( int i = 0; i < 3; i++ ) {
		c.mood[i] = vkpp.levelMood.shadows[i];
		c.moodMids[i] = vkpp.levelMood.mids[i];
		c.moodHighs[i] = vkpp.levelMood.highlights[i];
	}
	c.moodMids[3] = vkpp.levelMood.saturation;
	memcpy( c.fear, vkpp.fear, sizeof( c.fear ) );
	// the local brightness image covers the view an eighth as large
	const int localW = ( outW + 7 ) / 8, localH = ( outH + 7 ) / 8;
	vkpp.useLocal = lit && vkpp.level && r_vkLocalExposure.GetFloat() > 0.0f && vkpp.localLum[0];
	c.localExposure[0] = vkpp.useLocal ? r_vkLocalExposure.GetFloat() : 0.0f;
	c.localExposure[1] = log2f( r_vkLocalExposurePivot.GetFloat() );
	c.localExposure[2] = r_vkLocalExposureRange.GetFloat();
	c.localExposure[3] = r_vkLocalExposureEdge.GetFloat();
	c.localExposure2[0] = (float)localW;
	c.localExposure2[1] = (float)localH;
	c.localExposure2[2] = 1.0f / ( 8.0f * ( ( vkpp.targetWidth + 7 ) / 8 ) );
	c.localExposure2[3] = 1.0f / ( 8.0f * ( ( vkpp.targetHeight + 7 ) / 8 ) );
	vkpp.useDof = lit && !headset && ( r_vkDOF.GetBool() || vkpp.cinematicDof ) && r_vkDOFStrength.GetFloat() > 0.0f;
	vkpp.useShafts = lit && r_vkGodRays.GetFloat() > 0.0f && vkpp.numShaftSources > 0;
	vkpp.useEdgeAA = r_vkEdgeAA.GetBool();
	// the targets were made in VK_Post_BeginView (on the thread that makes resources)
	vkpp.useDof = vkpp.useDof && vkpp.dofOut;
	vkpp.useShafts = vkpp.useShafts && vkpp.shafts;
	vkpp.useEdgeAA = vkpp.useEdgeAA && vkpp.edgeOut;
	if ( vkpp.clearFocus ) {
		cmd->clearBufferUInt( vkpp.focus, 0 );
		vkpp.clearFocus = false;
	}
	c.dof[0] = vkpp.useDof ? 1.0f : 0.0f;
	c.dof[1] = r_vkDOFFocusDistance.GetFloat();
	c.dof[2] = r_vkDOFFocusRange.GetFloat();
	c.dof[3] = r_vkDOFStrength.GetFloat();
	c.dof2[0] = r_vkDOFMaxBlur.GetFloat() * outH / 1080.0f;	// the same share of the screen at any resolution
	c.dof2[1] = r_vkDOFBokeh.GetFloat();
	c.dof2[2] = r_vkDOFBokehThreshold.GetFloat();
	c.dof2[3] = 1.0f - expf( -frameTime * r_vkDOFFocusSpeed.GetFloat() );
	c.shafts[0] = r_vkGodRays.GetFloat();
	c.shafts[1] = vkpp.useShafts ? (float)vkpp.numShaftSources : 0.0f;
	c.shafts[2] = r_vkGodRaysThreshold.GetFloat();
	c.shafts[3] = r_vkGodRaysDecay.GetFloat();
	c.shafts2[0] = (float)r_vkGodRaysSamples.GetInteger();
	c.shafts2[1] = r_vkGodRaysLength.GetFloat();
	memcpy( c.shaftSource, vkpp.shaftSource, sizeof( c.shaftSource ) );
	memcpy( c.shaftColor, vkpp.shaftColor, sizeof( c.shaftColor ) );
	c.edgeAA[0] = vkpp.useEdgeAA ? 1.0f : 0.0f;
	c.edgeAA[1] = r_vkEdgeAAThreshold.GetFloat();
	c.edgeAA[2] = r_vkEdgeAAMinContrast.GetFloat();
	c.edgeAA[3] = r_vkEdgeAASubpixel.GetFloat();
	cmd->writeBuffer( vkpp.constants, &c, sizeof( c ) );

	// temporal upscale, motion blur, exposure
	vkpp.useBlur = c.motionBlur[3] > 0.0f;
	vkpp.bloomLevels = bloomLevels;
	// writes the same texture as our own upscaler
	if ( !VK_Fsr_Upscale( cmd, view, vkpp.history[vkpp.current], outW, outH, vkpp.jitter, vkpp.prevJitter, frameTime, c.taa[1] <= 0.0f ) ) {
		VK_Post_Dispatch( cmd, PP_TAA, 0, outW, outH, 8 );
	}
	if ( vkpp.useBlur ) {
		VK_Post_Dispatch( cmd, PP_MOTION_BLUR, 0, outW, outH, 8 );
	}
	// depth of field on the scene linear image,
	// before the exposure and bloom (so bokeh discs bloom like the highlights they are)
	vkHalfParms_t hp = VK_Post_HalfParms();
	if ( vkpp.useDof ) {
		VK_Post_Dispatch( cmd, PP_DOF_FOCUS, 0, 1, 1, 1 );
		VK_Post_Dispatch( cmd, PP_DOF_COC, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
		VK_Post_Dispatch( cmd, PP_DOF_BLUR, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
		VK_Post_Dispatch( cmd, PP_DOF_COMPOSITE, 0, outW, outH, 8, &hp, sizeof( hp ) );
	}
	VK_Post_Dispatch( cmd, PP_EXPOSURE, 0, 1, 1, 1 );

	// bloom: down to the smallest level, then up again
	for ( int level = 0; level < bloomLevels; level++ ) {
		int texW, texH, usedW, usedH;
		VK_Post_BloomLevel( level, &texW, &texH, &usedW, &usedH );
		vkBloomParms_t bp;
		bp.destSize[0] = usedW;
		bp.destSize[1] = usedH;
		bp.level = level;
		bp.pad = 0;
		if ( level == 0 ) {
			bp.sourceScale[0] = (float)outW / vkpp.targetWidth;
			bp.sourceScale[1] = (float)outH / vkpp.targetHeight;
			bp.sourceTexel[0] = 1.0f / vkpp.targetWidth;
			bp.sourceTexel[1] = 1.0f / vkpp.targetHeight;
		} else {
			int sTexW, sTexH, sUsedW, sUsedH;
			VK_Post_BloomLevel( level - 1, &sTexW, &sTexH, &sUsedW, &sUsedH );
			bp.sourceScale[0] = (float)sUsedW / sTexW;
			bp.sourceScale[1] = (float)sUsedH / sTexH;
			bp.sourceTexel[0] = 1.0f / sTexW;
			bp.sourceTexel[1] = 1.0f / sTexH;
		}
		VK_Post_Dispatch( cmd, PP_BLOOM_DOWN, level, usedW, usedH, 8, &bp, sizeof( bp ) );
	}
	for ( int level = bloomLevels - 2; level >= 0; level-- ) {
		int texW, texH, usedW, usedH, lTexW, lTexH, lUsedW, lUsedH;
		VK_Post_BloomLevel( level, &texW, &texH, &usedW, &usedH );
		VK_Post_BloomLevel( level + 1, &lTexW, &lTexH, &lUsedW, &lUsedH );
		vkBloomParms_t bp;
		bp.destSize[0] = usedW;
		bp.destSize[1] = usedH;
		bp.level = level;
		bp.pad = 0;
		bp.sourceScale[0] = (float)lUsedW / lTexW;
		bp.sourceScale[1] = (float)lUsedH / lTexH;
		bp.sourceTexel[0] = 1.0f / lTexW;
		bp.sourceTexel[1] = 1.0f / lTexH;
		VK_Post_Dispatch( cmd, PP_BLOOM_UP, level, usedW, usedH, 8, &bp, sizeof( bp ) );
	}

	// the lens, added by the tone map
	if ( vkpp.lensDirtPending ) {
		cmd->writeTexture( vkpp.lensDirt, 0, 0, vkpp.lensDirtPixels.Ptr(), VK_POST_DIRT_WIDTH, VK_POST_DIRT_WIDTH * VK_POST_DIRT_HEIGHT );
		vkpp.lensDirtPending = false;
	}
	if ( vkpp.useLens ) {
		VK_Post_Dispatch( cmd, PP_LENS_MASK, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
		for ( int level = 1; level < lensLevels; level++ ) {
			int texW, texH, usedW, usedH, sTexW, sTexH, sUsedW, sUsedH;
			VK_Post_BloomLevel( level, &texW, &texH, &usedW, &usedH );
			VK_Post_BloomLevel( level - 1, &sTexW, &sTexH, &sUsedW, &sUsedH );
			vkBloomParms_t bp;
			bp.destSize[0] = usedW;
			bp.destSize[1] = usedH;
			bp.level = level;
			bp.pad = 0;
			bp.sourceScale[0] = (float)sUsedW / sTexW;
			bp.sourceScale[1] = (float)sUsedH / sTexH;
			bp.sourceTexel[0] = 1.0f / sTexW;
			bp.sourceTexel[1] = 1.0f / sTexH;
			VK_Post_Dispatch( cmd, PP_LENS_DOWN, level, usedW, usedH, 8, &bp, sizeof( bp ) );
		}
		VK_Post_Dispatch( cmd, PP_LENS, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
	}

	// god rays, added by the tone map
	if ( vkpp.useShafts ) {
		VK_Post_Dispatch( cmd, PP_SHAFT_MASK, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
		VK_Post_Dispatch( cmd, PP_SHAFTS, 0, hp.halfSize[0], hp.halfSize[1], 8, &hp, sizeof( hp ) );
	}

	// local exposure: the brightness of each place of the picture, read by the tone map
	if ( vkpp.useLocal ) {
		static const int along[2][2] = { { 1, 0 }, { 0, 1 } };
		VK_Post_Dispatch( cmd, PP_LOCAL_DOWN, 0, localW, localH, 8 );
		VK_Post_Dispatch( cmd, PP_LOCAL_BLUR, 0, localW, localH, 8, along[0], sizeof( along[0] ) );
		VK_Post_Dispatch( cmd, PP_LOCAL_BLUR, 1, localW, localH, 8, along[1], sizeof( along[1] ) );
	}

	// tone map
	{
		int texW, texH, usedW, usedH;
		VK_Post_BloomLevel( 0, &texW, &texH, &usedW, &usedH );
		// + the god ray texture's scale, which is the lens texture's too
		float tp[8] = { (float)usedW / texW, (float)usedH / texH, 1.0f / texW, 1.0f / texH,
			hp.halfScale[0], hp.halfScale[1], hp.halfTexel[0], hp.halfTexel[1] };
		// variant 1 reads the up chain, 0 the first downsample (a one level chain, or no bloom)
		VK_Post_Dispatch( cmd, PP_TONEMAP, bloomLevels > 1 ? 1 : 0, outW, outH, 8, tp, sizeof( tp ) );
	}

	// edge anti-aliasing of the tone mapped image
	if ( vkpp.useEdgeAA ) {
		VK_Post_Dispatch( cmd, PP_EDGE_AA, 0, outW, outH, 8 );
	}

	// what lies on the visor, over the finished picture (the edge AA output when it ran)
	nvrhi::ITexture *last = VK_Visor_Resolve( cmd, vkpp.useEdgeAA && vkpp.edgeOut ? vkpp.edgeOut.Get() : vkpp.toned.Get() );

	// final: sharpen, grain, dither into the view's area of the window framebuffer
	nvrhi::BindingSetDesc fdesc;
	fdesc.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	fdesc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, last ) );
	if ( !vkpp.finalSet || vkpp.finalSetDesc != fdesc ) {
		vkpp.finalSet = vkr.device->createBindingSet( fdesc, vkpp.finalLayout );
		vkpp.finalSetDesc = fdesc;
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkpp.finalPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewport( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.viewport.addScissorRect( nvrhi::Rect( vkpp.outRect[0], vkpp.outRect[0] + outW, vkpp.outRect[1], vkpp.outRect[1] + outH ) );
	state.bindings = { vkpp.finalSet };
	cmd->setGraphicsState( state );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );

	// this frame's output is the next frame's history
	vkpp.haveHistory = true;
	vkpp.historySerial = vkr.historySerial;
	vkpp.historyOut[0] = outW;
	vkpp.historyOut[1] = outH;
	vkpp.prevJitter[0] = vkpp.jitter[0];
	vkpp.prevJitter[1] = vkpp.jitter[1];
}

