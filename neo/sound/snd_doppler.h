/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SND_DOPPLER_H__
#define __SND_DOPPLER_H__

/*
===============================================================================

	Doppler effect (s_doppler): what comes closer sounds higher, what moves away sounds lower.

	The game never tells the sound system how fast something moves, so the speed is taken from the positions it
	reports. The pitch follows the way that the sound takes, not the straight line: a rocket that flies away
	from you and towards a wall has a lower sound of its own and a higher echo.

===============================================================================
*/

// how something moves, all zero at the start
typedef struct {
	idVec3					velocity;		// meters per second
	idVec3					lastOrigin;		// Doom units
	int						lastTime;		// game time
	bool					hasOrigin;
	bool					hasVelocity;
} soundMotion_t;

const float DOPPLER_ECHO_SPEED = 5.0f;		// meters per second; slower things don't get an echo of their own pitch

bool	Doppler_Enabled( void );

// once per frame; calls without a step in game time change nothing
void	Doppler_UpdateMotion( soundMotion_t &motion, const idVec3 &origin, int gameTime );

// arrive: unit vector from the listener to where the sound comes from. leave: unit vector from the source to where
// the sound that is heard goes. Shorter ones stand for sound that is spread out over many directions.
float	Doppler_Pitch( const soundMotion_t &listener, const idVec3 &arrive, const soundMotion_t &source, const idVec3 &leave );

#endif /* !__SND_DOPPLER_H__ */
