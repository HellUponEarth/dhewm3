/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The kernels of idSIMDSoA written once against a tiny
// vector API (SOA_* macros). SimdSoA.cpp includes it for the scalar level, SimdSoA_SSE41.cpp and
// SimdSoA_AVX2.cpp for the vector levels, each compiled with the instruction set it needs.
// Required before including: SOA_LINKAGE (static or nothing), SOA_W (items per vector), SOA_FN( name ) (function name suffix), soaFloat_t (float
// vector), soaMask_t (comparison mask), and the SOA_* operations used below.
// Each vector kernel processes [begin, end) with end - begin a multiple of SOA_W; the caller does the tail.

#ifndef SOA_FN
#error "include SimdSoA_kernels.inl only from the SimdSoA*.cpp files"
#endif

SOA_LINKAGE int SOA_FN( CullBoxes )( const float *planes, int numPlanes, const boundsSoA_t &b, unsigned char *visible, int begin, int end ) {
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		soaMask_t outside = SOA_MASK_NONE();
		for ( int p = 0; p < numPlanes; p++ ) {
			const float *pl = planes + p * 4;
			// the box corner nearest to the plane's back side decides: if even it is in front, all of the box is
			const soaFloat_t x = SOA_LOAD( ( pl[0] > 0.0f ? b.minX : b.maxX ) + i );
			const soaFloat_t y = SOA_LOAD( ( pl[1] > 0.0f ? b.minY : b.maxY ) + i );
			const soaFloat_t z = SOA_LOAD( ( pl[2] > 0.0f ? b.minZ : b.maxZ ) + i );
			soaFloat_t d = SOA_FMA( SOA_SET1( pl[0] ), x, SOA_SET1( pl[3] ) );
			d = SOA_FMA( SOA_SET1( pl[1] ), y, d );
			d = SOA_FMA( SOA_SET1( pl[2] ), z, d );
			outside = SOA_MASK_OR( outside, SOA_CMPGT( d, SOA_SET1( 0.0f ) ) );
		}
		count += SOA_STORE_NOT_MASK( visible + i, outside );
	}
	return count;
}

SOA_LINKAGE int SOA_FN( CullSpheres )( const float *planes, int numPlanes, const spheresSoA_t &s, unsigned char *visible, int begin, int end ) {
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaFloat_t x = SOA_LOAD( s.x + i );
		const soaFloat_t y = SOA_LOAD( s.y + i );
		const soaFloat_t z = SOA_LOAD( s.z + i );
		const soaFloat_t r = SOA_LOAD( s.radius + i );
		soaMask_t outside = SOA_MASK_NONE();
		for ( int p = 0; p < numPlanes; p++ ) {
			const float *pl = planes + p * 4;
			soaFloat_t d = SOA_FMA( SOA_SET1( pl[0] ), x, SOA_SET1( pl[3] ) );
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
SOA_LINKAGE int SOA_FN( OBBOverlapsBoxes )( const float *obb, const boundsSoA_t &b, unsigned char *overlap, int begin, int end ) {
	const float *c = obb;
	const float *ax = obb + 3;
	const float *ext = obb + 12;
	const float *wr = obb + 15;
	const float *aa = obb + 18;
	const soaFloat_t half = SOA_SET1( 0.5f );
	int count = 0;
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaFloat_t mnx = SOA_LOAD( b.minX + i ), mny = SOA_LOAD( b.minY + i ), mnz = SOA_LOAD( b.minZ + i );
		const soaFloat_t mxx = SOA_LOAD( b.maxX + i ), mxy = SOA_LOAD( b.maxY + i ), mxz = SOA_LOAD( b.maxZ + i );
		// box center relative to the OBB center, and box half sizes
		const soaFloat_t dx = SOA_SUB( SOA_MUL( SOA_ADD( mnx, mxx ), half ), SOA_SET1( c[0] ) );
		const soaFloat_t dy = SOA_SUB( SOA_MUL( SOA_ADD( mny, mxy ), half ), SOA_SET1( c[1] ) );
		const soaFloat_t dz = SOA_SUB( SOA_MUL( SOA_ADD( mnz, mxz ), half ), SOA_SET1( c[2] ) );
		const soaFloat_t hx = SOA_MUL( SOA_SUB( mxx, mnx ), half );
		const soaFloat_t hy = SOA_MUL( SOA_SUB( mxy, mny ), half );
		const soaFloat_t hz = SOA_MUL( SOA_SUB( mxz, mnz ), half );
		// world axes
		soaMask_t separated = SOA_CMPGT( SOA_ABS( dx ), SOA_ADD( hx, SOA_SET1( wr[0] ) ) );
		separated = SOA_MASK_OR( separated, SOA_CMPGT( SOA_ABS( dy ), SOA_ADD( hy, SOA_SET1( wr[1] ) ) ) );
		separated = SOA_MASK_OR( separated, SOA_CMPGT( SOA_ABS( dz ), SOA_ADD( hz, SOA_SET1( wr[2] ) ) ) );
		// OBB axes
		for ( int j = 0; j < 3; j++ ) {
			soaFloat_t dist = SOA_MUL( SOA_SET1( ax[j * 3 + 0] ), dx );
			dist = SOA_FMA( SOA_SET1( ax[j * 3 + 1] ), dy, dist );
			dist = SOA_FMA( SOA_SET1( ax[j * 3 + 2] ), dz, dist );
			soaFloat_t r = SOA_FMA( SOA_SET1( aa[j * 3 + 0] ), hx, SOA_SET1( ext[j] ) );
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
		const soaFloat_t px = SOA_LOAD( x + i ), py = SOA_LOAD( y + i ), pz = SOA_LOAD( z + i );
		for ( int r = 0; r < 3; r++ ) {
			soaFloat_t v = SOA_FMA( SOA_SET1( m[r * 4 + 0] ), px, SOA_SET1( m[r * 4 + 3] ) );
			v = SOA_FMA( SOA_SET1( m[r * 4 + 1] ), py, v );
			v = SOA_FMA( SOA_SET1( m[r * 4 + 2] ), pz, v );
			SOA_STORE( ( r == 0 ? ox : ( r == 1 ? oy : oz ) ) + i, v );
		}
	}
}

SOA_LINKAGE void SOA_FN( Lerp )( const float *a, const float *b, float t, float *out, int begin, int end ) {
	const soaFloat_t vt = SOA_SET1( t );
	for ( int i = begin; i < end; i += SOA_W ) {
		const soaFloat_t va = SOA_LOAD( a + i );
		SOA_STORE( out + i, SOA_FMA( SOA_SUB( SOA_LOAD( b + i ), va ), vt, va ) );
	}
}

// tests the cheap and most telling things first: most groups are done after the contents and the bounds
SOA_LINKAGE void SOA_FN( CullBoxGroups )( const boxGroupQuery_t &q, const boxGroupSoA_t *groups, int numGroups, unsigned char *passed ) {
	const soaFloat_t half = SOA_SET1( 0.5f );
	for ( int g = 0; g < numGroups; g++ ) {
		const boxGroupSoA_t &b = groups[g];
		int bits = 0;
		for ( int i = 0; i < SOA_BOX_GROUP; i += SOA_W ) {
			const soaFloat_t mnx = SOA_LOAD( b.minX + i ), mny = SOA_LOAD( b.minY + i ), mnz = SOA_LOAD( b.minZ + i );
			const soaFloat_t mxx = SOA_LOAD( b.maxX + i ), mxy = SOA_LOAD( b.maxY + i ), mxz = SOA_LOAD( b.maxZ + i );
			soaMask_t out = SOA_NO_BITS( b.contents + i, q.contents );
			out = SOA_MASK_OR( out, SOA_CMPGT( mnx, SOA_SET1( q.maxs[0] ) ) );
			out = SOA_MASK_OR( out, SOA_CMPGT( mny, SOA_SET1( q.maxs[1] ) ) );
			out = SOA_MASK_OR( out, SOA_CMPGT( mnz, SOA_SET1( q.maxs[2] ) ) );
			out = SOA_MASK_OR( out, SOA_CMPGT( SOA_SET1( q.mins[0] ), mxx ) );
			out = SOA_MASK_OR( out, SOA_CMPGT( SOA_SET1( q.mins[1] ), mxy ) );
			out = SOA_MASK_OR( out, SOA_CMPGT( SOA_SET1( q.mins[2] ), mxz ) );
			if ( SOA_MASK_ALL( out ) ) {
				continue;
			}
			const soaFloat_t nx = SOA_LOAD( b.normalX + i ), ny = SOA_LOAD( b.normalY + i ), nz = SOA_LOAD( b.normalZ + i );
			soaFloat_t d = SOA_MUL( nx, SOA_SET1( q.dir[0] ) );
			d = SOA_FMA( ny, SOA_SET1( q.dir[1] ), d );
			d = SOA_FMA( nz, SOA_SET1( q.dir[2] ), d );
			out = SOA_MASK_OR( out, SOA_CMPGT( d, SOA_SET1( q.dirSlack ) ) );
			// distance of the box to the slab planes
			const soaFloat_t cx = SOA_MUL( SOA_ADD( mnx, mxx ), half ), hx = SOA_MUL( SOA_SUB( mxx, mnx ), half );
			const soaFloat_t cy = SOA_MUL( SOA_ADD( mny, mxy ), half ), hy = SOA_MUL( SOA_SUB( mxy, mny ), half );
			const soaFloat_t cz = SOA_MUL( SOA_ADD( mnz, mxz ), half ), hz = SOA_MUL( SOA_SUB( mxz, mnz ), half );
			for ( int j = 0; j < 2; j++ ) {
				const soaFloat_t sx = SOA_SET1( q.slab[j][0] ), sy = SOA_SET1( q.slab[j][1] ), sz = SOA_SET1( q.slab[j][2] );
				d = SOA_FMA( sx, cx, SOA_SET1( q.slab[j][3] ) );
				d = SOA_FMA( sy, cy, d );
				d = SOA_FMA( sz, cz, d );
				soaFloat_t r = SOA_FMA( SOA_ABS( sx ), hx, SOA_SET1( q.slabDist[j] ) );
				r = SOA_FMA( SOA_ABS( sy ), hy, r );
				r = SOA_FMA( SOA_ABS( sz ), hz, r );
				out = SOA_MASK_OR( out, SOA_CMPGT( SOA_ABS( d ), r ) );
			}
			// the center +- extents against the planes of the boxes
			d = SOA_FMA( nx, SOA_SET1( q.center[0] ), SOA_LOAD( b.planeD + i ) );
			d = SOA_FMA( ny, SOA_SET1( q.center[1] ), d );
			d = SOA_FMA( nz, SOA_SET1( q.center[2] ), d );
			soaFloat_t r = SOA_FMA( SOA_ABS( nx ), SOA_SET1( q.extents[0] ), SOA_SET1( q.sideSlack ) );
			r = SOA_FMA( SOA_ABS( ny ), SOA_SET1( q.extents[1] ), r );
			r = SOA_FMA( SOA_ABS( nz ), SOA_SET1( q.extents[2] ), r );
			out = SOA_MASK_OR( out, SOA_CMPGT( SOA_ABS( d ), r ) );
			bits |= SOA_NOT_MASK_BITS( out ) << i;
		}
		passed[g] = (unsigned char)bits;
	}
}

// The products are added in the order of idPluecker::PermutedInnerProduct, and without fused multiply-add: the sign
// has to be the one that function gives, also when the lines (nearly) touch.
SOA_LINKAGE void SOA_FN( LineSides )( const float *pl, int numPl, const linesSoA_t &lines, unsigned int *sides ) {
	for ( int n = 0; n < numPl; n++, pl += 6 ) {
		unsigned int bits = 0;
		for ( int i = 0; i < lines.num; i += SOA_W ) {
			soaFloat_t d = SOA_MUL( SOA_SET1( pl[0] ), SOA_LOAD( lines.p[4] + i ) );
			d = SOA_ADD( d, SOA_MUL( SOA_SET1( pl[1] ), SOA_LOAD( lines.p[5] + i ) ) );
			d = SOA_ADD( d, SOA_MUL( SOA_SET1( pl[2] ), SOA_LOAD( lines.p[3] + i ) ) );
			d = SOA_ADD( d, SOA_MUL( SOA_SET1( pl[4] ), SOA_LOAD( lines.p[0] + i ) ) );
			d = SOA_ADD( d, SOA_MUL( SOA_SET1( pl[5] ), SOA_LOAD( lines.p[1] + i ) ) );
			d = SOA_ADD( d, SOA_MUL( SOA_SET1( pl[3] ), SOA_LOAD( lines.p[2] + i ) ) );
			bits |= (unsigned int)SOA_SIGN_BITS( d ) << i;
		}
		sides[n] = bits;
	}
}

SOA_LINKAGE unsigned int SOA_FN( SplitPairs )( unsigned int sides, const unsigned int *pairMasks, int num ) {
	unsigned int bits = 0;
	for ( int i = 0; i < num; i += SOA_W ) {
		bits |= (unsigned int)SOA_SPLIT_BITS( pairMasks + i, sides ) << i;
	}
	return bits;
}
