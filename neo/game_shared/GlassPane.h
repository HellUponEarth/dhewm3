/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_GLASSPANE_H__
#define __GAME_GLASSPANE_H__

#include "physics/Physics_RigidBody.h"
#include "physics/Physics_StaticMulti.h"
#include "GlassSheet.h"

/*
===============================================================================

	Glass Pane

	The glass of an idBrittleFracture once something has broken it. The entity still
	decides when glass may break, with which sound, and what that triggers. From the
	first blow on this class takes over: it turns blows into hits on the glass sheets,
	lets the cracks run over a few tics, drops what has come loose and keeps the
	collision models in step, so that shots, sight and sound go through the holes.

===============================================================================
*/

class idGlassPane {
public:
								idGlassPane( void );
								~idGlassPane( void );

								// takes the undamaged model of the entity apart. False if it isn't made of flat panes
	bool						Init( idEntity *owner, idPhysics_StaticMulti *ownerPhysics, const idRenderModel *model );
								// bullet mark from before the glass broke: s = x * plane, t = y * plane
	void						AddMark( const idVec3 &center, const idPlane &s, const idPlane &t );

								// These only take note. Whoever calls them may be walking a list of our collision models
	void						Push( idEntity *pusher, const int id, const idVec3 &point, const idVec3 &impulse );
	void						Touch( idEntity *other, const int id );

								// false once all the glass is gone
	bool						Think( void );
	bool						IsActive( void ) const { return active; }
	bool						IsChanged( void ) const { return changed; }
	const idBounds &			GetBounds( void ) const { return bounds; }
	void						AddSurfaces( idRenderModel *model, const float *shaderParms, const idMaterial *material, const idMaterial *markMaterial ) const;

	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile, idEntity *owner, idPhysics_StaticMulti *ownerPhysics );

private:
	typedef struct glassPlane_s {
		idGlassSheet			sheet;
		idVec3					origin;
		idMat3					axis;				// the glass lies in the first two, the third is its normal
		float					maxSpeed;			// of what the current hit breaks off
		idVec3					drift;				// and where that is carried along to
	} glassPlane_t;

	typedef struct glassHit_s {
		int						plane;
		idVec2					point;
		float					radius;
		float					impulse;
		float					duration;
		bool					through;
		float					maxSpeed;
		idVec3					drift;
	} glassHit_t;

	typedef struct glassPush_s {
		idVec3					point;
		idVec3					impulse;
	} glassPush_t;

	typedef struct glassMark_s {
		idVec3					center;
		idPlane					s;
		idPlane					t;
	} glassMark_t;

	// a piece that hangs on for a moment
	typedef struct looseSpot_s {
		int						plane;
		idVec2					point;
		int						time;
	} looseSpot_t;

	typedef struct fallingVert_s {
		idVec3					xyz;
		idVec2					st;
	} fallingVert_t;

	typedef struct fallingPiece_s {
		idPhysics_RigidBody		physicsObj;
		idList<fallingVert_t>	verts;				// three per triangle
		idList<fallingVert_t>	rim;				// two per edge
		int						time;
	} fallingPiece_t;

	idEntity *					self;
	idPhysics_StaticMulti *		physicsObj;			// of the owner: what still stands
	idList<glassPlane_t *>		planes;
	idList<glassHit_t>			hits;				// waiting for their turn
	idList<glassPush_t>			pushes;				// parts of one blast
	idList<glassMark_t>			marks;
	idList<looseSpot_t>			loose;
	idList<fallingPiece_t *>	falling;
	idBounds					bounds;
	idRandom2					random;
	int							soundTime;			// of the last crash of glass
	bool						standing;			// our collision models have replaced the ones of the owner
	bool						active;
	bool						changed;

	int							NearestPlane( const idVec3 &point ) const;
	void						AddHit( const idVec3 &point, const idVec3 &dir, const float radius, const float impulse, const float duration, const bool through, const float maxSpeed, const idVec3 &drift );
	void						AddBlast( void );
	bool						FindIntruder( idVec3 &point ) const;
	void						DropLoose( const int plane );
	void						DropPiece( const int plane, const int piece );
	void						UpdateClip( void );
	void						ClipPieces( const glassPlane_t &plane, idList<idFixedWinding> &windings ) const;
};

#endif /* !__GAME_GLASSPANE_H__ */
