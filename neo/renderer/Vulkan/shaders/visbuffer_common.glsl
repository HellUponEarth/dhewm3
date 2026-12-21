// Code Modification - Vulkan Renderer: bindings shared by the GPU-driven culling and visibility buffer
// shaders. NVRHI's Vulkan binding offsets: SRV 0+, samplers 128+, constant buffers 256+, UAV 384+.
#include "scene.glsl"

layout( set = 0, binding = 256, std140 ) uniform ViewBlock { ViewConstants view; };

layout( std430, set = 0, binding = 0 ) readonly buffer Instances { Instance instances[]; };
layout( std430, set = 0, binding = 1 ) readonly buffer Geometries { Geometry geometries[]; };
layout( std430, set = 0, binding = 2 ) readonly buffer Meshlets { Meshlet meshlets[]; };

// the cluster lists: opaque entries from 0, alpha tested ones from view.counts.y
// Code Modification - SilPOM: a third list of SilPOM clusters from 2 * view.counts.y. Each of its clusters
// is drawn by SILPOM_SPLIT mesh shader workgroups (every triangle becomes a prism of 6 vertexes and 7
// triangles, more than one workgroup may output).
// counters: [0..2] list totals, [3..5] list totals after phase 1 (phase 0's counts),
//           [6] instances visible this frame (statistics)
const uint VIS_LISTS				= 3u;
const uint COUNTER_TOTAL			= 0u;
const uint COUNTER_PHASE1			= 3u;
const uint COUNTER_VISIBLE			= 6u;
const uint LIST_SILPOM				= 2u;
const uint SILPOM_SPLIT				= 4u;
const uint SILPOM_TRIS				= 31u;	// triangles per workgroup: 31 * 4 >= 124 (a meshlet), 31 * 7 <= 256 primitives
// End of Code Modification - SilPOM

// world space box of a sphere under an instance transform (uniform scale assumed by the radius)
float InstanceScale( const vec4 rows[3] ) {
	return max( length( vec3( rows[0].x, rows[1].x, rows[2].x ) ),
		max( length( vec3( rows[0].y, rows[1].y, rows[2].y ) ), length( vec3( rows[0].z, rows[1].z, rows[2].z ) ) ) );
}

// a world space box against the frustum planes (normals point out)
bool BoxInFrustum( vec3 center, vec3 extents ) {
	for ( int i = 0; i < 5; i++ ) {
		vec4 p = view.frustum[i];
		if ( dot( p.xyz, center ) + p.w - dot( abs( p.xyz ), extents ) > 0.0 ) {
			return false;
		}
	}
	return true;
}
// End of Code Modification - Vulkan Renderer
