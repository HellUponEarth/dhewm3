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
// Global illumination and volumetric fog of the Vulkan renderer.
//
// World passes (once per view, on the async compute queue with r_vkGIAsync 1):
//   light grid      camera centered cascades of 16^3 cells listing the lights that touch them
//   probe trace     the rays of one irradiance volume cascade (round robin), hits registered in the
//                   world radiance cache
//   cache shade     the cache entries on the request list: direct light through the light grid with ray
//                   traced shadows, emissive, further bounces from last frame's volumes
//   probe update    the traced cascade's octahedral irradiance and visibility tiles (DDGI)
//   fog             froxel injection (lights, shadows, volumes) and front to back integration
// View passes (graphics queue, before the deferred lighting):
//   final gather    one ray per gather pixel (r_vkGIResolution pixels apart): cache radiance, volume
//                   fallback, projected to 2 band SH per color channel
//   denoise         separable bilateral blur at gather resolution (normal, depth, hit distance weights)
//   resolve         temporal accumulation at gather resolution
// The deferred lighting pass upsamples the result (joint bilateral) and evaluates the SH for the pixel's
// normal (LIGHTING_GI); the lighting composite applies the fog (scattered light and transmittance at the
// pixel's view distance). Nothing GI related is stored at full resolution.
//
// Everything here needs the ray tracing world: without a TLAS (r_vkRayTracing 0) only the fog runs, unshadowed.

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"	// idRenderModelPrt

#include "renderer/Vulkan/vk_local.h"
#include "framework/GameProfile.h"

idCVar r_vkGI( "r_vkGI", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced global illumination (irradiance volumes, radiance cache, final gather); 0 = direct light only" );
// Doom 3's levels were lit for direct light only; a full bounce fills the dark corners the art relies on, so the default
// keeps the bounce faint. See r_vkExposure in vk_post.cpp for the other values of the dark look
idCVar r_vkGIIntensity( "r_vkGIIntensity", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of the indirect diffuse light (1 = physically full bounce, brighter than Doom 3 was lit for)" );
idCVar r_vkGIAsync( "r_vkGIAsync", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"run the GI world passes and the fog on the async compute queue (needs r_vkAsyncCompute)" );
idCVar r_vkGIResolution( "r_vkGIResolution", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"pixels per final gather ray in x and y (1 full resolution, 2 a quarter of the rays, 4 a sixteenth)", 1, 4 );
idCVar r_vkGIRayLength( "r_vkGIRayLength", "2048", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "length of the final gather rays (world units)" );
idCVar r_vkGIDenoise( "r_vkGIDenoise", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "bilateral blur of the gathered GI" );
idCVar r_vkGITemporal( "r_vkGITemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "temporal accumulation of the GI" );
idCVar r_vkGIMaxFrames( "r_vkGIMaxFrames", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most frames the temporal filter averages (more: smoother, slower to react)", 1, 64 );
idCVar r_vkGIProbeCascades( "r_vkGIProbeCascades", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"irradiance volume cascades of 16^3 probes around the camera", 1, 6 );
idCVar r_vkGIProbeSpacing( "r_vkGIProbeSpacing", "64", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance between the probes of the finest cascade (world units, doubles per cascade)" );
idCVar r_vkGIProbeRays( "r_vkGIProbeRays", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "rays per probe update (16, 32 or 64)", 16, 64 );
idCVar r_vkGIProbeHysteresis( "r_vkGIProbeHysteresis", "0.97", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of a probe's old irradiance kept per update" );
idCVar r_vkGICacheEntries( "r_vkGICacheEntries", "262144", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"world radiance cache entries (rounded to a power of 2, 64 bytes each)" );
idCVar r_vkGICacheRequests( "r_vkGICacheRequests", "32768", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most radiance cache entries shaded per frame" );
idCVar r_vkGICacheCell( "r_vkGICacheCell", "10", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"radiance cache cell size near the camera (world units, grows with distance)" );
idCVar r_vkGICacheReshade( "r_vkGICacheReshade", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"frames a radiance cache entry is reused before it is shaded again" );
idCVar r_vkGICacheLights( "r_vkGICacheLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"lights with shadow rays per radiance cache entry (more lights of a cell are left out)" );
idCVar r_vkGIBounce( "r_vkGIBounce", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the further bounces (0 = one bounce)" );
// The strength of the bounce light (r_vkGIIntensity) also lifts what glows and the white walls; this lifts what the dark
// paint of the levels swallows, so that a lamp on a red pipe shows red on the wall across. No cost, no passes of its own.
idCVar r_vkGIColorBoost( "r_vkGIColorBoost", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much more light dark surfaces throw on their surroundings in their own color: 0 = as dark as they are painted, 0.5 = like their display color, 1 = like the brightest paint", 0.0f, 1.0f );
idCVar r_vkGIFlashlight( "r_vkGIFlashlight", "12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strength of the light that what the flashlight hits throws on its surroundings (1 = like the light of every lamp)", 0.0f, 16.0f );
idCVar r_vkGIGridCell( "r_vkGIGridCell", "128", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light grid cell size of the finest cascade (world units, doubles per cascade)" );
idCVar r_vkGIGridCascades( "r_vkGIGridCascades", "6", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "light grid cascades", 1, 8 );
idCVar r_vkGIGridLights( "r_vkGIGridLights", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "most lights per light grid cell", 4, 64 );

// A second way to gather the bounce light, after Unreal Engine's Lumen, next to the one ray per pixel of
// r_vkGIMode 0: few probes on the screen with many rays each, aimed at where the light comes from, blended
// into the pixels (shaders/sp_common.glsl lists the passes). At 1080p both trace about 520000 rays a frame. With it come:
// surroundings off screen with their own materials and lights (GlassReflections.cpp), the strongest lights
// first, a cache that follows switched and flickering lights within a few frames, and probes that step out
// of walls. r_vkGIMode 0 is the former code path, none of this runs or takes memory then.
idCVar r_vkGIMode( "r_vkGIMode", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"how the bounce light is gathered: 2 = fast: one ray per 4x4 pixels, better aimed, the depth buffer first, 1 = finer and slower: screen probes (Lumen style), 0 = one ray per pixel (the former way)", 0, 2 );
idCVar r_vkGIQuality( "r_vkGIQuality", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkGIMode 1: 0 = low (a probe per 24 pixels, 0.4x the rays), 1 = medium (16 pixels, fewer extra probes), 2 = high (16 pixels), 3 = ultra (10 pixels, 2.5x the rays); r_vkGIMode 2: 3 = four times the rays", 0, 3 );
idCVar r_vkGIProbeReach( "r_vkGIProbeReach", "768", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkGIMode 1: length of the screen probes' rays; what is further away comes from the irradiance volumes (world units)", 64.0f, 4096.0f );
idCVar r_vkGIScreenTrace( "r_vkGIScreenTrace", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2: rays look at the depth buffer first, which has details the ray tracing world lacks" );
idCVar r_vkGIImportance( "r_vkGIImportance", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1: more rays towards where last frame's light came from" );
idCVar r_vkGIProbeFilter( "r_vkGIProbeFilter", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1: neighboring screen probes share their rays" );
idCVar r_vkGIProbeFrames( "r_vkGIProbeFrames", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkGIMode 1: most frames a screen probe averages (more: smoother, slower to react)", 1, 64 );
idCVar r_vkGIReact( "r_vkGIReact", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2: the bounce light of lights that switch, flicker or move is updated at once" );
idCVar r_vkGIRelocate( "r_vkGIRelocate", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2: irradiance volume probes in or right at a wall step aside" );
idCVar r_vkGIRayShare( "r_vkGIRayShare", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkGIMode 1: a screen probe traces 1 = all, 2 = every other, 4 = every fourth direction per frame and keeps the others from the frames before", 1, 4 );
idCVar r_vkSwapHistory( "r_vkSwapHistory", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: the bounce light, fog and reflections of the last frame change places with this frame's instead of being copied" );
idCVar r_vkGICompact( "r_vkGICompact", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1: collect the rays that the depth buffer couldn't answer and trace only those, instead of probe by probe (same picture, 16 MB at 1080p)" );
idCVar r_vkGIVolumeShare( "r_vkGIVolumeShare", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2: 1 = all irradiance volume probes of a cascade are updated at its turn, 2 = half, 4 = a quarter; always all near changing lights", 1, 4 );
idCVar r_vkGIAuto( "r_vkGIAuto", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2: fewer bounce light and reflection rays while the GPU needs more than 90% of r_vkGIAutoMs per frame" );
idCVar r_vkGIAutoMs( "r_vkGIAutoMs", "16.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "GPU time per frame that r_vkGIAuto aims for", 4.0f, 100.0f );
// The levels are being relit so that every glowing surface has a light entity (user, 2026-12-30). There the glow must not light
// the room a second time; it also was the noisiest light of the path tracer, which only finds a lamp by chance.
idCVar r_vkGlowLight( "r_vkGlowLight", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"glowing materials light the room by themselves (bounce light, path tracing); 0 = only light entities do, for relit levels" );
// no cost of its own but a second look into the cache's bucket for rays that do need them
idCVar r_vkGILateTextures( "r_vkGILateTextures", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"bounce light rays read the textures of what they hit only where the radiance cache has no fresh light yet (same picture); 0 = always" );
// The ambient occlusion on top of the rays' light made corners darker than the reference. 1 costs nothing. 2 is one short ray
// for every second gather pixel and the blur of gi_denoise.comp, about half of the gather on top: right at the foot of
// things too, but in the levels it measured no better than 1. See sp_near.glsl
idCVar r_vkGIContact( "r_vkGIContact", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkGIMode 1 and 2, bounce light in corners and under things: 0 = darkened by the ambient occlusion, 1 = as the rays see it (closer to the reference), 2 = r_vkGIMode 1 also traces short rays to what is close to each pixel (slower)", 0, 2 );
idCVar r_vkGIReference( "r_vkGIReference", "0", CVAR_RENDERER | CVAR_BOOL,
	"brute force bounce light that converges while the camera stands still, to compare the real time ones with (very slow)" );
idCVar r_vkShowGI( "r_vkShowGI", "0", CVAR_RENDERER | CVAR_INTEGER,
	"1 = bounce light alone, 2 = screen probes, 3 = what they see, 4 = radiance cache cells, 5 = ray lengths, 6 = ray ends (red screen, green world, blue none), 7 = averaged frames (2, 3, 5, 6 need r_vkGIMode 1)", 0, 7 );

idCVar r_vkVolumetricFog( "r_vkVolumetricFog", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"froxel volumetric fog lit by the Doom 3 lights and the irradiance volumes" );
// this fog is tuned for Doom 3's small dark rooms. Quake 4 has space
// scenes and wide outdoor areas lit by very large lights, which turned them grey to white. It has its own
// switch, because an existing Quake 4 config already has r_vkVolumetricFog 1 archived.
static idCVar r_vkQuake4Fog( "r_vkQuake4Fog", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"allow r_vkVolumetricFog in Quake 4 too" );
// Every lamp lights the air, so thick fog lays a grey veil over all that should be black
idCVar r_vkFogDensity( "r_vkFogDensity", "0.00002", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "fog extinction per world unit (0.0002 = thick, greys out the dark)" );
// Beams without the veil: only the air that a strong lamp lights scatters more. The shares come from pictures of real levels
idCVar r_vkLightShafts( "r_vkLightShafts", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strength of the light shafts of strong lamps in the fog, 0 = none; needs r_vkVolumetricFog 1 and ray traced shadows", 0.0f, 8.0f );
static idCVar r_vkLightShaftStart( "r_vkLightShaftStart", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of a lamp from which on it has a light shaft; lower = also weaker lamps", 0.0f, 4.0f );
static idCVar r_vkLightShaftReach( "r_vkLightShaftReach", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"where a shaft has lost half of its light, in shares of the lamp's light radius; higher = longer and weaker shafts", 0.05f, 4.0f );
static idCVar r_vkLightShaftFlashlight( "r_vkLightShaftFlashlight", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strength of the flashlight's shaft next to that of a lamp", 0.0f, 4.0f );
static idCVar r_vkLightShaftRays( "r_vkLightShaftRays", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"shadow rays per froxel inside light shafts; more = less grain, slower", 1, 4 );
idCVar r_vkFogAnisotropy( "r_vkFogAnisotropy", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Henyey-Greenstein g of the fog (0 even, towards 1 bright towards the lights)", -0.9f, 0.9f );
idCVar r_vkFogDistance( "r_vkFogDistance", "4096", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "far end of the fog volume (world units)" );
idCVar r_vkFogGridWidth( "r_vkFogGridWidth", "160", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxels across the view", 16, 480 );
idCVar r_vkFogGridHeight( "r_vkFogGridHeight", "90", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxels down the view", 9, 270 );
idCVar r_vkFogSlices( "r_vkFogSlices", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxel depth slices", 16, 128 );
idCVar r_vkFogShadowedLights( "r_vkFogShadowedLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"without r_vkFogPickLight: lights with shadow rays per froxel (more lights of a cell are left out); 0 = no shadow rays" );
idCVar r_vkFogPickLight( "r_vkFogPickLight", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"one shadow ray per froxel, to a lamp drawn by its share of the light there, instead of one for each of r_vkFogShadowedLights; 0 = one each" );
idCVar r_vkFogAmbient( "r_vkFogAmbient", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the irradiance volumes' light in the fog" );
idCVar r_vkFogTemporal( "r_vkFogTemporal", "0.9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of last frame's froxels kept (0 = no temporal filter)", 0.0f, 0.98f );
static idCVar r_vkGIReactVolumes( "r_vkGIReactVolumes", "0.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of its old light that an irradiance volume keeps per update next to a light that changes (0.7 = bounce light follows its lamps as slowly as before)", 0.0f, 0.95f );
static idCVar r_vkGIReactFog( "r_vkGIReactFog", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of its old light that the fog keeps per frame next to a light that changes (1 = as before, r_vkFogTemporal alone)", 0.0f, 1.0f );
static idCVar r_vkFogInterleave( "r_vkFogInterleave", "1", CVAR_RENDERER | CVAR_BOOL,
	"light half of the fog in every frame, the halves take turns (0 = all of it, slower; needs r_vkFogTemporal)" );
static idCVar r_vkFogSkipHidden( "r_vkFogSkipHidden", "1", CVAR_RENDERER | CVAR_BOOL,
	"don't light the fog behind walls (0 = light all of it, slower; for comparisons)" );
// steam, smoke and dust take the light of their place instead of
// glowing with their full texture color in dark rooms. A light sample is one compute thread: a light grid cell
// walk and up to r_vkParticleShadowedLights shadow rays.
//
// r_vkParticleLightDetail says how many samples a particle system gets. 0: one, at the middle of its bounds, so a
// jet that leaves a lit room stays bright all the way. 1: one per particle. 2: one per corner of every particle
// that is large on the screen, blended across its picture, so one side of a cloud can be bright while the other
// stays dark. From 1 on the game's own smoke (guns, impacts) is lit too: all of a level's puffs are one surface,
// which a single sample could not light. Cost: r_vkParticleLightPoints threads at most, about 0.1 ms of a
// RTX 2060 by estimate (not measured); above the budget particles share samples.
idCVar r_vkParticleLighting( "r_vkParticleLighting", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"light smoke, steam and dust particles with the scene lights and the indirect light (needs r_vkGI or the fog)" );
idCVar r_vkParticleLightDetail( "r_vkParticleLightDetail", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"where smoke, steam and dust particles take their light: 0 = one place per particle system (the former way), 1 = every particle at its own place, 2 = every corner of the large particles too", 0, 2 );
idCVar r_vkParticleLightPoints( "r_vkParticleLightPoints", "8192", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most places per view where r_vkParticleLightDetail works out the light; more particles than that share places", 256, 65536 );
idCVar r_vkParticleShadowedLights( "r_vkParticleShadowedLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"lights with a shadow ray per place of a lit particle", 0, 16 );
idCVar r_vkParticleLightMin( "r_vkParticleLightMin", "0.05", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"least light a lit particle gets (keeps smoke in pitch dark places faintly visible)", 0.0f, 1.0f );
const int VK_GI_PARTICLE_LIGHT_ROW = 256;		// the light table is this wide, particle_light.comp and stage.vert / stage.frag
const int VK_GI_MAX_PARTICLE_LIGHTS = VK_GI_PARTICLE_LIGHT_ROW * 256;	// places per view
const int VK_GI_MAX_PARTICLE_SPACES = 256;		// lit particle surfaces per view whose particles collide
const float VK_GI_PARTICLE_POINT_UNUSED = -64.0f;	// w of a place nobody reads, see particle_light.comp
const float VK_GI_PARTICLE_CORNER_SIZE = 0.06f;	// a particle wider than this share of its distance gets a place per corner

const int VK_GI_GRID			= 16;	// light grid cells per cascade side
const int VK_GI_MAX_GRID		= 8;
const int VK_GI_PROBES			= 16;	// probes per cascade side
const int VK_GI_MAX_CASCADES	= 6;
const int VK_GI_PROBE_TILE		= 10;	// octahedral tile with border
const int VK_GI_CACHE_ENTRY		= 64;	// bytes, CacheEntry in gi_common.glsl
const float VK_FOG_NEAR			= 8.0f;
const float VK_LIGHT_SHAFT_SCATTER	= 1.0f;	// share of a lamp's light that its beam scatters at r_vkLightShafts 1

const uint32_t VK_GI_GATHER_HISTORY	= 1;
const uint32_t VK_GI_GATHER_VOLUMES	= 2;
// GIF_* in gi_common.glsl, SPF_* in sp_common.glsl
const int VK_GI_MAX_CHANGED			= 8;
const uint32_t VK_GIF_WORLD			= 1;
const uint32_t VK_GIF_BEST_LIGHTS	= 2;
const uint32_t VK_GIF_REFRESH		= 4;
const uint32_t VK_GIF_CLAMP			= 8;
const uint32_t VK_GIF_RELOCATE		= 16;
const uint32_t VK_GIF_SCREENS		= 32;
const uint32_t VK_GIF_LATE_TEXTURES	= 64;
const uint32_t VK_GIF_ONE_RAY		= 128;
const uint32_t VK_GIF_CONTACT		= 256;
const uint32_t VK_GIF_NO_GLOW_LIGHT	= 512;
const uint32_t VK_GIF_GLOW_LIGHTS	= 1024;	// the glowing surfaces are lights (vk_glow.cpp)
const uint32_t VK_SPF_HISTORY		= 1;
const uint32_t VK_SPF_SCREEN_TRACE	= 2;
const uint32_t VK_SPF_FILTER		= 4;
const uint32_t VK_SPF_IMPORTANCE	= 8;
const int VK_SP_SIDE				= 8;	// texels per side of a screen probe's map
const int VK_SP_PROBE				= 32;	// bytes, ScreenProbe
const int VK_SP_SH					= 48;	// bytes, ScreenProbeSH
const uint32_t VK_FOG_HISTORY		= 1;
const uint32_t VK_FOG_SHADOWS		= 2;
const uint32_t VK_FOG_HALF			= 4;
const uint32_t VK_FOG_OTHER_HALF	= 8;
const uint32_t VK_FOG_PICK_LIGHT	= 16;

// mirrors GIConstants in shaders/gi_common.glsl (std140)
typedef struct {
	float		gridCascades[VK_GI_MAX_GRID][4];
	uint32_t	gridParams[4];
	int32_t		probeOrigin[VK_GI_MAX_CASCADES][4];
	float		probeSpacing[VK_GI_MAX_CASCADES][4];
	uint32_t	probeParams[4];
	float		probeParams2[4];
	float		rayRotation[3][4];
	uint32_t	cacheParams[4];
	float		cacheParams2[4];
	uint32_t	cacheParams3[4];
	uint32_t	gatherParams[4];
	float		gatherParams2[4];
	float		prevViewProj[16];
	float		fogParams[4];
	uint32_t	fogGrid[4];
	float		fogParams2[4];
	uint32_t	spGrid[4];
	uint32_t	spParams[4];
	float		spParams2[4];
	uint32_t	spParams3[4];
	uint32_t	refParams[4];
	uint32_t	changedCount[4];
	float		changedMins[VK_GI_MAX_CHANGED][4];
	float		changedMaxs[VK_GI_MAX_CHANGED][4];
	uint32_t	decals[4];
	float		fogHidden[4];
	int32_t		fogHzb[4];
	vkSkyDust_t	dust;
	float		shaftParams[4];
	float		shaftParams2[4];
} vkGIConstants_t;

// what a light looked like when it last counted as changed
typedef struct {
	idVec3			color;
	idVec3			origin;
	vkLightBounds_t	bounds;
	uint64_t		seen;			// frame
	uint64_t		changed;		// frame
	uint64_t		lost;			// frame it went out or lost much of its light
} vkGITrackedLight_t;

// a pass's shader, its binding layout (derived from its binding set description) and its sets per TLAS
typedef void ( *vkGIFill_t )( nvrhi::BindingSetDesc &desc, nvrhi::rt::IAccelStruct *tlas );

typedef struct {
	const char *					shader;
	vkGIFill_t						fill;
	bool							bindless;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_MAX_FRAMES + 2];
	const void *					setTlas[VK_MAX_FRAMES + 2];
	// the sets for the other role of the swapped textures
	nvrhi::BindingSetHandle			otherSets[VK_MAX_FRAMES + 2];
	const void *					otherSetTlas[VK_MAX_FRAMES + 2];
} vkGIPass_t;

enum {
	GIP_GRID,
	GIP_TRACE,
	GIP_ARGS,
	GIP_SHADE,
	GIP_UPDATE,
	GIP_GATHER,
	GIP_DENOISE_H,
	GIP_DENOISE_V,
	GIP_RESOLVE,
	GIP_FOG_INJECT,
	GIP_FOG_INTEGRATE,
	GIP_PARTICLE_LIGHT,
	GIP_SP_DEPTH,
	GIP_SP_PLACE,
	GIP_SP_ADAPTIVE,
	GIP_SP_TRACE,
	GIP_SP_FILTER1,
	GIP_SP_FILTER2,
	GIP_SP_INTEGRATE,
	GIP_REFERENCE,
	GIP_DEBUG,
	GIP_SP_AIM,				// these three do the work of GIP_SP_TRACE with r_vkGICompact 1
	GIP_SP_WORLD,
	GIP_SP_BLEND,
	GIP_SP_INTEGRATE_NEAR,	// the place of GIP_SP_INTEGRATE with r_vkGIContact 2
	GIP_FAST_GATHER,		// the place of GIP_GATHER in r_vkGIMode 2
	GIP_GLOW_BUILD,			// r_vkGlowLights, before all the others
	GIP_GLOW_SUM,
	GIP_GLOW_CELLS,
	GIP_COUNT
};

// where the light of a lit particle surface is in the light table
typedef struct {
	int		first;		// its first place
	int		shift;		// vertex v reads place first + ( v >> shift ); -1: one place for the whole surface
} vkParticleLightEntry_t;

static struct {
	bool							initialized;
	vkGIPass_t						passes[GIP_COUNT];

	nvrhi::BufferHandle				constants;
	// world
	nvrhi::BufferHandle				lightBounds;
	uint32_t						boundsCapacity;
	nvrhi::BufferHandle				grid;
	int								gridCascades, gridLights;
	nvrhi::TextureHandle			probeIrradiance, probeVisibility;
	nvrhi::BufferHandle				probeStates, probeRays;
	int								probeCascades;
	nvrhi::BufferHandle				cacheKeys, cacheEntries, cacheRequests, cacheCounter, cacheArgs;
	uint32_t						cacheCapacity, requestCapacity;
	bool							clearWorld;			// new world resources: keys, states and counter start at 0
	// gather resolution (window size / r_vkGIResolution)
	nvrhi::TextureHandle			gatherA[3], gatherB[3], guide;
	nvrhi::TextureHandle			irradiance[3], count, history[3], historyCount, historyGuide;
	int								gatherScale;
	int								targetWidth, targetHeight;
	// fog
	nvrhi::TextureHandle			froxels, froxelHistory, fogVolume;
	int								fogSize[3];
	// the places of this view's lit particle surfaces and
	// their light (read by the stage shader through the bindless table)
	nvrhi::BufferHandle				particlePoints;
	nvrhi::BufferHandle				particleSpaces;		// model matrix rows of the surfaces whose particles collide
	nvrhi::TextureHandle			particleLight;
	std::vector<idVec4>				particlePlaces;
	std::vector<idVec4>				particleSpaceRows;
	std::unordered_map<const drawSurf_t *, vkParticleLightEntry_t>	particleIndex;
	const viewDef_t *				particleView;
	nvrhi::IBuffer *				particleVertexes;	// this frame's collided vertexes, NULL when nothing collides
	// the particle light's sets also follow that buffer, which is replaced when it grows
	nvrhi::BindingSetHandle			particleSets[VK_MAX_FRAMES + 2];
	const void *					particleSetTlas[VK_MAX_FRAMES + 2];
	const void *					particleSetVertexes[VK_MAX_FRAMES + 2];

	// screen probes, made when r_vkGIMode 1 first runs
	nvrhi::TextureHandle			spDepth;			// nearest depth, 4 mips
	nvrhi::TextureHandle			spAtlas, spOldAtlas, spFiltered[2];
	nvrhi::BufferHandle				spProbes, spOldProbes, spTiles, spOldTiles, spCounter, spSH;
	nvrhi::BufferHandle				spRays, spWorldList, spWorldArgs;	// r_vkGICompact
	nvrhi::BufferHandle				reference;			// r_vkGIReference's sums
	int								spWidth, spHeight, spSide, spRows;	// what they were made for
	int								spGrid[2], spGridRows;	// this view's tiles, and rows of the atlas with the extra probes
	int								mode;				// this view's r_vkGIMode
	bool							compact;			// and r_vkGICompact
	bool							contact;			// and r_vkGIContact 2
	int								load;				// r_vkGIAuto: 0 full, 1 and 2 cheaper
	int								loadFrames;			// since it changed or was last needed
	float							loadMs;				// average GPU time of the frames
	bool							referenceActive;
	uint32_t						referenceFrames;
	idVec3							referenceOrigin;	// it starts over when the camera moves
	idMat3							referenceAxis;
	float							referenceFov;
	bool							haveProbeHistory;
	int								historyGrid[3];		// tiles and pixels per tile of the probes in spOldProbes
	int								showMode;
	nvrhi::ITexture *				litImage;
	std::unordered_map<uint32_t, vkGITrackedLight_t>	trackedLights;

	// one entry for each of the key VK_GI builds: with less room it never compares equal, and all binding sets are
	// made again for every view
	const void *					setKey[29];
	const void *					otherSetKey[29];
	bool							swapPending;		// the last main view's results become the history

	// this view (main thread -> recording threads)
	vkGIConstants_t					frameConstants;
	std::vector<vkLightBounds_t>	bounds;
	nvrhi::IBuffer *				lightingConstants;
	nvrhi::IBuffer *				lights;
	nvrhi::rt::IAccelStruct *		tlas;
	bool							giActive, fogActive, worldUpdate, historyView;
	int								renderWidth, renderHeight;
	int								gatherWidth, gatherHeight;
	int								updatedCascade;		// -1 none this view
	int								worldPass;			// this view's world pass, -1 none

	// history
	uint64_t						lastHistorySerial;
	int								historyWidth, historyHeight;
	bool							haveHistory, haveFogHistory;
	float							prevViewProj[16];
	bool							havePrevViewProj;
	int								nextCascade;
	int								cascadeUpdates;		// cascades updated since the volumes were created
	int								lastCascade;		// the one before
	bool							lightsChanged;		// last frame, near the player or not
	bool							lostLights;			// lights went out in this frame, lostBounds: a box around all of them
	vkLightBounds_t					lostBounds;
} vkgi;

/*
================================================================================================

	Binding sets

================================================================================================
*/

/*
====================
VK_GI_Constants
====================
*/
static void VK_GI_Constants( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkgi.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkgi.constants ) );
}

/*
====================
VK_GI_SceneItems

	The ray tracing world (instances, geometry, TLAS), the samplers and optionally the surface records
====================
*/
static void VK_GI_SceneItems( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas, bool surfaces ) {
	VK_AddSceneItems( d, tlas );
	if ( surfaces ) {
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, VK_Scene_Surfaces() ) );
	}
	VK_AddSamplers( d );
}

/*
====================
VK_GI_VolumeItems
====================
*/
static void VK_GI_VolumeItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 19, vkgi.probeIrradiance ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 20, vkgi.probeVisibility ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 22, vkgi.probeStates ) );
}

/*
====================
VK_GI_LightItems
====================
*/
static void VK_GI_LightItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkgi.lights ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 21, vkgi.grid ) );
}

/*
====================
VK_GI_CacheItems
====================
*/
static void VK_GI_CacheItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkgi.cacheKeys ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 2, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 3, vkgi.cacheRequests ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
}

/*
====================
VK_GI_FillGrid
====================
*/
static void VK_GI_FillGrid( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 8, vkgi.lightBounds ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkgi.grid ) );
}

/*
====================
VK_GI_FillTrace
====================
*/
static void VK_GI_FillTrace( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_CacheItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 5, vkgi.probeRays ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 22, vkgi.probeStates ) );
}

/*
====================
VK_GI_FillArgs
====================
*/
static void VK_GI_FillArgs( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 6, vkgi.cacheArgs ) );
}

/*
====================
VK_GI_FillShade
====================
*/
static void VK_GI_FillShade( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 2, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 3, vkgi.cacheRequests ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
	VK_Glow_Items( d );
}

/*
====================
VK_GI_FillGlowBuild
====================
*/
static void VK_GI_FillGlowBuild( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_Glow_BuildItems( d );
}

/*
====================
VK_GI_FillGlowCells
====================
*/
static void VK_GI_FillGlowCells( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_Glow_CellItems( d );
}

/*
====================
VK_GI_FillUpdate
====================
*/
static void VK_GI_FillUpdate( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.probeRays ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 7, vkgi.probeIrradiance ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 8, vkgi.probeVisibility ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 9, vkgi.probeStates ) );
}

/*
====================
VK_GI_SurfaceItems
====================
*/
void VK_GI_SurfaceItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
}

/*
====================
VK_GI_FillGather
====================
*/
static void VK_GI_FillGather( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
	VK_GI_SurfaceItems( d );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10 + i, vkgi.gatherA[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkgi.guide ) );
}

/*
====================
VK_GI_FillDenoise
====================
*/
static void VK_GI_FillDenoise( nvrhi::BindingSetDesc &d, nvrhi::TextureHandle *in, nvrhi::TextureHandle *out ) {
	VK_GI_Constants( d );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25 + i, in[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10 + i, out[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkgi.guide ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
}

/*
====================
VK_GI_FillDenoiseH
====================
*/
static void VK_GI_FillDenoiseH( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillDenoise( d, vkgi.gatherA, vkgi.gatherB );
}

/*
====================
VK_GI_FillDenoiseV
====================
*/
static void VK_GI_FillDenoiseV( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillDenoise( d, vkgi.gatherB, vkgi.gatherA );
}

/*
====================
VK_GI_FillResolve
====================
*/
static void VK_GI_FillResolve( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25 + i, vkgi.gatherA[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 29 + i, vkgi.history[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 14 + i, vkgi.irradiance[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkgi.guide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 32, vkgi.historyCount ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkgi.historyGuide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 17, vkgi.count ) );
}

/*
====================
VK_GI_FillFogInject
====================
*/
static void VK_GI_FillFogInject( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkgi.froxelHistory ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.froxels ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 60, VK_VisBuffer_HZB(), nvrhi::Format::UNKNOWN, nvrhi::AllSubresources ) );
	VK_Gas_FogItems( d );	// distant smoke
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 61, VK_Sky_Air() ) );
}

/*
====================
VK_GI_FillParticleLight
====================
*/
static void VK_GI_FillParticleLight( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.particlePoints ) );
	// any buffer will do while no particle collides: no place points into it then
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.particleVertexes ? vkgi.particleVertexes : vkgi.particlePoints.Get() ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 25, vkgi.particleSpaces ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.particleLight ) );
}

/*
====================
VK_GI_FillFogIntegrate
====================
*/
static void VK_GI_FillFogIntegrate( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkgi.froxels ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.fogVolume ) );
}

/*
====================
VK_GI_GatherOutputs
====================
*/
static void VK_GI_GatherOutputs( nvrhi::BindingSetDesc &d ) {
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10 + i, vkgi.gatherA[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkgi.guide ) );
}

/*
====================
VK_GI_FillSpDepth
====================
*/
static void VK_GI_FillSpDepth( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	for ( int i = 0; i < 4; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( i, vkgi.spDepth, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet( i, 1, 0, 1 ) ) );
	}
}

/*
====================
VK_GI_FillSpPlace
====================
*/
static void VK_GI_FillSpPlace( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	VK_GI_SurfaceItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 20, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 21, vkgi.spTiles ) );
}

/*
====================
VK_GI_FillSpAdaptive
====================
*/
static void VK_GI_FillSpAdaptive( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_FillSpPlace( d, tlas );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 24, vkgi.spCounter ) );
}

/*
====================
VK_GI_FillSpTrace
====================
*/
static void VK_GI_FillSpTrace( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
	VK_GI_SurfaceItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 5, VK_Material_GBuffer( VK_GBUFFER_ALBEDO ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, vkgi.spDepth ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 7, VK_Material_GBuffer( VK_GBUFFER_PARAMS ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.spOldProbes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.spOldTiles ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25, vkgi.spOldAtlas ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 20, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 22, vkgi.spAtlas ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 24, vkgi.spCounter ) );
}

/*
====================
VK_GI_FillFastGather
====================
*/
static void VK_GI_FillFastGather( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
	VK_GI_SurfaceItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 5, VK_Material_GBuffer( VK_GBUFFER_ALBEDO ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, vkgi.spDepth ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 7, VK_Material_GBuffer( VK_GBUFFER_PARAMS ) ) );
	VK_GI_GatherOutputs( d );
}

/*
====================
VK_GI_FillSpWorld

	The three passes that share the work of VK_GI_FillSpTrace's
====================
*/
static void VK_GI_FillSpWorld( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_FillSpTrace( d, tlas );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 26, vkgi.spRays ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 27, vkgi.spWorldList ) );
}

/*
====================
VK_GI_FillSpAim
====================
*/
static void VK_GI_FillSpAim( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_FillSpWorld( d, tlas );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 28, vkgi.spWorldArgs ) );
}

/*
====================
VK_GI_FillSpFilter
====================
*/
static void VK_GI_FillSpFilter( nvrhi::BindingSetDesc &d, nvrhi::ITexture *in, nvrhi::ITexture *out ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 24, in ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 25, vkgi.spCounter ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 22, out ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 23, vkgi.spSH ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
}

/*
====================
VK_GI_FillSpFilter1
====================
*/
static void VK_GI_FillSpFilter1( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillSpFilter( d, vkgi.spAtlas, vkgi.spFiltered[0] );
}

/*
====================
VK_GI_FillSpFilter2
====================
*/
static void VK_GI_FillSpFilter2( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillSpFilter( d, vkgi.spFiltered[0], vkgi.spFiltered[1] );
}

/*
====================
VK_GI_FillSpIntegrate
====================
*/
static void VK_GI_FillSpIntegrate( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	VK_GI_SurfaceItems( d );
	VK_GI_VolumeItems( d );
	VK_AddSamplers( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.spTiles ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 25, vkgi.spSH ) );
	VK_GI_GatherOutputs( d );
}

/*
====================
VK_GI_FillSpIntegrateNear
====================
*/
static void VK_GI_FillSpIntegrateNear( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_FillFastGather( d, tlas );	// the same rays into the same result
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.spTiles ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 25, vkgi.spSH ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkgi.spFiltered[1] ) );
}

/*
====================
VK_GI_FillReference
====================
*/
static void VK_GI_FillReference( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_SurfaceItems( d );
	VK_GI_LightItems( d );
	VK_GI_CacheItems( d );
	VK_GI_VolumeItems( d );
	VK_GI_GatherOutputs( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 25, vkgi.reference ) );
}

/*
====================
VK_GI_FillDebug
====================
*/
static void VK_GI_FillDebug( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	VK_GI_SurfaceItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.spProbes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.spTiles ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25, vkgi.spFiltered[1] ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkgi.count ) );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 27 + i, vkgi.irradiance[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 30, vkgi.cacheKeys ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 31, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.litImage ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
}

/*
====================
VK_GI_PassNeeded

	The passes of the way that isn't used have no resources
====================
*/
static bool VK_GI_PassNeeded( int pass ) {
	switch ( pass ) {
		case GIP_SP_DEPTH:
			return vkgi.mode >= 1;
		case GIP_FAST_GATHER:
			return vkgi.mode == 2;
		case GIP_SP_PLACE: case GIP_SP_ADAPTIVE: case GIP_SP_TRACE: case GIP_SP_FILTER1: case GIP_SP_FILTER2: case GIP_SP_INTEGRATE:
			return vkgi.mode == 1 && !( pass == GIP_SP_TRACE && vkgi.compact );
		case GIP_SP_AIM: case GIP_SP_WORLD: case GIP_SP_BLEND:
			return vkgi.mode == 1 && vkgi.compact;
		case GIP_SP_INTEGRATE_NEAR:
			return vkgi.mode == 1 && vkgi.contact;
		case GIP_REFERENCE:
			return vkgi.referenceActive;
		case GIP_DEBUG:
			return vkgi.showMode > 0;
		case GIP_GLOW_BUILD: case GIP_GLOW_SUM: case GIP_GLOW_CELLS:
			return VK_Glow_Active();
		default:
			return true;
	}
}

/*
====================
VK_GI_Set

	The binding set of a pass for a TLAS, made once per resource change
====================
*/
static nvrhi::IBindingSet *VK_GI_Set( int index, nvrhi::rt::IAccelStruct *tlas ) {
	vkGIPass_t &pass = vkgi.passes[index];
	int freeSlot = -1;
	for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
		if ( pass.sets[i] && pass.setTlas[i] == tlas ) {
			return pass.sets[i];
		}
		if ( !pass.sets[i] && freeSlot < 0 ) {
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 ) {
		for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
			pass.sets[i] = nullptr;
			pass.setTlas[i] = NULL;
		}
		freeSlot = 0;
	}
	nvrhi::BindingSetDesc desc;
	pass.fill( desc, tlas );
	pass.sets[freeSlot] = vkr.device->createBindingSet( desc, pass.layout );
	pass.setTlas[freeSlot] = tlas;
	return pass.sets[freeSlot];
}

/*
====================
VK_GI_ForgetSets
====================
*/
static void VK_GI_ForgetSets( void ) {
	for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
		vkgi.particleSets[i] = nullptr;
	}
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
			vkgi.passes[p].sets[i] = nullptr;
			vkgi.passes[p].setTlas[i] = NULL;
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
VK_GI_ForgetParticles
====================
*/
static void VK_GI_ForgetParticles( void ) {
	vkgi.particlePlaces.clear();
	vkgi.particleSpaceRows.clear();
	vkgi.particleIndex.clear();
	vkgi.particleView = NULL;
	vkgi.particleVertexes = NULL;
}

/*
====================
VK_GI_SetupPass
====================
*/
static void VK_GI_SetupPass( int index, const char *shader, vkGIFill_t fill, bool bindless ) {
	vkGIPass_t &pass = vkgi.passes[index];
	pass.shader = shader;
	pass.fill = fill;
	pass.bindless = bindless;
	nvrhi::ShaderHandle cs = VK_LoadShader( shader );
	if ( !cs ) {
		return;
	}
	// the layout comes from the set description with no resources yet: only the slots and types matter
	nvrhi::BindingSetDesc probe;
	fill( probe, NULL );
	pass.layout = VK_LayoutFromSet( probe );
	pass.pipeline = VK_CreateComputePipeline( cs, pass.layout, bindless );
}

// defined with the other resources below

/*
====================
VK_GI_Init
====================
*/
void VK_GI_Init( void ) {
	memset( vkgi.setKey, 0, sizeof( vkgi.setKey ) );
	vkgi.initialized = false;
	if ( !vkr.rayQuery ) {
		return;
	}
	VK_GI_SetupPass( GIP_GRID, "light_grid.comp", VK_GI_FillGrid, false );
	VK_GI_SetupPass( GIP_TRACE, "gi_probe_trace.comp", VK_GI_FillTrace, true );
	VK_GI_SetupPass( GIP_ARGS, "gi_cache_args.comp", VK_GI_FillArgs, false );
	VK_GI_SetupPass( GIP_SHADE, "gi_cache_shade.comp", VK_GI_FillShade, true );
	VK_GI_SetupPass( GIP_UPDATE, "gi_probe_update.comp", VK_GI_FillUpdate, false );
	VK_GI_SetupPass( GIP_GATHER, "gi_gather.comp", VK_GI_FillGather, true );
	VK_GI_SetupPass( GIP_DENOISE_H, "gi_denoise.comp", VK_GI_FillDenoiseH, false );
	VK_GI_SetupPass( GIP_DENOISE_V, "gi_denoise.comp", VK_GI_FillDenoiseV, false );
	VK_GI_SetupPass( GIP_RESOLVE, "gi_resolve.comp", VK_GI_FillResolve, false );
	VK_GI_SetupPass( GIP_FOG_INJECT, "fog_inject.comp", VK_GI_FillFogInject, true );
	VK_GI_SetupPass( GIP_FOG_INTEGRATE, "fog_integrate.comp", VK_GI_FillFogIntegrate, false );
	VK_GI_SetupPass( GIP_PARTICLE_LIGHT, "particle_light.comp", VK_GI_FillParticleLight, true );

	VK_GI_SetupPass( GIP_SP_DEPTH, "sp_depth.comp", VK_GI_FillSpDepth, false );
	VK_GI_SetupPass( GIP_SP_PLACE, "sp_place.comp", VK_GI_FillSpPlace, false );
	VK_GI_SetupPass( GIP_SP_ADAPTIVE, "sp_adaptive.comp", VK_GI_FillSpAdaptive, false );
	VK_GI_SetupPass( GIP_SP_TRACE, "sp_trace.comp", VK_GI_FillSpTrace, true );
	VK_GI_SetupPass( GIP_SP_FILTER1, "sp_filter.comp", VK_GI_FillSpFilter1, false );
	VK_GI_SetupPass( GIP_SP_FILTER2, "sp_filter.comp", VK_GI_FillSpFilter2, false );
	VK_GI_SetupPass( GIP_SP_INTEGRATE, "sp_integrate.comp", VK_GI_FillSpIntegrate, false );
	VK_GI_SetupPass( GIP_SP_INTEGRATE_NEAR, "sp_integrate_near.comp", VK_GI_FillSpIntegrateNear, true );
	VK_GI_SetupPass( GIP_REFERENCE, "gi_reference.comp", VK_GI_FillReference, true );
	VK_GI_SetupPass( GIP_DEBUG, "gi_debug.comp", VK_GI_FillDebug, false );
	VK_GI_SetupPass( GIP_SP_AIM, "sp_aim.comp", VK_GI_FillSpAim, true );
	VK_GI_SetupPass( GIP_SP_WORLD, "sp_world.comp", VK_GI_FillSpWorld, true );
	VK_GI_SetupPass( GIP_SP_BLEND, "sp_blend.comp", VK_GI_FillSpWorld, true );
	VK_GI_SetupPass( GIP_FAST_GATHER, "gi_fast.comp", VK_GI_FillFastGather, true );
	VK_GI_SetupPass( GIP_GLOW_BUILD, "glow_build.comp", VK_GI_FillGlowBuild, true );
	VK_GI_SetupPass( GIP_GLOW_SUM, "glow_sum.comp", VK_GI_FillGlowBuild, true );
	VK_GI_SetupPass( GIP_GLOW_CELLS, "glow_cells.comp", VK_GI_FillGlowCells, true );
	vkgi.load = vkgi.loadFrames = 0;
	vkgi.loadMs = 0.0f;
	vkgi.spWidth = vkgi.spHeight = 0;
	vkgi.haveProbeHistory = false;
	vkgi.referenceFrames = 0;
	vkgi.trackedLights.clear();

	vkgi.constants = VK_CreateConstants( "GI constants", sizeof( vkGIConstants_t ) );
	vkgi.particlePoints = VK_CreateBuffer( "particle light places", VK_GI_MAX_PARTICLE_LIGHTS * sizeof( idVec4 ), sizeof( idVec4 ), true );
	vkgi.particleSpaces = VK_CreateBuffer( "particle light spaces", VK_GI_MAX_PARTICLE_SPACES * 3 * sizeof( idVec4 ), sizeof( idVec4 ), true );
	vkgi.particleLight = VK_CreateImage( "particle light", VK_GI_PARTICLE_LIGHT_ROW, VK_GI_MAX_PARTICLE_LIGHTS / VK_GI_PARTICLE_LIGHT_ROW, nvrhi::Format::RGBA16_FLOAT );
	VK_GI_ForgetParticles();

	vkgi.boundsCapacity = 0;
	vkgi.gridCascades = vkgi.gridLights = 0;
	vkgi.probeCascades = 0;
	vkgi.cacheCapacity = vkgi.requestCapacity = 0;
	vkgi.gatherScale = 0;
	vkgi.targetWidth = vkgi.targetHeight = 0;
	vkgi.fogSize[0] = vkgi.fogSize[1] = vkgi.fogSize[2] = 0;
	vkgi.lastHistorySerial = 0;
	vkgi.haveHistory = vkgi.haveFogHistory = vkgi.havePrevViewProj = false;
	vkgi.nextCascade = 0;
	vkgi.cascadeUpdates = 0;
	vkgi.giActive = vkgi.fogActive = false;

	vkgi.initialized = true;
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		if ( !vkgi.passes[p].pipeline ) {
			vkgi.initialized = false;
		}
	}
	if ( !vkgi.initialized ) {
		common->Warning( "Vulkan: the GI pipelines couldn't be created, no indirect light or volumetric fog" );
	}
}

static void VK_GI_SwapHistories( void );

/*
====================
VK_GI_Shutdown
====================
*/
void VK_GI_Shutdown( void ) {
	vkgi.initialized = false;
	// the last view's inputs are raw pointers to resources of other modules,
	// which vid_restart destroys. The probe sets that Init() builds read them (BindingSetItem::ConstantBuffer
	// asks the buffer for its description), so a stale pointer crashed the second Init().
	vkgi.lightingConstants = nullptr;
	vkgi.lights = nullptr;
	vkgi.tlas = nullptr;
	vkgi.giActive = vkgi.fogActive = false;
	VK_GI_ForgetSets();
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		vkgi.passes[p].pipeline = nullptr;
		vkgi.passes[p].layout = nullptr;
	}
	vkgi.constants = vkgi.lightBounds = vkgi.grid = nullptr;
	vkgi.probeIrradiance = vkgi.probeVisibility = nullptr;
	vkgi.probeStates = vkgi.probeRays = nullptr;
	vkgi.cacheKeys = vkgi.cacheEntries = vkgi.cacheRequests = vkgi.cacheCounter = vkgi.cacheArgs = nullptr;
	for ( int i = 0; i < 3; i++ ) {
		vkgi.gatherA[i] = vkgi.gatherB[i] = vkgi.irradiance[i] = vkgi.history[i] = nullptr;
	}
	vkgi.guide = vkgi.count = vkgi.historyCount = vkgi.historyGuide = nullptr;
	vkgi.spDepth = vkgi.spAtlas = vkgi.spOldAtlas = vkgi.spFiltered[0] = vkgi.spFiltered[1] = nullptr;
	vkgi.spProbes = vkgi.spOldProbes = vkgi.spTiles = vkgi.spOldTiles = vkgi.spCounter = vkgi.spSH = vkgi.reference = nullptr;
	vkgi.spRays = vkgi.spWorldList = vkgi.spWorldArgs = nullptr;
	vkgi.litImage = nullptr;
	vkgi.spWidth = vkgi.spHeight = 0;
	vkgi.haveProbeHistory = false;
	vkgi.trackedLights.clear();
	vkgi.froxels = vkgi.froxelHistory = vkgi.fogVolume = nullptr;
	vkgi.particlePoints = nullptr;
	vkgi.particleSpaces = nullptr;
	vkgi.particleLight = nullptr;
	VK_GI_ForgetParticles();
	vkgi.boundsCapacity = 0;
	vkgi.gridCascades = vkgi.gridLights = vkgi.probeCascades = 0;
	vkgi.cacheCapacity = vkgi.requestCapacity = 0;
	vkgi.gatherScale = vkgi.targetWidth = vkgi.targetHeight = 0;
	vkgi.fogSize[0] = vkgi.fogSize[1] = vkgi.fogSize[2] = 0;
	vkgi.bounds.clear();
	memset( vkgi.setKey, 0, sizeof( vkgi.setKey ) );
	// the first call emptied the current sets only
	VK_GI_SwapHistories();
	VK_GI_ForgetSets();
	memset( vkgi.setKey, 0, sizeof( vkgi.setKey ) );
	vkgi.swapPending = false;
}

/*
================================================================================================

	Resources

================================================================================================
*/

/*
====================
VK_GI_PowerOfTwo
====================
*/
static uint32_t VK_GI_PowerOfTwo( int value, uint32_t minimum ) {
	uint32_t v = minimum;
	while ( v < (uint32_t)value && v < ( 1u << 24 ) ) {
		v <<= 1;
	}
	return v;
}

/*
====================
VK_GI_EnsureTargets

	The gather resolution targets and the fog volumes; called by the lighting module before it makes its
	binding sets (the lighting pass and the composite bind them whether GI and fog run or not)
====================
*/
void VK_GI_EnsureTargets( void ) {
	if ( !vkgi.initialized ) {
		return;
	}
	// its rays are spread wider, and all that follows them (blur, history) shrinks along
	const int scale = r_vkGIMode.GetInteger() == 2 ? ( r_vkGIQuality.GetInteger() >= 3 ? 2 : 4 ) : r_vkGIResolution.GetInteger();
	if ( !vkgi.guide || vkgi.targetWidth != vkr.width || vkgi.targetHeight != vkr.height || vkgi.gatherScale != scale ) {
		vkgi.targetWidth = vkr.width;
		vkgi.targetHeight = vkr.height;
		vkgi.gatherScale = scale;
		const int gw = ( vkr.width + scale - 1 ) / scale;
		const int gh = ( vkr.height + scale - 1 ) / scale;
		static const char *names[3] = { "GI SH red", "GI SH green", "GI SH blue" };
		static const char *historyNames[3] = { "GI history red", "GI history green", "GI history blue" };
		for ( int i = 0; i < 3; i++ ) {
			vkgi.gatherA[i] = VK_CreateImage( "GI gather", gw, gh, nvrhi::Format::RGBA16_FLOAT );
			vkgi.gatherB[i] = VK_CreateImage( "GI gather blurred", gw, gh, nvrhi::Format::RGBA16_FLOAT );
			vkgi.irradiance[i] = VK_CreateImage( names[i], gw, gh, nvrhi::Format::RGBA16_FLOAT );
			vkgi.history[i] = VK_CreateImage( historyNames[i], gw, gh, nvrhi::Format::RGBA16_FLOAT );
		}
		vkgi.guide = VK_CreateImage( "GI gather guide", gw, gh, nvrhi::Format::RGBA16_FLOAT );
		vkgi.historyGuide = VK_CreateImage( "GI history guide", gw, gh, nvrhi::Format::RGBA16_FLOAT );
		vkgi.count = VK_CreateImage( "GI frames", gw, gh, nvrhi::Format::R16_FLOAT );
		vkgi.historyCount = VK_CreateImage( "GI history frames", gw, gh, nvrhi::Format::R16_FLOAT );
		vkgi.haveHistory = false;
	}
	const int fx = r_vkFogGridWidth.GetInteger(), fy = r_vkFogGridHeight.GetInteger(), fz = r_vkFogSlices.GetInteger();
	if ( !vkgi.fogVolume || vkgi.fogSize[0] != fx || vkgi.fogSize[1] != fy || vkgi.fogSize[2] != fz ) {
		vkgi.fogSize[0] = fx;
		vkgi.fogSize[1] = fy;
		vkgi.fogSize[2] = fz;
		vkgi.froxels = VK_CreateImage( "fog froxels", fx, fy, nvrhi::Format::RGBA16_FLOAT, 1, fz );
		vkgi.froxelHistory = VK_CreateImage( "fog froxel history", fx, fy, nvrhi::Format::RGBA16_FLOAT, 1, fz );
		vkgi.fogVolume = VK_CreateImage( "fog integrated", fx, fy, nvrhi::Format::RGBA16_FLOAT, 1, fz );
		vkgi.haveFogHistory = false;
	}
}

/*
====================
VK_GI_EnsureWorld
====================
*/
static void VK_GI_EnsureWorld( int numLights ) {
	if ( !vkgi.lightBounds || vkgi.boundsCapacity < (uint32_t)numLights ) {
		vkgi.boundsCapacity = Max( 64u, (uint32_t)numLights * 2 );
		vkgi.lightBounds = VK_CreateBuffer( "light bounds", (uint64_t)vkgi.boundsCapacity * sizeof( vkLightBounds_t ), sizeof( vkLightBounds_t ), true );
	}
	const int gridCascades = r_vkGIGridCascades.GetInteger();
	const int gridLights = r_vkGIGridLights.GetInteger();
	if ( !vkgi.grid || vkgi.gridCascades != gridCascades || vkgi.gridLights != gridLights ) {
		vkgi.gridCascades = gridCascades;
		vkgi.gridLights = gridLights;
		uint64_t cells = (uint64_t)gridCascades * VK_GI_GRID * VK_GI_GRID * VK_GI_GRID;
		// + a number per cell, the lights of the surroundings (light_grid.comp)
		vkgi.grid = VK_CreateBuffer( "light grid", cells * ( gridLights + 2 ) * sizeof( uint32_t ), sizeof( uint32_t ), true );
	}
	const int cascades = r_vkGIProbeCascades.GetInteger();
	if ( !vkgi.probeIrradiance || vkgi.probeCascades != cascades ) {
		vkgi.probeCascades = cascades;
		const int atlasW = VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBE_TILE;
		const int atlasH = VK_GI_PROBES * cascades * VK_GI_PROBE_TILE;
		vkgi.probeIrradiance = VK_CreateImage( "GI probe irradiance", atlasW, atlasH, nvrhi::Format::RGBA16_FLOAT );
		vkgi.probeVisibility = VK_CreateImage( "GI probe visibility", atlasW, atlasH, nvrhi::Format::RG16_FLOAT );
		uint64_t probes = (uint64_t)cascades * VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBES;
		vkgi.probeStates = VK_CreateBuffer( "GI probe states", probes * 16, 16, true );
		vkgi.probeRays = VK_CreateBuffer( "GI probe rays", probes * 64 * 16, 16, true );
		vkgi.nextCascade = 0;
		vkgi.cascadeUpdates = 0;
		vkgi.clearWorld = true;
	}
	uint32_t capacity = VK_GI_PowerOfTwo( r_vkGICacheEntries.GetInteger(), 4096 );
	uint32_t requests = (uint32_t)Max( 1024, r_vkGICacheRequests.GetInteger() );
	if ( !vkgi.cacheKeys || vkgi.cacheCapacity != capacity || vkgi.requestCapacity != requests ) {
		vkgi.cacheCapacity = capacity;
		vkgi.requestCapacity = requests;
		vkgi.cacheKeys = VK_CreateBuffer( "GI cache keys", (uint64_t)capacity * 4, 4, true );
		vkgi.cacheEntries = VK_CreateBuffer( "GI cache entries", (uint64_t)capacity * VK_GI_CACHE_ENTRY, VK_GI_CACHE_ENTRY, true );
		vkgi.cacheRequests = VK_CreateBuffer( "GI cache requests", (uint64_t)requests * 4, 4, true );
		vkgi.cacheCounter = VK_CreateBuffer( "GI cache counter", 16, 4, true );
		vkgi.cacheArgs = VK_CreateIndirectArgs( "GI cache shading arguments", 16, nvrhi::ResourceStates::ShaderResource );
		vkgi.clearWorld = true;
	}
}

// the screen probes' resources, for the window's size like the other targets
static const int	vkgiProbeSides[4] = { 24, 16, 16, 10 };			// pixels per probe by r_vkGIQuality
static const float	vkgiProbeExtra[4] = { 0.25f, 0.25f, 0.5f, 0.5f };	// extra probes, as a share of the regular ones

/*
====================
VK_GI_EnsurePyramid

	Moved out of VK_GI_EnsureProbes, the fast gather walks it too
====================
*/
static void VK_GI_EnsurePyramid( void ) {
	const uint32_t width = ( ( vkr.width + 15 ) / 16 ) * 8, height = ( ( vkr.height + 15 ) / 16 ) * 8;
	if ( vkgi.spDepth && vkgi.spDepth->getDesc().width == width && vkgi.spDepth->getDesc().height == height ) {
		return;
	}
	// 4 mips: 2x2 to 16x16 pixels, whole 16x16 blocks at the right and bottom edge
	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.mipLevels = 4;
	desc.format = nvrhi::Format::R32_FLOAT;
	desc.isUAV = true;
	desc.debugName = "nearest depth pyramid";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	vkgi.spDepth = vkr.device->createTexture( desc );
}

/*
====================
VK_GI_EnsureProbes
====================
*/
static void VK_GI_EnsureProbes( void ) {
	const int quality = r_vkGIQuality.GetInteger();
	const int side = vkgiProbeSides[quality];
	const int tilesX = ( vkr.width + side - 1 ) / side, tilesY = ( vkr.height + side - 1 ) / side;
	const int rows = tilesY + (int)idMath::Ceil( tilesY * vkgiProbeExtra[quality] );
	if ( !vkgi.compact ) {
		vkgi.spRays = vkgi.spWorldList = vkgi.spWorldArgs = nullptr;
	} else if ( !vkgi.spRays || vkgi.spRays->getDesc().byteSize != (uint64_t)tilesX * rows * 64 * 16 ) {
		// 12 + 3 MB at 1080p
		vkgi.spRays = VK_CreateBuffer( "screen probe rays", (uint64_t)tilesX * rows * 64 * 16, 16, true );
		vkgi.spWorldList = VK_CreateBuffer( "screen probe rays in the world", (uint64_t)tilesX * rows * 64 * 4, 4, true );
		vkgi.spWorldArgs = VK_CreateIndirectArgs( "screen probe ray arguments", 16, nvrhi::ResourceStates::ShaderResource );
	}
	if ( vkgi.spAtlas && vkgi.spWidth == vkr.width && vkgi.spHeight == vkr.height && vkgi.spSide == side && vkgi.spRows == rows ) {
		return;
	}
	vkgi.spWidth = vkr.width;
	vkgi.spHeight = vkr.height;
	vkgi.spSide = side;
	vkgi.spRows = rows;
	const int atlasW = tilesX * VK_SP_SIDE, atlasH = rows * VK_SP_SIDE;
	vkgi.spAtlas = VK_CreateImage( "screen probe radiance", atlasW, atlasH, nvrhi::Format::RGBA16_FLOAT );
	vkgi.spOldAtlas = VK_CreateImage( "screen probe history", atlasW, atlasH, nvrhi::Format::RGBA16_FLOAT );
	vkgi.spFiltered[0] = VK_CreateImage( "screen probe filtered", atlasW, atlasH, nvrhi::Format::RGBA16_FLOAT );
	vkgi.spFiltered[1] = VK_CreateImage( "screen probe filtered twice", atlasW, atlasH, nvrhi::Format::RGBA16_FLOAT );
	const uint64_t probes = (uint64_t)tilesX * rows, tiles = (uint64_t)tilesX * tilesY;
	vkgi.spProbes = VK_CreateBuffer( "screen probes", probes * VK_SP_PROBE, VK_SP_PROBE, true );
	vkgi.spOldProbes = VK_CreateBuffer( "screen probes history", probes * VK_SP_PROBE, VK_SP_PROBE, true );
	vkgi.spTiles = VK_CreateBuffer( "extra screen probes", tiles * 16, 16, true );
	vkgi.spOldTiles = VK_CreateBuffer( "extra screen probes history", tiles * 16, 16, true );
	vkgi.spSH = VK_CreateBuffer( "screen probe SH", probes * VK_SP_SH, VK_SP_SH, true );
	vkgi.spCounter = VK_CreateBuffer( "screen probe counter", 16, 4, true );
	vkgi.haveProbeHistory = false;
}

/*
====================
VK_GI_UpdateLoad

	r_vkGIAuto: a step cheaper when the frames get long, back when they have been short for two seconds. It acts before
	dynamic resolution does (that starts at the full time), because fewer rays are harder to see than fewer pixels
====================
*/
static void VK_GI_UpdateLoad( void ) {
	if ( vkgi.mode < 1 || !r_vkGIAuto.GetBool() || VK_Graph_ResolutionHeld() ) {
		vkgi.load = vkgi.loadFrames = 0;	// a benchmark compares equal work
		vkgi.loadMs = 0.0f;
		return;
	}
	if ( vkr.gpuFrameMs <= 0.0f ) {
		return;
	}
	vkgi.loadMs = vkgi.loadMs > 0.0f ? vkgi.loadMs + ( vkr.gpuFrameMs - vkgi.loadMs ) * 0.15f : vkr.gpuFrameMs;
	vkgi.loadFrames++;
	const float target = r_vkGIAutoMs.GetFloat();
	if ( vkgi.loadMs > target * 0.9f ) {
		if ( vkgi.load < 2 && vkgi.loadFrames > 15 ) {
			vkgi.load++;
			vkgi.loadFrames = 0;
		} else if ( vkgi.load == 2 ) {
			vkgi.loadFrames = 0;
		}
	} else if ( vkgi.loadMs > target * 0.7f ) {
		vkgi.loadFrames = Min( vkgi.loadFrames, 16 );	// in between nothing changes, so it doesn't swing
	} else if ( vkgi.load > 0 && vkgi.loadFrames > 120 ) {
		vkgi.load--;
		vkgi.loadFrames = 0;
	}
}

/*
====================
VK_GI_TrackLights

	The world boxes of lights that were switched, changed their brightness or moved within the last frames
====================
*/
static void VK_GI_TrackLights( const vkGIInputs_t &in, vkGIConstants_t &c ) {
	const uint64_t frame = vkr.frameSerial;
	const uint64_t settle = 40;		// frames a change keeps its surroundings in the fast lane: ten rounds of the 4 probe cascades
	for ( int i = 0; i < in.numLights + in.numWorldLights; i++ ) {
		const vkGpuLight_t &l = in.lightList[i];
		if ( !l.pad ) {
			continue;	// sparks and embers: too many, too short
		}
		const idVec3 color( l.color[0], l.color[1], l.color[2] );
		const idVec3 origin( l.origin[0], l.origin[1], l.origin[2] );
		std::unordered_map<uint32_t, vkGITrackedLight_t>::iterator it = vkgi.trackedLights.find( l.pad );
		if ( it == vkgi.trackedLights.end() ) {
			vkGITrackedLight_t t;
			t.color = color;
			t.origin = origin;
			t.bounds = in.bounds[i];
			t.seen = t.changed = frame;
			t.lost = 0;
			vkgi.trackedLights[l.pad] = t;
			continue;
		}
		vkGITrackedLight_t &t = it->second;
		t.seen = frame;
		const float largest = Max( Max( Max( color.x, t.color.x ), Max( color.y, t.color.y ) ), Max( color.z, t.color.z ) );
		const idVec3 apart = color - t.color;
		const float difference = Max( idMath::Fabs( apart.x ), Max( idMath::Fabs( apart.y ), idMath::Fabs( apart.z ) ) );
		if ( difference > largest * 0.1f || ( origin - t.origin ).LengthSqr() > 4.0f ) {
			if ( Max( color.x, Max( color.y, color.z ) ) < 0.7f * Max( t.color.x, Max( t.color.y, t.color.z ) ) ) {
				t.lost = frame;
			}
			t.color = color;
			t.origin = origin;
			t.changed = frame;
		}
		t.bounds = in.bounds[i];
	}
	uint32_t count = 0;
	vkgi.lostLights = false;
	for ( std::unordered_map<uint32_t, vkGITrackedLight_t>::iterator it = vkgi.trackedLights.begin(); it != vkgi.trackedLights.end(); ) {
		vkGITrackedLight_t &t = it->second;
		if ( t.seen + 1 == frame ) {
			t.changed = t.lost = frame;		// it just went out
		}
		if ( t.changed + settle < frame ) {
			if ( t.seen != frame ) {
				it = vkgi.trackedLights.erase( it );
			} else {
				++it;
			}
			continue;
		}
		if ( count < (uint32_t)VK_GI_MAX_CHANGED ) {
			memcpy( c.changedMins[count], t.bounds.mins, sizeof( c.changedMins[count] ) );
			memcpy( c.changedMaxs[count], t.bounds.maxs, sizeof( c.changedMaxs[count] ) );
			count++;
		} else {
			// no box left: the last one grows
			for ( int a = 0; a < 3; a++ ) {
				c.changedMins[count - 1][a] = Min( c.changedMins[count - 1][a], t.bounds.mins[a] );
				c.changedMaxs[count - 1][a] = Max( c.changedMaxs[count - 1][a], t.bounds.maxs[a] );
			}
		}
		if ( t.lost == frame ) {
			for ( int a = 0; a < 3; a++ ) {
				vkgi.lostBounds.mins[a] = vkgi.lostLights ? Min( vkgi.lostBounds.mins[a], t.bounds.mins[a] ) : t.bounds.mins[a];
				vkgi.lostBounds.maxs[a] = vkgi.lostLights ? Max( vkgi.lostBounds.maxs[a], t.bounds.maxs[a] ) : t.bounds.maxs[a];
			}
			vkgi.lostLights = true;
		}
		++it;
	}
	c.changedCount[0] = count;
	// What is kept of the past next to these lights. The irradiance volumes come up every few frames only, so at 0.7 the
	// light that bounced off two walls outlived its lamp by half a second.
	const float keepVolumes = r_vkGIReactVolumes.GetFloat(), keepFog = r_vkGIReactFog.GetFloat();
	vkgi.lightsChanged = count > 0 && keepVolumes < 0.7f;	// for the next frame's turn
	memcpy( &c.changedCount[1], &keepVolumes, sizeof( keepVolumes ) );
	memcpy( &c.changedCount[2], &keepFog, sizeof( keepFog ) );
}

/*
====================
VK_GI_LostLights

	The box around the lights that went out or lost much of their light in this frame, false when none did
====================
*/
bool VK_GI_LostLights( float mins[4], float maxs[4] ) {
	memcpy( mins, vkgi.lostBounds.mins, sizeof( vkgi.lostBounds.mins ) );
	memcpy( maxs, vkgi.lostBounds.maxs, sizeof( vkgi.lostBounds.maxs ) );
	return vkgi.lostLights;
}

/*
====================
VK_GI_CheckSetKey

	Binding sets made for other resources are dropped
====================
*/
static void VK_GI_CheckSetKey( void ) {
	const void *key[sizeof( vkgi.setKey ) / sizeof( vkgi.setKey[0] )] = {
		vkgi.lightingConstants, vkgi.lights, vkgi.lightBounds.Get(), vkgi.grid.Get(), vkgi.probeIrradiance.Get(),
		vkgi.cacheKeys.Get(), vkgi.gatherA[0].Get(), vkgi.irradiance[0].Get(), vkgi.fogVolume.Get(), VK_VisBuffer_HZB(),
		VK_Material_ViewDepth(), VK_VisBuffer_IDs(), VK_Material_GBuffer( VK_GBUFFER_NORMAL ),
		VK_Material_GBuffer( VK_GBUFFER_MOTION ), VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(),
		VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(), VK_Scene_Surfaces(),
		vkgi.spAtlas.Get(), vkgi.reference.Get(), vkgi.litImage, vkgi.spRays.Get(), vkgi.spDepth.Get(),	// + these four
		VK_Gas_FogKey(), VK_Sky_Air(), VK_Glow_Key() };
	if ( memcmp( key, vkgi.setKey, sizeof( key ) ) ) {
		memcpy( vkgi.setKey, key, sizeof( key ) );
		VK_GI_ForgetSets();
	}
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

typedef struct {
	nvrhi::IBindingSet *	sets[GIP_COUNT];
} vkGIFrameSets_t;

static vkGIFrameSets_t vkgiSets;

// r_vkPassTimes and the benchmark show the steps inside the two GI passes. The timers are
// taken on the main thread (VK_GI_AddPasses) because the passes are recorded on workers; none while nobody measures
static const char *const vkgiStepNames[GIP_COUNT] = {
	"  GI light grid", "  GI volume rays", NULL, "  GI cache shading", "  GI volume update",
	"  GI gather rays", NULL, NULL, "  GI pixel history", "  fog lighting", NULL, "  particle light",
	"  GI depth pyramid", "  GI probe placement", "  GI extra probes", "  GI probe rays",
	"  GI probe filter 1", "  GI probe filter 2", "  GI probes to pixels", NULL, NULL, "  GI probe rays, screen", "  GI probe rays, world", "  GI probe blend", "  GI probes to pixels", "  GI fast gather rays",
	"  glow triangles", NULL, "  glow cells" };
static int vkgiSpans[GIP_COUNT];

/*
===============================================================================

	idVkGIStepTimer

	Times one step of the bounce light for r_vkPassTimes.

===============================================================================
*/

class idVkGIStepTimer {
public:
							idVkGIStepTimer( nvrhi::ICommandList *cmd, int pass ) : list( cmd ), span( vkgiSpans[pass] ) {
		VK_Graph_BeginSpan( list, span );
	}
							~idVkGIStepTimer() {
		VK_Graph_EndSpan( list, span );
	}
private:
	nvrhi::ICommandList *	list;
	int						span;
};

/*
====================
VK_GI_Dispatch
====================
*/
static void VK_GI_Dispatch( nvrhi::ICommandList *cmd, int pass, uint32_t x, uint32_t y, uint32_t z ) {
	const idVkGIStepTimer timer( cmd, pass );
	nvrhi::ComputeState state;
	state.pipeline = vkgi.passes[pass].pipeline;
	state.bindings = { vkgiSets.sets[pass] };
	if ( vkgi.passes[pass].bindless ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	cmd->dispatch( x, y, z );
}

/*
====================
VK_GI_WorldPass

	The world passes: light grid, probe cascade and radiance cache, fog
====================
*/
static void VK_GI_WorldPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkgi.constants, &vkgi.frameConstants, sizeof( vkgi.frameConstants ) );
	if ( vkgi.clearWorld ) {
		cmd->clearBufferUInt( vkgi.cacheKeys, 0 );
		cmd->clearBufferUInt( vkgi.probeStates, 0 );
		cmd->clearBufferUInt( vkgi.cacheCounter, 0 );
		vkgi.clearWorld = false;
	}
	if ( !vkgi.bounds.empty() ) {
		cmd->writeBuffer( vkgi.lightBounds, vkgi.bounds.data(), vkgi.bounds.size() * sizeof( vkLightBounds_t ) );
	}
	if ( VK_Glow_Active() ) {
		uint32_t places, draws;
		VK_Glow_Upload( cmd, places, draws );
		VK_GI_Dispatch( cmd, GIP_GLOW_BUILD, ( places + 63 ) / 64, 1, 1 );
		VK_GI_Dispatch( cmd, GIP_GLOW_SUM, 1, 1, 1 );
		VK_GI_Dispatch( cmd, GIP_GLOW_CELLS, ( draws + 63 ) / 64, 1, 1 );
	}
	const uint32_t groupsPerSide = VK_GI_GRID / 4;
	VK_GI_Dispatch( cmd, GIP_GRID, groupsPerSide, groupsPerSide, groupsPerSide * vkgi.gridCascades );

	if ( vkgi.giActive && vkgi.worldUpdate ) {
		const uint32_t probes = VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBES;
		if ( vkgi.updatedCascade >= 0 ) {
			VK_GI_Dispatch( cmd, GIP_TRACE, probes, 1, 1 );
		}
		// the shading list holds this frame's probe hits and the gather requests of the views since the
		// last shading
		VK_GI_Dispatch( cmd, GIP_ARGS, 1, 1, 1 );
		{
			const idVkGIStepTimer timer( cmd, GIP_SHADE );
			nvrhi::ComputeState state;
			state.pipeline = vkgi.passes[GIP_SHADE].pipeline;
			state.bindings = { vkgiSets.sets[GIP_SHADE], VK_BindlessTable() };
			state.indirectParams = vkgi.cacheArgs;
			cmd->setComputeState( state );
			cmd->dispatchIndirect( 0 );
		}
		cmd->clearBufferUInt( vkgi.cacheCounter, 0 );
		if ( vkgi.updatedCascade >= 0 ) {
			VK_GI_Dispatch( cmd, GIP_UPDATE, probes, 1, 1 );
		}
	}

	if ( vkgi.fogActive ) {
		VK_GI_Dispatch( cmd, GIP_FOG_INJECT, ( vkgi.fogSize[0] + 3 ) / 4, ( vkgi.fogSize[1] + 3 ) / 4, ( vkgi.fogSize[2] + 3 ) / 4 );
		VK_GI_Dispatch( cmd, GIP_FOG_INTEGRATE, ( vkgi.fogSize[0] + 7 ) / 8, ( vkgi.fogSize[1] + 7 ) / 8, 1 );
		if ( vkgi.historyView ) {
			if ( !vkgi.swapPending ) {
				cmd->copyTexture( vkgi.froxelHistory, nvrhi::TextureSlice(), vkgi.froxels, nvrhi::TextureSlice() );
			}
		}
	}
}

/*
====================
VK_GI_ParticleSet

	Like VK_GI_Set, for the particle light: its set is also made again when the collision pass has a new vertex buffer
====================
*/
static nvrhi::IBindingSet *VK_GI_ParticleSet( nvrhi::rt::IAccelStruct *tlas ) {
	int freeSlot = -1;
	for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
		if ( vkgi.particleSets[i] && vkgi.particleSetTlas[i] == tlas && vkgi.particleSetVertexes[i] == vkgi.particleVertexes ) {
			return vkgi.particleSets[i];
		}
		if ( !vkgi.particleSets[i] && freeSlot < 0 ) {
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 ) {
		for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
			vkgi.particleSets[i] = nullptr;
		}
		freeSlot = 0;
	}
	nvrhi::BindingSetDesc desc;
	VK_GI_FillParticleLight( desc, tlas );
	vkgi.particleSets[freeSlot] = vkr.device->createBindingSet( desc, vkgi.passes[GIP_PARTICLE_LIGHT].layout );
	vkgi.particleSetTlas[freeSlot] = tlas;
	vkgi.particleSetVertexes[freeSlot] = vkgi.particleVertexes;
	return vkgi.particleSets[freeSlot];
}

/*
====================
VK_GI_ParticlePass

	The light of the lit particles, after the grid and this frame's volume update. A pass of its own on the graphics
	queue: it reads the vertexes of the particle collisions, which are a vertex buffer the async queue can't take
====================
*/
static void VK_GI_ParticlePass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkgi.particlePoints, vkgi.particlePlaces.data(), vkgi.particlePlaces.size() * sizeof( idVec4 ) );
	if ( !vkgi.particleSpaceRows.empty() ) {
		cmd->writeBuffer( vkgi.particleSpaces, vkgi.particleSpaceRows.data(), vkgi.particleSpaceRows.size() * sizeof( idVec4 ) );
	}
	VK_GI_Dispatch( cmd, GIP_PARTICLE_LIGHT, (uint32_t)vkgi.particlePlaces.size() / 64, 1, 1 );
}

/*
====================
VK_GI_ProbePasses
====================
*/
static void VK_GI_ProbePasses( nvrhi::ICommandList *cmd ) {
	const uint32_t tilesX = (uint32_t)vkgi.spGrid[0], tilesY = (uint32_t)vkgi.spGrid[1], rows = (uint32_t)vkgi.spGridRows;
	cmd->clearBufferUInt( vkgi.spCounter, 0 );
	if ( vkgi.frameConstants.spParams[2] & VK_SPF_SCREEN_TRACE ) {
		VK_GI_Dispatch( cmd, GIP_SP_DEPTH, ( vkgi.renderWidth + 15 ) / 16, ( vkgi.renderHeight + 15 ) / 16, 1 );
	}
	VK_GI_Dispatch( cmd, GIP_SP_PLACE, ( tilesX + 7 ) / 8, ( tilesY + 7 ) / 8, 1 );
	VK_GI_Dispatch( cmd, GIP_SP_ADAPTIVE, ( tilesX + 7 ) / 8, ( tilesY + 7 ) / 8, 1 );
	if ( vkgi.compact ) {
		const uint32_t none[4] = { 0, 1, 1, 0 };
		cmd->writeBuffer( vkgi.spWorldArgs, none, sizeof( none ) );
		VK_GI_Dispatch( cmd, GIP_SP_AIM, tilesX, rows, 1 );
		{
			const idVkGIStepTimer timer( cmd, GIP_SP_WORLD );
			nvrhi::ComputeState state;
			state.pipeline = vkgi.passes[GIP_SP_WORLD].pipeline;
			state.bindings = { vkgiSets.sets[GIP_SP_WORLD], VK_BindlessTable() };
			state.indirectParams = vkgi.spWorldArgs;
			cmd->setComputeState( state );
			cmd->dispatchIndirect( 0 );
		}
		VK_GI_Dispatch( cmd, GIP_SP_BLEND, tilesX, rows, 1 );
	} else {
		VK_GI_Dispatch( cmd, GIP_SP_TRACE, tilesX, rows, 1 );
	}
	for ( uint32_t i = 0; i < 2; i++ ) {
		const int pass = i == 0 ? GIP_SP_FILTER1 : GIP_SP_FILTER2;
		const uint32_t push[4] = { i, 0, 0, 0 };
		const idVkGIStepTimer timer( cmd, pass );
		nvrhi::ComputeState state;
		state.pipeline = vkgi.passes[pass].pipeline;
		state.bindings = { vkgiSets.sets[pass] };
		cmd->setComputeState( state );
		cmd->setPushConstants( push, sizeof( push ) );
		cmd->dispatch( tilesX, rows );
	}
	if ( !vkgi.referenceActive ) {	// the reference has written its result there
		VK_GI_Dispatch( cmd, vkgi.contact ? GIP_SP_INTEGRATE_NEAR : GIP_SP_INTEGRATE, ( vkgi.gatherWidth + 7 ) / 8, ( vkgi.gatherHeight + 7 ) / 8, 1 );
	}
	if ( vkgi.historyView && !vkgi.swapPending ) {	// + swapPending
		cmd->copyTexture( vkgi.spOldAtlas, nvrhi::TextureSlice(), vkgi.spAtlas, nvrhi::TextureSlice() );
		cmd->copyBuffer( vkgi.spOldProbes, 0, vkgi.spProbes, 0, vkgi.spProbes->getDesc().byteSize );
		cmd->copyBuffer( vkgi.spOldTiles, 0, vkgi.spTiles, 0, vkgi.spTiles->getDesc().byteSize );
	}
}

/*
====================
VK_GI_DebugPass
====================
*/
static void VK_GI_DebugPass( nvrhi::ICommandList *cmd, void * ) {
	const uint32_t push[4] = { (uint32_t)vkgi.showMode, 0, 0, 0 };
	nvrhi::ComputeState state;
	state.pipeline = vkgi.passes[GIP_DEBUG].pipeline;
	state.bindings = { vkgiSets.sets[GIP_DEBUG] };
	cmd->setComputeState( state );
	cmd->setPushConstants( push, sizeof( push ) );
	cmd->dispatch( ( vkgi.renderWidth + 7 ) / 8, ( vkgi.renderHeight + 7 ) / 8 );
}

/*
====================
VK_GI_GatherPass

	The view passes: final gather, denoise, resolve
====================
*/
static void VK_GI_GatherPass( nvrhi::ICommandList *cmd, void * ) {
	uint32_t gx = ( vkgi.gatherWidth + 7 ) / 8, gy = ( vkgi.gatherHeight + 7 ) / 8;
	// the screen probes or the reference take the place of the gather and its blur
	if ( vkgi.referenceActive ) {
		VK_GI_Dispatch( cmd, GIP_REFERENCE, gx, gy, 1 );
	}
	if ( vkgi.mode == 1 ) {
		VK_GI_ProbePasses( cmd );
	} else if ( vkgi.mode == 2 && !vkgi.referenceActive ) {
		if ( vkgi.frameConstants.spParams[2] & VK_SPF_SCREEN_TRACE ) {
			VK_GI_Dispatch( cmd, GIP_SP_DEPTH, ( vkgi.renderWidth + 15 ) / 16, ( vkgi.renderHeight + 15 ) / 16, 1 );
		}
		VK_GI_Dispatch( cmd, GIP_FAST_GATHER, gx, gy, 1 );
	} else if ( !vkgi.referenceActive ) {
		VK_GI_Dispatch( cmd, GIP_GATHER, gx, gy, 1 );
	}
	if ( r_vkGIDenoise.GetBool() && ( vkgi.mode != 1 || vkgi.contact ) && !vkgi.referenceActive ) {	// the probes alone have no noise, the short rays do
		// twice, the second time with wider steps: few rays need more neighbors, and at a 16th
		// of the pixels both rounds together cost less than one of mode 0
		for ( int32_t step = 1; step <= ( vkgi.mode == 2 ? 2 : 1 ); step++ ) {
		int32_t horizontal[4] = { step, 0, 0, 0 };
		int32_t vertical[4] = { 0, step, 0, 0 };
		nvrhi::ComputeState state;
		state.pipeline = vkgi.passes[GIP_DENOISE_H].pipeline;
		state.bindings = { vkgiSets.sets[GIP_DENOISE_H] };
		cmd->setComputeState( state );
		cmd->setPushConstants( horizontal, sizeof( horizontal ) );
		cmd->dispatch( gx, gy );
		state.pipeline = vkgi.passes[GIP_DENOISE_V].pipeline;
		state.bindings = { vkgiSets.sets[GIP_DENOISE_V] };
		cmd->setComputeState( state );
		cmd->setPushConstants( vertical, sizeof( vertical ) );
		cmd->dispatch( gx, gy );
		}
	}
	VK_GI_Dispatch( cmd, GIP_RESOLVE, gx, gy, 1 );
	if ( vkgi.historyView ) {
		for ( int i = 0; i < 3; i++ ) {
			cmd->copyTexture( vkgi.history[i], nvrhi::TextureSlice(), vkgi.irradiance[i], nvrhi::TextureSlice() );
		}
		if ( !vkgi.swapPending ) {
			cmd->copyTexture( vkgi.historyCount, nvrhi::TextureSlice(), vkgi.count, nvrhi::TextureSlice() );
		}
		cmd->copyTexture( vkgi.historyGuide, nvrhi::TextureSlice(), vkgi.guide, nvrhi::TextureSlice() );
	}
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

/*
====================
VK_GI_RandomRotation

	A uniformly distributed random rotation (Shoemake's quaternion method)
====================
*/
static void VK_GI_RandomRotation( uint32_t seed, float rows[3][4] ) {
	idRandom rnd( (int)( seed * 2654435761u ) );
	const float u1 = rnd.RandomFloat(), u2 = rnd.RandomFloat() * idMath::TWO_PI, u3 = rnd.RandomFloat() * idMath::TWO_PI;
	const float a = idMath::Sqrt( 1.0f - u1 ), b = idMath::Sqrt( u1 );
	const idQuat q( a * idMath::Sin( u2 ), a * idMath::Cos( u2 ), b * idMath::Sin( u3 ), b * idMath::Cos( u3 ) );
	idMat3 m = q.ToMat3();
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 3; c++ ) {
			rows[r][c] = m[r][c];
		}
		rows[r][3] = 0.0f;
	}
}

/*
====================
VK_GI_Halton2

	Radical inverse in base 2 of the frame: a well spread depth jitter for the froxels
====================
*/
static float VK_GI_Halton2( uint32_t i ) {
	float f = 0.5f, r = 0.0f;
	while ( i ) {
		r += f * ( i & 1 );
		i >>= 1;
		f *= 0.5f;
	}
	return r;
}

/*
====================
VK_GI_NameHas
====================
*/
static bool VK_GI_NameHas( const char *name, const char *const *words ) {
	for ( int i = 0; words[i]; i++ ) {
		if ( idStr::FindText( name, words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
VK_GI_IsLitParticle

	Particles that are a medium the light passes through (steam, smoke, dust) rather than a light source
	(fire, sparks, flares, muzzle flashes, energy): blended particles unless their name says they glow, and
	additive ones whose name says they are a medium (Doom 3 draws much of its steam additively)
====================
*/
static bool VK_GI_IsLitParticle( const drawSurf_t *surf ) {
	static const char *const glowWords[] = { "fire", "flame", "spark", "glow", "flare", "ember", "muzzle", "plasma",
		"electric", "lightning", "energy", "explo", "bfg", "laser", "beam", "teleport", NULL };
	static const char *const mediumWords[] = { "smoke", "steam", "dust", "mist", "fog", "cloud", "vapor", "vapour",
		"haze", "debris", NULL };
	const idMaterial *material = surf->material;
	if ( !material || material->ReceivesLighting() || !surf->space || !surf->space->entityDef ) {
		return false;
	}
	// render snapshot, the entityDef may be gone (r_renderThread)
	if ( !dynamic_cast<const idRenderModelPrt *>( surf->space->hModel ) ) {
		// the game's smoke (idSmokeParticles): every puff of a level in one surface, so only lit place by place
		if ( r_vkParticleLightDetail.GetInteger() <= 0 || !surf->space->hModel
			|| idStr::Cmp( surf->space->hModel->Name(), "_SmokeParticle_Snapshot_" ) != 0 ) {
			return false;
		}
	}
	const char *name = material->GetName();
	// "explosion_smoke" is smoke: a medium word wins over a glow word
	const bool medium = VK_GI_NameHas( name, mediumWords );
	if ( !medium && VK_GI_NameHas( name, glowWords ) ) {
		return false;
	}
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( stage->lighting != SL_AMBIENT ) {
			continue;
		}
		const int blend = stage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
		if ( blend == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) ) {
			return true;
		}
		if ( ( blend == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) || blend == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE ) )
			&& medium ) {
			return true;
		}
		return false;
	}
	return false;
}

/*
====================
VK_GI_ParticlePlaces

	How many places a surface of numVerts vertexes takes in the light table
====================
*/
static int VK_GI_ParticlePlaces( int numVerts, int shift ) {
	return shift < 0 ? 1 : ( ( numVerts - 1 ) >> shift ) + 1;
}

/*
====================
VK_GI_ParticleIsLarge

	Whether the particles of a surface are wide enough on the screen for light that changes across their picture. The
	first particle stands for all: those of one stage are about the same size
====================
*/
static bool VK_GI_ParticleIsLarge( const viewDef_t *view, const drawSurf_t *surf, const idDrawVert *verts ) {
	const idVec3 &corner = verts[0].xyz;
	const float size = Max( ( verts[1].xyz - corner ).Length(), Max( ( verts[2].xyz - corner ).Length(), ( verts[3].xyz - corner ).Length() ) );
	const idVec3 local = surf->geo->bounds.GetCenter();
	idVec3 center;
	R_LocalPointToGlobal( surf->space->modelMatrix, local, center );
	const float nearest = ( center - view->renderView.vieworg ).Length() - surf->geo->bounds.GetRadius( local );
	return size > VK_GI_PARTICLE_CORNER_SIZE * Max( nearest, 1.0f );
}

/*
====================
VK_GI_AddParticlePlaces

	The places of one surface. Every particle is a quad of four vertexes (idParticleStage::CreateParticle, also for each
	link of a trail). A corner's place lies halfway to the middle of its quad: the corner itself is often inside the wall
	or floor that the smoke hangs on, where no light reaches.

	A place is ( world position, lights with a shadow ray ). Particles that collide are drawn from the collision pass's
	vertexes, which only the graphics card knows; their places are ( first vertex of the quad in that buffer, corner or
	4 for the middle, surface space, -1 - lights with a shadow ray ) and particle_light.comp reads the positions
====================
*/
static void VK_GI_AddParticlePlaces( const drawSurf_t *surf, int shift, float shadowed ) {
	const srfTriangles_t *tri = surf->geo;
	const float *model = surf->space->modelMatrix;
	idVec3 world;
	if ( shift < 0 ) {
		R_LocalPointToGlobal( model, tri->bounds.GetCenter(), world );
		vkgi.particlePlaces.push_back( idVec4( world.x, world.y, world.z, shadowed ) );
		return;
	}
	const int places = VK_GI_ParticlePlaces( tri->numVerts, shift );
	nvrhi::IBuffer *collided = NULL;
	uint64_t offset = 0;
	if ( VK_Particles_Geometry( tri, &collided, &offset ) && (int)vkgi.particleSpaceRows.size() < VK_GI_MAX_PARTICLE_SPACES * 3 ) {
		const float space = (float)( vkgi.particleSpaceRows.size() / 3 );
		for ( int row = 0; row < 3; row++ ) {
			vkgi.particleSpaceRows.push_back( idVec4( model[row], model[4 + row], model[8 + row], model[12 + row] ) );
		}
		vkgi.particleVertexes = collided;
		const int base = (int)( offset / sizeof( idDrawVert ) );
		for ( int i = 0; i < places; i++ ) {
			const int vertex = i << shift;
			vkgi.particlePlaces.push_back( idVec4( (float)( base + ( vertex & ~3 ) ), shift == 0 ? (float)( vertex & 3 ) : 4.0f, space, -1.0f - shadowed ) );
		}
		return;
	}
	const idDrawVert *verts = (const idDrawVert *)VK_SurfaceVertexes( tri );
	for ( int i = 0; i < places; i++ ) {
		const int vertex = i << shift;
		const idDrawVert *quad = verts + ( vertex & ~3 );
		idVec3 local = ( quad[0].xyz + quad[1].xyz + quad[2].xyz + quad[3].xyz ) * 0.25f;
		if ( shift == 0 ) {
			local = ( local + verts[vertex].xyz ) * 0.5f;
		}
		R_LocalPointToGlobal( model, local, world );
		vkgi.particlePlaces.push_back( idVec4( world.x, world.y, world.z, shadowed ) );
	}
}

/*
====================
VK_GI_CollectParticles

	The lit particle surfaces of the view get their places in the light table: one for the surface (its bounds center),
	one per particle or one per corner (r_vkParticleLightDetail). Needs this frame's VK_Particles_AddPasses before it
====================
*/
static void VK_GI_CollectParticles( const viewDef_t *view ) {
	typedef struct {
		const drawSurf_t *	surf;
		int					shift;
	} litSurface_t;
	static std::vector<litSurface_t> lit;

	VK_GI_ForgetParticles();
	vkgi.particleView = view;
	if ( !r_vkParticleLighting.GetBool() || !vkgi.particleLight ) {
		return;
	}
	const int detail = r_vkParticleLightDetail.GetInteger();
	const int budget = idMath::ClampInt( 256, VK_GI_MAX_PARTICLE_LIGHTS, r_vkParticleLightPoints.GetInteger() );
	lit.clear();
	int total = 0;
	for ( int i = 0; i < view->numDrawSurfs && (int)lit.size() < budget; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		if ( !surf->geo || surf->material->GetSort() < SS_DECAL || !VK_GI_IsLitParticle( surf ) ) {
			continue;
		}
		litSurface_t l;
		l.surf = surf;
		l.shift = -1;
		const srfTriangles_t *tri = surf->geo;
		if ( detail > 0 && tri->numVerts >= 4 && ( tri->numVerts & 3 ) == 0 ) {
			const idDrawVert *verts = (const idDrawVert *)VK_SurfaceVertexes( tri );
			if ( verts ) {
				l.shift = detail > 1 && VK_GI_ParticleIsLarge( view, surf, verts ) ? 0 : 2;
			}
		}
		total += VK_GI_ParticlePlaces( tri->numVerts, l.shift );
		lit.push_back( l );
	}
	// over the budget: first no corners, then two, four, eight... particles share a place
	for ( int coarser = 2; total > budget && coarser < 24; coarser++ ) {
		total = 0;
		for ( litSurface_t &l : lit ) {
			if ( l.shift >= 0 ) {
				l.shift = Max( l.shift, coarser );
			}
			total += VK_GI_ParticlePlaces( l.surf->geo->numVerts, l.shift );
		}
	}
	const float shadowed = (float)idMath::ClampInt( 0, 16, r_vkParticleShadowedLights.GetInteger() );
	for ( const litSurface_t &l : lit ) {
		vkParticleLightEntry_t entry;
		entry.first = (int)vkgi.particlePlaces.size();
		entry.shift = l.shift;
		vkgi.particleIndex[l.surf] = entry;
		VK_GI_AddParticlePlaces( l.surf, l.shift, shadowed );
	}
	// whole groups of threads
	while ( vkgi.particlePlaces.size() & 63 ) {
		vkgi.particlePlaces.push_back( idVec4( 0.0f, 0.0f, 0.0f, VK_GI_PARTICLE_POINT_UNUSED ) );
	}
}

/*
====================
VK_GI_ParticleLight

	The light table slot and the surface's places in it, false when it isn't lit this view. shift -1: the surface has the
	one place index, else vertex v has place index + ( v >> shift )
====================
*/
bool VK_GI_ParticleLight( const drawSurf_t *surf, int &slot, int &index, int &shift ) {
	if ( vkgi.particleView != VK_Backend_View() || vkgi.particlePlaces.empty() || !( vkgi.giActive || vkgi.fogActive ) ) {
		return false;
	}
	auto it = vkgi.particleIndex.find( surf );
	if ( it == vkgi.particleIndex.end() ) {
		return false;
	}
	slot = VK_GLEmu_ExternalSlot( 1, vkgi.particleLight );
	index = it->second.first;
	shift = it->second.shift;
	return slot >= 0;
}

/*
====================
VK_GI_ParticleLightMin
====================
*/
float VK_GI_ParticleLightMin( void ) {
	return r_vkParticleLightMin.GetFloat();
}

/*
====================
VK_GI_SwapHistories

	What the last main view made was copied into the textures the next one reads as its
	history. Instead the two change places, and with them the binding sets, so none is made again. The resolved irradiance
	and its guide are still copied: the lighting and the reflections hold on to those.
====================
*/
static void VK_GI_SwapHistories( void ) {
	std::swap( vkgi.froxels, vkgi.froxelHistory );
	std::swap( vkgi.count, vkgi.historyCount );
	std::swap( vkgi.spAtlas, vkgi.spOldAtlas );
	std::swap( vkgi.spProbes, vkgi.spOldProbes );
	std::swap( vkgi.spTiles, vkgi.spOldTiles );
	std::swap( vkgi.setKey, vkgi.otherSetKey );
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		std::swap( vkgi.passes[p].sets, vkgi.passes[p].otherSets );
		std::swap( vkgi.passes[p].setTlas, vkgi.passes[p].otherSetTlas );
	}
}

/*
====================
VK_GI_AddPasses
====================
*/
int VK_GI_AddPasses( const viewDef_t *view, const vkGIInputs_t &in ) {
	// the passes of the view before have been recorded by now
	if ( vkgi.swapPending ) {
		vkgi.swapPending = false;
		VK_GI_SwapHistories();
	}
	vkgi.giActive = vkgi.fogActive = false;
	// no lit particles unless this view runs the world pass
	VK_GI_ForgetParticles();
	vkgi.updatedCascade = -1;
	vkgi.worldPass = -1;
	if ( !vkgi.initialized || !in.tlas || !in.lights ) {
		return -1;
	}
	const bool gi = r_vkGI.GetBool() && in.tlasReal;
	const bool fog = r_vkVolumetricFog.GetBool() && ( r_vkFogDensity.GetFloat() > 0.0f || r_vkLightShafts.GetFloat() > 0.0f )
		&& ( r_vkQuake4Fog.GetBool() || !Com_IsQuake4() );
	if ( !gi && !fog ) {
		vkgi.haveHistory = false;
		vkgi.haveFogHistory = false;
		return -1;
	}
	VK_GI_EnsureTargets();
	VK_GI_EnsureWorld( in.numLights + in.numWorldLights );
	vkgi.mode = gi ? r_vkGIMode.GetInteger() : 0;
	vkgi.referenceActive = gi && r_vkGIReference.GetBool() && VK_Backend_IsHistoryView();
	vkgi.showMode = gi && VK_Backend_IsHistoryView() ? r_vkShowGI.GetInteger() : 0;
	vkgi.litImage = in.litImage;
	vkgi.compact = vkgi.mode == 1 && r_vkGICompact.GetBool();
	vkgi.contact = vkgi.mode == 1 && r_vkGIContact.GetInteger() == 2;
	if ( VK_Backend_IsHistoryView() ) {
		VK_GI_UpdateLoad();
	}
	if ( vkgi.mode >= 1 ) {
		VK_GI_EnsurePyramid();
	}
	if ( vkgi.mode == 1 || vkgi.showMode > 0 ) {
		VK_GI_EnsureProbes();
	}
	if ( vkgi.referenceActive ) {
		const uint64_t bytes = (uint64_t)vkgi.guide->getDesc().width * vkgi.guide->getDesc().height * VK_SP_SH;
		if ( !vkgi.reference || vkgi.reference->getDesc().byteSize != bytes ) {
			vkgi.reference = VK_CreateBuffer( "GI reference", bytes, VK_SP_SH, true );
			vkgi.referenceFrames = 0;
		}
	} else {
		vkgi.reference = nullptr;	// 25 MB at 1080p
		vkgi.referenceFrames = 0;
	}

	vkgi.lightingConstants = in.lightingConstants;
	vkgi.lights = in.lights;
	vkgi.tlas = in.tlas;
	vkgi.bounds.assign( in.bounds, in.bounds + in.numLights + in.numWorldLights );	// + numWorldLights
	vkgi.renderWidth = in.renderWidth;
	vkgi.renderHeight = in.renderHeight;
	const int scale = vkgi.gatherScale;
	vkgi.gatherWidth = ( in.renderWidth + scale - 1 ) / scale;
	vkgi.gatherHeight = ( in.renderHeight + scale - 1 ) / scale;
	vkgi.historyView = VK_Backend_IsHistoryView();
	// the probes and the cache shading follow the main view; subviews (mirrors, cameras) read them
	vkgi.worldUpdate = vkgi.historyView && !VK_Backend_IsSecondEye();
	const bool glow = gi && vkgi.worldUpdate && VK_Glow_Prepare( view );
	VK_GI_CheckSetKey();

	// history: the previous main view of the last frame at the same render size
	const bool continuous = vkgi.lastHistorySerial + 1 == vkr.historySerial && vkgi.historyWidth == in.renderWidth
		&& vkgi.historyHeight == in.renderHeight;
	const bool history = vkgi.historyView && continuous;

	float viewProj[16];
	VK_ViewProjection( view, viewProj );
	const idVec3 &origin = view->renderView.vieworg;

	vkGIConstants_t &c = vkgi.frameConstants;
	memset( &c, 0, sizeof( c ) );
	const uint64_t decals = VK_Decals_RayAddress();
	c.decals[0] = (uint32_t)decals;
	c.decals[1] = (uint32_t)( decals >> 32 );
	// light grid
	const float cell = r_vkGIGridCell.GetFloat();
	for ( int i = 0; i < vkgi.gridCascades; i++ ) {
		const float size = cell * (float)( 1 << i );
		for ( int a = 0; a < 3; a++ ) {
			c.gridCascades[i][a] = ( idMath::Floor( origin[a] / size ) - VK_GI_GRID / 2 ) * size;
		}
		c.gridCascades[i][3] = size;
	}
	c.gridParams[0] = (uint32_t)vkgi.gridCascades;
	c.gridParams[1] = (uint32_t)vkgi.gridLights;
	c.gridParams[2] = (uint32_t)in.numLights;
	// irradiance volumes
	const float spacing = r_vkGIProbeSpacing.GetFloat();
	for ( int i = 0; i < vkgi.probeCascades; i++ ) {
		const float s = spacing * (float)( 1 << i );
		for ( int a = 0; a < 3; a++ ) {
			c.probeOrigin[i][a] = (int32_t)idMath::Floor( origin[a] / s ) - VK_GI_PROBES / 2;
		}
		c.probeSpacing[i][0] = s;
	}
	if ( gi && vkgi.worldUpdate ) {
		vkgi.updatedCascade = vkgi.nextCascade;
		// While lights change, every other turn goes to the finest cascade, the one around the player: each further bounce
		// of the old light waits for its next turn.
		if ( vkgi.lightsChanged && vkgi.lastCascade != 0 && vkgi.cascadeUpdates >= vkgi.probeCascades ) {
			vkgi.updatedCascade = 0;
		} else {
			vkgi.nextCascade = ( vkgi.nextCascade + 1 ) % vkgi.probeCascades;
		}
		vkgi.lastCascade = vkgi.updatedCascade;
	}
	c.probeParams[0] = (uint32_t)vkgi.probeCascades;
	c.probeParams[1] = (uint32_t)idMath::ClampInt( 16, 64, r_vkGIProbeRays.GetInteger() );
	c.probeParams[2] = vkgi.updatedCascade >= 0 ? (uint32_t)vkgi.updatedCascade : ~0u;
	c.probeParams[3] = (uint32_t)vkr.frameSerial;
	c.probeParams2[0] = idMath::ClampFloat( 0.0f, 0.999f, r_vkGIProbeHysteresis.GetFloat() );
	c.probeParams2[1] = spacing * (float)( 1 << ( vkgi.probeCascades - 1 ) ) * VK_GI_PROBES;	// longest probe ray
	c.probeParams2[2] = 0.3f;	// sample point offset, in probe spacings
	c.probeParams2[3] = 0.25f;	// share of back face hits that turns a probe off
	VK_GI_RandomRotation( (uint32_t)vkr.frameSerial, c.rayRotation );
	// radiance cache
	c.cacheParams[0] = vkgi.cacheCapacity;
	c.cacheParams[1] = vkgi.requestCapacity;
	c.cacheParams[2] = Max( (uint32_t)vkr.frameSerial, 1u );	// 0 marks an entry that was never shaded
	c.cacheParams[3] = (uint32_t)Max( 1, r_vkGICacheReshade.GetInteger() );
	c.cacheParams2[0] = r_vkGICacheCell.GetFloat();
	c.cacheParams2[1] = 256.0f;	// distance where the cells start to grow
	c.cacheParams2[2] = 0.5f;	// share of an entry's old radiance kept when it is shaded again
	c.cacheParams2[3] = r_vkGIBounce.GetFloat();
	const float boost = r_vkGIColorBoost.GetFloat();
	const float flashlight = r_vkGIFlashlight.GetFloat();
	memcpy( &c.refParams[3], &boost, sizeof( boost ) );
	memcpy( &c.spParams3[3], &flashlight, sizeof( flashlight ) );
	c.cacheParams3[0] = (uint32_t)Max( 0, r_vkGICacheLights.GetInteger() );
	c.cacheParams3[2] = VK_RT_MASK_SHADOW | VK_RT_MASK_VISIBLE;	// RT_MASK_GI
	c.cacheParams3[3] = VK_RT_MASK_SHADOW;
	if ( vkgi.mode >= 1 ) {
		c.cacheParams3[1] = VK_GIF_BEST_LIGHTS | ( vkgi.referenceActive ? 0 : VK_GIF_CLAMP )
			| ( r_vkGIReact.GetBool() ? VK_GIF_REFRESH : 0 ) | ( r_vkGIRelocate.GetBool() ? VK_GIF_RELOCATE : 0 );
		if ( r_vkGIReact.GetBool() && vkgi.historyView ) {
			VK_GI_TrackLights( in, c );
		} else if ( vkgi.historyView ) {
			vkgi.lightsChanged = vkgi.lostLights = false;
		}
		if ( r_vkGIQuality.GetInteger() == 0 || vkgi.load >= 2 ) {
			c.cacheParams[1] = Min( c.cacheParams[1], 16384u );
		}
		// what a frame leaves to the next ones
		const uint32_t rays = r_vkGIRayShare.GetInteger() >= 4 ? 4 : ( r_vkGIRayShare.GetInteger() >= 2 ? 2 : 1 );
		const uint32_t volumes = r_vkGIVolumeShare.GetInteger() >= 4 ? 4 : ( r_vkGIVolumeShare.GetInteger() >= 2 ? 2 : 1 );
		c.spParams3[0] = vkgi.load > 0 ? 4 : rays;
		c.spParams3[1] = vkgi.load > 0 ? 4 : volumes;
		c.spParams3[2] = (uint32_t)( vkr.frameSerial / (uint64_t)vkgi.probeCascades );
	}
	c.cacheParams3[1] |= r_vkGILateTextures.GetBool() ? VK_GIF_LATE_TEXTURES : 0;
	c.cacheParams3[1] |= r_vkGlowLight.GetBool() ? 0 : VK_GIF_NO_GLOW_LIGHT;
	c.cacheParams3[1] |= glow ? VK_GIF_GLOW_LIGHTS : 0;
	c.cacheParams3[1] |= vkgi.contact && !vkgi.referenceActive ? VK_GIF_CONTACT : 0;
	c.cacheParams3[1] |= vkgi.mode == 2 ? VK_GIF_ONE_RAY : 0;
	if ( view->giSurroundings ) {
		c.gridParams[3] = (uint32_t)in.numWorldLights;
		c.cacheParams3[1] |= VK_GIF_WORLD | ( VK_Scene_HasScreens() ? VK_GIF_SCREENS : 0 );	// + GIF_SCREENS
		c.cacheParams3[2] = VK_RT_MASK_GI_WORLD;
		c.cacheParams3[3] = VK_RT_MASK_SHADOW | VK_RT_MASK_GI_SHADOW;
	}
	if ( vkgi.mode == 1 || vkgi.showMode > 0 ) {
		const int side = vkgi.spSide;
		vkgi.spGrid[0] = ( in.renderWidth + side - 1 ) / side;
		vkgi.spGrid[1] = ( in.renderHeight + side - 1 ) / side;
		vkgi.spGridRows = Min( vkgi.spRows, vkgi.spGrid[1] + (int)idMath::Ceil( vkgi.spGrid[1] * vkgiProbeExtra[r_vkGIQuality.GetInteger()] ) );
		c.spGrid[0] = (uint32_t)vkgi.spGrid[0];
		c.spGrid[1] = (uint32_t)vkgi.spGrid[1];
		c.spGrid[2] = (uint32_t)side;
		c.spGrid[3] = (uint32_t)( vkgi.spGrid[0] * ( vkgi.spGridRows - vkgi.spGrid[1] ) );
		// the R2 sequence covers the tile evenly in any number of frames
		const double turn = (double)( vkr.frameSerial & 4095 );
		c.spParams[0] = (uint32_t)( ( turn * 0.7548776662 - floor( turn * 0.7548776662 ) ) * side );
		c.spParams[1] = (uint32_t)( ( turn * 0.5698402910 - floor( turn * 0.5698402910 ) ) * side );
		c.spParams[2] = ( history && vkgi.haveProbeHistory && vkgi.historyGrid[0] == vkgi.spGrid[0] && vkgi.historyGrid[1] == vkgi.spGrid[1]
				&& vkgi.historyGrid[2] == side && r_vkGITemporal.GetBool() ? VK_SPF_HISTORY : 0 )
			| ( r_vkGIProbeFilter.GetBool() ? VK_SPF_FILTER : 0 )
			| ( r_vkGIImportance.GetBool() ? VK_SPF_IMPORTANCE : 0 );
		c.spParams[3] = (uint32_t)r_vkGIProbeFrames.GetInteger();
	}
	// + mode 2
	if ( vkgi.mode >= 1 ) {
		c.spParams[2] |= r_vkGIScreenTrace.GetBool() ? VK_SPF_SCREEN_TRACE : 0;
		c.spParams2[0] = 256.0f;	// screen trace: distance, steps, thickness (like r_vkSSRThickness)
		c.spParams2[1] = 32.0f;
		c.spParams2[2] = 8.0f;
		c.spParams2[3] = Min( r_vkGIProbeReach.GetFloat(), r_vkGIRayLength.GetFloat() );
	}
	if ( vkgi.referenceActive ) {
		// not the view projection: temporal antialiasing moves that every frame
		if ( !history || vkgi.referenceOrigin != origin || vkgi.referenceAxis != view->renderView.viewaxis || vkgi.referenceFov != view->renderView.fov_x ) {
			vkgi.referenceFrames = 0;
		}
		vkgi.referenceOrigin = origin;
		vkgi.referenceAxis = view->renderView.viewaxis;
		vkgi.referenceFov = view->renderView.fov_x;
		c.refParams[0] = 4;
		c.refParams[1] = vkgi.referenceFrames++;
		c.refParams[2] = 5;
	}
	// gather
	c.gatherParams[0] = (uint32_t)vkgi.gatherWidth;
	c.gatherParams[1] = (uint32_t)vkgi.gatherHeight;
	c.gatherParams[2] = (uint32_t)scale;
	c.gatherParams[3] = ( history && vkgi.haveHistory && r_vkGITemporal.GetBool() && !vkgi.referenceActive ? VK_GI_GATHER_HISTORY : 0 )	// + referenceActive
		| ( vkgi.cascadeUpdates >= vkgi.probeCascades ? VK_GI_GATHER_VOLUMES : 0 );
	c.gatherParams2[0] = r_vkGIRayLength.GetFloat();
	c.gatherParams2[1] = VK_Look_Value( view, r_vkGIIntensity.GetFloat(), Max( r_vkGIIntensity.GetFloat(), 0.4f ) );
	c.gatherParams2[2] = (float)r_vkGIMaxFrames.GetInteger() * ( vkgi.mode == 2 ? 2.0f : 1.0f );	// * 2, for its fewer rays
	c.gatherParams2[3] = 0.05f;	// depth difference, relative to the view distance, that separates surfaces
	memcpy( c.prevViewProj, history && vkgi.havePrevViewProj ? vkgi.prevViewProj : viewProj, sizeof( c.prevViewProj ) );
	// fog
	c.fogParams[0] = r_vkFogDensity.GetFloat();
	c.fogParams[1] = r_vkFogAnisotropy.GetFloat();
	c.fogParams[2] = VK_FOG_NEAR;
	c.fogParams[3] = Max( r_vkFogDistance.GetFloat(), VK_FOG_NEAR * 2.0f );
	c.fogGrid[0] = (uint32_t)vkgi.fogSize[0];
	c.fogGrid[1] = (uint32_t)vkgi.fogSize[1];
	c.fogGrid[2] = (uint32_t)vkgi.fogSize[2];
	const float fogHistory = r_vkFogTemporal.GetFloat();
	c.fogGrid[3] = ( history && vkgi.haveFogHistory && fogHistory > 0.0f ? VK_FOG_HISTORY : 0 )
		| ( in.tlasReal && in.shadows ? VK_FOG_SHADOWS : 0 )
		| ( ( history && fogHistory > 0.0f && r_vkFogPickLight.GetBool() ) ? VK_FOG_PICK_LIGHT : 0 );	// the history averages the draws
	c.fogParams2[0] = r_vkFogAmbient.GetFloat();
	c.fogParams2[1] = fogHistory;
	uint32_t jitterIndex = (uint32_t)( vkr.frameSerial & 15 );
	if ( ( c.fogGrid[3] & VK_FOG_HISTORY ) && r_vkFogInterleave.GetBool() ) {
		c.fogGrid[3] |= VK_FOG_HALF | ( ( vkr.frameSerial & 1 ) ? VK_FOG_OTHER_HALF : 0 );
		c.fogParams2[1] = fogHistory * fogHistory;	// a froxel gets new light half as often: twice the share, so it follows as fast
		jitterIndex = (uint32_t)( ( vkr.frameSerial >> 1 ) & 15 );	// or each half would only ever see half of the offsets
	}
	c.fogParams2[2] = ( c.fogGrid[3] & VK_FOG_HISTORY ) ? VK_GI_Halton2( jitterIndex + 1 ) : 0.5f;
	c.fogParams2[3] = (float)Max( 0, r_vkFogShadowedLights.GetInteger() );
	c.shaftParams[0] = ( c.fogGrid[3] & VK_FOG_SHADOWS ) ? r_vkLightShafts.GetFloat() * VK_LIGHT_SHAFT_SCATTER : 0.0f;
	c.shaftParams[1] = r_vkLightShaftStart.GetFloat();
	c.shaftParams[2] = r_vkLightShaftFlashlight.GetFloat();
	c.shaftParams[3] = (float)r_vkLightShaftRays.GetInteger();
	c.shaftParams2[0] = r_vkLightShaftReach.GetFloat();
	// the HZB is only built for the history view
	int hzb[3];
	VK_VisBuffer_HzbSize( hzb );
	if ( r_vkFogSkipHidden.GetBool() && VK_Backend_IsHistoryView() && VK_VisBuffer_HasView() ) {
		c.fogHidden[0] = (float)hzb[0] / vkgi.fogSize[0];
		c.fogHidden[1] = (float)hzb[1] / vkgi.fogSize[1];
		// VK_ViewProjection: depth = ( 0.5 * p14 - 0.5 * p10 * w + 0.5 * w ) / w
		c.fogHidden[2] = 0.5f * view->projectionMatrix[14];
		c.fogHidden[3] = 0.5f * view->projectionMatrix[10] - 0.5f;
		// the five froxels a test looks at span about two texels of this level, so it reads nine at most
		const float texels = 5.0f * Max( c.fogHidden[0], c.fogHidden[1] );
		int level = 0;
		while ( level < hzb[2] - 1 && texels > (float)( 2 << level ) ) {
			level++;
		}
		c.fogHzb[0] = level;
		c.fogHzb[1] = Max( 1, hzb[0] >> level ) - 1;
		c.fogHzb[2] = Max( 1, hzb[1] >> level ) - 1;
		c.fogHzb[3] = 1;
	}

	VK_Sky_Dust( c.dust );
	vkgi.giActive = gi;
	vkgi.fogActive = fog;
	VK_GI_CollectParticles( view );
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		const bool runs = VK_GI_PassNeeded( p ) && !( p == GIP_GATHER && vkgi.mode != 0 ) && !( p == GIP_FOG_INJECT && !fog )
			&& !( p == GIP_PARTICLE_LIGHT && vkgi.particlePlaces.empty() );
		vkgiSpans[p] = runs && vkgi.historyView && vkgiStepNames[p] ? VK_Graph_TakeDetailSpan( vkgiStepNames[p] ) : -1;
		if ( !VK_GI_PassNeeded( p ) ) {
			vkgiSets.sets[p] = NULL;
			continue;
		}
		if ( p == GIP_PARTICLE_LIGHT ) {
			// its own pass below: the set follows a buffer of the particle collisions
			vkgiSets.sets[p] = NULL;
			continue;
		}
		vkgiSets.sets[p] = VK_GI_Set( p, in.tlas );
		if ( !vkgiSets.sets[p] ) {
			vkgi.giActive = vkgi.fogActive = false;
			return -1;
		}
	}

	// the world passes wait for this view's light tile pass: it uploads the lights and the lighting
	// constants, and everything the earlier views read is done on the graphics queue by then
	const vkQueue_t worldQueue = r_vkGIAsync.GetBool() ? VKQ_ASYNC : VKQ_GRAPHICS;
	const int worldPass = VK_Graph_AddPass( "GI world, fog", worldQueue, VK_GI_WorldPass, NULL );
	vkgi.worldPass = worldPass;
	VK_Graph_DependsOn( worldPass, in.lightTilePass );
	VK_Graph_DependsOn( worldPass, in.tlasPass );
	if ( !vkgi.particlePlaces.empty() ) {
		vkgiSets.sets[GIP_PARTICLE_LIGHT] = VK_GI_ParticleSet( in.tlas );
		if ( vkgiSets.sets[GIP_PARTICLE_LIGHT] ) {
			// the collision pass was added before this one and is on the same queue, so it has run by then
			const int particlePass = VK_Graph_AddPass( "particle light", VKQ_GRAPHICS, VK_GI_ParticlePass, NULL );
			VK_Graph_DependsOn( particlePass, worldPass );
			VK_Graph_DependsOn( particlePass, in.tlasPass );
		} else {
			VK_GI_ForgetParticles();	// drawn with their full color, like without the light grid
		}
	}
	int lastPass = worldPass;
	if ( gi ) {
		const int gatherPass = VK_Graph_AddPass( "GI gather", VKQ_GRAPHICS, VK_GI_GatherPass, NULL );
		VK_Graph_DependsOn( gatherPass, worldPass );
		VK_Graph_DependsOn( gatherPass, in.tlasPass );
		lastPass = gatherPass;
	}

	if ( vkgi.historyView ) {
		vkgi.swapPending = r_vkSwapHistory.GetBool();
		vkgi.lastHistorySerial = vkr.historySerial;
		vkgi.historyWidth = in.renderWidth;
		vkgi.historyHeight = in.renderHeight;
		memcpy( vkgi.prevViewProj, viewProj, sizeof( vkgi.prevViewProj ) );
		vkgi.havePrevViewProj = true;
		vkgi.haveHistory = gi;
		vkgi.haveProbeHistory = vkgi.mode == 1;
		vkgi.historyGrid[0] = vkgi.spGrid[0];
		vkgi.historyGrid[1] = vkgi.spGrid[1];
		vkgi.historyGrid[2] = vkgi.spSide;
		vkgi.haveFogHistory = fog;
		if ( vkgi.updatedCascade >= 0 ) {
			vkgi.cascadeUpdates++;
		}
	}
	return lastPass;
}

/*
====================
VK_GI_Active
====================
*/
bool VK_GI_Active( void ) {
	return vkgi.giActive;
}

/*
====================
VK_GI_AddDebugPass
====================
*/
void VK_GI_AddDebugPass( void ) {
	if ( vkgi.giActive && vkgi.showMode > 0 ) {
		VK_Graph_AddPass( "show GI", VKQ_GRAPHICS, VK_GI_DebugPass, NULL );
	}
}

/*
====================
VK_GI_Load
====================
*/
int VK_GI_Load( void ) {
	return vkgi.load;
}

/*
====================
VK_GI_BounceOpen
====================
*/
bool VK_GI_BounceOpen( void ) {
	return vkgi.referenceActive || ( vkgi.mode >= 1 && r_vkGIContact.GetInteger() > 0 );
}

/*
====================
VK_GI_Mode
====================
*/
int VK_GI_Mode( void ) {
	return vkgi.giActive ? vkgi.mode : 0;
}

/*
====================
VK_GI_Irradiance

	0..2: the resolved SH of red, green, blue, 3: the gather guide
====================
*/
nvrhi::ITexture *VK_GI_Irradiance( int channel ) {
	return channel < 3 ? vkgi.irradiance[channel].Get() : vkgi.guide.Get();
}

/*
====================
VK_GI_GatherScale
====================
*/
int VK_GI_GatherScale( void ) {
	return Max( vkgi.gatherScale, 1 );
}

/*
====================
VK_GI_Fog
====================
*/
bool VK_GI_Fog( float params[4] ) {
	params[0] = vkgi.frameConstants.fogParams[2];
	params[1] = vkgi.frameConstants.fogParams[3];
	params[2] = (float)vkgi.fogSize[2];
	params[3] = vkgi.fogActive ? 1.0f : 0.0f;
	return vkgi.fogActive;
}

/*
====================
VK_GI_WorldItems

	The reflection passes trace into the same world: the GI
	constants, the surface records, the irradiance volumes and the radiance cache at the GI shaders' slots
====================
*/
void VK_GI_WorldItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkgi.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, VK_Scene_Surfaces() ) );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
}

/*
====================
VK_GI_LightGridItems

	The path tracer samples lights from the world light grid
====================
*/
void VK_GI_LightGridItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 21, vkgi.grid ) );
}

/*
====================
VK_GI_WorldPassHandle
====================
*/
int VK_GI_WorldPassHandle( void ) {
	return vkgi.giActive ? vkgi.worldPass : -1;
}

/*
====================
VK_GI_VolumesValid
====================
*/
bool VK_GI_VolumesValid( void ) {
	return vkgi.giActive && ( vkgi.frameConstants.gatherParams[3] & VK_GI_GATHER_VOLUMES ) != 0;
}

/*
====================
VK_GI_FogVolume
====================
*/
nvrhi::ITexture *VK_GI_FogVolume( void ) {
	return vkgi.fogVolume;
}
