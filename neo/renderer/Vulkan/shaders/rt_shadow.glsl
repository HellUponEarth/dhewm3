// Code Modification - Vulkan Renderer Stage 6: ray traced shadows shared by the deferred lighting pass
// (lighting.comp) and the forward interaction pass (forward_interaction.frag): the scene buffers an alpha
// tested candidate hit reads, the TLAS, and Doom 3's specular table. The including shader declares
// samplers[NUM_SAMPLERS] (binding 128) and textures2D[] (set 1) first; scene.glsl must be included.
// Moved here unchanged from lighting.comp (stage 5).
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require

layout( std430, set = 0, binding = 11 ) readonly buffer Instances { Instance instances[]; };
layout( std430, set = 0, binding = 12 ) readonly buffer Geometries { Geometry geometries[]; };
layout( std430, set = 0, binding = 13 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 14 ) readonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 15 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
layout( std430, set = 0, binding = 16 ) readonly buffer DynamicIndexes { uint dynamicIndexes[]; };
layout( set = 0, binding = 17 ) uniform accelerationStructureEXT tlas;

const uint DRAWVERT_FLOATS = 15u;
const uint RT_MASK_SHADOW = 1u;
// Code Modification - Alpha Textures: ray flags of closest hit queries. Lit two sided materials (most grates and fences)
// exist twice in the scene, a front and a reversed copy in the same plane (idRenderModelStatic::FinishSurfaces),
// so a ray hit both at the same distance and which one won was up to the build of that frame. Half of
// the rays took the copy facing away, which counts as the inside of a mesh and is black: the indirect light
// and the reflections around such surfaces flickered. The flag drops the copy that faces away; it only
// affects instances without TriangleCullDisable (INSTANCE_BACK_TWIN, vk_raytrace.cpp).
// Doom 3's front side is clockwise, which is the back side to Vulkan.
const uint RT_CLOSEST_HIT_FLAGS = gl_RayFlagsCullFrontFacingTrianglesEXT;
// End of Code Modification - Alpha Textures

vec4 SampleLod0( uint code, vec2 uv ) {
	uint slot = code & 0xffffffu;
	uint samplerIndex = min( code >> 24u, uint( NUM_SAMPLERS - 1 ) );
	return textureLod( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), uv, 0.0 );
}

// Doom 3's specular table (R_SpecularTableImage): what the ARB2 interaction program reads for N.H
float SpecularTable( float x ) {
	float f = max( ( clamp( x, 0.0, 1.0 ) - 0.75 ) * 4.0, 0.0 );
	return f * f;
}

// alpha test of a candidate hit on a perforated caster, like the visibility buffer's alpha tested pass
bool CandidateBlocks( rayQueryEXT q ) {
	uint instanceIndex = rayQueryGetIntersectionInstanceCustomIndexEXT( q, false );
	// Code Modification - Vulkan Renderer Validation Fix: read the instance in place. A local copy of the buffer's struct keeps its
	// explicit layout decorations, which current spirv-val rejects for Function variables.
	// End of Code Modification - Vulkan Renderer Validation Fix
	// Code Modification - Tessellation Ray Tracing Proxy: the base mesh of a displaced surface lies within the
	// displacement margin of the drawn surface, so a hit on it that close to the ray's origin is the surface
	// itself. Collision rays (particles, gameplay queries: RT_SOLID_PROXIES) start anywhere and keep every hit.
	if ( ( instances[instanceIndex].flags & INSTANCE_TESS_PROXY ) != 0u ) {
#ifdef RT_SOLID_PROXIES
		return true;
#else
		return rayQueryGetIntersectionTEXT( q, false ) > instances[instanceIndex].alphaRef;
#endif
	}
	// End of Code Modification - Tessellation Ray Tracing Proxy
	if ( ( instances[instanceIndex].flags & INSTANCE_PERFORATED ) == 0u ) {
		return true;
	}
	Geometry geo = geometries[instances[instanceIndex].geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uint first = geo.firstIndex + uint( rayQueryGetIntersectionPrimitiveIndexEXT( q, false ) ) * 3u;
	vec2 st = vec2( 0.0 );
	vec2 bary = rayQueryGetIntersectionBarycentricsEXT( q, false );
	vec3 weights = vec3( 1.0 - bary.x - bary.y, bary.x, bary.y );
	for ( uint c = 0u; c < 3u; c++ ) {
		uint v = ( dynamicPool ? dynamicIndexes[first + c] : staticIndexes[first + c] ) + geo.firstVertex;
		uint f = v * DRAWVERT_FLOATS + 3u;
		vec2 vst = dynamicPool ? vec2( dynamicVertices[f], dynamicVertices[f + 1u] ) : vec2( staticVertices[f], staticVertices[f + 1u] );
		st += vst * weights[c];
	}
	// Code Modification - Alpha Textures: the stage's texture matrix, as in the visibility buffer
	st = vec2( dot( instances[instanceIndex].alphaMatrix[0].xy, st ) + instances[instanceIndex].alphaMatrix[0].w,
		dot( instances[instanceIndex].alphaMatrix[1].xy, st ) + instances[instanceIndex].alphaMatrix[1].w );
	// End of Code Modification - Alpha Textures
	return SampleLod0( instances[instanceIndex].alphaTexture, st ).a > instances[instanceIndex].alphaRef;
}

// 1 lit, 0 in shadow
float TraceShadow( vec3 origin, vec3 target ) {
	vec3 d = target - origin;
	float dist = length( d );
	if ( dist <= 1e-3 ) {
		return 1.0;
	}
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT,
		RT_MASK_SHADOW, origin, 0.0, d / dist, dist - 1e-2 );
	while ( rayQueryProceedEXT( q ) ) {
		if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
			rayQueryConfirmIntersectionEXT( q );
		}
	}
	return rayQueryGetIntersectionTypeEXT( q, true ) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}
// End of Code Modification - Vulkan Renderer Stage 6
