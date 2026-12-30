// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// screen tiles of the material passes. Every 8x8 pixel tile
// of the visibility buffer is put into the list of each material type it contains, with its variable
// rate (VRCS) shading rate; one indirect dispatch per type then shades only its own tiles.
const uint TILE_SIZE				= 8u;
const uint MATERIAL_TYPE_LIT		= 0u;	// interaction stages: albedo, normal map, specular, PBR
const uint MATERIAL_TYPE_UNLIT		= 1u;	// ambient stages only: emissive
const uint NUM_MATERIAL_TYPES		= 2u;

/*
====================
PackTile

	List entry: tile x | tile y << 12 | ( rate x - 1 ) << 24 | ( rate y - 1 ) << 25
====================
*/
uint PackTile( uvec2 tile, uvec2 rate ) {
	return tile.x | ( tile.y << 12u ) | ( ( rate.x - 1u ) << 24u ) | ( ( rate.y - 1u ) << 25u );
}

/*
====================
UnpackTile
====================
*/
void UnpackTile( uint entry, out uvec2 tile, out uvec2 rate ) {
	tile = uvec2( entry & 0xfffu, ( entry >> 12u ) & 0xfffu );
	rate = uvec2( ( ( entry >> 24u ) & 1u ) + 1u, ( ( entry >> 25u ) & 1u ) + 1u );
}

/*
====================
MaterialType
====================
*/
uint MaterialType( Surface s ) {
	return ( s.flags & SURFACE_LIT ) != 0u ? MATERIAL_TYPE_LIT : MATERIAL_TYPE_UNLIT;
}
