/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Engine Modules: Whole file is new. See framework/EngineModule.h.

#include "sys/platform.h"
#include "framework/Common.h"

#include "framework/EngineModule.h"

// Modules register from global constructors, which run in no defined order relative to
// other globals, so the list is a plain array that needs no construction.
static const int		MAX_ENGINE_MODULES = 16;
static idEngineModule *	engineModules[ MAX_ENGINE_MODULES ];
static int				numEngineModules;

idEngineModule::idEngineModule( gameProfile_t profile_ ) : profile( profile_ ) {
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

void EngineModules_RegisterDecls( idDeclManager *declManager ) {
	FOR_ACTIVE_MODULES( RegisterDecls( declManager ) );
}

void EngineModules_Init( void ) {
	FOR_ACTIVE_MODULES( Init() );
}

void EngineModules_Shutdown( void ) {
	FOR_ACTIVE_MODULES( Shutdown() );
}

void EngineModules_BeginLevelLoad( void ) {
	FOR_ACTIVE_MODULES( BeginLevelLoad() );
}

void EngineModules_EndLevelLoad( void ) {
	FOR_ACTIVE_MODULES( EndLevelLoad() );
}

void EngineModules_List( void ) {
	for ( int i = 0; i < numEngineModules; i++ ) {
		common->Printf( "engine module: %s (%s)%s\n", engineModules[i]->Name(),
			Com_GameProfileInfo( engineModules[i]->Profile() ).title,
			engineModules[i]->Profile() == Com_GameProfile() ? ", active" : "" );
	}
}

// End of Code Modification - Engine Modules
