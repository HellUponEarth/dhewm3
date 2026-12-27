// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Volumetric Gas: lays the gas over the lit scene: the scene dimmed by the smoke and its shadow, plus the
// smoke's light and the fire. Where hot gas is in view the scene is read from a copy, shifted by the heat.
#extension GL_EXT_samplerless_texture_functions : require
layout( set = 0, binding = 0 ) uniform texture2D gasImage;
layout( set = 0, binding = 1 ) uniform texture2D gasExtra;
layout( set = 0, binding = 2 ) uniform texture2D viewDepth;
layout( set = 0, binding = 3 ) uniform texture2D sceneCopy;
layout( set = 0, binding = 4 ) uniform texture2D shadowMap;
layout( set = 0, binding = 128 ) uniform sampler linearClamp;
layout( push_constant ) uniform Parms {
	ivec4	viewport;		// of the scene in the window framebuffer (top down)
	ivec4	size;			// render size, march size
	ivec4	options;		// march pixels per side, haze, shadow
} parms;
layout( location = 0 ) out vec4 outColor;	// blended: src + dst * src alpha

void main() {
	vec2 f = ( gl_FragCoord.xy - vec2( parms.viewport.xy ) ) / vec2( parms.viewport.zw );
	if ( any( lessThan( f, vec2( 0.0 ) ) ) || any( greaterThanEqual( f, vec2( 1.0 ) ) ) ) {
		discard;
	}
	ivec2 p = ivec2( f * vec2( parms.size.xy ) );
	int scale = parms.options.x;
	ivec2 at = p / scale;
	float depth = texelFetch( viewDepth, p, 0 ).r;
	vec4 image, extra;
	if ( scale > 1 ) {
		// of the four nearest rays, blend those that ended at this pixel's surface: smoke doesn't bleed over edges
		vec2 g = vec2( p ) / float( scale );
		ivec2 b = ivec2( floor( g ) );
		vec2 w = g - vec2( b );
		image = vec4( 0.0 );
		extra = vec4( 0.0 );
		float sum = 0.0;
		for ( int i = 0; i < 4; i++ ) {
			ivec2 o = ivec2( i & 1, i >> 1 );
			ivec2 c = min( b + o, parms.size.zw - 1 );
			float d = texelFetch( viewDepth, min( c * scale, parms.size.xy - 1 ), 0 ).r;
			vec2 k = mix( 1.0 - w, w, vec2( o ) );
			float weight = ( k.x * k.y + 1e-3 ) / ( 1.0 + abs( d - depth ) / max( depth, 1.0 ) * 100.0 );
			image += texelFetch( gasImage, c, 0 ) * weight;
			extra += texelFetch( gasExtra, c, 0 ) * weight;
			sum += weight;
		}
		image /= sum;
		extra /= sum;
	} else {
		image = texelFetch( gasImage, at, 0 );
		extra = texelFetch( gasExtra, at, 0 );
	}
	float through = image.a;
	if ( parms.options.z != 0 ) {
		vec2 uv = ( vec2( p ) + 0.5 ) * 0.5 / vec2( textureSize( shadowMap, 0 ) );
		through *= textureLod( sampler2D( shadowMap, linearClamp ), uv, 0.0 ).r;
	}
	if ( parms.options.y != 0 && dot( extra.xy, extra.xy ) > 1e-8 ) {
		vec2 shifted = clamp( f + extra.xy * vec2( float( parms.viewport.w ) / float( parms.viewport.z ), 1.0 ), vec2( 0.0 ), vec2( 0.999 ) );
		float d = texelFetch( viewDepth, ivec2( shifted * vec2( parms.size.xy ) ), 0 ).r;
		if ( d <= 0.0 || d >= extra.z * 0.98 ) {	// not from something in front of the heat
			vec2 at2 = ( vec2( parms.viewport.xy ) + shifted * vec2( parms.viewport.zw ) ) / vec2( textureSize( sceneCopy, 0 ) );
			outColor = vec4( textureLod( sampler2D( sceneCopy, linearClamp ), at2, 0.0 ).rgb * through + image.rgb, 0.0 );
			return;
		}
	}
	if ( through >= 0.9995 && max( image.r, max( image.g, image.b ) ) <= 0.0 ) {
		discard;
	}
	outColor = vec4( image.rgb, through );
}
// End of Code Modification - Volumetric Gas
