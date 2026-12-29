// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer Stage 5: what the lighting passes share: the light list (one entry
// per light stage, see vkGpuLight_t in vk_local.h), the lighting constants and the reconstruction of
// a pixel's world position from its view distance.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require

#include "scene.glsl"

struct Light {
	vec4	projectS;			// world space planes of the projection image (s / q, t / q)
	vec4	projectT;
	vec4	projectQ;
	vec4	falloff;			// s of the falloff image (t = 0.5)
	vec4	origin;				// xyz: globalLightOrigin, w: radius of the lamp for soft shadows (Code Modification - Lamp Sizes)
	vec4	color;				// rgb: stage color * r_lightScale, w: shafts, what the air scatters of this light on top of the fog, per unit
	uint	projectionTexture;	// bindless slot | sampler << 24
	uint	falloffTexture;
	uint	flags;				// LIGHT_*
	uint	pad;
	ivec4	rect;				// render pixels x1, y1, x2, y2 (inclusive, top down)
	vec2	depthRange;			// min, max view distance of the light volume
	uvec2	areas;				// Code Modification - Light Reach: bit n: its light can get to areas n, n + 64...; 0 = not known
	// Code Modification - Light Volume Bounds: the projection planes before the stage's texture matrix
	vec4	volumeS;
	vec4	volumeT;
	// End of Code Modification - Light Volume Bounds
};

// Code Modification - Light Volume Bounds: the light images are clamped, so a light whose images aren't black at
// their edges has a color at any distance. The light tiles and the light grid only list a light near its volume:
// without this test, whatever shares a tile or cell with the volume gets that light and its neighbors don't, which
// showed as bright 16 pixel steps on the far wall around everything standing in front of it.
bool LightContains( Light l, vec4 p4 ) {
	float q = dot( l.projectQ, p4 );
	float s = dot( l.volumeS, p4 );
	float t = dot( l.volumeT, p4 );
	float f = dot( l.falloff, p4 );
	return q > 0.0 && s >= 0.0 && s <= q && t >= 0.0 && t <= q && f >= 0.0 && f <= 1.0;
}
// End of Code Modification - Light Volume Bounds

// Code Modification - Lamp Sizes: the light's radius as a surface at p sees it. A lamp mostly hangs a few units off a
// wall or ceiling: seen from close up its disc must not reach into them, or their backs would shadow it.
float LampRadius( Light l, vec3 p ) {
	return min( l.origin.w, 0.25 * length( l.origin.xyz - p ) );
}
// End of Code Modification - Lamp Sizes

const uint LIGHT_AMBIENT		= 1u;	// no normal, no specular, no shadow
const uint LIGHT_NO_SHADOWS		= 2u;
const uint LIGHT_NO_SPECULAR	= 4u;
const uint LIGHT_PARALLEL		= 8u;

// Code Modification - Shadow Memory: the light's bit in the masks of a tile, when it has one
const uint LIGHT_FLASHLIGHT		= 64u;	// Code Modification - Flashlight Beam
const uint LIGHT_HELD			= 128u;	// Code Modification - Own Shadow: carried by the player
const uint LIGHT_FILL_SHADOWS	= 256u;	// Code Modification - Fill Light Shadows: LIGHT_NO_SHADOWS for all but lighting.comp
const uint LIGHT_HAS_SLOT		= 1u << 26u;
const uint LIGHT_SLOT_SHIFT		= 27u;
// End of Code Modification - Shadow Memory

const uint LIGHT_TILE			= 16u;	// pixels per light tile side
// Code Modification - Light Reach: in an entry of the tile lists: a shadowed light that gets to none of the tile's pixels
const uint TILE_LIGHT_DARK		= 0x80000000u;
// End of Code Modification - Light Reach

// per view constants of the lighting passes, std140. Mirrors vkLightingConstants_t in vk_lighting.cpp.
struct LightingConstants {
	mat4	viewProj;			// world to Vulkan clip space (VK_ViewProjection)
	vec4	invRows[3];			// world position = invRows * ( ndc.x * w - w0.x, ndc.y * w - w0.y, w - w0.z )
	vec4	w0;					// xyz: translation column of viewProj rows 0, 1, 3
	vec4	viewOrigin;
	vec4	renderSize;			// width, height, 1 / width, 1 / height
	uvec4	counts;				// lights, tiles in x, tiles in y, lights per tile
	uvec4	options;			// LIGHTING_* bits, frame number, GI gather scale (stage 7), lights after counts.x that only mirror images see
	vec4	shadow;				// x: bias, y: bias per view distance, z: light radius (soft shadows), w: most shadow rays per pixel, 0 = one per light
	vec4	ssdo;				// x: radius, y: strength, z: depth tolerance, w: GI intensity (stage 7)
	vec4	ssao;				// Code Modification - Vulkan Renderer SSAO: x: radius, y: strength, z: multi bounce, w: most pixels
	vec4	penumbra;			// Code Modification - Shadow Filter: x: render pixels per world unit at view distance 1, y: widest blur in pixels,
								// z: Own Shadow: distance around the eye where the player's body is, 0 = it casts no shadow, w: Lamp Overlap: r_vkLampOverlap
	// Code Modification - Shadow Memory
	mat4	prevViewProj;		// last frame's viewProj, without jitter differences that matter at tile size
	uvec4	shadowMemory;		// first tile of last frame's half, of this frame's half, tiles per row, 1 = in use
	vec4	prevRenderSize;		// width, height of last frame, 1 = last frame's half holds something
	// End of Code Modification - Shadow Memory
};

const uint LIGHTING_SHADOWS		= 1u;
const uint LIGHTING_SSDO		= 2u;
const uint LIGHTING_VRCS		= 4u;
const uint LIGHTING_PBR			= 8u;	// GGX for PBR materials (r_pbr)
const uint LIGHTING_SPECULAR	= 16u;	// r_skipSpecular 0
// Code Modification - Vulkan Renderer Stage 7: indirect diffuse from the GI final gather (r_vkGI)
const uint LIGHTING_GI			= 32u;
// End of Code Modification - Vulkan Renderer Stage 7
// Code Modification - Vulkan Renderer SSAO: ground truth ambient occlusion of the GI and ambient lights (r_vkSSAO)
const uint LIGHTING_SSAO		= 64u;
// End of Code Modification - Vulkan Renderer SSAO
const uint LIGHTING_LINEAR		= 128u;	// Code Modification - Linear Light: r_vkLinearLight
// Code Modification - Light Reach
const uint LIGHTING_TIGHT		= 512u;	// r_vkLightVolumes
const uint LIGHTING_AREAS		= 1024u;	// r_vkLightAreas
// End of Code Modification - Light Reach
const uint LIGHTING_FILTER		= 256u;	// Code Modification - Shadow Filter: shadow_filter.comp finishes the lit image
const uint LIGHTING_BOUNCE_OPEN	= 4096u;	// the bounce light knows what is close to a pixel already (r_vkGIContact)
const uint LIGHTING_SHOW_BOUNCE	= 8192u;	// r_vkShowLighting 3
const uint LIGHTING_SHARP		= 2048u;	// r_vkVRCSSharp: half shadows get their rays per pixel

layout( set = 0, binding = 256, std140 ) uniform LightingBlock { LightingConstants lc; };

// Code Modification - Linear Light: Doom 3 multiplied and added the values of its textures and lights as they are stored,
// which is the gamma encoded scale of a monitor. A product survives that, a sum doesn't: two lamps of 0.5 gave 1.0, four
// times the light, so rooms with several lights burned out and surfaces fell off to black too early. The lighting
// passes convert each texture and light color where they read it, add up amounts of light, and the lit image is
// converted back when it is drawn (lighting_composite.frag). One light on a surface that faces it looks as it always
// did, only the sums and the falloff around a shape change.
// The curve is a square instead of the monitor's 2.2: exact both ways and nearly free, and no eye tells them apart here.
vec3 ToLinear( vec3 c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? c * c : c;
}
float ToLinear( float c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? c * c : c;
}
// Code Modification - Broken Values: infinite or not a number. Everything that averages over time has to ask: one such value stays
// in an average for good, the blurs hand it to its neighbors, and walls turn white or black patch by patch. By
// the bits, as compilers may assume that isnan() is never true.
bool Broken( vec4 v ) {
	return any( equal( floatBitsToUint( v ) & 0x7f800000u, uvec4( 0x7f800000u ) ) );
}
bool Broken( vec3 v ) {
	return Broken( vec4( v, 0.0 ) );
}
// End of Code Modification - Broken Values
vec3 ToDisplay( vec3 c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? sqrt( max( c, vec3( 0.0 ) ) ) : c;
}
// End of Code Modification - Linear Light

// Code Modification - Lamp Overlap: id's levels were lit with sums of display values, where two equal lamps show twice as
// bright as one; as amounts of light they show 1.4 times as bright. Rooms with many lamps came out a fifth darker than the
// level designers left them. This gives most of that back (lc.penumbra.w, r_vkLampOverlap), evenly over a pixel, so the
// colours and shapes of the linear sum stay. Where one lamp shines alone, or the others are in shadow, nothing changes.
// Cost: one square root per light and pixel, no reads.
float LightLuma( vec3 c ) {
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}

// how many times the light of the linear sum the old sum shows: 1 for one lamp, 2 for two equal ones
float LampOverlap( float shown, vec3 sum ) {
	return max( shown * shown / max( LightLuma( sum ), 1e-7 ), 1.0 );
}

// arrived, possible: the light with and without the shadows
float OverlapGain( float overlap, float arrived, float possible ) {
	return pow( max( overlap * min( arrived / max( possible, 1e-7 ), 1.0 ), 1.0 ), lc.penumbra.w );
}
// End of Code Modification - Lamp Overlap

vec2 PixelToNdc( ivec2 pixel ) {
	return vec2( ( float( pixel.x ) + 0.5 ) * lc.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * lc.renderSize.w * 2.0 );
}

// clip x = row0 . p + w0.x, clip y = row1 . p + w0.y, clip w = row3 . p + w0.z: solved for p
vec3 ReconstructPosition( vec2 ndc, float w ) {
	vec3 r = vec3( ndc.x * w - lc.w0.x, ndc.y * w - lc.w0.y, w - lc.w0.z );
	return vec3( dot( lc.invRows[0].xyz, r ), dot( lc.invRows[1].xyz, r ), dot( lc.invRows[2].xyz, r ) );
}

vec3 DecodeNormal( vec2 e ) {
	e = e * 2.0 - 1.0;
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = clamp( -n.z, 0.0, 1.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return normalize( n );
}

// interleaved gradient noise (Jimenez 2014): per pixel rotation of sample patterns
float InterleavedGradientNoise( vec2 pixel, uint frame ) {
	pixel += float( frame % 64u ) * 5.588238;
	return fract( 52.9829189 * fract( dot( pixel, vec2( 0.06711056, 0.00583715 ) ) ) );
}
// End of Code Modification - Vulkan Renderer Stage 5
