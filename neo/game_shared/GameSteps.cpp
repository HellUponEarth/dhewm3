/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	How many steps the game logic does a second

	Doom 3 was written for 60. At 120 the player's input, movement, collisions
	and physics react twice as often. Nothing may get faster or stronger by it:

	- What goes by time needs nothing: gameLocal.time, PostEventMS, MS2SEC( gameLocal.msec ).
	- "value *= 0.9f" in every step:	value *= gameLocal.StepFactor( 0.9f )
	- "value += 3" in every step:		times gameLocal.ticScale
	- "every 4th frame":				gameLocal.framenum60 instead of framenum
	- what must go on 60 times a second, because it counts its calls or costs a lot:
										if ( gameLocal.newTic60 ), and Tic60Seconds() for its length

	The scripts are of the last kind, because they count their frames: weapons (the
	chaingun fires in every 6th), monsters and levels, those of mods as well. In a level
	script, a function that asks for sys.getFrameTime() or sys.getTicsPerSecond() goes on
	in every step, see idThread::Event_Execute. The player's script always does.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/Game.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"

extern const gameRateService_t *gameRate;	// NULL with an engine that doesn't have it

// not as its list of values: a number with one, set by the config before the game library is loaded, becomes the place in the list
static const char *gameHzValues[] = { "60", "120", NULL };
static idCVar g_gameHz( "g_gameHz", "120", CVAR_GAME | CVAR_INTEGER | CVAR_ARCHIVE,
	"steps of the game logic a second, from the next level start or load on: 120, or 60 = the original rate, about half the processor time. "
	"Everything takes the same time with both. Multiplayer always runs at 60", USERCMD_HZ, 120, idCmdSystem::ArgCompletion_String<gameHzValues> );

/*
====================
idGameLocal::SetGameHz

	Before a level is loaded. Savegames hold times and the number of the step, both go on from there at the new rate.
====================
*/
void idGameLocal::SetGameHz( bool fromSaveGame ) {
	int hz = g_gameHz.GetInteger();
	if ( !fromSaveGame ) {
		hz = serverInfo.GetInt( "gameHz", va( "%d", hz ) );		// a command demo plays at the rate it was recorded at
	}
	if ( ( ( isMultiplayer || isCoop ) && !fromSaveGame ) || gameRate == NULL || hz < 120 ) {
		hz = USERCMD_HZ;		// the network code and older engines know nothing else
	} else {
		hz = 120;
	}
	if ( gameRate != NULL ) {
		gameRate->SetGameHz( hz );
	}
	InitStepLength( hz );
	if ( hz != USERCMD_HZ ) {
		Printf( "%d game steps a second\n", hz );
	}
}

/*
====================
idGameLocal::InitStepLength
====================
*/
void idGameLocal::InitStepLength( int hz ) {
	gameHz = hz;
	ticScale = (float)USERCMD_HZ / hz;
	stepMsec = 1000.0f / hz;
	msecPrecise = stepMsec;
	msec = (int)stepMsec;
	UpdateTic60();
}

/*
====================
idGameLocal::UpdateTic60

	Wherever framenum changes. The steps with newTic60 fall on the very milliseconds the 60 Hz ones had.
====================
*/
void idGameLocal::UpdateTic60( void ) {
	const int stepsPerTic = gameHz / USERCMD_HZ;
	framenum60 = framenum / stepsPerTic;
	newTic60 = ( framenum % stepsPerTic ) == 0;
}

/*
====================
idGameLocal::StepFactor
====================
*/
float idGameLocal::StepFactor( float factor60 ) const {
	return ticScale == 1.0f ? factor60 : idMath::Pow( factor60, ticScale );
}

/*
====================
idGameLocal::Tic60Seconds
====================
*/
float idGameLocal::Tic60Seconds( void ) const {
	return ticScale == 1.0f ? MS2SEC( time - previousTime ) : MS2SEC( msecPrecise / ticScale );
}
