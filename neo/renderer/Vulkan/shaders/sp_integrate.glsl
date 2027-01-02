// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// from probes to gather pixels: a blend of the probes around that sit on the pixel's surface,
// written where gi_gather.comp puts its rays' result, so the temporal filter and the lighting pass don't change.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#ifdef SP_NEAR
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#endif
#include "lighting_common.glsl"
#define GI_SAMPLE_VOLUMES
layout( set = 0, binding = 19 ) uniform texture2D probeIrradiance;
layout( set = 0, binding = 20 ) uniform texture2D probeVisibility;
layout( std430, set = 0, binding = 22 ) readonly buffer ProbeStates { ivec4 probeStates[]; };
#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
#ifdef SP_NEAR
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];
#endif
#include "gi_common.glsl"
#ifdef SP_NEAR
#include "rt_shadow.glsl"
#include "gi_trace.glsl"
#endif
#include "sp_common.glsl"

layout( local_size_x = 8, local_size_y = 8 ) in;

layout( set = 0, binding = 1 ) uniform texture2D viewDepth;
layout( set = 0, binding = 2 ) uniform utexture2D ids;
layout( set = 0, binding = 3 ) uniform texture2D gNormal;
layout( std430, set = 0, binding = 23 ) readonly buffer Probes { ScreenProbe probes[]; };
layout( std430, set = 0, binding = 24 ) readonly buffer Tiles { uvec4 tiles[]; };
layout( std430, set = 0, binding = 25 ) readonly buffer ProbeSH { ScreenProbeSH probeSH[]; };
layout( set = 0, binding = 394, rgba16f ) uniform writeonly image2D shR;
layout( set = 0, binding = 395, rgba16f ) uniform writeonly image2D shG;
layout( set = 0, binding = 396, rgba16f ) uniform writeonly image2D shB;
layout( set = 0, binding = 397, rgba16f ) uniform writeonly image2D guide;	// normal (octahedral), view depth, how far the history is to be trusted

#include "sp_geometry.glsl"

#ifdef SP_NEAR
#include "sp_near.glsl"
#endif

void main() {
	ivec2 g = ivec2( gl_GlobalInvocationID.xy );
	if ( any( greaterThanEqual( uvec2( g ), gc.gatherParams.xy ) ) ) {
		return;
	}
	// the same pixel of the block as in gi_gather.comp: gi_resolve.comp looks up its motion
	int scale = int( gc.gatherParams.z );
	uint cell = lc.options.y % uint( scale * scale );
	ivec2 pixel = min( g * scale + ivec2( int( cell ) % scale, int( cell ) / scale ), ivec2( lc.renderSize.xy ) - 1 );
	vec3 p, n;
	float w;
	if ( !SP_Surface( pixel, p, n, w ) ) {
		imageStore( shR, g, vec4( 0.0 ) );
		imageStore( shG, g, vec4( 0.0 ) );
		imageStore( shB, g, vec4( 0.0 ) );
		imageStore( guide, g, vec4( 0.0 ) );
		return;
	}
	ivec2 grid = ivec2( gc.spGrid.xy );
	float side = float( gc.spGrid.z );
	// a random step aside, averaged over the frames, hides the squares of the probe grid
	uint seed = PcgHash( uint( g.x ) + PcgHash( uint( g.y ) + PcgHash( lc.options.y ) ) );
	vec2 aside = vec2( float( seed & 0xffffu ), float( seed >> 16u ) ) / 65536.0 - 0.5;
	vec2 at = ( vec2( pixel ) - vec2( gc.spParams.xy ) ) / side + aside * 0.5;
	ivec2 base = ivec2( floor( at ) );
	vec2 f = at - vec2( base );
	float footprint = SP_PixelSize( w ) * side * 0.5 + 0.25;
	vec4 r = vec4( 0.0 ), gr = vec4( 0.0 ), b = vec4( 0.0 );
	float weights = 0.0, trust = 0.0;
	// Most probes on thin things are new in every frame. That says nothing about the pixels' own history, only a changed light does.
	bool steady = ( gc.cacheParams3.y & GIF_STEADY ) != 0u;
#ifdef SP_NEAR
	uint picked = SP_NONE;	// one of the probes, as likely as its share of the blend
	float pick = Rand( g, 1u );
#endif
	for ( int i = 0; i < 4; i++ ) {
		ivec2 o = ivec2( i & 1, i >> 1 );
		ivec2 t = clamp( base + o, ivec2( 0 ), grid - 1 );
		uint tile = SP_Index( t );
		vec2 bi = mix( 1.0 - f, f, vec2( o ) );
		float near = bi.x * bi.y;
		for ( uint k = 0u; k <= SP_TILE_EXTRA; k++ ) {
			uint probe = tile;
			float weight = near + 0.001;
			if ( k > 0u ) {
				probe = tiles[tile][k - 1u];
				if ( probe == SP_NONE ) {
					break;
				}
				vec2 apart = ( vec2( probes[probe].pixel & 0xffffu, probes[probe].pixel >> 16u ) - vec2( pixel ) ) / side;
				weight = max( 1.0 - length( apart ), 0.0 ) + 0.001;
			}
			if ( probes[probe].depth <= 0.0 ) {
				continue;
			}
			weight *= SP_Weight( probes[probe].position, SP_Normal( probes[probe].normal ), p, n, footprint );
			r += probeSH[probe].r * weight;
			gr += probeSH[probe].g * weight;
			b += probeSH[probe].b * weight;
			vec2 known = unpackHalf2x16( probes[probe].history );
			trust += ( steady ? known.y : known.x / float( gc.spParams.w ) ) * weight;
			weights += weight;
#ifdef SP_NEAR
			float chance = weight / max( weights, 1e-20 );
			if ( pick < chance ) {
				picked = probe;
				pick /= max( chance, 1e-6 );
			} else {
				pick = ( pick - chance ) / max( 1.0 - chance, 1e-6 );
			}
#endif
		}
	}
	if ( weights > 1e-5 ) {
		r /= weights;
		gr /= weights;
		b /= weights;
		trust /= weights;
	} else {
		// no probe shares this pixel's surface (more edges than extra probes): the irradiance volumes, as even light
		vec3 v = normalize( lc.viewOrigin.xyz - p );
		vec3 even = ( gc.gatherParams.w & GI_GATHER_VOLUMES ) != 0u ? SampleIrradianceVolumes( p, n, v ) / 0.282095 : vec3( 0.0 );
		r = vec4( even.r, 0.0, 0.0, 0.0 );
		gr = vec4( even.g, 0.0, 0.0, 0.0 );
		b = vec4( even.b, 0.0, 0.0, 0.0 );
		trust = 1.0;
#ifdef SP_NEAR
		picked = SP_NONE;
#endif
	}
#ifdef SP_NEAR
	if ( picked != SP_NONE ) {
		NearLight( g, p, n, w, picked, r, gr, b );
	}
#endif
	// the lighting pass compares bumped normals, so the guide holds the bumped one
	vec3 bumped = DecodeNormal( texelFetch( gNormal, pixel, 0 ).rg );
	imageStore( shR, g, r );
	imageStore( shG, g, gr );
	imageStore( shB, g, b );
	imageStore( guide, g, vec4( OctEncode( bumped ), w, trust ) );
}
