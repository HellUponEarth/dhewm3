/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_WALLDAMAGE_H__
#define __GAME_WALLDAMAGE_H__

/*
===============================================================================

	Wall Damage

	Shots and explosions blow holes into the walls of the level. The renderer
	cuts the picture (renderer/WallHoles.h), this decides where and how big, and
	remembers the holes for everything that has to know about them: shots and
	eyes go through, and a savegame keeps them.

	Collision stays as it is. Nobody can climb through a hole, however large it
	is, so no part of a level can be skipped.

	To change what makes holes at which gore level, see BulletRadius() and
	BlastRadius().

===============================================================================
*/

class idProjectile;

class idWallDamage {
public:
								idWallDamage( void ) { passing = NULL; numJoined = 0; }

	void						Clear( void );
	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile );

	// A projectile hit something. True = it flies on through a hole that is there already, and nothing is hit.
	bool						PassProjectile( idProjectile *projectile, const trace_t &collision, const idVec3 &velocity );
	// after its physics ran: puts the projectile on the other side
	void						FinishPass( idProjectile *projectile );

	void						BulletHit( const idProjectile *projectile, const char *damageDefName, const trace_t &collision );
	void						Explosion( const idVec3 &origin, const idDict &damageDef );
	// a bullet mark would hang in the air there, or paint the inside of the hole black
	bool						IsHole( const idVec3 &point ) const;

	// like idClip::Translation and idClip::TracePoint, but through the holes
	void						Translation( trace_t &results, const idVec3 &start, const idVec3 &end, const idClipModel *mdl,
									const idMat3 &axis, int contentMask, const idEntity *passEntity ) const;
	void						TracePoint( trace_t &results, const idVec3 &start, const idVec3 &end, int contentMask, const idEntity *passEntity ) const {
									Translation( results, start, end, NULL, mat3_identity, contentMask, passEntity );
								}

private:
	typedef struct {
		wallHole_t				shape;
		int						areas[2];		// in front and behind
	} hole_t;

	idList<hole_t>				holes;
	int							numJoined;		// that lead from one area into another one
	const idProjectile *		passing;
	idVec3						passOrigin;
	idVec3						passVelocity;

	bool						Make( const idVec3 &point, const idVec3 &normal, float radius, const idMaterial *hit );
	bool						Through( const idVec3 &point, const idVec3 &dir, float size, idVec3 &exit ) const;
	void						Add( const wallHole_t &shape );
};

extern idWallDamage				wallDamage;

#endif /* !__GAME_WALLDAMAGE_H__ */
