// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VISOR_FROST_GLSL
#define VISOR_FROST_GLSL
// Ice and fogging on the visor, for post_visor.comp. How much of each there is comes from the room the player
// stands in (r_vkVisorFrost, r_vkVisorMist, written by renderer/RoomTemperature.cpp); this file only knows how they look.
// Both are given in q: view heights from the middle of the view, so they keep their shape at every aspect ratio.

#include "math.glsl"

const float FROST_REACH		= 0.3;		// how far in from the rim full frost grows, view heights
const float FROST_CELLS		= 60.0;		// crystals per view height
const float FROST_BEND		= 0.006;	// how far a crystal moves the picture behind it, view heights

/*
====================
VisorRandom

	Two numbers from 0 to 1 for a cell
====================
*/
vec2 VisorRandom( ivec2 cell ) {
	uint h = PcgHash( uint( cell.x ) * 0x9E3779B9u ^ PcgHash( uint( cell.y ) ) );
	return vec2( h & 0xFFFFu, h >> 16u ) * ( 1.0 / 65535.0 );
}

/*
====================
VisorCrystals

	The glass cut into crystals: every cell of a grid has one seed, and a point belongs to the nearest. Returns how near
	the border to the next crystal is (0 on it) and, in facet, two random numbers of the crystal the point is in.
====================
*/
float VisorCrystals( vec2 at, out vec2 facet ) {
	ivec2 cell = ivec2( floor( at ) );
	float nearest = 8.0, second = 8.0;
	facet = vec2( 0.0 );
	for ( int y = -1; y <= 1; y++ ) {
		for ( int x = -1; x <= 1; x++ ) {
			ivec2 c = cell + ivec2( x, y );
			vec2 r = VisorRandom( c );
			// long thin crystals: the seeds are spread wide across, hardly along
			float d = length( ( vec2( c ) + r - at ) * vec2( 1.0, 0.45 + 0.5 * r.x ) );
			if ( d < nearest ) {
				second = nearest;
				nearest = d;
				facet = r;
			} else if ( d < second ) {
				second = d;
			}
		}
	}
	return second - nearest;
}

/*
====================
VisorFrost

	amount 0..1: ice grows in from the rim in needles, the middle stays open the longest. Returns how much ice covers
	the point; bend is how far the picture behind it moves, edge how bright the crystal's border catches the light.
====================
*/
float VisorFrost( vec2 q, float aspect, float amount, out vec2 bend, out float edge ) {
	bend = vec2( 0.0 );
	edge = 0.0;
	if ( amount <= 0.0 ) {
		return 0.0;
	}
	// distance to the nearest rim, rounded in the corners
	vec2 inside = vec2( aspect * 0.5, 0.5 ) - abs( q );
	float rim = min( inside.x, inside.y ) - 0.06 * exp( -8.0 * abs( inside.x - inside.y ) );
	// the needles point at the rim they grew from
	vec2 grow = inside.x < inside.y ? q.yx : q;
	vec2 facet;
	float border = VisorCrystals( grow * FROST_CELLS * vec2( 1.0, 0.5 ), facet );
	// each crystal has grown its own length
	float reach = amount * FROST_REACH * ( 0.6 + 0.8 * facet.y );
	// thick at the rim, thin and broken where it ends
	float cover = ( 1.0 - smoothstep( reach * 0.2, reach, rim ) ) * ( 0.75 + 0.25 * facet.x );
	bend = ( facet - 0.5 ) * 2.0 * FROST_BEND * cover;
	edge = ( 1.0 - smoothstep( 0.0, 0.1, border ) ) * cover * cover;
	return cover;
}

/*
====================
VisorMist

	amount 0..1: breath or steam on the glass. It gathers at the rim and closes in on the middle, and it is never even.
====================
*/
float VisorMist( vec2 q, float amount, float time ) {
	if ( amount <= 0.0 ) {
		return 0.0;
	}
	// two slow waves instead of a noise texture: breath comes and goes in patches
	float patches = 0.5 + 0.25 * sin( q.x * 5.1 + time * 0.31 ) * sin( q.y * 6.3 - time * 0.23 ) + 0.25 * sin( ( q.x + q.y ) * 9.7 + time * 0.17 );
	float open = mix( 0.75, -0.2, amount );		// radius of what is still clear
	return amount * smoothstep( open, open + 0.45, length( q ) + 0.12 * patches );
}

#endif
