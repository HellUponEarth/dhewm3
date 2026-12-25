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

// Code Modification - Crash Reports: Whole file is new. What the engine notes down for a crash report,
// see sys/crash_public.h. All of these are cheap, return at once where crash reports aren't supported or
// com_crashReport is 0, and may be called from any thread unless noted.

#ifndef __FRAMEWORK_CRASHREPORT_H__
#define __FRAMEWORK_CRASHREPORT_H__

#include "sys/crash_public.h"

void	CrashReport_Init( void );				// main thread, after the configs ran
void	CrashReport_Frame( void );				// main thread, once per frame
void	CrashReport_Heartbeat( void );			// main thread, during long work outside the frame loop
void	CrashReport_StopWatching( void );		// an error box is about to wait for the user
void	CrashReport_InitThread( const char *name );

void	CrashReport_Log( const char *text );
void	CrashReport_SkipLog( bool skip );		// main thread: its prints were logged before
void	CrashReport_File( const char *name );
void	CrashReport_Command( const char *text );
// what the main thread is busy with; the string must be a literal. Returns the previous one.
const char *	CrashReport_Phase( const char *phase );
void	CrashReport_Map( const char *name, bool loading );
void	CrashReport_View( const float origin[3], const float forward[3] );

// Names what this thread works on until the end of the block. The name must outlive the block; it is only read
// if the game crashes meanwhile.
unsigned long long	CrashReport_Note( crashNote_t note, unsigned long long name );
class idCrashNote {
public:
	idCrashNote( crashNote_t note, const char *name ) : kind( note ) { old = CrashReport_Note( note, (unsigned long long)(size_t)name ); }
	~idCrashNote() { CrashReport_Note( kind, old ); }
private:
	crashNote_t			kind;
	unsigned long long	old;
};

// writes the report and returns; the caller goes on to shut the engine down
void	CrashReport_Fatal( const char *message );

// renderer
void	CrashReport_GpuDevice( const char *name, const char *driver );
void	CrashReport_GpuState( float frameMs, float renderScale, int usedMB, int budgetMB, int width, int height, bool fullscreen );
void	CrashReport_GpuNote( const char *text );	// appended, what a lost device reported
bool	CrashReport_WantsShot( void );
// top row first, RGBA, at most CRASH_SHOT_WIDTH x CRASH_SHOT_HEIGHT
void	CrashReport_Shot( const unsigned char *rgba, int rowPitch, int width, int height );

// End of Code Modification - Crash Reports

#endif /* !__FRAMEWORK_CRASHREPORT_H__ */
