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

void main() {
	Instance inst = instances[parms.instance];
	Geometry geo = geometries[inst.geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uint vertexIndex = geo.firstVertex + GeometryIndex( dynamicPool, geo.firstIndex + uint( gl_VertexIndex ) );
	Vertex v = LoadVertex( dynamicPool, vertexIndex );
	gl_Position = view.viewProj * vec4( TransformPoint( inst.model, v.position ), 1.0 );
	outST = v.st;
	outColor = v.color;
	outNormal = TransformVector( inst.model, v.normal );
	outTangent0 = TransformVector( inst.model, v.tangent0 );
	outTangent1 = TransformVector( inst.model, v.tangent1 );
}
// End of Code Modification - Vulkan Renderer Stage 4
