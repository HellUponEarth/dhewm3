// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the alpha test of perforated surfaces (grates, fences, foliage), shared by the
// visibility buffer (visbuffer_alpha.frag) and the forward depth fill (stage.frag), which must agree about
// which pixels a surface covers.
//
// Why not just alpha > reference: the smaller mips of a texture hold the average alpha of many texels. A
// wire fence that is 17% wire averages to 0.17, below any usual reference, so the whole fence vanished
// a few meters away, and near that distance pixels switched on and off with every small camera move.
// Where the texture is minified the reference is spread around its value by a hash instead (after Wyman and
// McGuire, "Hashed Alpha Testing", 2017), so the share of covered pixels is the average alpha. The hash is
// anchored to the texture, not to the screen: it moves with the surface, and both passes get the same value. It
// stays the same every frame on purpose: with a noise that changes per frame the temporal anti-aliasing
// had 40% of a fence's pixels flickering in the test, against about 3% with a still one.
// Magnified textures keep Doom 3's exact test and its sharp edges.

// hash12 by David Hoskins, "Hash without Sine": https://www.shadertoy.com/view/4djSRW
// Copyright (c) 2014 David Hoskins, MIT license, see README.md

/*
====================
AlphaHash
====================
*/
float AlphaHash( vec2 p ) {
	vec3 p3 = fract( vec3( p.xyx ) * 0.1031 );
	p3 += dot( p3, p3.yzx + 33.33 );
	return fract( ( p3.x + p3.y ) * p3.z );
}

/*
====================
AlphaTestPasses

	lod: textureQueryLod().y, dx and dy: the texture coordinates' screen space derivatives
====================
*/
bool AlphaTestPasses( float alpha, float reference, float lod, vec2 uv, vec2 dx, vec2 dy ) {
	float minified = clamp( lod, 0.0, 1.0 );
	if ( minified <= 0.0 || reference <= 0.0 || reference >= 1.0 ) {
		return alpha > reference;
	}
	// one hash cell per one to two pixels along each texture axis (smaller cells alias and flicker more), in
	// power of two sizes so that cells stay put while the distance changes
	vec2 footprint = max( sqrt( dx * dx + dy * dy ), vec2( 1e-6 ) );
	vec2 cell = floor( uv * exp2( floor( -log2( footprint ) - 0.5 ) ) );
	// the hash spread over (0, 1) with its middle at the reference: solid texels never get holes and empty
	// ones never get dots, whatever the material's reference is
	float h = clamp( AlphaHash( cell ), 0.004, 0.996 );
	float spread = h < 0.5 ? 2.0 * h * reference : reference + ( 2.0 * h - 1.0 ) * ( 1.0 - reference );
	return alpha > mix( reference, spread, minified );
}

/*
====================
StrandCover

	st.x of a ribbon of strand hair: which strand (of 4096) and how much of the ribbon is hair
====================
*/
float StrandCover( float s, out float strand ) {
	strand = floor( s );
	return clamp( ( s - strand - 0.01 ) / 0.98, 0.0, 1.0 );
}

/*
====================
StrandPasses

	A hair that fills a fifth of its ribbon may take a fifth of the ribbon's pixels. Cutting every hair into dashes does
	that, but up close each dash reads as a bead and short hair turns into wool. So one hair in five is drawn whole and the
	others are left out: which ones is fixed to the strand, so nothing flickers, and as a hair gets thinner towards its tip
	it ends where it falls under its own number, each at another length. The hairs behind show through the ones left out.
====================
*/
bool StrandPasses( vec2 st ) {
	float strand;
	float cover = StrandCover( st.x, strand );
	return cover >= 0.999 || AlphaHash( vec2( strand * 0.37, strand * 1.61 ) ) < cover;
}

/*
====================
HairPasses

	Dots would make hair look like felt. Its strips lie over each other in many layers, so nothing vanishes when the strands
	of one run together: the reference only sinks a little, which makes up for the thin ones
====================
*/
bool HairPasses( float alpha, float reference, float lod ) {
	return alpha > reference / ( 1.0 + 0.3 * max( lod, 0.0 ) );
}
