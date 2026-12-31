/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "framework/DeclParticle.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Actor.h"
#include "Player.h"
#include "Misc.h"
#include "SmokeParticles.h"
#include "Game_local.h"

#include "Breath.h"

static idCVar g_breath( "g_breath", "8", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"in cold rooms the breath of the player and of this many others near them shows (0 = nobody's, 1 = only the player's)", 0, 24 );
static idCVar g_breathDistance( "g_breathDistance", "700", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far from the player somebody's breath still shows", 0.0f, 4000.0f );

idBreath breath;

static const char *const	BREATH_PARTICLE = "d3r_breath";
// id's smoke picture. The word "smoke" in its name is what makes the live gas take the cloud over.
static const char *const	BREATH_MATERIAL = "textures/particles/smokepuff";

const float	BREATH_BELOW = 7.0f;		// degrees Celsius: ROOM_TEMP_BREATH of the engine
const int	BREATH_OUT_MSEC = 1100;		// the cloud's particles all leave the mouth in this time
const int	BREATH_REST_MSEC = 4000;	// from one breath to the next: at rest, as R_RoomTemperature_Visor()
const int	BREATH_SPENT_MSEC = 1900;	// ... and out of breath
const int	BREATH_SEARCH_MSEC = 500;
const float	BREATH_RUNNING = 170.0f;	// units per second from which the player gets out of breath

/*
====================
MakeCloud

	Made here, since no file of the game holds it: five small puffs that leave the mouth one after the other, slow down,
	grow and are gone in a second and a half. Dim: the lamps of the room light it.
====================
*/
static const idDeclParticle *MakeCloud( void ) {
	const idDecl *have = declManager->FindType( DECL_PARTICLE, BREATH_PARTICLE, false );
	if ( have != NULL ) {
		return static_cast<const idDeclParticle *>( have );
	}
	if ( declManager->FindMaterial( BREATH_MATERIAL, false ) == NULL ) {
		return NULL;		// another game's files
	}
	const idStr text = va( "particle %s\n{\n\t{\n\t\tcount 5\n\t\tmaterial %s\n\t\ttime 1.5\n\t\tcycles 1\n\t\tbunching %f\n"
		"\t\tdistribution sphere 0.6 0.6 0.6\n\t\tdirection cone 14\n\t\torientation view\n\t\tspeed 17 to 3\n\t\tsize 1.5 to 7\n\t\taspect 1\n"
		"\t\trotation 0 to 30\n\t\tfadeIn 0.25\n\t\tfadeOut 0.6\n\t\tcolor 0.22 0.23 0.25 1\n\t\tfadeColor 0 0 0 0\n\t\toffset 0 0 0\n\t\tgravity world -3\n\t}\n}\n",
		BREATH_PARTICLE, BREATH_MATERIAL, BREATH_OUT_MSEC / 1500.0f );
	idDecl *decl = declManager->CreateNewDecl( DECL_PARTICLE, BREATH_PARTICLE, "particles/_breath.prt" );
	decl->SetText( text );
	decl->Invalidate();
	return static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, BREATH_PARTICLE, false ) );
}

/*
====================
idBreath::idBreath
====================
*/
idBreath::idBreath( void ) {
	nextSearch = 0;
	effort = 0.0f;
	random.SetSeed( 0xb2ea );
}

/*
====================
idBreath::Precache
====================
*/
void idBreath::Precache( void ) {
	if ( g_breath.GetInteger() > 0 ) {
		MakeCloud();
	}
}

/*
====================
idBreath::Clear
====================
*/
void idBreath::Clear( void ) {
	breathers.Clear();
	nextSearch = 0;
	effort = 0.0f;
}

/*
====================
idBreath::NameRooms
====================
*/
void idBreath::NameRooms( idLocationEntity *const *locations, int numAreas ) {
	if ( locations == NULL || gameRenderWorld == NULL ) {
		return;
	}
	for ( int i = 0; i < numAreas; i++ ) {
		if ( locations[i] != NULL ) {
			gameRenderWorld->SetAreaTemperature( i, locations[i]->spawnArgs.GetFloat( "temperature", va( "%f", ROOM_TEMPERATURE_BY_NAME ) ), locations[i]->GetLocation() );
		}
	}
}

/*
====================
idBreath::Breathes

	Everybody but machines, what burns and what is too small for a cloud. "breath" in an entity's def overrules the guess.
====================
*/
bool idBreath::Breathes( const idActor *actor ) {
	static const char *const never[] = { "sentry", "turret", "bot_", "lostsoul", "lost_soul", "forgotten", "tick", "trite", "skull", NULL };
	bool guess = true;
	const idStr name = actor->spawnArgs.GetString( "classname" );
	for ( int i = 0; never[i] != NULL; i++ ) {
		if ( name.Find( never[i], false ) >= 0 ) {
			guess = false;
			break;
		}
	}
	return actor->spawnArgs.GetBool( "breath", guess ? "1" : "0" );
}

/*
====================
idBreath::Mouth

	The cloud flies along z of the axis. An actor's eyes are known, its mouth is a hand below and in front of them.
====================
*/
void idBreath::Mouth( const idActor *actor, idVec3 &origin, idMat3 &axis ) {
	idVec3 forward = actor->viewAxis[0];
	origin = actor->GetEyePosition();
	if ( actor->IsType( idPlayer::Type ) ) {
		const idPlayer *player = static_cast<const idPlayer *>( actor );
		if ( player == gameLocal.GetLocalPlayer() && !pm_thirdPerson.GetBool() ) {
			// below the middle of the view, where it does not hide what the player aims at
			forward = player->firstPersonViewAxis[0];
			origin = player->firstPersonViewOrigin - 4.0f * player->firstPersonViewAxis[2];
		}
	}
	origin += 5.0f * forward - idVec3( 0.0f, 0.0f, 3.0f );
	forward.z -= 0.25f;		// out and a little down
	forward.Normalize();
	axis[2] = forward;
	forward.NormalVectors( axis[0], axis[1] );
}

/*
====================
idBreath::Search

	Who of the living is near enough, the nearest first. Those known already keep their rhythm.
====================
*/
void idBreath::Search( const idVec3 &ear ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	const float reach = Square( g_breathDistance.GetFloat() );
	idList<breather_t> found;

	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idActor::Type ) || ent->IsHidden() || ent->health <= 0 ) {
			continue;
		}
		idActor *actor = static_cast<idActor *>( ent );
		if ( actor != player && ( ( actor->GetPhysics()->GetOrigin() - ear ).LengthSqr() > reach || !Breathes( actor ) ) ) {
			continue;
		}
		breather_t b;
		b.actor = actor;
		b.exhale = 0;
		int known;
		for ( known = 0; known < breathers.Num(); known++ ) {
			if ( breathers[known].actor.GetEntity() == actor ) {
				b = breathers[known];
				break;
			}
		}
		if ( known == breathers.Num() ) {
			// not all at the same moment
			b.period = BREATH_REST_MSEC - 900 + random.RandomInt( 1800 );
			b.next = gameLocal.time + random.RandomInt( b.period );
			b.diversity = random.RandomFloat();
		}
		// the player first, then by distance
		int at = found.Num();
		if ( actor == player ) {
			at = 0;
		} else {
			const float distance = ( actor->GetPhysics()->GetOrigin() - ear ).LengthSqr();
			while ( at > 0 && found[at - 1].actor.GetEntity() != player
					&& ( found[at - 1].actor.GetEntity()->GetPhysics()->GetOrigin() - ear ).LengthSqr() > distance ) {
				at--;
			}
		}
		found.Insert( b, at );
	}
	found.SetNum( Min( found.Num(), g_breath.GetInteger() ), false );
	breathers = found;
}

/*
====================
idBreath::Think

	The temperature is asked once per breath, at the mouth: somebody who walks out of the freezer breathes one more cloud.
====================
*/
void idBreath::Think( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( g_breath.GetInteger() <= 0 || player == NULL || gameRenderWorld == NULL || gameLocal.smokeParticles == NULL || gameLocal.inCinematic ) {
		breathers.Clear();
		return;
	}
	const idDeclParticle *cloud = MakeCloud();
	if ( cloud == NULL ) {
		return;
	}
	// a loaded game or a new level: the times are of another clock
	if ( nextSearch > gameLocal.time + BREATH_SEARCH_MSEC ) {
		Clear();
	}
	if ( gameLocal.time >= nextSearch ) {
		nextSearch = gameLocal.time + BREATH_SEARCH_MSEC;
		Search( player->GetEyePosition() );
	}
	// out of breath after a few seconds of running, calm again after some more
	const bool running = player->GetPhysics()->GetLinearVelocity().LengthSqr() > Square( BREATH_RUNNING );
	effort = idMath::ClampFloat( 0.0f, 1.0f, effort + MS2SEC( gameLocal.msec ) * ( running ? 0.25f : -0.12f ) );

	for ( int i = 0; i < breathers.Num(); i++ ) {
		breather_t &b = breathers[i];
		idActor *actor = b.actor.GetEntity();
		if ( actor == NULL || actor->IsHidden() || actor->health <= 0 ) {
			b.exhale = 0;
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		if ( gameLocal.time >= b.next ) {
			Mouth( actor, origin, axis );
			const int period = actor == player ? BREATH_REST_MSEC + (int)( ( BREATH_SPENT_MSEC - BREATH_REST_MSEC ) * effort ) : b.period;
			b.next = gameLocal.time + period;
			b.exhale = gameRenderWorld->Temperature( origin ) < BREATH_BELOW ? gameLocal.time : 0;
			b.diversity = random.RandomFloat();
		}
		if ( b.exhale == 0 ) {
			continue;
		}
		Mouth( actor, origin, axis );
#ifdef _D3XP
		const bool more = gameLocal.smokeParticles->EmitSmoke( cloud, b.exhale, b.diversity, origin, axis, 0 /* the game's own clock */ );
#else
		const bool more = gameLocal.smokeParticles->EmitSmoke( cloud, b.exhale, b.diversity, origin, axis );
#endif
		if ( gameLocal.time > b.exhale + BREATH_OUT_MSEC || !more ) {
			b.exhale = 0;
		}
	}
}
