#version 460
// Code Modification - Vulkan Renderer Stage 4: a decal's albedo, normal and specular, premultiplied by its
// coverage (diffuse alpha times color and vertex alpha, which is how Doom 3 fades decals), where it lies
// on the surface in the visibility buffer.
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"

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

	// Code Modification - Joined Decals: wet decals are added up, weighted by a high power of their coverage, and
	// gbuffer_update.comp divides by the weights. Coverage stands for the thickness of the blood: where the rim
	// of one splat lies on the middle of another, the thicker one decides color and normal, so the inner rims
	// disappear and the splats run together into one pool. The small linear part keeps the weight of nearly
	// transparent pixels representable in half floats.
	if ( parms.join != 0u ) {
		float c2 = coverage * coverage;
		float c4 = c2 * c2;
		float weight = c4 * c4 * c4 + coverage * 0.001;
		outAlbedo = vec4( clamp( diffuse.rgb, 0.0, 1.0 ) * weight, coverage );	// alpha: blended with max
		// Code Modification - Decal Transmittance: the diffuse map is the liquid's thickness. The light that is left,
		// mix( 1, 2 ^ -depth, coverage ), multiplies the surface's albedo; its logarithms add up, so overlapping
		// splats give the product in any order. At least 1/65536 is left, so green and blue
		// stay at 0 after r_vkLiquidMinLight has shrunk the depths.
		if ( parms.join == 2u ) {
			vec3 thickness = clamp( SampleStage( surf.diffuseTexture, surf.diffuseMatrix, inST ).rgb * surf.diffuseColor.rgb, 0.0, 1.0 );
			vec3 left = mix( vec3( 1.0 ), exp2( -surf.layerScale.rgb * thickness ), coverage );
			outAlbedo.rgb = -log2( max( left, vec3( 1.0 / 65536.0 ) ) );
			// a fading decal loses coverage only, its reflectance stays the liquid's
			specular = ( SampleStage( surf.specularTexture, surf.specularMatrix, inST ) * surf.specularColor ).rgb;
		}
		// End of Code Modification - Decal Transmittance
		outNormal = vec4( n * weight, weight );
		outSpecular = vec4( clamp( specular, 0.0, 1.0 ), clamp( surf.roughness, 0.0, 1.0 ) ) * weight;
		outRoughness = vec4( coverage * 0.125 );	// how much blood lies here, up to 8 full layers
		return;
	}
	// End of Code Modification - Joined Decals

	outAlbedo = vec4( clamp( diffuse.rgb, 0.0, 1.0 ) * coverage, coverage );
	outNormal = vec4( n * coverage, coverage );
	outSpecular = vec4( clamp( specular, 0.0, 1.0 ) * coverage, coverage );
	// Code Modification - Wet Decals: only materials with a pbrParms roughness replace the surface's roughness
	float roughCoverage = surf.roughness >= 0.0 ? coverage : 0.0;
	// Code Modification - Decal Metalness: these materials bring their metalness too (a negative one means "from the
	// ORM map", which decals don't read). Blood on a metal floor kept the floor's and shone like red chrome.
	outRoughness = vec4( clamp( surf.roughness, 0.0, 1.0 ), clamp( surf.metalness, 0.0, 1.0 ), 0.0, 1.0 ) * roughCoverage;
	// End of Code Modification - Wet Decals
}
// End of Code Modification - Vulkan Renderer Stage 4
