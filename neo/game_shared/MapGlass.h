/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_MAPGLASS_H__
#define __GAME_MAPGLASS_H__

/*
===============================================================================

	Map Glass

	Windows that are plain scenery in the original levels, but should break. The
	levels themselves stay untouched: people have their own edited copies of them,
	and the pathfinding data belongs to the exact map file.

===============================================================================
*/

									// spawns the entity as breakable glass if it is one of those windows. False = spawn it as usual
bool								MapGlass_Spawn( const char *mapName, const idDict &args );

#endif /* !__GAME_MAPGLASS_H__ */
