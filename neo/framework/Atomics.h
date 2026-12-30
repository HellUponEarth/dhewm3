/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Small lock-free primitives shared by the job
// system and the memory system. The engine still builds as C++98 against SDL 1.2/2/3, so std::atomic can't be
// used; compiler intrinsics are used where available (inlined, and visible to thread sanitizers), SDL's
// atomics otherwise. Every operation is sequentially consistent: these guard rare hand-offs, not hot loops.

#ifndef __FRAMEWORK_ATOMICS_H__
#define __FRAMEWORK_ATOMICS_H__

#if defined( __GNUC__ ) || defined( __clang__ )

typedef struct { int value; }			idAtomicInt_t;
typedef struct { long long value; }		idAtomicInt64_t;
typedef struct { void *value; }			idAtomicPtr_t;

#define ATOMIC_GET( a )				__atomic_load_n( &(a)->value, __ATOMIC_SEQ_CST )
#define ATOMIC_SET( a, v )			__atomic_store_n( &(a)->value, (v), __ATOMIC_SEQ_CST )
// returns the value before the addition
#define ATOMIC_ADD( a, v )			__atomic_fetch_add( &(a)->value, (v), __ATOMIC_SEQ_CST )
#define ATOMIC_GET64( a )				__atomic_load_n( &(a)->value, __ATOMIC_SEQ_CST )
#define ATOMIC_SET64( a, v )			__atomic_store_n( &(a)->value, (long long)(v), __ATOMIC_SEQ_CST )
#define ATOMIC_ADD64( a, v )			__atomic_fetch_add( &(a)->value, (long long)(v), __ATOMIC_SEQ_CST )
#define ATOMIC_GET_PTR( p )			__atomic_load_n( &(p)->value, __ATOMIC_SEQ_CST )
#define ATOMIC_SET_PTR( p, v )			__atomic_store_n( &(p)->value, (void *)(v), __ATOMIC_SEQ_CST )
#define ATOMIC_EXCHANGE_PTR( p, v )	__atomic_exchange_n( &(p)->value, (void *)(v), __ATOMIC_SEQ_CST )
/*
====================
Atomic_CompareExchangePtr

	True if *p was 'expected' and is now 'desired'
====================
*/
static inline bool Atomic_CompareExchangePtr( idAtomicPtr_t *p, void *expected, void *desired ) {
	return __atomic_compare_exchange_n( &p->value, &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST );
}

#elif defined( _MSC_VER )

#include <intrin.h>
typedef struct { volatile long value; }			idAtomicInt_t;
typedef struct { volatile __int64 value; }		idAtomicInt64_t;
typedef struct { void * volatile value; }		idAtomicPtr_t;

#define ATOMIC_GET( a )				( (int)_InterlockedOr( &(a)->value, 0 ) )
#define ATOMIC_SET( a, v )			_InterlockedExchange( &(a)->value, (long)(v) )
#define ATOMIC_ADD( a, v )			( (int)_InterlockedExchangeAdd( &(a)->value, (long)(v) ) )
#define ATOMIC_GET64( a )				( (long long)_InterlockedOr64( &(a)->value, 0 ) )
#define ATOMIC_SET64( a, v )			_InterlockedExchange64( &(a)->value, (__int64)(v) )
#define ATOMIC_ADD64( a, v )			( (long long)_InterlockedExchangeAdd64( &(a)->value, (__int64)(v) ) )
#define ATOMIC_GET_PTR( p )			_InterlockedCompareExchangePointer( &(p)->value, NULL, NULL )
#define ATOMIC_SET_PTR( p, v )			_InterlockedExchangePointer( &(p)->value, (void *)(v) )
#define ATOMIC_EXCHANGE_PTR( p, v )	_InterlockedExchangePointer( &(p)->value, (void *)(v) )
/*
====================
Atomic_CompareExchangePtr
====================
*/
static __inline bool Atomic_CompareExchangePtr( idAtomicPtr_t *p, void *expected, void *desired ) {
	return _InterlockedCompareExchangePointer( &p->value, desired, expected ) == expected;
}

#else

#include "sys/sys_sdl.h"
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_AtomicInt	idAtomicInt_t;
typedef void *			idAtomicPtr_t;
#define ATOMIC_GET( a )				SDL_GetAtomicInt( a )
#define ATOMIC_SET( a, v )			SDL_SetAtomicInt( a, v )
#define ATOMIC_ADD( a, v )			SDL_AddAtomicInt( a, v )
#define ATOMIC_GET_PTR( p )			SDL_GetAtomicPointer( p )
#define ATOMIC_SET_PTR( p, v )			SDL_SetAtomicPointer( p, v )
static inline bool Atomic_CompareExchangePtr( idAtomicPtr_t *p, void *e, void *d ) { return SDL_CompareAndSwapAtomicPointer( p, e, d ); }
#else
typedef SDL_atomic_t	idAtomicInt_t;
typedef void *			idAtomicPtr_t;
#define ATOMIC_GET( a )				SDL_AtomicGet( a )
#define ATOMIC_SET( a, v )			SDL_AtomicSet( a, v )
#define ATOMIC_ADD( a, v )			SDL_AtomicAdd( a, v )
#define ATOMIC_GET_PTR( p )			SDL_AtomicGetPtr( p )
#define ATOMIC_SET_PTR( p, v )			SDL_AtomicSetPtr( p, v )
static inline bool Atomic_CompareExchangePtr( idAtomicPtr_t *p, void *e, void *d ) { return SDL_AtomicCASPtr( p, e, d ) == SDL_TRUE; }
#endif
static inline void *ATOMIC_EXCHANGE_PTR( idAtomicPtr_t *p, void *v ) {
	void *old;
	do { old = ATOMIC_GET_PTR( p ); } while ( !Atomic_CompareExchangePtr( p, old, v ) );
	return old;
}
// SDL has no 64 bit atomics: these counters are statistics, a lock-free 64 bit add isn't needed for correctness
typedef struct { volatile long long value; } idAtomicInt64_t;
#define ATOMIC_GET64( a )				( (a)->value )
#define ATOMIC_SET64( a, v )			( (a)->value = (v) )
static inline long long ATOMIC_ADD64( idAtomicInt64_t *a, long long v ) { const long long old = a->value; a->value += v; return old; }

#endif

// spin hint for short busy waits
#if defined( __i386__ ) || defined( __x86_64__ ) || defined( _M_IX86 ) || defined( _M_X64 )
	#include <emmintrin.h>
	#define ATOMIC_PAUSE()	_mm_pause()
#else
	#define ATOMIC_PAUSE()
#endif


#endif /* !__FRAMEWORK_ATOMICS_H__ */
