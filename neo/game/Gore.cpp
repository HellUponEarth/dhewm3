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
#include "SmokeParticles.h"
#include "Gore.h"
#include "BloodFluid.h"	// Code Modification - Blood Fluid

// Code Modification - Gore: See Gore.h for the description.

// Code Modification - Gore Slider: the player picks the amount in the Game options:
// 0 = off (original blood effects), 1 = standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x the blood.
// Code Modification - Gore Defaults: the gore used to be switched on by the d3remaster mod's config, which
// was removed; heavy gore (4x blood, dismemberment, limb damage, red mist, kept corpses) is now the game's own default
static idCVar g_gore( "g_gore", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"extra gore: 0 = original blood effects, 1 = standard (blood sprays, dripping wounds, blood running down walls and dripping from ceilings), 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x the blood", 0, 5 );
// End of Code Modification - Gore Slider
// Code Modification - Gore Amount: defaults raised to about three times the blood of the first
// version (user request: closer to Brutal Doom), with the budgets raised to match.
static idCVar g_goreSprayCount( "g_goreSprayCount", "30", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"gore: blood drops thrown per hit (multiplied by g_gore)", 0, 64 );
static idCVar g_goreSpraySpeed( "g_goreSpraySpeed", "360", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: launch speed of sprayed blood drops in units per second" );
static idCVar g_goreSplatSize( "g_goreSplatSize", "20", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: average size of the splat a sprayed drop leaves" );
static idCVar g_goreWoundBleedTime( "g_goreWoundBleedTime", "12", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: seconds a wound keeps dripping (0 = wounds don't drip)" );
static idCVar g_goreWallRuns( "g_goreWallRuns", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: chance that blood landing on a wall runs down it (0 = never)", 0.0f, 1.0f );
static idCVar g_goreCeilingDrips( "g_goreCeilingDrips", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: chance that blood landing on a ceiling drips from it (0 = never)", 0.0f, 1.0f );
static idCVar g_goreGibScale( "g_goreGibScale", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: how much more blood a gibbing throws than a hit" );
static idCVar g_goreMaxDrops( "g_goreMaxDrops", "1536", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"gore: blood drops in flight at most", 16, 4096 );
static idCVar g_goreMaxDecalsPerFrame( "g_goreMaxDecalsPerFrame", "64", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"gore: blood decals projected per frame at most (decal projection costs CPU)", 1, 256 );
static idCVar g_goreCeilingSplash( "g_goreCeilingSplash", "0.8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: chance that a hit throws blood up onto the ceiling above it, which then drips (gibbing always does; 0 = never)", 0.0f, 1.0f );
static idCVar g_goreWoundDripRate( "g_goreWoundDripRate", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: how many times faster than the first version a wound drips (1 = first version)", 0.25f, 8.0f );
// End of Code Modification - Gore Amount
// Code Modification - Gore Textures: realistic blood decals and particles of our own
// (materials/zz_d3remaster_gore.mtr, particles/zz_d3remaster_gore.prt), which the remaster installer
// packs into base/zz_d3remaster_gore.pk4 for the standard game and the mods. On by default (the
// user's choice): without those files every lookup fails and the monsters' own splat material and
// wound particles are used, so a game without them looks as before. 0 always keeps the original.
static idCVar g_goreTextures( "g_goreTextures", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"gore: use the d3remaster blood textures (floor pools, drop splats, ceiling stains, wall runs, drips and spurts) "
	"in place of each monster's own splat; needs base/zz_d3remaster_gore.pk4 from the remaster installer" );
static const char *GORE_TEX_WALLRUN		= "d3remaster/gore/wallrun";
static const char *GORE_TEX_CEILING		= "d3remaster/gore/ceiling";
static const char *GORE_PRT_DRIP		= "d3remaster/gore/drip";
// Code Modification - Wet Blood: lit versions of the blood decals, d3remaster/gore/wet/<name>
static idCVar g_goreWetBlood( "g_goreWetBlood", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"gore: blood decals are lit, wet and glossy (they take the room's light and reflections, and are dark in "
	"dark places); 0 = the unlit blood stains" );

static const idMaterial *GoreDecalMaterial( const char *name ) {
	static const char prefix[] = "d3remaster/gore/";
	if ( g_goreWetBlood.GetBool() && idStr::Icmpn( name, prefix, sizeof( prefix ) - 1 ) == 0 ) {
		const idMaterial *wet = declManager->FindMaterial( va( "d3remaster/gore/wet/%s", name + sizeof( prefix ) - 1 ), false );
		if ( wet ) {
			return wet;
		}
	}
	return declManager->FindMaterial( name, false );
}
// End of Code Modification - Wet Blood
static const char *GORE_PRT_SPURT		= "d3remaster/gore/spurt";
// End of Code Modification - Gore Textures
// Code Modification - Gore Debug
static idCVar g_goreDebug( "g_goreDebug", "0", CVAR_GAME | CVAR_BOOL,
	"gore: print ceiling stains, the drops they let fall and where those land" );
// End of Code Modification - Gore Debug
// Code Modification - Liquid Blood Only: the 3D blood (BloodFluid.h) is the only blood by default. The older effects
// stay for players who want both, and for games without the current gore pack.
idCVar g_goreOldBlood( "g_goreOldBlood", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"gore: also show the older blood next to the 3D blood: sprayed splats, streaks on walls and bodies, ceiling stains, drips and blood particles" );
// End of Code Modification - Liquid Blood Only
static idCVar g_goreDripParticle( "g_goreDripParticle", "", CVAR_GAME | CVAR_ARCHIVE,
	"gore: particle shown where blood drips from (empty = the wound particle of the bleeding monster)" );

idGoreManager	goreManager;

// Code Modification - Gore Amount: room for three times the blood
// Code Modification - Gore Slider: the budgets grow with the gore amount, but only up to 4x:
// every drop in flight is traced each frame, so 8x and 16x throw more blood per hit while the
// total on screen stays bounded (raise g_goreMaxDrops for more, at a CPU cost).
static int GoreBudgetScale( void ) {
	return 1 << ( idMath::ClampInt( 1, 3, g_gore.GetInteger() ) - 1 );
}
#define GORE_MAX_RUNS		( 384 * GoreBudgetScale() )
#define GORE_MAX_DRIPS		( 512 * GoreBudgetScale() )
#define GORE_MAX_EMITTERS	( 256 * GoreBudgetScale() )
#define GORE_MAX_DROPS		( g_goreMaxDrops.GetInteger() * GoreBudgetScale() )
#define GORE_MAX_DECALS		( g_goreMaxDecalsPerFrame.GetInteger() * GoreBudgetScale() )
// End of Code Modification - Gore Slider
static const float GORE_CEILING_RANGE	= 512.0f;	// highest ceiling blood is thrown up to
// End of Code Modification - Gore Amount
static const int GORE_DROP_LIFE		= 4000;		// a drop that never hits anything is removed after this

// removes by moving the last element into the hole; the think loops walk backwards, so the
// moved element has already been processed this frame
template< class type >
static void GoreRemoveFast( idList<type> &list, int index ) {
	const int last = list.Num() - 1;
	if ( index != last ) {
		list[index] = list[last];
	}
	list.RemoveIndex( last );
}

// direction of gravity (maps can change it)
static idVec3 GoreGravityDir( void ) {
	idVec3 g = gameLocal.GetGravity();
	if ( g.Normalize() < 0.001f ) {
		g.Set( 0.0f, 0.0f, -1.0f );
	}
	return g;
}

/*
================
idGoreManager::idGoreManager
================
*/
idGoreManager::idGoreManager( void ) {
	rnd.SetSeed( 0x60e5eed );
	lastThinkTime = -1;
	decalsThisFrame = 0;
}

/*
================
idGoreManager::Enabled
================
*/
bool idGoreManager::Enabled( void ) {
	return g_gore.GetInteger() > 0 && g_bloodEffects.GetBool();
}

/*
================
idGoreManager::Clear
================
*/
void idGoreManager::Clear( void ) {
	drops.Clear();
	runs.Clear();
	drips.Clear();
	emitters.Clear();
	trails.Clear();		// Code Modification - Limb Damage
	grows.Clear();		// Code Modification - Blood Runs
	lastThinkTime = -1;
	bloodFluid.Clear();	// Code Modification - Blood Fluid
}

/*
================
idGoreManager::Level
================
*/
float idGoreManager::Level( void ) const {
	// Code Modification - Gore Slider: 1, 2, 4, 8 or 16 times the standard amount
	return (float)( 1 << ( idMath::ClampInt( 1, 5, g_gore.GetInteger() ) - 1 ) );
	// End of Code Modification - Gore Slider
}

/*
================
idGoreManager::RandomCone

Random direction around dir; spread is the sine of the half angle (0 = dir, 1 = hemisphere)
================
*/
idVec3 idGoreManager::RandomCone( const idVec3 &dir, float spread ) {
	idVec3 right, up;
	dir.NormalVectors( right, up );
	const float a = rnd.RandomFloat() * idMath::TWO_PI;
	const float r = spread * idMath::Sqrt( rnd.RandomFloat() );
	idVec3 v = dir + ( right * idMath::Cos( a ) + up * idMath::Sin( a ) ) * r;
	v.Normalize();
	return v;
}

/*
================
idGoreManager::DripParticle
================
*/
const idDeclParticle *idGoreManager::DripParticle( const idDeclParticle *fallback ) const {
	const char *name = g_goreDripParticle.GetString();
	// Code Modification - Gore Textures: a single falling drop instead of the wound's smoke puff
	if ( name[0] == '\0' && g_goreTextures.GetBool() ) {
		name = GORE_PRT_DRIP;
	}
	// End of Code Modification - Gore Textures
	if ( name[0] != '\0' ) {
		const idDeclParticle *p = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, name, false ) );
		if ( p ) {
			return p;
		}
	}
	return fallback;
}

/*
================
idGoreManager::SplatMaterial
================
*/
const idMaterial *idGoreManager::SplatMaterial( const char *name ) const {
	if ( !name || name[0] == '\0' ) {
		return NULL;
	}
	const idMaterial *m = declManager->FindMaterial( name, false );
	return m;	// NULL when the material does not exist (makeDefault false)
}

/*
================
idGoreManager::Emit
================
*/
void idGoreManager::Emit( const idDeclParticle *particle, const idVec3 &origin, const idMat3 &axis ) {
	if ( !particle || emitters.Num() >= GORE_MAX_EMITTERS ) {
		return;
	}
	// Code Modification - Gore Textures: emit this frame. EmitSmoke only lets out a system's first
	// particle in the frame the system starts (deltaMsec < USERCMD_MSEC), and ThinkEmitters already
	// ran this frame, so a one-particle system (the ceiling drip) never showed.
	const float diversity = rnd.CRandomFloat();
	const bool more = gameLocal.smokeParticles->EmitSmoke( particle, gameLocal.time, diversity, origin, axis
#ifdef _D3XP
		, TIME_GROUP1
#endif
		);
	if ( !more ) {
		return;
	}
	// End of Code Modification - Gore Textures
	goreEmitter_t &e = emitters.Alloc();
	e.particle = particle;
	e.startTime = gameLocal.time;
	e.diversity = diversity;
	e.origin = origin;
	e.axis = axis;
}

/*
================
idGoreManager::SpawnDrop
================
*/
void idGoreManager::SpawnDrop( const idVec3 &pos, const idVec3 &vel, const idMaterial *splat, const idDeclParticle *particle, float size, bool canRun ) {
	if ( !splat || drops.Num() >= GORE_MAX_DROPS ) {
		return;
	}
	goreDrop_t &d = drops.Alloc();
	d.pos = pos;
	d.vel = vel;
	d.splat = splat;
	d.particle = particle;
	d.size = size;
	d.dieTime = gameLocal.time + GORE_DROP_LIFE;
	d.canRun = canRun;
}

/*
================
idGoreManager::Spray
================
*/
void idGoreManager::Spray( const idVec3 &origin, const idVec3 &dir, float spread, int count, float speed, const idMaterial *splat, const idDeclParticle *particle ) {
	const float baseSize = Max( g_goreSplatSize.GetFloat(), 1.0f );
	for ( int i = 0; i < count; i++ ) {
		const idVec3 v = RandomCone( dir, spread ) * ( speed * ( 0.35f + 0.65f * rnd.RandomFloat() ) );
		// bigger drops fly slower and leave bigger splats
		const float size = baseSize * ( 0.4f + 1.2f * rnd.RandomFloat() );
		SpawnDrop( origin, v, splat, particle, size, true );
	}
}

/*
================
idGoreManager::Splat
================
*/
bool idGoreManager::Splat( const idVec3 &pos, const idVec3 &intoSurface, float size, const idMaterial *splat ) {
	if ( !splat || decalsThisFrame >= GORE_MAX_DECALS ) {
		return false;
	}
	decalsThisFrame++;
	// Code Modification - Gore Textures: pick the mod's splat for the kind of surface it lands on
	if ( UseGoreTextures( splat ) ) {
		const idMaterial *tex = GoreTexture( intoSurface, size );
		if ( tex ) {
			splat = tex;
		}
	}
	// End of Code Modification - Gore Textures
	gameLocal.ProjectDecal( pos, intoSurface, Max( 2.0f * size, 8.0f ), true, size, splat->GetName(), rnd.RandomFloat() * 360.0f );
	return true;
}

// Code Modification - Gore Textures
/*
================
idGoreManager::UseGoreTextures

Only red blood is replaced: a monster whose splat is not blood (oil, sparks) keeps its own.
================
*/
bool idGoreManager::UseGoreTextures( const idMaterial *stock ) const {
	if ( !g_goreTextures.GetBool() || !stock ) {
		return false;
	}
	return IsBlood( stock->GetName() );
}

// Code Modification - Liquid Blood Only
/*
================
idGoreManager::IsBlood
================
*/
bool idGoreManager::IsBlood( const char *splatName ) {
	if ( idStr::FindText( splatName, "d3remaster/gore/", false ) == 0 ) {
		return true;	// already one of ours (wall runs and pools pass ours back in)
	}
	return idStr::FindText( splatName, "splat", false ) >= 0 || idStr::FindText( splatName, "blood", false ) >= 0;
}
// End of Code Modification - Liquid Blood Only

/*
================
idGoreManager::GoreTexture

Floors get the big pools for big splats and the small drop splats for single drops; ceilings get
the soaked stain with hanging drips; walls get drop splats (the streaks come from WallRunDecal).
Returns NULL when the mod's materials are missing, so the stock splat is used.
================
*/
const idMaterial *idGoreManager::GoreTexture( const idVec3 &intoSurface, float size ) {
	const float base = Max( g_goreSplatSize.GetFloat(), 1.0f );
	const float down = intoSurface * GoreGravityDir();
	const char *name;
	if ( down > 0.7f && size >= base * 1.2f ) {
		name = va( "d3remaster/gore/splat_floor%d", 1 + rnd.RandomInt( 4 ) );
	} else if ( down < -0.7f && size >= base * 0.8f ) {
		name = GORE_TEX_CEILING;
	} else {
		name = va( "d3remaster/gore/splat_drop%d", 1 + rnd.RandomInt( 4 ) );
	}
	return GoreDecalMaterial( name );	// Code Modification - Wet Blood
}

/*
================
idGoreManager::WallRunDecal

One streak of blood running down a wall from the hit point, drawn as a single decal that is
turned so its image points down the wall. The stepped run of the stock splat (ThinkRuns) is a
chain of round blobs; this replaces it when the mod's textures are on.
================
*/
bool idGoreManager::WallRunDecal( const idVec3 &pos, const idVec3 &normal, float length, float width ) {
	if ( !g_decals.GetBool() || decalsThisFrame >= GORE_MAX_DECALS ) {
		return false;
	}
	const idMaterial *material = GoreDecalMaterial( GORE_TEX_WALLRUN );	// Code Modification - Wet Blood
	if ( !material ) {
		return false;
	}
	const idVec3 gravity = GoreGravityDir();
	idVec3 down = gravity - normal * ( gravity * normal );
	if ( down.Normalize() < 0.3f ) {
		return false;	// not steep enough to run
	}
	decalsThisFrame++;

	// the decal's t texture coordinate grows along axis[1]: point it down the wall so the top of
	// the image (where the streaks start) sits at the hit point
	idMat3 axis;
	axis[2] = -normal;
	axis[1] = down;
	axis[0] = axis[1].Cross( axis[2] );

	const float half = length * 0.5f;
	// Code Modification - Blood Runs: a growing streak keeps its width while its length grows
	const float halfW = ( width > 0.0f ? width : length ) * 0.5f;
	// End of Code Modification - Blood Runs
	const float depth = 8.0f;
	const idVec3 center = pos + down * ( half * 0.85f );
	// same projection as idGameLocal::ProjectDecal() with parallel set
	const idVec3 windingOrigin = center + axis[2] * depth;
	const idVec3 projectionOrigin = center - axis[2] * depth;

	idFixedWinding winding;
	winding += idVec5( windingOrigin + ( axis[0] *  halfW + axis[1] *  half ), idVec2( 1, 1 ) );
	winding += idVec5( windingOrigin + ( axis[0] * -halfW + axis[1] *  half ), idVec2( 0, 1 ) );
	winding += idVec5( windingOrigin + ( axis[0] * -halfW + axis[1] * -half ), idVec2( 0, 0 ) );
	winding += idVec5( windingOrigin + ( axis[0] *  halfW + axis[1] * -half ), idVec2( 1, 0 ) );
	gameRenderWorld->ProjectDecalOntoWorld( winding, projectionOrigin, true, depth * 0.5f, material, gameLocal.time );
	return true;
}

/*
================
idGoreManager::SpurtParticle
================
*/
const idDeclParticle *idGoreManager::SpurtParticle( const idMaterial *splat, const idDeclParticle *fallback ) const {
	if ( UseGoreTextures( splat ) ) {
		const idDeclParticle *p = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, GORE_PRT_SPURT, false ) );
		if ( p ) {
			return p;
		}
	}
	return fallback;
}

// particle cones open around the emitter's z axis
static idMat3 GoreZAxis( const idVec3 &dir ) {
	idMat3 axis;
	axis[2] = dir;
	dir.NormalVectors( axis[0], axis[1] );
	return axis;
}
// End of Code Modification - Gore Textures

/*
================
idGoreManager::Landed
================
*/
void idGoreManager::Landed( const goreDrop_t &drop, const trace_t &tr ) {
	const idVec3 &n = tr.c.normal;
	const bool splatted = Splat( tr.endpos, -n, drop.size, drop.splat );
	if ( g_goreDebug.GetBool() && !drop.canRun ) {	// Code Modification - Gore Debug: drips and wound drops
		gameLocal.Printf( "gore: %d drop landed at %s, normal %s, splat %s\n", gameLocal.time, tr.endpos.ToString( 0 ), n.ToString( 1 ), splatted ? "yes" : "no" );
	}
	if ( !drop.canRun ) {
		return;
	}

	const float level = Level();
	if ( n.z < -0.7f ) {
		// ceiling: drips onto whatever is below a few times
		// Code Modification - Gore Amount: shared with CeilingSplash()
		if ( rnd.RandomFloat() < g_goreCeilingDrips.GetFloat() ) {
			AddCeilingDrip( tr.endpos, n, drop.splat, drop.particle );
		}
		// End of Code Modification - Gore Amount
	} else if ( idMath::Fabs( n.z ) < 0.6f ) {
		// Code Modification - Gore Textures: one streak decal instead of a run of round splats
		if ( UseGoreTextures( drop.splat ) && declManager->FindMaterial( GORE_TEX_WALLRUN, false ) ) {
			if ( rnd.RandomFloat() < g_goreWallRuns.GetFloat() ) {
				AddWallRun( tr.endpos, n, ( 24.0f + rnd.RandomFloat() * 40.0f ) * idMath::Sqrt( level ), drop.splat );	// Code Modification - Blood Runs: grows down the wall
			}
			return;
		}
		// End of Code Modification - Gore Textures
		// wall: runs down
		if ( runs.Num() < GORE_MAX_RUNS && rnd.RandomFloat() < g_goreWallRuns.GetFloat() ) {
			goreRun_t &r = runs.Alloc();
			r.pos = tr.endpos;
			r.normal = n;
			r.splat = drop.splat;
			r.remaining = 12.0f + rnd.RandomFloat() * 56.0f * idMath::Sqrt( level );	// Code Modification - Gore Slider: lengths grow slower than amounts
			r.size = idMath::ClampFloat( 3.0f, 9.0f, drop.size * 0.35f );
			r.nextTime = gameLocal.time + 120 + rnd.RandomInt( 400 );
		}
	}
}

// Code Modification - Gore Amount: Blood on the ceiling. The sprayed drops of the first version
// rarely got there: thrown at g_goreSpraySpeed they rise only about 60 units, less than most Doom 3
// ceilings, so ceiling drips almost never started.
/*
================
idGoreManager::AddCeilingDrip

A ceiling splat that drips onto whatever is below a few times.
================
*/
bool idGoreManager::AddCeilingDrip( const idVec3 &pos, const idVec3 &normal, const idMaterial *splat, const idDeclParticle *particle ) {
	if ( drips.Num() >= GORE_MAX_DRIPS || !splat ) {
		return false;
	}
	const float level = Level();
	goreDrip_t &d = drips.Alloc();
	d.ent = NULL;
	d.joint = INVALID_JOINT;
	d.localOrigin.Zero();
	d.pos = pos + normal * 0.5f;
	d.normal = normal;
	d.splat = splat;
	d.particle = DripParticle( particle );
	d.dripsLeft = 4 + rnd.RandomInt( 8.0f * idMath::Sqrt( level ) );	// Code Modification - Gore Slider
	d.nextTime = gameLocal.time + 200 + rnd.RandomInt( 900 );
	d.endTime = gameLocal.time + 90000;
	d.nextBleedTime = 0;
	if ( g_goreDebug.GetBool() ) {	// Code Modification - Gore Debug
		gameLocal.Printf( "gore: ceiling drip at %s, %d drops, particle %s\n", pos.ToString( 0 ), d.dripsLeft, d.particle ? d.particle->GetName() : "none" );
	}
	return true;
}

/*
================
idGoreManager::CeilingReachSpeed

Launch speed that carries a drop from origin up to the ceiling above it (minSpeed when there is
no ceiling within GORE_CEILING_RANGE).
================
*/
float idGoreManager::CeilingReachSpeed( const idVec3 &origin, float minSpeed ) {
	const idVec3 up = -GoreGravityDir();
	trace_t tr;
	if ( !gameLocal.clip.TracePoint( tr, origin, origin + up * GORE_CEILING_RANGE, CONTENTS_SOLID, NULL ) ) {
		return minSpeed;
	}
	const float height = ( tr.endpos - origin ) * up;
	const float g = Max( gameLocal.GetGravity().Length(), 1.0f );
	// v^2 = 2 g h, with some to spare so the drops still hit hard
	return Max( minSpeed, idMath::Sqrt( 2.0f * g * Max( height, 0.0f ) ) * ( 1.15f + 0.25f * rnd.RandomFloat() ) );
}

/*
================
idGoreManager::CeilingSplash

Blood thrown straight up from a hit: splats on the ceiling above it that then drip. The splats are
placed directly (one trace each) instead of being flown there, so they appear even when the
drop budget is full.
================
*/
void idGoreManager::CeilingSplash( const idVec3 &origin, const idMaterial *splat, const idDeclParticle *particle, int count, float size ) {
	if ( !splat || count <= 0 ) {
		return;
	}
	const idVec3 up = -GoreGravityDir();
	idVec3 right, fwd;
	up.NormalVectors( right, fwd );
	for ( int i = 0; i < count; i++ ) {
		// spread out over the ceiling, wider the higher it is
		const idVec3 dir = RandomCone( up, 0.45f );
		trace_t tr;
		if ( !gameLocal.clip.TracePoint( tr, origin, origin + dir * GORE_CEILING_RANGE, CONTENTS_SOLID, NULL ) ) {
			continue;
		}
		if ( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) {
			continue;	// sky
		}
		const idVec3 &n = tr.c.normal;
		if ( n * up > -0.7f ) {
			continue;	// hit a wall on the way up; the sprays cover walls
		}
		// Code Modification - Gore Textures: a dripping ceiling stain is worth going over the per frame
		// budget for, like the pool; an explosion bursts the body three times in one frame and used it up
		decalsThisFrame = Min( decalsThisFrame, GORE_MAX_DECALS - 1 );
		// End of Code Modification - Gore Textures
		if ( !Splat( tr.endpos, -n, size * ( 0.6f + 0.8f * rnd.RandomFloat() ), splat ) ) {
			return;	// decal budget used up this frame
		}
		if ( rnd.RandomFloat() < g_goreCeilingDrips.GetFloat() ) {
			AddCeilingDrip( tr.endpos, n, splat, particle );
		}
	}
}
// End of Code Modification - Gore Amount

// Code Modification - Gore Debug
/*
================
idGoreManager::CeilingTest

Puts blood on the ceiling above origin the way a hit does, so ceiling stains and their drips can be
checked without a fight.
================
*/
void idGoreManager::CeilingTest( const idVec3 &origin ) {
	const idMaterial *splat = declManager->FindMaterial( "textures/decals/dsplat2", false );
	if ( !Enabled() || !splat ) {
		gameLocal.Printf( "gore: off (g_gore 0 or g_bloodEffects 0) or no textures/decals/dsplat2\n" );
		return;
	}
	const int before = drips.Num();
	CeilingSplash( origin, splat, DripParticle( NULL ), 8, Max( g_goreSplatSize.GetFloat(), 1.0f ) * 1.5f );
	gameLocal.Printf( "gore: %d ceiling drips started above %s\n", drips.Num() - before, origin.ToString( 0 ) );
}
// End of Code Modification - Gore Debug

/*
================
idGoreManager::WoundPosition
================
*/
bool idGoreManager::WoundPosition( const goreDrip_t &drip, idVec3 &pos, idMat3 &axis ) const {
	idAnimatedEntity *ent = drip.ent.GetEntity();
	if ( !ent || ent->IsHidden() || drip.joint == INVALID_JOINT ) {
		return false;
	}
	idAnimator *animator = ent->GetAnimator();
	if ( !animator ) {
		return false;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	idVec3 origin;
	// same transform as idAnimatedEntity::UpdateDamageEffects()
	animator->GetJointTransform( drip.joint, gameLocal.time, origin, axis );
	axis *= re->axis;
	origin = re->origin + origin * re->axis;
	pos = origin + drip.localOrigin * axis;
	return true;
}

/*
================
idGoreManager::WoundHit
================
*/
void idGoreManager::WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin,
							const idVec3 &origin, const idVec3 &dir, const char *splatMaterial,
							const idDeclParticle *bleed ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	const idMaterial *splat = SplatMaterial( splatMaterial );
	if ( !splat ) {
		return;
	}

	const float level = Level();
	const int count = idMath::FtoiFast( g_goreSprayCount.GetFloat() * level );
	const float speed = g_goreSpraySpeed.GetFloat();
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d.Set( 0.0f, 0.0f, 1.0f );
	}

	// Code Modification - Liquid Blood Only
	const bool blood = IsBlood( splat->GetName() );
	if ( blood ) {
		// It comes out where the shot went in, back at the shooter and down, because that is the side the player
		// sees; the burst goes with the shot, and some of it up to the ceiling.
		// The player's own wounds stay small: that blood is right in front of the eyes.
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
		bloodFluid.Burst( origin, d, 0.18f, speed * 0.8f, own ? 0.3f : 1.0f );
		if ( !own ) {
			if ( bloodFluid.Replaces() && rnd.RandomFloat() < 0.5f ) {
				bloodFluid.Burst( origin, -GoreGravityDir(), 0.15f, CeilingReachSpeed( origin, speed * 0.8f ), 0.6f );
			}
		}
	}
	if ( blood && bloodFluid.Replaces() ) {
		return;
	}
	// End of Code Modification - Liquid Blood Only

	// exit spray along the shot, a smaller one back at the shooter, and a little upwards so
	// ceilings get some too
	Spray( origin, d, 0.6f, count, speed, splat, bleed );
	Spray( origin, -d, 0.9f, count / 3, speed * 0.6f, splat, bleed );
	// Code Modification - Gore Amount: the upward spray is thrown hard enough to reach the ceiling,
	// and some hits paint the ceiling above them right away
	Spray( origin, -GoreGravityDir(), 0.5f, count / 4, CeilingReachSpeed( origin, speed * 0.8f ), splat, bleed );
	if ( rnd.RandomFloat() < g_goreCeilingSplash.GetFloat() ) {
		CeilingSplash( origin, splat, bleed, 1 + rnd.RandomInt( 2.0f * level ), Max( g_goreSplatSize.GetFloat(), 1.0f ) );
	}
	// End of Code Modification - Gore Amount

	// an extra burst of the stock wound particle, so the spray is visible while it flies
	// Code Modification - Gore Textures: with the mod's textures, a spurt of droplets along the shot
	const idDeclParticle *spurt = SpurtParticle( splat, NULL );
	if ( spurt ) {
		Emit( spurt, origin, GoreZAxis( d ) );
	} else
	// End of Code Modification - Gore Textures
	if ( bleed ) {
		Emit( bleed, origin, d.ToMat3() );
	}

	// Code Modification - Blood Runs: blood runs from the wound down the side of the body
	if ( UseGoreTextures( splat ) ) {
		AddBodyRun( ent, origin, d, splat );
	}
	// End of Code Modification - Blood Runs

	// the wound keeps dripping; one drip source per wound, oldest replaced per entity
	if ( g_goreWoundBleedTime.GetFloat() > 0.0f && joint != INVALID_JOINT ) {
		int woundCount = 0, oldest = -1;
		for ( int i = 0; i < drips.Num(); i++ ) {
			if ( drips[i].ent.GetEntity() == ent ) {
				if ( oldest < 0 || drips[i].endTime < drips[oldest].endTime ) {
					oldest = i;
				}
				woundCount++;
			}
		}
		if ( woundCount >= MAX_WOUNDS_PER_ENTITY && oldest >= 0 ) {
			drips.RemoveIndex( oldest );
		}
		if ( drips.Num() < GORE_MAX_DRIPS ) {
			goreDrip_t &w = drips.Alloc();
			w.ent = ent;
			w.joint = joint;
			w.localOrigin = localOrigin;
			w.pos = origin;
			w.normal = -d;
			w.splat = splat;
			w.particle = DripParticle( bleed );
			w.dripsLeft = -1;	// until endTime
			w.nextTime = gameLocal.time + 150 + rnd.RandomInt( 300 );
			w.endTime = gameLocal.time + SEC2MS( g_goreWoundBleedTime.GetFloat() * idMath::Sqrt( level ) );	// Code Modification - Gore Slider
			w.nextBleedTime = gameLocal.time + 2000 + rnd.RandomInt( 1500 );
		}
	}
}

/*
================
idGoreManager::GibBurst
================
*/
// Code Modification - Dismemberment
/*
================
idGoreManager::LimbBurst

Two wound hits at the cut: one along the blow, one out of the stump. The first one stays on the
joint the limb was cut at, so the stump keeps dripping while the body lies there.
================
*/
void idGoreManager::LimbBurst( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	const char *splatName = ent->spawnArgs.RandomPrefix( "mtr_splat_flesh", rnd );
	const char *bleedName = ent->spawnArgs.GetString( "smoke_wound_flesh" );
	const idDeclParticle *bleed = NULL;
	if ( bleedName[0] != '\0' ) {
		bleed = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, bleedName, false ) );
	}
	idVec3 outOfStump = dir;
	if ( outOfStump.Normalize() < 0.001f ) {
		outOfStump = -GoreGravityDir();
	}
	WoundHit( ent, joint, vec3_zero, origin, outOfStump, splatName, bleed );
	WoundHit( ent, INVALID_JOINT, vec3_zero, origin, RandomCone( -GoreGravityDir(), 0.6f ), splatName, bleed );
	// Code Modification - Blood Fluid: an artery pumps out of the stump
	if ( IsBlood( splatName ) ) {
		bloodWound_t wound;
		wound.ent = ent;
		wound.joint = joint;
		wound.origin = origin;
		wound.dir = outOfStump;
		wound.radius = 2.5f;
		wound.flow = 7.0f;
		wound.seconds = 18.0f;
		bloodFluid.AddWound( wound );
		bloodFluid.Burst( origin, outOfStump, 0.5f, g_goreSpraySpeed.GetFloat(), 8.0f );
	}
	// End of Code Modification - Blood Fluid
}
// End of Code Modification - Dismemberment

// Code Modification - Limb Damage
/*
================
idGoreManager::AddTrail
================
*/
void idGoreManager::AddTrail( idEntity *ent, float seconds, const char *splatMaterial, float squirmSeconds ) {
	if ( !Enabled() || !ent || seconds <= 0.0f || trails.Num() >= 64 ) {
		return;
	}
	const idMaterial *splat = SplatMaterial( splatMaterial );
	if ( !splat ) {
		return;
	}
	goreTrail_t &t = trails.Alloc();
	t.ent = ent;
	t.splat = splat;
	t.startTime = gameLocal.time;
	t.endTime = gameLocal.time + SEC2MS( seconds * idMath::Sqrt( Level() ) );
	t.nextTime = gameLocal.time;
	t.squirmEnd = gameLocal.time + SEC2MS( squirmSeconds );
	t.endTime = Max( t.endTime, t.squirmEnd );
	// Code Modification - Blood Fluid: the thrown piece pours while it flies, bounces and slides
	if ( IsBlood( splat->GetName() ) ) {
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
	// End of Code Modification - Blood Fluid
}

/*
================
idGoreManager::ThinkTrails

Drops fall from the limb wherever it is, thick at first and thinning out as it bleeds dry, so a
limb that tumbles across the floor paints the path it took.
================
*/
void idGoreManager::ThinkTrails( void ) {
	const float base = Max( g_goreSplatSize.GetFloat(), 1.0f );
	const bool fluidOnly = trails.Num() && bloodFluid.Replaces();	// Code Modification - Liquid Blood Only
	for ( int i = trails.Num() - 1; i >= 0; i-- ) {
		goreTrail_t &t = trails[i];
		idEntity *ent = t.ent.GetEntity();
		if ( !ent || ent->IsHidden() || gameLocal.time > t.endTime ) {
			GoreRemoveFast( trails, i );
			continue;
		}
		// guts squirm: a ragdoll can't play its wriggle anim, so its bodies get small random pushes
		idPhysics *phys = ent->GetPhysics();
		if ( gameLocal.time < t.squirmEnd && phys->GetNumClipModels() > 1 && rnd.RandomFloat() < 0.3f ) {
			const int body = rnd.RandomInt( phys->GetNumClipModels() );
			const idVec3 push = idVec3( rnd.CRandomFloat(), rnd.CRandomFloat(), 0.3f + 0.5f * rnd.RandomFloat() ) * ( phys->GetMass( body ) * 40.0f );
			phys->ApplyImpulse( body, phys->GetOrigin( body ), push );
		}
		if ( gameLocal.time < t.nextTime ) {
			continue;
		}
		if ( fluidOnly && IsBlood( t.splat->GetName() ) ) {
			continue;	// Code Modification - Liquid Blood Only: its wound (AddTrail) leaves the trail
		}
		const idVec3 pos = ent->GetPhysics()->GetAbsBounds().GetCenter();
		const idVec3 vel = ent->GetPhysics()->GetLinearVelocity() * 0.4f +
			idVec3( rnd.CRandomFloat(), rnd.CRandomFloat(), rnd.RandomFloat() ) * 30.0f;
		SpawnDrop( pos, vel, t.splat, NULL, base * ( 0.3f + 0.5f * rnd.RandomFloat() ), false );
		const float left = idMath::ClampFloat( 0.0f, 1.0f, (float)( t.endTime - gameLocal.time ) / Max( t.endTime - t.startTime, 1 ) );
		t.nextTime = gameLocal.time + 40 + rnd.RandomInt( 60 ) + idMath::FtoiFast( ( 1.0f - left ) * 500.0f );
	}
}

/*
================
idGoreManager::GutSpill

The stomach wound pours: a heavy wound bleed pointing down, a gush of slow drops, and a wide pool
under the body.
================
*/
void idGoreManager::GutSpill( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	const char *splatName = ent->spawnArgs.RandomPrefix( "mtr_splat_flesh", rnd );
	if ( splatName[0] == '\0' ) {
		splatName = "textures/decals/dsplat2";
	}
	const idMaterial *splat = SplatMaterial( splatName );
	if ( !splat ) {
		return;
	}
	const char *bleedName = ent->spawnArgs.GetString( "smoke_wound_flesh" );
	const idDeclParticle *bleed = NULL;
	if ( bleedName[0] != '\0' ) {
		bleed = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, bleedName, false ) );
	}
	const idVec3 down = GoreGravityDir();
	idVec3 out = dir;
	if ( out.Normalize() < 0.001f ) {
		out = -down;
	}
	const float level = Level();
	idVec3 pour = out * 0.4f + down;
	pour.Normalize();
	WoundHit( ent, joint, vec3_zero, origin, pour, splatName, bleed );
	// Code Modification - Blood Fluid
	if ( IsBlood( splatName ) ) {
		bloodWound_t wound;
		wound.ent = ent;
		wound.joint = joint;
		wound.origin = origin;
		wound.dir = pour;
		wound.radius = 4.0f;
		wound.flow = 10.0f;
		wound.seconds = 16.0f;
		bloodFluid.AddWound( wound );
		if ( bloodFluid.Replaces() ) {
			return;		// Code Modification - Liquid Blood Only
		}
	}
	// End of Code Modification - Blood Fluid
	Spray( origin, down, 0.5f, idMath::FtoiFast( 20.0f * level ), g_goreSpraySpeed.GetFloat() * 0.3f, splat, bleed );

	trace_t tr;
	if ( gameLocal.clip.TracePoint( tr, origin, origin + down * 256.0f, CONTENTS_SOLID, ent ) &&
		!( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) ) {
		const float poolSize = Max( g_goreSplatSize.GetFloat(), 1.0f ) * 3.0f * idMath::Sqrt( level );
		idVec3 right, fwd;
		down.NormalVectors( right, fwd );
		for ( int i = 0; i < 3; i++ ) {
			const idVec3 offset = ( right * rnd.CRandomFloat() + fwd * rnd.CRandomFloat() ) * poolSize * 0.5f;
			decalsThisFrame = Min( decalsThisFrame, GORE_MAX_DECALS - 1 );	// a pool is worth going over the budget for
			Splat( tr.endpos + offset, -tr.c.normal, poolSize * ( 0.6f + 0.5f * rnd.RandomFloat() ), splat );
		}
	}
}
// End of Code Modification - Limb Damage

// Code Modification - Blood Runs
static idCVar g_goreBodyRuns( "g_goreBodyRuns", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gore: chance that a wound sends blood running down the side of the body (needs g_goreTextures; 0 = never)", 0.0f, 1.0f );

/*
================
idGoreManager::AddWallRun

A streak of blood that runs down the wall from pos over a few seconds, then drips off its end.
================
*/
void idGoreManager::AddWallRun( const idVec3 &pos, const idVec3 &normal, float length, const idMaterial *splat ) {
	if ( grows.Num() >= GORE_MAX_RUNS ) {
		WallRunDecal( pos, normal, length );
		return;
	}
	goreGrow_t &g = grows.Alloc();
	g.ent = NULL;
	g.onBody = false;
	g.pos = pos;
	g.normal = normal;
	g.length = length;
	g.width = length * 0.6f;
	g.step = 0;
	g.steps = 4;
	g.nextTime = gameLocal.time;
	g.splat = splat;
}

/*
================
idGoreManager::AddBodyRun

Blood running from a wound down the side of a body, as overlays on its animated model, so the streak
moves with the body. Kept in the model's space so it can still grow once the body has moved.
================
*/
void idGoreManager::AddBodyRun( idEntity *ent, const idVec3 &origin, const idVec3 &dir, const idMaterial *splat ) {
	if ( !ent || grows.Num() >= GORE_MAX_RUNS || rnd.RandomFloat() >= g_goreBodyRuns.GetFloat() ) {
		return;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !re || !re->hModel || re->hModel->IsDynamicModel() != DM_CACHED ) {
		return;		// overlays only go on animated md5 models
	}
	goreGrow_t &g = grows.Alloc();
	g.ent = ent;
	g.onBody = true;
	re->axis.ProjectVector( origin - re->origin, g.pos );
	re->axis.ProjectVector( dir, g.normal );
	g.width = 3.0f + rnd.RandomFloat() * 3.0f;
	g.length = ( 14.0f + rnd.RandomFloat() * 22.0f ) * idMath::Sqrt( Level() );
	g.step = 0;
	g.steps = 3;
	g.nextTime = gameLocal.time + 150 + rnd.RandomInt( 250 );
	g.splat = splat;
}

/*
================
idGoreManager::BodyRunOverlay

The wall run image projected onto the model: s across the streak, t from the wound (0) down the body
(1), along the world's down direction as seen from the shot.
================
*/
bool idGoreManager::BodyRunOverlay( idEntity *ent, const idVec3 &localPos, const idVec3 &localDir, float width, float length ) {
	const idMaterial *material = GoreDecalMaterial( GORE_TEX_WALLRUN );	// Code Modification - Wet Blood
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

/*
================
idGoreManager::ThinkGrows
================
*/
void idGoreManager::ThinkGrows( void ) {
	for ( int i = grows.Num() - 1; i >= 0; i-- ) {
		goreGrow_t &g = grows[i];
		if ( gameLocal.time < g.nextTime ) {
			continue;
		}
		g.step++;
		const float len = g.length * g.step / g.steps;
		if ( g.onBody ) {
			idEntity *ent = g.ent.GetEntity();
			if ( !ent || ent->IsHidden() || !BodyRunOverlay( ent, g.pos, g.normal, g.width, len ) ) {
				GoreRemoveFast( grows, i );
				continue;
			}
		} else if ( !WallRunDecal( g.pos, g.normal, len, g.width ) ) {
			if ( decalsThisFrame >= GORE_MAX_DECALS ) {
				g.step--;	// out of decal budget this frame, try again next frame
				continue;
			}
			GoreRemoveFast( grows, i );
			continue;
		}
		if ( g.step >= g.steps ) {
			if ( !g.onBody && rnd.RandomFloat() < g_goreCeilingDrips.GetFloat() ) {
				// the end of the streak drips onto the floor for a while
				const idVec3 gravity = GoreGravityDir();
				idVec3 down = gravity - g.normal * ( gravity * g.normal );
				down.Normalize();
				AddCeilingDrip( g.pos + down * ( len * 0.85f ) - g.normal * 0.5f, g.normal, g.splat, NULL );
			}
			GoreRemoveFast( grows, i );
			continue;
		}
		// slower as it goes, like blood running out of momentum
		g.nextTime = gameLocal.time + 500 + g.step * 350 + rnd.RandomInt( 400 );
	}
}
// End of Code Modification - Blood Runs

// Code Modification - Blood Fluid
/*
================
idGoreManager::FluidStain

A place 3D blood flowed over. The same decals as every other splat, so they join into the same pools.
================
*/
void idGoreManager::FluidStain( const idVec3 &pos, const idVec3 &normal, float size ) {
	const idMaterial *splat = GoreDecalMaterial( "d3remaster/gore/splat_drop1" );
	if ( !splat || !g_decals.GetBool() ) {
		return;
	}
	const float up = -( normal * GoreGravityDir() );
	// Code Modification - Liquid Blood Only: no picture of streaks where the real ones ran
	if ( !bloodFluid.Replaces() && idMath::Fabs( up ) < 0.5f && size >= 14.0f && WallRunDecal( pos, normal, size * 1.8f, size * 0.9f ) ) {
		return;		// a lot of blood on a wall: a streak
	}
	Splat( pos, -normal, size, splat );
}

/*
================
idGoreManager::FluidBodyStain
================
*/
void idGoreManager::FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir ) {
	const idMaterial *splat = GoreDecalMaterial( "d3remaster/gore/splat_drop1" );
	if ( splat ) {
		AddBodyRun( ent, pos, dir, splat );
	}
}
// End of Code Modification - Blood Fluid

// Code Modification - Explosive Gore
/*
================
idGoreManager::RedMist

An enemy blown apart: the gib burst twice over, thrown in every direction, a cloud of the spurt
particle around the body, and a wide splatter on the floor. Explosion damage defs rarely carry a
blood splat, so the stock blood decal stands in when neither the enemy nor the def has one.
================
*/
void idGoreManager::RedMist( idEntity *ent, const idVec3 &dir, const idDict &damageDef ) {
	if ( !Enabled() || !ent ) {
		return;
	}
	idDict def = damageDef;
	if ( ent->spawnArgs.GetString( "mtr_splat_flesh" )[0] == '\0' && def.GetString( "mtr_splat_flesh" )[0] == '\0' ) {
		def.Set( "mtr_splat_flesh", "textures/decals/dsplat2" );
	}
	GibBurst( ent, dir, def );
	// Code Modification - Liquid Blood Only
	if ( bloodFluid.Replaces() ) {
		return;		// one burst of 3D blood is all of it, and idActor::Gib adds its own
	}
	// End of Code Modification - Liquid Blood Only
	GibBurst( ent, -dir, def );

	const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
	const idVec3 center = bounds.GetCenter();
	const idDeclParticle *mist = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, GORE_PRT_SPURT, false ) );
	if ( mist ) {
		const int bursts = idMath::FtoiFast( 6.0f * idMath::Sqrt( Level() ) );
		for ( int i = 0; i < bursts; i++ ) {
			const idVec3 d = RandomCone( -GoreGravityDir(), 1.6f );
			Emit( mist, center + d * ( bounds.GetRadius() * 0.3f ), GoreZAxis( d ) );
		}
	}
}
// End of Code Modification - Explosive Gore

void idGoreManager::GibBurst( idEntity *ent, const idVec3 &dir, const idDict &damageDef ) {
	if ( !Enabled() || !ent ) {
		return;
	}

	// the bleeding monster's own blood, else the damage def's
	const char *splatName = ent->spawnArgs.RandomPrefix( "mtr_splat_flesh", rnd );
	if ( splatName[0] == '\0' ) {
		splatName = damageDef.RandomPrefix( "mtr_splat_flesh", rnd );
	}
	// Code Modification - Liquid Blood Only: a body that bursts always bleeds, also if neither names a splat
	if ( splatName[0] == '\0' && bloodFluid.Replaces() ) {
		splatName = "textures/decals/dsplat2";
	}
	// End of Code Modification - Liquid Blood Only
	const idMaterial *splat = SplatMaterial( splatName );
	if ( !splat ) {
		return;
	}
	const char *bleedName = ent->spawnArgs.GetString( "smoke_wound_flesh" );
	if ( bleedName[0] == '\0' ) {
		bleedName = damageDef.GetString( "smoke_wound_flesh" );
	}
	const idDeclParticle *bleed = NULL;
	if ( bleedName[0] != '\0' ) {
		bleed = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, bleedName, false ) );
	}

	const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
	const idVec3 center = bounds.GetCenter();
	const float level = Level();
	const float scale = Max( g_goreGibScale.GetFloat(), 1.0f ) * level;
	const int count = idMath::FtoiFast( g_goreSprayCount.GetFloat() * scale );
	const float speed = g_goreSpraySpeed.GetFloat() * 1.3f;
	const idVec3 up = -GoreGravityDir();

	// everywhere, biased up and along the killing blow
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d = up;
	}
	// Code Modification - Liquid Blood Only: the body's blood goes in all directions at once
	if ( IsBlood( splat->GetName() ) ) {
		bloodFluid.Burst( center, up, 1.0f, speed * 0.8f, 12.0f );
		bloodFluid.Burst( center, d, 0.6f, speed, 10.0f );
		if ( bloodFluid.Replaces() ) {
			bloodFluid.Burst( center, up, 0.3f, CeilingReachSpeed( center, speed ), 8.0f );
			return;
		}
	}
	// End of Code Modification - Liquid Blood Only
	// Code Modification - Gore Amount: part of the burst reaches the ceiling, which drips afterwards
	Spray( center, up, 1.0f, count / 3, speed, splat, bleed );
	Spray( center, up, 0.4f, count / 6, CeilingReachSpeed( center, speed ), splat, bleed );
	Spray( center, d, 0.8f, count / 2, speed, splat, bleed );
	CeilingSplash( center, splat, bleed, idMath::FtoiFast( 4.0f * level ), Max( g_goreSplatSize.GetFloat(), 1.0f ) * 1.5f );
	// End of Code Modification - Gore Amount

	// bursts of the wound particle scattered over the body
	if ( bleed ) {
		const int bursts = idMath::FtoiFast( 3.0f * level );
		for ( int i = 0; i < bursts; i++ ) {
			idVec3 p;
			p.x = bounds[0].x + rnd.RandomFloat() * ( bounds[1].x - bounds[0].x );
			p.y = bounds[0].y + rnd.RandomFloat() * ( bounds[1].y - bounds[0].y );
			p.z = bounds[0].z + rnd.RandomFloat() * ( bounds[1].z - bounds[0].z );
			Emit( bleed, p, RandomCone( up, 1.0f ).ToMat3() );
		}
	}

	// a pool on the floor under the body
	trace_t tr;
	if ( gameLocal.clip.TracePoint( tr, center, center - up * 256.0f, CONTENTS_SOLID, ent ) ) {
		if ( !( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) ) {
			const float poolSize = Max( g_goreSplatSize.GetFloat(), 1.0f ) * 4.0f * idMath::Sqrt( level );	// Code Modification - Gore Slider: area grows with the amount
			// a pool is worth going over the per frame budget for
			decalsThisFrame = Min( decalsThisFrame, GORE_MAX_DECALS - 1 );
			Splat( tr.endpos, -tr.c.normal, poolSize, splat );
			// Code Modification - Gore Amount: a wider, uneven pool made of a few overlapping splats
			idVec3 right, fwd;
			up.NormalVectors( right, fwd );
			for ( int i = 0; i < 3; i++ ) {
				const idVec3 offset = ( right * rnd.CRandomFloat() + fwd * rnd.CRandomFloat() ) * poolSize * 0.6f;
				decalsThisFrame = Min( decalsThisFrame, GORE_MAX_DECALS - 1 );
				Splat( tr.endpos + offset, -tr.c.normal, poolSize * ( 0.5f + 0.4f * rnd.RandomFloat() ), splat );
			}
			// End of Code Modification - Gore Amount
		}
	}
}

/*
================
idGoreManager::ThinkEmitters
================
*/
void idGoreManager::ThinkEmitters( void ) {
	for ( int i = emitters.Num() - 1; i >= 0; i-- ) {
		const goreEmitter_t &e = emitters[i];
		const bool more = gameLocal.smokeParticles->EmitSmoke( e.particle, e.startTime, e.diversity, e.origin, e.axis
#ifdef _D3XP
			, TIME_GROUP1
#endif
			);
		if ( !more ) {
			GoreRemoveFast( emitters, i );
		}
	}
}

/*
================
idGoreManager::ThinkDrips
================
*/
void idGoreManager::ThinkDrips( void ) {
	const idVec3 down = GoreGravityDir();
	for ( int i = drips.Num() - 1; i >= 0; i-- ) {
		goreDrip_t &d = drips[i];
		const bool wound = d.joint != INVALID_JOINT;

		idVec3 pos;
		idMat3 axis;
		if ( wound ) {
			if ( gameLocal.time > d.endTime || !WoundPosition( d, pos, axis ) ) {
				GoreRemoveFast( drips, i );
				continue;
			}
			// restart the stock bleed particle every few seconds so the wound keeps pumping
			if ( d.particle && gameLocal.time >= d.nextBleedTime ) {
				// Code Modification - Gore Textures: the wound pumps out a spurt along its joint
				const idDeclParticle *spurt = SpurtParticle( d.splat, NULL );
				if ( spurt ) {
					Emit( spurt, pos, GoreZAxis( axis[0] ) );
				} else
				// End of Code Modification - Gore Textures
				Emit( d.particle, pos, axis );
				d.nextBleedTime = gameLocal.time + 2000 + rnd.RandomInt( 2000 );
			}
		} else {
			pos = d.pos;
			axis = d.normal.ToMat3();
		}

		if ( gameLocal.time < d.nextTime ) {
			continue;
		}

		// a drop falls from here, with a slight drift so the drops don't stack on one pixel
		idVec3 right, up;
		down.NormalVectors( right, up );
		const idVec3 drift = ( right * rnd.CRandomFloat() + up * rnd.CRandomFloat() ) * 6.0f;
		// Code Modification - Gore Textures: ceiling drips leave splats big enough to see on the floor
		const float size = Max( g_goreSplatSize.GetFloat(), 1.0f ) * ( wound ? ( 0.25f + 0.25f * rnd.RandomFloat() ) : ( 0.45f + 0.35f * rnd.RandomFloat() ) );
		// End of Code Modification - Gore Textures
		SpawnDrop( pos + down * 1.0f, drift, d.splat, NULL, size, false );
		if ( !wound && g_goreDebug.GetBool() ) {	// Code Modification - Gore Debug
			gameLocal.Printf( "gore: %d drop falls from %s (size %.1f), %d drops in the air\n", gameLocal.time, pos.ToString( 0 ), size, drops.Num() );
		}
		if ( !wound && d.particle ) {
			// Code Modification - Gore Textures: a particle's own gravity pulls along -z of its axis,
			// and down.ToMat3() pointed z sideways, so ceiling drips flew off along the ceiling
			Emit( d.particle, pos, GoreZAxis( -down ) );
			// End of Code Modification - Gore Textures
		}

		if ( wound ) {
			// drips slow down as the wound runs dry
			const float left = idMath::ClampFloat( 0.0f, 1.0f, (float)( d.endTime - gameLocal.time ) / SEC2MS( Max( g_goreWoundBleedTime.GetFloat(), 0.1f ) ) );
			// Code Modification - Gore Amount: g_goreWoundDripRate times as often as the first version
			const float rate = Max( g_goreWoundDripRate.GetFloat(), 0.25f );
			d.nextTime = gameLocal.time + idMath::FtoiFast( ( 200 + rnd.RandomInt( 400 ) + ( 1.0f - left ) * 900.0f ) / rate );
			// End of Code Modification - Gore Amount
		} else {
			if ( --d.dripsLeft <= 0 || gameLocal.time > d.endTime ) {
				GoreRemoveFast( drips, i );
				continue;
			}
			d.nextTime = gameLocal.time + 600 + rnd.RandomInt( 1800 );
		}
	}
}

/*
================
idGoreManager::ThinkRuns
================
*/
void idGoreManager::ThinkRuns( void ) {
	const idVec3 gravity = GoreGravityDir();
	for ( int i = runs.Num() - 1; i >= 0; i-- ) {
		goreRun_t &r = runs[i];
		if ( gameLocal.time < r.nextTime ) {
			continue;
		}

		// downhill direction on the wall
		idVec3 down = gravity - r.normal * ( gravity * r.normal );
		if ( down.Normalize() < 0.3f ) {
			GoreRemoveFast( runs, i );	// not steep enough to run
			continue;
		}
		const idVec3 side = r.normal.Cross( down );
		const float step = 2.0f + rnd.RandomFloat() * 2.0f;
		const idVec3 next = r.pos + down * step + side * ( rnd.CRandomFloat() * 0.6f );

		// stay on the surface
		trace_t tr;
		gameLocal.clip.TracePoint( tr, next + r.normal * 4.0f, next - r.normal * 8.0f, CONTENTS_SOLID, NULL );
		if ( tr.fraction >= 1.0f || ( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) ) {
			// ran off an edge: the blood drips off it
			SpawnDrop( r.pos + down * 1.0f + r.normal * 1.0f, vec3_origin, r.splat, NULL, r.size * 1.5f, false );
			GoreRemoveFast( runs, i );
			continue;
		}
		if ( tr.c.normal * gravity < -0.7f ) {
			// reached the floor: a small pool at the bottom
			Splat( tr.endpos, -tr.c.normal, r.size * 2.5f, r.splat );
			GoreRemoveFast( runs, i );
			continue;
		}
		if ( !Splat( tr.endpos, -tr.c.normal, r.size, r.splat ) ) {
			continue;	// out of decal budget this frame, try again next frame
		}

		r.pos = tr.endpos;
		r.normal = tr.c.normal;
		r.size = Max( r.size * 0.97f, 2.0f );
		r.remaining -= step;
		if ( r.remaining <= 0.0f ) {
			// the end of the streak sometimes lets one more drop go
			if ( rnd.RandomFloat() < 0.3f ) {
				SpawnDrop( r.pos + r.normal * 1.0f, vec3_origin, r.splat, NULL, r.size * 1.5f, false );
			}
			GoreRemoveFast( runs, i );
			continue;
		}
		r.nextTime = gameLocal.time + 40 + rnd.RandomInt( 90 );
	}
}

/*
================
idGoreManager::ThinkDrops
================
*/
void idGoreManager::ThinkDrops( float dt ) {
	const idVec3 gravity = gameLocal.GetGravity();
	for ( int i = drops.Num() - 1; i >= 0; i-- ) {
		goreDrop_t &d = drops[i];
		if ( gameLocal.time > d.dieTime ) {
			GoreRemoveFast( drops, i );
			continue;
		}
		d.vel += gravity * dt;
		const idVec3 end = d.pos + d.vel * dt;
		trace_t tr;
		if ( gameLocal.clip.TracePoint( tr, d.pos, end, CONTENTS_SOLID, NULL ) ) {
			if ( !( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) ) {
				if ( decalsThisFrame >= GORE_MAX_DECALS ) {
					continue;	// keep the drop where it is and land it next frame
				}
				const goreDrop_t drop = d;
				GoreRemoveFast( drops, i );
				Landed( drop, tr );
			} else {
				GoreRemoveFast( drops, i );	// sky
			}
			continue;
		}
		d.pos = end;
	}
}

/*
================
idGoreManager::Think
================
*/
void idGoreManager::Think( void ) {
	if ( !Enabled() ) {
		bloodFluid.Think();	// Code Modification - Blood Fluid: lets it clean up
		if ( drops.Num() || runs.Num() || drips.Num() || emitters.Num() || trails.Num() || grows.Num() ) {
			Clear();
		}
		return;
	}
	if ( !gameLocal.isNewFrame ) {
		return;	// client prediction re-runs: effects advance once per real frame
	}

	if ( lastThinkTime < 0 || gameLocal.time < lastThinkTime ) {
		lastThinkTime = gameLocal.time;
	}
	const float dt = Min( MS2SEC( gameLocal.time - lastThinkTime ), 0.1f );
	lastThinkTime = gameLocal.time;
	decalsThisFrame = 0;

	ThinkEmitters();
	ThinkTrails();		// Code Modification - Limb Damage
	ThinkGrows();		// Code Modification - Blood Runs
	ThinkDrips();
	ThinkRuns();
	if ( dt > 0.0f ) {
		ThinkDrops( dt );
	}
	bloodFluid.Think();		// Code Modification - Blood Fluid: last, its decals get what is left of the budget
}
// End of Code Modification - Gore
