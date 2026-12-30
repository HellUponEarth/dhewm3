// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>
#include <vector>

#include "sys/platform.h"
#include "sys/OldLogs.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h"
#include "framework/Licensee.h"
#include "framework/SafeFile.h"
#include "framework/SettingsBackup.h"

static idCVar com_settingsBackups( "com_settingsBackups", "100", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER, "how many backups of the settings to keep, 0 = make none", 0, 1000 );

static const char	BACKUP_FOLDER[] = "settings_backups";

/*
====================
IsDamaged
====================
*/
static bool IsDamaged( const char *relativePath, bool ifMissing ) {
	idFile *file = fileSystem->OpenExplicitFileRead( fileSystem->RelativePathToOSPath( relativePath, "fs_configpath" ) );
	if ( file == NULL ) {
		return ifMissing;
	}
	const bool damaged = SafeFile_IsDamaged( file, true );
	fileSystem->CloseFile( file );
	return damaged;
}

/*
====================
MakeBackup
====================
*/
static void MakeBackup( void ) {
	if ( com_settingsBackups.GetInteger() > 0 ) {
		const idStr settings = fileSystem->RelativePathToOSPath( CONFIG_FILE, "fs_configpath" );
		const idStr folder = fileSystem->RelativePathToOSPath( BACKUP_FOLDER, "fs_configpath" );
		OldFiles_Keep( settings, folder, ".cfg", com_settingsBackups.GetInteger() );
	}
}

/*
====================
SettingsBackup_List
====================
*/
void SettingsBackup_List( idStrList &names ) {
	const std::vector<std::string> files = OldFiles_List( fileSystem->RelativePathToOSPath( BACKUP_FOLDER, "fs_configpath" ), ".cfg" );
	names.Clear();
	for ( size_t i = files.size(); i-- > 0; ) {
		idStr name = files[i].c_str();
		names.Append( name.StripFileExtension() );
	}
}

/*
====================
SettingsBackup_FileToLoad

	A file that is missing altogether is no damage: deleting it is how players go back to the standard settings.
====================
*/
idStr SettingsBackup_FileToLoad( void ) {
	if ( !IsDamaged( CONFIG_FILE, false ) ) {
		MakeBackup();
		return CONFIG_FILE;
	}
	idStrList names;
	SettingsBackup_List( names );
	for ( int i = 0; i < names.Num(); i++ ) {
		const idStr backup = va( "%s/%s.cfg", BACKUP_FOLDER, names[i].c_str() );
		if ( !IsDamaged( backup, true ) ) {
			common->Warning( "The settings in " CONFIG_FILE " are damaged, using the backup %s", names[i].c_str() );
			return backup;
		}
	}
	common->Warning( "The settings in " CONFIG_FILE " are damaged and there is no backup" );
	return CONFIG_FILE;
}

/*
====================
SettingsBackup_Restore
====================
*/
void SettingsBackup_Restore( const char *name ) {
	const idStr backup = va( "%s/%s.cfg", BACKUP_FOLDER, name );
	if ( IsDamaged( backup, true ) ) {
		common->Printf( "There is no usable backup '%s'\n", name );
		return;
	}
	common->WriteConfigToFile( CONFIG_FILE );
	SafeFile_Finish();
	MakeBackup();
	cmdSystem->BufferCommandText( CMD_EXEC_INSERT, va( "exec \"%s\"\n", backup.c_str() ) );
}

/*
====================
SettingsBackup_Restore_f
====================
*/
void SettingsBackup_Restore_f( const idCmdArgs &args ) {
	idStrList names;
	SettingsBackup_List( names );
	const int num = atoi( args.Argv( 1 ) );
	if ( args.Argc() == 2 && num >= 1 && num <= names.Num() ) {
		SettingsBackup_Restore( names[num - 1] );
		return;
	}
	for ( int i = 0; i < names.Num(); i++ ) {
		common->Printf( "%3d  %s\n", i + 1, names[i].c_str() );
	}
	common->Printf( "%d backups. restoreSettings <number> loads one\n", names.Num() );
}
