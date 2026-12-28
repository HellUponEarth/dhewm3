// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 5: the lit image into the view's area of the window
// framebuffer (nearest texel, or one texel per pixel into the render resolution corner with the post
// chain of stage 9). Pixels with no visibility buffer
// surface are left alone for the forward passes (sky, translucent and GUI surfaces). Mode 1
// (r_vkShowLighting 1) shows the SSDO visibility instead.
#extension GL_EXT_samplerless_texture_functions : require

layout( set = 0, binding = 0 ) uniform texture2D litImage;
layout( set = 0, binding = 1 ) uniform texture2D ssdo;
// Code Modification - Vulkan Renderer Stage 7: the volumetric fog
layout( set = 0, binding = 2 ) uniform texture2D viewDepth;
layout( set = 0, binding = 3 ) uniform texture3D fogVolume;		// rgb: scattered light, a: transmittance (fog_integrate.comp)
layout( set = 0, binding = 4 ) uniform texture2D ambientOcclusion;
layout( set = 0, binding = 128 ) uniform sampler linearClamp;
// End of Code Modification - Vulkan Renderer Stage 7

layout( push_constant ) uniform CompositeParms {
	ivec4	viewport;		// x, y, width, height of the view in the window framebuffer (top down)
	ivec2	renderSize;		// of the lit image contents (dynamic resolution)
	uint	mode;			// 0 lit image, 1 SSDO visibility, 2 ambient occlusion
	uint	hdr;			// Code Modification - Vulkan Renderer Stage 9: 1 = no clamp (post chain); 2 = the lit image is linear (Linear Light)
	vec4	fog;			// Code Modification - Vulkan Renderer Stage 7: near, far, slices, enabled
} parms;

layout( location = 0 ) out vec4 outColor;

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	ivec2 p = ivec2( f * vec2( parms.renderSize ) );
	vec4 lit = texelFetch( litImage, p, 0 );
	if ( lit.a <= 0.0 ) {
		discard;
	}
	vec3 c = ( parms.hdr & 2u ) != 0u ? sqrt( max( lit.rgb, vec3( 0.0 ) ) ) : lit.rgb;	// Code Modification - Linear Light: ToDisplay()
	// Code Modification - Vulkan Renderer Stage 7: fog between the eye and the surface. Slice z of the volume
	// holds the integral to the far side of froxel slice z, so a view distance at slice coordinate s reads
	// texel s - 1 (and fades in from no fog over the first slice).
	if ( parms.fog.w > 0.0 ) {
		float w = texelFetch( viewDepth, p, 0 ).r;
		float slices = parms.fog.z;
		float s = slices * log( max( w, parms.fog.x ) / parms.fog.x ) / log( parms.fog.y / parms.fog.x );
		vec2 uv = ( vec2( p ) + 0.5 ) / vec2( parms.renderSize );
		vec4 fog = textureLod( sampler3D( fogVolume, linearClamp ), vec3( uv, ( clamp( s, 1.0, slices ) - 0.5 ) / slices ), 0.0 );
		fog = mix( vec4( 0.0, 0.0, 0.0, 1.0 ), fog, clamp( s, 0.0, 1.0 ) );
		c = c * fog.a + fog.rgb;
	}
	// End of Code Modification - Vulkan Renderer Stage 7
	if ( parms.mode != 0u ) {
		ivec2 q = min( p / 2, ( parms.renderSize + 1 ) / 2 - 1 );
		c = vec3( parms.mode == 1u ? texelFetch( ssdo, q, 0 ).a : texelFetch( ambientOcclusion, q, 0 ).r );
	}
	// Code Modification - Vulkan Renderer Stage 9: the window framebuffer is RGBA16F; without the post chain
	// the values are clamped like the GL path did, with it they stay HDR for the tone map
	outColor = vec4( ( parms.hdr & 1u ) != 0u ? max( c, vec3( 0.0 ) ) : clamp( c, 0.0, 1.0 ), 1.0 );
	// End of Code Modification - Vulkan Renderer Stage 9
}
// End of Code Modification - Vulkan Renderer Stage 5
