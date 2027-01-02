// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the circle of confusion of the depth of field
// passes (post_dof_*.comp). Signed, in output pixels: negative in front of the focus, positive behind it.
// A thin lens's blur grows with |d - F| / d, the share of the way between the focus and the surface: twice
// the focus distance (or half of it) gives the largest blur at strength 1. Inside the in focus range around
// the focus nothing blurs, so a corridor's walls near the target stay sharp. The view weapon never blurs:
// its view distance comes from its own depth range, not from where it would be in the world.
#include "post_scene.glsl"

layout( set = 0, binding = 1 ) uniform texture2D viewDepth;	// render resolution
layout( std430, set = 0, binding = 5 ) readonly buffer Focus { vec4 focusState; };	// x: auto focus distance

/*
====================
FocusDistance
====================
*/
float FocusDistance() {
	return pc.dof.y > 0.0 ? pc.dof.y : max( focusState.x, 1.0 );
}

/*
====================
CircleOfConfusion
====================
*/
float CircleOfConfusion( ivec2 r ) {
	uint id = texelFetch( ids, r, 0 ).r;
	if ( IsWeaponPixel( id ) ) {
		return 0.0;
	}
	float w = texelFetch( viewDepth, r, 0 ).r;
	if ( id == VIS_EMPTY || w <= 0.0 ) {
		w = 1e6;	// nothing drawn (the void behind the sky): as far as can be
	}
	float f = FocusDistance();
	float delta = abs( w - f ) - pc.dof.z * 0.5;
	if ( delta <= 0.0 ) {
		return 0.0;
	}
	float coc = clamp( 2.0 * pc.dof.w * delta / w, 0.0, 1.0 ) * pc.dof2.x;
	return w < f ? -coc : coc;
}
