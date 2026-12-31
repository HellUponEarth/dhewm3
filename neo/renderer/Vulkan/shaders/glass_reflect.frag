// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// the mirror image in a pane of glass, one ray per pixel, in place of the static
// cube map of the original material stage. The ray's closest hit is shaded by the first source that has it:
//   1. the point is on screen: the lit image
//   2. its texture times the light that arrives there, from entries of the world radiance cache that belong to the
//      glass rays (a surface sample per cell of about 25 cm, smoothed between the cells), so the mirror image shows
//      full texture detail
//   3. until that cell has been lit (a frame or two): its texture times the irradiance volumes
// A ray that hits nothing reads the reflection probes. The Fresnel term makes a pane seen at a grazing angle a mirror and
// leaves the view through it alone from the front. Windows also get glass_window.glsl.
// GLASS_SURFACE: the same for any see-through surface that lamps light (plastic, tinted panes, tanks). Its diffuse texture
// gets the bounce light of the irradiance volumes, which the forward pass of its lamps has no part of, and its specular map
// scales the mirror image.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_KHR_shader_subgroup_quad : require
#include "lighting_common.glsl"
#define GI_SAMPLE_VOLUMES
layout( set = 0, binding = 19 ) uniform texture2D probeIrradiance;
layout( set = 0, binding = 20 ) uniform texture2D probeVisibility;
layout( std430, set = 0, binding = 22 ) readonly buffer ProbeStates { ivec4 probeStates[]; };

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

#include "gi_common.glsl"
#include "rt_shadow.glsl"
#include "gi_trace.glsl"
#include "reflect_common.glsl"
#include "glass_common.glsl"

layout( set = 0, binding = 1 ) uniform texture2D viewDepth;
layout( set = 0, binding = 24 ) uniform texture2D litImage;
layout( set = 0, binding = 25 ) uniform texture2D behindGlass;
layout( set = 0, binding = 26 ) uniform textureCubeArray probeCubes;
layout( std430, set = 0, binding = 27 ) readonly buffer ProbeInfos { ProbeInfo probeInfos[]; };

const uint TRILINEAR_CLAMP = 22u;	// VKR_FILTER_TRILINEAR * 9 + VKR_WRAP_CLAMP * 3 + VKR_WRAP_CLAMP
#include "reflect_probes.glsl"

// the shader writes to the radiance cache: hidden pixels must not get there
layout( early_fragment_tests ) in;

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec2 inTexCoord;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inTangent;
layout( location = 4 ) in vec3 inBinormal;
layout( location = 5 ) in vec4 inColor;
layout( location = 6 ) in vec3 inLocal;
layout( location = 7 ) in vec3 inLocalNormal;

layout( location = 0 ) out vec4 outColor;

const uint GLASS_CACHE_SALT	= 0x5bd1e995u;	// keeps the glass entries apart from the GI's in the shared table
const float MAX_RADIANCE	= 8.0;

struct GlassHit {
	vec3	position;
	vec3	normal;		// geometric, facing the ray
	vec3	albedo;
	vec3	emissive;
	float	t;
};

/*
====================
TraceGlass

	The closest hit with its textures at the level that the pixel's cone covers
====================
*/
bool TraceGlass( vec3 origin, vec3 dir, float tMax, float viewDistance, out GlassHit hit ) {
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, gl_RayFlagsNoneEXT, RT_MASK_GLASS, origin, 0.0, dir, tMax );
	while ( rayQueryProceedEXT( q ) ) {
		if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
			rayQueryConfirmIntersectionEXT( q );
		}
	}
	if ( rayQueryGetIntersectionTypeEXT( q, true ) == gl_RayQueryCommittedIntersectionNoneEXT ) {
		return false;
	}
	uint instanceIndex = rayQueryGetIntersectionInstanceCustomIndexEXT( q, true );
	uint prim = uint( rayQueryGetIntersectionPrimitiveIndexEXT( q, true ) );
	vec2 bary = rayQueryGetIntersectionBarycentricsEXT( q, true );
	hit.t = rayQueryGetIntersectionTEXT( q, true );
	hit.position = origin + dir * hit.t;

	Geometry geo = geometries[instances[instanceIndex].geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uint first = geo.firstIndex + prim * 3u;
	uvec3 vi;
	for ( uint c = 0u; c < 3u; c++ ) {
		vi[c] = ( dynamicPool ? dynamicIndexes[first + c] : staticIndexes[first + c] ) + geo.firstVertex;
	}
	vec3 p0 = TransformPoint( instances[instanceIndex].model, SceneVertexPosition( dynamicPool, vi.x ) );
	vec3 p1 = TransformPoint( instances[instanceIndex].model, SceneVertexPosition( dynamicPool, vi.y ) );
	vec3 p2 = TransformPoint( instances[instanceIndex].model, SceneVertexPosition( dynamicPool, vi.z ) );
	vec3 n = cross( p2 - p0, p1 - p0 );
	float worldArea = length( n );
	n = worldArea > 1e-12 ? n / worldArea : -dir;
	hit.normal = dot( n, dir ) < 0.0 ? n : -n;

	vec2 st0 = SceneVertexST( dynamicPool, vi.x );
	vec2 st1 = SceneVertexST( dynamicPool, vi.y );
	vec2 st2 = SceneVertexST( dynamicPool, vi.z );
	vec2 st = st0 * ( 1.0 - bary.x - bary.y ) + st1 * bary.x + st2 * bary.y;
	// ray cone (Akenine-Moller et al. 2019): the pixel's footprint on the hit surface in units of its texture
	vec2 e1 = st1 - st0, e2 = st2 - st0;
	float density = abs( e1.x * e2.y - e1.y * e2.x ) / max( worldArea, 1e-6 );		// texture area per world area
	float cone = glass.params.w * ( viewDistance + hit.t ) / sqrt( max( abs( dot( n, dir ) ), 0.05 ) );
	float footprint = 0.5 * log2( max( density, 1e-12 ) ) + log2( max( cone, 1e-6 ) );

	// read in place: no local copy of the whole record for a few of its fields
	uint flags = surfaces[instanceIndex].flags;
	hit.albedo = vec3( 0.0 );
	hit.emissive = vec3( 0.0 );
	if ( ( flags & SURFACE_LIT ) != 0u ) {
		// metal keeps its color here: it shows its surroundings in it, for which the arriving light stands in
		uint code = surfaces[instanceIndex].diffuseTexture;
		vec2 size = vec2( textureSize( textures2D[nonuniformEXT( code & 0xffffffu )], 0 ) );
		float lod = max( footprint + 0.5 * log2( size.x * size.y ), 0.0 );
		vec4 rows[2] = { surfaces[instanceIndex].diffuseMatrix[0], surfaces[instanceIndex].diffuseMatrix[1] };
		hit.albedo = ToLinear( SampleLod( code, TransformST( rows, st ), lod ).rgb * surfaces[instanceIndex].diffuseColor.rgb );
	}
	if ( ( flags & SURFACE_EMISSIVE ) != 0u ) {
		uint code = surfaces[instanceIndex].emissiveTexture;
		vec2 size = vec2( textureSize( textures2D[nonuniformEXT( code & 0xffffffu )], 0 ) );
		float lod = max( footprint + 0.5 * log2( size.x * size.y ), 0.0 );
		vec4 rows[2] = { surfaces[instanceIndex].emissiveMatrix[0], surfaces[instanceIndex].emissiveMatrix[1] };
		hit.emissive = ToLinear( SampleLod( code, TransformST( rows, st ), lod ).rgb * surfaces[instanceIndex].emissiveColor.rgb );
	}
	return true;
}

/*
====================
ScreenRadiance

	This frame's lit image at a world position; coverage falls to 0 at the edges of the screen and is 0 where something else
	is in front
====================
*/
vec3 ScreenRadiance( vec3 p, out float coverage ) {
	coverage = 0.0;
	vec4 clip = lc.viewProj * vec4( p, 1.0 );
	if ( clip.w <= 1.0 ) {
		return vec3( 0.0 );
	}
	vec2 ndc = clip.xy / clip.w;
	float edge = max( abs( ndc.x ), abs( ndc.y ) );
	if ( edge >= 1.0 ) {
		return vec3( 0.0 );
	}
	ivec2 size = ivec2( lc.renderSize.xy );
	ivec2 px = clamp( ivec2( floor( vec2( ( ndc.x + 1.0 ) * 0.5, ( 1.0 - ndc.y ) * 0.5 ) * lc.renderSize.xy ) ), ivec2( 0 ), size - 1 );
	if ( abs( texelFetch( viewDepth, px, 0 ).r - clip.w ) > 0.5 + clip.w * 0.01 ) {
		return vec3( 0.0 );
	}
	coverage = 1.0 - smoothstep( 0.85, 1.0, edge );
	return texelFetch( litImage, px, 0 ).rgb;
}

/*
	light arriving at a hit, from cache entries with a white surface
*/

/*
====================
GlassCacheRead

	The light in a cell that some glass ray has asked for; false when there is none yet
====================
*/
bool GlassCacheRead( uint key, uint bucket, out vec3 light ) {
	light = vec3( 0.0 );
	for ( uint i = 0u; i < GI_CACHE_BUCKET; i++ ) {
		if ( cacheKeys[bucket + i] == key ) {
			if ( cacheEntries[bucket + i].lastShaded == GI_NEVER ) {
				return false;
			}
			light = cacheEntries[bucket + i].radiance.rgb;
			return true;
		}
	}
	return false;
}

/*
====================
ArrivingLight
====================
*/
vec3 ArrivingLight( vec3 p, vec3 n, vec3 toEye ) {
	// the cells of CacheCell()
	float level = clamp( floor( log2( max( length( p - lc.viewOrigin.xyz ) / gc.cacheParams2.y, 1.0 ) ) ), 0.0, 7.0 );
	float size = gc.cacheParams2.x * exp2( level );
	vec3 a = abs( n );
	int axis = a.x >= a.y && a.x >= a.z ? 0 : ( a.y >= a.z ? 1 : 2 );
	uint face = uint( axis ) * 2u + ( n[axis] < 0.0 ? 1u : 0u );
	// lifted off the surface: Doom 3's walls lie on the borders of these cells and would flicker between two of them
	ivec3 q = ivec3( floor( ( p + n * ( 0.25 * size ) ) / size ) );
	uint key, bucket;
	CacheKey( q, ( uint( level ) * 6u + face ) ^ GLASS_CACHE_SALT, key, bucket );
	if ( !gl_HelperInvocation ) {	// a helper can't write, and reads nonsense back
		CacheFindOrInsertKey( key, bucket, size, p, n, vec3( 1.0 ), vec3( 0.0 ), 1u );
	}

	// bilinear between the cells along the surface; a neighbor that no ray has hit has nothing to say
	int u = ( axis + 1 ) % 3, v = ( axis + 2 ) % 3;
	vec2 g = vec2( p[u], p[v] ) / size - 0.5;
	ivec2 base = ivec2( floor( g ) );
	vec2 f = g - vec2( base );
	vec3 sum = vec3( 0.0 );
	float weightSum = 0.0;
	for ( int i = 0; i < 4; i++ ) {
		ivec2 o = ivec2( i & 1, i >> 1 );
		float weight = ( o.x == 1 ? f.x : 1.0 - f.x ) * ( o.y == 1 ? f.y : 1.0 - f.y );
		ivec3 c = q;
		c[u] = base.x + o.x;
		c[v] = base.y + o.y;
		CacheKey( c, ( uint( level ) * 6u + face ) ^ GLASS_CACHE_SALT, key, bucket );
		vec3 light;
		if ( GlassCacheRead( key, bucket, light ) ) {
			sum += light * weight;
			weightSum += weight;
		}
	}
	if ( weightSum > 0.02 ) {
		return sum / weightSum;
	}
	return ( glass.options.y & GLASS_VOLUMES ) != 0u ? SampleIrradianceVolumes( p, n, toEye ) : vec3( 0.0 );
}

/*
====================
QuadLane

	With GLASS_SHARED the four pixels of a 2x2 block split the rays between them and
	tell each other what they found, so a pane needs a quarter of the rays. Dirt, refraction and the picture behind the
	glass stay at full resolution. Helper pixels at the pane's border trace their share too, or a block would miss it.
	Quad operations only work where all four pixels go: these calls belong to the top level of the functions, and nothing
	may return early before the last of them.
====================
*/
uint QuadLane() {
	uvec2 p = uvec2( gl_FragCoord.xy );
	return ( p.x & 1u ) | ( ( p.y & 1u ) << 1u );
}

/*
====================
QuadSum
====================
*/
vec4 QuadSum( vec4 v ) {
	v += subgroupQuadSwapHorizontal( v );
	return v + subgroupQuadSwapVertical( v );
}

#include "glass_window.glsl"

/*
====================
MirrorImage

	What the pane mirrors in one direction
====================
*/
vec3 MirrorImage( vec3 pane, vec3 n, vec3 toEye, float viewDistance ) {
	vec3 dir = reflect( -toEye, n );
	// a bent normal must not send the ray through the pane
	float away = dot( dir, pane );
	if ( away < 0.01 ) {
		dir = normalize( dir + pane * ( 0.01 - away ) );
	}
	vec3 origin = inPosition + pane * ( lc.shadow.x + lc.shadow.y * viewDistance );

	vec3 radiance = vec3( 0.0 );
	GlassHit hit;
	if ( TraceGlass( origin, dir, glass.params.z, viewDistance, hit ) ) {
		float coverage = 0.0;
		vec3 screen = vec3( 0.0 );
		if ( ( glass.options.y & GLASS_SCREEN ) != 0u ) {
			screen = ScreenRadiance( hit.position, coverage );
		}
		if ( coverage < 1.0 ) {
			radiance = hit.emissive;
			if ( max( hit.albedo.r, max( hit.albedo.g, hit.albedo.b ) ) > 0.0 ) {
				radiance += hit.albedo * ArrivingLight( hit.position, hit.normal, -dir );
			}
		}
		radiance = mix( radiance, screen, coverage );
	} else if ( ( glass.options.y & GLASS_PROBES ) == 0u || !SampleProbes( inPosition, pane, toEye, dir, 0.0, radiance ) ) {
		radiance = ( glass.options.y & GLASS_VOLUMES ) != 0u ? SampleIrradianceVolumes( inPosition, dir, toEye ) : vec3( 0.0 );
	}
	// the pane is added to the finished picture, in display values
	// Seen straight on, a pane shows 15% of the room, and of a dim room nobody would see that. So a dim mirror image gets
	// brighter, a bright one stays as it is. Not for blood: on its dark red this looks like a grey film.
	vec3 image = min( ToDisplay( radiance ), vec3( MAX_RADIANCE ) );
	float peak = max( image.r, max( image.g, image.b ) );
	return image * mix( 1.0, clamp( pow( max( peak, 1e-4 ), -0.6 ), 1.0, 9.0 ), glass.shine.z );
}

/*
====================
SurfaceTexture
====================
*/
vec3 SurfaceTexture( uint code, vec4 rows[2] ) {
	vec2 st = vec2( dot( rows[0].xy, inTexCoord ) + rows[0].w, dot( rows[1].xy, inTexCoord ) + rows[1].w );
	return texture( sampler2D( textures2D[nonuniformEXT( code & 0xffffffu )], samplers[nonuniformEXT( min( code >> 24u, uint( NUM_SAMPLERS - 1 ) ) )] ), st ).rgb;
}

/*
====================
SurfaceBounce

	The bounce light on the diffuse texture of a lit see-through surface, in display values like the light of its lamps
	(forward_interaction.frag), and scaled like the bounce light of the solid surfaces (lighting.comp)
====================
*/
vec3 SurfaceBounce( vec3 n, vec3 toEye ) {
	if ( ( glass.surface.z & SURFACE_HAS_DIFFUSE ) == 0u || ( glass.options.y & GLASS_VOLUMES ) == 0u ) {
		return vec3( 0.0 );
	}
	vec4 rows[2] = { glass.diffuseMatrix[0], glass.diffuseMatrix[1] };
	vec3 albedo = max( SurfaceTexture( glass.surface.x, rows ) * glass.diffuseColor.rgb * inColor.rgb, vec3( 0.0 ) );
	if ( max( albedo.r, max( albedo.g, albedo.b ) ) < 1.0 / 512.0 ) {
		return vec3( 0.0 );
	}
	vec3 bounce = ToLinear( albedo ) * SampleIrradianceVolumes( inPosition, n, toEye ) * ToLinear( lc.ssdo.w );
	return Broken( bounce ) ? vec3( 0.0 ) : min( ToDisplay( bounce ), vec3( MAX_RADIANCE ) );
}

/*
====================
SurfaceGloss

	How much of its mirror image a lit see-through surface shows: what its specular map says
====================
*/
vec3 SurfaceGloss() {
	if ( ( glass.surface.z & SURFACE_HAS_SPECULAR ) == 0u ) {
		return vec3( 0.0 );
	}
	vec4 rows[2] = { glass.specularMatrix[0], glass.specularMatrix[1] };
	return clamp( SurfaceTexture( glass.surface.y, rows ) * glass.specularColor.rgb * inColor.rgb, vec3( 0.0 ), vec3( 1.0 ) );
}

/*
====================
PaneShine

	The mirror image as it goes onto the picture. A window brings what is behind it along; for other panes the lit image has
	it, without the smoke and glass in between.
====================
*/
vec3 PaneShine( vec3 through, vec3 mirrored ) {
	vec3 surface = through;
	if ( ( glass.options.y & GLASS_WINDOW ) == 0u ) {
		ivec2 here = clamp( ivec2( gl_FragCoord.xy - glass.sceneOffset.xy ), ivec2( 0 ), ivec2( lc.renderSize.xy ) - 1 );
		surface = ToDisplay( texelFetch( litImage, here, 0 ).rgb );
	}
	return KeepShine( surface, mirrored, glass.shine );
}

void main() {
	vec3 toEye = lc.viewOrigin.xyz - inPosition;
	float viewDistance = length( toEye );
	toEye /= max( viewDistance, 1e-4 );

	vec3 pane = normalize( inNormal );
	vec3 n = pane;
	if ( ( glass.options.y & GLASS_BUMP ) != 0u ) {
		vec2 st = vec2( dot( glass.bumpMatrix[0].xy, inTexCoord ) + glass.bumpMatrix[0].w, dot( glass.bumpMatrix[1].xy, inTexCoord ) + glass.bumpMatrix[1].w );
		uint code = glass.options.x;
		vec4 texel = texture( sampler2D( textures2D[nonuniformEXT( code & 0xffffffu )], samplers[nonuniformEXT( min( code >> 24u, uint( NUM_SAMPLERS - 1 ) ) )] ), st );
		vec3 local = vec3( texel.a, texel.g, texel.b ) * 2.0 - 1.0;		// Doom 3 normal maps keep x in alpha
		vec3 bent = inTangent * local.x + inBinormal * local.y + inNormal * local.z;
		if ( dot( bent, bent ) > 1e-6 ) {
			n = normalize( bent );
		}
	}
	// two sided panes are seen from behind too
	if ( dot( pane, toEye ) < 0.0 ) {
		pane = -pane;
		n = -n;
	}
	float nv = clamp( dot( n, toEye ), 0.0, 1.0 );
	float grazing = 1.0 - nv;
	float reflectivity = mix( glass.params.x, 1.0, grazing * grazing * grazing * grazing * grazing ) * glass.params.y;
	vec3 tint = max( inColor.rgb, vec3( 0.0 ) ) * reflectivity;
	vec3 through = vec3( 0.0 );
	float alpha = inColor.a;
	bool share = ( glass.options.y & GLASS_SHARED ) != 0u;
	// the same for all pixels of a draw, so the quad operations below still see whole blocks
	if ( ( glass.options.y & GLASS_SURFACE ) != 0u ) {
		through = SurfaceBounce( n, toEye );
		tint = SurfaceGloss() * reflectivity;
		alpha = 0.0;	// added to the picture, whose alpha stays
	} else if ( ( glass.options.y & GLASS_WINDOW ) != 0u ) {
		if ( gl_HelperInvocation && !share ) {
			outColor = vec4( 0.0 );
			return;
		}
		float gloss;
		through = WindowBody( pane, n, toEye, viewDistance, nv, share, gloss );
		tint *= gloss;
	}
	outColor = vec4( through, alpha );
	bool dim = max( tint.r, max( tint.g, tint.b ) ) < 1.0 / 512.0;
	// another pixel of the block mirrors each frame, the temporal filter evens
	// out what is left of the blocks
	if ( share ) {
		vec4 mirrored = vec4( 0.0 );
		// a helper pixel cannot store in the radiance cache, what it gets back is garbage: black dashes along every edge
		if ( QuadLane() == ( glass.options.w & 3u ) && !gl_HelperInvocation ) {
			mirrored = vec4( MirrorImage( pane, n, toEye, viewDistance ), 1.0 );
		}
		mirrored = QuadSum( mirrored );
		if ( gl_HelperInvocation || dim ) {
			return;
		}
		if ( mirrored.w == 0.0 ) {
			mirrored = vec4( MirrorImage( pane, n, toEye, viewDistance ), 1.0 );
		}
		outColor.rgb = through + PaneShine( through, mirrored.rgb / mirrored.w * tint );
		return;
	}
	if ( gl_HelperInvocation || dim ) {
		return;
	}
	outColor.rgb = through + PaneShine( through, MirrorImage( pane, n, toEye, viewDistance ) * tint );
}
