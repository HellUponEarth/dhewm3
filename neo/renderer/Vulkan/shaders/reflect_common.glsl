// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the reflection passes share: their constants, the
// reflection probe grid and the cube map face directions. Needs lighting_common.glsl first.
//
// Reflection probes: a camera centered grid of 4 x 4 x 2 cells (r_vkReflProbeSpacing apart), one probe at
// each cell corner coordinate * spacing, stored toroidally (a cell keeps its slot while the grid moves).
// Each probe is a cube in a cube map array: mip 0 is captured with rays into the world (radiance cache),
// mips 1.. are GGX prefiltered for growing roughness. A probe's info records the cell it holds and the
// average radiance it sees, which rescales it to the GI at the shaded pixel.

struct ReflectConstants {
	ivec4	probeOrigin;	// xyz: cell coordinate of the grid's min corner, w: probe face size (texels)
	ivec4	probeDims;		// xyz: cells per axis, w: mip levels
	vec4	probeParams;	// x: spacing, y: smallest GI rescale, z: largest GI rescale, w: probe ray length
	ivec4	captureCell;	// xyz: cell captured this frame, w: its slot (-1: none)
	uvec4	traceParams;	// trace width, trace height, pixels per trace pixel side, REFL_* flags
	vec4	traceParams2;	// x: RT roughness limit, y: SSR roughness limit, z: RT ray length, w: intensity
	vec4	ssrParams;		// x: max distance, y: steps, z: thickness at 1 unit (grows with distance), w: edge fade
	vec4	resolveParams;	// x: most history frames, y: spatial filter, z: mip of the filtered pass (probe filter), w: its roughness
	vec4	shine;			// VK_Look_Shine(): x: contrast, y: exposure, z: r_vkDarkShine
};

const uint REFL_RT			= 1u;	// ray traced reflections on smooth surfaces
const uint REFL_SSR			= 2u;	// screen space reflections first
const uint REFL_PROBES		= 4u;	// reflection probes for what the rays don't cover
const uint REFL_HISTORY		= 8u;	// temporal accumulation (the history view with valid history)
const uint REFL_VOLUMES		= 16u;	// the irradiance volumes have data
// r_vkGIMode 1: rays sampled by what the eye sees of the surface (VNDF), textured hits, rough surfaces
// read the screen probes' light, history follows the mirrored image and is kept within this frame's colors
const uint REFL_LUMEN		= 32u;
const uint REFL_FAST		= 64u;	// no rays for surfaces that hardly reflect

const uint PROBE_STATE_VALID	= 1u;
const float PROBE_BACKFACE_LIMIT = 0.25;	// share of a capture's rays hitting back faces: inside geometry

layout( set = 0, binding = 258, std140 ) uniform ReflectBlock { ReflectConstants rc; };

// Blood and glass in dark levels (r_vkDarkShine). A mirror image is a small share of the room, and the dark look's contrast
// turns everything below its black point (13% at 1.35) into black: the blood lost its gloss and the panes looked empty.
// The levels themselves must stay that dark, so only what these two surfaces mirror is lifted. All in display values.

/*
====================
KeepShine

	What to add to a surface so that the added light is still there after the contrast
====================
*/
vec3 KeepShine( vec3 surface, vec3 added, vec4 shine ) {
	float blackPoint = shine.x > 1.0 ? ( 0.5 - 0.5 / shine.x ) / max( shine.y, 0.1 ) : 0.0;
	// fades in with the light: noise around zero must not become visible
	vec3 lift = max( vec3( blackPoint ) - surface, vec3( 0.0 ) ) * smoothstep( vec3( 0.0 ), vec3( 0.03 ), added );
	return added + lift * shine.z;
}

struct ProbeInfo {
	ivec4	cell;		// xyz: the cell this slot holds, w: PROBE_STATE_* (0 before the first capture)
	vec4	average;	// rgb: average radiance over the sphere, a: luminance
};

/*
====================
ProbeGridSlot

	Toroidal slot of a cell (a cell keeps its slot while the grid follows the camera)
====================
*/
uint ProbeGridSlot( ivec3 cell ) {
	ivec3 d = rc.probeDims.xyz;
	ivec3 m = ( cell % d + d ) % d;
	return uint( m.x + d.x * ( m.y + d.y * m.z ) );
}

/*
====================
CubeDirection

	Direction through texel ( x, y ) of a cube face, Vulkan's face order and orientation
====================
*/
vec3 CubeDirection( uint face, vec2 texel, float size ) {
	vec2 uv = ( texel + 0.5 ) / size * 2.0 - 1.0;
	vec3 d;
	switch ( face ) {
		case 0u: d = vec3( 1.0, -uv.y, -uv.x ); break;
		case 1u: d = vec3( -1.0, -uv.y, uv.x ); break;
		case 2u: d = vec3( uv.x, 1.0, uv.y ); break;
		case 3u: d = vec3( uv.x, -1.0, -uv.y ); break;
		case 4u: d = vec3( uv.x, -uv.y, 1.0 ); break;
		default: d = vec3( -uv.x, -uv.y, -1.0 ); break;
	}
	return normalize( d );
}

/*
====================
ImportanceSampleGGX
====================
*/
vec3 ImportanceSampleGGX( vec2 u, vec3 n, float roughness ) {
	float a = roughness * roughness;
	float phi = 6.28318531 * u.x;
	float cosTheta = sqrt( ( 1.0 - u.y ) / ( 1.0 + ( a * a - 1.0 ) * u.y ) );
	float sinTheta = sqrt( max( 1.0 - cosTheta * cosTheta, 0.0 ) );
	vec3 t, b;
	Basis( n, t, b );
	return normalize( t * ( sinTheta * cos( phi ) ) + b * ( sinTheta * sin( phi ) ) + n * cosTheta );
}

/*
====================
EnvironmentBRDF

	Karis' analytic fit of the split sum environment BRDF (Unreal Engine 4 mobile)
====================
*/
vec3 EnvironmentBRDF( vec3 f0, float roughness, float nv ) {
	const vec4 c0 = vec4( -1.0, -0.0275, -0.572, 0.022 );
	const vec4 c1 = vec4( 1.0, 0.0425, 1.04, -0.04 );
	vec4 r = roughness * c0 + c1;
	float a004 = min( r.x * r.x, exp2( -9.28 * nv ) ) * r.x + r.y;
	vec2 ab = vec2( -1.04, 1.04 ) * a004 + r.zw;
	return f0 * ab.x + ab.y;
}
