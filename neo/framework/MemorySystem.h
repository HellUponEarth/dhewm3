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

// Code Modification - Memory System: Whole file is new. Tagged allocations with per-system budgets, per-thread
// frame (linear) allocators, per-thread small object pools and fixed capacity arrays sized at startup.

#ifndef __FRAMEWORK_MEMORYSYSTEM_H__
#define __FRAMEWORK_MEMORYSYSTEM_H__

#include <new>

/*
===============================================================================

	Memory system

	Doom 3's idHeap (Mem_Alloc) is a fine general purpose allocator for the main
	thread, but it isn't thread safe and nothing says which system owns how much.
	The frame loop of a modern engine avoids general purpose allocation altogether:

	- Tags: every allocation of this system is tagged with the system that owns it
	  (MEMTAG_*). Each tag has a current size, a peak and a budget; going over the
	  budget is counted and reported once per second, and `memBudgets` prints the
	  table. Engine systems that allocate elsewhere (the renderer's GPU heaps, the
	  streaming pools) report their sizes with Mem_TagAdd() so one table shows all.
	  Budgets are set with `memBudget <tag> <MB>` (0 = no budget).

	- Frame memory (Mem_FrameAlloc): a linear allocator that is reset at the start
	  of every frame. Every thread bumps a pointer in its own chunk, so jobs can
	  allocate without locks and nothing is ever freed one by one. There are two
	  frames (double buffering): with frame pipelining the renderer still reads
	  frame n while the game fills frame n+1. Memory from Mem_FrameAlloc() is valid
	  until the second Mem_FrameBegin() after it (one full frame of latency).

	- Small object pools (Mem_PoolAlloc / Mem_PoolFree): size classes 16 to 1024
	  bytes in 64 KB pages. Each thread allocates from its own pages without locks;
	  a block freed by another thread goes back to its owner through a lock-free
	  list. For short lived, frequently created objects used by jobs.

	- idFixedList<T>: a list whose capacity is set once (at startup or level load)
	  and never grows. Append() fails (and counts an overrun for its tag) when it
	  is full instead of reallocating in the frame loop, like the hard limits of
	  idTech's renderer (lights, decals, IDs per grid cell).

	- Mem_AllocTagged / Mem_FreeTagged: thread safe aligned allocation for big,
	  long lived blocks (pools, heaps that an engine system divides itself).

	All functions here are thread safe except Mem_FrameBegin(), Mem_SetBudget()
	and Mem_InitSystem() / Mem_ShutdownSystem(), which the main thread calls.

===============================================================================
*/

typedef enum {
	MEMTAG_MISC,
	MEMTAG_FRAME,				// frame memory arenas
	MEMTAG_POOL,				// small object pool pages
	MEMTAG_JOBS,
	MEMTAG_RENDER_SNAPSHOT,		// state copied for the renderer at the end of a frame
	MEMTAG_RENDERER,			// CPU side renderer data
	MEMTAG_GPU_UPLOAD,			// upload rings (reported by the renderer)
	MEMTAG_GPU_TEXTURES,		// reported by the renderer
	MEMTAG_GPU_GEOMETRY,		// reported by the renderer
	MEMTAG_GPU_ACCEL,			// BLAS / TLAS (reported by the renderer)
	MEMTAG_GPU_TRANSIENT,		// frame graph transient targets (reported by the renderer)
	MEMTAG_STREAMING,			// streaming I/O buffers and resident pools
	MEMTAG_GAME,
	MEMTAG_PHYSICS,
	MEMTAG_ANIM,
	MEMTAG_SOUND,
	MEMTAG_FIXED_LISTS,			// idFixedList storage
	MEMTAG_COUNT
} memTag_t;

// engine only, main thread
void			Mem_InitSystem( void );
void			Mem_ShutdownSystem( void );
// main thread, at the start of a frame while no job runs: makes the older of the two frame arenas current
// and resets it, and reports budget overruns of the last frame
void			Mem_FrameBegin( void );

// tags
const char *	Mem_TagName( memTag_t tag );
void			Mem_TagAdd( memTag_t tag, long long bytes );	// negative to subtract
long long		Mem_TagSize( memTag_t tag );
void			Mem_TagOverrun( memTag_t tag );					// count a failed fixed capacity request
void			Mem_SetBudget( memTag_t tag, long long bytes );	// 0 = unlimited

// thread safe aligned allocation (alignment: power of two, at most 4096), tagged; NULL on failure
void *			Mem_AllocTagged( size_t size, memTag_t tag, size_t alignment = 16 );
void			Mem_FreeTagged( void *ptr );

// frame memory: any thread, no locks, no free; valid until the second Mem_FrameBegin() after the call.
// Returns NULL only when the arena and the fallback are both exhausted.
void *			Mem_FrameAlloc( size_t size, size_t alignment = 16 );
// index (0 or 1) of the current frame arena, so double buffered data can follow it
int				Mem_FrameIndex( void );

// small object pools: any thread, no locks; sizes above MEM_POOL_MAX_SIZE go to Mem_AllocTagged
const size_t	MEM_POOL_MAX_SIZE = 1024;
void *			Mem_PoolAlloc( size_t size );
void			Mem_PoolFree( void *ptr, size_t size );		// the same size that was allocated

/*
===============================================================================

	idFixedList<T>

	Capacity fixed by Init(); storage tagged. Never reallocates, so pointers to
	its elements stay valid. Elements are constructed in place on Append() and
	destroyed on Clear() / RemoveIndexFast() / Shutdown().

===============================================================================
*/

template< class T >
class idFixedList {
public:
					idFixedList( void ) : list( NULL ), num( 0 ), capacity( 0 ), tag( MEMTAG_FIXED_LISTS ) {}
					~idFixedList( void ) { Shutdown(); }

	// allocates room for exactly 'capacity' elements; call again to resize (drops the contents)
	void			Init( int capacity_, memTag_t tag_ = MEMTAG_FIXED_LISTS ) {
		Shutdown();
		tag = tag_;
		if ( capacity_ > 0 ) {
			list = (T *)Mem_AllocTagged( sizeof( T ) * capacity_, tag, sizeof( T ) >= 16 ? 16 : 8 );
			capacity = list ? capacity_ : 0;
		}
	}
	void			Shutdown( void ) {
		Clear();
		if ( list ) {
			Mem_FreeTagged( list );
			list = NULL;
		}
		capacity = 0;
	}
	void			Clear( void ) {
		for ( int i = 0; i < num; i++ ) {
			list[i].~T();
		}
		num = 0;
	}

	// NULL (and an overrun counted for the tag) when full
	T *				Alloc( void ) {
		if ( num >= capacity ) {
			Mem_TagOverrun( tag );
			return NULL;
		}
		return new ( &list[num++] ) T();
	}
	// false (and an overrun counted for the tag) when full
	bool			Append( const T &value ) {
		if ( num >= capacity ) {
			Mem_TagOverrun( tag );
			return false;
		}
		new ( &list[num++] ) T( value );
		return true;
	}
	void			RemoveIndexFast( int index ) {
		assert( index >= 0 && index < num );
		list[index].~T();
		num--;
		if ( index != num ) {
			new ( &list[index] ) T( list[num] );
			list[num].~T();
		}
	}

	int				Num( void ) const { return num; }
	int				Capacity( void ) const { return capacity; }
	bool			IsFull( void ) const { return num >= capacity; }
	T *				Ptr( void ) { return list; }
	const T *		Ptr( void ) const { return list; }
	T &				operator[]( int index ) { assert( index >= 0 && index < num ); return list[index]; }
	const T &		operator[]( int index ) const { assert( index >= 0 && index < num ); return list[index]; }

private:
					idFixedList( const idFixedList & );
	void			operator=( const idFixedList & );

	T *				list;
	int				num;
	int				capacity;
	memTag_t		tag;
};

// End of Code Modification - Memory System

#endif /* !__FRAMEWORK_MEMORYSYSTEM_H__ */
