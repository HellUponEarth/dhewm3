/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/
#ifndef __GAME_FLESH_H__
#define __GAME_FLESH_H__

#include "renderer/ModelCarve.h"
#include "Entity.h"

// a piece of flesh that is torn from a body, a soft body of its own.
//
// idTearManager ( Tear.h ) adds up the damage each area of a monster takes. When it is about half of what the area can
// take, the flesh there comes loose: it is cut out of the monster ( idCarveModel::Chunk ) but still hangs on one side
// of its wound, and sags and shakes with every step and hit. When the area has taken enough, it is torn off: it flies
// out, strands of flesh stretch and snap one after the other, and it drops, flops and stays where it lands.
//
// The piece is up to 3 x 3 soft cells ( softBody_t ). Each keeps its eight corners in the shape of a box as well as
// soft flesh can, and neighbours share the corners between them until they are pulled too far apart; then they
// separate for good, so flesh comes off in strips and lumps that are different every time. The method is from
// Tim McGraw, "Mesh Mortal Kombat: Real-time voxelized soft-body destruction" (SIGGRAPH Real-Time Live! 2024).
// The paper runs it on whole characters on the GPU; here only what is torn is soft, which costs next to nothing on
// the CPU and works in the middle of a crowd.
//
// The renderer sees an ordinary skinned model with the corners as joints, so shadows and ray tracing work and the
// mesh is never rebuilt. A piece that lies still costs no simulation. Only the level stops it: it goes through
// monsters and players, and shots don't hit it.
const int MAX_DANGLING = 5;		// on one body
const int MAX_STRANDS = 14;

/*
===============================================================================

	idTornFlesh

	One piece of flesh, hanging on or torn off. Made by idTearManager.

	With g_tearTetra the same piece is made of tetrahedra: idTetFlesh ( TetFlesh.h ) replaces what moves and draws
	the flesh, and shares how it hangs, rips off, dangles and sleeps.

===============================================================================
*/

class idTornFlesh : public idEntity {
public:
	CLASS_PROTOTYPE( idTornFlesh );

							idTornFlesh( void );
	virtual					~idTornFlesh( void );

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );
	virtual void			Think( void );

	// Owns the model. ops are the holes the body had before this one.
	// dir = the shot, in the world; off = torn off at once instead of hanging loose
	static idTornFlesh *	Create( idAnimatedEntity *body, idRenderModel *model, const softBody_t &soft, const carveHole_t &hole,
								const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir, bool off, float force, bool burst, int kind );

	// Lets go of the wound with all strands but one, which stays on the body: it dangles from there for good, or until
	// that part of the body is torn off too. at = world space; skin = it hangs in front of the skin, not from a stump
	void					Dangle( idAnimatedEntity *from, jointHandle_t joint, const idVec3 &at, const idVec3 &out, bool skin );
	bool					Dangles( const idEntity *ent ) const { return state == FLESH_DANGLING && body.GetEntity() == ent; }
	// true while it still hangs in the wound of ent
	bool					HangsOn( const idEntity *ent ) const { return ( state == FLESH_LOOSE || state == FLESH_DANGLING ) && body.GetEntity() == ent; }
	bool					IsNear( const idVec3 &point ) const;
	void					Shake( const idVec3 &dir );
	void					Rip( const idVec3 &dir, float force, bool burst = false );

protected:
	enum {
		MAX_PARTICLES = MAX_SOFT_CELLS * SOFT_CELL_JOINTS,
		MAX_FACES = 12			// between neighbours in a 3 x 3 grid
	};
	enum {
		FLESH_LOOSE,			// hangs in the wound
		FLESH_RIPPING,			// on its way out, some strands still hold
		FLESH_FREE,
		FLESH_DANGLING			// by one strand
	};
	typedef struct face_s {
		int					cell[2];
		int					bit;			// the corners with this bit in cell[0] are those without it in cell[1]
		float				limit;			// tears when the two are this much further apart than at rest
		int					holds;
	} face_t;
	typedef struct strand_s {
		int					holds;
		float				reach;			// snaps when it is stretched to this
		int					snapTime;		// or then
		idVec3				local;			// where it points to after it snapped, in the space of its cell
	} strand_t;

	softBody_t				soft;
	float					mirror;			// -1 when the grid's axes are left-handed
	idVec3					points[MAX_PARTICLES];
	idVec3					velocities[MAX_PARTICLES];
	idMat3					cells[MAX_SOFT_CELLS];	// turns bind pose directions into the world
	face_t					faces[MAX_FACES];
	int						numFaces;
	strand_t				strands[MAX_STRANDS];
	int						state;
	int						startTime;		// of the state
	int						stillFrames;
	idVec3					settledAt;		// where its middle was when it last went anywhere, and when that was; not saved
	int						settledTime;
	int						splats;			// how often it was heard landing, and when it may be again; not saved
	int						nextSplat;
	idEntityPtr<idEntity>	body;
	jointHandle_t			joint;			// out of the body, in the space of this joint
	idVec3					localOut;
	idVec3					localHinge;		// loose flesh hangs on this side
	idEntityPtr<idEntity>	ground;			// something that can move away
	idVec3					groundOrigin;

	// dangling. In the spawnArgs as well, so that a savegame has it.
	int						hangCell;
	jointHandle_t			hangJoint;
	idVec3					hangAt;			// in the space of that joint
	idVec3					hangOut;
	bool					hangSkin;
	int						hangOps;
	idVec3					hook;			// where that is now
	int						hookTime;		// when it moved the last time

	idJointMat *			joints;			// not saved
	idVec3					homes[MAX_SOFT_CORNERS];	// where the corners would be if nothing had happened
	int						cluster[MAX_PARTICLES];		// the first particle each one is held together with

	static idTornFlesh *	SpawnPiece( const idTypeInfo &type, idAnimatedEntity *body, idRenderModel *model, const carveHole_t &hole,
								const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir );
	void					SetPiece( idRenderModel *model, int numJoints );
	bool					Hinge( void );
	static void				SquareAxes( idVec3 axes[3], float mirror );
	void					PoseStrand( int s, const idVec3 &out, const idVec3 &center, idJointMat *mats, idBounds &bounds ) const;
	bool					SkinCorner( const softCorner_t &corner, const renderEntity_t *re, idVec3 &world ) const;
	const renderEntity_t *	BodyPose( void ) const;

	// what the flesh is made of. A strand belongs to a cell here.
	virtual int				NumStrands( void ) const { return soft.NumCells(); }
	virtual bool			HasStrand( int s ) const { return soft.used[s] != 0; }
	virtual idVec3			StrandEnd( int s, bool home ) const;
	virtual idMat3			StrandTurn( int s ) const { return cells[s]; }
	virtual idVec3			StrandCenter( int s ) const { return CellCenter( s ); }
	virtual idVec3			SkinHome( void ) const;
	virtual void			Shift( const idVec3 &move );
	virtual void			Push( const idVec3 &speed );
	virtual void			Throw( const idVec3 &push, const idVec3 &lead, float stray );
	virtual void			Kick( const idVec3 &speed, float stray );
	virtual void			Shatter( float share );

	virtual bool			Homes( idVec3 &out );
	bool					Used( int particle ) const { return soft.used[ particle / SOFT_CELL_JOINTS ] != 0; }
	virtual idVec3			Center( void ) const;
	idVec3					CellCenter( int cell ) const;
	int						Holding( void ) const;
	void					Clusters( void );
	void					Weld( idVec3 *values ) const;
	void					Snap( int strand );
	bool					Hook( idVec3 &out );
	void					LetGo( void );
	void					Collide( const idVec3 &from, idVec3 &to );
	void					CellAxes( int cell, idVec3 axes[3] ) const;
	void					CountStill( float fastest, int age );
	void					Splat( void );
	float					HangLength( void ) const;
	virtual void			Simulate( const idVec3 &out );
	virtual void			Pose( const idVec3 &out );
};

#endif /* !__GAME_FLESH_H__ */
