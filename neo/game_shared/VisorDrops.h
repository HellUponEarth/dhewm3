/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_VISORDROPS_H__
#define __GAME_VISORDROPS_H__

#include "Gore.h"

/*
===============================================================================

	What lands on the glass in front of the player's eyes. The renderer keeps the drops, lets them run and dry and draws
	them (renderer/Visor.cpp, r_vkVisor); this only says when something hits the visor and where:

	- blood that bursts out of a body close in front of the player ( g_visorBlood ),
	- water: steam the player walks through beads on the glass, a dripping pipe overhead leaves a drop now and then,
	  and coming up out of water leaves the glass streaming ( g_visorWater ).

	Only for the player at this computer, in first person and outside cutscenes. Nothing is saved or sent over the
	network: it is on the glass for seconds.

	The way to the renderer is its visorSplash command. A function of the renderer would have to be added to an interface
	that every game library is built against.

===============================================================================
*/

class idVisorDrops {
public:
						idVisorDrops( void );

	void				Clear( void );			// a level begins or ends
	void				Think( void );			// once per game frame

	// blood that bursts at origin in the level, amount as idBloodFluid::Burst counts it
	void				Blood( const idVec3 &origin, float amount, bloodKind_t kind );
	// steam or spray at origin, strength 1 = a leak as thick as an arm
	void				Water( const idVec3 &origin, float strength );

private:
	// what waits to be thrown: several hits of one game frame become one splash
	float				blood;
	idVec2				bloodAt;				// on the view, 0..1
	float				bloodSpread;
	float				water;
	idVec2				waterAt;
	int					nextSplash;
	int					nextLook;				// for emitters around the player
	int					nextDrip;
	bool				headUnder;				// the eyes were under water
	idList< idEntityPtr<idEntity> >	emitters;	// steam and drips near the player

	const idPlayer *	Wearer( void ) const;
	bool				OnView( const idPlayer *player, const idVec3 &origin, float range, idVec2 &at, float &nearness ) const;
	void				LookForEmitters( const idPlayer *player );
	void				ThinkEmitters( const idPlayer *player );
	void				Send( const char *kind, float amount, const idVec2 &at, float spread ) const;
};

extern idVisorDrops		visorDrops;

#endif /* !__GAME_VISORDROPS_H__ */
