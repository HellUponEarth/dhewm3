/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_ECS_H__
#define __GAME_ECS_H__


/*
===============================================================================

	Entity Component System

	Doom 3 keeps everything an entity knows in one large object (an idAI is
	about 10 KB) and lets every object update itself, one after the other. Work
	that is the same for many entities can't be spread over the processor cores
	that way, and can't be planned for the group as a whole.

	Here such work is moved out of the objects, step by step:

	- An entity is still its number in gameLocal.entities. Nothing about classes,
	  scripts, spawning or savegames changes.
	- A component is a small plain struct that belongs to one entity. All
	  components of one kind are packed in one array (ecsPool_t), without holes.
	- A system is a function that goes over such arrays once per game tick, before
	  the entities think. Systems marked as parallel are split over the cores by
	  the job system and follow its rules (framework/JobSystem.h): they only read
	  the game, and write only to the component they were called for.

	Components are working data and are never saved: they are added when an entity
	is spawned or loaded, and have to be valid when they are all zero.

	The systems for monsters are in ecs/AISystems.cpp. "ecs_info" lists what runs.

===============================================================================
*/

class idEcsPoolBase {
public:
							idEcsPoolBase( const char *poolName );
	virtual					~idEcsPoolBase( void ) {}

	const char *			GetName( void ) const { return name; }
	int						Num( void ) const { return owners.Num(); }
	// number of the entity that component 'index' belongs to
	int						EntityNum( int index ) const { return owners[ index ]; }

	virtual void			Remove( int entityNum ) = 0;
	virtual void			Clear( void ) = 0;

	static idEcsPoolBase *	First( void ) { return first; }
	idEcsPoolBase *			Next( void ) const { return next; }

protected:
	enum					{ NO_COMPONENT = -1 };

	const char *			name;
	idList<int>				owners;						// parallel to the components
	short					slots[ MAX_GENTITIES ];		// entity number -> index, NO_COMPONENT

private:
	idEcsPoolBase *			next;
	static idEcsPoolBase *	first;
};

/*
===============================================================================

	idEcsPool

	The components of one kind. Removing one moves the last one into its place, so an index or a pointer is only
	good until the next Add() or Remove(); keep entity numbers instead.

===============================================================================
*/

template< class type >
class idEcsPool : public idEcsPoolBase {
public:
							idEcsPool( const char *poolName ) : idEcsPoolBase( poolName ) { components.SetGranularity( 64 ); }

	type *					Get( int entityNum );		// NULL if the entity has none
	type &					Add( int entityNum );		// all zero; the one it already has is reset
	type &					operator[]( int index ) { return components[ index ]; }
	virtual void			Remove( int entityNum );
	virtual void			Clear( void );

private:
	idList<type>			components;
};

/*
====================
idEcsPool::Get
====================
*/
template< class type >
ID_INLINE type *idEcsPool<type>::Get( int entityNum ) {
	if ( entityNum < 0 || entityNum >= MAX_GENTITIES || slots[ entityNum ] == NO_COMPONENT ) {
		return NULL;
	}
	return &components[ slots[ entityNum ] ];
}

/*
====================
idEcsPool::Add
====================
*/
template< class type >
ID_INLINE type &idEcsPool<type>::Add( int entityNum ) {
	assert( entityNum >= 0 && entityNum < MAX_GENTITIES );
	if ( slots[ entityNum ] == NO_COMPONENT ) {
		slots[ entityNum ] = (short)owners.Append( entityNum );
		components.SetNum( owners.Num(), false );
	}
	type &component = components[ slots[ entityNum ] ];
	component = type();
	return component;
}

/*
====================
idEcsPool::Remove
====================
*/
template< class type >
ID_INLINE void idEcsPool<type>::Remove( int entityNum ) {
	if ( entityNum < 0 || entityNum >= MAX_GENTITIES || slots[ entityNum ] == NO_COMPONENT ) {
		return;
	}
	const int index = slots[ entityNum ];
	const int last = owners.Num() - 1;
	if ( index != last ) {
		components[ index ] = components[ last ];
		owners[ index ] = owners[ last ];
		slots[ owners[ index ] ] = (short)index;
	}
	components.SetNum( last, false );
	owners.SetNum( last, false );
	slots[ entityNum ] = NO_COMPONENT;
}

/*
====================
idEcsPool::Clear
====================
*/
template< class type >
ID_INLINE void idEcsPool<type>::Clear( void ) {
	for ( int i = 0; i < owners.Num(); i++ ) {
		slots[ owners[ i ] ] = NO_COMPONENT;
	}
	components.SetNum( 0, false );
	owners.SetNum( 0, false );
}

// a system runs on the main thread, Run() may hand parts of it to the cores with ForEach()
typedef void ( *ecsSystemFunc_t )( void );

/*
===============================================================================

	idEcs

	All components of all entities, one pool for each kind.

===============================================================================
*/

class idEcs {
public:
	enum					{ MAX_SYSTEMS = 16 };

							idEcs( void );

	// in the order they run
	void					AddSystem( const char *name, ecsSystemFunc_t func );
	void					RunFrame( void );				// once per game tic, before the entities think
	void					RemoveEntity( int entityNum );	// its components
	void					Clear( void );					// new map, map shutdown

	// calls func( data, begin, end ) for parts of [0, count), on several cores if there are any, and waits for all of them
	void					ForEach( const char *name, void ( *func )( void *data, int begin, int end ), void *data, int count, int minBatch );

	static void				Info_f( const idCmdArgs &args );	// "ecs_info"

private:
	struct ecsSystem_t {
		const char *		name;
		ecsSystemFunc_t		func;
		double				msec;							// since the last ecs_info
	};
	ecsSystem_t				systems[ MAX_SYSTEMS ];
	int						numSystems;
	int						numFrames;						// since the last ecs_info
};

extern idEcs				ecs;


#endif /* !__GAME_ECS_H__ */
