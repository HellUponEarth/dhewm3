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

#include "sys/platform.h"
#include "renderer/RenderWorld.h"
#include "sound/sound.h"
#include "ai/AI.h"
#include "Player.h"
#include "Light.h"

#include "Game_local.h"
#include "Horror.h"

// Code Modification - Horror Director: Whole file is new. See Horror.h for the description.
// Cost: one walk over the active entities every 0.1 s, one over all entities when a lamp is picked.

static idCVar g_lampFailures( "g_lampFailures", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"lamps buzz and die for a few seconds near unseen monsters and when it has been quiet for too long: "
	"0 = never, 1 = now and then, 2 = twice as often. Lamps that a level's scripts control are left alone", 0.0f, 4.0f );
static idCVar g_fear( "g_fear", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"tells the renderer how hurt and threatened the player is (r_vkFearEffects sets the strength)" );
static idCVar g_inCutscene( "g_inCutscene", "0", CVAR_GAME | CVAR_BOOL, "internal: a cutscene is playing (r_vkCinematicDOF)" );

idHorrorDirector horrorDirector;

static const int	HORROR_CHECK_MSEC		= 100;
static const float	HORROR_AMBUSH_DIST		= 620.0f;	// an unseen monster this close makes a lamp fail
static const float	HORROR_LAMP_NEAR		= 90.0f;	// a lamp right over the player leaves him blind
static const float	HORROR_LAMP_FAR			= 720.0f;
static const float	HORROR_LAMP_OTHER		= 640.0f;	// another lamp must be this close, or the first one only flickers
static const float	HORROR_THREAT_DIST		= 260.0f;

/*
================
idHorrorDirector::idHorrorDirector
================
*/
idHorrorDirector::idHorrorDirector( void ) {
	nextCheck = nextFailure = lastDanger = 0;
	lastHealth = 0;
	threat = fear = 0.0f;
	sentFear = -1.0f;
	sentCutscene = false;
	testLamp = false;
	for ( int i = 0; i < MAX_LAMPS; i++ ) {
		lamps[i].start = lamps[i].dieTime = lamps[i].wakeTime = lamps[i].end = lamps[i].nextChange = 0;
		lamps[i].level = 1.0f;
	}
}

/*
================
idHorrorDirector::Clear
================
*/
void idHorrorDirector::Clear( void ) {
	*this = idHorrorDirector();
	// a level starts calm; the first minute belongs to the level itself
	nextFailure = gameLocal.time + 40000;
	lastDanger = gameLocal.time;
}

/*
================
idHorrorDirector::UpdateLamps
================
*/
void idHorrorDirector::UpdateLamps( void ) {
	for ( int i = 0; i < MAX_LAMPS; i++ ) {
		failingLamp_t &lamp = lamps[i];
		if ( !lamp.end ) {
			continue;
		}
		idLight *light = lamp.light.GetEntity();
		if ( !light || gameLocal.time >= lamp.end || light->IsScripted() ) {
			if ( light ) {
				light->SetFailure( 1.0f );
			}
			lamp.end = 0;
			lamp.light = NULL;
			continue;
		}
		if ( gameLocal.time < lamp.nextChange ) {
			continue;
		}
		if ( gameLocal.time >= lamp.dieTime && gameLocal.time < lamp.wakeTime ) {
			// dead: a last glow in the wire
			lamp.level = 0.03f;
			lamp.nextChange = lamp.wakeTime;
		} else {
			// buzzing: mostly on, with short dips that get deeper towards the end
			const float worse = gameLocal.time < lamp.dieTime ? (float)( gameLocal.time - lamp.start ) / Max( 1, lamp.dieTime - lamp.start ) : 0.8f;
			const bool dip = lamp.level > 0.6f && gameLocal.random.RandomFloat() < 0.35f + 0.5f * worse;
			lamp.level = dip ? gameLocal.random.RandomFloat() * ( 0.6f - 0.4f * worse ) : 0.8f + 0.25f * gameLocal.random.RandomFloat();
			lamp.nextChange = gameLocal.time + ( dip ? 30 : 50 ) + gameLocal.random.RandomInt( dip ? 70 : 220 );
		}
		light->SetFailure( lamp.level );
	}
}

/*
================
idHorrorDirector::IsDeadEnd
================
*/
bool idHorrorDirector::IsDeadEnd( idPlayer *player ) const {
	const idVec3 eye = player->GetEyePosition();
	const idAngles yaw( 0.0f, player->viewAngles.yaw, 0.0f );
	idVec3 forward, right;
	yaw.ToVectors( &forward, &right );
	const idVec3 dirs[3] = { forward, right, -right };
	for ( int i = 0; i < 3; i++ ) {
		trace_t tr;
		gameLocal.clip.TracePoint( tr, eye, eye + dirs[i] * 180.0f, MASK_SOLID, player );
		if ( tr.fraction == 1.0f ) {
			return false;
		}
	}
	return true;
}

/*
================
idHorrorDirector::StartFailure

Picks a lamp the player can see the light of. False when there is none that may fail.
================
*/
bool idHorrorDirector::StartFailure( idPlayer *player ) {
	int slot = -1;
	for ( int i = 0; i < MAX_LAMPS; i++ ) {
		if ( !lamps[i].end ) {
			slot = i;
		}
	}
	if ( slot < 0 ) {
		return false;
	}

	const idVec3 eye = player->GetEyePosition();
	const idVec3 forward = player->viewAngles.ToForward();
	idLight *best = NULL;
	float bestScore = 0.0f;
	int around = 0;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idLight::Type ) ) {
			continue;
		}
		idLight *light = static_cast<idLight *>( ent );
		if ( !light->IsBurning() ) {
			continue;
		}
		idVec3 to = light->GetPhysics()->GetOrigin() - eye;
		const float dist = to.Normalize();
		if ( dist > HORROR_LAMP_FAR || !gameLocal.InPlayerPVS( light ) ) {
			continue;
		}
		around += dist < HORROR_LAMP_OTHER ? 1 : 0;
		if ( dist < HORROR_LAMP_NEAR || !light->MayFail() ) {
			continue;
		}
		bool failing = false;
		for ( int i = 0; i < MAX_LAMPS; i++ ) {
			failing |= lamps[i].end && lamps[i].light.GetEntity() == light;
		}
		if ( failing ) {
			continue;
		}
		// in front is seen best; the corner of the eye will do
		const float score = ( 1.2f + to * forward ) * ( 1.0f - 0.6f * dist / HORROR_LAMP_FAR ) * ( 0.6f + 0.4f * gameLocal.random.RandomFloat() );
		if ( score > bestScore ) {
			bestScore = score;
			best = light;
		}
	}
	gameLocal.DPrintf( "lamps: %d burn around the player, %s\n", around, best ? best->name.c_str() : "none may fail" );
	if ( !best ) {
		return false;
	}

	failingLamp_t &lamp = lamps[slot];
	lamp.light = best;
	lamp.start = gameLocal.time;
	lamp.dieTime = lamp.start + 500 + gameLocal.random.RandomInt( 1300 );
	// the only lamp around flickers but doesn't leave the player in the dark
	const bool dies = around > 1 && gameLocal.random.RandomFloat() < 0.7f;
	lamp.wakeTime = lamp.dieTime + ( dies ? 1500 + gameLocal.random.RandomInt( 2500 ) : 0 );
	lamp.end = lamp.wakeTime + 300 + gameLocal.random.RandomInt( 500 );
	lamp.nextChange = 0;
	lamp.level = 1.0f;

	// the buzz of a broken tube, from an emitter of its own: the lamp's own sound is what some lamps' materials follow
	const idSoundShader *buzz = declManager->FindSound( "breakable_light_flicker_off", false );
	if ( buzz && buzz->GetState() != DS_DEFAULTED && gameSoundWorld ) {
		idSoundEmitter *emitter = gameSoundWorld->AllocSoundEmitter();
		if ( emitter ) {
			soundShaderParms_t parms;
			memset( &parms, 0, sizeof( parms ) );
			parms.minDistance = 1.0f;
			parms.maxDistance = 14.0f;
			parms.volume = -4.0f;
			emitter->UpdateEmitter( best->GetPhysics()->GetOrigin(), 0, &parms );
			emitter->StartSound( buzz, SND_CHANNEL_ANY, gameLocal.random.RandomFloat(), SSF_NO_DUPS );
			best->SetFailureSound( emitter );
		}
	}
	return true;
}

/*
================
idHorrorDirector::UpdateFear
================
*/
void idHorrorDirector::UpdateFear( idPlayer *player ) {
	float wanted = 0.0f;
	if ( g_fear.GetBool() && player->health > 0 && !gameLocal.inCinematic ) {
		const float hurt = idMath::ClampFloat( 0.0f, 1.0f, ( 40.0f - player->health ) / 35.0f );
		wanted = Max( hurt * 0.85f, threat * 0.7f );
		wanted = Min( wanted + 0.3f * Min( hurt, threat ), 1.0f );
	}
	// comes fast, goes slowly
	const float dt = MS2SEC( gameLocal.msec );
	fear += ( wanted - fear ) * Min( dt * ( wanted > fear ? 3.0f : 0.5f ), 1.0f );
	if ( fear < 0.004f && wanted == 0.0f ) {
		fear = 0.0f;
	}
	if ( idMath::Fabs( fear - sentFear ) > 0.01f || ( fear == 0.0f && sentFear != 0.0f ) ) {
		cvarSystem->SetCVarFloat( "r_vkFear", fear );
		sentFear = fear;
	}
	if ( gameLocal.inCinematic != sentCutscene ) {
		g_inCutscene.SetBool( gameLocal.inCinematic );
		sentCutscene = gameLocal.inCinematic;
	}
}

/*
================
idHorrorDirector::RunFrame
================
*/
void idHorrorDirector::RunFrame( idPlayer *player ) {
	if ( gameLocal.isMultiplayer || !player ) {
		return;
	}
	UpdateLamps();
	UpdateFear( player );
	if ( testLamp ) {
		testLamp = false;
		common->Printf( StartFailure( player ) ? "a lamp is failing\n" : "no lamp here may fail\n" );
	}
	if ( gameLocal.time < nextCheck ) {
		return;
	}
	nextCheck = gameLocal.time + HORROR_CHECK_MSEC;

	// who is around: attackers (threat) and those the player hasn't met (a reason for a lamp to fail)
	const idVec3 eye = player->GetEyePosition();
	float unseen = HORROR_AMBUSH_DIST;
	threat = 0.0f;
	for ( idEntity *ent = gameLocal.activeEntities.Next(); ent != NULL; ent = ent->activeNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) || ent->health <= 0 || ent->IsHidden() ) {
			continue;
		}
		const idAI *ai = static_cast<const idAI *>( ent );
		if ( ai->team == player->team ) {
			continue;
		}
		const float dist = ( ai->GetPhysics()->GetOrigin() - eye ).Length();
		if ( ai->GetEnemy() == player ) {
			lastDanger = gameLocal.time;
			threat = Max( threat, idMath::ClampFloat( 0.0f, 1.0f, 1.25f * ( 1.0f - dist / HORROR_THREAT_DIST ) ) );
		} else {
			unseen = Min( unseen, dist );
		}
	}
	if ( player->health < lastHealth ) {
		lastDanger = gameLocal.time;
	}
	lastHealth = player->health;

	const float often = g_lampFailures.GetFloat();
	if ( often <= 0.0f || gameLocal.inCinematic || player->health <= 0 || gameLocal.time < nextFailure ) {
		return;
	}
	// chances per second
	float chance = 0.0f;
	if ( unseen < HORROR_AMBUSH_DIST ) {
		chance = 0.35f;
	} else if ( gameLocal.time - lastDanger > 45000 ) {
		chance = IsDeadEnd( player ) ? 0.12f : 0.04f;
	}
	if ( gameLocal.random.RandomFloat() < chance * often * MS2SEC( HORROR_CHECK_MSEC ) ) {
		const bool started = StartFailure( player );
		// rare enough to stay a surprise
		nextFailure = gameLocal.time + (int)( ( started ? 22000 + gameLocal.random.RandomInt( 35000 ) : 4000 ) / Max( often, 0.25f ) );
	}
}

// End of Code Modification - Horror Director
