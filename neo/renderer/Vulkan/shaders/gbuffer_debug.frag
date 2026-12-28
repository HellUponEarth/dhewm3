// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 4: r_vkShowGBuffer, the G-buffer drawn over the view:
// 1 albedo, 2 normal, 3 specular color, 4 roughness / metalness / occlusion, 5 emissive, 6 motion,
// 7 VRCS rates (red: half rate in x, green: half rate in y, yellow: 2x2).
#extension GL_EXT_samplerless_texture_functions : require

layout( set = 0, binding = 0 ) uniform texture2D gAlbedo;
layout( set = 0, binding = 1 ) uniform texture2D gNormal;
layout( set = 0, binding = 2 ) uniform texture2D gSpecular;
layout( set = 0, binding = 3 ) uniform texture2D gParams;
layout( set = 0, binding = 4 ) uniform texture2D gEmissive;
layout( set = 0, binding = 5 ) uniform texture2D gMotion;
layout( set = 0, binding = 6 ) uniform utexture2D ids;
layout( set = 0, binding = 7 ) uniform texture2D tileRates;

layout( push_constant ) uniform DebugParms {
	ivec4	viewport;		// x, y, width, height of the view in the window framebuffer (top down)
	ivec2	renderSize;		// of the G-buffer contents (dynamic resolution)
	uint	mode;
} parms;

layout( location = 0 ) out vec4 outColor;

vec3 DecodeNormal( vec2 e ) {
	e = e * 2.0 - 1.0;
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = clamp( -n.z, 0.0, 1.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return normalize( n );
}

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	ivec2 p = ivec2( f * vec2( parms.renderSize ) );
	if ( texelFetch( ids, p, 0 ).r == 0xffffffffu ) {
		discard;
	}
	vec3 c = vec3( 0.0 );
	switch ( parms.mode ) {
		case 1u: c = texelFetch( gAlbedo, p, 0 ).rgb; break;
		case 2u: c = DecodeNormal( texelFetch( gNormal, p, 0 ).xy ) * 0.5 + 0.5; break;
		case 3u: c = texelFetch( gSpecular, p, 0 ).rgb; break;
		case 4u: c = vec3( texelFetch( gSpecular, p, 0 ).a, texelFetch( gParams, p, 0 ).r, texelFetch( gAlbedo, p, 0 ).a ); break;
		case 5u: c = texelFetch( gEmissive, p, 0 ).rgb; break;
		case 6u: c = vec3( abs( texelFetch( gMotion, p, 0 ).rg ) * 50.0, 0.0 ); break;
		default: c = vec3( texelFetch( tileRates, p / 8, 0 ).rg, 0.0 ) * 0.8 + texelFetch( gAlbedo, p, 0 ).rgb * 0.2; break;
	}
	outColor = vec4( c, 1.0 );
}
// End of Code Modification - Vulkan Renderer Stage 4
