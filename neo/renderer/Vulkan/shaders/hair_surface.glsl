// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// direct light on hair (SHADING_HAIR). A strand is a thin, clear, coloured tube, so it doesn't shine around a normal but along
// a ring around its direction, in three ways:
//		R		reflected at its surface: the white highlight
//		TT		straight through it: hair glows when the lamp is behind it
//		TRT		in, off the far wall and out again: a second highlight in the colour of the hair, nearer to the tip
// The scales of a strand point to its tip and tilt the surface, which moves the first highlight towards the root and the
// second one away from it. What bounces between many strands before it comes back is lit like a soft surface.
//
// Marschner et al., "Light Scattering from Human Hair Fibers", 2003, with the fits for games of Karis, "Physically Based Hair
// Shading in Unreal", 2016 (SIGGRAPH course notes). Written from the formulas in those papers.
// Needs pbr_brdf.glsl.
const float HAIR_F0 = 0.0465;			// refraction 1.55
const float HAIR_TILT = 0.035;			// of the scales, radians
const float HAIR_CROSSING = 0.7;		// a real lock has strands that cross and lie in the shade of others, one direction is too clean a mirror
const float HAIR_BEHIND = -0.35;		// N.L of a lamp that is hidden by the head
const float HAIR_THICKNESS = 0.3;		// units of hair above a point that don't shade it

/*
====================
HAIR_Fresnel
====================
*/
float HAIR_Fresnel( float cosTheta ) {
	float f = clamp( 1.0 - cosTheta, 0.0, 1.0 );
	float f2 = f * f;
	return HAIR_F0 + ( 1.0 - HAIR_F0 ) * f2 * f2 * f;
}

/*
====================
HAIR_Along

	How much light arrives at this angle along the strand
====================
*/
float HAIR_Along( float width, float theta ) {
	return exp( -0.5 * theta * theta / ( width * width ) ) / ( 2.5066283 * width );
}

/*
====================
HAIR_DirectLight

	strand: from root to tip; which: 0..1, a number of the strand's own that keeps the highlights from being one smooth band
====================
*/
vec3 HAIR_DirectLight( vec3 strand, vec3 n, vec3 l, vec3 v, vec3 albedo, float roughness, float which, float specularScale ) {
	// the head is right below: no lamp shines through that, and a shadow ray from the hair can start inside of it
	float open = smoothstep( HAIR_BEHIND, 0.2, dot( n, l ) );
	float sinL = clamp( dot( strand, l ), -1.0, 1.0 );
	float sinV = clamp( dot( strand, v ), -1.0, 1.0 );
	float cosD = cos( 0.5 * abs( asin( sinV ) - asin( sinL ) ) );
	vec3 lp = l - sinL * strand;
	vec3 vp = v - sinV * strand;
	float cosPhi = dot( lp, vp ) / sqrt( dot( lp, lp ) * dot( vp, vp ) + 1e-4 );
	float cosHalfPhi = sqrt( clamp( 0.5 + 0.5 * cosPhi, 0.0, 1.0 ) );
	float theta = sinL + sinV + ( which - 0.5 ) * 0.4;
	float width = max( roughness * roughness, 0.06 );
	float bent = 1.0 / ( 1.19 / cosD + 0.36 * cosD );		// 1 / refraction, as seen across the strand
	vec3 color = max( albedo, vec3( 1e-4 ) );

	float r = HAIR_Along( width, theta + 2.0 * HAIR_TILT ) * 0.25 * cosHalfPhi * HAIR_Fresnel( sqrt( clamp( 0.5 + 0.5 * dot( v, l ), 0.0, 1.0 ) ) );

	float h = cosHalfPhi * ( 1.0 + bent * ( 0.6 - 0.8 * cosPhi ) );
	float through = 1.0 - HAIR_Fresnel( cosD * sqrt( clamp( 1.0 - h * h, 0.0, 1.0 ) ) );
	vec3 tt = pow( color, vec3( 0.5 * sqrt( max( 1.0 - h * h * bent * bent, 0.0 ) ) / cosD ) )
		* ( HAIR_Along( 0.5 * width + 0.02, theta - HAIR_TILT ) * through * through * exp( -3.65 * cosPhi - 3.98 ) );

	float f = HAIR_Fresnel( cosD * 0.5 );
	vec3 trt = pow( color, vec3( 0.8 / cosD ) )
		* ( HAIR_Along( 2.0 * width, theta - 4.0 * HAIR_TILT ) * ( 1.0 - f ) * ( 1.0 - f ) * f * exp( 17.0 * cosPhi - 16.78 ) );

	// a bundle of strands seen from v, bent towards the shape of the head, which is what the eye reads
	vec3 bundle = normalize( mix( normalize( v - strand * sinV + n * 1e-3 ), n, 0.6 ) );
	float soft = clamp( ( dot( bundle, l ) + 0.35 ) / 1.35, 0.0, 1.0 );

	return ( color * soft + ( r + tt + trt ) * ( PBR_PI * HAIR_CROSSING * specularScale ) ) * open;
}

// single strands (renderer/StrandHair.h) have their colour and their light in files of their own
#include "hair_color.glsl"
#include "hair_strands.glsl"

/*
====================
HAIR_IsStrands

	around: the G-buffer's metalness of a SHADING_HAIR pixel, which single strands use for their roughness around the strand
====================
*/
bool HAIR_IsStrands( float around ) {
	return around > 0.0;
}
