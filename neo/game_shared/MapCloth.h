/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_MAPCLOTH_H__
#define __GAME_MAPCLOTH_H__

/*
===============================================================================

	Map Cloth

	Old torn cloth in the original levels: sheets over the dead and curtains.
	The levels themselves stay untouched, as with the windows in MapGlass.h.

===============================================================================
*/

// hangs up the cloth of this level. Call it once all its entities are there
void	MapCloth_Spawn( const char *mapName );

#endif /* !__GAME_MAPCLOTH_H__ */
