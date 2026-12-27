// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 4: decal geometry, pulled from the GPU scene's vertex pools.
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"

layout( location = 0 ) out vec2 outST;
layout( location = 1 ) out vec4 outColor;
layout( location = 2 ) out vec3 outNormal;
layout( location = 3 ) out vec3 outTangent0;
layout( location = 4 ) out vec3 outTangent1;
layout( location = 5 ) out vec3 outWorld;	// Code Modification - Decal Distance: for the coplanar test

void main() {
	Instance inst = instances[parms.instance];
	Geometry geo = geometries[inst.geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uint vertexIndex = geo.firstVertex + GeometryIndex( dynamicPool, geo.firstIndex + uint( gl_VertexIndex ) );
	Vertex v = LoadVertex( dynamicPool, vertexIndex );
	// Code Modification - Decal Distance: the world position goes to decal.frag (was used inline)
	outWorld = TransformPoint( inst.model, v.position );
	gl_Position = view.viewProj * vec4( outWorld, 1.0 );
	// End of Code Modification - Decal Distance
	outST = v.st;
	outColor = v.color;
	outNormal = TransformVector( inst.model, v.normal );
	outTangent0 = TransformVector( inst.model, v.tangent0 );
	outTangent1 = TransformVector( inst.model, v.tangent1 );
}
// End of Code Modification - Vulkan Renderer Stage 4
