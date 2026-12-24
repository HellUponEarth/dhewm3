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

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Math.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/bv/Bounds.h"
#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"

#include "renderer/CarveMesh.h"

// Code Modification - Carving: see CarveMesh.h

static const int	MAX_CAP_JOINTS		= 8;		// joints a cap vertex follows at most
static const int	MAX_SUBDIVISIONS	= 6;
static const float	WELD_DIST			= 0.02f;	// rim points of neighbouring meshes closer than this are one
static const float	FLESH_TILE			= 14.0f;	// units one repeat of the flesh texture covers
static const float	JOINT_FIELD			= 8.0f;		// turns a joint weight into a distance, see idField::Eval
// Code Modification - Wound Detail: indexes per body. A body that was shot to pieces is flesh, bone and blood all
// over; more detail would only cost frame time.
static const int	MAX_LIP_INDEXES		= 10000 * 3;
static const int	MAX_BONE_INDEXES	= 3000 * 3;
static const int	MAX_BLOOD_INDEXES	= 5000 * 3;
// End of Code Modification - Wound Detail

/*
===============================================================================

	Noise: the same everywhere for the same seed, so a loaded game gets the same wounds

===============================================================================
*/

static float CarveHash( int x, int y, int z, int seed ) {
	unsigned int h = (unsigned int)x * 73856093u ^ (unsigned int)y * 19349663u ^ (unsigned int)z * 83492791u ^ (unsigned int)seed * 2654435761u;
	h ^= h >> 13;
	h *= 1274126177u;
	h ^= h >> 16;
	return ( h & 0xffff ) * ( 2.0f / 65535.0f ) - 1.0f;
}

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

static float CarveNoise2( const idVec3 &p, int seed ) {
	return 0.65f * CarveNoise( p, seed ) + 0.35f * CarveNoise( p * 2.3f, seed + 17 );
}

/*
===============================================================================

	idField: what is removed. Positive = gone, negative = stays, linear enough for a bisection.

===============================================================================
*/

class idCarveModel::idField {
public:
	const carveHole_t *		hole;
	const carveCut_t *		cut;
	bool					keepFar;
	idMat3					invAxis;
	idVec3					invExtents;
	float					maxEdge;		// edges near the cut are split until they are shorter
	float					nearDist;		// unit space distance that counts as near

	idField( const carveHole_t &h ) {
		hole = &h;
		cut = NULL;
		keepFar = false;
		invAxis = h.axis.Transpose();
		invExtents.Set( 1.0f / h.extents.x, 1.0f / h.extents.y, 1.0f / h.extents.z );
		const float smallest = Min( h.extents.x, Min( h.extents.y, h.extents.z ) );
		maxEdge = idMath::ClampFloat( 0.6f, 2.5f, smallest * 0.5f );
		nearDist = h.shape == CARVE_BOX ? 1.8f : 1.3f;
	}
	idField( const carveCut_t &c, bool keepFarSide ) {
		hole = NULL;
		cut = &c;
		keepFar = keepFarSide;
		maxEdge = 1.75f;
		nearDist = 2.0f;
	}

	idVec3 ToUnit( const idVec3 &p ) const {
		const idVec3 l = ( p - hole->center ) * invAxis;
		return idVec3( l.x * invExtents.x, l.y * invExtents.y, l.z * invExtents.z );
	}
	idVec3 FromUnit( const idVec3 &q ) const {
		return hole->center + idVec3( q.x * hole->extents.x, q.y * hole->extents.y, q.z * hole->extents.z ) * hole->axis;
	}
	// length of q in the norm whose unit ball is the shape. The box is a superellipsoid: flat sides with
	// rounded edges, so the walls of the hole have a direction everywhere.
	float Norm( const idVec3 &q ) const {
		if ( hole->shape == CARVE_BOX ) {
			const float x = q.x * q.x, y = q.y * q.y, z = q.z * q.z;
			return idMath::Pow( x * x * x + y * y * y + z * z * z, 1.0f / 6.0f );
		}
		return q.Length();
	}
	// distance of the torn wall along the direction u (unit length), in unit space
	float Radius( const idVec3 &u ) const {
		return ( 1.0f + hole->noise * CarveNoise2( u * 2.5f, hole->seed ) ) / Max( Norm( u ), 1e-4f );
	}

	float Eval( const idVec3 &p, float wFar, float wOther ) const {
		if ( hole ) {
			const idVec3 q = ToUnit( p );
			const float len = q.Length();
			if ( len < 1e-4f ) {
				return 1.0f;
			}
			return Radius( q * ( 1.0f / len ) ) - len;
		}
		// Which side of the cut. The plane alone would also cut the other arm or a leg that hangs beside the
		// torso, so it only decides for skin that follows the cut bone's own joint. Skin that follows the
		// joints below the cut is always on the far side, any other skin always on the near side.
		float h = ( p - cut->point ) * cut->normal;
		h += 0.7f * CarveNoise2( p * 0.8f, cut->seed );
		const float farSide = Max( JOINT_FIELD * ( wFar - 0.5f ), Min( h, JOINT_FIELD * ( 0.5f - wOther ) ) );
		return keepFar ? -farSide : farSide;
	}

	bool NeedsSplit( const idVec3 &a, const idVec3 &b, float wFar, float wOther ) const {
		const idVec3 d = b - a;
		if ( d.LengthSqr() < maxEdge * maxEdge ) {
			return false;
		}
		if ( hole ) {
			const idVec3 qa = ToUnit( a );
			const idVec3 qd = ToUnit( b ) - qa;
			const float t = idMath::ClampFloat( 0.0f, 1.0f, -( qa * qd ) / Max( qd.LengthSqr(), 1e-6f ) );
			return ( qa + qd * t ).LengthSqr() < nearDist * nearDist;
		}
		if ( wOther > 0.75f ) {
			return false;
		}
		const float ha = ( a - cut->point ) * cut->normal, hb = ( b - cut->point ) * cut->normal;
		return Min( idMath::Fabs( ha ), idMath::Fabs( hb ) ) < nearDist || ha * hb < 0.0f;
	}
};

/*
===============================================================================

	idCarveMesh

===============================================================================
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

// adds w to the list, joining it with an entry of the same joint: ( a * wa + b * wb ) stays exact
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

// the point at fraction t of the edge a -> b, as a vertex of its own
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

static int EdgeKey( int a, int b ) {
	return (int)( ( (unsigned int)a * 2654435761u ^ (unsigned int)b * 1274126177u ) >> 12 );
}

// new vertexes on edges, found again by the edge's two ends
class idEdgeVerts {
public:
	idEdgeVerts( void ) : hash( 4096, 2048 ) {
		edges.SetGranularity( 2048 );
	}
	int Find( int a, int b ) const {
		for ( int i = hash.First( Key( a, b ) ); i != -1; i = hash.Next( i ) ) {
			if ( edges[i].a == Min( a, b ) && edges[i].b == Max( a, b ) ) {
				return edges[i].vert;
			}
		}
		return -1;
	}
	void Add( int a, int b, int vert ) {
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
	static int Key( int a, int b ) { return EdgeKey( Min( a, b ), Max( a, b ) ); }
};

// edges shared by two meshes (or by the two sides of a texture seam) have to be treated in the same direction
static bool PosLess( const idVec3 &a, const idVec3 &b ) {
	if ( a.x != b.x ) {
		return a.x < b.x;
	}
	if ( a.y != b.y ) {
		return a.y < b.y;
	}
	return a.z < b.z;
}

// cuts the triangle v at the middles m of num of its edges ( edge i runs from v[i] to v[i + 1], -1 = whole )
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

idCarveModel::~idCarveModel( void ) {
	meshes.DeleteContents( true );
}

idVec3 idCarveModel::VertPos( const idCarveMesh &mesh, int vert ) const {
	idVec3 p( 0.0f, 0.0f, 0.0f );
	for ( int i = mesh.firstWeight[vert]; i < mesh.firstWeight[vert + 1]; i++ ) {
		const carveWeight_t &w = mesh.weights[i];
		p += w.sw.ToVec3() * jointAxis[w.joint] + jointOrigin[w.joint] * w.sw.w;
	}
	return p;
}

/*
=====================
idCarveModel::JointMask

The joint and everything below it. Parents come before their children in an MD5 skeleton.
=====================
*/
void idCarveModel::JointMask( int joint, idList<byte> &mask ) const {
	mask.SetNum( jointParent.Num() );
	for ( int i = 0; i < jointParent.Num(); i++ ) {
		mask[i] = ( i == joint || ( jointParent[i] >= 0 && mask[ jointParent[i] ] ) ) ? 1 : 0;
	}
}

void idCarveModel::CutWeights( const idCarveMesh &mesh, const carveCut_t &cut, const idList<byte> &farMask, idList<float> &wFar, idList<float> &wOther ) const {
	wFar.SetNum( mesh.NumVerts() );
	wOther.SetNum( mesh.NumVerts() );
	for ( int v = 0; v < mesh.NumVerts(); v++ ) {
		float f = 0.0f, o = 0.0f;
		for ( int i = mesh.firstWeight[v]; i < mesh.firstWeight[v + 1]; i++ ) {
			if ( farMask[ mesh.weights[i].joint ] ) {
				f += mesh.weights[i].sw.w;
			} else if ( mesh.weights[i].joint != cut.joint ) {
				o += mesh.weights[i].sw.w;
			}
		}
		wFar[v] = f;
		wOther[v] = o;
	}
}

/*
=====================
idCarveModel::Subdivide

Monster triangles can be larger than a bullet hole. Edges near the cut are halved until the rim has enough
points. Whether an edge is split depends on the edge alone, so both triangles at it agree and no gap opens.
=====================
*/
void idCarveModel::Subdivide( idCarveMesh &mesh, idList<idVec3> &pos, idList<float> &wFar, idList<float> &wOther, const idField &field ) {
	const bool haveWeights = wFar.Num() > 0;
	idList<int> out;
	out.SetGranularity( 8192 );

	for ( int pass = 0; pass < MAX_SUBDIVISIONS; pass++ ) {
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
				if ( !field.NeedsSplit( pos[a], pos[b], f, o ) ) {
					continue;
				}
				m[e] = edgeVerts.Find( a, b );
				if ( m[e] < 0 ) {
					m[e] = LerpVert( mesh, a, b, 0.5f );
					pos.Append( ( pos[a] + pos[b] ) * 0.5f );
					if ( haveWeights ) {
						wFar.Append( ( wFar[a] + wFar[b] ) * 0.5f );
						wOther.Append( ( wOther[a] + wOther[b] ) * 0.5f );
					}
					edgeVerts.Add( a, b, m[e] );
				}
				num++;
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
=====================
idCarveModel::CutWhole

For meshes that only work whole: a quad, or the entire mesh, goes when its middle is gone. The vertexes that are
left keep their order, which the renderer's sprites depend on.
=====================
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
=====================
idCarveModel::Cut

Removes everything the field says is gone. Triangles across the border are clipped; their new edges are
returned as segments ( pairs of indexes in points ) that run in the direction of the triangle that stays.
=====================
*/
bool idCarveModel::Cut( const idField &field, idList<capPoint_t> &points, idList<int> &segments ) {
	idList<byte> farMask;
	if ( field.cut ) {
		JointMask( field.cut->child, farMask );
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
			const float reach = field.hole->extents.Length() * 1.3f;
			if ( !bounds.IntersectsBounds( idBounds( field.hole->center ).Expand( reach ) ) ) {
				continue;
			}
		} else {
			wFar.SetGranularity( 2048 );
			wOther.SetGranularity( 2048 );
			CutWeights( mesh, *field.cut, farMask, wFar, wOther );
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
			// Code Modification - Wound Detail: the torn edge has to know which way is out of the body
			idVec3 normal = ( pos[v[2]] - pos[v[0]] ).Cross( pos[v[1]] - pos[v[0]] );
			normal.Normalize();
			// End of Code Modification - Wound Detail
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
					point.normal.Zero();
					point.mesh = m;
					point.vert = rim[i];
					id[i] = points.Append( point );
					weld.Add( cell & 0xffff, id[i] );
				}
				points[ id[i] ].normal += normal;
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
=====================
idCarveModel::Loops

Joins the segments into closed loops. A sheet with a front and a back side cancels itself out. Where the
model has an open border (sleeves, meshes that end inside another one) the loop is closed straight across.
=====================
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

idCarveMesh *idCarveModel::FleshMesh( int kind ) {
	for ( int i = 0; i < meshes.Num(); i++ ) {
		if ( meshes[i]->kind == kind ) {
			meshes[i]->touched = true;
			return meshes[i];
		}
	}
	idCarveMesh *mesh = new idCarveMesh;
	mesh->kind = kind;
	mesh->shader = kind == CARVE_STUMP ? stumpShader : kind == CARVE_BONE ? boneShader : kind == CARVE_BLOOD ? bloodShader : fleshShader;
	mesh->capped = kind < CARVE_BONE;
	mesh->touched = true;
	mesh->firstWeight.Append( 0 );
	meshes.Append( mesh );
	return mesh;
}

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

// which joints a point of the flesh follows, without the offsets
class idJointBlend {
public:
	int		num;
	int		joint[MAX_CAP_JOINTS];
	float	weight[MAX_CAP_JOINTS];

	idJointBlend( void ) { num = 0; }

	void Add( int j, float w ) {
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
	void Add( const idJointBlend &b, float scale ) {
		for ( int i = 0; i < b.num; i++ ) {
			Add( b.joint[i], b.weight[i] * scale );
		}
	}
};

// adds a vertex at the bind pose position p that follows the joints of the blend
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

static float Area2( const idVec2 &a, const idVec2 &b, const idVec2 &c ) {
	return ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x );
}

static float LoopArea2( const idVec2 *p, int num ) {
	float area = 0.0f;
	for ( int i = 0; i < num; i++ ) {
		const idVec2 &a = p[i], &b = p[( i + 1 ) % num];
		area += a.x * b.y - a.y * b.x;
	}
	return area * 0.5f;
}

static bool InLoop2( const idVec2 *p, int num, const idVec2 &q ) {
	bool in = false;
	for ( int i = 0, j = num - 1; i < num; j = i++ ) {
		if ( ( p[i].y > q.y ) != ( p[j].y > q.y ) && q.x < ( p[j].x - p[i].x ) * ( q.y - p[i].y ) / ( p[j].y - p[i].y ) + p[i].x ) {
			in = !in;
		}
	}
	return in;
}

class idCapPatch {
public:
	idList<idVec2>	p;			// the rim points come first, in the order they were added
	idList<int>		loopStart;	// first point of every loop, and the end of the last
	idList<int>		tris;		// counter clockwise

	idCapPatch( void ) {
		p.SetGranularity( 1024 );
		tris.SetGranularity( 4096 );
		loopStart.Append( 0 );
	}
	int LoopNum( int l ) const { return loopStart[l + 1] - loopStart[l]; }
	float LoopArea( int l ) const { return LoopArea2( &p[ loopStart[l] ], LoopNum( l ) ); }

	// Loops that run counter clockwise are filled, loops that run the other way are holes in them. A loop
	// that is a hole in nothing is returned in left.
	void Fill( float maxEdge, idList<int> *left ) {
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
	void ClipEars( idList<int> &poly ) {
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
	void Flip( int maxPasses ) {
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

	static bool InCircle( const idVec2 &a, const idVec2 &b, const idVec2 &c, const idVec2 &d ) {
		const double ax = a.x - d.x, ay = a.y - d.y, bx = b.x - d.x, by = b.y - d.y, cx = c.x - d.x, cy = c.y - d.y;
		const double a2 = ax * ax + ay * ay, b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
		return a2 * ( bx * cy - by * cx ) - b2 * ( ax * cy - ay * cx ) + c2 * ( ax * by - ay * bx ) > 1e-7;
	}

	// halves the long edges inside; the rim stays as it is, because the skin has the same points
	bool Refine( float maxEdge ) {
		idEdgeVerts mids;
		idList<int> out;
		out.SetGranularity( 4096 );
		const int rim = loopStart[ loopStart.Num() - 1 ];
		for ( int t = 0; t < tris.Num(); t += 3 ) {
			int m[3];
			int num = 0;
			const int *v = &tris[t];
			for ( int e = 0; e < 3; e++ ) {
				const int a = v[e], b = v[( e + 1 ) % 3];
				m[e] = -1;
				if ( ( p[a] - p[b] ).LengthSqr() < maxEdge * maxEdge || ( a < rim && b < rim && IsRim( a, b ) ) ) {
					continue;
				}
				m[e] = mids.Find( a, b );
				if ( m[e] < 0 ) {
					const idVec2 mid = ( p[a] + p[b] ) * 0.5f;
					m[e] = p.Append( mid );
					mids.Add( a, b, m[e] );
				}
				num++;
			}
			SplitTri( v, m, num, out );
		}
		const bool changed = out.Num() != tris.Num();
		tris = out;
		tris.SetGranularity( 4096 );
		return changed;
	}

	bool IsRim( int a, int b ) const {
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
=====================
idCarveModel::BuildCap

Turns a triangulated patch into flesh. The rim keeps exactly the vertexes of the skin; the points inside
follow a mix of the joints around them.
=====================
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
=====================
idCarveModel::CapHole

The wall of the hole is the part of the shape's surface inside the body. A closed curve on a ball has two
sides; the direction the rim runs in tells which one is the wall, without having to test what is inside of
a model that is rarely closed. The ball is unrolled around the bottom of the hole, the wall is filled there
as a flat shape and put back on the ball. A chunk that goes in at the front and out at the back leaves
a second rim, which is a hole in the flat shape: the wall becomes a tunnel.
=====================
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
		// Code Modification - Wound Detail
		if ( hole.lip > 0.0f ) {
			BuildLip( hole, points, loop, r.num );
		}
		// End of Code Modification - Wound Detail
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
		patch.Fill( idMath::ClampFloat( 0.7f, 3.0f, size * 0.45f ), &left );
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
			BuildCap( *FleshMesh( CARVE_FLESH ), points, rim, pos, st, patch.tris );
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
=====================
idCarveModel::CapPlane

The cross section where a body came apart, uneven, with the stump picture (skin, fat, muscle, bone)
stretched over it.
=====================
*/
void idCarveModel::CapPlane( const carveCut_t &cut, bool keepFar, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings ) {
	idList<int> loopStart, loopPoints;
	Loops( points, segments, loopStart, loopPoints );
	const idVec3 normal = keepFar ? -cut.normal : cut.normal;		// out of the part that stays
	idVec3 e1, e2;
	normal.NormalVectors( e1, e2 );
	// e1 x e2 points into the body, so the reversed rims already run counter clockwise in these axes

	idList<int> rim;
	idCapPatch patch;
	rim.SetGranularity( 512 );
	idVec3 center( 0.0f, 0.0f, 0.0f );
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
		if ( area > bestArea ) {
			bestArea = area;
			center = middle;
		}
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
	patch.Fill( idMath::ClampFloat( 0.7f, 2.0f, size * 0.4f ), NULL );

	const idVec2 middle( ( center - cut.point ) * e1, ( center - cut.point ) * e2 );
	idList<idVec3> pos;
	idList<idVec2> st;
	pos.SetNum( patch.p.Num() );
	st.SetNum( patch.p.Num() );
	for ( int i = 0; i < patch.p.Num(); i++ ) {
		const idVec2 &flat = patch.p[i];
		float rimDist = 0.0f, height = 0.0f;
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
			rimDist = idMath::Sqrt( nearest );
			height /= total;
			const idVec3 onPlane = cut.point + e1 * flat.x + e2 * flat.y;
			height += Min( rimDist, size * 0.4f ) * ( 0.15f + 0.6f * CarveNoise2( onPlane * ( 4.4f / Max( size, 2.0f ) ), cut.seed + 5 ) );
			pos[i] = onPlane + normal * height;
		}
		// the picture's limb fills 0.42 of the texture around its middle, whatever the shape of this one is
		idVec2 dir = flat - middle;
		const float dist = dir.Length();
		const float share = dist > 1e-4f ? 0.42f / ( dist + rimDist ) : 0.0f;
		st[i].Set( 0.5f + dir.x * share, 0.5f + dir.y * share );
	}
	BuildCap( *FleshMesh( CARVE_STUMP ), points, rim, pos, st, patch.tris );
}

/*
=====================
idCarveModel::AddBone

The broken end of the bone, sticking out of the flesh.
=====================
*/
void idCarveModel::AddBone( const carveCut_t &cut, bool keepFar ) {
	if ( cut.boneRadius <= 0.0f || !( keepFar ? cut.boneAtEnd : cut.boneAtStart ) ) {
		return;
	}
	const idVec3 out = keepFar ? -cut.normal : cut.normal;
	const idVec3 &edge = keepFar ? cut.gapEnd : cut.gapStart;
	const float gap = Max( 0.0f, ( cut.point - edge ) * out );
	const idVec3 from = edge - out * 2.0f;
	const float length = 2.0f + Min( gap, cut.boneRadius * 1.5f ) + cut.boneRadius * 1.5f;
	idVec3 e1, e2;
	out.NormalVectors( e1, e2 );

	idCarveMesh &stump = *FleshMesh( CARVE_STUMP );
	idJointBlend blend;
	blend.Add( cut.joint, 1.0f );
	const int SIDES = 9, RINGS = 3;
	int ring[RINGS][SIDES];
	for ( int r = 0; r < RINGS; r++ ) {
		for ( int s = 0; s < SIDES; s++ ) {
			const float angle = idMath::TWO_PI * s / SIDES;
			const float c = idMath::Cos( angle ), n = idMath::Sin( angle );
			// the last ring is the break: splinters of different length around the marrow
			const float along = r == 0 ? 0.0f : r == 1 ? length * 0.6f : length - cut.boneRadius * 1.3f * idMath::Fabs( CarveHash( s, keepFar, 3, cut.seed ) );
			const float radius = cut.boneRadius * ( r == 2 ? 0.8f : 1.0f );
			// only the middle of the stump picture is bone
			const float uv = 0.035f + 0.01f * r;
			ring[r][s] = AddBlendVert( *this, stump, from + out * along + ( e1 * c + e2 * n ) * radius, idVec2( 0.5f + c * uv, 0.5f + n * uv ), blend );
		}
	}
	const int marrow = AddBlendVert( *this, stump, from + out * ( length - cut.boneRadius * 1.6f ), idVec2( 0.5f, 0.5f ), blend );
	// e1 x e2 points along -out: angles run clockwise when seen from the tip
	for ( int s = 0; s < SIDES; s++ ) {
		const int n = ( s + 1 ) % SIDES;
		for ( int r = 0; r + 1 < RINGS; r++ ) {
			AddTri( stump, ring[r][s], ring[r + 1][n], ring[r + 1][s] );
			AddTri( stump, ring[r][s], ring[r][n], ring[r + 1][n] );
		}
		AddTri( stump, ring[RINGS - 1][s], ring[RINGS - 1][n], marrow );
	}
}

// Code Modification - Wound Detail: see carveHole_t
/*
=====================
idCarveModel::AddOffsetVert

A vertex that sits at an offset (bind pose) from the point the weights describe and moves with it.
=====================
*/
int idCarveModel::AddOffsetVert( idCarveMesh &mesh, const idList<carveWeight_t> &weights, const idVec3 &offset, const idVec2 &uv ) const {
	idList<carveWeight_t> moved = weights;
	for ( int i = 0; i < moved.Num(); i++ ) {
		moved[i].sw.ToVec3() += ( offset * moved[i].sw.w ) * jointAxis[ moved[i].joint ].Transpose();
	}
	return mesh.AddVert( uv, moved.Ptr(), moved.Num() );
}

/*
=====================
idCarveModel::BuildLip

Swollen, torn flesh around the rim: it starts inside the hole, rises over the cut edge and runs out on the skin.
=====================
*/
void idCarveModel::BuildLip( const carveHole_t &hole, const idList<capPoint_t> &points, const int *loop, int num ) {
	const int RINGS = 5;
	idCarveMesh &flesh = *FleshMesh( CARVE_FLESH );
	if ( num < 5 || flesh.tris.Num() >= MAX_LIP_INDEXES ) {
		return;
	}
	const float size = ( hole.extents.x + hole.extents.y + hole.extents.z ) / 3.0f;
	const float width = idMath::ClampFloat( 0.3f, 1.5f, size * 0.24f ) * hole.lip;

	// Which way is away from the hole: along the skin, across the rim. The whole rim votes on the side.
	idList<idVec3> normals, away;
	normals.SetNum( num );
	away.SetNum( num );
	float side = 0.0f;
	for ( int i = 0; i < num; i++ ) {
		const capPoint_t &p = points[ loop[i] ];
		normals[i] = p.normal + points[ loop[( i + 1 ) % num] ].normal + points[ loop[( i + num - 1 ) % num] ].normal;
		normals[i].Normalize();
		idVec3 tangent = points[ loop[( i + 2 ) % num] ].pos - points[ loop[( i + num - 2 ) % num] ].pos;
		tangent.Normalize();
		away[i] = tangent.Cross( normals[i] );
		away[i].Normalize();
		side += away[i] * ( p.pos - hole.center );
	}

	float along = 0.0f;
	int last[RINGS];
	float skipped = 0.0f;
	for ( int i = 0; i <= num; i++ ) {
		const int n = i % num;
		const capPoint_t &p = points[ loop[n] ];
		// the cut has far more points than the lip needs
		const float toNext = ( points[ loop[( n + 1 ) % num] ].pos - p.pos ).Length();
		if ( i > 0 && i < num && skipped + toNext < width * 0.45f ) {
			skipped += toNext;
			along += toNext;
			continue;
		}
		skipped = 0.0f;
		const idVec3 &normal = normals[n];
		const idVec3 out = side < 0.0f ? -away[n] : away[n];
		const float coarse = CarveNoise( p.pos * 0.9f, hole.seed + 5 );
		const float fine = CarveNoise( p.pos * 2.7f, hole.seed + 11 );
		const float w = width * Max( 0.35f, 1.0f + 0.55f * coarse + 0.5f * fine );
		const float rise = w * ( 0.3f + 0.12f * fine );
		// here and there a shred hangs into the hole
		const float shred = w * ( 0.35f + 3.0f * Max( 0.0f, fine + 0.4f * coarse - 0.3f ) );

		idList<carveWeight_t> weights;
		const idCarveMesh &mesh = *meshes[p.mesh];
		for ( int j = mesh.firstWeight[p.vert]; j < mesh.firstWeight[p.vert + 1]; j++ ) {
			weights.Append( mesh.weights[j] );
		}
		const idVec3 offsets[RINGS] = {
			out * -shred - normal * ( w * 0.4f + shred * 0.25f ),
			out * ( -0.12f * w ) + normal * ( rise * 0.6f ),
			out * ( 0.25f * w ) + normal * rise,
			out * ( 0.65f * w ) + normal * ( rise * 0.55f ),
			out * w - normal * 0.08f			// under the skin, so no edge shows
		};
		const float across[RINGS] = { -0.6f * w - shred, 0.0f, 0.4f * w, 0.85f * w, 1.3f * w };
		int ring[RINGS];
		for ( int r = 0; r < RINGS; r++ ) {
			ring[r] = AddOffsetVert( flesh, weights, offsets[r], idVec2( along / FLESH_TILE, 0.3f + across[r] / FLESH_TILE ) );
		}
		for ( int r = 0; i > 0 && r + 1 < RINGS; r++ ) {
			// front faces are clockwise
			if ( side > 0.0f ) {
				AddTri( flesh, last[r], ring[r], ring[r + 1] );
				AddTri( flesh, last[r], ring[r + 1], last[r + 1] );
			} else {
				AddTri( flesh, last[r], ring[r + 1], ring[r] );
				AddTri( flesh, last[r], last[r + 1], ring[r + 1] );
			}
		}
		memcpy( last, ring, sizeof( last ) );
		along += toNext;
	}
}

/*
=====================
idCarveModel::BuildSplat

Blood on the skin around the hole: the same triangles again, with a decal on them. The picture is wrapped
around the shot and its radius is the way from the hole, in the space of the hole, so it bends around the body and
ends before it comes out on the other side.
=====================
*/
void idCarveModel::BuildSplat( const carveHole_t &hole ) {
	const idField field( hole );
	const int numMeshes = meshes.Num();
	idCarveMesh &blood = *FleshMesh( CARVE_BLOOD );
	if ( blood.tris.Num() >= MAX_BLOOD_INDEXES ) {
		return;
	}
	// a picture holds four different splashes
	const idVec2 corner( 0.25f + 0.5f * ( hole.seed & 1 ), 0.25f + 0.5f * ( ( hole.seed >> 1 ) & 1 ) );
	const float reach = hole.splat * Min( hole.extents.y, hole.extents.z );
	const float maxEdge = Max( 1.0f, reach * 0.3f );
	const idBounds area = idBounds( hole.center ).Expand( hole.splat * Max( hole.extents.x, Max( hole.extents.y, hole.extents.z ) ) );

	idCarveMesh part;
	idList<idVec3> pos;
	pos.SetGranularity( 1024 );
	for ( int m = 0; m < numMeshes; m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN || !mesh.capped || mesh.whole != CARVE_WHOLE_NO ) {
			continue;
		}
		idList<idVec3> all;
		idList<int> remap;
		all.SetNum( mesh.NumVerts() );
		remap.SetNum( mesh.NumVerts() );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			all[v] = VertPos( mesh, v );
			remap[v] = -1;
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			idBounds bounds;
			bounds.Clear();
			for ( int i = 0; i < 3; i++ ) {
				bounds.AddPoint( all[ mesh.tris[t + i] ] );
			}
			if ( !bounds.IntersectsBounds( area ) ) {
				continue;
			}
			for ( int i = 0; i < 3; i++ ) {
				const int v = mesh.tris[t + i];
				if ( remap[v] < 0 ) {
					remap[v] = part.AddVert( mesh.st[v], &mesh.weights[ mesh.firstWeight[v] ], mesh.firstWeight[v + 1] - mesh.firstWeight[v] );
					pos.Append( all[v] );
				}
				part.tris.Append( remap[v] );
			}
		}
	}

	// the wrapping is only right at the vertexes, so large triangles need more of them
	idList<int> out;
	out.SetGranularity( 4096 );
	for ( int pass = 0; pass < 5; pass++ ) {
		idEdgeVerts edgeVerts;
		out.SetNum( 0, false );
		bool split = false;
		for ( int t = 0; t < part.tris.Num(); t += 3 ) {
			const int *v = &part.tris[t];
			const float r[3] = { field.ToUnit( pos[v[0]] ).Length(), field.ToUnit( pos[v[1]] ).Length(), field.ToUnit( pos[v[2]] ).Length() };
			int mid[3], num = 0;
			for ( int e = 0; e < 3; e++ ) {
				const int a = v[e], b = v[( e + 1 ) % 3];
				mid[e] = -1;
				// by the edge alone, so that both of its triangles agree
				const float length = ( pos[a] - pos[b] ).Length();
				if ( length < maxEdge || Min( r[e], r[( e + 1 ) % 3] ) > hole.splat + length / Min( hole.extents.y, hole.extents.z ) ) {
					continue;
				}
				mid[e] = edgeVerts.Find( a, b );
				if ( mid[e] < 0 ) {
					mid[e] = LerpVert( part, a, b, 0.5f );
					pos.Append( ( pos[a] + pos[b] ) * 0.5f );
					edgeVerts.Add( a, b, mid[e] );
				}
				num++;
			}
			SplitTri( v, mid, num, out );
			split |= num > 0;
		}
		if ( !split ) {
			break;
		}
		part.tris = out;
	}

	idList<float> dist;
	idList<int> remap;
	dist.SetNum( pos.Num() );
	remap.SetNum( pos.Num() );
	for ( int v = 0; v < pos.Num(); v++ ) {
		const idVec3 q = field.ToUnit( pos[v] );
		remap[v] = -1;
		idVec2 dir( q.y, q.z );
		const float across = dir.Normalize();
		if ( across < 1e-5f ) {
			dir.Set( 1.0f, 0.0f );
		}
		// The way along the shot counts in full (the plain length would hardly change along the sides of the
		// body, and the drops there would be long smears). The skin is hit at about -0.35.
		dist[v] = ( across + idMath::Fabs( q.x + 0.35f ) * hole.extents.x / Min( hole.extents.y, hole.extents.z ) ) / hole.splat;
		part.st[v] = corner + dir * ( 0.25f * Min( dist[v], 1.0f ) );
	}
	// Cut off at the end of the picture. A triangle that only touches it would otherwise stretch the picture's
	// rim, or its neighbour in the texture, over its whole length.
	idEdgeVerts ends;
	for ( int t = 0; t < part.tris.Num(); t += 3 ) {
		// The soaked part goes around a thin limb, but the drops don't come through to its far side, where the
		// picture would shrink to a point.
		const int *v = &part.tris[t];
		if ( Min( dist[v[0]], Min( dist[v[1]], dist[v[2]] ) ) > 0.5f ) {
			idVec3 normal = ( pos[v[2]] - pos[v[0]] ).Cross( pos[v[1]] - pos[v[0]] );
			normal.Normalize();
			if ( normal * hole.axis[0] > 0.35f ) {
				continue;
			}
		}
		int poly[4], num = 0;
		for ( int e = 0; e < 3; e++ ) {
			const int a = part.tris[t + e], b = part.tris[t + ( e + 1 ) % 3];
			if ( dist[a] < 1.0f ) {
				poly[num++] = a;
			}
			if ( ( dist[a] < 1.0f ) == ( dist[b] < 1.0f ) ) {
				continue;
			}
			int n = ends.Find( a, b );
			if ( n < 0 ) {
				const int s = Min( a, b ), d = Max( a, b );
				const float frac = ( 1.0f - dist[s] ) / ( dist[d] - dist[s] );
				n = LerpVert( part, s, d, frac );
				idVec2 out = part.st[n] - corner;
				out.Normalize();
				part.st[n] = corner + out * 0.25f;
				dist.Append( 1.0f );
				remap.Append( -1 );
				ends.Add( a, b, n );
			}
			poly[num++] = n;
		}
		for ( int i = 2; i < num; i++ ) {
			const int tri[3] = { poly[0], poly[i - 1], poly[i] };
			for ( int k = 0; k < 3; k++ ) {
				const int v = tri[k];
				if ( remap[v] < 0 ) {
					remap[v] = blood.AddVert( part.st[v], &part.weights[ part.firstWeight[v] ], part.firstWeight[v + 1] - part.firstWeight[v] );
				}
				blood.tris.Append( remap[v] );
			}
		}
	}
}

/*
=====================
idCarveModel::BuildRibs

Slices the skin around the hole at the height of every rib. Each slice, smoothed and moved inwards, is a rib.
=====================
*/
void idCarveModel::BuildRibs( const carveHole_t &hole, idCarveMesh &ribs ) const {
	typedef struct ribEnd_s {
		idVec3					pos;
		idVec3					normal;
		idList<carveWeight_t>	weights;
		int						next[2];
	} ribEnd_t;
	typedef struct ribPoint_s {
		idVec3					skin;
		idVec3					pos;
		idVec3					normal;
		idList<carveWeight_t>	weights;
	} ribPoint_t;

	const idField field( hole );
	idVec3 up = hole.ribs;
	const float pitch = up.Normalize();
	if ( pitch < 0.5f || Max( hole.extents.y, hole.extents.z ) < pitch * 0.5f ) {
		return;			// nothing to see through such a small hole
	}
	const float SHOWN = 1.3f;			// ribs end inside the flesh, this far out
	const float height = pitch * 0.21f, thick = pitch * 0.13f, depth = pitch * 0.32f;
	const idBounds area = idBounds( hole.center ).Expand( SHOWN * Max( hole.extents.x, Max( hole.extents.y, hole.extents.z ) ) );

	idList<idVec3> tris;
	idList<int> source;				// mesh, first index
	tris.SetGranularity( 1024 );
	source.SetGranularity( 1024 );
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN || !mesh.capped || mesh.whole != CARVE_WHOLE_NO ) {
			continue;
		}
		idList<idVec3> pos;
		pos.SetNum( mesh.NumVerts() );
		for ( int v = 0; v < pos.Num(); v++ ) {
			pos[v] = VertPos( mesh, v );
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			idBounds bounds;
			bounds.Clear();
			for ( int i = 0; i < 3; i++ ) {
				bounds.AddPoint( pos[ mesh.tris[t + i] ] );
			}
			if ( bounds.IntersectsBounds( area ) ) {
				for ( int i = 0; i < 3; i++ ) {
					tris.Append( pos[ mesh.tris[t + i] ] );
				}
				source.Append( m );
				source.Append( t );
			}
		}
	}

	// counted from the model's origin, so the ribs behind neighbouring holes are the same ones
	const float middle = hole.center * up;
	const float half = Min( Max( hole.extents.x, Max( hole.extents.y, hole.extents.z ) ), 12.0f );
	const int firstRib = (int)ceilf( ( middle - half ) / pitch ), lastRib = (int)floorf( ( middle + half ) / pitch );
	for ( int rib = firstRib; rib <= lastRib; rib++ ) {
		const float level = rib * pitch + 0.0137f;		// not exactly through a row of vertexes
		idList<ribEnd_t *> ends;
		for ( int s = 0; s < source.Num(); s += 2 ) {
			const idVec3 *p = &tris[s / 2 * 3];
			const float h[3] = { p[0] * up - level, p[1] * up - level, p[2] * up - level };
			if ( ( h[0] > 0.0f ) == ( h[1] > 0.0f ) && ( h[1] > 0.0f ) == ( h[2] > 0.0f ) ) {
				continue;
			}
			const idCarveMesh &mesh = *meshes[ source[s] ];
			idVec3 normal = ( p[2] - p[0] ).Cross( p[1] - p[0] );
			normal.Normalize();
			int pair[2], numPair = 0;
			for ( int e = 0; e < 3 && numPair < 2; e++ ) {
				const int n = ( e + 1 ) % 3;
				if ( ( h[e] > 0.0f ) == ( h[n] > 0.0f ) ) {
					continue;
				}
				const float t = h[e] / ( h[e] - h[n] );
				const idVec3 at = p[e] + ( p[n] - p[e] ) * t;
				int found = -1;
				for ( int i = 0; i < ends.Num() && found < 0; i++ ) {
					if ( ( ends[i]->pos - at ).LengthSqr() < 0.02f * 0.02f ) {
						found = i;
					}
				}
				if ( found < 0 ) {
					ribEnd_t *end = new ribEnd_t;
					end->pos = at;
					end->normal.Zero();
					end->next[0] = end->next[1] = -1;
					for ( int k = 0; k < 2; k++ ) {
						const int v = mesh.tris[ source[s + 1] + ( k ? n : e ) ];
						for ( int j = mesh.firstWeight[v]; j < mesh.firstWeight[v + 1]; j++ ) {
							AddWeight( end->weights, mesh.weights[j], k ? t : 1.0f - t );
						}
					}
					found = ends.Append( end );
				}
				ends[found]->normal += normal;
				pair[numPair++] = found;
			}
			if ( numPair < 2 || pair[0] == pair[1] || ends[ pair[0] ]->next[0] == pair[1] || ends[ pair[0] ]->next[1] == pair[1] ) {
				continue;
			}
			// where three pieces meet the chain just ends
			ribEnd_t &a = *ends[ pair[0] ], &b = *ends[ pair[1] ];
			if ( a.next[1] < 0 && b.next[1] < 0 ) {
				a.next[ a.next[0] >= 0 ] = pair[1];
				b.next[ b.next[0] >= 0 ] = pair[0];
			}
		}

		idList<byte> used;
		used.SetNum( ends.Num() );
		for ( int i = 0; i < used.Num(); i++ ) {
			used[i] = 0;
		}
		idList<idVec3> done;			// a coat over a shirt has two skins, but there is only one rib
		// open ends first, then what is left are rings
		for ( int start = 0; start < ends.Num() * 2; start++ ) {
			const int from = start % ends.Num();
			if ( used[from] || ( start < ends.Num() && ends[from]->next[1] >= 0 ) || ends[from]->next[0] < 0 ) {
				continue;
			}
			idList<int> chain;
			for ( int at = from; at >= 0; ) {
				used[at] = 1;
				chain.Append( at );
				const int n0 = ends[at]->next[0], n1 = ends[at]->next[1];
				at = n0 >= 0 && !used[n0] ? n0 : n1 >= 0 && !used[n1] ? n1 : -1;
			}
			// evenly spaced points. A ring starts somewhere outside of the hole, if it can.
			int offset = 0;
			const bool ring = start >= ends.Num() && chain.Num() > 2;
			if ( ring ) {
				float farthest = 0.0f;
				for ( int i = 0; i < chain.Num(); i++ ) {
					const float d = field.ToUnit( ends[ chain[i] ]->pos ).LengthSqr();
					if ( d > farthest ) {
						farthest = d;
						offset = i;
					}
				}
			}
			const float step = pitch * 0.4f;
			idList<ribPoint_t *> line;
			float carry = 0.0f;
			const int numPieces = ring ? chain.Num() : chain.Num() - 1;
			for ( int i = 0; i < numPieces; i++ ) {
				const ribEnd_t &a = *ends[ chain[( i + offset ) % chain.Num()] ], &b = *ends[ chain[( i + offset + 1 ) % chain.Num()] ];
				const float length = ( b.pos - a.pos ).Length();
				for ( ; carry < length; carry += step ) {
					const float t = carry / length;
					ribPoint_t *point = new ribPoint_t;
					point->skin = point->pos = a.pos + ( b.pos - a.pos ) * t;
					point->normal = a.normal * ( 1.0f - t ) + b.normal * t;
					for ( int j = 0; j < a.weights.Num(); j++ ) {
						AddWeight( point->weights, a.weights[j], 1.0f - t );
					}
					for ( int j = 0; j < b.weights.Num(); j++ ) {
						AddWeight( point->weights, b.weights[j], t );
					}
					line.Append( point );
				}
				carry -= length;
			}

			// each stretch of the line that passes behind the hole
			for ( int first = 0; first < line.Num(); ) {
				int num = 0;
				float nearest = 10.0f;
				int nearestPoint = 0;
				while ( first + num < line.Num() ) {
					const float d = field.ToUnit( line[first + num]->skin ).Length();
					if ( d > SHOWN ) {
						break;
					}
					if ( d < nearest ) {
						nearest = d;
						nearestPoint = first + num;
					}
					num++;
				}
				const int end = first + num;
				bool good = num >= 4 && nearest < 0.95f;
				for ( int i = 0; i < done.Num() && good; i++ ) {
					good = ( done[i] - line[nearestPoint]->skin ).LengthSqr() > pitch * pitch * 4.0f;
				}
				if ( !good ) {
					first = end + 1;
					continue;
				}
				done.Append( line[nearestPoint]->skin );

				// without the folds of clothes and muscles
				for ( int pass = 0; pass < 6; pass++ ) {
					idVec3 before = line[first]->pos, beforeNormal = line[first]->normal;
					for ( int i = first + 1; i + 1 < end; i++ ) {
						const idVec3 keep = line[i]->pos, keepNormal = line[i]->normal;
						line[i]->pos = ( before + line[i + 1]->pos ) * 0.25f + keep * 0.5f;
						line[i]->normal = ( beforeNormal + line[i + 1]->normal ) * 0.25f + keepNormal * 0.5f;
						before = keep;
						beforeNormal = keepNormal;
					}
				}

				// The shot broke the rib in its way, and now and then the ones beside it. The two halves of
				// a broken rib are two tubes with splintered ends.
				const bool broken = nearest < 0.35f || CarveHash( rib, 3, 7, hole.seed ) > 0.35f;
				const float gap = nearest < 0.35f ? 0.4f : 0.2f;
				const float gapAt = nearest < 0.35f ? 0.0f : 0.35f * CarveHash( rib, 5, 1, hole.seed );
				int from[2] = { first, end }, to[2] = { end, end };
				if ( broken ) {
					const int center = nearestPoint + (int)( gapAt * num );
					const int halfGap = Max( 1, (int)( gap * num * 0.5f ) );
					to[0] = idMath::ClampInt( first, end, center - halfGap );
					from[1] = idMath::ClampInt( to[0], end, center + halfGap );
				}
				for ( int piece = 0; piece < 2; piece++ ) {
					const int count = to[piece] - from[piece];
					if ( count < 3 ) {
						continue;
					}
					const int SIDES = 6;
					int last[SIDES + 1];
					for ( int i = 0; i < count; i++ ) {
						const ribPoint_t &p = *line[ from[piece] + i ];
						idVec3 tangent = line[ from[piece] + Min( i + 1, count - 1 ) ]->pos - line[ from[piece] + Max( i - 1, 0 ) ]->pos;
						tangent.Normalize();
						idVec3 outward = p.normal - tangent * ( p.normal * tangent );
						outward -= up * ( outward * up );
						if ( outward.Normalize() < 0.05f ) {
							outward = tangent.Cross( up );
							outward.Normalize();
						}
						const bool snapped = broken && i == ( piece == 0 ? count - 1 : 0 );
						const idVec3 center = p.pos - outward * depth;
						int now[SIDES + 1];
						for ( int s = 0; s <= SIDES; s++ ) {
							const float angle = idMath::TWO_PI * ( s % SIDES ) / SIDES;
							idVec3 at = center + up * ( idMath::Cos( angle ) * height ) + outward * ( idMath::Sin( angle ) * thick );
							if ( snapped ) {
								const float splinter = ( 0.5f + 0.9f * idMath::Fabs( CarveHash( s % SIDES, rib, piece, hole.seed ) ) ) * step;
								at += ( center - at ) * 0.35f + tangent * ( piece == 0 ? splinter : -splinter );
							}
							now[s] = AddOffsetVert( ribs, p.weights, at - p.skin,
								idVec2( ( from[piece] + i ) * step / ( pitch * 4.0f ) + rib * 0.37f, (float)s / SIDES ) );
						}
						for ( int s = 0; s < SIDES && i > 0; s++ ) {
							// ( up, outward, tangent ) can have either hand
							if ( up.Cross( outward ) * tangent > 0.0f ) {
								AddTri( ribs, last[s], now[s], now[s + 1] );
								AddTri( ribs, last[s], now[s + 1], last[s + 1] );
							} else {
								AddTri( ribs, last[s], now[s + 1], now[s] );
								AddTri( ribs, last[s], last[s + 1], now[s + 1] );
							}
						}
						if ( snapped ) {
							const int marrow = AddOffsetVert( ribs, p.weights, center - p.skin, idVec2( 0.5f, 0.5f ) );
							for ( int s = 0; s < SIDES; s++ ) {
								AddTri( ribs, now[s], now[s + 1], marrow );
							}
						}
						memcpy( last, now, sizeof( last ) );
					}
				}
				first = end + 1;
			}
			line.DeleteContents( true );
		}
		ends.DeleteContents( true );
	}
}
// End of Code Modification - Wound Detail

/*
=====================
idCarveModel::Compact

Drops vertexes no triangle uses any more; they would still be skinned every frame.
=====================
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
=====================
idCarveModel::Hole
=====================
*/
bool idCarveModel::Hole( const carveHole_t &hole, idList<carveOpening_t> *openings ) {
	idList<capPoint_t> points;
	idList<int> segments;
	const idField field( hole );
	// Code Modification - Wound Detail: the ribs follow the skin that is about to go
	idCarveMesh ribs;
	if ( hole.ribs.LengthSqr() > 0.0f && boneShader && FleshMesh( CARVE_BONE )->tris.Num() < MAX_BONE_INDEXES ) {
		BuildRibs( hole, ribs );
	}
	// End of Code Modification - Wound Detail
	if ( !Cut( field, points, segments ) ) {
		return false;
	}
	// Code Modification - Wound Detail
	if ( hole.splat > 1.0f && bloodShader ) {
		BuildSplat( hole );
	}
	if ( ribs.tris.Num() ) {
		idCarveMesh &bone = *FleshMesh( CARVE_BONE );
		const int first = bone.NumVerts();
		for ( int v = 0; v < ribs.NumVerts(); v++ ) {
			bone.AddVert( ribs.st[v], &ribs.weights[ ribs.firstWeight[v] ], ribs.firstWeight[v + 1] - ribs.firstWeight[v] );
		}
		for ( int i = 0; i < ribs.tris.Num(); i++ ) {
			bone.tris.Append( first + ribs.tris[i] );
		}
	}
	// End of Code Modification - Wound Detail
	CapHole( hole, points, segments, openings );
	for ( int i = 0; i < meshes.Num(); i++ ) {
		if ( meshes[i]->touched ) {
			Compact( *meshes[i] );
		}
	}
	return true;
}

/*
=====================
idCarveModel::Split
=====================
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
	AddBone( cut, keepFar );

	const idMat3 fallbackInverse = jointAxis[fallback].Transpose();
	for ( int m = 0; m < meshes.Num(); m++ ) {
		idCarveMesh &mesh = *meshes[m];
		if ( mesh.touched ) {
			Compact( mesh );
		}
		for ( int i = 0; i < mesh.weights.Num(); i++ ) {
			carveWeight_t &w = mesh.weights[i];
			if ( keepJoint[w.joint] ) {
				continue;
			}
			// the same bind pose position, expressed in the fallback joint
			const idVec3 p = w.sw.ToVec3() * jointAxis[w.joint] + jointOrigin[w.joint] * w.sw.w;
			w.sw.ToVec3() = ( p - jointOrigin[fallback] * w.sw.w ) * fallbackInverse;
			w.joint = fallback;
			mesh.touched = true;
		}
	}
	return true;
}

/*
=====================
idCarveModel::CheckCut
=====================
*/
bool idCarveModel::CheckCut( carveCut_t &cut ) const {
	idList<byte> farMask;
	JointMask( cut.child, farMask );
	const idField field( cut, false );
	cut.farOwnVerts = cut.farVerts = cut.nearVerts = 0;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind >= CARVE_BONE ) {
			continue;		// blood and ribs don't make a body part
		}
		idList<float> wFar, wOther;
		CutWeights( mesh, cut, farMask, wFar, wOther );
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
=====================
idCarveModel::LimbRadius

How thick the limb is at the cut.
=====================
*/
float idCarveModel::LimbRadius( const carveCut_t &cut ) const {
	float sum = 0.0f;
	int num = 0;
	idList<byte> farMask;
	JointMask( cut.child, farMask );
	for ( int m = 0; m < meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN ) {
			continue;
		}
		idList<float> wFar, wOther;
		CutWeights( mesh, cut, farMask, wFar, wOther );
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			if ( wOther[v] > 0.5f ) {
				continue;
			}
			const idVec3 d = VertPos( mesh, v ) - cut.point;
			const float h = d * cut.normal;
			if ( idMath::Fabs( h ) < 3.0f ) {
				sum += ( d - cut.normal * h ).Length();
				num++;
			}
		}
	}
	return num < 4 ? 0.0f : sum / num;
}

/*
=====================
idCarveModel::CutAtJoint
=====================
*/
bool idCarveModel::CutAtJoint( int child, int seed, carveCut_t &cut ) const {
	const int numJoints = jointParent.Num();
	if ( child <= 0 || child >= numJoints || jointParent[child] < 0 ) {
		return false;
	}
	// along the limb, which often doesn't continue the bone that leads to it (a shoulder, a hip)
	int next = -1;
	for ( int i = child + 1; i < numJoints; i++ ) {
		if ( jointParent[i] == child && ( next < 0 || ( jointOrigin[i] - jointOrigin[child] ).LengthSqr() > ( jointOrigin[next] - jointOrigin[child] ).LengthSqr() ) ) {
			next = i;
		}
	}
	cut = carveCut_t();
	if ( next < 0 || ( jointOrigin[next] - jointOrigin[child] ).LengthSqr() < 1.0f ) {
		return false;
	}
	cut.joint = child;
	cut.child = next;
	cut.normal = jointOrigin[next] - jointOrigin[child];
	cut.point = jointOrigin[child] + cut.normal * 0.15f;
	cut.gapStart = cut.gapEnd = cut.point;
	cut.normal.Normalize();
	cut.seed = seed;
	cut.boneAtStart = cut.boneAtEnd = true;
	cut.boneRadius = idMath::ClampFloat( 0.35f, 2.0f, 0.2f * LimbRadius( cut ) );
	return CheckCut( cut );
}

/*
=====================
idCarveModel::FindCut
=====================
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
		// a chunk that reaches past a joint has eaten the end of this bone
		cut.boneAtStart = best.from > 0.05f;
		cut.boneAtEnd = best.to < 0.95f;
		cut.point = jointOrigin[cut.joint] + cut.normal * ( ( best.from + best.to ) * 0.5f );
		cut.gapStart = jointOrigin[cut.joint] + cut.normal * best.from;
		cut.gapEnd = jointOrigin[cut.joint] + cut.normal * best.to;
		cut.normal.Normalize();
		cut.seed = hole.seed;

		const float radius = LimbRadius( cut );
		if ( radius <= 0.0f || best.depth < Max( 0.25f, boneScale * radius ) ) {
			continue;
		}
		cut.boneRadius = idMath::ClampFloat( 0.35f, 2.0f, 0.2f * radius );
		if ( CheckCut( cut ) ) {
			return true;
		}
	}
	return false;
}

/*
=====================
idCarveModel::JointBounds
=====================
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
				if ( joints[ mesh.weights[i].joint ] ) {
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
// End of Code Modification - Carving
