/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __CAUSTICS_H__
#define __CAUSTICS_H__

/*
===============================================================================

	Light ripples (caustics): the moving net of light that water throws onto
	the walls above it and the floor below it, the net of bright lines that
	the uneven glass of a window leaves on what is behind it, the patch of
	light that it mirrors onto what is in front of it, and the bright line
	behind a glass tube or tank.

	Tracing that light is expensive (see docs/Caustics.md), so normal play
	works it out instead. A liquid surface or a pane is one flat rectangle
	here. For a point that a lamp lights, the shader finds where the ray from
	the lamp crossed the rectangle, or where the rectangle mirrored it, and
	asks how much the waves of the surface gather or spread the light there
	(Vulkan/shaders/caustics.glsl).

	This file is the front end: a few times a second it looks through the
	entities around the viewer for liquids and panes, the ones behind the
	viewer too, and hands each view the nearest ones.
	Vulkan/vk_caustics.cpp turns them into what the shader reads.

	Start here to change which surfaces make ripples; to change how the
	ripples look, start at CausticFocus() in caustics.glsl.

	r_vkCaustics 0 turns it all off.

===============================================================================
*/

const int CAUSTICS_MAX_SURFACES	= 12;	// of one view. Mirrored in shaders/caustics_common.glsl
const int CAUSTICS_WAVES		= 8;	// wave trains of a surface. Mirrored in shaders/caustics.glsl

typedef enum {
	CAUSTIC_WATER,				// level, its waves move
	CAUSTIC_GLASS,				// any direction, its waves are in the pane
	CAUSTIC_TUBE				// a glass tube, tank or bell: a lens around a line. axis[2]: along it, extents[0]: the radius,
								// extents[1]: half its length
} causticType_t;

typedef struct {
	idVec3				center;
	idMat3				axis;			// [0], [1]: along the sides, [2]: the normal
	float				extents[2];		// half sizes along axis[0] and axis[1]
	causticType_t		type;
	float				whole;			// 1, or the share of a pane that is left once it is broken
} causticSurface_t;

// what a view gets, in frame memory
typedef struct causticsView_s {
	int					numSurfaces;
	float				phases[CAUSTICS_WAVES];	// of the water's wave trains now, 0 .. 2 pi
	causticSurface_t	surfaces[CAUSTICS_MAX_SURFACES];
} causticsView_t;

#endif /* !__CAUSTICS_H__ */
