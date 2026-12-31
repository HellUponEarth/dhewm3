/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "idlib/math/Matrix.h"
#include "idlib/math/Random.h"
#include "idlib/bv/Bounds.h"
#include "idlib/containers/List.h"

#include "renderer/CarveMesh.h"

/*
===============================================================================

	Tetra Flesh

	Turns a chunk that was cut out of a monster into something idSoftTets can stretch
	and tear: tetrahedra on a coarse grid, grains of flesh, and vertices that follow them.

===============================================================================
*/

static const float	TETRA_CELL			= 2.6f;		// wanted size of a cell, units
static const float	TETRA_GRAIN_VOLUME	= 26.0f;	// wanted size of a grain, units^3
static const int	TETRA_MOST_CELLS	= 3;		// across a chunk, 4 at most. With 4 a large piece costs almost twice as much per frame
static const int	TETRA_MOST_GRAINS	= 10;		// every grain is cut by most of the others, so this costs time squared
static const float	TETRA_CAP_CELL		= 1.8f;		// size of the triangles between the grains. They only show once it tears
static const float	TETRA_FIBRE			= 0.55f;	// grains are this much longer along the muscle

// a cube is five tetrahedra. Every other cube is mirrored, so that the faces of neighbours fit
static const int	cubeTets[5][4] = { { 0, 3, 5, 6 }, { 1, 0, 3, 5 }, { 2, 0, 3, 6 }, { 4, 0, 5, 6 }, { 7, 3, 5, 6 } };

/*
===============================================================================

	tetShape_t

	Finds the four weights of a point in a tetrahedron. Every vertex asks this of many of
	them, so what doesn't depend on the point is worked out once.

===============================================================================
*/
typedef struct tetShape_s {
	idVec3		origin;
	idVec3		rows[3];

	void		Init( const tetraFlesh_t &tetra, const int tet );
				// returns how far outside the point is ( 0 = inside )
	float		Weights( const idVec3 &p, float weight[4] ) const;
} tetShape_t;

/*
====================
tetShape_s::Init
====================
*/
void tetShape_s::Init( const tetraFlesh_t &tetra, const int tet ) {
	const short *n = tetra.tets[tet];
	origin = tetra.nodes[n[0]].rest;
	const idVec3 a = tetra.nodes[n[1]].rest - origin;
	const idVec3 b = tetra.nodes[n[2]].rest - origin;
	const idVec3 c = tetra.nodes[n[3]].rest - origin;
	const float scale = 1.0f / ( a * b.Cross( c ) );
	rows[0] = b.Cross( c ) * scale;
	rows[1] = c.Cross( a ) * scale;
	rows[2] = a.Cross( b ) * scale;
}

/*
====================
tetShape_s::Weights
====================
*/
float tetShape_s::Weights( const idVec3 &p, float weight[4] ) const {
	const idVec3 d = p - origin;
	weight[1] = d * rows[0];
	weight[2] = d * rows[1];
	weight[3] = d * rows[2];
	weight[0] = 1.0f - weight[1] - weight[2] - weight[3];
	const float least = Min( Min( weight[0], weight[1] ), Min( weight[2], weight[3] ) );
	return ( least < 0.0f ) ? -least : 0.0f;
}

/*
====================
TetCenter
====================
*/
static idVec3 TetCenter( const tetraFlesh_t &tetra, const int tet ) {
	const short *n = tetra.tets[tet];
	return ( tetra.nodes[n[0]].rest + tetra.nodes[n[1]].rest + tetra.nodes[n[2]].rest + tetra.nodes[n[3]].rest ) * 0.25f;
}

/*
====================
FindTetraJoint

	The joint for a node as this grain sees it, a new one if there is none
====================
*/
static int FindTetraJoint( tetraFlesh_t &tetra, const int node, const int grain ) {
	for ( int i = 0; i < tetra.numJoints; i++ ) {
		if ( tetra.joints[i].node == node && tetra.joints[i].grain == grain ) {
			return i;
		}
	}
	if ( tetra.numJoints >= MAX_TETRA_JOINTS ) {
		return -1;
	}
	tetraJoint_t &joint = tetra.joints[tetra.numJoints];
	joint.node = node;
	joint.grain = grain;
	joint.tet = -1;
	joint.corner = -1;
	float nearest = idMath::INFINITY;
	for ( int t = 0; t < tetra.numTets; t++ ) {
		if ( tetra.grain[t] != grain ) {
			continue;
		}
		for ( int k = 0; k < 4; k++ ) {
			if ( tetra.tets[t][k] == node ) {
				joint.tet = t;
				joint.corner = k;
				return tetra.numJoints++;
			}
		}
		const float dist = ( TetCenter( tetra, t ) - tetra.nodes[node].rest ).LengthSqr();
		if ( dist < nearest ) {
			nearest = dist;
			joint.tet = t;
		}
	}
	return ( joint.tet >= 0 ) ? tetra.numJoints++ : -1;
}

/*
====================
idCarveModel::FillTetra
====================
*/
bool idCarveModel::FillTetra( const carveHole_t &hole, tetraFlesh_t &tetra ) {
	memset( &tetra, 0, sizeof( tetra ) );
	tetra.axis = hole.axis;
	const idMat3 inverse = hole.axis.Transpose();
	idList<vertRef_t> all;
	all.SetGranularity( 4096 );
	idBounds box;
	box.Clear();
	for ( int m = 0; m < meshes.Num(); m++ ) {
		for ( int v = 0; v < meshes[m]->NumVerts() && meshes[m]->tris.Num(); v++ ) {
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
	tetra.size = ( Max( size.x, 0.5f ) + size.y + size.z ) / 6.0f;

	// the cells, those with flesh in them. A bit larger than the chunk, or a flat one would have no volume
	int cells[3];
	idVec3 cell;
	for ( int i = 0; i < 3; i++ ) {
		const float length = Max( size[i], 0.8f ) * 1.02f;
		cells[i] = idMath::ClampInt( 1, ( i == 0 ) ? 2 : TETRA_MOST_CELLS, idMath::FtoiFast( length / TETRA_CELL + 0.5f ) );
		cell[i] = length / cells[i];
		box[0][i] -= ( length - size[i] ) * 0.5f;
	}
	byte filled[2 * 4 * 4];
	memset( filled, 0, sizeof( filled ) );
	for ( int v = 0; v < all.Num(); v++ ) {
		const idVec3 at = ( all[v].pos - hole.center ) * inverse - box[0];
		int c[3];
		for ( int i = 0; i < 3; i++ ) {
			c[i] = idMath::ClampInt( 0, cells[i] - 1, (int)( at[i] / cell[i] ) );
		}
		filled[c[0] + 2 * ( c[1] + 4 * c[2] )] = 1;
	}
	int nodeAt[3][5][5];
	memset( nodeAt, -1, sizeof( nodeAt ) );
	for ( int z = 0; z < cells[2]; z++ ) {
		for ( int y = 0; y < cells[1]; y++ ) {
			for ( int x = 0; x < cells[0]; x++ ) {
				const idVec3 middle = box[0] + idVec3( ( x + 0.5f ) * cell.x, ( y + 0.5f ) * cell.y, ( z + 0.5f ) * cell.z );
				const bool inside = Square( middle.x / hole.extents.x ) + Square( middle.y / hole.extents.y ) + Square( middle.z / hole.extents.z ) < 1.0f;
				if ( !inside && !filled[x + 2 * ( y + 4 * z )] ) {
					continue;
				}
				const int mirror = ( ( x + y + z ) & 1 ) ? 1 : 0;
				for ( int t = 0; t < 5; t++ ) {
					for ( int k = 0; k < 4; k++ ) {
						const int corner = cubeTets[t][k] ^ mirror;
						const int nx = x + ( corner & 1 ), ny = y + ( ( corner >> 1 ) & 1 ), nz = z + ( corner >> 2 );
						int &node = nodeAt[nx][ny][nz];
						if ( node < 0 ) {
							node = tetra.numNodes++;
							softCorner_t &n = tetra.nodes[node];
							n.rest = hole.center + ( box[0] + idVec3( nx * cell.x, ny * cell.y, nz * cell.z ) ) * hole.axis;
							if ( !SkinCorner( all, n ) ) {
								return false;
							}
						}
						tetra.tets[tetra.numTets][k] = node;
					}
					tetra.numTets++;
				}
			}
		}
	}
	Flatten( all );

	// Grains: seeds as far from each other as possible, each takes what is nearest to it. Distances count less along
	// the muscle. The seed of the hole decides, so a savegame gets the same ones.
	idRandom random( hole.seed );
	const idVec3 metric( 1.0f, TETRA_FIBRE, 1.0f );
	const float volume = size.x * size.y * size.z * 0.6f;
	int numGrains = idMath::ClampInt( 2, TETRA_MOST_GRAINS, idMath::FtoiFast( volume / TETRA_GRAIN_VOLUME + 1.0f ) );
	numGrains = Min( numGrains, tetra.numTets );
	idVec3 seeds[MAX_TETRA_GRAINS];
	for ( int g = 0; g < numGrains; g++ ) {
		int best = random.RandomInt( tetra.numTets );
		float farthest = -1.0f;
		for ( int t = 0; t < tetra.numTets && g > 0; t++ ) {
			const idVec3 at = ( TetCenter( tetra, t ) - hole.center ) * inverse;
			float dist = idMath::INFINITY;
			for ( int other = 0; other < g; other++ ) {
				const idVec3 d = at - seeds[other];
				dist = Min( dist, idVec3( d.x * metric.x, d.y * metric.y, d.z * metric.z ).LengthSqr() );
			}
			dist *= 0.5f + random.RandomFloat();		// uneven
			if ( dist > farthest ) {
				farthest = dist;
				best = t;
			}
		}
		seeds[g] = ( TetCenter( tetra, best ) - hole.center ) * inverse;
	}

	// cut the chunk along the planes between the seeds
	idCarveModel parts[MAX_TETRA_GRAINS];
	int grainOf[MAX_TETRA_GRAINS];
	for ( int g = 0; g < numGrains; g++ ) {
		parts[g].Take( *this );
		// the nearest planes first: they take away what the ones further off would have to cut
		int order[MAX_TETRA_GRAINS];
		float distance[MAX_TETRA_GRAINS];
		int numOthers = 0;
		for ( int other = 0; other < numGrains; other++ ) {
			if ( other == g ) {
				continue;
			}
			const idVec3 d = seeds[other] - seeds[g];
			distance[other] = idVec3( d.x * metric.x, d.y * metric.y, d.z * metric.z ).LengthSqr();
			int at = numOthers++;
			for ( ; at > 0 && distance[order[at - 1]] > distance[other]; at-- ) {
				order[at] = order[at - 1];
			}
			order[at] = other;
		}
		for ( int i = 0; i < numOthers; i++ ) {
			const int other = order[i];
			const int a = Min( g, other ), b = Max( g, other );
			const idVec3 d = seeds[b] - seeds[a];
			idVec3 normal( d.x * Square( metric.x ), d.y * Square( metric.y ), d.z * Square( metric.z ) );
			if ( normal.Normalize() < 1e-4f ) {
				continue;
			}
			// most planes don't touch what the others left of it. A cut strays a little, so near ones count
			const idVec3 point = hole.center + ( ( seeds[a] + seeds[b] ) * 0.5f ) * hole.axis;
			const idVec3 out = ( normal * hole.axis ) * ( ( g == b ) ? -1.0f : 1.0f );
			bool touches = false;
			for ( int m = 0; m < parts[g].meshes.Num() && !touches; m++ ) {
				const idCarveMesh &mesh = *parts[g].meshes[m];
				for ( int v = 0; v < mesh.NumVerts() && !touches; v++ ) {
					touches = ( ( parts[g].VertPos( mesh, v ) - point ) * out > -0.8f );
				}
			}
			if ( !touches ) {
				continue;
			}
			// both grains get the same ragged cut
			parts[g].Slice( point, normal * hole.axis, g == b, a * MAX_TETRA_GRAINS + b, TETRA_CAP_CELL );
		}
		int numTris = 0;
		for ( int m = 0; m < parts[g].meshes.Num(); m++ ) {
			numTris += parts[g].meshes[m]->tris.Num();
		}
		grainOf[g] = ( numTris > 0 ) ? tetra.numGrains++ : -1;
	}
	for ( int t = 0; t < tetra.numTets; t++ ) {
		const idVec3 at = ( TetCenter( tetra, t ) - hole.center ) * inverse;
		float nearest = idMath::INFINITY;
		for ( int g = 0; g < numGrains; g++ ) {
			const idVec3 d = at - seeds[g];
			const float dist = idVec3( d.x * metric.x, d.y * metric.y, d.z * metric.z ).LengthSqr();
			if ( grainOf[g] >= 0 && dist < nearest ) {
				nearest = dist;
				tetra.grain[t] = grainOf[g];
			}
		}
	}

	tetShape_t shapes[MAX_TETRA_TETS];
	for ( int t = 0; t < tetra.numTets; t++ ) {
		shapes[t].Init( tetra, t );
	}
	idList<idCarveMesh *> result;
	bool fits = tetra.numGrains > 0;
	for ( int g = 0; g < numGrains && fits; g++ ) {
		const int grain = grainOf[g];
		float deepest = -idMath::INFINITY;
		for ( int m = 0; m < parts[g].meshes.Num(); m++ ) {
			const idCarveMesh &mesh = *parts[g].meshes[m];
			if ( mesh.tris.Num() == 0 ) {
				continue;
			}
			idCarveMesh &out = *MergeInto( result, mesh );
			const int first = out.NumVerts();
			for ( int v = 0; v < mesh.NumVerts() && fits; v++ ) {
				const idVec3 p = parts[g].VertPos( mesh, v );
				float weight[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
				int tet = 0;
				float nearest = idMath::INFINITY;
				for ( int t = 0; t < tetra.numTets && nearest > 0.0f; t++ ) {
					float w[4];
					const float outside = shapes[t].Weights( p, w );
					if ( outside < nearest ) {
						nearest = outside;
						tet = t;
						memcpy( weight, w, sizeof( weight ) );
					}
				}
				float total = 0.0f;
				for ( int k = 0; k < 4; k++ ) {
					weight[k] = Max( weight[k], 0.0f );
					total += weight[k];
				}
				carveWeight_t w[4];
				int num = 0;
				for ( int k = 0; k < 4; k++ ) {
					weight[k] /= total;
					if ( weight[k] < 0.0001f ) {
						continue;
					}
					const int node = tetra.tets[tet][k];
					w[num].joint = FindTetraJoint( tetra, node, grain );
					w[num].sw.ToVec3() = ( p - tetra.nodes[node].rest ) * weight[k];
					w[num].sw.w = weight[k];
					fits &= ( w[num++].joint >= 0 );
				}
				out.AddVert( mesh.st[v], w, num );
				// The strand comes out of the back of the grain, near its middle
				const idVec3 at = ( p - hole.center ) * inverse - seeds[g];
				const float depth = at.x - idMath::Fabs( at.y ) - idMath::Fabs( at.z );
				if ( mesh.kind == CARVE_FLESH && depth > deepest ) {
					deepest = depth;
					tetra.strandTet[grain] = tet;
					tetra.strandWeight[grain].Set( weight[0], weight[1], weight[2], weight[3] );
				}
			}
			for ( int i = 0; i < mesh.tris.Num(); i++ ) {
				out.tris.Append( first + mesh.tris[i] );
			}
		}
	}
	for ( int m = 0; m < meshes.Num(); m++ ) {
		delete meshes[m];
	}
	meshes = result;
	if ( !fits ) {
		return false;
	}

	// a strand holds the grain it belongs to, not its neighbour
	int used[MAX_TETRA_GRAINS];
	for ( int g = 0; g < tetra.numGrains; g++ ) {
		used[g] = 1;
		int tet = tetra.strandTet[g];
		if ( tetra.grain[tet] == g && tetra.strandWeight[g].LengthSqr() > 0.0f ) {
			continue;
		}
		const float *w = tetra.strandWeight[g].ToFloatPtr();
		idVec3 at( 0.0f, 0.0f, 0.0f );
		for ( int k = 0; k < 4; k++ ) {
			at += tetra.nodes[tetra.tets[tet][k]].rest * w[k];
		}
		// where it comes out stays the same: a point beside a tetrahedron moves along with it just as well
		float nearest = idMath::INFINITY;
		used[g] = 0;
		for ( int t = 0; t < tetra.numTets; t++ ) {
			if ( tetra.grain[t] != g ) {
				continue;
			}
			float weight[4];
			const float outside = shapes[t].Weights( at, weight );
			if ( outside < nearest ) {
				nearest = outside;
				tetra.strandTet[g] = t;
				tetra.strandWeight[g].Set( weight[0], weight[1], weight[2], weight[3] );
				used[g] = 1;
			}
		}
	}

	const int numJoints = tetra.NumJoints();
	jointAxis.SetNum( numJoints );
	jointOrigin.SetNum( numJoints );
	jointParent.SetNum( numJoints );
	for ( int j = 0; j < numJoints; j++ ) {
		jointAxis[j].Identity();
		jointParent[j] = -1;
		if ( j < tetra.numJoints ) {
			jointOrigin[j] = tetra.nodes[tetra.joints[j].node].rest;
		} else {
			// only the normals depend on this: a strand with some length
			const int at = ( j - tetra.numJoints ) % SOFT_STRAND_JOINTS;
			jointOrigin[j] = tetra.nodes[0].rest + idVec3( ( at == 0 ) ? 0.0f : ( at == 3 ) ? 6.0f : 3.0f, 0.0f, 0.0f );
		}
	}
	AddStrands( tetra.numJoints, tetra.numGrains, used, tetra.size );
	return true;
}
