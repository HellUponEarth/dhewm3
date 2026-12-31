// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the passes of the live gas simulation share (vk_gas.cpp).
//
// Smoke, steam, dust and fire live in one sparse grid: blocks of 8x8x8 cells that only exist where there is gas.
// Two levels use the same pool: level 0 with coarse cells for smoke, level 1 with cells half as big for fire
// and small puffs near the camera. The levels don't touch each other.
//
// A block's cells are an 8x8x8 brick of the atlas textures. The page table maps a block coordinate to its
// brick; it is a window around the camera that wraps around, so nothing moves when the camera does.
//
// Velocities are staggered: component a of a cell is the speed through the cell's lower face on axis a. A wall
// blocks faces, not cells, so a wall thinner than a cell still holds the gas.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require

const uint GAS_NONE			= 0xffffffffu;
const ivec3 GAS_WINDOW		= ivec3( 128, 128, 32 );	// blocks, VK_GAS_WINDOW_*
const uint GAS_PAGES		= 128u * 128u * 32u;
const int GAS_ATLAS_ROW		= 16;						// bricks along x and y of the atlases

struct GasBlock {
	ivec4	coord;			// xyz: block coordinate, w: level
	uint	slot;			// brick
	uint	flags;			// GAS_BLOCK_*
	uint	puffFirst;		// into puffIndexes
	uint	puffCount;
	uint	neighbors[6];	// bricks at -x +x -y +y -z +z, GAS_NONE where there is no block
	uint	colliders;		// bit mask of the bodies that touch it
	float	dt;				// seconds this step lasts for it: longer when it is out of sight
};
const float GAS_BODY_REACH	= 3.0;	// VK_GAS_BODY_REACH
const uint GAS_BLOCK_WALLS	= 1u;	// it or a neighbor has blocked faces
const uint GAS_BLOCK_NEW	= 2u;	// the brick still holds another block's gas
const uint GAS_BLOCK_LIGHT	= 4u;	// its light is worked out this frame
const uint GAS_BLOCK_KEEP	= 8u;	// this step only carries its gas over into the other textures
const uint GAS_BLOCK_DARK	= 16u;	// new, and its picture is made a frame later: until then it shows nothing

struct GasPuff {
	vec4	place;			// xyz: center, w: radius
	vec4	velocity;		// xyz, w: how much of it the gas takes on this step
	vec4	density;		// rgb: albedo * extinction, a: extinction, both added at the center this step
	vec4	heat;			// heat added, fade per second, lift (units / s^2), expansion per second
};

struct GasBody {			// a monster or another moving thing, as an ellipsoid
	vec4	center;
	vec4	extents;
	vec4	velocity;
};

struct GasParams {
	ivec4	windowMin[2];	// first block coordinate of the page table's window per level
	vec4	cell;			// cell size of level 0 and 1, step (seconds), time
	uvec4	counts;			// blocks, bodies, frame, GASF_* flags
	vec4	sim;			// buoyancy of heat, turbulence, drag per second, cooling per second
	vec4	look;			// smoke density scale, fire brightness, haze strength, least light
	vec4	march;			// step scale, where the fog grid takes over (view distance), most steps, march pixels per side
	uvec4	size;			// render size, march size
	vec4	atlas;			// xyz: 1 / size of the simulation atlases in texels, w: 1 / width (and height) of the bordered atlases
	vec4	atlas2;			// x: 1 / depth of the bordered atlases, w: lights with a shadow ray
};
const uint GASF_LIGHTS		= 1u;	// the light grid is valid
const uint GASF_VOLUMES		= 2u;	// the irradiance volumes are valid

layout( std430, set = 0, binding = 40 ) readonly buffer GasParamsBuffer { GasParams gas; };
layout( std430, set = 0, binding = 42 ) readonly buffer GasPages { uint gasPages[]; };

/*
====================
GasBrick
====================
*/
ivec3 GasBrick( uint slot ) {
	return ivec3( int( slot ) % GAS_ATLAS_ROW, ( int( slot ) / GAS_ATLAS_ROW ) % GAS_ATLAS_ROW, int( slot ) / ( GAS_ATLAS_ROW * GAS_ATLAS_ROW ) );
}

/*
====================
GasPageIndex
====================
*/
uint GasPageIndex( int level, ivec3 block ) {
	ivec3 m = block & ( GAS_WINDOW - 1 );
	return uint( level ) * GAS_PAGES + uint( ( m.z * GAS_WINDOW.y + m.y ) * GAS_WINDOW.x + m.x );
}

/*
====================
GasPage
====================
*/
uint GasPage( int level, ivec3 block ) {
	ivec3 rel = block - gas.windowMin[level].xyz;
	if ( any( lessThan( rel, ivec3( 0 ) ) ) || any( greaterThanEqual( rel, GAS_WINDOW ) ) ) {
		return GAS_NONE;
	}
	return gasPages[GasPageIndex( level, block )] - 1u;		// 0 = no block, which becomes GAS_NONE
}

/*
====================
GasSample

	Trilinear sample of a brick atlas at a cell coordinate (cell centers at .5), 0 where there is no block. Inside a
	brick the texture unit filters; only samples between two bricks take eight fetches
====================
*/
vec4 GasSample( texture3D atlas, sampler linearClamp, int level, vec3 p ) {
	vec3 q = p - 0.5;
	ivec3 i = ivec3( floor( q ) );
	ivec3 b0 = i >> 3;
	if ( all( equal( b0, ( i + 1 ) >> 3 ) ) ) {
		uint slot = GasPage( level, b0 );
		if ( slot == GAS_NONE ) {
			return vec4( 0.0 );
		}
		return textureLod( sampler3D( atlas, linearClamp ), ( vec3( GasBrick( slot ) * 8 - b0 * 8 ) + p ) * gas.atlas.xyz, 0.0 );
	}
	vec3 f = q - vec3( i );
	vec4 sum = vec4( 0.0 );
	for ( int k = 0; k < 8; k++ ) {
		ivec3 o = ivec3( k & 1, ( k >> 1 ) & 1, k >> 2 );
		ivec3 c = i + o;
		uint slot = GasPage( level, c >> 3 );
		if ( slot != GAS_NONE ) {
			vec3 w = mix( 1.0 - f, f, vec3( o ) );
			sum += texelFetch( atlas, GasBrick( slot ) * 8 + ( c & 7 ), 0 ) * ( w.x * w.y * w.z );
		}
	}
	return sum;
}

/*
====================
GasPuffWeight

	Weight of a puff at a cell: 1 at its center, 0 at its radius; the volume integral is 0.957 r^3
====================
*/
float GasPuffWeight( GasPuff puff, vec3 world ) {
	vec3 d = ( world - puff.place.xyz ) / puff.place.w;
	float k = max( 1.0 - dot( d, d ), 0.0 );
	return k * k;
}

/*
====================
GasSwirl

	Smooth, divergence free swirl (three turned ABC flows): what makes smoke curl and fire weave below the size of a cell's
	own motion
====================
*/
vec3 GasSwirl( vec3 p, float time ) {
	vec3 a = vec3( sin( p.z + time ) + cos( p.y * 1.1 - time * 0.7 ), sin( p.x * 0.9 - time * 0.8 ) + cos( p.z + time * 1.3 ), sin( p.y + time * 0.6 ) + cos( p.x * 1.2 + time ) );
	p = vec3( p.y * 2.03 + p.z * 0.4, p.z * 2.11 - p.x * 0.3, p.x * 1.97 + p.y * 0.35 );
	time *= 1.7;
	vec3 b = vec3( sin( p.z - time ) + cos( p.y + time * 0.9 ), sin( p.x + time * 0.7 ) + cos( p.z - time ), sin( p.y - time * 1.2 ) + cos( p.x + time * 0.8 ) );
	return a * 0.35 + b * 0.25;
}

#ifdef GAS_SIM
layout( std430, set = 0, binding = 41 ) readonly buffer GasBlocks { GasBlock blocks[]; };
layout( std430, set = 0, binding = 43 ) readonly buffer GasFaces { uint gasFaces[]; };
layout( std430, set = 0, binding = 44 ) readonly buffer GasPuffs { GasPuff puffs[]; };
layout( std430, set = 0, binding = 45 ) readonly buffer GasPuffIndexes { uint puffIndexes[]; };
layout( std430, set = 0, binding = 46 ) readonly buffer GasBodies { GasBody bodies[]; };

// bits of a cell: lower faces blocked (x y z), upper faces blocked (x y z), inside a wall
const uint GAS_LOWER	= 1u;
const uint GAS_UPPER	= 8u;
const uint GAS_SOLID	= 64u;

/*
====================
GasCellBits
====================
*/
uint GasCellBits( uint slot, ivec3 local ) {
	uint i = uint( ( local.z * 8 + local.y ) * 8 + local.x );
	return ( gasFaces[slot * 128u + ( i >> 2 )] >> ( ( i & 3u ) * 8u ) ) & 255u;
}

/*
====================
GasBitsAt
====================
*/
uint GasBitsAt( int level, ivec3 cell ) {
	uint slot = GasPage( level, cell >> 3 );
	return slot == GAS_NONE ? 0u : GasCellBits( slot, cell & 7 );
}

const float GAS_LIGHT_UNSURE = 0.02;	// weight of a light sample that has no smoke
const ivec3 GAS_AXIS[3] = ivec3[3]( ivec3( 1, 0, 0 ), ivec3( 0, 1, 0 ), ivec3( 0, 0, 1 ) );
#endif
