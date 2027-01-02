// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// frost on the surfaces of a freezing room. No texture: the ice grows out of noise in the space of the level,
// so it runs across tiles and seams and needs nothing painted. Just below freezing only patches show, mostly on
// what faces up; twenty degrees lower everything is covered. Needs room_temperature.glsl.
//
// Cost: one sample of the temperature volume per pixel while the level has a freezing room, and six
// noise lookups more where it is below zero. Nothing in every other level (MATERIAL_FROST is not set).

/*
====================
FrostHash

	The three mixing steps are Chris Wellons' lowbias32 (public domain, nullprogram.com/blog/2018/07/31)
====================
*/
float FrostHash( ivec3 p ) {
	uint h = uint( p.x ) * 73856093u ^ uint( p.y ) * 19349663u ^ uint( p.z ) * 83492791u;
	h ^= h >> 16;
	h *= 0x7feb352du;
	h ^= h >> 15;
	h *= 0x846ca68bu;
	h ^= h >> 16;
	return float( h >> 8 ) * ( 1.0 / 16777216.0 );
}

/*
====================
FrostNoise

	Value noise, 0..1
====================
*/
float FrostNoise( vec3 p ) {
	vec3 cell = floor( p );
	ivec3 i = ivec3( cell );
	vec3 f = p - cell;
	f = f * f * ( 3.0 - 2.0 * f );
	vec4 low = vec4( FrostHash( i ), FrostHash( i + ivec3( 1, 0, 0 ) ), FrostHash( i + ivec3( 0, 1, 0 ) ), FrostHash( i + ivec3( 1, 1, 0 ) ) );
	vec4 high = vec4( FrostHash( i + ivec3( 0, 0, 1 ) ), FrostHash( i + ivec3( 1, 0, 1 ) ), FrostHash( i + ivec3( 0, 1, 1 ) ), FrostHash( i + ivec3( 1, 1, 1 ) ) );
	vec4 z = mix( low, high, f.z );
	vec2 y = mix( z.xy, z.zw, f.y );
	return mix( y.x, y.y, f.x );
}

/*
====================
FrostCoat

	Returns how much of the pixel the ice covers. world: where the temperature is read; pattern: where the ice is
	read, which is the object's own space for what can move, or its frost would slide over it. face: the surface's
	world normal; local: the normal map's, which the crystals tilt.
====================
*/
float FrostCoat( vec3 world, vec3 pattern, vec3 face, inout vec3 local, inout vec3 diffuse, inout vec3 specular ) {
	float cold = clamp( -RoomCelsius( world ) / roomTemp.frost.y, 0.0, 1.0 );
	cold = min( cold * roomTemp.frost.x, 1.0 );
	if ( cold <= 0.0 ) {
		return 0.0;
	}
	float large = FrostNoise( pattern * ( 1.0 / 26.0 ) );
	float middle = FrostNoise( pattern * ( 1.0 / 6.5 ) + 11.0 );
	float fine = FrostNoise( pattern * ( 1.0 / 1.3 ) + 23.0 );
	// the ridges where two crystals met
	float ridge = 1.0 - abs( 2.0 * FrostNoise( pattern * ( 1.0 / 3.0 ) + 5.0 ) - 1.0 );
	ridge *= ridge;
	float grown = 0.5 * large + 0.3 * middle + 0.2 * fine + 0.12 * face.z + ( 0.15 * ridge + 0.3 ) * cold;
	float edge = 1.0 - cold;
	float cover = smoothstep( edge, edge + 0.3, grown );
	if ( cover <= 0.0 ) {
		return 0.0;
	}
	float thick = cover * ( 0.55 + 0.45 * ridge );
	// grey blue and never bright: in these rooms a white wall would glare, and frost is no lamp
	diffuse = mix( diffuse, vec3( 0.50, 0.56, 0.62 ) * roomTemp.frost.z, 0.7 * thick );
	specular = mix( specular, vec3( 0.16 ), 0.6 * cover );
	// crystals smaller than the pattern tilt the normal: that is the glitter under a lamp that moves
	vec2 tilt = vec2( FrostNoise( pattern * 1.9 ), FrostNoise( pattern * 1.9 + 37.0 ) ) - 0.5;
	local = normalize( vec3( local.xy * ( 1.0 - 0.5 * cover ) + tilt * ( 0.5 * cover ), local.z ) );
	return cover;
}
