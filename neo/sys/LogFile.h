// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __LOGFILE_H__
#define __LOGFILE_H__

#include <stdio.h>

/*
===============================================================================

	Writes the log on a thread of its own.

	Windows only returns from a write when the drive has taken it. A drive that is busy or failing can need more than
	a minute for that, and the game stood still as long, because the main thread prints. Now only this thread waits.

===============================================================================
*/

// From now on nothing else may write to the file. Until it is called, LogFile_Write writes to stdout directly.
void LogFile_Start( FILE *file );

// Never waits for the drive. Any thread may call it.
void LogFile_Write( const char *text );

// Before the process ends. Gives the drive up to maxMsec to take the rest, and drops all that is written later.
// Returns false if the thread is still busy with the file, which must not be closed then.
bool LogFile_Stop( int maxMsec );

#endif /* !__LOGFILE_H__ */
