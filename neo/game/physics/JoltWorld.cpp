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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
===============================================================================

	idJoltWorld: connects idPhysics_RigidBody to Jolt Physics, see JoltWorld.h.

	A frame:				RunFrame: SyncProxies tells Jolt about doors, monsters and players, then it steps, then
							DistributeContacts makes hits and sounds of what touched
	New shape:				DescribeClipModel

===============================================================================
*/

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Game_local.h"
#include "physics/Physics_RigidBody.h"
#include "physics/Physics_Static.h"

#include "physics/JoltWorld.h"

idCVar g_physicsJolt( "g_physicsJolt", "0", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE,
	"simulate rigid bodies (props, barrels, debris, gibs) with Jolt Physics; read at map start (server / single player)" );
idCVar g_physicsJoltStats( "g_physicsJoltStats", "0", CVAR_GAME | CVAR_BOOL, "print Jolt Physics body counts every second" );

idJoltWorld gameJolt;

// what rigid bodies collide with: the same as the rigid body clip masks of the game's moveables
static const int JOLT_PROXY_CONTENTS = CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE | CONTENTS_MOVEABLECLIP;
static const int JOLT_WORLD_CONTENTS = CONTENTS_SOLID | CONTENTS_MOVEABLECLIP;

idJoltWorld::idJoltWorld( void ) {
	service = NULL;
	active = false;
	worldBody = 0;
	frameSyncCount = 0;
	freeProxy = -1;
	memset( entityProxies, -1, sizeof( entityProxies ) );
}

void idJoltWorld::Init( void ) {
	service = NULL;
	physicsServiceFunc_t getService = NULL;
	if ( common->GetAdditionalFunction( idCommon::FT_PhysicsService, (idCommon::FunctionPointer *)&getService, NULL ) && getService ) {
		// the function is only called when a map wants it: creating the service starts Jolt's threads
		serviceFunc = getService;
	} else {
		serviceFunc = NULL;
	}
}

int idJoltWorld::EntityUserData( const idEntity *ent ) {
	return ent ? ent->entityNumber + 1 : 0;
}

idEntity *idJoltWorld::EntityFromUserData( int userData ) {
	if ( userData <= 0 || userData > MAX_GENTITIES ) {
		return NULL;
	}
	return gameLocal.entities[userData - 1];
}

/*
================
idJoltWorld::DescribeClipModel

  Trace models are convex polytopes (flat polygons become a one triangle fan mesh); other clip models are
  collision models (brush models, map models) and become triangle meshes, which only static and kinematic
  bodies can use.
================
*/
bool idJoltWorld::DescribeClipModel( const idClipModel *clip, physBodyDesc_t &desc ) {
	memset( &desc, 0, sizeof( desc ) );
	desc.axis[0] = desc.axis[4] = desc.axis[8] = 1.0f;
	desc.gravityFactor = 1.0f;
	desc.friction = 0.6f;
	if ( clip == NULL || clip->IsRenderModel() ) {
		return false;
	}
	scratchPoints.SetNum( 0, false );
	scratchIndexes.SetNum( 0, false );
	scratchMaterialIndexes.SetNum( 0, false );
	scratchMaterials.SetNum( 0, false );
	if ( clip->IsTraceModel() ) {
		const idTraceModel *trm = clip->GetTraceModel();
		if ( trm == NULL || trm->numVerts < 3 ) {
			return false;
		}
		for ( int i = 0; i < trm->numVerts; i++ ) {
			scratchPoints.Append( trm->verts[i].x );
			scratchPoints.Append( trm->verts[i].y );
			scratchPoints.Append( trm->verts[i].z );
		}
		desc.points = scratchPoints.Ptr();
		desc.numPoints = trm->numVerts;
		if ( trm->type == TRM_POLYGON || trm->numVerts < 4 ) {
			for ( int i = 1; i + 1 < trm->numVerts; i++ ) {
				scratchIndexes.Append( 0 );
				scratchIndexes.Append( i );
				scratchIndexes.Append( i + 1 );
			}
			desc.shape = PHYS_SHAPE_MESH;
			desc.indexes = scratchIndexes.Ptr();
			desc.numTriangles = scratchIndexes.Num() / 3;
		} else {
			desc.shape = PHYS_SHAPE_CONVEX;
		}
		return true;
	}
	int numPoints = 0;
	int numTris = collisionModelManager->GetModelTriangles( clip->Handle(), JOLT_PROXY_CONTENTS, numPoints, NULL, 0, NULL, NULL, 0 );
	if ( numTris <= 0 || numPoints < 3 ) {
		return false;
	}
	scratchPoints.SetNum( numPoints * 3, false );
	scratchIndexes.SetNum( numTris * 3, false );
	scratchTriMaterials.SetNum( numTris, false );
	numTris = collisionModelManager->GetModelTriangles( clip->Handle(), JOLT_PROXY_CONTENTS, numPoints, scratchPoints.Ptr(), numPoints,
														scratchIndexes.Ptr(), scratchTriMaterials.Ptr(), numTris );
	// one material slot per distinct material, for impact sounds and decals
	scratchMaterialIndexes.SetNum( numTris, false );
	for ( int i = 0; i < numTris; i++ ) {
		int m = scratchMaterials.FindIndex( scratchTriMaterials[i] );
		if ( m < 0 ) {
			m = scratchMaterials.Append( scratchTriMaterials[i] );
		}
		scratchMaterialIndexes[i] = m;
	}
	desc.shape = PHYS_SHAPE_MESH;
	desc.points = scratchPoints.Ptr();
	desc.numPoints = numPoints;
	desc.indexes = scratchIndexes.Ptr();
	desc.numTriangles = numTris;
	desc.triangleMaterials = scratchMaterialIndexes.Ptr();
	desc.materials = scratchMaterials.Ptr();
	desc.numMaterials = scratchMaterials.Num();
	return true;
}

void idJoltWorld::BeginMap( void ) {
	EndMap();
	if ( serviceFunc == NULL || !g_physicsJolt.GetBool() || gameLocal.isClient ) {
		if ( g_physicsJolt.GetBool() && serviceFunc == NULL ) {
			gameLocal.Warning( "g_physicsJolt: this engine has no Jolt Physics service, using the game's rigid body physics" );
		}
		return;
	}
	service = serviceFunc();
	if ( service == NULL || service->GetVersion() < PHYSICS_SERVICE_VERSION ) {
		service = NULL;
		return;
	}
	idVec3 g = gameLocal.GetGravity();
	service->ResetWorld( g.ToFloatPtr() );

	// the world: collision model 0 is the map's world model
	idClipModel worldClip( 0 );
	physBodyDesc_t desc;
	worldBody = 0;
	int numPoints = 0;
	int numTris = collisionModelManager->GetModelTriangles( 0, JOLT_WORLD_CONTENTS, numPoints, NULL, 0, NULL, NULL, 0 );
	if ( numTris > 0 && DescribeClipModel( &worldClip, desc ) ) {
		desc.motion = PHYS_MOTION_STATIC;
		desc.layer = PHYS_LAYER_STATIC;
		desc.userData = ENTITYNUM_WORLD + 1;
		worldBody = service->CreateBody( desc );
	}
	active = true;
	gameLocal.Printf( "Jolt Physics: world with %d triangles\n", numTris );
}

void idJoltWorld::EndMap( void ) {
	// the rigid bodies forget their handles (the service frees everything on its next reset)
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[i]->JoltForgetBody();
	}
	bodies.Clear();
	bodyHandles.Clear();
	bodyHash.Clear();
	proxies.Clear();
	freeProxy = -1;
	memset( entityProxies, -1, sizeof( entityProxies ) );
	contacts.Clear();
	if ( service && active ) {
		idVec3 g = gameLocal.GetGravity();
		service->ResetWorld( g.ToFloatPtr() );
	}
	worldBody = 0;
	active = false;
}

void idJoltWorld::Register( idPhysics_RigidBody *body, int handle ) {
	int index = bodies.Append( body );
	bodyHandles.Append( handle );
	bodyHash.Add( handle, index );
}

void idJoltWorld::Unregister( idPhysics_RigidBody *body, int handle ) {
	int index = bodies.FindIndex( body );
	if ( index < 0 ) {
		return;
	}
	bodies.RemoveIndex( index );
	bodyHandles.RemoveIndex( index );
	bodyHash.Clear();
	for ( int i = 0; i < bodyHandles.Num(); i++ ) {
		bodyHash.Add( bodyHandles[i], i );
	}
}

void idJoltWorld::RemoveProxy( int index ) {
	proxy_t &p = proxies[index];
	if ( p.body && service ) {
		service->DestroyBody( p.body );
	}
	// unlink from the entity's chain
	int *link = &entityProxies[p.entityNum];
	while ( *link >= 0 && *link != index ) {
		link = &proxies[*link].next;
	}
	if ( *link == index ) {
		*link = p.next;
	}
	p.body = 0;
	p.entityNum = -1;
	p.next = freeProxy;
	freeProxy = index;
}

/*
================
idJoltWorld::SyncEntityProxies

  one proxy body per solid clip model of an entity that Jolt doesn't simulate
================
*/
void idJoltWorld::SyncEntityProxies( idEntity *ent, float seconds ) {
	idPhysics *phys = ent->GetPhysics();
	int entityNum = ent->entityNumber;
	int numClips = phys ? phys->GetNumClipModels() : 0;
	bool isStatic = phys && phys->IsType( idPhysics_Static::Type ) && ent->GetBindMaster() == NULL;

	// drop proxies of a different entity in this slot, of clip models that went away or changed
	for ( int i = entityProxies[entityNum]; i >= 0; ) {
		proxy_t &p = proxies[i];
		int next = p.next;
		const idClipModel *clip = p.clipIndex < numClips ? phys->GetClipModel( p.clipIndex ) : NULL;
		if ( p.spawnId != gameLocal.spawnIds[entityNum] || clip == NULL || clip != p.clip || clip->Handle() != p.cmHandle || p.isStatic != isStatic ) {
			RemoveProxy( i );
		} else {
			p.stamp = frameSyncCount;
		}
		i = next;
	}

	for ( int c = 0; c < numClips; c++ ) {
		const idClipModel *clip = phys->GetClipModel( c );
		if ( clip == NULL ) {
			continue;
		}
		int index = entityProxies[entityNum];
		while ( index >= 0 && proxies[index].clipIndex != c ) {
			index = proxies[index].next;
		}
		bool want = clip->IsLinked() && clip->IsEnabled() && ( clip->GetContents() & JOLT_PROXY_CONTENTS ) != 0;
		if ( index < 0 ) {
			if ( !want ) {
				continue;
			}
			physBodyDesc_t desc;
			if ( !DescribeClipModel( clip, desc ) ) {
				continue;
			}
			desc.motion = isStatic ? PHYS_MOTION_STATIC : PHYS_MOTION_KINEMATIC;
			desc.layer = isStatic ? PHYS_LAYER_STATIC : PHYS_LAYER_PROXY;
			desc.userData = EntityUserData( ent );
			const idVec3 &o = clip->GetOrigin();
			const idMat3 &a = clip->GetAxis();
			memcpy( desc.origin, o.ToFloatPtr(), sizeof( desc.origin ) );
			memcpy( desc.axis, a.ToFloatPtr(), sizeof( desc.axis ) );
			int body = service->CreateBody( desc );
			if ( body == 0 ) {
				continue;
			}
			if ( freeProxy >= 0 ) {
				index = freeProxy;
				freeProxy = proxies[index].next;
			} else {
				proxy_t blank;
				memset( &blank, 0, sizeof( blank ) );
				index = proxies.Append( blank );
			}
			proxy_t &p = proxies[index];
			p.entityNum = entityNum;
			p.spawnId = gameLocal.spawnIds[entityNum];
			p.clipIndex = c;
			p.clip = clip;
			p.cmHandle = clip->Handle();
			p.body = body;
			p.isStatic = isStatic;
			p.enabled = true;
			p.moving = false;
			p.origin = o;
			p.axis = a;
			p.stamp = frameSyncCount;
			p.next = entityProxies[entityNum];
			entityProxies[entityNum] = index;
			continue;
		}
		proxy_t &p = proxies[index];
		if ( want != p.enabled ) {
			service->SetBodyEnabled( p.body, want );
			p.enabled = want;
		}
		if ( !want ) {
			continue;
		}
		const idVec3 &o = clip->GetOrigin();
		const idMat3 &a = clip->GetAxis();
		bool changed = o != p.origin || a != p.axis;
		if ( p.isStatic ) {
			if ( changed ) {
				service->SetBodyTransform( p.body, o.ToFloatPtr(), a.ToFloatPtr(), true );
			}
		} else if ( changed || p.moving ) {
			// also once after it stopped, so its velocity drops to zero
			service->MoveKinematic( p.body, o.ToFloatPtr(), a.ToFloatPtr(), seconds );
		}
		p.moving = changed;
		p.origin = o;
		p.axis = a;
	}
}

void idJoltWorld::SyncProxies( float seconds ) {
	frameSyncCount++;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->entityNumber == ENTITYNUM_WORLD ) {
			continue;
		}
		idPhysics *phys = ent->GetPhysics();
		if ( phys && phys->IsType( idPhysics_RigidBody::Type ) ) {
			idPhysics_RigidBody *rb = static_cast<idPhysics_RigidBody *>( phys );
			if ( rb->JoltEnsureBody() ) {
				// simulated here: no proxy
				for ( int i = entityProxies[ent->entityNumber]; i >= 0; ) {
					int next = proxies[i].next;
					RemoveProxy( i );
					i = next;
				}
				continue;
			}
		}
		SyncEntityProxies( ent, seconds );
	}
	// proxies of entities that are gone
	for ( int i = 0; i < proxies.Num(); i++ ) {
		if ( proxies[i].entityNum >= 0 && proxies[i].stamp != frameSyncCount ) {
			RemoveProxy( i );
		}
	}
}

void idJoltWorld::DistributeContacts( void ) {
	contacts.SetNum( 1024, false );
	int n = service->GetContacts( contacts.Ptr(), contacts.Num() );
	for ( int i = 0; i < n; i++ ) {
		const physContact_t &c = contacts[i];
		for ( int j = bodyHash.First( c.body ); j >= 0; j = bodyHash.Next( j ) ) {
			if ( bodyHandles[j] == c.body ) {
				bodies[j]->JoltAddContact( c );
				break;
			}
		}
	}
}

void idJoltWorld::RunFrame( void ) {
	if ( !active || service == NULL ) {
		return;
	}
	// cinematics freeze the entities that aren't in them; freeze their rigid bodies too
	if ( gameLocal.inCinematic && g_cinematic.GetBool() ) {
		return;
	}
	float seconds = MS2SEC( gameLocal.msec );
	SyncProxies( seconds );
	service->Step( seconds, 1 );
	DistributeContacts();
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[i]->JoltAfterStep();
	}
	if ( g_physicsJoltStats.GetBool() && ( gameLocal.framenum % 60 ) == 0 ) {
		PrintStats();
	}
}

void idJoltWorld::PrintStats( void ) const {
	int numProxies = 0;
	for ( int i = 0; i < proxies.Num(); i++ ) {
		if ( proxies[i].entityNum >= 0 ) {
			numProxies++;
		}
	}
	gameLocal.Printf( "Jolt: %d bodies (%d active), %d rigid bodies, %d proxies\n",
		service ? service->GetNumBodies() : 0, service ? service->GetNumActiveBodies() : 0, bodies.Num(), numProxies );
}

