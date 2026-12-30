/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/
#ifndef __GAME_COOP_H__
#define __GAME_COOP_H__

#include "idlib/math/Quat.h"

// The campaign for several players: si_gameType "Co-op".
//
// The server runs the single player game: gameLocal.isMultiplayer stays false, so every rule of the campaign
// (monsters, scripts, PDAs, skill, gore) holds without a word about co-op. gameLocal.isCoop marks what differs.
//
// A client loads the same map and spawns the same entities with the same numbers, but runs no scripts, no
// triggers and no monsters. It is a picture of the server's game:
//
//   snapshots		where things are and what they look like: id's own snapshot code for players, weapons, movers,
//					lights and projectiles, WriteEntity / ReadEntity here for all that id never sent (monsters,
//					animated props, items, whatever scripts hide, move or recolour).
//   records		what has to arrive once and in order (gui texts, spawn arguments, objectives, PDAs, fades, music).
//					They go out as reliable messages, a few at a time, so that a level full of them can't overflow the
//					channel. A record with a key replaces the older one with that key and also reaches later joiners.
//
// To send something new: a value that changes goes into WriteEntity and ReadEntity, in the same order; something
// that happens gets a coopRecord_t and a case in ClientReadRecord. Every value that is read must be range checked,
// it comes from the network (reads past the end of a message return -1).

typedef enum {
	COOP_RECORD_SPAWNARGS,		// what an entity was spawned with beyond its def, sent before its first snapshot
	COOP_RECORD_MODEL,			// an entity got another model
	COOP_RECORD_GUIPARM,		// a script wrote to a screen
	COOP_RECORD_GUITRIGGER,		// a trigger started what a screen shows
	COOP_RECORD_GUICLICK,		// another player used a screen
	COOP_RECORD_FADE,			// the picture fades to a colour
	COOP_RECORD_MUSIC,
	COOP_RECORD_CALL,			// coopCall_t for this player
	COOP_RECORD_INVENTORY,		// the whole inventory, in pieces
	COOP_RECORD_MESSAGE,		// a line of text
	COOP_NUM_RECORDS
} coopRecordType_t;

// what the campaign does to "the player", done to every player instead
typedef enum {
	COOP_CALL_GIVE_VIDEO,
	COOP_CALL_GIVE_SECURITY,
	COOP_CALL_GIVE_EMAIL,
	COOP_CALL_GIVE_PDA,
	COOP_CALL_GIVE_ITEM,		// something to carry, like a key card
	COOP_CALL_REMOVE_ITEM,
	COOP_CALL_GIVE_OBJECTIVE,
	COOP_CALL_COMPLETE_OBJECTIVE,
	COOP_CALL_HIDE_OBJECTIVE,
	COOP_CALL_SHOW_TIP,
	COOP_CALL_HIDE_TIP,
	COOP_CALL_INFLUENCE_LEVEL,	// the visions of hell
	COOP_CALL_INFLUENCE_VIEW,
	COOP_CALL_OPEN_PDA,
	COOP_NUM_CALLS
} coopCall_t;

struct coopRecord_t {
	int						sequence;		// records are sent in this order
	int						client;			// -1 = every player
	idStr					key;			// empty = happens once, later joiners never hear of it
	int						size;
	byte					data[ 1024 ];
};

/*
===============================================================================

	idCoop

===============================================================================
*/

class idCoop {
public:
							idCoop();

	// the level
	void					BeginMap( void );
	void					Shutdown( void );
	void					Free( void );
	static bool				IsSharedKey( const char *key );
	void					MapSpawned( void );			// all map entities are there, no script has run yet
	void					MapPopulated( void );		// the events of time 0 have run
	void					RunFrame( void );			// server, at the end of a game frame
	bool					IsClient( void ) const;		// true if this game is only the picture of the server's
	bool					IsServer( void ) const;
	bool					IsRemote( const idPlayer *player ) const;	// on the server: a player at another computer

	// entities
	void					EntitySpawned( idEntity *ent );
	void					EntityRemoved( idEntity *ent );
	void					ModelChanged( const idEntity *ent, const char *model );
	int						LocalEntityNumber( void );	// client: a number the server won't use. -1 = any will do
	bool					IsLocal( const idEntity *ent ) const;
	bool					RunsScript( const idEntity *ent ) const;
	bool					AllowsFrameCommand( const idEntity *ent, int command ) const;
	static bool				IsCosmeticFrameCommand( int command );
	bool					BroadcastsSound( const idEntity *ent ) const;

	bool					inFrameCommand;				// an animation is calling: every computer does it for itself

	// attachments belong to their body on both sides and are never sent
	void					BeginAttachments( void ) { attaching++; }
	void					EndAttachments( void ) { attaching--; }

	// snapshots
	void					BeginSnapshot( int clientNum );
	bool					InSnapshot( idEntity *ent ) const;	// sent even if no player is near
	bool					SendsEntity( int clientNum, const idEntity *ent, bool known, int snapshotSize );
	void					WriteEntity( const idEntity *ent, idBitMsgDelta &msg ) const;
	void					ReadEntity( idEntity *ent, const idBitMsgDelta &msg );
	void					WriteGameState( idBitMsgDelta &msg ) const;
	void					ReadGameState( const idBitMsgDelta &msg );
	void					AddSpawnArgs( int spawnId, idDict &args );	// client: before an entity is spawned
	bool					HidesStale( idEntity *ent );
	void					EndSnapshot( int clientNum );
	bool					Predicts( const idEntity *ent ) const;
	void					ClientThink( void );

	// messages
	void					ClientBegin( int clientNum );		// server: right after the player was spawned
	void					ClientLeft( int clientNum );
	void					ServerReadMessage( int clientNum, const idBitMsg &msg );
	void					ClientReadMessage( const idBitMsg &msg );
	static bool				HasGui( const idEntity *ent );
	void					GuiTrigger( const idEntity *ent );
	void					GuiParm( const idEntity *ent, const char *key, const char *value );
	void					GuiClick( const idPlayer *player, const idEntity *ent, idUserInterface *gui, bool down );
	void					Fade( const idVec4 &color, int msec );
	void					Music( const char *name );
	void					Message( const char *text );

	// players
							// true if the call was handled here and the caller has nothing left to do
	bool					Share( idPlayer *player, coopCall_t call, const char *text = "", const char *text2 = "", const char *text3 = "", const idDict *dict = NULL );
	void					ShareWeapons( idPlayer *finder, const idDict &item );
	void					PDAToggled( idPlayer *player );
	bool					AllowsDamage( const idEntity *victim, const idEntity *attacker ) const;
	idVec3					BesidePlayer( const idPlayer *player, const idPlayer *other ) const;
	bool					SpawnNear( idPlayer *player, idVec3 &origin, idAngles &angles );	// false: use the level's own start
	void					BeforeSpawn( int clientNum );
	void					Died( idPlayer *player );
	void					Respawn( idPlayer *player );
	void					Regroup( idPlayer *player );
	idPlayer *				FirstPlayer( void ) const;

	// cutscenes
	void					CinematicChanged( bool begins );

	static void				Host_f( const idCmdArgs &args );
	static void				Regroup_f( const idCmdArgs &args );
	static void				Dump_f( const idCmdArgs &args );

private:
	enum { CLIENTS = 32 };		// checked against MAX_CLIENTS in Coop.cpp, this header comes before it

	idList<coopRecord_t *>	records;
	int						nextSequence;
	int						sentSequence[ CLIENTS ];		// this client has every record before it
	int						joinSequence[ CLIENTS ];		// older records without a key are none of its business
	int						bytesSent[ CLIENTS ];			// of records; what isn't confirmed yet is limited
	int						bytesAcked[ CLIENTS ];
	int						bytesReceived;					// client
	int						bytesConfirmed;
	idHashTable<int>		argsSequence;					// spawn id -> sequence of its spawn arguments

	idList<int>				mapSpawnIds;					// which entities the level started with
	int						mapChecksum;
	int						ownSkill;						// client: g_skill before the game was joined, -1 = not changed
	int						attaching;
	bool					applying;						// a shared call is being done to one player
	bool					ready;							// the level is populated

	idList<byte>			local;							// client: entity numbers that exist only here
	idHashTable<idDict>		spawnArgsFor;					// client: spawn arguments that arrived ahead of the entity
	idDict					inventory;						// client: pieces of the inventory so far

	// client: where a monster was in the newest snapshot, it walks there
	struct move_t {
		int					spawnId;
		int					time;
		idVec3				origin;
		idVec3				velocity;
		idQuat				axis;
	};
	idList<move_t>			moves;

	int						firstInSnapshot[ CLIENTS ];		// entities that didn't fit take turns
	bool					stale[ MAX_GENTITIES ];			// client: hidden, because the server has nothing to say about it
	int						newInSnapshot;
	int						snapshotIndex;

	int						cameraStart;
	int						cameraEntity;

	idDict					carried[ CLIENTS ];				// what the players take along to the next level
	bool					hasCarried[ CLIENTS ];
	bool					changingLevel;
	idVec3					safeOrigin;						// where somebody last stood alive
	idAngles				safeAngles;
	bool					hasSafeOrigin;
	int						nextSafeTime;
	int						gatherTime;						// a cutscene ended: bring everybody together, 0 = no

	struct savedPlayer_t {
		idStr				name;
		idDict				info;
	};
	idList<savedPlayer_t>	saved;							// from the file of the last co-op game

	coopRecord_t *			NewRecord( coopRecordType_t type, idBitMsg &msg, const char *key, int client = -1 );
	void					EndRecord( coopRecord_t *record, const idBitMsg &msg );
	void					RemoveRecord( const char *key );
	void					SendRecords( int clientNum );
	void					SendSpawnArgs( const idEntity *ent );
	void					ShareWith( idPlayer *other, coopCall_t call, const idStr copy[ 3 ], idDict *inv );
	void					SendInventory( int clientNum );
	void					ClientReadRecord( const idBitMsg &msg );
	void					ClientReadLevel( const idBitMsg &msg );
	void					ApplyCall( idPlayer *player, int call, const char *text, const char *text2, const char *text3, const idDict *dict );

	bool					HasOwnState( const idEntity *ent ) const;
	bool					HasOwnPhysicsState( const idEntity *ent ) const;
	bool					IsSent( const idEntity *ent ) const;
	void					WriteAnim( const idAnimator *animator, int channel, idBitMsgDelta &msg ) const;
	void					ReadAnim( idAnimator *animator, int channel, const idBitMsgDelta &msg );
	int						BindInfo( const idEntity *ent ) const;
	void					SetBind( idEntity *ent, int info );
	void					MoveActor( idActor *actor );
	void					SetCamera( int entityNum, int startTime );
	void					ChangeLevel( const char *map );
	void					SaveProgress( const char *map );
	bool					LoadProgress( idStr &map );
};

extern idCoop				coop;

#endif /* !__GAME_COOP_H__ */
