/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __ENGINEMODULE_H__
#define __ENGINEMODULE_H__

#include "framework/GameProfile.h"

/*
===============================================================================

	Engine modules

	Engine code for another idTech 4 game that can't live in this repository
	(for example code shaped after a game SDK that isn't GPL, such as Quake 4's
	effect system) is kept by the player outside of it and compiled into the
	engine only on their machine:

		cmake ... -DDHEWM3_PRIVATE_MODULES="F:/Quake4-game/engine;F:/prey-game/engine"

	Every listed folder must contain module.cmake, which appends its sources to
	DHEWM3_PRIVATE_MODULE_SOURCES (and may add include dirs/defines). Each module
	defines one idEngineModule subclass as a global object; its constructor
	registers it, and the engine calls the hooks below at fixed points, only
	while the module's game profile is active. Without private modules none of
	this runs, so the public build behaves exactly as before.

===============================================================================
*/

class idDeclManager;

/*
===============================================================================

	idEngineModule

	One module that is compiled in from outside of this repository, see above.

===============================================================================
*/

class idEngineModule {
public:
	// Registers the module (call from the constructor of a global instance).
	explicit				idEngineModule( gameProfile_t profile );
	virtual					~idEngineModule( void ) {}

	gameProfile_t			Profile( void ) const { return profile; }
	virtual const char *	Name( void ) const = 0;

	// After the engine's own decl types are registered, before any decl folder is parsed.
	// Register extra decl types/folders here.
	virtual void			RegisterDecls( idDeclManager *declManager ) {}

	// After decls, renderer, sound and UI are up, right before the game library is loaded.
	// Register services for the game library with Com_RegisterEngineExtension() here.
	virtual void			Init( void ) {}

	// Right after the game library was unloaded / before the engine shuts down.
	virtual void			Shutdown( void ) {}

	virtual void			BeginLevelLoad( void ) {}
	virtual void			EndLevelLoad( void ) {}

private:
	gameProfile_t			profile;
};

// Hook dispatch, used by the engine only. Each calls the hook of every module of the active profile.
void	EngineModules_RegisterDecls( idDeclManager *declManager );
void	EngineModules_Init( void );
void	EngineModules_Shutdown( void );
void	EngineModules_BeginLevelLoad( void );
void	EngineModules_EndLevelLoad( void );
void	EngineModules_List( void );	// prints the compiled-in modules at startup

#endif /* !__ENGINEMODULE_H__ */
