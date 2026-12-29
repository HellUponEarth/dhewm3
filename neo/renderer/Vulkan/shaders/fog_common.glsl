// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the froxel grid of the volumetric fog (Wronski 2014). Froxels
// follow the view's pixels in x and y and are spaced exponentially in view distance between fogParams.z
// (near) and fogParams.w (far), so close fog gets the most slices. Needs gi_common.glsl and
// lighting_common.glsl.

/*
====================
FroxelSliceDistance

	view distance of a slice coordinate (0 at near, fogGrid.z at far)
====================
*/
float FroxelSliceDistance( float slice ) {
	return gc.fogParams.z * pow( gc.fogParams.w / gc.fogParams.z, slice / float( gc.fogGrid.z ) );
}

/*
====================
FroxelSliceCoord

	slice coordinate of a view distance, 0..1 across the grid (texture coordinate)
====================
*/
float FroxelSliceCoord( float w ) {
	return log( max( w, gc.fogParams.z ) / gc.fogParams.z ) / log( gc.fogParams.w / gc.fogParams.z );
}

// A froxel nobody can see isn't lit; this extinction marks it, so the history doesn't take it for clear air.
const float FROXEL_HIDDEN = -1.0;

/*
====================
PhaseHG4Pi

	Henyey-Greenstein phase function times 4 pi: 1 for isotropic fog, so a fog of density d lit by a light of
	color c scatters d * c, the same units as a surface lit by that light
====================
*/
float PhaseHG4Pi( float cosTheta, float g ) {
	float g2 = g * g;
	return ( 1.0 - g2 ) / pow( max( 1.0 + g2 - 2.0 * g * cosTheta, 1e-4 ), 1.5 );
}
