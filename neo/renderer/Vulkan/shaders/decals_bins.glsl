// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Bindings of the passes that sort the decals into blocks (decals_common.glsl).
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_samplerless_texture_functions : require
#include "scene.glsl"
#include "decals_common.glsl"

layout( set = 0, binding = 256, std140 ) uniform ViewBlock { ViewConstants view; };
layout( set = 0, binding = 257, std140 ) uniform DecalBlock { DecalConstants dc; };
layout( std430, set = 0, binding = 0 ) readonly buffer Volumes { DecalVolume volumes[]; };
layout( std430, set = 0, binding = 1 ) readonly buffer Boxes { DecalBox boxes[]; };
layout( std430, set = 0, binding = 2 ) readonly buffer Spaces { vec4 spaces[]; };	// three rows each
layout( set = 0, binding = 3 ) uniform texture2D hzb;

layout( std430, set = 0, binding = 384 ) buffer Blocks { uvec2 blocks[]; };		// first index, decals
layout( std430, set = 0, binding = 385 ) buffer Indexes { uint indexes[]; };
layout( std430, set = 0, binding = 386 ) buffer Pairs { uvec2 pairs[]; };		// block, decal
layout( std430, set = 0, binding = 387 ) buffer Active { uint activeBlocks[]; };
layout( std430, set = 0, binding = 388 ) buffer Counters {
	uint	numPairs, numIndexes, numActive, pad;
	uvec4	fillArgs, sortArgs;
};

layout( push_constant ) uniform Parms {
	uint	worldGrid;		// 1 = the cubes around the camera
	uint	numBlocks;
	uint	limit;			// decals per block
	uint	pad;
} parms;

const uint NO_ROOM = 0xffffffffu;
