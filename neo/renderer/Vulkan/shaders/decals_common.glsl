// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Decals as boxes: what the passes share. The records are made by renderer/DecalVolumes.cpp, the passes are run by
// ../vk_decals.cpp, which has the C++ copies of these structures.
//
//  1. decals_cull.comp		each decal finds the blocks its box touches, and writes down (block, decal) pairs
//  2. decals_alloc.comp	each block with decals gets a place in the index list
//  3. decals_args.comp		how much work the next two have
//  4. decals_fill.comp		the pairs go into the list
//  5. decals_sort.comp		each block's part of the list by age, cut off at the limit
//  6. decals_apply.comp	each pixel looks through the list of its block and changes the G-buffer
//
// There are two grids of blocks. The one of the view has tiles of the screen, cut into slices that get thicker with the
// distance. The one of the world has cubes around the camera and serves the rays of the bounce light and the reflections.

struct DecalVolume {
	vec4	s;			// dot( row, vec4( p, 1 ) ) in the space of the receiver: inside when all three are in 0..1
	vec4	t;
	vec4	z;			// grows into the surface
	uint	info;		// material | DECAL_* | fade depth as unorm16 << 16
	int		startTime;
	uint	order;		// newer = larger
	uint	receiver;	// entity index + 1, 0 = the level
};

const uint DECAL_MATERIAL_MASK	= 255u;
const uint DECAL_PERSPECTIVE	= 256u;		// s and t are divided by z
const uint DECAL_BODY			= 512u;		// on the rest pose of an animated model, never fades with time
const uint DECAL_DRIES			= 1024u;	// this one does
const uint DECAL_WEAPON			= 2048u;	// on the player's gun
const uint DECAL_SOAKED			= 4096u;	// blood in the cloth of a body, see DecalShape()
const uint DECAL_BEAD			= 8192u;	// a drop on it
const uint DECAL_PATCH			= 16384u;	// with DECAL_SOAKED: a large one around a wound
const uint DECAL_POOL			= 32768u;	// blood on the floor, seen from above
const uint DECAL_FREE			= 0xffffffffu;

struct DecalBox {
	vec3	center;
	uint	space;
	vec4	axis[3];	// from the center to the middle of three sides
};

struct DecalMaterial {
	Surface	surface;
	vec4	start;		// colors at first and after the fade time
	vec4	end;
	int		stayTime;	// milliseconds
	int		fadeTime;
	uint	mode;		// DECALMODE_*
	uint	filterSource;	// DECALMODE_FILTER: 1 = the light that is left is one minus the texture
};

const uint DECALMODE_STACKED	= 0u;
const uint DECALMODE_JOINED		= 1u;
const uint DECALMODE_LIQUID		= 2u;
const uint DECALMODE_FILTER		= 3u;

struct DecalConstants {
	vec4	invRows[3];		// clip x, y and w to world space, see DecalPosition(); w: the matrix's own offsets
	uvec4	grid;			// tiles x, y, slices, most decals per block
	vec4	slices;			// distance where the second slice begins, slices per doubling, angle fade, unused
	uvec4	counts;			// slots, room for pairs, room in the index list, DECALS_* flags
	vec4	worldGrid;		// min corner, side of a cube
	uvec4	worldSize;		// cubes per side, most decals per cube, 0, 0
	int		time;
	float	joinDeepen;		// ApplyDecalLayer()
	float	liquidDeepen;
	float	liquidBody;
	float	liquidClear;
	float	liquidBend;		// how deep the floor seems to lie under blood, 0 = no refraction
	float	pad0, pad1;
};

const uint DECALS_HZB			= 1u;		// the view has a depth pyramid
const uint DECAL_TILE			= 32u;		// pixels

/*
====================
DecalSlice
====================
*/
uint DecalSlice( float w, DecalConstants dc ) {
	return uint( clamp( 1.0 + log2( max( w, 1e-3 ) / dc.slices.x ) * dc.slices.y, 0.0, float( dc.grid.z - 1u ) ) );
}

/*
====================
DecalSliceStart

	Where a slice begins
====================
*/
float DecalSliceStart( uint slice, DecalConstants dc ) {
	return slice == 0u ? 0.0 : dc.slices.x * exp2( ( float( slice ) - 1.0 ) / dc.slices.y );
}

/*
====================
DecalPosition
====================
*/
vec3 DecalPosition( vec2 ndc, float w, DecalConstants dc ) {
	vec3 r = vec3( ndc * w, w ) - vec3( dc.invRows[0].w, dc.invRows[1].w, dc.invRows[2].w );
	return vec3( dot( dc.invRows[0].xyz, r ), dot( dc.invRows[1].xyz, r ), dot( dc.invRows[2].xyz, r ) );
}

/*
====================
DecalHash
====================
*/
float DecalHash( vec2 p ) {
	uvec2 u = uvec2( ivec2( p ) ) * uvec2( 1597334673u, 3812015801u );
	return float( ( ( u.x ^ u.y ) * 1597334673u ) >> 8u ) / 16777215.0;
}

/*
====================
DecalNoise
====================
*/
float DecalNoise( vec2 p ) {
	vec2 c = floor( p ), f = p - c;
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( DecalHash( c ), DecalHash( c + vec2( 1.0, 0.0 ) ), f.x ), mix( DecalHash( c + vec2( 0.0, 1.0 ) ), DecalHash( c + 1.0 ), f.x ), f.y );
}

/*
====================
DecalShape

	Blood on clothes has no picture: a trail grows while the drop at its end runs, and a stretched picture would show it.
	The same goes for patches and pools, which get larger as a wound bleeds.
	thickness: a pool is shallow near its rim and deep in the middle, 1 for all others.
	soaked: how much blood is in the cloth. bead and pool: the thickness, slope gets the sides. p: the point, as in DecalColor()
====================
*/
float DecalShape( DecalVolume v, vec2 st, vec3 p, out vec2 slope, out float thickness ) {
	vec2 size = 1.0 / max( vec2( length( v.s.xyz ), length( v.t.xyz ) ), vec2( 1e-4 ) );	// units
	vec2 at = ( st - 0.5 ) * size;
	slope = vec2( 0.0 );
	thickness = 1.0;
	if ( ( v.info & DECAL_BEAD ) != 0u ) {
		// heavy at the lower end, thin where it came from
		vec2 q = vec2( ( st.x * 2.0 - 1.0 ) / mix( 0.45, 1.0, smoothstep( 0.0, 0.65, st.y ) ), st.y * 2.0 - 1.0 );
		float d = dot( q, q );
		slope = q * 0.8;
		return 1.0 - smoothstep( 0.75, 1.0, d );
	}
	if ( ( v.info & ( DECAL_PATCH | DECAL_POOL ) ) != 0u ) {
		// The noise is fixed to the skin or the floor, so the outline creeps on instead of swimming along
		vec2 q = vec2( dot( v.s.xyz, p ) * size.x, dot( v.t.xyz, p ) * size.y );
		vec2 round = at / ( 0.5 * size );
		float away = length( round );
		if ( ( v.info & DECAL_POOL ) != 0u ) {
			float edge = 0.62 + 0.36 * ( DecalNoise( q * 0.11 ) * 0.65 + DecalNoise( q * 0.37 ) * 0.35 );
			float rim = min( 1.4 / size.x, 0.4 );		// as thick at its end as liquid stands on a floor, whatever the size
			float h = 1.0 - smoothstep( edge - rim, edge, away );
			thickness = 1.0 - 0.7 * smoothstep( 0.35 * edge, edge, away );
			slope = away > 1e-3 ? round / away * ( 4.0 * h * ( 1.0 - h ) * 0.8 ) : vec2( 0.0 );
			return h;
		}
		float blots = DecalNoise( q * 0.33 ) * 0.6 + DecalNoise( q * 0.9 + 17.0 ) * 0.4;
		float weave = DecalNoise( q * vec2( 9.0, 2.5 ) ) * 0.6 + DecalNoise( q * vec2( 23.0, 11.0 ) ) * 0.4;
		return ( 1.0 - smoothstep( 0.5, 0.95, away + ( blots - 0.5 ) * 0.9 + ( weave - 0.5 ) * 0.25 ) ) * ( 1.0 - smoothstep( 0.9, 1.0, away ) ) * ( 0.7 + 0.3 * weave );
	}
	// a line with round ends, so the pieces of a trail join without a seam; threads carry the blood to the sides unevenly
	float r = 0.5 * min( size.x, size.y );
	float d = length( max( abs( at ) - 0.5 * size + r, vec2( 0.0 ) ) ) / r;
	vec2 fixedAt = st * size + size.x * 13.0;	// from the upper end, which stays where it is while the trail grows
	float threads = DecalNoise( fixedAt * vec2( 9.0, 2.5 ) ) * 0.6 + DecalNoise( fixedAt * vec2( 23.0, 11.0 ) ) * 0.4;
	return ( 1.0 - smoothstep( 0.35, 1.0, d + ( threads - 0.5 ) * 0.7 ) ) * ( 0.55 + 0.45 * threads );
}

/*
====================
DecalColor

	How much of a decal is left at p: near the ends of its box, with time and on surfaces that turn away from it.
	facing: the surface's normal and the direction the decal came from, 1 = head on. st is outside of 0..1 where there is none.
====================
*/
vec4 DecalColor( DecalVolume v, vec4 start, vec4 end, int stayTime, int fadeTime, vec3 p, float facing, float angleFade, int time, out vec2 st ) {
	float z = dot( v.z, vec4( p, 1.0 ) );
	st = vec2( dot( v.s, vec4( p, 1.0 ) ), dot( v.t, vec4( p, 1.0 ) ) );
	if ( ( v.info & DECAL_PERSPECTIVE ) != 0u ) {
		st /= max( z, 1e-4 );
	}
	if ( z < 0.0 || z > 1.0 || any( lessThan( st, vec2( 0.0 ) ) ) || any( greaterThan( st, vec2( 1.0 ) ) ) ) {
		st = vec2( -1.0 );
		return vec4( 0.0 );
	}
	float depth = max( float( v.info >> 16u ) / 65535.0, 1e-4 );
	float fade = clamp( max( 1.0 - ( 1.0 - z ) / depth, 1.0 - z / depth ), 0.0, 1.0 );
	float left = fade > 0.99 ? 0.0 : 1.0 - fade;
	left *= angleFade > 0.0 ? smoothstep( 0.0, angleFade, facing ) : ( facing > -0.1 ? 1.0 : 0.0 );
	if ( ( v.info & ( DECAL_BODY | DECAL_DRIES ) ) == DECAL_BODY ) {
		return vec4( left );
	}
	float gone = clamp( float( time - v.startTime - stayTime ) / float( max( fadeTime, 1 ) ), 0.0, 1.0 );
	return mix( start, end, gone ) * left;
}
