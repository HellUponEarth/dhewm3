// Code Modification - Lumen GI: the rays of the screen probes, 64 texels of a map and one ray for each (or a share of them,
// see below). SP_STAGE says which part of the work a shader does:
//   0  all of it, one workgroup per probe (sp_trace.comp, r_vkGICompact 0)
//   1  aims the rays and walks the depth buffer; rays it can't answer go on a list (sp_aim.comp)
//   2  traces the list, one invocation per ray (sp_world.comp). In 0 the invocations whose rays ended on screen wait for
//      the others of their probe; here the GPU's lanes are filled with rays that all have work to do
//   3  gathers the results of a probe (sp_blend.comp)
//
//   1. last frame's probes of the same surface give each direction's expected radiance
//   2. directions below the surface get no ray; three of those rays at a time go to one of the directions that
//      promise the most light, which is then sampled in four parts (Epic's "structured importance sampling").
//      With gc.spParams3.x 2 or 4, a probe with history traces only every 2nd or 4th direction per frame and
//      keeps what it knows of the others
//   3. a ray first walks the depth buffer, which knows details the ray tracing world doesn't have (relief, small
//      moving parts) and costs little for the first stretch, then goes on through the ray tracing world
//   4. what it hits is not shaded: the world radiance cache has its light, several bounces included. Past the ray's
//      end the irradiance volumes stand in for the rest of the way
//   5. blend with last frame's probes, less of them when the light at the hits just changed
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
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
#include "sp_common.glsl"

#if SP_STAGE == 2
layout( local_size_x = 64 ) in;
#else
layout( local_size_x = 8, local_size_y = 8 ) in;
#endif

layout( set = 0, binding = 1 ) uniform texture2D viewDepth;
layout( set = 0, binding = 2 ) uniform utexture2D ids;
layout( set = 0, binding = 3 ) uniform texture2D gNormal;
layout( set = 0, binding = 4 ) uniform texture2D gEmissive;
layout( set = 0, binding = 5 ) uniform texture2D gAlbedo;
layout( set = 0, binding = 6 ) uniform texture2D pyramid;	// sp_depth.comp
layout( set = 0, binding = 7 ) uniform texture2D gParams;
layout( set = 0, binding = 18 ) uniform texture2D motion;
layout( std430, set = 0, binding = 23 ) readonly buffer OldProbes { ScreenProbe oldProbes[]; };
layout( std430, set = 0, binding = 24 ) readonly buffer OldTiles { uvec4 oldTiles[]; };
layout( set = 0, binding = 25 ) uniform texture2D oldAtlas;
layout( std430, set = 0, binding = 404 ) buffer Probes { ScreenProbe probes[]; };
layout( std430, set = 0, binding = 408 ) buffer Counter { uint probeCounter[]; };	// extra probes, rays on the list
layout( set = 0, binding = 406, rgba16f ) uniform writeonly image2D atlas;	// rgb radiance, a hit distance
#if SP_STAGE > 0
layout( std430, set = 0, binding = 410 ) buffer Rays { uvec4 rays[]; };			// 64 per probe, see PackRay
layout( std430, set = 0, binding = 411 ) buffer WorldList { uint worldList[]; };	// index in rays
#endif
#if SP_STAGE == 1
layout( std430, set = 0, binding = 412 ) buffer WorldArgs { uint worldArgs[]; };	// indirect dispatch of stage 2
#endif

const uint RAYS = 64u;
const uint MAX_OLD = 8u;
const uint RAY_SCREEN = 0u;			// how a ray ended
const uint RAY_WORLD = 1u;
const uint RAY_MISS = 2u;
const uint RAY_NONE = 3u;			// no ray
const uint RAY_PENDING = 4u;		// on the list of stage 2

shared uint numOld;
shared uvec2 oldAt[MAX_OLD];			// atlas corners
shared float oldWeight[MAX_OLD];
shared float oldFrames;
shared vec4 expected[RAYS];				// last frame's radiance and distance per direction
shared float importance[RAYS];
shared uint ranked[RAYS];				// texels, the most important first
shared uint numCulled;
shared vec4 rayResult[RAYS];
shared uint rayStats[3];
shared float changeSum;
shared uint rayOf[RAYS * 4u];			// the up to four rays of a texel, SP_NONE none
shared float expectedSum;

vec2 ToPixels( vec4 clip ) {
	vec2 ndc = clip.xy / clip.w;
	return vec2( ( ndc.x + 1.0 ) * 0.5 * lc.renderSize.x, ( 1.0 - ndc.y ) * 0.5 * lc.renderSize.y );
}

// walks the nearest depth pyramid. True: the ray hits what pixel px shows, at distance t. False: nothing is in the way
// up to t, what follows isn't known (behind something, off screen, end of the walk).
bool TraceScreen( vec3 origin, vec3 dir, float tMax, out float t, out ivec2 px ) {
	t = 0.0;
	px = ivec2( 0 );
	vec4 c0 = lc.viewProj * vec4( origin, 1.0 );
	vec4 dc = lc.viewProj * vec4( dir, 0.0 );
	if ( c0.w <= 4.0 ) {
		return false;
	}
	if ( dc.w < 0.0 ) {
		tMax = min( tMax, ( c0.w - 2.0 ) / -dc.w );
	}
	vec4 c1 = c0 + dc * tMax;
	vec2 a = ToPixels( c0 ), d = ToPixels( c1 ) - a;
	float k0 = 1.0 / c0.w, k1 = 1.0 / c1.w;
	float len = max( abs( d.x ), abs( d.y ) );
	if ( len < 2.0 ) {
		return false;	// towards or away from the camera: one pixel says nothing about it
	}
	d = mix( d, vec2( 1e-6 ), lessThan( abs( d ), vec2( 1e-6 ) ) );
	vec2 size = lc.renderSize.xy;
	vec2 edge = ( mix( vec2( 0.0 ), size, greaterThan( d, vec2( 0.0 ) ) ) - a ) / d;
	float sEnd = clamp( min( edge.x, edge.y ), 0.0, 1.0 );
	float s = 1.5 / len;		// past the pixel the ray starts in
	int level = 1;
	int steps = int( gc.spParams2.y );
	for ( int i = 0; i < steps && s < sEnd; i++ ) {
		float cellSize = float( 1 << level );
		vec2 at = a + d * ( s + 0.01 / len );
		ivec2 cell = ivec2( floor( at / cellSize ) );
		vec2 border = ( vec2( cell ) + mix( vec2( 0.0 ), vec2( 1.0 ), greaterThan( d, vec2( 0.0 ) ) ) ) * cellSize;
		vec2 exits = ( border - a ) / d;
		float next = min( max( min( exits.x, exits.y ), s + 0.01 / len ), sEnd );
		float kIn = mix( k0, k1, s ), kOut = mix( k0, k1, next );
		if ( level > 0 ) {
			if ( min( kIn, kOut ) > texelFetch( pyramid, cell, level - 1 ).r ) {
				s = next;
				level = min( level + 1, 4 );
			} else {
				level--;
			}
			continue;
		}
		ivec2 p = clamp( cell, ivec2( 0 ), ivec2( size ) - 1 );
		if ( texelFetch( ids, p, 0 ).r != VIS_EMPTY ) {
			float w = texelFetch( viewDepth, p, 0 ).r;
			float slack = SP_PixelSize( w ) * 2.0 + w * 0.002;
			float farW = 1.0 / min( kIn, kOut ), nearW = 1.0 / max( kIn, kOut );
			if ( farW > w + slack ) {
				float mid = ( s + next ) * 0.5;
				t = tMax * s * k1 / mix( k0, k1, s );
				if ( nearW < w + gc.spParams2.z * ( 1.0 + w * 0.01 ) && dot( DecodeNormal( texelFetch( gNormal, p, 0 ).rg ), dir ) < 0.0 ) {
					t = tMax * mid * k1 / mix( k0, k1, mid );
					px = p;
					return true;
				}
				return false;	// it went behind something
			}
		}
		s = next;
		level = 1;
	}
	s = min( s, sEnd );
	t = tMax * s * k1 / mix( k0, k1, s );
	return false;
}

// the light a ray brings from a surface, from the radiance cache
vec3 HitRadiance( vec3 p, vec3 n, vec3 albedo, vec3 emissive, vec3 dir, out float change ) {
	change = 0.0;
	uint index = CacheFindOrInsert( p, n, albedo, emissive );
	bool shaded;
	vec3 radiance = CacheRadiance( index, shaded );
	if ( shaded ) {
		change = cacheEntries[index].radiance.a;
	} else {
		radiance = emissive;
		if ( ( gc.gatherParams.w & GI_GATHER_VOLUMES ) != 0u ) {
			radiance += albedo * SampleIrradianceVolumes( p, n, -dir );
		}
	}
	return radiance;
}

// the part of a ray that the depth buffer can answer. rgb: radiance, a: distance; false: go on in the world from start
bool ScreenRay( vec3 origin, vec3 dir, out vec4 result, out float change, out float start ) {
	result = vec4( 0.0 );
	change = 0.0;
	start = 0.0;
	if ( ( gc.spParams.z & SPF_SCREEN_TRACE ) == 0u ) {
		return false;
	}
	float t;
	ivec2 px;
	if ( !TraceScreen( origin, dir, gc.spParams2.x, t, px ) ) {
		start = max( t * 0.98 - 1.0, 0.0 );
		return false;
	}
	// Code Modification - Glowing Screens
	if ( ScreenGlowsAt( origin, dir, t ) ) {
		start = max( t - 3.0, 0.0 );
		return false;
	}
	// End of Code Modification - Glowing Screens
	vec3 p = ReconstructPosition( PixelToNdc( px ), texelFetch( viewDepth, px, 0 ).r );
	vec3 n = DecodeNormal( texelFetch( gNormal, px, 0 ).rg );
	vec3 albedo = ToLinear( texelFetch( gAlbedo, px, 0 ).rgb );	// Code Modification - Linear Light
	vec2 params = texelFetch( gParams, px, 0 ).rg;
	if ( uint( params.g * 255.0 + 0.5 ) == SHADING_PBR ) {
		albedo *= 1.0 - params.r;
	}
	result = vec4( HitRadiance( p, n, albedo, ToLinear( texelFetch( gEmissive, px, 0 ).rgb ), dir, change ), t );
	return true;
}

// the rest of it. kind: RAY_WORLD or RAY_MISS
vec4 WorldRay( vec3 origin, vec3 dir, float start, out uint kind, out float change ) {
	change = 0.0;
	SceneHit hit;
	float reach = gc.spParams2.w;
	if ( TraceScene( origin + dir * start, dir, max( reach - start, 1.0 ), hit ) ) {
		kind = RAY_WORLD;
		float t = hit.t + start;
		return vec4( hit.backFace ? vec3( 0.0 ) : HitRadiance( hit.position, hit.normal, hit.albedo, hit.emissive, dir, change ), t );
	}
	kind = RAY_MISS;
	vec3 rest = vec3( 0.0 );
	if ( ( gc.gatherParams.w & GI_GATHER_VOLUMES ) != 0u ) {
		rest = SampleIrradianceVolumes( origin + dir * reach, dir, -dir );
	}
	return vec4( rest, reach );
}

vec3 RayOrigin( ScreenProbe probe ) {
	vec3 v = normalize( lc.viewOrigin.xyz - probe.position );
	return probe.position + ( SP_Normal( probe.normal ) + v ) * ( lc.shadow.x + lc.shadow.y * probe.depth );
}

// a finished ray between the stages: radiance and change as halves, distance, how it ended | its place in rayOf << 8.
// A pending one: direction, start, nothing, RAY_PENDING | its place << 8
uvec4 PackRay( vec4 result, float change, uint kind, uint place ) {
	return uvec4( packHalf2x16( min( result.rg, vec2( 65000.0 ) ) ), packHalf2x16( vec2( min( result.b, 65000.0 ), change ) ), floatBitsToUint( result.a ), kind | place << 8u );
}

float Random( uint a, uint b ) {
	return float( PcgHash( a ^ PcgHash( b ) ) >> 8u ) / 16777216.0;
}

// the probes of the last frame that sat on this probe's surface
void FindOldProbes( ScreenProbe probe, vec3 n ) {
	numOld = 0u;
	oldFrames = 0.0;
	if ( ( gc.spParams.z & SPF_HISTORY ) == 0u ) {
		return;
	}
	ivec2 px = ivec2( probe.pixel & 0xffffu, probe.pixel >> 16u );
	vec2 uv = ( vec2( px ) + 0.5 ) * lc.renderSize.zw - texelFetch( motion, px, 0 ).rg;
	if ( any( lessThan( uv, vec2( 0.0 ) ) ) || any( greaterThanEqual( uv, vec2( 1.0 ) ) ) ) {
		return;
	}
	vec2 at = uv * lc.renderSize.xy / float( gc.spGrid.z );
	ivec2 home = ivec2( at );
	ivec2 base = ivec2( floor( at - 0.5 ) );
	float footprint = SP_PixelSize( probe.depth ) * float( gc.spGrid.z );
	float sum = 0.0;
	for ( uint i = 0u; i < 4u + SP_TILE_EXTRA; i++ ) {
		uint o;
		if ( i < 4u ) {
			ivec2 t = base + ivec2( i & 1u, i >> 1u );
			if ( any( lessThan( t, ivec2( 0 ) ) ) || any( greaterThanEqual( t, ivec2( gc.spGrid.xy ) ) ) ) {
				continue;
			}
			o = SP_Index( t );
		} else {
			o = oldTiles[SP_Index( min( home, ivec2( gc.spGrid.xy ) - 1 ) )][i - 4u];
			if ( o == SP_NONE ) {
				break;
			}
		}
		ScreenProbe old = oldProbes[o];
		if ( old.depth <= 0.0 ) {
			continue;
		}
		float weight = SP_Weight( old.position, SP_Normal( old.normal ), probe.position, n, footprint * 0.5 );
		// the near ones count more, but on a surface seen at a flat angle even the next tile is far away
		vec3 apart = old.position - probe.position;
		weight *= 0.1 + 0.9 * exp2( -dot( apart, apart ) / ( footprint * footprint ) );
		if ( weight > 0.02 ) {
			oldAt[numOld] = uvec2( SP_Atlas( o ) );
			oldWeight[numOld] = weight;
			oldFrames += old.frames * weight;
			sum += weight;
			numOld++;
		}
	}
	for ( uint i = 0u; i < numOld; i++ ) {
		oldWeight[i] /= sum;
	}
	oldFrames = sum > 0.0 ? oldFrames / sum : 0.0;
}

#if SP_STAGE == 2
void main() {
	if ( gl_GlobalInvocationID.x >= probeCounter[1] ) {
		return;
	}
	uint at = worldList[gl_GlobalInvocationID.x];
	uvec4 ray = rays[at];
	uint kind;
	float change;
	vec3 dir = OctDecode( unpackSnorm2x16( ray.x ) );
	vec4 result = WorldRay( RayOrigin( probes[at / RAYS] ), dir, uintBitsToFloat( ray.y ), kind, change );
	rays[at] = PackRay( result, change, kind, ray.w >> 8u );
}
#else
void main() {
	uint index = gl_WorkGroupID.x + gl_WorkGroupID.y * gc.spGrid.x;
	uint tiles = gc.spGrid.x * gc.spGrid.y;
	uint self = gl_LocalInvocationIndex;
	if ( index >= tiles + min( probeCounter[0], gc.spGrid.w ) ) {
		return;		// no such adaptive probe this frame
	}
	ivec2 texel = ivec2( gl_LocalInvocationID.xy );
	ivec2 at = SP_Atlas( index ) + texel;
	ScreenProbe probe = probes[index];
	if ( probe.depth <= 0.0 ) {
		imageStore( atlas, at, vec4( 0.0 ) );
		return;
	}
	vec3 n = SP_Normal( probe.normal );
	if ( self == 0u ) {
		FindOldProbes( probe, n );
		numCulled = 0u;
		rayStats[0] = rayStats[1] = rayStats[2] = 0u;
	}
	barrier();

	// what to expect from this direction
	vec4 old = vec4( 0.0 );
	for ( uint i = 0u; i < numOld; i++ ) {
		old += texelFetch( oldAtlas, ivec2( oldAt[i] ) + texel, 0 ) * oldWeight[i];
	}
	if ( any( isnan( old ) ) || any( isinf( old ) ) ) {
		old = vec4( 0.0 );	// one bad value would stay in the history, and break the ranking below
	}
	// the directions of this frame. A probe that is new, or whose light just changed, traces them all
	uint share = numOld > 0u && oldFrames >= 1.5 ? max( gc.spParams3.x, 1u ) : 1u;
	uint turn = lc.options.y + uint( probe.pixel & 0xffffu ) / gc.spGrid.z + ( probe.pixel >> 16u ) / gc.spGrid.z;	// neighbors take turns, the filter joins them
	bool myTurn = share == 1u || ( share == 2u ? ( ( uint( texel.x + texel.y ) + turn ) & 1u ) == 0u
		: ( ( uint( texel.x & 1 ) ^ uint( texel.y & 1 ) ) | uint( texel.y & 1 ) << 1u ) == ( turn & 3u ) );
	// a texel is up to a third of a radian wide: 0.25 keeps those that still reach above the surface
	float facing = clamp( dot( n, SP_Direction( vec2( texel ) + 0.5 ) ) + 0.25, 0.0, 1.0 );

#if SP_STAGE <= 1
	expected[self] = old;
	barrier();
	if ( self == 0u ) {
		float sum = 0.0;
		for ( uint i = 0u; i < RAYS; i++ ) {
			sum += SP_Luminance( expected[i].rgb );
		}
		expectedSum = sum;
	}
	barrier();
	float light = 1.0;
	if ( ( gc.spParams.z & SPF_IMPORTANCE ) != 0u && expectedSum > 1e-4 ) {
		light = SP_Luminance( old.rgb ) * float( RAYS ) / expectedSum + 0.2;
	}
	float mine = myTurn ? facing * light : 0.0;
	importance[self] = mine;
	if ( mine <= 0.0 ) {
		atomicAdd( numCulled, 1u );
	}
	barrier();
	uint rank = 0u;
	for ( uint i = 0u; i < RAYS; i++ ) {
		if ( importance[i] > mine || ( importance[i] == mine && i < self ) ) {
			rank++;
		}
	}
	ranked[rank] = self;
	barrier();

	// the rays in a row, so the last invocations have none and their lanes are free: one per direction, then three
	// more for each of the most important ones
	uint numOwn = RAYS - numCulled;
	uint most = RAYS / share;
	uint numSplit = min( ( most - min( numOwn, most ) ) / 3u, numOwn );
	uint target = SP_NONE;
	uint part = 0u;
	if ( self < numOwn ) {
		target = ranked[self] & ( RAYS - 1u );
	} else if ( self < numOwn + numSplit * 3u ) {
		target = ranked[( self - numOwn ) / 3u] & ( RAYS - 1u );
		part = 1u + ( self - numOwn ) % 3u;
	}
	bool isSplit = self < numSplit || part > 0u;
	uint place = target != SP_NONE ? target * 4u + part : 0xffffu;
	vec4 result = vec4( 0.0 );
	float change = 0.0;
	uint kind = RAY_NONE;
	if ( target != SP_NONE ) {
		uint seed = PcgHash( index * RAYS + self ) ^ lc.options.y * 2654435761u;
		vec2 u = vec2( Random( seed, 1u ), Random( seed, 2u ) );
		if ( isSplit ) {
			u = ( u + vec2( part & 1u, part >> 1u ) ) * 0.5;
		}
		vec3 dir = SP_Direction( vec2( target % 8u, target / 8u ) + u );
		if ( dot( dir, n ) > 0.01 ) {
			vec3 origin = RayOrigin( probe );
			float start;
			if ( ScreenRay( origin, dir, result, change, start ) ) {
				kind = RAY_SCREEN;
			} else {
#if SP_STAGE == 0
				result = WorldRay( origin, dir, start, kind, change );
#else
				rays[index * RAYS + self] = uvec4( packSnorm2x16( OctEncode( dir ) ), floatBitsToUint( start ), 0u, RAY_PENDING | place << 8u );
				uint at = atomicAdd( probeCounter[1], 1u );
				worldList[at] = index * RAYS + self;
				if ( ( at & 63u ) == 0u ) {
					atomicAdd( worldArgs[0], 1u );
				}
				return;
#endif
			}
		}
	}
#if SP_STAGE == 1
	rays[index * RAYS + self] = PackRay( result, change, kind, place );
	return;
#endif
#else
	uvec4 ray = rays[index * RAYS + self];
	uint kind = ray.w & 0xffu;
	uint place = ray.w >> 8u;
	vec2 blueChange = unpackHalf2x16( ray.y );
	vec4 result = kind < RAY_NONE ? vec4( unpackHalf2x16( ray.x ), blueChange.x, uintBitsToFloat( ray.z ) ) : vec4( 0.0 );
	float change = kind < RAY_NONE ? blueChange.y : 0.0;
#endif
#if SP_STAGE != 1
	rayResult[self] = result;
	for ( uint i = 0u; i < 4u; i++ ) {
		rayOf[self * 4u + i] = SP_NONE;
	}
	barrier();
	if ( place < RAYS * 4u ) {
		rayOf[place] = self;
	}
	if ( kind < RAY_NONE ) {
		atomicAdd( rayStats[kind], 1u );
	}
	importance[self] = change;	// reused
	barrier();
	if ( self == 0u ) {
		float sum = 0.0;
		for ( uint i = 0u; i < RAYS; i++ ) {
			sum += importance[i];
		}
		changeSum = sum / float( max( rayStats[0] + rayStats[1] + rayStats[2], 1u ) );
	}
	barrier();
	float frames = min( oldFrames * ( 1.0 - clamp( changeSum * 2.0, 0.0, 1.0 ) ) + 1.0, float( gc.spParams.w ) );
	vec4 texelResult = vec4( 0.0 );
	if ( facing > 0.0 && !myTurn ) {
		texelResult = old;
	} else {
		float parts = 0.0;
		for ( uint i = 0u; i < 4u; i++ ) {
			uint r = rayOf[self * 4u + i];
			if ( r != SP_NONE ) {
				texelResult += rayResult[r];
				parts += 1.0;
			}
		}
		texelResult /= max( parts, 1.0 );
		// a direction that had fewer turns has fewer samples to average
		texelResult = numOld > 0u ? mix( old, texelResult, 1.0 / ( 1.0 + ( frames - 1.0 ) / float( share ) ) ) : texelResult;
	}
	imageStore( atlas, at, texelResult );
	if ( self == 0u ) {
		float distances = 0.0;
		for ( uint i = 0u; i < RAYS; i++ ) {
			distances += rayResult[i].a;
		}
		uint total = max( rayStats[0] + rayStats[1] + rayStats[2], 1u );
		probes[index].frames = numOld > 0u ? frames : 1.0;
		probes[index].stats = rayStats[0] | rayStats[1] << 8u | rayStats[2] << 16u | uint( clamp( distances / float( total ) / 4.0, 0.0, 255.0 ) ) << 24u;
	}
#endif
}
#endif
// End of Code Modification - Lumen GI
