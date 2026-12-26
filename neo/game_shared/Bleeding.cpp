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

/*
===============================================================================

	idBleeding: blood loss as damage over time, see Bleeding.h.

	How deadly:		g_bleedDamage, g_bleedTime, g_bleedLimb
	Who bleeds:		CanBleed

===============================================================================
*/

#include "sys/platform.h"
#include "gamesys/SysCvar.h"

#include "Game_local.h"
#include "Gore.h"
#include "Actor.h"
#include "Player.h"
#include "ai/AI.h"
#include "Bleeding.h"

static idCVar g_bleedDamage( "g_bleedDamage", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"blood an enemy loses after a hit, as a share of the hit's damage: enemies bleed to death (0 = original, no bleeding)", 0.0f, 5.0f );
static idCVar g_bleedTime( "g_bleedTime", "14", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"seconds a wound costs an enemy blood; most of it is lost in the first third", 1.0f, 120.0f );
static idCVar g_bleedLimb( "g_bleedLimb", "0.6", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"blood an enemy loses when a limb comes off, as a share of its full health (needs g_bleedDamage above 0)", 0.0f, 5.0f );

idBleeding bleeding;

static const char *	BLEED_KEY = "remaster_bleeding";	// "<blood> <lost> <joint>"
static const int	BLEED_STEP = 250;					// ms; health is a whole number, no need to do this every frame

/*
================
idBleeding::Clear
================
*/
void idBleeding::Clear( void ) {
	bleeders.Clear();
	nextTime = 0;
	lastTime = 0;
}

/*
================
idBleeding::CanBleed
================
*/
bool idBleeding::CanBleed( idActor *actor ) {
	if ( g_bleedDamage.GetFloat() <= 0.0f || gameLocal.isMultiplayer || !actor || actor->health <= 0 || actor->finalBoss ||
		!actor->IsType( idAI::Type ) || !actor->spawnArgs.GetBool( "bleed" ) || !actor->spawnArgs.GetBool( "bleed_damage", "1" ) || idGoreManager::BloodOf( actor ) == BLOOD_NONE ) {
		return false;
	}
	const idPlayer *player = gameLocal.GetLocalPlayer();
	return player && actor->team != player->team;
}

/*
================
idBleeding::Find
================
*/
idBleeding::bleeder_t &idBleeding::Find( idActor *actor ) {
	for ( int i = 0; i < bleeders.Num(); i++ ) {
		if ( bleeders[i].actor.GetEntity() == actor ) {
			return bleeders[i];
		}
	}
	bleeder_t &b = bleeders.Alloc();
	b.actor = actor;
	b.attacker = NULL;
	b.location = INVALID_JOINT;
	b.blood = 0.0f;
	b.lost = 0.0f;
	return b;
}

/*
================
idBleeding::Store

For savegames, at every change: the game can be saved right after a hit.
================
*/
void idBleeding::Store( idActor *actor, const bleeder_t &b ) {
	actor->spawnArgs.Set( BLEED_KEY, va( "%f %f %d", b.blood, b.lost, b.location ) );
}

/*
================
idBleeding::Hit
================
*/
void idBleeding::Hit( idActor *actor, idEntity *attacker, int damage, int location ) {
	// splash damage and falls have no joint, and leave no wound to bleed from
	if ( damage <= 0 || location == INVALID_JOINT || !CanBleed( actor ) ) {
		return;
	}
	bleeder_t &b = Find( actor );
	b.attacker = attacker;
	b.location = location;
	b.blood += damage * g_bleedDamage.GetFloat();
	Store( actor, b );
	if ( g_debugDamage.GetBool() ) {
		gameLocal.Printf( "Bleeding: '%s' health %d, loses %.0f more\n", actor->name.c_str(), actor->health, b.blood );
	}
}

/*
================
idBleeding::LimbLost
================
*/
void idBleeding::LimbLost( idActor *actor ) {
	if ( g_bleedLimb.GetFloat() <= 0.0f || !CanBleed( actor ) ) {
		return;
	}
	bleeder_t &b = Find( actor );
	b.blood += Max( actor->spawnArgs.GetInt( "health", "100" ), 1 ) * g_bleedLimb.GetFloat();
	Store( actor, b );
}

/*
================
idBleeding::Bleed

Returns false once this enemy is done bleeding.
================
*/
bool idBleeding::Bleed( bleeder_t &b, float share ) {
	idEntity *ent = b.actor.GetEntity();
	if ( !ent ) {
		return false;
	}
	idActor *actor = static_cast<idActor *>( ent );
	if ( !CanBleed( actor ) ) {
		actor->spawnArgs.Delete( BLEED_KEY );
		return false;
	}
	// scripts make monsters untouchable or hide them for a while: that must not kill them
	if ( !actor->fl.takedamage || actor->IsHidden() ) {
		return true;
	}

	float loss = b.blood * share;
	bool last = false;
	if ( b.blood - loss < 0.5f ) {
		loss = b.blood;
		last = true;
	}
	b.blood -= loss;
	b.lost += loss;
	// the epsilon keeps 14 * 0.5 from ending as 6.99999
	const int points = (int)( b.lost + ( last ? 0.5f : 0.001f ) );
	b.lost -= points;

	if ( points > 0 ) {
#ifdef _D3XP
		SetTimeState ts( actor->timeGroup );
#endif
		actor->health -= points;
#ifdef _D3XP
		// scripts keep some monsters alive with this
		if ( actor->damageCap >= 0 && actor->health < actor->damageCap ) {
			actor->health = actor->damageCap;
		}
#endif
		if ( actor->health <= 0 ) {
			// not below 0: the body stays whole
			actor->health = 0;
			// after loading a game nobody is on record: monsters bleed because of the player
			idEntity *attacker = b.attacker.GetEntity();
			if ( !attacker ) {
				attacker = gameLocal.GetLocalPlayer();
			}
			if ( g_debugDamage.GetBool() ) {
				gameLocal.Printf( "Bleeding: '%s' bled to death\n", actor->name.c_str() );
			}
			actor->spawnArgs.Delete( BLEED_KEY );
			actor->Killed( attacker, attacker, points, vec3_origin, b.location );
			return false;
		}
	}
	if ( last ) {
		actor->spawnArgs.Delete( BLEED_KEY );
		return false;
	}
	Store( actor, b );
	return true;
}

/*
================
idBleeding::Think
================
*/
void idBleeding::Think( void ) {
	// time starts anew with every map and every loaded game
	if ( lastTime == 0 || gameLocal.time < lastTime ) {
		nextTime = 0;
		lastTime = gameLocal.time;
	}
	if ( bleeders.Num() == 0 || gameLocal.inCinematic ) {
		lastTime = gameLocal.time;
		nextTime = gameLocal.time + BLEED_STEP;
		return;
	}
	if ( gameLocal.time < nextTime ) {
		return;
	}
	const float seconds = MS2SEC( Min( gameLocal.time - lastTime, 4 * BLEED_STEP ) );
	lastTime = gameLocal.time;
	nextTime = gameLocal.time + BLEED_STEP;

	// 95% of the blood is lost within g_bleedTime, fast at first: wounds add up without a timer for each
	const float share = 1.0f - idMath::Exp( -3.0f * seconds / Max( g_bleedTime.GetFloat(), 0.1f ) );
	for ( int i = bleeders.Num() - 1; i >= 0; i-- ) {
		// a copy: a death runs game code that may wound somebody else and move the list
		bleeder_t b = bleeders[i];
		const bool more = Bleed( b, share );
		if ( more ) {
			bleeders[i] = b;
		} else {
			bleeders.RemoveIndex( i );
		}
	}
}

/*
================
idBleeding::Restore
================
*/
void idBleeding::Restore( idActor *actor ) {
	float blood = 0.0f, lost = 0.0f;
	int location = INVALID_JOINT;
	const char *saved = actor->spawnArgs.GetString( BLEED_KEY );
	if ( !saved[0] || sscanf( saved, "%f %f %d", &blood, &lost, &location ) != 3 || blood <= 0.0f ) {
		return;
	}
	bleeder_t &b = Find( actor );
	b.blood = blood;
	b.lost = lost;
	b.location = location;
}
