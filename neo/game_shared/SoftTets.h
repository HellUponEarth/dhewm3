/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __SOFTTETS_H__
#define __SOFTTETS_H__

/*
===============================================================================

	Soft Tets

	Something soft that stretches, then tears where it is pulled the hardest. No game
	code in here: TetFlesh.cpp fills torn flesh with this and draws it.

	The body is filled with tetrahedra. Each one resists being stretched and being
	squashed. They come in grains: a grain never breaks, but the faces between two
	grains give way when they are stretched too far. Muscle is strong along its fibres
	and weak across them, so it comes off in strips. The methods are from
	- the material, which also unfolds again after it was turned inside out: Macklin,
	  Mueller, "A Constraint-based Formulation of Stable Neo-Hookean Materials", 2021
	- small steps instead of many iterations: Macklin et al., "Small Steps in Physics
	  Simulation", 2019
	- faces that break between tetrahedra, and splinters that ride on them: Parker,
	  O'Brien, "Real-Time Deformation and Fracture in a Game Environment", 2009

	Metal has a solver of its own ( BendLattice.h ): it is far too stiff for this one,
	and this one tears, which that one can't.

	Everything has a fixed size. A step never allocates, and gives the same result for
	the same input. The class has no pointers, so a savegame can write it as it is.

===============================================================================
*/

const int MAX_SOFT_TETS			= 160;
const int MAX_SOFT_NODES		= 320;			// a node on a tear is doubled
const int MAX_SOFT_TIES			= 16;

typedef struct softMaterial_s {
	float					stiffness;			// against stretching, units^2 / s^2
	float					volume;				// against squashing, times stiffness
	float					damping;			// of the wobble, per second
	float					drag;				// of all movement, per second
	idVec3					fibre;				// direction at rest, one unit long
	float					limitAlong;			// tears when stretched to this, 1 = at rest
	float					limitAcross;
} softMaterial_t;

typedef struct softNode_s {
	idVec3					pos;
	idVec3					vel;
	idVec3					start;				// where the last step began
	float					mass;
	int						source;				// the node this was split from, as numbered by AddNode
} softNode_t;

typedef struct softTet_s {
	short					node[4];
	short					next[4];			// across the face opposite of node i, -1 = nothing or torn
	short					grain;
	float					volume;
	float					limit[4];			// stretch at which that face tears, 0 = never
	idVec3					shape[4];			// gradients of the four weights
} softTet_t;

typedef struct softTie_s {
	int						tet;				// the point that is held
	float					weight[4];
	idVec3					target;
	float					strength;			// 0 to 1, how much of the gap one small step closes
	float					slack;				// bends freely up to this length
	bool					holds;
} softTie_t;

class idSoftTets {
public:
	softMaterial_t			material;
	int						numSources;			// nodes before anything was torn
	int						numNodes;
	softNode_t				nodes[MAX_SOFT_NODES];
	int						numTets;
	softTet_t				tets[MAX_SOFT_TETS];
	int						numTies;
	softTie_t				ties[MAX_SOFT_TIES];

							idSoftTets( void );

	void					Clear( void );
							// builds the body at rest, returns the index or -1 when it is full
	int						AddNode( const idVec3 &rest );
	int						AddTet( const int a, const int b, const int c, const int d, const int grain );
							// call it once after the last tetrahedron. The seed makes every body tear differently
	void					Finish( const softMaterial_t &fromMaterial, const int seed );

							// moves everything, returns true when something tore. The caller stops nodes at walls
	bool					Step( const float deltaTime, const idVec3 &gravity, const bool coarse = false );
							// tears the faces between two grains, each with this chance
	void					Shatter( const float chance, idRandom &random );
							// true while the node is still in one piece with all of its tetrahedra
	bool					IsWhole( const int source ) const { return copies[source] == 1; }
	idVec3					Point( const int tet, const float weight[4] ) const;
							// columns are where the axes at rest point now, stretched
	void					Gradient( const int tet, idVec3 columns[3] ) const;
	idVec3					Center( void ) const;

private:
	int						copies[MAX_SOFT_NODES];		// how many nodes came from this one

	void					Solve( const softTet_t &tet, const float stretchGive, const float squashGive );
	void					Damp( const float amount );
	bool					Tear( void );
	void					TearFace( const int tet, const int face );
	void					SplitNodes( void );
	void					Weigh( void );
};

#endif /* !__SOFTTETS_H__ */
