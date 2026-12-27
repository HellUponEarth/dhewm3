/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Crash Reports: Whole file is new. The Windows only parts of sys/crash_public.h.

#ifndef __WIN_CRASH_H__
#define __WIN_CRASH_H__

// first thing in WinMain(): true if this process was the crash watcher of a game, which has ended now
bool	Sys_CrashWatcherMain( void );
// the game ends on purpose, no report about that
void	Sys_CrashCleanExit( void );

// End of Code Modification - Crash Reports

#endif /* !__WIN_CRASH_H__ */
