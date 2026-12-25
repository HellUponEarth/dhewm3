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
#ifndef __GAME_BLEEDING_H__
#define __GAME_BLEEDING_H__

// Code Modification - Bleed Damage: enemies that lose too much blood die.
//
// Every wound costs an enemy blood after the hit: g_bleedDamage of the hit's damage, most of it at once and
// the rest over g_bleedTime seconds, the way the 3D blood pours out of the wound (BloodFluid.h). A limb that
// comes off a living enemy costs g_bleedLimb of its full health. The blood comes off the enemy's health, and
// the kill counts for whoever shot last.
//
// Only enemies of the player whose def bleeds ("bleed" "1") take part: no bots, turrets or friendly
// characters. A def can opt out with "bleed_damage" "0". Final bosses can only die the way the game says, so
// they never bleed out. Single player only.
//
// The blood still to be lost is kept in the enemy's spawnArgs, which savegames already store, so a loaded game
// goes on bleeding without a savegame format change. The file is the same in game and d3xp.
class idActor;

class idBleeding {
public:
						idBleeding( void ) { nextTime = 0; lastTime = 0; }

	// map start / shutdown
	void				Clear( void );
	// once per game frame
	void				Think( void );
	// idActor::Damage, after the damage was applied
	void				Hit( idActor *actor, idEntity *attacker, int damage, int location );
	// a limb came off
	void				LimbLost( idActor *actor );
	// after a savegame was loaded
	void				Restore( idActor *actor );

private:
	typedef struct {
		idEntityPtr<idEntity> actor;
		idEntityPtr<idEntity> attacker;
		int				location;		// joint of the last hit
		float			blood;			// health it is still going to lose
		float			lost;			// lost, but not yet a whole point of health
	} bleeder_t;

	idList<bleeder_t>	bleeders;
	int					nextTime;
	int					lastTime;

	static bool			CanBleed( idActor *actor );
	bleeder_t &			Find( idActor *actor );
	static void			Store( idActor *actor, const bleeder_t &b );
	bool				Bleed( bleeder_t &b, float share );
};

extern idBleeding		bleeding;
// End of Code Modification - Bleed Damage

#endif /* !__GAME_BLEEDING_H__ */
