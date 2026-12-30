/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Projectile.h"
#include "Player.h"
#include "Game_local.h"

#include "WallDamage.h"

static idCVar g_wallHoles( "g_wallHoles", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"shots blow holes into walls at the two highest gore levels: every gun at 16X, shotguns and explosions at 8X" );

idWallDamage wallDamage;

const int	GORE_8X = 4;				// g_gore
const int	GORE_16X = 5;

const int	MAX_WALL_HOLES = 1000;		// after that there are only bullet marks
const int	MAX_JOINED = 120;			// the renderer has portals for 128, further ones become craters
const int	MAX_CROWD = 4;				// holes that touch a new one
const float	MAX_THICKNESS = 64.0f;		// of a wall that a shot goes through
const float	MIN_ROOM = 6.0f;			// less space than that behind a wall is only a gap in it
const float	THROAT = 0.6f;				// how narrow a hole is at its narrowest, as the renderer cuts it
const float	MIN_RADIUS = 1.5f;
const char *LINING = "textures/ktest/concretetest";

/*
================
GoreLevel
================
*/
static int GoreLevel( void ) {
	if ( !g_wallHoles.GetBool() || gameLocal.isMultiplayer || gameLocal.inCinematic ) {
		return 0;
	}
	return cvarSystem->GetCVarInteger( "g_gore" );
}

/*
================
BlastRadius

0 = too weak, like the fireball of an imp.
================
*/
static float BlastRadius( const idDict &damageDef ) {
	const float damage = damageDef.GetFloat( "damage", "20" );
	if ( GoreLevel() < GORE_8X || damage < 40.0f || idStr::FindText( damageDef.GetString( "classname" ), "pound", false ) >= 0 ) {
		return 0.0f;
	}
	return idMath::ClampFloat( 6.0f, 18.0f, 5.0f + 0.06f * damage );
}

/*
================
BulletRadius

0 = this one leaves a normal bullet mark.
================
*/
static float BulletRadius( const idProjectile *projectile, const char *damageDefName ) {
	const int level = GoreLevel();
	if ( level < GORE_8X ) {
		return 0.0f;
	}
	if ( projectile->IsType( idBFGProjectile::Type ) ) {
		// its explosion only counts when it hits somebody, against a wall there is none
		const idDict *splash = gameLocal.FindEntityDefDict( projectile->spawnArgs.GetString( "def_splash_damage" ), false );
		return splash ? BlastRadius( *splash ) : 0.0f;
	}
	const bool shotgun = idStr::FindText( damageDefName, "shotgun", false ) >= 0;
	if ( level < GORE_16X && !shotgun ) {
		return 0.0f;
	}
	// guns, not what monsters throw
	const idEntity *owner = projectile->GetOwner();
	if ( idStr::FindText( damageDefName, "bullet", false ) < 0 && ( owner == NULL || !owner->IsType( idPlayer::Type ) ) ) {
		return 0.0f;
	}
	const idDict *damageDef = gameLocal.FindEntityDefDict( damageDefName, false );
	if ( damageDef == NULL || *projectile->spawnArgs.GetString( "def_splash_damage" ) != '\0' ) {
		return 0.0f;		// a rocket makes its hole with its explosion
	}
	// the pellets are many, so each one is small
	return shotgun ? 2.4f : idMath::ClampFloat( 2.6f, 6.0f, 2.4f + 0.06f * damageDef->GetFloat( "damage" ) );
}

/*
================
InWall

Inside of the solid part of the level, or outside of the level.
================
*/
static bool InWall( const idVec3 &p ) {
	return gameRenderWorld->PointInArea( p ) < 0
		|| ( collisionModelManager->Contents( p, NULL, mat3_identity, CONTENTS_SOLID, 0, vec3_origin, mat3_identity ) & CONTENTS_SOLID ) != 0;
}

/*
================
Fits

Is there wall all around at this depth? Next to an edge the inside of a hole would stick out into the air.
================
*/
static bool Fits( const wallHole_t &hole, float radius, float depth, bool wall ) {
	idVec3 left, down;
	hole.dir.NormalVectors( left, down );
	for ( int i = 0; i < 8; i++ ) {
		const float a = i * idMath::TWO_PI / 8.0f;
		if ( InWall( hole.origin + hole.dir * depth + ( left * idMath::Cos( a ) + down * idMath::Sin( a ) ) * ( radius * 1.25f ) ) != wall ) {
			return false;
		}
	}
	return true;
}

/*
================
idWallDamage::Clear
================
*/
void idWallDamage::Clear( void ) {
	holes.Clear();
	numJoined = 0;
	passing = NULL;
}

/*
================
idWallDamage::Save
================
*/
void idWallDamage::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( holes.Num() );
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		savefile->WriteVec3( h.origin );
		savefile->WriteVec3( h.dir );
		savefile->WriteFloat( h.depth );
		savefile->WriteFloat( h.radius );
		savefile->WriteFloat( h.backRadius );
		savefile->WriteInt( h.seed );
		savefile->WriteMaterial( h.lining );
	}
}

/*
================
idWallDamage::Restore
================
*/
void idWallDamage::Restore( idRestoreGame *savefile ) {
	int num;

	Clear();
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		wallHole_t h;
		savefile->ReadVec3( h.origin );
		savefile->ReadVec3( h.dir );
		savefile->ReadFloat( h.depth );
		savefile->ReadFloat( h.radius );
		savefile->ReadFloat( h.backRadius );
		savefile->ReadInt( h.seed );
		savefile->ReadMaterial( h.lining );
		h.atOnce = true;
		Add( h );
	}
}

/*
================
idWallDamage::Add
================
*/
void idWallDamage::Add( const wallHole_t &shape ) {
	hole_t &hole = holes.Alloc();
	hole.shape = shape;
	hole.areas[0] = hole.areas[1] = gameRenderWorld->PointInArea( shape.origin - shape.dir * 2.0f );
	if ( shape.backRadius > 0.0f ) {
		hole.areas[1] = gameRenderWorld->PointInArea( shape.origin + shape.dir * ( shape.depth + 2.0f ) );
		if ( hole.areas[0] != hole.areas[1] ) {
			numJoined++;
			gameLocal.pvs.JoinAreas( hole.areas[0], hole.areas[1] );
		}
	}
	gameRenderWorld->CutWallHole( shape );
}

/*
================
idWallDamage::Make

Goes right through where a room is behind the wall, otherwise it is a crater.
================
*/
bool idWallDamage::Make( const idVec3 &point, const idVec3 &normal, float radius, const idMaterial *hit ) {
	const bool floor = normal * -gameLocal.GetGravity() > 0.7f * gameLocal.GetGravity().Length();
	wallHole_t hole;

	if ( holes.Num() >= MAX_WALL_HOLES || hit == NULL || hit->Coverage() == MC_TRANSLUCENT || hit->HasGui()
		|| ( hit->GetSurfaceFlags() & SURF_NOIMPACT ) ) {
		return false;
	}
	hole.origin = point;
	hole.dir = -normal;
	hole.seed = gameLocal.random.RandomInt( 0x7fff );
	hole.lining = declManager->FindMaterial( LINING, false );
	hole.atOnce = false;
	if ( hole.lining == NULL ) {
		hole.lining = hit;
	}

	while ( !Fits( hole, radius, 1.0f, true ) || !Fits( hole, radius, -1.0f, false ) ) {
		radius *= 0.7f;
		if ( radius < MIN_RADIUS ) {
			return false;
		}
	}
	int crowd = 0;
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		const float distance = ( h.origin - point ).LengthSqr();
		if ( distance < Square( Max( h.radius, radius ) * 0.7f ) && h.radius >= radius * 0.7f ) {
			return true;		// nothing is left there to break
		}
		if ( distance < Square( h.radius + radius ) && ++crowd == MAX_CROWD ) {
			return false;		// every cut splits what the last ones left, which gets slower and shows less and less
		}
	}

	// how thick is it?
	float thickness = 1.0f;
	bool room = false;
	while ( !room && thickness <= MAX_THICKNESS ) {
		if ( InWall( point + hole.dir * thickness ) ) {
			thickness += 1.0f;
			continue;
		}
		room = true;
		for ( float z = 1.0f; z <= MIN_ROOM && room; z += 1.0f ) {
			room = !InWall( point + hole.dir * ( thickness + z ) );
		}
		if ( !room ) {
			break;				// a gap in the wall, which nobody should look into
		}
	}

	hole.radius = radius;
	hole.backRadius = 0.0f;
	// shoes would float over a deep hole in the floor
	hole.depth = floor ? Min( 2.5f, radius ) : Max( radius * 1.4f, 4.0f );
	if ( room && !floor && numJoined < MAX_JOINED ) {
		float back = radius * 1.5f;
		while ( back >= MIN_RADIUS && ( !Fits( hole, back, thickness - 1.0f, true ) || !Fits( hole, back, thickness + 1.0f, false ) ) ) {
			back *= 0.7f;
		}
		if ( back >= MIN_RADIUS ) {
			hole.backRadius = back;
			hole.depth = thickness;
		}
	}
	if ( hole.backRadius == 0.0f && hole.depth > thickness - 1.0f ) {
		hole.depth = thickness - 1.0f;
		if ( hole.depth < 1.0f ) {
			return false;
		}
	}
	Add( hole );
	return true;
}

/*
================
idWallDamage::BulletHit
================
*/
void idWallDamage::BulletHit( const idProjectile *projectile, const char *damageDefName, const trace_t &collision ) {
	if ( collision.c.entityNum != ENTITYNUM_WORLD ) {
		return;
	}
	const float radius = BulletRadius( projectile, damageDefName );
	if ( radius > 0.0f ) {
		Make( collision.c.point, collision.c.normal, radius, collision.c.material );
	}
}

/*
================
idWallDamage::Explosion

The closest wall gets the hole.
================
*/
void idWallDamage::Explosion( const idVec3 &origin, const idDict &damageDef ) {
	const float radius = BlastRadius( damageDef );
	trace_t best, tr;

	if ( radius <= 0.0f ) {
		return;
	}
	best.fraction = 1.0f;
	const float reach = radius * 2.0f;
	for ( int i = 0; i < 6; i++ ) {
		idVec3 dir = vec3_origin;
		dir[i >> 1] = i & 1 ? reach : -reach;
		gameLocal.clip.TracePoint( tr, origin, origin + dir, MASK_SOLID, NULL );
		if ( tr.fraction >= 1.0f || tr.c.entityNum != ENTITYNUM_WORLD ) {
			continue;
		}
		// straight at the surface, which may be slanted
		gameLocal.clip.TracePoint( tr, origin, origin - tr.c.normal * reach, MASK_SOLID, NULL );
		if ( tr.fraction < best.fraction && tr.c.entityNum == ENTITYNUM_WORLD ) {
			best = tr;
		}
	}
	if ( best.fraction < 1.0f ) {
		Make( best.c.point, best.c.normal, radius * ( 1.0f - 0.5f * best.fraction ), best.c.material );
	}
}

/*
================
idWallDamage::IsHole
================
*/
bool idWallDamage::IsHole( const idVec3 &point ) const {
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		const idVec3 v = point - h.origin;
		const float z = v * h.dir;
		if ( idMath::Fabs( z ) < 4.0f && ( v - h.dir * z ).LengthSqr() < Square( h.radius ) ) {
			return true;
		}
	}
	return false;
}

/*
================
idWallDamage::Through

Does a line that meets a wall at this point go through a hole?
================
*/
bool idWallDamage::Through( const idVec3 &point, const idVec3 &dir, float size, idVec3 &exit ) const {
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		const float along = dir * h.dir;
		const float z = ( point - h.origin ) * h.dir;
		if ( h.backRadius <= 0.0f || idMath::Fabs( along ) < 0.1f || z < -4.0f || z > h.depth + 4.0f ) {
			continue;
		}
		// where it enters, where the hole is narrowest and where it leaves
		const float at[3] = { 0.0f, 0.3f * h.depth, h.depth };
		const float open[3] = { h.radius, h.radius * THROAT, h.backRadius };
		bool clear = true;
		for ( int j = 0; j < 3 && clear; j++ ) {
			const idVec3 p = point + dir * ( ( at[j] - z ) / along );
			const float r = open[j] - 0.5f * size;
			clear = r > 0.0f && ( p - h.origin - h.dir * at[j] ).LengthSqr() < Square( r );
		}
		if ( clear ) {
			const float end = along > 0.0f ? h.depth + 1.0f + size : -1.0f - size;
			exit = point + dir * ( ( end - z ) / along );
			return true;
		}
	}
	return false;
}

/*
================
idWallDamage::PassProjectile
================
*/
bool idWallDamage::PassProjectile( idProjectile *projectile, const trace_t &collision, const idVec3 &velocity ) {
	if ( !holes.Num() || collision.c.entityNum != ENTITYNUM_WORLD ) {
		return false;
	}
	idVec3 dir = velocity;
	if ( dir.Normalize() < 1.0f ) {
		return false;
	}
	const idBounds &bounds = projectile->GetPhysics()->GetBounds();
	const float size = Max( bounds[1].x - bounds[0].x, bounds[1].y - bounds[0].y ) * 0.5f;
	if ( !Through( collision.endpos, dir, size, passOrigin ) ) {
		return false;
	}
	passing = projectile;
	passVelocity = velocity;
	return true;
}

/*
================
idWallDamage::FinishPass

The physics can't move a body while they evaluate it, so this waits until they are done.
================
*/
void idWallDamage::FinishPass( idProjectile *projectile ) {
	if ( passing != projectile ) {
		return;
	}
	passing = NULL;
	projectile->GetPhysics()->SetOrigin( passOrigin );
	projectile->GetPhysics()->SetLinearVelocity( passVelocity );
	projectile->UpdateVisuals();
}

/*
================
idWallDamage::Translation
================
*/
void idWallDamage::Translation( trace_t &results, const idVec3 &start, const idVec3 &end, const idClipModel *mdl,
		const idMat3 &axis, int contentMask, const idEntity *passEntity ) const {
	gameLocal.clip.Translation( results, start, end, mdl, axis, contentMask, passEntity );
	if ( !holes.Num() ) {
		return;
	}
	idVec3 dir = end - start;
	const float length = dir.Normalize();
	const float size = mdl ? Max( mdl->GetBounds()[1].x - mdl->GetBounds()[0].x, mdl->GetBounds()[1].y - mdl->GetBounds()[0].y ) * 0.5f : 0.0f;
	idVec3 exit;
	for ( int i = 0; i < 4 && results.fraction < 1.0f && results.c.entityNum == ENTITYNUM_WORLD; i++ ) {
		if ( !Through( results.endpos, dir, size, exit ) ) {
			return;
		}
		const float done = ( exit - start ) * dir;
		if ( done >= length ) {
			return;
		}
		gameLocal.clip.Translation( results, exit, end, mdl, axis, contentMask, passEntity );
		results.fraction = results.fraction >= 1.0f ? 1.0f : ( done + results.fraction * ( length - done ) ) / length;
	}
}
