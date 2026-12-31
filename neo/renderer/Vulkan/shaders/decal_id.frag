// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// The level's own decals as numbers, one byte per pixel and layer (../vk_level_decals.cpp). Reads no textures: where the decal is
// transparent decals_level.comp finds out, and decals that lie on top of each other are in different layers (LevelDecals.cpp).
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"
#include "decal_surface.glsl"

layout( location = 2 ) in vec3 inNormal;
layout( location = 5 ) in vec3 inWorld;

layout( location = 0 ) out uvec4 outNumber;	// the pipeline writes one of them

void main() {
	if ( !DecalOnSurface( gl_FragCoord, inWorld, inNormal ) ) {
		discard;
	}
	outNumber = uvec4( parms.join );
}
