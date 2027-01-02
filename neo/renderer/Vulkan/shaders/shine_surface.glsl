// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Direct light on brushed metal, lacquer and cloth (SHADING_BRUSHED, SHADING_LACQUER, SHADING_CLOTH; their numbers are
// described in shine_gbuffer.glsl). The plain PBR highlight is one round spot whose size is the roughness. These three
// catch the light differently:
//		brushed metal	the fine parallel scratches are smooth along their length and rough across it, so a lamp shows as
//						a streak across the brushing that turns with the surface
//		lacquer			a second, clear and smooth layer on top: a small sharp highlight over the wide soft one of the
//						paint, stronger towards grazing angles, and it takes its share of the light from the layer below
//		cloth			fibres stand up from the weave and catch the light where the surface turns away from the eye:
//						no spot at all, a soft bright rim instead
// Start a change at SHINE_DirectLight, which the deferred lighting (lighting.comp) and the path tracer's direct light
// (pt_common.glsl) both call. Units and conventions are those of PBR_DirectLight (PBRShading.h): the BRDF times pi,
// times N.L. Brushed metal and lacquer return exactly PBR_DirectLight when their strength is 0.
//
// Written for this project from the published formulas:
//		Burley, "Physically-Based Shading at Disney", 2012: anisotropic GGX, the clear coat as a second lobe
//		Heitz, "Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs", 2014: its anisotropic visibility
//		Kelemen and Szirmay-Kalos, "A Microfacet Based Coupled Specular-Matte BRDF Model with Importance Sampling", 2001:
//			the visibility term of the coat
//		Estevez and Kulla, "Production Friendly Microfacet Sheen BRDF", 2017: the cloth distribution
//		Neubelt and Pettineo, "Crafting a Next-Gen Material Pipeline for The Order: 1886", 2013: the cloth visibility
// Needs pbr_brdf.glsl, scene.glsl and math.glsl.
const float SHINE_BRUSH_ASPECT	= 10.0;	// length to width of the roughness at full strength
const float SHINE_COAT_F0		= 0.04;	// refraction 1.5
const float SHINE_CLOTH_ROUGH	= 0.3;	// smoother "cloth" would be a sharp ring, which no weave shows
const float SHINE_CLOTH_MOST	= 0.3;	// of the light that the fibres of velvet send back, strength 1; cotton has a quarter of it

/*
====================
SHINE_BrushedLight

	along: the direction of the brushing, anywhere near the surface
====================
*/
vec3 SHINE_BrushedLight( vec3 along, float stretch, vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale ) {
	N = normalize( N );
	L = normalize( L );
	V = normalize( V );
	// the bumped normal has turned away from the tangent the direction was made from
	vec3 T = along - N * dot( along, N );
	float len = dot( T, T );
	if ( len < 1e-4 ) {
		return PBR_DirectLight( N, L, V, albedo, roughness, metalness, specularScale );
	}
	T *= inversesqrt( len );
	vec3 B = cross( N, T );
	float NdotL = clamp( dot( N, L ), 0.0, 1.0 );
	vec3 H = normalize( L + V );
	float NdotV = max( abs( dot( N, V ) ), 1.0e-4 );
	float VdotH = clamp( dot( V, H ), 0.0, 1.0 );
	float alpha = max( roughness, 0.045 );
	alpha *= alpha;
	// the product of the two stays alpha * alpha, which keeps the highlight as bright in its middle as the round one
	float aspect = sqrt( mix( 1.0, SHINE_BRUSH_ASPECT, clamp( stretch, 0.0, 1.0 ) ) );
	float alongT = max( alpha / aspect, 0.002 );
	float acrossT = min( alpha * aspect, 1.0 );
	float a2 = alongT * acrossT;
	vec3 d = vec3( acrossT * dot( T, H ), alongT * dot( B, H ), a2 * dot( N, H ) );
	float w = a2 / max( dot( d, d ), 1.0e-12 );
	float D = a2 * w * w / PBR_PI;
	float gv = NdotL * length( vec3( alongT * dot( T, V ), acrossT * dot( B, V ), NdotV ) );
	float gl = NdotV * length( vec3( alongT * dot( T, L ), acrossT * dot( B, L ), NdotL ) );
	float Vis = 0.5 / max( gv + gl, 1.0e-5 );
	vec3 f0 = mix( vec3( 0.04 ), albedo, metalness );
	vec3 F = PBR_F_Schlick( f0, VdotH ) * specularScale;
	vec3 specular = F * ( D * Vis * PBR_PI );
	vec3 diffuse = albedo * ( 1.0 - metalness ) * ( vec3( 1.0 ) - F );
	return ( diffuse + specular ) * NdotL;
}

/*
====================
SHINE_LacquerLight
====================
*/
vec3 SHINE_LacquerLight( float coat, float coatRoughness, vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale ) {
	vec3 below = PBR_DirectLight( N, L, V, albedo, roughness, metalness, specularScale );
	N = normalize( N );
	L = normalize( L );
	V = normalize( V );
	float NdotL = clamp( dot( N, L ), 0.0, 1.0 );
	vec3 H = normalize( L + V );
	float NdotH = clamp( dot( N, H ), 0.0, 1.0 );
	float VdotH = clamp( dot( V, H ), 0.0, 1.0 );
	float alpha = max( coatRoughness, 0.045 );
	alpha *= alpha;
	float f = 1.0 - VdotH;
	float f2 = f * f;
	// a light without specular keeps all of its light for the paint
	float F = ( SHINE_COAT_F0 + ( 1.0 - SHINE_COAT_F0 ) * f2 * f2 * f ) * coat * specularScale;
	float Vis = 0.25 / max( VdotH * VdotH, 1.0e-4 );
	return below * ( 1.0 - F ) + vec3( F * PBR_D_GGX( NdotH, alpha * alpha ) * Vis * PBR_PI * NdotL );
}

/*
====================
SHINE_ClothLight

	cloth: how much of the surface is cloth, the rest is lit as plain PBR
====================
*/
vec3 SHINE_ClothLight( float cloth, float tint, float strength, vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale ) {
	vec3 plain = PBR_DirectLight( N, L, V, albedo, roughness, metalness, specularScale );
	N = normalize( N );
	L = normalize( L );
	V = normalize( V );
	float NdotL = clamp( dot( N, L ), 0.0, 1.0 );
	vec3 H = normalize( L + V );
	float NdotV = max( abs( dot( N, V ) ), 1.0e-4 );
	float NdotH = clamp( dot( N, H ), 0.0, 1.0 );
	float alpha = max( roughness, SHINE_CLOTH_ROUGH );
	alpha *= alpha;
	// the fibres lie across the normal: nothing is mirrored straight back, the most at a right angle to it
	float inv = 1.0 / alpha;
	float D = ( 2.0 + inv ) * pow( max( 1.0 - NdotH * NdotH, 0.0 ), 0.5 * inv ) / ( 2.0 * PBR_PI );
	float Vis = 0.25 / max( NdotL + NdotV - NdotL * NdotV, 1.0e-4 );
	// dyed fibres give the sheen their color, bleached ones a white one
	vec3 hue = albedo / max( max( albedo.r, max( albedo.g, albedo.b ) ), 1.0e-3 );
	vec3 sheen = mix( vec3( 1.0 ), hue, tint ) * ( SHINE_CLOTH_MOST * strength * specularScale * D * Vis * PBR_PI );
	vec3 woven = ( albedo * ( 1.0 - metalness ) + sheen ) * NdotL;
	return mix( plain, woven, cloth );
}

/*
====================
SHINE_DirectLight

	Any PBR surface (ShadingIsPBR); numbers: the specular color of the G-buffer
====================
*/
vec3 SHINE_DirectLight( uint model, vec3 numbers, vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale ) {
	if ( model == SHADING_BRUSHED ) {
		return SHINE_BrushedLight( DecodeNormal( numbers.rg ), numbers.b, N, L, V, albedo, roughness, metalness, specularScale );
	}
	if ( model == SHADING_LACQUER ) {
		return SHINE_LacquerLight( numbers.r, numbers.g, N, L, V, albedo, roughness, metalness, specularScale );
	}
	if ( model == SHADING_CLOTH ) {
		return SHINE_ClothLight( numbers.r, numbers.g, numbers.b, N, L, V, albedo, roughness, metalness, specularScale );
	}
	return PBR_DirectLight( N, L, V, albedo, roughness, metalness, specularScale );
}
