// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include <string.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "framework/CrashReport.h"
#include "sys/LogFile.h"

static const size_t	LOGFILE_MAX_WAITING = 4 * 1024 * 1024;	// more is dropped while the drive doesn't answer
static const int	LOGFILE_COLLECT_MSEC = 100;				// one write for many lines; a crash loses no more than this

typedef struct {
	FILE *					file;
	std::mutex				lock;
	std::condition_variable	wake;			// for the thread
	std::condition_variable	idle;			// for LogFile_Stop
	std::string				waiting;
	size_t					numDropped;
	bool					writing;
	bool					stopped;
} logFile_t;

// never freed: the thread may still hang in a write when the process ends
static logFile_t *			logFile = NULL;

/*
====================
LogFile_Thread
====================
*/
static void LogFile_Thread( logFile_t *log ) {
	CrashReport_InitThread( "log" );

	std::string text;
	std::unique_lock<std::mutex> guard( log->lock );
	while ( true ) {
		log->wake.wait( guard, [log] { return !log->waiting.empty(); } );
		log->wake.wait_for( guard, std::chrono::milliseconds( LOGFILE_COLLECT_MSEC ), [log] { return log->stopped; } );

		text.clear();
		text.swap( log->waiting );
		if ( log->numDropped > 0 ) {
			text += "\n(" + std::to_string( log->numDropped ) + " bytes of the log are missing here, the drive took too long)\n";
			log->numDropped = 0;
		}
		log->writing = true;
		guard.unlock();

		fwrite( text.data(), 1, text.size(), log->file );
		fflush( log->file );

		guard.lock();
		log->writing = false;
		log->idle.notify_all();
	}
}

/*
====================
LogFile_Start
====================
*/
void LogFile_Start( FILE *file ) {
	logFile_t *log = new logFile_t();
	log->file = file;
	try {
		std::thread( LogFile_Thread, log ).detach();
	} catch ( const std::exception & ) {
		delete log;		// no thread to be had, LogFile_Write goes on writing directly
		return;
	}
	logFile = log;
}

/*
====================
LogFile_Write
====================
*/
void LogFile_Write( const char *text ) {
	logFile_t *log = logFile;
	if ( log == NULL ) {
		fputs( text, stdout );
		return;
	}
	const size_t length = strlen( text );
	if ( length == 0 ) {
		return;
	}
	std::lock_guard<std::mutex> guard( log->lock );
	if ( log->stopped ) {
		return;
	}
	if ( log->numDropped > 0 || log->waiting.size() + length > LOGFILE_MAX_WAITING ) {	// one gap, not many small ones
		log->numDropped += length;
		return;
	}
	log->waiting.append( text, length );
	log->wake.notify_one();
}

/*
====================
LogFile_Stop
====================
*/
bool LogFile_Stop( int maxMsec ) {
	logFile_t *log = logFile;
	if ( log == NULL ) {
		return true;
	}
	std::unique_lock<std::mutex> guard( log->lock );
	log->stopped = true;
	log->wake.notify_one();
	return log->idle.wait_for( guard, std::chrono::milliseconds( maxMsec ), [log] { return log->waiting.empty() && !log->writing; } );
}
