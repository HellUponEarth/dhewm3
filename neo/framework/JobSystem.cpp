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

// Code Modification - Job System: Whole file is new. Worker thread pool implementation behind
// the idJobSystem interface declared in framework/JobSystem.h. See that header for the rules jobs must follow.

#include "sys/sys_sdl.h"

#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "idlib/Str.h"
#include "idlib/math/Math.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "sys/sys_public.h"

#include "framework/JobSystem.h"

/*
===============================================================================

	SDL compatibility layer

	The engine still builds against SDL 1.2, SDL2 and SDL3 and as C++98, so neither
	std::thread nor SDL atomics can be relied on. Everything is built on a single
	mutex plus two condition variables, which all supported SDL2/SDL3 versions have.
	Worker threads need a big stack because engine code may _alloca() up to
	ID_MAX_ALLOCA_SIZE (1MB); the platform default for secondary threads is only
	512KB on macOS and 1MB on Windows. SDL only lets us choose the stack size since
	2.0.9, so older SDL versions (and SDL 1.2) stay single-threaded.

===============================================================================
*/

#if SDL_VERSION_ATLEAST( 3, 0, 0 ) || SDL_VERSION_ATLEAST( 2, 0, 9 )
	#define ID_JOBS_HAVE_THREADS 1
#else
	#define ID_JOBS_HAVE_THREADS 0
#endif

#if ID_JOBS_HAVE_THREADS

#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_Mutex		jobMutex_t;
typedef SDL_Condition	jobCond_t;
#define JobCondCreate		SDL_CreateCondition
#define JobCondDestroy		SDL_DestroyCondition
#define JobCondWait			SDL_WaitCondition
#define JobCondBroadcast	SDL_BroadcastCondition
#define JobCondSignal		SDL_SignalCondition
#define JobGetCPUCount		SDL_GetNumLogicalCPUCores
#else
typedef SDL_mutex		jobMutex_t;
typedef SDL_cond		jobCond_t;
#define JobCondCreate		SDL_CreateCond
#define JobCondDestroy		SDL_DestroyCond
#define JobCondWait			SDL_CondWait
#define JobCondBroadcast	SDL_CondBroadcast
#define JobCondSignal		SDL_CondSignal
#define JobGetCPUCount		SDL_GetCPUCount
#endif

static const size_t JOB_WORKER_STACK_SIZE = 4 * 1024 * 1024;

static SDL_Thread *JobCreateThread( int ( SDLCALL *func )( void * ), const char *name, void *data ) {
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty( props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)func );
	SDL_SetStringProperty( props, SDL_PROP_THREAD_CREATE_NAME_STRING, name );
	SDL_SetPointerProperty( props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, data );
	SDL_SetNumberProperty( props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)JOB_WORKER_STACK_SIZE );
	SDL_Thread *t = SDL_CreateThreadWithProperties( props );
	SDL_DestroyProperties( props );
	return t;
#else
	return SDL_CreateThreadWithStackSize( func, name, JOB_WORKER_STACK_SIZE, data );
#endif
}

#endif // ID_JOBS_HAVE_THREADS

idCVar com_jobs( "com_jobs", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"use the multithreaded job system. 0 = original single-threaded path (jobs run inline on the calling thread), 1 = run jobs on worker threads" );
idCVar com_jobThreads( "com_jobThreads", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"number of job worker threads when com_jobs is 1. 0 = automatic (logical CPU cores - 1)", 0, MAX_JOB_THREADS );

class idJobSystemLocal;

typedef struct {
	jobFunc_t		func;
	void *			data;
	int				begin;
	int				end;
} jobEntry_t;

/*
===============================================================================

	idJobListLocal

	All mutable fields that workers touch (nextJob, numDone) are only accessed
	while holding idJobSystemLocal::mutex. The jobs array itself is written only by
	the owning thread before Submit() and is read-only while the list runs.

===============================================================================
*/

class idJobListLocal : public idJobList {
public:
							idJobListLocal( idJobSystemLocal *owner, const char *name );
	virtual					~idJobListLocal( void );

	virtual void			AddJob( jobFunc_t func, void *data );
	virtual void			AddParallelFor( jobFunc_t func, void *data, int count, int minBatchSize );
	virtual void			Submit( void );
	virtual void			Wait( void );
	virtual bool			IsDone( void ) const;
	virtual void			Clear( void );
	virtual int				NumJobs( void ) const { return jobs.Num(); }
	virtual const char *	GetName( void ) const { return name.c_str(); }

	idJobSystemLocal *		owner;
	idStr					name;
	idList<jobEntry_t>		jobs;
	int						nextJob;		// next job index a thread may take
	int						numDone;		// number of finished jobs
	bool					running;		// submitted to the workers and not yet waited for
};

/*
===============================================================================

	idJobSystemLocal

===============================================================================
*/

class idJobSystemLocal : public idJobSystem {
public:
							idJobSystemLocal( void );

	virtual void			Init( void );
	virtual void			Shutdown( void );
	virtual void			BeginFrame( void );

	virtual idJobList *		AllocJobList( const char *name );
	virtual void			FreeJobList( idJobList *jobList );

	virtual void			ParallelFor( const char *name, jobFunc_t func, void *data, int count, int minBatchSize );

	virtual bool			IsMultithreaded( void ) const { return numWorkers > 0; }
	virtual int				GetNumWorkers( void ) const { return numWorkers; }
	virtual int				GetNumParallelSlots( void ) const { return numWorkers + 1; }

	// internal, used by idJobListLocal and the worker threads
	void					Lock( void );
	void					Unlock( void );
	void					SubmitList( idJobListLocal *list );
	void					WaitList( idJobListLocal *list );
	bool					IsListDone( const idJobListLocal *list );
	static void				RunJob( const jobEntry_t &job );

	void					PrintInfo( void );

private:
	bool					TakeJobLocked( idJobListLocal *onlyList, idJobListLocal *&outList, int &outIndex );
	void					FinishJobLocked( idJobListLocal *list, bool onWorker );
	void					StartWorkers( int count );
	void					StopWorkers( void );
	int						WantedWorkers( void ) const;

#if ID_JOBS_HAVE_THREADS
	static int SDLCALL		WorkerThread( void *parm );

	typedef struct {
		idJobSystemLocal *	system;
		SDL_Thread *		thread;
		int					index;
	} worker_t;

	jobMutex_t *			mutex;
	jobCond_t *				workCond;		// signaled when new jobs were submitted or the workers must quit
	jobCond_t *				doneCond;		// broadcast when a job list finished
	worker_t				workers[MAX_JOB_THREADS];
#endif

	bool					initialized;
	bool					quit;
	int						numWorkers;
	idList<idJobListLocal *> activeLists;	// submitted lists that still have jobs nobody took yet

	// statistics, protected by mutex
	int						statJobs;
	int						statJobsOnWorkers;
	int						statLists;
	int						lastFrameJobs;
	int						lastFrameJobsOnWorkers;
	int						lastFrameLists;
};

static idJobSystemLocal		jobSystemLocal;
idJobSystem *				jobSystem = &jobSystemLocal;

/*
========================
idJobListLocal
========================
*/
idJobListLocal::idJobListLocal( idJobSystemLocal *owner_, const char *name_ ) {
	owner = owner_;
	name = name_ ? name_ : "unnamed";
	jobs.SetGranularity( 64 );
	nextJob = 0;
	numDone = 0;
	running = false;
}

idJobListLocal::~idJobListLocal( void ) {
	// never free a list that workers may still read
	if ( running ) {
		Wait();
	}
}

void idJobListLocal::AddJob( jobFunc_t func, void *data ) {
	assert( !running );
	jobEntry_t &job = jobs.Alloc();
	job.func = func;
	job.data = data;
	job.begin = 0;
	job.end = 1;
}

void idJobListLocal::AddParallelFor( jobFunc_t func, void *data, int count, int minBatchSize ) {
	assert( !running );
	if ( count <= 0 ) {
		return;
	}
	if ( minBatchSize < 1 ) {
		minBatchSize = 1;
	}

	// single-threaded: one call over the whole range, exactly like the original serial loop
	if ( !owner->IsMultithreaded() ) {
		jobEntry_t &job = jobs.Alloc();
		job.func = func;
		job.data = data;
		job.begin = 0;
		job.end = count;
		return;
	}

	// a few batches per thread so threads that finish early can steal remaining work
	const int wantedBatches = owner->GetNumParallelSlots() * 4;
	int batchSize = ( count + wantedBatches - 1 ) / wantedBatches;
	if ( batchSize < minBatchSize ) {
		batchSize = minBatchSize;
	}

	for ( int begin = 0; begin < count; begin += batchSize ) {
		jobEntry_t &job = jobs.Alloc();
		job.func = func;
		job.data = data;
		job.begin = begin;
		job.end = Min( begin + batchSize, count );
	}
}

void idJobListLocal::Submit( void ) {
	owner->SubmitList( this );
}

void idJobListLocal::Wait( void ) {
	owner->WaitList( this );
}

bool idJobListLocal::IsDone( void ) const {
	return owner->IsListDone( this );
}

void idJobListLocal::Clear( void ) {
	assert( !running );
	jobs.SetNum( 0, false );
	nextJob = 0;
	numDone = 0;
}

/*
========================
idJobSystemLocal
========================
*/
idJobSystemLocal::idJobSystemLocal( void ) {
	// no SDL or engine calls here: this runs during static initialization
#if ID_JOBS_HAVE_THREADS
	mutex = NULL;
	workCond = NULL;
	doneCond = NULL;
	memset( workers, 0, sizeof( workers ) );
#endif
	initialized = false;
	quit = false;
	numWorkers = 0;
	statJobs = statJobsOnWorkers = statLists = 0;
	lastFrameJobs = lastFrameJobsOnWorkers = lastFrameLists = 0;
}

void idJobSystemLocal::Lock( void ) {
#if ID_JOBS_HAVE_THREADS
	if ( mutex ) {
		SDL_LockMutex( mutex );
	}
#endif
}

void idJobSystemLocal::Unlock( void ) {
#if ID_JOBS_HAVE_THREADS
	if ( mutex ) {
		SDL_UnlockMutex( mutex );
	}
#endif
}

void idJobSystemLocal::RunJob( const jobEntry_t &job ) {
	job.func( job.data, job.begin, job.end );
}

/*
========================
idJobSystemLocal::TakeJobLocked

Hands out the next job index of a submitted list. With onlyList set (a thread
waiting for its own list) only that list is considered, which keeps a waiter
from getting stuck inside some unrelated long job.
========================
*/
bool idJobSystemLocal::TakeJobLocked( idJobListLocal *onlyList, idJobListLocal *&outList, int &outIndex ) {
	if ( onlyList != NULL ) {
		if ( onlyList->nextJob >= onlyList->jobs.Num() ) {
			return false;
		}
		outList = onlyList;
		outIndex = onlyList->nextJob++;
		if ( onlyList->nextJob >= onlyList->jobs.Num() ) {
			activeLists.Remove( onlyList );
		}
		return true;
	}

	if ( activeLists.Num() == 0 ) {
		return false;
	}

	// FIFO over lists: oldest submitted list first
	idJobListLocal *list = activeLists[0];
	outList = list;
	outIndex = list->nextJob++;
	if ( list->nextJob >= list->jobs.Num() ) {
		activeLists.RemoveIndex( 0 );
	}
	return true;
}

void idJobSystemLocal::FinishJobLocked( idJobListLocal *list, bool onWorker ) {
	list->numDone++;
	statJobs++;
	if ( onWorker ) {
		statJobsOnWorkers++;
	}
#if ID_JOBS_HAVE_THREADS
	if ( list->numDone == list->jobs.Num() && doneCond ) {
		JobCondBroadcast( doneCond );
	}
#endif
}

void idJobSystemLocal::SubmitList( idJobListLocal *list ) {
	assert( !list->running );

	list->nextJob = 0;
	list->numDone = 0;

	const int numJobs = list->jobs.Num();
	if ( numJobs == 0 ) {
		return;
	}

	// original single-threaded path: run everything right now, in order, on this thread
	if ( !IsMultithreaded() ) {
		for ( int i = 0; i < numJobs; i++ ) {
			RunJob( list->jobs[i] );
		}
		list->nextJob = numJobs;
		list->numDone = numJobs;
		statJobs += numJobs;
		statLists++;
		return;
	}

#if ID_JOBS_HAVE_THREADS
	Lock();
	list->running = true;
	activeLists.Append( list );
	statLists++;
	// wake only as many workers as there are jobs, the rest can keep sleeping
	if ( numJobs >= numWorkers ) {
		JobCondBroadcast( workCond );
	} else {
		for ( int i = 0; i < numJobs; i++ ) {
			JobCondSignal( workCond );
		}
	}
	Unlock();
#endif
}

void idJobSystemLocal::WaitList( idJobListLocal *list ) {
	if ( !list->running ) {
		return;
	}

#if ID_JOBS_HAVE_THREADS
	Lock();
	while ( list->numDone < list->jobs.Num() ) {
		idJobListLocal *takenList;
		int index;
		if ( TakeJobLocked( list, takenList, index ) ) {
			// help instead of idling: the waiting thread is a worker too
			Unlock();
			RunJob( list->jobs[index] );
			Lock();
			FinishJobLocked( list, false );
		} else {
			// all remaining jobs of this list are running on workers
			JobCondWait( doneCond, mutex );
		}
	}
	list->running = false;
	Unlock();
#else
	list->running = false;
#endif
}

bool idJobSystemLocal::IsListDone( const idJobListLocal *list ) {
	Lock();
	const bool done = list->numDone >= list->jobs.Num();
	Unlock();
	return done;
}

#if ID_JOBS_HAVE_THREADS
int SDLCALL idJobSystemLocal::WorkerThread( void *parm ) {
	worker_t *self = (worker_t *)parm;
	idJobSystemLocal *sys = self->system;

	sys->Lock();
	while ( !sys->quit ) {
		idJobListLocal *list;
		int index;
		if ( sys->TakeJobLocked( NULL, list, index ) ) {
			sys->Unlock();
			RunJob( list->jobs[index] );
			sys->Lock();
			sys->FinishJobLocked( list, true );
		} else {
			JobCondWait( sys->workCond, sys->mutex );
		}
	}
	sys->Unlock();
	return 0;
}
#endif

int idJobSystemLocal::WantedWorkers( void ) const {
#if ID_JOBS_HAVE_THREADS
	if ( !com_jobs.GetBool() ) {
		return 0;
	}
	int count = com_jobThreads.GetInteger();
	if ( count <= 0 ) {
		// leave one core for the main thread, which helps executing jobs while it waits
		count = JobGetCPUCount() - 1;
	}
	return idMath::ClampInt( 0, MAX_JOB_THREADS, count );
#else
	return 0;
#endif
}

void idJobSystemLocal::StartWorkers( int count ) {
#if ID_JOBS_HAVE_THREADS
	assert( numWorkers == 0 );
	quit = false;
	for ( int i = 0; i < count; i++ ) {
		worker_t &w = workers[i];
		w.system = this;
		w.index = i;
		w.thread = JobCreateThread( WorkerThread, "JobWorker", &w );
		if ( w.thread == NULL ) {
			common->Warning( "Job system: could not create worker thread %d: %s", i, SDL_GetError() );
			break;
		}
		// publish the worker only after it exists so IsMultithreaded() never lies
		Lock();
		numWorkers++;
		Unlock();
	}
	if ( numWorkers > 0 ) {
		common->Printf( "Job system: %d worker thread(s) started\n", numWorkers );
	}
#endif
}

void idJobSystemLocal::StopWorkers( void ) {
#if ID_JOBS_HAVE_THREADS
	if ( numWorkers == 0 ) {
		return;
	}
	assert( activeLists.Num() == 0 );

	Lock();
	quit = true;
	JobCondBroadcast( workCond );
	Unlock();

	for ( int i = 0; i < numWorkers; i++ ) {
		SDL_WaitThread( workers[i].thread, NULL );
		workers[i].thread = NULL;
	}

	Lock();
	numWorkers = 0;
	quit = false;
	Unlock();
	common->Printf( "Job system: worker threads stopped, running single-threaded\n" );
#endif
}

static void Jobs_Info_f( const idCmdArgs &args ) {
	jobSystemLocal.PrintInfo();
}

/*
========================
Jobs_Test_f

Self test and rough benchmark: runs the same math once serially and once through
ParallelFor and checks that both produce bit identical results.
========================
*/
typedef struct {
	const float *	input;
	float *			output;
} jobTestData_t;

static void JobTestKernel( void *data, int begin, int end ) {
	jobTestData_t *d = (jobTestData_t *)data;
	for ( int i = begin; i < end; i++ ) {
		float v = d->input[i];
		for ( int k = 0; k < 32; k++ ) {
			v = idMath::Sqrt( v * v + 1.0f ) * 0.5f + idMath::Sin( v ) * 0.25f;
		}
		d->output[i] = v;
	}
}

static void Jobs_Test_f( const idCmdArgs &args ) {
	const int count = 1 << 20;
	float *input = new float[count];
	float *serialOut = new float[count];
	float *parallelOut = new float[count];
	for ( int i = 0; i < count; i++ ) {
		input[i] = (float)( i % 1000 ) * 0.01f;
	}

	jobTestData_t data;
	data.input = input;

	data.output = serialOut;
	double start = Sys_MillisecondsPrecise();
	JobTestKernel( &data, 0, count );
	const double serialMs = Sys_MillisecondsPrecise() - start;

	data.output = parallelOut;
	start = Sys_MillisecondsPrecise();
	jobSystem->ParallelFor( "jobs_test", JobTestKernel, &data, count, 1024 );
	const double parallelMs = Sys_MillisecondsPrecise() - start;

	const bool same = memcmp( serialOut, parallelOut, count * sizeof( float ) ) == 0;
	common->Printf( "jobs_test: %d items, serial %.2f ms, job system %.2f ms (%d workers), results %s\n",
		count, serialMs, parallelMs, jobSystem->GetNumWorkers(), same ? "IDENTICAL" : "DIFFERENT - BUG!" );

	delete[] input;
	delete[] serialOut;
	delete[] parallelOut;
}

void idJobSystemLocal::Init( void ) {
	if ( initialized ) {
		return;
	}
#if ID_JOBS_HAVE_THREADS
	mutex = SDL_CreateMutex();
	workCond = JobCondCreate();
	doneCond = JobCondCreate();
	if ( !mutex || !workCond || !doneCond ) {
		common->Warning( "Job system: could not create sync primitives (%s), staying single-threaded", SDL_GetError() );
		if ( doneCond ) { JobCondDestroy( doneCond ); doneCond = NULL; }
		if ( workCond ) { JobCondDestroy( workCond ); workCond = NULL; }
		if ( mutex ) { SDL_DestroyMutex( mutex ); mutex = NULL; }
	}
#endif
	cmdSystem->AddCommand( "jobs_info", Jobs_Info_f, CMD_FL_SYSTEM, "prints job system state and statistics of the last frame" );
	cmdSystem->AddCommand( "jobs_test", Jobs_Test_f, CMD_FL_SYSTEM, "runs a job system self test / benchmark" );

	// worker threads start in BeginFrame(), after the config files set com_jobs
	com_jobs.SetModified();
	initialized = true;
}

void idJobSystemLocal::Shutdown( void ) {
	if ( !initialized ) {
		return;
	}
	StopWorkers();
	cmdSystem->RemoveCommand( "jobs_info" );
	cmdSystem->RemoveCommand( "jobs_test" );
#if ID_JOBS_HAVE_THREADS
	if ( doneCond ) { JobCondDestroy( doneCond ); doneCond = NULL; }
	if ( workCond ) { JobCondDestroy( workCond ); workCond = NULL; }
	if ( mutex ) { SDL_DestroyMutex( mutex ); mutex = NULL; }
#endif
	initialized = false;
}

void idJobSystemLocal::BeginFrame( void ) {
	if ( !initialized ) {
		return;
	}

	// only the main thread changes the worker count, between frames, when no list is running
	if ( com_jobs.IsModified() || com_jobThreads.IsModified() ) {
		com_jobs.ClearModified();
		com_jobThreads.ClearModified();
#if ID_JOBS_HAVE_THREADS
		const int wanted = mutex ? WantedWorkers() : 0;
#else
		const int wanted = 0;
		if ( com_jobs.GetBool() ) {
			common->Warning( "Job system: this build's SDL version can't create worker threads, com_jobs is ignored" );
		}
#endif
		if ( wanted != numWorkers ) {
			StopWorkers();
			StartWorkers( wanted );
		}
	}

	Lock();
	lastFrameJobs = statJobs;
	lastFrameJobsOnWorkers = statJobsOnWorkers;
	lastFrameLists = statLists;
	statJobs = statJobsOnWorkers = statLists = 0;
	Unlock();
}

idJobList *idJobSystemLocal::AllocJobList( const char *name ) {
	return new idJobListLocal( this, name );
}

void idJobSystemLocal::FreeJobList( idJobList *jobList ) {
	delete jobList;	// the destructor waits if it is still running
}

void idJobSystemLocal::ParallelFor( const char *name, jobFunc_t func, void *data, int count, int minBatchSize ) {
	if ( count <= 0 ) {
		return;
	}
	if ( !IsMultithreaded() || count <= minBatchSize ) {
		func( data, 0, count );
		return;
	}
	// a list on the stack keeps nested ParallelFor calls from worker threads independent
	idJobListLocal list( this, name );
	list.AddParallelFor( func, data, count, minBatchSize );
	list.Submit();
	list.Wait();
}

void idJobSystemLocal::PrintInfo( void ) {
#if ID_JOBS_HAVE_THREADS
	const int cpus = JobGetCPUCount();
#else
	const int cpus = 1;
#endif
	common->Printf( "Job system: %s\n", IsMultithreaded() ? "multithreaded" : "single-threaded (original path)" );
	common->Printf( "  com_jobs %d, com_jobThreads %d, logical CPUs %d, worker threads %d\n",
		com_jobs.GetInteger(), com_jobThreads.GetInteger(), cpus, numWorkers );
	common->Printf( "  last frame: %d job lists, %d jobs, %d of them on worker threads\n",
		lastFrameLists, lastFrameJobs, lastFrameJobsOnWorkers );
#if !ID_JOBS_HAVE_THREADS
	common->Printf( "  this build's SDL version can't create worker threads with a large stack (needs SDL 2.0.9+)\n" );
#endif
}

// End of Code Modification - Job System
