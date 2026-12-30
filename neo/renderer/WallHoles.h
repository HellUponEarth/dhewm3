/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __WALLHOLES_H__
#define __WALLHOLES_H__

/*
===============================================================================

	Holes and dents in the walls of a level.

	A hole changes real triangles, so everything that draws or traces the
	level sees it without knowing about holes. Only the triangles that it
	touches are cut, the rest of their surface is copied as it is. The inside
	of the hole is a small model of its own.

	Metal bends before it tears. Its triangles are cut along a grid, and the
	corners move the way the game's bend lattice moved.

	Doors, lifts, props and whatever else isn't part of the level get a copy of
	their model, which is changed in its own space.

	The modelled panels that stand in front of flat walls (WallPanels.h) and
	the insides of older holes are cut the same way.

	Only what is drawn changes. Collision, the AI's paths and what a bullet
	does at a hole are the game's business.

===============================================================================
*/

#include "renderer/RenderWorld.h"

class idRenderWorldLocal;
class idRenderModelStatic;
class idRenderEntityLocal;

const int MAX_HOLE_PORTALS = 128;	// holes between two areas of a level, the others are drawn as craters

class idWallHoles {
public:
								idWallHoles( void );

	// cut at the start of the next frames, when nothing is drawn, a few at a time
	void						Queue( const wallHole_t &hole ) { pending.Append( hole ); }
	void						CutPending( idRenderWorldLocal *world );

	// for something that isn't part of the level, see idRenderWorld::OwnModel()
	idRenderModel *				OwnModel( idRenderModel *model );

	// Gives the level back its walls. The entities of the world must be gone.
	void						Restore( idRenderWorldLocal *world );

	int							NumPortals( void ) const { return numPortals; }

private:
	typedef struct {
		idRenderModelStatic *	model;
		int						surface;
		srfTriangles_t *		geometry;		// as the level has it
	} original_t;

	typedef struct {
		const idRenderModel *	from;
		idRenderModelStatic *	model;
	} copy_t;

	idList<original_t>			originals;
	idList<idRenderModelStatic *>	models;		// insides of holes, and panels that got a hole
	idList<copy_t>				empty;			// copies for entities that have no surfaces yet
	idList<wallHole_t>			pending;
	int							numPortals;

	// false = nothing was there to cut
	bool						Cut( idRenderWorldLocal *world, const wallHole_t &hole );
	void						Bend( idRenderWorldLocal *world, const wallHole_t &hole );
	void						CutModel( const wallHole_t &hole );
	void						FillCopies( void );
	void						Exchange( idRenderEntityLocal *def, int surface, srfTriangles_t *with );
	void						KeepOriginal( idRenderModelStatic *model, int surface );
	idRenderModelStatic *		OwnPanel( idRenderEntityLocal *def );
	void						AddLining( idRenderWorldLocal *world, srfTriangles_t *tri, const idMaterial *material, int area );
	bool						AddPortal( idRenderWorldLocal *world, const idWinding &w, int front, int back );
};

#endif /* !__WALLHOLES_H__ */
