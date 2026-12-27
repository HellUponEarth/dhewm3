// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer: Dear ImGui.
layout( location = 0 ) in vec2 inPosition;
layout( location = 1 ) in vec2 inUV;
layout( location = 2 ) in vec4 inColor;

layout( push_constant ) uniform ImGuiParms {
	vec4	scaleTranslate;		// xy = scale, zw = translate
	ivec4	texInfo;			// x = table slot, y = sampler
} pc;

layout( location = 0 ) out vec2 outUV;
layout( location = 1 ) out vec4 outColor;

void main() {
	outUV = inUV;
	outColor = inColor;
	gl_Position = vec4( inPosition * pc.scaleTranslate.xy + pc.scaleTranslate.zw, 0.0, 1.0 );
}
// End of Code Modification - Vulkan Renderer
