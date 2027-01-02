/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Carrying crates, barrels and other loose objects by hand: idDragEntity's and idPlayer's part of it. The file is the
// same in game and d3xp.
//
// One key (_impulse41) picks up what the player looks at and puts it down again, attack throws it. idPlayer::UpdateCarry
// runs once per step and is the only place that lets go of an object, whatever the reason.
//
//   What can be carried     CanCarry(): an idMoveable that can be pushed and isn't too large. Size decides, because
//                           the masses in the entityDefs are far from real ones.
//   How it is held          Steer() sets nothing but velocities. The physics, id's own or Jolt, still moves the object, so
//                           it stops at walls and never ends up inside one.
//   Who it touches          The player owns the clip model (idClipModel::SetOwner), as he owns his missiles: the two never
//                           collide. After letting go that lasts until they are apart, or the player would be pushed away.
//   Why the view stays out  KeepFromCarried(): an object that is held back, by a wall say, holds back the player as well.
//                           Turned towards a wall from close by, he makes room for it.
//   What a throw does       CarriedHit(), called by idMoveable::Collide, and UpdateReleased().
//
// g_carry 0 is Doom 3 again. Single player only.

#include "sys/platform.h"
#include "framework/Common.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Game_local.h"
#include "Moveable.h"
#include "Player.h"
#include "AFEntity.h"

static idCVar g_carry( "g_carry", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"pick up, carry and throw crates, barrels and other loose objects with the key bound to _impulse41" );
static idCVar g_carryTips( "g_carryTips", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"internal: how many more times the game tells which key picks things up" );

static const float	CARRY_REACH				= 96.0f;		// from the eyes
static const float	CARRY_REACH_SIZE		= 4.0f;			// small things needn't be hit exactly
static const float	CARRY_MAX_LENGTH		= 72.0f;		// longest side
static const float	CARRY_MAX_VOLUME		= 90000.0f;		// of the box around it, a crate of 44 units. That is the heaviest
static const float	CARRY_GAP				= 6.0f;			// between the player and the object
static const float	CARRY_BELOW_EYES		= 6.0f;			// the top of the object, so there is a view over it
static const float	CARRY_ABOVE_FEET		= 4.0f;
static const float	CARRY_MAX_PITCH_DOWN	= 35.0f;
static const float	CARRY_MAX_PITCH_UP		= 60.0f;
static const float	CARRY_MAX_SPEED			= 300.0f;		// on top of the player's own
static const float	CARRY_MAX_SPIN			= 6.0f;			// radians per second
static const float	FOLLOW_TIME_LIGHT		= 0.06f;		// seconds behind the view
static const float	FOLLOW_TIME_HEAVY		= 0.12f;
static const float	CARRY_LOST_DISTANCE		= 48.0f;		// stuck behind something
static const int	CARRY_LOST_TIME			= 750;
static const float	CARRY_MAX_TURN			= 45.0f;		// degrees it cuts short when the player turns, or it would pass through him
static const float	CARRY_HELD_BACK			= 3.0f;			// this much too close, the player can't walk towards it
static const float	CARRY_SQUEEZED			= 14.0f;		// this much too close for CARRY_LOST_TIME, it slips out of the hands
static const float	CARRY_MAKE_ROOM_TIME	= 0.1f;
static const float	CARRY_MAKE_ROOM_SPEED	= 120.0f;
static const float	CARRY_LIFT				= 48.0f;		// over stairs, whatever the view is
static const float	CARRY_GONE_DISTANCE		= 256.0f;		// one of the two was put somewhere else
static const float	CARRY_SLOWDOWN			= 0.3f;			// share of the walking speed the heaviest object takes

static const float	THROW_SPEED_LIGHT		= 600.0f;
static const float	THROW_SPEED_HEAVY		= 350.0f;
static const float	THROW_LIFT				= 110.0f;
static const float	THROW_SPIN				= 3.0f;
static const float	THROW_HIT_SPEED			= 120.0f;		// slower ones hurt nobody
static const float	THROW_FULL_SPEED		= 400.0f;
static const float	THROW_DAMAGE_LIGHT		= 0.25f;		// times the damage of THROW_DAMAGE
static const float	THROW_DAMAGE_HEAVY		= 2.5f;
static const char *	THROW_DAMAGE			= "damage_fists";	// unless the object has a "def_throwDamage"

static const int	RELEASE_TIME			= 1000;			// a thrown object can't hit the thrower that long
static const int	THROW_TIME				= 5000;			// and is no weapon any more after this

/*
================
CarryWeight

	  0 = as light as a can, 1 = the largest that can be carried
================
*/
static float CarryWeight( const idEntity *ent ) {
	return idMath::ClampFloat( 0.0f, 1.0f, ent->GetPhysics()->GetBounds().GetVolume() / CARRY_MAX_VOLUME );
}

static float ByWeight( const float light, const float heavy, const idEntity *ent ) {
	return light + ( heavy - light ) * CarryWeight( ent );
}

/*
================
CanCarry
================
*/
static bool CanCarry( const idEntity *ent, const idPlayer *player ) {
	if ( !ent || !ent->IsType( idMoveable::Type ) || ent->IsHidden() || ent->IsBound() || ent->spawnArgs.GetBool( "noGrab" ) ) {
		return false;
	}
	idPhysics *physics = ent->GetPhysics();
	const idClipModel *clip = physics->GetClipModel();
	if ( !physics->IsPushable() || !clip || ( clip->GetOwner() && clip->GetOwner() != player ) || physics->GetContents() == 0 ) {
		return false;
	}
	const idVec3 size = physics->GetBounds()[1] - physics->GetBounds()[0];
	return Max( size.x, Max( size.y, size.z ) ) <= CARRY_MAX_LENGTH && physics->GetBounds().GetVolume() <= CARRY_MAX_VOLUME;
}

/*
================
UprightAxis

	  the axis turned by the least it takes to stand straight, on whichever side is closest
================
*/
static idMat3 UprightAxis( const idMat3 &axis ) {
	int up = 0;
	for ( int i = 1; i < 3; i++ ) {
		if ( idMath::Fabs( axis[i].z ) > idMath::Fabs( axis[up].z ) ) {
			up = i;
		}
	}
	const int side = ( up + 1 ) % 3;
	idMat3 result;
	result[up].Set( 0.0f, 0.0f, axis[up].z < 0.0f ? -1.0f : 1.0f );
	result[side].Set( axis[side].x, axis[side].y, 0.0f );
	result[side].Normalize();
	result[ ( up + 2 ) % 3 ] = result[up].Cross( result[side] );
	return result;
}

/*
================
CarryDistance

	  from the player's middle to that of the object, if nothing holds it back
================
*/
static float CarryDistance( const idEntity *ent, const idMat3 &carryAxis ) {
	idBounds box;
	box.FromTransformedBounds( ent->GetPhysics()->GetBounds(), vec3_origin, carryAxis );
	return ( pm_bboxwidth.GetFloat() + box[1].x - box[0].x ) * 0.5f + CARRY_GAP;
}

static idVec3 CarryCenter( const idEntity *ent ) {
	const idPhysics *physics = ent->GetPhysics();
	return physics->GetOrigin() + physics->GetBounds().GetCenter() * physics->GetAxis();
}

/*
================================================================================================

	idDragEntity

================================================================================================
*/

/*
================
idDragEntity::ClearCarry
================
*/
void idDragEntity::ClearCarry( void ) {
	carried = NULL;
	carryAxis.Identity();
	carryWeapon = -1;
	carryLostTime = 0;
	carryTurn = 0.0f;
	carryTipTime = 0;
	released.Clear();
}

/*
================
idDragEntity::SaveCarry
================
*/
void idDragEntity::SaveCarry( idSaveGame *savefile ) const {
	carried.Save( savefile );
	savefile->WriteMat3( carryAxis );
	savefile->WriteInt( carryWeapon );
	savefile->WriteInt( carryLostTime );
	savefile->WriteInt( released.Num() );
	for ( int i = 0; i < released.Num(); i++ ) {
		released[i].ent.Save( savefile );
		savefile->WriteInt( released[i].time );
		savefile->WriteInt( released[i].solidTime );
		savefile->WriteBool( released[i].thrown );
		savefile->WriteBool( released[i].burst );
	}
}

/*
================
idDragEntity::RestoreCarry

	  the clip models save their owner themselves
================
*/
void idDragEntity::RestoreCarry( idRestoreGame *savefile ) {
	int num;

	carried.Restore( savefile );
	savefile->ReadMat3( carryAxis );
	savefile->ReadInt( carryWeapon );
	savefile->ReadInt( carryLostTime );
	savefile->ReadInt( num );
	released.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		released[i].ent.Restore( savefile );
		savefile->ReadInt( released[i].time );
		savefile->ReadInt( released[i].solidTime );
		savefile->ReadBool( released[i].thrown );
		savefile->ReadBool( released[i].burst );
	}
}

/*
================
idDragEntity::FindCarryable

	  what the player looks at, if it can be picked up
================
*/
idEntity *idDragEntity::FindCarryable( idPlayer *player ) const {
	const idVec3 eye = player->GetEyePosition();
	const idVec3 forward = player->viewAngles.ToForward();
	const idVec3 end = eye + forward * CARRY_REACH;

	trace_t trace;
	gameLocal.clip.TracePoint( trace, eye, end, MASK_SHOT_RENDERMODEL, player );
	idEntity *ent = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;

	// the trace misses what the player owns: just put down, or thrown at a wall, and still touching the player
	float nearest = trace.fraction * CARRY_REACH;
	for ( int i = 0; i < released.Num(); i++ ) {
		idEntity *own = released[i].ent.GetEntity();
		float distance;
		if ( own && own->GetPhysics()->GetAbsBounds().RayIntersection( eye, forward, distance ) &&
				distance >= 0.0f && distance < nearest ) {
			nearest = distance;
			ent = own;
		}
	}
	if ( !CanCarry( ent, player ) ) {
		gameLocal.clip.TraceBounds( trace, eye, end, idBounds( vec3_origin ).Expand( CARRY_REACH_SIZE ), MASK_SHOT_RENDERMODEL, player );
		ent = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
	}
	// not what the player stands on
	return CanCarry( ent, player ) && !player->GetPhysics()->IsGroundEntity( ent->entityNumber ) ? ent : NULL;
}

/*
================
idDragEntity::PickUp
================
*/
void idDragEntity::PickUp( idPlayer *player, idEntity *ent, const int weapon ) {
	for ( int i = released.Num() - 1; i >= 0; i-- ) {
		if ( released[i].ent.GetEntity() == ent ) {
			released.RemoveIndex( i );
		}
	}
	carried = ent;
	carryAxis = UprightAxis( ent->GetPhysics()->GetAxis() ) * idAngles( 0.0f, player->viewAngles.yaw, 0.0f ).ToMat3().Transpose();
	carryWeapon = weapon;
	carryLostTime = gameLocal.time;
	ent->GetPhysics()->GetClipModel()->SetOwner( player );
}

/*
================
idDragEntity::Release

	  throwSpeed 0 puts it down
================
*/
void idDragEntity::Release( idPlayer *player, const float throwSpeed ) {
	idEntity *ent = carried.GetEntity();
	carried = NULL;
	if ( !ent ) {
		return;
	}

	idPhysics *physics = ent->GetPhysics();
	if ( throwSpeed > 0.0f ) {
		const idVec3 forward = player->viewAngles.ToForward();
		const idVec3 up = -player->GetPhysics()->GetGravityNormal();
		physics->SetLinearVelocity( player->GetPhysics()->GetLinearVelocity() + forward * throwSpeed + up * THROW_LIFT );
		// over the top edge, away from the player
		physics->SetAngularVelocity( up.Cross( forward ) * THROW_SPIN );
	} else {
		physics->SetLinearVelocity( player->GetPhysics()->GetLinearVelocity() * 0.5f );
		physics->SetAngularVelocity( vec3_origin );
	}

	releasedObject_t &let = released.Alloc();
	let.ent = ent;
	let.time = gameLocal.time;
	let.thrown = throwSpeed > 0.0f;
	let.solidTime = gameLocal.time + ( let.thrown ? RELEASE_TIME : 0 );
	let.burst = false;
}

/*
================
idDragEntity::Steer

	  Velocities towards the place in front of the eyes. False once the object can't be held any more.
================
*/
bool idDragEntity::Steer( idPlayer *player ) {
	idEntity *ent = carried.GetEntity();
	idPhysics *physics = ent->GetPhysics();

	idAngles view = player->viewAngles;
	view.pitch = idMath::ClampFloat( -CARRY_MAX_PITCH_UP, CARRY_MAX_PITCH_DOWN, view.pitch );
	view.roll = 0.0f;
	const idMat3 yawAxis = idAngles( 0.0f, view.yaw, 0.0f ).ToMat3();
	const idMat3 axis = carryAxis * yawAxis;

	// the box around it as the player sees it
	idBounds box;
	box.FromTransformedBounds( physics->GetBounds(), vec3_origin, carryAxis );
	const idVec3 half = ( box[1] - box[0] ) * 0.5f;

	const idVec3 eye = player->GetEyePosition();
	const float distance = CarryDistance( ent, carryAxis );
	idVec3 goal = eye + view.ToForward() * distance;
	// looking up or down brings it no closer to the player
	const idVec3 ahead = yawAxis[0];
	goal += ahead * ( distance - ( goal - eye ) * ahead );
	goal.z -= half.z + CARRY_BELOW_EYES;

	const idVec3 center = CarryCenter( ent );
	const float tooClose = TooClose( player );
	if ( tooClose > CARRY_HELD_BACK ) {
		// not in front of the eyes
		goal.z = Min( goal.z, eye.z - half.z - CARRY_BELOW_EYES );
	}
	goal.z = Max( goal.z, player->GetPhysics()->GetOrigin().z + half.z + CARRY_ABOVE_FEET );

	// stairs would stop it
	trace_t trace;
	const idVec3 toOrigin = physics->GetBounds().GetCenter() * axis;
	for ( float lift = CARRY_LIFT; lift > 10.0f; lift *= 0.5f ) {
		gameLocal.clip.Translation( trace, goal - toOrigin + idVec3( 0.0f, 0.0f, lift ), goal - toOrigin,
			physics->GetClipModel(), axis, MASK_SOLID, player );
		if ( trace.fraction > 0.0f ) {
			if ( trace.fraction < 1.0f && trace.c.entityNum == ENTITYNUM_WORLD ) {
				goal.z += lift * ( 1.0f - trace.fraction ) + 1.0f;
			}
			break;
		}
	}

	idVec3 way = goal - center;
	const float length = way.LengthFast();
	if ( length > CARRY_GONE_DISTANCE ) {
		return false;
	}

	// behind a corner, or held back by something
	gameLocal.clip.TracePoint( trace, eye, center, MASK_SOLID, player );
	if ( length < CARRY_LOST_DISTANCE && tooClose < CARRY_SQUEEZED && ( trace.fraction >= 1.0f || trace.c.entityNum == ent->entityNumber ) ) {
		carryLostTime = gameLocal.time;
	} else if ( gameLocal.time - carryLostTime > CARRY_LOST_TIME ) {
		return false;
	}

	// around the player, not through him
	float turn = idMath::AngleNormalize180( view.yaw - ( center - eye ).ToYaw() );
	if ( idMath::Fabs( turn ) > 135.0f && turn * carryTurn < 0.0f ) {
		// right behind him both ways are as short, so it stays with the one it took
		turn += turn < 0.0f ? 360.0f : -360.0f;
	}
	carryTurn = turn;
	const bool turning = idMath::Fabs( turn ) > CARRY_MAX_TURN;
	if ( turning ) {
		const float yaw = view.yaw - turn + ( turn < 0.0f ? -CARRY_MAX_TURN : CARRY_MAX_TURN );
		const idVec3 aside = eye + idAngles( 0.0f, yaw, 0.0f ).ToForward() * distance;
		way.x = aside.x - center.x;
		way.y = aside.y - center.y;
	}

	// what is heavy lags behind more
	const float followTime = ByWeight( FOLLOW_TIME_LIGHT, FOLLOW_TIME_HEAVY, ent );
	idVec3 velocity = way / ( turning ? FOLLOW_TIME_LIGHT : followTime );
	velocity.Truncate( CARRY_MAX_SPEED );
	velocity += player->GetPhysics()->GetLinearVelocity() + player->GetPhysics()->GetPushedLinearVelocity();
	// gravity pulls in the step to come
	velocity -= physics->GetGravity() * MS2SEC( gameLocal.msec );
	physics->SetLinearVelocity( velocity );

	idVec3 spin = vec3_origin;
	for ( int i = 0; i < 3; i++ ) {
		spin += physics->GetAxis()[i].Cross( axis[i] );
	}
	spin *= 0.5f / followTime;
	spin.Truncate( CARRY_MAX_SPIN );
	physics->SetAngularVelocity( spin );
	return true;
}

/*
================
idDragEntity::TooClose

	  how much closer to the player than it is held, seen from above
================
*/
float idDragEntity::TooClose( const idPlayer *player ) const {
	const idEntity *ent = carried.GetEntity();
	return CarryDistance( ent, carryAxis ) - ( CarryCenter( ent ) - player->GetPhysics()->GetOrigin() ).ToVec2().Length();
}

/*
================
idDragEntity::UpdateReleased

	  ends what letting go of an object began: it collides with the player again once the two are apart
================
*/
void idDragEntity::UpdateReleased( idPlayer *player ) {
	for ( int i = released.Num() - 1; i >= 0; i-- ) {
		idEntity *ent = released[i].ent.GetEntity();
		if ( !ent ) {
			released.RemoveIndex( i );
			continue;
		}
		if ( released[i].burst ) {
			// not in Collide, which the object's own physics calls
			released.RemoveIndex( i );
			ent->GetPhysics()->GetClipModel()->SetOwner( NULL );
			ent->Killed( player, player, 0, vec3_origin, 0 );
			continue;
		}
		if ( gameLocal.time - released[i].time > THROW_TIME || ent->GetPhysics()->IsAtRest() ) {
			released[i].thrown = false;
		}
		if ( released[i].thrown || gameLocal.time < released[i].solidTime ||
				ent->GetPhysics()->GetAbsBounds().Expand( 1.0f ).IntersectsBounds( player->GetPhysics()->GetAbsBounds() ) ) {
			continue;
		}
		ent->GetPhysics()->GetClipModel()->SetOwner( NULL );
		released.RemoveIndex( i );
	}
}

/*
================
idDragEntity::CarriedHit

	  Called by idMoveable::Collide for an object that the player owns. True if it may not do its usual damage.
================
*/
bool idDragEntity::CarriedHit( idPlayer *player, idEntity *ent, const trace_t &collision, const idVec3 &velocity ) {
	if ( carried.GetEntity() == ent ) {
		return true;
	}
	int index;
	for ( index = 0; index < released.Num(); index++ ) {
		if ( released[index].ent.GetEntity() == ent ) {
			break;
		}
	}
	if ( index == released.Num() || !released[index].thrown ) {
		return false;
	}
	const float speed = -( velocity * collision.c.normal );
	if ( speed < THROW_HIT_SPEED ) {
		return false;
	}

	if ( ent->IsType( idExplodingBarrel::Type ) ) {
		released[index].thrown = false;
		released[index].burst = true;
		return true;
	}

	idEntity *other = gameLocal.entities[ collision.c.entityNum ];
	if ( other && other != player && other->fl.takedamage ) {
		// one hit per throw, but it may bounce first
		released[index].thrown = false;
		const char *damage = ent->spawnArgs.GetString( "def_throwDamage", THROW_DAMAGE );
		const float scale = ByWeight( THROW_DAMAGE_LIGHT, THROW_DAMAGE_HEAVY, ent ) * Min( 1.0f, speed / THROW_FULL_SPEED );
		idVec3 dir = velocity;
		dir.Normalize();
		other->Damage( ent, player, dir, damage, scale, INVALID_JOINT );

		const idDict *damageDef = gameLocal.FindEntityDefDict( damage, false );
		const char *sound = damageDef ? damageDef->GetString( "snd_flesh" ) : "";
		if ( *sound && ( other->IsType( idActor::Type ) || other->IsType( idAFAttachment::Type ) ) ) {
			other->StartSoundShader( declManager->FindSound( sound ), SND_CHANNEL_BODY, 0, false, NULL );
		}
	}
	return true;
}

/*
================
idDragEntity::CarrySpeedScale
================
*/
float idDragEntity::CarrySpeedScale( void ) const {
	const idEntity *ent = carried.GetEntity();
	return ent ? 1.0f - CARRY_SLOWDOWN * CarryWeight( ent ) : 1.0f;
}

/*
================================================================================================

	idPlayer

================================================================================================
*/

/*
================
idPlayer::CanUseHands
================
*/
bool idPlayer::CanUseHands( void ) const {
	return g_carry.GetBool() && !gameLocal.isMultiplayer && health > 0 && !spectating && !noclip && !gameLocal.inCinematic &&
			!influenceActive && !objectiveSystemOpen && !af.IsActive() && !physicsObj.OnLadder() && !g_dragEntity.GetBool() &&
			!idAFEntity_Vehicle::DrivenBy( this );
}

/*
================
idPlayer::ToggleCarry

	  the key
================
*/
void idPlayer::ToggleCarry( void ) {
	if ( dragEntity.GetCarried() ) {
		dragEntity.Release( this, 0.0f );
		return;
	}
	if ( !CanUseHands() ) {
		return;
	}
	idEntity *ent = dragEntity.FindCarryable( this );
	if ( !ent ) {
		return;
	}
	dragEntity.PickUp( this, ent, idealWeapon );
	// a shot that is being fired is no throw
	buttonMask |= usercmd.buttons & BUTTON_ATTACK;
	usercmd.buttons &= ~BUTTON_ATTACK;

	if ( g_carryTips.GetInteger() > 0 ) {
		g_carryTips.SetInteger( 0 );
		HideTip();
		// KeysFromBinding returns the same buffer every time
		const idStr throwKey = common->KeysFromBinding( "_attack" );
		const idStr putDownKey = common->KeysFromBinding( "_impulse41" );
		ShowTip( spawnArgs.GetString( "text_infoTitle" ), va( "%s: throw\n%s: put down", throwKey.c_str(), putDownKey.c_str() ), true );
	}
}

/*
================
idPlayer::KeepFromCarried

	  Called before the player moves. What he carries passes through him, so this is all that keeps his eyes out of it.
================
*/
void idPlayer::KeepFromCarried( void ) {
	const idEntity *ent = dragEntity.GetCarried();
	if ( !ent ) {
		return;
	}
	const float tooClose = dragEntity.TooClose( this );
	if ( tooClose < CARRY_HELD_BACK || tooClose > CARRY_GONE_DISTANCE ) {
		return;
	}
	idVec3 towards = CarryCenter( ent ) - physicsObj.GetOrigin();
	towards.z = 0.0f;
	if ( towards.Normalize() < 1.0f ) {
		towards = idAngles( 0.0f, viewAngles.yaw, 0.0f ).ToForward();
	}

	const idMat3 yawAxis = idAngles( 0.0f, viewAngles.yaw, 0.0f ).ToMat3();
	const idVec3 right = -yawAxis[1];
	idVec3 move = yawAxis[0] * usercmd.forwardmove + right * usercmd.rightmove;
	move -= towards * Max( 0.0f, move * towards );
	usercmd.forwardmove = idMath::ClampChar( idMath::Ftoi( move * yawAxis[0] ) );
	usercmd.rightmove = idMath::ClampChar( idMath::Ftoi( move * right ) );

	// the gap is free to walk in, beyond that he has to step back
	const float away = Min( Max( 0.0f, tooClose - CARRY_GAP ) / CARRY_MAKE_ROOM_TIME, CARRY_MAKE_ROOM_SPEED );
	idVec3 velocity = physicsObj.GetLinearVelocity();
	velocity -= towards * Max( 0.0f, velocity * towards + away );
	physicsObj.SetLinearVelocity( velocity );
}

/*
================
idPlayer::UpdateCarry
================
*/
void idPlayer::UpdateCarry( void ) {
	dragEntity.UpdateReleased( this );

	const idEntity *ent = dragEntity.GetCarried();
	if ( ent ) {
		// choosing a weapon, the PDA included, needs the hands
		if ( !CanUseHands() || ent->IsHidden() || ent->IsBound() || ent->GetPhysics()->GetContents() == 0 ||
				dragEntity.GetCarryWeapon() != idealWeapon || !dragEntity.Steer( this ) ) {
			dragEntity.Release( this, 0.0f );
		} else if ( usercmd.buttons & BUTTON_ATTACK ) {
			dragEntity.Release( this, ByWeight( THROW_SPEED_LIGHT, THROW_SPEED_HEAVY, ent ) );
			// one press does one thing
			buttonMask |= BUTTON_ATTACK;
			usercmd.buttons &= ~BUTTON_ATTACK;
		}
		return;
	}

	// the key is new, so tell about it until it was used once
	if ( g_carryTips.GetInteger() > 0 && !tipUp && CanUseHands() && gameLocal.time > dragEntity.carryTipTime ) {
		dragEntity.carryTipTime = gameLocal.time + 250;
		if ( dragEntity.FindCarryable( this ) ) {
			dragEntity.carryTipTime = gameLocal.time + 30000;
			g_carryTips.SetInteger( g_carryTips.GetInteger() - 1 );
			ShowTip( spawnArgs.GetString( "text_infoTitle" ), va( "Press %s to pick this up", common->KeysFromBinding( "_impulse41" ) ), true );
		}
	}
}
