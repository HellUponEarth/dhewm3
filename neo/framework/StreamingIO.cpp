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
// In play one I/O thread serves every streaming system: the reads are large and sequential (a texture's mip levels
// are contiguous in its cache file), and more threads would take time from the frame. A level load opens thousands
// of small files, and there the drive's answer to each is what takes long, not the data. A solid state drive answers
// many questions at once, so fs_readThreads threads ask. A hard disk has to move its head for each, and with many
// at once it moves back and forth between them: it gets two threads, one reads while the other unpacks.
//
// The requests live in a fixed table (no allocation per read); a thread takes the highest priority queued request.
// With nothing queued it reads files ahead (StreamIO_ReadAhead).
// Without threads (dedicated server, old SDL) StreamIO_Status() reads a queued request on the spot.

#include <deque>
#include <string>
#include <unordered_set>

#include "sys/sdl_threads.h"

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "idlib/LangDict.h"
#include "idlib/Lexer.h"
#include "framework/CrashReport.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/EngineCore.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/StreamingIO.h"

#if !defined( ID_DEDICATED ) && ID_SDL_THREADS
	#define SIO_HAVE_THREADS 1
#else
	#define SIO_HAVE_THREADS 0
#endif

idCVar fs_readThreads( "fs_readThreads", "0", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"threads that read files while a level loads: 0 = by the drive and the processor (two for a hard disk), 1 = the game reads "
	"every file itself when it needs it, one after the other", 0, 16 );

const int MAX_READ_THREADS = 16;
const int MAX_AHEAD_MB = 1536;		// read ahead per level: more would push the first files out of memory again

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

typedef struct {
	std::string			first, second;	// second only if there is no first
} aheadFile_t;

static struct {
	bool				initialized;
	int					limit;			// threads that may read at the same time
	int					reading;		// threads that do
	int					hold;			// StreamIO_Hold() calls
#if SIO_HAVE_THREADS
	SDL_Thread *		threads[MAX_READ_THREADS];
	int					numThreads;
	sdlMutex_t *		lock;
	sdlCond_t *			wake;			// the I/O threads wait for queued requests or quit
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
	int					aheadFiles;		// since StreamIO_BeginLevelLoad()
	double				aheadMB;
	double				waitMsec;		// the main thread in StreamIO_Wait()
} sio;

static std::deque<aheadFile_t>			aheadFiles;		// guarded by sio.lock
static std::unordered_set<std::string>	aheadNames;		// main thread: asked for in this level
static std::unordered_set<std::string>	aheadBefore;	// main thread: in the last one, what it had is still loaded
static thread_local bool				readingAhead;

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

	Any thread, without the lock: only the thread that set STREAMIO_READING touches the request
====================
*/
static bool StreamIO_DoRead( const streamIORequest_t &r, double &msec ) {
	const double start = Sys_MillisecondsPrecise();
	bool ok = ( r.file || r.reader ) && r.offset >= 0 && r.length >= 0;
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
	EngineCore_SetPrintQueueThread( true );		// a fatal error of the file system is raised by the main thread
	SDL_LockMutex( sio.lock );
	while ( !sio.quit ) {
		const bool mayRead = !sio.hold && sio.reading < sio.limit;
		const int slot = mayRead ? StreamIO_TakeQueued() : -1;
		if ( slot < 0 && ( !mayRead || aheadFiles.empty() ) ) {
			SDL_COND_WAIT( sio.wake, sio.lock );
			continue;
		}
		sio.reading++;
		if ( slot >= 0 ) {
			streamIORequest_t &r = sio.requests[slot];
			r.status = STREAMIO_READING;
			SDL_UnlockMutex( sio.lock );

			double msec = 0.0;
			bool ok = false;
			try {
				ok = StreamIO_DoRead( r, msec );
			} catch ( const idException & ) {
			}

			SDL_LockMutex( sio.lock );
			StreamIO_Finish( r, ok, msec );
		} else {
			const aheadFile_t file = aheadFiles.front();
			aheadFiles.pop_front();
			SDL_UnlockMutex( sio.lock );

			int size = -1;
			readingAhead = true;
			try {
				size = FileSystem_ReadThrough( file.first.c_str() );
				if ( size < 0 && !file.second.empty() ) {
					size = FileSystem_ReadThrough( file.second.c_str() );
				}
			} catch ( const idException & ) {
			}
			readingAhead = false;

			SDL_LockMutex( sio.lock );
			if ( size >= 0 ) {
				sio.aheadFiles++;
				sio.aheadMB += size / ( 1024.0 * 1024.0 );
				if ( sio.aheadMB > MAX_AHEAD_MB ) {
					aheadFiles.clear();
				}
			}
		}
		sio.reading--;
		SDL_COND_BROADCAST( sio.done );
		SDL_COND_BROADCAST( sio.wake );		// one that waited for its turn
	}
	SDL_UnlockMutex( sio.lock );
	return 0;
}

/*
====================
StreamIO_StartThreads
====================
*/
static void StreamIO_StartThreads( int count ) {
	while ( sio.numThreads < Min( count, MAX_READ_THREADS ) ) {
		// reads need little stack; SDL's default (or the platform's) is plenty
		SDL_Thread *thread = SDL_CreateThread( StreamIO_Thread, "streamIO", NULL );
		if ( !thread ) {
			break;
		}
		sio.threads[sio.numThreads++] = thread;
	}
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
	sio.limit = 1;
#if SIO_HAVE_THREADS
	EngineCore_InitPrintQueue();
	sio.lock = SDL_CreateMutex();
	sio.wake = SDL_COND_CREATE();
	sio.done = SDL_COND_CREATE();
	if ( sio.lock && sio.wake && sio.done ) {
		StreamIO_StartThreads( 1 );
	}
	if ( !sio.numThreads ) {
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
	if ( sio.numThreads ) {
		SDL_LockMutex( sio.lock );
		sio.quit = true;
		SDL_COND_BROADCAST( sio.wake );
		SDL_UnlockMutex( sio.lock );
		for ( int i = 0; i < sio.numThreads; i++ ) {
			SDL_WaitThread( sio.threads[i], NULL );	// finishes the read in progress first
		}
		sio.numThreads = 0;
	}
#endif
	aheadFiles.clear();
	aheadNames.clear();
	aheadBefore.clear();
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
	if ( !sio.initialized || ( !file && !reader ) || offset < 0 || length < 0 || ( length > 0 && !dest && !reader ) ) {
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
		if ( sio.numThreads ) {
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
	const bool threaded = sio.numThreads > 0;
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
StreamIO_Wait
====================
*/
streamIOStatus_t StreamIO_Wait( int handle ) {
	const double start = Sys_MillisecondsPrecise();
	StreamIO_Lock();
	streamIORequest_t *r = StreamIO_Find( handle );
	if ( !r ) {
		StreamIO_Unlock();
		return STREAMIO_NONE;
	}
	if ( r->status == STREAMIO_QUEUED ) {
		r->status = STREAMIO_READING;
		StreamIO_Unlock();
		double msec = 0.0;
		const bool ok = StreamIO_DoRead( *r, msec );
		StreamIO_Lock();
		StreamIO_Finish( *r, ok, msec );
	}
#if SIO_HAVE_THREADS
	while ( r->status == STREAMIO_READING && sio.done ) {
		SDL_COND_WAIT( sio.done, sio.lock );
	}
#endif
	const streamIOStatus_t status = r->status;
	sio.waitMsec += Sys_MillisecondsPrecise() - start;
	StreamIO_Unlock();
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

/*
================================================================================================

	Level loads

================================================================================================
*/

/*
====================
StreamIO_Hold
====================
*/
void StreamIO_Hold( bool hold ) {
#if SIO_HAVE_THREADS
	if ( !sio.lock ) {
		return;
	}
	SDL_LockMutex( sio.lock );
	sio.hold += hold ? 1 : -1;
	while ( hold && sio.reading > 0 ) {
		SDL_COND_WAIT( sio.done, sio.lock );
	}
	SDL_COND_BROADCAST( sio.wake );
	SDL_UnlockMutex( sio.lock );
#endif
}

/*
====================
StreamIO_IsReadingAhead
====================
*/
bool StreamIO_IsReadingAhead( void ) {
	return readingAhead;
}

/*
====================
StreamIO_ReadsInParallel
====================
*/
bool StreamIO_ReadsInParallel( void ) {
	return sio.limit > 1;
}

/*
====================
StreamIO_ReadAhead
====================
*/
void StreamIO_ReadAhead( const char *first, const char *second ) {
#if SIO_HAVE_THREADS
	if ( !StreamIO_ReadsInParallel() || !aheadNames.insert( first ).second || aheadBefore.count( first ) ) {
		return;
	}
	aheadFile_t file;
	file.first = first;
	file.second = second ? second : "";
	SDL_LockMutex( sio.lock );
	if ( sio.aheadMB <= MAX_AHEAD_MB ) {
		aheadFiles.push_back( file );
		SDL_COND_BROADCAST( sio.wake );
	}
	SDL_UnlockMutex( sio.lock );
#endif
}

/*
====================
StreamIO_StopReadingAhead
====================
*/
void StreamIO_StopReadingAhead( void ) {
	StreamIO_Lock();
	aheadFiles.clear();
	StreamIO_Unlock();
}

#if SIO_HAVE_THREADS
/*
====================
StreamIO_CountThreads
====================
*/
static int StreamIO_CountThreads( bool &hardDisk ) {
	if ( fs_readThreads.GetInteger() > 0 ) {
		return fs_readThreads.GetInteger();
	}
	// the game's files are in the one folder, the image cache is in the other
	static const char *folders[] = { "fs_basepath", "fs_savepath", "fs_cdpath" };
	for ( int i = 0; i < 3 && !hardDisk; i++ ) {
		const char *path = cvarSystem->GetCVarString( folders[i] );
		hardDisk = path[0] && Sys_IsOnHardDisk( path );
	}
	return hardDisk ? 2 : idMath::ClampInt( 4, 12, SDL_GetCPUCount() - 1 );
}
#endif

// The files of a level that can be told from its .map: the models of its entities, and those and the animations of the
// monsters, weapons and things that these are or carry. Only the text of the declarations is read, nothing is parsed or
// loaded earlier than before. A name too many costs a read, one too few is read when it is needed.
class idLevelFiles {
public:
	void				AddMap( const char *text, int length );

private:
	void				AddValue( idStr &key, idStr &value );
	void				AddDecl( declType_t type, const char *name );

	std::unordered_set<std::string>	decls;
};

/*
====================
idLevelFiles::AddValue
====================
*/
void idLevelFiles::AddValue( idStr &key, idStr &value ) {
	if ( !value.Icmpn( "models/", 7 ) ) {
		static const char *extensions[] = { ".lwo", ".ase", ".md5mesh", ".md5anim" };
		for ( int i = 0; i < 4; i++ ) {
			if ( value.CheckExtension( extensions[i] ) ) {
				StreamIO_ReadAhead( value );
			}
		}
		return;
	}
	const bool other = !key.Icmpn( "def_", 4 ) || !key.Icmp( "inherit" );
	if ( other || !key.Icmp( "classname" ) ) {
		AddDecl( DECL_ENTITYDEF, value );
	}
	if ( other || !key.Icmpn( "model", 5 ) ) {
		AddDecl( DECL_MODELDEF, value );
	}
}

/*
====================
idLevelFiles::AddDecl
====================
*/
void idLevelFiles::AddDecl( declType_t type, const char *name ) {
	if ( !name[0] || !decls.insert( ( type == DECL_ENTITYDEF ? "e " : "m " ) + std::string( name ) ).second ) {
		return;
	}
	const idDecl *decl = declManager->FindDeclWithoutParsing( type, name, false );
	if ( !decl ) {
		return;
	}
	std::string text( decl->GetTextLength() + 1, '\0' );
	decl->GetText( &text[0] );
	idLexer src( text.c_str(), decl->GetTextLength(), name, LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT
		| LEXFL_ALLOWPATHNAMES | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT );
	idToken token;
	idStr last;
	while ( src.ReadToken( &token ) ) {
		AddValue( last, token );
		last = token;
	}
}

/*
====================
idLevelFiles::AddMap

	Lines of "key" "value"; the brushes and patches between them are skipped, they are most of the file.
====================
*/
void idLevelFiles::AddMap( const char *text, int length ) {
	const char *end = text + length;
	for ( const char *line = text; line < end; ) {
		const char *next = (const char *)memchr( line, '\n', end - line );
		next = next ? next + 1 : end;
		while ( line < next && ( *line == ' ' || *line == '\t' ) ) {
			line++;
		}
		if ( *line == '"' ) {
			const char *quotes[4];
			int num = 0;
			for ( const char *s = line; s < next && num < 4; s++ ) {
				if ( *s == '"' ) {
					quotes[num++] = s;
				}
			}
			if ( num == 4 ) {
				idStr key, value;
				key.Append( quotes[0] + 1, (int)( quotes[1] - quotes[0] ) - 1 );
				value.Append( quotes[2] + 1, (int)( quotes[3] - quotes[2] ) - 1 );
				AddValue( key, value );
			}
		}
		line = next;
	}
}

/*
====================
StreamIO_BeginLevelLoad
====================
*/
void StreamIO_BeginLevelLoad( const char *mapName ) {
	StreamIO_StopReadingAhead();
	aheadBefore.swap( aheadNames );
	aheadNames.clear();
	bool hardDisk = false;
	StreamIO_Lock();
#if SIO_HAVE_THREADS
	if ( sio.numThreads ) {
		const int threads = StreamIO_CountThreads( hardDisk );
		StreamIO_StartThreads( threads );
		sio.limit = Min( threads, sio.numThreads );
	}
#endif
	sio.aheadFiles = 0;
	sio.aheadMB = sio.waitMsec = 0.0;
	StreamIO_Unlock();
	if ( !StreamIO_ReadsInParallel() ) {
		return;
	}
	common->Printf( "Reading files with %d threads%s\n", sio.limit, hardDisk ? " (hard disk)" : "" );

	const idStr map = mapName;
	StreamIO_ReadAhead( map + ".proc" );
	StreamIO_ReadAhead( map + ".cm" );
	StreamIO_ReadAhead( map + ".aas48" );
	StreamIO_ReadAhead( map + ".aas96" );
	StreamIO_ReadAhead( map + ".aas_mancubus" );

	char *text;
	const int length = fileSystem->ReadFile( map + ".map", (void **)&text );
	if ( length > 0 ) {
		idLevelFiles files;
		files.AddMap( text, length );
		fileSystem->FreeFile( text );
	}
}

/*
====================
StreamIO_EndLevelLoad
====================
*/
void StreamIO_EndLevelLoad( void ) {
	if ( !StreamIO_ReadsInParallel() ) {
		return;
	}
	StreamIO_StopReadingAhead();
	StreamIO_Lock();
	sio.limit = 1;
	const int files = sio.aheadFiles;
	const double megabytes = sio.aheadMB, waited = sio.waitMsec;
	StreamIO_Unlock();
	common->Printf( "%d files read ahead (%.0f MB), %.1f seconds waited for the other reads\n", files, megabytes, waited * 0.001 );
}
