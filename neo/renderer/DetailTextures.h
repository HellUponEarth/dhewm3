// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __DETAILTEXTURES_H__
#define __DETAILTEXTURES_H__

/*
===============================================================================

	Detail textures: a second, much finer picture that repeats over a surface and shows only when the eye is so close
	that the surface's own texture runs out of texels. It carries what a material looks like at arm's length: the
	scratches of metal, the pores of concrete and skin, the weave of cloth.

	The engine makes one picture per kind of material at startup (no game data, nothing to ship). A material gets its
	kind from the keyword "detailKind", else from its surface type and name (VK_MaterialLook in vk_scene.cpp), and may
	bring a picture of its own with "detailMap".

	Layout of a detail picture, built-in or an artist's:
		R, G	tilt of the surface normal along s and t, 128 = flat (a tangent space normal map without its blue)
		B		shade the base colour is multiplied by, 128 = unchanged
		A		roughness offset, 128 = unchanged

	New kind:		a row in detailKinds[] (DetailTextures.cpp), a case in Detail_Height and a value in detailKind_t
	Drawing:		shaders/detail_surface.glsl, r_vkDetail

===============================================================================
*/

typedef enum {
	DETAIL_NONE,
	DETAIL_METAL,		// fine scratches in all directions, a few pits
	DETAIL_STONE,		// concrete: grains and pores
	DETAIL_ROCK,		// rough, cracked
	DETAIL_SKIN,		// creases between small cells, pores
	DETAIL_CLOTH,		// woven threads
	DETAIL_PLASTIC,		// paint and plastic: orange peel
	DETAIL_WOOD,		// grain
	DETAIL_NUM_KINDS
} detailKind_t;

const int DETAIL_AUTOMATIC = -1;	// idMaterial::GetDetailKind(): no "detailKind" keyword, the renderer picks

typedef struct {
	const char *	name;			// of the "detailKind" keyword
	float			size;			// units of the world one repeat covers
	float			normal;			// how strongly it tilts the normal, shades the colour and changes the roughness
	float			shade;
	float			roughness;
} detailKindInfo_t;

void						R_InitDetailImages( void );							// makes the built-in pictures; idImageManager::Init
idImage *					R_DetailImage( detailKind_t kind );					// NULL for DETAIL_NONE
const detailKindInfo_t &	R_DetailKindInfo( detailKind_t kind );
int							R_DetailKindForName( const char *name );			// "metal" ...; "none" = DETAIL_NONE; unknown = DETAIL_AUTOMATIC

// writes a kind's picture, size x size RGBA; the cloud test and R_InitDetailImages use it
void						R_GenerateDetailPicture( detailKind_t kind, byte *pic, int size );

#endif /* !__DETAILTEXTURES_H__ */
