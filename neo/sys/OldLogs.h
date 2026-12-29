// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __OLDLOGS_H__
#define __OLDLOGS_H__

// Call it before a new log is started: puts a copy of the finished one into the folder "logs" beside it, named after the
// time it was last written to, such as 2026-12-29_19-39-05.txt. The game itself only keeps the last two sessions, which is
// too few to look back on a whole playthrough. Never fails the start of the game: what can't be copied is left out.
void OldLogs_Keep( const char *folder, const char *logName );

#endif /* !__OLDLOGS_H__ */
