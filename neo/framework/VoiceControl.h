// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __VOICECONTROL_H__
#define __VOICECONTROL_H__

/*
===============================================================================

	Menus and console commands by voice. See docs/VoiceControls.md

	voice_mode 0, the default, does nothing at all: no thread, no microphone, no library loaded.

===============================================================================
*/

#ifndef ID_DEDICATED

void		Voice_Init( void );									// adds the console commands
void		Voice_Shutdown( void );
void		Voice_Frame( void );								// once per frame, where console commands run too
void		Voice_Draw( void );									// on top of the finished screen
bool		Voice_KeyEvent( const sysEvent_t *event );			// true if the key was meant for the voice control

#ifndef IMGUI_DISABLE
void		Voice_ImGuiFrame( void );							// after ImGui::NewFrame, before the windows
void		Voice_DrawSettings( void );							// the page of the F10 menu

			// ImGui tells what its widgets are called, except for these two kinds. Call right before the widget.
void		Voice_NameCombo( const char *label );
void		Voice_NameSlider( const char *label );
			// Call right after the slider: how far the player asked it to move, as a share of its range
float		Voice_SliderStep( const char *label );
#endif

#else

inline void	Voice_Init( void ) {}
inline void	Voice_Shutdown( void ) {}
inline void	Voice_Frame( void ) {}
inline void	Voice_Draw( void ) {}
inline bool	Voice_KeyEvent( const sysEvent_t *event ) { return false; }

#endif

#endif /* !__VOICECONTROL_H__ */
