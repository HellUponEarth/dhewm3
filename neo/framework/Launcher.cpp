/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
The list of known mods is from dhewm3's framework/Session_menu.cpp.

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
#include "framework/GameProfile.h" // Code Modification - Game Profiles
#include "framework/OriginalDoom3.h" // Code Modification - Original Doom 3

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
// Code Modification - Studio Editor: which editor the button opens (Studio in builds without the MFC tools)
static bool launcherEditorIsStudio = false;
// End of Code Modification - Studio Editor

bool Com_LauncherStartsEditor( void ) {
	return launcherStartsEditor;
}

// Code Modification - Studio Editor
bool Com_LauncherStartsStudio( void ) {
	return launcherStartsEditor && launcherEditorIsStudio;
}
// End of Code Modification - Studio Editor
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
	int		profile;	// Code Modification - Game Profiles: gameProfile_t of this installation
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
	int		profile;	// Code Modification - Game Profiles: game the mod was found next to (Doom 3 for user folders)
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
	// Code Modification - Launcher Vulkan Renderer: rows for the Vulkan renderer's effects. The old OpenGL
	// renderer and its cvars are gone, so the old rows (shadow maps, r_postProcess chain, GPU driven GL
	// paths, ...) are replaced by these. Rows in launcher.cfg with old keys are simply ignored.
	GFX_SHADOWS,
	GFX_SSDO,
	GFX_SSAO,		// Code Modification - Vulkan Renderer SSAO
	GFX_GI,
	GFX_PATHTRACING,
	GFX_FOG,
	GFX_GODRAYS,	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_REFLECTIONS,
	GFX_SSR,
	GFX_REFLRT,
	GFX_TAA,
	GFX_EDGEAA,		// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_BLOOM,
	GFX_AUTOEXPOSURE,
	GFX_MOTIONBLUR,
	GFX_DOF,		// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_SHARPEN,
	GFX_CINEMATIC,
	GFX_SSS,
	GFX_VIRTUALTEXTURE,
	GFX_PARTICLECOLLISIONS,
	GFX_GAS,	// Code Modification - Volumetric Gas
	GFX_WATER,
	GFX_CLOTH,
	GFX_PROCANIM,
	GFX_JOBS,
	GFX_DYNRES,
	GFX_FSR,			// Code Modification - Launcher FSR
	GFX_FSRSHARPNESS,	// Code Modification - Launcher FSR
	GFX_VRCS,
	GFX_ASYNCCOMPUTE,
	GFX_PARALLELRECORDING,
	// End of Code Modification - Launcher Vulkan Renderer
	GFX_COUNT
};

enum gfxSlider_t {
	GFX_SLIDER_NONE,
	GFX_SLIDER_QUALITY,		// 1..4: Low, Medium, High, Ultra
	GFX_SLIDER_STRENGTH,	// 0..1, shown in percent
	GFX_SLIDER_THREADS,		// 0 = automatic, else worker thread count
	// Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
	GFX_SLIDER_FPS,			// target frame rate
	GFX_SLIDER_SAMPLES,		// 1..4: 4x, 8x, 16x, 32x
	GFX_SLIDER_FSR			// Code Modification - Launcher FSR: 1..4, the values of r_vkFSR
	// End of Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
};

struct gfxEffectDef_t {
	const char *	key;		// name in launcher.cfg
	const char *	label;
	const char *	section;	// a new section starts when this is set
	gfxSlider_t		slider;
	const char *	sliderLabel;
	float			defaultValue;
	bool			defaultOn;	// Code Modification - Launcher Vulkan Renderer: the renderer's own default
	const char *	help;		// what it does and what it costs
};

static const gfxEffectDef_t gfxDefs[ GFX_COUNT ] = {
	// Code Modification - Launcher Vulkan Renderer: defaults (value, on) match the r_vk* cvar defaults,
	// so the "Defaults" preset is exactly what the renderer does without a config
	// Code Modification - Vulkan Renderer Doom Look: 50% = the soft default r_vkShadowSoftness 4
	// Code Modification - Visible Penumbras: a new name in launcher.cfg, because the launcher sets this on every start and a value
	// saved for the former small lamps (the Ultra preset had 70%) would make the shadows of the larger ones dissolve completely
	{ "vkShadows2", "Ray traced shadows", "Lighting and shadows", GFX_SLIDER_STRENGTH, "Softness", 0.5f, true,
		"Shadows of every shadow casting light, traced against the scene. Turning them off removes all shadows.\n"
		"Shadows are sharp at the feet and dissolve with distance, after the size of the lamp (0% = Doom 3's hard shadows,\n"
		"more is softer but noisier before the denoiser settles). GPU cost: medium." },
	{ "vkSSDO", "Contact shadows (SSDO)", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.57f, true,
		"Small shadows in creases, corners and where objects touch, for every light (half resolution).\n"
		"Strength sets how dark they get. GPU cost: low." },
	// Code Modification - Vulkan Renderer SSAO: 100% = r_vkSSAOStrength 1
	{ "vkSSAO", "Ambient occlusion (SSAO)", NULL, GFX_SLIDER_STRENGTH, "Strength", 1.0f, true,
		"Darkens the bounce light and Doom 3's ambient lights in corners, creases and under objects\n"
		"(horizon based GTAO, half resolution). Strength sets how dark they get. GPU cost: low." },
	// End of Code Modification - Vulkan Renderer SSAO
	{ "vkGI", "Global illumination", NULL, GFX_SLIDER_QUALITY, "Quality", 2, true,
		"Ray traced bounce light: light reflects off walls and glowing surfaces into the rest of the room.\n"
		"Reflections and path tracing need it. Quality sets the gather resolution and how far around\n"
		"the camera the light probes reach. GPU cost: high." },
	{ "vkPathTracing", "Path tracing", NULL, GFX_SLIDER_QUALITY, "Quality", 2, false,
		"Only shown with global illumination on: path traces all the lighting of the view (many-light\n"
		"sampling, indirect bounces, own denoiser) instead of the separate light and GI passes.\n"
		"Quality sets the light samples and bounces. GPU cost: very high." },
	{ "vkFog", "Volumetric fog", NULL, GFX_SLIDER_QUALITY, "Quality", 2, true,
		"Light shafts and glow in the air, lit by the map's lights and the bounce light.\n"
		"Quality sets the fog grid resolution. GPU cost: medium." },
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA: 21% = r_vkGodRays 0.4
	{ "vkGodRays", "God rays", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.214f, true,
		"Crepuscular rays: the glow of the brightest lamps and the sky streams out between the things\n"
		"in front of it (screen space, up to four lights). GPU cost: low." },
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA
	{ "vkReflections", "Reflections", "Reflections", GFX_SLIDER_QUALITY, "Quality", 2, true,
		"Reflections on shiny surfaces from the screen, ray tracing and reflection probes. Needs global\n"
		"illumination (hidden without it). Quality sets the reflection resolution and the probe size. GPU cost: high." },
	{ "vkSSR", "Screen space reflections", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Reflects what is on screen first, which is cheap; the rest is ray traced. GPU cost: low." },
	{ "vkReflRT", "Ray traced reflections", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Ray traced reflections on smooth surfaces, including what is off screen. Without it smooth\n"
		"surfaces fall back to the reflection probes. GPU cost: medium to high." },
	{ "vkTAA", "Temporal anti-aliasing", "Post-processing", GFX_SLIDER_STRENGTH, "Smoothness", 0.75f, true,
		"Removes jagged and shimmering edges by blending frames over time; also upscales the view\n"
		"for dynamic resolution. Smoothness: higher is steadier but can ghost on fast motion. GPU cost: low." },
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	{ "vkEdgeAA", "Edge anti-aliasing", NULL, GFX_SLIDER_NONE, NULL, 0, false,
		"Smooths jagged edges that are left in the final image (a post-process filter, like FXAA).\n"
		"Mostly useful with temporal anti-aliasing off. GPU cost: very low." },
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA
	{ "vkBloom", "Bloom", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.25f, true,
		"Bright lights bleed a soft glow into their surroundings. GPU cost: low." },
	// Code Modification - Scarier Visuals: on by default now. New key, so a choice saved while it was off by default is ignored once
	{ "vkEyes", "Eye adaptation", NULL, GFX_SLIDER_STRENGTH, "Speed", 0.4f, true,
		"The exposure adapts to the scene brightness, like eyes getting used to the dark.\n"
		"Speed sets how fast it adapts. GPU cost: very low." },
	{ "vkMotionBlur", "Motion blur", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.29f, true,
		"Blurs what moves fast on screen (camera turns and fast objects). GPU cost: low." },
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA: 23% = r_vkDOFStrength 0.5
	{ "vkDOF", "Depth of field (bokeh)", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.231f, false,
		"Focuses on what the crosshair is on and blurs what is nearer or further away, with round\n"
		"bokeh highlights. The weapon stays sharp. Strength sets how fast the blur grows. GPU cost: low." },
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA
	{ "vkSharpen", "Sharpen", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.2f, true,
		"Contrast adaptive sharpening of the final image, useful with temporal anti-aliasing. GPU cost: very low." },
	{ "vkCinematic", "Cinematic look", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.4f, false,
		"Vignette, film grain and a little chromatic aberration. GPU cost: very low." },
	// End of Code Modification - Launcher Vulkan Renderer
	// Code Modification - Subsurface Scattering
	// Code Modification - Scarier Visuals: on by default now. New key, so a choice saved while it was off by default is ignored once
	{ "skinLight", "Skin subsurface scattering", NULL, GFX_SLIDER_STRENGTH, "Strength", 0.5f, true,
		"Light bleeds softly into skin (faces, hands, flesh), with red reaching furthest, instead of\n"
		"the hard plastic look. Clothes and armor stay sharp. Strength sets how much light scatters.\n"
		"GPU cost: low (only skin pixels do work)." },
	// End of Code Modification - Subsurface Scattering
	{ "virtualTexture", "Virtual texturing", "Surfaces and particles", GFX_SLIDER_NONE, NULL, 0, false,
		"Streams only the visible parts of very large textures (MegaTexture). Only mods and maps\n"
		"made for it use it; everything else looks the same. Video memory: about 100 MB while on." },
	// Code Modification - Launcher Vulkan Renderer
	{ "vkParticleCollisions", "Particle collisions", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Sparks, debris and smoke bounce off walls and floors (against the ray tracing world). GPU cost: low." },
	// Code Modification - Volumetric Gas
	{ "vkVolumetricParticles", "Volumetric smoke and fire", NULL, GFX_SLIDER_QUALITY, "Quality", 3, true,
		"Smoke, steam, dust and fire are simulated as live gas that flows around walls, doors and monsters, lit by\n"
		"the level's lights, with embers and heat distortion over fires. Off = Doom 3's flat sprites.\n"
		"Quality sets the most GPU time it may take per frame (1.5, 2.5, 4 or 6 ms): over that it loses detail\n"
		"by itself. It also needs up to 140 MB of video memory (200 MB at Ultra)." },
	// End of Code Modification - Volumetric Gas
	// End of Code Modification - Launcher Vulkan Renderer
	{ "water", "Interactive water", "Simulation", GFX_SLIDER_NONE, NULL, 0, false,
		"Shallow water simulation for liquid surfaces: ripples and waves from the player and objects.\n"
		"CPU cost: low, only where a map has simulated liquids." },
	{ "cloth", "Cloth", NULL, GFX_SLIDER_NONE, NULL, 0, false,
		"Simulated cloth (banners, flags) where a map or mod places it. CPU cost: low." },
	// Code Modification - Scarier Visuals: on by default now. New key, so a choice saved while it was off by default is ignored once
	{ "livingMonsters", "Living monsters", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Monsters breathe, flinch from hits and turn their head and upper body towards their target,\n"
		"on top of their normal animations. Single player only. CPU cost: very low." },
	// Code Modification - CPU Cores Default: on by default. The key was "jobs"; under the new one a choice saved while it was off by
	// default is ignored once.
	{ "cpuCores", "Multithreading", "Performance", GFX_SLIDER_THREADS, "Threads", 0, true,
		"Spreads work (posing the monsters, recording the renderer's passes) over several CPU cores and prepares\n"
		"the next frame while the graphics card is fed the last one." },
	// End of Code Modification - CPU Cores Default
	// Code Modification - Launcher Vulkan Renderer
	{ "vkDynamicResolution", "Dynamic resolution", NULL, GFX_SLIDER_FPS, "Target FPS", 60, true,
		"When the graphics card can't keep the target frame rate, the 3D view is rendered at a lower\n"
		"resolution (down to half per axis) and upscaled; the HUD and menus stay sharp. GPU cost: none." },
	// Code Modification - Launcher FSR
	{ "vkFSR", "FSR 3.1 upscaling", NULL, GFX_SLIDER_FSR, "Mode", 2, false,
		"Draws the 3D view at a lower resolution and lets AMD FSR 3.1 scale it up; works on every card.\n"
		"Quality: 67% per axis, the one to start with. Balanced: 59%. Performance: 50%, fastest and softest.\n"
		"Native: full resolution, only smoother edges, no FPS gain." },
	{ "vkFSRSharpness", "FSR sharpness", NULL, GFX_SLIDER_STRENGTH, "Sharpness", 0.3f, true,
		"Only shown with FSR on: sharpens the upscaled picture." },
	// End of Code Modification - Launcher FSR
	{ "vkVRCS", "Variable rate shading", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Shades flat, dark or fast moving areas at a lower rate. Saves GPU time with little visible change." },
	{ "vkAsyncCompute", "Async compute", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Runs lighting work on a second GPU queue so it overlaps drawing. Usually faster; turn it off\n"
		"if a driver misbehaves." },
	{ "vkParallelRecording", "Parallel command recording", NULL, GFX_SLIDER_NONE, NULL, 0, true,
		"Only shown with multithreading on: the renderer's passes are recorded on several CPU cores." },
	// End of Code Modification - Launcher Vulkan Renderer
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

static const char *gfxPresetNames[ GFX_PRESET_COUNT ] = { "Defaults", "Low", "Medium", "High", "Ultra" } /* Code Modification - Launcher Vulkan Renderer: Defaults = the renderer's own defaults */;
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
	bool					fsrChosen;				// Code Modification - Launcher FSR: false = leave what the F10 menu has set
	// End of Code Modification - Launcher Graphics
	// Code Modification - Studio Editor: builds with the id tools can still open Radiant (their original
	// Editor button); this remembers the choice. Builds without them only have Studio.
	bool					editorClassic;
	// End of Code Modification - Studio Editor
	bool					originalDoom3;	// Code Modification - Original Doom 3: ticked; only counts while a Doom 3 game is selected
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
		roots.Append( JoinPath( libraries[i], "steamapps/common/Quake 4" ) ); // Code Modification - Game Profiles
	}

	// Code Modification - Game Profiles: Store and retail default folders of the other idTech 4 games.
	// Prey has no store release today, so only the retail installer's folders are known.
#ifdef _WIN32
	if ( pf86 ) {
		roots.Append( JoinPath( pf86, "GOG Galaxy/Games/Quake 4" ) );
		roots.Append( JoinPath( pf86, "GOG.com/Quake 4" ) );
		roots.Append( JoinPath( pf86, "id Software/Quake 4" ) );
		roots.Append( JoinPath( pf86, "Prey" ) );
		roots.Append( JoinPath( pf86, "Human Head Studios/Prey" ) );
		roots.Append( JoinPath( pf86, "2K Games/Prey" ) );
	}
	if ( pf ) {
		roots.Append( JoinPath( pf, "id Software/Quake 4" ) );
		roots.Append( JoinPath( pf, "Prey" ) );
	}
	roots.Append( "C:/GOG Games/Quake 4" );
#endif
	// End of Code Modification - Game Profiles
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
		|| dir.Icmp( "q4base" ) == 0 // Code Modification - Game Profiles: Quake 4's base folder is no mod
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
		"particles", "skins", "env", "fonts", "newfonts", "video", "lights", "dds", "af", "strings",
		"effects", "guides", "lipsync", "playbacks" // Code Modification - Quake 4 Support: Quake 4 asset folders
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

static void AddMod( launcherState_t &st, const idStr &root, const idStr &path, const idStr &dirName, bool isPk4, int profile ) {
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
	mod.profile = profile; // Code Modification - Game Profiles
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

	// Code Modification - Game Profiles: Besides Doom 3 / RoE, recognize Quake 4 and Prey installations.
	// Prey's data also sits in base/pak000.pk4, so Com_IsGameInstalledAt() tells it apart by its executables.
	const gameProfile_t detected = Com_DetectGameProfile( root.c_str() );
	const int rootProfile = detected == GAMEPROFILE_NONE ? GAMEPROFILE_DOOM3 : detected;

	if ( lookForGames && detected != GAMEPROFILE_NONE ) {
		launcherGame_t game;
		game.root = root;
		game.profile = detected;
		game.gameDir = Com_GameProfileInfo( detected ).baseGameDir;
		game.title = Com_GameProfileInfo( detected ).title;
		bool dup = false;
		for ( int i = 0; i < st.games.Num(); i++ ) {
			dup |= SamePath( st.games[i].root, root ) && st.games[i].gameDir.Icmp( game.gameDir ) == 0 && st.games[i].profile == game.profile;
		}
		if ( !dup ) {
			st.games.Append( game );
		}
		if ( detected == GAMEPROFILE_DOOM3 ) {
			for ( int i = 0; i < dirs.Num(); i++ ) {
				if ( dirs[i].Icmp( "d3xp" ) == 0 && FileExists( JoinPath( JoinPath( root, dirs[i] ), "pak000.pk4" ) ) ) {
					game.gameDir = "d3xp";
					game.title = "Doom 3: Resurrection of Evil";
					st.games.Append( game );
				}
			}
		}
	}
	// End of Code Modification - Game Profiles

	// mod folders: anything (but the games themselves) that holds pk4 files or loose mod files
	for ( int i = 0; i < dirs.Num(); i++ ) {
		idStr dirPath = JoinPath( root, dirs[i] );
		if ( dirs[i].Icmp( "addons" ) == 0 ) {
			// drop-in folder for single pk4 mods
			ListPk4s( dirPath, pk4s );
			for ( int j = 0; j < pk4s.Num(); j++ ) {
				AddMod( st, root, JoinPath( dirPath, pk4s[j] ), pk4s[j], true, rootProfile );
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
			AddMod( st, root, dirPath, dirs[i], false, rootProfile );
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
			AddMod( st, parent, root, name, false, rootProfile );
		}
		// End of Code Modification - Launcher Loose Mods
		ListPk4s( root, pk4s );
		for ( int j = 0; j < pk4s.Num(); j++ ) {
			AddMod( st, root, JoinPath( root, pk4s[j] ), pk4s[j], true, rootProfile );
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
	st.originalDoom3 = false; // Code Modification - Original Doom 3
	// Code Modification - Studio Editor: Radiant stays the default where it exists (original path)
#ifdef ID_ALLOW_TOOLS
	st.editorClassic = true;
#else
	st.editorClassic = false;
#endif
	// End of Code Modification - Studio Editor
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
		// Code Modification - Studio Editor
		} else if ( key == "editorClassic" ) {
#ifdef ID_ALLOW_TOOLS
			st.editorClassic = atoi( value.c_str() ) != 0;
#endif
		// End of Code Modification - Studio Editor
		// Code Modification - Original Doom 3
		} else if ( key == "originalDoom3" ) {
			st.originalDoom3 = atoi( value.c_str() ) != 0;
		// End of Code Modification - Original Doom 3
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
						st.fsrChosen = st.fsrChosen || i == GFX_FSR;	// Code Modification - Launcher FSR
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
	fprintf( f, "editorClassic %d\n", st.editorClassic ? 1 : 0 ); // Code Modification - Studio Editor
	fprintf( f, "originalDoom3 %d\n", st.originalDoom3 ? 1 : 0 ); // Code Modification - Original Doom 3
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
		// Code Modification - Launcher FSR
		if ( !st.fsrChosen && ( i == GFX_FSR || i == GFX_FSRSHARPNESS ) ) {
			continue;
		}
		// End of Code Modification - Launcher FSR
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

// Code Modification - Original Doom 3: only offered for Doom 3 and Resurrection of Evil
static bool OriginalAvailable( const launcherState_t &st ) {
	return st.selectedGame >= 0 && st.games[ st.selectedGame ].profile == GAMEPROFILE_DOOM3;
}

static bool OriginalActive( const launcherState_t &st ) {
	return st.originalDoom3 && OriginalAvailable( st );
}
// End of Code Modification - Original Doom 3

// Mods that can't run on the selected game are hidden instead of shown disabled.
static bool ModVisible( const launcherState_t &st, const launcherMod_t &mod ) {
	// Code Modification - Game Profiles: A mod only shows up for the game it was found next to.
	const int selectedProfile = st.selectedGame >= 0 ? st.games[ st.selectedGame ].profile : GAMEPROFILE_DOOM3;
	if ( mod.profile != selectedProfile ) {
		return false;
	}
	// End of Code Modification - Game Profiles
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
	// Code Modification - Game Profiles: The chosen game decides the base folder and game library.
	cvarSystem->SetCVarString( "com_gameProfile", Com_GameProfileInfo( (gameProfile_t)game.profile ).name );

	// the (single) mod with its own game code becomes fs_game, everything else is layered via fs_addons
	const launcherMod_t *gameMod = NULL;
	idStr addons;
	// Code Modification - Original Doom 3: no mods; they stay ticked for the next normal start
	const bool original = OriginalActive( st );
	cvarSystem->SetCVarBool( "com_originalDoom3", original );
	// End of Code Modification - Original Doom 3
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		const launcherMod_t &mod = st.mods[i];
		if ( original || !mod.enabled || !ModVisible( st, mod ) ) { // Code Modification - Original Doom 3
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

	common->Printf( "Launcher: com_gameProfile \"%s\"\n", cvarSystem->GetCVarString( "com_gameProfile" ) ); // Code Modification - Game Profiles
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
	st.fsrChosen = false;	// Code Modification - Launcher FSR
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		st.gfx[i].on = gfxDefs[i].defaultOn; // Code Modification - Launcher Vulkan Renderer
		st.gfx[i].value = gfxDefs[i].defaultValue;
	}
}

// Code Modification - Launcher Vulkan Renderer
// Presets are a starting point. "Defaults" is the renderer without a config. Motion blur and the
// cinematic look are a matter of taste and stay off in Low..Ultra; path tracing is never in a preset.
static void GfxApplyPreset( launcherState_t &st, gfxPreset_t preset ) {
	const launcherGfx_t fsr = st.gfx[ GFX_FSR ], fsrSharpness = st.gfx[ GFX_FSRSHARPNESS ];	// Code Modification - Launcher FSR
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		st.gfx[i].on = gfxDefs[i].defaultOn;
		st.gfx[i].value = gfxDefs[i].defaultValue;
	}
	if ( preset == GFX_PRESET_ORIGINAL ) {
		return;
	}
	// Code Modification - Launcher FSR
	// the quality of the effects says nothing about the resolution
	st.gfx[ GFX_FSR ] = fsr;
	st.gfx[ GFX_FSRSHARPNESS ] = fsrSharpness;
	// End of Code Modification - Launcher FSR
	const int q = (int)preset; // Low = 1 ... Ultra = 4

	st.gfx[ GFX_MOTIONBLUR ].on = false;
	st.gfx[ GFX_CINEMATIC ].on = false;
	st.gfx[ GFX_JOBS ].on = true;
	st.gfx[ GFX_WATER ].on = true;
	st.gfx[ GFX_CLOTH ].on = true;
	st.gfx[ GFX_GI ].value = q;
	st.gfx[ GFX_FOG ].value = q;
	st.gfx[ GFX_REFLECTIONS ].value = q;
	if ( preset == GFX_PRESET_LOW ) {
		st.gfx[ GFX_SSDO ].on = false;
		st.gfx[ GFX_GODRAYS ].on = false;	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
		st.gfx[ GFX_FOG ].on = false;
		st.gfx[ GFX_REFLRT ].on = false;
	}
	if ( preset >= GFX_PRESET_MEDIUM ) {
		st.gfx[ GFX_PROCANIM ].on = true;
	}
	if ( preset >= GFX_PRESET_HIGH ) {
		st.gfx[ GFX_AUTOEXPOSURE ].on = true;
		st.gfx[ GFX_SSS ].on = true;
	}
}
// End of Code Modification - Launcher Vulkan Renderer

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

	// Code Modification - Launcher Vulkan Renderer: one switch and one slider per effect, mapped onto the
	// r_vk* cvars (docs/VulkanRenderer.md). Medium quality / the default slider position gives the cvar defaults.

	// --- lighting and shadows ---
	GFX_SET( "r_vkShadows", g[ GFX_SHADOWS ].on ? "1" : "0" );
	if ( g[ GFX_SHADOWS ].on ) {
		// 0 = Doom 3's hard shadows; the light radius grows quickly in the first half of the slider
		const float t = g[ GFX_SHADOWS ].value;
		GFX_SET( "r_vkShadowSoftness", va( "%.1f", 16.0f * t * t ) );
	}
	GFX_SET( "r_vkSSDO", g[ GFX_SSDO ].on ? "1" : "0" );
	if ( g[ GFX_SSDO ].on ) {
		GFX_SET( "r_vkSSDOStrength", va( "%.2f", GfxLerp( 0.3f, 1.0f, g[ GFX_SSDO ].value ) ) );
	}
	// Code Modification - Vulkan Renderer SSAO
	GFX_SET( "r_vkSSAO", g[ GFX_SSAO ].on ? "1" : "0" );
	if ( g[ GFX_SSAO ].on ) {
		GFX_SET( "r_vkSSAOStrength", va( "%.2f", GfxLerp( 0.3f, 1.0f, g[ GFX_SSAO ].value ) ) );
	}
	// End of Code Modification - Vulkan Renderer SSAO

	// reflections and path tracing are built on the GI's radiance cache, so they need it
	const bool gi = g[ GFX_GI ].on;
	GFX_SET( "r_vkGI", gi ? "1" : "0" );
	if ( gi ) {
		static const char *giRes[4] = { "4", "2", "2", "1" };
		static const char *giCascades[4] = { "3", "4", "5", "6" };
		static const char *giRays[4] = { "32", "64", "64", "64" };
		const int l = GfxLevel( g[ GFX_GI ] ) - 1;
		GFX_SET( "r_vkGIResolution", giRes[l] );
		GFX_SET( "r_vkGIProbeCascades", giCascades[l] );
		GFX_SET( "r_vkGIProbeRays", giRays[l] );
		// Code Modification - Lumen GI: the quality slider sets the screen probes' level too
		GFX_SET( "r_vkGIQuality", va( "%d", l ) );
	}
	const bool pathTracing = g[ GFX_PATHTRACING ].on && gi;
	GFX_SET( "r_vkPathTracing", pathTracing ? "1" : "0" );
	if ( pathTracing ) {
		static const char *ptCandidates[4] = { "4", "8", "16", "32" };
		static const char *ptBounces[4] = { "1", "1", "2", "2" };
		const int l = GfxLevel( g[ GFX_PATHTRACING ] ) - 1;
		GFX_SET( "r_vkPTCandidates", ptCandidates[l] );
		GFX_SET( "r_vkPTBounces", ptBounces[l] );
	}
	GFX_SET( "r_vkVolumetricFog", g[ GFX_FOG ].on ? "1" : "0" );
	if ( g[ GFX_FOG ].on ) {
		static const char *fogW[4] = { "96", "160", "240", "320" };
		static const char *fogH[4] = { "54", "90", "135", "180" };
		static const char *fogSlices[4] = { "32", "64", "96", "128" };
		const int l = GfxLevel( g[ GFX_FOG ] ) - 1;
		GFX_SET( "r_vkFogGridWidth", fogW[l] );
		GFX_SET( "r_vkFogGridHeight", fogH[l] );
		GFX_SET( "r_vkFogSlices", fogSlices[l] );
	}
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_SET( "r_vkGodRays", g[ GFX_GODRAYS ].on ? va( "%.2f", GfxLerp( 0.1f, 1.5f, g[ GFX_GODRAYS ].value ) ) : "0" );
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA

	// --- reflections ---
	const bool refl = g[ GFX_REFLECTIONS ].on && gi;
	GFX_SET( "r_vkReflections", refl ? "1" : "0" );
	if ( refl ) {
		static const char *reflRes[4] = { "4", "2", "2", "1" };
		static const char *probeSize[4] = { "32", "64", "64", "128" };
		static const char *ssrSteps[4] = { "16", "32", "48", "64" };
		const int l = GfxLevel( g[ GFX_REFLECTIONS ] ) - 1;
		GFX_SET( "r_vkReflResolution", reflRes[l] );
		GFX_SET( "r_vkReflProbeSize", probeSize[l] );
		GFX_SET( "r_vkSSRSteps", ssrSteps[l] );
	}
	GFX_SET( "r_vkSSR", ( refl && g[ GFX_SSR ].on ) ? "1" : "0" );
	GFX_SET( "r_vkReflRT", ( refl && g[ GFX_REFLRT ].on ) ? "1" : "0" );

	// --- post-processing ---
	GFX_SET( "r_vkTAA", g[ GFX_TAA ].on ? "1" : "0" );
	if ( g[ GFX_TAA ].on ) {
		// share of the new frame: smaller is smoother (75% = the 0.1 default)
		const float feedback = GfxLerp( 0.4f, 0.0f, g[ GFX_TAA ].value );
		GFX_SET( "r_vkTAAFeedback", va( "%.3f", feedback < 0.04f ? 0.04f : feedback ) );
	}
	GFX_SET( "r_vkEdgeAA", g[ GFX_EDGEAA ].on ? "1" : "0" );	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_SET( "r_vkBloom", g[ GFX_BLOOM ].on ? va( "%.2f", GfxLerp( 0.03f, 0.51f, g[ GFX_BLOOM ].value ) ) : "0" );
	GFX_SET( "r_vkAutoExposure", g[ GFX_AUTOEXPOSURE ].on ? "1" : "0" );
	if ( g[ GFX_AUTOEXPOSURE ].on ) {
		GFX_SET( "r_vkExposureSpeed", va( "%.2f", GfxLerp( 0.5f, 3.0f, g[ GFX_AUTOEXPOSURE ].value ) ) );
	}
	GFX_SET( "r_vkMotionBlur", g[ GFX_MOTIONBLUR ].on ? va( "%.2f", GfxLerp( 0.1f, 1.5f, g[ GFX_MOTIONBLUR ].value ) ) : "0" );
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_SET( "r_vkDOF", g[ GFX_DOF ].on ? "1" : "0" );
	if ( g[ GFX_DOF ].on ) {
		GFX_SET( "r_vkDOFStrength", va( "%.2f", GfxLerp( 0.2f, 1.5f, g[ GFX_DOF ].value ) ) );
	}
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA
	GFX_SET( "r_vkSharpen", g[ GFX_SHARPEN ].on ? va( "%.2f", g[ GFX_SHARPEN ].value ) : "0" );
	if ( g[ GFX_CINEMATIC ].on ) {
		const float t = g[ GFX_CINEMATIC ].value;
		GFX_SET( "r_vkVignette", va( "%.2f", GfxLerp( 0.2f, 1.0f, t ) ) );
		GFX_SET( "r_vkFilmGrain", va( "%.3f", GfxLerp( 0.03f, 0.2f, t ) ) );
		GFX_SET( "r_vkChromaticAberration", va( "%.2f", GfxLerp( 0.0f, 1.0f, t ) ) );
	} else {
		GFX_SET( "r_vkVignette", "0" );
		GFX_SET( "r_vkFilmGrain", "0" );
		GFX_SET( "r_vkChromaticAberration", "0" );
	}
	// End of Code Modification - Launcher Vulkan Renderer
	// Code Modification - Subsurface Scattering
	GFX_SET( "r_sss", g[ GFX_SSS ].on ? "1" : "0" );
	if ( g[ GFX_SSS ].on ) {
		GFX_SET( "r_sssStrength", va( "%.2f", GfxLerp( 0.4f, 1.4f, g[ GFX_SSS ].value ) ) );
	}
	// End of Code Modification - Subsurface Scattering

	// --- surfaces and particles ---
	GFX_SET( "r_virtualTexture", g[ GFX_VIRTUALTEXTURE ].on ? "1" : "0" );
	GFX_SET( "r_vkParticleCollisions", g[ GFX_PARTICLECOLLISIONS ].on ? "1" : "0" ); // Code Modification - Launcher Vulkan Renderer
	// Code Modification - Volumetric Gas
	GFX_SET( "r_vkVolumetricParticles", g[ GFX_GAS ].on ? "1" : "0" );
	if ( g[ GFX_GAS ].on ) {
		static const char *gasMs[4] = { "1.5", "2.5", "4", "6" };
		static const char *gasBlocks[4] = { "1536", "2560", "3840", "5632" };
		const int l = GfxLevel( g[ GFX_GAS ] ) - 1;
		GFX_SET( "r_vkGasBudgetMs", gasMs[l] );
		GFX_SET( "r_vkGasBlocks", gasBlocks[l] );
	}
	// End of Code Modification - Volumetric Gas

	// --- simulation ---
	GFX_SET( "r_liquidSim", g[ GFX_WATER ].on ? "1" : "0" );
	GFX_SET( "g_cloth", g[ GFX_CLOTH ].on ? "1" : "0" );
	GFX_SET( "g_livingMonsters", g[ GFX_PROCANIM ].on ? "1" : "0" );

	// --- performance ---
	GFX_SET( "com_jobs", g[ GFX_JOBS ].on ? "1" : "0" );
	// Code Modification - CPU Cores Default
	GFX_SET( "r_renderThread", g[ GFX_JOBS ].on ? "1" : "0" );
	GFX_SET( "com_coresVersion", "1" );	// the choice made here counts
	// End of Code Modification - CPU Cores Default
	if ( g[ GFX_JOBS ].on ) {
		GFX_SET( "com_jobThreads", va( "%d", (int)( g[ GFX_JOBS ].value + 0.5f ) ) );
	}
	// Code Modification - Launcher Vulkan Renderer
	GFX_SET( "r_vkDynamicResolution", g[ GFX_DYNRES ].on ? "1" : "0" );
	if ( g[ GFX_DYNRES ].on ) {
		GFX_SET( "r_vkDynResTargetMs", va( "%.2f", 1000.0f / GfxFps( g[ GFX_DYNRES ] ) ) );
	}
	// Code Modification - Launcher FSR
	if ( st.fsrChosen ) {
		GFX_SET( "r_vkFSR", g[ GFX_FSR ].on ? va( "%d", GfxLevel( g[ GFX_FSR ] ) ) : "0" );
		if ( g[ GFX_FSR ].on ) {
			GFX_SET( "r_vkFSRSharpness", g[ GFX_FSRSHARPNESS ].on ? va( "%.2f", g[ GFX_FSRSHARPNESS ].value ) : "0" );
		}
	}
	// End of Code Modification - Launcher FSR
	GFX_SET( "r_vkVRCS", g[ GFX_VRCS ].on ? "1" : "0" );
	GFX_SET( "r_vkAsyncCompute", g[ GFX_ASYNCCOMPUTE ].on ? "1" : "0" );
	// recording on worker threads needs the job system
	GFX_SET( "r_vkParallelRecording", ( g[ GFX_PARALLELRECORDING ].on && g[ GFX_JOBS ].on ) ? "1" : "0" );
	// End of Code Modification - Launcher Vulkan Renderer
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
		// Code Modification - Launcher Vulkan Renderer
		ImGui::SetTooltip( "Defaults is the renderer's own setup, as without a config.\n"
			"Motion blur and the cinematic look are a matter of taste and stay off in Low to Ultra.\n"
			"Path tracing is in no preset: turn it on yourself." );
		// End of Code Modification - Launcher Vulkan Renderer
	}

	const float labelWidth = ImGui::CalcTextSize( "Screen space reflections" ).x + ImGui::GetFrameHeight() * 2.0f;
	for ( int i = 0; i < GFX_COUNT; i++ ) {
		const gfxEffectDef_t &def = gfxDefs[i];
		launcherGfx_t &g = st.gfx[i];
		if ( def.section ) {
			ImGui::SeparatorText( def.section );
		}
		// Code Modification - Launcher Vulkan Renderer: hide rows whose base effect is off rather than show dead switches
		const bool giOn = st.gfx[ GFX_GI ].on;
		if ( ( i == GFX_PATHTRACING || i == GFX_REFLECTIONS ) && !giOn ) {
			continue;
		}
		if ( ( i == GFX_SSR || i == GFX_REFLRT ) && !( giOn && st.gfx[ GFX_REFLECTIONS ].on ) ) {
			continue;
		}
		if ( i == GFX_PARALLELRECORDING && !st.gfx[ GFX_JOBS ].on ) {
			continue;
		}
		// End of Code Modification - Launcher Vulkan Renderer
		// Code Modification - Launcher FSR
		if ( i == GFX_FSRSHARPNESS && !st.gfx[ GFX_FSR ].on ) {
			continue;
		}
		const launcherGfx_t before = g;
		// End of Code Modification - Launcher FSR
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
			// Code Modification - Launcher FSR
			} else if ( def.slider == GFX_SLIDER_FSR ) {
				static const char *modeNames[4] = { "Native", "Quality", "Balanced", "Performance" };
				int mode = GfxLevel( g );
				if ( ImGui::SliderInt( def.sliderLabel, &mode, 1, 4, modeNames[ mode - 1 ], ImGuiSliderFlags_NoInput ) ) {
					g.value = mode;
				}
			// End of Code Modification - Launcher FSR
			} else if ( def.slider == GFX_SLIDER_SAMPLES ) {
				static const char *sampleNames[4] = { "4x", "8x", "16x", "32x" };
				int level = GfxLevel( g );
				if ( ImGui::SliderInt( def.sliderLabel, &level, 1, 4, sampleNames[ level - 1 ], ImGuiSliderFlags_NoInput ) ) {
					g.value = level;
				}
			// End of Code Modification - Launcher Dynamic Resolution / Motion Blur Quality
			}
		}
		// Code Modification - Launcher FSR
		if ( i == GFX_FSR && ( before.on != g.on || before.value != g.value ) ) {
			st.fsrChosen = true;
		}
		// End of Code Modification - Launcher FSR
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
		// Code Modification - Game Profiles: Quake 4 and Prey are found too.
		ImGui::TextWrapped( "No Doom 3, Quake 4 or Prey installation was found. Copy the game data (base/pak000.pk4 ..., or q4base/ for Quake 4) next to the engine, "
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

	// Code Modification - Game Profiles: Quake 4 and Prey only run with a game library rebuilt for this
	// engine from the game's SDK on the player's own machine; nothing of it ships with the engine.
	if ( st.selectedGame >= 0 && st.games[ st.selectedGame ].profile != GAMEPROFILE_DOOM3 ) {
		const gameProfileInfo_t &info = Com_GameProfileInfo( (gameProfile_t)st.games[ st.selectedGame ].profile );
		if ( !GameLibraryExists( info.gameLibName ) ) {
			char dll[ MAX_OSPATH ];
			sys->DLL_GetFileName( info.gameLibName, dll, sizeof( dll ) );
			ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 1.0f, 0.75f, 0.3f, 1.0f ) );
			ImGui::TextWrapped( "%s needs its game library (%s) next to the engine. It is not included: build it yourself "
				"from the game's SDK for this engine.", info.title, dll );
			ImGui::PopStyleColor();
		}
	}
	// End of Code Modification - Game Profiles

	// Code Modification - Original Doom 3
	if ( OriginalAvailable( st ) ) {
		ImGui::Checkbox( "Original Doom 3", &st.originalDoom3 );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Play the game as it shipped: no mods, and none of the added gameplay and gore\n"
				"changes. Graphics stay as you set them. Your own settings and ticked mods are kept\n"
				"and come back when you turn this off." );
		}
	}
	if ( !OriginalActive( st ) ) { // the mods list has no effect in this mode, so it is hidden
	// End of Code Modification - Original Doom 3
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

	} // Code Modification - Original Doom 3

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
	// Code Modification - Original Doom 3
	} else if ( OriginalActive( st ) ) {
		ImGui::Text( "%s, original", st.games[ st.selectedGame ].title.c_str() );
	// End of Code Modification - Original Doom 3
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
	// Code Modification - Studio Editor: every build has Studio, the in-engine editor, so the button is always
	// there. Builds with the id tools (TOOLS=ON, Visual Studio + MFC) can still pick Radiant instead with a
	// right-click; Radiant stays their default so their original behaviour is unchanged.
	const float editorWidth = ImGui::CalcTextSize( "Editor" ).x + ImGui::GetStyle().FramePadding.x * 4.0f;
	ImGui::SameLine( ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - buttonWidth * 2.0f - editorWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f );
	if ( st.selectedGame >= 0 && !OriginalActive( st ) ) { // Code Modification - Original Doom 3: the editor needs loose files, which this mode ignores
		if ( ImGui::Button( "Editor", ImVec2( editorWidth, 0 ) ) ) {
			result = LAUNCHER_EDITOR;
		}
#ifdef ID_ALLOW_TOOLS
		if ( ImGui::BeginPopupContextItem( "##editorkind" ) ) {
			if ( ImGui::RadioButton( "Studio (in-engine editor)", !st.editorClassic ) ) {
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
				  "like starting with \"+editor\". The game runs in a window.\nRight-click to use Studio, the in-engine editor, instead."
				: "Start the selected game and mods in Studio, the in-engine level editor.\nRight-click to use Radiant instead." );
		}
#else
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Start the selected game and mods in Studio, the in-engine level editor\n"
				"(same as the \"studio\" console command)." );
		}
#endif
	} else {
		ImGui::Dummy( ImVec2( editorWidth, 0 ) );
	}
	ImGui::SameLine();
	// End of Code Modification - Studio Editor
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
		// Code Modification - Original Doom 3: the choice also holds while the launcher is hidden
		cvarSystem->SetCVarBool( "com_originalDoom3", st->originalDoom3 );
		delete st;
		return true;
	}

	Rescan( *st );
	common->Printf( "Launcher: found %d game(s) and %d mod(s)\n", st->games.Num(), st->mods.Num() );

	launcherResult_t result = RunLauncherWindow( *st );

	// Code Modification - Launcher Editor: the editor starts the same game and mods as Play
	bool play = ( result == LAUNCHER_PLAY || result == LAUNCHER_EDITOR );
	launcherStartsEditor = ( result == LAUNCHER_EDITOR );
	launcherEditorIsStudio = !st->editorClassic; // Code Modification - Studio Editor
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
