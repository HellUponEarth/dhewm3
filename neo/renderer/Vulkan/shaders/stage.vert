// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// one material stage, the fixed function pipeline of the old
// renderer's shader passes (texgens, texture matrix, vertex color modes) as a shader.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "common.glsl"
#include "vertex_format.glsl"

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec2 inTexCoord;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec4 inColor;
layout( location = 4 ) in vec3 inTexCoord3;	// skybox texgen coordinates (second vertex stream)

layout( location = 0 ) out vec4 outTexCoord;
layout( location = 1 ) out vec4 outColor;
layout( location = 2 ) out vec3 outNormal;
layout( location = 3 ) out vec3 outToEye;

out gl_PerVertex {
	vec4 gl_Position;
	float gl_ClipDistance[1];
};
// fog and blend lights draw with depth func equal over the
// depth pass; every pipeline with this shader must compute the same positions
invariant gl_Position;

void main() {
	vec4 position = vec4( inPosition, 1.0 );
	gl_Position = parms.mvp * position;
	// OpenGL's depth range [-1, 1] to Vulkan's [0, 1]
	gl_Position.z = ( gl_Position.z + gl_Position.w ) * 0.5;
	gl_ClipDistance[0] = dot( position, parms.clipPlane );

	vec4 tc;
	int texgen = parms.texInfo.w;
	if ( texgen == TG_DIFFUSE_CUBE ) {
		tc = vec4( InputDirection( inNormal ), 1.0 );
	} else if ( texgen == TG_SKYBOX_CUBE ) {
		tc = vec4( inTexCoord3, 1.0 );
	} else if ( texgen == TG_SCREEN ) {
		tc = vec4( dot( position, parms.texGenS ), dot( position, parms.texGenT ), 0.0, dot( position, parms.texGenQ ) );
	} else {
		tc = vec4( inTexCoord, 0.0, 1.0 );
	}
	// the texture matrix transforms s and t, r and q pass through like with glMatrixMode( GL_TEXTURE )
	outTexCoord = vec4( dot( parms.texMatrixS, tc ), dot( parms.texMatrixT, tc ), tc.z, tc.w );

	outColor = ( inColor * parms.vertexColorScale + parms.vertexColorAdd ) * parms.color;
	// smoke, steam and dust with a light per particle or per corner (VK_SetParticleLight in vk_backend.cpp): bumpInfo.w
	// is 1 + the vertexes that share an entry of the light table as a shift, extra[3] the table's slot, the surface's
	// first entry and the least light. Blended over the quad, so one side of a puff can be bright and the other dark.
	// Only the plain stage program sets bumpInfo.w; a surface's vertexes start at 0 (the buffer is bound at an offset)
	if ( parms.bumpInfo.w != 0 ) {
		int entry = int( parms.extra[3].z ) + ( gl_VertexIndex >> ( parms.bumpInfo.w - 1 ) );
		vec3 light = texelFetch( textures2D[int( parms.extra[3].y )], ivec2( entry & 255, entry >> 8 ), 0 ).rgb;
		outColor.rgb *= max( light, vec3( parms.extra[3].w ) );
	}
	outNormal = InputDirection( inNormal );
	outToEye = parms.localViewOrigin.xyz - inPosition;
}
