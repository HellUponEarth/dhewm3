// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the resolve and post-processing passes share: their
// constants and color helpers. The 3D view was drawn at render resolution into the bottom left corner of its
// area of the window framebuffer (sceneRect), with a sub pixel jitter; the passes write the view's full
// area (outRect) at output resolution.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require

#include "math.glsl"

struct PostConstants {
	ivec4	sceneRect;		// x, y, width, height of the render resolution image in the window framebuffer (top down)
	ivec4	outRect;		// x, y, width, height of the view in the window framebuffer (output resolution)
	vec4	jitter;			// xy: this frame's jitter, zw: last frame's (render uv units, top down)
	vec4	taa;			// x: share of the new frame, y: history valid, z: kernel radius scale, w: r_vkTAAReact
	vec4	motionBlur;		// x: shutter (share of the frame's motion), y: most pixels, z: samples, w: on
	vec4	exposure;		// x: manual exposure, y: auto exposure on, z: key (target average), w: adaptation this frame
	vec4	exposure2;		// x: smallest, y: largest auto exposure, z: frame time (s), w: r_vkToneMap 2 knee
	vec4	bloom;			// x: intensity, y: threshold, z: soft knee, w: levels
	vec4	lens;			// x: chromatic aberration, y: vignette, z: saturation, w: contrast
	vec4	film;			// x: grain, y: sharpening, z: frame number, w: tone map (0 clamp, 1 ACES)
	vec4	sizes;			// xy: history / output texture size, zw: render (window framebuffer) size
	vec4	dof;			// x: on, y: manual focus distance (0 = auto), z: in focus range, w: strength
	vec4	dof2;			// x: largest blur radius (output pixels), y: highlight boost, z: highlight threshold, w: focus adaptation this frame
	vec4	shafts;			// x: intensity, y: sources, z: threshold, w: decay
	vec4	shafts2;		// x: samples, y: length (share of the way to the source), zw: unused
	vec4	shaftSource[4];	// xy: uv (top down), z: reach (uv), w: fade
	vec4	shaftColor[4];	// rgb: tint (brightest channel 1)
	vec4	edgeAA;			// x: on, y: contrast threshold, z: smallest contrast, w: sub pixel blend
	vec4	flare;			// x: ghosts and ring, y: streak, z: lens dirt, w: threshold above the bloom's
	vec4	flare2;			// x: bloom levels, y: width / height of the view, z: unused, w: 1 = the lens pass ran
	vec4	mood;			// rgb: tint of the shadows, w: 1 = mood or fear on
	vec4	fear;			// x: 0..1 fear, y: heart beat 0..1, z: time (s), w: unused
	vec4	moodMids;		// rgb: tint of the middle tones, w: saturation of the level
	vec4	moodHighs;		// rgb: tint of the highlights, w: unused
	vec4	localExposure;	// x: strength (0 = off), y: log2 of the pivot, z: stops kept above it, w: edge (stops)
	vec4	localExposure2;	// xy: used area of the local brightness image (pixels), zw: output pixel to its uv
};

layout( set = 0, binding = 256, std140 ) uniform PostBlock { PostConstants pc; };

/*
====================
RenderPixel

	Render resolution pixel of an output uv of the view (the scene is in the corner at render resolution)
====================
*/
ivec2 RenderPixel( vec2 u ) {
	return clamp( ivec2( u * vec2( pc.sceneRect.zw ) ), ivec2( 0 ), pc.sceneRect.zw - 1 );
}

/*
====================
RGBToYCoCg
====================
*/
vec3 RGBToYCoCg( vec3 c ) {
	return vec3( 0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b );
}

/*
====================
YCoCgToRGB
====================
*/
vec3 YCoCgToRGB( vec3 c ) {
	return vec3( c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z );
}

/*
====================
PostNoise

	Interleaved gradient noise (Jimenez 2014)
====================
*/
float PostNoise( vec2 pixel, float frame ) {
	pixel += mod( frame, 64.0 ) * 5.588238;
	return fract( 52.9829189 * fract( dot( pixel, vec2( 0.06711056, 0.00583715 ) ) ) );
}
