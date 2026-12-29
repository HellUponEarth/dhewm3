// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the depth of field and god ray passes read
// of the view's visibility buffer: its cluster list and instances, to tell the first person weapon apart
// (it has its own depth range and field of view, so its view distance says nothing about the lens focus).
#include "scene.glsl"

layout( set = 0, binding = 2 ) uniform utexture2D ids;		// render resolution
layout( std430, set = 0, binding = 3 ) readonly buffer Clusters { Cluster clusters[]; };
layout( std430, set = 0, binding = 4 ) readonly buffer Instances { Instance instances[]; };

/*
====================
IsWeaponPixel
====================
*/
bool IsWeaponPixel( uint id ) {
	if ( id == VIS_EMPTY ) {
		return false;
	}
	return ( instances[clusters[id >> VIS_TRI_BITS].instance].flags & INSTANCE_WEAPON ) != 0u;
}

/*
====================
SceneRenderPixel

	Render resolution pixel of an output uv of the view (the scene is in the corner at render resolution)
====================
*/
ivec2 SceneRenderPixel( vec2 u ) {
	return clamp( ivec2( u * vec2( pc.sceneRect.zw ) ), ivec2( 0 ), pc.sceneRect.zw - 1 );
}
