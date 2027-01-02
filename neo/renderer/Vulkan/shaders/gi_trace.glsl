// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// rays into the scene for GI (probe rays, the per pixel final
// gather): the closest hit (alpha tested casters run their alpha test), the hit surface's position,
// normal, albedo and emissive from the scene buffers and its surface record, and the world radiance
// cache's find / insert / request. Needs gi_common.glsl and rt_shadow.glsl first.

layout( std430, set = 0, binding = 9 ) readonly buffer Surfaces { Surface surfaces[]; };

layout( std430, set = 0, binding = 385 ) buffer CacheKeys { uint cacheKeys[]; };
layout( std430, set = 0, binding = 386 ) buffer CacheEntries { CacheEntry cacheEntries[]; };
layout( std430, set = 0, binding = 387 ) buffer CacheRequests { uint cacheRequests[]; };
layout( std430, set = 0, binding = 388 ) buffer CacheCounter { uint cacheCounter[]; };

const uint RT_MASK_GI			= 3u;		// shadow casters outside the view and the view's surfaces
const float GI_ALBEDO_LOD		= 4.0;		// texture level for hit albedo: close to the average, cheap

// set by a shader before TraceScene for sharper hits (reflections): the ray's width per unit of
// length picks the texture level then, instead of the averaging GI_ALBEDO_LOD. And casters outside the view.
float giRayCone					= -1.0;
uint giMoreMask					= 0u;

// the last hit was the sky, which is no glowing material (GIF_NO_GLOW_LIGHT)
bool giHitSky					= false;

// the last hit glows and is a light of its own (GIF_GLOW_LIGHTS)
bool giHitGlow					= false;

struct SceneHit {
	vec3	position;
	vec3	normal;		// geometric, facing the ray
	vec3	albedo;		// linear, as the emissive
	vec3	emissive;
	float	t;
	float	mirror;		// a screen lights the room more than its reflection shows
	bool	backFace;	// the ray hit a one sided surface from behind
};

// what SceneHitTextures() needs of a hit to look up its color afterwards
struct SceneHitSource {
	uvec3	vertices;
	vec2	bary;
	uint	instance;
	float	area;			// twice the triangle's
	bool	dynamicPool;
};

/*
====================
SceneVertexPosition
====================
*/
vec3 SceneVertexPosition( bool dynamicPool, uint v ) {
	uint f = v * SCENE_VERTEX_WORDS;
	return dynamicPool ? vec3( dynamicVertices[f], dynamicVertices[f + 1u], dynamicVertices[f + 2u] )
		: vec3( staticVertices[f], staticVertices[f + 1u], staticVertices[f + 2u] );
}

/*
====================
SceneVertexST
====================
*/
vec2 SceneVertexST( bool dynamicPool, uint v ) {
	uint f = v * SCENE_VERTEX_WORDS + 3u;
	return dynamicPool ? vec2( dynamicVertices[f], dynamicVertices[f + 1u] ) : vec2( staticVertices[f], staticVertices[f + 1u] );
}

/*
====================
TraceSceneSurface

	TraceScene in two halves. This one finds the place and the normal of the hit, all that the
	radiance cache needs to find its light; SceneHitTextures() adds albedo and emissive.
====================
*/
bool TraceSceneSurface( vec3 origin, vec3 dir, float tMax, out SceneHit hit, out SceneHitSource source ) {
	rayQueryEXT q;
	// the mask is a constant (RT_MASK_GI with r_vkGIMode 0)
	rayQueryInitializeEXT( q, tlas, RT_CLOSEST_HIT_FLAGS, gc.cacheParams3.z | giMoreMask, origin, 0.0, dir, tMax );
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
	hit.mirror = 1.0;
	hit.albedo = vec3( 0.0 );
	hit.emissive = vec3( 0.0 );
	hit.position = origin + dir * hit.t;

	// read the instance in place. A local copy of the buffer's struct keeps its
	// explicit layout decorations, which current spirv-val rejects for Function variables.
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
	// Doom 3's front side is clockwise seen from the front: the front normal is ( p2 - p0 ) x ( p1 - p0 )
	vec3 gn = cross( p2 - p0, p1 - p0 );
	float len = length( gn );
	gn = len > 1e-12 ? gn / len : -dir;
	bool facing = dot( gn, dir ) < 0.0;
	bool twoSided = ( instances[instanceIndex].flags & INSTANCE_TWO_SIDED ) != 0u;
	bool backSided = ( instances[instanceIndex].flags & INSTANCE_BACK_SIDED ) != 0u;
	hit.backFace = !twoSided && ( backSided ? facing : !facing );
	hit.normal = facing ? gn : -gn;
	source.vertices = vi;
	source.bary = bary;
	source.instance = instanceIndex;
	source.area = len;
	source.dynamicPool = dynamicPool;
	return true;
}

#include "decals_rays.glsl"

/*
====================
SceneHitTextures
====================
*/
void SceneHitTextures( SceneHitSource source, vec3 dir, inout SceneHit hit ) {
	uint instanceIndex = source.instance;
	uvec3 vi = source.vertices;
	vec2 bary = source.bary;
	float len = source.area;
	bool dynamicPool = source.dynamicPool;
	vec3 w = vec3( 1.0 - bary.x - bary.y, bary.x, bary.y );
	vec2 st = SceneVertexST( dynamicPool, vi.x ) * w.x + SceneVertexST( dynamicPool, vi.y ) * w.y + SceneVertexST( dynamicPool, vi.z ) * w.z;
	Surface s = surfaces[instanceIndex];
	giHitSky = ( s.flags & SURFACE_SKY ) != 0u;
	giHitGlow = ( gc.cacheParams3.y & GIF_GLOW_LIGHTS ) != 0u && ( s.flags & ( SURFACE_EMISSIVE | SURFACE_SKY ) ) == SURFACE_EMISSIVE;
	if ( giHitSky ) {
		vec2 uv = vec2( atan( dir.y, dir.x ) * 0.159154943 + 0.5, 0.5 - asin( clamp( dir.z, -1.0, 1.0 ) ) * 0.318309886 );
		vec3 sky = SampleLod( s.emissiveTexture, uv, 0.0 ).rgb * s.emissiveColor.rgb;
		hit.albedo = vec3( 0.0 );
		hit.emissive = ( lc.options.x & LIGHTING_LINEAR ) != 0u ? sky : sqrt( sky );
		return;
	}
	if ( ( s.flags == 0u && s.diffuseTexture == 0u ) || ( ( s.flags & SURFACE_RT_ONLY ) != 0u
		&& ( gc.cacheParams3.y & GIF_WORLD ) == 0u ) ) {	// + the flag; Lumen GI: + GIF_WORLD
		// ray tracing only casters carry no surface record: a neutral grey
		hit.albedo = ToLinear( vec3( 0.5 ) );
		hit.emissive = vec3( 0.0 );
		return;
	}
	float lod = GI_ALBEDO_LOD;
	if ( giRayCone >= 0.0 && s.diffuseTexture != 0u ) {
		vec2 a = SceneVertexST( dynamicPool, vi.x ), b = SceneVertexST( dynamicPool, vi.y ), c = SceneVertexST( dynamicPool, vi.z );
		vec2 size = vec2( textureSize( textures2D[nonuniformEXT( s.diffuseTexture & 0xffffffu )], 0 ) );
		float texels = abs( ( b.x - a.x ) * ( c.y - a.y ) - ( c.x - a.x ) * ( b.y - a.y ) ) * size.x * size.y;
		float width = giRayCone * hit.t / max( abs( dot( hit.normal, dir ) ), 0.1 );
		lod = 0.5 * log2( max( texels, 1e-6 ) / max( len, 1e-6 ) ) + log2( max( width, 1e-3 ) );
		lod = clamp( lod, 0.0, 12.0 );
	}
	hit.mirror = ( s.flags & SURFACE_SCREEN ) != 0u ? s.emissiveColor.a : 1.0;
	hit.albedo = vec3( 0.0 );
	if ( ( s.flags & SURFACE_LIT ) != 0u ) {
		hit.albedo = ToLinear( SampleLod( s.diffuseTexture, TransformST( s.diffuseMatrix, st ), lod ).rgb * s.diffuseColor.rgb );
		if ( ( s.flags & SURFACE_PBR ) != 0u && s.metalness > 0.0 && BounceBoost() <= 0.0 ) {
			hit.albedo *= 1.0 - s.metalness;	// metals reflect, they don't scatter diffusely
		}
	}
	hit.emissive = vec3( 0.0 );
	// a level lit by light entities at its lamps would get their light twice. Mirror images (giRayCone) still show the glow.
	bool glowLight = ( gc.cacheParams3.y & GIF_NO_GLOW_LIGHT ) == 0u && !giHitGlow;
	if ( ( s.flags & SURFACE_EMISSIVE ) != 0u && ( glowLight || giRayCone >= 0.0 ) ) {
		hit.emissive = ToLinear( SampleLod( s.emissiveTexture, TransformST( s.emissiveMatrix, st ), lod ).rgb * s.emissiveColor.rgb );
	}
	if ( ( gc.decals.x | gc.decals.y ) != 0u ) {
		DecalsAtHit( instanceIndex, vi, SceneVertexPosition( dynamicPool, vi.x ), SceneVertexPosition( dynamicPool, vi.y ),
			SceneVertexPosition( dynamicPool, vi.z ), w, hit.position, giRayCone >= 0.0 ? giRayCone * hit.t : -1.0, hit.albedo, hit.emissive );
	}
}

/*
====================
TraceScene
====================
*/
bool TraceScene( vec3 origin, vec3 dir, float tMax, out SceneHit hit ) {
	SceneHitSource source;
	bool found = TraceSceneSurface( origin, dir, tMax, hit, source );
#ifdef PT_SORT
	// Shader execution reordering: the card runs rays together that go on alike from here. Rays that hit nothing are done;
	// those that hit the same instance read the same textures next, the rest of the path is likely alike as well.
	reorderThreadNV( found ? ( ( source.instance & 0x7fu ) << 1u ) | 1u : 0u, 8u );
#endif
	if ( !found ) {
		return false;
	}
	SceneHitTextures( source, dir, hit );
	return true;
}

/*
====================
ScreenGlowsAt

	Is there a monitor's picture where a screen space ray ended? The G-buffer and the lit
	image hold the dark glass under it, the picture is drawn at the end of the frame: such a ray has to go on in the world.
	Costs one ray of a few units per screen space hit, only while there are monitors around.
====================
*/
bool ScreenGlowsAt( vec3 origin, vec3 dir, float t ) {
	if ( ( gc.cacheParams3.y & GIF_SCREENS ) == 0u ) {
		return false;
	}
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, RT_CLOSEST_HIT_FLAGS | gl_RayFlagsOpaqueEXT, gc.cacheParams3.z, origin, max( t - 3.0, 0.0 ), dir, t + 1.0 );
	while ( rayQueryProceedEXT( q ) ) {
	}
	return rayQueryGetIntersectionTypeEXT( q, true ) != gl_RayQueryCommittedIntersectionNoneEXT
		&& ( surfaces[rayQueryGetIntersectionInstanceCustomIndexEXT( q, true )].flags & SURFACE_SCREEN ) != 0u;
}

/*
====================
PackAlbedo

	Stored in display values: 8 bits of a linear color would lose the dark ones
====================
*/
uint PackAlbedo( vec3 c ) {
	return packUnorm4x8( vec4( clamp( ToDisplay( c ), 0.0, 1.0 ), 1.0 ) );
}

/*
====================
UnpackAlbedo
====================
*/
vec3 UnpackAlbedo( uint c ) {
	return ToLinear( unpackUnorm4x8( c ).rgb );
}

/*
====================
CacheFindOrInsertKey

	The cache entry of a surface sample: found, inserted (the bucket's free or least recently used slot), or
	~0u when the bucket changed under us. The entry is marked used this frame and put on the shading list
	when it has no radiance yet or its radiance is older than cacheParams.w frames.
	the search by key, shared with the entries of the glass rays
====================
*/
uint CacheFindOrInsertKey( uint key, uint bucket, float size, vec3 p, vec3 n, vec3 albedo, vec3 emissive, uint mirrored ) {
	uint frame = gc.cacheParams.z;
	uint index = ~0u;
	bool inserted = false;
	uint oldestSlot = bucket;
	uint oldestUse = 0xffffffffu;
	for ( uint i = 0u; i < GI_CACHE_BUCKET; i++ ) {
		uint slot = bucket + i;
		uint k = cacheKeys[slot];
		if ( k == key ) {
			index = slot;
			break;
		}
		if ( k == 0u ) {
			uint prev = atomicCompSwap( cacheKeys[slot], 0u, key );
			if ( prev == 0u ) {
				index = slot;
				inserted = true;
				break;
			}
			if ( prev == key ) {
				index = slot;
				break;
			}
			k = prev;
		}
		uint used = cacheEntries[slot].lastUsed;
		if ( used < oldestUse ) {
			oldestUse = used;
			oldestSlot = slot;
		}
	}
	if ( index == ~0u ) {
		// full bucket: take over the least recently used entry, unless it was used this frame
		if ( oldestUse == frame ) {
			return ~0u;
		}
		uint oldKey = cacheKeys[oldestSlot];
		if ( atomicCompSwap( cacheKeys[oldestSlot], oldKey, key ) != oldKey ) {
			return ~0u;
		}
		index = oldestSlot;
		inserted = true;
	}
	if ( inserted ) {
		cacheEntries[index].positionSize = vec4( p, size );
		cacheEntries[index].normal = packSnorm2x16( OctEncode( n ) );
		cacheEntries[index].albedo = PackAlbedo( albedo );
		cacheEntries[index].emissiveRG = packHalf2x16( emissive.rg );
		cacheEntries[index].emissiveB = packHalf2x16( vec2( emissive.b, 0.0 ) );
		cacheEntries[index].radiance = vec4( 0.0 );
		cacheEntries[index].lastShaded = GI_NEVER;
		cacheEntries[index].requested = 0u;
		cacheEntries[index].mirrored = mirrored;
	}
	cacheEntries[index].lastUsed = frame;
	uint shaded = inserted ? GI_NEVER : cacheEntries[index].lastShaded;
	// next to a changing light every other frame instead of every cacheParams.w
	uint reshade = gc.cacheParams.w;
	bool refresh = ( gc.cacheParams3.y & GIF_REFRESH ) != 0u;
	if ( refresh && shaded != GI_NEVER && frame - shaded >= 2u && frame - shaded < reshade && NearChangedLight( p ) ) {
		reshade = 2u;
	}
	if ( shaded == GI_NEVER || frame - shaded >= reshade ) {
		if ( atomicExchange( cacheEntries[index].requested, frame ) != frame ) {
			if ( refresh && !inserted ) {
				// the surface may have changed since the entry was made: a screen that went dark, blood on a wall
				// (half of it: single rays see single texels)
				vec3 oldEmissive = vec3( unpackHalf2x16( cacheEntries[index].emissiveRG ), unpackHalf2x16( cacheEntries[index].emissiveB ).x );
				vec3 newEmissive = ( emissive + oldEmissive ) * 0.5;
				cacheEntries[index].albedo = PackAlbedo( ( albedo + UnpackAlbedo( cacheEntries[index].albedo ) ) * 0.5 );
				cacheEntries[index].emissiveRG = packHalf2x16( newEmissive.rg );
				cacheEntries[index].emissiveB = packHalf2x16( vec2( newEmissive.b, unpackHalf2x16( cacheEntries[index].emissiveB ).y ) );
			}
			uint at = atomicAdd( cacheCounter[0], 1u );
			if ( at < gc.cacheParams.y ) {
				cacheRequests[at] = index;
			}
		}
	}
	return index;
}

/*
====================
CacheFindOrInsert
====================
*/
uint CacheFindOrInsert( vec3 p, vec3 n, vec3 albedo, vec3 emissive ) {
	uint key, bucket;
	float size;
	CacheCell( p, n, key, bucket, size );
	if ( giHitGlow || ( ( gc.cacheParams3.y & GIF_NO_GLOW_LIGHT ) != 0u && !giHitSky ) ) {
		emissive = vec3( 0.0 );	// a mirror ray brought it, CacheRadianceSharp() adds it to the mirror image again
	}
	return CacheFindOrInsertKey( key, bucket, size, p, n, albedo, emissive, 0u );
}

/*
====================
CacheFindReady

	The entry of a surface sample if it has light that isn't due for a refresh, ~0u otherwise.
	CacheFindOrInsert() would return the same one and not look at the colors it was given, so with r_vkGILateTextures
	nobody has to fetch them. In a due cell the first ray of the frame brings them, the others find it requested.
====================
*/
uint CacheFindReady( vec3 p, vec3 n ) {
	if ( ( gc.cacheParams3.y & GIF_LATE_TEXTURES ) == 0u ) {
		return ~0u;
	}
	uint key, bucket;
	float size;
	CacheCell( p, n, key, bucket, size );
	uint frame = gc.cacheParams.z;
	for ( uint i = 0u; i < GI_CACHE_BUCKET; i++ ) {
		uint slot = bucket + i;
		if ( cacheKeys[slot] != key ) {
			continue;
		}
		uint shaded = cacheEntries[slot].lastShaded;
		if ( shaded == GI_NEVER ) {
			return ~0u;
		}
		uint age = frame - shaded;
		bool due = age >= gc.cacheParams.w
			|| ( ( gc.cacheParams3.y & GIF_REFRESH ) != 0u && age >= 2u && NearChangedLight( p ) );
		if ( due && cacheEntries[slot].requested != frame ) {
			return ~0u;
		}
		cacheEntries[slot].lastUsed = frame;
		return slot;
	}
	return ~0u;
}

/*
====================
CacheForHit

	The cache entry of a ray's hit; its textures are read only when the entry needs them
====================
*/
uint CacheForHit( SceneHitSource source, vec3 dir, inout SceneHit hit ) {
	uint index = CacheFindReady( hit.position, hit.normal );
	if ( index == ~0u ) {
		SceneHitTextures( source, dir, hit );
		index = CacheFindOrInsert( hit.position, hit.normal, hit.albedo, hit.emissive );
	}
	return index;
}

/*
====================
CacheRadiance

	Radiance leaving a hit towards the ray: the cache's when it has been shaded, else its emissive only
====================
*/
vec3 CacheRadiance( uint index, out bool shaded ) {
	shaded = index != ~0u && cacheEntries[index].lastShaded != GI_NEVER;
	return shaded ? cacheEntries[index].radiance.rgb : vec3( 0.0 );
}

/*
====================
CacheBounceRadiance

	The same for the bounce light. The gain comes on reading, because reflections show the surface itself and read the same entry.
====================
*/
vec3 CacheBounceRadiance( uint index, out bool shaded ) {
	vec3 radiance = CacheRadiance( index, shaded );
	if ( shaded ) {
		radiance = BounceRadiance( radiance, cacheEntries[index].albedo, cacheEntries[index].emissiveRG, cacheEntries[index].emissiveB );
	}
	return radiance;
}

/*
====================
CacheNeighbor

	An entry near p that has light, or index when there is none: a random step of up to half a
	cell blends the cells into each other over the frames instead of showing them as squares
====================
*/
uint CacheNeighbor( uint index, vec3 p, vec3 n, vec2 random ) {
	if ( index == ~0u ) {
		return index;
	}
	vec3 t, b;
	Basis( n, t, b );
	random = ( random - 0.5 ) * cacheEntries[index].positionSize.w;
	uint key, bucket;
	float size;
	CacheCell( p + t * random.x + b * random.y, n, key, bucket, size );
	for ( uint i = 0u; i < GI_CACHE_BUCKET; i++ ) {
		if ( cacheKeys[bucket + i] == key ) {
			return cacheEntries[bucket + i].lastShaded != GI_NEVER ? bucket + i : index;
		}
	}
	return index;
}

/*
====================
CacheRadianceSharp

	The same light on the texture as it is at the hit: an entry holds one color for its whole
	cell, which is what bounce light needs, but in a mirror the pattern of the wall was missing
====================
*/
vec3 CacheRadianceSharp( uint index, SceneHit hit, out bool shaded ) {
	vec3 radiance = CacheRadiance( index, shaded );
	if ( shaded ) {
		vec3 emissive = vec3( unpackHalf2x16( cacheEntries[index].emissiveRG ), unpackHalf2x16( cacheEntries[index].emissiveB ).x );
		vec3 albedo = UnpackAlbedo( cacheEntries[index].albedo );
		vec3 light = max( radiance - emissive, vec3( 0.0 ) ) / max( albedo, ToLinear( vec3( 0.04 ) ) );
		radiance = hit.emissive + hit.albedo * light;
	}
	return radiance;
}

/*
====================
CosineDirection

	Cosine weighted direction around n from two uniform numbers
====================
*/
vec3 CosineDirection( vec3 n, vec2 u ) {
	float r = sqrt( u.x );
	float phi = 6.28318531 * u.y;
	vec3 t, b;
	Basis( n, t, b );
	return normalize( t * ( r * cos( phi ) ) + b * ( r * sin( phi ) ) + n * sqrt( max( 1.0 - u.x, 0.0 ) ) );
}
