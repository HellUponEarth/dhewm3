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
#include "idlib/geometry/JointTransform.h"

#include "Game_local.h"
#include "PoseInertia.h"

// See PoseInertia.h for the description.

idCVar g_smoothAnims( "g_smoothAnims", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"animations flow through their key frames and into each other without snapping; 0 = original" );

static const float	INERTIA_RATE		= 28.0f;	// per second; half of the difference is gone after 60 ms, nearly all after 200
static const float	INERTIA_END			= 8.0f;		// rate * time after which nothing is left to see
static const int	INERTIA_MAX_GAP		= 50;		// msec without a pose, then the old one says nothing any more
static const int	INERTIA_MIN_AGE		= 30;		// msec; a monster that just appeared must not ease out of its default pose
static const float	INERTIA_MAX_MOVE	= 48.0f;	// units a joint may jump, more is meant to be a jump
static const float	INERTIA_MAX_TURNVEL	= 12.0f;	// radians per second
static const float	INERTIA_MAX_MOVEVEL	= 200.0f;

/*
====================
TurnBetween

The rotation that leads from one orientation to the other, the short way, as axis * radians.
====================
*/
static idVec3 TurnBetween( const idQuat &from, const idQuat &to ) {
	idQuat q = to * from.Inverse();
	if ( q.w < 0.0f ) {
		q = -q;
	}
	const idVec3 axis( q.x, q.y, q.z );
	const float s = axis.Length();
	if ( s < 1e-6f ) {
		return axis * 2.0f;
	}
	return axis * ( 2.0f * idMath::ATan( s, q.w ) / s );
}

/*
====================
Turn
====================
*/
static idQuat Turn( const idQuat &from, const idVec3 &turn ) {
	const float angle = turn.Length();
	const float s = ( angle < 1e-6f ) ? 0.5f : idMath::Sin( angle * 0.5f ) / angle;
	idQuat q = idQuat( turn.x * s, turn.y * s, turn.z * s, idMath::Cos( angle * 0.5f ) ) * from;
	q.Normalize();
	return q;
}

/*
====================
idPoseInertia::idPoseInertia
====================
*/
idPoseInertia::idPoseInertia( void ) {
	Reset();
}

/*
====================
idPoseInertia::Reset
====================
*/
void idPoseInertia::Reset( void ) {
	numPoses = 0;
	firstTime = 0;
	times[0] = times[1] = times[2] = 0;
	starts[0] = starts[1] = 0;
	offsetTime = 0;
	active = false;
	needSpeed = false;
}

/*
====================
idPoseInertia::Begin

Goes on for one more tic as before, and remembers how far that is from the new animation.
====================
*/
void idPoseInertia::Begin( idJointQuat *pose ) {
	const int numJoints = poses[0].Num();
	const idJointQuat *last = poses[1].Ptr();
	const idJointQuat *before = poses[2].Ptr();
	const float dt = MS2SEC( times[0] - times[1] );
	const float oldDt = MS2SEC( times[1] - times[2] );

	active = false;
	offsets.SetNum( numJoints, false );
	firstTarget.SetNum( numJoints, false );
	for ( int i = 0; i < numJoints; i++ ) {
		jointOffset_t &o = offsets[i];
		o.turnVel = TurnBetween( before[i].q, last[i].q ) / oldDt;
		o.turnVel.Truncate( INERTIA_MAX_TURNVEL );
		o.moveVel = ( last[i].t - before[i].t ) / oldDt;
		o.moveVel.Truncate( INERTIA_MAX_MOVEVEL );
		o.turn = TurnBetween( pose[i].q, Turn( last[i].q, o.turnVel * dt ) );
		o.move = last[i].t + o.moveVel * dt - pose[i].t;
		if ( i == 0 ) {
			// monsters walk by the position of the origin
			o.move.Zero();
			o.moveVel.Zero();
		}
		if ( o.move.LengthSqr() > Square( INERTIA_MAX_MOVE ) ) {
			return;
		}
		firstTarget[i] = pose[i];
	}
	offsetTime = times[0];
	active = true;
	needSpeed = true;
}

/*
====================
idPoseInertia::SubtractSpeed
====================
*/
void idPoseInertia::SubtractSpeed( const idJointQuat *pose ) {
	const float dt = MS2SEC( times[0] - offsetTime );
	for ( int i = 0; i < offsets.Num(); i++ ) {
		jointOffset_t &o = offsets[i];
		o.turnVel -= TurnBetween( firstTarget[i].q, pose[i].q ) / dt;
		o.turnVel.Truncate( INERTIA_MAX_TURNVEL );
		if ( i > 0 ) {
			o.moveVel -= ( pose[i].t - firstTarget[i].t ) / dt;
			o.moveVel.Truncate( INERTIA_MAX_MOVEVEL );
		}
	}
	needSpeed = false;
}

/*
====================
idPoseInertia::Decay

A critically damped spring pulls the difference to zero, without swinging past it.
====================
*/
void idPoseInertia::Decay( idJointQuat *pose ) {
	const float t = MS2SEC( times[0] - offsetTime );
	const float x = INERTIA_RATE * t;
	if ( x > INERTIA_END ) {
		active = false;
		return;
	}
	const float e = idMath::Exp( -x );
	const float still = ( 1.0f + x ) * e;
	const float moving = t * e;
	for ( int i = 0; i < offsets.Num(); i++ ) {
		const jointOffset_t &o = offsets[i];
		pose[i].q = Turn( pose[i].q, o.turn * still + o.turnVel * moving );
		pose[i].t += o.move * still + o.moveVel * moving;
	}
}

/*
====================
idPoseInertia::Smooth
====================
*/
void idPoseInertia::Smooth( idJointQuat *pose, int numJoints, int time, int start ) {
	if ( numPoses > 0 && ( numJoints != poses[0].Num() || time < times[0] || time - times[0] > INERTIA_MAX_GAP ) ) {
		Reset();
	}
	if ( numPoses == 0 ) {
		firstTime = time;
	}
	if ( numPoses == 0 || time > times[0] ) {
		// the oldest list is used again
		poses[2].Swap( poses[1] );
		poses[1].Swap( poses[0] );
		times[2] = times[1];
		times[1] = times[0];
		times[0] = time;
		starts[1] = starts[0];
		numPoses = Min( numPoses + 1, 3 );
		poses[0].SetNum( numJoints, false );
	}
	starts[0] = start;

	if ( numPoses > 2 && time - firstTime >= INERTIA_MIN_AGE && starts[0] != starts[1] ) {
		Begin( pose );
	}
	if ( active ) {
		if ( needSpeed && times[0] > offsetTime ) {
			SubtractSpeed( pose );
		}
		Decay( pose );
	}

	memcpy( poses[0].Ptr(), pose, numJoints * sizeof( pose[0] ) );
}
