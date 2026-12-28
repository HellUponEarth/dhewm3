/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Streaming I/O: Whole file is new. See framework/StreamingIO.cpp.

#ifndef __FRAMEWORK_STREAMINGIO_H__
#define __FRAMEWORK_STREAMINGIO_H__

class idFile;

/*
===============================================================================

	Streaming I/O: ranged file reads on an I/O thread, for the streaming systems (texture mips now,
	geometry and acceleration structures later).

	The file system has no lock, so the main thread finds and opens the file and hands the idFile over;
	the I/O thread only seeks and reads it (every opened file, also one inside a .pk4, has its own handle).
	The main thread closes it again. Requests are taken by priority (higher first), then in order.

	Completion is polled, there are no callbacks: StreamIO_Status() of a finished read returns
	STREAMIO_DONE or STREAMIO_FAILED until StreamIO_Release() frees the request. The destination memory
	belongs to the caller and must stay valid until then (StreamIO_Release() of a read in progress waits
	for it). All functions are main thread only.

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
// data is damaged. data must stay valid until the request is released. length is for the statistics.
typedef bool		( *streamIOReader_t )( idFile *file, void *dest, void *data );
int					StreamIO_ReadWith( idFile *file, int length, void *dest, int priority, streamIOReader_t reader, void *data );
streamIOStatus_t	StreamIO_Status( int handle );
void				StreamIO_Release( int handle );	// cancels a queued read, waits for one in progress
int					StreamIO_Pending( void );		// queued and reading requests

// statistics since StreamIO_Init(): finished reads, their megabytes and the I/O thread's time reading
void				StreamIO_GetStats( int &reads, double &megabytes, double &readMsec );

#endif /* !__FRAMEWORK_STREAMINGIO_H__ */

// End of Code Modification - Streaming I/O
