// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HALF_GLSL
#define HALF_GLSL
// 16-bit maths (r_vkHalfFloats). A shader that includes this file is compiled twice, see compile_shaders.py: once with half1
// to half4 as float to vec4, which is the shader as it always was, and once with HALF_FLOATS, where they are 16-bit numbers.
// Meant for the RTX 2000 cards, which issue 16-bit maths at twice the rate of 32-bit maths. Later NVIDIA cards don't, and pay for
// the conversions, so they run the float version.
//
// A half has 11 bits and ends at 65504. That is plenty for normals, weights, shares and most colors. It is NOT enough for
// positions, view distances, texture coordinates, the squares of bright colors and the tip of a GGX highlight: those stay float.
//
// How to use it:
//		- Convert once, where a value is read, and stay with halves: every conversion is an instruction of its own.
//		- half1( 0.5 ), not 0.5: a float constant turns the whole expression into floats without a word.
//		- 1e-7 is 0 as a half, the smallest one that has all of its bits is 6.1e-5.
//		- Then count the instructions of both versions. Most shaders here read textures and work out positions and get dearer: tone
//		  mapping, gi_resolve.comp and lighting.comp were tried and left alone.
#include "math.glsl"

#ifdef HALF_FLOATS
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_spirv_intrinsics : require

// DenormPreserve for 16 bits. The game is dark: an amount of light below 6.1e-5 still shows as 2 of the 255 steps of a
// screen, and a card may otherwise turn all of those into 0. VK_UseHalfFloats() asks whether it can.
spirv_execution_mode( capabilities = [4464], 4459, 16 );

#define half1 float16_t
#define half2 f16vec2
#define half3 f16vec3
#define half4 f16vec4

/*
====================
OctDecode
====================
*/
half3 OctDecode( half2 e ) {
	half3 n = half3( e, half1( 1.0 ) - abs( e.x ) - abs( e.y ) );
	half1 t = clamp( -n.z, half1( 0.0 ), half1( 1.0 ) );
	n.xy += mix( half2( t ), half2( -t ), greaterThanEqual( n.xy, half2( 0.0 ) ) );
	return normalize( n );
}

/*
====================
DecodeNormal
====================
*/
half3 DecodeNormal( half2 e ) {
	return OctDecode( e * half1( 2.0 ) - half1( 1.0 ) );
}
#else
#define half1 float
#define half2 vec2
#define half3 vec3
#define half4 vec4
#endif
#endif
