/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/
#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "sound/sound.h"

#include "gamesys/SysCvar.h"
#include "ai/AI.h"
#include "Player.h"
#include "Game_local.h"
#include "Gore.h"
#include "Tear.h"
#include "GoreSounds.h"

static idCVar g_goreSounds( "g_goreSounds", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"tearing flesh, breaking bones, dripping blood and dying breaths can be heard (needs the gore sound pack)" );
static idCVar g_goreSoundVolume( "g_goreSoundVolume", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"louder or quieter gore sounds, in decibels", -30.0f, 12.0f );
static idCVar g_gurgleOdds( "g_gurgleOdds", "0.05", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many of the monsters that die with their head on gurgle until they are gone, one a minute at most (0 = none, 1 = all)", 0.0f, 1.0f );
static idCVar g_goreSoundsDebug( "g_goreSoundsDebug", "0", CVAR_GAME | CVAR_BOOL, "print every gore sound" );

struct goreSoundKind_t {
	const char *	shader;
	int				pause;		// msec until the next one of this kind
	int				most;		// at the same time
	float			range;		// units from the player; further away nobody hears it, and it takes up no voice
};

// in the order of goreSound_t
static const goreSoundKind_t kinds[GORE_NUM_SOUNDS] = {
	{ "d3r_gore_cut",			110,	3,	900.0f },
	{ "d3r_gore_tear",			90,		4,	1400.0f },
	{ "d3r_gore_bone",			120,	3,	1400.0f },
	{ "d3r_gore_burst",			150,	2,	2000.0f },
	{ "d3r_gore_guts",			300,	2,	900.0f },
	{ "d3r_gore_splat",			70,		4,	900.0f },
	{ "d3r_gore_drag",			420,	3,	900.0f },
	{ "d3r_gore_drip",			140,	3,	450.0f },
	{ "d3r_gore_drip_metal",	140,	3,	450.0f },
};

static const int	GURGLE_PAUSE	= 60000;	// between two of them: rare, or it is only a noise
static const int	GURGLE_WAIT		= 6000;		// no longer than this for the player to come near
static const float	GURGLE_RANGE	= 1400.0f;

idGoreSounds	goreSounds;

/*
====================
FindShader
====================
*/
static const idSoundShader *FindShader( const char *name ) {
	return static_cast<const idSoundShader *>( declManager->FindType( DECL_SOUND, name, false ) );
}

/*
====================
Hears
====================
*/
static bool Hears( const idVec3 &origin, float range ) {
	const idPlayer *player = gameLocal.GetLocalPlayer();
	return player && ( player->GetPhysics()->GetOrigin() - origin ).LengthSqr() < Square( range );
}

/*
====================
Louder

	Overrides of 0 mean "as the shader says", so only the volume changes.
====================
*/
static bool Louder( const idSoundShader *shader, soundShaderParms_t &parms ) {
	memset( &parms, 0, sizeof( parms ) );
	if ( g_goreSoundVolume.GetFloat() == 0.0f ) {
		return false;
	}
	parms.volume = shader->GetParms()->volume + g_goreSoundVolume.GetFloat();
	if ( parms.volume == 0.0f ) {
		parms.volume = 0.01f;
	}
	return true;
}

/*
====================
idGoreSounds::idGoreSounds
====================
*/
idGoreSounds::idGoreSounds( void ) {
	rnd.SetSeed( 0x50e5eed );
	nextGurgle = 0;
	memset( nextTime, 0, sizeof( nextTime ) );
}

/*
====================
idGoreSounds::Clear
====================
*/
void idGoreSounds::Clear( void ) {
	memset( nextTime, 0, sizeof( nextTime ) );
	for ( int i = 0; i < GORE_NUM_SOUNDS; i++ ) {
		playing[i].Clear();
	}
	gurgles.Clear();
	nextGurgle = 0;
}

/*
====================
idGoreSounds::Enabled
====================
*/
bool idGoreSounds::Enabled( void ) {
	return g_goreSounds.GetBool() && !gameLocal.isMultiplayer && idGoreManager::Enabled();
}

/*
====================
idGoreSounds::Play

	Every sound gets an emitter of its own, which the sound world takes back once it is over. It doesn't belong to the
	entity, because that is often gone, or in two, a moment later.
====================
*/
bool idGoreSounds::Play( goreSound_t kind, const idVec3 &origin ) {
	const goreSoundKind_t &k = kinds[kind];
	const idSoundShader *shader = Enabled() ? FindShader( k.shader ) : NULL;
	if ( !shader ) {
		return false;
	}
	if ( !gameLocal.isNewFrame || gameLocal.time < nextTime[kind] || !Hears( origin, k.range ) ) {
		return true;
	}
	idList<int> &ends = playing[kind];
	for ( int i = ends.Num() - 1; i >= 0; i-- ) {
		if ( ends[i] <= gameLocal.time ) {
			ends.RemoveIndex( i );
		}
	}
	if ( ends.Num() >= k.most ) {
		return true;
	}
	idSoundEmitter *emitter = gameSoundWorld->AllocSoundEmitter();
	if ( !emitter ) {
		return true;
	}
	soundShaderParms_t parms;
	Louder( shader, parms );
	emitter->UpdateEmitter( origin, 0, &parms );
	const int length = emitter->StartSound( shader, SCHANNEL_ANY, rnd.RandomFloat() );
	emitter->Free( false );
	ends.Append( gameLocal.time + length );
	nextTime[kind] = gameLocal.time + k.pause + rnd.RandomInt( k.pause );
	if ( g_goreSoundsDebug.GetBool() ) {
		gameLocal.Printf( "gore sound: %d %s, %d ms, at %s\n", gameLocal.time, k.shader, length, origin.ToString( 0 ) );
	}
	return true;
}

/*
====================
idGoreSounds::Drip
====================
*/
void idGoreSounds::Drip( const idVec3 &origin, const idVec3 &normal ) {
	// asked for every stain: the trace only when it is going to be heard
	if ( gameLocal.time < nextTime[GORE_DRIP] || !Enabled() || !Hears( origin, kinds[GORE_DRIP].range ) ) {
		return;
	}
	trace_t trace;
	gameLocal.clip.TracePoint( trace, origin + normal * 4.0f, origin - normal * 4.0f, CONTENTS_SOLID, NULL );
	const bool metal = trace.fraction < 1.0f && trace.c.material && trace.c.material->GetSurfaceType() == SURFTYPE_METAL;
	Play( metal ? GORE_DRIP_METAL : GORE_DRIP, origin );
	nextTime[GORE_DRIP] = Max( nextTime[GORE_DRIP], nextTime[GORE_DRIP_METAL] );
}

/*
====================
idGoreSounds::CanBreathe

	With its head on, and not blown to pieces.
====================
*/
bool idGoreSounds::CanBreathe( idEntity *body ) {
	if ( !body || body->IsHidden() || !body->IsType( idAI::Type ) ) {
		return false;
	}
	idAI *ai = static_cast<idAI *>( body );
	if ( ai->IsGibbed() ) {
		return false;
	}
	// the skull on the monsters that have one, else what they look at things with
	static const char *const heads[] = { "Head", "head", "headcontrol" };
	for ( int i = 0; i < (int)( sizeof( heads ) / sizeof( heads[0] ) ); i++ ) {
		const jointHandle_t head = ai->GetAnimator()->GetJointHandle( heads[i] );
		if ( head != INVALID_JOINT ) {
			return !tearManager.IsCutOff( ai, head );
		}
	}
	return true;
}

/*
====================
idGoreSounds::Dying

	Things that bleed red and have a throat. A def can name its own sound with "snd_gurgle", or "" for none.
====================
*/
void idGoreSounds::Dying( idAI *body, int deathSound ) {
	if ( gameLocal.time < nextGurgle || !Enabled() || idGoreManager::BloodOf( body ) != BLOOD_RED || !body->spawnArgs.GetBool( "bleed" ) ||
		rnd.RandomFloat() >= g_gurgleOdds.GetFloat() ) {
		return;
	}
	nextGurgle = gameLocal.time + GURGLE_PAUSE;
	gurgle_t &g = gurgles.Alloc();
	g.body = body;
	// it begins in the end of the cry
	g.startTime = gameLocal.time + idMath::ClampInt( 300, 4000, deathSound - 250 );
	g.endTime = 0;
}

/*
====================
idGoreSounds::Voice

	Returns the length, 0 if there is no such sound.
====================
*/
int idGoreSounds::Voice( idEntity *body, const char *shaderName, int channel ) {
	const idSoundShader *shader = Enabled() && shaderName[0] ? FindShader( shaderName ) : NULL;
	if ( !shader ) {
		return 0;
	}
	int length = 0;
	body->StartSoundShader( shader, channel, 0, false, &length );
	soundShaderParms_t parms;
	if ( Louder( shader, parms ) && body->GetSoundEmitter() ) {
		body->GetSoundEmitter()->ModifySound( channel, &parms );
	}
	if ( g_goreSoundsDebug.GetBool() ) {
		gameLocal.Printf( "gore sound: %d %s, %d ms, from '%s'\n", gameLocal.time, shaderName, length, body->name.c_str() );
	}
	return length;
}

/*
====================
idGoreSounds::Scream
====================
*/
bool idGoreSounds::Scream( idEntity *body ) {
	return Voice( body, "d3r_gore_scream", SND_CHANNEL_VOICE ) > 0;
}

/*
====================
idGoreSounds::Gasp
====================
*/
bool idGoreSounds::Gasp( idEntity *body ) {
	return Voice( body, "d3r_gore_gasp", SND_CHANNEL_VOICE ) > 0;
}

/*
====================
idGoreSounds::Think
====================
*/
void idGoreSounds::Think( void ) {
	if ( !gameLocal.isNewFrame ) {
		return;
	}
	for ( int i = gurgles.Num() - 1; i >= 0; i-- ) {
		const gurgle_t &g = gurgles[i];
		idEntity *body = g.body.GetEntity();
		const bool breathes = Enabled() && CanBreathe( body );
		if ( g.endTime ) {
			if ( breathes && gameLocal.time < g.endTime ) {
				continue;
			}
			if ( body && gameLocal.time < g.endTime ) {
				body->StopSound( SND_CHANNEL_VOICE2, false );	// the head came off
			}
			gurgles.RemoveIndex( i );
		} else if ( !breathes || gameLocal.time > g.startTime + GURGLE_WAIT ) {
			gurgles.RemoveIndex( i );
		}
	}
	for ( int i = 0; i < gurgles.Num(); i++ ) {
		gurgle_t &g = gurgles[i];
		idEntity *body = g.body.GetEntity();
		if ( g.endTime || gameLocal.time < g.startTime || !Hears( body->GetPhysics()->GetOrigin(), GURGLE_RANGE ) ) {
			continue;
		}
		const bool human = idStr::Icmpn( body->GetEntityDefName(), "monster_zombie", 14 ) == 0;
		const char *name = body->spawnArgs.GetString( "snd_gurgle", human ? "d3r_gore_gurgle" : "d3r_gore_gurgle_deep" );
		const int length = Voice( body, name, SND_CHANNEL_VOICE2 );
		g.endTime = gameLocal.time + Max( length, 1 );
	}
}
