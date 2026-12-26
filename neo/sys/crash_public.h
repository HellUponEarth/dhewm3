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

// Code Modification - Crash Reports: Whole file is new. The memory the game shares with its crash watcher.
//
// A crash report can't be written by the process that crashed: its heap, its stack or the GPU driver may be
// what broke, and some ends (stack corruption, heap corruption, a kill from outside) never run any code of the
// game at all. So the game starts a second, idle copy of its executable (sys/win32/win_crash.cpp) that waits for
// the game to end or to ask for a report, and that takes the hardware readings meanwhile. The game only leaves
// notes in this structure: the last log lines, small copies of the last pictures, the map, the view, and so on.
// Everything here must stay plain data without pointers that the watcher would follow.
//
// The reports stay on this computer, nothing is ever sent anywhere.

#ifndef __CRASH_PUBLIC_H__
#define __CRASH_PUBLIC_H__

const int CRASH_LOG_SIZE		= 256 * 1024;	// power of two
const int CRASH_SHOT_WIDTH		= 960;
const int CRASH_SHOT_HEIGHT		= 540;
const int CRASH_NUM_SHOTS		= 3;
const int CRASH_NUM_THREADS		= 48;
const int CRASH_NUM_RECENT		= 12;			// files and commands, each
const int CRASH_NUM_HITCHES		= 24;
const int CRASH_NUM_FRAMES		= 256;			// power of two

typedef enum {
	CRASH_KIND_NONE,
	CRASH_KIND_EXCEPTION,		// access violation, uncaught C++ exception, abort(), ...
	CRASH_KIND_FATAL,			// common->FatalError(), includes a lost GPU device
	CRASH_KIND_FREEZE,			// no frame for a long time
	CRASH_KIND_VANISHED,		// the process ended without a word
	CRASH_KIND_MANUAL			// the crashReport console command
} crashKind_t;

// what a thread works on right now
typedef enum {
	CRASH_NOTE_GUI,
	CRASH_NOTE_MODEL,
	CRASH_NOTE_MATERIAL,
	CRASH_NUM_NOTES
} crashNote_t;

typedef struct {
	volatile unsigned int	id;
	char					name[28];
	// addresses of names in the game's memory: setting one is a single store, so it can be done per surface.
	// The watcher reads the names out of the crashed process
	volatile unsigned long long	notes[CRASH_NUM_NOTES];
} crashThread_t;

const int CRASH_NUM_OTHERS		= 4;

typedef struct {
	volatile int			sequence;		// odd while the game writes the picture
	unsigned int			time;
	int						width, height;
	unsigned char			rgba[CRASH_SHOT_WIDTH * CRASH_SHOT_HEIGHT * 4];
} crashShot_t;

typedef struct {
	unsigned int			time;
	int						msec;
	char					phase[64];
} crashHitch_t;

typedef struct crashShared_s {
	// settings, from the com_crashReport* cvars
	volatile int			enabled;
	volatile int			dialog;
	volatile int			keep;
	volatile int			freezeSeconds;

	// all times are Sys_CrashTime(), which both processes read alike
	unsigned int			startTime;
	volatile unsigned int	heartbeat;		// 0 = not watched (yet, or an error box is open)
	volatile int			loading;		// a level load, frames take long
	volatile int			cleanExit;		// Sys_Quit() was reached

	// the report that is asked for; written by the game before it signals the watcher
	volatile int			kind;
	unsigned int			threadId;
	unsigned long long		exceptionPointers;	// EXCEPTION_POINTERS in the game's memory
	// threads that crashed while the first one had its report written; two threads that meet in the same data
	// often crash together
	volatile int			otherCount;
	unsigned int			otherThreads[CRASH_NUM_OTHERS];
	unsigned long long		otherPointers[CRASH_NUM_OTHERS];
	char					message[2048];
	char					reportDir[1024];	// UTF-8, answer of the watcher

	// what the game was doing
	char					version[256];
	char					configPath[1024];
	char					map[128];
	char					phase[64];
	float					viewOrigin[3];
	float					viewForward[3];
	int						inGame;
	int						vidWidth, vidHeight, fullscreen;
	char					notes[2048];		// active mod, important switches

	volatile int			fileCount;
	char					files[CRASH_NUM_RECENT][128];
	volatile int			commandCount;
	char					commands[CRASH_NUM_RECENT][128];

	volatile int			frameCount;
	unsigned short			frameMs10[CRASH_NUM_FRAMES];	// tenths of a millisecond
	volatile int			hitchCount;
	crashHitch_t			hitches[CRASH_NUM_HITCHES];

	// the graphics card as the renderer sees it
	char					gpuName[256];
	char					gpuDriver[64];
	char					gpuNotes[2048];		// what a lost device reported
	float					gpuFrameMs;
	float					renderScale;
	int						gpuMemoryUsedMB;	// by the game
	int						gpuMemoryBudgetMB;	// what Windows lets the game use right now
	// written by the watcher every 2 seconds, so the log can say why the game waits for the graphics card longer
	// than its own drawing takes. The last byte is never written, so a half written text still ends
	char					otherGpuUse[256];

	crashThread_t			threads[CRASH_NUM_THREADS];
	volatile int			logPos;				// bytes ever written, the ring holds the last ones
	char					log[CRASH_LOG_SIZE];
	volatile int			shotCount;
	crashShot_t				shots[CRASH_NUM_SHOTS];
} crashShared_t;

// starts the watcher; the notes below work without it too, so a failure only costs the reports
void				Sys_CrashInit( void );
// NULL where crash reports aren't supported
crashShared_t *		Sys_CrashShared( void );
unsigned int		Sys_CrashTime( void );
// each thread calls it once: names it in reports and keeps stack for the handler after a stack overflow.
// Returns the thread's slot, NULL if there is none
crashThread_t *		Sys_CrashInitThread( const char *name );
// has the watcher write a report of the running game and waits for it; only the first fatal one counts
void				Sys_CrashReport( crashKind_t kind, const char *message );

// End of Code Modification - Crash Reports

#endif /* !__CRASH_PUBLIC_H__ */
