// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 6: fog and blend lights (RB_FogPass, RB_BlendLight of the old
// renderer). Two textures with object space texgen planes, evaluated per pixel:
//   texture 0: s, t, q = texGenS / T / Q, then the texture matrix rows, then s / q, t / q
//   texture 1: s = extra[0], t = extra[1]
// result = stage color * texture 0 * texture 1 (the fixed function modulate of the old passes).
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

void main() {
	// the object space position: stage.vert passes localViewOrigin - position
	vec4 p = vec4( parms.localViewOrigin.xyz - inToEye, 1.0 );
	// Code Modification - Texture Relief: a relief mesh is drawn whole, not just the triangles the light touches, so
	// the light's volume is cut here (tex2Info.y; prog = the light's projection planes)
	if ( parms.tex2Info.y != 0 ) {
		vec4 l = vec4( dot( parms.prog[0], p ), dot( parms.prog[1], p ), dot( parms.prog[2], p ), dot( parms.prog[3], p ) );
		if ( l.z <= 0.0 || any( lessThan( l.xy, vec2( 0.0 ) ) ) || any( greaterThan( l.xy, l.zz ) ) || l.w < 0.0 || l.w > 1.0 ) {
			discard;
		}
	}
	// End of Code Modification - Texture Relief
	vec4 tc = vec4( dot( parms.texGenS, p ), dot( parms.texGenT, p ), 0.0, dot( parms.texGenQ, p ) );
	vec2 st = vec2( dot( parms.texMatrixS, tc ), dot( parms.texMatrixT, tc ) );
	float q = abs( tc.w ) > 1e-6 ? tc.w : 1e-6;
	vec4 t0 = texture( sampler2D( textures2D[parms.texInfo.x], samplers[parms.texInfo.y] ), st / q );
	vec4 t1 = vec4( 1.0 );
	if ( parms.tex1Info.x >= 0 ) {
		vec2 st1 = vec2( dot( parms.extra[0], p ), dot( parms.extra[1], p ) );
		t1 = texture( sampler2D( textures2D[parms.tex1Info.x], samplers[parms.tex1Info.y] ), st1 );
	}
	outColor = parms.color * t0 * t1;
}
// End of Code Modification - Vulkan Renderer Stage 6
