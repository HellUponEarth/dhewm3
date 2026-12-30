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

	Metal, which most of a base is made of, dents where a shot or an explosion
	hits, and at the highest gore level it tears open as well. Rock and concrete
	chip, and get holes that crumble at the highest levels. That goes for the
	level, and for doors, lifts, props and all else with a model that has no
	joints. The renderer changes the picture (renderer/WallHoles.h), this
	decides where and how big, and remembers all of it for everything that has
	to know about it: shots and eyes go through, and a savegame keeps it.

	Collision stays as it is. Nobody can climb through a hole, however large it
	is, or dig a way through the level with many shots.

	The shape of a dent is worked out by the bend lattice, the same one that
	bends doors. That takes too long for every bullet, so a few plates are bent
	once, and each hit takes one of them, turned and scaled.

	What is flat and solid, like a wall, moves with everything behind the dent.
	Pipes, rough rock and most props are neither, HitSoft() presses them in like
	clay.

	To change what makes holes at which gore level, see BulletRadius() and
	BlastRadius(); for dents HitMetal(), for chips HitSoft(), for what counts as
	metal IsMetal().

===============================================================================
*/

class idProjectile;

class idWallDamage {
public:
								idWallDamage( void ) { passing = NULL; numJoined = 0; }

	void						Clear( void );
	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile );
	void						RestoreEntities( void );	// when they have their models back

	// A projectile hit something. True = it flies on through a hole that is there already, and nothing is hit.
	bool						PassProjectile( idProjectile *projectile, const trace_t &collision, const idVec3 &velocity );
	// after its physics ran: puts the projectile on the other side
	void						FinishPass( idProjectile *projectile );

	void						BulletHit( const idProjectile *projectile, const char *damageDefName, const trace_t &collision );
	void						Explosion( const idVec3 &origin, const idDict &damageDef );
	// Of a bullet mark. 0 at a hole, where it would hang in the air or paint the inside black, and small in a dent, which it
	// would hide.
	float						MarkSize( const trace_t &collision ) const;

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
		idEntityPtr<idEntity>	entity;			// that has the shape's model, if it has one
	} hole_t;

	// what was hit, in the space of its model
	typedef struct {
		idVec3					point;
		idVec3					normal;
		const idMaterial *		material;
		bool					floor;			// somebody can stand on it
		idEntity *				entity;			// NULL = the level
	} target_t;

	idList<hole_t>				holes;
	idList<idEntity *>			waiting;		// of a savegame, one for each hole, NULL = the level
	int							numJoined;		// that lead from one area into another one
	const idProjectile *		passing;
	idVec3						passOrigin;
	idVec3						passVelocity;

	void						Hit( const trace_t &collision, float bend, float bendRadius, float radius );
	bool						HitMetal( const target_t &target, float bend, float bendRadius, float radius );
	bool						HitSoft( const target_t &target, float bend, float bendRadius, bool chip );
	float						BendAt( const target_t &target, const idVec3 &point ) const;
	bool						Make( const idVec3 &point, const idVec3 &normal, float radius, const idMaterial *hit );
	bool						Through( const idVec3 &point, const idVec3 &dir, float size, idVec3 &exit ) const;
	void						Add( const wallHole_t &shape, idEntity *entity );
};

extern idWallDamage				wallDamage;

#endif /* !__GAME_WALLDAMAGE_H__ */
