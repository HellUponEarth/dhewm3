// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// What AMD's FidelityFX Denoiser (MIT, neo/libs/fsr3upscaler/denoiser, unchanged) asks its host for: how to read our images,
// and where to put its results. It takes the place of AMD's ffx_denoiser_reflections_callbacks_glsl.h, because our images
// hold other things: the guide has normal, distance and roughness in one, and the variance travels in the alpha channel.
// vk_denoiser.cpp has the order of the passes.
//
// AMD's constants are made for meters, Doom 3's units are inches, so distances are scaled on the way in. The light is, too,
// and back on the way out: AMD's prefilter weighs a neighbor by how much brighter it is, in absolute numbers, which costs
// a room 4 to 9% of its light at 8 and 2 to 7% at 0.5, where the picture also was closest to the unfiltered one.
#define FFX_GPU 1
#define FFX_GLSL 1
#define FFX_HALF 0
#include "ffx_core.h"
#include "math.glsl"

layout( local_size_x = 8, local_size_y = 8 ) in;

struct DenoiseConstants {
	mat4	invProjection;		// screen position and 1 / distance to a point in front of the camera (meters)
	mat4	invView;			// from there to the world, seen from this frame's camera
	mat4	prevViewProjection;	// from there to last frame's screen
	ivec4	size;				// xy: of this signal's view, zw: of its images, which can be larger
	ivec4	pixel;				// x: pixels of the G-buffer per texel and side, yz: the one that was traced, w: DENOISE_* flags
	vec4	params;				// x: light scale, y: meters per unit, z: stability, w: most frames
};

const int DENOISE_HISTORY	= 1;	// last frame's images are valid
const int DENOISE_DIFFUSE	= 2;	// light on the surface, which moves with it; without: a mirror image
const int DENOISE_REACT		= 4;	// r_vkDenoiserReact
const int DENOISE_DARK		= 8;	// r_vkDenoiserDark

layout( set = 0, binding = 256, std140 ) uniform DenoiseBlock { DenoiseConstants dn; };

layout( set = 0, binding = 0 ) uniform texture2D signalImage;		// rgb, a: length of the reflected ray (0: ask the neighbors, less: unknown), or the variance
layout( set = 0, binding = 1 ) uniform texture2D guide;				// octahedral normal, view distance (0: no surface), roughness
#ifdef DENOISE_REPROJECT
layout( set = 0, binding = 2 ) uniform texture2D prevGuide;
layout( set = 0, binding = 3 ) uniform texture2D motion;			// uv now - uv last frame
layout( set = 0, binding = 4 ) uniform texture2D historyImage;		// rgb, a: variance
layout( set = 0, binding = 5 ) uniform texture2D historyCount;
layout( set = 0, binding = 385, rgba16f ) uniform writeonly image2D outAverage;	// one texel for 8 x 8
layout( set = 0, binding = 386, r16f ) uniform writeonly image2D outCount;
layout( set = 0, binding = 387, rgba16f ) uniform writeonly image2D outChange;	// one texel for 8 x 8: light now, light before, square of the change, pixels
#else
layout( set = 0, binding = 2 ) uniform texture2D averageImage;
#endif
#ifdef DENOISE_RESOLVE
layout( set = 0, binding = 3 ) uniform texture2D reprojectedImage;
layout( set = 0, binding = 4 ) uniform texture2D changeImage;
layout( set = 0, binding = 385, r16f ) uniform image2D countImage;
#endif
layout( set = 0, binding = 384, rgba16f ) uniform writeonly image2D outImage;	// rgb, a: variance
layout( set = 0, binding = 128 ) uniform sampler linearClamp;

// AMD's functions store the light and its variance apart from each other; main() writes them together
vec3 resultRadiance = vec3( 0.0 );
float resultVariance = 0.0;
float resultCount = 0.0;

const float LARGEST = 60000.0;			// 16 bit floats end at 65504

/*
====================
LightIn

	One broken pixel would spread through the filters and stay in the history
====================
*/
vec3 LightIn( vec3 c ) {
	bvec3 broken = equal( floatBitsToUint( c ) & 0x7f800000u, uvec3( 0x7f800000u ) );
	return any( broken ) ? vec3( 0.0 ) : clamp( c * dn.params.x, vec3( 0.0 ), vec3( LARGEST ) );
}

/*
====================
LightOut
====================
*/
vec3 LightOut( vec3 c ) {
	return c / dn.params.x;
}

/*
====================
ViewUV

	The images are as large as the largest view, dynamic resolution uses less of them. Half a texel inside, so that nothing
	from an older, larger view gets in.
====================
*/
vec2 ViewUV( vec2 uv ) {
	return clamp( uv * vec2( dn.size.xy ), vec2( 0.5 ), vec2( dn.size.xy ) - 0.5 ) / vec2( dn.size.zw );
}

/*
====================
DepthOf

	1 / meters, the depth that DenoiseConstants.invProjection takes. 0 = infinitely far away = nothing there.
====================
*/
float DepthOf( float viewDistance ) {
	return viewDistance > 0.0 ? 1.0 / ( viewDistance * dn.params.y ) : 0.0;
}

/*
====================
GuideNormal
====================
*/
vec3 GuideNormal( vec4 g ) {
	return g.z > 0.0 ? OctDecode( g.xy ) : vec3( 0.0, 0.0, 1.0 );
}

/*
================================================================================================

	Called by AMD's headers

================================================================================================
*/

// where the mirror image was can't be asked for a surface that moved on its own, nor for light that lies on the surface.
// Last frame's camera then answers with a place far outside the screen, whose normal never fits.
bool onlySurface = false;
const float NOWHERE = -8.0;
const mat4 TO_NOWHERE = mat4( vec4( 0.0 ), vec4( 0.0 ), vec4( 0.0 ), vec4( 2.0 * NOWHERE - 1.0, 1.0 - 2.0 * NOWHERE, 0.0, 1.0 ) );
vec3 thisNormal = vec3( 0.0, 0.0, 1.0 );
float framesKept = 0.0;		// for the resolve: the count that is left after a change

mat4 InvProjection() { return dn.invProjection; }
mat4 InvView() { return dn.invView; }
mat4 PrevViewProjection() { return onlySurface ? TO_NOWHERE : dn.prevViewProjection; }
uvec2 RenderSize() { return uvec2( dn.size.xy ); }
vec2 InverseRenderSize() { return 1.0 / vec2( dn.size.xy ); }
float TemporalStabilityFactor() { return dn.params.z; }
uint GetDenoiserTile( uint group ) { return 0u; }		// for AMD's own main functions, which we don't use

// Pixels without a surface have roughness 2, all others are denoised
float RoughnessThreshold() { return 1.5; }

float FFX_DNSR_Reflections_LoadRoughness( ivec2 p ) {
	vec4 g = texelFetch( guide, p, 0 );
	return g.z <= 0.0 ? 2.0 : ( dn.pixel.w & DENOISE_DIFFUSE ) != 0 ? 1.0 : g.w * g.w;
}

vec3 FFX_DENOISER_LoadWorldSpaceNormal( ivec2 p ) { return GuideNormal( texelFetch( guide, p, 0 ) ); }
vec3 FFX_DNSR_Reflections_LoadWorldSpaceNormal( ivec2 p ) { return FFX_DENOISER_LoadWorldSpaceNormal( p ); }
float FFX_DENOISER_LoadDepth( ivec2 p, int mip ) { return DepthOf( texelFetch( guide, p, 0 ).z ); }
float FFX_DNSR_Reflections_LoadDepth( ivec2 p ) { return FFX_DENOISER_LoadDepth( p, 0 ); }

vec3 LoadRadiance( ivec3 p ) {
	return LightIn( texelFetch( signalImage, clamp( p.xy, ivec2( 0 ), dn.size.xy - 1 ), 0 ).rgb );
}

#ifdef DENOISE_RESOLVE
// AMD's resolve takes a black pixel for one without a reflection and throws its history away. With one ray per pixel in a dark
// room most rays find nothing, which left black dots, so black is lifted just over that limit (RADIANCE_THRESHOLD).
const float NOT_BLACK = 0.00004;
vec3 FFX_DNSR_Reflections_LoadRadiance( ivec2 p ) { return max( LoadRadiance( ivec3( p, 0 ) ), vec3( NOT_BLACK ) ); }
#else
vec3 FFX_DNSR_Reflections_LoadRadiance( ivec2 p ) { return LoadRadiance( ivec3( p, 0 ) ); }
#endif

#ifdef DENOISE_REPROJECT
vec2 FFX_DNSR_Reflections_LoadMotionVector( ivec2 p ) { return -texelFetch( motion, p * dn.pixel.x + dn.pixel.yz, 0 ).rg; }

float FFX_DNSR_Reflections_LoadRayLength( ivec2 p ) {
	float distance = texelFetch( signalImage, p, 0 ).a;
	if ( distance == 0.0 ) {
		// The path tracer sends a pixel's ray either into the mirror image or over the surface. The neighbors know how far
		// away the image is when this pixel doesn't.
		for ( int i = 0; i < 9; i++ ) {
			float d = texelFetch( signalImage, clamp( p + ivec2( i % 3, i / 3 ) - 1, ivec2( 0 ), dn.size.xy - 1 ), 0 ).a;
			distance = d > 0.0 && ( distance <= 0.0 || d < distance ) ? d : distance;
		}
	}
	return max( distance, 0.0 ) * dn.params.y;
}

vec3 FFX_DNSR_Reflections_LoadRadianceHistory( ivec2 p ) { return LightIn( texelFetch( historyImage, clamp( p, ivec2( 0 ), dn.size.xy - 1 ), 0 ).rgb ); }
vec3 FFX_DNSR_Reflections_SampleRadianceHistory( vec2 uv ) { return LightIn( textureLod( sampler2D( historyImage, linearClamp ), ViewUV( uv ), 0.0 ).rgb ); }
float FFX_DNSR_Reflections_SampleVarianceHistory( vec2 uv ) { return textureLod( sampler2D( historyImage, linearClamp ), ViewUV( uv ), 0.0 ).a; }

float FFX_DNSR_Reflections_SampleRoughnessHistory( vec2 uv ) {
	float r = textureLod( sampler2D( prevGuide, linearClamp ), ViewUV( uv ), 0.0 ).a;
	return ( dn.pixel.w & DENOISE_DIFFUSE ) != 0 ? 1.0 : r * r;
}

float FFX_DNSR_Reflections_LoadDepthHistory( ivec2 p ) { return DepthOf( texelFetch( prevGuide, clamp( p, ivec2( 0 ), dn.size.xy - 1 ), 0 ).z ); }
float FFX_DNSR_Reflections_SampleDepthHistory( vec2 uv ) { return DepthOf( textureLod( sampler2D( prevGuide, linearClamp ), ViewUV( uv ), 0.0 ).z ); }

vec3 FFX_DNSR_Reflections_LoadWorldSpaceNormalHistory( ivec2 p ) {
	return ( dn.pixel.w & DENOISE_HISTORY ) != 0 ? GuideNormal( texelFetch( prevGuide, clamp( p, ivec2( 0 ), dn.size.xy - 1 ), 0 ) ) : -thisNormal;
}

vec3 FFX_DNSR_Reflections_SampleWorldSpaceNormalHistory( vec2 uv ) {
	if ( ( dn.pixel.w & DENOISE_HISTORY ) == 0 || uv.x < NOWHERE * 0.5 ) {
		return -thisNormal;
	}
	return GuideNormal( textureLod( sampler2D( prevGuide, linearClamp ), ViewUV( uv ), 0.0 ) );
}

float FFX_DNSR_Reflections_SampleNumSamplesHistory( vec2 uv ) {
	return ( dn.pixel.w & DENOISE_HISTORY ) != 0 ? textureLod( sampler2D( historyCount, linearClamp ), ViewUV( uv ), 0.0 ).r : 0.0;
}

void FFX_DNSR_Reflections_StoreRadianceReprojected( ivec2 p, vec3 c ) { resultRadiance = c; }
void FFX_DNSR_Reflections_StoreVariance( ivec2 p, float variance ) { resultVariance = variance; }
void FFX_DNSR_Reflections_StoreNumSamples( ivec2 p, float count ) { resultCount = count; }
void FFX_DNSR_Reflections_StoreAverageRadiance( ivec2 p, vec3 c ) { imageStore( outAverage, p, vec4( LightOut( c ), 0.0 ) ); }
#else
vec3 FFX_DNSR_Reflections_SampleAverageRadiance( vec2 uv ) {
	// AMD divides the pixel by a size rounded up to blocks of 8, and rounds sizes that don't fit by 8 too many
	ivec2 rounded = ( dn.size.xy & 7 ) == ivec2( 0 ) ? dn.size.xy : dn.size.xy + 8;
	vec2 blocks = vec2( ( dn.size.xy + 7 ) / 8 );
	vec2 texel = clamp( uv * vec2( rounded ) / 8.0, vec2( 0.5 ), blocks - 0.5 );
	return LightIn( textureLod( sampler2D( averageImage, linearClamp ), texel / vec2( textureSize( averageImage, 0 ) ), 0.0 ).rgb );
}
#endif

#ifdef DENOISE_PREFILTER
layout( set = 0, binding = 3 ) uniform texture2D varianceImage;		// in the alpha channel
float LoadVariance( ivec3 p ) { return texelFetch( varianceImage, clamp( p.xy, ivec2( 0 ), dn.size.xy - 1 ), 0 ).a; }

void FFX_DNSR_Reflections_StorePrefilteredReflections( ivec2 p, vec3 c, float variance ) {
	resultRadiance = c;
	resultVariance = variance;
}
#endif

#ifdef DENOISE_RESOLVE
float FFX_DNSR_Reflections_LoadVariance( ivec2 p ) { return texelFetch( signalImage, p, 0 ).a; }
float FFX_DNSR_Reflections_LoadNumSamples( ivec2 p ) { return framesKept; }
vec3 FFX_DNSR_Reflections_LoadRadianceReprojected( ivec2 p ) { return LightIn( texelFetch( reprojectedImage, p, 0 ).rgb ); }

void FFX_DNSR_Reflections_StoreTemporalAccumulation( ivec2 p, vec3 c, float variance ) {
	resultRadiance = c;
	resultVariance = variance;
}
#endif

/*
====================
StoreResult
====================
*/
void StoreResult( ivec2 p ) {
	if ( all( lessThan( p, dn.size.xy ) ) ) {
		imageStore( outImage, p, texelFetch( guide, p, 0 ).z > 0.0 ? vec4( LightOut( resultRadiance ), resultVariance ) : vec4( 0.0 ) );
	}
}
