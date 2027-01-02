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

	idGoreManager: where blood starts and what it stains, see Gore.h.

	A hit:					WoundHit
	A body bursts:			GibBurst
	Stains:					FluidStain on the level, FluidBodyStain on bodies
	How much of it all:		g_gore, Amount

===============================================================================
*/

#include "sys/platform.h"

#include "idlib/geometry/JointTransform.h"
#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Player.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"
#include "GoreSounds.h"
#include "BloodTracks.h"
#include "Tear.h"

// one setting for blood, wounds, guts and organs, see GoreLevel.h
static idCVar g_gore( "g_gore", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"how much gore there is, blood, wounds and guts: 0 = off (original blood effects), 1 = standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x", 0, 5 );

static idCVar g_bloodKinds( "g_bloodKinds", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"spiders bleed green, and lost souls just explode, without blood, wounds or pieces (0 = all monsters bleed red)" );

static idCVar g_bodyBlood( "g_bodyBlood", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much blood runs down bodies from their wounds and stains skin and clothes, living or dead (0 = only a streak where liquid blood touches a dead body)", 0.0f, 3.0f );
static idCVar g_bloodExitWounds( "g_bloodExitWounds", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"blood spurts out of the far side of a body, where the shot leaves it (0 = out of the side that was hit)" );

static idCVar g_bodySoak( "g_bodySoak", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far blood spreads over a body around each wound while it bleeds (0 = a small stain that doesn't grow)", 0.0f, 3.0f );
static idCVar g_bloodPools( "g_bloodPools", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how large the pools get that spread under bleeding bodies (0 = none)", 0.0f, 3.0f );
static idCVar g_bloodScannedStains( "g_bloodScannedStains", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"blood leaves stains with scanned shapes on floors (needs zz_d3r_blood_stains.pk4; 0, or without the pack = the drawn ones, as on walls)" );

static const float	SPRAY_SPEED		= 360.0f;	// units per second
static const float	SPLAT_SIZE		= 20.0f;	// stains bigger than this are pools
static const float	CEILING_RANGE	= 512.0f;	// highest ceiling blood is thrown up to
static const int	GROUND_DROPS	= 7;		// scanned stains in their pack, see tools/gore/scanned_stains.py
static const int	GROUND_FLOORS	= 4;
static const int	MAX_RUNS		= 256;
static const int	RUN_STEPS		= 3;
static const int	MAX_TRAILS		= 64;		// blood running down bodies
static const int	MAX_BODY_TRAILS	= 10;		// on one body
static const int	TRAIL_STEPS		= 8;		// per frame: each one traces against the model
static const int	MAX_SOAKS		= 64;		// patches that still grow
static const int	MAX_BODY_SOAKS	= 10;
static const int	SOAK_TIME		= 150;		// ms between two looks at one
static const int	MAX_POOLS		= 64;		// that can still grow; their stains stay
static const float	POOL_SPEED		= 2.5f;		// units per second the edge creeps on
static const float	POOL_RADIUS		= 24.0f;	// largest at g_bloodPools 1 and the Standard amount of gore
static const float	POOL_DROP		= 9.0f;		// least blood that shows on the floor, as gorePool_t::blood
static const float	TRAIL_STEP		= 1.2f;		// units
static const float	TRAIL_PIECE		= 7.0f;		// longest straight piece

idGoreManager	goreManager;

/*
====================
GoreDecalMaterial

	Lit and wet; older gore packs only have the unlit ones
====================
*/
static const idMaterial *GoreDecalMaterial( const char *name, bloodKind_t kind ) {
	if ( kind == BLOOD_GREEN ) {
		return declManager->FindMaterial( va( "d3remaster/gore/green/%s", name ), false );
	}
	const idMaterial *wet = declManager->FindMaterial( va( "d3remaster/gore/wet/%s", name ), false );
	return wet ? wet : declManager->FindMaterial( va( "d3remaster/gore/%s", name ), false );
}

/*
====================
GroundDecalMaterial

	A scanned stain for the floor, NULL without the pack
====================
*/
static const idMaterial *GroundDecalMaterial( const char *name, bloodKind_t kind ) {
	return declManager->FindMaterial( va( "d3remaster/gore/%sground/splat_%s", kind == BLOOD_GREEN ? "green/" : "", name ), false );
}

/*
====================
MaxDecals

	Decals projected per frame: each one costs CPU time
====================
*/
static int MaxDecals( void ) {
	return 64 << ( idMath::ClampInt( 1, 3, g_gore.GetInteger() ) - 1 );
}

/*
====================
GoreGravityDir

	Direction of gravity (maps can change it)
====================
*/
static idVec3 GoreGravityDir( void ) {
	idVec3 g = gameLocal.GetGravity();
	if ( g.Normalize() < 0.001f ) {
		g.Set( 0.0f, 0.0f, -1.0f );
	}
	return g;
}

/*
====================
idGoreManager::idGoreManager
====================
*/
idGoreManager::idGoreManager( void ) {
	rnd.SetSeed( 0x60e5eed );
	decalsThisFrame = 0;
	lastSkinId = 0;
	lastEntryTime = -1;
	lastThinkTime = 0;
}

/*
====================
idGoreManager::Enabled
====================
*/
bool idGoreManager::Enabled( void ) {
	return g_gore.GetInteger() > 0 && g_bloodEffects.GetBool();
}

/*
====================
idGoreManager::Clear
====================
*/
void idGoreManager::Clear( void ) {
	runs.Clear();
	trails.Clear();
	soaks.Clear();
	pools.Clear();
	lastThinkTime = 0;
	bloodFluid.Clear();
	bloodTracks.Clear();
}

/*
====================
idGoreManager::Precache

	The first stain of each kind loaded its pictures in the middle of the fight, and the game waits for the render thread
	before it touches an image. A list of its own, because the names are put together where the blood lands.
====================
*/
void idGoreManager::Precache( void ) const {
	if ( !Enabled() || gameLocal.isMultiplayer ) {
		return;
	}
	const bloodKind_t kinds[] = { BLOOD_RED, BLOOD_GREEN };
	for ( int k = 0; k < 2; k++ ) {
		for ( int i = 1; i <= 4; i++ ) {
			GoreDecalMaterial( va( "splat_floor%d", i ), kinds[k] );
			GoreDecalMaterial( va( "splat_drop%d", i ), kinds[k] );
		}
		if ( g_bloodScannedStains.GetBool() ) {
			for ( int i = 1; i <= GROUND_DROPS; i++ ) {
				GroundDecalMaterial( va( "drop%d", i ), kinds[k] );
			}
			for ( int i = 1; i <= GROUND_FLOORS; i++ ) {
				GroundDecalMaterial( va( "floor%d", i ), kinds[k] );
			}
		}
		GoreDecalMaterial( "ceiling", kinds[k] );
		GoreDecalMaterial( "wallrun", kinds[k] );
		bloodTracks.Precache( kinds[k] );
	}
}

/*
====================
idGoreManager::Level
====================
*/
int idGoreManager::Level( void ) const {
	return idMath::ClampInt( 0, 5, g_gore.GetInteger() );
}

/*
====================
idGoreManager::Amount
====================
*/
float idGoreManager::Amount( void ) const {
	return (float)( 1 << ( idMath::ClampInt( 1, 5, g_gore.GetInteger() ) - 1 ) );
}

/*
====================
idGoreManager::Spread

	How far patches and pools spread: 1 at Standard, 2.5 at 16X. Blood covers an area, so sizes grow slower than Amount().
	What follows from the size of a wound isn't scaled with it: wounds get larger with g_gore themselves.
====================
*/
float idGoreManager::Spread( void ) const {
	return idMath::Pow( Amount(), 1.0f / 3.0f );
}

/*
====================
idGoreManager::IsBlood
====================
*/
bool idGoreManager::IsBlood( const char *splatName ) {
	return idStr::FindText( splatName, "d3remaster/gore/", false ) == 0 || idStr::FindText( splatName, "splat", false ) >= 0 ||
		idStr::FindText( splatName, "blood", false ) >= 0;
}

/*
====================
idGoreManager::BloodOfArgs
====================
*/
bloodKind_t idGoreManager::BloodOfArgs( const idDict &args ) {
	// Levels have their own versions of the monsters (caverns_vagary1) with the same script object.
	static const struct {
		const char *	name;
		bloodKind_t		kind;
	} monsters[] = {
		{ "trite", BLOOD_GREEN }, { "tick", BLOOD_GREEN }, { "vagary", BLOOD_GREEN },
		{ "lostsoul", BLOOD_NONE }, { "forgotten", BLOOD_NONE }
	};
	if ( !g_bloodKinds.GetBool() || gameLocal.isMultiplayer ) {
		return BLOOD_RED;
	}
	const char *kind = args.GetString( "blood_kind" );
	if ( kind[0] != '\0' ) {
		return idStr::Icmp( kind, "green" ) == 0 ? BLOOD_GREEN : ( idStr::Icmp( kind, "none" ) == 0 ? BLOOD_NONE : BLOOD_RED );
	}
	const char *script = args.GetString( "scriptobject" );
	if ( idStr::Icmpn( script, "monster_", 8 ) == 0 ) {
		for ( int i = 0; i < (int)( sizeof( monsters ) / sizeof( monsters[0] ) ); i++ ) {
			if ( idStr::FindText( script, monsters[i].name, false ) >= 0 ) {
				return monsters[i].kind;
			}
		}
	}
	return BLOOD_RED;
}

/*
====================
idGoreManager::BloodOf
====================
*/
bloodKind_t idGoreManager::BloodOf( const idEntity *ent ) {
	if ( ent && ent->IsType( idAFAttachment::Type ) && static_cast<const idAFAttachment *>( ent )->GetBody() ) {
		ent = static_cast<const idAFAttachment *>( ent )->GetBody();	// a head bleeds like its body
	}
	return ent ? BloodOfArgs( ent->spawnArgs ) : BLOOD_RED;
}

/*
====================
idGoreManager::SetBlood
====================
*/
void idGoreManager::SetBlood( idDict &args, bloodKind_t kind ) {
	if ( kind != BLOOD_RED ) {
		args.Set( "blood_kind", kind == BLOOD_GREEN ? "green" : "none" );
	}
}

/*
====================
idGoreManager::CeilingReachSpeed

	Launch speed that carries a drop from origin up to the ceiling above it (minSpeed when there is
	no ceiling within CEILING_RANGE).
====================
*/
float idGoreManager::CeilingReachSpeed( const idVec3 &origin, float minSpeed ) {
	const idVec3 up = -GoreGravityDir();
	trace_t tr;
	if ( !gameLocal.clip.TracePoint( tr, origin, origin + up * CEILING_RANGE, CONTENTS_SOLID, NULL ) ) {
		return minSpeed;
	}
	const float height = ( tr.endpos - origin ) * up;
	const float g = Max( gameLocal.GetGravity().Length(), 1.0f );
	// v^2 = 2 g h, with some to spare so the drops still hit hard
	return Max( minSpeed, idMath::Sqrt( 2.0f * g * Max( height, 0.0f ) ) * ( 1.15f + 0.25f * rnd.RandomFloat() ) );
}

/*
====================
idGoreManager::WoundHit

	A shot that goes through the body takes the blood along: it spurts out of the far side, the way the shot went. Where the
	shot went in the cloth is only soaked and some drops run down. What doesn't go through, like a fist, makes the blood come
	out where it hit. With g_bloodWoundSpeed nothing spurts but arteries, which idBloodFluid::AddWound() finds.
====================
*/
void idGoreManager::WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir, const idDict *damageDef ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d.Set( 0.0f, 0.0f, 1.0f );
	}
	// the player's own wounds stay small: that blood is right in front of the eyes
	const bool own = ent->IsType( idPlayer::Type ) && ent->entityNumber == gameLocal.localClientNum;
	// a separate head has a skin of its own, but its hits arrive here as those of the body
	idAnimatedEntity *skin = ent;
	for ( idEntity *part = ent->GetNextTeamEntity(); part && tearManager.ignoreHits; part = part->GetNextTeamEntity() ) {
		if ( part->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( part )->GetBody() == ent ) {
			skin = static_cast<idAnimatedEntity *>( part );
			break;
		}
	}
	jointHandle_t exitJoint;
	idVec3 exit;
	idAnimatedEntity *exitSkin = NULL;
	if ( damageDef && joint != INVALID_JOINT && !own && g_bloodExitWounds.GetBool() && idTearManager::GoesThrough( *damageDef ) ) {
		if ( tearManager.FindExit( skin, origin, d, exitJoint, exit ) ) {
			exitSkin = skin;
		} else if ( skin != ent && tearManager.FindExit( ent, origin, d, exitJoint, exit ) ) {
			exitSkin = ent;		// the throat belongs to the head, the back of the neck to the body
		}
	}
	if ( exitSkin ) {
		// the pellets of a shotgun all come in one frame: not all of them soak the cloth
		if ( lastEntryTime != gameLocal.time || rnd.RandomFloat() < 0.3f ) {
			BodyBlood( skin, origin, -d, 1.0f, BloodOf( ent ) );
		}
		lastEntryTime = gameLocal.time;
		bloodWound_t wound;
		wound.ent = exitSkin;
		wound.joint = exitJoint;
		wound.origin = exit;
		wound.dir = d + GoreGravityDir() * 0.15f;
		wound.radius = 1.6f;
		wound.flow = 2.0f;
		wound.seconds = 14.0f;
		wound.through = true;
		wound.entry = origin;
		bloodFluid.AddWound( wound );
		if ( bloodFluid.WoundSpeed() <= 0.0f ) {
			bloodFluid.Burst( exitSkin, exit + d * 0.5f, d, 0.3f, SPRAY_SPEED * 0.8f, 1.0f );
		}
		return;
	}
	if ( joint != INVALID_JOINT ) {
		bloodWound_t wound;
		wound.ent = ent;
		wound.joint = joint;
		wound.origin = origin;
		wound.dir = GoreGravityDir() * 0.25f - d;
		wound.radius = 1.2f;
		wound.flow = own ? 0.6f : 2.0f;
		wound.seconds = own ? 2.0f : 14.0f;
		bloodFluid.AddWound( wound );
	}
	if ( bloodFluid.WoundSpeed() > 0.0f ) {
		return;
	}
	// narrow: wide bursts are lone drops, which make many stains and little liquid
	bloodFluid.Burst( ent, origin, d, 0.18f, SPRAY_SPEED * 0.8f, own ? 0.3f : 1.0f );
	if ( !own && !bloodFluid.Reach() && rnd.RandomFloat() < 0.5f ) {
		bloodFluid.Burst( ent, origin, -GoreGravityDir(), 0.15f, CeilingReachSpeed( origin, SPRAY_SPEED * 0.8f ), 0.6f );
	}
}

/*
====================
idGoreManager::GibBurst

	The body's blood goes in all directions at once, biased up and along the blow.
====================
*/
void idGoreManager::GibBurst( idEntity *ent, const idVec3 &dir, const idDict &damageDef ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	// the monster's own blood, else the damage def's. A body that bursts always bleeds, also if neither names one.
	const char *splat = ent->spawnArgs.RandomPrefix( "mtr_splat_flesh", rnd );
	if ( splat[0] == '\0' ) {
		splat = damageDef.RandomPrefix( "mtr_splat_flesh", rnd );
	}
	if ( splat[0] != '\0' && !IsBlood( splat ) ) {
		return;
	}
	const idVec3 center = ent->GetPhysics()->GetAbsBounds().GetCenter();
	const float speed = SPRAY_SPEED * 1.3f;
	const idVec3 up = -GoreGravityDir();
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d = up;
	}
	bloodFluid.Burst( ent, center, up, 1.0f, speed * 0.8f, 12.0f, true );
	bloodFluid.Burst( ent, center, d, 0.6f, speed, 10.0f, true );
	bloodFluid.Burst( ent, center, up, 0.3f, CeilingReachSpeed( center, speed ), 8.0f, true );
}

/*
====================
idGoreManager::AddTrail
====================
*/
void idGoreManager::AddTrail( idEntity *ent, float seconds ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	bloodWound_t wound;
	wound.ent = ent;
	wound.joint = INVALID_JOINT;
	wound.origin = ent->GetPhysics()->GetAbsBounds().GetCenter();
	wound.dir = -GoreGravityDir();
	wound.radius = 1.8f;
	wound.flow = 3.0f;
	wound.seconds = Min( seconds, 6.0f );
	bloodFluid.AddWound( wound );
}

/*
====================
idGoreManager::GutSpill
====================
*/
void idGoreManager::GutSpill( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	idVec3 out = dir;
	if ( out.Normalize() < 0.001f ) {
		out.Zero();
	}
	idVec3 pour = out * 0.4f + GoreGravityDir();
	pour.Normalize();
	WoundHit( ent, joint, origin, pour );
	bloodWound_t wound;
	wound.ent = ent;
	wound.joint = joint;
	wound.origin = origin;
	wound.dir = pour;
	wound.radius = 4.0f;
	wound.flow = 10.0f;
	wound.seconds = 16.0f;
	bloodFluid.AddWound( wound );
}

/*
====================
idGoreManager::FluidStain

	A place 3D blood flowed over: pools on the floor, soaked stains on the ceiling, drops everywhere else. They join
	where they overlap.
====================
*/
void idGoreManager::FluidStain( const idVec3 &pos, const idVec3 &normal, float size, bloodKind_t kind ) {
	if ( !g_decals.GetBool() || decalsThisFrame >= MaxDecals() ) {
		return;
	}
	const float down = -( normal * GoreGravityDir() );
	if ( down > 0.7f ) {
		goreSounds.Drip( pos, normal );
	}
	const char *name;
	if ( down > 0.7f && size >= SPLAT_SIZE * 1.2f ) {
		name = va( "splat_floor%d", 1 + rnd.RandomInt( 4 ) );
	} else if ( down < -0.7f && size >= SPLAT_SIZE * 0.8f ) {
		name = "ceiling";
	} else {
		name = va( "splat_drop%d", 1 + rnd.RandomInt( 4 ) );
	}
	const idMaterial *splat = NULL;
	if ( down > 0.7f && g_bloodScannedStains.GetBool() ) {
		const bool large = size >= SPLAT_SIZE * 1.2f;
		splat = GroundDecalMaterial( va( large ? "floor%d" : "drop%d", 1 + rnd.RandomInt( large ? GROUND_FLOORS : GROUND_DROPS ) ), kind );
	}
	if ( !splat ) {
		splat = GoreDecalMaterial( name, kind );
	}
	if ( splat ) {
		decalsThisFrame++;
		gameLocal.ProjectDecal( pos, -normal, Max( 2.0f * size, 8.0f ), true, size, splat->GetName(), rnd.RandomFloat() * 360.0f );
		if ( down > 0.7f ) {
			bloodTracks.AddBlood( pos, size * 0.3f, idMath::ClampFloat( 0.2f, 1.0f, size / 24.0f ), kind );	// feet get wet here
		}
	}
}

/*
====================
idGoreManager::FluidBodyStain

	Blood running down the side of a body, as overlays on its animated model, so the streak moves with it. Kept in the
	model's space so it can still grow once the body has moved.
====================
*/
void idGoreManager::FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir, bloodKind_t kind ) {
	const renderEntity_t *re = ent ? ent->GetRenderEntity() : NULL;
	if ( !re || runs.Num() >= MAX_RUNS || !re->hModel || re->hModel->IsDynamicModel() != DM_CACHED ) {
		return;		// overlays only go on animated md5 models
	}
	if ( g_bodyBlood.GetFloat() > 0.0f ) {
		AddBodyTrail( ent, pos - dir * 6.0f, pos + dir * 10.0f, 0.6f + 0.5f * rnd.RandomFloat(), 6.0f + 14.0f * rnd.RandomFloat(), 0, kind );
		return;
	}
	goreRun_t &run = runs.Alloc();
	run.ent = ent;
	re->axis.ProjectVector( pos - re->origin, run.pos );
	re->axis.ProjectVector( dir, run.dir );
	run.width = 3.0f + rnd.RandomFloat() * 3.0f;
	run.length = ( 14.0f + rnd.RandomFloat() * 22.0f ) * idMath::Sqrt( Amount() );
	run.kind = kind;
	run.step = 0;
	run.nextTime = gameLocal.time + 150 + rnd.RandomInt( 250 );
}

/*
====================
idGoreManager::BodyRunOverlay

	The picture of a streak projected onto the model: s across the streak, t from its top (0) down the body
	(1), along the world's down direction as seen from the shot.
====================
*/
bool idGoreManager::BodyRunOverlay( idEntity *ent, const idVec3 &localPos, const idVec3 &localDir, float width, float length, bloodKind_t kind ) {
	const idMaterial *material = GoreDecalMaterial( "wallrun", kind );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !material || !re || ent->GetModelDefHandle() < 0 || !re->hModel || re->hModel->IsDynamicModel() != DM_CACHED ) {
		return false;
	}
	// down in model space, across the shot direction
	idVec3 down;
	re->axis.ProjectVector( GoreGravityDir(), down );
	idVec3 into = localDir;
	if ( into.Normalize() < 0.001f ) {
		return false;
	}
	down -= into * ( down * into );
	if ( down.Normalize() < 0.3f ) {
		return false;	// shot from straight above or below: nothing runs across the view
	}
	const idVec3 side = down.Cross( into );

	idPlane planes[2];
	const idVec3 sAxis = side * ( 1.0f / width );
	const idVec3 tAxis = down * ( 1.0f / length );
	planes[0] = sAxis;
	planes[0][3] = -( localPos * sAxis ) + 0.5f;
	planes[1] = tAxis;
	planes[1][3] = -( localPos * tAxis ) + 0.05f;	// the top of the image a little above the wound
	gameRenderWorld->ProjectOverlay( ent->GetModelDefHandle(), planes, material );
	ent->UpdateVisuals();
	return true;
}

/*
====================
idGoreManager::ThinkRuns
====================
*/
void idGoreManager::ThinkRuns( void ) {
	for ( int i = runs.Num() - 1; i >= 0; i-- ) {
		goreRun_t &run = runs[i];
		if ( gameLocal.time < run.nextTime ) {
			continue;
		}
		run.step++;
		idEntity *ent = run.ent.GetEntity();
		if ( !ent || ent->IsHidden() || !BodyRunOverlay( ent, run.pos, run.dir, run.width, run.length * run.step / RUN_STEPS, run.kind ) || run.step >= RUN_STEPS ) {
			runs.RemoveIndex( i );
			continue;
		}
		// slower as it goes, like blood running out of momentum
		run.nextTime = gameLocal.time + 500 + run.step * 350 + rnd.RandomInt( 400 );
	}
}

/*
====================
SkinStain

	One stain on the skin at a point. down: the long side of it, in world space like the rest
====================
*/
static void SkinStain( idEntity *ent, const idMaterial *material, const idVec3 &point, const idVec3 &normal, const idVec3 &down, float width, float length, int joint, int shape, int id ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	idVec3 localPoint, n, t;
	re->axis.ProjectVector( point - re->origin, localPoint );
	re->axis.ProjectVector( normal, n );
	re->axis.ProjectVector( down, t );
	t -= n * ( t * n );
	if ( !material || t.Normalize() < 0.01f ) {
		return;
	}
	const idVec3 s = t.Cross( n );
	idPlane planes[2];
	planes[0] = s * ( 1.0f / width );
	planes[0][3] = 0.5f - ( localPoint * s ) / width;
	planes[1] = t * ( 1.0f / length );
	planes[1][3] = 0.5f - ( localPoint * t ) / length;
	gameRenderWorld->ProjectSkinOverlay( ent->GetModelDefHandle(), planes, material, localPoint, n, joint, shape, id );
	ent->UpdateVisuals();
}

/*
====================
SkinTrace

	Where a line meets the skin of an animated model
====================
*/
static bool SkinTrace( idEntity *ent, const idVec3 &from, const idVec3 &to, modelTrace_t &tr ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	return ent->GetModelDefHandle() >= 0 && re->hModel && re->joints && re->hModel->IsDynamicModel() == DM_CACHED &&
		gameRenderWorld->ModelTrace( tr, ent->GetModelDefHandle(), from, to, 0.0f ) && tr.jointNumber >= 0 && tr.jointNumber < re->numJoints;
}

/*
====================
idGoreManager::AddBodyTrail

	Blood starts to run where the line from..to meets the skin
====================
*/
bool idGoreManager::AddBodyTrail( idEntity *ent, const idVec3 &from, const idVec3 &to, float width, float length, int delay, bloodKind_t kind ) {
	int onBody = 0;
	for ( int i = 0; i < trails.Num(); i++ ) {
		onBody += trails[i].ent.GetEntity() == ent;
	}
	modelTrace_t tr;
	if ( trails.Num() >= MAX_TRAILS || onBody >= MAX_BODY_TRAILS || !SkinTrace( ent, from, to, tr ) ) {
		return false;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	const idJointMat &joint = re->joints[tr.jointNumber];
	const idMat3 axis = joint.ToMat3() * re->axis;
	goreTrail_t &trail = trails.Alloc();
	trail.ent = ent;
	trail.joint = (jointHandle_t)tr.jointNumber;
	axis.ProjectVector( tr.point - ( re->origin + joint.ToVec3() * re->axis ), trail.pos );
	axis.ProjectVector( tr.normal, trail.normal );
	trail.start = trail.pos;
	trail.piece = ++lastSkinId;
	trail.bead = ++lastSkinId;
	trail.width = width;
	trail.left = trail.total = length;
	trail.speed = 9.0f + 9.0f * rnd.RandomFloat();
	trail.kind = kind;
	trail.nextTime = gameLocal.time + delay;
	return true;
}

/*
====================
idGoreManager::BodyBlood
====================
*/
void idGoreManager::BodyBlood( idEntity *ent, const idVec3 &origin, const idVec3 &out, float flow, bloodKind_t kind, float seconds ) {
	const float amount = g_bodyBlood.GetFloat();
	if ( !Enabled() || amount <= 0.0f || !ent || ent->IsHidden() || !ent->GetRenderEntity() || ( ent->IsType( idPlayer::Type ) && ent->entityNumber == gameLocal.localClientNum ) ) {
		return;
	}
	const idVec3 from = out * 10.0f, to = out * -14.0f;
	modelTrace_t tr;
	if ( SkinTrace( ent, origin + from, origin + to, tr ) ) {
		if ( g_bodySoak.GetFloat() > 0.0f ) {
			AddSoak( ent, tr, flow, seconds, idMath::FtoiFast( ( 2.0f * Spread() + 1.5f * idMath::Sqrt( flow ) ) * amount ), kind );
			return;
		}
		// the cloth around the hole is soaked, a bit further down than to the sides
		const float size = ( 2.5f + 1.2f * idMath::Sqrt( flow ) + 1.5f * rnd.RandomFloat() ) * idMath::Sqrt( amount );
		SkinStain( ent, GoreDecalMaterial( "splat_drop1", kind ), tr.point + GoreGravityDir() * ( size * 0.2f ), tr.normal, GoreGravityDir() + out * 0.01f, size, size * 1.5f, tr.jointNumber,
			idRenderWorld::SKIN_SOAKED, 0 );
	}
	// a few single drops with clean cloth between them. The first one goes far, the others dry up sooner
	const idVec3 side = out.Cross( GoreGravityDir() );
	const int num = idMath::ClampInt( 1, 8, idMath::FtoiFast( ( 1.5f + idMath::Sqrt( flow ) + rnd.RandomFloat() ) * amount ) );
	for ( int i = 0; i < num; i++ ) {
		const idVec3 start = origin + side * ( i ? 3.5f * rnd.CRandomFloat() : 0.0f );
		AddBodyTrail( ent, start + from, start + to, ( i ? 0.6f : 0.9f ) + 0.3f * rnd.RandomFloat(),
			i ? 5.0f + 16.0f * rnd.RandomFloat() : 26.0f + 14.0f * rnd.RandomFloat(), i * 700 + rnd.RandomInt( 400 ), kind );
	}
}

/*
=======
================
idGoreManager::AddSoak
================
*/
void idGoreManager::AddSoak( idEntity *ent, const modelTrace_t &tr, float flow, float seconds, int numTrails, bloodKind_t kind ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	const float part = ent->IsType( idAFAttachment::Type ) ? 0.6f : 1.0f;		// heads are small
	const float scale = part * idMath::Sqrt( g_bodySoak.GetFloat() );
	const float most = ( 6.0f * Spread() + 3.0f * idMath::Sqrt( flow ) + 2.0f * rnd.RandomFloat() ) * scale;
	const int endTime = gameLocal.time + SEC2MS( seconds );
	int nearest = -1, oldest = -1, onBody = 0;
	float nearestDist = idMath::INFINITY;
	for ( int i = 0; i < soaks.Num(); i++ ) {
		goreSoak_t &soak = soaks[i];
		if ( oldest < 0 || soak.endTime < soaks[oldest].endTime ) {
			oldest = i;
		}
		if ( soak.ent.GetEntity() != ent || soak.joint >= re->numJoints ) {
			continue;
		}
		onBody++;
		const idJointMat &joint = re->joints[soak.joint];
		const float dist = ( re->origin + ( joint.ToVec3() + soak.pos * joint.ToMat3() ) * re->axis - tr.point ).Length();
		if ( dist < nearestDist ) {
			nearestDist = dist;
			nearest = i;
		}
	}
	if ( nearest >= 0 && ( nearestDist < soaks[nearest].most * 0.35f || onBody >= MAX_BODY_SOAKS ) ) {
		// hit there again: the same patch gets larger
		goreSoak_t &soak = soaks[nearest];
		soak.most = Max( soak.most, Min( soak.most + 0.25f * most, ( 13.0f + 5.0f * Spread() ) * scale ) );
		soak.startTime = gameLocal.time;
		soak.endTime = Max( soak.endTime, endTime );
		soak.trails = Min( soak.trails + 1, 8 );
		return;
	}
	if ( soaks.Num() >= MAX_SOAKS ) {
		soaks.RemoveIndex( oldest );
	}
	const idJointMat &joint = re->joints[tr.jointNumber];
	const idMat3 axis = joint.ToMat3() * re->axis;
	if ( idMath::Fabs( axis.Determinant() ) < 0.5f ) {
		return;
	}
	idVec3 down = GoreGravityDir() - tr.normal * ( GoreGravityDir() * tr.normal );
	if ( down.Normalize() < 0.05f ) {
		idVec3 other;
		tr.normal.NormalVectors( down, other );
	}
	goreSoak_t &soak = soaks.Alloc();
	soak.ent = ent;
	soak.joint = (jointHandle_t)tr.jointNumber;
	axis.ProjectVector( tr.point - ( re->origin + joint.ToVec3() * re->axis ), soak.pos );
	axis.ProjectVector( tr.normal, soak.normal );
	axis.ProjectVector( down, soak.down );
	soak.id = ++lastSkinId;
	soak.width = 3.5f * part;
	soak.drawn = 0.0f;
	soak.most = most;
	soak.tall = 1.3f + 0.5f * rnd.RandomFloat();
	soak.startTime = gameLocal.time;
	soak.endTime = endTime;
	soak.trails = numTrails;
	soak.nextTrail = gameLocal.time + 200;
	soak.nextTime = gameLocal.time;
	soak.owed = 0.0f;
	soak.kind = kind;
}

/*
====================
idGoreManager::ThinkSoak

	Returns false when the wound has run dry
====================
*/
bool idGoreManager::ThinkSoak( goreSoak_t &soak ) {
	idEntity *ent = soak.ent.GetEntity();
	const renderEntity_t *re = ent ? ent->GetRenderEntity() : NULL;
	if ( !re || !re->joints || soak.joint >= re->numJoints || gameLocal.time >= soak.endTime ) {
		return false;
	}
	if ( ent->IsHidden() ) {
		return true;
	}
	const idJointMat &joint = re->joints[soak.joint];
	const idMat3 axis = joint.ToMat3() * re->axis;
	if ( idMath::Fabs( axis.Determinant() ) < 0.5f ) {
		return false;	// that limb is gone
	}
	const idVec3 point = re->origin + joint.ToVec3() * re->axis + soak.pos * axis;
	idVec3 normal = soak.normal * axis, down = soak.down * axis;
	normal.Normalize();
	down.Normalize();

	// fast at first, then slower with the pressure
	const float left = (float)( soak.endTime - gameLocal.time ) / Max( soak.endTime - soak.startTime, 1 );
	soak.width += ( soak.most - soak.width ) * MS2SEC( SOAK_TIME ) * 0.6f;
	if ( soak.width - soak.drawn > 0.2f ) {
		soak.drawn = soak.width;
		const float length = soak.width * soak.tall;
		SkinStain( ent, GoreDecalMaterial( "splat_drop1", soak.kind ), point + down * ( length * 0.5f - soak.width * 0.4f ), normal, down, soak.width, length, soak.joint,
			idRenderWorld::SKIN_PATCH, soak.id );
	}
	if ( soak.trails > 0 && gameLocal.time >= soak.nextTrail ) {
		// out of the lower half of the patch, the way gravity points now
		const idVec3 gravity = GoreGravityDir();
		const idVec3 start = point + normal.Cross( gravity ) * ( soak.width * 0.35f * rnd.CRandomFloat() ) + gravity * ( soak.width * 0.2f );
		if ( AddBodyTrail( ent, start + normal * 8.0f, start - normal * 10.0f, 1.0f + 1.8f * rnd.RandomFloat() * rnd.RandomFloat(), 25.0f + 65.0f * rnd.RandomFloat(), 0, soak.kind ) ) {
			soak.trails--;
		}
		soak.nextTrail = gameLocal.time + 350 + rnd.RandomInt( 1100 );
	}
	// what ran off arrives on the floor a little later
	if ( gameLocal.time > soak.startTime + 1500 ) {
		soak.owed += 40.0f * MS2SEC( SOAK_TIME ) * left * Square( soak.most / 10.0f );
		if ( soak.owed >= POOL_DROP * 0.5f ) {
			FeedPool( point + normal * 2.0f, soak.owed, soak.kind );
		}
	}
	return true;
}

/*
====================
idGoreManager::ThinkSoaks
====================
*/
void idGoreManager::ThinkSoaks( void ) {
	for ( int i = soaks.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time < soaks[i].nextTime ) {
			continue;
		}
		soaks[i].nextTime = gameLocal.time + SOAK_TIME;
		if ( !ThinkSoak( soaks[i] ) ) {
			soaks.RemoveIndex( i );
		}
	}
}

/*
====================
idGoreManager::FeedPool

	Blood lands on the floor below a point: in the pool that is there already, or as the start of one. Takes what it used.
====================
*/
bool idGoreManager::FeedPool( const idVec3 &above, float &blood, bloodKind_t kind ) {
	if ( g_bloodPools.GetFloat() <= 0.0f || !g_decals.GetBool() ) {
		blood = 0.0f;
		return false;
	}
	const idVec3 gravity = GoreGravityDir();
	trace_t tr;
	// a wound of a body that lies on it can be a little below the floor
	if ( !gameLocal.clip.TracePoint( tr, above - gravity * 8.0f, above + gravity * 160.0f, CONTENTS_SOLID, NULL ) || tr.c.entityNum != ENTITYNUM_WORLD || tr.c.normal * gravity > -0.8f ) {
		return false;	// lifts would leave it behind, and it doesn't stand on slopes
	}
	int oldest = -1;
	for ( int i = 0; i < pools.Num(); i++ ) {
		gorePool_t &pool = pools[i];
		if ( pool.kind == kind && ( pool.pos - tr.endpos ).LengthSqr() < Square( Max( pool.radius, 9.0f ) + 5.0f ) ) {
			pool.blood = Min( pool.blood + blood, Square( pool.limit ) );
			blood = 0.0f;
			return true;
		}
		// the ones that have come to an end go first
		if ( oldest < 0 || pool.blood - Square( pool.radius ) < pools[oldest].blood - Square( pools[oldest].radius ) ) {
			oldest = i;
		}
	}
	if ( blood < POOL_DROP ) {
		return false;
	}
	if ( pools.Num() >= MAX_POOLS ) {
		pools.RemoveIndex( oldest );
	}
	gorePool_t &pool = pools.Alloc();
	pool.pos = tr.endpos;
	pool.normal = tr.c.normal;
	pool.id = ++lastSkinId;
	pool.blood = blood;
	pool.radius = 1.5f;
	pool.drawn = 0.0f;
	pool.checked = 3.0f;
	pool.limit = POOL_RADIUS * Spread() * idMath::Sqrt( g_bloodPools.GetFloat() );
	pool.kind = kind;
	blood = 0.0f;
	return true;
}

/*
====================
idGoreManager::ThinkPools
====================
*/
void idGoreManager::ThinkPools( float dt ) {
	for ( int i = 0; i < pools.Num(); i++ ) {
		gorePool_t &pool = pools[i];
		const float full = Min( idMath::Sqrt( pool.blood * g_bloodPools.GetFloat() ), pool.limit );
		if ( pool.radius >= full - 0.05f ) {
			continue;
		}
		// slower and slower towards its end
		pool.radius = Min( full, pool.radius + POOL_SPEED * dt * idMath::ClampFloat( 0.15f, 1.0f, ( full - pool.radius ) * 0.25f ) );
		if ( pool.radius > pool.checked ) {
			// a wall or a ledge on more than two of eight sides ends it
			pool.checked += 4.0f;
			idVec3 s, t;
			pool.normal.NormalVectors( s, t );
			int open = 0;
			for ( int k = 0; k < 8; k++ ) {
				const float angle = k * idMath::TWO_PI / 8.0f;
				const idVec3 from = pool.pos + pool.normal * 4.0f;
				const idVec3 rim = from + ( s * idMath::Cos( angle ) + t * idMath::Sin( angle ) ) * pool.checked;
				trace_t tr;
				if ( !gameLocal.clip.TracePoint( tr, from, rim, CONTENTS_SOLID, NULL ) && gameLocal.clip.TracePoint( tr, rim, rim - pool.normal * 6.0f, CONTENTS_SOLID, NULL ) ) {
					open++;
				}
			}
			if ( open < 6 ) {
				pool.limit = pool.radius;
				pool.blood = Square( pool.radius );
			}
		}
		if ( pool.radius - pool.drawn < 0.12f ) {
			continue;
		}
		// the outline lies between 0.62 and 0.98 of the picture's half
		const float size = pool.radius / 0.8f;
		const idMaterial *material = GoreDecalMaterial( "splat_floor1", pool.kind );
		if ( !material ) {
			continue;
		}
		if ( gameRenderWorld->ProjectPool( pool.pos, pool.normal, size, 3.0f, material, gameLocal.time, pool.id ) ) {
			if ( idMath::FtoiFast( pool.radius / 5.0f ) != idMath::FtoiFast( pool.drawn / 5.0f ) ) {
				bloodTracks.AddBlood( pool.pos, pool.radius * 0.8f, 1.0f, pool.kind );
			}
			pool.drawn = pool.radius;
		} else if ( pool.radius > pool.drawn * 1.5f + 2.0f ) {
			gameLocal.ProjectDecal( pool.pos, -pool.normal, 8.0f, true, size * 2.0f, material->GetName(), 1.0f );
			pool.drawn = pool.radius;
		}
	}
}

/*
====================
idGoreManager::StepTrail

	Returns false when the blood has come to its end
====================
*/
bool idGoreManager::StepTrail( goreTrail_t &trail ) {
	idEntity *ent = trail.ent.GetEntity();
	const renderEntity_t *re = ent ? ent->GetRenderEntity() : NULL;
	if ( !re || ent->IsHidden() || !re->joints || trail.joint >= re->numJoints ) {
		return false;
	}
	const idJointMat &joint = re->joints[trail.joint];
	const idMat3 axis = joint.ToMat3() * re->axis;
	if ( idMath::Fabs( axis.Determinant() ) < 0.5f ) {
		return false;	// that limb is gone
	}
	const idVec3 jointOrigin = re->origin + joint.ToVec3() * re->axis;
	const idVec3 pos = jointOrigin + trail.pos * axis;
	idVec3 start = jointOrigin + trail.start * axis;
	idVec3 normal = trail.normal * axis;
	normal.Normalize();

	const idVec3 gravity = GoreGravityDir();
	idVec3 down = gravity - normal * ( gravity * normal );
	const float slope = down.Normalize();
	if ( slope < 0.15f ) {
		return false;	// lies on top, or hangs below: it doesn't run any more
	}
	// never quite straight
	idVec3 run = down + normal.Cross( down ) * ( 0.4f * rnd.CRandomFloat() );
	run.Normalize();

	const idVec3 next = pos + run * TRAIL_STEP;
	modelTrace_t tr;
	bool fell = false;
	if ( !SkinTrace( ent, next + normal * 1.5f, next - normal * 2.5f, tr ) ) {
		// the end of a sleeve or a chin: it drips onto what is below, which for a head is the body
		fell = true;
		const idVec3 drip = pos + normal * 0.7f;
		if ( !SkinTrace( ent, drip + gravity, drip + gravity * 40.0f, tr ) ) {
			idEntity *body = ent->IsType( idAFAttachment::Type ) ? static_cast<idAFAttachment *>( ent )->GetBody() : NULL;
			if ( !body || !SkinTrace( body, pos + normal * 3.0f, pos - normal * 5.0f + gravity * 14.0f, tr ) ) {
				bloodFluid.Burst( ent, pos + normal, gravity, 0.0f, 5.0f, 0.1f );	// off the body
				float drop = POOL_DROP * 1.5f;
				FeedPool( pos + normal, drop, trail.kind );
				return false;
			}
			trail.ent = ent = body;
			re = ent->GetRenderEntity();
		}
	}
	const idJointMat &nextJoint = re->joints[tr.jointNumber];
	const idMat3 nextAxis = nextJoint.ToMat3() * re->axis;
	const idVec3 nextOrigin = re->origin + nextJoint.ToVec3() * re->axis;
	// the piece ends when it gets long, when it would leave the skin or when other bones move the skin
	const idVec3 middle = ( start + tr.point ) * 0.5f;
	const float away = idMath::Fabs( ( pos - middle ) * normal ) + ( pos - start ).Cross( tr.point - start ).Length() / Max( ( tr.point - start ).Length(), 0.1f );
	if ( fell || trail.joint != tr.jointNumber || ( tr.point - start ).LengthSqr() > Square( TRAIL_PIECE ) || away > 0.8f ) {
		start = fell ? tr.point - gravity * 0.1f : pos;
		trail.piece = ++lastSkinId;
	}
	const idMaterial *material = GoreDecalMaterial( "splat_drop1", trail.kind );
	const idVec3 along = tr.point - start;
	const float width = trail.width * ( 0.75f + 0.25f * trail.left / trail.total );
	SkinStain( ent, material, ( start + tr.point ) * 0.5f, tr.normal, along, width, along.Length() + width, tr.jointNumber, idRenderWorld::SKIN_SOAKED, trail.piece );
	SkinStain( ent, material, tr.point, tr.normal, run, width * 1.05f, width * 1.9f, tr.jointNumber, idRenderWorld::SKIN_BEAD, trail.bead );

	trail.joint = (jointHandle_t)tr.jointNumber;
	nextAxis.ProjectVector( tr.point - nextOrigin, trail.pos );
	nextAxis.ProjectVector( start - nextOrigin, trail.start );
	// a single small triangle of a detailed model says little about the way down
	idVec3 smooth = fell ? tr.normal : normal + tr.normal;
	smooth.Normalize();
	nextAxis.ProjectVector( smooth, trail.normal );
	trail.left -= TRAIL_STEP;
	trail.nextTime = gameLocal.time + idMath::FtoiFast( 1000.0f * TRAIL_STEP / ( trail.speed * slope * ( 0.25f + 0.75f * trail.left / trail.total ) ) );
	if ( rnd.RandomFloat() < 0.06f ) {
		trail.nextTime += 200 + rnd.RandomInt( 900 );	// it stops until enough has gathered to go on
	}
	return trail.left > 0.0f;
}

/*
====================
idGoreManager::ThinkTrails
====================
*/
void idGoreManager::ThinkTrails( void ) {
	int steps = 0;
	for ( int i = trails.Num() - 1; i >= 0 && steps < TRAIL_STEPS; i-- ) {
		if ( gameLocal.time < trails[i].nextTime ) {
			continue;
		}
		steps++;
		if ( !StepTrail( trails[i] ) ) {
			trails.RemoveIndex( i );
		}
	}
}

/*
====================
idGoreManager::Think
====================
*/
void idGoreManager::Think( void ) {
	if ( !Enabled() ) {
		bloodFluid.Think();	// lets it clean up
		runs.Clear();
		trails.Clear();
		soaks.Clear();
		pools.Clear();
		return;
	}
	if ( !gameLocal.newTic60 ) {
		return;
	}
	if ( !gameLocal.isNewFrame ) {
		return;	// client prediction re-runs: effects advance once per real frame
	}
	decalsThisFrame = 0;
	const float dt = MS2SEC( idMath::ClampInt( 0, 250, gameLocal.time - lastThinkTime ) );
	lastThinkTime = gameLocal.time;
	ThinkRuns();
	ThinkSoaks();
	ThinkTrails();
	ThinkPools( dt );
	bloodFluid.Think();
	bloodTracks.Think();
}
