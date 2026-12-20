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

// Code Modification - SIMD SoA Math: Whole file is new. SSE4.1 level of idSIMDSoA: 4 items per instruction.
// CMake compiles this file with -msse4.1 on GCC / Clang (MSVC needs no flag for SSE4.1 intrinsics).

#include "sys/platform.h"
#include "idlib/math/SimdSoA.h"
#include "idlib/math/SimdSoA_local.h"

#if ( defined( _MSC_VER ) && ( defined( _M_IX86 ) || defined( _M_X64 ) ) ) || defined( __SSE4_1__ )

#include <smmintrin.h>

typedef __m128			soaF;
typedef __m128			soaM;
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
int CullBoxes_SSE41( const float *, int, const idBoundsSoA &, unsigned char *, int, int ) { return 0; }
int CullSpheres_SSE41( const float *, int, const idSpheresSoA &, unsigned char *, int, int ) { return 0; }
int OBBOverlapsBoxes_SSE41( const float *, const idBoundsSoA &, unsigned char *, int, int ) { return 0; }
void TransformPoints_SSE41( const float *, const float *, const float *, const float *, float *, float *, float *, int, int ) {}
void Lerp_SSE41( const float *, const float *, float, float *, int, int ) {}

#endif

// End of Code Modification - SIMD SoA Math
