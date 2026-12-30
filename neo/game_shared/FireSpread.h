/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_FIRESPREAD_H__
#define __GAME_FIRESPREAD_H__

#include "PropMaterial.h"

/*
===============================================================================

	Spreading Fire

	Oil, cloth, paper and wood catch fire, and pass it on. What burns heats what
	is near it, more above it than beside it and nothing behind a wall. Heat that
	comes faster than it is lost lights the next thing. PropMaterial() says what
	a thing is made of, Fuel() how easily that burns and for how long.

	Fire starts at explosions, burning projectiles and exploding barrels, which
	throw burning oil around. Barrels that are shot leak oil. It lies there in
	black pools until something lights it, and a barrel in the flames goes off.

	It always ends. Everything burns once. Then it falls apart (PropBreak.h) or
	stays there, black. The level itself doesn't burn, only so many things burn at the same time, and a fire
	hurts but doesn't stop anybody, so it can't close a way through a level.

	Nobody who is dead or alive catches fire: killed enemies stay as they are and
	give off no embers. Flames are id's own particles, which the live gas of the
	renderer takes over with smoke, heat haze and embers.

	To change how fast it spreads see Fuel() and HeatAround(), for its look
	Show().

===============================================================================
*/

class idFireSpread {
public:
						idFireSpread( void );

	static void			Precache( void );		// while a level loads
	void				Clear( void );
	void				Save( idSaveGame *savefile ) const;
	void				Restore( idRestoreGame *savefile );
	void				Think( void );			// once per game frame

	// Sets something on fire at once. False if it can't burn, has burnt already, or enough is burning.
	bool				Ignite( idEntity *ent, idEntity *attacker );
	// A piece of something is as black as that was, and with burn it goes on burning if that did.
	void				PassOn( idEntity *from, idEntity *to, bool burn );
	bool				IsBurning( const idEntity *ent ) const;

	void				Explosion( const idVec3 &origin, const char *damageDefName, const idDict &damageDef, idEntity *inflictor, idEntity *attacker );
	void				BulletHit( const char *damageDefName, const trace_t &collision, idEntity *attacker );

private:
	static const int	MAX_FLAMES = 3;

	typedef struct {
		idEntityPtr<idEntity>	ent;
		int						pool;			// id of the oil that burns, 0 = ent does
		idEntityPtr<idEntity>	attacker;		// who gets the blame
		propMaterial_t			material;
		int						startTime;
		int						endTime;
		int						nextHeat;
		int						nextHurt;
		// not saved, Show() makes them again
		int						numFlames;
		qhandle_t				flames[MAX_FLAMES];
		qhandle_t				lightDef;
		idSoundEmitter *		emitter;
	} fire_t;

	// something that gets warm
	typedef struct {
		idEntityPtr<idEntity>	ent;
		float					heat;			// 1 = it catches fire
		int						time;
	} warm_t;

	typedef struct {
		idEntityPtr<idEntity>	ent;
		float					charred;
		qhandle_t				modelDef;		// that knows it already
	} burnt_t;

	// oil on the floor
	typedef struct {
		int						id;
		idVec3					origin;
		idVec3					normal;
		float					radius;
		float					full;			// the radius it spreads to
		float					drawn;
		float					heat;
		bool					burnt;
	} pool_t;

	typedef struct {
		idEntityPtr<idEntity>	barrel;
		idVec3					hole;			// in the space of the barrel
		float					oil;			// square units of floor that are left in it
	} leak_t;

	idList<fire_t>		fires;
	idList<warm_t>		warm;
	idList<burnt_t>		burnt;
	idList<pool_t>		pools;
	idList<leak_t>		leaks;
	int					lastPool;
	idRandom			random;					// never gameLocal.random, that would change the game

	int					nextSearch;				// entity to look at next for a fire of the level

	static bool			Enabled( void );
	static bool			CanBurn( const idEntity *ent, propMaterial_t &material );
	bool				IsBurnt( const idEntity *ent ) const;
	pool_t *			FindPool( int id );
	bool				Start( idEntity *ent, int pool, propMaterial_t material, int msec, idEntity *attacker );
	void				End( int index );
	static void			FreePicture( fire_t &fire );
	bool				Place( const fire_t &fire, idBounds &bounds );	// false = what burnt is gone
	void				Show( fire_t &fire, const idBounds &bounds, bool light, bool sound );
	void				Char( idEntity *ent, float charred );

	void				Heat( idEntity *ent, float heat, idEntity *attacker );
	void				HeatPool( pool_t &pool, float heat, idEntity *attacker );
	void				HeatAround( const idBounds &bounds, float seconds, const idEntity *from, int fromPool, idEntity *attacker, bool onlyMoved );
	void				Hurt( fire_t &fire, const idBounds &bounds );

	int					AddOil( const idVec3 &above, float area );		// returns the id of the pool, 0 = no floor there
	void				ThinkOil( void );
	void				DrainPool( pool_t &pool, float done );
	void				Splash( const idVec3 &origin, idEntity *attacker );
	void				FindLevelFires( void );
};

extern idFireSpread		fireSpread;

#endif /* !__GAME_FIRESPREAD_H__ */
