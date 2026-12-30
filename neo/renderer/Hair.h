// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __HAIR_H__
#define __HAIR_H__

/*
===============================================================================

	Real hair: layers of narrow strips with strands painted on them, over the painted hair of a head.

	The strips are a model of their own beside the head, <head>_hair.md5mesh, so the head itself, its animations and its skins
	stay as they are. idRenderModelMD5::LoadHair adds them to the head as further meshes. Their joints are found by name.
	The material keyword "hair" makes a surface hair: it is lit as strands (Vulkan/shaders/hair_surface.glsl). "hairOn" and "hairWith"
	say how it follows the skin of its head, see idMaterial::HairFor().

	Cost of one head: 4000 to 20000 triangles, all heads share two textures. On screen a pixel of hair costs about as much as one of
	skin, and its shadow rays look at the strips' alpha. Without hair files or with r_hair 0 there is no work at all.

===============================================================================
*/

// true if the hair of this entity must come or go, its snapshot is out of date then
bool	R_Hair_Update( idRenderEntityLocal *def );

// for the next InstantiateDynamicModel()
void	R_Hair_Show( bool show );
bool	R_Hair_IsShown( void );

#endif /* !__HAIR_H__ */
