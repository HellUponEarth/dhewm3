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

#include "MapCloth.h"

static idCVar g_mapCloth( "g_mapCloth", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"old torn cloth in the original levels: sheets over the dead, curtains. Read when a level starts" );

typedef enum {
	MC_SHEET,		// dropped onto an entity, mostly a body
	MC_CURTAIN		// hangs down from origin
} mapClothKind_t;

typedef struct mapCloth_s {
	const char *	map;
	mapClothKind_t	kind;
	const char *	entity;		// what the sheet lies on
	idVec3			origin;		// middle of the curtain's upper edge
	float			yaw;		// where it faces
	float			width;
	float			height;
	float			torn;		// 0 to 1, how much is missing
	const char *	pin;		// what holds it, see Cloth.cpp
} mapCloth_t;

// To hang up more, add it here. A curtain needs something above it that it can hang from
static const mapCloth_t mapCloth[] = {
	{ "alphalabs1",	MC_SHEET,	"env_ragdoll_marine3_4",		vec3_origin,	0.0f,	60.0f,	76.0f,	0.3f,	"none" },
	{ "alphalabs1",	MC_SHEET,	"env_ragdoll_lab1_1",			vec3_origin,	50.0f,	60.0f,	76.0f,	0.4f,	"none" },
	{ "alphalabs1",	MC_SHEET,	"env_ragdoll_zscientist2_1",	vec3_origin,	100.0f,	60.0f,	76.0f,	0.5f,	"none" },
	{ "alphalabs1",	MC_SHEET,	"env_ragdoll_lab2_1",			vec3_origin,	150.0f,	60.0f,	76.0f,	0.5f,	"none" },
	{ "alphalabs1",	MC_CURTAIN,	NULL,	idVec3( -1431.0f, 5124.0f, 31.0f ),		180.0f,	56.0f,	120.0f,	0.6f,	"top" },
	{ "alphalabs1",	MC_CURTAIN,	NULL,	idVec3( -404.0f, 2828.0f, 223.0f ),		0.0f,	56.0f,	124.0f,	0.5f,	"top" },
	{ "alphalabs1",	MC_CURTAIN,	NULL,	idVec3( -2564.0f, 3861.0f, 543.0f ),	270.0f,	64.0f,	108.0f,	0.8f,	"topcorners" },
	{ "alphalabs1",	MC_CURTAIN,	NULL,	idVec3( -540.0f, 1282.0f, 255.0f ),		90.0f,	56.0f,	128.0f,	0.7f,	"top" },
};

static const float	CLOTH_SQUARE	= 4.0f;		// size of its squares
static const float	SHEET_HEIGHT	= 30.0f;	// above the middle of what it falls on

/*
====================
SpawnCloth
====================
*/
static void SpawnCloth( const mapCloth_t &cloth, int seed ) {
	idDict args;
	args.Set( "classname", "func_static" );
	args.Set( "spawnclass", "idCloth" );
	args.Set( "name", va( "map_cloth_%d", seed ) );
	// the blanket of id's camp beds, without the metal next to it
	args.Set( "material", "models/mapobjects/tables/cot/cot" );
	args.Set( "texture_rect", "0.02 0.1 0.48 0.9" );
	args.SetFloat( "width", cloth.width );
	args.SetFloat( "height", cloth.height );
	args.SetInt( "segments_x", idMath::FtoiFast( cloth.width / CLOTH_SQUARE ) );
	args.SetInt( "segments_y", idMath::FtoiFast( cloth.height / CLOTH_SQUARE ) );
	args.SetFloat( "torn", cloth.torn );
	args.SetInt( "seed", seed );
	args.Set( "pin", cloth.pin );

	if ( cloth.kind == MC_SHEET ) {
		const idEntity *ent = gameLocal.FindEntity( cloth.entity );
		if ( ent == NULL ) {
			return;			// not at this skill, or the level was edited
		}
		const idMat3 axis = idAngles( 90.0f, cloth.yaw, 0.0f ).ToMat3();
		args.SetMatrix( "rotation", axis );
		args.SetVector( "origin", ent->GetPhysics()->GetAbsBounds().GetCenter() + idVec3( 0.0f, 0.0f, SHEET_HEIGHT ) + axis[2] * ( 0.5f * cloth.height ) );
	} else {
		args.SetMatrix( "rotation", idAngles( 0.0f, cloth.yaw, 0.0f ).ToMat3() );
		args.SetVector( "origin", cloth.origin );
	}
	gameLocal.CacheDictionaryMedia( &args );
	gameLocal.SpawnEntityDef( args );
}

/*
====================
MapCloth_Spawn
====================
*/
void MapCloth_Spawn( const char *mapName ) {
	if ( gameLocal.isMultiplayer || !g_mapCloth.GetBool() ) {
		return;
	}
	idStr map = mapName;
	map.StripPath();
	map.StripFileExtension();
	for ( int i = 0; i < (int)( sizeof( mapCloth ) / sizeof( mapCloth[0] ) ); i++ ) {
		if ( map.Icmp( mapCloth[i].map ) == 0 ) {
			SpawnCloth( mapCloth[i], i + 1 );
		}
	}
}
