/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/GameProfile.h.

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/containers/List.h"
#include "idlib/containers/StrList.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/Licensee.h"
#include "sys/sys_public.h"

#include "framework/GameProfile.h"

// CVAR_INIT: the profile decides the base folder and game library, so it can only be chosen
// before the file system starts (command line or launcher), never from the console.
idCVar com_gameProfile( "com_gameProfile", "doom3", CVAR_SYSTEM | CVAR_INIT,
	"game the engine runs: doom3 (original path), quake4 or prey. Command line or launcher only." );

static const gameProfileInfo_t gameProfiles[ GAMEPROFILE_COUNT ] = {
	// name		title		base dir		game library	mp game library
	{ "doom3",	"Doom 3",	BASE_GAMEDIR,	BASE_GAMEDIR,	NULL },
	// Quake 4 shipped separate single and multiplayer game libraries; the rebuilt ones keep that split.
	{ "quake4",	"Quake 4",	"q4base",		"q4game",		"q4game_mp" },
	// Prey's base folder is called "base" like Doom 3's; a distinct library name keeps the two
	// rebuilt libraries from overwriting each other next to the engine.
	{ "prey",	"Prey",		"base",			"preygame",		NULL },
};

static int latchedProfile = -1;

/*
====================
Com_GameProfileFromName
====================
*/
gameProfile_t Com_GameProfileFromName( const char *name ) {
	if ( name == NULL ) {
		return GAMEPROFILE_NONE;
	}
	for ( int i = 0; i < GAMEPROFILE_COUNT; i++ ) {
		if ( idStr::Icmp( name, gameProfiles[i].name ) == 0 ) {
			return (gameProfile_t)i;
		}
	}
	return GAMEPROFILE_NONE;
}

/*
====================
Com_GameProfile
====================
*/
gameProfile_t Com_GameProfile( void ) {
	if ( latchedProfile >= 0 ) {
		return (gameProfile_t)latchedProfile;
	}
	const gameProfile_t p = Com_GameProfileFromName( com_gameProfile.GetString() );
	return p == GAMEPROFILE_NONE ? GAMEPROFILE_DOOM3 : p;
}

/*
====================
Com_LatchGameProfile
====================
*/
void Com_LatchGameProfile( void ) {
	if ( latchedProfile >= 0 ) {
		return;	// reloadEngine / filesystem restarts keep the profile the engine started with
	}
	gameProfile_t p = Com_GameProfileFromName( com_gameProfile.GetString() );
	if ( p == GAMEPROFILE_NONE ) {
		common->Warning( "unknown com_gameProfile \"%s\", using doom3", com_gameProfile.GetString() );
		p = GAMEPROFILE_DOOM3;
		com_gameProfile.SetString( gameProfiles[ p ].name );
	}
	latchedProfile = p;
	if ( p != GAMEPROFILE_DOOM3 ) {
		common->Printf( "Game profile: %s (base folder \"%s\")\n", gameProfiles[ p ].title, gameProfiles[ p ].baseGameDir );
	}
}

/*
====================
Com_GameProfileInfoFor
====================
*/
const gameProfileInfo_t &Com_GameProfileInfoFor( gameProfile_t profile ) {
	if ( profile < 0 || profile >= GAMEPROFILE_COUNT ) {
		profile = GAMEPROFILE_DOOM3;
	}
	return gameProfiles[ profile ];
}

/*
====================
Com_GameProfileInfo
====================
*/
const gameProfileInfo_t &Com_GameProfileInfo( void ) {
	return Com_GameProfileInfoFor( Com_GameProfile() );
}

/*
====================
Com_GameBaseDir
====================
*/
const char *Com_GameBaseDir( void ) {
	return Com_GameProfileInfo().baseGameDir;
}

/*
===============================================================================

	Installation detection

===============================================================================
*/

/*
====================
HasEntry

	Case-insensitive lookup of one entry in a folder, so it works the same on case sensitive systems.
====================
*/
static bool HasEntry( const idStr &dir, const char *name, bool wantDir ) {
	idStrList list;
	if ( Sys_ListFiles( dir.c_str(), wantDir ? "/" : "", list ) < 0 ) {
		return false;
	}
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[i].Icmp( name ) == 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
HasAnyPk4
====================
*/
static bool HasAnyPk4( const idStr &dir ) {
	idStrList list;
	return Sys_ListFiles( dir.c_str(), ".pk4", list ) > 0;
}

/*
====================
Join
====================
*/
static idStr Join( const char *a, const char *b ) {
	idStr s = a;
	s.BackSlashesToSlashes();
	if ( s.Length() && s[ s.Length() - 1 ] != '/' ) {
		s += "/";
	}
	s += b;
	return s;
}

/*
====================
IsPreyInstall
====================
*/
static bool IsPreyInstall( const idStr &root ) {
	// Prey's data folder looks like Doom 3's, so the game's own executables tell them apart.
	static const char *preyFiles[] = { "prey.exe", "preyded.exe", "prey.x86", "preyded.x86", "prey-linux-x86" };
	if ( !HasEntry( root, "base", true ) ) {
		return false;
	}
	for ( size_t i = 0; i < sizeof( preyFiles ) / sizeof( preyFiles[0] ); i++ ) {
		if ( HasEntry( root, preyFiles[i], false ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
Com_IsGameInstalledAt
====================
*/
bool Com_IsGameInstalledAt( const char *installRoot, gameProfile_t profile ) {
	if ( installRoot == NULL || installRoot[0] == '\0' ) {
		return false;
	}
	idStr root = installRoot;
	root.BackSlashesToSlashes();
	switch ( profile ) {
		case GAMEPROFILE_QUAKE4:
			return HasEntry( root, "q4base", true ) && HasAnyPk4( Join( root, "q4base" ) );
		case GAMEPROFILE_PREY:
			return IsPreyInstall( root ) && HasAnyPk4( Join( root, "base" ) );
		case GAMEPROFILE_DOOM3:
			return !IsPreyInstall( root ) && HasEntry( Join( root, BASE_GAMEDIR ), "pak000.pk4", false );
		default:
			return false;
	}
}

/*
====================
Com_DetectGameProfile
====================
*/
gameProfile_t Com_DetectGameProfile( const char *installRoot ) {
	static const gameProfile_t order[] = { GAMEPROFILE_QUAKE4, GAMEPROFILE_PREY, GAMEPROFILE_DOOM3 };
	for ( size_t i = 0; i < sizeof( order ) / sizeof( order[0] ); i++ ) {
		if ( Com_IsGameInstalledAt( installRoot, order[i] ) ) {
			return order[i];
		}
	}
	return GAMEPROFILE_NONE;
}

/*
===============================================================================

	Engine extensions

===============================================================================
*/

typedef struct {
	idStr	name;
	int		version;
	void *	service;
} engineExtension_t;

// Filled during engine startup from the main thread only, read by the game library afterwards.
static idList<engineExtension_t> engineExtensions;

/*
====================
Com_RegisterEngineExtension
====================
*/
void Com_RegisterEngineExtension( const char *name, int version, void *service ) {
	for ( int i = 0; i < engineExtensions.Num(); i++ ) {
		if ( engineExtensions[i].name.Icmp( name ) == 0 ) {
			engineExtensions[i].version = version;
			engineExtensions[i].service = service;
			return;
		}
	}
	engineExtension_t ext;
	ext.name = name;
	ext.version = version;
	ext.service = service;
	engineExtensions.Append( ext );
}

/*
====================
Com_GetEngineExtension
====================
*/
void *Com_GetEngineExtension( const char *name, int version ) {
	if ( name == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < engineExtensions.Num(); i++ ) {
		if ( engineExtensions[i].name.Icmp( name ) == 0 ) {
			// An exact match is required: the game library was built against one layout of the service.
			return engineExtensions[i].version == version ? engineExtensions[i].service : NULL;
		}
	}
	return NULL;
}

