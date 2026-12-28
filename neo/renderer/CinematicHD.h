/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


#ifndef __CINEMATICHD_H__
#define __CINEMATICHD_H__

#include "renderer/Cinematic.h"

/*
===============================================================================

	Remastered videos (.d3v), played in place of the game's RoQ file.

	videos.py, a tool of our mod, makes them and describes the file. idCinematicLocal
	owns the player and passes its calls on; it takes the speed from the RoQ
	header, so both versions of a video keep the same time.

===============================================================================
*/

// NULL when there is no remastered version of this RoQ file, or r_hdVideos is 0.
// frameRate is what idCinematicLocal read from the RoQ header
idCinematic *	R_OpenHDCinematic( const char *roqName, bool looping, float frameRate );

// stops the decoder thread and lets go of the textures, before the images are deleted
void			R_ShutdownHDCinematics( void );

#endif /* !__CINEMATICHD_H__ */
