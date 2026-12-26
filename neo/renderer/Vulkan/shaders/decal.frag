#version 460
// Code Modification - Vulkan Renderer Stage 4: a decal's albedo, normal and specular, premultiplied by its
// coverage (diffuse alpha times color and vertex alpha, which is how Doom 3 fades decals), where it lies
// on the surface in the visibility buffer.
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"
#include "decal_blend.glsl"

layout( set = 0, binding = 13 ) uniform utexture2D visibilityIds;	// Code Modification - Decals On Characters
layout( set = 0, binding = 14 ) uniform texture2D sceneDepth;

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

// view distance (clip w) of a depth buffer value
float DepthToW( float depth ) {
	float d = depth - parms.depthAlpha;
	return abs( d ) > 1e-9 ? parms.depthBeta / d : 1e9;
}

vec4 SampleStage( uint code, const vec4 rows[2], vec2 st ) {
	vec2 uv = TransformST( rows, st );
	return SampleTexture( code, uv, dFdx( uv ), dFdy( uv ) );
}

void main() {
	// coplanar test against the surface the decal was put on
	float wStored = DepthToW( texelFetch( sceneDepth, ivec2( gl_FragCoord.xy ), 0 ).r );
	float wDecal = DepthToW( gl_FragCoord.z );
	// Code Modification - Decal Distance: the gap is measured along the surface normal, not along the view
	// depth (was abs( wDecal - wStored ) > tolerance). A surface whose visible depth lies a little behind its
	// triangles (SilPOM hits, displacement) seen at a grazing angle, like a floor a few metres ahead, has a view
	// depth gap that grows with the distance although it is the same small gap along the normal, so blood
	// decals vanished a short way from the camera (user, 2026-12-21). The cosine is kept above 0.05 so a
	// surface seen exactly edge on doesn't accept any gap.
	vec3 toFrag = inWorld - view.viewOrigin.xyz;
	float fragDist = max( length( toFrag ), 1e-3 );
	float cosNormal = max( abs( dot( toFrag / fragDist, SafeNormalize( inNormal ) ) ), 0.05 );
	float rayGap = abs( wDecal - wStored ) * fragDist / max( wDecal, 1e-3 );
	if ( rayGap * cosNormal > parms.depthTolerance + wStored * parms.depthScale ) {
		discard;
	}
	// End of Code Modification - Decal Distance

	// Code Modification - Decals On Characters: the depth test alone also accepts a character that passes within the
	// tolerance of a decal (it grows with displaced walls), and painted it. Animated meshes only take decals of
	// their own entity, which are the blood overlays projected onto them.
	uint id = texelFetch( visibilityIds, ivec2( gl_FragCoord.xy ), 0 ).r;
	if ( id != VIS_EMPTY ) {
		Instance receiver = instances[clusters[id >> VIS_TRI_BITS].instance];
		if ( ( receiver.flags & INSTANCE_ANIMATED ) != 0u && receiver.entity != instances[parms.instance].entity ) {
			discard;
		}
	}
	// End of Code Modification - Decals On Characters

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
	texels.metalness = surf.metalness;
	if ( parms.join == 2u ) {
		texels.thickness = SampleStage( surf.diffuseTexture, surf.diffuseMatrix, inST ).rgb * surf.diffuseColor.rgb;
		texels.liquidSpecular = ( SampleStage( surf.specularTexture, surf.specularMatrix, inST ) * surf.specularColor ).rgb;
		texels.opticalDepth = surf.layerScale.rgb;
	} else {
		texels.thickness = texels.liquidSpecular = texels.opticalDepth = vec3( 0.0 );
	}
	DecalLayer layer = MakeDecalLayer( texels, parms.join );
	outAlbedo = layer.albedo;
	outNormal = layer.normal;
	outSpecular = layer.specular;
	outRoughness = layer.rough;
}
// End of Code Modification - Vulkan Renderer Stage 4
