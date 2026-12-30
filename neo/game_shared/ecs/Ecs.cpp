/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See ecs/Ecs.h.

#include <chrono>

#include "sys/platform.h"
#include "framework/JobSystem.h"

#include "Game_local.h"
#include "ecs/Ecs.h"
#include "ecs/AISystems.h"

idEcsPoolBase *	idEcsPoolBase::first = NULL;

idEcs			ecs;

/*
====================
idEcsPoolBase::idEcsPoolBase
====================
*/
idEcsPoolBase::idEcsPoolBase( const char *poolName ) {
	name = poolName;
	owners.SetGranularity( 64 );
	for ( int i = 0; i < MAX_GENTITIES; i++ ) {
		slots[ i ] = NO_COMPONENT;
	}
	next = first;
	first = this;
}

/*
====================
idEcs::idEcs
====================
*/
idEcs::idEcs( void ) {
	numSystems = 0;
	numFrames = 0;
}

/*
====================
idEcs::AddSystem
====================
*/
void idEcs::AddSystem( const char *name, ecsSystemFunc_t func ) {
	for ( int i = 0; i < numSystems; i++ ) {
		if ( systems[ i ].func == func ) {
			return;		// the game is initialized again after a change of mods
		}
	}
	if ( numSystems == MAX_SYSTEMS ) {
		gameLocal.Error( "idEcs::AddSystem: more than %d systems", MAX_SYSTEMS );
		return;
	}
	systems[ numSystems ].name = name;
	systems[ numSystems ].func = func;
	systems[ numSystems ].msec = 0.0;
	numSystems++;
}

/*
====================
Ecs_Milliseconds
====================
*/
static double Ecs_Milliseconds( void ) {
	return std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now().time_since_epoch() ).count();
}

/*
====================
idEcs::RunFrame
====================
*/
void idEcs::RunFrame( void ) {
	for ( int i = 0; i < numSystems; i++ ) {
		const double start = Ecs_Milliseconds();
		systems[ i ].func();
		systems[ i ].msec += Ecs_Milliseconds() - start;
	}
	numFrames++;
}

/*
====================
idEcs::RemoveEntity
====================
*/
void idEcs::RemoveEntity( int entityNum ) {
	for ( idEcsPoolBase *pool = idEcsPoolBase::First(); pool != NULL; pool = pool->Next() ) {
		pool->Remove( entityNum );
	}
}

/*
====================
idEcs::Clear
====================
*/
void idEcs::Clear( void ) {
	for ( idEcsPoolBase *pool = idEcsPoolBase::First(); pool != NULL; pool = pool->Next() ) {
		pool->Clear();
	}
	AISystems_Clear();
}

/*
====================
idEcs::ForEach
====================
*/
void idEcs::ForEach( const char *name, void ( *func )( void *data, int begin, int end ), void *data, int count, int minBatch ) {
	if ( count <= 0 ) {
		return;
	}
	if ( jobSystem != NULL && count > minBatch ) {	// one batch isn't worth waking a thread
		jobSystem->ParallelFor( name, func, data, count, minBatch );
	} else {
		func( data, 0, count );
	}
}

/*
====================
idEcs::Info_f
====================
*/
void idEcs::Info_f( const idCmdArgs &args ) {
	for ( const idEcsPoolBase *pool = idEcsPoolBase::First(); pool != NULL; pool = pool->Next() ) {
		gameLocal.Printf( "component %-16s %4d entities\n", pool->GetName(), pool->Num() );
	}
	const int frames = Max( 1, ecs.numFrames );
	gameLocal.Printf( "average of the last %d game tics:\n", ecs.numFrames );
	for ( int i = 0; i < ecs.numSystems; i++ ) {
		gameLocal.Printf( "system %-19s %7.3f ms\n", ecs.systems[ i ].name, ecs.systems[ i ].msec / frames );
		ecs.systems[ i ].msec = 0.0;
	}
	AISystems_PrintInfo( frames );
	ecs.numFrames = 0;
}
