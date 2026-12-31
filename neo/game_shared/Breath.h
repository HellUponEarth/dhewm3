/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_BREATH_H__
#define __GAME_BREATH_H__

/*
===============================================================================

	Breath

	In a cold room the breath of the player and of everybody alive near them shows: a small cloud from the mouth with
	every breath out. The engine knows how cold a place is (idRenderWorld::Temperature, renderer/RoomTemperature.h);
	this only finds the mouths and breathes. The cloud is smoke of idSmokeParticles, which the renderer's live gas
	takes over, so it drifts, is lit by the lamps around it and is invisible in the dark.

	Nothing is saved: after loading a game everybody simply breathes in first.

===============================================================================
*/

class idActor;
class idLocationEntity;

class idBreath {
public:
							idBreath( void );

	static void				Precache( void );		// while a level loads
	void					Clear( void );
	void					Think( void );			// once per game frame

	// the engine learns the rooms' names and what the map says about their temperature: after the
	// locations are spread over the areas, and after loading a game
	static void				NameRooms( idLocationEntity *const *locations, int numAreas );

private:
	typedef struct {
		idEntityPtr<idActor>	actor;
		int						period;			// msec from one breath out to the next
		int						exhale;			// start of the breath out that shows, 0 = none
		int						next;			// when the next one starts
		float					diversity;
	} breather_t;

	idList<breather_t>		breathers;
	int						nextSearch;
	float					effort;			// of the player, 0 = at rest, 1 = out of breath
	idRandom				random;

	void					Search( const idVec3 &ear );
	static bool				Breathes( const idActor *actor );
	static void				Mouth( const idActor *actor, idVec3 &origin, idMat3 &axis );
};

extern idBreath				breath;

#endif /* !__GAME_BREATH_H__ */
