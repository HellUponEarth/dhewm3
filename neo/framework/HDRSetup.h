// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __HDRSETUP_H__
#define __HDRSETUP_H__

/*
===============================================================================

	The picture setup window (console command hdrSetup, or the button in the Video Options of the F10 menu).

	It leads through the settings that depend on the monitor and the room, with a test picture for each:
	HDR output on or off (r_vkHDROutput), the brightest the monitor can show (r_vkHDRPeak), how bright white is
	(r_vkHDRPaperWhite), and how much is visible in the dark (r_gamma, r_brightness).  On a monitor without HDR
	only the last step is offered.  To add a step: a row in hdrSteps[], its text in HDRSetup_DrawWindow and its test
	picture in HDRSetup_Draw.  A test picture brighter than white must come from the present shader (r_vkHDRTest,
	present_hdr.frag), everything else is drawn like a HUD.

===============================================================================
*/

void		HDRSetup_Init( void );				// adds the console command

#ifndef IMGUI_DISABLE
void		HDRSetup_Open( bool open );			// only for D3::ImGuiHooks::OpenWindow / CloseWindow
void		HDRSetup_DrawWindow( void );		// after ImGui::NewFrame, while the window is open
void		HDRSetup_Draw( void );				// the test picture, on top of the finished screen
#else
inline void	HDRSetup_Draw( void ) {}
#endif

#endif /* !__HDRSETUP_H__ */
