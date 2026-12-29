// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// virtual texture sampling and feedback for the material
// pass (material_eval.glsl). The includer declares textures2D / samplers (material_common.glsl) and a
// push constant block "parms" with vtCache, vtLayers, vtFeedbackWidth, vtFeedbackScale, vtLodBias, vtFlags.
// The addressing is the OpenGL path's (VirtualTexture.cpp). The page tables of all virtual textures share one buffer: per texture every level,
// level 0 first, rows top to bottom, one entry per page: slot x | slot y << 16, page x | ( page y | level << 12 ) << 16.
// The page coordinates are stored, so a lookup that lands on a coarser page addresses that page.
layout( std430, set = 0, binding = 16 ) readonly buffer VtTables { uvec2 vtTables[]; };
// requests, one texel per vtFeedbackScale^2 pixels: page x / y low bytes, high nibbles, level | texture << 4
// (0xff in the top byte = none, the buffer is cleared to that)
layout( std430, set = 0, binding = 391 ) writeonly buffer VtFeedback { uint vtFeedback[]; };

const uint VT_PAGE_SIZE = 128u;

/*
====================
VtPhysical

	physical cache coordinates of uv at a level of the page table
====================
*/
vec2 VtPhysical( uint base, uint pagesLog2, vec2 uv, uint level ) {
	uint first = 0u;
	uint w = 1u << pagesLog2;
	for ( uint l = 0u; l < level; l++ ) {
		first += w * w;
		w >>= 1u;
	}
	vec2 f = fract( uv );
	uvec2 page = min( uvec2( f * float( w ) ), uvec2( w - 1u ) );
	uvec2 e = vtTables[base + first + page.y * w + page.x];
	vec2 slot = vec2( float( e.x & 0xffffu ), float( e.x >> 16u ) );
	uint yLevel = e.y >> 16u;
	vec2 entryPage = vec2( float( e.y & 0xffffu ), float( yLevel & 4095u ) );
	float pagesAt = float( 1u << pagesLog2 ) / exp2( float( min( yLevel >> 12u, 14u ) ) );
	vec2 d = f * pagesAt - entryPage;
	// a page that wraps around the texture edge
	d -= pagesAt * step( 1.5, d );
	d += pagesAt * step( d, vec2( -0.5 ) );
	return slot * parms.vtCache.x + parms.vtCache.y + d * parms.vtCache.z;
}

/*
====================
VtFetch
====================
*/
vec4 VtFetch( uint code, vec2 p0, vec2 p1, float blend ) {
	uint slot = code & 0xffffffu;
	uint samplerIndex = min( code >> 24u, uint( NUM_SAMPLERS - 1 ) );
	vec4 a = textureLod( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), p0, 0.0 );
	vec4 b = textureLod( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), p1, 0.0 );
	return mix( a, b, blend );
}

/*
====================
ApplyVirtualTexture

	replaces the layers the virtual texture has; uv and its gradients are in the diffuse stage's space
====================
*/
void ApplyVirtualTexture( uint vtBase, uint vtInfo, vec4 diffuseColor, vec4 specularColor, ivec2 pixel, vec2 uv, vec2 dx, vec2 dy,
		inout vec4 diffuse, inout vec4 specular, inout vec3 local, inout vec4 orm, inout bool haveOrm ) {
	uint index = vtInfo & 15u;
	uint maxLevel = ( vtInfo >> 4u ) & 15u;
	uint layers = ( vtInfo >> 8u ) & 15u;
	uint pagesLog2 = ( vtInfo >> 12u ) & 15u;
	float texels = float( ( 1u << pagesLog2 ) * VT_PAGE_SIZE );
	vec2 tx = dx * texels, ty = dy * texels;
	float rawLod = 0.5 * log2( max( max( dot( tx, tx ), dot( ty, ty ) ), 1.0e-8 ) );
	float lod = clamp( rawLod + parms.vtLodBias, 0.0, float( maxLevel ) );
	float level0 = floor( lod );
	uint l0 = uint( level0 );
	vec2 p0 = VtPhysical( vtBase, pagesLog2, uv, l0 );
	vec2 p1 = VtPhysical( vtBase, pagesLog2, uv, min( l0 + 1u, maxLevel ) );
	float blend = ( lod - level0 ) * parms.vtCache.w;

	if ( ( layers & 1u ) != 0u ) {
		diffuse = VtFetch( parms.vtLayers.x, p0, p1, blend ) * diffuseColor;
	}
	if ( ( layers & 2u ) != 0u ) {
		local = VtFetch( parms.vtLayers.y, p0, p1, blend ).xyz * 2.0 - 1.0;	// x in red, unlike the bump images
	}
	if ( ( layers & 4u ) != 0u ) {
		specular = VtFetch( parms.vtLayers.z, p0, p1, blend ) * specularColor;
	}
	if ( ( layers & 8u ) != 0u ) {
		orm = VtFetch( parms.vtLayers.w, p0, p1, blend );
		haveOrm = true;
	}
	if ( ( parms.vtFlags & 2u ) != 0u ) {
		vec3 tint = vec3( mod( level0, 2.0 ), mod( floor( level0 / 2.0 ), 2.0 ), mod( floor( level0 / 4.0 ), 2.0 ) );
		diffuse.rgb *= mix( vec3( 1.0 ), tint * 0.75 + 0.25, 0.6 );
	}

	// the page this pixel wants; neighbours of one feedback texel race, any of them is fine
	if ( ( parms.vtFlags & 1u ) != 0u ) {
		uint pagesAt = ( 1u << pagesLog2 ) >> l0;
		uvec2 page = min( uvec2( fract( uv ) * float( pagesAt ) ), uvec2( pagesAt - 1u ) );
		uint packed = ( page.x & 255u ) | ( ( page.y & 255u ) << 8u ) | ( ( ( page.x >> 8u ) | ( ( page.y >> 8u ) << 4u ) ) << 16u )
			| ( ( l0 | ( index << 4u ) ) << 24u );
		uvec2 cell = uvec2( pixel ) / parms.vtFeedbackScale;
		vtFeedback[cell.y * parms.vtFeedbackWidth + cell.x] = packed;
	}
}
