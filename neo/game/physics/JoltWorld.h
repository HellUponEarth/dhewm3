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

// Code Modification - Jolt Physics: the game side of the engine's physics service (framework/PhysicsService.h).
// With g_physicsJolt 1 (read at map start; single player and multiplayer servers) every idPhysics_RigidBody
// (moveables, barrels, debris, gibs, dropped items) is simulated by Jolt instead of the built-in impulse solver.
// Everything else keeps the game's own physics and is mirrored into the Jolt world so rigid bodies hit it:
//   - the world's collision model becomes one static triangle mesh
//   - entities with idPhysics_Static become static bodies
//   - every other solid clip model (players, monsters, corpses, movers, doors, articulated figures) becomes a
//     kinematic proxy that follows the entity each frame and pushes rigid bodies out of its way
// Each game frame: proxies follow their entities, Jolt steps on its worker threads, rigid bodies woken by a
// collision are activated, and new contacts go to their rigid bodies, which report them to their entity
// (idEntity::Collide: impact sounds, damage, decals) when they evaluate.

#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"
#include "framework/PhysicsService.h"
#include "framework/Common.h"
#include "GameBase.h"	// MAX_GENTITIES

class idEntity;
class idClipModel;
class idPhysics_RigidBody;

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
		int					stamp;				// frame it was last seen
		int					next;				// next proxy of the entity, or in the free list
		idVec3				origin;
		idMat3				axis;
	};

	void					SyncProxies( float seconds );
	void					SyncEntityProxies( idEntity *ent, float seconds );
	void					RemoveProxy( int index );
	void					DistributeContacts( void );

	physicsServiceFunc_t	serviceFunc;
	idPhysicsService *		service;
	bool					active;
	int						worldBody;
	idList<proxy_t>			proxies;
	int						freeProxy;
	int						entityProxies[MAX_GENTITIES];	// first proxy of each entity, -1: none
	idList<idPhysics_RigidBody *> bodies;		// registered rigid bodies
	idList<int>				bodyHandles;
	idHashIndex				bodyHash;			// body handle -> bodies index
	idList<physContact_t>	contacts;
	int						frameSyncCount;

	// scratch for DescribeClipModel
	idList<float>			scratchPoints;
	idList<int>				scratchIndexes;
	idList<const idMaterial *> scratchTriMaterials;
	idList<int>				scratchMaterialIndexes;
	idList<const idMaterial *> scratchMaterials;
};

extern idJoltWorld			gameJolt;

// End of Code Modification - Jolt Physics

#endif /* !__JOLTWORLD_H__ */
