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

#ifndef __STUDIO_H__
#define __STUDIO_H__

// Code Modification - Studio Editor
/*
===============================================================================

	Studio: the in-engine level editor.

	Studio is an editor mode of the engine executable, separate from gameplay.
	It edits its own map document (loaded from and saved to .map files),
	renders it with the engine's own renderer in a free-fly 3D view plus
	optional top/front/side grid views, and draws its panels with Dear ImGui.
	Play-testing saves the map, compiles it with the built-in dmap/AAS
	compilers and starts it; F8 returns from the play-test to the editor.

	It is only entered through the "studio" console command or the launcher's
	Editor button, so the normal game path is unchanged unless it is used.
	It needs Dear ImGui; in builds without ImGui (or dedicated servers) every
	function here is a harmless stub and the command just prints a message.

===============================================================================
*/

// registers the "studio" command and the studio_* cvars' commands (called from idCommonLocal::InitCommands)
void	Studio_RegisterCommands( void );

// frees the editor's render world and document (called before the renderer shuts down)
void	Studio_Shutdown( void );

// true while the editor owns the screen (UI + editor scene, no game running)
bool	Studio_IsEditing( void );

// true while a map started with Studio's Play button is running (F8 returns to the editor)
bool	Studio_IsPlaytesting( void );

// called from D3::ImGuiHooks::NewFrame() while the editor is open: builds all editor UI
void	Studio_DrawUI( void );

// called from idSessionLocal::Draw() instead of the menu/game drawing while Studio_IsEditing()
void	Studio_DrawScene( void );

// called from D3::ImGuiHooks::ProcessEvent() for every key press while playtesting,
// returns true if the key was used (F8 = back to the editor)
bool	Studio_PlaytestKey( bool isF8 );

// End of Code Modification - Studio Editor

#endif /* !__STUDIO_H__ */
