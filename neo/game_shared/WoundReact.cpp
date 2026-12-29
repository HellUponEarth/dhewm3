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
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "ai/AI.h"
#include "Tear.h"
#include "WoundReact.h"
#include "GoreSounds.h"
#include "BloodTracks.h"

static idCVar g_woundReact( "g_woundReact", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"monsters hold their wounds, limp, and crawl without legs; 0 = original animations only, and losing a leg kills" );
static idCVar g_crawl( "g_crawl", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"a monster that loses a leg goes on crawling until it is shot or bleeds to death; 0 = it dies at once" );
static idCVar g_crawlHalf( "g_crawlHalf", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many of the monsters that are cut in two crawl on with the half that has the head, until they bleed to death (0 = none, 1 = all)", 0.0f, 1.0f );
static idCVar g_crawlSpeed( "g_crawlSpeed", "45", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"units per second a monster crawls with both arms (walking zombie: about 45, player: 140)", 5.0f, 200.0f );
static idCVar g_woundLimp( "g_woundLimp", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much monsters limp on a hurt leg (0 = off)", 0.0f, 2.0f );

static const char *	CRAWL_KEY		= "wound_crawls";
static const float	HOLD_DAMAGE		= 0.15f;	// share of the full health a wound needs before it is held
static const int	HOLD_TIME		= 2600;
static const int	HOLD_AGAIN_TIME	= 4500;		// or every shot of a machine gun would do it
static const int	HOLD_LONG_TIME	= 60000;	// a stump or the guts: usually until it dies
static const float	FALL_TIME		= 0.5f;
static const float	CRAWL_HEALTH	= 0.5f;		// share of the full health it falls with: enough to be a danger still
static const float	CRAWL_THICKNESS	= 8.0f;		// from the floor to the middle of the hips
static const float	CRAWL_HIP_X		= -18.0f;
static const float	CRAWL_HEIGHT	= 32.0f;	// of the collision box
static const float	CRAWL_TURN		= 0.35f;	// share of the turning speed that is left
static const float	STANCE			= 0.6f;		// share of an arm's cycle in which the hand is on the floor
static const float	LIMP_START		= 0.12f;	// share of the full health in one leg

/*
====================
Between

	The rotation that takes one direction to the other the short way, or a part of it. Row vectors: v * Between( a, b ) = b.
====================
*/
static idMat3 Between( const idVec3 &from, const idVec3 &to, float part = 1.0f ) {
	idVec3 a = from, b = to;
	a.Normalize();
	b.Normalize();
	idVec3 axis = a.Cross( b );
	const float s = axis.Normalize();
	if ( s < 1e-4f ) {
		return mat3_identity;		// also when they are opposite: there is no short way
	}
	const float angle = idMath::ATan( s, a * b ) * part;
	const float sine = idMath::Sin( angle ), cosine = idMath::Cos( angle );
	idMat3 mat;
	for ( int i = 0; i < 3; i++ ) {
		mat[i] = mat3_identity[i] * cosine + axis.Cross( mat3_identity[i] ) * sine + axis * ( axis[i] * ( 1.0f - cosine ) );
	}
	return mat;
}

/*
====================
Smooth
====================
*/
static float Smooth( float x ) {
	x = idMath::ClampFloat( 0.0f, 1.0f, x );
	return x * x * ( 3.0f - 2.0f * x );
}

/*
====================
Frac
====================
*/
static float Frac( float x ) {
	return x - idMath::Floor( x );
}

/*
====================
Mix
====================
*/
static idVec3 Mix( const idVec3 &a, const idVec3 &b, float part ) {
	return a + ( b - a ) * part;
}

/*
====================
Approach

	moves value towards goal, at most by step
====================
*/
static void Approach( float &value, float goal, float step ) {
	value += idMath::ClampFloat( -step, step, goal - value );
}

/*
====================
idWoundReact::idWoundReact
====================
*/
idWoundReact::idWoundReact( void ) {
	memset( this, 0, sizeof( *this ) );
	root = spine = head = INVALID_JOINT;
	for ( int i = 0; i < SIDES; i++ ) {
		arms[i].upper = arms[i].lower = arms[i].end = INVALID_JOINT;
		legs[i] = arms[i];
		hands[i].joint = INVALID_JOINT;
	}
	hitTime = -1;
}

/*
====================
idWoundReact::FindJoint

	the names id's animators used for the same joint
====================
*/
jointHandle_t idWoundReact::FindJoint( const idAnimator &animator, const char *side, const char *names ) {
	idLexer src( names, strlen( names ), "joints", LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		const jointHandle_t joint = animator.GetJointHandle( va( "%s%s", side, token.c_str() ) );
		if ( joint != INVALID_JOINT ) {
			return joint;
		}
	}
	return INVALID_JOINT;
}

/*
====================
idWoundReact::Init
====================
*/
void idWoundReact::Init( idAI *ai ) {
	*this = idWoundReact();
	owner = ai;
	const idAnimator &animator = owner->animator;
	if ( !animator.ModelHandle() || gameLocal.isMultiplayer || owner->finalBoss || !owner->spawnArgs.GetBool( "wound_react", "1" ) ) {
		return;
	}
	static const char *side[SIDES] = { "L", "R" };
	for ( int i = 0; i < SIDES; i++ ) {
		arms[i].upper = FindJoint( animator, side[i], "uparm" );
		arms[i].lower = FindJoint( animator, side[i], "loarm" );
		arms[i].end = FindJoint( animator, side[i], "hand wrist" );
		legs[i].upper = FindJoint( animator, side[i], "upleg" );
		legs[i].lower = FindJoint( animator, side[i], "loleg" );
		legs[i].end = FindJoint( animator, side[i], "ankle ankle_r foot" );
	}
	root = animator.GetJointHandle( owner->spawnArgs.GetString( "ik_waist", "Body" ) );
	spine = FindJoint( animator, "", "Chest Spine2 Spine1 Spine" );
	// most zombies wear their head as an entity of its own, and their body ends at a joint that moves it
	head = FindJoint( animator, "", "Neck Loneck Head neckcontrol" );
	// on all fours the "arms" are front legs
	toughness = gameLocal.random.RandomFloat();
	enabled = owner->spawnArgs.GetInt( "ik_numLegs" ) <= 2 && ( arms[LEFT].Found() || arms[RIGHT].Found() );

	// a loaded game: modifiers of a hand that was on a wound would stay for good, nobody remembers them
	for ( int i = 0; i < SIDES; i++ ) {
		owner->animator.ClearJoint( arms[i].upper );
		owner->animator.ClearJoint( arms[i].lower );
	}
	if ( owner->health > 0 && legs[LEFT].Found() && legs[RIGHT].Found() ) {
		for ( int i = 0; i < SIDES; i++ ) {
			if ( owner->spawnArgs.GetBool( CRAWL_KEY ) || tearManager.IsCutOff( owner, legs[i].upper ) || tearManager.IsCutOff( owner, legs[i].lower ) || tearManager.IsCutOff( owner, legs[i].end ) ) {
				StartCrawl( true );
				break;
			}
		}
	}
}

/*
====================
idWoundReact::Below
====================
*/
bool idWoundReact::Below( jointHandle_t joint, jointHandle_t ancestor ) const {
	if ( joint < 0 || ancestor == INVALID_JOINT ) {
		return false;
	}
	const int *parents = owner->animator.ModelDef()->JointParents();
	for ( int j = idTearManager::BaseJoint( owner, joint ); j >= 0; j = parents[j] ) {
		if ( j == ancestor ) {
			return true;
		}
		if ( j == 0 ) {
			break;
		}
	}
	return false;
}

/*
====================
idWoundReact::HasArm
====================
*/
bool idWoundReact::HasArm( int side ) const {
	return arms[side].Found() && !tearManager.IsCutOff( owner, arms[side].upper ) && !tearManager.IsCutOff( owner, arms[side].lower ) &&
		!tearManager.IsCutOff( owner, arms[side].end );
}

/*
====================
idWoundReact::Busy

	A hand that carries a gun or a chainsaw doesn't let go of it.
====================
*/
bool idWoundReact::Busy( int side ) const {
	for ( idEntity *bound = owner->GetNextTeamEntity(); bound != NULL; bound = bound->GetNextTeamEntity() ) {
		if ( bound->GetBindMaster() == owner && !bound->IsHidden() && !bound->IsType( idAFAttachment::Type ) &&
			!bound->IsType( idProjectile::Type ) && Below( bound->GetBindJoint(), arms[side].upper ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idWoundReact::Attacking
====================
*/
bool idWoundReact::Attacking( void ) const {
	const idAnimBlend *anim = owner->animator.CurrentAnim( ANIMCHANNEL_TORSO );
	if ( !anim || anim->IsDone( gameLocal.time ) ) {
		return false;
	}
	const char *name = anim->AnimName();
	return idStr::Icmpn( name, "melee", 5 ) == 0 || idStr::Icmpn( name, "range", 5 ) == 0 || idStr::Icmpn( name, "turret", 6 ) == 0 ||
		idStr::Icmpn( name, "attack", 6 ) == 0;
}

/*
====================
idWoundReact::FullHealth
====================
*/
float idWoundReact::FullHealth( void ) const {
	return Max( owner->spawnArgs.GetInt( "health", "100" ), 1 );
}

/*
====================
idWoundReact::Joint

	In model space, with everything that turns joints right now.
====================
*/
void idWoundReact::Joint( jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const {
	owner->animator.GetJointTransform( joint, gameLocal.time, origin, axis );
}

/*
====================
idWoundReact::Hit
====================
*/
void idWoundReact::Hit( const idVec3 &dir, int damage, int location ) {
	if ( !enabled || !g_woundReact.GetBool() || damage <= 0 ) {
		return;
	}
	const float full = FullHealth();
	for ( int i = 0; i < SIDES; i++ ) {
		if ( !Below( (jointHandle_t)location, legs[i].upper ) ) {
			continue;
		}
		legDamage[i] += damage / full;
		const float limp = idMath::ClampFloat( 0.0f, 1.0f, ( legDamage[i] - LIMP_START ) * 3.0f ) * g_woundLimp.GetFloat();
		owner->walkIK.SetLimp( legs[i].upper, limp );
	}
	// pellets and bullets add up, but not for long
	hurt = hurt * idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( gameLocal.time - hurtTime ) * 0.001f ) + damage;
	hurtTime = gameLocal.time;
	if ( hurt >= full * HOLD_DAMAGE && gameLocal.time >= nextHoldTime ) {
		hitTime = gameLocal.time;
	}
}

/*
====================
idWoundReact::WoundAt
====================
*/
void idWoundReact::WoundAt( jointHandle_t joint, const idVec3 &localOrigin ) {
	if ( hitTime != gameLocal.time || owner->health <= 0 ) {
		return;
	}
	hitTime = -1;
	nextHoldTime = gameLocal.time + HOLD_AGAIN_TIME;
	Hold( idTearManager::BaseJoint( owner, joint ), localOrigin, HOLD_WOUND, HOLD_TIME );
}

/*
====================
idWoundReact::GutsOut
====================
*/
void idWoundReact::GutsOut( jointHandle_t joint ) {
	if ( !enabled || !g_woundReact.GetBool() || owner->health <= 0 ) {
		return;
	}
	idVec3 origin;
	idMat3 axis;
	joint = idTearManager::BaseJoint( owner, joint );
	Joint( joint, origin, axis );
	// in front of the belly, one hand on each side
	for ( int i = 0; i < SIDES; i++ ) {
		const idVec3 out( 7.0f, i == LEFT ? 2.5f : -2.5f, i == LEFT ? 1.5f : -1.5f );
		Hold( joint, out * axis.Transpose(), HOLD_GUTS, HOLD_LONG_TIME, i == LEFT ? RIGHT : LEFT );
	}
}

/*
====================
idWoundReact::Hold

	Finds a hand for that spot: never the one on the arm that is hurt, and not one that can't get there.
====================
*/
void idWoundReact::Hold( jointHandle_t joint, const idVec3 &localOrigin, int what, int msec, int notSide ) {
	idVec3 spot, origin, elbow, hand;
	idMat3 axis;
	Joint( joint, spot, axis );
	spot += localOrigin * axis;
	int best = -1;
	float bestDist = idMath::INFINITY;
	for ( int i = 0; i < SIDES; i++ ) {
		if ( i == notSide || hands[i].holds > what || !HasArm( i ) || Below( joint, arms[i].upper ) || Busy( i ) ) {
			continue;
		}
		Joint( arms[i].upper, origin, axis );
		Joint( arms[i].lower, elbow, axis );
		Joint( arms[i].end, hand, axis );
		const float dist = ( spot - origin ).Length();
		// what is left of the other arm is raised to meet the hand, see PoseHands()
		const float armStretch = Below( joint, arms[!i].upper ) ? 2.0f : 1.2f;
		// nobody reaches the middle of the own back
		const bool behind = spot.x < origin.x - 5.0f && !Below( joint, arms[!i].upper );
		if ( dist < bestDist && !behind && dist < ( ( elbow - origin ).Length() + ( hand - elbow ).Length() ) * armStretch ) {
			best = i;
			bestDist = dist;
		}
	}
	if ( best < 0 ) {
		return;
	}
	hand_t &h = hands[best];
	h.holds = what;
	h.joint = joint;
	h.localOrigin = localOrigin;
	h.endTime = gameLocal.time + msec;
}

/*
====================
idWoundReact::PartLost
====================
*/
void idWoundReact::PartLost( jointHandle_t joint, const idVec3 &dir ) {
	if ( !enabled || !g_woundReact.GetBool() || owner->health <= 0 ) {
		return;
	}
	for ( int i = 0; i < SIDES; i++ ) {
		// a leg, or everything from the hips down
		if ( Below( joint, legs[i].upper ) || tearManager.IsCutOff( owner, legs[i].upper ) ) {
			StartCrawl( false );
			return;
		}
	}
	for ( int i = 0; i < SIDES; i++ ) {
		if ( Below( joint, arms[i].upper ) ) {
			// the hand that is gone can't hold anything, the other one takes the stump
			hands[i].holds = HOLD_NOTHING;
			const jointHandle_t parent = (jointHandle_t)owner->animator.ModelDef()->JointParents()[joint];
			idVec3 origin, end;
			idMat3 axis, endAxis;
			Joint( parent, origin, axis );
			Joint( joint, end, endAxis );
			Hold( parent, ( end - origin ) * 0.8f * axis.Transpose(), HOLD_STUMP, HOLD_LONG_TIME, i );
			return;
		}
	}
}

/*
====================
idWoundReact::SurvivesLoss
====================
*/
bool idWoundReact::SurvivesLoss( jointHandle_t joint ) {
	if ( !enabled || owner->health <= 0 ) {
		return false;
	}
	const int num = owner->animator.ModelDef()->NumJoints();
	byte *lost = (byte *)_alloca( num );
	for ( int i = 0; i < num; i++ ) {
		lost[i] = Below( (jointHandle_t)i, joint );
	}
	return SurvivesCut( lost );
}

/*
====================
idWoundReact::SurvivesCut
====================
*/
bool idWoundReact::SurvivesCut( const byte *lost ) {
	if ( !enabled || !g_woundReact.GetBool() || !g_crawl.GetBool() || owner->health <= 0 || owner->num_cinematics ||
		!owner->spawnArgs.GetBool( "crawl", "1" ) || root == INVALID_JOINT || spine == INVALID_JOINT || head == INVALID_JOINT ||
		!legs[LEFT].Found() || !legs[RIGHT].Found() || owner->move.moveType != MOVETYPE_ANIM ) {
		return false;
	}
	bool leg[SIDES], arm = false;
	for ( int i = 0; i < SIDES; i++ ) {
		leg[i] = lost[legs[i].upper] || lost[legs[i].lower] || lost[legs[i].end];
		arm |= HasArm( i ) && !lost[arms[i].upper] && !lost[arms[i].lower] && !lost[arms[i].end];
	}
	if ( lost[head] || lost[spine] || !arm || !( leg[LEFT] || leg[RIGHT] ) ) {
		return false;
	}
	if ( leg[LEFT] && leg[RIGHT] && toughness > g_crawlHalf.GetFloat() ) {
		return false;
	}
	if ( crawling ) {
		return true;
	}
	// what walks bent over like an ape or a dog has no pose to fall from
	idVec3 low, high;
	idMat3 axis;
	Joint( root, low, axis );
	Joint( spine, high, axis );
	high -= low;
	return high.Normalize() > 1.0f && high.z > 0.6f;
}

/*
====================
idWoundReact::CantThrow
====================
*/
bool idWoundReact::CantThrow( const idAnim *anim ) const {
	const frameCommand_t *command;
	if ( !enabled || !anim || !g_woundReact.GetBool() || anim->FindFrameForFrameCommand( FC_LAUNCHMISSILE, &command ) < 0 ) {
		return false;
	}
	const jointHandle_t joint = owner->animator.GetJointHandle( command->string->c_str() );
	return joint != INVALID_JOINT && tearManager.IsCutOff( owner, joint );
}

/*
====================
idWoundReact::Belly
====================
*/
jointHandle_t idWoundReact::Belly( const byte *lost ) const {
	return lost[legs[LEFT].lower] && lost[legs[RIGHT].lower] ? root : INVALID_JOINT;
}

/*
====================
idWoundReact::StartCrawl
====================
*/
void idWoundReact::StartCrawl( bool atOnce ) {
	if ( crawling ) {
		return;
	}
	crawling = true;
	owner->spawnArgs.SetBool( CRAWL_KEY, true );
	fall = atOnce ? 1.0f : 0.0f;
	phase = 0.0f;
	floorFront = floorBack = -owner->modelOffset.z;
	turned = owner->current_yaw;
	stroke = 20.0f;
	for ( int i = 0; i < SIDES; i++ ) {
		hands[i].holds = HOLD_NOTHING;
		if ( arms[i].Found() ) {
			idVec3 shoulder, elbow, hand;
			idMat3 axis;
			Joint( arms[i].upper, shoulder, axis );
			Joint( arms[i].lower, elbow, axis );
			Joint( arms[i].end, hand, axis );
			stroke = Max( ( ( elbow - shoulder ).Length() + ( hand - elbow ).Length() ) * 0.9f, 8.0f );
		}
	}
	if ( atOnce ) {
		return;			// the rest is in the savegame
	}
	// The shot that takes a leg has usually taken most of the health with it. What is left has to last a while.
	owner->health = Max( owner->health, idMath::Ftoi( FullHealth() * CRAWL_HEALTH ) );
	owner->turnRate *= CRAWL_TURN;
	// shots, doors and the player go over it now
	idBounds bounds = owner->physicsObj.GetBounds();
	if ( bounds[1].z > CRAWL_HEIGHT ) {
		bounds[1].z = CRAWL_HEIGHT;
		const int contents = owner->physicsObj.GetContents();
		const idVec3 origin = owner->physicsObj.GetOrigin();
		owner->physicsObj.SetClipModel( new idClipModel( idTraceModel( bounds ) ), 1.0f );
		owner->physicsObj.SetContents( contents );
		owner->physicsObj.SetOrigin( origin );
	}
	if ( owner->focusJoint == INVALID_JOINT ) {
		owner->eyeOffset.z = CRAWL_HEIGHT * 0.7f;
	}
	owner->StartSound( "snd_pain", SND_CHANNEL_VOICE, 0, false, NULL );
}

/*
====================
idWoundReact::Move

	The animations still walk or run. On the ground the direction stays and the speed comes from the arms: it surges
	when a hand pulls, and the arms only move on with the distance ( phase ), so the hands don't slide.
====================
*/
void idWoundReact::Move( idVec3 &delta ) {
	const float dt = MS2SEC( gameLocal.msec );
	if ( !crawling ) {
		const float limp = owner->walkIK.GetLimp();
		if ( limp > 0.0f ) {
			delta.x *= 1.0f - 0.4f * limp;
			delta.y *= 1.0f - 0.4f * limp;
		}
		return;
	}
	const int numArms = HasArm( LEFT ) + HasArm( RIGHT );
	idVec2 step = delta.ToVec2();
	const float dist = step.Normalize();
	float speed = 0.0f;
	if ( dist > 0.0f && dt > 0.0f && fall >= 1.0f && numArms ) {
		speed = g_crawlSpeed.GetFloat();
		if ( numArms == 2 ) {
			speed *= 0.75f + 0.5f * idMath::Fabs( idMath::Sin( phase * idMath::TWO_PI ) );
		} else {
			// one arm: a pull, then nearly nothing while it reaches out again
			const float p = HasArm( LEFT ) ? phase : Frac( phase + 0.5f );
			speed *= p < STANCE ? 0.8f : 0.15f;
		}
		speed = Min( speed, dist / dt );
	}
	delta.x = step.x * speed * dt;
	delta.y = step.y * speed * dt;

	// turning on the spot walks the hands around, too
	const float turn = idMath::Fabs( idMath::AngleNormalize180( owner->current_yaw - turned ) );
	turned = owner->current_yaw;
	float cycles = ( speed * dt + turn * 0.25f ) * STANCE / stroke;
	if ( numArms == 1 && speed > 0.0f ) {
		const float p = HasArm( LEFT ) ? phase : Frac( phase + 0.5f );
		if ( p >= STANCE ) {
			cycles = Max( cycles, dt * 0.9f );		// the arm has to get to the front without the body moving
		}
	}
	const int pull = idMath::Ftoi( phase * 2.0f );
	phase = Frac( phase + cycles );
	if ( idMath::Ftoi( phase * 2.0f ) != pull && fall >= 1.0f ) {
		goreSounds.Play( GORE_DRAG, owner->physicsObj.GetOrigin() );		// a hand has taken hold and pulls
	}
}

/*
====================
idWoundReact::Update
====================
*/
void idWoundReact::Update( void ) {
	if ( !crawling && !hands[LEFT].holds && !hands[RIGHT].holds && !hands[LEFT].posed && !hands[RIGHT].posed ) {
		return;
	}
	if ( !gameLocal.isNewFrame ) {
		return;
	}
	const float dt = MS2SEC( gameLocal.msec );
	// the arms as they are animated are what everything below starts from
	for ( int i = 0; i < SIDES; i++ ) {
		if ( hands[i].posed ) {
			owner->animator.ClearJoint( arms[i].upper );
			owner->animator.ClearJoint( arms[i].lower );
			hands[i].posed = false;
		}
	}
	if ( crawling ) {
		PoseCrawl( dt );
	} else {
		PoseHands( dt );
	}
}

/*
====================
idWoundReact::Clear
====================
*/
void idWoundReact::Clear( void ) {
	if ( !crawling && !hands[LEFT].posed && !hands[RIGHT].posed && !hands[LEFT].holds && !hands[RIGHT].holds ) {
		return;
	}
	// a ragdoll started from the pose and clears the modifiers itself; an animated death starts from the animation
	if ( !owner->af.IsActive() ) {
		for ( int i = 0; i < SIDES; i++ ) {
			owner->animator.ClearJoint( arms[i].upper );
			owner->animator.ClearJoint( arms[i].lower );
			if ( crawling ) {
				owner->animator.ClearJoint( legs[i].upper );
				owner->animator.ClearJoint( legs[i].lower );
				owner->animator.ClearJoint( legs[i].end );
			}
		}
		if ( crawling ) {
			owner->animator.ClearJoint( root );
			owner->animator.ClearJoint( spine );
			owner->animator.ClearJoint( head );
		}
	}
	for ( int i = 0; i < SIDES; i++ ) {
		hands[i].holds = HOLD_NOTHING;
		hands[i].posed = false;
		hands[i].weight = 0.0f;
	}
	crawling = false;
}

/*
====================
idWoundReact::Turn

	Every change of a joint makes the animator build the whole skeleton again for the next one who asks. So the limbs are
	all worked out first, and set together by SetTurns().
====================
*/
void idWoundReact::Turn( jointHandle_t joint, const idMat3 &axis ) {
	turns[numTurns].joint = joint;
	turns[numTurns].axis = axis;
	numTurns++;
}

/*
====================
idWoundReact::SetTurns
====================
*/
void idWoundReact::SetTurns( void ) {
	for ( int i = 0; i < numTurns; i++ ) {
		owner->animator.SetJointAxis( turns[i].joint, JOINTMOD_WORLD_OVERRIDE, turns[i].axis );
	}
	numTurns = 0;
}

/*
====================
Elbow

	Where the middle joint of a limb goes when its end is at this place, bent towards the pole.
====================
*/
static idVec3 Elbow( const idVec3 &shoulder, const idVec3 &end, const idVec3 &pole, float len0, float len1 ) {
	idVec3 way = end - shoulder;
	const float reach = idMath::ClampFloat( idMath::Fabs( len0 - len1 ) + 0.5f, ( len0 + len1 ) * 0.985f, way.Normalize() );
	idVec3 bend = pole - way * ( pole * way );
	bend.Normalize();
	const float along = ( reach * reach + len0 * len0 - len1 * len1 ) / ( 2.0f * reach );
	return shoulder + way * along + bend * idMath::Sqrt( Max( len0 * len0 - along * along, 0.0f ) );
}

/*
====================
idWoundReact::Reach

	Two bones, one bend: puts the end of the limb at target. pole: where the elbow points. Only turns the two joints from
	where the animation has them, so that skin, bracers and hands keep their twist.
====================
*/
void idWoundReact::Reach( const limb_t &limb, const idVec3 &wanted, const idVec3 &pole, float weight ) {
	idVec3 shoulder, elbow, hand;
	idMat3 upperAxis, lowerAxis, handAxis;
	Joint( limb.upper, shoulder, upperAxis );
	Joint( limb.lower, elbow, lowerAxis );
	Joint( limb.end, hand, handAxis );
	const float len0 = ( elbow - shoulder ).Length(), len1 = ( hand - elbow ).Length();
	if ( len0 < 1.0f || len1 < 1.0f ) {
		return;
	}
	idVec3 way = Mix( hand, wanted, weight ) - shoulder;
	const float dist = way.Normalize();
	if ( dist < 0.01f ) {
		return;
	}
	const float reach = idMath::ClampFloat( idMath::Fabs( len0 - len1 ) + 0.5f, ( len0 + len1 ) * 0.985f, dist );
	idVec3 bend = elbow - shoulder;
	bend -= way * ( bend * way );
	bend.Normalize();
	idVec3 goal = pole - way * ( pole * way );
	goal.Normalize();
	bend = Mix( bend, goal, weight );
	bend -= way * ( bend * way );
	if ( bend.Normalize() < 0.01f ) {
		bend = goal;
	}
	const idVec3 newElbow = Elbow( shoulder, shoulder + way * reach, bend, len0, len1 );
	const idVec3 newHand = shoulder + way * reach;

	const idMat3 turnUpper = Between( elbow - shoulder, newElbow - shoulder );
	const idMat3 turnLower = turnUpper * Between( ( hand - elbow ) * turnUpper, newHand - newElbow );
	Turn( limb.upper, upperAxis * turnUpper );
	Turn( limb.lower, lowerAxis * turnLower );
}

/*
====================
idWoundReact::PoseHands
====================
*/
void idWoundReact::PoseHands( float dt ) {
	const bool attacking = Attacking();
	idVec3 targets[SIDES], poles[SIDES];
	idAngles posture( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < SIDES; i++ ) {
		hand_t &h = hands[i];
		if ( h.holds && ( gameLocal.time > h.endTime || !HasArm( i ) || !g_woundReact.GetBool() ) ) {
			h.holds = HOLD_NOTHING;
		}
		// it still wants to kill: the hand comes off the wound to strike, and goes back
		Approach( h.weight, h.holds && !attacking ? 1.0f : 0.0f, dt * ( attacking ? 8.0f : 4.0f ) );
		if ( h.weight <= 0.0f || h.joint == INVALID_JOINT ) {
			continue;
		}
		idVec3 shoulder, other, spot;
		idMat3 axis;
		Joint( arms[i].upper, shoulder, axis );
		Joint( arms[!i].upper, other, axis );
		const float side = shoulder.y > other.y ? 1.0f : -1.0f;
		const float width = idMath::Fabs( shoulder.y - other.y );
		if ( h.holds == HOLD_STUMP && Below( h.joint, arms[!i].upper ) ) {
			// hanging down it is out of reach: the rest of that arm comes up in front of the belly
			idVec3 elbow, end;
			Joint( arms[!i].lower, elbow, axis );
			Joint( arms[!i].end, end, axis );
			const float length = ( elbow - other ).Length() + ( end - elbow ).Length();
			Reach( arms[!i], other + idVec3( length * 0.6f, side * width * 0.3f, length * -0.45f ), idVec3( -0.3f, -side * 0.8f, -0.6f ), Smooth( h.weight ) );
			SetTurns();
			hands[!i].posed = true;
		}
		Joint( h.joint, spot, axis );
		spot += h.localOrigin * axis;
		// elbows out and down
		poles[i].Set( -0.3f, side * 0.8f, -0.6f );
		spot.x += 2.0f;
		if ( ( spot.y - ( shoulder.y + other.y ) * 0.5f ) * side < 0.0f ) {
			// to the other side: around the chest, not through it
			spot.x = Max( spot.x, Max( shoulder.x, other.x ) + Min( width * 0.45f, 6.0f ) );
			poles[i].Set( 0.6f, side * 0.4f, -0.7f );
		}
		// The joint is the wrist, the palm is what has to be on the wound: the wrist stops short of it by the length of
		// a hand, in the direction the forearm will have. Claws are longer, like the arms they are on.
		idVec3 elbow, wrist;
		Joint( arms[i].lower, elbow, axis );
		Joint( arms[i].end, wrist, axis );
		const float forearm = ( wrist - elbow ).Length();
		idVec3 along = spot - Elbow( shoulder, spot, poles[i], ( elbow - shoulder ).Length(), forearm );
		along.Normalize();
		spot -= along * ( forearm * 0.4f );
		spot.z += 0.3f * idMath::Sin( gameLocal.time * 0.031f + i );		// shaking
		h.target = h.weight < 0.05f ? spot : Mix( h.target, spot, Min( dt * 15.0f, 1.0f ) );
		targets[i] = h.target;
		const float w = Smooth( h.weight );
		posture.pitch = Max( posture.pitch, w * ( h.holds == HOLD_GUTS ? 22.0f : h.holds == HOLD_STUMP ? 10.0f : 7.0f ) );
		posture.roll += w * ( h.holds == HOLD_STUMP ? side * 8.0f : 0.0f );
	}
	// bent over the wound; idProceduralAnim turns the chest from the next tic on
	owner->procAnim.SetPosture( posture );
	for ( int i = 0; i < SIDES; i++ ) {
		if ( hands[i].weight > 0.0f && hands[i].joint != INVALID_JOINT ) {
			Reach( arms[i], targets[i], poles[i], Smooth( hands[i].weight ) );
			hands[i].posed = true;
		}
	}
	SetTurns();
}

/*
====================
idWoundReact::LookRotation

	A joint only holds one modifier. The chest and the neck are bent back on the ground, on top of what already turned
	them: looking at the player, and flinching.
====================
*/
idMat3 idWoundReact::LookRotation( jointHandle_t joint ) const {
	idMat3 mat = mat3_identity;
	const int i = owner->lookJoints.FindIndex( joint );
	if ( i >= 0 ) {
		mat = idAngles( owner->lookAng.pitch * owner->lookJointAngles[i].pitch, owner->lookAng.yaw * owner->lookJointAngles[i].yaw, 0.0f ).ToMat3();
	}
	idMat3 flinch;
	if ( owner->procAnim.IsActive() && owner->procAnim.GetJointRotation( joint, flinch ) ) {
		mat *= flinch;
	}
	return mat;
}

/*
====================
idWoundReact::PoseLeg

	What is left of the legs drags behind.
====================
*/
void idWoundReact::PoseLeg( int side, float weight ) {
	const limb_t &leg = legs[side];
	idVec3 hip, knee, ankle;
	idMat3 hipAxis, kneeAxis, ankleAxis;
	Joint( leg.upper, hip, hipAxis );
	Joint( leg.lower, knee, kneeAxis );
	Joint( leg.end, ankle, ankleAxis );
	const float slope = ( floorFront - floorBack ) / 40.0f;
	const float out = ( hip.y > 0.0f ? 1.0f : -1.0f ) * 0.18f;
	// the leg that is left pushes a little
	const float push = 0.1f * idMath::Sin( ( phase + side * 0.5f ) * idMath::TWO_PI );
	const idMat3 turnHip = Between( knee - hip, idVec3( -1.0f, out + push, -slope - 0.12f ), weight );
	const idMat3 turnKnee = turnHip * Between( ( ankle - knee ) * turnHip, idVec3( -1.0f, out * 0.3f - push, -slope ), weight );
	Turn( leg.upper, hipAxis * turnHip );
	Turn( leg.lower, kneeAxis * turnKnee );
	// toes to the back, or they would be under the floor
	Turn( leg.end, ankleAxis * turnKnee * idAngles( 65.0f * weight, 0.0f, 0.0f ).ToMat3() );
}

/*
====================
idWoundReact::PoseCrawl
====================
*/
void idWoundReact::PoseCrawl( float dt ) {
	idAnimator &animator = owner->animator;
	fall = Min( fall + dt / FALL_TIME, 1.0f );
	const float weight = fall * fall;		// falling gets faster
	Approach( raise, Attacking() && fall >= 1.0f ? 1.0f : 0.0f, dt * 5.0f );
	const float lift = Smooth( raise );

	// the pose of the animation, without ours of the last tic
	animator.ClearJoint( root );
	for ( int i = 0; i < SIDES; i++ ) {
		animator.ClearJoint( legs[i].upper );
		animator.ClearJoint( legs[i].lower );
		animator.ClearJoint( legs[i].end );
	}
	idVec3 rootOrigin, chest;
	idMat3 rootAxis, axis;
	Joint( root, rootOrigin, rootAxis );
	Joint( spine, chest, axis );

	// the floor under the chest and under the hips: stairs and ramps
	const idMat3 &modelAxis = owner->GetRenderEntity()->axis;
	const idVec3 modelOrigin = owner->physicsObj.GetOrigin() + owner->modelOffset * modelAxis;
	const float base = -owner->modelOffset.z;
	float floor[2];
	for ( int i = 0; i < 2; i++ ) {
		const idVec3 at( i ? -20.0f : 20.0f, 0.0f, base );
		trace_t tr;
		gameLocal.clip.TracePoint( tr, modelOrigin + ( at + idVec3( 0.0f, 0.0f, 20.0f ) ) * modelAxis,
			modelOrigin + ( at - idVec3( 0.0f, 0.0f, 20.0f ) ) * modelAxis, CONTENTS_SOLID | CONTENTS_IKCLIP, owner );
		// nothing there, or a wall: level
		floor[i] = tr.fraction > 0.0f && tr.fraction < 1.0f ? base + 20.0f - 40.0f * tr.fraction : base;
	}
	const float follow = Min( dt * 10.0f, 1.0f );
	floorFront += ( floor[0] - floorFront ) * follow;
	floorBack += ( floor[1] - floorBack ) * follow;
	const float slope = idMath::ATan( floorFront - floorBack, 40.0f );

	// the body lies on the floor and winds from arm to arm
	const float wave = idMath::Sin( phase * idMath::TWO_PI );
	const float pitch = slope + DEG2RAD( 12.0f + 30.0f * lift );
	const idVec3 along( idMath::Cos( pitch ), 0.12f * wave, idMath::Sin( pitch ) );
	const idMat3 turn = Between( chest - rootOrigin, along, weight ) * idAngles( 0.0f, 0.0f, 9.0f * wave * weight ).ToMat3();
	const idVec3 lying( CRAWL_HIP_X, 0.0f, floorBack + CRAWL_THICKNESS );
	animator.SetJointAxis( root, JOINTMOD_WORLD_OVERRIDE, rootAxis * turn );
	animator.SetJointPos( root, JOINTMOD_WORLD_OVERRIDE, Mix( rootOrigin, lying, weight ) );
	// chest and face up, to see where it goes
	animator.SetJointAxis( spine, JOINTMOD_WORLD, idAngles( -16.0f * weight, 0.0f, 0.0f ).ToMat3() * LookRotation( spine ) );
	animator.SetJointAxis( head, JOINTMOD_WORLD, idAngles( -( 46.0f - 26.0f * lift ) * weight, 0.0f, 0.0f ).ToMat3() * LookRotation( head ) );

	for ( int i = 0; i < SIDES; i++ ) {
		PoseLeg( i, weight );
	}

	if ( fall >= 1.0f ) {
		// what is left of the legs bleeds along the floor
		bloodTracks.Drag( owner, 0, modelOrigin + idVec3( CRAWL_HIP_X, 0.0f, floorBack ) * modelAxis, 15.0f, true );
	}

	for ( int i = 0; i < SIDES; i++ ) {
		if ( !HasArm( i ) ) {
			continue;
		}
		idVec3 shoulder;
		Joint( arms[i].upper, shoulder, axis );
		const float p = Frac( phase + ( i == RIGHT ? 0.5f : 0.0f ) );
		idVec3 hand;
		float up = 0.0f;
		if ( p < STANCE ) {
			hand.x = 0.8f - 0.9f * p / STANCE;
		} else {
			const float swing = ( p - STANCE ) / ( 1.0f - STANCE );
			hand.x = -0.1f + 0.9f * Smooth( swing );
			up = 6.0f * idMath::Sin( swing * idMath::PI );
		}
		hand.x = shoulder.x + hand.x * stroke / 0.9f;
		hand.y = shoulder.y * 1.35f;
		hand.z = floorBack + ( floorFront - floorBack ) * ( hand.x + 20.0f ) / 40.0f + 2.0f + up;
		// elbows out and up, like a lizard
		Reach( arms[i], hand, idVec3( -0.3f, shoulder.y > 0.0f ? 1.0f : -1.0f, 0.7f ), weight * ( 1.0f - lift ) );
		hands[i].posed = true;
	}
	SetTurns();
}
