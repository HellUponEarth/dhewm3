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

// Code Modification - Game Launcher
// Startup launcher: detects game installations and mods, lets the player pick
// a game plus any number of mods, then hands the choice to the file system.
// Written from scratch for this engine (no code taken from other source ports).

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/math/Math.h"
#include "idlib/containers/List.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h" // MAX_OSPATH
#include "framework/Licensee.h"
#include "sys/sys_public.h"

#include "framework/Launcher.h"

#include <stdio.h>
#include <stdlib.h>

// The launcher only knows the canonical names of the mods that depend on RoE.
// (moved here from Session_menu.cpp so the main menu's mod list and the launcher agree)
bool Com_ModNeedsD3XP( const char *modDir ) {
	static const char* d3xpMods[] = {
		// if there are more mods that need d3xp as base (and that are supported by dhewm3), add them here
		"bloodmod_roe",
		"d3le", // The Lost Mission
		"librecoopd3xp",
		"perfected_roe",
		"sikkmodd3xp",
		// Doom 3: Phobos (they haven't released source yet, so it won't work yet, but who knows)
		"tfphobos"
	};
	if ( modDir == NULL ) {
		return false;
	}
	for ( size_t i = 0; i < sizeof( d3xpMods ) / sizeof( d3xpMods[0] ); ++i ) {
		if ( idStr::Icmp( modDir, d3xpMods[i] ) == 0 ) {
			return true;
		}
	}
	return false;
}

// Command line only: the config files are executed after the file system is up, which is
// too late for a choice that decides how the file system is set up. The persistent
// "show at startup" choice lives in launcher.cfg instead (see LoadSettings()).
static idCVar com_launcher( "com_launcher", "1", CVAR_SYSTEM | CVAR_INIT | CVAR_INTEGER,
	"startup game/mod launcher: 0 = never show it (original startup), 1 = show it unless disabled in the launcher, 2 = always show it", 0, 2 );

// Code Modification - Launcher Graphics
// The launcher runs before the config files are executed, and almost all effect cvars are archived,
// so values set right away would be overwritten by dhewm.cfg. They are kept here and applied by
// Com_ApplyLauncherGraphics() after the configs ran (see idCommonLocal::InitGame()).
static idStrList	launcherGfxNames;
static idStrList	launcherGfxValues;

bool Com_ApplyLauncherGraphics( void ) {
	if ( launcherGfxNames.Num() == 0 ) {
		return false;
	}
	for ( int i = 0; i < launcherGfxNames.Num(); i++ ) {
		// game cvars (g_*) don't exist before the game library is loaded; setting them creates
		// them and the game's static registration later keeps the value, just like config values
		cvarSystem->SetCVarString( launcherGfxNames[i], launcherGfxValues[i] );
	}
	common->Printf( "Launcher: applied %d graphics/performance settings\n", launcherGfxNames.Num() );
	launcherGfxNames.Clear();
	launcherGfxValues.Clear();
	return true;
}
// End of Code Modification - Launcher Graphics

// Code Modification - Launcher Editor: set when the player picked "Editor" instead of "Play"
static bool launcherStartsEditor = false;
// Code Modification - Forge Editor: which editor the button opens (Forge in builds without the MFC tools)
static bool launcherEditorIsForge = false;
// End of Code Modification - Forge Editor

bool Com_LauncherStartsEditor( void ) {
	return launcherStartsEditor;
}

// Code Modification - Forge Editor
bool Com_LauncherStartsForge( void ) {
	return launcherStartsEditor && launcherEditorIsForge;
}
// End of Code Modification - Forge Editor
// End of Code Modification - Launcher Editor

#if defined( IMGUI_DISABLE ) || defined( ID_DEDICATED )

bool Com_RunStartupLauncher( bool commandLineSelectsGame ) {
	// no ImGui (or no window at all): keep the original startup path
	return true;
}

#else // ImGui available

#include "sys/sys_sdl.h"
#include "sys/sys_imgui.h"
#include "renderer/qgl.h"

#include "../libs/imgui/backends/imgui_impl_opengl2.h"
#if SDL_VERSION_ATLEAST(3, 0, 0)
  #include "../libs/imgui/backends/imgui_impl_sdl3.h"
  #define ImGui_ImplSDLx_InitForOpenGL ImGui_ImplSDL3_InitForOpenGL
  #define ImGui_ImplSDLx_Shutdown ImGui_ImplSDL3_Shutdown
  #define ImGui_ImplSDLx_NewFrame ImGui_ImplSDL3_NewFrame
  #define ImGui_ImplSDLx_ProcessEvent ImGui_ImplSDL3_ProcessEvent
#else
  #include "../libs/imgui/backends/imgui_impl_sdl2.h"
  #define ImGui_ImplSDLx_InitForOpenGL ImGui_ImplSDL2_InitForOpenGL
  #define ImGui_ImplSDLx_Shutdown ImGui_ImplSDL2_Shutdown
  #define ImGui_ImplSDLx_NewFrame ImGui_ImplSDL2_NewFrame
  #define ImGui_ImplSDLx_ProcessEvent ImGui_ImplSDL2_ProcessEvent
#endif

namespace D3 { namespace ImGuiHooks {
	// sys_imgui.cpp: adds the font the dhewm3 menus use to the current ImGui context
	extern void AddDhewm3Font();
}}

namespace {

/*
===============================================================================

	Data model and detection

===============================================================================
*/

struct launcherGame_t {
	idStr	root;		// installation folder (becomes fs_basepath)
	idStr	gameDir;	// BASE_GAMEDIR or "d3xp"
	idStr	title;
};

struct launcherMod_t {
	idStr	path;		// absolute path of the mod folder or the .pk4 file
	idStr	root;		// folder the mod was found in
	idStr	dirName;	// folder name (what fs_game would be), or the pk4 file name
	idStr	title;
	bool	isPk4;
	bool	hasGameCode;	// a game library for it exists, so it must be fs_game
	bool	needsD3XP;
	bool	caseWarning;	// uppercase folder name on a case sensitive OS: the file system lowercases it
	bool	enabled;
};

// Code Modification - Launcher Graphics
/*
===============================================================================

	Graphics options

	Each effect gets one on/off switch and at most one slider. The slider drives
	several of the effect's cvars at once with values that work well together, so
	players don't have to know every tuning cvar. Everything else keeps its default
	(or whatever the player set in the console/config).

===============================================================================
*/

enum gfxEffect_t {
	GFX_SHADOWMAPS,
	// Code Modification - Launcher Rendering Effects: rows for the effects of PRs 10, 18
	GFX_SHADOWATLAS,
	// End of Code Modification - Launcher Rendering Effects
	GFX_INDIRECT,
	GFX_NORMALSHADOWS,
	// Code Modification - Launcher Rendering Effects
	GFX_RTSHADOWS,
	GFX_RTGI,
	GFX_RTREFLECTIONS,
	// End of Code Modification - Launcher Rendering Effects
	GFX_HDR,
	GFX_BLOOM,
	GFX_GODRAYS,
	GFX_SSR,
	GFX_DOF,
	GFX_MOTIONBLUR,
	GFX_MOTIONBLURQUALITY,	// Code Modification - Motion Blur Quality: only counts for r_postProcess while motion blur is on
	// Code Modification - idTech6 Effects: must stay between GFX_HDR and GFX_CINEMATIC (they turn r_postProcess on)
	GFX_SSAO,
	GFX_ENVPROBES,
	GFX_DOWNSCALEBLUR,
	GFX_DISTORTION,
	GFX_TAA,
	GFX_SCENELUMINANCE,
	// End of Code Modification - idTech6 Effects
	GFX_SSS,	// Code Modification - Subsurface Scattering: inside GFX_HDR..GFX_CINEMATIC, needs r_postProcess
	GFX_A2C,
	GFX_SHARPEN,
	GFX_CINEMATIC,
	// Code Modification - Launcher Rendering Effects: outside GFX_HDR..GFX_CINEMATIC, they don't need r_postProcess
	GFX_MESHDECALS,
	GFX_VIRTUALTEXTURE,
	GFX_GPUPARTICLES,
	GFX_PARTICLELIGHTING,
	// End of Code Modification - Launcher Rendering Effects
	GFX_WATER,
	GFX_CLOTH,
	GFX_PROCANIM,
	GFX_JOBS,
	GFX_DYNRES,			// Code Modification - Dynamic Resolution: outside GFX_HDR..GFX_CINEMATIC, turns r_postProcess on itself
	GFX_GPUSKINNING,	// Code Modification - GPU Skinning
	GFX_GPUSKINNINGFULL,	// Code Modification - Launcher GPU Driven: listed right under GPU skinning, which it extends
	// Code Modification - Launcher Rendering Effects
	GFX_CLUSTERED,
	GFX_DRAWMERGE,
	GFX_BINDLESS,
	// End of Code Modification - Launcher Rendering Effects
	// Code Modification - Launcher GPU Driven: toggles of PRs 21-23
	GFX_GPUSHADOWVOLUMES,
	GFX_GPUCULLING,
	GFX_GPULIGHTCULLING,
	GFX_GPUDEFORMS,
	GFX_RTGPUREFIT,
	// End of Code Modification - Launcher GPU Driven
	GFX_COUNT
};

enum gfxSlider_t {
	GFX_SLIDER_NONE,
	GFX_SLIDER_QUALITY,		// 1..4: Low, Medium, High, Ultra
	GFX_SLIDER_STRENGTH,	// 0..1, shown in percent
	GFX_SLIDER_THREADS,		// 0 = automatic, else worker thread count
	// Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
	GFX_SLIDER_FPS,			// target frame rate
	GFX_SLIDER_SAMPLES		// 1..4: 4x, 8x, 16x, 32x
	// End of Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
};

struct gfxEffectDef_t {
	const char *	key;		// name in launcher.cfg
	const char *	label;
	const char *	section;	// a new section starts when this is set
	gfxSlider_t		slider;
	const char *	sliderLabel;
	float			defaultValue;
	const char *	help;		// what it does and what it costs
};

static const gfxEffectDef_t gfxDefs[ GFX_COUNT ] = {
	{ "shadowMaps", "Soft shadow maps", "Lighting and shadows", GFX_SLIDER_QUALITY, "Quality", 2,
		"Shadow maps with soft (filtered) edges instead of the original hard stencil shadows.\n"
		"Quality sets the shadow map resolution and filter taps. GPU cost: medium to high, more with many lights." },
	// Code Modification - Launcher Rendering Effects: the shadow map Quality slider also sizes the atlas
	{ "shadowAtlas", "Shadow atlas", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Packs the shadow maps of all lights in view into one big texture, sized per light by how much\n"
		"of the screen it covers. Near lights get sharper shadows, and clustered lighting can then shade\n"
		"shadowed lights in one pass. The shadow map Quality sets the atlas size. Video memory: 16 to 256 MB." },
	// End of Code Modification - Launcher Rendering Effects
	{ "indirect", "Indirect lighting", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f,
		"Light bouncing off walls (reflective shadow maps). Needs soft shadow maps.\n"
		"Strength sets how bright the bounced light is. GPU cost: high." },
	{ "normalMapShadows", "Bump self-shadows", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Bumps in normal maps cast small shadows on their own surface, away from the light.\n"
		"Works with or without soft shadow maps. Strength sets darkness and shadow length. GPU cost: medium." },
	// Code Modification - Launcher Rendering Effects: all three share r_rayTracing (the scene BVH is built once)
	{ "rtShadows", "Ray traced shadows", "Ray tracing (needs OpenGL 4.3)", GFX_SLIDER_QUALITY, "Quality", 2,
		"Shadows traced against the real scene geometry, with soft edges that widen with distance\n"
		"from the caster. Replaces stencil shadows and shadow maps for shadowed lights.\n"
		"Quality sets the rays per pixel. GPU cost: high, CPU cost: medium (scene update)." },
	{ "rtGI", "Ray traced bounce light", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Global illumination: light bounces off walls and glowing surfaces into the rest of the room,\n"
		"from probes around the camera. Strength sets how bright the bounced light is. GPU cost: high." },
	{ "rtReflections", "Ray traced reflections", NULL, GFX_SLIDER_QUALITY, "Quality", 2,
		"Reflections on shiny surfaces that also show what is off screen or hidden.\n"
		"Quality sets the ray length and how many surfaces reflect. GPU cost: high." },
	// End of Code Modification - Launcher Rendering Effects
	{ "hdr", "HDR rendering", "Post-processing", GFX_SLIDER_STRENGTH, "Brightness", 0.5f,
		"Renders with high dynamic range and tonemaps the result (ACES).\n"
		"Brightness sets the exposure. GPU cost: low, uses more video memory." },
	{ "bloom", "Bloom", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Bright lights bleed a soft glow into their surroundings. GPU cost: low." },
	{ "godRays", "God rays", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Light shafts from the brightest visible light. GPU cost: low to medium." },
	{ "ssr", "Screen space reflections", NULL, GFX_SLIDER_QUALITY, "Quality", 2,
		"Reflections on every surface whose specular map makes it shiny, from what is on screen.\n"
		"Quality sets the ray length, the number of steps and how many surfaces reflect. GPU cost: medium to high." },
	{ "dof", "Depth of field", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f,
		"Blurs what is far from the focus point (the screen center). GPU cost: medium." },
	{ "motionBlur", "Motion blur", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f,
		"Blurs the image when the camera turns or moves fast. GPU cost: low to medium." },
	// Code Modification - Motion Blur Quality
	{ "motionBlurQuality", "Motion blur samples", NULL, GFX_SLIDER_SAMPLES, "Samples", 4,
		"Takes a fixed number of samples along the motion like Doom 3 BFG (up to 32x), with dithering\n"
		"so long blurs look smooth instead of banded. Off uses the count the Strength slider picks.\n"
		"GPU cost: grows with the samples; 32x costs about two to three times the default motion blur pass." },
	// End of Code Modification - Motion Blur Quality
	// Code Modification - idTech6 Effects
	{ "ssao", "Ambient occlusion (SSAO)", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Darkens creases, corners and contact areas from the depth buffer.\n"
		"Strength sets how dark the occlusion gets. GPU cost: medium (half resolution)." },
	{ "envProbes", "Cubemap reflections", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Static cubemap reflections on shiny surfaces, used where screen space reflections find nothing.\n"
		"Each map needs its probes baked once: open the console in the map and run bakeEnvProbes.\n"
		"Strength sets the reflection brightness. GPU cost: low." },
	{ "downscaleBlur", "Glossy blur", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.7f,
		"Downscaled and blurred copies of the scene: duller surfaces get blurrier reflections and\n"
		"far out of focus areas get a smoother depth of field. Only used with reflections or depth of field. GPU cost: low." },
	{ "distortion", "HDR heat haze", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Heat haze and refraction effects distort the full HDR image instead of a clamped copy,\n"
		"so bright lights behind them keep their glow. Strength scales the distortion. GPU cost: very low." },
	{ "taa", "Temporal anti-aliasing", NULL, GFX_SLIDER_STRENGTH, "Smoothness", 0.5f,
		"Removes jagged and shimmering edges by blending jittered frames over time.\n"
		"Smoothness: higher is steadier but can ghost on fast motion. GPU cost: low." },
	{ "sceneLuminance", "Eye adaptation metering", NULL, GFX_SLIDER_STRENGTH, "Speed", 0.5f,
		"The exposure adapts to the scene brightness, weighted to the screen center so lamps and\n"
		"dark corners don't swing it. Needs HDR rendering. Speed sets how fast the eye adapts. GPU cost: very low." },
	// End of Code Modification - idTech6 Effects
	// Code Modification - Subsurface Scattering: not part of any preset until it has been checked in game
	{ "subsurface", "Skin subsurface scattering", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Light bleeds softly into skin (faces, hands, flesh), with red reaching furthest, instead of\n"
		"the hard plastic look. Clothes and armor stay sharp. Strength sets how much light scatters.\n"
		"GPU cost: low (only skin pixels do work)." },
	// End of Code Modification - Subsurface Scattering
	{ "alphaToCoverage", "Smooth grates and fences", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Alpha to coverage: antialiases see-through surfaces like grates and fences.\n"
		"Only has an effect with antialiasing (MSAA) enabled in the game's options. GPU cost: very low." },
	{ "sharpen", "Sharpen", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f,
		"Sharpens the final image, useful at high resolutions or with blur effects. GPU cost: very low." },
	{ "cinematic", "Cinematic look", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f,
		"Vignette, film grain and a little chromatic aberration. GPU cost: very low." },
	// Code Modification - Launcher Rendering Effects
	{ "meshDecals", "Mesh decals", "Surfaces and particles", GFX_SLIDER_NONE, NULL, 0,
		"Decals (blood, burns, dirt) blend into the surface below and are lit with it, bumps and\n"
		"shine included, instead of being drawn on top once per light. GPU cost: low." },
	{ "virtualTexture", "Virtual texturing", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Streams only the visible parts of very large textures (MegaTexture). Only mods and maps\n"
		"made for it use it; everything else looks the same. Video memory: about 100 MB while on." },
	{ "gpuParticles", "GPU particles", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Moves smoke, sparks and other particle effects on the graphics card instead of the CPU.\n"
		"Saves CPU time in heavy fights. GPU cost: very low." },
	{ "particleLighting", "Lit particles", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f,
		"Smoke, dust and steam are lit by the lights around them instead of glowing at full brightness.\n"
		"Strength sets how dark unlit particles get and how strongly lights show on them. GPU cost: low." },
	// End of Code Modification - Launcher Rendering Effects
	{ "water", "Interactive water", "Simulation", GFX_SLIDER_NONE, NULL, 0,
		"Shallow water simulation for liquid surfaces: ripples and waves from the player and objects.\n"
		"CPU cost: low, only where a map has simulated liquids." },
	{ "cloth", "Cloth", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Simulated cloth (banners, flags) where a map or mod places it. CPU cost: low." },
	{ "procAnim", "Procedural animation", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Monsters flinch from hits and turn their head and upper body towards their target,\n"
		"on top of their normal animations. Single player only. CPU cost: very low." },
	{ "jobs", "Multithreading", "Performance", GFX_SLIDER_THREADS, "Threads", 0,
		"Spreads work (e.g. character skinning) over several CPU cores. Usually faster on modern CPUs." },
	// Code Modification - Dynamic Resolution
	{ "dynamicResolution", "Dynamic resolution", NULL, GFX_SLIDER_FPS, "Target FPS", 60,
		"Like Doom 3 BFG: when the graphics card can't keep the target frame rate, the 3D view is rendered\n"
		"at a lower resolution (down to half per axis) and scaled up; the HUD and menus stay sharp.\n"
		"Only helps when the graphics card is the bottleneck. Turns the post-processing path on. GPU cost: very low." },
	// End of Code Modification - Dynamic Resolution
	// Code Modification - GPU Skinning: not part of any preset until it has been checked in game.
	{ "gpuSkinning", "GPU skinning", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Animates characters on the graphics card instead of the CPU (needs OpenGL 3.0).\n"
		"Saves CPU time in fights with many monsters; shading on bent joints can differ slightly. GPU cost: low." },
	// End of Code Modification - GPU Skinning
	// Code Modification - Launcher GPU Driven: listed right under GPU skinning, which it extends
	{ "gpuSkinningFull", "Full GPU skinning", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Only shown with GPU skinning on: the CPU stops skinning character positions every frame and only\n"
		"does it when something asks for them (hit traces, blood splats, ray tracing). Saves more CPU time." },
	// End of Code Modification - Launcher GPU Driven
	// Code Modification - Launcher Rendering Effects
	{ "clusteredForward", "Clustered lighting", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Shades walls and floors once with all their lights instead of once per light. Faster in rooms\n"
		"with many lights; with the shadow atlas it covers shadow mapped lights too.\n"
		"Surfaces it shades don't use a mod's own interaction shader. CPU and GPU cost: lower than the original." },
	{ "drawMerge", "Merged draw calls", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Draws many surfaces with one call in the depth pass, which lowers the CPU load of\n"
		"detailed scenes. With bindless textures, grates and fences are merged too." },
	{ "bindless", "Bindless textures", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Lets the graphics card pick textures itself (needs GL_ARB_bindless_texture, most\n"
		"NVIDIA and AMD drivers). Used by merged draw calls." },
	// End of Code Modification - Launcher Rendering Effects
	// Code Modification - Launcher GPU Driven: not part of any preset until checked in game
	{ "gpuShadowVolumes", "GPU shadow volumes", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Builds the stencil shadows of animated characters on the graphics card (needs OpenGL 3.2).\n"
		"Only used by the original stencil shadows, not by shadow maps or ray traced shadows. GPU cost: low." },
	{ "gpuCulling", "GPU culling", NULL, GFX_SLIDER_NONE, NULL, 0,
		"The graphics card skips surfaces that are off screen or hidden behind walls (needs OpenGL 4.3).\n"
		"Works best together with merged draw calls. Lowers the GPU load in detailed scenes." },
	{ "gpuLightCulling", "GPU light culling", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Finds the triangles each light touches on the graphics card instead of the CPU\n"
		"(needs OpenGL 4.3). Saves CPU time in rooms with many lights and detailed models." },
	{ "gpuDeforms", "GPU deforms", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Computes sprites, flares, tubes and other animated surface effects on the graphics card\n"
		"(needs OpenGL 4.3). Saves CPU time where maps use many of them." },
	{ "rtGpuRefit", "GPU ray tracing updates", NULL, GFX_SLIDER_NONE, NULL, 0,
		"Only shown with a ray traced effect on: updates the ray tracing data of animated models\n"
		"on the graphics card instead of the CPU. Saves CPU time with many monsters." },
	// End of Code Modification - Launcher GPU Driven
};

struct launcherGfx_t {
	bool	on;
	float	value;
};

enum gfxPreset_t {
	GFX_PRESET_ORIGINAL,
	GFX_PRESET_LOW,
	GFX_PRESET_MEDIUM,
	GFX_PRESET_HIGH,
	GFX_PRESET_ULTRA,
	GFX_PRESET_COUNT
};

static const char *gfxPresetNames[ GFX_PRESET_COUNT ] = { "Original", "Low", "Medium", "High", "Ultra" };
static const char *gfxQualityNames[ 4 ] = { "Low", "Medium", "High", "Ultra" };
// End of Code Modification - Launcher Graphics

struct launcherState_t {
	idList<launcherGame_t>	games;
	idList<launcherMod_t>	mods;		// enabled mods first, in load order
	idStrList				searchPaths;	// user-added folders
	bool					showAtStartup;
	int						selectedGame;
	idStr					wantedGameRoot;	// from launcher.cfg, used to restore the selection
	idStr					wantedGameDir;
	idStrList				wantedMods;
	bool					basePathFromCommandLine;
	idStr					status;
	char					newPath[ MAX_OSPATH ];
	// Code Modification - Launcher Graphics
	bool					gfxApply;				// false = leave the graphics cvars alone (original behaviour)
	launcherGfx_t			gfx[ GFX_COUNT ];
	// End of Code Modification - Launcher Graphics
	// Code Modification - Forge Editor: builds with the id tools can still open Radiant (their original
	// Editor button); this remembers the choice. Builds without them only have Forge.
	bool					editorClassic;
	// End of Code Modification - Forge Editor
};

static void NormalizePath( idStr &path ) {
	path.BackSlashesToSlashes();
	while ( path.Length() > 1 && path[ path.Length() - 1 ] == '/' ) {
		path.CapLength( path.Length() - 1 );
	}
}

static bool SamePath( const idStr &a, const idStr &b ) {
	idStr na = a, nb = b;
	NormalizePath( na );
	NormalizePath( nb );
#ifdef _WIN32
	return na.Icmp( nb ) == 0;
#else
	return na.Cmp( nb ) == 0;
#endif
}

static idStr JoinPath( const idStr &a, const char *b ) {
	idStr ret = a;
	NormalizePath( ret );
	if ( ret.Length() && ret[ ret.Length() - 1 ] != '/' ) {
		ret += "/";
	}
	ret += b;
	return ret;
}

static bool FileExists( const idStr &path ) {
	FILE *f = fopen( path.c_str(), "rb" );
	if ( f ) {
		fclose( f );
		return true;
	}
	return false;
}

static void ListDirs( const idStr &path, idStrList &out ) {
	out.Clear();
	if ( Sys_ListFiles( path.c_str(), "/", out ) < 0 ) {
		out.Clear();
		return;
	}
	out.Remove( "." );
	out.Remove( ".." );
}

static void ListPk4s( const idStr &path, idStrList &out ) {
	out.Clear();
	if ( Sys_ListFiles( path.c_str(), ".pk4", out ) < 0 ) {
		out.Clear();
	}
}

static void AddUniquePath( idStrList &list, const idStr &path ) {
	if ( path.Length() == 0 ) {
		return;
	}
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( SamePath( list[i], path ) ) {
			return;
		}
	}
	idStr p = path;
	NormalizePath( p );
	list.Append( p );
}

// Reads the "path" entries of Steam's libraryfolders.vdf, so games installed in
// secondary Steam libraries are found too.
static void AddSteamLibraries( const idStr &steamRoot, idStrList &libraries ) {
	AddUniquePath( libraries, steamRoot );

	idStr vdf = JoinPath( steamRoot, "steamapps/libraryfolders.vdf" );
	FILE *f = fopen( vdf.c_str(), "rb" );
	if ( !f ) {
		return;
	}
	char line[ 1024 ];
	while ( fgets( line, sizeof( line ), f ) ) {
		const char *key = strstr( line, "\"path\"" );
		if ( !key ) {
			continue;
		}
		const char *start = strchr( key + 6, '"' );
		if ( !start ) {
			continue;
		}
		start++;
		idStr value;
		for ( const char *c = start; *c && *c != '"'; c++ ) {
			if ( c[0] == '\\' && c[1] == '\\' ) {
				c++; // vdf escapes backslashes
			}
			value.Append( *c );
		}
		AddUniquePath( libraries, value );
	}
	fclose( f );
}

// Default install locations of the store versions of Doom 3. Only folders that exist are scanned.
static void AddStoreInstallPaths( idStrList &roots ) {
	idStrList steamRoots;
#ifdef _WIN32
	const char *pf86 = getenv( "ProgramFiles(x86)" );
	const char *pf = getenv( "ProgramFiles" );
	if ( pf86 ) {
		steamRoots.Append( JoinPath( pf86, "Steam" ) );
		roots.Append( JoinPath( pf86, "GOG Galaxy/Games/Doom 3" ) );
		roots.Append( JoinPath( pf86, "GOG.com/Doom 3" ) );
	}
	if ( pf ) {
		steamRoots.Append( JoinPath( pf, "Steam" ) );
	}
	roots.Append( "C:/GOG Games/Doom 3" );
	// Code Modification - Launcher Loose Mods: GOG lets players pick any drive and often a folder
	// like "D:/GOGGames"; check the usual GOG folder names on every drive letter
	for ( char drive = 'C'; drive <= 'Z'; drive++ ) {
		static const char *gogDirs[] = { "GOG Games/Doom 3", "GOGGames/Doom 3", "GOG Galaxy/Games/Doom 3", "Games/Doom 3" };
		for ( int i = 0; i < (int)( sizeof( gogDirs ) / sizeof( gogDirs[0] ) ); i++ ) {
			roots.Append( va( "%c:/%s", drive, gogDirs[i] ) );
		}
	}
	// End of Code Modification - Launcher Loose Mods
#elif defined( MACOS_X )
	const char *home = getenv( "HOME" );
	if ( home ) {
		steamRoots.Append( JoinPath( home, "Library/Application Support/Steam" ) );
	}
#else
	const char *home = getenv( "HOME" );
	if ( home ) {
		steamRoots.Append( JoinPath( home, ".steam/steam" ) );
		steamRoots.Append( JoinPath( home, ".local/share/Steam" ) );
		steamRoots.Append( JoinPath( home, ".var/app/com.valvesoftware.Steam/.local/share/Steam" ) );
	}
#endif
	idStrList libraries;
	for ( int i = 0; i < steamRoots.Num(); i++ ) {
		AddSteamLibraries( steamRoots[i], libraries );
	}
	for ( int i = 0; i < libraries.Num(); i++ ) {
		roots.Append( JoinPath( libraries[i], "steamapps/common/Doom 3" ) );
	}
}

// Same places LoadGameDLLbyName() looks in, so "has game code" matches what will really be loaded.
static bool GameLibraryExists( const char *modDir ) {
	char dll[ MAX_OSPATH ];
	sys->DLL_GetFileName( modDir, dll, sizeof( dll ) );

	const char *dllPath = cvarSystem->GetCVarString( "fs_gameDllPath" );
	if ( dllPath && dllPath[0] && FileExists( JoinPath( dllPath, dll ) ) ) {
		return true;
	}

	idStr exe;
	if ( Sys_GetPath( PATH_EXE, exe ) ) {
		exe.BackSlashesToSlashes();
		exe.StripFilename();
		if ( FileExists( JoinPath( exe, dll ) ) ) {
			return true;
		}
#if defined( _WIN32 )
		if ( FileExists( JoinPath( JoinPath( exe, "lib" ), dll ) ) ) {
			return true;
		}
#elif defined( MACOS_X )
		idStr bundle;
		if ( Sys_GetPath( PATH_EXE, bundle ) && FileExists( JoinPath( JoinPath( bundle, "Contents/MacOS/base" ), dll ) ) ) {
			return true;
		}
#endif
	}
#if !defined( _WIN32 ) && !defined( MACOS_X ) && !defined( __AROS__ )
	if ( FileExists( JoinPath( BUILD_LIBDIR, dll ) ) ) {
		return true;
	}
#endif
	return false;
}

// Code Modification - Launcher Loose Mods: names of mods whose folder may lack a description.txt
// (the remaster tools write one, but a hand copied install may not have it)
static const char *KnownModTitle( const idStr &dirName ) {
	if ( dirName.Icmp( "d3remaster" ) == 0 ) {
		return "Doom 3 Remastered";
	}
	return NULL;
}
// End of Code Modification - Launcher Loose Mods

static idStr ReadModTitle( const idStr &modPath, const idStr &fallback ) {
	idStr title = fallback;
	// Code Modification - Launcher Loose Mods
	const char *known = KnownModTitle( fallback );
	if ( known ) {
		title = known;
	}
	// End of Code Modification - Launcher Loose Mods
	FILE *f = fopen( JoinPath( modPath, "description.txt" ).c_str(), "rb" );
	if ( f ) {
		char line[ 256 ];
		if ( fgets( line, sizeof( line ), f ) ) {
			idStr desc = line;
			desc.StripTrailingWhitespace();
			desc.StripLeading( ' ' );
			if ( desc.Length() ) {
				title = desc;
			}
		}
		fclose( f );
	}
	return title;
}

static bool IsReservedDir( const idStr &dir ) {
	return dir.Icmp( BASE_GAMEDIR ) == 0 || dir.Icmp( "d3xp" ) == 0 || dir.Icmp( "demo" ) == 0
		|| dir.Icmp( "pb" ) == 0 || dir.Icmp( "addons" ) == 0;
}

// Code Modification - Launcher Loose Mods
// The file system reads loose files in a game folder just like files inside pk4s, so a mod can ship
// without any pk4 (e.g. the d3remaster folder: only textures/, materials/ and cfg files). A folder
// counts as a mod when it has a pk4, a description.txt or game code, or when it holds Doom 3 asset
// folders or an autoexec.cfg. Requiring those markers keeps unrelated folders of a store install
// (redistributables, manuals, support files) out of the list.
static bool LooksLikeLooseMod( const idStr &dirPath, const idStr &dirName ) {
	if ( FileExists( JoinPath( dirPath, "description.txt" ) ) || FileExists( JoinPath( dirPath, "autoexec.cfg" ) )
		|| GameLibraryExists( dirName ) ) {
		return true;
	}
	static const char *assetDirs[] = {
		"textures", "materials", "models", "maps", "def", "script", "guis", "sound", "sounds",
		"particles", "skins", "env", "fonts", "newfonts", "video", "lights", "dds", "af", "strings"
	};
	idStrList subDirs;
	ListDirs( dirPath, subDirs );
	for ( int i = 0; i < subDirs.Num(); i++ ) {
		for ( int j = 0; j < (int)( sizeof( assetDirs ) / sizeof( assetDirs[0] ) ); j++ ) {
			if ( subDirs[i].Icmp( assetDirs[j] ) == 0 ) {
				return true;
			}
		}
	}
	return false;
}
// End of Code Modification - Launcher Loose Mods

static void AddMod( launcherState_t &st, const idStr &root, const idStr &path, const idStr &dirName, bool isPk4 ) {
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( SamePath( st.mods[i].path, path ) ) {
			return;
		}
	}
	launcherMod_t mod;
	mod.root = root;
	mod.path = path;
	mod.dirName = dirName;
	mod.isPk4 = isPk4;
	mod.enabled = false;
	mod.caseWarning = false;
	if ( isPk4 ) {
		mod.title = dirName;
		mod.hasGameCode = false;
		mod.needsD3XP = false;
	} else {
		mod.title = ReadModTitle( path, dirName );
		mod.hasGameCode = GameLibraryExists( dirName );
		mod.needsD3XP = Com_ModNeedsD3XP( dirName );
#ifndef _WIN32
		// BuildOSPath() lowercases game folder names on case sensitive systems (fs_caseSensitiveOS)
		mod.caseWarning = cvarSystem->GetCVarBool( "fs_caseSensitiveOS" ) && dirName.HasUpper();
#endif
	}
	st.mods.Append( mod );
}

static void ScanRoot( launcherState_t &st, const idStr &root, bool lookForGames ) {
	idStrList dirs, pk4s;
	ListDirs( root, dirs );
	if ( dirs.Num() == 0 ) {
		return;
	}

	if ( lookForGames ) {
		bool hasDoom3 = false;
		for ( int i = 0; i < dirs.Num(); i++ ) {
			if ( dirs[i].Icmp( BASE_GAMEDIR ) == 0 && FileExists( JoinPath( JoinPath( root, dirs[i] ), "pak000.pk4" ) ) ) {
				hasDoom3 = true;
			}
		}
		if ( hasDoom3 ) {
			launcherGame_t game;
			game.root = root;
			game.gameDir = BASE_GAMEDIR;
			game.title = "Doom 3";
			bool dup = false;
			for ( int i = 0; i < st.games.Num(); i++ ) {
				dup |= SamePath( st.games[i].root, root ) && st.games[i].gameDir.Icmp( BASE_GAMEDIR ) == 0;
			}
			if ( !dup ) {
				st.games.Append( game );
			}
			for ( int i = 0; i < dirs.Num(); i++ ) {
				if ( dirs[i].Icmp( "d3xp" ) == 0 && FileExists( JoinPath( JoinPath( root, dirs[i] ), "pak000.pk4" ) ) ) {
					game.gameDir = "d3xp";
					game.title = "Doom 3: Resurrection of Evil";
					st.games.Append( game );
				}
			}
		}
	}

	// mod folders: anything (but the games themselves) that holds pk4 files or loose mod files
	for ( int i = 0; i < dirs.Num(); i++ ) {
		idStr dirPath = JoinPath( root, dirs[i] );
		if ( dirs[i].Icmp( "addons" ) == 0 ) {
			// drop-in folder for single pk4 mods
			ListPk4s( dirPath, pk4s );
			for ( int j = 0; j < pk4s.Num(); j++ ) {
				AddMod( st, root, JoinPath( dirPath, pk4s[j] ), pk4s[j], true );
			}
			continue;
		}
		if ( IsReservedDir( dirs[i] ) || dirs[i][0] == '.' ) {
			continue;
		}
		ListPk4s( dirPath, pk4s );
		// Code Modification - Launcher Loose Mods: also accept mods made of loose files only
		if ( pk4s.Num() || LooksLikeLooseMod( dirPath, dirs[i] ) ) {
		// End of Code Modification - Launcher Loose Mods
			AddMod( st, root, dirPath, dirs[i], false );
		}
	}

	// pk4 files lying directly in a user-added mod folder
	if ( !lookForGames ) {
		// Code Modification - Launcher Loose Mods: the added folder may itself be a loose file mod
		// (e.g. the player added ".../Doom 3/d3remaster" instead of ".../Doom 3")
		idStr parent = root;
		parent.StripFilename();
		idStr name = root;
		name.StripPath();
		if ( parent.Length() && name.Length() && !IsReservedDir( name ) && LooksLikeLooseMod( root, name ) ) {
			AddMod( st, parent, root, name, false );
		}
		// End of Code Modification - Launcher Loose Mods
		ListPk4s( root, pk4s );
		for ( int j = 0; j < pk4s.Num(); j++ ) {
			AddMod( st, root, JoinPath( root, pk4s[j] ), pk4s[j], true );
		}
	}
}

static idStr SettingsFile() {
	idStr path;
	if ( !Sys_GetPath( PATH_CONFIG, path ) ) {
		return idStr();
	}
	return JoinPath( path, "launcher.cfg" );
}

static void LoadSettings( launcherState_t &st ) {
	st.showAtStartup = true;
	// Code Modification - Forge Editor: Radiant stays the default where it exists (original path)
#ifdef ID_ALLOW_TOOLS
	st.editorClassic = true;
#else
	st.editorClassic = false;
#endif
	// End of Code Modification - Forge Editor
	idStr file = SettingsFile();
	FILE *f = file.Length() ? fopen( file.c_str(), "rb" ) : NULL;
	if ( !f ) {
		return;
	}
	char line[ MAX_OSPATH + 64 ];
	while ( fgets( line, sizeof( line ), f ) ) {
		idStr l = line;
		l.StripTrailingWhitespace();
		if ( l.Length() == 0 || l[0] == '/' ) {
			continue;
		}
		int space = l.Find( ' ' );
		if ( space < 0 ) {
			continue;
		}
		idStr key = l.Left( space );
		idStr value = l.Right( l.Length() - space - 1 );
		if ( key == "showAtStartup" ) {
			st.showAtStartup = atoi( value.c_str() ) != 0;
		// Code Modification - Forge Editor
		} else if ( key == "editorClassic" ) {
#ifdef ID_ALLOW_TOOLS
			st.editorClassic = atoi( value.c_str() ) != 0;
#endif
		// End of Code Modification - Forge Editor
		} else if ( key == "gameDir" ) {
			st.wantedGameDir = value;
		} else if ( key == "gameRoot" ) {
			st.wantedGameRoot = value;
		} else if ( key == "mod" ) {
			st.wantedMods.Append( value );
		} else if ( key == "searchPath" ) {
			AddUniquePath( st.searchPaths, value );
		// Code Modification - Launcher Graphics
		} else if ( key == "gfxApply" ) {
			st.gfxApply = atoi( value.c_str() ) != 0;
		} else if ( key == "gfx" ) {
			// gfx <key> <on> <value>
			char name[64];
			int on = 0;
			float v = 0.0f;
			if ( sscanf( value.c_str(), "%63s %d %f", name, &on, &v ) == 3 ) {
				for ( int i = 0; i < GFX_COUNT; i++ ) {
					if ( idStr::Icmp( name, gfxDefs[i].key ) == 0 ) {
						st.gfx[i].on = on != 0;
						st.gfx[i].value = v;
					}
				}
			}
		// End of Code Modification - Launcher Graphics
		}
	}
	fclose( f );
}

static void SaveSettings( const launcherState_t &st ) {
	idStr file = SettingsFile();
	if ( file.Length() == 0 ) {
		return;
	}
	idStr dir = file;
	dir.StripFilename();
	Sys_Mkdir( dir.c_str() );
	FILE *f = fopen( file.c_str(), "wb" );
	if ( !f ) {
		common->Warning( "Launcher: couldn't write %s", file.c_str() );
		return;
	}
	fprintf( f, "// dhewm3 startup launcher settings, written by the launcher\n" );
	fprintf( f, "showAtStartup %d\n", st.showAtStartup ? 1 : 0 );
	fprintf( f, "editorClassic %d\n", st.editorClassic ? 1 : 0 ); // Code Modification - Forge Editor
	if ( st.selectedGame >= 0 && st.selectedGame < st.games.Num() ) {
		fprintf( f, "gameRoot %s\n", st.games[ st.selectedGame ].root.c_str() );
		fprintf( f, "gameDir %s\n", st.games[ st.selectedGame ].gameDir.c_str() );
	}
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( st.mods[i].enabled ) {
			fprintf( f, "mod %s\n", st.mods[i].path.c_str() );
		}
	}
	for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
		fprintf( f, "searchPath %s\n", st.searchPaths[i].c_str() );
	}
	// Code Modification - Launcher Graphics
	fprintf( f, "gfxApply %d\n", st.gfxApply ? 1 : 0 );
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		fprintf( f, "gfx %s %d %g\n", gfxDefs[i].key, st.gfx[i].on ? 1 : 0, st.gfx[i].value );
	}
	// End of Code Modification - Launcher Graphics
	fclose( f );
}

// Keeps enabled mods at the top, in their load order.
static void SortMods( launcherState_t &st ) {
	idList<launcherMod_t> sorted;
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( st.mods[i].enabled == ( pass == 0 ) ) {
				sorted.Append( st.mods[i] );
			}
		}
	}
	st.mods = sorted;
}

static void Rescan( launcherState_t &st ) {
	// remember the current choice so a rescan doesn't lose it
	if ( st.selectedGame >= 0 && st.selectedGame < st.games.Num() ) {
		st.wantedGameRoot = st.games[ st.selectedGame ].root;
		st.wantedGameDir = st.games[ st.selectedGame ].gameDir;
	}
	if ( st.mods.Num() ) {
		st.wantedMods.Clear();
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( st.mods[i].enabled ) {
				st.wantedMods.Append( st.mods[i].path );
			}
		}
	}

	st.games.Clear();
	st.mods.Clear();

	idStrList gameRoots;
	idStr path;
	const char *cmdBase = cvarSystem->GetCVarString( "fs_basepath" );
	if ( st.basePathFromCommandLine ) {
		// fs_basepath was forced on the command line and the file system would re-apply it anyway
		AddUniquePath( gameRoots, cmdBase );
	} else {
		if ( Sys_GetPath( PATH_BASE, path ) ) {
			AddUniquePath( gameRoots, path );
		}
		if ( Sys_GetPath( PATH_EXE, path ) ) {
			path.BackSlashesToSlashes();
			path.StripFilename();
			AddUniquePath( gameRoots, path );
		}
		if ( Sys_GetPath( PATH_SAVE, path ) ) {
			AddUniquePath( gameRoots, path );
		}
		for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
			AddUniquePath( gameRoots, st.searchPaths[i] );
		}
		idStrList storeRoots;
		AddStoreInstallPaths( storeRoots );
		for ( int i = 0; i < storeRoots.Num(); i++ ) {
			AddUniquePath( gameRoots, storeRoots[i] );
		}
	}

	for ( int i = 0; i < gameRoots.Num(); i++ ) {
		ScanRoot( st, gameRoots[i], true );
	}

	// mods can also live in the user's save/config folders and in user-added mod folders
	idStrList modRoots;
	if ( Sys_GetPath( PATH_SAVE, path ) ) {
		AddUniquePath( modRoots, path );
	}
	if ( Sys_GetPath( PATH_CONFIG, path ) ) {
		AddUniquePath( modRoots, path );
	}
	for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
		AddUniquePath( modRoots, st.searchPaths[i] );
	}
	for ( int i = 0; i < modRoots.Num(); i++ ) {
		ScanRoot( st, modRoots[i], false );
	}

	// restore the selection
	st.selectedGame = st.games.Num() ? 0 : -1;
	for ( int i = 0; i < st.games.Num(); i++ ) {
		if ( SamePath( st.games[i].root, st.wantedGameRoot ) && st.games[i].gameDir.Icmp( st.wantedGameDir ) == 0 ) {
			st.selectedGame = i;
			break;
		}
	}
	idList<launcherMod_t> ordered;
	for ( int w = 0; w < st.wantedMods.Num(); w++ ) {
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( !st.mods[i].enabled && SamePath( st.mods[i].path, st.wantedMods[w] ) ) {
				st.mods[i].enabled = true;
				ordered.Append( st.mods[i] );
			}
		}
	}
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( !st.mods[i].enabled ) {
			ordered.Append( st.mods[i] );
		}
	}
	st.mods = ordered;
}

static bool SelectedIsRoE( const launcherState_t &st ) {
	return st.selectedGame >= 0 && st.games[ st.selectedGame ].gameDir.Icmp( "d3xp" ) == 0;
}

// Mods that can't run on the selected game are hidden instead of shown disabled.
static bool ModVisible( const launcherState_t &st, const launcherMod_t &mod ) {
	return !mod.needsD3XP || SelectedIsRoE( st );
}

/*
===============================================================================

	Applying the selection

===============================================================================
*/

static void ApplySelection( launcherState_t &st ) {
	const launcherGame_t &game = st.games[ st.selectedGame ];
	bool roe = SelectedIsRoE( st );

	if ( !st.basePathFromCommandLine ) {
		cvarSystem->SetCVarString( "fs_basepath", game.root );
	}

	// the (single) mod with its own game code becomes fs_game, everything else is layered via fs_addons
	const launcherMod_t *gameMod = NULL;
	idStr addons;
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		const launcherMod_t &mod = st.mods[i];
		if ( !mod.enabled || !ModVisible( st, mod ) ) {
			continue;
		}
		if ( mod.hasGameCode && gameMod == NULL ) {
			gameMod = &mod;
			continue;
		}
		if ( addons.Length() ) {
			addons += ";";
		}
		addons += mod.path;
	}

	if ( gameMod ) {
		cvarSystem->SetCVarString( "fs_game", gameMod->dirName );
		cvarSystem->SetCVarString( "fs_game_base", roe ? "d3xp" : "" );

		// fs_game is only searched for in fs_basepath, fs_savepath and fs_configpath. If the mod was found
		// somewhere else, mount its folder explicitly (below all other add-ons, so they still override it).
		idStr savePath, configPath;
		Sys_GetPath( PATH_SAVE, savePath );
		Sys_GetPath( PATH_CONFIG, configPath );
		if ( !SamePath( gameMod->root, game.root ) && !SamePath( gameMod->root, savePath ) && !SamePath( gameMod->root, configPath ) ) {
			idStr withGameMod = gameMod->path;
			if ( addons.Length() ) {
				withGameMod += ";";
				withGameMod += addons;
			}
			addons = withGameMod;
		}
	} else {
		cvarSystem->SetCVarString( "fs_game", roe ? "d3xp" : "" );
		cvarSystem->SetCVarString( "fs_game_base", "" );
	}
	cvarSystem->SetCVarString( "fs_addons", addons );

	common->Printf( "Launcher: fs_basepath \"%s\" fs_game \"%s\" fs_game_base \"%s\" fs_addons \"%s\"\n",
		cvarSystem->GetCVarString( "fs_basepath" ), cvarSystem->GetCVarString( "fs_game" ),
		cvarSystem->GetCVarString( "fs_game_base" ), cvarSystem->GetCVarString( "fs_addons" ) );
}

/*
===============================================================================

	User interface

===============================================================================
*/

enum launcherResult_t {
	LAUNCHER_RUNNING,
	LAUNCHER_PLAY,
	LAUNCHER_EDITOR,	// Code Modification - Launcher Editor: like Play, then open the level editor
	LAUNCHER_QUIT
};

static void AddSearchPath( launcherState_t &st, const char *path ) {
	idStr p = path;
	p.StripTrailingWhitespace();
	p.StripLeading( ' ' );
	if ( p.Length() == 0 ) {
		return;
	}
	NormalizePath( p );
	idStr ext;
	p.ExtractFileExtension( ext );
	if ( ext.Icmp( "pk4" ) == 0 ) {
		// a dropped pk4: its folder becomes a mod folder
		p.StripFilename();
	}
	idStrList probe;
	if ( Sys_ListFiles( p.c_str(), "/", probe ) < 0 ) {
		st.status = va( "Folder not found: %s", p.c_str() );
		return;
	}
	AddUniquePath( st.searchPaths, p );
	Rescan( st );
	st.status = va( "Added search folder %s", p.c_str() );
}

// Code Modification - Launcher Graphics
static void GfxSetDefaults( launcherState_t &st ) {
	st.gfxApply = false;
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		st.gfx[i].on = false;
		st.gfx[i].value = gfxDefs[i].defaultValue;
	}
}

// Presets are a starting point; taste effects (DoF, motion blur, cinematic look) stay off in all of them.
static void GfxApplyPreset( launcherState_t &st, gfxPreset_t preset ) {
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		st.gfx[i].on = false;
		st.gfx[i].value = gfxDefs[i].defaultValue;
	}
	if ( preset == GFX_PRESET_ORIGINAL ) {
		return;
	}
	const int q = (int)preset; // Low = 1 ... Ultra = 4

	st.gfx[ GFX_JOBS ].on = true;
	st.gfx[ GFX_WATER ].on = true;
	st.gfx[ GFX_CLOTH ].on = true;
	st.gfx[ GFX_SHADOWMAPS ].on = true;
	st.gfx[ GFX_SHADOWMAPS ].value = q;
	st.gfx[ GFX_BLOOM ].on = true;
	st.gfx[ GFX_BLOOM ].value = 0.4f;
	if ( preset >= GFX_PRESET_MEDIUM ) {
		st.gfx[ GFX_HDR ].on = true;
		st.gfx[ GFX_BLOOM ].value = 0.5f;
		st.gfx[ GFX_GODRAYS ].on = true;
		st.gfx[ GFX_GODRAYS ].value = 0.4f;
		st.gfx[ GFX_PROCANIM ].on = true;
	}
	if ( preset >= GFX_PRESET_HIGH ) {
		st.gfx[ GFX_INDIRECT ].on = true;
		st.gfx[ GFX_INDIRECT ].value = ( preset == GFX_PRESET_ULTRA ) ? 0.5f : 0.4f;
		st.gfx[ GFX_SSR ].on = true;
		st.gfx[ GFX_SSR ].value = q - 1;
		st.gfx[ GFX_A2C ].on = true;
		st.gfx[ GFX_GODRAYS ].value = 0.5f;
		st.gfx[ GFX_SHARPEN ].on = true;
		st.gfx[ GFX_SHARPEN ].value = 0.3f;
		st.gfx[ GFX_NORMALSHADOWS ].on = true;
		// Code Modification - idTech6 Effects
		st.gfx[ GFX_SSAO ].on = true;
		st.gfx[ GFX_DOWNSCALEBLUR ].on = true;
		st.gfx[ GFX_DISTORTION ].on = true;
		if ( preset == GFX_PRESET_ULTRA ) {
			st.gfx[ GFX_TAA ].on = true;
			st.gfx[ GFX_SCENELUMINANCE ].on = true;
		}
		// End of Code Modification - idTech6 Effects
	}
}

static float GfxLerp( float a, float b, float t ) {
	return a + ( b - a ) * t;
}

static int GfxLevel( const launcherGfx_t &g ) {
	int level = (int)( g.value + 0.5f );
	return level < 1 ? 1 : ( level > 4 ? 4 : level );
}

// Code Modification - Dynamic Resolution: the frame rates the Target FPS slider offers
static const int gfxFpsSteps[] = { 30, 45, 60, 75, 90, 120, 144, 165, 240 };
static const int GFX_FPS_STEPS = sizeof( gfxFpsSteps ) / sizeof( gfxFpsSteps[0] );

static int GfxFps( const launcherGfx_t &g ) {
	int fps = (int)( g.value + 0.5f );
	return fps < 20 ? 20 : ( fps > 360 ? 360 : fps );
}
// End of Code Modification - Dynamic Resolution

// Translates the switches and sliders into cvar values. Effects that are off are set to off
// explicitly, so the launcher's view is what the game uses.
static void GfxBuildCvars( const launcherState_t &st, idStrList &names, idStrList &values ) {
	names.Clear();
	values.Clear();
	#define GFX_SET( name, value ) { names.Append( name ); values.Append( value ); }

	const launcherGfx_t *g = st.gfx;

	// --- shadows / indirect light ---
	GFX_SET( "r_shadowMapping", g[ GFX_SHADOWMAPS ].on ? "1" : "0" );
	if ( g[ GFX_SHADOWMAPS ].on ) {
		static const char *sizes[4] = { "512", "1024", "2048", "4096" };
		static const char *samples[4] = { "4", "8", "16", "16" };
		static const char *softness[4] = { "1.5", "2", "2.5", "3" };
		const int l = GfxLevel( g[ GFX_SHADOWMAPS ] ) - 1;
		GFX_SET( "r_shadowMapSize", sizes[l] );
		GFX_SET( "r_shadowMapSamples", samples[l] );
		GFX_SET( "r_shadowMapSoftness", softness[l] );
	}
	// Code Modification - Launcher Rendering Effects: the atlas only exists on top of shadow maps;
	// its size follows the shadow quality so a High preset doesn't suddenly cost 256 MB
	const bool atlas = g[ GFX_SHADOWATLAS ].on && g[ GFX_SHADOWMAPS ].on;
	GFX_SET( "r_shadowMapAtlas", atlas ? "1" : "0" );
	if ( atlas ) {
		static const char *atlasSizes[4] = { "2048", "4096", "4096", "8192" };
		static const char *atlasTiles[4] = { "1024", "1024", "2048", "4096" };
		const int l = GfxLevel( g[ GFX_SHADOWMAPS ] ) - 1;
		GFX_SET( "r_shadowAtlasSize", atlasSizes[l] );
		GFX_SET( "r_shadowAtlasMaxTile", atlasTiles[l] );
	}
	// End of Code Modification - Launcher Rendering Effects
	// indirect lighting is computed from the shadow maps, so it can't be on without them
	const bool indirect = g[ GFX_INDIRECT ].on && g[ GFX_SHADOWMAPS ].on;
	GFX_SET( "r_indirectLighting", indirect ? "1" : "0" );
	if ( indirect ) {
		GFX_SET( "r_indirectScale", va( "%.2f", GfxLerp( 0.25f, 1.5f, g[ GFX_INDIRECT ].value ) ) );
	}

	GFX_SET( "r_normalMapShadows", g[ GFX_NORMALSHADOWS ].on ? "1" : "0" );
	if ( g[ GFX_NORMALSHADOWS ].on ) {
		const float t = g[ GFX_NORMALSHADOWS ].value;
		GFX_SET( "r_normalMapShadowStrength", va( "%.2f", GfxLerp( 0.4f, 1.0f, t ) ) );
		GFX_SET( "r_normalMapShadowLength", va( "%.0f", GfxLerp( 12.0f, 48.0f, t ) ) );
		GFX_SET( "r_normalMapShadowHeight", va( "%.2f", GfxLerp( 0.75f, 1.5f, t ) ) );
	}

	// Code Modification - Launcher Rendering Effects
	// --- ray tracing: r_rayTracing builds the scene, so it is on only while one of its effects is ---
	const bool rayTracing = g[ GFX_RTSHADOWS ].on || g[ GFX_RTGI ].on || g[ GFX_RTREFLECTIONS ].on;
	GFX_SET( "r_rayTracing", rayTracing ? "1" : "0" );
	GFX_SET( "r_rtShadows", g[ GFX_RTSHADOWS ].on ? "1" : "0" );
	if ( g[ GFX_RTSHADOWS ].on ) {
		static const char *rtSamples[4] = { "1", "2", "4", "8" };
		GFX_SET( "r_rtShadowSamples", rtSamples[ GfxLevel( g[ GFX_RTSHADOWS ] ) - 1 ] );
	}
	GFX_SET( "r_rtGI", g[ GFX_RTGI ].on ? "1" : "0" );
	if ( g[ GFX_RTGI ].on ) {
		const float t = g[ GFX_RTGI ].value;
		GFX_SET( "r_rtgiScale", va( "%.2f", GfxLerp( 0.4f, 1.6f, t ) ) );
		// more than one bounce only pays off once the first bounce is clearly visible
		GFX_SET( "r_rtgiBounce", va( "%.2f", GfxLerp( 0.5f, 1.0f, t ) ) );
	}
	GFX_SET( "r_rtReflections", g[ GFX_RTREFLECTIONS ].on ? "1" : "0" );
	if ( g[ GFX_RTREFLECTIONS ].on ) {
		static const char *rtDist[4] = { "1024", "2048", "3072", "4096" };
		static const char *rtThreshold[4] = { "0.25", "0.15", "0.1", "0.07" };
		const int l = GfxLevel( g[ GFX_RTREFLECTIONS ] ) - 1;
		GFX_SET( "r_rtReflectionDistance", rtDist[l] );
		GFX_SET( "r_rtReflectionThreshold", rtThreshold[l] );
	}
	// End of Code Modification - Launcher Rendering Effects

	// --- post-processing ---
	const bool hdr = g[ GFX_HDR ].on;
	GFX_SET( "r_hdr", hdr ? "1" : "0" );
	if ( hdr ) {
		// 0.5 .. 2.0, 50% = 1.0 (neutral)
		GFX_SET( "r_hdrExposure", va( "%.2f", 0.5f * idMath::Pow( 4.0f, g[ GFX_HDR ].value ) ) );
	}
	GFX_SET( "r_bloom", g[ GFX_BLOOM ].on ? "1" : "0" );
	if ( g[ GFX_BLOOM ].on ) {
		GFX_SET( "r_bloomIntensity", va( "%.2f", GfxLerp( 0.05f, 0.6f, g[ GFX_BLOOM ].value ) ) );
		// in HDR, only things brighter than white should glow
		GFX_SET( "r_bloomThreshold", hdr ? "1.0" : "0.8" );
	}
	GFX_SET( "r_godRays", g[ GFX_GODRAYS ].on ? "1" : "0" );
	if ( g[ GFX_GODRAYS ].on ) {
		GFX_SET( "r_godRaysIntensity", va( "%.2f", GfxLerp( 0.1f, 1.2f, g[ GFX_GODRAYS ].value ) ) );
	}
	GFX_SET( "r_ssr", g[ GFX_SSR ].on ? "1" : "0" );
	if ( g[ GFX_SSR ].on ) {
		static const char *steps[4] = { "16", "24", "32", "48" };
		static const char *dist[4] = { "512", "768", "1024", "1536" };
		const int l = GfxLevel( g[ GFX_SSR ] ) - 1;
		GFX_SET( "r_ssrSteps", steps[l] );
		GFX_SET( "r_ssrMaxDistance", dist[l] );
		// reflectivity comes from the materials' specular maps: higher quality lets duller
		// surfaces reflect too and makes shiny ones reflect a bit more (Medium = cvar defaults)
		static const char *specScale[4] = { "0.75", "1.0", "1.15", "1.3" };
		static const char *specThreshold[4] = { "0.2", "0.1", "0.07", "0.05" };
		GFX_SET( "r_ssrSpecularScale", specScale[l] );
		GFX_SET( "r_ssrSpecularThreshold", specThreshold[l] );
	}
	GFX_SET( "r_dof", g[ GFX_DOF ].on ? "1" : "0" );
	if ( g[ GFX_DOF ].on ) {
		GFX_SET( "r_dofMaxBlur", va( "%.1f", GfxLerp( 2.0f, 12.0f, g[ GFX_DOF ].value ) ) );
	}
	GFX_SET( "r_motionBlur", g[ GFX_MOTIONBLUR ].on ? "1" : "0" );
	if ( g[ GFX_MOTIONBLUR ].on ) {
		const float t = g[ GFX_MOTIONBLUR ].value;
		GFX_SET( "r_motionBlurScale", va( "%.2f", GfxLerp( 0.15f, 1.0f, t ) ) );
		// longer blur needs more samples to not look banded
		GFX_SET( "r_motionBlurSamples", va( "%d", 8 + (int)( 16.0f * t ) ) );
	}
	// Code Modification - Motion Blur Quality: 4x .. 32x = r_motionBlurQuality 2 .. 5 (log2 of the
	// samples, as Doom 3 BFG's r_motionBlur); 0 keeps the Strength slider's sample count
	const bool mbQuality = g[ GFX_MOTIONBLUR ].on && g[ GFX_MOTIONBLURQUALITY ].on;
	GFX_SET( "r_motionBlurQuality", mbQuality ? va( "%d", GfxLevel( g[ GFX_MOTIONBLURQUALITY ] ) + 1 ) : "0" );
	// End of Code Modification - Motion Blur Quality
	// Code Modification - idTech6 Effects
	GFX_SET( "r_ssao", g[ GFX_SSAO ].on ? "1" : "0" );
	if ( g[ GFX_SSAO ].on ) {
		GFX_SET( "r_ssaoIntensity", va( "%.2f", GfxLerp( 0.4f, 1.6f, g[ GFX_SSAO ].value ) ) );
	}
	GFX_SET( "r_envProbes", g[ GFX_ENVPROBES ].on ? "1" : "0" );
	if ( g[ GFX_ENVPROBES ].on ) {
		GFX_SET( "r_envProbeIntensity", va( "%.2f", GfxLerp( 0.2f, 1.0f, g[ GFX_ENVPROBES ].value ) ) );
	}
	GFX_SET( "r_downscaleBlur", g[ GFX_DOWNSCALEBLUR ].on ? "1" : "0" );
	if ( g[ GFX_DOWNSCALEBLUR ].on ) {
		GFX_SET( "r_downscaleBlurStrength", va( "%.2f", GfxLerp( 0.25f, 1.0f, g[ GFX_DOWNSCALEBLUR ].value ) ) );
	}
	GFX_SET( "r_distortion", g[ GFX_DISTORTION ].on ? "1" : "0" );
	if ( g[ GFX_DISTORTION ].on ) {
		GFX_SET( "r_distortionScale", va( "%.2f", GfxLerp( 0.5f, 1.5f, g[ GFX_DISTORTION ].value ) ) );
	}
	GFX_SET( "r_taa", g[ GFX_TAA ].on ? "1" : "0" );
	if ( g[ GFX_TAA ].on ) {
		GFX_SET( "r_taaFeedback", va( "%.3f", GfxLerp( 0.8f, 0.95f, g[ GFX_TAA ].value ) ) );
	}
	// eye adaptation reads the HDR scene, so it is only switched on together with HDR rendering
	const bool sceneLum = g[ GFX_SCENELUMINANCE ].on && hdr;
	GFX_SET( "r_hdrAutoExposure", sceneLum ? "1" : "0" );
	GFX_SET( "r_sceneLuminance", sceneLum ? "1" : "0" );
	if ( sceneLum ) {
		GFX_SET( "r_hdrAutoExposureSpeed", va( "%.2f", GfxLerp( 0.5f, 3.0f, g[ GFX_SCENELUMINANCE ].value ) ) );
	}
	// End of Code Modification - idTech6 Effects
	// Code Modification - Subsurface Scattering
	GFX_SET( "r_sss", g[ GFX_SSS ].on ? "1" : "0" );
	if ( g[ GFX_SSS ].on ) {
		GFX_SET( "r_sssStrength", va( "%.2f", GfxLerp( 0.4f, 1.4f, g[ GFX_SSS ].value ) ) );
	}
	// End of Code Modification - Subsurface Scattering
	GFX_SET( "r_alphaToCoverage", g[ GFX_A2C ].on ? "1" : "0" );
	GFX_SET( "r_postSharpen", g[ GFX_SHARPEN ].on ? va( "%.2f", GfxLerp( 0.1f, 1.0f, g[ GFX_SHARPEN ].value ) ) : "0" );
	if ( g[ GFX_CINEMATIC ].on ) {
		const float t = g[ GFX_CINEMATIC ].value;
		GFX_SET( "r_postVignette", va( "%.2f", GfxLerp( 0.1f, 0.6f, t ) ) );
		GFX_SET( "r_postFilmGrain", va( "%.3f", GfxLerp( 0.01f, 0.08f, t ) ) );
		GFX_SET( "r_postChromaticAberration", va( "%.2f", GfxLerp( 0.0f, 0.5f, t ) ) );
	} else {
		GFX_SET( "r_postVignette", "0" );
		GFX_SET( "r_postFilmGrain", "0" );
		GFX_SET( "r_postChromaticAberration", "0" );
	}
	// the post-processing chain only runs (and allocates its targets) when an effect needs it;
	// alpha to coverage also needs it because it works on the post-processing (MSAA) target
	bool post = false;
	for ( int i = GFX_HDR; i <= GFX_CINEMATIC; i++ ) {
		// Code Modification - Motion Blur Quality: the sample count alone is no effect
		if ( i == GFX_MOTIONBLURQUALITY ) {
			continue;
		}
		// End of Code Modification - Motion Blur Quality
		post |= g[i].on;
	}
	// Code Modification - Dynamic Resolution: the scaled view is stretched by the post-processing path
	post |= g[ GFX_DYNRES ].on;
	GFX_SET( "r_dynamicResolution", g[ GFX_DYNRES ].on ? "1" : "0" );
	if ( g[ GFX_DYNRES ].on ) {
		GFX_SET( "r_dynamicResolutionTargetFPS", va( "%d", GfxFps( g[ GFX_DYNRES ] ) ) );
	}
	// End of Code Modification - Dynamic Resolution
	GFX_SET( "r_postProcess", post ? "1" : "0" );

	// Code Modification - Launcher Rendering Effects
	// --- surfaces and particles ---
	GFX_SET( "r_meshDecals", g[ GFX_MESHDECALS ].on ? "1" : "0" );
	GFX_SET( "r_virtualTexture", g[ GFX_VIRTUALTEXTURE ].on ? "1" : "0" );
	GFX_SET( "r_gpuParticles", g[ GFX_GPUPARTICLES ].on ? "1" : "0" );
	GFX_SET( "r_particleLighting", g[ GFX_PARTICLELIGHTING ].on ? "1" : "0" );
	if ( g[ GFX_PARTICLELIGHTING ].on ) {
		const float t = g[ GFX_PARTICLELIGHTING ].value;
		// 50% = the cvar defaults (ambient 0.15, scale 1.0, 8 lights)
		GFX_SET( "r_particleLightingAmbient", va( "%.2f", GfxLerp( 0.3f, 0.0f, t ) ) );
		GFX_SET( "r_particleLightingScale", va( "%.2f", GfxLerp( 0.75f, 1.25f, t ) ) );
		GFX_SET( "r_particleLightingMaxLights", t < 0.25f ? "4" : "8" );
	}
	// End of Code Modification - Launcher Rendering Effects

	// --- simulation ---
	GFX_SET( "r_liquidSim", g[ GFX_WATER ].on ? "1" : "0" );
	GFX_SET( "g_cloth", g[ GFX_CLOTH ].on ? "1" : "0" );
	GFX_SET( "g_proceduralAnim", g[ GFX_PROCANIM ].on ? "1" : "0" );

	// --- performance ---
	GFX_SET( "com_jobs", g[ GFX_JOBS ].on ? "1" : "0" );
	if ( g[ GFX_JOBS ].on ) {
		GFX_SET( "com_jobThreads", va( "%d", (int)( g[ GFX_JOBS ].value + 0.5f ) ) );
	}
	GFX_SET( "r_gpuSkinning", g[ GFX_GPUSKINNING ].on ? "1" : "0" ); // Code Modification - GPU Skinning
	// Code Modification - Launcher Rendering Effects
	GFX_SET( "r_clusteredForward", g[ GFX_CLUSTERED ].on ? "1" : "0" );
	GFX_SET( "r_drawMerge", g[ GFX_DRAWMERGE ].on ? "1" : "0" );
	GFX_SET( "r_bindlessTextures", g[ GFX_BINDLESS ].on ? "1" : "0" );
	// End of Code Modification - Launcher Rendering Effects
	// Code Modification - Launcher GPU Driven: rows that extend another feature are only on with it
	GFX_SET( "r_gpuSkinningFull", ( g[ GFX_GPUSKINNINGFULL ].on && g[ GFX_GPUSKINNING ].on ) ? "1" : "0" );
	GFX_SET( "r_gpuShadowVolumes", g[ GFX_GPUSHADOWVOLUMES ].on ? "1" : "0" );
	GFX_SET( "r_gpuCulling", g[ GFX_GPUCULLING ].on ? "1" : "0" );
	GFX_SET( "r_gpuLightCulling", g[ GFX_GPULIGHTCULLING ].on ? "1" : "0" );
	GFX_SET( "r_gpuDeforms", g[ GFX_GPUDEFORMS ].on ? "1" : "0" );
	GFX_SET( "r_rtGpuRefit", ( g[ GFX_RTGPUREFIT ].on && rayTracing ) ? "1" : "0" );
	// End of Code Modification - Launcher GPU Driven
	#undef GFX_SET
}

static int GfxMaxThreads() {
#if SDL_VERSION_ATLEAST(3, 0, 0)
	int cores = SDL_GetNumLogicalCPUCores();
#else
	int cores = SDL_GetCPUCount();
#endif
	return cores > 2 ? cores - 1 : 1;
}

static void DrawGraphicsTab( launcherState_t &st ) {
	ImGui::Checkbox( "Let the launcher set the graphics options", &st.gfxApply );
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "When ticked, the options below are applied every time you start the game from here\n"
			"(on top of the saved config). When unticked, the game keeps its own settings." );
	}
	if ( !st.gfxApply ) {
		ImGui::TextWrapped( "The game uses the settings from its config, like the original game. "
			"Tick the box above to turn effects on and off here." );
		return;
	}

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( "Preset:" );
	for ( int p = 0; p < GFX_PRESET_COUNT; p++ ) {
		ImGui::SameLine();
		if ( ImGui::Button( gfxPresetNames[p] ) ) {
			GfxApplyPreset( st, (gfxPreset_t)p );
			st.status = va( "Applied the %s preset", gfxPresetNames[p] );
		}
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "(?)" );
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Original turns everything off, like the original game.\n"
			"Depth of field, motion blur and the cinematic look are a matter of taste and stay off in all presets.\n"
			"Ray tracing and the newer renderer features are not in any preset yet: turn them on yourself." ); // Code Modification - Launcher Rendering Effects
	}

	const float labelWidth = ImGui::CalcTextSize( "Screen space reflections" ).x + ImGui::GetFrameHeight() * 2.0f;
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		const gfxEffectDef_t &def = gfxDefs[i];
		launcherGfx_t &g = st.gfx[i];
		if ( def.section ) {
			ImGui::SeparatorText( def.section );
		}
		// indirect light can't work without shadow maps: hide it rather than show a dead switch
		if ( i == GFX_INDIRECT && !st.gfx[ GFX_SHADOWMAPS ].on ) {
			continue;
		}
		// Code Modification - Launcher Rendering Effects: the atlas is a way of storing shadow maps
		if ( i == GFX_SHADOWATLAS && !st.gfx[ GFX_SHADOWMAPS ].on ) {
			continue;
		}
		// End of Code Modification - Launcher Rendering Effects
		// Code Modification - Launcher GPU Driven: hide extensions of features that are off
		if ( i == GFX_GPUSKINNINGFULL && !st.gfx[ GFX_GPUSKINNING ].on ) {
			continue;
		}
		if ( i == GFX_RTGPUREFIT && !( st.gfx[ GFX_RTSHADOWS ].on || st.gfx[ GFX_RTGI ].on || st.gfx[ GFX_RTREFLECTIONS ].on ) ) {
			continue;
		}
		// End of Code Modification - Launcher GPU Driven
		// Code Modification - Motion Blur Quality: the sample count only means something with motion blur
		if ( i == GFX_MOTIONBLURQUALITY && !st.gfx[ GFX_MOTIONBLUR ].on ) {
			continue;
		}
		// End of Code Modification - Motion Blur Quality
		ImGui::PushID( i );
		ImGui::Checkbox( def.label, &g.on );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "%s", def.help );
		}
		if ( g.on && def.slider != GFX_SLIDER_NONE ) {
			ImGui::SameLine( labelWidth );
			ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x * 0.6f );
			if ( def.slider == GFX_SLIDER_QUALITY ) {
				int level = GfxLevel( g );
				if ( ImGui::SliderInt( def.sliderLabel, &level, 1, 4, gfxQualityNames[ level - 1 ], ImGuiSliderFlags_NoInput ) ) {
					g.value = level;
				}
			} else if ( def.slider == GFX_SLIDER_STRENGTH ) {
				float percent = g.value * 100.0f;
				if ( ImGui::SliderFloat( def.sliderLabel, &percent, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp ) ) {
					g.value = percent / 100.0f;
				}
			} else if ( def.slider == GFX_SLIDER_THREADS ) {
				int threads = (int)( g.value + 0.5f );
				const int maxThreads = GfxMaxThreads();
				if ( threads > maxThreads ) {
					threads = maxThreads;
				}
				if ( ImGui::SliderInt( def.sliderLabel, &threads, 0, maxThreads, threads == 0 ? "Automatic" : "%d", ImGuiSliderFlags_AlwaysClamp ) ) {
					g.value = threads;
				}
			// Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
			} else if ( def.slider == GFX_SLIDER_FPS ) {
				// snap to common refresh rates
				const int fps = GfxFps( g );
				int step = 0;
				for ( int k = 1; k < GFX_FPS_STEPS; k++ ) {
					if ( abs( gfxFpsSteps[k] - fps ) < abs( gfxFpsSteps[step] - fps ) ) {
						step = k;
					}
				}
				if ( ImGui::SliderInt( def.sliderLabel, &step, 0, GFX_FPS_STEPS - 1, va( "%d fps", gfxFpsSteps[step] ), ImGuiSliderFlags_NoInput ) ) {
					g.value = gfxFpsSteps[step];
				}
			} else if ( def.slider == GFX_SLIDER_SAMPLES ) {
				static const char *sampleNames[4] = { "4x", "8x", "16x", "32x" };
				int level = GfxLevel( g );
				if ( ImGui::SliderInt( def.sliderLabel, &level, 1, 4, sampleNames[ level - 1 ], ImGuiSliderFlags_NoInput ) ) {
					g.value = level;
				}
			// End of Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
			}
		}
		ImGui::PopID();
	}
}
// End of Code Modification - Launcher Graphics

static launcherResult_t DrawLauncher( launcherState_t &st ) {
	launcherResult_t result = LAUNCHER_RUNNING;
	ImGuiIO &io = ImGui::GetIO();

	ImGui::SetNextWindowPos( ImVec2( 0, 0 ) );
	ImGui::SetNextWindowSize( io.DisplaySize );
	ImGui::Begin( "dhewm3 launcher", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus );

	ImGui::TextUnformatted( ENGINE_VERSION );
	ImGui::Separator();

	const float footerHeight = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetStyle().ItemSpacing.y * 2.0f;
	ImGui::BeginChild( "content", ImVec2( 0, -footerHeight ) );

	// Code Modification - Launcher Graphics: Game/mod selection and graphics options on separate tabs.
	bool showGameTab = false;
	if ( ImGui::BeginTabBar( "launcherTabs" ) ) {
		if ( ImGui::BeginTabItem( "Game and mods" ) ) {
			showGameTab = true;
			ImGui::EndTabItem();
		}
		if ( ImGui::BeginTabItem( "Graphics" ) ) {
			DrawGraphicsTab( st );
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	if ( showGameTab ) {
	// End of Code Modification - Launcher Graphics

	// --- games ---
	ImGui::SeparatorText( "Game" );
	if ( st.games.Num() == 0 ) {
		ImGui::TextWrapped( "No Doom 3 installation was found. Copy the game data (base/pak000.pk4 ...) next to the engine, "
			"or add the folder of an existing installation under \"Search folders\" below (you can also drag it onto this window)." );
	} else if ( ImGui::BeginTable( "games", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp ) ) {
		ImGui::TableSetupColumn( "Game", ImGuiTableColumnFlags_WidthStretch, 1.0f );
		ImGui::TableSetupColumn( "Location", ImGuiTableColumnFlags_WidthStretch, 2.0f );
		ImGui::TableHeadersRow();
		for ( int i = 0; i < st.games.Num(); i++ ) {
			ImGui::PushID( i );
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if ( ImGui::Selectable( st.games[i].title.c_str(), st.selectedGame == i, ImGuiSelectableFlags_SpanAllColumns ) ) {
				st.selectedGame = i;
			}
			if ( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
				st.selectedGame = i;
				result = LAUNCHER_PLAY;
			}
			ImGui::TableNextColumn();
			ImGui::TextDisabled( "%s", st.games[i].root.c_str() );
			if ( ImGui::IsItemHovered() ) {
				ImGui::SetTooltip( "%s", st.games[i].root.c_str() );
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// --- mods ---
	ImGui::SeparatorText( "Mods" );
	int numVisible = 0;
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		numVisible += ModVisible( st, st.mods[i] ) ? 1 : 0;
	}
	if ( numVisible == 0 ) {
		ImGui::TextWrapped( "No mods found. Put mod folders next to the game's base folder, single .pk4 mods into an \"addons\" folder there, "
			"or add your mod folder under \"Search folders\"." );
	} else {
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
		ImGui::TextWrapped( "Ticked mods are loaded from top to bottom, later ones override earlier ones. "
			"Only one mod with its own game code can be active, it is always loaded first." );
		ImGui::PopStyleColor();
		int moveFrom = -1, moveTo = -1;
		if ( ImGui::BeginTable( "mods", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp ) ) {
			ImGui::TableSetupColumn( "Mod", ImGuiTableColumnFlags_WidthStretch, 2.0f );
			ImGui::TableSetupColumn( "Type", ImGuiTableColumnFlags_WidthStretch, 1.0f );
			ImGui::TableSetupColumn( "Location", ImGuiTableColumnFlags_WidthStretch, 2.5f );
			ImGui::TableSetupColumn( "Order", ImGuiTableColumnFlags_WidthFixed );
			ImGui::TableHeadersRow();
			for ( int i = 0; i < st.mods.Num(); i++ ) {
				launcherMod_t &mod = st.mods[i];
				if ( !ModVisible( st, mod ) ) {
					continue;
				}
				ImGui::PushID( i );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				bool enabled = mod.enabled;
				if ( ImGui::Checkbox( mod.title.c_str(), &enabled ) ) {
					mod.enabled = enabled;
					if ( enabled && mod.hasGameCode ) {
						// two game libraries can't be loaded at once: the newly ticked one wins
						for ( int j = 0; j < st.mods.Num(); j++ ) {
							if ( j != i && st.mods[j].enabled && st.mods[j].hasGameCode ) {
								st.mods[j].enabled = false;
								st.status = va( "\"%s\" was unticked: it has its own game code too", st.mods[j].title.c_str() );
							}
						}
					}
					SortMods( st );
					ImGui::PopID();
					break; // the list was reordered, draw it again next frame
				}
				if ( mod.title.Icmp( mod.dirName ) != 0 && ImGui::IsItemHovered() ) {
					ImGui::SetTooltip( "%s", mod.dirName.c_str() );
				}
				ImGui::TableNextColumn();
				idStr type = mod.isPk4 ? "Single pk4" : ( mod.hasGameCode ? "Game code + assets" : "Assets" );
				if ( mod.needsD3XP ) {
					type += ", needs RoE";
				}
				ImGui::TextUnformatted( type.c_str() );
				if ( mod.caseWarning ) {
					ImGui::SameLine();
					ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.2f, 1.0f ), "(!)" );
					if ( ImGui::IsItemHovered() ) {
						idStr lower = mod.dirName;
						lower.ToLower();
						ImGui::SetTooltip( "The folder name has uppercase letters. This engine looks for mod folders in lowercase\n"
							"on this system, so rename the folder to \"%s\" for it to load.", lower.c_str() );
					}
				}
				ImGui::TableNextColumn();
				ImGui::TextDisabled( "%s", mod.path.c_str() );
				if ( ImGui::IsItemHovered() ) {
					ImGui::SetTooltip( "%s", mod.path.c_str() );
				}
				ImGui::TableNextColumn();
				if ( mod.enabled ) {
					if ( i > 0 && ImGui::ArrowButton( "up", ImGuiDir_Up ) ) {
						moveFrom = i; moveTo = i - 1;
					}
					if ( i + 1 < st.mods.Num() && st.mods[ i + 1 ].enabled ) {
						if ( i > 0 ) {
							ImGui::SameLine();
						}
						if ( ImGui::ArrowButton( "down", ImGuiDir_Down ) ) {
							moveFrom = i; moveTo = i + 1;
						}
					}
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if ( moveFrom >= 0 ) {
			launcherMod_t tmp = st.mods[ moveFrom ];
			st.mods[ moveFrom ] = st.mods[ moveTo ];
			st.mods[ moveTo ] = tmp;
		}
	}

	// --- search folders ---
	ImGui::Spacing();
	if ( ImGui::CollapsingHeader( "Search folders", st.games.Num() == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0 ) ) {
		ImGui::TextDisabled( "Folders with other Doom 3 installations or with mods. Folders can also be dragged onto this window." );
		int removeIdx = -1;
		for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
			ImGui::PushID( i );
			if ( ImGui::SmallButton( "Remove" ) ) {
				removeIdx = i;
			}
			ImGui::SameLine();
			ImGui::TextUnformatted( st.searchPaths[i].c_str() );
			ImGui::PopID();
		}
		if ( removeIdx >= 0 ) {
			st.searchPaths.RemoveIndex( removeIdx );
			Rescan( st );
		}
		ImGui::SetNextItemWidth( -ImGui::CalcTextSize( "Add  Rescan" ).x - ImGui::GetStyle().ItemSpacing.x * 3 - ImGui::GetStyle().FramePadding.x * 4 );
		bool add = ImGui::InputTextWithHint( "##newpath", "Folder path", st.newPath, sizeof( st.newPath ), ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::SameLine();
		add |= ImGui::Button( "Add" );
		if ( add ) {
			AddSearchPath( st, st.newPath );
			st.newPath[0] = '\0';
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Rescan" ) ) {
			Rescan( st );
			st.status = "Rescanned all folders";
		}
	}
	// Code Modification - Launcher Graphics
	} // showGameTab
	// End of Code Modification - Launcher Graphics
	ImGui::EndChild();

	// --- footer ---
	ImGui::Separator();
	if ( st.status.Length() ) {
		ImGui::TextUnformatted( st.status.c_str() );
	} else if ( st.selectedGame >= 0 ) {
		int numMods = 0;
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			numMods += ( st.mods[i].enabled && ModVisible( st, st.mods[i] ) ) ? 1 : 0;
		}
		ImGui::Text( "%s with %d mod(s)", st.games[ st.selectedGame ].title.c_str(), numMods );
	} else {
		ImGui::TextUnformatted( " " );
	}
	ImGui::Checkbox( "Show this launcher at startup", &st.showAtStartup );
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Start with \"+set com_launcher 2\" to bring it back when it's hidden." );
	}
	const float buttonWidth = ImGui::CalcTextSize( "Quit" ).x * 3.0f;
	// Code Modification - Launcher Editor: opens a level editor with the selected game and mods.
	// Code Modification - Forge Editor: every build has Forge, the in-engine editor, so the button is always
	// there. Builds with the id tools (TOOLS=ON, Visual Studio + MFC) can still pick Radiant instead with a
	// right-click; Radiant stays their default so their original behaviour is unchanged.
	const float editorWidth = ImGui::CalcTextSize( "Editor" ).x + ImGui::GetStyle().FramePadding.x * 4.0f;
	ImGui::SameLine( ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - buttonWidth * 2.0f - editorWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f );
	if ( st.selectedGame >= 0 ) {
		if ( ImGui::Button( "Editor", ImVec2( editorWidth, 0 ) ) ) {
			result = LAUNCHER_EDITOR;
		}
#ifdef ID_ALLOW_TOOLS
		if ( ImGui::BeginPopupContextItem( "##editorkind" ) ) {
			if ( ImGui::RadioButton( "Forge (in-engine editor)", !st.editorClassic ) ) {
				st.editorClassic = false;
			}
			if ( ImGui::RadioButton( "Radiant (classic editor)", st.editorClassic ) ) {
				st.editorClassic = true;
			}
			ImGui::EndPopup();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( st.editorClassic
				? "Start the selected game and mods straight in the level editor (Radiant),\n"
				  "like starting with \"+editor\". The game runs in a window.\nRight-click to use Forge, the in-engine editor, instead."
				: "Start the selected game and mods in Forge, the in-engine level editor.\nRight-click to use Radiant instead." );
		}
#else
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Start the selected game and mods in Forge, the in-engine level editor\n"
				"(same as the \"forge\" console command)." );
		}
#endif
	} else {
		ImGui::Dummy( ImVec2( editorWidth, 0 ) );
	}
	ImGui::SameLine();
	// End of Code Modification - Forge Editor
	// End of Code Modification - Launcher Editor
	// without a game there is nothing to play, so the button is hidden rather than greyed out
	if ( st.selectedGame >= 0 ) {
		if ( ImGui::Button( "Play", ImVec2( buttonWidth, 0 ) ) || ( ImGui::IsKeyPressed( ImGuiKey_Enter, false ) && !ImGui::IsAnyItemActive() ) ) {
			result = LAUNCHER_PLAY;
		}
	} else {
		ImGui::Dummy( ImVec2( buttonWidth, 0 ) );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Quit", ImVec2( buttonWidth, 0 ) ) || ( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) && !ImGui::IsAnyItemActive() ) ) {
		result = LAUNCHER_QUIT;
	}

	ImGui::End();
	return result;
}

/*
===============================================================================

	Window

	A temporary SDL window with its own GL context and ImGui context. Everything is
	torn down again before the renderer creates the game window, so the regular
	startup is untouched apart from the cvars set by ApplySelection().

===============================================================================
*/

static launcherResult_t RunLauncherWindow( launcherState_t &st ) {
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 0 );
	SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, 0 );

	const int baseW = 1000, baseH = 680;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_Window *window = SDL_CreateWindow( ENGINE_VERSION " - Launcher", baseW, baseH,
		SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN );
#else
	SDL_Window *window = SDL_CreateWindow( ENGINE_VERSION " - Launcher", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		baseW, baseH, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN );
#endif
	if ( !window ) {
		common->Warning( "Launcher: couldn't create window (%s), starting without it", SDL_GetError() );
		return LAUNCHER_PLAY;
	}
	SDL_GLContext context = SDL_GL_CreateContext( window );
	if ( !context ) {
		common->Warning( "Launcher: couldn't create OpenGL context (%s), starting without it", SDL_GetError() );
		SDL_DestroyWindow( window );
		return LAUNCHER_PLAY;
	}
	SDL_GL_MakeCurrent( window, context );
	SDL_GL_SetSwapInterval( 1 );

	// ImGui's OpenGL2 backend calls the qgl function pointers, which the renderer only loads later.
	// Load them for this context; R_InitOpenGL() reloads all of them for the game window.
#define QGLPROC(name, rettype, args) q##name = (rettype(APIENTRYP)args)SDL_GL_GetProcAddress(#name);
#include "renderer/qgl_proc.h"
#undef QGLPROC

	if ( !qglClear || !qglViewport || !qglDrawElements ) {
		common->Warning( "Launcher: OpenGL functions missing, starting without it" );
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GL_DestroyContext( context );
#else
		SDL_GL_DeleteContext( context );
#endif
		SDL_DestroyWindow( window );
		return LAUNCHER_PLAY;
	}

	// a separate ImGui context, so the menus' context (created later with the game window) starts fresh
	ImGuiContext *prevCtx = ImGui::GetCurrentContext();
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGui::SetCurrentContext( ctx );
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = NULL; // nothing worth persisting, and imgui.ini belongs to the in-game menus
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	D3::ImGuiHooks::SetImGuiStyle( D3::ImGuiHooks::Style::Dhewm3 );
	D3::ImGuiHooks::AddDhewm3Font();

	// same DPI heuristic as the in-game menus: if the OS already scales the framebuffer, don't scale twice
	float scale = 1.0f;
	{
		int ww = 0, wh = 0, pw = 0, ph = 0;
		SDL_GetWindowSize( window, &ww, &wh );
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GetWindowSizeInPixels( window, &pw, &ph );
		if ( ww == pw ) {
			scale = SDL_GetWindowDisplayScale( window );
		}
#else
		SDL_GL_GetDrawableSize( window, &pw, &ph );
		if ( ww == pw ) {
			scale = ImGui_ImplSDL2_GetContentScaleForWindow( window );
		}
#endif
		if ( scale <= 0.0f || scale > 10.0f ) {
			scale = 1.0f;
		}
		scale = floorf( scale * 2.0f + 0.5f ) * 0.5f;
		if ( scale < 1.0f ) {
			scale = 1.0f;
		}
	}
	float userScale = cvarSystem->GetCVarFloat( "imgui_scale" );
	if ( userScale > 0.0f ) {
		scale = userScale;
	}
	ImGui::GetStyle().FontScaleDpi = scale;
	if ( scale != 1.0f ) {
		SDL_SetWindowSize( window, (int)( baseW * scale ), (int)( baseH * scale ) );
		SDL_SetWindowPosition( window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED );
	}

	bool backendsOk = ImGui_ImplSDLx_InitForOpenGL( window, context );
	if ( backendsOk && !ImGui_ImplOpenGL2_Init() ) {
		ImGui_ImplSDLx_Shutdown();
		backendsOk = false;
	}

	launcherResult_t result = LAUNCHER_PLAY;
	if ( backendsOk ) {
		SDL_ShowWindow( window );
		SDL_RaiseWindow( window );
		result = LAUNCHER_RUNNING;
	} else {
		common->Warning( "Launcher: couldn't initialize ImGui backends, starting without it" );
	}

	while ( result == LAUNCHER_RUNNING ) {
		SDL_Event ev;
		while ( SDL_PollEvent( &ev ) ) {
			ImGui_ImplSDLx_ProcessEvent( &ev );
#if SDL_VERSION_ATLEAST(3, 0, 0)
			if ( ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ) {
				result = LAUNCHER_QUIT;
			} else if ( ev.type == SDL_EVENT_DROP_FILE && ev.drop.data ) {
				AddSearchPath( st, ev.drop.data );
			}
#else
			if ( ev.type == SDL_QUIT || ( ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE ) ) {
				result = LAUNCHER_QUIT;
			} else if ( ev.type == SDL_DROPFILE && ev.drop.file ) {
				AddSearchPath( st, ev.drop.file );
				SDL_free( ev.drop.file );
			}
#endif
		}
		if ( result != LAUNCHER_RUNNING ) {
			break;
		}

		if ( SDL_GetWindowFlags( window ) & SDL_WINDOW_MINIMIZED ) {
			SDL_Delay( 20 );
			continue;
		}

		ImGui_ImplOpenGL2_NewFrame();
		ImGui_ImplSDLx_NewFrame();
		ImGui::NewFrame();
		result = DrawLauncher( st );
		ImGui::Render();

		int pw = 0, ph = 0;
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GetWindowSizeInPixels( window, &pw, &ph );
#else
		SDL_GL_GetDrawableSize( window, &pw, &ph );
#endif
		qglViewport( 0, 0, pw, ph );
		qglClearColor( 0.05f, 0.05f, 0.05f, 1.0f );
		qglClear( GL_COLOR_BUFFER_BIT );
		ImGui_ImplOpenGL2_RenderDrawData( ImGui::GetDrawData() );
		SDL_GL_SwapWindow( window );
	}

	if ( backendsOk ) {
		ImGui_ImplOpenGL2_Shutdown();
		ImGui_ImplSDLx_Shutdown();
	}
	ImGui::DestroyContext( ctx );
	ImGui::SetCurrentContext( prevCtx );

#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_GL_DestroyContext( context );
#else
	SDL_GL_DeleteContext( context );
#endif
	SDL_DestroyWindow( window );
	return result;
}

} // anonymous namespace

bool Com_RunStartupLauncher( bool commandLineSelectsGame ) {
	int mode = com_launcher.GetInteger();
	if ( mode == 0 ) {
		return true;
	}
	if ( commandLineSelectsGame && mode != 2 ) {
		return true;
	}
	if ( cvarSystem->GetCVarInteger( "net_serverDedicated" ) != 0 || cvarSystem->GetCVarBool( "com_skipRenderer" ) ) {
		return true;
	}

	launcherState_t *st = new launcherState_t;
	st->selectedGame = -1;
	st->newPath[0] = '\0';
	st->basePathFromCommandLine = cvarSystem->GetCVarString( "fs_basepath" )[0] != '\0';
	GfxSetDefaults( *st ); // Code Modification - Launcher Graphics
	LoadSettings( *st );
	if ( !st->showAtStartup && mode != 2 ) {
		delete st;
		return true;
	}

	Rescan( *st );
	common->Printf( "Launcher: found %d game(s) and %d mod(s)\n", st->games.Num(), st->mods.Num() );

	launcherResult_t result = RunLauncherWindow( *st );

	// Code Modification - Launcher Editor: the editor starts the same game and mods as Play
	bool play = ( result == LAUNCHER_PLAY || result == LAUNCHER_EDITOR );
	launcherStartsEditor = ( result == LAUNCHER_EDITOR );
	launcherEditorIsForge = !st->editorClassic; // Code Modification - Forge Editor
	// End of Code Modification - Launcher Editor
	if ( play && st->selectedGame >= 0 ) {
		ApplySelection( *st );
	}
	// Code Modification - Launcher Graphics: Queue the graphics cvars, they are set once the configs ran.
	if ( play && st->gfxApply ) {
		GfxBuildCvars( *st, launcherGfxNames, launcherGfxValues );
	}
	// End of Code Modification - Launcher Graphics
	SaveSettings( *st );
	delete st;
	return play;
}

#endif // IMGUI_DISABLE || ID_DEDICATED
// End of Code Modification - Game Launcher
