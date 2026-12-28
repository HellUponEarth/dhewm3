// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer: a triangle covering the viewport (present and copies).
layout( location = 0 ) out vec2 outUV;

void main() {
	vec2 uv = vec2( ( gl_VertexIndex << 1 ) & 2, gl_VertexIndex & 2 );
	outUV = uv;
	gl_Position = vec4( uv * 2.0 - 1.0, 0.0, 1.0 );
}
// End of Code Modification - Vulkan Renderer
