// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// the air of a hot room shimmers: what lies behind it is read from a copy of the scene, a few pixels off, and the
// offsets rise like the air does. How much depends on how much hot air the eye looks through, so a hot room seen
// through a door shimmers and the cool corridor in front of it stays still. Pixels that look through none are left alone.
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_GOOGLE_include_directive : require
layout( set = 0, binding = 0 ) uniform texture2D sceneCopy;
layout( set = 0, binding = 1 ) uniform texture2D viewDepth;
layout( set = 0, binding = 128 ) uniform sampler linearClamp;
#define ROOM_TEMP_SAMPLER linearClamp
#include "room_temperature.glsl"
layout( push_constant ) uniform Parms {
	ivec4	viewport;		// of the scene in the window framebuffer (top down)
	ivec4	size;			// render size
	vec4	origin;			// of the view, w: time (s)
	vec4	forward;		// the view's axes, right and up scaled so that forward + right * ndc.x + up * ndc.y goes through the pixel
	vec4	right;
	vec4	up;
} parms;
layout( location = 0 ) out vec4 outColor;

const int	STEPS = 6;
const float	REACH = 1500.0;			// further air than this counts no more (world units)
const float	FULL_LENGTH = 400.0;	// this much of the hottest air gives two thirds of the shimmer
const float	WIDEST = 0.004;			// largest offset, of the view's height

/*
====================
ShimmerHash
====================
*/
float ShimmerHash( vec2 p ) {
	uvec2 q = uvec2( ivec2( p ) );
	uint h = q.x * 73856093u ^ q.y * 19349663u;
	h ^= h >> 16;
	h *= 0x7feb352du;
	h ^= h >> 15;
	h *= 0x846ca68bu;
	h ^= h >> 16;
	return float( h >> 8 ) * ( 1.0 / 16777216.0 );
}

/*
====================
ShimmerNoise

	Value noise, 0..1
====================
*/
float ShimmerNoise( vec2 p ) {
	vec2 i = floor( p ), f = p - i;
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( ShimmerHash( i ), ShimmerHash( i + vec2( 1.0, 0.0 ) ), f.x ),
		mix( ShimmerHash( i + vec2( 0.0, 1.0 ) ), ShimmerHash( i + 1.0 ), f.x ), f.y );
}

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	float depth = texelFetch( viewDepth, ivec2( f * vec2( parms.size.xy ) ), 0 ).r;
	depth = depth > 0.0 ? depth : REACH;	// the sky
	float reach = min( depth, REACH );
	vec3 ray = parms.forward.xyz + parms.right.xyz * ( f.x * 2.0 - 1.0 ) + parms.up.xyz * ( 1.0 - f.y * 2.0 );	// per unit of view distance

	// a different start per pixel hides the six steps
	float start = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );
	float hot = 0.0;
	for ( int i = 0; i < STEPS; i++ ) {
		float t = reach * ( float( i ) + start ) / float( STEPS );
		hot += clamp( ( RoomCelsius( parms.origin.xyz + ray * t ) - roomTemp.shimmer.z ) / roomTemp.shimmer.y, 0.0, 1.0 );
	}
	hot *= reach * length( ray ) / float( STEPS );
	float amount = ( 1.0 - exp( -hot / FULL_LENGTH ) ) * roomTemp.shimmer.x;
	if ( amount < 0.02 ) {
		discard;
	}

	// two sizes of rising cells, the small ones faster. Rows go down, so adding the time moves the pattern up.
	float time = parms.origin.w;
	vec2 q = vec2( f.x * float( parms.viewport.z ) / float( parms.viewport.w ), f.y );
	vec2 shift = vec2( ShimmerNoise( q * 38.0 + vec2( 0.0, time * 0.9 ) ), ShimmerNoise( q * 38.0 + vec2( 17.0, time * 0.9 ) ) ) - 0.5;
	shift += 0.5 * ( vec2( ShimmerNoise( q * 90.0 + vec2( 5.0, time * 1.7 ) ), ShimmerNoise( q * 90.0 + vec2( 31.0, time * 1.7 ) ) ) - 0.5 );
	shift *= amount * WIDEST * vec2( float( parms.viewport.w ) / float( parms.viewport.z ), 1.0 );
	vec2 shifted = clamp( f + shift, vec2( 0.0 ), vec2( 0.999 ) );
	// not from something much nearer, like the weapon: its picture would wobble out over the wall behind it
	float there = texelFetch( viewDepth, ivec2( shifted * vec2( parms.size.xy ) ), 0 ).r;
	if ( there > 0.0 && there < 0.5 * depth ) {
		discard;
	}
	vec2 at = ( vec2( parms.viewport.xy ) + shifted * vec2( parms.viewport.zw ) ) / vec2( textureSize( sceneCopy, 0 ) );
	outColor = vec4( textureLod( sampler2D( sceneCopy, linearClamp ), at, 0.0 ).rgb, 1.0 );
}
