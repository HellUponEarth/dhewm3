/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/EngineModule.h.

#include "sys/platform.h"
#include "framework/Common.h"

#include "framework/EngineModule.h"

// Modules register from global constructors, which run in no defined order relative to
// other globals, so the list is a plain array that needs no construction.
static const int		MAX_ENGINE_MODULES = 16;
static idEngineModule *	engineModules[ MAX_ENGINE_MODULES ];
static int				numEngineModules;

/*
====================
idEngineModule::idEngineModule
====================
*/
idEngineModule::idEngineModule( gameProfile_t moduleProfile ) : profile( moduleProfile ) {
	if ( numEngineModules < MAX_ENGINE_MODULES ) {
		engineModules[ numEngineModules++ ] = this;
	}
}

#define FOR_ACTIVE_MODULES( call )										\
	for ( int i = 0; i < numEngineModules; i++ ) {						\
		if ( engineModules[i]->Profile() == Com_GameProfile() ) {		\
			engineModules[i]->call;										\
		}																\
	}

/*
====================
EngineModules_RegisterDecls
====================
*/
void EngineModules_RegisterDecls( idDeclManager *declManager ) {
	FOR_ACTIVE_MODULES( RegisterDecls( declManager ) );
}

/*
====================
EngineModules_Init
====================
*/
void EngineModules_Init( void ) {
	FOR_ACTIVE_MODULES( Init() );
}

/*
====================
EngineModules_Shutdown
====================
*/
void EngineModules_Shutdown( void ) {
	FOR_ACTIVE_MODULES( Shutdown() );
}

/*
====================
EngineModules_BeginLevelLoad
====================
*/
void EngineModules_BeginLevelLoad( void ) {
	FOR_ACTIVE_MODULES( BeginLevelLoad() );
}

/*
====================
EngineModules_EndLevelLoad
====================
*/
void EngineModules_EndLevelLoad( void ) {
	FOR_ACTIVE_MODULES( EndLevelLoad() );
}

/*
====================
EngineModules_List
====================
*/
void EngineModules_List( void ) {
	for ( int i = 0; i < numEngineModules; i++ ) {
		common->Printf( "engine module: %s (%s)%s\n", engineModules[i]->Name(),
			Com_GameProfileInfoFor( engineModules[i]->Profile() ).title,
			engineModules[i]->Profile() == Com_GameProfile() ? ", active" : "" );
	}
}

