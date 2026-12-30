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

	idCoop: the campaign for several players, see Coop.h.

	What is sent at all:		IsSent
	How things look:			WriteEntity, ReadEntity
	What happens once:			records, ClientReadRecord
	Gifts of the campaign:		Share, ApplyCall
	Death, joining, regroup:	SpawnNear, Respawn, BeforeSpawn
	Level changes, progress:	ChangeLevel, SaveProgress

===============================================================================
*/

#include "sys/platform.h"
#include "idlib/hashing/MD4.h"
#include "framework/async/NetworkSystem.h"
#include "framework/DeclEntityDef.h"
#include "framework/DeclSkin.h"
#include "framework/FileSystem.h"

#include "gamesys/SysCvar.h"

#include "Game_local.h"
#include "Actor.h"
#include "Player.h"
#include "ai/AI.h"
#include "Camera.h"
#include "Fx.h"
#include "Item.h"
#include "Light.h"
#include "Misc.h"
#include "Moveable.h"
#include "Mover.h"
#include "Projectile.h"
#include "Sound.h"
#include "WorldSpawn.h"
#include "Cloth.h"
#include "Flesh.h"
#include "Guts.h"
#include "Organs.h"
#include "Sinew.h"
#include "Tear.h"
#include "Coop.h"

static idCVar g_coopFriendlyFire( "g_coopFriendlyFire", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"co-op: 1 = players hurt each other" );
static idCVar g_coopShareWeapons( "g_coopShareWeapons", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"co-op: 1 = a weapon somebody picks up is given to everybody" );
static idCVar g_coopDebug( "g_coopDebug", "0", CVAR_GAME | CVAR_BOOL, "co-op: print what is sent and received" );

idCoop coop;

static const char *	COOP_PROGRESS_FILE		= "savegames/coop.progress";
#ifdef _D3XP
static const char *	COOP_FIRST_MAP			= "game/erebus1";
#else
static const char *	COOP_FIRST_MAP			= "game/mars_city1";
#endif
static const int	COOP_PROGRESS_VERSION	= 1;

static const int	SNAPSHOT_FULL			= 12000;	// MAX_MESSAGE_SIZE is 16384, the reliable messages and the pvs need room too
static const int	SNAPSHOT_NEW_ENTITIES	= 12;		// entities a client doesn't know yet, per snapshot
static const int	RECORDS_IN_FLIGHT		= 4096;		// bytes of records a client hasn't confirmed; the channel holds 16384
static const int	MAX_STRING				= 256;
static const int	MAX_CARRIED_ITEMS		= 64;
static const float	MAX_COORD				= 131072.0f;
static const float	MOVE_SNAP_DISTANCE		= 128.0f;	// a monster this far from its new place was teleported
static const float	MOVE_SMOOTH_TIME		= 60.0f;	// ms
static const int	MOVE_MAX_LEAD			= 100;		// ms a monster keeps its speed without news
static const float	GATHER_DISTANCE			= 768.0f;	// players further apart than this are brought together after a cutscene

enum { COOP_SERVER_LEVEL, COOP_SERVER_RECORD };
enum { COOP_CLIENT_ACK, COOP_CLIENT_PDA, COOP_CLIENT_REGROUP };

// spawn arguments that only mean something to the server, or that a snapshot sends anyway
static const char *	serverOnlyArgs[] = {
	"classname", "spawnclass", "name", "spawn_entnum", "origin", "rotation", "angle", "angles", "owner", "bind", "bindToJoint",
	"bindToBody", "hide", "scriptobject", "spawnfunc", "health", "networkSync", NULL
};

/*
====================
FiniteFloat
====================
*/
static float FiniteFloat( float f, float limit = MAX_COORD ) {
	if ( FLOAT_IS_NAN( f ) ) {
		return 0.0f;
	}
	return idMath::ClampFloat( -limit, limit, f );
}

/*
====================
WriteVec3 / ReadVec3
====================
*/
static void WriteVec3( const idVec3 &v, idBitMsgDelta &msg ) {
	msg.WriteFloat( v.x );
	msg.WriteFloat( v.y );
	msg.WriteFloat( v.z );
}

static idVec3 ReadVec3( const idBitMsgDelta &msg ) {
	idVec3 v;
	v.x = FiniteFloat( msg.ReadFloat() );
	v.y = FiniteFloat( msg.ReadFloat() );
	v.z = FiniteFloat( msg.ReadFloat() );
	return v;
}

/*
====================
WriteAxis / ReadAxis
====================
*/
static void WriteAxis( const idMat3 &axis, idBitMsgDelta &msg ) {
	const idCQuat q = axis.ToCQuat();
	msg.WriteFloat( q.x );
	msg.WriteFloat( q.y );
	msg.WriteFloat( q.z );
}

static idMat3 ReadAxis( const idBitMsgDelta &msg ) {
	idCQuat q;
	q.x = FiniteFloat( msg.ReadFloat(), 1.0f );
	q.y = FiniteFloat( msg.ReadFloat(), 1.0f );
	q.z = FiniteFloat( msg.ReadFloat(), 1.0f );
	idQuat full = q.ToQuat();
	full.Normalize();
	return full.ToMat3();
}

/*
====================
FindSpawnId

	The entity with this spawn id, or NULL. Takes anything the network may bring.
====================
*/
static idEntity *FindSpawnId( int spawnId ) {
	if ( spawnId < 0 || ( spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 ) ) >= MAX_GENTITIES ) {
		return NULL;
	}
	idEntityPtr<idEntity> ptr;
	ptr.SetSpawnId( spawnId );
	return ptr.GetEntity();
}

/*
====================
GetPlayer
====================
*/
static idPlayer *GetPlayer( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS || !gameLocal.entities[ clientNum ] || !gameLocal.entities[ clientNum ]->IsType( idPlayer::Type ) ) {
		return NULL;
	}
	return static_cast<idPlayer *>( gameLocal.entities[ clientNum ] );
}

/*
====================
IsWeaponWorldModel

	The weapon in the hands of a player as others see it. idWeapon spawns it without a def and sets it up itself.
====================
*/
static bool IsWeaponWorldModel( const idEntity *ent ) {
	return ent->entityDefNumber < 0 && ent->GetType() == &idAnimatedEntity::Type;
}

/*
====================
idCoop::idCoop
====================
*/
idCoop::idCoop() {
	static_assert( CLIENTS >= MAX_CLIENTS, "idCoop::CLIENTS" );
	nextSequence = 1;
	attaching = 0;
	applying = false;
	ready = false;
	newInSnapshot = 0;
	snapshotIndex = 0;
	cameraStart = 0;
	cameraEntity = ENTITYNUM_NONE;
	mapChecksum = 0;
	changingLevel = false;
	hasSafeOrigin = false;
	nextSafeTime = 0;
	bytesReceived = 0;
	bytesConfirmed = 0;
	ownSkill = -1;
	gatherTime = 0;
	inFrameCommand = false;
	safeOrigin.Zero();
	safeAngles.Zero();
	memset( sentSequence, 0, sizeof( sentSequence ) );
	memset( joinSequence, 0, sizeof( joinSequence ) );
	memset( bytesSent, 0, sizeof( bytesSent ) );
	memset( bytesAcked, 0, sizeof( bytesAcked ) );
	memset( firstInSnapshot, 0, sizeof( firstInSnapshot ) );
	memset( stale, 0, sizeof( stale ) );
	memset( hasCarried, 0, sizeof( hasCarried ) );
}

/*
====================
idCoop::Shutdown

	The level is over. What the players carry stays for the next one.
====================
*/
void idCoop::Shutdown( void ) {
	records.DeleteContents( true );
	argsSequence.Clear();
	mapSpawnIds.Clear();
	local.Clear();
	spawnArgsFor.Clear();
	inventory.Clear();
	moves.Clear();
	nextSequence = 1;
	attaching = 0;
	applying = false;
	ready = false;
	cameraStart = 0;
	cameraEntity = ENTITYNUM_NONE;
	changingLevel = false;
	hasSafeOrigin = false;
	nextSafeTime = 0;
	gatherTime = 0;
	inFrameCommand = false;
	bytesReceived = 0;
	bytesConfirmed = 0;
	memset( sentSequence, 0, sizeof( sentSequence ) );
	memset( joinSequence, 0, sizeof( joinSequence ) );
	memset( bytesSent, 0, sizeof( bytesSent ) );
	memset( bytesAcked, 0, sizeof( bytesAcked ) );
	memset( firstInSnapshot, 0, sizeof( firstInSnapshot ) );
	memset( stale, 0, sizeof( stale ) );
	if ( ownSkill >= 0 ) {
		g_skill.SetInteger( ownSkill );
		ownSkill = -1;
	}
}

/*
====================
idCoop::BeginMap
====================
*/
void idCoop::BeginMap( void ) {
	Shutdown();
	if ( !gameLocal.isCoop ) {
		// a campaign alone or a deathmatch: nobody carries anything over from a co-op game any more
		memset( hasCarried, 0, sizeof( hasCarried ) );
		return;
	}
	local.SetNum( MAX_GENTITIES );
	memset( local.Ptr(), 0, local.Num() );
	move_t still;
	still.spawnId = -1;
	still.time = 0;
	still.origin.Zero();
	still.velocity.Zero();
	still.axis.Set( 0.0f, 0.0f, 0.0f, 1.0f );
	moves.SetNum( MAX_GENTITIES );
	for ( int i = 0; i < moves.Num(); i++ ) {
		moves[ i ] = still;
	}
	if ( gameLocal.isClient ) {
		// which monsters and items the level has depends on the skill
		ownSkill = g_skill.GetInteger();
		gameLocal.SetSkill( gameLocal.serverInfo.GetInt( "si_skill", "1" ) );
	}
}

/*
====================
idCoop::MapSpawned

	Client and server must have come to the same entities by now, or every number after the difference is wrong.
====================
*/
void idCoop::MapSpawned( void ) {
	if ( !gameLocal.isCoop ) {
		return;
	}
	mapSpawnIds.SetNum( Min( gameLocal.mapSpawnCount, ( int )MAX_GENTITIES ) );
	idList<int> kinds;
	for ( int i = 0; i < mapSpawnIds.Num(); i++ ) {
		idEntity *ent = gameLocal.entities[ i ];
		mapSpawnIds[ i ] = ent ? gameLocal.spawnIds[ i ] : -1;
		kinds.Append( ent ? ent->GetType()->typeNum : -1 );
		kinds.Append( ent ? ent->entityDefNumber : -1 );
	}
	mapChecksum = kinds.Num() ? MD4_BlockChecksum( kinds.Ptr(), kinds.Num() * sizeof( int ) ) : 0;
}

/*
====================
idCoop::MapPopulated

	Whatever the entities of a client still wanted to do on their own, the server does it.
====================
*/
void idCoop::MapPopulated( void ) {
	if ( !gameLocal.isCoop ) {
		return;
	}
	if ( gameLocal.isClient ) {
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			idEvent::CancelEvents( ent );
		}
	}
	ready = true;
}

/*
====================
idCoop::IsClient
====================
*/
bool idCoop::IsClient( void ) const {
	return gameLocal.isCoop && gameLocal.isClient;
}

/*
====================
idCoop::IsServer
====================
*/
bool idCoop::IsServer( void ) const {
	return gameLocal.isCoop && gameLocal.isServer;
}

/*
====================
idCoop::IsRemote
====================
*/
bool idCoop::IsRemote( const idPlayer *player ) const {
	return gameLocal.isCoop && player->entityNumber != gameLocal.localClientNum;
}

/*
====================
idCoop::FirstPlayer
====================
*/
idPlayer *idCoop::FirstPlayer( void ) const {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *player = GetPlayer( i );
		if ( player ) {
			return player;
		}
	}
	return NULL;
}

/*
===============================================================================

	Entities

===============================================================================
*/

/*
====================
idCoop::IsSent
====================
*/
bool idCoop::IsSent( const idEntity *ent ) const {
	if ( ent->IsType( idPlayer::Type ) || ent->IsType( idWeapon::Type ) || IsWeaponWorldModel( ent ) ) {
		return true;
	}
	// the server tears its own bodies; brass and rubble don't matter to anybody
	if ( ent->IsType( idWorldspawn::Type ) || ent->IsType( idAFAttachment::Type ) || ent->IsType( idDebris::Type ) ||
			ent->IsType( idTornFlesh::Type ) || ent->IsType( idCloth::Type ) || ent->IsType( idSinews::Type ) ||
			ent->IsType( idGutStrand::Type ) || ent->IsType( idOrgan::Type ) || ent->IsType( idCarvedPiece::Type ) ) {
		return false;
	}
	if ( ent->IsType( idLight::Type ) || ent->IsType( idSound::Type ) || ent->IsType( idEntityFx::Type ) || ent->IsType( idProjectile::Type ) ||
			ent->IsType( idMover::Type ) || ent->IsType( idMover_Binary::Type ) || ent->IsType( idMover_Periodic::Type ) || ent->IsType( idItem::Type ) ||
			ent->IsType( idBeam::Type ) || ent->IsType( idFuncSmoke::Type ) || ent->IsType( idAnimatedEntity::Type ) || ent->IsType( idMoveable::Type ) ||
			ent->IsType( idStaticEntity::Type ) ) {
		return true;
	}
	return ent->renderEntity.hModel != NULL || ent->renderEntity.callback != NULL;
}

/*
====================
idCoop::EntitySpawned
====================
*/
void idCoop::EntitySpawned( idEntity *ent ) {
	if ( !gameLocal.isCoop || !ent ) {
		return;
	}
	ent->fl.networkSync = !attaching && IsSent( ent );
	if ( ready && gameLocal.isServer && ent->fl.networkSync && !HasOwnState( ent ) ) {
		SendSpawnArgs( ent );
	}
}

/*
====================
idCoop::EntityRemoved
====================
*/
void idCoop::EntityRemoved( idEntity *ent ) {
	if ( !gameLocal.isCoop || !ready || gameLocal.GameState() == GAMESTATE_SHUTDOWN || ent->entityNumber < 0 || ent->entityNumber >= MAX_GENTITIES ) {
		return;
	}
	if ( gameLocal.isClient ) {
		local[ ent->entityNumber ] = 0;
		stale[ ent->entityNumber ] = false;
		return;
	}

	// nobody has to hear about it any more
	const int spawnId = gameLocal.GetSpawnId( ent );
	const idStr id = va( "%d ", spawnId );
	for ( int i = records.Num() - 1; i >= 0; i-- ) {
		if ( records[ i ]->key.Icmpn( id, id.Length() ) == 0 ) {
			delete records[ i ];
			records.RemoveIndex( i );
		}
	}
	argsSequence.Remove( va( "%d", spawnId ) );

	// id's code only tells the clients about entities that are sent, but walls, monster clips and glass go away too
	if ( !ent->fl.networkSync && ent->entityNumber < mapSpawnIds.Num() && ent->entityNumber >= MAX_CLIENTS ) {
		idBitMsg	msg;
		byte		msgBuf[ MAX_GAME_MESSAGE_SIZE ];

		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.WriteByte( GAME_RELIABLE_MESSAGE_DELETE_ENT );
		msg.WriteBits( spawnId, 32 );
		networkSystem->ServerSendReliableMessage( -1, msg );
	}
}

/*
====================
idCoop::LocalEntityNumber

	The server counts from the bottom, so what only the client has (heads, things in monsters' hands) goes to the top.
====================
*/
int idCoop::LocalEntityNumber( void ) {
	if ( !IsClient() || mapSpawnIds.Num() == 0 ) {
		return -1;		// the entities of the level get the same numbers everywhere
	}
	for ( int i = ENTITYNUM_MAX_NORMAL - 1; i >= MAX_CLIENTS; i-- ) {
		if ( !gameLocal.entities[ i ] ) {
			local[ i ] = 1;
			return i;
		}
	}
	gameLocal.Error( "no free entities" );
	return -1;
}

/*
====================
idCoop::IsLocal
====================
*/
bool idCoop::IsLocal( const idEntity *ent ) const {
	return ent->entityNumber >= 0 && ent->entityNumber < local.Num() && local[ ent->entityNumber ] != 0;
}

/*
====================
idCoop::RunsScript

	Players and their weapons are predicted by the client, with their scripts.
====================
*/
bool idCoop::RunsScript( const idEntity *ent ) const {
	return !IsClient() || ( ent && ( ent->IsType( idPlayer::Type ) || ent->IsType( idWeapon::Type ) ) );
}

/*
====================
idCoop::AllowsFrameCommand

	Animations call these on both sides. A client only takes what is seen and heard, attacks and triggers are the
	server's, and its effects are entities of their own.
====================
*/
bool idCoop::AllowsFrameCommand( const idEntity *ent, int command ) const {
	return !IsClient() || RunsScript( ent ) || IsWeaponWorldModel( ent ) || IsCosmeticFrameCommand( command );
}

/*
====================
idCoop::IsCosmeticFrameCommand
====================
*/
bool idCoop::IsCosmeticFrameCommand( int command ) {
	switch ( command ) {
		case FC_SOUND:
		case FC_SOUND_VOICE:
		case FC_SOUND_VOICE2:
		case FC_SOUND_BODY:
		case FC_SOUND_BODY2:
		case FC_SOUND_BODY3:
		case FC_SOUND_WEAPON:
		case FC_SOUND_ITEM:
		case FC_SOUND_GLOBAL:
		case FC_SOUND_CHATTER:
		case FC_SKIN:
		case FC_TRIGGER_SMOKE_PARTICLE:
		case FC_MUZZLEFLASH:
		case FC_FOOTSTEP:
		case FC_LEFTFOOT:
		case FC_RIGHTFOOT:
		case FC_ENABLE_EYE_FOCUS:
		case FC_DISABLE_EYE_FOCUS:
		case FC_ENABLE_WALK_IK:
		case FC_DISABLE_WALK_IK:
		case FC_ENABLE_LEG_IK:
		case FC_DISABLE_LEG_IK:
			return true;
		default:
			return false;
	}
}

/*
====================
idCoop::BroadcastsSound

	The campaign's code never asks for its sounds to be sent. Those of players, weapons, doors and projectiles are made
	by the client itself, and so are those of animations.
====================
*/
bool idCoop::BroadcastsSound( const idEntity *ent ) const {
	return IsServer() && ready && !inFrameCommand && ent->fl.networkSync && !HasOwnState( ent ) &&
		!ent->IsType( idMover_Binary::Type ) && !ent->IsType( idProjectile::Type );
}

/*
====================
idCoop::SendSpawnArgs
====================
*/
void idCoop::SendSpawnArgs( const idEntity *ent ) {
	const idDeclEntityDef *def = NULL;
	if ( ent->entityDefNumber >= 0 ) {
		def = static_cast<const idDeclEntityDef *>( declManager->DeclByIndex( DECL_ENTITYDEF, ent->entityDefNumber, false ) );
	}

	idBitMsg msg;
	const int spawnId = gameLocal.GetSpawnId( ent );
	coopRecord_t *record = NULL;
	int num = 0;

	for ( int i = 0; i < ent->spawnArgs.GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = ent->spawnArgs.GetKeyVal( i );
		const idKeyValue *usual = def ? def->dict.FindKey( kv->GetKey() ) : NULL;
		// a #str_ text of the def was only translated
		if ( usual && ( usual->GetValue().Cmp( kv->GetValue() ) == 0 || idStr::Cmpn( usual->GetValue(), STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 ) ) {
			continue;
		}
		int j;
		for ( j = 0; serverOnlyArgs[ j ]; j++ ) {
			if ( kv->GetKey().Icmp( serverOnlyArgs[ j ] ) == 0 ) {
				break;
			}
		}
		if ( serverOnlyArgs[ j ] || kv->GetKey().Icmpn( "target", 6 ) == 0 ) {
			continue;
		}
		if ( !record ) {
			record = NewRecord( COOP_RECORD_SPAWNARGS, msg, va( "%d args", spawnId ) );
			msg.WriteBits( spawnId, 32 );
		}
		if ( msg.GetSize() + kv->GetKey().Length() + kv->GetValue().Length() + 8 > ( int )sizeof( record->data ) ) {
			gameLocal.DPrintf( "co-op: too many spawn arguments on '%s'\n", ent->GetName() );
			break;
		}
		msg.WriteString( kv->GetKey(), MAX_STRING );
		msg.WriteString( kv->GetValue(), -1 );
		num++;
	}
	if ( record ) {
		msg.WriteString( "" );
		EndRecord( record, msg );
		argsSequence.Set( va( "%d", spawnId ), record->sequence );
	}
}

/*
====================
idCoop::AddSpawnArgs
====================
*/
void idCoop::AddSpawnArgs( int spawnId, idDict &args ) {
	idDict *more;
	if ( !IsClient() || !spawnArgsFor.Get( va( "%d", spawnId ), &more ) ) {
		return;
	}
	for ( int i = 0; i < more->GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = more->GetKeyVal( i );
		args.Set( kv->GetKey(), kv->GetValue() );
	}
	spawnArgsFor.Remove( va( "%d", spawnId ) );
}

/*
====================
idCoop::ModelChanged
====================
*/
void idCoop::ModelChanged( const idEntity *ent, const char *model ) {
	if ( !IsServer() || !ent->fl.networkSync ) {
		return;
	}
	idBitMsg msg;
	const int spawnId = gameLocal.GetSpawnId( ent );
	coopRecord_t *record = NewRecord( COOP_RECORD_MODEL, msg, va( "%d model", spawnId ) );
	msg.WriteBits( spawnId, 32 );
	msg.WriteString( model, MAX_STRING );
	EndRecord( record, msg );
}

/*
===============================================================================

	Snapshots

===============================================================================
*/

/*
====================
idCoop::HasOwnState

	id's snapshot code says everything about these.
====================
*/
bool idCoop::HasOwnState( const idEntity *ent ) const {
	return ent->IsType( idPlayer::Type ) || ent->IsType( idWeapon::Type ) || IsWeaponWorldModel( ent );
}

/*
====================
idCoop::HasOwnPhysicsState

	id's snapshot code says where these are.
====================
*/
bool idCoop::HasOwnPhysicsState( const idEntity *ent ) const {
	if ( ent->IsType( idFuncEmitter::Type ) ) {
		return false;
	}
	return ent->IsType( idMover::Type ) || ent->IsType( idMover_Binary::Type ) || ent->IsType( idMover_Periodic::Type ) || ent->IsType( idMoveable::Type ) ||
		ent->IsType( idMoveableItem::Type ) || ent->IsType( idLight::Type ) || ent->IsType( idProjectile::Type ) || ent->IsType( idEntityFx::Type ) ||
		ent->IsType( idStaticEntity::Type ) || ent->IsType( idBeam::Type );
}

/*
====================
idCoop::BeginSnapshot
====================
*/
void idCoop::BeginSnapshot( int clientNum ) {
	newInSnapshot = 0;
	snapshotIndex = 0;
}

/*
====================
idCoop::InSnapshot

	A lamp is seen long before the room it hangs in, and heard sounds need no line of sight. A ship that flies across
	the sky is in more areas than an entity can remember, and it takes everything along that hangs on it.
====================
*/
static const float SNAPSHOT_HUGE_MODEL = 2048.0f;

bool idCoop::InSnapshot( idEntity *ent ) const {
	if ( !gameLocal.isCoop ) {
		return false;
	}
	if ( ent->IsType( idLight::Type ) || ent->IsType( idSound::Type ) ) {
		return true;
	}
	for ( idEntity *part = ent->teamMaster ? ent->teamMaster : ent; part; part = part->teamChain ) {
		if ( part->GetRenderEntity()->bounds.GetRadius() > SNAPSHOT_HUGE_MODEL ) {
			return true;
		}
	}
	return false;
}

/*
====================
idCoop::SendsEntity

	Everything a client knows is sent as soon as it changes. New entities come a few at a time, or the first snapshot of
	a level would not fit into a message.
====================
*/
bool idCoop::SendsEntity( int clientNum, const idEntity *ent, bool known, int snapshotSize ) {
	if ( !gameLocal.isCoop || HasOwnState( ent ) ) {
		return true;
	}
	// both go in one message: a snapshot has to leave room for the records on their way, or neither arrives
	const int full = SNAPSHOT_FULL - idMath::ClampInt( 0, SNAPSHOT_FULL / 2, bytesSent[ clientNum ] - bytesAcked[ clientNum ] );
	if ( snapshotSize > full ) {
		return false;
	}
	if ( known ) {
		return true;
	}
	int *sequence;
	if ( argsSequence.Get( va( "%d", gameLocal.GetSpawnId( ent ) ), &sequence ) && *sequence >= sentSequence[ clientNum ] ) {
		return false;		// it can't be spawned there without them
	}
	if ( ent->IsType( idActor::Type ) || ent->IsType( idProjectile::Type ) || ent->IsType( idMover_Binary::Type ) ) {
		return snapshotSize < full / 2;
	}
	snapshotIndex++;
	if ( snapshotIndex <= firstInSnapshot[ clientNum ] || newInSnapshot >= SNAPSHOT_NEW_ENTITIES ) {
		return false;
	}
	newInSnapshot++;
	return true;
}

/*
====================
idCoop::EndSnapshot
====================
*/
void idCoop::EndSnapshot( int clientNum ) {
	if ( newInSnapshot >= SNAPSHOT_NEW_ENTITIES ) {
		firstInSnapshot[ clientNum ] += newInSnapshot;
	} else {
		firstInSnapshot[ clientNum ] = 0;
	}
}

/*
====================
idCoop::BindInfo

	What an entity hangs on, as one number: master, kind of bind, joint or body.
====================
*/
static const int BIND_BITS = GENTITYNUM_BITS + 3 + 9;

int idCoop::BindInfo( const idEntity *ent ) const {
	if ( !ent->bindMaster ) {
		return ENTITYNUM_NONE;
	}
	int info = ent->bindMaster->entityNumber | ( ent->fl.bindOrientated ? 1 << GENTITYNUM_BITS : 0 );
	if ( ent->bindJoint != INVALID_JOINT ) {
		info |= ( 1 << ( GENTITYNUM_BITS + 1 ) ) | ( ( ent->bindJoint & 511 ) << ( GENTITYNUM_BITS + 3 ) );
	} else if ( ent->bindBody != -1 ) {
		info |= ( 2 << ( GENTITYNUM_BITS + 1 ) ) | ( ( ent->bindBody & 511 ) << ( GENTITYNUM_BITS + 3 ) );
	}
	return info;
}

/*
====================
idCoop::SetBind
====================
*/
void idCoop::SetBind( idEntity *ent, int info ) {
	if ( info < 0 || info == BindInfo( ent ) ) {
		return;
	}
	const int num = info & ( ( 1 << GENTITYNUM_BITS ) - 1 );
	idEntity *master = num < MAX_GENTITIES ? gameLocal.entities[ num ] : NULL;
	if ( num == ENTITYNUM_NONE || !master || master == ent || master == gameLocal.world ) {
		ent->Unbind();
		return;
	}
	for ( const idEntity *up = master; up; up = up->bindMaster ) {
		if ( up == ent ) {
			return;		// a circle would hang the physics
		}
	}
	const bool orientated = ( ( info >> GENTITYNUM_BITS ) & 1 ) != 0;
	const int part = ( info >> ( GENTITYNUM_BITS + 3 ) ) & 511;
	const int kind = ( info >> ( GENTITYNUM_BITS + 1 ) ) & 3;
	if ( kind == 1 ) {
		if ( master->GetAnimator() && part < master->GetAnimator()->NumJoints() ) {
			ent->BindToJoint( master, ( jointHandle_t )part, orientated );
		}
	} else if ( kind == 2 ) {
		ent->BindToBody( master, part, orientated );
	} else {
		ent->Bind( master, orientated );
	}
}

/*
====================
idCoop::WriteAnim

	The newest animation of a channel. The older ones only fade out, the client has them from before.
====================
*/
void idCoop::WriteAnim( const idAnimator *animator, int channel, idBitMsgDelta &msg ) const {
	const idAnimBlend &blend = animator->channels[ channel ][ 0 ];
	msg.WriteShort( blend.animNum );
	msg.WriteInt( blend.starttime );
	msg.WriteInt( blend.endtime );
	msg.WriteInt( blend.timeOffset );
	msg.WriteFloat( blend.rate );
	msg.WriteInt( blend.blendStartTime );
	msg.WriteShort( idMath::ClampInt( 0, 32767, blend.blendDuration ) );
	msg.WriteByte( idMath::Ftoi( idMath::ClampFloat( 0.0f, 1.0f, blend.blendStartValue ) * 255.0f ) );
	msg.WriteByte( idMath::Ftoi( idMath::ClampFloat( 0.0f, 1.0f, blend.blendEndValue ) * 255.0f ) );
	msg.WriteShort( blend.cycle );
	msg.WriteShort( blend.frame );
	msg.WriteBits( blend.allowFrameCommands, 1 );
	for ( int i = 0; i < ANIM_MaxSyncedAnims; i++ ) {
		msg.WriteByte( idMath::Ftoi( idMath::ClampFloat( 0.0f, 1.0f, blend.animWeights[ i ] ) * 255.0f ) );
	}
}

/*
====================
idCoop::ReadAnim
====================
*/
void idCoop::ReadAnim( idAnimator *animator, int channel, const idBitMsgDelta &msg ) {
	idAnimBlend in;
	in.animNum = msg.ReadShort();
	in.starttime = msg.ReadInt();
	in.endtime = msg.ReadInt();
	in.timeOffset = msg.ReadInt();
	in.rate = FiniteFloat( msg.ReadFloat(), 100.0f );
	in.blendStartTime = msg.ReadInt();
	in.blendDuration = Max( 0, msg.ReadShort() );
	in.blendStartValue = ( msg.ReadByte() & 255 ) * ( 1.0f / 255.0f );
	in.blendEndValue = ( msg.ReadByte() & 255 ) * ( 1.0f / 255.0f );
	in.cycle = msg.ReadShort();
	in.frame = msg.ReadShort();
	in.allowFrameCommands = msg.ReadBits( 1 ) == 1;
	for ( int i = 0; i < ANIM_MaxSyncedAnims; i++ ) {
		in.animWeights[ i ] = ( msg.ReadByte() & 255 ) * ( 1.0f / 255.0f );
	}

	// no reading below this
	if ( !animator || !animator->ModelDef() ) {
		return;
	}
	const idAnim *anim = animator->GetAnim( in.animNum );
	if ( !anim ) {
		in.animNum = 0;
	} else {
		in.frame = idMath::ClampInt( 0, anim->NumFrames(), in.frame );
	}
	idAnimBlend &now = animator->channels[ channel ][ 0 ];
	if ( now.animNum == in.animNum && now.starttime == in.starttime && now.endtime == in.endtime && now.blendStartTime == in.blendStartTime &&
			now.blendEndValue == in.blendEndValue && now.frame == in.frame && now.cycle == in.cycle && now.rate == in.rate && now.timeOffset == in.timeOffset &&
			memcmp( now.animWeights, in.animWeights, sizeof( now.animWeights ) ) == 0 ) {
		return;
	}
	if ( now.animNum != in.animNum || now.starttime != in.starttime ) {
		animator->PushAnims( channel, gameLocal.time, in.blendDuration );
	}
	in.modelDef = animator->ModelDef();
	in.allowMove = false;			// the server moves it
	animator->channels[ channel ][ 0 ] = in;
	animator->ForceUpdate();
	if ( animator->GetEntity() ) {
		animator->GetEntity()->BecomeActive( TH_ANIMATE );
	}
}

/*
====================
idCoop::WriteEntity

	Comes after the entity's own WriteToSnapshot. One entity has MAX_ENTITY_STATE_SIZE bytes for all of it.
====================
*/
void idCoop::WriteEntity( const idEntity *ent, idBitMsgDelta &msg ) const {
	if ( !gameLocal.isCoop || HasOwnState( ent ) ) {
		return;
	}
	const idPhysics *physics = ent->GetPhysics();
	const idAFEntity_Base *af = ent->IsType( idAFEntity_Base::Type ) ? static_cast<const idAFEntity_Base *>( ent ) : NULL;
	const bool limp = af && af->IsActiveAF();

	msg.WriteBits( ent->fl.hidden, 1 );
	msg.WriteBits( limp, 1 );
	msg.WriteInt( physics->GetNumClipModels() > 0 && !limp ? physics->GetContents() : 0 );
	msg.WriteShort( idMath::ClampInt( -32768, 32767, ent->health ) );
	msg.WriteShort( ent->renderEntity.customSkin ? ent->renderEntity.customSkin->Index() : -1 );
	for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
		msg.WriteFloat( ent->renderEntity.shaderParms[ i ] );
	}

	if ( !HasOwnPhysicsState( ent ) ) {
		idVec3 origin = physics->GetOrigin();
		idMat3 axis = physics->GetAxis();
		idVec3 masterOrigin;
		idMat3 masterAxis;
		if ( ent->bindMaster ) {
			ent->GetMasterPosition( masterOrigin, masterAxis );
			origin = ( origin - masterOrigin ) * masterAxis.Transpose();
			if ( ent->fl.bindOrientated ) {
				axis *= masterAxis.Transpose();
			}
		}
		msg.WriteBits( BindInfo( ent ), BIND_BITS );
		WriteVec3( limp ? vec3_origin : origin, msg );
		WriteAxis( limp ? mat3_identity : axis, msg );
	}

	if ( ent->IsType( idSound::Type ) ) {
		const bool loops = ent->refSound.shader && ( ent->refSound.shader->GetParms()->soundShaderFlags & SSF_LOOPING ) != 0;
		msg.WriteBits( loops && ent->refSound.referenceSound && ent->refSound.referenceSound->CurrentlyPlaying(), 1 );
	}
	if ( ent->IsType( idFuncSmoke::Type ) ) {
		msg.WriteBits( ( ent->thinkFlags & TH_UPDATEPARTICLES ) != 0, 1 );
	}

	if ( ent->IsType( idAnimatedEntity::Type ) ) {
		const idAnimator *animator = &static_cast<const idAnimatedEntity *>( ent )->animator;
		for ( int i = 0; i < ANIM_NumAnimChannels; i++ ) {
			WriteAnim( animator, i, msg );
		}
	}
	if ( ent->IsType( idActor::Type ) ) {
		const idActor *actor = static_cast<const idActor *>( ent );
		const idVec3 velocity = limp ? vec3_origin : physics->GetLinearVelocity();
		for ( int i = 0; i < 3; i++ ) {
			msg.WriteShort( idMath::ClampInt( -32768, 32767, idMath::Ftoi( velocity[ i ] ) ) );
		}
		WriteAxis( actor->viewAxis, msg );
		int numAttachments = 0;
		for ( int i = 0; i < actor->attachments.Num(); i++ ) {
			numAttachments += actor->attachments[ i ].ent.GetEntity() != NULL;
		}
		msg.WriteBits( Min( numAttachments, 15 ), 4 );
		const idAFAttachment *head = actor->head.GetEntity();
		msg.WriteBits( head != NULL, 1 );
		if ( head ) {
			WriteAnim( &head->animator, ANIMCHANNEL_ALL, msg );
		}
	}
	if ( ent->IsType( idAI::Type ) ) {
		msg.WriteBits( static_cast<const idAI *>( ent )->talk_state, 2 );
	}
}

/*
====================
idCoop::ReadEntity
====================
*/
void idCoop::ReadEntity( idEntity *ent, const idBitMsgDelta &msg ) {
	if ( !gameLocal.isCoop || HasOwnState( ent ) ) {
		return;
	}
	idPhysics *physics = ent->GetPhysics();

	const bool hidden = msg.ReadBits( 1 ) == 1;
	const bool limp = msg.ReadBits( 1 ) == 1;
	const int contents = msg.ReadInt();
	ent->health = msg.ReadShort();
	const int skinNum = msg.ReadShort();
	for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
		const float parm = msg.ReadFloat();
		ent->renderEntity.shaderParms[ i ] = FLOAT_IS_NAN( parm ) ? 0.0f : parm;
	}

	idAFEntity_Base *af = ent->IsType( idAFEntity_Base::Type ) ? static_cast<idAFEntity_Base *>( ent ) : NULL;
	idActor *actor = ent->IsType( idActor::Type ) ? static_cast<idActor *>( ent ) : NULL;
	move_t &move = moves[ ent->entityNumber ];
	const int spawnId = gameLocal.GetSpawnId( ent );
	const bool firstTime = move.spawnId != spawnId;

	if ( !HasOwnPhysicsState( ent ) ) {
		const int bind = msg.ReadBits( BIND_BITS );
		const idVec3 origin = ReadVec3( msg );
		const idMat3 axis = ReadAxis( msg );
		if ( !limp && !( af && af->IsActiveAF() ) ) {
			SetBind( ent, bind );
			if ( actor && !ent->bindMaster && !firstTime ) {
				move.origin = origin;		// MoveActor goes there
			} else {
				move.origin = origin;
				idVec3 now = physics->GetOrigin();
				idMat3 nowAxis = physics->GetAxis();
				idVec3 masterOrigin;
				idMat3 masterAxis;
				if ( ent->bindMaster ) {
					ent->GetMasterPosition( masterOrigin, masterAxis );
					now = ( now - masterOrigin ) * masterAxis.Transpose();
					if ( ent->fl.bindOrientated ) {
						nowAxis *= masterAxis.Transpose();
					}
				}
				if ( !now.Compare( origin, 0.01f ) || !nowAxis.Compare( axis, 0.001f ) ) {
					ent->SetOrigin( origin );
					if ( !actor ) {
						ent->SetAxis( axis );
					}
				}
			}
		}
	}
	move.spawnId = spawnId;
	move.time = gameLocal.time;

	if ( ent->IsType( idSound::Type ) ) {
		const bool playing = msg.ReadBits( 1 ) == 1;
		const bool loops = ent->refSound.shader && ( ent->refSound.shader->GetParms()->soundShaderFlags & SSF_LOOPING ) != 0;
		if ( loops && playing != ( ent->refSound.referenceSound && ent->refSound.referenceSound->CurrentlyPlaying() ) ) {
			static_cast<idSound *>( ent )->DoSound( playing );
		}
	}
	if ( ent->IsType( idFuncSmoke::Type ) ) {
		const bool smokes = msg.ReadBits( 1 ) == 1;
		if ( smokes != ( ( ent->thinkFlags & TH_UPDATEPARTICLES ) != 0 ) ) {
			static_cast<idFuncSmoke *>( ent )->Event_Activate( NULL );
		}
	}

	if ( ent->IsType( idAnimatedEntity::Type ) ) {
		for ( int i = 0; i < ANIM_NumAnimChannels; i++ ) {
			ReadAnim( ent->GetAnimator(), i, msg );
		}
	}
	int numAttachments = 0;
	if ( actor ) {
		for ( int i = 0; i < 3; i++ ) {
			move.velocity[ i ] = msg.ReadShort();
		}
		move.axis = ReadAxis( msg ).ToQuat();
		if ( firstTime ) {
			actor->viewAxis = move.axis.ToMat3();
		}
		numAttachments = msg.ReadBits( 4 );
		if ( msg.ReadBits( 1 ) == 1 ) {
			idAFAttachment *head = actor->head.GetEntity();
			ReadAnim( head ? &head->animator : NULL, ANIMCHANNEL_ALL, msg );
		}
	}
	if ( ent->IsType( idAI::Type ) ) {
		static_cast<idAI *>( ent )->talk_state = ( talkState_t )( msg.ReadBits( 2 ) & 3 );
	}

	// no reading below this

	const idDeclSkin *skin = NULL;
	if ( skinNum >= 0 && skinNum < declManager->GetNumDecls( DECL_SKIN ) ) {
		skin = declManager->SkinByIndex( skinNum );
	}
	if ( skin != ent->renderEntity.customSkin ) {
		ent->SetSkin( skin );
	}

	if ( hidden != ent->fl.hidden ) {
		if ( hidden ) {
			ent->Hide();
		} else {
			ent->Show();
		}
	}
	if ( !limp && physics->GetNumClipModels() > 0 && physics->GetContents() != contents ) {
		physics->SetContents( contents );
	}

	if ( actor ) {
		int own = 0;
		for ( int i = 0; i < actor->attachments.Num(); i++ ) {
			own += actor->attachments[ i ].ent.GetEntity() != NULL;
		}
		if ( numAttachments >= 0 && numAttachments < Min( own, 15 ) ) {
			// events don't run here, so not RemoveAttachments
			for ( int i = 0; i < actor->attachments.Num(); i++ ) {
				idEntity *attached = actor->attachments[ i ].ent.GetEntity();
				if ( attached && attached->spawnArgs.GetBool( "remove" ) ) {
					delete attached;
				}
			}
		}
	}

	// bodies fall on their own on every computer: a ragdoll has too many parts to send
	if ( limp && af && !af->IsActiveAF() ) {
		if ( actor ) {
			actor->StartRagdoll();
		} else if ( ent->IsType( idAnimated::Type ) ) {
			static_cast<idAnimated *>( ent )->StartRagdoll();
		}
	} else if ( !limp && actor && actor->IsActiveAF() && ent->health > 0 ) {
		actor->StopRagdoll();
	}

	// it was out of sight
	if ( ent->modelDefHandle == -1 && !ent->fl.hidden ) {
		physics->LinkClip();
		for ( idEntity *part = ent; part != NULL; part = part->teamChain ) {
			part->UpdateVisuals();
		}
	}
	if ( msg.HasChanged() ) {
		ent->UpdateVisuals();
	}
}

/*
====================
idCoop::HidesStale

	The server has nothing to say about an entity this player should see: true if it isn't there any more. Walls and
	doors stay, a monster has walked away.
====================
*/
bool idCoop::HidesStale( idEntity *ent ) {
	if ( gameLocal.GetCamera() || IsLocal( ent ) || ent->fl.hidden ) {
		return false;
	}
	if ( ent->entityNumber < mapSpawnIds.Num() && !ent->IsType( idActor::Type ) && !ent->IsType( idMoveable::Type ) && !ent->IsType( idItem::Type ) ) {
		return false;
	}
	for ( idEntity *part = ent->teamChain; part != NULL; part = part->teamChain ) {
		if ( part->bindMaster == ent && ( IsLocal( part ) || part->IsType( idAFAttachment::Type ) ) ) {
			part->FreeModelDef();
			part->GetPhysics()->UnlinkClip();
		}
	}
	stale[ ent->entityNumber ] = true;
	return true;
}

/*
====================
idCoop::WriteGameState
====================
*/
void idCoop::WriteGameState( idBitMsgDelta &msg ) const {
	const idCamera *camera = gameLocal.GetCamera();
	int start = 0;
	if ( camera && camera->IsType( idCameraAnim::Type ) ) {
		start = static_cast<const idCameraAnim *>( camera )->starttime;
	}
	msg.WriteBits( camera ? camera->entityNumber : ENTITYNUM_NONE, GENTITYNUM_BITS );
	msg.WriteInt( start );

	// who may use weapons: levels, scripts and cutscenes take them away and give them back
	int enabled = 0, hidden = 0;
	for ( int i = 0; i < CLIENTS; i++ ) {
		const idPlayer *player = GetPlayer( i );
		enabled |= ( player && player->weaponEnabled ) ? 1 << i : 0;
		hidden |= ( player && player->hiddenWeapon ) ? 1 << i : 0;
	}
	msg.WriteBits( gameLocal.world->spawnArgs.GetBool( "no_Weapons" ), 1 );
	msg.WriteInt( enabled );
	msg.WriteInt( hidden );
}

/*
====================
idCoop::ReadGameState
====================
*/
void idCoop::ReadGameState( const idBitMsgDelta &msg ) {
	const int num = msg.ReadBits( GENTITYNUM_BITS );
	const int start = msg.ReadInt();
	if ( num >= 0 && ( num != cameraEntity || start != cameraStart ) ) {
		SetCamera( num, start );
	}

	const bool noWeapons = msg.ReadBits( 1 ) == 1;
	const int enabled = msg.ReadInt();
	const int hidden = msg.ReadInt();
	if ( gameLocal.world->spawnArgs.GetBool( "no_Weapons" ) != noWeapons ) {
		gameLocal.world->spawnArgs.SetBool( "no_Weapons", noWeapons );
	}
	for ( int i = 0; i < CLIENTS; i++ ) {
		idPlayer *player = GetPlayer( i );
		if ( !player || player->spectating ) {
			continue;
		}
		const bool enable = ( enabled & ( 1 << i ) ) != 0;
		if ( player->weaponEnabled != enable ) {
			if ( enable ) {
				player->Event_EnableWeapon();
			} else {
				player->Event_DisableWeapon();
			}
		}
		player->hiddenWeapon = ( hidden & ( 1 << i ) ) != 0;
	}
}

/*
====================
idCoop::SetCamera

	idGameLocal::SetCamera without what only the server may do: ending the fight and starting what comes next.
====================
*/
void idCoop::SetCamera( int entityNum, int startTime ) {
	idEntity *ent = entityNum < MAX_GENTITIES && entityNum != ENTITYNUM_NONE ? gameLocal.entities[ entityNum ] : NULL;
	idCamera *camera = ent && ent->IsType( idCamera::Type ) ? static_cast<idCamera *>( ent ) : NULL;
	const bool wasInCinematic = gameLocal.inCinematic;

	cameraEntity = entityNum;
	cameraStart = startTime;
	if ( camera && camera->IsType( idCameraAnim::Type ) ) {
		static_cast<idCameraAnim *>( camera )->starttime = startTime;
		static_cast<idCameraAnim *>( camera )->cycle = 1;
	}
	gameLocal.camera = camera;
	gameLocal.inCinematic = camera != NULL;
	cvarSystem->SetCVarFloat( "r_znear", camera ? 1.0f : 3.0f );
	if ( gameLocal.inCinematic == wasInCinematic ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *player = GetPlayer( i );
		if ( !player ) {
			continue;
		}
		if ( camera ) {
			player->EnterCinematic();
		} else {
			player->ExitCinematic();
		}
	}
}

/*
====================
idCoop::Predicts

	These run again for every frame the client is ahead of the server; all others are only drawn where they were.
====================
*/
bool idCoop::Predicts( const idEntity *ent ) const {
	if ( gameLocal.inCinematic && !ent->cinematic ) {
		return false;
	}
	return HasOwnState( ent ) || ent->IsType( idMover::Type ) || ent->IsType( idMover_Binary::Type ) || ent->IsType( idMover_Periodic::Type ) ||
		ent->IsType( idProjectile::Type ) || ent->IsType( idMoveable::Type ) || ent->IsType( idMoveableItem::Type );
}

/*
====================
idCoop::ClientThink

	What the server's entities do in between snapshots, once per frame.
====================
*/
void idCoop::ClientThink( void ) {
	idEntity *next;

	for ( idEntity *ent = gameLocal.snapshotEntities.Next(); ent != NULL; ent = next ) {
		next = ent->snapshotNode.Next();
		if ( stale[ ent->entityNumber ] ) {
			stale[ ent->entityNumber ] = false;		// it is back
			ent->UpdateVisuals();
			if ( !ent->fl.hidden ) {
				ent->GetPhysics()->LinkClip();
			}
			for ( idEntity *part = ent->teamChain; part != NULL; part = part->teamChain ) {
				part->UpdateVisuals();
			}
		}
		if ( Predicts( ent ) || ( gameLocal.inCinematic && !ent->cinematic ) ) {
			continue;
		}
		if ( ent->IsType( idActor::Type ) ) {
			MoveActor( static_cast<idActor *>( ent ) );
		} else if ( ent->IsType( idFuncSmoke::Type ) || ent->IsType( idStaticEntity::Type ) ) {
			ent->Think();		// screens run on every player's side
		} else if ( ent->thinkFlags ) {
			ent->ClientPredictionThink();
		}
	}
	// heads and whatever monsters hold, after the bodies they follow
	for ( int i = ENTITYNUM_MAX_NORMAL - 1; i >= MAX_CLIENTS && i >= mapSpawnIds.Num(); i-- ) {
		if ( !local[ i ] ) {
			break;
		}
		if ( gameLocal.entities[ i ] && gameLocal.entities[ i ]->thinkFlags ) {
			gameLocal.entities[ i ]->Think();
		}
	}

	// Everything else is drawn where it stands, also what no snapshot has mentioned yet: a camera can cut to any room.
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ( ent->thinkFlags & TH_UPDATEVISUALS ) && !stale[ ent->entityNumber ] && !( ent->bindMaster && stale[ ent->bindMaster->entityNumber ] ) ) {
			ent->Present();
		}
	}

	// tell the server that its records arrive
	if ( bytesReceived != bytesConfirmed ) {
		idBitMsg	msg;
		byte		msgBuf[ 16 ];
		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_COOP );
		msg.WriteByte( COOP_CLIENT_ACK );
		msg.WriteInt( bytesReceived );
		networkSystem->ClientSendReliableMessage( msg );
		bytesConfirmed = bytesReceived;
	}
}

/*
====================
idCoop::MoveActor

	idAI::Think without the thinking.
====================
*/
void idCoop::MoveActor( idActor *actor ) {
	const move_t &move = moves[ actor->entityNumber ];

	if ( actor->IsActiveAF() ) {
		actor->thinkFlags |= TH_PHYSICS;
		actor->RunPhysics();
	} else if ( !actor->bindMaster && move.spawnId == gameLocal.GetSpawnId( actor ) ) {
		const float lead = MS2SEC( idMath::ClampInt( 0, MOVE_MAX_LEAD, gameLocal.time - move.time ) );
		const idVec3 goal = move.origin + move.velocity * lead;
		const idVec3 delta = goal - actor->GetPhysics()->GetOrigin();
		const float step = Min( 1.0f, gameLocal.msec / MOVE_SMOOTH_TIME );
		const float distance = delta.LengthSqr();
		if ( distance > Square( MOVE_SNAP_DISTANCE ) ) {
			actor->SetOrigin( goal );
		} else if ( distance > Square( 0.05f ) ) {
			actor->SetOrigin( actor->GetPhysics()->GetOrigin() + delta * step );
		}
	}
	idQuat turned;
	const idMat3 oldAxis = actor->viewAxis;
	turned.Slerp( oldAxis.ToQuat(), move.axis, Min( 1.0f, gameLocal.msec / MOVE_SMOOTH_TIME ) );
	actor->viewAxis = turned.ToMat3();
	if ( !oldAxis.Compare( actor->viewAxis, 0.0001f ) ) {
		actor->UpdateVisuals();
	}

	if ( actor->IsType( idAI::Type ) ) {
		static_cast<idAI *>( actor )->UpdateMuzzleFlash();
	}
	actor->UpdateAnimation();
	actor->CopyJointsFromBodyToHead();
	// whatever hangs on it comes along; its own physics must not run, the server moves it
	if ( !actor->IsActiveAF() ) {
		for ( idEntity *part = actor->teamChain; part != NULL; part = part->teamChain ) {
			if ( part->bindMaster && part->GetPhysics() && part->GetPhysics()->Evaluate( gameLocal.time - gameLocal.previousTime, gameLocal.time ) ) {
				part->UpdateFromPhysics( false );
			}
		}
	}
	if ( actor->IsType( idAI::Type ) ) {
		static_cast<idAI *>( actor )->UpdateParticles();
	}
	actor->Present();
	actor->UpdateDamageEffects();
	actor->LinkCombat();
}

/*
===============================================================================

	Messages

===============================================================================
*/

/*
====================
idCoop::NewRecord

	Write into msg, then call EndRecord.
====================
*/
coopRecord_t *idCoop::NewRecord( coopRecordType_t type, idBitMsg &msg, const char *key, int client ) {
	RemoveRecord( key );
	coopRecord_t *record = new coopRecord_t;
	record->sequence = nextSequence++;
	record->client = client;
	record->key = key;
	record->size = 0;
	msg.Init( record->data, sizeof( record->data ) );
	msg.BeginWriting();
	msg.WriteByte( type );
	records.Append( record );
	return record;
}

/*
====================
idCoop::EndRecord
====================
*/
void idCoop::EndRecord( coopRecord_t *record, const idBitMsg &msg ) {
	record->size = msg.GetSize();
}

/*
====================
idCoop::RemoveRecord
====================
*/
void idCoop::RemoveRecord( const char *key ) {
	if ( !key[ 0 ] ) {
		return;
	}
	for ( int i = 0; i < records.Num(); i++ ) {
		if ( records[ i ]->key.Icmp( key ) == 0 ) {
			delete records[ i ];
			records.RemoveIndex( i );
			return;
		}
	}
}

/*
====================
idCoop::SendRecords
====================
*/
void idCoop::SendRecords( int clientNum ) {
	for ( int i = 0; i < records.Num(); i++ ) {
		const coopRecord_t *record = records[ i ];
		if ( record->sequence < sentSequence[ clientNum ] ) {
			continue;
		}
		if ( bytesSent[ clientNum ] - bytesAcked[ clientNum ] > RECORDS_IN_FLIGHT ) {
			return;
		}
		sentSequence[ clientNum ] = record->sequence + 1;
		if ( record->client >= 0 && record->client != clientNum ) {
			continue;
		}
		if ( record->key.Length() == 0 && record->client < 0 && record->sequence < joinSequence[ clientNum ] ) {
			continue;
		}
		idBitMsg	msg;
		byte		msgBuf[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_COOP );
		msg.WriteByte( COOP_SERVER_RECORD );
		msg.WriteData( record->data, record->size );
		networkSystem->ServerSendReliableMessage( clientNum, msg );
		bytesSent[ clientNum ] += record->size;
	}
}

/*
====================
idCoop::ClientBegin
====================
*/
void idCoop::ClientBegin( int clientNum ) {
	if ( !IsServer() || clientNum == gameLocal.localClientNum ) {
		return;
	}
	sentSequence[ clientNum ] = 0;
	joinSequence[ clientNum ] = nextSequence;
	bytesSent[ clientNum ] = 0;
	bytesAcked[ clientNum ] = 0;
	firstInSnapshot[ clientNum ] = 0;

	// what is left of the level
	idBitMsg	msg;
	byte		msgBuf[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( msgBuf, sizeof( msgBuf ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_COOP );
	msg.WriteByte( COOP_SERVER_LEVEL );
	msg.WriteInt( mapChecksum );
	msg.WriteInt( mapSpawnIds.Num() );
	for ( int i = MAX_CLIENTS; i < mapSpawnIds.Num(); i++ ) {
		msg.WriteBits( mapSpawnIds[ i ] != -1 && gameLocal.entities[ i ] && gameLocal.spawnIds[ i ] == mapSpawnIds[ i ], 1 );
	}
	networkSystem->ServerSendReliableMessage( clientNum, msg );

	// the clearances for doors belong to the level, so no inventory brings them along
	idPlayer *begun = GetPlayer( clientNum );
	for ( int i = 0; begun && i < gameLocal.numClients; i++ ) {
		const idPlayer *other = GetPlayer( i );
		for ( int j = 0; other && other != begun && j < other->inventory.pdaSecurity.Num(); j++ ) {
			begun->inventory.pdaSecurity.AddUnique( other->inventory.pdaSecurity[ j ] );
		}
	}

	SendInventory( clientNum );
	// a level can give the first PDA while the player spawns, which opens it. Their computer never heard of that.
	if ( begun ) {
		begun->objectiveSystemOpen = false;
	}
	// objectives are not in the inventory that comes from the last level
	for ( int i = 0; begun && !begun->inventory.objectiveNames.Num() && i < gameLocal.numClients; i++ ) {
		const idPlayer *other = GetPlayer( i );
		if ( other && other != begun && other->inventory.objectiveNames.Num() ) {
			for ( int j = 0; j < other->inventory.objectiveNames.Num(); j++ ) {
				const idObjectiveInfo &info = other->inventory.objectiveNames[ j ];
				const idStr copy[ 3 ] = { info.title, info.text, info.screenshot };
				ShareWith( begun, COOP_CALL_GIVE_OBJECTIVE, copy, NULL );
			}
			break;
		}
	}
	Message( va( "%s joined.", gameLocal.userInfo[ clientNum ].GetString( "ui_name", "A marine" ) ) );
}

/*
====================
idCoop::ClientReadLevel
====================
*/
void idCoop::ClientReadLevel( const idBitMsg &msg ) {
	const int checksum = msg.ReadInt();
	const int num = msg.ReadInt();
	if ( checksum != mapChecksum || num != mapSpawnIds.Num() ) {
		common->Warning( "co-op: this level is not the same as the host's (%d entities, the host has %d). Do both have the same mods and packs?",
			mapSpawnIds.Num(), num );
	}
	if ( num < 0 || num > MAX_GENTITIES ) {
		return;
	}
	for ( int i = MAX_CLIENTS; i < num; i++ ) {
		// 0, not "anything but 1": a cut message reads as -1
		if ( msg.ReadBits( 1 ) == 0 && i < mapSpawnIds.Num() && i != ENTITYNUM_WORLD && gameLocal.entities[ i ] && !IsLocal( gameLocal.entities[ i ] ) ) {
			delete gameLocal.entities[ i ];
		}
	}
}

/*
====================
idCoop::ClientLeft
====================
*/
void idCoop::ClientLeft( int clientNum ) {
	if ( !IsServer() || clientNum < 0 || clientNum >= CLIENTS ) {
		return;
	}
	hasCarried[ clientNum ] = false;
	for ( int i = records.Num() - 1; i >= 0; i-- ) {
		if ( records[ i ]->client == clientNum ) {
			delete records[ i ];
			records.RemoveIndex( i );
		}
	}
	Message( va( "%s left.", gameLocal.userInfo[ clientNum ].GetString( "ui_name", "A marine" ) ) );
}

/*
====================
idCoop::SendInventory

	Everything a player owns, as RestoreInventory reads it. Ammo and weapons are in every snapshot, the rest only changes
	through Share.
====================
*/
void idCoop::SendInventory( int clientNum ) {
	idPlayer *player = GetPlayer( clientNum );
	if ( !player || !IsRemote( player ) ) {
		return;
	}
	idDict dict;
	player->inventory.GetPersistantData( dict );
	for ( int i = 0; i < player->inventory.pdaSecurity.Num(); i++ ) {
		dict.Set( va( "clearance_%d", i ), player->inventory.pdaSecurity[ i ] );
	}

	idBitMsg msg;
	coopRecord_t *record = NULL;
	for ( int i = 0; i <= dict.GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = i < dict.GetNumKeyVals() ? dict.GetKeyVal( i ) : NULL;
		if ( kv && kv->GetKey().Length() + kv->GetValue().Length() > 900 ) {
			continue;
		}
		if ( record && ( !kv || msg.GetSize() + kv->GetKey().Length() + kv->GetValue().Length() + 8 > ( int )sizeof( record->data ) ) ) {
			msg.WriteString( "" );
			msg.WriteByte( kv == NULL );		// that was all
			EndRecord( record, msg );
			record = NULL;
		}
		if ( !kv ) {
			break;
		}
		if ( !record ) {
			record = NewRecord( COOP_RECORD_INVENTORY, msg, "", clientNum );
		}
		msg.WriteString( kv->GetKey() );
		msg.WriteString( kv->GetValue() );
	}
}

/*
====================
idCoop::ServerReadMessage
====================
*/
void idCoop::ServerReadMessage( int clientNum, const idBitMsg &msg ) {
	idPlayer *player = GetPlayer( clientNum );
	if ( !IsServer() || !player ) {
		return;
	}
	switch ( msg.ReadByte() ) {
		case COOP_CLIENT_ACK: {
			// a wrong number only hurts the client that sends it, but it must not flood its channel
			const int bytes = msg.ReadInt();
			if ( bytes > bytesAcked[ clientNum ] && bytes <= bytesSent[ clientNum ] ) {
				bytesAcked[ clientNum ] = bytes;
			}
			break;
		}
		case COOP_CLIENT_PDA:
			player->objectiveSystemOpen = msg.ReadBits( 1 ) == 1;
			break;
		case COOP_CLIENT_REGROUP:
			Regroup( player );
			break;
		default:
			common->DPrintf( "client %d: unknown co-op message\n", clientNum );
			break;
	}
}

/*
====================
idCoop::ClientReadMessage
====================
*/
void idCoop::ClientReadMessage( const idBitMsg &msg ) {
	if ( !IsClient() ) {
		return;
	}
	switch ( msg.ReadByte() ) {
		case COOP_SERVER_LEVEL:
			ClientReadLevel( msg );
			break;
		case COOP_SERVER_RECORD:
			bytesReceived += msg.GetRemaingData();
			ClientReadRecord( msg );
			break;
		default:
			common->DPrintf( "unknown co-op message from the server\n" );
			break;
	}
}

/*
====================
idCoop::ClientReadRecord
====================
*/
void idCoop::ClientReadRecord( const idBitMsg &msg ) {
	char	text[ 3 ][ MAX_STRING_CHARS ];
	const int type = msg.ReadByte();
	idPlayer *player = GetPlayer( gameLocal.localClientNum );

	if ( g_coopDebug.GetBool() ) {
		gameLocal.Printf( "co-op record %d\n", type );
	}

	switch ( type ) {
		case COOP_RECORD_SPAWNARGS: {
			const int spawnId = msg.ReadBits( 32 );
			idDict args;
			for ( int i = 0; i < 256; i++ ) {
				msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
				if ( !text[ 0 ][ 0 ] ) {
					break;
				}
				msg.ReadString( text[ 1 ], sizeof( text[ 1 ] ) );
				args.Set( text[ 0 ], text[ 1 ] );
			}
			// for entities that come and go before they are ever seen
			if ( spawnArgsFor.Num() > 1024 ) {
				spawnArgsFor.Clear();
			}
			spawnArgsFor.Set( va( "%d", spawnId ), args );
			break;
		}
		case COOP_RECORD_MODEL: {
			idEntity *ent = FindSpawnId( msg.ReadBits( 32 ) );
			msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
			if ( ent ) {
				ent->SetModel( text[ 0 ] );
			}
			break;
		}
		case COOP_RECORD_GUIPARM: {
			idEntity *ent = FindSpawnId( msg.ReadBits( 32 ) );
			msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
			msg.ReadString( text[ 1 ], sizeof( text[ 1 ] ) );
			if ( ent && text[ 0 ][ 0 ] ) {
				ent->Event_SetGuiParm( text[ 0 ], text[ 1 ] );
			}
			break;
		}
		case COOP_RECORD_GUITRIGGER: {
			idEntity *ent = FindSpawnId( msg.ReadBits( 32 ) );
			const int time = msg.ReadInt();
			for ( int i = 0; ent && i < MAX_RENDERENTITY_GUI; i++ ) {
				if ( ent->renderEntity.gui[ i ] ) {
					ent->renderEntity.gui[ i ]->Trigger( idMath::ClampInt( 0, gameLocal.time, time ) );
				}
			}
			break;
		}
		case COOP_RECORD_GUICLICK: {
			idEntity *ent = FindSpawnId( msg.ReadBits( 32 ) );
			const int index = msg.ReadBits( 2 );
			const float x = FiniteFloat( msg.ReadFloat(), 640.0f );
			const float y = FiniteFloat( msg.ReadFloat(), 480.0f );
			const bool down = msg.ReadBits( 1 ) == 1;
			if ( ent && index >= 0 && index < MAX_RENDERENTITY_GUI && ent->renderEntity.gui[ index ] ) {
				// the commands of the screen are the server's business
				idUserInterface *gui = ent->renderEntity.gui[ index ];
				sysEvent_t ev = sys->GenerateMouseMoveEvent( -2000, -2000 );
				gui->HandleEvent( &ev, gameLocal.time );
				ev = sys->GenerateMouseMoveEvent( idMath::Ftoi( x ), idMath::Ftoi( y ) );
				gui->HandleEvent( &ev, gameLocal.time );
				ev = sys->GenerateMouseButtonEvent( 1, down );
				gui->HandleEvent( &ev, gameLocal.time );
				ent->UpdateVisuals();
			}
			break;
		}
		case COOP_RECORD_FADE: {
			idVec4 color;
			for ( int i = 0; i < 4; i++ ) {
				color[ i ] = FiniteFloat( msg.ReadFloat(), 1.0f );
			}
			const int msec = msg.ReadInt();
			if ( player ) {
				player->playerView.Fade( color, idMath::ClampInt( 0, 60000, msec ) );
			}
			break;
		}
		case COOP_RECORD_MUSIC:
			msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
			gameSoundWorld->PlayShaderDirectly( text[ 0 ] );
			break;
		case COOP_RECORD_CALL: {
			const int call = msg.ReadByte();
			for ( int i = 0; i < 3; i++ ) {
				msg.ReadString( text[ i ], sizeof( text[ i ] ) );
			}
			idDict dict;
			const bool hasDict = msg.ReadBits( 1 ) == 1;
			if ( hasDict ) {
				msg.ReadDeltaDict( dict, NULL );
			}
			if ( player ) {
				applying = true;
				ApplyCall( player, call, text[ 0 ], text[ 1 ], text[ 2 ], hasDict ? &dict : NULL );
				applying = false;
			}
			break;
		}
		case COOP_RECORD_INVENTORY: {
			for ( int i = 0; i < 1024; i++ ) {
				msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
				if ( !text[ 0 ][ 0 ] ) {
					break;
				}
				msg.ReadString( text[ 1 ], sizeof( text[ 1 ] ) );
				inventory.Set( text[ 0 ], text[ 1 ] );
			}
			if ( msg.ReadByte() == 1 ) {
				// these are used as sizes
				static const char *counts[] = { "items", "pdas", "videos", "emails", "pdasecurity", "levelTriggers", "objectives", NULL };
				for ( int i = 0; counts[ i ]; i++ ) {
					if ( inventory.FindKey( counts[ i ] ) ) {
						inventory.SetInt( counts[ i ], idMath::ClampInt( 0, i == 0 ? MAX_CARRIED_ITEMS : 256, inventory.GetInt( counts[ i ] ) ) );
					}
				}
				if ( player ) {
					player->inventory.RestoreInventory( player, inventory );
					for ( int i = 0; i < 256 && inventory.FindKey( va( "clearance_%d", i ) ); i++ ) {
						player->inventory.pdaSecurity.AddUnique( inventory.GetString( va( "clearance_%d", i ) ) );
					}
				}
				inventory.Clear();
			}
			break;
		}
		case COOP_RECORD_MESSAGE:
			msg.ReadString( text[ 0 ], sizeof( text[ 0 ] ) );
			gameLocal.mpGame.AddChatLine( "%s\n", text[ 0 ] );
			break;
		default:
			common->DPrintf( "unknown co-op record %d\n", type );
			break;
	}
}

/*
====================
idCoop::HasGui
====================
*/
bool idCoop::HasGui( const idEntity *ent ) {
	for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
		if ( ent->renderEntity.gui[ i ] ) {
			return true;
		}
	}
	return false;
}

/*
====================
idCoop::GuiTrigger

	The time goes along: for somebody who joins later, a film on a screen is already halfway through.
====================
*/
void idCoop::GuiTrigger( const idEntity *ent ) {
	if ( !IsServer() || !ready || !HasGui( ent ) ) {
		return;
	}
	idBitMsg msg;
	const int spawnId = gameLocal.GetSpawnId( ent );
	coopRecord_t *record = NewRecord( COOP_RECORD_GUITRIGGER, msg, va( "%d trigger", spawnId ) );
	msg.WriteBits( spawnId, 32 );
	msg.WriteInt( gameLocal.time );
	EndRecord( record, msg );
}

/*
====================
idCoop::GuiParm
====================
*/
void idCoop::GuiParm( const idEntity *ent, const char *key, const char *value ) {
	// what is set while the level loads, every client sets as well
	if ( !IsServer() || !ready || !HasGui( ent ) ) {
		return;
	}
	idBitMsg msg;
	const int spawnId = gameLocal.GetSpawnId( ent );
	coopRecord_t *record = NewRecord( COOP_RECORD_GUIPARM, msg, va( "%d gui %s", spawnId, key ) );
	msg.WriteBits( spawnId, 32 );
	msg.WriteString( key, MAX_STRING );
	msg.WriteString( value, 700 );
	EndRecord( record, msg );
}

/*
====================
idCoop::GuiClick
====================
*/
void idCoop::GuiClick( const idPlayer *player, const idEntity *ent, idUserInterface *gui, bool down ) {
	if ( !IsServer() || !ent ) {
		return;
	}
	int index;
	for ( index = 0; index < MAX_RENDERENTITY_GUI; index++ ) {
		if ( ent->renderEntity.gui[ index ] == gui ) {
			break;
		}
	}
	if ( index == MAX_RENDERENTITY_GUI ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		const idPlayer *other = GetPlayer( i );
		if ( !other || other == player || !IsRemote( other ) ) {
			continue;
		}
		idBitMsg msg;
		coopRecord_t *record = NewRecord( COOP_RECORD_GUICLICK, msg, "", i );
		msg.WriteBits( gameLocal.GetSpawnId( ent ), 32 );
		msg.WriteBits( index, 2 );
		msg.WriteFloat( gui->CursorX() );
		msg.WriteFloat( gui->CursorY() );
		msg.WriteBits( down, 1 );
		EndRecord( record, msg );
	}
}

/*
====================
idCoop::Fade
====================
*/
void idCoop::Fade( const idVec4 &color, int msec ) {
	if ( !IsServer() ) {
		return;
	}
	idBitMsg msg;
	coopRecord_t *record = NewRecord( COOP_RECORD_FADE, msg, "" );
	for ( int i = 0; i < 4; i++ ) {
		msg.WriteFloat( color[ i ] );
	}
	msg.WriteInt( msec );
	EndRecord( record, msg );
}

/*
====================
idCoop::Music
====================
*/
void idCoop::Music( const char *name ) {
	if ( !IsServer() ) {
		return;
	}
	idBitMsg msg;
	coopRecord_t *record = NewRecord( COOP_RECORD_MUSIC, msg, "music" );
	msg.WriteString( name, MAX_STRING );
	EndRecord( record, msg );
}

/*
====================
idCoop::Message
====================
*/
void idCoop::Message( const char *text ) {
	if ( !IsServer() ) {
		return;
	}
	gameLocal.mpGame.AddChatLine( "%s\n", text );
	idBitMsg msg;
	coopRecord_t *record = NewRecord( COOP_RECORD_MESSAGE, msg, "" );
	msg.WriteString( text, MAX_STRING );
	EndRecord( record, msg );
}

/*
===============================================================================

	Players

===============================================================================
*/

/*
====================
idCoop::ShareWith

	One player gets it, on the server and on their own computer.
====================
*/
void idCoop::ShareWith( idPlayer *other, coopCall_t call, const idStr copy[ 3 ], idDict *inv ) {
	// the record goes first: what happens here can lead to another one, a first PDA opens
	if ( IsRemote( other ) ) {
		idBitMsg msg;
		coopRecord_t *record = NewRecord( COOP_RECORD_CALL, msg, "", other->entityNumber );
		msg.WriteByte( call );
		msg.WriteString( copy[ 0 ], MAX_STRING );
		msg.WriteString( copy[ 1 ], call == COOP_CALL_REMOVE_ITEM ? MAX_STRING : 400 );
		msg.WriteString( copy[ 2 ], 128 );
		int size = 0;
		for ( int j = 0; inv && j < inv->GetNumKeyVals(); j++ ) {
			size += inv->GetKeyVal( j )->GetKey().Length() + inv->GetKeyVal( j )->GetValue().Length() + 2;
		}
		const bool fits = inv && msg.GetSize() + size + 16 < ( int )sizeof( record->data );
		msg.WriteBits( fits, 1 );
		if ( fits ) {
			msg.WriteDeltaDict( *inv, NULL );
		}
		EndRecord( record, msg );
	}
	const bool wasApplying = applying;
	applying = true;
	ApplyCall( other, call, copy[ 0 ], copy[ 1 ], copy[ 2 ], inv );
	applying = wasApplying;
}

/*
====================
idCoop::Share

	The campaign gives "the player" a PDA, a key or an objective. Here everybody gets it: two players can't open a door
	whose key went out of the game with a third.
====================
*/
bool idCoop::Share( idPlayer *player, coopCall_t call, const char *text, const char *text2, const char *text3, const idDict *dict ) {
	if ( !gameLocal.isCoop || ( applying && call != COOP_CALL_SET_PDA ) ) {
		return false;
	}
	if ( gameLocal.isClient ) {
		return true;		// the server will say so
	}
	if ( gameLocal.GameState() == GAMESTATE_STARTUP || !text ) {
		return false;
	}
	// the caller's strings may belong to something the call deletes
	const idStr copy[ 3 ] = { text, text2, text3 };
	idDict inv;
	if ( dict ) {
		for ( const idKeyValue *kv = dict->MatchPrefix( "inv_" ); kv != NULL; kv = dict->MatchPrefix( "inv_", kv ) ) {
			inv.Set( kv->GetKey(), kv->GetValue() );
		}
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *other = GetPlayer( i );
		if ( !other || ( call == COOP_CALL_SET_PDA && other != player ) ) {
			continue;
		}
		ShareWith( other, call, copy, dict ? &inv : NULL );
	}
	return true;
}

/*
====================
idCoop::ApplyCall

	The same on the server and on the computer of the player.
====================
*/
void idCoop::ApplyCall( idPlayer *player, int call, const char *text, const char *text2, const char *text3, const idDict *dict ) {
	idDict item;
	if ( dict ) {
		item = *dict;
	}
	switch ( call ) {
		case COOP_CALL_GIVE_VIDEO:
			player->GiveVideo( text, dict ? &item : NULL );
			break;
		case COOP_CALL_GIVE_SECURITY:
			player->GiveSecurity( text );
			break;
		case COOP_CALL_GIVE_EMAIL:
			player->GiveEmail( text );
			break;
		case COOP_CALL_GIVE_PDA:
			player->GivePDA( text, dict ? &item : NULL );
			break;
		case COOP_CALL_GIVE_ITEM:
			if ( dict && player->inventory.items.Num() < MAX_CARRIED_ITEMS && !player->FindInventoryItem( item.GetString( "inv_name" ) ) ) {
				player->GiveInventoryItem( &item );
			}
			break;
		case COOP_CALL_REMOVE_ITEM:
			player->RemoveInventoryItem( text );
			break;
		case COOP_CALL_GIVE_OBJECTIVE:
		case COOP_CALL_COMPLETE_OBJECTIVE:
			if ( player->hud ) {
				player->hud->SetStateString( "objective", call == COOP_CALL_GIVE_OBJECTIVE ? "1" : "2" );
				player->hud->SetStateString( "objectivetitle", text );
				player->hud->SetStateString( "objectivetext", text2 );
				if ( call == COOP_CALL_GIVE_OBJECTIVE ) {
					player->hud->SetStateString( "screenshot", text3 );
				}
			}
			if ( call == COOP_CALL_GIVE_OBJECTIVE ) {
				player->GiveObjective( text, text2, text3 );
			} else {
				player->CompleteObjective( text );
			}
			break;
		case COOP_CALL_HIDE_OBJECTIVE:
			player->HideObjective();
			break;
		case COOP_CALL_SHOW_TIP:
			player->ShowTip( text, text2, text3[ 0 ] == '1' );
			break;
		case COOP_CALL_HIDE_TIP:
			player->HideTip();
			break;
		case COOP_CALL_INFLUENCE_LEVEL:
			player->SetInfluenceLevel( idMath::ClampInt( INFLUENCE_NONE, INFLUENCE_LEVEL3, atoi( text ) ) );
			break;
		case COOP_CALL_INFLUENCE_VIEW: {
			float radius = 0.0f;
			int num = ENTITYNUM_NONE;
			sscanf( text3, "%f %d", &radius, &num );
			idEntity *ent = num >= 0 && num < MAX_GENTITIES ? gameLocal.entities[ num ] : NULL;
			player->SetInfluenceView( text, text2, ent ? FiniteFloat( radius ) : 0.0f, ent );
			break;
		}
		case COOP_CALL_SET_PDA:
			if ( player->objectiveSystemOpen != ( text[ 0 ] == '1' ) ) {	// pain closes it, too
				player->TogglePDA();
			}
			break;
		default:
			break;
	}
}

/*
====================
idCoop::ShareWeapons
====================
*/
void idCoop::ShareWeapons( idPlayer *finder, const idDict &item ) {
	if ( !IsServer() || !g_coopShareWeapons.GetBool() ) {
		return;
	}
	const idKeyValue *kv = item.MatchPrefix( "inv_weapon" );
	for ( int i = 0; kv && i < gameLocal.numClients; i++ ) {
		idPlayer *other = GetPlayer( i );
		if ( !other || other == finder ) {
			continue;
		}
		const int before = other->inventory.weapons;
		other->Give( kv->GetKey().c_str() + 4, kv->GetValue() );
		// an empty gun is no gift, but every further one only means ammunition, which belongs to the finder
		if ( other->inventory.weapons != before ) {
			for ( const idKeyValue *ammo = item.MatchPrefix( "inv_ammo" ); ammo; ammo = item.MatchPrefix( "inv_ammo", ammo ) ) {
				other->Give( ammo->GetKey().c_str() + 4, ammo->GetValue() );
			}
		}
	}
}

/*
====================
idCoop::PDAToggled

	The PDA is a screen on the player's own computer. The server has to know that the player stands still.
====================
*/
void idCoop::PDAToggled( idPlayer *player ) {
	if ( !IsClient() || player->entityNumber != gameLocal.localClientNum ) {
		return;
	}
	idBitMsg	msg;
	byte		msgBuf[ 16 ];
	msg.Init( msgBuf, sizeof( msgBuf ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_COOP );
	msg.WriteByte( COOP_CLIENT_PDA );
	msg.WriteBits( player->objectiveSystemOpen, 1 );
	networkSystem->ClientSendReliableMessage( msg );
}

/*
====================
idCoop::AllowsDamage
====================
*/
bool idCoop::AllowsDamage( const idEntity *victim, const idEntity *attacker ) const {
	return !gameLocal.isCoop || g_coopFriendlyFire.GetBool() || !attacker || victim == attacker || !attacker->IsType( idPlayer::Type );
}

/*
====================
idCoop::BesidePlayer

	Players don't block each other, but nobody wants to look out of somebody else's head. The first place next to the other
	player with a floor and nothing in between, their own place if there is none.
====================
*/
idVec3 idCoop::BesidePlayer( const idPlayer *player, const idPlayer *other ) const {
	static const float	DISTANCE = 40.0f;
	static const float	STEP = 24.0f;		// up or down, as on stairs
	static const float	turns[] = { 90.0f, -90.0f, 180.0f, 135.0f, -135.0f, 45.0f, -45.0f, 0.0f };

	const idVec3 origin = other->GetPhysics()->GetOrigin() + idVec3( 0.0f, 0.0f, CM_CLIP_EPSILON );
	const idBounds bounds = other->GetPhysics()->GetBounds();
	for ( int i = 0; i < ( int )( sizeof( turns ) / sizeof( turns[ 0 ] ) ); i++ ) {
		const idVec3 raised = origin + idVec3( 0.0f, 0.0f, STEP );
		const idVec3 side = raised + idAngles( 0.0f, other->viewAngles.yaw + turns[ i ], 0.0f ).ToForward() * DISTANCE;
		trace_t tr;
		gameLocal.clip.TraceBounds( tr, origin, raised, bounds, MASK_PLAYERSOLID, other );
		if ( tr.fraction < 1.0f ) {
			break;
		}
		gameLocal.clip.TraceBounds( tr, raised, side, bounds, MASK_PLAYERSOLID, other );
		if ( tr.fraction < 1.0f ) {
			continue;
		}
		gameLocal.clip.TraceBounds( tr, side, side - idVec3( 0.0f, 0.0f, 2.0f * STEP ), bounds, MASK_PLAYERSOLID, other );
		if ( tr.fraction > 0.0f && tr.fraction < 1.0f ) {
			bool taken = false;
			for ( int j = 0; j < gameLocal.numClients; j++ ) {
				const idPlayer *third = GetPlayer( j );
				taken |= third && third != player && third != other && ( third->GetPhysics()->GetOrigin() - tr.endpos ).LengthSqr() < Square( DISTANCE * 0.5f );
			}
			if ( !taken ) {
				return tr.endpos + idVec3( 0.0f, 0.0f, CM_CLIP_EPSILON );
			}
		}
	}
	return origin;
}

/*
====================
idCoop::SpawnNear

	Next to somebody who is alive; players walk through each other, so there is always room. Only the first one takes the
	level's start and sets off what is waiting there.
====================
*/
bool idCoop::SpawnNear( idPlayer *player, idVec3 &origin, idAngles &angles ) {
	if ( !IsServer() ) {
		return false;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *other = GetPlayer( i );
		if ( other && other != player && other->health > 0 && !other->noclip ) {
			origin = BesidePlayer( player, other );
			angles = idAngles( 0.0f, other->viewAngles.yaw, 0.0f );
			return true;
		}
	}
	if ( hasSafeOrigin ) {
		origin = safeOrigin;
		angles = safeAngles;
		return true;
	}
	return false;
}

/*
====================
idCoop::IsSharedKey

	Of idInventory::GetPersistantData: what all players have together.
====================
*/
bool idCoop::IsSharedKey( const char *key ) {
	static const char *shared[] = { "item", "pda_", "video", "email", "levelTrigger", NULL };
	for ( int i = 0; shared[ i ]; i++ ) {
		if ( idStr::Icmpn( key, shared[ i ], idStr::Length( shared[ i ] ) ) == 0 ) {
			return true;
		}
	}
	return !idStr::Icmp( key, "pdas" ) || !idStr::Icmp( key, "weapon_bits" );
}

/*
====================
idCoop::Free

	The game library goes away. Its strings do so before this object.
====================
*/
void idCoop::Free( void ) {
	Shutdown();
	saved.Clear();
	for ( int i = 0; i < CLIENTS; i++ ) {
		carried[ i ].Clear();
		hasCarried[ i ] = false;
	}
}

/*
====================
idCoop::BeforeSpawn

	What a player starts with: what they had in the last level, else what the saved game says about them, else the same
	as the others.
====================
*/
void idCoop::BeforeSpawn( int clientNum ) {
	if ( !IsServer() || clientNum < 0 || clientNum >= CLIENTS ) {
		return;
	}
	idDict own;
	if ( hasCarried[ clientNum ] ) {
		own = carried[ clientNum ];
	} else {
		const char *name = gameLocal.userInfo[ clientNum ].GetString( "ui_name" );
		for ( int i = 0; i < saved.Num(); i++ ) {
			if ( saved[ i ].name.Icmp( name ) == 0 ) {
				own = saved[ i ].info;
				break;
			}
		}
	}

	idDict &info = gameLocal.persistentPlayerInfo[ clientNum ];
	info.Clear();
	idPlayer *first = FirstPlayer();
	if ( first && first->entityNumber != clientNum ) {
		// keys, PDAs and objectives belong to all, also those that were found while this player's computer still loaded
		first->inventory.GetPersistantData( info );
		info.SetInt( "health", 100 );
		info.SetInt( "current_weapon", first->currentWeapon );
		info.SetInt( "weapon_bits", info.GetInt( "weapon_bits" ) | own.GetInt( "weapon_bits" ) );
		for ( int i = 0; i < own.GetNumKeyVals(); i++ ) {
			const idKeyValue *kv = own.GetKeyVal( i );
			if ( !IsSharedKey( kv->GetKey() ) ) {
				info.Set( kv->GetKey(), kv->GetValue() );
			}
		}
	} else if ( own.GetNumKeyVals() ) {
		info = own;
	} else if ( saved.Num() ) {
		info = saved[ 0 ].info;
	}
}

/*
====================
idCoop::Died
====================
*/
void idCoop::Died( idPlayer *player ) {
	if ( !IsServer() ) {
		return;
	}
	Message( va( "%s died.", gameLocal.userInfo[ player->entityNumber ].GetString( "ui_name", "A marine" ) ) );
}

/*
====================
idCoop::Respawn

	Back with everything they had. The level goes on as it is, there is no saved game to go back to.
====================
*/
void idCoop::Respawn( idPlayer *player ) {
	player->SavePersistantInfo();		// now, because the others may have found something in the meantime
	idDict &info = gameLocal.persistentPlayerInfo[ player->entityNumber ];
	info.SetInt( "health", 100 );
	info.SetInt( "armor", Max( info.GetInt( "armor" ), 25 ) );
	// what everybody starts the campaign with may have been taken away since, as in hell
	info.Set( "weapon", "weapon_fists" );
	info.Set( "weapon_nightmare", "weapon_fists" );
	player->SpawnFromSpawnSpot();
	player->physicsObj.SetContents( CONTENTS_BODY );
	player->physicsObj.SetMovementType( PM_NORMAL );
}

/*
====================
idCoop::Regroup

	For whoever is behind a door that won't open again.
====================
*/
void idCoop::Regroup( idPlayer *player ) {
	if ( !IsServer() || player->health <= 0 || gameLocal.inCinematic ) {
		return;
	}
	idPlayer *best = NULL;
	float bestDistance = 0.0f;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *other = GetPlayer( i );
		if ( !other || other == player || other->health <= 0 ) {
			continue;
		}
		const float distance = ( other->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthSqr();
		if ( !best || distance < bestDistance ) {
			best = other;
			bestDistance = distance;
		}
	}
	if ( !best ) {
		return;
	}
	player->Unbind();
	player->SetOrigin( BesidePlayer( player, best ) );
	player->SetViewAngles( idAngles( 0.0f, best->viewAngles.yaw, 0.0f ) );
	player->physicsObj.SetLinearVelocity( vec3_origin );
}

/*
====================
idCoop::CinematicChanged

	A cutscene moves the player who started it. The others must not stay behind on the wrong side of it.
====================
*/
void idCoop::CinematicChanged( bool begins ) {
	if ( !IsServer() ) {
		return;
	}
	if ( begins ) {
		for ( int i = 0; i < gameLocal.numClients; i++ ) {
			idPlayer *player = GetPlayer( i );
			if ( player && player->health <= 0 ) {
				Respawn( player );
			}
		}
		return;
	}
	gatherTime = gameLocal.time + 1;
}

/*
====================
idCoop::RunFrame
====================
*/
void idCoop::RunFrame( void ) {
	if ( !IsServer() ) {
		return;
	}

	bool alive = false;
	idPlayer *first = FirstPlayer();
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *player = GetPlayer( i );
		if ( !player ) {
			continue;
		}
		if ( player->health > 0 ) {
			alive = true;
			if ( gameLocal.time >= nextSafeTime && player->physicsObj.HasGroundContacts() && !player->GetBindMaster() && !gameLocal.inCinematic ) {
				safeOrigin = player->GetPhysics()->GetOrigin();
				safeAngles = idAngles( 0.0f, player->viewAngles.yaw, 0.0f );
				hasSafeOrigin = true;
				nextSafeTime = gameLocal.time + 1000;
			}
		} else if ( player->forceRespawn && !changingLevel ) {
			Respawn( player );
		}
		// the way of the level leads on from where the cutscene left the first player
		if ( gatherTime && gameLocal.time > gatherTime && !gameLocal.inCinematic && first && player != first && player->health > 0 && first->health > 0 &&
				( player->GetPhysics()->GetOrigin() - first->GetPhysics()->GetOrigin() ).LengthSqr() > Square( GATHER_DISTANCE ) ) {
			player->Unbind();
			player->SetOrigin( BesidePlayer( player, first ) );
			player->SetViewAngles( idAngles( 0.0f, first->viewAngles.yaw, 0.0f ) );
		}
	}
	if ( gatherTime && gameLocal.time > gatherTime && !gameLocal.inCinematic ) {
		gatherTime = 0;
	}
	if ( !alive && first && first->health <= 0 ) {
		nextSafeTime = 0;
	}

	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		const idPlayer *player = GetPlayer( i );
		if ( player && IsRemote( player ) ) {
			SendRecords( i );
		}
	}
	// what happened once and has reached everybody
	for ( int i = records.Num() - 1; i >= 0; i-- ) {
		if ( records[ i ]->key.Length() ) {
			continue;
		}
		bool needed = false;
		for ( int j = 0; j < gameLocal.numClients && !needed; j++ ) {
			const idPlayer *player = GetPlayer( j );
			needed = player && IsRemote( player ) && ( records[ i ]->client < 0 || records[ i ]->client == j ) && records[ i ]->sequence >= sentSequence[ j ];
		}
		if ( !needed ) {
			delete records[ i ];
			records.RemoveIndex( i );
		}
	}

	// the campaign asks the session for the next level; with several players the server has to change it
	if ( gameLocal.sessionCommand.Length() ) {
		idCmdArgs args( gameLocal.sessionCommand, false );
		if ( ( !idStr::Icmp( args.Argv( 0 ), "map" ) || !idStr::Icmp( args.Argv( 0 ), "devmap" ) ) && args.Argc() > 1 ) {
			ChangeLevel( args.Argv( 1 ) );
		} else if ( !idStr::Icmp( args.Argv( 0 ), "disconnect" ) ) {
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "disconnect\n" );
		}
		gameLocal.sessionCommand = "";
	}
}

/*
===============================================================================

	Levels and progress

===============================================================================
*/

/*
====================
idCoop::ChangeLevel
====================
*/
void idCoop::ChangeLevel( const char *map ) {
	if ( changingLevel ) {
		return;
	}
	changingLevel = true;
	common->Printf( "co-op: next level %s\n", map );
	saved.Clear();
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer *player = GetPlayer( i );
		if ( !player ) {
			continue;
		}
		player->SavePersistantInfo();
		idDict &info = gameLocal.persistentPlayerInfo[ i ];
		info.SetInt( "health", Max( info.GetInt( "health" ), 25 ) );
		carried[ i ] = info;
		hasCarried[ i ] = true;
		savedPlayer_t &save = saved.Alloc();
		save.name = gameLocal.userInfo[ i ].GetString( "ui_name" );
		save.info = info;
	}
	SaveProgress( map );
	cvarSystem->SetCVarString( "si_map", map );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "nextMap\n" );
}

/*
====================
idCoop::SaveProgress
====================
*/
void idCoop::SaveProgress( const char *map ) {
	idFile *f = fileSystem->OpenFileWrite( COOP_PROGRESS_FILE );
	if ( !f ) {
		common->Warning( "co-op: couldn't write %s", COOP_PROGRESS_FILE );
		return;
	}
	f->WriteInt( COOP_PROGRESS_VERSION );
	f->WriteString( map );
	f->WriteInt( g_skill.GetInteger() );
	f->WriteInt( saved.Num() );
	for ( int i = 0; i < saved.Num(); i++ ) {
		f->WriteString( saved[ i ].name );
		saved[ i ].info.WriteToFileHandle( f );
	}
	fileSystem->CloseFile( f );
}

/*
====================
idCoop::LoadProgress
====================
*/
bool idCoop::LoadProgress( idStr &map ) {
	int version = 0, skill = 0, num = 0;

	saved.Clear();
	idFile *f = fileSystem->OpenFileRead( COOP_PROGRESS_FILE );
	if ( !f ) {
		return false;
	}
	f->ReadInt( version );
	if ( version == COOP_PROGRESS_VERSION ) {
		f->ReadString( map );
		f->ReadInt( skill );
		f->ReadInt( num );
		for ( int i = 0; i < num && i < CLIENTS; i++ ) {
			savedPlayer_t &save = saved.Alloc();
			f->ReadString( save.name );
			save.info.ReadFromFileHandle( f );
		}
	}
	fileSystem->CloseFile( f );
	if ( !map.Length() ) {
		return false;
	}
	gameLocal.SetSkill( skill );
	return true;
}

/*
====================
idCoop::Host_f
====================
*/
void idCoop::Host_f( const idCmdArgs &args ) {
	idStr map;

	if ( gameLocal.isClient ) {
		common->Printf( "You are in somebody else's game.\n" );
		return;
	}
	coop.saved.Clear();
	memset( coop.hasCarried, 0, sizeof( coop.hasCarried ) );
	if ( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "new" ) == 0 ) {
		map = COOP_FIRST_MAP;
	} else if ( args.Argc() > 1 ) {
		map = args.Argv( 1 );
	} else if ( !coop.LoadProgress( map ) ) {
		map = COOP_FIRST_MAP;
	}
	cvarSystem->SetCVarString( "si_gameType", "Co-op" );
	cvarSystem->SetCVarString( "si_map", map );
	cvarSystem->SetCVarInteger( "si_skill", g_skill.GetInteger() );
	if ( gameLocal.isServer ) {
		cmdSystem->BufferCommandText( CMD_EXEC_INSERT, "nextMap\n" );
	} else {
		cmdSystem->BufferCommandText( CMD_EXEC_INSERT, "spawnServer\n" );
	}
}

/*
====================
idCoop::Regroup_f
====================
*/
void idCoop::Regroup_f( const idCmdArgs &args ) {
	if ( !gameLocal.isCoop ) {
		common->Printf( "Only in a co-op game.\n" );
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg	msg;
		byte		msgBuf[ 16 ];
		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_COOP );
		msg.WriteByte( COOP_CLIENT_REGROUP );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	idPlayer *player = GetPlayer( gameLocal.localClientNum );
	if ( player ) {
		coop.Regroup( player );
		return;
	}
	// a dedicated server has no player of its own, so it calls all of them together
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		player = GetPlayer( i );
		if ( player && player != coop.FirstPlayer() ) {
			coop.Regroup( player );
		}
	}
}

/*
====================
idCoop::Dump_f

	Run it on the server and on a client: what differs between the files is what the client shows wrongly.
====================
*/
void idCoop::Dump_f( const idCmdArgs &args ) {
	idFile *f = fileSystem->OpenFileWrite( args.Argc() > 1 ? args.Argv( 1 ) : "coopdump.txt" );
	if ( !f ) {
		return;
	}
	f->Printf( "time %d camera %d\n", gameLocal.time, gameLocal.GetCamera() ? gameLocal.GetCamera()->entityNumber : -1 );
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		const idPlayer *player = GetPlayer( i );
		if ( player ) {
			const idInventory &inv = player->inventory;
			f->Printf( "player %d weapons %x weapon %d armor %d items %d pdas %d keys %d videos %d emails %d objectives %d spectating %d pda open %d\n", i, inv.weapons,
				player->currentWeapon, inv.armor, inv.items.Num(), inv.pdas.Num(), inv.pdaSecurity.Num(), inv.videos.Num(), inv.emails.Num(), inv.objectiveNames.Num(),
				( int )player->spectating, ( int )player->objectiveSystemOpen );
		}
	}
	for ( int i = 0; i < gameLocal.num_entities; i++ ) {
		idEntity *ent = gameLocal.entities[ i ];
		if ( !ent || coop.IsLocal( ent ) ) {
			continue;
		}
		const idVec3 &origin = ent->GetPhysics()->GetOrigin();
		int anim = 0;
		if ( ent->IsType( idAnimatedEntity::Type ) ) {
			anim = static_cast<const idAnimatedEntity *>( ent )->animator.channels[ ANIMCHANNEL_ALL ][ 0 ].animNum;
		}
		f->Printf( "%d %s sync %d hidden %d health %d anim %d bind %d at %.0f %.0f %.0f %s | def %d think %x\n", i, ent->GetType()->classname, ( int )ent->fl.networkSync,
			( int )ent->fl.hidden, ent->health, anim, ent->bindMaster ? ent->bindMaster->entityNumber : -1, origin.x, origin.y, origin.z, ent->GetName(),
			ent->GetModelDefHandle(), ent->thinkFlags );
	}
	fileSystem->CloseFile( f );
}
