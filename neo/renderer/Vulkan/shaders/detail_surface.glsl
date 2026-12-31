// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the fine texture that shows up close (renderer/DetailTextures.h). A wall's own texture has a
// few texels per unit of the world; with the eye a hand's width away each of them covers many pixels and the surface turns
// into a smooth blur. A second picture, repeated many times over the same surface, carries what the material looks like at
// that distance, and is blended in as the eye comes near:
//		r, g	tilt of the normal, added to the normal map's
//		b		shade, the base colour is multiplied by it (0.5 = unchanged, so the mean brightness stays)
//		a		roughness offset (0.5 = unchanged)
// It fades by how many of its own texels a pixel covers, not by distance: that is right at every resolution and field of
// view, under the upscaler and in a coarse VRCS group, and far surfaces never read the texture at all.
// Included by material_eval.glsl; needs SampleTexture.

const float DETAIL_FADE_NEAR = 0.0;	// MIP level of the detail picture at which all of it shows: a texel per pixel
const float DETAIL_FADE_FAR = 2.0;		// ... and from which none does: there its texels are a quarter of a pixel

/*
====================
ApplyDetail

	uv, dx, dy: the base texture's coordinates and their change per pixel. Returns what to add to the roughness.
====================
*/
float ApplyDetail( uint texture, uint detail, vec2 uv, vec2 dx, vec2 dy, inout vec3 local, inout vec4 diffuse, inout vec4 specular ) {
	if ( detail == 0u ) {
		return 0.0;
	}
	float scale = exp2( ( float( detail >> 24u ) - 128.0 ) * 0.125 );
	uv *= scale;
	dx *= scale;
	dy *= scale;
	// along the longer axis of the pixel's footprint: at a grazing angle the detail goes before it can shimmer
	vec2 size = vec2( textureSize( textures2D[nonuniformEXT( texture & 0xffffffu )], 0 ) );
	vec2 tx = dx * size, ty = dy * size;
	float level = 0.5 * log2( max( max( dot( tx, tx ), dot( ty, ty ) ), 1.0e-12 ) );
	level -= ( float( ( detail >> 18u ) & 63u ) - 32.0 ) * 0.125;
	float fade = 1.0 - smoothstep( DETAIL_FADE_NEAR, DETAIL_FADE_FAR, level );
	if ( fade <= 0.0 ) {
		return 0.0;
	}
	vec4 d = SampleTexture( texture, uv, dx, dy );
	vec3 strength = vec3( detail & 63u, ( detail >> 6u ) & 63u, ( detail >> 12u ) & 63u ) * ( fade * 2.0 / 63.0 );
	// the tilts add up, as the slopes of two height fields do
	local = normalize( vec3( local.xy + ( d.rg * 2.0 - 1.0 ) * strength.x * max( local.z, 0.0 ), local.z ) );
	float shade = 1.0 + ( d.b * 2.0 - 1.0 ) * strength.y;
	diffuse.rgb *= shade;
	specular.rgb *= shade;
	return ( d.a * 2.0 - 1.0 ) * strength.z * 0.25;
}
