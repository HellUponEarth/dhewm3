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

// Code Modification - Job System: Whole file is new. It declares the public, engine-wide
// job system interface that the engine and the game DLL use to spread work over worker threads.

#ifndef __JOBSYSTEM_H__
#define __JOBSYSTEM_H__

/*
===============================================================================

	Job System

	A small pool of worker threads that executes "jobs": plain function pointers
	with a user data pointer and an index range. Work is grouped in job lists:

		idJobList *list = jobSystem->AllocJobList( "skinning" );
		list->AddJob( MyJob, &myData );					// one call: MyJob( &myData, 0, 1 )
		list->AddParallelFor( MyLoop, &loopData, 1000, 64 );	// MyLoop( &loopData, begin, end ) per batch
		list->Submit();									// workers start executing
		... unrelated work on the calling thread ...
		list->Wait();									// calling thread helps until all jobs are done
		jobSystem->FreeJobList( list );

	or, for the common blocking case, simply:

		jobSystem->ParallelFor( "name", MyLoop, &loopData, 1000, 64 );

	Why it is designed this way:
	- Doom 3 was written single-threaded. Most engine state (memory heap, frame
	  allocator, vertex cache, file system, console, cvars, profiler) is NOT
	  thread-safe. Jobs therefore must be "pure" work: read shared inputs that do
	  not change while the list runs, and write only to outputs that belong to that
	  job alone. Allocate everything on the submitting thread before Submit().
	- Jobs must not call Mem_Alloc()/Mem_Alloc16()/Mem_MallocA() with big sizes,
	  R_FrameAlloc(), R_Alloc*TriSurf*(), common->Printf(), cvar setters, the file
	  system or anything that touches the GL context. Small _alloca() is fine:
	  workers get a stack large enough for ID_MAX_ALLOCA_SIZE.
	- When com_jobs is 0 (default, the original single-threaded engine path),
	  Submit() runs every job immediately on the calling thread in the order they
	  were added, so code written against this API behaves exactly like the old
	  serial loops and no worker thread is started.
	- It is a plain virtual interface so the game DLL can use the engine's single
	  worker pool through gameImport_t::jobSystem instead of creating its own.
	- It only relies on SDL mutexes and condition variables, so it builds as C++98
	  and with SDL2 and SDL3. With SDL 1.2 it always runs single-threaded.

===============================================================================
*/

// signature of every job: process items [begin, end) of whatever data points to
typedef void ( *jobFunc_t )( void *data, int begin, int end );

const int MAX_JOB_THREADS = 32;

class idJobList {
public:
	virtual					~idJobList( void ) {}

	// add a single job, executed as func( data, 0, 1 )
	virtual void			AddJob( jobFunc_t func, void *data ) = 0;

	// split [0, count) into batches of at least minBatchSize items; func is called once per batch
	virtual void			AddParallelFor( jobFunc_t func, void *data, int count, int minBatchSize = 1 ) = 0;

	// start executing the added jobs. In single-threaded mode this runs all of them right away.
	virtual void			Submit( void ) = 0;

	// block until all jobs finished; the calling thread executes pending jobs of this list meanwhile
	virtual void			Wait( void ) = 0;

	// true if all submitted jobs are finished (or nothing was submitted)
	virtual bool			IsDone( void ) const = 0;

	// remove all jobs so the list can be reused; must not be called while it is running
	virtual void			Clear( void ) = 0;

	virtual int				NumJobs( void ) const = 0;
	virtual const char *	GetName( void ) const = 0;
};

class idJobSystem {
public:
	virtual					~idJobSystem( void ) {}

	// engine only
	virtual void			Init( void ) = 0;
	virtual void			Shutdown( void ) = 0;
	// engine only, main thread: applies com_jobs / com_jobThreads changes, resets the per-frame stats
	virtual void			BeginFrame( void ) = 0;

	virtual idJobList *		AllocJobList( const char *name ) = 0;
	virtual void			FreeJobList( idJobList *jobList ) = 0;

	// convenience: blocking parallel for loop over [0, count); runs serially when jobs are disabled
	virtual void			ParallelFor( const char *name, jobFunc_t func, void *data, int count, int minBatchSize = 1 ) = 0;

	// true when worker threads are running and jobs are executed in parallel
	virtual bool			IsMultithreaded( void ) const = 0;

	// number of running worker threads (0 in single-threaded mode)
	virtual int				GetNumWorkers( void ) const = 0;

	// suggested number of batches for a ParallelFor so every worker and the caller get work
	virtual int				GetNumParallelSlots( void ) const = 0;
};

extern idJobSystem *		jobSystem;

// End of Code Modification - Job System

#endif /* !__JOBSYSTEM_H__ */
