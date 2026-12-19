// Code Modification - Vulkan Renderer Stage 4: compute material evaluation (deferred texturing). Each
// workgroup shades one 8x8 tile from its material type's list. A pixel's triangle comes from the
// visibility buffer; position, texture coordinates, tangent frame and vertex color are interpolated with
// perspective correct barycentrics, whose screen space derivatives give the texture gradients (compute
// has no hardware derivatives). The material is evaluated once per pixel, or once per VRCS group, and
// written to the G-buffer, with the motion vector of every pixel. Included by material_lit.comp and
// material_unlit.comp with MATERIAL_TYPE set.
#include "material_common.glsl"
#include "material_tiles.glsl"

layout( local_size_x = 64 ) in;

layout( std430, set = 0, binding = 11 ) readonly buffer Tiles { uint tiles[]; };
layout( std430, set = 0, binding = 12 ) readonly buffer TileCounts { uint tileCounts[]; };
layout( set = 0, binding = 13 ) uniform utexture2D ids;

layout( set = 0, binding = 384, rgba8 ) uniform writeonly image2D gAlbedo;			// rgb albedo, a occlusion
layout( set = 0, binding = 385, rg16 ) uniform writeonly image2D gNormal;			// octahedral world normal
layout( set = 0, binding = 386, rgba8 ) uniform writeonly image2D gSpecular;		// rgb specular color, a roughness
layout( set = 0, binding = 387, rgba8 ) uniform writeonly image2D gParams;			// r metalness, g shading model
layout( set = 0, binding = 388, r11f_g11f_b10f ) uniform writeonly image2D gEmissive;
layout( set = 0, binding = 389, rg16f ) uniform writeonly image2D gMotion;			// uv this frame - uv last frame
// Code Modification - Vulkan Renderer Stage 5: view distance (clip w) for the lighting passes. Not the
// depth buffer, which the weapon depth hack compresses.
layout( set = 0, binding = 390, r32f ) uniform writeonly image2D gViewDepth;
// End of Code Modification - Vulkan Renderer Stage 5

layout( push_constant ) uniform MaterialParms {
	uint	tileCapacity;
	uint	vrcs;				// 0: shade every pixel
} parms;

shared uint sharedIds[64];
shared vec4 sharedAlbedo[64];
shared vec4 sharedSpecular[64];
shared vec4 sharedNormalParams[64];	// xy octahedral normal, z metalness, w shading model
shared vec3 sharedEmissive[64];

struct GBufferTexel {
	vec4	albedo;
	vec2	normal;
	vec4	specular;
	vec2	params;
	vec3	emissive;
};

// pixel center in NDC (clip y up, rows go down)
vec2 PixelToNdc( ivec2 pixel ) {
	return vec2( ( float( pixel.x ) + 0.5 ) * view.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * view.renderSize.w * 2.0 );
}

GBufferTexel EvaluateMaterial( uint id, ivec2 pixel, vec2 rate ) {
	Cluster cluster = clusters[id >> VIS_TRI_BITS];
	Instance inst = instances[cluster.instance];
	Geometry geo = geometries[inst.geometry];
	Surface surf = surfaces[cluster.instance];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uvec3 vi = TriangleVertexes( cluster, geo, id & ( ( 1u << VIS_TRI_BITS ) - 1u ) );
	Vertex v0 = LoadVertex( dynamicPool, vi.x );
	Vertex v1 = LoadVertex( dynamicPool, vi.y );
	Vertex v2 = LoadVertex( dynamicPool, vi.z );
	vec4 c0 = view.viewProj * vec4( TransformPoint( inst.model, v0.position ), 1.0 );
	vec4 c1 = view.viewProj * vec4( TransformPoint( inst.model, v1.position ), 1.0 );
	vec4 c2 = view.viewProj * vec4( TransformPoint( inst.model, v2.position ), 1.0 );
	Barycentrics b = ComputeBarycentrics( c0, c1, c2, PixelToNdc( pixel ), vec2( 2.0 * view.renderSize.z, -2.0 * view.renderSize.w ) );
	// a coarse VRCS group shades for all its pixels: a footprint as large as the group
	b.ddx *= rate.x;
	b.ddy *= rate.y;

	vec2 st = v0.st * b.lambda.x + v1.st * b.lambda.y + v2.st * b.lambda.z;
	vec2 stdx = v0.st * b.ddx.x + v1.st * b.ddx.y + v2.st * b.ddx.z;
	vec2 stdy = v0.st * b.ddy.x + v1.st * b.ddy.y + v2.st * b.ddy.z;
	vec4 color = v0.color * b.lambda.x + v1.color * b.lambda.y + v2.color * b.lambda.z;
	vec3 n = normalize( TransformVector( inst.model, v0.normal * b.lambda.x + v1.normal * b.lambda.y + v2.normal * b.lambda.z ) );

	GBufferTexel g;
	g.albedo = vec4( 0.0, 0.0, 0.0, 1.0 );
	g.specular = vec4( 0.0 );
	g.params = vec2( 0.0, float( SHADING_UNLIT ) / 255.0 );
	g.emissive = vec3( 0.0 );

#if MATERIAL_TYPE == 0
	vec4 vertexScale = vec4( 1.0 );
	if ( ( surf.flags & SURFACE_VERTEX_COLOR ) != 0u ) {
		vertexScale = color;
	} else if ( ( surf.flags & SURFACE_INVERSE_VERTEX_COLOR ) != 0u ) {
		vertexScale = 1.0 - color;
	}
	vec4 diffuse = SampleTexture( surf.diffuseTexture, TransformST( surf.diffuseMatrix, st ),
		TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ) * surf.diffuseColor * vertexScale;
	vec4 specular = SampleTexture( surf.specularTexture, TransformST( surf.specularMatrix, st ),
		TransformGradient( surf.specularMatrix, stdx ), TransformGradient( surf.specularMatrix, stdy ) ) * surf.specularColor * vertexScale;
	vec3 local = DecodeNormalMap( SampleTexture( surf.bumpTexture, TransformST( surf.bumpMatrix, st ),
		TransformGradient( surf.bumpMatrix, stdx ), TransformGradient( surf.bumpMatrix, stdy ) ) );
	// unit tangents: a scaled model matrix must not tilt the normal map
	vec3 t = SafeNormalize( TransformVector( inst.model, v0.tangent0 * b.lambda.x + v1.tangent0 * b.lambda.y + v2.tangent0 * b.lambda.z ) );
	vec3 bt = SafeNormalize( TransformVector( inst.model, v0.tangent1 * b.lambda.x + v1.tangent1 * b.lambda.y + v2.tangent1 * b.lambda.z ) );
	vec3 bumped = t * local.x + bt * local.y + n * local.z;
	n = dot( bumped, bumped ) > 1e-12 ? normalize( bumped ) : n;

	float occlusion = 1.0, roughness = 0.0, metalness = 0.0;
	uint model = SHADING_DOOM;
	if ( ( surf.flags & SURFACE_PBR ) != 0u ) {
		// the ORM map shares the diffuse map's texture space (see Material.h)
		vec4 orm = SampleTexture( surf.pbrTexture, TransformST( surf.diffuseMatrix, st ),
			TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) );
		occlusion = orm.r;
		roughness = surf.roughness >= 0.0 ? surf.roughness : orm.g;
		metalness = surf.metalness >= 0.0 ? surf.metalness : orm.b;
		model = SHADING_PBR;
	}
	g.albedo = vec4( clamp( diffuse.rgb, 0.0, 1.0 ), occlusion );
	g.specular = vec4( clamp( specular.rgb, 0.0, 1.0 ), roughness );
	g.params = vec2( metalness, float( model ) / 255.0 );
#endif

	if ( ( surf.flags & SURFACE_EMISSIVE ) != 0u ) {
		vec4 e = SampleTexture( surf.emissiveTexture, TransformST( surf.emissiveMatrix, st ),
			TransformGradient( surf.emissiveMatrix, stdx ), TransformGradient( surf.emissiveMatrix, stdy ) ) * surf.emissiveColor;
		if ( ( surf.flags & SURFACE_EMISSIVE_VERTEX_COLOR ) != 0u ) {
			e *= color;
		}
		g.emissive = max( e.rgb, vec3( 0.0 ) );
	}
	g.normal = EncodeNormal( n );
	return g;
}

// motion of a pixel's surface point: where it was on screen last frame (object and camera motion)
// Code Modification - Vulkan Renderer Stage 5: also returns the point's clip w (view distance)
vec2 MotionVector( uint id, ivec2 pixel, out float viewDepth ) {
// End of Code Modification - Vulkan Renderer Stage 5
	Cluster cluster = clusters[id >> VIS_TRI_BITS];
	Instance inst = instances[cluster.instance];
	Geometry geo = geometries[inst.geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uvec3 vi = TriangleVertexes( cluster, geo, id & ( ( 1u << VIS_TRI_BITS ) - 1u ) );
	vec3 p0 = LoadVertex( dynamicPool, vi.x ).position;
	vec3 p1 = LoadVertex( dynamicPool, vi.y ).position;
	vec3 p2 = LoadVertex( dynamicPool, vi.z ).position;
	vec4 c0 = view.viewProj * vec4( TransformPoint( inst.model, p0 ), 1.0 );
	vec4 c1 = view.viewProj * vec4( TransformPoint( inst.model, p1 ), 1.0 );
	vec4 c2 = view.viewProj * vec4( TransformPoint( inst.model, p2 ), 1.0 );
	vec2 ndc = PixelToNdc( pixel );
	Barycentrics b = ComputeBarycentrics( c0, c1, c2, ndc, vec2( 2.0 * view.renderSize.z, -2.0 * view.renderSize.w ) );
	vec3 object = p0 * b.lambda.x + p1 * b.lambda.y + p2 * b.lambda.z;
	viewDepth = dot( b.lambda, vec3( c0.w, c1.w, c2.w ) );	// Code Modification - Vulkan Renderer Stage 5: w is affine
	vec4 prev = view.prevViewProj * vec4( TransformPoint( inst.prevModel, object ), 1.0 );
	if ( prev.w <= 1e-4 ) {
		return vec2( 0.0 );
	}
	vec2 prevNdc = prev.xy / prev.w;
	// uv: x right, y down
	return vec2( ndc.x - prevNdc.x, prevNdc.y - ndc.y ) * 0.5;
}

void main() {
	uint group = gl_WorkGroupID.x + gl_WorkGroupID.y * 65535u;
	if ( group >= tileCounts[MATERIAL_TYPE] ) {
		return;		// whole workgroup
	}
	uvec2 tile, rate;
	UnpackTile( tiles[MATERIAL_TYPE * parms.tileCapacity + group], tile, rate );
	if ( parms.vrcs == 0u ) {
		rate = uvec2( 1u );
	}

	// 2x2 quads are consecutive invocations, so a VRCS group's pixels share a wave
	uint i = gl_LocalInvocationIndex;
	uint quad = i >> 2u;
	uvec2 local = uvec2( ( i & 1u ) + ( quad & 3u ) * 2u, ( ( i >> 1u ) & 1u ) + ( quad >> 2u ) * 2u );
	ivec2 pixel = ivec2( tile * TILE_SIZE + local );

	uint id = VIS_EMPTY;
	if ( all( lessThan( pixel, ivec2( view.renderSize.xy ) ) ) ) {
		id = texelFetch( ids, pixel, 0 ).r;
		if ( id != VIS_EMPTY && MaterialType( surfaces[clusters[id >> VIS_TRI_BITS].instance] ) != uint( MATERIAL_TYPE ) ) {
			id = VIS_EMPTY;		// another type's pass writes this pixel
		}
	}
	sharedIds[i] = id;
	barrier();

	// the group's leader is its top left pixel; others shade themselves only where the leader shows
	// another surface (edges) or nothing
	uvec2 leaderLocal = local & ~( rate - 1u );
	uint leaderQuad = ( leaderLocal.x >> 1u ) + ( leaderLocal.y >> 1u ) * 4u;
	uint leader = leaderQuad * 4u + ( leaderLocal.x & 1u ) + ( leaderLocal.y & 1u ) * 2u;
	uint leaderId = sharedIds[leader];
	bool shade = id != VIS_EMPTY;
	if ( shade && leader != i && leaderId != VIS_EMPTY ) {
		shade = clusters[leaderId >> VIS_TRI_BITS].instance != clusters[id >> VIS_TRI_BITS].instance;
	}

	GBufferTexel g;
	if ( shade ) {
		g = EvaluateMaterial( id, pixel, leader == i ? vec2( rate ) : vec2( 1.0 ) );
		sharedAlbedo[i] = g.albedo;
		sharedSpecular[i] = g.specular;
		sharedNormalParams[i] = vec4( g.normal, g.params );
		sharedEmissive[i] = g.emissive;
	}
	barrier();
	if ( id == VIS_EMPTY ) {
		return;
	}
	if ( !shade ) {
		g.albedo = sharedAlbedo[leader];
		g.specular = sharedSpecular[leader];
		g.normal = sharedNormalParams[leader].xy;
		g.params = sharedNormalParams[leader].zw;
		g.emissive = sharedEmissive[leader];
	}
	imageStore( gAlbedo, pixel, g.albedo );
	imageStore( gNormal, pixel, vec4( g.normal, 0.0, 0.0 ) );
	imageStore( gSpecular, pixel, g.specular );
	imageStore( gParams, pixel, vec4( g.params, 0.0, 0.0 ) );
	imageStore( gEmissive, pixel, vec4( g.emissive, 0.0 ) );
	// Code Modification - Vulkan Renderer Stage 5: per pixel view distance next to the motion vector
	float viewDepth;
	imageStore( gMotion, pixel, vec4( MotionVector( id, pixel, viewDepth ), 0.0, 0.0 ) );
	imageStore( gViewDepth, pixel, vec4( viewDepth, 0.0, 0.0, 0.0 ) );
	// End of Code Modification - Vulkan Renderer Stage 5
}
// End of Code Modification - Vulkan Renderer Stage 4
