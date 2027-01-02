// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef CAUSTICS_GLSL
#define CAUSTICS_GLSL
// Light ripples from water and glass (r_vkCaustics), for the deferred lighting and the path tracer.
//
// Water with waves on it is a sheet of weak lenses: where the surface curves one way it gathers the light that crosses or
// leaves it, where it curves the other way it spreads it. That is the moving net of light on the bottom of a pool and on
// the wall above it. Old window glass does the same far more weakly, and both mirror a few percent of a lamp's light.
//
// Rays could find that light only by the thousands (docs/Caustics.md). Here it is worked out instead, per pixel and lamp:
//
//  - the surface is a flat rectangle (lc.caustics.surfaces, from renderer/Caustics.cpp) with waves on it, a sum of eight
//    sine waves from long to short, moving on water and still in glass;
//  - light that went through it: the straight line from the lamp to the pixel crosses the rectangle at a point;
//    light that it mirrored: the line from the lamp's mirror image to the pixel does;
//  - at that point the waves have a curvature, known exactly because they are sines. Light that leaves a surface of
//    curvature H is, after a way of d, 1 / | det( 1 - d * bend * H ) | times as dense: the lens formula (CausticFocus).
//
// What is given up for the price: the point is where the light would cross a flat surface, so the lines of a ripple are
// where they would be for small waves only, and where real light folds over itself several times the waves fade out one
// by one instead. A lamp's size and a pixel's size blur each wave by its own length, which also keeps the pattern from
// flickering in the distance.
//
// Needs lighting_common.glsl (lc, Light), rt_shadow.glsl (SampleLod, the shadow rays) and a light list named lights[].

#include "light_color.glsl"

const int CAUSTIC_WAVES = 8;	// CAUSTICS_WAVES
// direction x, y; wave number and slope relative to the surface's (causticWaveNumbers in Caustics.cpp has the same
// wave numbers, for the speeds). Short waves are less steep, as on real water.
const vec4 CAUSTIC_WAVE[CAUSTIC_WAVES] = vec4[](
	vec4( 0.955, 0.296, 1.0, 1.0 ), vec4( -0.323, 0.946, 1.55, 1.0 ), vec4( -0.967, -0.256, 2.4, 0.9 ), vec4( -0.112, -0.994, 3.7, 0.9 ),
	vec4( 0.622, 0.783, 5.8, 0.8 ), vec4( 0.709, -0.706, 8.9, 0.7 ), vec4( -0.737, 0.676, 13.8, 0.6 ), vec4( 0.416, -0.909, 21.4, 0.5 ) );
// where the waves of glass stand
const float CAUSTIC_STILL[CAUSTIC_WAVES] = float[]( 0.4, 2.9, 5.1, 1.3, 3.8, 0.9, 4.6, 2.2 );
// The lamps are three times the size of their fixtures, for shadows that look soft (r_vkLampScale). A lamp that
// large would smear every ripple away, so the ripples count a third of it.
const float CAUSTIC_LAMP = 0.33;

/*
====================
CausticsNear

	Bit n: p is where the ripples of surface n can show
====================
*/
uint CausticsNear( vec3 p ) {
	uint near = 0u;
	for ( uint i = 0u; i < lc.caustics.counts.x; i++ ) {
		if ( all( greaterThan( p, lc.caustics.surfaces[i].boundsMin.xyz ) ) && all( lessThan( p, lc.caustics.surfaces[i].boundsMax.xyz ) ) ) {
			near |= 1u << i;
		}
	}
	return near;
}

/*
====================
CausticPast

	A wave whose focus the light has long passed (curvature times way far above 1) has folded the light over itself many
	times, which evens it out again: its share falls off instead of growing without end
====================
*/
float CausticPast( float c ) {
	return c / ( 1.0 + c * c );
}

/*
====================
CausticFocus

	How many times the light without waves arrives, for light that left surface n at uv (in the rectangle, world units
	from its middle; at: the same point in the world)
	+ spread: how far a unit of slope has moved the light sideways by now
	+ blur: the width that the lamp's size and the pixel's size smear the light over, both in world units
====================
*/
float CausticFocus( int n, vec2 uv, vec3 at, float spread, float blur ) {
	float slope = lc.caustics.surfaces[n].boundsMin.w;
	float longest = lc.caustics.surfaces[n].boundsMax.w;
	bool moving = lc.caustics.surfaces[n].wave.x > 0.0;
	vec3 h = vec3( 0.0 );		// xx, yy, xy of the height's second derivative, times spread
	float variance = 0.0;
	for ( int i = 0; i < CAUSTIC_WAVES; i++ ) {
		vec4 wave = CAUSTIC_WAVE[i];
		float k = longest * wave.z;
		float smear = k * blur;
		float c = CausticPast( spread * slope * wave.w * k ) * exp( -0.5 * smear * smear );
		float phase = moving ? lc.caustics.phases[i >> 2][i & 3] : CAUSTIC_STILL[i];
		// straight wave fronts side by side look like a quilt: each train sways a little along its fronts
		float sway = 1.3 * sin( dot( vec2( -wave.y, wave.x ), uv ) * k * 0.37 + float( i ) * 1.7 );
		float s = c * sin( dot( wave.xy, uv ) * k - phase + sway );
		h += s * vec3( wave.x * wave.x, wave.y * wave.y, wave.x * wave.y );
		variance += 0.5 * c * c;
	}
	// what walks or falls through the water (LiquidRipples.cpp); the field holds slopes, a cell apart
	float field = lc.caustics.surfaces[n].wave.y;
	if ( field > 0.0 && lc.caustics.ripple.x != 0.0 ) {
		float cell = lc.caustics.params.y;
		vec2 st = at.xy * lc.caustics.ripple.xy + lc.caustics.ripple.zw;
		vec2 dx = vec2( cell * lc.caustics.ripple.x, 0.0 ), dy = vec2( 0.0, cell * lc.caustics.ripple.y );
		vec2 along = SampleLod( lc.caustics.counts.y, st + dx, 0.0 ).rg - SampleLod( lc.caustics.counts.y, st - dx, 0.0 ).rg;
		vec2 across = SampleLod( lc.caustics.counts.y, st + dy, 0.0 ).rg - SampleLod( lc.caustics.counts.y, st - dy, 0.0 ).rg;
		// a slope of 1 is 127 of 255 steps
		float smear = blur / cell;
		float scale = field * spread * ( 255.0 / 127.0 ) / ( 2.0 * cell ) * exp( -0.5 * smear * smear );
		vec3 f = scale * vec3( along.x, across.y, 0.5 * ( along.y + across.x ) );
		float size = length( f );
		if ( size > 0.0 ) {
			f *= CausticPast( size ) / size;
			variance += 0.5 * dot( f, f );
			h += f;
		}
	}
	float det = ( 1.0 - h.x ) * ( 1.0 - h.y ) - h.z * h.z;
	// the lines of a ripple are as bright as the lamp is small; on average the light is what came
	return min( 1.0 / max( abs( det ), 1e-3 ), lc.caustics.params.x ) / ( 1.0 + min( variance, 2.0 ) );
}

/*
====================
CausticCrossing

	Where the straight line from p to the point from crosses surface n; false when it doesn't, or misses the rectangle
	+ edge: how far inside the rectangle
====================
*/
bool CausticCrossing( int n, vec3 p, vec3 from, out vec3 at, out vec2 uv, out float edge ) {
	vec3 center = lc.caustics.surfaces[n].center.xyz;
	vec3 normal = lc.caustics.surfaces[n].normal.xyz;
	float dp = dot( normal, p - center );
	float df = dot( normal, from - center );
	if ( dp * df >= 0.0 ) {
		return false;	// both on one side
	}
	at = p + ( from - p ) * ( dp / ( dp - df ) );
	vec3 local = at - center;
	uv = vec2( dot( local, lc.caustics.surfaces[n].axisU.xyz ), dot( local, lc.caustics.surfaces[n].axisV.xyz ) );
	edge = min( lc.caustics.surfaces[n].axisU.w - abs( uv.x ), lc.caustics.surfaces[n].axisV.w - abs( uv.y ) );
	return edge > 0.0;
}

/*
====================
CausticThrough

	What the surfaces that a lamp's light crossed on its way to p made of it: 1 = nothing, more = gathered here
	+ near: CausticsNear( p ), footprint: the size of the pixel at p in world units
====================
*/
float CausticThrough( Light l, vec3 p, uint near, float footprint ) {
	float gain = 1.0;
	while ( near != 0u ) {
		int n = findLSB( near );
		near &= near - 1u;
		float strength = lc.caustics.surfaces[n].wave.w;
		vec3 at;
		vec2 uv;
		float edge;
		if ( strength <= 0.0 || !CausticCrossing( n, p, l.origin.xyz, at, uv, edge ) ) {
			continue;
		}
		float behind = distance( at, p );
		float blur = CAUSTIC_LAMP * l.origin.w * behind / max( distance( at, l.origin.xyz ), 1.0 ) + footprint;
		float focus = CausticFocus( n, uv, at, behind * lc.caustics.surfaces[n].normal.w, blur );
		// the rectangle is wider than a pool that isn't one: no hard line where it ends
		gain *= mix( 1.0, focus, clamp( edge * 0.25, 0.0, 1.0 ) * min( strength, 1.0 ) );
	}
	return gain;
}

/*
====================
CausticMirrored

	The light that the surfaces near p mirror onto it from their lamps, times N.L: what a matt surface shows of it
	once multiplied by its color. Linear light.
	+ rayOrigin: p moved off its surface, for the shadow rays
====================
*/
vec3 CausticMirrored( vec3 p, vec3 normal, vec3 rayOrigin, uint near, float footprint ) {
	vec3 total = vec3( 0.0 );
	while ( near != 0u ) {
		int n = findLSB( near );
		near &= near - 1u;
		float straight = lc.caustics.surfaces[n].center.w;
		if ( straight <= 0.0 ) {
			continue;
		}
		vec3 center = lc.caustics.surfaces[n].center.xyz;
		vec3 mirror = lc.caustics.surfaces[n].normal.xyz;
		float height = dot( mirror, p - center );
		for ( int j = 0; j < 4; j++ ) {
			uint index = lc.caustics.surfaces[n].lights[j];
			if ( index == CAUSTIC_NO_LIGHT ) {
				break;
			}
			Light l = lights[index];
			float lampHeight = dot( mirror, l.origin.xyz - center );
			if ( height * lampHeight <= 0.0 ) {
				continue;	// the lamp is behind the surface: CausticThrough()
			}
			vec3 image = l.origin.xyz - mirror * ( 2.0 * lampHeight );
			vec3 at;
			vec2 uv;
			float edge;
			if ( !CausticCrossing( n, p, image, at, uv, edge ) ) {
				continue;
			}
			vec3 toImage = normalize( image - p );
			float nl = dot( normal, toImage );
			if ( nl <= 0.0 ) {
				continue;
			}
			vec3 light = ToLinear( LightColorAt( l, at ) );
			if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
				continue;
			}
			float before = max( distance( l.origin.xyz, at ), 1.0 );
			float after = distance( at, p );
			// Schlick's Fresnel: little seen straight on, all of it at a flat angle
			float cosine = abs( lampHeight ) / before;
			float mirrored = straight + ( 1.0 - straight ) * pow( 1.0 - cosine, 5.0 );
			// the light image holds the lamp's light at the surface; from there it thins out on its way like any light
			float thinned = ( l.flags & LIGHT_PARALLEL ) != 0u ? 1.0 : before * before / ( ( before + after ) * ( before + after ) );
			float blur = CAUSTIC_LAMP * l.origin.w * after / before + footprint;
			float focus = CausticFocus( n, uv, at, after * lc.caustics.surfaces[n].wave.z, blur );
			light *= mirrored * thinned * focus * nl * clamp( edge * 0.25, 0.0, 1.0 );
			if ( max( light.r, max( light.g, light.b ) ) < 0.000004 ) {
				continue;	// half an 8 bit step, as NEGLIGIBLE_LINEAR in lighting.comp: not worth a ray
			}
			if ( lc.caustics.counts.z >= 1u && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
				// a little off the surface on this side: an opaque liquid must not shadow its own mirror image
				vec3 off = at + mirror * ( height > 0.0 ? 0.5 : -0.5 );
				float lit = TraceShadowMask( rayOrigin, off, RT_MASK_SHADOW );
				if ( lit > 0.0 && lc.caustics.counts.z >= 2u && CastsShadows( l ) ) {
					lit = TraceShadowMask( off, ShadowRayEnd( l, off, l.origin.xyz ), ShadowMaskOfLight( l.flags ) );
				}
				light *= lit;
			}
			total += light;
		}
	}
	return total;
}

#endif
