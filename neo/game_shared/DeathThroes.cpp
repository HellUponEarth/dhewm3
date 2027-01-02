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
#include "framework/DeclManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "ai/AI.h"
#include "Tear.h"
#include "GoreSounds.h"
#include "DeathThroes.h"

static idCVar g_slowDeath( "g_slowDeath", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many enemies die slowly, twitching and reaching out (0 = none, 1 = all that are still in one piece)", 0.0f, 1.0f );
static idCVar g_slowDeathTime( "g_slowDeathTime", "7", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"seconds a slow death takes", 1.0f, 30.0f );
static idCVar g_corpseTwitch( "g_corpseTwitch", "0.05", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many bodies have one spasm when the player walks past (0 = none, 1 = all)", 0.0f, 1.0f );
static idCVar g_corpseScare( "g_corpseScare", "60", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"about every how many minutes of play a dead body jerks up at the player with a scream (0 = never); does no damage", 0.0f, 600.0f );
static idCVar g_corpseScarePlayed( "g_corpseScarePlayed", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"seconds played since the last body jerked up, counted by the game" );

static const int	MAX_DYING		= 6;		// each keeps a ragdoll awake
static const int	FALL_TIME		= 700;		// it drops first
static const float	REACH_DIST		= 150.0f;
static const float	WALK_PAST_DIST	= 100.0f;
static const int	LOOK_TIME		= 250;
static const int	TWITCH_TIME		= 450;
static const int	SCARE_RISE		= 450;
static const int	SCARE_TIME		= 1150;
static const float	SCARE_NEAR		= 75.0f;	// closer and it would come up inside the player
static const float	SCARE_FAR		= 135.0f;
static const float	SCARE_GAP		= 45.0f;	// it never comes closer to the player than this
static const int	SCARE_CALM		= 8000;		// since the player was hurt
static const char *	PASSED_KEY		= "death_passed";	// the player walked past already: one chance per body

idDeathThroes deathThroes;

/*
====================
idDeathThroes::Clear
====================
*/
void idDeathThroes::Clear( void ) {
	throes.Clear();
	nextLook = 0;
	playedMsec = 0;
}

/*
====================
idDeathThroes::FindLimbs

	False when the monster has no such ragdoll, or is not whole enough: the head and an arm have to be there.
====================
*/
bool idDeathThroes::FindLimbs( idAI *body, limbs_t &limbs ) const {
	if ( !body->af.IsActive() || body->IsHidden() ) {
		return false;
	}
	const idAnimator &animator = body->animator;
	struct part_t {
		jointHandle_t	joint;
		int *			num;
	} parts[9] = {
		{ idWoundReact::FindJoint( animator, "", "Hips Waist Body" ), &limbs.hips },
		{ idWoundReact::FindJoint( animator, "", "Chest Spine2 Spine1 Spine spine_1" ), &limbs.chest },
		{ idWoundReact::FindJoint( animator, "", "Head Neck Loneck neckcontrol head_FK" ), &limbs.head },
		{ idWoundReact::FindJoint( animator, "L", "uparm" ), &limbs.upperArm[LEFT] },
		{ idWoundReact::FindJoint( animator, "R", "uparm" ), &limbs.upperArm[RIGHT] },
		{ idWoundReact::FindJoint( animator, "L", "hand wrist" ), &limbs.hand[LEFT] },
		{ idWoundReact::FindJoint( animator, "R", "hand wrist" ), &limbs.hand[RIGHT] },
		{ idWoundReact::FindJoint( animator, "L", "ankle ankle_r foot" ), &limbs.foot[LEFT] },
		{ idWoundReact::FindJoint( animator, "R", "ankle ankle_r foot" ), &limbs.foot[RIGHT] }
	};
	for ( int i = 0; i < 9; i++ ) {
		*parts[i].num = parts[i].joint == INVALID_JOINT || tearManager.IsCutOff( body, parts[i].joint ) ? -1 : body->af.BodyForClipModelId( JOINT_HANDLE_TO_CLIPMODEL_ID( parts[i].joint ) );
	}
	// zombies wear their head as an entity of its own
	const idAFAttachment *head = body->head.GetEntity();
	return limbs.hips >= 0 && limbs.chest >= 0 && limbs.head >= 0 && ( !head || !head->IsHidden() ) &&
		( limbs.hand[LEFT] >= 0 || limbs.hand[RIGHT] >= 0 );
}

/*
====================
idDeathThroes::Resting
====================
*/
bool idDeathThroes::Resting( idAI *body ) const {
	return body->af.IsActive() && body->GetAFPhysics()->IsAtRest();
}

/*
====================
idDeathThroes::Seen

	The body is in front of the player and nothing is in between. minDot is the cosine of the angle.
====================
*/
bool idDeathThroes::Seen( idPlayer *player, idAI *body, float minDot ) const {
	const idVec3 eye = player->GetEyePosition();
	const idVec3 spot = body->GetPhysics()->GetOrigin() + idVec3( 0.0f, 0.0f, 12.0f );
	idVec3 way = spot - eye;
	way.Normalize();
	if ( way * player->viewAngles.ToForward() < minDot ) {
		return false;
	}
	trace_t trace;
	gameLocal.clip.TracePoint( trace, eye, spot, MASK_OPAQUE, player );
	return trace.fraction >= 1.0f || gameLocal.GetTraceEntity( trace ) == body;
}

/*
====================
idDeathThroes::Start
====================
*/
idDeathThroes::throes_t &idDeathThroes::Start( idAI *body, kind_t kind, int msec ) {
	for ( int i = 0; i < throes.Num(); i++ ) {
		if ( throes[i].body.GetEntity() == body ) {
			throes.RemoveIndex( i-- );
		}
	}
	throes_t &t = throes.Alloc();
	t.body = body;
	t.kind = kind;
	t.startTime = gameLocal.time;
	t.endTime = gameLocal.time + msec;
	t.nextTwitch = gameLocal.time;
	t.reachSide = -1;
	t.gasped = false;
	t.base = body->GetPhysics()->GetOrigin();
	t.way.Zero();
	t.reach = 0.0f;
	for ( int i = 0; i < MAX_JERKS; i++ ) {
		t.jerks[i].num = -1;
		t.jerks[i].endTime = 0;
	}
	return t;
}

/*
====================
idDeathThroes::Killed
====================
*/
void idDeathThroes::Killed( idAI *body, int location ) {
	limbs_t limbs;
	if ( gameLocal.isMultiplayer || gameLocal.random.RandomFloat() >= g_slowDeath.GetFloat() || !body->spawnArgs.GetBool( "slow_death", "1" ) ||
		idStr::Icmp( body->GetDamageGroup( location ), "head" ) == 0 || !FindLimbs( body, limbs ) ) {
		return;
	}
	int dying = 0;
	for ( int i = 0; i < throes.Num(); i++ ) {
		dying += throes[i].kind == DYING;
	}
	if ( dying >= MAX_DYING ) {
		return;
	}
	const float seconds = g_slowDeathTime.GetFloat() * ( 0.6f + 0.8f * gameLocal.random.RandomFloat() );
	throes_t &t = Start( body, DYING, FALL_TIME + SEC2MS( seconds ) );
	t.nextTwitch = t.startTime + FALL_TIME;
	if ( gameLocal.random.RandomFloat() < 0.6f ) {
		t.reachSide = gameLocal.random.RandomInt( SIDES );
		if ( limbs.hand[t.reachSide] < 0 || limbs.upperArm[t.reachSide] < 0 ) {
			t.reachSide ^= 1;
		}
	}
}

/*
====================
idDeathThroes::Jerk

	A muscle pulls this body of the ragdoll up and to a side for a moment. One push would not do: the joints and the floor
	swallow it within the frame.
====================
*/
void idDeathThroes::Jerk( throes_t &t, idAI *body, int num, float speed ) {
	if ( num < 0 ) {
		return;
	}
	idVec3 way( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), 0.8f + 0.8f * gameLocal.random.RandomFloat() );
	way.Normalize();
	jerk_t *jerk = &t.jerks[0];
	for ( int i = 1; i < MAX_JERKS && jerk->num != num; i++ ) {
		if ( t.jerks[i].num == num || t.jerks[i].endTime < jerk->endTime ) {
			jerk = &t.jerks[i];
		}
	}
	jerk->num = num;
	jerk->endTime = gameLocal.time + 50 + gameLocal.random.RandomInt( 50 );
	jerk->velocity = way * speed;
}

/*
====================
idDeathThroes::Pull

	Every frame, for the jerks that still go on.
====================
*/
void idDeathThroes::Pull( throes_t &t, idAI *body ) {
	idPhysics_AF *physics = body->GetAFPhysics();
	for ( int i = 0; i < MAX_JERKS; i++ ) {
		if ( gameLocal.time < t.jerks[i].endTime && t.jerks[i].num < physics->GetNumBodies() ) {
			physics->GetBody( t.jerks[i].num )->SetLinearVelocity( t.jerks[i].velocity );
		}
	}
}

/*
====================
idDeathThroes::Dying

	False when it is over. The strength goes out of everything towards the end.
====================
*/
bool idDeathThroes::Dying( throes_t &t, idAI *body, idPlayer *player ) {
	const int age = gameLocal.time - t.startTime;
	if ( age < FALL_TIME ) {
		return true;
	}
	limbs_t limbs;
	// shot to pieces on the floor
	if ( gameLocal.time >= t.endTime || !FindLimbs( body, limbs ) ) {
		return false;
	}
	const float left = 1.0f - (float)( age - FALL_TIME ) / ( t.endTime - t.startTime - FALL_TIME );
	idPhysics_AF *physics = body->GetAFPhysics();
	physics->Activate();

	if ( gameLocal.time >= t.nextTwitch ) {
		// longer pauses the closer it gets
		t.nextTwitch = gameLocal.time + 90 + gameLocal.random.RandomInt( 300 + (int)( 900.0f * ( 1.0f - left ) ) );
		const int side = gameLocal.random.RandomInt( SIDES );
		const float speed = 60.0f + 80.0f * left;
		switch ( gameLocal.random.RandomInt( 6 ) ) {
			case 0:		Jerk( t, body, limbs.foot[side], speed ); break;
			case 1:		Jerk( t, body, limbs.head, speed * 0.6f ); break;
			case 2:		Jerk( t, body, limbs.upperArm[side], speed * 0.6f ); break;
			default:	Jerk( t, body, limbs.hand[side], speed ); break;
		}
	}
	Pull( t, body );
	// the last breaths
	idAFBody *chest = physics->GetBody( limbs.chest );
	const float breath = idMath::Sin( MS2SEC( age ) * 7.0f );
	if ( breath > 0.0f ) {
		chest->SetLinearVelocity( chest->GetLinearVelocity() + idVec3( 0.0f, 0.0f, breath * left * 30.0f ) );
	}
	if ( t.reachSide < 0 || left < 0.3f || !player || player->health <= 0 || limbs.hand[t.reachSide] < 0 || limbs.upperArm[t.reachSide] < 0 ) {
		return true;
	}
	idAFBody *hand = physics->GetBody( limbs.hand[t.reachSide] );
	const idVec3 shoulder = physics->GetBody( limbs.upperArm[t.reachSide] )->GetWorldOrigin();
	idVec3 way = player->GetPhysics()->GetOrigin() + idVec3( 0.0f, 0.0f, 50.0f ) - shoulder;
	if ( way.Normalize() > REACH_DIST ) {
		return true;
	}
	if ( !t.gasped ) {
		t.gasped = true;
		Gasp( body );
	}
	// the arm only gets as long as it is: the joints hold the hand back
	const float grip = Min( left * 1.6f, 1.0f );
	idVec3 pull = ( shoulder + way * 22.0f - hand->GetWorldOrigin() ) * 9.0f;
	pull.Truncate( 160.0f );
	pull.z += 6.0f * idMath::Sin( MS2SEC( gameLocal.time ) * 43.0f );		// trembling
	hand->SetLinearVelocity( hand->GetLinearVelocity() + ( pull - hand->GetLinearVelocity() ) * grip );
	// the arm reaches, the body stays where it fell
	for ( int i = 0; i < 2; i++ ) {
		idAFBody *torso = physics->GetBody( i ? limbs.hips : limbs.chest );
		torso->SetLinearVelocity( idVec3( 0.0f, 0.0f, torso->GetLinearVelocity().z ) );
	}
	return true;
}

/*
====================
idDeathThroes::Twitch

	One spasm. The muscles of the ragdoll pull it back to the way it lay.
====================
*/
void idDeathThroes::Twitch( throes_t &t, idAI *body ) {
	limbs_t limbs;
	if ( !FindLimbs( body, limbs ) ) {
		return;
	}
	body->GetAFPhysics()->Activate();
	Pull( t, body );
	if ( gameLocal.time < t.nextTwitch ) {
		return;
	}
	t.nextTwitch = gameLocal.time + 130 + gameLocal.random.RandomInt( 90 );
	for ( int i = 0; i < SIDES; i++ ) {
		Jerk( t, body, limbs.hand[i], 130.0f );
		Jerk( t, body, limbs.upperArm[i], 70.0f );
		Jerk( t, body, limbs.foot[i], 90.0f );
	}
	Jerk( t, body, limbs.head, 60.0f );
	Jerk( t, body, limbs.chest, 80.0f );
}

/*
====================
idDeathThroes::Scare

	The body is pulled up by hips, chest, head and hands as if by strings, and let go.
====================
*/
void idDeathThroes::Scare( throes_t &t, idAI *body ) {
	limbs_t limbs;
	if ( !FindLimbs( body, limbs ) ) {
		t.endTime = gameLocal.time;		// it fell apart
		return;
	}
	idPhysics_AF *physics = body->GetAFPhysics();
	physics->Activate();
	const float rise = Min( (float)( gameLocal.time - t.startTime ) / SCARE_RISE, 1.0f );
	const idVec3 side = t.way.Cross( idVec3( 0.0f, 0.0f, 1.0f ) );
	const float shake = idMath::Sin( MS2SEC( gameLocal.time ) * 60.0f ) * 1.5f;
	const struct {
		int				num;
		float			ahead, up, right;
	} strings[5] = {
		{ limbs.hips, 0.3f, 20.0f, 0.0f },
		{ limbs.chest, 0.75f, 42.0f, shake },
		{ limbs.head, 1.0f, 56.0f, -shake },
		{ limbs.hand[LEFT], 1.45f, 50.0f, -9.0f },
		{ limbs.hand[RIGHT], 1.45f, 46.0f, 9.0f }
	};
	for ( int i = 0; i < 5; i++ ) {
		if ( strings[i].num < 0 ) {
			continue;
		}
		idAFBody *part = physics->GetBody( strings[i].num );
		const idVec3 goal = t.base + ( t.way * ( strings[i].ahead * t.reach ) + idVec3( 0.0f, 0.0f, strings[i].up ) ) * rise + side * strings[i].right;
		idVec3 velocity = ( goal - part->GetWorldOrigin() ) * 14.0f;
		velocity.Truncate( 420.0f );
		part->SetLinearVelocity( velocity );
	}
}

/*
====================
idDeathThroes::ScareNow
====================
*/
bool idDeathThroes::ScareNow( idAI *body ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	limbs_t limbs;
	if ( gameLocal.isMultiplayer || !player || body->health > 0 || !Resting( body ) || !FindLimbs( body, limbs ) || limbs.hand[LEFT] < 0 || limbs.hand[RIGHT] < 0 ) {
		return false;
	}
	const idVec3 hips = body->GetAFPhysics()->GetBody( limbs.hips )->GetWorldOrigin();
	idVec3 way = player->GetPhysics()->GetOrigin() - hips;
	// not up or down a floor
	if ( idMath::Fabs( way.z ) > 40.0f ) {
		return false;
	}
	way.z = 0.0f;
	const float dist = way.Normalize();
	if ( dist < SCARE_NEAR || dist > SCARE_FAR ) {
		return false;
	}
	const float reach = Min( ( dist - SCARE_GAP ) / 1.45f, 30.0f );
	trace_t trace;
	const idBounds bounds( idVec3( -8.0f, -8.0f, -4.0f ), idVec3( 8.0f, 8.0f, 4.0f ) );
	const idVec3 from = hips + idVec3( 0.0f, 0.0f, 8.0f );
	gameLocal.clip.TraceBounds( trace, from, from + way * reach + idVec3( 0.0f, 0.0f, 48.0f ), bounds, MASK_SOLID, body );
	if ( trace.fraction < 1.0f ) {
		return false;
	}
	throes_t &t = Start( body, SCARE, SCARE_TIME );
	t.base = hips;
	t.way = way;
	t.reach = reach;
	Eyes( body, true );
	Scream( body );
	return true;
}

/*
====================
idDeathThroes::TwitchNow
====================
*/
bool idDeathThroes::TwitchNow( idAI *body ) {
	limbs_t limbs;
	if ( gameLocal.isMultiplayer || body->health > 0 || !Resting( body ) || !FindLimbs( body, limbs ) ) {
		return false;
	}
	body->GetAFPhysics()->Activate();
	body->GetAFPhysics()->Tense( 1.2f, 1.5f );
	Start( body, TWITCH, TWITCH_TIME );
	return true;
}

/*
====================
idDeathThroes::Lurch
====================
*/
bool idDeathThroes::Lurch( idPlayer *player ) {
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->health <= 0 && ent->IsType( idAI::Type ) && ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr() < Square( SCARE_FAR + 20.0f ) &&
			Resting( static_cast<idAI *>( ent ) ) && Seen( player, static_cast<idAI *>( ent ), 0.7f ) && ScareNow( static_cast<idAI *>( ent ) ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idDeathThroes::LurchHours
====================
*/
float idDeathThroes::LurchHours( void ) const {
	return g_corpseScare.GetFloat() / 60.0f;
}

/*
====================
idDeathThroes::IsMoving
====================
*/
bool idDeathThroes::IsMoving( const idEntity *ent ) const {
	for ( int i = 0; i < throes.Num(); i++ ) {
		if ( throes[i].body.GetEntity() == ent ) {
			return true;
		}
	}
	return false;
}

/*
====================
idDeathThroes::Look

	Which bodies is the player near?
====================
*/
void idDeathThroes::Look( idPlayer *player ) {
	const float minutes = g_corpseScare.GetFloat();
	// from 0.7 of the time on it can happen, and becomes ever more likely
	const float due = minutes > 0.0f ? ( g_corpseScarePlayed.GetInteger() / ( minutes * 60.0f ) - 0.7f ) / 0.6f : -1.0f;
	bool scare = !directed && due > 0.0f && gameLocal.random.RandomFloat() < due * 0.25f && gameLocal.time - player->lastDmgTime > SCARE_CALM;
	if ( !scare && g_corpseTwitch.GetFloat() <= 0.0f ) {
		return;
	}
	idList<idAI *> close;
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) || ent->IsHidden() ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		if ( ai->health > 0 ) {
			// never in a fight
			scare &= ai->GetEnemy() == NULL;
		} else if ( ( ai->GetPhysics()->GetOrigin() - origin ).LengthSqr() < Square( WALK_PAST_DIST ) && Resting( ai ) ) {
			close.Append( ai );
		}
	}
	if ( scare && Lurch( player ) ) {
		g_corpseScarePlayed.SetInteger( 0 );
		playedMsec = 0;
		return;
	}
	for ( int i = 0; i < close.Num(); i++ ) {
		idAI *ai = close[i];
		if ( ai->spawnArgs.GetBool( PASSED_KEY ) || !Seen( player, ai, 0.3f ) ) {
			continue;
		}
		ai->spawnArgs.SetBool( PASSED_KEY, true );
		if ( gameLocal.random.RandomFloat() < g_corpseTwitch.GetFloat() ) {
			TwitchNow( ai );
		}
	}
}

/*
====================
idDeathThroes::Think
====================
*/
void idDeathThroes::Think( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( gameLocal.isMultiplayer || !player || !gameLocal.newTic60 ) {	// adds to velocities
		return;
	}
	for ( int i = 0; i < throes.Num(); i++ ) {
		throes_t &t = throes[i];
		idAI *body = t.body.GetEntity();
		if ( !body || body->health > 0 || body->IsHidden() || !body->af.IsActive() ) {
			throes.RemoveIndex( i-- );
			continue;
		}
		if ( t.kind == DYING ) {
			if ( !Dying( t, body, player ) ) {
				throes.RemoveIndex( i-- );
			}
			continue;
		}
		if ( gameLocal.time >= t.endTime ) {
			if ( t.kind == SCARE ) {
				Eyes( body, false );
			}
			throes.RemoveIndex( i-- );
			continue;
		}
		if ( t.kind == TWITCH ) {
			Twitch( t, body );
		} else {
			Scare( t, body );
		}
	}
	if ( player->health <= 0 || gameLocal.inCinematic || player->objectiveSystemOpen ) {
		return;
	}
	// The cvar goes to the config file each time it changes, so only once a minute.
	playedMsec += idMath::FtoiFast( gameLocal.Tic60Seconds() * 1000.0f + 0.5f );
	if ( playedMsec >= 60000 ) {
		playedMsec -= 60000;
		if ( g_corpseScare.GetFloat() > 0.0f && !directed ) {
			g_corpseScarePlayed.SetInteger( g_corpseScarePlayed.GetInteger() + 60 );
		}
	}
	if ( gameLocal.time >= nextLook ) {
		nextLook = gameLocal.time + LOOK_TIME;
		Look( player );
	}
}

/*
====================
idDeathThroes::Test
====================
*/
bool idDeathThroes::Test( const char *what ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	idAI *best = NULL;
	float bestDist = idMath::INFINITY;
	limbs_t limbs;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); player && ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idAI::Type ) && ent->health <= 0 && FindLimbs( static_cast<idAI *>( ent ), limbs ) ) {
			const float dist = ( ent->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthSqr();
			if ( dist < bestDist ) {
				best = static_cast<idAI *>( ent );
				bestDist = dist;
			}
		}
	}
	if ( !best ) {
		return false;
	}
	if ( idStr::Icmp( what, "scare" ) == 0 ) {
		return ScareNow( best );
	}
	if ( idStr::Icmp( what, "twitch" ) == 0 ) {
		return TwitchNow( best );
	}
	Start( best, DYING, FALL_TIME + SEC2MS( g_slowDeathTime.GetFloat() ) ).reachSide = limbs.hand[LEFT] >= 0 ? LEFT : RIGHT;
	return true;
}

/*
====================
idDeathThroes::Eyes

	The glow of the eyes, see idAI::Killed.
====================
*/
void idDeathThroes::Eyes( idAI *body, bool lit ) {
	body->SetShaderParm( 11, lit ? 0.0f : 1.0f );
	if ( body->head.GetEntity() ) {
		body->head.GetEntity()->SetShaderParm( 11, lit ? 0.0f : 1.0f );
	}
}

/*
====================
idDeathThroes::Gasp
====================
*/
void idDeathThroes::Gasp( idAI *body ) {
	goreSounds.Gasp( body );
}

/*
====================
idDeathThroes::Scream

	Without the gore sound pack it shouts what it shouts when it sees the player.
====================
*/
void idDeathThroes::Scream( idAI *body ) {
	if ( goreSounds.Scream( body ) ) {
		return;
	}
	const char *sound = body->spawnArgs.RandomPrefix( "snd_sight", gameLocal.random );
	if ( sound[0] ) {
		body->StartSoundShader( declManager->FindSound( sound ), SND_CHANNEL_VOICE, 0, false, NULL );
	}
}
