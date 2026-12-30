// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdlib.h>

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/math/Math.h"
#include "idlib/containers/StrList.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/GraphicsPresets.h"
#include "framework/Launcher.h"
#include "renderer/RenderStats.h"
#include "renderer/tr_local.h"	// glConfig

// Only the RTX 4060 Ti was measured, the rest is worked out from how fast the cards are next to it.
const graphicsPreset_t graphicsPresets[NUM_GRAPHICS_PRESETS] = {
	// bounce light, fog, reflections, gas, shadow rays, ray traced reflections, FSR, variable rate shading
	{ "RTX 2060", "RTX 2060 to 2070, 3050",
		1, 1, 1, 1, 1, false, 2, true },
	{ "RTX 3060", "RTX 2070 Super to 2080 Super, 3060, 3060 Ti, 4060, 5050",
		2, 2, 2, 2, 2, true,  2, true },
	{ "RTX 3070", "RTX 2080 Ti, 3070 to 3080, 4060 Ti, 5060, 5060 Ti",
		3, 2, 2, 3, 2, true,  0, true },
	{ "RTX 4070", "RTX 3080 Ti to 3090 Ti, 4070 to 4070 Ti Super, 5070",
		3, 3, 3, 3, 2, true,  0, true },
	{ "RTX 4080", "RTX 4080, 4080 Super, 5070 Ti, 5080",
		4, 4, 4, 4, 3, true,  0, true },
	{ "RTX 4090", "RTX 4090, 5090",
		4, 4, 4, 4, 4, true,  0, false }
};

// the slowest card of each preset, in percent of an RTX 4060 Ti
static const int presetSpeeds[NUM_GRAPHICS_PRESETS] = { 0, 62, 87, 125, 175, 210 };

struct cardSpeed_t {
	int				number;
	const char *	suffix;
	int				percent;	// of an RTX 4060 Ti
};

// Averages of ray traced and other games at 1080p, from https://www.tomshardware.com/reviews/gpu-hierarchy,4388.html (June 2026).
// The 20 series and the 4050 are not in there, those are estimates.
static const cardSpeed_t cardSpeeds[] = {
	{ 2050, "", 35 },
	{ 2060, "", 50 }, { 2060, "super", 58 },
	{ 2070, "", 60 }, { 2070, "super", 68 },
	{ 2080, "", 72 }, { 2080, "super", 76 }, { 2080, "ti", 90 },
	{ 3050, "", 45 }, { 3050, "ti", 45 },
	{ 3060, "", 66 }, { 3060, "ti", 76 },
	{ 3070, "", 90 }, { 3070, "ti", 97 },
	{ 3080, "", 115 }, { 3080, "ti", 134 },
	{ 3090, "", 138 }, { 3090, "ti", 149 },
	{ 4050, "", 55 },
	{ 4060, "", 75 }, { 4060, "ti", 100 },
	{ 4070, "", 128 }, { 4070, "super", 146 }, { 4070, "ti", 157 }, { 4070, "tisuper", 170 },
	{ 4080, "", 184 }, { 4080, "super", 187 },
	{ 4090, "", 220 },
	{ 5050, "", 71 },
	{ 5060, "", 92 }, { 5060, "ti", 117 },
	{ 5070, "", 151 }, { 5070, "ti", 180 },
	{ 5080, "", 195 },
	{ 5090, "", 260 }
};

static const int NEWEST_SERIES = 50;
// notebooks have the names of faster desktop cards
static const float NOTEBOOK_SPEED = 0.75f;

struct qualityCvar_t {
	graphicsQuality_t	quality;
	const char *		name;
	const char *		values[4];		// low, medium, high, ultra
};

// medium is the renderer's own default, but for the gas (high) and r_vkGIQuality
static const qualityCvar_t qualityCvars[] = {
	{ GRAPHICS_GI,			"r_vkGIResolution",		{ "4", "2", "2", "1" } },
	{ GRAPHICS_GI,			"r_vkGIProbeCascades",	{ "3", "4", "5", "6" } },
	{ GRAPHICS_GI,			"r_vkGIProbeRays",		{ "32", "64", "64", "64" } },
	{ GRAPHICS_GI,			"r_vkGIQuality",		{ "0", "1", "2", "3" } },
	{ GRAPHICS_FOG,			"r_vkFogGridWidth",		{ "96", "160", "240", "320" } },
	{ GRAPHICS_FOG,			"r_vkFogGridHeight",	{ "54", "90", "135", "180" } },
	{ GRAPHICS_FOG,			"r_vkFogSlices",		{ "32", "64", "96", "128" } },
	{ GRAPHICS_REFLECTIONS,	"r_vkReflResolution",	{ "4", "2", "2", "1" } },
	{ GRAPHICS_REFLECTIONS,	"r_vkReflProbeSize",	{ "32", "64", "64", "128" } },
	{ GRAPHICS_REFLECTIONS,	"r_vkSSRSteps",			{ "16", "32", "48", "64" } },
	{ GRAPHICS_GAS,			"r_vkGasBudgetMs",		{ "1.5", "2.5", "4", "6" } },
	{ GRAPHICS_GAS,			"r_vkGasBlocks",		{ "1536", "2560", "3840", "5632" } },
	{ GRAPHICS_SHADOWRAYS,	"r_vkShadowRays",		{ "2", "3", "4", "5" } }
};

/*
====================
FindSpeed
====================
*/
static int FindSpeed( int number, const char *suffix ) {
	for ( const cardSpeed_t &card : cardSpeeds ) {
		if ( card.number == number && idStr::Icmp( card.suffix, suffix ) == 0 ) {
			return card.percent;
		}
	}
	return 0;
}

/*
====================
SpeedOfCard

	In percent of an RTX 4060 Ti, 0 if the name isn't known.
	Names look like "NVIDIA GeForce RTX 4070 Ti SUPER" and "NVIDIA GeForce RTX 3060 Laptop GPU".  OpenGL adds
	"/PCIe/SSE2".  Workstation cards count differently ("NVIDIA RTX 4000 Ada Generation"), so GeForce has to be there.
====================
*/
static int SpeedOfCard( const char *cardName ) {
	const int start = idStr::FindText( cardName, "GeForce RTX ", false );
	if ( start < 0 ) {
		return 0;
	}
	const char *text = cardName + start + 12;
	int number = atoi( text );
	if ( number < 2000 || number > 9999 ) {
		return 0;
	}
	const bool ti = idStr::FindText( text, " Ti", false ) >= 0;
	const bool super = idStr::FindText( text, " Super", false ) >= 0;
	const bool notebook = idStr::FindText( text, "Laptop", false ) >= 0 || idStr::FindText( text, "Max-Q", false ) >= 0
		|| idStr::FindText( text, "Mobile", false ) >= 0;

	// a newer card is at least as fast as the one it follows
	if ( number / 100 > NEWEST_SERIES ) {
		number = NEWEST_SERIES * 100 + number % 100;
	}
	int percent = FindSpeed( number, ti && super ? "tisuper" : ( ti ? "ti" : ( super ? "super" : "" ) ) );
	if ( percent == 0 && ti ) {
		percent = FindSpeed( number, "ti" );
	}
	if ( percent == 0 ) {
		percent = FindSpeed( number, "" );
	}
	return notebook ? (int)( percent * NOTEBOOK_SPEED ) : percent;
}

/*
====================
GraphicsPreset_ForCard
====================
*/
int GraphicsPreset_ForCard( const char *cardName, int memoryMB ) {
	const int percent = cardName != NULL ? SpeedOfCard( cardName ) : 0;
	if ( percent == 0 ) {
		if ( memoryMB <= 0 ) {
			return -1;
		}
		// careful with cards we know nothing about: many with a lot of memory are slow at ray tracing
		return memoryMB < 11000 ? 0 : ( memoryMB < 20000 ? 1 : 2 );
	}
	int preset = 0;
	while ( preset + 1 < NUM_GRAPHICS_PRESETS && percent >= presetSpeeds[preset + 1] ) {
		preset++;
	}
	// cards of 6 GB have no room for the larger ones
	return memoryMB > 0 && memoryMB < 7000 ? 0 : preset;
}

/*
====================
GraphicsPreset_ForThisCard
====================
*/
int GraphicsPreset_ForThisCard( void ) {
	int used = 0, budget = 0, card = 0;
	R_Stats_VideoMemory( &used, &budget, &card );
	return GraphicsPreset_ForCard( glConfig.renderer_string, card );
}

/*
====================
GraphicsPreset_QualityCvars
====================
*/
void GraphicsPreset_QualityCvars( graphicsQuality_t quality, int level, idStrList &names, idStrList &values ) {
	for ( const qualityCvar_t &cvar : qualityCvars ) {
		if ( cvar.quality == quality ) {
			names.Append( cvar.name );
			values.Append( cvar.values[idMath::ClampInt( 1, 4, level ) - 1] );
		}
	}
}

/*
====================
GraphicsPreset_Apply
====================
*/
void GraphicsPreset_Apply( int preset, bool picked ) {
	const graphicsPreset_t &p = graphicsPresets[preset];
	idStrList names, values;

	GraphicsPreset_QualityCvars( GRAPHICS_GI, p.gi, names, values );
	GraphicsPreset_QualityCvars( GRAPHICS_FOG, p.fog, names, values );
	GraphicsPreset_QualityCvars( GRAPHICS_REFLECTIONS, p.reflections, names, values );
	GraphicsPreset_QualityCvars( GRAPHICS_GAS, p.gas, names, values );
	GraphicsPreset_QualityCvars( GRAPHICS_SHADOWRAYS, p.shadowRays, names, values );
	for ( int i = 0; i < names.Num(); i++ ) {
		cvarSystem->SetCVarString( names[i], values[i] );
	}

	static const char *switchedOn[] = {
		"r_vkShadows", "r_vkGI", "r_vkGIAuto", "r_vkVolumetricFog", "r_vkReflections", "r_vkSSR", "r_vkVolumetricParticles",
		"r_vkTAA", "r_vkDynamicResolution", "r_vkAsyncCompute"
	};
	for ( const char *name : switchedOn ) {
		cvarSystem->SetCVarBool( name, true );
	}
	cvarSystem->SetCVarBool( "r_vkPathTracing", false );	// no card holds 60 with it everywhere
	cvarSystem->SetCVarBool( "r_vkReflRT", p.rayTracedReflections );
	cvarSystem->SetCVarBool( "r_vkVRCS", p.variableRate );
	cvarSystem->SetCVarInteger( "r_vkFSR", p.fsr );
	// 0 would aim for the monitor's rate, and a fast monitor would cost a slow card its sharpness
	if ( cvarSystem->GetCVarFloat( "r_vkDynResTargetMs" ) <= 0.0f ) {
		cvarSystem->SetCVarFloat( "r_vkDynResTargetMs", 16.67f );
	}

	if ( picked ) {
		Com_SaveLauncherPreset( preset );
	}
	common->Printf( "Graphics preset: %s\n", p.name );
}

/*
====================
GraphicsPreset_f
====================
*/
void GraphicsPreset_f( const idCmdArgs &args ) {
	const int own = GraphicsPreset_ForThisCard();
	const idStr wanted = args.Args();

	if ( wanted.Icmp( "auto" ) == 0 && own >= 0 ) {
		GraphicsPreset_Apply( own, true );
		return;
	}
	for ( int i = 0; i < NUM_GRAPHICS_PRESETS; i++ ) {
		// "4090" is enough
		if ( wanted.Icmp( graphicsPresets[i].name ) == 0 || wanted.Icmp( graphicsPresets[i].name + 4 ) == 0 ) {
			GraphicsPreset_Apply( i, true );
			return;
		}
	}
	common->Printf( "usage: graphicsPreset <auto|card>\nThis card: %s\n", glConfig.renderer_string != NULL ? glConfig.renderer_string : "unknown" );
	for ( int i = 0; i < NUM_GRAPHICS_PRESETS; i++ ) {
		common->Printf( "  %s (%s)%s\n", graphicsPresets[i].name, graphicsPresets[i].cards, i == own ? ", fits this card" : "" );
	}
}
