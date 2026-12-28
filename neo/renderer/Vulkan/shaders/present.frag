// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
#extension GL_EXT_samplerless_texture_functions : require
// Code Modification - Vulkan Renderer: the window framebuffer to the swapchain image, with r_brightness
// and r_gamma applied like the old renderer's r_gammaInShader 1 does.
layout( set = 0, binding = 0 ) uniform texture2D source;

layout( push_constant ) uniform PresentParms {
	ivec4	sourceSize;		// x, y = source size, z, w = target size
	vec4	gamma;			// xyz = brightness, w = 1 / gamma
} pc;

layout( location = 0 ) in vec2 inUV;
layout( location = 0 ) out vec4 outColor;

void main() {
	// the swapchain image can have a different size than the source (window resized, HighDPI)
	// gl_FragCoord is top-down like the source (see vk_local.h)
	ivec2 p = ivec2( gl_FragCoord.xy * vec2( pc.sourceSize.xy ) / vec2( pc.sourceSize.zw ) );
	p = clamp( p, ivec2( 0 ), pc.sourceSize.xy - 1 );
	vec4 c = texelFetch( source, p, 0 );
	vec3 rgb = clamp( c.rgb * pc.gamma.xyz, 0.0, 1.0 );
	outColor = vec4( pow( rgb, vec3( pc.gamma.w ) ), 1.0 );
}
// End of Code Modification - Vulkan Renderer
