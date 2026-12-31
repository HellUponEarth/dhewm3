// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// visibility buffer of alpha tested surfaces (foliage, grates,
// fences): the opacity mask of the material's alpha tested stage decides coverage, like the old depth
// fill pass (alpha > reference passes). Slower than the opaque variant, so only perforated clusters use it.
#extension GL_EXT_mesh_shader : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#include "alpha_test.glsl"

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

layout( location = 0 ) perprimitiveEXT flat in uint inId;
layout( location = 1 ) perprimitiveEXT flat in uvec2 inAlpha;
layout( location = 2 ) in vec2 inTexCoord;
layout( location = 0 ) out uint outId;

void main() {
	// ALPHA_STRANDS (visbuffer_mesh.glsl): a ribbon of strand hair. It is as wide as a pixel where the hair in it is
	// thinner, and the texture coordinate says what share of it is hair (strand_ribbons.comp).
	if ( ( inAlpha.x & 0x40000000u ) != 0u ) {
		if ( !StrandPasses( inTexCoord, fwidth( inTexCoord.y ) ) ) {
			discard;
		}
		outId = inId;
		return;
	}
	uint slot = inAlpha.x & 0xffffffu;
	uint samplerIndex = ( inAlpha.x >> 24u ) & 63u;
	float alpha = texture( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), inTexCoord ).a;
	// keeps the average coverage of minified textures (alpha_test.glsl)
	float lod = textureQueryLod( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), inTexCoord ).y;
	// ALPHA_HAIR (visbuffer_mesh.glsl)
	bool passes = ( inAlpha.x & 0x80000000u ) != 0u ? HairPasses( alpha, uintBitsToFloat( inAlpha.y ), lod )
		: AlphaTestPasses( alpha, uintBitsToFloat( inAlpha.y ), lod, inTexCoord, dFdx( inTexCoord ), dFdy( inTexCoord ) );
	if ( !passes ) {
		discard;
	}
	outId = inId;
}
