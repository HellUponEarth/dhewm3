/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Game Profiles: Whole file is new.
#ifndef __GAMEPROFILE_H__
#define __GAMEPROFILE_H__

/*
===============================================================================

	Game profiles

	The engine can run other idTech 4 games (Quake 4, Prey) from the player's own
	retail data, with a game library the player rebuilds locally. A game profile
	says which of those games is running, so engine code that only exists for one
	game can be switched on for it alone.

	Selected with com_gameProfile (command line or launcher, before the file
	system starts; it can't change afterwards):
	  doom3  = Doom 3 / Resurrection of Evil, the original engine path (default)
	  quake4 = Quake 4 (base folder q4base, game library q4game)
	  prey   = Prey (base folder base, game library preygame)

	Rule for engine code: anything added for one game is only executed when
	Com_GameProfile() returns that game, so the doom3 profile keeps running the
	original code and data paths unchanged.

	Rule for shared structs (agreed between the Quake 4 and Prey ports):
	game-specific fields are never inserted into existing structs. Each game
	appends ONE nested struct at the end of a shared struct (Prey's first, then
	Quake 4's), declared in its own header, and the engine only reads it while
	that profile is active. Virtual functions are appended the same way, after the
	last existing one. This keeps GAME_API_VERSION and the Doom 3 layout as they are.

===============================================================================
*/

typedef enum {
	GAMEPROFILE_DOOM3 = 0,
	GAMEPROFILE_QUAKE4,
	GAMEPROFILE_PREY,
	GAMEPROFILE_COUNT,
	GAMEPROFILE_NONE = GAMEPROFILE_COUNT	// returned by detection when nothing was found
} gameProfile_t;

typedef struct {
	const char *	name;				// value of com_gameProfile
	const char *	title;				// shown to the player
	const char *	baseGameDir;		// replaces BASE_GAMEDIR for this game
	const char *	gameLibName;		// game library name without platform suffix, see idSys::DLL_GetFileName()
	const char *	mpGameLibName;		// separate multiplayer library (Quake 4), or NULL when gameLibName does both
} gameProfileInfo_t;

// The active profile. Before Com_LatchGameProfile() this follows com_gameProfile, afterwards it is fixed.
gameProfile_t				Com_GameProfile( void );
const gameProfileInfo_t &	Com_GameProfileInfo( void );
const gameProfileInfo_t &	Com_GameProfileInfo( gameProfile_t profile );

// Fixes the profile for the rest of the run. Called right before the file system starts.
void						Com_LatchGameProfile( void );

// Base game folder of the active profile ("base" for Doom 3 and Prey, "q4base" for Quake 4).
const char *				Com_GameBaseDir( void );

// Name -> profile, GAMEPROFILE_NONE if unknown.
gameProfile_t				Com_GameProfileFromName( const char *name );

// Whether installRoot (the folder that holds the base folder) contains that game, judged by
// files only that game ships. Prey also uses "base/pak000.pk4", so a Doom 3 match requires
// that the folder is not a Prey installation.
bool						Com_IsGameInstalledAt( const char *installRoot, gameProfile_t profile );

// First game found in installRoot (Quake 4, Prey, Doom 3 in that order), GAMEPROFILE_NONE if none.
gameProfile_t				Com_DetectGameProfile( const char *installRoot );

inline bool					Com_IsDoom3Profile( void ) { return Com_GameProfile() == GAMEPROFILE_DOOM3; }
inline bool					Com_IsQuake4( void ) { return Com_GameProfile() == GAMEPROFILE_QUAKE4; }
inline bool					Com_IsPrey( void ) { return Com_GameProfile() == GAMEPROFILE_PREY; }

// renderEntity_t, renderLight_t, renderView_t and soundShaderParms_t end with a "q4" block that a library built for plain
// dhewm3 doesn't know: its structs stop before it, so reading the whole struct through the game's pointer runs past the end.
// The engine takes such a struct through this: the same pointer for Quake 4, otherwise a copy with an empty q4 block.
template< class type >
const type *Com_StructFromGame( const type *fromGame, type &copy ) {
	if ( Com_IsQuake4() ) {
		return fromGame;
	}
	memset( (void *)&copy, 0, sizeof( copy ) );
	memcpy( (void *)&copy, (const void *)fromGame, offsetof( type, q4 ) );
	return &copy;
}

/*
===============================================================================

	Engine extensions

	Services a non-Doom 3 game library needs from the engine (Quake 4's effect
	system, Prey's extra sound/render calls, ...) are looked up by name through
	gameImportEx_t::GetEngineExtension() instead of growing gameImport_t for every
	game. Engine code registers a service once at startup; the game library asks
	for it by name and interface version and gets NULL if this engine lacks it.

	Names are "<game>.<service>", e.g. "quake4.bse". The interface version is
	owned by whoever defines the service and must be raised on any layout change.

===============================================================================
*/

void						Com_RegisterEngineExtension( const char *name, int version, void *service );
void *						Com_GetEngineExtension( const char *name, int version );

#endif /* !__GAMEPROFILE_H__ */
// End of Code Modification - Game Profiles
