/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - SIMD SoA Math: Whole file is new. AVX2 + FMA level of idSIMDSoA: 8 items per instruction.
// CMake compiles this file with -mavx2 -mfma on GCC / Clang and /arch:AVX2 on MSVC. Nothing here runs unless
// idSIMDSoA detected AVX2, FMA and OS support for the YMM registers, so the rest of the engine still runs on
// CPUs without AVX2.

#include "sys/platform.h"
#include "idlib/math/SimdSoA.h"
#include "idlib/math/SimdSoA_local.h"

#if ( defined( _MSC_VER ) && defined( _M_X64 ) ) || ( defined( __AVX2__ ) && defined( __FMA__ ) )

#include <immintrin.h>

typedef __m256			soaF;
typedef __m256			soaM;
#define SOA_LINKAGE
#define SOA_W					8
#define SOA_FN( name )			name##_AVX2
#define SOA_LOAD( p )			_mm256_loadu_ps( p )
#define SOA_STORE( p, v )		_mm256_storeu_ps( p, v )
#define SOA_SET1( x )			_mm256_set1_ps( x )
#define SOA_ADD( a, b )			_mm256_add_ps( a, b )
#define SOA_SUB( a, b )			_mm256_sub_ps( a, b )
#define SOA_MUL( a, b )			_mm256_mul_ps( a, b )
#define SOA_FMA( a, b, c )		_mm256_fmadd_ps( a, b, c )
#define SOA_ABS( a )			_mm256_andnot_ps( _mm256_set1_ps( -0.0f ), a )
#define SOA_CMPGT( a, b )		_mm256_cmp_ps( a, b, _CMP_GT_OQ )
#define SOA_MASK_NONE()			_mm256_setzero_ps()
#define SOA_MASK_OR( a, b )		_mm256_or_ps( a, b )

// writes 1 for lanes NOT set in the mask, returns how many
static ID_INLINE int SOA_STORE_NOT_MASK( unsigned char *out, __m256 m ) {
	const int bits = ~_mm256_movemask_ps( m ) & 0xff;
	int count = 0;
	for ( int k = 0; k < 8; k++ ) {
		out[k] = ( bits >> k ) & 1;
		count += out[k];
	}
	return count;
}

#include "idlib/math/SimdSoA_kernels.inl"

bool SoA_HaveAVX2Kernels( void ) { return true; }

#else

bool SoA_HaveAVX2Kernels( void ) { return false; }
int CullBoxes_AVX2( const float *, int, const idBoundsSoA &, unsigned char *, int, int ) { return 0; }
int CullSpheres_AVX2( const float *, int, const idSpheresSoA &, unsigned char *, int, int ) { return 0; }
int OBBOverlapsBoxes_AVX2( const float *, const idBoundsSoA &, unsigned char *, int, int ) { return 0; }
void TransformPoints_AVX2( const float *, const float *, const float *, const float *, float *, float *, float *, int, int ) {}
void Lerp_AVX2( const float *, const float *, float, float *, int, int ) {}

#endif

// End of Code Modification - SIMD SoA Math
