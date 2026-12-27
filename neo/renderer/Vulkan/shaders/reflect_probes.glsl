// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Glass Reflections: the lookup in the reflection probes, moved here unchanged from
// reflect_trace.comp. Needs gi_common.glsl with the volumes, reflect_common.glsl, probeCubes (binding 26),
// probeInfos (27), samplers and TRILINEAR_CLAMP.

// probes around p (trilinear, DDGI style weights), rescaled to the GI at p; false without a valid probe
bool SampleProbes( vec3 p, vec3 n, vec3 v, vec3 dir, float roughness, out vec3 color ) {
	float spacing = rc.probeParams.x;
	vec3 grid = p / spacing;
	ivec3 base = ivec3( floor( grid ) );
	vec3 f = grid - vec3( base );
	ivec3 lo = rc.probeOrigin.xyz;
	ivec3 hi = lo + rc.probeDims.xyz;
	float lod = roughness * float( rc.probeDims.w - 1 );
	vec3 sum = vec3( 0.0 );
	float average = 0.0;
	float weightSum = 0.0;
	for ( int i = 0; i < 8; i++ ) {
		ivec3 offset = ivec3( i & 1, ( i >> 1 ) & 1, ( i >> 2 ) & 1 );
		ivec3 cell = base + offset;
		if ( any( lessThan( cell, lo ) ) || any( greaterThanEqual( cell, hi ) ) ) {
			continue;
		}
		uint slot = ProbeGridSlot( cell );
		ProbeInfo info = probeInfos[slot];
		if ( info.cell.xyz != cell || ( uint( info.cell.w ) & PROBE_STATE_VALID ) == 0u ) {
			continue;
		}
		vec3 toProbe = vec3( cell ) * spacing - p;
		float len = length( toProbe );
		float wrap = ( ( len > 1e-3 ? dot( toProbe / len, n ) : 1.0 ) + 1.0 ) * 0.5;
		vec3 tri = mix( 1.0 - f, f, vec3( offset ) );
		float weight = ( wrap * wrap + 0.2 ) * tri.x * tri.y * tri.z;
		if ( weight <= 1e-6 ) {
			continue;
		}
		sum += textureLod( samplerCubeArray( probeCubes, samplers[TRILINEAR_CLAMP] ), vec4( dir, float( slot ) ), lod ).rgb * weight;
		average += info.average.a * weight;
		weightSum += weight;
	}
	if ( weightSum <= 1e-6 ) {
		return false;
	}
	color = sum / weightSum;
	if ( ( rc.traceParams.w & REFL_VOLUMES ) != 0u ) {
		// the probe saw the light where it is; the pixel's own indirect light says how bright it is here
		float here = Luminance( SampleIrradianceVolumes( p, n, v ) );
		float there = average / weightSum;
		color *= clamp( here / max( there, 1e-4 ), rc.probeParams.y, rc.probeParams.z );
	}
	return true;
}
// End of Code Modification - Glass Reflections
