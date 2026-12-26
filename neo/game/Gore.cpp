/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Player.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"
#include "GoreSounds.h"
#include "BloodTracks.h"

// Code Modification - Gore: see Gore.h

// 0 = off (original blood effects), 1 = standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x the blood
static idCVar g_gore( "g_gore", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"amount of 3D blood: 0 = original blood effects, 1 = standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x the blood", 0, 5 );

static idCVar g_bloodKinds( "g_bloodKinds", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"spiders bleed green, and lost souls just explode, without blood, wounds or pieces (0 = all monsters bleed red)" );

static const float	SPRAY_SPEED		= 360.0f;	// units per second
static const float	SPLAT_SIZE		= 20.0f;	// stains bigger than this are pools
static const float	CEILING_RANGE	= 512.0f;	// highest ceiling blood is thrown up to
static const int	MAX_RUNS		= 256;
static const int	RUN_STEPS		= 3;

idGoreManager	goreManager;

// lit and wet; older gore packs only have the unlit ones
static const idMaterial *GoreDecalMaterial( const char *name, bloodKind_t kind ) {
	if ( kind == BLOOD_GREEN ) {
		return declManager->FindMaterial( va( "d3remaster/gore/green/%s", name ), false );
	}
	const idMaterial *wet = declManager->FindMaterial( va( "d3remaster/gore/wet/%s", name ), false );
	return wet ? wet : declManager->FindMaterial( va( "d3remaster/gore/%s", name ), false );
}

// decals projected per frame: each one costs CPU time
static int MaxDecals( void ) {
	return 64 << ( idMath::ClampInt( 1, 3, g_gore.GetInteger() ) - 1 );
}

// direction of gravity (maps can change it)
static idVec3 GoreGravityDir( void ) {
	idVec3 g = gameLocal.GetGravity();
	if ( g.Normalize() < 0.001f ) {
		g.Set( 0.0f, 0.0f, -1.0f );
	}
	return g;
}

idGoreManager::idGoreManager( void ) {
	rnd.SetSeed( 0x60e5eed );
	decalsThisFrame = 0;
}

bool idGoreManager::Enabled( void ) {
	return g_gore.GetInteger() > 0 && g_bloodEffects.GetBool();
}

void idGoreManager::Clear( void ) {
	runs.Clear();
	bloodFluid.Clear();
	bloodTracks.Clear();
}

/*
================
idGoreManager::Precache

The first stain of each kind loaded its pictures in the middle of the fight, and the game waits for the render thread
before it touches an image. A list of its own, because the names are put together where the blood lands.
================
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
		GoreDecalMaterial( "ceiling", kinds[k] );
		GoreDecalMaterial( "wallrun", kinds[k] );
		bloodTracks.Precache( kinds[k] );
	}
}

float idGoreManager::Amount( void ) const {
	return (float)( 1 << ( idMath::ClampInt( 1, 5, g_gore.GetInteger() ) - 1 ) );
}

bool idGoreManager::IsBlood( const char *splatName ) {
	return idStr::FindText( splatName, "d3remaster/gore/", false ) == 0 || idStr::FindText( splatName, "splat", false ) >= 0 ||
		idStr::FindText( splatName, "blood", false ) >= 0;
}

bloodKind_t idGoreManager::BloodOf( const idDict &args ) {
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

bloodKind_t idGoreManager::BloodOf( const idEntity *ent ) {
	if ( ent && ent->IsType( idAFAttachment::Type ) && static_cast<const idAFAttachment *>( ent )->GetBody() ) {
		ent = static_cast<const idAFAttachment *>( ent )->GetBody();	// a head bleeds like its body
	}
	return ent ? BloodOf( ent->spawnArgs ) : BLOOD_RED;
}

void idGoreManager::SetBlood( idDict &args, bloodKind_t kind ) {
	if ( kind != BLOOD_RED ) {
		args.Set( "blood_kind", kind == BLOOD_GREEN ? "green" : "none" );
	}
}

/*
================
idGoreManager::CeilingReachSpeed

Launch speed that carries a drop from origin up to the ceiling above it (minSpeed when there is
no ceiling within CEILING_RANGE).
================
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
================
idGoreManager::WoundHit

It comes out where the shot went in, back at the shooter and down, because that is the side the player sees; the
burst goes with the shot, and some of it up to the ceiling.
================
*/
void idGoreManager::WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d.Set( 0.0f, 0.0f, 1.0f );
	}
	// the player's own wounds stay small: that blood is right in front of the eyes
	const bool own = ent->IsType( idPlayer::Type ) && ent->entityNumber == gameLocal.localClientNum;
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
	// narrow: wide bursts are lone drops, which make many stains and little liquid
	bloodFluid.Burst( ent, origin, d, 0.18f, SPRAY_SPEED * 0.8f, own ? 0.3f : 1.0f );
	if ( !own && rnd.RandomFloat() < 0.5f ) {
		bloodFluid.Burst( ent, origin, -GoreGravityDir(), 0.15f, CeilingReachSpeed( origin, SPRAY_SPEED * 0.8f ), 0.6f );
	}
}

/*
================
idGoreManager::GibBurst

The body's blood goes in all directions at once, biased up and along the blow.
================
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
	bloodFluid.Burst( ent, center, up, 1.0f, speed * 0.8f, 12.0f );
	bloodFluid.Burst( ent, center, d, 0.6f, speed, 10.0f );
	bloodFluid.Burst( ent, center, up, 0.3f, CeilingReachSpeed( center, speed ), 8.0f );
}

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
================
idGoreManager::FluidStain

A place 3D blood flowed over: pools on the floor, soaked stains on the ceiling, drops everywhere else. They join
where they overlap.
================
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
	const idMaterial *splat = GoreDecalMaterial( name, kind );
	if ( splat ) {
		decalsThisFrame++;
		gameLocal.ProjectDecal( pos, -normal, Max( 2.0f * size, 8.0f ), true, size, splat->GetName(), rnd.RandomFloat() * 360.0f );
		if ( down > 0.7f ) {
			bloodTracks.AddBlood( pos, size * 0.3f, idMath::ClampFloat( 0.2f, 1.0f, size / 24.0f ), kind );	// feet get wet here
		}
	}
}

/*
================
idGoreManager::FluidBodyStain

Blood running down the side of a body, as overlays on its animated model, so the streak moves with it. Kept in the
model's space so it can still grow once the body has moved.
================
*/
void idGoreManager::FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir, bloodKind_t kind ) {
	const renderEntity_t *re = ent ? ent->GetRenderEntity() : NULL;
	if ( !re || runs.Num() >= MAX_RUNS || !re->hModel || re->hModel->IsDynamicModel() != DM_CACHED ) {
		return;		// overlays only go on animated md5 models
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
================
idGoreManager::BodyRunOverlay

The picture of a streak projected onto the model: s across the streak, t from its top (0) down the body
(1), along the world's down direction as seen from the shot.
================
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
	idVec3 sAxis = side * ( 1.0f / width );
	idVec3 tAxis = down * ( 1.0f / length );
	planes[0] = sAxis;
	planes[0][3] = -( localPos * sAxis ) + 0.5f;
	planes[1] = tAxis;
	planes[1][3] = -( localPos * tAxis ) + 0.05f;	// the top of the image a little above the wound
	gameRenderWorld->ProjectOverlay( ent->GetModelDefHandle(), planes, material );
	ent->UpdateVisuals();
	return true;
}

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
================
idGoreManager::Think
================
*/
void idGoreManager::Think( void ) {
	if ( !Enabled() ) {
		bloodFluid.Think();	// lets it clean up
		runs.Clear();
		return;
	}
	if ( !gameLocal.isNewFrame ) {
		return;	// client prediction re-runs: effects advance once per real frame
	}
	decalsThisFrame = 0;
	ThinkRuns();
	bloodFluid.Think();
	bloodTracks.Think();
}
// End of Code Modification - Gore
