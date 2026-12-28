// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer Stage 7: Doom 3 lights at any world position, through the world light
// grid: what the radiance cache and the volumetric fog light with. The same light model as the deferred
// pass (projection image * falloff image * stage color), diffuse only. Needs gi_common.glsl, rt_shadow.glsl
// (SampleLod0, TraceShadow) and the light list.

layout( std430, set = 0, binding = 0 ) readonly buffer Lights { Light lights[]; };
layout( std430, set = 0, binding = 21 ) readonly buffer GridLights { uint lightGrid[]; };

// the light's color at p from its projection and falloff images, 0 outside its volume
// Code Modification - Linear Light: in display values, for the fog and the particles; the sums below are linear
vec3 LightColorAt( Light l, vec3 p ) {
	vec4 p4 = vec4( p, 1.0 );
	// Code Modification - Light Volume Bounds
	if ( !LightContains( l, p4 ) ) {
		return vec3( 0.0 );
	}
	// End of Code Modification - Light Volume Bounds
	float q = dot( l.projectQ, p4 );
	vec2 st = vec2( dot( l.projectS, p4 ), dot( l.projectT, p4 ) ) / q;
	return SampleLod0( l.projectionTexture, st ).rgb * SampleLod0( l.falloffTexture, vec2( dot( l.falloff, p4 ), 0.5 ) ).rgb * l.color.rgb;
}

// Code Modification - Glass Reflections: the body of the loop below, shared with MirroredLightingAt
// light * N.L of one light (ambient lights: light); traced counts the shadow rays
vec3 OneLightAt( Light l, vec3 p, vec3 n, uint maxShadowed, uint shadowMask, inout uint traced ) {
	vec3 light = ToLinear( LightColorAt( l, p ) );	// Code Modification - Linear Light
	if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
		return vec3( 0.0 );
	}
	if ( ( l.flags & LIGHT_AMBIENT ) != 0u ) {
		return light;
	}
	vec3 ld = normalize( l.origin.xyz - p );
	float nl = dot( n, ld );
	if ( nl <= 0.0 ) {
		return vec3( 0.0 );
	}
	light *= nl;
	if ( ( l.flags & LIGHT_NO_SHADOWS ) == 0u && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
		if ( traced >= maxShadowed ) {
			return vec3( 0.0 );	// unshadowed light would leak through walls: leave it out instead
		}
		traced++;
		light *= TraceShadowMask( p, l.origin.xyz, shadowMask );
	}
	return light;
}
// End of Code Modification - Glass Reflections

// sum of light * N.L (ambient lights: light) at a surface sample; the first maxShadowed directional
// lights of the cell trace a shadow ray, the rest count as unshadowed
vec3 DiffuseLightingAt( vec3 p, vec3 n, uint maxShadowed ) {
	int cell = LightGridCell( p );
	if ( cell < 0 ) {
		return vec3( 0.0 );
	}
	uint base = uint( cell ) * ( gc.gridParams.y + 1u );
	uint count = lightGrid[base];
	vec3 total = vec3( 0.0 );
	uint traced = 0u;
	for ( uint i = 0u; i < count; i++ ) {
		Light l = lights[lightGrid[base + 1u + i]];
		total += OneLightAt( l, p, n, maxShadowed, ShadowMaskOfLight( l.flags ), traced );	// Code Modification - Quake 4 Vulkan: casters by light
	}
	return total;
}

// Code Modification - Glass Reflections: the same for a place that only glass rays see: the view's lights and the lights
// that don't reach into the view, shadowed by everything around it
vec3 MirroredLightingAt( vec3 p, vec3 n, uint maxShadowed ) {
	vec3 total = vec3( 0.0 );
	uint traced = 0u;
	int cell = LightGridCell( p );
	if ( cell >= 0 ) {
		uint base = uint( cell ) * ( gc.gridParams.y + 1u );
		uint count = lightGrid[base];
		for ( uint i = 0u; i < count; i++ ) {
			Light l = lights[lightGrid[base + 1u + i]];
			uint mask = ShadowMaskOfLight( l.flags );
			total += OneLightAt( l, p, n, maxShadowed, mask == RT_MASK_SHADOW ? RT_MASK_SHADOW | RT_MASK_GLASS_SHADOW : mask, traced );
		}
	}
	for ( uint i = 0u; i < lc.options.w; i++ ) {
		total += OneLightAt( lights[lc.counts.x + i], p, n, maxShadowed, RT_MASK_SHADOW | RT_MASK_GLASS_SHADOW, traced );
	}
	return total;
}
// End of Code Modification - Glass Reflections

// Code Modification - Lumen GI: the same with a better use of the shadow rays. The loops above trace the first lights of
// the list and drop the rest, so in a room with five lamps the one next to the wall could be the one that is missing.
// Here the brightest maxShadowed - 1 get their rays; the last ray goes to one of the others, picked at random by
// brightness and weighted by how unlikely the pick was, which on average is the light of all of them. Reads the
// lights of the surroundings too. pick: a random number.
const uint GI_BEST_LIGHTS = 8u;

vec3 BestLightingAt( vec3 p, vec3 n, uint maxShadowed, float pick ) {
	int cell = LightGridCell( p );
	if ( cell < 0 ) {
		return vec3( 0.0 );
	}
	uint base = uint( cell ) * ( gc.gridParams.y + 1u );
	uint viewCount = lightGrid[base];
	uint count = viewCount + ( gc.gridParams.w > 0u ? lightGrid[GridWorldCount( uint( cell ) )] : 0u );
	uint budget = clamp( maxShadowed, 1u, GI_BEST_LIGHTS );
	vec4 kept[GI_BEST_LIGHTS];		// a: brightness
	uint keptLight[GI_BEST_LIGHTS];
	uint numKept = 0u;
	vec3 total = vec3( 0.0 );
	float otherSum = 0.0;
	vec4 picked = vec4( 0.0 );
	uint pickedLight = 0u;
	for ( uint i = 0u; i < count; i++ ) {
		uint li = i < viewCount ? lightGrid[base + 1u + i] : lightGrid[base + gc.gridParams.y - ( i - viewCount )];
		Light l = lights[li];
		vec3 light = ToLinear( LightColorAt( l, p ) );	// Code Modification - Linear Light
		if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
			continue;
		}
		if ( ( l.flags & LIGHT_AMBIENT ) != 0u ) {
			total += light;
			continue;
		}
		float nl = dot( n, normalize( l.origin.xyz - p ) );
		if ( nl <= 0.0 ) {
			continue;
		}
		light *= nl;
		if ( ( l.flags & LIGHT_NO_SHADOWS ) != 0u || ( lc.options.x & LIGHTING_SHADOWS ) == 0u ) {
			total += light;
			continue;
		}
		vec4 candidate = vec4( light, max( light.r, max( light.g, light.b ) ) );
		if ( numKept < budget ) {
			kept[numKept] = candidate;
			keptLight[numKept] = li;
			numKept++;
			continue;
		}
		uint weakest = 0u;
		for ( uint k = 1u; k < numKept; k++ ) {
			weakest = kept[k].w < kept[weakest].w ? k : weakest;
		}
		if ( candidate.w > kept[weakest].w ) {
			vec4 swapColor = kept[weakest];
			uint swapLight = keptLight[weakest];
			kept[weakest] = candidate;
			keptLight[weakest] = li;
			candidate = swapColor;
			li = swapLight;
		}
		otherSum += candidate.w;
		float chance = candidate.w / otherSum;
		if ( pick < chance ) {
			picked = candidate;
			pickedLight = li;
			pick /= chance;
		} else {
			pick = ( pick - chance ) / max( 1.0 - chance, 1e-6 );
		}
	}
	if ( otherSum > 0.0 ) {
		// one light more than rays: the weakest kept one shares the last ray with the others
		uint weakest = 0u;
		for ( uint k = 1u; k < numKept; k++ ) {
			weakest = kept[k].w < kept[weakest].w ? k : weakest;
		}
		otherSum += kept[weakest].w;
		if ( pick >= kept[weakest].w / otherSum ) {
			kept[weakest] = picked;
			keptLight[weakest] = pickedLight;
		}
		kept[weakest].rgb *= otherSum / max( kept[weakest].w, 1e-6 );
	}
	for ( uint k = 0u; k < numKept; k++ ) {
		uint mask = ShadowMaskOfLight( lights[keptLight[k]].flags );
		total += kept[k].rgb * TraceShadowMask( p, lights[keptLight[k]].origin.xyz, mask == RT_MASK_SHADOW ? gc.cacheParams3.w : mask );
	}
	return total;
}
// End of Code Modification - Lumen GI
// End of Code Modification - Vulkan Renderer Stage 7
