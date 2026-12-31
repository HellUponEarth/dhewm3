/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_ELECTRICARCS_H__
#define __GAME_ELECTRICARCS_H__

/*
===============================================================================

	Electric Arcs

	Where the game throws forked arcs and sparks that split in flight: a plasma
	ball that bursts, a lamp or a screen that breaks. The level's own sparking
	panels and cables need nothing from the game, the renderer gives their spark
	bursts an arc by itself, and a level maker places one with a beam entity
	that has "lightning" "1" (idBeam).

	Only the picture and its light, drawn by idRenderWorld::AddArcBurst(): an
	arc hurts nobody, makes no sound and is not saved. g_arcs 0 turns these off.

	To give another thing arcs, call Broken() where it breaks, or add a function
	like PlasmaHit() for a new kind of burst.

===============================================================================
*/

class idElectricArcs {
public:
	// A plasma ball burst on what it hit: forks run over the surface, sparks fly off. Other projectiles get them with
	// "arcs" "1" in their def, "arcs_color" tints them.
	static void			PlasmaHit( const idDict &projectile, const char *projectileName, const trace_t &collision );
	// Something electric broke. It arcs to what is next to it for a moment and throws sparks. dir points out of it.
	static void			Broken( const idVec3 &origin, const idVec3 &dir );
};

#endif /* !__GAME_ELECTRICARCS_H__ */
