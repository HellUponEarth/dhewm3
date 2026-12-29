/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "WorldSpawn.h"
#include "Projectile.h"
#include "Weapon.h"
#include "GlassPane.h"

static const int	MAX_GLASS_PLANES		= 8;
static const int	MAX_WAITING_HITS		= 6;
static const int	MAX_FALLING_PIECES		= 56;
static const int	CRACK_STEPS_PER_TIC		= 4;		// for all the glass of the level, about 1 ms each
static const int	PIECE_ALIVE_TIME		= 12000;
static const int	PIECE_FADE_TIME			= 3000;
static const int	FALLING_CLIP_ID			= 4096;		// what stands is numbered from 0, what falls from here
static const float	MIN_PIECE_AREA			= 2.0f;		// smaller ones are dust
static const float	BLAST_SPEED				= 420.0f;	// how fast an explosion throws them at most
static const float	GLASS_HALF_THICKNESS	= 0.2f;
static const float	CRACK_HALF_WIDTH		= 0.07f;

// A crack scatters the light that reaches it: white paint, a lit picture that adds to what is behind it. The pictures
// made for glass take the dark tint of the pane and would leave nothing to see.
static const char *	CRACK_MATERIAL			= "textures/decals/whitesquare128";
static const idVec2	CRACK_ST( 0.473f, 0.973f );		// on the paint, the middle of the picture is empty

/*
================
idGlassPane::idGlassPane
================
*/
idGlassPane::idGlassPane( void ) {
	self = NULL;
	soundTime = gameLocal.time;
	physicsObj = NULL;
	bounds.Clear();
	standing = false;
	active = true;
	changed = true;
}

/*
================
idGlassPane::~idGlassPane
================
*/
idGlassPane::~idGlassPane( void ) {
	planes.DeleteContents( true );
	falling.DeleteContents( true );
}

/*
================
idGlassPane::Init

Every flat part of the model becomes a sheet of its own.
================
*/
bool idGlassPane::Init( idEntity *owner, idPhysics_StaticMulti *ownerPhysics, const idRenderModel *model ) {
	self = owner;
	physicsObj = ownerPhysics;
	random.SetSeed( gameLocal.time * 31 + owner->entityNumber );

	if ( model == NULL || model->NumSurfaces() < 1 || model->Surface( 0 )->geometry == NULL ) {
		return false;
	}
	const srfTriangles_t *tri = model->Surface( 0 )->geometry;
	// the physics of the owner sit at the center of its first shard by now, so ask the level
	idVec3 origin;
	idMat3 axis;
	owner->spawnArgs.GetVector( "origin", "0 0 0", origin );
	if ( !owner->spawnArgs.GetMatrix( "rotation", "1 0 0 0 1 0 0 0 1", axis ) ) {
		axis = idAngles( 0.0f, owner->spawnArgs.GetFloat( "angle" ), 0.0f ).ToMat3();
	}

	idList<bool> used;
	used.AssureSize( tri->numIndexes / 3, false );

	for ( int first = 0; first < used.Num(); first++ ) {
		if ( used[first] ) {
			continue;
		}
		const idVec3 &a = tri->verts[tri->indexes[first * 3 + 0]].xyz;
		const idVec3 &b = tri->verts[tri->indexes[first * 3 + 1]].xyz;
		const idVec3 &c = tri->verts[tri->indexes[first * 3 + 2]].xyz;
		idVec3 normal = ( c - a ).Cross( b - a );
		if ( normal.Normalize() < 0.01f ) {
			used[first] = true;
			continue;
		}
		if ( planes.Num() == MAX_GLASS_PLANES ) {
			return false;
		}

		glassPlane_t *plane = new glassPlane_t;
		planes.Append( plane );
		plane->origin = origin + a * axis;
		plane->axis[2] = normal * axis;
		plane->axis[2].NormalVectors( plane->axis[0], plane->axis[1] );
		plane->axis[1] = plane->axis[2].Cross( plane->axis[0] );
		plane->maxSpeed = 0.0f;
		plane->drift.Zero();

		// grow over all triangles in the same plane that share a corner. The renderer splits corners
		// where the texture jumps, so go by position
		idList<idGlassSheet::glassVert_t> verts;
		idList<int> indexes;
		bool grown = true;
		while ( grown ) {
			grown = false;
			for ( int i = first; i < used.Num(); i++ ) {
				if ( used[i] ) {
					continue;
				}
				idGlassSheet::glassVert_t v[3];
				int index[3], numShared = 0;
				bool flat = true;
				for ( int j = 0; j < 3; j++ ) {
					const idDrawVert &dv = tri->verts[tri->indexes[i * 3 + j]];
					const idVec3 d = ( dv.xyz - a ) * axis;
					if ( idMath::Fabs( d * plane->axis[2] ) > 0.25f ) {
						flat = false;
						break;
					}
					v[j].xy.Set( d * plane->axis[0], d * plane->axis[1] );
					v[j].st = dv.st;
					v[j].strength = 1.0f;
					index[j] = -1;
					for ( int k = 0; k < verts.Num(); k++ ) {
						if ( ( verts[k].xy - v[j].xy ).LengthSqr() < Square( 0.05f ) ) {
							index[j] = k;
							numShared++;
							break;
						}
					}
				}
				if ( !flat || ( i != first && numShared == 0 ) ) {
					continue;
				}
				for ( int j = 0; j < 3; j++ ) {
					if ( index[j] < 0 ) {
						index[j] = verts.Append( v[j] );
					}
					indexes.Append( index[j] );
				}
				used[i] = true;
				grown = true;
			}
		}
		if ( !plane->sheet.Init( verts, indexes, random.RandomInt() * 7919 + first ) ) {
			return false;
		}
	}
	return ( planes.Num() > 0 );
}

/*
================
idGlassPane::AddMark
================
*/
void idGlassPane::AddMark( const idVec3 &center, const idPlane &s, const idPlane &t ) {
	for ( int i = 0; i < marks.Num(); i++ ) {
		if ( ( marks[i].center - center ).LengthSqr() < Square( 0.1f ) ) {
			return;		// the same mark on the shard next to it
		}
	}
	glassMark_t mark;
	mark.center = center;
	mark.s = s;
	mark.t = t;
	marks.Append( mark );
}

/*
================
idGlassPane::NearestPlane
================
*/
int idGlassPane::NearestPlane( const idVec3 &point ) const {
	int best = 0;
	float bestDist = idMath::INFINITY;
	for ( int i = 0; i < planes.Num(); i++ ) {
		const idVec3 d = point - planes[i]->origin;
		const idVec2 xy( d * planes[i]->axis[0], d * planes[i]->axis[1] );
		float dist = idMath::Fabs( d * planes[i]->axis[2] );
		if ( planes[i]->sheet.FindTri( xy ) < 0 ) {
			dist += 16.0f;		// in front of a hole, or next to the pane
		}
		if ( dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
	}
	return best;
}

/*
================
idGlassPane::AddHit
================
*/
void idGlassPane::AddHit( const idVec3 &point, const idVec3 &dir, const float radius, const float impulse, const float duration, const bool through, const float maxSpeed, const idVec3 &drift ) {
	glassHit_t hit;
	hit.plane = NearestPlane( point );
	const glassPlane_t &plane = *planes[hit.plane];
	const idVec3 d = point - plane.origin;
	hit.point.Set( d * plane.axis[0], d * plane.axis[1] );
	hit.radius = radius;
	hit.impulse = ( dir * plane.axis[2] < 0.0f ) ? -impulse : impulse;
	hit.duration = duration;
	hit.through = through;
	hit.maxSpeed = maxSpeed;
	hit.drift = drift;
	active = true;

	// One blow can arrive twice, as the collision and as the push of the damage. And when more
	// comes in than we can work off, blows close to each other become one
	const float reach = ( hits.Num() >= MAX_WAITING_HITS ) ? idMath::INFINITY : 1.0f;
	int best = -1;
	float bestDist = reach;
	for ( int i = 0; i < hits.Num(); i++ ) {
		const float dist = ( hits[i].point - hit.point ).Length();
		if ( hits[i].plane == hit.plane && dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
	}
	if ( best < 0 ) {
		if ( hits.Num() < MAX_WAITING_HITS ) {
			hits.Append( hit );
		}
		return;
	}
	glassHit_t &other = hits[best];
	if ( bestDist > 1.0f ) {
		other.impulse += hit.impulse;
		other.radius = Min( other.radius * 1.2f, 24.0f );
	} else if ( idMath::Fabs( hit.impulse ) > idMath::Fabs( other.impulse ) ) {
		other = hit;
	}
	other.maxSpeed = Max( other.maxSpeed, maxSpeed );
}

/*
================
idGlassPane::Push

The game measures pushes to suit crates and bodies. For the glass only the kind of blow
counts: how wide, how sudden, and roughly how hard.
================
*/
void idGlassPane::Push( idEntity *pusher, const int id, const idVec3 &point, const idVec3 &impulse ) {
	if ( id >= FALLING_CLIP_ID ) {
		if ( id - FALLING_CLIP_ID < falling.Num() ) {
			falling[id - FALLING_CLIP_ID]->physicsObj.ApplyImpulse( 0, point, impulse );
			active = true;
		}
		return;
	}

	idVec3 dir = impulse;
	const float push = dir.Normalize();
	if ( push <= 0.0f ) {
		return;
	}

	if ( pusher == NULL || pusher == static_cast<idEntity *>( gameLocal.world ) ) {
		// explosions and force fields push every collision model on its own
		glassPush_t p;
		p.point = point;
		p.impulse = impulse;
		pushes.Append( p );
		active = true;
	} else if ( pusher->IsType( idProjectile::Type ) ) {
		const bool large = ( push > 3000.0f );
		AddHit( point, dir, large ? 2.5f : 1.2f, large ? 2.5e5f : 1.2e5f, 0.002f, true, 250.0f, vec3_origin );
	} else if ( pusher->IsType( idWeapon::Type ) ) {
		AddHit( point, dir, 5.0f, 2.0e6f, 0.015f, true, 220.0f, vec3_origin );
	} else {
		const idBounds &b = pusher->GetPhysics()->GetAbsBounds();
		const float radius = idMath::ClampFloat( 3.0f, 20.0f, 0.4f * Min( b[1].z - b[0].z, Max( b[1].x - b[0].x, b[1].y - b[0].y ) ) );
		const idVec3 &velocity = pusher->GetPhysics()->GetLinearVelocity();
		AddHit( point, dir, radius, idMath::ClampFloat( 5.0e5f, 2.0e7f, push * 150.0f ), 0.03f, true, 80.0f + 1.2f * velocity.Length(), velocity * 0.3f );
	}
}

/*
================
idGlassPane::Touch

Broken glass doesn't stop anyone, so whoever walks into it has to clear it away.
================
*/
void idGlassPane::Touch( idEntity *other, const int id ) {
	if ( !standing || id < 0 || id >= physicsObj->GetNumClipModels() ) {
		return;
	}
	const idClipModel *clipModel = physicsObj->GetClipModel( id );
	if ( clipModel == NULL || hits.Num() >= MAX_WAITING_HITS ) {
		return;
	}
	const int plane = NearestPlane( clipModel->GetOrigin() );
	if ( planes[plane]->sheet.IsCracking() ) {
		return;			// already giving way
	}
	const idBounds &b = other->GetPhysics()->GetAbsBounds();
	idVec3 point = clipModel->GetOrigin();
	for ( int i = 0; i < 3; i++ ) {
		point[i] = idMath::ClampFloat( b[0][i], b[1][i], point[i] );
	}
	for ( int i = 0; i < hits.Num(); i++ ) {
		const idVec3 d = point - planes[plane]->origin;
		if ( hits[i].plane == plane && ( hits[i].point - idVec2( d * planes[plane]->axis[0], d * planes[plane]->axis[1] ) ).LengthSqr() < Square( 20.0f ) ) {
			return;
		}
	}
	idVec3 dir = other->GetPhysics()->GetLinearVelocity();
	const float speed = dir.Normalize();
	const float push = speed * other->GetPhysics()->GetMass();
	AddHit( point, dir, 14.0f, idMath::ClampFloat( 1.5e6f, 2.0e7f, push * 150.0f ), 0.03f, true, 80.0f + 1.2f * speed, dir * ( speed * 0.3f ) );
}

/*
================
idGlassPane::FindIntruder

Someone coming through the pane while a force field of the level breaks it.
================
*/
bool idGlassPane::FindIntruder( idVec3 &point ) const {
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent == self || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) || ent->IsType( idWeapon::Type ) || ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		const renderEntity_t *re = ent->GetRenderEntity();
		if ( re->hModel == NULL ) {
			continue;
		}
		idBounds b;
		b.FromTransformedBounds( re->bounds, re->origin, re->axis );
		if ( b.IntersectsBounds( bounds.Expand( 16.0f ) ) ) {
			point = b.GetCenter();
			for ( int i = 0; i < 3; i++ ) {
				point[i] = idMath::ClampFloat( bounds[0][i], bounds[1][i], point[i] );
			}
			return true;
		}
	}
	return false;
}

/*
================
idGlassPane::AddBlast

Puts the pushes of one blast together again. They all point away from the blast, so the
place that is pushed most squarely is the one closest to it.
================
*/
void idGlassPane::AddBlast( void ) {
	if ( pushes.Num() == 0 ) {
		return;
	}
	for ( int p = 0; p < planes.Num(); p++ ) {
		const idVec3 &normal = planes[p]->axis[2];
		float most = 0.0f;
		for ( int i = 0; i < pushes.Num(); i++ ) {
			most = Max( most, idMath::Fabs( pushes[i].impulse * normal ) );
		}
		if ( most <= 0.0f ) {
			continue;
		}
		idVec3 point = vec3_origin;
		float weight = 0.0f, total = 0.0f, squarest = 0.0f, least = idMath::INFINITY;
		for ( int i = 0; i < pushes.Num(); i++ ) {
			if ( NearestPlane( pushes[i].point ) != p ) {
				continue;
			}
			const float square = idMath::Fabs( pushes[i].impulse * normal ) / most;
			const float w = idMath::Pow( square, 12.0f );
			point += pushes[i].point * w;
			weight += w;
			total += pushes[i].impulse * normal;
			squarest = Max( squarest, square );
			least = Min( least, square );
		}
		if ( weight <= 0.0f || total == 0.0f ) {
			continue;
		}
		point *= 1.0f / weight;

		// pushed evenly all over: a force field that stands in for a monster
		float radius = 24.0f;
		bool through = false;
		if ( least > 0.9f * squarest && FindIntruder( point ) ) {
			radius = 20.0f;
			through = true;
		}
		const idVec3 dir = ( total < 0.0f ) ? -normal : normal;
		AddHit( point, dir, radius, idMath::ClampFloat( 4.0e6f, 3.0e7f, idMath::Fabs( total ) * 20.0f ), 0.03f, through, BLAST_SPEED, vec3_origin );
	}
	pushes.Clear();
}

/*
================
idGlassPane::DropPiece
================
*/
void idGlassPane::DropPiece( const int planeNum, const int pieceNum ) {
	glassPlane_t &plane = *planes[planeNum];
	idGlassSheet &sheet = plane.sheet;
	const idGlassSheet::glassPiece_t piece = sheet.pieces[pieceNum];

	if ( piece.area < MIN_PIECE_AREA || falling.Num() >= MAX_FALLING_PIECES ) {
		sheet.RemovePiece( pieceNum );
		return;
	}

	fallingPiece_t *fall = new fallingPiece_t;
	idList<idVec2> points;
	for ( int i = 0; i < sheet.tris.Num(); i++ ) {
		const idGlassSheet::glassTri_t &t = sheet.tris[i];
		if ( t.gone || t.piece != pieceNum ) {
			continue;
		}
		fallingVert_t v[3];
		for ( int j = 0; j < 3; j++ ) {
			const idGlassSheet::glassVert_t &sv = sheet.verts[t.v[j]];
			const idVec2 xy = sv.xy - piece.center;
			v[j].xyz.Set( xy.x, xy.y, 0.0f );
			v[j].st = sv.st;
			fall->verts.Append( v[j] );
			points.Append( xy );
		}
		for ( int j = 0; j < 3; j++ ) {
			if ( t.n[j] < 0 || t.cracked[j] || sheet.tris[t.n[j]].gone ) {
				fall->rim.Append( v[j] );
				fall->rim.Append( v[( j + 1 ) % 3] );
			}
		}
	}

	// it collides as the hull around it, seen from eight sides
	idFixedWinding w;
	int last = -1, firstPoint = -1;
	for ( int i = 0; i < 8; i++ ) {
		const float angle = -idMath::TWO_PI * i / 8.0f;
		const idVec2 dir( idMath::Cos( angle ), idMath::Sin( angle ) );
		int best = 0;
		for ( int j = 1; j < points.Num(); j++ ) {
			if ( points[j] * dir > points[best] * dir ) {
				best = j;
			}
		}
		if ( ( last >= 0 && points[best].Compare( points[last], 0.2f ) ) || ( firstPoint >= 0 && points[best].Compare( points[firstPoint], 0.2f ) ) ) {
			continue;
		}
		if ( firstPoint < 0 ) {
			firstPoint = best;
		}
		last = best;
		w.AddPoint( idVec3( points[best].x, points[best].y, 0.0f ) );
	}
	if ( w.GetNumPoints() < 3 || w.GetArea() < 0.5f * MIN_PIECE_AREA ) {
		delete fall;
		sheet.RemovePiece( pieceNum );
		return;
	}
	idTraceModel trm;
	trm.SetupPolygon( w );
	trm.Shrink( CM_CLIP_EPSILON );
	idClipModel *clipModel = new idClipModel( trm );

	const float speed = idMath::ClampFloat( -plane.maxSpeed, plane.maxSpeed, piece.speed );
	const float spinScale = ( idMath::Fabs( piece.speed ) > plane.maxSpeed ) ? plane.maxSpeed / idMath::Fabs( piece.speed ) : 1.0f;
	idVec3 velocity = plane.axis[2] * ( speed * ( 0.6f + 0.4f * random.RandomFloat() ) );
	velocity += plane.drift * random.RandomFloat();
	velocity += ( plane.axis[0] * random.CRandomFloat() + plane.axis[1] * random.CRandomFloat() ) * ( 6.0f + 0.12f * idMath::Fabs( speed ) );
	idVec3 spin = plane.axis[0] * ( piece.tilt.y * spinScale ) - plane.axis[1] * ( piece.tilt.x * spinScale );
	spin += plane.axis[0] * random.CRandomFloat() + plane.axis[1] * random.CRandomFloat();
	const float turning = spin.Normalize();

	idPhysics_RigidBody &body = fall->physicsObj;
	body.SetSelf( self );
	body.SetClipModel( clipModel, 0.1f );
	body.SetMass( idMath::ClampFloat( 0.5f, 20.0f, piece.area * 0.05f ) );
	body.SetOrigin( plane.origin + plane.axis[0] * piece.center.x + plane.axis[1] * piece.center.y );
	body.SetAxis( plane.axis );
	body.SetBouncyness( 0.05f );
	body.SetFriction( 0.6f, 0.6f, 0.4f );
	body.SetGravity( gameLocal.GetGravity() );
	body.SetContents( CONTENTS_RENDERMODEL );
	body.SetClipMask( MASK_SOLID | CONTENTS_MOVEABLECLIP );
	body.SetLinearVelocity( velocity );
	body.SetAngularVelocity( spin * Min( turning, 12.0f ) );
	clipModel->SetId( FALLING_CLIP_ID + falling.Num() );

	fall->time = gameLocal.time;
	falling.Append( fall );
	sheet.RemovePiece( pieceNum );
}

/*
================
idGlassPane::DropLoose

The cracks have stopped. What the frame doesn't hold falls, what it barely holds
follows a little later.
================
*/
void idGlassPane::DropLoose( const int planeNum ) {
	idGlassSheet &sheet = planes[planeNum]->sheet;

	// an explosion tears out what a bullet leaves hanging in the frame
	const bool blast = ( planes[planeNum]->maxSpeed >= BLAST_SPEED );

	sheet.FindPieces();
	for ( int i = loose.Num() - 1; i >= 0; i-- ) {
		if ( loose[i].plane == planeNum ) {
			loose.RemoveIndex( i );
		}
	}

	// large ones first, in case there are more than we let fall
	for ( float minArea = 40.0f; ; minArea = 0.0f ) {
		for ( int i = 0; i < sheet.pieces.Num(); i++ ) {
			const idGlassSheet::glassPiece_t &piece = sheet.pieces[i];
			if ( sheet.tris[piece.firstTri].gone || piece.area < minArea ) {
				continue;
			}
			if ( piece.heldLength < 0.5f || ( blast && Square( piece.heldLength ) < 1.6f * piece.area ) ) {
				DropPiece( planeNum, i );
			} else if ( minArea == 0.0f && Square( piece.heldLength ) < 0.35f * piece.area && sheet.pieces.Num() > 1 ) {
				const idGlassSheet::glassTri_t &t = sheet.tris[piece.firstTri];
				looseSpot_t spot;
				spot.plane = planeNum;
				spot.point = ( sheet.verts[t.v[0]].xy + sheet.verts[t.v[1]].xy + sheet.verts[t.v[2]].xy ) * ( 1.0f / 3.0f );
				spot.time = gameLocal.time + 150 + random.RandomInt( 2500 );
				loose.Append( spot );
			}
		}
		if ( minArea == 0.0f ) {
			break;
		}
	}
}

/*
================
idGlassPane::ClipPieces

Joins the triangles of each piece into as few convex polygons as a simple search finds.
================
*/
void idGlassPane::ClipPieces( const glassPlane_t &plane, idList<idFixedWinding> &windings ) const {
	typedef struct clipEdge_s {
		int		vert;
		int		other;			// triangle across the edge that starts here
	} clipEdge_t;
	const int MAX_CLIP_EDGES = 10;

	const idGlassSheet &sheet = plane.sheet;
	idList<idList<clipEdge_t> > polys;
	idList<int> polyOf;
	polys.SetNum( sheet.tris.Num() );
	polyOf.SetNum( sheet.tris.Num() );
	for ( int i = 0; i < sheet.tris.Num(); i++ ) {
		polyOf[i] = i;
		polys[i].SetGranularity( 4 );
		for ( int j = 0; j < 3 && !sheet.tris[i].gone; j++ ) {
			clipEdge_t e;
			e.vert = sheet.tris[i].v[j];
			e.other = sheet.tris[i].n[j];
			polys[i].Append( e );
		}
	}

	for ( int i = 0; i < polys.Num(); i++ ) {
		for ( int j = 0; j < polys[i].Num(); j++ ) {
			const int num = polys[i].Num();
			const int other = polys[i][j].other;
			if ( other < 0 || sheet.tris[other].gone || sheet.tris[other].piece != sheet.tris[i].piece || polyOf[other] == i ) {
				continue;
			}
			const idList<clipEdge_t> &q = polys[polyOf[other]];
			if ( num + q.Num() - 2 > MAX_CLIP_EDGES ) {
				continue;
			}
			int k;
			for ( k = 0; k < q.Num(); k++ ) {
				if ( q[k].vert == polys[i][( j + 1 ) % num].vert && q[( k + 1 ) % q.Num()].vert == polys[i][j].vert ) {
					break;
				}
			}
			if ( k == q.Num() ) {
				continue;
			}
			idList<clipEdge_t> joined;
			for ( int l = 1; l < num; l++ ) {
				joined.Append( polys[i][( j + l ) % num] );
			}
			for ( int l = 1; l < q.Num(); l++ ) {
				joined.Append( q[( k + l ) % q.Num()] );
			}
			int l;
			for ( l = 0; l < joined.Num(); l++ ) {
				const idVec2 &a = sheet.verts[joined[l].vert].xy;
				const idVec2 &b = sheet.verts[joined[( l + 1 ) % joined.Num()].vert].xy;
				const idVec2 &c = sheet.verts[joined[( l + 2 ) % joined.Num()].vert].xy;
				if ( ( b.x - a.x ) * ( c.y - b.y ) - ( b.y - a.y ) * ( c.x - b.x ) < -0.01f ) {
					break;
				}
			}
			if ( l < joined.Num() ) {
				continue;
			}
			const int gone = polyOf[other];
			for ( l = 0; l < polyOf.Num(); l++ ) {
				if ( polyOf[l] == gone ) {
					polyOf[l] = i;
				}
			}
			polys[i] = joined;
			polys[gone].Clear();
			j = -1;
		}
	}

	for ( int i = 0; i < polys.Num(); i++ ) {
		idFixedWinding w;
		const int num = polys[i].Num();
		// clockwise, and without corners in the middle of a straight side
		for ( int j = num - 1; j >= 0; j-- ) {
			const idVec2 &a = sheet.verts[polys[i][( j + 1 ) % num].vert].xy;
			const idVec2 &b = sheet.verts[polys[i][j].vert].xy;
			const idVec2 &c = sheet.verts[polys[i][( j + num - 1 ) % num].vert].xy;
			if ( idMath::Fabs( ( b.x - a.x ) * ( c.y - b.y ) - ( b.y - a.y ) * ( c.x - b.x ) ) > 0.02f ) {
				w.AddPoint( plane.origin + plane.axis[0] * b.x + plane.axis[1] * b.y );
			}
		}
		if ( w.GetNumPoints() >= 3 && w.GetArea() > 0.25f ) {
			windings.Append( w );
		}
	}
}

/*
================
idGlassPane::UpdateClip

Collision models for what still stands.
================
*/
void idGlassPane::UpdateClip( void ) {
	const int contents = physicsObj->GetContents();

	idList<idFixedWinding> windings;
	for ( int i = 0; i < planes.Num(); i++ ) {
		ClipPieces( *planes[i], windings );
	}
	for ( int i = physicsObj->GetNumClipModels() - 1; i >= 0; i-- ) {
		physicsObj->RemoveIndex( i );
	}
	for ( int i = 0; i < windings.Num(); i++ ) {
		idFixedWinding &w = windings[i];
		const idVec3 center = w.GetCenter();
		for ( int j = 0; j < w.GetNumPoints(); j++ ) {
			w[j].ToVec3() -= center;
		}
		idTraceModel trm;
		trm.SetupPolygon( w );
		trm.Shrink( CM_CLIP_EPSILON );
		physicsObj->SetClipModel( new idClipModel( trm ), 1.0f, i );
		physicsObj->SetOrigin( center, i );
		physicsObj->SetAxis( mat3_identity, i );
	}
	if ( windings.Num() > 0 ) {
		physicsObj->SetContents( contents );
	}
	standing = true;
}

/*
================
idGlassPane::Think
================
*/
bool idGlassPane::Think( void ) {
	static int	stepTime = -1;
	static int	stepsLeft = 0;
	bool		moved = false;

	if ( stepTime != gameLocal.time ) {
		stepTime = gameLocal.time;
		stepsLeft = CRACK_STEPS_PER_TIC;
	}
	changed = false;

	if ( bounds.IsCleared() ) {
		bounds = physicsObj->GetAbsBounds();
	}
	AddBlast();

	bool cracking = false;
	for ( int i = 0; i < planes.Num(); i++ ) {
		glassPlane_t &plane = *planes[i];
		while ( stepsLeft > 0 ) {
			if ( !plane.sheet.IsCracking() ) {
				int next;
				for ( next = 0; next < hits.Num() && hits[next].plane != i; next++ ) {
				}
				if ( next == hits.Num() ) {
					break;
				}
				// the first blow was heard already, and one explosion is one sound
				if ( gameLocal.time > soundTime + 100 ) {
					soundTime = gameLocal.time;
					self->StartSound( "snd_shatter", SND_CHANNEL_ANY, 0, false, NULL );
				}
				const glassHit_t &hit = hits[next];
				plane.maxSpeed = hit.maxSpeed;
				plane.drift = hit.drift;
				plane.sheet.Hit( hit.point, hit.radius, hit.impulse, hit.duration, hit.through );
				hits.RemoveIndex( next );
			}
			stepsLeft--;
			changed = true;
			if ( !plane.sheet.Crack() ) {
				DropLoose( i );
				moved = true;
			}
		}
		cracking |= plane.sheet.IsCracking();
	}

	for ( int i = loose.Num() - 1; i >= 0; i-- ) {
		glassPlane_t &plane = *planes[loose[i].plane];
		if ( gameLocal.time < loose[i].time || plane.sheet.IsCracking() ) {
			continue;
		}
		const int tri = plane.sheet.FindTri( loose[i].point );
		if ( tri >= 0 && plane.sheet.tris[tri].piece >= 0 ) {
			plane.maxSpeed = 15.0f;
			plane.drift.Zero();
			DropPiece( loose[i].plane, plane.sheet.tris[tri].piece );
			moved = true;
		}
		loose.RemoveIndex( i );
	}

	if ( moved || !standing ) {
		UpdateClip();
		changed = true;
	}

	// only the tics in which something moves cost anything
	bool restless = false;
	for ( int i = 0; i < falling.Num(); i++ ) {
		const int age = gameLocal.time - falling[i]->time;
		if ( age > PIECE_ALIVE_TIME ) {
			delete falling[i];
			falling.RemoveIndex( i );
			i--;
			changed = true;
			continue;
		}
		idPhysics_RigidBody &body = falling[i]->physicsObj;
		body.GetClipModel()->SetId( FALLING_CLIP_ID + i );
		if ( !body.IsAtRest() ) {
			body.Evaluate( gameLocal.time - gameLocal.previousTime, gameLocal.time );
			restless = true;
		}
		if ( age > PIECE_ALIVE_TIME - PIECE_FADE_TIME ) {
			changed = true;
		}
	}
	changed |= restless;

	bounds.Clear();
	bool left = false;
	for ( int i = 0; i < physicsObj->GetNumClipModels(); i++ ) {
		if ( physicsObj->GetClipModel( i ) != NULL ) {
			bounds.AddBounds( physicsObj->GetClipModel( i )->GetAbsBounds() );
			left = true;
		}
	}
	for ( int i = 0; i < falling.Num(); i++ ) {
		// the hull it collides with is a little smaller than what is drawn
		bounds.AddBounds( falling[i]->physicsObj.GetAbsBounds().Expand( 2.0f ) );
		left = true;
	}

	active = cracking || hits.Num() > 0 || loose.Num() > 0 || falling.Num() > 0;
	return left || active;
}

/*
================
SetGlassVert
================
*/
static void SetGlassVert( idDrawVert &v, const idVec3 &xyz, const idVec2 &st, const idMat3 &tangents, const dword color ) {
	v.Clear();
	v.xyz = xyz;
	v.st = st;
	v.normal = tangents[0];
	v.tangents[0] = tangents[1];
	v.tangents[1] = tangents[2];
	v.SetColor( color );
}

/*
================
AddGlassFace

A triangle or a four sided face, seen from the front.
================
*/
static void AddGlassFace( srfTriangles_t *tris, const idVec3 *xyz, const idVec2 *st, const int num, const idVec3 &normal, const dword color, const bool backSides ) {
	const idMat3 tangents = normal.ToMat3();
	const int first = tris->numVerts;
	for ( int i = 0; i < num; i++ ) {
		SetGlassVert( tris->verts[tris->numVerts++], xyz[i], st[i], tangents, color );
	}
	for ( int i = 2; i < num; i++ ) {
		tris->indexes[tris->numIndexes++] = first;
		tris->indexes[tris->numIndexes++] = first + i;
		tris->indexes[tris->numIndexes++] = first + i - 1;
		if ( backSides ) {
			tris->indexes[tris->numIndexes++] = first;
			tris->indexes[tris->numIndexes++] = first + i - 1;
			tris->indexes[tris->numIndexes++] = first + i;
		}
	}
}

/*
================
idGlassPane::AddSurfaces
================
*/
void idGlassPane::AddSurfaces( idRenderModel *model, const float *shaderParms, const idMaterial *material, const idMaterial *markMaterial ) const {
	const bool backSides = material->ShouldCreateBackSides();
	const bool markBackSides = markMaterial->ShouldCreateBackSides();

	const idMaterial *crackMaterial = declManager->FindMaterial( CRACK_MATERIAL, false );
	if ( crackMaterial == NULL ) {
		crackMaterial = markMaterial;
	}
	const bool crackBackSides = crackMaterial->ShouldCreateBackSides();

	int numTris = 0, numEdges = 0, numMarkTris = 0;
	for ( int i = 0; i < planes.Num(); i++ ) {
		numTris += planes[i]->sheet.tris.Num();
	}
	const int numCracks = numTris * 3 / 2 + 1;		// two triangles share an edge
	numEdges = numTris * 3;
	numMarkTris = numTris * marks.Num();
	for ( int i = 0; i < falling.Num(); i++ ) {
		numTris += falling[i]->verts.Num() / 3;
		numEdges += falling[i]->rim.Num() / 2;
	}

	srfTriangles_t *tris = model->AllocSurfaceTriangles( numTris * 3 + numEdges * 4, ( numTris * 3 + numEdges * 6 ) * ( backSides ? 2 : 1 ) );
	srfTriangles_t *markTris = model->AllocSurfaceTriangles( numMarkTris * 3, numMarkTris * ( markBackSides ? 6 : 3 ) );
	srfTriangles_t *crackTris = model->AllocSurfaceTriangles( numCracks * 8, numCracks * ( crackBackSides ? 24 : 12 ) );
	idVec3 xyz[4];
	idVec2 st[4];

	dword color = PackColor( idVec4( shaderParms[SHADERPARM_RED], shaderParms[SHADERPARM_GREEN], shaderParms[SHADERPARM_BLUE], 1.0f ) );
	const dword crackColor = PackColor( colorWhite );
	for ( int i = 0; i < planes.Num(); i++ ) {
		const glassPlane_t &plane = *planes[i];
		const idGlassSheet &sheet = plane.sheet;
		for ( int j = 0; j < sheet.tris.Num(); j++ ) {
			const idGlassSheet::glassTri_t &t = sheet.tris[j];
			if ( t.gone ) {
				continue;
			}
			for ( int k = 0; k < 3; k++ ) {
				const idGlassSheet::glassVert_t &v = sheet.verts[t.v[k]];
				xyz[k] = plane.origin + plane.axis[0] * v.xy.x + plane.axis[1] * v.xy.y;
				st[k] = v.st;
			}

			// pieces never sit quite as straight as the whole pane did, that is what makes them stand apart
			idVec3 normal = plane.axis[2];
			if ( t.piece >= 0 && t.piece < sheet.pieces.Num() && sheet.pieces.Num() > 1 ) {
				const idVec2 &center = sheet.pieces[t.piece].center;
				normal += plane.axis[0] * ( 0.05f * idMath::Sin( center.x * 1.7f + center.y * 2.9f ) );
				normal += plane.axis[1] * ( 0.05f * idMath::Sin( center.x * 2.3f - center.y * 1.3f ) );
				normal.Normalize();
			}
			AddGlassFace( tris, xyz, st, 3, normal, color, backSides );

			for ( int k = 0; k < marks.Num(); k++ ) {
				idVec2 markST[3];
				idBounds area;
				area.Clear();
				for ( int l = 0; l < 3; l++ ) {
					markST[l].Set( marks[k].s.Distance( xyz[l] ), marks[k].t.Distance( xyz[l] ) );
					area.AddPoint( idVec3( markST[l].x, markST[l].y, 0.0f ) );
				}
				if ( area.IntersectsBounds( idBounds( vec3_origin, idVec3( 1.0f, 1.0f, 0.0f ) ) ) ) {
					AddGlassFace( markTris, xyz, markST, 3, plane.axis[2], color, markBackSides );
				}
			}

			for ( int k = 0; k < 3; k++ ) {
				const int other = t.n[k];
				if ( other < 0 ) {
					continue;
				}
				const idVec3 a = xyz[k];
				const idVec3 b = xyz[( k + 1 ) % 3];
				idVec3 out = ( b - a ).Cross( plane.axis[2] );
				out.Normalize();
				idVec3 quad[4];
				idVec2 quadST[4] = { st[k], st[( k + 1 ) % 3], st[( k + 1 ) % 3], st[k] };
				if ( sheet.tris[other].gone ) {
					// the broken edge shows how thick the glass is
					const idVec3 thick = plane.axis[2] * GLASS_HALF_THICKNESS;
					quad[0] = a - thick;
					quad[1] = b - thick;
					quad[2] = b + thick;
					quad[3] = a + thick;
					AddGlassFace( tris, quad, quadST, 4, out, color, backSides );
				} else if ( t.cracked[k] && j < other ) {
					// a crack catches the light
					const idVec2 crackST[4] = { CRACK_ST, CRACK_ST, CRACK_ST, CRACK_ST };
					quad[0] = a - out * CRACK_HALF_WIDTH;
					quad[1] = b - out * CRACK_HALF_WIDTH;
					quad[2] = b + out * CRACK_HALF_WIDTH;
					quad[3] = a + out * CRACK_HALF_WIDTH;
					// light from either side of the pane shows it, and the dark tint of the pane doesn't
					AddGlassFace( crackTris, quad, crackST, 4, plane.axis[2], crackColor, crackBackSides );
					AddGlassFace( crackTris, quad, crackST, 4, -plane.axis[2], crackColor, crackBackSides );
				}
			}
		}
	}

	for ( int i = 0; i < falling.Num(); i++ ) {
		const fallingPiece_t &fall = *falling[i];
		const idVec3 &origin = fall.physicsObj.GetOrigin();
		const idMat3 &axis = fall.physicsObj.GetAxis();
		const int fading = gameLocal.time - fall.time - ( PIECE_ALIVE_TIME - PIECE_FADE_TIME );
		const float fade = ( fading > 0 ) ? Max( 0.0f, 1.0f - (float)fading / PIECE_FADE_TIME ) : 1.0f;
		color = PackColor( idVec4( shaderParms[SHADERPARM_RED] * fade, shaderParms[SHADERPARM_GREEN] * fade, shaderParms[SHADERPARM_BLUE] * fade, fade ) );

		for ( int j = 0; j < fall.verts.Num(); j += 3 ) {
			for ( int k = 0; k < 3; k++ ) {
				xyz[k] = origin + fall.verts[j + k].xyz * axis;
				st[k] = fall.verts[j + k].st;
			}
			AddGlassFace( tris, xyz, st, 3, axis[2], color, backSides );
		}
		for ( int j = 0; j < fall.rim.Num(); j += 2 ) {
			const idVec3 thick = axis[2] * GLASS_HALF_THICKNESS;
			const idVec3 a = origin + fall.rim[j].xyz * axis;
			const idVec3 b = origin + fall.rim[j + 1].xyz * axis;
			idVec3 out = ( b - a ).Cross( axis[2] );
			out.Normalize();
			xyz[0] = a - thick;
			xyz[1] = b - thick;
			xyz[2] = b + thick;
			xyz[3] = a + thick;
			st[0] = st[3] = fall.rim[j].st;
			st[1] = st[2] = fall.rim[j + 1].st;
			AddGlassFace( tris, xyz, st, 4, out, color, backSides );
		}
	}

	tris->tangentsCalculated = true;
	markTris->tangentsCalculated = true;
	crackTris->tangentsCalculated = true;
	SIMDProcessor->MinMax( tris->bounds[0], tris->bounds[1], tris->verts, tris->numVerts );
	SIMDProcessor->MinMax( markTris->bounds[0], markTris->bounds[1], markTris->verts, markTris->numVerts );
	SIMDProcessor->MinMax( crackTris->bounds[0], crackTris->bounds[1], crackTris->verts, crackTris->numVerts );

	modelSurface_t surface;
	memset( &surface, 0, sizeof( surface ) );
	surface.shader = material;
	surface.id = 0;
	surface.geometry = tris;
	model->AddSurface( surface );
	surface.shader = markMaterial;
	surface.id = 1;
	surface.geometry = markTris;
	model->AddSurface( surface );
	surface.shader = crackMaterial;
	surface.id = 2;
	surface.geometry = crackTris;
	model->AddSurface( surface );
}

/*
================
idGlassPane::Save
================
*/
void idGlassPane::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( random.GetSeed() );
	savefile->WriteBounds( bounds );
	savefile->WriteBool( standing );
	savefile->WriteBool( active );

	savefile->WriteInt( planes.Num() );
	for ( int i = 0; i < planes.Num(); i++ ) {
		savefile->WriteVec3( planes[i]->origin );
		savefile->WriteMat3( planes[i]->axis );
		savefile->WriteFloat( planes[i]->maxSpeed );
		savefile->WriteVec3( planes[i]->drift );
		planes[i]->sheet.Save( savefile );
	}
	savefile->WriteInt( hits.Num() );
	for ( int i = 0; i < hits.Num(); i++ ) {
		savefile->WriteInt( hits[i].plane );
		savefile->WriteVec2( hits[i].point );
		savefile->WriteFloat( hits[i].radius );
		savefile->WriteFloat( hits[i].impulse );
		savefile->WriteFloat( hits[i].duration );
		savefile->WriteBool( hits[i].through );
		savefile->WriteFloat( hits[i].maxSpeed );
		savefile->WriteVec3( hits[i].drift );
	}
	savefile->WriteInt( pushes.Num() );
	for ( int i = 0; i < pushes.Num(); i++ ) {
		savefile->WriteVec3( pushes[i].point );
		savefile->WriteVec3( pushes[i].impulse );
	}
	savefile->WriteInt( marks.Num() );
	for ( int i = 0; i < marks.Num(); i++ ) {
		savefile->WriteVec3( marks[i].center );
		savefile->WriteVec4( marks[i].s.ToVec4() );
		savefile->WriteVec4( marks[i].t.ToVec4() );
	}
	savefile->WriteInt( loose.Num() );
	for ( int i = 0; i < loose.Num(); i++ ) {
		savefile->WriteInt( loose[i].plane );
		savefile->WriteVec2( loose[i].point );
		savefile->WriteInt( loose[i].time );
	}
	savefile->WriteInt( falling.Num() );
	for ( int i = 0; i < falling.Num(); i++ ) {
		const fallingPiece_t &fall = *falling[i];
		savefile->WriteInt( fall.time );
		savefile->WriteStaticObject( fall.physicsObj );
		savefile->WriteInt( fall.verts.Num() );
		for ( int j = 0; j < fall.verts.Num(); j++ ) {
			savefile->WriteVec3( fall.verts[j].xyz );
			savefile->WriteVec2( fall.verts[j].st );
		}
		savefile->WriteInt( fall.rim.Num() );
		for ( int j = 0; j < fall.rim.Num(); j++ ) {
			savefile->WriteVec3( fall.rim[j].xyz );
			savefile->WriteVec2( fall.rim[j].st );
		}
	}
}

/*
================
idGlassPane::Restore
================
*/
void idGlassPane::Restore( idRestoreGame *savefile, idEntity *owner, idPhysics_StaticMulti *ownerPhysics ) {
	int num;
	idVec4 v;

	self = owner;
	physicsObj = ownerPhysics;
	changed = true;

	savefile->ReadInt( num );
	random.SetSeed( num );
	savefile->ReadBounds( bounds );
	savefile->ReadBool( standing );
	savefile->ReadBool( active );

	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		glassPlane_t *plane = new glassPlane_t;
		planes.Append( plane );
		savefile->ReadVec3( plane->origin );
		savefile->ReadMat3( plane->axis );
		savefile->ReadFloat( plane->maxSpeed );
		savefile->ReadVec3( plane->drift );
		plane->sheet.Restore( savefile );
	}
	savefile->ReadInt( num );
	hits.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadInt( hits[i].plane );
		savefile->ReadVec2( hits[i].point );
		savefile->ReadFloat( hits[i].radius );
		savefile->ReadFloat( hits[i].impulse );
		savefile->ReadFloat( hits[i].duration );
		savefile->ReadBool( hits[i].through );
		savefile->ReadFloat( hits[i].maxSpeed );
		savefile->ReadVec3( hits[i].drift );
	}
	savefile->ReadInt( num );
	pushes.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadVec3( pushes[i].point );
		savefile->ReadVec3( pushes[i].impulse );
	}
	savefile->ReadInt( num );
	marks.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadVec3( marks[i].center );
		savefile->ReadVec4( v );
		marks[i].s = idPlane( v.x, v.y, v.z, v.w );
		savefile->ReadVec4( v );
		marks[i].t = idPlane( v.x, v.y, v.z, v.w );
	}
	savefile->ReadInt( num );
	loose.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadInt( loose[i].plane );
		savefile->ReadVec2( loose[i].point );
		savefile->ReadInt( loose[i].time );
	}
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		fallingPiece_t *fall = new fallingPiece_t;
		falling.Append( fall );
		savefile->ReadInt( fall->time );
		savefile->ReadStaticObject( fall->physicsObj );
		int numVerts;
		savefile->ReadInt( numVerts );
		fall->verts.SetNum( numVerts );
		for ( int j = 0; j < numVerts; j++ ) {
			savefile->ReadVec3( fall->verts[j].xyz );
			savefile->ReadVec2( fall->verts[j].st );
		}
		savefile->ReadInt( numVerts );
		fall->rim.SetNum( numVerts );
		for ( int j = 0; j < numVerts; j++ ) {
			savefile->ReadVec3( fall->rim[j].xyz );
			savefile->ReadVec2( fall->rim[j].st );
		}
	}
}
