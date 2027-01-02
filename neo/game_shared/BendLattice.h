/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __BENDLATTICE_H__
#define __BENDLATTICE_H__

#include "idlib/math/Quat.h"

/*
===============================================================================

	Bend Lattice

	Metal that dents where it is hit and stays that way. No game code in here:
	BendDoor.cpp is what turns a door of the level into this and draws it.

	The metal is filled with tetrahedra. Each one knows how it was shaped, pulls back
	to that shape, and gives up for good on whatever is beyond what it can take. That
	is the finite element method, with
	- the turning of each tetrahedron taken out first, so that large bends don't blow
	  it up, and lasting bends: Mueller, Gross, "Interactive Virtual Materials", 2004
	- lasting bends that keep the volume: O'Brien, Bargteil, Hodgins, "Graphical
	  Modeling and Animation of Ductile Fracture", 2002
	- implicit steps, so that stiff metal is stable at the pace of the game, solved with
	  conjugate gradients: Baraff, Witkin, "Large Steps in Cloth Simulation", 1998
	- the picture carried along by a much coarser lattice, as in Parker, O'Brien,
	  "Real-Time Deformation and Fracture in a Game Environment", 2009
	- the rotation of a tetrahedron: Mueller, Bender, Chentanez, Macklin, "A Robust
	  Method to Extract the Rotational Part of Deformations", 2016

	A door and its frame are two grids. The edge of the door sits in the frame and
	tears out of it when it is pulled too hard.

===============================================================================
*/

class idBendLattice {
public:
	typedef struct bendMaterial_s {
		float				stiffness;			// resistance to stretching, per weight
		float				yield;				// strain up to which it springs back
		float				weight;				// per volume, only the ratios between grids matter
	} bendMaterial_t;

	// a rounded thing that presses into the metal along y, the way a head or a fist does
	typedef struct bendPusher_s {
		idVec3				center;
		idVec3				radius;
	} bendPusher_t;

	idList<bendPusher_t>	pushers;			// set before each step

							idBendLattice( void );

	void					Clear( void );
							// filled has one byte per cell, x runs fastest, then y, then z
	int						AddGrid( const idBounds &bounds, const int cells[3], const byte *filled, const bendMaterial_t &material );
							// nodes of a grid that lie in the bounds don't move any more
	void					Pin( const int grid, const idBounds &bounds );
							// nodes of a grid that lie on the outside of the bounds hang on to another grid
	void					Attach( const int grid, const idBounds &inside, const int toGrid, const float breakDist );

	void					Step( const float deltaTime );
	float					MaxSpeed( void ) const { return maxSpeed; }
	int						NumTets( void ) const { return tets.Num(); }
	int						NumNodes( void ) const { return nodes.Num(); }
	int						NumAttachments( void ) const { return attachments.Num(); }

							// where a point of the undamaged metal is now, and how a direction there has turned
	void					Deform( const int grid, const idVec3 &rest, idVec3 &pos, idMat3 &gradient ) const;

	void					SaveState( idSaveGame *savefile ) const;		// not the lattice itself, the owner builds that again
	void					RestoreState( idRestoreGame *savefile );

private:
	typedef struct bendNode_s {
		idVec3				rest;
		idVec3				pos;
		idVec3				vel;
		float				mass;
		float				backY;				// y of the side that is pushed
		bool				pinned;
		bool				used;
	} bendNode_t;

	typedef struct bendTet_s {
		int					n[4];
		idVec3				shape[4];			// how each corner stretches it: gradients of the four weights
		float				volume;
		float				lambda;
		float				mu;
		float				yield;
		idQuat				turn;
		float				lasting[6];			// bend that stays: xx yy zz xy yz zx
	} bendTet_t;

	typedef struct bendGrid_s {
		idBounds			bounds;
		int					cells[3];
		int					firstNode;
		int					firstMove;
		idVec3				cellSize;
	} bendGrid_t;

	typedef struct bendAttachment_s {
		int					node;
		int					to[8];
		float				weight[8];
		float				breakDist;
	} bendAttachment_t;

	idList<bendNode_t>		nodes;
	idList<bendTet_t>		tets;
	idList<bendGrid_t>		grids;
	idList<idVec3>			moves;				// see UpdateMoves
	idList<bendAttachment_t> attachments;
	float					maxSpeed;

	// the system matrix: 3x3 blocks, rows sorted by node
	idList<int>				rowStart;
	idList<int>				blockColumn;
	idList<idMat3>			blocks;
	idList<int>				tetBlock;			// 16 per tetrahedron: which block its corner pairs go to
	idList<int>				attachBlock;		// 81 per attachment, the node itself is the ninth
	bool					matrixValid;

	void					AddTet( const int a, const int b, const int c, const int d, const bendMaterial_t &material );
	void					BuildMatrixPattern( void );
	int						FindBlock( const int row, const int column ) const;
	void					Multiply( const idList<idVec3> &x, idList<idVec3> &result ) const;
	void					FillUnused( void );
	void					UpdateMoves( void );
};

#endif /* !__BENDLATTICE_H__ */
