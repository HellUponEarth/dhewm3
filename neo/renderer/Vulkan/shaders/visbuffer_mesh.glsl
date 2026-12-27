// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer: the visibility buffer mesh shader. One workgroup draws one
// cluster: a meshoptimizer meshlet (<= 64 vertexes, <= 124 triangles) or a linear run of 64 triangles.
// Triangles that face away, are outside the view or cover no pixel center are culled here, so the
// rasterizer only sees what can be visible. Included by visbuffer.mesh and visbuffer_alpha.mesh
// (ALPHA_TESTED: also passes texture coordinates for the opacity mask).
#extension GL_EXT_mesh_shader : require
#extension GL_GOOGLE_include_directive : require

#include "visbuffer_common.glsl"

layout( local_size_x = 64 ) in;
layout( triangles, max_vertices = 192, max_primitives = 124 ) out;

// Code Modification - Vulkan Renderer Stage 6: one clip distance for the mirror plane of subviews
out gl_MeshPerVertexEXT {
	vec4	gl_Position;
	float	gl_ClipDistance[1];
} gl_MeshVerticesEXT[];
// End of Code Modification - Vulkan Renderer Stage 6

layout( std430, set = 0, binding = 3 ) readonly buffer MeshletVertices { uint meshletVertices[]; };
layout( std430, set = 0, binding = 4 ) readonly buffer MeshletTriangles { uint meshletTriangles[]; };
layout( std430, set = 0, binding = 5 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 6 ) readonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 7 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
layout( std430, set = 0, binding = 8 ) readonly buffer DynamicIndexes { uint dynamicIndexes[]; };
layout( std430, set = 0, binding = 9 ) readonly buffer Clusters { Cluster clusters[]; };
layout( std430, set = 0, binding = 10 ) readonly buffer Counters { uint counters[]; };

layout( push_constant ) uniform DrawParms {
	uint	phase;
	uint	list;			// 0 opaque, 1 alpha tested
} parms;

#include "vertex_format.glsl"	// Code Modification - Packed Vertexes

layout( location = 0 ) perprimitiveEXT flat out uint outId[];
#ifdef ALPHA_TESTED
layout( location = 1 ) perprimitiveEXT flat out uvec2 outAlpha[];	// texture | sampler << 24, reference bits
layout( location = 2 ) out vec2 outTexCoord[];
#endif

shared vec4 clipPositions[192];

float VertexFloat( bool dynamicPool, uint index ) {
	return dynamicPool ? dynamicVertices[index] : staticVertices[index];
}

uint GeometryIndex( bool dynamicPool, uint index ) {
	return dynamicPool ? dynamicIndexes[index] : staticIndexes[index];
}

void main() {
	uint group = gl_WorkGroupID.x + gl_WorkGroupID.y * 65535u;
	uint first = parms.phase == 0u ? 0u : counters[COUNTER_PHASE1 + parms.list];
	uint last = parms.phase == 0u ? counters[COUNTER_PHASE1 + parms.list] : min( counters[COUNTER_TOTAL + parms.list], view.counts.y );
	if ( first + group >= last ) {
		SetMeshOutputsEXT( 0u, 0u );
		return;
	}
	uint entry = parms.list * view.counts.y + first + group;
	Cluster cluster = clusters[entry];
	Instance inst = instances[cluster.instance];
	Geometry geo = geometries[inst.geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	bool linear = ( geo.flags & GEOMETRY_LINEAR ) != 0u;

	uint numVerts, numTris;
	Meshlet m;
	uint firstTri = 0u;
	if ( linear ) {
		firstTri = cluster.meshlet * LINEAR_TRIS;
		numTris = min( LINEAR_TRIS, geo.numIndexes / 3u - firstTri );
		numVerts = numTris * 3u;
	} else {
		m = meshlets[geo.firstMeshlet + cluster.meshlet];
		numVerts = m.vertexCount;
		numTris = m.triangleCount;
	}
	SetMeshOutputsEXT( numVerts, numTris );

	bool weapon = ( inst.flags & INSTANCE_WEAPON ) != 0u;
	for ( uint v = gl_LocalInvocationIndex; v < numVerts; v += 64u ) {
		uint local = linear ? GeometryIndex( dynamicPool, geo.firstIndex + firstTri * 3u + v ) : meshletVertices[m.vertexOffset + v];
		uint base = ( geo.firstVertex + local ) * SCENE_VERTEX_WORDS;
		vec3 p = vec3( VertexFloat( dynamicPool, base ), VertexFloat( dynamicPool, base + 1u ), VertexFloat( dynamicPool, base + 2u ) );
		// Code Modification - Vulkan Renderer Stage 6: world position kept for the mirror clip plane
		vec3 world = TransformPoint( inst.model, p );
		vec4 clip = view.viewProj * vec4( world, 1.0 );
		gl_MeshVerticesEXT[v].gl_ClipDistance[0] = dot( vec4( world, 1.0 ), view.clipPlane );
		// End of Code Modification - Vulkan Renderer Stage 6
		if ( weapon ) {
			clip.z *= 0.5;		// the weapon depth hack: depth range [0, 0.5], always in front of the world
			clip.xy *= view.hzbSize.w;	// Code Modification - Weapon FOV: the weapon's own field of view
		}
		// Code Modification - Vulkan Renderer Polygon Offset Fix: the old renderer's r_offsetUnits -600 on a 24 bit depth buffer,
		// as a constant depth bias (0..1 depth, so it scales with w in clip space)
		if ( ( inst.flags & INSTANCE_POLYGON_OFFSET ) != 0u ) {
			clip.z -= 600.0 / 16777216.0 * clip.w;
		}
		// End of Code Modification - Vulkan Renderer Polygon Offset Fix
		gl_MeshVerticesEXT[v].gl_Position = clip;
		clipPositions[v] = clip;
#ifdef ALPHA_TESTED
		// Code Modification - Alpha Textures: through the stage's texture matrix, like the material pass samples the diffuse
		// map. Without it a "scale 2, 2" fence was cut out with holes that didn't line up with its wires.
		outTexCoord[v] = TransformAlphaST( inst.alphaMatrix, vec2( VertexFloat( dynamicPool, base + 3u ), VertexFloat( dynamicPool, base + 4u ) ) );
		// End of Code Modification - Alpha Textures
#endif
	}
	barrier();

	bool twoSided = ( inst.flags & INSTANCE_TWO_SIDED ) != 0u;
	bool backSided = ( inst.flags & INSTANCE_BACK_SIDED ) != 0u;
	// Code Modification - Vulkan Renderer Stage 6: a mirrored view sees the back of the front faces on screen
	if ( ( view.counts.w & VIS_FLAG_MIRROR ) != 0u ) {
		backSided = !backSided;
	}
	// End of Code Modification - Vulkan Renderer Stage 6
	for ( uint t = gl_LocalInvocationIndex; t < numTris; t += 64u ) {
		uvec3 tri;
		if ( linear ) {
			tri = uvec3( t * 3u, t * 3u + 1u, t * 3u + 2u );
		} else {
			uint packed = meshletTriangles[m.triangleOffset + t];
			tri = uvec3( packed & 0xffu, ( packed >> 8u ) & 0xffu, ( packed >> 16u ) & 0xffu );
		}
		gl_PrimitiveTriangleIndicesEXT[t] = tri;
		outId[t] = ( entry << VIS_TRI_BITS ) | t;
#ifdef ALPHA_TESTED
		outAlpha[t] = uvec2( inst.alphaTexture, floatBitsToUint( inst.alphaRef ) );
#endif

		vec4 c0 = clipPositions[tri.x], c1 = clipPositions[tri.y], c2 = clipPositions[tri.z];
		bool cull = false;
		// outside one clip plane with all three vertexes
		cull = cull || ( c0.x > c0.w && c1.x > c1.w && c2.x > c2.w ) || ( c0.x < -c0.w && c1.x < -c1.w && c2.x < -c2.w );
		cull = cull || ( c0.y > c0.w && c1.y > c1.w && c2.y > c2.w ) || ( c0.y < -c0.w && c1.y < -c1.w && c2.y < -c2.w );
		if ( !cull && c0.w > 0.0 && c1.w > 0.0 && c2.w > 0.0 ) {
			vec2 p0 = c0.xy / c0.w, p1 = c1.xy / c1.w, p2 = c2.xy / c2.w;
			// clip y up: front sided Doom 3 triangles are clockwise on screen (negative area)
			float area = ( p1.x - p0.x ) * ( p2.y - p0.y ) - ( p1.y - p0.y ) * ( p2.x - p0.x );
			if ( !twoSided ) {
				cull = backSided ? ( area < 0.0 ) : ( area > 0.0 );
			}
			// covers no pixel center: the bounds round to the same pixel edge on an axis
			vec2 s0 = ( p0 * 0.5 + 0.5 ) * view.renderSize.xy;
			vec2 s1 = ( p1 * 0.5 + 0.5 ) * view.renderSize.xy;
			vec2 s2 = ( p2 * 0.5 + 0.5 ) * view.renderSize.xy;
			vec2 lo = min( s0, min( s1, s2 ) ), hi = max( s0, max( s1, s2 ) );
			if ( any( equal( round( lo ), round( hi ) ) ) ) {
				cull = true;
			}
		// Code Modification - Depth Reuse: the back of a wall that reaches behind the camera was drawn. The sign of the
		// determinant is that of the area above and needs no division by w.
		} else if ( !cull && !twoSided ) {
			float side = dot( cross( c0.xyw, c1.xyw ), c2.xyw );
			cull = backSided ? ( side < 0.0 ) : ( side > 0.0 );
		}
		// End of Code Modification - Depth Reuse
		// written as constants in a branch: Mesa's llvmpipe (LLVM 20) fails to compile the direct
		// assignment of the computed bool ("Cannot emit physreg copy instruction"); same result elsewhere
		if ( cull ) {
			gl_MeshPrimitivesEXT[t].gl_CullPrimitiveEXT = true;
		} else {
			gl_MeshPrimitivesEXT[t].gl_CullPrimitiveEXT = false;
		}
	}
}
// End of Code Modification - Vulkan Renderer
