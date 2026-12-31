// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __GUITARGETS_H__
#define __GUITARGETS_H__

#include "ui/Rectangle.h"
#include "ui/UserInterface.h"

class idWindow;
class idSimpleWindow;
class idGuiScriptList;

/*
===============================================================================

	What can be clicked in a menu right now, and what it is called on screen.

	A .gui file has no notion of a button with a name: there are windows with scripts, and texts that happen to lie on
	or beside them. This works out what a player who reads the screen would call each of them.

===============================================================================
*/

typedef enum {
	GUI_TARGET_BUTTON,
	GUI_TARGET_VALUE,			// a choice or a slider, can go up and down
	GUI_TARGET_LIST
} guiTargetType_t;

typedef struct {
	guiTargetType_t		type;
	idStr				label;		// as shown, may be empty
	float				x, y;		// where to click, in the coordinates of the gui's cursor
	float				left;		// where it begins
	idWindow *			window;		// only valid until the gui handles its next event
} guiTarget_t;

class idGuiTargets {
public:
	static void			Collect( idUserInterface *gui, idList<guiTarget_t> &targets );

						// every command that a click on the target can lead to
	static void			GetCommands( idUserInterface *gui, const guiTarget_t &target, idStr &text );

						// key presses go to the target after this
	static void			Focus( idUserInterface *gui, const guiTarget_t &target );

						// 0 - 1, or -1 if the target isn't a slider
	static float		SliderPosition( const guiTarget_t &target );

						// from the gui's coordinates to those of the whole screen (both 640 x 480)
	static void			ToScreen( const idUserInterface *gui, float &x, float &y );

						// who gets a click at this place, also used for the screens in the levels (ScreenButtons.cpp)
	static idWindow *	FindClicked( idWindow *window, float x, float y, bool &blocked );

private:
	typedef struct {
		idStr			text;
		idRectangle		rect;
	} label_t;

	static void			CollectLabels( idWindow *window, idList<label_t> &labels );
	static void			CollectValues( idWindow *window, idWindow *desktop, const idList<label_t> &labels, idList<guiTarget_t> &targets );
	static bool			IsValue( idWindow *window );
	static bool			IsList( idWindow *window );
	static idRectangle	ScreenRect( const idWindow *window, const idRectangle &rect );
	static void			AppendCommands( const idGuiScriptList *list, idWindow *desktop, idList<const idWindow *> &followed, idStr &text );
};

#endif /* !__GUITARGETS_H__ */
