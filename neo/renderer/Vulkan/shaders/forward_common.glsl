// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer Stage 6: per draw constants of the forward interaction pass (std140).
// Mirrors vkForwardUniforms_t in vk_forward.cpp. Everything is in the surface's object space, like the
// old renderer's interaction programs, except what the shadow rays need (world space).
#extension GL_GOOGLE_include_directive : require
#include "scene.glsl"

layout( set = 0, binding = 256, std140 ) uniform ForwardBlock {
	mat4	mvp;				// OpenGL clip space with the depth hacks (VK_Backend_SurfaceMVP)
	vec4	clipPlane;			// object space, (0,0,0,1) when unused
	vec4	modelRows[3];		// object to world: xyz rotation / scale, w translation
	vec4	localLightOrigin;
	vec4	localViewOrigin;
	vec4	globalLightOrigin;
	vec4	lightProject[4];	// s, t, q of the light image (texture matrix baked in), falloff s
	vec4	bumpMatrix[2];		// s, t rows: dot( row.xy, st ) + row.w
	vec4	diffuseMatrix[2];
	vec4	specularMatrix[2];
	vec4	diffuseColor;		// light color baked in
	vec4	specularColor;
	uvec4	textures0;			// light image, falloff, bump, diffuse: bindless slot | sampler << 24
	uvec4	textures1;			// specular, FORWARD_* flags, vertex color mode, unused
	vec4	shadow;				// x: bias, y: bias per view distance, z: light radius (soft shadows), w: frame
} fw;

const uint FORWARD_AMBIENT		= 1u;	// ambient light: no normal, no specular
const uint FORWARD_SHADOWS		= 2u;	// trace a shadow ray
const uint FORWARD_SPECULAR		= 4u;	// r_skipSpecular 0 and the light allows specular
const uint FORWARD_LINEAR			= 16u;	// Code Modification - Linear Light
const uint FORWARD_WORLD_SHADOWS	= 8u;	// Code Modification - Quake 4 Vulkan: only world geometry casts shadows

// Doom 3 normal maps keep x in alpha (RXGB)
vec3 DecodeNormalMapTexel( vec4 texel ) {
	return vec3( texel.a, texel.g, texel.b ) * 2.0 - 1.0;
}

const uint VERTEX_COLOR_IGNORE	= 0u;
const uint VERTEX_COLOR_MODULATE	= 1u;
const uint VERTEX_COLOR_INVERSE	= 2u;
// End of Code Modification - Vulkan Renderer Stage 6
