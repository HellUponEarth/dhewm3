/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Random.h"
#include "framework/Session.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"
#include "renderer/WallHoles.h"
#include "renderer/Vulkan/vk_public.h"

#include <algorithm>
#include <vector>

static idCVar r_holeMsec( "r_holeMsec", "1.0", CVAR_RENDERER | CVAR_FLOAT, "time per frame for cutting holes into walls, at least one is cut", 0.1f, 100.0f );
static idCVar r_showHoles( "r_showHoles", "0", CVAR_RENDERER | CVAR_BOOL, "print the time that each hole in a wall took" );

namespace {

const int	HOLE_SIDES = 28;			// most corners of the outline
const float	HOLE_SMALL = 5.0f;			// smaller ones have fewer, a wall can have hundreds of them
const int	HOLE_RINGS = 9;				// outlines from the front of the wall to the back
const float	HOLE_FRONT = 6.0f;			// modelled walls stand out of the flat one by up to this much
const float	HOLE_LINING_SIZE = 24.0f;	// units that the picture of the inside covers
const float	HOLE_SLIVER = 1e-4f;		// smaller pieces are dropped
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

class idHoleShape {
public:
	void						Init( const wallHole_t &hole );

	idVec3						ToLocal( const idVec3 &p ) const { const idVec3 v = p - origin; return idVec3( v * left, v * down, v * dir ); }
	idVec3						ToWorld( const idVec3 &p ) const { return origin + left * p.x + down * p.y + dir * p.z; }

	idBounds					WorldBounds( void ) const;
	float						SizeUpTo( const float z ) const { return z < depth * 0.5f ? frontSize : size; }
	bool						Touches( const idVec3 tri[3] ) const;
	bool						Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const;
	void						SnapRims( const std::vector<holeSurface_t> &surfaces );
	srfTriangles_t *			Lining( int firstRing, int lastRing ) const;
	void						MiddleWinding( idWinding &w ) const;

	idVec3						origin, dir, left, down;
	float						depth;
	bool						through;
	float						zMin, zMax;			// what is cut, along dir
	int							sides;				// corners of each outline
	float						size;				// half the side of a square around every outline
	float						frontSize;			// around the outlines of the front half, the back can be much wider
	idVec3						ring[HOLE_RINGS][HOLE_SIDES];	// x, y across, z along dir
};

float PolyArea( const holePoly_t &p ) {
	float area = 0.0f;
	for ( size_t i = 2; i < p.size(); i++ ) {
		area += ( p[i - 1].xyz - p[0].xyz ).Cross( p[i].xyz - p[0].xyz ).Length();
	}
	return area * 0.5f;
}

// Splits a polygon at a plane. Pieces that are too small to be seen are left out.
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

float Mix( const float a, const float b, const float f ) {
	return a + ( b - a ) * f;
}

// Noise on a grid of random numbers that closes in x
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
================
idHoleShape::Init

Two layers of noise with uneven corners look like broken off chunks. The seed is part of the hole, so that a loaded game
has the same holes.
================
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
		if ( through ) {
			// narrow a third of the way in, and wide where the bullet came out
			const float throat = 0.6f * hole.radius;
			const float out = Max( 0.0f, ( f - 0.3f ) / 0.7f );
			radius = f < 0.3f ? Mix( hole.radius, throat, idMath::Sqrt( f / 0.3f ) ) : Mix( throat, hole.backRadius, out * out );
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
	}
	size += 0.5f;
	frontSize += 0.5f;
	zMin = -HOLE_FRONT;
	zMax = through ? depth + HOLE_FRONT : depth;
}

idBounds idHoleShape::WorldBounds( void ) const {
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < 8; i++ ) {
		bounds.AddPoint( ToWorld( idVec3( i & 1 ? size : -size, i & 2 ? size : -size, i & 4 ? zMax : zMin ) ) );
	}
	return bounds;
}

/*
================
idHoleShape::Touches

Whether a triangle reaches into the box around the hole. It may say yes to one that only comes close.
================
*/
bool idHoleShape::Touches( const idVec3 tri[3] ) const {
	idVec3 p[3];
	for ( int i = 0; i < 3; i++ ) {
		p[i] = ToLocal( tri[i] );
	}
	const float around = SizeUpTo( Max( Max( p[0].z, p[1].z ), p[2].z ) );
	const float limit[3][2] = { { -around, around }, { -around, around }, { zMin, zMax } };
	for ( int a = 0; a < 3; a++ ) {
		if ( ( p[0][a] <= limit[a][0] && p[1][a] <= limit[a][0] && p[2][a] <= limit[a][0] )
			|| ( p[0][a] >= limit[a][1] && p[1][a] >= limit[a][1] && p[2][a] >= limit[a][1] ) ) {
			return false;
		}
	}
	// long triangles pass by diagonally: a circle around the hole must not lie outside of one of the triangle's edges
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
================
idHoleShape::Cut

First a square around the hole is cut out, which keeps the many small pieces near the hole and the rest of a wall in a few
large ones. Then every side of the outline is one wedge between the middle and two corners of the outline.
Returns false, and adds nothing, if the hole passes beside it: the pieces round an earlier hole would multiply otherwise.
================
*/
bool idHoleShape::Cut( const holePoly_t &poly, std::vector<holePoly_t> &out ) const {
	const size_t first = out.size();
	bool hit = false;
	holePoly_t inside = poly, front, back;
	const idVec3 axes[3] = { left, down, dir };
	float last = zMin;
	for ( size_t i = 0; i < poly.size(); i++ ) {
		last = Max( last, ToLocal( poly[i].xyz ).z );
	}
	const float around = SizeUpTo( last );
	const float limit[3][2] = { { -around, around }, { -around, around }, { zMin, zMax } };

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

	// the outline at the depth of this piece
	idVec3 middle = vec3_origin;
	for ( size_t i = 0; i < inside.size(); i++ ) {
		middle += ToLocal( inside[i].xyz );
	}
	const float at = idMath::ClampFloat( 0.0f, 1.0f, middle.z / inside.size() / depth ) * ( HOLE_RINGS - 1 );
	// a wall is flat, its edge must meet the first or last outline of the lining exactly
	const int k = through && at > ( HOLE_RINGS - 1 ) * 0.5f ? HOLE_RINGS - 1 : at < 1.5f ? 0 : idMath::Ftoi( at );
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
================
idHoleShape::SnapRims

The edge of the inside goes where the wall is really drawn, which on a modelled wall is in front of or behind the flat one.
================
*/
void idHoleShape::SnapRims( const std::vector<holeSurface_t> &surfaces ) {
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
================
idHoleShape::Lining

The inside between two of the outlines.
================
*/
srfTriangles_t *idHoleShape::Lining( int firstRing, int lastRing ) const {
	srfTriangles_t *tri = R_AllocStaticTriSurf();
	R_AllocStaticTriSurfVerts( tri, ( lastRing - firstRing ) * sides * 6 );
	R_AllocStaticTriSurfIndexes( tri, ( lastRing - firstRing ) * sides * 6 );
	for ( int k = firstRing; k < lastRing; k++ ) {
		for ( int i = 0; i < sides; i++ ) {
			const int j = ( i + 1 ) % sides;
			const idVec3 quad[4] = { ring[k][i], ring[k][j], ring[k + 1][j], ring[k + 1][i] };
			for ( int half = 0; half < 2; half++ ) {
				const idVec3 corner[3] = { quad[0], quad[half + 1], quad[half + 2] };
				idVec3 n = ( corner[1] - corner[0] ).Cross( corner[2] - corner[0] );
				if ( n.Normalize() < 1e-5f ) {
					continue;	// the bottom of a crater is one point
				}
				// to the middle of the hole, or out of the crater
				const idVec3 mid = ( corner[0] + corner[1] + corner[2] ) * ( 1.0f / 3.0f );
				const bool turn = n * idVec3( -mid.x, -mid.y, through ? 0.0f : -0.4f * depth ) < 0.0f;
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
		}
	}
	return tri;
}

// Around the hole, in the middle of the wall. Larger than the hole, so that nothing at its edge is left out.
void idHoleShape::MiddleWinding( idWinding &w ) const {
	w.Clear();
	for ( int i = 0; i < 8; i++ ) {
		const float a = idMath::TWO_PI * i / 8;
		w += ToWorld( idVec3( size * 1.1f * idMath::Cos( a ), size * 1.1f * idMath::Sin( a ), depth * 0.5f ) );
	}
}

/*
================
idHolePoints

The corners of all pieces of a surface. A modelled wall has hundreds of triangles in the way of a hole, so they are sorted into
squares across it. What lies outside is in the squares at the border.
================
*/
class idHolePoints {
public:
	std::vector<idVec3>			list;

	void						Init( const idVec3 &origin, const idVec3 &left, const idVec3 &down, float size );
	// one place for corners that only rounding keeps apart
	void						Weld( idVec3 &p );
	void						Near( const idBounds &bounds, std::vector<int> &out ) const;

private:
	enum { SQUARES = 24 };

	idVec3						axis[2];
	float						start[2];
	float						scale;
	std::vector<int>			squares[SQUARES][SQUARES];

	int							Square( int a, float d ) const { return idMath::ClampInt( 0, SQUARES - 1, idMath::Ftoi( idMath::Floor( ( d - start[a] ) * scale ) ) ); }
};

void idHolePoints::Init( const idVec3 &origin, const idVec3 &left, const idVec3 &down, float size ) {
	axis[0] = left;
	axis[1] = down;
	start[0] = origin * left - size;
	start[1] = origin * down - size;
	scale = SQUARES / ( 2.0f * size );
}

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
================
AddEdgePoints

Puts the corners of other pieces into the edges that they lie on. Otherwise single pixels between the pieces show what is
behind them, and the texture relief takes every such edge for the end of the wall.
Returns false if there are none.
================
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
================
CopyTris

The surface with some of its triangles exchanged for pieces. The rest was worked out when the level was loaded and is still
right, so it is copied: a hole costs the same in a large room as in a small one, and the light on the wall doesn't change. A
surface that loses everything keeps one empty triangle, because the numbers of the other surfaces must stay.
================
*/
srfTriangles_t *CopyTris( const srfTriangles_t *from, const std::vector<bool> &gone, const std::vector<holePoly_t> &pieces, const std::vector<int> &pieceTris ) {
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
		// round a point in the middle, because some of the corners lie on one line
		const int first = tri->numVerts;
		const int num = (int)pieces[i].size();
		const bool fan = num > 3;
		idDrawVert middle = pieces[i][0];
		for ( int j = 0; j < num; j++ ) {
			tri->verts[tri->numVerts++] = pieces[i][j];
			if ( j ) {
				middle.LerpAll( middle, pieces[i][j], 1.0f / ( j + 1 ) );
			}
		}
		if ( fan ) {
			tri->verts[tri->numVerts++] = middle;
		}
		for ( int j = 0; j < ( fan ? num : 1 ); j++ ) {
			if ( tri->facePlanes ) {
				tri->facePlanes[tri->numIndexes / 3] = from->facePlanes[pieceTris[i]];
			}
			tri->indexes[tri->numIndexes++] = first + ( fan ? num : 0 );
			tri->indexes[tri->numIndexes++] = first + ( fan ? j : 1 );
			tri->indexes[tri->numIndexes++] = first + ( fan ? ( j + 1 ) % num : 2 );
		}
	}
	if ( !tri->numIndexes ) {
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
================
CutSurface

Returns NULL if nothing of it was hit.
================
*/
srfTriangles_t *CutSurface( const idHoleShape &shape, const holeSurface_t &from, const srfTriangles_t *tri ) {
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
	return CopyTris( tri, gone, pieces, pieceTris );
}

// Lists of lit triangles that were made from a surface which is no longer drawn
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

}	// namespace

/*
================
idWallHoles::idWallHoles
================
*/
idWallHoles::idWallHoles( void ) {
	numPortals = 0;
}

/*
================
idWallHoles::KeepOriginal

A restarted level is not read again, it goes on with the models it has.
================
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
================
idWallHoles::OwnModel

The panels of a level share their models, so the one with the hole needs a copy.
================
*/
idRenderModelStatic *idWallHoles::OwnModel( idRenderEntityLocal *def ) {
	idRenderModelStatic *model = static_cast<idRenderModelStatic *>( def->parms.hModel );
	if ( def->worldArea >= 0 || models.FindIndex( model ) >= 0 ) {
		return model;
	}
	idRenderModelStatic *copy = new idRenderModelStatic;
	copy->InitEmpty( va( "_holed_%s", model->Name() ) );
	for ( int i = 0; i < model->surfaces.Num(); i++ ) {
		modelSurface_t surf = model->surfaces[i];
		if ( surf.geometry ) {
			surf.geometry = CopyTris( surf.geometry, std::vector<bool>( surf.geometry->numIndexes / 3, false ), std::vector<holePoly_t>(), std::vector<int>() );
			VK_Relief_CopySurface( model->surfaces[i].geometry, surf.geometry );
		}
		copy->AddSurface( surf );
	}
	copy->bounds = model->bounds;
	models.Append( copy );
	R_FreeEntityDefDerivedData( def, true, true );
	def->parms.hModel = copy;
	def->world->AddEntityRefToArea( def, &def->world->portalAreas[def->wallPanelArea] );
	return copy;
}

/*
================
idWallHoles::AddLining

Like a wall panel it is put into its area directly, because its bounds lie inside the solid wall.
================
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
================
idWallHoles::AddPortal

What lies behind the wall is only drawn, lit and heard if the areas are joined.
================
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
================
RelightThrough

The lights of a level only reach the areas that they were seen to shine into when it was loaded. All others go by their size,
so they are behind the wall already.
Returns how many had to be looked at again.
================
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
================
idWallHoles::Cut
================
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
	const idBounds bounds = shape.WorldBounds();
	const int numAreas = world->BoundsInAreas( bounds.Expand( 1.0f ), areas, 16 );

	// find what the hole touches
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
			for ( int s = 0; s < def->parms.hModel->NumSurfaces(); s++ ) {
				const modelSurface_t *surf = def->parms.hModel->Surface( s );
				const srfTriangles_t *tri = surf->geometry;
				holeSurface_t found;
				found.def = def;
				found.surface = s;
				found.shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
				if ( !tri || !tri->verts || !found.shader ) {
					continue;
				}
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
					holePoly_t poly;
					for ( int j = 0; j < 3; j++ ) {
						idDrawVert v = tri->verts[tri->indexes[i * 3 + j]];
						v.xyz = corner[j];
						v.normal = v.normal * def->parms.axis;
						v.tangents[0] = v.tangents[0] * def->parms.axis;
						v.tangents[1] = v.tangents[1] * def->parms.axis;
						poly.push_back( v );
					}
					found.tris.push_back( i );
					found.polys.push_back( poly );
					numTris++;
				}
				if ( !found.tris.empty() ) {
					surfaces.push_back( found );
				}
			}
		}
	}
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

	shape.SnapRims( surfaces );
	for ( size_t i = 0; i < surfaces.size(); i++ ) {
		idRenderEntityLocal *def = surfaces[i].def;
		srfTriangles_t *cut = CutSurface( shape, surfaces[i], def->parms.hModel->Surface( surfaces[i].surface )->geometry );
		if ( !cut ) {
			continue;
		}
		idRenderModelStatic *model = OwnModel( def );
		srfTriangles_t *old = model->surfaces[surfaces[i].surface].geometry;
		FreeInteractionsOf( def, old );
		VK_Relief_MoveSurface( old, cut );
		if ( def->worldArea >= 0 ) {
			KeepOriginal( model, surfaces[i].surface );
		} else {
			R_FreeStaticTriSurf( old );
		}
		model->surfaces[surfaces[i].surface].geometry = cut;
		def->lastModifiedFrameNum = tr.frameCount;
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
================
idWallHoles::CutPending

A shotgun makes more than a dozen holes at once. Nobody sees that some come a few frames later, but everybody would
feel it if all were cut in one.
================
*/
void idWallHoles::CutPending( idRenderWorldLocal *world ) {
	const double start = Sys_MillisecondsPrecise();
	int done = 0;

	while ( done < pending.Num() && ( !done || pending[done].atOnce || Sys_MillisecondsPrecise() - start < r_holeMsec.GetFloat() ) ) {
		Cut( world, pending[done++] );
	}
	for ( int i = done; i < pending.Num(); i++ ) {
		pending[i - done] = pending[i];
	}
	pending.SetNum( pending.Num() - done, false );
}

/*
================
idWallHoles::Restore
================
*/
void idWallHoles::Restore( idRenderWorldLocal *world ) {
	for ( int i = 0; i < originals.Num(); i++ ) {
		srfTriangles_t *&geometry = originals[i].model->surfaces[originals[i].surface].geometry;
		R_FreeStaticTriSurf( geometry );
		geometry = originals[i].geometry;
	}
	originals.Clear();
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
================
idRenderWorldLocal::CutWallHole
================
*/
void idRenderWorldLocal::CutWallHole( const wallHole_t &hole ) {
	wallHoles.Queue( hole );
}

/*
================
R_CutPendingWallHoles
================
*/
void R_CutPendingWallHoles( void ) {
	for ( int i = 0; i < tr.worlds.Num(); i++ ) {
		tr.worlds[i]->wallHoles.CutPending( tr.worlds[i] );
	}
}
