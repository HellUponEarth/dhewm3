/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Implementation of framework/MemorySystem.h; see that
// header for what each part is for and which functions are thread safe.

#include "sys/sys_sdl.h"

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/CmdArgs.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/JobSystem.h"
#include "framework/Atomics.h"
#include "sys/sys_public.h"

#include "framework/MemorySystem.h"

#include <stdlib.h>

idCVar com_frameMemoryMB( "com_frameMemoryMB", "32", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"size of each of the two frame memory arenas (Mem_FrameAlloc) in MB; read at startup. Requests beyond it still "
	"succeed through a slower fallback and are reported as frame memory overruns", 4, 1024 );
idCVar com_memBudgetWarnings( "com_memBudgetWarnings", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"print a warning (at most once per second per tag) when a memory tag goes over its budget or a fixed capacity list is full" );

/*
===============================================================================

	Tags

===============================================================================
*/

static const char *memTagNames[MEMTAG_COUNT] = {
	"misc",
	"frame",
	"pool",
	"jobs",
	"renderSnapshot",
	"renderer",
	"gpuUpload",
	"gpuTextures",
	"gpuGeometry",
	"gpuAccel",
	"gpuTransient",
	"streaming",
	"game",
	"physics",
	"anim",
	"sound",
	"fixedLists"
};

typedef struct {
	idAtomicInt64_t		size;
	idAtomicInt64_t		peak;
	idAtomicInt64_t		budget;
	idAtomicInt_t		overruns;			// since startup
	idAtomicInt_t		frameOverruns;		// since the last report
	double				lastReportMs;		// main thread only
} memTagStats_t;

static memTagStats_t	memTags[MEMTAG_COUNT];

/*
====================
Mem_TagName
====================
*/
const char *Mem_TagName( memTag_t tag ) {
	return ( tag >= 0 && tag < MEMTAG_COUNT ) ? memTagNames[tag] : "?";
}

/*
====================
Mem_TagOverrun
====================
*/
void Mem_TagOverrun( memTag_t tag ) {
	if ( tag < 0 || tag >= MEMTAG_COUNT ) {
		return;
	}
	ATOMIC_ADD( &memTags[tag].overruns, 1 );
	ATOMIC_ADD( &memTags[tag].frameOverruns, 1 );
}

/*
====================
Mem_TagAdd
====================
*/
void Mem_TagAdd( memTag_t tag, long long bytes ) {
	if ( tag < 0 || tag >= MEMTAG_COUNT || bytes == 0 ) {
		return;
	}
	memTagStats_t &t = memTags[tag];
	const long long before = ATOMIC_ADD64( &t.size, bytes );
	const long long after = before + bytes;
	// the peak is a statistic: a lost update between two threads only makes it a little low for a moment
	if ( after > ATOMIC_GET64( &t.peak ) ) {
		ATOMIC_SET64( &t.peak, after );
	}
	const long long budget = ATOMIC_GET64( &t.budget );
	if ( bytes > 0 && budget > 0 && after > budget && before <= budget ) {
		Mem_TagOverrun( tag );
	}
}

/*
====================
Mem_TagSize
====================
*/
long long Mem_TagSize( memTag_t tag ) {
	return ( tag >= 0 && tag < MEMTAG_COUNT ) ? ATOMIC_GET64( &memTags[tag].size ) : 0;
}

/*
====================
Mem_SetBudget
====================
*/
void Mem_SetBudget( memTag_t tag, long long bytes ) {
	if ( tag >= 0 && tag < MEMTAG_COUNT ) {
		ATOMIC_SET64( &memTags[tag].budget, bytes > 0 ? bytes : 0 );
	}
}

/*
===============================================================================

	Tagged aligned allocation (system allocator: thread safe)

===============================================================================
*/

typedef struct {
	void *				base;		// what malloc returned
	size_t				size;
	int					tag;
	int					magic;
} memTaggedHeader_t;

static const int MEM_TAGGED_MAGIC = 0x7a66e3d1;

/*
====================
Mem_AllocTagged
====================
*/
void *Mem_AllocTagged( size_t size, memTag_t tag, size_t alignment ) {
	if ( alignment < 16 ) {
		alignment = 16;
	}
	assert( ( alignment & ( alignment - 1 ) ) == 0 );
	const size_t total = size + alignment + sizeof( memTaggedHeader_t );
	void *base = malloc( total );
	if ( base == NULL ) {
		return NULL;
	}
	uintptr_t p = (uintptr_t)base + sizeof( memTaggedHeader_t );
	p = ( p + alignment - 1 ) & ~(uintptr_t)( alignment - 1 );
	memTaggedHeader_t *h = (memTaggedHeader_t *)p - 1;
	h->base = base;
	h->size = size;
	h->tag = tag;
	h->magic = MEM_TAGGED_MAGIC;
	Mem_TagAdd( tag, (long long)size );
	return (void *)p;
}

/*
====================
Mem_FreeTagged
====================
*/
void Mem_FreeTagged( void *ptr ) {
	if ( ptr == NULL ) {
		return;
	}
	memTaggedHeader_t *h = (memTaggedHeader_t *)ptr - 1;
	assert( h->magic == MEM_TAGGED_MAGIC );
	h->magic = 0;
	Mem_TagAdd( (memTag_t)h->tag, -(long long)h->size );
	free( h->base );
}

/*
===============================================================================

	Per-thread slots

	Main thread, job workers and registered engine threads have their own slot
	(idJobSystem::GetThreadIndex()). Any other thread shares one extra slot that
	is guarded by a spin lock, so it still works, just not lock-free.

===============================================================================
*/

static const int MEM_SHARED_SLOT = MAX_JOB_THREAD_SLOTS;
static const int MEM_NUM_SLOTS = MAX_JOB_THREAD_SLOTS + 1;
static idAtomicInt_t memSharedSlotLock;

/*
====================
Mem_EnterSlot
====================
*/
static int Mem_EnterSlot( void ) {
	const int index = jobSystem->GetThreadIndex();
	if ( index >= 0 && index < MAX_JOB_THREAD_SLOTS ) {
		return index;
	}
	while ( ATOMIC_ADD( &memSharedSlotLock, 1 ) != 0 ) {
		ATOMIC_ADD( &memSharedSlotLock, -1 );
		ATOMIC_PAUSE();
	}
	return MEM_SHARED_SLOT;
}

/*
====================
Mem_LeaveSlot
====================
*/
static void Mem_LeaveSlot( int slot ) {
	if ( slot == MEM_SHARED_SLOT ) {
		ATOMIC_ADD( &memSharedSlotLock, -1 );
	}
}

/*
===============================================================================

	Frame memory

	Each arena is one big block. Threads take 64 KB chunks from it with one atomic
	add and then bump a pointer in their chunk without any synchronization.

===============================================================================
*/

static const size_t FRAME_CHUNK_SIZE = 64 * 1024;

typedef struct frameOverflow_s {
	struct frameOverflow_s *next;
} frameOverflow_t;

typedef struct {
	byte *				base;
	size_t				size;
	idAtomicInt64_t		used;			// handed out to threads
	idAtomicPtr_t		overflow;		// frameOverflow_t list of fallback blocks, freed on reset
	byte *				cur[MEM_NUM_SLOTS];
	byte *				end[MEM_NUM_SLOTS];
} frameArena_t;

static frameArena_t		frameArenas[2];
static int				frameCurrent;
static bool				memSystemInitialized;
static bool				frameArenasTried;

/*
====================
Mem_FrameTake
====================
*/
static byte *Mem_FrameTake( frameArena_t &a, size_t bytes ) {
	const long long offset = ATOMIC_ADD64( &a.used, (long long)bytes );
	if ( (size_t)offset + bytes > a.size ) {
		return NULL;
	}
	return a.base + offset;
}

/*
====================
Mem_FrameAlloc
====================
*/
void *Mem_FrameAlloc( size_t size, size_t alignment ) {
	if ( alignment < 16 ) {
		alignment = 16;
	}
	// before the first frame the arenas don't exist yet: every request takes the fallback below
	frameArena_t &a = frameArenas[frameCurrent];
	const int slot = Mem_EnterSlot();
	byte *p = (byte *)( ( (uintptr_t)a.cur[slot] + alignment - 1 ) & ~(uintptr_t)( alignment - 1 ) );
	if ( a.cur[slot] == NULL || p + size > a.end[slot] ) {
		// new chunk; big requests get a chunk of their own size so the thread's chunk isn't wasted
		const size_t need = size + alignment;
		byte *chunk = NULL;
		if ( need > FRAME_CHUNK_SIZE / 4 ) {
			chunk = Mem_FrameTake( a, ( need + 15 ) & ~(size_t)15 );
			if ( chunk ) {
				p = (byte *)( ( (uintptr_t)chunk + alignment - 1 ) & ~(uintptr_t)( alignment - 1 ) );
				Mem_LeaveSlot( slot );
				return p;
			}
		} else {
			chunk = Mem_FrameTake( a, FRAME_CHUNK_SIZE );
			if ( chunk ) {
				a.cur[slot] = chunk;
				a.end[slot] = chunk + FRAME_CHUNK_SIZE;
				p = (byte *)( ( (uintptr_t)chunk + alignment - 1 ) & ~(uintptr_t)( alignment - 1 ) );
			}
		}
		if ( chunk == NULL ) {
			// arena exhausted: fall back to the system allocator, freed when the arena is reset
			Mem_LeaveSlot( slot );
			Mem_TagOverrun( MEMTAG_FRAME );
			byte *block = (byte *)Mem_AllocTagged( sizeof( frameOverflow_t ) + alignment + size, MEMTAG_FRAME, 16 );
			if ( block == NULL ) {
				return NULL;
			}
			frameOverflow_t *node = (frameOverflow_t *)block;
			void *head;
			do {
				head = ATOMIC_GET_PTR( &a.overflow );
				node->next = (frameOverflow_t *)head;
			} while ( !Atomic_CompareExchangePtr( &a.overflow, head, node ) );
			return (void *)( ( (uintptr_t)( block + sizeof( frameOverflow_t ) ) + alignment - 1 ) & ~(uintptr_t)( alignment - 1 ) );
		}
	}
	a.cur[slot] = p + size;
	Mem_LeaveSlot( slot );
	return p;
}

/*
====================
Mem_FrameIndex
====================
*/
int Mem_FrameIndex( void ) {
	return frameCurrent;
}

/*
====================
Mem_FrameReset
====================
*/
static void Mem_FrameReset( frameArena_t &a ) {
	ATOMIC_SET64( &a.used, 0 );
	for ( int i = 0; i < MEM_NUM_SLOTS; i++ ) {
		a.cur[i] = NULL;
		a.end[i] = NULL;
	}
	frameOverflow_t *node = (frameOverflow_t *)ATOMIC_EXCHANGE_PTR( &a.overflow, NULL );
	while ( node ) {
		frameOverflow_t *next = node->next;
		Mem_FreeTagged( node );
		node = next;
	}
}

/*
===============================================================================

	Small object pools

	64 KB pages aligned to 64 KB, so a block's page (and with it the owning slot
	and size class) is found by masking its address. A page belongs to the slot
	that created it. Blocks freed by their own slot go on a plain free list; blocks
	freed by another thread are pushed on the owner's lock-free "remote" list,
	which the owner takes over as a whole (exchange) when its own list is empty,
	so there's no ABA problem.

===============================================================================
*/

static const size_t POOL_PAGE_SIZE = 64 * 1024;
static const size_t POOL_PAGE_HEADER = 64;
static const int POOL_NUM_CLASSES = 12;
static const size_t poolClassSizes[POOL_NUM_CLASSES] = { 16, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024 };

typedef struct poolPage_s {
	struct poolPage_s *	nextPage;		// all pages, for shutdown
	int					slot;
	int					sizeClass;
} poolPage_t;

typedef struct poolBlock_s {
	struct poolBlock_s *next;
} poolBlock_t;

typedef struct {
	poolBlock_t *		freeList[POOL_NUM_CLASSES];
	byte *				cur[POOL_NUM_CLASSES];		// bump area of the newest page
	byte *				end[POOL_NUM_CLASSES];
	idAtomicPtr_t		remote[POOL_NUM_CLASSES];	// poolBlock_t freed by other threads
} poolSlot_t;

static poolSlot_t		poolSlots[MEM_NUM_SLOTS];
static idAtomicPtr_t	poolPages;		// poolPage_t list

/*
====================
Mem_PoolClass
====================
*/
static int Mem_PoolClass( size_t size ) {
	for ( int i = 0; i < POOL_NUM_CLASSES; i++ ) {
		if ( size <= poolClassSizes[i] ) {
			return i;
		}
	}
	return -1;
}

/*
====================
Mem_PoolAlloc
====================
*/
void *Mem_PoolAlloc( size_t size ) {
	const int cls = Mem_PoolClass( size ? size : 1 );
	if ( cls < 0 ) {
		return Mem_AllocTagged( size, MEMTAG_POOL, 16 );
	}
	const int slot = Mem_EnterSlot();
	poolSlot_t &ps = poolSlots[slot];
	poolBlock_t *b = ps.freeList[cls];
	if ( b == NULL ) {
		// take over everything other threads gave back
		b = (poolBlock_t *)ATOMIC_EXCHANGE_PTR( &ps.remote[cls], NULL );
	}
	if ( b != NULL ) {
		ps.freeList[cls] = b->next;
		Mem_LeaveSlot( slot );
		return b;
	}
	const size_t blockSize = poolClassSizes[cls];
	if ( ps.cur[cls] == NULL || ps.cur[cls] + blockSize > ps.end[cls] ) {
		byte *page = (byte *)Mem_AllocTagged( POOL_PAGE_SIZE, MEMTAG_POOL, POOL_PAGE_SIZE );
		if ( page == NULL ) {
			Mem_LeaveSlot( slot );
			return NULL;
		}
		poolPage_t *header = (poolPage_t *)page;
		header->slot = slot;
		header->sizeClass = cls;
		void *head;
		do {
			head = ATOMIC_GET_PTR( &poolPages );
			header->nextPage = (poolPage_t *)head;
		} while ( !Atomic_CompareExchangePtr( &poolPages, head, header ) );
		ps.cur[cls] = page + POOL_PAGE_HEADER;
		ps.end[cls] = page + POOL_PAGE_SIZE;
	}
	void *p = ps.cur[cls];
	ps.cur[cls] += blockSize;
	Mem_LeaveSlot( slot );
	return p;
}

/*
====================
Mem_PoolFree
====================
*/
void Mem_PoolFree( void *ptr, size_t size ) {
	if ( ptr == NULL ) {
		return;
	}
	const int cls = Mem_PoolClass( size ? size : 1 );
	if ( cls < 0 ) {
		Mem_FreeTagged( ptr );
		return;
	}
	poolPage_t *page = (poolPage_t *)( (uintptr_t)ptr & ~(uintptr_t)( POOL_PAGE_SIZE - 1 ) );
	assert( page->sizeClass == cls );
	poolBlock_t *b = (poolBlock_t *)ptr;

	const int slot = Mem_EnterSlot();
	if ( page->slot == slot ) {
		poolSlot_t &ps = poolSlots[slot];
		b->next = ps.freeList[page->sizeClass];
		ps.freeList[page->sizeClass] = b;
		Mem_LeaveSlot( slot );
		return;
	}
	Mem_LeaveSlot( slot );

	// another thread's page: hand the block back to its owner
	idAtomicPtr_t &remote = poolSlots[page->slot].remote[page->sizeClass];
	void *head;
	do {
		head = ATOMIC_GET_PTR( &remote );
		b->next = (poolBlock_t *)head;
	} while ( !Atomic_CompareExchangePtr( &remote, head, b ) );
}

/*
===============================================================================

	Frame, commands, init

===============================================================================
*/

/*
====================
Mem_FrameBegin
====================
*/
void Mem_FrameBegin( void ) {
	if ( !memSystemInitialized ) {
		return;
	}
	// allocated on the first frame, after the config files set com_frameMemoryMB
	if ( frameArenas[0].base == NULL && !frameArenasTried ) {
		frameArenasTried = true;
		const size_t arenaSize = (size_t)com_frameMemoryMB.GetInteger() * 1024 * 1024;
		for ( int i = 0; i < 2; i++ ) {
			// keep the fallback blocks handed out before the first frame: they are freed with their arena's reset
			ATOMIC_SET64( &frameArenas[i].used, 0 );
			memset( frameArenas[i].cur, 0, sizeof( frameArenas[i].cur ) );
			memset( frameArenas[i].end, 0, sizeof( frameArenas[i].end ) );
			frameArenas[i].base = (byte *)Mem_AllocTagged( arenaSize, MEMTAG_FRAME, 4096 );
			frameArenas[i].size = frameArenas[i].base ? arenaSize : 0;
		}
		if ( frameArenas[0].base == NULL || frameArenas[1].base == NULL ) {
			common->Warning( "Memory system: could not allocate the frame memory arenas (%d MB each)", com_frameMemoryMB.GetInteger() );
		}
	}
	// the arena that becomes current was last used two frames ago; with frame pipelining the renderer has
	// finished reading it by now (the main thread waits for the render thread once per frame)
	frameCurrent ^= 1;
	Mem_FrameReset( frameArenas[frameCurrent] );

	const double now = Sys_MillisecondsPrecise();
	for ( int i = 0; i < MEMTAG_COUNT; i++ ) {
		memTagStats_t &t = memTags[i];
		const int overruns = ATOMIC_GET( &t.frameOverruns );
		if ( overruns == 0 || now - t.lastReportMs < 1000.0 ) {
			continue;
		}
		ATOMIC_ADD( &t.frameOverruns, -overruns );
		t.lastReportMs = now;
		if ( com_memBudgetWarnings.GetBool() ) {
			const long long budget = ATOMIC_GET64( &t.budget );
			const double sizeMB = ATOMIC_GET64( &t.size ) / ( 1024.0 * 1024.0 );
			if ( budget > 0 ) {
				common->Warning( "memory tag '%s': %d overrun(s), now %.1f MB of a %.1f MB budget", memTagNames[i], overruns, sizeMB, budget / ( 1024.0 * 1024.0 ) );
			} else {
				common->Warning( "memory tag '%s': %d overrun(s) (arena or fixed list full), now %.1f MB", memTagNames[i], overruns, sizeMB );
			}
		}
	}
}

/*
====================
Mem_TagForName
====================
*/
static memTag_t Mem_TagForName( const char *name ) {
	for ( int i = 0; i < MEMTAG_COUNT; i++ ) {
		if ( idStr::Icmp( name, memTagNames[i] ) == 0 ) {
			return (memTag_t)i;
		}
	}
	return MEMTAG_COUNT;
}

/*
====================
Mem_Budgets_f
====================
*/
static void Mem_Budgets_f( const idCmdArgs &args ) {
	common->Printf( "%-16s %10s %10s %10s %9s\n", "tag", "MB", "peak MB", "budget MB", "overruns" );
	for ( int i = 0; i < MEMTAG_COUNT; i++ ) {
		memTagStats_t &t = memTags[i];
		const long long budget = ATOMIC_GET64( &t.budget );
		const long long size = ATOMIC_GET64( &t.size );
		common->Printf( "%s%-16s %10.2f %10.2f %10s %9d\n", ( budget > 0 && size > budget ) ? S_COLOR_RED : "",
			memTagNames[i], size / ( 1024.0 * 1024.0 ),
			ATOMIC_GET64( &t.peak ) / ( 1024.0 * 1024.0 ),
			budget > 0 ? va( "%.1f", budget / ( 1024.0 * 1024.0 ) ) : "-",
			ATOMIC_GET( &t.overruns ) );
	}
	frameArena_t &a = frameArenas[frameCurrent];
	common->Printf( "frame arena %d: %.2f of %.2f MB used this frame (64 KB chunks per thread)\n", frameCurrent,
		Min( (long long)a.size, ATOMIC_GET64( &a.used ) ) / ( 1024.0 * 1024.0 ), a.size / ( 1024.0 * 1024.0 ) );
}

/*
====================
Mem_Budget_f
====================
*/
static void Mem_Budget_f( const idCmdArgs &args ) {
	if ( args.Argc() != 3 ) {
		common->Printf( "usage: memBudget <tag> <MB>   (0 = no budget; memBudgets lists the tags)\n" );
		return;
	}
	const memTag_t tag = Mem_TagForName( args.Argv( 1 ) );
	if ( tag == MEMTAG_COUNT ) {
		common->Printf( "unknown memory tag '%s'\n", args.Argv( 1 ) );
		return;
	}
	Mem_SetBudget( tag, (long long)( atof( args.Argv( 2 ) ) * 1024.0 * 1024.0 ) );
}

/*
====================
Mem_BudgetCompletion
====================
*/
static void Mem_BudgetCompletion( const idCmdArgs &args, void( *callback )( const char *s ) ) {
	for ( int i = 0; i < MEMTAG_COUNT; i++ ) {
		callback( va( "%s %s", args.Argv( 0 ), memTagNames[i] ) );
	}
}

/*
====================
Mem_InitSystem
====================
*/
void Mem_InitSystem( void ) {
	if ( memSystemInitialized ) {
		return;
	}
	frameCurrent = 0;
	cmdSystem->AddCommand( "memBudgets", Mem_Budgets_f, CMD_FL_SYSTEM, "prints memory per system tag: size, peak, budget and overruns" );
	cmdSystem->AddCommand( "memBudget", Mem_Budget_f, CMD_FL_SYSTEM, "sets the budget of a memory tag in MB (0 = none)", Mem_BudgetCompletion );
	memSystemInitialized = true;
}

/*
====================
Mem_ShutdownSystem
====================
*/
void Mem_ShutdownSystem( void ) {
	if ( !memSystemInitialized ) {
		return;
	}
	cmdSystem->RemoveCommand( "memBudgets" );
	cmdSystem->RemoveCommand( "memBudget" );
	for ( int i = 0; i < 2; i++ ) {
		Mem_FrameReset( frameArenas[i] );
		Mem_FreeTagged( frameArenas[i].base );
		frameArenas[i].base = NULL;
		frameArenas[i].size = 0;
	}
	frameArenasTried = false;
	// pool pages: every pooled object must be gone by now
	poolPage_t *page = (poolPage_t *)ATOMIC_EXCHANGE_PTR( &poolPages, NULL );
	while ( page ) {
		poolPage_t *next = page->nextPage;
		Mem_FreeTagged( page );
		page = next;
	}
	memset( poolSlots, 0, sizeof( poolSlots ) );
	memSystemInitialized = false;
}

