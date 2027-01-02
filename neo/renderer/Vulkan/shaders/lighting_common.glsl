// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the lighting passes share: the light list (one entry
// per light stage, see vkGpuLight_t in vk_local.h), the lighting constants and the reconstruction of
// a pixel's world position from its view distance.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require

#include "scene.glsl"
#include "caustics_common.glsl"

struct Light {
	vec4	projectS;			// world space planes of the projection image (s / q, t / q)
	vec4	projectT;
	vec4	projectQ;
	vec4	falloff;			// s of the falloff image (t = 0.5)
	vec4	origin;				// xyz: globalLightOrigin, w: radius of the lamp for soft shadows
	vec4	color;				// rgb: stage color * r_lightScale, w: shafts, what the air scatters of this light on top of the fog, per unit
	uint	projectionTexture;	// bindless slot | sampler << 24
	uint	falloffTexture;
	uint	flags;				// LIGHT_*
	uint	pad;
	ivec4	rect;				// render pixels x1, y1, x2, y2 (inclusive, top down)
	vec2	depthRange;			// min, max view distance of the light volume
	uvec2	areas;				// bit n: its light can get to areas n, n + 64...; 0 = not known
	// the projection planes before the stage's texture matrix
	vec4	volumeS;
	vec4	volumeT;
	// the lamp, see lamp_shape.glsl and lamp_profile.glsl
	vec4	shapeU;				// xyz: half of a tube's or panel's length
	vec4	shapeV;				// xyz: half of a panel's width
	vec4	aim;				// xyz: the direction the lamp is mounted in, w: what 1 in the profile image stands for
	vec4	side;				// xyz: horizontal zero of the profile, w: how much of the profile counts
	uvec4	lamp;				// LAMP_* shape, profile image (bindless slot | sampler << 24), 1 = it has a profile
};

/*
====================
LightContains

	The light images are clamped, so a light whose images aren't black at
	their edges has a color at any distance. The light tiles and the light grid only list a light near its volume:
	without this test, whatever shares a tile or cell with the volume gets that light and its neighbors don't, which
	showed as bright 16 pixel steps on the far wall around everything standing in front of it.
====================
*/
bool LightContains( Light l, vec4 p4 ) {
	float q = dot( l.projectQ, p4 );
	float s = dot( l.volumeS, p4 );
	float t = dot( l.volumeT, p4 );
	float f = dot( l.falloff, p4 );
	return q > 0.0 && s >= 0.0 && s <= q && t >= 0.0 && t <= q && f >= 0.0 && f <= 1.0;
}

/*
====================
LampRadius

	The light's radius as a surface at p sees it. A lamp mostly hangs a few units off a
	wall or ceiling: seen from close up its disc must not reach into them, or their backs would shadow it.
====================
*/
float LampRadius( Light l, vec3 p ) {
	return min( l.origin.w, 0.25 * length( l.origin.xyz - p ) );
}

const uint LIGHT_AMBIENT		= 1u;	// no normal, no specular, no shadow
const uint LIGHT_NO_SHADOWS		= 2u;
const uint LIGHT_NO_SPECULAR	= 4u;
const uint LIGHT_PARALLEL		= 8u;

// the light's bit in the masks of a tile, when it has one
const uint LIGHT_FLASHLIGHT		= 64u;
const uint LIGHT_HELD			= 128u;	// carried by the player
const uint LIGHT_AGE_SHIFT		= 16u;	// bits 16 to 23: frames since the light came on or got much brighter, 255 = long ago
const uint LIGHT_AGE_SETTLED	= 255u;
const uint LIGHT_FILL_SHADOWS	= 256u;	// LIGHT_NO_SHADOWS for the bounce light, fog and smoke
const uint LIGHT_SUN			= 512u;	// outdoors, far away
const uint LIGHT_HAS_SLOT		= 1u << 24u;
const uint LIGHT_SLOT_SHIFT		= 25u;

/*
====================
CastsShadows

	Lamps that id marked "noshadows" cast shadows in the direct light as well.
====================
*/
bool CastsShadows( Light l ) {
	return ( l.flags & ( LIGHT_NO_SHADOWS | LIGHT_FILL_SHADOWS ) ) != LIGHT_NO_SHADOWS;
}

const uint LIGHT_TILE			= 16u;	// pixels per light tile side
// in an entry of the tile lists: a shadowed light that gets to none of the tile's pixels
const uint TILE_LIGHT_DARK		= 0x80000000u;

// per view constants of the lighting passes, std140. Mirrors vkLightingConstants_t in vk_lighting.cpp.
struct LightingConstants {
	mat4	viewProj;			// world to Vulkan clip space (VK_ViewProjection)
	vec4	invRows[3];			// world position = invRows * ( ndc.x * w - w0.x, ndc.y * w - w0.y, w - w0.z )
	vec4	w0;					// xyz: translation column of viewProj rows 0, 1, 3; w: BounceLift, 0 = off
	vec4	viewOrigin;
	vec4	renderSize;			// width, height, 1 / width, 1 / height
	uvec4	counts;				// lights, tiles in x, tiles in y, lights per tile
	uvec4	options;			// LIGHTING_* bits, frame number, GI gather scale, lights after counts.x that only mirror images see
	vec4	shadow;				// x: bias, y: bias per view distance, z: light radius (soft shadows), w: most shadow rays per pixel, 0 = one per light
	vec4	ssdo;				// x: radius, y: strength, z: depth tolerance, w: GI intensity
	vec4	ssao;				// x: radius, y: strength, z: multi bounce, w: most pixels
	vec4	penumbra;			// x: render pixels per world unit at view distance 1, y: widest blur in pixels,
								// z: Own Shadow: distance around the eye where the player's body is, 0 = it casts no shadow, w: Lamp Overlap: r_vkLampOverlap
	mat4	prevViewProj;		// last frame's viewProj, without jitter differences that matter at tile size
	uvec4	shadowMemory;		// first tile of last frame's half, of this frame's half, tiles per row, 1 = in use
	vec4	prevRenderSize;		// width, height of last frame, 1 = last frame's half holds something, w: r_vkLightChoiceNoise
	CausticConstants	caustics;	// light ripples from water and glass (caustics.glsl)
};

const uint LIGHTING_SHADOWS		= 1u;
const uint LIGHTING_SSDO		= 2u;
const uint LIGHTING_VRCS		= 4u;
const uint LIGHTING_PBR			= 8u;	// GGX for PBR materials (r_pbr)
const uint LIGHTING_SPECULAR	= 16u;	// r_skipSpecular 0
// indirect diffuse from the GI final gather (r_vkGI)
const uint LIGHTING_GI			= 32u;
// ground truth ambient occlusion of the GI and ambient lights (r_vkSSAO)
const uint LIGHTING_SSAO		= 64u;
const uint LIGHTING_LINEAR		= 128u;	// r_vkLinearLight
const uint LIGHTING_TIGHT		= 512u;	// r_vkLightVolumes
const uint LIGHTING_AREAS		= 1024u;	// r_vkLightAreas
const uint LIGHTING_FILTER		= 256u;	// shadow_filter.comp finishes the lit image
const uint LIGHTING_BOUNCE_OPEN	= 4096u;	// no ambient occlusion on the bounce light (r_vkGIContact)
const uint LIGHTING_SHOW_BOUNCE	= 8192u;	// r_vkShowLighting 3
const uint LIGHTING_SHARP		= 2048u;	// r_vkVRCSSharp: half shadows get their rays per pixel
const uint LIGHTING_LAMP_SHAPES	= 16384u;	// r_vkLampShapes: highlights have the shape of their lamp

layout( set = 0, binding = 256, std140 ) uniform LightingBlock { LightingConstants lc; };

/*
====================
ShadowRayEnd

	Where a shadow ray towards a lamp ends. id put the "noshadows" lamps into their fixtures and grates, as nothing
	blocked them, so those rays stop short of the lamp.
	The player's own lamp isn't blocked by the hand, the gun and the body around it (lc.penumbra.z). Every ray to a lamp
	has to end here: the bounce light, the fog and the smoke once forgot the body, and got nothing from the flashlight.
	The sun's volume has all that can stand in its way; without an end at its border the ray would cross the whole level.
====================
*/
vec3 ShadowRayEnd( Light l, vec3 from, vec3 lamp ) {
	if ( ( l.flags & LIGHT_SUN ) != 0u ) {
		vec3 way = lamp - from;
		vec4 from4 = vec4( from, 1.0 );
		vec3 at = vec3( dot( l.volumeS, from4 ), dot( l.volumeT, from4 ), dot( l.falloff, from4 ) );
		vec3 speed = vec3( dot( l.volumeS.xyz, way ), dot( l.volumeT.xyz, way ), dot( l.falloff.xyz, way ) );
		vec3 border = ( step( vec3( 0.0 ), speed ) - at ) / mix( vec3( -1e-6 ), speed, notEqual( speed, vec3( 0.0 ) ) );
		return from + way * clamp( min( border.x, min( border.y, border.z ) ), 0.0, 1.0 );
	}
	if ( ( l.flags & LIGHT_HELD ) != 0u ) {
		vec3 way = lamp - from;
		lamp -= way * min( lc.penumbra.z / max( length( way ), 1.0 ), 0.9 );
	}
	if ( ( l.flags & LIGHT_FILL_SHADOWS ) == 0u ) {
		return lamp;
	}
	vec3 toLamp = lamp - from;
	return lamp - toLamp * min( 16.0 / max( length( toLamp ), 1.0 ), 0.25 );
}

/*
====================
ToLinear

	Doom 3 multiplied and added the values of its textures and lights as they are stored,
	which is the gamma encoded scale of a monitor. A product survives that, a sum doesn't: two lamps of 0.5 gave 1.0, four
	times the light, so rooms with several lights burned out and surfaces fell off to black too early. The lighting
	passes convert each texture and light color where they read it, add up amounts of light, and the lit image is
	converted back when it is drawn (lighting_composite.frag). One light on a surface that faces it looks as it always
	did, only the sums and the falloff around a shape change.
	The curve is a square instead of the monitor's 2.2: exact both ways and nearly free, and no eye tells them apart here.
====================
*/
vec3 ToLinear( vec3 c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? c * c : c;
}

/*
====================
ToLinear
====================
*/
float ToLinear( float c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? c * c : c;
}

/*
====================
BounceLift

	Dark paint takes up more of the bounce light than it would, or the color that the wall across throws on it drowns in
	the contrast. r_vkGIIntensity would lift the bright walls by as much, and those are the ones that burn out.
====================
*/
float BounceLift( vec3 albedo ) {
	return lc.w0.w > 0.0 ? pow( clamp( max( albedo.r, max( albedo.g, albedo.b ) ), 1e-4, 1.0 ), -lc.w0.w ) : 1.0;
}

/*
====================
Broken

	Infinite or not a number. Everything that averages over time has to ask: one such value stays
	in an average for good, the blurs hand it to its neighbors, and walls turn white or black patch by patch. By
	the bits, as compilers may assume that isnan() is never true.
====================
*/
bool Broken( vec4 v ) {
	return any( equal( floatBitsToUint( v ) & 0x7f800000u, uvec4( 0x7f800000u ) ) );
}

/*
====================
Broken
====================
*/
bool Broken( vec3 v ) {
	return Broken( vec4( v, 0.0 ) );
}

/*
====================
ToDisplay
====================
*/
vec3 ToDisplay( vec3 c ) {
	return ( lc.options.x & LIGHTING_LINEAR ) != 0u ? sqrt( max( c, vec3( 0.0 ) ) ) : c;
}

/*
====================
LampOverlap

	How many times the light of the linear sum the old sum shows: 1 for one lamp, 2 for two equal ones.

	id's levels were lit with sums of display values, where two equal lamps show twice as
	bright as one; as amounts of light they show 1.4 times as bright. Rooms with many lamps came out a fifth darker than the
	level designers left them. This gives most of that back (lc.penumbra.w, r_vkLampOverlap), evenly over a pixel, so the
	colours and shapes of the linear sum stay. Where one lamp shines alone, or the others are in shadow, nothing changes.
	Cost: one square root per light and pixel, no reads.
====================
*/
float LampOverlap( float shown, vec3 sum ) {
	return max( shown * shown / max( Luminance( sum ), 1e-7 ), 1.0 );
}

// instead of the overlap: the light is a sum of display values (blood)
const float OVERLAP_WET = -1.0;

/*
====================
OverlapGain

	Arrived, possible: the light with and without the shadows
====================
*/
float OverlapGain( float overlap, float arrived, float possible ) {
	return pow( max( overlap * min( arrived / max( possible, 1e-7 ), 1.0 ), 1.0 ), lc.penumbra.w );
}

/*
====================
PixelToNdc
====================
*/
vec2 PixelToNdc( ivec2 pixel ) {
	return vec2( ( float( pixel.x ) + 0.5 ) * lc.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * lc.renderSize.w * 2.0 );
}

/*
====================
ReconstructPosition

	Clip x = row0 . p + w0.x, clip y = row1 . p + w0.y, clip w = row3 . p + w0.z: solved for p
====================
*/
vec3 ReconstructPosition( vec2 ndc, float w ) {
	vec3 r = vec3( ndc.x * w - lc.w0.x, ndc.y * w - lc.w0.y, w - lc.w0.z );
	return vec3( dot( lc.invRows[0].xyz, r ), dot( lc.invRows[1].xyz, r ), dot( lc.invRows[2].xyz, r ) );
}

/*
====================
InterleavedGradientNoise

	Interleaved gradient noise (Jimenez 2014): per pixel rotation of sample patterns
====================
*/
float InterleavedGradientNoise( vec2 pixel, uint frame ) {
	pixel += float( frame % 64u ) * 5.588238;
	return fract( 52.9829189 * fract( dot( pixel, vec2( 0.06711056, 0.00583715 ) ) ) );
}

#include "lamp_shape.glsl"
