// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// one ray of the bounce light: through the depth buffer as far as that knows the way, then through
// the ray tracing world, its light from the radiance cache. Shared by the screen probes (sp_trace.glsl) and the fast
// gather (gi_fast.comp). Needs viewDepth, ids, gNormal, gEmissive, gAlbedo, pyramid, gParams, RAY_WORLD, RAY_MISS and
// sp_common.glsl first.

/*
====================
ToPixels
====================
*/
vec2 ToPixels( vec4 clip ) {
	vec2 ndc = clip.xy / clip.w;
	return vec2( ( ndc.x + 1.0 ) * 0.5 * lc.renderSize.x, ( 1.0 - ndc.y ) * 0.5 * lc.renderSize.y );
}

/*
====================
TraceScreen

	Walks the nearest depth pyramid. True: the ray hits what pixel px shows, at distance t. False: nothing is in the way
	up to t, what follows isn't known (behind something, off screen, end of the walk).
====================
*/
bool TraceScreen( vec3 origin, vec3 dir, float tMax, out float t, out ivec2 px ) {
	t = 0.0;
	px = ivec2( 0 );
	vec4 c0 = lc.viewProj * vec4( origin, 1.0 );
	vec4 dc = lc.viewProj * vec4( dir, 0.0 );
	if ( c0.w <= 4.0 ) {
		return false;
	}
	if ( dc.w < 0.0 ) {
		tMax = min( tMax, ( c0.w - 2.0 ) / -dc.w );
	}
	vec4 c1 = c0 + dc * tMax;
	vec2 a = ToPixels( c0 ), d = ToPixels( c1 ) - a;
	float k0 = 1.0 / c0.w, k1 = 1.0 / c1.w;
	float len = max( abs( d.x ), abs( d.y ) );
	if ( len < 2.0 ) {
		return false;	// towards or away from the camera: one pixel says nothing about it
	}
	d = mix( d, vec2( 1e-6 ), lessThan( abs( d ), vec2( 1e-6 ) ) );
	vec2 size = lc.renderSize.xy;
	vec2 edge = ( mix( vec2( 0.0 ), size, greaterThan( d, vec2( 0.0 ) ) ) - a ) / d;
	float sEnd = clamp( min( edge.x, edge.y ), 0.0, 1.0 );
	float s = 1.5 / len;		// past the pixel the ray starts in
	int level = 1;
	int steps = int( gc.spParams2.y );
	for ( int i = 0; i < steps && s < sEnd; i++ ) {
		float cellSize = float( 1 << level );
		vec2 at = a + d * ( s + 0.01 / len );
		ivec2 cell = ivec2( floor( at / cellSize ) );
		vec2 border = ( vec2( cell ) + mix( vec2( 0.0 ), vec2( 1.0 ), greaterThan( d, vec2( 0.0 ) ) ) ) * cellSize;
		vec2 exits = ( border - a ) / d;
		float next = min( max( min( exits.x, exits.y ), s + 0.01 / len ), sEnd );
		float kIn = mix( k0, k1, s ), kOut = mix( k0, k1, next );
		if ( level > 0 ) {
			if ( min( kIn, kOut ) > texelFetch( pyramid, cell, level - 1 ).r ) {
				s = next;
				level = min( level + 1, 4 );
			} else {
				level--;
			}
			continue;
		}
		ivec2 p = clamp( cell, ivec2( 0 ), ivec2( size ) - 1 );
		if ( texelFetch( ids, p, 0 ).r != VIS_EMPTY ) {
			float w = texelFetch( viewDepth, p, 0 ).r;
			float slack = SP_PixelSize( w ) * 2.0 + w * 0.002;
			float farW = 1.0 / min( kIn, kOut ), nearW = 1.0 / max( kIn, kOut );
			if ( farW > w + slack ) {
				float mid = ( s + next ) * 0.5;
				t = tMax * s * k1 / mix( k0, k1, s );
				if ( nearW < w + gc.spParams2.z * ( 1.0 + w * 0.01 ) && dot( DecodeNormal( texelFetch( gNormal, p, 0 ).rg ), dir ) < 0.0 ) {
					t = tMax * mid * k1 / mix( k0, k1, mid );
					px = p;
					return true;
				}
				return false;	// it went behind something
			}
		}
		s = next;
		level = 1;
	}
	s = min( s, sEnd );
	t = tMax * s * k1 / mix( k0, k1, s );
	return false;
}

/*
====================
EntryRadiance

	The light a ray brings from a cache entry, or from its surface while the entry has none
====================
*/
vec3 EntryRadiance( uint index, vec3 p, vec3 n, vec3 albedo, vec3 emissive, vec3 dir, out float change ) {
	change = 0.0;
	bool shaded;
	vec3 radiance = CacheBounceRadiance( index, shaded );
	if ( shaded ) {
		change = cacheEntries[index].radiance.a;
	} else {
		radiance = emissive;
		if ( ( gc.gatherParams.w & GI_GATHER_VOLUMES ) != 0u ) {
			radiance += albedo * BounceGain( albedo ) * SampleIrradianceVolumes( p, n, -dir );
		}
	}
	return radiance;
}

/*
====================
ScreenRay

	The part of a ray that the depth buffer can answer. rgb: radiance, a: distance; false: go on in the world from start.
	reach: how far to walk, gc.spParams2.x at most is what the depth buffer is good for
====================
*/
bool ScreenRay( vec3 origin, vec3 dir, float reach, out vec4 result, out float change, out float start ) {
	result = vec4( 0.0 );
	change = 0.0;
	start = 0.0;
	if ( ( gc.spParams.z & SPF_SCREEN_TRACE ) == 0u ) {
		return false;
	}
	float t;
	ivec2 px;
	if ( !TraceScreen( origin, dir, reach, t, px ) ) {
		start = max( t * 0.98 - 1.0, 0.0 );
		return false;
	}
	if ( ScreenGlowsAt( origin, dir, t ) ) {
		start = max( t - 3.0, 0.0 );
		return false;
	}
	vec3 p = ReconstructPosition( PixelToNdc( px ), texelFetch( viewDepth, px, 0 ).r );
	vec3 n = DecodeNormal( texelFetch( gNormal, px, 0 ).rg );
	vec3 albedo = vec3( 0.0 ), emissive = vec3( 0.0 );
	uint index = CacheFindReady( p, n );
	if ( index == ~0u ) {
		albedo = ToLinear( texelFetch( gAlbedo, px, 0 ).rgb );
		vec2 params = texelFetch( gParams, px, 0 ).rg;
		if ( ShadingIsPBR( uint( params.g * 255.0 + 0.5 ) ) && BounceBoost() <= 0.0 ) {
			albedo *= 1.0 - params.r;
		}
		emissive = ToLinear( texelFetch( gEmissive, px, 0 ).rgb );
		index = CacheFindOrInsert( p, n, albedo, emissive );
	}
	result = vec4( EntryRadiance( index, p, n, albedo, emissive, dir, change ), t );
	return true;
}

/*
====================
WorldRay

	The rest of it, up to reach. kind: RAY_WORLD or RAY_MISS
====================
*/
vec4 WorldRay( vec3 origin, vec3 dir, float start, float reach, out uint kind, out float change ) {
	change = 0.0;
	SceneHit hit;
	SceneHitSource source;
	if ( TraceSceneSurface( origin + dir * start, dir, max( reach - start, 1.0 ), hit, source ) ) {
		kind = RAY_WORLD;
		float t = hit.t + start;
		if ( hit.backFace ) {
			return vec4( 0.0, 0.0, 0.0, t );
		}
		uint index = CacheForHit( source, dir, hit );
		return vec4( EntryRadiance( index, hit.position, hit.normal, hit.albedo, hit.emissive, dir, change ), t );
	}
	kind = RAY_MISS;
	vec3 rest = vec3( 0.0 );
	if ( ( gc.gatherParams.w & GI_GATHER_VOLUMES ) != 0u ) {
		rest = SampleIrradianceVolumes( origin + dir * reach, dir, -dir );
	}
	return vec4( rest, reach );
}
