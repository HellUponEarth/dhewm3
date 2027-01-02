/*
===========================================================================

Copyright (C) 2027 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "cm/CollisionModel.h"
#include "Actor.h"
#include "Game_local.h"
#include "TouchShapes.h"

static const int	MAX_TOUCH_MODELS	= 256;
static const float	TOUCH_MOVED			= 0.02f;	// less is not worth waking anything up for
static const float	TOUCH_TELEPORTED	= 64.0f;	// more in one frame is no movement
static const float	TOUCH_REACH			= 0.1f;		// a point that rests on something may be this much further away
static const float	BONE_ROUNDNESS		= 0.45f;	// radius of a limb, for the width of its bone

/*
====================
AddFriction

	Takes back a part of the way along the surface, as much as the pressure against it allows
====================
*/
static ID_INLINE void AddFriction( const idVec3 &start, idVec3 &end, const idVec3 &normal, const float depth, const float friction ) {
	const idVec3 move = end - start;
	const idVec3 along = move - normal * ( move * normal );
	const float length = along.Length();
	if ( length > 1e-5f ) {
		end -= along * Min( 1.0f, friction * depth / length );
	}
}

/*
====================
idTouchShapes::AddShape
====================
*/
void idTouchShapes::AddShape( const idEntity *ent, int id, const idTraceModel *trm, cmHandle_t model, const idBounds &bounds, const idVec3 &origin, const idMat3 &axis ) {
	touchShape_t &shape = shapes.Alloc();
	shape.spawnId = gameLocal.GetSpawnId( ent );
	shape.id = id;
	shape.trm = trm;
	shape.model = model;
	shape.bounds = bounds;
	shape.origin = shape.lastOrigin = shape.fromOrigin = shape.toOrigin = origin;
	shape.axis = shape.lastAxis = shape.fromAxis = shape.toAxis = axis;
	shape.moved = false;
}

/*
====================
idTouchShapes::Gather
====================
*/
bool idTouchShapes::Gather( const idBounds &bounds, const idEntity *passEntity ) {
	idClipModel *clipModels[MAX_TOUCH_MODELS];
	idList<const idEntity *> actors;

	lastShapes.Swap( shapes );
	shapes.SetNum( 0, false );

	const int num = gameLocal.clip.ClipModelsTouchingBounds( bounds, CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE, clipModels, MAX_TOUCH_MODELS );
	for ( int i = 0; i < num; i++ ) {
		const idClipModel *clip = clipModels[i];
		idEntity *ent = clip->GetEntity();
		if ( ent == NULL || ent == passEntity || clip->IsRenderModel() ) {
			continue;		// a render model is what shots hit, the same body has simpler shapes
		}

		// Actors move as one box. Their ragdoll knows the limbs, also while it isn't used
		if ( ent->IsType( idActor::Type ) && ent->GetPhysics() != static_cast<idActor *>( ent )->GetAFPhysics() ) {
			if ( actors.FindIndex( ent ) >= 0 ) {
				continue;
			}
			actors.Append( ent );
			const idAF &af = static_cast<idActor *>( ent )->GetAF();
			const idTraceModel *trm;
			idVec3 origin;
			idMat3 axis;
			int limb;
			for ( limb = 0; af.GetLimb( ent, limb, trm, origin, axis ); limb++ ) {
				if ( trm != NULL ) {
					AddShape( ent, limb, trm, 0, trm->bounds, origin, axis );
				}
			}
			if ( limb > 0 ) {
				continue;
			}
		}

		if ( clip->IsTraceModel() && clip->GetTraceModel()->isConvex ) {
			AddShape( ent, clip->GetId(), clip->GetTraceModel(), 0, clip->GetBounds(), clip->GetOrigin(), clip->GetAxis() );
		} else if ( !clip->IsTraceModel() && ( clip->GetContents() & CONTENTS_SOLID ) ) {
			AddShape( ent, clip->GetId(), NULL, clip->Handle(), clip->GetBounds(), clip->GetOrigin(), clip->GetAxis() );
		}
	}

	bool changed = shapes.Num() != lastShapes.Num();
	for ( int i = 0; i < shapes.Num(); i++ ) {
		touchShape_t &shape = shapes[i];
		int j = i;			// mostly the order is the same
		if ( j >= lastShapes.Num() || lastShapes[j].spawnId != shape.spawnId || lastShapes[j].id != shape.id ) {
			for ( j = 0; j < lastShapes.Num(); j++ ) {
				if ( lastShapes[j].spawnId == shape.spawnId && lastShapes[j].id == shape.id ) {
					break;
				}
			}
			if ( j == lastShapes.Num() ) {
				changed = true;
				continue;
			}
		}
		const touchShape_t &last = lastShapes[j];
		if ( shape.origin.Compare( last.origin, TOUCH_MOVED ) && shape.axis.Compare( last.axis, 0.001f ) ) {
			// not where it is now: what creeps would never be seen to move
			shape.origin = shape.lastOrigin = shape.fromOrigin = shape.toOrigin = last.origin;
			shape.axis = shape.lastAxis = shape.fromAxis = shape.toAxis = last.axis;
			continue;
		}
		changed = true;
		if ( ( shape.origin - last.origin ).LengthSqr() < Square( TOUCH_TELEPORTED ) ) {
			shape.moved = true;
			shape.lastOrigin = last.origin;
			shape.lastAxis = last.axis;
		}
	}
	return changed;
}

/*
====================
idTouchShapes::SetStep
====================
*/
void idTouchShapes::SetStep( float from, float to ) {
	for ( int i = 0; i < shapes.Num(); i++ ) {
		touchShape_t &shape = shapes[i];
		if ( !shape.moved ) {
			continue;
		}
		const idQuat lastQuat = shape.lastAxis.ToQuat();
		const idQuat quat = shape.axis.ToQuat();
		idQuat q;
		shape.fromOrigin.Lerp( shape.lastOrigin, shape.origin, from );
		shape.fromAxis = q.Slerp( lastQuat, quat, from ).ToMat3();
		shape.toOrigin.Lerp( shape.lastOrigin, shape.origin, to );
		shape.toAxis = q.Slerp( lastQuat, quat, to ).ToMat3();
	}
}

/*
====================
PushOutOfBone

	In the space of the limb. The collision shape of a bone is two pyramids with their points at the joints.
	Cloth would sink into every elbow and knee, so here it is as round as the limb.
====================
*/
static bool PushOutOfBone( const idBounds &bounds, idVec3 &a, idVec3 &b, const float radius, const float friction ) {
	const float boneRadius = BONE_ROUNDNESS * ( bounds[1].x - bounds[0].x );
	const float halfLength = Max( 0.0f, bounds[1].z - boneRadius );
	const float reach = boneRadius + radius;

	// The point of the way that is nearest to the middle line. Seen along the line that is the way past a circle
	const idVec2 move( b.x - a.x, b.y - a.y );
	const float lengthSqr = move.LengthSqr();
	const float f = lengthSqr > 1e-8f ? idMath::ClampFloat( 0.0f, 1.0f, -( a.x * move.x + a.y * move.y ) / lengthSqr ) : 1.0f;
	const idVec3 passing = a + ( b - a ) * f;
	const idVec3 passedLine( 0.0f, 0.0f, idMath::ClampFloat( -halfLength, halfLength, passing.z ) );
	const idVec3 endLine( 0.0f, 0.0f, idMath::ClampFloat( -halfLength, halfLength, b.z ) );
	const bool ended = ( b - endLine ).LengthSqr() < reach * reach;
	if ( !ended && ( passing - passedLine ).LengthSqr() >= Square( 0.5f * reach ) ) {
		return false;		// passed at most through the skin
	}

	const idVec3 startLine( 0.0f, 0.0f, idMath::ClampFloat( -halfLength, halfLength, a.z ) );
	idVec3 normal = b - endLine;
	idVec3 startNormal = a - startLine;
	const float startDistance = startNormal.Normalize();
	if ( ( startDistance > 0.5f * reach && normal * startNormal <= 0.0f ) || !ended || normal.Normalize() < 1e-3f ) {
		normal = startDistance > 1e-3f ? startNormal : idVec3( 1.0f, 0.0f, 0.0f );		// back to the side it came from
	}
	const float depth = reach - normal * ( b - endLine );
	const idVec3 from = a;
	b += normal * depth;
	AddFriction( from, b, normal, depth, friction );
	const float startDepth = reach - startDistance;
	if ( startDepth > 0.0f ) {
		a += normal * startDepth;
	}
	return true;
}

/*
====================
idTouchShapes::PushOutOfConvex
====================
*/
bool idTouchShapes::PushOutOfConvex( const touchShape_t &shape, idVec3 &start, idVec3 &end, float radius, float friction ) {
	// seen from the shape, which thereby stands still
	idVec3 a = ( start - shape.fromOrigin ) * shape.fromAxis.Transpose();
	idVec3 b = ( end - shape.toOrigin ) * shape.toAxis.Transpose();
	for ( int i = 0; i < 3; i++ ) {
		if ( ( a[i] < shape.bounds[0][i] - radius && b[i] < shape.bounds[0][i] - radius ) ||
				( a[i] > shape.bounds[1][i] + radius && b[i] > shape.bounds[1][i] + radius ) ) {
			return false;
		}
	}

	const idTraceModel &trm = *shape.trm;
	if ( trm.type == TRM_BONE ) {
		const idVec3 from = a;
		if ( !PushOutOfBone( trm.bounds, a, b, radius, friction ) ) {
			return false;
		}
		start += ( a - from ) * shape.toAxis;
		end = b * shape.toAxis + shape.toOrigin;
		return true;
	}

	float enter = -1.0f;
	float leave = 1.0f;
	int enterPoly = -1;
	float nearest = -idMath::INFINITY;
	int nearestPoly = -1;
	for ( int i = 0; i < trm.numPolys; i++ ) {
		const traceModelPoly_t &poly = trm.polys[i];
		const float da = poly.normal * a - poly.dist - radius;
		const float db = poly.normal * b - poly.dist - radius;
		if ( da > 0.0f ) {
			if ( db > 0.0f ) {
				return false;
			}
			const float f = da / ( da - db );
			if ( f > enter ) {
				enter = f;
				enterPoly = i;
			}
		} else if ( db > 0.0f ) {
			leave = Min( leave, da / ( da - db ) );
		}
		if ( db > nearest ) {
			nearest = db;
			nearestPoly = i;
		}
	}
	if ( enterPoly < 0 ) {
		// was inside already, e.g. because something appeared there: leave on the shortest way
		if ( nearestPoly < 0 || nearest > 0.0f ) {
			return false;
		}
		enterPoly = nearestPoly;
	} else if ( enter >= leave ) {
		return false;
	}

	const traceModelPoly_t &poly = trm.polys[enterPoly];
	const float depth = poly.dist + radius - poly.normal * b;
	const float startDepth = poly.dist + radius - poly.normal * a;
	idVec3 to = b + poly.normal * depth;
	AddFriction( a, to, poly.normal, depth, friction );
	end = to * shape.toAxis + shape.toOrigin;
	if ( startDepth > 0.0f ) {
		start += poly.normal * shape.toAxis * startDepth;		// no speed from being pushed out
	}
	return true;
}

/*
====================
idTouchShapes::PushOutOfModel

	Shape = NULL for the world. The surfaces of a collision model only hold what comes from the front.
====================
*/
bool idTouchShapes::PushOutOfModel( cmHandle_t model, const touchShape_t *shape, idVec3 &start, idVec3 &end, idVec3 &lean, float radius, float friction ) {
	const idVec3 &origin = shape ? shape->toOrigin : vec3_origin;
	const idMat3 &axis = shape ? shape->toAxis : mat3_identity;
	idVec3 from = start;
	if ( shape ) {
		if ( shape->moved ) {
			from = ( ( start - shape->fromOrigin ) * shape->fromAxis.Transpose() ) * axis + origin;
		}
		const idVec3 a = ( from - origin ) * axis.Transpose();
		const idVec3 b = ( end - origin ) * axis.Transpose();
		const float reach = radius + TOUCH_REACH;
		for ( int i = 0; i < 3; i++ ) {
			if ( ( a[i] < shape->bounds[0][i] - reach && b[i] < shape->bounds[0][i] - reach ) ||
					( a[i] > shape->bounds[1][i] + reach && b[i] > shape->bounds[1][i] + reach ) ) {
				return false;
			}
		}
	}

	trace_t trace;
	trace.fraction = 1.0f;
	if ( ( end - from ).LengthSqr() > 1e-8f ) {
		collisionModelManager->Translation( &trace, from, end, NULL, mat3_identity, MASK_SOLID, model, origin, axis );
	}
	if ( trace.fraction >= 1.0f && lean != vec3_origin ) {
		// It didn't go through, but may still rest on the surface. Without this look it would fall
		// through the radius and be lifted again all the time
		collisionModelManager->Translation( &trace, end, end - lean * ( radius + TOUCH_REACH ), NULL, mat3_identity, MASK_SOLID, model, origin, axis );
	}
	if ( trace.fraction >= 1.0f ) {
		return false;
	}
	const idVec3 normal = trace.c.normal;
	const float depth = radius - ( normal * end - trace.c.dist );
	lean = normal;
	if ( depth > 0.0f ) {
		end += normal * depth;
		AddFriction( from, end, normal, depth, friction );
		const float startDepth = radius - ( normal * from - trace.c.dist );
		if ( startDepth > 0.0f ) {
			start += normal * startDepth;		// no speed from being lifted, or it would hop
		}
	}
	return true;
}

/*
====================
idTouchShapes::PushConvex
====================
*/
bool idTouchShapes::PushConvex( idVec3 &start, idVec3 &end, float radius, float friction ) const {
	bool pushed = false;
	for ( int i = 0; i < shapes.Num(); i++ ) {
		if ( shapes[i].trm != NULL && PushOutOfConvex( shapes[i], start, end, radius, friction ) ) {
			pushed = true;
		}
	}
	return pushed;
}

/*
====================
idTouchShapes::Push

	The world comes last: between a body and a wall it is better to be in the body than behind the wall
====================
*/
void idTouchShapes::Push( idVec3 &start, idVec3 &end, idVec3 &lean, float radius, float friction, bool things ) const {
	if ( things ) {
		PushConvex( start, end, radius, friction );
	}
	bool leans = false;
	for ( int i = 0; i < shapes.Num() && things; i++ ) {
		if ( shapes[i].trm == NULL && PushOutOfModel( shapes[i].model, &shapes[i], start, end, lean, radius, friction ) ) {
			leans = true;
		}
	}
	if ( PushOutOfModel( 0, NULL, start, end, lean, radius, friction ) ) {
		leans = true;
	}
	if ( !leans ) {
		lean.Zero();
	} else if ( lean.z < 0.7f ) {
		// leans on a wall and may stand on the floor as well, one lean can't remember both
		idVec3 up( 0.0f, 0.0f, 1.0f );
		PushOutOfModel( 0, NULL, start, end, up, radius, friction );
	}
}
