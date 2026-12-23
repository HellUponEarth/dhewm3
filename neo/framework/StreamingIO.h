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
streamIOStatus_t	StreamIO_Status( int handle );
void				StreamIO_Release( int handle );	// cancels a queued read, waits for one in progress
int					StreamIO_Pending( void );		// queued and reading requests

// statistics since StreamIO_Init(): finished reads, their megabytes and the I/O thread's time reading
void				StreamIO_GetStats( int &reads, double &megabytes, double &readMsec );

#endif /* !__FRAMEWORK_STREAMINGIO_H__ */

// End of Code Modification - Streaming I/O
