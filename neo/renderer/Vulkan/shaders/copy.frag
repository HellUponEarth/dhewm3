// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
#extension GL_EXT_samplerless_texture_functions : require
// Code Modification - Vulkan Renderer: glCopyTexSubImage2D. The source is a top-down render target, the
// destination keeps OpenGL's row order (row 0 = bottom of the copied rectangle), see vk_local.h.
layout( set = 0, binding = 0 ) uniform texture2D source;

layout( push_constant ) uniform CopyParms {
	ivec4	rect;			// x, y = destination origin, z, w = source origin (OpenGL, bottom left)
	ivec4	sourceSize;		// x, y = size of the source
} pc;

layout( location = 0 ) in vec2 inUV;
layout( location = 0 ) out vec4 outColor;

void main() {
	ivec2 d = ivec2( gl_FragCoord.xy ) - pc.rect.xy;
	ivec2 s = ivec2( pc.rect.z + d.x, pc.sourceSize.y - 1 - ( pc.rect.w + d.y ) );
	s = clamp( s, ivec2( 0 ), pc.sourceSize.xy - 1 );
	outColor = texelFetch( source, s, 0 );
}
// End of Code Modification - Vulkan Renderer
