/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Scalar reference kernels, CPU detection, dispatch and
// the self test of idSIMDSoA (see SimdSoA.h).

#include "sys/platform.h"
#include "idlib/math/Plane.h"
#include "idlib/math/Matrix.h"
#include "idlib/math/Angles.h"
#include "idlib/math/Random.h"
#include "idlib/Str.h"

#include "idlib/math/SimdSoA.h"
#include "idlib/math/SimdSoA_local.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

#if defined( _MSC_VER ) && ( defined( _M_IX86 ) || defined( _M_X64 ) )
	#include <intrin.h>
	#define SOA_X86 1
#elif ( defined( __GNUC__ ) || defined( __clang__ ) ) && ( defined( __i386__ ) || defined( __x86_64__ ) )
	#include <cpuid.h>
	#define SOA_X86 1
#else
	#define SOA_X86 0
#endif

/*
===============================================================================

	Scalar level: the reference

===============================================================================
*/

typedef float			soaFloat_t;
typedef bool			soaMask_t;
#define SOA_LINKAGE				static
#define SOA_W					1
#define SOA_FN( name )			name##_Scalar
#define SOA_LOAD( p )			( *(p) )
#define SOA_STORE( p, v )		( *(p) = (v) )
#define SOA_SET1( x )			( x )
#define SOA_ADD( a, b )			( (a) + (b) )
#define SOA_SUB( a, b )			( (a) - (b) )
#define SOA_MUL( a, b )			( (a) * (b) )
#define SOA_FMA( a, b, c )		( (a) * (b) + (c) )
#define SOA_ABS( a )			fabsf( a )
#define SOA_CMPGT( a, b )		( (a) > (b) )
#define SOA_MASK_NONE()			false
#define SOA_MASK_OR( a, b )		( (a) || (b) )
static ID_INLINE int SOA_STORE_NOT_MASK( unsigned char *out, bool m ) { *out = m ? 0 : 1; return m ? 0 : 1; }

#include "idlib/math/SimdSoA_kernels.inl"

/*
===============================================================================

	Dispatch

===============================================================================
*/

static int		soaLevel = -1;
static int		soaSupported = -1;

/*
====================
SoA_DetectLevel
====================
*/
static int SoA_DetectLevel( void ) {
#if SOA_X86
	unsigned int r[4] = { 0, 0, 0, 0 };	// eax, ebx, ecx, edx
#if defined( _MSC_VER )
	int q[4];
	__cpuid( q, 0 );
	const unsigned int maxLeaf = (unsigned int)q[0];
	__cpuid( q, 1 );
	r[2] = (unsigned int)q[2];
#else
	const unsigned int maxLeaf = __get_cpuid_max( 0, NULL );
	__get_cpuid( 1, &r[0], &r[1], &r[2], &r[3] );
#endif
	const bool sse41 = ( r[2] & ( 1u << 19 ) ) != 0;
	const bool fma = ( r[2] & ( 1u << 12 ) ) != 0;
	const bool osxsave = ( r[2] & ( 1u << 27 ) ) != 0;
	const bool avx = ( r[2] & ( 1u << 28 ) ) != 0;
	if ( !sse41 ) {
		return idSIMDSoA::LEVEL_SCALAR;
	}
	bool avx2 = false;
	if ( maxLeaf >= 7 && osxsave && avx && fma ) {
		// the OS must save the YMM registers on context switches (XCR0 bits 1 and 2)
		unsigned long long xcr0;
#if defined( _MSC_VER )
		xcr0 = _xgetbv( 0 );
		__cpuidex( q, 7, 0 );
		const unsigned int ebx7 = (unsigned int)q[1];
#else
		unsigned int lo, hi;
		__asm__ __volatile__( "xgetbv" : "=a"( lo ), "=d"( hi ) : "c"( 0 ) );
		xcr0 = ( (unsigned long long)hi << 32 ) | lo;
		unsigned int a7, b7, c7, d7;
		__cpuid_count( 7, 0, a7, b7, c7, d7 );
		const unsigned int ebx7 = b7;
#endif
		avx2 = ( ( xcr0 & 6 ) == 6 ) && ( ebx7 & ( 1u << 5 ) ) != 0;
	}
	if ( avx2 && SoA_HaveAVX2Kernels() ) {
		return idSIMDSoA::LEVEL_AVX2;
	}
	return SoA_HaveSSE41Kernels() ? idSIMDSoA::LEVEL_SSE41 : idSIMDSoA::LEVEL_SCALAR;
#else
	return idSIMDSoA::LEVEL_SCALAR;
#endif
}

/*
====================
idSIMDSoA::Init
====================
*/
void idSIMDSoA::Init( int maxLevel ) {
	if ( soaSupported < 0 ) {
		soaSupported = SoA_DetectLevel();
	}
	soaLevel = soaSupported;
	if ( maxLevel >= 0 && maxLevel < soaLevel ) {
		soaLevel = maxLevel;
	}
}

/*
====================
idSIMDSoA::GetLevel
====================
*/
int idSIMDSoA::GetLevel( void ) {
	if ( soaLevel < 0 ) {
		Init();
	}
	return soaLevel;
}

/*
====================
idSIMDSoA::GetSupportedLevel
====================
*/
int idSIMDSoA::GetSupportedLevel( void ) {
	if ( soaSupported < 0 ) {
		Init();
	}
	return soaSupported;
}

/*
====================
idSIMDSoA::GetLevelName
====================
*/
const char *idSIMDSoA::GetLevelName( int level ) {
	switch ( level ) {
		case LEVEL_SCALAR:	return "scalar";
		case LEVEL_SSE41:	return "SSE4.1 (4 wide)";
		case LEVEL_AVX2:	return "AVX2 + FMA (8 wide)";
	}
	return "?";
}

/*
====================
SoA_Width

	Vector part [0, vecEnd) at the current level, the tail always in scalar code
====================
*/
static int SoA_Width( int level ) {
	return level == idSIMDSoA::LEVEL_AVX2 ? 8 : ( level == idSIMDSoA::LEVEL_SSE41 ? 4 : 1 );
}

/*
====================
SoA_CullBoxesLevel
====================
*/
static int SoA_CullBoxesLevel( int level, const idPlane *planes, int numPlanes, const boundsSoA_t &boxes, unsigned char *visible ) {
	assert( numPlanes >= 0 && numPlanes <= 32 );
	const float *pl = planes[0].ToFloatPtr();	// idPlane is 4 floats: a, b, c, d
	const int vecEnd = boxes.num - boxes.num % SoA_Width( level );
	int count = 0;
	if ( level == idSIMDSoA::LEVEL_AVX2 ) {
		count += CullBoxes_AVX2( pl, numPlanes, boxes, visible, 0, vecEnd );
	} else if ( level == idSIMDSoA::LEVEL_SSE41 ) {
		count += CullBoxes_SSE41( pl, numPlanes, boxes, visible, 0, vecEnd );
	}
	return count + CullBoxes_Scalar( pl, numPlanes, boxes, visible, level == idSIMDSoA::LEVEL_SCALAR ? 0 : vecEnd, boxes.num );
}

/*
====================
SoA_CullSpheresLevel
====================
*/
static int SoA_CullSpheresLevel( int level, const idPlane *planes, int numPlanes, const spheresSoA_t &s, unsigned char *visible ) {
	const float *pl = planes[0].ToFloatPtr();
	const int vecEnd = s.num - s.num % SoA_Width( level );
	int count = 0;
	if ( level == idSIMDSoA::LEVEL_AVX2 ) {
		count += CullSpheres_AVX2( pl, numPlanes, s, visible, 0, vecEnd );
	} else if ( level == idSIMDSoA::LEVEL_SSE41 ) {
		count += CullSpheres_SSE41( pl, numPlanes, s, visible, 0, vecEnd );
	}
	return count + CullSpheres_Scalar( pl, numPlanes, s, visible, level == idSIMDSoA::LEVEL_SCALAR ? 0 : vecEnd, s.num );
}

/*
====================
SoA_OBBLevel
====================
*/
static int SoA_OBBLevel( int level, const idVec3 &center, const idMat3 &axis, const idVec3 &extents, const boundsSoA_t &boxes, unsigned char *overlap ) {
	float obb[27];
	for ( int k = 0; k < 3; k++ ) {
		obb[k] = center[k];
		obb[12 + k] = extents[k];
		for ( int j = 0; j < 3; j++ ) {
			obb[3 + j * 3 + k] = axis[j][k];
			obb[18 + j * 3 + k] = fabsf( axis[j][k] );
		}
	}
	// half size of the OBB along world axis k
	for ( int k = 0; k < 3; k++ ) {
		obb[15 + k] = fabsf( axis[0][k] ) * extents[0] + fabsf( axis[1][k] ) * extents[1] + fabsf( axis[2][k] ) * extents[2];
	}
	const int vecEnd = boxes.num - boxes.num % SoA_Width( level );
	int count = 0;
	if ( level == idSIMDSoA::LEVEL_AVX2 ) {
		count += OBBOverlapsBoxes_AVX2( obb, boxes, overlap, 0, vecEnd );
	} else if ( level == idSIMDSoA::LEVEL_SSE41 ) {
		count += OBBOverlapsBoxes_SSE41( obb, boxes, overlap, 0, vecEnd );
	}
	return count + OBBOverlapsBoxes_Scalar( obb, boxes, overlap, level == idSIMDSoA::LEVEL_SCALAR ? 0 : vecEnd, boxes.num );
}

/*
====================
SoA_TransformLevel
====================
*/
static void SoA_TransformLevel( int level, const float m[12], const float *x, const float *y, const float *z, float *ox, float *oy, float *oz, int num ) {
	const int vecEnd = num - num % SoA_Width( level );
	if ( level == idSIMDSoA::LEVEL_AVX2 ) {
		TransformPoints_AVX2( m, x, y, z, ox, oy, oz, 0, vecEnd );
	} else if ( level == idSIMDSoA::LEVEL_SSE41 ) {
		TransformPoints_SSE41( m, x, y, z, ox, oy, oz, 0, vecEnd );
	}
	TransformPoints_Scalar( m, x, y, z, ox, oy, oz, level == idSIMDSoA::LEVEL_SCALAR ? 0 : vecEnd, num );
}

/*
====================
SoA_LerpLevel
====================
*/
static void SoA_LerpLevel( int level, const float *a, const float *b, float t, float *out, int num ) {
	const int vecEnd = num - num % SoA_Width( level );
	if ( level == idSIMDSoA::LEVEL_AVX2 ) {
		Lerp_AVX2( a, b, t, out, 0, vecEnd );
	} else if ( level == idSIMDSoA::LEVEL_SSE41 ) {
		Lerp_SSE41( a, b, t, out, 0, vecEnd );
	}
	Lerp_Scalar( a, b, t, out, level == idSIMDSoA::LEVEL_SCALAR ? 0 : vecEnd, num );
}

/*
====================
idSIMDSoA::CullBoxes
====================
*/
int idSIMDSoA::CullBoxes( const idPlane *planes, int numPlanes, const boundsSoA_t &boxes, unsigned char *visible ) {
	return SoA_CullBoxesLevel( GetLevel(), planes, numPlanes, boxes, visible );
}

/*
====================
idSIMDSoA::CullSpheres
====================
*/
int idSIMDSoA::CullSpheres( const idPlane *planes, int numPlanes, const spheresSoA_t &spheres, unsigned char *visible ) {
	return SoA_CullSpheresLevel( GetLevel(), planes, numPlanes, spheres, visible );
}

/*
====================
idSIMDSoA::OBBOverlapsBoxes
====================
*/
int idSIMDSoA::OBBOverlapsBoxes( const idVec3 &center, const idMat3 &axis, const idVec3 &extents, const boundsSoA_t &boxes, unsigned char *overlap ) {
	return SoA_OBBLevel( GetLevel(), center, axis, extents, boxes, overlap );
}

/*
====================
idSIMDSoA::TransformPoints
====================
*/
void idSIMDSoA::TransformPoints( const float m[12], const float *x, const float *y, const float *z, float *outX, float *outY, float *outZ, int num ) {
	SoA_TransformLevel( GetLevel(), m, x, y, z, outX, outY, outZ, num );
}

/*
====================
idSIMDSoA::Lerp
====================
*/
void idSIMDSoA::Lerp( const float *a, const float *b, float t, float *out, int num ) {
	SoA_LerpLevel( GetLevel(), a, b, t, out, num );
}

/*
===============================================================================

	Self test

===============================================================================
*/

/*
====================
SoA_Seconds
====================
*/
static double SoA_Seconds( void ) {
	return (double)clock() / CLOCKS_PER_SEC;
}

/*
====================
idSIMDSoA::Test
====================
*/
bool idSIMDSoA::Test( void ( *print )( const char *line ) ) {
	const int num = 100003;	// not a multiple of 8, so the scalar tail runs too
	const int reps = 20;
	float *f = (float *)malloc( sizeof( float ) * num * 16 );
	unsigned char *ref = (unsigned char *)malloc( num );
	unsigned char *out = (unsigned char *)malloc( num );
	if ( !f || !ref || !out ) {
		free( f ); free( ref ); free( out );
		return false;
	}
	idRandom rnd( 1234 );
	float *mnx = f, *mny = f + num, *mnz = f + num * 2, *mxx = f + num * 3, *mxy = f + num * 4, *mxz = f + num * 5;
	float *rad = f + num * 6, *tx = f + num * 7, *ty = f + num * 8, *tz = f + num * 9, *rx = f + num * 10, *ry = f + num * 11, *rz = f + num * 12;
	for ( int i = 0; i < num; i++ ) {
		mnx[i] = rnd.CRandomFloat() * 4096.0f; mny[i] = rnd.CRandomFloat() * 4096.0f; mnz[i] = rnd.CRandomFloat() * 1024.0f;
		mxx[i] = mnx[i] + rnd.RandomFloat() * 256.0f; mxy[i] = mny[i] + rnd.RandomFloat() * 256.0f; mxz[i] = mnz[i] + rnd.RandomFloat() * 256.0f;
		rad[i] = rnd.RandomFloat() * 128.0f;
	}
	const boundsSoA_t boxes = { mnx, mny, mnz, mxx, mxy, mxz, num };
	const spheresSoA_t spheres = { mnx, mny, mnz, rad, num };

	// a frustum like box of 6 outward facing planes, slightly rotated
	idPlane planes[6];
	planes[0] = idPlane( idVec3( 0.96f, 0.28f, 0.0f ), 1500.0f );
	planes[1] = idPlane( idVec3( -0.96f, -0.28f, 0.0f ), 1200.0f );
	planes[2] = idPlane( idVec3( -0.28f, 0.96f, 0.0f ), 900.0f );
	planes[3] = idPlane( idVec3( 0.28f, -0.96f, 0.0f ), 2000.0f );
	planes[4] = idPlane( idVec3( 0.0f, 0.0f, 1.0f ), 400.0f );
	planes[5] = idPlane( idVec3( 0.0f, 0.0f, -1.0f ), 600.0f );
	for ( int i = 0; i < 6; i++ ) {
		planes[i].Normalize();
	}
	const idMat3 axis = idAngles( 20.0f, 35.0f, 10.0f ).ToMat3();
	const idVec3 center( 300.0f, -200.0f, 100.0f ), extents( 800.0f, 300.0f, 200.0f );
	float mat[12] = { 0.8f, -0.6f, 0.0f, 10.0f, 0.6f, 0.8f, 0.0f, -20.0f, 0.0f, 0.0f, 1.0f, 30.0f };

	bool ok = true;
	double refTimes[5] = { 0, 0, 0, 0, 0 };
	const int supported = GetSupportedLevel();
	for ( int level = 0; level <= supported; level++ ) {
		int counts[3];
		double times[5];
		int mismatches = 0;
		double maxErr = 0.0;

		double t0 = SoA_Seconds();
		for ( int r = 0; r < reps; r++ ) {
			counts[0] = SoA_CullBoxesLevel( level, planes, 6, boxes, out );
		}
		times[0] = SoA_Seconds() - t0;
		SoA_CullBoxesLevel( 0, planes, 6, boxes, ref );
		for ( int i = 0; i < num; i++ ) {
			mismatches += ref[i] != out[i];
		}

		t0 = SoA_Seconds();
		for ( int r = 0; r < reps; r++ ) {
			counts[1] = SoA_CullSpheresLevel( level, planes, 6, spheres, out );
		}
		times[1] = SoA_Seconds() - t0;
		SoA_CullSpheresLevel( 0, planes, 6, spheres, ref );
		for ( int i = 0; i < num; i++ ) {
			mismatches += ref[i] != out[i];
		}

		t0 = SoA_Seconds();
		for ( int r = 0; r < reps; r++ ) {
			counts[2] = SoA_OBBLevel( level, center, axis, extents, boxes, out );
		}
		times[2] = SoA_Seconds() - t0;
		SoA_OBBLevel( 0, center, axis, extents, boxes, ref );
		for ( int i = 0; i < num; i++ ) {
			mismatches += ref[i] != out[i];
		}

		t0 = SoA_Seconds();
		for ( int r = 0; r < reps; r++ ) {
			SoA_TransformLevel( level, mat, mnx, mny, mnz, tx, ty, tz, num );
		}
		times[3] = SoA_Seconds() - t0;
		SoA_TransformLevel( 0, mat, mnx, mny, mnz, rx, ry, rz, num );
		for ( int i = 0; i < num; i++ ) {
			maxErr = Max( maxErr, (double)fabsf( tx[i] - rx[i] ) + fabsf( ty[i] - ry[i] ) + fabsf( tz[i] - rz[i] ) );
		}

		t0 = SoA_Seconds();
		for ( int r = 0; r < reps; r++ ) {
			SoA_LerpLevel( level, mnx, mxx, 0.3f, tx, num );
		}
		times[4] = SoA_Seconds() - t0;
		SoA_LerpLevel( 0, mnx, mxx, 0.3f, rx, num );
		for ( int i = 0; i < num; i++ ) {
			maxErr = Max( maxErr, (double)fabsf( tx[i] - rx[i] ) );
		}

		if ( level == 0 ) {
			memcpy( refTimes, times, sizeof( times ) );
		}
		// FMA rounds once instead of twice, so an item exactly on a plane may flip; allow a handful in 100k
		const bool levelOk = mismatches <= 8 && maxErr < 0.01;
		ok &= levelOk;
		char line[512];
		idStr::snPrintf( line, sizeof( line ), "soa %-20s boxes %d/%d spheres %d obb %d | ms boxes %.2f (x%.1f) spheres %.2f (x%.1f) obb %.2f (x%.1f) xform %.2f (x%.1f) lerp %.2f (x%.1f) | mismatches %d, max error %g %s",
			GetLevelName( level ), counts[0], num, counts[1], counts[2],
			times[0] * 1000.0 / reps, refTimes[0] / Max( times[0], 1e-9 ), times[1] * 1000.0 / reps, refTimes[1] / Max( times[1], 1e-9 ),
			times[2] * 1000.0 / reps, refTimes[2] / Max( times[2], 1e-9 ), times[3] * 1000.0 / reps, refTimes[3] / Max( times[3], 1e-9 ),
			times[4] * 1000.0 / reps, refTimes[4] / Max( times[4], 1e-9 ), mismatches, maxErr, levelOk ? "OK" : "FAILED" );
		print( line );
	}
	free( f );
	free( ref );
	free( out );
	return ok;
}

