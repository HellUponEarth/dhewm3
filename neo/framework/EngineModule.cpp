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
