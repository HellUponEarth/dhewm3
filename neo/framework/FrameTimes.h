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

===========================================================================
*/

// Code Modification - Slow Frame Log
// Where the time of a frame goes, on the processor and on the graphics card. While the game runs slower than
// com_slowLogFps it writes that to the log by itself, so nobody has to type a command in the middle of a fight.
// The benchmark reads the same sums.

#ifndef __FRAMETIMES_H__
#define __FRAMETIMES_H__

typedef enum {
	FRAMETIME_GAME,			// game logic, all tics of the frame
	FRAMETIME_FRONTEND,		// building the views
	FRAMETIME_BACKEND,		// recording and submitting them, waits not included; runs beside the game logic
	FRAMETIME_GPUWAIT,		// the back end waited until the graphics card had finished an older frame
	FRAMETIME_DISPLAY,		// the back end waited for the display (vsync)
	FRAMETIME_SYNC,			// the main thread waited for the render thread
	FRAMETIME_LIMIT,		// waited on purpose: frame limit, or no tic due
	FRAMETIME_COUNT
} frameTime_t;

// from any thread; a few atomic additions per frame
void		FrameTimes_Add( frameTime_t what, double ms );
void		FrameTimes_AddTic( void );
double		FrameTimes_Ms( frameTime_t what );		// since the program started: take the difference
int			FrameTimes_Tics( void );

void		SlowLog_Frame( void );					// once per frame, on the main thread

#endif /* !__FRAMETIMES_H__ */
// End of Code Modification - Slow Frame Log
