/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/OriginalDoom3.h.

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
	"play Doom 3 as shipped: only the game's own files, without our gameplay and gore changes. Graphics stay as set. "
	"Command line or launcher only; your own settings are kept" );

struct originalValue_t {
	const char *	name;
	const char *	value;
};

// Names that don't exist in a build are harmless: they become plain unsaved variables.
// Gameplay and gore only. The user wants graphics (ray tracing, lighting, 3D surfaces, visual animation)
// and engine optimizations left exactly as the player has them set, so no r_* or image_* rows here.
// Comfort options (subtitles, rumble, head bob, HUD layout, skipping the intro) are the player's too.
static const originalValue_t originalValues[] = {
	// --- gore ---
	{ "g_gore", "0" },
	{ "g_bloodFluid", "0" },
	{ "g_tear", "0" },
	{ "g_tearWounds", "0" },
	{ "g_tearJaw", "0" },
	{ "g_tearDangle", "0" },
	{ "g_severedEyes", "0" },
	{ "g_guts", "0" },
	{ "g_goreSounds", "0" },
	{ "g_organs", "0" },
	{ "g_bloodTracks", "0" },	// foot prints and smears
	{ "g_bloodOnGun", "0" },
	{ "g_visorBlood", "0" },	// blood of close kills on the visor
	{ "g_bloodKinds", "0" },	// spiders with green blood, lost souls without
	{ "g_keepCorpses", "0" },
	{ "g_burnAllEnemies", "0" },

	// --- gameplay ---
	{ "g_glassFracture", "0" },	// glass breaks at the shot that kills it and leaves other holes
	{ "g_mapCloth", "0" },	// old cloth in the levels, monsters can stand behind it
	{ "g_bendDoors", "0" },
	{ "g_doorsPushBodies", "0" },	// locked ones, the bodies in their way
	{ "g_vehicles", "0" },	// drivable ones
	{ "g_wallHoles", "0" },	// shots dent and chip what they hit, and go through walls at 8X and 16X
	{ "g_propBreak", "0" },	// crates, boxes and screens break, pipes leak steam
	{ "g_steamLeaks", "0" },
	{ "g_fireSpread", "0" },
	{ "g_oneHeadshotKill", "0" },
	{ "si_rewind", "0" },	// multiplayer: shots hit where the shooter saw the others
	{ "g_bleedDamage", "0" },
	{ "g_headshotScale", "1" },
	{ "g_enemyDamageScale", "1" },
	{ "g_pistolDamageScale", "1" },
	{ "g_shotgunDamageScale", "1" },
	{ "g_shotgunSpreadScale", "1" },
	{ "g_magazineScale", "1" },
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
	// always run is left out: it only saves holding the key, stamina still runs out
	{ "g_unlimitedSprint", "0" },
	{ "g_walkSpeedScale", "1" },
	{ "g_sprintSpeedScale", "1" },
	{ "g_moveWeight", "0" },	// time to pick up speed
	{ "g_jumpScale", "1" },
	{ "g_fallDamage", "1" },
	{ "g_playerDamageScale", "1" },
	{ "g_monsterHealthScale", "1" },
	{ "g_healthRegen", "0" },
	{ "g_unlimitedAmmo", "0" },
	{ "g_physicsJolt", "0" },
	{ "g_gameHz", "60" },	// everything takes the same time at 120, but fights don't come out the same to the last digit
	{ "g_hitmarker", "0" },
	// failing lamps change what the player can see, flinching monsters where they get hit
	{ "g_lampFailures", "0" },
	{ "g_scares", "0" },
	{ "g_fightPace", "0" },	// monsters attack when their scripts say so
	{ "g_livingMonsters", "0" },
	{ "g_woundReact", "0" },
	{ "g_slowDeath", "0" },
	{ "g_corpseTwitch", "0" },
	{ "g_corpseScare", "0" },
	{ "g_strideWarp", "0" },
	{ "g_smoothAnims", "0" },
	{ "g_ragdollTension", "0" },
	{ "g_aiThinkRate", "0" },	// monsters decide in every tic. g_aiBatchSteering only spreads work over the cores
	{ "g_flashlightLag", "0" },
	{ "g_ownBody", "0" },	// nothing below the eyes but the view weapon
};

/*
====================
Com_OriginalDoom3
====================
*/
bool Com_OriginalDoom3( void ) {
	return com_originalDoom3.GetBool() && Com_IsDoom3Profile();
}

/*
====================
Com_ApplyOriginalDoom3
====================
*/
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

/*
====================
Com_EndOriginalDoom3
====================
*/
void Com_EndOriginalDoom3( void ) {
	if ( !com_originalDoom3.GetBool() ) {
		return;
	}
	CVar_EndOverrides();
	com_originalDoom3.SetBool( false );
}

/*
====================
IsGameContentDir
====================
*/
static bool IsGameContentDir( const char *gameDir ) {
	return idStr::Icmp( gameDir, BASE_GAMEDIR ) == 0 || idStr::Icmp( gameDir, "d3xp" ) == 0;
}

/*
====================
IsNumberedPak

	name = prefix, then exactly numDigits digits, then ".pk4"
====================
*/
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

/*
====================
Com_OriginalAllowsPak
====================
*/
bool Com_OriginalAllowsPak( const char *gameDir, const char *pakName ) {
	if ( !Com_OriginalDoom3() || !IsGameContentDir( gameDir ) ) {
		return true;
	}
	// a list of what belongs to the game rather than of what is ours, so other people's mods
	// that were dropped into base/ stay out as well
	return IsNumberedPak( pakName, "pak", 3 ) || IsNumberedPak( pakName, "game", 2 );
}

/*
====================
Com_OriginalAllowsLooseFile
====================
*/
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
	static const char *userDirs[] = { "savegames", "screenshots", "demos", "imagecache", "reliefcache" };
	for ( size_t i = 0; i < sizeof( userDirs ) / sizeof( userDirs[0] ); i++ ) {
		if ( idStr::Length( userDirs[i] ) == len && idStr::Icmpn( relativePath, userDirs[i], len ) == 0 ) {
			return true;
		}
	}
	return false;
}
