// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Lumen GI: the surface under a pixel. The G-buffer's normal is the bumped one; a probe on a bump would
// look into the wall, so probes use the normal of the depth buffer's surface where that is clear.
// Needs viewDepth, ids and gNormal.
bool SP_Surface( ivec2 px, out vec3 p, out vec3 n, out float w ) {
	p = vec3( 0.0 );
	n = vec3( 0.0, 0.0, 1.0 );
	w = 0.0;
	ivec2 size = ivec2( lc.renderSize.xy );
	if ( any( lessThan( px, ivec2( 0 ) ) ) || any( greaterThanEqual( px, size ) ) || texelFetch( ids, px, 0 ).r == VIS_EMPTY ) {
		return false;
	}
	w = texelFetch( viewDepth, px, 0 ).r;
	if ( w <= 0.0 ) {
		return false;
	}
	p = ReconstructPosition( PixelToNdc( px ), w );
	vec3 v = normalize( lc.viewOrigin.xyz - p );
	n = DecodeNormal( texelFetch( gNormal, px, 0 ).rg );
	// the smaller step to either side stays on the surface next to an edge
	vec3 step2[2];
	for ( int a = 0; a < 2; a++ ) {
		ivec2 o = a == 0 ? ivec2( 1, 0 ) : ivec2( 0, 1 );
		ivec2 q0 = clamp( px - o, ivec2( 0 ), size - 1 );
		ivec2 q1 = clamp( px + o, ivec2( 0 ), size - 1 );
		float w0 = texelFetch( viewDepth, q0, 0 ).r;
		float w1 = texelFetch( viewDepth, q1, 0 ).r;
		bool back = q1 == px || ( q0 != px && abs( w0 - w ) < abs( w1 - w ) );
		step2[a] = back ? p - ReconstructPosition( PixelToNdc( q0 ), w0 ) : ReconstructPosition( PixelToNdc( q1 ), w1 ) - p;
	}
	vec3 g = cross( step2[0], step2[1] );
	float len = length( g );
	if ( len > 1e-12 ) {
		g /= len;
		g = dot( g, v ) < 0.0 ? -g : g;
		if ( dot( g, n ) > 0.4 ) {
			n = g;
		}
	}
	if ( dot( n, v ) < 0.0 ) {
		n = normalize( n - v * dot( n, v ) * 1.01 );
	}
	return true;
}
// End of Code Modification - Lumen GI
