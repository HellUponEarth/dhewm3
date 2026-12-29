// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "sys/OldLogs.h"

namespace fs = std::filesystem;

static const size_t	OLDLOGS_KEPT = 200;		// a playthrough in short sittings, at some hundred KB each

/*
====================
IsOldLog

	only files named by OldLogs_Keep are ever deleted, whatever else the player puts into the folder
====================
*/
static bool IsOldLog( const std::string &name ) {
	static const char pattern[] = "0000-00-00_00-00-00.txt";
	if ( name.size() != sizeof( pattern ) - 1 ) {
		return false;
	}
	for ( size_t i = 0; i < name.size(); i++ ) {
		if ( pattern[i] == '0' ? ( name[i] < '0' || name[i] > '9' ) : name[i] != pattern[i] ) {
			return false;
		}
	}
	return true;
}

/*
====================
DeleteOldest
====================
*/
static void DeleteOldest( const fs::path &logs ) {
	std::error_code error;
	std::vector<fs::path> old;
	for ( fs::directory_iterator it( logs, error ), end; !error && it != end; it.increment( error ) ) {
		// compared as UTF-8, because string() throws at names that the system's code page can't express
		const auto name = it->path().filename().u8string();
		if ( IsOldLog( std::string( name.begin(), name.end() ) ) ) {
			old.push_back( it->path() );
		}
	}
	if ( error || old.size() <= OLDLOGS_KEPT ) {
		return;
	}
	std::sort( old.begin(), old.end() );	// the names sort by time
	for ( size_t i = 0; i < old.size() - OLDLOGS_KEPT; i++ ) {
		fs::remove( old[i], error );
	}
}

/*
====================
OldLogs_Keep
====================
*/
void OldLogs_Keep( const char *folder, const char *logName ) {
	try {
		const fs::path log = fs::path( folder ) / logName;
		struct stat info;
		if ( stat( log.string().c_str(), &info ) != 0 || info.st_size == 0 ) {
			return;
		}
		const time_t written = info.st_mtime;
		const struct tm *local = localtime( &written );
		char name[64];
		if ( !local || !strftime( name, sizeof( name ), "%Y-%m-%d_%H-%M-%S.txt", local ) ) {
			return;
		}
		const fs::path logs = fs::path( folder ) / "logs";
		std::error_code error;
		fs::create_directories( logs, error );
		// a copy, because crash reports and players look for the last log under its usual name
		fs::copy_file( log, logs / name, fs::copy_options::skip_existing, error );
		DeleteOldest( logs );
	} catch ( const std::exception & ) {
		// a log is not worth stopping the game for
	}
}
