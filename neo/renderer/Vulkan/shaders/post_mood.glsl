// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the colour mood of a level (renderer/LevelMood.h) and the local exposure, for the tone map.
// Include after post_common.glsl.

/*
====================
ApplyColourMood

	Display values in and out. The shadows, the middle tones and the highlights each get the level's tint
	for them; the tints have the brightness of white, and black times a tint is black, so nothing gets
	brighter or darker. Strong reds keep their colour when a mood is pale: the blood.
====================
*/
vec3 ApplyColourMood( vec3 c ) {
	float l = Luminance( c );
	float low = 1.0 - smoothstep( 0.08, 0.4, l );
	float high = smoothstep( 0.45, 0.9, l );
	c *= pc.mood.rgb * low + pc.moodMids.rgb * ( 1.0 - low - high ) + pc.moodHighs.rgb * high;

	float red = clamp( ( c.r - max( c.g, c.b ) * 1.6 ) * 4.0, 0.0, 1.0 );
	float saturation = mix( pc.moodMids.w, max( pc.moodMids.w, 1.0 ), red );
	return clamp( mix( vec3( Luminance( c ) ), c, saturation ), 0.0, 1.0 );
}

/*
====================
LocalExposure

	The factor for a pixel of the exposed image; never above 1. base is the blurred log2 brightness around
	the pixel (post_local_down / blur), exposed too. Where the surroundings are brighter than the pivot they
	are brought down, more the brighter they are, and never past range stops above the pivot: a lamp and the
	wall under it move below the white of the tone map and show what is in them. The pixel keeps its own
	contrast against its surroundings. Below the pivot the factor is exactly 1: the dark stays as dark.

	The base may not differ from the pixel by more than the edge: a dark pixel beside a lamp isn't darkened
	by it (no dark seam around lamps), and a small lamp in the dark is still brought down.
====================
*/
float LocalExposure( vec3 exposed, float base ) {
	float own = log2( max( Luminance( exposed ), 1e-4 ) );
	float stops = clamp( base, own - pc.localExposure.w, own + pc.localExposure.w ) - pc.localExposure.y;
	if ( stops <= 0.0 ) {
		return 1.0;
	}
	float kept = pc.localExposure.z * ( 1.0 - exp( -stops / pc.localExposure.z ) );
	return exp2( ( kept - stops ) * pc.localExposure.x );
}
