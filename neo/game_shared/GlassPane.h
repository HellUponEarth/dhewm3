/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_GLASSPANE_H__
#define __GAME_GLASSPANE_H__

#include "GlassSheet.h"
#include "GlassBits.h"

/*
===============================================================================

	Glass Pane

	How the glass of an idBrittleFracture cracks. The entity still decides when glass
	may break, with which sound, and what that triggers, and its shards are what is
	drawn, collides and falls. This class decides what those shards look like: it turns
	blows into hits on the glass sheets, lets the cracks run over a few tics, and tells
	the entity what still stands and what has come loose.

===============================================================================
*/

class idBrittleFracture;

class idGlassPane {
public:
								idGlassPane( void );
								~idGlassPane( void );

								// takes the undamaged model of the entity apart. False if it isn't made of flat panes
	bool						Init( idBrittleFracture *owner, const idRenderModel *model );

								// These only take note. Whoever calls them may be walking a list of the shards
	void						Push( idEntity *pusher, const idVec3 &point, const idVec3 &impulse );
	void						Touch( idEntity *other, const idVec3 &origin );

								// false if nothing is about to happen
	bool						Think( void );
								// a falling shard may be done with being one. True if it is bits now and has to go
	bool						ShardLanded( const struct shard_s *shard );
	const idGlassBits &			GetBits( void ) const { return bits; }

								// the shards draw themselves, this is what is between them
	int							NumBrokenEdges( void ) const;
	void						AddBrokenEdges( srfTriangles_t *tris, const renderEntity_t *renderEntity, const bool backSides ) const;
	void						AddCracks( idRenderModel *model ) const;

	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile, idBrittleFracture *owner );

private:
	typedef struct glassPlane_s {
		idGlassSheet			sheet;
		idVec3					origin;
		idMat3					axis;				// the glass lies in the first two, the third is its normal
		float					maxSpeed;			// of what the current hit breaks off
		idVec3					drift;				// and where that is carried along to

		idVec3					Point( const idVec2 &xy ) const { return origin + axis[0] * xy.x + axis[1] * xy.y; }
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

	// a piece that hangs on for a moment
	typedef struct looseSpot_s {
		int						plane;
		idVec2					point;
		int						time;
	} looseSpot_t;

	idBrittleFracture *			self;
	idList<glassPlane_t *>		planes;
	idList<glassHit_t>			hits;				// waiting for their turn
	idList<glassPush_t>			pushes;				// parts of one blast
	idList<looseSpot_t>			loose;
	idGlassBits					bits;
	idRandom2					random;
	int							soundTime;			// of the last crash of glass
	bool						standing;			// the shards are ours, not the ones the entity started with

	void						OpenSeams( void );
	bool						HasRimEdge( const glassPlane_t &plane, const idVec3 &start, const idVec3 &end ) const;
	int							NearestPlane( const idVec3 &point ) const;
	void						AddHit( const idVec3 &point, const idVec3 &dir, const float radius, const float impulse, const float duration, const bool through, const float maxSpeed, const idVec3 &drift );
	void						AddBlast( void );
	bool						FindIntruder( idVec3 &point ) const;
	void						DropLoose( const int plane );
	void						DropPiece( const int plane, const int piece );
	void						UpdateShards( void );
	float						BitArea( void ) const;
	void						GetConvexParts( const glassPlane_t &plane, const int pieceNum, idList<idFixedWinding> &windings ) const;
};

#endif /* !__GAME_GLASSPANE_H__ */
