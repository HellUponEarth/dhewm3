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

// Code Modification - Original Doom 3: Whole file is new.
#ifndef __ORIGINALDOOM3_H__
#define __ORIGINALDOOM3_H__

/*
===============================================================================

	Original Doom 3 mode (com_originalDoom3, "Original Doom 3" in the launcher)

	Plays Doom 3 / Resurrection of Evil as shipped, for one run of the engine:
	- the file system only mounts the game's own pk4s (pak000.pk4, game00.pk4, ...)
	  and ignores loose game content in base/ and d3xp/
	- the cvars of our gameplay and gore features are overridden with the values that
	  give the original behaviour
	Graphics and engine optimizations are not part of it: they stay as the player set them.

	The player's own settings are never touched: an overridden cvar remembers its
	real value and that is what gets written to the config (see CVar_Override).

	New features that change gameplay or gore must be added to the table in
	OriginalDoom3.cpp. Graphics and performance features must not.

===============================================================================
*/

// True while the mode is on. Always false for other games (Quake 4, Prey).
bool	Com_OriginalDoom3( void );

// Overrides the cvars. Must run after the config files were executed and before the
// command line is re-applied, so "+set" still wins. Does nothing when the mode is off.
void	Com_ApplyOriginalDoom3( void );

// Leaves the mode and gives all cvars their real values back (a mod was picked in the main menu).
void	Com_EndOriginalDoom3( void );

// File system filters. gameDir is the game folder ("base", "d3xp", a mod folder).
// Whether a pk4 is one the game shipped or was patched with. Always true for mod folders.
bool	Com_OriginalAllowsPak( const char *gameDir, const char *pakName );
// Whether a loose file, or (isFolder) the listing of a folder, may be used: configs, savegames and the
// like. Always true for mod folders.
bool	Com_OriginalAllowsLooseFile( const char *gameDir, const char *relativePath, bool isFolder );

// Implemented in CVarSystem.cpp. Free functions instead of idCVarSystem methods, because that
// interface is shared with the game libraries and must keep its layout.
// Changes the value for this run only; the config keeps the value from before.
void	CVar_Override( const char *name, const char *value );
void	CVar_EndOverrides( void );

#endif /* !__ORIGINALDOOM3_H__ */
