/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __PLAYBOTGRID_H__
#define __PLAYBOTGRID_H__

#include <vector>

#include "idlib/containers/HashIndex.h"
#include "idlib/math/Vector.h"
#include "idlib/bv/Bounds.h"

class idEntity;
class idPlayer;

/*
	Where the player can go, found out by trying it.

	idAAS can't answer that: its areas are made for monsters 48 units wide, and know no jumps, ladders or vents
	of the player. So the level is filled with places 16 units apart, starting where the player stands. From each
	place the player's box is moved to the eight around it with the traces that move the player.

	Doors, characters and loose things don't count as walls: they are out of the way later. What else moves (lifts,
	bridges, scripted gates) is watched, and the places around it are tried again once it has come to rest.
*/

typedef enum {
	BOTMOVE_WALK,
	BOTMOVE_DROP,				// down a ledge, there may be no way back
	BOTMOVE_JUMP,				// onto something up to 44 units high
	BOTMOVE_GAP,				// a running jump over a hole
	BOTMOVE_LADDER
} botMove_t;

typedef struct botEdge_s {
	int						to;
	int						cost;
	botMove_t				move;
} botEdge_t;

typedef struct botNode_s {
	static const int		MAX_EDGES = 16;

	idVec3					pos;					// origin of a player standing here
	idVec3					foot;					// where to stand to climb the ladder beside it
	int						cell[ 2 ];
	int						door;					// index of a door that goes through this place, -1 = none
	int						numEdges;
	botEdge_t				edges[ MAX_EDGES ];
	bool					crouch;					// too low to stand
	bool					edge;					// beside a drop: slowly here
	bool					hurts;					// inside a trigger_hurt
	bool					dead;					// something moved into it
	bool					slide;					// look for ways that aren't straight too
	bool					queued;					// waits for Expand
	int						bannedUntil;			// the bot got stuck on the way here

	// last search
	int						search;
	int						cost;
	int						parent;
	botMove_t				parentMove;
} botNode_t;

class idPlayBotGrid {
public:
	static const int		MAX_FALL = 300;			// a longer fall kills, see idPlayer::CrashLand
	static const int		MAX_SHAFT = 2048;		// the same with a ladder in it
							idPlayBotGrid( void );

	void					Clear( void );
	void					Init( void );									// call once the level has spawned
	void					Update( idPlayer *player, int maxNodes );		// fills in more of the level
	bool					IsBusy( void ) const { return firstQueued < (int)queue.size(); }

	int						Seed( const idVec3 &origin );					// adds a place that nothing leads to yet
	int						Nearest( const idVec3 &origin, float maxDist, float maxHeight ) const;
	void					Inside( const idBounds &bounds, std::vector<int> &list ) const;	// player's box touches the bounds

	// cost of the way from there to every place. With throughLocked the locked doors are treated as open.
	int						Search( int from, bool throughLocked );			// returns the number of places reached
	bool					IsReached( int node ) const { return nodes[ node ].search == searchCount && !nodes[ node ].dead; }
	int						NearestReached( const idVec3 &origin ) const;
	void					Write( const char *fileName ) const;
	void					Path( int to, std::vector<int> &path ) const;

	void					Ban( int node, int until ) { nodes[ node ].bannedUntil = until; }
	const botNode_t &		Node( int index ) const { return nodes[ index ]; }
	int						Num( void ) const { return (int)nodes.size(); }
	int						NumChanges( void ) const { return numChanges; }	// how often something moved nearby

	int						DoorState( void ) const;
	static bool				IsPassable( idEntity *ent );
	class idDoor *			DoorAt( int node ) const { return DoorAt( node, NULL ); }	// NULL if there is none
	bool					IsDoorShut( int node ) const;					// the door is in the way now
	bool					IsDoorLocked( int node ) const;					// ... and walking up to it doesn't open it

	static idBounds			PlayerBounds( bool crouch );

private:
	static const int		CELL = 16;
	static const int		STEP = 18;				// pm_stepsize and a bit
	static const int		JUMP = 48;				// pm_jumpheight
	static const int		NEARBY = 800;

	typedef enum {
		BOTLAND_FLOOR,
		BOTLAND_STEEP,
		BOTLAND_HOLE
	} botLand_t;

	typedef struct botDoor_s {
		int					spawnId;
		idBounds			bounds;					// when the level started
		idBounds			lastBounds;				// where it was at the last look
		idBounds			openBounds;				// where it stands when it is open
		bool				wasOpen;				// openBounds is known
	} botDoor_t;

	typedef enum {
		DOOR_OPEN,
		DOOR_SHUT,
		DOOR_LOCKED
	} doorState_t;

	typedef struct botHurt_s {
		int					spawnId;
		idBounds			bounds;
		bool				deadly;
	} botHurt_t;

	typedef struct botWatch_s {
		int					spawnId;
		idVec3				origin;
		idVec3				forward;
		int					contents;
		idBounds			bounds;
		idVec3				lastOrigin;				// a quarter of a second ago, to see whether it has come to rest
		idVec3				lastForward;
	} botWatch_t;

	std::vector<botNode_t>	nodes;
	std::vector<int>		queue;
	int						firstQueued;
	idHashIndex				hash;
	int						searchCount;
	int						numChanges;
	int						nextWatchTime;
	std::vector<botDoor_t>	doors;
	std::vector<botHurt_t>	hurts;
	std::vector<botWatch_t>	watches;				// by entity number
	std::vector<class idClipModel *> disabled;

	static int				Key( int x, int y ) { return ( ( x * 73856093 ) ^ ( y * 19349663 ) ) & 0x7fffffff; }	// neighbours far apart, unlike idHashIndex::GenerateKey
	static class idDoor *	DoorEntity( const botDoor_t &door );
	static bool				IsLocked( class idDoor *door );
	class idDoor *			DoorAt( int node, doorState_t *state ) const;
	void					DisablePassable( void );
	void					EnablePassable( void );
	void					Watch( void );
	void					Changed( const idBounds &bounds );
	void					Queue( int node );
	int						AddNode( const idVec3 &origin, bool crouch, bool always = false );
	void					AddEdge( int from, int to, botMove_t move, int extraCost );
	botLand_t				Land( const idVec3 &from, float depth, bool crouch, idVec3 &origin ) const;
	bool					IsLadderShaft( const idVec3 &pos ) const;
	void					Shaft( int index, int dx, int dy );
	void					Expand( int index );
	bool					Step( int index, const idVec3 &raised, bool crouch, int height, int dx, int dy, int side );
	void					Gap( int index, int dx, int dy );
	void					Ladder( int index, int dx, int dy );
};

#endif /* !__PLAYBOTGRID_H__ */
