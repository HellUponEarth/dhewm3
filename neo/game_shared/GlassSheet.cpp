/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "idlib/math/Random.h"
#include "gamesys/SaveGame.h"
#include "GlassSheet.h"

// Ordinary 6 mm window glass, in map units (one inch) and seconds. Only the ratio of stiffness to weight matters.
static const double	GLASS_STIFFNESS		= 2.1e8;	// E t^2 / ( 12 ( 1 - v^2 ) density )
static const double	GLASS_POISSON		= 0.22;
static const float	GLASS_MAX_BEND		= 0.0054f;	// curvature at which an average spot cracks
static const float	GLASS_TIP_STRENGTH	= 0.28f;	// a crack that has started runs on more easily than a new one starts
static const float	GLASS_EDGE_STRENGTH	= 1.4f;		// starting at the ground rim
static const double	FRAME_GRIP			= 4.0e7;	// spring that holds the rim, per unit of its length
static const double	FRAME_CLAMP			= 6.0e7;	// and how much it resists tilting: this leaves jagged glass in the frame

static const int	MAX_SHEET_VERTS		= 420;
static const int	MAX_CRACK_STEPS		= 44;
static const int	MAX_CRACKS_PER_STEP	= 14;
static const float	HIT_EDGE_SIZE		= 2.2f;		// triangles right at the hit
static const float	HIT_EDGE_GROWTH		= 0.24f;	// and how much larger they get per unit of distance

/*
====================
Cross2
====================
*/
static ID_INLINE float Cross2( const idVec2 &a, const idVec2 &b ) {
	return a.x * b.y - a.y * b.x;
}

/*
====================
FindRoot

	Union-find with path halving
====================
*/
static ID_INLINE int FindRoot( idList<int> &parent, int i ) {
	while ( parent[i] != i ) {
		parent[i] = parent[ parent[i] ];
		i = parent[i];
	}
	return i;
}

/*
====================
JoinRoots

	The lower number wins, so that the result doesn't depend on the order
====================
*/
static ID_INLINE void JoinRoots( idList<int> &parent, const int a, const int b ) {
	const int ra = FindRoot( parent, a );
	const int rb = FindRoot( parent, b );
	if ( ra < rb ) {
		parent[rb] = ra;
	} else {
		parent[ra] = rb;
	}
}

/*
====================
idGlassSheet::idGlassSheet
====================
*/
idGlassSheet::idGlassSheet( void ) {
	maxEdge = 16.0f;
	cracking = false;
	hitPoint.Zero();
	hitRadius = 1.0f;
	hitImpulse = 0.0f;
	hitDuration = 0.01f;
	numSteps = 0;
	numCracks = 0;
	numUnknowns = 0;
	stPerX.Zero();
	stPerY.Zero();
}

/*
====================
idGlassSheet::TriArea
====================
*/
float idGlassSheet::TriArea( const int tri ) const {
	const glassTri_t &t = tris[tri];
	const idVec2 &a = verts[t.v[0]].xy;
	return 0.5f * Cross2( verts[t.v[1]].xy - a, verts[t.v[2]].xy - a );
}

/*
====================
idGlassSheet::TotalArea
====================
*/
float idGlassSheet::TotalArea( void ) const {
	float area = 0.0f;
	for ( int i = 0; i < tris.Num(); i++ ) {
		area += TriArea( i );
	}
	return area;
}

/*
====================
idGlassSheet::Init
====================
*/
bool idGlassSheet::Init( const idList<glassVert_t> &paneVerts, const idList<int> &indexes, const int seed ) {
	verts = paneVerts;
	tris.Clear();
	pieces.Clear();
	random.SetSeed( seed );
	numCracks = 0;
	cracking = false;

	for ( int i = 0; i < verts.Num(); i++ ) {
		verts[i].strength = 0.75f + 0.5f * random.RandomFloat();
	}

	float area = 0.0f;
	float largest = 0.0f;
	for ( int i = 0; i + 2 < indexes.Num(); i += 3 ) {
		glassTri_t t;
		memset( &t, 0, sizeof( t ) );
		for ( int k = 0; k < 3; k++ ) {
			t.v[k] = indexes[i + k];
			t.n[k] = -1;
		}
		const int index = tris.Append( t );
		float a = TriArea( index );
		if ( a < 0.0f ) {
			idSwap( tris[index].v[1], tris[index].v[2] );
			a = -a;
		}
		if ( a < 0.01f ) {
			tris.SetNum( index, false );
			continue;
		}
		area += a;
		if ( a > largest ) {
			// solve st = st0 + x * stPerX + y * stPerY on the largest triangle
			largest = a;
			const glassVert_t &v0 = verts[tris[index].v[0]], &v1 = verts[tris[index].v[1]], &v2 = verts[tris[index].v[2]];
			const idVec2 d1 = v1.xy - v0.xy, d2 = v2.xy - v0.xy;
			const idVec2 s1 = v1.st - v0.st, s2 = v2.st - v0.st;
			const float inv = 0.5f / a;
			stPerX = ( s1 * d2.y - s2 * d1.y ) * inv;
			stPerY = ( s2 * d1.x - s1 * d2.x ) * inv;
		}
	}
	if ( tris.Num() == 0 || area < 16.0f ) {
		return false;
	}

	for ( int i = 0; i < tris.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			const int a = tris[i].v[j];
			const int b = tris[i].v[( j + 1 ) % 3];
			for ( int k = 0; k < tris.Num() && tris[i].n[j] < 0; k++ ) {
				for ( int l = 0; k != i && l < 3; l++ ) {
					if ( tris[k].v[l] == b && tris[k].v[( l + 1 ) % 3] == a ) {
						tris[i].n[j] = k;
						break;
					}
				}
			}
			tris[i].held[j] = ( tris[i].n[j] < 0 );
		}
	}

	maxEdge = idMath::ClampFloat( 6.0f, 24.0f, idMath::Sqrt( area ) / 7.0f );
	FindPieces();
	return true;
}

/*
====================
idGlassSheet::FindTri
====================
*/
int idGlassSheet::FindTri( const idVec2 &point ) const {
	for ( int i = 0; i < tris.Num(); i++ ) {
		if ( tris[i].gone ) {
			continue;
		}
		int j;
		for ( j = 0; j < 3; j++ ) {
			const idVec2 &a = verts[tris[i].v[j]].xy;
			const idVec2 &b = verts[tris[i].v[( j + 1 ) % 3]].xy;
			if ( Cross2( b - a, point - a ) < -0.001f ) {
				break;
			}
		}
		if ( j == 3 ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idGlassSheet::Relink

	Whoever lies next to 'tri' and thinks that its neighbour is 'from' now has 'to' there
====================
*/
void idGlassSheet::Relink( const int tri, const int from, const int to ) {
	if ( tri < 0 ) {
		return;
	}
	for ( int i = 0; i < 3; i++ ) {
		if ( tris[tri].n[i] == from ) {
			tris[tri].n[i] = to;
			return;
		}
	}
}

/*
====================
SetTriEdge

	Copies what is known about one edge of a triangle to another triangle's edge
====================
*/
static void SetTriEdge( idGlassSheet::glassTri_t &to, const int toEdge, const idGlassSheet::glassTri_t &from, const int fromEdge ) {
	to.n[toEdge] = from.n[fromEdge];
	to.cracked[toEdge] = from.cracked[fromEdge];
	to.held[toEdge] = from.held[fromEdge];
}

/*
====================
SetInnerEdge
====================
*/
static void SetInnerEdge( idGlassSheet::glassTri_t &to, const int toEdge, const int neighbour ) {
	to.n[toEdge] = neighbour;
	to.cracked[toEdge] = false;
	to.held[toEdge] = false;
}

/*
====================
idGlassSheet::Legalize_r

	Lawson's edge flips: turns the edge around if that makes the two triangles rounder. Cracks and the rim stay where they are
====================
*/
void idGlassSheet::Legalize_r( const int tri, const int edge, const int depth ) {
	const int other = tris[tri].n[edge];
	if ( other < 0 || tris[tri].cracked[edge] || depth > 24 ) {
		return;
	}
	const glassTri_t t = tris[tri];
	const glassTri_t o = tris[other];
	int k;
	for ( k = 0; k < 3; k++ ) {
		if ( o.n[k] == tri && o.v[k] == t.v[( edge + 1 ) % 3] ) {
			break;
		}
	}
	if ( k == 3 ) {
		return;
	}

	// a b is the shared edge, c and d the corners across from it
	const int a = t.v[edge], b = t.v[( edge + 1 ) % 3], c = t.v[( edge + 2 ) % 3], d = o.v[( k + 2 ) % 3];
	const idVec2 pa = verts[a].xy - verts[d].xy, pb = verts[b].xy - verts[d].xy, pc = verts[c].xy - verts[d].xy;
	const double inCircle = (double)pa.LengthSqr() * Cross2( pb, pc ) - (double)pb.LengthSqr() * Cross2( pa, pc ) + (double)pc.LengthSqr() * Cross2( pa, pb );
	if ( inCircle <= 0.01 ) {
		return;
	}
	// both new triangles need a proper area
	if ( Cross2( verts[d].xy - verts[c].xy, verts[b].xy - verts[c].xy ) < 0.01f || Cross2( verts[a].xy - verts[c].xy, verts[d].xy - verts[c].xy ) < 0.01f ) {
		return;
	}

	// c a d and d b c
	glassTri_t &n0 = tris[tri];
	glassTri_t &n1 = tris[other];
	n0.v[0] = c; n0.v[1] = a; n0.v[2] = d;
	SetTriEdge( n0, 0, t, ( edge + 2 ) % 3 );
	SetTriEdge( n0, 1, o, ( k + 1 ) % 3 );
	SetInnerEdge( n0, 2, other );
	n1.v[0] = d; n1.v[1] = b; n1.v[2] = c;
	SetTriEdge( n1, 0, o, ( k + 2 ) % 3 );
	SetTriEdge( n1, 1, t, ( edge + 1 ) % 3 );
	SetInnerEdge( n1, 2, tri );
	Relink( n0.n[1], other, tri );
	Relink( n1.n[1], tri, other );

	Legalize_r( tri, 1, depth + 1 );
	Legalize_r( other, 0, depth + 1 );
}

/*
====================
idGlassSheet::SplitEdge
====================
*/
void idGlassSheet::SplitEdge( const int tri, const int edge, const idVec2 &point ) {
	const glassTri_t t = tris[tri];
	const int other = t.n[edge];
	const int a = t.v[edge], b = t.v[( edge + 1 ) % 3], c = t.v[( edge + 2 ) % 3];

	glassVert_t nv;
	const float len = ( verts[b].xy - verts[a].xy ).Length();
	const float f = idMath::ClampFloat( 0.0f, 1.0f, ( point - verts[a].xy ).Length() / Max( len, 0.001f ) );
	nv.xy = verts[a].xy + f * ( verts[b].xy - verts[a].xy );
	nv.st = verts[a].st + f * ( verts[b].st - verts[a].st );
	nv.strength = 0.6f + 0.8f * random.RandomFloat();
	const int p = verts.Append( nv );

	// a p c stays 'tri', p b c is new
	const int t1 = tris.Append( t );
	tris[tri].v[0] = a; tris[tri].v[1] = p; tris[tri].v[2] = c;
	SetTriEdge( tris[tri], 0, t, edge );
	SetInnerEdge( tris[tri], 1, t1 );
	SetTriEdge( tris[tri], 2, t, ( edge + 2 ) % 3 );
	tris[t1].v[0] = p; tris[t1].v[1] = b; tris[t1].v[2] = c;
	SetTriEdge( tris[t1], 0, t, edge );
	SetTriEdge( tris[t1], 1, t, ( edge + 1 ) % 3 );
	SetInnerEdge( tris[t1], 2, tri );
	Relink( tris[t1].n[1], tri, t1 );

	int t2 = -1;
	if ( other >= 0 ) {
		const glassTri_t o = tris[other];
		int k;
		for ( k = 0; k < 2; k++ ) {
			if ( o.n[k] == tri && o.v[k] == b ) {
				break;
			}
		}
		const int d = o.v[( k + 2 ) % 3];
		// b p d stays 'other', p a d is new
		t2 = tris.Append( o );
		tris[other].v[0] = b; tris[other].v[1] = p; tris[other].v[2] = d;
		SetTriEdge( tris[other], 0, o, k );
		SetInnerEdge( tris[other], 1, t2 );
		SetTriEdge( tris[other], 2, o, ( k + 2 ) % 3 );
		tris[t2].v[0] = p; tris[t2].v[1] = a; tris[t2].v[2] = d;
		SetTriEdge( tris[t2], 0, o, k );
		SetTriEdge( tris[t2], 1, o, ( k + 1 ) % 3 );
		SetInnerEdge( tris[t2], 2, other );
		Relink( tris[t2].n[1], other, t2 );
		tris[other].n[0] = t1;
		tris[t1].n[0] = other;
		tris[t2].n[0] = tri;
		tris[tri].n[0] = t2;
	}

	Legalize_r( tri, 2, 0 );
	Legalize_r( t1, 1, 0 );
	if ( t2 >= 0 ) {
		Legalize_r( other, 2, 0 );
		Legalize_r( t2, 1, 0 );
	}
}

/*
====================
idGlassSheet::InsertVert

	False if that would be too close to what is there already
====================
*/
bool idGlassSheet::InsertVert( const idVec2 &point, const float minDist ) {
	if ( verts.Num() >= MAX_SHEET_VERTS ) {
		return false;
	}
	const int tri = FindTri( point );
	if ( tri < 0 ) {
		return false;
	}
	const float minDistSqr = minDist * minDist;
	for ( int i = 0; i < verts.Num(); i++ ) {
		if ( ( verts[i].xy - point ).LengthSqr() < minDistSqr ) {
			return false;
		}
	}

	const glassTri_t t = tris[tri];
	const float area = 2.0f * TriArea( tri );
	float bary[3];
	int nearEdge = -1;
	for ( int i = 0; i < 3; i++ ) {
		const idVec2 &a = verts[t.v[i]].xy;
		const idVec2 dir = verts[t.v[( i + 1 ) % 3]].xy - a;
		const float cross = Cross2( dir, point - a );
		bary[( i + 2 ) % 3] = cross / area;
		if ( cross < 0.3f * minDist * dir.Length() ) {
			nearEdge = i;
		}
	}
	if ( nearEdge >= 0 ) {
		const idVec2 &a = verts[t.v[nearEdge]].xy;
		idVec2 dir = verts[t.v[( nearEdge + 1 ) % 3]].xy - a;
		const float len = dir.Normalize();
		const float along = ( point - a ) * dir;
		if ( along < 0.4f * minDist || along > len - 0.4f * minDist ) {
			return false;
		}
		SplitEdge( tri, nearEdge, a + dir * along );
		return true;
	}

	glassVert_t nv;
	nv.xy = point;
	nv.st = verts[t.v[0]].st * bary[0] + verts[t.v[1]].st * bary[1] + verts[t.v[2]].st * bary[2];
	nv.strength = 0.6f + 0.8f * random.RandomFloat();
	const int p = verts.Append( nv );
	const int t1 = tris.Append( t );
	const int t2 = tris.Append( t );
	const int id[3] = { tri, t1, t2 };
	for ( int i = 0; i < 3; i++ ) {
		glassTri_t &n = tris[id[i]];
		n.v[0] = t.v[i];
		n.v[1] = t.v[( i + 1 ) % 3];
		n.v[2] = p;
		SetTriEdge( n, 0, t, i );
		SetInnerEdge( n, 1, id[( i + 1 ) % 3] );
		SetInnerEdge( n, 2, id[( i + 2 ) % 3] );
		Relink( n.n[0], tri, id[i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		Legalize_r( id[i], 0, 0 );
	}
	return true;
}

/*
====================
idGlassSheet::EdgeSizeAt
====================
*/
float idGlassSheet::EdgeSizeAt( const idVec2 &point ) const {
	return Min( maxEdge, HIT_EDGE_SIZE + HIT_EDGE_GROWTH * ( point - hitPoint ).Length() );
}

/*
====================
idGlassSheet::Refine

	Small triangles at the hit, large ones far away: that is where the detail is, in the bending and in the pieces
====================
*/
void idGlassSheet::Refine( void ) {
	idBounds b;
	b.Clear();
	for ( int i = 0; i < verts.Num(); i++ ) {
		b.AddPoint( idVec3( verts[i].xy.x, verts[i].xy.y, 0.0f ) );
	}

	// the rim first, or slivers stay along it
	for ( int pass = 0; pass < 6; pass++ ) {
		const int numTris = tris.Num();
		for ( int i = 0; i < numTris && verts.Num() < MAX_SHEET_VERTS; i++ ) {
			for ( int j = 0; j < 3 && !tris[i].gone; j++ ) {
				if ( tris[i].n[j] >= 0 && !tris[i].cracked[j] ) {
					continue;
				}
				const idVec2 &p0 = verts[tris[i].v[j]].xy;
				const idVec2 &p1 = verts[tris[i].v[( j + 1 ) % 3]].xy;
				const idVec2 mid = p0 + ( 0.4f + 0.2f * random.RandomFloat() ) * ( p1 - p0 );
				if ( ( p1 - p0 ).Length() > 1.5f * EdgeSizeAt( mid ) ) {
					SplitEdge( i, j, mid );
					break;
				}
			}
		}
	}

	// rings around the hit, each turned at random and none of its points quite in place
	InsertVert( hitPoint, 0.3f * HIT_EDGE_SIZE );
	const float maxRadius = ( b[1] - b[0] ).Length();
	float radius = 0.0f;
	while ( radius < maxRadius && verts.Num() < MAX_SHEET_VERTS ) {
		const float size = Min( maxEdge, HIT_EDGE_SIZE + HIT_EDGE_GROWTH * radius );
		radius += 0.87f * size;
		const int count = Max( 5, idMath::Ftoi( idMath::TWO_PI * radius / size ) );
		const float start = random.RandomFloat();
		for ( int i = 0; i < count; i++ ) {
			const float angle = idMath::TWO_PI * ( i + start + 0.3f * random.CRandomFloat() ) / count;
			const float dist = radius + 0.25f * size * random.CRandomFloat();
			const idVec2 p( hitPoint.x + dist * idMath::Cos( angle ), hitPoint.y + dist * idMath::Sin( angle ) );
			if ( p.x > b[0].x && p.x < b[1].x && p.y > b[0].y && p.y < b[1].y ) {
				InsertVert( p, 0.62f * size );
			}
		}
	}
}

/*
====================
idGlassSheet::SetCracked
====================
*/
void idGlassSheet::SetCracked( const int tri, const int edge ) {
	const int other = tris[tri].n[edge];
	if ( other < 0 || tris[tri].cracked[edge] ) {
		return;
	}
	tris[tri].cracked[edge] = true;
	for ( int i = 0; i < 3; i++ ) {
		if ( tris[other].n[i] == tri && tris[other].v[i] == tris[tri].v[( edge + 1 ) % 3] ) {
			tris[other].cracked[i] = true;
		}
	}
	numCracks++;
}

/*
====================
idGlassSheet::Punch

	Right under a bullet the glass is ground to grains, and cracks start from there
====================
*/
void idGlassSheet::Punch( void ) {
	const float radiusSqr = Square( hitRadius );
	idList<int> ground;		// vertexes of the grains
	for ( int i = 0; i < tris.Num(); i++ ) {
		if ( tris[i].gone ) {
			continue;
		}
		const idVec2 center = ( verts[tris[i].v[0]].xy + verts[tris[i].v[1]].xy + verts[tris[i].v[2]].xy ) * ( 1.0f / 3.0f );
		if ( ( center - hitPoint ).LengthSqr() < radiusSqr ) {
			for ( int j = 0; j < 3; j++ ) {
				SetCracked( i, j );
				ground.AddUnique( tris[i].v[j] );
			}
		}
	}

	// the shock leaves short cracks all around, and the ones that point the right way run on
	const int count = ( ground.Num() > 0 ) ? 6 + random.RandomInt( 4 ) : 0;
	const float start = random.RandomFloat() * idMath::TWO_PI;
	for ( int i = 0; i < count; i++ ) {
		const float angle = start + idMath::TWO_PI * ( i + 0.4f * random.CRandomFloat() ) / count;
		const idVec2 dir( idMath::Cos( angle ), idMath::Sin( angle ) );
		int vert = ground[0];
		for ( int j = 1; j < ground.Num(); j++ ) {
			if ( ( verts[ground[j]].xy - verts[vert].xy ) * dir > 0.0f ) {
				vert = ground[j];
			}
		}
		for ( int length = 1 + random.RandomInt( 3 ); length > 0 && vert >= 0; length-- ) {
			FindClasses();
			int next = -1;
			for ( int j = 0; j < tris.Num() * 3 && next < 0; j++ ) {
				// every corner that the cracks have cut off from the others at this vertex is a class of its own
				if ( tris[j / 3].v[j % 3] == vert && cornerClass[j] == j && !tris[j / 3].gone ) {
					next = CrackFrom( j, dir, true );
				}
			}
			vert = next;
		}
	}
}

/*
====================
idGlassSheet::Hit
====================
*/
void idGlassSheet::Hit( const idVec2 &point, const float radius, const float impulse, const float duration, const bool through ) {
	hitPoint = point;
	hitRadius = Max( radius, 0.5f );
	hitImpulse = impulse;
	hitDuration = Max( duration, 0.0002f );
	numSteps = 0;
	cracking = true;
	Refine();
	if ( through ) {
		Punch();
	}
}

/*
====================
idGlassSheet::FindClasses

	Every triangle starts with corners of its own. They are the same corner as their neighbour's as long as the
	edge between them is whole, so a crack comes apart by itself and a dead end of a crack stays together.
====================
*/
void idGlassSheet::FindClasses( void ) {
	const int numCorners = tris.Num() * 3;
	cornerClass.SetNum( numCorners, false );
	for ( int i = 0; i < numCorners; i++ ) {
		cornerClass[i] = i;
	}
	for ( int i = 0; i < tris.Num(); i++ ) {
		const glassTri_t &t = tris[i];
		for ( int j = 0; j < 3; j++ ) {
			const int other = t.n[j];
			if ( t.gone || other < i || t.cracked[j] || tris[other].gone ) {
				continue;
			}
			for ( int k = 0; k < 3; k++ ) {
				if ( tris[other].v[k] == t.v[j] ) {
					JoinRoots( cornerClass, i * 3 + j, other * 3 + k );
				} else if ( tris[other].v[k] == t.v[( j + 1 ) % 3] ) {
					JoinRoots( cornerClass, i * 3 + ( j + 1 ) % 3, other * 3 + k );
				}
			}
		}
	}
	for ( int i = 0; i < numCorners; i++ ) {
		cornerClass[i] = FindRoot( cornerClass, i );
	}
}

typedef struct sheetUnknown_s {
	float				key;
	int					slot;		// corner or edge that owns it
	bool				isEdge;
} sheetUnknown_t;

/*
====================
SortUnknowns
====================
*/
static int SortUnknowns( const void *a, const void *b ) {
	const sheetUnknown_t *ua = static_cast<const sheetUnknown_t *>( a );
	const sheetUnknown_t *ub = static_cast<const sheetUnknown_t *>( b );
	if ( ua->key != ub->key ) {
		return ( ua->key < ub->key ) ? -1 : 1;
	}
	if ( ua->isEdge != ub->isEdge ) {
		return ua->isEdge ? 1 : -1;
	}
	return ua->slot - ub->slot;
}

/*
====================
idGlassSheet::FactorAndSolve

	Cholesky on a matrix that is stored from the first number of each row to its diagonal. The unknowns are sorted
	along the pane, so the rows stay short.
====================
*/
bool idGlassSheet::FactorAndSolve( idList<double> &rhs ) {
	const int n = rowStart.Num();
	double *m = matrix.Ptr();
	double *x = rhs.Ptr();

	for ( int i = 0; i < n; i++ ) {
		double *ri = m + rowStart[i] - rowFirst[i];
		for ( int j = rowFirst[i]; j <= i; j++ ) {
			const double *rj = m + rowStart[j] - rowFirst[j];
			const int first = Max( rowFirst[i], rowFirst[j] );
			double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
			int k = first;
			for ( ; k + 4 <= j; k += 4 ) {
				s0 += ri[k + 0] * rj[k + 0];
				s1 += ri[k + 1] * rj[k + 1];
				s2 += ri[k + 2] * rj[k + 2];
				s3 += ri[k + 3] * rj[k + 3];
			}
			for ( ; k < j; k++ ) {
				s0 += ri[k] * rj[k];
			}
			const double s = ri[j] - ( s0 + s1 + s2 + s3 );
			if ( j < i ) {
				ri[j] = s / rj[j];
			} else {
				if ( !( s > 0.0 ) ) {
					return false;
				}
				ri[i] = sqrt( s );
			}
		}
	}
	for ( int i = 0; i < n; i++ ) {
		const double *ri = m + rowStart[i] - rowFirst[i];
		double s = x[i];
		for ( int k = rowFirst[i]; k < i; k++ ) {
			s -= ri[k] * x[k];
		}
		x[i] = s / ri[i];
	}
	for ( int i = n - 1; i >= 0; i-- ) {
		const double *ri = m + rowStart[i] - rowFirst[i];
		x[i] /= ri[i];
		for ( int k = rowFirst[i]; k < i; k++ ) {
			x[k] -= ri[k] * x[i];
		}
	}
	return true;
}

/*
====================
BendRow

	How the six unknowns of a triangle bend it: xx, yy and twice xy. The height of a corner counts through the two
	edges it ends, see the divergence theorem. Order: three corners, three edges
====================
*/
static void BendRow( const idVec2 p[3], const float sign[3], const double area, double b[3][6] ) {
	memset( b, 0, sizeof( double ) * 18 );
	for ( int e = 0; e < 3; e++ ) {
		const idVec2 d = p[( e + 1 ) % 3] - p[e];
		const double len = d.Length();
		const double tx = d.x / len, ty = d.y / len;
		const double nx = ty, ny = -tx;
		const double inv = 1.0 / area;
		const double slope[3] = { len * nx * nx * inv, len * ny * ny * inv, 2.0 * len * nx * ny * inv };
		const double rise[3] = { tx * nx * inv, ty * ny * inv, ( tx * ny + ty * nx ) * inv };
		for ( int r = 0; r < 3; r++ ) {
			b[r][3 + e] += slope[r] * sign[e];
			b[r][( e + 1 ) % 3] += rise[r];
			b[r][e] -= rise[r];
		}
	}
}

/*
====================
idGlassSheet::Solve

	One step of the pane's motion with implicit integration: ( mass / dt^2 + stiffness ) * height = push / dt.
	The mass term keeps a short hit local, and pieces that have come off from flying away to infinity.
====================
*/
void idGlassSheet::Solve( void ) {
	FindClasses();

	// number the unknowns along the longer side
	idBounds b;
	b.Clear();
	for ( int i = 0; i < verts.Num(); i++ ) {
		b.AddPoint( idVec3( verts[i].xy.x, verts[i].xy.y, 0.0f ) );
	}
	const int axis = ( b[1].x - b[0].x >= b[1].y - b[0].y ) ? 0 : 1;

	idList<sheetUnknown_t> order;
	order.SetGranularity( 512 );
	cornerUnknown.SetNum( tris.Num() * 3, false );
	edgeUnknown.SetNum( tris.Num() * 3, false );
	for ( int i = 0; i < tris.Num(); i++ ) {
		const glassTri_t &t = tris[i];
		for ( int j = 0; j < 3 && !t.gone; j++ ) {
			sheetUnknown_t u;
			u.slot = i * 3 + j;
			if ( cornerClass[u.slot] == u.slot ) {
				u.key = verts[t.v[j]].xy[axis];
				u.isEdge = false;
				order.Append( u );
			}
			if ( t.n[j] < i || t.cracked[j] || tris[t.n[j]].gone ) {
				u.key = 0.5f * ( verts[t.v[j]].xy[axis] + verts[t.v[( j + 1 ) % 3]].xy[axis] );
				u.isEdge = true;
				order.Append( u );
			}
		}
	}
	const int n = numUnknowns = order.Num();
	if ( n == 0 ) {
		height.Clear();
		return;
	}
	qsort( order.Ptr(), n, sizeof( sheetUnknown_t ), SortUnknowns );
	for ( int i = 0; i < n; i++ ) {
		if ( order[i].isEdge ) {
			edgeUnknown[order[i].slot] = i;
		} else {
			cornerUnknown[order[i].slot] = i;
		}
	}
	for ( int i = 0; i < tris.Num(); i++ ) {
		const glassTri_t &t = tris[i];
		for ( int j = 0; j < 3 && !t.gone; j++ ) {
			cornerUnknown[i * 3 + j] = cornerUnknown[cornerClass[i * 3 + j]];
			const int other = t.n[j];
			if ( other > i && !t.cracked[j] && !tris[other].gone ) {
				for ( int k = 0; k < 3; k++ ) {
					if ( tris[other].n[k] == i && tris[other].v[k] == t.v[( j + 1 ) % 3] ) {
						edgeUnknown[i * 3 + j] = edgeUnknown[other * 3 + k];
					}
				}
			}
		}
	}

	// how far each row reaches back
	rowStart.SetNum( n, false );
	rowFirst.SetNum( n, false );
	for ( int i = 0; i < n; i++ ) {
		rowFirst[i] = i;
	}
	for ( int i = 0; i < tris.Num(); i++ ) {
		if ( tris[i].gone ) {
			continue;
		}
		int lowest = n;
		for ( int j = 0; j < 3; j++ ) {
			lowest = Min( lowest, Min( cornerUnknown[i * 3 + j], edgeUnknown[i * 3 + j] ) );
		}
		for ( int j = 0; j < 3; j++ ) {
			const int c = cornerUnknown[i * 3 + j];
			const int e = edgeUnknown[i * 3 + j];
			rowFirst[c] = Min( rowFirst[c], lowest );
			rowFirst[e] = Min( rowFirst[e], lowest );
		}
	}
	int size = 0;
	for ( int i = 0; i < n; i++ ) {
		rowStart[i] = size;
		size += i - rowFirst[i] + 1;
	}
	matrix.SetNum( size, false );
	memset( matrix.Ptr(), 0, size * sizeof( double ) );
	height.SetNum( n, false );
	memset( height.Ptr(), 0, n * sizeof( double ) );

	const double invDtSqr = 1.0 / ( (double)hitDuration * hitDuration );
	const double radiusSqr = Square( Max( hitRadius, 1.0f ) );
	double pushSum = 0.0;

	for ( int i = 0; i < tris.Num(); i++ ) {
		const glassTri_t &t = tris[i];
		if ( t.gone ) {
			continue;
		}
		const idVec2 p[3] = { verts[t.v[0]].xy, verts[t.v[1]].xy, verts[t.v[2]].xy };
		const double area = Max( TriArea( i ), 0.001f );
		float sign[3];
		int u[6];
		for ( int j = 0; j < 3; j++ ) {
			sign[j] = ( t.v[j] < t.v[( j + 1 ) % 3] ) ? 1.0f : -1.0f;
			u[j] = cornerUnknown[i * 3 + j];
			u[3 + j] = edgeUnknown[i * 3 + j];
		}
		double bend[3][6];
		BendRow( p, sign, area, bend );
		for ( int r = 0; r < 6; r++ ) {
			const double sxx = GLASS_STIFFNESS * area * ( bend[0][r] + GLASS_POISSON * bend[1][r] );
			const double syy = GLASS_STIFFNESS * area * ( bend[1][r] + GLASS_POISSON * bend[0][r] );
			const double sxy = GLASS_STIFFNESS * area * 0.5 * ( 1.0 - GLASS_POISSON ) * bend[2][r];
			for ( int c = 0; c < 6; c++ ) {
				if ( u[c] <= u[r] ) {
					matrix[rowStart[u[r]] + u[c] - rowFirst[u[r]]] += sxx * bend[0][c] + syy * bend[1][c] + sxy * bend[2][c];
				}
			}
		}

		for ( int j = 0; j < 3; j++ ) {
			// a third of the weight at each corner, and a little turning weight at the edges
			matrix[rowStart[u[j]] + u[j] - rowFirst[u[j]]] += area / 3.0 * invDtSqr;
			matrix[rowStart[u[3 + j]] + u[3 + j] - rowFirst[u[3 + j]]] += area * area * 0.02 * invDtSqr;

			// the push, soft towards the outside
			const double share = area / 3.0 * exp( -( p[j] - hitPoint ).LengthSqr() / radiusSqr );
			height[u[j]] += share;
			pushSum += share;

			if ( t.n[j] < 0 && t.held[j] ) {
				const double len = ( p[( j + 1 ) % 3] - p[j] ).Length();
				const int c0 = u[j];
				const int c1 = u[( j + 1 ) % 3];
				matrix[rowStart[c0] + c0 - rowFirst[c0]] += 0.5 * len * FRAME_GRIP;
				matrix[rowStart[c1] + c1 - rowFirst[c1]] += 0.5 * len * FRAME_GRIP;
				matrix[rowStart[u[3 + j]] + u[3 + j] - rowFirst[u[3 + j]]] += len * FRAME_CLAMP;
			}
		}
	}

	const double scale = hitImpulse / hitDuration / Max( pushSum, 0.01 );
	for ( int i = 0; i < n; i++ ) {
		height[i] *= scale;
	}
	if ( !FactorAndSolve( height ) ) {
		memset( height.Ptr(), 0, n * sizeof( double ) );
	}
}

/*
====================
idGlassSheet::CrackFrom

	Lets a crack run one edge further from a corner, as close to 'dir' as the triangles allow. The next corner is moved
	onto the line if it is free to, so that cracks run straight and not along the triangles.
	Returns the vertex it ends at, -1 if there is no way
====================
*/
int idGlassSheet::CrackFrom( const int corner, const idVec2 &dir, const bool snap ) {
	const int vert = tris[corner / 3].v[corner % 3];
	const int group = cornerClass[corner];
	const idVec2 origin = verts[vert].xy;

	int bestTri = -1, bestEdge = -1, bestVert = -1;
	float bestDot = 0.78f;		// 39 degrees
	for ( int i = 0; i < tris.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			if ( cornerClass[i * 3 + j] != group || tris[i].gone ) {
				continue;
			}
			// the edge that leaves the corner and the one that comes in
			for ( int k = 0; k < 2; k++ ) {
				const int edge = ( k == 0 ) ? j : ( j + 2 ) % 3;
				if ( tris[i].n[edge] < 0 || tris[i].cracked[edge] || tris[tris[i].n[edge]].gone ) {
					continue;
				}
				const int to = tris[i].v[( k == 0 ) ? ( j + 1 ) % 3 : ( j + 2 ) % 3];
				idVec2 d = verts[to].xy - origin;
				d.Normalize();
				if ( d * dir > bestDot ) {
					bestDot = d * dir;
					bestTri = i;
					bestEdge = edge;
					bestVert = to;
				}
			}
		}
	}
	if ( bestTri < 0 ) {
		return -1;
	}

	if ( snap && bestDot < 0.9995f ) {
		// free = no crack and no rim at that vertex
		const idVec2 old = verts[bestVert].xy;
		const idVec2 target = origin + dir * ( ( old - origin ) * dir );
		bool free = true;
		for ( int i = 0; i < tris.Num() && free; i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				if ( tris[i].gone || tris[i].v[j] != bestVert ) {
					continue;
				}
				const int in = ( j + 2 ) % 3;
				if ( tris[i].n[j] < 0 || tris[i].n[in] < 0 || tris[i].cracked[j] || tris[i].cracked[in] ) {
					free = false;
				}
			}
		}
		for ( float f = 1.0f; free && f > 0.3f; f -= 0.35f ) {
			verts[bestVert].xy = old + f * ( target - old );
			bool good = true;
			for ( int i = 0; i < tris.Num() && good; i++ ) {
				if ( tris[i].gone || ( tris[i].v[0] != bestVert && tris[i].v[1] != bestVert && tris[i].v[2] != bestVert ) ) {
					continue;
				}
				float longest = 0.0f;
				for ( int j = 0; j < 3; j++ ) {
					longest = Max( longest, ( verts[tris[i].v[( j + 1 ) % 3]].xy - verts[tris[i].v[j]].xy ).LengthSqr() );
				}
				good = ( TriArea( i ) > 0.1f * longest );
			}
			if ( good ) {
				// the picture on the glass stays where it was
				verts[bestVert].st += ( verts[bestVert].xy - old ).x * stPerX + ( verts[bestVert].xy - old ).y * stPerY;
				break;
			}
			verts[bestVert].xy = old;
		}
	}

	SetCracked( bestTri, bestEdge );
	return bestVert;
}

typedef struct crackSpot_s {
	float				load;		// 1 = this is where it breaks
	int					corner;
	idVec2				dir;		// across the pull
	bool				even;		// pulled the same in every direction
	idVec2				from;		// a crack ends here and came this way
	int					numCracked;
	bool				rim;
} crackSpot_t;

/*
====================
SortSpots
====================
*/
static int SortSpots( const void *a, const void *b ) {
	const crackSpot_t *sa = static_cast<const crackSpot_t *>( a );
	const crackSpot_t *sb = static_cast<const crackSpot_t *>( b );
	if ( sa->load != sb->load ) {
		return ( sa->load > sb->load ) ? -1 : 1;
	}
	return sa->corner - sb->corner;
}

/*
====================
idGlassSheet::Crack
====================
*/
bool idGlassSheet::Crack( void ) {
	if ( !cracking ) {
		return false;
	}
	Solve();
	if ( numUnknowns == 0 || ++numSteps > MAX_CRACK_STEPS ) {
		cracking = false;
		return false;
	}

	// average the pull of the triangles around each corner
	const int numCorners = tris.Num() * 3;
	idList<idVec4> pull;		// xx, yy, xy, area
	idList<crackSpot_t> info;
	pull.SetNum( numCorners );
	info.SetNum( numCorners );
	for ( int i = 0; i < numCorners; i++ ) {
		pull[i].Zero();
		memset( &info[i], 0, sizeof( crackSpot_t ) );
	}
	for ( int i = 0; i < tris.Num(); i++ ) {
		const glassTri_t &t = tris[i];
		if ( t.gone ) {
			continue;
		}
		const idVec2 p[3] = { verts[t.v[0]].xy, verts[t.v[1]].xy, verts[t.v[2]].xy };
		const float area = Max( TriArea( i ), 0.001f );
		float sign[3];
		for ( int j = 0; j < 3; j++ ) {
			sign[j] = ( t.v[j] < t.v[( j + 1 ) % 3] ) ? 1.0f : -1.0f;
		}
		double bend[3][6], h[3] = { 0.0, 0.0, 0.0 };
		BendRow( p, sign, area, bend );
		for ( int r = 0; r < 3; r++ ) {
			for ( int c = 0; c < 3; c++ ) {
				h[r] += bend[r][c] * height[cornerUnknown[i * 3 + c]] + bend[r][3 + c] * height[edgeUnknown[i * 3 + c]];
			}
		}
		const idVec4 m( h[0] + GLASS_POISSON * h[1], h[1] + GLASS_POISSON * h[0], 0.5 * ( 1.0 - GLASS_POISSON ) * h[2], 1.0f );
		for ( int j = 0; j < 3; j++ ) {
			crackSpot_t &s = info[cornerClass[i * 3 + j]];
			pull[cornerClass[i * 3 + j]] += m * area;
			for ( int k = 0; k < 2; k++ ) {
				const int edge = ( k == 0 ) ? j : ( j + 2 ) % 3;
				if ( t.n[edge] < 0 ) {
					s.rim = true;
				} else if ( t.cracked[edge] || tris[t.n[edge]].gone ) {
					// both sides of a dead end belong to one corner and count half each
					s.numCracked++;
					s.from += p[j] - p[( k == 0 ) ? ( j + 1 ) % 3 : ( j + 2 ) % 3];
				}
			}
		}
	}

	idList<crackSpot_t> spots;
	spots.SetGranularity( 64 );
	for ( int i = 0; i < numCorners; i++ ) {
		if ( tris[i / 3].gone || cornerClass[i] != i ) {
			continue;
		}
		const idVec4 m = pull[i] * ( 1.0f / Max( pull[i].w, 0.001f ) );
		// strongest pull, on whichever side of the glass it is
		const float mid = 0.5f * ( m.x + m.y );
		const float half = 0.5f * ( m.x - m.y );
		const float rad = idMath::Sqrt( half * half + m.z * m.z );
		const float strongest = ( mid >= 0.0f ) ? mid + rad : mid - rad;
		const float weakest = ( mid >= 0.0f ) ? mid - rad : mid + rad;
		const float angle = 0.5f * atan2( m.z, half ) + ( ( mid >= 0.0f ) ? idMath::HALF_PI : 0.0f );

		crackSpot_t s = info[i];
		s.corner = i;
		float strength = GLASS_MAX_BEND * verts[tris[i / 3].v[i % 3]].strength;
		if ( s.numCracked == 2 && !s.rim ) {
			strength = GLASS_MAX_BEND * GLASS_TIP_STRENGTH;
		} else if ( s.rim ) {
			strength *= GLASS_EDGE_STRENGTH;
		}
		s.load = idMath::Fabs( strongest ) / strength;
		s.dir.Set( idMath::Cos( angle ), idMath::Sin( angle ) );
		s.even = ( weakest * strongest > 0.0f && idMath::Fabs( weakest ) > 0.75f * idMath::Fabs( strongest ) );
		if ( s.load > 1.0f ) {
			spots.Append( s );
		}
	}
	if ( numSteps == 1 && spots.Num() == 0 ) {
		cracking = false;		// it held
		return false;
	}
	qsort( spots.Ptr(), spots.Num(), sizeof( crackSpot_t ), SortSpots );

	// the most overloaded ones give way first and take the load off what is next to them
	const int before = numCracks;
	idList<idVec2> taken;
	const float weakestTaken = ( spots.Num() > 0 ) ? 0.35f * spots[0].load : 0.0f;
	for ( int i = 0; i < spots.Num() && taken.Num() < MAX_CRACKS_PER_STEP; i++ ) {
		const crackSpot_t &s = spots[i];
		const idVec2 at = verts[tris[s.corner / 3].v[s.corner % 3]].xy;
		if ( s.load < weakestTaken && taken.Num() > 0 ) {
			break;
		}
		int j;
		for ( j = 0; j < taken.Num(); j++ ) {
			if ( ( taken[j] - at ).LengthSqr() < Square( 1.6f * EdgeSizeAt( at ) ) ) {
				break;
			}
		}
		if ( j < taken.Num() ) {
			continue;
		}

		const bool tip = ( s.numCracked == 2 && !s.rim );
		idVec2 dir = s.dir;
		if ( tip ) {
			idVec2 from = s.from;
			from.Normalize();
			if ( dir * from < 0.0f ) {
				dir = -dir;
			}
			// a running crack turns, but not on the spot
			dir = dir + from * 1.2f;
			dir.Normalize();
			dir += 0.06f * idVec2( random.CRandomFloat(), random.CRandomFloat() );
			dir.Normalize();
			if ( CrackFrom( s.corner, dir, true ) >= 0 ) {
				taken.Append( at );
			}
			continue;
		}

		if ( s.even ) {
			// no direction is better than another: a star
			const int count = 3 + random.RandomInt( 3 );
			const float start = random.RandomFloat() * idMath::TWO_PI;
			for ( j = 0; j < count; j++ ) {
				const float angle = start + idMath::TWO_PI * ( j + 0.35f * random.CRandomFloat() ) / count;
				CrackFrom( s.corner, idVec2( idMath::Cos( angle ), idMath::Sin( angle ) ), true );
			}
		} else {
			CrackFrom( s.corner, dir, true );
			CrackFrom( s.corner, -dir, true );
		}
		taken.Append( at );
	}

	if ( numCracks == before ) {
		cracking = false;
		return false;
	}
	return true;
}

/*
====================
idGlassSheet::FindPieces
====================
*/
void idGlassSheet::FindPieces( void ) {
	pieces.Clear();
	for ( int i = 0; i < tris.Num(); i++ ) {
		tris[i].piece = -1;
	}
	const bool solved = ( cornerUnknown.Num() == tris.Num() * 3 && height.Num() > 0 );

	idList<int> queue;
	for ( int i = 0; i < tris.Num(); i++ ) {
		if ( tris[i].gone || tris[i].piece >= 0 ) {
			continue;
		}
		glassPiece_t piece;
		memset( &piece, 0, sizeof( piece ) );
		piece.firstTri = i;
		const int number = pieces.Num();
		tris[i].piece = number;
		queue.SetNum( 0, false );
		queue.Append( i );
		for ( int q = 0; q < queue.Num(); q++ ) {
			const glassTri_t &t = tris[queue[q]];
			const float area = TriArea( queue[q] );
			piece.area += area;
			piece.center += ( verts[t.v[0]].xy + verts[t.v[1]].xy + verts[t.v[2]].xy ) * ( area / 3.0f );
			for ( int j = 0; j < 3; j++ ) {
				const int other = t.n[j];
				if ( other < 0 ) {
					if ( t.held[j] ) {
						piece.heldLength += ( verts[t.v[( j + 1 ) % 3]].xy - verts[t.v[j]].xy ).Length();
					}
				} else if ( !t.cracked[j] && !tris[other].gone && tris[other].piece < 0 ) {
					tris[other].piece = number;
					queue.Append( other );
				}
			}
		}
		piece.numTris = queue.Num();
		piece.center *= 1.0f / Max( piece.area, 0.001f );

		if ( solved ) {
			// the plane that fits the speeds of its corners best
			double w = 0.0, xx = 0.0, yy = 0.0, xy = 0.0, xs = 0.0, ys = 0.0;
			for ( int pass = 0; pass < 2; pass++ ) {
				for ( int q = 0; q < queue.Num(); q++ ) {
					const float area = TriArea( queue[q] ) / 3.0f;
					for ( int j = 0; j < 3; j++ ) {
						const double speed = height[cornerUnknown[queue[q] * 3 + j]] / hitDuration;
						if ( pass == 0 ) {
							w += area * speed;
							continue;
						}
						const idVec2 d = verts[tris[queue[q]].v[j]].xy - piece.center;
						xx += area * d.x * d.x;
						yy += area * d.y * d.y;
						xy += area * d.x * d.y;
						xs += area * d.x * ( speed - piece.speed );
						ys += area * d.y * ( speed - piece.speed );
					}
				}
				if ( pass == 0 ) {
					piece.speed = w / Max( piece.area, 0.001f );
				}
			}
			const double det = xx * yy - xy * xy;
			if ( det > 1e-6 * ( xx + yy ) * ( xx + yy ) ) {
				piece.tilt.Set( ( xs * yy - ys * xy ) / det, ( ys * xx - xs * xy ) / det );
			}
		}
		pieces.Append( piece );
	}
}

/*
====================
idGlassSheet::RemovePiece
====================
*/
void idGlassSheet::RemovePiece( const int piece ) {
	for ( int i = 0; i < tris.Num(); i++ ) {
		if ( tris[i].piece == piece ) {
			tris[i].gone = true;
		}
	}
}

/*
====================
idGlassSheet::Save
====================
*/
void idGlassSheet::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( random.GetSeed() );
	savefile->WriteFloat( maxEdge );
	savefile->WriteVec2( stPerX );
	savefile->WriteVec2( stPerY );
	savefile->WriteBool( cracking );
	savefile->WriteVec2( hitPoint );
	savefile->WriteFloat( hitRadius );
	savefile->WriteFloat( hitImpulse );
	savefile->WriteFloat( hitDuration );
	savefile->WriteInt( numSteps );
	savefile->WriteInt( numCracks );
	savefile->WriteInt( verts.Num() );
	for ( int i = 0; i < verts.Num(); i++ ) {
		savefile->WriteVec2( verts[i].xy );
		savefile->WriteVec2( verts[i].st );
		savefile->WriteFloat( verts[i].strength );
	}
	savefile->WriteInt( tris.Num() );
	for ( int i = 0; i < tris.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			savefile->WriteInt( tris[i].v[j] );
			savefile->WriteInt( tris[i].n[j] );
			savefile->WriteBool( tris[i].cracked[j] );
			savefile->WriteBool( tris[i].held[j] );
		}
		savefile->WriteBool( tris[i].gone );
	}
}

/*
====================
idGlassSheet::Restore
====================
*/
void idGlassSheet::Restore( idRestoreGame *savefile ) {
	int num;

	savefile->ReadInt( num );
	random.SetSeed( num );
	savefile->ReadFloat( maxEdge );
	savefile->ReadVec2( stPerX );
	savefile->ReadVec2( stPerY );
	savefile->ReadBool( cracking );
	savefile->ReadVec2( hitPoint );
	savefile->ReadFloat( hitRadius );
	savefile->ReadFloat( hitImpulse );
	savefile->ReadFloat( hitDuration );
	savefile->ReadInt( numSteps );
	savefile->ReadInt( numCracks );
	savefile->ReadInt( num );
	verts.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		savefile->ReadVec2( verts[i].xy );
		savefile->ReadVec2( verts[i].st );
		savefile->ReadFloat( verts[i].strength );
	}
	savefile->ReadInt( num );
	tris.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			savefile->ReadInt( tris[i].v[j] );
			savefile->ReadInt( tris[i].n[j] );
			savefile->ReadBool( tris[i].cracked[j] );
			savefile->ReadBool( tris[i].held[j] );
		}
		savefile->ReadBool( tris[i].gone );
	}
	FindPieces();
}
