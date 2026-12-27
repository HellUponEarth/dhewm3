// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 9: the last post pass, drawn over the view's area of the window
// framebuffer at output resolution. A contrast adaptive sharpen (after AMD's CAS idea: less sharpening
// where the neighborhood already has strong contrast), film grain, and a small dither against banding.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "post_common.glsl"

layout( location = 0 ) in vec2 inUV;
layout( location = 0 ) out vec4 outColor;

layout( set = 0, binding = 0 ) uniform texture2D toned;	// tone mapped, output resolution

vec3 Fetch( ivec2 p ) {
	return texelFetch( toned, clamp( p, ivec2( 0 ), pc.outRect.zw - 1 ), 0 ).rgb;
}

void main() {
	// gl_FragCoord is in window framebuffer pixels (top down); the view starts at outRect.xy
	ivec2 p = ivec2( gl_FragCoord.xy ) - pc.outRect.xy;
	vec3 c = Fetch( p );

	if ( pc.film.y > 0.0 ) {
		vec3 n = Fetch( p + ivec2( 0, -1 ) );
		vec3 s = Fetch( p + ivec2( 0, 1 ) );
		vec3 w = Fetch( p + ivec2( -1, 0 ) );
		vec3 e = Fetch( p + ivec2( 1, 0 ) );
		vec3 mn = min( c, min( min( n, s ), min( w, e ) ) );
		vec3 mx = max( c, max( max( n, s ), max( w, e ) ) );
		// how much headroom is left before clipping, per channel
		vec3 amp = clamp( min( mn, 1.0 - mx ) / max( mx, vec3( 1e-4 ) ), 0.0, 1.0 );
		amp = sqrt( amp );
		vec3 wgt = -amp * mix( 0.125, 0.2, clamp( pc.film.y, 0.0, 1.0 ) );
		c = clamp( ( c + ( n + s + w + e ) * wgt ) / ( 1.0 + 4.0 * wgt ), 0.0, 1.0 );
	}

	float noise = PostNoise( vec2( p ), pc.film.z );
	if ( pc.film.x > 0.0 ) {
		// grain strongest in the mid tones
		float l = Luminance( c );
		c += ( noise - 0.5 ) * pc.film.x * 0.2 * ( 1.0 - abs( l * 2.0 - 1.0 ) );
	}
	// one 8 bit step of dither, for displays and screenshots that quantize
	c += ( noise - 0.5 ) / 255.0;
	outColor = vec4( clamp( c, 0.0, 1.0 ), 1.0 );
}
// End of Code Modification - Vulkan Renderer Stage 9
