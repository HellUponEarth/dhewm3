/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __LEVELDECALS_H__
#define __LEVELDECALS_H__

#include "renderer/DecalVolumes.h"

/*
===============================================================================

	Level decals: the grime, edge wear and signs that the mapper put on the
	walls.

	They never move, so all that a pixel has to know is which one lies on it:
	one byte (Vulkan/vk_level_decals.cpp). A number stands for a piece, a flat
	run of triangles with one way of laying its texture out, whose texture
	coordinates are therefore two dot products with the position. The pieces
	are found once, when the level is loaded.

	Where decals lie on top of each other each has a byte of its own, up to
	four deep. The ones above that are drawn as meshes, and so are curved ones
	and whatever covers them.

	The rays of the bounce light and the reflections have no pixel. For them
	each flat piece is a box as well, like those of DecalVolumes.h.

===============================================================================
*/

const int LEVEL_DECAL_LAYERS = 4;	// bytes of a pixel, decals_level.comp

typedef struct {
	int			firstIndex;
	int			numIndexes;
	int			layer;			// which byte its number goes into, -1 = always a mesh
	idBounds	bounds;
	float		s[4], t[4];		// dot( row, vec4( position, 1 ) ), world space
	float		plane[4];		// the normal points out of the wall
	bool		flat;			// s, t and plane hold for all of it
	idVec2		st[2];			// smallest and largest texture coordinates
} levelDecalPiece_t;

/*
===============================================================================

	idLevelDecals

	All level decals of a map, and the list of flat pieces that stands for them.

===============================================================================
*/

class idLevelDecals {
public:
	void						Clear( void );
	// models: one for each area
	void						Build( const idList<const idRenderModel *> &models );
	// the pieces of a surface in the order of its indexes, NULL = none of the level's
	const levelDecalPiece_t *	Find( const srfTriangles_t *tri, int &numPieces ) const;
	void						PrintStats( void ) const;

	// The boxes for the rays. They are all there is until the next level, which has another id. The materials are counted
	// from the end of the table that both kinds of boxes share: the first one is MAX_DECAL_MATERIALS - 1.
	uint32_t					RayId( void ) const { return rayId; }
	const idList<decalVolume_t> &	RayVolumes( void ) const { return rayVolumes; }
	const idList<decalBox_t> &	RayBoxes( void ) const { return rayBoxes; }
	const idList<const idMaterial *> &	RayMaterials( void ) const { return rayMaterials; }

private:
	typedef struct {
		const srfTriangles_t *	tri;
		const idMaterial *		material;
		int						numIndexes;
		int						firstPiece;
		int						numPieces;
	} surface_t;

	idList<surface_t>			surfaces;
	idHashIndex					hash;
	idList<levelDecalPiece_t>	pieces;

	uint32_t					rayId = 0;
	idList<decalVolume_t>		rayVolumes;
	idList<decalBox_t>			rayBoxes;	// the same indexes
	idList<const idMaterial *>	rayMaterials;

	void						AddSurface( const modelSurface_t *surf, bool numbers );
	void						AddRayVolumes( void );
	static int					Key( const srfTriangles_t *tri ) { return (int)( (size_t)tri >> 5 ); }
};

// Many decals are far from the proportions of their picture, which turns round drops of blood into stripes. A material can
// have versions of its picture for other proportions, named after them: textures/decals/splat6_1x2, _1x1, _2x1 and so on
// (width x height on the wall, 1x8 to 8x1; tools/d3r/blood.py makes them). Adds the surface to the model with the version that
// fits each of its decals best, and frees its geometry. False = there are none, and the surface is left alone.
bool R_AddDecalShapes( const modelSurface_t &surf, idRenderModel *model );

// One surface holds all decals of a material in a room. Gives the vertexes of each decal the same number, that of one of them.
void R_NumberDecals( const srfTriangles_t *tri, idList<int> &decalOfVertex );

#endif /* !__LEVELDECALS_H__ */
