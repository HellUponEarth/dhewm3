// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Glass Reflections: a glass surface in world space for glass_reflect.frag.
#extension GL_GOOGLE_include_directive : require
#include "glass_common.glsl"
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
layout( location = 6 ) out vec3 outLocal;
layout( location = 7 ) out vec3 outLocalNormal;

out gl_PerVertex {
	vec4 gl_Position;
	float gl_ClipDistance[1];
};

// framed pictures draw their reflection over their own depth, which stage.vert wrote: without this the driver may round
// the two differently, and the reflection flickers through the picture
invariant gl_Position;

vec3 ToWorld( vec3 v ) {
	return vec3( dot( glass.modelRows[0].xyz, v ), dot( glass.modelRows[1].xyz, v ), dot( glass.modelRows[2].xyz, v ) );
}

void main() {
	vec4 position = vec4( inPosition, 1.0 );
	// the same expression as the other passes over the visibility buffer's depth, so equal depths stay equal
	gl_Position = glass.mvp * position;
	gl_Position.z = ( gl_Position.z + gl_Position.w ) * 0.5;
	gl_ClipDistance[0] = dot( position, glass.clipPlane );
	outPosition = vec3( dot( glass.modelRows[0], position ), dot( glass.modelRows[1], position ), dot( glass.modelRows[2], position ) );
	outLocal = inPosition;
	outLocalNormal = InputDirection( inNormal );
	outTexCoord = inTexCoord;
	outNormal = ToWorld( InputDirection( inNormal ) );
	outTangent = ToWorld( InputDirection( inTangent ) );
	outBinormal = ToWorld( InputDirection( inBinormal ) );
	outColor = ( inColor * glass.vertexColorScale + glass.vertexColorAdd ) * glass.color;
}
// End of Code Modification - Glass Reflections
