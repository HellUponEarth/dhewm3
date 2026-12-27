// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - DarkRadiant Link: this whole file is new.
#ifndef __AUTOMATION_H__
#define __AUTOMATION_H__

/*
===============================================================================

	Lets the level editor DarkRadiant control the running game: compile and start
	maps, move the player to the editor's camera and read the player's position.
	See docs/DarkRadiantLink.md

	Off unless the game is started with "+set com_automation 1".

===============================================================================
*/

// true while a command of the editor is running, its output is copied to the reply
extern bool	automationCapturesPrints;

void		Automation_Frame( void );		// call once per frame, outside of the game frame
void		Automation_CapturePrint( const char *msg );
void		Automation_Shutdown( void );

#endif /* !__AUTOMATION_H__ */
// End of Code Modification - DarkRadiant Link
