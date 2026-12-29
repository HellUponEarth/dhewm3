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
// One I/O thread serves every streaming system. A single thread is enough: the reads are large and
// sequential (a texture's mip levels are contiguous in its cache file), so one queue keeps the disk
// busy, and the work after a read (uploads) happens on the main thread anyway. The requests live in a
// fixed table (no allocation per read); the thread takes the highest priority queued request.
// Without threads (dedicated server, old SDL) StreamIO_Status() reads a queued request on the spot.

#include "sys/sdl_threads.h"

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "framework/CrashReport.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/StreamingIO.h"

#if !defined( ID_DEDICATED ) && ID_SDL_THREADS
	#define SIO_HAVE_THREADS 1
#else
	#define SIO_HAVE_THREADS 0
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
	streamIOReader_t	reader;			// NULL = the plain bytes at offset
	void *				readerData;
} streamIORequest_t;

static struct {
	bool				initialized;
#if SIO_HAVE_THREADS
	SDL_Thread *		thread;
	sdlMutex_t *		lock;
	sdlCond_t *			wake;			// the I/O thread waits for queued requests or quit
	sdlCond_t *			done;			// the main thread waits for a read in progress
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

/*
====================
StreamIO_Lock
====================
*/
static void StreamIO_Lock( void ) {
#if SIO_HAVE_THREADS
	if ( sio.lock ) {
		SDL_LockMutex( sio.lock );
	}
#endif
}

/*
====================
StreamIO_Unlock
====================
*/
static void StreamIO_Unlock( void ) {
#if SIO_HAVE_THREADS
	if ( sio.lock ) {
		SDL_UnlockMutex( sio.lock );
	}
#endif
}

/*
====================
StreamIO_Handle
====================
*/
static int StreamIO_Handle( int slot ) {
	return ( ( sio.requests[slot].generation & 0xfffff ) << 10 ) | ( slot + 1 );
}

/*
====================
StreamIO_Find
====================
*/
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

/*
====================
StreamIO_DoRead

	any thread, without the lock: only the thread that set STREAMIO_READING touches the request
====================
*/
static bool StreamIO_DoRead( const streamIORequest_t &r, double &msec ) {
	const double start = Sys_MillisecondsPrecise();
	bool ok = r.file && r.offset >= 0 && r.length >= 0;
	if ( ok && r.reader ) {
		ok = r.reader( r.file, r.dest, r.readerData );
	} else {
		if ( ok && r.file->Tell() != r.offset ) {
			ok = r.file->Seek( r.offset, FS_SEEK_SET ) == 0;
		}
		if ( ok && r.length > 0 ) {
			ok = r.file->Read( r.dest, r.length ) == r.length;
		}
	}
	msec = Sys_MillisecondsPrecise() - start;
	return ok;
}

/*
====================
StreamIO_TakeQueued
====================
*/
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

/*
====================
StreamIO_Finish
====================
*/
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
/*
====================
StreamIO_Thread
====================
*/
static int SDLCALL StreamIO_Thread( void * ) {
	CrashReport_InitThread( "file streaming" );
	SDL_LockMutex( sio.lock );
	while ( 1 ) {
		int slot = -1;
		while ( !sio.quit && ( slot = StreamIO_TakeQueued() ) < 0 ) {
			SDL_COND_WAIT( sio.wake, sio.lock );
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
		SDL_COND_BROADCAST( sio.done );
	}
	SDL_UnlockMutex( sio.lock );
	return 0;
}
#endif

/*
====================
StreamIO_Init
====================
*/
void StreamIO_Init( void ) {
	if ( sio.initialized ) {
		return;
	}
	memset( &sio, 0, sizeof( sio ) );
#if SIO_HAVE_THREADS
	sio.lock = SDL_CreateMutex();
	sio.wake = SDL_COND_CREATE();
	sio.done = SDL_COND_CREATE();
	if ( sio.lock && sio.wake && sio.done ) {
		// reads need little stack; SDL's default (or the platform's) is plenty
		sio.thread = SDL_CreateThread( StreamIO_Thread, "streamIO", NULL );
	}
	if ( !sio.thread ) {
		common->Warning( "StreamIO: couldn't start the I/O thread, streaming reads run on the main thread" );
		if ( sio.wake ) {
			SDL_COND_DESTROY( sio.wake );
		}
		if ( sio.done ) {
			SDL_COND_DESTROY( sio.done );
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

/*
====================
StreamIO_Shutdown
====================
*/
void StreamIO_Shutdown( void ) {
	if ( !sio.initialized ) {
		return;
	}
#if SIO_HAVE_THREADS
	if ( sio.thread ) {
		SDL_LockMutex( sio.lock );
		sio.quit = true;
		SDL_COND_BROADCAST( sio.wake );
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
		SDL_COND_DESTROY( sio.wake );
		SDL_COND_DESTROY( sio.done );
		SDL_DestroyMutex( sio.lock );
		sio.lock = NULL;
	}
#endif
	sio.initialized = false;
}

/*
====================
StreamIO_Queue
====================
*/
static int StreamIO_Queue( idFile *file, int offset, int length, void *dest, int priority, streamIOReader_t reader, void *readerData ) {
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
		r.reader = reader;
		r.readerData = readerData;
		r.status = STREAMIO_QUEUED;
		sio.pending++;
		handle = StreamIO_Handle( slot );
#if SIO_HAVE_THREADS
		if ( sio.thread ) {
			SDL_COND_BROADCAST( sio.wake );
		}
#endif
	}
	StreamIO_Unlock();
	return handle;
}

/*
====================
StreamIO_Read
====================
*/
int StreamIO_Read( idFile *file, int offset, int length, void *dest, int priority ) {
	return StreamIO_Queue( file, offset, length, dest, priority, NULL, NULL );
}

/*
====================
StreamIO_ReadWith
====================
*/
int StreamIO_ReadWith( idFile *file, int length, void *dest, int priority, streamIOReader_t reader, void *data ) {
	return StreamIO_Queue( file, 0, length, dest, priority, reader, data );
}

/*
====================
StreamIO_Status
====================
*/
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

/*
====================
StreamIO_Release
====================
*/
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
		SDL_COND_WAIT( sio.done, sio.lock );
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

/*
====================
StreamIO_GetStats
====================
*/
void StreamIO_GetStats( int &reads, double &megabytes, double &readMsec ) {
	StreamIO_Lock();
	reads = sio.reads;
	megabytes = sio.megabytes;
	readMsec = sio.readMsec;
	StreamIO_Unlock();
}
