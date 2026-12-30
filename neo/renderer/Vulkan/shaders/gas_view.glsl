// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// reading the shaded bricks from a world position (the ray march, the fog grid, the
// smoke's shadow on the level). Needs gas_common.glsl.
layout( set = 0, binding = 53 ) uniform texture3D gasShaded;	// rgb: scattered light, a: extinction, per world unit
layout( set = 0, binding = 54 ) uniform texture3D gasHeat;

/*
====================
GasShadedUV
====================
*/
vec3 GasShadedUV( uint slot, ivec3 block, vec3 cells ) {
	return ( vec3( GasBrick( slot ) * 10 + 1 ) + cells - vec3( block * 8 ) ) * vec3( gas.atlas.w, gas.atlas.w, gas.atlas2.x );
}

/*
====================
GasBlockExit

	Distance along dir (world units) to where the ray leaves the block
====================
*/
float GasBlockExit( vec3 p, vec3 invDir, ivec3 block, float blockSize ) {
	vec3 lo = ( vec3( block ) * blockSize - p ) * invDir;
	vec3 hi = ( vec3( block + 1 ) * blockSize - p ) * invDir;
	vec3 t = max( lo, hi );
	return min( t.x, min( t.y, t.z ) );
}
