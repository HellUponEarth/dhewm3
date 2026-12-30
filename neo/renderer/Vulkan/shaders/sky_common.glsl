// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SKY_COMMON_GLSL
#define SKY_COMMON_GLSL
// The sky of Mars in one direction, as light. Shared by the sky on screen (sky.frag) and the small map of it that rays
// see (sky_map.comp), so the light in a room matches the picture in its window.
//
// The colors are chosen, not simulated: fine dust makes the air of Mars tan and the glow around its sun pale blue, and
// id's two pictures gave the rest. To change the look start with SkyAir().
//
// Needs textures2D[] and samplers[] of the bindless table.

struct SkyState {
	vec3	sun;			// towards it
	float	storm;			// 0..1
	float	overcast;		// 0 = clear evening, 1 = dark clouds
	float	time;			// seconds
	float	front;			// 0..1, how far the storm's wall has risen
	float	frontYaw;
	float	flash;
	float	flashYaw;
	vec2	wind;			// units
	ivec2	noise;			// slot, sampler: four noises that repeat (VK_SkyNoiseImage)
	ivec2	land;			// the distant landscape (sky_land.comp)
	ivec2	landDepth;
};

// what sky_land.comp made: rows from LAND_LOW to LAND_HIGH degrees above the horizon
const float LAND_LOW	= -10.0;
const float LAND_HIGH	= 12.5;

const float BASE_YAW	= 2.86;		// next to the sun, as in id's pictures

const float SKY_PI = 3.14159265;

/*
====================
SkyNoise
====================
*/
vec4 SkyNoise( SkyState s, vec2 uv ) {
	return texture( sampler2D( textures2D[s.noise.x], samplers[s.noise.y] ), uv );
}

/*
====================
SkyNoiseLod

	Compute shaders have no derivatives to pick a level with
====================
*/
#ifdef SKY_NO_DERIVATIVES
#define SKY_NOISE( s, uv ) textureLod( sampler2D( textures2D[s.noise.x], samplers[s.noise.y] ), uv, 2.0 )
#else
#define SKY_NOISE( s, uv ) SkyNoise( s, uv )
#endif

/*
====================
SkyAir

	The haze itself: bright along the horizon, brightest under the sun
====================
*/
vec3 SkyAir( SkyState s, vec3 dir ) {
	float up = max( dir.z, 0.0 );
	float low = exp( -up * 4.0 );
	float mu = dot( dir, s.sun );
	float side = 0.5 + 0.5 * mu;
	// a clear evening
	vec3 clear = mix( vec3( 0.21, 0.110, 0.060 ), vec3( 0.58, 0.300, 0.140 ), low );
	clear *= 0.50 + 1.25 * pow( side, 5.0 );
	clear += vec3( 0.85, 0.47, 0.17 ) * pow( side, 20.0 ) * ( 0.35 + 0.65 * low );
	clear += vec3( 0.42, 0.46, 0.52 ) * exp( ( mu - 1.0 ) * 90.0 );
	// under dark clouds, where the sun is only a lighter place
	vec3 dark = mix( vec3( 0.034, 0.0125, 0.0070 ), vec3( 0.120, 0.047, 0.0215 ), low );
	dark *= 0.65 + 0.9 * pow( side, 3.0 );
	// the lamps of the base shine into the haze above it
	float base = max( dot( normalize( dir.xy + vec2( 1e-5, 0.0 ) ), vec2( cos( BASE_YAW ), sin( BASE_YAW ) ) ), 0.0 );
	dark += vec3( 0.46, 0.20, 0.062 ) * pow( base, 9.0 ) * exp( -up * 9.0 );
	return mix( clear, dark, s.overcast );
}

/*
====================
SkyDisc

	The sun is smaller there than here
====================
*/
vec3 SkyDisc( SkyState s, vec3 dir ) {
	float mu = dot( dir, s.sun );
	return vec3( 7.0, 6.2, 5.2 ) * smoothstep( 0.999955, 0.99997, mu ) * ( 1.0 - s.overcast );
}

/*
====================
SkyClouds

	Veils of dust high above: a = how much of the sky behind them is left
====================
*/
vec4 SkyClouds( SkyState s, vec3 dir, vec3 air ) {
	float up = dir.z;
	if ( up <= 0.0 ) {
		return vec4( 0.0, 0.0, 0.0, 1.0 );
	}
	// a layer that bends down with the ground, or it would be crushed into lines at the horizon
	vec2 p = dir.xy / ( up + 0.14 ) * 0.17;
	vec2 drift = s.wind / 65536.0;	// whole pictures per period of the wind
	vec2 warp = SKY_NOISE( s, p * 0.5 + drift * 2.0 ).rg - 0.5;
	vec2 q = p + warp * 0.16 + drift * 5.0;
	vec4 a = SKY_NOISE( s, q );
	vec4 b = SKY_NOISE( s, q * 3.0 + warp * 0.4 + drift * 6.0 );
	float d = a.r * 0.62 + b.g * 0.28 + a.b * 0.18;
	// the same a step nearer to the sun: thicker there = this side is in the shade
	vec2 toSun = normalize( s.sun.xy ) * 0.012;
	float e = SKY_NOISE( s, q + toSun ).r * 0.62 + SKY_NOISE( s, q * 3.0 + toSun * 3.0 + warp * 0.4 + drift * 6.0 ).g * 0.28 + a.b * 0.18;
	float lit = clamp( 0.5 + ( d - e ) * 5.0, 0.0, 1.0 );
	float cover = smoothstep( 0.50 - 0.16 * s.overcast, 0.80 - 0.10 * s.overcast, d );
	float fade = smoothstep( 0.0, 0.10, up );
	vec3 clear = air * mix( 0.62, 1.55, lit );
	// near the horizon their undersides catch the glow
	vec3 dark = mix( air * 0.12, vec3( 0.21, 0.080, 0.038 ) * ( 0.35 + 0.9 * a.g ) + air * 1.3, lit * lit * ( 1.0 - 0.55 * cover ) );
	float alpha = cover * mix( 0.62, 0.93, s.overcast ) * fade;
	return vec4( mix( clear, dark, s.overcast ) * alpha, 1.0 - alpha );
}

/*
====================
SkyWall

	The storm comes as a wall of dust that rises over the horizon until there is nothing else: a = what is left behind it
====================
*/
vec4 SkyWall( SkyState s, vec3 dir ) {
	if ( s.front <= 0.0 ) {
		return vec4( 0.0, 0.0, 0.0, 1.0 );
	}
	float yaw = atan( dir.y, dir.x );
	float up = asin( clamp( dir.z, -1.0, 1.0 ) );
	float ahead = 0.5 + 0.5 * cos( yaw - s.frontYaw );
	// 0.5 and 1 pictures around the horizon would show a seam, whole ones don't
	vec2 at = vec2( yaw / ( 2.0 * SKY_PI ), up * 0.32 );
	// near the zenith the yaw spins, so the billows turn into the plain noise of a ceiling
	float ceiling = smoothstep( 0.6, 1.1, up );
	vec2 roof = dir.xy * 0.35 + s.wind / 65536.0 * 7.0;
	vec4 a = mix( SKY_NOISE( s, at * 3.0 + vec2( s.time * 0.004, -s.time * 0.006 ) ), SKY_NOISE( s, roof ), ceiling );
	vec4 b = mix( SKY_NOISE( s, at * 8.0 + a.rg * 0.12 + vec2( s.time * 0.011, -s.time * 0.017 ) ), SKY_NOISE( s, roof * 3.0 + a.rg * 0.1 ), ceiling );
	float billow = a.r * 0.6 + b.b * 0.4;
	float top = s.front * s.front * 2.6 * ( 0.25 + 0.75 * ahead ) - 0.10 + s.front * 0.25;
	float edge = 0.05 + 0.20 * s.front;
	float cover = smoothstep( -edge, edge, top - up + ( billow - 0.5 ) * ( 0.25 + 0.5 * s.front ) );
	float side = 0.5 + 0.5 * dot( dir, s.sun );
	float light = 0.45 + 0.9 * billow * ( 0.5 + 0.5 * b.r );
	vec3 dust = mix( vec3( 0.235, 0.098, 0.040 ), vec3( 0.050, 0.0185, 0.0085 ), s.overcast ) * light;
	dust *= 0.55 + 0.9 * side * side;
	dust *= mix( 1.0, 0.55, s.storm );
	// lightning somewhere inside lights the billows around it
	if ( s.flash > 0.0 ) {
		float turn = acos( clamp( cos( yaw - s.flashYaw ), -1.0, 1.0 ) );
		float glow = exp( -( turn * turn * 5.0 + ( up - 0.22 ) * ( up - 0.22 ) * 14.0 ) );
		dust += vec3( 0.75, 0.62, 0.70 ) * glow * s.flash * smoothstep( 0.25, 0.8, billow );
	}
	return vec4( dust * cover, 1.0 - cover );
}

/*
====================
SkyLand

	The landscape at the horizon and the base on it, seen through the haze: a = what is left of the sky behind it
====================
*/
vec4 SkyLand( SkyState s, vec3 dir, vec3 horizon ) {
	float degrees = asin( clamp( dir.z, -1.0, 1.0 ) ) * ( 180.0 / SKY_PI );
	if ( degrees > LAND_HIGH ) {
		return vec4( 0.0, 0.0, 0.0, 1.0 );
	}
	float turn = atan( dir.y, dir.x ) / ( 2.0 * SKY_PI );
	vec2 uv = vec2( turn, clamp( ( degrees - LAND_LOW ) / ( LAND_HIGH - LAND_LOW ), 0.002, 0.998 ) );
	vec4 land = textureLod( sampler2D( textures2D[s.land.x], samplers[s.land.y] ), uv, 0.0 );
	float km = textureLod( sampler2D( textures2D[s.landDepth.x], samplers[s.landDepth.y] ), uv, 0.0 ).r;
	if ( land.a <= 0.0 ) {
		return vec4( 0.0, 0.0, 0.0, 1.0 );
	}
	vec3 c = land.rgb / land.a;
	km /= land.a;
	if ( degrees < LAND_LOW + 3.0 ) {
		// the ground at the foot of the picture is too near for one texel per pixel
		vec2 p = dir.xy / max( -dir.z, 0.05 );
		vec4 n = SKY_NOISE( s, p * 0.11 );
		float grain = n.a * 0.6 + SKY_NOISE( s, p * 0.6 ).a * 0.5;
		float foot = smoothstep( LAND_LOW + 3.0, LAND_LOW, degrees );
		c.rg = mix( c.rg, vec2( 0.16, 0.34 ) * ( 0.4 + 1.2 * grain * n.r ), foot );
		km = mix( km, 0.1, foot );
	}
	vec3 rock = mix( vec3( 0.60, 0.245, 0.105 ), vec3( 0.42, 0.17, 0.08 ), s.overcast );
	vec3 sunlight = mix( vec3( 1.25, 0.72, 0.36 ), vec3( 0.10, 0.055, 0.03 ), s.overcast ) * ( 1.0 - s.storm );
	vec3 skylight = mix( vec3( 0.20, 0.10, 0.055 ), vec3( 0.045, 0.019, 0.010 ), s.overcast );
	vec3 lit = rock * ( sunlight * c.r * c.r + skylight * c.g * c.g );
	lit += vec3( 1.0, 0.62, 0.28 ) * c.b * c.b * mix( 0.7, 1.9, s.overcast );
	float clear = exp( -km * ( mix( 0.045, 0.075, s.overcast ) + 1.6 * s.storm + 0.10 * s.front ) );
	return vec4( mix( horizon, lit, clear ) * land.a, 1.0 - land.a );
}

/*
====================
SkyLight
====================
*/
vec3 SkyLight( SkyState s, vec3 dir ) {
	vec3 air = SkyAir( s, dir );
	vec4 clouds = SkyClouds( s, dir, air );
	vec3 c = ( air + SkyDisc( s, dir ) ) * clouds.a + clouds.rgb;
	vec4 wall = SkyWall( s, dir );
	c = c * wall.a + wall.rgb;
	vec3 level = normalize( vec3( dir.xy, 0.02 ) );
	vec3 horizon = SkyAir( s, level );
	horizon = mix( horizon, wall.rgb / max( 1.0 - wall.a, 1e-3 ), 1.0 - wall.a );
	vec4 land = SkyLand( s, dir, horizon );
	return c * land.a + land.rgb;
}

/*
====================
SkyMapUV

	Where the map for the rays has a direction
====================
*/
vec2 SkyMapUV( vec3 dir ) {
	return vec2( atan( dir.y, dir.x ) / ( 2.0 * SKY_PI ) + 0.5, 0.5 - asin( clamp( dir.z, -1.0, 1.0 ) ) / SKY_PI );
}
#endif
