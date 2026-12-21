// Code Modification - Vulkan Renderer Stage 4: compute material evaluation (deferred texturing). Each
// workgroup shades one 8x8 tile from its material type's list. A pixel's triangle comes from the
// visibility buffer; position, texture coordinates, tangent frame and vertex color are interpolated with
// perspective correct barycentrics, whose screen space derivatives give the texture gradients (compute
// has no hardware derivatives). The material is evaluated once per pixel, or once per VRCS group, and
// written to the G-buffer, with the motion vector of every pixel. Included by material_lit.comp and
// material_unlit.comp with MATERIAL_TYPE set.
// Code Modification - Texture Streaming: these passes write the MIP feedback (material_common.glsl)
#define STREAM_FEEDBACK
// End of Code Modification - Texture Streaming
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
	// Code Modification - Vulkan Renderer Stage 12: blend layers
	uint	blendVolume;		// 1: the paint volume is bound
	uint	blendDebug;			// 1: tint the painted weights (r_showBlendLayers 2)
	vec4	volumeScale;		// world -> paint volume texture coordinates
	vec4	volumeBias;
	// virtual texturing (vk_vt.cpp)
	vec4	vtCache;			// padded / size, border / size, page / size, trilinear
	uvec4	vtLayers;			// texture codes of the diffuse, normal, specular, ORM cache layers
	uint	vtFeedbackWidth;
	uint	vtFeedbackScale;
	float	vtLodBias;
	uint	vtFlags;			// 1 = write the page requests, 2 = tint by level (vt_showLevels)
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming: 1 = write the MIP feedback; bits 8-10 / 11-13: the pixel x / y
	// (mod 8) that samples this frame
	uint	streamFlags;
	// End of Code Modification - Texture Streaming
} parms;

// Code Modification - Vulkan Renderer Stage 12: blend layers, the math of the OpenGL blend layer program
// (tr_blendlayers.cpp). RGBA8 weights of layer 1-3 and wetness, sampled with linear filtering.
layout( set = 0, binding = 15 ) uniform texture3D paintVolume;
const uint SAMPLER_LINEAR_CLAMP = 13u;	// VKR_FILTER_LINEAR * 9 + VKR_WRAP_CLAMP * 3 + VKR_WRAP_CLAMP

float BlendHeight( vec3 c ) {
	return dot( c, vec3( 0.299, 0.587, 0.114 ) );
}

// painted weight -> coverage: the layer's bright (high) texels appear first and the edge gets sharper with
// the contrast; weight 0 is always 0 and weight 1 always 1
float BlendCoverage( float w, float hLayer, float hBase, float contrast ) {
	float h = clamp( hLayer - hBase + 0.5, 0.0, 1.0 );
	return smoothstep( 0.0, 1.0, w * ( 1.0 + contrast ) - ( 1.0 - h ) * contrast );
}

void BlendLayer( Surface surf, uint layer, vec2 st, vec2 stdx, vec2 stdy, float w,
		inout vec3 n, inout vec4 diffuse, inout vec4 specular ) {
	float scale = surf.layerScale[layer];
	vec2 uv = st * scale, dx = stdx * scale, dy = stdy * scale;
	vec4 d = SampleTexture( surf.layerTextures[layer * 3u + 1u], uv, dx, dy );
	float a = BlendCoverage( w, BlendHeight( d.rgb ), BlendHeight( diffuse.rgb ), surf.blendContrast );
	n = mix( n, DecodeNormalMap( SampleTexture( surf.layerTextures[layer * 3u], uv, dx, dy ) ), a );
	diffuse = mix( diffuse, d, a );
	specular = mix( specular, SampleTexture( surf.layerTextures[layer * 3u + 2u], uv, dx, dy ), a );
}

// the layers and wetness painted at a world position; returns the weights for the debug tint
vec4 ApplyBlendLayers( Surface surf, vec3 world, vec2 st, vec2 stdx, vec2 stdy,
		inout vec3 n, inout vec4 diffuse, inout vec4 specular ) {
	vec3 v = world * parms.volumeScale.xyz + parms.volumeBias.xyz;
	// outside the painted volume everything is the base layer
	if ( parms.blendVolume == 0u || any( lessThan( v, vec3( 0.0 ) ) ) || any( greaterThan( v, vec3( 1.0 ) ) ) ) {
		return vec4( 0.0 );
	}
	vec4 paint = textureLod( sampler3D( paintVolume, samplers[SAMPLER_LINEAR_CLAMP] ), v, 0.0 );
	float numLayers = surf.layerScale.w;
	if ( numLayers > 0.5 && paint.r > 0.003 ) {
		BlendLayer( surf, 0u, st, stdx, stdy, paint.r, n, diffuse, specular );
	}
	if ( numLayers > 1.5 && paint.g > 0.003 ) {
		BlendLayer( surf, 1u, st, stdx, stdy, paint.g, n, diffuse, specular );
	}
	if ( numLayers > 2.5 && paint.b > 0.003 ) {
		BlendLayer( surf, 2u, st, stdx, stdy, paint.b, n, diffuse, specular );
	}
	// wetness: water darkens what it soaks, adds a smooth specular film and hides the small bumps
	if ( paint.a > 0.003 ) {
		float wet = paint.a;
		diffuse.rgb *= 1.0 - 0.45 * wet;
		specular.rgb = mix( specular.rgb, vec3( 0.6 ), 0.85 * wet );
		n = mix( n, vec3( 0.0, 0.0, 1.0 ), 0.75 * wet );
	}
	return paint;
}
// End of Code Modification - Vulkan Renderer Stage 12

shared uint sharedIds[64];
shared vec4 sharedAlbedo[64];
shared vec4 sharedSpecular[64];
shared vec4 sharedNormalParams[64];	// xy octahedral normal, z metalness, w shading model
shared vec3 sharedEmissive[64];
shared vec2 sharedSss[64];	// Code Modification - Vulkan Renderer Stage 12

struct GBufferTexel {
	vec4	albedo;
	vec2	normal;
	vec4	specular;
	vec4	params;		// Code Modification - Vulkan Renderer Stage 12: ba = subsurface scattering strength, width / 4
	vec3	emissive;
};

// Code Modification - Vulkan Renderer Stage 12: subsurface scattering mask (the OpenGL skin mask pass).
// Skin tone test for automatically detected materials: the chroma of the diffuse texel in YCbCr (the
// classic skin color detector range Cb 77..127, Cr 133..173 of 255) with soft edges, so clothes, hair and
// armor that share the texture with the face don't scatter.
// Code Modification - Vulkan Renderer Stage 12: virtual texturing (reads parms.vt*)
#include "vt_sample.glsl"
// End of Code Modification - Vulkan Renderer Stage 12

float SkinTone( vec3 c ) {
	float y = dot( c, vec3( 0.299, 0.587, 0.114 ) );
	float cb = 0.5 + ( c.b - y ) * 0.564;
	float cr = 0.5 + ( c.r - y ) * 0.713;
	return smoothstep( 0.27, 0.31, cb ) * ( 1.0 - smoothstep( 0.49, 0.53, cb ) )
		* smoothstep( 0.50, 0.53, cr ) * ( 1.0 - smoothstep( 0.67, 0.71, cr ) )
		* smoothstep( 0.03, 0.08, y );
}
// End of Code Modification - Vulkan Renderer Stage 12

// pixel center in NDC (clip y up, rows go down)
vec2 PixelToNdc( ivec2 pixel ) {
	return vec2( ( float( pixel.x ) + 0.5 ) * view.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * view.renderSize.w * 2.0 );
}

// Code Modification - SilPOM: where the SilPOM raster pass (visbuffer_silpom.frag) found the height field.
// Its depth is in the visibility buffer's depth target; the pixel's view ray crosses the triangle's plane
// at planeLambda, so the hit is the point of that ray with the stored depth. Mapped into the triangle's
// prism it gives the barycentric weights of the displaced texture coordinates (silpom_common.glsl).
#include "silpom_common.glsl"

layout( set = 0, binding = 14 ) uniform texture2D visDepth;

// lambda: barycentric weights at the hit (texture coordinates, vertex attributes); world: the hit point
void SilPomResolve( Instance inst, Surface surf, Vertex v0, Vertex v1, Vertex v2, vec3 planeLambda, ivec2 pixel,
		out vec3 lambda, out vec3 world ) {
	vec3 w0 = TransformPoint( inst.model, v0.position );
	vec3 w1 = TransformPoint( inst.model, v1.position );
	vec3 w2 = TransformPoint( inst.model, v2.position );
	vec3 eye = view.viewOrigin.xyz;
	vec3 dir = w0 * planeLambda.x + w1 * planeLambda.y + w2 * planeLambda.z - eye;
	// clip z / clip w along eye + s * dir equals the stored depth
	vec4 clipEye = view.viewProj * vec4( eye, 1.0 );
	vec4 clipDir = view.viewProj * vec4( dir, 0.0 );
	float d = texelFetch( visDepth, pixel, 0 ).r;
	float denom = d * clipDir.w - clipDir.z;
	float s = abs( denom ) > 1e-20 ? ( clipEye.z - d * clipEye.w ) / denom : 1.0;
	world = eye + dir * max( s, 0.0 );
	SilPomFrame f = SilPomBuildFrame( w0, w1, w2, TransformST( surf.bumpMatrix, v0.st ), TransformST( surf.bumpMatrix, v1.st ),
		TransformST( surf.bumpMatrix, v2.st ), TransformVector( inst.model, v0.normal + v1.normal + v2.normal ),
		inst.alphaRef, uintBitsToFloat( inst.pad ) );
	lambda = f.valid ? SilPomLambda( SilPomToPrism( f, world ) ) : planeLambda;
	if ( !f.valid ) {
		world = eye + dir;
	}
}
// End of Code Modification - SilPOM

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
	// Code Modification - SilPOM: every attribute at the height field hit instead of the polygon; the texture
	// gradients stay the polygon's (the footprint of the pixel on the surface)
	if ( ( inst.flags & INSTANCE_SILPOM ) != 0u ) {
		vec3 hitWorld;
		SilPomResolve( inst, surf, v0, v1, v2, b.lambda, pixel, b.lambda, hitWorld );
	}
	// End of Code Modification - SilPOM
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
	g.params = vec4( 0.0, float( SHADING_UNLIT ) / 255.0, 0.0, 0.0 );	// Code Modification - Vulkan Renderer Stage 12: vec4
	g.emissive = vec3( 0.0 );

#if MATERIAL_TYPE == 0
	vec4 vertexScale = vec4( 1.0 );
	if ( ( surf.flags & SURFACE_VERTEX_COLOR ) != 0u ) {
		vertexScale = color;
	} else if ( ( surf.flags & SURFACE_INVERSE_VERTEX_COLOR ) != 0u ) {
		vertexScale = 1.0 - color;
	}
	// Code Modification - Vulkan Renderer Stage 12: the vertex color is applied after the blend layers, as
	// the OpenGL blend layer program applies it to the whole result
	vec4 diffuse = SampleTexture( surf.diffuseTexture, TransformST( surf.diffuseMatrix, st ),
		TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ) * surf.diffuseColor;
	vec4 specular = SampleTexture( surf.specularTexture, TransformST( surf.specularMatrix, st ),
		TransformGradient( surf.specularMatrix, stdx ), TransformGradient( surf.specularMatrix, stdy ) ) * surf.specularColor;
	vec3 local = DecodeNormalMap( SampleTexture( surf.bumpTexture, TransformST( surf.bumpMatrix, st ),
		TransformGradient( surf.bumpMatrix, stdx ), TransformGradient( surf.bumpMatrix, stdy ) ) );
	// Code Modification - Vulkan Renderer Stage 12: virtual texture layers replace the stage images
	vec4 vtOrm = vec4( 1.0 );
	bool haveVtOrm = false;
	if ( ( surf.flags & SURFACE_VT ) != 0u ) {
		ApplyVirtualTexture( surf.vtBase, surf.vtInfo, surf.diffuseColor, surf.specularColor, pixel, TransformST( surf.diffuseMatrix, st ), TransformGradient( surf.diffuseMatrix, stdx ),
			TransformGradient( surf.diffuseMatrix, stdy ), diffuse, specular, local, vtOrm, haveVtOrm );
	}
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Vulkan Renderer Stage 12: the scattering mask from the base diffuse texel
	vec2 sss = vec2( 0.0 );
	if ( ( surf.flags & SURFACE_SSS ) != 0u ) {
		vec2 parms = unpackUnorm2x16( surf.sssParms );
		float s = parms.x * SampleTexture( surf.sssTexture, TransformST( surf.diffuseMatrix, st ),
			TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ).r;
		if ( ( surf.flags & SURFACE_SSS_TONE ) != 0u ) {
			s *= SkinTone( diffuse.rgb );
		}
		sss = vec2( s, parms.y );
	}
	// End of Code Modification - Vulkan Renderer Stage 12
	vec4 paint = vec4( 0.0 );
	if ( ( surf.flags & SURFACE_BLEND ) != 0u ) {
		vec3 object = v0.position * b.lambda.x + v1.position * b.lambda.y + v2.position * b.lambda.z;
		paint = ApplyBlendLayers( surf, TransformPoint( inst.model, object ), st, stdx, stdy, local, diffuse, specular );
	}
	diffuse *= vertexScale;
	specular *= vertexScale;
	// End of Code Modification - Vulkan Renderer Stage 12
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
		orm = haveVtOrm ? vtOrm : orm;	// Code Modification - Vulkan Renderer Stage 12: the virtual texture's ORM layer
		occlusion = orm.r;
		roughness = surf.roughness >= 0.0 ? surf.roughness : orm.g;
		metalness = surf.metalness >= 0.0 ? surf.metalness : orm.b;
		model = SHADING_PBR;
	}
	g.albedo = vec4( clamp( diffuse.rgb, 0.0, 1.0 ), occlusion );
	g.specular = vec4( clamp( specular.rgb, 0.0, 1.0 ), roughness );
	g.params = vec4( metalness, float( model ) / 255.0, sss );	// Code Modification - Vulkan Renderer Stage 12: + scattering mask
	// Code Modification - Vulkan Renderer Stage 12: r_showBlendLayers 2 tints the painted weights
	if ( parms.blendDebug != 0u ) {
		g.emissive += 0.3 * vec3( paint.r, paint.g + 0.5 * paint.a, paint.b + paint.a );
	}
	// End of Code Modification - Vulkan Renderer Stage 12
#endif

	if ( ( surf.flags & SURFACE_EMISSIVE ) != 0u ) {
		vec4 e = SampleTexture( surf.emissiveTexture, TransformST( surf.emissiveMatrix, st ),
			TransformGradient( surf.emissiveMatrix, stdx ), TransformGradient( surf.emissiveMatrix, stdy ) ) * surf.emissiveColor;
		if ( ( surf.flags & SURFACE_EMISSIVE_VERTEX_COLOR ) != 0u ) {
			e *= color;
		}
		g.emissive += max( e.rgb, vec3( 0.0 ) );	// Code Modification - Vulkan Renderer Stage 12: keeps the blend debug tint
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
	// Code Modification - SilPOM: the hit point's distance and motion. The hit moves with the polygon point
	// under it (its offset along the face normal is kept as it is: rotations of SilPOM movers are small).
	if ( ( inst.flags & INSTANCE_SILPOM ) != 0u ) {
		vec3 lambda, hitWorld;
		SilPomResolve( inst, surfaces[cluster.instance], LoadVertex( dynamicPool, vi.x ), LoadVertex( dynamicPool, vi.y ),
			LoadVertex( dynamicPool, vi.z ), b.lambda, pixel, lambda, hitWorld );
		vec3 base = p0 * lambda.x + p1 * lambda.y + p2 * lambda.z;
		vec3 offset = hitWorld - TransformPoint( inst.model, base );
		viewDepth = ( view.viewProj * vec4( hitWorld, 1.0 ) ).w;
		vec4 prevHit = view.prevViewProj * vec4( TransformPoint( inst.prevModel, base ) + offset, 1.0 );
		if ( prevHit.w <= 1e-4 ) {
			return vec2( 0.0 );
		}
		vec2 prevHitNdc = prevHit.xy / prevHit.w;
		return vec2( ndc.x - prevHitNdc.x, prevHitNdc.y - ndc.y ) * 0.5;
	}
	// End of Code Modification - SilPOM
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
		// Code Modification - Texture Streaming: one pixel of each 8x8 block reports its texture sizes
		streamSample = ( parms.streamFlags & 1u ) != 0u && ( uint( pixel.x ) & 7u ) == ( ( parms.streamFlags >> 8u ) & 7u )
			&& ( uint( pixel.y ) & 7u ) == ( ( parms.streamFlags >> 11u ) & 7u );
		// End of Code Modification - Texture Streaming
		g = EvaluateMaterial( id, pixel, leader == i ? vec2( rate ) : vec2( 1.0 ) );
		sharedAlbedo[i] = g.albedo;
		sharedSpecular[i] = g.specular;
		sharedNormalParams[i] = vec4( g.normal, g.params.xy );
		sharedSss[i] = g.params.zw;	// Code Modification - Vulkan Renderer Stage 12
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
		g.params = vec4( sharedNormalParams[leader].zw, sharedSss[leader] );	// Code Modification - Vulkan Renderer Stage 12
		g.emissive = sharedEmissive[leader];
	}
	imageStore( gAlbedo, pixel, g.albedo );
	imageStore( gNormal, pixel, vec4( g.normal, 0.0, 0.0 ) );
	imageStore( gSpecular, pixel, g.specular );
	imageStore( gParams, pixel, g.params );	// Code Modification - Vulkan Renderer Stage 12: ba = scattering mask
	imageStore( gEmissive, pixel, vec4( g.emissive, 0.0 ) );
	// Code Modification - Vulkan Renderer Stage 5: per pixel view distance next to the motion vector
	float viewDepth;
	imageStore( gMotion, pixel, vec4( MotionVector( id, pixel, viewDepth ), 0.0, 0.0 ) );
	imageStore( gViewDepth, pixel, vec4( viewDepth, 0.0, 0.0, 0.0 ) );
	// End of Code Modification - Vulkan Renderer Stage 5
}
// End of Code Modification - Vulkan Renderer Stage 4
