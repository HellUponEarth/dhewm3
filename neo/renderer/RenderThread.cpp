/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

//
// Frame pipelining: the back end of frame n (the Vulkan command recording and submission) runs on its own
// thread while the game logic of frame n+1 runs on the main thread.
//
//   main:    ... front end n | EndFrame: kick n | events | game tics n+1 ............ | front end n+1 ...
//   render:                                             | back end n (overlap) |
//
// Why only the game tics overlap: the front end, the image and model managers, the vertex cache, the GL
// texture emulation and ImGui were all written for one thread. Keeping everything except the game tics
// ordered with the back end makes the change small and safe, and the game tics are the part of the frame
// that never touches GPU resources. What the game tics do change, the back end does not read:
//  - entityDefs and lightDefs (updated or freed by the game): the back end reads the render snapshot copied
//    into viewEntity_t / viewLight_t when the view was built (tr_light.cpp);
//  - triangle surfaces and vertex cache blocks freed by the game are freed only after the back end ran:
//    the frame memory reset (R_ToggleSmpFrame) and vertexCache.EndFrame() run in the after-back-end step;
//  - everything that loads or replaces GPU resources (images, models, level loads, renderer commands,
//    rebuilding an entity's dynamic model in place) waits for the back end first (R_RenderThread_Sync).
// The render thread itself never reads files: images it finds unloaded are drawn white for that frame
// and loaded by the main thread, and cinematic frames are decoded before the hand-off (prepass).
//
// When nothing opens the overlap window (menus, loading screens, multiplayer), the main thread runs the
// pending back end itself at the next sync, in the original order. r_renderThread 0 is the original path.

#include "sys/sdl_threads.h"

#include "sys/platform.h"
#include "framework/CrashReport.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/JobSystem.h"
#include "framework/EngineCore.h"
#include "framework/FrameTimes.h"
#include "renderer/Cinematic.h"
#include "renderer/tr_local.h"

idCVar r_renderThread( "r_renderThread", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"frame pipelining: 1 = the back end of a frame runs on its own thread while the game logic of the next "
	"frame runs, 0 = original order (back end inside EndFrame)" );
idCVar r_showRenderThread( "r_showRenderThread", "0", CVAR_RENDERER | CVAR_BOOL,
	"prints once a second how many back ends ran on the render thread and how long the main thread waited for them" );

#if !defined( ID_DEDICATED ) && ID_SDL_THREADS
	#define RT_HAVE_THREADS 1
#else
	#define RT_HAVE_THREADS 0
#endif

#if RT_HAVE_THREADS

// the size of the main thread's stack (see the linker flags in CMakeLists.txt), the back end used to run there
static const size_t RT_STACK_SIZE = 8 * 1024 * 1024;
#endif // RT_HAVE_THREADS

#if defined( _MSC_VER )
	static __declspec( thread ) bool	rtIsRenderThread = false;
	static __declspec( thread ) bool	rtIsMainThread = false;
#else
	static __thread bool				rtIsRenderThread = false;
	static __thread bool				rtIsMainThread = false;
#endif

typedef struct {
#if RT_HAVE_THREADS
	SDL_Thread *			thread;
	sdlMutex_t *			lock;
	sdlCond_t *				wake;			// the render thread waits here for handed commands or quit
	sdlCond_t *				done;			// the main thread waits here for the back end to finish
#endif
	bool					active;			// r_renderThread as applied at the last EndFrame (main thread)
	bool					busy;			// a kicked back end has not been synced yet (main thread only)
	bool					syncing;		// R_RenderThread_Sync() is on the stack (main thread only)
	void					( *afterBackEnd )( void );	// main thread only

	// under lock
	const emptyCommand_t *	pending;		// kicked, not started
	bool					handed;			// the render thread may take pending
	bool					running;		// the render thread runs the back end
	bool					quit;
	idList<idImage *>		imageLoads;		// images the back end found unloaded off the main thread
	volatile int			numImageLoads;	// imageLoads.Num(), read without the lock as a hint

	// statistics, main thread
	int						threadFrames;	// back ends that ran on the render thread
	int						inlineFrames;	// back ends the main thread ran at a sync
	double					waitMsec;		// main thread time spent waiting for the render thread
	int						lastReport;
} renderThread_t;

static renderThread_t rt;

/*
================================================================================================

	Thread

================================================================================================
*/

/*
====================
R_RenderThread_IsCurrent
====================
*/
bool R_RenderThread_IsCurrent( void ) {
	return rtIsRenderThread;
}

static bool rtMainThreadKnown = false;		// set once by R_RenderThread_Init(), before any other thread uses the renderer

/*
====================
R_RenderThread_IsForeign
====================
*/
bool R_RenderThread_IsForeign( void ) {
	return rtMainThreadKnown && !rtIsMainThread;
}

/*
====================
R_RenderThread_MustDeferLoads
====================
*/
bool R_RenderThread_MustDeferLoads( void ) {
	// the render thread, and job workers while the render thread is on (they record its passes while the
	// main thread runs the game logic). With r_renderThread 0 nothing changes for the workers.
	return rtIsRenderThread || ( rt.active && !rtIsMainThread );
}

/*
====================
R_RenderThread_Busy
====================
*/
bool R_RenderThread_Busy( void ) {
	return rt.busy;
}

/*
====================
R_RenderThread_Pipelined
====================
*/
bool R_RenderThread_Pipelined( void ) {
	return rt.active;
}

#if RT_HAVE_THREADS
/*
====================
R_RenderThread_Main
====================
*/
static int SDLCALL R_RenderThread_Main( void * ) {
	rtIsRenderThread = true;
	// prints are queued for the main thread; per-thread job and memory slots of its own
	EngineCore_SetPrintQueueThread( true );
	CrashReport_InitThread( "render" );
	if ( jobSystem ) {
		jobSystem->RegisterThread( "render" );
	}

	SDL_LockMutex( rt.lock );
	for ( ;; ) {
		while ( !rt.quit && !( rt.pending && rt.handed ) ) {
			SDL_COND_WAIT( rt.wake, rt.lock );
		}
		if ( rt.quit ) {
			break;
		}
		const emptyCommand_t *cmds = rt.pending;
		rt.pending = NULL;
		rt.handed = false;
		rt.running = true;
		SDL_UnlockMutex( rt.lock );

		try {
			RB_ExecuteBackEndCommands( cmds );
		} catch ( idException & ) {
			// common->Error() kept the message (EngineCore_DeferThreadError), the main thread raises it
		}

		SDL_LockMutex( rt.lock );
		rt.running = false;
		SDL_COND_BROADCAST( rt.done );
	}
	SDL_UnlockMutex( rt.lock );
	return 0;
}

/*
====================
R_RenderThread_Start

	The thread is made the first time r_renderThread is on and lives until the renderer shuts down (it owns
	no GPU resources, so vid_restart keeps it)
====================
*/
static bool R_RenderThread_Start( void ) {
	if ( rt.thread ) {
		return true;
	}
	rt.lock = SDL_CreateMutex();
	rt.wake = SDL_COND_CREATE();
	rt.done = SDL_COND_CREATE();
	if ( !rt.lock || !rt.wake || !rt.done ) {
		common->Warning( "r_renderThread: can't create the render thread's lock" );
		return false;
	}
	rt.quit = false;
	rt.pending = NULL;
	rt.handed = rt.running = false;
	// the queue's lock exists before the thread marks itself as a queued printer
	EngineCore_InitPrintQueue();
	rt.thread = Sdl_CreateThread( R_RenderThread_Main, "render", NULL, RT_STACK_SIZE );
	if ( !rt.thread ) {
		common->Warning( "r_renderThread: can't create the render thread, the back end stays on the main thread" );
		return false;
	}
	common->Printf( "Render thread started: the back end runs while the next frame's game logic runs\n" );
	return true;
}
#endif // RT_HAVE_THREADS

/*
================================================================================================

	Main thread

================================================================================================
*/

/*
====================
R_RenderThread_LoadQueuedImages

	Images the back end met unloaded on the render thread; loaded here, the back end is idle
====================
*/
static void R_RenderThread_LoadQueuedImages( void ) {
#if RT_HAVE_THREADS
	if ( !rt.lock ) {
		return;
	}
	idList<idImage *> images;
	SDL_LockMutex( rt.lock );
	images = rt.imageLoads;
	rt.imageLoads.Clear();
	rt.numImageLoads = 0;
	SDL_UnlockMutex( rt.lock );
	for ( int i = 0; i < images.Num(); i++ ) {
		idImage *image = images[i];
		if ( image->texnum != idImage::TEXTURE_NOT_LOADED ) {
			continue;
		}
		if ( image->partialImage ) {
			if ( !image->backgroundLoadInProgress ) {
				image->StartBackgroundImageLoad();
			}
		} else {
			image->ActuallyLoadImage( true, true );
		}
	}
#endif
}

/*
====================
R_RenderThread_Report
====================
*/
static void R_RenderThread_Report( void ) {
	if ( !r_showRenderThread.GetBool() ) {
		return;
	}
	const int now = Sys_Milliseconds();
	if ( now - rt.lastReport < 1000 ) {
		return;
	}
	common->Printf( "render thread: %d back ends on the thread, %d on the main thread, main thread waited %.2f ms\n",
		rt.threadFrames, rt.inlineFrames, rt.waitMsec );
	rt.threadFrames = rt.inlineFrames = 0;
	rt.waitMsec = 0.0;
	rt.lastReport = now;
}

/*
====================
R_RenderThread_Syncing

	True while the main thread runs the back end inside a sync
====================
*/
bool R_RenderThread_Syncing( void ) {
	return rtIsMainThread && rt.syncing;
}

/*
====================
R_RenderThread_Sync
====================
*/
void R_RenderThread_Sync( void ) {
	// only the main thread waits: a worker running a back end job, or the render thread itself, would wait
	// for the back end it is part of
	if ( !rtIsMainThread || rt.syncing || ( !rt.busy && rt.numImageLoads == 0 ) ) {
		return;
	}
	rt.syncing = true;
#if RT_HAVE_THREADS
	const emptyCommand_t *runHere = NULL;
	SDL_LockMutex( rt.lock );
	if ( !rt.busy ) {
		// only queued image loads to do
	} else if ( rt.pending ) {
		// not started (or handed and not taken yet): the main thread runs it, in the original order
		runHere = rt.pending;
		rt.pending = NULL;
		rt.handed = false;
	} else if ( rt.running ) {
		const double start = Sys_MillisecondsPrecise();
		const char *oldPhase = CrashReport_Phase( "waiting for the render thread or the graphics card" );
		while ( rt.running ) {
			SDL_COND_WAIT( rt.done, rt.lock );
		}
		CrashReport_Phase( oldPhase );
		rt.waitMsec += Sys_MillisecondsPrecise() - start;
		FrameTimes_Add( FRAMETIME_SYNC, Sys_MillisecondsPrecise() - start );
		rt.threadFrames++;
	} else {
		rt.threadFrames++;
	}
	SDL_UnlockMutex( rt.lock );
	if ( runHere ) {
		const char *oldPhase = CrashReport_Phase( "drawing, or waiting for the graphics card" );
		try {
			RB_ExecuteBackEndCommands( runHere );
			CrashReport_Phase( oldPhase );
		} catch ( ... ) {
			// common->Error() in the back end: with busy and syncing left set, no later sync would wait for the
			// render thread again and both threads would share the frame memory
			rt.busy = false;
			rt.syncing = false;
			void ( *done )( void ) = rt.afterBackEnd;
			rt.afterBackEnd = NULL;
			if ( done ) {
				done();
			}
			throw;
		}
		rt.inlineFrames++;
	}
#endif
	const bool wasBusy = rt.busy;
	rt.busy = false;

	// the frame the back end drew is done: its frame memory, deferred frees and vertex cache frame
	void ( *after )( void ) = rt.afterBackEnd;
	rt.afterBackEnd = NULL;
	if ( after ) {
		after();
	}
	R_RenderThread_LoadQueuedImages();
	EngineCore_FlushPrints();
	rt.syncing = false;
	if ( wasBusy ) {
		R_RenderThread_Report();
	}

	// an error of the render thread's back end is raised here, on the main thread
	char errorMsg[MAX_STRING_CHARS];
	bool fatal = false;
	if ( EngineCore_TakeThreadError( errorMsg, sizeof( errorMsg ), fatal ) ) {
		if ( fatal ) {
			common->FatalError( "%s", errorMsg );
		}
		common->Error( "%s", errorMsg );
	}
}

/*
====================
R_RenderThread_QueueImageLoad
====================
*/
void R_RenderThread_QueueImageLoad( idImage *image ) {
#if RT_HAVE_THREADS
	if ( !rt.lock || !image ) {
		return;
	}
	SDL_LockMutex( rt.lock );
	rt.imageLoads.AddUnique( image );
	rt.numImageLoads = rt.imageLoads.Num();
	SDL_UnlockMutex( rt.lock );
#endif
}

/*
====================
R_RenderThread_OpenWindow
====================
*/
static void R_RenderThread_OpenWindow( void ) {
#if RT_HAVE_THREADS
	if ( !rt.busy || !rt.thread ) {
		return;
	}
	SDL_LockMutex( rt.lock );
	if ( rt.pending && !rt.handed ) {
		rt.handed = true;
		SDL_COND_BROADCAST( rt.wake );
	}
	SDL_UnlockMutex( rt.lock );
#endif
}

/*
====================
R_RenderThread_CloseWindow
====================
*/
static void R_RenderThread_CloseWindow( void ) {
	R_RenderThread_Sync();
	R_ProjectPendingOverlays();
}

/*
====================
R_RenderThread_HookActive
====================
*/
static bool R_RenderThread_HookActive( void ) {
	return rt.active;
}

/*
====================
R_RenderThread_BeginHandOff
====================
*/
bool R_RenderThread_BeginHandOff( void ) {
	// the previous frame's back end is done before anything of this frame is handed over
	R_RenderThread_Sync();
	MouseDelay_HandOver();
#if RT_HAVE_THREADS
	const bool wanted = r_renderThread.GetBool() && !r_skipBackEnd.GetBool();
	if ( wanted && !rt.thread ) {
		if ( !R_RenderThread_Start() ) {
			r_renderThread.SetBool( false );
			return false;
		}
	}
	if ( wanted != rt.active ) {
		rt.active = wanted;
		common->Printf( "r_renderThread: back end %s\n", wanted ? "on the render thread (frame pipelining)" : "on the main thread" );
	}
	return rt.active;
#else
	if ( r_renderThread.GetBool() ) {
		common->Warning( "r_renderThread: this build has no render thread (needs SDL 2.0.9 or newer)" );
		r_renderThread.SetBool( false );
	}
	return false;
#endif
}

/*
====================
R_RenderThread_Kick
====================
*/
void R_RenderThread_Kick( const emptyCommand_t *cmds, void ( *afterBackEnd )( void ) ) {
#if RT_HAVE_THREADS
	SDL_LockMutex( rt.lock );
	rt.pending = cmds;
	rt.handed = false;
	SDL_UnlockMutex( rt.lock );
	rt.afterBackEnd = afterBackEnd;
	rt.busy = true;
#else
	RB_ExecuteBackEndCommands( cmds );
	if ( afterBackEnd ) {
		afterBackEnd();
	}
#endif
}

/*
====================
R_RenderThread_PreloadImage

	A material's images and cinematic frames for one view, on the main thread before the hand-off
====================
*/
static void R_RenderThread_PreloadImage( idImage *image ) {
	if ( !image || image->texnum != idImage::TEXTURE_NOT_LOADED ) {
		return;
	}
	if ( image->partialImage ) {
		if ( !image->backgroundLoadInProgress ) {
			image->StartBackgroundImageLoad();
		}
		return;
	}
	image->ActuallyLoadImage( true, true );
}

/*
====================
R_RenderThread_PreloadMaterial
====================
*/
static void R_RenderThread_PreloadMaterial( const idMaterial *material, const viewDef_t *viewDef ) {
	if ( !material ) {
		return;
	}
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		const textureStage_t &texture = stage->texture;
		if ( texture.cinematic ) {
			// the only place that decodes videos while frames are
			// pipelined, the back end is idle here. VK_StageTexture draws this frame (LatestImage).
			if ( !r_skipDynamicTextures.GetBool() ) {
				texture.cinematic->ImageForTime( (int)( 1000 * ( viewDef->floatTime + viewDef->renderView.shaderParms[11] ) ) );
			}
		} else {
			R_RenderThread_PreloadImage( texture.image );
		}
		if ( stage->newStage ) {
			for ( int j = 0; j < stage->newStage->numFragmentProgramImages; j++ ) {
				R_RenderThread_PreloadImage( stage->newStage->fragmentProgramImages[j] );
			}
		}
	}
}

/*
====================
R_RenderThread_Prepass
====================
*/
void R_RenderThread_Prepass( const emptyCommand_t *cmds ) {
	// finished background loads are uploaded here, the render thread doesn't touch the file system
	globalImages->CompleteBackgroundImageLoads();
	for ( const emptyCommand_t *cmd = cmds; cmd; cmd = (const emptyCommand_t *)cmd->next ) {
		if ( cmd->commandId != RC_DRAW_VIEW ) {
			continue;
		}
		const viewDef_t *viewDef = ( (const drawSurfsCommand_t *)cmd )->viewDef;
		if ( !viewDef ) {
			continue;
		}
		const idMaterial *last = NULL;
		for ( int i = 0; i < viewDef->numDrawSurfs; i++ ) {
			const idMaterial *material = viewDef->drawSurfs[i]->material;
			if ( material != last ) {	// sorted by material, mostly
				R_RenderThread_PreloadMaterial( material, viewDef );
				last = material;
			}
		}
		for ( const viewLight_t *vLight = viewDef->viewLights; vLight; vLight = vLight->next ) {
			R_RenderThread_PreloadMaterial( vLight->lightShader, viewDef );
			R_RenderThread_PreloadImage( vLight->falloffImage );
		}
	}
}

/*
================================================================================================

	Init / Shutdown

================================================================================================
*/

/*
====================
R_RenderThread_Init
====================
*/
void R_RenderThread_Init( void ) {
	rtIsMainThread = true;	// the renderer is initialized on the main thread
	rtMainThreadKnown = true;
	static engineRenderThreadHooks_t hooks;
	hooks.sync = R_RenderThread_Sync;
	hooks.openWindow = R_RenderThread_OpenWindow;
	hooks.closeWindow = R_RenderThread_CloseWindow;
	hooks.active = R_RenderThread_HookActive;
	EngineCore_SetRenderThreadHooks( &hooks );
}

/*
====================
R_RenderThread_Shutdown
====================
*/
void R_RenderThread_Shutdown( void ) {
	R_RenderThread_Sync();
	rt.active = false;
#if RT_HAVE_THREADS
	if ( rt.thread ) {
		SDL_LockMutex( rt.lock );
		rt.quit = true;
		SDL_COND_BROADCAST( rt.wake );
		SDL_UnlockMutex( rt.lock );
		SDL_WaitThread( rt.thread, NULL );
		rt.thread = NULL;
	}
	if ( rt.wake ) {
		SDL_COND_DESTROY( rt.wake );
		rt.wake = NULL;
	}
	if ( rt.done ) {
		SDL_COND_DESTROY( rt.done );
		rt.done = NULL;
	}
	if ( rt.lock ) {
		SDL_DestroyMutex( rt.lock );
		rt.lock = NULL;
	}
	rt.imageLoads.Clear();
#endif
	EngineCore_FlushPrints();
	EngineCore_SetRenderThreadHooks( NULL );
}

