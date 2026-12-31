// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// The colour of strand hair (renderer/StrandHair.h). Hair has no paint on it: it is a clear tube with two pigments inside,
// a brown-black one and a red-yellow one, and what the eye calls its colour is what is left of the light after it went
// through many such tubes. So a material doesn't give a colour but says how much pigment there is and how red it is,
// which gives every natural colour from white over blond, red and brown to black and no unnatural one. Dye is a tint on
// top, as a colour or painted on the scalp. Roots and tips can have more or less pigment than the middle, every strand is
// a little different from the next, and a share of them can be grey.
//
// Material keywords (Material.cpp): hairMelanin, hairTint, hairVariation, hairGrey, hairRootTip; the diffusemap is the tint
// painted on the scalp. hair_strands.glsl turns the colour back into what a single strand swallows.
//
// How pigment becomes colour: d'Eon et al., "An Energy-Conserving Hair Reflectance Model" (2011) for the two pigments, and
// Chiang et al., "A Practical and Controllable Hair and Fur Model for Production Path Tracing" (2016) for the colour that a
// head of hair of a given roughness shows. The amounts are those of Blender's Principled Hair shader, so a look set up there
// comes out close to it here (tools/models/hair/blender_strands.py reads them; dye is a tint here, more pigment there).
// Written from the formulas.

// How deep a strand lies in the hair goes through the G-buffer as occlusion, which also keeps the light without a direction
// out of the depth of the hair. A strand on the skin gets this much less of it:
const float HAIRCOLOR_DEPTH_SHADE = 0.75;

/*
====================
HAIRCOLOR_DepthToOcclusion
====================
*/
float HAIRCOLOR_DepthToOcclusion( float depth ) {
	return 1.0 - HAIRCOLOR_DEPTH_SHADE * clamp( depth, 0.0, 1.0 );
}

/*
====================
HAIRCOLOR_OcclusionToDepth
====================
*/
float HAIRCOLOR_OcclusionToDepth( float occlusion ) {
	return clamp( ( 1.0 - occlusion ) / HAIRCOLOR_DEPTH_SHADE, 0.0, 1.0 );
}

/*
====================
HAIRCOLOR_Absorption

	What a strand swallows of red, green and blue per width of itself. melanin: 0 white .. 1 black, redness: the share
	of the red-yellow pigment
====================
*/
vec3 HAIRCOLOR_Absorption( float melanin, float redness ) {
	// evenly spaced amounts would all be black but the first few: this spreads the colours over the slider
	float amount = -log( max( 1.0 - melanin, 1e-4 ) );
	return amount * ( 1.0 - redness ) * vec3( 0.506, 0.841, 1.653 ) + amount * redness * vec3( 0.343, 0.733, 1.924 );
}

/*
====================
HAIRCOLOR_Spread

	How much more light rough hair swallows before it comes back out (Chiang et al., equation 9). around: roughness
	around the strand
====================
*/
float HAIRCOLOR_Spread( float around ) {
	float a2 = around * around;
	return 5.969 - 0.215 * around + 2.532 * a2 - 10.73 * a2 * around + 5.574 * a2 * a2 + 0.245 * a2 * a2 * around;
}

/*
====================
HAIRCOLOR_FromAbsorption

	The colour a head of such hair shows
====================
*/
vec3 HAIRCOLOR_FromAbsorption( vec3 absorption, float around ) {
	return exp( -sqrt( max( absorption, vec3( 0.0 ) ) ) * HAIRCOLOR_Spread( around ) );
}

/*
====================
HAIRCOLOR_ToAbsorption

	The other way, for the light
====================
*/
vec3 HAIRCOLOR_ToAbsorption( vec3 color, float around ) {
	vec3 root = log( clamp( color, vec3( 1e-4 ), vec3( 0.999 ) ) ) / HAIRCOLOR_Spread( around );
	return root * root;
}

/*
====================
HAIRCOLOR_Strand

	The colour of one strand at one place, in amounts of light.
	pigment:	melanin, redness, how much strands differ, share of grey strands
	ends:		melanin at the root and at the tip, as a share of the middle's
	along:		0 at the root, 1 at the tip. number: 0..1, the strand's own
====================
*/
vec3 HAIRCOLOR_Strand( vec4 pigment, vec2 ends, vec3 tint, float around, float along, float number ) {
	// a second number that has nothing to do with the first, which also twists the strand
	float other = fract( number * 61.37 + 0.413 );
	float melanin = pigment.x;
	// the roots grow out in the hair's own colour, the tips are bleached by the sun: each takes a third of the length
	melanin *= mix( ends.x, 1.0, smoothstep( 0.0, 0.33, along ) ) * mix( 1.0, ends.y, smoothstep( 0.67, 1.0, along ) );
	melanin *= 1.0 + pigment.z * ( other * 2.0 - 1.0 );
	float redness = clamp( pigment.y * ( 1.0 + pigment.z * ( number * 2.0 - 1.0 ) ), 0.0, 1.0 );
	// a grey hair has lost nearly all of its pigment, and dye doesn't change which hairs those are
	if ( number < pigment.w ) {
		melanin *= 0.04;
	}
	return HAIRCOLOR_FromAbsorption( HAIRCOLOR_Absorption( clamp( melanin, 0.0, 0.9999 ), redness ), around ) * tint;
}
