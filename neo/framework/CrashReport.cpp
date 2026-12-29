/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The game's half of the crash reports, see
// sys/crash_public.h for the design and sys/win32/win_crash.cpp for the watcher that writes them.

#include "sys/platform.h"
#include "idlib/CmdArgs.h"
#include "idlib/Str.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/Licensee.h"
#include "framework/Atomics.h"
#include "sys/sys_public.h"
#include "sys/crash_public.h"

#include "framework/CrashReport.h"

static idCVar com_crashReport( "com_crashReport", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"write a report to the CrashReports folder next to the game when it crashes, freezes or vanishes (Windows). "
	"0 stops it at once, 1 needs a restart after that. Reports stay on this computer" );
static idCVar com_crashReportShots( "com_crashReportShots", "4", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"small pictures per second that are kept in memory for a crash report, 0 = none", 0, 30 );
static idCVar com_crashReportKeep( "com_crashReportKeep", "10", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"number of crash reports to keep, the oldest are deleted", 1, 100 );
static idCVar com_crashReportFreeze( "com_crashReportFreeze", "20", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"seconds without a frame that count as a freeze (three times that while a level loads), 0 = never", 0, 600 );
static idCVar com_crashReportHitch( "com_crashReportHitch", "150", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"frames that take this many milliseconds are listed in the reports, 0 = none", 0, 10000 );
static idCVar com_crashReportDialog( "com_crashReportDialog", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"show where the report was saved after a crash" );

static crashShared_t *	crs = NULL;			// never goes away again once set: other threads use it

/*
====================
CrashReport_Active
====================
*/
static inline bool CrashReport_Active( void ) {
	return crs != NULL && crs->enabled;
}

static unsigned int		crsLastShot = 0;
static double			crsFrameStart = 0.0;
static bool				crsFrameValid = false;
static bool				crsLogDirty = false;
static unsigned int		crsLastFlush = 0;
static unsigned int		crsLastSettings = 0;

/*
====================
CrashReport_f
====================
*/
static void CrashReport_f( const idCmdArgs &args ) {
	if ( !CrashReport_Active() ) {
		common->Printf( "crash reports are off or not supported on this system\n" );
		return;
	}
	const char *note = args.Argc() > 1 ? args.Args() : "";
	Sys_CrashReport( CRASH_KIND_MANUAL, note );
	if ( crs->reportDir[0] ) {
		common->Printf( "report saved to %s\n", crs->reportDir );
	} else {
		common->Warning( "the report could not be written" );
	}
	crsFrameValid = false;		// not a hitch of the game
}

/*
====================
CrashReport_Settings
====================
*/
static void CrashReport_Settings( void ) {
	crs->dialog = com_crashReportDialog.GetBool();
	crs->keep = com_crashReportKeep.GetInteger();
	crs->freezeSeconds = com_crashReportFreeze.GetInteger();
	if ( !com_crashReport.GetBool() ) {
		crs->enabled = 0;		// the watcher quits
		return;
	}
	// the switches that matter most when a crash has to be told from its settings
	static const char *names[] = { "com_jobs", "r_renderThread", "r_vkParallelRecording", "r_vkAsyncCompute", "com_uncapFPS",
		"r_swapInterval", "r_vkPathTracing", "r_vkGI", "image_streamMode", "s_rayTracing", "g_carve", "g_guts", "g_gore" };
	idStr notes = va( "mod: %s\n", cvarSystem->GetCVarString( "fs_game" )[0] ? cvarSystem->GetCVarString( "fs_game" ) : "none" );
	if ( cvarSystem->GetCVarString( "fs_addons" )[0] ) {
		notes += va( "add-ons: %s\n", cvarSystem->GetCVarString( "fs_addons" ) );
	}
	for ( int i = 0; i < (int)( sizeof( names ) / sizeof( names[0] ) ); i++ ) {
		if ( cvarSystem->Find( names[i] ) ) {
			notes += va( "%s %s\n", names[i], cvarSystem->GetCVarString( names[i] ) );
		}
	}
	idStr::Copynz( crs->notes, notes.c_str(), sizeof( crs->notes ) );
}

/*
====================
CrashReport_Init
====================
*/
void CrashReport_Init( void ) {
	cmdSystem->AddCommand( "crashReport", CrashReport_f, CMD_FL_SYSTEM,
		"writes a report of the running game (picture, log, hardware, background apps), with an optional note" );
	crs = Sys_CrashShared();
	if ( !crs ) {
		return;
	}
	idStr::Copynz( crs->version, cvarSystem->GetCVarString( "si_version" ), sizeof( crs->version ) );
	const idStr config = fileSystem->RelativePathToOSPath( CONFIG_FILE, "fs_configpath" );
	idStr::Copynz( crs->configPath, config.c_str(), sizeof( crs->configPath ) );
	CrashReport_InitThread( "main" );
	CrashReport_Settings();
	crs->heartbeat = Sys_CrashTime() | 1;
}

#if defined( _MSC_VER )
	static __declspec( thread ) crashThread_t *	crsThread = NULL;
#else
	static __thread crashThread_t *				crsThread = NULL;
#endif

/*
====================
CrashReport_InitThread
====================
*/
void CrashReport_InitThread( const char *name ) {
	crsThread = Sys_CrashInitThread( name );
}

/*
====================
CrashReport_Note
====================
*/
unsigned long long CrashReport_Note( crashNote_t note, unsigned long long name ) {
	if ( !crsThread ) {
		return 0;
	}
	const unsigned long long old = crsThread->notes[note];
	crsThread->notes[note] = name;
	return old;
}

/*
====================
CrashReport_Heartbeat
====================
*/
void CrashReport_Heartbeat( void ) {
	if ( CrashReport_Active() && crs->heartbeat ) {
		crs->heartbeat = Sys_CrashTime() | 1;	// 0 means not watched
	}
}

/*
====================
CrashReport_StopWatching
====================
*/
void CrashReport_StopWatching( void ) {
	if ( crs ) {
		crs->heartbeat = 0;
	}
}

// The phase that took longest in this frame is what a hitch is blamed on. Main thread only.
static const char *	crsPhase = "starting";
static double		crsPhaseStart = 0.0;
static const char *	crsLongestPhase = "starting";
static double		crsLongestMsec = 0.0;

/*
====================
CrashReport_Phase
====================
*/
const char *CrashReport_Phase( const char *phase ) {
	const char *old = crsPhase;
	crsPhase = phase;
	if ( CrashReport_Active() ) {
		const double now = Sys_MillisecondsPrecise();
		if ( now - crsPhaseStart > crsLongestMsec ) {
			crsLongestMsec = now - crsPhaseStart;
			crsLongestPhase = old;
		}
		crsPhaseStart = now;
		idStr::Copynz( crs->phase, phase, sizeof( crs->phase ) );
	}
	return old;
}

/*
====================
CrashReport_Frame
====================
*/
void CrashReport_Frame( void ) {
	if ( !CrashReport_Active() ) {
		return;
	}
	CrashReport_Heartbeat();
	const unsigned int now = Sys_CrashTime();

	CrashReport_Phase( "between frames" );

	// frame times, and the ones the player felt
	const double precise = Sys_MillisecondsPrecise();
	if ( crsFrameValid && !crs->loading ) {
		const double msec = precise - crsFrameStart;
		const int n = crs->frameCount;
		crs->frameMs10[n & ( CRASH_NUM_FRAMES - 1 )] = (unsigned short)Min( msec * 10.0, 65535.0 );
		crs->frameCount = n + 1;
		const int limit = com_crashReportHitch.GetInteger();
		if ( limit > 0 && msec >= limit ) {
			crashHitch_t &hitch = crs->hitches[(unsigned int)crs->hitchCount % CRASH_NUM_HITCHES];
			hitch.time = now;
			hitch.msec = (int)msec;
			idStr::Copynz( hitch.phase, crsLongestPhase, sizeof( hitch.phase ) );
			crs->hitchCount = crs->hitchCount + 1;
		}
	}
	crsFrameStart = precise;
	crsLongestMsec = 0.0;
	crsFrameValid = !crs->loading;

	// stdout is fully buffered on Windows (its line buffered mode doesn't exist there), so the log file used to
	// end long before the crash
	if ( crsLogDirty && now - crsLastFlush > 250 ) {
		crsLogDirty = false;
		crsLastFlush = now;
		fflush( stdout );
	}
	if ( now - crsLastSettings > 1000 ) {
		crsLastSettings = now;
		CrashReport_Settings();
	}
}

static bool crsSkipLog = false;

/*
====================
CrashReport_SkipLog
====================
*/
void CrashReport_SkipLog( bool skip ) {
	crsSkipLog = skip;
}

/*
====================
CrashReport_Log
====================
*/
void CrashReport_Log( const char *text ) {
	if ( crsSkipLog && Sys_IsMainThread() ) {
		return;
	}
	// before CrashReport_Init() too: the log starts before the cvars exist
	crashShared_t *s = Sys_CrashShared();
	if ( !s || !s->enabled || !text ) {
		return;
	}
	const int len = (int)strlen( text );
	if ( len <= 0 || len > CRASH_LOG_SIZE / 2 ) {
		return;
	}
	// each writer owns the bytes it reserved, no lock is needed
	const unsigned int start = (unsigned int)ATOMIC_ADD( (idAtomicInt_t *)&s->logPos, len );
	const unsigned int at = start & ( CRASH_LOG_SIZE - 1 );
	const int first = Min( len, CRASH_LOG_SIZE - (int)at );
	memcpy( s->log + at, text, first );
	memcpy( s->log, text + first, len - first );
	crsLogDirty = true;
}

/*
====================
CrashReport_Recent
====================
*/
static void CrashReport_Recent( char list[][128], volatile int *count, const char *text ) {
	const unsigned int slot = (unsigned int)ATOMIC_ADD( (idAtomicInt_t *)count, 1 ) % CRASH_NUM_RECENT;
	idStr::Copynz( list[slot], text, 128 );
}

/*
====================
CrashReport_File
====================
*/
void CrashReport_File( const char *name ) {
	if ( CrashReport_Active() && name ) {
		CrashReport_Recent( crs->files, &crs->fileCount, name );
	}
}

/*
====================
CrashReport_Command
====================
*/
void CrashReport_Command( const char *text ) {
	if ( CrashReport_Active() && text ) {
		CrashReport_Recent( crs->commands, &crs->commandCount, text );
	}
}

/*
====================
CrashReport_Map
====================
*/
void CrashReport_Map( const char *name, bool loading ) {
	if ( !crs ) {
		return;
	}
	idStr::Copynz( crs->map, name, sizeof( crs->map ) );
	crs->loading = loading;
	crs->inGame = name[0] != '\0' && !loading;
	crsFrameValid = false;
	CrashReport_Heartbeat();
}

/*
====================
CrashReport_View
====================
*/
void CrashReport_View( const float origin[3], const float forward[3] ) {
	if ( crs ) {
		memcpy( crs->viewOrigin, origin, sizeof( crs->viewOrigin ) );
		memcpy( crs->viewForward, forward, sizeof( crs->viewForward ) );
	}
}

/*
====================
CrashReport_Fatal
====================
*/
void CrashReport_Fatal( const char *message ) {
	// also before CrashReport_Init(), a renderer that doesn't start is worth a report
	if ( Sys_CrashShared() ) {
		Sys_CrashReport( CRASH_KIND_FATAL, message );
	}
}

/*
====================
CrashReport_GpuDevice
====================
*/
void CrashReport_GpuDevice( const char *name, const char *driver ) {
	crashShared_t *s = Sys_CrashShared();
	if ( s ) {
		idStr::Copynz( s->gpuName, name, sizeof( s->gpuName ) );
		idStr::Copynz( s->gpuDriver, driver, sizeof( s->gpuDriver ) );
	}
}

/*
====================
CrashReport_GpuState
====================
*/
void CrashReport_GpuState( float frameMs, float renderScale, int usedMB, int budgetMB, int width, int height, bool fullscreen ) {
	if ( crs ) {
		crs->gpuFrameMs = frameMs;
		crs->renderScale = renderScale;
		crs->gpuMemoryUsedMB = usedMB;
		crs->gpuMemoryBudgetMB = budgetMB;
		crs->vidWidth = width;
		crs->vidHeight = height;
		crs->fullscreen = fullscreen;
	}
}

/*
====================
CrashReport_GpuNote
====================
*/
void CrashReport_GpuNote( const char *text ) {
	if ( crs ) {
		idStr::Append( crs->gpuNotes, sizeof( crs->gpuNotes ), text );
	}
}

/*
====================
CrashReport_WantsShot
====================
*/
bool CrashReport_WantsShot( void ) {
	const int perSecond = com_crashReportShots.GetInteger();
	if ( !CrashReport_Active() || perSecond <= 0 ) {
		return false;
	}
	const unsigned int now = Sys_CrashTime();
	if ( now - crsLastShot < (unsigned int)( 1000 / perSecond ) ) {
		return false;
	}
	crsLastShot = now;
	return true;
}

/*
====================
CrashReport_Shot
====================
*/
void CrashReport_Shot( const unsigned char *rgba, int rowPitch, int width, int height ) {
	if ( !CrashReport_Active() || width <= 0 || height <= 0 || width > CRASH_SHOT_WIDTH || height > CRASH_SHOT_HEIGHT ) {
		return;
	}
	crashShot_t &shot = crs->shots[(unsigned int)crs->shotCount % CRASH_NUM_SHOTS];
	ATOMIC_ADD( (idAtomicInt_t *)&shot.sequence, 1 );
	shot.time = Sys_CrashTime();
	shot.width = width;
	shot.height = height;
	for ( int y = 0; y < height; y++ ) {
		memcpy( shot.rgba + y * width * 4, rgba + y * rowPitch, width * 4 );
	}
	ATOMIC_ADD( (idAtomicInt_t *)&shot.sequence, 1 );
	crs->shotCount = crs->shotCount + 1;
}

