/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_TETFLESH_H__
#define __GAME_TETFLESH_H__

#include "Flesh.h"
#include "SoftTets.h"

/*
===============================================================================

	Tet Flesh

	A piece of torn flesh made of tetrahedra ( g_tearTetra ). idTornFlesh decides when it
	hangs loose, rips off, dangles and rests. This class moves the flesh with idSoftTets
	and poses the model that idCarveModel::FillTetra made of it.

	It stretches first. Then grains of flesh come off each other where the pull is the
	strongest, along the muscle rather than across it.

===============================================================================
*/

class idTetFlesh : public idTornFlesh {
public:
	CLASS_PROTOTYPE( idTetFlesh );

							idTetFlesh( void );

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );

							// see idTornFlesh::Create. Owns the model
	static idTetFlesh *		CreateTetra( idAnimatedEntity *body, idRenderModel *model, const tetraFlesh_t &tetra, const carveHole_t &hole,
								const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir, bool off, float force, bool burst, int kind );

protected:
	virtual int				NumStrands( void ) const { return tetra.numGrains; }
	virtual bool			HasStrand( int s ) const { return s < tetra.numGrains; }
	virtual idVec3			StrandEnd( int s, bool home ) const;
	virtual idMat3			StrandTurn( int s ) const { return turns[tetra.strandTet[s]]; }
	virtual idVec3			StrandCenter( int s ) const { return StrandEnd( s, false ); }
	virtual idVec3			SkinHome( void ) const;
	virtual void			Shift( const idVec3 &move );
	virtual void			Push( const idVec3 &speed );
	virtual void			Throw( const idVec3 &push, const idVec3 &lead, float stray );
	virtual void			Kick( const idVec3 &speed, float stray );
	virtual void			Shatter( float share );
	virtual bool			Homes( idVec3 &out );
	virtual idVec3			Center( void ) const { return flesh.Center(); }
	virtual void			Simulate( const idVec3 &out );
	virtual void			Pose( const idVec3 &out );

private:
	tetraFlesh_t			tetra;
	idSoftTets				flesh;

	// not saved
	idVec3					nodeHomes[MAX_TETRA_NODES];	// where the nodes would be if nothing had happened
	idMat3					turns[MAX_TETRA_TETS];		// turns bind pose directions into the world

	void					FindTurns( void );
	void					HangInWound( const idVec3 &out, const float deltaTime );
	void					SetTies( void );
	bool					StopAtWalls( const float deltaTime );
};

#endif /* !__GAME_TETFLESH_H__ */
