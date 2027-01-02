/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"
#include "sound/sound.h"

#include "Entity.h"
#include "Player.h"
#include "Game_local.h"

#include "SteamLeaks.h"
#include "VisorDrops.h"

static idCVar g_steamLeaks( "g_steamLeaks", "6", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"how many broken pipes blow out steam at the same time (0 = none)", 0, 16 );

idSteamLeaks steamLeaks;

static const char *const	STEAM_MODEL = "mc2_smallpipesteam_colorable.prt";	// takes its colour from the entity, so it can fade
static const char *const	STEAM_SOUND = "steam_01";

const int	LEAK_MSEC = 14000;			// at strength 1
const int	LAST_STEAM_MSEC = 1500;		// that long the last particle still flies
const float	SAME_HOLE = 6.0f;

/*
====================
idSteamLeaks::Precache
====================
*/
void idSteamLeaks::Precache( void ) {
	if ( g_steamLeaks.GetInteger() > 0 ) {
		renderModelManager->CheckModel( STEAM_MODEL );
		declManager->FindSound( STEAM_SOUND, false );
	}
}

/*
====================
idSteamLeaks::Free
====================
*/
void idSteamLeaks::Free( leak_t &leak ) {
	if ( leak.modelDef != -1 && gameRenderWorld ) {
		gameRenderWorld->FreeEntityDef( leak.modelDef );
	}
	if ( leak.emitter ) {
		leak.emitter->Free( true );
	}
	leak.modelDef = -1;
	leak.emitter = NULL;
}

/*
====================
idSteamLeaks::Clear
====================
*/
void idSteamLeaks::Clear( void ) {
	for ( int i = 0; i < leaks.Num(); i++ ) {
		Free( leaks[i] );
	}
	leaks.Clear();
}

/*
====================
idSteamLeaks::Add
====================
*/
void idSteamLeaks::Add( const idVec3 &origin, const idVec3 &dir, float strength, idEntity *pipe ) {
	const int most = g_steamLeaks.GetInteger();
	if ( most <= 0 || strength <= 0.0f || renderModelManager->CheckModel( STEAM_MODEL ) == NULL ) {
		return;
	}
	leak_t leak;
	leak.pipe = pipe;
	leak.bound = pipe != NULL;
	leak.origin = origin;
	leak.dir = dir;
	if ( pipe ) {
		const idMat3 toPipe = pipe->GetPhysics()->GetAxis().Transpose();
		leak.origin = ( origin - pipe->GetPhysics()->GetOrigin() ) * toPipe;
		leak.dir = dir * toPipe;
	}
	leak.dir.Normalize();
	leak.strength = idMath::ClampFloat( 0.25f, 2.0f, strength );
	leak.startTime = gameLocal.time;
	leak.stopTime = gameLocal.time + (int)( LEAK_MSEC * leak.strength );
	leak.modelDef = -1;
	leak.emitter = NULL;

	// a second shot into the same hole only lets it blow longer
	for ( int i = 0; i < leaks.Num(); i++ ) {
		if ( leaks[i].pipe.GetEntity() == pipe && gameLocal.time < leaks[i].stopTime && ( leaks[i].origin - leak.origin ).LengthSqr() < Square( SAME_HOLE ) ) {
			leaks[i].stopTime = Max( leaks[i].stopTime, leak.stopTime );
			return;
		}
	}

	int blowing = 0;
	for ( int i = leaks.Num() - 1; i >= 0; i-- ) {		// newest first
		if ( gameLocal.time < leaks[i].stopTime && ++blowing >= most ) {
			leaks[i].stopTime = gameLocal.time;
		}
	}
	if ( Show( leak ) ) {
		leaks.Append( leak );
	} else {
		Free( leak );
	}
}

/*
====================
idSteamLeaks::Show
====================
*/
bool idSteamLeaks::Show( leak_t &leak ) {
	idEntity *pipe = leak.pipe.GetEntity();
	if ( leak.bound && ( pipe == NULL || pipe->IsHidden() ) ) {
		return false;
	}
	renderEntity_t steam;
	memset( &steam, 0, sizeof( steam ) );
	steam.origin = leak.origin;
	idVec3 dir = leak.dir;
	if ( pipe ) {
		steam.origin = pipe->GetPhysics()->GetOrigin() + leak.origin * pipe->GetPhysics()->GetAxis();
		dir = leak.dir * pipe->GetPhysics()->GetAxis();
	}
	// particles fly along z
	steam.axis[2] = dir;
	dir.NormalVectors( steam.axis[0], steam.axis[1] );
	steam.hModel = renderModelManager->FindModel( STEAM_MODEL );
	steam.noShadow = true;
	steam.bounds = steam.hModel->Bounds( &steam );

	const float left = idMath::ClampFloat( 0.0f, 1.0f, (float)( leak.stopTime - gameLocal.time ) / Max( leak.stopTime - leak.startTime, 1 ) );
	const float pressure = idMath::Sqrt( left );
	const float color = 0.25f + 0.55f * pressure * Min( leak.strength, 1.0f );
	steam.shaderParms[SHADERPARM_RED] = color;
	steam.shaderParms[SHADERPARM_GREEN] = color;
	steam.shaderParms[SHADERPARM_BLUE] = color;
	steam.shaderParms[SHADERPARM_ALPHA] = 1.0f;
	steam.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( leak.startTime );
	steam.shaderParms[SHADERPARM_DIVERSITY] = ( leak.startTime % 1000 ) * 0.001f;
	steam.shaderParms[SHADERPARM_PARTICLE_STOPTIME] = MS2SEC( leak.stopTime );
	if ( leak.modelDef == -1 ) {
		leak.modelDef = gameRenderWorld->AddEntityDef( &steam );
	} else {
		gameRenderWorld->UpdateEntityDef( leak.modelDef, &steam );
	}

	const idSoundShader *hiss = declManager->FindSound( STEAM_SOUND, false );
	if ( hiss == NULL || gameSoundWorld == NULL || gameLocal.time >= leak.stopTime ) {
		if ( leak.emitter ) {
			leak.emitter->Free( true );
			leak.emitter = NULL;
		}
		return true;
	}
	soundShaderParms_t parms;		// 0 = as the shader says
	memset( &parms, 0, sizeof( parms ) );
	parms.volume = hiss->GetParms()->volume - 0.01f - 14.0f * ( 1.0f - pressure );	// decibels
	const bool starts = leak.emitter == NULL;
	if ( starts ) {
		leak.emitter = gameSoundWorld->AllocSoundEmitter();
	}
	if ( leak.emitter ) {
		leak.emitter->UpdateEmitter( steam.origin, 0, &parms );
		if ( starts ) {
			leak.emitter->StartSound( hiss, SCHANNEL_ANY, ( leak.startTime % 1000 ) * 0.001f );
		}
	}
	return true;
}

/*
====================
idSteamLeaks::Think
====================
*/
void idSteamLeaks::Think( void ) {
	for ( int i = leaks.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time > leaks[i].stopTime + LAST_STEAM_MSEC || !Show( leaks[i] ) ) {
			Free( leaks[i] );
			leaks.RemoveIndex( i );
			continue;
		}
		// a player who stands in the jet gets it on the visor
		const leak_t &leak = leaks[i];
		if ( gameLocal.time < leak.stopTime ) {
			const idEntity *pipe = leak.pipe.GetEntity();
			const idVec3 origin = pipe ? pipe->GetPhysics()->GetOrigin() + leak.origin * pipe->GetPhysics()->GetAxis() : leak.origin;
			const idVec3 dir = pipe ? leak.dir * pipe->GetPhysics()->GetAxis() : leak.dir;
			const idPlayer *player = gameLocal.GetLocalPlayer();
			const float along = player ? idMath::ClampFloat( 0.0f, 96.0f, ( player->firstPersonViewOrigin - origin ) * dir ) : 0.0f;
			visorDrops.Water( origin + dir * along, 1.5f * leak.strength * MS2SEC( gameLocal.msec ) );
		}
	}
}

/*
====================
idSteamLeaks::Save
====================
*/
void idSteamLeaks::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( leaks.Num() );
	for ( int i = 0; i < leaks.Num(); i++ ) {
		const leak_t &leak = leaks[i];
		leak.pipe.Save( savefile );
		savefile->WriteBool( leak.bound );
		savefile->WriteVec3( leak.origin );
		savefile->WriteVec3( leak.dir );
		savefile->WriteFloat( leak.strength );
		savefile->WriteInt( leak.startTime );
		savefile->WriteInt( leak.stopTime );
	}
}

/*
====================
idSteamLeaks::Restore

	The picture and the sound start with the next Think().
====================
*/
void idSteamLeaks::Restore( idRestoreGame *savefile ) {
	int num;

	Clear();
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		leak_t leak;
		leak.pipe.Restore( savefile );
		savefile->ReadBool( leak.bound );
		savefile->ReadVec3( leak.origin );
		savefile->ReadVec3( leak.dir );
		savefile->ReadFloat( leak.strength );
		savefile->ReadInt( leak.startTime );
		savefile->ReadInt( leak.stopTime );
		leak.modelDef = -1;
		leak.emitter = NULL;
		leaks.Append( leak );
	}
}
