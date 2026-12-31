// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Skin that folds where an animation presses it together (r_vkSkinWrinkles). Needs math.glsl.
//
// Skin can't get shorter: where a pose makes the surface shorter than it was when the mesh was made, the skin that is
// left over stands up in folds, across the direction it is pushed from. skin.comp measures that for each vertex
// (MeasureWrinkle) and leaves it in the vertex color word, which animated meshes have no other use for (PackWrinkle).
// The material pass reads it back and tilts the normal map with folds it draws itself (WrinkleRelief): no model or
// texture has to be made for it, so every monster and character has them, remade or not.
//
// The folds are fixed in the texture, like real ones: a pose never moves them, it only makes them deeper. Three sets of
// them lie 60 degrees apart, and how much each shows depends on how well it lies across the push.
//
// To add another effect of the same measure (skin turning pale when stretched, say), read Wrinkle in material_eval.glsl.
#ifndef SKIN_WRINKLES_GLSL
#define SKIN_WRINKLES_GLSL

struct Wrinkle {
	vec2	fold;		// ( cos 2a, sin 2a ) of the direction the skin is pushed from, in texture space, times how far (0..1)
	float	crumple;	// 0..1, pushed from all sides
	float	stretch;	// 0..1, pulled longer
	float	density;	// log2 of the units one texture covers here
};

const float WRINKLE_FULL = 0.6;			// counts as 1: this share of the length is gone
const float WRINKLE_DENSITY_STEPS = 16.0;	// per power of two, in the 8 bits the density has
const float WRINKLE_START = 0.07;		// meshes with few triangles measure this much where nothing moves
const float WRINKLE_SHARP = 18.0;		// a fold is a narrow valley between two wide backs
const float WRINKLE_DEPTH = 0.11;		// in distances between folds, for skin pressed to WRINKLE_FULL

/*
====================
PackWrinkle

	0 packs as 0 and comes back as 0: vertexes posed by the processor have a 0 there
====================
*/
uint PackWrinkle( Wrinkle w ) {
	ivec2 fold = ivec2( round( clamp( w.fold, vec2( -1.0 ), vec2( 1.0 ) ) * 63.0 ) );
	return ( uint( fold.x ) & 127u ) | ( ( uint( fold.y ) & 127u ) << 7u )
		| ( uint( clamp( w.crumple, 0.0, 1.0 ) * 31.0 + 0.5 ) << 14u )
		| ( uint( clamp( w.stretch, 0.0, 1.0 ) * 31.0 + 0.5 ) << 19u )
		| ( uint( clamp( w.density * WRINKLE_DENSITY_STEPS + 0.5, 0.0, 255.0 ) ) << 24u );
}

/*
====================
UnpackWrinkle
====================
*/
Wrinkle UnpackWrinkle( uint word ) {
	ivec2 fold = ivec2( word & 127u, ( word >> 7u ) & 127u );
	fold -= 128 * ivec2( greaterThanEqual( fold, ivec2( 64 ) ) );
	Wrinkle w;
	w.fold = vec2( fold ) * ( 1.0 / 63.0 );
	w.crumple = float( ( word >> 14u ) & 31u ) * ( 1.0 / 31.0 );
	w.stretch = float( ( word >> 19u ) & 31u ) * ( 1.0 / 31.0 );
	w.density = float( word >> 24u ) * ( 1.0 / WRINKLE_DENSITY_STEPS );
	return w;
}

/*
====================
MixWrinkles

	The fold is kept as the doubled angle so that it can be mixed: a push from the left and one from the right are the same
====================
*/
Wrinkle MixWrinkles( Wrinkle a, Wrinkle b, Wrinkle c, vec3 lambda ) {
	Wrinkle w;
	w.fold = a.fold * lambda.x + b.fold * lambda.y + c.fold * lambda.z;
	w.crumple = a.crumple * lambda.x + b.crumple * lambda.y + c.crumple * lambda.z;
	w.stretch = a.stretch * lambda.x + b.stretch * lambda.y + c.stretch * lambda.z;
	w.density = a.density * lambda.x + b.density * lambda.y + c.density * lambda.z;
	return w;
}

/*
====================
MeasureWrinkle

	rest and posed: E, F, G of the surface around a vertex (R_BuildRestMetric in tr_trisurf.cpp), in the pose the mesh
	was made in and now. A direction d in the texture is sqrt( d' posed d / d' rest d ) times as long as it was; the
	shortest and the longest are the eigenvalues of rest^-1 posed, and the shortest one's direction is where the push
	comes from.
====================
*/
Wrinkle MeasureWrinkle( vec3 rest, vec3 posed ) {
	Wrinkle w;
	w.fold = vec2( 0.0 );
	w.crumple = 0.0;
	w.stretch = 0.0;
	w.density = 0.0;
	float det = rest.x * rest.z - rest.y * rest.y;
	if ( !( det > 1e-12 ) ) {
		return w;
	}
	w.density = max( 0.25 * log2( det ), 0.0 );
	// rest^-1 posed
	float c00 = ( rest.z * posed.x - rest.y * posed.y ) / det;
	float c01 = ( rest.z * posed.y - rest.y * posed.z ) / det;
	float c10 = ( rest.x * posed.y - rest.y * posed.x ) / det;
	float c11 = ( rest.x * posed.z - rest.y * posed.y ) / det;
	float mean = 0.5 * ( c00 + c11 );
	float spread = sqrt( max( mean * mean - ( c00 * c11 - c01 * c10 ), 0.0 ) );
	float shortest = sqrt( max( mean - spread, 0.0 ) );
	float longest = sqrt( max( mean + spread, 0.0 ) );
	float pressed = clamp( ( 1.0 - shortest ) / WRINKLE_FULL, 0.0, 1.0 );
	w.crumple = clamp( ( 1.0 - longest ) / WRINKLE_FULL, 0.0, 1.0 );
	w.stretch = clamp( longest - 1.0, 0.0, 1.0 );
	// the direction that got shortest, of the two ways to write it the one that is not near 0
	vec2 d0 = vec2( c01, mean - spread - c00 );
	vec2 d1 = vec2( mean - spread - c11, c10 );
	vec2 d = dot( d0, d0 ) > dot( d1, d1 ) ? d0 : d1;
	// folds lie at a right angle to it on the surface, which in the texture is across rest * d
	vec2 across = vec2( rest.x * d.x + rest.y * d.y, rest.y * d.x + rest.z * d.y );
	float l = dot( across, across );
	if ( l > 1e-30 ) {
		w.fold = vec2( across.x * across.x - across.y * across.y, 2.0 * across.x * across.y ) * ( ( pressed - w.crumple ) / l );
	}
	return w;
}

/*
====================
WrinkleHash
====================
*/
float WrinkleHash( ivec2 p, uint seed ) {
	return float( PcgHash( uint( p.x ) ^ PcgHash( uint( p.y ) ^ seed ) ) ) * ( 1.0 / 4294967296.0 );
}

/*
====================
WrinkleNoise

	Smooth random values between -1 and 1 (x) and how they change with p (yz)
====================
*/
vec3 WrinkleNoise( vec2 p, uint seed ) {
	vec2 cell = floor( p );
	vec2 f = p - cell;
	vec2 u = f * f * ( 3.0 - 2.0 * f );
	vec2 du = 6.0 * f * ( 1.0 - f );
	ivec2 i = ivec2( cell );
	float a = WrinkleHash( i, seed );
	float b = WrinkleHash( i + ivec2( 1, 0 ), seed );
	float c = WrinkleHash( i + ivec2( 0, 1 ), seed );
	float d = WrinkleHash( i + ivec2( 1, 1 ), seed );
	float k = a - b - c + d;
	return vec3( a + ( b - a ) * u.x + ( c - a ) * u.y + k * u.x * u.y,
		du * ( vec2( b - a, c - a ) + k * u.yx ) ) * 2.0 - vec3( 1.0, 0.0, 0.0 );
}

/*
====================
WrinkleFolds

	One set of folds across dir. q counts folds: st times the folds one texture has. Returns how the height changes with q
	(xy, for folds as deep as they are apart) and how far down in a fold the place is (z, 0..1).
====================
*/
vec3 WrinkleFolds( vec2 q, vec2 dir, uint seed ) {
	// no fold runs straight
	vec3 wander = WrinkleNoise( q * 0.37, seed );
	float x = dot( q, dir ) + 0.45 * wander.x;
	vec2 dx = dir + ( 0.45 * 0.37 ) * wander.yz;
	float fold = floor( x );
	float t = x - fold - 0.5;
	// and each comes and goes along its length
	float along = dot( q, vec2( -dir.y, dir.x ) ) * 0.13;
	float piece = floor( along );
	float f = along - piece;
	f = f * f * ( 3.0 - 2.0 * f );
	ivec2 id = ivec2( int( fold ), int( piece ) );
	float amount = smoothstep( 0.15, 0.55, mix( WrinkleHash( id, seed ), WrinkleHash( id + ivec2( 0, 1 ), seed ), f ) );
	float valley = amount * exp( -WRINKLE_SHARP * t * t );
	return vec3( ( 2.0 * WRINKLE_SHARP * t * valley ) * dx, valley );
}

/*
====================
WrinkleRelief

	xy: what to take from the normal map's xy, z: how far down in a fold the pixel is (0..1), for the shade in it.
	depth scales the folds, distance is how far apart they are in units. stdx and stdy: st of the next pixel to the right
	and below, minus this one's.
====================
*/
vec3 WrinkleRelief( Wrinkle w, vec2 st, vec2 stdx, vec2 stdy, float depth, float distance ) {
	if ( length( w.fold ) + w.crumple <= WRINKLE_START ) {
		return vec3( 0.0 );
	}
	// the three sets: where their folds run across, and the same as doubled angles
	const vec2 dirs[3] = vec2[3]( vec2( 1.0, 0.0 ), vec2( 0.5, 0.8660254 ), vec2( -0.5, 0.8660254 ) );
	const vec2 doubled[3] = vec2[3]( vec2( 1.0, 0.0 ), vec2( -0.5, 0.8660254 ), vec2( -0.5, -0.8660254 ) );
	// Folds per texture, as a power of two so that the pattern holds still where the density changes over a mesh:
	// the two nearest powers are mixed. A face and a back of the same texture get folds of about the same size.
	float level = w.density - log2( max( distance, 1e-3 ) );
	float lower = floor( level );
	float pixel = max( length( stdx ), length( stdy ) );
	vec3 sum = vec3( 0.0 );
	for ( int o = 0; o < 2; o++ ) {
		float perTexture = exp2( lower + float( o ) );
		// folds narrower than two pixels would flicker
		float share = ( o == 0 ? 1.0 - ( level - lower ) : level - lower ) * ( 1.0 - smoothstep( 0.2, 0.45, pixel * perTexture ) );
		if ( share <= 0.002 ) {
			continue;
		}
		for ( int k = 0; k < 3; k++ ) {
			float pressed = w.crumple + max( dot( w.fold, doubled[k] ), 0.0 ) - WRINKLE_START;
			if ( pressed <= 0.0 ) {
				continue;
			}
			// a strip that is c shorter stands up by about sqrt( c ) / pi of a fold's width
			float height = share * pressed * inversesqrt( pressed + 0.08 );
			vec3 folds = WrinkleFolds( st * perTexture, dirs[k], uint( int( lower ) + o + 64 ) * 3u + uint( k ) );
			sum += vec3( height * folds.xy, share * min( pressed * 5.0, 1.0 ) * folds.z );
		}
	}
	return vec3( sum.xy * ( depth * WRINKLE_DEPTH ), min( sum.z, 1.0 ) );
}
#endif
