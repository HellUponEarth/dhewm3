// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Direct light on strand hair (renderer/StrandHair.h), where every hair is drawn by itself. After Tafuri, "Strand-based Hair
// Rendering in Frostbite", SIGGRAPH 2019 (Advances in Real-Time Rendering in Games), written from its formulas.
//
// One strand (single scattering), the three ways of hair_surface.glsl, each a lobe along the strand times one around it:
//		R		off the surface. Around: a quarter of the cosine of half the angle, times Fresnel with the real directions
//		TT		through the strand. How much: the path through its middle. Around: a Gaussian from a table (STRAND_TT)
//		TRT		in, off the far wall, out. How much: the path Karis found to stand for all. Around: his lobe, which a rough
//				strand flattens
// Light that runs along a strand meets its wall flatter and goes a longer way through it: the refraction and the pigment
// are changed for that as d'Eon et al. showed ("An Energy-Conserving Hair Reflectance Model", 2011).
//
// Many strands (multiple scattering): blond hair is bright because light goes through one strand after the other and
// comes back out. This is the dual scattering of Zinke et al., "Dual Scattering Approximation for Fast Multiple Scattering
// in Hair" (2008): light that reaches a strand through n others is dimmer by what each lets through and comes from a
// wider cone, and around the strand the hair behind it throws light back. Frostbite counts the n strands with deep opacity
// maps. The shadows of this renderer are rays, which answer lit or dark and not how much hair, so n is the lesser way of
// the talk: how deep the strand was combed into the hair, how steeply the light falls on the head there, times a constant
// density. The rays still say whether the head or anything else is in the way.
//
// Needs hair_color.glsl and pbr_brdf.glsl (PBR_PI).
const float STRAND_ETA = 1.55;				// refraction of hair
const float STRAND_F0 = 0.0465;
const float STRAND_TILT = -0.052;			// of the scales, radians: 3 degrees towards the root
// Layers of strands over a strand whose depth is 1 (tools/models/hair/strand_file.py measures it on the strands of the
// file). A real head has more layers than a game's, but the light gets through the same gaps between the strands that the
// eye sees them through: counted like a real head, everything under the outermost strands was black.
const float STRAND_DENSITY = 4.0;
const float STRAND_FORWARD = 0.7;			// Zinke's d_f and d_b: how much of the hair lies in the way of the light at all
const float STRAND_BACK = 0.7;
const uint STRAND_TT_SIZE = 8u;

// made by tools/models/hair/tt_lut.py: ( peak, sharpness ), across: roughness 0.05..1.00, down: cosine 0.05..1.00
const vec2 STRAND_TT[64] = vec2[](
	vec2( 0.2610, 0.1926 ), vec2( 0.2606, 0.1919 ), vec2( 0.2589, 0.1886 ), vec2( 0.2546, 0.1801 ), vec2( 0.2460, 0.1636 ), vec2( 0.2327, 0.1382 ), vec2( 0.2082, 0.0920 ), vec2( 0.1624, 0.0062 ),
	vec2( 0.2958, 0.2624 ), vec2( 0.2952, 0.2612 ), vec2( 0.2924, 0.2556 ), vec2( 0.2856, 0.2415 ), vec2( 0.2727, 0.2157 ), vec2( 0.2538, 0.1786 ), vec2( 0.2208, 0.1157 ), vec2( 0.1631, 0.0076 ),
	vec2( 0.3386, 0.3544 ), vec2( 0.3376, 0.3521 ), vec2( 0.3331, 0.3420 ), vec2( 0.3221, 0.3180 ), vec2( 0.3028, 0.2771 ), vec2( 0.2764, 0.2231 ), vec2( 0.2333, 0.1394 ), vec2( 0.1637, 0.0087 ),
	vec2( 0.3906, 0.4772 ), vec2( 0.3888, 0.4727 ), vec2( 0.3812, 0.4541 ), vec2( 0.3639, 0.4124 ), vec2( 0.3356, 0.3476 ), vec2( 0.2996, 0.2704 ), vec2( 0.2452, 0.1621 ), vec2( 0.1642, 0.0097 ),
	vec2( 0.4524, 0.6425 ), vec2( 0.4493, 0.6338 ), vec2( 0.4369, 0.5989 ), vec2( 0.4100, 0.5269 ), vec2( 0.3698, 0.4265 ), vec2( 0.3225, 0.3190 ), vec2( 0.2561, 0.1831 ), vec2( 0.1646, 0.0105 ),
	vec2( 0.5248, 0.8652 ), vec2( 0.5197, 0.8483 ), vec2( 0.4996, 0.7839 ), vec2( 0.4594, 0.6626 ), vec2( 0.4042, 0.5119 ), vec2( 0.3443, 0.3670 ), vec2( 0.2657, 0.2019 ), vec2( 0.1650, 0.0111 ),
	vec2( 0.6084, 1.1628 ), vec2( 0.5999, 1.1305 ), vec2( 0.5683, 1.0148 ), vec2( 0.5104, 0.8184 ), vec2( 0.4376, 0.6010 ), vec2( 0.3641, 0.4130 ), vec2( 0.2739, 0.2181 ), vec2( 0.1652, 0.0116 ),
	vec2( 0.7035, 1.5547 ), vec2( 0.6897, 1.4946 ), vec2( 0.6420, 1.2947 ), vec2( 0.5616, 0.9910 ), vec2( 0.4690, 0.6908 ), vec2( 0.3818, 0.4555 ), vec2( 0.2808, 0.2319 ), vec2( 0.1654, 0.0120 )
);

/*
====================
STRAND_Gauss

	A lobe of the given width that holds all its light
====================
*/
float STRAND_Gauss( float width, float x ) {
	return exp( -0.5 * x * x / ( width * width ) ) / ( 2.5066283 * width );
}

/*
====================
STRAND_Along

	The lobe along the strand: how much light arrives at the half angle x between lamp and viewer, if the lobe is this
	wide. Marschner's lobes hold their light over the half angle, which is twice as much as there is, since the lamp's
	angle changes twice as fast (d'Eon et al.): this one is as high and half as wide.
====================
*/
float STRAND_Along( float width, float x ) {
	return STRAND_Gauss( width, 2.0 * x );
}

/*
====================
STRAND_Fresnel
====================
*/
float STRAND_Fresnel( float cosTheta ) {
	float f = clamp( 1.0 - cosTheta, 0.0, 1.0 );
	float f2 = f * f;
	return STRAND_F0 + ( 1.0 - STRAND_F0 ) * f2 * f2 * f;
}

/*
====================
STRAND_Through

	What is left of the light on path p (1 = TT, 2 = TRT) that enters the strand at h of its half width, -1..1.
	cosD: of half the angle between light and viewer along the strand
====================
*/
vec3 STRAND_Through( int p, float h, float cosD, vec3 absorption ) {
	float sinD2 = 1.0 - cosD * cosD;
	// as seen across the strand it bends light more, the flatter the light runs along it
	float eta = sqrt( STRAND_ETA * STRAND_ETA - sinD2 ) / max( cosD, 1e-3 );
	float sinInside = h / eta;
	float cosInside = sqrt( max( 1.0 - sinInside * sinInside, 0.0 ) );
	// and the way through it gets longer
	float cosAlong = sqrt( max( 1.0 - sinD2 / ( STRAND_ETA * STRAND_ETA ), 1e-4 ) );
	vec3 once = exp( -absorption * ( 2.0 * cosInside / cosAlong ) );
	float f = STRAND_Fresnel( cosD * sqrt( max( 1.0 - h * h, 0.0 ) ) );
	float in_out = ( 1.0 - f ) * ( 1.0 - f );
	return p == 1 ? once * in_out : once * once * ( in_out * f );
}

/*
====================
STRAND_TTLobe

	Around the strand: how much of the light that went through leaves at the angle with this cosine to where it came from
====================
*/
float STRAND_TTLobe( float around, float cosD, float cosPhi ) {
	vec2 at = clamp( ( vec2( around, cosD ) - 0.05 ) / 0.95, 0.0, 1.0 ) * float( STRAND_TT_SIZE - 1u );
	uvec2 cell = min( uvec2( at ), uvec2( STRAND_TT_SIZE - 2u ) );
	vec2 f = at - vec2( cell );
	uint i = cell.y * STRAND_TT_SIZE + cell.x;
	vec2 fit = mix( mix( STRAND_TT[i], STRAND_TT[i + 1u], f.x ), mix( STRAND_TT[i + STRAND_TT_SIZE], STRAND_TT[i + STRAND_TT_SIZE + 1u], f.x ), f.y );
	float off = 3.14159265 - acos( clamp( cosPhi, -1.0, 1.0 ) );	// from straight through
	return fit.x * exp( -fit.y * off * off );
}

/*
====================
STRAND_Between

	How many strands the light of a lamp meets on its way to this one.
	depth: how deep the strand lies in the hair, 0 = outermost, 1 = on the skin. nl: how the light falls on the head here
====================
*/
float STRAND_Between( float depth, float nl ) {
	// what lies above the strand, more of it the flatter the light comes in, and for a lamp behind the head the hair
	// on the far side of this lock as well
	float way = depth / max( abs( nl ), 0.4 ) + 2.0 * ( 1.0 - smoothstep( -0.6, 0.0, nl ) );
	return STRAND_DENSITY * way;
}

/*
====================
STRAND_DirectLight

	strand:		from root to tip
	n:			away from the middle of the head
	color:		of the hair, in amounts of light (hair_color.glsl)
	along:		roughness along the strand, around: around it
	which:		0..1, the strand's own number
	depth:		see STRAND_Between
	Returns the share of the lamp's light that goes to the viewer, in the measure of the other shading models here (a white
	wall that faces the lamp returns 1).
====================
*/
vec3 STRAND_DirectLight( vec3 strand, vec3 n, vec3 l, vec3 v, vec3 color, float along, float around, float which, float depth, float specularScale ) {
	along = clamp( along, 0.08, 1.0 );
	around = clamp( around, 0.05, 1.0 );
	vec3 absorption = HAIRCOLOR_ToAbsorption( color, around );

	float sinL = clamp( dot( strand, l ), -1.0, 1.0 );
	float sinV = clamp( dot( strand, v ), -1.0, 1.0 );
	float thetaL = asin( sinL ), thetaV = asin( sinV );
	float thetaH = 0.5 * ( thetaL + thetaV );
	float cosD = cos( 0.5 * ( thetaV - thetaL ) );
	float cosL = sqrt( max( 1.0 - sinL * sinL, 0.0 ) );
	vec3 lp = l - sinL * strand;
	vec3 vp = v - sinV * strand;
	float cosPhi = dot( lp, vp ) / sqrt( dot( lp, lp ) * dot( vp, vp ) + 1e-6 );
	float cosHalfPhi = sqrt( clamp( 0.5 + 0.5 * cosPhi, 0.0, 1.0 ) );
	// the scales of no two hairs lie quite alike, which breaks the highlight up into strands
	float tilt = STRAND_TILT * ( 0.6 + 0.8 * which );

	// what gets past the surface and through the pigment, by path
	float aR = STRAND_Fresnel( sqrt( clamp( 0.5 + 0.5 * dot( l, v ), 0.0, 1.0 ) ) );
	vec3 aTT = STRAND_Through( 1, 0.0, cosD, absorption );
	vec3 aTRT = STRAND_Through( 2, 0.8660254, cosD, absorption );

	// one strand
	float sharp = clamp( 1.5 * ( 1.0 - around ), 0.0, 1.0 );
	vec3 single = vec3( STRAND_Along( along, thetaH - tilt ) * 0.25 * cosHalfPhi * aR * specularScale )
		+ aTT * ( STRAND_Along( 0.5 * along, thetaH + 0.5 * tilt ) * STRAND_TTLobe( around, cosD, cosPhi ) )
		+ aTRT * ( STRAND_Along( 2.0 * along, thetaH + 1.5 * tilt ) * sharp * exp( sharp * ( 17.0 * cosPhi - 16.78 ) ) * specularScale );

	// the hair around it. What a strand sends on and what it throws back, for light at the lamp's angle:
	float cosLamp = max( cosL, 0.1 );
	vec3 forward = STRAND_Through( 1, 0.0, cosLamp, absorption );
	forward = min( forward, vec3( 0.95 ) );
	// no strand gives back more than it didn't send on
	vec3 back = min( vec3( STRAND_Fresnel( cosLamp * 0.7 ) ) + STRAND_Through( 2, 0.8660254, cosLamp, absorption ), 1.0 - forward );
	// Zinke's widths are over the half angle
	float widthForward = 0.25 * along, widthBack = 0.75 * along;

	float between = STRAND_Between( depth, dot( n, l ) );
	float direct = exp( -STRAND_FORWARD * between );		// the share of this pixel's hairs that the lamp sees
	vec3 arrives = STRAND_FORWARD * pow( forward, vec3( max( between, 1.0 ) ) );
	float spread2 = widthForward * widthForward * max( between, 1.0 );

	// thrown back by the hair behind the strand (Zinke et al., equations 14 to 16)
	vec3 f2 = forward * forward, b2 = back * back;
	vec3 room = max( 1.0 - f2, vec3( 0.05 ) );
	vec3 backAmount = back * f2 / room + back * b2 * f2 / ( room * room * room );
	// very fair hair sends light back and forth so often that the sum runs away: no highlight is farther off than this
	vec3 backShift = clamp( tilt * ( 1.0 - 2.0 * b2 / ( room * room ) ) - 0.5 * tilt * ( 2.0 * room * room + 4.0 * f2 * b2 ) / ( room * room * room ),
		vec3( -0.3 ), vec3( 0.3 ) );
	vec3 backWidth2 = ( 1.0 + 0.7 * f2 ) * ( back * sqrt( 2.0 * widthForward * widthForward + widthBack * widthBack )
		+ back * b2 * sqrt( 2.0 * widthForward * widthForward + 3.0 * widthBack * widthBack ) )
		/ ( back + back * b2 * ( 2.0 * widthForward + 3.0 * widthBack ) );
	backWidth2 = min( backWidth2 * backWidth2, vec3( 1.5 ) );
	vec3 thrownDirect, thrownSpread;
	for ( int c = 0; c < 3; c++ ) {
		thrownDirect[c] = 2.0 * backAmount[c] * STRAND_Gauss( sqrt( backWidth2[c] ), thetaH - backShift[c] ) / PBR_PI;
		thrownSpread[c] = 2.0 * backAmount[c] * STRAND_Gauss( sqrt( backWidth2[c] + spread2 ), thetaH - backShift[c] ) / PBR_PI;
	}
	// One strand again, for light that comes from a cone as wide as the hair before it made it. Around the strand it is
	// then the same over each half: reflected light on the lamp's side, light that went through on the other.
	float lampSide = smoothstep( -0.3, 0.3, cosPhi );
	vec3 wide = ( ( vec3( STRAND_Along( sqrt( along * along + 4.0 * spread2 ), thetaH - tilt ) * aR )
		+ aTRT * STRAND_Along( sqrt( 4.0 * along * along + 4.0 * spread2 ), thetaH + 1.5 * tilt ) ) * ( specularScale * lampSide )
		+ aTT * ( STRAND_Along( sqrt( 0.25 * along * along + 4.0 * spread2 ), thetaH + 0.5 * tilt ) * ( 1.0 - lampSide ) ) ) / PBR_PI;
	// the hair behind the strand throws its light back towards the lamp, not on past the strand
	float backSide = cosHalfPhi * cosHalfPhi;

	vec3 lit = direct * ( single + ( STRAND_BACK * backSide ) * thrownDirect )
		+ ( 1.0 - direct ) * arrives * ( wide + ( STRAND_BACK * backSide ) * thrownSpread );
	// per cosine squared of the half angle, as Marschner's model has it, and the lamp shines flat along the strand.
	// Times pi: the lights of this renderer are measured so that a wall returns 1, not 1 / pi.
	return max( lit, vec3( 0.0 ) ) * ( PBR_PI * cosL / max( cosD * cosD, 0.15 ) );
}
