/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See snd_acoustics.h. This code runs on the sound tracer's thread and, for sounds that just started, on the
// main thread, so it only touches the data it is given: no engine calls, no idHeap.
//
// Why the CPU and not the GPU's ray tracing world: that one only holds what the current view needs (surfaces
// in view and the shadow casters of lights in view), so a room would sound different depending on where the
// player looks, and the answers would come back a frame or two late. Sound needs a few thousand rays per
// update, which one CPU core does in a few milliseconds without taking anything from the frame.

#include "sys/platform.h"

#include <stdlib.h>
#include <float.h>

#include "idlib/math/Math.h"
#include "sound/sound.h"
#include "sound/snd_acoustics.h"

static const float SPEED_OF_SOUND		= 343.0f;	// meters per second
static const float SURFACE_EPSILON		= 0.25f;	// Doom units a ray keeps away from the surface it starts on

typedef struct {
	float	absorption[ACOUSTIC_BANDS];		// energy a reflection loses, 0 .. 1
	float	wallLoss[ACOUSTIC_BANDS];		// dB a wall of it takes from what goes through
} acousticMaterialInfo_t;

// Rounded from common tables of absorption coefficients and sound reduction indexes for building materials.
// The bare numbers for steel and concrete give the long tails of an empty hall; Doom 3's rooms are full of
// pipes, panels and machines that are only painted on, so the hard materials absorb a bit more here.
static const acousticMaterialInfo_t acousticMaterials[ACOUSTIC_NUM_MATS] = {
	{ { 0.12f, 0.12f, 0.18f }, { 18.0f, 30.0f, 42.0f } },	// default
	{ { 0.10f, 0.08f, 0.12f }, { 16.0f, 28.0f, 38.0f } },	// metal
	{ { 0.05f, 0.06f, 0.12f }, { 30.0f, 45.0f, 58.0f } },	// stone
	{ { 0.25f, 0.45f, 0.60f }, { 10.0f, 18.0f, 30.0f } },	// flesh
	{ { 0.18f, 0.12f, 0.12f }, { 14.0f, 22.0f, 30.0f } },	// wood
	{ { 0.20f, 0.40f, 0.55f }, {  4.0f,  8.0f, 14.0f } },	// cardboard
	{ { 0.02f, 0.02f, 0.04f }, { 20.0f, 30.0f, 40.0f } },	// liquid
	{ { 0.20f, 0.07f, 0.05f }, { 14.0f, 24.0f, 32.0f } },	// glass
	{ { 0.12f, 0.12f, 0.15f }, { 10.0f, 18.0f, 28.0f } },	// plastic
	{ { 1.00f, 1.00f, 1.00f }, { 99.0f, 99.0f, 99.0f } },	// sky
};

// energy the air takes per meter
static const float airAbsorption[ACOUSTIC_BANDS] = { 0.0003f, 0.0011f, 0.0090f };
static const float bandFrequency[ACOUSTIC_BANDS] = { 250.0f, 1000.0f, 5000.0f };

/*
====================
AcousticAbsorption
====================
*/
float AcousticAbsorption( int material, int band ) {
	return acousticMaterials[material & ~ACOUSTIC_TWOSIDED].absorption[band];
}

/*
===============================================================================

	idAcousticRandom

	idRandom only has 15 good bits and lives on the main thread

===============================================================================
*/

class idAcousticRandom {
public:
					idAcousticRandom( int seed ) { state = (unsigned int)seed * 2654435769u + 1013904223u; Float(); }
	float			Float( void ) {	// 0 <= x < 1
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		if ( state == 0 ) {
			state = 1;
		}
		return ( state >> 8 ) * ( 1.0f / 16777216.0f );
	}
	idVec3			Direction( void ) {
		const float z = Float() * 2.0f - 1.0f;
		const float a = Float() * idMath::TWO_PI;
		const float r = sqrtf( Max( 0.0f, 1.0f - z * z ) );
		return idVec3( r * cosf( a ), r * sinf( a ), z );
	}
private:
	unsigned int	state;
};

/*
================================================================================================

	Bounding volume hierarchies

================================================================================================
*/

typedef struct {
	float	mins[3];
	float	maxs[3];
	float	center[3];
	int		index;
} buildItem_t;

typedef struct {
	float	mins[3];
	float	maxs[3];
	int		count;
} buildBin_t;

static const int BVH_BINS		= 12;
static const int BVH_LEAF		= 4;
static const int BVH_MAX_DEPTH	= 48;		// deeper parts become one big leaf, so the traversal stacks never overflow

/*
====================
ClearBin
====================
*/
static void ClearBin( buildBin_t &b ) {
	b.mins[0] = b.mins[1] = b.mins[2] = FLT_MAX;
	b.maxs[0] = b.maxs[1] = b.maxs[2] = -FLT_MAX;
	b.count = 0;
}

/*
====================
GrowBin
====================
*/
static void GrowBin( buildBin_t &b, const float mins[3], const float maxs[3], int count ) {
	for ( int i = 0; i < 3; i++ ) {
		b.mins[i] = Min( b.mins[i], mins[i] );
		b.maxs[i] = Max( b.maxs[i], maxs[i] );
	}
	b.count += count;
}

/*
====================
BinArea
====================
*/
static float BinArea( const buildBin_t &b ) {
	if ( !b.count ) {
		return 0.0f;
	}
	const float x = b.maxs[0] - b.mins[0], y = b.maxs[1] - b.mins[1], z = b.maxs[2] - b.mins[2];
	return x * y + y * z + z * x;
}

/*
====================
BinForCenter
====================
*/
static ID_INLINE int BinForCenter( float center, float mins, float scale ) {
	return idMath::ClampInt( 0, BVH_BINS - 1, (int)( ( center - mins ) * scale ) );
}

/*
====================
BuildNodes_r

	Binned surface area heuristic. Reorders the items so that a leaf's are next to each other.
====================
*/
static void BuildNodes_r( idAcousticArray<acousticNode_t> &nodes, buildItem_t *items, int first, int count, int depth ) {
	const int nodeNum = nodes.Num();
	nodes.Alloc();

	buildBin_t box, centers;
	ClearBin( box );
	ClearBin( centers );
	for ( int i = first; i < first + count; i++ ) {
		GrowBin( box, items[i].mins, items[i].maxs, 1 );
		GrowBin( centers, items[i].center, items[i].center, 1 );
	}
	for ( int i = 0; i < 3; i++ ) {
		nodes[nodeNum].mins[i] = box.mins[i];
		nodes[nodeNum].maxs[i] = box.maxs[i];
	}
	nodes[nodeNum].first = first;
	nodes[nodeNum].count = count;
	if ( count <= BVH_LEAF || depth >= BVH_MAX_DEPTH ) {
		return;
	}

	int bestAxis = -1, bestSplit = 0;
	float bestCost = FLT_MAX;
	for ( int axis = 0; axis < 3; axis++ ) {
		const float size = centers.maxs[axis] - centers.mins[axis];
		if ( size <= 0.001f ) {
			continue;
		}
		buildBin_t bins[BVH_BINS];
		for ( int b = 0; b < BVH_BINS; b++ ) {
			ClearBin( bins[b] );
		}
		const float scale = BVH_BINS * 0.9999f / size;
		for ( int i = first; i < first + count; i++ ) {
			GrowBin( bins[ BinForCenter( items[i].center[axis], centers.mins[axis], scale ) ], items[i].mins, items[i].maxs, 1 );
		}
		float rightCost[BVH_BINS];
		buildBin_t sum;
		ClearBin( sum );
		for ( int b = BVH_BINS - 1; b > 0; b-- ) {
			GrowBin( sum, bins[b].mins, bins[b].maxs, bins[b].count );
			rightCost[b] = BinArea( sum ) * sum.count;
		}
		ClearBin( sum );
		for ( int b = 1; b < BVH_BINS; b++ ) {
			GrowBin( sum, bins[b-1].mins, bins[b-1].maxs, bins[b-1].count );
			const float cost = BinArea( sum ) * sum.count + rightCost[b];
			if ( cost < bestCost && sum.count > 0 && sum.count < count ) {
				bestCost = cost;
				bestAxis = axis;
				bestSplit = b;
			}
		}
	}

	int middle;
	if ( bestAxis < 0 ) {
		// every center is in the same place, any half will do
		middle = first + count / 2;
	} else {
		const float scale = BVH_BINS * 0.9999f / ( centers.maxs[bestAxis] - centers.mins[bestAxis] );
		middle = first;
		for ( int i = first; i < first + count; i++ ) {
			if ( BinForCenter( items[i].center[bestAxis], centers.mins[bestAxis], scale ) < bestSplit ) {
				const buildItem_t t = items[i];
				items[i] = items[middle];
				items[middle] = t;
				middle++;
			}
		}
	}

	if ( middle == first || middle == first + count ) {
		middle = first + count / 2;		// an empty leaf would be taken for a node
	}

	BuildNodes_r( nodes, items, first, middle - first, depth + 1 );
	nodes[nodeNum].first = nodes.Num();
	nodes[nodeNum].count = 0;
	BuildNodes_r( nodes, items, middle, first + count - middle, depth + 1 );
}

// A position the level can't have. Not a number and infinity would send the builder's bins out of their array.
static const float MAX_COORD = 1000000.0f;

/*
====================
SanePosition
====================
*/
static bool SanePosition( const idVec3 &v ) {
	// written so that a NaN fails
	return idMath::Fabs( v.x ) < MAX_COORD && idMath::Fabs( v.y ) < MAX_COORD && idMath::Fabs( v.z ) < MAX_COORD;
}

/*
====================
HitBox
====================
*/
static ID_INLINE bool HitBox( const acousticNode_t &n, const idVec3 &start, const idVec3 &inv, float minDist, float maxDist, float &enter ) {
	float t0 = ( n.mins[0] - start.x ) * inv.x, t1 = ( n.maxs[0] - start.x ) * inv.x;
	float tn = Min( t0, t1 ), tf = Max( t0, t1 );
	t0 = ( n.mins[1] - start.y ) * inv.y;
	t1 = ( n.maxs[1] - start.y ) * inv.y;
	tn = Max( tn, Min( t0, t1 ) );
	tf = Min( tf, Max( t0, t1 ) );
	t0 = ( n.mins[2] - start.z ) * inv.z;
	t1 = ( n.maxs[2] - start.z ) * inv.z;
	tn = Max( tn, Min( t0, t1 ) );
	tf = Min( tf, Max( t0, t1 ) );
	enter = Max( tn, minDist );
	// the factor keeps rays that graze a flat box (a floor's) from slipping through
	return enter <= Min( tf, maxDist ) * 1.00001f + 0.001f;
}

/*
====================
InverseDir
====================
*/
static ID_INLINE idVec3 InverseDir( const idVec3 &dir ) {
	idVec3 inv;
	for ( int i = 0; i < 3; i++ ) {
		// never infinite: 0 * infinity on a box side would give a NaN
		inv[i] = 1.0f / ( idMath::Fabs( dir[i] ) > 1e-8f ? dir[i] : ( dir[i] < 0.0f ? -1e-8f : 1e-8f ) );
	}
	return inv;
}

/*
================================================================================================

	idAcousticMesh

================================================================================================
*/

/*
====================
idAcousticMesh::AddTriangle

	outside: any vector that points to the side the surface is seen from
====================
*/
void idAcousticMesh::AddTriangle( const idVec3 &a, const idVec3 &b, const idVec3 &c, const idVec3 &outside, int material ) {
	if ( !SanePosition( a ) || !SanePosition( b ) || !SanePosition( c ) ) {
		return;
	}
	acousticTri_t t;
	t.v0 = a;
	t.e1 = b - a;
	t.e2 = c - a;
	t.normal = t.e1.Cross( t.e2 );
	const float length = sqrtf( t.normal.LengthSqr() );
	if ( !( length > 1e-4f ) ) {
		return;		// no area, or not a number
	}
	t.normal *= ( t.normal * outside < 0.0f ? -1.0f : 1.0f ) / length;
	t.material = material;
	tris.Alloc() = t;
}

/*
====================
idAcousticMesh::Build
====================
*/
void idAcousticMesh::Build( void ) {
	nodes.Clear();
	bounds.Clear();
	if ( !tris.Num() ) {
		return;
	}
	idAcousticArray<buildItem_t> items;
	items.SetNum( tris.Num() );
	for ( int i = 0; i < tris.Num(); i++ ) {
		idBounds b;
		b.Clear();
		b.AddPoint( tris[i].v0 );
		b.AddPoint( tris[i].v0 + tris[i].e1 );
		b.AddPoint( tris[i].v0 + tris[i].e2 );
		bounds.AddBounds( b );
		for ( int j = 0; j < 3; j++ ) {
			items[i].mins[j] = b[0][j];
			items[i].maxs[j] = b[1][j];
			items[i].center[j] = ( b[0][j] + b[1][j] ) * 0.5f;
		}
		items[i].index = i;
	}
	nodes.Reserve( tris.Num() );
	BuildNodes_r( nodes, items.Ptr(), 0, items.Num(), 0 );

	idAcousticArray<acousticTri_t> sorted;
	sorted.SetNum( tris.Num() );
	for ( int i = 0; i < tris.Num(); i++ ) {
		sorted[i] = tris[ items[i].index ];
	}
	memcpy( (void *)tris.Ptr(), (const void *)sorted.Ptr(), tris.Num() * sizeof( acousticTri_t ) );
}

/*
================================================================================================

	idAcousticScene

================================================================================================
*/

/*
====================
idAcousticScene::AddInstance
====================
*/
void idAcousticScene::AddInstance( const idAcousticMesh *mesh, const idVec3 &origin, const idMat3 &axis ) {
	if ( !mesh->nodes.Num() ) {
		return;
	}
	// an entity whose physics went wrong can be anywhere
	idBounds bounds;
	bounds.FromTransformedBounds( mesh->bounds, origin, axis );
	if ( !SanePosition( origin ) || !SanePosition( bounds[0] ) || !SanePosition( bounds[1] ) ) {
		return;
	}
	acousticInstance_t &inst = instances.Alloc();
	inst.mesh = mesh;
	inst.origin = origin;
	inst.axis = axis;
	inst.bounds = bounds;
}

/*
====================
idAcousticScene::Build
====================
*/
void idAcousticScene::Build( void ) {
	nodes.Clear();
	if ( !instances.Num() ) {
		return;
	}
	idAcousticArray<buildItem_t> items;
	items.SetNum( instances.Num() );
	for ( int i = 0; i < instances.Num(); i++ ) {
		const idBounds &b = instances[i].bounds;
		for ( int j = 0; j < 3; j++ ) {
			items[i].mins[j] = b[0][j];
			items[i].maxs[j] = b[1][j];
			items[i].center[j] = ( b[0][j] + b[1][j] ) * 0.5f;
		}
		items[i].index = i;
	}
	BuildNodes_r( nodes, items.Ptr(), 0, items.Num(), 0 );

	idAcousticArray<acousticInstance_t> sorted;
	sorted.SetNum( instances.Num() );
	for ( int i = 0; i < instances.Num(); i++ ) {
		sorted[i] = instances[ items[i].index ];
	}
	memcpy( (void *)instances.Ptr(), (const void *)sorted.Ptr(), instances.Num() * sizeof( acousticInstance_t ) );
}

/*
====================
idAcousticScene::TraceInstance

	hit.dist is the longest distance that still counts, and shrinks to the hit
====================
*/
bool idAcousticScene::TraceInstance( const acousticInstance_t &inst, const idVec3 &worldStart, const idVec3 &worldDir, float minDist,
		bool frontOnly, bool any, acousticHit_t &hit ) const {
	// into the model's space: rotation only, so distances stay the same
	const idVec3 delta = worldStart - inst.origin;
	const idVec3 start( delta * inst.axis[0], delta * inst.axis[1], delta * inst.axis[2] );
	const idVec3 dir( worldDir * inst.axis[0], worldDir * inst.axis[1], worldDir * inst.axis[2] );
	const idVec3 inv = InverseDir( dir );
	const acousticNode_t *nodes = inst.mesh->nodes.Ptr();
	const acousticTri_t *tris = inst.mesh->tris.Ptr();

	const acousticTri_t *best = NULL;
	int stack[BVH_MAX_DEPTH + 2];
	int depth = 0;
	int nodeNum = 0;
	float enter;
	if ( !HitBox( nodes[0], start, inv, minDist, hit.dist, enter ) ) {
		return false;
	}
	while ( 1 ) {
		const acousticNode_t &n = nodes[nodeNum];
		if ( n.count ) {
			for ( int i = n.first; i < n.first + n.count; i++ ) {
				const acousticTri_t &t = tris[i];
				const float facing = dir * t.normal;
				if ( frontOnly && facing >= 0.0f && !( t.material & ACOUSTIC_TWOSIDED ) ) {
					continue;
				}
				const idVec3 p = dir.Cross( t.e2 );
				const float det = t.e1 * p;
				if ( idMath::Fabs( det ) < 1e-9f ) {
					continue;
				}
				const float invDet = 1.0f / det;
				const idVec3 s = start - t.v0;
				const float u = ( s * p ) * invDet;
				// a hair over the edge still counts, or rays leak through the seams between triangles
				if ( u < -1e-4f || u > 1.0001f ) {
					continue;
				}
				const idVec3 q = s.Cross( t.e1 );
				const float v = ( dir * q ) * invDet;
				if ( v < -1e-4f || u + v > 1.0001f ) {
					continue;
				}
				const float dist = ( t.e2 * q ) * invDet;
				if ( dist < minDist || dist >= hit.dist ) {
					continue;
				}
				hit.dist = dist;
				best = &t;
				if ( any ) {
					break;
				}
			}
			if ( any && best ) {
				break;
			}
		} else {
			float enter0, enter1;
			const bool hit0 = HitBox( nodes[nodeNum + 1], start, inv, minDist, hit.dist, enter0 );
			const bool hit1 = HitBox( nodes[n.first], start, inv, minDist, hit.dist, enter1 );
			if ( hit0 && hit1 ) {
				const bool secondFirst = enter1 < enter0;
				stack[depth++] = secondFirst ? nodeNum + 1 : n.first;
				nodeNum = secondFirst ? n.first : nodeNum + 1;
				continue;
			}
			if ( hit0 || hit1 ) {
				nodeNum = hit0 ? nodeNum + 1 : n.first;
				continue;
			}
		}
		if ( !depth ) {
			break;
		}
		nodeNum = stack[--depth];
	}
	if ( !best ) {
		return false;
	}
	hit.material = best->material & ~ACOUSTIC_TWOSIDED;
	hit.normal = best->normal * inst.axis;
	hit.front = worldDir * hit.normal < 0.0f;
	if ( !hit.front && ( best->material & ACOUSTIC_TWOSIDED ) ) {
		hit.front = true;
		hit.normal = -hit.normal;
	}
	return true;
}

/*
====================
idAcousticScene::TraceScene
====================
*/
bool idAcousticScene::TraceScene( const idVec3 &start, const idVec3 &dir, float minDist, float maxDist, bool frontOnly, bool any, acousticHit_t &hit ) const {
	hit.dist = maxDist;
	if ( !nodes.Num() || maxDist <= minDist ) {
		return false;
	}
	const idVec3 inv = InverseDir( dir );
	bool found = false;
	int stack[BVH_MAX_DEPTH + 2];
	int depth = 0;
	stack[depth++] = 0;
	while ( depth ) {
		const int nodeNum = stack[--depth];
		const acousticNode_t &n = nodes[nodeNum];
		float enter;
		if ( !HitBox( n, start, inv, minDist, hit.dist, enter ) ) {
			continue;
		}
		if ( n.count ) {
			for ( int i = n.first; i < n.first + n.count; i++ ) {
				if ( TraceInstance( instances[i], start, dir, minDist, frontOnly, any, hit ) ) {
					found = true;
					if ( any ) {
						return true;
					}
				}
			}
			continue;
		}
		float enter0, enter1;
		const bool hit0 = HitBox( nodes[nodeNum + 1], start, inv, minDist, hit.dist, enter0 );
		const bool hit1 = HitBox( nodes[n.first], start, inv, minDist, hit.dist, enter1 );
		if ( hit0 && hit1 && enter0 < enter1 ) {
			stack[depth++] = n.first;
			stack[depth++] = nodeNum + 1;
		} else {
			if ( hit0 ) {
				stack[depth++] = nodeNum + 1;
			}
			if ( hit1 ) {
				stack[depth++] = n.first;
			}
		}
	}
	return found;
}

/*
====================
idAcousticScene::Trace
====================
*/
bool idAcousticScene::Trace( const idVec3 &start, const idVec3 &dir, float minDist, float maxDist, acousticHit_t &hit ) const {
	return TraceScene( start, dir, minDist, maxDist, false, false, hit );
}

/*
====================
idAcousticScene::Open
====================
*/
bool idAcousticScene::Open( const idVec3 &start, const idVec3 &end ) const {
	idVec3 dir = end - start;
	const float length = sqrtf( dir.LengthSqr() );
	if ( length <= 2.0f * SURFACE_EPSILON ) {
		return true;
	}
	dir *= 1.0f / length;
	acousticHit_t hit;
	return !TraceScene( start, dir, SURFACE_EPSILON, length - SURFACE_EPSILON, true, true, hit );
}

/*
====================
idAcousticScene::NothingBetween
====================
*/
bool idAcousticScene::NothingBetween( const idVec3 &start, const idVec3 &end ) const {
	idVec3 dir = end - start;
	const float length = sqrtf( dir.LengthSqr() );
	if ( length <= 0.001f ) {
		return true;
	}
	dir *= 1.0f / length;
	acousticHit_t hit;
	return !TraceScene( start, dir, 0.0f, length, true, true, hit );
}

/*
====================
idAcousticScene::OpenVia
====================
*/
bool idAcousticScene::OpenVia( const idVec3 &start, const idVec3 &middle, const idVec3 &end ) const {
	idVec3 dir = middle - start;
	float length = sqrtf( dir.LengthSqr() );
	acousticHit_t hit;
	if ( length > SURFACE_EPSILON ) {
		dir *= 1.0f / length;
		if ( TraceScene( start, dir, SURFACE_EPSILON, length + 4.0f * SURFACE_EPSILON, true, true, hit ) ) {
			return false;
		}
	}
	dir = end - middle;
	length = sqrtf( dir.LengthSqr() );
	if ( length <= SURFACE_EPSILON ) {
		return true;
	}
	dir *= 1.0f / length;
	return !TraceScene( middle, dir, 0.0f, length - SURFACE_EPSILON, true, true, hit );
}

/*
====================
idAcousticScene::Transmission

	Counts the solids that begin on the way. Each costs what its material takes, the panels of one wall that are
	less than a hand apart only once.
====================
*/
void idAcousticScene::Transmission( const idVec3 &start, const idVec3 &end, float energy[ACOUSTIC_BANDS] ) const {
	static const int	MAX_WALLS = 8;
	static const float	SAME_WALL = 8.0f;		// Doom units

	float loss[ACOUSTIC_BANDS] = { 0.0f, 0.0f, 0.0f };
	idVec3 dir = end - start;
	const float length = sqrtf( dir.LengthSqr() );
	if ( length > 2.0f * SURFACE_EPSILON ) {
		dir *= 1.0f / length;
		float from = SURFACE_EPSILON;
		int walls;
		for ( walls = 0; walls < MAX_WALLS; walls++ ) {
			acousticHit_t hit;
			if ( !TraceScene( start, dir, from, length - SURFACE_EPSILON, true, false, hit ) ) {
				break;
			}
			for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
				loss[b] += acousticMaterials[hit.material].wallLoss[b];
			}
			from = hit.dist + SAME_WALL;
		}
		if ( walls == MAX_WALLS ) {
			loss[0] = loss[1] = loss[2] = 100.0f;
		}
	}
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		energy[b] = loss[b] <= 0.0f ? 1.0f : loss[b] >= 80.0f ? 0.0f : powf( 10.0f, loss[b] * -0.1f );
	}
}

/*
====================
idAcousticScene::GlassBetween

	A window in an opening. The level's openings often lie exactly in the pane, so both ends reach a bit farther.
====================
*/
bool idAcousticScene::GlassBetween( const idVec3 &start, const idVec3 &end ) const {
	static const int	MAX_HITS = 16;
	static const float	REACH = 8.0f;		// Doom units

	if ( !SanePosition( start ) || !SanePosition( end ) ) {
		return false;
	}
	idVec3 dir = end - start;
	const float length = sqrtf( dir.LengthSqr() );
	if ( length < 0.1f ) {
		return false;
	}
	dir *= 1.0f / length;
	const idVec3 from = start - dir * REACH;
	float dist = 0.0f;
	acousticHit_t hit;
	for ( int i = 0; i < MAX_HITS && TraceScene( from, dir, dist, length + 2.0f * REACH, false, false, hit ); i++ ) {
		if ( hit.material == ACOUSTIC_MAT_GLASS ) {
			return true;
		}
		dist = hit.dist + SURFACE_EPSILON;
	}
	return false;
}

/*
================================================================================================

	idAcousticListener

================================================================================================
*/

/*
====================
idAcousticListener::Trace

	Sound paths work the same in both directions, so the rays start at the listener: one set of them finds the
	places that reflect sound to the listener, for every source.

	The room's reverb comes from the same rays. A ray's energy falls with every wall by what the wall absorbs, so
	the average loss per meter travelled is how fast an echo dies away in these rooms.
====================
*/
void idAcousticListener::Trace( const idAcousticScene &scene, const idVec3 &listenerOrigin, int maxRays, int numBounces, float absorptionScale, int seed ) {
	const float MAX_RAY = 8192.0f;		// Doom units

	origin = listenerOrigin;
	numRays = idMath::ClampInt( 16, ACOUSTIC_MAX_RAYS, maxRays );
	numBounces = idMath::ClampInt( 1, ACOUSTIC_MAX_BOUNCES, numBounces );
	bounces.Clear();
	bounces.Reserve( numRays * numBounces );

	idAcousticRandom random( seed );
	const float turn = random.Float() * idMath::TWO_PI;
	const float shift = random.Float();

	float lossSum[ACOUSTIC_BANDS] = { 0.0f, 0.0f, 0.0f };
	float lengthSum = 0.0f, hitSum = 0.0f;
	float area = 0.0f, absorbingArea = 0.0f;
	int numOpen = 0;
	idVec3 wallDir( 0.0f, 0.0f, 0.0f );
	float wallWeight = 0.0f;
	idAcousticArray<float> firstDist;
	firstDist.Reserve( numRays );

	for ( int r = 0; r < numRays; r++ ) {
		// evenly spread over the sphere, turned a bit further every update
		const float z = 1.0f - 2.0f * ( r + shift ) / numRays;
		const float a = turn + r * 2.39996323f;
		const float flat = sqrtf( Max( 0.0f, 1.0f - z * z ) );
		idVec3 dir( flat * cosf( a ), flat * sinf( a ), z );
		const idVec3 firstDir = dir;
		idVec3 start = origin;
		float energy[ACOUSTIC_BANDS] = { 1.0f, 1.0f, 1.0f };
		const float minDist = 0.0f;

		for ( int k = 0; k < numBounces; k++ ) {
			acousticHit_t hit;
			const float weight = energy[ACOUSTIC_MID];
			bool gone = !scene.Trace( start, dir, minDist, MAX_RAY, hit );
			if ( !gone && ( !hit.front || hit.material == ACOUSTIC_MAT_SKY ) ) {
				// the back of a wall: the ray slipped out of the level or the listener's head is inside something
				gone = true;
			}
			if ( gone ) {
				// as if it was absorbed completely, at a distance that doesn't matter much
				for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
					lossSum[b] += weight * 4.0f;
				}
				lengthSum += weight * Min( hit.dist * DOOM_TO_METERS, 10.0f );
				hitSum += weight;
				if ( k == 0 ) {
					numOpen++;
				}
				break;
			}

			const float meters = hit.dist * DOOM_TO_METERS;
			lengthSum += weight * meters;
			hitSum += weight;
			float midAbsorption = 0.0f;
			for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
				const float absorb = idMath::ClampFloat( 0.005f, 0.95f, acousticMaterials[hit.material].absorption[b] * absorptionScale );
				lossSum[b] += weight * ( meters * airAbsorption[b] - logf( 1.0f - absorb ) );
				energy[b] *= ( 1.0f - absorb ) * expf( -meters * airAbsorption[b] );
				if ( b == ACOUSTIC_MID ) {
					midAbsorption = absorb;
				}
			}

			if ( k == 0 ) {
				// how much wall this ray stands for
				const float cosine = Max( 0.1f, -( dir * hit.normal ) );
				const float share = meters * meters / cosine;
				area += share;
				absorbingArea += share * midAbsorption / ( 1.0f - midAbsorption );
				// not called "near": the Windows headers define that as an empty macro
				const float nearness = ( 1.0f - midAbsorption ) / Max( 0.25f, meters * meters );
				wallDir += dir * nearness;
				wallWeight += nearness;
				firstDist.Alloc() = meters;
			}

			acousticBounce_t &bounce = bounces.Alloc();
			bounce.point = start + dir * hit.dist + hit.normal * ( 2.0f * SURFACE_EPSILON );
			bounce.normal = hit.normal;
			bounce.firstDir = firstDir;
			memcpy( bounce.energy, energy, sizeof( energy ) );

			if ( energy[ACOUSTIC_MID] < 0.01f ) {
				break;
			}

			// half of the sound is scattered, half is reflected like by a mirror
			if ( random.Float() < 0.5f ) {
				dir = hit.normal + random.Direction() * 0.999f;
			} else {
				dir -= hit.normal * ( 2.0f * ( dir * hit.normal ) );
			}
			dir *= 1.0f / sqrtf( dir.LengthSqr() );
			start = bounce.point;
		}
	}

	const float raySphere = 4.0f * idMath::PI / numRays;
	area *= raySphere;
	absorbingArea *= raySphere;
	room.openness = (float)numOpen / numRays;
	// what leaves through a hole in the room is absorbed as well
	absorbingArea += area * room.openness / Max( 0.05f, 1.0f - room.openness );
	room.criticalDistance = idMath::ClampFloat( 0.1f, 100.0f, sqrtf( absorbingArea / ( 16.0f * idMath::PI ) ) );
	room.meanFreePath = idMath::ClampFloat( 0.1f, 200.0f, lengthSum / Max( 1.0f, hitSum ) );
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		// 60 dB are a factor of e^13.8
		room.decayTime[b] = idMath::ClampFloat( 0.1f, 20.0f, 13.8f * lengthSum / ( SPEED_OF_SOUND * Max( 0.0001f, lossSum[b] ) ) );
	}
	room.nearWalls = wallWeight > 0.0f ? wallDir * ( 1.0f / wallWeight ) : vec3_origin;

	// the first echo comes from the nearest walls: the distance a tenth of the rays stay below
	room.firstEcho = 0.0f;
	if ( firstDist.Num() ) {
		const int below = firstDist.Num() / 10;
		for ( int i = 0; i <= below; i++ ) {
			for ( int j = i + 1; j < firstDist.Num(); j++ ) {
				if ( firstDist[j] < firstDist[i] ) {
					const float t = firstDist[i];
					firstDist[i] = firstDist[j];
					firstDist[j] = t;
				}
			}
		}
		room.firstEcho = 2.0f * firstDist[below] / SPEED_OF_SOUND;
	}
}

/*
====================
idAcousticListener::TracePath

	direct: rays from around the source to the listener. Where they are blocked the walls let a little through,
	mostly low frequencies, and sound bends around the edge of whatever is in the way: the shortest detour over
	one point is searched and costs what Maekawa's formula says for a detour of that length, again least for low
	frequencies.

	indirect: every place where one of the listener's rays met a wall and that has a clear line to the source
	reflects some of its sound.
====================
*/
void idAcousticListener::TracePath( const idAcousticScene &scene, const idVec3 &source, bool quick, bool echoInSight, int seed, acousticPath_t &path ) const {
	const int	SOURCE_RAYS		= quick ? 4 : 12;
	const float	SOURCE_RADIUS	= 14.0f;		// Doom units, how big things that make sounds are

	idAcousticRandom random( seed );

	const idVec3 toSource = source - origin;
	const float dist = sqrtf( toSource.LengthSqr() );
	const idVec3 straight = dist > 0.1f ? toSource * ( 1.0f / dist ) : idVec3( 0.0f, 0.0f, 1.0f );
	path.directDir = straight;
	path.indirectDir.Zero();
	path.directLeave = -straight;
	path.indirectLeave.Zero();
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		path.direct[b] = 1.0f;
		path.indirect[b] = 0.0f;
	}
	if ( !SanePosition( source ) || !SanePosition( origin ) ) {
		path.directDir.Set( 0.0f, 0.0f, 1.0f );
		return;
	}

	// how much of the source is in sight
	int clear = scene.Open( source, origin ) ? 1 : 0;
	int tested = 1;
	for ( int i = 1; i < SOURCE_RAYS; i++ ) {
		const idVec3 p = source + random.Direction() * SOURCE_RADIUS;
		if ( !scene.Open( source, p ) ) {
			continue;		// inside a wall next to the source
		}
		tested++;
		if ( scene.OpenVia( source, p, origin ) ) {
			clear++;
		}
	}
	const float visible = (float)clear / tested;
	if ( visible >= 1.0f && !echoInSight ) {
		return;
	}

	float through[ACOUSTIC_BANDS];
	scene.Transmission( source, origin, through );
	if ( clear > 0 && through[ACOUSTIC_LOW] >= 1.0f ) {
		// the center is in sight and the rest of it isn't: not a wall
		through[0] = through[1] = through[2] = 0.0f;
	}

	// around the edge: detours over points beside the line
	float bent[ACOUSTIC_BANDS] = { 0.0f, 0.0f, 0.0f };
	idVec3 bentDir = straight;
	idVec3 bentLeave = -straight;
	if ( dist > 8.0f && visible < 1.0f ) {
		static const float alongLine[3] = { 0.5f, 0.2f, 0.8f };
		static const float besideLine[5] = { 16.0f, 36.0f, 72.0f, 128.0f, 208.0f };		// Doom units
		const int DIRECTIONS = 8;
		idVec3 right, up;
		straight.NormalVectors( right, up );
		const float turn = random.Float() * idMath::TWO_PI;
		float shortest = FLT_MAX;
		const int numAlong = quick ? 1 : 3;
		for ( int a = 0; a < numAlong; a++ ) {
			for ( int s = 0; s < 5; s++ ) {
				bool found = false;
				for ( int d = 0; d < DIRECTIONS; d++ ) {
					const float angle = turn + ( d + 0.5f * ( s & 1 ) ) * ( idMath::TWO_PI / DIRECTIONS );
					const idVec3 p = origin + straight * ( dist * alongLine[a] ) + right * ( besideLine[s] * cosf( angle ) ) + up * ( besideLine[s] * sinf( angle ) );
					const idVec3 fromListener = p - origin;
					const float nearLeg = sqrtf( fromListener.LengthSqr() );
					const float detour = nearLeg + sqrtf( ( source - p ).LengthSqr() ) - dist;
					if ( detour >= shortest || !scene.OpenVia( source, p, origin ) ) {
						continue;
					}
					shortest = detour;
					bentDir = fromListener * ( 1.0f / nearLeg );
					bentLeave = p - source;
					found = true;
				}
				if ( found ) {
					break;		// farther out is always longer
				}
			}
		}
		if ( shortest < FLT_MAX ) {
			for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
				const float fresnel = 2.0f * shortest * DOOM_TO_METERS * bandFrequency[b] / SPEED_OF_SOUND;
				bent[b] = 1.0f / ( 3.0f + 20.0f * fresnel );
			}
		}
	}

	float straightMid = 0.0f, bentMid = 0.0f;
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		const float s = visible + ( 1.0f - visible ) * through[b];
		const float e = ( 1.0f - visible ) * bent[b];
		path.direct[b] = Min( 1.0f, s + e );
		if ( b == ACOUSTIC_MID ) {
			straightMid = s;
			bentMid = e;
		}
	}
	const idVec3 dir = straight * straightMid + bentDir * bentMid;
	const float dirLength = sqrtf( dir.LengthSqr() );
	if ( dirLength > 1e-6f ) {
		path.directDir = dir * ( 1.0f / dirLength );
	}
	bentLeave.Normalize();
	const idVec3 leave = bentLeave * bentMid - straight * straightMid;
	const float leaveLength = sqrtf( leave.LengthSqr() );
	if ( leaveLength > 1e-6f ) {
		path.directLeave = leave * ( 1.0f / leaveLength );
	}
	if ( !bounces.Num() ) {
		return;
	}

	// A wall point with diffuse reflection sends energy * cosine / ( pi * r^2 ) of what a source at distance r
	// radiates back into the ray's direction. Averaged over all directions of the listener and divided by the
	// 1 / ( 4 * pi * d^2 ) that arrives in free air this leaves 4 * d^2 * energy * cosine / r^2 per ray.
	const int MAX_CONNECTIONS = quick ? 64 : 384;
	const int step = 1 + bounces.Num() / MAX_CONNECTIONS;
	const float distMeters = Max( 1.0f, dist * DOOM_TO_METERS );
	const float scale = 4.0f * distMeters * distMeters * step / numRays;
	float dirWeight = 0.0f;
	for ( int i = (int)( random.Float() * step ); i < bounces.Num(); i += step ) {
		const acousticBounce_t &bounce = bounces[i];
		const idVec3 leg = source - bounce.point;
		const float legLength = sqrtf( leg.LengthSqr() );
		const float cosine = ( leg * bounce.normal ) / Max( 0.01f, legLength );
		if ( cosine <= 0.0f || !scene.Open( source, bounce.point ) ) {
			continue;
		}
		const float legMeters = legLength * DOOM_TO_METERS;
		// no closer than a meter, or a single ray that ends next to the source would outweigh all others
		const float weight = scale * cosine / Max( 1.0f, legMeters * legMeters );
		for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
			path.indirect[b] += weight * bounce.energy[b];
		}
		path.indirectDir += bounce.firstDir * ( weight * bounce.energy[ACOUSTIC_MID] );
		path.indirectLeave -= leg * ( weight * bounce.energy[ACOUSTIC_MID] / Max( 0.01f, legLength ) );
		dirWeight += weight * bounce.energy[ACOUSTIC_MID];
	}
	if ( dirWeight > 0.0f ) {
		path.indirectDir *= 1.0f / dirWeight;
		path.indirectLeave *= 1.0f / dirWeight;
	}
}

