/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_REMASTERHUD_H__
#define __GAME_REMASTERHUD_H__

// modern conveniences drawn over the stock HUD and PDA.
//
//  * subtitles for PDA audio logs and video discs (g_subtitles), read from subtitles/*.subs
//    (the d3remaster tool writes them from the player's own game data);
//  * a hit marker next to the crosshair when a shot lands (g_hitmarker);
//  * a map of the level for the maze like bases (toggleMap), drawn from the AAS navigation data
//    of the level, with markers for the current objectives and the level exit;
//  * gamepad aim assist (g_aimAssist): slowdown and a gentle pull while the look stick aims near
//    an enemy, never for the mouse;
//  * gamepad rumble requests (in_rumble in the engine; joy_rumble turns it on).
//
// Everything is single player presentation: nothing here changes the game state, nothing is saved,
// and all of it is off by default (the d3remaster mod's remaster.cfg turns it on).

class idPlayer;
class idEntity;

/*
===============================================================================

	idRemasterHud

	Everything that is drawn over the original HUD, see above.

===============================================================================
*/

class idRemasterHud {
public:
	// map start and shutdown: forget everything that belongs to the old level
	static void			Clear( void );

	// subtitles of a sound shader that just started on the PDA channel (NULL / unknown = none)
	static void			StartSubtitles( const char *soundShader );
	static void			StopSubtitles( void );

	// the local player's shot damaged an enemy (killed it)
	static void			Hit( bool kill );

	// level map
	// the map is shown inside the open PDA only (inPda); it closes with the PDA
	static void			ToggleMap( bool inPda = false );
	static bool			MapOpen( void );
	static void			ZoomMap( float factor );

	// drawn after the HUD (pdaOpen: after the PDA, which hides the game view)
	static void			Draw( idPlayer *player, bool pdaOpen );

	// called from idPlayer::UpdateViewAngles with the new view angles of this frame; may pull them
	// towards an enemy and sets the stick slowdown for the next frame
	static void			AimAssist( idPlayer *player, idAngles &viewAngles );

	// gamepad rumble, 0..1 for both motors
	static void			Rumble( float low, float high, int ms );
	// rumble for a shot of the given weapon entityDef
	static void			WeaponRumble( const char *weaponDefName, int numProjectiles );
};


#endif /* !__GAME_REMASTERHUD_H__ */
