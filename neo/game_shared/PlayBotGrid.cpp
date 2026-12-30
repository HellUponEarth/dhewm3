/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include <algorithm>
#include <queue>
#include <vector>

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "gamesys/SysCvar.h"
#include "ai/AI.h"
#include "AFEntity.h"
#include "Item.h"
#include "Moveable.h"
#include "Mover.h"
#include "Player.h"
#include "Projectile.h"
#include "Trigger.h"
#include "WorldSpawn.h"
#include "Game_local.h"
#include "PlayBotGrid.h"

static const int	moveCost[] = { 0, 20, 30, 300, 100 };		// on top of the distance, by botMove_t
static const int	WATCH_TIME = 250;							// milliseconds between two looks at what moves
static const float	WALKABLE = 0.7f;							// the steepest floor, as in idPhysics_Player

/*
================
idPlayBotGrid::idPlayBotGrid
================
*/
idPlayBotGrid::idPlayBotGrid( void ) {
	Clear();
}

/*
================
idPlayBotGrid::Clear
================
*/
void idPlayBotGrid::Clear( void ) {
	nodes.clear();
	queue.clear();
	firstQueued = 0;
	hash.Clear( 16384, 16384 );
	searchCount = 0;
	numChanges = 0;
	nextWatchTime = 0;
	doors.clear();
	hurts.clear();
	watches.clear();
	disabled.clear();
}

/*
================
idPlayBotGrid::PlayerBounds
================
*/
idBounds idPlayBotGrid::PlayerBounds( bool crouch ) {
	float half = pm_bboxwidth.GetFloat() * 0.5f;
	return idBounds( idVec3( -half, -half, 0.0f ), idVec3( half, half, crouch ? pm_crouchheight.GetFloat() : pm_normalheight.GetFloat() ) );
}

/*
================
idPlayBotGrid::Init
================
*/
void idPlayBotGrid::Init( void ) {
	Clear();
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idDoor::Type ) ) {
			botDoor_t door;
			door.spawnId = gameLocal.GetSpawnId( ent );
			door.bounds = ent->GetPhysics()->GetAbsBounds();
			door.lastBounds.Clear();
			door.wasOpen = false;
			doors.push_back( door );
		} else if ( ent->IsType( idTrigger_Hurt::Type ) && ent->spawnArgs.GetBool( "on", "1" ) ) {
			botHurt_t hurt;
			const idDict *def = gameLocal.FindEntityDefDict( ent->spawnArgs.GetString( "def_damage", "damage_painTrigger" ), false );
			hurt.spawnId = gameLocal.GetSpawnId( ent );
			hurt.bounds = ent->GetPhysics()->GetAbsBounds();
			hurt.deadly = def && def->GetInt( "damage" ) >= 200;
			hurts.push_back( hurt );
		}
	}
}

/*
================
idPlayBotGrid::IsPassable

	True for what gets out of the player's way sooner or later
================
*/
bool idPlayBotGrid::IsPassable( idEntity *ent ) {
	if ( ent->IsType( idAI::Type ) && ent->health > 0 && static_cast<idAI *>( ent )->GetTalkState() != TALK_NEVER ) {
		return false;		// people the player talks to stand where they are
	}
	if ( ent->IsType( idMoveable::Type ) && ent->spawnArgs.GetBool( "notPushable" ) ) {
		return false;		// a door that a monster kicks in later, for example
	}
	if ( ent->IsType( idDoor::Type ) || ent->IsType( idActor::Type ) || ent->IsType( idAFAttachment::Type ) || ent->IsType( idAFEntity_Base::Type )
		|| ent->IsType( idMoveable::Type ) || ent->IsType( idItem::Type ) || ent->IsType( idProjectile::Type ) || ent->IsType( idDebris::Type ) ) {
		return true;
	}
	for ( idEntity *master = ent->GetBindMaster(); master != NULL; master = master->GetBindMaster() ) {
		if ( master->IsType( idDoor::Type ) || master->IsType( idActor::Type ) ) {
			return true;
		}
	}
	return false;
}

/*
================
idPlayBotGrid::DisablePassable
================
*/
void idPlayBotGrid::DisablePassable( void ) {
	disabled.clear();
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !IsPassable( ent ) ) {
			continue;
		}
		idPhysics *physics = ent->GetPhysics();
		for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
			idClipModel *clip = physics->GetClipModel( i );
			if ( clip && clip->IsEnabled() ) {
				clip->Disable();
				disabled.push_back( clip );
			}
		}
	}
}

/*
================
idPlayBotGrid::EnablePassable
================
*/
void idPlayBotGrid::EnablePassable( void ) {
	for ( size_t i = 0; i < disabled.size(); i++ ) {
		disabled[ i ]->Enable();
	}
	disabled.clear();
}

/*
================
idPlayBotGrid::Queue
================
*/
void idPlayBotGrid::Queue( int node ) {
	if ( !nodes[ node ].queued && !nodes[ node ].dead ) {
		nodes[ node ].queued = true;
		queue.push_back( node );
	}
}

/*
================
idPlayBotGrid::AddNode

	Returns the place that is already there, if there is one. -1 = it kills, only a player who is there already gets it (always).
================
*/
int idPlayBotGrid::AddNode( const idVec3 &origin, bool crouch, bool always ) {
	int cell[ 2 ] = { (int)idMath::Floor( origin.x / CELL ), (int)idMath::Floor( origin.y / CELL ) };
	int key = Key( cell[ 0 ], cell[ 1 ] );

	for ( int i = hash.First( key ); i != -1; i = hash.Next( i ) ) {
		if ( nodes[ i ].cell[ 0 ] == cell[ 0 ] && nodes[ i ].cell[ 1 ] == cell[ 1 ] && idMath::Fabs( nodes[ i ].pos.z - origin.z ) < 12.0f ) {
			return i;
		}
	}

	botNode_t node;
	memset( &node, 0, sizeof( node ) );
	node.pos = origin;
	node.cell[ 0 ] = cell[ 0 ];
	node.cell[ 1 ] = cell[ 1 ];
	node.door = -1;
	node.crouch = crouch;

	idBounds bounds = PlayerBounds( crouch ).Translate( origin );
	for ( size_t i = 0; i < hurts.size(); i++ ) {
		if ( bounds.IntersectsBounds( hurts[ i ].bounds ) ) {
			if ( hurts[ i ].deadly && !always ) {
				return -1;
			}
			node.hurts = true;
		}
	}
	for ( size_t i = 0; i < doors.size(); i++ ) {
		if ( bounds.Expand( -1.0f ).IntersectsBounds( doors[ i ].bounds ) ) {
			node.door = (int)i;
			break;
		}
	}

	int index = (int)nodes.size();
	nodes.push_back( node );
	hash.Add( key, index );
	Queue( index );
	return index;
}

/*
================
idPlayBotGrid::AddEdge
================
*/
void idPlayBotGrid::AddEdge( int from, int to, botMove_t move, int extraCost ) {
	if ( to < 0 || to == from ) {
		return;
	}
	botNode_t &node = nodes[ from ];
	for ( int i = 0; i < node.numEdges; i++ ) {
		if ( node.edges[ i ].to == to ) {
			return;
		}
	}
	if ( node.numEdges == botNode_t::MAX_EDGES ) {
		return;
	}
	botEdge_t &edge = node.edges[ node.numEdges++ ];
	edge.to = to;
	edge.move = move;
	edge.cost = (int)( nodes[ to ].pos - node.pos ).Length() + moveCost[ move ] + extraCost;
	if ( nodes[ to ].crouch ) {
		edge.cost += CELL;
	}
	if ( nodes[ to ].hurts ) {
		edge.cost += 400;
	}
	if ( nodes[ to ].door != -1 ) {
		edge.cost += 20;
	}
}

/*
================
idPlayBotGrid::Land

	Lets the player down from a point in the air. BOTLAND_HOLE = there is no floor, BOTLAND_STEEP = none to stand on.
================
*/
idPlayBotGrid::botLand_t idPlayBotGrid::Land( const idVec3 &from, float depth, bool crouch, idVec3 &origin ) const {
	const idBounds	bounds = PlayerBounds( crouch );
	const float		bottom = from.z - depth;
	idVec3			start = from;
	idVec3			side;
	trace_t			trace;

	// a slanted trim at the foot of a wall pushes the player off, so slide down it a little before giving up
	for ( int i = 0; i < 4; i++ ) {
		gameLocal.clip.TraceBounds( trace, start, idVec3( start.x, start.y, bottom ), bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction >= 1.0f ) {
			return BOTLAND_HOLE;
		}
		if ( trace.c.normal.z >= WALKABLE ) {
			origin = trace.endpos;
			return BOTLAND_FLOOR;
		}
		side.Set( trace.c.normal.x, trace.c.normal.y, 0.0f );
		if ( side.Normalize() < 0.1f ) {
			break;
		}
		start = trace.endpos + idVec3( 0.0f, 0.0f, 0.25f );
		gameLocal.clip.TraceBounds( trace, start, start + side * 3.0f, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		start = trace.endpos;
	}
	return BOTLAND_STEEP;
}

/*
================
idPlayBotGrid::IsLadderShaft
================
*/
bool idPlayBotGrid::IsLadderShaft( const idVec3 &pos ) const {
	static const int	dirs[ 4 ][ 2 ] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	trace_t				trace;

	for ( int i = 0; i < 4; i++ ) {
		gameLocal.clip.TraceBounds( trace, pos, pos + idVec3( dirs[ i ][ 0 ], dirs[ i ][ 1 ], 0.0f ) * 48.0f, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction > 0.0f && trace.fraction < 1.0f && trace.c.material && ( trace.c.material->GetSurfaceFlags() & SURF_LADDER ) ) {
			return true;
		}
	}
	return false;
}

/*
================
idPlayBotGrid::Shaft

	A hatch above a ladder may have railings, and the only place to get down between two cells
================
*/
void idPlayBotGrid::Shaft( int index, int dx, int dy ) {
	const idVec3	pos = nodes[ index ].pos;
	idVec3			origin;
	trace_t			trace;

	// pressed against the railing, that is where the player ends up as well
	gameLocal.clip.TraceBounds( trace, pos, pos + idVec3( dx, dy, 0.0f ) * CELL, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
	idVec3 beside = trace.endpos;
	if ( ( beside - pos ).LengthSqr() < Square( 1.0f ) || Land( beside, 64.0f, false, origin ) != BOTLAND_HOLE || !IsLadderShaft( beside - idVec3( 0.0f, 0.0f, 64.0f ) ) ) {
		return;
	}
	if ( Land( beside, MAX_SHAFT, false, origin ) == BOTLAND_FLOOR ) {
		AddEdge( index, AddNode( origin, false ), BOTMOVE_DROP, 0 );
	}
}

/*
================
idPlayBotGrid::Step

	Tries to get into the cell beside a place, height units above its floor. Returns true if nothing is left to try.
================
*/
bool idPlayBotGrid::Step( int index, const idVec3 &raised, bool crouch, int height, int dx, int dy, int side ) {
	const idVec3	pos = nodes[ index ].pos;		// a copy, AddNode moves the nodes in memory
	const idBounds	bounds = PlayerBounds( crouch );
	idVec3			target, origin;
	trace_t			trace;

	target.x = ( nodes[ index ].cell[ 0 ] + dx + 0.5f ) * CELL - dy * side;
	target.y = ( nodes[ index ].cell[ 1 ] + dy + 0.5f ) * CELL + dx * side;
	target.z = raised.z;

	// aside first, then straight on: a hatch may be hardly wider than the player
	idVec3 beside = raised;
	if ( side != 0 ) {
		beside[ dx != 0 ? 1 : 0 ] = target[ dx != 0 ? 1 : 0 ];
		gameLocal.clip.TraceBounds( trace, raised, beside, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction < 1.0f ) {
			return false;
		}
	}
	gameLocal.clip.TraceBounds( trace, beside, target, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
	if ( trace.fraction < 1.0f ) {
		// between pipes in a vent there is often no straight way, but the player slides along them
		if ( !crouch || side != 0 || !nodes[ index ].slide ) {
			return false;
		}
		idVec3 rest = target - beside;
		target = beside;
		for ( int i = 0; i < 4 && rest.LengthSqr() > 1.0f; i++ ) {
			gameLocal.clip.TraceBounds( trace, target, target + rest, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
			target = trace.endpos;
			if ( trace.fraction == 1.0f ) {
				break;
			}
			idVec3 normal( trace.c.normal.x, trace.c.normal.y, 0.0f );
			normal.Normalize();
			rest *= 1.0f - trace.fraction;
			rest -= normal * ( ( rest * normal ) * 1.01f );
		}
		// still in the same cell = got nowhere, a lower or higher try may do better
		if ( idMath::Floor( target.x / CELL ) == nodes[ index ].cell[ 0 ] && idMath::Floor( target.y / CELL ) == nodes[ index ].cell[ 1 ] ) {
			return false;
		}
	}

	botLand_t land = Land( target, target.z - pos.z + MAX_FALL, crouch, origin );
	if ( land == BOTLAND_STEEP ) {
		return false;
	}
	if ( land == BOTLAND_HOLE && !crouch && IsLadderShaft( idVec3( target.x, target.y, pos.z - 64.0f ) ) ) {
		// others climb down, the bot can't get hurt
		land = Land( target, target.z - pos.z + MAX_SHAFT, crouch, origin );
	}
	bool landed = land == BOTLAND_FLOOR;
	float up = landed ? origin.z - pos.z : 0.0f;
	if ( !landed || up < -64.0f ) {
		nodes[ index ].edge = true;
		if ( !crouch && side == 0 ) {
			Gap( index, dx, dy );
		}
		if ( !landed ) {
			return true;
		}
	}
	if ( up < -STEP ) {
		// a ledge below that only touches the player's side doesn't hold them
		idBounds slim = bounds;
		slim[ 0 ] += idVec3( 0.5f, 0.5f, 0.0f );
		slim[ 1 ] -= idVec3( 0.5f, 0.5f, 0.0f );
		gameLocal.clip.TraceBounds( trace, origin, origin - idVec3( 0.0f, 0.0f, 2.0f ), slim, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction == 1.0f ) {
			return true;
		}
	}
	if ( up > Max( height, (int)STEP ) ) {
		return false;
	}
	if ( crouch ) {
		// to the middle of a narrow vent, where the player doesn't catch on the edges
		for ( int axis = 0; axis < 2; axis++ ) {
			idVec3 ends[ 2 ] = { origin, origin };
			for ( int i = 0; i < 2; i++ ) {
				ends[ i ][ axis ] += i == 0 ? -8.0f : 8.0f;
				gameLocal.clip.TraceBounds( trace, origin, ends[ i ], bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
				ends[ i ] = trace.fraction < 1.0f ? trace.endpos : origin;
			}
			if ( ends[ 0 ] != origin && ends[ 1 ] != origin ) {
				origin[ axis ] = ( ends[ 0 ][ axis ] + ends[ 1 ][ axis ] ) * 0.5f;
			}
		}
	}
	if ( !crouch ) {
		AddEdge( index, AddNode( origin, false ), up > STEP ? BOTMOVE_JUMP : up < -STEP ? BOTMOVE_DROP : BOTMOVE_WALK, 0 );
	} else {
		// a place too low to stand, or only the way to it is
		gameLocal.clip.TraceBounds( trace, origin, origin, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		bool low = trace.fraction < 1.0f;
		static const float	shifts[ 4 ] = { 4.0f, -4.0f, 8.0f, -8.0f };
		for ( int i = 0; low && ( dx == 0 || dy == 0 ) && i < 4; i++ ) {
			// A shaft up out of a vent, hardly wider than the player, needn't lie on the grid. Only looked for to
			// the sides, or the first step into a low passage would lead back out of it.
			const idVec3 shifted = origin + idVec3( -dy, dx, 0.0f ) * shifts[ i ];
			gameLocal.clip.TraceBounds( trace, origin, shifted, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
			if ( trace.fraction < 1.0f ) {
				continue;
			}
			gameLocal.clip.TraceBounds( trace, shifted, shifted, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
			if ( trace.fraction == 1.0f ) {
				origin = shifted;
				low = false;
			}
		}
		AddEdge( index, AddNode( origin, low ), up > STEP ? BOTMOVE_JUMP : up < -STEP ? BOTMOVE_DROP : BOTMOVE_WALK, CELL );
	}
	return true;
}

/*
================
idPlayBotGrid::Gap

	Looks for a floor behind a hole, at about the same height or as low as the player can fall unhurt
================
*/
void idPlayBotGrid::Gap( int index, int dx, int dy ) {
	const idVec3	pos = nodes[ index ].pos;
	idVec3			dir( dx, dy, 0.0f );
	idVec3			raised, origin;
	trace_t			trace;

	dir.Normalize();
	raised = pos + idVec3( 0.0f, 0.0f, 40.0f );
	gameLocal.clip.TraceBounds( trace, pos, raised, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
	if ( trace.fraction < 1.0f ) {
		return;
	}
	for ( int i = 3; i <= 7; i++ ) {
		idVec3 target = raised + dir * ( i * CELL );
		gameLocal.clip.TraceBounds( trace, raised, target, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		const bool blocked = trace.fraction < 1.0f;		// by a wall, right in front of it there may be a floor
		if ( blocked && trace.fraction * i < 2.0f ) {
			return;
		}
		if ( Land( trace.endpos, 40.0f + 72.0f, false, origin ) == BOTLAND_FLOOR ) {
			AddEdge( index, AddNode( origin, false ), BOTMOVE_GAP, 0 );
			return;
		}
		if ( blocked ) {
			return;
		}
	}
}

/*
================
idPlayBotGrid::Ladder

	Looks for a ladder and follows it up to the first floor beside it
================
*/
void idPlayBotGrid::Ladder( int index, int dx, int dy ) {
	static const int	sides[ 9 ] = { 0, 4, -4, 8, -8, 12, -12, 16, -16 };		// a ladder or the hole above it can be as narrow as the player
	const idBounds		bounds = PlayerBounds( false );
	const idVec3		across( -dy, dx, 0.0f );
	idVec3				foot, pos, forward, origin;
	bool				found = false;
	trace_t				trace;

	for ( int side = 0; side < ( found ? 9 : 5 ); side++ ) {
		gameLocal.clip.TraceBounds( trace, nodes[ index ].pos, nodes[ index ].pos + across * sides[ side ], bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction < 1.0f ) {
			continue;
		}
		foot = trace.endpos;
		gameLocal.clip.TraceBounds( trace, foot, foot + idVec3( dx, dy, 0.0f ) * 20.0f, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		if ( trace.fraction == 1.0f || !trace.c.material || !( trace.c.material->GetSurfaceFlags() & SURF_LADDER ) ) {
			continue;
		}
		found = true;
		forward.Set( -trace.c.normal.x, -trace.c.normal.y, 0.0f );
		pos = trace.endpos;
		if ( forward.Normalize() < 0.1f ) {
			continue;
		}
		for ( int i = 0; i < 128; i++ ) {
			gameLocal.clip.TraceBounds( trace, pos, pos + idVec3( 0.0f, 0.0f, 16.0f ), bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
			if ( trace.fraction < 0.1f ) {
				break;
			}
			pos = trace.endpos;
			gameLocal.clip.TraceBounds( trace, pos, pos + forward * 40.0f, bounds, MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
			if ( trace.fraction < 1.0f ) {
				continue;
			}
			if ( Land( trace.endpos, 40.0f, false, origin ) == BOTLAND_FLOOR && origin.z > nodes[ index ].pos.z + STEP ) {
				nodes[ index ].foot = foot;
				int top = AddNode( origin, false );		// may move the nodes in memory
				AddEdge( index, top, BOTMOVE_LADDER, 0 );
				return;
			}
		}
	}
}

/*
================
idPlayBotGrid::Expand
================
*/
void idPlayBotGrid::Expand( int index ) {
	static const int dirs[ 8 ][ 2 ] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
	static const int sides[ 3 ] = { 0, 5, -5 };		// a doorway needn't lie on the grid

	nodes[ index ].queued = false;
	nodes[ index ].numEdges = 0;
	nodes[ index ].edge = false;
	if ( nodes[ index ].dead ) {
		return;
	}

	// the ways to move, the easiest first. Without a step for openings that are just high enough.
	static const struct {
		int			height;
		bool		crouch;
	} ways[ 6 ] = { { STEP, false }, { 0, false }, { JUMP, false }, { STEP, true }, { 0, true }, { JUMP, true } };

	const idVec3	pos = nodes[ index ].pos;
	const bool		low = nodes[ index ].crouch;
	idVec3			raised[ 6 ];
	trace_t			trace;

	for ( int i = 0; i < 6; i++ ) {
		gameLocal.clip.TraceBounds( trace, pos, pos + idVec3( 0.0f, 0.0f, ways[ i ].height ), PlayerBounds( ways[ i ].crouch ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		raised[ i ] = trace.endpos;
	}

	for ( int d = 0; d < 8; d++ ) {
		bool done = false;
		if ( d < 4 && !low ) {
			Ladder( index, dirs[ d ][ 0 ], dirs[ d ][ 1 ] );
		}
		bool jumped = false;
		for ( int i = low ? 3 : 0; i < ( low || jumped ? 5 : 6 ) && !done; i++ ) {
			for ( int s = 0; s < ( d < 4 ? 3 : 1 ) && !done; s++ ) {
				done = Step( index, raised[ i ], ways[ i ].crouch, ways[ i ].height, dirs[ d ][ 0 ], dirs[ d ][ 1 ], sides[ s ] );
			}
			if ( done && i == 2 ) {
				// from the bottom of a hole it leads out again, but there may be a crawlspace below the edge
				jumped = true;
				done = false;
			}
		}
		if ( d < 4 && !done && !jumped && !low ) {
			Shaft( index, dirs[ d ][ 0 ], dirs[ d ][ 1 ] );
		}
	}
}

/*
================
idPlayBotGrid::Changed

	Something appeared, vanished or moved here: forgets the places it blocks and tries the ones around it again
================
*/
void idPlayBotGrid::Changed( const idBounds &bounds ) {
	idBounds touched = bounds.Expand( 2.0f );
	idBounds around = bounds.Expand( 130.0f );		// as far as a jump over a gap reaches

	for ( int i = 0; i < (int)nodes.size(); i++ ) {
		botNode_t &node = nodes[ i ];
		if ( node.dead || node.pos.x < around[ 0 ].x || node.pos.x > around[ 1 ].x || node.pos.y < around[ 0 ].y || node.pos.y > around[ 1 ].y ) {
			continue;
		}
		// with room to stand, because a place too low for it may be high enough now
		if ( PlayerBounds( false ).Translate( node.pos ).IntersectsBounds( touched ) ) {
			hash.Remove( Key( node.cell[ 0 ], node.cell[ 1 ] ), i );
			node.dead = true;
		} else {
			Queue( i );
		}
	}
	// what goes on elsewhere isn't the bot's doing
	if ( bounds.Expand( NEARBY ).ContainsPoint( gameLocal.GetLocalPlayer()->GetPhysics()->GetOrigin() ) ) {
		numChanges++;
	}
}

/*
================
idPlayBotGrid::Watch

	Finds what has moved since the last time and stands still again
================
*/
void idPlayBotGrid::Watch( void ) {
	bool first = watches.empty();
	if ( first ) {
		botWatch_t none;
		memset( (void *)&none, 0, sizeof( none ) );
		none.spawnId = -1;
		watches.resize( MAX_GENTITIES, none );
	}

	for ( size_t i = 0; i < doors.size(); i++ ) {
		idDoor *door = DoorEntity( doors[ i ] );
		if ( !door ) {
			continue;
		}
		// a door that has just started to move has no speed yet, so it has to stand still since the last time
		const idBounds &now = door->GetPhysics()->GetAbsBounds();
		if ( door->IsOpen() && !door->IsBlocked() && door->GetPhysics()->GetLinearVelocity() == vec3_origin && now == doors[ i ].lastBounds ) {
			doors[ i ].openBounds = now;
			doors[ i ].wasOpen = true;
		}
		doors[ i ].lastBounds = now;
	}

	for ( int i = 0; i < gameLocal.num_entities; i++ ) {
		botWatch_t &	watch = watches[ i ];
		idEntity *		ent = gameLocal.entities[ i ];
		int				contents = 0;

		if ( ent && !ent->IsType( idWorldspawn::Type ) && !IsPassable( ent ) ) {
			for ( int c = 0; c < ent->GetPhysics()->GetNumClipModels(); c++ ) {
				idClipModel *clip = ent->GetPhysics()->GetClipModel( c );
				if ( clip && clip->IsEnabled() && clip->IsLinked() ) {
					contents |= clip->GetContents() & MASK_PLAYERSOLID;
				}
			}
		}
		if ( contents == 0 ) {
			if ( watch.contents != 0 && !first ) {
				Changed( watch.bounds );
			}
			watch.contents = 0;
			continue;
		}

		const idVec3 &	origin = ent->GetPhysics()->GetOrigin();
		const idVec3 &	forward = ent->GetPhysics()->GetAxis()[ 0 ];
		int				spawnId = gameLocal.GetSpawnId( ent );
		bool			same = watch.contents != 0 && watch.spawnId == spawnId && origin.Compare( watch.origin, 1.0f ) && forward.Compare( watch.forward, 0.01f );
		bool			resting = origin.Compare( watch.lastOrigin, 0.1f ) && forward.Compare( watch.lastForward, 0.001f );

		if ( !same && ( first || resting ) ) {
			if ( !first ) {
				if ( watch.contents != 0 ) {
					Changed( watch.bounds );
				}
				Changed( ent->GetPhysics()->GetAbsBounds() );
			}
			watch.spawnId = spawnId;
			watch.origin = origin;
			watch.forward = forward;
			watch.contents = contents;
			watch.bounds = ent->GetPhysics()->GetAbsBounds();
		}
		watch.lastOrigin = origin;
		watch.lastForward = forward;
	}
}

/*
================
idPlayBotGrid::Update
================
*/
void idPlayBotGrid::Update( idPlayer *player, int maxNodes ) {
	if ( gameLocal.time >= nextWatchTime ) {
		nextWatchTime = gameLocal.time + WATCH_TIME;
		Watch();
	}
	if ( !IsBusy() ) {
		return;
	}
	DisablePassable();
	for ( int i = 0; i < maxNodes && IsBusy(); i++ ) {
		Expand( queue[ firstQueued++ ] );
	}
	EnablePassable();
	if ( !IsBusy() ) {
		queue.clear();
		firstQueued = 0;
		// once more through the vents, for the ways that aren't straight. Not before, the straight ones are better.
		for ( int i = 0; i < Num(); i++ ) {
			if ( nodes[ i ].crouch && !nodes[ i ].dead && !nodes[ i ].slide ) {
				nodes[ i ].slide = true;
				Queue( i );
			}
		}
	}
}

/*
================
idPlayBotGrid::Seed
================
*/
int idPlayBotGrid::Seed( const idVec3 &origin ) {
	idVec3	floor;
	trace_t	trace;
	int		node = -1;

	DisablePassable();
	if ( Land( origin + idVec3( 0.0f, 0.0f, 1.0f ), 64.0f, true, floor ) == BOTLAND_FLOOR ) {
		gameLocal.clip.TraceBounds( trace, floor, floor, PlayerBounds( false ), MASK_PLAYERSOLID, gameLocal.GetLocalPlayer() );
		node = AddNode( floor, trace.fraction < 1.0f, true );
	}
	EnablePassable();
	return node;
}

/*
================
idPlayBotGrid::Nearest
================
*/
int idPlayBotGrid::Nearest( const idVec3 &origin, float maxDist, float maxHeight ) const {
	int		reach = (int)( maxDist / CELL ) + 1;
	int		x = (int)idMath::Floor( origin.x / CELL );
	int		y = (int)idMath::Floor( origin.y / CELL );
	int		best = -1;
	float	bestDist = Square( maxDist );

	for ( int cx = x - reach; cx <= x + reach; cx++ ) {
		for ( int cy = y - reach; cy <= y + reach; cy++ ) {
			for ( int i = hash.First( Key( cx, cy ) ); i != -1; i = hash.Next( i ) ) {
				if ( nodes[ i ].cell[ 0 ] != cx || nodes[ i ].cell[ 1 ] != cy || idMath::Fabs( nodes[ i ].pos.z - origin.z ) > maxHeight ) {
					continue;
				}
				float dist = ( nodes[ i ].pos.ToVec2() - origin.ToVec2() ).LengthSqr() + Square( nodes[ i ].pos.z - origin.z );
				if ( dist < bestDist ) {
					bestDist = dist;
					best = i;
				}
			}
		}
	}
	return best;
}

/*
================
idPlayBotGrid::Inside
================
*/
void idPlayBotGrid::Inside( const idBounds &bounds, std::vector<int> &list ) const {
	list.clear();
	idBounds area = bounds.Expand( pm_bboxwidth.GetFloat() * 0.5f );
	for ( int cx = (int)idMath::Floor( area[ 0 ].x / CELL ); cx <= (int)idMath::Floor( area[ 1 ].x / CELL ); cx++ ) {
		for ( int cy = (int)idMath::Floor( area[ 0 ].y / CELL ); cy <= (int)idMath::Floor( area[ 1 ].y / CELL ); cy++ ) {
			for ( int i = hash.First( Key( cx, cy ) ); i != -1; i = hash.Next( i ) ) {
				if ( nodes[ i ].cell[ 0 ] == cx && nodes[ i ].cell[ 1 ] == cy && PlayerBounds( nodes[ i ].crouch ).Translate( nodes[ i ].pos ).IntersectsBounds( bounds ) ) {
					list.push_back( i );
				}
			}
		}
	}
}

/*
================
idPlayBotGrid::DoorEntity
================
*/
idDoor *idPlayBotGrid::DoorEntity( const botDoor_t &door ) {
	idEntity *ent = gameLocal.entities[ door.spawnId & ( MAX_GENTITIES - 1 ) ];
	return ent && gameLocal.GetSpawnId( ent ) == door.spawnId ? static_cast<idDoor *>( ent ) : NULL;
}

/*
================
idPlayBotGrid::IsLocked
================
*/
bool idPlayBotGrid::IsLocked( idDoor *door ) {
	if ( door->IsLocked() ) {
		return true;
	}
	// opens at a button only. Once it moves, the bot has to be on its way: it may close again after a second.
	if ( door->IsNoTouch() && !door->IsOpen() ) {
		return true;
	}
	const char *requires_ = door->spawnArgs.GetString( "requires" );
	return requires_[ 0 ] && !gameLocal.GetLocalPlayer()->FindInventoryItem( requires_ );
}

/*
================
idPlayBotGrid::DoorAt

	The door in the way at a place. If several leaves are, the one that doesn't open.
================
*/
idDoor *idPlayBotGrid::DoorAt( int node, doorState_t *state ) const {
	idDoor *		found = NULL;
	doorState_t		foundState = DOOR_OPEN;

	if ( nodes[ node ].door != -1 ) {
		idBounds bounds = PlayerBounds( nodes[ node ].crouch ).Translate( nodes[ node ].pos ).Expand( -1.0f );
		bounds[ 0 ].z += STEP;		// a hatch that sinks into the floor may stick out a little
		for ( size_t i = 0; i < doors.size() && foundState != DOOR_LOCKED; i++ ) {
			idDoor *door = DoorEntity( doors[ i ] );
			if ( !door || door->IsHidden() ) {
				continue;
			}
			if ( doors[ i ].wasOpen && doors[ i ].openBounds.IntersectsBounds( bounds ) ) {
				found = door;		// open as far as it goes and still in the way: a jammed door
				foundState = DOOR_LOCKED;
			} else if ( door->GetPhysics()->GetAbsBounds().IntersectsBounds( bounds ) ) {
				doorState_t now = IsLocked( door ) ? DOOR_LOCKED : DOOR_SHUT;
				if ( now > foundState ) {
					found = door;
					foundState = now;
				}
			}
		}
		if ( !found ) {
			found = DoorEntity( doors[ nodes[ node ].door ] );
		}
	}
	if ( state ) {
		*state = foundState;
	}
	return found;
}

/*
================
idPlayBotGrid::IsDoorShut
================
*/
bool idPlayBotGrid::IsDoorShut( int node ) const {
	doorState_t state;
	DoorAt( node, &state );
	return state != DOOR_OPEN;
}

/*
================
idPlayBotGrid::IsDoorLocked
================
*/
bool idPlayBotGrid::IsDoorLocked( int node ) const {
	doorState_t state;
	DoorAt( node, &state );
	return state == DOOR_LOCKED;
}

/*
================
idPlayBotGrid::DoorState

	A number that changes when a door nearby moves, is locked or is unlocked
================
*/
int idPlayBotGrid::DoorState( void ) const {
	int state = 0;
	for ( size_t i = 0; i < doors.size(); i++ ) {
		idDoor *door = DoorEntity( doors[ i ] );
		if ( door && doors[ i ].bounds.Expand( NEARBY ).ContainsPoint( gameLocal.GetLocalPlayer()->GetPhysics()->GetOrigin() ) ) {
			const idVec3 &origin = door->GetPhysics()->GetOrigin();
			state = state * 31 + (int)( origin.x + origin.y + origin.z ) * 2 + ( door->IsLocked() != 0 );
		}
	}
	return state;
}

/*
================
idPlayBotGrid::Search
================
*/
int idPlayBotGrid::Search( int from, bool throughLocked ) {
	typedef std::pair<int, int> open_t;			// cost, node
	std::priority_queue<open_t, std::vector<open_t>, std::greater<open_t> > open;
	int numReached = 0;

	searchCount++;
	nodes[ from ].search = searchCount;
	nodes[ from ].cost = 0;
	nodes[ from ].parent = -1;
	open.push( open_t( 0, from ) );

	while ( !open.empty() ) {
		open_t top = open.top();
		open.pop();
		const botNode_t &node = nodes[ top.second ];
		if ( top.first > node.cost ) {
			continue;
		}
		numReached++;
		for ( int i = 0; i < node.numEdges; i++ ) {
			const botEdge_t &edge = node.edges[ i ];
			botNode_t &next = nodes[ edge.to ];
			if ( next.dead || next.bannedUntil > gameLocal.time ) {
				continue;
			}
			int cost = node.cost + edge.cost + ( next.edge ? 48 : 0 );
			if ( next.search == searchCount && next.cost <= cost ) {
				continue;
			}
			if ( next.door != -1 && !throughLocked && IsDoorLocked( edge.to ) ) {
				continue;
			}
			next.search = searchCount;
			next.cost = cost;
			next.parent = top.second;
			next.parentMove = edge.move;
			open.push( open_t( cost, edge.to ) );
		}
	}
	return numReached;
}

/*
================
idPlayBotGrid::NearestReached
================
*/
int idPlayBotGrid::NearestReached( const idVec3 &origin ) const {
	int		best = -1;
	float	bestDist = idMath::INFINITY;
	for ( int i = 0; i < Num(); i++ ) {
		float dist = ( nodes[ i ].pos - origin ).LengthSqr();
		if ( IsReached( i ) && dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
	}
	return best;
}

/*
================
idPlayBotGrid::Write

	To look at outside the game. One line for each place: position, whether the last search reached it, crouching, door,
	where it leads. Then the doors, each after a #.
================
*/
void idPlayBotGrid::Write( const char *fileName ) const {
	idFile *file = fileSystem->OpenFileWrite( fileName );
	if ( !file ) {
		return;
	}
	for ( int i = 0; i < Num(); i++ ) {
		const botNode_t &node = nodes[ i ];
		if ( node.dead ) {
			continue;
		}
		idEntity *door = DoorAt( i );
		file->Printf( "%d %.0f %.0f %.0f %d %d %s", i, node.pos.x, node.pos.y, node.pos.z, IsReached( i ), node.crouch, door ? door->GetName() : "-" );
		for ( int j = 0; j < node.numEdges; j++ ) {
			file->Printf( " %d:%d", node.edges[ j ].to, node.edges[ j ].move );
		}
		file->Printf( "\n" );
	}
	for ( size_t i = 0; i < doors.size(); i++ ) {
		idDoor *door = DoorEntity( doors[ i ] );
		if ( door ) {
			const idBounds &now = door->GetPhysics()->GetAbsBounds();
			const idBounds &open = doors[ i ].openBounds;
			file->Printf( "# %s at (%s) (%s) locked %d", door->GetName(), now[ 0 ].ToString( 0 ), now[ 1 ].ToString( 0 ), IsLocked( door ) );
			if ( doors[ i ].wasOpen ) {
				file->Printf( " open (%s) (%s)", open[ 0 ].ToString( 0 ), open[ 1 ].ToString( 0 ) );
			}
			file->Printf( "\n" );
		}
	}
	fileSystem->CloseFile( file );
}

/*
================
idPlayBotGrid::Path
================
*/
void idPlayBotGrid::Path( int to, std::vector<int> &path ) const {
	path.clear();
	for ( int i = to; i != -1; i = nodes[ i ].parent ) {
		path.push_back( i );
	}
	std::reverse( path.begin(), path.end() );
}
