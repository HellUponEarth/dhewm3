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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - SIMD SoA Math: Whole file is new. Structure-of-arrays math kernels that process 4 (SSE4.1)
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
} idBoundsSoA;

typedef struct {
	const float *	x;
	const float *	y;
	const float *	z;
	const float *	radius;
	int				num;
} idSpheresSoA;

class idSIMDSoA {
public:
	enum { LEVEL_SCALAR = 0, LEVEL_SSE41 = 1, LEVEL_AVX2 = 2 };

	// picks the best level the CPU and OS support, at most maxLevel (-1 = no limit). Also called lazily.
	static void		Init( int maxLevel = -1 );
	static int		GetLevel( void );
	static int		GetSupportedLevel( void );		// what the CPU could do
	static const char *GetLevelName( int level );

	// boxes entirely in front of any plane are culled; up to 32 planes
	static int		CullBoxes( const idPlane *planes, int numPlanes, const idBoundsSoA &boxes, unsigned char *visible );
	static int		CullSpheres( const idPlane *planes, int numPlanes, const idSpheresSoA &spheres, unsigned char *visible );

	// oriented box (rows of 'axis' are its axes, 'extents' its half sizes) against many AABBs, for light / decal
	// binning into grid cells. Separating axis test on the 6 face axes: exact for no overlap along those axes,
	// conservative otherwise (may report an overlap of boxes that only the 9 edge axes would separate).
	static int		OBBOverlapsBoxes( const idVec3 &center, const idMat3 &axis, const idVec3 &extents, const idBoundsSoA &boxes, unsigned char *overlap );

	// out = m * (x, y, z, 1) for a row major 3x4 matrix (rows: x, y, z; column 3 = translation)
	static void		TransformPoints( const float m[12], const float *x, const float *y, const float *z, float *outX, float *outY, float *outZ, int num );

	// out = a + ( b - a ) * t, e.g. blending two animation poses stored as SoA float streams
	static void		Lerp( const float *a, const float *b, float t, float *out, int num );

	// compares every available level against the scalar reference on random data and times them;
	// print is called with each output line. Returns false if a level gave different results.
	static bool		Test( void ( *print )( const char *line ) );
};

// End of Code Modification - SIMD SoA Math

#endif /* !__MATH_SIMDSOA_H__ */
