// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// How much of a lamp's light leaves towards a place: its profile, an image of LAMP_PROFILE_WIDTH x LAMP_PROFILE_HEIGHT
// texels made by renderer/LampShapes.cpp. Needs Light (lighting_common.glsl) and SampleLod (rt_shadow.glsl).
#ifndef LAMP_PROFILE_GLSL
#define LAMP_PROFILE_GLSL

const vec2 LAMP_PROFILE_SIZE = vec2( 64.0, 128.0 );

/*
====================
LampProfile

	The factor on the light of l at p, in amounts of light. 1 for a lamp without a profile, and 1 on average over the
	directions a lamp faces.
====================
*/
float LampProfile( Light l, vec3 p ) {
	if ( l.lamp.z == 0u ) {
		return 1.0;
	}
	vec3 d = normalize( p - l.origin.xyz );
	// down the image: from the direction the lamp is mounted in to straight behind it
	float vertical = acos( clamp( dot( d, l.aim.xyz ), -1.0, 1.0 ) ) * ( 1.0 / 3.14159265 );
	// across: once around that direction, from the lamp's length
	vec2 around = vec2( dot( d, l.side.xyz ), dot( d, cross( l.aim.xyz, l.side.xyz ) ) );
	float horizontal = abs( around.x ) + abs( around.y ) > 1e-6 ? fract( atan( around.y, around.x ) * ( 0.5 / 3.14159265 ) + 1.0 ) : 0.0;
	// both ends of both angles have a texel of their own
	vec2 st = ( vec2( horizontal, vertical ) * ( LAMP_PROFILE_SIZE - 1.0 ) + 0.5 ) / LAMP_PROFILE_SIZE;
	float root = SampleLod( l.lamp.y, st, 0.0 ).r;
	return mix( 1.0, root * root * l.aim.w, l.side.w );
}

/*
====================
LampProfileShown

	The same for a light color in display values, which is squared when it becomes an amount of light (ToLinear)
====================
*/
float LampProfileShown( Light l, vec3 p ) {
	float profile = LampProfile( l, p );
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? sqrt( profile ) : profile;
}

#endif
