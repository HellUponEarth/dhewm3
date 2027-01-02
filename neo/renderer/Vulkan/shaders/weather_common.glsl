// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// What the two weathering passes share (weather_corners.comp, weather.comp): the view's targets, the settings, and how a
// pixel finds its place in the world and the direction its surface faces.
#include "material_common.glsl"

// set 0 is the one of the material passes (vk_material.cpp)
layout( set = 0, binding = 13 ) uniform utexture2D ids;
layout( set = 0, binding = 390, r32f ) uniform readonly image2D gViewDepth;

// vkWeatherParms_t in vk_weather.cpp
layout( push_constant ) uniform Parms {
	vec4	invRows[3];		// VK_DecalUnproject()
	vec4	dustColor;		// as the G-buffer stores colors; a = 1: show the three amounts (r_vkShowWeather)
	vec4	corners;		// reach in world units, pixels per world unit at view distance 1, most pixels, number of points
} parms;

// alive or in the hand: stays clean, and is no corner for dirt to gather in
const uint NOT_WEATHERED	= INSTANCE_ANIMATED | INSTANCE_WEAPON | INSTANCE_MODEL_HACK | INSTANCE_HAIR;
const int CORNER_STEP		= 2;	// the corners are searched for at every second pixel of every second row

/*
====================
PositionAt
====================
*/
vec3 PositionAt( vec2 ndc, float w ) {
	vec3 r = vec3( ndc * w, w ) - vec3( parms.invRows[0].w, parms.invRows[1].w, parms.invRows[2].w );
	return vec3( dot( parms.invRows[0].xyz, r ), dot( parms.invRows[1].xyz, r ), dot( parms.invRows[2].xyz, r ) );
}

/*
====================
PixelPosition
====================
*/
vec3 PixelPosition( ivec2 pixel ) {
	vec2 ndc = vec2( ( float( pixel.x ) + 0.5 ) * view.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * view.renderSize.w * 2.0 );
	return PositionAt( ndc, imageLoad( gViewDepth, pixel ).r );
}

/*
====================
OnScreen
====================
*/
bool OnScreen( ivec2 pixel ) {
	return all( greaterThanEqual( pixel, ivec2( 0 ) ) ) && all( lessThan( pixel, ivec2( view.renderSize.xy ) ) );
}

/*
====================
IsWeathered

	The pixel shows a surface that takes dust, grime or rust at all
====================
*/
bool IsWeathered( uint id ) {
	if ( id == VIS_EMPTY ) {
		return false;
	}
	uint instance = clusters[id >> VIS_TRI_BITS].instance;
	return surfaces[instance].weather != 0u && ( instances[instance].flags & NOT_WEATHERED ) == 0u;
}

/*
====================
FaceNormal

	The normal of the geometry itself, without the bumps of its normal map, from the view distances of the neighbors. Of the
	two neighbors along an axis the one at the more similar distance is on the same face.
====================
*/
vec3 FaceNormal( ivec2 pixel, vec3 p, float w, vec3 toEye, vec3 fallback ) {
	ivec2 last = ivec2( view.renderSize.xy ) - 1;
	ivec2 left = ivec2( max( pixel.x - 1, 0 ), pixel.y ), right = ivec2( min( pixel.x + 1, last.x ), pixel.y );
	ivec2 up = ivec2( pixel.x, max( pixel.y - 1, 0 ) ), down = ivec2( pixel.x, min( pixel.y + 1, last.y ) );
	float wl = left.x == pixel.x ? 1.0e30 : imageLoad( gViewDepth, left ).r;
	float wr = right.x == pixel.x ? 1.0e30 : imageLoad( gViewDepth, right ).r;
	float wu = up.y == pixel.y ? 1.0e30 : imageLoad( gViewDepth, up ).r;
	float wd = down.y == pixel.y ? 1.0e30 : imageLoad( gViewDepth, down ).r;
	vec3 dx = abs( wl - w ) < abs( wr - w ) ? p - PixelPosition( left ) : PixelPosition( right ) - p;
	vec3 dy = abs( wu - w ) < abs( wd - w ) ? p - PixelPosition( up ) : PixelPosition( down ) - p;
	vec3 n = cross( dx, dy );
	float l = dot( n, n );
	// a silhouette on both sides: the neighbors are other surfaces, far apart
	if ( l < 1.0e-20 || max( dot( dx, dx ), dot( dy, dy ) ) > 0.01 * w * w ) {
		return fallback;
	}
	n *= inversesqrt( l );
	return dot( n, toEye ) < 0.0 ? -n : n;
}
