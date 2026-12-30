/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_STEAMLEAKS_H__
#define __GAME_STEAMLEAKS_H__

/*
===============================================================================

	Steam Leaks

	Steam that blows out of a pipe somebody shot a hole into. A leak is one of
	id's steam particles, which the renderer's live gas takes over by itself (see
	Vulkan/vk_gas_effects.cpp), so it bends around what stands in its way. The
	pressure drops until nothing comes out any more.

	Who breaks a pipe calls Add(), and decides what a pipe is. Only a few leaks
	blow at the same time, a new one ends the oldest.

===============================================================================
*/

class idSteamLeaks {
public:
	static void			Precache( void );		// while a level loads
	void				Clear( void );
	void				Save( idSaveGame *savefile ) const;
	void				Restore( idRestoreGame *savefile );
	void				Think( void );			// once per game frame

	// dir points out of the hole, strength 1 = a pipe as thick as an arm. The jet moves with pipe, NULL = the level's own.
	void				Add( const idVec3 &origin, const idVec3 &dir, float strength, idEntity *pipe );

private:
	typedef struct {
		idEntityPtr<idEntity>	pipe;
		bool					bound;			// it had a pipe, so it ends with it
		idVec3					origin;			// in the space of the pipe
		idVec3					dir;
		float					strength;
		int						startTime;
		int						stopTime;		// when the last steam leaves the hole
		qhandle_t				modelDef;		// -1 = not shown yet, also after loading a game
		idSoundEmitter *		emitter;
	} leak_t;

	idList<leak_t>		leaks;

	bool				Show( leak_t &leak );	// false = its pipe is gone
	static void			Free( leak_t &leak );
};

extern idSteamLeaks		steamLeaks;

#endif /* !__GAME_STEAMLEAKS_H__ */
