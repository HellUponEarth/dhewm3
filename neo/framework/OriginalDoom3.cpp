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

// Code Modification - Original Doom 3: Whole file is new. See framework/OriginalDoom3.h.

#include "sys/platform.h"
#include "idlib/Str.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/Licensee.h"
#include "framework/GameProfile.h"

#include "framework/OriginalDoom3.h"

// CVAR_INIT: it decides which pk4s are mounted, so it can only be chosen before the file system
// starts. Not archived: the launcher remembers the choice in launcher.cfg.
static idCVar com_originalDoom3( "com_originalDoom3", "0", CVAR_SYSTEM | CVAR_INIT | CVAR_BOOL,
	"play Doom 3 as shipped: only the game's own files, without our gameplay, gore and graphics changes. "
	"Command line or launcher only; your own settings are kept" );

struct originalValue_t {
	const char *	name;
	const char *	value;
};

// Names that don't exist in a build are harmless: they become plain unsaved variables.
// Left alone on purpose, because they change neither the game nor its look: performance options
// (com_jobs, r_renderThread, culling, mesh LOD, texture compression and streaming) and personal
// comfort options that are off by default (subtitles, rumble, skipping the intro).
static const originalValue_t originalValues[] = {
	// --- gore ---
	{ "g_gore", "0" },
	{ "g_goreTextures", "0" },
	{ "g_goreWetBlood", "0" },
	{ "g_goreExplode", "0" },
	{ "g_dismember", "0" },
	{ "g_limbDamage", "0" },
	{ "g_gutDamage", "0" },
	{ "g_keepCorpses", "0" },
	{ "g_burnAllEnemies", "0" },
	{ "g_burnStockParticles", "1" },
	{ "r_decalMaxOverlap", "0" },		// 0 = no limit, as in the original

	// --- gameplay ---
	{ "g_headshotKill", "0" },
	{ "g_headshotScale", "1" },
	{ "g_enemyDamageScale", "1" },
	{ "g_pistolDamageScale", "1" },
	{ "g_shotgunDamageScale", "1" },
	{ "g_shotgunSpreadScale", "1" },
	{ "g_clipSizeScale", "1" },
	{ "g_flashlightConeScale", "1" },
	{ "g_bossHealthScale", "1" },
	{ "g_ammoPickupScale", "1" },
	{ "g_defaultResources", "1" },
	{ "g_enemyDropScale", "1" },
	{ "g_pathSupplyScale", "1" },
	{ "g_stashSupplyScale", "1" },
	{ "g_lateGameSupplyScale", "1" },
	{ "g_healthStationScale", "1" },
	{ "g_healthStationNeedsPDA", "0" },
	{ "g_logHealBonus", "0" },
	{ "g_logMaxHealthBonus", "0" },
	{ "g_aimAssist", "0" },
	{ "g_physicsJolt", "0" },
	{ "g_proceduralAnim", "0" },

	// --- view and HUD ---
	{ "g_headBob", "1" },
	{ "g_hitmarker", "0" },
	{ "g_ambientLightScale", "1" },
	{ "r_weaponFov", "0" },
	{ "hud_anchor", "0" },

	// --- lighting: direct light with hard shadows, nothing else ---
	{ "r_vkShadows", "1" },
	{ "r_vkShadowSoftness", "0" },
	{ "r_vkTranslucentShadows", "0" },
	{ "r_vkProjectileLightShadows", "0" },
	{ "r_vkGI", "0" },
	{ "r_vkPathTracing", "0" },
	{ "r_vkSSDO", "0" },
	{ "r_vkSSAO", "0" },
	{ "r_vkVolumetricFog", "0" },
	{ "r_vkGodRays", "0" },
	{ "r_vkReflections", "0" },
	{ "r_pbr", "0" },
	{ "r_sss", "0" },
	{ "r_vkVRCS", "0" },

	// --- surfaces and particles ---
	{ "r_vkRelief", "0" },
	{ "r_vkReliefProps", "0" },
	{ "r_vkDecalJoin", "0" },
	{ "r_vkDeform", "0" },
	{ "r_blendLayers", "0" },
	{ "r_virtualTexture", "0" },
	{ "r_liquidSim", "0" },
	{ "r_vkEmbers", "0" },
	{ "r_vkSparks", "0" },
	{ "r_vkSparkParticleIntensity", "1" },
	{ "r_vkParticleCollisions", "0" },
	{ "r_vkParticleLighting", "0" },
	{ "r_vkSoftParticles", "0" },

	// --- post-processing ---
	{ "r_vkTAA", "0" },
	{ "r_vkEdgeAA", "0" },
	{ "r_vkDynamicResolution", "0" },
	{ "r_vkBloom", "0" },
	{ "r_vkAutoExposure", "0" },
	{ "r_vkExposure", "1" },
	{ "r_vkToneMap", "0" },				// clamp, like the original's 8 bit frame buffer
	{ "r_vkContrast", "1" },
	{ "r_vkSaturation", "1" },
	{ "r_vkMotionBlur", "0" },
	{ "r_vkDOF", "0" },
	{ "r_vkSharpen", "0" },
	{ "r_vkVignette", "0" },
	{ "r_vkFilmGrain", "0" },
	{ "r_vkChromaticAberration", "0" },

	// The renderer moves old configs to newer look defaults once, by setting some of the cvars above.
	// That must not happen to the overridden values, so pretend the config is up to date; the real
	// version is saved and the move happens on the next normal start.
	{ "r_vkLookVersion", "1000" },

	// The image cache is shared with modded runs and only knows image names, so it could hand out a
	// mod's version of a texture.
	{ "image_cacheCompressed", "0" },
};

bool Com_OriginalDoom3( void ) {
	return com_originalDoom3.GetBool() && Com_IsDoom3Profile();
}

void Com_ApplyOriginalDoom3( void ) {
	if ( !Com_OriginalDoom3() ) {
		return;
	}
	const int num = sizeof( originalValues ) / sizeof( originalValues[0] );
	for ( int i = 0; i < num; i++ ) {
		CVar_Override( originalValues[i].name, originalValues[i].value );
	}
	common->Printf( "Original Doom 3: %d settings overridden for this run, your own values are kept\n", num );
}

void Com_EndOriginalDoom3( void ) {
	if ( !com_originalDoom3.GetBool() ) {
		return;
	}
	CVar_EndOverrides();
	com_originalDoom3.SetBool( false );
}

static bool IsGameContentDir( const char *gameDir ) {
	return idStr::Icmp( gameDir, BASE_GAMEDIR ) == 0 || idStr::Icmp( gameDir, "d3xp" ) == 0;
}

// name = prefix, then exactly numDigits digits, then ".pk4"
static bool IsNumberedPak( const char *name, const char *prefix, int numDigits ) {
	const int prefixLen = idStr::Length( prefix );
	if ( idStr::Length( name ) != prefixLen + numDigits + 4 || idStr::Icmpn( name, prefix, prefixLen ) != 0 ) {
		return false;
	}
	for ( int i = 0; i < numDigits; i++ ) {
		if ( name[ prefixLen + i ] < '0' || name[ prefixLen + i ] > '9' ) {
			return false;
		}
	}
	return idStr::Icmp( name + prefixLen + numDigits, ".pk4" ) == 0;
}

bool Com_OriginalAllowsPak( const char *gameDir, const char *pakName ) {
	if ( !Com_OriginalDoom3() || !IsGameContentDir( gameDir ) ) {
		return true;
	}
	// a list of what belongs to the game rather than of what is ours, so other people's mods
	// that were dropped into base/ stay out as well
	return IsNumberedPak( pakName, "pak", 3 ) || IsNumberedPak( pakName, "game", 2 );
}

bool Com_OriginalAllowsLooseFile( const char *gameDir, const char *relativePath, bool isFolder ) {
	if ( !Com_OriginalDoom3() || !IsGameContentDir( gameDir ) ) {
		return true;
	}
	int len = 0;	// length of the first path component
	while ( relativePath[len] != '\0' && relativePath[len] != '/' && relativePath[len] != '\\' ) {
		len++;
	}
	if ( len == 0 || ( relativePath[len] == '\0' && !isFolder ) ) {
		return true;	// directly in the game folder: configs, keys, console history
	}
	// written by the engine itself; everything else is game content, which stock Doom 3 has in its pk4s
	static const char *userDirs[] = { "savegames", "screenshots", "demos" };
	for ( size_t i = 0; i < sizeof( userDirs ) / sizeof( userDirs[0] ); i++ ) {
		if ( idStr::Length( userDirs[i] ) == len && idStr::Icmpn( relativePath, userDirs[i], len ) == 0 ) {
			return true;
		}
	}
	return false;
}
