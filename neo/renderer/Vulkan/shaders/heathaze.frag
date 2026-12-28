// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 6: replacement of the stock heatHaze, heatHazeWithMask and
// heatHazeWithMaskAndVertex ARB programs. A scrolled normal map shifts the _currentRender lookup; the
// shift shrinks with distance and is clamped near the eye (the old renderer's distortion map port).
//   texture 0: normal map (scroll in the texture matrix), texture 1: _currentRender, texture 2: mask
//   extra[0]: scroll.xy, magnitude.xy           extra[1]: projection[0][0], use mask, use vertex color, window height
//   extra[2]: viewport x, y (OpenGL), 1 / width, 1 / height    extra[3]: _currentRender's used area (s, t)
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

void main() {
	vec2 bumpUV = inTexCoord.xy / inTexCoord.w;
	vec4 b = texture( sampler2D( textures2D[parms.texInfo.x], samplers[parms.texInfo.y] ), bumpUV );
	vec2 n = vec2( b.a, b.g ) * 2.0 - 1.0;	// Doom 3 normal maps keep x in alpha
	// clip w is the distance along the view axis
	float depth = 1.0 / gl_FragCoord.w;
	vec2 k = min( parms.extra[1].x / max( depth, 1.0 ), 0.02 ) * parms.extra[0].zw;
	if ( parms.extra[1].y > 0.5 && parms.tex2Info.x >= 0 ) {
		vec2 maskUV = bumpUV - parms.extra[0].xy;
		k *= texture( sampler2D( textures2D[parms.tex2Info.x], samplers[parms.tex2Info.y] ), maskUV ).r;
	}
	if ( parms.extra[1].z > 0.5 ) {
		k *= inColor.r;
	}
	// this pixel in the view, OpenGL orientation (rows from the bottom, like the _currentRender copy)
	vec2 pixel = vec2( gl_FragCoord.x - parms.extra[2].x, ( parms.extra[1].w - gl_FragCoord.y ) - parms.extra[2].y );
	vec2 uv = clamp( pixel * parms.extra[2].zw + n * k, 0.0, 1.0 ) * parms.extra[3].xy;
	outColor = vec4( texture( sampler2D( textures2D[parms.tex1Info.x], samplers[parms.tex1Info.y] ), uv ).rgb, 1.0 );
}
// End of Code Modification - Vulkan Renderer Stage 6
