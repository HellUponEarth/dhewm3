// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// see stage.vert.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "common.glsl"
#include "alpha_test.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

void main() {
	int slot = parms.texInfo.x;
	int samp = parms.texInfo.y;
	int type = parms.texInfo.z;
	int texgen = parms.texInfo.w;

	vec4 texel;
	if ( texgen == TG_REFLECT_CUBE ) {
		// per pixel reflection in object space, turned into a world space direction (environment.vfp)
		vec3 N = normalize( inNormal );
		vec3 toEye = normalize( inToEye );
		vec3 R = 2.0 * dot( N, toEye ) * N - toEye;
		vec3 W = vec3( dot( parms.modelMatrixX.xyz, R ), dot( parms.modelMatrixY.xyz, R ), dot( parms.modelMatrixZ.xyz, R ) );
		texel = texture( samplerCube( texturesCube[slot], samplers[samp] ), W );
	} else if ( type == TT_CUBE ) {
		texel = texture( samplerCube( texturesCube[slot], samplers[samp] ), inTexCoord.xyz );
	} else if ( type == TT_3D ) {
		texel = texture( sampler3D( textures3D[slot], samplers[samp] ), inTexCoord.xyz / inTexCoord.w );
	} else {
		texel = texture( sampler2D( textures2D[slot], samplers[samp] ), inTexCoord.xy / inTexCoord.w );
	}

	vec4 color = texel * inColor;

	// bumpInfo.z: preview lighting of the diffuse stage until the lighting passes exist (headlight)
	if ( parms.bumpInfo.z != 0 ) {
		float NdotE = abs( dot( normalize( inNormal ), normalize( inToEye ) ) );
		color.rgb *= 0.25 + 0.75 * NdotE;
	}

	int func = int( parms.alphaTest.x );
	// the depth fill (alphaTest.w 1) covers the same pixels as the visibility buffer
	if ( func == ATEST_GREATER && parms.alphaTest.w != 0.0 && type != TT_CUBE && type != TT_3D ) {
		vec2 uv = inTexCoord.xy / inTexCoord.w;
		float lod = textureQueryLod( sampler2D( textures2D[slot], samplers[samp] ), uv ).y;
		// the vertex alpha scales the reference, as VK_SetAlphaInfo() does for the visibility buffer
		float reference = parms.alphaTest.y / max( inColor.a, 1e-4 );
		if ( !AlphaTestPasses( texel.a, reference, lod, uv, dFdx( uv ), dFdy( uv ) ) ) {
			discard;
		}
	} else if ( func == ATEST_GREATER && !( color.a > parms.alphaTest.y ) ) {
		discard;
	} else if ( func == ATEST_EQ_255 && color.a < 1.0 ) {
		discard;
	} else if ( func == ATEST_LT_128 && !( color.a < 0.5 ) ) {
		discard;
	} else if ( func == ATEST_GE_128 && !( color.a >= 0.5 ) ) {
		discard;
	}
	// see VK_SetSoftParticle / VK_SetParticleLight in vk_backend.cpp.
	// The plain stage program leaves extra[] at 0 for everything else. A particle surface with one light for all of it
	// reads it here; with a light per particle or corner stage.vert has put it into the color
	if ( parms.extra[3].x != 0.0 ) {
		int entry = int( parms.extra[3].z );
		vec3 light = texelFetch( textures2D[int( parms.extra[3].y )], ivec2( entry & 255, entry >> 8 ), 0 ).rgb;
		color.rgb *= max( light, vec3( parms.extra[3].w ) );
	}
	if ( parms.extra[0].x != 0.0 ) {
		// the stored depth is (z_ndc + 1) / 2 of the Doom projection: view distance w = m14 / (z_ndc + m10)
		float d = texelFetch( textures2D[int( parms.extra[0].y )], ivec2( gl_FragCoord.xy ), 0 ).r;
		float zNdc = d * 2.0 - 1.0;
		float denom = zNdc + parms.extra[2].x;
		float sceneW = denom < -1e-6 ? parms.extra[2].y / denom : 1e30;
		float fragW = 1.0 / gl_FragCoord.w;
		float fade = clamp( ( sceneW - fragW ) * parms.extra[0].z, 0.0, 1.0 )
			* clamp( ( fragW - parms.extra[2].z ) * parms.extra[0].w, 0.0, 1.0 );
		color *= clamp( vec4( fade ) + parms.extra[1], 0.0, 1.0 );
	}
	// see VK_SetBehindGas in vk_backend.cpp
	if ( parms.prog[0].x != 0.0 ) {
		ivec2 at = ivec2( max( gl_FragCoord.xy * parms.prog[0].w - parms.prog[0].yz, vec2( 0.0 ) ) );
		vec4 gas = texelFetch( textures2D[int( parms.prog[0].x ) - 1], at, 0 );	// z: mean distance, w: transmittance
		if ( gas.z > 0.0 ) {
			// smoke is deep, and smoke pictures hang inside it: the share in front of a picture grows gradually. A hard test
			// cut the pictures in two along the cloud's middle
			float spread = 32.0 + gas.z * 0.1;
			float before = smoothstep( gas.z - spread, gas.z + spread, 1.0 / gl_FragCoord.w );
			color *= clamp( vec4( pow( max( gas.w, 1e-4 ), before ) ) + parms.prog[1], 0.0, 1.0 );
		}
	}
	// VK_SetGlowBright in vk_backend.cpp, GlowBright() in pt_common.glsl. Strong colors only: a white page with a code on it
	// would become a white spot, and the player has to read it
	if ( parms.alphaTest.z > 1.0 ) {
		float most = max( color.r, max( color.g, color.b ) );
		float strong = 1.0 - min( color.r, min( color.g, color.b ) ) / max( most, 1e-4 );
		color.rgb *= mix( 1.0, parms.alphaTest.z, smoothstep( 0.14, 0.6, most ) * smoothstep( 0.5, 0.9, strong ) );
	}
	outColor = color;
}
