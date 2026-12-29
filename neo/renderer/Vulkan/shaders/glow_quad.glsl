// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the glowing streaks of the GPU embers and sparks. Needs a
// float buffer named vertexes (the quads' idDrawVerts) before it.

#include "vertex_format.glsl"

/*
====================
Hash
====================
*/
uint Hash( uint x ) {
	// lowbias32 (Chris Wellons), the same as VK_Embers_Hash
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

/*
====================
Random
====================
*/
float Random( inout uint state ) {
	state = Hash( state + 0x9e3779b9u );
	return float( state >> 8 ) * ( 1.0 / 16777216.0 );
}

/*
====================
WriteVertex
====================
*/
void WriteVertex( uint vertex, vec3 position, vec2 st, uint color ) {
	uint f = vertex * DRAWVERT_FLOATS;
	vertexes[f] = position.x;
	vertexes[f + 1u] = position.y;
	vertexes[f + 2u] = position.z;
	vertexes[f + 3u] = st.x;
	vertexes[f + 4u] = st.y;
	for ( uint i = 5u; i < 14u; i++ ) {
		vertexes[f + i] = 0.0;
	}
	vertexes[f + 14u] = uintBitsToFloat( color );
}

/*
====================
WriteCapsule

	a capsule from tail to head, halfWidth wide, turned to face the camera around its axis; the capsule image
	(vk_embers.cpp) has its round ends in the first and last eighth of t, so the quad reaches halfWidth past
	both ends. A streak shorter than its width becomes a round dot facing the camera (camera right / up).
====================
*/
void WriteCapsule( uint firstVertex, vec3 head, vec3 tail, float halfWidth, vec3 camera, vec3 cameraRight,
				   vec3 cameraUp, vec4 color ) {
	uvec4 bytes = uvec4( clamp( color, 0.0, 1.0 ) * 255.0 + 0.5 );
	uint packed = bytes.r | ( bytes.g << 8 ) | ( bytes.b << 16 ) | ( bytes.a << 24 );
	vec3 axis = head - tail;
	float len = length( axis );
	vec3 along, side;
	vec3 center = ( head + tail ) * 0.5;
	float halfLength;
	vec3 toCamera = camera - center;
	vec3 s = len > 1e-4 ? cross( axis / len, toCamera ) : vec3( 0.0 );
	if ( len < halfWidth * 0.5 || dot( s, s ) < 1e-8 ) {
		along = cameraUp;
		side = cameraRight;
		halfLength = halfWidth * 2.0;	// the round ends take a quarter of the image
	} else {
		along = axis / len;
		side = normalize( s );
		halfLength = len * 0.5 + halfWidth;
	}
	vec3 a = along * halfLength;
	vec3 b = side * halfWidth;
	// 0 1 / 2 3: t runs from the head (0) to the tail (1), s across
	WriteVertex( firstVertex, center + a - b, vec2( 0.0, 0.0 ), packed );
	WriteVertex( firstVertex + 1u, center + a + b, vec2( 1.0, 0.0 ), packed );
	WriteVertex( firstVertex + 2u, center - a - b, vec2( 0.0, 1.0 ), packed );
	WriteVertex( firstVertex + 3u, center - a + b, vec2( 1.0, 1.0 ), packed );
}
