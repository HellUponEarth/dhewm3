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

#ifndef __SYS_SDL_THREADS_H__
#define __SYS_SDL_THREADS_H__

#include "sys/sys_sdl.h"

/*
===============================================================================

	SDL 2 and SDL 3 have different names for the same condition variables. The systems
	with threads of their own (JobSystem.cpp, RenderThread.cpp, StreamingIO.cpp,
	snd_raytrace.cpp) use the names below.

	They all need SDL 2.0.9 or newer, the first that lets us choose the stack size.
	With an older one ID_SDL_THREADS is 0 and everything runs on the main thread.

===============================================================================
*/

#if SDL_VERSION_ATLEAST( 2, 0, 9 )
	#define ID_SDL_THREADS 1
#else
	#define ID_SDL_THREADS 0
#endif

#if ID_SDL_THREADS

#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_Mutex		sdlMutex_t;
typedef SDL_Condition	sdlCond_t;
#define SDL_COND_CREATE		SDL_CreateCondition
#define SDL_COND_DESTROY		SDL_DestroyCondition
#define SDL_COND_WAIT			SDL_WaitCondition
#define SDL_COND_BROADCAST	SDL_BroadcastCondition
#define SDL_COND_SIGNAL		SDL_SignalCondition
#else
typedef SDL_mutex		sdlMutex_t;
typedef SDL_cond		sdlCond_t;
#define SDL_COND_CREATE		SDL_CreateCond
#define SDL_COND_DESTROY		SDL_DestroyCond
#define SDL_COND_WAIT			SDL_CondWait
#define SDL_COND_BROADCAST	SDL_CondBroadcast
#define SDL_COND_SIGNAL		SDL_CondSignal
#endif

/*
====================
Sdl_CreateThread
====================
*/
inline SDL_Thread *Sdl_CreateThread( int ( SDLCALL *func )( void * ), const char *name, void *data, size_t stackSize ) {
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty( props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)func );
	SDL_SetStringProperty( props, SDL_PROP_THREAD_CREATE_NAME_STRING, name );
	SDL_SetPointerProperty( props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, data );
	SDL_SetNumberProperty( props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)stackSize );
	SDL_Thread *thread = SDL_CreateThreadWithProperties( props );
	SDL_DestroyProperties( props );
	return thread;
#else
	return SDL_CreateThreadWithStackSize( func, name, stackSize, data );
#endif
}

#endif // ID_SDL_THREADS

#endif /* !__SYS_SDL_THREADS_H__ */
