// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __SETTINGSBACKUP_H__
#define __SETTINGSBACKUP_H__

/*
===============================================================================

	Copies of the settings, one for each session that changed something, in the folder "settings_backups" beside them.

===============================================================================
*/

// Call it before the settings are loaded. Makes a backup of them and returns the file to load: the settings, or the
// newest good backup if they are damaged.
idStr		SettingsBackup_FileToLoad( void );

// Newest first, named after the time the settings were written, such as 2026-12-30_19-35-24.
void		SettingsBackup_List( idStrList &names );

// Loads one of them, after making a backup of the settings as they are now.
void		SettingsBackup_Restore( const char *name );

void		SettingsBackup_Restore_f( const idCmdArgs &args );

#endif /* !__SETTINGSBACKUP_H__ */
