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

// Code Modification - Engine Core: Whole file is new. See framework/EngineCore.cpp.

#ifndef __FRAMEWORK_ENGINECORE_H__
#define __FRAMEWORK_ENGINECORE_H__

// main thread: after the job system's Init(), once at the start of every frame (after jobSystem->BeginFrame()),
// and after the job system's Shutdown()
void	EngineCore_Init( void );
void	EngineCore_BeginFrame( void );
void	EngineCore_Shutdown( void );

// End of Code Modification - Engine Core

// Code Modification - Render Thread: hooks between the framework (session, console, prints) and the optional
// render thread of the renderer (renderer/RenderThread.cpp, cvar r_renderThread). The renderer installs them
// when its thread starts; without a render thread every call below does nothing (or returns false).
//
// The back end of frame n may only run while the game logic of frame n+1 runs (the "overlap window"
// around the session's game tics). Everything else on the main thread sees an idle back end.
struct engineRenderThreadHooks_t {
	void	( *sync )( void );			// main thread: wait for (or run) the pending back end
	void	( *openWindow )( void );	// main thread: the pending back end may now run on the render thread
	void	( *closeWindow )( void );	// main thread: end of the overlap, waits for the back end
	bool	( *active )( void );		// the back end goes to the render thread this frame
};
void	EngineCore_SetRenderThreadHooks( const engineRenderThreadHooks_t *hooks );	// NULL removes them
void	EngineCore_SyncRenderThread( void );
void	EngineCore_OpenRenderWindow( void );
void	EngineCore_CloseRenderWindow( void );
bool	EngineCore_RenderThreadActive( void );

// common->Printf / Warning from a thread marked here go to a queue the main thread prints at its next
// EngineCore_FlushPrints() (the console and the warning list have no lock)
void	EngineCore_InitPrintQueue( void );					// main thread, before a thread queues
void	EngineCore_SetPrintQueueThread( bool queue );	// call on the thread itself
bool	EngineCore_IsPrintQueueThread( void );
void	EngineCore_QueuePrint( const char *msg );
void	EngineCore_FlushPrints( void );						// main thread

// common->Error / FatalError on the render thread (a thread marked with EngineCore_SetPrintQueueThread) must not
// stop the session from there: the message is kept, the caller throws idException to end the back end, and the
// main thread raises the error again at its next sync with the render thread
bool	EngineCore_DeferThreadError( const char *msg, bool fatal );	// true: deferred, throw
bool	EngineCore_TakeThreadError( char *msg, int size, bool &fatal );	// main thread
// End of Code Modification - Render Thread

#endif /* !__FRAMEWORK_ENGINECORE_H__ */
