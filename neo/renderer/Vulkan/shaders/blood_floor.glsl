// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// What is seen of the floor through blood, before the blood dyes it (ApplyDecalLayer() in decal_blend.glsl). Shared by the decals
// drawn as meshes (gbuffer_update.comp) and as boxes (decals_apply.comp).
// Needs the view constants as "view", gViewDepth, and the copies floorAlbedo and floorNormal of the G-buffer: other pixels of
// the G-buffer itself may have their blood already.

const float BLOOD_INDEX = 1.35;		// refractive index
const float BEND_FURTHEST = 3.0;	// units; near the horizon the exact shift has no limit

/*
====================
FloorUnderBlood

	The joints of tiles are hardly darker than the tiles, it is their relief and their shade that show them. The blood has a level
	surface of its own, so both would be gone and the floor with them: they become part of the color that shows through.
====================
*/
vec3 FloorUnderBlood( vec4 albedo, vec3 normal, vec3 flatNormal, float clear ) {
	float facing = clamp( dot( normal, flatNormal ), 0.0, 1.0 );
	return albedo.rgb * mix( 1.0, albedo.a * facing * facing * facing, clear );
}

/*
====================
BentFloor

	The floor where the light from this pixel meets it after it was refracted at the surface of the blood.
	color: without any refraction. point: on the floor, straight on. flatNormal: its normal, wet: the one of the blood.
====================
*/
vec3 BentFloor( vec3 color, vec3 point, vec3 flatNormal, vec3 wet, float depth, float clear ) {
	vec3 look = normalize( point - view.viewOrigin.xyz );
	vec3 bent = refract( look, wet, 1.0 / BLOOD_INDEX );
	vec3 shift = ( bent / max( -dot( bent, flatNormal ), 0.2 ) - look / max( -dot( look, flatNormal ), 0.2 ) ) * depth;
	shift -= flatNormal * dot( shift, flatNormal );
	shift *= min( 1.0, BEND_FURTHEST / max( length( shift ), 1e-4 ) );
	vec4 clip = view.viewProj * vec4( point + shift, 1.0 );
	if ( clip.w <= 0.0 ) {
		return color;
	}
	vec2 at = ( vec2( clip.x, -clip.y ) / clip.w * 0.5 + 0.5 ) * view.renderSize.xy - 0.5;
	ivec2 base = ivec2( floor( at ) );
	vec2 f = at - vec2( base );
	vec4 sum = vec4( 0.0 );
	for ( int i = 0; i < 4; i++ ) {
		ivec2 o = ivec2( i & 1, i >> 1 ), q = base + o;
		// not what stands on the floor, or in front of it
		if ( any( lessThan( q, ivec2( 0 ) ) ) || any( greaterThanEqual( vec2( q ), view.renderSize.xy ) )
				|| abs( imageLoad( gViewDepth, q ).r - clip.w ) > 0.5 + clip.w * 0.01 ) {
			continue;
		}
		vec2 b = mix( 1.0 - f, f, vec2( o ) );
		sum += vec4( FloorUnderBlood( texelFetch( floorAlbedo, q, 0 ), DecodeNormal( texelFetch( floorNormal, q, 0 ).xy ), flatNormal, clear ), 1.0 ) * b.x * b.y;
	}
	return mix( color, sum.rgb / max( sum.a, 1e-4 ), clamp( sum.a * 2.0, 0.0, 1.0 ) );
}
