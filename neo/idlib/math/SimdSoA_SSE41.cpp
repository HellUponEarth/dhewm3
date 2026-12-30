/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// SSE4.1 level of idSIMDSoA: 4 items per instruction.
// CMake compiles this file with -msse4.1 on GCC / Clang (MSVC needs no flag for SSE4.1 intrinsics).

#include "sys/platform.h"
#include "idlib/math/SimdSoA.h"
#include "idlib/math/SimdSoA_local.h"

#if ( defined( _MSC_VER ) && ( defined( _M_IX86 ) || defined( _M_X64 ) ) ) || defined( __SSE4_1__ )

#include <smmintrin.h>

typedef __m128			soaFloat_t;
typedef __m128			soaMask_t;
#define SOA_LINKAGE
#define SOA_W					4
#define SOA_FN( name )			name##_SSE41
#define SOA_LOAD( p )			_mm_loadu_ps( p )
#define SOA_STORE( p, v )		_mm_storeu_ps( p, v )
#define SOA_SET1( x )			_mm_set1_ps( x )
#define SOA_ADD( a, b )			_mm_add_ps( a, b )
#define SOA_SUB( a, b )			_mm_sub_ps( a, b )
#define SOA_MUL( a, b )			_mm_mul_ps( a, b )
#define SOA_FMA( a, b, c )		_mm_add_ps( _mm_mul_ps( a, b ), c )
#define SOA_ABS( a )			_mm_andnot_ps( _mm_set1_ps( -0.0f ), a )
#define SOA_CMPGT( a, b )		_mm_cmpgt_ps( a, b )
#define SOA_MASK_NONE()			_mm_setzero_ps()
#define SOA_MASK_OR( a, b )		_mm_or_ps( a, b )

#define SOA_MASK_ALL( m )		( _mm_movemask_ps( m ) == 0xf )
#define SOA_NOT_MASK_BITS( m )	( ~_mm_movemask_ps( m ) & 0xf )
#define SOA_SIGN_BITS( a )		_mm_movemask_ps( a )

// lanes whose integer has none of the bits
static ID_INLINE __m128 SOA_NO_BITS( const int *p, int bits ) {
	const __m128i v = _mm_and_si128( _mm_loadu_si128( (const __m128i *)p ), _mm_set1_epi32( bits ) );
	return _mm_castsi128_ps( _mm_cmpeq_epi32( v, _mm_setzero_si128() ) );
}
// one bit for each lane that has some, but not all, of its own bits in 'bits'
static ID_INLINE int SOA_SPLIT_BITS( const unsigned int *p, unsigned int bits ) {
	const __m128i m = _mm_loadu_si128( (const __m128i *)p );
	const __m128i v = _mm_and_si128( m, _mm_set1_epi32( (int)bits ) );
	const __m128i same = _mm_or_si128( _mm_cmpeq_epi32( v, _mm_setzero_si128() ), _mm_cmpeq_epi32( v, m ) );
	return ~_mm_movemask_ps( _mm_castsi128_ps( same ) ) & 0xf;
}
// writes 1 for lanes NOT set in the mask, returns how many
static ID_INLINE int SOA_STORE_NOT_MASK( unsigned char *out, __m128 m ) {
	const int bits = ~_mm_movemask_ps( m ) & 0xf;
	out[0] = bits & 1; out[1] = ( bits >> 1 ) & 1; out[2] = ( bits >> 2 ) & 1; out[3] = ( bits >> 3 ) & 1;
	return out[0] + out[1] + out[2] + out[3];
}

#include "idlib/math/SimdSoA_kernels.inl"

bool SoA_HaveSSE41Kernels( void ) { return true; }

#else

// not an x86 build (or the compiler can't target SSE4.1): the dispatcher never selects this level
bool SoA_HaveSSE41Kernels( void ) { return false; }
int CullBoxes_SSE41( const float *, int, const boundsSoA_t &, unsigned char *, int, int ) { return 0; }
int CullSpheres_SSE41( const float *, int, const spheresSoA_t &, unsigned char *, int, int ) { return 0; }
int OBBOverlapsBoxes_SSE41( const float *, const boundsSoA_t &, unsigned char *, int, int ) { return 0; }
void TransformPoints_SSE41( const float *, const float *, const float *, const float *, float *, float *, float *, int, int ) {}
void Lerp_SSE41( const float *, const float *, float, float *, int, int ) {}
void CullBoxGroups_SSE41( const boxGroupQuery_t &, const boxGroupSoA_t *, int, unsigned char * ) {}
void LineSides_SSE41( const float *, int, const linesSoA_t &, unsigned int * ) {}
unsigned int SplitPairs_SSE41( unsigned int, const unsigned int *, int ) { return 0; }

#endif

