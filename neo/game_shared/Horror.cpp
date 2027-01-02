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
#include "framework/DeclEntityDef.h"
#include "renderer/RenderWorld.h"
#include "sound/sound.h"
#include "ai/AI.h"
#include "Player.h"
#include "Light.h"
#include "Mover.h"
#include "WorldSpawn.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "ecs/Ecs.h"
#include "Horror.h"
#include "DeathThroes.h"

// See Horror.h for the description.
// Cost: one walk over the active entities every 0.1 s, one over all entities when a lamp is picked and one twice a
// second for the scares.

static idCVar g_lampFailures( "g_lampFailures", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"lamps buzz and die for a few seconds near unseen monsters and when it has been quiet for too long: "
	"0 = never, 1 = now and then, 2 = twice as often. Lamps that a level's scripts control are left alone", 0.0f, 4.0f );
static idCVar g_fear( "g_fear", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"tells the renderer how hurt and threatened the player is (r_vkFearEffects sets the strength)" );
static idCVar g_inCutscene( "g_inCutscene", "0", CVAR_GAME | CVAR_BOOL, "internal: a cutscene is playing (r_vkCinematicDOF)" );

static idCVar g_scares( "g_scares", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"scares in quiet moments (g_scare*): 0 = never, 1 = about every ten minutes, 2 = twice as often", 0.0f, 4.0f );
static idCVar g_scareClock( "g_scareClock", "", CVAR_GAME | CVAR_ARCHIVE,
	"internal: minutes played, when the next scare is due, when each one was last" );
static idCVar g_showScares( "g_showScares", "0", CVAR_GAME | CVAR_BOOL, "prints what the horror director plans and does" );

static idCVar g_fightPace( "g_fightPace", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"fights follow the player's health and ammunition: pauses between attacks when both run low, sooner attacks when there is "
	"plenty; 0 = monsters attack as often as they like, the original behavior" );

idHorrorDirector horrorDirector;

// what the director knows about a monster that is after the player
typedef struct {
	int			turnStart;			// 0 = it isn't attacking
	int			lastSign;			// last time it was seen attacking
	bool		fired;				// in this turn
	int			waitStart;			// since when it wants to attack and may not, 0 = it doesn't
	int			lastAsked;
	int			seenAttack;			// its lastAttackTime when looked at
	int			nextReachCheck;
	bool		mayWait;			// it can come closer meanwhile
} attacker_t;

static idEcsPool<attacker_t> attackers( "attackers" );

static const int	HORROR_CHECK_MSEC		= 100;
static const float	HORROR_AMBUSH_DIST		= 620.0f;	// an unseen monster this close makes a lamp fail
static const float	HORROR_LAMP_NEAR		= 90.0f;	// a lamp right over the player leaves him blind
static const float	HORROR_LAMP_FAR			= 720.0f;
static const float	HORROR_LAMP_OTHER		= 640.0f;	// another lamp must be this close, or the first one only flickers
static const float	HORROR_THREAT_DIST		= 260.0f;
static const float	HORROR_FIGHT_DIST		= 1500.0f;	// an attacker further away hasn't begun the fight yet, or has lost the player

static const int	SCARE_CHECK_MSEC		= 500;
static const int	SCARE_LEVEL_MSEC		= 90000;	// the start of a level belongs to the level
static const float	SCARE_CALM				= 0.15f;	// tension: half a minute after a fight
static const int	PEACE_FADE_MSEC			= 5000;		// how long the light takes to go when the invasion begins
static const float	PEACE_GAP				= 4.0f;		// minutes without a scare once the invasion has begun
static const float	SCARE_PATIENCE			= 2.5f;		// minutes that a scare may wait for its moment

// strength
static const float	PACE_DESPERATE			= 0.2f;		// longest pauses
static const float	PACE_WELL_OFF			= 0.65f;	// no pauses, the original game's pace
static const float	PACE_STRONG				= 0.75f;	// attacks come sooner
static const float	PACE_FULL_CLIPS			= 4.0f;		// this many full clips are plenty
static const float	PACE_HARM_SEC			= 5.0f;		// how long a hit is remembered
// attacks
static const int	PACE_GAP_MSEC			= 2500;		// from the start of one attack to the next, for a desperate player
static const int	PACE_MAX_WAIT			= 8000;
static const float	PACE_CLOSE_DIST			= 140.0f;	// who stands this close waits less long, it would look foolish
static const int	PACE_CLOSE_WAIT			= 5000;
static const int	PACE_REACH_MSEC			= 500;
static const int	PACE_FORGET_MSEC		= 1000;		// one that hasn't asked for so long has lost sight of the player
static const int	PACE_ASKING_MSEC		= 300;		// one that has asked so lately still wants to
static const int	PACE_AIM_MSEC			= 3500;		// a turn without a shot is over after this
static const int	PACE_OVER_MSEC			= 2000;		// and one with shots this long after the last
static const int	PACE_DONE_MSEC			= 500;		// or sooner, if it doesn't ask for more
static const int	PACE_TURN_MSEC			= 3000;		// gunmen stop firing at a desperate player after this
static const int	PACE_STRIKE_MSEC		= 1500;		// from one strike at a desperate player to the next, whoever strikes
static const int	PACE_LULL_MSEC			= 2500;		// a strong player gets no longer pause
// hunters
static const int	PACE_QUIET_MSEC			= 40000;
static const int	PACE_HUNT_MSEC			= 90000;	// between two, up to twice as long
static const int	PACE_LOOK_MSEC			= 3000;		// how often one is looked for
static const float	PACE_HUNT_DIST			= 1500.0f;
static const float	PACE_HUNT_WAY			= 2500.0f;
static const int	PACE_APART_MSEC			= 30000;	// between a scare and a hunter, either way

/*
====================
idHorrorDirector::idHorrorDirector
====================
*/
idHorrorDirector::idHorrorDirector( void ) {
	nextCheck = nextFailure = lastDanger = 0;
	lastHealth = 0;
	threat = fear = 0.0f;
	sentFear = -1.0f;
	sentCutscene = false;
	testLamp = false;
	begun = allowed = fighting = false;
	peace = true;
	peaceEnd = 0;
	sentPeace = -1.0f;
	company = 0;
	tension = 0.0f;
	levelStart = nextScareCheck = nextPeaceCheck = 0;
	running = wanted = test = -1;
	switchedOn = false;
	strength = 1.0f;
	recentHarm = relief = 0.0f;
	numTurns = nextTurn = nextStrike = lastAttack = lastHurry = nextHunter = hunterSent = scareEnd = 0;
	giveUp = due = written = 0.0f;
	now = 0.0;
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		last[i] = 0.0f;
	}
	for ( int i = 0; i < MAX_LAMPS; i++ ) {
		lamps[i].start = lamps[i].dieTime = lamps[i].wakeTime = lamps[i].end = lamps[i].nextChange = 0;
		lamps[i].level = 1.0f;
	}
}

/*
====================
idHorrorDirector::Clear
====================
*/
void idHorrorDirector::Clear( void ) {
	if ( begun ) {
		WriteClock();
		if ( running >= 0 ) {
			scares[ running ]->Stop();
		}
	}
	*this = idHorrorDirector();
	// a level starts calm; the first minute belongs to the level itself
	nextFailure = gameLocal.time + 40000;
	lastDanger = gameLocal.time;
}

/*
====================
idHorrorDirector::UpdateLamps
====================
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
====================
idHorrorDirector::IsDeadEnd
====================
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
====================
idHorrorDirector::StartFailure

	Picks a lamp the player can see the light of. False when there is none that may fail.
====================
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
====================
idHorrorDirector::UpdateFear
====================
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
====================
idHorrorDirector::RunFrame
====================
*/
void idHorrorDirector::RunFrame( idPlayer *player ) {
	if ( gameLocal.isMultiplayer || !player ) {
		return;
	}
	if ( !begun ) {
		Begin( player );
	}
	WatchPeace();
	UpdatePeaceLight();
	UpdateLamps();
	UpdateFear( player );
	Direct( player );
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
	fighting = false;
	company = 0;
	numTurns = 0;
	UpdateStrength( player );
	for ( idEntity *ent = gameLocal.activeEntities.Next(); ent != NULL; ent = ent->activeNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) || ent->health <= 0 || ent->IsHidden() ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		if ( idFigure::IsFigure( ai ) ) {
			continue;
		}
		const float dist = ( ai->GetPhysics()->GetOrigin() - eye ).Length();
		if ( ai->team == player->team ) {
			company |= dist < 1000.0f ? NOT_ALONE : 0;
			continue;
		}
		if ( IsBoss( ai ) ) {
			company |= BOSS;
		}
		if ( ai->GetEnemy() == player ) {
			lastDanger = gameLocal.time;
			fighting |= dist < HORROR_FIGHT_DIST;
			WatchAttacker( ai );
			threat = Max( threat, idMath::ClampFloat( 0.0f, 1.0f, 1.25f * ( 1.0f - dist / HORROR_THREAT_DIST ) ) );
		} else {
			unseen = Min( unseen, dist );
		}
	}
	if ( player->health < lastHealth ) {
		lastDanger = gameLocal.time;
		fighting = true;
	}
	lastHealth = player->health;
	HurryAttack( player );
	SendHunter( player );

	const float often = g_lampFailures.GetFloat();
	if ( running >= 0 ) {
		return;		// one thing at a time
	}
	if ( often <= 0.0f || peace || gameLocal.inCinematic || player->health <= 0 || gameLocal.time < nextFailure ) {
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

/*
===============================================================================

	The pace of fights

	The monsters' scripts ask the game whether they can hit the player, and attack at once if they can. MayAttack
	answers that question with "not yet" while it isn't their turn. They come closer meanwhile, as they do when
	something is in the way. A turn lasts for the whole attack, and only long bursts are cut short. Those who then
	stand in front of the player strike one after the other, not all at once: MayStrike.

	Nothing can get stuck: nobody waits longer than PACE_MAX_WAIT to shoot, and nobody is kept from appearing,
	moving or dying. All times are milliseconds of game time, not tics.

===============================================================================
*/

/*
====================
idHorrorDirector::IsBoss
====================
*/
bool idHorrorDirector::IsBoss( const idAI *ai ) {
	return idStr::Icmpn( ai->spawnArgs.GetString( "classname" ), "monster_boss", 12 ) == 0;
}

/*
====================
idHorrorDirector::UpdateStrength
====================
*/
void idHorrorDirector::UpdateStrength( idPlayer *player ) {
	// the two guns with the most ammunition count, the others are spares
	float best[ 2 ] = { 0.0f, 0.0f };
	int numGuns = 0;
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		const char *weapon = player->spawnArgs.GetString( va( "def_weapon%d", i ) );
		if ( !( player->inventory.weapons & ( 1 << i ) ) || !weapon[ 0 ] ) {
			continue;
		}
		const idDeclEntityDef *def = gameLocal.FindEntityDef( weapon, false );
		if ( !def ) {
			continue;
		}
		const int clip = def->dict.GetInt( "clipSize" );
		const int perShot = def->dict.GetInt( "ammoRequired" );
		if ( clip <= 0 || perShot <= 0 ) {
			continue;		// fists, flashlight, grenades
		}
#ifdef _D3XP
		const int shots = player->inventory.HasAmmo( weapon, true, player );
#else
		const int shots = player->inventory.HasAmmo( weapon );
#endif
		const float full = shots < 0 ? 1.0f : Min( shots * perShot / ( clip * PACE_FULL_CLIPS ), 1.0f );
		numGuns++;
		if ( full > best[ 0 ] ) {
			best[ 1 ] = best[ 0 ];
			best[ 0 ] = full;
		} else {
			best[ 1 ] = Max( best[ 1 ], full );
		}
	}
	const float ammo = numGuns > 1 ? 0.5f * ( best[ 0 ] + best[ 1 ] ) : best[ 0 ];

	// in Nightmare the health always sinks to 25, which is no reason for mercy
	const float healthy = g_skill.GetInteger() >= 3 ? 40.0f : 100.0f;
	const float health = Min( ( player->health + 0.3f * player->inventory.armor ) / healthy, 1.0f );

	recentHarm *= idMath::Exp( -MS2SEC( HORROR_CHECK_MSEC ) / PACE_HARM_SEC );
	recentHarm += Max( 0, lastHealth - player->health );

	// whatever is worse counts most
	strength = 0.7f * Min( health, ammo ) + 0.15f * ( health + ammo ) - 0.5f * recentHarm / healthy;
	strength = idMath::ClampFloat( 0.0f, 1.0f, strength );
	relief = g_fightPace.GetBool() ? idMath::ClampFloat( 0.0f, 1.0f, ( PACE_WELL_OFF - strength ) / ( PACE_WELL_OFF - PACE_DESPERATE ) ) : 0.0f;
}

/*
====================
idHorrorDirector::MayAttack
====================
*/
bool idHorrorDirector::MayAttack( idAI *ai ) {
	const idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !g_fightPace.GetBool() || gameLocal.isMultiplayer || gameLocal.inCinematic || !player || ai->GetEnemy() != player || IsBoss( ai ) ) {
		return true;
	}
	attacker_t *attacker = attackers.Get( ai->entityNumber );
	if ( !attacker ) {
		attacker = &attackers.Add( ai->entityNumber );
		attacker->seenAttack = ai->lastAttackTime;
	}
	const int time = gameLocal.time;
	if ( attacker->turnStart ) {
		attacker->lastAsked = time;
		return true;		// the scripts go on asking during an attack
	}

	if ( relief > 0.0f ) {
		if ( !attacker->nextReachCheck || time >= attacker->nextReachCheck ) {
			attacker->nextReachCheck = time + PACE_REACH_MSEC;
			// One that can't come closer would give up and look for cover.
			attacker->mayWait = ai->CanReachEnemy();
		}
		const float dist = ( player->GetPhysics()->GetOrigin() - ai->GetPhysics()->GetOrigin() ).Length();
		if ( attacker->mayWait ) {
			if ( !attacker->waitStart || time - attacker->lastAsked > PACE_FORGET_MSEC ) {
				attacker->waitStart = time;
			}
			attacker->lastAsked = time;
			if ( time - attacker->waitStart < ( dist > PACE_CLOSE_DIST ? PACE_MAX_WAIT : PACE_CLOSE_WAIT ) ) {
				const int maxTurns = relief > 0.66f ? 1 : relief > 0.33f ? 2 : 4;
				if ( time < nextTurn || numTurns >= maxTurns ) {
					return false;
				}
				// whoever has waited longest goes first
				for ( int i = 0; i < attackers.Num(); i++ ) {
					const attacker_t &other = attackers[ i ];
					if ( !other.turnStart && other.waitStart && other.waitStart < attacker->waitStart && time - other.lastAsked < PACE_ASKING_MSEC ) {
						return false;
					}
				}
			}
		}
	}

	if ( g_showScares.GetBool() ) {
		gameLocal.Printf( "pace: %d %s attacks, strength %.2f, waited %.1f\n", time, ai->name.c_str(), strength,
			attacker->waitStart ? MS2SEC( time - attacker->waitStart ) : 0.0f );
	}
	attacker->turnStart = attacker->lastSign = attacker->lastAsked = time;
	attacker->fired = false;
	attacker->waitStart = 0;
	numTurns++;
	nextTurn = time + idMath::FtoiFast( relief * PACE_GAP_MSEC * ( 0.8f + 0.4f * gameLocal.random.RandomFloat() ) );
	return true;
}

/*
====================
idHorrorDirector::MayStrike
====================
*/
bool idHorrorDirector::MayStrike( const idAI *ai ) {
	const int time = gameLocal.time;
	if ( relief <= 0.0f || gameLocal.isMultiplayer || gameLocal.inCinematic || ai->GetEnemy() != gameLocal.GetLocalPlayer() || IsBoss( ai ) ) {
		return true;
	}
	if ( time < nextStrike ) {
		return false;
	}
	nextStrike = time + idMath::FtoiFast( relief * PACE_STRIKE_MSEC );
	return true;
}

/*
====================
idHorrorDirector::WatchAttacker

	For everyone who is after the player. Attacks that nobody asked for, like strikes and shots from behind cover, count too.
====================
*/
void idHorrorDirector::WatchAttacker( idAI *ai ) {
	const int time = gameLocal.time;
	attacker_t *attacker = attackers.Get( ai->entityNumber );
	if ( !attacker ) {
		attacker = &attackers.Add( ai->entityNumber );
		attacker->seenAttack = ai->lastAttackTime;
	}
	if ( ai->lastAttackTime != attacker->seenAttack || ai->attack.Length() ) {
		attacker->seenAttack = ai->lastAttackTime;
		attacker->lastSign = time;
		attacker->fired = true;
		lastAttack = time;
		if ( !attacker->turnStart ) {
			nextTurn = Max( nextTurn, time + idMath::FtoiFast( 0.5f * relief * PACE_GAP_MSEC ) );
		}
	}
	if ( attacker->turnStart ) {
		// before the first shot there is a while of drawing back or taking aim
		const int silent = time - attacker->lastSign;
		const bool done = attacker->fired && silent > PACE_DONE_MSEC && time - attacker->lastAsked > PACE_DONE_MSEC;
		if ( done || silent > ( attacker->fired ? PACE_OVER_MSEC : PACE_AIM_MSEC )
			|| ( attacker->fired && ( time - attacker->turnStart ) * relief > PACE_TURN_MSEC ) ) {
			attacker->turnStart = 0;
			nextTurn = Max( nextTurn, time + idMath::FtoiFast( 0.5f * relief * PACE_GAP_MSEC ) );
		} else {
			numTurns++;
		}
	}
}

/*
====================
idHorrorDirector::HurryAttack

	The scripts note in nextAttack when they want to shoot or throw again. Monsters without it only strike or leap.
====================
*/
void idHorrorDirector::HurryAttack( idPlayer *player ) {
	const int time = gameLocal.time;
	if ( !g_fightPace.GetBool() || strength < PACE_STRONG || !fighting || running >= 0 || gameLocal.inCinematic
		|| time - Max( lastAttack, lastHurry ) < PACE_LULL_MSEC ) {
		return;
	}
	const float now = MS2SEC( gameLocal.realClientTime );	// what sys.getTime() gives them
	float *best = NULL;
	float bestDist = HORROR_FIGHT_DIST;
	const idAI *who = NULL;
	for ( int i = 0; i < attackers.Num(); i++ ) {
		idEntity *ent = gameLocal.entities[ attackers.EntityNum( i ) ];
		if ( !ent || !ent->IsType( idAI::Type ) || ent->health <= 0 || ent->IsHidden() || attackers[ i ].turnStart ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		if ( ai->GetEnemy() != player || !ai->AI_ENEMY_VISIBLE || IsBoss( ai ) ) {
			continue;
		}
		float *nextAttack = reinterpret_cast<float *>( ai->scriptObject.GetVariable( "nextAttack", ev_float ) );
		const float dist = ( ai->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).Length();
		if ( nextAttack && *nextAttack > now && dist < bestDist ) {
			best = nextAttack;
			bestDist = dist;
			who = ai;
		}
	}
	if ( !best ) {
		return;
	}
	if ( g_showScares.GetBool() ) {
		gameLocal.Printf( "pace: %d %s attacks %.1f seconds sooner, strength %.2f\n", time, who->name.c_str(), *best - now, strength );
	}
	*best = now;
	lastHurry = time;
}

/*
====================
idHorrorDirector::MayHunt

	A monster that stands or walks about and would come if it heard a shot. Those that a level holds back for a moment
	of its own stay where they are.
====================
*/
bool idHorrorDirector::MayHunt( idAI *ai, idPlayer *player ) const {
	static const char *heldBack[] = {
		"trigger", "walk_on_trigger", "wake_on_attackcone", "ambush", "attack_path", "stay_on_attackpath", "no_sight", "spawner", "hide",
		"teleport", "cinematic", "num_cinematics"
	};
	if ( ai->health <= 0 || ai->IsHidden() || ai->GetEnemy() || ai->AI_ACTIVATED || ai->num_cinematics || ai->IsBound()
		|| ai->team == player->team || idFigure::IsFigure( ai ) || IsBoss( ai ) || !( ai->ReactionTo( player ) & ATTACK_ON_ACTIVATE ) ) {
		return false;
	}
	for ( size_t i = 0; i < sizeof( heldBack ) / sizeof( heldBack[ 0 ] ); i++ ) {
		if ( ai->spawnArgs.GetInt( heldBack[ i ] ) ) {
			return false;
		}
	}
	return !ai->spawnArgs.GetString( "trigger_anim" )[ 0 ] && gameLocal.InPlayerConnectedArea( ai ) && !ai->CanSee( player, false );
}

/*
====================
idHorrorDirector::IsWayOpen

	The map of ways only knows about locked doors. A panel that a script opens later looks open to it, so the way is
	walked along here.
====================
*/
bool idHorrorDirector::IsWayOpen( const idAI *ai, idPlayer *player ) {
	const int	MAX_STEPS = 64;
	const idVec3 up( 0.0f, 0.0f, 24.0f );
	idVec3		goal, at = ai->GetPhysics()->GetOrigin();
	int			goalArea = 0;

	if ( !ai->aas || ai->move.moveType == MOVETYPE_FLY ) {
		return false;
	}
	player->GetAASLocation( ai->aas, goal, goalArea );
	int area = ai->PointReachableAreaNum( at );
	if ( !area || !goalArea ) {
		return false;
	}
	float length = 0.0f;
	for ( int i = 0; i < MAX_STEPS; i++ ) {
		aasPath_t path;
		if ( !ai->PathToGoal( path, area, at, goalArea, goal ) ) {
			return false;
		}
		trace_t tr;
		gameLocal.clip.TracePoint( tr, at + up, path.moveGoal + up, CONTENTS_SOLID, ai );
		if ( tr.fraction < 1.0f && tr.c.entityNum != ENTITYNUM_WORLD ) {
			const idEntity *ent = gameLocal.entities[ tr.c.entityNum ];
			if ( ent && ent->IsType( idMover_Binary::Type ) ? !ent->IsType( idDoor::Type ) : ent && ent->IsType( idMover::Type ) ) {
				return false;
			}
		}
		length += ( path.moveGoal - at ).Length();
		if ( length > PACE_HUNT_WAY ) {
			return false;
		}
		if ( path.moveAreaNum == goalArea || path.moveAreaNum == 0 ) {
			return path.moveAreaNum == goalArea;
		}
		at = path.moveGoal;
		area = path.moveAreaNum;
	}
	return false;
}

/*
====================
idHorrorDirector::SendHunter

	It has been quiet for long and the player is well off: somebody nearby has heard them.
====================
*/
void idHorrorDirector::SendHunter( idPlayer *player ) {
	const int time = gameLocal.time;
	if ( !g_fightPace.GetBool() || time < nextHunter || strength < PACE_STRONG || !allowed || peace || fighting || ( company & BOSS )
		|| gameLocal.inCinematic || player->fl.notarget || !player->IsUndisturbed()
		|| time - lastDanger < PACE_QUIET_MSEC || time - levelStart < SCARE_LEVEL_MSEC ) {
		return;
	}
	// a scare goes first: while it runs, a while after it, and when one is about to come
	if ( running >= 0 || wanted >= 0 || ( scareEnd && time - scareEnd < PACE_APART_MSEC )
		|| ( g_scares.GetFloat() > 0.0f && now > due - 0.5f && now < due + SCARE_PATIENCE ) ) {
		return;
	}
	nextHunter = time + PACE_LOOK_MSEC;

	idAI *best = NULL;
	float bestDist = PACE_HUNT_DIST;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		const float dist = ( ai->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).Length();
		if ( dist > 300.0f && dist < bestDist && MayHunt( ai, player ) && IsWayOpen( ai, player ) ) {
			best = ai;
			bestDist = dist;
		}
	}
	if ( !best ) {
		return;
	}
	if ( g_showScares.GetBool() ) {
		gameLocal.Printf( "pace: %d %s comes looking for the player from %.0f away, strength %.2f\n", time, best->name.c_str(), bestDist, strength );
	}
	best->fl.hasAwakened = true;	// or it sleeps on until the player sees it
	best->Activate( player );
	hunterSent = time;
	nextHunter = time + PACE_HUNT_MSEC + gameLocal.random.RandomInt( PACE_HUNT_MSEC );
}

/*
===============================================================================

	Scares

===============================================================================
*/

/*
====================
idHorrorDirector::LightAt
====================
*/
float idHorrorDirector::LightAt( const idVec3 &point ) {
	float sum = 0.0f;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idLight::Type ) ) {
			continue;
		}
		const float light = static_cast<const idLight *>( ent )->BrightnessAt( point );
		if ( light > 0.01f ) {
			trace_t tr;
			gameLocal.clip.TracePoint( tr, point, ent->GetPhysics()->GetOrigin(), CONTENTS_OPAQUE, ent );
			// lamps often sit inside their own housing
			if ( tr.fraction == 1.0f || ( tr.endpos - ent->GetPhysics()->GetOrigin() ).LengthSqr() < Square( 32.0f ) ) {
				sum += light;
			}
		}
	}
	return sum;
}

/*
====================
idHorrorDirector::Begin

	The first frame of a level, new or loaded. Still behind the loading screen.
====================
*/
void idHorrorDirector::Begin( idPlayer *player ) {
	begun = true;
	levelStart = gameLocal.time;
	ReadClock();
	idFigure::LevelStart( player );
	peace = IsPeace();
	// no monsters, no fear. A map can say no with "noscares" "1" in its worldspawn.
	allowed = !gameLocal.world || !gameLocal.world->spawnArgs.GetBool( "noscares" );
	bool monsters = false;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL && !monsters; ent = ent->spawnNode.Next() ) {
		monsters = ent->IsType( idAI::Type ) && static_cast<idAI *>( ent )->team != 0;
	}
	allowed &= monsters;
	if ( allowed && g_scares.GetFloat() > 0.0f ) {
		for ( int i = 0; i < NUM_SCARES; i++ ) {
			scares[i]->LevelStart();
			if ( running < 0 && scares[i]->Weight() > 0.0f && scares[i]->Resume( player ) ) {
				running = i;
				switchedOn = true;
			}
		}
	}
}

/*
====================
idHorrorDirector::ReadClock
====================
*/
void idHorrorDirector::ReadClock( void ) {
	idLexer src( g_scareClock.GetString(), idStr::Length( g_scareClock.GetString() ), "g_scareClock", LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken token;
	float values[ 2 + NUM_SCARES ];
	int num = 0;
	while ( num < 2 + NUM_SCARES && src.ReadToken( &token ) ) {
		values[ num++ ] = token.type == TT_NUMBER ? token.GetFloatValue() : 0.0f;
	}
	for ( int i = num; i < 2 + NUM_SCARES; i++ ) {
		values[i] = 0.0f;	// a new scare, or a new player
	}
	now = written = values[0];
	due = values[1];
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		last[i] = Min( values[ 2 + i ], values[0] );
	}
	if ( num < 2 || due > now + 60.0f ) {
		due = now + 6.0f + 5.0f * gameLocal.random.RandomFloat();
	}
}

/*
====================
idHorrorDirector::IsPeace

	The stories begin on a base where everything still works, and the first fright belongs to them. Looks at what is in the
	level, not at something noted earlier, so that it is right in a loaded game too.
====================
*/
bool idHorrorDirector::IsPeace( void ) const {
	idStr map = gameLocal.GetMapName();
	map.StripPath();
	map.StripFileExtension();
	if ( !map.Icmp( "mars_city1" ) ) {
		return true;
	}
	if ( !map.Icmp( "mc_underground" ) ) {
		// the level's script swaps these stairs for broken ones when the invasion has begun
		const idEntity *steps = gameLocal.FindEntity( "preinvasion_steps" );
		if ( steps ) {
			return !steps->IsHidden();
		}
	} else if ( map.Icmp( "erebus1" ) ) {
		return false;
	}
	// Resurrection of Evil, or a changed level: until the first enemy has come for the player or is dead
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) || ent->IsHidden() ) {
			continue;
		}
		const idAI *ai = static_cast<const idAI *>( ent );
		if ( ai->team != 0 && !idFigure::IsFigure( ai ) && ( ai->health <= 0 || ai->GetEnemy() ) ) {
			return false;
		}
	}
	return true;
}

/*
====================
idHorrorDirector::WatchPeace
====================
*/
void idHorrorDirector::WatchPeace( void ) {
	if ( !peace || gameLocal.time < nextPeaceCheck ) {
		return;
	}
	nextPeaceCheck = gameLocal.time + SCARE_CHECK_MSEC;
	if ( IsPeace() ) {
		return;
	}
	peace = false;
	peaceEnd = gameLocal.time;
	// Like the start of a level. A scare that was due when an earlier game was left must not come right now.
	levelStart = gameLocal.time;
	due = Max( due, (float)now + PEACE_GAP );
	if ( g_showScares.GetBool() ) {
		gameLocal.Printf( "scare: the peace is over\n" );
	}
}

/*
====================
idHorrorDirector::UpdatePeaceLight

	Tells the renderer how much of the light from before the invasion is left (r_vkPeaceLight). A game that was saved after the
	invasion has no peaceEnd, so it is dark from its first frame.
====================
*/
void idHorrorDirector::UpdatePeaceLight( void ) {
	float light = peace ? 1.0f : 0.0f;
	if ( peaceEnd ) {
		light = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - (float)( gameLocal.time - peaceEnd ) / PEACE_FADE_MSEC );
	}
	if ( light != sentPeace ) {
		cvarSystem->SetCVarFloat( "r_vkPeace", light );
		sentPeace = light;
	}
}

/*
====================
idHorrorDirector::WriteClock

	The engine saves its settings each time one of them changes, so not often.
====================
*/
void idHorrorDirector::WriteClock( void ) {
	idStr text = va( "%.2f %.2f", now, due );
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		text += va( " %.2f", last[i] );
	}
	g_scareClock.SetString( text );
	written = now;
}

/*
====================
idHorrorDirector::UpdateTension
====================
*/
void idHorrorDirector::UpdateTension( idPlayer *player ) {
	const float dt = MS2SEC( gameLocal.msec );
	if ( fighting ) {
		// a long fight needs a longer rest
		tension = Min( Max( tension, 0.5f ) + 0.05f * dt, 2.0f );
	} else {
		tension *= idMath::Exp( -dt / 15.0f );
	}
	if ( player->AI_ATTACK_HELD ) {
		tension = Max( tension, 0.4f );		// swings and shots at nothing count as nerves
	}
}

/*
====================
idHorrorDirector::IsQuiet
====================
*/
bool idHorrorDirector::IsQuiet( idPlayer *player ) const {
	if ( fighting || tension > SCARE_CALM || company || gameLocal.time - levelStart < SCARE_LEVEL_MSEC
		|| ( hunterSent && gameLocal.time - hunterSent < PACE_APART_MSEC ) ) {
		return false;
	}
	for ( int i = 0; i < MAX_LAMPS; i++ ) {
		if ( lamps[i].end ) {
			return false;
		}
	}
	return player->IsUndisturbed() && player->GetPhysics()->HasGroundContacts();
}

/*
====================
idHorrorDirector::Readiness

	0 = not yet or switched off
====================
*/
float idHorrorDirector::Readiness( int scare ) const {
	const float rest = scares[ scare ]->Rest() / Max( g_scares.GetFloat(), 0.25f );
	// the first time comes earlier, but the rare ones aren't for the first minutes of a game
	const bool never = last[ scare ] <= 0.0f;
	const float since = never ? now : now - last[ scare ];
	if ( since < rest * ( never ? 0.4f : 1.0f ) ) {
		return 0.0f;
	}
	return scares[ scare ]->Weight() * idMath::ClampFloat( 1.0f, 4.0f, never ? 2.0f : since / Max( rest, 1.0f ) );
}

/*
====================
idHorrorDirector::PickScare

	The longer ago the likelier, never one that has been a short while ago.
====================
*/
int idHorrorDirector::PickScare( void ) const {
	float chance[ NUM_SCARES ], sum = 0.0f;
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		chance[i] = i == wanted || scares[i]->First() ? 0.0f : Readiness( i );
		sum += chance[i];
	}
	float pick = gameLocal.random.RandomFloat() * sum;
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		if ( chance[i] > 0.0f && ( pick -= chance[i] ) <= 0.0f ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idHorrorDirector::Plan

	When the next one is due. Now and then nothing happens for a very long time.
====================
*/
void idHorrorDirector::Plan( bool missed ) {
	float gap = missed ? 2.0f : 5.0f + 9.0f * gameLocal.random.RandomFloat();
	if ( !missed && gameLocal.random.RandomFloat() < 0.25f ) {
		gap *= 2.0f;
	}
	due = now + gap / Max( g_scares.GetFloat(), 0.25f );
	WriteClock();
}

/*
====================
idHorrorDirector::Direct
====================
*/
void idHorrorDirector::Direct( idPlayer *player ) {
	// without the director a body jerks up when its own clock says so
	deathThroes.SetDirected( peace || ( allowed && g_scares.GetFloat() > 0.0f ) );
	if ( peace && test < 0 && running < 0 ) {
		return;		// the minutes don't count either
	}
	if ( !allowed || ( g_scares.GetFloat() <= 0.0f && test < 0 && running < 0 ) ) {
		return;
	}
	now += MS2SEC( gameLocal.msec ) / 60.0;
	UpdateTension( player );

	if ( running >= 0 ) {
		idScare *scare = scares[ running ];
		if ( player->health <= 0 || gameLocal.inCinematic || ( fighting && scare->EndsInFight() )
			|| ( switchedOn && !IsOn( running ) ) ) {
			scare->Stop();
		} else if ( scare->Run( player ) ) {
			return;
		}
		if ( g_showScares.GetBool() ) {
			gameLocal.Printf( "scare: %s is over%s\n", scare->Name(), scare->Missed() ? ", not seen" : "" );
		}
		running = -1;
		scareEnd = gameLocal.time;
		Plan( scare->Missed() );
		return;
	}

	if ( gameLocal.time < nextScareCheck ) {
		return;
	}
	nextScareCheck = gameLocal.time + SCARE_CHECK_MSEC;
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		if ( scares[i]->Weight() > 0.0f || test == i ) {
			scares[i]->Watch( player );
		}
	}
	if ( now - written > 5.0f ) {
		WriteClock();
	}

	int next = test;
	if ( test < 0 ) {
		if ( now < due || !IsQuiet( player ) ) {
			return;
		}
		for ( int i = 0; i < NUM_SCARES; i++ ) {
			if ( scares[i]->First() && Readiness( i ) > 0.0f && scares[i]->Start( player ) ) {
				Started( i );
				return;
			}
		}
		if ( wanted < 0 || now > giveUp ) {
			const int pick = PickScare();
			if ( pick < 0 && wanted < 0 ) {
				return;
			}
			wanted = pick >= 0 ? pick : wanted;
			giveUp = now + SCARE_PATIENCE;
			if ( g_showScares.GetBool() ) {
				gameLocal.Printf( "scare: waiting for a moment for %s\n", scares[ wanted ]->Name() );
			}
		}
		next = wanted;
	}
	if ( scares[ next ]->Start( player ) ) {
		Started( next );
	}
}

/*
====================
idHorrorDirector::IsOn
====================
*/
bool idHorrorDirector::IsOn( int scare ) {
	return g_scares.GetFloat() > 0.0f && scares[ scare ]->Weight() > 0.0f;
}

/*
====================
idHorrorDirector::Started
====================
*/
void idHorrorDirector::Started( int scare ) {
	if ( g_showScares.GetBool() || test >= 0 ) {
		gameLocal.Printf( "scare: %s\n", scares[ scare ]->Name() );
	}
	running = scare;
	switchedOn = IsOn( scare );
	last[ scare ] = now;
	wanted = test = -1;
	// at once: a savegame loaded in the middle of it must not bring it again
	Plan( false );
}

/*
====================
idHorrorDirector::PlayerStepped
====================
*/
void idHorrorDirector::PlayerStepped( idPlayer *player, const idSoundShader *sound ) {
	if ( running >= 0 ) {
		scares[ running ]->PlayerStepped( player, sound );
	}
}

/*
====================
idHorrorDirector::TestScare
====================
*/
void idHorrorDirector::TestScare( const char *name, const char *how ) {
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		if ( !idStr::Icmp( name, scares[i]->Name() ) ) {
			if ( running >= 0 ) {
				scares[ running ]->Stop();
				running = -1;
			}
			scares[i]->Choose( how );
			allowed = true;
			test = i;
			return;
		}
	}
	PrintState();
}

/*
====================
idHorrorDirector::PrintState
====================
*/
void idHorrorDirector::PrintState( void ) const {
	gameLocal.Printf( "%.1f minutes played, next scare due in %.1f, tension %.2f%s%s\n", now, Max( 0.0, due - now ), tension,
		peace ? ", none before the invasion" : allowed ? "" : ", none on this level", running >= 0 ? va( ", running: %s", scares[ running ]->Name() ) : "" );
	gameLocal.Printf( "pace of fights %s: strength %.2f, relief %.2f, %d attacking\n", g_fightPace.GetBool() ? "on" : "off", strength, relief, numTurns );
	for ( int i = 0; i < NUM_SCARES; i++ ) {
		gameLocal.Printf( "  %-10s %s\n", scares[i]->Name(), scares[i]->Weight() <= 0.0f ? "off" :
			last[i] <= 0.0f ? "never yet" : va( "%.1f minutes ago", now - last[i] ) );
	}
}
