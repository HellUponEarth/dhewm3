// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// per draw constants of the glass pass (std140). Mirrors vkGlassUniforms_t in
// vk_glass.cpp. Binding 259: 256-258 are the lighting, GI and reflection constants of the view.

layout( set = 0, binding = 259, std140 ) uniform GlassBlock {
	mat4	mvp;				// OpenGL clip space (VK_Backend_SurfaceMVP)
	vec4	clipPlane;			// object space, (0,0,0,1) when unused
	vec4	modelRows[3];		// object to world: xyz rotation / scale, w translation
	vec4	color;				// the material stage's color
	vec4	vertexColorScale;	// the vertex color is scaled and offset by the stage's vertex color mode
	vec4	vertexColorAdd;
	vec4	bumpMatrix[2];		// s, t rows
	vec4	params;				// x: reflectivity seen straight on, y: intensity, z: ray length, w: width of a pixel at distance 1
	uvec4	options;			// x: normal map code, y: GLASS_* bits, z: dirt map code, w: frame number (GLASS_SHARED)
	vec4	window;				// refraction, dirt, frost, width of the frosted edge
	vec4	copyRect;			// centers of the first and last pixel of the copied picture
	vec4	shine;				// xyz: VK_Look_Shine(), see KeepShine() in reflect_common.glsl, w: least share of the mirror image where a mask has no smudge
	vec4	sceneOffset;		// xy: the scene's top left pixel, zw: 1 / size of the copy
	vec4	dirtScale;			// x: tiles of the dirt map per unit
	vec4	diffuseMatrix[2];	// GLASS_SURFACE: s, t rows of the diffuse and the specular map, and their colors
	vec4	specularMatrix[2];
	vec4	diffuseColor;
	vec4	specularColor;
	uvec4	surface;			// x: diffuse map code, y: specular map code, z: SURFACE_HAS_* bits
} glass;

const uint GLASS_BUMP		= 1u;	// the material has a normal map
const uint GLASS_VOLUMES	= 2u;	// the irradiance volumes hold light
const uint GLASS_PROBES		= 4u;	// the reflection probes are valid for this view
const uint GLASS_SCREEN		= 8u;	// take what is on screen from the lit image
const uint GLASS_WINDOW		= 16u;	// draw what is behind the pane too: refraction, dirt, frosted edges
const uint GLASS_MASKED		= 32u;	// the picture's alpha scales the reflection
const uint GLASS_DIRTMAP	= 64u;	// dirt from a texture instead of computed dirt
const uint GLASS_SHARED		= 128u;	// 2x2 pixels split the rays
const uint GLASS_SURFACE		= 256u;	// not a pane: a see-through surface that lamps light gets its bounce light and mirror image

const uint SURFACE_HAS_DIFFUSE	= 1u;
const uint SURFACE_HAS_SPECULAR	= 2u;
