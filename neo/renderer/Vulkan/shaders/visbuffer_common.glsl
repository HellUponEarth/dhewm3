// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// bindings shared by the GPU-driven culling and visibility buffer
// shaders. NVRHI's Vulkan binding offsets: SRV 0+, samplers 128+, constant buffers 256+, UAV 384+.
#include "scene.glsl"

layout( set = 0, binding = 256, std140 ) uniform ViewBlock { ViewConstants view; };

layout( std430, set = 0, binding = 0 ) readonly buffer Instances { Instance instances[]; };
layout( std430, set = 0, binding = 1 ) readonly buffer Geometries { Geometry geometries[]; };
layout( std430, set = 0, binding = 2 ) readonly buffer Meshlets { Meshlet meshlets[]; };

// the cluster lists: opaque entries from 0, alpha tested ones from view.counts.y
// counters: [0] opaque total, [1] alpha total, [2] opaque after phase 1, [3] alpha after phase 1,
//           [4] instances visible this frame (statistics)
const uint COUNTER_TOTAL			= 0u;
const uint COUNTER_PHASE1			= 2u;
const uint COUNTER_VISIBLE			= 4u;

/*
====================
InstanceScale

	world space box of a sphere under an instance transform (uniform scale assumed by the radius)
====================
*/
float InstanceScale( const vec4 rows[3] ) {
	return max( length( vec3( rows[0].x, rows[1].x, rows[2].x ) ),
		max( length( vec3( rows[0].y, rows[1].y, rows[2].y ) ), length( vec3( rows[0].z, rows[1].z, rows[2].z ) ) ) );
}

/*
====================
BoxInFrustum

	a world space box against the frustum planes (normals point out)
====================
*/
bool BoxInFrustum( vec3 center, vec3 extents ) {
	for ( int i = 0; i < 5; i++ ) {
		vec4 p = view.frustum[i];
		if ( dot( p.xyz, center ) + p.w - dot( abs( p.xyz ), extents ) > 0.0 ) {
			return false;
		}
	}
	return true;
}
