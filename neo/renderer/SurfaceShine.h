// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __SURFACESHINE_H__
#define __SURFACESHINE_H__

/*
================================================================================================

	Brushed metal, lacquer and cloth

	A PBR material (pbrMap / pbrParms, r_pbr 1) has one kind of highlight: a round spot whose size is the roughness.
	These three catch the light in their own way, and a material says which of them it is:

		brushed		a lamp shows as a streak across the direction of the brushing
		lacquer		a small sharp highlight of the clear coat over the soft one of the paint below
		cloth		no spot, a soft sheen towards the edges

	This file only answers "which kind, and how much" for a material. The answer comes from, in this order:
		1. the material itself:		shine <kind> [first] [second]		(idMaterial::ParseMaterial)
		2. the .txt lists in shine/:	<kind> "<name with * and ?>" [first] [second]	one per line, the first match counts
		3. a few words in the material's name (shineWords in SurfaceShine.cpp)
	The kind "none" in 1 or 2 keeps a material out of what follows.

	The two numbers, both optional:
		brushed		how stretched the highlight is, 0 to 1		the angle of the brushing in the texture, 0 = along s, 90 = along t
		lacquer		strength of the coat, 0 to 1				roughness of the coat, 0 to 1
		cloth		strength of the sheen, 0 to 1				its tint: 0 = white, 1 = the color of the cloth

	The shading itself is in Vulkan/shaders/shine_gbuffer.glsl (what each texel gets of it) and shine_surface.glsl
	(the light). Start there to change how one of them looks; docs/SurfaceShine.md has the whole picture.

================================================================================================
*/

class idMaterial;
class idLexer;
class idStr;
class idCmdArgs;

typedef enum {
	SHINE_UNSET = -1,		// the material doesn't say: lists and names decide
	SHINE_NONE,
	SHINE_BRUSHED,			// these three are the kinds of shaders/shine_gbuffer.glsl
	SHINE_LACQUER,
	SHINE_CLOTH
} shineKind_t;

typedef struct {
	int		kind;			// shineKind_t
	float	first;
	float	second;
} shine_t;

// "<kind> [first] [second]" up to the end of the line, with the name pattern after the kind when a list is read.
// Numbers that are left out get the kind's usual ones. False and a warning for an unknown kind, false at the end of a list.
bool			R_Shine_Parse( idLexer &src, idStr *pattern, shine_t &shine );

// reads shine/*.txt again; at startup, with every level and by the command reloadShine. Main thread.
void			R_Shine_LoadLists( void );

// what the surface record of the back end holds (vkGpuSurface_t::shine), 0 = a plain surface or r_vkShine 0.
// Back end only: it remembers its answers.
unsigned int	R_Shine_Pack( const idMaterial *material );

void			R_ListShine_f( const idCmdArgs &args );
void			R_ReloadShine_f( const idCmdArgs &args );

#endif /* !__SURFACESHINE_H__ */
