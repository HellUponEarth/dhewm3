/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_GLASSBITS_H__
#define __GAME_GLASSBITS_H__

/*
===============================================================================

	Glass Bits

	The thousands of small pieces a pane ends up as. They are cut out of the glass that
	broke, so together they are exactly that glass. A shard_t of idBrittleFracture has a
	collision model and a rigid body, about 20 us of work per tic, which is fine for some
	dozens. A bit is a point that flies, bounces and comes to rest, with the outline of
	its piece of glass around it. Bits at rest cost nothing but being drawn and stay
	where they are.

===============================================================================
*/

const int MAX_GLASS_BIT_POINTS = 6;

class idGlassBits {
public:
	// a flat convex piece: x and y in the plane of the glass, z and w = the texture coordinates
	typedef struct glassPoly_s {
		int						numPoints;
		idVec4					points[16];

		float					SignedArea( void ) const;		// > 0 if the corners go around counterclockwise
		float					Area( void ) const { return idMath::Fabs( SignedArea() ); }
		idVec2					Center( void ) const;
	} glassPoly_t;

								idGlassBits( void );

	int							Num( void ) const { return bits.Num(); }
	const idBounds &			GetBounds( void ) const { return bounds; }

								// cuts a piece until none is much larger than the given area
	static void					Cut( const glassPoly_t &poly, const float area, idRandom2 &random, idList<glassPoly_t> &pieces );

								// breaks a piece up into bits that fly on with its speed and scatter
	void						Crumble( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis, const float bitArea, const idVec3 &velocity, const float scatter, idRandom2 &random );
								// one bit that already lies still
	void						AddResting( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis );

								// false if all of them lie still
	bool						Think( const idEntity *owner, idRandom2 &random );
	bool						IsMoving( void ) const { return numMoving > 0; }

	void						CountTriangles( int &numVerts, int &numIndexes, const bool backSides ) const;
	void						AddTriangles( srfTriangles_t *tris, const dword color, const bool backSides ) const;
	int							NumGlints( void ) const;
								// the light caught in the broken edges, for the surface of the cracks
	void						AddGlints( srfTriangles_t *tris, const idVec2 &st, const bool backSides ) const;

	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile );

private:
	typedef struct glassBit_s {
		idVec3					origin;
		idMat3					axis;
		idVec3					velocity;
		idVec3					spin;
		idVec3					hitNormal;
		idVec3					checked;			// nothing is in the way up to this place
		int						checkTime;			// time for the next trace, 0 = lies still
		short					bounces;
		bool					willHit;			// something is in the way at checkTime
		byte					numPoints;
		idVec4					points[MAX_GLASS_BIT_POINTS];
	} glassBit_t;

	idList<glassBit_t>			bits;
	idBounds					bounds;
	int							numMoving;

	static bool					HasGlint( const glassBit_t &bit );
	void						Add( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis, const idVec3 &velocity, const idVec3 &spin );
};

#endif /* !__GAME_GLASSBITS_H__ */
