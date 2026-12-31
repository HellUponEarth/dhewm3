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
#include "BrittleFracture.h"
#include "GlassPane.h"

static const int	MAX_GLASS_PLANES		= 24;
static const int	MAX_WAITING_HITS		= 6;
static const int	MAX_FALLING_PIECES		= 56;
static const int	MAX_SHARD_TIME			= 6000;		// msec, in case one never comes to rest
static const int	CRACK_STEPS_PER_TIC		= 4;		// for all the glass of the level, about 1 ms each
static const float	CHUNK_AREA				= 30.0f;	// what comes loose breaks up into pieces of about this size
static const float	MIN_CHUNK_AREA			= 7.0f;		// smaller ones are bits right away
static const float	MAX_SPLINTER_AREA		= 60.0f;	// larger pieces don't stay in the frame
static const float	CHUNK_SHARE				= 0.4f;		// how many chunks reach the floor in one piece
static const float	BLAST_SPEED				= 420.0f;	// how fast an explosion throws them at most
static const int	BLAST_CRACK_STEPS		= 24;		// nobody sees finer cracks in glass that flies apart, but everybody sees it wait
static const float	GLASS_HALF_THICKNESS	= 0.2f;
static const float	CRACK_HALF_WIDTH		= 0.07f;

// Every one of them is a few triangles for the graphics card, and some traces while it flies
static idCVar g_glassBits( "g_glassBits", "3000", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"about how many bits a whole window breaks into. Fewer are cheaper", 100, 12000 );

// A crack scatters the light that reaches it: white paint, a lit picture that adds to what is behind it. The pictures
// made for glass take the dark tint of the pane and would leave nothing to see.
static const char *	CRACK_MATERIAL			= "textures/decals/whitesquare128";
static const idVec2	CRACK_ST( 0.473f, 0.973f );		// on the paint, the middle of the picture is empty

/*
====================
idGlassPane::idGlassPane
====================
*/
idGlassPane::idGlassPane( void ) {
	self = NULL;
	soundTime = gameLocal.time;
	standing = false;
}

/*
====================
idGlassPane::~idGlassPane
====================
*/
idGlassPane::~idGlassPane( void ) {
	planes.DeleteContents( true );
}

/*
====================
idGlassPane::Init

	Every flat part of the model becomes a sheet of its own.
====================
*/
bool idGlassPane::Init( idBrittleFracture *owner, const idRenderModel *model ) {
	self = owner;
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
	OpenSeams();
	return ( planes.Num() > 0 );
}

/*
====================
idGlassPane::OpenSeams

	A window bent around a corner is several flat sheets next to each other. There is no frame
	between them, so nothing may stay hanging there.
====================
*/
void idGlassPane::OpenSeams( void ) {
	for ( int i = 0; i < planes.Num(); i++ ) {
		idGlassSheet &sheet = planes[i]->sheet;
		for ( int j = 0; j < sheet.tris.Num() * 3; j++ ) {
			idGlassSheet::glassTri_t &tri = sheet.tris[j / 3];
			if ( tri.n[j % 3] >= 0 ) {
				continue;
			}
			const idVec2 &a = sheet.verts[tri.v[j % 3]].xy;
			const idVec2 &b = sheet.verts[tri.v[( j + 1 ) % 3]].xy;
			const idVec3 start = planes[i]->Point( a );
			const idVec3 end = planes[i]->Point( b );
			for ( int k = 0; k < planes.Num() && tri.held[j % 3]; k++ ) {
				if ( k != i && HasRimEdge( *planes[k], start, end ) ) {
					tri.held[j % 3] = false;
				}
			}
		}
	}
}

/*
====================
idGlassPane::HasRimEdge
====================
*/
bool idGlassPane::HasRimEdge( const glassPlane_t &plane, const idVec3 &start, const idVec3 &end ) const {
	for ( int i = 0; i < plane.sheet.tris.Num() * 3; i++ ) {
		const idGlassSheet::glassTri_t &tri = plane.sheet.tris[i / 3];
		if ( tri.n[i % 3] >= 0 ) {
			continue;
		}
		const idVec2 &a = plane.sheet.verts[tri.v[i % 3]].xy;
		const idVec2 &b = plane.sheet.verts[tri.v[( i + 1 ) % 3]].xy;
		const idVec3 first = plane.Point( a );
		const idVec3 second = plane.Point( b );
		if ( ( first.Compare( start, 0.1f ) && second.Compare( end, 0.1f ) ) || ( first.Compare( end, 0.1f ) && second.Compare( start, 0.1f ) ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idGlassPane::NearestPlane
====================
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
====================
idGlassPane::AddHit
====================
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
====================
idGlassPane::Push

	The game measures pushes to suit crates and bodies. For the glass only the kind of blow
	counts: how wide, how sudden, and roughly how hard.
====================
*/
void idGlassPane::Push( idEntity *pusher, const idVec3 &point, const idVec3 &impulse ) {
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
====================
idGlassPane::Touch

	Broken glass doesn't stop anyone, so whoever walks into it has to clear it away.
====================
*/
void idGlassPane::Touch( idEntity *other, const idVec3 &origin ) {
	if ( !standing || hits.Num() >= MAX_WAITING_HITS ) {
		return;
	}
	const int plane = NearestPlane( origin );
	if ( planes[plane]->sheet.IsCracking() ) {
		return;			// already giving way
	}
	const idBounds &b = other->GetPhysics()->GetAbsBounds();
	idVec3 point = origin;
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
====================
idGlassPane::FindIntruder

	Someone coming through the pane while a force field of the level breaks it.
====================
*/
bool idGlassPane::FindIntruder( idVec3 &point ) const {
	const idBounds &bounds = self->bounds;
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
====================
idGlassPane::AddBlast

	Puts the pushes of one blast together again. They all point away from the blast, so the
	place that is pushed most squarely is the one closest to it.
====================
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
====================
idGlassPane::BitArea

	So that the whole window makes about g_glassBits of them. A small one makes fewer, because
	bits below half a centimeter can't be seen, and a wall of glass makes more.
====================
*/
float idGlassPane::BitArea( void ) const {
	float area = 0.0f;
	for ( int i = 0; i < planes.Num(); i++ ) {
		area += planes[i]->sheet.TotalArea();
	}
	return idMath::ClampFloat( 0.25f, 5.0f, area / g_glassBits.GetInteger() );
}

/*
====================
GetPoly

	The winding in the plane of its glass, counterclockwise.
====================
*/
static void GetPoly( const idFixedWinding &w, const idVec3 &origin, const idMat3 &axis, idGlassBits::glassPoly_t &poly ) {
	poly.numPoints = Min( w.GetNumPoints(), (int)( sizeof( poly.points ) / sizeof( poly.points[0] ) ) - 1 );
	for ( int i = 0; i < poly.numPoints; i++ ) {
		const idVec5 &p = w[i];
		const idVec3 d = p.ToVec3() - origin;
		poly.points[i].Set( d * axis[0], d * axis[1], p.s, p.t );
	}
	if ( poly.SignedArea() < 0.0f ) {
		for ( int i = 0; i < poly.numPoints / 2; i++ ) {
			idSwap( poly.points[i], poly.points[poly.numPoints - 1 - i] );
		}
	}
}

/*
====================
idGlassPane::DropPiece

	The cracks decide what comes loose. On the way out it breaks up: a part falls as shards, which
	last until they hit the floor, the rest is bits at once.
====================
*/
void idGlassPane::DropPiece( const int planeNum, const int pieceNum ) {
	glassPlane_t &plane = *planes[planeNum];
	idGlassSheet &sheet = plane.sheet;
	const idGlassSheet::glassPiece_t piece = sheet.pieces[pieceNum];
	const float bitArea = BitArea();

	idList<idFixedWinding> windings;
	idList<idGlassBits::glassPoly_t> chunks;
	GetConvexParts( plane, pieceNum, windings );
	for ( int i = 0; i < windings.Num(); i++ ) {
		idGlassBits::glassPoly_t poly;
		GetPoly( windings[i], plane.origin, plane.axis, poly );
		idGlassBits::Cut( poly, CHUNK_AREA, random, chunks );
	}

	const float speed = idMath::ClampFloat( -plane.maxSpeed, plane.maxSpeed, piece.speed );
	const float spinScale = ( idMath::Fabs( piece.speed ) > plane.maxSpeed ) ? plane.maxSpeed / idMath::Fabs( piece.speed ) : 1.0f;
	int numFalling = self->NumDroppedShards();
	for ( int i = 0; i < chunks.Num(); i++ ) {
		const float area = chunks[i].Area();
		idVec3 velocity = plane.axis[2] * ( speed * ( 0.6f + 0.4f * random.RandomFloat() ) );
		velocity += plane.drift * random.RandomFloat();

		if ( area < MIN_CHUNK_AREA || numFalling >= MAX_FALLING_PIECES || random.RandomFloat() > CHUNK_SHARE ) {
			bits.Crumble( chunks[i], plane.origin, plane.axis, bitArea, velocity, 36.0f + 0.2f * idMath::Fabs( speed ), random );
			continue;
		}

		idFixedWinding w;
		for ( int j = 0; j < chunks[i].numPoints; j++ ) {
			const idVec4 &p = chunks[i].points[j];
			w.AddPoint( plane.Point( p.ToVec2() ) );
			w[j].s = p.z;
			w[j].t = p.w;
		}
		velocity += ( plane.axis[0] * random.CRandomFloat() + plane.axis[1] * random.CRandomFloat() ) * ( 6.0f + 0.12f * idMath::Fabs( speed ) );
		idVec3 spin = plane.axis[0] * ( piece.tilt.y * spinScale ) - plane.axis[1] * ( piece.tilt.x * spinScale );
		spin += plane.axis[0] * random.CRandomFloat() + plane.axis[1] * random.CRandomFloat();
		const float turning = spin.Normalize();
		self->DropGlass( w, plane.axis[2], velocity, spin * Min( turning, 12.0f ), idMath::ClampFloat( 0.5f, 20.0f, area * 0.05f ) );
		numFalling++;
	}
	sheet.RemovePiece( pieceNum );
	self->BecomeActive( TH_THINK | TH_UPDATEVISUALS );
}

/*
====================
idGlassPane::ShardLanded

	Large ones burst where they hit something. The small ones may slide on, and once they lie still
	they need no rigid body any more.
====================
*/
bool idGlassPane::ShardLanded( const shard_t *shard ) {
	const bool resting = shard->physicsObj.IsAtRest() || gameLocal.time - shard->droppedTime > MAX_SHARD_TIME;
	const float area = shard->winding.GetArea();
	const bool bursting = ( area > 1.6f * MIN_CHUNK_AREA && shard->physicsObj.GetNumContacts() > 0 );
	if ( !resting && !bursting ) {
		return false;
	}

	idPlane front;
	idMat3 axis;
	idGlassBits::glassPoly_t poly;
	shard->winding.GetPlane( front );
	axis[2] = front.Normal();
	axis[2].NormalVectors( axis[0], axis[1] );
	axis[1] = axis[2].Cross( axis[0] );
	GetPoly( shard->winding, vec3_origin, axis, poly );

	const idVec3 &origin = shard->clipModel->GetOrigin();
	axis *= shard->clipModel->GetAxis();
	if ( bursting ) {
		idVec3 up = -gameLocal.GetGravity();
		up.Normalize();
		bits.Crumble( poly, origin + up * 0.5f, axis, BitArea(), shard->physicsObj.GetLinearVelocity() * 0.5f + up * 35.0f, 45.0f, random );
	} else {
		bits.AddResting( poly, origin, axis );
	}
	return true;
}

/*
====================
idGlassPane::DropLoose

	The cracks have stopped. What the frame doesn't hold falls, what it barely holds
	follows a little later.
====================
*/
void idGlassPane::DropLoose( const int planeNum ) {
	idGlassSheet &sheet = planes[planeNum]->sheet;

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
			// Splinters stay in the frame. An explosion takes everything else with it, after a bullet the
			// pane comes down bit by bit, starting at the hole
			const bool splinter = ( piece.area < MAX_SPLINTER_AREA && Square( piece.heldLength ) > piece.area );
			if ( piece.heldLength < 0.5f || ( blast && !splinter ) ) {
				DropPiece( planeNum, i );
			} else if ( minArea == 0.0f && !splinter ) {
				const idGlassSheet::glassTri_t &t = sheet.tris[piece.firstTri];
				looseSpot_t spot;
				spot.plane = planeNum;
				spot.point = ( sheet.verts[t.v[0]].xy + sheet.verts[t.v[1]].xy + sheet.verts[t.v[2]].xy ) * ( 1.0f / 3.0f );
				spot.time = gameLocal.time + 60 + idMath::Ftoi( ( piece.center - sheet.GetHitPoint() ).Length() * 5.0f ) + random.RandomInt( 200 );
				loose.Append( spot );
			}
		}
		if ( minArea == 0.0f ) {
			break;
		}
	}
}

/*
====================
idGlassPane::GetConvexParts

	Joins the triangles of a piece into as few convex polygons as a simple search finds.
	All corners stay, so that polygons next to each other meet without gaps.
====================
*/
void idGlassPane::GetConvexParts( const glassPlane_t &plane, const int pieceNum, idList<idFixedWinding> &windings ) const {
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
		for ( int j = 0; j < 3 && !sheet.tris[i].gone && sheet.tris[i].piece == pieceNum; j++ ) {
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
			// two polygons that share more than one edge leave a way in and straight out again
			int l;
			for ( l = 0; l < joined.Num() && joined.Num() > 4; l++ ) {
				const int next = ( l + 1 ) % joined.Num();
				if ( joined[l].vert == joined[( l + 2 ) % joined.Num()].vert ) {
					joined.RemoveIndex( Max( l, next ) );
					joined.RemoveIndex( Min( l, next ) );
					l = -1;
				}
			}
			for ( l = 0; l < joined.Num(); l++ ) {
				const idVec2 &a = sheet.verts[joined[l].vert].xy;
				const idVec2 &b = sheet.verts[joined[( l + 1 ) % joined.Num()].vert].xy;
				const idVec2 &c = sheet.verts[joined[( l + 2 ) % joined.Num()].vert].xy;
				if ( ( b.x - a.x ) * ( c.y - b.y ) - ( b.y - a.y ) * ( c.x - b.x ) < -0.01f || ( b - a ) * ( c - b ) < -0.99f * ( b - a ).Length() * ( c - b ).Length() ) {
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
		for ( int j = 0; j < num; j++ ) {
			const idGlassSheet::glassVert_t &v = sheet.verts[polys[i][j].vert];
			w.AddPoint( plane.Point( v.xy ) );
			w[w.GetNumPoints() - 1].s = v.st.x;
			w[w.GetNumPoints() - 1].t = v.st.y;
		}
		if ( num >= 3 && w.GetArea() > 0.02f ) {
			windings.Append( w );
		}
	}
}

/*
====================
idGlassPane::UpdateShards

	What still stands, as shards.
====================
*/
void idGlassPane::UpdateShards( void ) {
	idList<idFixedWinding> windings;
	idList<int> islands;
	for ( int i = 0; i < planes.Num(); i++ ) {
		const idGlassSheet &sheet = planes[i]->sheet;
		for ( int j = 0; j < sheet.pieces.Num(); j++ ) {
			// a number that stays the same as long as the piece does
			const idVec2 &center = sheet.pieces[j].center;
			const int island = ( sheet.pieces.Num() < 2 ) ? 0 : 1 + ( ( idMath::Ftoi( center.x * 8.0f ) * 73 + idMath::Ftoi( center.y * 8.0f ) * 179 ) & 1023 );
			GetConvexParts( *planes[i], j, windings );
			while ( islands.Num() < windings.Num() ) {
				islands.Append( island );
			}
		}
	}
	self->SetStandingShards( windings, islands );
	standing = true;
}

/*
====================
idGlassPane::Think
====================
*/
bool idGlassPane::Think( void ) {
	static int	stepTime = -1;
	static int	stepsLeft = 0;
	bool		moved = false;

	if ( stepTime != gameLocal.time ) {
		stepTime = gameLocal.time;
		stepsLeft = CRACK_STEPS_PER_TIC;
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
			self->BecomeActive( TH_UPDATEVISUALS );
			bool cracks = plane.sheet.Crack();
			if ( cracks && plane.maxSpeed >= BLAST_SPEED && plane.sheet.NumSteps() >= BLAST_CRACK_STEPS ) {
				plane.sheet.StopCracking();
				cracks = false;
			}
			if ( !cracks ) {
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
		UpdateShards();
	}
	const bool flying = bits.Think( self, random );
	return cracking || flying || hits.Num() > 0 || loose.Num() > 0;
}

/*
====================
AddGlassQuad
====================
*/
static void AddGlassQuad( srfTriangles_t *tris, const idVec3 *xyz, const idVec2 *st, const idVec3 &normal, const dword color, const bool backSides ) {
	static const int quadIndexes[12] = { 0, 2, 1, 0, 3, 2, 0, 1, 2, 0, 2, 3 };
	const idMat3 tangents = normal.ToMat3();
	const int first = tris->numVerts;
	for ( int i = 0; i < 4; i++ ) {
		idDrawVert &v = tris->verts[tris->numVerts++];
		v.Clear();
		v.xyz = xyz[i];
		v.st = st[i];
		v.normal = tangents[0];
		v.tangents[0] = tangents[1];
		v.tangents[1] = tangents[2];
		v.SetColor( color );
	}
	for ( int i = 0; i < ( backSides ? 12 : 6 ); i++ ) {
		tris->indexes[tris->numIndexes++] = first + quadIndexes[i];
	}
}

/*
====================
AddBrokenEdge

	The broken edge shows how thick the glass is.
====================
*/
static void AddBrokenEdge( srfTriangles_t *tris, const idVec3 &a, const idVec3 &b, const idVec2 &stA, const idVec2 &stB, const idVec3 &normal, const dword color, const bool backSides ) {
	const idVec3 thick = normal * GLASS_HALF_THICKNESS;
	const idVec3 xyz[4] = { a - thick, b - thick, b + thick, a + thick };
	const idVec2 st[4] = { stA, stB, stB, stA };
	idVec3 out = ( b - a ).Cross( normal );
	out.Normalize();
	AddGlassQuad( tris, xyz, st, out, color, backSides );
}

/*
====================
AddCrack

	Light from either side of the pane shows it, and the dark tint of the pane doesn't.
====================
*/
static void AddCrack( srfTriangles_t *tris, const idVec3 &a, const idVec3 &b, const idVec3 &normal, const bool backSides ) {
	const idVec2 st[4] = { CRACK_ST, CRACK_ST, CRACK_ST, CRACK_ST };
	idVec3 out = ( b - a ).Cross( normal );
	out.Normalize();
	out *= CRACK_HALF_WIDTH;
	const idVec3 xyz[4] = { a - out, b - out, b + out, a + out };
	const dword color = PackColor( colorWhite );
	AddGlassQuad( tris, xyz, st, normal, color, backSides );
	AddGlassQuad( tris, xyz, st, -normal, color, backSides );
}

/*
====================
idGlassPane::NumBrokenEdges
====================
*/
int idGlassPane::NumBrokenEdges( void ) const {
	int numEdges = 0;
	for ( int i = 0; i < planes.Num(); i++ ) {
		const idGlassSheet &sheet = planes[i]->sheet;
		for ( int j = 0; j < sheet.tris.Num() * 3; j++ ) {
			const idGlassSheet::glassTri_t &t = sheet.tris[j / 3];
			numEdges += ( !t.gone && t.n[j % 3] >= 0 && sheet.tris[t.n[j % 3]].gone );
		}
	}
	for ( int i = 0; i < self->shards.Num(); i++ ) {
		if ( self->shards[i]->droppedTime != -1 ) {
			numEdges += self->shards[i]->winding.GetNumPoints();
		}
	}
	return numEdges;
}

/*
====================
idGlassPane::AddBrokenEdges

	For the same surface as the shards.
====================
*/
void idGlassPane::AddBrokenEdges( srfTriangles_t *tris, const renderEntity_t *renderEntity, const bool backSides ) const {
	const dword color = self->ShardColor( NULL, renderEntity );
	for ( int i = 0; i < planes.Num(); i++ ) {
		const glassPlane_t &plane = *planes[i];
		const idGlassSheet &sheet = plane.sheet;
		for ( int j = 0; j < sheet.tris.Num() * 3; j++ ) {
			const idGlassSheet::glassTri_t &t = sheet.tris[j / 3];
			if ( !t.gone && t.n[j % 3] >= 0 && sheet.tris[t.n[j % 3]].gone ) {
				const idGlassSheet::glassVert_t &a = sheet.verts[t.v[j % 3]];
				const idGlassSheet::glassVert_t &b = sheet.verts[t.v[( j + 1 ) % 3]];
				AddBrokenEdge( tris, plane.Point( a.xy ), plane.Point( b.xy ), a.st, b.st, plane.axis[2], color, backSides );
			}
		}
	}
	for ( int i = 0; i < self->shards.Num(); i++ ) {
		const shard_t *shard = self->shards[i];
		if ( shard->droppedTime == -1 ) {
			continue;
		}
		const idFixedWinding &w = shard->winding;
		const idVec3 &origin = shard->clipModel->GetOrigin();
		const idMat3 &axis = shard->clipModel->GetAxis();
		const dword shardColor = self->ShardColor( shard, renderEntity );
		idPlane front;
		w.GetPlane( front );
		for ( int j = 0; j < w.GetNumPoints(); j++ ) {
			const idVec5 &a = w[j];
			const idVec5 &b = w[( j + 1 ) % w.GetNumPoints()];
			AddBrokenEdge( tris, origin + a.ToVec3() * axis, origin + b.ToVec3() * axis, idVec2( a.s, a.t ), idVec2( b.s, b.t ),
				-front.Normal() * axis, shardColor, backSides );
		}
	}
}

/*
====================
idGlassPane::AddCracks
====================
*/
void idGlassPane::AddCracks( idRenderModel *model ) const {
	const idMaterial *material = declManager->FindMaterial( CRACK_MATERIAL );
	const bool backSides = material->ShouldCreateBackSides();

	int numCracks = 0;
	for ( int i = 0; i < planes.Num(); i++ ) {
		const idGlassSheet &sheet = planes[i]->sheet;
		for ( int j = 0; j < sheet.tris.Num() * 3; j++ ) {
			numCracks += ( !sheet.tris[j / 3].gone && sheet.tris[j / 3].cracked[j % 3] );
		}
	}

	const int numVerts = numCracks * 8 + bits.NumGlints() * 4;
	const int numIndexes = numCracks * ( backSides ? 24 : 12 ) + bits.NumGlints() * ( backSides ? 12 : 6 );
	srfTriangles_t *tris = model->AllocSurfaceTriangles( numVerts, numIndexes );
	bits.AddGlints( tris, CRACK_ST, backSides );
	for ( int i = 0; i < planes.Num(); i++ ) {
		const glassPlane_t &plane = *planes[i];
		const idGlassSheet &sheet = plane.sheet;
		for ( int j = 0; j < sheet.tris.Num() * 3; j++ ) {
			const idGlassSheet::glassTri_t &t = sheet.tris[j / 3];
			const int other = t.n[j % 3];
			// both sides know about the crack, one of them draws it
			if ( !t.gone && t.cracked[j % 3] && j / 3 < other && !sheet.tris[other].gone ) {
				AddCrack( tris, plane.Point( sheet.verts[t.v[j % 3]].xy ), plane.Point( sheet.verts[t.v[( j + 1 ) % 3]].xy ), plane.axis[2], backSides );
			}
		}
	}
	tris->tangentsCalculated = true;
	SIMDProcessor->MinMax( tris->bounds[0], tris->bounds[1], tris->verts, tris->numVerts );

	modelSurface_t surface;
	memset( &surface, 0, sizeof( surface ) );
	surface.shader = material;
	surface.id = 2;
	surface.geometry = tris;
	model->AddSurface( surface );
}

/*
====================
idGlassPane::Save
====================
*/
void idGlassPane::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile );
	savefile->WriteInt( random.GetSeed() );
	savefile->WriteBool( standing );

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
	savefile->WriteInt( loose.Num() );
	for ( int i = 0; i < loose.Num(); i++ ) {
		savefile->WriteInt( loose[i].plane );
		savefile->WriteVec2( loose[i].point );
		savefile->WriteInt( loose[i].time );
	}
	bits.Save( savefile );
}

/*
====================
idGlassPane::Restore

	In savegame version 2 the pane kept bullet marks and falling pieces itself. They are read over:
	the pieces were only there for some seconds.
====================
*/
void idGlassPane::Restore( idRestoreGame *savefile, idBrittleFracture *owner ) {
	idRestoreBlock block( savefile );
	int num;
	const bool version2 = ( savefile->GetInternalSavegameVersion() == 2 );

	self = owner;

	savefile->ReadInt( num );
	random.SetSeed( num );
	if ( version2 ) {
		idBounds oldBounds;
		bool oldActive;
		savefile->ReadBounds( oldBounds );
		savefile->ReadBool( standing );
		savefile->ReadBool( oldActive );
		standing = false;		// there are no shards for it yet
	} else {
		savefile->ReadBool( standing );
	}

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
	if ( version2 ) {
		savefile->ReadInt( num );
		for ( int i = 0; i < num; i++ ) {
			idVec3 center;
			idVec4 s, t;
			savefile->ReadVec3( center );
			savefile->ReadVec4( s );
			savefile->ReadVec4( t );
		}
	}
	savefile->ReadInt( num );
	loose.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadInt( loose[i].plane );
		savefile->ReadVec2( loose[i].point );
		savefile->ReadInt( loose[i].time );
	}
	if ( savefile->GetInternalSavegameVersion() >= 5 ) {
		bits.Restore( savefile );
	}
	if ( version2 ) {
		// what stood had collision models without shards, the next Think makes new ones
		for ( int i = self->physicsObj.GetNumClipModels() - 1; i >= 0 && self->shards.Num() == 0; i-- ) {
			self->physicsObj.RemoveIndex( i );
		}
		// pieces in the air become shards that nobody sees, and end in their time. They can't be
		// deleted here, because what they touch may not be loaded yet
		savefile->ReadInt( num );
		for ( int i = 0; i < num; i++ ) {
			shard_t *shard = new shard_t;
			shard->islandNum = 0;
			shard->atEdge = false;
			savefile->ReadInt( shard->droppedTime );
			savefile->ReadStaticObject( shard->physicsObj );
			shard->clipModel = shard->physicsObj.GetClipModel();
			shard->clipModel->SetId( self->shards.Append( shard ) );
			for ( int j = 0; j < 2; j++ ) {
				int numVerts;
				savefile->ReadInt( numVerts );
				for ( int k = 0; k < numVerts; k++ ) {
					idVec3 xyz;
					idVec2 st;
					savefile->ReadVec3( xyz );
					savefile->ReadVec2( st );
				}
			}
		}
	}
}
