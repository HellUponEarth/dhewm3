/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __SCREENBUTTONS_H__
#define __SCREENBUTTONS_H__

class idUserInterface;

/*
	Which parts of a screen react to a click, for the bot that plays the levels (game_shared/PlayBot.cpp).

	The game library gets it through gameImportEx_t::GetEngineExtension, like the colour of a screen
	(renderer/ScreenColor.h), so no struct shared with other game libraries changes.
*/
#define SCREEN_BUTTONS_EXTENSION	"dhewm3enhanced.screenButtons"
#define SCREEN_BUTTONS_VERSION		1

typedef struct screenButton_s {
	char	name[ 64 ];		// name of the windowDef
	char	text[ 64 ];		// what is written on it, may be empty
	float	x, y;			// a point where a click reaches it, 0..1 across the screen
} screenButton_t;

typedef struct screenButtonsService_s {
	// Fills in the buttons that a click would reach right now, returns how many there are.
	int		(*GetButtons)( const idUserInterface *gui, screenButton_t *buttons, int maxButtons );
} screenButtonsService_t;

void	UI_InitScreenButtons( void );		// registers the service

#endif /* !__SCREENBUTTONS_H__ */
