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

/*
===============================================================================

	A flag, banner or curtain that moves in the wind. How it works is described in Cloth.cpp.

===============================================================================
*/

#ifndef __GAME_CLOTH_H__
#define __GAME_CLOTH_H__

#include "Entity.h"

// New entity class, see Cloth.cpp for the description.

/*
===============================================================================

	idCloth

	A rectangular piece of cloth (flag, banner, curtain) simulated as a grid of
	Verlet particles held together by distance constraints. The cloth hangs from
	the entity origin: its width runs along the entity's left (+y) axis, centered
	on the origin, and it hangs down along -z, facing the entity's forward (+x)
	axis. Pinned particles follow the entity, so binding the cloth to a mover works.

	The simulation is visual only: the cloth has no clip model, never blocks
	anything and is not part of the network state.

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

	static bool				ModelCallback( renderEntity_s *renderEntity, const renderView_t *renderView );

private:
	struct clothConstraint_t {
		int					a, b;
		float				restLength;
		float				stiffness;
	};

	struct clothPusher_t {
		idVec3				center;
		float				radius;
		float				minZ, maxZ;
	};

	// parameters
	int						numX, numY;			// particles along the width / height
	float					width, height;
	float					gravityScale;
	float					damping;			// fraction of velocity lost per step
	int						iterations;			// constraint relaxation iterations per step
	idVec3					wind;				// world space wind velocity
	float					windScale;
	float					turbulence;
	bool					collideWorld;
	bool					collideActors;
	bool					twoSided;
	const idMaterial *		material;

	// state
	idList<idVec3>			restLocal;			// particle positions in entity space at rest
	idList<idVec3>			pos;				// current world positions
	idList<idVec3>			prevPos;			// world positions of the previous step (Verlet velocity)
	idList<idVec3>			normals;			// world space vertex normals of the last step
	idList<float>			invMass;			// 0 = pinned to the entity
	idList<clothConstraint_t> constraints;
	idList<clothPusher_t>	pushers;
	int						timeAccumulator;
	idBounds				localBounds;
	mutable int				lastRenderEntityUpdate;
	mutable bool			changed;

	void					InitCloth( void );
	void					AddConstraint( int a, int b, float stiffness );
	void					Simulate( void );
	void					Step( float dt, float time );
	void					GatherPushers( void );
	void					UpdateNormals( void );
	void					UpdateBounds( void );
	bool					UpdateRenderEntity( renderEntity_s *renderEntity, const renderView_t *renderView ) const;
	int						Index( int x, int y ) const { return y * numX + x; }
};


#endif /* !__GAME_CLOTH_H__ */
