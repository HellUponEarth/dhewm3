/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __JOLTWORLD_H__
#define __JOLTWORLD_H__

// the game side of the engine's physics service (framework/PhysicsService.h).
// With g_physicsJolt 1 (read at map start; single player and multiplayer servers) every idPhysics_RigidBody
// (moveables, barrels, debris, gibs, dropped items) is simulated by Jolt instead of the built-in impulse solver.
// Ragdolls (idPhysics_AF) follow with g_physicsJoltRagdolls, see JoltRagdoll.cpp.
// Everything else keeps the game's own physics and is mirrored into the Jolt world so rigid bodies hit it:
//   - the world's collision model becomes one static triangle mesh
//   - entities with idPhysics_Static become static bodies
//   - every other solid clip model (players, monsters, movers, doors) becomes a kinematic proxy that follows
//     the entity each frame and pushes rigid bodies out of its way
// Who hits whom is decided by contents and clip masks as in the rest of the game.
// Each game frame: proxies follow their entities, Jolt steps on its worker threads, rigid bodies woken by a
// collision are activated, and new contacts go to their rigid bodies, which report them to their entity
// (idEntity::Collide: impact sounds, damage, decals) when they evaluate.

#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"
#include "framework/PhysicsService.h"
#include "framework/Common.h"
#include "cm/CollisionModel.h"
#include "GameBase.h"	// MAX_GENTITIES

class idEntity;
class idClipModel;
class idPhysics_RigidBody;
class idPhysics_AF;

// DescribeClipModel gives this to everything; Jolt uses the root of the product of two bodies' frictions
const float JOLT_DEFAULT_FRICTION = 0.6f;

// Slower than this (units per second) nothing wakes what lies on it. Without it two things that touch keep each
// other awake forever; with it they still notice when their support moves away.
const float JOLT_WAKE_SPEED = 4.0f;

extern idCVar g_physicsJoltRagdolls;

/*
===============================================================================

	idJoltWorld

	Keeps the bodies of the game and of the physics service in step.

===============================================================================
*/

class idJoltWorld {
public:
							idJoltWorld( void );

	// game init: asks the engine for the service (NULL on engines without it)
	void					Init( void );
	// after the map's collision models were loaded / before they are freed
	void					BeginMap( void );
	void					EndMap( void );

	// true while this map's rigid bodies run on Jolt
	bool					IsActive( void ) const { return active; }
	idPhysicsService *		Service( void ) const { return service; }

	// once per game frame, before the entities think
	void					RunFrame( void );

	// rigid bodies that have a Jolt body
	void					Register( idPhysics_RigidBody *body, int handle );
	void					Unregister( idPhysics_RigidBody *body, int handle );

	// articulated figures that have Jolt bodies
	void					RegisterFigure( idPhysics_AF *figure ) { figures.Append( figure ); }
	void					UnregisterFigure( idPhysics_AF *figure ) { figures.Remove( figure ); }

	// the static world, for joints that hang on it; 0: none
	int						WorldBody( void ) const { return worldBody; }
	// Jolt moves this entity, so it already felt every hit
	static bool				IsSimulated( const idEntity *ent );
	// What Jolt moves hit something: gives other the impulse, if Jolt doesn't simulate it. linear and angular =
	// velocity of self before the step; speed = Jolt's. Returns the speed of the hit, for idEntity::Collide.
	static float			HitOther( idEntity *self, int id, idEntity *other, const trace_t &collision, const idVec3 &linear,
										const idVec3 &angular, float speed, float bouncyness );
	// no step in this frame: a cinematic holds everything that isn't part of it
	bool					IsHeld( void ) const;
	// a part of ent has nowhere left to go between the pusher, on its way to there, and what is behind that part
	static bool				IsSqueezed( const idEntity *ent, const idEntity *pusher, const idVec3 &newOrigin, const idMat3 &newAxis );

	// the middle of the clip model gets behind the world or something fixed on this way. Surfaces only hold what comes
	// from the front, so Jolt must not press anything through: it would fall out of the level
	static bool				GoesThroughWall( const idEntity *self, const idClipModel *clip, const idVec3 &oldOrigin, const idMat3 &oldAxis,
											const idVec3 &origin, const idMat3 &axis );

	// true if a door, lift or other mover moved there in this frame
	bool					MoverTouches( const idBounds &bounds ) const;

	// shape of a clip model as a Jolt body description (convex trace model or collision model mesh);
	// the arrays stay valid until the next call
	bool					DescribeClipModel( const idClipModel *clip, physBodyDesc_t &desc );

	static int				EntityUserData( const idEntity *ent );
	static idEntity *		EntityFromUserData( int userData );

	void					PrintStats( void ) const;

private:
	struct proxy_t {
		int					entityNum;
		int					spawnId;
		int					clipIndex;
		const idClipModel *	clip;
		int					cmHandle;
		int					body;
		bool				isStatic;
		bool				enabled;
		bool				moving;				// moved last frame (kinematic)
		int					contents;
		int					group;				// parts bound to a simulated entity don't hit it
		int					next;				// next proxy of the entity, or in the free list
		idVec3				origin;
		idMat3				axis;
	};

	physicsServiceFunc_t	serviceFunc;
	idPhysicsService *		service;
	bool					active;
	int						worldBody;
	idVec3					worldGravity;
	idList<idPhysics_AF *>	figures;
	idList<idBounds>		movedBounds;	// of the movers that moved this frame
	idList<proxy_t>			proxies;
	int						freeProxy;
	int						entityProxies[MAX_GENTITIES];	// first proxy of each entity, -1: none
	idList<idPhysics_RigidBody *>	bodies;	// registered rigid bodies
	idList<int>				bodyHandles;
	idHashIndex				bodyHash;		// body handle -> bodies index
	idList<physContact_t>	contacts;
	int						frameSyncCount;
	int						lookFrames[MAX_GENTITIES];		// frameSyncCount of the next frame in which each entity must be looked at
	int						knownSpawnIds[MAX_GENTITIES];	// what was in each entity slot when it was looked at

	// scratch for DescribeClipModel
	idList<float>			scratchPoints;
	idList<int>				scratchIndexes;
	idList<const idMaterial *>	scratchTriMaterials;
	idList<int>				scratchMaterialIndexes;
	idList<const idMaterial *>	scratchMaterials;

	void					SyncProxies( float seconds );
	void					SyncEntityProxies( idEntity *ent, float seconds );
	void					RemoveProxy( int index );
	void					RemoveProxies( int entityNum );
	void					DistributeContacts( void );
	int						CreateWorldBody( int contents );
							// the surfaces with one of the contents
	bool					DescribeCollisionModel( cmHandle_t model, physBodyDesc_t &desc, int contents );
};

extern idJoltWorld			gameJolt;


#endif /* !__JOLTWORLD_H__ */
