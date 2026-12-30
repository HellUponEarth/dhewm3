// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FLUID_COMMON_GLSL
#define FLUID_COMMON_GLSL
// what the fluid_*.comp shaders share. They do on the graphics card what
// framework/fluid/FluidSim.cpp does on the processor, with the same constants and in the same order, so the blood moves and
// looks the same with r_vkBloodFluid 0 and 1. Change both together.
//
// Space: the fluid's, which has r_bloodDropSize game units to a unit (framework/FluidService.cpp). Only the finished vertexes are in
// the game's.
layout( push_constant ) uniform Push {
	uint	op;
	uint	numDrops;		// no more drops than that can exist, the real number is in counters[C_DROPS]
	uint	firstCollider;	// of this sub step
	uint	value;
} pc;

layout( std140, binding = 256 ) uniform Params {
	vec4	gravity;		// w: seconds of a sub step
	vec4	view;			// w: no surface beyond this distance
	vec4	time;			// 1 / dt, ( dt * 120 ) squared, seconds drops at rest age by, seconds until they dry
	vec4	surface;		// cell size, 1 / cell size, game units per unit, Settings::fineness
	uvec4	counts;			// new drops, most drops, colliders, 1 = drying tick
	uvec4	world;			// first cell, cells - 1 of the level's triangles, 0 0 = none
	uvec4	limits;			// vertexes, indexes, brick references, touches
	vec4	recycle;		// bucket of the histogram from which drops dry up at once, share of that bucket
} fp;

// ---- what the liquid is made of: FluidSim.cpp ----
const float H = 2.6;
const float RADIUS = 0.6;
const float CONTACT_RANGE = RADIUS * 1.3;
const float REST_DENSITY = 3.0;
const float STIFFNESS = 0.010 * H;
const float STIFFNESS_NEAR = 0.045 * H;
const float MAX_TENSION = -0.45;
const float LYING_TENSION = -0.12;
const float MAX_SHIFT = 0.2 * H;
const float VISCOSITY = 0.15;
const float MAX_SPEED = 1200.0;
const float MAX_AGE_AIR = 12.0;
const uint MAX_NEIGHBOURS = 40u;
const float FLOOR_DRAG = 3.0;
const float WALL_DRAG = 22.0;
const float SLEEP_SPEED = 2.0;
const float SLEEP_TIME = 0.35;
const float DRY_TIME = 2.5;
const float RECYCLE_TIME = 0.6;
const float DRY_TICK = 0.2;
const float BLOB_RADIUS = 2.2;
const float BLOB_ISO = 0.55;
const float BLOB_FLATTEN = 1.5;
const int BRICK = 8;
const int REGION = 10;
const float STAIN_FINE = 6.0;
const float DROP_REGION = 256.0;

const uint GRID = 16384u;			// 32 x 32 x 16 cells that repeat, so the 27 around a place are always different ones
const uint MAX_REGIONS = 512u;
const uint REGION_SLOTS = 1024u;	// places in meshCounts per region
const uint NONE = 0xffffffffu;

// flags of a drop
const uint DROP_CONTACT = 1u;
const uint DROP_ASLEEP = 2u;
const uint DROP_DEAD = 4u;
const uint DROP_LONE = 8u;
const uint DROP_RECYCLED = 16u;
const uint DROP_SHOWN_CONTACT = 32u;
const uint DROP_ACTIVE = 64u;

struct Drop {
	vec4	pos;		// w: age
	vec4	vel;		// w: seconds at rest
	vec4	normal;		// of what it touches. w: seconds until it lets go of a ceiling
	vec4	shownPos;	// what the surface was last made with. w: way it still runs down a wall
	vec4	shape;		// normal or velocity, the same. w: 1 = wet, 0 = dried up
	vec4	old;		// place before the sub step. w: density
	uvec4	bits;		// seed, flags, id of the collider + 2 (1 = level, 0 = nothing), the last place it left blood on
};

struct Tri { vec4 a, b, c, d; };		// corners with the normal in w, d.x = distance, d.y = 1: blood that hits it is gone

struct Collider {
	vec4	halfExtents;	// w: 1 = moved
	vec4	origin, axis[3];
	vec4	prevOrigin, prevAxis[3];
	vec4	mins, maxs;
	uvec4	mesh;			// first cell, cells - 1, 1 = a mesh and not a box, id + 2
};

struct Touch { vec4 pos, place, normal, velocity; };	// pos.w: id of the collider + 2, place.w: 1 = a body

struct Brick {
	ivec4	coord;		// w: place in meshCounts
	uvec4	mesh;		// vertexes, indexes, first of each in the scratch buffers
};

struct Region {
	uint	key;
	uint	hash;
	uint	drops;
	uint	unused;
	int		mins[3];	// game units * 16
	int		maxs[3];
	uvec2	first;		// of the finished mesh: vertex, index
	uvec2	count;
	uvec2	unused2;
};

layout( std430, binding = 0 ) readonly buffer Tris { Tri tris[]; };
layout( std430, binding = 1 ) readonly buffer Cells { uvec4 cells[]; };		// open addressing: x y, z, first, count
layout( std430, binding = 2 ) readonly buffer Refs { uint triRefs[]; };
layout( std430, binding = 3 ) readonly buffer Colliders { Collider colliders[]; };
layout( std430, binding = 4 ) readonly buffer NewDrops { Drop newDrops[]; };

layout( std430, binding = 384 ) buffer Drops { Drop drops[]; };
layout( std430, binding = 385 ) buffer OtherDrops { Drop otherDrops[]; };
layout( std430, binding = 386 ) buffer Grid { uint grid[]; };			// GRID numbers each: see the G_ offsets
layout( std430, binding = 387 ) buffer GridSums { uint gridSums[]; };
layout( std430, binding = 388 ) buffer GridItems { vec4 gridItems[]; };	// place and number of a drop, sorted by cell
layout( std430, binding = 389 ) buffer Shifts { vec4 shifts[]; };
layout( std430, binding = 390 ) buffer Counters { uint counters[]; };
layout( std430, binding = 391 ) buffer Touches { Touch touches[]; };
layout( std430, binding = 392 ) buffer BrickKeys { uint brickKeys[]; };	// hash of GRID keys, 0 = free
layout( std430, binding = 393 ) buffer Bricks { Brick bricks[]; };
layout( std430, binding = 394 ) buffer BrickRefs { uint brickRefs[]; };
layout( std430, binding = 395 ) buffer BrickList { uint brickList[]; };
layout( std430, binding = 396 ) buffer MeshCounts { uvec2 meshCounts[]; };
layout( std430, binding = 397 ) buffer MeshSums { uvec2 meshSums[]; };
layout( std430, binding = 398 ) buffer Regions { Region regions[]; };
layout( std430, binding = 399 ) buffer ScratchVertexes { vec4 scratchVertexes[]; };	// place in game units, packed normal
layout( std430, binding = 400 ) buffer ScratchIndexes { uint scratchIndexes[]; };
layout( std430, binding = 401 ) buffer OutVertexes { float outVertexes[]; };
layout( std430, binding = 402 ) buffer OutIndexes { uint outIndexes[]; };
layout( std430, binding = 403 ) buffer DropMeshes { uvec2 dropMeshes[]; };	// of a drop with a ball of its own: place in meshCounts, number there
layout( std430, binding = 404 ) buffer Args { uint args[]; };

const uint G_START = 0u;			// drops in the cell, after the scan the first one's place minus gridSums
const uint G_CURSOR = GRID;			// after sorting: drops in the cell
const uint G_AWAKE = GRID * 2u;
const uint G_GONE = GRID * 3u;		// 1 = something dried up here in the last step

// also read by vk_fluid.cpp
const uint C_DROPS = 0u;
const uint C_AWAKE = 1u;
const uint C_TOUCHES = 2u;
const uint C_BRICKS = 3u;
const uint C_VERTEXES = 4u;			// wanted, more than there is room for if above the limits
const uint C_INDEXES = 5u;
const uint C_RECYCLED = 6u;
const uint C_REGIONS_FULL = 7u;
const uint C_TOTAL = 8u;			// of a scan
const uint C_TOTAL2 = 9u;
const uint C_REFS = 10u;
const uint C_HISTOGRAM = 32u;		// drops at rest by how long and how far away
const uint HISTOGRAM = 128u;

/*
====================
Mix
====================
*/
uint Mix( uint h ) {
	h ^= h >> 16u;
	h *= 0x85ebca6bu;
	h ^= h >> 13u;
	h *= 0xc2b2ae35u;
	return h ^ ( h >> 16u );
}

/*
====================
HashCell
====================
*/
uint HashCell( ivec3 c ) {
	return Mix( ( uint( c.x ) * 73856093u ) ^ ( uint( c.y ) * 19349663u ) ^ ( uint( c.z ) * 83492791u ) );
}

/*
====================
Random01

	0 to 1, like HashFloat() with a fresh seed
====================
*/
float Random01( uint seed ) {
	seed = seed * 1664525u + 1013904223u;
	return float( seed >> 8u ) * ( 1.0 / 16777216.0 );
}

/*
====================
SafeNormal
====================
*/
vec3 SafeNormal( vec3 v ) {
	float l = length( v );
	return l > 1e-12 ? v / l : vec3( 0.0, 0.0, 1.0 );
}

/*
====================
GridBucket
====================
*/
uint GridBucket( ivec3 c ) {
	return uint( c.x & 31 ) | ( uint( c.y & 31 ) << 5u ) | ( uint( c.z & 15 ) << 10u );
}

/*
====================
GridStart
====================
*/
uint GridStart( uint bucket ) {
	return gridSums[bucket >> 8u] + grid[G_START + bucket];
}

// ---- surface ----

/*
====================
BlobShape
====================
*/
void BlobShape( vec3 shape, bool contact, out vec3 axis, out float k, out float reach, out float width ) {
	width = 1.0;
	if ( contact ) {
		axis = shape;
		k = BLOB_FLATTEN * BLOB_FLATTEN - 1.0;
		reach = BLOB_RADIUS;
		return;
	}
	float speed = length( shape );
	float len = clamp( speed * fp.surface.w * ( 1.0 / 260.0 ), 1.0, 1.0 + min( fp.surface.w, 2.0 ) );
	axis = speed > 1.0 ? shape / speed : vec3( 0.0, 0.0, 1.0 );
	width = pow( len, -0.3 * clamp( fp.surface.w - 1.0, 0.0, 1.0 ) );
	k = width * width / ( len * len ) - 1.0;
	reach = BLOB_RADIUS * len;
}

/*
====================
BrickRange

	Bricks the blob of a drop reaches: brick b works out the nodes 8b-1 .. 8b+8.
====================
*/
void BrickRange( Drop d, out ivec3 b0, out ivec3 b1 ) {
	vec3 axis;
	float k, reach, width;
	BlobShape( d.shape.xyz, ( d.bits.y & DROP_SHOWN_CONTACT ) != 0u, axis, k, reach, width );
	ivec3 lo = ivec3( ceil( ( d.shownPos.xyz - reach ) * fp.surface.y ) );
	ivec3 hi = ivec3( floor( ( d.shownPos.xyz + reach ) * fp.surface.y ) );
	b0 = ivec3( floor( vec3( lo - 1 ) / float( BRICK ) ) );
	b1 = ivec3( floor( vec3( hi + 1 ) / float( BRICK ) ) );
}

/*
====================
BrickKey

	Unique within 2048 x 2048 x 1024 bricks, far more than the view distance
====================
*/
uint BrickKey( ivec3 b ) {
	uint key = uint( b.x & 2047 ) | ( uint( b.y & 2047 ) << 11u ) | ( uint( b.z & 1023 ) << 22u );
	return key == 0u ? NONE : key;
}

/*
====================
BrickRegion
====================
*/
ivec3 BrickRegion( ivec3 b ) {
	return ivec3( floor( vec3( b ) / float( REGION ) ) );
}

/*
====================
InView
====================
*/
bool InView( ivec3 region, float size ) {
	return length( ( vec3( region ) + 0.5 ) * size - fp.view.xyz ) < fp.view.w + size;
}

/*
====================
RegionKey

	9 bits per axis are enough for a level of +-16384 units, regions further apart than that are never both in view
====================
*/
uint RegionKey( ivec3 region, bool lone ) {
	return 1u + ( uint( region.x & 1023 ) | ( uint( region.y & 1023 ) << 10u ) | ( uint( region.z & 511 ) << 20u ) | ( lone ? 1u << 29u : 0u ) );
}

/*
====================
FindRegion

	NONE = there are too many
====================
*/
uint FindRegion( uint key ) {
	uint at = Mix( key ) % MAX_REGIONS;
	for ( uint i = 0u; i < MAX_REGIONS; i++ ) {
		uint there = atomicCompSwap( regions[at].key, 0u, key );
		if ( there == 0u || there == key ) {
			return at;
		}
		at = ( at + 1u ) % MAX_REGIONS;
	}
	atomicAdd( counters[C_REGIONS_FULL], 1u );
	return NONE;
}

/*
====================
HashVertex
====================
*/
uint HashVertex( vec3 p ) {
	return Mix( floatBitsToUint( p.x ) + Mix( floatBitsToUint( p.y ) + Mix( floatBitsToUint( p.z ) ) ) );
}
#endif
