/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/GameProfile.h"
#include "ui/DeviceContext.h"
#include "ui/Window.h"
#include "ui/UserInterfaceLocal.h"
#include "ui/ScreenButtons.h"

/*
	Windows overlap, hide each other and move, so their rectangles alone don't tell what can be clicked.
	The screen is probed on a grid of points instead, each following the way idWindow::HandleEvent
	hands a click down to the window that runs its onAction script.
*/

class idScreenButtons {
public:
	static int				GetButtons( const idUserInterface *gui, screenButton_t *buttons, int maxButtons );

private:
	static const int		STEP = 10;			// distance of the probes, in units of a 640 x 480 screen

	static idWindow *		ClickTarget( idWindow *window, float x, float y );
	static const char *		Label( idWindow *window );
};

/*
================
idScreenButtons::ClickTarget
================
*/
idWindow *idScreenButtons::ClickTarget( idWindow *window, float x, float y ) {
	if ( !window->visible || window->noEvents ) {
		return NULL;
	}
	for ( int i = window->children.Num() - 1; i >= 0; i-- ) {
		idWindow *child = window->children[ i ];
		if ( !child->visible || child->noEvents || !child->Contains( child->drawRect, x, y ) || !child->Contains( child->clientRect, x, y ) ) {
			continue;
		}
		idWindow *target = ClickTarget( child, x, y );
		if ( target ) {
			return target;
		}
		if ( child->flags & WIN_MODAL ) {
			return NULL;
		}
	}
	return window->scripts[ idWindow::ON_ACTION ] ? window : NULL;
}

/*
================
idScreenButtons::Label

	Many buttons are an empty window with the text in a window inside it
================
*/
const char *idScreenButtons::Label( idWindow *window ) {
	if ( window->text.c_str()[ 0 ] ) {
		return window->text.c_str();
	}
	for ( int i = 0; i < window->children.Num(); i++ ) {
		if ( window->children[ i ]->visible && window->children[ i ]->text.c_str()[ 0 ] ) {
			return window->children[ i ]->text.c_str();
		}
	}
	return "";
}

/*
================
idScreenButtons::GetButtons
================
*/
int idScreenButtons::GetButtons( const idUserInterface *gui, screenButton_t *buttons, int maxButtons ) {
	idWindow *desktop = gui ? static_cast<const idUserInterfaceLocal *>( gui )->GetDesktop() : NULL;
	if ( !desktop ) {
		return 0;
	}

	const int			columns = SCREEN_WIDTH / STEP;
	const int			rows = SCREEN_HEIGHT / STEP;
	idList<idWindow *>	hits;
	idList<idWindow *>	found;

	hits.SetNum( columns * rows );
	for ( int i = 0; i < hits.Num(); i++ ) {
		hits[ i ] = ClickTarget( desktop, ( i % columns + 0.5f ) * STEP, ( i / columns + 0.5f ) * STEP );
		if ( hits[ i ] ) {
			found.AddUnique( hits[ i ] );
		}
	}

	int numButtons = Min( found.Num(), maxButtons );
	for ( int b = 0; b < numButtons; b++ ) {
		// the probe nearest to the middle of the visible part
		idVec2 middle( 0.0f, 0.0f );
		int count = 0;
		for ( int i = 0; i < hits.Num(); i++ ) {
			if ( hits[ i ] == found[ b ] ) {
				middle += idVec2( i % columns + 0.5f, i / columns + 0.5f );
				count++;
			}
		}
		middle /= count;
		float best = idMath::INFINITY;
		for ( int i = 0; i < hits.Num(); i++ ) {
			idVec2 point( i % columns + 0.5f, i / columns + 0.5f );
			if ( hits[ i ] == found[ b ] && ( point - middle ).LengthSqr() < best ) {
				best = ( point - middle ).LengthSqr();
				buttons[ b ].x = point.x / columns;
				buttons[ b ].y = point.y / rows;
			}
		}
		idStr::Copynz( buttons[ b ].name, found[ b ]->GetName(), sizeof( buttons[ b ].name ) );
		idStr::Copynz( buttons[ b ].text, Label( found[ b ] ), sizeof( buttons[ b ].text ) );
	}
	return numButtons;
}

/*
================
UI_InitScreenButtons
================
*/
void UI_InitScreenButtons( void ) {
	static screenButtonsService_t service = { idScreenButtons::GetButtons };
	Com_RegisterEngineExtension( SCREEN_BUTTONS_EXTENSION, SCREEN_BUTTONS_VERSION, &service );
}
