// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

// See NetSmooth.h.

#include <algorithm>

#include "sys/platform.h"
#include "framework/async/NetworkSystem.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "NetSmooth.h"

static idCVar net_clientInterpolate( "net_clientInterpolate", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"draw the other players between known places, a little in the past. 0 = guess ahead and correct like the original game" );
static idCVar si_rewind( "si_rewind", "250", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_INTEGER,
	"bullets are tested against where the shooter saw the others, up to so many milliseconds ago. 0 = like the original game", 0, 500 );
static idCVar net_showSmoothing( "net_showSmoothing", "0", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "print where the other players are drawn" );

static const float	ERROR_KEEP			= 0.85f;	// of a wrong guess, per frame
static const float	ERROR_MAX			= 64.0f;	// more than that is shown at once
static const float	JUMP_DISTANCE		= 64.0f;	// a teleport or respawn is farther than this plus
static const float	JUMP_SPEED			= 2.0f;		// this many units per msec
static const int	DELAY_UP			= 2;		// msec per frame, slow enough that nobody sees the time bend
static const int	DELAY_DOWN			= 1;
static const int	DELAY_SNAP			= 100;
static const int	SEND_DIFFERENCE		= 8;		// msec
static const int	SEND_SOON			= 250;
static const int	SEND_AGAIN			= 2000;		// the server forgets it at a new map
static const float	REWIND_MIN_MOVE		= 0.5f;		// units, less isn't worth moving the body
static const float	REWIND_MIN_TURN		= 1.0f;		// degrees

idNetView			netView;

/*
================
NetSmooth_Show

the same on the server and on a client, to compare the two
================
*/
static void NetSmooth_Show( int delay, int age ) {
	if ( !net_showSmoothing.GetBool() ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( i != gameLocal.localClientNum && gameLocal.entities[i] && gameLocal.entities[i]->IsType( idPlayer::Type ) ) {
			gameLocal.Printf( "player %d time %d delay %d at %s known %d msec ago\n", i, gameLocal.time, delay, gameLocal.entities[i]->GetRenderEntity()->origin.ToString( 2 ), age );
		}
	}
}

/*
===============================================================================

	idNetTrack

===============================================================================
*/

/*
================
idNetTrack::idNetTrack
================
*/
idNetTrack::idNetTrack( void ) {
	Clear();
}

/*
================
idNetTrack::Clear
================
*/
void idNetTrack::Clear( void ) {
	numPlaces = 0;
	knownTime = 0;
	drawTime = -1;
	drawOrigin.Zero();
	drawAngles.Zero();
	originError.Zero();
	anglesError.Zero();
}

/*
================
idNetTrack::Resolve

Lifts are drawn where they are now, so who stands on one is drawn on it and not where the lift was.
================
*/
void idNetTrack::Resolve( const netPlace_t &place, idVec3 &origin ) const {
	origin = place.origin;
	if ( place.carrier != ENTITYNUM_NONE && gameLocal.entities[place.carrier] ) {
		origin += gameLocal.entities[place.carrier]->GetPhysics()->GetOrigin();
	}
}

/*
================
idNetTrack::Add
================
*/
void idNetTrack::Add( int time, bool known, const idVec3 &origin, const idAngles &angles, const idEntity *carrier ) {
	while ( numPlaces > 0 && places[numPlaces - 1].time >= time ) {
		numPlaces--;
	}
	if ( known ) {
		// guesses before a known place are worth nothing any more
		while ( numPlaces > 0 && !places[numPlaces - 1].known ) {
			numPlaces--;
		}
		knownTime = time;
	}
	if ( numPlaces == MAX_PLACES ) {
		memmove( &places[0], &places[1], ( MAX_PLACES - 1 ) * sizeof( places[0] ) );
		numPlaces--;
	}
	netPlace_t &place = places[numPlaces++];
	place.time = time;
	place.known = known;
	place.carrier = ENTITYNUM_NONE;
	place.origin = origin;
	place.angles = angles;
	if ( carrier && carrier->entityNumber != ENTITYNUM_WORLD ) {
		place.carrier = carrier->entityNumber;
		place.origin -= carrier->GetPhysics()->GetOrigin();
	}
}

/*
================
idNetTrack::Get
================
*/
bool idNetTrack::Get( int time, idVec3 &origin, idAngles &angles ) const {
	if ( numPlaces == 0 ) {
		return false;
	}
	int next = numPlaces - 1;
	while ( next > 0 && places[next - 1].time >= time ) {
		next--;
	}
	const netPlace_t &b = places[next];
	Resolve( b, origin );
	angles = b.angles;
	if ( next == 0 || b.time <= time ) {
		return true;
	}

	const netPlace_t &a = places[next - 1];
	idVec3 from;
	Resolve( a, from );
	const int span = b.time - a.time;
	if ( ( origin - from ).LengthSqr() > Square( JUMP_DISTANCE + JUMP_SPEED * span ) ) {
		// a teleport: there is nothing in between
		origin = from;
		angles = a.angles;
		return true;
	}
	const float frac = (float)( time - a.time ) / span;
	origin.Lerp( from, idVec3( origin ), frac );
	angles = a.angles + ( angles - a.angles ).Normalize180() * frac;
	angles.Normalize180();
	return true;
}

/*
================
idNetTrack::Draw
================
*/
bool idNetTrack::Draw( int time ) {
	idVec3 origin;
	idAngles angles;

	// what was drawn last may have been a guess. The difference to what is known now fades out
	originError.Zero();
	anglesError.Zero();
	if ( drawTime >= 0 && Get( drawTime, origin, angles ) ) {
		originError = drawOrigin - origin;
		anglesError = ( drawAngles - angles ).Normalize180();
		if ( originError.LengthSqr() > Square( ERROR_MAX ) || places[0].time > drawTime ) {
			originError.Zero();
			anglesError.Zero();
		}
		originError *= ERROR_KEEP;
		anglesError *= ERROR_KEEP;
	}

	if ( !Get( time, origin, angles ) ) {
		return false;
	}
	drawTime = time;
	drawOrigin = origin + originError;
	drawAngles = ( angles + anglesError ).Normalize180();
	return true;
}

/*
===============================================================================

	idNetView

===============================================================================
*/

/*
================
idNetView::idNetView
================
*/
idNetView::idNetView( void ) {
	Clear();
}

/*
================
idNetView::Clear
================
*/
void idNetView::Clear( void ) {
	numAges = 0;
	frameAge = -1;
	delay = 0;
	sentDelay = 0;
	sentTime = 0;
}

/*
================
idNetView::IsActive

Without the server's help everybody would have to aim ahead of what they see, so the original way is the better one there.
================
*/
bool idNetView::IsActive( void ) const {
	return gameLocal.isClient && net_clientInterpolate.GetBool() && gameLocal.serverInfo.GetInt( "si_rewind" ) > 0;
}

/*
================
idNetView::Observe
================
*/
void idNetView::Observe( int age ) {
	frameAge = Max( frameAge, age );
}

/*
================
idNetView::Think
================
*/
void idNetView::Think( void ) {
	const bool active = IsActive();
	const int age = Max( frameAge, 0 );

	if ( active && frameAge >= 0 ) {
		ages[numAges & ( MAX_AGES - 1 )] = frameAge;
		numAges++;

		// long enough for 9 of 10 frames. Waiting for the rare late packet would delay everything
		int sorted[MAX_AGES];
		const int num = Min( numAges, (int)MAX_AGES );
		memcpy( sorted, ages, num * sizeof( sorted[0] ) );
		std::nth_element( sorted, sorted + num * 9 / 10, sorted + num );
		const int limit = idMath::ClampInt( 0, 500, gameLocal.serverInfo.GetInt( "si_rewind" ) );
		const int want = idMath::ClampInt( 0, limit, sorted[num * 9 / 10] );

		if ( abs( want - delay ) > DELAY_SNAP || numAges < MAX_AGES / 4 ) {
			delay = want;
		} else {
			delay += idMath::ClampInt( -DELAY_DOWN, DELAY_UP, want - delay );
		}
	}
	frameAge = -1;

	const int say = active ? delay : 0;
	const int sinceSent = gameLocal.realClientTime - sentTime;
	if ( gameLocal.serverInfo.GetInt( "si_rewind" ) > 0 && ( say || sentDelay ) && ( sinceSent < 0 || sinceSent > SEND_AGAIN
		|| ( sinceSent > SEND_SOON && abs( say - sentDelay ) >= SEND_DIFFERENCE ) ) ) {
		idBitMsg	msg;
		byte		msgBuf[MAX_GAME_MESSAGE_SIZE];

		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.WriteByte( GAME_RELIABLE_MESSAGE_VIEWDELAY );
		msg.WriteShort( say );
		networkSystem->ClientSendReliableMessage( msg );
		sentDelay = say;
		sentTime = gameLocal.realClientTime;
	}

	NetSmooth_Show( delay, age );
}

/*
===============================================================================

	idNetRewind

===============================================================================
*/

// The physics stay where they are: only what bullets are tested against moves, so nobody gets pushed, stuck or
// triggers anything in the past.
typedef struct movedBody_s {
	int						entityNumber;
	int						spawnId;
	idVec3					oldOrigin;
	idMat3					oldAxis;
	idVec3					newOrigin;
} movedBody_t;

static movedBody_t			moved[MAX_CLIENTS * 2];		// body and head
static int					numMoved;

/*
================
Rewind_Place
================
*/
static void Rewind_Place( idEntity *ent, const idVec3 &origin, const idMat3 &axis ) {
	renderEntity_t *re = ent->GetRenderEntity();
	re->origin = origin;
	re->axis = axis;
	gameRenderWorld->UpdateEntityDef( ent->GetModelDefHandle(), re );
	if ( ent->IsType( idActor::Type ) ) {
		static_cast<idActor *>( ent )->LinkCombat();
	} else if ( ent->IsType( idAFAttachment::Type ) ) {
		static_cast<idAFAttachment *>( ent )->LinkCombat();
	}
}

/*
================
Rewind_Move

turns the body by turn around center and puts center at place
================
*/
static void Rewind_Move( idEntity *ent, const idVec3 &center, const idVec3 &place, const idMat3 &turn ) {
	if ( !ent || ent->IsHidden() || ent->GetModelDefHandle() == -1 || numMoved == sizeof( moved ) / sizeof( moved[0] ) ) {
		return;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	movedBody_t &m = moved[numMoved++];
	m.entityNumber = ent->entityNumber;
	m.spawnId = gameLocal.spawnIds[ent->entityNumber];
	m.oldOrigin = re->origin;
	m.oldAxis = re->axis;
	m.newOrigin = place + ( re->origin - center ) * turn;
	Rewind_Place( ent, m.newOrigin, m.oldAxis * turn );
}

/*
================
idNetRewind::Record
================
*/
void idNetRewind::Record( void ) {
	if ( !gameLocal.isServer || !si_rewind.GetInteger() ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( gameLocal.entities[i] && gameLocal.entities[i]->IsType( idPlayer::Type ) ) {
			static_cast<idPlayer *>( gameLocal.entities[i] )->AddNetPlace( true );
		}
	}
	NetSmooth_Show( 0, 0 );
}

/*
================
idNetRewind::Begin
================
*/
void idNetRewind::Begin( const idEntity *shooter, int time ) {
	assert( numMoved == 0 );
	numMoved = 0;
	if ( !gameLocal.isServer || !shooter || !shooter->IsType( idPlayer::Type ) ) {
		return;
	}
	const int delay = Min( static_cast<const idPlayer *>( shooter )->netViewDelay, si_rewind.GetInteger() );
	if ( delay <= 0 ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity *ent = gameLocal.entities[i];
		if ( !ent || ent == shooter || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer *player = static_cast<idPlayer *>( ent );
		idVec3 origin;
		idAngles angles;
		if ( player->spectating || player->health <= 0 || player->IsActiveAF() || !player->netTrack.Get( time - delay, origin, angles ) ) {
			continue;
		}
		const idVec3 &now = player->GetPhysics()->GetOrigin();
		const float turn = idMath::AngleNormalize180( angles.yaw - player->viewAngles.yaw );
		if ( ( origin - now ).LengthSqr() < Square( REWIND_MIN_MOVE ) && idMath::Fabs( turn ) < REWIND_MIN_TURN ) {
			continue;
		}
		const idMat3 axis = idAngles( 0.0f, turn, 0.0f ).ToMat3();
		Rewind_Move( player, now, origin, axis );
		Rewind_Move( player->GetHeadEntity(), now, origin, axis );
	}
}

/*
================
idNetRewind::End
================
*/
void idNetRewind::End( void ) {
	for ( int i = 0; i < numMoved; i++ ) {
		const movedBody_t &m = moved[i];
		// the hit may have killed the player, turned the body into a ragdoll or removed the head
		idEntity *ent = gameLocal.entities[m.entityNumber];
		if ( ent && gameLocal.spawnIds[m.entityNumber] == m.spawnId && ent->GetModelDefHandle() != -1 && ent->GetRenderEntity()->origin == m.newOrigin ) {
			Rewind_Place( ent, m.oldOrigin, m.oldAxis );
		}
	}
	numMoved = 0;
}

/*
================
idNetRewind::ReadViewDelay
================
*/
void idNetRewind::ReadViewDelay( int clientNum, const idBitMsg &msg ) {
	// comes from another computer: a cut off message reads as -1, and Begin limits it to si_rewind
	const int delay = msg.ReadShort();
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS || !gameLocal.entities[clientNum] || !gameLocal.entities[clientNum]->IsType( idPlayer::Type ) ) {
		return;
	}
	static_cast<idPlayer *>( gameLocal.entities[clientNum] )->netViewDelay = Max( delay, 0 );
}
