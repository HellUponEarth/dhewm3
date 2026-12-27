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
#ifndef __GAME_SINEW_H__
#define __GAME_SINEW_H__

#include "renderer/ModelCarve.h"
#include "Entity.h"
#include "Entity.h"

// Code Modification - Ripped Cuts: strands of flesh between both sides of a cut. They stretch while it opens, get thin, and
// snap one after the other; what is left of each shrinks back and dangles from its side.
//
// They are only something to look at: they pull on nothing, so a cut opens and a body falls apart exactly as it would
// without them. The carving thread finds the places on both walls that belong together ( carveTie_t ) when it cuts, and one
// entity has all the strands of a slit, or of two halves. When a body with open cuts comes apart, its strands stay on
// whichever half their ends are on ( Divide ). One that lies still costs a look at its ends per frame.
class idAnimatedEntity;

class idSinews : public idEntity {
public:
	CLASS_PROTOTYPE( idSinews );

							idSinews( void );
	virtual					~idSinews( void );

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );
	virtual void			Think( void );

	// ties: bind pose, the first end on a, the second one on b
	static void				Create( idAnimatedEntity *a, idAnimatedEntity *b, const carveTie_t *ties, int num, float stretch );
	// Piece came off ent along the cut: gives it the ends that are on its side. Returns how many strands hold both now.
	static int				Divide( idAnimatedEntity *ent, idAnimatedEntity *piece, const carveOp_t &nearOp, const carveOp_t &farOp );

private:
	enum {
		MAX_OWNERS = 4,
		HALF = SINEW_JOINTS / 2
	};
	typedef struct sinew_s {
		int					owner[2];		// -1 = this half is gone
		int					joint[2];
		idVec3				local[2];		// in the space of that joint
		idVec3				points[SINEW_JOINTS];
		idVec3				last[SINEW_JOINTS];
		int					holds;
		float				rest;			// length when it was new
		float				length;			// it doesn't get shorter again
		float				reach;			// snaps at this
		int					snapTime;
	} sinew_t;

	idEntityPtr<idEntity>	owners[MAX_OWNERS];
	int						ownerOps[MAX_OWNERS];	// see idTearManager::StillHasJoint; not saved
	int						numSinews;
	sinew_t					sinews[MAX_CARVE_TIES];
	int						stillFrames;
	int						moveTime;		// the last time one of the bodies did
	idJointMat *			joints;			// not saved

	bool					SetPiece( const char *modelName );
	int						Owner( idEntity *ent );
	bool					Ends( bool &moved );
	void					Simulate( void );
	void					Pose( void );
};
// End of Code Modification - Ripped Cuts

#endif /* !__GAME_SINEW_H__ */
