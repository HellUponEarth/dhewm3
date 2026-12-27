/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Game Launcher
#ifndef __LAUNCHER_H__
#define __LAUNCHER_H__

/*
===============================================================================

	Startup game launcher.

	Before the file system is initialized, a small window lists every Doom 3 /
	Resurrection of Evil installation that can be found (next to the engine,
	in the user data folder, in Steam/GOG libraries and in user-added folders)
	plus all mods found there. The player picks a game, ticks the mods to
	use, and the launcher translates that into fs_basepath, fs_game,
	fs_game_base and fs_addons before the regular startup continues.

	Controlled by com_launcher (command line only, the config is not loaded yet):
	  0 = never show, original startup path
	  1 = show unless "Show at startup" was unticked (default)
	  2 = always show

===============================================================================
*/

// Runs the launcher if it should be shown. Must be called after the command line was
// applied to the cvars and before fileSystem->Init().
// commandLineSelectsGame: the command line already chose a game/mod or runs a command
// (+map, +connect, +dmap, ...), in which case the launcher stays out of the way.
// Returns false if the player chose to quit.
bool	Com_RunStartupLauncher( bool commandLineSelectsGame );

// Code Modification - Launcher Graphics
// Sets the graphics/performance cvars chosen in the launcher. Must run after the config files were
// executed (they would overwrite the archived cvars otherwise) and before the command line is re-applied.
// Returns true if anything was set. Does nothing after the first call.
bool	Com_ApplyLauncherGraphics( void );
// End of Code Modification - Launcher Graphics

// Code Modification - Launcher Editor
// True when the player chose "Editor" in the launcher: start the chosen game in the level editor,
// like "+editor" on the command line (Radiant), or in Studio (see Com_LauncherStartsStudio).
bool	Com_LauncherStartsEditor( void );
// Code Modification - Studio Editor
// True when the editor to start is Studio (the in-engine editor, all builds) rather than Radiant.
bool	Com_LauncherStartsStudio( void );
// End of Code Modification - Studio Editor
// End of Code Modification - Launcher Editor

// Mods that are built on top of Resurrection of Evil and need fs_game_base d3xp.
// Shared by the launcher and the main menu's mods list.
bool	Com_ModNeedsD3XP( const char *modDir );

#endif /* !__LAUNCHER_H__ */
// End of Code Modification - Game Launcher
