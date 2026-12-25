/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Engine Core: Whole file is new. Startup, per-frame and shutdown hooks of the engine core
// services that have no other home (memory system, SIMD SoA kernels), so framework/Common.cpp only needs one
// call in each place. See docs/EngineCore.md.

#include "sys/sys_sdl.h"

#include "sys/platform.h"
#include "idlib/CmdArgs.h"
#include "idlib/math/SimdSoA.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/MemorySystem.h"
#include "framework/StreamingIO.h"	// Code Modification - Streaming I/O

#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/EngineCore.h"
#include "idlib/containers/StrList.h"

idCVar com_simdSoA( "com_simdSoA", "-1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"highest instruction set of the SoA math kernels (culling, binning, transforms): -1 = best the CPU supports, "
	"0 = scalar, 1 = SSE4.1, 2 = AVX2 + FMA", -1, 2 );

// Code Modification - Render Thread: the print queue, see EngineCore_QueuePrint()
// prints of other threads, kept until the main thread prints them; the console, the log file and the
// warning list are main thread only
#if defined( _MSC_VER )
	static __declspec( thread ) bool	printQueueThread = false;
	static __declspec( thread ) bool	printMainThread = false;
#else
	static __thread bool				printQueueThread = false;
	static __thread bool				printMainThread = false;
#endif
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
static SDL_Mutex *		printQueueLock = NULL;
#else
static SDL_mutex *		printQueueLock = NULL;
#endif
static idStrList		printQueue;
static const int		MAX_QUEUED_PRINTS = 1024;	// a runaway print loop must not eat the memory
// End of Code Modification - Render Thread

static void SoA_PrintLine( const char *line ) {
	common->Printf( "%s\n", line );
}

static void SoA_Test_f( const idCmdArgs &args ) {
	common->Printf( "SoA kernels: running %s, CPU supports %s\n", idSIMDSoA::GetLevelName( idSIMDSoA::GetLevel() ),
		idSIMDSoA::GetLevelName( idSIMDSoA::GetSupportedLevel() ) );
	const bool ok = idSIMDSoA::Test( SoA_PrintLine );
	common->Printf( "soaTest: %s\n", ok ? "all levels match the scalar reference" : S_COLOR_RED "MISMATCH - BUG!" );
}

static void EngineCore_ApplySoALevel( void ) {
	idSIMDSoA::Init( com_simdSoA.GetInteger() );
	com_simdSoA.ClearModified();
	common->Printf( "SoA math kernels: %s\n", idSIMDSoA::GetLevelName( idSIMDSoA::GetLevel() ) );
}

void EngineCore_Init( void ) {
	// Code Modification - Render Thread: EngineCore_Init() runs on the main thread, it prints directly
	printMainThread = true;
	// End of Code Modification - Render Thread
	Mem_InitSystem();
	// Code Modification - Streaming I/O: the I/O thread of the streaming systems
	StreamIO_Init();
	// End of Code Modification - Streaming I/O
	EngineCore_ApplySoALevel();
	cmdSystem->AddCommand( "soaTest", SoA_Test_f, CMD_FL_SYSTEM, "checks the SSE4.1 / AVX2 SoA math kernels against the scalar reference and times them" );
}

void EngineCore_BeginFrame( void ) {
	Mem_FrameBegin();
	if ( com_simdSoA.IsModified() ) {
		EngineCore_ApplySoALevel();
	}
}

void EngineCore_Shutdown( void ) {
	cmdSystem->RemoveCommand( "soaTest" );
	// Code Modification - Streaming I/O
	StreamIO_Shutdown();
	// End of Code Modification - Streaming I/O
	Mem_ShutdownSystem();
}

// End of Code Modification - Engine Core

// Code Modification - Render Thread: see EngineCore.h. The renderer's render thread (renderer/RenderThread.cpp)
// installs the hooks; the framework calls them without knowing whether a render thread exists.
static engineRenderThreadHooks_t	renderThreadHooks;
static bool							haveRenderThreadHooks = false;

void EngineCore_SetRenderThreadHooks( const engineRenderThreadHooks_t *hooks ) {
	if ( hooks ) {
		renderThreadHooks = *hooks;
		haveRenderThreadHooks = true;
	} else {
		haveRenderThreadHooks = false;
	}
}

void EngineCore_SyncRenderThread( void ) {
	if ( haveRenderThreadHooks ) {
		renderThreadHooks.sync();
	}
}

void EngineCore_OpenRenderWindow( void ) {
	if ( haveRenderThreadHooks ) {
		renderThreadHooks.openWindow();
	}
}

void EngineCore_CloseRenderWindow( void ) {
	if ( haveRenderThreadHooks ) {
		renderThreadHooks.closeWindow();
	}
}

bool EngineCore_RenderThreadActive( void ) {
	return haveRenderThreadHooks && renderThreadHooks.active();
}


void EngineCore_InitPrintQueue( void ) {
	if ( !printQueueLock ) {
		printQueueLock = SDL_CreateMutex();
	}
}

void EngineCore_SetPrintQueueThread( bool queue ) {
	printQueueThread = queue;
}

// once the queue exists (the render thread started), every thread but the main thread queues: job workers
// run the render thread's jobs while the main thread runs the game logic
bool EngineCore_IsPrintQueueThread( void ) {
	return printQueueThread || ( printQueueLock != NULL && !printMainThread );
}

void EngineCore_QueuePrint( const char *msg ) {
	if ( !printQueueLock ) {
		return;
	}
	SDL_LockMutex( printQueueLock );
	CrashReport_Log( msg );	// Code Modification - Crash Reports: a crash would lose the queue
	if ( printQueue.Num() < MAX_QUEUED_PRINTS ) {
		printQueue.Append( msg );
	}
	SDL_UnlockMutex( printQueueLock );
}

static char		threadErrorMsg[MAX_STRING_CHARS];
static bool		threadErrorFatal = false;
static bool		haveThreadError = false;

bool EngineCore_DeferThreadError( const char *msg, bool fatal ) {
	if ( !printQueueThread || !printQueueLock ) {
		return false;
	}
	SDL_LockMutex( printQueueLock );
	if ( !haveThreadError ) {
		idStr::Copynz( threadErrorMsg, msg ? msg : "", sizeof( threadErrorMsg ) );
		threadErrorFatal = fatal;
		haveThreadError = true;
	}
	SDL_UnlockMutex( printQueueLock );
	return true;
}

bool EngineCore_TakeThreadError( char *msg, int size, bool &fatal ) {
	if ( !printQueueLock || !printMainThread ) {
		return false;
	}
	SDL_LockMutex( printQueueLock );
	const bool have = haveThreadError;
	if ( have ) {
		idStr::Copynz( msg, threadErrorMsg, size );
		fatal = threadErrorFatal;
		haveThreadError = false;
	}
	SDL_UnlockMutex( printQueueLock );
	return have;
}

void EngineCore_FlushPrints( void ) {
	if ( !printQueueLock || !printMainThread ) {
		return;
	}
	idStrList prints;
	SDL_LockMutex( printQueueLock );
	if ( printQueue.Num() == 0 ) {
		SDL_UnlockMutex( printQueueLock );
		return;
	}
	prints = printQueue;
	printQueue.Clear();
	SDL_UnlockMutex( printQueueLock );
	CrashReport_SkipLog( true );	// Code Modification - Crash Reports: they are in its log since they were queued
	for ( int i = 0; i < prints.Num(); i++ ) {
		common->Printf( "%s", prints[i].c_str() );
	}
	CrashReport_SkipLog( false );	// Code Modification - Crash Reports
}
// End of Code Modification - Render Thread
