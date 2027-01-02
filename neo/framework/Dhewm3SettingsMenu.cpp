/*
===============================================================================

	The settings menu on F10, drawn with Dear ImGui.

	New option on a page:	a CVarOption in that page's table: controlOptions, videoOptionsImmediately, gameOptions
	New page:				a Draw...Menu function and its tab in Com_DrawDhewm3SettingsMenu

===============================================================================
*/

#ifndef IMGUI_DISABLE

#include <algorithm> // std::sort - TODO: replace with something custom..

#include "sys/sys_sdl.h"

#define IMGUI_DEFINE_MATH_OPERATORS

#include "Common.h"

#include "idlib/LangDict.h"

#include "KeyInput.h"
#include "UsercmdGen.h" // key bindings
#include "DeclEntityDef.h"
#include "Session_local.h" // sessLocal.GetActiveMenu()
#include "async/AsyncNetwork.h"	// Code Modification - Precache Spawns
#include "GraphicsPresets.h" // Code Modification - Graphics Presets
#include "OriginalDoom3.h" // Code Modification - Original Doom 3
#include "SettingsBackup.h" // Code Modification - Safe Files
#include "VoiceControl.h" // Code Modification - Voice Controls

#include "sys/sys_imgui.h"
#include "../libs/imgui/imgui_internal.h"

#include "renderer/tr_local.h" // render cvars
#include "sound/snd_local.h" // sound cvars

extern const char* D3_GetGamepadStartButtonName();

extern idCVar imgui_style;

extern idCVar r_customWidth;
extern idCVar r_customHeight;

extern bool R_GetModeInfo( int *width, int *height, int mode );

namespace {

const char* GetLocalizedString( const char* id, const char* fallback )
{
	if ( id == nullptr || id[0] == '\0' ) {
		return fallback;
	}
	const char* ret = common->GetLanguageDict()->GetString( id );
	if ( ret == nullptr || ret[0] == '\0'
	    || ( ret[0] == '#' && idStr::Cmpn( ret, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ) ) {
		ret = fallback;
	}
	return ret;
}

// Code Modification - Voice Controls: ImGui's combos and sliders with a name that can be spoken. Use these here
// instead of ImGui::Combo, ImGui::SliderFloat and ImGui::SliderInt.
template< typename... args_t >
static bool NamedCombo( const char* label, args_t... args )
{
	Voice_NameCombo( label );
	return ImGui::Combo( label, args... );
}

static bool NamedSliderFloat( const char* label, float* v, float minVal, float maxVal, const char* format = "%.3f", ImGuiSliderFlags flags = 0 )
{
	Voice_NameSlider( label );
	bool changed = ImGui::SliderFloat( label, v, minVal, maxVal, format, flags );
	const float step = Voice_SliderStep( label );
	if ( step != 0.0f ) {
		*v = idMath::ClampFloat( minVal, maxVal, *v + step * ( maxVal - minVal ) );
		changed = true;
	}
	return changed;
}

static bool NamedSliderInt( const char* label, int* v, int minVal, int maxVal, const char* format = "%d", ImGuiSliderFlags flags = 0 )
{
	Voice_NameSlider( label );
	bool changed = ImGui::SliderInt( label, v, minVal, maxVal, format, flags );
	const float step = Voice_SliderStep( label );
	if ( step != 0.0f ) {
		const int size = Max( 1, idMath::FtoiFast( idMath::Fabs( step ) * ( maxVal - minVal ) ) );
		*v = idMath::ClampInt( minVal, maxVal, *v + ( step > 0.0f ? size : -size ) );
		changed = true;
	}
	return changed;
}
// End of Code Modification - Voice Controls

// TODO: move the following two functions into sys_imgui.cpp ?
static void AddTooltip( const char* text )
{
	if ( ImGui::BeginItemTooltip() )
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
		ImGui::TextUnformatted( text );
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

static void AddDescrTooltip( const char* description )
{
	if ( description != nullptr ) {
		ImGui::SameLine();
		ImGui::TextDisabled( "(?)" );
		AddTooltip( description );
	}
}



/*************************
 *                       *
 *    Keybinding Menu    *
 *                       *
 *************************/

struct BindingEntry;
static BindingEntry* FindBindingEntryForKey( int keyNum );
static idCVar imgui_numBindingColumns( "imgui_numBindingColumns", "3", CVAR_ARCHIVE|CVAR_SYSTEM|CVAR_INTEGER, "Number of columns with bindings in Dhewm3SettingsMenu's Bindings tab", 1, 10 );

static int rebindKeyNum = -1; // only used for HandleRebindPopup()
static BindingEntry* rebindOtherEntry = nullptr; // ditto

static bool IsKeyPressed( ImGuiKey key ) {
	return ImGui::IsKeyPressed( key, false );
}

// is Enter (or Keypad Enter) or gamepad A (or equivalent on non-xinput-devices) pressed?
// used for confirmation in popup dialogs, and to initiate key binding in the binding tables
static bool IsConfirmKeyPressed() {
	return IsKeyPressed( ImGuiKey_Enter ) || IsKeyPressed( ImGuiKey_KeypadEnter )
	       || IsKeyPressed( ImGuiKey_GamepadFaceDown );
}

// is Delete, Backspace or gamepad Y (or equivalent on non-xinput-devices) pressed?
static bool IsClearKeyPressed() {
	return IsKeyPressed( ImGuiKey_Delete ) || IsKeyPressed( ImGuiKey_Backspace )
	       || IsKeyPressed( ImGuiKey_GamepadFaceUp );
}

// is Escape or gamepad Start or gamepad B (or equivalents on non-xinput-devices) pressed?
static bool IsCancelKeyPressed() {
	// using Escape, gamepad Start and gamepad B for cancel, except in the
	// binding case, there only Esc and Start work (so gamepad B can be bound),
	// but the binding popup doesn't use this function anyway

	// Note: In Doom3, Escape opens/closes the main menu, so in dhewm3 the gamepad Start button
	//       behaves the same, incl. the specialty that it can't be bound by the user
	return IsKeyPressed( ImGuiKey_Escape ) || IsKeyPressed( ImGuiKey_GamepadFaceRight )
	       || IsKeyPressed( ImGuiKey_GamepadStart );
}

static const char* GetGamepadStartName() {
	return D3_GetGamepadStartButtonName();
}

static const char* GetGamepadCancelButtonNames() {
	static char ret[64];
	// on xbox: "Pad B or Pad Start"
	D3_snprintfC99( ret, sizeof(ret), "%s or %s", Sys_GetLocalizedJoyKeyName( K_JOY_BTN_EAST ), GetGamepadStartName() );
	return ret;
}

static const char* GetGamepadBindNowButtonName() { // TODO: rename to confirm or sth
	return Sys_GetLocalizedJoyKeyName( K_JOY_BTN_SOUTH ); // xbox A
}

static const char* GetGamepadUnbindButtonName() {
	return Sys_GetLocalizedJoyKeyName( K_JOY_BTN_NORTH ); // xbox Y
}


const char* GetKeyName( int keyNum, bool localized = true )
{
	if( keyNum <= 0 )
		return "<none>";

	if ( keyNum >= 'a' && keyNum <= 'z' ) {
		static char oneChar[2] = {};
		oneChar[0] = keyNum - 32; // to uppercase
		return oneChar;
	}
	// handle scancodes separately, because ImGui uses UTF-8, while dhewm3 uses ISO8859-1
	if ( keyNum >= K_FIRST_SCANCODE && keyNum <= K_LAST_SCANCODE ) {
		const char* scName = NULL;
		if ( localized ) {
			scName = Sys_GetLocalizedScancodeNameUTF8( keyNum );
		} else {
			scName = Sys_GetScancodeName( keyNum );
		}
		if ( scName != NULL ) {
			return scName;
		}
	}

	return idKeyInput::KeyNumToString( keyNum, localized );
}

// background color for the first column of the binding table, that contains the name of the command
static ImU32 displayNameBGColor = 0;

static const ImVec4 RedButtonColor(1.00f, 0.17f, 0.17f, 0.58f);
static const ImVec4 RedButtonHoveredColor(1.00f, 0.17f, 0.17f, 1.00f);
static const ImVec4 RedButtonActiveColor(1.00f, 0.37f, 0.37f, 1.00f);

static float CalcDialogButtonWidth()
{
	// with the standard font, 120px wide Ok/Cancel buttons look good,
	// this text (+default padding) has that width there
	float testTextWidth = ImGui::CalcTextSize( "Ok or Cancel ???" ).x;
	float framePadWidth = ImGui::GetStyle().FramePadding.x;
	return testTextWidth + 2.0f * framePadWidth;
}


enum BindingEntrySelectionState {
	BESS_NotSelected = 0,
	BESS_Selected,
	BESS_WantBind,
	BESS_WantClear,
	BESS_WantRebind // we were in WantBind, but the key is already bound to another command, so show a confirmation popup
};

struct BoundKey {
	int keyNum = -1;
	idStr keyName;
	idStr internalKeyName; // the one used in bind commands in the D3 console and config

	void Set( int _keyNum )
	{
		keyNum = _keyNum;
		keyName = GetKeyName( _keyNum, true );
		internalKeyName = GetKeyName( _keyNum, false );
	}

	void Clear()
	{
		keyNum = -1;
		keyName = "";
		internalKeyName = "";
	}

	BoundKey() = default;

	BoundKey ( int _keyNum ) {
		Set( _keyNum );
	}

};

struct BindingEntryTemplate {
	const char* command;
	const char* name;
	const char* nameLocStr;
	const char* description;
};

struct BindingEntry {
	idStr command; // "_impulse3" or "_forward" or similar - or "" for heading entry
	idStr displayName;
	idList<BoundKey> bindings;

	const char* description = nullptr;

	enum {
		BIND_NONE   = -1, // no binding currently selected
		// all are selected (clicked command name column): clear all,
		//   or add a new binding in some visible column (idx in bindings < numBindingColumns)
		BIND_ALL    = -2,
		// append new binding at the end, or set it in unused bindings entry, if any (used by AllBindingsWindow)
		BIND_APPEND = -3
	};
	// which binding is currently selected in the UI, if any (and only if this
	//   binding entry is currently active according to Draw()'s oldSelState)
	int selectedBinding = BIND_NONE; // index in bindings or one of the enum values

	BindingEntry() = default;

	BindingEntry( const char* _displayName ) : displayName(_displayName) {}

	BindingEntry( const char* _command, const char* _displayName, const char* descr = nullptr )
	: command( _command ), displayName( _displayName ), description( descr ) {}

	BindingEntry( const idStr& _command, const idStr& _displayName, const char* descr = nullptr )
		: command( _command ), displayName( _displayName ), description( descr ) {}

	BindingEntry( const idStr& _command, const char* _displayName, const char* descr = nullptr )
		: command( _command ), displayName( _displayName ), description( descr ) {}

	BindingEntry( const BindingEntryTemplate& bet )
	: command( bet.command ), description( bet.description ) {
		displayName = GetLocalizedString( bet.nameLocStr, bet.name );
		displayName.StripTrailingWhitespace();
	}

	bool IsHeading() const
	{
		return command.Length() == 0;
	}

	// only removes the entry from bindings, does *not* unbind!
	void RemoveBindingEntry( unsigned idx )
	{
		if ( idx < (unsigned)bindings.Num() ) {
			bindings.RemoveIndex( idx );
		}
	}

	// remove all entries from bindings that don't have a key set
	void CompactBindings()
	{
		for ( int i = bindings.Num() - 1; i >= 0; --i ) {
			if ( bindings[i].keyNum == -1 ) {
				RemoveBindingEntry( i );
			}
		}
	}

	// also updates this->selectedColumn
	void UpdateSelectionState( int bindIdx, /* in+out */ BindingEntrySelectionState& selState )
	{
		// if currently a popup is shown for creating a new binding or clearing one (BESS_WantBind
		// or BESS_WantClear), everything is still rendered, but in a disabled (greyed out) state
		// and shouldn't handle any input => then there's not much to do here,
		//  except for highlighting at the end of the function
		if ( selState < BESS_WantBind ) {
			if ( ImGui::IsItemFocused() ) {
				// Note: even when using the mouse, clicking a selectable will make it focused,
				//  so it's possible to select a command (or specific binding of a command)
				//  with the mouse and then press Enter to (re)bind it or Delete to clear it.
				//  So whether something is selected mostly is equivalent to it being focused.
				//  In the initial development of this code that wasn't the case, so there
				//  *might* be some small inconsistencies due to that; but also intentional
				//  special cases, like a binding entry being drawn as selected while
				//  one of the popups is open to modify it
				//  (=> it doesn't have focus then because the popup has focus)
				//  That's not just cosmetical, selState and selectedBinding are
				//  used to configure the popup.

				selectedBinding = bindIdx;

				if ( IsConfirmKeyPressed() ) {
					selState = BESS_WantBind;
				} else if ( IsClearKeyPressed() ) {
					bool nothingToClear = false;
					if ( bindIdx == BIND_ALL ) {
						if ( bindings.Num() == 0 ) {
							D3::ImGuiHooks::ShowWarningOverlay( "No keys are bound to this command, so there's nothing to unbind" );
							nothingToClear = true;
						}
					} else if ( bindIdx < 0 || bindIdx >= bindings.Num() || bindings[bindIdx].keyNum == -1 ) {
						D3::ImGuiHooks::ShowWarningOverlay( "No bound key selected for unbind" );
						nothingToClear = true;
					}

					selState = nothingToClear ? BESS_Selected : BESS_WantClear;
				} else if ( selState == BESS_NotSelected ) {
					selState = BESS_Selected;
				}
			} else if (selectedBinding == bindIdx && selState != BESS_NotSelected) {
				// apparently this was still selected last frame, but is not focused anymore => unselect it
				selState = BESS_NotSelected;
			}

			if ( ImGui::IsItemHovered() ) { // mouse cursor is on this item
				if ( bindIdx == BIND_ALL ) {
					// if the first column (command name, like "Move Left") is hovered, highlight the whole row
					// A normal Selectable would use ImGuiCol_HeaderHovered, but I use that as the "selected"
					// color (in Draw()), so use the next brighter thing (ImGuiCol_HeaderActive) here.
					ImU32 highlightRowColor = ImGui::GetColorU32( ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive) );
					ImGui::TableSetBgColor( ImGuiTableBgTarget_RowBg0, highlightRowColor );
				}

				if ( ImGui::IsMouseDoubleClicked( 0 ) ) {
					selState = BESS_WantBind;
					selectedBinding = bindIdx;
				}
				// Note: single-clicking an item gives it focus, so that's implictly
				//  handled above in `if ( ImGui::IsItemFocused() ) { ...`
			}
		}

		// this column is selected => highlight it
		if ( selState != BESS_NotSelected && selectedBinding == bindIdx ) {
			// ImGuiCol_Header would be the regular "selected cell/row" color that Selectable would use
			// but ImGuiCol_HeaderHovered is more visible, IMO
			ImU32 highlightRowColor = ImGui::GetColorU32( ImGui::GetStyleColorVec4(ImGuiCol_HeaderHovered) );
			ImGui::TableSetBgColor( ImGuiTableBgTarget_CellBg, highlightRowColor );

			if ( bindIdx == BIND_ALL ) {
				// the displayName column is selected => highlight the whole row
				ImGui::TableSetBgColor( ImGuiTableBgTarget_RowBg0, highlightRowColor );
				// (yes, still set the highlight color for ImGuiTableBgTarget_CellBg above for extra
				//  highlighting of the column 0 cell, otherwise it'd look darker due to displayNameBGColor)
			}
		}
	}

	bool DrawAllBindingsWindow( /* in+out */ BindingEntrySelectionState& selState, bool newOpen, const ImVec2& btnMin, const ImVec2& btnMax )
	{
		bool showThisMenu = true;
		idStr menuWinTitle = idStr::Format( "All keys bound to %s###allBindingsWindow", displayName.c_str() );
		int numBindings = bindings.Num();

		ImGuiWindowFlags menuWinFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
		const float fontSize = ImGui::GetFontSize();
		ImVec2 winMinSize = ImGui::CalcTextSize( menuWinTitle, nullptr, true );
		winMinSize.x += fontSize * 2.0f;
		const ImGuiViewport& viewPort = *ImGui::GetMainViewport();
		ImVec2 maxWinSize( viewPort.WorkSize.x, viewPort.WorkSize.y * 0.9f );
		// make sure the window is big enough to show the full title (incl. displayName)
		// and that it fits into the screen (it can scroll if it gets too long)
		ImGui::SetNextWindowSizeConstraints( winMinSize, maxWinSize );

		static ImVec2 winPos;
		if ( newOpen ) {
			// position the window right next to the [++] button that opens/closes it
			winPos = btnMin;
			winPos.x = btnMax.x + ImGui::GetStyle().ItemInnerSpacing.x;
			ImGui::OpenPopup( menuWinTitle );
			ImGui::SetNextWindowPos(winPos);
			ImGui::SetNextWindowFocus();
		}

		if ( ImGui::Begin( menuWinTitle, &showThisMenu, menuWinFlags ) )
		{
			ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg;
			if ( numBindings > 0 && ImGui::BeginTable( "AllBindingsForCommand", 2, tableFlags ) ) {
				ImGui::TableSetupColumn("command", ImGuiTableColumnFlags_WidthStretch);
				ImGui::TableSetupColumn("buttons", ImGuiTableColumnFlags_WidthFixed);
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex( 0 );

				// turn the next button (Unbind all) red
				ImGui::PushStyleColor( ImGuiCol_Button, RedButtonColor );
				ImGui::PushStyleColor( ImGuiCol_ButtonHovered, RedButtonHoveredColor );
				ImGui::PushStyleColor( ImGuiCol_ButtonActive,  RedButtonActiveColor );

				ImGui::Indent();
				if ( ImGui::Button( idStr::Format( "Unbind all" ) ) ) {
					selState = BESS_WantClear;
					selectedBinding = BIND_ALL;
				} else {
					ImGui::SetItemTooltip( "Remove all keybindings for %s", displayName.c_str() );
				}

				ImGui::Unindent();
				ImGui::PopStyleColor(3); // return to normal button color

				ImGui::TableSetColumnIndex( 1 );

				float helpHoverWidth = ImGui::CalcTextSize("(?)").x;
				float offset = ImGui::GetContentRegionAvail().x - helpHoverWidth;
				ImGui::SetCursorPosX( ImGui::GetCursorPosX() + offset );
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled( "(?)" );
				if ( ImGui::BeginItemTooltip() ) {
					ImGui::PushTextWrapPos( ImGui::GetFontSize() * 35.0f );
					ImGui::Text( "You can close this window with Escape (or %s) or by clicking the little (x) button or by clicking the [++] button again.",
								 GetGamepadCancelButtonNames() );
					ImGui::PopTextWrapPos();
					ImGui::EndTooltip();
				}

				ImGui::Spacing();

				ImU32 highlightRowColor = 0;
				if ( selectedBinding == BIND_ALL ) {
					highlightRowColor = ImGui::GetColorU32( ImGui::GetStyleColorVec4(ImGuiCol_HeaderHovered) );
				}

				ImGui::Indent( fontSize * 0.5f );

				for ( int bnd = 0; bnd < numBindings; ++bnd ) {
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex( 0 );

					ImGui::PushID( bnd ); // the buttons have the same names in every row, so push the row number as ID

					bool colHasBinding = bindings[bnd].keyNum != -1;
					const char* keyName = "";

					if ( colHasBinding ) {
						keyName = bindings[bnd].keyName.c_str();
						ImGui::AlignTextToFramePadding();
						ImGui::TextUnformatted( keyName );
						AddTooltip( bindings[bnd].internalKeyName.c_str() );
					}

					if ( selectedBinding == BIND_ALL ) {
						// if all bindings are selected from the binding table (for clear all),
						// mark the whole first row here. otherwise, nothing is marked here,
						// as in this window only the buttons are clickble, not the key cells
						ImGui::TableSetBgColor( ImGuiTableBgTarget_CellBg, highlightRowColor );
					}

					ImGui::TableNextColumn();
					if ( colHasBinding ) {
						if ( ImGui::Button( "Rebind" ) ) {
							selState = BESS_WantBind;
							selectedBinding = bnd;
						} else {
							ImGui::SetItemTooltip( "Unbind '%s' and bind another key to %s", keyName, displayName.c_str() );
						}
						ImGui::SameLine();
						ImGui::SetCursorPosX( ImGui::GetCursorPosX() + fontSize*0.5f );
						if ( ImGui::Button( "Unbind" ) ) {
							selState = BESS_WantClear;
							selectedBinding = bnd;
						} else {
							ImGui::SetItemTooltip( "Unbind key '%s' from %s", keyName, displayName.c_str() );
						}
					} else {
						if ( ImGui::Button( "Bind" ) ) {
							selState = BESS_WantBind;
							selectedBinding = bnd;
						} else {
							ImGui::SetItemTooltip( "Set a keybinding for %s", displayName.c_str() );
						}
					}

					ImGui::PopID(); // bnd
				}

				ImGui::EndTable();
			}

			const char* addBindButtonLabel = (numBindings == 0) ? "Bind a key" : "Bind another key";
			float buttonWidth = ImGui::CalcTextSize(addBindButtonLabel).x + 2.0f * ImGui::GetStyle().FramePadding.x;
			ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - buttonWidth);

			if ( ImGui::Button( addBindButtonLabel ) ) {
				selState = BESS_WantBind;
				selectedBinding = BIND_APPEND;
			} else {
				ImGui::SetItemTooltip( "Add %s keybinding for %s",
									   (numBindings == 0) ? "a" : "another",
									   displayName.c_str() );
			}

			ImVec2 winSize = ImGui::GetWindowSize();
			ImRect winRect;
			winRect.Min = ImGui::GetWindowPos();
			winRect.Max = winRect.Min + winSize;
			ImRect workRect(viewPort.WorkPos, viewPort.WorkPos + viewPort.WorkSize);

			if ( !workRect.Contains(winRect) ) {
				// this window is at least partly outside the visible area of the screen (or SDL window)
				// => move it around so it's completely visible, if possible
				ImRect r_avoid( btnMin, btnMax );
				r_avoid.Expand( ImGui::GetStyle().ItemInnerSpacing );

				ImGuiDir dir = ImGuiDir_Right;
				ImVec2 newWinPos = ImGui::FindBestWindowPosForPopupEx( ImVec2(btnMin.x, btnMax.y),
							winSize, &dir, workRect, r_avoid, ImGuiPopupPositionPolicy_Default );
				ImVec2 posDiff = newWinPos - winPos;
				if ( fabsf(posDiff.x) > 2.0f || fabsf(posDiff.y) > 2.0f ) {
					winPos = newWinPos;
					ImGui::SetWindowPos( newWinPos );
				}
			}

			// allow closing this window with escape
			if ( ImGui::IsWindowFocused() && IsCancelKeyPressed() ) {
				showThisMenu = false;
			}
		}
		ImGui::End();

		return showThisMenu;
	}

	BindingEntrySelectionState Draw( int bindRowNum, const BindingEntrySelectionState oldSelState )
	{
		if ( IsHeading() ) {
			ImGui::SeparatorText( displayName );
			if ( description ) {
				AddDescrTooltip( description );
			}
		} else {
			ImGui::PushID( command );

			ImGui::TableNextRow( 0, ImGui::GetFrameHeightWithSpacing() );
			ImGui::TableSetColumnIndex( 0 );
			ImGui::AlignTextToFramePadding();

			// the first column (with the display name in it) gets a different background color
			ImGui::TableSetBgColor( ImGuiTableBgTarget_CellBg, displayNameBGColor );

			BindingEntrySelectionState newSelState = oldSelState;

			// not really using the selectable feature, mostly making it selectable
			// so keyboard/gamepad navigation works
			ImGui::Selectable( "##cmd", false, 0 );

			UpdateSelectionState( BIND_ALL, newSelState );

			ImGui::SameLine();
			ImGui::TextUnformatted( displayName );

			AddTooltip( command );

			if ( description ) {
				AddDescrTooltip( description );
			}

			const int numBindingColumns = imgui_numBindingColumns.GetInteger();
			int numBindings = bindings.Num();
			for ( int bnd=0; bnd < numBindingColumns ; ++bnd ) {
				ImGui::TableSetColumnIndex( bnd+1 );

				bool colHasBinding = (bnd < numBindings) && bindings[bnd].keyNum != -1;
				char selTxt[128];
				if ( colHasBinding ) {
					D3_snprintfC99( selTxt, sizeof(selTxt), "%s###%d", bindings[bnd].keyName.c_str(), bnd );
				} else {
					D3_snprintfC99( selTxt, sizeof(selTxt), "###%d", bnd );
				}
				ImGui::Selectable( selTxt, false, 0 );
				UpdateSelectionState( bnd, newSelState );

				if ( colHasBinding ) {
					AddTooltip( bindings[bnd].internalKeyName.c_str() );
				}
			}

			ImGui::TableSetColumnIndex( numBindingColumns + 1 );
			// the last column contains a "++" button that opens a window that lists all bindings
			// for this rows command (including ones not listed in the table because of lack of columns)
			// if there actually are more bindings than columns, the button is red, else it has the default color
			// clicking the button again will close the window, and the buttons color depends on whether
			// its window is open or not. only one such window can be open at at time, clicking the
			// button in another row closes the current window and opens a new one
			static int  showAllBindingsMenuRowNum = -1;
			bool allBindWinWasOpen = (showAllBindingsMenuRowNum == bindRowNum);
			int styleColorsToPop = 0;
			if ( numBindings <= numBindingColumns ) {
				if ( allBindWinWasOpen ) {
					// if the all bindings menu/window is showed for this entry,
					// the button is "active" => switch its normal and hovered colors
					ImVec4 btnColor = ImGui::GetStyleColorVec4( ImGuiCol_ButtonHovered );
					ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_Button) );
					ImGui::PushStyleColor( ImGuiCol_Button, btnColor );
					styleColorsToPop = 2;
				}
			} else { // more bindings than can be shown in the table => make ++ button red
				ImGui::PushStyleColor( ImGuiCol_Button, allBindWinWasOpen ? RedButtonHoveredColor : RedButtonColor );
				ImGui::PushStyleColor( ImGuiCol_ButtonHovered, allBindWinWasOpen ? RedButtonColor : RedButtonHoveredColor );
				ImGui::PushStyleColor( ImGuiCol_ButtonActive, RedButtonActiveColor );
				styleColorsToPop = 3;
			}

			// TODO: close the window if another row has been selected (or used to create/delete a binding or whatever)?
			bool newOpen = false;
			if ( ImGui::Button( "++" ) ) {
				showAllBindingsMenuRowNum = allBindWinWasOpen ? -1 : bindRowNum;
				newOpen = true;
				CompactBindings();
			}
			if ( ImGui::IsItemFocused() && newSelState != BESS_NotSelected ) {
				newSelState = BESS_NotSelected;
			}
			ImVec2 btnMin = ImGui::GetItemRectMin();
			ImVec2 btnMax = ImGui::GetItemRectMax();
			if ( numBindings > numBindingColumns ) {
				ImGui::SetItemTooltip( "There are additional bindings for %s.\nClick here to show all its bindings.", displayName.c_str() );
			} else {
				ImGui::SetItemTooltip( "Show all bindings for %s in a list", displayName.c_str() );
			}

			if ( styleColorsToPop > 0 ) {
				ImGui::PopStyleColor( styleColorsToPop ); // restore button colors
			}

			if ( showAllBindingsMenuRowNum == bindRowNum ) {
				ImGui::SetNextWindowBgAlpha( 1.0f );
				if ( !DrawAllBindingsWindow( newSelState, newOpen, btnMin, btnMax ) ) {
					showAllBindingsMenuRowNum = -1;
					CompactBindings();
				}
			}

			ImGui::PopID();

			if ( newSelState == BESS_NotSelected ) {
				selectedBinding = BIND_NONE;
			}
			return newSelState;
		}
		return BESS_NotSelected;
	}

	void Bind( int keyNum ) {
		if ( keyNum >= 0 ) {
			idKeyInput::SetBinding( keyNum, command );
		}
	}

	void Unbind( int keyNum ) {
		if ( keyNum >= 0 ) {
			idKeyInput::SetBinding( keyNum, "" );
		}
	}

	BindingEntrySelectionState HandleClearPopup( const char* popupName, bool newOpen )
	{
		BindingEntrySelectionState ret = BESS_WantClear;
		const int selectedBinding = this->selectedBinding;

		if ( ImGui::BeginPopupModal( popupName, NULL, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			if ( selectedBinding == BIND_ALL ) {
				ImGui::Text( "Clear all keybindings for %s ?", displayName.c_str() );
			} else {
				ImGui::Text( "Unbind key '%s' from command %s ?",
							 bindings[selectedBinding].keyName.c_str(), displayName.c_str() );
			}

			ImGui::NewLine();
			ImGui::Text( "Press Enter (or %s) to confirm, or\nEscape (or %s) to cancel.",
						 GetGamepadBindNowButtonName(), GetGamepadCancelButtonNames() );
			ImGui::NewLine();

			// center the Ok and Cancel buttons
			float dialogButtonWidth = CalcDialogButtonWidth();
			float spaceBetweenButtons = ImGui::GetFontSize();
			float buttonOffset = (ImGui::GetWindowWidth() - 2.0f*dialogButtonWidth - spaceBetweenButtons) * 0.5f;
			ImGui::SetCursorPosX( buttonOffset );

			bool confirmedByKey = false;
			if ( !newOpen && !ImGui::IsAnyItemFocused() ) {
				// if no item is focused (=> not using keyboard or gamepad navigation to select
				//  [Ok] or [Cancel] button), check if Enter has been pressed to confirm deletion
				// (otherwise, enter can be used to chose the selected button)
				// also, don't do this when just opened, because then enter might still
				// be pressed from selecting the Unbind button in the AllBindingsWindow
				confirmedByKey = IsConfirmKeyPressed();
			}
			if ( ImGui::Button( "Ok", ImVec2(dialogButtonWidth, 0) ) || confirmedByKey ) {
				if ( selectedBinding == BIND_ALL ) {
					for ( BoundKey& bk : bindings ) {
						Unbind( bk.keyNum );
					}
					bindings.SetNum( 0, false );
					// don't select all columns after they have been cleared,
					// instead only select the first, good point to add a new binding
					this->selectedBinding = 0;
				} else {
					Unbind( bindings[selectedBinding].keyNum );
					if ( selectedBinding == imgui_numBindingColumns.GetInteger() - 1 ) {
						// when removing the binding of the last column visible
						// in the big binding table, remove that entry so
						// the next one not visible there can take its place
						RemoveBindingEntry( selectedBinding );
					} else {
						bindings[selectedBinding].Clear();
					}
				}

				ImGui::CloseCurrentPopup();
				ret = BESS_Selected;
			}
			ImGui::SetItemDefaultFocus();

			ImGui::SameLine( 0.0f, spaceBetweenButtons );
			if ( ImGui::Button( "Cancel", ImVec2(dialogButtonWidth, 0) ) || IsCancelKeyPressed() ) {
				ImGui::CloseCurrentPopup();
				ret = BESS_Selected;
			}

			ImGui::EndPopup();
		}

		return ret;
	}


	void AddKeyBinding( int keyNum )
	{
		assert( selectedBinding != -1 );
		Bind( keyNum );

		const int numBindingColumns = imgui_numBindingColumns.GetInteger();

		int numBindings = bindings.Num();
		if ( selectedBinding == BIND_ALL || selectedBinding == BIND_APPEND ) {
			for ( int i=0; i < numBindings; ++i ) {
				// if there's an empty column, use that
				if ( bindings[i].keyNum == -1 ) {
					bindings[i].Set( keyNum );
					// select the column this was inserted into
					selectedBinding = i;

					return;
				}
			}
			if ( numBindings < numBindingColumns || selectedBinding == BIND_APPEND ) {
				// just append an entry to bindings
				bindings.Append( BoundKey(keyNum) );
				selectedBinding = numBindings;
			} else {
				// insert in last column of table so it's visible
				// (but don't remove any elements from bindings!)
				bindings.Insert( BoundKey(keyNum), numBindingColumns-1 );
				selectedBinding = numBindingColumns-1;
			}
		} else {
			int selectedBinding = this->selectedBinding;
			assert( selectedBinding >= 0 );
			if ( selectedBinding < numBindings ) {
				Unbind( bindings[selectedBinding].keyNum );
				bindings[selectedBinding].Set( keyNum );
			} else  {
				if ( selectedBinding > numBindings ) {
					// apparently a column with other unset columns before it was selected
					// => add enough empty columns
					bindings.SetNum( selectedBinding, false );
				}
				bindings.Append( BoundKey(keyNum) );
			}
		}
	}

	void RemoveKeyBinding( int keyNum )
	{
		int delPos = -1;
		int numBindings = bindings.Num();
		for ( int i = 0; i < numBindings; ++i ) {
			if ( bindings[i].keyNum == keyNum ) {
				delPos = i;
				break;
			}
		}
		if ( delPos != -1 ) {
			Unbind( keyNum );
			RemoveBindingEntry( delPos );
		}
	}


	BindingEntrySelectionState HandleBindPopup( const char* popupName, bool newOpen )
	{
		BindingEntrySelectionState ret = BESS_WantBind;
		const int selectedBinding = this->selectedBinding;
		assert(selectedBinding == BIND_ALL || selectedBinding == BIND_APPEND || selectedBinding >= 0);

		ImGuiIO& io = ImGui::GetIO();

		if ( newOpen ) {
			D3::ImGuiHooks::SetKeyBindMode( true );

			// disable keyboard and gamepad input while the bind popup is open
			// (the mouse can still be used to click the Cancel button, and Escape
			//  and Gamepad Start will be handled specially as well to allow canceling)
			io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
		}

		if ( ImGui::BeginPopupModal( popupName, NULL, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			if ( selectedBinding < 0 || selectedBinding >= bindings.Num()
				|| bindings[selectedBinding].keyNum == -1 ) {
				// add a binding
				ImGui::Text( "Press a key or button to bind to %s", displayName.c_str() );
			} else {
				// overwrite a binding
				ImGui::Text( "Press a key or button to replace '%s' binding to %s",
							  bindings[selectedBinding].keyName.c_str(), displayName.c_str() );
			}

			ImGui::NewLine();
			ImGui::TextUnformatted( "To bind a mouse button, click it in the following field" );

			const float windowWidth = ImGui::GetWindowWidth();
			ImVec2 clickFieldSize( windowWidth * 0.8f, ImGui::GetTextLineHeightWithSpacing() * 4.0f );
			ImGui::SetCursorPosX( windowWidth * 0.1f );

			ImGui::Button( "###clickField", clickFieldSize );
			bool clickFieldHovered = ImGui::IsItemHovered();

			ImGui::NewLine();
			ImGui::Text( "... or press Escape (or %s) to cancel.", GetGamepadStartName() );

			ImGui::NewLine();
			// center the Cancel button
			float dialogButtonWidth = CalcDialogButtonWidth();
			float buttonOffset = (windowWidth - dialogButtonWidth) * 0.5f;
			ImGui::SetCursorPosX( buttonOffset );

			// Note: gamepad Start also generates K_ESCAPE in dhewm3
			if ( ImGui::Button( "Cancel", ImVec2(dialogButtonWidth, 0) ) || idKeyInput::IsDown( K_ESCAPE ) ) {
				ImGui::CloseCurrentPopup();
				ret = BESS_Selected;
				io.ConfigFlags |= (ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
				D3::ImGuiHooks::SetKeyBindMode( false );
			} else if ( !newOpen ) {
				// find out if any key is pressed and bind that (except for Esc which can't be
				// bound and is already handled though IsCancelKeyPressed() above)
				// (but don't run this when the popup has just been opened, because then
				//  the key that opened this, likely Enter, is still registered as pressed)

				int pressedKey = -1;

				for ( int k = 1; k < K_LAST_KEY; ++k ) {
					if ( k == K_ESCAPE || k == K_JOY_BTN_START || k == K_CONSOLE )
						continue; // unbindable keys
					if ( !clickFieldHovered && k >= K_MOUSE1 && k <= K_MOUSE3 )
						continue; // mouse buttons must be clicked within the field to bind them

					if ( idKeyInput::IsDown( k ) ) {
						pressedKey = k;
						break;
					}
				}

				if ( pressedKey != -1 ) {
					// idKeyInput::IsDown() has a special case to return true for
					// K_CTRL also when K_RIGHT_CTRL is pressed, same for K_(RIGHT_)SHIFT
					// (but not the other way around). add extra check for that, because
					// when binding keys the distinction is important.
					if ( pressedKey == K_CTRL && idKeyInput::IsDown( K_RIGHT_CTRL ) ) {
						pressedKey = K_RIGHT_CTRL;
					} else if ( pressedKey == K_SHIFT && idKeyInput::IsDown( K_RIGHT_SHIFT ) ) {
						pressedKey = K_RIGHT_SHIFT;
					}

					D3::ImGuiHooks::SetKeyBindMode( false );

					const char* oldBinding = idKeyInput::GetBinding( pressedKey );
					if ( oldBinding[0] == '\0' ) {
						// that key isn't bound yet, hooray!
						AddKeyBinding( pressedKey );
						ret = BESS_Selected;
					} else {
						// Doom3 says: already bound!
						BindingEntry* oldBE = FindBindingEntryForKey( pressedKey );
						if ( oldBE == this ) {
							// that key is already bound to this command, show warning, otherwise do nothing
							const char* keyName = GetKeyName( pressedKey );
							idStr warning = idStr::Format( "Key '%s' is already bound to this command (%s)!",
									keyName, displayName.c_str() );
							D3::ImGuiHooks::ShowWarningOverlay( warning );
							ret = BESS_Selected;
							// TODO: select column with that specific binding?
						} else {
							// that key is already bound to some other command, show confirmation popup
							rebindKeyNum = pressedKey;
							rebindOtherEntry = oldBE; // NULL for commands this menu doesn't know!

							ret = BESS_WantRebind;
						}
					}

					ImGui::CloseCurrentPopup();
					io.ConfigFlags |= (ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
				}
			}
			ImGui::EndPopup();
		}

		return ret;
	}

	BindingEntrySelectionState HandleRebindPopup( const char* popupName, bool newOpen )
	{
		BindingEntrySelectionState ret = BESS_WantRebind;

		if ( ImGui::BeginPopupModal( popupName, NULL, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			const char* keyName = GetKeyName( rebindKeyNum );

			if ( rebindOtherEntry != nullptr ) {
				ImGui::Text( "Key '%s' is already bound to command %s !\nBind to %s instead?",
				             keyName, rebindOtherEntry->displayName.c_str(), displayName.c_str() );
			} else {
				const char* commandName = idKeyInput::GetBinding( rebindKeyNum );
				ImGui::Text( "Key '%s' is already bound to command '%s'\n (not handled by this menu)!\nBind to %s instead?",
				             keyName, commandName, displayName.c_str() );
			}

			ImGui::NewLine();
			ImGui::Text( "Press Enter (or %s) to confirm,\nor Escape (or %s) to cancel.",
						 GetGamepadBindNowButtonName(), GetGamepadCancelButtonNames() );
			ImGui::NewLine();

			// center the Ok and Cancel buttons
			float dialogButtonWidth = CalcDialogButtonWidth();
			float spaceBetweenButtons = ImGui::GetFontSize();
			float buttonOffset = (ImGui::GetWindowWidth() - 2.0f*dialogButtonWidth - spaceBetweenButtons) * 0.5f;
			ImGui::SetCursorPosX( buttonOffset );

			bool confirmedByKey = false;
			if ( !newOpen && !ImGui::IsAnyItemFocused() ) {
				// if no item is focused (=> not using keyboard or gamepad navigation to select
				//  [Ok] or [Cancel] button), check if Enter has been pressed to confirm deletion
				// (otherwise, enter can be used to chose the selected button)
				// but don't do this when just opened, because then enter might still
				// be pressed from trying to bind Enter in the BindPopup
				confirmedByKey = IsConfirmKeyPressed();
			}

			if ( ImGui::Button( "Ok", ImVec2(dialogButtonWidth, 0) ) || confirmedByKey ) {
				if ( rebindOtherEntry != nullptr ) {
					rebindOtherEntry->RemoveKeyBinding( rebindKeyNum );
				}
				// Note: AddKeyBinding() eventually calls idKeyInput::SetBinding()
				//   which implicitly unbinds the old binding when it sets the new one,
				//   so for the rebindOtherEntry == nullptr case there's nothing else to do
				AddKeyBinding( rebindKeyNum );

				rebindOtherEntry = nullptr;
				rebindKeyNum = -1;

				ImGui::CloseCurrentPopup();
				ret = BESS_Selected;
			}
			ImGui::SetItemDefaultFocus();

			ImGui::SameLine( 0.0f, spaceBetweenButtons );
			if ( ImGui::Button( "Cancel", ImVec2(dialogButtonWidth, 0) ) || IsCancelKeyPressed() ) {
				rebindOtherEntry = nullptr;
				rebindKeyNum = -1;

				ImGui::CloseCurrentPopup();
				ret = BESS_Selected;
			}

			ImGui::EndPopup();
		}

		return ret;
	}

	void HandlePopup( BindingEntrySelectionState& selectionState )
	{
		assert(selectedBinding != BIND_NONE);
		const char* popupName = nullptr;

		if ( selectionState == BESS_WantClear ) {
			if ( bindings.Num() == 0 || selectedBinding >= bindings.Num()
				|| ( selectedBinding < 0 && selectedBinding != BIND_ALL )
				|| ( selectedBinding >= 0 && bindings[selectedBinding].keyNum == -1 ) ) {
				// there are no bindings at all for this command, or at least not in the selected column
				// => don't show popup, but keep the cell selected
				selectionState = BESS_Selected;
				return;
			}
			popupName = (selectedBinding == BIND_ALL) ? "Unbind keys" : "Unbind key";
		} else if ( selectionState == BESS_WantBind ) {
			popupName = "Bind key";
		} else {
			assert( selectionState == BESS_WantRebind );
			popupName = "Confirm rebinding key";
		}

		static bool popupOpened = false;
		bool newOpen = false;
		if ( !popupOpened ) {
			ImGui::OpenPopup( popupName );
			popupOpened = true;
			newOpen = true;
		}
		ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f) );

		// with the default rounding the modal popup edges don't look rounded at all
		ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 4.0f );

		BindingEntrySelectionState newSelState = BESS_Selected;
		if ( selectionState == BESS_WantClear ) {
			newSelState = HandleClearPopup( popupName, newOpen );
		} else if ( selectionState == BESS_WantBind ) {
			newSelState = HandleBindPopup( popupName, newOpen );
		} else {
			newSelState = HandleRebindPopup( popupName, newOpen );
		}

		ImGui::PopStyleVar(); // ImGuiStyleVar_WindowRounding

		if ( newSelState != selectionState ) {
			popupOpened = false;
			selectionState = newSelState;
		}
	}

};

const idDict* GetEntityDefDict( const char* name )
{
	const idDecl* decl = declManager->FindType( DECL_ENTITYDEF, name, false );
	const idDeclEntityDef* entDef = static_cast<const idDeclEntityDef*>( decl );
	return (entDef != nullptr) ? &entDef->dict : nullptr;
}

static idList<BindingEntry> bindingEntries;
static int firstObscureEntryIndex = 0;
static bool bindingsMenuAlreadyOpen = false;

// return NULL if not currently bound to anything
static BindingEntry* FindBindingEntryForKey( int keyNum )
{
	for ( BindingEntry& be : bindingEntries ) {
		for ( const BoundKey& bk : be.bindings ) {
			if ( bk.keyNum == keyNum ) {
				return &be;
			}
		}
	}
	return nullptr;
}

static void InitBindingEntries()
{
	bindingsMenuAlreadyOpen = false;

	bindingEntries.Clear();

	const BindingEntryTemplate betsMoveLookAttack[] = {
		{ "_forward",       "Forward"    , "#str_02100" },
		{ "_back",          "Backpedal"  , "#str_02101" },
		{ "_moveLeft",      "Move Left"  , "#str_02102" },
		{ "_moveRight",     "Move Right" , "#str_02103" },
		{ "_moveUp",        "Jump"       , "#str_02104" },
		{ "_moveDown",      "Crouch"     , "#str_02105" },
		{ "_left",          "Turn Left"  , "#str_02106" },
		{ "_right",         "Turn Right" , "#str_02107" },

		{ "_speed",         "Sprint"     , "#str_02109" },

		{ "_strafe",        "Strafe"     , "#str_02108" },

		{ "_lookUp",        "Look Up"    , "#str_02116" },
		{ "_lookDown",      "Look Down"  , "#str_02117" },

		{ "_mlook",         "Mouse Look" , "#str_02118", "only really relevant if in_freeLook = 0" },
		{ "_impulse18",     "Center View", "#str_02119" },

		{ nullptr,          "Attack"     , "#str_02112" },

		{ "_attack",        "Attack"     , "#str_02112" },
		{ "_impulse13",     "Reload"     , "#str_02115" },
		{ "_impulse15",     "Prev. Weapon" , "#str_02113" },
		{ "_impulse14",     "Next Weapon"  , "#str_02114" },
		{ "_zoom",          "Zoom View"    , "#str_02120" },
		{ "clientDropWeapon", "Drop Weapon", "#str_04071" },

		// also the heading for weapons, but the weapons entries are generated below..
		{ nullptr,          "Weapons"    , "#str_01416" },
	};

	const BindingEntryTemplate betsOther[] = {
		{ nullptr,          "Other"          , "#str_04064" }, // TODO: or "#str_02406"	"Misc"

		{ "_impulse19",     "PDA / Score"    , "#str_04066" },
		{ "dhewm3Settings", "dhewm3 settings menu", nullptr },
		{ "savegame quick", "Quick Save"     , "#str_04067" },
		{ "loadgame quick", "Quick Load"     , "#str_04068" },
		{ "screenshot",     "Screenshot"     , "#str_04069" },
		{ "voiceTalk",      "Talk (voice control)", nullptr }, // Code Modification - Voice Controls
		{ "clientMessageMode",   "Chat"      , "#str_02068" },
		{ "clientMessageMode 1", "Team Chat" , "#str_02122" },
		{ "_impulse20",     "Toggle Team"    , "#str_04070" },
		{ "_impulse22",     "Spectate"       , "#str_02125" },
		{ "_impulse17",     "Ready"          , "#str_02126" },
		{ "_impulse28",     "Vote Yes"       , "#str_02127" },
		{ "_impulse29",     "Vote No"        , "#str_02128" },
		{ "_impulse40",     "Use Vehicle"    , nullptr },
	};

	int numReserve = IM_ARRAYSIZE(betsMoveLookAttack) + IM_ARRAYSIZE(betsOther);
	numReserve += 16; // up to 14 weapons + weaponheading + moveLookHeading
	numReserve += 43; // the remaining "obscure" impulses
	if(bindingEntries.NumAllocated() < numReserve) {
		bindingEntries.Resize( numReserve );
	}

	idStr moveLookHeading = GetLocalizedString( "#str_02404", "Move" );
	moveLookHeading += " / ";
	moveLookHeading += GetLocalizedString( "#str_02403", "Look" );

	bindingEntries.Append( BindingEntry( moveLookHeading ) );

	for ( const BindingEntryTemplate& bet : betsMoveLookAttack ) {
		bindingEntries.Append( BindingEntry( bet ) );
	}

	// player.def defines, in player_base, used by player_doommarine and player_doommarine_mp (and player_doommarine_ctf),
	// "def_weapon0"  "weapon_fists", "def_weapon1"  "weapon_pistol" etc
	// => get all those definitions (up to MAX_WEAPONS=16) from Player, and then
	//    get the entities for the corresponding keys ("weapon_fists" etc),
	//    which should have an entry like "inv_name"  "Pistol" (could also be #str_00100207 though!)

	// hardcorps uses: idCVar pm_character("pm_character", "0", CVAR_GAME | CVAR_BOOL, "Change Player character. 1 = Scarlet. 0 = Doom Marine");
	// but I guess (hope) they use the same weapons..
	const idDict* playerDict = GetEntityDefDict( "player_doommarine" );
	// Code Modification - Precache Spawns: while a level runs, asking for an entityDef loads its model, animations and sounds.
	// The multiplayer marine is in no singleplayer level, so opening this page stopped the game for a third of a second.
	// Only the name of RoE's chainsaw, which is multiplayer only, is missing then
	const bool singlePlayerLevel = session->GetCurrentMapName()[0] != '\0' && !idAsyncNetwork::IsActive();
	const idDict* playerDictMP = singlePlayerLevel ? nullptr : GetEntityDefDict( "player_doommarine_mp" );
	// End of Code Modification - Precache Spawns
	bool impulse27used = false;
	for ( int i = 0; i <= 13; ++i ) {
		int weapNum = i;
		int impulseNum = i;
		if (i == 13) {
			// Hack: D3XP uses def_weapon18 for (MP-only) weapon_chainsaw
			//  and the corresponding impulse is _impulse27
			// (otherwise def_weaponX corresponds to _impulseX)
			weapNum = 18;
			impulseNum = 27;
		}

		idStr defWeapName = idStr::Format( "def_weapon%d", weapNum );

		const char* weapName = playerDict->GetString( defWeapName, nullptr );
		if ( (weapName == nullptr || weapName[0] == '\0') && playerDictMP != nullptr ) {
			weapName = playerDictMP->GetString( defWeapName, nullptr );
		}

		// TODO: could also handle weapontoggles, in playerDict(MP):
		// "weapontoggle1"		"2,1" // _impulse1 toggles between def_weapon2 and def_weapon1
		// "weapontoggle4"		"5,4" // _impulse4 toggles between def_weapon5 and def_weapon4

		// note: weapon_PDA is skipped, because the generic open PDA action is _impulse19
		if ( weapName != nullptr && weapName[0] != '\0'
			 && idStr::Icmp( weapName, "weapon_pda" ) != 0 ) {
			const idDict* weapDict = GetEntityDefDict( weapName );
			if ( weapDict != nullptr ) {
				const char* displayName = weapDict->GetString( "inv_name", nullptr );
				if ( displayName == nullptr ) {
					displayName = weapName;
				} else if ( idStr::Cmpn( displayName, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ) {
					displayName = GetLocalizedString( displayName, weapName );
				}
				bindingEntries.Append( BindingEntry( idStr::Format("_impulse%d", impulseNum), displayName ) );
				if ( impulseNum == 27 )
					impulse27used = true;
			}
		}
	}

	for ( const BindingEntryTemplate& bet : betsOther ) {
		bindingEntries.Append( BindingEntry( bet ) );
	}

	firstObscureEntryIndex = bindingEntries.Num();

	bindingEntries.Append( BindingEntry( "_impulse16", "_impulse16" ) );
	bindingEntries.Append( BindingEntry( "_impulse21", "_impulse21" ) );
	// _impulse22 is "spectate", handled in "Other" section
	bindingEntries.Append( BindingEntry( "_impulse23", "_impulse23" ) );
	bindingEntries.Append( BindingEntry( "_impulse24", "_impulse24" ) );
	bindingEntries.Append( BindingEntry( "_impulse25", "_impulse25",
			"In RoE's Capture The Flag with si_midnight = 2, this appears to toggle some kind of light" ) );
	bindingEntries.Append( BindingEntry( "_impulse26", "_impulse26" ) );
	if ( !impulse27used ) {
		bindingEntries.Append( BindingEntry( "_impulse27", "_impulse27" ) );
	}
	for ( int i=28; i <= 63; ++i ) {
		if ( i == 40 ) // _impulse40 is "use vehicle", handled above in "Other" section
			continue;

		idStr impName = idStr::Format( "_impulse%d", i );
		bindingEntries.Append( BindingEntry( impName, impName ) );
	}
}

// this initialization should be done every time the bindings tab is opened,
// in case the bindings have been changed in the mean time (through console or classic menu)
static void UpdateKeyBindingsInEntries() {

	for ( BindingEntry& be : bindingEntries ) {
		be.bindings.SetNum( 0, false );
	}

	for ( int k = 1; k < K_LAST_KEY; ++k ) {
		if ( k == K_ESCAPE || k == K_JOY_BTN_START || k == K_CONSOLE ) {
			continue; // unbindable keys
		}

		const char* binding = idKeyInput::GetBinding( k );
		if ( binding[0] != '\0' ) {
			for ( BindingEntry& be : bindingEntries ) {
				if ( be.command.Icmp( binding ) == 0 ) {
					be.bindings.Append( BoundKey( k ) );
					break;
				}
			}
		}
	}
}


static void DrawBindingsMenu()
{
	if ( !bindingsMenuAlreadyOpen ) { // TODO: could go into some init function
		UpdateKeyBindingsInEntries();
		bindingsMenuAlreadyOpen = true;
	}

	ImGui::Spacing();

	int numBindingColumns = imgui_numBindingColumns.GetInteger();

	{
		// the InputInt will look kinda like this:
		// [10] [-] [+] Number of Binding columns...
		// the [-] and [+] buttons have size GetFrameHeight()^2
		// calculate the width it needs (without the "Number of ..." text)
		// for the text input field not too look too big
		const ImGuiStyle& st = ImGui::GetStyle();
		float w = ImGui::CalcTextSize("10").x;
		w += 2.0f * (ImGui::GetFrameHeight() + st.FramePadding.x + st.ItemInnerSpacing.x);
		ImGui::SetNextItemWidth(w);

		if ( ImGui::InputInt( "Number of Binding columns to show", &numBindingColumns ) ) {
			imgui_numBindingColumns.SetInteger( numBindingColumns );
		}

		numBindingColumns = idMath::ClampInt( 1, 10, numBindingColumns );

		// calculate the background color for the first column of the key binding tables
		// (it contains the command, while the other columns contain the keys bound to that command)
		displayNameBGColor = ImGui::GetColorU32( ImGuiCol_TableHeaderBg, 0.5f );


		if ( ImGui::TreeNode("Usage Help") ) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);

			ImGui::TextWrapped( "Double click a keybinding entry below to bind a (different) key, or select it by clicking it once or navigating to it with cursor keys or gamepad and pressing Enter (or %s) to (re)bind it.",
			                    GetGamepadBindNowButtonName() );
			ImGui::TextWrapped( "Remove a key binding (unbind) by selecting it and pressing Backspace or Delete (or %s).",
			                    GetGamepadUnbindButtonName() );
			ImGui::TextWrapped( "If you select the first column (with the command name), you can unbind all keybindings for that command, or add another keybinding for it without overwriting an existing one." );
			ImGui::TextWrapped( "You can unselect the currently selected binding by clicking it again or by pressing Escape (or %s).",
			                    GetGamepadCancelButtonNames() );
			ImGui::TextWrapped( "The [++] button on the right opens (or closes) a window that shows all keys bound to the corresponding command (even if it's more than the number of binding columns) and has buttons to configure them. It's red when there actually are more key bound than can be shown in the columns of this window." );

			ImGui::PopStyleColor(); // ImGuiCol_Text
			ImGui::TreePop();
		} else {
			AddTooltip( "Click to show help text" );
		}
	}

	static int selectedRow = -1;
	static BindingEntrySelectionState selectionState = BESS_NotSelected;

	// make the key column entries in the bindings table center-aligned instead of left-aligned
	ImGui::PushStyleVar( ImGuiStyleVar_SelectableTextAlign, ImVec2(0.5f, 0.0f) );

	ImU32 borderCol = ImGui::GetColorU32( ImGuiCol_TableBorderLight, 0.5f );
	ImGui::PushStyleColor( ImGuiCol_TableBorderLight, borderCol );

	ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;

	// inTable: are we currently adding elements to a table of bindings?
	//  (we're not when adding a heading from bindingEntries: existing tables are ended
	//   before a heading and a new table is started afterwards)
	bool inTable = false;
	// did the last ImGui::BeginTable() call return true (or is it not currently visible)?
	// (init to true so the first heading before any bindings is shown)
	bool lastBeginTable = true;
	int tableNum = 1;

	const ImVec2 defFramePadding = ImGui::GetStyle().FramePadding;
	const float commandColumnWidth = ImGui::CalcTextSize( "dhewm3 settings menu" ).x + defFramePadding.x * 2.0f;
	const float overflowColumnWidth = ImGui::CalcTextSize( "++" ).x + defFramePadding.x * 2.0f;

	// this handles the "regular" binding entries, i.e. everything but the "obscure" impulses list
	for ( int i=0, n=firstObscureEntryIndex; i < n; ++i ) {
		BindingEntry& be = bindingEntries[i];
		bool isHeading = be.IsHeading();
		if ( !isHeading && !inTable ) {
			// there is no WIP table (that has been started but not ended yet)
			// and the current element is a regular bind entry that's supposed
			// to go in a table, so start a new one
			inTable = true;
			char tableID[10];
			D3_snprintfC99( tableID, sizeof(tableID), "bindTab%d", tableNum++ );
			lastBeginTable = ImGui::BeginTable( tableID, numBindingColumns + 2, tableFlags );
			if ( lastBeginTable ) {
				ImGui::TableSetupScrollFreeze(1, 0);
				ImGui::TableSetupColumn( "Command", ImGuiTableColumnFlags_WidthFixed, commandColumnWidth );
				for ( int j=0; j < numBindingColumns; ++j ) {
					char colName[16];
					D3_snprintfC99(colName, sizeof(colName), "binding%d", j);
					ImGui::TableSetupColumn( colName );
				}

				ImGui::TableSetupColumn( "ShowAll", ImGuiTableColumnFlags_WidthFixed, overflowColumnWidth );
			}
		} else if ( isHeading && inTable ) {
			// we've been adding elements to a table (unless lastBeginTable = false) that hasn't
			// been closed with EndTable() yet, but now we're at a heading so the table is done
			if ( lastBeginTable ) {
				ImGui::EndTable();
			}
			inTable = false;
		}

		if ( lastBeginTable ) { // if ImGui::BeginTable() returned false, don't draw its elements
			BindingEntrySelectionState bess = (selectedRow == i) ? selectionState : BESS_NotSelected;
			bess = be.Draw( i, bess );
			if ( bess != BESS_NotSelected ) {
				selectedRow = i;
				selectionState = bess;
			} else if ( selectedRow == i ) {
				// this row was selected, but be.Draw() returned BESS_NotSelected, so unselect it
				selectedRow = -1;
			}
		}
	}
	if ( inTable && lastBeginTable ) {
		// end the last binding table, if any
		ImGui::EndTable();
	}

	const int numBindingEntries = bindingEntries.Num();
	// now the obscure impulses, unless they're hidden
	bool showObscImp = ImGui::CollapsingHeader( "Obscure Impulses" );
	AddDescrTooltip( "_impulseXY commands that are usually unused, but might be used by some mods, e.g. for additional weapons" );
	if (showObscImp) {
		if ( ImGui::BeginTable( "bindTabObsc", numBindingColumns + 2, tableFlags ) ) {
			ImGui::TableSetupScrollFreeze(1, 0);
			ImGui::TableSetupColumn( "Command", ImGuiTableColumnFlags_WidthFixed, commandColumnWidth );
			for ( int j=0; j < numBindingColumns; ++j ) {
				char colName[16];
				D3_snprintfC99(colName, sizeof(colName), "binding%d", j);
				ImGui::TableSetupColumn( colName );
			}

			ImGui::TableSetupColumn( "ShowAll", ImGuiTableColumnFlags_WidthFixed, overflowColumnWidth );

			for ( int i=firstObscureEntryIndex; i < numBindingEntries; ++i ) {
				BindingEntry& be = bindingEntries[i];
				BindingEntrySelectionState bess = (selectedRow == i) ? selectionState : BESS_NotSelected;
				bess = be.Draw( i, bess );
				if ( bess != BESS_NotSelected ) {
					selectedRow = i;
					selectionState = bess;
				} else if ( selectedRow == i ) {
					// this row was selected, but be.Draw() returned BESS_NotSelected, so unselect it
					selectedRow = -1;
				}
			}

			ImGui::EndTable();
		}
	}

	if ( ImGui::IsWindowFocused() && IsCancelKeyPressed() ) {
		// pressing Escape unfocuses whatever entry is focused
		selectedRow = -1;
		// FIXME: the following looks dangerous, but for some reason ImGui doesn't
		//        seem to have a function to unfocus o_O
		ImGui::GetCurrentContext()->NavId = 0;
	}

	ImGui::PopStyleColor(); // ImGuiCol_TableBorderLight
	ImGui::PopStyleVar(); // ImGuiStyleVar_SelectableTextAlign

	// WantBind or WantClear or WantRebind => show a popup
	if ( selectionState > BESS_Selected ) {
		assert(selectedRow >= 0 && selectedRow < numBindingEntries);
		bindingEntries[selectedRow].HandlePopup( selectionState );
	}
}



/****************************
 *                          *
 * Other (CVar-based) Menus *
 *                          *
 ****************************/

static void AddCVarOptionTooltips( const idCVar& cvar, const char* desc = nullptr )
{
	AddTooltip( cvar.GetName() );
	AddDescrTooltip( desc ? desc : cvar.GetDescription() );
}

enum OptionType {
	OT_NONE,
	OT_HEADING, // not an option, just a heading on the page
	OT_BOOL,
	OT_FLOAT,
	OT_INT,
	OT_CUSTOM,  // using a callback in Draw()
};

struct CVarOption {
	typedef void (*DrawCallback)( idCVar& cvar ); // for OT_CUSTOM

	const char* name = nullptr;
	idCVar* cvar = nullptr;
	const char* label = nullptr;
	DrawCallback drawCallback = nullptr;
	OptionType type = OT_NONE;
	// TODO: the following two could be a union, together with drawCallback and possibly others!
	float minVal = 0.0f;
	float maxVal = 0.0f;


	CVarOption() = default;

	CVarOption(const char* _name, const char* _label, OptionType _type, float _minVal = 0.0f, float _maxVal = 0.0f)
	: name(_name), label(_label), type(_type), minVal(_minVal), maxVal(_maxVal)
	{}

	CVarOption(const char* _name, DrawCallback drawCB)
	: name(_name), drawCallback(drawCB), type(OT_CUSTOM)
	{}

	CVarOption(const char* headingLabel) : label(headingLabel), type(OT_HEADING)
	{}

	void Init()
	{
		if (name != NULL) {
			cvar = cvarSystem->Find(name);
		}
	}

	void Draw()
	{
		if (type == OT_HEADING) {
			if (label != NULL) {
				ImGui::SeparatorText( label );
			}
		} else if (cvar != nullptr) {
			switch(type) {
				case OT_BOOL:
				{
					bool b = cvar->GetBool();
					bool bOrig = b;
					ImGui::Checkbox( label, &b );
					AddCVarOptionTooltips( *cvar );
					if (b != bOrig) {
						cvar->SetBool(b);
					}
					break;
				}
				case OT_FLOAT:
				{
					float f = cvar->GetFloat();
					float fOrig = f;
					// TODO: make format configurable?
					NamedSliderFloat(label, &f, minVal, maxVal, "%.2f", 0);
					AddCVarOptionTooltips( *cvar );
					if(f != fOrig) {
						cvar->SetFloat(f);
					}
					break;
				}
				case OT_INT:
				{
					int i = cvar->GetInteger();
					int iOrig = i;
					NamedSliderInt(label, &i, minVal, maxVal);
					AddCVarOptionTooltips( *cvar );
					if (i != iOrig) {
						cvar->SetInteger(i);
					}
					break;
				}
				case OT_CUSTOM:
					if (drawCallback != nullptr) {
						drawCallback(*cvar);
					}
					break;
			}
		}
	}
};

static void InitOptions(CVarOption options[], int numOptions)
{
	for( int i=0; i < numOptions; ++i ) {
		options[i].Init();
	}
}

static void DrawOptions(CVarOption options[], int numOptions)
{
	for( int i=0; i < numOptions; ++i ) {
		options[i].Draw();
	}
}

static CVarOption controlOptions[] = {

	CVarOption("Mouse Settings"),
	CVarOption("sensitivity", "Sensitivity", OT_FLOAT, 0.01f, 30.0f),
	CVarOption("m_smooth", "Smoothing Samples", OT_INT, 1, 8),
	CVarOption("in_lateLook", "Read the mouse right before each picture", OT_BOOL),
	CVarOption("com_lowDelay", "Low delay (don't let finished pictures queue up)", OT_BOOL),
	CVarOption("in_nograb", "Don't grab Mouse Cursor (for debugging/testing)", OT_BOOL),
	CVarOption("m_invertLook", [](idCVar& cvar) {
			int val = cvar.GetInteger();
			if ( NamedCombo( "Invert Mouse Look", &val, "Don't Invert Mouse\0Invert Up/Down\0Invert Left/Right\0Invert Both Directions\0" ) ) {
				cvar.SetInteger( val );
			}
			AddCVarOptionTooltips( cvar, "If you played too many flight sims.." );
		} ),

	CVarOption("Keyboard Settings"),
	CVarOption("in_grabKeyboard", "Grab Keyboard", OT_BOOL),
	CVarOption("in_ignoreConsoleKey", "Don't open console with key between Esc, Tab and 1", OT_BOOL),

	CVarOption("Gamepad Settings"),
	CVarOption("in_useGamepad", "Enable Gamepad Support", OT_BOOL),
	CVarOption("joy_gamepadLayout", [](idCVar& cvar) {
			int sel = cvar.GetInteger() + 1; // -1 .. 3 => 0 .. 4
			int selOrig = sel;
			// -1: auto (needs SDL 2.0.12 or newer), 0: XBox-style, 1: Nintendo-style, 2: PS4/5-style, 3: PS2/3-style
			const char* items[] = { "Auto-Detect", "XBox Controller-like",
					"Nintendo-style", "Playstation 4/5 Controller-like",
					"Playstation 2/3 Controller-like" };
			NamedCombo("Gamepad Layout", &sel, items, IM_ARRAYSIZE(items));
			AddCVarOptionTooltips( cvar, "Button Layout of Gamepad (esp. for the displayed names of the 4 buttons on the right)" );
			if(sel != selOrig) {
				cvar.SetInteger(sel-1);
			}
		}),
	CVarOption("joy_deadZone", "Axis Deadzone", OT_FLOAT, 0.0f, 0.99f),
	CVarOption("joy_triggerThreshold", "Trigger Threshold/Deadzone", OT_FLOAT, 0.0f, 0.99f),
	CVarOption("joy_pitchSpeed", "Pitch speed (for looking up/down)", OT_INT, 60.0f, 600.0f),
	CVarOption("joy_yawSpeed", "Yaw speed (for looking left/right)", OT_INT, 60.0f, 600.0f),
	// TODO: joy_invertLook? (I don't really see the point, one can just bind move stick up to look down)
	CVarOption("joy_gammaLook", "Use logarithmic gamma curve instead of power curve for axes", OT_BOOL),
	CVarOption("joy_powerScale", "If using power curve, this is the exponent", OT_FLOAT, 0.1f, 10.0f), // TODO: what are sensible min/max values?
	// Code Modification - Remaster Options: gamepad comfort features (all off by default)
	CVarOption("g_aimAssist", "Aim Assist (gamepad stick only, singleplayer)", OT_FLOAT, 0.0f, 1.0f),
	CVarOption("joy_rumble", "Rumble Strength (damage and weapons)", OT_FLOAT, 0.0f, 1.0f),
	// End of Code Modification - Remaster Options
	// TODO: joy_dampenlook and joy_deltaPerMSLook ? comment in code says they were "bad idea"
};

struct VidMode {
	idStr label;
	int width;
	int height;
	int mode;

	VidMode() : width(0), height(0), mode(0) {}

	VidMode( int w, int h, int m ) : width(w), height(h), mode(m)  {}

	void Init() {
		if ( mode == -1 ) {
			label = "Custom";
		} else {
			label = idStr::Format( "%4d x %d", width, height );
		}
	}
};

// Code Modification - HDR Setup
static void DrawHDRSetupButton( idCVar& cvar )
{
	if ( ImGui::Button( "Picture Setup..." ) ) {
		// the window closes this menu itself: it would lie over the test pictures
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "hdrSetup\n" );
	}
	AddTooltip( "Fits HDR, the brightness of white and how much you see in the dark to your monitor, with test pictures.\nConsole: hdrSetup" );
}
// End of Code Modification - HDR Setup

static CVarOption videoOptionsImmediately[] = {
	CVarOption( "Options that take effect immediately" ),

	CVarOption( "r_swapInterval", []( idCVar& cvar ) {
		int curVsync = idMath::ClampInt( -1, 1, r_swapInterval.GetInteger() );
		if ( curVsync == -1 ) {
			curVsync = 2;
		}
		if ( NamedCombo( "Vertical Sync", &curVsync, "Disable VSync\0Enable VSync\0Adaptive VSync\0" ) ) {
			if ( curVsync == 2 ) {
				curVsync = -1;
			}
			if ( GLimp_SetSwapInterval( curVsync ) ) {
				r_swapInterval.SetInteger( curVsync );
				// this was just set with GLimp_SetSwapInterval(), no reason to set it again in R_CheckCvars()
				r_swapInterval.ClearModified();
			} else {
				D3::ImGuiHooks::ShowWarningOverlay( "Setting VSync (GL SwapInterval) failed, maybe try another mode" );
			}
		} else {
			AddTooltip( "r_swapInterval" );
		}
		AddDescrTooltip( "Note: Not all GPUs/drivers support Adaptive VSync" );
	} ),
	CVarOption( "image_anisotropy", []( idCVar& cvar ) {
		const char* descr = "Max Texture Anisotropy";
		if ( glConfig.maxTextureAnisotropy > 1 )
		{
			int texAni = cvar.GetInteger();
			const char* fmtStr = (texAni > 1) ? "%d" : "No Anisotropic Filtering";
			NamedSliderInt( "Anisotropic Filtering", &texAni, 1,
			                  glConfig.maxTextureAnisotropy, fmtStr,
			                  ImGuiSliderFlags_AlwaysClamp );
			if ( texAni != cvar.GetInteger() ) {
				cvar.SetInteger( texAni );
			}
		} else {
			ImGui::BeginDisabled();
			int texAni = 0;
			NamedSliderInt( "Anisotropic Filtering", &texAni, 1, 8, "Not supported" );
			ImGui::EndDisabled();
			descr = "Anisotropic filtering is not supported by this system!";
		}
		AddCVarOptionTooltips( cvar, descr );
	} ),
	CVarOption( "r_windowResizable", "Make dhewm3 window resizable", OT_BOOL ),
	CVarOption( "r_brightness", "Brightness", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "r_gamma", "Gamma", OT_FLOAT, 0.5f, 3.0f ),
	CVarOption( "r_gammaInShader", "Apply gamma and brightness in shaders", OT_BOOL ),
	CVarOption( "r_scaleMenusTo43", "Scale fullscreen menus to 4:3", OT_BOOL ),
	CVarOption( "r_screenshotFormat", []( idCVar& cvar ) {
		// "Screenshot format. 0 = TGA (default), 1 = BMP, 2 = PNG, 3 = JPG"
		int curFormat = idMath::ClampInt( 0, 3, cvar.GetInteger() );
		if ( NamedCombo( "Screenshot Format", &curFormat, "TGA\0BMP\0PNG\0JPG\0" ) ) {
			cvar.SetInteger( curFormat );
		}
		AddTooltip( "r_screenshotFormat" );
	} ),
	CVarOption( "r_screenshotPngCompression", "Compression level for PNG screenshots", OT_INT, 0, 9 ),
	CVarOption( "r_screenshotJpgQuality", "Quality level for JPG screenshots", OT_INT, 1, 100 ),
	CVarOption( "r_useSoftParticles", []( idCVar& cvar ) {
		bool enable = cvar.GetBool();
		if ( ImGui::Checkbox( "Use Soft Particles", &enable ) ) {
			cvar.SetBool( enable );
			if ( enable && r_enableDepthCapture.GetInteger() == 0 ) {
				r_enableDepthCapture.SetInteger(-1);
				D3::ImGuiHooks::ShowWarningOverlay( "Capturing the Depth Buffer was disabled.\nEnabled it because soft particles need it!" );
			}
		}
		const char* descr = "! Can slow down rendering !\nSoften particle transitions when player walks through them or they cross solid geometry. Needs r_enableDepthCapture.";
		AddCVarOptionTooltips( cvar, descr );
	} ),

	CVarOption( "Advanced Options" ),
	CVarOption( "r_enableDepthCapture", []( idCVar& cvar ) {
			int sel = idMath::ClampInt( -1, 1, cvar.GetInteger() ) + 1; // +1 for -1..1 to 0..2
			if ( NamedCombo( "Capture Depth Buffer to Texture", &sel, "Auto (enable if needed for Soft Particles)\0Disabled\0Always Enabled\0" ) ) {
				--sel; // back to -1..1 from 0..2
				cvar.SetInteger( sel );
				if ( sel == 0 && r_useSoftParticles.GetBool() ) {
					r_useSoftParticles.SetBool( false );
					D3::ImGuiHooks::ShowWarningOverlay( "You disabled capturing the Depth Buffer.\nDisabling Soft Particles because they need the depth buffer texture." );
				}
			}
			AddCVarOptionTooltips( cvar );
		}),
	CVarOption( "r_skipNewAmbient", "Disable High Quality Special Effects", OT_BOOL ),
	CVarOption( "r_shadows", "Enable Shadows", OT_BOOL ),
	CVarOption( "r_skipSpecular", "Disable Specular", OT_BOOL ),
	CVarOption( "r_skipBump", "Disable Bump Maps", OT_BOOL ),

	// Code Modification - Vulkan Renderer Options: the renderer's effects in the in-game menu (the
	// launcher's Graphics tab sets the same cvars plus quality levels that need a restart).
	CVarOption( "Renderer: Lighting and Shadows" ),
	CVarOption( "r_vkShadows", "Ray Traced Shadows", OT_BOOL ),
	CVarOption( "r_vkShadowSoftness", "Shadow Softness (0 = hard Doom 3 shadows)", OT_FLOAT, 0.0f, 16.0f ),
	CVarOption( "r_vkSSDO", "Contact Shadows (SSDO)", OT_BOOL ),
	CVarOption( "r_vkSSDOStrength", "Contact Shadow Strength", OT_FLOAT, 0.0f, 1.0f ),
	// Code Modification - Vulkan Renderer SSAO
	CVarOption( "r_vkSSAO", "Ambient Occlusion (SSAO)", OT_BOOL ),
	CVarOption( "r_vkRTAO", "Ray Traced Ambient Occlusion (instead of SSAO)", OT_BOOL ),	// Code Modification - Ray Traced Ambient Occlusion
	CVarOption( "r_vkSSAOStrength", "Ambient Occlusion Strength", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkSSAORadius", "Ambient Occlusion Radius", OT_FLOAT, 8.0f, 128.0f ),
	// End of Code Modification - Vulkan Renderer SSAO
	CVarOption( "r_vkGI", "Global Illumination (bounce light)", OT_BOOL ),
	// Code Modification - Lumen GI: both ways of gathering, so they can be compared while playing
	CVarOption( "r_vkGIMode", "Bounce Light Method (2 fast, 1 finer and slower, 0 former)", OT_INT, 0, 2 ),
	CVarOption( "r_vkGIQuality", "Bounce Light Quality (0 low to 3 ultra)", OT_INT, 0, 3 ),
	CVarOption( "r_vkGIAuto", "Lower Bounce Light Quality to Hold 60 FPS", OT_BOOL ),
	CVarOption( "r_vkGIColorBoost", "Bounce Light from Dark Surfaces (0 as painted, 0.5 stronger colors)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkGIFlashlight", "Flashlight Bounce Light (1 like any lamp)", OT_FLOAT, 0.0f, 16.0f ),
	CVarOption( "r_vkGIFlashlightColor", "Flashlight Bounce Light from Strong Colors (1 like white)", OT_FLOAT, 1.0f, 8.0f ),
	CVarOption( "r_decalLevelRays", "Blood of the Levels Colors the Bounce Light", OT_BOOL ),
	// End of Code Modification - Lumen GI
	CVarOption( "r_vkPathTracing", "Path Tracing (needs Global Illumination, very expensive)", OT_BOOL ),
	CVarOption( "r_vkPTAuto", "Path Tracing Steps Down to Hold 60 FPS", OT_BOOL ),	// Code Modification - Path Tracing Step Down
	CVarOption( "r_vkPTReuse", "Path Tracing Shares Light Paths (0 off, 1 ReSTIR GI, 2 ReSTIR PT)", OT_INT, 0, 2 ),	// Code Modification - Path Reuse
	CVarOption( "r_vkGlowLights", "Path Tracing: Glowing Surfaces Are Lights", OT_BOOL ),	// Code Modification - Glow Lights
	// Code Modification - Glowing Signs: the sign is the light, and metal shows it
	CVarOption( "r_vkGlowReplacesLamps", "Path Tracing: Signs and Screens Replace the Lamps Beside Them", OT_BOOL ),
	CVarOption( "r_vkPTGlowBright", "Path Tracing: Brightness of Signs and Screens (1 as their picture)", OT_FLOAT, 1.0f, 16.0f ),
	CVarOption( "r_vkPTMetalShine", "Path Tracing: Smoother Metal (0 as its maps say)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkPTMetalMirror", "Path Tracing: Metal Mirrors More (0 as painted)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Glowing Signs
	CVarOption( "r_vkPTHalfRes", "Path Tracing at Half Resolution (0 never, 1 always, 2 when needed for 60 FPS)", OT_INT, 0, 2 ),	// Code Modification - Faster Path Tracing
	CVarOption( "r_vkVolumetricFog", "Volumetric Fog", OT_BOOL ),
	CVarOption( "r_vkGodRays", "God Rays Strength (0 = off)", OT_FLOAT, 0.0f, 2.0f ),	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	// Code Modification - Mars Sky
	CVarOption( "r_vkMarsSky", "Real Sky over Mars with Dust and Storms (off = the pictures of 2004)", OT_BOOL ),
	CVarOption( "r_vkMarsStorm", "Storms on Mars (below 0 = they come and go, 0 = never, 1 = always)", OT_FLOAT, -1.0f, 1.0f ),
	CVarOption( "r_vkMarsDust", "Dust in the Air of Mars (0 = none)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "r_vkMarsSun", "Brightness of the Sun over Mars (0 = off)", OT_FLOAT, 0.0f, 3.0f ),
	// End of Code Modification - Mars Sky
	// Code Modification - Scarier Visuals
	CVarOption( "r_vkScreenGlow", "Screens Light the Room (0 = off)", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_screenLights", "Lamps at Screens Follow Their Colour", OT_BOOL ),	// Code Modification - Screen Lights
	CVarOption( "r_vkLampOverlap", "Brightness Where Lamps Overlap (1 = as in 2004)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkLampSizes", "Shadows Shaped by Their Lamp", OT_BOOL ),
	CVarOption( "r_vkLampScale", "Lamp Size for Soft Shadows (1 = small)", OT_FLOAT, 0.0f, 8.0f ),
	// Code Modification - Lamp Shapes
	CVarOption( "r_vkLampShapes", "Lamps Are Tubes, Panels and Bulbs", OT_BOOL ),
	CVarOption( "r_vkLampProfiles", "Lamps Shine by Their Profile (0 = all around)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Lamp Shapes
	CVarOption( "r_vkFillLightShadows", "Shadows from Lamps That Had None in 2004 (after a level load)", OT_BOOL ),
	CVarOption( "r_vkLightChoice", "Shadow Rays Go Where Shadows Are in Doubt", OT_BOOL ),	// Code Modification - Light Choice
	CVarOption( "r_vkShadowFilter", "Shadow Noise Filter Size (0 = off)", OT_FLOAT, 0.0f, 48.0f ),
	CVarOption( "r_vkFlashlightBeam", "Realistic Flashlight Beam", OT_BOOL ),
	CVarOption( "r_vkFlesh", "Wet Flesh and Eyes (0 = off)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Scarier Visuals
	// Code Modification - Skin Wrinkles
	CVarOption( "r_vkSkinWrinkles", "Skin Folds Where It Is Pressed Together", OT_BOOL ),
	CVarOption( "r_vkSkinWrinkleStrength", "Depth of Skin Folds", OT_FLOAT, 0.0f, 4.0f ),
	// End of Code Modification - Skin Wrinkles
	CVarOption( "r_sss", "Skin Subsurface Scattering", OT_BOOL ),
	CVarOption( "r_sssStrength", "Subsurface Scattering Strength", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_sssTransmit", "Light Through Thin Skin (0 = off)", OT_FLOAT, 0.0f, 4.0f ),	// Code Modification - Skin Transmission

	CVarOption( "Renderer: Reflections and Surfaces" ),
	CVarOption( "r_vkReflections", "Reflections (needs Global Illumination)", OT_BOOL ),
	CVarOption( "r_vkSSR", "Screen Space Reflections", OT_BOOL ),
	CVarOption( "r_vkReflRT", "Ray Traced Reflections", OT_BOOL ),
	CVarOption( "r_vkDarkShine", "Shine of Blood and Glass in Dark Levels (0 = lost in the dark)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkGlassClean", "Reflections on Clean Glass (0 = only on its smudges)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_pbr", "PBR Materials (applies on the next map load)", OT_BOOL ),
	CVarOption( "r_vkShine", "Brushed Metal, Lacquer and Cloth Shine Their Own Way", OT_BOOL ),	// Code Modification - Surface Shine
	// Code Modification - Texture Relief
	CVarOption( "r_vkRelief", "3D Relief Geometry from Textures (applies on the next map load)", OT_BOOL ),
	CVarOption( "r_vkReliefAutoScale", "Relief Depth from Normal Maps", OT_FLOAT, 0.0f, 4.0f ),
	// End of Code Modification - Texture Relief
	// Code Modification - Scarier Visuals
	CVarOption( "r_vkMaterialShine", "Fitting Shine for Original Materials", OT_BOOL ),
	CVarOption( "r_vkWetness", "Wet Floors and Damp Walls (0 = off)", OT_FLOAT, 0.0f, 2.0f ),
	// End of Code Modification - Scarier Visuals
	// Code Modification - Weathering
	CVarOption( "r_vkWeather", "Dust, Grime and Rust Added by the Engine", OT_BOOL ),
	CVarOption( "r_vkWeatherDust", "Dust on Tops of Pipes, Ledges and Floors", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_vkWeatherGrime", "Grime in Corners and Down Walls", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_vkWeatherRust", "Rust on Bare Metal", OT_FLOAT, 0.0f, 2.0f ),
	// End of Code Modification - Weathering
	CVarOption( "r_vkParticleCollisions", "Particle Collisions", OT_BOOL ),
	// Code Modification - Volumetric Gas
	CVarOption( "r_vkVolumetricParticles", "Volumetric Smoke and Fire (off = the original sprites)", OT_BOOL ),
	CVarOption( "r_vkGasBudgetMs", "Smoke and Fire: Most GPU Time per Frame (ms, 0 = no limit)", OT_FLOAT, 0.0f, 10.0f ),
	CVarOption( "r_vkGasDensity", "Smoke Thickness", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "r_vkFireEmbers", "Embers from Fires (0 = none)", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "r_vkGasHaze", "Heat Distortion over Fires (0 = off)", OT_FLOAT, 0.0f, 4.0f ),
	// End of Code Modification - Volumetric Gas

	CVarOption( "Renderer: Post-Processing" ),
	CVarOption( "r_vkTAA", "Temporal Anti-Aliasing", OT_BOOL ),
	CVarOption( "r_vkTAAFeedback", "TAA History Blend (lower = smoother, more ghosting)", OT_FLOAT, 0.04f, 0.5f ),
	CVarOption( "r_vkEdgeAA", "Edge Anti-Aliasing (post-process)", OT_BOOL ),	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	CVarOption( "r_vkBloom", "Bloom Strength (0 = off)", OT_FLOAT, 0.0f, 0.6f ),
	// Code Modification - Lens Flares
	CVarOption( "r_vkLensFlare", "Lens Flares at Strong Lamps (0 = off)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_vkLensStreak", "Lens Streak at Strong Lamps (0 = off)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_vkLensDirt", "Lens Dirt Lit by Strong Lamps (0 = off)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "r_vkLensThreshold", "Lens: How Strong a Lamp Must Be", OT_FLOAT, 0.2f, 2.0f ),
	// End of Code Modification - Lens Flares
	// Code Modification - Dark Look
	CVarOption( "r_vkExposure", "Brightness of the Levels (lower = darker)", OT_FLOAT, 0.4f, 1.5f ),
	CVarOption( "r_vkContrast", "Contrast (higher = blacker shadows)", OT_FLOAT, 0.8f, 1.8f ),
	CVarOption( "r_vkPeaceLight", "Brightness of Mars City until the Invasion (0 = as dark as the rest)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Dark Look
	CVarOption( "r_vkAutoExposure", "Eye Adaptation", OT_BOOL ),
	CVarOption( "r_vkExposureSpeed", "Eye Adaptation Speed", OT_FLOAT, 0.5f, 3.0f ),
	CVarOption( "r_vkMotionBlur", "Motion Blur Strength (0 = off)", OT_FLOAT, 0.0f, 1.5f ),
	// Code Modification - Vulkan Renderer DOF God Rays Edge AA
	CVarOption( "r_vkDOF", "Depth of Field (bokeh)", OT_BOOL ),
	CVarOption( "r_vkDOFStrength", "Depth of Field Strength", OT_FLOAT, 0.1f, 2.0f ),
	CVarOption( "r_vkDOFFocusDistance", "Depth of Field Focus Distance (0 = auto focus)", OT_FLOAT, 0.0f, 2048.0f ),
	// End of Code Modification - Vulkan Renderer DOF God Rays Edge AA
	CVarOption( "r_vkSharpen", "Sharpen (0 = off)", OT_FLOAT, 0.0f, 1.0f ),
	// Code Modification - Scarier Visuals
	CVarOption( "r_vkHDROutput", "HDR Monitor Output (Windows HDR must be on)", OT_BOOL ),
	CVarOption( "r_vkHDRPaperWhite", "HDR: Brightness of White (nits)", OT_INT, 80, 500 ),
	// Code Modification - HDR Setup: a monitor of 4000 nits is on sale, and the setup window finds the values by eye
	CVarOption( "r_vkHDRPeak", "HDR: Brightest the Monitor Can Show (nits)", OT_INT, 200, 4000 ),
	CVarOption( "r_vkHDROutput", DrawHDRSetupButton ),
	// End of Code Modification - HDR Setup
	CVarOption( "r_vkLevelTint", "Colour Mood per Level (0 = off)", OT_FLOAT, 0.0f, 3.0f ),
	// Code Modification - Level Mood
	CVarOption( "r_vkLocalExposure", "Keep Detail in Bright Lamps (0 = off)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Level Mood
	CVarOption( "r_vkFearEffects", "Fear Effects When Hurt or Cornered (0 = off)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_lampFailures", "Failing Lamps (0 = never)", OT_FLOAT, 0.0f, 4.0f ),
	// Code Modification - Visor
	CVarOption( "r_vkVisor", "Drops, Blood, Frost and Fogging on Your Visor", OT_BOOL ),
	CVarOption( "r_vkVisorAim", "Visor: Size of the Clear Spot Around the Crosshair", OT_FLOAT, 0.0f, 0.4f ),
	CVarOption( "r_vkVisorDry", "Visor: How Long Drops and Blood Stay (1 = normal)", OT_FLOAT, 0.25f, 4.0f ),
	CVarOption( "g_visorWater", "Visor: Water From Steam and Dripping Pipes (0 = none)", OT_FLOAT, 0.0f, 4.0f ),
	// End of Code Modification - Visor
	// Code Modification - Horror Director
	CVarOption( "g_scares", "Scares in Quiet Moments (0 = never)", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_scareBody", "Scare: the Body That Moved", OT_BOOL ),
	CVarOption( "g_scareSteps", "Scare: Footsteps Behind You", OT_BOOL ),
	CVarOption( "g_stepsVoice", "Footsteps: Chance of a Voice", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_stepsEnemy", "Footsteps: Chance of an Enemy", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_stepsFace", "Footsteps: Chance of a Monster in Your Face", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_scareMirror", "Scare: the Wrong Reflection", OT_BOOL ),
	CVarOption( "g_scareFlashlight", "Scare: Flashlight Trouble", OT_BOOL ),
	CVarOption( "g_scareSilence", "Scare: Sound Dies Until You Kill the One You Hear", OT_BOOL ),
	CVarOption( "g_silenceMinutes", "Silence: Ends by Itself After (minutes)", OT_FLOAT, 1.0f, 15.0f ),
	// End of Code Modification - Horror Director
	CVarOption( "g_flashlightLag", "Flashlight Lag (0 = fixed to the view)", OT_FLOAT, 0.0f, 3.0f ),
	// Code Modification - Muzzle Flash Light
	CVarOption( "g_muzzleFlashReach", "Muzzle Flash Reach (1 = original game)", OT_FLOAT, 1.0f, 8.0f ),
	CVarOption( "g_muzzleFlashBrightness", "Muzzle Flash Brightness (1 = original game)", OT_FLOAT, 0.0f, 4.0f ),
	// End of Code Modification - Muzzle Flash Light
	// Code Modification - Electric Arcs
	CVarOption( "r_vkArcs", "Electric Arcs at Sparking Panels and Cables", OT_BOOL ),
	CVarOption( "g_arcs", "Arcs at Plasma Hits and Broken Lamps", OT_BOOL ),
	CVarOption( "r_vkArcFlash", "Arc Flash Brightness (0 = arcs light nothing)", OT_FLOAT, 0.0f, 8.0f ),
	CVarOption( "r_vkSparkForks", "Sparks Split in Flight (0 = never)", OT_INT, 0, 4 ),
	// End of Code Modification - Electric Arcs
	CVarOption( "g_plasmaLights", "Plasma Bolts Light the Room", OT_BOOL ),	// Code Modification - Plasma Bolt Light
	CVarOption( "g_livingMonsters", "Monsters Breathe, Lean and Flinch", OT_BOOL ),
	// Code Modification - Talking Faces
	CVarOption( "g_talkingFaces", "Faces Follow the Voices (0 = original faces)", OT_FLOAT, 0.0f, 1.5f ),
	// End of Code Modification - Talking Faces
	CVarOption( "g_ownShadow", "Own Shadow", OT_BOOL ),
	CVarOption( "g_ownBody", "Own Body When Looking Down", OT_BOOL ),	// Code Modification - Own Body
	CVarOption( "r_vkCinematicDOF", "Camera Focus in Cutscenes", OT_BOOL ),
	// End of Code Modification - Scarier Visuals
	CVarOption( "r_vkVignette", "Vignette (0 = off)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "r_vkFilmGrain", "Film Grain (0 = off)", OT_FLOAT, 0.0f, 0.2f ),
	CVarOption( "r_vkChromaticAberration", "Chromatic Aberration (0 = off)", OT_FLOAT, 0.0f, 1.0f ),

	CVarOption( "Renderer: Performance" ),
	CVarOption( "r_vkDynamicResolution", "Dynamic Resolution", OT_BOOL ),
	// Code Modification - FSR Upscaling
	CVarOption( "r_vkFSR", "FSR 3.1 Upscaling (0 = off, 1 = native, 2 = quality, 3 = balanced, 4 = performance)", OT_INT, 0, 4 ),
	CVarOption( "r_vkFSRSharpness", "FSR Sharpness", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - FSR Upscaling
	CVarOption( "r_vkVRCS", "Variable Rate Shading", OT_BOOL ),
	CVarOption( "r_vkAsyncCompute", "Async Compute", OT_BOOL ),
	CVarOption( "r_vkCopyQueue", "Copy New Meshes and Textures Beside the Drawing (needs vid_restart)", OT_BOOL ),
	// End of Code Modification - Vulkan Renderer Options
};

idList<VidMode> vidModes;

static bool initialFullscreen = false;
static bool initialFullscreenDesktop = false;
static int initialMode = 0;
static int initialCustomVidRes[2];
static int graphicsPreset = 0; // Code Modification - Graphics Presets: instead of com_machineSpec, which only knows 2004's cards
static int initialUsePrecomprTextures = 0;
static int initialUseCompression = 0;
static int initialUseNormalCompr = 0;

static void SetVideoStuffFromCVars()
{
	const int curMode = r_mode.GetInteger();
	initialMode = curMode;
	int w, h;
	if ( !R_GetModeInfo( &w, &h, curMode ) ) {
		// invalid mode
		initialMode = (curMode < 0) ? -1 : 4; // safe default (800x600)
		r_mode.SetInteger( initialMode );
	}

	initialCustomVidRes[0] = r_customWidth.GetInteger();
	initialCustomVidRes[1] = r_customHeight.GetInteger();

	initialFullscreen = r_fullscreen.GetBool();
	initialFullscreenDesktop = r_fullscreenDesktop.GetBool();

	graphicsPreset = Max( 0, GraphicsPreset_ForThisCard() ); // Code Modification - Graphics Presets

	initialUsePrecomprTextures = globalImages->image_usePrecompressedTextures.GetInteger();
	initialUseCompression = globalImages->image_useCompression.GetInteger();
	initialUseNormalCompr = globalImages->image_useNormalCompression.GetInteger();
}

static bool VideoHasResettableChanges()
{
	const int curMode = r_mode.GetInteger();
	if ( curMode != initialMode )
		return true;
	if ( curMode == -1 && ( initialCustomVidRes[0] != r_customWidth.GetInteger()
	                     || initialCustomVidRes[1] != r_customHeight.GetInteger() ) )
	{
		return true;
	}
	if ( r_fullscreen.GetBool() != initialFullscreen
	     || r_fullscreenDesktop.GetBool() != initialFullscreenDesktop )
	{
		return true;
	}
	if ( initialUsePrecomprTextures != globalImages->image_usePrecompressedTextures.GetInteger() ) {
		return true;
	}
	if( initialUseCompression != globalImages->image_useCompression.GetInteger() ) {
		return true;
	}
	if ( initialUseNormalCompr != globalImages->image_useNormalCompression.GetInteger() ) {
		return true;
	}

	return false;
}

static bool VideoHasApplyableChanges()
{
	glimpParms_t curState = GLimp_GetCurState();
	int wantedWidth = 0, wantedHeight = 0;
	R_GetModeInfo( &wantedWidth, &wantedHeight, r_mode.GetInteger() );
	if ( wantedWidth != curState.width || wantedHeight != curState.height ) {
		return true;
	}
	if ( r_fullscreen.GetBool() != curState.fullScreen
	    || (curState.fullScreen && r_fullscreenDesktop.GetBool() != curState.fullScreenDesktop) )
	{
		return true;
	}

	if ( initialUsePrecomprTextures != globalImages->image_usePrecompressedTextures.GetInteger() ) {
		return true;
	}
	// Note: value of image_useNormalCompression is only relevant if image_usePrecompressedTextures is enabled
	if ( initialUsePrecomprTextures
	    && (initialUseNormalCompr != globalImages->image_useNormalCompression.GetInteger()
	       || initialUseCompression != globalImages->image_useCompression.GetInteger()) )
	{
		return true;
	}

	return false;
}


static void ApplyVideoSettings()
{
	const char* cmd = "vid_restart partial\n";
	if ( initialUsePrecomprTextures != globalImages->image_usePrecompressedTextures.GetInteger()
	    || initialUseNormalCompr != globalImages->image_useNormalCompression.GetInteger()
	    || initialUseCompression != globalImages->image_useCompression.GetInteger() )
	{
		// these need a full restart (=> textures must be reloaded)
		cmd = "vid_restart\n";
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, cmd );
}

static void VideoResetChanges()
{
	r_mode.SetInteger( initialMode );
	r_customWidth.SetInteger( initialCustomVidRes[0] );
	r_customHeight.SetInteger( initialCustomVidRes[1] );

	r_fullscreen.SetBool( initialFullscreen );
	r_fullscreenDesktop.SetBool( initialFullscreenDesktop );

	globalImages->image_usePrecompressedTextures.SetInteger( initialUsePrecomprTextures );
	globalImages->image_useCompression.SetInteger( initialUseCompression );
	globalImages->image_useNormalCompression.SetInteger( initialUseNormalCompr );
}

static void InitVideoOptionsMenu()
{
	InitOptions( videoOptionsImmediately, IM_ARRAYSIZE(videoOptionsImmediately) );

	vidModes.SetNum(0, false);

	// modes 0-2 are not shown in the menu, probably too small
	for( int m=3; ; ++m ) {
		int w=0, h=0;
		if( ! R_GetModeInfo(&w, &h, m) )
			break;
		vidModes.Append( VidMode(w, h, m) );
	}

	std::sort( vidModes.begin(), vidModes.end(), [](const VidMode& v1, const VidMode& v2) -> bool {
		return v1.width < v2.width || (v1.width == v2.width && v1.height < v2.height);
	} );

	vidModes.Insert( VidMode(0, 0, -1), 0 );

	for ( VidMode& vm : vidModes ) {
		vm.Init();
	}

	SetVideoStuffFromCVars();
}

static void DrawVideoOptionsMenu()
{
	ImGui::Spacing();
	// Code Modification - Graphics Presets
	const int ownPreset = GraphicsPreset_ForThisCard();
	NamedCombo( "##graphicsPreset", &graphicsPreset, []( void *own, int i ) -> const char * {
		return va( i == *(const int *)own ? "%s (fits your card)" : "%s", graphicsPresets[i].name );
	}, (void *)&ownPreset, NUM_GRAPHICS_PRESETS );
	AddTooltip( "graphicsPreset" );
	ImGui::SameLine();
	if ( ImGui::Button( "Load Card Preset" ) ) {
		GraphicsPreset_Apply( graphicsPreset, true );
	}
	AddTooltip( va( "For %s", graphicsPresets[graphicsPreset].cards ) );
	AddDescrTooltip( "Settings for 60 frames a second at 1920x1080. Only changes what costs speed, not brightness, bloom, motion blur and the like. Turns path tracing off." );
	// End of Code Modification - Graphics Presets

	ImGui::SeparatorText( "Options that must be applied" );

	// fullscreen
	int fullscreenChoice = r_fullscreen.GetBool();
	if ( NamedCombo( "Window Mode", &fullscreenChoice, "Windowed\0Fullscreen\0" ) ) {
		r_fullscreen.SetBool( fullscreenChoice != 0 );
	}
	AddTooltip( "r_fullscreen" );
	bool fullscreenDesktop = r_fullscreenDesktop.GetBool();
	if ( ImGui::Checkbox( "Fullscreen Desktop Mode: Use borderless window at desktop resolution for fullscreen", &fullscreenDesktop ) ) {
		r_fullscreenDesktop.SetBool( fullscreenDesktop );
	}
	AddTooltip( "r_fullscreenDesktop" );
	AddDescrTooltip( "ignores the resolution configured in dhewm3, doesn't switch the display resolution, can prevent issues like desktop icons being rearranged after running the game" );

	// Video Mode / Resolution
	static int selModeIdx = -1; // index within our vidModes array
	static int selMode = -3; // global mode number (as used in r_mode)
	int curMode = r_mode.GetInteger();
	if ( selMode != curMode ) {
		selMode = curMode;
		int w, h;
		if ( !R_GetModeInfo( &w, &h, curMode ) ) {
			// invalid mode
			selMode = (curMode < 0) ? -1 : 4; // safe default (800x600)
			r_mode.SetInteger( selMode );
		}
		selModeIdx = 0; // set *something* in case it's not found below
		for ( int i=0, n=vidModes.Num(); i < n; ++i ) {
			if ( vidModes[i].mode == selMode ) {
				selModeIdx = i;
				break;
			}
		}
	}

	const char* resLabel = ( fullscreenChoice && fullscreenDesktop ) ? "Window Resolution (ignored for Fullscreen Desktop Mode!)###resMode" : "Resolution###resMode";

	if ( NamedCombo( resLabel, &selModeIdx, [](void* data, int idx) -> const char* {
				const idList<VidMode>& vms = *static_cast< const idList<VidMode>* >(data);
				return vms[idx].label.c_str();
			}, &vidModes, vidModes.Num() ) )
	{
		selMode = vidModes[selModeIdx].mode;
		r_mode.SetInteger( selMode );
	}
	AddTooltip( "r_mode" );

	if ( selMode == -1 ) {
		int vidRes[2] = { r_customWidth.GetInteger(), r_customHeight.GetInteger() };
		if ( ImGui::InputInt2( "Custom Resolution (width x height)", vidRes ) ) {
			vidRes[0] = idMath::ClampInt( 1, 128000, vidRes[0] );
			vidRes[1] = idMath::ClampInt( 1, 128000, vidRes[1] );
			r_customWidth.SetInteger( vidRes[0] );
			r_customHeight.SetInteger( vidRes[1] );
		}
		AddTooltip( "r_customWidth / r_customHeight" );
	}

	// resolution info text
#if SDL_VERSION_ATLEAST(3, 0, 0)
	// in SDL3 it's a Display ID, in SDL2 a Display Index, in both cases the value
	// can be fed into SDL_GetDisplayBounds()
	SDL_DisplayID sdlDisplayId_x = SDL_GetDisplayForWindow( SDL_GL_GetCurrentWindow() );
#else // SDL2
	int sdlDisplayId_x = SDL_GetWindowDisplayIndex( SDL_GL_GetCurrentWindow() );
#endif
	SDL_Rect displayRect = {};
	SDL_GetDisplayBounds( sdlDisplayId_x, &displayRect );
	if ( (int)glConfig.winWidth != glConfig.vidWidth ) {
		ImGui::TextDisabled( "Current Resolution: %g x %g (Physical: %d x %d)",
		                     glConfig.winWidth, glConfig.winHeight, glConfig.vidWidth, glConfig.vidHeight );
		AddDescrTooltip( "Apparently your system is using a HighDPI mode, where the logical resolution (used to specify"
		                 " window sizes) is lower than the physical resolution (number of pixels actually rendered)." );
		float scale = float(glConfig.vidWidth)/glConfig.winWidth;
		int pw = scale * displayRect.w;
		int ph = scale * displayRect.h;
		ImGui::TextDisabled( "Display Size: %d x %d (Physical: %d x %d)", displayRect.w, displayRect.h, pw, ph );
	} else {
		ImGui::TextDisabled( "Current Resolution: %d x %d", glConfig.vidWidth, glConfig.vidHeight );
		ImGui::TextDisabled( "Display Size: %d x %d", displayRect.w, displayRect.h );
	}

	int usePreComprTex = globalImages->image_usePrecompressedTextures.GetInteger();
	if ( NamedCombo( "Use precompressed (.dds) textures", &usePreComprTex,
	                   "No, only uncompressed\0Yes, no matter which format\0Only if high quality (BPCT/BC7)\0" ) )
	{
		globalImages->image_usePrecompressedTextures.SetInteger(usePreComprTex);
		// by default I guess people also want compressed normal maps when using this
		// especially relevant for retexturing packs that only ship BC7 DDS files
		// (otherwise the lowres TGA normalmaps would be used)
		if ( usePreComprTex ) {
			cvarSystem->SetCVarInteger( "image_useNormalCompression", 2 );
		}
	}
	const char* descr = "Use precompressed (.dds) textures. Faster loading, use less VRAM, possibly worse image quality.\n"
			"May also be used by highres retexturing packs for BC7-compressed textures (there image quality is not noticeably impaired)";
	AddCVarOptionTooltips( globalImages->image_usePrecompressedTextures, descr );

	int useCompression = globalImages->image_useCompression.GetInteger();
	if ( NamedCombo( "Compress uncompressed textures on load", &useCompression,
	                   "Leave uncompressed (best quality)\0Compress with S3TC (aka DXT aka BC1-3)\0Compress with BPCT (BC7)\0" ) )
	{
		globalImages->image_useCompression.SetInteger(useCompression);
	}
	descr = "When loading non-precompressed textures, compress them so they use less VRAM.\n"
			"Uncompressed has best quality. BC7 has better quality than S3TC, but may increase loading times";
	AddCVarOptionTooltips( globalImages->image_useCompression, descr );

	ImGui::BeginDisabled( !usePreComprTex && !useCompression );
	bool useNormalCompr = globalImages->image_useNormalCompression.GetBool();
	if ( ImGui::Checkbox( "Use compressed normalmaps", &useNormalCompr ) ) {
		// image_useNormalCompression 1 is not supported by modern GPUs
		globalImages->image_useNormalCompression.SetInteger(useNormalCompr ? 2 : 0);
	}
	if ( usePreComprTex ) {
		const char* descr = "Also use precompressed textures for normalmaps or compress them on load.\n"
		                    "Uncompressed often has better quality, but uses more VRAM.\n"
		                    "When using highres retexturing packs, you should definitely enable this.";
		AddCVarOptionTooltips( globalImages->image_useNormalCompression, descr );
	} else {
		AddTooltip( "Can only be used if (pre)compressed textures are enabled!" );
	}
	ImGui::EndDisabled();

	// Apply Button
	if ( !VideoHasApplyableChanges() ) {
		ImGui::BeginDisabled();
		ImGui::Button( "Apply" );
		AddTooltip( "No changes were made, so there's nothing to apply" );
		ImGui::EndDisabled();
	} else {
		if ( ImGui::Button( "Apply" ) ) {
			ApplyVideoSettings();
		}
		AddTooltip( "Click to apply the settings above, might restart the renderer (but not the game)" );
	}

	ImGui::SameLine();

	// Reset button
	if ( !VideoHasResettableChanges() ) {
		ImGui::BeginDisabled();
		ImGui::Button( "Reset" );
		AddTooltip( "The window's current state is like it was when opening the menu, so there's nothing to reset" );
		ImGui::EndDisabled();
	} else {
		ImGui::SameLine();
		if ( ImGui::Button("Reset") ) {
			VideoResetChanges();
		}
		AddTooltip( "Click to restore the settings as the were when opening this menu" );
	}

	// options that take effect immediately, just by modifying their CVar:

	DrawOptions( videoOptionsImmediately, IM_ARRAYSIZE(videoOptionsImmediately) );

	ImGui::Separator();

	if ( ImGui::TreeNode("OpenGL Info") ) {
		ImGui::BeginDisabled();

		ImGui::Text( "OpenGL vendor: %s", glConfig.vendor_string );
		ImGui::Text( "OpenGL renderer: %s", glConfig.renderer_string );
		ImGui::Text( "OpenGL version: %s", glConfig.version_string );

		ImGui::EndDisabled();
		ImGui::TreePop();
	} else {
		AddTooltip( "Click to show information about the currently used Graphics Card (GPU)" );
	}
}

static idStrList alDevices;
static int selAlDevice = 0;
static float audioMenuItemOffset = 0.0f;

static void InitAudioOptionsMenu()
{
	alDevices.SetNum( 0, false );
	selAlDevice = 0; // default device (another one might be set in loop below)

	const char* device = idSoundSystemLocal::s_device.GetString();
	if ( *device == '\0' || idStr::Cmp( device, "default" ) == 0 ) {
		device = nullptr;
	}

	alDevices.Append( idStr( "(System's default sound device)" ) );

	if ( idSoundSystemLocal::alEnumerateAllAvailable ) {
		const char *devs = alcGetString( NULL, ALC_ALL_DEVICES_SPECIFIER );

		while (devs && *devs) {
			if ( device && !idStr::Icmp(devs, device) ) {
				selAlDevice = alDevices.Num();
			}

			alDevices.Append( idStr( devs ) );

			devs += strlen(devs) + 1;
		}
	}

	audioMenuItemOffset = ImGui::CalcTextSize( "Strength of EFX Reverb Effects (?)" ).x;
	audioMenuItemOffset += ImGui::GetStyle().ItemSpacing.x;
}

static void DrawAudioOptionsMenu()
{
	float itemWidth = ImGui::GetContentRegionAvail().x - audioMenuItemOffset;
	ImGui::PushItemWidth( itemWidth );

	ALCdevice* alDevice = soundSystemLocal.openalDevice;

	if ( alDevice == nullptr ) {
		if ( soundSystemLocal.s_noSound.GetBool() ) {
			ImGui::TextDisabled( "Sound is disabled with s_noSound, so there's nothing to show here!" );
		} else {
			ImGui::TextDisabled( "!!! No OpenAL device is opened, so there is no sound !!!" );
		}
		return;
	}

	ImGui::SeparatorText( "Settings that require restarting dhewm3" );

	if ( NamedCombo( "Sound Device", &selAlDevice, [](void* data, int idx) -> const char* {
			const idStrList& devs = *static_cast< const idStrList* >(data);
			return devs[idx].c_str();
		}, &alDevices, alDevices.Num() ) )
	{
		if ( selAlDevice == 0 ) {
			idSoundSystemLocal::s_device.SetString( "default" );
		} else {
			idSoundSystemLocal::s_device.SetString( alDevices[selAlDevice] );
		}
		D3::ImGuiHooks::ShowWarningOverlay( "Changing the sound device only takes effect after restarting dhewm3!" );
	}
	AddTooltip( "s_device" );

	if ( !idSoundSystemLocal::EFXAvailable ) {
		ImGui::BeginDisabled();
		bool b = false;
		ImGui::Checkbox( "Use EAX/EFX Reverb Effects", &b );
		AddTooltip( "EFX effects are not available in your OpenAL implementation.\nConsider using OpenAL-Soft." );
		ImGui::EndDisabled();
	} else {
		bool useReverb = idSoundSystemLocal::s_useEAXReverb.GetBool();
		if ( ImGui::Checkbox( "Use EAX/EFX Reverb Effects", &useReverb ) ) {
			idSoundSystemLocal::s_useEAXReverb.SetBool( useReverb );
			if ( useReverb != idSoundSystemLocal::useEFXReverb ) {
				D3::ImGuiHooks::ShowWarningOverlay( "Enabling/disabling EFX only takes effect after restarting dhewm3!" );
			}
		}
		AddTooltip( "s_useEAXReverb" );
	}

	ImGui::SeparatorText( "Settings that take effect immediately" );

	float vol = idSoundSystemLocal::s_volume.GetFloat(); // cvar is called s_volume_dB
	if ( vol == 0.0f && signbit(vol) != 0 ) {
		vol = 0.0f; // turn -0.0 into 0.0
	}
	if ( NamedSliderFloat( "Volume", &vol, -40, 10, "%.1f" ) ) {
		idSoundSystemLocal::s_volume.SetFloat( vol );
	}
	AddTooltip( "s_volume_dB" );
	AddDescrTooltip( "The game's main volume in dB. 0 is the regular maximum volume" );

	bool scaleDownAndClamp = idSoundSystemLocal::s_scaleDownAndClamp.GetBool();
	if ( ImGui::Checkbox( "Scale down and clamp all sound volumes", &scaleDownAndClamp ) ) {
		idSoundSystemLocal::s_scaleDownAndClamp.SetBool( scaleDownAndClamp );
	}
	AddCVarOptionTooltips( idSoundSystemLocal::s_scaleDownAndClamp );

	if ( idSoundSystemLocal::alOutputLimiterAvailable ) {
		int outLimSel = 1 + idMath::ClampInt( -1, 1, idSoundSystemLocal::s_alOutputLimiter.GetInteger() );
		if ( NamedCombo( "OpenAL output limiter", &outLimSel, "Auto (let OpenAL decide)\0Disabled\0Enabled\0" ) ) {
			idSoundSystemLocal::s_alOutputLimiter.SetInteger( outLimSel - 1 );
		}
		AddCVarOptionTooltips( idSoundSystemLocal::s_alOutputLimiter );
	} else {
		ImGui::BeginDisabled();
		int c = 0;
		NamedCombo( "OpenAL output limiter", &c, "Auto (let OpenAL decide)\0" );
		AddTooltip( "Your OpenAL version doesn't support configuring output-limiter (needs ALC_SOFT_output_limiter extension)" );
		ImGui::EndDisabled();
	}

	if ( idSoundSystemLocal::alHRTFavailable ) {
		int hrtfSel = 1 + idMath::ClampInt( -1, 1, idSoundSystemLocal::s_alHRTF.GetInteger() );
		if ( NamedCombo( "Use HRTF", &hrtfSel, "Auto (let OpenAL decide)\0Disabled\0Enabled\0" ) ) {
			idSoundSystemLocal::s_alHRTF.SetInteger( hrtfSel - 1 );
		}
		AddCVarOptionTooltips( idSoundSystemLocal::s_alHRTF );
	} else {
		ImGui::BeginDisabled();
		int c = 0;
		NamedCombo( "Use HRTF", &c, "Auto (let OpenAL decide)\0" );
		AddTooltip( "Your OpenAL version doesn't support configuring HRTF (needs ALC_SOFT_HRTF extension)" );
		ImGui::EndDisabled();
	}

	// Code Modification - Ray Traced Sound
	bool rayTracedSound = cvarSystem->GetCVarBool( "s_rayTracing" );
	if ( ImGui::Checkbox( "Ray traced sound", &rayTracedSound ) ) {
		cvarSystem->SetCVarBool( "s_rayTracing", rayTracedSound );
	}
	AddTooltip( "s_rayTracing" );
	AddDescrTooltip( "Walls and doors muffle the sounds behind them, sound bends around corners, and every room echoes by its size and materials.\nNeeds EAX/EFX reverb effects for the echoes." );
	// End of Code Modification - Ray Traced Sound

	// Code Modification - Doppler and Sound Waves
	bool bakedWaves = cvarSystem->GetCVarBool( "s_waves" );
	ImGui::BeginDisabled( !rayTracedSound );
	if ( ImGui::Checkbox( "Sound waves for low sounds", &bakedWaves ) ) {
		cvarSystem->SetCVarBool( "s_waves", bakedWaves );
	}
	ImGui::EndDisabled();
	AddTooltip( "s_waves" );
	AddDescrTooltip( "Growls, machines and explosions bend around corners like real sound waves.\nOnly in levels that were baked with the console command bakeSoundWaves, and only with ray traced sound." );

	float doppler = cvarSystem->GetCVarFloat( "s_doppler" );
	if ( NamedSliderFloat( "Doppler effect", &doppler, 0.0f, 5.0f, doppler > 0.0f ? "%.1f" : "Off", ImGuiSliderFlags_AlwaysClamp ) ) {
		cvarSystem->SetCVarFloat( "s_doppler", doppler );
	}
	AddTooltip( "s_doppler" );
	AddDescrTooltip( "Things that fly towards you sound higher, things that fly away sound lower. 1 is as strong as in reality." );
	// End of Code Modification - Doppler and Sound Waves

	if ( idSoundSystemLocal::useEFXReverb ) {
		float reverbGain = idSoundSystemLocal::s_alReverbGain.GetFloat();
		if ( NamedSliderFloat( "Strength of EFX Reverb Effects", &reverbGain, 0, 1,
				"%.2f", ImGuiSliderFlags_AlwaysClamp ) )
		{
			idSoundSystemLocal::s_alReverbGain.SetFloat( reverbGain );
		}
		AddTooltip( "s_alReverbGain" );
		AddDescrTooltip( "the default value is 0.5" );
	} else {
		ImGui::BeginDisabled();
		float f = 0.0f;
		NamedSliderFloat( "Strength of EFX Reverb Effects", &f, 0, 1, "Disabled" );
		if ( !idSoundSystemLocal::EFXAvailable ) {
			AddTooltip( "Your OpenAL version doesn't support EFX" );
		} else {
			AddTooltip( "EFX reverb effects are currently disabled" );
		}
		ImGui::EndDisabled();
	}

	bool playDefaultSound = idSoundSystemLocal::s_playDefaultSound.GetBool();
	if ( ImGui::Checkbox( "Play default beep for missing sounds", &playDefaultSound ) ) {
		idSoundSystemLocal::s_playDefaultSound.SetBool( playDefaultSound );
	}
	AddCVarOptionTooltips( idSoundSystemLocal::s_playDefaultSound );

	ImGui::Separator();

	if ( ImGui::TreeNode("OpenAL Info") ) {
		ImGui::BeginDisabled();

		ImGui::Text( "OpenAL vendor: %s", alGetString(AL_VENDOR) );
		ImGui::Text( "OpenAL renderer: %s", alGetString(AL_RENDERER) );
		ImGui::Text( "OpenAL version: %s", alGetString(AL_VERSION) );

		if ( idSoundSystemLocal::alEnumerateAllAvailable ) {
			ImGui::Text( "Current playback device: %s", alcGetString( alDevice, ALC_ALL_DEVICES_SPECIFIER ) );
			ImGui::Text( "Default playback device: %s", alcGetString( nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER ) );
		} else {
			ImGui::Text( "Current playback device: %s", alcGetString( alDevice, ALC_DEVICE_SPECIFIER ) );
			ImGui::Text( "Default playback device: %s", alcGetString( nullptr, ALC_DEFAULT_DEVICE_SPECIFIER) );
		}

		if ( idSoundSystemLocal::alIsDisconnectAvailable ) {
			ALCint connected;
			alcGetIntegerv( alDevice, ALC_CONNECTED, 1, &connected );
			ImGui::Text( "The device is %s", connected ? "Connected" : "! Disconnected !" );
		}

		ALCint sampleRate = 0;
		alcGetIntegerv( alDevice, ALC_FREQUENCY, 1, &sampleRate );

		if ( idSoundSystemLocal::alOutputModeAvailable ) {
			const char* modeName = "Unknown / Unspecified Mode";
			ALCint mode = 0;
			alcGetIntegerv(alDevice, ALC_OUTPUT_MODE_SOFT, 1, &mode);

			switch ( mode ) {
				//case ALC_ANY_SOFT : break; // Unknown is already the default string
				case ALC_MONO_SOFT         : modeName = "Mono (1 channel)"; break;
				case ALC_STEREO_SOFT       : modeName = "Stereo (2 channels)"; break;
				case ALC_STEREO_BASIC_SOFT : modeName = "Basic Stereo"; break;
				case ALC_STEREO_UHJ_SOFT   :
					modeName = "Stereo-compatible 2-channel UHJ surround encoding";
					break;
				case ALC_STEREO_HRTF_SOFT  : modeName = "Stereo with HRTF"; break;
				case ALC_QUAD_SOFT         : modeName = "Quadraphonic (4 channels)"; break;
				case ALC_SURROUND_5_1_SOFT : modeName = "5.1 Surround"; break;
				case ALC_SURROUND_6_1_SOFT : modeName = "6.1 Surround"; break;
				case ALC_SURROUND_7_1_SOFT : modeName = "7.1 Surround"; break;
			}

			ImGui::Text( "Device's Playback Mode: %s with samplerate %dHz", modeName, sampleRate );
		} else {
			ImGui::Text( "Devices's Samplerate: %dHz", sampleRate );
		}

		if ( idSoundSystemLocal::alOutputLimiterAvailable ) {
			ALCint limiterState = 0;
			alcGetIntegerv( alDevice, ALC_OUTPUT_LIMITER_SOFT, 1, &limiterState );
			ImGui::Text( "Output-Limiter: %s", limiterState ? "Enabled" : "Disabled" );
		} else {
			ImGui::TextUnformatted( "(Output-Limiter extension ALC_SOFT_output_limiter not available)" );
		}

		if ( idSoundSystemLocal::alHRTFavailable ) {
			ALCint hrtfEnabled = 0;
			alcGetIntegerv( alDevice, ALC_HRTF_SOFT, 1, &hrtfEnabled );
			ImGui::Text( "HRTF is: %s", hrtfEnabled ? "Enabled" : "Disabled" );

			ImGui::Indent();
			ALCint status = 0;
			alcGetIntegerv( alDevice, ALC_HRTF_STATUS_SOFT, 1, &status );
			switch ( status ) {
				case ALC_HRTF_DISABLED_SOFT:
				case ALC_HRTF_ENABLED_SOFT:
					break;
				case ALC_HRTF_DENIED_SOFT:
					ImGui::TextWrapped( "HRTF is disabled because it's not allowed on the device, or disabled in the config (alsoft.conf/alsoftrc/alsoft.ini - ALC_HRTF_DENIED_SOFT)" );
					break;
				case ALC_HRTF_REQUIRED_SOFT:
					ImGui::TextWrapped( "HRTF is enabled because it's required, either by the hardware or by the config (alsoft.conf/alsoftrc/alsoft.ini - ALC_HRTF_REQUIRED_SOFT)" );
					break;
				case ALC_HRTF_HEADPHONES_DETECTED_SOFT:
					ImGui::TextWrapped( "HRTF is enabled because the device was detected as headphones (ALC_HRTF_HEADPHONES_DETECTED_SOFT)" );
					break;
				case ALC_HRTF_UNSUPPORTED_FORMAT_SOFT:
					ImGui::TextWrapped( "HRTF is disabled because it's unsupported with the current format, e.g. not stereo (ALC_HRTF_UNSUPPORTED_FORMAT_SOFT)" );
					break;
				default:
					ImGui::Text( "Not sure why HRTF is %s, unknown status value %d!", hrtfEnabled ? "enabled" : "disabled ", status );
			}
			ImGui::Unindent();
		}

		ImGui::EndDisabled();
		ImGui::TreePop();
	} else {
		AddTooltip( "Click to show information about the current OpenAL device" );
	}
}

// Code Modification - Gameplay Options
/*
====================
DrawRunOption

	Always run and toggle run do nothing in single player without
	in_allowAlwaysRunInSP, so one tick sets both and the box shows what really happens in the game.
====================
*/
static void DrawRunOption( idCVar& cvar, const char* label, const char* otherCVar, const char* desc )
{
	const bool allowed = cvarSystem->GetCVarBool( "in_allowAlwaysRunInSP" );
	bool on = allowed && cvar.GetBool();
	if ( ImGui::Checkbox( label, &on ) ) {
		cvar.SetBool( on );
		if ( on && !allowed ) {
			// the other one may be left over from multiplayer: don't switch it on along the way
			cvarSystem->SetCVarBool( otherCVar, false );
			cvarSystem->SetCVarBool( "in_allowAlwaysRunInSP", true );
		}
	}
	AddCVarOptionTooltips( cvar, desc );
}
// End of Code Modification - Gameplay Options

// Code Modification - Modern Multiplayer
static CVarOption multiplayerOptions[] = {
	CVarOption( "Connection" ),
	CVarOption( "net_portMapping", "Let my router open a way in while I host", OT_BOOL ),
	CVarOption( "net_ipv6", "Use IPv6 (from the next start on)", OT_BOOL ),
	CVarOption( "Movement" ),
	CVarOption( "net_clientInterpolate", "Smooth movement of other players", OT_BOOL ),
	CVarOption( "si_rewind", []( idCVar& cvar ) {
		bool on = cvar.GetInteger() > 0;
		if ( ImGui::Checkbox( "Shots hit what the shooter sees (games you host)", &on ) ) {
			cvar.SetInteger( on ? 250 : 0 );
		}
		AddCVarOptionTooltips( cvar );
	} ),
};
// End of Code Modification - Modern Multiplayer

static CVarOption gameOptions[] = {
	CVarOption( "Movement and Weapons" ),
	// Code Modification - Gameplay Options
	CVarOption( "in_alwaysRun", []( idCVar& cvar ) {
		DrawRunOption( cvar, "Always Run", "in_toggleRun", "Run without holding the sprint key, hold it to walk" );
	} ),
	CVarOption( "in_toggleRun", []( idCVar& cvar ) {
		DrawRunOption( cvar, "Toggle Run", "in_alwaysRun", "Press the sprint key once to run and once more to walk" );
	} ),
	CVarOption( "g_unlimitedSprint", "Unlimited Sprint", OT_BOOL ),
	// Code Modification - Player Movement
	CVarOption( "g_walkSpeedScale", "Normal Speed (1 = original)", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "g_sprintSpeedScale", "Sprint Speed (1 = original)", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "g_moveWeight", "Movement Weight (0 = original)", OT_FLOAT, 0.0f, 3.0f ),
	// End of Code Modification - Player Movement
	CVarOption( "g_jumpScale", "Jump Height (1 = original)", OT_FLOAT, 0.5f, 3.0f ),
	CVarOption( "g_fallDamage", "Fall Damage", OT_BOOL ),
	// End of Code Modification - Gameplay Options
	CVarOption( "in_toggleCrouch", "Toggle Crouch", OT_BOOL ),
	CVarOption( "in_toggleZoom", "Toggle Zoom", OT_BOOL ),
	CVarOption( "ui_autoReload", "Auto Weapon Reload", OT_BOOL ),
	CVarOption( "ui_autoSwitch", "Auto Weapon Switch", OT_BOOL ),
	// Code Modification - Gameplay Options
	CVarOption( "Combat" ),
	CVarOption( "g_playerDamageScale", "Your Weapon Damage (1 = original)", OT_FLOAT, 0.25f, 4.0f ),
	CVarOption( "g_enemyDamageScale", "Enemy Damage (1 = original)", OT_FLOAT, 0.5f, 4.0f ),
	CVarOption( "g_monsterHealthScale", "Monster Health (1 = original)", OT_FLOAT, 0.25f, 4.0f ),
	CVarOption( "g_bossHealthScale", "Boss Health (1 = original)", OT_FLOAT, 0.5f, 4.0f ),
	CVarOption( "g_fightPace", "Fights Follow Your Health and Ammo", OT_BOOL ),	// Code Modification - Fight Pace
	CVarOption( "g_healthRegen", "Health Regeneration (points per second, 0 = off)", OT_FLOAT, 0.0f, 10.0f ),
	CVarOption( "g_unlimitedAmmo", "Unlimited Ammo (you still reload)", OT_BOOL ),
	// End of Code Modification - Gameplay Options
	CVarOption( "Visual" ),
	CVarOption( "g_showHud", "Show HUD", OT_BOOL ),
	CVarOption( "com_showFPS", []( idCVar& cvar ) {
		int curFormat = idMath::ClampInt( 0, 2, cvar.GetInteger() );
		const char* choices = "Don't show framerate\0Show only framerate\0Show framerate and frame times (avg/min/max)\0";
		if ( NamedCombo( "Show Framerate (FPS)", &curFormat, choices ) ) {
			cvar.SetInteger( curFormat );
		}
		AddTooltip( "com_showFPS" );
		AddDescrTooltip( cvar.GetDescription() );
	} ),
	CVarOption( "ui_showGun", "Show Gun Model", OT_BOOL ),
	CVarOption( "g_decals", "Show Decals", OT_BOOL ),
	CVarOption( "g_bloodEffects", "Show Blood and Gibs", OT_BOOL ),
	// Code Modification - Gore Slider: the player decides how much gore there is
	CVarOption( "g_gore", []( idCVar& cvar ) {
		static const char *amounts[] = { "Off", "Standard", "2X", "4X", "8X", "16X" };
		int val = idMath::ClampInt( 0, 5, cvar.GetInteger() );
		if ( NamedSliderInt( "Gore Amount", &val, 0, 5, amounts[val], ImGuiSliderFlags_AlwaysClamp ) ) {
			cvar.SetInteger( val );
		}
		AddCVarOptionTooltips( cvar, "Blood, wounds, torn off parts, guts and organs. Standard is calm, every step tears more, 16X is over the top. Off keeps the original blood. 8X and 16X cost noticeable CPU in big fights." );
	} ),
	// End of Code Modification - Gore Slider
	// Code Modification - Blood Fluid
	CVarOption( "g_bloodFluid", "3D Blood (pours out of wounds, runs down stairs and walls)", OT_BOOL ),
	CVarOption( "g_bloodFluidPour", "3D Blood Amount", OT_FLOAT, 0.25f, 4.0f ),
	CVarOption( "r_bloodDropSize", "3D Blood Thickness (lower = thinner streams)", OT_FLOAT, 0.4f, 1.2f ),
	CVarOption( "r_vkLiquidBody", "Blood Brightness (lower = darker red)", OT_FLOAT, 0.1f, 0.6f ),
	CVarOption( "g_bloodFluidMaxDrops", "3D Blood Limit (particles)", OT_INT, 1024, 32768 ),
	CVarOption( "g_bloodFluidJets", "3D Blood Spray From Wounds (0 = only pours)", OT_FLOAT, 0.0f, 3.0f ),	// Code Modification - Arterial Spray
	CVarOption( "g_bloodFluidWeaken", "3D Blood Spurts Get Weaker (0 = steady, higher = sooner)", OT_FLOAT, 0.0f, 3.0f ),	// Code Modification - Arterial Spray
	CVarOption( "g_bloodFluidReach", "3D Blood Reach When Wounds Spurt (units, 0 = across the room)", OT_FLOAT, 0.0f, 100.0f ),
	CVarOption( "g_bloodArteries", "Artery Spray From Throat, Armpit And Groin Hits (0 = none)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_bloodExitWounds", "Blood Comes Out Of The Exit Wound (off = where the shot went in)", OT_BOOL ),
	CVarOption( "g_bloodWoundSpeed", "Blood Speed From Wounds (metres per second, 0 = every wound spurts)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_bloodArterySpeed", "Blood Speed From Arteries At Standard Gore (metres per second, 0 = across the room)", OT_FLOAT, 0.0f, 8.0f ),
	CVarOption( "g_bodyBlood", "Blood Running Down Bodies (0 = none)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_bodySoak", "Blood Covering Bodies Around Wounds (0 = small stains)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_bloodPools", "Blood Pools Under Bodies (0 = none)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_bloodScannedStains", "Scanned Blood Stains On Floors", OT_BOOL ),
	CVarOption( "g_bloodFluidStayTime", "3D Blood Drying Time (seconds)", OT_FLOAT, 1.0f, 120.0f ),
	// End of Code Modification - Blood Fluid
	// Code Modification - Blood Tracks
	CVarOption( "g_bloodTracks", "Bloody Footprints and Smears", OT_INT, 0, 2 ),
	CVarOption( "g_bloodOnGun", "Blood On Your Gun and Hands From Close Kills", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_visorBlood", "Blood On Your Visor From Close Kills (0 = none)", OT_FLOAT, 0.0f, 4.0f ),	// Code Modification - Visor
	// End of Code Modification - Blood Tracks
	// Code Modification - Flesh Tearing
	CVarOption( "g_tear", "Soft Body Tearing (monsters are blown to pieces)", OT_BOOL ),
	CVarOption( "g_tearDamage", "Flesh Toughness (share of the enemy's health, lower = more gore)", OT_FLOAT, 0.05f, 1.0f ),
	CVarOption( "g_tearBone", "Body Part Toughness (times the flesh, 0 = never bursts)", OT_FLOAT, 0.0f, 6.0f ),
	CVarOption( "g_tearShotgun", "Shotgun Tearing Strength (close blasts)", OT_FLOAT, 1.0f, 10.0f ),
	CVarOption( "g_tearThrow", "How Far Torn Off Parts Fly", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_tearCut", "Chainsaw Cuts Bodies Open", OT_BOOL ),	// Code Modification - Deep Cuts
	CVarOption( "g_tearSag", "How Far Cut Halves Hang Open", OT_FLOAT, 0.2f, 3.0f ),
	CVarOption( "g_tearRip", "Ripped Cuts With Strands (0 = clean)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_tearBullets", "Bullet Hole Size (0 = bullets tear out chunks)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_tearExit", "Exit Wounds, Times The Entry Wound (0 = none)", OT_FLOAT, 0.0f, 5.0f ),
	CVarOption( "g_tearPellets", "Small Holes Around Shotgun Wounds (-1 = one even hole)", OT_INT, -1.0f, 5.0f ),
	CVarOption( "g_tearMouse", "Test Mode: Left Mouse Button Cuts, Right One Pulls", OT_BOOL ),
	CVarOption( "g_tearSize", "Size Of Torn Pieces", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "g_tearTetra", "Flesh Stretches Before It Rips (tetrahedra, costs more)", OT_BOOL ),	// Code Modification - Tetra Flesh
	CVarOption( "g_tearStretch", "Flesh Stretch (low = lumps, high = strips)", OT_FLOAT, 0.2f, 4.0f ),
	CVarOption( "g_tearWobble", "Flesh Wobble (low = rubber, high = jelly)", OT_FLOAT, 0.2f, 4.0f ),
	// Code Modification - Weapon Wounds
	CVarOption( "g_tearWounds", "Wounds Match The Weapon", OT_BOOL ),
	CVarOption( "g_tearJaw", "Loose Jaws (how often, 0 = never)", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_tearDangle", "Dangling Flesh (how much, 0 = none)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_severedEyes", "Eyes Of Severed Heads Follow You", OT_BOOL ),
	// End of Code Modification - Weapon Wounds
	// End of Code Modification - Flesh Tearing
	CVarOption( "g_guts", "Guts Pour Out of Bellies", OT_BOOL ),	// Code Modification - Guts
	// Code Modification - Gore Sounds
	CVarOption( "g_goreSounds", "Gore Sounds (tearing, breaking bones, dripping blood, dying breaths)", OT_BOOL ),
	CVarOption( "g_goreSoundVolume", "Gore Sound Volume (decibels, 0 = normal)", OT_FLOAT, -30.0f, 12.0f ),
	CVarOption( "g_gurgleOdds", "How Many Dying Monsters Gurgle (0 = none, 1 = all, one a minute at most)", OT_FLOAT, 0.0f, 1.0f ),
	// End of Code Modification - Gore Sounds
	CVarOption( "g_organs", "Organs Slip Out of Torn Bodies", OT_BOOL ),	// Code Modification - Organs
	CVarOption( "g_organsMax", "Most Organs Lying Around", OT_INT, 0, 200 ),	// Code Modification - Organs
	CVarOption( "g_bloodKinds", "Green Spider Blood, Lost Souls Only Explode", OT_BOOL ),	// Code Modification - Blood Kinds
	CVarOption( "g_keepCorpses", "Corpses Stay (monsters never burn away or vanish)", OT_BOOL ),	// Code Modification - Keep Corpses
	CVarOption( "g_oneHeadshotKill", "One Headshot Kills Human Enemies (zombies, Z-Sec)", OT_BOOL ),	// Code Modification - Headshot Kills
	// Code Modification - Bleed Damage
	CVarOption( "g_bleedDamage", "Bleeding (blood lost after a hit, share of its damage, 0 = off)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_bleedTime", "Bleeding Time (seconds)", OT_FLOAT, 2.0f, 60.0f ),
	// End of Code Modification - Bleed Damage
	// Code Modification - Wound Reactions
	CVarOption( "g_woundReact", "Monsters Hold Their Wounds and Limp", OT_BOOL ),
	CVarOption( "g_crawl", "Monsters Crawl On Without Legs (off = losing a leg kills)", OT_BOOL ),
	CVarOption( "g_crawlHalf", "Monsters Cut in Two That Crawl On (share, 0 = none)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_crawlSpeed", "Crawling Speed", OT_FLOAT, 5.0f, 200.0f ),
	CVarOption( "g_procAnimStagger", "Hits Push Monsters Off Balance (0 = off)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_strideWarp", "Steps Match the Speed (no sliding feet)", OT_BOOL ),
	// Code Modification - Game Steps
	CVarOption( "g_gameHz", []( idCVar &cvar ) {
			int fast = cvar.GetInteger() >= 120;
			if ( ImGui::Combo( "Steps of the Game a Second (from the next level load)", &fast, "60 (original, less processor time)\0" "120\0" ) ) {
				cvar.SetInteger( fast ? 120 : 60 );
			}
			AddCVarOptionTooltips( cvar );
		} ),
	// End of Code Modification - Game Steps
	CVarOption( "g_smoothAnims", "Monsters Flow From One Move Into the Next (off = original, they snap)", OT_BOOL ),	// Code Modification - Smooth Animations
	CVarOption( "r_jointBlend", "Elbows, Knees and Wrists Keep Their Shape (0 = original, they thin and pinch)", OT_FLOAT, 0.0f, 1.0f ),	// Code Modification - Joint Blending
	CVarOption( "g_physicsJolt", "Jolt Physics for Loose Objects (from the next level load)", OT_BOOL ),
	CVarOption( "g_physicsJoltRagdolls", "Jolt Physics for Falling Bodies Too", OT_BOOL ),
	CVarOption( "g_ragdollTension", "Muscle Tension of the Dying (0 = limp at once)", OT_FLOAT, 0.0f, 3.0f ),
	CVarOption( "g_slowDeath", "Enemies That Die Slowly (share, 0 = none)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_slowDeathTime", "Seconds a Slow Death Takes", OT_FLOAT, 1.0f, 30.0f ),
	CVarOption( "g_corpseTwitch", "Dead Bodies That Twitch as You Pass (share, 0 = none)", OT_FLOAT, 0.0f, 1.0f ),
	CVarOption( "g_corpseScare", "Dead Body Jerks Up at You, Every ... Minutes (0 = never)", OT_FLOAT, 0.0f, 180.0f ),
	// End of Code Modification - Wound Reactions
	// End of Code Modification - Limb Damage
	CVarOption( "g_doubleVision", "Show Double Vision when Taking Damage", OT_BOOL ),
	CVarOption( "g_hitEffect", "Mess Up Player Camera when Taking Damage", OT_BOOL ),
	CVarOption( "con_noPrint", "Print console output only to console, don't show when it's closed", OT_BOOL ),

	// Code Modification - Remaster Options: modern comfort options; every default keeps the original game
	CVarOption( "Remaster" ),
	CVarOption( "g_headBob", []( idCVar& cvar ) {
		int val = idMath::ClampInt( 0, 2, cvar.GetInteger() );
		if ( NamedCombo( "Head Bob", &val, "Off\0Original\0Gentle\0" ) ) {
			cvar.SetInteger( val );
		}
		AddCVarOptionTooltips( cvar, "Gentle: a small step dip and sway instead of the original bob" );
	} ),
	CVarOption( "r_weaponFov", "Weapon Field of View (0 = same as world)", OT_INT, 0.0f, 120.0f ),
	CVarOption( "g_hitmarker", "Show Hitmarker on the Crosshair", OT_BOOL ),
	CVarOption( "g_subtitles", "Subtitles for PDA Audio Logs and Videos", OT_BOOL ),
	CVarOption( "g_subtitleScale", "Subtitle Size", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "com_skipIntroVideos", "Skip Intro Videos", OT_BOOL ),
	CVarOption( "hud_anchor", "Widescreen HUD (anchor to the screen edges)", OT_BOOL ),
	CVarOption( "hud_scale", "HUD Scale", OT_FLOAT, 0.5f, 2.0f ),
	CVarOption( "hud_safeArea", "HUD Safe Area (distance from the screen edges)", OT_FLOAT, 0.0f, 0.15f ),
	CVarOption( "g_mapOpacity", "Map Screen Opacity (bind a key to toggleMap)", OT_FLOAT, 0.2f, 1.0f ),
	// End of Code Modification - Remaster Options

	// Code Modification - Remaster Exploration: the supply balance that makes searching the
	// levels pay off; every value 1 (or 0 for the bonuses) is the original game
	CVarOption( "Survival and Exploration" ),
	CVarOption( "g_defaultResources", "Default Resources (original Doom 3 ammo, health and armour)", OT_BOOL ),	// Code Modification - Default Resources
	CVarOption( "g_magazineScale", "Magazine Size (1 = original, from the next weapon switch)", OT_FLOAT, 0.25f, 2.0f ),
	CVarOption( "g_ammoPickupScale", "Ammo from Pickups (all items)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_pathSupplyScale", "Supplies on the Main Path", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_stashSupplyScale", "Supplies in Lockers, Cabinets and Gun Racks", OT_FLOAT, 0.0f, 4.0f ),
	CVarOption( "g_enemyDropScale", "Supplies Dropped by Enemies", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_lateGameSupplyScale", "Extra Factor for Late-Game Levels (path and drops)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_logMaxHealthBonus", "Max Health per PDA or Video Found", OT_INT, 0.0f, 10.0f ),
	CVarOption( "g_logHealBonus", "Health Restored per PDA or Video Found", OT_INT, 0.0f, 50.0f ),
	CVarOption( "g_healthStationScale", "Health Station Charge (from the next level start)", OT_FLOAT, 0.0f, 2.0f ),
	CVarOption( "g_healthStationNeedsPDA", "Health Stations Need the Level's PDA", OT_BOOL ),
	// End of Code Modification - Remaster Exploration
};

static char playerNameBuf[128] = {};
static idCVar* ui_nameVar = nullptr;

void InitGameOptionsMenu()
{
	ui_nameVar = cvarSystem->Find( "ui_name" );

	// Note: ImGui uses UTF-8 for strings, Doom3 uses ISO8859-1, so we need to translate
	if ( D3_ISO8859_1toUTF8( ui_nameVar->GetString(), playerNameBuf, sizeof(playerNameBuf) ) == nullptr ) {
		// returning NULL means playerNameBuf wasn't big enough - that shouldn't happen,
		// at least the player name input in the original menu only allowed 40 chars
		playerNameBuf[sizeof(playerNameBuf)-1] = '\0';
	}

	InitOptions( gameOptions, IM_ARRAYSIZE(gameOptions) );
	InitOptions( multiplayerOptions, IM_ARRAYSIZE(multiplayerOptions) );	// Code Modification - Modern Multiplayer
}

static int PlayerNameInputTextCallback(ImGuiInputTextCallbackData* data)
{
	if ( data->EventChar > 0xFF ) { // some unicode char that ISO8859-1 can't represent
		data->EventChar = 0;
		return 1;
	}

	if ( data->Buf ) {
		// we want at most 40 codepoints
		int newLen = D3_UTF8CutOffAfterNCodepoints( data->Buf, 40 );
		if ( newLen != data->BufTextLen ) {
			data->BufTextLen = newLen;
			data->BufDirty = true;
		}
	}

	return 0;
}

void DrawGameOptionsMenu()
{
	ImGui::Spacing();

	ImGuiInputTextFlags flags = ImGuiInputTextFlags_CallbackEdit | ImGuiInputTextFlags_CallbackCharFilter;
	if ( ImGui::InputText( "Player Name", playerNameBuf, sizeof(playerNameBuf), flags, PlayerNameInputTextCallback )
	     && playerNameBuf[0] != '\0' )
	{
		char playerNameIso[128] = {};
		if ( D3_UTF8toISO8859_1( playerNameBuf, playerNameIso, sizeof(playerNameIso), '!' ) != NULL ) {
			playerNameIso[40] = '\0'; // limit to 40 chars, like the original menu
			ui_nameVar->SetString( playerNameIso );
			// update the playerNameBuf to reflect the name as it is now: limited to 40 chars
			// and possibly containing '!' from non-translatable unicode chars
			D3_ISO8859_1toUTF8( ui_nameVar->GetString(), playerNameBuf, sizeof(playerNameBuf) );
		} else {
			D3::ImGuiHooks::ShowWarningOverlay( "Player Name way too long (max 40 chars) or contains invalid UTF-8 encoding!" );
			playerNameBuf[0] = '\0';
		}
	}
	AddTooltip( "ui_name" );

	DrawOptions( gameOptions, IM_ARRAYSIZE(gameOptions) );
}


// Code Modification - Modern Multiplayer
static void DrawMultiplayerMenu()
{
	static char joinText[128] = "";
	static idStr reachability;
	static idStr invite;
	static unsigned int lastLook = 0;

	// asks the system for its network adapters, so not in every frame
	const unsigned int now = Sys_Milliseconds();
	if ( lastLook == 0 || now - lastLook > 1000 ) {
		lastLook = now;
		reachability = idAsyncNetwork::server.GetReachability();
		invite = idAsyncNetwork::server.GetInvite();
	}

	ImGui::SeparatorText( "Your Game" );
	ImGui::TextWrapped( "%s", reachability.c_str() );
	ImGui::BeginDisabled( invite.Length() == 0 );
	if ( ImGui::Button( "Copy Invite" ) ) {
		Sys_SetClipboardData( invite.c_str() );
	}
	ImGui::EndDisabled();
	AddTooltip( "invite" );
	ImGui::TextWrapped( "The invite holds your internet address, so send it only to people you want to play with." );

	// Code Modification - Co-op
	ImGui::SeparatorText( "Co-op Campaign" );
	int skill = idMath::ClampInt( 0, 3, cvarSystem->GetCVarInteger( "g_skill" ) );
	if ( ImGui::Combo( "Difficulty", &skill, "Recruit\0Marine\0Veteran\0Nightmare\0" ) ) {
		cvarSystem->SetCVarInteger( "g_skill", skill );
	}
	if ( ImGui::Button( "Start from the Beginning" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "coop new\n" );
	}
	AddTooltip( "coop new" );
	ImGui::SameLine();
	if ( ImGui::Button( "Continue" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "coop\n" );
	}
	AddTooltip( "coop" );
	ImGui::SameLine();
	if ( ImGui::Button( "Bring Everybody Together" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "coopRegroup\n" );
	}
	AddTooltip( "coopRegroup" );
	ImGui::TextWrapped( "Your friends join you with the invite above. Continue starts at the last level you reached together. "
		"A game you play alone ends when you start one of these, so save it first." );
	// End of Code Modification - Co-op

	ImGui::SeparatorText( "Join a Friend" );
	// These are commands and not calls, because joining tears down the game this menu is drawn over
	if ( ImGui::Button( "Join with the Copied Invite" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "join\n" );
	}
	AddTooltip( "join" );
	ImGui::InputTextWithHint( "##jointext", "invite, code or address", joinText, sizeof( joinText ) );
	ImGui::SameLine();
	ImGui::BeginDisabled( joinText[0] == '\0' );
	if ( ImGui::Button( "Join" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "join \"%s\"\n", idAsyncNetwork::SanitizeCommandArg( joinText ).c_str() ) );
	}
	ImGui::EndDisabled();

	DrawOptions( multiplayerOptions, IM_ARRAYSIZE( multiplayerOptions ) );
}
// End of Code Modification - Modern Multiplayer


static bool showStyleEditor = false;

// Code Modification - Safe Files
/*
====================
DrawSettingsBackups
====================
*/
static void DrawSettingsBackups()
{
	static idStrList names;
	static int selected = 0;
	static bool restored = false;
	if ( ImGui::IsWindowAppearing() ) {
		SettingsBackup_List( names );
		selected = 0;
		restored = false;
	}

	ImGui::SeparatorText( "Settings Backups" );
	if ( names.Num() == 0 ) {
		ImGui::TextDisabled( "There are none yet. One is made at each start after a session that changed something." );
	} else {
		if ( ImGui::BeginCombo( "Settings of", names[selected] ) ) {
			for ( int i = 0; i < names.Num(); i++ ) {
				if ( ImGui::Selectable( names[i], i == selected ) ) {
					selected = i;
				}
			}
			ImGui::EndCombo();
		}
		if ( ImGui::Button( "Restore These Settings" ) ) {
			const idStr name = names[selected];
			SettingsBackup_Restore( name );
			SettingsBackup_List( names );
			selected = Max( 0, names.FindIndex( name ) );
			restored = true;
		}
		AddTooltip( "Brings back all settings and key bindings of that date.\nThe present ones are kept as the newest backup, so you can go back." );
		if ( restored ) {
			ImGui::SameLine();
			ImGui::TextUnformatted( "Done. Restart the game for all of them to take effect." );
		}
	}
	ImGui::Spacing();
	ImGui::Separator();
}
// End of Code Modification - Safe Files

static void DrawOtherOptionsMenu( bool &showSettingsWindow )
{
	DrawSettingsBackups();	// Code Modification - Safe Files
	ImGui::Spacing();
	float scale = D3::ImGuiHooks::GetScale();
	if ( ImGui::DragFloat("ImGui scale", &scale, 0.005f, 0.25f, 8.0f, "%.3f") ) {
		D3::ImGuiHooks::SetScale( scale );
	}
	ImGui::SameLine();
	if ( ImGui::Button("Reset") ) {
		D3::ImGuiHooks::SetScale( -1.0f );
	}

	int style_idx = imgui_style.GetInteger();
	if ( NamedCombo( "ImGui Style", &style_idx, "dhewm3\0ImGui Default\0Userstyle\0") )
	{
		switch( style_idx )
		{
			case 0: D3::ImGuiHooks::SetImGuiStyle( D3::ImGuiHooks::Style::Dhewm3 ); break;
			case 1: D3::ImGuiHooks::SetImGuiStyle( D3::ImGuiHooks::Style::ImGui_Default ); break;
			case 2: D3::ImGuiHooks::SetImGuiStyle( D3::ImGuiHooks::Style::User ); break;
		}
		imgui_style.SetInteger( style_idx );
	}

	ImGui::Spacing();

	ImGui::Checkbox( "Show Dear ImGui Style Editor", &showStyleEditor );

	ImGui::SameLine();

	if ( ImGui::Button( "Write Userstyle" ) ) {
		D3::ImGuiHooks::WriteUserStyle();
		imgui_style.SetInteger( 2 );
	}
	AddTooltip( "Writes the current style settings (incl. colors) as userstyle" );

	static bool onlyChanges = false;
	if ( ImGui::Button( "Copy style code to clipboard" ) ) {
		D3::ImGuiHooks::CopyCurrentStyle( onlyChanges );
	}
	AddTooltip( "Generates C++ code for the current style settings (incl. colors) and copies it into the clipboard" );

	ImGui::SameLine();

	ImGui::Checkbox( "Only changed settings", &onlyChanges );
	AddTooltip( "Only generate C++ code for attributes/colors that are changed compared to the default (dark) ImGui theme" );

	ImGui::Spacing();

	if ( ImGui::Button( "Show ImGui Demo" ) ) {
		D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Demo );
	}

	// Code Modification - Two Eyes
	ImGui::SeparatorText( "VR speed test" );
	const bool inLevel = sessLocal.mapSpawned;
	ImGui::BeginDisabled( inLevel );
	if ( ImGui::Button( "Start VR speed test" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "vrTest\n" );
		showSettingsWindow = false;
	}
	ImGui::EndDisabled();
	ImGui::TextWrapped( inLevel ? "Only from the main menu, because it loads another level."
		: "Loads Mars City and draws it the way a headset would need it. Takes a few minutes, no headset needed." );
	// End of Code Modification - Two Eyes
}

} //anon namespace

static bool BeginTabChild( const char* name )
{
	bool ret = ImGui::BeginChild( name, ImVec2(0, 0), 0, ImGuiChildFlags_NavFlattened );
	float itemWidth = fminf( ImGui::GetWindowWidth() * 0.5f, ImGui::GetFontSize() * 20.0f );
	ImGui::PushItemWidth( itemWidth );
	return ret;
}

static ImVec2 settingsMenuDefaultSize;
static ImVec2 settingsMenuDefaultPos;

static bool d3settingsWinInitialized = false;

static void InitDhewm3SettingsMenu()
{
	InitBindingEntries();
	InitOptions( controlOptions, IM_ARRAYSIZE(controlOptions) );

	InitVideoOptionsMenu();
	InitAudioOptionsMenu();
	InitGameOptionsMenu();

	const ImGuiStyle& style = ImGui::GetStyle();
	float defaultWidth = ImGui::CalcTextSize( "Control BindingsControl OptionsVideo OptionsAudio OptionsGame OptionsVoiceOther Options" ).x; // Code Modification - Voice Controls: one more
	defaultWidth += 2.0f * style.WindowPadding.x + 14.0f * style.FramePadding.x + 6.0f * style.ItemInnerSpacing.x;
	ImVec2 displaySize = ImGui::GetIO().DisplaySize;
	settingsMenuDefaultSize.x = fminf( defaultWidth, displaySize.x * 0.8f );
	settingsMenuDefaultSize.y = displaySize.y * 0.95f;

	settingsMenuDefaultPos = displaySize * 0.025f;
	d3settingsWinInitialized = true;
}

// called from D3::ImGuiHooks::NewFrame() (if this window is enabled)
void Com_DrawDhewm3SettingsMenu()
{
	bool showSettingsWindow = true;

	if ( !d3settingsWinInitialized ) {
		// NOTE: InitDhewm3SettingsMenu() must be called after/by NewFrame(), because it calls
		//       ImGui::CalcTextSize() which needs a valid font texture. Especially after
		//       switching between windowed and fullscreen mode with Alt-Enter, calling it from
		//       Com_OpenCloseDhewm3SettingsMenu() caused problems (crashes)
		InitDhewm3SettingsMenu();
	}

	// to avoid people being too confused by the collapse window feature,
	// uncollapse it when it's being opened (so pressing F10 twice will restore your window)
	ImGui::SetNextWindowCollapsed( false, ImGuiCond_Appearing );
	// for some reason ImGui doesn't calculate a sane default window size when using
	// childwindows in the tabs and on first use the window is just the icons in the taskbar
	// so set a sane default size the first time it's opened (afterwards the size set by the
	// user is respected)
	ImGui::SetNextWindowSize( settingsMenuDefaultSize, ImGuiCond_FirstUseEver );
	// set a sane default pos first time each session (if the window somehow gets "lost" after
	// switching to a lower resolution, restarting dhewm3 will fix it)
	ImGui::SetNextWindowPos( settingsMenuDefaultPos, ImGuiCond_Once );

	ImGui::Begin("dhewm3 Settings", &showSettingsWindow);

	// Code Modification - Original Doom 3
	if ( Com_OriginalDoom3() ) {
		ImGui::TextWrapped( "Original Doom 3 is on. Changes to the added gameplay and gore options only last until you quit." );
	}
	// End of Code Modification - Original Doom 3

	ImGuiTabBarFlags tab_bar_flags = ImGuiTabBarFlags_None;
	if (ImGui::BeginTabBar("SettingsTabBar", tab_bar_flags))
	{
		if ( ImGui::BeginTabItem("Control Bindings") ) {
			BeginTabChild("bindchild");
			DrawBindingsMenu();
			ImGui::EndChild();
			ImGui::EndTabItem();
		} else {
			bindingsMenuAlreadyOpen = false;
		}
		if ( ImGui::BeginTabItem("Control Options") ) {
			BeginTabChild( "ctrlchild" );
			DrawOptions( controlOptions, IM_ARRAYSIZE(controlOptions) );
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Video Options"))
		{
			BeginTabChild( "vidchild" );
			DrawVideoOptionsMenu();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Audio Options"))
		{
			ImGui::BeginChild( "audiochild" );
			DrawAudioOptionsMenu();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Game Options"))
		{
			BeginTabChild( "gamechild" );
			DrawGameOptionsMenu();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		// Code Modification - Voice Controls
		if ( ImGui::BeginTabItem( "Voice" ) ) {
			BeginTabChild( "voicechild" );
			Voice_DrawSettings();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		// End of Code Modification - Voice Controls
		// Code Modification - Modern Multiplayer
		if (ImGui::BeginTabItem("Multiplayer"))
		{
			BeginTabChild( "mpchild" );
			DrawMultiplayerMenu();
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		// End of Code Modification - Modern Multiplayer
		if (ImGui::BeginTabItem("Other Options"))
		{
			BeginTabChild( "otherchild" );
			DrawOtherOptionsMenu( showSettingsWindow );
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		ImGui::EndTabBar();
	}

	if ( showStyleEditor ) {
		ImGui::Begin( "Dear ImGui Style Editor", &showStyleEditor );
		ImGui::ShowStyleEditor();
		ImGui::End();
	}

	ImGui::End();
	if (!showSettingsWindow) {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
	}
}


// !! Don't call this function directly, always use                          !!
// !! D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings )     !!
// !! or D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings ) !!
// (unless you're implementing those two functions, they call this..)
void Com_OpenCloseDhewm3SettingsMenu( bool open )
{
	if ( open ) {
		if ( !sessLocal.IsMultiplayer() ) {
			// if we're in a SP game, pause the game.
			// g_stopTime is the best we have for this..
			// advantage of this, compared to the main menu with its settings menu:
			// gamma and brightness can be modified and the effect is visible in realtime,
			// but (at least in SP..) the player is still safe from monsters while doing this
			idCVar* stopTime = cvarSystem->Find( "g_stoptime" );
			if ( stopTime != nullptr ) {
				stopTime->SetBool( true );
			}
		}

		d3settingsWinInitialized = false; // make sure it's initialized in first frame
	} else {
		// unset g_stopTime (no matter if we're in MP now, maybe we weren't
		// when the menu was opened, just set it to false now to be sure)
		idCVar* stopTime = cvarSystem->Find( "g_stoptime" );
		if ( stopTime != nullptr ) {
			stopTime->SetBool( false );
		}
	}
}

void Com_Dhewm3Settings_f( const idCmdArgs &args )
{
	bool menuOpen = (D3::ImGuiHooks::GetOpenWindowsMask() & D3::ImGuiHooks::D3_ImGuiWin_Settings) != 0;
	if ( !menuOpen ) {
		D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
	} else {
		if ( ImGui::IsWindowFocused( ImGuiFocusedFlags_AnyWindow ) ) {
			// if the settings window is open and an ImGui window has focus,
			// close the settings window when "dhewm3Settings" is executed
			D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
		} else {
			// if the settings window is open but no ImGui window has focus,
			// give focus to one of the ImGui windows.
			// useful to get the cursor back when ingame..
			ImGui::SetNextWindowFocus();
		}
	}
}

#else // IMGUI_DISABLE - just a stub function

#include "Common.h"

void Com_Dhewm3Settings_f( const idCmdArgs &args )
{
	common->Warning( "Dear ImGui is disabled in this build, so the dhewm3 settings menu is not available!" );
}

#endif
