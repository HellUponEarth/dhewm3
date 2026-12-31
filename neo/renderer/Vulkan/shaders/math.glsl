// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef MATH_GLSL
#define MATH_GLSL
// Small functions that many passes need. They read no buffers or textures, so every shader can include this. Look here
// before writing one of your own.

/*
====================
Luminance

	Of a linear color
====================
*/
float Luminance( vec3 c ) {
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}

/*
====================
PcgHash

	A random number for v, the same one every time
====================
*/
uint PcgHash( uint v ) {
	uint state = v * 747796405u + 2891336453u;
	uint word = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return ( word >> 22u ) ^ word;
}

/*
====================
Basis

	Two directions that stand at right angles on n and on each other
====================
*/
void Basis( vec3 n, out vec3 t, out vec3 b ) {
	t = normalize( abs( n.z ) < 0.9 ? cross( n, vec3( 0.0, 0.0, 1.0 ) ) : cross( n, vec3( 1.0, 0.0, 0.0 ) ) );
	b = cross( n, t );
}

/*
	Directions as two numbers: a point on an octahedron, whose lower half is folded out into the corners
*/

/*
====================
OctEncode

	From -1 to 1
====================
*/
vec2 OctEncode( vec3 n ) {
	n /= abs( n.x ) + abs( n.y ) + abs( n.z );
	vec2 e = n.xy;
	if ( n.z < 0.0 ) {
		e = ( 1.0 - abs( n.yx ) ) * vec2( n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0 );
	}
	return e;
}

/*
====================
OctUnfold

	The point on the octahedron, not normalized
====================
*/
vec3 OctUnfold( vec2 e ) {
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = clamp( -n.z, 0.0, 1.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return n;
}

/*
====================
OctDecode
====================
*/
vec3 OctDecode( vec2 e ) {
	return normalize( OctUnfold( e ) );
}

/*
====================
EncodeNormal

	For the G-buffer, from 0 to 1
====================
*/
vec2 EncodeNormal( vec3 n ) {
	return OctEncode( n ) * 0.5 + 0.5;
}

/*
====================
DecodeNormal
====================
*/
vec3 DecodeNormal( vec2 e ) {
	return OctDecode( e * 2.0 - 1.0 );
}

/*
====================
DecodeNormalMap

	Doom 3 normal maps keep x in alpha (RXGB), see interaction.vfp
====================
*/
vec3 DecodeNormalMap( vec4 texel ) {
	return vec3( texel.a, texel.g, texel.b ) * 2.0 - 1.0;
}
#endif
