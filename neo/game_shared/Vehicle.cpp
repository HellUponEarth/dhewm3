/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Vehicles the player drives: what id's vehicle classes (AFEntity.cpp) were missing for that.
//
//   idAFEntity_Vehicle        the driver: getting in and out, the camera, the head lights, what gets run over
//   idAFEntity_VehicleSimple  a hull on four suspensions. Its engine, brakes and springs come from the entityDef;
//                             Jolt drives it (physics/JoltRagdoll.cpp), without g_physicsJolt it just stands there.
//   idPlayer                  the keys, and what a driver's weapon does
//
// To make another vehicle write an entityDef and an articulated figure, there is no code per vehicle. docs/Vehicles.md
// lists the keys. Vehicles without "drivable" stay as id left them.

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "script/Script_Thread.h"
#include "Entity.h"
#include "Game_local.h"
#include "Light.h"
#include "Player.h"
#include "SmokeParticles.h"
#include "ai/AI.h"
#include "AFEntity.h"

static idCVar g_vehicles( "g_vehicles", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"look at a vehicle and press attack to drive it; 0 = vehicles are only scenery" );
static idCVar g_vehicleChaseCamera( "g_vehicleChaseCamera", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"1 = see the vehicle you drive from behind, 0 = look out of it; attack switches while driving" );

static const float	STEER_FAST			= 0.3f;		// share of the steering angle that is left at top speed
static const float	TURN_AROUND_SPEED	= 25.0f;	// faster than this the key for the other direction brakes
static const float	PARKING_SPEED		= 12.0f;	// slower than this the hand brake holds a vehicle nobody moves
static const float	ROLLING_BRAKE		= 0.06f;	// share of the brakes that slows it down without any key
static const float	HAND_BRAKE_FORCE	= 1.5f;		// of the rear wheels, times the brakes
static const float	WHEEL_WIDTH			= 0.6f;		// of its radius, unless the entityDef says it
static const float	DUST_SPEED			= 120.0f;
static const int	DUST_INTERVAL		= 50;		// milliseconds
static const int	ENGINE_SOUND_INTERVAL = 100;	// milliseconds
static const float	ENGINE_SOUND_SPEED	= 5.0f;		// how fast it follows the engine, share per second
static const float	EXIT_GAP			= 6.0f;		// between the hull and who got out
static const float	RUN_OVER_LEAD		= 0.06f;	// seconds it looks ahead, a standing actor stops it like a wall
static const int	RUN_OVER_AGAIN		= 500;		// milliseconds until the same actor is hurt again
static const float	THROWN_SPEED		= 60.0f;	// a change by more than this in one step was a collision
static const float	ACTOR_REACH			= 16.0f;	// how far from the hull an actor that just hit it can be
static const float	CAMERA_SIZE			= 6.0f;

/*
================
IsTimeFor

	  Once per interval, however long a step of the game is
================
*/
static bool IsTimeFor( int interval ) {
	return gameLocal.time / interval != gameLocal.previousTime / interval;
}

/*
================================================================================================

	idAFEntity_Vehicle: the driver

================================================================================================
*/

/*
================
idAFEntity_Vehicle::~idAFEntity_Vehicle
================
*/
idAFEntity_Vehicle::~idAFEntity_Vehicle( void ) {
	// Entities bound to a removed one are removed with it. "player" isn't used: at the end of a level that one may
	// be gone first.
	for ( idEntity *ent = GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->GetBindMaster() == this && ent->IsType( idPlayer::Type ) ) {
			ent->Unbind();
			ent->Show();
			break;
		}
	}
}

/*
================
idAFEntity_Vehicle::DrivenBy
================
*/
idAFEntity_Vehicle *idAFEntity_Vehicle::DrivenBy( const idEntity *ent ) {
	idEntity *master = ent ? ent->GetBindMaster() : NULL;
	if ( !master || !master->IsType( idAFEntity_Vehicle::Type ) ) {
		return NULL;
	}
	idAFEntity_Vehicle *vehicle = static_cast<idAFEntity_Vehicle *>( master );
	return vehicle->player == ent ? vehicle : NULL;
}

/*
================
idAFEntity_Vehicle::IsDrivable

	  id's own suspension only stands, there is no engine without Jolt
================
*/
bool idAFEntity_Vehicle::IsDrivable( void ) const {
	return drivable && !player && g_vehicles.GetBool() && !gameLocal.isMultiplayer && !gameLocal.isCoop && af.GetPhysics()->IsJoltVehicle();
}

/*
================
idAFEntity_Vehicle::SpawnHeadlights
================
*/
void idAFEntity_Vehicle::SpawnHeadlights( void ) {
	const idKeyValue *kv = spawnArgs.MatchPrefix( "def_headlight" );
	while ( kv ) {
		const idVec3 offset = spawnArgs.GetVector( va( "headlight%s", kv->GetKey().c_str() + strlen( "def_headlight" ) ) );
		idDict args;
		idEntity *light;
		args.Set( "classname", kv->GetValue() );
		args.SetVector( "origin", renderEntity.origin + offset * renderEntity.axis );
		args.SetMatrix( "rotation", renderEntity.axis );
		args.SetBool( "start_off", true );
		if ( gameLocal.SpawnEntityDef( args, &light ) && light ) {
			light->BindToBody( this, 0, true );
		}
		kv = spawnArgs.MatchPrefix( "def_headlight", kv );
	}
}

/*
================
idAFEntity_Vehicle::SwitchLights
================
*/
void idAFEntity_Vehicle::SwitchLights( bool on ) {
	for ( idEntity *ent = GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->GetBindMaster() == this && ent->IsType( idLight::Type ) ) {
			if ( on ) {
				static_cast<idLight *>( ent )->On();
			} else {
				static_cast<idLight *>( ent )->Off();
			}
		}
	}
}

/*
================
idAFEntity_Vehicle::FindExit

	  A free place beside the vehicle with nothing solid on the way there, the driver's door first
================
*/
bool idAFEntity_Vehicle::FindExit( idVec3 &origin ) const {
	static const float directions[][3] = { { 0, 1, 0 }, { 0, -1, 0 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 } };
	static const float heights[] = { 0.0f, 24.0f, 56.0f };
	const idPhysics *hull = GetPhysics();
	const idMat3 &axis = hull->GetAxis();
	const idVec3 center = hull->GetAbsBounds().GetCenter();
	const idBounds body = player->GetPhysics()->GetBounds();
	const float radius = body[1].x * idMath::SQRT_TWO + EXIT_GAP;
	const idVec3 side = spawnArgs.GetVector( "exitSize", "0 0 0" );		// half the size with its wheels
	idVec3 half = ( hull->GetBounds()[1] - hull->GetBounds()[0] ) * 0.5f;
	for ( int i = 0; i < 3; i++ ) {
		half[i] = Max( half[i], side[i] );
	}

	for ( int i = 0; i < 5; i++ ) {
		idVec3 way( directions[i][0] * ( half.x + radius ), directions[i][1] * ( half.y + radius ), 0.0f );
		way = way * axis;
		for ( int j = 0; j < 3; j++ ) {
			trace_t trace;
			idVec3 place = center + way;
			place.z = hull->GetAbsBounds()[directions[i][2] > 0.0f ? 1 : 0].z + 1.0f + heights[j];
			gameLocal.clip.TraceBounds( trace, place, place, body, MASK_PLAYERSOLID, this );
			if ( trace.fraction < 1.0f ) {
				continue;
			}
			gameLocal.clip.TracePoint( trace, center, place + idVec3( 0.0f, 0.0f, body[1].z * 0.5f ), MASK_PLAYERSOLID, this );
			if ( trace.fraction >= 1.0f ) {
				origin = place;
				return true;
			}
		}
	}
	return false;
}

/*
================
idAFEntity_Vehicle::GetIn
================
*/
void idAFEntity_Vehicle::GetIn( idPlayer *driver ) {
	idVec3 origin = eyesOffset;
	idMat3 axis;

	player = driver;
	exitKey = true;		// it has to be released first
	if ( eyesJoint != INVALID_JOINT ) {
		animator.GetJointTransform( eyesJoint, gameLocal.time, origin, axis );
	}
	player->GetPhysics()->SetOrigin( renderEntity.origin + origin * renderEntity.axis );
	player->GetPhysics()->SetLinearVelocity( vec3_origin );
	player->BindToBody( this, 0, true );

	af.GetPhysics()->SetComeToRest( false );
	af.GetPhysics()->Activate();
	BecomeActive( TH_THINK );

	if ( drivable ) {
		idAngles view = player->viewAngles;
		view.yaw = renderEntity.axis[0].ToYaw();
		view.pitch = view.roll = 0.0f;
		player->SetViewAngles( view );
		SwitchLights( true );
		StartSound( "snd_engine", SND_CHANNEL_BODY, 0, false, NULL );
	}
}

/*
================
idAFEntity_Vehicle::GetOut

	  false: there is no room beside it
================
*/
bool idAFEntity_Vehicle::GetOut( void ) {
	idVec3 origin;
	bool found = true;

	if ( drivable ) {
		player->GetPhysics()->DisableClip();
		found = FindExit( origin );
		player->GetPhysics()->EnableClip();
		// a dead driver goes in any case
		if ( !found && player->health > 0 ) {
			return false;
		}
	}
	idPlayer *driver = player;
	player = NULL;
	driver->Unbind();
	driver->Show();
	if ( drivable ) {
		if ( found ) {
			driver->GetPhysics()->SetOrigin( origin );
		}
		driver->GetPhysics()->SetLinearVelocity( GetPhysics()->GetLinearVelocity() );
		SwitchLights( false );
		StopSound( SND_CHANNEL_BODY, false );
		StartSound( "snd_engine_off", SND_CHANNEL_BODY, 0, false, NULL );
	}
	af.GetPhysics()->SetComeToRest( true );
	return true;
}

/*
================
idAFEntity_Vehicle::Damage

	  A shot at the vehicle is a shot at who sits in it, idPlayer::CalcDamagePoints takes off what the hull keeps
================
*/
void idAFEntity_Vehicle::Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir,
								const char *damageDefName, const float damageScale, const int location ) {
	if ( !drivable ) {
		idAFEntity_Base::Damage( inflictor, attacker, dir, damageDefName, damageScale, location );
	} else if ( player && player != attacker ) {
		player->Damage( inflictor, attacker, dir, damageDefName, damageScale, INVALID_JOINT );
	}
}

/*
================
idAFEntity_Vehicle::GetDamageShare
================
*/
float idAFEntity_Vehicle::GetDamageShare( void ) const {
	return drivable ? spawnArgs.GetFloat( "driverDamage", "0.4" ) : 1.0f;
}

/*
================
idAFEntity_Vehicle::RunOver

	  Living actors are obstacles that nothing moves, so those in the way are hurt just before the hull reaches them.
	  The dead ones are ragdolls, which it hits by itself.
================
*/
void idAFEntity_Vehicle::RunOver( void ) {
	const char *damageDef = spawnArgs.GetString( "def_run_over" );
	const idPhysics *hull = GetPhysics();
	const idVec3 velocity = hull->GetLinearVelocity();
	const float speed = velocity.Length();
	const float fullSpeed = spawnArgs.GetFloat( "runOverSpeed", "300" );
	if ( !damageDef[0] || speed < fullSpeed * 0.3f ) {
		return;
	}

	const idMat3 toLocal = hull->GetAxis().Transpose();
	const idVec3 lead = velocity * RUN_OVER_LEAD;
	idBounds path = hull->GetBounds();
	path.AddBounds( path.Translate( lead * toLocal ) );
	idBounds area = hull->GetAbsBounds();
	area.AddBounds( area.Translate( lead ) );

	idEntity *touched[MAX_GENTITIES];
	const int num = gameLocal.clip.EntitiesTouchingBounds( area, CONTENTS_BODY, touched, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		idEntity *ent = touched[i];
		if ( ent == player || !ent->IsType( idActor::Type ) || ent->health <= 0 || !ent->fl.takedamage || ent->IsHidden() ) {
			continue;
		}
		const idBounds &body = ent->GetPhysics()->GetAbsBounds();
		const idVec3 center = body.GetCenter() - hull->GetOrigin();
		const float radius = ( body[1].x - body[0].x ) * 0.5f;
		if ( center * velocity <= 0.0f || !path.Expand( radius ).ContainsPoint( center * toLocal ) ) {
			continue;
		}
		if ( runOver.GetEntity() == ent && gameLocal.time < runOverTime + RUN_OVER_AGAIN ) {
			continue;
		}
		runOver = ent;
		runOverTime = gameLocal.time;
		StartSound( "snd_run_over", SND_CHANNEL_ANY, 0, false, NULL );
		ent->Damage( this, player ? static_cast<idEntity *>( player ) : this, velocity / speed, damageDef, speed / fullSpeed, INVALID_JOINT );
	}
}

/*
================
idAFEntity_Vehicle::HoldAgainstActors

	  Nothing moves a living actor, so to the physics an imp that leaps at the vehicle is a wall coming at full speed,
	  which would throw it back. An actor may stop the vehicle, but not push it away.
================
*/
void idAFEntity_Vehicle::HoldAgainstActors( void ) {
	idPhysics *hull = GetPhysics();
	const idVec3 before = lastVelocity;
	lastVelocity = hull->GetLinearVelocity();
	if ( ( lastVelocity - before ).LengthSqr() < Square( THROWN_SPEED ) ) {
		return;
	}
	idEntity *touched[MAX_GENTITIES];
	const int num = gameLocal.clip.EntitiesTouchingBounds( hull->GetAbsBounds().Expand( ACTOR_REACH ), CONTENTS_BODY, touched, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		if ( touched[i] == player || !touched[i]->IsType( idActor::Type ) || touched[i]->health <= 0 || touched[i]->IsHidden() ) {
			continue;
		}
		// what is left of the way it was going
		idVec3 way = before;
		const float speed = way.Normalize();
		lastVelocity = way * idMath::ClampFloat( 0.0f, speed, lastVelocity * way );
		hull->SetLinearVelocity( lastVelocity );
		hull->SetAngularVelocity( vec3_origin );
		return;
	}
}

/*
================
idAFEntity_Vehicle::HasChaseCamera
================
*/
bool idAFEntity_Vehicle::HasChaseCamera( void ) const {
	return drivable && g_vehicleChaseCamera.GetBool();
}

/*
================
idAFEntity_Vehicle::GetChaseView

	  Behind the vehicle, where the driver looks. They turn along with it (idEntity::UpdateFromPhysics).
================
*/
void idAFEntity_Vehicle::GetChaseView( const idAngles &viewAngles, idVec3 &origin, idMat3 &axis ) const {
	idAngles angles( idMath::ClampFloat( -25.0f, 60.0f, viewAngles.pitch ), viewAngles.yaw, 0.0f );
	const float distance = spawnArgs.GetFloat( "chaseDistance", "260" );
	const idVec3 center = GetPhysics()->GetAbsBounds().GetCenter() + idVec3( 0.0f, 0.0f, spawnArgs.GetFloat( "chaseHeight", "60" ) );
	const idBounds bounds( idVec3( -CAMERA_SIZE, -CAMERA_SIZE, -CAMERA_SIZE ), idVec3( CAMERA_SIZE, CAMERA_SIZE, CAMERA_SIZE ) );
	trace_t trace;

	angles.pitch += spawnArgs.GetFloat( "chasePitch", "8" );
	axis = angles.ToMat3();
	gameLocal.clip.TraceBounds( trace, center, center - axis[0] * distance, bounds, MASK_SOLID, this );
	origin = trace.endpos;
}

/*
================
idAFEntity_Vehicle::DriverKeys

	  Called by the driver every frame
================
*/
void idAFEntity_Vehicle::DriverKeys( const usercmd_t &cmd, int oldButtons ) {
	const bool leave = cmd.upmove < 0;
	if ( ( cmd.buttons & BUTTON_ATTACK ) && !( oldButtons & BUTTON_ATTACK ) ) {
		g_vehicleChaseCamera.SetBool( !g_vehicleChaseCamera.GetBool() );
	}
	if ( leave && !exitKey ) {
		Use( player );
	}
	exitKey = leave;
}

/*
================
idAFEntity_Vehicle::Save
================
*/
void idAFEntity_Vehicle::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile, "driver" );
	savefile->WriteObject( player );
	savefile->WriteFloat( steerAngle );
	savefile->WriteBool( exitKey );
	runOver.Save( savefile );
	savefile->WriteInt( runOverTime );
}

/*
================
idAFEntity_Vehicle::Restore
================
*/
void idAFEntity_Vehicle::Restore( idRestoreGame *savefile ) {
	ReadSpawnArgs();
	idRestoreBlock block( savefile, "driver" );
	if ( block.Found() ) {
		savefile->ReadObject( reinterpret_cast<idClass *&>( player ) );
		savefile->ReadFloat( steerAngle );
		savefile->ReadBool( exitKey );
		runOver.Restore( savefile );
		savefile->ReadInt( runOverTime );
	}
	lastVelocity = GetPhysics()->GetLinearVelocity();
}

/*
================================================================================================

	idAFEntity_VehicleSimple: the engine

================================================================================================
*/

/*
================
idAFEntity_VehicleSimple::SpawnEngine

	  From what one can imagine, top speed and accelerations in units, to the torques of an engine and brakes
================
*/
void idAFEntity_VehicleSimple::SpawnEngine( void ) {
	idPhysics_AF *physics = af.GetPhysics();
	topSpeed = spawnArgs.GetFloat( "topSpeed" );
	if ( topSpeed <= 0.0f ) {
		return;
	}
	// the figure only knows its whole mass from the first step on
	float mass = 0.0f;
	for ( int i = 0; i < physics->GetNumBodies(); i++ ) {
		mass += physics->GetMass( i );
	}
	const float acceleration = spawnArgs.GetFloat( "acceleration", "300" );
	const float brakes = spawnArgs.GetFloat( "brakes", "500" );

	physVehicleDesc_t engine;
	engine.Init( 0 );
	engine.gearRatio = engine.maxRPM * ( idMath::TWO_PI / 60.0f ) * wheelRadius / ( topSpeed * PHYS_LAST_GEAR );
	engine.engineTorque = mass * acceleration * wheelRadius / ( PHYS_FIRST_GEAR * engine.gearRatio );
	engine.maxTilt = DEG2RAD( spawnArgs.GetFloat( "maxTilt", "50" ) );
	engine.wheelMask = MASK_SOLID;
	physics->SetVehicle( engine );

	for ( int i = 0; i < 4; i++ ) {
		const bool front = i < 2;
		physWheelDesc_t wheel;
		memset( &wheel, 0, sizeof( wheel ) );
		wheel.radius = wheelRadius;
		wheel.width = spawnArgs.GetFloat( "wheelWidth", va( "%f", wheelRadius * WHEEL_WIDTH ) );
		wheel.suspensionFrequency = spawnArgs.GetFloat( "springFrequency", "1.6" );
		wheel.suspensionDamping = spawnArgs.GetFloat( "springDamping", "0.5" );
		wheel.maxSteerAngle = front ? DEG2RAD( spawnArgs.GetFloat( "steerAngle", "30" ) ) : 0.0f;
		wheel.brakeTorque = mass * brakes * wheelRadius * 0.25f;
		wheel.handBrakeTorque = front ? 0.0f : wheel.brakeTorque * HAND_BRAKE_FORCE;
		wheel.grip = spawnArgs.GetFloat( "grip", "1" );
		wheel.driven = front || spawnArgs.GetBool( "fourWheelDrive", "1" );
		suspension[i]->SetWheel( wheel );
	}
}

/*
================
idAFEntity_VehicleSimple::Drive

	  the keys, or the hand brake if nobody sits in it
================
*/
void idAFEntity_VehicleSimple::Drive( void ) {
	if ( topSpeed <= 0.0f ) {
		return;
	}
	idPhysics_AF *physics = af.GetPhysics();
	if ( !player || player->health <= 0 ) {
		physics->DriveVehicle( 0.0f, 0.0f, 0.0f, 1.0f );
		return;
	}
	const float speed = physics->GetLinearVelocity() * physics->GetAxis()[0];
	const float key = player->usercmd.forwardmove * ( 1.0f / 127.0f );
	float drive = 0.0f, brake = 0.0f, handBrake = player->usercmd.upmove > 0 ? 1.0f : 0.0f;
	if ( key == 0.0f ) {
		brake = ROLLING_BRAKE;
		if ( idMath::Fabs( speed ) < PARKING_SPEED ) {
			handBrake = 1.0f;
		}
	} else if ( key * speed < 0.0f && idMath::Fabs( speed ) > TURN_AROUND_SPEED ) {
		brake = idMath::Fabs( key );
	} else {
		drive = key;
	}
	const float steerLimit = spawnArgs.GetFloat( "steerAngle", "30" );
	physics->DriveVehicle( drive, steerLimit > 0.0f ? steerAngle / steerLimit : 0.0f, brake, handBrake );

	// no pitch in this sound system: the engine gets louder instead
	const float work = idMath::ClampFloat( 0.0f, 1.0f, idMath::Fabs( speed ) / topSpeed * 0.6f + idMath::Fabs( drive ) * 0.4f );
	engineSound += ( work - engineSound ) * Min( 1.0f, ENGINE_SOUND_SPEED * MS2SEC( gameLocal.msec ) );
	if ( refSound.referenceSound && IsTimeFor( ENGINE_SOUND_INTERVAL ) ) {
		const float idle = spawnArgs.GetFloat( "engineVolumeIdle", "-10" ), full = spawnArgs.GetFloat( "engineVolume", "0" );
		refSound.referenceSound->FadeSound( SND_CHANNEL_BODY, idle + ( full - idle ) * engineSound, 0.1f );
	}
}

/*
================
idAFEntity_VehicleSimple::GetSteerLimit

	  Full lock at full speed only ends in a spin
================
*/
float idAFEntity_VehicleSimple::GetSteerLimit( void ) const {
	if ( topSpeed <= 0.0f ) {
		return idAFEntity_Vehicle::GetSteerLimit();
	}
	const float fast = Min( af.GetPhysics()->GetLinearVelocity().LengthFast() / topSpeed, 1.0f );
	return spawnArgs.GetFloat( "steerAngle", "30" ) * ( 1.0f - ( 1.0f - STEER_FAST ) * idMath::Sqrt( fast ) );
}

/*
================
idAFEntity_VehicleSimple::RaiseDust
================
*/
void idAFEntity_VehicleSimple::RaiseDust( void ) {
	if ( topSpeed <= 0.0f || !dustSmoke || !IsTimeFor( DUST_INTERVAL ) ||
			af.GetPhysics()->GetLinearVelocity().LengthSqr() < Square( DUST_SPEED ) ) {
		return;
	}
	// the front wheels run in the same tracks
	for ( int i = 2; i < 4; i++ ) {
		if ( suspension[i]->IsOnGround() ) {
			const contactInfo_t &ground = suspension[i]->GetGround();
			gameLocal.smokeParticles->EmitSmoke( dustSmoke, gameLocal.time, gameLocal.random.RandomFloat(), ground.point, ground.normal.ToMat3()
#ifdef _D3XP
				, timeGroup
#endif
				);
		}
	}
}

/*
================================================================================================

	Who is in a vehicle

================================================================================================
*/

/*
================
idActor::IsOutOfSight

	  Hidden from its enemies. A driver is hidden, too, but everybody can see the vehicle.
================
*/
bool idActor::IsOutOfSight( void ) const {
	return fl.hidden && !idAFEntity_Vehicle::DrivenBy( this );
}

/*
================
idPlayer::Weapon_Vehicle

	  The gun is down, attack gets in
================
*/
void idPlayer::Weapon_Vehicle( void ) {
	StopFiring();
	weapon.GetEntity()->LowerWeapon();

	idAFEntity_Vehicle *driven = idAFEntity_Vehicle::DrivenBy( this );
	if ( driven ) {
		driven->DriverKeys( usercmd, oldButtons );
	} else if ( ( usercmd.buttons & BUTTON_ATTACK ) && !( oldButtons & BUTTON_ATTACK ) ) {
		HideTip();
		UseVehicle();
		if ( idAFEntity_Vehicle::DrivenBy( this ) ) {
			// KeysFromBinding returns the same buffer every time
			const idStr brake = common->KeysFromBinding( "_moveUp" );
			const idStr leave = common->KeysFromBinding( "_moveDown" );
			const idStr camera = common->KeysFromBinding( "_attack" );
			ShowTip( spawnArgs.GetString( "text_infoTitle" ), va( "%s: hand brake\n%s: get out\n%s: change view", brake.c_str(), leave.c_str(), camera.c_str() ), true );
		}
	}
	// one press does one thing
	buttonMask |= usercmd.buttons & BUTTON_ATTACK;
}

/*
================
idPlayer::FocusVehicle

	  Says how to drive the vehicle the player looks at, once per look
================
*/
void idPlayer::FocusVehicle( idAFEntity_Vehicle *oldVehicle ) {
	if ( focusVehicle && focusVehicle != oldVehicle && focusVehicle->IsDrivable() ) {
		ShowTip( spawnArgs.GetString( "text_infoTitle" ), va( "Press %s to drive", common->KeysFromBinding( "_attack" ) ), true );
	}
}
