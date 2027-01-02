/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// the shading model of PBR materials (pbrMap / pbrParms)
// under lamps and the flashlight, shared by every interaction shader.

#ifndef __PBRSHADING_H__
#define __PBRSHADING_H__

/*
=================================================================================

PBR_GLSL_BRDF

GLSL source of the direct lighting model, kept in one place so the stock interaction path
(tr_pbr.cpp), clustered forward (tr_clustered.cpp), virtual texturing (VirtualTexture.cpp) and
any later backend (Vulkan / SPIR-V) shade a PBR material the same way.

Written in the common subset of GLSL 1.10 and GLSL 4.50: plain functions on floats and vectors,
no texture lookups, no #version line, no precision qualifiers, no in / out globals. Concatenate it
after the #version line (and after any #extension lines) of the shader that uses it.

Model
-----
* Specular: Cook-Torrance microfacet BRDF with the GGX / Trowbridge-Reitz distribution, the height
  correlated Smith visibility term and Schlick's Fresnel approximation (the model of the glTF 2.0
  metallic-roughness specification and of most current engines). Perceptual roughness is squared
  into alpha and clamped to 0.045 so point lights never collapse into a sub pixel highlight.
* Diffuse: Lambert, scaled by ( 1 - metalness ) and by ( 1 - F ) so a surface can't reflect more
  energy than it receives.
* Inputs follow the ORM convention of the pbrMap material keyword: R = ambient occlusion,
  G = roughness, B = metalness. pbrParms constants override the map channels (< 0 = use the map).
* Units: Doom 3 lights have no 1 / pi in their diffuse response (a white surface facing a light
  gets exactly the light color). The whole BRDF is therefore multiplied by pi, which keeps a rough
  white dielectric as bright as the original shading and only redistributes the light into
  highlights for smooth and metallic surfaces.
* Every vector may be unnormalized and in any space (the interaction shaders use tangent space,
  like the original interaction program), as long as N, L and V share it.

Provenance: original code written for this project from the public formulas (Walter et al. 2007
"Microfacet Models for Refraction through Rough Surfaces"; Heitz 2014 "Understanding the Masking-
Shadowing Function in Microfacet-Based BRDFs"; Schlick 1994; Karis 2013 "Real Shading in Unreal
Engine 4"; the Khronos glTF 2.0 specification, Appendix B).

=================================================================================
*/
#define PBR_GLSL_BRDF \
	"const float PBR_PI = 3.14159265;\n" \
	/* GGX / Trowbridge-Reitz normal distribution, a2 = alpha^2 */ \
	"float PBR_D_GGX( float NdotH, float a2 ) {\n" \
	"	float d = ( NdotH * a2 - NdotH ) * NdotH + 1.0;\n" \
	"	return a2 / ( PBR_PI * d * d + 1.0e-7 );\n" \
	"}\n" \
	/* height correlated Smith masking-shadowing, already divided by 4 NdotL NdotV */ \
	"float PBR_V_SmithGGXCorrelated( float NdotV, float NdotL, float a2 ) {\n" \
	"	float gv = NdotL * sqrt( NdotV * NdotV * ( 1.0 - a2 ) + a2 );\n" \
	"	float gl = NdotV * sqrt( NdotL * NdotL * ( 1.0 - a2 ) + a2 );\n" \
	"	return 0.5 / max( gv + gl, 1.0e-5 );\n" \
	"}\n" \
	"vec3 PBR_F_Schlick( vec3 f0, float VdotH ) {\n" \
	"	float f = 1.0 - VdotH;\n" \
	"	float f2 = f * f;\n" \
	"	return f0 + ( vec3( 1.0 ) - f0 ) * ( f2 * f2 * f );\n" \
	"}\n" \
	/* ORM texel + pbrParms overrides ( x = roughness, y = metalness, < 0 = from the map ) */ \
	/* -> ( ambient occlusion, roughness, metalness ) */ \
	"vec3 PBR_SurfaceParms( vec3 orm, vec2 overrides ) {\n" \
	"	float rough = overrides.x >= 0.0 ? overrides.x : orm.g;\n" \
	"	float metal = overrides.y >= 0.0 ? overrides.y : orm.b;\n" \
	"	return vec3( clamp( orm.r, 0.0, 1.0 ), clamp( rough, 0.0, 1.0 ), clamp( metal, 0.0, 1.0 ) );\n" \
	"}\n" \
	/* Light reflected towards V by one punctual light of unit color, in Doom 3 light units: */ \
	/* ( diffuse + specular ) * NdotL. Multiply by the light color and attenuation. */ \
	/* specularScale: 0 drops the specular lobe (nospecular lights, r_skipSpecular), 1 = full. */ \
	"vec3 PBR_DirectLight( vec3 N, vec3 L, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale ) {\n" \
	"	N = normalize( N );\n" \
	"	L = normalize( L );\n" \
	"	V = normalize( V );\n" \
	"	float NdotL = clamp( dot( N, L ), 0.0, 1.0 );\n" \
	"	vec3 H = normalize( L + V );\n" \
	"	float NdotV = max( abs( dot( N, V ) ), 1.0e-4 );\n" \
	"	float NdotH = clamp( dot( N, H ), 0.0, 1.0 );\n" \
	"	float VdotH = clamp( dot( V, H ), 0.0, 1.0 );\n" \
	"	float alpha = max( roughness, 0.045 );\n" \
	"	alpha *= alpha;\n" \
	"	float a2 = alpha * alpha;\n" \
	"	vec3 f0 = mix( vec3( 0.04 ), albedo, metalness );\n" \
	"	vec3 F = PBR_F_Schlick( f0, VdotH ) * specularScale;\n" \
	"	vec3 specular = F * ( PBR_D_GGX( NdotH, a2 ) * PBR_V_SmithGGXCorrelated( NdotV, NdotL, a2 ) * PBR_PI );\n" \
	"	vec3 diffuse = albedo * ( 1.0 - metalness ) * ( vec3( 1.0 ) - F );\n" \
	"	return ( diffuse + specular ) * NdotL;\n" \
	"}\n" \
	/* Code Modification - Lamp Shapes: the same for a lamp with a size. The diffuse part is the one above; the highlight is */ \
	/* looked for in direction Ls, a point of the lamp near the mirrored view (LampHighlight in shaders/lamp_shape.glsl), */ \
	/* and energy takes back what the larger highlight would add. */ \
	"vec3 PBR_DirectLightShaped( vec3 N, vec3 L, vec3 Ls, vec3 V, vec3 albedo, float roughness, float metalness, float specularScale, float energy ) {\n" \
	"	N = normalize( N );\n" \
	"	L = normalize( L );\n" \
	"	V = normalize( V );\n" \
	"	float NdotL = clamp( dot( N, L ), 0.0, 1.0 );\n" \
	"	float NdotLs = clamp( dot( N, Ls ), 0.0, 1.0 );\n" \
	"	vec3 Hs = normalize( Ls + V );\n" \
	"	float NdotV = max( abs( dot( N, V ) ), 1.0e-4 );\n" \
	"	float alpha = max( roughness, 0.045 );\n" \
	"	alpha *= alpha;\n" \
	"	float a2 = alpha * alpha;\n" \
	"	vec3 f0 = mix( vec3( 0.04 ), albedo, metalness );\n" \
	"	vec3 F = PBR_F_Schlick( f0, clamp( dot( V, normalize( L + V ) ), 0.0, 1.0 ) ) * specularScale;\n" \
	"	vec3 Fs = PBR_F_Schlick( f0, clamp( dot( V, Hs ), 0.0, 1.0 ) ) * ( specularScale * energy );\n" \
	"	vec3 specular = Fs * ( PBR_D_GGX( clamp( dot( N, Hs ), 0.0, 1.0 ), a2 ) * PBR_V_SmithGGXCorrelated( NdotV, NdotLs, a2 ) * PBR_PI );\n" \
	"	vec3 diffuse = albedo * ( 1.0 - metalness ) * ( vec3( 1.0 ) - F );\n" \
	"	return diffuse * NdotL + specular * NdotLs;\n" \
	"}\n"
	/* End of Code Modification - Lamp Shapes */

#endif /* !__PBRSHADING_H__ */
