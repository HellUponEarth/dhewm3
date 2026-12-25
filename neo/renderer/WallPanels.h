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

#ifndef __WALLPANELS_H__
#define __WALLPANELS_H__

// Code Modification - Wall Panels: levels are flat walls with pictures of machinery on them. A modelled version of a
// picture can take its place, cut to shape where a wall shows only a part of the picture. Only what is drawn changes: the level
// files, collision, visibility and the AI's paths are not touched.
//
// wallpanels/*.txt in the game folder or a mod:
//
//	textures/enpro/enwall13b {
//		model	models/mapobjects/d3r/enwall13.lwo
//		skin	skins/d3r/enwall13b		// optional, other colours of the same model
//		size	40 160					// optional, width and height the model was made for
//		entities	1					// optional, also on lights, doors and other entities made of brushes
//	}
//
// The model's x axis points out of the wall (0 = the wall's surface), y runs along the picture's width from its left
// edge at 0 and z is its height, 0 at the bottom. The rim of a recessed panel has to lie at x = 0, or there would be gaps to the
// walls next to it.

#include "idlib/containers/List.h"
#include "idlib/math/Matrix.h"

class idRenderModel;
class idDeclSkin;
class idMaterial;
struct srfTriangles_s;

typedef struct wallPanel_s {
	idRenderModel *			model;		// scaled copy for this size, shared by all panels of the size
	const idDeclSkin *		skin;
	int						area;
	idVec3					origin;
	idMat3					axis;
} wallPanel_t;

// true if panels are wanted, call before a level's models are parsed
bool	R_WallPanels_BeginMap( void );
// Cuts the covered parts out of tri and appends their panels. tri is NULL afterwards if nothing of it is left. New
// models are appended to models, which owns them. With entityModel the panels become surfaces of that model instead.
void	R_WallPanels_Replace( const idMaterial *material, srfTriangles_s *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel = NULL );
void	R_WallPanels_EndMap( const idList<wallPanel_t> &panels );
// End of Code Modification - Wall Panels

#endif /* !__WALLPANELS_H__ */
