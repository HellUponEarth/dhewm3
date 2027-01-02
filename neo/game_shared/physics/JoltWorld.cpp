/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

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
#include "Actor.h"
#include "Game_local.h"
#include "physics/Physics_RigidBody.h"
#include "physics/Physics_AF.h"
#include "physics/Physics_Parametric.h"
#include "physics/Physics_Static.h"

#include "physics/JoltWorld.h"

idCVar g_physicsJolt( "g_physicsJolt", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE,
	"simulate rigid bodies (props, barrels, debris, gibs) with Jolt Physics; read at map start (server / single player)" );
idCVar g_physicsJoltStats( "g_physicsJoltStats", "0", CVAR_GAME | CVAR_BOOL, "print Jolt Physics body counts every second" );

idJoltWorld gameJolt;

// what rigid bodies collide with: the same as the rigid body clip masks of the game's moveables
static const int JOLT_PROXY_CONTENTS = CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE | CONTENTS_MOVEABLECLIP;

// farther than this in one frame (units) is a teleport and must not kick everything on its way
static const float MAX_MOVE_PER_FRAME = 64.0f;
// players and monsters faster than this (units per second) were put there, too: a short teleport threw what stood near
static const float MAX_WALKER_SPEED = 2000.0f;

// Nearly everything in a level just stands there. What doesn't think is looked at once in so many frames, that is soon
// enough to notice that a script hid or moved it.
static const int IDLE_FRAMES = 4;

// how deep a mover presses something into the world (units) before it counts as stuck, and through how many others
static const float SQUEEZE_DEPTH = 1.0f;
static const int MAX_SQUEEZE_ROW = 8;

/*
====================
idJoltWorld::idJoltWorld
====================
*/
idJoltWorld::idJoltWorld( void ) {
	service = NULL;
	active = false;
	worldBody = 0;
	worldGravity.Zero();
	frameSyncCount = 0;
	freeProxy = -1;
	memset( entityProxies, -1, sizeof( entityProxies ) );
	memset( knownSpawnIds, -1, sizeof( knownSpawnIds ) );
	memset( lookFrames, 0, sizeof( lookFrames ) );
}

/*
====================
idJoltWorld::Init
====================
*/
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

/*
====================
idJoltWorld::EntityUserData
====================
*/
int idJoltWorld::EntityUserData( const idEntity *ent ) {
	return ent ? ent->entityNumber + 1 : 0;
}

/*
====================
idJoltWorld::EntityFromUserData
====================
*/
idEntity *idJoltWorld::EntityFromUserData( int userData ) {
	if ( userData <= 0 || userData > MAX_GENTITIES ) {
		return NULL;
	}
	return gameLocal.entities[userData - 1];
}

/*
====================
idJoltWorld::DescribeClipModel

	  Trace models are convex polytopes (flat polygons become a one triangle fan mesh); other clip models are
	  collision models (brush models, map models) and become triangle meshes, which only static and kinematic
	  bodies can use.
====================
*/
bool idJoltWorld::DescribeClipModel( const idClipModel *clip, physBodyDesc_t &desc ) {
	memset( &desc, 0, sizeof( desc ) );
	desc.axis[0] = desc.axis[4] = desc.axis[8] = 1.0f;
	desc.gravityFactor = 1.0f;
	desc.friction = JOLT_DEFAULT_FRICTION;
	if ( clip == NULL || clip->IsRenderModel() ) {
		return false;
	}
	scratchPoints.SetNum( 0, false );
	scratchIndexes.SetNum( 0, false );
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
	return DescribeCollisionModel( clip->Handle(), desc, JOLT_PROXY_CONTENTS );
}

/*
====================
idJoltWorld::DescribeCollisionModel
====================
*/
bool idJoltWorld::DescribeCollisionModel( cmHandle_t model, physBodyDesc_t &desc, int contents ) {
	memset( &desc, 0, sizeof( desc ) );
	desc.axis[0] = desc.axis[4] = desc.axis[8] = 1.0f;
	desc.gravityFactor = 1.0f;
	desc.friction = JOLT_DEFAULT_FRICTION;
	scratchMaterials.SetNum( 0, false );
	int numPoints = 0;
	int numTris = collisionModelManager->GetModelTriangles( model, contents, numPoints, NULL, 0, NULL, NULL, 0 );
	if ( numTris <= 0 || numPoints < 3 ) {
		return false;
	}
	scratchPoints.SetNum( numPoints * 3, false );
	scratchIndexes.SetNum( numTris * 3, false );
	scratchTriMaterials.SetNum( numTris, false );
	numTris = collisionModelManager->GetModelTriangles( model, contents, numPoints, scratchPoints.Ptr(), numPoints,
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

/*
====================
idJoltWorld::BeginMap
====================
*/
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

	worldGravity = g;
	active = true;
	worldBody = CreateWorldBody( CONTENTS_SOLID );
	// ragdolls ignore what only stops moveables
	CreateWorldBody( CONTENTS_MOVEABLECLIP );
}

/*
====================
idJoltWorld::CreateWorldBody

	The surfaces of the map's world model (collision model 0) with the given contents
====================
*/
int idJoltWorld::CreateWorldBody( int contents ) {
	physBodyDesc_t desc;
	if ( !DescribeCollisionModel( 0, desc, contents ) ) {
		return 0;
	}
	desc.motion = PHYS_MOTION_STATIC;
	desc.layer = PHYS_LAYER_STATIC;
	desc.userData = ENTITYNUM_WORLD + 1;
	const int body = service->CreateBody( desc );
	service->SetBodyFilter( body, 0, contents, 0, false );
	gameLocal.Printf( "Jolt Physics: world with %d triangles%s\n", desc.numTriangles, ( contents & CONTENTS_SOLID ) ? "" : " for moveables only" );
	return body;
}

/*
====================
idJoltWorld::IsSimulated
====================
*/
bool idJoltWorld::IsSimulated( const idEntity *ent ) {
	const idPhysics *phys = ent->GetPhysics();
	if ( phys->IsType( idPhysics_RigidBody::Type ) ) {
		return static_cast<const idPhysics_RigidBody *>( phys )->JoltBody() != 0;
	}
	return phys->IsType( idPhysics_AF::Type ) && static_cast<const idPhysics_AF *>( phys )->IsJoltFigure();
}

/*
====================
idJoltWorld::HitOther

	The same impulse as CollisionImpulse. For Jolt a player or monster is a body of endless mass that follows them, so
	Jolt's speed also counts what they did themselves: a player who jumped on a resting crate of 15,000 kg was hit by
	it with the speed of the own fall, and thrown across the level. Only the way self moved counts, and both masses.
====================
*/
float idJoltWorld::HitOther( idEntity *self, int id, idEntity *other, const trace_t &collision, const idVec3 &linear,
							const idVec3 &angular, float speed, float bouncyness ) {
	if ( !other || other == self || other->entityNumber == ENTITYNUM_WORLD || IsSimulated( other ) ) {
		return speed;		// Jolt did it
	}

	const idVec3 &normal = collision.c.normal;
	impactInfo_t own, info;
	self->GetPhysics()->GetImpactInfo( id, collision.c.point, &own );
	other->GetImpactInfo( self, collision.c.id, collision.c.point, &info );

	const float approach = -( ( linear + angular.Cross( own.position ) ) * normal );
	const float hit = Min( speed, Min( approach, approach + info.velocity * normal ) );
	if ( hit <= 0.0f ) {
		return 0.0f;
	}
	float invMass = own.invMass + ( own.invInertiaTensor * own.position.Cross( normal ) ).Cross( own.position ) * normal;
	if ( info.invMass ) {
		invMass += info.invMass + ( info.invInertiaTensor * info.position.Cross( normal ) ).Cross( info.position ) * normal;
	}
	if ( invMass > 0.0f ) {
		other->ApplyImpulse( self, collision.c.id, collision.c.point, normal * ( -( 1.0f + bouncyness ) * hit / invMass ) );
	}
	return hit;
}

/*
====================
idJoltWorld::IsHeld
====================
*/
bool idJoltWorld::IsHeld( void ) const {
	return gameLocal.inCinematic && g_cinematic.GetBool();
}

/*
====================
idJoltWorld::GoesThroughWall
====================
*/
bool idJoltWorld::GoesThroughWall( const idEntity *self, const idClipModel *clip, const idVec3 &oldOrigin, const idMat3 &oldAxis,
									const idVec3 &origin, const idMat3 &axis ) {
	const idVec3 middle = clip->GetBounds().GetCenter();
	const idVec3 start = oldOrigin + middle * oldAxis;
	const idVec3 end = origin + middle * axis;
	trace_t trace;
	gameLocal.clip.TranslationModel( trace, start, end, NULL, mat3_identity, CONTENTS_SOLID, 0, vec3_origin, mat3_identity );
	if ( trace.fraction < 1.0f ) {
		return true;
	}
	if ( !gameLocal.clip.TracePoint( trace, start, end, CONTENTS_SOLID, self ) ) {
		return false;
	}
	const idEntity *other = gameLocal.entities[trace.c.entityNum];
	return other && other->GetPhysics()->IsType( idPhysics_Static::Type ) && !other->GetBindMaster();
}

/*
====================
Reach

	How far a trace model reaches from its middle in this direction (unit length)
====================
*/
static float Reach( const idClipModel *clip, const idVec3 &middle, const idVec3 &dir ) {
	const idTraceModel *trm = clip->GetTraceModel();
	float reach = 0.0f;
	for ( int i = 0; i < trm->numVerts; i++ ) {
		reach = Max( reach, ( clip->GetOrigin() + trm->verts[i] * clip->GetAxis() - middle ) * dir );
	}
	return reach;
}

/*
====================
idJoltWorld::IsSqueezed

	Compares the room between the pusher and what doesn't give way, on a line through the middle of each part, with
	the size of the part. Clip models would not do: what lies on the floor always sinks into it a little.
====================
*/
bool idJoltWorld::IsSqueezed( const idEntity *ent, const idEntity *pusher, const idVec3 &newOrigin, const idMat3 &newAxis ) {
	const idClipModel *mover = pusher->GetPhysics()->GetClipModel();
	const idPhysics *phys = ent->GetPhysics();
	const bool pressed = phys->IsType( idPhysics_AF::Type ) && static_cast<const idPhysics_AF *>( phys )->JoltPressed();

	for ( int i = 0; i < phys->GetNumClipModels(); i++ ) {
		const idClipModel *clip = phys->GetClipModel( i );
		if ( !clip || !clip->IsTraceModel() || !clip->GetContents() ) {
			continue;
		}
		// where the pusher would take the middle of the part
		const idVec3 middle = clip->GetOrigin() + clip->GetBounds().GetCenter() * clip->GetAxis();
		idVec3 dir = newOrigin + ( ( middle - mover->GetOrigin() ) * mover->GetAxis().Transpose() ) * newAxis - middle;
		if ( dir.Normalize() < 0.001f ) {
			continue;
		}
		const float back = Reach( clip, middle, -dir );
		float size = back + Reach( clip, middle, dir );

		trace_t trace;
		gameLocal.clip.TranslationModel( trace, middle, middle - dir * ( back + 1.0f ), NULL, mat3_identity, -1, mover->Handle(), newOrigin, newAxis );
		if ( trace.fraction >= 1.0f ) {
			continue;		// not in front of the pusher
		}
		if ( pressed ) {
			return true;	// a heap of limbs has room everywhere, but its joints already give way
		}
		const float room = trace.fraction * ( back + 1.0f );
		const float give = Min( SQUEEZE_DEPTH, 0.25f * size );

		// other loose things in a row are pressed together before anything holds
		const idEntity *pass = ent;
		idVec3 start = middle;
		for ( int j = 0; j < MAX_SQUEEZE_ROW; j++ ) {
			const idVec3 end = middle + dir * ( size - give - room );
			if ( ( end - start ) * dir <= 0.0f ) {
				return true;
			}
			if ( !gameLocal.clip.TracePoint( trace, start, end, MASK_SOLID, pass ) ) {
				break;
			}
			const idEntity *other = gameLocal.entities[trace.c.entityNum];
			if ( !other ) {
				break;
			}
			const idPhysics *otherPhys = other->GetPhysics();
			if ( otherPhys->IsType( idPhysics_RigidBody::Type ) && IsSimulated( other ) ) {
				const idClipModel *next = otherPhys->GetClipModel();
				const idVec3 nextMiddle = next->GetOrigin() + next->GetBounds().GetCenter() * next->GetAxis();
				size += Reach( next, nextMiddle, -dir ) + Reach( next, nextMiddle, dir );
				start = trace.endpos;
				pass = other;
				continue;
			}
			// monsters and players walk away, the other parts of a lift go along
			if ( other->IsType( idActor::Type ) || ( otherPhys->IsType( idPhysics_Parametric::Type ) && otherPhys->GetLinearVelocity() * dir > 0.0f ) ) {
				break;
			}
			return true;
		}
	}
	return false;
}

/*
====================
idJoltWorld::EndMap
====================
*/
void idJoltWorld::EndMap( void ) {
	// the rigid bodies forget their handles (the service frees everything on its next reset)
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[i]->JoltForgetBody();
	}
	for ( int i = 0; i < figures.Num(); i++ ) {
		figures[i]->JoltForget();
	}
	figures.Clear();
	bodies.Clear();
	bodyHandles.Clear();
	bodyHash.Clear();
	proxies.Clear();
	freeProxy = -1;
	memset( entityProxies, -1, sizeof( entityProxies ) );
	memset( knownSpawnIds, -1, sizeof( knownSpawnIds ) );
	memset( lookFrames, 0, sizeof( lookFrames ) );
	contacts.Clear();
	if ( service && active ) {
		idVec3 g = gameLocal.GetGravity();
		service->ResetWorld( g.ToFloatPtr() );
	}
	worldBody = 0;
	active = false;
}

/*
====================
idJoltWorld::Register
====================
*/
void idJoltWorld::Register( idPhysics_RigidBody *body, int handle ) {
	const int index = bodies.Append( body );
	bodyHandles.Append( handle );
	bodyHash.Add( handle, index );
}

/*
====================
idJoltWorld::Unregister
====================
*/
void idJoltWorld::Unregister( idPhysics_RigidBody *body, int handle ) {
	const int index = bodies.FindIndex( body );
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

/*
====================
idJoltWorld::RemoveProxy
====================
*/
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
====================
idJoltWorld::MoverTouches
====================
*/
bool idJoltWorld::MoverTouches( const idBounds &bounds ) const {
	for ( int i = 0; i < movedBounds.Num(); i++ ) {
		if ( movedBounds[i].IntersectsBounds( bounds ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idJoltWorld::RemoveProxies

	Simulated here: no proxy
====================
*/
void idJoltWorld::RemoveProxies( int entityNum ) {
	for ( int i = entityProxies[entityNum]; i >= 0; ) {
		const int next = proxies[i].next;
		RemoveProxy( i );
		i = next;
	}
}

/*
====================
idJoltWorld::SyncEntityProxies

	  one proxy body per solid clip model of an entity that Jolt doesn't simulate
====================
*/
void idJoltWorld::SyncEntityProxies( idEntity *ent, float seconds ) {
	idPhysics *phys = ent->GetPhysics();
	const int entityNum = ent->entityNumber;
	const int numClips = phys ? phys->GetNumClipModels() : 0;
	const bool isStatic = phys && phys->IsType( idPhysics_Static::Type ) && ent->GetBindMaster() == NULL;
	// doors, lifts and other movers: idPush leaves what Jolt simulates to their kinematic bodies
	const bool pusher = phys && phys->IsType( idPhysics_Parametric::Type );
	const idEntity *master = ent->GetTeamMaster();
	const int group = ( master ? master->entityNumber : entityNum ) + 1;

	// drop proxies of a different entity in this slot, of clip models that went away or changed
	for ( int i = entityProxies[entityNum]; i >= 0; ) {
		proxy_t &p = proxies[i];
		const int next = p.next;
		const idClipModel *clip = p.clipIndex < numClips ? phys->GetClipModel( p.clipIndex ) : NULL;
		if ( p.spawnId != gameLocal.spawnIds[entityNum] || clip == NULL || clip != p.clip || clip->Handle() != p.cmHandle || p.isStatic != isStatic ) {
			RemoveProxy( i );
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
		const bool want = clip->IsLinked() && clip->IsEnabled() && ( clip->GetContents() & JOLT_PROXY_CONTENTS ) != 0;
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
			const int body = service->CreateBody( desc );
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
			p.contents = clip->GetContents();
			p.group = group;
			service->SetBodyFilter( body, p.group, p.contents, 0, false );
			p.origin = o;
			p.axis = a;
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
		const bool changed = o != p.origin || a != p.axis;
		if ( p.contents != clip->GetContents() || p.group != group ) {
			p.contents = clip->GetContents();
			p.group = group;
			service->SetBodyFilter( p.body, p.group, p.contents, 0, false );
		}
		const float maxMove = ent->IsType( idActor::Type ) ? Min( MAX_MOVE_PER_FRAME, MAX_WALKER_SPEED * seconds ) : MAX_MOVE_PER_FRAME;
		if ( p.isStatic || ( o - p.origin ).LengthSqr() > Square( maxMove ) ) {
			if ( changed ) {
				service->SetBodyTransform( p.body, o.ToFloatPtr(), a.ToFloatPtr(), true );
			}
		} else if ( changed || p.moving ) {
			// also once after it stopped, so its velocity drops to zero
			service->MoveKinematic( p.body, o.ToFloatPtr(), a.ToFloatPtr(), seconds );
			if ( pusher ) {
				movedBounds.Append( clip->GetAbsBounds() );
			}
		}
		p.moving = changed;
		if ( changed ) {
			lookFrames[entityNum] = frameSyncCount + 1;		// to see that it stopped
		}
		p.origin = o;
		p.axis = a;
	}
}

/*
====================
idJoltWorld::SyncProxies
====================
*/
void idJoltWorld::SyncProxies( float seconds ) {
	frameSyncCount++;
	movedBounds.SetNum( 0, false );
	for ( idEntity *ent = gameLocal.activeEntities.Next(); ent != NULL; ent = ent->activeNode.Next() ) {
		// what is bound to it moves without thinking
		for ( idEntity *part = ent; part != NULL; part = part->GetNextTeamEntity() ) {
			lookFrames[part->entityNumber] = frameSyncCount;
		}
	}
	for ( int i = 0; i < gameLocal.num_entities; i++ ) {
		if ( i == ENTITYNUM_WORLD ) {
			continue;
		}
		if ( lookFrames[i] != frameSyncCount && knownSpawnIds[i] == gameLocal.spawnIds[i] && ( i + frameSyncCount ) % IDLE_FRAMES != 0 ) {
			continue;
		}
		knownSpawnIds[i] = gameLocal.spawnIds[i];
		idEntity *ent = gameLocal.entities[i];
		if ( !ent ) {
			RemoveProxies( i );
			continue;
		}
		idPhysics *phys = ent->GetPhysics();
		if ( phys && phys->IsType( idPhysics_RigidBody::Type ) ) {
			if ( static_cast<idPhysics_RigidBody *>( phys )->JoltEnsureBody() ) {
				RemoveProxies( i );
				continue;
			}
		} else if ( phys && phys->IsType( idPhysics_AF::Type ) ) {
			if ( static_cast<idPhysics_AF *>( phys )->JoltBeforeStep( seconds, frameSyncCount ) ) {
				RemoveProxies( i );
				lookFrames[i] = frameSyncCount + 1;		// or it would count as gone
				continue;
			}
		}
		SyncEntityProxies( ent, seconds );
	}
	// figures whose entity went back to walking: Jolt must not go on with their bodies
	for ( int i = figures.Num() - 1; i >= 0; i-- ) {
		if ( figures[i]->JoltStamp() != frameSyncCount ) {
			figures[i]->JoltRelease();
		}
	}
}

/*
====================
idJoltWorld::DistributeContacts
====================
*/
void idJoltWorld::DistributeContacts( void ) {
	contacts.SetNum( 4096, false );
	const int n = service->GetContacts( contacts.Ptr(), contacts.Num() );
	for ( int i = 0; i < n; i++ ) {
		const physContact_t &c = contacts[i];
		idEntity *ent = EntityFromUserData( c.userData );
		if ( ent && ent->GetPhysics()->IsType( idPhysics_AF::Type ) ) {
			static_cast<idPhysics_AF *>( ent->GetPhysics() )->JoltAddContact( c );
			continue;
		}
		for ( int j = bodyHash.First( c.body ); j >= 0; j = bodyHash.Next( j ) ) {
			if ( bodyHandles[j] == c.body ) {
				bodies[j]->JoltAddContact( c );
				break;
			}
		}
	}
}

/*
====================
idJoltWorld::RunFrame
====================
*/
void idJoltWorld::RunFrame( void ) {
	if ( !active || service == NULL ) {
		return;
	}
	if ( IsHeld() ) {
		return;
	}
	if ( worldGravity != gameLocal.GetGravity() ) {
		worldGravity = gameLocal.GetGravity();
		service->SetWorldGravity( worldGravity.ToFloatPtr() );
	}
	const float seconds = MS2SEC( gameLocal.msec );
	SyncProxies( seconds );
	if ( service->GetNumActiveBodies() > 0 ) {
		service->Step( seconds, 1 );
	}
	DistributeContacts();
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[i]->JoltAfterStep();
	}
	for ( int i = 0; i < figures.Num(); i++ ) {
		figures[i]->JoltAfterStep();
	}
	if ( g_physicsJoltStats.GetBool() && ( gameLocal.framenum % gameLocal.gameHz ) == 0 ) {
		PrintStats();
	}
}

/*
====================
idJoltWorld::PrintStats
====================
*/
void idJoltWorld::PrintStats( void ) const {
	int numProxies = 0;
	for ( int i = 0; i < proxies.Num(); i++ ) {
		if ( proxies[i].entityNum >= 0 ) {
			numProxies++;
		}
	}
	int activeFigures = 0;
	for ( int i = 0; i < figures.Num(); i++ ) {
		activeFigures += figures[i]->IsAtRest() ? 0 : 1;
	}
	gameLocal.Printf( "Jolt: %d bodies (%d active), %d rigid bodies, %d ragdolls (%d active), %d proxies\n",
		service ? service->GetNumBodies() : 0, service ? service->GetNumActiveBodies() : 0, bodies.Num(), figures.Num(), activeFigures, numProxies );
}

