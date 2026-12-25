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

// Code Modification - Streaming I/O: Whole file is new.
//
// One I/O thread serves every streaming system. A single thread is enough: the reads are large and
// sequential (a texture's mip levels are contiguous in its cache file), so one queue keeps the disk
// busy, and the work after a read (uploads) happens on the main thread anyway. The requests live in a
// fixed table (no allocation per read); the thread takes the highest priority queued request.
// Without threads (dedicated server, old SDL) StreamIO_Status() reads a queued request on the spot.

#include "sys/sys_sdl.h"

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/StreamingIO.h"

#if !defined( ID_DEDICATED ) && ( SDL_VERSION_ATLEAST( 3, 0, 0 ) || SDL_VERSION_ATLEAST( 2, 0, 9 ) )
	#define SIO_HAVE_THREADS 1
#else
	#define SIO_HAVE_THREADS 0
#endif

#if SIO_HAVE_THREADS
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_Mutex		sioMutex_t;
typedef SDL_Condition	sioCond_t;
#define SioCondCreate		SDL_CreateCondition
#define SioCondDestroy		SDL_DestroyCondition
#define SioCondWait			SDL_WaitCondition
#define SioCondBroadcast	SDL_BroadcastCondition
#else
typedef SDL_mutex		sioMutex_t;
typedef SDL_cond		sioCond_t;
#define SioCondCreate		SDL_CreateCond
#define SioCondDestroy		SDL_DestroyCond
#define SioCondWait			SDL_CondWait
#define SioCondBroadcast	SDL_CondBroadcast
#endif
#endif

typedef struct {
	streamIOStatus_t	status;
	int					generation;		// part of the handle, so a released slot's old handle is unknown
	unsigned int		order;			// submission order, oldest first among equal priorities
	int					priority;
	idFile *			file;
	int					offset;
	int					length;
	void *				dest;
} streamIORequest_t;

static struct {
	bool				initialized;
#if SIO_HAVE_THREADS
	SDL_Thread *		thread;
	sioMutex_t *		lock;
	sioCond_t *			wake;			// the I/O thread waits for queued requests or quit
	sioCond_t *			done;			// the main thread waits for a read in progress
	bool				quit;
#endif
	streamIORequest_t	requests[STREAMIO_MAX_REQUESTS];
	unsigned int		nextOrder;
	int					pending;		// queued + reading

	// statistics (written under the lock)
	int					reads;
	double				megabytes;
	double				readMsec;
} sio;

static void StreamIO_Lock( void ) {
#if SIO_HAVE_THREADS
	if ( sio.lock ) {
		SDL_LockMutex( sio.lock );
	}
#endif
}

static void StreamIO_Unlock( void ) {
#if SIO_HAVE_THREADS
	if ( sio.lock ) {
		SDL_UnlockMutex( sio.lock );
	}
#endif
}

static int StreamIO_Handle( int slot ) {
	return ( ( sio.requests[slot].generation & 0xfffff ) << 10 ) | ( slot + 1 );
}

static streamIORequest_t *StreamIO_Find( int handle ) {
	const int slot = ( handle & 1023 ) - 1;
	if ( handle <= 0 || slot < 0 || slot >= STREAMIO_MAX_REQUESTS ) {
		return NULL;
	}
	streamIORequest_t &r = sio.requests[slot];
	if ( r.status == STREAMIO_NONE || StreamIO_Handle( slot ) != handle ) {
		return NULL;
	}
	return &r;
}

// any thread, without the lock: only the thread that set STREAMIO_READING touches the request
static bool StreamIO_DoRead( streamIORequest_t &r, double &msec ) {
	const double start = Sys_MillisecondsPrecise();
	bool ok = r.file && r.offset >= 0 && r.length >= 0;
	if ( ok && r.file->Tell() != r.offset ) {
		ok = r.file->Seek( r.offset, FS_SEEK_SET ) == 0;
	}
	if ( ok && r.length > 0 ) {
		ok = r.file->Read( r.dest, r.length ) == r.length;
	}
	msec = Sys_MillisecondsPrecise() - start;
	return ok;
}

static int StreamIO_TakeQueued( void ) {
	int best = -1;
	for ( int i = 0; i < STREAMIO_MAX_REQUESTS; i++ ) {
		const streamIORequest_t &r = sio.requests[i];
		if ( r.status != STREAMIO_QUEUED ) {
			continue;
		}
		if ( best < 0 || r.priority > sio.requests[best].priority
			|| ( r.priority == sio.requests[best].priority && (int)( r.order - sio.requests[best].order ) < 0 ) ) {
			best = i;
		}
	}
	return best;
}

static void StreamIO_Finish( streamIORequest_t &r, bool ok, double msec ) {
	r.status = ok ? STREAMIO_DONE : STREAMIO_FAILED;
	sio.pending--;
	if ( ok ) {
		sio.reads++;
		sio.megabytes += r.length / ( 1024.0 * 1024.0 );
	}
	sio.readMsec += msec;
}

#if SIO_HAVE_THREADS
static int SDLCALL StreamIO_Thread( void * ) {
	CrashReport_InitThread( "file streaming" );	// Code Modification - Crash Reports
	SDL_LockMutex( sio.lock );
	while ( 1 ) {
		int slot = -1;
		while ( !sio.quit && ( slot = StreamIO_TakeQueued() ) < 0 ) {
			SioCondWait( sio.wake, sio.lock );
		}
		if ( sio.quit ) {
			break;
		}
		streamIORequest_t &r = sio.requests[slot];
		r.status = STREAMIO_READING;
		SDL_UnlockMutex( sio.lock );

		double msec = 0.0;
		const bool ok = StreamIO_DoRead( r, msec );

		SDL_LockMutex( sio.lock );
		StreamIO_Finish( r, ok, msec );
		SioCondBroadcast( sio.done );
	}
	SDL_UnlockMutex( sio.lock );
	return 0;
}
#endif

void StreamIO_Init( void ) {
	if ( sio.initialized ) {
		return;
	}
	memset( &sio, 0, sizeof( sio ) );
#if SIO_HAVE_THREADS
	sio.lock = SDL_CreateMutex();
	sio.wake = SioCondCreate();
	sio.done = SioCondCreate();
	if ( sio.lock && sio.wake && sio.done ) {
		// reads need little stack; SDL's default (or the platform's) is plenty
		sio.thread = SDL_CreateThread( StreamIO_Thread, "streamIO", NULL );
	}
	if ( !sio.thread ) {
		common->Warning( "StreamIO: couldn't start the I/O thread, streaming reads run on the main thread" );
		if ( sio.wake ) {
			SioCondDestroy( sio.wake );
		}
		if ( sio.done ) {
			SioCondDestroy( sio.done );
		}
		if ( sio.lock ) {
			SDL_DestroyMutex( sio.lock );
		}
		sio.lock = NULL;
		sio.wake = sio.done = NULL;
	}
#endif
	sio.initialized = true;
}

void StreamIO_Shutdown( void ) {
	if ( !sio.initialized ) {
		return;
	}
#if SIO_HAVE_THREADS
	if ( sio.thread ) {
		SDL_LockMutex( sio.lock );
		sio.quit = true;
		SioCondBroadcast( sio.wake );
		SDL_UnlockMutex( sio.lock );
		SDL_WaitThread( sio.thread, NULL );	// finishes the read in progress first
		sio.thread = NULL;
	}
#endif
	for ( int i = 0; i < STREAMIO_MAX_REQUESTS; i++ ) {
		if ( sio.requests[i].status != STREAMIO_NONE && sio.requests[i].file ) {
			fileSystem->CloseFile( sio.requests[i].file );
		}
		sio.requests[i].status = STREAMIO_NONE;
		sio.requests[i].file = NULL;
	}
#if SIO_HAVE_THREADS
	if ( sio.lock ) {
		SioCondDestroy( sio.wake );
		SioCondDestroy( sio.done );
		SDL_DestroyMutex( sio.lock );
		sio.lock = NULL;
	}
#endif
	sio.initialized = false;
}

int StreamIO_Read( idFile *file, int offset, int length, void *dest, int priority ) {
	if ( !sio.initialized || !file || offset < 0 || length < 0 || ( length > 0 && !dest ) ) {
		return 0;
	}
	StreamIO_Lock();
	int slot = -1;
	for ( int i = 0; i < STREAMIO_MAX_REQUESTS; i++ ) {
		if ( sio.requests[i].status == STREAMIO_NONE ) {
			slot = i;
			break;
		}
	}
	int handle = 0;
	if ( slot >= 0 ) {
		streamIORequest_t &r = sio.requests[slot];
		r.generation++;
		r.order = sio.nextOrder++;
		r.priority = priority;
		r.file = file;
		r.offset = offset;
		r.length = length;
		r.dest = dest;
		r.status = STREAMIO_QUEUED;
		sio.pending++;
		handle = StreamIO_Handle( slot );
#if SIO_HAVE_THREADS
		if ( sio.thread ) {
			SioCondBroadcast( sio.wake );
		}
#endif
	}
	StreamIO_Unlock();
	return handle;
}

streamIOStatus_t StreamIO_Status( int handle ) {
	StreamIO_Lock();
	streamIORequest_t *r = StreamIO_Find( handle );
	streamIOStatus_t status = r ? r->status : STREAMIO_NONE;
#if SIO_HAVE_THREADS
	const bool threaded = sio.thread != NULL;
#else
	const bool threaded = false;
#endif
	StreamIO_Unlock();
	if ( r && status == STREAMIO_QUEUED && !threaded ) {
		// no I/O thread: the read happens when its result is asked for
		double msec = 0.0;
		const bool ok = StreamIO_DoRead( *r, msec );
		StreamIO_Finish( *r, ok, msec );
		status = r->status;
	}
	return status;
}

void StreamIO_Release( int handle ) {
	StreamIO_Lock();
	streamIORequest_t *r = StreamIO_Find( handle );
	if ( !r ) {
		StreamIO_Unlock();
		return;
	}
#if SIO_HAVE_THREADS
	// the destination memory may be freed right after this returns, so a read in progress must end first
	while ( r->status == STREAMIO_READING && sio.done ) {
		SioCondWait( sio.done, sio.lock );
	}
#endif
	if ( r->status == STREAMIO_QUEUED ) {
		sio.pending--;
	}
	idFile *file = r->file;
	r->file = NULL;
	r->dest = NULL;
	r->status = STREAMIO_NONE;
	StreamIO_Unlock();
	if ( file ) {
		fileSystem->CloseFile( file );
	}
}

int StreamIO_Pending( void ) {
	return sio.pending;
}

void StreamIO_GetStats( int &reads, double &megabytes, double &readMsec ) {
	StreamIO_Lock();
	reads = sio.reads;
	megabytes = sio.megabytes;
	readMsec = sio.readMsec;
	StreamIO_Unlock();
}
