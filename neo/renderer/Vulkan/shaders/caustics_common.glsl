// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Light ripples from water and glass: the liquid surfaces and window panes near the viewer, which sit at the end of the
// lighting constants (lighting_common.glsl includes this). caustics.glsl has the functions and says how it works.

const int CAUSTIC_SURFACES = 12;	// VK_CAUSTIC_SURFACES
const uint CAUSTIC_NO_LIGHT = 0xffffffffu;

// one flat rectangle, or one tube (normal: along it, axisU.w: its radius, axisV.w: half its length, normal.w: 1 / its
// focal length, wave.z: how far behind it its light shows). Mirrors vkCausticSurface_t in vk_local.h (std140).
struct CausticSurface {
	vec4	center;		// w: share of the light it mirrors when seen straight on, 0 = it mirrors none
	vec4	axisU;		// along a side, w: half size
	vec4	axisV;
	vec4	normal;		// w: how far light that went through moves sideways, per unit of slope and of way behind it
	vec4	boundsMin;	// the box that its ripples reach; w: slope of its waves
	vec4	boundsMax;	// w: wave number of its longest waves
	vec4	wave;		// x: kind (CAUSTIC_KIND_ in caustics.glsl), y: weight of the ripple field, z: the sideways move of mirrored light, w: strength of the ripples in light that went through
	uvec4	lights;		// the lamps it mirrors, in the light list; CAUSTIC_NO_LIGHT = none
};

// mirrors vkCausticConstants_t
struct CausticConstants {
	uvec4	counts;		// x: surfaces, y: ripple field texture (bindless slot | sampler << 24), z: shadow rays of the mirrored light (0, 1, 2), w: strength of the window light, the bits of a float
	vec4	ripple;		// world xy to ripple field uv: scale x, y, offset x, y; scale 0 = the field is flat
	vec4	params;		// x: brightest a ripple gets, times the light without it, y: size of a ripple field cell in world units, z: how much more glass bends blue than green, w: the share of a lamp's size that blurs the lines behind glass, below 0 = also paint where light crossed (r_vkCausticsShow)
	vec4	phases[2];	// of the moving waves
	CausticSurface	surfaces[CAUSTIC_SURFACES];
};
