/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Structure-of-arrays math kernels that process 4 (SSE4.1)
// or 8 (AVX2 + FMA) items per instruction, picked at runtime from what the CPU supports.

#ifndef __MATH_SIMDSOA_H__
#define __MATH_SIMDSOA_H__

/*
===============================================================================

	Structure of arrays (SoA) kernels

	Culling, animation and light binning touch the same few fields of many
	objects. Keeping each field in its own array (all minX, then all minY, ...)
	lets one SIMD instruction handle 4 or 8 objects. The kernels here take such
	arrays and are selected once at startup:

		level 0: scalar C++ (any CPU, also the reference the others are tested against)
		level 1: SSE4.1, 4 items per instruction
		level 2: AVX2 + FMA, 8 items per instruction

	The engine targets 64-bit x86 CPUs that have SSE4.1 and AVX2; the runtime check
	still keeps older CPUs (and non-x86 builds) working on the lower levels. The
	AVX2 kernels live in their own source file compiled with AVX2 enabled, so the
	rest of the engine stays runnable everywhere.

	Arrays need no special alignment (unaligned loads are as fast on these CPUs).
	Output arrays get one byte per item: 1 = visible / overlapping, 0 = not.
	Every kernel returns how many items were 1.

	Plane convention: the planes face OUT of the volume, like Doom 3's view frustum
	(viewDef->frustum): an item is culled when it is entirely in front of (on the
	positive side of) any plane. A box exactly touching a plane is kept.

===============================================================================
*/

class idPlane;
class idVec3;
class idMat3;

typedef struct {
	const float *	minX;
	const float *	minY;
	const float *	minZ;
	const float *	maxX;
	const float *	maxY;
	const float *	maxZ;
	int				num;
} boundsSoA_t;

typedef struct {
	const float *	x;
	const float *	y;
	const float *	z;
	const float *	radius;
	int				num;
} spheresSoA_t;

// Eight boxes with a plane each, side by side: the polygons or brushes of a collision model (cm/). The fixed
// width keeps the fields of the same eight on neighbouring cache lines at every level; SSE4.1 does them in two halves.
const int SOA_BOX_GROUP = 8;

typedef struct {
	float			minX[SOA_BOX_GROUP];
	float			minY[SOA_BOX_GROUP];
	float			minZ[SOA_BOX_GROUP];
	float			maxX[SOA_BOX_GROUP];
	float			maxY[SOA_BOX_GROUP];
	float			maxZ[SOA_BOX_GROUP];
	float			normalX[SOA_BOX_GROUP];
	float			normalY[SOA_BOX_GROUP];
	float			normalZ[SOA_BOX_GROUP];
	float			planeD[SOA_BOX_GROUP];
	int				contents[SOA_BOX_GROUP];	// 0 for an empty place: never passes
} boxGroupSoA_t;

// What the boxes of a group are tested against. A box is thrown out when
//		it has none of the contents,
//		it doesn't touch mins / maxs,
//		its plane faces along dir: normal * dir > dirSlack,
//		it is further than slabDist from one of the slab planes,
//		all of the box center +- extents is on one side of its plane, by more than sideSlack.
// The slacks make up for rounding: a box that a careful test would keep is never thrown out.
// A test is switched off by a zero dir, a zero slab plane or a huge sideSlack.
typedef struct {
	float			mins[3];
	float			maxs[3];
	int				contents;
	float			dir[3];
	float			dirSlack;
	float			slab[2][4];
	float			slabDist[2];
	float			center[3];
	float			extents[3];
	float			sideSlack;
} boxGroupQuery_t;

// Up to 32 lines in Pluecker coordinates, p[k] holds coordinate k of all of them. num is rounded up to a multiple
// of 8 by the kernels, the places up to there have to hold numbers.
const int SOA_MAX_LINES = 32;

typedef struct {
	float			p[6][SOA_MAX_LINES];
	int				num;
} linesSoA_t;

/*
===============================================================================

	idSIMDSoA

	The kernels. Each call goes to the fastest version the processor can run.

===============================================================================
*/

class idSIMDSoA {
public:
	enum { LEVEL_SCALAR = 0, LEVEL_SSE41 = 1, LEVEL_AVX2 = 2 };

	// picks the best level the CPU and OS support, at most maxLevel (-1 = no limit). Also called lazily.
	static void			Init( int maxLevel = -1 );
	static int			GetLevel( void );
	static int			GetSupportedLevel( void );	// what the CPU could do
	static const char *	GetLevelName( int level );

	// boxes entirely in front of any plane are culled; up to 32 planes
	static int			CullBoxes( const idPlane *planes, int numPlanes, const boundsSoA_t &boxes, unsigned char *visible );
	static int			CullSpheres( const idPlane *planes, int numPlanes, const spheresSoA_t &spheres, unsigned char *visible );

	// oriented box (rows of 'axis' are its axes, 'extents' its half sizes) against many AABBs, for light / decal
	// binning into grid cells. Separating axis test on the 6 face axes: exact for no overlap along those axes,
	// conservative otherwise (may report an overlap of boxes that only the 9 edge axes would separate).
	static int			OBBOverlapsBoxes( const idVec3 &center, const idMat3 &axis, const idVec3 &extents, const boundsSoA_t &boxes, unsigned char *overlap );

	// out = m * (x, y, z, 1) for a row major 3x4 matrix (rows: x, y, z; column 3 = translation)
	static void			TransformPoints( const float m[12], const float *x, const float *y, const float *z, float *outX, float *outY, float *outZ, int num );

	// out = a + ( b - a ) * t, e.g. blending two animation poses stored as SoA float streams
	static void			Lerp( const float *a, const float *b, float t, float *out, int num );

	// tests groups of 8 boxes, bit k of passed[i] is set when box k of group i isn't thrown out
	static void			CullBoxGroups( const boxGroupQuery_t &query, const boxGroupSoA_t *groups, int numGroups, unsigned char *passed );

	// for each of the numPl lines pl (6 Pluecker coordinates each): bit k of sides[i] = the sign bit of
	// pl[i].PermutedInnerProduct( lines[k] ), to the last bit the number idPluecker calculates
	static void			LineSides( const float *pl, int numPl, const linesSoA_t &lines, unsigned int *sides );

	// bit k is set when sides has exactly one of the two bits of pairMasks[k]; num is rounded up like in linesSoA_t
	static unsigned int	SplitPairs( unsigned int sides, const unsigned int *pairMasks, int num );

	// compares every available level against the scalar reference on random data and times them;
	// print is called with each output line. Returns false if a level gave different results.
	static bool			Test( void ( *print )( const char *line ) );
};


#endif /* !__MATH_SIMDSOA_H__ */
