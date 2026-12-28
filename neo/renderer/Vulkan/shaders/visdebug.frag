// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer: r_vkShowVisBuffer: visibility buffer IDs as colors. 1 colors
// clusters, 2 triangles, 3 instances; empty pixels stay as they were.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require

#include "visbuffer_common.glsl"

layout( set = 0, binding = 9 ) readonly buffer Clusters { Cluster clusters[]; };
layout( set = 0, binding = 11 ) uniform utexture2D ids;

layout( push_constant ) uniform DebugParms {
	ivec4	viewport;		// x, y, width, height of the view in the window framebuffer (top down)
	uint	mode;
} parms;

layout( location = 0 ) in vec2 inUV;
layout( location = 0 ) out vec4 outColor;

vec3 HashColor( uint x ) {
	x ^= x >> 16u; x *= 0x7feb352du; x ^= x >> 15u; x *= 0x846ca68bu; x ^= x >> 16u;
	return vec3( float( x & 0xffu ), float( ( x >> 8u ) & 0xffu ), float( ( x >> 16u ) & 0xffu ) ) / 255.0;
}

void main() {
	vec2 local = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( local, vec2( 0.0 ) ) ) || any( greaterThanEqual( local, vec2( 1.0 ) ) ) ) {
		discard;
	}
	uint id = texelFetch( ids, ivec2( local * view.renderSize.xy ), 0 ).r;
	if ( id == VIS_EMPTY ) {
		discard;
	}
	uint entry = id >> VIS_TRI_BITS;
	uint key = entry;
	if ( parms.mode == 2u ) {
		key = id;
	} else if ( parms.mode == 3u ) {
		key = clusters[entry].instance;
	}
	outColor = vec4( HashColor( key + 1u ), 1.0 );
}
// End of Code Modification - Vulkan Renderer
