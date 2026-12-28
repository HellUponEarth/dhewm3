// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Half Resolution Particles: the half resolution layer over the picture. rgb is the light the layer
// adds, a the share of the picture that still shows through. Each pixel mixes the four layer pixels around it; those
// drawn against another depth (the other side of an edge) don't count, so smoke doesn't bleed over what stands in it.
#extension GL_EXT_samplerless_texture_functions : require

layout( set = 0, binding = 0 ) uniform texture2D fullDepth;
layout( set = 0, binding = 1 ) uniform texture2D layerColor;
layout( set = 0, binding = 2 ) uniform texture2D layerDepth;

layout( push_constant ) uniform HalfResParms {
	ivec4	rect;		// first and last layer pixel that was drawn
	vec4	projection;	// elements 10 and 14 of the projection matrix
} parms;

layout( location = 0 ) out vec4 outColor;

// the stored depth is (z_ndc + 1) / 2 of the Doom projection (see stage.frag)
float ViewDistance( float d ) {
	float denom = d * 2.0 - 1.0 + parms.projection.x;
	return denom < -1e-6 ? min( parms.projection.y / denom, 1e6 ) : 1e6;
}

void main() {
	float here = ViewDistance( texelFetch( fullDepth, ivec2( gl_FragCoord.xy ), 0 ).r );
	vec2 pos = gl_FragCoord.xy * 0.5 - 0.5;
	ivec2 base = ivec2( floor( pos ) );
	vec2 f = pos - vec2( base );
	vec4 sum = vec4( 0.0 );
	float weights = 0.0;
	for ( int i = 0; i < 4; i++ ) {
		ivec2 o = ivec2( i & 1, i >> 1 );
		ivec2 p = clamp( base + o, parms.rect.xy, parms.rect.zw );
		float there = ViewDistance( texelFetch( layerDepth, p, 0 ).r );
		float weight = ( o.x == 1 ? f.x : 1.0 - f.x ) * ( o.y == 1 ? f.y : 1.0 - f.y );
		// relative to the distance: a floor seen at a flat angle changes its depth from pixel to pixel too
		weight = weight / ( 0.02 + abs( there - here ) / here ) + 1e-5;
		sum += texelFetch( layerColor, p, 0 ) * weight;
		weights += weight;
	}
	outColor = sum / weights;
}
// End of Code Modification - Half Resolution Particles
