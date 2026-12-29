// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the screen probe passes share (r_vkGIMode 1, the final gather in the style of
// Unreal Engine's Lumen; written from its published description, no code of it).
//
// A probe sits on a surface on screen: one per tile of spGrid.z x spGrid.z pixels, and up to 4 more in tiles whose
// surfaces the probes around them can't stand for (edges, thin things). It traces 64 rays and stores what they
// bring as an 8x8 octahedral map in world space, so probes can share rays with their neighbors and with last
// frame's probes direction by direction. Each pixel of the gather grid then blends the probes of its own surface.
//
//   sp_depth.comp      nearest depth pyramid for the screen traces
//   sp_place.comp      the probe of every tile
//   sp_adaptive.comp   the extra probes
//   sp_trace.comp      aims and traces the rays, blends in last frame's probes; sp_aim.comp, sp_world.comp and
//                      sp_blend.comp do the same in three passes (r_vkGICompact)
//   sp_filter.comp     blurs between neighboring probes (2 passes), the second one makes the SH
//   sp_integrate.comp  probes to gather pixels
//
// Units are those of gi_common.glsl. Needs lighting_common.glsl and gi_common.glsl first.

const uint SPF_HISTORY			= 1u;	// last frame's probes are usable
const uint SPF_SCREEN_TRACE		= 2u;
const uint SPF_FILTER			= 4u;
const uint SPF_IMPORTANCE		= 8u;	// aim the spare rays at the light

const int SP_SIDE				= 8;	// texels per side of a probe's map
const uint SP_TILE_EXTRA		= 4u;	// most adaptive probes per tile
const uint SP_NONE				= ~0u;

struct ScreenProbe {
	vec3	position;
	float	depth;		// view distance, 0 = no probe here
	uint	normal;		// geometric, octahedral snorm
	uint	pixel;		// x | y << 16
	float	frames;		// frames in its map
	uint	stats;		// rays that ended on screen | in the ray tracing world << 8 | nowhere << 16; average distance / 4 << 24
};

// one probe's map as two band spherical harmonics, a vec4 per color
struct ScreenProbeSH {
	vec4	r;
	vec4	g;
	vec4	b;
};

/*
====================
SP_Index
====================
*/
uint SP_Index( ivec2 tile ) {
	return uint( tile.x ) + uint( tile.y ) * gc.spGrid.x;
}

/*
====================
SP_Atlas

	top left texel of a probe's map in the atlases; adaptive probes follow in the rows below the tiles
====================
*/
ivec2 SP_Atlas( uint probe ) {
	return ivec2( probe % gc.spGrid.x, probe / gc.spGrid.x ) * SP_SIDE;
}

/*
====================
SP_Normal
====================
*/
vec3 SP_Normal( uint packed ) {
	return OctDecode( unpackSnorm2x16( packed ) );
}

/*
====================
SP_Direction

	the direction through a point of the map, and the solid angle of a texel there
====================
*/
vec3 SP_Direction( vec2 texel ) {
	return OctDecode( texel / float( SP_SIDE ) * 2.0 - 1.0 );
}

/*
====================
SP_SolidAngle
====================
*/
float SP_SolidAngle( vec2 texel ) {
	vec2 e = texel / float( SP_SIDE ) * 2.0 - 1.0;
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = clamp( -n.z, 0.0, 1.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	float r = inversesqrt( dot( n, n ) );
	return r * r * r * 4.0 / float( SP_SIDE * SP_SIDE );
}

/*
====================
SP_PixelSize

	world size of a pixel at view distance w
====================
*/
float SP_PixelSize( float w ) {
	return w * 2.0 * lc.renderSize.z * length( vec3( lc.invRows[0].x, lc.invRows[1].x, lc.invRows[2].x ) );
}

/*
====================
SP_Weight

	how well a probe stands for a surface sample: both on one plane, facing the same way
====================
*/
float SP_Weight( vec3 probePos, vec3 probeNormal, vec3 p, vec3 n, float footprint ) {
	vec3 d = probePos - p;
	float plane = max( abs( dot( d, n ) ), abs( dot( d, probeNormal ) ) );
	float facing = max( dot( probeNormal, n ), 0.0 );
	facing *= facing;
	return exp2( -6.0 * plane / footprint ) * facing * facing;
}

/*
====================
SP_Luminance
====================
*/
float SP_Luminance( vec3 c ) {
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}
