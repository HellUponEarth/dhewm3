// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Glowing surfaces as lights (r_vkGlowLights, vk_glow.cpp): what the passes that list them and the ones that light with them
// share. Every triangle with a glow stage is an area light. glow_build.comp writes them down, glow_sum.comp adds up their
// light, glow_cells.comp draws a few for every cell of the world around the eye (the idea of ReGIR, Boksansky, Jukarainen and
// Wyman 2021), and a surface picks from its cell: that finds the small sign next to it among thousands of triangles.
//
// Needs lighting_common.glsl and gi_common.glsl, samplers and textures2D, and rt_shadow.glsl first.

// mirrors vkGlowConstants_t in vk_glow.cpp
struct GlowConstants {
	vec4	cells;			// xyz: low corner of the cells, w: their size
	uvec4	cellCount;		// xyz, w: triangles drawn for each
	uvec4	counts;			// places in the list, surfaces, lamps, frame
	vec4	light;			// x: strength, y: no lamp nearer than this leaves a triangle all of it, z: most light of one sample, w: most history
	uvec4	samples;		// x: triangles a pixel looks at, y: neighbors it asks, z: GLOW_* flags, w: unused
	vec4	own;			// x: strength of a screen whose lamp is out, over that of other screens, yzw: unused
};

struct GlowTriangle {
	vec3	p;				// its first corner, in the world
	float	weight;			// area times the brightness of its picture, 0: an empty place
	vec3	e1;				// to the second and the third corner; the front is cross( e2, e1 )
	uint	picture;
	vec3	e2;
	uint	color;			// of the glow stage, rgb in display values (GlowPackColor)
	uvec3	st;				// half floats
	uint	scaleAge;		// half floats: strength, negative when it glows to both sides; frames since it came on
};

const uint GLOW_HISTORY		= 1u;	// last frame's choices are valid

const uint GLOW_BLOCK		= 64u;		// triangles per block of the sums
const uint GLOW_MAX_BLOCKS	= 1024u;	// VK_GLOW_MAX_TRIANGLES / GLOW_BLOCK
const float GLOW_SOFT		= 16.0;		// squared units added to a distance: a surface that touches a panel isn't lit without limit

layout( set = 0, binding = 260, std140 ) uniform GlowBlock { GlowConstants glow; };

#ifndef GLOW_BUILD
layout( std430, set = 0, binding = 42 ) readonly buffer GlowTriangles { GlowTriangle glowTriangles[]; };
#endif
#ifndef GLOW_LIST_ONLY
layout( std430, set = 0, binding = 43 ) readonly buffer GlowSlots { uvec2 glowSlots[]; };	// triangle + 1, what one draw of it stands for
#endif

/*
====================
GlowRand
====================
*/
float GlowRand( inout uint state ) {
	state = state * 747796405u + 2891336453u;
	uint word = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return float( ( ( word >> 22u ) ^ word ) >> 8u ) * ( 1.0 / 16777216.0 );
}

/*
====================
GlowPackColor

	A shared scale in the top byte: stages can be brighter than white
====================
*/
uint GlowPackColor( vec3 c ) {
	float most = clamp( ceil( max( c.r, max( c.g, c.b ) ) * 16.0 ), 1.0, 255.0 );
	return packUnorm4x8( vec4( c * 16.0 / most, most / 255.0 ) );
}

/*
====================
GlowUnpackColor
====================
*/
vec3 GlowUnpackColor( uint c ) {
	vec4 v = unpackUnorm4x8( c );
	return v.rgb * ( v.a * 255.0 / 16.0 );
}

/*
====================
GlowPicture

	The glow of a picture at a place, linear. lod < 0: the level with about 64 texels across, which any sample can afford
====================
*/
vec3 GlowPicture( uint picture, uint color, vec2 st, float lod ) {
	if ( lod < 0.0 ) {
		ivec2 size = textureSize( textures2D[nonuniformEXT( picture & 0xffffffu )], 0 );
		lod = max( log2( float( max( size.x, size.y ) ) ) - 6.0, 0.0 );
	}
	return ToLinear( SampleLod( picture, st, lod ).rgb * GlowUnpackColor( color ) );
}

#ifndef GLOW_LIST_ONLY
// a point of a glowing triangle, seen from a surface
struct GlowSample {
	vec3	light;		// what it adds to the surface per square unit of the glow, over the diffuse albedo, without shadow
	vec3	point;		// where the shadow ray ends
	float	area;		// of the triangle
	float	age;
};

/*
====================
GlowLightAt

	false when the point sends nothing to the surface
====================
*/
bool GlowLightAt( uint index, vec2 bary, vec3 p, vec3 n, out GlowSample s ) {
	s.light = vec3( 0.0 );
	s.point = vec3( 0.0 );
	s.area = 0.0;
	s.age = 0.0;
	if ( index >= glow.counts.x ) {
		return false;
	}
	GlowTriangle t = glowTriangles[index];
	if ( t.weight <= 0.0 ) {
		return false;
	}
	vec3 normal = cross( t.e2, t.e1 );
	float len = length( normal );
	normal /= max( len, 1e-9 );
	s.area = 0.5 * len;
	s.point = t.p + t.e1 * bary.x + t.e2 * bary.y;
	vec3 to = s.point - p;
	float d2 = max( dot( to, to ), 1e-4 );
	vec3 dir = to / sqrt( d2 );
	vec2 scaleAge = unpackHalf2x16( t.scaleAge );
	if ( scaleAge.x < 0.0 && dot( normal, dir ) > 0.0 ) {
		normal = -normal;
	}
	float here = dot( n, dir ), there = -dot( normal, dir );
	if ( here <= 0.0 || there <= 0.0 ) {
		return false;
	}
	vec2 st = unpackHalf2x16( t.st.x ) * ( 1.0 - bary.x - bary.y ) + unpackHalf2x16( t.st.y ) * bary.x + unpackHalf2x16( t.st.z ) * bary.y;
	s.light = GlowPicture( t.picture, t.color, st, -1.0 ) * ( abs( scaleAge.x ) * here * there / ( 3.14159265 * ( d2 + GLOW_SOFT ) ) );
	s.point += normal;	// in front of the glass and the frame that lie on a panel
	s.age = scaleAge.y;
	return true;
}

/*
====================
GlowDraw

	A triangle from the cell of a place and a point on it. weight: how many square units one draw stands for
====================
*/
bool GlowDraw( uint cell, inout uint state, out uint index, out vec2 bary, out float weight ) {
	uint slot = min( uint( GlowRand( state ) * float( glow.cellCount.w ) ), glow.cellCount.w - 1u );
	uvec2 drawn = glowSlots[cell * glow.cellCount.w + slot];
	vec2 u = vec2( GlowRand( state ), GlowRand( state ) );
	float r = sqrt( u.x );
	bary = vec2( r * ( 1.0 - u.y ), r * u.y );
	index = drawn.x - 1u;
	weight = uintBitsToFloat( drawn.y );
	return drawn.x != 0u && weight > 0.0;
}

/*
====================
GlowCell

	The cell of a place, moved by up to half a cell so that no border shows. ~0u: too far away
====================
*/
uint GlowCell( vec3 p, inout uint state ) {
	vec3 jitter = vec3( GlowRand( state ), GlowRand( state ), GlowRand( state ) ) - 0.5;
	ivec3 c = ivec3( floor( ( p - glow.cells.xyz ) / glow.cells.w + jitter ) );
	if ( glow.counts.x == 0u || any( lessThan( c, ivec3( 0 ) ) ) || any( greaterThanEqual( c, ivec3( glow.cellCount.xyz ) ) ) ) {
		return ~0u;
	}
	return ( uint( c.z ) * glow.cellCount.y + uint( c.y ) ) * glow.cellCount.x + uint( c.x );
}

/*
====================
GlowClamp
====================
*/
vec3 GlowClamp( vec3 c ) {
	float l = Luminance( c );
	return l > glow.light.z ? c * ( glow.light.z / l ) : c;
}

/*
====================
GlowVisible

	The casters of the bounce light's lamps: also what stands outside of the view
====================
*/
float GlowVisible( vec3 origin, vec3 point ) {
	return TraceShadowMask( origin, point, gc.cacheParams3.w );
}

/*
====================
GlowLightingAt

	The light of the glowing surfaces at a place off screen, with one shadow ray, as the direct light of the lamps counts it
====================
*/
vec3 GlowLightingAt( vec3 origin, vec3 n, uint seed ) {
	uint state = seed;
	uint cell = GlowCell( origin, state );
	if ( cell == ~0u ) {
		return vec3( 0.0 );
	}
	GlowSample chosen;
	float chosenTarget = 0.0, sum = 0.0;
	const int draws = 8;
	for ( int i = 0; i < draws; i++ ) {
		uint index;
		vec2 bary;
		float weight;
		GlowSample s;
		if ( !GlowDraw( cell, state, index, bary, weight ) || !GlowLightAt( index, bary, origin, n, s ) ) {
			continue;
		}
		float target = Luminance( s.light );
		float w = target * weight * s.area;
		sum += w;
		if ( w > 0.0 && GlowRand( state ) * sum < w ) {
			chosen = s;
			chosenTarget = target;
		}
	}
	if ( chosenTarget <= 0.0 ) {
		return vec3( 0.0 );
	}
	vec3 light = GlowClamp( chosen.light * ( sum / ( float( draws ) * chosenTarget ) ) );
	return Broken( light ) ? vec3( 0.0 ) : light * GlowVisible( origin, chosen.point );
}
#endif
