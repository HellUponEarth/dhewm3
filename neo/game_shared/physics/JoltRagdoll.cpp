/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Articulated figures (ragdolls, chains, the parts of torn bodies) on the engine's Jolt world.
//
// idPhysics_AF stays the owner: its bodies hold the state, everything that reads or changes a figure (damage,
// tearing, muscles, pushing doors, saved games) works on them as before. Only the solver is exchanged:
//   JoltBeforeStep  hands Jolt whatever the game changed since the last step: poses, velocities, forces
//   (Step)          idJoltWorld::RunFrame, once per game frame
//   JoltAfterStep   takes the new state, or wakes a resting figure if something moved it
//   JoltEvaluate    called by Evaluate in place of the game's solver: links the clip models, reports impacts and
//                   decides about coming to rest
// Because nothing but the state is shared, a figure may change solvers at any time. It does when it uses what
// Jolt has no part for here (see JoltFindJoints): bound to a master, steering, contact motors, suspensions
// without an engine (idPhysics_AF::SetVehicle).
//
// Gravity is in the external force of every body, as in the original solver, and Jolt gets it from there.

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Game_local.h"
#include "physics/JoltWorld.h"
#include "physics/Physics_AF.h"
#include "physics/Physics_Parametric.h"

idCVar g_physicsJoltRagdolls( "g_physicsJoltRagdolls", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE,
	"with g_physicsJolt 1: simulate ragdolls with Jolt Physics, too; 0 = Doom 3's own ragdolls" );

// a universal joint keeps a limb from turning around itself; skin gives a little
static const float	TWIST_SLACK			= DEG2RAD( 5.0f );
// what a resting figure may be moved by before it counts as disturbed (units per second, radians per second):
// something lying down on it must not start it again, or two bodies would keep each other awake forever
static const float	DISTURB_LINEAR		= 20.0f;
static const float	DISTURB_ANGULAR		= 2.0f;
// next to a moving mover, which may also just turn beside it like a fan
static const float	DISTURB_MOVER		= 0.5f;
// slower than this the figure keeps its pose instead
static const float	MIN_TIME_SCALE		= 0.01f;
// A limb that hangs under another body, this far out of its joint (units), collides with no other body until the
// joint pulled it back to the second distance, and with nothing at all if it hangs behind a wall. The game's solver
// lets the contacts give way there.
static const float	STUCK_DISTANCE		= 2.5f;
static const float	FREED_DISTANCE		= 0.5f;
static const float	MAX_STUCK_TIME		= 2.0f;		// seconds, it may come to rest like that after all
static const float	SNAP_TIME			= 0.5f;		// after so long it is simply put back
// a limb is out of its joint for a moment after many falls, too, and that must not turn a lift around
static const float	PRESSED_TIME		= 0.04f;
// Bodies in a pile can push each other to and fro for long. Once one only crept (units per second) for so many
// seconds it loses this share of its speed every frame. Not if it hangs on the world: lamps and chains swing.
static const float	CREEP_SPEED			= 30.0f;
static const float	CREEP_TIME			= 2.0f;
static const float	CREEP_LOSS			= 0.2f;
// Radians per second. A small part of a torn body that hits an edge would go on at up to 47, seven turns a second.
static const float	MAX_SPIN			= 15.0f;

struct joltFigureBody_t {
	const idAFBody *		body;				// only compared: the figure may have deleted it
	const idClipModel *		clip;
	int						handle;
	idVec3					origin;				// what Jolt has
	idMat3					axis;
	float					mass, linearFriction, angularFriction, bouncyness;
	float					friction;
	bool					stuck;				// out of its joint
	bool					behindWall;			// and something solid is between the two
	idVec3					linear, angular;	// velocity before the step
};

struct joltFigureJoint_t {
	const idAFConstraint *	constraint;			// only compared
	int						handle;
	physJointDesc_t			desc;				// friction 0: that one changes all the time
};

struct joltFigure_t {
	idList<joltFigureBody_t>	bodies;
	idList<joltFigureJoint_t>	joints;
	idList<physContact_t>		contacts;
	float						creepTime;
	bool						hangs;		// one of its joints is on the world
	float						stuckTime;	// how long limbs have been out of their joints
	float						pressedTime;	// how long a mover has been forcing limbs out of their joints or into walls
	int							stamp;		// last frame the world saw it
	float						timeScale;	// Jolt's velocities are the figure's times this
	bool						asleep;		// put to sleep in Jolt
	bool						stepped;	// this frame has a new state for Evaluate
	bool						held;		// this frame the figure stands still
	bool						evaluated;	// Evaluate ran since the last step
	bool						pushPose;	// Jolt may have moved it while the game didn't
	int							vehicle;	// 0: none
	physVehicleDesc_t			engine;		// what the vehicle was made from
	idList<physWheelDesc_t>		wheels;
};

/*
================================================================================================

	What a joint of the game is for Jolt. body1 is the limb (A), body2 what it hangs on (B). All vectors
	are in the space of their body, as the game keeps them.

================================================================================================
*/

/*
====================
SetVec
====================
*/
static void SetVec( float out[3], const idVec3 &v ) {
	out[0] = v.x; out[1] = v.y; out[2] = v.z;
}

/*
====================
Perpendicular
====================
*/
static idVec3 Perpendicular( const idVec3 &axis ) {
	idVec3 a, b;
	axis.OrthogonalBasis( a, b );
	a.Normalize();
	return a;
}

/*
====================
TurnWith

	Turns v the shortest way that takes from to to (unit length)
====================
*/
static idVec3 TurnWith( const idVec3 &v, const idVec3 &from, const idVec3 &to ) {
	const float c = from * to;
	if ( c < -0.999f ) {
		const idVec3 p = Perpendicular( from );
		return p * ( 2.0f * ( p * v ) ) - v;
	}
	const idVec3 k = from.Cross( to );
	return v * c + k.Cross( v ) + k * ( ( k * v ) / ( 1.0f + c ) );
}

/*
====================
idAFConstraint::DescribeJoint
====================
*/
bool idAFConstraint::DescribeJoint( physJointDesc_t &desc ) const {
	return false;
}

/*
====================
idAFConstraint_Fixed::DescribeJoint
====================
*/
bool idAFConstraint_Fixed::DescribeJoint( physJointDesc_t &desc ) const {
	desc.type = PHYS_JOINT_FIXED;
	SetVec( desc.anchorB, offset );
	SetVec( desc.axisB, relAxis[0] );
	SetVec( desc.normalB, relAxis[1] );
	return true;
}

/*
====================
idAFConstraint_ConeLimit::DescribeLimit
====================
*/
void idAFConstraint_ConeLimit::DescribeLimit( physJointDesc_t &desc ) const {
	SetVec( desc.axisA, body1Axis );
	SetVec( desc.normalA, Perpendicular( body1Axis ) );
	SetVec( desc.axisB, coneAxis );
	SetVec( desc.normalB, Perpendicular( coneAxis ) );
	desc.swingNormal = desc.swingSide = idMath::ACos( cosAngle );
}

/*
====================
idAFConstraint_PyramidLimit::DescribeLimit
====================
*/
void idAFConstraint_PyramidLimit::DescribeLimit( physJointDesc_t &desc ) const {
	SetVec( desc.axisA, body1Axis );
	SetVec( desc.normalA, Perpendicular( body1Axis ) );
	SetVec( desc.axisB, pyramidBasis[2] );
	SetVec( desc.normalB, pyramidBasis[0] );
	desc.swingNormal = idMath::ACos( cosAngle[1] );
	desc.swingSide = idMath::ACos( cosAngle[0] );
	desc.pyramid = true;
}

/*
====================
idAFConstraint_BallAndSocketJoint::DescribeJoint
====================
*/
bool idAFConstraint_BallAndSocketJoint::DescribeJoint( physJointDesc_t &desc ) const {
	desc.type = PHYS_JOINT_SWINGTWIST;
	SetVec( desc.anchorA, anchor1 );
	SetVec( desc.anchorB, anchor2 );
	if ( coneLimit ) {
		coneLimit->DescribeLimit( desc );
	} else if ( pyramidLimit ) {
		pyramidLimit->DescribeLimit( desc );
	}
	desc.friction = GetFriction();
	return true;
}

/*
====================
idAFConstraint_UniversalJoint::DescribeJoint
====================
*/
bool idAFConstraint_UniversalJoint::DescribeJoint( physJointDesc_t &desc ) const {
	desc.type = PHYS_JOINT_SWINGTWIST;
	SetVec( desc.anchorA, anchor1 );
	SetVec( desc.anchorB, anchor2 );
	SetVec( desc.axisB, -shaft2 );
	SetVec( desc.normalB, axis2 );
	if ( coneLimit ) {
		coneLimit->DescribeLimit( desc );
	} else if ( pyramidLimit ) {
		pyramidLimit->DescribeLimit( desc );
	}
	// The cardan axes line up when both shafts do. Seen from the middle of the limit, axis2 is turned along;
	// the limb's normal then has the same angle to its cardan axis as the limit's normal has to that.
	const idVec3 middle( desc.axisB[0], desc.axisB[1], desc.axisB[2] );
	const idVec3 normal( desc.normalB[0], desc.normalB[1], desc.normalB[2] );
	const idVec3 cardan = TurnWith( axis2, -shaft2, middle );
	const float c = cardan * normal, s = cardan.Cross( normal ) * middle;
	SetVec( desc.axisA, shaft1 );
	SetVec( desc.normalA, axis1 * c + shaft1.Cross( axis1 ) * s );
	desc.limits[0] = -TWIST_SLACK;
	desc.limits[1] = TWIST_SLACK;
	desc.friction = GetFriction();
	return true;
}

/*
====================
idAFConstraint_Hinge::DescribeJoint
====================
*/
bool idAFConstraint_Hinge::DescribeJoint( physJointDesc_t &desc ) const {
	if ( steering ) {
		return false;
	}
	desc.type = PHYS_JOINT_HINGE;
	SetVec( desc.anchorA, anchor1 );
	SetVec( desc.anchorB, anchor2 );
	SetVec( desc.axisA, axis1 );
	SetVec( desc.axisB, axis2 );
	SetVec( desc.normalA, Perpendicular( axis1 ) );
	SetVec( desc.normalB, Perpendicular( axis2 ) );
	if ( coneLimit ) {
		coneLimit->DescribeHingeLimit( axis1, axis2, desc );
	}
	desc.friction = GetFriction();
	return true;
}

/*
====================
idAFConstraint_ConeLimit::DescribeHingeLimit

	The game limits a hinge with a cone, too: the angle between an axis of the limb and the cone's axis. Only the
	parts of both across the hinge change with its angle.
====================
*/
void idAFConstraint_ConeLimit::DescribeHingeLimit( const idVec3 &hinge1, const idVec3 &hinge2, physJointDesc_t &desc ) const {
	idVec3 across1 = body1Axis - hinge1 * ( hinge1 * body1Axis );
	idVec3 across2 = coneAxis - hinge2 * ( hinge2 * coneAxis );
	const float along = ( hinge1 * body1Axis ) * ( hinge2 * coneAxis );
	const float size = across1.Normalize() * across2.Normalize();
	if ( size < 0.01f || cosAngle - along <= -size ) {
		return;		// no angle of the hinge reaches the cone
	}
	SetVec( desc.normalA, across1 );
	SetVec( desc.normalB, across2 );
	desc.limits[1] = idMath::ACos( Min( ( cosAngle - along ) / size, 1.0f ) );
	desc.limits[0] = -desc.limits[1];
}

/*
====================
idAFConstraint_Spring::DescribeJoint

	Only the shortest and longest it may be: idPhysics_AF::JoltBeforeStep adds the force of the spring
====================
*/
bool idAFConstraint_Spring::DescribeJoint( physJointDesc_t &desc ) const {
	desc.type = PHYS_JOINT_DISTANCE;
	SetVec( desc.anchorA, anchor1 );
	SetVec( desc.anchorB, anchor2 );
	desc.limits[0] = minLength;
	desc.limits[1] = maxLength > 0.0f ? maxLength : 1e5f;
	return true;
}

/*
====================
idAFConstraint_Suspension::DescribeWheel
====================
*/
void idAFConstraint_Suspension::DescribeWheel( physWheelDesc_t &desc ) const {
	desc = wheel;
	SetVec( desc.position, localOrigin + localAxis[2] * suspensionUp );
	desc.suspensionMin = 0.0f;
	desc.suspensionMax = suspensionUp + suspensionDown;
}

/*
====================
idAFConstraint_Suspension::SetWheelState

	Leaves what Evaluate leaves for the game's solver
====================
*/
void idAFConstraint_Suspension::SetWheelState( const physWheelState_t &state ) {
	const idVec3 origin( state.origin[0], state.origin[1], state.origin[2] );
	const idVec3 up = localAxis[2] * body1->GetWorldAxis();
	wheelOffset = ( origin - body1->GetWorldOrigin() ) * body1->GetWorldAxis().Transpose();
	spin = state.speed;
	trace.endpos = origin;
	trace.fraction = state.onGround ? 0.5f : 1.0f;
	trace.c.point = origin - up * wheel.radius;
	trace.c.normal = up;
	trace.c.material = state.groundMaterial;
}

/*
================================================================================================

	The figure's bodies in Jolt

================================================================================================
*/

/*
====================
idPhysics_AF::JoltFindJoints

	  false: this figure needs the game's own solver
====================
*/
bool idPhysics_AF::JoltFindJoints( idList<joltFigureJoint_t> &joints ) const {
	joints.SetNum( 0, false );
	if ( masterBody || !self || !bodies.Num() || !( g_physicsJoltRagdolls.GetBool() || vehicle.size ) ) {
		return false;
	}
	for ( int i = 0; i < bodies.Num(); i++ ) {
		const idAFBody *body = bodies[i];
		if ( body->fl.useFrictionDir || body->fl.useContactMotorDir || !body->clipModel || !body->clipModel->IsTraceModel() ) {
			return false;
		}
	}
	for ( int i = 0; i < constraints.Num(); i++ ) {
		const idAFConstraint *c = constraints[i];
		if ( c->type == CONSTRAINT_SUSPENSION && vehicle.size ) {
			continue;		// a wheel, not a joint
		}
		joltFigureJoint_t &j = joints.Alloc();
		memset( &j, 0, sizeof( j ) );		// compared with memcmp
		j.desc.Init( PHYS_JOINT_FIXED, 0, 0 );
		j.constraint = c;
		if ( !c->DescribeJoint( j.desc ) ) {
			return false;
		}
		j.desc.friction = 0.0f;
		j.desc.collide = !c->fl.noCollision;
		// the indexes, until the bodies have handles
		j.desc.bodyA = bodies.FindIndex( c->body1 );
		j.desc.bodyB = c->body2 ? bodies.FindIndex( c->body2 ) : -1;
		if ( j.desc.bodyA < 0 || ( c->body2 && j.desc.bodyB < 0 ) ) {
			return false;
		}
	}
	idList<physWheelDesc_t> wheels;
	return !vehicle.size || JoltFindWheels( wheels ) >= 0;
}

/*
====================
idPhysics_AF::JoltFits
====================
*/
bool idPhysics_AF::JoltFits( const idList<joltFigureJoint_t> &joints ) const {
	const joltFigure_t &f = *joltFigure;
	if ( f.bodies.Num() != bodies.Num() || f.joints.Num() != joints.Num() ) {
		return false;
	}
	for ( int i = 0; i < bodies.Num(); i++ ) {
		const joltFigureBody_t &b = f.bodies[i];
		const idAFBody *body = bodies[i];
		if ( b.body != body || b.clip != body->clipModel || b.mass != body->mass || b.linearFriction != body->linearFriction ||
				b.angularFriction != body->angularFriction || b.bouncyness != body->bouncyness ) {
			return false;
		}
	}
	for ( int i = 0; i < joints.Num(); i++ ) {
		if ( f.joints[i].constraint != joints[i].constraint || memcmp( &f.joints[i].desc, &joints[i].desc, sizeof( physJointDesc_t ) ) != 0 ) {
			return false;
		}
	}
	if ( vehicle.size || f.vehicle ) {
		idList<physWheelDesc_t> wheels;
		return JoltFindWheels( wheels ) >= 0 && f.vehicle && memcmp( &f.engine, &vehicle, sizeof( vehicle ) ) == 0 &&
				f.wheels.Num() == wheels.Num() && memcmp( f.wheels.Ptr(), wheels.Ptr(), wheels.Num() * sizeof( wheels[0] ) ) == 0;
	}
	return true;
}

/*
====================
idPhysics_AF::JoltCreate
====================
*/
bool idPhysics_AF::JoltCreate( const idList<joltFigureJoint_t> &joints ) {
	JoltRelease();
	idPhysicsService *ps = gameJolt.Service();
	joltFigure = new joltFigure_t;
	joltFigure_t &f = *joltFigure;
	f.stamp = 0;
	f.stuckTime = 0.0f;
	f.pressedTime = 0.0f;
	f.creepTime = 0.0f;
	f.hangs = false;
	f.timeScale = 1.0f;
	f.asleep = false;
	f.stepped = false;
	f.held = false;
	f.evaluated = true;
	f.pushPose = false;
	f.vehicle = 0;
	gameJolt.RegisterFigure( this );

	for ( int i = 0; i < bodies.Num(); i++ ) {
		const idAFBody *body = bodies[i];
		joltFigureBody_t &b = f.bodies.Alloc();
		b.body = body;
		b.clip = body->clipModel;
		b.origin = body->current->worldOrigin;
		b.axis = body->current->worldAxis;
		b.mass = body->mass;
		b.linearFriction = body->linearFriction;
		b.angularFriction = body->angularFriction;
		b.bouncyness = body->bouncyness;
		b.friction = -1.0f;
		b.stuck = false;
		b.behindWall = false;
		b.linear.Zero();
		b.angular.Zero();

		physBodyDesc_t desc;
		b.handle = 0;
		if ( gameJolt.DescribeClipModel( body->clipModel, desc ) && desc.shape == PHYS_SHAPE_CONVEX ) {
			desc.motion = PHYS_MOTION_DYNAMIC;
			desc.layer = PHYS_LAYER_MOVING;
			desc.mass = body->mass;
			desc.restitution = body->bouncyness;
			// the game takes this share of the speed away 60 times a second
			desc.linearDamping = body->linearFriction * USERCMD_HZ;
			desc.angularDamping = body->angularFriction * USERCMD_HZ;
			desc.gravityFactor = 0.0f;
			desc.userData = idJoltWorld::EntityUserData( self );
			desc.continuous = true;
			memcpy( desc.origin, b.origin.ToFloatPtr(), sizeof( desc.origin ) );
			memcpy( desc.axis, b.axis.ToFloatPtr(), sizeof( desc.axis ) );
			b.handle = ps->CreateBody( desc );
		}
		if ( !b.handle ) {
			JoltRelease();
			return false;
		}
		ps->SetBodyMass( b.handle, body->mass, body->inertiaTensor.ToFloatPtr() );
		ps->SetBodyReportsContacts( b.handle, true );
	}
	for ( int i = 0; i < joints.Num(); i++ ) {
		joltFigureJoint_t &j = f.joints.Alloc();
		memcpy( &j, &joints[i], sizeof( j ) );
		f.hangs |= j.desc.bodyB < 0;
		physJointDesc_t desc = j.desc;
		desc.bodyA = f.bodies[desc.bodyA].handle;
		desc.bodyB = desc.bodyB >= 0 ? f.bodies[desc.bodyB].handle : gameJolt.WorldBody();
		j.handle = ps->CreateJoint( desc );
	}
	if ( vehicle.size && !JoltCreateVehicle() ) {
		JoltRelease();
		return false;
	}
	return true;
}

/*
====================
idPhysics_AF::JoltRelease
====================
*/
void idPhysics_AF::JoltRelease( void ) {
	if ( !joltFigure ) {
		return;
	}
	if ( gameJolt.IsActive() ) {
		for ( int i = 0; i < joltFigure->bodies.Num(); i++ ) {
			gameJolt.Service()->DestroyBody( joltFigure->bodies[i].handle );		// and its joints
		}
	}
	gameJolt.UnregisterFigure( this );
	JoltForget();
}

/*
====================
idPhysics_AF::JoltForget
====================
*/
void idPhysics_AF::JoltForget( void ) {
	delete joltFigure;
	joltFigure = NULL;
}

/*
====================
idPhysics_AF::JoltStamp
====================
*/
int idPhysics_AF::JoltStamp( void ) const {
	return joltFigure ? joltFigure->stamp : -1;
}

/*
====================
idPhysics_AF::JoltPressed
====================
*/
bool idPhysics_AF::JoltPressed( void ) const {
	return joltFigure && current.atRest < 0 && joltFigure->pressedTime >= PRESSED_TIME;
}

/*
====================
idPhysics_AF::JoltBodyId
====================
*/
int idPhysics_AF::JoltBodyId( int handle ) const {
	for ( int i = 0; joltFigure && i < joltFigure->bodies.Num(); i++ ) {
		if ( joltFigure->bodies[i].handle == handle ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idPhysics_AF::JoltBeforeStep

	  false: Jolt doesn't simulate this figure
====================
*/
bool idPhysics_AF::JoltBeforeStep( float seconds, int stamp ) {
	idPhysicsService *ps = gameJolt.Service();

	const bool resting = current.atRest >= 0;
	bool same = joltFigure && joltFigure->asleep && resting && !changedAF && !masterBody && ( g_physicsJoltRagdolls.GetBool() || vehicle.size ) &&
				joltFigure->bodies.Num() == bodies.Num() && joltFigure->joints.Num() + joltFigure->wheels.Num() == constraints.Num();
	for ( int i = 0; same && i < bodies.Num(); i++ ) {
		same = joltFigure->bodies[i].body == bodies[i] && joltFigure->bodies[i].clip == bodies[i]->clipModel;
	}
	if ( same ) {
		// the many dead bodies of a level: only look whether something carried them away
		joltFigure->stamp = stamp;
		joltFigure->contacts.SetNum( 0, false );
		for ( int i = 0; i < bodies.Num(); i++ ) {
			joltFigureBody_t &b = joltFigure->bodies[i];
			const AFBodyPState_t *state = bodies[i]->current;
			if ( b.origin != state->worldOrigin || b.axis != state->worldAxis ) {
				b.origin = state->worldOrigin;
				b.axis = state->worldAxis;
				ps->SetBodyTransform( b.handle, b.origin.ToFloatPtr(), b.axis.ToFloatPtr(), false );
			}
		}
		return true;
	}

	static idList<joltFigureJoint_t> joints;
	if ( !JoltFindJoints( joints ) || ( !( joltFigure && JoltFits( joints ) ) && !JoltCreate( joints ) ) ) {
		JoltRelease();
		return false;
	}
	joltFigure_t &f = *joltFigure;
	f.stamp = stamp;
	f.contacts.SetNum( 0, false );
	f.stepped = false;
	f.held = false;

	const float scale = JoltTimeScale( gameLocal.time );
	// at rest, stopped in time, or its entity doesn't think (dormant, hidden from every player)
	const bool still = resting || scale < MIN_TIME_SCALE || !f.evaluated;
	const float timeStep = seconds * scale;

	if ( !still ) {
		current.lastTimeStep = timeStep;
		UpdateFrictionDents( gameLocal.time );
		ApplyMuscles( timeStep );
		for ( int i = 0; i < constraints.Num(); i++ ) {
			if ( constraints[i]->type == CONSTRAINT_SPRING ) {
				constraints[i]->Evaluate( 1.0f / timeStep );
			}
		}
		for ( int i = 0; i < f.joints.Num(); i++ ) {
			physJointDesc_t desc;
			desc.Init( PHYS_JOINT_FIXED, 0, 0 );
			f.joints[i].constraint->DescribeJoint( desc );
			ps->SetJointFriction( f.joints[i].handle, af_skipFriction.GetBool() ? 0.0f : desc.friction );
		}
		if ( f.vehicle ) {
			ps->SetVehicleInput( f.vehicle, vehicleInput[0], vehicleInput[1], vehicleInput[2], vehicleInput[3] );
		}
	}

	// A rest in between doesn't count: neighbours in a pile wake each other.
	// comeToRest is off while somebody drives, who may well want to go slowly
	bool creeps = !f.hangs && !muscles.Num() && ( comeToRest || !f.vehicle );
	for ( int i = 0; creeps && i < bodies.Num(); i++ ) {
		creeps = bodies[i]->current->spatialVelocity.SubVec3(0).LengthSqr() < Square( CREEP_SPEED );
	}
	if ( !still ) {
		f.creepTime = creeps ? f.creepTime + timeStep : 0.0f;
	}
	const float keep = f.creepTime > CREEP_TIME ? gameLocal.StepFactor( 1.0f - CREEP_LOSS ) : 1.0f;

	for ( int i = 0; i < bodies.Num(); i++ ) {
		idAFBody *body = bodies[i];
		joltFigureBody_t &b = f.bodies[i];
		AFBodyPState_t *state = body->current;

		// A limb that is out of its joint still collides with the level: it would sink into the floor, and be thrown
		// out of there again as soon as it is back.
		const int mask = b.behindWall || !enableCollision ? 0 : b.stuck ? body->clipMask & CONTENTS_SOLID : body->clipMask;
		ps->SetBodyFilter( b.handle, self->entityNumber + 1, b.stuck ? 0 : body->clipModel->GetContents(), mask,
							!b.stuck && selfCollision && body->fl.selfCollision && !af_skipSelfCollision.GetBool() );
		if ( f.pushPose || b.origin != state->worldOrigin || b.axis != state->worldAxis ) {
			b.origin = state->worldOrigin;
			b.axis = state->worldAxis;
			ps->SetBodyTransform( b.handle, b.origin.ToFloatPtr(), b.axis.ToFloatPtr(), !still );
		}
		if ( still ) {
			continue;
		}

		// Jolt multiplies the roots of both frictions, the world and everything else there has 0.6
		const float friction = af_skipFriction.GetBool() ? 0.0f : body->contactFriction * GetContactFrictionScale();
		if ( friction != b.friction ) {
			b.friction = friction;
			ps->SetBodyFriction( b.handle, friction * friction / JOLT_DEFAULT_FRICTION );
		}

		idVec3 linear = state->spatialVelocity.SubVec3(0) * keep + state->externalForce.SubVec3(0) * ( body->invMass * timeStep );
		idVec3 angular = state->spatialVelocity.SubVec3(1) * keep + body->GetInverseWorldInertia() * state->externalForce.SubVec3(1) * timeStep;
		state->externalForce.Zero();
		if ( angular.LengthSqr() > Square( MAX_SPIN ) ) {
			angular *= MAX_SPIN * angular.LengthFast() / angular.LengthSqr();
		}
		b.linear = linear;
		b.angular = angular;
		linear *= scale;
		angular *= scale;
		ps->SetBodyVelocity( b.handle, linear.ToFloatPtr(), angular.ToFloatPtr() );		// wakes it
	}
	f.pushPose = false;

	if ( still ) {
		if ( !f.asleep ) {
			for ( int i = 0; i < f.bodies.Num(); i++ ) {
				ps->SleepBody( f.bodies[i].handle );
			}
			f.asleep = true;
		}
		if ( !resting ) {
			// something may bump into it while the game holds it still
			f.pushPose = true;
			f.asleep = false;
			f.held = true;
		}
		return true;
	}
	f.asleep = false;
	f.timeScale = scale;
	f.stepped = true;
	f.evaluated = false;
	return true;
}

/*
====================
idPhysics_AF::JoltAfterStep

	  Before any entity thinks, so what they do to the figure this frame comes on top of the new state.
====================
*/
void idPhysics_AF::JoltAfterStep( void ) {
	joltFigure_t &f = *joltFigure;
	if ( f.bodies.Num() != bodies.Num() || ( !f.stepped && !( f.asleep && current.atRest >= 0 ) ) ) {
		return;
	}
	idPhysicsService *ps = gameJolt.Service();
	static idList<physBodyState_t> states;
	states.SetNum( f.bodies.Num(), false );
	bool awake = f.stepped, disturbed = false, carried = false;
	for ( int i = 0; i < f.bodies.Num(); i++ ) {
		physBodyState_t &st = states[i];
		if ( !ps->GetBodyState( f.bodies[i].handle, st ) ) {
			return;
		}
		if ( !f.stepped && st.awake ) {
			const idVec3 linear( st.linearVelocity[0], st.linearVelocity[1], st.linearVelocity[2] );
			const idVec3 angular( st.angularVelocity[0], st.angularVelocity[1], st.angularVelocity[2] );
			awake = true;
			disturbed |= linear.LengthSqr() > Square( DISTURB_LINEAR ) || angular.LengthSqr() > Square( DISTURB_ANGULAR );
			carried |= linear.LengthSqr() > Square( DISTURB_MOVER );
		}
	}
	if ( !awake ) {
		return;
	}
	const bool atMover = gameJolt.MoverTouches( GetAbsBounds().Expand( 2.0f ) );
	if ( !f.stepped && atMover ) {
		// what lies on a lift goes along however slow it is, also down, where the lift only takes its support away
		for ( int i = 0; !carried && i < contacts.Num(); i++ ) {
			const idEntity *ground = gameLocal.entities[contacts[i].entityNum];
			carried = ground && ground->GetPhysics()->IsType( idPhysics_Parametric::Type ) && contacts[i].normal * gravityNormal < -0.5f;
		}
		disturbed |= carried;
	}
	if ( !f.stepped && ( !disturbed || noImpact ) ) {
		for ( int i = 0; i < f.bodies.Num(); i++ ) {
			const joltFigureBody_t &b = f.bodies[i];
			ps->SetBodyTransform( b.handle, b.origin.ToFloatPtr(), b.axis.ToFloatPtr(), false );
			ps->SetBodyVelocity( b.handle, vec3_origin.ToFloatPtr(), vec3_origin.ToFloatPtr() );
			ps->SleepBody( b.handle );
		}
		return;
	}

	if ( disturbed ) {
		f.timeScale = 1.0f;
		current.lastTimeStep = MS2SEC( gameLocal.msec );
	}
	bool anyThrough = false;
	for ( int i = 0; i < f.bodies.Num(); i++ ) {
		const physBodyState_t &st = states[i];
		joltFigureBody_t &b = f.bodies[i];
		AFBodyPState_t *state = bodies[i]->current;
		const idVec3 oldOrigin = b.origin;
		const idMat3 oldAxis = b.axis;
		b.origin.Set( st.origin[0], st.origin[1], st.origin[2] );
		b.axis = idMat3( st.axis[0], st.axis[1], st.axis[2], st.axis[3], st.axis[4], st.axis[5], st.axis[6], st.axis[7], st.axis[8] );
		const bool through = idJoltWorld::GoesThroughWall( self, bodies[i]->clipModel, oldOrigin, oldAxis, b.origin, b.axis );
		if ( through ) {
			b.origin = oldOrigin;
			b.axis = oldAxis;
			f.pushPose = true;
			anyThrough = true;
		}
		state->worldOrigin = b.origin;
		state->worldAxis = b.axis;
		idVec3 linear = idVec3( st.linearVelocity[0], st.linearVelocity[1], st.linearVelocity[2] ) / f.timeScale;
		idVec3 angular = idVec3( st.angularVelocity[0], st.angularVelocity[1], st.angularVelocity[2] ) / f.timeScale;
		if ( through ) {
			linear.Zero();
			angular.Zero();
		}
		// TestIfAtRest needs it: at the top of its flight a body is slow, too
		bodies[i]->acceleration.SubVec3(0) = ( linear - state->spatialVelocity.SubVec3(0) ) / current.lastTimeStep;
		bodies[i]->acceleration.SubVec3(1) = ( angular - state->spatialVelocity.SubVec3(1) ) / current.lastTimeStep;
		state->spatialVelocity.SubVec3(0) = linear;
		state->spatialVelocity.SubVec3(1) = angular;
	}
	JoltFindStuck();
	JoltReadWheels();
	// goes on while the mover waits, or it would press on again and again
	const bool forced = ( anyThrough || f.stuckTime > 0.0f ) && ( atMover || f.pressedTime >= PRESSED_TIME );
	f.pressedTime = forced ? f.pressedTime + MS2SEC( gameLocal.msec ) : 0.0f;
	if ( disturbed ) {
		f.asleep = false;
		f.stepped = true;
		f.evaluated = false;
		Activate();			// and adds gravity
	} else {
		AddGravity();		// for the next step
	}
}

/*
====================
idPhysics_AF::JoltJointGap

	The way the limb would have to go to be back in its joint
====================
*/
idVec3 idPhysics_AF::JoltJointGap( const physJointDesc_t &desc ) const {
	const joltFigureBody_t &limb = joltFigure->bodies[desc.bodyA];
	const joltFigureBody_t &parent = joltFigure->bodies[desc.bodyB];
	return parent.origin + idVec3( desc.anchorB[0], desc.anchorB[1], desc.anchorB[2] ) * parent.axis
		- limb.origin - idVec3( desc.anchorA[0], desc.anchorA[1], desc.anchorA[2] ) * limb.axis;
}

/*
====================
idPhysics_AF::JoltFindStuck

	Finds the limbs that something holds back, and puts them back in place if it does so for long
====================
*/
void idPhysics_AF::JoltFindStuck( void ) {
	joltFigure_t &f = *joltFigure;
	bool any = false;
	for ( int i = 0; i < f.joints.Num(); i++ ) {
		const physJointDesc_t &desc = f.joints[i].desc;
		if ( desc.type == PHYS_JOINT_DISTANCE || desc.bodyB < 0 ) {
			continue;
		}
		joltFigureBody_t &limb = f.bodies[desc.bodyA];
		const idVec3 gap = JoltJointGap( desc );
		limb.stuck = gap.LengthSqr() > Square( limb.stuck ? FREED_DISTANCE : STUCK_DISTANCE );
		limb.behindWall = limb.stuck && ( idJoltWorld::GoesThroughWall( self, limb.clip, limb.origin, limb.axis, limb.origin + gap, limb.axis ) ||
										idJoltWorld::GoesThroughWall( self, limb.clip, limb.origin + gap, limb.axis, limb.origin, limb.axis ) );
		any |= limb.stuck;
	}
	const int snaps = (int)( f.stuckTime / SNAP_TIME );
	f.stuckTime = any ? f.stuckTime + MS2SEC( gameLocal.msec ) : 0.0f;
	if ( (int)( f.stuckTime / SNAP_TIME ) <= snaps ) {
		return;
	}
	idList<idVec3> inside;
	inside.SetNum( f.bodies.Num() );
	for ( int i = 0; i < inside.Num(); i++ ) {
		inside[i] = f.bodies[i].origin;
	}
	// Again and again, because what hangs on a limb has to follow it and may be listed before it
	for ( int pass = 0; any && pass < f.joints.Num(); pass++ ) {
		any = false;
		for ( int i = 0; i < f.joints.Num(); i++ ) {
			const physJointDesc_t &desc = f.joints[i].desc;
			if ( desc.type == PHYS_JOINT_DISTANCE || desc.bodyB < 0 ) {
				continue;
			}
			const idVec3 gap = JoltJointGap( desc );
			if ( gap.LengthSqr() > Square( FREED_DISTANCE ) ) {
				f.bodies[desc.bodyA].origin += gap;
				AFBodyPState_t *state = bodies[desc.bodyA]->current;
				state->worldOrigin = f.bodies[desc.bodyA].origin;
				state->spatialVelocity.Zero();
				any = true;
			}
		}
	}
	// the limb may have been above the floor and what it hangs on below
	KeepInside( inside );
	for ( int i = 0; i < f.bodies.Num(); i++ ) {
		f.bodies[i].origin = bodies[i]->current->worldOrigin;
	}
	f.pushPose = true;
}

/*
====================
idPhysics_AF::KeepInside

	Collision surfaces have one side only: a body with its middle below the floor falls out of the level. That happens
	when a cut leaves a bone with its middle elsewhere, or when an animation goes through a wall. The whole figure
	moves until nothing is between each body and a point in the level, because bodies moved one by one would tear at
	their joints and fly about.
====================
*/
void idPhysics_AF::KeepInside( const idList<idVec3> &inside ) {
	for ( int tries = 0; tries < 4; tries++ ) {
		idVec3 push = vec3_origin;
		for ( int i = 0; i < bodies.Num(); i++ ) {
			const idVec3 &middle = bodies[i]->current->worldOrigin;
			trace_t trace;
			if ( gameLocal.clip.TracePoint( trace, inside[i], middle, CONTENTS_SOLID, self ) ) {
				const idVec3 out = trace.c.normal * ( ( trace.endpos - middle ) * trace.c.normal + 1.0f );
				if ( out.LengthSqr() > push.LengthSqr() ) {
					push = out;
				}
			}
		}
		if ( push == vec3_origin ) {
			return;
		}
		for ( int i = 0; i < bodies.Num(); i++ ) {
			bodies[i]->current->worldOrigin += push;
		}
	}
}

/*
====================
idPhysics_AF::JoltAddContact
====================
*/
void idPhysics_AF::JoltAddContact( const physContact_t &contact ) {
	// the first few of a frame make the sounds and marks
	if ( joltFigure && joltFigure->contacts.Num() < 16 ) {
		joltFigure->contacts.Append( contact );
	}
}

/*
====================
idPhysics_AF::JoltImpacts

	  what CollisionImpulse does for the game's solver, without the impulse on the figure: Jolt did that part.
	  true: the figure should come to rest
====================
*/
bool idPhysics_AF::JoltImpacts( void ) {
	idList<physContact_t> contacts = joltFigure->contacts;
	joltFigure->contacts.SetNum( 0, false );
	for ( int i = 0; i < contacts.Num(); i++ ) {
		const physContact_t &c = contacts[i];
		idEntity *other = idJoltWorld::EntityFromUserData( c.otherUserData );
		const int id = JoltBodyId( c.body );
		if ( other == self || id < 0 || id >= bodies.Num() ) {
			continue;
		}
		trace_t collision;
		memset( &collision, 0, sizeof( collision ) );
		collision.endpos = bodies[id]->current->worldOrigin;
		collision.endAxis = bodies[id]->current->worldAxis;
		collision.c.type = CONTACT_TRMVERTEX;
		collision.c.point.Set( c.point[0], c.point[1], c.point[2] );
		collision.c.normal.Set( c.normal[0], c.normal[1], c.normal[2] );
		collision.c.dist = collision.c.normal * collision.c.point;
		collision.c.contents = CONTENTS_SOLID;
		collision.c.material = c.otherMaterial;
		collision.c.entityNum = other ? other->entityNumber : ENTITYNUM_WORLD;
		if ( other && other->GetPhysics()->IsType( idPhysics_AF::Type ) && gameJolt.IsSimulated( other ) ) {
			collision.c.id = Max( static_cast<idPhysics_AF *>( other->GetPhysics() )->JoltBodyId( c.otherBody ), 0 );
		}
		const float speed = idJoltWorld::HitOther( self, id, other, collision, joltFigure->bodies[id].linear, joltFigure->bodies[id].angular,
														c.speed / joltFigure->timeScale, bodies[id]->bouncyness );
		if ( self->Collide( collision, collision.c.normal * -speed ) ) {
			return true;
		}
		if ( !joltFigure ) {
			break;
		}
	}
	return false;
}

/*
====================
idPhysics_AF::JoltEvaluate

	  false: Jolt did nothing for this figure this frame (it is new, or a cinematic holds the world), the game's
	  solver goes on from the same state
====================
*/
bool idPhysics_AF::JoltEvaluate( float timeStep, bool &moved ) {
	moved = false;
	if ( !joltFigure ) {
		return false;
	}
	joltFigure->evaluated = true;
	if ( joltFigure->held ) {
		return true;
	}
	if ( !joltFigure->stepped ) {
		return false;
	}
	joltFigure->stepped = false;
	moved = true;

	DebugDraw();
	if ( contacts.Num() ) {
		ClearContacts();
	}
	current.pushVelocity.Zero();
	UpdateClipModels();

	if ( JoltImpacts() ) {
		current.atRest = gameLocal.time;
		comeToRest = true;
	}
	const bool stuck = joltFigure && joltFigure->stuckTime > 0.0f && joltFigure->stuckTime < MAX_STUCK_TIME;
	// Gravity is added after a step, for the next one (JoltAfterStep), and Activate adds it only to a figure that was
	// at rest. One that starts awake, like a character shot where it stands, had no force at all in its first step:
	// no speed and no acceleration, so it came to rest standing.
	const bool firstStep = current.atRest < 0 && current.activateTime == 0.0f;
	if ( firstStep ) {
		current.activateTime += timeStep;
	}
	if ( comeToRest && !firstStep && TestIfAtRest( timeStep ) && !stuck ) {
		// what it lies on wakes it when that moves
		EvaluateContacts();
		Rest();
	} else {
		for ( int i = 0; i < bodies.Num(); i++ ) {
			if ( bodies[i]->current->spatialVelocity.SubVec3(0).LengthSqr() > Square( JOLT_WAKE_SPEED ) ) {
				// only what is at rest, for the others the time without movement would start again and again
				for ( int j = 0; j < contactEntities.Num(); j++ ) {
					idEntity *ent = contactEntities[j].GetEntity();
					if ( ent && ent->GetPhysics()->IsAtRest() ) {
						ent->ActivatePhysics( self );
					}
				}
				break;
			}
		}
	}
	if ( IsOutsideWorld() ) {
		gameLocal.Warning( "articulated figure moved outside world bounds for entity '%s' type '%s' at (%s)",
							self->name.c_str(), self->GetType()->classname, bodies[0]->current->worldOrigin.ToString(0) );
		Rest();
	}
	return true;
}

/*
====================
idPhysics_AF::JoltTimeScale
====================
*/
float idPhysics_AF::JoltTimeScale( int endTimeMSec ) const {
	const float time = MS2SEC( endTimeMSec );
	if ( timeScaleRampStart < time && timeScaleRampEnd > time ) {
		return ( time - timeScaleRampStart ) / ( timeScaleRampEnd - timeScaleRampStart );
	}
	return af_timeScale.GetFloat() != 1.0f ? af_timeScale.GetFloat() : timeScale;
}

/*
================================================================================================

	Vehicles: the suspensions of a figure with an engine are the wheels of one Jolt vehicle

================================================================================================
*/

/*
====================
idPhysics_AF::SetVehicle
====================
*/
void idPhysics_AF::SetVehicle( const physVehicleDesc_t &desc ) {
	memcpy( &vehicle, &desc, sizeof( vehicle ) );		// compared with memcmp
	vehicle.body = 0;
	vehicle.wheels = NULL;
	vehicle.numWheels = 0;
}

/*
====================
idPhysics_AF::DriveVehicle
====================
*/
void idPhysics_AF::DriveVehicle( float drive, float steer, float brake, float handBrake ) {
	vehicleInput[0] = drive;
	vehicleInput[1] = steer;
	vehicleInput[2] = brake;
	vehicleInput[3] = handBrake;
}

/*
====================
idPhysics_AF::IsJoltVehicle
====================
*/
bool idPhysics_AF::IsJoltVehicle( void ) const {
	return joltFigure && joltFigure->vehicle;
}

/*
====================
idPhysics_AF::JoltFindWheels
====================
*/
int idPhysics_AF::JoltFindWheels( idList<physWheelDesc_t> &wheels ) const {
	int hull = -1;
	wheels.SetNum( 0, false );
	for ( int i = 0; i < constraints.Num(); i++ ) {
		if ( constraints[i]->type != CONSTRAINT_SUSPENSION ) {
			continue;
		}
		const int id = bodies.FindIndex( constraints[i]->body1 );
		if ( id < 0 || constraints[i]->body2 || ( hull >= 0 && id != hull ) || wheels.Num() == PHYS_MAX_WHEELS ) {
			return -1;
		}
		hull = id;
		physWheelDesc_t &wheel = wheels.Alloc();
		memset( &wheel, 0, sizeof( wheel ) );		// compared with memcmp
		static_cast<const idAFConstraint_Suspension *>( constraints[i] )->DescribeWheel( wheel );
	}
	return hull;
}

/*
====================
idPhysics_AF::JoltCreateVehicle
====================
*/
bool idPhysics_AF::JoltCreateVehicle( void ) {
	joltFigure_t &f = *joltFigure;
	const int hull = JoltFindWheels( f.wheels );
	if ( hull < 0 ) {
		return false;
	}
	memcpy( &f.engine, &vehicle, sizeof( vehicle ) );
	physVehicleDesc_t desc = vehicle;
	desc.body = f.bodies[hull].handle;
	desc.wheels = f.wheels.Ptr();
	desc.numWheels = f.wheels.Num();
	f.vehicle = gameJolt.Service()->CreateVehicle( desc );
	return f.vehicle != 0;
}

/*
====================
idPhysics_AF::JoltReadWheels
====================
*/
void idPhysics_AF::JoltReadWheels( void ) {
	if ( !joltFigure->vehicle ) {
		return;
	}
	for ( int i = 0, wheel = 0; i < constraints.Num(); i++ ) {
		physWheelState_t state;
		if ( constraints[i]->type == CONSTRAINT_SUSPENSION && gameJolt.Service()->GetWheelState( joltFigure->vehicle, wheel++, state ) ) {
			static_cast<idAFConstraint_Suspension *>( constraints[i] )->SetWheelState( state );
		}
	}
}
