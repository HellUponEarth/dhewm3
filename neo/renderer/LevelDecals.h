/*
===========================================================================

Doom 3 GPL Source Code

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#ifndef __LEVELDECALS_H__
#define __LEVELDECALS_H__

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
} levelDecalPiece_t;

class idLevelDecals {
public:
	void						Clear( void );
	// models: one for each area
	void						Build( const idList<const idRenderModel *> &models );
	// the pieces of a surface in the order of its indexes, NULL = none of the level's
	const levelDecalPiece_t *	Find( const srfTriangles_t *tri, int &numPieces ) const;
	void						PrintStats( void ) const;

private:
	typedef struct {
		const srfTriangles_t *	tri;
		int						numIndexes;
		int						firstPiece;
		int						numPieces;
	} surface_t;

	void						AddSurface( const srfTriangles_t *tri, bool numbers );
	static int					Key( const srfTriangles_t *tri ) { return (int)( (size_t)tri >> 5 ); }

	idList<surface_t>			surfaces;
	idHashIndex					hash;
	idList<levelDecalPiece_t>	pieces;
};

// Many decals are far from the proportions of their picture, which turns round drops of blood into stripes. A material can
// have versions of its picture for other proportions, named after them: textures/decals/splat6_1x2, _1x1, _2x1 and so on
// (width x height on the wall, 1x8 to 8x1; tools/d3r/blood.py makes them). Adds the surface to the model with the version that
// fits each of its decals best, and frees its geometry. False = there are none, and the surface is left alone.
bool R_AddDecalShapes( const modelSurface_t &surf, idRenderModel *model );

#endif /* !__LEVELDECALS_H__ */
