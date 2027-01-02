// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/HDRSetup.h"

#ifndef IMGUI_DISABLE

#include "framework/Session_local.h"
#include "renderer/RenderSystem.h"
#include "sys/sys_imgui.h"

enum hdrStep_t {
	HDR_STEP_OUTPUT,
	HDR_STEP_PEAK,
	HDR_STEP_WHITE,
	HDR_STEP_DARK,
	HDR_NUM_STEPS
};

static const struct hdrStepInfo_t {
	const char *	title;
	bool			needsHDR;		// left out while the monitor gets a normal picture
} hdrSteps[HDR_NUM_STEPS] = {
	{ "HDR", false },
	{ "Brightest Light", true },
	{ "White", true },
	{ "Darkness", false }
};

// the grey boxes of the darkness step, as shares of white: 3, 6, 12 and 24 of 255
static const float hdrDarkBoxes[4] = { 0.012f, 0.024f, 0.047f, 0.094f };

static int	hdrStep = HDR_STEP_OUTPUT;
static bool	hdrPausedGame = false;

/*
====================
HDRSetup_Cvar

	The renderer's cvars by name: it may be another renderer one day, and then the window only shows fewer steps
====================
*/
static idCVar *HDRSetup_Cvar( const char *name ) {
	return cvarSystem->Find( name );
}

/*
====================
HDRSetup_Active

	Whether the monitor gets an HDR picture at this moment
====================
*/
static bool HDRSetup_Active( void ) {
	return cvarSystem->GetCVarInteger( "r_vkHDRActive" ) != 0;
}

/*
====================
HDRSetup_Offered
====================
*/
static bool HDRSetup_Offered( int step ) {
	return !hdrSteps[step].needsHDR || HDRSetup_Active();
}

/*
====================
HDRSetup_Move

	To the next step in a direction that is offered; -1 if there is none
====================
*/
static int HDRSetup_Move( int from, int direction ) {
	for ( int step = from + direction; step >= 0 && step < HDR_NUM_STEPS; step += direction ) {
		if ( HDRSetup_Offered( step ) ) {
			return step;
		}
	}
	return -1;
}

/*
====================
HDRSetup_Open
====================
*/
void HDRSetup_Open( bool open ) {
	idCVar *stopTime = HDRSetup_Cvar( "g_stopTime" );
	if ( open ) {
		hdrStep = HDR_STEP_OUTPUT;
		// the test pictures cover the game, so it must not go on behind them
		hdrPausedGame = stopTime != NULL && !stopTime->GetBool() && !sessLocal.IsMultiplayer();
		if ( hdrPausedGame ) {
			stopTime->SetBool( true );
		}
		return;
	}
	if ( hdrPausedGame && stopTime != NULL ) {
		stopTime->SetBool( false );
	}
	hdrPausedGame = false;
	cvarSystem->SetCVarBool( "r_vkHDRTest", false );
}

/*
====================
HDRSetup_Slider

	A slider with a button to each side, for those who can't drag well.  Returns true when the value changed.
====================
*/
static bool HDRSetup_Slider( const char *label, const char *cvarName, float low, float high, float step, const char *format ) {
	idCVar *cvar = HDRSetup_Cvar( cvarName );
	if ( cvar == NULL ) {
		return false;
	}
	float value = cvar->GetFloat();
	const float before = value;
	ImGui::PushID( cvarName );
	if ( ImGui::Button( "Less" ) ) {
		value -= step;
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x * 0.5f );
	ImGui::SliderFloat( "##value", &value, low, high, format );
	ImGui::SameLine();
	if ( ImGui::Button( "More" ) ) {
		value += step;
	}
	ImGui::SameLine();
	ImGui::TextUnformatted( label );
	ImGui::PopID();
	value = idMath::ClampFloat( low, high, value );
	if ( value == before ) {
		return false;
	}
	cvar->SetFloat( value );
	return true;
}

/*
====================
HDRSetup_DrawWindow
====================
*/
void HDRSetup_DrawWindow( void ) {
	if ( !HDRSetup_Offered( hdrStep ) ) {
		hdrStep = HDR_STEP_OUTPUT;	// HDR went off under a step that needs it
	}
	cvarSystem->SetCVarBool( "r_vkHDRTest", hdrStep == HDR_STEP_PEAK );

	// fixed along the bottom, as tall as the step's text needs: the test pictures are in the upper part
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos( ImVec2( screen.x * 0.5f, screen.y * 0.98f ), ImGuiCond_Always, ImVec2( 0.5f, 1.0f ) );
	ImGui::SetNextWindowSize( ImVec2( Min( screen.x * 0.94f, 900.0f ), 0.0f ), ImGuiCond_Always );
	bool open = true;
	if ( !ImGui::Begin( "Picture Setup", &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize ) ) {
		ImGui::End();
		return;
	}

	ImGui::SeparatorText( hdrSteps[hdrStep].title );
	switch ( hdrStep ) {
		case HDR_STEP_OUTPUT: {
			idCVar *output = HDRSetup_Cvar( "r_vkHDROutput" );
			if ( output == NULL ) {
				ImGui::TextWrapped( "This renderer has no HDR output. The last step still sets how much you see in the dark." );
				break;
			}
			bool on = output->GetBool();
			if ( ImGui::Checkbox( "Send HDR to the monitor", &on ) ) {
				output->SetBool( on );
			}
			if ( HDRSetup_Active() ) {
				ImGui::TextWrapped( "HDR is on (%s). Lamps, fire and sparks shine brighter than white, the rest of the picture stays as dark as it is. "
					"The next two steps fit it to your monitor.", cvarSystem->GetCVarInteger( "r_vkHDRActive" ) == 1 ? "HDR10" : "scRGB" );
			} else if ( on ) {
				ImGui::TextWrapped( "Your monitor isn't in HDR mode, so it gets a normal picture. In Windows: Settings, System, Display, turn on \"Use HDR\" "
					"(or press Windows + Alt + B), then come back here. Fullscreen works best." );
			} else {
				ImGui::TextWrapped( "HDR is off. If your monitor has HDR, tick the box. Without it, go on: the last step sets how much you see in the dark." );
			}
			break;
		}
		case HDR_STEP_PEAK:
			ImGui::TextWrapped( "The square above is as bright as your monitor can go. Press \"Less\" until you see a cross in it, "
				"then \"More\" until the cross is just gone. If it never goes away, set the number your monitor is sold with (HDR 600 = 600)." );
			HDRSetup_Slider( "nits", "r_vkHDRPeak", 200.0f, 4000.0f, 50.0f, "%.0f" );
			break;
		case HDR_STEP_WHITE:
			ImGui::TextWrapped( "The middle box is plain white, the brightness of menus, the HUD and a white wall. Set it as bright as a sheet of paper "
				"should be in your room: 200 suits most rooms, 120 to 160 a dark one. Lamps and fire go above it by themselves." );
			HDRSetup_Slider( "nits", "r_vkHDRPaperWhite", 80.0f, 500.0f, 10.0f, "%.0f" );
			break;
		case HDR_STEP_DARK:
			ImGui::TextWrapped( "Four dark boxes on black. The right one should be easy to see and the left one barely or not at all. "
				"This game is meant to be dark, you have a flashlight: if all four are easy to see, turn it down." );
			HDRSetup_Slider( "Gamma", "r_gamma", 0.5f, 3.0f, 0.05f, "%.2f" );
			HDRSetup_Slider( "Brightness", "r_brightness", 0.5f, 2.0f, 0.05f, "%.2f" );
			break;
	}

	ImGui::Spacing();
	const int back = HDRSetup_Move( hdrStep, -1 ), next = HDRSetup_Move( hdrStep, 1 );
	ImGui::BeginDisabled( back < 0 );
	if ( ImGui::Button( "Back" ) ) {
		hdrStep = back;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if ( next >= 0 ) {
		if ( ImGui::Button( "Next" ) ) {
			hdrStep = next;
		}
	} else if ( ImGui::Button( "Done" ) ) {
		open = false;
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Reset This Step" ) ) {
		static const char *const stepCvars[HDR_NUM_STEPS][2] = {
			{ "r_vkHDROutput", NULL }, { "r_vkHDRPeak", NULL }, { "r_vkHDRPaperWhite", NULL }, { "r_gamma", "r_brightness" }
		};
		for ( int i = 0; i < 2; i++ ) {
			if ( stepCvars[hdrStep][i] != NULL && HDRSetup_Cvar( stepCvars[hdrStep][i] ) != NULL ) {
				cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "reset %s\n", stepCvars[hdrStep][i] ) );
			}
		}
	}
	ImGui::End();

	if ( !open ) {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_HDRSetup );
	}
}

/*
====================
HDRSetup_Box

	In the 640 x 480 units of the menus; value: share of white
====================
*/
static void HDRSetup_Box( float x, float y, float w, float h, float value ) {
	renderSystem->SetColor4( value, value, value, 1.0f );
	renderSystem->DrawStretchPic( x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, declManager->FindMaterial( "_white" ) );
}

/*
====================
HDRSetup_Draw

	Drawn like a HUD, so it takes the way of everything the player sees: r_gamma, r_brightness and, with HDR,
	white at r_vkHDRPaperWhite.  The square of the peak step is added by the present shader.
====================
*/
void HDRSetup_Draw( void ) {
	if ( ( D3::ImGuiHooks::GetOpenWindowsMask() & D3::ImGuiHooks::D3_ImGuiWin_HDRSetup ) == 0 ) {
		return;
	}
	HDRSetup_Box( 0.0f, 0.0f, SCREEN_WIDTH, SCREEN_HEIGHT, 0.0f );
	switch ( hdrStep ) {
		case HDR_STEP_WHITE:
			HDRSetup_Box( 110.0f, 90.0f, 110.0f, 190.0f, 0.25f );
			HDRSetup_Box( 230.0f, 90.0f, 180.0f, 190.0f, 1.0f );
			HDRSetup_Box( 420.0f, 90.0f, 110.0f, 190.0f, 0.5f );
			break;
		case HDR_STEP_DARK:
			for ( int i = 0; i < 4; i++ ) {
				HDRSetup_Box( 120.0f + 105.0f * i, 110.0f, 85.0f, 150.0f, hdrDarkBoxes[i] );
			}
			break;
		default:
			break;
	}
	renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );
}

/*
====================
HDRSetup_f
====================
*/
static void HDRSetup_f( const idCmdArgs &args ) {
	if ( ( D3::ImGuiHooks::GetOpenWindowsMask() & D3::ImGuiHooks::D3_ImGuiWin_HDRSetup ) != 0 ) {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_HDRSetup );
		return;
	}
	// the settings menu would lie over the test pictures
	D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
	D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_HDRSetup );

	// "hdrSetup darkness" goes straight to a step, by the first word of its title
	for ( int step = 0; args.Argc() > 1 && step < HDR_NUM_STEPS; step++ ) {
		if ( idStr::Icmpn( args.Argv( 1 ), hdrSteps[step].title, strlen( args.Argv( 1 ) ) ) == 0 && HDRSetup_Offered( step ) ) {
			hdrStep = step;
			break;
		}
	}
}

#else

/*
====================
HDRSetup_f
====================
*/
static void HDRSetup_f( const idCmdArgs &args ) {
	common->Warning( "Dear ImGui is disabled in this build, so the picture setup is not available" );
}

#endif

/*
====================
HDRSetup_Init
====================
*/
void HDRSetup_Init( void ) {
	cmdSystem->AddCommand( "hdrSetup", HDRSetup_f, CMD_FL_SYSTEM, "opens or closes the setup of HDR, white and darkness with its test pictures; optional: the step to start at (hdr, brightest, white, darkness)" );
}
