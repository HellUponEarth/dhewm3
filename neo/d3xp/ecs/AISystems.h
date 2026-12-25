/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#ifndef __GAME_AISYSTEMS_H__
#define __GAME_AISYSTEMS_H__

// Code Modification - Entity Component System: Whole file is new.

/*
===============================================================================

	Components and systems for monsters

	Turns (g_aiThinkRate). Looking for the enemy, the decisions of the AI script
	and finding a way are done 15 times a second per monster instead of in every
	tic, a quarter of the monsters per tic. Moving, turning, animation, attacks in
	progress, damage and physics still run in every tic. A monster gets every tic
	while it is close to its enemy, attacking or just hurt, and gets its turn at
	once when it is hurt, pushed, triggered, reaches its goal or hears something.

	Steering (g_aiBatchSteering). Finding a way around other monsters is by far
	the most costly part of a crowd. A monster writes down where it wants to go,
	and before the next tic the ways of all monsters are worked out together, on
	several cores.

===============================================================================
*/

class idAI;

// aiTurn_t::reason, why a monster got its turn
typedef enum {
	AITURN_SCHEDULED,
	AITURN_CLOSE,			// near its enemy
	AITURN_ACTION,			// attacking or another action its script waits for
	AITURN_EVENT,			// hurt, pushed, triggered, arrived, new state, heard something
	AITURN_ALWAYS,			// bosses, cutscenes, g_aiThinkRate 0
	NUM_AITURN_REASONS
} aiTurnReason_t;

typedef struct aiTurn_s {
	int						lastFrame;			// gameLocal.framenum of its last turn
	int						everyFrameUntil;	// gameLocal.time
	bool					always;				// never waits: bosses
	bool					hadMoveDone;		// AI_MOVE_DONE at the last tic
	idEntityPtr<idActor>	heard;				// who made a noise since its last turn
} aiTurn_t;

typedef struct aiSteer_s {
	// written by the monster
	bool					wanted;				// work out a way to wantedGoal before the next tic
	int						wantedCommand;
	idVec3					wantedGoal;
	bool					hasGoal;			// goal is still what the monster wants, until its next turn
	int						goalCommand;		// moveCommand_t it belongs to
	idVec3					goal;
	// written by the steering system
	bool					hasPath;
	bool					failed;				// GetPointOutsideObstacles found no valid point, for the warning
	bool					found;				// what FindPathAroundObstacles returned
	int						pathCommand;
	idVec3					pathGoal;
	idVec3					seekPos;
	idEntityPtr<idEntity>	firstObstacle;
	idEntityPtr<idEntity>	startPosObstacle;
	idEntityPtr<idEntity>	seekPosObstacle;
} aiSteer_t;

extern idEcsPool<aiTurn_t>	aiTurns;
extern idEcsPool<aiSteer_t>	aiSteers;

void						AISystems_Init( void );
void						AISystems_Clear( void );
void						AISystems_PrintInfo( int frames );

// tics from one turn of a monster to the next, 1 = no turns
int							AISystems_TurnPeriod( void );
float						AISystems_FullRateDistance( void );	// g_aiThinkFullDistance
void						AISystems_CountTurn( aiTurnReason_t reason );
bool						AISystems_BatchSteering( void );

// End of Code Modification - Entity Component System

#endif /* !__GAME_AISYSTEMS_H__ */
