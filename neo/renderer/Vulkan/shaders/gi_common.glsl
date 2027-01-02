// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the global illumination and volumetric fog passes share.
//
//  - the world light grid: camera centered cascades of 16^3 cells, each listing the lights that touch it,
//    for lighting anywhere in the world (radiance cache, fog, off screen hits)
//  - the irradiance volumes: camera centered cascades of 16^3 probes (DDGI style), each an 8x8 octahedral
//    irradiance tile and an 8x8 visibility tile (mean distance, mean squared distance) with a 1 texel border
//  - the world radiance cache: a hash table of small world cells (about 25 cm, growing with distance)
//    holding a surface sample and its outgoing radiance, shaded once and reused for several frames
//
// Units: radiance and irradiance follow Doom 3's lighting model, where a surface lit by a light of color c
// at N.L 1 shows diffuse * c. Probes store the cosine weighted average of the incoming radiance (E / pi), so
// the indirect diffuse of a pixel is albedo * that average, the same scale as a direct light.
//
// Including shaders declare samplers[NUM_SAMPLERS] (binding 128) and textures2D[] (set 1) first, and include
// lighting_common.glsl (lighting constants at binding 256, scene structures).
#extension GL_GOOGLE_include_directive : require

const uint GI_GRID_SIZE			= 16u;		// light grid cells per cascade side
const uint GI_MAX_GRID_CASCADES	= 8u;
const uint GI_PROBES			= 16u;		// probes per cascade side
const uint GI_MAX_PROBE_CASCADES	= 6u;
const uint GI_PROBE_TEXELS		= 8u;		// octahedral tile interior
const uint GI_PROBE_TILE		= 10u;		// with the border
const uint GI_CACHE_BUCKET		= 8u;		// entries probed per hash bucket
const uint GI_NEVER				= 0u;		// lastShaded of an entry that has no radiance yet

const uint GI_MAX_CHANGED		= 8u;

// per view constants of the GI and fog passes (std140). Mirrors vkGIConstants_t in vk_gi.cpp.
struct GIConstants {
	vec4	gridCascades[GI_MAX_GRID_CASCADES];		// xyz: min corner, w: cell size
	uvec4	gridParams;			// cascades, max lights per cell, lights, lights of the surroundings after them (Lumen GI)
	ivec4	probeOrigin[GI_MAX_PROBE_CASCADES];		// xyz: probe coordinate of the volume's min corner
	vec4	probeSpacing[GI_MAX_PROBE_CASCADES];	// x: spacing in world units
	uvec4	probeParams;		// cascades, rays per probe, cascade updated this frame (~0u none), frame
	vec4	probeParams2;		// hysteresis, max ray distance (world units), normal bias (spacings), backface fraction that disables a probe
	vec4	rayRotation[3];		// rows of this frame's random rotation of the probe ray directions
	uvec4	cacheParams;		// capacity (power of 2), request capacity, frame, frames before an entry is shaded again
	vec4	cacheParams2;		// cell size, distance where cells start to grow, radiance hysteresis, multiple bounce scale
	uvec4	cacheParams3;		// lights shaded per entry; GIF_* flags, instance mask of the
								// bounce rays, instance mask of the shadow rays at their hits
	uvec4	gatherParams;		// gather width, height, pixels per gather pixel, GI_GATHER_* flags
	vec4	gatherParams2;		// ray length, intensity, most frames of temporal accumulation, depth tolerance
	mat4	prevViewProj;		// last frame's view projection (history reprojection)
	vec4	fogParams;			// density per world unit, phase anisotropy, near, far
	uvec4	fogGrid;			// froxels x, y, z, FOG_* flags
	vec4	fogParams2;			// ambient scale, history weight, depth jitter, lights with shadow rays
	// screen probes (sp_*.comp) and the reaction to changing lights
	uvec4	spGrid;				// probe tiles in x and y, pixels per tile side, most adaptive probes
	uvec4	spParams;			// this frame's probe pixel within a tile (x, y), SPF_* flags, most frames of probe history
	vec4	spParams2;			// screen trace: longest distance, steps, thickness; w: ray length
	uvec4	spParams3;			// directions of a screen probe per ray and frame (1, 2, 4), share of the volume probes that rest
								// (1 none, 2 half, 4 three quarters), rounds of the volume cascades so far; r_vkGIFlashlight and r_vkGIFlashlightColor (unorm16 / 16)
	uvec4	refParams;			// reference: samples per frame, frames accumulated, bounces; w: r_vkGIColorBoost (float)
	uvec4	changedCount;		// x: boxes below in use; next to them: y: share the volumes keep per update, z: the fog (floats)
	vec4	changedMins[GI_MAX_CHANGED];	// world boxes of the lights whose color or place changed in the last frames
	vec4	changedMaxs[GI_MAX_CHANGED];
	uvec4	decals;				// xy: address of the RayDecals, 0 = no blood or bullet holes in the ray hits (decals_rays.glsl)
	vec4	fogHidden;			// texels of the HZB's first level per froxel in x and y; view distance = z / ( depth + w )
	ivec4	fogHzb;				// level of the HZB to read, its last texel in x and y; w: 0 = light every froxel
	// dust in the open air of Mars (vk_sky.cpp)
	vec4	dustOrigin;			// w: extinction per unit, 0 = none
	vec4	dustSize;			// 1 / size of the box
	vec4	dustWind;			// how far the wind has carried it in x and y; z: storm, w: lightning
	vec4	dustColor;			// what the sky sends into it from all sides
	uvec4	dustNoise;			// texture
};

const uint GI_GATHER_HISTORY	= 1u;	// temporal accumulation (the history view with valid history)
const uint GI_GATHER_VOLUMES	= 2u;	// the irradiance volumes have data
// gc.cacheParams3.y, all 0 with r_vkGIMode 0
const uint GIF_WORLD			= 1u;	// off screen surroundings have their own materials and lights
const uint GIF_BEST_LIGHTS		= 2u;	// the brightest lights of a place get its shadow rays, not the first of the list
const uint GIF_REFRESH			= 4u;	// cache entries follow changing lights and materials
const uint GIF_CLAMP			= 8u;	// the pixel history is kept within what its neighbors see now
const uint GIF_SCREENS			= 32u;	// there are monitors around
const uint GIF_LATE_TEXTURES	= 64u;
const uint GIF_ONE_RAY			= 128u;	// the gather pixels hold single rays, not blended probes
const uint GIF_CONTACT			= 256u;	// r_vkGIContact 2
const uint GIF_NO_GLOW_LIGHT	= 512u;	// r_vkGlowLight 0
const uint GIF_GLOW_LIGHTS		= 1024u;	// glowing surfaces are lights (glow_lights.glsl): a diffuse ray that hits one must not add it again
const uint GIF_RELOCATE			= 16u;	// irradiance volume probes move out of walls
const uint FOG_HISTORY			= 1u;	// temporal reprojection of the froxels
const uint FOG_SHADOWS			= 2u;	// shadow rays for the first lights of a froxel's cell
const uint FOG_HALF				= 4u;	// half of the froxels are lit, the others keep what the history has
const uint FOG_OTHER_HALF		= 8u;	// which half, changes every frame
const uint FOG_PICK_LIGHT		= 16u;	// r_vkFogPickLight

layout( set = 0, binding = 257, std140 ) uniform GIBlock { GIConstants gc; };

/*
====================
BounceBoost

	r_vkGIColorBoost, 0 = off
====================
*/
float BounceBoost() {
	return uintBitsToFloat( gc.refParams.w );
}

/*
====================
BounceGain

	id painted the walls with their shade in them, most give back only 2 to 5 percent of the light. That is too little to see
	a second surface lit by the first. The bounce light takes a surface for brighter than it is, dark ones the most. All
	channels by the same factor, so the color stays what it is, and no surface gives back more light than it got.
====================
*/
float BounceGain( vec3 albedo ) {
	float boost = BounceBoost();
	return boost > 0.0 ? pow( clamp( max( albedo.r, max( albedo.g, albedo.b ) ), 1e-4, 1.0 ), -boost ) : 1.0;
}

/*
====================
FlashlightGain

	r_vkGIFlashlight, for strong colors times r_vkGIFlashlightColor. A bloody wall gives back a quarter of the light that the
	white paint around it does, so the room got white light from it although the wall looks red. The paint gives back a third
	of its strength for that, or its light would still drown the red and the beam would light up the whole room. More than 3 or
	4 looks fine at first, then the red light between the walls adds up and the room glares after some seconds. albedo: linear
====================
*/
float FlashlightGain( vec3 albedo ) {
	vec2 gain = unpackUnorm2x16( gc.spParams3.w ) * 16.0;
	float most = max( albedo.r, max( albedo.g, albedo.b ) );
	float strong = 1.0 - min( albedo.r, min( albedo.g, albedo.b ) ) / max( most, 1e-4 );
	strong *= strong;	// twice: a cell with blood and paint in it is pale red, and many of them would wash the color out
	return gain.x * mix( mix( 1.0, 0.3, min( gain.y - 1.0, 1.0 ) ), gain.y, strong * strong );
}

/*
====================
BounceRadiance

	What a cache entry sends into the bounce light: its glow as it is, the light on it with the gains
====================
*/
vec3 BounceRadiance( vec3 radiance, uint albedo, uint emissiveRG, uint emissiveB ) {
	vec2 rest = unpackHalf2x16( emissiveB );
	vec3 color = ToLinear( unpackUnorm4x8( albedo ).rgb );
	float gain = BounceGain( color ) * mix( 1.0, FlashlightGain( color ), rest.y );
	return radiance + max( radiance - vec3( unpackHalf2x16( emissiveRG ), rest.x ), vec3( 0.0 ) ) * ( gain - 1.0 );
}

/*
====================
NearChangedLight

	A light near p was switched, flickers or moves
====================
*/
bool NearChangedLight( vec3 p ) {
	for ( uint i = 0u; i < gc.changedCount.x; i++ ) {
		if ( all( greaterThanEqual( p, gc.changedMins[i].xyz ) ) && all( lessThanEqual( p, gc.changedMaxs[i].xyz ) ) ) {
			return true;
		}
	}
	return false;
}

/*
	world light grid
*/

/*
====================
LightGridCell

	Cell index of a world position in the finest cascade that holds it, -1 outside the grid
====================
*/
int LightGridCell( vec3 p ) {
	for ( uint c = 0u; c < gc.gridParams.x; c++ ) {
		vec3 local = ( p - gc.gridCascades[c].xyz ) / gc.gridCascades[c].w;
		if ( all( greaterThanEqual( local, vec3( 0.0 ) ) ) && all( lessThan( local, vec3( float( GI_GRID_SIZE ) ) ) ) ) {
			uvec3 cell = uvec3( local );
			return int( ( ( c * GI_GRID_SIZE + cell.z ) * GI_GRID_SIZE + cell.y ) * GI_GRID_SIZE + cell.x );
		}
	}
	return -1;
}

/*
====================
GridWorldCount

	Where the light grid keeps a cell's number of lights of the surroundings
====================
*/
uint GridWorldCount( uint cell ) {
	return gc.gridParams.x * GI_GRID_SIZE * GI_GRID_SIZE * GI_GRID_SIZE * ( gc.gridParams.y + 1u ) + cell;
}

/*
	octahedral directions
*/

/*
	irradiance volumes
*/

/*
====================
SphericalFibonacci
====================
*/
vec3 SphericalFibonacci( uint i, uint n ) {
	float phi = 6.28318531 * fract( float( i ) * 0.61803398875 );
	float z = 1.0 - ( 2.0 * float( i ) + 1.0 ) / float( n );
	float r = sqrt( max( 1.0 - z * z, 0.0 ) );
	return vec3( r * cos( phi ), r * sin( phi ), z );
}

/*
====================
ProbeSlot

	Storage slot of a probe (toroidal: probes keep their data while the volume scrolls with the camera)
====================
*/
uint ProbeSlot( uint cascade, ivec3 coord ) {
	uvec3 m = uvec3( ( coord % int( GI_PROBES ) + int( GI_PROBES ) ) % int( GI_PROBES ) );
	return ( ( cascade * GI_PROBES + m.z ) * GI_PROBES + m.y ) * GI_PROBES + m.x;
}

/*
====================
ProbeTileOrigin

	Top left texel of a probe's tile (border included) in the atlases
====================
*/
ivec2 ProbeTileOrigin( uint slot ) {
	uint x = slot % GI_PROBES;
	uint y = ( slot / GI_PROBES ) % GI_PROBES;
	uint z = ( slot / ( GI_PROBES * GI_PROBES ) ) % GI_PROBES;
	uint cascade = slot / ( GI_PROBES * GI_PROBES * GI_PROBES );
	return ivec2( ( x + z * GI_PROBES ) * GI_PROBE_TILE, ( y + cascade * GI_PROBES ) * GI_PROBE_TILE );
}

/*
====================
ProbePosition
====================
*/
vec3 ProbePosition( uint cascade, ivec3 coord ) {
	return vec3( coord ) * gc.probeSpacing[cascade].x;
}

// a probe that lands in or right at a wall steps aside (gi_probe_update.comp). The step is
// in the upper 24 bits of its state, in half probe spacings.
const uint GI_PROBE_MOVED		= 4u;	// since its rays were traced: its data is of the old place
const uint GI_PROBE_COUNT_SHIFT	= 3u;	// updates in its average
const uint GI_PROBE_COUNT_MAX	= 31u;

/*
====================
ProbeOffset
====================
*/
vec3 ProbeOffset( uint cascade, int stateBits ) {
	if ( ( gc.cacheParams3.y & GIF_RELOCATE ) == 0u ) {
		return vec3( 0.0 );
	}
	return unpackSnorm4x8( uint( stateBits ) ).yzw * ( 0.5 * gc.probeSpacing[cascade].x );
}

/*
====================
VolumeProbeRests

	A volume probe that knows its place well sits out this update (r_vkGIVolumeShare): neighbors take turns, those inside
	walls come up four times less often. The trace and the update pass ask the same with the same state
====================
*/
bool VolumeProbeRests( uint cascade, ivec3 coord, ivec4 state ) {
	uint share = gc.spParams3.y;
	uint bits = uint( state.w );
	if ( share <= 1u || state.xyz != coord || ( bits & 1u ) == 0u || ( bits & GI_PROBE_MOVED ) != 0u
		|| ( ( bits >> GI_PROBE_COUNT_SHIFT ) & GI_PROBE_COUNT_MAX ) < 4u ) {
		return false;
	}
	if ( ( bits & 2u ) != 0u ) {	// GI_PROBE_INACTIVE
		share *= 4u;
	} else if ( NearChangedLight( ProbePosition( cascade, coord ) ) ) {
		return false;
	}
	return ( ( uint( coord.x + coord.y + coord.z ) + gc.spParams3.z ) & ( share - 1u ) ) != 0u;
}

// the shared sampler array's linear (no mipmaps), clamp to edge sampler: VKR_FILTER_LINEAR * 9 +
// VKR_WRAP_CLAMP * 3 + VKR_WRAP_CLAMP (vk_local.h)
const uint GI_LINEAR_SAMPLER	= 13u;

#ifdef GI_SAMPLE_VOLUMES
// needs: probeIrradiance and probeVisibility (sampled atlases), probeStates (xyz: coordinate of the data,
// w: GI_PROBE_* bits), a linear clamp sampler index
const uint GI_PROBE_VALID		= 1u;
const uint GI_PROBE_INACTIVE	= 2u;	// inside geometry: most of its rays hit back faces

/*
====================
ProbeAtlasUV
====================
*/
vec2 ProbeAtlasUV( uint slot, vec3 dir, vec2 atlasSize ) {
	vec2 local = ( OctEncode( dir ) * 0.5 + 0.5 ) * float( GI_PROBE_TEXELS ) + 1.0;
	return ( vec2( ProbeTileOrigin( slot ) ) + local ) / atlasSize;
}

/*
====================
SampleIrradianceVolumes

	Irradiance (cosine weighted average radiance) arriving at p around the normal n; DDGI's weighting:
	trilinear, a smooth backface term and a Chebyshev visibility test against the probe's distances
	the fog and the particles add light in display values and define
	GI_VOLUMES_FOR_DISPLAY; everybody else gets linear light
====================
*/
vec3 SampleIrradianceVolumes( vec3 p, vec3 n, vec3 viewDir ) {
	vec2 atlasSize = vec2( textureSize( probeIrradiance, 0 ) );
	for ( uint c = 0u; c < gc.probeParams.x; c++ ) {
		float spacing = gc.probeSpacing[c].x;
		vec3 biased = p + ( n * 0.2 + viewDir * 0.8 ) * ( gc.probeParams2.z * spacing );
		vec3 grid = biased / spacing;
		ivec3 base = ivec3( floor( grid ) );
		ivec3 lo = gc.probeOrigin[c].xyz;
		if ( any( lessThan( base, lo ) ) || any( greaterThanEqual( base + 1, lo + int( GI_PROBES ) ) ) ) {
			continue;	// outside this cascade: try a coarser one
		}
		vec3 f = grid - vec3( base );
		vec3 sum = vec3( 0.0 );
		float weightSum = 0.0;
		for ( int i = 0; i < 8; i++ ) {
			ivec3 offset = ivec3( i & 1, ( i >> 1 ) & 1, ( i >> 2 ) & 1 );
			ivec3 coord = base + offset;
			uint slot = ProbeSlot( c, coord );
			ivec4 state = probeStates[slot];
			if ( state.xyz != coord || ( uint( state.w ) & GI_PROBE_VALID ) == 0u || ( uint( state.w ) & GI_PROBE_INACTIVE ) != 0u ) {
				continue;
			}
			vec3 probePos = ProbePosition( c, coord ) + ProbeOffset( c, state.w );	// + the offset
			vec3 toProbe = probePos - p;
			float toProbeLen = length( toProbe );
			vec3 dirToProbe = toProbeLen > 1e-4 ? toProbe / toProbeLen : n;
			vec3 tri = mix( 1.0 - f, f, vec3( offset ) );
			float weight = 1.0;
			float wrap = ( dot( dirToProbe, n ) + 1.0 ) * 0.5;
			weight *= wrap * wrap + 0.2;
			// visibility: the probe's distances towards the sample point
			vec3 fromProbe = biased - probePos;
			float dist = length( fromProbe );
			vec2 moments = textureLod( sampler2D( probeVisibility, samplers[GI_LINEAR_SAMPLER] ), ProbeAtlasUV( slot, dist > 1e-4 ? fromProbe / dist : -n, atlasSize ), 0.0 ).rg;
			if ( dist > moments.x ) {
				float variance = abs( moments.y - moments.x * moments.x );
				float d = dist - moments.x;
				float chebyshev = variance / ( variance + d * d );
				weight *= max( chebyshev * chebyshev * chebyshev, 0.05 );
			}
			weight = max( weight, 1e-4 ) * tri.x * tri.y * tri.z;
			vec3 irradiance = textureLod( sampler2D( probeIrradiance, samplers[GI_LINEAR_SAMPLER] ), ProbeAtlasUV( slot, n, atlasSize ), 0.0 ).rgb;
			sum += irradiance * weight;
			weightSum += weight;
		}
		if ( weightSum > 1e-5 ) {
#ifdef GI_VOLUMES_FOR_DISPLAY
			return ToDisplay( sum / weightSum );
#else
			return sum / weightSum;
#endif
		}
	}
	return vec3( 0.0 );
}
#endif

/*
	world radiance cache
*/

struct CacheEntry {
	vec4	positionSize;	// xyz: world position of the sample, w: cell size
	uint	normal;			// octahedral, 2 x 16 bit snorm
	uint	albedo;			// rgba8
	uint	emissiveRG;		// 2 x half
	uint	emissiveB;		// half; the other half: the share of the flashlight in the light on the surface
	vec4	radiance;		// rgb: outgoing radiance (Doom 3 light units), a: how much the last shading changed it, 0..1 (Lumen GI)
	uint	lastUsed;		// frame
	uint	lastShaded;		// frame, GI_NEVER before the first shading
	uint	requested;		// frame the entry was put on the shading list
	uint	mirrored;		// 1 = holds the light arriving for glass rays, lit with the mirrored lights too
};

/*
====================
CacheKey

	Where the entry of cell q is looked for. kind: the level and the side the surface faces, or whatever else has entries
	of its own.
====================
*/
void CacheKey( ivec3 q, uint kind, out uint key, out uint bucket ) {
	uint h = PcgHash( uint( q.x ) ^ PcgHash( uint( q.y ) ^ PcgHash( uint( q.z ) ^ PcgHash( kind ) ) ) );
	key = h | 1u;	// 0 marks a free slot
	bucket = ( PcgHash( h ^ 0x9e3779b9u ) & ( gc.cacheParams.x - 1u ) ) & ~( GI_CACHE_BUCKET - 1u );
}

/*
====================
CacheCell

	Cell of a world position: size doubles with every doubling of the distance past cacheParams2.y; the
	normal's dominant axis is part of the key, so the two sides of a thin wall don't share an entry
====================
*/
void CacheCell( vec3 p, vec3 n, out uint key, out uint bucket, out float size ) {
	float dist = length( p - lc.viewOrigin.xyz );
	float level = clamp( floor( log2( max( dist / gc.cacheParams2.y, 1.0 ) ) ), 0.0, 7.0 );
	size = gc.cacheParams2.x * exp2( level );
	ivec3 q = ivec3( floor( p / size ) );
	vec3 a = abs( n );
	uint axis = a.x >= a.y && a.x >= a.z ? 0u : ( a.y >= a.z ? 1u : 2u );
	uint sgn = ( axis == 0u ? n.x : ( axis == 1u ? n.y : n.z ) ) < 0.0 ? 1u : 0u;
	CacheKey( q, uint( level ) * 6u + axis * 2u + sgn, key, bucket );
}
