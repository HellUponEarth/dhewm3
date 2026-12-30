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
#include "BrittleFracture.h"
#include "Projectile.h"
#include "Player.h"
#include "Game_local.h"

#include "BendLattice.h"
#include "Gore.h"
#include "GoreLevel.h"
#include "Tear.h"
#include "WallDamage.h"

static idCVar g_wallHoles( "g_wallHoles", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"shots dent metal and chip rock, more so at higher gore levels, and blow holes into walls at the two highest: every gun at 16X, "
	"at 8X only shotguns and explosions, and not into metal" );

idWallDamage wallDamage;

const int	GORE_8X = 4;				// g_gore
const int	GORE_16X = 5;

const int	MAX_WALL_HOLES = 1000;		// after that there are only bullet marks
const int	MAX_JOINED = 120;			// the renderer has portals for 128, further ones become craters
const int	MAX_CROWD = 4;				// holes that touch a new one
const float	MAX_THICKNESS = 64.0f;		// of a wall that a shot goes through
const float	MIN_ROOM = 6.0f;			// less space than that behind a wall is only a gap in it
const float	MIN_RADIUS = 1.5f;
const char *LINING = "textures/ktest/concretetest";
const char *LINING_METAL = "textures/caves/metalswatch1";

const int	NUM_DENTS = 8;				// the first half are small and steep, from bullets, the others wide, from explosions
const int	NUM_CHIPS = 6;				// after them, what breaks off of rock and concrete
const float	MAX_BEND = 12.0f;			// however often the same place is hit
const float	MIN_BEND = 0.3f;			// less than that is not worth it
const float	MIN_BEND_SIZE = 2.5f;
const float	SOFT_FRONT = 8.0f;			// what sticks out of a curved thing by less moves along, the modelled walls do by up to 6
const float	CHIP_DEPTH = 0.65f;			// of the dent that metal would have
const float	CHIP_SIZE = 0.75f;

static idVec3	dents[NUM_DENTS + NUM_CHIPS][WALL_BEND_POINTS * WALL_BEND_POINTS];
static bool		dentsReady = false;

/*
====================
BendPlate

	Presses something round into a square plate that is held at its edges, and lets go of it. What stays is the dent.
====================
*/
static void BendPlate( int index ) {
	const int CELLS = 16;
	const int PRESS_STEPS = 24, REST_STEPS = 12;
	const float HALF = 20.0f, THICK = 2.0f, STEP = 1.0f / 60.0f;
	const bool blast = index >= NUM_DENTS / 2;
	const int cells[3] = { CELLS, 1, CELLS };
	const idBounds plate( idVec3( -HALF, 0.0f, -HALF ), idVec3( HALF, THICK, HALF ) );
	idBendLattice::bendMaterial_t metal = { 1.0e6f, 0.02f, 1.0f };
	idBendLattice lattice;
	byte filled[CELLS * CELLS];
	idRandom2 random( 77 + index * 131 );

	memset( filled, 1, sizeof( filled ) );
	const int grid = lattice.AddGrid( plate, cells, filled, metal );
	const float edge = HALF / CELLS;
	for ( int i = 0; i < 4; i++ ) {
		idBounds side = plate;		// from the edge inwards
		side[( i & 1 ) ^ 1][i & 2] = ( i & 1 ? 1.0f : -1.0f ) * ( HALF - edge );
		lattice.Pin( grid, side.Expand( 0.01f ) );
	}

	// an explosion isn't one round thing, what it throws leaves smaller marks in the large one
	const int num = blast ? 9 : 1;
	const float press = 9.0f;
	idVec3 start[9];
	for ( int i = 0; i < num; i++ ) {
		idBendLattice::bendPusher_t pusher;
		const float across = i ? 3.0f : blast ? 9.0f : 3.5f;
		const float off = i ? 13.0f : 1.5f;
		pusher.radius.Set( across * ( 1.0f + 0.3f * random.CRandomFloat() ), 9.0f, across * ( 1.0f + 0.3f * random.CRandomFloat() ) );
		start[i].Set( off * random.CRandomFloat(), -9.0f, off * random.CRandomFloat() );
		if ( i ) {
			// less far out
			const float out = idVec2( start[i].x, start[i].z ).Length() / 18.0f;
			start[i].y -= press * out * ( 0.6f + 0.4f * random.RandomFloat() ) - 1.0f;
		}
		pusher.center = start[i];
		lattice.pushers.Append( pusher );
	}
	for ( int s = 1; s <= PRESS_STEPS; s++ ) {
		for ( int i = 0; i < num; i++ ) {
			lattice.pushers[i].center.y = start[i].y + press * s / PRESS_STEPS;
		}
		lattice.Step( STEP );
	}
	lattice.pushers.Clear();
	for ( int s = 0; s < REST_STEPS; s++ ) {
		lattice.Step( STEP );
	}

	idVec3 *dent = dents[index];
	const int last = WALL_BEND_POINTS - 1;
	float deepest = 0.01f;
	for ( int j = 0; j <= last; j++ ) {
		for ( int i = 0; i <= last; i++ ) {
			idVec3 &move = dent[j * WALL_BEND_POINTS + i];
			const idVec3 rest( ( 2.0f * i / last - 1.0f ) * HALF, 0.0f, ( 2.0f * j / last - 1.0f ) * HALF );
			idVec3 pos;
			idMat3 gradient;
			lattice.Deform( grid, rest, pos, gradient );
			pos -= rest;
			move.Set( pos.x, pos.z, pos.y );
			if ( i == 0 || j == 0 || i == last || j == last ) {
				move.Zero();	// or the wall would come apart there
			}
			deepest = Max( deepest, move.z );
		}
	}
	for ( int i = 0; i < WALL_BEND_POINTS * WALL_BEND_POINTS; i++ ) {
		dent[i] *= 1.0f / deepest;
	}
}

/*
====================
BreakChip

	Rock doesn't bend, it breaks along planes: a ragged outline, and a bottom that is made of a few tilted faces.
====================
*/
static void BreakChip( int index ) {
	const int CHIP_PLANES = 9, last = WALL_BEND_POINTS - 1;	// PLANES alone is a macro of Windows
	idRandom2 random( 501 + index * 77 );
	idVec3 *chip = dents[NUM_DENTS + index];
	idVec3 plane[CHIP_PLANES];		// how steep it goes down from the outline, and how far out it starts
	float deepest = 0.01f;

	for ( int i = 0; i < CHIP_PLANES; i++ ) {
		const float a = ( i + 0.7f * random.RandomFloat() ) * idMath::TWO_PI / CHIP_PLANES;
		const float steep = 0.8f + 1.6f * random.RandomFloat();
		plane[i].Set( steep * idMath::Cos( a ), steep * idMath::Sin( a ), steep * ( 0.6f + 0.3f * random.RandomFloat() ) );
	}
	for ( int i = 0; i < WALL_BEND_POINTS * WALL_BEND_POINTS; i++ ) {
		const float x = 2.0f * ( i % WALL_BEND_POINTS ) / last - 1.0f;
		const float y = 2.0f * ( i / WALL_BEND_POINTS ) / last - 1.0f;
		float deep = 1.0f + 0.25f * x - 0.2f * y;
		for ( int j = 0; j < CHIP_PLANES; j++ ) {
			deep = Min( deep, plane[j].z - plane[j].x * x - plane[j].y * y );
		}
		chip[i].Set( 0.0f, 0.0f, Max( 0.0f, deep ) );
		if ( idMath::Fabs( x ) > 0.99f || idMath::Fabs( y ) > 0.99f ) {
			chip[i].z = 0.0f;
		}
		deepest = Max( deepest, chip[i].z );
	}
	for ( int i = 0; i < WALL_BEND_POINTS * WALL_BEND_POINTS; i++ ) {
		chip[i].z /= deepest;
	}
}

/*
====================
BendPlates
====================
*/
static void BendPlates( void *data, int begin, int end ) {
	for ( int i = begin; i < end; i++ ) {
		BendPlate( i );
	}
}

/*
====================
MakeDents
====================
*/
static void MakeDents( void ) {
	if ( dentsReady ) {
		return;
	}
	if ( jobSystem != NULL ) {
		jobSystem->ParallelFor( "wallDents", BendPlates, NULL, NUM_DENTS );
	} else {
		BendPlates( NULL, 0, NUM_DENTS );
	}
	for ( int i = 0; i < NUM_CHIPS; i++ ) {
		BreakChip( i );
	}
	dentsReady = true;
}

/*
====================
WallGore

	The gore level as far as walls are concerned, 0 = they stay as they are.
====================
*/
static int WallGore( void ) {
	if ( !g_wallHoles.GetBool() || gameLocal.isMultiplayer || gameLocal.inCinematic ) {
		return 0;
	}
	return goreManager.Level();
}

/*
====================
BlastForce

	0 = too weak, like the fireball of an imp.
====================
*/
static float BlastForce( const idDict &damageDef ) {
	const float damage = damageDef.GetFloat( "damage", "20" );
	if ( WallGore() <= 0 || damage < 40.0f || idStr::FindText( damageDef.GetString( "classname" ), "pound", false ) >= 0 ) {
		return 0.0f;
	}
	return idMath::ClampFloat( 6.0f, 18.0f, 5.0f + 0.06f * damage );
}

/*
====================
BlastRadius

	Of the hole
====================
*/
static float BlastRadius( const idDict &damageDef ) {
	return WallGore() < GORE_8X ? 0.0f : BlastForce( damageDef );
}

/*
====================
BulletDef

	The damage def of a shot from a gun, NULL = not a gun, or an explosion does the work.
====================
*/
static const idDict *BulletDef( const idProjectile *projectile, const char *damageDefName ) {
	// guns, not what monsters throw
	const idEntity *owner = projectile->GetOwner();
	if ( idStr::FindText( damageDefName, "bullet", false ) < 0 && ( owner == NULL || !owner->IsType( idPlayer::Type ) ) ) {
		return NULL;
	}
	if ( *projectile->spawnArgs.GetString( "def_splash_damage" ) != '\0' ) {
		return NULL;		// a rocket makes its hole with its explosion
	}
	const idDict *damageDef = gameLocal.FindEntityDefDict( damageDefName, false );
	return damageDef != NULL && damageDef->GetFloat( "damage" ) > 0.0f ? damageDef : NULL;
}

/*
====================
BulletRadius

	0 = this one leaves a normal bullet mark.
====================
*/
static float BulletRadius( const idProjectile *projectile, const char *damageDefName ) {
	if ( WallGore() < GORE_8X ) {
		return 0.0f;
	}
	if ( projectile->IsType( idBFGProjectile::Type ) ) {
		// its explosion only counts when it hits somebody, against a wall there is none
		const idDict *splash = gameLocal.FindEntityDefDict( projectile->spawnArgs.GetString( "def_splash_damage" ), false );
		return splash ? BlastRadius( *splash ) : 0.0f;
	}
	const idDict *damageDef = BulletDef( projectile, damageDefName );
	if ( damageDef == NULL ) {
		return 0.0f;
	}
	if ( idTearManager::IsShotgun( *damageDef ) ) {
		return 2.4f;		// the pellets are many, so each one is small
	}
	return WallGore() < GORE_16X ? 0.0f : idMath::ClampFloat( 2.6f, 6.0f, 2.4f + 0.06f * damageDef->GetFloat( "damage" ) );
}

/*
====================
BulletBend

	How deep it presses metal in, 0 = not at all
====================
*/
static float BulletBend( const idProjectile *projectile, const char *damageDefName ) {
	if ( WallGore() <= 0 ) {
		return 0.0f;
	}
	if ( projectile->IsType( idBFGProjectile::Type ) ) {
		return MAX_BEND * GoreLevel().dent;
	}
	const idDict *damageDef = BulletDef( projectile, damageDefName );
	if ( damageDef == NULL ) {
		return 0.0f;
	}
	const float bend = idTearManager::IsShotgun( *damageDef ) ? 2.0f : idMath::ClampFloat( 2.5f, 5.0f, 2.0f + 0.05f * damageDef->GetFloat( "damage" ) );
	return bend * GoreLevel().dent;
}

/*
====================
NameHas
====================
*/
static bool NameHas( const idMaterial *material, const char *const *words, int num ) {
	for ( int i = 0; i < num; i++ ) {
		if ( idStr::FindText( material->GetName(), words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
LiningOf

	What the inside looks like. Rock goes on as it is, but behind the paint of a wall there is concrete, or bare metal.
====================
*/
static const idMaterial *LiningOf( const idMaterial *material, bool metal, bool behind = false ) {
	static const char *solid[] = { "rock", "rubble", "hell", "stone", "brick", "dirt", "mud", "flesh", "organic", "wood" };
	const bool plain = !material->HasAmbient() && material->Coverage() == MC_OPAQUE;	// it doesn't glow, and isn't see-through
	if ( plain && !behind && ( metal || NameHas( material, solid, sizeof( solid ) / sizeof( solid[0] ) ) ) ) {
		return material;
	}
	const idMaterial *lining = declManager->FindMaterial( metal ? LINING_METAL : LINING, false );
	return lining != NULL ? lining : material;
}

/*
====================
IsMetal

	Hardly any wall of the levels says what it is made of. Those of the base are metal, so what isn't is told by its name.
====================
*/
static bool IsMetal( const idMaterial *material ) {
	// the caves have as much metal in them as the rest, only what the ancients built starts with these
	static const char *others[] = { "rock", "rubble", "caves/s_", "caves/tem", "hell", "stone", "concrete", "brick", "dirt", "mud", "flesh", "tile", "wood", "plaster", "skin", "organic" };
	if ( material->GetSurfaceType() != SURFTYPE_NONE ) {
		return material->GetSurfaceType() == SURFTYPE_METAL || material->GetSurfaceType() == SURFTYPE_RICOCHET;
	}
	if ( idStr::FindText( material->GetName(), "metal", false ) >= 0 ) {
		return true;
	}
	return !NameHas( material, others, sizeof( others ) / sizeof( others[0] ) );
}

/*
====================
CanDent

	What has joints is bent by them, and glass has its own way to break.
====================
*/
static bool CanDent( const idEntity *entity ) {
	if ( entity == NULL || entity->IsHidden() || entity->IsType( idActor::Type ) || entity->IsType( idItem::Type )
		|| entity->IsType( idProjectile::Type ) || entity->IsType( idBrittleFracture::Type ) || entity->IsType( idAFAttachment::Type ) ) {
		return false;
	}
	const renderEntity_t *render = const_cast<idEntity *>( entity )->GetRenderEntity();
	return render->hModel != NULL && render->callback == NULL && render->hModel->IsDynamicModel() == DM_STATIC && !render->hModel->IsDefaultModel();
}

/*
====================
IsPliable

	gives way like metal, but doesn't tear like it
====================
*/
static bool IsPliable( const idMaterial *material ) {
	return material->GetSurfaceType() == SURFTYPE_CARDBOARD || material->GetSurfaceType() == SURFTYPE_PLASTIC;
}

/*
====================
ModelOf

	NULL = the level
====================
*/
static idRenderModel *ModelOf( const idEntity *entity ) {
	return entity ? const_cast<idEntity *>( entity )->GetRenderEntity()->hModel : NULL;
}

/*
====================
InWall

	Inside of the solid part of the level, or outside of the level. With an entity inside of that, in its own space. Curved surfaces
	and what isn't made of brushes have no inside.
====================
*/
static bool InWall( const idVec3 &p, const idEntity *entity ) {
	if ( entity ) {
		const idClipModel *clip = entity->GetPhysics()->GetClipModel();
		return clip != NULL && !clip->IsRenderModel()
			&& collisionModelManager->Contents( p, NULL, mat3_identity, MASK_SOLID, clip->Handle(), vec3_origin, mat3_identity ) != 0;
	}
	return gameRenderWorld->PointInArea( p ) < 0
		|| ( collisionModelManager->Contents( p, NULL, mat3_identity, CONTENTS_SOLID, 0, vec3_origin, mat3_identity ) & CONTENTS_SOLID ) != 0;
}

/*
====================
Fits

	Is there wall all around at this depth? Next to an edge the inside of a hole would stick out into the air.
====================
*/
static bool Fits( const wallHole_t &hole, float radius, float depth, bool wall, const idEntity *entity = NULL ) {
	idVec3 left, down;
	hole.dir.NormalVectors( left, down );
	for ( int i = 0; i < 8; i++ ) {
		const float a = i * idMath::TWO_PI / 8.0f;
		if ( InWall( hole.origin + hole.dir * depth + ( left * idMath::Cos( a ) + down * idMath::Sin( a ) ) * ( radius * 1.25f ), entity ) != wall ) {
			return false;
		}
	}
	return true;
}

/*
====================
Flat

	Is the wall there everywhere behind a dent, or nowhere in front of it?
====================
*/
static bool Flat( const wallHole_t &hole, float depth, bool wall, const idEntity *entity ) {
	const int STEPS = 5;
	idVec3 axes[2];
	hole.dir.NormalVectors( axes[0], axes[1] );
	for ( int i = 0; i < STEPS * STEPS; i++ ) {
		const float x = ( 2.0f * ( i % STEPS ) / ( STEPS - 1 ) - 1.0f ) * hole.bendSize[0];
		const float y = ( 2.0f * ( i / STEPS ) / ( STEPS - 1 ) - 1.0f ) * hole.bendSize[1];
		if ( InWall( hole.bendMiddle + hole.dir * depth + axes[0] * x + axes[1] * y, entity ) != wall ) {
			return false;
		}
	}
	return true;
}

/*
====================
Thickness

	Of the wall at this point. room = there is space behind it that somebody can look into.
====================
*/
static float Thickness( const idVec3 &point, const idVec3 &dir, bool &room, const idEntity *entity = NULL ) {
	float thickness = 1.0f;
	room = false;
	while ( thickness <= MAX_THICKNESS && InWall( point + dir * thickness, entity ) ) {
		thickness += 1.0f;
	}
	if ( thickness <= MAX_THICKNESS ) {
		room = true;
		for ( float z = 1.0f; z <= MIN_ROOM && room; z += 1.0f ) {
			room = !InWall( point + dir * ( thickness + z ), entity );
		}
	}
	return thickness;
}

/*
====================
idWallDamage::Clear
====================
*/
void idWallDamage::Clear( void ) {
	// takes too long for the first shot of a fight
	if ( g_wallHoles.GetBool() && !gameLocal.isMultiplayer ) {
		MakeDents();
	}
	holes.Clear();
	waiting.Clear();
	numJoined = 0;
	passing = NULL;
}

/*
====================
idWallDamage::Save
====================
*/
void idWallDamage::Save( idSaveGame *savefile ) const {
	// an entity may be gone by now, or have the model of its wreck
	idList<int> there;
	for ( int i = 0; i < holes.Num(); i++ ) {
		if ( holes[i].shape.model == NULL || ( holes[i].entity.GetEntity() && ModelOf( holes[i].entity.GetEntity() ) == holes[i].shape.model ) ) {
			there.Append( i );
		}
	}
	savefile->WriteInt( there.Num() );
	for ( int i = 0; i < there.Num(); i++ ) {
		const wallHole_t &h = holes[there[i]].shape;
		savefile->WriteObject( h.model ? holes[there[i]].entity.GetEntity() : NULL );
		savefile->WriteFloat( h.bendFront );
		savefile->WriteVec3( h.origin );
		savefile->WriteVec3( h.dir );
		savefile->WriteFloat( h.depth );
		savefile->WriteFloat( h.radius );
		savefile->WriteFloat( h.backRadius );
		savefile->WriteInt( h.seed );
		savefile->WriteMaterial( h.lining );
		savefile->WriteBool( h.torn );
		savefile->WriteFloat( h.bend );
		savefile->WriteVec3( h.bendMiddle );
		savefile->WriteFloat( h.bendSize[0] );
		savefile->WriteFloat( h.bendSize[1] );
		savefile->WriteFloat( h.bendFall );
		savefile->WriteInt( h.bendTurn );
		savefile->WriteInt( h.bendShape ? (int)( ( h.bendShape - dents[0] ) / ( WALL_BEND_POINTS * WALL_BEND_POINTS ) ) : 0 );
	}
}

/*
====================
idWallDamage::Restore
====================
*/
void idWallDamage::Restore( idRestoreGame *savefile ) {
	int num;

	Clear();
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		wallHole_t h;
		idEntity *entity = NULL;
		h.model = NULL;
		h.bendFront = 0.0f;
		if ( savefile->GetInternalSavegameVersion() >= 7 ) {
			savefile->ReadObject( reinterpret_cast<idClass *&>( entity ) );
			savefile->ReadFloat( h.bendFront );
		}
		savefile->ReadVec3( h.origin );
		savefile->ReadVec3( h.dir );
		savefile->ReadFloat( h.depth );
		savefile->ReadFloat( h.radius );
		savefile->ReadFloat( h.backRadius );
		savefile->ReadInt( h.seed );
		savefile->ReadMaterial( h.lining );
		savefile->ReadBool( h.torn );
		savefile->ReadFloat( h.bend );
		savefile->ReadVec3( h.bendMiddle );
		savefile->ReadFloat( h.bendSize[0] );
		savefile->ReadFloat( h.bendSize[1] );
		savefile->ReadFloat( h.bendFall );
		savefile->ReadInt( h.bendTurn );
		int dent;
		savefile->ReadInt( dent );
		if ( h.bend > 0.0f ) {
			MakeDents();
		}
		h.bendShape = dents[idMath::ClampInt( 0, NUM_DENTS + NUM_CHIPS - 1, dent )];
		h.atOnce = true;
		if ( entity ) {
			// it is not restored yet
			holes.Alloc().shape = h;
			waiting.AssureSize( holes.Num(), NULL );
			waiting[holes.Num() - 1] = entity;
		} else {
			Add( h, NULL );
		}
	}
}

/*
====================
idWallDamage::RestoreEntities
====================
*/
void idWallDamage::RestoreEntities( void ) {
	idList<hole_t> all = holes;
	int num = 0;

	for ( int i = 0; i < all.Num(); i++ ) {
		if ( i >= waiting.Num() || waiting[i] == NULL ) {
			holes[num++] = all[i];
		}
	}
	holes.SetNum( num, false );
	for ( int i = 0; i < waiting.Num(); i++ ) {
		if ( waiting[i] && CanDent( waiting[i] ) ) {
			Add( all[i].shape, waiting[i] );
		}
	}
	waiting.Clear();
}

/*
====================
idWallDamage::Add
====================
*/
void idWallDamage::Add( const wallHole_t &shape, idEntity *entity ) {
	hole_t &hole = holes.Alloc();
	hole.shape = shape;
	hole.shape.model = NULL;
	hole.entity = entity;
	if ( entity ) {
		idRenderModel *&model = entity->GetRenderEntity()->hModel;
		idRenderModel *own = gameRenderWorld->OwnModel( model );
		if ( own == NULL ) {
			holes.SetNum( holes.Num() - 1, false );
			return;
		}
		model = own;
		hole.shape.model = own;
		hole.areas[0] = hole.areas[1] = -1;
		entity->UpdateVisuals();
		gameRenderWorld->CutWallHole( hole.shape );
		return;
	}
	hole.areas[0] = hole.areas[1] = gameRenderWorld->PointInArea( shape.origin - shape.dir * 2.0f );
	if ( shape.backRadius > 0.0f ) {
		hole.areas[1] = gameRenderWorld->PointInArea( shape.origin + shape.dir * ( shape.depth + 2.0f ) );
		if ( hole.areas[0] != hole.areas[1] ) {
			numJoined++;
			gameLocal.pvs.JoinAreas( hole.areas[0], hole.areas[1] );
		}
	}
	gameRenderWorld->CutWallHole( hole.shape );
}

/*
====================
idWallDamage::Make

	Goes right through where a room is behind the wall, otherwise it is a crater.
====================
*/
bool idWallDamage::Make( const idVec3 &point, const idVec3 &normal, float radius, const idMaterial *hit ) {
	const bool floor = normal * -gameLocal.GetGravity() > 0.7f * gameLocal.GetGravity().Length();
	wallHole_t hole;

	if ( holes.Num() >= MAX_WALL_HOLES ) {
		return false;
	}
	hole.origin = point;
	hole.dir = -normal;
	hole.seed = gameLocal.random.RandomInt( 0x7fff );
	hole.lining = LiningOf( hit, false );
	hole.atOnce = false;
	hole.torn = false;
	hole.bend = 0.0f;
	hole.bendMiddle = point;
	hole.bendSize[0] = hole.bendSize[1] = hole.bendFall = hole.bendFront = 0.0f;
	hole.bendTurn = 0;
	hole.bendShape = NULL;

	while ( !Fits( hole, radius, 1.0f, true ) || !Fits( hole, radius, -1.0f, false ) ) {
		radius *= 0.7f;
		if ( radius < MIN_RADIUS ) {
			return false;
		}
	}
	int crowd = 0;
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		if ( h.model ) {
			continue;
		}
		const float distance = ( h.origin - point ).LengthSqr();
		if ( distance < Square( Max( h.radius, radius ) * 0.7f ) && h.radius >= radius * 0.7f ) {
			return true;		// nothing is left there to break
		}
		if ( distance < Square( h.radius + radius ) && ++crowd == MAX_CROWD ) {
			return false;		// every cut splits what the last ones left, which gets slower and shows less and less
		}
	}

	// how thick is it?
	bool room;
	const float thickness = Thickness( point, hole.dir, room );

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
	Add( hole, NULL );
	return true;
}

/*
====================
idWallDamage::BendAt

	How deep it is pressed in here already
====================
*/
float idWallDamage::BendAt( const target_t &target, const idVec3 &point ) const {
	const idRenderModel *model = ModelOf( target.entity );
	float bend = 0.0f;
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		if ( h.model != model || h.bend <= 0.0f || h.dir * target.normal > -0.7f ) {
			continue;
		}
		idVec3 left, down;
		h.dir.NormalVectors( left, down );
		const idVec3 v = point - h.bendMiddle;
		const float distance = Square( v * left / h.bendSize[0] ) + Square( v * down / h.bendSize[1] );
		if ( distance < 1.0f && idMath::Fabs( v * h.dir ) < MAX_BEND ) {
			bend += h.bend * ( 1.0f - distance );
		}
	}
	return bend;
}

/*
====================
idWallDamage::HitMetal

	Presses the metal in, and tears it open if radius isn't 0. With a room behind it the hole goes through. It never gets deeper than
	MAX_BEND, or half of a wall that has nothing behind it: many shots don't dig a tunnel.
====================
*/
bool idWallDamage::HitMetal( const target_t &target, float bend, float bendRadius, float radius ) {
	const idVec3 &point = target.point;
	const idVec3 &normal = target.normal;
	const idMaterial *hit = target.material;
	idEntity *entity = target.entity;
	const bool floor = target.floor;
	const bool blast = bendRadius > 15.0f;
	wallHole_t hole;

	if ( holes.Num() >= MAX_WALL_HOLES ) {
		return false;
	}
	hole.origin = point;
	hole.dir = -normal;
	hole.seed = gameLocal.random.RandomInt( 0x7fff );
	hole.lining = LiningOf( hit, true );
	hole.atOnce = false;
	hole.torn = true;
	hole.radius = hole.backRadius = 0.0f;
	hole.bendFront = 0.0f;
	hole.bendTurn = gameLocal.random.RandomInt( 4 );
	hole.bendShape = dents[( blast ? NUM_DENTS / 2 : 0 ) + gameLocal.random.RandomInt( NUM_DENTS / 2 )];

	// as far as the wall is flat to each side, most walls are lower than they are wide
	idVec3 axes[2];
	hole.dir.NormalVectors( axes[0], axes[1] );
	hole.bendMiddle = point;
	float smaller = 1.0f;
	for ( int a = 0; a < 2; a++ ) {
		float room[2];
		for ( int side = 0; side < 2; side++ ) {
			const idVec3 along = side ? axes[a] : -axes[a];
			float &r = room[side];
			for ( r = 1.0f; r < bendRadius; r += 1.0f ) {
				const idVec3 p = point + along * ( r + 1.0f );
				if ( InWall( p + normal, entity ) || !InWall( p - normal, entity ) ) {
					break;
				}
			}
		}
		// not too far off its middle, that is where it is deepest
		const float less = Min( room[0], room[1] ) * 1.6f;
		room[0] = Min( room[0], less );
		room[1] = Min( room[1], less );
		hole.bendSize[a] = 0.5f * ( room[0] + room[1] );
		hole.bendMiddle += axes[a] * ( 0.5f * ( room[1] - room[0] ) );
		smaller = Min( smaller, hole.bendSize[a] / bendRadius );
	}
	while ( !Flat( hole, 1.0f, true, entity ) || !Flat( hole, -1.0f, false, entity ) ) {
		hole.bendMiddle = ( hole.bendMiddle + point ) * 0.5f;
		hole.bendSize[0] *= 0.8f;
		hole.bendSize[1] *= 0.8f;
		smaller *= 0.8f;
		if ( Min( hole.bendSize[0], hole.bendSize[1] ) < MIN_BEND_SIZE ) {
			return false;
		}
	}
	if ( Min( hole.bendSize[0], hole.bendSize[1] ) < MIN_BEND_SIZE ) {
		return false;
	}
	const float across = Min( hole.bendSize[0], hole.bendSize[1] );
	bend *= idMath::Sqrt( smaller );

	const idRenderModel *model = ModelOf( entity );
	int crowd = 0;
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		if ( h.model != model ) {
			continue;
		}
		const float distance = ( h.origin - point ).LengthSqr();
		if ( distance < Square( h.radius ) ) {
			return true;		// nothing is left there to bend
		}
		if ( distance < Square( 0.5f * ( Max( h.radius, h.bendSize[0] ) + across ) ) && ++crowd == MAX_CROWD ) {
			return false;
		}
	}

	bool room;
	const float thickness = Thickness( point, hole.dir, room, entity );
	hole.depth = thickness;
	hole.bendFall = 0.0f;
	float most = MAX_BEND;
	if ( !room || floor || !Flat( hole, thickness - 1.0f, true, entity ) || !Flat( hole, thickness + 1.0f, false, entity ) ) {
		// only the near side moves, the metal behind it is pressed together
		room = false;
		hole.bendFall = Min( thickness - 0.5f, 3.0f * MAX_BEND );
		most = Min( most, hole.bendFall * 0.5f );
	}
	if ( floor ) {
		most = Min( most, 2.0f );	// shoes would float
	}
	float before = BendAt( target, point );
	for ( int i = 0; i < 4; i++ ) {
		before = Max( before, BendAt( target, point + axes[i >> 1] * ( ( i & 1 ? 0.4f : -0.4f ) * hole.bendSize[i >> 1] ) ) );
	}
	hole.bend = Min( bend, most - before );
	if ( hole.bend < MIN_BEND ) {
		hole.bend = 0.0f;
	}

	if ( radius > 0.0f && !floor ) {
		radius = Min( radius, across * 0.6f );
		// behind a door nothing would be drawn, so nobody can look through one
		if ( radius >= MIN_RADIUS * 0.7f && room && !entity && numJoined < MAX_JOINED ) {
			hole.radius = radius;
			hole.backRadius = radius * 1.15f;
		} else if ( radius >= MIN_RADIUS * 0.7f && thickness > 3.0f ) {
			// only the sheet tears, and there is something solid behind it
			hole.radius = radius;
			hole.depth = Min( thickness - 1.0f, Min( radius * 1.2f, 6.0f ) );
			hole.lining = LiningOf( hit, true, true );
		}
	}
	if ( hole.bend <= 0.0f && hole.radius <= 0.0f ) {
		return false;
	}
	Add( hole, entity );
	return true;
}

/*
====================
idWallDamage::HitSoft

	For what isn't flat, or has edges close by. Nothing is known about its inside, so the dent fades out to all sides and in depth,
	and whatever lies in there moves along.
====================
*/
bool idWallDamage::HitSoft( const target_t &target, float bend, float bendRadius, bool chip ) {
	const idRenderModel *model = ModelOf( target.entity );
	const bool blast = bendRadius > 15.0f;
	wallHole_t hole;

	if ( holes.Num() >= MAX_WALL_HOLES ) {
		return false;
	}
	memset( &hole, 0, sizeof( hole ) );
	hole.origin = hole.bendMiddle = target.point;
	hole.dir = -target.normal;
	hole.bendTurn = gameLocal.random.RandomInt( 4 );
	float most = MAX_BEND;
	if ( chip ) {
		bend *= CHIP_DEPTH;
		bendRadius *= CHIP_SIZE;
		most *= CHIP_DEPTH;
		hole.bendShape = dents[NUM_DENTS + gameLocal.random.RandomInt( NUM_CHIPS )];
	} else {
		hole.bendShape = dents[( blast ? NUM_DENTS / 2 : 0 ) + gameLocal.random.RandomInt( NUM_DENTS / 2 )];
	}
	if ( target.floor ) {
		most = Min( most, 2.0f );	// shoes would float
	}
	if ( target.entity ) {
		// a tin can must not be turned inside out, but a door may bend by more than it is thick
		idVec3 size = model->Bounds()[1] - model->Bounds()[0];
		const float middle = Max( Min( size.x, size.y ), Min( Max( size.x, size.y ), size.z ) );
		most = Min( most, 0.3f * middle );
	}
	int crowd = 0;
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		if ( h.model == model && ( h.origin - target.point ).LengthSqr() < Square( 0.5f * ( Max( h.radius, h.bendSize[0] ) + bendRadius ) )
			&& ++crowd == MAX_CROWD ) {
			return false;
		}
	}
	hole.bend = Min( bend, most - BendAt( target, target.point ) );
	if ( hole.bend < MIN_BEND ) {
		return false;
	}
	hole.bendSize[0] = hole.bendSize[1] = Max( bendRadius, MIN_BEND_SIZE );
	hole.bendFall = hole.depth = 3.0f * hole.bend + 4.0f;
	hole.bendFront = SOFT_FRONT;
	Add( hole, target.entity );
	return true;
}

/*
====================
idWallDamage::Hit
====================
*/
void idWallDamage::Hit( const trace_t &collision, float bend, float bendRadius, float radius ) {
	static const char *liquid[] = { "lava", "water", "slime", "skies" };
	target_t target;

	target.point = collision.c.point;
	target.normal = collision.c.normal;
	target.material = collision.c.material;
	target.entity = NULL;
	target.floor = target.normal * -gameLocal.GetGravity() > 0.7f * gameLocal.GetGravity().Length();
	if ( collision.c.entityNum != ENTITYNUM_WORLD ) {
		target.entity = gameLocal.entities[collision.c.entityNum];
		if ( !CanDent( target.entity ) ) {
			return;
		}
		// what stops a shot is often a simple box around the thing
		const renderEntity_t *render = target.entity->GetRenderEntity();
		modelTrace_t seen;
		if ( target.entity->GetModelDefHandle() != -1
			&& gameRenderWorld->ModelTrace( seen, target.entity->GetModelDefHandle(), target.point + target.normal * 4.0f, target.point - target.normal * 16.0f, 0.0f ) ) {
			target.point = seen.point;
			target.normal = seen.normal;
			target.material = seen.material;
		}
		const idMat3 toModel = render->axis.Transpose();
		target.point = ( target.point - render->origin ) * toModel;
		target.normal = target.normal * toModel;
	}
	const idMaterial *hit = target.material;
	if ( hit == NULL || hit->Coverage() == MC_TRANSLUCENT || hit->HasGui() || ( hit->GetSurfaceFlags() & SURF_NOIMPACT )
		|| hit->GetSurfaceType() == SURFTYPE_GLASS || hit->GetSurfaceType() == SURFTYPE_LIQUID
		|| NameHas( hit, liquid, sizeof( liquid ) / sizeof( liquid[0] ) ) ) {
		return;
	}
	MakeDents();
	const bool metal = IsMetal( hit );
	if ( metal || IsPliable( hit ) ) {
		if ( bend > 0.0f && !HitMetal( target, bend, bendRadius, metal && WallGore() >= GORE_16X ? radius : 0.0f ) ) {
			HitSoft( target, bend, bendRadius, false );
		}
	} else if ( target.entity || radius <= 0.0f || !Make( target.point, target.normal, radius, hit ) ) {
		HitSoft( target, bend, bendRadius, true );
	}
}

/*
====================
idWallDamage::BulletHit
====================
*/
void idWallDamage::BulletHit( const idProjectile *projectile, const char *damageDefName, const trace_t &collision ) {
	const float radius = BulletRadius( projectile, damageDefName );
	const float bend = BulletBend( projectile, damageDefName );
	if ( radius > 0.0f || bend > 0.0f ) {
		Hit( collision, bend, 4.0f + 1.8f * bend, radius );
	}
}

/*
====================
idWallDamage::Explosion

	The closest thing gets it.
====================
*/
void idWallDamage::Explosion( const idVec3 &origin, const idDict &damageDef ) {
	const float radius = BlastRadius( damageDef );
	const float force = BlastForce( damageDef );
	trace_t best, tr;

	if ( force <= 0.0f ) {
		return;
	}
	best.fraction = 1.0f;
	const float reach = force * 2.0f;
	for ( int i = 0; i < 6; i++ ) {
		idVec3 dir = vec3_origin;
		dir[i >> 1] = i & 1 ? reach : -reach;
		gameLocal.clip.TracePoint( tr, origin, origin + dir, MASK_SOLID, NULL );
		if ( tr.fraction >= 1.0f ) {
			continue;
		}
		// straight at the surface, which may be slanted
		gameLocal.clip.TracePoint( tr, origin, origin - tr.c.normal * reach, MASK_SOLID, NULL );
		if ( tr.fraction < best.fraction && ( tr.c.entityNum == ENTITYNUM_WORLD || CanDent( gameLocal.entities[tr.c.entityNum] ) ) ) {
			best = tr;
		}
	}
	if ( best.fraction < 1.0f ) {
		const float closer = 1.0f - 0.5f * best.fraction;
		const float bend = force * closer * GoreLevel().dent;
		Hit( best, bend * 0.75f, bend * 2.0f, radius * closer );
	}
}

/*
====================
idWallDamage::MarkSize
====================
*/
float idWallDamage::MarkSize( const trace_t &collision ) const {
	const idEntity *entity = collision.c.entityNum == ENTITYNUM_WORLD ? NULL : gameLocal.entities[collision.c.entityNum];
	const idRenderModel *model = ModelOf( entity );
	idVec3 point = collision.c.point;
	float size = 1.0f;

	if ( entity ) {
		if ( model == NULL ) {
			return size;
		}
		const renderEntity_t *render = const_cast<idEntity *>( entity )->GetRenderEntity();
		point = ( point - render->origin ) * render->axis.Transpose();
	}
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		if ( h.model != model ) {
			continue;
		}
		const idVec3 v = point - h.origin;
		const float z = v * h.dir;
		if ( idMath::Fabs( z ) < 4.0f && ( v - h.dir * z ).LengthSqr() < Square( Max( h.radius, 1.0f ) ) ) {
			if ( h.radius > 0.0f ) {
				return 0.0f;
			}
			size = 0.35f;
		}
	}
	return size;
}

/*
====================
idWallDamage::Through

	Does a line that meets a wall at this point go through a hole?
====================
*/
bool idWallDamage::Through( const idVec3 &point, const idVec3 &dir, float size, idVec3 &exit ) const {
	for ( int i = 0; i < holes.Num(); i++ ) {
		const wallHole_t &h = holes[i].shape;
		const float along = dir * h.dir;
		const float z = ( point - h.origin ) * h.dir;
		if ( h.backRadius <= 0.0f || h.model || idMath::Fabs( along ) < 0.1f || z < -4.0f || z > h.depth + 4.0f ) {
			continue;
		}
		// where it enters, where the hole is narrowest and where it leaves
		const float at[3] = { 0.0f, WALL_THROAT_DEPTH * h.depth, h.depth };
		const float open[3] = { h.radius, h.radius * WALL_THROAT, h.backRadius };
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
====================
idWallDamage::PassProjectile
====================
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
====================
idWallDamage::FinishPass

	The physics can't move a body while they evaluate it, so this waits until they are done.
====================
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
====================
idWallDamage::Translation
====================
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
