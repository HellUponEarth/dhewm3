// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer: visibility buffer of alpha tested surfaces (foliage, grates,
// fences): the opacity mask of the material's alpha tested stage decides coverage, like the old depth
// fill pass (alpha > reference passes). Slower than the opaque variant, so only perforated clusters use it.
#extension GL_EXT_mesh_shader : require
#extension GL_EXT_nonuniform_qualifier : require
// Code Modification - Alpha Textures
#extension GL_GOOGLE_include_directive : require
#include "alpha_test.glsl"
// End of Code Modification - Alpha Textures

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

layout( location = 0 ) perprimitiveEXT flat in uint inId;
layout( location = 1 ) perprimitiveEXT flat in uvec2 inAlpha;
layout( location = 2 ) in vec2 inTexCoord;
layout( location = 0 ) out uint outId;

void main() {
	uint slot = inAlpha.x & 0xffffffu;
	uint samplerIndex = inAlpha.x >> 24u;
	float alpha = texture( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), inTexCoord ).a;
	// Code Modification - Alpha Textures: keeps the average coverage of minified textures (alpha_test.glsl)
	float lod = textureQueryLod( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), inTexCoord ).y;
	if ( !AlphaTestPasses( alpha, uintBitsToFloat( inAlpha.y ), lod, inTexCoord, dFdx( inTexCoord ), dFdy( inTexCoord ) ) ) {
	// End of Code Modification - Alpha Textures
		discard;
	}
	outId = inId;
}
// End of Code Modification - Vulkan Renderer
