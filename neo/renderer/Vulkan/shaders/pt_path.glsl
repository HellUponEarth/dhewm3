// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// The light of one path, shared by the path tracer's shading passes (pt_trace.comp and pt_reuse_trace.comp): the direct
// light of a pixel's reservoir and the radiance that leaves the hit of an indirect ray. Moved here unchanged from
// pt_trace.comp. Needs everything pt_trace.comp includes, and the light reservoirs at binding 24.

layout( std430, set = 0, binding = 24 ) readonly buffer Reservoirs { Reservoir reservoirs[]; };

#include "caustics.glsl"	// light ripples from water and glass
#include "glow_lights.glsl"

const float PT_HIT_BIAS = 0.5;		// world units off a hit surface for the next rays
const float PT_MAX_RADIANCE = 16.0;	// indirect radiance clamp (fireflies)

/*
====================
SmithG1
====================
*/
float SmithG1( float nx, float a2 ) {
	return 2.0 * nx / ( nx + sqrt( a2 + ( 1.0 - a2 ) * nx * nx ) );
}

/*
====================
HitDirect

	One light of the cell at a hit, diffuse, with its shadow ray (next event estimation)
====================
*/
vec3 HitDirect( SceneHit h, inout uint state ) {
	uint base, count;
	if ( !CellLights( h.position, base, count ) ) {
		return vec3( 0.0 );
	}
	uint pick = min( uint( Rand( state ) * float( count ) ), count - 1u );
	Light l = lights[lightGrid[base + 1u + pick]];
	vec3 light = ToLinear( LightColorAt( l, h.position ) );
	if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
		return vec3( 0.0 );
	}
	if ( ( l.flags & LIGHT_AMBIENT ) == 0u ) {
		float nl = dot( h.normal, normalize( l.origin.xyz - h.position ) );
		if ( nl <= 0.0 ) {
			return vec3( 0.0 );
		}
		light *= nl;
		if ( CastsShadows( l ) && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
			vec3 from = h.position + h.normal * PT_HIT_BIAS;
			light *= TraceShadowMask( from, ShadowRayEnd( l, from, l.origin.xyz ), ShadowMaskOfLight( l.flags ) );	// casters by light
		}
	}
	return light * float( count );
}

/*
====================
HitGlow

	The light of the glowing surfaces at a hit. Nobody else brings it: the rays pass their glow over (GIF_GLOW_LIGHTS)
====================
*/
vec3 HitGlow( SceneHit h, inout uint state ) {
	if ( ( gc.cacheParams3.y & GIF_GLOW_LIGHTS ) == 0u ) {
		return vec3( 0.0 );
	}
	uint seed = state;
	Rand( state );
	return GlowLightingAt( h.position + h.normal * PT_HIT_BIAS, h.normal, seed );
}

/*
====================
MonitorCell

	A wall that shares its cache cell with a monitor finds the monitor's light in it, which is far too bright for a reflection.
	Nothing else glows brighter than white.
====================
*/
bool MonitorCell( uint index ) {
	vec3 emissive = vec3( unpackHalf2x16( cacheEntries[index].emissiveRG ), unpackHalf2x16( cacheEntries[index].emissiveB ).x );
	return Luminance( emissive ) > 1.0;
}

/*
====================
HitRadiance

	Radiance leaving a hit towards the ray; bouncesLeft more diffuse bounces follow it. A reflection needs its light on the
	texture at the hit: the cache has one color for a whole cell, which showed as colored squares on smooth metal.
====================
*/
vec3 HitRadiance( SceneHit h, vec3 dir, bool reflection, int bouncesLeft, inout uint state ) {
	if ( h.backFace ) {
		return vec3( 0.0 );		// inside a closed mesh: no light
	}
	if ( bouncesLeft == 0 && ( pt.params.z & PT_CACHE ) != 0u ) {
		bool shaded;
		uint index = CacheFindOrInsert( h.position, h.normal, h.albedo, h.emissive );
		vec3 cached;
		if ( reflection ) {
			vec2 random = vec2( Rand( state ), Rand( state ) );
			index = CacheNeighbor( index, h.position, h.normal, random );
			cached = CacheRadianceSharp( index, h, shaded );
			shaded = shaded && !MonitorCell( index );
		} else {
			cached = CacheBounceRadiance( index, shaded );
		}
		if ( shaded ) {
			return cached;
		}
	}
	// without the cache: the gain of the bounce light here. A reflection shows the surface as it is.
	if ( !reflection ) {
		h.albedo *= BounceGain( h.albedo );
	}
	vec3 radiance = h.emissive + h.albedo * ( HitDirect( h, state ) + HitGlow( h, state ) );
	if ( bouncesLeft > 0 ) {
		vec3 next = CosineDirection( h.normal, vec2( Rand( state ), Rand( state ) ) );
		SceneHit h2;
		if ( TraceScene( h.position + h.normal * PT_HIT_BIAS, next, pt.params2.x, h2 ) && !h2.backFace ) {
			// the last vertex: cache, or its direct light and the volumes
			bool shaded = false;
			vec3 cached = vec3( 0.0 );
			if ( ( pt.params.z & PT_CACHE ) != 0u ) {
				cached = CacheBounceRadiance( CacheFindOrInsert( h2.position, h2.normal, h2.albedo, h2.emissive ), shaded );
			}
			vec3 l2 = cached;
			if ( !shaded ) {
				h2.albedo *= BounceGain( h2.albedo );
				l2 = h2.emissive + h2.albedo * ( HitDirect( h2, state ) + HitGlow( h2, state ) );
				if ( ( pt.params.z & PT_VOLUMES ) != 0u ) {
					l2 += h2.albedo * SampleIrradianceVolumes( h2.position, h2.normal, -next );
				}
			}
			radiance += h.albedo * l2;
		}
	} else if ( ( pt.params.z & PT_VOLUMES ) != 0u ) {
		radiance += h.albedo * SampleIrradianceVolumes( h.position, h.normal, -dir );
	}
	return radiance;
}

/*
====================
LobeScale

	The light a hit sends into a diffuse or a specular ray. Monitors light the room with many times the light of their picture
	(SCREEN_LIGHT in GlassReflections.cpp); a reflection takes that back, like reflect_trace.comp, and shows the picture as bright as it looks (GlowBright).
====================
*/
float LobeScale( SceneHit h, bool specular ) {
	return specular ? h.mirror * GlowBright( h.emissive * h.mirror ) : 1.0;
}

/*
====================
LobeCone

	How much of a texture a ray sees at its hit, for giRayCone: a pixel, widened by the roughness, in a reflection
====================
*/
float LobeCone( PTSurface s, bool specular ) {
	return specular ? 2.0 * lc.renderSize.z + s.roughness * s.roughness : -1.0;
}

/*
====================
ClampRadiance
====================
*/
vec3 ClampRadiance( vec3 c ) {
	float l = Luminance( c );
	return l > PT_MAX_RADIANCE ? c * ( PT_MAX_RADIANCE / l ) : c;
}

/*
====================
ReservoirLight

	The direct light of the cell's reservoir, with its shadow ray: diffuse divided by the diffuse albedo, and specular
====================
*/
void ReservoirLight( uint cellIndex, PTSurface s, vec3 origin, vec3 albedoD, inout uint state, out vec3 diffuse, out vec3 specular ) {
	diffuse = vec3( 0.0 );
	specular = vec3( 0.0 );
	Reservoir r = reservoirs[cellIndex];
	if ( r.light != PT_NO_LIGHT ) {
		Light l = lights[r.light];
		vec3 total, diff;
		if ( EvalLight( l, s, total, diff ) ) {
			// light ripples: the lamp's light crossed water or glass
			float ripple = ( l.flags & LIGHT_AMBIENT ) == 0u ? CausticThrough( l, s.p, CausticsNear( s.p ), distance( s.p, lc.viewOrigin.xyz ) / max( lc.penumbra.x, 1.0 ) ) : 1.0;
			total *= ripple;
			diff *= ripple;
			float visibility = 1.0;
			if ( ( l.flags & LIGHT_AMBIENT ) == 0u && CastsShadows( l ) && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
				// soft shadows: a point of the lamp
				float angle = Rand( state ), distance = Rand( state );
				vec3 target = LampPoint( l, s.p, angle, distance, Rand( state ) );
				visibility = TraceShadowMask( origin, ShadowRayEnd( l, origin, target ), ShadowMaskOfLight( l.flags ) );	// casters by light
			}
			diffuse += diff * ( r.W * visibility ) / albedoD;
			specular += ( total - diff ) * ( r.W * visibility );
		}
	}
	// and what water and glass mirror onto the pixel from their lamps (caustics.glsl)
	uint ripples = CausticsNear( s.p );
	if ( ripples != 0u ) {
		diffuse += CausticMirrored( s.p, s.n, origin, ripples, distance( s.p, lc.viewOrigin.xyz ) / max( lc.penumbra.x, 1.0 ) );
	}
}
