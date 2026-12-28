// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Depth Reuse: the visibility buffer's depth into the view's depth buffer, so that walls, props and
// monsters aren't rasterized a second time for the passes that follow (smoke, glass, decals, particles).
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "scene.glsl"

layout( std430, set = 0, binding = 0 ) readonly buffer Instances { Instance instances[]; };
layout( std430, set = 0, binding = 9 ) readonly buffer Clusters { Cluster clusters[]; };
layout( set = 0, binding = 11 ) uniform utexture2D ids;
layout( set = 0, binding = 12 ) uniform texture2D visDepth;

layout( push_constant ) uniform DepthParms {
	ivec4	viewport;		// x, y, width, height of the view in the window framebuffer (top down)
	ivec2	renderSize;
	ivec2	pad;
} parms;

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	ivec2 p = ivec2( f * vec2( parms.renderSize ) );
	uint id = texelFetch( ids, p, 0 ).r;
	if ( id == VIS_EMPTY ) {
		discard;
	}
	float d = texelFetch( visDepth, p, 0 ).r;
	// Surfaces that a later pass draws over with an equal depth test are still rasterized after this, with the same vertex
	// shader as that pass. Their depth goes 5% further away here so that they win, yet a pixel that only the simplified
	// mesh of the visibility buffer covers isn't left open.
	uint flags = instances[clusters[id >> VIS_TRI_BITS].instance].flags;
	if ( ( flags & INSTANCE_WEAPON ) != 0u ) {
		// The visibility buffer and the later passes squeeze the weapon's depth in different ways, so its values can't be
		// compared: copied, they lie in front of the gun, and its ammo counter and muzzle flash fail the depth test. The far
		// end of the weapon's range (see VK_DrawSurface) is behind the whole gun and still in front of the world.
		d = 0.5;
	} else if ( ( flags & INSTANCE_OWN_DEPTH ) != 0u ) {
		d = 1.0 - ( 1.0 - d ) * 0.95;
	} else {
		// Signs lie in the plane of their wall without a polygon offset and pass on equal depth, which only holds when both
		// come from the same rasterizer. So the wall moves back by 0.02 units, by the pixel that its simplified mesh may be
		// off (r_vkClusterLodPixels) and by the rounding of 24 bits; depth is about 1 - 3 / distance.
		float r = 1.0 - d;
		d = min( d + r * r * ( 0.02 / 3.0 ) + r * 0.0007 + 4.0 / 16777216.0, 1.0 );
	}
	gl_FragDepth = d;
}
// End of Code Modification - Depth Reuse
