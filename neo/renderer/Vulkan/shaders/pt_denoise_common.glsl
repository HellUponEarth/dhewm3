// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer Stage 10: what the denoiser passes share (our own ray reconstruction,
// after SVGF, Schied et al. 2017): the surface guide of a pixel for edge stopping. Needs pt_common.glsl.

layout( set = 0, binding = 33 ) uniform texture2D curGuide;	// octahedral normal, view distance (0: no surface)

struct Guide {
	vec3	n;
	float	w;
};

Guide LoadGuide( ivec2 pixel ) {
	vec4 g = texelFetch( curGuide, pixel, 0 );
	Guide r;
	r.w = g.z;
	r.n = g.z > 0.0 ? OctDecode( g.xy ) : vec3( 0.0, 0.0, 1.0 );
	return r;
}
// End of Code Modification - Vulkan Renderer Stage 10
