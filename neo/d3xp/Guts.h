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

#ifndef __GAME_GUTS_H__
#define __GAME_GUTS_H__

#include "Entity.h"

// Code Modification - Guts: one strand of intestines with its own rope physics.
//
// The ragdoll code cannot hold a limp chain of 18 light bodies: hanging from a wound, the first links stretched
// to ten times their length, and a moving strand took 0.2-0.7 ms per frame. Here the strand is a row of points
// kept one link apart (position based dynamics), which stop at the level and at each other. It hangs from its
// wound by one end, or by both as a loop, follows a monster that walks, and sleeps when it lies still.
// Only the level stops it: it goes through monsters and players, and shots do not hit it.
class idActor;

class idGutStrand : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( idGutStrand );

	static const int		NUM_NODES = 19;		// joints gut0 .. gut18 of the intestine model

							idGutStrand();

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );
	virtual void			Think( void );
	int						StartTime( void ) const { return startTime; }

	// while a level loads
	static void				Precache( void );
	// guts slump out of a wound at this joint: a belly that is torn open, a shot to the body that kills, a body torn
	// in half ( idTearManager )
	static void				Spill( idActor *actor, jointHandle_t joint, const idVec3 &dir );
	static bool				IsBelly( idActor *actor, int joint );
	// NULL when the entityDef is not the intestine model, or not there
	// body NULL = thrown free; wound is a point in the world, axis the one of the joint it hangs from
	static idGutStrand *	Throw( const char *defName, idEntity *body, jointHandle_t joint, const idVec3 &wound, const idVec3 &velocity, bool loop );

private:
	idVec3					nodes[NUM_NODES];
	idVec3					velocities[NUM_NODES];
	idVec3					side;				// keeps the skin from twisting from frame to frame
	idEntityPtr<idEntity>	body;
	jointHandle_t			joint;
	idVec3					local;				// wound, in the space of the joint
	bool					loop;				// both ends are in the wound
	int						startTime;
	int						stillFrames;
	jointHandle_t			gutJoints[NUM_NODES];	// not saved

	bool					FindJoints( void );
	bool					Wound( idVec3 &wound );
	void					Simulate( bool pinned, const idVec3 &wound );
	void					Collide( const idVec3 &from, idVec3 &to );
	void					Pose( void );
};
// End of Code Modification - Guts

#endif /* !__GAME_GUTS_H__ */
