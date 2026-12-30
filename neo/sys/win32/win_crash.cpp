/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Catches crashes and writes the reports, see
// sys/crash_public.h for the design.
//
// First half: runs in the game, starts the watcher and turns every way to crash into a request to it.
// Second half: the watcher, a second process of the same executable ("--crash-watcher"). It never touches the
// engine, so the C++ library and the wide character Windows functions are fine there.
//
// dbghelp, pdh, wevtapi and nvml (the NVIDIA driver's own status library) are loaded by the watcher when needed,
// the game itself gets no new dependency.

// the engine builds for Windows XP's API level; the handle list and the memory counters are newer
#undef WINVER
#undef _WIN32_WINNT
#define WINVER			0x0601
#define _WIN32_WINNT	0x0601
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <dbghelp.h>
#include <pdh.h>
#include <shellapi.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <algorithm>
#include <exception>
#include <map>
#include <string>
#include <vector>

#include "sys/crash_public.h"
#include "sys/win32/win_crash.h"

#define WATCHER_ARGUMENT	L"--crash-watcher"

/*
================================================================================================

	The game's side

================================================================================================
*/

static crashShared_t *	shared = NULL;
static HANDLE			requestEvent = NULL;
static HANDLE			doneEvent = NULL;
static HANDLE			watcherProcess = NULL;
static volatile LONG	crashEntered = 0;		// 1 = the final report of this process is being or was written

/*
====================
Sys_CrashTime
====================
*/
unsigned int Sys_CrashTime( void ) {
	return GetTickCount();
}

/*
====================
Sys_CrashShared
====================
*/
crashShared_t *Sys_CrashShared( void ) {
	return shared;
}

/*
====================
Sys_CrashInitThread
====================
*/
crashThread_t *Sys_CrashInitThread( const char *name ) {
	// a stack overflow leaves the handler only what was reserved for it
	ULONG guarantee = 32 * 1024;
	SetThreadStackGuarantee( &guarantee );

	if ( !shared ) {
		return NULL;
	}
	const DWORD id = GetCurrentThreadId();
	for ( int i = 0; i < CRASH_NUM_THREADS; i++ ) {
		volatile LONG *slot = (volatile LONG *)&shared->threads[i].id;
		if ( *slot == (LONG)id || InterlockedCompareExchange( slot, (LONG)id, 0 ) == 0 ) {
			lstrcpynA( shared->threads[i].name, name, sizeof( shared->threads[i].name ) );
			return &shared->threads[i];
		}
	}
	return NULL;
}

/*
====================
Crash_Request

	Runs in crashed threads: no heap, no C library locks, little stack
====================
*/
static void Crash_Request( crashKind_t kind, EXCEPTION_POINTERS *pointers, const char *message ) {
	if ( !shared || !shared->enabled || !requestEvent ) {
		return;
	}
	shared->kind = kind;
	shared->threadId = GetCurrentThreadId();
	shared->exceptionPointers = (unsigned long long)(ULONG_PTR)pointers;
	lstrcpynA( shared->message, message ? message : "", sizeof( shared->message ) );
	shared->reportDir[0] = '\0';
	MemoryBarrier();
	ResetEvent( doneEvent );
	SetEvent( requestEvent );
	HANDLE waits[2] = { doneEvent, watcherProcess };
	WaitForMultipleObjects( 2, waits, FALSE, 60 * 1000 );
}

/*
====================
Crash_FinalRequest
====================
*/
static void Crash_FinalRequest( crashKind_t kind, EXCEPTION_POINTERS *pointers, const char *message ) {
	static volatile DWORD crashThread = 0;
	if ( InterlockedCompareExchange( &crashEntered, 1, 0 ) != 0 ) {
		// another thread crashed first, let its report finish before this one ends the process
		if ( shared && shared->enabled && crashThread != GetCurrentThreadId() ) {
			const LONG n = InterlockedExchangeAdd( (volatile LONG *)&shared->otherCount, 1 );
			if ( pointers && n < CRASH_NUM_OTHERS ) {
				shared->otherPointers[n] = (unsigned long long)(ULONG_PTR)pointers;
				shared->otherThreads[n] = GetCurrentThreadId();
			}
			for ( int i = 0; i < 600 && !shared->reportDir[0]; i++ ) {
				Sleep( 100 );
			}
		}
		return;
	}
	crashThread = GetCurrentThreadId();
	Crash_Request( kind, pointers, message );
}

// The names below are how MSVC describes a thrown C++ object; offsets are relative to the module that threw it
// (absolute on 32 bit). Without this an uncaught exception is only the number 0xE06D7363.
typedef struct { unsigned int attributes; int unwind, forward, types; }				msvcThrowInfo_t;
typedef struct { unsigned int properties; int type; int mdisp, pdisp, vdisp; int size, copy; } msvcCatchable_t;
typedef struct { void *vftable; void *spare; char name[1]; }							msvcType_t;

/*
====================
Crash_DescribeCppException
====================
*/
static void Crash_DescribeCppException( const EXCEPTION_RECORD *record, char *out, int size ) {
	lstrcpynA( out, "C++ exception nobody caught", size );
	if ( record->NumberParameters < 3 || !record->ExceptionInformation[1] || !record->ExceptionInformation[2] ) {
		return;
	}
	const ULONG_PTR base = record->NumberParameters >= 4 ? record->ExceptionInformation[3] : 0;
	const msvcThrowInfo_t *info = (const msvcThrowInfo_t *)record->ExceptionInformation[2];
	if ( !info->types ) {
		return;
	}
	const int *types = (const int *)( base + (unsigned int)info->types );
	const char *what = NULL;
	char first[256] = "";
	for ( int i = 0; i < types[0] && i < 16; i++ ) {
		const msvcCatchable_t *c = (const msvcCatchable_t *)( base + (unsigned int)types[1 + i] );
		const msvcType_t *type = (const msvcType_t *)( base + (unsigned int)c->type );
		if ( i == 0 ) {
			lstrcpynA( first, type->name, sizeof( first ) );
		}
		const char *object = (const char *)record->ExceptionInformation[1];
		if ( c->pdisp == -1 && !lstrcmpA( type->name, ".?AVexception@std@@" ) ) {
			what = ( (const std::exception *)( object + c->mdisp ) )->what();
		} else if ( c->pdisp == -1 && !lstrcmpA( type->name, ".?AVidException@@" ) ) {
			what = object + c->mdisp;		// idException is just its text
		}
	}
	lstrcpynA( out, "C++ exception nobody caught: ", size );
	int len = lstrlenA( out );
	lstrcpynA( out + len, first, size - len );
	if ( what ) {
		len = lstrlenA( out );
		lstrcpynA( out + len, " ", size - len );
		len = lstrlenA( out );
		lstrcpynA( out + len, what, size - len );
	}
}

/*
====================
Crash_ExceptionFilter
====================
*/
static LONG WINAPI Crash_ExceptionFilter( EXCEPTION_POINTERS *pointers ) {
	// not on the stack, it may be nearly used up
	static char message[1024];
	message[0] = '\0';
	if ( pointers->ExceptionRecord->ExceptionCode == 0xE06D7363 && !crashEntered ) {
		Crash_DescribeCppException( pointers->ExceptionRecord, message, sizeof( message ) );
	}
	Crash_FinalRequest( CRASH_KIND_EXCEPTION, pointers, message );
	if ( pointers->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW ) {
		TerminateProcess( GetCurrentProcess(), EXCEPTION_STACK_OVERFLOW );	// no stack is left for anything else
	}
	return EXCEPTION_CONTINUE_SEARCH;		// Windows' own error reporting works as before
}

/*
====================
Crash_VectoredHandler
====================
*/
static LONG WINAPI Crash_VectoredHandler( EXCEPTION_POINTERS *pointers ) {
	// a damaged heap ends the process without asking the filter above
	if ( pointers->ExceptionRecord->ExceptionCode == 0xC0000374 ) {
		Crash_FinalRequest( CRASH_KIND_EXCEPTION, pointers, "Windows found the heap damaged" );
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

/*
====================
Crash_RequestHere

	For the reports that no exception started: the caller's registers, so that the dump and the stack start there
====================
*/
static void Crash_RequestHere( crashKind_t kind, DWORD code, const char *message ) {
	static CONTEXT			context;
	static EXCEPTION_RECORD	record;
	static EXCEPTION_POINTERS pointers = { &record, &context };
	memset( &record, 0, sizeof( record ) );
	RtlCaptureContext( &context );
	record.ExceptionCode = code;
#if defined( _M_X64 ) || defined( __x86_64__ )
	record.ExceptionAddress = (void *)context.Rip;
#elif defined( _M_IX86 ) || defined( __i386__ )
	record.ExceptionAddress = (void *)context.Eip;
#endif
	if ( kind == CRASH_KIND_MANUAL ) {
		Crash_Request( kind, &pointers, message );
	} else {
		Crash_FinalRequest( kind, &pointers, message );
	}
}

/*
====================
Sys_CrashReport
====================
*/
void Sys_CrashReport( crashKind_t kind, const char *message ) {
	if ( kind == CRASH_KIND_MANUAL && crashEntered ) {
		return;
	}
	Crash_RequestHere( kind, 0, message );
}

/*
====================
Crash_Abort
====================
*/
static void __cdecl Crash_Abort( int ) {
	Crash_RequestHere( CRASH_KIND_EXCEPTION, 0xE0000001, "abort() was called" );
}

#ifdef _MSC_VER
/*
====================
Crash_PureCall
====================
*/
static void __cdecl Crash_PureCall( void ) {
	Crash_RequestHere( CRASH_KIND_EXCEPTION, 0xE0000002, "a pure virtual function was called (an object that is already destroyed)" );
	TerminateProcess( GetCurrentProcess(), 3 );
}

/*
====================
Crash_InvalidParameter
====================
*/
static void __cdecl Crash_InvalidParameter( const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t ) {
	Crash_RequestHere( CRASH_KIND_EXCEPTION, 0xC0000417, "the C library was called with an invalid parameter" );
	TerminateProcess( GetCurrentProcess(), 0xC0000417 );	// what happens without this handler
}
#endif

/*
====================
Sys_CrashCleanExit
====================
*/
void Sys_CrashCleanExit( void ) {
	if ( shared ) {
		shared->heartbeat = 0;
		shared->cleanExit = 1;
	}
}

/*
====================
Sys_CrashInit
====================
*/
void Sys_CrashInit( void ) {
	SECURITY_ATTRIBUTES inherit = { sizeof( inherit ), NULL, TRUE };
	HANDLE mapping = CreateFileMappingW( INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof( crashShared_t ), NULL );
	if ( !mapping ) {
		return;
	}
	crashShared_t *view = (crashShared_t *)MapViewOfFile( mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof( crashShared_t ) );
	HANDLE self = NULL;
	requestEvent = CreateEventW( &inherit, FALSE, FALSE, NULL );
	doneEvent = CreateEventW( &inherit, FALSE, FALSE, NULL );
	DuplicateHandle( GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, PROCESS_ALL_ACCESS, TRUE, 0 );
	if ( !view || !requestEvent || !doneEvent || !self ) {
		return;
	}
	view->enabled = 1;
	view->dialog = 1;
	view->keep = 10;
	view->startTime = Sys_CrashTime();
	lstrcpynA( view->phase, "starting", sizeof( view->phase ) );

	wchar_t exe[MAX_PATH], command[MAX_PATH + 200];
	GetModuleFileNameW( NULL, exe, MAX_PATH );
	exe[MAX_PATH - 1] = 0;
	_snwprintf( command, MAX_PATH + 199, L"\"%ls\" " WATCHER_ARGUMENT L" %llu %llu %llu %llu %lu", exe,
		(unsigned long long)(ULONG_PTR)mapping, (unsigned long long)(ULONG_PTR)requestEvent,
		(unsigned long long)(ULONG_PTR)doneEvent, (unsigned long long)(ULONG_PTR)self, GetCurrentProcessId() );
	command[MAX_PATH + 199] = 0;

	// only these handles: the watcher outlives the game for a moment and must not keep the game's files open
	HANDLE handles[4] = { mapping, requestEvent, doneEvent, self };
	SIZE_T size = 0;
	InitializeProcThreadAttributeList( NULL, 1, 0, &size );
	LPPROC_THREAD_ATTRIBUTE_LIST list = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, size );
	STARTUPINFOEXW startup;
	PROCESS_INFORMATION process;
	memset( &startup, 0, sizeof( startup ) );
	memset( &process, 0, sizeof( process ) );
	startup.StartupInfo.cb = sizeof( startup );
	startup.lpAttributeList = list;
	BOOL ok = list != NULL && InitializeProcThreadAttributeList( list, 1, 0, &size )
		&& UpdateProcThreadAttribute( list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof( handles ), NULL, NULL );
	if ( ok ) {
		const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
		// a launcher may end everything it started together with the game, so leave its job if it allows that
		ok = CreateProcessW( exe, command, NULL, NULL, TRUE, flags | CREATE_BREAKAWAY_FROM_JOB, NULL, NULL, &startup.StartupInfo, &process )
			|| CreateProcessW( exe, command, NULL, NULL, TRUE, flags, NULL, NULL, &startup.StartupInfo, &process );
		DeleteProcThreadAttributeList( list );
	}
	if ( list ) {
		HeapFree( GetProcessHeap(), 0, list );
	}
	CloseHandle( self );
	CloseHandle( mapping );		// the view stays
	if ( !ok ) {
		UnmapViewOfFile( view );
		return;
	}
	CloseHandle( process.hThread );
	watcherProcess = process.hProcess;
	shared = view;

	Sys_CrashInitThread( "main" );
	SetUnhandledExceptionFilter( Crash_ExceptionFilter );
	AddVectoredExceptionHandler( 0, Crash_VectoredHandler );
	signal( SIGABRT, Crash_Abort );
#ifdef _MSC_VER
	_set_abort_behavior( 0, _WRITE_ABORT_MSG );		// a message box would hide behind the game
	_set_purecall_handler( Crash_PureCall );
	_set_invalid_parameter_handler( Crash_InvalidParameter );
#endif
}

/*
================================================================================================

	The watcher: small helpers

================================================================================================
*/

extern "C" int stbi_write_png_to_func( void (*func)( void *context, void *data, int size ), void *context, int w, int h, int comp, const void *data, int stride );

/*
====================
Utf8
====================
*/
static std::string Utf8( const wchar_t *text ) {
	const int len = WideCharToMultiByte( CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL );
	std::string out( len > 0 ? len : 1, '\0' );
	if ( len > 0 ) {
		WideCharToMultiByte( CP_UTF8, 0, text, -1, &out[0], len, NULL, NULL );
	}
	out.resize( strlen( out.c_str() ) );
	return out;
}

/*
====================
Wide
====================
*/
static std::wstring Wide( const char *text, UINT codepage = CP_UTF8 ) {
	const int len = MultiByteToWideChar( codepage, 0, text, -1, NULL, 0 );
	std::wstring out( len > 0 ? len : 1, L'\0' );
	if ( len > 0 ) {
		MultiByteToWideChar( codepage, 0, text, -1, &out[0], len );
	}
	out.resize( wcslen( out.c_str() ) );
	return out;
}

/*
====================
Format
====================
*/
static std::string Format( const char *fmt, ... ) {
	char text[4096];
	va_list args;
	va_start( args, fmt );
	vsnprintf( text, sizeof( text ) - 1, fmt, args );
	va_end( args );
	text[sizeof( text ) - 1] = '\0';
	return text;
}

/*
====================
Shared

	A string of the shared memory, which a crash may have left without its end
====================
*/
static std::string Shared( const char *text, size_t size ) {
	size_t len = 0;
	while ( len < size && text[len] ) {
		len++;
	}
	return std::string( text, len );
}
#define SHARED( field )		Shared( field, sizeof( field ) )

/*
====================
Lower
====================
*/
static std::string Lower( std::string s ) {
	for ( size_t i = 0; i < s.size(); i++ ) {
		s[i] = (char)tolower( (unsigned char)s[i] );
	}
	return s;
}

/*
====================
WriteWholeFile
====================
*/
static bool WriteWholeFile( const std::wstring &path, const void *data, size_t size ) {
	HANDLE file = CreateFileW( path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
	if ( file == INVALID_HANDLE_VALUE ) {
		return false;
	}
	DWORD written = 0;
	const BOOL ok = WriteFile( file, data, (DWORD)size, &written, NULL );
	CloseHandle( file );
	return ok && written == size;
}

/*
====================
ReadWholeFile
====================
*/
static std::string ReadWholeFile( const std::wstring &path, DWORD limit ) {
	std::string data;
	HANDLE file = CreateFileW( path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL );
	if ( file != INVALID_HANDLE_VALUE ) {
		const DWORD size = std::min( GetFileSize( file, NULL ), limit );
		data.resize( size );
		DWORD got = 0;
		if ( size == 0 || !ReadFile( file, &data[0], size, &got, NULL ) ) {
			got = 0;
		}
		data.resize( got );
		CloseHandle( file );
	}
	return data;
}

template< class T > static bool Load( HMODULE module, T &function, const char *name ) {
	function = module ? (T)(void *)GetProcAddress( module, name ) : NULL;
	return function != NULL;
}

/*
====================
LoadSystemLibrary
====================
*/
static HMODULE LoadSystemLibrary( const wchar_t *name ) {
	wchar_t path[MAX_PATH + 64];
	const UINT len = GetSystemDirectoryW( path, MAX_PATH );
	if ( len == 0 || len >= MAX_PATH ) {
		return NULL;
	}
	path[len] = L'\\';
	lstrcpynW( path + len + 1, name, 60 );
	return LoadLibraryW( path );
}

/*
================================================================================================

	The watcher: hardware and background apps

================================================================================================
*/

// one line of NtQuerySystemInformation( SystemProcessInformation ): every process in a single call, also the ones
// that can't be opened. The part of the layout used here hasn't changed since Windows Vista.
typedef struct {
	ULONG			nextOffset;
	ULONG			numThreads;
	LARGE_INTEGER	privateWorkingSet;
	ULONG			hardFaults;
	ULONG			threadsHigh;
	ULONGLONG		cycles;
	LARGE_INTEGER	createTime, userTime, kernelTime;
	USHORT			nameLength, nameMax;
	PWSTR			name;
	LONG			basePriority;
	HANDLE			pid;
	HANDLE			parent;
	ULONG			numHandles;
	ULONG			sessionId;
	ULONG_PTR		uniqueKey;
	SIZE_T			peakVirtual, virtualSize;
	ULONG			pageFaults;
	SIZE_T			peakWorkingSet, workingSet;
	SIZE_T			quota[4];
	SIZE_T			pagefile, peakPagefile, privateBytes;
	LARGE_INTEGER	readOps, writeOps, otherOps, readBytes, writeBytes, otherBytes;
} ntProcess_t;

typedef struct {
	double		cpu;			// percent of the whole processor, like the Task Manager
	double		gpu;			// percent of the graphics card
	double		memoryMB;
	double		gpuMemoryMB;
	double		diskMBs;
	int			count;			// processes of that name
} appUse_t;
typedef std::map< std::string, appUse_t > apps_t;

typedef struct sample_s {
	unsigned int	time;
	double			cpu, gameCpu, cpuClock;	// percent, clock relative to the nominal one, -1 = unknown
	double			freeMB, commitMB, commitLimitMB, gameMB;
	double			disk;
	double			gpu, gameGpu;			// percent, -1 = unknown
	int				temperature, watts, wattsLimit, clock, memoryClock, fan;
	double			gpuUsedMB, gpuTotalMB;
	unsigned long long throttle;
	int				gameGpuMB, gameGpuBudgetMB;
	apps_t			apps;
} sample_t;

typedef struct {
	unsigned long long	total, free, used;
} nvmlMemory_t;
typedef struct {
	unsigned int		gpu, memory;
} nvmlUtilization_t;

static struct {
	std::string	driver, name;
	void *		device;
	bool		tried;
	int (*GetTemperature)( void *, int, unsigned int * );
	int (*GetPower)( void *, unsigned int * );
	int (*GetPowerLimit)( void *, unsigned int * );
	int (*GetClock)( void *, int, unsigned int * );
	int (*GetFan)( void *, unsigned int * );
	int (*GetUtilization)( void *, nvmlUtilization_t * );
	int (*GetMemory)( void *, nvmlMemory_t * );
	int (*GetThrottle)( void *, unsigned long long * );
} nv;

static struct {
	bool			tried;
	PDH_HQUERY		query;
	PDH_HCOUNTER	gpuUse, gpuMemory, disk, clock;
	PDH_STATUS (WINAPI *Collect)( PDH_HQUERY );
	PDH_STATUS (WINAPI *GetValue)( PDH_HCOUNTER, DWORD, LPDWORD, PPDH_FMT_COUNTERVALUE );
	PDH_STATUS (WINAPI *GetArray)( PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PPDH_FMT_COUNTERVALUE_ITEM_W );
} perf;

static crashShared_t *			game = NULL;		// the shared memory, seen from the watcher
static HANDLE					gameProcess = NULL;
static DWORD					gamePid = 0;
static std::vector< sample_t >	samples;			// oldest first
static const size_t				MAX_SAMPLES = 90;

/*
====================
Nv_Init
====================
*/
static void Nv_Init( const std::string &wanted ) {
	nv.tried = true;
	HMODULE dll = LoadSystemLibrary( L"nvml.dll" );
	int (*Init)( void );
	int (*GetCount)( unsigned int * );
	int (*GetHandle)( unsigned int, void ** );
	int (*GetName)( void *, char *, unsigned int );
	int (*GetDriver)( char *, unsigned int );
	if ( !Load( dll, Init, "nvmlInit_v2" ) || !Load( dll, GetCount, "nvmlDeviceGetCount_v2" ) || !Load( dll, GetHandle, "nvmlDeviceGetHandleByIndex_v2" )
			|| !Load( dll, GetName, "nvmlDeviceGetName" ) || Init() != 0 ) {
		return;
	}
	char text[128] = "";
	if ( Load( dll, GetDriver, "nvmlSystemGetDriverVersion" ) && GetDriver( text, sizeof( text ) ) == 0 ) {
		nv.driver = text;
	}
	unsigned int count = 0;
	GetCount( &count );
	for ( unsigned int i = 0; i < count; i++ ) {
		void *device = NULL;
		text[0] = '\0';
		if ( GetHandle( i, &device ) == 0 && GetName( device, text, sizeof( text ) ) == 0 && ( count == 1 || wanted == text ) ) {
			nv.device = device;
			nv.name = text;
			break;
		}
	}
	Load( dll, nv.GetTemperature, "nvmlDeviceGetTemperature" );
	Load( dll, nv.GetPower, "nvmlDeviceGetPowerUsage" );
	Load( dll, nv.GetPowerLimit, "nvmlDeviceGetEnforcedPowerLimit" );
	Load( dll, nv.GetClock, "nvmlDeviceGetClockInfo" );
	Load( dll, nv.GetFan, "nvmlDeviceGetFanSpeed" );
	Load( dll, nv.GetUtilization, "nvmlDeviceGetUtilizationRates" );
	Load( dll, nv.GetMemory, "nvmlDeviceGetMemoryInfo" );
	Load( dll, nv.GetThrottle, "nvmlDeviceGetCurrentClocksThrottleReasons" );
}

/*
====================
Perf_Init
====================
*/
static void Perf_Init( void ) {
	perf.tried = true;
	HMODULE dll = LoadSystemLibrary( L"pdh.dll" );
	PDH_STATUS (WINAPI *Open)( LPCWSTR, DWORD_PTR, PDH_HQUERY * );
	PDH_STATUS (WINAPI *Add)( PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER * );
	if ( !Load( dll, Open, "PdhOpenQueryW" ) || !Load( dll, Add, "PdhAddEnglishCounterW" ) || !Load( dll, perf.Collect, "PdhCollectQueryData" )
			|| !Load( dll, perf.GetValue, "PdhGetFormattedCounterValue" ) || !Load( dll, perf.GetArray, "PdhGetFormattedCounterArrayW" ) || Open( NULL, 0, &perf.query ) != 0 ) {
		perf.query = NULL;
		return;
	}
	if ( Add( perf.query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &perf.gpuUse ) != 0 ) { perf.gpuUse = NULL; }
	if ( Add( perf.query, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &perf.gpuMemory ) != 0 ) { perf.gpuMemory = NULL; }
	if ( Add( perf.query, L"\\PhysicalDisk(_Total)\\% Disk Time", 0, &perf.disk ) != 0 ) { perf.disk = NULL; }
	if ( Add( perf.query, L"\\Processor Information(_Total)\\% Processor Performance", 0, &perf.clock ) != 0 ) { perf.clock = NULL; }
	perf.Collect( perf.query );
}

/*
====================
Perf_Value
====================
*/
static double Perf_Value( PDH_HCOUNTER counter ) {
	PDH_FMT_COUNTERVALUE value;
	if ( counter && perf.GetValue( counter, PDH_FMT_DOUBLE, NULL, &value ) == 0 && value.CStatus == 0 ) {
		return value.doubleValue;
	}
	return -1.0;
}

/*
====================
Perf_PerProcess

	Sums a per process counter; instances are named "pid_1234_luid_..._engtype_3D"
====================
*/
static void Perf_PerProcess( PDH_HCOUNTER counter, std::map< DWORD, double > &out, bool drawingOnly ) {
	DWORD size = 0, count = 0;
	if ( !counter || perf.GetArray( counter, PDH_FMT_DOUBLE, &size, &count, NULL ) != (PDH_STATUS)0x800007D2L /* PDH_MORE_DATA */ || size == 0 ) {
		return;
	}
	std::vector< unsigned char > data( size );
	PDH_FMT_COUNTERVALUE_ITEM_W *items = (PDH_FMT_COUNTERVALUE_ITEM_W *)&data[0];
	if ( perf.GetArray( counter, PDH_FMT_DOUBLE, &size, &count, items ) != 0 ) {
		return;
	}
	for ( DWORD i = 0; i < count; i++ ) {
		const wchar_t *name = items[i].szName;
		if ( wcsncmp( name, L"pid_", 4 ) || items[i].FmtValue.CStatus != 0 ) {
			continue;
		}
		// video decoding and copies have hardware of their own and don't slow the game's drawing
		if ( drawingOnly && ( wcsstr( name, L"engtype_Video" ) || wcsstr( name, L"engtype_Copy" ) ) ) {
			continue;
		}
		out[wcstoul( name + 4, NULL, 10 )] += items[i].FmtValue.doubleValue;
	}
}

/*
====================
FileTime64
====================
*/
static unsigned long long FileTime64( const FILETIME &t ) {
	return ( (unsigned long long)t.dwHighDateTime << 32 ) | t.dwLowDateTime;
}

typedef std::pair< double, std::string > ranked_t;
static std::vector< ranked_t > Apps_Rank( const apps_t &apps, double (*key)( const appUse_t & ), double least, size_t most );
static std::string Apps_List( const std::vector< ranked_t > &list, const char *format );
static double App_Gpu( const appUse_t &a );

/*
====================
Watch_Sample
====================
*/
static void Watch_Sample( void ) {
	typedef struct { unsigned long long cpu, disk; } last_t;
	static std::map< DWORD, last_t > lastUse;
	static unsigned long long lastIdle = 0, lastBusy = 0, lastTime = 0;
	static LONG (WINAPI *QuerySystem)( int, void *, ULONG, ULONG * ) = NULL;
	static std::vector< unsigned char > buffer( 512 * 1024 );

	sample_t s = sample_t();
	s.time = GetTickCount();
	s.cpu = s.gameCpu = s.cpuClock = s.disk = s.gpu = s.gameGpu = -1.0;
	s.temperature = s.watts = s.wattsLimit = s.clock = s.memoryClock = s.fan = -1;
	s.gpuUsedMB = s.gpuTotalMB = -1.0;

	if ( !perf.tried ) {
		Perf_Init();
	}
	if ( !nv.tried && game->gpuName[0] ) {
		Nv_Init( SHARED( game->gpuName ) );
	}

	// graphics card use per process
	std::map< DWORD, double > gpuUse, gpuMemory;
	if ( perf.query && perf.Collect( perf.query ) == 0 ) {
		Perf_PerProcess( perf.gpuUse, gpuUse, true );
		Perf_PerProcess( perf.gpuMemory, gpuMemory, false );
		s.disk = Perf_Value( perf.disk );
		s.cpuClock = Perf_Value( perf.clock );
	}

	// the processor as a whole
	FILETIME idle, kernel, user, now;
	GetSystemTimes( &idle, &kernel, &user );
	GetSystemTimeAsFileTime( &now );
	const unsigned long long busy = FileTime64( kernel ) + FileTime64( user );		// kernel time includes the idle time
	const double total = (double)( busy - lastBusy );
	const double seconds = (double)( FileTime64( now ) - lastTime ) / 1e7;
	const bool haveLast = lastTime != 0 && total > 0.0 && seconds > 0.1;
	if ( haveLast ) {
		s.cpu = 100.0 * ( 1.0 - (double)( FileTime64( idle ) - lastIdle ) / total );
	}
	lastIdle = FileTime64( idle );
	lastBusy = busy;
	lastTime = FileTime64( now );

	// every process
	if ( !QuerySystem ) {
		Load( GetModuleHandleW( L"ntdll.dll" ), QuerySystem, "NtQuerySystemInformation" );
	}
	ULONG needed = 0;
	LONG status = -1;
	for ( int attempt = 0; QuerySystem && attempt < 4; attempt++ ) {
		status = QuerySystem( 5, &buffer[0], (ULONG)buffer.size(), &needed );
		if ( status != (LONG)0xC0000004 ) {
			break;
		}
		buffer.resize( std::max( (size_t)needed + 64 * 1024, buffer.size() * 2 ) );
	}
	if ( status >= 0 ) {
		std::map< DWORD, last_t > use;
		for ( size_t offset = 0; ; ) {
			const ntProcess_t *p = (const ntProcess_t *)&buffer[offset];
			const DWORD pid = (DWORD)(ULONG_PTR)p->pid;
			if ( pid != 0 && pid != GetCurrentProcessId() ) {
				last_t u;
				u.cpu = p->kernelTime.QuadPart + p->userTime.QuadPart;
				u.disk = p->readBytes.QuadPart + p->writeBytes.QuadPart;
				use[pid] = u;
				double cpu = 0.0, disk = 0.0;
				std::map< DWORD, last_t >::const_iterator last = lastUse.find( pid );
				if ( haveLast && last != lastUse.end() && u.cpu >= last->second.cpu && u.disk >= last->second.disk ) {
					cpu = 100.0 * (double)( u.cpu - last->second.cpu ) / total;
					disk = (double)( u.disk - last->second.disk ) / seconds / ( 1024.0 * 1024.0 );
				}
				const double gpu = gpuUse.count( pid ) ? gpuUse[pid] : 0.0;
				const double gpuMB = gpuMemory.count( pid ) ? gpuMemory[pid] / ( 1024.0 * 1024.0 ) : 0.0;
				const double memory = (double)p->privateBytes / ( 1024.0 * 1024.0 );
				if ( pid == gamePid ) {
					s.gameCpu = cpu;
					s.gameMB = memory;
					s.gameGpu = gpuUse.empty() ? -1.0 : gpu;
				} else {
					const std::string name = p->name ? Utf8( std::wstring( p->name, p->nameLength / 2 ).c_str() ) : "?";
					appUse_t &app = s.apps[name];
					app.cpu += cpu;
					app.gpu += gpu;
					app.memoryMB += memory;
					app.gpuMemoryMB += gpuMB;
					app.diskMBs += disk;
					app.count++;
				}
			}
			if ( p->nextOffset == 0 ) {
				break;
			}
			offset += p->nextOffset;
		}
		lastUse.swap( use );
	}

	// memory
	PERFORMANCE_INFORMATION memory;
	memset( &memory, 0, sizeof( memory ) );
	memory.cb = sizeof( memory );
	static BOOL (WINAPI *GetPerformance)( PPERFORMANCE_INFORMATION, DWORD ) = NULL;
	if ( !GetPerformance ) {
		Load( GetModuleHandleW( L"kernel32.dll" ), GetPerformance, "K32GetPerformanceInfo" );
	}
	if ( GetPerformance && GetPerformance( &memory, sizeof( memory ) ) ) {
		const double page = (double)memory.PageSize / ( 1024.0 * 1024.0 );
		s.freeMB = memory.PhysicalAvailable * page;
		s.commitMB = memory.CommitTotal * page;
		s.commitLimitMB = memory.CommitLimit * page;
	}

	// the graphics card
	if ( nv.device ) {
		unsigned int v = 0;
		nvmlUtilization_t u;
		nvmlMemory_t m;
		if ( nv.GetTemperature && nv.GetTemperature( nv.device, 0, &v ) == 0 ) { s.temperature = (int)v; }
		if ( nv.GetPower && nv.GetPower( nv.device, &v ) == 0 ) { s.watts = (int)( v / 1000 ); }
		if ( nv.GetPowerLimit && nv.GetPowerLimit( nv.device, &v ) == 0 ) { s.wattsLimit = (int)( v / 1000 ); }
		if ( nv.GetClock && nv.GetClock( nv.device, 0, &v ) == 0 ) { s.clock = (int)v; }
		if ( nv.GetClock && nv.GetClock( nv.device, 2, &v ) == 0 ) { s.memoryClock = (int)v; }
		if ( nv.GetFan && nv.GetFan( nv.device, &v ) == 0 ) { s.fan = (int)v; }
		if ( nv.GetUtilization && nv.GetUtilization( nv.device, &u ) == 0 ) { s.gpu = u.gpu; }
		if ( nv.GetThrottle ) { nv.GetThrottle( nv.device, &s.throttle ); }
		if ( nv.GetMemory && nv.GetMemory( nv.device, &m ) == 0 ) {
			s.gpuUsedMB = (double)m.used / ( 1024.0 * 1024.0 );
			s.gpuTotalMB = (double)m.total / ( 1024.0 * 1024.0 );
		}
	}
	s.gameGpuMB = game->gpuMemoryUsedMB;
	s.gameGpuBudgetMB = game->gpuMemoryBudgetMB;

	samples.push_back( s );
	if ( samples.size() > MAX_SAMPLES ) {
		samples.erase( samples.begin() );
	}

	const std::string others = Apps_List( Apps_Rank( s.apps, App_Gpu, 1.0, 4 ), "%.0f%%" );
	const size_t length = std::min( others.size(), sizeof( game->otherGpuUse ) - 2 );
	memcpy( game->otherGpuUse, others.c_str(), length );
	game->otherGpuUse[length] = 0;
}

/*
================================================================================================

	The watcher: modules, stacks and the dump

================================================================================================
*/

typedef struct {
	unsigned long long	base, size;
	std::string			name, path;
} module_t;
static std::vector< module_t >	modules;		// read while the game lives, needed after it vanished

/*
====================
Watch_Modules
====================
*/
static void Watch_Modules( void ) {
	HANDLE snapshot = CreateToolhelp32Snapshot( TH32CS_SNAPMODULE, gamePid );
	if ( snapshot == INVALID_HANDLE_VALUE ) {
		return;
	}
	std::vector< module_t > found;
	MODULEENTRY32W entry;
	entry.dwSize = sizeof( entry );
	for ( BOOL more = Module32FirstW( snapshot, &entry ); more; more = Module32NextW( snapshot, &entry ) ) {
		module_t m;
		m.base = (unsigned long long)(ULONG_PTR)entry.modBaseAddr;
		m.size = entry.modBaseSize;
		m.name = Utf8( entry.szModule );
		m.path = Utf8( entry.szExePath );
		found.push_back( m );
	}
	CloseHandle( snapshot );
	if ( !found.empty() ) {
		modules.swap( found );
	}
}

/*
====================
ModuleOffset
====================
*/
static std::string ModuleOffset( unsigned long long address ) {
	for ( size_t i = 0; i < modules.size(); i++ ) {
		if ( address >= modules[i].base && address < modules[i].base + modules[i].size ) {
			return Format( "%s+0x%llx", modules[i].name.c_str(), address - modules[i].base );
		}
	}
	return Format( "0x%llx (no module)", address );
}

static struct {
	bool		ready;
	BOOL (WINAPI *WriteDump)( HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION );
	BOOL (WINAPI *Walk)( DWORD, HANDLE, HANDLE, LPSTACKFRAME64, PVOID, PREAD_PROCESS_MEMORY_ROUTINE64, PFUNCTION_TABLE_ACCESS_ROUTINE64, PGET_MODULE_BASE_ROUTINE64, PTRANSLATE_ADDRESS_ROUTINE64 );
	PFUNCTION_TABLE_ACCESS_ROUTINE64	FunctionTable;
	PGET_MODULE_BASE_ROUTINE64			ModuleBase;
	BOOL (WINAPI *SymFromAddr)( HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO );
	BOOL (WINAPI *GetLine)( HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64 );
} dbg;

/*
====================
Dbg_Init
====================
*/
static void Dbg_Init( void ) {
	HMODULE dll = LoadSystemLibrary( L"dbghelp.dll" );
	Load( dll, dbg.WriteDump, "MiniDumpWriteDump" );
	DWORD (WINAPI *SetOptions)( DWORD );
	BOOL (WINAPI *Initialize)( HANDLE, PCWSTR, BOOL );
	if ( !Load( dll, SetOptions, "SymSetOptions" ) || !Load( dll, Initialize, "SymInitializeW" ) || !Load( dll, dbg.Walk, "StackWalk64" )
			|| !Load( dll, dbg.FunctionTable, "SymFunctionTableAccess64" ) || !Load( dll, dbg.ModuleBase, "SymGetModuleBase64" )
			|| !Load( dll, dbg.SymFromAddr, "SymFromAddr" ) || !Load( dll, dbg.GetLine, "SymGetLineFromAddr64" ) ) {
		return;
	}
	wchar_t dir[MAX_PATH] = L"";
	GetModuleFileNameW( NULL, dir, MAX_PATH - 1 );
	wchar_t *slash = wcsrchr( dir, L'\\' );
	if ( slash ) {
		*slash = 0;
	}
	SetOptions( SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS );
	// only the game's own folder is searched for symbols, never a symbol server
	dbg.ready = Initialize( gameProcess, dir, TRUE ) != FALSE;
}

/*
====================
DescribeAddress
====================
*/
static std::string DescribeAddress( unsigned long long address ) {
	std::string text = ModuleOffset( address );
	if ( !dbg.ready ) {
		return text;
	}
	union {
		SYMBOL_INFO	info;
		char		room[sizeof( SYMBOL_INFO ) + 512];
	} symbol;
	memset( &symbol, 0, sizeof( symbol ) );
	symbol.info.SizeOfStruct = sizeof( SYMBOL_INFO );
	symbol.info.MaxNameLen = 500;
	DWORD64 offset = 0;
	if ( dbg.SymFromAddr( gameProcess, address, &offset, &symbol.info ) ) {
		text += Format( "  %s +0x%llx", symbol.info.Name, (unsigned long long)offset );
		IMAGEHLP_LINE64 line;
		memset( &line, 0, sizeof( line ) );
		line.SizeOfStruct = sizeof( line );
		DWORD column = 0;
		if ( dbg.GetLine( gameProcess, address, &column, &line ) && line.FileName ) {
			text += Format( "  (%s:%lu)", line.FileName, line.LineNumber );
		}
	}
	return text;
}

/*
====================
WalkStack
====================
*/
static std::string WalkStack( HANDLE thread, const CONTEXT &start, int maxFrames ) {
	std::string text;
	if ( !dbg.ready ) {
		return "  (dbghelp.dll is missing)\n";
	}
	CONTEXT context = start;
	STACKFRAME64 frame;
	memset( &frame, 0, sizeof( frame ) );
#if defined( _M_X64 ) || defined( __x86_64__ )
	const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
	// a call through a bad function pointer: the real caller is on top of the stack
	char probe;
	SIZE_T got = 0;
	if ( !ReadProcessMemory( gameProcess, (void *)context.Rip, &probe, 1, &got ) ) {
		text += Format( "  %s\n", ModuleOffset( context.Rip ).c_str() );
		DWORD64 caller = 0;
		if ( ReadProcessMemory( gameProcess, (void *)context.Rsp, &caller, sizeof( caller ), &got ) ) {
			context.Rip = caller;
			context.Rsp += 8;
		}
	}
	frame.AddrPC.Offset = context.Rip;
	frame.AddrFrame.Offset = context.Rbp;
	frame.AddrStack.Offset = context.Rsp;
#elif defined( _M_IX86 ) || defined( __i386__ )
	const DWORD machine = IMAGE_FILE_MACHINE_I386;
	frame.AddrPC.Offset = context.Eip;
	frame.AddrFrame.Offset = context.Ebp;
	frame.AddrStack.Offset = context.Esp;
#else
	return "  (not supported on this processor)\n";
#endif
	frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
	for ( int i = 0; i < maxFrames; i++ ) {
		if ( !dbg.Walk( machine, gameProcess, thread, &frame, &context, NULL, dbg.FunctionTable, dbg.ModuleBase, NULL ) || frame.AddrPC.Offset == 0 ) {
			break;
		}
		text += Format( "  %s\n", DescribeAddress( frame.AddrPC.Offset ).c_str() );
	}
	return text.empty() ? "  (empty)\n" : text;
}

// the threads of a report with their registers, the crashed ones first
typedef struct {
	DWORD				id;
	std::string			name;
	int					crash;			// 0 = no, 1 = the one of the report, 2 = another one at the same moment
	CONTEXT				context;
	EXCEPTION_RECORD	record;
	unsigned long long	notes[CRASH_NUM_NOTES];
} reportThread_t;

/*
====================
ReadGame
====================
*/
static bool ReadGame( unsigned long long address, void *out, size_t size ) {
	SIZE_T got = 0;
	return address != 0 && ReadProcessMemory( gameProcess, (void *)(ULONG_PTR)address, out, size, &got ) && got == size;
}

/*
====================
ReadException
====================
*/
static bool ReadException( unsigned long long address, EXCEPTION_RECORD &record, CONTEXT &context ) {
	EXCEPTION_POINTERS pointers;
	return ReadGame( address, &pointers, sizeof( pointers ) )
		&& ReadGame( (unsigned long long)(ULONG_PTR)pointers.ExceptionRecord, &record, sizeof( record ) )
		&& ReadGame( (unsigned long long)(ULONG_PTR)pointers.ContextRecord, &context, sizeof( context ) );
}

/*
====================
Registers
====================
*/
static std::vector< std::pair< const char *, unsigned long long > > Registers( const CONTEXT &c ) {
	std::vector< std::pair< const char *, unsigned long long > > list;
#if defined( _M_X64 ) || defined( __x86_64__ )
	const DWORD64 values[] = { c.Rax, c.Rbx, c.Rcx, c.Rdx, c.Rsi, c.Rdi, c.R8, c.R9, c.R10, c.R11, c.R12, c.R13, c.R14, c.R15, c.Rbp, c.Rsp, c.Rip };
	static const char *names[] = { "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "rbp", "rsp", "rip" };
#elif defined( _M_IX86 ) || defined( __i386__ )
	const DWORD values[] = { c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp, c.Esp, c.Eip };
	static const char *names[] = { "eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp", "eip" };
#else
	const DWORD values[] = { 0 };
	static const char *names[] = { "?" };
#endif
	for ( size_t i = 0; i < sizeof( values ) / sizeof( values[0] ); i++ ) {
		list.push_back( std::make_pair( names[i], (unsigned long long)values[i] ) );
	}
	return list;
}

/*
====================
Registers_Text

	The registers, and the memory they point to: often enough to recognize the object a crash was about
====================
*/
static std::string Registers_Text( const CONTEXT &context ) {
	std::string text;
	const std::vector< std::pair< const char *, unsigned long long > > list = Registers( context );
	for ( size_t i = 0; i < list.size(); i++ ) {
		text += Format( "  %-3s = %016llx", list[i].first, list[i].second );
		unsigned char bytes[32];
		if ( ReadGame( list[i].second, bytes, sizeof( bytes ) ) ) {
			text += "  ->";
			std::string ascii;
			for ( size_t b = 0; b < sizeof( bytes ); b++ ) {
				text += Format( b % 8 ? "%02x" : " %02x", bytes[b] );
				ascii += bytes[b] >= 32 && bytes[b] < 127 ? (char)bytes[b] : '.';
			}
			text += "  " + ascii;
		}
		text += "\n";
	}
	return text;
}

// Pages for the dump: 1 KB in front of and 3 KB behind everything a register of a named thread points to. The dump
// itself only follows the stacks, and the heap object that a function works on is often only in a register.
typedef struct {
	std::vector< std::pair< unsigned long long, unsigned long > >	ranges;
	size_t															next;
} dumpMemory_t;

/*
====================
Dump_AddThread
====================
*/
static void Dump_AddThread( dumpMemory_t &memory, const CONTEXT &context ) {
	const std::vector< std::pair< const char *, unsigned long long > > list = Registers( context );
	for ( size_t i = 0; i < list.size(); i++ ) {
		MEMORY_BASIC_INFORMATION info;
		if ( list[i].second < 65536 || !VirtualQueryEx( gameProcess, (void *)(ULONG_PTR)list[i].second, &info, sizeof( info ) )
				|| info.State != MEM_COMMIT || ( info.Protect & ( PAGE_NOACCESS | PAGE_GUARD ) ) || info.Type == MEM_IMAGE ) {
			continue;
		}
		const unsigned long long low = (unsigned long long)(ULONG_PTR)info.BaseAddress, high = low + info.RegionSize;
		const unsigned long long from = std::max( low, ( list[i].second - 1024 ) & ~15ull );
		const unsigned long long to = std::min( high, from + 4096 );
		bool known = false;
		for ( size_t k = 0; k < memory.ranges.size() && !known; k++ ) {
			known = from < memory.ranges[k].first + memory.ranges[k].second && to > memory.ranges[k].first;
		}
		if ( !known ) {
			memory.ranges.push_back( std::make_pair( from, (unsigned long)( to - from ) ) );
		}
	}
}

/*
====================
Dump_Callback
====================
*/
static BOOL CALLBACK Dump_Callback( PVOID param, const PMINIDUMP_CALLBACK_INPUT input, PMINIDUMP_CALLBACK_OUTPUT output ) {
	dumpMemory_t *memory = (dumpMemory_t *)param;
	if ( input->CallbackType == MemoryCallback ) {
		if ( memory->next >= memory->ranges.size() ) {
			return FALSE;		// no more
		}
		output->MemoryBase = memory->ranges[memory->next].first;
		output->MemorySize = memory->ranges[memory->next].second;
		memory->next++;
		return TRUE;
	}
	if ( input->CallbackType == CancelCallback ) {
		output->CheckCancel = FALSE;
		output->Cancel = FALSE;
	}
	return TRUE;
}

/*
====================
Notes_Text
====================
*/
static std::string Notes_Text( const reportThread_t &t ) {
	static const char *kinds[] = { "screen (gui)", "model", "material" };
	std::string text;
	for ( int i = 0; i < CRASH_NUM_NOTES; i++ ) {
		// byte by byte: the name may end right in front of memory that can't be read
		std::string name;
		char c;
		while ( t.notes[i] && name.size() < 200 && ReadGame( t.notes[i] + name.size(), &c, 1 ) && c >= 32 ) {
			name += c;
		}
		if ( !name.empty() ) {
			text += std::string( text.empty() ? "" : ", " ) + kinds[i] + " " + name;
		}
	}
	return text;
}

/*
================================================================================================

	The watcher: what Windows wrote into its event logs

================================================================================================
*/

typedef HANDLE evtHandle_t;

/*
====================
XmlValue
====================
*/
static std::string XmlValue( const std::string &xml, const char *before, char end ) {
	const size_t at = xml.find( before );
	if ( at == std::string::npos ) {
		return "";
	}
	const size_t from = at + strlen( before );
	const size_t to = xml.find( end, from );
	return to == std::string::npos ? "" : xml.substr( from, to - from );
}

/*
====================
Windows_Events

	Driver resets, hardware errors, memory shortage and drives that don't answer; and, for a game that vanished, what Windows itself noted
====================
*/
static std::vector< std::string > Windows_Events( unsigned int seconds ) {
	std::vector< std::string > found;
	HMODULE dll = LoadSystemLibrary( L"wevtapi.dll" );
	evtHandle_t (WINAPI *Query)( evtHandle_t, LPCWSTR, LPCWSTR, DWORD );
	BOOL (WINAPI *Next)( evtHandle_t, DWORD, evtHandle_t *, DWORD, DWORD, PDWORD );
	BOOL (WINAPI *Render)( evtHandle_t, evtHandle_t, DWORD, DWORD, PVOID, PDWORD, PDWORD );
	BOOL (WINAPI *Close)( evtHandle_t );
	if ( !Load( dll, Query, "EvtQuery" ) || !Load( dll, Next, "EvtNext" ) || !Load( dll, Render, "EvtRender" ) || !Load( dll, Close, "EvtClose" ) ) {
		return found;
	}
	wchar_t exe[MAX_PATH] = L"";
	GetModuleFileNameW( NULL, exe, MAX_PATH - 1 );
	const std::string exeName = Lower( Utf8( wcsrchr( exe, L'\\' ) ? wcsrchr( exe, L'\\' ) + 1 : exe ) );

	static const wchar_t *logs[] = { L"System", L"Application", L"Microsoft-Windows-Ntfs/Operational" };
	for ( int log = 0; log < 3; log++ ) {
		wchar_t query[1024];
		_snwprintf( query, 1023, log == 2 ?
			// a read or write that took more than 30 seconds, written down when it is over
			L"*[System[TimeCreated[timediff(@SystemTime) <= %u] and EventID=147]]" : log == 0 ?
			L"*[System[TimeCreated[timediff(@SystemTime) <= %u] and Provider[@Name='nvlddmkm' or @Name='amdkmdag' or @Name='amdwddmg' or @Name='igfx' "
				L"or @Name='Display' or @Name='Microsoft-Windows-WHEA-Logger' or @Name='Microsoft-Windows-Resource-Exhaustion-Detector' or @Name='disk' "
				L"or @Name='storahci' or @Name='stornvme']]]" :
			L"*[System[TimeCreated[timediff(@SystemTime) <= %u] and Provider[@Name='Application Error' or @Name='Application Hang']]]", seconds * 1000 );
		query[1023] = 0;
		evtHandle_t results = Query( NULL, logs[log], query, 0x1 | 0x200 );		// a channel, newest first
		evtHandle_t event = NULL;
		DWORD count = 0;
		for ( int n = 0; results && n < 8 && Next( results, 1, &event, 1000, 0, &count ) && count == 1; n++ ) {
			std::vector< wchar_t > text( 32 * 1024 );
			DWORD used = 0, properties = 0;
			if ( Render( NULL, event, 1, (DWORD)( ( text.size() - 1 ) * sizeof( wchar_t ) ), &text[0], &used, &properties ) ) {
				const std::string xml = Utf8( &text[0] );
				if ( log != 1 || Lower( xml ).find( exeName ) != std::string::npos ) {
					char quote = xml.find( "<Provider Name='" ) != std::string::npos ? '\'' : '"';
					std::string line = XmlValue( xml, quote == '\'' ? "<Provider Name='" : "<Provider Name=\"", quote );
					std::string id = xml.substr( std::min( xml.size(), xml.find( "<EventID" ) ) );
					line += " event " + XmlValue( id, ">", '<' ) + ":";
					for ( size_t at = xml.find( "<Data" ); at != std::string::npos; at = xml.find( "<Data", at + 5 ) ) {
						const std::string value = XmlValue( xml.substr( at ), ">", '<' );
						if ( !value.empty() ) {
							line += " " + value + ";";
						}
					}
					found.push_back( line.substr( 0, 600 ) );
				}
			}
			Close( event );
		}
		if ( results ) {
			Close( results );
		}
	}
	return found;
}

/*
================================================================================================

	The watcher: the report

================================================================================================
*/

static const wchar_t *reportFiles[] = { L"report.html", L"report.txt", L"dhewm3log.txt", L"settings.cfg", L"crash.dmp",
	L"screen_1.png", L"screen_2.png", L"screen_3.png" };

static std::wstring reportsRoot;
static unsigned int reportTick = 0;		// the moment that the report describes

/*
====================
Report_FindRoot
====================
*/
static bool Report_FindRoot( void ) {
	if ( !reportsRoot.empty() ) {
		return true;
	}
	// next to the game, where it is easy to find; the Documents folder is often synced to the cloud, and a dump
	// and a list of running apps don't belong there
	wchar_t path[MAX_PATH + 32] = L"";
	GetModuleFileNameW( NULL, path, MAX_PATH - 1 );
	wchar_t *slash = wcsrchr( path, L'\\' );
	if ( slash ) {
		lstrcpynW( slash + 1, L"CrashReports", 20 );
		CreateDirectoryW( path, NULL );
		const std::wstring test = std::wstring( path ) + L"\\write.tmp";
		if ( WriteWholeFile( test, "", 0 ) ) {
			DeleteFileW( test.c_str() );
			reportsRoot = path;
			return true;
		}
	}
	const DWORD len = GetEnvironmentVariableW( L"LOCALAPPDATA", path, MAX_PATH );
	if ( len > 0 && len < MAX_PATH ) {
		reportsRoot = std::wstring( path ) + L"\\dhewm3";
		CreateDirectoryW( reportsRoot.c_str(), NULL );
		reportsRoot += L"\\CrashReports";
		CreateDirectoryW( reportsRoot.c_str(), NULL );
		return true;
	}
	return false;
}

/*
====================
Report_IsOurName

	"2026-12-25_07-12-33_crash"
====================
*/
static bool Report_IsOurName( const wchar_t *name ) {
	static const char pattern[] = "0000-00-00_00-00-00_";
	for ( int i = 0; pattern[i]; i++ ) {
		if ( pattern[i] == '0' ? ( name[i] < L'0' || name[i] > L'9' ) : name[i] != (wchar_t)pattern[i] ) {
			return false;
		}
	}
	return true;
}

/*
====================
Report_DeleteOld

	Keeps the newest reports; only folders with our name pattern, and in them only our own files, are deleted
====================
*/
static void Report_DeleteOld( int keep ) {
	std::vector< std::wstring > names;
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW( ( reportsRoot + L"\\*" ).c_str(), &data );
	if ( find == INVALID_HANDLE_VALUE ) {
		return;
	}
	do {
		if ( ( data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) && !( data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
				&& Report_IsOurName( data.cFileName ) ) {
			names.push_back( data.cFileName );
		}
	} while ( FindNextFileW( find, &data ) );
	FindClose( find );
	std::sort( names.begin(), names.end() );
	for ( size_t i = 0; i + (size_t)std::max( keep, 1 ) < names.size(); i++ ) {
		const std::wstring dir = reportsRoot + L"\\" + names[i];
		for ( size_t f = 0; f < sizeof( reportFiles ) / sizeof( reportFiles[0] ); f++ ) {
			DeleteFileW( ( dir + L"\\" + reportFiles[f] ).c_str() );
		}
		RemoveDirectoryW( dir.c_str() );		// fails if somebody put something else in, which is right
	}
}

/*
====================
ExceptionName
====================
*/
static const char *ExceptionName( DWORD code ) {
	switch ( code ) {
	case 0xC0000005: return "access violation";
	case 0xC0000006: return "a file could not be read back into memory (disk or network error)";
	case 0xC0000017: return "out of memory";
	case 0xC000001D: return "illegal instruction";
	case 0xC0000094: return "integer division by zero";
	case 0xC00000FD: return "stack overflow";
	case 0xC0000135: return "a DLL is missing";
	case 0xC0000142: return "a DLL failed to start";
	case 0xC0000374: return "heap corruption";
	case 0xC0000409: return "stack corruption or a deliberate fast stop (abort)";
	case 0xC0000417: return "invalid parameter given to the C library";
	case 0x80000003: return "breakpoint";
	case 0xC000013A: return "ended by Ctrl+C or because Windows shut down";
	case 0xE06D7363: return "uncaught C++ exception";
	case 0xE0000001: return "abort";
	case 0xE0000002: return "pure virtual function call";
	default: return "unknown";
	}
}

/*
====================
ClockTime
====================
*/
static std::string ClockTime( unsigned int tick ) {
	const time_t t = time( NULL ) - (time_t)( (int)( GetTickCount() - tick ) / 1000 );
	const struct tm *local = localtime( &t );
	char text[32] = "";
	if ( local ) {
		strftime( text, sizeof( text ), "%H:%M:%S", local );
	}
	return text;
}

/*
====================
Percent
====================
*/
static std::string Percent( double v ) {
	return v < 0.0 ? "?" : Format( "%.0f%%", v );
}

/*
====================
RegistryText
====================
*/
static std::string RegistryText( const wchar_t *key, const wchar_t *value ) {
	wchar_t text[256] = L"";
	DWORD size = sizeof( text ) - sizeof( wchar_t );
	HKEY handle;
	if ( RegOpenKeyExW( HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &handle ) == ERROR_SUCCESS ) {
		if ( RegQueryValueExW( handle, value, NULL, NULL, (BYTE *)text, &size ) != ERROR_SUCCESS ) {
			text[0] = 0;
		}
		RegCloseKey( handle );
	}
	return Utf8( text );
}

/*
====================
Throttle_Text
====================
*/
static std::string Throttle_Text( unsigned long long bits ) {
	std::string t;
	if ( bits & 0x40 ) { t += "too hot (hardware), "; }
	if ( bits & 0x20 ) { t += "too hot (driver), "; }
	if ( bits & 0x80 ) { t += "power supply asked for less, "; }
	if ( ( bits & 0x08 ) && !( bits & 0xC0 ) ) { t += "hardware slowdown, "; }
	if ( bits & 0x04 ) { t += "power limit, "; }
	return t.empty() ? t : t.substr( 0, t.size() - 2 );
}

/*
====================
Apps_Average

	Use of the other apps, averaged over the last seconds before the report
====================
*/
static apps_t Apps_Average( unsigned int seconds ) {
	apps_t sum;
	int count = 0;
	for ( size_t i = samples.size(); i-- > 0; ) {
		if ( count > 0 && samples.back().time - samples[i].time > seconds * 1000 ) {
			break;
		}
		count++;
		for ( apps_t::const_iterator it = samples[i].apps.begin(); it != samples[i].apps.end(); ++it ) {
			appUse_t &a = sum[it->first];
			a.cpu += it->second.cpu;
			a.gpu += it->second.gpu;
			a.diskMBs += it->second.diskMBs;
			a.memoryMB += it->second.memoryMB;
			a.gpuMemoryMB += it->second.gpuMemoryMB;
			a.count = std::max( a.count, it->second.count );
		}
	}
	for ( apps_t::iterator it = sum.begin(); it != sum.end(); ++it ) {
		it->second.cpu /= count;
		it->second.gpu /= count;
		it->second.diskMBs /= count;
		it->second.memoryMB /= count;
		it->second.gpuMemoryMB /= count;
	}
	return sum;
}

/*
====================
Apps_Rank
====================
*/
static std::vector< ranked_t > Apps_Rank( const apps_t &apps, double (*key)( const appUse_t & ), double least, size_t most ) {
	std::vector< ranked_t > list;
	for ( apps_t::const_iterator it = apps.begin(); it != apps.end(); ++it ) {
		const double v = key( it->second );
		if ( v >= least ) {
			list.push_back( ranked_t( v, it->first ) );
		}
	}
	std::sort( list.rbegin(), list.rend() );
	if ( list.size() > most ) {
		list.resize( most );
	}
	return list;
}

static double App_Cpu( const appUse_t &a ) { return a.cpu; }
static double App_Gpu( const appUse_t &a ) { return a.gpu; }
static double App_Disk( const appUse_t &a ) { return a.diskMBs; }
static double App_GpuMemory( const appUse_t &a ) { return a.gpuMemoryMB; }
static double App_Weight( const appUse_t &a ) { return a.cpu * 2.0 + a.gpu * 2.0 + a.diskMBs * 0.2 + a.memoryMB / 400.0 + a.gpuMemoryMB / 200.0; }

/*
====================
Apps_List
====================
*/
static std::string Apps_List( const std::vector< ranked_t > &list, const char *format ) {
	std::string text;
	for ( size_t i = 0; i < list.size(); i++ ) {
		text += ( i ? ", " : "" ) + list[i].second + " " + Format( format, list[i].first );
	}
	return text;
}

/*
====================
Foreign_Modules

	DLLs that other programs put into the game: overlays, recorders, injected tools. A frequent cause of crashes.
====================
*/
static std::vector< std::string > Foreign_Modules( void ) {
	std::vector< std::string > found;
	wchar_t text[MAX_PATH] = L"";
	GetWindowsDirectoryW( text, MAX_PATH - 1 );
	const std::string windows = Lower( Utf8( text ) );
	text[0] = 0;
	GetModuleFileNameW( NULL, text, MAX_PATH - 1 );
	std::string own = Lower( Utf8( text ) );
	own = own.substr( 0, own.find_last_of( '\\' ) + 1 );
	for ( size_t i = 0; i < modules.size(); i++ ) {
		const std::string path = Lower( modules[i].path );
		if ( path.compare( 0, windows.size(), windows ) != 0 && path.compare( 0, own.size(), own ) != 0 ) {
			found.push_back( modules[i].path );
		}
	}
	return found;
}

/*
====================
Report_Findings
====================
*/
static void Report_Findings( std::string &out, const std::vector< std::string > &events, const apps_t &apps ) {
	std::vector< std::string > found;
	const sample_t *last = samples.empty() ? NULL : &samples.back();
	int hottest = -1;
	unsigned long long throttle = 0;
	double cpuPeak = 0.0;
	for ( size_t i = 0; i < samples.size(); i++ ) {
		if ( last->time - samples[i].time <= 15000 ) {
			hottest = std::max( hottest, samples[i].temperature );
			throttle |= samples[i].throttle;
			cpuPeak = std::max( cpuPeak, samples[i].cpu );
		}
	}
	for ( size_t i = 0; i < events.size(); i++ ) {
		const std::string e = Lower( events[i] );
		if ( e.compare( 0, 4, "whea" ) == 0 || e.find( "whea-logger" ) != std::string::npos ) {
			found.push_back( "Windows logged a hardware error (see Windows events below). Overclocking or failing hardware can cause that." );
		} else if ( e.compare( 0, 8, "nvlddmkm" ) == 0 || e.compare( 0, 3, "amd" ) == 0 || e.compare( 0, 4, "igfx" ) == 0 || e.compare( 0, 7, "display" ) == 0 ) {
			found.push_back( "The graphics driver reported an error or was restarted by Windows (see Windows events below)." );
		} else if ( e.find( "resource-exhaustion" ) != std::string::npos ) {
			found.push_back( "Windows warned that memory was running out." );
		} else if ( e.find( "ntfs event 147" ) != std::string::npos || e.compare( 0, 5, "disk " ) == 0 || e.compare( 0, 4, "stor" ) == 0 ) {
			found.push_back( "Windows logged that a drive failed or took very long to answer (see Windows events below)." );
		}
	}
	if ( last ) {
		if ( last->commitLimitMB > 0.0 && last->commitMB > last->commitLimitMB * 0.95 ) {
			found.push_back( Format( "Windows was almost out of memory: %.1f of %.1f GB were promised to programs. The game used %.1f GB.",
				last->commitMB / 1024.0, last->commitLimitMB / 1024.0, last->gameMB / 1024.0 ) );
		} else if ( last->freeMB > 0.0 && last->freeMB < 700.0 ) {
			found.push_back( Format( "Only %.0f MB of RAM were free, Windows was moving memory to the disk.", last->freeMB ) );
		}
		if ( last->gameGpuBudgetMB > 0 && last->gameGpuMB > last->gameGpuBudgetMB ) {
			found.push_back( Format( "The graphics memory was too full: the game used %d MB, Windows allowed it %d MB. Other apps with a lot of it: ", last->gameGpuMB, last->gameGpuBudgetMB )
				+ Apps_List( Apps_Rank( apps, App_GpuMemory, 100.0, 4 ), "%.0f MB" ) + "." );
		} else if ( last->gpuTotalMB > 0.0 && last->gpuUsedMB > last->gpuTotalMB * 0.97 ) {
			found.push_back( Format( "The graphics memory was full: %.0f of %.0f MB used by all programs together.", last->gpuUsedMB, last->gpuTotalMB ) );
		}
	}
	if ( hottest >= 88 || ( throttle & 0x60 ) ) {
		found.push_back( Format( "The graphics card was hot (%d degrees C) and may have slowed itself down.", hottest ) );
	}
	if ( throttle & 0x80 ) {
		found.push_back( "The graphics card was told to save power by the power supply." );
	}
	double cpu = 0.0, gpu = 0.0, disk = 0.0;
	for ( apps_t::const_iterator it = apps.begin(); it != apps.end(); ++it ) {
		cpu += it->second.cpu;
		gpu += it->second.gpu;
		disk += it->second.diskMBs;
	}
	if ( cpu >= 20.0 ) {
		found.push_back( Format( "Other apps used %.0f%% of the processor: ", cpu ) + Apps_List( Apps_Rank( apps, App_Cpu, 2.0, 4 ), "%.0f%%" ) + "." );
	} else if ( cpuPeak >= 95.0 ) {
		found.push_back( "The processor was fully busy." );
	}
	if ( gpu >= 8.0 ) {
		found.push_back( Format( "Other apps used %.0f%% of the graphics card: ", gpu ) + Apps_List( Apps_Rank( apps, App_Gpu, 1.0, 4 ), "%.0f%%" ) + "." );
	}
	if ( disk >= 80.0 ) {
		found.push_back( Format( "Other apps read and wrote %.0f MB per second: ", disk ) + Apps_List( Apps_Rank( apps, App_Disk, 5.0, 4 ), "%.0f MB/s" ) + "." );
	}
	// Windows only logs a drive that hangs when it answers again, often after this report
	unsigned int diskBusy = 0;
	for ( size_t i = samples.size(); i > 0 && samples[i - 1].disk >= 95.0; i-- ) {
		diskBusy = last->time - samples[i - 1].time;
	}
	if ( diskBusy >= 10000 && disk < 5.0 && !game->loading ) {
		found.push_back( Format( "The disk was fully busy for %u seconds, but other apps read and wrote only %.1f MB per second. "
			"A drive may have stopped answering for a while.", diskBusy / 1000, disk ) );
	}
	std::sort( found.begin(), found.end() );
	found.erase( std::unique( found.begin(), found.end() ), found.end() );
	out += "WAS SOMETHING ELSE IN THE WAY?\n";
	if ( !last ) {
		out += "  Not measured, the game ended too early.\n";
	} else if ( found.empty() ) {
		out += "  No sign of it in what could be measured: processor, memory";
		out += last->gpu >= 0.0 ? ", graphics card load" : "";
		out += hottest >= 0 ? ", graphics card temperature" : "";
		out += " and the other apps looked fine.\n";
		if ( last->gpu < 0.0 || hottest < 0 ) {
			out += std::string( "  Not measured: " ) + ( last->gpu < 0.0 ? "graphics card load" : "" )
				+ ( last->gpu < 0.0 && hottest < 0 ? ", " : "" ) + ( hottest < 0 ? "graphics card temperature" : "" ) + ".\n";
		}
	}
	for ( size_t i = 0; i < found.size(); i++ ) {
		out += "  - " + found[i] + "\n";
	}
	out += "\n";
}

/*
====================
Report_Computer
====================
*/
static void Report_Computer( std::string &out ) {
	out += "THE COMPUTER\n";
	const wchar_t *windowsKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
	out += "  Windows:        " + RegistryText( windowsKey, L"ProductName" ) + " " + RegistryText( windowsKey, L"DisplayVersion" )
		+ ", build " + RegistryText( windowsKey, L"CurrentBuildNumber" ) + "\n";
	SYSTEM_INFO info;
	GetNativeSystemInfo( &info );
	out += "  Processor:      " + RegistryText( L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString" )
		+ Format( ", %lu threads\n", info.dwNumberOfProcessors );
	MEMORYSTATUSEX memory;
	memory.dwLength = sizeof( memory );
	GlobalMemoryStatusEx( &memory );
	out += Format( "  RAM:            %.1f GB\n", (double)memory.ullTotalPhys / ( 1024.0 * 1024.0 * 1024.0 ) );
	out += "  Graphics card:  " + SHARED( game->gpuName ) + ", driver " + ( nv.driver.empty() ? SHARED( game->gpuDriver ) : nv.driver ) + "\n\n";

	if ( samples.empty() ) {
		return;
	}
	const sample_t &s = samples.back();
	out += "LAST READING (" + ClockTime( s.time ) + ")\n";
	out += Format( "  Processor:      %s busy, the game %s", Percent( s.cpu ).c_str(), Percent( s.gameCpu ).c_str() );
	out += s.cpuClock >= 0.0 ? Format( ", clock at %.0f%% of nominal\n", s.cpuClock ) : "\n";
	out += Format( "  Memory:         the game %.1f GB, free RAM %.1f GB, promised to programs %.1f of %.1f GB\n", s.gameMB / 1024.0, s.freeMB / 1024.0,
		s.commitMB / 1024.0, s.commitLimitMB / 1024.0 );
	out += Format( "  Graphics card:  %s busy, the game %s", Percent( s.gpu ).c_str(), Percent( s.gameGpu ).c_str() );
	if ( s.temperature >= 0 ) {
		out += Format( ", %d C, %d of %d W, %d MHz, memory %d MHz, fan %d%%", s.temperature, s.watts, s.wattsLimit, s.clock, s.memoryClock, s.fan );
		const std::string why = Throttle_Text( s.throttle );
		out += why.empty() ? "" : ", held back by: " + why;
	}
	out += Format( "\n  Graphics memory: the game %d MB of the %d MB Windows allows it", s.gameGpuMB, s.gameGpuBudgetMB );
	out += s.gpuTotalMB > 0.0 ? Format( ", all programs %.0f of %.0f MB\n", s.gpuUsedMB, s.gpuTotalMB ) : "\n";
	out += "  Disk:           " + Percent( s.disk ) + " busy\n\n";
}

/*
====================
Report_Apps
====================
*/
static void Report_Apps( std::string &out, const apps_t &apps ) {
	out += "OTHER APPS (average of the last 15 seconds, the ones that weigh most)\n";
	out += "  processor  graphics  graphics memory     memory        disk  app\n";
	const std::vector< ranked_t > list = Apps_Rank( apps, App_Weight, 0.05, 20 );
	for ( size_t i = 0; i < list.size(); i++ ) {
		const appUse_t &a = apps.find( list[i].second )->second;
		out += Format( "     %5.1f%%    %5.1f%%         %5.0f MB   %5.0f MB  %5.1f MB/s  %s", a.cpu, a.gpu, a.gpuMemoryMB, a.memoryMB, a.diskMBs, list[i].second.c_str() );
		out += a.count > 1 ? Format( " (%d)\n", a.count ) : "\n";
	}
	const std::vector< std::string > foreign = Foreign_Modules();
	if ( !foreign.empty() ) {
		out += "\n  Files of other programs loaded inside the game (overlays, recorders; the graphics driver is normal here):\n";
		for ( size_t i = 0; i < foreign.size() && i < 40; i++ ) {
			out += "    " + foreign[i] + "\n";
		}
	}
	out += "\n";
}

/*
====================
Report_Timeline
====================
*/
static void Report_Timeline( std::string &out ) {
	out += "THE LAST SECONDS\n";
	out += "  time      processor  game  other apps  free RAM  graphics  game  temp   power   clock  graphics memory  disk  busiest other app\n";
	const size_t rows = 40;
	for ( size_t i = samples.size() > rows ? samples.size() - rows : 0; i < samples.size(); i++ ) {
		const sample_t &s = samples[i];
		double others = 0.0;
		for ( apps_t::const_iterator it = s.apps.begin(); it != s.apps.end(); ++it ) {
			others += it->second.cpu;
		}
		const std::vector< ranked_t > top = Apps_Rank( s.apps, App_Cpu, 1.0, 1 );
		out += Format( "  %s      %4s  %4s        %4s  %5.1f GB      %4s  %4s  %3s  %5s  %6s         %5d MB  %4s  %s\n", ClockTime( s.time ).c_str(),
			Percent( s.cpu ).c_str(), Percent( s.gameCpu ).c_str(), Percent( others ).c_str(), s.freeMB / 1024.0, Percent( s.gpu ).c_str(), Percent( s.gameGpu ).c_str(),
			s.temperature >= 0 ? Format( "%dC", s.temperature ).c_str() : "?", s.watts >= 0 ? Format( "%dW", s.watts ).c_str() : "?",
			s.clock >= 0 ? Format( "%dMHz", s.clock ).c_str() : "?", s.gameGpuMB, Percent( std::min( s.disk, 100.0 ) ).c_str(), Apps_List( top, "%.0f%%" ).c_str() );
	}
	out += "\n";
}

/*
====================
Report_Game
====================
*/
static void Report_Game( std::string &out ) {
	out += "THE GAME\n";
	const unsigned int seconds = ( reportTick - game->startTime ) / 1000;
	out += "  Build:          " + SHARED( game->version ) + Format( "\n  Running for:    %u:%02u:%02u\n", seconds / 3600, seconds / 60 % 60, seconds % 60 );
	const std::string map = SHARED( game->map );
	out += "  Level:          " + ( map.empty() ? std::string( "none" ) : map ) + ( game->loading ? " (loading)" : "" ) + "\n";
	out += "  Busy with:      " + SHARED( game->phase ) + "\n";
	if ( game->inGame ) {
		const double yaw = atan2( game->viewForward[1], game->viewForward[0] ) * 180.0 / 3.14159265358979;
		out += Format( "  View:           at %.0f %.0f %.0f, looking along %.2f %.2f %.2f\n  Go there with:  setviewpos %.0f %.0f %.0f %.0f\n",
			game->viewOrigin[0], game->viewOrigin[1], game->viewOrigin[2], game->viewForward[0], game->viewForward[1], game->viewForward[2],
			game->viewOrigin[0], game->viewOrigin[1], game->viewOrigin[2], yaw );
	}
	out += Format( "  Picture:        %d x %d, %s, drawn at %.0f%% size\n", game->vidWidth, game->vidHeight, game->fullscreen ? "fullscreen" : "window", game->renderScale * 100.0f );

	const int frames = std::min( (int)game->frameCount, CRASH_NUM_FRAMES );
	if ( frames > 0 ) {
		double sum = 0.0, worst = 0.0;
		for ( int i = 0; i < frames; i++ ) {
			const double ms = game->frameMs10[( game->frameCount - 1 - i ) & ( CRASH_NUM_FRAMES - 1 )] / 10.0;
			sum += ms;
			worst = std::max( worst, ms );
		}
		out += Format( "  Speed:          %.0f FPS over the last %d frames, slowest frame %.1f ms, graphics card %.1f ms per frame\n",
			sum > 0.0 ? 1000.0 * frames / sum : 0.0, frames, worst, game->gpuFrameMs );
	}
	const int hitches = std::min( (int)game->hitchCount, CRASH_NUM_HITCHES );
	if ( hitches > 0 ) {
		out += Format( "  Stutters:       %d since the start, the last ones:\n", (int)game->hitchCount );
		for ( int i = 0; i < hitches && i < 12; i++ ) {
			const crashHitch_t &h = game->hitches[(unsigned int)( game->hitchCount - 1 - i ) % CRASH_NUM_HITCHES];
			// what else the computer did at that moment
			std::string other;
			for ( size_t j = 0; j < samples.size(); j++ ) {
				if ( samples[j].time - h.time < 2500 ) {
					other = Apps_List( Apps_Rank( samples[j].apps, App_Cpu, 5.0, 2 ), "%.0f%%" );
					break;
				}
			}
			out += Format( "    %s  %5d ms, mostly %s", ClockTime( h.time ).c_str(), h.msec, SHARED( h.phase ).c_str() );
			out += other.empty() ? "\n" : "; other apps then: " + other + "\n";
		}
	}
	out += "\n";
}

/*
====================
Report_Recent
====================
*/
static void Report_Recent( std::string &out, const char *title, const char list[][128], int count ) {
	out += title;
	for ( int i = std::min( count, CRASH_NUM_RECENT ); i > 0; i-- ) {
		out += "  " + Shared( list[(unsigned int)( count - i ) % CRASH_NUM_RECENT], 128 ) + "\n";
	}
	out += "\n";
}

/*
====================
Report_Log
====================
*/
static std::string Report_Log( void ) {
	const unsigned int end = (unsigned int)game->logPos;
	const unsigned int size = std::min( end, (unsigned int)CRASH_LOG_SIZE );
	std::string log;
	log.reserve( size );
	for ( unsigned int i = end - size; i != end; i++ ) {
		const char c = game->log[i & ( CRASH_LOG_SIZE - 1 )];
		if ( c ) {
			log += c;
		}
	}
	return log;
}

/*
====================
PngWrite
====================
*/
static void PngWrite( void *context, void *data, int size ) {
	( (std::string *)context )->append( (const char *)data, size );
}

/*
====================
Report_Shots
====================
*/
static int Report_Shots( const std::wstring &dir, std::string &out ) {
	int written = 0;
	static unsigned char pixels[CRASH_SHOT_WIDTH * CRASH_SHOT_HEIGHT * 4];
	const int count = std::min( (int)game->shotCount, CRASH_NUM_SHOTS );
	// also the newest slot when the game crashed while it copied that picture: an old and a new half are better than none
	for ( int i = 0; i < count; i++ ) {
		const crashShot_t &shot = game->shots[(unsigned int)( game->shotCount - 1 - i ) % CRASH_NUM_SHOTS];
		const int w = shot.width, h = shot.height;
		if ( w <= 0 || h <= 0 || w > CRASH_SHOT_WIDTH || h > CRASH_SHOT_HEIGHT ) {
			continue;
		}
		memcpy( pixels, shot.rgba, (size_t)w * h * 4 );
		for ( int p = 0; p < w * h; p++ ) {
			pixels[p * 4 + 3] = 255;
		}
		std::string png;
		if ( stbi_write_png_to_func( PngWrite, &png, w, h, 4, pixels, w * 4 ) && WriteWholeFile( dir + L"\\" + reportFiles[5 + written], png.data(), png.size() ) ) {
			written++;
			out += Format( "  screen_%d.png    the picture %.1f seconds before this report\n", written, ( reportTick - shot.time ) / 1000.0 );
		}
	}
	return written;
}

/*
====================
Html
====================
*/
static std::string Html( const std::string &text ) {
	std::string out;
	for ( size_t i = 0; i < text.size(); i++ ) {
		switch ( text[i] ) {
		case '&': out += "&amp;"; break;
		case '<': out += "&lt;"; break;
		case '>': out += "&gt;"; break;
		default: out += text[i];
		}
	}
	return out;
}

/*
====================
Report_Settings

	The settings file without anything that looks like a password
====================
*/
static std::string Report_Settings( void ) {
	const std::string path = SHARED( game->configPath );
	if ( path.empty() ) {
		return "";
	}
	const std::string config = ReadWholeFile( Wide( path.c_str(), CP_ACP ), 1024 * 1024 );
	std::string out;
	for ( size_t from = 0; from < config.size(); ) {
		size_t to = config.find( '\n', from );
		to = to == std::string::npos ? config.size() : to + 1;
		const std::string line = config.substr( from, to - from );
		if ( Lower( line ).find( "password" ) == std::string::npos ) {
			out += line;
		}
		from = to;
	}
	return out;
}

/*
====================
ReadableTypeName

	"C++ exception nobody caught: .?AVDeviceLostError@vk@@ text": the compiler's spelling of vk::DeviceLostError
====================
*/
static std::string ReadableTypeName( const std::string &message ) {
	const size_t at = message.find( ".?A" );
	const size_t end = at == std::string::npos ? at : message.find( "@@", at );
	if ( end == std::string::npos || message.find_first_of( "?$ ", at + 4 ) < end ) {
		return message;			// not there, or a template: left as it is
	}
	std::string name, part;
	for ( size_t i = at + 4; i <= end; i++ ) {
		if ( message[i] == '@' ) {
			name = name.empty() ? part : part + "::" + name;
			part.clear();
		} else {
			part += message[i];
		}
	}
	return message.substr( 0, at ) + name + message.substr( end + 2 );
}

static std::string finalMessage;		// for the message box

/*
====================
Report_Write
====================
*/
static void Report_Write( crashKind_t kind, DWORD exitCode, unsigned int frozenSeconds ) {
	reportTick = GetTickCount();
	SetPriorityClass( GetCurrentProcess(), NORMAL_PRIORITY_CLASS );		// the player waits now
	const bool alive = kind != CRASH_KIND_VANISHED;
	static LONG (WINAPI *Suspend)( HANDLE ) = NULL;
	static LONG (WINAPI *Resume)( HANDLE ) = NULL;
	Load( GetModuleHandleW( L"ntdll.dll" ), Suspend, "NtSuspendProcess" );
	Load( GetModuleHandleW( L"ntdll.dll" ), Resume, "NtResumeProcess" );

	if ( alive ) {
		Watch_Modules();
		if ( samples.empty() || reportTick - samples.back().time > 500 ) {	// too short a time gives no useful average
			Watch_Sample();		// while the other threads still run, so that the last reading is this moment
		}
		// the other threads would go on and change what is to be written down, or end the process
		if ( Suspend && Resume ) {
			Suspend( gameProcess );
		}
	}

	static const char *kinds[] = { "none", "crash", "error", "freeze", "vanished", "manual" };
	SYSTEMTIME now;
	GetLocalTime( &now );
	const std::string stamp = Format( "%04d-%02d-%02d_%02d-%02d-%02d_%s", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, kinds[kind] );
	std::wstring dir;
	if ( Report_FindRoot() ) {
		dir = reportsRoot + L"\\" + Wide( stamp.c_str() );
		CreateDirectoryW( dir.c_str(), NULL );
	}

	// the crash itself
	EXCEPTION_RECORD record;
	CONTEXT context;
	memset( &record, 0, sizeof( record ) );
	memset( &context, 0, sizeof( context ) );
	const bool requested = kind == CRASH_KIND_EXCEPTION || kind == CRASH_KIND_FATAL || kind == CRASH_KIND_MANUAL;
	const bool haveContext = requested && ReadException( game->exceptionPointers, record, context );

	std::string stacks, files, busyWith, others;
	if ( alive ) {
		Dbg_Init();

		// every thread the engine named, and the ones that crashed
		std::vector< reportThread_t > threads;
		for ( int i = -1 - CRASH_NUM_OTHERS; i < CRASH_NUM_THREADS; i++ ) {
			reportThread_t t = reportThread_t();
			const int other = -1 - i;
			if ( i >= 0 ) {
				t.id = game->threads[i].id;
			} else if ( other < CRASH_NUM_OTHERS ) {
				t.id = kind == CRASH_KIND_EXCEPTION ? game->otherThreads[other] : 0;
			} else {
				t.id = haveContext ? game->threadId : 0;
			}
			bool known = t.id == 0;
			for ( size_t k = 0; k < threads.size() && !known; k++ ) {
				known = threads[k].id == t.id;
			}
			if ( known ) {
				continue;
			}
			t.name = "not an engine thread";
			for ( int k = 0; k < CRASH_NUM_THREADS; k++ ) {
				if ( game->threads[k].id == t.id ) {
					t.name = SHARED( game->threads[k].name );
					for ( int n = 0; n < CRASH_NUM_NOTES; n++ ) {
						t.notes[n] = game->threads[k].notes[n];
					}
				}
			}
			if ( i < 0 && other == CRASH_NUM_OTHERS ) {
				t.crash = 1;
				t.record = record;
				t.context = context;
			} else if ( i < 0 && ReadException( game->otherPointers[other], t.record, t.context ) ) {
				t.crash = 2;
			} else {
				HANDLE thread = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t.id );
				if ( !thread ) {
					continue;
				}
				t.context.ContextFlags = CONTEXT_FULL;
				SuspendThread( thread );
				const BOOL ok = GetThreadContext( thread, &t.context );
				ResumeThread( thread );
				CloseHandle( thread );
				if ( !ok ) {
					continue;
				}
			}
			threads.push_back( t );
			if ( t.crash == 1 && i < 0 ) {
				std::swap( threads.front(), threads.back() );
			}
		}

		// the dump: threads, stacks and the memory they point to, a few MB and not the gigabytes of a full one
		if ( dbg.WriteDump && !dir.empty() ) {
			HANDLE file = CreateFileW( ( dir + L"\\crash.dmp" ).c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
			if ( file != INVALID_HANDLE_VALUE ) {
				MINIDUMP_EXCEPTION_INFORMATION exception;
				exception.ThreadId = game->threadId;
				exception.ExceptionPointers = (EXCEPTION_POINTERS *)(ULONG_PTR)game->exceptionPointers;
				exception.ClientPointers = TRUE;
				dumpMemory_t memory;
				memory.next = 0;
				for ( size_t i = 0; i < threads.size(); i++ ) {
					Dump_AddThread( memory, threads[i].context );
				}
				MINIDUMP_CALLBACK_INFORMATION callback;
				callback.CallbackRoutine = Dump_Callback;
				callback.CallbackParam = &memory;
				const MINIDUMP_TYPE type = (MINIDUMP_TYPE)( MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules );
				BOOL ok = dbg.WriteDump( gameProcess, gamePid, file, type, haveContext ? &exception : NULL, NULL, &callback );
				if ( !ok ) {
					SetFilePointer( file, 0, NULL, FILE_BEGIN );
					SetEndOfFile( file );
					ok = dbg.WriteDump( gameProcess, gamePid, file, MiniDumpNormal, haveContext ? &exception : NULL, NULL, NULL );
				}
				CloseHandle( file );
				if ( ok ) {
					files += "  crash.dmp       for a debugger (Visual Studio, WinDbg)\n";
				} else {
					DeleteFileW( ( dir + L"\\crash.dmp" ).c_str() );
				}
			}
		}

		for ( size_t i = 0; i < threads.size(); i++ ) {
			const reportThread_t &t = threads[i];
			const std::string notes = Notes_Text( t );
			if ( t.crash == 1 && !notes.empty() ) {
				busyWith = notes;
			}
			if ( t.crash == 2 ) {
				others += Format( "\n  Another thread (%s) crashed at the same moment: %s in %s.", t.name.c_str(), ExceptionName( t.record.ExceptionCode ),
					ModuleOffset( (unsigned long long)(ULONG_PTR)t.record.ExceptionAddress ).c_str() );
			}
			stacks += Format( "Thread %lu, %s%s\n", t.id, t.name.c_str(), t.crash == 1 ? " (this one)" : t.crash == 2 ? " (crashed too)" : "" );
			stacks += notes.empty() ? "" : "  working on: " + notes + "\n";
			HANDLE thread = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t.id );
			stacks += WalkStack( thread, t.context, t.crash ? 64 : 24 ) + "\n";
			if ( thread ) {
				CloseHandle( thread );
			}
			if ( t.crash && kind == CRASH_KIND_EXCEPTION ) {
				stacks += Registers_Text( t.context ) + "\n";
			}
		}
	} else {
		Sleep( 3000 );			// Windows writes its own note about the crash a moment later
	}

	const std::vector< std::string > events = Windows_Events( 180 );
	const apps_t apps = Apps_Average( 15 );
	std::string message = requested ? ReadableTypeName( SHARED( game->message ) ) : std::string();

	// what happened, in words
	std::string what;
	switch ( kind ) {
	case CRASH_KIND_EXCEPTION:
		what = Format( "The game crashed: %s (0x%08lX) in %s.", ExceptionName( record.ExceptionCode ), record.ExceptionCode,
			ModuleOffset( (unsigned long long)(ULONG_PTR)record.ExceptionAddress ).c_str() );
		if ( record.ExceptionCode == 0xC0000005 && record.NumberParameters >= 2 ) {
			what += Format( " It tried to %s address 0x%llx.", record.ExceptionInformation[0] == 1 ? "write to" : record.ExceptionInformation[0] == 8 ? "run code at" : "read",
				(unsigned long long)record.ExceptionInformation[1] );
		}
		if ( !message.empty() ) {
			what += "\n  " + message;
		}
		what += others;
		if ( !busyWith.empty() ) {
			what += "\n  It was working on: " + busyWith + ".";
		}
		break;
	case CRASH_KIND_FATAL:
		what = "The game stopped with an error:\n  " + message;
		break;
	case CRASH_KIND_FREEZE:
		what = Format( "The game froze: no new frame for %u seconds.", frozenSeconds );
		break;
	case CRASH_KIND_MANUAL:
		what = "You asked for this report. The game was running.";
		if ( !message.empty() ) {
			what += "\n  Your note: " + message;
		}
		break;
	default:
		if ( exitCode >= 0xC0000000 ) {
			what = Format( "The game ended without a chance to say why: %s (exit code 0x%08lX).", ExceptionName( exitCode ), exitCode );
		} else {
			what = Format( "The game ended without saying why, exit code %lu. Another program (or the Task Manager) may have closed it, or a library it uses did.", exitCode );
		}
		break;
	}
	finalMessage = what;

	std::string out = "DHEWM3 REPORT  " + Format( "%04d-%02d-%02d %02d:%02d:%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond ) + "\n\n";
	out += "WHAT HAPPENED\n  " + what + "\n\n";
	Report_Findings( out, events, apps );
	Report_Game( out );
	const std::string gpuNotes = SHARED( game->gpuNotes );
	if ( !gpuNotes.empty() ) {
		out += "WHAT THE GRAPHICS CARD REPORTED\n" + gpuNotes + "\n";
	}
	if ( !events.empty() ) {
		out += "WINDOWS EVENTS OF THE LAST 3 MINUTES\n";
		for ( size_t i = 0; i < events.size(); i++ ) {
			out += "  " + events[i] + "\n";
		}
		out += "\n";
	}
	Report_Computer( out );
	Report_Apps( out, apps );
	Report_Timeline( out );
	if ( !stacks.empty() ) {
		out += "CALL STACKS (newest call first)\n" + stacks;
	}
	Report_Recent( out, "LAST FILES OPENED\n", game->files, game->fileCount );
	Report_Recent( out, "LAST CONSOLE COMMANDS\n", game->commands, game->commandCount );
	out += "SETTINGS THAT OFTEN MATTER\n" + SHARED( game->notes ) + "\n";

	const std::string log = Report_Log();
	size_t from = log.size();
	for ( int lines = 0; from > 0 && lines <= 40; from-- ) {
		lines += log[from - 1] == '\n';
		if ( lines > 40 ) {
			break;
		}
	}
	out += "END OF THE LOG\n" + log.substr( from ) + "\n";

	int shots = 0;
	if ( !dir.empty() ) {
		std::string shotFiles;
		shots = Report_Shots( dir, shotFiles );
		files = shotFiles + files;
		if ( WriteWholeFile( dir + L"\\dhewm3log.txt", log.data(), log.size() ) ) {
			files += "  dhewm3log.txt   the log, up to the last line\n";
		}
		const std::string settings = Report_Settings();
		if ( !settings.empty() && WriteWholeFile( dir + L"\\settings.cfg", settings.data(), settings.size() ) ) {
			files += "  settings.cfg    the game's settings\n";
		}
	}
	out += "FILES IN THIS FOLDER\n" + files + "\nNothing was sent anywhere, this folder is the only copy.\n";

	bool ok = false;
	if ( !dir.empty() ) {
		ok = WriteWholeFile( dir + L"\\report.txt", out.data(), out.size() );
		std::string html = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>dhewm3 report</title><style>"
			"body{background:#161616;color:#ddd;font:14px/1.45 Consolas,monospace;margin:24px}img{max-width:32%;margin-right:1%}"
			"img:first-child{max-width:960px;width:100%;display:block;margin-bottom:12px}pre{overflow-x:auto}</style></head><body><div>";
		for ( int i = 0; i < shots; i++ ) {
			html += Format( "<img src=\"screen_%d.png\" alt=\"The game's picture before the report\">", i + 1 );
		}
		html += "</div><pre>" + Html( out ) + "</pre></body></html>\n";
		WriteWholeFile( dir + L"\\report.html", html.data(), html.size() );
		Report_DeleteOld( game->keep );
	}
	lstrcpynA( game->reportDir, ok ? Utf8( dir.c_str() ).c_str() : "", sizeof( game->reportDir ) );
	if ( alive && Suspend && Resume ) {
		Resume( gameProcess );
	}
	SetPriorityClass( GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS );
}

/*
====================
Report_Dialog
====================
*/
static void Report_Dialog( void ) {
	const std::string dir = SHARED( game->reportDir );
	if ( !game->dialog || dir.empty() ) {
		return;
	}
	const std::string text = finalMessage + "\n\nA full report was saved to:\n" + dir + "\n\nOpen it now?";
	if ( MessageBoxW( NULL, Wide( text.c_str() ).c_str(), L"dhewm3", MB_YESNO | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST ) == IDYES ) {
		ShellExecuteW( NULL, L"open", ( Wide( dir.c_str() ) + L"\\report.html" ).c_str(), NULL, NULL, SW_SHOWNORMAL );
	}
}

/*
====================
Watch_Run
====================
*/
static int Watch_Run( HANDLE request, HANDLE done ) {
	bool finalReport = false, showDialog = false;
	int freezes = 0;
	unsigned int frozenBeat = 0;		// the heartbeat a freeze was already reported for
	unsigned int lastLoop = GetTickCount(), lastSample = 0, lastModules = 0;

	for ( ;; ) {
		HANDLE waits[2] = { request, gameProcess };
		const DWORD result = WaitForMultipleObjects( 2, waits, FALSE, 500 );
		const unsigned int now = GetTickCount();

		if ( result == WAIT_OBJECT_0 ) {
			const crashKind_t kind = (crashKind_t)game->kind;
			if ( kind == CRASH_KIND_EXCEPTION || kind == CRASH_KIND_FATAL || kind == CRASH_KIND_MANUAL ) {
				if ( kind != CRASH_KIND_MANUAL ) {
					finalReport = true;
					showDialog = kind == CRASH_KIND_EXCEPTION;	// an error shows its own window
				}
				Report_Write( kind, 0, 0 );
			}
			SetEvent( done );
			lastLoop = GetTickCount();
			continue;
		}
		if ( result != WAIT_TIMEOUT ) {
			// the game is gone
			DWORD code = 0;
			GetExitCodeProcess( gameProcess, &code );
			const bool early = game->frameCount == 0 && code <= 1;		// --help and the like
			if ( game->enabled && !finalReport && !game->cleanExit && !early ) {
				Report_Write( CRASH_KIND_VANISHED, code, 0 );
				showDialog = true;
			}
			if ( showDialog ) {
				Report_Dialog();
			}
			return 0;
		}
		if ( !game->enabled ) {
			return 0;
		}

		if ( now - lastSample >= 2000 && !game->cleanExit ) {
			lastSample = now;
			Watch_Sample();
		}
		if ( now - lastModules >= 15000 ) {
			lastModules = now;
			Watch_Modules();
		}

		// a freeze; the computer sleeping or a debugger holding the game doesn't count
		const unsigned int beat = game->heartbeat;
		const unsigned int gap = now - lastLoop;
		lastLoop = now;
		BOOL debugged = FALSE;
		CheckRemoteDebuggerPresent( gameProcess, &debugged );
		static unsigned int slept = 0;
		if ( gap > 5000 || debugged ) {
			slept = now;
		}
		const int limit = game->freezeSeconds * ( game->loading ? 3 : 1 );
		if ( beat && limit > 0 && beat != frozenBeat && freezes < 3 && !finalReport && (int)( now - beat ) > limit * 1000
				&& ( !slept || (int)( now - slept ) > limit * 1000 ) ) {
			frozenBeat = beat;
			freezes++;
			Report_Write( CRASH_KIND_FREEZE, 0, ( now - beat ) / 1000 );
			lastLoop = GetTickCount();
		}
	}
}

/*
====================
Sys_CrashWatcherMain
====================
*/
bool Sys_CrashWatcherMain( void ) {
	int argc = 0;
	wchar_t **argv = CommandLineToArgvW( GetCommandLineW(), &argc );
	if ( !argv || argc != 7 || wcscmp( argv[1], WATCHER_ARGUMENT ) ) {
		if ( argv ) {
			LocalFree( argv );
		}
		return false;
	}
	HANDLE mapping = (HANDLE)(ULONG_PTR)_wcstoui64( argv[2], NULL, 10 );
	HANDLE request = (HANDLE)(ULONG_PTR)_wcstoui64( argv[3], NULL, 10 );
	HANDLE done = (HANDLE)(ULONG_PTR)_wcstoui64( argv[4], NULL, 10 );
	gameProcess = (HANDLE)(ULONG_PTR)_wcstoui64( argv[5], NULL, 10 );
	gamePid = wcstoul( argv[6], NULL, 10 );
	LocalFree( argv );
	SetErrorMode( SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX );
	game = (crashShared_t *)MapViewOfFile( mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof( crashShared_t ) );
	if ( game ) {
		Watch_Run( request, done );
	}
	return true;
}

