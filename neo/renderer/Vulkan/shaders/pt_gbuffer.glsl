// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the G-buffer as the path tracer's primary hit (the
// visibility buffer and the material pass give the first surface of every path). Needs pt_common.glsl.

layout( set = 0, binding = 1 ) uniform texture2D viewDepth;
layout( set = 0, binding = 2 ) uniform utexture2D ids;
layout( set = 0, binding = 3 ) uniform texture2D gNormal;
layout( set = 0, binding = 5 ) uniform texture2D gAlbedo;
layout( set = 0, binding = 6 ) uniform texture2D gSpecular;
layout( set = 0, binding = 7 ) uniform texture2D gParams;

/*
====================
HasSurface
====================
*/
bool HasSurface( ivec2 pixel ) {
	return texelFetch( ids, pixel, 0 ).r != VIS_EMPTY;
}

/*
====================
LoadSurface
====================
*/
PTSurface LoadSurface( ivec2 pixel ) {
	PTSurface s;
	s.w = texelFetch( viewDepth, pixel, 0 ).r;
	s.p = ReconstructPosition( PixelToNdc( pixel ), s.w );
	s.n = DecodeNormal( texelFetch( gNormal, pixel, 0 ).rg );
	s.v = normalize( lc.viewOrigin.xyz - s.p );
	vec4 albedoOcc = texelFetch( gAlbedo, pixel, 0 );
	vec4 specRough = texelFetch( gSpecular, pixel, 0 );
	vec2 params = texelFetch( gParams, pixel, 0 ).rg;
	uint model = uint( params.g * 255.0 + 0.5 );
	s.albedo = ToLinear( albedoOcc.rgb );
	s.occlusion = albedoOcc.a;
	s.specular = specRough.rgb;
	s.roughness = specRough.a;
	s.metalness = params.r;
	s.pbr = ShadingIsPBR( model ) && ( lc.options.x & LIGHTING_PBR ) != 0u;
	s.model = model;
	s.unlit = model == SHADING_UNLIT;
	s.wet = model == SHADING_WET;
	s.hair = model == SHADING_HAIR;
	s.eye = model == SHADING_EYE;
	return s;
}

/*
====================
SurfaceGuide

	What the reuse passes and the denoisers compare surfaces by: octahedral normal, view distance (0: no surface), roughness
====================
*/
vec4 SurfaceGuide( ivec2 pixel ) {
	if ( !HasSurface( pixel ) ) {
		return vec4( 0.0 );
	}
	return vec4( OctEncode( DecodeNormal( texelFetch( gNormal, pixel, 0 ).rg ) ), texelFetch( viewDepth, pixel, 0 ).r, texelFetch( gSpecular, pixel, 0 ).a );
}
