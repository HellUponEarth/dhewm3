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

// Code Modification - Engine Core Atomics: Whole file is new. Small lock-free primitives shared by the job
// system and the memory system. The engine still builds as C++98 against SDL 1.2/2/3, so std::atomic can't be
// used; compiler intrinsics are used where available (inlined, and visible to thread sanitizers), SDL's
// atomics otherwise. Every operation is sequentially consistent: these guard rare hand-offs, not hot loops.

#ifndef __FRAMEWORK_ATOMICS_H__
#define __FRAMEWORK_ATOMICS_H__

#if defined( __GNUC__ ) || defined( __clang__ )

typedef struct { int value; }			idAtomicInt_t;
typedef struct { long long value; }		idAtomicInt64_t;
typedef struct { void *value; }			idAtomicPtr_t;

#define idAtomic_Get( a )				__atomic_load_n( &(a)->value, __ATOMIC_SEQ_CST )
#define idAtomic_Set( a, v )			__atomic_store_n( &(a)->value, (v), __ATOMIC_SEQ_CST )
// returns the value before the addition
#define idAtomic_Add( a, v )			__atomic_fetch_add( &(a)->value, (v), __ATOMIC_SEQ_CST )
#define idAtomic_Get64( a )				__atomic_load_n( &(a)->value, __ATOMIC_SEQ_CST )
#define idAtomic_Set64( a, v )			__atomic_store_n( &(a)->value, (long long)(v), __ATOMIC_SEQ_CST )
#define idAtomic_Add64( a, v )			__atomic_fetch_add( &(a)->value, (long long)(v), __ATOMIC_SEQ_CST )
#define idAtomic_GetPtr( p )			__atomic_load_n( &(p)->value, __ATOMIC_SEQ_CST )
#define idAtomic_SetPtr( p, v )			__atomic_store_n( &(p)->value, (void *)(v), __ATOMIC_SEQ_CST )
#define idAtomic_ExchangePtr( p, v )	__atomic_exchange_n( &(p)->value, (void *)(v), __ATOMIC_SEQ_CST )
// true if *p was 'expected' and is now 'desired'
static inline bool idAtomic_CASPtr( idAtomicPtr_t *p, void *expected, void *desired ) {
	return __atomic_compare_exchange_n( &p->value, &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST );
}

#elif defined( _MSC_VER )

#include <intrin.h>
typedef struct { volatile long value; }			idAtomicInt_t;
typedef struct { volatile __int64 value; }		idAtomicInt64_t;
typedef struct { void * volatile value; }		idAtomicPtr_t;

#define idAtomic_Get( a )				( (int)_InterlockedOr( &(a)->value, 0 ) )
#define idAtomic_Set( a, v )			_InterlockedExchange( &(a)->value, (long)(v) )
#define idAtomic_Add( a, v )			( (int)_InterlockedExchangeAdd( &(a)->value, (long)(v) ) )
#define idAtomic_Get64( a )				( (long long)_InterlockedOr64( &(a)->value, 0 ) )
#define idAtomic_Set64( a, v )			_InterlockedExchange64( &(a)->value, (__int64)(v) )
#define idAtomic_Add64( a, v )			( (long long)_InterlockedExchangeAdd64( &(a)->value, (__int64)(v) ) )
#define idAtomic_GetPtr( p )			_InterlockedCompareExchangePointer( &(p)->value, NULL, NULL )
#define idAtomic_SetPtr( p, v )			_InterlockedExchangePointer( &(p)->value, (void *)(v) )
#define idAtomic_ExchangePtr( p, v )	_InterlockedExchangePointer( &(p)->value, (void *)(v) )
static __inline bool idAtomic_CASPtr( idAtomicPtr_t *p, void *expected, void *desired ) {
	return _InterlockedCompareExchangePointer( &p->value, desired, expected ) == expected;
}

#else

#include "sys/sys_sdl.h"
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_AtomicInt	idAtomicInt_t;
typedef void *			idAtomicPtr_t;
#define idAtomic_Get( a )				SDL_GetAtomicInt( a )
#define idAtomic_Set( a, v )			SDL_SetAtomicInt( a, v )
#define idAtomic_Add( a, v )			SDL_AddAtomicInt( a, v )
#define idAtomic_GetPtr( p )			SDL_GetAtomicPointer( p )
#define idAtomic_SetPtr( p, v )			SDL_SetAtomicPointer( p, v )
static inline bool idAtomic_CASPtr( idAtomicPtr_t *p, void *e, void *d ) { return SDL_CompareAndSwapAtomicPointer( p, e, d ); }
#else
typedef SDL_atomic_t	idAtomicInt_t;
typedef void *			idAtomicPtr_t;
#define idAtomic_Get( a )				SDL_AtomicGet( a )
#define idAtomic_Set( a, v )			SDL_AtomicSet( a, v )
#define idAtomic_Add( a, v )			SDL_AtomicAdd( a, v )
#define idAtomic_GetPtr( p )			SDL_AtomicGetPtr( p )
#define idAtomic_SetPtr( p, v )			SDL_AtomicSetPtr( p, v )
static inline bool idAtomic_CASPtr( idAtomicPtr_t *p, void *e, void *d ) { return SDL_AtomicCASPtr( p, e, d ) == SDL_TRUE; }
#endif
static inline void *idAtomic_ExchangePtr( idAtomicPtr_t *p, void *v ) {
	void *old;
	do { old = idAtomic_GetPtr( p ); } while ( !idAtomic_CASPtr( p, old, v ) );
	return old;
}
// SDL has no 64 bit atomics: these counters are statistics, a lock-free 64 bit add isn't needed for correctness
typedef struct { volatile long long value; } idAtomicInt64_t;
#define idAtomic_Get64( a )				( (a)->value )
#define idAtomic_Set64( a, v )			( (a)->value = (v) )
static inline long long idAtomic_Add64( idAtomicInt64_t *a, long long v ) { const long long old = a->value; a->value += v; return old; }

#endif

// spin hint for short busy waits
#if defined( __i386__ ) || defined( __x86_64__ ) || defined( _M_IX86 ) || defined( _M_X64 )
	#include <emmintrin.h>
	#define idAtomic_Pause()	_mm_pause()
#else
	#define idAtomic_Pause()
#endif

// End of Code Modification - Engine Core Atomics

#endif /* !__FRAMEWORK_ATOMICS_H__ */
