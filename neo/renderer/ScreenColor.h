/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __SCREENCOLOR_H__
#define __SCREENCOLOR_H__

class idUserInterface;
class idVec3;

/*
	What colour a monitor or door panel shows, for lights that belong to one ("screen" on a light, game/Light.cpp).

	The game library gets it through gameImportEx_t::GetEngineExtension( SCREEN_COLOR_EXTENSION, SCREEN_COLOR_VERSION ).
	That leaves every shared struct as it is, so libraries built for plain dhewm3 aren't affected.
*/
#define SCREEN_COLOR_EXTENSION	"dhewm3enhanced.screenColor"
#define SCREEN_COLOR_VERSION	1

typedef struct screenColorService_s {
	// The mean colour of the screen's picture, each part 0..1, as it was when the screen was last drawn.
	// False when it hasn't been drawn yet: a gui only runs, and only changes its look, while it is in view.
	bool	(*GetColor)( const idUserInterface *gui, idVec3 &color );
} screenColorService_t;

void	R_InitScreenColor( void );		// registers the service

#endif /* !__SCREENCOLOR_H__ */
