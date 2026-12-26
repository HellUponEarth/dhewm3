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

#ifndef __GAME_ORGANS_H__
#define __GAME_ORGANS_H__

#include "idlib/math/Quat.h"

#include "Entity.h"

// The organs in a body: heart, lungs, stomach, liver, kidneys, spleen and brain.
//
// When flesh is torn off a chest, a belly or a head ( idTearManager ), what lies behind it slips out of the hole. It
// hangs there on its blood vessel, sags, swings with every step, and later the vessel rips and it drops. A heart goes
// on beating for a while and pumps blood out of its torn end. Every organ is in a body once; what already came out is
// kept in the body's spawnArgs ( organs_out ), which savegames store and parts that are cut off take along.
//
// An organ is a handful of soft points, the joints of its model: most make up the lump, the last ones are the vessel.
// The lump remembers its shape: in every step its points are pulled towards where they would be if it were stiff
// ( M. Mueller et al., "Meshless Deformations Based on Shape Matching", SIGGRAPH 2005 ). How hard is the difference
// between a heart and a lung. The vessel is a rope, like idGutStrand.
// Only the level stops an organ, monsters and shots go through it. One that lies still costs nothing.
//
// To add an organ: model it with tools/models/organs, then add it to organTypes in Organs.cpp.
class idOrgan : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( idOrgan );

	enum {
		MAX_POINTS = 20
	};
	typedef enum {
		CHEST,
		BELLY,
		HEAD,
		NOWHERE
	} place_t;

							idOrgan( void );

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );
	virtual void			Think( void );

	// while a level loads: the first organ must not make the game stutter
	static void				Precache( void );
	// Flesh came off there. point = the wound, dir = where the shot went, both in the world; radius = size of the hole
	static void				TornOpen( idAnimatedEntity *body, jointHandle_t joint, place_t place, const idVec3 &point, const idVec3 &dir, float radius );
	// part was cut off body at place: what is still inside stays in one of them
	static void				Divide( idAnimatedEntity *body, idAnimatedEntity *part, place_t place );
	// NULL without the model. body NULL = lies around by itself
	static idOrgan *		Throw( int type, idAnimatedEntity *body, jointHandle_t joint, const idVec3 &wound, const idVec3 &velocity, float scale );
	// organTest: name = one of organTypes, "" = all
	static void				Test( const idVec3 &eye, const idMat3 &view, const char *name );

private:
	int						type;
	int						numLump;			// points of the lump; the vessel is the rest, from the organ outwards
	int						numPoints;
	idVec3					points[MAX_POINTS];
	idVec3					velocities[MAX_POINTS];
	idQuat					turned;				// the lump, from the model's space to the world
	float					scale;
	idEntityPtr<idEntity>	body;				// the end of the vessel is in the wound of this one
	jointHandle_t			joint;
	idVec3					local;				// the wound, in the space of the joint
	int						startTime;
	int						ripTime;			// when the vessel gives way; 0 = it holds
	int						nextBeat;
	int						stillFrames;

	// from the model, not saved
	jointHandle_t			joints[MAX_POINTS];
	idVec3					rest[MAX_POINTS];
	float					radius[MAX_POINTS];
	float					links[MAX_POINTS];	// length of the vessel from point i to the next

	bool					LoadShape( void );
	bool					Wound( idVec3 &wound );
	void					Collide( int point, const idVec3 &from );
	void					KeepShape( float size, float stiffness );
	void					Simulate( bool held, const idVec3 &wound );
	float					Size( void ) const;
	void					Beat( void );
	void					Pose( void );
	static void				MakeRoom( void );
};

#endif /* !__GAME_ORGANS_H__ */
