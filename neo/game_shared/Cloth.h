/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	A flag, banner or curtain that moves in the wind. How it works is described in Cloth.cpp.

===============================================================================
*/

#ifndef __GAME_CLOTH_H__
#define __GAME_CLOTH_H__

#include "Entity.h"
#include "TouchShapes.h"

// New entity class, see Cloth.cpp for the description.

/*
===============================================================================

	idCloth

	A rectangular piece of cloth (flag, banner, curtain) simulated as a grid of
	Verlet particles held together by distance constraints. The cloth hangs from
	the entity origin: its width runs along the entity's left (+y) axis, centered
	on the origin, and it hangs down along -z, facing the entity's forward (+x)
	axis. Pinned particles follow the entity, so binding the cloth to a mover works.

	It lies against everything solid ( idTouchShapes ), but only the cloth gives
	way: it has no clip model, never blocks anything and is not part of the
	network state. Savegames keep its folds.

===============================================================================
*/

class idCloth : public idEntity {
public:
	CLASS_PROTOTYPE( idCloth );

							idCloth( void );
	virtual					~idCloth( void );

	void					Spawn( void );

	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );

	virtual void			Think( void );
	virtual void			ClientPredictionThink( void );
	virtual void			Present( void );

	static void				Test_f( const idCmdArgs &args );

	static bool				ModelCallback( renderEntity_s *renderEntity, const renderView_t *renderView );

private:
	struct clothConstraint_t {
		int					a, b;
		float				restLength;
		float				stiffness;
	};

	struct clothTether_t {
		int					particle;
		int					pin;
		float				length;
	};

	// parameters
	int						numX, numY;	// particles along the width / height
	float					width, height;
	float					gravityScale;
	float					damping;	// fraction of velocity lost per step
	int						iterations;	// parts that a step is divided into
	idVec3					wind;		// world space wind velocity
	float					windScale;
	float					turbulence;
	bool					collide;
	float					friction;	// how well it holds on to what it lies on
	bool					twoSided;
	const idMaterial *		material;
	idVec4					textureRect;	// the part of the material that is on the cloth: left, top, right, bottom
	int						settleTime;	// until then it moves where nobody sees it, 0 = lay still already

	// state
	idList<byte>			torn;		// which of the two triangles of each square are missing, bits 1 and 2
	idList<idVec3>			restLocal;	// particle positions in entity space at rest
	idList<idVec3>			pos;		// current world positions
	idList<idVec3>			prevPos;	// world positions of the previous step (Verlet velocity)
	idList<idVec3>			normals;	// world space vertex normals of the last step
	idList<float>			invMass;	// 0 = pinned to the entity
	idList<clothConstraint_t>	constraints;
	idList<clothTether_t>	tethers;
	idList<idVec3>			lean;		// normal of the surface each particle rests on, zero = none
	idList<bool>			caught;		// slips through limbs, props and doors, see FindCaught()
	idList<bool>			scratch;
	idTouchShapes			touching;
	idList<idVec3>			stillPos;	// where the particles were when stillSteps began
	int						stillSteps;	// how long nothing has moved, the cloth sleeps after CLOTH_SLEEP_STEPS
	idVec3					lastOrigin;	// of the entity
	idMat3					lastAxis;
	int						timeAccumulator;
	idBounds				localBounds;
	mutable int				lastRenderEntityUpdate;
	mutable bool			changed;

	void					InitCloth( void );
	void					TearEdges( float amount, int seed );
	bool					HasTriangle( int x, int y, int bit ) const;
	bool					HasEdge( int x, int y, int down ) const;
	void					AddConstraint( int a, int b, float stiffness );
	void					Simulate( void );
	void					Step( float dt, float time );
	void					FindCaught( void );
	void					HoldTethers( void );
	void					Collide( void );
	bool					IsAsleep( void ) const;
	void					UpdateNormals( void );
	void					UpdateBounds( void );
	bool					UpdateRenderEntity( renderEntity_s *renderEntity, const renderView_t *renderView ) const;
	int						Index( int x, int y ) const { return y * numX + x; }
};


#endif /* !__GAME_CLOTH_H__ */
