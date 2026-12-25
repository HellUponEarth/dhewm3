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
		vec3 light = LightColorAt( l, p );
		if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
			continue;
		}
		if ( ( l.flags & LIGHT_AMBIENT ) != 0u ) {
			total += light;
			continue;
		}
		vec3 ld = normalize( l.origin.xyz - p );
		float nl = dot( n, ld );
		if ( nl <= 0.0 ) {
			continue;
		}
		light *= nl;
		if ( ( l.flags & LIGHT_NO_SHADOWS ) == 0u && ( lc.options.x & LIGHTING_SHADOWS ) != 0u ) {
			if ( traced >= maxShadowed ) {
				continue;	// unshadowed light would leak through walls: leave it out instead
			}
			traced++;
			light *= TraceShadowMask( p, l.origin.xyz, ShadowMaskOfLight( l.flags ) );	// Code Modification - Quake 4 Vulkan: casters by light
		}
		total += light;
	}
	return total;
}
// End of Code Modification - Vulkan Renderer Stage 7
