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
// large would smear every ripple away, so the ripples of water count a third of it. Glass has finer ones and
// counts far less (CausticLampGlass, r_vkCausticsGlassSharp).
const float CAUSTIC_LAMP = 0.33;
// wave.x of a surface
const float CAUSTIC_KIND_PANE = 0.0;
const float CAUSTIC_KIND_WATER = 1.0;
const float CAUSTIC_KIND_TUBE = 2.0;
// the darkest that the light behind a tube gets, times the light without the tube
const float CAUSTIC_TUBE_SHADOW = 0.45;

/*
====================
CausticLampGlass

	The share of a lamp's size that blurs the lines behind glass. Its sign is the flag of r_vkCausticsShow.
====================
*/
float CausticLampGlass() {
	return abs( lc.caustics.params.w );
}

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
	from its middle; at: the same point in the world). Per color: glass bends blue light more than red, which puts
	the red and the blue line of a ripple side by side.
	+ spread: how far a unit of slope has moved the light sideways by now
	+ blur: the width that the lamp's size and the pixel's size smear the light over, both in world units
====================
*/
vec3 CausticFocus( int n, vec2 uv, vec3 at, float spread, float blur ) {
	float slope = lc.caustics.surfaces[n].boundsMin.w;
	float longest = lc.caustics.surfaces[n].boundsMax.w;
	bool moving = lc.caustics.surfaces[n].wave.x == CAUSTIC_KIND_WATER;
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
	// red, green, blue: how much more or less than the middle each is bent
	vec3 bent = vec3( 1.0 ) + ( moving ? 0.0 : lc.caustics.params.z ) * vec3( -1.0, 0.0, 1.0 );
	vec3 det = ( 1.0 - bent * h.x ) * ( 1.0 - bent * h.y ) - bent * bent * ( h.z * h.z );
	// the lines of a ripple are as bright as the lamp is small; on average the light is what came
	return min( 1.0 / max( abs( det ), vec3( 1e-3 ) ), vec3( lc.caustics.params.x ) ) / ( 1.0 + min( variance, 2.0 ) );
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
CausticTube

	What a glass tube or tank (surface n, around a line) made of a lamp's light on its way to p. Seen along its line it
	is a lens: light that crossed it near the middle is turned towards the middle a little, light near its rim a lot.
	Some way behind it that gathers the light into two bright lines, which meet in one at the focus; further on
	the light has crossed over and spreads, and the tube leaves a soft shadow with a brighter heart.
	As in CausticFocus the gain is taken where the light would have crossed a tube that doesn't bend it.
====================
*/
vec3 CausticTube( int n, Light l, vec3 p, float footprint ) {
	vec3 along = lc.caustics.surfaces[n].normal.xyz;
	float radius = lc.caustics.surfaces[n].axisU.w;
	vec3 way = p - l.origin.xyz;
	vec3 lamp = l.origin.xyz - lc.caustics.surfaces[n].center.xyz;
	// the view along the tube: a circle, and the light's way a line past its middle
	vec3 wayAcross = way - along * dot( along, way );
	vec3 lampAcross = lamp - along * dot( along, lamp );
	float across = dot( wayAcross, wayAcross );
	if ( across < 1.0 ) {
		return vec3( 1.0 );		// light along the tube
	}
	float t = -dot( lampAcross, wayAcross ) / across;
	if ( t <= 0.0 || t >= 1.0 ) {
		return vec3( 1.0 );
	}
	vec3 nearest = lamp + way * t;
	float height = dot( along, nearest );
	float offset = length( nearest - along * height ) / radius;
	float ends = lc.caustics.surfaces[n].axisV.w - abs( height );
	across = sqrt( across );
	float before = t * across;
	float behind = across - before;
	if ( offset >= 1.0 || ends <= 0.0 || before < radius || behind < radius ) {
		return vec3( 1.0 );		// past it, or the lamp or p is inside
	}
	// a lens at its focus makes one point of a far lamp; of a near lamp further back
	float spread = behind * before / across;
	float rim = 1.0 - offset * offset;
	float turn = spread * lc.caustics.surfaces[n].normal.w / ( rim * sqrt( rim ) );
	// the lamp's size and the pixel's, as seen from where the light crossed: a line is at most as bright as they are small
	float blur = ( CausticLampGlass() * l.origin.w * behind / before + footprint ) * before / across;
	float soft = clamp( blur / radius, 0.02, 1.0 ) * turn * 1.5;
	vec3 bent = turn * ( vec3( 1.0 ) + lc.caustics.params.z * vec3( -1.0, 0.0, 1.0 ) );
	vec3 focus = inversesqrt( ( 1.0 - bent ) * ( 1.0 - bent ) + soft * soft );
	// what crossed over lands beside the tube's shadow too, where this doesn't put it: not all of it is taken away
	focus = clamp( focus, vec3( CAUSTIC_TUBE_SHADOW ), vec3( lc.caustics.params.x ) );
	float strength = lc.caustics.surfaces[n].wave.w * clamp( ends * 0.25, 0.0, 1.0 ) * clamp( 2.0 - 2.0 * behind / lc.caustics.surfaces[n].wave.z, 0.0, 1.0 );
	return mix( vec3( 1.0 ), focus, min( strength, 1.0 ) );
}

/*
====================
CausticThrough

	What the surfaces that a lamp's light crossed on its way to p made of it: 1 = nothing, more = gathered here
	+ near: CausticsNear( p ), footprint: the size of the pixel at p in world units
====================
*/
vec3 CausticThrough( Light l, vec3 p, uint near, float footprint ) {
	vec3 gain = vec3( 1.0 );
	bool crossed = false;
	while ( near != 0u ) {
		int n = findLSB( near );
		near &= near - 1u;
		float strength = lc.caustics.surfaces[n].wave.w;
		if ( lc.caustics.surfaces[n].wave.x == CAUSTIC_KIND_TUBE ) {
			gain *= CausticTube( n, l, p, footprint );
			continue;
		}
		vec3 at;
		vec2 uv;
		float edge;
		if ( strength <= 0.0 || !CausticCrossing( n, p, l.origin.xyz, at, uv, edge ) ) {
			continue;
		}
		float behind = distance( at, p );
		float blur = ( lc.caustics.surfaces[n].wave.x == CAUSTIC_KIND_WATER ? CAUSTIC_LAMP : CausticLampGlass() ) * l.origin.w * behind / max( distance( at, l.origin.xyz ), 1.0 ) + footprint;
		vec3 focus = CausticFocus( n, uv, at, behind * lc.caustics.surfaces[n].normal.w, blur );
		// the rectangle is wider than a pool that isn't one: no hard line where it ends
		gain *= mix( vec3( 1.0 ), focus, clamp( edge * 0.25, 0.0, 1.0 ) * min( strength, 1.0 ) );
		crossed = true;
	}
	if ( lc.caustics.params.w < 0.0 && ( crossed || gain != vec3( 1.0 ) ) ) {
		return vec3( 3.0, 3.0 * max( gain.g - 1.0, 0.0 ), 0.0 );	// r_vkCausticsShow
	}
	return gain;
}

/*
====================
CausticMirrored

	The light that the surfaces near p throw onto it from their lamps, times N.L: what a matt surface shows of it
	once multiplied by its color. Linear light. Two kinds:
	 - mirrored: the lamp is on p's side of the surface, and its mirror image behind the surface lights p;
	 - window light: the lamp is on the other side of a pane that it lights, and p is where the lamp's own volume
	   ends. id's lamps are boxes that end at the wall of their room, so a lit office throws no light through its
	   window onto the dark corridor floor. The pane passes it on here, with its ripples. Where the lamp's own
	   light does reach p, only what the window light is brighter by is added, so nothing is lit twice and
	   there is no seam where the volume ends.
	+ rayOrigin: p moved off its surface, for the shadow rays
====================
*/
vec3 CausticMirrored( vec3 p, vec3 normal, vec3 rayOrigin, uint near, float footprint ) {
	vec3 total = vec3( 0.0 );
	while ( near != 0u ) {
		int n = findLSB( near );
		near &= near - 1u;
		float straight = lc.caustics.surfaces[n].center.w;	// 0 for tubes
		float window = lc.caustics.surfaces[n].wave.x == CAUSTIC_KIND_PANE ? uintBitsToFloat( lc.caustics.counts.w ) * lc.caustics.surfaces[n].wave.w : 0.0;
		if ( straight <= 0.0 && window <= 0.0 ) {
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
			bool through = height * lampHeight <= 0.0;
			if ( through ? window <= 0.0 : straight <= 0.0 ) {
				continue;
			}
			vec3 image = through ? l.origin.xyz : l.origin.xyz - mirror * ( 2.0 * lampHeight );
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
			mirrored = through ? window * ( 1.0 - min( mirrored, 1.0 ) ) : mirrored;
			// the light image holds the lamp's light at the surface; from there it thins out on its way like any light
			float thinned = ( l.flags & LIGHT_PARALLEL ) != 0u ? 1.0 : before * before / ( ( before + after ) * ( before + after ) );
			float blur = ( lc.caustics.surfaces[n].wave.x == CAUSTIC_KIND_WATER ? CAUSTIC_LAMP : CausticLampGlass() ) * l.origin.w * after / before + footprint;
			vec3 focus = CausticFocus( n, uv, at, after * ( through ? lc.caustics.surfaces[n].normal.w : lc.caustics.surfaces[n].wave.z ), blur );
			light *= mirrored * thinned * focus * clamp( edge * 0.25, 0.0, 1.0 );
			if ( through ) {
				// what the lamp's own volume brings here is lit already, ripples and all (CausticThrough)
				light = max( light - ToLinear( LightColorAt( l, p ) ), vec3( 0.0 ) );
			}
			light *= nl;
			if ( max( light.r, max( light.g, light.b ) ) < 0.000004 ) {
				continue;	// half an 8 bit step, as NEGLIGIBLE_LINEAR in lighting.comp: not worth a ray
			}
			if ( lc.caustics.counts.z >= 1u && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
				// a little off the surface on this side: an opaque liquid must not shadow its own mirror image
				vec3 off = at + mirror * ( height > 0.0 ? 0.5 : -0.5 );
				float lit = TraceShadowMask( rayOrigin, off, RT_MASK_SHADOW );
				if ( lit > 0.0 && lc.caustics.counts.z >= 2u && CastsShadows( l ) ) {
					vec3 lampSide = through ? at + mirror * ( height > 0.0 ? -0.5 : 0.5 ) : off;
					lit = TraceShadowMask( lampSide, ShadowRayEnd( l, lampSide, l.origin.xyz ), ShadowMaskOfLight( l.flags ) );
				}
				light *= lit;
			}
			total += light;
		}
	}
	return total;
}

#endif
