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
#include "renderer/ModelManager.h"
#include "idlib/geometry/JointTransform.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Actor.h"
#include "Player.h"
#include "Weapon.h"
#include "ai/AI.h"
#include "Game_local.h"
#include "BloodTracks.h"

// See BloodTracks.h. The file is the same in game and d3xp.

static idCVar g_bloodTracks( "g_bloodTracks", "2", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"bloody foot prints, and smears behind what drags itself along the floor (needs g_gore): 0 = off, 1 = prints of the player only, 2 = of monsters too", 0, 2 );
static idCVar g_bloodOnGun( "g_bloodOnGun", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much blood close kills splash onto the player's gun and hands; it dries within a minute (0 = none, needs g_gore)", 0.0f, 4.0f );

static const float	BLOOD_SQUARE		= 32.0f;	// side of a square of the hash
static const float	BLOOD_MAX_RADIUS	= 24.0f;	// so that the squares around a foot are enough
static const float	WET_PRINT			= 0.8f;		// what one print leaves on the foot
static const float	WET_DRY				= 0.09f;	// too little for a print: about ten steps of each foot
static const float	STRIDE_WALK			= 30.0f;	// from one foot to the other, units
static const float	STRIDE_RUN			= 44.0f;
static const float	STRIDE_CROUCH		= 20.0f;
static const float	FOOT_SIDE			= 5.0f;		// from the middle of the player
static const float	BOOT_LENGTH			= 13.0f;
static const float	SMEAR_STEP			= 12.0f;	// one decal per
static const float	SMEAR_JUMP			= 60.0f;
static const int	GUN_DRY_TIME		= 60000;	// decalInfo of the gun materials
static const float	GUN_RANGE			= 100.0f;	// blood flies this far
static const int	GUN_PER_FRAME		= 3;

idBloodTracks	bloodTracks;

/*
====================
idBloodTracks::idBloodTracks
====================
*/
idBloodTracks::idBloodTracks( void ) {
	checked = available = false;
	rnd.SetSeed( 0xb007 );
	Clear();
}

/*
====================
idBloodTracks::Clear
====================
*/
void idBloodTracks::Clear( void ) {
	checked = false;
	blood.Clear();
	bloodHash.Free();
	nextBlood = 0;
	walkers.Clear();
	drags.Clear();
	splashes.Clear();
	newSplashes = 0;
	newKind = BLOOD_RED;
	newTime = 0;
	gunHandle = -1;
	gun = NULL;
}

/*
====================
idBloodTracks::Enabled
====================
*/
bool idBloodTracks::Enabled( void ) {
	if ( !idGoreManager::Enabled() || !gameRenderWorld ) {
		return false;
	}
	if ( !checked ) {
		checked = true;
		const idMaterial *material = Material( "boot1", BLOOD_RED );
		available = material && !material->TestMaterialFlag( MF_DEFAULTED );
		if ( !available ) {
			gameLocal.Printf( "blood tracks are off: zz_d3remaster_tracks.pk4 is not installed\n" );
		}
	}
	return available;
}

/*
====================
idBloodTracks::Precache
====================
*/
void idBloodTracks::Precache( bloodKind_t kind ) const {
	if ( g_bloodTracks.GetInteger() <= 0 ) {
		return;
	}
	static const struct { const char *name; int count; } pictures[] = {
		{ "boot%d", 4 }, { "claw%d", 4 }, { "gun%d", 4 }, { "smear%d", 3 }, { "smear_thin%d", 2 }
	};
	for ( const auto &picture : pictures ) {
		for ( int i = 1; i <= picture.count; i++ ) {
			Material( va( picture.name, i ), kind );
		}
	}
}

/*
====================
idBloodTracks::Material
====================
*/
const idMaterial *idBloodTracks::Material( const char *name, bloodKind_t kind ) const {
	return declManager->FindMaterial( va( "d3remaster/gore/%stracks/%s", kind == BLOOD_GREEN ? "green/" : "", name ), false );
}

/*
===============================================================================

	Blood on the floor

===============================================================================
*/

/*
====================
BloodSquare
====================
*/
static int BloodSquare( const idHashIndex &hash, int x, int y ) {
	return hash.GenerateKey( (int)( ( (unsigned int)x * 73856093u ) >> 8 ), (int)( ( (unsigned int)y * 19349663u ) >> 8 ) );
}

/*
====================
idBloodTracks::AddBlood
====================
*/
void idBloodTracks::AddBlood( const idVec3 &pos, float radius, float strength, bloodKind_t kind ) {
	if ( g_bloodTracks.GetInteger() <= 0 || !Enabled() ) {
		return;
	}
	if ( blood.Num() == 0 ) {
		blood.SetGranularity( 512 );
		bloodHash.Clear( 1024, MAX_BLOOD );
	}
	int index = blood.Num();
	if ( index < MAX_BLOOD ) {
		blood.SetNum( index + 1, false );
	} else {
		index = nextBlood;
		nextBlood = ( nextBlood + 1 ) % MAX_BLOOD;
		const idVec3 &old = blood[index].pos;
		bloodHash.Remove( BloodSquare( bloodHash, (int)idMath::Floor( old.x / BLOOD_SQUARE ), (int)idMath::Floor( old.y / BLOOD_SQUARE ) ), index );
	}
	blood_t &b = blood[index];
	b.pos = pos;
	b.radius = Min( radius, BLOOD_MAX_RADIUS );
	b.strength = strength;
	b.kind = kind;
	bloodHash.Add( BloodSquare( bloodHash, (int)idMath::Floor( pos.x / BLOOD_SQUARE ), (int)idMath::Floor( pos.y / BLOOD_SQUARE ) ), index );
}

/*
====================
idBloodTracks::BloodAt
====================
*/
float idBloodTracks::BloodAt( const idVec3 &pos, float radius, bloodKind_t &kind ) const {
	if ( blood.Num() == 0 ) {
		return 0.0f;
	}
	const int x = (int)idMath::Floor( pos.x / BLOOD_SQUARE ), y = (int)idMath::Floor( pos.y / BLOOD_SQUARE );
	int keys[9], numKeys = 0;
	float found = 0.0f, most = 0.0f;
	for ( int i = 0; i < 9; i++ ) {
		const int key = BloodSquare( bloodHash, x + i % 3 - 1, y + i / 3 - 1 ) & ( bloodHash.GetHashSize() - 1 );
		bool seen = false;
		for ( int k = 0; k < numKeys && !seen; k++ ) {
			seen = keys[k] == key;		// two squares can share a chain, which must not count twice
		}
		if ( seen ) {
			continue;
		}
		keys[numKeys++] = key;
		for ( int j = bloodHash.First( key ); j >= 0; j = bloodHash.Next( j ) ) {
			const blood_t &b = blood[j];
			const idVec3 d = pos - b.pos;
			if ( idMath::Fabs( d.z ) > 12.0f || Square( d.x ) + Square( d.y ) > Square( b.radius + radius ) ) {
				continue;
			}
			found += b.strength;
			if ( b.strength > most ) {
				most = b.strength;
				kind = b.kind;
			}
			if ( found >= 1.0f ) {
				return 1.0f;
			}
		}
	}
	return found;
}

/*
===============================================================================

	Prints and smears

===============================================================================
*/

/*
====================
idBloodTracks::FindFloor

	Gratings are not solid, the clip brush on them is what one walks on
====================
*/
bool idBloodTracks::FindFloor( const idVec3 &pos, const idEntity *ignore, trace_t &tr ) const {
	if ( !gameLocal.clip.TracePoint( tr, pos + idVec3( 0.0f, 0.0f, 10.0f ), pos - idVec3( 0.0f, 0.0f, 14.0f ), CONTENTS_SOLID | CONTENTS_PLAYERCLIP, ignore ) ) {
		return false;
	}
	if ( tr.fraction <= 0.0f || tr.c.normal.z < 0.7f ) {
		return false;
	}
	const idEntity *ent = gameLocal.entities[tr.c.entityNum];
	return !ent || !ent->IsType( idActor::Type );
}

/*
====================
idBloodTracks::Project

	The top of the picture points ahead. idGameLocal::ProjectDecal only knows squares that are turned at random.
====================
*/
void idBloodTracks::Project( const idMaterial *material, const idVec3 &pos, const idVec3 &normal, const idVec3 &ahead, float length, float width, bool mirrored ) {
	static const float corners[4][2] = { { 1.0f, 1.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 1.0f, 0.0f } };
	const float depth = 6.0f;		// not down to the next step of a stair

	idVec3 along = ahead - normal * ( ahead * normal );
	if ( !material || !g_decals.GetBool() || along.Normalize() < 0.01f ) {
		return;
	}
	idVec3 left = normal.Cross( along );
	if ( mirrored ) {
		left = -left;
	}
	const idVec3 origin = pos + normal * depth;
	idFixedWinding winding;
	winding.Clear();
	for ( int i = 0; i < 4; i++ ) {
		const float s = corners[i][0], t = corners[i][1];
		winding += idVec5( pos - normal * depth + left * ( ( 0.5f - s ) * width ) + along * ( ( 0.5f - t ) * length ), idVec2( s, t ) );
	}
	idPlane plane;
	winding.GetPlane( plane );
	if ( plane.Distance( origin ) < 0.0f ) {
		winding.ReverseSelf();		// it has to face the point it is projected from
	}
	gameRenderWorld->ProjectDecalOntoWorld( winding, origin, true, depth * 0.5f, material, gameLocal.time );
}

/*
====================
idBloodTracks::IsDragging
====================
*/
bool idBloodTracks::IsDragging( const idEntity *ent ) const {
	const int spawnId = gameLocal.GetSpawnId( ent );
	for ( int i = 0; i < drags.Num(); i++ ) {
		if ( drags[i].spawnId == spawnId && gameLocal.time - drags[i].time < 500 ) {
			return true;
		}
	}
	return false;
}

/*
====================
idBloodTracks::Drag
====================
*/
void idBloodTracks::Drag( const idEntity *ent, int part, const idVec3 &point, float width, bool bleeds ) {
	if ( !ent || g_bloodTracks.GetInteger() <= 0 || !Enabled() ) {
		return;
	}
	const bloodKind_t own = bleeds ? idGoreManager::BloodOf( ent ) : BLOOD_NONE;
	const int spawnId = gameLocal.GetSpawnId( ent );
	int index = -1, oldest = 0;
	for ( int i = 0; i < drags.Num() && index < 0; i++ ) {
		if ( drags[i].spawnId == spawnId && drags[i].part == part ) {
			index = i;
		} else if ( drags[i].time < drags[oldest].time ) {
			oldest = i;
		}
	}
	if ( index < 0 ) {
		index = drags.Num() < MAX_DRAGS ? drags.Num() : oldest;
		if ( index == drags.Num() ) {
			drags.Alloc();
		}
		drags[index].spawnId = spawnId;
		drags[index].part = part;
		drags[index].last = point;
		drags[index].wet = 0.0f;
		drags[index].kind = BLOOD_RED;
	}
	drag_t &drag = drags[index];
	drag.time = gameLocal.time;
	const idVec3 way = point - drag.last;
	const float moved = way.Length();
	if ( moved < SMEAR_STEP ) {
		return;
	}
	const idVec3 from = drag.last;
	drag.last = point;
	trace_t tr;
	if ( moved > SMEAR_JUMP || !FindFloor( ( from + point ) * 0.5f, ent, tr ) ) {
		return;
	}
	const idVec3 floor = tr.c.point;
	bloodKind_t kind = BLOOD_RED;
	const float found = BloodAt( floor, width * 0.3f, kind );
	if ( found > drag.wet ) {
		drag.wet = found;
		drag.kind = kind;
	}
	if ( own != BLOOD_NONE ) {
		drag.wet = Max( drag.wet, 0.8f );
		drag.kind = own;
	}
	if ( drag.wet < WET_DRY ) {
		return;
	}
	// the ends of the picture are ragged, the pieces have to reach into each other
	const bool thin = drag.wet < 0.4f;
	Project( Material( thin ? va( "smear_thin%d", 1 + rnd.RandomInt( 2 ) ) : va( "smear%d", 1 + rnd.RandomInt( 3 ) ), drag.kind ),
		floor, tr.c.normal, way, moved * 1.5f + 10.0f, width * ( 0.9f + 0.2f * rnd.RandomFloat() ), rnd.RandomInt( 2 ) != 0 );
	// It takes off as much of a pool as it brings, so only blood of its own counts as new. Otherwise it would never run dry.
	if ( own != BLOOD_NONE ) {
		AddBlood( floor, width * 0.4f, 0.5f, own );
	}
	drag.wet *= 0.88f;
}

/*
===============================================================================

	Feet

===============================================================================
*/

/*
====================
idBloodTracks::InitWalker
====================
*/
void idBloodTracks::InitWalker( walker_t &walker, idActor *actor ) {
	walker.actor = actor;
	walker.numFeet = 0;
	walker.nextFoot = 0;
	walker.lastPos = actor->GetPhysics()->GetOrigin();
	walker.travelled = 0.0f;
	const idDict &args = actor->spawnArgs;
	const bool player = actor->IsType( idPlayer::Type );
	if ( !player ) {
		const int numLegs = Min( args.GetInt( "ik_numLegs" ), (int)MAX_FEET );
		for ( int i = 0; i < numLegs; i++ ) {
			const char *name = args.GetString( va( "ik_foot%d", i + 1 ) );
			const jointHandle_t joint = name[0] ? actor->GetAnimator()->GetJointHandle( name ) : INVALID_JOINT;
			if ( joint != INVALID_JOINT ) {
				walker.feet[walker.numFeet++].joint = joint;
			}
		}
	}
	const bool joints = walker.numFeet > 0;
	if ( !joints ) {
		walker.numFeet = 2;
	}
	for ( int i = 0; i < walker.numFeet; i++ ) {
		foot_t &foot = walker.feet[i];
		if ( !joints ) {
			foot.joint = INVALID_JOINT;
		}
		foot.wet = 0.0f;
		foot.kind = BLOOD_RED;
		foot.lowest = 1e6f;
		foot.lifted = false;
	}
	// "footprint" "boot", "claw", "point" or "none" in a def decides; else people wear boots, demons don't
	const char *print = args.GetString( "footprint" );
	const char *script = args.GetString( "scriptobject" );
	if ( print[0] ? !idStr::Icmp( print, "boot" ) : player || !actor->IsType( idAI::Type ) || idStr::FindText( script, "zombie", false ) >= 0
			|| idStr::FindText( script, "zsec", false ) >= 0 || idStr::FindText( script, "character", false ) >= 0 ) {
		walker.print = PRINT_BOOT;
		walker.length = BOOT_LENGTH;
	} else if ( walker.numFeet > 4 || !idStr::Icmp( print, "point" ) ) {
		walker.print = PRINT_POINT;
		walker.length = 4.0f;
	} else {
		walker.print = PRINT_CLAW;
		const idBounds &bounds = actor->GetPhysics()->GetBounds();
		walker.length = idMath::ClampFloat( 11.0f, 30.0f, ( bounds[1].x - bounds[0].x ) * 0.32f );
	}
	if ( !idStr::Icmp( print, "none" ) ) {
		walker.numFeet = 0;
	}
}

/*
====================
idBloodTracks::Step

	A foot comes down at pos
====================
*/
void idBloodTracks::Step( walker_t &walker, int index, const idVec3 &pos ) {
	idActor *actor = walker.actor.GetEntity();
	foot_t &foot = walker.feet[index];
	walker.travelled = 0.0f;
	walker.nextFoot = ( index + 1 ) % walker.numFeet;
	trace_t tr;
	if ( !FindFloor( pos, actor, tr ) ) {
		return;
	}
	const idVec3 floor = tr.c.point;
	bloodKind_t kind = foot.kind;
	const float found = BloodAt( floor, walker.length * 0.3f, kind );
	if ( found > foot.wet ) {
		foot.wet = found;
		foot.kind = kind;
	}
	if ( found > 0.6f || foot.wet < WET_DRY ) {
		return;		// nobody sees a print in a pool
	}
	const int stage = foot.wet > 0.6f ? 1 : ( foot.wet > 0.35f ? 2 : ( foot.wet > 0.19f ? 3 : 4 ) );
	idVec3 ahead = actor->IsType( idPlayer::Type ) ? static_cast<idPlayer *>( actor )->viewAngles.ToForward() : actor->viewAxis[0];
	ahead.z = 0.0f;
	ahead.Normalize();
	const bool left = ( index & 1 ) == 0;	// ik_foot1 is the left one
	const float out = left ? 7.0f : -7.0f;	// degrees, feet point outwards
	ahead = idAngles( 0.0f, out + 4.0f * rnd.CRandomFloat(), 0.0f ).ToMat3()[0] * idAngles( 0.0f, ahead.ToYaw(), 0.0f ).ToMat3();
	if ( walker.print == PRINT_POINT ) {
		Project( Material( va( "gun%d", 1 + rnd.RandomInt( 2 ) ), foot.kind ), floor, tr.c.normal, ahead, walker.length, walker.length, false );
	} else {
		Project( Material( va( walker.print == PRINT_BOOT ? "boot%d" : "claw%d", stage ), foot.kind ), floor, tr.c.normal, ahead,
			walker.length, walker.length * 0.5f, !left );
	}
	foot.wet *= WET_PRINT;
}

/*
====================
idBloodTracks::Walk

	Returns false when there is nothing left to do for this one
====================
*/
bool idBloodTracks::Walk( walker_t &walker ) {
	idActor *actor = walker.actor.GetEntity();
	if ( !actor || actor->health <= 0 || actor->IsHidden() || walker.numFeet <= 0 ) {
		return false;
	}
	const idVec3 origin = actor->GetPhysics()->GetOrigin();
	idVec3 way = origin - walker.lastPos;
	way.z = 0.0f;
	const float moved = way.Length();
	walker.lastPos = origin;
	float wettest = 0.0f;
	for ( int i = 0; i < walker.numFeet; i++ ) {
		wettest = Max( wettest, walker.feet[i].wet );
	}
	bloodKind_t kind;
	if ( wettest < WET_DRY && BloodAt( origin, BLOOD_SQUARE * 0.5f, kind ) <= 0.0f ) {
		return false;
	}
	if ( moved > 64.0f || !actor->GetPhysics()->HasGroundContacts() || IsDragging( actor ) ) {
		return true;	// teleported, jumps, or crawls
	}
	walker.travelled += moved;

	if ( walker.feet[0].joint == INVALID_JOINT ) {
		float stride = STRIDE_WALK;
		if ( actor->IsType( idPlayer::Type ) ) {
			const idPlayer *player = static_cast<const idPlayer *>( actor );
			const float speed = actor->GetPhysics()->GetLinearVelocity().ToVec2().Length();
			stride = static_cast<const idPhysics_Player *>( player->GetPhysics() )->IsCrouching() ? STRIDE_CROUCH : ( speed > pm_walkspeed.GetFloat() * 1.15f ? STRIDE_RUN : STRIDE_WALK );
		}
		const idVec3 forward = actor->IsType( idPlayer::Type ) ? idAngles( 0.0f, static_cast<const idPlayer *>( actor )->viewAngles.yaw, 0.0f ).ToForward() : actor->viewAxis[0];
		const idVec3 side = idVec3( -forward.y, forward.x, 0.0f ) * FOOT_SIDE;
		const int next = walker.nextFoot;
		// These steps are only guessed from the distance. One that happens to fall short of a puddle must not leave a runner
		// with clean boots, so both feet get wet wherever they pass over blood.
		for ( int i = 0; i < walker.numFeet; i++ ) {
			const float found = BloodAt( i & 1 ? origin - side : origin + side, walker.length * 0.3f, kind );
			if ( found > walker.feet[i].wet ) {
				walker.feet[i].wet = found;
				walker.feet[i].kind = kind;
			}
		}
		if ( walker.travelled >= stride ) {
			Step( walker, next, next & 1 ? origin - side : origin + side );
		}
		return true;
	}

	// A foot of a monster comes down when it was up and is about as low as it gets. Shuffling zombies hardly lift theirs:
	// after a long way without a step the next foot just takes one.
	const renderEntity_t *re = actor->GetRenderEntity();
	for ( int i = 0; i < walker.numFeet; i++ ) {
		foot_t &foot = walker.feet[i];
		idVec3 pos;
		idMat3 axis;
		if ( !actor->GetAnimator()->GetJointTransform( foot.joint, gameLocal.time, pos, axis ) ) {
			continue;
		}
		pos = re->origin + pos * re->axis;
		const float height = pos.z - origin.z;
		foot.lowest = Min( foot.lowest + 0.02f, height );
		foot.lifted |= height > foot.lowest + 2.5f;
		if ( height < foot.lowest + 2.5f ) {
			// feet slide: one that comes down next to a puddle still gets wet in it
			const float found = BloodAt( idVec3( pos.x, pos.y, origin.z ), walker.length * 0.3f, kind );
			if ( found > foot.wet ) {
				foot.wet = found;
				foot.kind = kind;
			}
		}
		const bool down = foot.lifted && height < foot.lowest + 1.0f;
		if ( down || ( walker.travelled > STRIDE_RUN && i == walker.nextFoot ) ) {
			foot.lifted = false;
			pos.z = origin.z;
			Step( walker, i, pos );
		}
	}
	return true;
}

/*
====================
idBloodTracks::FindWalkers

	Who came to blood. Looks at a quarter of them per 60 Hz tic: nobody crosses a pool in less.
====================
*/
void idBloodTracks::FindWalkers( void ) {
	for ( idEntity *ent = gameLocal.activeEntities.Next(); ent != NULL; ent = ent->activeNode.Next() ) {
		if ( ( ( ent->entityNumber + gameLocal.framenum60 ) & 3 ) != 0 || !ent->IsType( idActor::Type ) || ent->health <= 0 || ent->IsHidden() ) {
			continue;
		}
		if ( g_bloodTracks.GetInteger() < 2 && !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		bloodKind_t kind;
		if ( BloodAt( ent->GetPhysics()->GetOrigin(), BLOOD_SQUARE * 0.5f, kind ) <= 0.0f ) {
			continue;
		}
		bool known = false;
		for ( int i = 0; i < walkers.Num() && !known; i++ ) {
			known = walkers[i].actor.GetEntity() == ent;
		}
		if ( !known ) {
			InitWalker( walkers.Alloc(), static_cast<idActor *>( ent ) );
		}
	}
}

/*
===============================================================================

	The gun

===============================================================================
*/

/*
====================
idBloodTracks::Splash
====================
*/
void idBloodTracks::Splash( const idVec3 &origin, float amount, bloodKind_t kind ) {
	const float scale = g_bloodOnGun.GetFloat();
	const idPlayer *player = gameLocal.GetLocalPlayer();
	// the mesh overlays from before the decal volumes take whole triangles of the gun, which the liquid paints black
	if ( scale <= 0.0f || !cvarSystem->GetCVarBool( "r_decalVolumes" ) || kind == BLOOD_NONE || !player || player->health <= 0 || pm_thirdPerson.GetBool() || !Enabled() ) {
		return;
	}
	const idVec3 way = origin - player->firstPersonViewOrigin;
	const float distance = way.Length();
	if ( distance >= GUN_RANGE || ( distance > 24.0f && way * player->firstPersonViewAxis[0] < distance * 0.1f ) ) {
		return;
	}
	const float expected = 2.2f * scale * ( 1.0f - distance / GUN_RANGE ) * idMath::Sqrt( Max( amount, 0.0f ) );
	const int count = idMath::Ftoi( expected + rnd.RandomFloat() );
	if ( count > 0 ) {
		newSplashes = Min( newSplashes + count, (int)MAX_SPLASHES / 2 );
		newKind = kind;
		newTime = gameLocal.time;
	}
}

/*
====================
idBloodTracks::DrawSplash

	From a splash in the space of its joint to the model as it is posed now
====================
*/
void idBloodTracks::DrawSplash( const splash_t &splash, const renderEntity_t *re ) const {
	if ( splash.joint >= re->numJoints ) {
		return;
	}
	const idJointMat &joint = re->joints[splash.joint];
	const idMat3 axis = joint.ToMat3();
	const idVec3 pos = joint.ToVec3() + splash.pos * axis;
	const idVec3 dir = splash.dir * axis;
	idVec3 a, b;
	dir.NormalVectors( a, b );
	float s, c;
	idMath::SinCos( splash.angle, s, c );
	idPlane planes[2];
	planes[0] = ( a * c + b * s ) * ( 1.0f / splash.size );
	planes[1] = ( b * c - a * s ) * ( 1.0f / splash.size );
	for ( int i = 0; i < 2; i++ ) {
		planes[i][3] = 0.5f - planes[i].Normal() * pos;
	}
	gameRenderWorld->ProjectOverlay( gunHandle, planes, Material( va( "gun%d", 1 + splash.picture ), splash.kind ), splash.time );
}

/*
====================
idBloodTracks::PlaceSplash

	The place is looked for from the player's eyes, so that every splash is one the player can see. Blood that only hit the
	far side of the gun would be true to life and wasted.
====================
*/
bool idBloodTracks::PlaceSplash( idWeapon *weapon ) {
	const idPlayer *player = gameLocal.GetLocalPlayer();
	const renderEntity_t *re = weapon->GetRenderEntity();
	const idVec3 eye = player->firstPersonViewOrigin;
	const idMat3 &view = player->firstPersonViewAxis;
	idVec3 ray = view[0] + view[1] * ( 0.35f - 1.15f * rnd.RandomFloat() ) - view[2] * ( 0.05f + 0.6f * rnd.RandomFloat() );
	ray.Normalize();
	modelTrace_t tr;
	if ( !gameRenderWorld->ModelTrace( tr, gunHandle, eye, eye + ray * 64.0f, 0.0f ) || tr.jointNumber < 0 || tr.jointNumber >= re->numJoints ) {
		return false;
	}
	int onGun = 0, oldest = -1;
	for ( int i = 0; i < splashes.Num(); i++ ) {
		if ( splashes[i].gun == gun ) {
			onGun++;
			if ( oldest < 0 || splashes[i].time < splashes[oldest].time ) {
				oldest = i;
			}
		}
	}
	if ( onGun >= MAX_SPLASHES ) {
		return true;	// as bloody as it gets, until some of it is dry
	}
	idVec3 dir = ray * 0.4f - tr.normal * 0.6f;
	dir.Normalize();
	const idJointMat &joint = re->joints[tr.jointNumber];
	const idMat3 toModel = re->axis.Transpose(), toJoint = joint.ToMat3().Transpose();
	splash_t splash;
	splash.gun = gun;
	splash.joint = (jointHandle_t)tr.jointNumber;
	splash.pos = ( ( tr.point - re->origin ) * toModel - joint.ToVec3() ) * toJoint;
	splash.dir = dir * toModel * toJoint;
	splash.size = 1.6f + 3.4f * Square( rnd.RandomFloat() );
	splash.angle = rnd.RandomFloat() * idMath::TWO_PI;
	splash.picture = rnd.RandomInt( 4 );
	splash.kind = newKind;
	splash.time = gameLocal.time;
	splashes.Append( splash );
	DrawSplash( splash, re );
	return true;
}

/*
====================
idBloodTracks::ThinkGun
====================
*/
void idBloodTracks::ThinkGun( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	idWeapon *weapon = player ? player->weapon.GetEntity() : NULL;
	const renderEntity_t *re = weapon ? weapon->GetRenderEntity() : NULL;
	const qhandle_t handle = weapon ? weapon->GetModelDefHandle() : -1;
	if ( handle < 0 || !re->hModel || !re->joints ) {
		gunHandle = -1;		// put away: what was on it is gone from the renderer, but not from the list
		gun = NULL;
		newSplashes = 0;
		return;
	}
	for ( int i = splashes.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time - splashes[i].time >= GUN_DRY_TIME ) {
			splashes.RemoveIndex( i );
		}
	}
	if ( handle != gunHandle || re->hModel != gun ) {
		gunHandle = handle;
		gun = re->hModel;
		for ( int i = 0; i < splashes.Num(); i++ ) {
			if ( splashes[i].gun == gun ) {
				DrawSplash( splashes[i], re );
			}
		}
	}
	if ( newSplashes > 0 ) {
		if ( gameLocal.time - newTime > 400 ) {
			newSplashes = 0;	// there was no gun to hit
			return;
		}
		int placed = 0;
		for ( int tries = 0; tries < GUN_PER_FRAME * 2 && placed < GUN_PER_FRAME && newSplashes > 0; tries++ ) {
			if ( PlaceSplash( weapon ) ) {
				placed++;
				newSplashes--;
			}
		}
	}
}

/*
====================
idBloodTracks::Think
====================
*/
void idBloodTracks::Think( void ) {
	if ( gameLocal.isMultiplayer || !Enabled() ) {
		return;
	}
	if ( g_bloodTracks.GetInteger() > 0 ) {
		if ( blood.Num() > 0 ) {
			FindWalkers();
		}
		for ( int i = walkers.Num() - 1; i >= 0; i-- ) {
			if ( !Walk( walkers[i] ) ) {
				walkers.RemoveIndex( i );
			}
		}
	} else {
		walkers.SetNum( 0, false );
	}
	ThinkGun();
}
