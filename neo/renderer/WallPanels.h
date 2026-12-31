/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __WALLPANELS_H__
#define __WALLPANELS_H__

// levels are flat walls with pictures of machinery on them. A modelled version of a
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
//		ceiling	1						// optional, only on ceilings, not on walls and floors
//		lettering	1					// optional, stays readable where a level shows the picture mirrored
//		bend	1						// optional, also on curved surfaces such as pipes and arches, see below
//		step	1						// for the treads of stairs, see below
//	}
//
//	textures/object/fanspin {
//		model	models/mapobjects/d3r/fan_blades.lwo
//		size	22 22
//		spin	60						// optional, degrees per second around the x axis through the middle of the picture
//		light	lights/d3r/fan_light	// optional, the material of a light of the level that shines out from behind the panel
//		shafts	0.004					// optional, how much of that light the air scatters per unit, see r_vkFogDensity
//	}
//
// A turning panel is never cut to the shape of its wall. Its light and shafts work through the shadows it casts, so the shafts
// turn with it. The shafts are the light's own: the fog of the rest of the level stays as thin as it is.
// A panel with a light only replaces pictures of about its own size.
//
// The model's x axis points out of the wall (0 = the wall's surface), y runs along the picture's width from its left
// edge at 0 and z is its height, 0 at the bottom. The rim of a recessed panel has to lie at x = 0, or there would be gaps to the
// walls next to it.
//
// With "bend" the panel follows the picture around a curve: its y and z run along the surface and x stands on it everywhere. The
// engine splits large plates, the model needs no extra edges for it. Every shape of a curve gets a model of its own, only pieces of
// the same pipe share one, so such panels have to be light.
//
// With "pipe <radius> <smallest> <largest>" the model is a joint that sits around a pipe, once for every length of its
// picture. Its z axis runs along the pipe, which has the given radius in the model and between smallest and largest in the level:
//
//	textures/object/tecpipe3grn {
//		model	models/mapobjects/d3r/pipe_joint.lwo
//		pipe	10 4 24
//	}
//
// A block with a level's name puts one model at one spot, for furniture that is part of the level. Opaque triangles that lie
// completely inside the "clear" box (lowest corner, highest corner) are taken away, and the model only appears if there were some,
// so an edited level keeps what it has. With "entity" the spot and the box are in that entity's own space:
//
//	maps/game/mars_city1 {
//		model	models/mapobjects/d3r/desk_body.lwo
//		origin	-1058 -1200 132
//		angle	90						// optional, turns it counter-clockwise seen from above
//		clear	-1121 -1223 132  -995 -1177 168
//		entity	func_static_1			// optional
//	}
//
// With "step" the model lies on the steps of stairs that have this picture on top: x points up (0 = the step's surface), y runs
// along the step and z from its front edge to its back, size is its width and depth. A picture can have several of these blocks
// for steps of different sizes, the one that fits best is taken. Only tops with a next step above or below count as steps, the
// picture may have an ordinary block for walls as well.

#include "idlib/containers/List.h"
#include "idlib/math/Matrix.h"

class idRenderModel;
class idRenderWorld;
class idDeclSkin;
class idMaterial;
struct srfTriangles_s;

typedef struct wallPanel_s {
							// "= {}" alone is not enough: the vectors' own constructors leave them unset. GCC and Clang clear the
							// memory first, Visual C++ does not, and size is only set for panels in flat walls. A bent panel got
							// whatever was on the stack and was squeezed flat by R_WallPanels_FitThinWalls().
							wallPanel_s( void );

	idRenderModel *			model;		// scaled copy for this size, shared by all panels of the size
	const idDeclSkin *		skin;
	int						area;
	idVec3					origin;
	idMat3					axis;
	float					spin;		// degrees per second, 0 = stands still
	idVec3					middle;		// of the picture, what it turns around
	float					radius;		// half of the picture's smaller side
	const idMaterial *		light;		// for the light behind it, NULL = as in the level
	float					shafts;
	idVec2					size;		// of the picture, 0 for joints and steps
} wallPanel_t;

ID_INLINE wallPanel_s::wallPanel_s( void ) {
	model = NULL;
	skin = NULL;
	area = 0;
	origin.Zero();
	axis.Zero();
	spin = 0.0f;
	middle.Zero();
	radius = 0.0f;
	light = NULL;
	shafts = 0.0f;
	size.Zero();
}

// true if panels are wanted, call before a level's models are parsed
bool	R_WallPanels_BeginMap( const char *mapName );
// Cuts the covered parts out of tri and appends their panels. tri is NULL afterwards if nothing of it is left. New
// models are appended to models, which owns them. With entityModel the panels become surfaces of that model instead.
void	R_WallPanels_Replace( const idMaterial *material, srfTriangles_s *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel = NULL );
// Moves the thin pictures of an area (signs, stains, rings around pipes) out to the front of the panels behind them. Call it once
// the whole area has been parsed, before the model is finished.
void	R_WallPanels_LiftDecals( idRenderModel *model, int area, const idList<wallPanel_t> &panels );
// Makes panels shallower where their wall is thinner than they are deep, or they would stick out on its other side. Call it once
// the level's areas and nodes have been read, before the next one.
void	R_WallPanels_FitThinWalls( const idRenderWorld &world, idList<wallPanel_t> &panels, idList<idRenderModel *> &models );
// Closes the recesses that run out of a panel where its wall ends, or one could look past the panel into the void. Call it once the
// level's areas and nodes have been read. An area's strips become one more panel.
void	R_WallPanels_CloseEnds( const idRenderWorld &world, idList<wallPanel_t> &panels, idList<idRenderModel *> &models );
// where a turning panel is at a time of the game in milliseconds
void	R_WallPanels_Turned( const wallPanel_t &panel, int time, idVec3 &origin, idMat3 &axis );
// the panel whose light this is, NULL if there is none
const wallPanel_t *R_WallPanels_OfLight( const idList<wallPanel_t> &panels, const idVec3 &lightOrigin );
void	R_WallPanels_EndMap( const idList<wallPanel_t> &panels );

#endif /* !__WALLPANELS_H__ */
