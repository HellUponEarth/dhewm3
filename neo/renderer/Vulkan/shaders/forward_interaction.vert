// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 6: forward interaction of a translucent surface with one light
// stage (the old renderer's interaction vertex program): object space position, tangent frame and
// texture coordinates for the fragment shader.
#extension GL_GOOGLE_include_directive : require
#include "forward_common.glsl"
#include "vertex_format.glsl"	// Code Modification - Packed Vertexes

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec2 inTexCoord;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec4 inColor;
layout( location = 5 ) in vec3 inTangent;
layout( location = 6 ) in vec3 inBinormal;

layout( location = 0 ) out vec3 outPosition;
layout( location = 1 ) out vec2 outTexCoord;
layout( location = 2 ) out vec3 outNormal;
layout( location = 3 ) out vec3 outTangent;
layout( location = 4 ) out vec3 outBinormal;
layout( location = 5 ) out vec4 outColor;

out gl_PerVertex {
	vec4 gl_Position;
	float gl_ClipDistance[1];
};

void main() {
	vec4 position = vec4( inPosition, 1.0 );
	gl_Position = fw.mvp * position;
	// OpenGL's depth range [-1, 1] to Vulkan's [0, 1]
	gl_Position.z = ( gl_Position.z + gl_Position.w ) * 0.5;
	gl_ClipDistance[0] = dot( position, fw.clipPlane );
	outPosition = inPosition;
	outTexCoord = inTexCoord;
	outNormal = InputDirection( inNormal );
	outTangent = InputDirection( inTangent );
	outBinormal = InputDirection( inBinormal );
	outColor = inColor;
}
// End of Code Modification - Vulkan Renderer Stage 6
