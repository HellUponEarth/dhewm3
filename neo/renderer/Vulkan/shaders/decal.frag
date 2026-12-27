// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 4: a decal's albedo, normal and specular, premultiplied by its
// coverage (diffuse alpha times color and vertex alpha, which is how Doom 3 fades decals), where it lies
// on the surface in the visibility buffer.
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"
#include "decal_blend.glsl"

#include "decal_surface.glsl"

layout( location = 0 ) in vec2 inST;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inTangent0;
layout( location = 4 ) in vec3 inTangent1;
layout( location = 5 ) in vec3 inWorld;	// Code Modification - Decal Distance

layout( location = 0 ) out vec4 outAlbedo;		// premultiplied rgb, coverage
layout( location = 1 ) out vec4 outNormal;		// world normal * coverage, coverage
layout( location = 2 ) out vec4 outSpecular;	// premultiplied rgb, coverage
layout( location = 3 ) out vec4 outRoughness;	// Code Modification - Wet Decals: roughness and metalness * coverage, 0, coverage

vec4 SampleStage( uint code, const vec4 rows[2], vec2 st ) {
	vec2 uv = TransformST( rows, st );
	return SampleTexture( code, uv, dFdx( uv ), dFdy( uv ) );
}

void main() {
	if ( !DecalOnSurface( gl_FragCoord, inWorld, inNormal ) ) {
		discard;
	}
	Surface surf = surfaces[parms.instance];
	vec4 vertexScale = vec4( 1.0 );
	if ( ( surf.flags & SURFACE_VERTEX_COLOR ) != 0u ) {
		vertexScale = inColor;
	} else if ( ( surf.flags & SURFACE_INVERSE_VERTEX_COLOR ) != 0u ) {
		vertexScale = 1.0 - inColor;
	}
	vec4 diffuse = SampleStage( surf.diffuseTexture, surf.diffuseMatrix, inST ) * surf.diffuseColor * vertexScale;
	float coverage = clamp( diffuse.a, 0.0, 1.0 );
	if ( coverage <= 0.0 ) {
		discard;
	}
	vec3 specular = ( SampleStage( surf.specularTexture, surf.specularMatrix, inST ) * surf.specularColor * vertexScale ).rgb;
	vec3 local = DecodeNormalMap( SampleStage( surf.bumpTexture, surf.bumpMatrix, inST ) );
	// Code Modification - Wet Surfaces: a liquid levels itself; at full strength the slopes at a pool's rim tear the
	// mirrored room apart
	if ( parms.join == 2u ) {
		local.xy *= 0.5;
	}
	// End of Code Modification - Wet Surfaces
	vec3 n = normalize( inNormal );
	vec3 bumped = SafeNormalize( inTangent0 ) * local.x + SafeNormalize( inTangent1 ) * local.y + n * local.z;
	n = dot( bumped, bumped ) > 1e-12 ? normalize( bumped ) : n;

	DecalTexels texels;
	texels.diffuse = diffuse;
	texels.specular = specular;
	texels.normal = n;
	texels.roughness = surf.roughness;
	if ( surf.roughness < 0.0 && ( surf.flags & SURFACE_PBR ) != 0u ) {
		texels.roughness = SampleStage( surf.pbrTexture, surf.diffuseMatrix, inST ).g;	// ORM map
	}
	texels.metalness = surf.metalness;
	if ( parms.join == 2u ) {
		texels.thickness = SampleStage( surf.diffuseTexture, surf.diffuseMatrix, inST ).rgb * surf.diffuseColor.rgb;
		texels.liquidSpecular = ( SampleStage( surf.specularTexture, surf.specularMatrix, inST ) * surf.specularColor ).rgb;
		texels.opticalDepth = surf.layerScale.rgb;
	} else {
		texels.thickness = texels.liquidSpecular = texels.opticalDepth = vec3( 0.0 );
	}
	texels.adds = ( surf.flags & SURFACE_ADDS ) != 0u;
	texels.addsLight = ( surf.flags & SURFACE_ADDS_LINEAR ) != 0u;
	DecalLayer layer = MakeDecalLayer( texels, parms.join );
	outAlbedo = layer.albedo;
	outNormal = layer.normal;
	outSpecular = layer.specular;
	outRoughness = layer.rough;
}
// End of Code Modification - Vulkan Renderer Stage 4
