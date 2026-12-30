// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// The sky of Mars on the surfaces that showed id's picture of one, added to the black they left in the lit image, which
// already has the glow of the fog in front of them. See sky_common.glsl.
//
// extra[0]: towards the sun, storm             extra[1]: time, front, its yaw, overcast
// extra[2]: flash, its yaw, wind               extra[3]: fog: near, far, slices, enabled
// prog[0]: the view's corner in the image, 1 / its size
// prog[1]: color of the dust, extinction per unit
// texInfo: noise, tex1Info, tex2Info: landscape, its distance, tex3Info: fog volume
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "sky_common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

void main() {
	SkyState s;
	s.sun = parms.extra[0].xyz;
	s.storm = parms.extra[0].w;
	s.time = parms.extra[1].x;
	s.front = parms.extra[1].y;
	s.frontYaw = parms.extra[1].z;
	s.overcast = parms.extra[1].w;
	s.flash = parms.extra[2].x;
	s.flashYaw = parms.extra[2].y;
	s.wind = parms.extra[2].zw;
	s.noise = parms.texInfo.xy;
	s.land = parms.tex1Info.xy;
	s.landDepth = parms.tex2Info.xy;

	vec3 d = -inToEye;
	vec3 dir = normalize( vec3( dot( parms.modelMatrixX.xyz, d ), dot( parms.modelMatrixY.xyz, d ), dot( parms.modelMatrixZ.xyz, d ) ) );
	vec3 c = sqrt( max( SkyLight( s, dir ), vec3( 0.0 ) ) );	// display values, as everything drawn after the lit image

	// the same place in the fog as lighting_composite.frag reads for this pixel
	vec4 fog = parms.extra[3];
	if ( fog.w > 0.0 ) {
		float slice = fog.z * log( max( 1.0 / gl_FragCoord.w, fog.x ) / fog.x ) / log( fog.y / fog.x );
		// The surfaces of one sky stand at any distance, and the thickness of the dust would show their edges as straight
		// lines. What is missing up to DUST_REACH is made up for here.
		const float DUST_REACH = 5000.0;
		float left = exp( -parms.prog[1].w * max( DUST_REACH - length( d ), 0.0 ) );
		c = mix( parms.prog[1].rgb, c, left );
		vec2 uv = ( gl_FragCoord.xy - parms.prog[0].xy ) * parms.prog[0].zw;
		c *= textureLod( sampler3D( textures3D[parms.tex3Info.x], samplers[parms.tex3Info.y] ),
			vec3( uv, ( clamp( slice, 1.0, fog.z ) - 0.5 ) / fog.z ), 0.0 ).a;
	}
	// 8 bits per color on the way to the screen are too few for the slow change of a clear sky
	float grain = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) ) - 0.5;
	outColor = vec4( max( c + grain / 255.0, vec3( 0.0 ) ), 1.0 );
}
