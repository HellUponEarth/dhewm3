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

	Cuts holes into a skinned mesh, see CarveMesh.h for how it can work without a loss.

	A hole:						idCarveModel::Hole. SplitTri cuts triangles at its edge, Loops finds the rim, CapHole fills it
	A body cut in two:			Split. Where: FindCut at a hole, CutAtLine along a blade
	A limb that bursts:			FitBurst finds the place, Hole and Split do the rest
	A long cut:					PlanSlash, Slash
	A piece that hangs loose:	Chunk
	Its look:					Soften, AddStrands

===============================================================================
*/

#include "sys/platform.h"
#include <algorithm>
#include <vector>
#include "idlib/math/Math.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/bv/Bounds.h"
#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"

#include "renderer/CarveMesh.h"

static const int	MAX_CAP_JOINTS		= 8;		// joints a cap vertex follows at most
static const int	MAX_SUBDIVISIONS	= 6;
static const int	MAX_SMALL_SUBDIVISIONS = 9;		// for a bullet hole in a large triangle
static const float	WELD_DIST			= 0.02f;	// rim points of neighbouring meshes closer than this are one
static const float	FLESH_TILE			= 14.0f;	// units one repeat of the flesh texture covers
static const int	MAX_SKELETON		= 768;		// with the extra joints
static const int	MAX_VERT_WEIGHTS	= 6;		// after a cut
static const float	JOINT_FIELD			= 8.0f;		// turns a joint weight into a distance, see idField::Eval

/*
===============================================================================

	Noise: the same everywhere for the same seed, so a loaded game gets the same wounds

===============================================================================
*/

/*
====================
CarveHash
====================
*/
static float CarveHash( int x, int y, int z, int seed ) {
	unsigned int h = (unsigned int)x * 73856093u ^ (unsigned int)y * 19349663u ^ (unsigned int)z * 83492791u ^ (unsigned int)seed * 2654435761u;
	h ^= h >> 13;
	h *= 1274126177u;
	h ^= h >> 16;
	return ( h & 0xffff ) * ( 2.0f / 65535.0f ) - 1.0f;
}

/*
====================
CarveNoise
====================
*/
static float CarveNoise( const idVec3 &p, int seed ) {
	const float fx = floorf( p.x ), fy = floorf( p.y ), fz = floorf( p.z );
	const int x = (int)fx, y = (int)fy, z = (int)fz;
	float u = p.x - fx, v = p.y - fy, w = p.z - fz;
	u = u * u * ( 3.0f - 2.0f * u );
	v = v * v * ( 3.0f - 2.0f * v );
	w = w * w * ( 3.0f - 2.0f * w );
	float c[2];
	for ( int k = 0; k < 2; k++ ) {
		const float a = CarveHash( x, y, z + k, seed ) + u * ( CarveHash( x + 1, y, z + k, seed ) - CarveHash( x, y, z + k, seed ) );
		const float b = CarveHash( x, y + 1, z + k, seed ) + u * ( CarveHash( x + 1, y + 1, z + k, seed ) - CarveHash( x, y + 1, z + k, seed ) );
		c[k] = a + v * ( b - a );
	}
	return c[0] + w * ( c[1] - c[0] );
}

/*
====================
CarveNoise2
====================
*/
static float CarveNoise2( const idVec3 &p, int seed ) {
	return 0.65f * CarveNoise( p, seed ) + 0.35f * CarveNoise( p * 2.3f, seed + 17 );
}

/*
====================
CarveRag

	Steeper than this, and the wall of a cut would fold over itself.
====================
*/
float CarveRag( const idVec3 &p ) {
	return 0.68f * CarveNoise( p * 0.5f, 977 ) + 0.32f * CarveNoise( p * 1.15f, 978 );
}

static const float	BESIDE_EDGE		= 3.2f;		// for edges that run along a ragged cut without crossing it

/*
===============================================================================

	idCarveModel::idField

	What is removed. Positive = gone, negative = stays, linear enough for a bisection.

===============================================================================
*/

class idCarveModel::idField {
public:
	const carveHole_t *		hole;
	const carveCut_t *		cut;
	bool					keepFar;
	bool					invert;		// everything outside of the shape goes
	idMat3					invAxis;
	idVec3					invExtents;
	float					maxEdge;	// edges near the cut are split until they are shorter
	float					longEdge;	// the same for edges along a slit
	float					nearDist;	// unit space distance that counts as near

							idField( const carveHole_t &h ) {
		hole = &h;
		cut = NULL;
		keepFar = false;
		invert = false;
		invAxis = h.axis.Transpose();
		invExtents.Set( 1.0f / h.extents.x, 1.0f / h.extents.y, 1.0f / h.extents.z );
		const float smallest = Min( h.extents.x, Min( h.extents.y, h.extents.z ) );
		maxEdge = idMath::ClampFloat( 0.6f, 2.5f, smallest * 0.5f );
		nearDist = 1.3f;
		if ( h.noise > BURST_NOISE - 0.01f ) {
			maxEdge = Min( maxEdge, 1.6f );		// or the shreds of its edge are lost
			nearDist = 1.5f;
		}
		if ( h.lobe[0] > 0.0f ) {
			float most = 1.0f;
			for ( int i = 0; i < CARVE_LOBES; i++ ) {
				most = Max( most, h.lobe[i] );
			}
			nearDist *= most;
		}
		// a slit is thin, so only the edges that go across it have to be this short. All of
		// them would be ten thousand triangles per slit.
		longEdge = maxEdge;
		if ( h.extents.z == smallest && h.extents.z * 6.0f < Min( h.extents.x, h.extents.y ) ) {
			longEdge = h.rag != 0.0f ? 1.7f : 2.0f;		// the shreds are about two units long
		}
	}
							idField( const carveCut_t &c, bool keepFarSide ) {
		hole = NULL;
		cut = &c;
		keepFar = keepFarSide;
		invert = false;
		maxEdge = longEdge = c.rag != 0.0f ? 1.5f : 1.75f;
		nearDist = c.rag != 0.0f ? 1.2f : 2.0f;
	}

	idVec3					ToUnit( const idVec3 &p ) const {
		idVec3 l = ( p - hole->center ) * invAxis;
		if ( hole->rag != 0.0f && idMath::Fabs( l.z ) < hole->extents.z * 4.0f + 2.0f ) {
			l.z -= hole->rag * CarveRag( p );
		}
		return idVec3( l.x * invExtents.x, l.y * invExtents.y, l.z * invExtents.z );
	}
	idVec3					FromUnit( const idVec3 &q ) const {
		const idVec3 flat = hole->center + idVec3( q.x * hole->extents.x, q.y * hole->extents.y, q.z * hole->extents.z ) * hole->axis;
		idVec3 p = flat;
		for ( int i = 0; i < 6 && hole->rag != 0.0f; i++ ) {
			p = flat + hole->axis[2] * ( hole->rag * CarveRag( p ) );
		}
		return p;
	}
	// distance of the torn wall along the direction u (unit length), in unit space
	float					Radius( const idVec3 &u ) const {
		float radius = 1.0f + hole->noise * CarveNoise2( u * 2.5f, hole->seed );
		if ( hole->noise > BURST_NOISE - 0.01f ) {
			radius += 0.5f * hole->noise * CarveNoise( u * 5.0f, hole->seed + 7 );		// strips and shreds at the edge
		}
		if ( hole->lobe[0] > 0.0f ) {
			// full effect across the shot, none along it
			radius *= 1.0f + ( hole->Lobe( u.y, u.z ) - 1.0f ) * Min( 1.0f, u.y * u.y + u.z * u.z );
		}
		return radius;
	}

	// over the ragged surface of a cut
	float					Height( const idVec3 &p ) const {
		const float h = cut->Height( p );
		return cut->rag != 0.0f && idMath::Fabs( h ) < 4.0f ? h - cut->rag * CarveRag( p ) : h;
	}

	float					Eval( const idVec3 &p, float wFar, float wOther ) const {
		if ( hole ) {
			const idVec3 q = ToUnit( p );
			const float len = q.Length();
			const float in = len < 1e-4f ? 1.0f : Radius( q * ( 1.0f / len ) ) - len;
			return invert ? -in : in;
		}
		// Which side of the cut. The plane alone would also cut the other arm or a leg that hangs beside the
		// torso, so it only decides for skin that follows the cut bone's own joint. Skin that follows the
		// joints below the cut is always on the far side, any other skin always on the near side.
		float h = Height( p );
		// a blade leaves a smooth cut, and the flesh on both sides of its slits is there already
		if ( cut->rag == 0.0f || idMath::Fabs( h ) < 4.0f ) {
			h += ( cut->numLine ? 0.15f : 0.7f ) * CarveNoise2( p * 0.8f, cut->seed );
		}
		const float farSide = Max( JOINT_FIELD * ( wFar - 0.5f ), Min( h, JOINT_FIELD * ( 0.5f - wOther ) ) );
		return keepFar ? -farSide : farSide;
	}

	// what NeedsSplit wants to know about a point: a vertex is part of many edges, and the noise takes time
	idVec3					Place( const idVec3 &p ) const {
		return hole ? ToUnit( p ) : idVec3( Height( p ), 0.0f, 0.0f );
	}

	// A hole can be smaller than the triangle it is in and touch none of its edges. Where in there is its middle?
	bool					Inside( const idVec3 &qa, const idVec3 &qb, const idVec3 &qc, float &b, float &c ) const {
		if ( !hole || hole->rag != 0.0f ) {
			return false;
		}
		const idVec3 e1 = qb - qa, e2 = qc - qa, n = e1.Cross( e2 );
		const float area = n.LengthSqr();
		if ( area < 1e-8f || Square( qa * n ) >= nearDist * nearDist * area ) {
			return false;
		}
		b = -( qa.Cross( e2 ) * n ) / area;
		c = -( e1.Cross( qa ) * n ) / area;
		return b > 0.01f && c > 0.01f && b + c < 0.99f;
	}

	bool					NeedsSplit( const idVec3 &a, const idVec3 &b, const idVec3 &qa, const idVec3 &qb, float wFar, float wOther ) const {
		const float length = ( b - a ).LengthSqr();
		if ( length < maxEdge * maxEdge ) {
			return false;
		}
		if ( hole ) {
			const idVec3 qd = qb - qa;
			// along the slit as it runs, not along its middle, or the walls of a ragged one
			// would be split again and again by the slits after it
			if ( longEdge > maxEdge && idMath::Fabs( qd.z ) * hole->extents.z < maxEdge ) {
				// one that stays outside, on one side of it, only follows the walls that are there already
				const bool beside = hole->rag != 0.0f && qa.z * qb.z > 0.0f && qa.LengthSqr() > 1.0f && qb.LengthSqr() > 1.0f;
				if ( length < Square( beside ? BESIDE_EDGE : longEdge ) ) {
					return false;
				}
			}
			const float t = idMath::ClampFloat( 0.0f, 1.0f, -( qa * qd ) / Max( qd.LengthSqr(), 1e-6f ) );
			return ( qa + qd * t ).LengthSqr() < nearDist * nearDist;
		}
		if ( wOther > 0.75f ) {
			return false;
		}
		const float ha = qa.x, hb = qb.x;
		if ( cut->rag != 0.0f && ha * hb > 0.0f && idMath::Fabs( ha - hb ) < 0.7f && length < Square( BESIDE_EDGE ) ) {
			return false;		// the wall of a slit that is there already
		}
		return Min( idMath::Fabs( ha ), idMath::Fabs( hb ) ) < nearDist || ha * hb < 0.0f;
	}
};

/*
===============================================================================

	idCarveMesh

===============================================================================
*/

/*
====================
idCarveMesh::idCarveMesh
====================
*/
idCarveMesh::idCarveMesh( void ) {
	shader = NULL;
	kind = CARVE_SKIN;
	capped = true;
	whole = CARVE_WHOLE_NO;
	touched = false;
	sourceMesh = -1;
	// the default granularity of 16 would copy the arrays hundreds of times while a mesh is cut
	st.SetGranularity( 2048 );
	firstWeight.SetGranularity( 2048 );
	weights.SetGranularity( 8192 );
	tris.SetGranularity( 8192 );
}

/*
====================
idCarveMesh::AddVert
====================
*/
int idCarveMesh::AddVert( const idVec2 &uv, const carveWeight_t *w, int numWeights ) {
	if ( firstWeight.Num() == 0 ) {
		firstWeight.Append( 0 );
	}
	const int index = st.Append( uv );
	for ( int i = 0; i < numWeights; i++ ) {
		weights.Append( w[i] );
	}
	firstWeight.Append( weights.Num() );
	return index;
}

/*
====================
AddWeight

	Adds w to the list, joining it with an entry of the same joint: ( a * wa + b * wb ) stays exact
====================
*/
static void AddWeight( idList<carveWeight_t> &list, const carveWeight_t &w, float scale ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[i].joint == w.joint ) {
			list[i].sw += w.sw * scale;
			return;
		}
	}
	carveWeight_t n;
	n.joint = w.joint;
	n.sw = w.sw * scale;
	list.Append( n );
}

/*
====================
LerpVert

	The point at fraction t of the edge a -> b, as a vertex of its own
====================
*/
static int LerpVert( idCarveMesh &mesh, int a, int b, float t ) {
	idList<carveWeight_t> list;
	for ( int i = mesh.firstWeight[a]; i < mesh.firstWeight[a + 1]; i++ ) {
		AddWeight( list, mesh.weights[i], 1.0f - t );
	}
	for ( int i = mesh.firstWeight[b]; i < mesh.firstWeight[b + 1]; i++ ) {
		AddWeight( list, mesh.weights[i], t );
	}
	const idVec2 uv = mesh.st[a] + ( mesh.st[b] - mesh.st[a] ) * t;
	return mesh.AddVert( uv, list.Ptr(), list.Num() );
}

/*
====================
EdgeKey
====================
*/
static int EdgeKey( int a, int b ) {
	return (int)( ( (unsigned int)a * 2654435761u ^ (unsigned int)b * 1274126177u ) >> 12 );
}

/*
===============================================================================

	idEdgeVerts

	New vertexes on edges, found again by the edge's two ends

===============================================================================
*/

class idEdgeVerts {
public:
					idEdgeVerts( void ) : hash( 4096, 2048 ) {
		edges.SetGranularity( 2048 );
	}
	int				Find( int a, int b ) const {
		for ( int i = hash.First( Key( a, b ) ); i != -1; i = hash.Next( i ) ) {
			if ( edges[i].a == Min( a, b ) && edges[i].b == Max( a, b ) ) {
				return edges[i].vert;
			}
		}
		return -1;
	}
	void			Add( int a, int b, int vert ) {
		edge_t e;
		e.a = Min( a, b );
		e.b = Max( a, b );
		e.vert = vert;
		hash.Add( Key( a, b ), edges.Append( e ) );
	}
private:
	typedef struct edge_s { int a, b, vert; } edge_t;
	idList<edge_t>	edges;
	idHashIndex		hash;
	static int		Key( int a, int b ) { return EdgeKey( Min( a, b ), Max( a, b ) ); }
};

/*
====================
PosLess

	Edges shared by two meshes (or by the two sides of a texture seam) have to be treated in the same direction
====================
*/
static bool PosLess( const idVec3 &a, const idVec3 &b ) {
	if ( a.x != b.x ) {
		return a.x < b.x;
	}
	if ( a.y != b.y ) {
		return a.y < b.y;
	}
	return a.z < b.z;
}

/*
====================
SplitTri

	Cuts the triangle v at the middles m of num of its edges ( edge i runs from v[i] to v[i + 1], -1 = whole )
====================
*/
static void SplitTri( const int v[3], const int m[3], int num, idList<int> &out ) {
	int n[12] = { v[0], v[1], v[2] };
	if ( num == 3 ) {
		const int all[12] = { v[0], m[0], m[2], m[0], v[1], m[1], m[2], m[1], v[2], m[0], m[1], m[2] };
		memcpy( n, all, sizeof( n ) );
	} else if ( num > 0 ) {
		// turn the triangle so that the split edges come first
		int r = 0;
		while ( num == 1 ? m[r] < 0 : m[( r + 2 ) % 3] >= 0 ) {
			r++;
		}
		const int a = v[r], b = v[( r + 1 ) % 3], c = v[( r + 2 ) % 3];
		const int ab = m[r], bc = m[( r + 1 ) % 3];
		if ( num == 1 ) {
			const int one[6] = { a, ab, c, ab, b, c };
			memcpy( n, one, sizeof( one ) );
		} else {
			const int two[9] = { ab, b, bc, a, ab, bc, a, bc, c };
			memcpy( n, two, sizeof( two ) );
		}
	}
	for ( int i = 0; i < 3 * ( num + 1 ); i++ ) {
		out.Append( n[i] );
	}
}

/*
===============================================================================

	idCarveModel

===============================================================================
*/

/*
====================
idCarveModel::~idCarveModel
====================
*/
idCarveModel::~idCarveModel( void ) {
	meshes.DeleteContents( true );
}

/*
====================
idCarveModel::VertPos
====================
*/
idVec3 idCarveModel::VertPos( const idCarveMesh &mesh, int vert ) const {
	idVec3 p( 0.0f, 0.0f, 0.0f );
	for ( int i = mesh.firstWeight[vert]; i < mesh.firstWeight[vert + 1]; i++ ) {
		const carveWeight_t &w = mesh.weights[i];
		p += w.sw.ToVec3() * jointAxis[w.joint] + jointOrigin[w.joint] * w.sw.w;
	}
	return p;
}

/*
====================
idCarveModel::JointMask

	The joint and everything below it. Parents come before their children in an MD5 skeleton.
====================
*/
void idCarveModel::JointMask( int joint, idList<byte> &mask ) const {
	mask.SetNum( jointParent.Num() );
	for ( int i = 0; i < jointParent.Num(); i++ ) {
		mask[i] = ( i == joint || ( jointParent[i] >= 0 && mask[ jointParent[i] ] ) ) ? 1 : 0;
	}
}

/*
====================
idCarveModel::CutMask

	For every joint: 0 = its skin is cut, 1 = far side, 2 = near side
====================
*/
void idCarveModel::CutMask( const carveCut_t &cut, idList<byte> &mask ) const {
	if ( cut.numLine == 0 ) {
		JointMask( cut.child, mask );
	} else {
		mask.SetNum( jointParent.Num() );
	}
	for ( int j = 0; j < jointParent.Num(); j++ ) {
		const int base = Base( j );
		if ( cut.numLine > 0 ) {
			mask[j] = cut.side[base] > 0 ? 1 : cut.side[base] < 0 ? 2 : 0;
		} else if ( !mask[j] && base != cut.joint ) {	// Base
			mask[j] = 2;
		}
	}
}

/*
====================
idCarveModel::CutWeights
====================
*/
void idCarveModel::CutWeights( const idCarveMesh &mesh, const idList<byte> &mask, idList<float> &wFar, idList<float> &wOther ) const {
	wFar.SetNum( mesh.NumVerts() );
	wOther.SetNum( mesh.NumVerts() );
	for ( int v = 0; v < mesh.NumVerts(); v++ ) {
		float f = 0.0f, o = 0.0f;
		for ( int i = mesh.firstWeight[v]; i < mesh.firstWeight[v + 1]; i++ ) {
			const byte side = mask[ mesh.weights[i].joint ];
			if ( side == 1 ) {
				f += mesh.weights[i].sw.w;
			} else if ( side == 2 ) {
				o += mesh.weights[i].sw.w;
			}
		}
		wFar[v] = f;
		wOther[v] = o;
	}
}

/*
====================
idCarveModel::Subdivide

	Monster triangles can be larger than a bullet hole. Edges near the cut are halved until the rim has enough
	points. Whether an edge is split depends on the edge alone, so both triangles at it agree and no gap opens.
====================
*/
void idCarveModel::Subdivide( idCarveMesh &mesh, idList<idVec3> &pos, idList<float> &wFar, idList<float> &wOther, const idField &field ) {
	const bool haveWeights = wFar.Num() > 0;
	idList<int> out;
	out.SetGranularity( 8192 );
	idList<idVec3> place;
	place.SetNum( pos.Num() );
	place.SetGranularity( 2048 );
	for ( int v = 0; v < pos.Num(); v++ ) {
		place[v] = field.Place( pos[v] );
	}

	const int most = field.hole && field.maxEdge < 1.0f ? MAX_SMALL_SUBDIVISIONS : MAX_SUBDIVISIONS;
	for ( int pass = 0; pass < most; pass++ ) {
		idEdgeVerts edgeVerts;
		out.SetNum( 0, false );
		bool split = false;
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			const int v[3] = { mesh.tris[t], mesh.tris[t + 1], mesh.tris[t + 2] };
			int m[3];
			int num = 0;
			for ( int e = 0; e < 3; e++ ) {
				const int a = v[e], b = v[( e + 1 ) % 3];
				m[e] = -1;
				const float f = haveWeights ? Max( wFar[a], wFar[b] ) : 0.0f;
				const float o = haveWeights ? Min( wOther[a], wOther[b] ) : 0.0f;
				if ( !field.NeedsSplit( pos[a], pos[b], place[a], place[b], f, o ) ) {
					continue;
				}
				m[e] = edgeVerts.Find( a, b );
				if ( m[e] < 0 ) {
					m[e] = LerpVert( mesh, a, b, 0.5f );
					pos.Append( ( pos[a] + pos[b] ) * 0.5f );
					place.Append( field.Place( pos[ pos.Num() - 1 ] ) );
					if ( haveWeights ) {
						wFar.Append( ( wFar[a] + wFar[b] ) * 0.5f );
						wOther.Append( ( wOther[a] + wOther[b] ) * 0.5f );
					}
					edgeVerts.Add( a, b, m[e] );
				}
				num++;
			}
			float b, c;
			if ( num == 0 && field.Inside( place[v[0]], place[v[1]], place[v[2]], b, c ) && ( pos[v[1]] - pos[v[0]] ).LengthSqr() + ( pos[v[2]] - pos[v[0]] ).LengthSqr() > 2.0f * Square( field.maxEdge ) ) {
				// a corner in there: the neighbours don't notice, and the next pass has edges to split
				const int side = LerpVert( mesh, v[0], v[1], b / ( 1.0f - c ) );
				const int middle = LerpVert( mesh, side, v[2], c );
				for ( int i = 0; i < 2; i++ ) {
					const float t = i ? c : b / ( 1.0f - c );
					const int from = i ? side : v[0], to = i ? v[2] : v[1];
					pos.Append( pos[from] + ( pos[to] - pos[from] ) * t );
					place.Append( field.Place( pos[ pos.Num() - 1 ] ) );
					if ( haveWeights ) {
						wFar.Append( wFar[from] + ( wFar[to] - wFar[from] ) * t );
						wOther.Append( wOther[from] + ( wOther[to] - wOther[from] ) * t );
					}
				}
				for ( int e = 0; e < 3; e++ ) {
					out.Append( v[e] );
					out.Append( v[( e + 1 ) % 3] );
					out.Append( middle );
				}
				split = true;
				continue;
			}
			SplitTri( v, m, num, out );
			split |= num > 0;
		}
		if ( !split ) {
			break;
		}
		mesh.touched = true;
		mesh.tris = out;
		mesh.tris.SetGranularity( 8192 );
	}
}

/*
====================
idCarveModel::CutWhole

	For meshes that only work whole: a quad, or the entire mesh, goes when its middle is gone. The vertexes that are
	left keep their order, which the renderer's sprites depend on.
====================
*/
bool idCarveModel::CutWhole( idCarveMesh &mesh, const idList<idVec3> &pos, const idList<float> &wFar, const idList<float> &wOther, const idField &field ) const {
	const int numVerts = mesh.NumVerts();
	if ( mesh.whole == CARVE_WHOLE_TRIS ) {
		int left = 0;
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			const int a = mesh.tris[t], b = mesh.tris[t + 1], c = mesh.tris[t + 2];
			const float third = 1.0f / 3.0f;
			if ( field.Eval( ( pos[a] + pos[b] + pos[c] ) * third, field.cut ? ( wFar[a] + wFar[b] + wFar[c] ) * third : 0.0f,
					field.cut ? ( wOther[a] + wOther[b] + wOther[c] ) * third : 0.0f ) > 0.0f ) {
				continue;
			}
			mesh.tris[left++] = a;
			mesh.tris[left++] = b;
			mesh.tris[left++] = c;
		}
		if ( left == mesh.tris.Num() ) {
			return false;
		}
		mesh.tris.SetNum( left, false );
		mesh.touched = true;
		return true;
	}
	bool quads = mesh.whole == CARVE_WHOLE_QUADS && ( numVerts & 3 ) == 0 && mesh.tris.Num() == numVerts / 4 * 6;
	for ( int t = 0; t < mesh.tris.Num() && quads; t += 3 ) {
		quads = mesh.tris[t] / 4 == mesh.tris[t + 1] / 4 && mesh.tris[t] / 4 == mesh.tris[t + 2] / 4;
	}
	// the single triangles of an eyeball point far out of the head: its middle is that of the vertexes that
	// several triangles share
	idList<int> uses;
	uses.SetNum( numVerts );
	for ( int v = 0; v < numVerts; v++ ) {
		uses[v] = 0;
	}
	int most = 0;
	for ( int i = 0; i < mesh.tris.Num(); i++ ) {
		most = Max( most, ++uses[ mesh.tris[i] ] );
	}
	const int size = quads ? 4 : numVerts;
	const int numParts = quads ? numVerts / 4 : 1;
	idList<byte> gone;
	gone.SetNum( numParts );
	bool any = false;
	for ( int p = 0; p < numParts; p++ ) {
		idVec3 middle( 0.0f, 0.0f, 0.0f );
		float f = 0.0f, o = 0.0f;
		int num = 0;
		for ( int v = p * size; v < ( p + 1 ) * size; v++ ) {
			if ( !quads && uses[v] < Min( most, 2 ) ) {
				continue;
			}
			middle += pos[v];
			if ( field.cut ) {
				f += wFar[v];
				o += wOther[v];
			}
			num++;
		}
		gone[p] = 0;
		if ( num > 0 ) {
			const float share = 1.0f / num;
			gone[p] = field.Eval( middle * share, f * share, o * share ) > 0.0f;
		}
		any |= gone[p] != 0;
	}
	if ( !any ) {
		return false;
	}

	// Compact would number the vertexes in the order the triangles use them
	idCarveMesh old;
	old.st = mesh.st;
	old.firstWeight = mesh.firstWeight;
	old.weights = mesh.weights;
	old.tris = mesh.tris;
	mesh.st.SetNum( 0, false );
	mesh.firstWeight.SetNum( 0, false );
	mesh.firstWeight.Append( 0 );
	mesh.weights.SetNum( 0, false );
	mesh.tris.SetNum( 0, false );
	idList<int> remap;
	remap.SetNum( numVerts );
	for ( int v = 0; v < numVerts; v++ ) {
		remap[v] = -1;
		if ( !gone[v / size] ) {
			remap[v] = mesh.AddVert( old.st[v], &old.weights[ old.firstWeight[v] ], old.firstWeight[v + 1] - old.firstWeight[v] );
		}
	}
	for ( int i = 0; i < old.tris.Num(); i++ ) {
		if ( remap[ old.tris[i] ] >= 0 ) {
			mesh.tris.Append( remap[ old.tris[i] ] );
		}
	}
	mesh.touched = true;
	return true;
}

/*
====================
idCarveModel::Cut

	Removes everything the field says is gone. Triangles across the border are clipped; their new edges are
	returned as segments ( pairs of indexes in points ) that run in the direction of the triangle that stays.
====================
*/
bool idCarveModel::Cut( const idField &field, idList<capPoint_t> &points, idList<int> &segments ) {
	idList<byte> farMask;
	if ( field.cut ) {
		CutMask( *field.cut, farMask );
	}
	idHashIndex weld( 1024, 1024 );
	points.SetGranularity( 512 );
	segments.SetGranularity( 1024 );
	bool changed = false;

	for ( int m = 0; m < meshes.Num(); m++ ) {
		idCarveMesh &mesh = *meshes[m];
		if ( mesh.tris.Num() == 0 ) {
			continue;
		}
		idList<idVec3> pos;
		idList<float> wFar, wOther;
		pos.SetNum( mesh.NumVerts() );
		pos.SetGranularity( 2048 );
		idBounds bounds;
		bounds.Clear();
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			// rounded, so the copies of a vertex on both sides of a seam take the same decisions
			const idVec3 p = VertPos( mesh, v );
			pos[v].Set( floorf( p.x * 512.0f + 0.5f ) / 512.0f, floorf( p.y * 512.0f + 0.5f ) / 512.0f, floorf( p.z * 512.0f + 0.5f ) / 512.0f );
			bounds.AddPoint( pos[v] );
		}
		if ( field.hole ) {
			const float reach = field.hole->extents.Length() * Max( 1.3f, field.nearDist ) + idMath::Fabs( field.hole->rag );
			if ( !bounds.IntersectsBounds( idBounds( field.hole->center ).Expand( reach ) ) ) {
				if ( field.invert ) {
					mesh.tris.SetNum( 0, false );
					mesh.touched = true;
				}
				continue;
			}
		} else {
			wFar.SetGranularity( 2048 );
			wOther.SetGranularity( 2048 );
			CutWeights( mesh, farMask, wFar, wOther );
			for ( int v = 0; v < mesh.NumVerts(); v++ ) {
				wFar[v] = floorf( wFar[v] * 256.0f + 0.5f ) / 256.0f;
				wOther[v] = floorf( wOther[v] * 256.0f + 0.5f ) / 256.0f;
			}
		}

		if ( mesh.whole != CARVE_WHOLE_NO ) {
			changed |= CutWhole( mesh, pos, wFar, wOther, field );
			continue;
		}
		Subdivide( mesh, pos, wFar, wOther, field );

		const int numVerts = mesh.NumVerts();
		idList<float> f;
		f.SetNum( numVerts );
		bool any = false;
		for ( int v = 0; v < numVerts; v++ ) {
			f[v] = field.Eval( pos[v], field.cut ? wFar[v] : 0.0f, field.cut ? wOther[v] : 0.0f );
			any |= f[v] > 0.0f;
		}
		if ( !any ) {
			continue;
		}
		changed = true;
		mesh.touched = true;

		idEdgeVerts edgeVerts;
		idList<int> out;
		out.SetGranularity( 8192 );
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			const int v[3] = { mesh.tris[t], mesh.tris[t + 1], mesh.tris[t + 2] };
			const int gone = ( f[v[0]] > 0.0f ) + ( f[v[1]] > 0.0f ) + ( f[v[2]] > 0.0f );
			if ( gone == 3 ) {
				continue;
			}
			if ( gone == 0 ) {
				out.Append( v[0] ); out.Append( v[1] ); out.Append( v[2] );
				continue;
			}
			int poly[4], numPoly = 0;
			int rim[2] = { -1, -1 };	// leaves the body, enters it again
			for ( int e = 0; e < 3; e++ ) {
				const int a = v[e], b = v[( e + 1 ) % 3];
				if ( f[a] <= 0.0f ) {
					poly[numPoly++] = a;
				}
				if ( ( f[a] > 0.0f ) == ( f[b] > 0.0f ) ) {
					continue;
				}
				int n = edgeVerts.Find( a, b );
				if ( n < 0 ) {
					const bool swap = PosLess( pos[b], pos[a] );
					const int s = swap ? b : a, d = swap ? a : b;
					float lo = 0.0f, hi = 1.0f;
					const bool startGone = f[s] > 0.0f;
					for ( int i = 0; i < 14; i++ ) {
						const float mid = ( lo + hi ) * 0.5f;
						const float value = field.Eval( pos[s] + ( pos[d] - pos[s] ) * mid,
							field.cut ? wFar[s] + ( wFar[d] - wFar[s] ) * mid : 0.0f, field.cut ? wOther[s] + ( wOther[d] - wOther[s] ) * mid : 0.0f );
						if ( ( value > 0.0f ) == startGone ) {
							lo = mid;
						} else {
							hi = mid;
						}
					}
					const float frac = ( lo + hi ) * 0.5f;
					n = LerpVert( mesh, s, d, frac );
					pos.Append( pos[s] + ( pos[d] - pos[s] ) * frac );
					edgeVerts.Add( a, b, n );
				}
				poly[numPoly++] = n;
				rim[ f[a] <= 0.0f ? 0 : 1 ] = n;
			}
			for ( int i = 2; i < numPoly; i++ ) {
				out.Append( poly[0] ); out.Append( poly[i - 1] ); out.Append( poly[i] );
			}
			if ( !mesh.capped || rim[0] < 0 || rim[1] < 0 ) {
				continue;
			}
			int id[2];
			for ( int i = 0; i < 2; i++ ) {
				const idVec3 &p = pos[ rim[i] ];
				const int cell = (int)floorf( p.x * 4.0f );
				id[i] = -1;
				for ( int c = -1; c <= 1 && id[i] < 0; c++ ) {
					for ( int h = weld.First( ( cell + c ) & 0xffff ); h != -1; h = weld.Next( h ) ) {
						if ( ( points[h].pos - p ).LengthSqr() < WELD_DIST * WELD_DIST ) {
							id[i] = h;
							break;
						}
					}
				}
				if ( id[i] < 0 ) {
					capPoint_t point;
					point.pos = p;
					point.mesh = m;
					point.vert = rim[i];
					id[i] = points.Append( point );
					weld.Add( cell & 0xffff, id[i] );
				}
			}
			if ( id[0] != id[1] ) {
				segments.Append( id[0] );
				segments.Append( id[1] );
			}
		}
		mesh.tris = out;
		mesh.tris.SetGranularity( 8192 );
	}
	return changed;
}

/*
====================
idCarveModel::Loops

	Joins the segments into closed loops. A sheet with a front and a back side cancels itself out. Where the
	model has an open border (sleeves, meshes that end inside another one) the loop is closed straight across.
====================
*/
void idCarveModel::Loops( const idList<capPoint_t> &points, const idList<int> &segments, idList<int> &loopStart, idList<int> &loopPoints ) const {
	const int numSegs = segments.Num() / 2;
	idList<byte> used;
	idList<int> head, next, incoming;
	used.SetNum( numSegs );
	next.SetNum( numSegs );
	head.SetNum( points.Num() );
	incoming.SetNum( points.Num() );
	for ( int i = 0; i < points.Num(); i++ ) {
		head[i] = -1;
		incoming[i] = 0;
	}
	for ( int i = 0; i < numSegs; i++ ) {
		used[i] = 0;
		next[i] = head[ segments[i * 2] ];
		head[ segments[i * 2] ] = i;
	}
	for ( int i = 0; i < numSegs; i++ ) {
		if ( used[i] ) {
			continue;
		}
		for ( int j = head[ segments[i * 2 + 1] ]; j != -1; j = next[j] ) {
			if ( !used[j] && j != i && segments[j * 2 + 1] == segments[i * 2] ) {
				used[i] = used[j] = 1;
				break;
			}
		}
	}
	for ( int i = 0; i < numSegs; i++ ) {
		if ( !used[i] ) {
			incoming[ segments[i * 2 + 1] ]++;
		}
	}
	loopStart.SetNum( 0, false );
	loopPoints.SetNum( 0, false );
	loopPoints.SetGranularity( 512 );
	// open chains first, from their start
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < numSegs; i++ ) {
			if ( used[i] || ( pass == 0 && incoming[ segments[i * 2] ] > 0 ) ) {
				continue;
			}
			const int begin = loopPoints.Num();
			const int first = segments[i * 2];
			loopPoints.Append( first );
			for ( int s = i; s != -1; ) {
				used[s] = 1;
				const int end = segments[s * 2 + 1];
				if ( end == first ) {
					break;
				}
				loopPoints.Append( end );
				for ( s = head[end]; s != -1 && used[s]; s = next[s] ) {
				}
			}
			if ( loopPoints.Num() - begin < 3 ) {
				loopPoints.SetNum( begin, false );
			} else {
				loopStart.Append( begin );
			}
		}
	}
	loopStart.Append( loopPoints.Num() );
}

/*
====================
idCarveModel::FleshMesh
====================
*/
idCarveMesh *idCarveModel::FleshMesh( int kind, int look ) {
	const carveLook_t &wound = looks[ look > 0 && look < MAX_CARVE_LOOKS ? look : 0 ];
	const idMaterial *shader = kind == CARVE_RIM ? wound.rim : wound.inside ? wound.inside : fleshShader;
	for ( int i = 0; i < meshes.Num(); i++ ) {
		if ( meshes[i]->kind == kind && meshes[i]->shader == shader ) {
			meshes[i]->touched = true;
			return meshes[i];
		}
	}
	idCarveMesh *mesh = new idCarveMesh;
	mesh->kind = kind;
	mesh->shader = shader;
	mesh->capped = kind != CARVE_RIM;
	mesh->touched = true;
	mesh->firstWeight.Append( 0 );
	meshes.Append( mesh );
	return mesh;
}

/*
====================
idCarveModel::DominantJoint
====================
*/
int idCarveModel::DominantJoint( const capPoint_t &point ) const {
	const idCarveMesh &mesh = *meshes[point.mesh];
	int best = mesh.firstWeight[point.vert];
	for ( int i = best + 1; i < mesh.firstWeight[point.vert + 1]; i++ ) {
		if ( mesh.weights[i].sw.w > mesh.weights[best].sw.w ) {
			best = i;
		}
	}
	return mesh.weights[best].joint;
}

/*
===============================================================================

	Caps

===============================================================================
*/

/*
===============================================================================

	idJointBlend

	Which joints a point of the flesh follows, without the offsets

===============================================================================
*/

class idJointBlend {
public:
	int		num;
	int		joint[MAX_CAP_JOINTS];
	float	weight[MAX_CAP_JOINTS];

			idJointBlend( void ) { num = 0; }

	void	Add( int j, float w ) {
		if ( w <= 0.0f ) {
			return;
		}
		int smallest = 0;
		for ( int i = 0; i < num; i++ ) {
			if ( joint[i] == j ) {
				weight[i] += w;
				return;
			}
			if ( weight[i] < weight[smallest] ) {
				smallest = i;
			}
		}
		if ( num < MAX_CAP_JOINTS ) {
			joint[num] = j;
			weight[num++] = w;
		} else if ( weight[smallest] < w ) {
			joint[smallest] = j;
			weight[smallest] = w;
		}
	}
	void	AddBlend( const idJointBlend &b, float scale ) {
		for ( int i = 0; i < b.num; i++ ) {
			Add( b.joint[i], b.weight[i] * scale );
		}
	}
};

/*
====================
AddBlendVert

	Adds a vertex at the bind pose position p that follows the joints of the blend
====================
*/
static int AddBlendVert( const idCarveModel &model, idCarveMesh &mesh, const idVec3 &p, const idVec2 &uv, const idJointBlend &blend ) {
	carveWeight_t w[MAX_CAP_JOINTS];
	float total = 0.0f;
	for ( int i = 0; i < blend.num; i++ ) {
		total += blend.weight[i];
	}
	const float scale = total > 1e-6f ? 1.0f / total : 1.0f;
	for ( int i = 0; i < blend.num; i++ ) {
		const int j = blend.joint[i];
		const float weight = blend.weight[i] * scale;
		w[i].joint = j;
		w[i].sw.ToVec3() = ( ( p - model.jointOrigin[j] ) * model.jointAxis[j].Transpose() ) * weight;
		w[i].sw.w = weight;
	}
	return mesh.AddVert( uv, w, blend.num );
}

/*
====================
AddTri
====================
*/
static void AddTri( idCarveMesh &mesh, int a, int b, int c ) {
	if ( a != b && b != c && a != c ) {
		mesh.tris.Append( a );
		mesh.tris.Append( b );
		mesh.tris.Append( c );
	}
}

/*
===============================================================================

	Flat triangulation of a cap: polygons with holes, filled with evenly spread points

===============================================================================
*/

/*
====================
Area2
====================
*/
static float Area2( const idVec2 &a, const idVec2 &b, const idVec2 &c ) {
	return ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x );
}

/*
====================
LoopArea2
====================
*/
static float LoopArea2( const idVec2 *p, int num ) {
	float area = 0.0f;
	for ( int i = 0; i < num; i++ ) {
		const idVec2 &a = p[i], &b = p[( i + 1 ) % num];
		area += a.x * b.y - a.y * b.x;
	}
	return area * 0.5f;
}

/*
====================
InLoop2
====================
*/
static bool InLoop2( const idVec2 *p, int num, const idVec2 &q ) {
	bool in = false;
	for ( int i = 0, j = num - 1; i < num; j = i++ ) {
		if ( ( p[i].y > q.y ) != ( p[j].y > q.y ) && q.x < ( p[j].x - p[i].x ) * ( q.y - p[i].y ) / ( p[j].y - p[i].y ) + p[i].x ) {
			in = !in;
		}
	}
	return in;
}

/*
===============================================================================

	idCapPatch

	Closes a hole in the plane of a cut: takes the loops of its rim and makes triangles.

===============================================================================
*/

class idCapPatch {
public:
	idList<idVec2>	p;	// the rim points come first, in the order they were added
	idList<int>	loopStart;	// first point of every loop, and the end of the last
	idList<int>	tris;	// counter clockwise

				idCapPatch( void ) {
		p.SetGranularity( 1024 );
		tris.SetGranularity( 4096 );
		loopStart.Append( 0 );
	}
	int			LoopNum( int l ) const { return loopStart[l + 1] - loopStart[l]; }
	float		LoopArea( int l ) const { return LoopArea2( &p[ loopStart[l] ], LoopNum( l ) ); }

	// Loops that run counter clockwise are filled, loops that run the other way are holes in them. A loop
	// that is a hole in nothing is returned in left.
	void		Fill( float maxEdge, idList<int> *left ) {
		const int numLoops = loopStart.Num() - 1;
		idList<int> owner;
		owner.SetNum( numLoops );
		for ( int l = 0; l < numLoops; l++ ) {
			owner[l] = -1;
			if ( LoopArea( l ) >= 0.0f ) {
				continue;
			}
			float best = idMath::INFINITY;
			for ( int o = 0; o < numLoops; o++ ) {
				const float area = LoopArea( o );
				if ( area > 0.0f && area < best && InLoop2( &p[ loopStart[o] ], LoopNum( o ), p[ loopStart[l] ] ) ) {
					best = area;
					owner[l] = o;
				}
			}
			if ( owner[l] < 0 && left ) {
				left->Append( l );
			}
		}
		for ( int l = 0; l < numLoops; l++ ) {
			if ( LoopArea( l ) < 0.0f ) {
				continue;
			}
			idList<int> poly;
			poly.SetGranularity( 512 );
			for ( int i = loopStart[l]; i < loopStart[l + 1]; i++ ) {
				poly.Append( i );
			}
			// a hole becomes part of the outline through a bridge between the two closest points
			for ( ; ; ) {
				float best = idMath::INFINITY;
				int hl = -1, hv = 0, pv = 0;
				for ( int h = 0; h < numLoops; h++ ) {
					if ( owner[h] != l ) {
						continue;
					}
					for ( int i = loopStart[h]; i < loopStart[h + 1]; i++ ) {
						for ( int j = 0; j < poly.Num(); j++ ) {
							const float d = ( p[i] - p[ poly[j] ] ).LengthSqr();
							if ( d < best ) {
								best = d;
								hl = h;
								hv = i;
								pv = j;
							}
						}
					}
				}
				if ( hl < 0 ) {
					break;
				}
				owner[hl] = -1;
				const int num = LoopNum( hl );
				idList<int> joined;
				joined.SetGranularity( 512 );
				for ( int i = 0; i <= pv; i++ ) {
					joined.Append( poly[i] );
				}
				for ( int i = 0; i <= num; i++ ) {
					joined.Append( loopStart[hl] + ( hv - loopStart[hl] + i ) % num );
				}
				for ( int i = pv; i < poly.Num(); i++ ) {
					joined.Append( poly[i] );
				}
				poly = joined;
				poly.SetGranularity( 512 );
			}
			ClipEars( poly );
		}
		Flip( 8 );
		for ( int pass = 0; pass < 5 && Refine( maxEdge ); pass++ ) {
			Flip( 3 );
		}
	}

private:
	void		ClipEars( idList<int> &poly ) {
		int i = 0, tried = 0;
		while ( poly.Num() > 3 ) {
			const int n = poly.Num();
			const int a = poly[( i + n - 1 ) % n], b = poly[i % n], c = poly[( i + 1 ) % n];
			bool ear = Area2( p[a], p[b], p[c] ) > 0.0f;
			for ( int j = 0; j < n && ear; j++ ) {
				const int v = poly[j];
				if ( v != a && v != b && v != c && Area2( p[a], p[b], p[v] ) >= 0.0f && Area2( p[b], p[c], p[v] ) >= 0.0f && Area2( p[c], p[a], p[v] ) >= 0.0f ) {
					ear = false;
				}
			}
			// an outline that crosses itself runs out of ears: cut the corner anyway, a fold inside a wound
			// is not visible but a gap is
			if ( !ear && tried <= n ) {
				i = ( i + 1 ) % n;
				tried++;
				continue;
			}
			tris.Append( a ); tris.Append( b ); tris.Append( c );
			poly.RemoveIndex( i % n );
			// skip one, or a round outline turns into a fan
			i = ( i + 1 ) % poly.Num();
			tried = 0;
		}
		if ( poly.Num() == 3 ) {
			tris.Append( poly[0] ); tris.Append( poly[1] ); tris.Append( poly[2] );
		}
	}

	// every pair of triangles across an edge gets the shorter of the two possible edges
	void		Flip( int maxPasses ) {
		idHashIndex hash( 8192, Max( 1, tris.Num() ) );
		idList<byte> moved;
		moved.SetNum( tris.Num() / 3 );
		for ( int pass = 0; pass < maxPasses; pass++ ) {
			hash.Clear();
			memset( moved.Ptr(), 0, moved.Num() );
			for ( int i = 0; i < tris.Num(); i++ ) {
				hash.Add( EdgeKey( tris[i], tris[ i - i % 3 + ( i + 1 ) % 3 ] ), i );
			}
			bool any = false;
			for ( int i = 0; i < tris.Num(); i++ ) {
				const int t = i / 3 * 3;
				if ( moved[t / 3] ) {
					continue;
				}
				const int a = tris[i], b = tris[t + ( i + 1 ) % 3], c = tris[t + ( i + 2 ) % 3];
				for ( int j = hash.First( EdgeKey( b, a ) ); j != -1; j = hash.Next( j ) ) {
					const int o = j / 3 * 3;
					if ( o == t || moved[o / 3] || tris[j] != b || tris[o + ( j + 1 ) % 3] != a ) {
						continue;
					}
					const int d = tris[o + ( j + 2 ) % 3];
					if ( c == d || Area2( p[a], p[d], p[c] ) <= 1e-6f || Area2( p[d], p[b], p[c] ) <= 1e-6f || !InCircle( p[a], p[b], p[c], p[d] ) ) {
						break;
					}
					tris[t] = a; tris[t + 1] = d; tris[t + 2] = c;
					tris[o] = d; tris[o + 1] = b; tris[o + 2] = c;
					moved[t / 3] = moved[o / 3] = 1;
					any = true;
					break;
				}
			}
			if ( !any ) {
				break;
			}
		}
	}

	static bool	InCircle( const idVec2 &a, const idVec2 &b, const idVec2 &c, const idVec2 &d ) {
		const double ax = a.x - d.x, ay = a.y - d.y, bx = b.x - d.x, by = b.y - d.y, cx = c.x - d.x, cy = c.y - d.y;
		const double a2 = ax * ax + ay * ay, b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
		return a2 * ( bx * cy - by * cx ) - b2 * ( ax * cy - ay * cx ) + c2 * ( ax * by - ay * bx ) > 1e-7;
	}

	// Halves the long edges inside; the rim stays as it is, because the skin has the same points. Slivers have no say:
	// where an outline crosses itself Flip can't get rid of them, and one with three long edges and no width would become
	// hundreds of others. They are only split along with a neighbour.
	bool		Refine( float maxEdge ) {
		idEdgeVerts mids;
		const int rim = loopStart[ loopStart.Num() - 1 ];
		for ( int t = 0; t < tris.Num(); t += 3 ) {
			const int *v = &tris[t];
			float longest = 0.0f;
			for ( int e = 0; e < 3; e++ ) {
				longest = Max( longest, ( p[ v[e] ] - p[ v[( e + 1 ) % 3] ] ).LengthSqr() );
			}
			// twice the area is the longest edge times the height over it
			if ( longest < maxEdge * maxEdge || Square( Area2( p[ v[0] ], p[ v[1] ], p[ v[2] ] ) ) < longest * Square( maxEdge * 0.2f ) ) {
				continue;
			}
			for ( int e = 0; e < 3; e++ ) {
				const int a = v[e], b = v[( e + 1 ) % 3];
				if ( ( p[a] - p[b] ).LengthSqr() < maxEdge * maxEdge || ( a < rim && b < rim && IsRim( a, b ) ) || mids.Find( a, b ) >= 0 ) {
					continue;
				}
				const idVec2 mid = ( p[a] + p[b] ) * 0.5f;
				mids.Add( a, b, p.Append( mid ) );
			}
		}
		idList<int> out;
		out.SetGranularity( 4096 );
		for ( int t = 0; t < tris.Num(); t += 3 ) {
			int m[3];
			int num = 0;
			for ( int e = 0; e < 3; e++ ) {
				m[e] = mids.Find( tris[t + e], tris[t + ( e + 1 ) % 3] );
				num += m[e] >= 0;
			}
			SplitTri( &tris[t], m, num, out );
		}
		const bool changed = out.Num() != tris.Num();
		tris = out;
		tris.SetGranularity( 4096 );
		return changed;
	}

	bool		IsRim( int a, int b ) const {
		if ( a > b ) {
			idSwap( a, b );
		}
		for ( int l = 0; l < loopStart.Num() - 1; l++ ) {
			if ( a >= loopStart[l] && a < loopStart[l + 1] ) {
				return b == a + 1 ? b < loopStart[l + 1] : ( a == loopStart[l] && b == loopStart[l + 1] - 1 );
			}
		}
		return false;
	}
};

/*
====================
idCarveModel::BuildCap

	Turns a triangulated patch into flesh. The rim keeps exactly the vertexes of the skin; the points inside
	follow a mix of the joints around them.
====================
*/
void idCarveModel::BuildCap( idCarveMesh &flesh, const idList<capPoint_t> &points, const idList<int> &rimPoints, const idList<idVec3> &pos, const idList<idVec2> &st, const idList<int> &tris ) {
	const int numRim = rimPoints.Num();
	const int step = Max( 1, numRim / 24 );
	idList<int> verts;
	verts.SetNum( pos.Num() );
	for ( int i = 0; i < pos.Num(); i++ ) {
		if ( i < numRim ) {
			const capPoint_t &p = points[ rimPoints[i] ];
			const idCarveMesh &mesh = *meshes[p.mesh];
			idList<carveWeight_t> w;
			for ( int j = mesh.firstWeight[p.vert]; j < mesh.firstWeight[p.vert + 1]; j++ ) {
				w.Append( mesh.weights[j] );
			}
			verts[i] = flesh.AddVert( st[i], w.Ptr(), w.Num() );
			continue;
		}
		idJointBlend blend;
		for ( int r = 0; r < numRim; r += step ) {
			const capPoint_t &p = points[ rimPoints[r] ];
			const idCarveMesh &mesh = *meshes[p.mesh];
			const float scale = 1.0f / ( ( p.pos - pos[i] ).LengthSqr() + 0.05f );
			for ( int j = mesh.firstWeight[p.vert]; j < mesh.firstWeight[p.vert + 1]; j++ ) {
				blend.Add( mesh.weights[j].joint, mesh.weights[j].sw.w * scale );
			}
		}
		verts[i] = AddBlendVert( *this, flesh, pos[i], st[i], blend );
	}
	for ( int i = 0; i < tris.Num(); i += 3 ) {
		AddTri( flesh, verts[ tris[i] ], verts[ tris[i + 1] ], verts[ tris[i + 2] ] );
	}
}

/*
====================
idCarveModel::CapHole

	The wall of the hole is the part of the shape's surface inside the body. A closed curve on a ball has two
	sides; the direction the rim runs in tells which one is the wall, without having to test what is inside of
	a model that is rarely closed. The ball is unrolled around the bottom of the hole, the wall is filled there
	as a flat shape and put back on the ball. A chunk that goes in at the front and out at the back leaves
	a second rim, which is a hole in the flat shape: the wall becomes a tunnel.
====================
*/
void idCarveModel::CapHole( const carveHole_t &hole, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings ) {
	const idField field( hole );
	idList<int> loopStart, loopPoints;
	Loops( points, segments, loopStart, loopPoints );
	const float size = ( hole.extents.x + hole.extents.y + hole.extents.z ) / 3.0f;
	// idVec3::NormalVectors makes left handed axes, and those turn the direction of a rim around
	const float handedness = hole.axis[0].Cross( hole.axis[1] ) * hole.axis[2] < 0.0f ? -1.0f : 1.0f;

	// the rims run around the skin; the wall sees them the other way around
	typedef struct rimLoop_s { int first, num; idVec3 axis; float area; } rimLoop_t;
	idList<rimLoop_t> rims;
	for ( int l = 0; l < loopStart.Num() - 1; l++ ) {
		rimLoop_t r;
		r.first = loopStart[l];
		r.num = loopStart[l + 1] - r.first;
		const int *loop = &loopPoints[r.first];
		idVec3 center( 0.0f, 0.0f, 0.0f ), area( 0.0f, 0.0f, 0.0f ), unitArea( 0.0f, 0.0f, 0.0f );
		for ( int i = 0; i < r.num; i++ ) {
			center += points[ loop[i] ].pos;
		}
		center *= 1.0f / r.num;
		const idVec3 unitCenter = field.ToUnit( center );
		for ( int i = 0; i < r.num; i++ ) {
			const idVec3 &p = points[ loop[i] ].pos, &n = points[ loop[( i + 1 ) % r.num] ].pos;
			area += ( p - center ).Cross( n - center ) * 0.5f;
			unitArea += ( field.ToUnit( p ) - unitCenter ).Cross( field.ToUnit( n ) - unitCenter ) * 0.5f;
		}
		// slivers of cloth and skin folds: nothing to see in there
		if ( area.Length() < 0.05f || unitArea.Length() < 1e-4f ) {
			continue;
		}
		r.axis = unitArea * handedness;
		r.area = r.axis.Normalize();
		rims.Append( r );
		if ( openings ) {
			carveOpening_t o;
			o.center = center;
			o.normal = area;
			o.normal.Normalize();
			o.radius = idMath::Sqrt( area.Length() / idMath::PI );
			o.joint = DominantJoint( points[ loop[0] ] );
			openings->Append( o );
		}
	}

	// The ball can only be unrolled around one point at a time. A chunk that swallows a whole limb leaves
	// two walls that look at each other: what doesn't fit the first time gets its own turn.
	for ( int attempt = 0; attempt < 4 && rims.Num(); attempt++ ) {
		int largest = 0;
		for ( int l = 1; l < rims.Num(); l++ ) {
			if ( rims[l].area > rims[largest].area ) {
				largest = l;
			}
		}
		const idVec3 axis = rims[largest].axis;
		idVec3 e1, e2;
		axis.NormalVectors( e1, e2 );

		idList<int> rim;
		idCapPatch patch;
		rim.SetGranularity( 512 );
		for ( int l = 0; l < rims.Num(); l++ ) {
			for ( int i = rims[l].num - 1; i >= 0; i-- ) {
				rim.Append( loopPoints[ rims[l].first + i ] );
				idVec3 u = field.ToUnit( points[ rim[ rim.Num() - 1 ] ].pos );
				u.Normalize();
				const float radius = ( idMath::PI - idMath::ACos( u * axis ) ) * size;
				idVec2 flat( u * e1, u * e2 * handedness );
				flat.Normalize();
				patch.p.Append( flat * radius );
			}
			patch.loopStart.Append( rim.Num() );
		}
		idList<int> left;
		patch.Fill( idMath::ClampFloat( 0.7f, hole.rag != 0.0f ? 2.3f : 3.0f, size * 0.45f ), &left );
		if ( patch.tris.Num() > 0 ) {
			idList<idVec3> pos;
			idList<idVec2> st;
			pos.SetNum( patch.p.Num() );
			st.SetNum( patch.p.Num() );
			for ( int i = 0; i < patch.p.Num(); i++ ) {
				const idVec2 &flat = patch.p[i];
				st[i].Set( 0.5f + flat.x / FLESH_TILE, 0.5f + flat.y / FLESH_TILE );
				if ( i < rim.Num() ) {
					pos[i] = points[ rim[i] ].pos;
					continue;
				}
				const float radius = flat.Length();
				const float theta = idMath::PI - radius / size;
				idVec3 u = axis * idMath::Cos( theta );
				if ( radius > 1e-5f ) {
					u += ( e1 * flat.x + e2 * ( flat.y * handedness ) ) * ( idMath::Sin( theta ) / radius );
				}
				u.Normalize();
				pos[i] = field.FromUnit( u * field.Radius( u ) );
			}
			BuildCap( *FleshMesh( CARVE_FLESH, hole.look ), points, rim, pos, st, patch.tris );
		}
		idList<rimLoop_t> rest;
		for ( int l = 0; l < left.Num(); l++ ) {
			rest.Append( rims[ left[l] ] );
			// a rim that doesn't even fit around its own middle is seen from the wrong side
			if ( left[l] == largest ) {
				rest[l].axis = -rest[l].axis;
			}
		}
		rims = rest;
	}
}

/*
====================
idCarveModel::CapPlane

	The torn flesh where a body came apart, uneven.
====================
*/
void idCarveModel::CapPlane( const carveCut_t &cut, bool keepFar, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings, float capCell ) {
	idList<int> loopStart, loopPoints;
	Loops( points, segments, loopStart, loopPoints );
	const idVec3 normal = keepFar ? -cut.normal : cut.normal;		// out of the part that stays
	idVec3 e1, e2;
	normal.NormalVectors( e1, e2 );
	// e1 x e2 points into the body, so the reversed rims already run counter clockwise in these axes

	idList<int> rim;
	idCapPatch patch;
	rim.SetGranularity( 512 );
	float bestArea = 0.0f;
	for ( int l = 0; l < loopStart.Num() - 1; l++ ) {
		const int num = loopStart[l + 1] - loopStart[l];
		const int *loop = &loopPoints[ loopStart[l] ];
		// weighted by edge length: the rim has many more points where the skin has small triangles
		idVec3 middle( 0.0f, 0.0f, 0.0f );
		float length = 0.0f;
		for ( int i = 0; i < num; i++ ) {
			const idVec3 &a = points[ loop[i] ].pos, &b = points[ loop[( i + 1 ) % num] ].pos;
			const float len = ( b - a ).Length();
			middle += ( a + b ) * ( 0.5f * len );
			length += len;
		}
		if ( length < 0.5f ) {
			continue;
		}
		middle *= 1.0f / length;
		for ( int i = num - 1; i >= 0; i-- ) {
			const idVec3 d = points[ loop[i] ].pos - cut.point;
			rim.Append( loop[i] );
			patch.p.Append( idVec2( d * e1, d * e2 ) );
		}
		patch.loopStart.Append( rim.Num() );
		const float area = idMath::Fabs( patch.LoopArea( patch.loopStart.Num() - 2 ) );
		bestArea = Max( bestArea, area );
		if ( openings && area > 0.2f ) {
			carveOpening_t o;
			o.center = middle;
			o.normal = normal;
			o.radius = idMath::Sqrt( area / idMath::PI );
			o.joint = DominantJoint( points[ loop[0] ] );
			openings->Append( o );
		}
	}
	if ( rim.Num() == 0 || bestArea < 0.1f ) {
		return;
	}
	const float size = idMath::Sqrt( bestArea / idMath::PI );
	patch.Fill( ( capCell > 0.0f ) ? capCell : idMath::ClampFloat( 0.7f, 2.0f, size * 0.4f ), NULL );

	idList<idVec3> pos;
	idList<idVec2> st;
	pos.SetNum( patch.p.Num() );
	st.SetNum( patch.p.Num() );
	for ( int i = 0; i < patch.p.Num(); i++ ) {
		const idVec2 &flat = patch.p[i];
		float height = 0.0f;
		if ( i < rim.Num() ) {
			pos[i] = points[ rim[i] ].pos;
		} else {
			float nearest = idMath::INFINITY, total = 0.0f;
			for ( int r = 0; r < rim.Num(); r++ ) {
				const float d = ( patch.p[r] - flat ).LengthSqr();
				nearest = Min( nearest, d );
				const float w = 1.0f / ( d + 0.01f );
				height += ( ( points[ rim[r] ].pos - cut.point ) * normal ) * w;
				total += w;
			}
			const float rimDist = idMath::Sqrt( nearest );
			height /= total;
			const idVec3 onPlane = cut.point + e1 * flat.x + e2 * flat.y;
			height += Min( rimDist, size * 0.4f ) * ( 0.15f + 0.6f * CarveNoise2( onPlane * ( 4.4f / Max( size, 2.0f ) ), cut.seed + 5 ) );
			pos[i] = onPlane + normal * height;
		}
		st[i].Set( 0.5f + flat.x / FLESH_TILE, 0.5f + flat.y / FLESH_TILE );
	}
	BuildCap( *FleshMesh( CARVE_FLESH ), points, rim, pos, st, patch.tris );
}

/*
====================
idCarveModel::LimitWeights

	Each cut would add more joints to the vertexes around it. The ones with the least influence go; the vertex stays where it
	is in the bind pose. These are the last weights in the list, from first on.
====================
*/
void idCarveModel::LimitWeights( idList<carveWeight_t> &list, int first ) const {
	if ( list.Num() - first <= MAX_VERT_WEIGHTS ) {
		return;
	}
	for ( int i = first; i < first + MAX_VERT_WEIGHTS; i++ ) {
		int best = i;
		for ( int j = i + 1; j < list.Num(); j++ ) {
			if ( list[j].sw.w > list[best].sw.w ) {
				best = j;
			}
		}
		const carveWeight_t w = list[i];
		list[i] = list[best];
		list[best] = w;
	}
	idVec3 p( 0.0f, 0.0f, 0.0f );
	float left = 0.0f;
	for ( int i = first + MAX_VERT_WEIGHTS; i < list.Num(); i++ ) {
		const carveWeight_t &w = list[i];
		p += w.sw.ToVec3() * jointAxis[w.joint] + jointOrigin[w.joint] * w.sw.w;
		left += w.sw.w;
	}
	carveWeight_t &most = list[first];
	most.sw.ToVec3() += ( p - jointOrigin[most.joint] * left ) * jointAxis[most.joint].Transpose();
	most.sw.w += left;
	list.SetNum( first + MAX_VERT_WEIGHTS, false );
}

/*
====================
idCarveModel::Compact

	Drops vertexes no triangle uses any more; they would still be skinned every frame.
====================
*/
void idCarveModel::Compact( idCarveMesh &mesh ) const {
	if ( mesh.whole == CARVE_WHOLE_QUADS || mesh.whole == CARVE_WHOLE_MESH ) {
		return;			// done by CutWhole, in the order these need
	}
	idList<int> remap;
	remap.SetNum( mesh.NumVerts() );
	for ( int i = 0; i < remap.Num(); i++ ) {
		remap[i] = -1;
	}
	idList<idVec2> st;
	idList<int> firstWeight;
	idList<carveWeight_t> weights;
	st.SetGranularity( 2048 );
	firstWeight.SetGranularity( 2048 );
	weights.SetGranularity( 8192 );
	firstWeight.Append( 0 );
	for ( int i = 0; i < mesh.tris.Num(); i++ ) {
		const int v = mesh.tris[i];
		if ( remap[v] < 0 ) {
			remap[v] = st.Append( mesh.st[v] );
			for ( int w = mesh.firstWeight[v]; w < mesh.firstWeight[v + 1]; w++ ) {
				weights.Append( mesh.weights[w] );
			}
			firstWeight.Append( weights.Num() );
		}
		mesh.tris[i] = remap[v];
	}
	mesh.st = st;
	mesh.firstWeight = firstWeight;
	mesh.weights = weights;
	mesh.st.SetGranularity( 2048 );
	mesh.firstWeight.SetGranularity( 2048 );
	mesh.weights.SetGranularity( 8192 );
}

/*
====================
idCarveModel::Hole
====================
*/
bool idCarveModel::Hole( const carveHole_t &hole, idList<carveOpening_t> *openings ) {
	idList<capPoint_t> points;
	idList<int> segments;
	const idField field( hole );
	if ( !Cut( field, points, segments ) ) {
		return false;
	}
	CapHole( hole, points, segments, openings );
	AddRim( hole );
	for ( int i = 0; i < meshes.Num(); i++ ) {
		if ( meshes[i]->touched ) {
			Compact( *meshes[i] );
		}
	}
	return true;
}

/*
====================
idCarveModel::Split
====================
*/
bool idCarveModel::Split( const carveCut_t &cut, bool keepFar, const byte *keepJoint, int fallback, idList<carveOpening_t> *openings ) {
	idList<capPoint_t> points;
	idList<int> segments;
	const idField field( cut, keepFar );
	Cut( field, points, segments );
	int left = 0;
	for ( int i = 0; i < meshes.Num(); i++ ) {
		left += meshes[i]->tris.Num();
	}
	if ( left == 0 ) {
		return false;
	}
	CapPlane( cut, keepFar, points, segments, openings );

	// skin that hangs on a flap stays on it
	const int numBase = NumBase();
	idList<int> newJoint;
	newJoint.SetNum( jointParent.Num() );
	for ( int j = 0; j < newJoint.Num(); j++ ) {
		int to = Base( j );
		while ( cut.numLine > 0 && to >= 0 && !keepJoint[to] ) {
			to = jointParent[to];		// a cut along a line leaves a bit of skin of many joints
		}
		if ( to < 0 || !keepJoint[to] ) {
			to = fallback;
		}
		newJoint[j] = keepJoint[ Base( j ) ] ? j : to;
		if ( j >= numBase && newJoint[j] == to ) {
			const carveExtra_t extra = extras[ j - numBase ];
			newJoint[j] = FindExtra( to, extra.flap, extra.num );
		}
	}
	for ( int m = 0; m < meshes.Num(); m++ ) {
		idCarveMesh &mesh = *meshes[m];
		if ( mesh.touched ) {
			Compact( mesh );
		}
		for ( int i = 0; i < mesh.weights.Num(); i++ ) {
			carveWeight_t &w = mesh.weights[i];
			if ( newJoint[w.joint] == w.joint ) {
				continue;
			}
			// the same bind pose position, expressed in the fallback joint
			const idVec3 p = w.sw.ToVec3() * jointAxis[w.joint] + jointOrigin[w.joint] * w.sw.w;
			w.joint = newJoint[w.joint];		// extra ones have the bind pose of their base
			w.sw.ToVec3() = ( p - jointOrigin[w.joint] * w.sw.w ) * jointAxis[w.joint].Transpose();
			mesh.touched = true;
		}
	}
	return true;
}

/*
====================
idCarveModel::CheckCut
====================
*/
bool idCarveModel::CheckCut( carveCut_t &cut ) const {
	idList<byte> farMask;
	CutMask( cut, farMask );
	const idField field( cut, false );
	cut.farOwnVerts = cut.farVerts = cut.nearVerts = 0;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		idList<float> wFar, wOther;
		CutWeights( mesh, farMask, wFar, wOther );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			if ( field.Eval( VertPos( mesh, v ), wFar[v], wOther[v] ) > 0.0f ) {
				cut.farVerts++;
				if ( wFar[v] < 0.5f ) {
					cut.farOwnVerts++;
				}
			} else {
				cut.nearVerts++;
			}
		}
	}
	return cut.farVerts >= 24 && cut.nearVerts >= 24;
}

/*
====================
idCarveModel::LimbRadius

	How thick the limb is at the cut: the mean of the skin within reach along the bone. widest = the farthest of it.
	The side of a jacket can follow the upper arm all the way down to the belt. So the fifth of the skin that is closest to
	the bone has a say: it is the arm itself.
====================
*/
float idCarveModel::LimbRadius( const carveCut_t &cut, float reach, float *widest ) const {
	float sum = 0.0f;
	std::vector<float> all;
	idList<byte> farMask;
	CutMask( cut, farMask );
	if ( widest ) {
		*widest = 0.0f;
	}
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN ) {
			continue;
		}
		idList<float> wFar, wOther;
		CutWeights( mesh, farMask, wFar, wOther );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			if ( wOther[v] > 0.5f ) {
				continue;
			}
			const idVec3 d = VertPos( mesh, v ) - cut.point;
			const float h = d * cut.normal;
			if ( idMath::Fabs( h ) < reach ) {
				const float radius = ( d - cut.normal * h ).Length();
				if ( widest ) {
					*widest = Max( *widest, radius );
				}
				sum += radius;
				all.push_back( radius );
			}
		}
	}
	if ( all.size() < 4 ) {
		return 0.0f;
	}
	std::nth_element( all.begin(), all.begin() + all.size() / 5, all.end() );
	return Min( sum / all.size(), all[ all.size() / 5 ] * 1.35f );
}

/*
====================
idCarveModel::KeepOffOthers

	Makes a burst narrower until it doesn't reach the head or another limb, but never narrower than the limb it is for.
====================
*/
void idCarveModel::KeepOffOthers( const carveCut_t &cut, float narrowest, carveHole_t &hole ) const {
	idList<byte> own;
	JointMask( cut.child, own );
	// what the limb hangs on is always close to it
	for ( int j = cut.joint; j >= 0; j = jointParent[j] ) {
		own[j] = 1;
	}
	// so do shoulder pads and ribs: single joints without anything below them
	idList<byte> inner;
	inner.SetNum( own.Num() );
	for ( int j = 0; j < own.Num(); j++ ) {
		inner[j] = 0;
	}
	for ( int j = 1; j < NumBase(); j++ ) {
		inner[ jointParent[j] ] = 1;
	}
	for ( int j = 1; j < NumBase(); j++ ) {
		if ( !inner[j] && own[ jointParent[j] ] ) {
			own[j] = 1;
		}
	}
	float limit = hole.extents.x;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN ) {
			continue;
		}
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			float other = 0.0f;
			for ( int i = mesh.firstWeight[v]; i < mesh.firstWeight[v + 1]; i++ ) {
				if ( !own[ Base( mesh.weights[i].joint ) ] ) {
					other += mesh.weights[i].sw.w;
				}
			}
			if ( other < 0.5f ) {
				continue;
			}
			const idVec3 d = VertPos( mesh, v ) - hole.center;
			const float h = d * hole.axis[1];
			const float across = Square( 1.0f + hole.noise ) - Square( h / hole.extents.y );
			if ( across > 0.0f ) {
				limit = Min( limit, ( d - hole.axis[1] * h ).Length() * idMath::InvSqrt( across ) );
			}
		}
	}
	hole.extents.x = hole.extents.z = Max( limit, Min( narrowest, hole.extents.x ) );
}

/*
====================
idCarveModel::FitBurst

	A limb doesn't come off at a joint: a piece of it is blown out, right through, where it was hit. This makes the shape
	swallow the whole thickness of the limb there and finds the bone that is gone with it.
====================
*/
bool idCarveModel::FitBurst( int limb, bool anywhere, bool aside, carveHole_t &hole, carveCut_t &cut ) const {
	const idVec3 hit = hole.center;
	const int numJoints = NumBase();
	if ( limb <= 0 || limb >= numJoints || jointParent[limb] < 0 ) {
		return false;
	}
	// along the limb, which often doesn't continue the bone that leads to it (a shoulder, a hip)
	int joint = limb, child = -1;
	for ( int i = limb + 1; i < numJoints; i++ ) {
		if ( jointParent[i] == limb && ( child < 0 || ( jointOrigin[i] - jointOrigin[limb] ).LengthSqr() > ( jointOrigin[child] - jointOrigin[limb] ).LengthSqr() ) ) {
			child = i;
		}
	}
	bool own = child > 0 && ( jointOrigin[child] - jointOrigin[limb] ).LengthSqr() >= 1.0f;
	if ( own ) {
		// a chest carries two arms, a head and ribs: following one of them would only take that one off. Where most
		// of the limb is elsewhere, the bone that leads to it breaks instead.
		idList<byte> all, one;
		JointMask( limb, all );
		JointMask( child, one );
		int numAll = 0, numOne = 0;
		for ( int i = 0; i < numJoints; i++ ) {
			numAll += all[i] != 0;
			numOne += one[i] != 0;
		}
		own = numAll - 1 - numOne <= numOne;
	}
	if ( !own ) {
		child = limb;
		joint = jointParent[limb];
		if ( joint <= 0 || ( jointOrigin[child] - jointOrigin[joint] ).LengthSqr() < 1.0f ) {
			return false;
		}
	}
	cut = carveCut_t();
	cut.joint = joint;
	cut.child = child;
	cut.seed = hole.seed;
	cut.normal = jointOrigin[child] - jointOrigin[joint];
	const float length = cut.normal.Normalize();
	const float at = anywhere ? length * ( 0.5f + 0.35f * CarveHash( 1, 2, 3, hole.seed ) ) : ( hole.center - jointOrigin[joint] ) * cut.normal;
	cut.point = jointOrigin[joint] + cut.normal * idMath::ClampFloat( length * 0.12f, length * 0.88f, at );

	float widest;
	const float mean = LimbRadius( cut, Max( hole.extents.y, 3.0f ), &widest );
	if ( mean <= 0.0f ) {
		return false;
	}
	// [0] stays as close to the shot as it can across the limb, [1] runs along it
	const idVec3 dir = hole.axis[0];
	idVec3 across = dir - cut.normal * ( dir * cut.normal );
	if ( across.Normalize() < 0.2f ) {
		idVec3 other;
		cut.normal.NormalVectors( across, other );
	}
	hole.axis[0] = across;
	hole.axis[1] = cut.normal;
	hole.axis[2] = cut.normal.Cross( across );
	hole.center = cut.point;
	// A ball is narrower towards its ends, so it has to be wider than the limb in the middle. Spikes and claws that
	// stand out farther than the flesh don't count.
	hole.extents.x = hole.extents.z = Min( widest, mean * 1.7f ) * 1.45f + 0.5f;
	hole.extents.y = Max( hole.extents.y, mean * 0.9f );
	KeepOffOthers( cut, mean * 1.45f + 0.5f, hole );
	const idVec3 whole = hole.center;

	// What little would be left beyond the hole goes with it: a fingertip can't become a body of its own. The hole only
	// gets longer in that direction. A ball that grows to all sides takes the head along with an arm.
	idList<byte> farMask;
	CutMask( cut, farMask );
	const idField side( cut, false );
	for ( int tries = 0; tries < 3; tries++ ) {
		const idField ball( hole );
		float beyond = 0.0f, away = 0.0f;
		int left = 0;
		for ( int m = 0; m < meshes.Num(); m++ ) {
			const idCarveMesh &mesh = *meshes[m];
			idList<float> wFar, wOther;
			CutWeights( mesh, farMask, wFar, wOther );
			for ( int v = 0; v < mesh.NumVerts(); v++ ) {
				const idVec3 p = VertPos( mesh, v );
				if ( side.Eval( p, wFar[v], wOther[v] ) > 0.0f && ball.Eval( p, 0.0f, 0.0f ) < 0.0f ) {
					const idVec3 d = p - hole.center;
					const float h = d * cut.normal;
					beyond = Max( beyond, h );
					away = Max( away, ( d - cut.normal * h ).Length() );
					left++;
				}
			}
		}
		if ( left == 0 || ( left >= 40 && beyond > hole.extents.y + 3.0f ) || Max( beyond, away ) > hole.extents.y * 2.5f ) {
			break;
		}
		const float more = Max( 0.0f, beyond * 1.2f - hole.extents.y ) * 0.5f;
		hole.center += cut.normal * more;
		hole.extents.y += more;
		hole.extents.x = hole.extents.z = Max( hole.extents.x, Min( away * 1.25f, hole.extents.x * 1.3f ) );
		KeepOffOthers( cut, mean * 1.45f + 0.5f, hole );
	}
	if ( aside && ( hole.center - whole ).LengthSqr() < 0.01f ) {
		// only what is beside the shot: how far it went past the bone, compared with how thick the limb is
		const float beside = ( hit - cut.point ) * hole.axis[2];
		const float share = idMath::ClampFloat( -1.0f, 1.0f, beside / Max( mean, 0.5f ) );
		hole.center += hole.axis[2] * ( share * mean * 0.7f );
		hole.extents.z *= 1.0f - 0.25f * idMath::Fabs( share );
		cut.normal += hole.axis[2] * ( 0.45f * share + 0.15f * CarveHash( 4, 5, 6, hole.seed ) ) + hole.axis[0] * ( 0.3f * CarveHash( 7, 8, 9, hole.seed ) );
		cut.normal.Normalize();
		cut.rag = Min( mean * 0.35f, 1.0f );
	}
	return true;
}

/*
====================
idCarveModel::FindCut
====================
*/
bool idCarveModel::FindCut( const carveHole_t &hole, float boneScale, const idList<int> &skipChildren, carveCut_t &cut ) const {
	const idField field( hole );
	const float smallest = Min( hole.extents.x, Min( hole.extents.y, hole.extents.z ) );
	const int numSamples = 24;

	typedef struct candidate_s { float depth; int child; float from, to; } candidate_t;
	idList<candidate_t> candidates;
	for ( int c = 1; c < jointParent.Num(); c++ ) {
		const int p = jointParent[c];
		// the root joint carries no flesh, it only places the model
		if ( p <= 0 || skipChildren.FindIndex( c ) >= 0 ) {
			continue;
		}
		const idVec3 bone = jointOrigin[c] - jointOrigin[p];
		if ( bone.LengthSqr() < 0.5f * 0.5f ) {
			continue;
		}
		candidate_t best;
		best.depth = 0.0f;
		best.child = c;
		float from = 1.0f, to = 0.0f;
		for ( int i = 0; i <= numSamples; i++ ) {
			const float s = 0.02f + 0.96f * i / numSamples;
			const float depth = field.Eval( jointOrigin[p] + bone * s, 0.0f, 0.0f ) * smallest;
			if ( depth > 0.0f ) {
				from = Min( from, s );
				to = Max( to, s );
				best.depth = Max( best.depth, depth );
			}
		}
		if ( best.depth > 0.0f ) {
			best.from = from;
			best.to = to;
			candidates.Append( best );
		}
	}

	while ( candidates.Num() ) {
		int b = 0;
		for ( int i = 1; i < candidates.Num(); i++ ) {
			if ( candidates[i].depth > candidates[b].depth ) {
				b = i;
			}
		}
		const candidate_t best = candidates[b];
		candidates.RemoveIndex( b );

		cut.child = best.child;
		cut.joint = jointParent[best.child];
		cut.normal = jointOrigin[cut.child] - jointOrigin[cut.joint];
		cut.point = jointOrigin[cut.joint] + cut.normal * ( ( best.from + best.to ) * 0.5f );
		cut.normal.Normalize();
		cut.seed = hole.seed;

		const float radius = LimbRadius( cut, 3.0f, NULL );
		if ( radius <= 0.0f || best.depth < Max( 0.25f, boneScale * radius ) ) {
			continue;
		}
		if ( CheckCut( cut ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idCarveModel::JointBounds
====================
*/
int idCarveModel::JointBounds( const byte *joints, int joint, idBounds &bounds ) const {
	const idMat3 inverse = jointAxis[joint].Transpose();
	int num = 0;
	bounds.Clear();
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			float w = 0.0f;
			for ( int i = mesh.firstWeight[v]; i < mesh.firstWeight[v + 1]; i++ ) {
				if ( joints[ Base( mesh.weights[i].joint ) ] ) {	// Base
					w += mesh.weights[i].sw.w;
				}
			}
			if ( w > 0.5f ) {
				bounds.AddPoint( ( VertPos( mesh, v ) - jointOrigin[joint] ) * inverse );
				num++;
			}
		}
	}
	return num;
}

/*
====================
ExitDistance

	See softBody_t
	How far it is from a point inside the body to where the ray leaves it, corners has the triangles; hits nearer than
	skip don't count.
====================
*/
static float ExitDistance( const idList<idVec3> &corners, const idVec3 &start, const idVec3 &dir, float skip ) {
	float best = 1000.0f;
	for ( int t = 0; t < corners.Num(); t += 3 ) {
		const idVec3 e1 = corners[t + 1] - corners[t], e2 = corners[t + 2] - corners[t];
		const idVec3 p = dir.Cross( e2 );
		const float det = e1 * p;
		// front faces are clockwise: seen from the inside, det is positive
		if ( det < 1e-7f ) {
			continue;
		}
		const idVec3 s = start - corners[t];
		const float u = s * p;
		if ( u < 0.0f || u > det ) {
			continue;
		}
		const idVec3 q = s.Cross( e1 );
		const float v = dir * q;
		if ( v < 0.0f || u + v > det ) {
			continue;
		}
		const float dist = ( e2 * q ) / det;
		if ( dist > skip && dist < best ) {
			best = dist;
		}
	}
	return best;
}

/*
====================
NearestOnTri
====================
*/
static idVec3 NearestOnTri( const idVec3 &p, const idVec3 &a, const idVec3 &b, const idVec3 &c ) {
	const idVec3 ab = b - a, ac = c - a, ap = p - a, bp = p - b, cp = p - c;
	const float d1 = ab * ap, d2 = ac * ap, d3 = ab * bp, d4 = ac * bp, d5 = ab * cp, d6 = ac * cp;
	if ( d1 <= 0.0f && d2 <= 0.0f ) {
		return a;
	}
	if ( d3 >= 0.0f && d4 <= d3 ) {
		return b;
	}
	if ( d6 >= 0.0f && d5 <= d6 ) {
		return c;
	}
	const float vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
	if ( vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f ) {
		return a + ab * ( d1 / ( d1 - d3 ) );
	}
	if ( vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f ) {
		return a + ac * ( d2 / ( d2 - d6 ) );
	}
	if ( va <= 0.0f && d4 >= d3 && d5 >= d6 ) {
		return b + ( c - b ) * ( ( d4 - d3 ) / ( ( d4 - d3 ) + ( d5 - d6 ) ) );
	}
	const float scale = 1.0f / ( va + vb + vc );
	return a + ab * ( vb * scale ) + ac * ( vc * scale );
}

/*
====================
idCarveModel::PutOnSkin

	The game knows where a shot hit in the pose of that moment and only one of the joints the skin there follows. Next to a
	bend that is a unit or more beside the skin of the bind pose, and a bullet hole is smaller than that: it cut nothing.
	Moves each hole to the nearest skin that faces the shot. In a wound, where flesh is nearer, it stays.
====================
*/
void idCarveModel::PutOnSkin( carveHole_t *const *holes, int num ) const {
	const float REACH = 10.0f;
	idList<float> best;
	idList<idVec3> contact, move;
	for ( int h = 0; h < num; h++ ) {
		best.Append( Square( REACH ) );
		contact.Append( holes[h]->center - holes[h]->axis[0] * ( holes[h]->extents.x * CARVE_PIT_DEPTH ) );
		move.Append( vec3_origin );
	}
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		const bool skin = mesh.kind == CARVE_SKIN;
		if ( skin && ( !mesh.capped || mesh.whole != CARVE_WHOLE_NO ) ) {
			continue;
		}
		idList<idVec3> pos;
		pos.SetNum( mesh.NumVerts() );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			pos[v] = VertPos( mesh, v );
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			const idVec3 &a = pos[ mesh.tris[t] ], &b = pos[ mesh.tris[t + 1] ], &c = pos[ mesh.tris[t + 2] ];
			const idVec3 normal = ( c - a ).Cross( b - a );		// front faces are clockwise
			const float area = normal.LengthSqr();
			if ( area < 1e-10f ) {
				continue;
			}
			for ( int h = 0; h < num; h++ ) {
				const float side = normal * holes[h]->axis[0];
				if ( Square( normal * ( contact[h] - a ) ) >= best[h] * area || ( skin && side >= 0.0f ) ) {
					continue;
				}
				const idVec3 way = NearestOnTri( contact[h], a, b, c ) - contact[h];
				if ( way.LengthSqr() < best[h] ) {
					best[h] = way.LengthSqr();
					move[h] = skin ? way : vec3_origin;
				}
			}
		}
	}
	for ( int h = 0; h < num; h++ ) {
		holes[h]->center += move[h];
	}
}

/*
====================
idCarveModel::FitTear
====================
*/
bool idCarveModel::FitTear( carveHole_t &hole, float depth ) const {
	const int ANGLES = 6;
	const idVec3 dir = hole.axis[0];
	const idVec3 skin = hole.center - dir * ( hole.extents.x * 0.35f );
	// whatever is farther away than this doesn't limit the size
	const idBounds area = idBounds( skin ).Expand( 3.0f * Max( hole.extents.x, Max( hole.extents.y, hole.extents.z ) ) );
	idList<idVec3> corners;
	corners.SetGranularity( 4096 );
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( !mesh.capped || mesh.whole != CARVE_WHOLE_NO ) {
			continue;
		}
		idList<idVec3> pos;
		pos.SetNum( mesh.NumVerts() );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			pos[v] = VertPos( mesh, v );
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			idBounds bounds;
			bounds.Clear();
			for ( int i = 0; i < 3; i++ ) {
				bounds.AddPoint( pos[ mesh.tris[t + i] ] );
			}
			for ( int i = 0; i < 3 && bounds.IntersectsBounds( area ); i++ ) {
				corners.Append( pos[ mesh.tris[t + i] ] );
			}
		}
	}
	const float thick = ExitDistance( corners, skin - dir, dir, 1.3f ) - 1.0f;
	const idVec3 middle = skin + dir * ( 0.5f * Min( thick, hole.extents.y * 1.5f ) );

	// a limb is narrow in one direction and long in the other
	const idVec3 left = hole.axis[1], down = hole.axis[2];
	const carveHole_t before = hole;
	float width[ANGLES];
	int narrow = 0;
	for ( int i = 0; i < ANGLES; i++ ) {
		const float angle = i * ( idMath::PI / ANGLES );
		const idVec3 side = left * idMath::Cos( angle ) + down * idMath::Sin( angle );
		width[i] = ExitDistance( corners, middle, side, 0.05f ) + ExitDistance( corners, middle, -side, 0.05f );
		if ( width[i] < width[narrow] ) {
			narrow = i;
		}
	}
	const float angle = narrow * ( idMath::PI / ANGLES );
	hole.axis[2] = left * idMath::Cos( angle ) + down * idMath::Sin( angle );
	hole.axis[1] = dir.Cross( hole.axis[2] );
	if ( left.Cross( down ) * dir < 0.0f ) {
		hole.axis[1] = -hole.axis[1];		// the same handedness as before
	}
	for ( int i = 0; i < CARVE_LOBES && before.lobe[0] > 0.0f; i++ ) {
		// the pellets stay where they were
		const float turn = i * ( idMath::TWO_PI / CARVE_LOBES );
		const idVec3 out = hole.axis[1] * idMath::Cos( turn ) + hole.axis[2] * idMath::Sin( turn );
		hole.lobe[i] = before.Lobe( out * left, out * down );
	}
	hole.extents.z = Min( hole.extents.z, width[narrow] * 0.55f );
	hole.extents.y = Min( hole.extents.y, width[( narrow + ANGLES / 2 ) % ANGLES] * 0.55f );
	hole.extents.x = Min( hole.extents.x, Max( thick * depth, 0.9f ) );
	hole.center = skin + dir * ( hole.extents.x * 0.35f );
	return thick > 1.5f && hole.extents.y > 1.2f && hole.extents.z > 1.2f;
}

/*
====================
idCarveModel::Chunk
====================
*/
bool idCarveModel::Chunk( const carveHole_t &hole, softBody_t &soft, tetraFlesh_t *tetra ) {
	idList<capPoint_t> points;
	idList<int> segments;
	idField field( hole );
	field.invert = true;
	Cut( field, points, segments );

	// The inside of the chunk is the wall of the hole seen from the other side: built the same way, then turned
	// around. So both fit together without a gap.
	for ( int i = 0; i < segments.Num(); i += 2 ) {
		idSwap( segments[i], segments[i + 1] );
	}
	idCarveMesh &flesh = *FleshMesh( CARVE_FLESH, hole.look );
	const int first = flesh.tris.Num();
	CapHole( hole, points, segments, NULL );
	if ( flesh.tris.Num() == first ) {
		return false;
	}
	for ( int i = first; i < flesh.tris.Num(); i += 3 ) {
		idSwap( flesh.tris[i + 1], flesh.tris[i + 2] );
	}
	for ( int i = 0; i < meshes.Num(); i++ ) {
		Compact( *meshes[i] );
	}
	return tetra ? FillTetra( hole, *tetra ) : Soften( hole, soft );
}

/*
====================
idCarveModel::Slice

	Cuts the chunk with a ragged plane and closes the side that stays.
====================
*/
void idCarveModel::Slice( const idVec3 &point, const idVec3 &normal, bool keepFar, int seed, float capCell ) {
	carveCut_t cut;
	memset( &cut, 0, sizeof( cut ) );
	cut.joint = 0;			// Soften ties everything to this one
	cut.child = 1;
	cut.point = point;
	cut.normal = normal;
	cut.seed = seed;
	idList<capPoint_t> points;
	idList<int> segments;
	idField field( cut, keepFar );
	if ( capCell > 0.0f ) {
		// Many cuts close together: at the usual fineness each one splits the triangles of the others again
		field.maxEdge = field.longEdge = capCell * 1.3f;
		field.nearDist = 1.0f;
	}
	if ( Cut( field, points, segments ) ) {
		CapPlane( cut, keepFar, points, segments, NULL, capCell );
		for ( int m = 0; m < meshes.Num(); m++ ) {
			Compact( *meshes[m] );
		}
	}
}

/*
=======
=====================
idCarveModel::SkinCorner

A corner of the grid moves with the skin around it.
=====================
*/
bool idCarveModel::SkinCorner( const idList<vertRef_t> &all, softCorner_t &corner ) const {
	const int NEAREST = 6;
	int best[NEAREST];
	float dist[NEAREST];
	int num = 0;
	int i, j;
	for ( int v = 0; v < all.Num(); v++ ) {
		const float d = ( all[v].pos - corner.rest ).LengthSqr();
		if ( num == NEAREST && d >= dist[NEAREST - 1] ) {
			continue;
		}
		int at = num < NEAREST ? num++ : NEAREST - 1;
		for ( ; at > 0 && dist[at - 1] > d; at-- ) {
			dist[at] = dist[at - 1];
			best[at] = best[at - 1];
		}
		dist[at] = d;
		best[at] = v;
	}
	idJointBlend blend;
	for ( i = 0; i < num; i++ ) {
		const idCarveMesh &mesh = *meshes[ all[ best[i] ].mesh ];
		const int vert = all[ best[i] ].vert;
		for ( j = mesh.firstWeight[vert]; j < mesh.firstWeight[vert + 1]; j++ ) {
			blend.Add( mesh.weights[j].joint, mesh.weights[j].sw.w / ( dist[i] + 0.1f ) );
		}
	}
	float total = 0.0f;
	corner.numJoints = 0;
	while ( corner.numJoints < 4 ) {
		int strongest = -1;
		for ( i = 0; i < blend.num; i++ ) {
			if ( blend.weight[i] > 0.0f && ( strongest < 0 || blend.weight[i] > blend.weight[strongest] ) ) {
				strongest = i;
			}
		}
		if ( strongest < 0 ) {
			break;
		}
		corner.joint[corner.numJoints] = blend.joint[strongest];
		corner.sw[corner.numJoints++].w = blend.weight[strongest];
		total += blend.weight[strongest];
		blend.weight[strongest] = 0.0f;
	}
	for ( i = 0; i < corner.numJoints; i++ ) {
		const int joint = corner.joint[i];
		corner.sw[i].w /= total;
		corner.sw[i].ToVec3() = ( ( corner.rest - jointOrigin[joint] ) * jointAxis[joint].Transpose() ) * corner.sw[i].w;
	}
	return corner.numJoints > 0;
}

/*
====================
idCarveModel::Flatten

	From here on the vertexes are plain positions. all has to be in the order of the meshes.
====================
*/
void idCarveModel::Flatten( const idList<vertRef_t> &all ) {
	int i = 0;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		idCarveMesh &mesh = *meshes[m];
		if ( mesh.tris.Num() == 0 ) {
			continue;
		}
		const int numVerts = mesh.NumVerts();
		mesh.touched = true;
		mesh.weights.SetNum( numVerts );
		for ( int v = 0; v < numVerts; v++, i++ ) {
			mesh.weights[v].joint = 0;
			mesh.weights[v].sw.ToVec3() = all[i].pos;
			mesh.weights[v].sw.w = 1.0f;
			mesh.firstWeight[v + 1] = v + 1;
		}
	}
	extras.Clear();			// the corners know them already
	flaps.Clear();
	jointAxis.SetNum( 2 );
	jointOrigin.SetNum( 2 );
	jointParent.SetNum( 2 );
	for ( i = 0; i < 2; i++ ) {
		jointAxis[i].Identity();
		jointOrigin[i].Zero();
		jointParent[i] = i - 1;
	}
}

/*
====================
idCarveModel::Take

	a copy of what is left of another model, to be cut further
====================
*/
void idCarveModel::Take( const idCarveModel &from ) {
	jointAxis = from.jointAxis;
	jointOrigin = from.jointOrigin;
	jointParent = from.jointParent;
	fleshShader = from.fleshShader;
	for ( int n = 0; n < from.meshes.Num(); n++ ) {
		if ( from.meshes[n]->tris.Num() ) {
			meshes.Append( new idCarveMesh( *from.meshes[n] ) );
		}
	}
}

/*
====================
idCarveModel::MergeInto

	the mesh in the list that has the same material and origin as this one, a new one if there is none
====================
*/
idCarveMesh *idCarveModel::MergeInto( idList<idCarveMesh *> &list, const idCarveMesh &mesh ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[i]->shader == mesh.shader && list[i]->kind == mesh.kind && list[i]->sourceMesh == mesh.sourceMesh ) {
			return list[i];
		}
	}
	idCarveMesh *out = new idCarveMesh;
	out->shader = mesh.shader;
	out->kind = mesh.kind;
	out->capped = mesh.capped;
	out->whole = mesh.whole;
	out->sourceMesh = mesh.sourceMesh;
	out->touched = true;
	out->firstWeight.Append( 0 );
	out->st.SetGranularity( 2048 );
	out->firstWeight.SetGranularity( 2048 );
	out->weights.SetGranularity( 8192 );
	out->tris.SetGranularity( 8192 );
	list.Append( out );
	return out;
}

/*
====================
idCarveModel::Soften

	Divides the chunk into cells and ties the skin and flesh of each to the corners of its cell.
====================
*/
bool idCarveModel::Soften( const carveHole_t &hole, softBody_t &soft ) {
	memset( &soft, 0, sizeof( soft ) );
	soft.axis = hole.axis;
	const idMat3 inverse = hole.axis.Transpose();
	idList<vertRef_t> all;
	all.SetGranularity( 4096 );
	idBounds box;
	box.Clear();
	int m, v, i, j, c;
	for ( m = 0; m < meshes.Num(); m++ ) {
		for ( v = 0; v < meshes[m]->NumVerts() && meshes[m]->tris.Num(); v++ ) {
			vertRef_t r;
			r.mesh = m;
			r.vert = v;
			r.pos = VertPos( *meshes[m], v );
			all.Append( r );
			box.AddPoint( ( r.pos - hole.center ) * inverse );
		}
	}
	const idVec3 size = box[1] - box[0];
	if ( all.Num() < 24 || Min( size.y, size.z ) < 1.0f ) {
		return false;		// a crumb
	}
	soft.size = ( Max( size.x, 0.5f ) + size.y + size.z ) / 6.0f;
	soft.num[0] = idMath::ClampInt( 1, 3, idMath::FtoiFast( size.y / 3.2f + 0.3f ) );
	soft.num[1] = idMath::ClampInt( 1, 3, idMath::FtoiFast( size.z / 3.2f + 0.3f ) );
	soft.cell.Set( Max( size.x, 0.5f ), size.y / soft.num[0], size.z / soft.num[1] );
	const idVec3 origin = hole.center + box[0] * hole.axis;

	// the corners of the grid move with the skin around them
	for ( c = 0; c < 2 * ( soft.num[0] + 1 ) * ( soft.num[1] + 1 ); c++ ) {
		softCorner_t &corner = soft.corners[c];
		const int y = ( c >> 1 ) % ( soft.num[0] + 1 ), z = ( c >> 1 ) / ( soft.num[0] + 1 );
		corner.rest = origin + idVec3( ( c & 1 ) * soft.cell.x, y * soft.cell.y, z * soft.cell.z ) * hole.axis;
		if ( !SkinCorner( all, corner ) ) {
			return false;
		}
	}

	Flatten( all );

	typedef struct part_s {
		idCarveModel	model;
		void			Cut( const softBody_t &grid, int dir, int at ) {
			const idVec3 &normal = grid.axis[dir + 1];
			const idVec3 start = grid.corners[0].rest;
			if ( at > 0 ) {
				model.Slice( start + normal * ( at * grid.cell[dir + 1] ), normal, true, dir * 10 + at );
			}
			if ( at + 1 < grid.num[dir] ) {
				model.Slice( start + normal * ( ( at + 1 ) * grid.cell[dir + 1] ), normal, false, dir * 10 + at + 1 );
			}
		}
	} part_t;

	idList<idCarveMesh *> result;
	for ( int z = 0; z < soft.num[1]; z++ ) {
		part_t slab;
		slab.model.Take( *this );
		slab.Cut( soft, 1, z );
		for ( int y = 0; y < soft.num[0]; y++ ) {
			c = y + z * soft.num[0];
			part_t part;
			part.model.Take( slab.model );
			part.Cut( soft, 0, y );
			const idVec3 corner = soft.corners[ soft.Corner( c, 0 ) ].rest;
			float deepest = -1.0f;
			for ( m = 0; m < part.model.meshes.Num(); m++ ) {
				const idCarveMesh &mesh = *part.model.meshes[m];
				if ( mesh.tris.Num() == 0 ) {
					continue;
				}
				idCarveMesh *out = MergeInto( result, mesh );
				const int first = out->NumVerts();
				for ( v = 0; v < mesh.NumVerts(); v++ ) {
					const idVec3 p = part.model.VertPos( mesh, v );
					idVec3 at = ( p - corner ) * inverse;
					// Inside of the cell the corners are mixed; what sticks out moves with the nearest place on
					// it. At the border both neighbours use the same corners that way, and no gap shows in the
					// skin as long as they hold together.
					for ( j = 0; j < 3; j++ ) {
						at[j] = idMath::ClampFloat( 0.0f, 1.0f, at[j] / soft.cell[j] );
					}
					carveWeight_t w[SOFT_CELL_JOINTS];
					int num = 0;
					for ( j = 0; j < SOFT_CELL_JOINTS; j++ ) {
						const float weight = softBody_t::CornerWeight( j, at );
						if ( weight > 0.0001f ) {
							w[num].joint = c * SOFT_CELL_JOINTS + j;
							w[num].sw.ToVec3() = ( p - soft.corners[ soft.Corner( c, j ) ].rest ) * weight;
							w[num++].sw.w = weight;
						}
					}
					out->AddVert( mesh.st[v], w, num );
					// deep in the flesh and in the middle of the cell
					const float depth = 2.0f + at.x - idMath::Fabs( at.y - 0.5f ) - idMath::Fabs( at.z - 0.5f );
					if ( mesh.kind == CARVE_FLESH && depth > deepest ) {
						deepest = depth;
						soft.strandAt[c] = at;
					}
				}
				for ( i = 0; i < mesh.tris.Num(); i++ ) {
					out->tris.Append( first + mesh.tris[i] );
				}
				soft.used[c] = 1;
			}
			if ( soft.used[c] && deepest < 0.0f ) {
				soft.strandAt[c].Set( 0.8f, 0.5f, 0.5f );
			}
		}
	}
	for ( m = 0; m < meshes.Num(); m++ ) {
		delete meshes[m];
	}
	meshes = result;

	const int numJoints = soft.NumJoints();
	jointAxis.SetNum( numJoints );
	jointOrigin.SetNum( numJoints );
	jointParent.SetNum( numJoints );
	for ( j = 0; j < numJoints; j++ ) {
		jointAxis[j].Identity();
		jointParent[j] = -1;
		const int strand = j - soft.NumCells() * SOFT_CELL_JOINTS;
		if ( strand < 0 ) {
			jointOrigin[j] = soft.corners[ soft.Corner( j / SOFT_CELL_JOINTS, j % SOFT_CELL_JOINTS ) ].rest;
		} else {
			// only the normals depend on this: a strand with some length
			const int at = strand % SOFT_STRAND_JOINTS;
			jointOrigin[j] = soft.corners[0].rest + idVec3( at == 0 ? 0.0f : at == 3 ? 6.0f : 3.0f, 0.0f, 0.0f );
		}
	}
	AddStrands( soft.NumCells() * SOFT_CELL_JOINTS, soft.NumCells(), soft.used, soft.size );
	return true;
}

/*
====================
idCarveModel::AddStrands

	Each strand is two cones of flesh that touch with their tips: it is thin in the middle, and that is where it snaps.
====================
*/
void idCarveModel::AddStrands( int firstJoint, int num, const int *used, float size ) {
	const int SIDES = 6;
	const int RINGS = 4;
	const float thick = idMath::ClampFloat( 0.3f, 1.1f, size * 0.2f );
	idCarveMesh &flesh = *FleshMesh( CARVE_FLESH );
	for ( int s = 0; s < num; s++ ) {
		for ( int half = 0; half < 2 && used[s]; half++ ) {
			const int first = firstJoint + s * SOFT_STRAND_JOINTS;
			const int base = first + ( half ? 3 : 0 );
			const int tip = first + ( half ? 2 : 1 );
			int last[SIDES + 1];
			for ( int r = 0; r < RINGS; r++ ) {
				const float t = (float)r / ( RINGS - 1 );
				int ring[SIDES + 1];
				for ( int i = 0; i <= SIDES; i++ ) {
					const float angle = ( i % SIDES ) * ( idMath::TWO_PI / SIDES ) + s;
					const float bump = 1.0f + 0.3f * CarveNoise( idVec3( s * 3.7f + half, r * 1.3f, ( i % SIDES ) * 1.1f ), s );
					const float radius = thick * ( 0.3f + 0.7f * Square( 1.0f - t ) ) * bump;
					const idVec3 offset( 0.0f, idMath::Cos( angle ) * radius, idMath::Sin( angle ) * radius );
					carveWeight_t w[2];
					w[0].joint = base;
					w[0].sw.ToVec3() = offset * ( 1.0f - t );
					w[0].sw.w = 1.0f - t;
					w[1].joint = tip;
					w[1].sw.ToVec3() = offset * t;
					w[1].sw.w = t;
					const idVec2 uv( (float)i / SIDES * 0.3f + s * 0.13f, ( half ? 0.6f : 0.0f ) + t * 0.3f );
					ring[i] = r == 0 ? flesh.AddVert( uv, w, 1 ) : r == RINGS - 1 ? flesh.AddVert( uv, w + 1, 1 ) : flesh.AddVert( uv, w, 2 );
				}
				for ( int i = 0; r > 0 && i < SIDES; i++ ) {
					// front faces are clockwise; the second half runs the other way
					if ( half ) {
						AddTri( flesh, last[i], last[i + 1], ring[i + 1] );
						AddTri( flesh, last[i], ring[i + 1], ring[i] );
					} else {
						AddTri( flesh, last[i], ring[i + 1], last[i + 1] );
						AddTri( flesh, last[i], ring[i], ring[i + 1] );
					}
				}
				memcpy( last, ring, sizeof( last ) );
			}
		}
	}
}

/*
===============================================================================

	Cuts: a blade opens the mesh along its path, and what hangs on by its flesh gets joints of its own.
	The shape of a cut is carveSlash_t in CarveMesh.h.

===============================================================================
*/

/*
====================
SmoothStep
====================
*/
static float SmoothStep( float x ) {
	x = idMath::ClampFloat( 0.0f, 1.0f, x );
	return x * x * ( 3.0f - 2.0f * x );
}

/*
====================
idCarveModel::FindExtra

	The joint that is base with these flaps on it. It is made when there is none; -1 = no room.
====================
*/
int idCarveModel::FindExtra( int base, const int *chain, int num ) {
	if ( num == 0 ) {
		return base;
	}
	const int first = NumBase();
	for ( int i = 0; i < extras.Num(); i++ ) {
		if ( extras[i].base == base && extras[i].num == num && memcmp( extras[i].flap, chain, num * sizeof( chain[0] ) ) == 0 ) {
			return first + i;
		}
	}
	if ( num > MAX_FLAP_CHAIN || jointParent.Num() >= MAX_SKELETON ) {
		return base;
	}
	carveExtra_t extra;
	memset( &extra, 0, sizeof( extra ) );
	extra.base = base;
	extra.num = num;
	memcpy( extra.flap, chain, num * sizeof( chain[0] ) );
	extras.Append( extra );
	const idMat3 axis = jointAxis[base];
	const idVec3 origin = jointOrigin[base];
	jointAxis.Append( axis );
	jointOrigin.Append( origin );
	// below its base, so that a cut above the bone takes both along
	return jointParent.Append( base );
}

/*
====================
idCarveModel::NearestJoint

	The joint that has most of the vertex closest to p
====================
*/
int idCarveModel::NearestJoint( const idVec3 &p ) const {
	int joint = 0;
	float nearest = 1e10f;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			const float dist = ( VertPos( mesh, v ) - p ).LengthSqr();
			if ( dist >= nearest ) {
				continue;
			}
			nearest = dist;
			int w = mesh.firstWeight[v];
			for ( int i = w + 1; i < mesh.firstWeight[v + 1]; i++ ) {
				if ( mesh.weights[i].sw.w > mesh.weights[w].sw.w ) {
					w = i;
				}
			}
			joint = mesh.weights[w].joint;
		}
	}
	return joint;
}

/*
====================
idCarveModel::SkinCorners

	The triangles of the skin around there, for ExitDistance
====================
*/
void idCarveModel::SkinCorners( const idBounds &area, idList<idVec3> &corners ) const {
	corners.SetGranularity( 8192 );
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( !mesh.capped || mesh.whole != CARVE_WHOLE_NO || mesh.kind != CARVE_SKIN ) {
			continue;
		}
		idList<idVec3> pos;
		pos.SetNum( mesh.NumVerts() );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			pos[v] = VertPos( mesh, v );
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			if ( area.ContainsPoint( pos[ mesh.tris[t] ] ) ) {
				corners.Append( pos[ mesh.tris[t] ] );
				corners.Append( pos[ mesh.tris[t + 1] ] );
				corners.Append( pos[ mesh.tris[t + 2] ] );
			}
		}
	}
}

/*
====================
idCarveModel::PlanSlash
====================
*/
bool idCarveModel::PlanSlash( const carveSlice_t &in, const byte *canCut, carveHole_t &slit, carveSlash_t &slash, sliceResult_t &out ) const {
	const float FAR_AWAY = 900.0f;
	memset( &out, 0, sizeof( out ) );
	memset( &slash, 0, sizeof( slash ) );
	const idBounds area = idBounds( in.point ).Expand( 72.0f );
	idList<idVec3> corners;
	SkinCorners( area, corners );
	const idVec3 through = in.through;
	float thick = ExitDistance( corners, in.point - through, through, 1.3f ) - 1.0f;
	const bool onSkin = thick <= FAR_AWAY && thick >= 0.8f;
	if ( !onSkin ) {
		if ( in.prev < 0 && in.maxEntry < 50.0f ) {
			return false;
		}
		thick = 6.0f;
	}
	const idVec3 middle = in.point + through * ( thick * 0.5f );
	idVec3 dir = in.dir;
	idVec3 start;
	if ( in.prev >= 0 ) {
		start = in.last.tip;
		slash.depth = in.last.depth;
		out.opens = in.last.sides != 0;
	} else if ( in.open ) {
		start = middle - dir * 5.0f;
		out.opens = true;
	} else {
		float entry = ExitDistance( corners, middle, -dir, 0.05f );
		if ( in.anyDir ) {
			const idVec3 side = through.Cross( in.dir );
			for ( int i = 0; i < 2; i++ ) {
				const idVec3 d = i ? side : -side;
				const float dist = ExitDistance( corners, middle, -d, 0.05f );
				if ( dist >= entry ) {
					continue;
				}
				// not lengthwise through an arm that is held out
				bool limb = false;
				for ( int joint = Base( NearestJoint( middle - d * dist ) ); joint >= 0; joint = jointParent[joint] ) {
					for ( int l = 0; l < in.numLimbs; l++ ) {
						limb |= in.limb[l] == joint && in.limbMode[l] == SLASH_LIMB_RIGID;
					}
				}
				if ( !limb ) {
					entry = dist;
					dir = d;
				}
			}
		}
		if ( entry > FAR_AWAY && in.maxEntry > 50.0f ) {
			// Nothing but the opening of an older cut up there, where the head was: from the last skin that is in the way.
			const idVec3 side = through.Cross( dir );
			entry = 0.0f;
			for ( int i = 0; i < corners.Num(); i++ ) {
				const idVec3 d = corners[i] - middle;
				if ( idMath::Fabs( d * side ) < 3.0f && idMath::Fabs( d * through ) < thick * 0.5f + 4.0f ) {
					entry = Max( entry, -( d * dir ) );
				}
			}
			entry += 0.5f;
		}
		out.opens = entry <= in.maxEntry;
		start = out.opens ? middle - dir * entry : middle - dir;
	}
	// the end of it. A blade that goes on is where it was plus its way, a new one starts where it touches.
	const idVec3 from = in.prev >= 0 ? start : middle;
	const float room = ExitDistance( corners, from, dir, 0.05f );
	float length = in.length;
	if ( in.hold ) {
		length = Min( length, room * 0.5f );
	} else if ( room < length + 1.2f ) {
		length = room;
		out.through = true;
	}
	idVec3 tip = from + dir * length;
	// back to the middle of the body, which can be thinner or bent here
	const idVec3 inside = from + dir * ( length * ( out.through ? 0.5f : 1.0f ) );
	const float front = ExitDistance( corners, inside, -through, 0.02f ), back = ExitDistance( corners, inside, through, 0.02f );
	if ( front < 60.0f && back < 60.0f ) {
		thick = Max( thick, front + back );
		if ( !out.through ) {
			tip += through * ( ( back - front ) * 0.5f );
		}
	} else if ( in.prev >= 0 && !out.through && onSkin ) {
		// it left the body between two bent parts of it: on from below the skin the blade is on now
		tip += through * ( ( middle - tip ) * through );
	}
	idVec3 way = tip - start;
	const float full = way.Normalize();
	if ( full < 0.5f ) {
		return false;
	}
	way -= through * ( way * through );
	way.Normalize();
	const idVec3 normal = through.Cross( way );

	const float half = full * 0.5f;
	slit.center = ( start + tip ) * 0.5f;
	slit.axis[0] = through;
	slit.axis[1] = way;
	slit.axis[2] = normal;
	// Pointed like a blade, it has to be a good deal longer and deeper than the cut for the ends to go all the way
	// through the body as well. A gash that can't open is wider, or nobody would see it.
	slit.extents.Set( thick * 0.95f + 1.0f, half * 1.35f + 0.8f, out.opens ? 0.4f : 0.9f );
	slit.noise = 0.12f;
	// a wrist is no place for long shreds. All slits of a cut have the same, or their walls would not meet.
	slit.rag = in.prev >= 0 ? in.rag : in.rag * idMath::ClampFloat( 0.3f, 1.0f, thick * 0.16f );
	memset( slit.lobe, 0, sizeof( slit.lobe ) );
	slit.look = 0;
	slit.seed = in.prev + 2 + (int)( idMath::Fabs( in.point.x * 31.0f + in.point.z * 17.0f ) );

	slash.tip = tip;
	slash.dir = way;
	slash.normal = normal;
	slash.ramp = idMath::ClampFloat( 3.0f, 7.0f, full );
	slash.depth += full;
	slash.prev = in.prev;
	slash.sides = out.opens ? 3 : 0;
	slash.link = -1;
	float left = out.through ? 0.0f : ExitDistance( corners, tip, way, 0.05f );
	if ( in.prev >= 0 && out.opens && left > FAR_AWAY && ( front >= 60.0f || back >= 60.0f ) ) {
		out.through = true;		// no flesh around the blade and none ahead: it has left the body
		left = 0.0f;
	}
	out.left = left < 60.0f ? left : 0.0f;
	out.coverage = left < 60.0f ? slash.depth / ( slash.depth + left ) : 0.0f;

	// a bone that the cut went across: the part below it hangs down
	float best = 1000.0f;
	const float reach = out.opens ? slash.depth + 1.5f : full;
	for ( int c = 1; c < NumBase(); c++ ) {
		const int p = jointParent[c];
		if ( p < 0 || !canCut[c] || !out.opens ) {
			continue;
		}
		idVec3 bone = jointOrigin[c] - jointOrigin[p];
		const float len = bone.Normalize();
		const float along = bone * normal;
		if ( len < 0.5f || idMath::Fabs( along ) < 0.6f ) {
			continue;
		}
		const float at = ( ( tip - jointOrigin[p] ) * normal ) / along;
		if ( at < 0.0f || at > len ) {
			continue;
		}
		const idVec3 q = jointOrigin[p] + bone * at - tip;
		const float behind = -( q * way );
		if ( behind < -0.5f || behind > reach || idMath::Fabs( q * through ) > thick ) {
			continue;
		}
		if ( behind < best ) {
			best = behind;
			slash.child = c;
			slash.sides = 1;
			slash.normal = along > 0.0f ? normal : -normal;
		}
	}
	// Out on the far side, or nearly, the body is in two. So it is as soon as the bone is through: what is left around it is
	// only skin and flesh. A shoulder blade at the start of a cut down the chest is no such bone.
	out.sever = in.canSever && out.opens && ( out.through || out.coverage > ( slash.child > 0 ? 0.4f : 0.8f ) );

	// what the cut goes through moves with its flesh, other limbs as a whole
	slash.numLimbs = in.numLimbs;
	for ( int i = 0; i < in.numLimbs; i++ ) {
		slash.limb[i] = in.limb[i];
		slash.limbMode[i] = in.limbMode[i];
		if ( in.prev >= 0 && i < in.last.numLimbs && in.last.limb[i] == in.limb[i] && in.last.limbMode[i] == SLASH_LIMB_OWN ) {
			slash.limbMode[i] = SLASH_LIMB_OWN;
		}
	}
	const idVec3 ends[2] = { start + way * Min( half, 1.0f ), tip };
	for ( int e = 0; e < 2; e++ ) {
		int joint = Base( NearestJoint( ends[e] ) );
		bool torso = true;
		for ( ; joint >= 0; joint = jointParent[joint] ) {
			for ( int i = 0; i < slash.numLimbs; i++ ) {
				if ( slash.limb[i] == joint ) {
					slash.limbMode[i] = SLASH_LIMB_OWN;
					torso = false;
				}
			}
		}
		out.torso |= torso;
	}
	out.cut = true;
	return true;
}

/*
====================
idCarveModel::CutAtLine
====================
*/
bool idCarveModel::CutAtLine( const carveSlice_t &in, const carveHole_t &slit, const carveSlash_t &slash, float left, carveCut_t &cut ) const {
	const int numBase = NumBase();
	cut = carveCut_t();
	cut.through = in.lineThrough;
	if ( cut.through.Normalize() < 0.1f ) {
		cut.through = in.through;
	}
	cut.seed = slit.seed;
	cut.rag = slit.rag;
	for ( int i = 0; i < in.numLine && i < MAX_CUT_LINE - 1; i++ ) {
		cut.line[cut.numLine++] = in.line[i];
	}
	if ( cut.numLine == 0 ) {
		cut.line[cut.numLine++] = slit.center * 2.0f - slash.tip;
	}
	cut.line[cut.numLine++] = slash.tip;

	// which parts of the body it goes through
	idList<idVec3> samples;
	for ( int i = 0; i < cut.numLine - 1; i++ ) {
		for ( int k = 0; k < 4; k++ ) {
			samples.Append( cut.line[i] + ( cut.line[i + 1] - cut.line[i] ) * ( 0.125f + 0.25f * k ) );
		}
	}
	for ( float at = 1.0f; at < left; at += 2.0f ) {
		samples.Append( slash.tip + slash.dir * at );
	}
	cut.point = ( cut.line[0] + slash.tip ) * 0.5f;
	const int numSamples = samples.Num();
	samples.Append( cut.point );
	idList<float> nearest;
	idList<int> joints;
	nearest.SetNum( samples.Num() );
	joints.SetNum( samples.Num() );
	for ( int i = 0; i < samples.Num(); i++ ) {
		nearest[i] = idMath::INFINITY;
		joints[i] = 0;
	}
	// the joint that has most of each vertex; all the meshes one after the other
	idList<int> main;
	idList<idVec3> pos;
	main.SetGranularity( 16384 );
	pos.SetGranularity( 16384 );
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			int w = mesh.firstWeight[v];
			for ( int i = w + 1; i < mesh.firstWeight[v + 1]; i++ ) {
				if ( mesh.weights[i].sw.w > mesh.weights[w].sw.w ) {
					w = i;
				}
			}
			const idVec3 p = VertPos( mesh, v );
			const int joint = Base( mesh.weights[w].joint );
			main.Append( joint );
			pos.Append( p );
			for ( int i = 0; i < samples.Num(); i++ ) {
				const float dist = ( p - samples[i] ).LengthSqr();
				if ( dist < nearest[i] ) {
					nearest[i] = dist;
					joints[i] = joint;
				}
			}
		}
	}
	cut.joint = cut.child = joints[numSamples];
	idList<int> limbOf;				// -1 = torso
	limbOf.SetNum( numBase );
	for ( int j = 0; j < numBase; j++ ) {
		limbOf[j] = jointParent[j] >= 0 ? limbOf[ jointParent[j] ] : -1;
		for ( int i = 0; i < slash.numLimbs; i++ ) {
			if ( slash.limb[i] == j ) {
				limbOf[j] = i;
			}
		}
	}
	int hits[MAX_SLASH_LIMBS + 1];
	memset( hits, 0, sizeof( hits ) );
	for ( int i = 0; i < numSamples; i++ ) {
		hits[ limbOf[ joints[i] ] + 1 ]++;
	}
	const bool torso = hits[0] * 5 >= numSamples;
	bool own[MAX_SLASH_LIMBS];
	int first = -1;
	for ( int i = 0; i < slash.numLimbs; i++ ) {
		own[i] = hits[i + 1] * ( torso ? numSamples : 5 ) >= numSamples && hits[i + 1] > 0;
		// a cut through the hips meets the legs at an angle
		own[i] |= torso && in.limbMode[i] == SLASH_LIMB_FIXED && idMath::Fabs( cut.Height( jointOrigin[ slash.limb[i] ] ) ) < 8.0f;
		first = own[i] && first < 0 ? i : first;
	}
	const bool cutTorso = torso || first < 0;
	const int trunk = cutTorso ? 0 : Max( jointParent[ slash.limb[first] ], 0 );
	for ( int j = 0; j < numBase; j++ ) {
		const int limb = limbOf[j];
		if ( limb < 0 ? cutTorso : own[limb] ) {
			cut.side[j] = 0;
		} else {
			cut.side[j] = cut.Height( jointOrigin[ cutTorso ? slash.limb[limb] : trunk ] ) > 0.0f ? 1 : -1;
		}
	}

	// who has what
	idList<byte> mask;
	CutMask( cut, mask );
	int count[2][64], sum[2] = { 0, 0 }, head[2] = { 0, 0 };
	memset( count, 0, sizeof( count ) );
	for ( int v = 0; v < pos.Num(); v++ ) {
		const int joint = main[v];
		const int s = mask[joint] == 1 || ( mask[joint] == 0 && cut.Height( pos[v] ) > 0.0f );
		count[s][ in.body[joint] & 63 ]++;
		sum[s]++;
		head[s] += in.headLimb >= 0 && limbOf[joint] == in.headLimb;
	}
	for ( int s = 0; s < 2; s++ ) {
		unsigned int *skin = s ? cut.farSkin : cut.nearSkin;
		int most = 0;
		for ( int b = 0; b < 64; b++ ) {
			most = count[s][b] > count[s][most] ? b : most;
			// a few vertexes are no reason to hold on to a whole leg
			if ( count[s][b] >= 12 && count[s][b] * 25 >= count[0][b] + count[1][b] ) {
				skin[b >> 5] |= 1u << ( b & 31 );
			}
		}
		skin[most >> 5] |= 1u << ( most & 31 );
	}
	// a head that is cut off is not the one that stays
	int stays = sum[1] > sum[0];
	if ( head[0] + head[1] > 0 ) {
		stays = head[1] > head[0];
		if ( head[stays] * 2 > sum[stays] ) {
			stays = !stays;
		}
	}
	if ( stays == 1 ) {
		cut.through = -cut.through;		// turns the line around
		cut.rag = -cut.rag;
		for ( int j = 0; j < numBase; j++ ) {
			cut.side[j] = -cut.side[j];
		}
		for ( int i = 0; i < 2; i++ ) {
			const unsigned int swap = cut.nearSkin[i];
			cut.nearSkin[i] = cut.farSkin[i];
			cut.farSkin[i] = swap;
		}
	}
	idVec3 way = slash.tip - cut.line[0];
	way -= cut.through * ( way * cut.through );
	if ( way.Normalize() < 0.1f ) {
		return false;
	}
	cut.normal = cut.through.Cross( way );
	return CheckCut( cut );
}

/*
====================
idCarveModel::PlanRend

	The line goes from one side of the body to the other at the height of the hit, askew and jagged: a spine doesn't break
	straight. CutAtLine finds out what is above and below it, as for a blade.
====================
*/
bool idCarveModel::PlanRend( carveSlice_t &in, const idVec3 &up, carveHole_t &hole, carveCut_t &cut ) const {
	const int POINTS = 7;
	const idVec3 dir = hole.axis[0], hit = hole.center;
	idVec3 through = dir - up * ( dir * up );
	idVec3 way;
	if ( through.Normalize() < 0.2f ) {
		up.NormalVectors( through, way );
	}
	way = up.Cross( through );
	way.Normalize();
	idList<idVec3> corners;
	SkinCorners( idBounds( hit ).Expand( 48.0f ), corners );
	const float thick = ExitDistance( corners, hit - through, through, 1.3f ) - 1.0f;
	if ( thick < 2.0f || thick > 60.0f ) {
		return false;
	}
	const idVec3 middle = hit + through * ( thick * 0.5f );
	float side[2];
	for ( int i = 0; i < 2; i++ ) {
		side[i] = Min( ExitDistance( corners, middle, i ? way : -way, 0.05f ), 30.0f );
	}
	const float tilt = 0.3f * CarveHash( 1, 2, 3, hole.seed );
	const float jag = idMath::ClampFloat( 0.6f, 2.2f, ( side[0] + side[1] ) * 0.09f );
	in.numLine = 0;
	carveSlash_t slash;
	memset( &slash, 0, sizeof( slash ) );
	for ( int i = 0; i < POINTS; i++ ) {
		const float at = -side[0] + ( side[0] + side[1] ) * i / ( POINTS - 1 );
		const idVec3 p = middle + way * at + up * ( at * tilt + jag * CarveHash( i, 5, 6, hole.seed ) );
		if ( i < POINTS - 1 ) {
			in.line[in.numLine++] = p;
		} else {
			slash.tip = p;
		}
	}
	in.lineThrough = through;
	slash.dir = way;
	slash.numLimbs = in.numLimbs;
	for ( int i = 0; i < in.numLimbs; i++ ) {
		slash.limb[i] = in.limb[i];
		slash.limbMode[i] = in.limbMode[i];
	}
	carveHole_t slit = hole;
	slit.center = middle;
	slit.rag = in.rag;
	if ( !CutAtLine( in, slit, slash, 0.0f, cut ) ) {
		return false;
	}
	// what the blast takes with it, all the way through
	const float wide = Min( hole.extents.y, ( side[0] + side[1] ) * 0.42f );
	hole.axis[0] = through;
	hole.axis[1] = way;
	hole.axis[2] = way.Cross( through );
	hole.extents.Set( thick * 0.65f + 1.0f, wide, Min( hole.extents.z, wide ) );
	hole.center = middle;
	hole.lobe[0] = 0.0f;
	return true;
}

/*
====================
idCarveModel::PairTies

	Picks num places on one wall, some way apart, and the nearest one on the other for each. a and b only use the first end.
====================
*/
int idCarveModel::PairTies( const idList<carveTie_t> &a, const idList<carveTie_t> &b, bool moves, int seed, int num, carveTie_t *ties ) {
	int count = 0;
	num = Min( num, MAX_CARVE_TIES );
	for ( int tries = 0; tries < num * 4 && count < num && a.Num() && b.Num(); tries++ ) {
		const carveTie_t &from = a[ Min( (int)( ( CarveHash( tries, 11, 12, seed ) * 0.5f + 0.5f ) * a.Num() ), a.Num() - 1 ) ];
		bool taken = false;
		for ( int i = 0; i < count; i++ ) {
			taken |= ( ties[i].pos[0] - from.pos[0] ).LengthSqr() < Square( 1.3f );
		}
		int best = -1;
		float nearest = Square( 3.0f );
		for ( int i = 0; i < b.Num() && !taken; i++ ) {
			const float dist = ( b[i].pos[0] - from.pos[0] ).LengthSqr();
			// both ends on the same joint would never move apart
			if ( dist < nearest && ( !moves || b[i].joint[0] != from.joint[0] ) ) {
				nearest = dist;
				best = i;
			}
		}
		if ( best >= 0 ) {
			ties[count] = from;
			ties[count].pos[1] = b[best].pos[0];
			ties[count++].joint[1] = b[best].joint[0];
		}
	}
	return count;
}

/*
====================
idCarveModel::SlitTies
====================
*/
int idCarveModel::SlitTies( const carveHole_t &slit, int seed, int num, carveTie_t *ties ) const {
	const idMat3 inverse = slit.axis.Transpose();
	idList<carveTie_t> walls[2];
	for ( int m = 0; m < meshes.Num(); m++ ) {
		for ( int v = 0; v < meshes[m]->NumVerts() && meshes[m]->kind == CARVE_FLESH; v++ ) {
			capPoint_t point;
			point.pos = VertPos( *meshes[m], v );
			point.mesh = m;
			point.vert = v;
			const idVec3 l = ( point.pos - slit.center ) * inverse;
			const float height = l.z - slit.rag * CarveRag( point.pos );
			if ( idMath::Fabs( l.x ) < slit.extents.x * 0.8f && idMath::Fabs( l.y ) < slit.extents.y * 0.8f && idMath::Fabs( height ) < slit.extents.z * 1.5f + 0.2f ) {
				carveTie_t tie;
				memset( &tie, 0, sizeof( tie ) );
				tie.pos[0] = point.pos;
				tie.joint[0] = DominantJoint( point );
				walls[height < 0.0f].Append( tie );
			}
		}
	}
	return PairTies( walls[0], walls[1], true, seed, num, ties );
}

/*
====================
idCarveModel::HalfTies
====================
*/
int idCarveModel::HalfTies( const idCarveModel &a, const idCarveModel &b, const carveCut_t &cut, int num, carveTie_t *ties ) {
	idList<carveTie_t> walls[2];
	for ( int s = 0; s < 2; s++ ) {
		const idCarveModel &half = s ? b : a;
		for ( int m = 0; m < half.meshes.Num(); m++ ) {
			for ( int v = 0; v < half.meshes[m]->NumVerts() && half.meshes[m]->kind == CARVE_FLESH; v++ ) {
				capPoint_t point;
				point.pos = half.VertPos( *half.meshes[m], v );
				point.mesh = m;
				point.vert = v;
				if ( idMath::Fabs( cut.Height( point.pos ) ) < 2.2f ) {
					carveTie_t tie;
					memset( &tie, 0, sizeof( tie ) );
					tie.pos[0] = point.pos;
					tie.joint[0] = half.DominantJoint( point );
					walls[s].Append( tie );
				}
			}
		}
	}
	return PairTies( walls[0], walls[1], false, cut.seed, num, ties );
}

/*
====================
idCarveModel::Sinews

	Flat, uneven strings. Each is made of two halves whose closed tips are in the same place until it snaps, so the mesh never
	changes. The [0] axis of the joints points from the first end to the other.
====================
*/
void idCarveModel::Sinews( int seed, int num, float size ) {
	const int SIDES = 6;
	const int RINGS = SINEW_JOINTS - 1;			// one at every joint of a half, one between
	jointAxis.SetNum( num * SINEW_JOINTS );
	jointOrigin.SetNum( num * SINEW_JOINTS );
	jointParent.SetNum( num * SINEW_JOINTS );
	idCarveMesh &flesh = *FleshMesh( CARVE_FLESH );
	for ( int s = 0; s < num; s++ ) {
		const int first = s * SINEW_JOINTS;
		for ( int j = 0; j < SINEW_JOINTS; j++ ) {
			jointAxis[first + j].Identity();
			jointOrigin[first + j].Set( j < SINEW_JOINTS / 2 ? j : j - 1, s * 8.0f, 0.0f );	// only the normals depend on this
			jointParent[first + j] = -1;
		}
		const float thick = size * ( 0.35f + 0.65f * idMath::Fabs( CarveHash( s, 1, 2, seed ) ) );
		const float flat = 0.45f + 0.4f * idMath::Fabs( CarveHash( s, 3, 4, seed ) );
		for ( int half = 0; half < 2; half++ ) {
			int last[SIDES + 1], ring[SIDES + 1];
			for ( int r = 0; r < RINGS; r++ ) {
				const int j = Min( r / 2, SINEW_JOINTS / 2 - 1 );
				const float f = ( r & 1 ) * 0.5f, t = (float)r / ( RINGS - 1 );
				const float width = thick * ( 0.4f + 0.45f * ( 1.0f - t ) + 0.7f * Square( Square( 1.0f - t ) ) );
				carveWeight_t w[2];
				w[0].joint = first + ( half ? SINEW_JOINTS - 1 - j : j );
				w[1].joint = first + ( half ? SINEW_JOINTS - 2 - j : j + 1 );
				for ( int i = 0; i <= SIDES; i++ ) {
					const float angle = ( i % SIDES ) * ( idMath::TWO_PI / SIDES );
					// both tips have the same outline
					const float along = half ? 2.0f * RINGS - r : r + 1.0f;
					const float bump = width * ( 1.0f + 0.45f * CarveNoise( idVec3( s * 3.7f, along * 0.8f, ( i % SIDES ) * 1.3f ), seed ) );
					const idVec3 offset( 0.0f, idMath::Cos( angle ) * bump, idMath::Sin( angle ) * bump * flat );
					w[0].sw.ToVec3() = offset * ( 1.0f - f );
					w[0].sw.w = 1.0f - f;
					w[1].sw.ToVec3() = offset * f;
					w[1].sw.w = f;
					ring[i] = flesh.AddVert( idVec2( (float)i / SIDES * 0.3f + s * 0.13f, along * 0.07f ), w, f > 0.0f ? 2 : 1 );
				}
				for ( int i = 0; r > 0 && i < SIDES; i++ ) {
					// front faces are clockwise; the second half runs the other way
					if ( half ) {
						AddTri( flesh, last[i], last[i + 1], ring[i + 1] );
						AddTri( flesh, last[i], ring[i + 1], ring[i] );
					} else {
						AddTri( flesh, last[i], ring[i + 1], last[i + 1] );
						AddTri( flesh, last[i], ring[i], ring[i + 1] );
					}
				}
				memcpy( last, ring, sizeof( last ) );
			}
			carveWeight_t tip;
			tip.joint = first + ( half ? SINEW_JOINTS / 2 : SINEW_JOINTS / 2 - 1 );
			tip.sw.Set( 0.0f, 0.0f, 0.0f, 1.0f );
			const int end = flesh.AddVert( idVec2( 0.15f + s * 0.13f, RINGS * 0.07f ), &tip, 1 );
			for ( int i = 0; i < SIDES; i++ ) {
				AddTri( flesh, last[i], half ? last[i + 1] : end, half ? end : last[i + 1] );
			}
		}
	}
}

/*
====================
idCarveModel::Slash

	Every weight of the skin and flesh is shared out between the joint it had and that joint with the new flap on it.
====================
*/
void idCarveModel::Slash( const carveSlash_t &slash, const carveHole_t &slit ) {
	// what the wall of a ragged slit does, seen from the normal of the flaps
	const float rag = slit.rag * ( slash.normal * slit.axis[2] < 0.0f ? -1.0f : 1.0f );
	const int firstFlap = flaps.Num();
	for ( int side = 0; side < 2; side++ ) {
		carveFlap_t flap;
		memset( &flap, 0, sizeof( flap ) );
		flap.tip = slash.tip;
		flap.link = slash.link >= 0 ? slash.link * 2 + side : -1;
		flap.limit = slash.child > 0 ? 1.4f : 0.8f;
		// it opens towards its own side; what hangs on a cut bone folds back from where the blade went in
		flap.axis = slash.child > 0 ? slash.normal.Cross( slash.dir ) : ( -slash.dir ).Cross( side ? -slash.normal : slash.normal );
		flap.axis.Normalize();
		flap.center = flap.probe = slash.tip;
		flaps.Append( flap );
	}
	if ( slash.sides == 0 ) {
		return;
	}
	const int numJoints = jointParent.Num(), numBase = NumBase();
	int j, m, v, i;

	// Flaps that carry the place of the tip carry the new ones as well, all the others hang on them.
	const int tipJoint = NearestJoint( slash.tip );
	carveExtra_t none;
	memset( &none, 0, sizeof( none ) );
	const carveExtra_t outer = tipJoint < numBase || slash.link >= 0 ? none : extras[tipJoint - numBase];
	flaps[firstFlap].joint = flaps[firstFlap + 1].joint = Base( tipJoint );

	idList<byte> farMask, mask;
	JointMask( slash.child > 0 ? slash.child : -1, farMask );
	idList<int> limb, side;
	limb.SetNum( numJoints );
	side.SetNum( numJoints );		// of the cut that goes on here, -1 = the plane decides
	for ( j = 0; j < numJoints; j++ ) {
		limb[j] = -1;
		side[j] = -1;
		const carveExtra_t &extra = j < numBase ? none : extras[j - numBase];
		for ( i = 0; i < extra.num && slash.prev >= 0; i++ ) {
			if ( extra.flap[i] / 2 == slash.prev ) {
				side[j] = extra.flap[i] & 1;
			}
		}
	}
	if ( slash.prev >= 0 && firstFlap > slash.prev * 2 && slash.child == 0 ) {
		// both normals point to the same side unless the blade turned around
		const idVec3 before = ( -flaps[slash.prev * 2].axis ).Cross( slash.dir );
		if ( before * slash.normal < 0.0f ) {
			for ( j = 0; j < numJoints; j++ ) {
				side[j] = side[j] < 0 ? -1 : 1 - side[j];
			}
		}
	}
	for ( i = 0; i < slash.numLimbs && i < MAX_SLASH_LIMBS; i++ ) {
		if ( slash.limb[i] < 0 || slash.limb[i] >= numBase ) {
			continue;
		}
		JointMask( slash.limb[i], mask );
		for ( j = 0; j < numJoints; j++ ) {
			limb[j] = mask[j] ? i : limb[j];
		}
	}
	const int cutJoint = slash.child > 0 && slash.child < numBase ? jointParent[slash.child] : -1;

	idList<int> newJoint[2];
	newJoint[0].SetNum( numJoints );
	newJoint[1].SetNum( numJoints );
	for ( j = 0; j < numJoints; j++ ) {
		newJoint[0][j] = newJoint[1][j] = -1;
	}
	float total[2] = { 0.0f, 0.0f }, farthest[2] = { 0.0f, 0.0f };
	idVec3 sum[2];
	sum[0].Zero();
	sum[1].Zero();

	for ( m = 0; m < meshes.Num(); m++ ) {
		idCarveMesh &mesh = *meshes[m];
		const int numVerts = mesh.NumVerts();
		idList<int> firstWeight;
		idList<carveWeight_t> weights;
		firstWeight.SetGranularity( 2048 );
		firstWeight.SetNum( numVerts + 1 );
		weights.SetGranularity( 65536 );
		weights.Resize( mesh.weights.Num() + mesh.weights.Num() / 4 + 1024 );		// growing it in steps took as long as all the rest
		firstWeight[0] = 0;
		bool changed = false;
		idList<signed char> onSide;		// -1, or the flap that has nearly all of the vertex
		onSide.SetNum( numVerts );
		idVec3 whole( 0.0f, 0.0f, 0.0f );
		for ( v = 0; v < numVerts; v++ ) {
			idVec3 p = VertPos( mesh, v );
			// eyes and sprites must not be bent
			const int group = mesh.whole == CARVE_WHOLE_MESH ? numVerts : mesh.whole == CARVE_WHOLE_QUADS ? 4 : 1;
			if ( group > 1 ) {
				if ( v % group == 0 ) {
					whole.Zero();
					const int num = Min( group, numVerts - v );
					for ( i = 0; i < num; i++ ) {
						whole += VertPos( mesh, v + i ) * ( 1.0f / num );
					}
				}
				p = whole;
			}
			float held[2] = { 0.0f, 0.0f };
			for ( int w = mesh.firstWeight[v]; w < mesh.firstWeight[v + 1]; w++ ) {
				const carveWeight_t &weight = mesh.weights[w];
				idVec3 at = p;
				float share;
				int s = 0;
				j = weight.joint;
				if ( slash.all ) {
					share = 1.0f;
				} else if ( slash.child > 0 ) {
					const idVec3 d = p - slash.tip;
					const float beyond = d * slash.normal, behind = -( d * slash.dir );
					if ( farMask[j] ) {
						// right at the cut its own joint takes over
						share = SmoothStep( Max( beyond, behind ) / slash.ramp );
						share = beyond > slash.ramp ? 1.0f : share;
					} else {
						share = Base( j ) == cutJoint && beyond > 0.0f ? SmoothStep( Max( beyond, behind ) / slash.ramp ) : 0.0f;
					}
				} else {
					if ( limb[j] >= 0 && slash.limbMode[ limb[j] ] != SLASH_LIMB_OWN ) {
						if ( slash.limbMode[ limb[j] ] == SLASH_LIMB_FIXED ) {
							weights.Append( weight );
							continue;
						}
						at = jointOrigin[ slash.limb[ limb[j] ] ];
					}
					const idVec3 d = at - slash.tip;
					float beside = d * slash.normal;
					if ( rag != 0.0f && idMath::Fabs( beside ) < 2.0f ) {
						beside -= rag * CarveRag( at );
					}
					s = side[j] >= 0 ? side[j] : beside < 0.0f;
					// the flesh far to the side of a short cut stays where it is
					const float wide = slash.depth * 0.6f;
					share = SmoothStep( -( d * slash.dir ) / slash.ramp ) * ( 1.0f - SmoothStep( ( idMath::Fabs( beside ) - wide ) / ( slash.depth * 1.4f + 5.0f ) ) );
					if ( limb[j] >= 0 && slash.limbMode[ limb[j] ] == SLASH_LIMB_RIGID ) {
						share = share > 0.5f ? 1.0f : 0.0f;		// half of a hand can't go along
					}
				}
				if ( share < 0.01f || !( slash.sides & ( 1 << s ) ) ) {
					weights.Append( weight );
					continue;
				}
				if ( newJoint[s][j] < 0 ) {
					const carveExtra_t old = j < numBase ? none : extras[j - numBase];
					int common = 0;
					while ( common < old.num && common < outer.num && old.flap[common] == outer.flap[common] ) {
						common++;
					}
					int chain[MAX_FLAP_CHAIN + 1];
					memcpy( chain, old.flap, common * sizeof( chain[0] ) );
					chain[common] = firstFlap + s;
					memcpy( chain + common + 1, old.flap + common, ( old.num - common ) * sizeof( chain[0] ) );
					newJoint[s][j] = old.num < MAX_FLAP_CHAIN ? FindExtra( Base( j ), chain, old.num + 1 ) : j;
					if ( newJoint[s][j] < numBase ) {
						newJoint[s][j] = j;		// no room for another one
					}
				}
				const float part = weight.sw.w * share;
				total[s] += part;
				held[s] += part;
				sum[s] += p * part;
				if ( share > 0.9f && ( p - slash.tip ).LengthSqr() > farthest[s] ) {
					farthest[s] = ( p - slash.tip ).LengthSqr();
					flaps[firstFlap + s].probe = p;
				}
				changed = true;
				carveWeight_t moved = weight;
				moved.joint = newJoint[s][j];
				moved.sw *= share;
				weights.Append( moved );
				if ( share < 0.99f ) {
					moved = weight;
					moved.sw *= 1.0f - share;
					weights.Append( moved );
				} else {
					weights[ weights.Num() - 1 ].sw = weight.sw;
				}
			}
			LimitWeights( weights, firstWeight[v] );
			firstWeight[v + 1] = weights.Num();
			onSide[v] = held[0] > 0.5f ? 0 : held[1] > 0.5f ? 1 : -1;
		}
		if ( changed && slash.child <= 0 && !slash.all && mesh.whole == CARVE_WHOLE_NO ) {
			// Slits that follow each other leave a bit of flesh between them here and there. It would stretch from one half to the
			// other like a sheet; it tears.
			int numTris = 0;
			for ( i = 0; i < mesh.tris.Num(); i += 3 ) {
				const signed char a = onSide[ mesh.tris[i] ], b = onSide[ mesh.tris[i + 1] ], c = onSide[ mesh.tris[i + 2] ];
				if ( ( a == 0 || b == 0 || c == 0 ) && ( a == 1 || b == 1 || c == 1 ) ) {
					continue;
				}
				mesh.tris[numTris++] = mesh.tris[i];
				mesh.tris[numTris++] = mesh.tris[i + 1];
				mesh.tris[numTris++] = mesh.tris[i + 2];
			}
			mesh.tris.SetNum( numTris, false );
		}
		if ( changed ) {
			mesh.firstWeight = firstWeight;
			mesh.weights = weights;
			mesh.firstWeight.SetGranularity( 2048 );
			mesh.weights.SetGranularity( 8192 );
			mesh.touched = true;
		}
	}

	// A cut that goes on down the body puts all the flesh of the older flaps on new ones, and their joints are left without
	// any. The new joints take over those places: the skeleton stays small, and what sticks to the flesh stays on it.
	if ( jointParent.Num() > numJoints ) {
		const int numNew = jointParent.Num();
		idList<bool> inUse;
		idList<int> remap;
		inUse.SetNum( numNew );
		remap.SetNum( numNew );
		for ( j = 0; j < numNew; j++ ) {
			inUse[j] = false;
			remap[j] = j;
		}
		for ( m = 0; m < meshes.Num(); m++ ) {
			for ( i = 0; i < meshes[m]->weights.Num(); i++ ) {
				inUse[ meshes[m]->weights[i].joint ] = true;
			}
		}
		for ( j = numBase; j < numJoints; j++ ) {
			for ( int s = 0; s < 2 && !inUse[j]; s++ ) {
				const int from = newJoint[s][j];
				if ( from >= numJoints && remap[from] == from ) {
					extras[j - numBase] = extras[from - numBase];
					remap[from] = j;
					inUse[j] = true;
				}
			}
		}
		int count = numJoints;
		for ( j = numJoints; j < numNew; j++ ) {
			if ( remap[j] != j ) {
				continue;
			}
			extras[count - numBase] = extras[j - numBase];
			jointParent[count] = jointParent[j];
			jointAxis[count] = jointAxis[j];
			jointOrigin[count] = jointOrigin[j];
			remap[j] = count++;
		}
		extras.SetNum( count - numBase, false );
		jointParent.SetNum( count, false );
		jointAxis.SetNum( count, false );
		jointOrigin.SetNum( count, false );
		for ( m = 0; m < meshes.Num(); m++ ) {
			for ( i = 0; i < meshes[m]->weights.Num(); i++ ) {
				meshes[m]->weights[i].joint = remap[ meshes[m]->weights[i].joint ];
			}
		}
	}
	for ( int s = 0; s < 2; s++ ) {
		carveFlap_t &flap = flaps[firstFlap + s];
		flap.used = total[s] > 4.0f;
		if ( flap.used ) {
			flap.center = sum[s] * ( 1.0f / total[s] );
		}
	}
}
