// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Bounce light in corners and under things (r_vkGIContact 2). The screen probes are up to 16 pixels apart, and what one of them
// sees next to a box isn't what the floor at the box's edge sees: light got in where the box is in the way, and the ambient
// occlusion that covered it darkens everything within its radius, lit by the box or not.
//
// So each gather pixel traces one short ray and compares: where it hits something close, the light of that surface takes the
// place of what the probe believed to come from there. Where the probe itself has something close in front of it that
// the pixel doesn't, the ray goes on and brings the light from behind it. In the open, both agree and nothing changes.
// The average over the frames (gi_resolve.comp) is the light of the pixel's own place, so no occlusion is multiplied on
// top of it in lighting.comp.
//
// Needs sp_common.glsl, gi_trace.glsl, sp_geometry.glsl and the bindings that sp_rays.glsl lists.
layout( set = 0, binding = 4 ) uniform texture2D gEmissive;
layout( set = 0, binding = 5 ) uniform texture2D gAlbedo;
layout( set = 0, binding = 6 ) uniform texture2D pyramid;	// sp_depth.comp
layout( set = 0, binding = 7 ) uniform texture2D gParams;
layout( set = 0, binding = 26 ) uniform texture2D probeAtlas;	// filtered: rgb radiance, a hit distance

const uint RAY_WORLD = 1u;
const uint RAY_MISS = 2u;
#include "sp_rays.glsl"

const float NEAR_TILES = 3.0;		// length of the short rays in probe distances: the blur between the probes reaches that far
const float NEAR_LEAST = 8.0;		// world units
const float NEAR_BRIGHTEST = 4.0;	// times the average light of the place

/*
====================
Rand
====================
*/
float Rand( ivec2 g, uint salt ) {
	return float( PcgHash( uint( g.x ) + PcgHash( uint( g.y ) + PcgHash( lc.options.y * 4u + salt ) ) ) >> 8u ) / 16777216.0;
}

/*
====================
NearLight

	P, n, w: the pixel's surface; probe: one of those blended into r, g, b, picked by its share
====================
*/
void NearLight( ivec2 at, vec3 p, vec3 n, float w, uint probe, inout vec4 r, inout vec4 g, inout vec4 b ) {
	uint frame = lc.options.y;
	if ( ( ( uint( at.x + at.y ) + frame / 4u ) & 1u ) != 0u ) {
		return;		// half of the pixels per frame, with twice the weight: the blur and the average have plenty to go by
	}
	float u1 = fract( InterleavedGradientNoise( vec2( at ), frame ) + float( frame ) * 0.7548777 );
	float u2 = fract( InterleavedGradientNoise( vec2( at ) + vec2( 37.0, 11.0 ), frame ) + float( frame ) * 0.5698403 );
	float phi = 6.28318531 * u2;
	vec3 t = normalize( abs( n.z ) < 0.9 ? cross( n, vec3( 0.0, 0.0, 1.0 ) ) : cross( n, vec3( 1.0, 0.0, 0.0 ) ) );
	vec3 dir = normalize( ( t * cos( phi ) + cross( n, t ) * sin( phi ) ) * sqrt( u1 ) + n * sqrt( 1.0 - u1 ) );
	vec3 v = normalize( lc.viewOrigin.xyz - p );
	vec3 origin = p + ( n + v ) * ( lc.shadow.x + lc.shadow.y * w );
	float reach = min( max( NEAR_TILES * float( gc.spGrid.z ) * SP_PixelSize( w ), NEAR_LEAST ), gc.spParams2.w );

	ivec2 texel = clamp( ivec2( ( OctEncode( dir ) * 0.5 + 0.5 ) * float( SP_SIDE ) ), ivec2( 0 ), ivec2( SP_SIDE - 1 ) );
	vec4 believed = texelFetch( probeAtlas, SP_Atlas( probe ) + texel, 0 );
	bool probeBlocked = believed.a > 0.0 && believed.a < reach * 0.5;

	vec4 result;
	float change, start;
	uint kind;
	if ( !ScreenRay( origin, dir, reach, result, change, start ) ) {
		if ( start > reach * 0.95 && !probeBlocked ) {
			return;		// the depth buffer has seen all of the way
		}
		result = WorldRay( origin, dir, start, probeBlocked ? gc.spParams2.w : reach, kind, change );
		if ( kind != RAY_WORLD && !probeBlocked ) {
			return;		// open
		}
	}
	// a ray that finds a small lamp, or a probe that does, would be a dot for many frames. Both sides get the same limit, so
	// what they agree on still cancels out
	vec3 most = NEAR_BRIGHTEST * 0.282095 * max( vec3( r.x, g.x, b.x ), vec3( 0.0 ) ) + 1e-4;
	vec3 more = min( result.rgb, most ) - min( believed.rgb, most );
	if ( result.a <= 0.0 || Broken( more ) ) {
		return;
	}
	// a cosine distributed ray's weight in the harmonics, as in gi_fast.comp
	vec4 basis = vec4( 0.282095, 0.488603 * dir ) * ( 2.0 * 12.5663706 / ( 1.0 + 2.0 * clamp( dot( dir, n ), 0.0, 1.0 ) ) );
	r += basis * more.r;
	g += basis * more.g;
	b += basis * more.b;
}
