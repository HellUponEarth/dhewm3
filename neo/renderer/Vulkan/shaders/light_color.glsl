// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LIGHT_COLOR_GLSL
#define LIGHT_COLOR_GLSL
// The color of a Doom 3 light at a world position. Needs lighting_common.glsl (Light) and rt_shadow.glsl (SampleLod);
// it declares no buffer, so shaders with their own light list can include it.

#include "lamp_profile.glsl"

/*
====================
LightColorAt

	The light's color at p from its projection and falloff images, 0 outside its volume
	in display values, for the fog and the particles; the sums of light are linear
====================
*/
vec3 LightColorAt( Light l, vec3 p ) {
	vec4 p4 = vec4( p, 1.0 );
	if ( !LightContains( l, p4 ) ) {
		return vec3( 0.0 );
	}
	float q = dot( l.projectQ, p4 );
	vec2 st = vec2( dot( l.projectS, p4 ), dot( l.projectT, p4 ) ) / q;
	return SampleLod( l.projectionTexture, st, 0.0 ).rgb * SampleLod( l.falloffTexture, vec2( dot( l.falloff, p4 ), 0.5 ), 0.0 ).rgb * l.color.rgb
		* LampProfileShown( l, p );
}

#endif
