// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer: Dear ImGui (textures come from the bindless table).
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#include "hdr_common.glsl"

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

layout( push_constant ) uniform ImGuiParms {
	vec4	scaleTranslate;
	ivec4	texInfo;
} pc;

layout( location = 0 ) in vec2 inUV;
layout( location = 1 ) in vec4 inColor;
layout( location = 0 ) out vec4 outColor;

void main() {
	outColor = inColor * texture( sampler2D( textures2D[pc.texInfo.x], samplers[pc.texInfo.y] ), inUV );
	// Code Modification - HDR Output: menus are drawn onto the monitor's image, z = output mode, w = paper white in nits
	if ( pc.texInfo.z > 0 ) {
		outColor.rgb = HdrEncode( pow( outColor.rgb, vec3( 2.2 ) ) * float( pc.texInfo.w ), float( pc.texInfo.z ) );
	}
	// End of Code Modification - HDR Output
}
// End of Code Modification - Vulkan Renderer
