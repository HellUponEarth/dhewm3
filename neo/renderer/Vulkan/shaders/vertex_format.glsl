// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VERTEX_FORMAT_GLSL
#define VERTEX_FORMAT_GLSL
// the vertexes in the scene's static and dynamic pools. idDrawVert has 15 floats: xyz, st,
// normal, 2 tangents, color (60 bytes). Packed ones have 9 words (36 bytes): xyz and st as they are, then the normal and the
// tangents as points on an octahedron in two 16 bit numbers each (0.002 degrees off at most), and the color.
// The switches are set when the renderer starts (VK_FindShaderBinary), so the driver compiles one of the two ways only.
layout( constant_id = 40 ) const bool PACKED_SCENE = false;		// r_vkPackedVertexes
layout( constant_id = 41 ) const bool PACKED_INPUT = false;		// this vertex shader's inputs come from the pools

const uint DRAWVERT_FLOATS = 15u;	// idDrawVert, what the particles use
const uint SCENE_VERTEX_WORDS = PACKED_SCENE ? 9u : 15u;
const uint SCENE_COLOR_WORD = PACKED_SCENE ? 8u : 14u;

/*
====================
UnpackDirection

	both at -1: a vector without a length (meshes with broken texture coordinates have such tangents)
====================
*/
vec3 UnpackDirection( vec2 e ) {
	if ( e.x <= -1.0 && e.y <= -1.0 ) {
		return vec3( 0.0 );
	}
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = max( -n.z, 0.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return normalize( n );
}

/*
====================
UnpackDirection
====================
*/
vec3 UnpackDirection( float word ) {
	return UnpackDirection( unpackSnorm2x16( floatBitsToUint( word ) ) );
}

/*
====================
PackDirection
====================
*/
float PackDirection( vec3 v ) {
	float sum = abs( v.x ) + abs( v.y ) + abs( v.z );
	if ( !( sum > 1e-20 ) ) {
		return uintBitsToFloat( packSnorm2x16( vec2( -1.0 ) ) );
	}
	v /= sum;
	vec2 e = v.xy;
	if ( v.z < 0.0 ) {
		e = ( 1.0 - abs( v.yx ) ) * vec2( v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0 );
	}
	uint word = packSnorm2x16( e );
	// straight down has four corners, one of them is taken
	return uintBitsToFloat( word == packSnorm2x16( vec2( -1.0 ) ) ? packSnorm2x16( vec2( 1.0 ) ) : word );
}

/*
====================
InputDirection
====================
*/
vec3 InputDirection( vec3 v ) {
	return PACKED_INPUT ? UnpackDirection( v.xy ) : v;
}
#endif
