// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Finds the clickable things of a menu and their names, see GuiTargets.h

	Start with:				Collect
	Who gets a click:		FindClicked, the same walk as idWindow::HandleEvent does for the left mouse button

===============================================================================
*/

#include <algorithm>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "ui/DeviceContext.h"
#include "ui/Window.h"
#include "ui/SimpleWindow.h"
#include "ui/GuiScript.h"
#include "ui/ChoiceWindow.h"
#include "ui/SliderWindow.h"
#include "ui/ListWindow.h"
#include "ui/BindWindow.h"
#include "ui/EditWindow.h"
#include "ui/UserInterfaceLocal.h"
#include "ui/GuiTargets.h"

extern idCVar r_scaleMenusTo43;

static const float	ROW_HEIGHT = 9.0f;		// a label belongs to a choice if their middles are closer than this
static const float	MIN_ALPHA = 0.1f;		// menus also hide things by fading them out

/*
================
idGuiTargets::ScreenRect

Moves a rectangle that is relative to nothing else to where the window's anchor puts it on wide screens.
================
*/
idRectangle idGuiTargets::ScreenRect( const idWindow *window, const idRectangle &rect ) {
	idRectangle r = rect;
	idVec2 scale, offset;
	if ( window->cstAnchor != idDeviceContext::CST_ANCHOR_NONE
		&& idDeviceContext::CstGetParams( window->cstAnchor, window->cstAnchorTo, window->cstAnchorFactor, scale, offset ) ) {
		r.x = r.x * scale.x + offset.x;
		r.y = r.y * scale.y + offset.y;
		r.w *= scale.x;
		r.h *= scale.y;
	}
	return r;
}

/*
================
idGuiTargets::IsValue
================
*/
bool idGuiTargets::IsValue( idWindow *window ) {
	const idSliderWindow *slider = dynamic_cast<idSliderWindow *>( window );
	if ( slider != NULL ) {
		// the scroll bar of a list is a slider too
		return dynamic_cast<idListWindow *>( window->parent ) == NULL && dynamic_cast<idEditWindow *>( window->parent ) == NULL;
	}
	return dynamic_cast<idChoiceWindow *>( window ) != NULL;
}

/*
================
idGuiTargets::IsList
================
*/
bool idGuiTargets::IsList( idWindow *window ) {
	return dynamic_cast<idListWindow *>( window ) != NULL;
}

/*
================
idGuiTargets::CollectLabels

All texts that can be seen.
================
*/
void idGuiTargets::CollectLabels( idWindow *window, idList<label_t> &labels ) {
	if ( !window->visible ) {
		return;
	}

	label_t label;
	// an edit field's text is what the player typed, not its name
	if ( window->text.Length() > 0 && window->foreColor.w() > MIN_ALPHA && dynamic_cast<idEditWindow *>( window ) == NULL ) {
		label.text = window->text.c_str();
		label.rect = ScreenRect( window, idRectangle( window->actualX, window->actualY, window->drawRect.w, window->drawRect.h ) );
		labels.Append( label );
	}

	// windows without scripts were turned into simple ones, which know their place only relative to the parent
	const float originX = window->actualX + window->clientRect.x - window->drawRect.x + window->xOffset;
	const float originY = window->actualY + window->clientRect.y - window->drawRect.y + window->yOffset;
	for ( int i = 0; i < window->drawWindows.Num(); i++ ) {
		if ( window->drawWindows[i].win != NULL ) {
			CollectLabels( window->drawWindows[i].win, labels );
			continue;
		}
		idSimpleWindow *simple = window->drawWindows[i].simp;
		if ( simple->visible && simple->text.Length() > 0 && simple->foreColor.w() > MIN_ALPHA ) {
			label.text = simple->text.c_str();
			label.rect = ScreenRect( window, idRectangle( originX + simple->drawRect.x, originY + simple->drawRect.y, simple->drawRect.w, simple->drawRect.h ) );
			labels.Append( label );
		}
	}
}

/*
================
idGuiTargets::FindClicked

The window whose script a click at this place would run. blocked: a modal window swallowed the click.
================
*/
idWindow *idGuiTargets::FindClicked( idWindow *window, float x, float y, bool &blocked ) {
	if ( !window->visible || window->noEvents ) {
		return NULL;
	}
	for ( int i = window->children.Num() - 1; i >= 0; i-- ) {
		idWindow *child = window->children[i];
		if ( !child->visible || child->noEvents || !child->Contains( child->drawRect, x, y ) || !child->Contains( child->clientRect, x, y ) ) {
			continue;
		}
		idWindow *found = FindClicked( child, x, y, blocked );
		if ( found != NULL || blocked ) {
			return found;
		}
		if ( child->flags & WIN_MODAL ) {
			blocked = true;
			return NULL;
		}
	}
	if ( IsValue( window ) || IsList( window ) || dynamic_cast<idBindWindow *>( window ) != NULL
		|| dynamic_cast<idEditWindow *>( window ) != NULL ) {
		return window;
	}
	// some buttons of the levels only act when the mouse button is let go
	const idGuiScriptList *action = window->scripts[idWindow::ON_ACTION];
	const idGuiScriptList *release = window->scripts[idWindow::ON_ACTIONRELEASE];
	return ( action != NULL && action->list.Num() > 0 ) || ( release != NULL && release->list.Num() > 0 ) ? window : NULL;
}

/*
================
idGuiTargets::CollectValues

Choices, sliders, lists, fields and key bindings carry no name. It stands on the same line, left of them.
================
*/
void idGuiTargets::CollectValues( idWindow *window, idWindow *desktop, const idList<label_t> &labels, idList<guiTarget_t> &targets ) {
	if ( !window->visible || window->noEvents ) {
		return;
	}

	const bool list = IsList( window );
	if ( list || IsValue( window ) || dynamic_cast<idBindWindow *>( window ) != NULL || dynamic_cast<idEditWindow *>( window ) != NULL ) {
		const idRectangle rect = ScreenRect( window, idRectangle( window->actualX, window->actualY, window->drawRect.w, window->drawRect.h ) );
		guiTarget_t target;
		target.type = list ? GUI_TARGET_LIST : ( IsValue( window ) ? GUI_TARGET_VALUE : GUI_TARGET_BUTTON );
		target.window = window;
		target.x = rect.x + rect.w * 0.5f;
		target.y = rect.y + rect.h * 0.5f;
		target.left = rect.x;

		bool blocked = false;
		if ( FindClicked( desktop, target.x, target.y, blocked ) != window ) {
			return;		// covered by something else
		}

		float nearest = idMath::INFINITY;
		for ( int i = 0; i < labels.Num() && !list; i++ ) {
			const idRectangle &r = labels[i].rect;
			const float distance = target.x - ( r.x + r.w * 0.5f );
			if ( distance > 0.0f && distance < nearest && idMath::Fabs( r.y + r.h * 0.5f - target.y ) < ROW_HEIGHT ) {
				nearest = distance;
				target.label = labels[i].text;
			}
		}
		targets.Append( target );
		return;			// a list's scroll bar is its child
	}

	for ( int i = 0; i < window->children.Num(); i++ ) {
		CollectValues( window->children[i], desktop, labels, targets );
	}
}

// from top to bottom, then from left to right, so that the numbers on the screen can be followed
static bool ReadsBefore( const guiTarget_t &a, const guiTarget_t &b ) {
	const int rowA = idMath::Ftoi( a.y / ROW_HEIGHT );
	const int rowB = idMath::Ftoi( b.y / ROW_HEIGHT );
	return rowA != rowB ? rowA < rowB : a.x < b.x;
}

/*
================
idGuiTargets::Collect
================
*/
void idGuiTargets::Collect( idUserInterface *gui, idList<guiTarget_t> &targets ) {
	targets.Clear();
	idWindow *desktop = gui != NULL ? static_cast<idUserInterfaceLocal *>( gui )->GetDesktop() : NULL;
	if ( desktop == NULL ) {
		return;
	}

	idList<label_t> labels;
	CollectLabels( desktop, labels );
	CollectValues( desktop, desktop, labels, targets );

	for ( int i = 0; i < labels.Num(); i++ ) {
		guiTarget_t target;
		bool blocked = false;
		target.type = GUI_TARGET_BUTTON;
		target.label = labels[i].text;
		target.x = labels[i].rect.x + labels[i].rect.w * 0.5f;
		target.y = labels[i].rect.y + labels[i].rect.h * 0.5f;
		target.left = labels[i].rect.x;
		target.window = FindClicked( desktop, target.x, target.y, blocked );
		if ( target.window == NULL || target.window == desktop ) {
			continue;
		}
		// one button often consists of several texts: a shadow, a glow, two states
		bool known = false;
		for ( int j = 0; j < targets.Num() && !known; j++ ) {
			known = targets[j].window == target.window && ( targets[j].type != GUI_TARGET_BUTTON || targets[j].label.Icmp( target.label ) == 0 );
		}
		if ( !known ) {
			targets.Append( target );
		}
	}
	if ( targets.Num() > 1 ) {
		std::stable_sort( targets.Ptr(), targets.Ptr() + targets.Num(), ReadsBefore );
	}
}

/*
================
idGuiTargets::AppendCommands

Commands are what a script sets "cmd" to. Buttons often only start an animation, whose window has the command
in its timeline ("startgame" is one), so windows that a script names are followed too.
================
*/
void idGuiTargets::AppendCommands( const idGuiScriptList *list, idWindow *desktop, idList<const idWindow *> &followed, idStr &text ) {
	for ( int i = 0; list != NULL && i < list->list.Num(); i++ ) {
		const idGuiScript *script = list->list[i];
		if ( script->parms.Num() > 0 && script->parms[0].own && script->parms[0].var != NULL ) {
			const char *name = script->parms[0].var->c_str();
			if ( idStr::Icmp( name, "cmd" ) == 0 ) {
				for ( int j = 1; j < script->parms.Num(); j++ ) {
					if ( script->parms[j].var != NULL ) {
						text += script->parms[j].var->c_str();
						text += " ; ";
					}
				}
			} else {
				const drawWin_t *found = desktop->FindChildByName( name );
				if ( found != NULL && found->win != NULL && followed.FindIndex( found->win ) < 0 ) {
					followed.Append( found->win );
					for ( int j = 0; j < found->win->timeLineEvents.Num(); j++ ) {
						AppendCommands( found->win->timeLineEvents[j]->event, desktop, followed, text );
					}
				}
			}
		}
		AppendCommands( script->ifList, desktop, followed, text );
		AppendCommands( script->elseList, desktop, followed, text );
	}
}

/*
================
idGuiTargets::GetCommands
================
*/
void idGuiTargets::GetCommands( idUserInterface *gui, const guiTarget_t &target, idStr &text ) {
	idWindow *desktop = static_cast<idUserInterfaceLocal *>( gui )->GetDesktop();
	idList<const idWindow *> followed;
	text.Clear();
	AppendCommands( target.window->scripts[idWindow::ON_ACTION], desktop, followed, text );
	AppendCommands( target.window->scripts[idWindow::ON_ACTIONRELEASE], desktop, followed, text );
}

/*
================
idGuiTargets::Focus
================
*/
void idGuiTargets::Focus( idUserInterface *gui, const guiTarget_t &target ) {
	static_cast<idUserInterfaceLocal *>( gui )->GetDesktop()->SetFocus( target.window );
}

/*
================
idGuiTargets::SliderPosition
================
*/
float idGuiTargets::SliderPosition( const guiTarget_t &target ) {
	idSliderWindow *slider = dynamic_cast<idSliderWindow *>( target.window );
	if ( slider == NULL || slider->GetHigh() == slider->GetLow() ) {
		return -1.0f;
	}
	return ( slider->GetValue() - slider->GetLow() ) / ( slider->GetHigh() - slider->GetLow() );
}

/*
================
idGuiTargets::ToScreen
================
*/
void idGuiTargets::ToScreen( const idUserInterface *gui, float &x, float &y ) {
	if ( !idUserInterface::IsUserInterfaceScaledTo43( gui ) || glConfig.winWidth <= 0 || glConfig.winHeight <= 0 ) {
		return;
	}
	const float aspect = ( (float)glConfig.winWidth / glConfig.winHeight ) / ( (float)VIRTUAL_WIDTH / VIRTUAL_HEIGHT );
	if ( aspect > 1.0f ) {
		x = ( x - VIRTUAL_WIDTH * 0.5f ) / aspect + VIRTUAL_WIDTH * 0.5f;
	} else {
		y = ( y - VIRTUAL_HEIGHT * 0.5f ) * aspect + VIRTUAL_HEIGHT * 0.5f;
	}
}
