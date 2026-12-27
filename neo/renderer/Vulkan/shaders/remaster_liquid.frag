// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Remaster Liquids (Vulkan): the program that materials name d3remaster_liquid.vfp,
// which the Vulkan renderer can't run. Drawn as the postProcessOverlay of a lava, slime, blood or water
// surface: reads the liquid back from _currentRender at an offset made of the interactive ripple field
// (_liquidRipples, r_liquidSim 1 + r_liquidRipples) and two drifting layers of a normal map, lets ripple
// crests glow (lava), and adds a Schlick Fresnel reflection of the cube map.
//   texInfo: flow normal map  tex1Info: _currentRender  tex2Info: _liquidRipples  tex3Info: environment cube
//   prog[0..2]: the material's vertexParm 0..2 (the .vfp's local[0..2])   prog[3]: world xy to ripple uv
//   modelMatrixX/Y/Z: local to world rows with the translation in w
//   extra[0]: projection[0][0], window height, time in seconds, 0
//   extra[2]: viewport x, y (OpenGL), 1 / width, 1 / height    extra[3]: _currentRender's used area (s, t)
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

vec4 Tex2D( ivec4 info, vec2 uv ) {
	return texture( sampler2D( textures2D[info.x], samplers[info.y] ), uv );
}

void main() {
	const vec4 l0 = parms.prog[0];	// flow scale (per world unit), flow strength, flow scroll u, v
	const vec4 l1 = parms.prog[1];	// distortion, ripple strength, F0, reflection strength
	const vec4 l2 = parms.prog[2];	// reflection colour rgb, crest glow

	vec3 P = parms.localViewOrigin.xyz - inToEye;
	vec4 P4 = vec4( P, 1.0 );
	vec3 W = vec3( dot( parms.modelMatrixX, P4 ), dot( parms.modelMatrixY, P4 ), dot( parms.modelMatrixZ, P4 ) );
	vec3 Nw = normalize( vec3( dot( parms.modelMatrixX.xyz, inNormal ), dot( parms.modelMatrixY.xyz, inNormal ), dot( parms.modelMatrixZ.xyz, inNormal ) ) );

	// ripples: slope in -1 .. 1; the field lies in world xy, so walls of liquid only flow
	vec3 rip = Tex2D( parms.tex2Info, W.xy * parms.prog[3].xy + parms.prog[3].zw ).rgb * 2.0 - 1.0;
	rip *= abs( Nw.z ) * l1.y;

	// constant flow: two layers of the normal map drifting in different directions (the .vfp's scroll
	// comes from the material's time registers already in l0.zw)
	vec2 uv1 = W.xy * l0.x + l0.zw;
	vec2 uv2 = W.yx * ( l0.x * 0.71 ) + l0.wz * -0.8;
	vec2 flow = ( Tex2D( parms.texInfo, uv1 ).rg + Tex2D( parms.texInfo, uv2 ).rg - 1.0 ) * l0.y;
	vec2 n = rip.xy + flow;

	// read the liquid back at an offset, scaled down with distance like the heat haze programs
	float depth = 1.0 / gl_FragCoord.w;
	float k = min( parms.extra[0].x / max( depth, 1.0 ), 0.02 ) * l1.x;
	vec2 pixel = vec2( gl_FragCoord.x - parms.extra[2].x, ( parms.extra[0].y - gl_FragCoord.y ) - parms.extra[2].y );
	vec2 uv = clamp( pixel * parms.extra[2].zw + n * k, 0.0, 1.0 ) * parms.extra[3].xy;
	vec3 col = texture( sampler2D( textures2D[parms.tex1Info.x], samplers[parms.tex1Info.y] ), uv ).rgb;
	// crests glow (lava), troughs darken a little
	col *= max( 1.0 + rip.z * l2.w, 0.0 );

	// surface normal tilted against the slope, Schlick Fresnel reflection
	vec3 N = normalize( vec3( Nw.xy - n, Nw.z ) );
	vec3 E = normalize( vec3( dot( parms.modelMatrixX.xyz, inToEye ), dot( parms.modelMatrixY.xyz, inToEye ), dot( parms.modelMatrixZ.xyz, inToEye ) ) );
	float ndv = dot( N, E );
	if ( ndv < 0.0 ) {
		N = -N;
		ndv = -ndv;
	}
	float F = mix( l1.z, 1.0, pow( max( 1.0 - ndv, 0.0 ), 5.0 ) ) * l1.w;
	if ( parms.tex3Info.x >= 0 && F > 0.0 ) {
		vec3 R = 2.0 * ndv * N - E;
		vec3 refl = texture( samplerCube( texturesCube[parms.tex3Info.x], samplers[parms.tex3Info.y] ), R ).rgb * l2.rgb;
		col = mix( col, refl, clamp( F, 0.0, 1.0 ) );
	}
	outColor = vec4( col, 1.0 );
}
// End of Code Modification - Remaster Liquids (Vulkan)
