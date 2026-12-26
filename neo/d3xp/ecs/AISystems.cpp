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

// Code Modification - Entity Component System: Whole file is new. See ecs/AISystems.h.

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "ai/AI.h"
#include "ecs/Ecs.h"
#include "ecs/AISystems.h"

static idCVar g_aiThinkRate( "g_aiThinkRate", "15", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE,
	"how many times a second a monster looks around and decides what to do; movement and attacks always run at full rate. "
	"0 or 60 = in every tic, the original behaviour", 0, 60 );
static idCVar g_aiThinkFullDistance( "g_aiThinkFullDistance", "192", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE,
	"with g_aiThinkRate: monsters this close to their enemy decide in every tic", 0, 4096 );
static idCVar g_aiBatchSteering( "g_aiBatchSteering", "1", CVAR_GAME | CVAR_INTEGER | CVAR_ARCHIVE,
	"works out how monsters get around each other in one batch on several processor cores, from the positions at the start of a tic. "
	"0 = one after the other, the original behaviour; 2 = also checks that both ways give the same result", 0, 2 );

idEcsPool<aiTurn_t>		aiTurns( "ai turn" );
idEcsPool<aiSteer_t>	aiSteers( "ai steer" );

static int				turnCounts[ NUM_AITURN_REASONS ];
static int				numSteered;
static int				numSteerDifferences;

int AISystems_TurnPeriod( void ) {
	const float rate = g_aiThinkRate.GetFloat();
	if ( rate <= 0.0f || gameLocal.isMultiplayer ) {
		return 1;
	}
	return Max( 1, idMath::FtoiFast( USERCMD_HZ / rate + 0.5f ) );
}

float AISystems_FullRateDistance( void ) {
	return g_aiThinkFullDistance.GetFloat();
}

void AISystems_CountTurn( aiTurnReason_t reason ) {
	turnCounts[ reason ]++;
}

bool AISystems_BatchSteering( void ) {
	// the debug lines of the original function can't be drawn from another thread
	return g_aiBatchSteering.GetInteger() != 0 && !gameLocal.isMultiplayer && !ai_showObstacleAvoidance.GetBool();
}

/*
=================
AI_HearingSystem

A noise only counts for one tic, a monster that isn't due in it has to be told later.
=================
*/
static void AI_HearingSystem( void ) {
	idActor *noise = gameLocal.GetAlertEntity();
	if ( noise == NULL || AISystems_TurnPeriod() == 1 ) {
		return;
	}
	for ( int i = 0; i < aiTurns.Num(); i++ ) {
		aiTurns[ i ].heard = noise;
	}
}

/*
=================
AI_SteeringSystem
=================
*/
typedef struct {
	idList<const idAI *>	monsters;
	idList<aiSteer_t *>		steers;
} steerBatch_t;

static steerBatch_t		steerBatch;

static void AI_SteeringJob( void *data, int begin, int end ) {
	const steerBatch_t &batch = *static_cast<const steerBatch_t *>( data );
	for ( int i = begin; i < end; i++ ) {
		batch.monsters[ i ]->WorkOutSteering( *batch.steers[ i ] );
	}
}

static void AI_SteeringSystem( void ) {
	if ( !AISystems_BatchSteering() ) {
		return;
	}
	steerBatch.monsters.SetNum( 0, false );
	steerBatch.steers.SetNum( 0, false );
	for ( int i = 0; i < aiSteers.Num(); i++ ) {
		aiSteer_t &steer = aiSteers[ i ];
		if ( !steer.wanted ) {
			continue;
		}
		steer.wanted = false;
		const idEntity *ent = gameLocal.entities[ aiSteers.EntityNum( i ) ];
		if ( ent == NULL || !ent->IsType( idAI::Type ) ) {
			continue;
		}
		steerBatch.monsters.Append( static_cast<const idAI *>( ent ) );
		steerBatch.steers.Append( &steer );
	}

	const int num = steerBatch.monsters.Num();
	ecs.ForEach( "ai steering", AI_SteeringJob, &steerBatch, num, 2 );
	numSteered += num;

	for ( int i = 0; i < num; i++ ) {
		if ( steerBatch.steers[ i ]->failed ) {
			gameLocal.Warning( "GetPointOutsideObstacles: no valid point found" );
		}
	}

	if ( g_aiBatchSteering.GetInteger() == 2 ) {
		for ( int i = 0; i < num; i++ ) {
			if ( !steerBatch.monsters[ i ]->CheckSteering( *steerBatch.steers[ i ] ) ) {
				numSteerDifferences++;
			}
		}
	}
}

void AISystems_Init( void ) {
	ecs.AddSystem( "ai hearing", AI_HearingSystem );
	ecs.AddSystem( "ai steering", AI_SteeringSystem );
}

void AISystems_Clear( void ) {
	memset( turnCounts, 0, sizeof( turnCounts ) );
	numSteered = numSteerDifferences = 0;
	steerBatch.monsters.Clear();
	steerBatch.steers.Clear();
}

void AISystems_PrintInfo( int frames ) {
	static const char *reasons[ NUM_AITURN_REASONS ] = { "it was their turn", "close to the enemy", "attack or other action", "hurt, triggered, arrived, heard", "always" };
	int total = 0;
	for ( int i = 0; i < NUM_AITURN_REASONS; i++ ) {
		total += turnCounts[ i ];
	}
	gameLocal.Printf( "monsters deciding per tic: %.1f, one turn in %d tics\n", (float)total / frames, AISystems_TurnPeriod() );
	for ( int i = 0; i < NUM_AITURN_REASONS; i++ ) {
		gameLocal.Printf( "  %6.1f  %s\n", (float)turnCounts[ i ] / frames, reasons[ i ] );
	}
	gameLocal.Printf( "ways around obstacles per tic: %.1f", (float)numSteered / frames );
	if ( g_aiBatchSteering.GetInteger() == 2 ) {
		gameLocal.Printf( ", %d of %d differ from the original function", numSteerDifferences, numSteered );
	}
	gameLocal.Printf( "\n" );
	memset( turnCounts, 0, sizeof( turnCounts ) );
	numSteered = numSteerDifferences = 0;
}
