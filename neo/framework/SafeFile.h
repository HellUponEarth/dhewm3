// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __SAFEFILE_H__
#define __SAFEFILE_H__

/*
===============================================================================

	Files that must survive a crash: savegames and settings.

	The usual way empties the old file first and then fills it again, so a crash, a power cut or a full drive in between
	leaves neither the old nor the new one. Here everything is collected in memory. A thread writes it to a second file,
	waits until the drive really has it, and only then lets it take the place of the old one.

	The game never waits for the drive, except when it reads a file that is still on its way.

===============================================================================
*/

class idFile;

typedef enum {
	SAFEFILE_PLAIN,			// written after a second, so that many changes in a row are written once
	SAFEFILE_SETTINGS,		// the same, with a last line that shows it is complete
	SAFEFILE_SAVEGAME		// written at once, with a checksum. The file it replaces goes to the folder "backup" beside it
} safeFile_t;

// Has to stand near the start of a savegame. Tells a file that has lost its end from one made before there were ends.
#define SAFEFILE_BEGIN		"dhewm3_safe_file"

// Never NULL. The file is written once it is closed. One that is not closed, because an error came up, changes nothing.
idFile *	SafeFile_OpenWrite( const char *relativePath, safeFile_t type, const char *basePath = "fs_savepath" );

// True if the file isn't what was written. If a player may have edited it, only a missing end counts.
// The file is read from its start and set back to it.
bool		SafeFile_IsDamaged( idFile *file, bool edited );

void		SafeFile_WaitFor( const char *relativePath );	// until this file is written, if it is on its way
void		SafeFile_Finish( void );						// until all are

// Replaces a file at once, for code that runs before the file system.
bool		SafeFile_Replace( const char *osPath, const char *text );

void		SafeFile_Tell( const char *message );			// shows the player a message in the next frame
void		SafeFile_Frame( void );

#endif /* !__SAFEFILE_H__ */
