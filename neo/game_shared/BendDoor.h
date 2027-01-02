/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_BENDDOOR_H__
#define __GAME_BENDDOOR_H__

#include "idlib/math/Quat.h"
#include "Entity.h"
#include "BendLattice.h"

/*
===============================================================================

	Bend Door

	The door a demon beats in. The original is an animation that jumps between four
	dents someone modelled. The animation still runs, it has the sounds and the timing,
	but what is drawn is the undamaged door on a lattice of metal, and the blows bend it.

	Which models can do this, where they are hit and when is in a table in BendDoor.cpp.

===============================================================================
*/

class idBendDoor {
public:
								idBendDoor( void );
								~idBendDoor( void );

								// NULL if the model isn't in the table. The undamaged pose is the first frame of the animation.
								// Reads the whole model, so call it while a level loads and not when the scene begins
	static idBendDoor *			Create( idAnimatedEntity *owner, const int anim );
								// the animation begins now. False if the door should not bend after all
	bool						Start( void );
								// until then the owner is drawn as always
	bool						IsStarted( void ) const { return started; }

	void						Think( void );
	void						Present( void );

	void						Save( idSaveGame *savefile ) const;
	static idBendDoor *			Restore( idRestoreGame *savefile, idAnimatedEntity *owner );

private:
	typedef struct bendVert_s {
		idVec3					xyz;
		idVec3					normal;
		idVec3					tangent;
		float					bitangentSign;
		idVec2					st;
	} bendVert_t;

	typedef struct bendSurface_s {
		const idMaterial *		material;
		int						grid;
		bool					rigid;				// screens and lamps don't bend, they go along
		idList<bendVert_t>		verts;
		idList<int>				indexes;
	} bendSurface_t;

	const struct bendModel_s *	type;
	idAnimatedEntity *			self;
	idList<idJointMat>			joints;				// the undamaged pose
	idList<bendSurface_t>		surfaces;
	idBendLattice				lattice;
	idBounds					bounds;
	bool						started;
	int							startTime;
	int							seed;				// of the places that are hit
	bool						asleep;
	bool						changed;

	renderEntity_t				renderEntity;
	qhandle_t					modelDefHandle;

	bool						Init( void );
	bool						LoadSurfaces( const char *fileName );
	void						Subdivide( bendSurface_t &surf ) const;
	void						SetTangents( bendSurface_t &surf ) const;
	void						BuildLattice( void );
	bool						SetPushers( const int time );
	void						UpdateModel( void );
	static void					BendVertsJob( void *data, int begin, int end );
	static bool					ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView );
};

#endif /* !__GAME_BENDDOOR_H__ */
