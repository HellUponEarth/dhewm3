/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// the standard headers first: MSVC does not compile them after the engine's
#include <algorithm>
#include <vector>

#include "sys/platform.h"
#include "idlib/math/Random.h"
#include "framework/Session.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"
#include "renderer/WallHoles.h"
#include "renderer/Vulkan/vk_public.h"

static idCVar r_holeMsec( "r_holeMsec", "1.0", CVAR_RENDERER | CVAR_FLOAT, "time per frame for cutting holes into walls, at least one is cut", 0.1f, 100.0f );
static idCVar r_showHoles( "r_showHoles", "0", CVAR_RENDERER | CVAR_BOOL, "print the time that each hole in a wall took" );

namespace {

const int	HOLE_SIDES = 28;			// most corners of the outline
const float	HOLE_SMALL = 5.0f;			// smaller ones have fewer, a wall can have hundreds of them
const int	HOLE_RINGS = 9;				// outlines from the front of the wall to the back
const float	HOLE_FRONT = 6.0f;			// modelled walls stand out of the flat one by up to this much
const float	HOLE_LINING_SIZE = 24.0f;	// units that the picture of the inside covers
const float	HOLE_SLIVER = 1e-4f;		// smaller pieces are dropped
const int	MAX_CUT_VERTS = 60000;		// a surface with more stays as it is, the light code can't take much more
const int	MAX_BEND_TRIS = 3000;		// what is this fine already takes no more dents: one more would hardly show, but cost a hitch
const float	BEND_SMALL = 12.0f;			// a dent smaller than this has half as many squares
const float	HOLE_WELD = 0.005f;			// corners closer together are one

typedef std::vector<idDrawVert> holePoly_t;

// A surface that the hole touches, and the triangles of it that have to be cut, in world space
typedef struct {
	idRenderEntityLocal *		def;
	int							surface;
	const idMaterial *			shader;
	std::vector<int>			tris;
	std::vector<holePoly_t>		polys;
} holeSurface_t;

/*
===============================================================================

	idWallShape

	The part of a wall that changes, a box with dir as its depth.

===============================================================================
*/
class idWallShape {
public:
	idVec3						origin, dir, left, down;
	float						zMin, zMax;			// what is cut, along dir
	float						size;				// half the side of a square around everything
	float						reach;				// from the middle to the farthest point that counts, 0 = like SizeUpTo()

	virtual						~idWallShape( void ) {}

	idVec3						ToLocal( const idVec3 &p ) const { const idVec3 v = p - origin; return idVec3( v * left, v * down, v * dir ); }
	idVec3						ToWorld( const idVec3 &p ) const { return origin + left * p.x + down * p.y + dir * p.z; }

	idBounds					WorldBounds( void ) const;
	bool						Touches( const idVec3 tri[3] ) const;

	// half the side of the box, along left or down, for something that reaches to this depth
	virtual float				SizeUpTo( const int axis, const float z ) const = 0;
	// Adds the pieces of a polygon. Returns false, and adds nothing, if it stays as it is.
	virtual bool				Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const = 0;
	// after everything was cut
	virtual void				Move( idDrawVert &v ) const {}

protected:
	bool						IsSmall( const holePoly_t &poly, const float limit ) const;
	bool						ClipToBox( const holePoly_t &poly, std::vector<holePoly_t> &out, holePoly_t &inside ) const;
};

/*
===============================================================================

	idHoleShape

	A hole: outlines from the front of the wall to the back, and the inside between them.

===============================================================================
*/
class idHoleShape : public idWallShape {
public:
	float						depth;
	bool						through;
	bool						torn;
	int							sides;				// corners of each outline
	float						inner[HOLE_RINGS];	// a circle that lies inside of the outline
	float						frontSize;			// around the outlines of the front half, the back can be much wider
	idVec3						ring[HOLE_RINGS][HOLE_SIDES];	// x, y across, z along dir

	void						Init( const wallHole_t &hole );

	virtual float				SizeUpTo( const int axis, const float z ) const { return z < depth * 0.5f ? frontSize : size; }
	virtual bool				Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const;
	void						SnapRims( const std::vector<holeSurface_t> &surfaces );
	srfTriangles_t *			Lining( int firstRing, int lastRing ) const;
	void						MiddleWinding( idWinding &w ) const;

private:
	void						AddFace( srfTriangles_t *tri, const idVec3 corner[3], const idVec3 &toward ) const;
	void						AddFlaps( srfTriangles_t *tri, int rim ) const;
};

/*
===============================================================================

	idBendShape

	A dent: a grid of moves that is laid over a rectangle of the wall.

===============================================================================
*/
class idBendShape : public idWallShape {
public:
	void						Init( const wallHole_t &hole );

	virtual float				SizeUpTo( const int axis, const float z ) const { return half[axis]; }
	virtual bool				Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const;
	virtual void				Move( idDrawVert &v ) const;
	// across, and into the wall
	idVec3						MoveAt( const float x, const float y, idVec3 &alongX, idVec3 &alongY ) const;

private:
	int							cells;				// along each side
	float						half[2];
	int							turn;
	float						deep;
	float						fall;
	float						ahead;				// like fall, in front
	const idVec3 *				shape;

	idVec3						Point( const int x, const int y ) const;
};

/*
====================
PolyArea
====================
*/
float PolyArea( const holePoly_t &p ) {
	float area = 0.0f;
	for ( size_t i = 2; i < p.size(); i++ ) {
		area += ( p[i - 1].xyz - p[0].xyz ).Cross( p[i].xyz - p[0].xyz ).Length();
	}
	return area * 0.5f;
}

/*
====================
SplitPoly

	Splits a polygon at a plane. Pieces that are too small to be seen are left out.
====================
*/
void SplitPoly( const holePoly_t &p, const idVec3 &normal, const float dist, holePoly_t &front, holePoly_t &back ) {
	front.clear();
	back.clear();
	for ( size_t i = 0; i < p.size(); i++ ) {
		const idDrawVert &a = p[i];
		const idDrawVert &b = p[( i + 1 ) % p.size()];
		const float da = a.xyz * normal - dist;
		const float db = b.xyz * normal - dist;
		if ( da >= 0.0f ) {
			front.push_back( a );
		}
		if ( da <= 0.0f ) {
			back.push_back( a );
		}
		if ( ( da > 0.0f && db < 0.0f ) || ( da < 0.0f && db > 0.0f ) ) {
			idDrawVert v;
			v.LerpAll( a, b, da / ( da - db ) );
			front.push_back( v );
			back.push_back( v );
		}
	}
	if ( front.size() < 3 || PolyArea( front ) < HOLE_SLIVER ) {
		front.clear();
	}
	if ( back.size() < 3 || PolyArea( back ) < HOLE_SLIVER ) {
		back.clear();
	}
}

/*
====================
Mix
====================
*/
float Mix( const float a, const float b, const float f ) {
	return a + ( b - a ) * f;
}

/*
====================
GridNoise

	Noise on a grid of random numbers that closes in x
====================
*/
float GridNoise( const float *grid, const int width, const int height, const float x, const float y ) {
	const int xi = (int)x % width;
	const int xn = ( xi + 1 ) % width;
	const int yi = Min( (int)y, height - 2 );
	const float fx = x - (int)x;
	const float fy = y - yi;
	const float a = Mix( grid[xi * height + yi], grid[xn * height + yi], fx );
	const float b = Mix( grid[xi * height + yi + 1], grid[xn * height + yi + 1], fx );
	return Mix( a, b, fy );
}

/*
====================
idHoleShape::Init

	Two layers of noise with uneven corners look like broken off chunks. The seed is part of the hole, so that a loaded game
	has the same holes.
====================
*/
void idHoleShape::Init( const wallHole_t &hole ) {
	const int COARSE_X = 10, COARSE_Y = 5, FINE_X = 19, FINE_Y = 8;
	float coarse[COARSE_X * COARSE_Y], fine[FINE_X * FINE_Y], corner[HOLE_SIDES];
	idRandom2 random( hole.seed );

	origin = hole.origin;
	dir = hole.dir;
	dir.Normalize();
	dir.NormalVectors( left, down );
	depth = Max( hole.depth, 0.5f );
	through = hole.backRadius > 0.0f;
	torn = hole.torn;
	reach = 0.0f;
	sides = hole.radius < HOLE_SMALL ? 20 : HOLE_SIDES;
	for ( int i = 0; i < COARSE_X * COARSE_Y; i++ ) {
		coarse[i] = random.CRandomFloat();
	}
	for ( int i = 0; i < FINE_X * FINE_Y; i++ ) {
		fine[i] = random.CRandomFloat();
	}
	for ( int i = 0; i < sides; i++ ) {
		corner[i] = ( i + 0.6f * ( random.RandomFloat() - 0.5f ) ) / sides;
	}
	size = frontSize = 0.0f;
	for ( int k = 0; k < HOLE_RINGS; k++ ) {
		const float f = (float)k / ( HOLE_RINGS - 1 );
		float radius;
		if ( torn ) {
			// two sheets with a hollow between them
			radius = Mix( hole.radius, through ? hole.backRadius : hole.radius, f ) * ( 1.0f + 0.7f * idMath::Sqrt( Max( 0.0f, 1.0f - Square( 2.0f * f - 1.0f ) ) ) );
			if ( !through && k == HOLE_RINGS - 1 ) {
				radius = 0.0f;		// what lies behind the sheet, one point like the bottom of a crater
			}
		} else if ( through ) {
			// narrow a third of the way in, and wide where the bullet came out
			const float throat = WALL_THROAT * hole.radius;
			const float out = Max( 0.0f, ( f - WALL_THROAT_DEPTH ) / ( 1.0f - WALL_THROAT_DEPTH ) );
			radius = f < WALL_THROAT_DEPTH ? Mix( hole.radius, throat, idMath::Sqrt( f / WALL_THROAT_DEPTH ) ) : Mix( throat, hole.backRadius, out * out );
		} else {
			radius = k == HOLE_RINGS - 1 ? 0.0f : hole.radius * idMath::Pow( 1.0f - f * f * f, 0.6f );
		}
		for ( int i = 0; i < sides; i++ ) {
			const float u = corner[i] + 1.0f;
			const float rough = 0.2f * GridNoise( coarse, COARSE_X, COARSE_Y, u * COARSE_X, f * ( COARSE_Y - 1.1f ) )
				+ 0.13f * GridNoise( fine, FINE_X, FINE_Y, u * FINE_X, f * ( FINE_Y - 1.1f ) );
			const float r = radius * ( 1.0f + rough );
			const bool rim = k == 0 || k == HOLE_RINGS - 1;
			const float z = depth * ( f + ( rim ? 0.0f : 0.06f * ( random.RandomFloat() - 0.5f ) ) );
			ring[k][i].Set( r * idMath::Cos( u * idMath::TWO_PI ), r * idMath::Sin( u * idMath::TWO_PI ), z );
			size = Max( size, r );
			if ( k <= HOLE_RINGS / 2 ) {
				frontSize = Max( frontSize, r );
			}
		}
		inner[k] = idMath::INFINITY;
		for ( int i = 0; i < sides; i++ ) {
			// where a side comes closest, or closer than that
			const idVec3 &a = ring[k][i];
			const idVec3 &b = ring[k][( i + 1 ) % sides];
			const float length = idVec2( b.x - a.x, b.y - a.y ).Length();
			inner[k] = Min( inner[k], length > 1e-4f ? idMath::Fabs( a.x * b.y - a.y * b.x ) / length : 0.0f );
		}
	}
	size += 0.5f;
	frontSize += 0.5f;
	zMin = -HOLE_FRONT;
	zMax = through ? depth + HOLE_FRONT : depth;
}

/*
====================
idWallShape::WorldBounds
====================
*/
idBounds idWallShape::WorldBounds( void ) const {
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < 8; i++ ) {
		bounds.AddPoint( ToWorld( idVec3( i & 1 ? size : -size, i & 2 ? size : -size, i & 4 ? zMax : zMin ) ) );
	}
	return bounds;
}

/*
====================
idWallShape::Touches

	Whether a triangle reaches into the box. It may say yes to one that only comes close.
====================
*/
bool idWallShape::Touches( const idVec3 tri[3] ) const {
	idVec3 p[3];
	for ( int i = 0; i < 3; i++ ) {
		p[i] = ToLocal( tri[i] );
	}
	const float last = Max( Max( p[0].z, p[1].z ), p[2].z );
	const float across[2] = { SizeUpTo( 0, last ), SizeUpTo( 1, last ) };
	const float around = reach > 0.0f ? reach : across[0];
	const float limit[3][2] = { { -across[0], across[0] }, { -across[1], across[1] }, { zMin, zMax } };
	for ( int a = 0; a < 3; a++ ) {
		if ( ( p[0][a] <= limit[a][0] && p[1][a] <= limit[a][0] && p[2][a] <= limit[a][0] )
			|| ( p[0][a] >= limit[a][1] && p[1][a] >= limit[a][1] && p[2][a] >= limit[a][1] ) ) {
			return false;
		}
	}
	// long triangles pass by diagonally: a circle around the box must not lie outside of one of the triangle's edges
	for ( int e = 0; e < 3; e++ ) {
		const idVec3 &a = p[e];
		const idVec3 &b = p[( e + 1 ) % 3];
		const idVec3 &c = p[( e + 2 ) % 3];
		idVec2 n( a.y - b.y, b.x - a.x );
		float d = n.x * a.x + n.y * a.y;
		const float inside = n.x * c.x + n.y * c.y - d;
		if ( idMath::Fabs( inside ) < 1e-6f ) {
			continue;	// seen edge-on
		}
		if ( inside < 0.0f ) {
			n = -n;
			d = -d;
		}
		if ( around * n.Length() < d ) {
			return false;
		}
	}
	return true;
}

/*
====================
idWallShape::IsSmall

	Pieces that an earlier shot left are not split again unless they have to be. Otherwise every shot at the same place would
	double their number.
====================
*/
bool idWallShape::IsSmall( const holePoly_t &poly, const float limit ) const {
	idBounds bounds;
	bounds.Clear();
	for ( size_t i = 0; i < poly.size(); i++ ) {
		bounds.AddPoint( ToLocal( poly[i].xyz ) );
	}
	return bounds[1].x - bounds[0].x < limit && bounds[1].y - bounds[0].y < limit && bounds[0].z >= zMin && bounds[1].z <= zMax;
}

/*
====================
idWallShape::ClipToBox

	Returns false, and adds nothing, if the polygon lies outside.
====================
*/
bool idWallShape::ClipToBox( const holePoly_t &poly, std::vector<holePoly_t> &out, holePoly_t &inside ) const {
	const size_t first = out.size();
	const idVec3 axes[3] = { left, down, dir };
	holePoly_t front, back;
	float last = zMin;
	for ( size_t i = 0; i < poly.size(); i++ ) {
		last = Max( last, ToLocal( poly[i].xyz ).z );
	}
	const float across[2] = { SizeUpTo( 0, last ), SizeUpTo( 1, last ) };
	const float limit[3][2] = { { -across[0], across[0] }, { -across[1], across[1] }, { zMin, zMax } };

	inside = poly;
	for ( int a = 0; a < 3 && !inside.empty(); a++ ) {
		for ( int side = 0; side < 2 && !inside.empty(); side++ ) {
			const idVec3 normal = side ? axes[a] : -axes[a];
			SplitPoly( inside, normal, normal * origin + ( side ? limit[a][1] : -limit[a][0] ), front, back );
			if ( !front.empty() ) {
				out.push_back( front );
			}
			inside.swap( back );
		}
	}
	if ( inside.empty() ) {
		out.resize( first );
		return false;
	}
	return true;
}

/*
====================
idHoleShape::Cut

	First a square around the hole is cut out, which keeps the many small pieces near the hole and the rest of a wall in a few
	large ones. Then every side of the outline is one wedge between the middle and two corners of the outline.
	Returns false, and adds nothing, if the hole passes beside it: the pieces round an earlier hole would multiply otherwise.
====================
*/
bool idHoleShape::Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const {
	const size_t first = out.size();
	bool hit = false;
	holePoly_t inside = poly, front, back;

	if ( !IsSmall( poly, frontSize ) && !ClipToBox( poly, out, inside ) ) {
		return false;
	}

	// the outline at the depth of this piece
	idVec3 middle = vec3_origin;
	for ( size_t i = 0; i < inside.size(); i++ ) {
		middle += ToLocal( inside[i].xyz );
	}
	const float at = idMath::ClampFloat( 0.0f, 1.0f, middle.z / inside.size() / depth ) * ( HOLE_RINGS - 1 );
	// a wall is flat, its edge must meet the first or last outline of the lining exactly
	const int k = through && at > ( HOLE_RINGS - 1 ) * 0.5f ? HOLE_RINGS - 1 : at < 1.5f ? 0 : idMath::Ftoi( at );
	// what an earlier shot cut small often lies in the hole as a whole
	bool gone = true;
	for ( size_t i = 0; i < inside.size() && gone; i++ ) {
		const idVec3 p = ToLocal( inside[i].xyz );
		gone = Square( p.x ) + Square( p.y ) < Square( inner[k] );
	}
	if ( gone ) {
		return true;
	}
	std::vector<holePoly_t> todo( 1, inside ), next;
	for ( int i = 0; i < sides && !todo.empty(); i++ ) {
		const idVec3 &a = ring[k][i];
		const idVec3 &b = ring[k][( i + 1 ) % sides];
		const idVec3 da = left * a.x + down * a.y;
		const idVec3 db = left * b.x + down * b.y;
		// the two planes through the axis point out of the wedge, the third one points away from the axis
		idVec3 n0 = left * a.y - down * a.x;
		idVec3 n1 = down * b.x - left * b.y;
		idVec3 n2 = left * ( b.y - a.y ) - down * ( b.x - a.x );
		if ( n0.Normalize() < 1e-5f || n1.Normalize() < 1e-5f || n2.Normalize() < 1e-5f ) {
			continue;
		}
		if ( n0 * db > 0.0f ) {
			n0 = -n0;
		}
		if ( n1 * da > 0.0f ) {
			n1 = -n1;
		}
		if ( n2 * da < 0.0f ) {
			n2 = -n2;
		}
		next.clear();
		for ( size_t j = 0; j < todo.size(); j++ ) {
			holePoly_t beside, wedge, rest;
			SplitPoly( todo[j], n0, n0 * origin, beside, rest );
			if ( rest.empty() ) {
				next.push_back( todo[j] );
				continue;
			}
			holePoly_t beside2;
			SplitPoly( rest, n1, n1 * origin, beside2, wedge );
			if ( wedge.empty() ) {
				next.push_back( todo[j] );
				continue;
			}
			// what is in the wedge is finished: outside of the edge it stays, inside of it is the hole
			SplitPoly( wedge, n2, n2 * ( origin + da ), front, back );
			if ( !front.empty() ) {
				out.push_back( front );
			}
			hit |= !back.empty();
			if ( !beside.empty() ) {
				next.push_back( beside );
			}
			if ( !beside2.empty() ) {
				next.push_back( beside2 );
			}
		}
		todo.swap( next );
	}
	// with the wedges all around nothing but rounding errors is left over
	if ( !hit ) {
		out.resize( first );
	}
	return hit;
}

/*
====================
idHoleShape::SnapRims

	The edge of the inside goes where the wall is really drawn, which on a modelled wall is in front of or behind the flat one.
====================
*/
void idHoleShape::SnapRims( const std::vector<holeSurface_t> &surfaces ) {
	// most triangles are nowhere near the corner in question
	std::vector<std::vector<idBounds> > across( surfaces.size() );
	for ( size_t g = 0; g < surfaces.size(); g++ ) {
		across[g].resize( surfaces[g].polys.size() );
		for ( size_t j = 0; j < surfaces[g].polys.size(); j++ ) {
			across[g][j].Clear();
			for ( int i = 0; i < 3; i++ ) {
				across[g][j].AddPoint( ToLocal( surfaces[g].polys[j][i].xyz ) );
			}
			across[g][j].ExpandSelf( HOLE_WELD );
		}
	}
	for ( int side = 0; side < ( through ? 2 : 1 ); side++ ) {
		const int k = side ? HOLE_RINGS - 1 : 0;
		for ( int i = 0; i < sides; i++ ) {
			const idVec3 start = ToWorld( idVec3( ring[k][i].x, ring[k][i].y, zMin ) );
			float best = side ? -idMath::INFINITY : idMath::INFINITY;
			for ( size_t g = 0; g < surfaces.size(); g++ ) {
				if ( !surfaces[g].shader->IsDrawn() || surfaces[g].shader->Coverage() == MC_TRANSLUCENT ) {
					continue;
				}
				for ( size_t j = 0; j < surfaces[g].polys.size(); j++ ) {
					const idBounds &box = across[g][j];
					if ( ring[k][i].x < box[0].x || ring[k][i].x > box[1].x || ring[k][i].y < box[0].y || ring[k][i].y > box[1].y ) {
						continue;
					}
					const holePoly_t &p = surfaces[g].polys[j];
					const idVec3 n = ( p[1].xyz - p[0].xyz ).Cross( p[2].xyz - p[0].xyz );
					const float d = n * dir;
					if ( idMath::Fabs( d ) < 0.05f * n.Length() || d == 0.0f ) {
						continue;
					}
					const float t = ( ( p[0].xyz - start ) * n ) / d;
					const float z = zMin + t;
					if ( side ? ( z < depth * 0.5f || z > zMax || z <= best ) : ( z < zMin || z > Min( depth * 0.5f, HOLE_FRONT ) || z >= best ) ) {
						continue;
					}
					const idVec3 hit = start + dir * t;
					bool in = true;
					for ( int e = 0; e < 3 && in; e++ ) {
						const idVec3 &a = p[e].xyz;
						const idVec3 &b = p[( e + 1 ) % 3].xyz;
						in = ( b - a ).Cross( hit - a ) * n >= -1e-4f * n.LengthSqr();
					}
					if ( in ) {
						best = z;
					}
				}
			}
			if ( idMath::Fabs( best ) < idMath::INFINITY * 0.5f ) {
				ring[k][i].z = best;
			}
		}
	}
	// what lies between must stay between, the wall can be thinner than the game thinks
	for ( int i = 0; i < sides; i++ ) {
		const float first = ring[0][i].z;
		const float scale = ( ring[HOLE_RINGS - 1][i].z - first ) / depth;
		for ( int k = 1; k < HOLE_RINGS - 1; k++ ) {
			ring[k][i].z = first + ring[k][i].z * scale;
		}
	}
}

/*
====================
idHoleShape::Lining

	The inside between two of the outlines.
====================
*/
srfTriangles_t *idHoleShape::Lining( int firstRing, int lastRing ) const {
	srfTriangles_t *tri = R_AllocStaticTriSurf();
	const int most = ( lastRing - firstRing ) * sides * 6 + ( torn ? 2 * sides * 18 : 0 );
	R_AllocStaticTriSurfVerts( tri, most );
	R_AllocStaticTriSurfIndexes( tri, most );
	for ( int k = firstRing; k < lastRing; k++ ) {
		for ( int i = 0; i < sides; i++ ) {
			const int j = ( i + 1 ) % sides;
			const idVec3 quad[4] = { ring[k][i], ring[k][j], ring[k + 1][j], ring[k + 1][i] };
			for ( int half = 0; half < 2; half++ ) {
				const idVec3 corner[3] = { quad[0], quad[half + 1], quad[half + 2] };
				// to the middle of the hole, or out of the crater
				const idVec3 mid = ( corner[0] + corner[1] + corner[2] ) * ( 1.0f / 3.0f );
				AddFace( tri, corner, idVec3( -mid.x, -mid.y, through ? 0.0f : -0.4f * depth ) );
			}
		}
	}
	if ( torn && firstRing == 0 ) {
		AddFlaps( tri, 0 );
	}
	if ( torn && through && lastRing == HOLE_RINGS - 1 ) {
		AddFlaps( tri, HOLE_RINGS - 1 );
	}
	return tri;
}

/*
====================
idHoleShape::AddFace

	One triangle of the inside, seen from the side that toward points to.
====================
*/
void idHoleShape::AddFace( srfTriangles_t *tri, const idVec3 corner[3], const idVec3 &toward ) const {
	idVec3 n = ( corner[1] - corner[0] ).Cross( corner[2] - corner[0] );
	if ( n.Normalize() < 1e-5f ) {
		return;		// the bottom of a crater is one point
	}
	const bool turn = n * toward < 0.0f;
	if ( turn ) {
		n = -n;
	}
	for ( int c = 0; c < 3; c++ ) {
		const idVec3 &p = corner[turn && c ? 3 - c : c];
		idDrawVert &v = tri->verts[tri->numVerts];
		v.Clear();
		v.xyz = ToWorld( p );
		v.normal = left * n.x + down * n.y + dir * n.z;
		// the picture is laid on from the side that the face looks to most
		if ( idMath::Fabs( n.z ) > 0.6f ) {
			v.st.Set( p.x, p.y );
		} else if ( idMath::Fabs( n.x ) > idMath::Fabs( n.y ) ) {
			v.st.Set( p.y, p.z );
		} else {
			v.st.Set( p.x, p.z );
		}
		v.st *= 1.0f / HOLE_LINING_SIZE;
		v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
		tri->indexes[tri->numIndexes++] = tri->numVerts++;
	}
}

/*
====================
idHoleShape::AddFlaps

	The metal that was in the way of the shot is still there: it split from the middle, and the points of the star are folded
	along the shot. Each one hangs on to three or four corners of the outline.
====================
*/
void idHoleShape::AddFlaps( srfTriangles_t *tri, int rim ) const {
	idRandom2 random( idMath::Ftoi( ring[0][0].x * 1000.0f ) + rim );
	for ( int first = 0; first < sides; ) {
		int num = 3 + random.RandomInt( 2 );
		if ( sides - first - num < 3 ) {
			num = sides - first;
		}
		idVec3 base = vec3_origin;
		for ( int i = 0; i <= num; i++ ) {
			base += ring[rim][( first + i ) % sides];
		}
		base *= 1.0f / ( num + 1 );
		const float length = idVec2( base.x, base.y ).Length() * ( 0.6f + 0.5f * random.RandomFloat() );
		// curled: it leaves the wall slowly and is steep at its point
		const float open = 0.75f + 0.3f * random.RandomFloat();
		const idVec3 tip( base.x * open, base.y * open, base.z + length );
		for ( int i = 0; i < num; i++ ) {
			const idVec3 &a = ring[rim][( first + i ) % sides];
			const idVec3 &b = ring[rim][( first + i + 1 ) % sides];
			idVec3 ma = ( a + tip ) * 0.5f, mb = ( b + tip ) * 0.5f;
			ma.x *= 0.88f;
			ma.y *= 0.88f;
			mb.x *= 0.88f;
			mb.y *= 0.88f;
			const idVec3 faces[3][3] = { { a, b, mb }, { a, mb, ma }, { ma, mb, tip } };
			for ( int f = 0; f < 3; f++ ) {
				const idVec3 inward( -base.x, -base.y, 0.0f );
				AddFace( tri, faces[f], inward );
				AddFace( tri, faces[f], -inward );
			}
		}
		first += num;
	}
}

/*
====================
idBendShape::Init
====================
*/
void idBendShape::Init( const wallHole_t &hole ) {
	origin = hole.bendMiddle;
	dir = hole.dir;
	dir.Normalize();
	dir.NormalVectors( left, down );
	half[0] = hole.bendSize[0];
	half[1] = hole.bendSize[1];
	turn = hole.bendTurn & 3;
	size = Max( half[0], half[1] );
	reach = idMath::Sqrt( Square( half[0] ) + Square( half[1] ) );
	deep = hole.bend;
	fall = hole.bendFall;
	ahead = hole.bendFront;
	shape = hole.bendShape;
	zMin = ahead > 0.0f ? -ahead : -HOLE_FRONT;
	// the flaps of a hole stick out on the far side
	zMax = fall > 0.0f ? fall : hole.depth + Max( HOLE_FRONT, 2.0f * hole.backRadius );
	cells = size < BEND_SMALL ? ( WALL_BEND_POINTS - 1 ) / 2 : WALL_BEND_POINTS - 1;
}

/*
====================
idBendShape::Point

	The shape as it is laid on
====================
*/
idVec3 idBendShape::Point( const int x, const int y ) const {
	const int last = WALL_BEND_POINTS - 1;
	idVec3 p;
	if ( turn == 0 ) {
		return shape[y * WALL_BEND_POINTS + x];
	}
	if ( turn == 2 ) {
		p = shape[( last - y ) * WALL_BEND_POINTS + last - x];
		return idVec3( -p.x, -p.y, p.z );
	}
	if ( turn == 1 ) {
		p = shape[( last - x ) * WALL_BEND_POINTS + y];
		return idVec3( -p.y, p.x, p.z );
	}
	p = shape[x * WALL_BEND_POINTS + last - y];
	return idVec3( p.y, -p.x, p.z );
}

/*
====================
idBendShape::MoveAt

	A smooth curve through the points (Catmull, Rom, 1974), and how it changes from place to place: straight lines between them
	would show in every reflection.
====================
*/
idVec3 idBendShape::MoveAt( const float x, const float y, idVec3 &alongX, idVec3 &alongY ) const {
	const int last = WALL_BEND_POINTS - 1;
	const float at[2] = { x, y };
	int cell[2];
	float w[2][4], d[2][4];
	for ( int a = 0; a < 2; a++ ) {
		const float f = idMath::ClampFloat( 0.0f, (float)last, ( at[a] / half[a] + 1.0f ) * 0.5f * last );
		cell[a] = Min( (int)f, last - 1 );
		const float t = f - cell[a];
		const float t2 = t * t, t3 = t2 * t;
		w[a][0] = 0.5f * ( -t3 + 2.0f * t2 - t );
		w[a][1] = 0.5f * ( 3.0f * t3 - 5.0f * t2 + 2.0f );
		w[a][2] = 0.5f * ( -3.0f * t3 + 4.0f * t2 + t );
		w[a][3] = 0.5f * ( t3 - t2 );
		d[a][0] = 0.5f * ( -3.0f * t2 + 4.0f * t - 1.0f );
		d[a][1] = 0.5f * ( 9.0f * t2 - 10.0f * t );
		d[a][2] = 0.5f * ( -9.0f * t2 + 8.0f * t + 1.0f );
		d[a][3] = 0.5f * ( 3.0f * t2 - 2.0f * t );
	}
	idVec3 move = vec3_origin;
	alongX = alongY = vec3_origin;
	for ( int j = 0; j < 4; j++ ) {
		const int row = idMath::ClampInt( 0, last, cell[1] + j - 1 );
		for ( int i = 0; i < 4; i++ ) {
			const idVec3 p = Point( idMath::ClampInt( 0, last, cell[0] + i - 1 ), row );
			move += p * ( w[0][i] * w[1][j] );
			alongX += p * ( d[0][i] * w[1][j] );
			alongY += p * ( w[0][i] * d[1][j] );
		}
	}
	alongX *= deep * last / ( 2.0f * half[0] );
	alongY *= deep * last / ( 2.0f * half[1] );
	return move * deep;
}

/*
====================
idBendShape::Cut

	Squares, whose corners can follow the bend.
====================
*/
bool idBendShape::Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const {
	const float step[2] = { 2.0f * half[0] / cells, 2.0f * half[1] / cells };
	holePoly_t inside, front, back;
	if ( IsSmall( poly, Max( step[0], step[1] ) * 1.5f ) ) {
		out.push_back( poly );
		return true;
	}
	if ( !ClipToBox( poly, out, inside ) ) {
		return false;
	}
	std::vector<holePoly_t> todo( 1, inside ), next;
	const idVec3 axes[2] = { left, down };
	if ( fall > 0.0f ) {
		// the move gets less from here on
		SplitPoly( inside, dir, dir * origin, front, back );
		todo.clear();
		if ( !front.empty() ) {
			todo.push_back( front );
		}
		if ( !back.empty() ) {
			todo.push_back( back );
		}
	}
	for ( int a = 0; a < 2; a++ ) {
		next.clear();
		for ( size_t i = 0; i < todo.size(); i++ ) {
			float lo = idMath::INFINITY, hi = -idMath::INFINITY;
			for ( size_t j = 0; j < todo[i].size(); j++ ) {
				const float at = ( todo[i][j].xyz - origin ) * axes[a];
				lo = Min( lo, at );
				hi = Max( hi, at );
			}
			const int from = Max( 1, idMath::Ftoi( idMath::Ceil( ( lo + half[a] ) / step[a] - 0.001f ) ) );
			const int to = Min( cells - 1, idMath::Ftoi( idMath::Floor( ( hi + half[a] ) / step[a] + 0.001f ) ) );
			holePoly_t rest = todo[i];
			for ( int k = from; k <= to && !rest.empty(); k++ ) {
				SplitPoly( rest, axes[a], axes[a] * origin - half[a] + k * step[a], front, back );
				if ( !back.empty() ) {
					next.push_back( back );
				}
				rest.swap( front );
			}
			if ( !rest.empty() ) {
				next.push_back( rest );
			}
		}
		todo.swap( next );
	}
	out.insert( out.end(), todo.begin(), todo.end() );
	return true;
}

/*
====================
idBendShape::Move
====================
*/
void idBendShape::Move( idDrawVert &v ) const {
	const idVec3 p = ToLocal( v.xyz );
	if ( idMath::Fabs( p.x ) > half[0] || idMath::Fabs( p.y ) > half[1] || p.z < zMin - HOLE_WELD || p.z > zMax ) {
		return;
	}
	float f = 1.0f;
	if ( p.z > 0.0f && fall > 0.0f ) {
		f = 1.0f - p.z / fall;
	} else if ( p.z < 0.0f && ahead > 0.0f ) {
		f = Max( 0.0f, 1.0f + p.z / ahead );
	}
	idVec3 alongX, alongY;
	const idVec3 move = MoveAt( p.x, p.y, alongX, alongY ) * f;
	v.xyz += left * move.x + down * move.y + dir * move.z;

	// how the three axes have turned here
	const idVec3 x = left + ( left * alongX.x + down * alongX.y + dir * alongX.z ) * f;
	const idVec3 y = down + ( left * alongY.x + down * alongY.y + dir * alongY.z ) * f;
	for ( int i = 0; i < 2; i++ ) {
		const idVec3 t = v.tangents[i];
		v.tangents[i] = x * ( t * left ) + y * ( t * down ) + dir * ( t * dir );
		v.tangents[i].Normalize();
	}
	// a normal turns with the areas, not with the lengths
	const float side = left.Cross( down ) * dir;
	const idVec3 n = v.normal;
	v.normal = ( y.Cross( dir ) * ( n * left ) + dir.Cross( x ) * ( n * down ) + x.Cross( y ) * ( n * dir ) ) * side;
	v.normal.Normalize();
}

/*
====================
idHoleShape::MiddleWinding

	Around the hole, in the middle of the wall. Larger than the hole, so that nothing at its edge is left out.
====================
*/
void idHoleShape::MiddleWinding( idWinding &w ) const {
	w.Clear();
	for ( int i = 0; i < 8; i++ ) {
		const float a = idMath::TWO_PI * i / 8;
		w += ToWorld( idVec3( size * 1.1f * idMath::Cos( a ), size * 1.1f * idMath::Sin( a ), depth * 0.5f ) );
	}
}

/*
===============================================================================

	idHolePoints

	The corners of all pieces of a surface. A modelled wall has hundreds of triangles in the way of a hole, so they are
	sorted into squares across it. What lies outside is in the squares at the border.

===============================================================================
*/
class idHolePoints {
public:
	std::vector<idVec3>			list;

	void						Init( const idVec3 &origin, const idVec3 &left, const idVec3 &down, float size );
	// one place for corners that only rounding keeps apart
	void						Weld( idVec3 &p );
	void						Near( const idBounds &bounds, std::vector<int> &out ) const;

private:
	static const int			SQUARES = 24;

	idVec3						axis[2];
	float						start[2];
	float						scale;
	std::vector<int>			squares[SQUARES][SQUARES];

	int							Square( int a, float d ) const { return idMath::ClampInt( 0, SQUARES - 1, idMath::Ftoi( idMath::Floor( ( d - start[a] ) * scale ) ) ); }
};

/*
====================
idHolePoints::Init
====================
*/
void idHolePoints::Init( const idVec3 &origin, const idVec3 &left, const idVec3 &down, float size ) {
	axis[0] = left;
	axis[1] = down;
	start[0] = origin * left - size;
	start[1] = origin * down - size;
	scale = SQUARES / ( 2.0f * size );
}

/*
====================
idHolePoints::Weld
====================
*/
void idHolePoints::Weld( idVec3 &p ) {
	const float d[2] = { p * axis[0], p * axis[1] };
	const int x1 = Square( 0, d[0] + HOLE_WELD ), y1 = Square( 1, d[1] + HOLE_WELD );
	for ( int x = Square( 0, d[0] - HOLE_WELD ); x <= x1; x++ ) {
		for ( int y = Square( 1, d[1] - HOLE_WELD ); y <= y1; y++ ) {
			const std::vector<int> &in = squares[x][y];
			for ( size_t i = 0; i < in.size(); i++ ) {
				if ( ( list[in[i]] - p ).LengthSqr() < HOLE_WELD * HOLE_WELD ) {
					p = list[in[i]];
					return;
				}
			}
		}
	}
	squares[Square( 0, d[0] )][Square( 1, d[1] )].push_back( (int)list.size() );
	list.push_back( p );
}

/*
====================
idHolePoints::Near
====================
*/
void idHolePoints::Near( const idBounds &bounds, std::vector<int> &out ) const {
	int from[2], to[2];
	for ( int a = 0; a < 2; a++ ) {
		float lo, hi;
		bounds.AxisProjection( axis[a], lo, hi );
		from[a] = Square( a, lo );
		to[a] = Square( a, hi );
	}
	out.clear();
	for ( int x = from[0]; x <= to[0]; x++ ) {
		for ( int y = from[1]; y <= to[1]; y++ ) {
			const std::vector<int> &in = squares[x][y];
			for ( size_t i = 0; i < in.size(); i++ ) {
				if ( bounds.ContainsPoint( list[in[i]] ) ) {
					out.push_back( in[i] );
				}
			}
		}
	}
}

/*
====================
AddEdgePoints

	Puts the corners of other pieces into the edges that they lie on. Otherwise single pixels between the pieces show what is
	behind them, and the texture relief takes every such edge for the end of the wall.
	Returns false if there are none.
====================
*/
bool AddEdgePoints( holePoly_t &poly, const idHolePoints &all ) {
	const std::vector<idVec3> &points = all.list;
	holePoly_t out;
	std::vector<std::pair<float, size_t> > on;
	std::vector<int> close;
	idBounds bounds;

	bounds.Clear();
	for ( size_t i = 0; i < poly.size(); i++ ) {
		bounds.AddPoint( poly[i].xyz );
	}
	bounds.ExpandSelf( HOLE_WELD );
	all.Near( bounds, close );
	for ( size_t i = 0; i < poly.size(); i++ ) {
		const idDrawVert &a = poly[i];
		const idDrawVert &b = poly[( i + 1 ) % poly.size()];
		const idVec3 edge = b.xyz - a.xyz;
		const float length = edge.LengthSqr();
		out.push_back( a );
		on.clear();
		for ( size_t c = 0; c < close.size(); c++ ) {
			const size_t j = close[c];
			const float f = ( points[j] - a.xyz ) * edge;
			if ( f <= 0.0f || f >= length || ( points[j] - a.xyz - edge * ( f / length ) ).LengthSqr() > Square( HOLE_WELD )
				|| points[j] == a.xyz || points[j] == b.xyz ) {
				continue;
			}
			on.push_back( std::make_pair( f / length, j ) );
		}
		std::sort( on.begin(), on.end() );
		for ( size_t j = 0; j < on.size(); j++ ) {
			idDrawVert v;
			v.LerpAll( a, b, on[j].first );
			v.xyz = points[on[j].second];
			out.push_back( v );
		}
	}
	if ( out.size() == poly.size() ) {
		return false;
	}
	poly.swap( out );
	return true;
}

/*
====================
NeedsFan

	A corner on a straight line gives an empty triangle, unless the triangles go round a point in the middle
====================
*/
bool NeedsFan( const holePoly_t &poly ) {
	const int num = (int)poly.size();
	for ( int i = 0; i < num && num > 3; i++ ) {
		const idVec3 a = poly[( i + 1 ) % num].xyz - poly[i].xyz;
		const idVec3 b = poly[( i + 2 ) % num].xyz - poly[( i + 1 ) % num].xyz;
		if ( a.Cross( b ).LengthSqr() < 1e-4f * a.LengthSqr() * b.LengthSqr() ) {
			return true;
		}
	}
	return false;
}

/*
====================
ReplaceTris

	The surface with some of its triangles exchanged for pieces. The rest was worked out when the level was loaded and is still
	right, so it is copied: a hole costs the same in a large room as in a small one, and the light on the wall doesn't change. A
	surface that loses everything keeps one empty triangle, because the numbers of the other surfaces must stay.
====================
*/
srfTriangles_t *ReplaceTris( const srfTriangles_t *from, const std::vector<bool> &gone, const std::vector<holePoly_t> &pieces, const std::vector<int> &pieceTris,
		const std::vector<bool> &fans ) {
	const int numTris = from->numIndexes / 3;
	int numVerts = from->numVerts, numIndexes = 3;
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		numVerts += (int)pieces[i].size() + 1;
		numIndexes += (int)pieces[i].size() * 3;
	}

	srfTriangles_t *tri = R_AllocStaticTriSurf();
	tri->bounds = from->bounds;
	R_AllocStaticTriSurfVerts( tri, numVerts );
	memcpy( (void *)tri->verts, (const void *)from->verts, from->numVerts * sizeof( tri->verts[0] ) );
	tri->numVerts = from->numVerts;
	R_AllocStaticTriSurfIndexes( tri, from->numIndexes + numIndexes );
	if ( from->facePlanes && from->facePlanesCalculated ) {
		R_AllocStaticTriSurfPlanes( tri, from->numIndexes + numIndexes );
		tri->facePlanesCalculated = true;
	}
	for ( int i = 0; i < numTris; i++ ) {
		if ( gone[i] ) {
			continue;
		}
		if ( tri->facePlanes ) {
			tri->facePlanes[tri->numIndexes / 3] = from->facePlanes[i];
		}
		for ( int j = 0; j < 3; j++ ) {
			tri->indexes[tri->numIndexes++] = from->indexes[i * 3 + j];
		}
	}
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		const int first = tri->numVerts;
		const int num = (int)pieces[i].size();
		const bool fan = fans[i];
		idDrawVert middle = pieces[i][0];
		for ( int j = 0; j < num; j++ ) {
			tri->verts[tri->numVerts++] = pieces[i][j];
			tri->bounds.AddPoint( pieces[i][j].xyz );	// a bent wall leaves its old ones
			if ( j ) {
				middle.LerpAll( middle, pieces[i][j], 1.0f / ( j + 1 ) );
			}
		}
		if ( fan ) {
			middle.normal.Normalize();
			middle.tangents[0].Normalize();
			middle.tangents[1].Normalize();
			tri->verts[tri->numVerts++] = middle;
		}
		for ( int j = 0; j < ( fan ? num : num - 2 ); j++ ) {
			const int *corner = tri->indexes + tri->numIndexes;
			tri->indexes[tri->numIndexes++] = first + ( fan ? num : 0 );
			tri->indexes[tri->numIndexes++] = first + ( fan ? j : j + 1 );
			tri->indexes[tri->numIndexes++] = first + ( fan ? ( j + 1 ) % num : j + 2 );
			if ( tri->facePlanes ) {
				idPlane &plane = tri->facePlanes[tri->numIndexes / 3 - 1];
				if ( !plane.FromPoints( tri->verts[corner[0]].xyz, tri->verts[corner[1]].xyz, tri->verts[corner[2]].xyz ) ) {
					plane = from->facePlanes[pieceTris[i]];
				}
			}
		}
	}
	// a model may have a surface without anything in it, and a triangle without corners can't be drawn
	if ( !tri->numIndexes && from->numIndexes ) {
		tri->indexes[0] = tri->indexes[1] = tri->indexes[2] = 0;
		if ( tri->facePlanes ) {
			tri->facePlanes[0] = from->facePlanes[0];
		}
		tri->numIndexes = 3;
	}
	tri->tangentsCalculated = from->tangentsCalculated;
	tri->mapGeometry = from->mapGeometry;
	tri->cutGeometry = true;
	// only asked for whether there are any: a surface with them casts shadows
	tri->silEdges = from->silEdges ? R_AllocStaticTriSurfSilEdges( 1 ) : NULL;
	return tri;
}

/*
====================
CutSurface

	Returns NULL if nothing of it was hit.
====================
*/
srfTriangles_t *CutSurface( const idWallShape &shape, const holeSurface_t &from, const srfTriangles_t *tri ) {
	if ( tri->numVerts > MAX_CUT_VERTS ) {
		return NULL;
	}
	std::vector<bool> gone( tri->numIndexes / 3, false );
	std::vector<int> cutTris;
	std::vector<holePoly_t> pieces;
	std::vector<int> pieceTris;
	idHolePoints points, edgePoints;
	const idVec3 &origin = from.def->parms.origin;
	const idMat3 toModel = from.def->parms.axis.Transpose();
	const idVec3 middle = ( shape.origin - origin ) * toModel;

	for ( size_t i = 0; i < from.tris.size(); i++ ) {
		if ( shape.Cut( from.polys[i], pieces ) ) {
			gone[from.tris[i]] = true;
			cutTris.push_back( from.tris[i] );
			pieceTris.resize( pieces.size(), from.tris[i] );
		}
	}
	if ( cutTris.empty() ) {
		return NULL;
	}
	points.Init( middle, shape.left * toModel, shape.down * toModel, shape.size );
	edgePoints.Init( middle, shape.left * toModel, shape.down * toModel, shape.size );
	// first the corners that are there already, so that they stay where they are
	for ( size_t i = 0; i < cutTris.size(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			idVec3 p = tri->verts[tri->indexes[cutTris[i] * 3 + j]].xyz;
			points.Weld( p );
		}
	}
	const size_t numOld = points.list.size();
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		for ( size_t k = 0; k < pieces[i].size(); k++ ) {
			idDrawVert &v = pieces[i][k];
			v.xyz = ( v.xyz - origin ) * toModel;
			v.normal = v.normal * toModel;
			v.tangents[0] = v.tangents[0] * toModel;
			v.tangents[1] = v.tangents[1] * toModel;
			points.Weld( v.xyz );
		}
	}
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		AddEdgePoints( pieces[i], points );
	}

	// the neighbours of the cut triangles, where a cut ends at their edge
	idBounds bounds;
	bounds.Clear();
	std::vector<int> close;
	std::vector<bool> known( points.list.size(), false );
	for ( size_t t = 0; t < cutTris.size(); t++ ) {
		for ( int j = 0; j < 3; j++ ) {
			const idVec3 &a = tri->verts[tri->indexes[cutTris[t] * 3 + j]].xyz;
			const idVec3 &b = tri->verts[tri->indexes[cutTris[t] * 3 + ( j + 1 ) % 3]].xyz;
			const idVec3 edge = b - a;
			idBounds box( a );
			box.AddPoint( b );
			points.Near( box.Expand( HOLE_WELD ), close );
			for ( size_t c = 0; c < close.size(); c++ ) {
				idVec3 p = points.list[close[c]];
				const float f = ( p - a ) * edge / Max( edge.LengthSqr(), 1e-6f );
				if ( close[c] < (int)numOld || known[close[c]] || f <= 0.0f || f >= 1.0f || ( p - a - edge * f ).LengthSqr() >= Square( HOLE_WELD ) ) {
					continue;
				}
				known[close[c]] = true;
				edgePoints.Weld( p );
				bounds.AddPoint( p );
			}
		}
	}
	if ( !edgePoints.list.empty() ) {
		bounds.ExpandSelf( HOLE_WELD );
		for ( int i = 0; i < tri->numIndexes / 3; i++ ) {
			if ( gone[i] ) {
				continue;
			}
			const idDrawVert *v[3];
			idBounds box;
			box.Clear();
			for ( int j = 0; j < 3; j++ ) {
				v[j] = &tri->verts[tri->indexes[i * 3 + j]];
				box.AddPoint( v[j]->xyz );
			}
			if ( !box.IntersectsBounds( bounds ) ) {
				continue;
			}
			holePoly_t poly;
			for ( int j = 0; j < 3; j++ ) {
				poly.push_back( *v[j] );
			}
			if ( AddEdgePoints( poly, edgePoints ) ) {
				gone[i] = true;
				pieces.push_back( poly );
				pieceTris.push_back( i );
			}
		}
	}
	std::vector<bool> fans( pieces.size() );
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		fans[i] = NeedsFan( pieces[i] );
		for ( size_t k = 0; k < pieces[i].size(); k++ ) {
			idDrawVert &v = pieces[i][k];
			v.xyz = v.xyz * from.def->parms.axis + origin;
			v.normal = v.normal * from.def->parms.axis;
			v.tangents[0] = v.tangents[0] * from.def->parms.axis;
			v.tangents[1] = v.tangents[1] * from.def->parms.axis;
			shape.Move( v );
			v.xyz = ( v.xyz - origin ) * toModel;
			v.normal = v.normal * toModel;
			v.tangents[0] = v.tangents[0] * toModel;
			v.tangents[1] = v.tangents[1] * toModel;
		}
	}
	return ReplaceTris( tri, gone, pieces, pieceTris, fans );
}

/*
====================
AddTouched

	The surfaces of one entity that a box around a change touches.
====================
*/
int AddTouched( idRenderEntityLocal *def, const idWallShape &shape, const idBounds &bounds, std::vector<holeSurface_t> &surfaces ) {
	int numTris = 0;
	for ( int s = 0; s < def->parms.hModel->NumSurfaces(); s++ ) {
		const modelSurface_t *surf = def->parms.hModel->Surface( s );
		const srfTriangles_t *tri = surf->geometry;
		holeSurface_t found;
		found.def = def;
		found.surface = s;
		found.shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
		// a screen or a flare has to stay the square that it is
		if ( !tri || !tri->verts || !tri->numIndexes || !found.shader || found.shader->HasGui() || found.shader->Deform() != DFRM_NONE ) {
			continue;
		}
		idBounds box;
		box.FromTransformedBounds( tri->bounds, def->parms.origin, def->parms.axis );
		if ( !box.IntersectsBounds( bounds ) ) {
			continue;
		}
		for ( int i = 0; i < tri->numIndexes / 3; i++ ) {
			idVec3 corner[3];
			for ( int j = 0; j < 3; j++ ) {
				corner[j] = tri->verts[tri->indexes[i * 3 + j]].xyz * def->parms.axis + def->parms.origin;
			}
			if ( !shape.Touches( corner ) ) {
				continue;
			}
			found.tris.push_back( i );
			numTris++;
		}
		if ( !found.tris.empty() ) {
			surfaces.push_back( found );
		}
	}
	return numTris;
}

/*
====================
LoadPolys

	The triangles that were found, in world space. Apart from finding them, because a spot that is too fine for another dent is left
	alone, and copying thousands of triangles only to find that out took most of the time.
====================
*/
void LoadPolys( std::vector<holeSurface_t> &surfaces ) {
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		holeSurface_t &found = surfaces[s];
		const renderEntity_t &parms = found.def->parms;
		const srfTriangles_t *tri = parms.hModel->Surface( found.surface )->geometry;

		found.polys.resize( found.tris.size() );
		for ( size_t i = 0; i < found.tris.size(); i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				idDrawVert v = tri->verts[tri->indexes[found.tris[i] * 3 + j]];
				v.xyz = v.xyz * parms.axis + parms.origin;
				v.normal = v.normal * parms.axis;
				v.tangents[0] = v.tangents[0] * parms.axis;
				v.tangents[1] = v.tangents[1] * parms.axis;
				found.polys[i].push_back( v );
			}
		}
	}
}

/*
====================
FindSurfaces

	What a box around a change of a wall touches.
====================
*/
int FindSurfaces( idRenderWorldLocal *world, const idWallShape &shape, const int *areas, int numAreas, std::vector<holeSurface_t> &surfaces ) {
	const idBounds bounds = shape.WorldBounds();
	int numTris = 0;

	for ( int a = 0; a < numAreas; a++ ) {
		for ( areaReference_t *ref = world->portalAreas[areas[a]].entityRefs.areaNext; ref->entity; ref = ref->areaNext ) {
			idRenderEntityLocal *def = ref->entity;
			if ( def->worldArea < 0 && def->wallPanelArea < 0 ) {
				continue;
			}
			idBounds box;
			box.FromTransformedBounds( def->parms.hModel->Bounds( &def->parms ), def->parms.origin, def->parms.axis );
			if ( !box.IntersectsBounds( bounds ) ) {
				continue;
			}
			numTris += AddTouched( def, shape, bounds, surfaces );
		}
	}
	return numTris;
}

/*
====================
FreeInteractionsOf

	Lists of lit triangles that were made from a surface which is no longer drawn
====================
*/
void FreeInteractionsOf( idRenderEntityLocal *def, const srfTriangles_t *tri ) {
	idInteraction *next;
	for ( idInteraction *inter = def->firstInteraction; inter; inter = next ) {
		next = inter->entityNext;
		for ( int i = 0; i < inter->numSurfaces; i++ ) {
			if ( inter->surfaces[i].ambientTris == tri ) {
				inter->UnlinkAndFree();
				break;
			}
		}
	}
}

/*
====================
CopySurfaces
====================
*/
void CopySurfaces( const idRenderModel *from, idRenderModelStatic *to ) {
	for ( int i = 0; i < from->NumSurfaces(); i++ ) {
		modelSurface_t surf = *from->Surface( i );
		const srfTriangles_t *tri = surf.geometry;
		if ( tri ) {
			surf.geometry = ReplaceTris( tri, std::vector<bool>( tri->numIndexes / 3, false ), std::vector<holePoly_t>(), std::vector<int>(), std::vector<bool>() );
			VK_Relief_CopySurface( tri, surf.geometry );
		}
		to->AddSurface( surf );
	}
}

}	// namespace

/*
====================
idWallHoles::idWallHoles
====================
*/
idWallHoles::idWallHoles( void ) {
	numPortals = 0;
}

/*
====================
idWallHoles::KeepOriginal

	A restarted level is not read again, it goes on with the models it has.
====================
*/
void idWallHoles::KeepOriginal( idRenderModelStatic *model, int surface ) {
	for ( int i = 0; i < originals.Num(); i++ ) {
		if ( originals[i].model == model && originals[i].surface == surface ) {
			R_FreeStaticTriSurf( model->surfaces[surface].geometry );	// an earlier hole's
			return;
		}
	}
	original_t o;
	o.model = model;
	o.surface = surface;
	o.geometry = model->surfaces[surface].geometry;
	originals.Append( o );
}

/*
====================
idWallHoles::OwnPanel

	The panels of a level share their models, so the one with the hole needs a copy.
====================
*/
idRenderModelStatic *idWallHoles::OwnPanel( idRenderEntityLocal *def ) {
	idRenderModelStatic *model = static_cast<idRenderModelStatic *>( def->parms.hModel );
	if ( def->worldArea >= 0 || models.FindIndex( model ) >= 0 ) {
		return model;
	}
	idRenderModelStatic *copy = new idRenderModelStatic;
	copy->InitEmpty( va( "_holed_%s", model->Name() ) );
	CopySurfaces( model, copy );
	copy->bounds = model->bounds;
	models.Append( copy );
	R_FreeEntityDefDerivedData( def, true, true );
	def->parms.hModel = copy;
	def->world->AddEntityRefToArea( def, &def->world->portalAreas[def->wallPanelArea] );
	return copy;
}

/*
====================
idWallHoles::AddLining

	Like a wall panel it is put into its area directly, because its bounds lie inside the solid wall.
====================
*/
void idWallHoles::AddLining( idRenderWorldLocal *world, srfTriangles_t *tri, const idMaterial *material, int area ) {
	idRenderEntityLocal *def = new idRenderEntityLocal;
	int index = world->entityDefs.FindNull();

	if ( index == -1 ) {
		index = world->entityDefs.Append( def );
		if ( world->interactionTable && world->entityDefs.Num() > world->interactionTableWidth ) {
			world->ResizeInteractionTable();
		}
	} else {
		world->entityDefs[index] = def;
	}

	modelSurface_t surf;
	surf.id = 0;
	surf.shader = material;
	surf.geometry = tri;
	R_CleanupTriangles( tri, true, true, false );
	tri->cutGeometry = true;
	idRenderModelStatic *model = new idRenderModelStatic;
	model->InitEmpty( "_hole" );
	model->AddSurface( surf );
	model->bounds = tri->bounds;
	models.Append( model );

	def->index = index;
	def->world = world;
	def->wallPanelArea = area;
	def->parms.hModel = model;
	def->parms.axis.Identity();
	def->parms.bounds = model->bounds;
	def->referenceBounds = model->bounds;
	def->lastModifiedFrameNum = tr.frameCount;
	R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
	for ( int i = 0; i < 4; i++ ) {
		def->parms.shaderParms[i] = 1.0f;
	}
	world->AddEntityRefToArea( def, &world->portalAreas[area] );
}

/*
====================
idWallHoles::AddPortal

	What lies behind the wall is only drawn, lit and heard if the areas are joined.
====================
*/
bool idWallHoles::AddPortal( idRenderWorldLocal *world, const idWinding &w, int front, int back ) {
	if ( numPortals >= MAX_HOLE_PORTALS ) {
		return false;
	}
	doublePortal_t *both = &world->doublePortals[world->numInterAreaPortals++];
	numPortals++;
	memset( both, 0, sizeof( *both ) );
	both->blockingBits = PS_BLOCK_NONE;
	for ( int i = 0; i < 2; i++ ) {
		portal_t *p = (portal_t *)R_ClearedStaticAlloc( sizeof( *p ) );
		p->intoArea = i ? front : back;
		p->doublePortal = both;
		p->w = i ? w.Reverse() : w.Copy();
		p->w->GetPlane( p->plane );
		p->next = world->portalAreas[i ? back : front].portals;
		world->portalAreas[i ? back : front].portals = p;
		both->portals[i] = p;
	}
	for ( int i = 0; i < NUM_PORTAL_ATTRIBUTES; i++ ) {
		world->connectedAreaNum++;
		world->FloodConnectedAreas( &world->portalAreas[front], i );
	}
	return true;
}

/*
====================
RelightThrough

	The lights of a level only reach the areas that they were seen to shine into when it was loaded. All others go by their size,
	so they are behind the wall already.
	Returns how many had to be looked at again.
====================
*/
static int RelightThrough( idRenderWorldLocal *world, const idVec3 &middle, int front, int back ) {
	int numLights = 0;

	for ( int i = 0; i < world->lightDefs.Num(); i++ ) {
		idRenderLightLocal *light = world->lightDefs[i];
		if ( !light || !light->parms.prelightModel ) {
			continue;
		}
		bool shines = false;
		for ( areaReference_t *ref = light->references; ref && !shines; ref = ref->ownerNext ) {
			shines = ref->area->areaNum == front || ref->area->areaNum == back;
		}
		for ( int j = 0; j < 6 && shines; j++ ) {
			shines = light->frustum[j].Distance( middle ) <= 0.0f;
		}
		if ( shines ) {
			R_FreeLightDefDerivedData( light );
			R_DeriveLightData( light );
			R_CreateLightRefs( light );
			R_CreateLightDefFogPortals( light );
			numLights++;
		}
	}
	return numLights;
}

/*
====================
idWallHoles::Exchange
====================
*/
void idWallHoles::Exchange( idRenderEntityLocal *def, int surface, srfTriangles_t *with ) {
	idRenderModelStatic *model = OwnPanel( def );
	srfTriangles_t *old = model->surfaces[surface].geometry;
	FreeInteractionsOf( def, old );
	VK_Relief_MoveSurface( old, with );
	if ( def->worldArea >= 0 ) {
		KeepOriginal( model, surface );
	} else {
		R_FreeStaticTriSurf( old );
	}
	model->surfaces[surface].geometry = with;
	model->bounds.AddBounds( with->bounds );
	def->lastModifiedFrameNum = tr.frameCount;
}

/*
====================
idWallHoles::OwnModel
====================
*/
idRenderModel *idWallHoles::OwnModel( idRenderModel *model ) {
	if ( !model || model->IsDynamicModel() != DM_STATIC || model->IsDefaultModel() ) {
		return NULL;
	}
	for ( int i = 0; i < models.Num(); i++ ) {
		if ( models[i] == model ) {
			return model;
		}
	}
	// The game asks while a picture may be drawn from the shared one, so the surfaces come with the next frame. They are there
	// before anything looks at the copy.
	copy_t copy;
	copy.from = model;
	copy.model = new idRenderModelStatic;
	copy.model->InitEmpty( model->Name() );
	copy.model->bounds = model->Bounds();
	models.Append( copy.model );
	empty.Append( copy );
	return copy.model;
}

/*
====================
idWallHoles::FillCopies
====================
*/
void idWallHoles::FillCopies( void ) {
	for ( int i = 0; i < empty.Num(); i++ ) {
		CopySurfaces( empty[i].from, empty[i].model );
		empty[i].model->bounds = empty[i].from->Bounds();
	}
	empty.SetNum( 0, false );
}

/*
====================
idWallHoles::CutModel

	Several entities can have the model in several worlds, but only their lit triangles know about it. What moves in the meantime
	doesn't matter, as everything is in the space of the model.
====================
*/
void idWallHoles::CutModel( const wallHole_t &hole ) {
	const double start = Sys_MillisecondsPrecise();
	idRenderModelStatic *model = static_cast<idRenderModelStatic *>( hole.model );
	idRenderEntityLocal still;
	int numTris = 0;

	still.parms.hModel = model;
	still.parms.axis.Identity();
	for ( int pass = 0; pass < 2; pass++ ) {
		idHoleShape cut;
		idBendShape bend;
		std::vector<holeSurface_t> surfaces;
		const idWallShape &shape = pass ? static_cast<const idWallShape &>( bend ) : cut;

		if ( pass ? hole.bend <= 0.0f || !hole.bendShape : hole.radius <= 0.0f || !hole.lining ) {
			continue;
		}
		if ( pass ) {
			bend.Init( hole );
		} else {
			cut.Init( hole );
		}
		numTris += AddTouched( &still, shape, shape.WorldBounds(), surfaces );
		if ( surfaces.empty() || numTris > MAX_BEND_TRIS ) {
			continue;
		}
		LoadPolys( surfaces );
		if ( !pass ) {
			cut.SnapRims( surfaces );
		}
		for ( size_t i = 0; i < surfaces.size(); i++ ) {
			srfTriangles_t *&geometry = model->surfaces[surfaces[i].surface].geometry;
			srfTriangles_t *with = CutSurface( shape, surfaces[i], geometry );
			if ( !with ) {
				continue;
			}
			for ( int w = 0; w < tr.worlds.Num(); w++ ) {
				for ( int e = 0; e < tr.worlds[w]->entityDefs.Num(); e++ ) {
					idRenderEntityLocal *def = tr.worlds[w]->entityDefs[e];
					if ( def && def->parms.hModel == model ) {
						FreeInteractionsOf( def, geometry );
						def->lastModifiedFrameNum = tr.frameCount;
					}
				}
			}
			VK_Relief_MoveSurface( geometry, with );
			R_FreeStaticTriSurf( geometry );
			geometry = with;
		}
		if ( !pass ) {
			// it moves with the entity, so it is part of the model
			modelSurface_t inside;
			inside.id = model->surfaces.Num();
			inside.shader = hole.lining;
			inside.geometry = cut.Lining( 0, HOLE_RINGS - 1 );
			R_CleanupTriangles( inside.geometry, true, true, false );
			inside.geometry->cutGeometry = true;
			model->AddSurface( inside );
		}
	}
	if ( r_showHoles.GetBool() ) {
		common->Printf( "model %s: %s, %d triangles, %.2f ms\n", hole.radius > 0.0f ? "hole" : "bend", model->Name(), numTris, Sys_MillisecondsPrecise() - start );
	}
}

/*
====================
idWallHoles::Bend
====================
*/
void idWallHoles::Bend( idRenderWorldLocal *world, const wallHole_t &hole ) {
	const double start = Sys_MillisecondsPrecise();
	idBendShape shape;
	std::vector<holeSurface_t> surfaces;
	int areas[16];

	if ( !hole.bendShape ) {
		return;
	}
	shape.Init( hole );
	const int numAreas = world->BoundsInAreas( shape.WorldBounds().Expand( 1.0f ), areas, 16 );
	const int numTris = FindSurfaces( world, shape, areas, numAreas, surfaces );
	if ( numTris > MAX_BEND_TRIS ) {
		surfaces.clear();
	}
	LoadPolys( surfaces );
	for ( size_t i = 0; i < surfaces.size(); i++ ) {
		idRenderEntityLocal *def = surfaces[i].def;
		srfTriangles_t *bent = CutSurface( shape, surfaces[i], def->parms.hModel->Surface( surfaces[i].surface )->geometry );
		if ( bent ) {
			Exchange( def, surfaces[i].surface, bent );
		}
	}
	if ( r_showHoles.GetBool() ) {
		common->Printf( "wall bend: %d triangles of %d surfaces, %.2f ms\n", numTris, (int)surfaces.size(), Sys_MillisecondsPrecise() - start );
	}
}

/*
====================
idWallHoles::Cut
====================
*/
bool idWallHoles::Cut( idRenderWorldLocal *world, const wallHole_t &hole ) {
	const double start = Sys_MillisecondsPrecise();
	idHoleShape shape;
	std::vector<holeSurface_t> surfaces;
	int areas[16], numTris = 0, numLights = 0;

	if ( !hole.lining || !world->areaNodes ) {
		return false;
	}
	shape.Init( hole );
	const int numAreas = world->BoundsInAreas( shape.WorldBounds().Expand( 1.0f ), areas, 16 );

	numTris = FindSurfaces( world, shape, areas, numAreas, surfaces );
	if ( surfaces.empty() ) {
		return false;
	}

	int front = world->PointInArea( shape.origin - shape.dir * 2.0f );
	int back = shape.through ? world->PointInArea( shape.origin + shape.dir * ( shape.depth + 2.0f ) ) : front;
	if ( front < 0 ) {
		front = areas[0];
	}
	if ( back < 0 ) {
		back = front;
	}

	LoadPolys( surfaces );
	shape.SnapRims( surfaces );
	for ( size_t i = 0; i < surfaces.size(); i++ ) {
		idRenderEntityLocal *def = surfaces[i].def;
		srfTriangles_t *cut = CutSurface( shape, surfaces[i], def->parms.hModel->Surface( surfaces[i].surface )->geometry );
		if ( cut ) {
			Exchange( def, surfaces[i].surface, cut );
		}
	}

	if ( front != back ) {
		// the front area must see the winding counter clockwise
		idWinding middle;
		idPlane plane;
		shape.MiddleWinding( middle );
		middle.GetPlane( plane );
		if ( plane.Normal() * shape.dir > 0.0f ) {
			middle.ReverseSelf();
		}
		if ( AddPortal( world, middle, front, back ) ) {
			numLights = RelightThrough( world, shape.origin + shape.dir * ( shape.depth * 0.5f ), front, back );
		}
		AddLining( world, shape.Lining( 0, HOLE_RINGS / 2 ), hole.lining, front );
		AddLining( world, shape.Lining( HOLE_RINGS / 2, HOLE_RINGS - 1 ), hole.lining, back );
	} else {
		AddLining( world, shape.Lining( 0, HOLE_RINGS - 1 ), hole.lining, front );
	}
	if ( r_showHoles.GetBool() ) {
		common->Printf( "wall hole: %d triangles of %d surfaces, areas %d and %d, %d lights, %.2f ms\n", numTris, (int)surfaces.size(), front, back, numLights, Sys_MillisecondsPrecise() - start );
	}
	return true;
}

/*
====================
idWallHoles::CutPending

	A shotgun makes more than a dozen holes at once. Nobody sees that some come a few frames later, but everybody would
	feel it if all were cut in one.
====================
*/
void idWallHoles::CutPending( idRenderWorldLocal *world ) {
	const double start = Sys_MillisecondsPrecise();
	int done = 0;

	FillCopies();
	while ( done < pending.Num() && ( !done || pending[done].atOnce || Sys_MillisecondsPrecise() - start < r_holeMsec.GetFloat() ) ) {
		const wallHole_t &hole = pending[done++];
		if ( hole.model ) {
			CutModel( hole );
			continue;
		}
		if ( hole.radius > 0.0f ) {
			Cut( world, hole );
		}
		// after the hole, whose edges and inside bend with the wall
		if ( hole.bend > 0.0f ) {
			Bend( world, hole );
		}
	}
	for ( int i = done; i < pending.Num(); i++ ) {
		pending[i - done] = pending[i];
	}
	pending.SetNum( pending.Num() - done, false );
}

/*
====================
idWallHoles::Restore
====================
*/
void idWallHoles::Restore( idRenderWorldLocal *world ) {
	for ( int i = 0; i < originals.Num(); i++ ) {
		srfTriangles_t *&geometry = originals[i].model->surfaces[originals[i].surface].geometry;
		R_FreeStaticTriSurf( geometry );
		geometry = originals[i].geometry;
	}
	originals.Clear();
	empty.Clear();
	models.DeleteContents( true );
	pending.Clear();

	// the portals of the holes are the last ones, and the first ones in their areas' lists
	for ( ; numPortals > 0; numPortals-- ) {
		doublePortal_t *both = &world->doublePortals[--world->numInterAreaPortals];
		// each one is in the area that the other one leads to
		const int areas[2] = { both->portals[1]->intoArea, both->portals[0]->intoArea };
		for ( int i = 0; i < 2; i++ ) {
			portal_t *p = both->portals[i];
			world->portalAreas[areas[i]].portals = p->next;
			delete p->w;
			R_StaticFree( p );
		}
	}
}

/*
====================
idRenderWorldLocal::CutWallHole
====================
*/
void idRenderWorldLocal::CutWallHole( const wallHole_t &hole ) {
	wallHoles.Queue( hole );
}

/*
====================
idRenderWorldLocal::OwnModel
====================
*/
idRenderModel *idRenderWorldLocal::OwnModel( idRenderModel *model ) {
	return wallHoles.OwnModel( model );
}

/*
====================
R_CutPendingWallHoles
====================
*/
void R_CutPendingWallHoles( void ) {
	for ( int i = 0; i < tr.worlds.Num(); i++ ) {
		tr.worlds[i]->wallHoles.CutPending( tr.worlds[i] );
	}
}
