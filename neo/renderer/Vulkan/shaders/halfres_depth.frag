// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Half Resolution Particles: one depth per 2x2 pixels for the half resolution layer. The nearest and
// the farthest of the four take turns in a checkerboard, so thin things in front of smoke and the gaps between them both
// keep a sample that the composite can pick.
#extension GL_EXT_samplerless_texture_functions : require

layout( set = 0, binding = 0 ) uniform texture2D fullDepth;
layout( set = 0, binding = 1 ) uniform texture2D unusedLayer;
layout( set = 0, binding = 2 ) uniform texture2D unusedDepth;

layout( location = 0 ) out float outDepth;

void main() {
	ivec2 p = ivec2( gl_FragCoord.xy );
	ivec2 last = textureSize( fullDepth, 0 ) - 1;
	vec4 d;
	for ( int i = 0; i < 4; i++ ) {
		d[i] = texelFetch( fullDepth, min( p * 2 + ivec2( i & 1, i >> 1 ), last ), 0 ).r;
	}
	bool farthest = ( ( p.x + p.y ) & 1 ) != 0;
	outDepth = farthest ? max( max( d.x, d.y ), max( d.z, d.w ) ) : min( min( d.x, d.y ), min( d.z, d.w ) );
}
// End of Code Modification - Half Resolution Particles
