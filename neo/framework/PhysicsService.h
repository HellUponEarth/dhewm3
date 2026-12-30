/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __PHYSICSSERVICE_H__
#define __PHYSICSSERVICE_H__

// an engine-side rigid body world (Jolt Physics, MIT, libs/JoltPhysics)
// that game DLLs use for props, debris, gore pieces, ragdolls and vehicles. The physics of the game stays in
// the game DLL (entities, idClip, damage); this service only simulates bodies the game hands it and tells it
// what they hit. Game DLLs get it through
//     common->GetAdditionalFunction( idCommon::FT_PhysicsService, (idCommon::FunctionPointer *)&getService, NULL )
// which returns NULL on engines without it, so game code keeps its own physics as the fallback.
//
// Why an abstract class with plain arrays: game DLLs are built separately (Quake 4, Prey ports) and must not
// depend on Jolt's headers, compile settings or allocator. Everything crossing this interface is in game
// units (1 unit = 1 inch; the service converts to meters for Jolt) and Doom 3 conventions:
//   - an axis is 9 floats, the rows of an idMat3 (row i = the body's local axis i in world space)
//   - triangle winding as in Doom 3 collision models: clockwise seen from the front
//   - handles are positive ints; 0 is "none"
// Bodies and constraints are owned by the service and freed by ResetWorld (map change) or explicitly.
// All calls must come from the game thread (the one that calls Step).

class idMaterial;

// Version 2 added everything from SetBodyFilter on. New functions go to the END of the class and the structs
// of version 1 never change, so a game DLL built against an older version keeps working; a new struct starts
// with its size, set by its Init function.
const int PHYSICS_SERVICE_VERSION = 2;

typedef enum {
	PHYS_SHAPE_BOX,			// halfExtents: half size along the local axes
	PHYS_SHAPE_SPHERE,		// halfExtents[0]: radius
	PHYS_SHAPE_CAPSULE,		// halfExtents[0]: radius, halfExtents[2]: half height of the cylinder part, along local z
	PHYS_SHAPE_CYLINDER,	// halfExtents[0]: radius, halfExtents[2]: half height, along local z
	PHYS_SHAPE_CONVEX,		// points: the convex hull of numPoints points (local space)
	PHYS_SHAPE_MESH			// points + indexes: triangle mesh (static or kinematic bodies only)
} physShape_t;

typedef enum {
	PHYS_MOTION_STATIC,		// never moves (world, func_static)
	PHYS_MOTION_KINEMATIC,	// moved by the game (doors, platforms, proxies for actors and other physics)
	PHYS_MOTION_DYNAMIC		// simulated
} physMotion_t;

typedef enum {
	PHYS_LAYER_STATIC,		// static world: collides with moving and debris
	PHYS_LAYER_MOVING,		// props and anything that should hit everything
	PHYS_LAYER_DEBRIS,		// gibs, shells, chunks: hit static, moving and proxies, not each other
	PHYS_LAYER_PROXY,		// kinematic stand-ins for game objects not simulated here (actors, movers)
	PHYS_NUM_LAYERS
} physLayer_t;

// bits for the layer masks of ray casts
#define PHYS_LAYERBIT( layer )	( 1 << ( layer ) )
const int PHYS_LAYERS_ALL = ( 1 << PHYS_NUM_LAYERS ) - 1;

typedef struct physBodyDesc_s {
	int						shape;			// physShape_t
	int						motion;			// physMotion_t
	int						layer;			// physLayer_t
	float					halfExtents[3];
	const float *			points;			// xyz per point, local space
	int						numPoints;
	const int *				indexes;		// 3 per triangle (mesh)
	int						numTriangles;
	const int *				triangleMaterials;	// per triangle index into materials (mesh, optional)
	const idMaterial * const *	materials;	// surface materials reported by contacts and rays
	int						numMaterials;	// convex and primitive shapes use materials[0]
	float					origin[3];
	float					axis[9];
	float					linearVelocity[3];
	float					angularVelocity[3];	// radians per second, world space
	float					mass;			// > 0: total mass; 0: from density
	float					density;		// mass per cubic unit when mass is 0
	float					friction;
	float					restitution;	// bounciness, 0..1
	float					linearDamping;
	float					angularDamping;
	float					gravityFactor;	// 1 = normal gravity
	int						userData;		// game value reported with contacts and rays (entity number)
	bool					startAwake;
	bool					continuous;		// swept collision for small fast bodies (debris, shells)
} physBodyDesc_t;

typedef struct physBodyState_s {
	float					origin[3];
	float					axis[9];
	float					linearVelocity[3];
	float					angularVelocity[3];
	bool					awake;
} physBodyState_t;

// a new touch between two bodies during the last Step, reported once per body (so twice per pair when both
// bodies ask for contacts); "body" is the one the report is for
typedef struct physContact_s {
	int						body;
	int						otherBody;
	int						userData;			// of body
	int						otherUserData;		// of otherBody
	float					point[3];
	float					normal[3];			// surface normal of otherBody at the contact, pointing at body
	float					speed;				// approach speed along the normal, units per second (>= 0)
	const idMaterial *		otherMaterial;		// surface of otherBody that was hit (may be NULL)
} physContact_t;

typedef struct physRayResult_s {
	int						body;				// 0: no hit
	float					fraction;
	float					point[3];
	float					normal[3];
	int						userData;
	const idMaterial *		material;
} physRayResult_t;

typedef enum {
	PHYS_CONSTRAINT_FIXED,		// welds two bodies
	PHYS_CONSTRAINT_POINT,		// ball and socket at anchor
	PHYS_CONSTRAINT_HINGE,		// rotation around axis through anchor, limits in radians
	PHYS_CONSTRAINT_SLIDER,		// translation along axis, limits in units
	PHYS_CONSTRAINT_CONE,		// point + the twist axis may tilt up to limits[1] radians from axis
	PHYS_CONSTRAINT_SWINGTWIST	// ragdoll joint: twist around axis (limits[0..1]), swing (limits[2], limits[3])
} physConstraintType_t;

typedef struct physConstraintDesc_s {
	int						type;				// physConstraintType_t
	int						bodyA;				// 0: the world
	int						bodyB;
	float					anchor[3];			// world space
	float					axis[3];			// world space, unit length
	float					normal[3];			// world space, perpendicular to axis (hinge, swing twist)
	float					limits[4];			// see the types; both 0 = no limit
	float					friction;			// motor friction torque or force, 0 = free
} physConstraintDesc_t;

typedef enum {
	PHYS_JOINT_FIXED,			// welds A to B in the pose the two frames describe
	PHYS_JOINT_SWINGTWIST,		// ball joint: the frames' points meet, swing and twist of A are limited
	PHYS_JOINT_HINGE,			// A turns around the common axis, limits in radians (0: the normals line up)
	PHYS_JOINT_SLIDER,			// A slides along the common axis, limits in units
	PHYS_JOINT_DISTANCE			// the two points stay between limits[0] and limits[1] units apart
} physJointType_t;

// A joint between body A (the limb) and body B (what it hangs on). Unlike physConstraintDesc_t each body has
// its own frame in its own local space, so the joint doesn't depend on the pose the bodies are in right now.
typedef struct physJointDesc_s {
	int						size;				// sizeof( physJointDesc_t ), so the struct can grow at the end
	int						type;				// physJointType_t
	int						bodyA;
	int						bodyB;				// 0: the world, its frame is in world space
	float					anchorA[3];
	float					axisA[3];			// twist, hinge or slide axis, unit length
	float					normalA[3];			// perpendicular to axisA
	float					anchorB[3];
	float					axisB[3];
	float					normalB[3];
	float					limits[2];			// limits[0] > limits[1]: no limit. swing twist: the twist, radians
	float					swingNormal;		// swing twist: largest turn around normalB, radians (pi = free)
	float					swingSide;			// largest turn around normalB x axisB, radians
	bool					pyramid;			// the two swings are limited independently instead of as a cone
	bool					collide;			// the two bodies may hit each other
	float					friction;			// friction torque per unit of force the joint carries (a length)
	float					breakForce;			// the joint lets go above this force (jerks count, so allow several times the weight), 0: never

	void					Init( int jointType, int a, int b ) {
		*this = physJointDesc_s();
		size = (int)sizeof( *this );
		type = jointType;
		bodyA = a;
		bodyB = b;
		axisA[0] = axisB[0] = 1.0f;
		normalA[1] = normalB[1] = 1.0f;
		limits[0] = 1.0f;
		limits[1] = -1.0f;
		swingNormal = swingSide = 3.14159265f;
	}
} physJointDesc_t;

const int PHYS_MAX_WHEELS = 16;
// turns of the engine for one of the gearbox, in the lowest and the highest gear
const float PHYS_FIRST_GEAR = 2.66f;
const float PHYS_LAST_GEAR = 0.74f;

typedef struct physWheelDesc_s {
	float					position[3];		// where the suspension is fixed, local space of the vehicle body
	float					radius;
	float					width;
	float					suspensionMin;		// distance of the wheel's center below position, units
	float					suspensionMax;
	float					suspensionFrequency;	// spring, oscillations per second (1 to 2 for a car)
	float					suspensionDamping;		// 0: bounces forever, 1: doesn't bounce
	float					maxSteerAngle;		// radians, 0: doesn't steer
	float					brakeTorque;		// mass * units^2 / seconds^2, like every torque here
	float					handBrakeTorque;
	float					grip;				// scales the tire's friction, 1 = a normal tire
	bool					driven;				// the engine turns it; driven wheels go in pairs, left then right
} physWheelDesc_t;

typedef struct physVehicleDesc_s {
	int						size;				// sizeof( physVehicleDesc_t )
	int						body;				// a dynamic body: the hull
	float					forward[3];			// local space of the body
	float					up[3];
	int						numWheels;
	const physWheelDesc_t *	wheels;
	float					engineTorque;
	float					maxRPM;
	float					maxTilt;			// radians the vehicle may lean at most, 0: it may roll over
	// since here smaller sizes are accepted, too
	float					gearRatio;			// turns of the gearbox for one of the driven wheels, 0: that of a car
	int						wheelMask;			// contents (SetBodyFilter) the wheels roll on, 0: whatever the hull collides with

	void					Init( int hull ) {
		*this = physVehicleDesc_s();
		size = (int)sizeof( *this );
		body = hull;
		forward[0] = 1.0f;
		up[2] = 1.0f;
		maxRPM = 6000.0f;
	}
} physVehicleDesc_t;

typedef struct physWheelState_s {
	float					origin[3];			// center of the wheel, world space
	float					axis[9];			// world space, rows as in Doom's vehicles: forward, left, up, with steering and rolling
	float					speed;				// radians per second, positive: rolls forward
	bool					onGround;
	const idMaterial *		groundMaterial;		// NULL in the air
} physWheelState_t;

/*
===============================================================================

	idPhysicsService

	What a game library sees of the rigid body world. The implementation is in
	JoltPhysics.cpp.

===============================================================================
*/

class idPhysicsService {
public:
	virtual					~idPhysicsService( void ) {}

	virtual int				GetVersion( void ) const = 0;

	// removes every body and constraint, sets the gravity (game units per second squared)
	virtual void			ResetWorld( const float gravity[3] ) = 0;

	// returns 0 when the description is invalid (and prints why)
	virtual int				CreateBody( const physBodyDesc_t &desc ) = 0;
	virtual void			DestroyBody( int body ) = 0;
	// takes a body out of the world without destroying it (hidden entities), and back in
	virtual void			SetBodyEnabled( int body, bool enabled ) = 0;

	virtual bool			GetBodyState( int body, physBodyState_t &state ) const = 0;
	// teleports; wake = wake the body (and what touches it)
	virtual void			SetBodyTransform( int body, const float origin[3], const float axis[9], bool wake ) = 0;
	// kinematic bodies: reach this transform at the end of the next step (gives them velocity for pushing)
	virtual void			MoveKinematic( int body, const float origin[3], const float axis[9], float seconds ) = 0;
	virtual void			SetBodyVelocity( int body, const float linear[3], const float angular[3] ) = 0;
	virtual void			AddImpulse( int body, const float point[3], const float impulse[3] ) = 0;
	virtual void			AddAngularImpulse( int body, const float impulse[3] ) = 0;
	virtual void			WakeBody( int body ) = 0;
	virtual void			SleepBody( int body ) = 0;
	virtual void			SetBodyGravityFactor( int body, float factor ) = 0;
	// contacts are only reported for bodies that ask for them
	virtual void			SetBodyReportsContacts( int body, bool report ) = 0;

	virtual int				CreateConstraint( const physConstraintDesc_t &desc ) = 0;
	virtual void			DestroyConstraint( int constraint ) = 0;

	// advances the world; runs on worker threads, returns when done
	virtual void			Step( float seconds, int subSteps ) = 0;

	// new contacts of the last Step; returns how many were written
	virtual int				GetContacts( physContact_t *contacts, int maxContacts ) = 0;

	// closest hit of the segment start -> end on bodies of the layers in layerMask, skipping ignoreBody
	virtual bool			CastRay( const float start[3], const float end[3], int layerMask, int ignoreBody, physRayResult_t &result ) const = 0;

	virtual int				GetNumBodies( void ) const = 0;
	virtual int				GetNumActiveBodies( void ) const = 0;

	// ---- version 2 ----

	// Doom's contents rule on top of the layers: two bodies with a filter hit each other if the clip mask of
	// one names the contents of the other. Bodies of the same group (> 0, the parts of one ragdoll) only do
	// if both have selfCollision and no joint without "collide" connects them. Bodies without a filter hit
	// everything their layer hits.
	virtual void			SetBodyFilter( int body, int group, int contents, int clipMask, bool selfCollision ) = 0;
	// mass and inertia around the body's origin, 9 floats in local space, mass * units^2
	virtual void			SetBodyMass( int body, float mass, const float inertia[9] ) = 0;
	virtual void			SetBodyFriction( int body, float friction ) = 0;
	// this body falls in its own direction from now on (units per second squared); NULL: with the world again
	virtual void			SetBodyGravity( int body, const float *gravity ) = 0;
	virtual void			SetWorldGravity( const float gravity[3] ) = 0;

	// the handle also works with DestroyConstraint
	virtual int				CreateJoint( const physJointDesc_t &desc ) = 0;
	virtual void			SetJointFriction( int joint, float friction ) = 0;
	// true once it broke (breakForce); it stays broken until destroyed
	virtual bool			IsJointBroken( int joint ) const = 0;

	// wheels on springs under a body; goes away with the body
	virtual int				CreateVehicle( const physVehicleDesc_t &desc ) = 0;
	virtual void			DestroyVehicle( int vehicle ) = 0;
	// drive -1 (reverse) to 1, steer -1 (left) to 1 (right), brakes 0 to 1
	virtual void			SetVehicleInput( int vehicle, float drive, float steer, float brake, float handBrake ) = 0;
	virtual bool			GetWheelState( int vehicle, int wheel, physWheelState_t &state ) const = 0;
};

// what FT_PhysicsService hands out
typedef idPhysicsService *( *physicsServiceFunc_t )( void );

#ifndef GAME_DLL
// engine side (framework/JoltPhysics.cpp, built when D3_JOLT is defined)
idPhysicsService *			Physics_GetService( void );
void						Physics_ShutdownService( void );
#endif


#endif /* !__PHYSICSSERVICE_H__ */
