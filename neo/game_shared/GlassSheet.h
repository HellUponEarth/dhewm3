/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GLASSSHEET_H__
#define __GLASSSHEET_H__

/*
===============================================================================

	Glass Sheet

	Works out where a flat pane of glass cracks when something hits it. No game code
	in here: GlassPane.cpp is what turns the result into things that fall and are drawn.

	Glass is far too stiff to simulate from tic to tic, but it doesn't have to be. It
	hardly bends before it breaks, so one hit is one solve: how does the pane bend
	during the moment of the hit, and where is it bent more than it can take? There it
	cracks, across the direction of the pull. A cracked pane bends differently, so
	solve again, until nothing is overloaded. Stars around the hit, the rings that cut
	them off and the jagged rim in the frame all come out of that, none are drawn in.

	Methods, all published:
	- stiff things need only be solved when they are hit: Mueller, McMillan, Dorsey,
	  Jagnow, "Real-Time Simulation of Deformation and Fracture of Stiff Materials", 2001
	- cracks follow the stress, across the strongest pull: O'Brien, Hodgins, "Graphical
	  Modeling and Animation of Brittle Fracture", 1999
	- the bending element, one height per corner and one slope per edge: Morley, 1968

	How hard a hit is depends on how much push it has and how long it takes. A bullet
	is through before the rest of the pane has noticed, so it only cracks what is near.
	A demon leans on the whole pane.

===============================================================================
*/

class idGlassSheet {
public:
	typedef struct glassVert_s {
		idVec2				xy;					// in the plane of the pane
		idVec2				st;
		float				strength;			// flaws in the glass: 1 = average
	} glassVert_t;

	// edge i runs from v[i] to v[( i + 1 ) % 3]
	typedef struct glassTri_s {
		int					v[3];				// counter clockwise
		int					n[3];				// triangle on the other side, -1 at the rim
		bool				cracked[3];
		bool				held[3];			// rim only: the frame still grips it here
		bool				gone;				// fell out
		int					piece;
	} glassTri_t;

	typedef struct glassPiece_s {
		int					firstTri;			// any triangle of it
		int					numTris;
		float				area;
		float				heldLength;			// how much of its outline sits in the frame
		idVec2				center;
		float				speed;				// along the normal, from the hit that broke it off
		idVec2				tilt;				// change of that speed along x and y
	} glassPiece_t;

	idList<glassVert_t>		verts;
	idList<glassTri_t>		tris;
	idList<glassPiece_t>	pieces;

							idGlassSheet( void );

							// a flat pane as triangles. False if it isn't one we can work with
	bool					Init( const idList<glassVert_t> &paneVerts, const idList<int> &indexes, const int seed );

							// impulse is speed times area, along the normal or against it. Follow with Crack until it returns false.
							// A hit that goes through leaves a hole of its size
	void					Hit( const idVec2 &point, const float radius, const float impulse, const float duration, const bool through );
							// solves once and lets the cracks run a bit further
	bool					Crack( void );
	bool					IsCracking( void ) const { return cracking; }
	void					StopCracking( void ) { cracking = false; }
	int						NumSteps( void ) const { return numSteps; }
	const idVec2 &			GetHitPoint( void ) const { return hitPoint; }

							// what the cracks have cut the pane into, without what is gone
	void					FindPieces( void );
	void					RemovePiece( const int piece );
	int						NumCracks( void ) const { return numCracks; }
	int						NumUnknowns( void ) const { return numUnknowns; }
							// of the undamaged pane
	float					TotalArea( void ) const;
							// triangle under a point, -1 = a hole or outside
	int						FindTri( const idVec2 &point ) const;

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );

private:
	idRandom2				random;
	float					maxEdge;			// size of the triangles far away from any hit
	idVec2					stPerX;				// how the picture on the glass runs
	idVec2					stPerY;
	bool					cracking;
	idVec2					hitPoint;
	float					hitRadius;
	float					hitImpulse;
	float					hitDuration;
	int						numSteps;
	int						numCracks;
	int						numUnknowns;

	// scratch of one solve, kept to save the allocations
	idList<int>				cornerClass;		// 3 per triangle: corners that still move as one share a number
	idList<int>				edgeUnknown;		// 3 per triangle
	idList<int>				cornerUnknown;		// 3 per triangle
	idList<int>				rowStart;
	idList<int>				rowFirst;
	idList<double>			matrix;
	idList<double>			height;				// the solution

	float					EdgeSizeAt( const idVec2 &point ) const;
	void					Refine( void );
	bool					InsertVert( const idVec2 &point, const float minDist );
	void					SplitEdge( const int tri, const int edge, const idVec2 &point );
	void					Legalize_r( const int tri, const int edge, const int depth );
	void					Relink( const int tri, const int from, const int to );
	float					TriArea( const int tri ) const;

	void					FindClasses( void );
	void					Solve( void );
	bool					FactorAndSolve( idList<double> &rhs );
	int						CrackFrom( const int corner, const idVec2 &dir, const bool snap );
	void					SetCracked( const int tri, const int edge );
	void					Punch( void );
};

#endif /* !__GLASSSHEET_H__ */
