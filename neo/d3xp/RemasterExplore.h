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

#ifndef __GAME_REMASTEREXPLORE_H__
#define __GAME_REMASTEREXPLORE_H__

// Code Modification - Remaster Exploration: make searching the levels pay off, without editing
// any level. Players who skip the lockers, cabinets and PDAs should be short on supplies.
//
//  * open pickups on the main path give g_pathSupplyScale of their ammo, health and armour; items
//    in storage cabinets, lockers and gun racks give g_stashSupplyScale; items monsters drop give
//    g_enemyDropScale; on the levels named in g_lateGameMaps, the path and drop scales are also
//    multiplied by g_lateGameSupplyScale;
//  * every new PDA and video disc raises the maximum health by g_logMaxHealthBonus (up to
//    g_logMaxHealthCap) and heals g_logHealBonus;
//  * health stations hold g_healthStationScale of their charge, and with g_healthStationNeedsPDA
//    they stay offline until the player has picked up a PDA of the level;
//  * bosses (monster_boss_*) get g_bossHealthScale of their health.
//
// Stash items are found when the map is spawned, from what the levels already have: items that
// must be triggered first (cabinet contents), items inside a storage cabinet's bounds, and items
// at gun racks, peg mounts and wall cabinet doors. A level designer can set "d3r_stash" "1" or "0"
// on an item to decide it. The result is kept in the items' spawn args, so it is saved with them.
//
// Everything is single player only and off by default (every scale 1, every bonus 0): the
// d3remaster mod's default.cfg turns it on.

class idEntity;
class idItem;
class idPlayer;
class idAI;

extern idCVar g_defaultResources;	// Code Modification - Default Resources

class idRemasterExplore {
public:
	// once the map's entities are spawned: classifies the items, scales the health stations
	// and notes the level's PDAs
	static void		MapSpawned( void );

	// the factor an item's ammo, health and armour are given with
	static float	SupplyScale( const idItem *item );
	static int		ScaleAmount( int amount, float scale );

	// an item dropped by a monster
	static void		MarkEnemyDrop( idEntity *item );

	// maximum health from the PDAs and videos found so far; called every frame (cheap)
	static void		UpdateMaxHealth( idPlayer *player );
	// a new PDA or video was picked up
	static void		LogFound( idPlayer *player );

	// false while the health station must stay offline (shows the player why)
	static bool		HealthStationPowered( idPlayer *player );

	static void		ScaleBossHealth( idAI *ai );
};
// End of Code Modification - Remaster Exploration

#endif /* !__GAME_REMASTEREXPLORE_H__ */
