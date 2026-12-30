/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_GORELEVEL_H__
#define __GAME_GORELEVEL_H__

/*
===============================================================================

	Gore level

	One setting for all of the gore: g_gore, "Gore Amount" in the menu. Standard is a calm look of its own, in which a
	weapon marks a body where it hits and only the heavy ones take it apart. 2X, 4X and 8X are the steps up to 16X, where
	every factor is 1: the look all the g_tear* settings were made for. To tune a level, change its row in GoreLevel.cpp.

	Blood asks idGoreManager::Amount() instead. Cuts land and divide the same at every level, only their edges change.

===============================================================================
*/

typedef struct {
	float			toughness;		// damage it takes to tear flesh off or to break a bone
	float			through;		// how much harder it is on top of that to blow a hole right through or a body in two
	float			boost;			// how much a shotgun or an explosion tears on top of its damage
	float			bullet;			// size of a hole a bullet makes
	float			exit;			// how much wider it is on the way out
	float			hole;			// size of what a shotgun or an explosion tears out
	float			parts;			// how many pieces an explosion or the super shotgun makes of a body
	float			speed;			// of the parts that fly off
	float			rip;			// ragged edges and strands along a cut
	float			stretch;		// how far flesh stretches before it tears
	float			dangle;			// how often flesh or a jaw stays hanging
	float			gutsOnKill;		// chance that a killing shot into the body brings the guts out, without a tear
	int				gutStrands;		// at once, out of a belly that is open
	float			organs;			// chance that organs come out of a hole
	int				organsAtOnce;
	float			dent;			// how deep a shot or an explosion presses in a metal wall
} goreLevel_t;

// the row of g_gore. With 0 there is no gore at all, see idTearManager::CanTear
const goreLevel_t &	GoreLevel( void );

#endif /* !__GAME_GORELEVEL_H__ */
