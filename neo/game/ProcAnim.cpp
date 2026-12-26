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

#include "Game_local.h"
#include "ProcAnim.h"

// Code Modification - Procedural Animation: See ProcAnim.h for the description.

// Code Modification - Living Monsters: a new name (was g_proceduralAnim, off, which is saved in players' configs)
static idCVar g_livingMonsters( "g_livingMonsters", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"procedural animation layer for monsters (hit flinch, breathing, leaning into turns); 0 = original animations only" );
static idCVar g_procAnimFlinch( "g_procAnimFlinch", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"scale of the procedural hit flinch (0 = off)", 0.0f, 4.0f );
static idCVar g_procAnimStagger( "g_procAnimStagger", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far a hit pushes a monster off balance, with its feet staying put (0 = off)", 0.0f, 3.0f );
static idCVar g_procAnimBreath( "g_procAnimBreath", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"scale of the procedural breathing sway (0 = off)", 0.0f, 4.0f );
static idCVar g_procAnimLean( "g_procAnimLean", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"scale of the procedural leaning into turns (0 = off)", 0.0f, 4.0f );

// flinch spring: about 1.7 oscillations per second, clearly underdamped so a hit rocks the body
static const float PROC_FLINCH_STIFFNESS	= 120.0f;
static const float PROC_FLINCH_DAMPING		= 9.0f;
static const float PROC_FLINCH_PER_DAMAGE	= 12.0f;	// degrees per second of kick per point of damage
static const float PROC_FLINCH_MAX_KICK		= 400.0f;
static const float PROC_FLINCH_MAX_ANGLE	= 20.0f;
// how far the body is pushed over its feet: 3 units for a pistol, 8 for a shotgun
static const float PROC_STAGGER_PER_DAMAGE	= 2.5f;		// units per second
static const float PROC_STAGGER_MAX_PUSH	= 130.0f;
static const float PROC_STAGGER_STIFFNESS	= 60.0f;
static const float PROC_STAGGER_DAMPING		= 9.0f;
static const float PROC_STAGGER_MAX			= 8.0f;
static const float PROC_BREATH_ANGLE		= 1.2f;		// degrees
static const float PROC_LEAN_FACTOR			= 0.0004f;	// degrees of roll per (degrees per second * units per second)
static const float PROC_LEAN_MAX_ANGLE		= 8.0f;

/*
================
idProceduralAnim::idProceduralAnim
================
*/
idProceduralAnim::idProceduralAnim( void ) {
	spineJoint = INVALID_JOINT;
	headJoint = INVALID_JOINT;
	flinch.Zero();
	flinchVel.Zero();
	posture.Zero();
	shift.Zero();
	shiftVel.Zero();
	twist = 0.0f;
	twistVel = 0.0f;
	breathPhase = 0.0f;
	breathRate = idMath::TWO_PI / 3.5f;
	lean = 0.0f;
	lastYaw = 0.0f;
	hasLastYaw = false;
	jointsModified = false;
}

/*
================
FindFirstJoint
================
*/
static jointHandle_t FindFirstJoint( const idAnimator *animator, const char *override, const char * const *names ) {
	if ( override && override[0] ) {
		return animator->GetJointHandle( override );
	}
	for ( int i = 0; names[i]; i++ ) {
		jointHandle_t joint = animator->GetJointHandle( names[i] );
		if ( joint != INVALID_JOINT ) {
			return joint;
		}
	}
	return INVALID_JOINT;
}

/*
================
idProceduralAnim::Init
================
*/
void idProceduralAnim::Init( const idAnimator *animator, const idDict &spawnArgs ) {
	static const char * const spineNames[] = { "chest", "Chest", "spine2", "Spine2", "spine1", "Spine1", "spine", "Spine", NULL };
	static const char * const headNames[] = { "neck", "Neck", "head", "Head", NULL };

	*this = idProceduralAnim();

	if ( !animator || !animator->ModelHandle() ) {
		return;
	}

	spineJoint = FindFirstJoint( animator, spawnArgs.GetString( "proc_spine_joint" ), spineNames );
	headJoint = FindFirstJoint( animator, spawnArgs.GetString( "proc_head_joint" ), headNames );
	if ( headJoint == spineJoint ) {
		headJoint = INVALID_JOINT;
	}

	// different breathing rates and phases, so a group of monsters doesn't sway in sync
	breathPhase = gameLocal.random.RandomFloat() * idMath::TWO_PI;
	breathRate = idMath::TWO_PI / ( 3.0f + gameLocal.random.RandomFloat() );
}

/*
================
idProceduralAnim::IsActive
================
*/
bool idProceduralAnim::IsActive( void ) const {
	return g_livingMonsters.GetBool() && ( spineJoint != INVALID_JOINT || headJoint != INVALID_JOINT );
}

/*
================
idProceduralAnim::OnPain
================
*/
void idProceduralAnim::OnPain( const idVec3 &dir, int damage, const idMat3 &modelAxis, float side ) {
	if ( !IsActive() || damage <= 0 ) {
		return;
	}

	idVec3 localDir = modelAxis * dir;		// world -> model space (rows of the axis are the model axes)
	localDir.z = 0.0f;
	if ( localDir.Normalize() == 0.0f ) {
		return;
	}

	float kick = Min( damage * PROC_FLINCH_PER_DAMAGE, PROC_FLINCH_MAX_KICK ) * g_procAnimFlinch.GetFloat();
	// a positive pitch tilts the upper body towards +x (forward), a positive roll tilts it towards -y (right)
	flinchVel.x += localDir.x * kick;
	flinchVel.y -= localDir.y * kick;

	const float push = Min( damage * PROC_STAGGER_PER_DAMAGE, PROC_STAGGER_MAX_PUSH ) * g_procAnimStagger.GetFloat();
	shiftVel += localDir * push;
	// a hit on the left shoulder from the front turns the body to the left
	twistVel += idMath::ClampFloat( -1.0f, 1.0f, side * 0.12f ) * -localDir.x * kick * Min( g_procAnimStagger.GetFloat(), 1.0f );
}

/*
================
idProceduralAnim::Update
================
*/
void idProceduralAnim::Update( int msec, float yaw, float speed ) {
	if ( !IsActive() ) {
		shift.Zero();
		hasLastYaw = false;
		return;
	}

	float dt = idMath::ClampFloat( 0.0f, 0.1f, MS2SEC( msec ) );
	if ( dt <= 0.0f ) {
		return;
	}

	// flinch spring, semi-implicit Euler
	flinchVel -= ( flinch * PROC_FLINCH_STIFFNESS + flinchVel * PROC_FLINCH_DAMPING ) * dt;
	flinch += flinchVel * dt;
	flinch.x = idMath::ClampFloat( -PROC_FLINCH_MAX_ANGLE, PROC_FLINCH_MAX_ANGLE, flinch.x );
	flinch.y = idMath::ClampFloat( -PROC_FLINCH_MAX_ANGLE, PROC_FLINCH_MAX_ANGLE, flinch.y );

	shiftVel -= ( shift * PROC_STAGGER_STIFFNESS + shiftVel * PROC_STAGGER_DAMPING ) * dt;
	shift += shiftVel * dt;
	shift.Truncate( PROC_STAGGER_MAX );
	twistVel -= ( twist * PROC_FLINCH_STIFFNESS + twistVel * PROC_FLINCH_DAMPING ) * dt;
	twist = idMath::ClampFloat( -PROC_FLINCH_MAX_ANGLE, PROC_FLINCH_MAX_ANGLE, twist + twistVel * dt );

	breathPhase += breathRate * dt;
	if ( breathPhase > idMath::TWO_PI ) {
		breathPhase -= idMath::TWO_PI;
	}

	// lean into turns: turning left (yaw increasing) tilts the body to the left, which is a negative roll
	float targetLean = 0.0f;
	if ( hasLastYaw ) {
		float yawRate = idMath::AngleNormalize180( yaw - lastYaw ) / dt;
		targetLean = idMath::ClampFloat( -PROC_LEAN_MAX_ANGLE, PROC_LEAN_MAX_ANGLE, -yawRate * speed * PROC_LEAN_FACTOR );
	}
	lastYaw = yaw;
	hasLastYaw = true;
	lean += ( targetLean - lean ) * Min( dt * 4.0f, 1.0f );
}

/*
================
idProceduralAnim::JointAngles
================
*/
idAngles idProceduralAnim::JointAngles( float flinchFrac, float breathFrac, float leanFrac ) const {
	float breath = idMath::Sin( breathPhase ) * PROC_BREATH_ANGLE * g_procAnimBreath.GetFloat();
	return idAngles( flinch.x * flinchFrac + breath * breathFrac, twist * flinchFrac, flinch.y * flinchFrac + lean * leanFrac * g_procAnimLean.GetFloat() );
}

/*
================
idProceduralAnim::GetJointRotation
================
*/
bool idProceduralAnim::GetJointRotation( jointHandle_t joint, idMat3 &mat ) const {
	if ( !IsActive() || joint == INVALID_JOINT ) {
		return false;
	}
	if ( joint == spineJoint ) {
		mat = ( JointAngles( 0.6f, 1.0f, 1.0f ) + posture ).ToMat3();
		return true;
	}
	if ( joint == headJoint ) {
		// the head gets the rest of the flinch and half the breathing; it doesn't lean, so the eyes stay level
		mat = JointAngles( 0.4f, 0.5f, 0.0f ).ToMat3();
		return true;
	}
	return false;
}

/*
================
idProceduralAnim::ApplyToJoints
================
*/
void idProceduralAnim::ApplyToJoints( idAnimator *animator, const idList<jointHandle_t> &skipJoints ) {
	const jointHandle_t joints[2] = { spineJoint, headJoint };
	idMat3 mat;

	if ( !IsActive() ) {
		Clear( animator, skipJoints );
		return;
	}

	for ( int i = 0; i < 2; i++ ) {
		if ( joints[i] == INVALID_JOINT || skipJoints.FindIndex( joints[i] ) >= 0 ) {
			continue;
		}
		if ( GetJointRotation( joints[i], mat ) ) {
			animator->SetJointAxis( joints[i], JOINTMOD_WORLD, mat );
			jointsModified = true;
		}
	}
}

/*
================
idProceduralAnim::Clear
================
*/
void idProceduralAnim::Clear( idAnimator *animator, const idList<jointHandle_t> &skipJoints ) {
	const jointHandle_t joints[2] = { spineJoint, headJoint };

	if ( !jointsModified ) {
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		if ( joints[i] != INVALID_JOINT && skipJoints.FindIndex( joints[i] ) < 0 ) {
			animator->ClearJoint( joints[i] );
		}
	}
	jointsModified = false;
	flinch.Zero();
	flinchVel.Zero();
	lean = 0.0f;
}

// End of Code Modification - Procedural Animation
