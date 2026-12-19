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

#ifndef __PHYSICSSERVICE_H__
#define __PHYSICSSERVICE_H__

// Code Modification - Jolt Physics: an engine-side rigid body world (Jolt Physics, MIT, libs/JoltPhysics)
// that game DLLs use for props, debris, gore pieces and, later, ragdolls. The physics of the game stays in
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

const int PHYSICS_SERVICE_VERSION = 1;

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
	int						shape;				// physShape_t
	int						motion;				// physMotion_t
	int						layer;				// physLayer_t
	float					halfExtents[3];
	const float *			points;				// xyz per point, local space
	int						numPoints;
	const int *				indexes;			// 3 per triangle (mesh)
	int						numTriangles;
	const int *				triangleMaterials;	// per triangle index into materials (mesh, optional)
	const idMaterial * const *materials;		// surface materials reported by contacts and rays
	int						numMaterials;		// convex and primitive shapes use materials[0]
	float					origin[3];
	float					axis[9];
	float					linearVelocity[3];
	float					angularVelocity[3];	// radians per second, world space
	float					mass;				// > 0: total mass; 0: from density
	float					density;			// mass per cubic unit when mass is 0
	float					friction;
	float					restitution;		// bounciness, 0..1
	float					linearDamping;
	float					angularDamping;
	float					gravityFactor;		// 1 = normal gravity
	int						userData;			// game value reported with contacts and rays (entity number)
	bool					startAwake;
	bool					continuous;			// swept collision for small fast bodies (debris, shells)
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
};

// what FT_PhysicsService hands out
typedef idPhysicsService *( *physicsServiceFunc_t )( void );

#ifndef GAME_DLL
// engine side (framework/JoltPhysics.cpp, built when D3_JOLT is defined)
idPhysicsService *			Physics_GetService( void );
void						Physics_ShutdownService( void );
#endif

// End of Code Modification - Jolt Physics

#endif /* !__PHYSICSSERVICE_H__ */
