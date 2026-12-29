// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Ground truth ambient occlusion of one half resolution pixel, searched in the depth buffer (after Jimenez et al.
// 2016, "Practical Real-Time Strategies for Accurate Indirect Occlusion"): two slices, rotated per pixel and frame,
// each searched for its highest horizon on both sides within r_vkSSAORadius world units; the visible arc between the
// horizons, weighted by the projected normal, is the cosine weighted visibility.
// gtao.comp uses it for everything, rtao.comp for the view weapon. Needs viewDepth and ids.

const float PI = 3.14159265;
const float HALF_PI = 1.57079633;
const int GTAO_SLICES = 2;
const int GTAO_STEPS = 6;	// per side of a slice

/*
====================
FastAcos

	acos with an error below 0.0003 rad, for the horizon angles
====================
*/
float FastAcos( float x ) {
	float a = abs( x );
	float r = ( -0.0187293 * a + 0.0742610 ) * a - 0.2121144;
	r = ( r * a + 1.5707288 ) * sqrt( 1.0 - a );
	return x < 0.0 ? PI - r : r;
}

/*
====================
ScreenVisibility

	w: view distance of the pixel, p: its world position, n: its normal. 1 = open
====================
*/
float ScreenVisibility( ivec2 half_, ivec2 pixel, float w, vec3 p, vec3 n ) {
	vec2 ndc = PixelToNdc( pixel );
	vec3 v = normalize( lc.viewOrigin.xyz - p );

	// the radius in render pixels at this distance: one pixel step on screen at the pixel's view distance
	float pixelWorld = length( ReconstructPosition( ndc + vec2( 2.0 * lc.renderSize.z, 0.0 ), w ) - p );
	float radius = lc.ssao.x;
	float radiusPixels = min( radius / max( pixelWorld, 1e-4 ), lc.ssao.w );
	if ( radiusPixels < 1.5 ) {
		return 1.0;	// smaller than a pixel: nothing to find
	}
	// samples fade out over the outer part of the radius instead of stopping at a hard edge
	float falloffRange = 0.6 * radius;
	float falloffMul = -1.0 / falloffRange;
	float falloffAdd = radius / falloffRange;

	float noiseSlice = InterleavedGradientNoise( vec2( half_ ), lc.options.y );
	float noiseStep = fract( noiseSlice * 7.13 + 0.37 );
	ivec2 maxPixel = ivec2( lc.renderSize.xy ) - 1;

	float visibility = 0.0;
	for ( int slice = 0; slice < GTAO_SLICES; slice++ ) {
		float phi = ( float( slice ) + noiseSlice ) * ( PI / float( GTAO_SLICES ) );
		vec2 dir = vec2( cos( phi ), sin( phi ) );	// screen, render pixels, rows down

		// the slice plane in world space: the screen direction on the plane of the pixel's view distance
		vec2 dirNdc = vec2( dir.x * 2.0 * lc.renderSize.z, -dir.y * 2.0 * lc.renderSize.w );
		vec3 directionVec = normalize( ReconstructPosition( ndc + dirNdc, w ) - p );
		vec3 orthoDir = directionVec - dot( directionVec, v ) * v;
		vec3 axis = normalize( cross( orthoDir, v ) );
		vec3 projN = n - axis * dot( n, axis );
		float projLen = length( projN );
		if ( projLen < 1e-4 ) {
			visibility += 1.0;
			continue;
		}
		float cosN = clamp( dot( projN, v ) / projLen, 0.0, 1.0 );
		float signN = dot( orthoDir, projN ) >= 0.0 ? 1.0 : -1.0;
		float nAngle = signN * FastAcos( cosN );

		// side 0 along +dir, side 1 along -dir; start at the lowest horizon the normal allows
		float lowCos0 = cos( nAngle + HALF_PI );
		float lowCos1 = cos( nAngle - HALF_PI );
		float horizonCos0 = lowCos0;
		float horizonCos1 = lowCos1;
		for ( int s = 0; s < GTAO_STEPS; s++ ) {
			// quadratic spacing: more samples near the pixel, where the small creases are
			float t = ( float( s ) + noiseStep ) / float( GTAO_STEPS );
			float dist = max( t * t * radiusPixels, 1.0 + float( s ) );
			vec2 offset = dir * dist;
			for ( int side = 0; side < 2; side++ ) {
				ivec2 sp = ivec2( vec2( pixel ) + 0.5 + ( side == 0 ? offset : -offset ) );
				if ( any( lessThan( sp, ivec2( 0 ) ) ) || any( greaterThan( sp, maxPixel ) ) ) {
					continue;
				}
				if ( texelFetch( ids, sp, 0 ).r == VIS_EMPTY ) {
					continue;	// the sky blocks nothing
				}
				vec3 sPos = ReconstructPosition( PixelToNdc( sp ), texelFetch( viewDepth, sp, 0 ).r );
				vec3 delta = sPos - p;
				float len = length( delta );
				if ( len < 1e-3 ) {
					continue;
				}
				float weight = clamp( len * falloffMul + falloffAdd, 0.0, 1.0 );
				float shc = dot( delta / len, v );
				if ( side == 0 ) {
					horizonCos0 = max( horizonCos0, mix( lowCos0, shc, weight ) );
				} else {
					horizonCos1 = max( horizonCos1, mix( lowCos1, shc, weight ) );
				}
			}
		}
		// angles of the two horizons in the slice, measured from the view vector, clamped to the hemisphere
		// around the projected normal
		float h0 = -FastAcos( horizonCos1 );
		float h1 = FastAcos( horizonCos0 );
		h0 = nAngle + max( h0 - nAngle, -HALF_PI );
		h1 = nAngle + min( h1 - nAngle, HALF_PI );
		float sinN = sin( nAngle );
		float arc0 = ( cosN + 2.0 * h0 * sinN - cos( 2.0 * h0 - nAngle ) ) * 0.25;
		float arc1 = ( cosN + 2.0 * h1 * sinN - cos( 2.0 * h1 - nAngle ) ) * 0.25;
		visibility += projLen * ( arc0 + arc1 );
	}
	return clamp( visibility / float( GTAO_SLICES ), 0.0, 1.0 );
}
