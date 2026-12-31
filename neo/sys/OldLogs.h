// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __OLDLOGS_H__
#define __OLDLOGS_H__

#include <string>
#include <vector>

// Call it before a new log is started: puts a copy of the finished one into the folder "logs" beside it, named after the
// time it was last written to, such as 2026-12-29_19-39-05.txt. The game itself only keeps the last two sessions, which is
// too few to look back on a whole playthrough. Never fails the start of the game: what can't be copied is left out.
void OldLogs_Keep( const char *folder, const char *logName );

// The same for any file: copies it into a folder, named after the time it was last written to, unless the newest copy there
// is equal. Only the newest numKept copies stay.
void OldFiles_Keep( const char *file, const char *folder, const char *extension, int numKept );

// The names of these copies, oldest first.
std::vector<std::string> OldFiles_List( const char *folder, const char *extension );

#endif /* !__OLDLOGS_H__ */
