/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Remaster Exploration: see RemasterExplore.h

#include "sys/platform.h"
#include "framework/DeclPDA.h"
#include "ui/UserInterface.h"

#include "gamesys/SysCvar.h"
#include "ai/AI.h"
#include "Item.h"
#include "Player.h"
#include "Game_local.h"
#include "WorldSpawn.h"
#include "RemasterExplore.h"

static idCVar g_pathSupplyScale( "g_pathSupplyScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"ammo, health and armour of open pickups on the main path (1 = original)", 0.0f, 4.0f );
static idCVar g_stashSupplyScale( "g_stashSupplyScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"ammo, health and armour of items in lockers, storage cabinets and gun racks (1 = original)", 0.0f, 4.0f );
static idCVar g_enemyDropScale( "g_enemyDropScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"ammo, health and armour of items monsters drop (1 = original)", 0.0f, 4.0f );
static idCVar g_lateGameSupplyScale( "g_lateGameSupplyScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"extra factor for path pickups and monster drops on the levels in g_lateGameMaps (1 = original)", 0.0f, 4.0f );
static idCVar g_lateGameMaps( "g_lateGameMaps",
	"delta4 hell1 delta5 cpu cpuboss site3 caverns1 caverns2 hellhole erebus6 phobos3 phobos4 hell",
	CVAR_GAME | CVAR_ARCHIVE, "levels g_lateGameSupplyScale applies to (map names, space separated)" );
static idCVar g_logMaxHealthBonus( "g_logMaxHealthBonus", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"maximum health gained for every PDA and video disc found (0 = original)", 0, 25 );
static idCVar g_logMaxHealthCap( "g_logMaxHealthCap", "50", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"the most maximum health PDAs and video discs can add", 0, 200 );
static idCVar g_logHealBonus( "g_logHealBonus", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"health given when a new PDA or video disc is found (0 = original)", 0, 100 );
static idCVar g_healthStationScale( "g_healthStationScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"charge of the health stations (1 = original), applied when a level starts", 0.0f, 4.0f );
static idCVar g_healthStationNeedsPDA( "g_healthStationNeedsPDA", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"health stations stay offline until a PDA of the level was picked up (levels without a PDA are unaffected)" );
static idCVar g_bossHealthScale( "g_bossHealthScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"health of the bosses (monster_boss_*; 1 = original)", 0.25f, 8.0f );
static idCVar g_monsterHealthScale( "g_monsterHealthScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"health of all monsters except the bosses (1 = original), for monsters that appear from now on", 0.1f, 10.0f );

// the world's spawn arg with the level's PDA names: kept in a spawn arg so it is saved, because
// the PDA items themselves are gone once picked up
static const char *MAP_PDAS_KEY = "d3r_mapPdas";

static bool ExploreActive( void ) {
	return !gameLocal.isMultiplayer;
}

// Code Modification - Default Resources: one tick box (Game Options) that brings back the original
// amounts of ammo, health and armour, whatever the scales above are set to
idCVar g_defaultResources( "g_defaultResources", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"1 = the original Doom 3 amounts of ammo, health and armour (ignores the pickup, locker, enemy drop and health station scales)" );

static bool ResourcesScaled( void ) {
	return ExploreActive() && !g_defaultResources.GetBool();
}
// End of Code Modification - Default Resources

/*
================
IsStashHolder

the level objects that hold supplies: storage cabinets, gun racks, peg mounts, wall cabinets and
lockers; returns how far around their bounds an item still counts as inside
================
*/
static bool IsStashHolder( const idEntity *ent, float &margin ) {
	const char *cls = ent->spawnArgs.GetString( "classname" );
	if ( !idStr::Icmpn( cls, "env_storagecabinet", 18 ) ) {
		margin = 8.0f;
		return true;
	}
	idStr model = ent->spawnArgs.GetString( "model" );
	model.ToLower();
	if ( model.Find( "gunrack" ) >= 0 || model.Find( "pegmount" ) >= 0 ) {
		margin = 16.0f;
		return true;
	}
	if ( model.Find( "wallcabinetdoor" ) >= 0 || model.Find( "storage_door" ) >= 0 || model.Find( "locker" ) >= 0 ) {
		margin = 32.0f;		// the door is in front of the shelf the items stand on
		return true;
	}
	return false;
}

/*
================
GivesSupplies

items that hand out ammo, health or armour (weapons, keys, PDAs and the like are never scaled)
================
*/
static bool GivesSupplies( const idEntity *ent ) {
	if ( ent->spawnArgs.MatchPrefix( "inv_weapon" ) ) {
		return false;
	}
	return ent->spawnArgs.MatchPrefix( "inv_ammo_" ) || ent->spawnArgs.FindKey( "inv_health" ) ||
		ent->spawnArgs.FindKey( "inv_armor" );
}

/*
================
idRemasterExplore::MapSpawned
================
*/
void idRemasterExplore::MapSpawned( void ) {
	if ( !ExploreActive() ) {
		return;
	}
	idList<idBounds> holders;
	idStr mapPdas;
	int numStash = 0, numPath = 0, numStations = 0;
	idEntity *ent;

	for ( ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		float margin;
		if ( IsStashHolder( ent, margin ) ) {
			holders.Append( ent->GetPhysics()->GetAbsBounds().Expand( margin ) );
		}
		if ( ent->IsType( idPDAItem::Type ) ) {
			const char *pda = ent->spawnArgs.GetString( "pda_name" );
			if ( pda[0] && idStr::Icmp( pda, "personal" ) ) {
				mapPdas += pda;
				mapPdas += ";";
			}
		}
		// health stations: the charge is gui_parm1, also shown by their gui
		idStr gui = ent->spawnArgs.GetString( "gui" );
		gui.ToLower();
		if ( gui.Find( "healthstation" ) >= 0 && g_healthStationScale.GetFloat() != 1.0f && ResourcesScaled() ) {	// Code Modification - Default Resources
			int charge = ScaleAmount( ent->spawnArgs.GetInt( "gui_parm1" ), g_healthStationScale.GetFloat() );
			ent->spawnArgs.SetInt( "gui_parm1", charge );
			if ( ent->GetRenderEntity() && ent->GetRenderEntity()->gui[ 0 ] ) {
				ent->GetRenderEntity()->gui[ 0 ]->SetStateInt( "gui_parm1", charge );
			}
			numStations++;
		}
	}
	if ( gameLocal.world ) {
		gameLocal.world->spawnArgs.Set( MAP_PDAS_KEY, mapPdas );
	}

	for ( ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idItem::Type ) || !GivesSupplies( ent ) ) {
			continue;
		}
		bool stash;
		if ( ent->spawnArgs.FindKey( "d3r_stash" ) ) {
			stash = ent->spawnArgs.GetBool( "d3r_stash" );		// the level designer decided
		} else {
			stash = ent->spawnArgs.GetBool( "triggerFirst" );		// cabinet contents
			const idVec3 &org = ent->GetPhysics()->GetOrigin();
			for ( int i = 0; !stash && i < holders.Num(); i++ ) {
				stash = holders[ i ].ContainsPoint( org );
			}
			ent->spawnArgs.SetBool( "d3r_stash", stash );
		}
		if ( stash ) {
			numStash++;
		} else {
			numPath++;
		}
	}
	gameLocal.Printf( "exploration: %d stash and %d path supply items, %d health stations scaled\n",
		numStash, numPath, numStations );
}

/*
================
idRemasterExplore::ScaleAmount
================
*/
int idRemasterExplore::ScaleAmount( int amount, float scale ) {
	if ( amount <= 0 || scale == 1.0f ) {
		return amount;
	}
	return Max( 1, idMath::FtoiFast( amount * scale + 0.5f ) );
}

/*
================
idRemasterExplore::SupplyScale
================
*/
float idRemasterExplore::SupplyScale( const idItem *item ) {
	if ( !ResourcesScaled() || item == NULL || !GivesSupplies( item ) ) {	// Code Modification - Default Resources
		return 1.0f;
	}
	if ( item->spawnArgs.GetBool( "d3r_stash" ) ) {
		return g_stashSupplyScale.GetFloat();
	}
	float scale = item->spawnArgs.GetBool( "d3r_drop" ) ? g_enemyDropScale.GetFloat() : g_pathSupplyScale.GetFloat();
	if ( g_lateGameSupplyScale.GetFloat() != 1.0f ) {
		idStr map = gameLocal.GetMapName();
		map.StripPath();
		map.StripFileExtension();
		idLexer src( g_lateGameMaps.GetString(), idStr::Length( g_lateGameMaps.GetString() ), "g_lateGameMaps",
			LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES );
		idToken token;
		while ( src.ReadToken( &token ) ) {
			if ( !token.Icmp( map ) ) {
				scale *= g_lateGameSupplyScale.GetFloat();
				break;
			}
		}
	}
	return scale;
}

/*
================
idRemasterExplore::MarkEnemyDrop
================
*/
void idRemasterExplore::MarkEnemyDrop( idEntity *item ) {
	if ( item != NULL ) {
		item->spawnArgs.SetBool( "d3r_drop", true );
		item->spawnArgs.SetBool( "d3r_stash", false );
	}
}

/*
================
idRemasterExplore::UpdateMaxHealth
================
*/
void idRemasterExplore::UpdateMaxHealth( idPlayer *player ) {
	if ( !ExploreActive() || player == NULL ) {
		return;
	}
	int per = g_logMaxHealthBonus.GetInteger();
	int base = player->spawnArgs.GetInt( "maxhealth", "100" );
	int bonus = 0;
	if ( per > 0 ) {
		// the personal PDA every player starts with doesn't count
		int found = Max( 0, player->inventory.pdas.Num() - 1 ) + player->inventory.videos.Num();
		bonus = Min( found * per, g_logMaxHealthCap.GetInteger() );
	}
	player->inventory.maxHealth = base + bonus;
}

/*
================
idRemasterExplore::LogFound
================
*/
void idRemasterExplore::LogFound( idPlayer *player ) {
	if ( !ExploreActive() || player == NULL || gameLocal.GetFrameNum() <= 10 ) {
		return;		// not for what a level load hands out
	}
	UpdateMaxHealth( player );
	int heal = g_logHealBonus.GetInteger();
	if ( heal > 0 && player->health > 0 && player->health < player->inventory.maxHealth ) {
		player->health = Min( player->health + heal, player->inventory.maxHealth );
	}
}

/*
================
idRemasterExplore::HealthStationPowered
================
*/
bool idRemasterExplore::HealthStationPowered( idPlayer *player ) {
	if ( !ResourcesScaled() || !g_healthStationNeedsPDA.GetBool() || player == NULL || gameLocal.world == NULL ) {	// Code Modification - Default Resources
		return true;
	}
	idStr list = gameLocal.world->spawnArgs.GetString( MAP_PDAS_KEY );
	if ( list.Length() == 0 ) {
		return true;		// a level without a PDA keeps its stations
	}
	int start = 0;
	while ( start < list.Length() ) {
		int end = list.Find( ';', start );
		if ( end < 0 ) {
			end = list.Length();
		}
		idStr name = list.Mid( start, end - start );
		for ( int i = 0; i < player->inventory.pdas.Num(); i++ ) {
			if ( !name.Icmp( player->inventory.pdas[ i ] ) ) {
				return true;
			}
		}
		start = end + 1;
	}
	player->ShowTip( "Health station offline", "Find a PDA in this area to restore its power.", true );
	return false;
}

/*
================
idRemasterExplore::ScaleMonsterHealth
================
*/
void idRemasterExplore::ScaleMonsterHealth( idAI *ai ) {
	if ( !ExploreActive() || ai == NULL ) {
		return;
	}
	if ( idStr::Icmpn( ai->spawnArgs.GetString( "classname" ), "monster_boss", 12 ) == 0 ) {
		if ( g_bossHealthScale.GetFloat() != 1.0f ) {
			ai->health = ScaleAmount( ai->health, g_bossHealthScale.GetFloat() );
		}
		return;
	}
	const float scale = g_monsterHealthScale.GetFloat();
	if ( scale == 1.0f || ai->team == 0 ) {		// team 0: marines, scientists and sentry bots
		return;
	}
	ai->health = Max( 1, ScaleAmount( ai->health, scale ) );
	// tearing, bleeding and limping go by a share of the health in the spawn args
	ai->spawnArgs.SetInt( "health", ai->health );
	if ( ai->spawnArgs.FindKey( "tear_health" ) ) {
		ai->spawnArgs.SetFloat( "tear_health", ai->spawnArgs.GetFloat( "tear_health" ) * scale );
	}
}
// End of Code Modification - Remaster Exploration
