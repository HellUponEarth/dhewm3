/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include "framework/CmdSystem.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Player.h"
#include "Misc.h"
#include "Game_local.h"
#include "VisorDrops.h"

// See VisorDrops.h. The file is the same for Doom 3 and Resurrection of Evil.

static idCVar g_visorBlood( "g_visorBlood", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much blood of close kills splashes onto the visor; it runs, dries and is gone within half a minute (0 = none, needs r_vkVisor)", 0.0f, 4.0f );
static idCVar g_visorWater( "g_visorWater", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much water steam, dripping pipes and diving leave on the visor (0 = none, needs r_vkVisor)", 0.0f, 4.0f );

idVisorDrops visorDrops;

static const float	BLOOD_RANGE			= 72.0f;	// units from the eyes
static const float	STEAM_RANGE			= 56.0f;
static const float	DRIP_RANGE			= 20.0f;	// sideways from the eyes to a drip overhead
static const float	LOOK_RANGE			= 384.0f;	// emitters further away are not remembered
static const int	LOOK_MSEC			= 2000;
static const int	SPLASH_MSEC			= 100;		// the renderer takes few splashes per frame
// Particle effects of id's levels that are water in the air. The level designers named them freely, so this goes by the words
// in the names; an effect that is none of these leaves the visor dry.
static const char *const	STEAM_WORDS[] = { "steam", "spray", "mist", "sprinkler", NULL };
static const char *const	DRIP_WORDS[] = { "drip", "water", "leak", NULL };

/*
====================
idVisorDrops::idVisorDrops
====================
*/
idVisorDrops::idVisorDrops( void ) {
	Clear();
}

/*
====================
idVisorDrops::Clear
====================
*/
void idVisorDrops::Clear( void ) {
	blood = water = 0.0f;
	bloodAt.Set( 0.5f, 0.5f );
	waterAt.Set( 0.5f, 0.5f );
	bloodSpread = 0.2f;
	nextSplash = nextLook = nextDrip = 0;
	headUnder = false;
	emitters.Clear();
}

/*
====================
idVisorDrops::Wearer

	The player whose visor this computer shows, NULL while there is no glass to hit
====================
*/
const idPlayer *idVisorDrops::Wearer( void ) const {
	const idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player || player->health <= 0 || player->spectating || pm_thirdPerson.GetBool() || gameLocal.inCinematic ) {
		return NULL;
	}
	return player;
}

/*
====================
idVisorDrops::OnView

	Where a point of the level is on the player's view, and how near it is: 1 at the eyes, 0 at range. False if it can't hit
	the glass: too far, or behind the player.
====================
*/
bool idVisorDrops::OnView( const idPlayer *player, const idVec3 &origin, float range, idVec2 &at, float &nearness ) const {
	const idVec3 way = origin - player->firstPersonViewOrigin;
	const float distance = way.Length();
	const idMat3 &axis = player->firstPersonViewAxis;
	const float ahead = way * axis[0];
	if ( distance >= range || ( distance > 24.0f && ahead < distance * 0.2f ) ) {
		return false;
	}
	nearness = 1.0f - distance / range;
	// what is nearly at the eyes hits the middle; the view is about as wide as it is deep, and less high
	const float depth = Max( ahead, 16.0f );
	at.x = idMath::ClampFloat( 0.08f, 0.92f, 0.5f - 0.5f * ( way * axis[1] ) / depth );
	at.y = idMath::ClampFloat( 0.08f, 0.92f, 0.5f - 0.85f * ( way * axis[2] ) / depth );
	return true;
}

/*
====================
idVisorDrops::Blood
====================
*/
void idVisorDrops::Blood( const idVec3 &origin, float amount, bloodKind_t kind ) {
	const idPlayer *player = Wearer();
	// The visor has one blood, red. A spider's green blood would need its own film in the renderer's picture.
	if ( !player || kind != BLOOD_RED || amount <= 0.0f || g_visorBlood.GetFloat() <= 0.0f ) {
		return;
	}
	idVec2 at;
	float nearness;
	if ( !OnView( player, origin, BLOOD_RANGE, at, nearness ) ) {
		return;
	}
	const float more = 0.35f * g_visorBlood.GetFloat() * Square( nearness ) * idMath::Sqrt( amount );
	if ( more > blood ) {
		bloodAt = at;
		bloodSpread = 0.1f + 0.3f * nearness;
	}
	blood = Min( blood + more, 3.0f );
}

/*
====================
idVisorDrops::Water
====================
*/
void idVisorDrops::Water( const idVec3 &origin, float strength ) {
	const idPlayer *player = Wearer();
	if ( !player || strength <= 0.0f || g_visorWater.GetFloat() <= 0.0f ) {
		return;
	}
	idVec2 at;
	float nearness;
	if ( !OnView( player, origin, STEAM_RANGE, at, nearness ) ) {
		return;
	}
	const float more = g_visorWater.GetFloat() * nearness * strength;
	if ( more > water ) {
		waterAt = at;
	}
	water = Min( water + more, 3.0f );
}

/*
====================
idVisorDrops::Send
====================
*/
void idVisorDrops::Send( const char *kind, float amount, const idVec2 &at, float spread ) const {
	cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "visorSplash %s %.3f %.3f %.3f %.3f\n", kind, amount, at.x, at.y, spread ) );
}

/*
====================
idVisorDrops::LookForEmitters

	The particle emitters of the level around the player that are steam or dripping water
====================
*/
void idVisorDrops::LookForEmitters( const idPlayer *player ) {
	emitters.Clear();
	const idVec3 &eye = player->firstPersonViewOrigin;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idFuncEmitter::Type ) || ( ent->GetPhysics()->GetOrigin() - eye ).LengthSqr() > Square( LOOK_RANGE ) ) {
			continue;
		}
		idStr model = ent->spawnArgs.GetString( "model" );
		model.ToLower();
		bool wet = false;
		for ( int i = 0; STEAM_WORDS[i] != NULL && !wet; i++ ) {
			wet = model.Find( STEAM_WORDS[i] ) >= 0;
		}
		for ( int i = 0; DRIP_WORDS[i] != NULL && !wet; i++ ) {
			wet = model.Find( DRIP_WORDS[i] ) >= 0;
		}
		if ( wet ) {
			idEntityPtr<idEntity> &ptr = emitters.Alloc();
			ptr = ent;
		}
	}
}

/*
====================
idVisorDrops::ThinkEmitters

	Called ten times a second
====================
*/
void idVisorDrops::ThinkEmitters( const idPlayer *player ) {
	const idVec3 &eye = player->firstPersonViewOrigin;
	for ( int i = 0; i < emitters.Num(); i++ ) {
		idEntity *ent = emitters[i].GetEntity();
		// an emitter that was switched off says when
		if ( ent == NULL || ent->IsHidden() || ent->GetRenderEntity()->shaderParms[SHADERPARM_PARTICLE_STOPTIME] != 0.0f ) {
			continue;
		}
		const idVec3 &origin = ent->GetPhysics()->GetOrigin();
		idStr model = ent->spawnArgs.GetString( "model" );
		model.ToLower();
		bool drip = false;
		for ( int w = 0; DRIP_WORDS[w] != NULL && !drip; w++ ) {
			drip = model.Find( DRIP_WORDS[w] ) >= 0;
		}
		if ( !drip ) {
			// Steam has left its pipe along the emitter's z. The player stands in it anywhere along the first steps of that way.
			const idVec3 &dir = ent->GetPhysics()->GetAxis()[2];
			const float along = idMath::ClampFloat( 0.0f, 96.0f, ( eye - origin ) * dir );
			Water( origin + dir * along, 0.12f );
			continue;
		}
		// a drop falls from overhead now and then, onto the upper part of the glass
		const idVec3 way = origin - eye;
		if ( way.z > 0.0f && way.ToVec2().LengthSqr() < Square( DRIP_RANGE ) && gameLocal.time >= nextDrip ) {
			nextDrip = gameLocal.time + 400 + gameLocal.random.RandomInt( 1600 );
			const float amount = 0.12f * g_visorWater.GetFloat();
			if ( amount > 0.0f ) {
				Send( "water", amount, idVec2( 0.2f + 0.6f * gameLocal.random.RandomFloat(), 0.05f + 0.3f * gameLocal.random.RandomFloat() ), 0.05f );
			}
		}
	}
}

/*
====================
idVisorDrops::Think
====================
*/
void idVisorDrops::Think( void ) {
	const idPlayer *player = Wearer();
	if ( !player || !cvarSystem->GetCVarBool( "r_vkVisor" ) ) {
		blood = water = 0.0f;
		headUnder = false;
		return;
	}
	if ( gameLocal.time < nextSplash ) {
		return;
	}
	nextSplash = gameLocal.time + SPLASH_MSEC;

	if ( g_visorWater.GetFloat() > 0.0f ) {
		// the glass comes up out of water streaming
		const idPhysics *physics = player->GetPhysics();
		const bool under = physics->IsType( idPhysics_Player::Type ) && static_cast<const idPhysics_Player *>( physics )->GetWaterLevel() == WATERLEVEL_HEAD;
		if ( headUnder && !under ) {
			Send( "water", 3.0f * g_visorWater.GetFloat(), idVec2( 0.5f, 0.3f ), 0.6f );
		}
		headUnder = under;
		if ( gameLocal.time >= nextLook ) {
			nextLook = gameLocal.time + LOOK_MSEC;
			LookForEmitters( player );
		}
		ThinkEmitters( player );
	}

	if ( blood > 0.05f ) {
		Send( "blood", blood, bloodAt, bloodSpread );
	}
	// steam beads slowly: what is left over waits for the next time
	if ( water > 0.08f ) {
		Send( "water", water, waterAt, 0.35f );
		water = 0.0f;
	}
	blood = 0.0f;
}
