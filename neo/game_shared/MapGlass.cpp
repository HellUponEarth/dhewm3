/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Game_local.h"

#include "MapGlass.h"

typedef struct mapGlass_s {
	const char *	map;
	const char *	entity;
} mapGlass_t;

// To make another window break, add it here. It has to be a func_static that is nothing but flat glass
static const mapGlass_t mapGlass[] = {
	{ "alphalabs1",			"func_static_5657" },	// EPD: around the control room
	{ "alphalabs1",			"func_static_5658" },	// EPD: in front of the bell
};

/*
====================
MapGlass_Spawn

	The level was built around glass that never breaks. So whoever could not walk through
	before still can't, only shots, thrown things and dead bodies get through the hole.
====================
*/
bool MapGlass_Spawn( const char *mapName, const idDict &args ) {
	if ( gameLocal.isMultiplayer || !cvarSystem->GetCVarBool( "g_glassFracture" ) ) {
		return false;
	}
	if ( idStr::Icmp( args.GetString( "classname" ), "func_static" ) != 0 ) {
		return false;
	}

	idStr map = mapName;
	map.StripPath();
	map.StripFileExtension();
	const char *name = args.GetString( "name" );
	int i;
	for ( i = 0; i < (int)( sizeof( mapGlass ) / sizeof( mapGlass[0] ) ); i++ ) {
		if ( map.Icmp( mapGlass[i].map ) == 0 && idStr::Icmp( name, mapGlass[i].entity ) == 0 ) {
			break;
		}
	}
	if ( i == (int)( sizeof( mapGlass ) / sizeof( mapGlass[0] ) ) ) {
		return false;
	}

	idDict glassArgs = args;
	glassArgs.Set( "classname", "func_fracture" );
	gameLocal.CacheDictionaryMedia( &glassArgs );
	if ( !gameLocal.SpawnEntityDef( glassArgs ) ) {
		return false;
	}

	idDict blockerArgs = args;
	blockerArgs.Set( "name", va( "%s_blocker", name ) );
	idEntity *blocker;
	if ( gameLocal.SpawnEntityDef( blockerArgs, &blocker ) && blocker != NULL ) {
		blocker->Hide();		// not with the "hide" key, that one takes the contents away again a tic later
		blocker->GetPhysics()->SetContents( CONTENTS_PLAYERCLIP | CONTENTS_MONSTERCLIP );
	}
	return true;
}
