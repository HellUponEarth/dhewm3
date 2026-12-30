/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/StreamingIO.cpp.

#ifndef __FRAMEWORK_STREAMINGIO_H__
#define __FRAMEWORK_STREAMINGIO_H__

class idFile;

/*
===============================================================================

	Streaming I/O: file reads on I/O threads, for texture streaming in play and for everything a level load reads.

	A request reads an opened file, or runs a function that opens its files itself: any thread may open and read
	files (every opened file, also one inside a .pk4, has its own handle), but only the main thread writes them.
	Requests are taken by priority (higher first), then in order. One thread works in play, fs_readThreads of them
	between StreamIO_BeginLevelLoad() and StreamIO_EndLevelLoad().

	Completion is polled, there are no callbacks: StreamIO_Status() of a finished read returns
	STREAMIO_DONE or STREAMIO_FAILED until StreamIO_Release() frees the request. The destination memory
	belongs to the caller and must stay valid until then (StreamIO_Release() of a read in progress waits
	for it). All functions are main thread only, unless they say otherwise.

===============================================================================
*/

typedef enum {
	STREAMIO_NONE,			// unknown or released handle
	STREAMIO_QUEUED,
	STREAMIO_READING,
	STREAMIO_DONE,
	STREAMIO_FAILED
} streamIOStatus_t;

const int STREAMIO_MAX_REQUESTS = 512;	// fixed capacity, a full queue refuses new reads

void				StreamIO_Init( void );
void				StreamIO_Shutdown( void );		// waits for the read in progress, closes all files

// file: opened by the caller, owned by the streaming system until the request is released (it is closed
// then). Returns a handle > 0, or 0 when the queue is full (the file is still the caller's then).
int					StreamIO_Read( idFile *file, int offset, int length, void *dest, int priority );
// The same for data that has to be unpacked: reader does all the reading, on the I/O thread. It returns false when the
// data is damaged. data must stay valid until the request is released. length is for the statistics. file may be NULL: the
// reader then opens what it needs. No reader may touch the renderer or the game, or raise an error.
typedef bool		( *streamIOReader_t )( idFile *file, void *dest, void *data );
int					StreamIO_ReadWith( idFile *file, int length, void *dest, int priority, streamIOReader_t reader, void *data );
streamIOStatus_t	StreamIO_Status( int handle );
streamIOStatus_t	StreamIO_Wait( int handle );	// until it is done or failed; reads it right here if no thread has begun yet
void				StreamIO_Release( int handle );	// cancels a queued read, waits for one in progress

// A level load may read with all threads. mapName without extension: its own files, models and animations are read ahead.
void				StreamIO_BeginLevelLoad( const char *mapName );
void				StreamIO_EndLevelLoad( void );
void				StreamIO_StopReadingAhead( void );
bool				StreamIO_ReadsInParallel( void );	// false: every file is read when it is needed, one after the other
// Has the operating system get a file from the drive before somebody opens it. Nothing is kept here, so whoever opens it
// finds the same file in the same place as always, only without the wait. second is read if first doesn't exist.
void				StreamIO_ReadAhead( const char *first, const char *second = NULL );
bool				StreamIO_IsReadingAhead( void );	// any thread: is this read for ReadAhead
// While the search path changes no thread may look for files: waits for the reads in progress and keeps the queued ones.
void				StreamIO_Hold( bool hold );

// statistics since StreamIO_Init(): finished reads, their megabytes and the I/O thread's time reading
void				StreamIO_GetStats( int &reads, double &megabytes, double &readMsec );

#endif /* !__FRAMEWORK_STREAMINGIO_H__ */

