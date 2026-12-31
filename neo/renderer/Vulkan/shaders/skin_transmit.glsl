// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// light through thin skin (r_sssTransmit). The screen space scattering of sss.comp spreads the light that fell on the
// side of the skin we see; it knows nothing of a lamp behind an ear, a hand, a nostril or a wing. Here that lamp
// shines through: a ray from just under the surface towards the lamp measures how much flesh is in the way, the
// skin profile says what is left of each colour after that much flesh (red goes furthest), and a shadow ray from
// where the light went in says whether the lamp reaches that side at all.
//
// The profile is the sum of six gaussians of vk_sss.cpp, read at the thickness instead of at a distance along the
// surface, as in Jimenez et al., "Real-Time Realistic Skin Translucency", 2010. Written from the paper; they take
// the thickness from a shadow map, the rays here need none and are exact for any lamp.
//
// A sheet without a back (a wing, a membrane drawn from both sides) has nothing behind the surface: the first ray
// gets to the lamp, and the sheet counts as SKIN_SHEET thick.
//
// Cost: pixels of skin with a lamp behind them send one ray, and a second one where the flesh is thin enough.
// Nothing for other pixels, and nothing at all with r_sssTransmit 0.
// Needs lighting_common.glsl and rt_shadow.glsl.
// Mirrors vkSkinThroughConstants_t in vk_sss.cpp. A block of its own: the lighting constants are compiled into sixty shaders.
layout( set = 0, binding = 257, std140 ) uniform SkinThroughBlock {
	vec4	parms;			// x: strength, 0 = off, y: profile millimeters per world unit, z: thickest skin that lets light through, w: farthest view distance
	vec4	profile[6];		// rgb: weight, a: 1 / ( 2 * variance ) of each gaussian of the skin profile
} skinThrough;

const float SKIN_WRAP = 0.3;		// N.L up to which a lamp counts as behind: light enters around the edge of a shape
const float SKIN_SHEET = 0.1;		// thickness of a sheet without a back, of the thickest skin that lets light through
const uint SKIN_RT_MASK_SOLID = 4u;	// VK_RT_MASK_SOLID: no particles, no glass, no decals, not the gun in view

/*
====================
SKIN_Profile

	What is left of the light after so many millimeters of skin
====================
*/
vec3 SKIN_Profile( float mm ) {
	float mm2 = mm * mm;
	vec3 left = vec3( 0.0 );
	for ( int i = 0; i < 6; i++ ) {
		left += skinThrough.profile[i].rgb * exp( -mm2 * skinThrough.profile[i].a );
	}
	return left;
}

/*
====================
SKIN_Facing

	How much of the lamp's light the far side of the skin catches, taken as facing the other way
====================
*/
float SKIN_Facing( float nl ) {
	return clamp( SKIN_WRAP - nl, 0.0, 1.0 );
}

/*
====================
SKIN_Fade

	To nothing over the last quarter of the view distance, so it doesn't switch on as a monster walks up
====================
*/
float SKIN_Fade( float viewDistance ) {
	return clamp( 4.0 - 4.0 * viewDistance / skinThrough.parms.w, 0.0, 1.0 );
}

/*
====================
SKIN_LampCounts

	Lamps without shadows shine through walls as well, which would make skin glow in front of any wall with a lamp
	behind it. The player's own lamp sits inside his body.
====================
*/
bool SKIN_LampCounts( Light l, vec3 p ) {
	if ( ( lc.options.x & LIGHTING_SHADOWS ) == 0u || !CastsShadows( l ) ) {
		return false;
	}
	return ( l.flags & LIGHT_HELD ) == 0u || distance( p, lc.viewOrigin.xyz ) >= lc.penumbra.z;
}

/*
====================
SKIN_Transmit

	The share of the lamp's light that comes out at p, per colour
	inset: how far under the surface the ray starts; width: of this material, a scale of the thickness
====================
*/
vec3 SKIN_Transmit( Light l, vec3 p, vec3 n, float inset, float width ) {
	width = max( width, 0.01 );
	vec3 origin = p - n * inset;
	vec3 lamp = ShadowRayEnd( l, origin, l.origin.xyz );
	vec3 way = lamp - origin;
	float reach = length( way );
	if ( reach <= 2.0 * inset ) {
		return vec3( 0.0 );
	}
	way /= reach;
	float thickest = skinThrough.parms.z * width;
	uint casters = ShadowMaskOfLight( l.flags );
	// the nearest surface on the way: where the light went in
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, gl_RayFlagsNoneEXT, SKIN_RT_MASK_SOLID | casters, origin, 0.0, way, reach - 1e-2 );
	while ( rayQueryProceedEXT( q ) ) {
		if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
			rayQueryConfirmIntersectionEXT( q );
		}
	}
	float thickness = SKIN_SHEET * thickest;
	if ( rayQueryGetIntersectionTypeEXT( q, true ) != gl_RayQueryCommittedIntersectionNoneEXT ) {
		float t = rayQueryGetIntersectionTEXT( q, true );
		if ( t + inset > thickest ) {
			return vec3( 0.0 );
		}
		thickness = t + inset;
		if ( TraceShadowMask( origin + way * ( t + inset ), lamp, casters ) <= 0.0 ) {
			return vec3( 0.0 );
		}
	}
	return SKIN_Profile( thickness * skinThrough.parms.y / width );
}
