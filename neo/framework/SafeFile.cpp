// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <errno.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "sys/platform.h"
#include "idlib/hashing/CRC32.h"
#include "framework/Common.h"
#include "framework/CrashReport.h"
#include "framework/CVarSystem.h"
#include "framework/File.h"
#include "framework/FileSystem.h"
#include "framework/Session.h"
#include "framework/SafeFile.h"

namespace fs = std::filesystem;
typedef std::chrono::steady_clock	safeClock_t;

static idCVar com_saveBackups( "com_saveBackups", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL, "keep the previous version of a savegame that is overwritten, and load it if the new one is damaged" );

static const char	SAFEFILE_END[] = "\n// end of file, ";	// a comment, because settings are run as commands
static const int	SAFEFILE_END_MAX = 64;
static const int	SAFEFILE_BEGIN_WITHIN = 256 * 1024;
static const int	SAFEFILE_MIN_SAVEGAME = 16 * 1024;			// cut off before the mark if it is smaller
static const int	SAFEFILE_DELAY_MSEC = 1000;
static const int	SAFEFILE_LOCKED_MSEC = 10000;			// OneDrive and virus scanners hold on to new files for a moment

struct safeJob_t {
	std::string				name;			// relative path
	std::string				path;
	std::string				backup;			// empty for none
	std::string				data;
	safeFile_t				type;
	safeClock_t::time_point	due;
};

struct safeFiles_t {
	std::mutex				lock;
	std::condition_variable	wake;			// for the thread
	std::condition_variable	written;		// for whoever waits for a file
	std::deque<safeJob_t>	waiting;
	std::string				writing;		// name of the file that is being written
	int						numInHurry;		// how many wait for a file, so don't delay any
	std::vector<std::string> errors;
	std::vector<std::string> saveErrors;
};

// never freed: the thread may still hang in a write when the process ends
static std::atomic<safeFiles_t *> safeFiles( NULL );
static idStrList			messages;		// main thread only

/*
====================
WriteThrough

	Returns once the drive has the data, not just Windows. Otherwise a power cut could leave the new name with nothing
	behind it.
====================
*/
static bool WriteThrough( const std::string &path, const std::string &data ) {
	FILE *f = fopen( path.c_str(), "wb" );
	if ( f == NULL ) {
		return false;
	}
	bool ok = fwrite( data.data(), 1, data.size(), f ) == data.size();
	ok = fflush( f ) == 0 && ok;
#ifdef _WIN32
	ok = _commit( _fileno( f ) ) == 0 && ok;
#else
	ok = fsync( fileno( f ) ) == 0 && ok;
#endif
	return fclose( f ) == 0 && ok;
}

/*
====================
IsDamaged
====================
*/
static bool IsDamaged( const char *data, size_t size, bool edited ) {
	if ( size == 0 || data[0] == '\0' ) {		// zeros are what a power cut can leave of a file
		return true;
	}
	const char *end = data + size;
	const char *beginMark = SAFEFILE_BEGIN;
	const char *searchEnd = data + Min( size, (size_t)SAFEFILE_BEGIN_WITHIN );
	if ( std::search( data, searchEnd, beginMark, beginMark + strlen( beginMark ) ) == searchEnd ) {
		return !edited && size < SAFEFILE_MIN_SAVEGAME;		// from an older build, nothing else is known about it
	}
	const char *mark = std::find_end( data, end, SAFEFILE_END, SAFEFILE_END + strlen( SAFEFILE_END ) );
	if ( mark == end || edited ) {
		return mark == end;
	}
	int savedSize = 0;
	unsigned int savedChecksum = 0;
	const std::string line( mark + strlen( SAFEFILE_END ), end );
	return line.size() > SAFEFILE_END_MAX
			|| sscanf( line.c_str(), "%d bytes, checksum %x", &savedSize, &savedChecksum ) != 2
			|| savedSize != mark - data
			|| savedChecksum != CRC32_BlockChecksum( data, savedSize );
}

/*
====================
ReadAll
====================
*/
static bool ReadAll( const std::string &path, std::string &data ) {
	FILE *f = fopen( path.c_str(), "rb" );
	if ( f == NULL ) {
		return false;
	}
	std::vector<char> buffer( 1024 * 1024 );
	data.clear();
	for ( size_t num; ( num = fread( buffer.data(), 1, buffer.size(), f ) ) > 0; ) {
		data.append( buffer.data(), num );
	}
	const bool ok = ferror( f ) == 0;
	fclose( f );
	return ok;
}

/*
====================
Replace

	At every moment there is a complete file under the name. Returns what went wrong, or nothing.
====================
*/
static std::string Replace( const std::string &path, const std::string &data, const std::string &backup ) {
	const std::string temp = path + ".new";
	std::error_code error;

	fs::create_directories( fs::path( path ).parent_path(), error );
	if ( !WriteThrough( temp, data ) ) {
		const std::string reason = strerror( errno );
		fs::remove( temp, error );
		return reason;
	}

	// a damaged file must not take the place of a good backup. Without a backup the new file still counts
	std::string old;
	if ( !backup.empty() && ReadAll( path, old ) && !IsDamaged( old.data(), old.size(), false ) ) {
		Replace( backup, old, "" );
	}

	const safeClock_t::time_point giveUp = safeClock_t::now() + std::chrono::milliseconds( SAFEFILE_LOCKED_MSEC );
	while ( true ) {
		fs::rename( temp, path, error );
		if ( !error || safeClock_t::now() > giveUp ) {
			break;
		}
		std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
	}
	if ( error ) {
		// what can't be replaced can sometimes still be overwritten
		fs::copy_file( temp, path, fs::copy_options::overwrite_existing, error );
		if ( error ) {
			const std::string reason = error.message();
			fs::remove( temp, error );
			return reason;
		}
		fs::remove( temp, error );
	}
	return "";
}

/*
====================
WriteJob
====================
*/
static std::string WriteJob( const safeJob_t &job ) {
	try {
		return Replace( job.path, job.data, job.backup );
	} catch ( const std::exception &e ) {
		return e.what();
	}
}

/*
====================
SafeFile_Thread
====================
*/
static void SafeFile_Thread( safeFiles_t *files ) {
	CrashReport_InitThread( "safe files" );

	std::unique_lock<std::mutex> guard( files->lock );
	while ( true ) {
		if ( files->waiting.empty() ) {
			files->wake.wait( guard );
			continue;
		}
		std::deque<safeJob_t>::iterator next = files->waiting.begin();
		if ( files->numInHurry == 0 ) {
			next = std::min_element( files->waiting.begin(), files->waiting.end(), []( const safeJob_t &a, const safeJob_t &b ) { return a.due < b.due; } );
			const safeClock_t::time_point due = next->due;
			if ( due > safeClock_t::now() ) {
				files->wake.wait_until( guard, due );
				continue;
			}
		}
		const safeJob_t job = std::move( *next );
		files->waiting.erase( next );
		files->writing = job.name;
		guard.unlock();

		const std::string error = WriteJob( job );

		guard.lock();
		files->writing.clear();
		if ( !error.empty() ) {
			( job.type == SAFEFILE_SAVEGAME ? files->saveErrors : files->errors ).push_back( "Couldn't write " + job.name + ": " + error );
		}
		files->written.notify_all();
	}
}

/*
====================
AddJob
====================
*/
static void AddJob( safeJob_t &job ) {
	safeFiles_t *files = safeFiles;
	if ( files == NULL ) {
		files = new safeFiles_t();
		try {
			std::thread( SafeFile_Thread, files ).detach();
		} catch ( const std::exception & ) {
			delete files;		// no thread to be had, so the game waits for the drive
			const std::string error = WriteJob( job );
			if ( !error.empty() ) {
				common->Warning( "Couldn't write %s: %s", job.name.c_str(), error.c_str() );
			}
			return;
		}
		safeFiles = files;
	}

	std::lock_guard<std::mutex> guard( files->lock );
	for ( size_t i = 0; i < files->waiting.size(); i++ ) {
		if ( files->waiting[i].path == job.path ) {		// nobody has seen that version yet
			job.due = files->waiting[i].due;
			files->waiting[i] = std::move( job );
			return;
		}
	}
	files->waiting.push_back( std::move( job ) );
	files->wake.notify_one();
}

/*
===============================================================================

	idFile_Safe

===============================================================================
*/

class idFile_Safe : public idFile_Memory {
public:
							idFile_Safe( const char *relativePath, safeFile_t type, const char *basePath );
	virtual					~idFile_Safe( void );

private:
	safeJob_t				job;
};

/*
====================
idFile_Safe::idFile_Safe
====================
*/
idFile_Safe::idFile_Safe( const char *relativePath, safeFile_t type, const char *basePath ) : idFile_Memory( relativePath ) {
	job.name = relativePath;
	job.path = fileSystem->RelativePathToOSPath( relativePath, basePath );
	job.type = type;
	if ( type == SAFEFILE_SAVEGAME ) {
		SetGranularity( 4 * 1024 * 1024 );		// savegames have many MB, and all is copied each time it grows
		if ( com_saveBackups.GetBool() ) {
			const fs::path path = job.path;
			job.backup = ( path.parent_path() / "backup" / path.filename() ).string();
		}
	} else if ( type == SAFEFILE_SETTINGS ) {
		Printf( "// %s: the last line shows that the file is complete\n", SAFEFILE_BEGIN );
	}
}

/*
====================
idFile_Safe::~idFile_Safe

	the file is complete, off it goes
====================
*/
idFile_Safe::~idFile_Safe( void ) {
	job.data.assign( GetDataPtr() ? GetDataPtr() : "", Length() );
	if ( job.type != SAFEFILE_PLAIN ) {
		char line[SAFEFILE_END_MAX];
		idStr::snPrintf( line, sizeof( line ), "%d bytes, checksum %08x\n", Length(), CRC32_BlockChecksum( GetDataPtr(), Length() ) );
		job.data += SAFEFILE_END;
		job.data += line;
	}
	job.due = safeClock_t::now() + std::chrono::milliseconds( job.type == SAFEFILE_SAVEGAME ? 0 : SAFEFILE_DELAY_MSEC );
	AddJob( job );
}

/*
====================
SafeFile_OpenWrite
====================
*/
idFile *SafeFile_OpenWrite( const char *relativePath, safeFile_t type, const char *basePath ) {
	fileSystem->ClearDirCache();
	return new idFile_Safe( relativePath, type, basePath );
}

/*
====================
SafeFile_IsDamaged
====================
*/
bool SafeFile_IsDamaged( idFile *file, bool edited ) {
	std::string data( file->Length(), '\0' );
	const bool complete = data.empty() || file->Read( &data[0], (int)data.size() ) == (int)data.size();
	file->Seek( 0, FS_SEEK_SET );
	return !complete || IsDamaged( data.data(), data.size(), edited );
}

/*
====================
WaitWhile
====================
*/
template< class condition_t >
static void WaitWhile( condition_t condition ) {
	safeFiles_t *files = safeFiles;
	if ( files == NULL ) {
		return;
	}
	std::unique_lock<std::mutex> guard( files->lock );
	if ( !condition( files ) ) {
		return;
	}
	files->numInHurry++;
	files->wake.notify_one();
	files->written.wait( guard, [&condition, files] { return !condition( files ); } );
	files->numInHurry--;
	guard.unlock();
	fileSystem->ClearDirCache();	// may have been filled before the file was there
}

/*
====================
SafeFile_WaitFor
====================
*/
void SafeFile_WaitFor( const char *relativePath ) {
	WaitWhile( [relativePath]( const safeFiles_t *files ) {
		if ( idStr::Icmp( files->writing.c_str(), relativePath ) == 0 ) {
			return true;
		}
		for ( size_t i = 0; i < files->waiting.size(); i++ ) {
			if ( idStr::Icmp( files->waiting[i].name.c_str(), relativePath ) == 0 ) {
				return true;
			}
		}
		return false;
	} );
}

/*
====================
SafeFile_Finish
====================
*/
void SafeFile_Finish( void ) {
	WaitWhile( []( const safeFiles_t *files ) { return !files->waiting.empty() || !files->writing.empty(); } );
}

/*
====================
SafeFile_Replace
====================
*/
bool SafeFile_Replace( const char *osPath, const char *text ) {
	try {
		return Replace( osPath, text, "" ).empty();
	} catch ( const std::exception & ) {
		return false;
	}
}

/*
====================
SafeFile_Tell
====================
*/
void SafeFile_Tell( const char *message ) {
	messages.Append( message );
}

/*
====================
SafeFile_Frame
====================
*/
void SafeFile_Frame( void ) {
	safeFiles_t *files = safeFiles;
	if ( files != NULL ) {
		std::vector<std::string> errors, saveErrors;
		{
			std::lock_guard<std::mutex> guard( files->lock );
			errors.swap( files->errors );
			saveErrors.swap( files->saveErrors );
		}
		for ( size_t i = 0; i < errors.size(); i++ ) {
			common->Warning( "%s", errors[i].c_str() );
		}
		for ( size_t i = 0; i < saveErrors.size(); i++ ) {
			common->Warning( "%s", saveErrors[i].c_str() );
			SafeFile_Tell( va( "The game could not be saved.\n%s\n\nThe previous version of this savegame is unharmed.", saveErrors[i].c_str() ) );
		}
	}
	if ( messages.Num() > 0 ) {
		const idStr message = messages[0];
		messages.RemoveIndex( 0 );
		session->MessageBox( MSG_OK, message, "Savegame", false );
	}
}
