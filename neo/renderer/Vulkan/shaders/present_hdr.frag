// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
// the window framebuffer to an HDR monitor (r_vkHDROutput). Everything up to paper white
// looks as on a normal monitor, so the darkness stays. Only what the tone curve had to squeeze under white gets its
// brightness back: lamps, sparks, fire, highlights. The window framebuffer has 8 bits and carries the HUD, which must
// not blaze, so the squeezed part comes from the tone mapped 3D view and only where nothing was drawn over it.
#include "hdr_common.glsl"

layout( set = 0, binding = 0 ) uniform texture2D source;
layout( set = 0, binding = 1 ) uniform texture2D toned;

layout( push_constant ) uniform PresentParms {
	ivec4	sourceSize;		// x, y = source size, z, w = target size
	vec4	gamma;			// x = brightness, y = 1 / gamma, z = knee of the tone curve, w = output mode
	ivec4	view;			// where the 3D view lies in the source, z = 0: no 3D view
	vec4	nits;			// x = paper white, y = brightest, z = 1: the test picture for y
} pc;

layout( location = 0 ) in vec2 inUV;
layout( location = 0 ) out vec4 outColor;

const float SIGNAL_MAX_NITS = 10000.0;	// the most HDR10 can ask for

/*
====================
PeakTest

	The test picture of hdrSetup: a square that asks for more than any monitor has, with a cross of pc.nits.y in it.
	A monitor shows both as bright as it can, so the cross is gone as soon as pc.nits.y is at or above what that is.
	The square is small, because large bright areas make many monitors dim the whole picture.
====================
*/
bool PeakTest( out vec3 nits ) {
	vec2 size = vec2( pc.sourceSize.zw );
	vec2 d = abs( gl_FragCoord.xy - size * vec2( 0.5, 0.4 ) ) / size.y;
	if ( max( d.x, d.y ) > 0.16 ) {
		return false;
	}
	bool cross = max( d.x, d.y ) < 0.11 && min( d.x, d.y ) < 0.035;
	nits = vec3( cross ? pc.nits.y : SIGNAL_MAX_NITS );
	return true;
}

void main() {
	vec3 test;
	if ( pc.nits.z > 0.5 && PeakTest( test ) ) {
		outColor = vec4( HdrEncode( test, pc.gamma.w ), 1.0 );
		return;
	}
	ivec2 p = ivec2( gl_FragCoord.xy * vec2( pc.sourceSize.xy ) / vec2( pc.sourceSize.zw ) );
	p = clamp( p, ivec2( 0 ), pc.sourceSize.xy - 1 );
	vec3 c = texelFetch( source, p, 0 ).rgb;
	float boost = 1.0;

	ivec2 v = p - pc.view.xy;
	if ( pc.view.z > 0 && all( greaterThanEqual( v, ivec2( 0 ) ) ) && all( lessThan( v, pc.view.zw ) ) ) {
		vec3 t = texelFetch( toned, v, 0 ).rgb;
		float m = max( t.r, max( t.g, t.b ) );
		float knee = pc.gamma.z;
		if ( m > knee ) {
			// DoomRollOff() of post_tonemap.comp backwards
			float range = max( 1.0 - knee, 0.01 );
			float open = knee - range * log( max( 1.0 - ( m - knee ) / range, 0.004 ) );
			vec3 apart = abs( t - c );
			float same = 1.0 - smoothstep( 0.05, 0.16, max( apart.r, max( apart.g, apart.b ) ) );
			boost = mix( 1.0, open / m, same );
		}
	}

	vec3 display = pow( clamp( c * pc.gamma.x, 0.0, 1.0 ), vec3( pc.gamma.y ) ) * boost;
	vec3 nits = pow( display, vec3( 2.2 ) ) * pc.nits.x;
	// what is still too bright for the monitor keeps its hue
	float brightest = max( nits.r, max( nits.g, nits.b ) );
	float limit = max( pc.nits.y, pc.nits.x );
	if ( brightest > pc.nits.x && limit > pc.nits.x ) {
		float room = limit - pc.nits.x;
		nits *= ( pc.nits.x + room * ( 1.0 - exp( -( brightest - pc.nits.x ) / room ) ) ) / brightest;
	} else if ( brightest > limit ) {
		nits *= limit / brightest;
	}
	outColor = vec4( HdrEncode( nits, pc.gamma.w ), 1.0 );
}
