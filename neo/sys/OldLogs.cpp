// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

#include "sys/OldLogs.h"

namespace fs = std::filesystem;

static const int	OLDLOGS_KEPT = 200;		// a playthrough in short sittings, at some hundred KB each

/*
====================
IsOldFile

	only files named by OldFiles_Keep are ever deleted, whatever else the player puts into the folder
====================
*/
static bool IsOldFile( const std::string &name, const char *extension ) {
	const std::string pattern = std::string( "0000-00-00_00-00-00" ) + extension;
	if ( name.size() != pattern.size() ) {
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
OldFiles_List
====================
*/
std::vector<std::string> OldFiles_List( const char *folder, const char *extension ) {
	std::error_code error;
	std::vector<std::string> old;
	for ( fs::directory_iterator it( folder, error ), end; !error && it != end; it.increment( error ) ) {
		// compared as UTF-8, because string() throws at names that the system's code page can't express
		const auto utf8 = it->path().filename().u8string();
		const std::string name( utf8.begin(), utf8.end() );
		if ( IsOldFile( name, extension ) ) {
			old.push_back( name );
		}
	}
	std::sort( old.begin(), old.end() );	// the names sort by time
	return old;
}

/*
====================
IsEqual
====================
*/
static bool IsEqual( const fs::path &a, const fs::path &b ) {
	std::ifstream fileA( a, std::ios::binary ), fileB( b, std::ios::binary );
	return fileA && fileB && std::equal( std::istreambuf_iterator<char>( fileA ), std::istreambuf_iterator<char>(),
			std::istreambuf_iterator<char>( fileB ), std::istreambuf_iterator<char>() );
}

/*
====================
OldFiles_Keep
====================
*/
void OldFiles_Keep( const char *file, const char *folder, const char *extension, int numKept ) {
	try {
		struct stat info;
		if ( stat( file, &info ) != 0 || info.st_size == 0 ) {
			return;
		}
		const time_t written = info.st_mtime;
		const struct tm *local = localtime( &written );
		char name[64];
		if ( !local || !strftime( name, sizeof( name ), "%Y-%m-%d_%H-%M-%S", local ) ) {
			return;
		}
		const fs::path to( folder );
		std::error_code error;
		fs::create_directories( to, error );
		const std::vector<std::string> before = OldFiles_List( folder, extension );
		if ( !before.empty() && IsEqual( file, to / before.back() ) ) {
			return;
		}
		// a copy, because the file is still needed under its usual name
		fs::copy_file( file, to / ( std::string( name ) + extension ), fs::copy_options::skip_existing, error );

		const std::vector<std::string> old = OldFiles_List( folder, extension );
		for ( size_t i = 0; i + numKept < old.size(); i++ ) {
			fs::remove( to / old[i], error );
		}
	} catch ( const std::exception & ) {
		// a copy is not worth stopping the game for
	}
}

/*
====================
OldLogs_Keep
====================
*/
void OldLogs_Keep( const char *folder, const char *logName ) {
	try {
		const fs::path path( folder );
		OldFiles_Keep( ( path / logName ).string().c_str(), ( path / "logs" ).string().c_str(), ".txt", OLDLOGS_KEPT );
	} catch ( const std::exception & ) {
		// a log is not worth stopping the game for
	}
}
