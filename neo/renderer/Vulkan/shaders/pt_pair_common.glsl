// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Paired path reuse (r_vkPTReusePaired), what its two passes share. Written from the paper, not from its code:
//   Daqi Lin, Markus Kettunen, Chris Wyman: "ReSTIR PT Enhanced: Algorithmic Advances for Faster and More Robust ReSTIR Path
//   Tracing", Proc. ACM Comput. Graph. Interact. Tech. 9, 1 (2026), section 3.
//
// A cell that takes a path from a neighbor has to move that path to its own surface, and its own path to the neighbor's to
// know how much the neighbor could have found it. When A reuses from B and B from A, both need the same two moves. So the
// cells are paired by tables (vk_pathtracer.cpp makes them, VK_PT_MakeLinks) and each move is made once: pt_pair_shift.comp
// moves every cell's path to its partners and keeps what they would see, pt_pair_resolve.comp reads both directions.
//
// Needs pt_reuse_common.glsl and curGuide.

layout( std430, set = 0, binding = 35 ) readonly buffer PairLinks { uint pairLinks[]; };

const float PAIR_MAX_STRETCH	= 50.0;		// a move that changes the density of the paths more than this is no move
const uint PAIR_NO_PARTNER		= 0x8080u;	// an entry of pairLinks: x + 128 | ( y + 128 ) << 8

// a cell's path moved to one partner, as that partner sees it. In pairData: 3 values a partner, then the cell's own target
struct Moved {
	vec3	light;		// like Shifted.light
	float	jacobian;	// 0: it can't be moved there
	float	dist;		// from the partner to the path's first hit
	float	target;		// at the partner
	bool	specular;
};

/*
====================
PairSlot

	Where a cell's values for partner k start in pairData; k == pt.pair.y: its own target
====================
*/
uint PairSlot( uint cellIndex, int k ) {
	return cellIndex * ( pt.pair.y * 3u + 1u ) + uint( k ) * 3u;
}

/*
====================
PackRGB9E5

	Three positive numbers in 32 bits, 9 bits each and one exponent
====================
*/
uint PackRGB9E5( vec3 c ) {
	c = clamp( c, vec3( 0.0 ), vec3( 65408.0 ) );
	float most = max( c.r, max( c.g, c.b ) );
	int e = max( -16, int( floor( log2( max( most, 1e-30 ) ) ) ) ) + 16;
	float unit = exp2( float( e - 24 ) );
	if ( floor( most / unit + 0.5 ) >= 512.0 ) {
		unit *= 2.0;
		e++;
	}
	uvec3 q = uvec3( floor( c / unit + 0.5 ) );
	return q.r | ( q.g << 9u ) | ( q.b << 18u ) | ( uint( e ) << 27u );
}

/*
====================
UnpackRGB9E5
====================
*/
vec3 UnpackRGB9E5( uint v ) {
	return vec3( v & 0x1ffu, ( v >> 9u ) & 0x1ffu, ( v >> 18u ) & 0x1ffu ) * exp2( float( v >> 27u ) - 24.0 );
}

/*
====================
SameSurface

	Two cells may share paths. Both ask the same question and get the same answer, or they wouldn't agree on being a pair.
====================
*/
bool SameSurface( vec4 a, vec4 b ) {
	return a.z > 0.0 && b.z > 0.0 && abs( a.z - b.z ) <= 0.1 * min( a.z, b.z ) && dot( OctDecode( a.xy ), OctDecode( b.xy ) ) >= 0.9;
}

/*
====================
Partner

	Partner k of a cell. A table is laid over the screen like a tile, turned and moved anew every frame; an entry is the step
	to the partner, and the partner's entry is the step back.
====================
*/
bool Partner( ivec2 cell, int k, vec4 guide, out ivec2 q ) {
	uvec4 link = pt.links[k];
	int size = int( link.y );
	bool swap = ( link.w & 1u ) != 0u;
	ivec2 flip = ivec2( ( link.w & 2u ) != 0u ? -1 : 1, ( link.w & 4u ) != 0u ? -1 : 1 );
	ivec2 u = cell + ivec2( link.z & 0xffffu, link.z >> 16u );
	ivec2 p = ( ( swap ? u.yx : u ) * flip + size * 4096 ) % size;	// % wants positive numbers
	uint entry = pairLinks[link.x + uint( p.y * size + p.x )];
	ivec2 step = ( ivec2( entry & 0xffu, ( entry >> 8u ) & 0xffu ) - 128 ) * flip;
	q = cell + ( swap ? step.yx : step );
	if ( entry == PAIR_NO_PARTNER || any( lessThan( q, ivec2( 0 ) ) ) || any( greaterThanEqual( q, GridSize() ) ) ) {
		return false;
	}
	return SameSurface( guide, texelFetch( curGuide, GridPixel( q ), 0 ) );
}
