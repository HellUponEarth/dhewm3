// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __EFFECTPREVIEW_H__
#define __EFFECTPREVIEW_H__

/*
===============================================================================

	Draws one particle effect for DarkRadiant's particle editor, without a game
	and without a window. The editor starts the engine with
	"+set com_effectPreview <port>", asks for one picture after the other through
	Automation.cpp and gets the pixels back. So the editor shows what the player
	will see, whatever changes in the renderer.

===============================================================================
*/

int			EffectPreview_Port( void );			// 0 = this is an ordinary game
ID_INLINE bool EffectPreview_Active( void ) { return EffectPreview_Port() != 0; }

void		EffectPreview_SetCvars( void );		// after the configs: no sound, a small window, no vsync
void		EffectPreview_Frame( bool connected );	// ends the engine when the editor is gone

// request: the lines described in EffectPreview.cpp. Fills reply with "picture <width> <height>\n" and
// the pixels, three bytes each, the bottom row first; or with a line that starts with ERROR
void		EffectPreview_Draw( const char *request, idList<char> &reply );
void		EffectPreview_Shutdown( void );

#endif /* !__EFFECTPREVIEW_H__ */
