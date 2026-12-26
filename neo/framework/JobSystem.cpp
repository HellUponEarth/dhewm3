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
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "sys/sys_public.h"

#include "framework/JobSystem.h"
// Code Modification - Job Graph: lock-free primitives
#include "framework/Atomics.h"
// End of Code Modification - Job Graph
// Code Modification - Job Graph: per-job profiler zones (Tracy builds only)
#include "framework/Profiling.h"
// End of Code Modification - Job Graph

/*
===============================================================================

	SDL compatibility layer

	The engine still builds against SDL 1.2, SDL2 and SDL3 and as C++98, so
	std::thread / std::atomic can't be relied on. Threads, the sleep mutex, the
	condition variables and the atomics all come from SDL (atomics exist since 2.0.2,
	threads with a chosen stack size since 2.0.9).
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

// Code Modification - Job Graph: atomics for the lock-free job taking (framework/Atomics.h)
typedef idAtomicInt_t	jobAtomic_t;
typedef idAtomicPtr_t	jobAtomicPtr_t;
#define JobAtomicGet( a )			idAtomic_Get( a )
#define JobAtomicSet( a, v )		idAtomic_Set( a, v )
#define JobAtomicAdd( a, v )		idAtomic_Add( a, v )
#define JobAtomicGetPtr( p )		idAtomic_GetPtr( p )
#define JobAtomicSetPtr( p, v )		idAtomic_SetPtr( p, v )
// End of Code Modification - Job Graph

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

// Code Modification - Job Graph: spin hint while a worker briefly polls for new work before it sleeps
#define JobPause()	idAtomic_Pause()

// the calling thread's slot, see idJobSystem::GetThreadIndex(); Init() sets 0 on the main thread, workers
// and registered threads set theirs, every other thread keeps -1
#if defined( _MSC_VER )
	static __declspec( thread ) int	jobThreadIndex = -1;
#else
	static __thread int				jobThreadIndex = -1;
#endif
// End of Code Modification - Job Graph

// Code Modification - Render Thread: job domains. Every list belongs to the thread that started the work: the
// main thread (0), a registered thread such as the render thread (its index), and a list submitted from inside
// a job belongs to that job's domain. Workers run jobs of every domain, but the main thread and registered
// threads only help with lists of their own domain while they wait. Otherwise the main thread could end up
// running a render thread job (Vulkan recording) in the middle of the game logic, and a job that waits for the
// main thread could then never finish.
#if defined( _MSC_VER )
	static __declspec( thread ) int	jobDomain = -1;
#else
	static __thread int				jobDomain = -1;
#endif
// End of Code Modification - Render Thread

idCVar com_jobs( "com_jobs", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"use the multithreaded job system. 0 = original single-threaded path (jobs run inline on the calling thread), 1 = run jobs on worker threads" );
// Code Modification - CPU Cores Default
// Configs archive every cvar, so the new defaults of com_jobs and r_renderThread would never reach an existing
// config: this moves older ones once. Turning them off afterwards sticks.
static idCVar com_coresVersion( "com_coresVersion", "0", CVAR_SYSTEM | CVAR_INTEGER | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the multi-core defaults this config was moved to" );
// End of Code Modification - CPU Cores Default
idCVar com_jobThreads( "com_jobThreads", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"number of job worker threads when com_jobs is 1. 0 = automatic (logical CPU cores - 1)", 0, MAX_JOB_THREADS );
// Code Modification - Job Graph: waking a sleeping thread costs several microseconds, more than many small
// jobs take. Workers that just ran out of work poll for this many pause loops first, which keeps every core
// fed when the frame submits job lists back to back (about 10 to 40 microseconds at the default).
idCVar com_jobSpin( "com_jobSpin", "2000", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"with com_jobs 1: pause loops an idle job worker polls for new work before it sleeps. 0 = sleep at once (saves power, adds wake-up latency)", 0, 1000000 );
// End of Code Modification - Job Graph

class idJobSystemLocal;

typedef struct {
	jobFunc_t		func;
	void *			data;
	int				begin;
	int				end;
} jobEntry_t;

// Code Modification - Job Graph: the job system is rewritten around a lock-free "taking" path (see below);
// the original version handed out every single job under one global mutex.

/*
===============================================================================

	How the work is shared

	Submitted job lists are published in a fixed table of slots. A thread looking
	for work scans the table and reserves the next job of a list with one atomic
	increment of that list's nextJob counter; finished jobs increment numDone. No
	lock is taken per job, so many tiny jobs no longer serialize on a mutex and
	every core stays busy.

	A list can only be freed after Wait() returned, and Wait() first takes the list
	out of its slot and then waits until no thread is between "read the slot" and
	"reserve a job" (the slot's users counter, held for a few instructions only).

	The mutex is only used for rare events: publishing / retiring a list, the job
	graph (dependencies), statistics and the sleep / wake-up of threads.

	Job graph: idJobList::DependsOn() holds a submitted list back until all of its
	dependencies finished. The thread that finishes the last job of a list publishes
	every dependent list whose last dependency that was. The submitting thread never
	has to wait between the steps of a chain.

===============================================================================
*/

static const int MAX_ACTIVE_JOB_LISTS = 256;

enum jobListState_t {
	JOBLIST_IDLE,			// never submitted since construction / Clear()
	JOBLIST_HELD,			// submitted, waiting for dependencies
	JOBLIST_PUBLISHED,		// in a slot (or the overflow queue), jobs may be taken
	JOBLIST_FINISHED		// every job of the last submission finished
};

/*
===============================================================================

	idJobListLocal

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
	virtual void			DependsOn( idJobList *other );

	idJobSystemLocal *		owner;
	idStr					name;
	idList<jobEntry_t>		jobs;			// written by the owning thread before Submit(), read-only while running
	int						numJobs;		// jobs.Num() at Submit()
	bool					running;		// submitted and not waited for yet (owning thread only)

#if ID_JOBS_HAVE_THREADS
	jobAtomic_t				nextJob;		// next job index a thread may reserve
	jobAtomic_t				numDone;		// finished jobs
	jobAtomic_t				busyMicroSec;	// CPU time spent in this list's jobs, for jobs_info
	jobAtomic_t				state;			// jobListState_t; written under the mutex, read without it by the owner
#else
	int						nextJob;
	int						numDone;
	int						busyMicroSec;
	int						state;
#endif

	// protected by idJobSystemLocal::mutex
	idList<idJobListLocal *> dependencies;	// set by DependsOn(), kept until Clear()
	idList<idJobListLocal *> dependents;	// held lists to release when this one finishes
	int						pendingDeps;
	int						slot;			// index in the slot table while published, else -1
	// Code Modification - Render Thread: see jobDomain, set by SubmitList()
	int						domain;
	// End of Code Modification - Render Thread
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

	virtual int				GetThreadIndex( void ) const { return jobThreadIndex; }
	virtual int				RegisterThread( const char *name );

	// internal, used by idJobListLocal and the worker threads
	void					Lock( void );
	void					Unlock( void );
	void					SubmitList( idJobListLocal *list );
	void					WaitList( idJobListLocal *list );
	bool					IsListDone( const idJobListLocal *list );
	void					AddDependency( idJobListLocal *list, idJobListLocal *other );
	void					ClearList( idJobListLocal *list );
	void					RetireList( idJobListLocal *list );

	void					PrintInfo( void );

private:
	void					RunJob( idJobListLocal *list, int index );
	bool					TakeFromList( idJobListLocal *list, int &index );
	// Code Modification - Render Thread: domain >= 0 only takes lists of that domain (see jobDomain)
	bool					RunAnyJob( int scanStart, int domain = -1 );
	// End of Code Modification - Render Thread
	void					PublishLocked( idJobListLocal *list, idList<idJobListLocal *> &runInline );
	void					FinishList( idJobListLocal *list );
	void					RunListInline( idJobListLocal *list );
	void					AddListStatsLocked( const idJobListLocal *list );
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

	typedef struct {
		jobAtomic_t			users;			// threads between reading 'list' and reserving a job
		jobAtomicPtr_t		list;			// idJobListLocal *, NULL when free
	} listSlot_t;

	jobMutex_t *			mutex;
	jobCond_t *				workCond;		// broadcast when lists were published or the workers must quit
	jobCond_t *				doneCond;		// broadcast when a job list finished
	worker_t				workers[MAX_JOB_THREADS];
	listSlot_t				slots[MAX_ACTIVE_JOB_LISTS];
	jobAtomic_t				slotHighWater;	// slots [0, slotHighWater) may be in use
	jobAtomic_t				workEpoch;		// incremented on every publish, lets sleeping threads detect new work
	jobAtomic_t				nextThreadSlot;	// RegisterThread() hands out MAX_JOB_THREADS + 1 ...
#endif

	idList<idJobListLocal *> overflow;		// published lists that found no free slot (protected by mutex)

	bool					initialized;
	volatile bool			quit;
	int						numWorkers;

	// statistics, protected by mutex
	typedef struct {
		idStr				name;
		int					lists;
		int					jobs;
		double				ms;
	} listStats_t;
	idList<listStats_t>		frameStats;
	idList<listStats_t>		lastFrameStats;
	int						statJobs;
	int						statJobsOnWorkers;
	int						statLists;
	int						lastFrameJobs;
	int						lastFrameJobsOnWorkers;
	int						lastFrameLists;
};

static idJobSystemLocal		jobSystemLocal;
idJobSystem *				jobSystem = &jobSystemLocal;

#if ID_JOBS_HAVE_THREADS
	#define LIST_GET( a )		JobAtomicGet( const_cast<jobAtomic_t *>( &(a) ) )
	#define LIST_SET( a, v )	JobAtomicSet( &(a), v )
	#define LIST_ADD( a, v )	JobAtomicAdd( &(a), v )
#else
	static int JobPlainAdd( int &a, int v ) { const int old = a; a += v; return old; }
	#define LIST_GET( a )		(a)
	#define LIST_SET( a, v )	( (a) = (v) )
	#define LIST_ADD( a, v )	JobPlainAdd( a, v )
#endif

/*
========================
idJobListLocal
========================
*/
idJobListLocal::idJobListLocal( idJobSystemLocal *owner_, const char *name_ ) {
	owner = owner_;
	name = name_ ? name_ : "unnamed";
	jobs.SetGranularity( 64 );
	numJobs = 0;
	running = false;
	LIST_SET( nextJob, 0 );
	LIST_SET( numDone, 0 );
	LIST_SET( busyMicroSec, 0 );
	pendingDeps = 0;
	LIST_SET( state, JOBLIST_IDLE );
	slot = -1;
	domain = -1;	// Code Modification - Render Thread
}

idJobListLocal::~idJobListLocal( void ) {
	// never free a list that workers may still read
	if ( running ) {
		Wait();
	}
	owner->ClearList( this );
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

	// a few batches per thread so threads that finish early can take the remaining work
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
	numJobs = 0;
	LIST_SET( nextJob, 0 );
	LIST_SET( numDone, 0 );
	owner->ClearList( this );
}

void idJobListLocal::DependsOn( idJobList *other ) {
	assert( !running );
	if ( other == NULL || other == this ) {
		return;
	}
	owner->AddDependency( this, static_cast<idJobListLocal *>( other ) );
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
	memset( slots, 0, sizeof( slots ) );
	memset( &slotHighWater, 0, sizeof( slotHighWater ) );
	memset( &workEpoch, 0, sizeof( workEpoch ) );
	memset( &nextThreadSlot, 0, sizeof( nextThreadSlot ) );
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

int idJobSystemLocal::RegisterThread( const char *name ) {
#if ID_JOBS_HAVE_THREADS
	const int index = MAX_JOB_THREADS + 1 + JobAtomicAdd( &nextThreadSlot, 1 );
	if ( index < MAX_JOB_THREAD_SLOTS ) {
		jobThreadIndex = index;
		jobDomain = index;	// Code Modification - Render Thread: its lists form a domain of their own
		return index;
	}
	common->Warning( "Job system: no free thread slot for '%s'", name ? name : "?" );
#endif
	return -1;
}

/*
========================
idJobSystemLocal::RunJob

Runs one reserved job and counts it. The thread that finishes the last job of
the list publishes its dependents and wakes the threads waiting for it.
========================
*/
void idJobSystemLocal::RunJob( idJobListLocal *list, int index ) {
	const jobEntry_t &job = list->jobs[index];
	// read before numDone is counted: once the last job is counted the owner may free the list
	const int numJobs = list->numJobs;
	const double start = Sys_MillisecondsPrecise();
	{
		// Code Modification - Render Thread: lists submitted by this job belong to the same domain
		const int savedDomain = jobDomain;
		jobDomain = list->domain;
		// End of Code Modification - Render Thread
		D3P_BeginCPUSampleDynamic( jobZone, list->name.c_str() );
		job.func( job.data, job.begin, job.end );
		D3P_EndCPUSample( jobZone );
		jobDomain = savedDomain;	// Code Modification - Render Thread
	}
	LIST_ADD( list->busyMicroSec, (int)( ( Sys_MillisecondsPrecise() - start ) * 1000.0 ) );

	if ( LIST_ADD( list->numDone, 1 ) + 1 == numJobs ) {
		// only the thread that counted the last job gets here, and the owner waits for the FINISHED state
		FinishList( list );
	}
}

/*
========================
idJobSystemLocal::TakeFromList

Reserves the next job of a list the caller knows to be alive (its own list).
========================
*/
bool idJobSystemLocal::TakeFromList( idJobListLocal *list, int &index ) {
	if ( LIST_GET( list->nextJob ) >= list->numJobs ) {
		return false;
	}
	index = LIST_ADD( list->nextJob, 1 );
	return index < list->numJobs;
}

/*
========================
idJobSystemLocal::RunAnyJob

Scans the slot table for any published list with a job left and runs one job.
Returns false when no work was found.
========================
*/
bool idJobSystemLocal::RunAnyJob( int scanStart, int domain ) {
#if ID_JOBS_HAVE_THREADS
	const int highWater = JobAtomicGet( &slotHighWater );
	if ( highWater <= 0 ) {
		return false;
	}
	for ( int i = 0; i < highWater; i++ ) {
		listSlot_t &s = slots[ ( scanStart + i ) % highWater ];
		if ( JobAtomicGetPtr( &s.list ) == NULL ) {
			continue;
		}
		JobAtomicAdd( &s.users, 1 );
		idJobListLocal *list = (idJobListLocal *)JobAtomicGetPtr( &s.list );
		int index = -1;
		// Code Modification - Render Thread: the waiting main / render thread keeps to its own domain
		const bool took = ( list != NULL ) && ( domain < 0 || list->domain == domain ) && TakeFromList( list, index );
		// End of Code Modification - Render Thread
		// the reserved job keeps the list alive (it can't finish without it), so the slot can be released now
		JobAtomicAdd( &s.users, -1 );
		if ( took ) {
			RunJob( list, index );
			return true;
		}
	}
#endif
	return false;
}

/*
========================
idJobSystemLocal::PublishLocked

Makes a list's jobs available. Called with the mutex held. In single-threaded
mode the list is queued to run on the calling thread after the mutex is released.
========================
*/
void idJobSystemLocal::PublishLocked( idJobListLocal *list, idList<idJobListLocal *> &runInline ) {
	LIST_SET( list->state, JOBLIST_PUBLISHED );
	// single-threaded mode, and lists without jobs (pure join nodes of a graph), finish on the calling thread
	if ( !IsMultithreaded() || list->numJobs == 0 ) {
		runInline.Append( list );
		return;
	}
#if ID_JOBS_HAVE_THREADS
	int freeSlot = -1;
	for ( int i = 0; i < MAX_ACTIVE_JOB_LISTS; i++ ) {
		if ( JobAtomicGetPtr( &slots[i].list ) == NULL && JobAtomicGet( &slots[i].users ) == 0 ) {
			freeSlot = i;
			break;
		}
	}
	if ( freeSlot < 0 ) {
		// more than MAX_ACTIVE_JOB_LISTS lists in flight: published as soon as a slot frees up
		overflow.Append( list );
		return;
	}
	list->slot = freeSlot;
	JobAtomicSetPtr( &slots[freeSlot].list, list );
	if ( freeSlot >= JobAtomicGet( &slotHighWater ) ) {
		JobAtomicSet( &slotHighWater, freeSlot + 1 );
	}
	JobAtomicAdd( &workEpoch, 1 );
	JobCondBroadcast( workCond );
#endif
}

/*
========================
idJobSystemLocal::RetireList

Takes a list out of its slot and waits until no thread can still read it there.
========================
*/
void idJobSystemLocal::RetireList( idJobListLocal *list ) {
#if ID_JOBS_HAVE_THREADS
	Lock();
	const int s = list->slot;
	if ( s >= 0 && JobAtomicGetPtr( &slots[s].list ) == list ) {
		JobAtomicSetPtr( &slots[s].list, NULL );
	}
	list->slot = -1;
	overflow.Remove( list );
	Unlock();
	if ( s >= 0 ) {
		while ( JobAtomicGet( &slots[s].users ) != 0 ) {
			JobPause();
		}
	}
#endif
}

/*
========================
idJobSystemLocal::FinishList

Called by the thread that finished a list's last job.
========================
*/
void idJobSystemLocal::FinishList( idJobListLocal *list ) {
	idList<idJobListLocal *> runInline;

	Lock();
	LIST_SET( list->state, JOBLIST_FINISHED );
	AddListStatsLocked( list );
#if ID_JOBS_HAVE_THREADS
	// the owner may have run every job of a list that still waited in the overflow queue
	overflow.Remove( list );
	// free the slot right away so other lists can use it; Wait()/RetireList() still waits for slot readers
	if ( list->slot >= 0 && JobAtomicGetPtr( &slots[list->slot].list ) == list ) {
		JobAtomicSetPtr( &slots[list->slot].list, NULL );
	}
	// a slot became free: publish a list from the overflow queue
	if ( overflow.Num() > 0 ) {
		idJobListLocal *next = overflow[0];
		overflow.RemoveIndex( 0 );
		PublishLocked( next, runInline );
	}
#endif
	// release the lists that waited for this one
	for ( int i = 0; i < list->dependents.Num(); i++ ) {
		idJobListLocal *dep = list->dependents[i];
		if ( --dep->pendingDeps == 0 && LIST_GET( dep->state ) == JOBLIST_HELD ) {
			PublishLocked( dep, runInline );
		}
	}
	list->dependents.SetNum( 0, false );
#if ID_JOBS_HAVE_THREADS
	if ( doneCond ) {
		JobCondBroadcast( doneCond );
	}
#endif
	Unlock();

	// single-threaded mode: released dependents run right here, keeping the serial order of the graph
	for ( int i = 0; i < runInline.Num(); i++ ) {
		RunListInline( runInline[i] );
	}
}

void idJobSystemLocal::RunListInline( idJobListLocal *list ) {
	if ( list->numJobs == 0 ) {
		FinishList( list );
		return;
	}
	int index;
	while ( TakeFromList( list, index ) ) {
		RunJob( list, index );
	}
}

void idJobSystemLocal::AddListStatsLocked( const idJobListLocal *list ) {
	statJobs += list->numJobs;
	statLists++;
	const double ms = LIST_GET( list->busyMicroSec ) * 0.001;
	for ( int i = 0; i < frameStats.Num(); i++ ) {
		if ( frameStats[i].name == list->name ) {
			frameStats[i].lists++;
			frameStats[i].jobs += list->numJobs;
			frameStats[i].ms += ms;
			return;
		}
	}
	if ( frameStats.Num() < 128 ) {
		listStats_t &st = frameStats.Alloc();
		st.name = list->name;
		st.lists = 1;
		st.jobs = list->numJobs;
		st.ms = ms;
	}
}

void idJobSystemLocal::AddDependency( idJobListLocal *list, idJobListLocal *other ) {
	Lock();
	list->dependencies.AddUnique( other );
	Unlock();
}

void idJobSystemLocal::ClearList( idJobListLocal *list ) {
	RetireList( list );
	Lock();
	// drop the links of this list in both directions so a freed list is never touched again
	for ( int i = 0; i < list->dependencies.Num(); i++ ) {
		list->dependencies[i]->dependents.Remove( list );
	}
	list->dependencies.Clear();
	list->pendingDeps = 0;
	LIST_SET( list->state, JOBLIST_IDLE );
	Unlock();
}

void idJobSystemLocal::SubmitList( idJobListLocal *list ) {
	assert( !list->running );

	list->numJobs = list->jobs.Num();
	list->domain = jobDomain;	// Code Modification - Render Thread
	LIST_SET( list->nextJob, 0 );
	LIST_SET( list->numDone, 0 );
	LIST_SET( list->busyMicroSec, 0 );

	idList<idJobListLocal *> runInline;

	Lock();
	list->running = true;
	list->pendingDeps = 0;
	for ( int i = 0; i < list->dependencies.Num(); i++ ) {
		idJobListLocal *dep = list->dependencies[i];
		if ( LIST_GET( dep->state ) != JOBLIST_FINISHED ) {
			dep->dependents.AddUnique( list );
			list->pendingDeps++;
		}
	}
	// a list without jobs counts as finished once its dependencies are (a join node of the graph)
	if ( list->pendingDeps > 0 ) {
		LIST_SET( list->state, JOBLIST_HELD );
	} else {
		PublishLocked( list, runInline );
	}
	Unlock();

	// original single-threaded path: run everything right now, in order, on this thread
	for ( int i = 0; i < runInline.Num(); i++ ) {
		RunListInline( runInline[i] );
	}
}

void idJobSystemLocal::WaitList( idJobListLocal *list ) {
	if ( !list->running ) {
		return;
	}

	int scanStart = ( jobThreadIndex + 1 ) * 7;
	while ( LIST_GET( list->numDone ) < list->numJobs || LIST_GET( list->state ) != JOBLIST_FINISHED ) {
		int index;
		if ( LIST_GET( list->state ) == JOBLIST_PUBLISHED && TakeFromList( list, index ) ) {
			// help instead of idling: the waiting thread is a worker too
			RunJob( list, index );
			continue;
		}
		if ( !IsMultithreaded() ) {
			if ( LIST_GET( list->state ) == JOBLIST_HELD ) {
				// a dependency was never submitted: run anyway instead of hanging the single-threaded engine
				common->Warning( "Job list '%s' waited for a dependency that was never submitted", list->name.c_str() );
				Lock();
				list->pendingDeps = 0;
				LIST_SET( list->state, JOBLIST_PUBLISHED );
				Unlock();
				RunListInline( list );
				continue;
			}
			break;
		}
		// own list blocked by dependencies or all of its jobs running elsewhere: help with any other work
		// Code Modification - Render Thread: workers help with any domain, the main / render thread with its own
		const bool isWorker = jobThreadIndex >= 1 && jobThreadIndex <= MAX_JOB_THREADS;
		if ( RunAnyJob( scanStart++, isWorker ? -1 : jobDomain ) ) {
		// End of Code Modification - Render Thread
			continue;
		}
#if ID_JOBS_HAVE_THREADS
		Lock();
		if ( LIST_GET( list->numDone ) < list->numJobs || LIST_GET( list->state ) != JOBLIST_FINISHED ) {
			JobCondWait( doneCond, mutex );
		}
		Unlock();
#endif
	}

	RetireList( list );
	list->running = false;
}

bool idJobSystemLocal::IsListDone( const idJobListLocal *list ) {
	Lock();
	const bool done = !list->running || LIST_GET( list->state ) == JOBLIST_FINISHED;
	Unlock();
	return done;
}

#if ID_JOBS_HAVE_THREADS
int SDLCALL idJobSystemLocal::WorkerThread( void *parm ) {
	worker_t *self = (worker_t *)parm;
	idJobSystemLocal *sys = self->system;
	jobThreadIndex = 1 + self->index;
	// Code Modification - Crash Reports: not va(), its buffer isn't safe here
	char threadName[32];
	idStr::snPrintf( threadName, sizeof( threadName ), "job worker %d", 1 + self->index );
	CrashReport_InitThread( threadName );
	// End of Code Modification - Crash Reports

	int scanStart = self->index * 7;
	while ( !sys->quit ) {
		const int epoch = JobAtomicGet( &sys->workEpoch );
		if ( sys->RunAnyJob( scanStart++ ) ) {
			continue;
		}
		// briefly poll before sleeping: the next list of the frame usually comes within microseconds
		const int spin = com_jobSpin.GetInteger();
		bool found = false;
		for ( int i = 0; i < spin && !sys->quit; i++ ) {
			JobPause();
			if ( ( i & 63 ) == 63 && JobAtomicGet( &sys->workEpoch ) != epoch ) {
				found = true;
				break;
			}
		}
		if ( found ) {
			continue;
		}
		sys->Lock();
		// publishing bumps the epoch under the mutex, so no wake-up can be lost between the check and the wait
		if ( !sys->quit && JobAtomicGet( &sys->workEpoch ) == epoch ) {
			JobCondWait( sys->workCond, sys->mutex );
		}
		sys->Unlock();
	}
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

	Lock();
	quit = true;
	JobAtomicAdd( &workEpoch, 1 );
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
ParallelFor and checks that both produce bit identical results. Then runs a small
job graph (A -> B, A -> C, B + C -> D) and checks that the order was kept.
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

typedef struct {
	int *			values;		// stage writes values[i] = f( input values )
	const int *		inputA;
	const int *		inputB;
	int				add;
} jobGraphTestData_t;

static void JobGraphTestKernel( void *data, int begin, int end ) {
	jobGraphTestData_t *d = (jobGraphTestData_t *)data;
	for ( int i = begin; i < end; i++ ) {
		int v = d->add;
		if ( d->inputA ) { v += d->inputA[i]; }
		if ( d->inputB ) { v += d->inputB[i]; }
		d->values[i] = v;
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

	// job graph: submitted in reverse order on purpose, the dependencies must still hold
	const int n = 4096;
	int *a = new int[n], *b = new int[n], *c = new int[n], *d = new int[n];
	jobGraphTestData_t da = { a, NULL, NULL, 1 };
	jobGraphTestData_t db = { b, a, NULL, 10 };
	jobGraphTestData_t dc = { c, a, NULL, 100 };
	jobGraphTestData_t dd = { d, b, c, 1000 };
	idJobList *la = jobSystem->AllocJobList( "jobs_test_a" );
	idJobList *lb = jobSystem->AllocJobList( "jobs_test_b" );
	idJobList *lc = jobSystem->AllocJobList( "jobs_test_c" );
	idJobList *ld = jobSystem->AllocJobList( "jobs_test_d" );
	la->AddParallelFor( JobGraphTestKernel, &da, n, 64 );
	lb->AddParallelFor( JobGraphTestKernel, &db, n, 64 );
	lc->AddParallelFor( JobGraphTestKernel, &dc, n, 64 );
	ld->AddParallelFor( JobGraphTestKernel, &dd, n, 64 );
	lb->DependsOn( la );
	lc->DependsOn( la );
	ld->DependsOn( lb );
	ld->DependsOn( lc );
	ld->Submit();
	lc->Submit();
	lb->Submit();
	la->Submit();
	ld->Wait();
	lc->Wait();
	lb->Wait();
	la->Wait();
	int bad = 0;
	for ( int i = 0; i < n; i++ ) {
		// a = 1, b = 11, c = 101, d = 1000 + 11 + 101
		if ( a[i] != 1 || b[i] != 11 || c[i] != 101 || d[i] != 1112 ) {
			bad++;
		}
	}
	common->Printf( "jobs_test: job graph A -> B, C -> D %s\n", bad == 0 ? "OK" : "WRONG ORDER - BUG!" );
	jobSystem->FreeJobList( ld );
	jobSystem->FreeJobList( lc );
	jobSystem->FreeJobList( lb );
	jobSystem->FreeJobList( la );
	delete[] a; delete[] b; delete[] c; delete[] d;
}

void idJobSystemLocal::Init( void ) {
	if ( initialized ) {
		return;
	}
	jobThreadIndex = 0;	// Init() runs on the main thread
	jobDomain = 0;		// Code Modification - Render Thread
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

	// Code Modification - CPU Cores Default: the first frame, the configs and the command line have been read
	if ( com_coresVersion.GetInteger() < 1 ) {
		com_coresVersion.SetInteger( 1 );
		com_jobs.SetBool( true );
		cvarSystem->SetCVarBool( "r_renderThread", true );
		cvarSystem->SetCVarBool( "r_vkParallelRecording", true );
	}
	// End of Code Modification - CPU Cores Default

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
	lastFrameStats = frameStats;
	frameStats.SetNum( 0, false );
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
	common->Printf( "  com_jobs %d, com_jobThreads %d, com_jobSpin %d, logical CPUs %d, worker threads %d\n",
		com_jobs.GetInteger(), com_jobThreads.GetInteger(), com_jobSpin.GetInteger(), cpus, numWorkers );
	Lock();
	common->Printf( "  last frame: %d job lists, %d jobs (CPU time per list name below)\n", lastFrameLists, lastFrameJobs );
	if ( lastFrameStats.Num() > 0 ) {
		common->Printf( "  %-32s %6s %7s %9s\n", "list", "lists", "jobs", "CPU ms" );
		for ( int i = 0; i < lastFrameStats.Num(); i++ ) {
			const listStats_t &st = lastFrameStats[i];
			common->Printf( "  %-32s %6d %7d %9.3f\n", st.name.c_str(), st.lists, st.jobs, st.ms );
		}
	}
	Unlock();
#if !ID_JOBS_HAVE_THREADS
	common->Printf( "  this build's SDL version can't create worker threads with a large stack (needs SDL 2.0.9+)\n" );
#endif
}

// End of Code Modification - Job Graph

// End of Code Modification - Job System
