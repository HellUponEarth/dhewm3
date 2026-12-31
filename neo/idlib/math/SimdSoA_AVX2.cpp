/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// AVX2 + FMA level of idSIMDSoA: 8 items per instruction.
// CMake compiles this file with -mavx2 -mfma on GCC / Clang and /arch:AVX2 on MSVC. Nothing here runs unless
// idSIMDSoA detected AVX2, FMA and OS support for the YMM registers, so the rest of the engine still runs on
// CPUs without AVX2.

#include "sys/platform.h"
#include "idlib/math/SimdSoA.h"
#include "idlib/math/SimdSoA_local.h"

#if ( defined( _MSC_VER ) && defined( _M_X64 ) ) || ( defined( __AVX2__ ) && defined( __FMA__ ) )

#include <immintrin.h>

#if defined( _MSC_VER )
	// LineSides needs the rounding of separate multiplies and adds (GCC and Clang get -ffp-contract=off from CMake)
	#pragma fp_contract( off )
#endif

typedef __m256			soaFloat_t;
typedef __m256			soaMask_t;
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

#define SOA_MASK_ALL( m )		( _mm256_movemask_ps( m ) == 0xff )
#define SOA_NOT_MASK_BITS( m )	( ~_mm256_movemask_ps( m ) & 0xff )
#define SOA_SIGN_BITS( a )		_mm256_movemask_ps( a )

// lanes whose integer has none of the bits
static ID_INLINE __m256 SOA_NO_BITS( const int *p, int bits ) {
	const __m256i v = _mm256_and_si256( _mm256_loadu_si256( (const __m256i *)p ), _mm256_set1_epi32( bits ) );
	return _mm256_castsi256_ps( _mm256_cmpeq_epi32( v, _mm256_setzero_si256() ) );
}
// one bit for each lane that has some, but not all, of its own bits in 'bits'
static ID_INLINE int SOA_SPLIT_BITS( const unsigned int *p, unsigned int bits ) {
	const __m256i m = _mm256_loadu_si256( (const __m256i *)p );
	const __m256i v = _mm256_and_si256( m, _mm256_set1_epi32( (int)bits ) );
	const __m256i same = _mm256_or_si256( _mm256_cmpeq_epi32( v, _mm256_setzero_si256() ), _mm256_cmpeq_epi32( v, m ) );
	return ~_mm256_movemask_ps( _mm256_castsi256_ps( same ) ) & 0xff;
}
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
int CullBoxes_AVX2( const float *, int, const boundsSoA_t &, unsigned char *, int, int ) { return 0; }
int CullSpheres_AVX2( const float *, int, const spheresSoA_t &, unsigned char *, int, int ) { return 0; }
int OBBOverlapsBoxes_AVX2( const float *, const boundsSoA_t &, unsigned char *, int, int ) { return 0; }
void TransformPoints_AVX2( const float *, const float *, const float *, const float *, float *, float *, float *, int, int ) {}
void Lerp_AVX2( const float *, const float *, float, float *, int, int ) {}
void CullBoxGroups_AVX2( const boxGroupQuery_t &, const boxGroupSoA_t *, int, unsigned char * ) {}
void LineSides_AVX2( const float *, int, const linesSoA_t &, unsigned int * ) {}
unsigned int SplitPairs_AVX2( unsigned int, const unsigned int *, int ) { return 0; }

#endif

