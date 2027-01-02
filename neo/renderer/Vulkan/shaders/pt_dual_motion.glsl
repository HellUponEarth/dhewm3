// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// A second place to look for last frame's data of a surface that has just come into view (PT_DUAL).
// Needs lighting_common.glsl, viewDepth of pt_gbuffer.glsl and the texture "motion" (uv now - uv last frame).

/*
====================
DualPrevUv

	A surface that has just come out from behind something has no place in last frame's picture: where it was then, the thing
	in front was. The strip beside it, on the side the thing in front came from, was in view though, and as a rule it shows
	the same wall or floor. So: find the nearer thing around the pixel that moves away over it, and go back by its motion
	against the surface once more. Dual motion vectors of Zeng, Liu, Yang, Wang and Yan 2021, "Temporally Reliable
	Motion Vectors for Real-time Ray Tracing", put to temporal reuse as in Lin, Kettunen and Wyman 2026, "ReSTIR PT Enhanced",
	section 6.4. Written from the papers.

	What is found there still has to pass the caller's test for the same surface. Up to 40 texels are read, only for
	pixels whose own place in last frame's picture shows something else.
====================
*/
bool DualPrevUv( ivec2 pixel, float depth, out vec2 uv ) {
	const ivec2 directions[8] = ivec2[8]( ivec2( 1, 0 ), ivec2( -1, 0 ), ivec2( 0, 1 ), ivec2( 0, -1 ), ivec2( 1, 1 ), ivec2( -1, 1 ), ivec2( 1, -1 ), ivec2( -1, -1 ) );
	const int steps[5] = int[5]( 1, 3, 6, 12, 24 );
	vec2 own = texelFetch( motion, pixel, 0 ).rg;
	ivec2 size = ivec2( lc.renderSize.xy );
	uv = vec2( 0.0 );
	for ( int s = 0; s < 5; s++ ) {
		for ( int d = 0; d < 8; d++ ) {
			ivec2 offset = directions[d] * steps[s];
			ivec2 q = pixel + offset;
			if ( any( lessThan( q, ivec2( 0 ) ) ) || any( greaterThanEqual( q, size ) ) ) {
				continue;
			}
			float w = texelFetch( viewDepth, q, 0 ).r;
			if ( w <= 0.0 || w > 0.9 * depth ) {
				continue;	// not in front
			}
			// in pixels: how the thing in front moved over the surface, which has to be away from this pixel and far
			// enough to have uncovered it
			vec2 moved = ( texelFetch( motion, q, 0 ).rg - own ) * lc.renderSize.xy;
			float along = dot( moved, vec2( offset ) );
			if ( along <= 0.0 || dot( moved, moved ) < 0.25 || along * along < 0.25 * dot( moved, moved ) * dot( vec2( offset ), vec2( offset ) ) ) {
				continue;
			}
			uv = ( vec2( pixel ) + 0.5 - moved ) * lc.renderSize.zw - own;
			return true;
		}
	}
	return false;
}
