/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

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

#ifndef __BLENDLAYERS_H__
#define __BLENDLAYERS_H__

// Code Modification - Blend Layers: the painted weight volume of blend materials (tr_blendlayers.cpp),
// shared by the renderer and the level editor's paint tool.

#include "idlib/bv/Bounds.h"
#include "idlib/containers/List.h"
#include "idlib/Str.h"

#define BLEND_PAINT_FILE_EXT		".blendpaint"
const int BLEND_PAINT_MAX_CELLS =	128;		// per axis (8 MB of RGBA8 at most)

// RGBA8 cells, x fastest then y then z; cell (x,y,z) covers
// bounds[0] + ( x .. x + 1, y .. y + 1, z .. z + 1 ) * ( bounds[1] - bounds[0] ) / size.
// R, G, B = weight of blend layer 1, 2, 3, A = wetness.
struct blendPaintVolume_t {
	idBounds		bounds;
	int				size[3];
	idList<byte>	texels;
};

idStr	R_BlendLayers_FileForMap( const char *mapName );		// maps/foo.map -> maps/foo.blendpaint
bool	R_BlendLayers_VolumeIsValid( const blendPaintVolume_t &vol );
bool	R_BlendLayers_ReadFile( const char *fileName, blendPaintVolume_t &vol );
bool	R_BlendLayers_WriteFile( const char *fileName, const blendPaintVolume_t &vol, const char *basePath = "fs_savepath" );

// the volume the renderer draws with (one at a time; a map load replaces it)
void	R_BlendLayers_SetVolume( const blendPaintVolume_t *vol );	// NULL = no painting
void	R_BlendLayers_UpdateVolume( const blendPaintVolume_t &vol, const int mins[3], const int maxs[3] );
void	R_BlendLayers_LoadMapVolume( const char *mapName );
// End of Code Modification - Blend Layers

// Code Modification - Vulkan Renderer Stage 12: blend layers in the Vulkan material pass
struct drawSurf_s;
const blendPaintVolume_t *	R_BlendLayers_ActiveVolume( int *generation );	// NULL: r_blendLayers off or no painting
bool	R_BlendLayers_SurfaceInVolume( const struct drawSurf_s *surf );
// End of Code Modification - Vulkan Renderer Stage 12

#endif /* !__BLENDLAYERS_H__ */
