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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/


#ifndef __CINEMATICHD_H__
#define __CINEMATICHD_H__

#include "renderer/Cinematic.h"

/*
===============================================================================

	Remastered videos (.d3v), played in place of the game's RoQ file.

	tools/d3r/videos.py makes them and describes the file. idCinematicLocal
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
