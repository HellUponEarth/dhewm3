/*
===========================================================================

Copyright (C) 2027 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_TOUCHSHAPES_H__
#define __GAME_TOUCHSHAPES_H__

/*
===============================================================================

	idTouchShapes

	What soft things made of points ( cloth, ropes ) lie against: living actors limb
	by limb, ragdolls, props, doors, lifts, furniture and the world. It only moves
	the points, nothing in here pushes back.

	Each frame: Gather() once, then for every step SetStep() and Push() for each
	point. Shapes move along between two frames, so a fast arm doesn't jump over a
	thin curtain.

===============================================================================
*/

class idTouchShapes {
public:
	void					Clear( void ) { shapes.Clear(); }

							// finds what is in these bounds. False = all is where it was at the last call
	bool					Gather( const idBounds &bounds, const idEntity *passEntity );

							// the part of the time since the last Gather() that the next calls of Push() stand for, 0 to 1
	void					SetStep( float from, float to );

							// Moves a point that went from start to end out of everything, radius away from it. Start changes
							// if the point was inside already, so that end - start stays a sensible velocity. Lean is what the
							// point rests on: keep it from step to step, zero at first. Things = false: only out of the world
	void					Push( idVec3 &start, idVec3 &end, idVec3 &lean, float radius, float friction, bool things = true ) const;
							// the same against limbs and simple props only. True if the point moved
	bool					PushConvex( idVec3 &start, idVec3 &end, float radius, float friction ) const;

	int						Num( void ) const { return shapes.Num(); }

private:
	struct touchShape_t {
		int					spawnId;		// together with id this finds the shape again in the next frame
		int					id;
		const idTraceModel *trm;			// convex shape, or NULL for a collision model
		cmHandle_t			model;
		idBounds			bounds;			// local space
		idVec3				lastOrigin;		// at the last Gather()
		idMat3				lastAxis;
		idVec3				origin;
		idMat3				axis;
		idVec3				fromOrigin;		// at the start and the end of the step
		idMat3				fromAxis;
		idVec3				toOrigin;
		idMat3				toAxis;
		bool				moved;
	};

	idList<touchShape_t>	shapes;
	idList<touchShape_t>	lastShapes;

	void					AddShape( const idEntity *ent, int id, const idTraceModel *trm, cmHandle_t model, const idBounds &bounds, const idVec3 &origin, const idMat3 &axis );
	static bool				PushOutOfConvex( const touchShape_t &shape, idVec3 &start, idVec3 &end, float radius, float friction );
	static bool				PushOutOfModel( cmHandle_t model, const touchShape_t *shape, idVec3 &start, idVec3 &end, idVec3 &lean, float radius, float friction );
};

#endif /* !__GAME_TOUCHSHAPES_H__ */
