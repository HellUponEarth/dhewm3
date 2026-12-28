// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Wet Surfaces: direct light on clear liquids (SHADING_WET: blood pools and the 3D blood). The
// color below is lit diffusely and the liquid's level surface reflects the lamp, with its reflectance at normal
// incidence from the G-buffer's specular color, whatever r_pbr is. Doom 3's own highlight is as wide as on
// plastic, and a point light on a surface this smooth would give a highlight smaller than a pixel, so the lamps
// count as having some size (WET_LAMP_ROUGHNESS). The peak is limited: it would only feed the bloom.
// Needs pbr_brdf.glsl.
const float WET_LAMP_ROUGHNESS = 0.15;
const float WET_MAX_HIGHLIGHT = 3.0;

vec3 WET_DirectLight( vec3 n, vec3 l, vec3 v, vec3 albedo, vec3 f0, float roughness, float specularScale ) {
	float nl = clamp( dot( n, l ), 0.0, 1.0 );
	float nv = max( abs( dot( n, v ) ), 1.0e-4 );
	vec3 h = normalize( l + v );
	float alpha = max( roughness, WET_LAMP_ROUGHNESS );
	alpha *= alpha;
	float a2 = alpha * alpha;
	vec3 f = PBR_F_Schlick( f0, clamp( dot( v, h ), 0.0, 1.0 ) ) * specularScale;
	float lobe = PBR_D_GGX( clamp( dot( n, h ), 0.0, 1.0 ), a2 ) * PBR_V_SmithGGXCorrelated( nv, nl, a2 ) * PBR_PI;
	return ( albedo * ( vec3( 1.0 ) - f ) + min( f * lobe, vec3( WET_MAX_HIGHLIGHT ) ) ) * nl;
}
// End of Code Modification - Wet Surfaces
