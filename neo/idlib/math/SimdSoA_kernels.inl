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

// Code Modification - SIMD SoA Math: Whole file is new. The kernels of idSIMDSoA written once against a tiny
// vector API (SOA_* macros). SimdSoA.cpp includes it for the scalar level, SimdSoA_SSE41.cpp and
// SimdSoA_AVX2.cpp for the vector levels, each compiled with the instruction set it needs.
// Required before including: SOA_LINKAGE (static or nothing), SOA_W (items per vector), SOA_FN( name ) (function name suffix), soaF (float
// vector), soaM (comparison mask), and the SOA_* operations used below.
// Each vector kernel processes [begin, end) with end - begin a multiple of SOA_W; the caller does the tail.

#ifndef SOA_FN
#error "include SimdSoA_kernels.inl only from the SimdSoA*.cpp files"
#endif

SOA_LINKAGE int SOA_FN( CullBoxes )( const float *planes, int numPlanes, const idBoundsSoA &b, unsigned char *visible, int begin, int end ) {
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		soaM outside = SOA_MASK_NONE();
		for ( int p = 0; p < numPlanes; p++ ) {
			const float *pl = planes + p * 4;
			// the box corner nearest to the plane's back side decides: if even it is in front, all of the box is
			const soaF x = SOA_LOAD( ( pl[0] > 0.0f ? b.minX : b.maxX ) + i );
			const soaF y = SOA_LOAD( ( pl[1] > 0.0f ? b.minY : b.maxY ) + i );
			const soaF z = SOA_LOAD( ( pl[2] > 0.0f ? b.minZ : b.maxZ ) + i );
			soaF d = SOA_FMA( SOA_SET1( pl[0] ), x, SOA_SET1( pl[3] ) );
			d = SOA_FMA( SOA_SET1( pl[1] ), y, d );
			d = SOA_FMA( SOA_SET1( pl[2] ), z, d );
			outside = SOA_MASK_OR( outside, SOA_CMPGT( d, SOA_SET1( 0.0f ) ) );
		}
		count += SOA_STORE_NOT_MASK( visible + i, outside );
	}
	return count;
}

SOA_LINKAGE int SOA_FN( CullSpheres )( const float *planes, int numPlanes, const idSpheresSoA &s, unsigned char *visible, int begin, int end ) {
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaF x = SOA_LOAD( s.x + i );
		const soaF y = SOA_LOAD( s.y + i );
		const soaF z = SOA_LOAD( s.z + i );
		const soaF r = SOA_LOAD( s.radius + i );
		soaM outside = SOA_MASK_NONE();
		for ( int p = 0; p < numPlanes; p++ ) {
			const float *pl = planes + p * 4;
			soaF d = SOA_FMA( SOA_SET1( pl[0] ), x, SOA_SET1( pl[3] ) );
			d = SOA_FMA( SOA_SET1( pl[1] ), y, d );
			d = SOA_FMA( SOA_SET1( pl[2] ), z, d );
			outside = SOA_MASK_OR( outside, SOA_CMPGT( d, r ) );
		}
		count += SOA_STORE_NOT_MASK( visible + i, outside );
	}
	return count;
}

// obb: center[3], axes[9] (rows), extents[3], worldRadius[3] (OBB half size along each world axis),
// absAxes[9] (absolute values of axes)
SOA_LINKAGE int SOA_FN( OBBOverlapsBoxes )( const float *obb, const idBoundsSoA &b, unsigned char *overlap, int begin, int end ) {
	const float *c = obb;
	const float *ax = obb + 3;
	const float *ext = obb + 12;
	const float *wr = obb + 15;
	const float *aa = obb + 18;
	const soaF half = SOA_SET1( 0.5f );
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaF mnx = SOA_LOAD( b.minX + i ), mny = SOA_LOAD( b.minY + i ), mnz = SOA_LOAD( b.minZ + i );
		const soaF mxx = SOA_LOAD( b.maxX + i ), mxy = SOA_LOAD( b.maxY + i ), mxz = SOA_LOAD( b.maxZ + i );
		// box center relative to the OBB center, and box half sizes
		const soaF dx = SOA_SUB( SOA_MUL( SOA_ADD( mnx, mxx ), half ), SOA_SET1( c[0] ) );
		const soaF dy = SOA_SUB( SOA_MUL( SOA_ADD( mny, mxy ), half ), SOA_SET1( c[1] ) );
		const soaF dz = SOA_SUB( SOA_MUL( SOA_ADD( mnz, mxz ), half ), SOA_SET1( c[2] ) );
		const soaF hx = SOA_MUL( SOA_SUB( mxx, mnx ), half );
		const soaF hy = SOA_MUL( SOA_SUB( mxy, mny ), half );
		const soaF hz = SOA_MUL( SOA_SUB( mxz, mnz ), half );
		// world axes
		soaM separated = SOA_CMPGT( SOA_ABS( dx ), SOA_ADD( hx, SOA_SET1( wr[0] ) ) );
		separated = SOA_MASK_OR( separated, SOA_CMPGT( SOA_ABS( dy ), SOA_ADD( hy, SOA_SET1( wr[1] ) ) ) );
		separated = SOA_MASK_OR( separated, SOA_CMPGT( SOA_ABS( dz ), SOA_ADD( hz, SOA_SET1( wr[2] ) ) ) );
		// OBB axes
		for ( int j = 0; j < 3; j++ ) {
			soaF dist = SOA_MUL( SOA_SET1( ax[j * 3 + 0] ), dx );
			dist = SOA_FMA( SOA_SET1( ax[j * 3 + 1] ), dy, dist );
			dist = SOA_FMA( SOA_SET1( ax[j * 3 + 2] ), dz, dist );
			soaF r = SOA_FMA( SOA_SET1( aa[j * 3 + 0] ), hx, SOA_SET1( ext[j] ) );
			r = SOA_FMA( SOA_SET1( aa[j * 3 + 1] ), hy, r );
			r = SOA_FMA( SOA_SET1( aa[j * 3 + 2] ), hz, r );
			separated = SOA_MASK_OR( separated, SOA_CMPGT( SOA_ABS( dist ), r ) );
		}
		count += SOA_STORE_NOT_MASK( overlap + i, separated );
	}
	return count;
}

SOA_LINKAGE void SOA_FN( TransformPoints )( const float *m, const float *x, const float *y, const float *z, float *ox, float *oy, float *oz, int begin, int end ) {
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaF px = SOA_LOAD( x + i ), py = SOA_LOAD( y + i ), pz = SOA_LOAD( z + i );
		for ( int r = 0; r < 3; r++ ) {
			soaF v = SOA_FMA( SOA_SET1( m[r * 4 + 0] ), px, SOA_SET1( m[r * 4 + 3] ) );
			v = SOA_FMA( SOA_SET1( m[r * 4 + 1] ), py, v );
			v = SOA_FMA( SOA_SET1( m[r * 4 + 2] ), pz, v );
			SOA_STORE( ( r == 0 ? ox : ( r == 1 ? oy : oz ) ) + i, v );
		}
	}
}

SOA_LINKAGE void SOA_FN( Lerp )( const float *a, const float *b, float t, float *out, int begin, int end ) {
	const soaF vt = SOA_SET1( t );
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaF va = SOA_LOAD( a + i );
		SOA_STORE( out + i, SOA_FMA( SOA_SUB( SOA_LOAD( b + i ), va ), vt, va ) );
	}
}

// End of Code Modification - SIMD SoA Math
