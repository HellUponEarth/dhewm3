// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the path tracer's passes share: its constants, the
// light reservoirs of ReSTIR (Bitterli et al. 2020), random numbers, the G-buffer surface, and the
// evaluation of a Doom 3 light at a surface split into its diffuse and specular parts. Light units follow
// Doom 3's model as in gi_common.glsl: a light of color c at N.L 1 shows diffuse * c.
//
// The including shader includes lighting_common.glsl, declares samplers / textures2D, and includes
// gi_common.glsl, rt_shadow.glsl and light_eval.glsl (lights[], lightGrid[]) first; the denoiser passes
// define PT_NO_LIGHTS and need only lighting_common.glsl and gi_common.glsl.

const int PT_MAX_LINKS = 4;

struct PTConstants {
	uvec4	params;		// x: frame, y: bounces (1 or 2), z: PT_* flags, w: light candidates per pixel
	vec4	params2;	// x: ray length, y: temporal reservoir history (in candidate counts), z: spatial radius (pixels), w: spatial samples
	vec4	denoise;	// x: least share of the new frame (diffuse), y: (specular), z: luminance edge stopping, w: normal edge stopping
	uvec4	denoise2;	// x: most frames of history, y: a-trous iterations, z: unused, w: unused
	// path reuse (pt_reuse_*.comp)
	uvec4	reuse;		// x: REUSE_* flags, y: neighbors, z: most samples kept from last frame, w: frames between checks of a kept path
	vec4	reuse2;		// x: least roughness and y: least distance of a hit that is shared, z: radius (pixels), w: r_vkPTMetalMirror
	vec4	prevInvRows[3];		// last frame's lc.invRows, lc.w0 and lc.viewOrigin
	vec4	prevW0;
	vec4	prevViewOrigin;
	// the traced grid: a cell is the one pixel of a block of grid.x * grid.x pixels that is traced this frame
	uvec4	grid;		// x: pixels per cell along an axis (1 or 2), y: the block's pixel this frame (x | y << 1), z: last frame's, w: unused
	uvec4	gridSize;	// xy: cells, zw: unused
	// paired path reuse (pt_pair_*.comp)
	uvec4	pair;		// x: PAIR_* flags, y: partners of a cell, z: unused, w: unused
	vec4	pair2;		// x: footprint of a ray in pixel footprints that allows a reconnection, y: least history where paths repeat,
						// z: how fast repeats lower the history (exponent), w: r_vkPTGlowBright
	uvec4	links[PT_MAX_LINKS];	// a pairing table: x: first entry in pairLinks, y: its width, z: offset x | y << 16, w: turn (0 - 7)
	vec4	lostMins;			// with PT_LOST_LIGHTS: the box around the lights that went out in this frame
	vec4	lostMaxs;
};

const uint PAIR_FOOTPRINT	= 1u;	// reconnections go by the footprint of the rays, not by fixed roughness and distance
const uint PAIR_KEEP		= 2u;	// what a cell takes from its partners is next frame's history
const uint PAIR_REPEATS		= 4u;	// last frame's map of repeated paths is valid

const uint PT_HISTORY	= 1u;	// last frame's reservoirs, guide and denoiser history are valid
const uint PT_CACHE		= 2u;	// the last path vertex reads the world radiance cache when it has radiance
const uint PT_SPATIAL	= 4u;	// spatial reservoir reuse
const uint PT_TEMPORAL	= 8u;	// temporal reservoir reuse
const uint PT_VOLUMES	= 16u;	// the irradiance volumes have data (the last vertex's indirect light)
const uint PT_DENOISE_HISTORY	= 32u;	// last frame's denoiser history is valid
const uint PT_NEW_LIGHTS	= 64u;	// a light of this view came on within the reservoirs' history
const uint PT_DUAL		= 128u;	// surfaces that have just come into view look for history beside them (pt_dual_motion.glsl)
const uint PT_LOST_LIGHTS	= 256u;	// a light went out in this frame: reservoirs start again in its box (128 is taken)

layout( set = 0, binding = 258, std140 ) uniform PTBlock { PTConstants pt; };

/*
====================
GridSize
====================
*/
ivec2 GridSize() {
	return ivec2( pt.gridSize.xy );
}

/*
====================
GridPixel

	The pixel a cell traces this frame
====================
*/
ivec2 GridPixel( ivec2 cell ) {
	return min( cell * int( pt.grid.x ) + ivec2( pt.grid.y & 1u, pt.grid.y >> 1u ), ivec2( lc.renderSize.xy ) - 1 );
}

/*
====================
PrevGridCell

	Last frame's cell that traced nearest to a pixel
====================
*/
ivec2 PrevGridCell( ivec2 pixel ) {
	int scale = int( pt.grid.x );
	ivec2 cell = ( pixel - ivec2( pt.grid.z & 1u, pt.grid.z >> 1u ) + ( scale >> 1 ) ) / scale;
	return clamp( cell, ivec2( 0 ), GridSize() - 1 );
}

/*
====================
PrevGridPixel
====================
*/
ivec2 PrevGridPixel( ivec2 cell ) {
	return min( cell * int( pt.grid.x ) + ivec2( pt.grid.z & 1u, pt.grid.z >> 1u ), ivec2( lc.renderSize.xy ) - 1 );
}

/*
====================
GridIndex
====================
*/
uint GridIndex( ivec2 cell ) {
	return uint( cell.y ) * pt.gridSize.x + uint( cell.x );
}

// a pixel's chosen light: index into this frame's light list, the light's origin key to recognise it next
// frame (the list is rebuilt every frame), the reservoir's sample count and its unbiased contribution weight
struct Reservoir {
	uint	light;
	float	W;
	float	M;
	uint	key;
};

const uint PT_NO_LIGHT = 0xffffffffu;

#ifndef PT_NO_LIGHTS
/*
====================
LightKey

	Recognises a light in the next frame, whose list is a new one. The flashlight sways in the player's hand: while its place
	was the key it lost its history in every frame, next to lamps that kept theirs, and hardly lit anything
====================
*/
uint LightKey( Light l ) {
	if ( l.pad != 0u ) {
		return l.pad;		// vkGpuLight_t::pad
	}
	// sparks and embers: the origin on a 1 unit grid and the first color channel, stable while the light stays put
	ivec3 o = ivec3( floor( l.origin.xyz ) );
	return PcgHash( uint( o.x ) * 73856093u ^ uint( o.y ) * 19349663u ^ uint( o.z ) * 83492791u ^ floatBitsToUint( l.color.r ) ) | 1u;
}
#endif

/*
====================
RngSeed

	Random numbers: one PCG step per draw
====================
*/
uint RngSeed( ivec2 pixel, uint frame, uint pass ) {
	return PcgHash( uint( pixel.x ) * 1973u + uint( pixel.y ) * 9277u + frame * 26699u + pass * 7919u );
}

/*
====================
Rand
====================
*/
float Rand( inout uint state ) {
	state = state * 747796405u + 2891336963u;
	uint word = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return float( ( word >> 22u ) ^ word ) * ( 1.0 / 4294967296.0 );
}

// the G-buffer surface of a pixel
struct PTSurface {
	vec3	p;
	vec3	n;
	vec3	v;
	float	w;			// view distance
	vec3	albedo;		// diffuse albedo (PBR: base color), linear
	vec3	specular;	// Doom 3 specular color (PBR: unused), in display values
	float	roughness;
	float	metalness;
	float	occlusion;
	bool	pbr;
	bool	unlit;
	bool	wet;		// specular is the reflectance at normal incidence
	bool	hair;		// specular is the direction of the strands and which one it is, packed
	bool	eye;		// specular is the normal below the clear front and the mask of the iris, packed
	uint	model;		// SHADING_*; brushed metal, lacquer and cloth: specular is their numbers (shine_gbuffer.glsl)
};

/*
====================
GlowBright

	How much brighter than its picture a glowing surface looks. A picture ends at white, where a sign looked like painted
	metal; above it the bloom gives it a halo. Dim parts stay, or the dark frame of a panel would turn grey.
====================
*/
float GlowBright( vec3 emissive ) {
	return mix( 1.0, pt.pair2.w, smoothstep( 0.02, 0.35, max( emissive.r, max( emissive.g, emissive.b ) ) ) );
}

/*
====================
DiffuseAlbedo

	The share of light the surface scatters diffusely: what the diffuse signal is divided by for denoising
====================
*/
vec3 DiffuseAlbedo( PTSurface s ) {
	return s.pbr ? s.albedo * ( 1.0 - s.metalness ) : s.albedo;
}

/*
====================
SpecularF0

	The specular reflectance at normal incidence (indirect specular, GGX)
====================
*/
vec3 SpecularF0( PTSurface s ) {
	if ( s.wet ) {
		return ToLinear( s.specular );
	}
	if ( s.hair ) {
		return vec3( 0.0 );
	}
	if ( s.eye ) {
		return vec3( EYE_F0 );
	}
	if ( !s.pbr ) {
		return ToLinear( clamp( s.specular * 2.0, 0.0, 1.0 ) );
	}
	// the remade metals keep id's dark paint as their color and would mirror 2 to 5 percent, real metal mirrors over half
	vec3 metal = s.albedo * pow( clamp( max( s.albedo.r, max( s.albedo.g, s.albedo.b ) ), 1e-4, 1.0 ), -pt.reuse2.w );
	return mix( vec3( 0.04 ), metal, s.metalness );
}

#ifndef PT_NO_LIGHTS
/*
====================
EvalLight

	Light l at the surface without shadow: total, its diffuse part, and false when it adds nothing
====================
*/
bool EvalLight( Light l, PTSurface s, out vec3 total, out vec3 diffuse ) {
	total = vec3( 0.0 );
	diffuse = vec3( 0.0 );
	vec3 shown = LightColorAt( l, s.p );
	vec3 light = ToLinear( shown );
	if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
		return false;
	}
	if ( ( l.flags & LIGHT_AMBIENT ) != 0u ) {
		diffuse = s.albedo * light;
		total = diffuse;
		return true;
	}
	vec3 ld = normalize( l.origin.xyz - s.p );
	float nl = dot( s.n, ld );
	float specularScale = ( ( l.flags & LIGHT_NO_SPECULAR ) == 0u && ( lc.options.x & LIGHTING_SPECULAR ) != 0u ) ? 1.0 : 0.0;
	if ( s.hair ) {
		if ( nl <= HAIR_BEHIND ) {
			return false;
		}
		total = HAIR_DirectLight( DecodeNormal( s.specular.rg ), s.n, ld, s.v, s.albedo, s.roughness, s.specular.b, specularScale ) * light;
		diffuse = total;
		return true;
	}
	if ( s.eye ) {
		if ( nl <= EYE_BEHIND ) {
			return false;
		}
		vec3 below = DecodeNormal( s.specular.rg );
		total = EYE_DirectLight( s.n, below, ld, s.v, s.albedo, s.specular.b, s.roughness, specularScale ) * light;
		diffuse = min( s.albedo * clamp( dot( below, ld ), 0.0, 1.0 ) * light, total );
		return true;
	}
	if ( nl <= 0.0 ) {
		return false;
	}
	if ( s.wet ) {
		// the look of the blood was tuned in display values and stays
		vec3 shownAlbedo = ToDisplay( s.albedo );
		total = ToLinear( WET_DirectLight( s.n, ld, s.v, shownAlbedo, s.specular, s.roughness, specularScale ) * shown );
		diffuse = min( ToLinear( shownAlbedo * nl * shown ), total );
	} else
	if ( s.pbr ) {
		total = SHINE_DirectLight( s.model, s.specular, s.n, ld, s.v, s.albedo, s.roughness, s.metalness, specularScale ) * light;
		diffuse = min( DiffuseAlbedo( s ) * nl * light, total );
	} else {
		vec3 h = normalize( ld + s.v );
		diffuse = s.albedo * nl * light;
		total = diffuse + ToLinear( s.specular * ( 2.0 * SpecularTable( dot( s.n, h ) ) * specularScale ) ) * nl * light;
	}
	return true;
}

/*
====================
TargetOf

	The target function of the reservoirs: the luminance of the unshadowed contribution
====================
*/
float TargetOf( Light l, PTSurface s ) {
	vec3 total, diffuse;
	return EvalLight( l, s, total, diffuse ) ? Luminance( total ) : 0.0;
}

/*
====================
CellLights

	The lights of the world light grid cell around p: first list index and count
====================
*/
bool CellLights( vec3 p, out uint base, out uint count ) {
	int cell = LightGridCell( p );
	base = 0u;
	count = 0u;
	if ( cell < 0 ) {
		return false;
	}
	base = uint( cell ) * ( gc.gridParams.y + 1u );
	count = lightGrid[base];
	return count > 0u;
}

#endif

/*
====================
ReservoirAdd

	Weighted reservoir sampling: add a candidate of weight w
====================
*/
bool ReservoirAdd( inout float weightSum, float w, inout uint state ) {
	weightSum += w;
	return w > 0.0 && Rand( state ) * weightSum < w;
}
