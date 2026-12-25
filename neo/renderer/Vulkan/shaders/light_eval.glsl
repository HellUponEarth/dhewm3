// Code Modification - Vulkan Renderer Stage 7: Doom 3 lights at any world position, through the world light
// grid: what the radiance cache and the volumetric fog light with. The same light model as the deferred
// pass (projection image * falloff image * stage color), diffuse only. Needs gi_common.glsl, rt_shadow.glsl
// (SampleLod0, TraceShadow) and the light list.

layout( std430, set = 0, binding = 0 ) readonly buffer Lights { Light lights[]; };
layout( std430, set = 0, binding = 21 ) readonly buffer GridLights { uint lightGrid[]; };

// the light's color at p from its projection and falloff images, 0 outside its volume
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
	vec3 light = LightColorAt( l, p );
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
// End of Code Modification - Vulkan Renderer Stage 7
