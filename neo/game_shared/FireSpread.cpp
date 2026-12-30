/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"
#include "sound/sound.h"

#include "Entity.h"
#include "Actor.h"
#include "Misc.h"
#include "Moveable.h"
#include "Projectile.h"
#include "WorldSpawn.h"
#include "Player.h"
#include "Game_local.h"

#include "PropBreak.h"
#include "FireSpread.h"

static idCVar g_fireSpread( "g_fireSpread", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"oil, cloth, paper and wood catch fire from each other, barrels leak oil when they are shot" );
static idCVar g_fireSpreadMax( "g_fireSpreadMax", "10", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"how many things burn at the same time; the live smoke and fire of each costs frame time", 1, 32 );
static idCVar g_fireSpreadLights( "g_fireSpreadLights", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"how many of them, the nearest ones, light up what is around them", 0, 16 );
static idCVar g_fireSpreadDebug( "g_fireSpreadDebug", "0", CVAR_GAME | CVAR_BOOL, "print what catches fire and what ends" );

idFireSpread fireSpread;

static const char *const	FLAMES_SMALL = "_propFireSmall.prt";
static const char *const	FLAMES_LARGE = "_propFireLarge.prt";
static const char *const	FIRE_LIGHT = "lights/roundfire2";		// flickers by itself
static const char *const	FIRE_SOUND = "caverns2_burn";
static const char *const	FIRE_DAMAGE = "damage_vulgar_fireball_splash";	// 5, no knockback
static const char *const	SCORCH = "textures/decals/ballburn01";
static const char *const	OIL_MATERIAL = "_oilPool";
static const char *const	OIL_PICTURE = "textures/d3remaster/gore/wet_floor1";	// the outline and ripples of a puddle, from the gore pack

const int	HEAT_MSEC = 200;			// a fire looks around that often
const int	HURT_MSEC = 500;
const int	COOL_MSEC = 3000;			// what was warmed longer ago is cold again
const float	FIRE_REACH = 30.0f;			// sideways; upwards it's twice as far
const float	FLAME_SPACE = 26.0f;		// between two flames on something long
const int	FADE_MSEC = 1500;
const int	MAX_BURNT = 512;			// the oldest ones forget that they are black, long out of sight
const int	MAX_POOLS = 64;
const float	MAX_POOL_RADIUS = 26.0f;
const float	BARREL_OIL = 2600.0f;		// what one hole lets out
const float	OIL_SPEED = 420.0f;			// square units per second
const float	MOVED = 16.0f;
const float	COLLAPSE_FORCE = 25.0f;		// units per second, what is burnt through falls and isn't thrown

typedef struct {
	float	seconds;	// in the middle of a fire until it burns too, 0 = doesn't burn
	int		msec;		// it burns for
} fuel_t;

/*
====================
Fuel
====================
*/
static fuel_t Fuel( propMaterial_t material ) {
	static const fuel_t none = { 0.0f, 0 };
	static const fuel_t cardboard = { 2.0f, 10000 };
	static const fuel_t cloth = { 2.5f, 16000 };
	static const fuel_t wood = { 4.5f, 24000 };
	static const fuel_t barrel = { 4.0f, 18000 };	// the steel keeps the heat out for a while

	switch ( material ) {
		case PROP_CARDBOARD:	return cardboard;
		case PROP_CLOTH:		return cloth;
		case PROP_WOOD:			return wood;
		case PROP_FUEL:			return barrel;
		default:				return none;
	}
}

const float	POOL_SECONDS = 0.4f;
const int	POOL_MSEC = 12000;

/*
====================
IsHot

	Explosions of gunpowder and fuel, and what is thrown as a ball of fire. Not blows on the ground and bursting spiders.
====================
*/
static bool IsHot( const char *damageDefName ) {
	static const char *const cold[] = { "trite", "tick", "guardian_smash", "poundground", "lightbreak" };
	static const char *const hot[] = { "explo", "fire", "rocket", "grenade", "barrel", "bfg", "plasma", "mancubus", "lava" };
	for ( int i = 0; i < (int)( sizeof( cold ) / sizeof( cold[0] ) ); i++ ) {
		if ( idStr::FindText( damageDefName, cold[i], false ) >= 0 ) {
			return false;
		}
	}
	for ( int i = 0; i < (int)( sizeof( hot ) / sizeof( hot[0] ) ); i++ ) {
		if ( idStr::FindText( damageDefName, hot[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
OilMaterial

	Made here, so that it works without a pack of its own. NULL = the gore pack isn't there, then no oil is seen or made.
====================
*/
static const idMaterial *OilMaterial( void ) {
	const idMaterial *material = declManager->FindMaterial( OIL_MATERIAL, false );
	if ( material == NULL ) {
		if ( declManager->FindMaterial( "d3remaster/gore/wet/splat_floor1", false ) == NULL ) {
			return NULL;
		}
		idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, OIL_MATERIAL, "materials/_oil.mtr" );
		decl->SetText( va( "%s\n{\n\tnonsolid\n\tnoimpact\n\tDECAL_MACRO\n\tnoShadows\n\tdecalInfo 600 10 ( 1 1 1 1 ) ( 0 0 0 0 )\n\tpbrParms 0.08 0\n"
			"\t{\n\t\tblend diffusemap\n\t\tmap %s_d.tga clamp\n\t\trgb 0.02\n\t}\n\t{\n\t\tblend bumpmap\n\t\tmap %s_n.tga clamp\n\t}\n"
			"\t{\n\t\tblend specularmap\n\t\tmap textures/d3remaster/gore/wet_s.tga\n\t}\n}", OIL_MATERIAL, OIL_PICTURE, OIL_PICTURE ) );
		decl->Invalidate();
		material = declManager->FindMaterial( OIL_MATERIAL );
	}
	return material;
}

/*
====================
MakeFlames

	id's fires either burn on a point or fill a room, and give white smoke. These cover the top of a prop, with the black smoke
	of oil and cloth. The pictures are id's. The live gas takes both over by the names of their materials.
====================
*/
static void MakeFlames( const char *model, float scale ) {
	idStr name = model;
	name.StripFileExtension();
	if ( declManager->FindType( DECL_PARTICLE, name, false ) != NULL ) {
		return;
	}
	idStr text = va( "particle %s\n{\n", name.c_str() );
	text += va( "\t{\n\t\tcount 14\n\t\tmaterial textures/particles/pfirebig2_sort10\n\t\ttime 0.8\n\t\tcycles 0\n\t\tbunching 1\n"
		"\t\tdistribution cylinder %f %f %f 0\n\t\tdirection cone 20\n\t\torientation view\n\t\tspeed %f\n\t\tsize %f to %f\n\t\taspect 1\n"
		"\t\trotation 17 to 46\n\t\tfadeIn 0.15\n\t\tfadeOut 0.35\n\t\tcolor 0.8 0.8 0.8 1\n\t\tfadeColor 0 0 0 0\n\t\toffset 0 0 0\n\t\tgravity world %f\n\t}\n",
		9.0f * scale, 9.0f * scale, 3.0f * scale, 14.0f * scale, 14.0f * scale, 5.0f * scale, -50.0f * scale );
	text += va( "\t{\n\t\tcount 8\n\t\tmaterial textures/particles/blacksmokepuff_sort10\n\t\ttime 2.2\n\t\tcycles 0\n\t\tbunching 1\n"
		"\t\tdistribution cylinder %f %f %f 0\n\t\tdirection cone 15\n\t\torientation view\n\t\tspeed %f\n\t\tsize %f to %f\n\t\taspect 1\n"
		"\t\trotation 0 to 40\n\t\tfadeIn 0.3\n\t\tfadeOut 0.5\n\t\tcolor 0.45 0.45 0.45 1\n\t\tfadeColor 0 0 0 0\n\t\toffset 0 0 %f\n\t\tgravity world -8\n\t}\n}\n",
		6.0f * scale, 6.0f * scale, 2.0f * scale, 28.0f * scale, 9.0f * scale, 22.0f * scale, 20.0f * scale );
	idDecl *decl = declManager->CreateNewDecl( DECL_PARTICLE, name, "particles/_propfire.prt" );
	decl->SetText( text );
	decl->Invalidate();
}

/*
====================
Gap

	between two boxes, 0 if they touch. Up counts half, since heat rises, and down double.
====================
*/
static float Gap( const idBounds &fire, const idBounds &other ) {
	idVec3 gap;
	for ( int i = 0; i < 3; i++ ) {
		gap[i] = Max( 0.0f, Max( other[0][i] - fire[1][i], fire[0][i] - other[1][i] ) );
	}
	gap.z *= other[0].z > fire[1].z ? 0.5f : 2.0f;
	return gap.Length();
}

/*
====================
PropBounds

	Many static props collide by brushes around them and have no body of their own.
====================
*/
static idBounds PropBounds( idEntity *ent ) {
	const idBounds &body = ent->GetPhysics()->GetAbsBounds();
	const renderEntity_t *render = ent->GetRenderEntity();
	if ( body[1].x - body[0].x > 1.0f || render->hModel == NULL ) {
		return body;
	}
	idBounds picture;
	picture.FromTransformedBounds( render->bounds, render->origin, render->axis );
	return picture;
}

/*
====================
idFireSpread::idFireSpread
====================
*/
idFireSpread::idFireSpread( void ) {
	lastPool = 0;
	nextSearch = 0;
	random.SetSeed( 0xf17e );
}

/*
====================
idFireSpread::Enabled

	The clients of a multiplayer or co-op game would be burnt by flames they can't see.
====================
*/
bool idFireSpread::Enabled( void ) {
	return g_fireSpread.GetBool() && !gameLocal.isMultiplayer && !gameLocal.isCoop;
}

/*
====================
idFireSpread::Precache
====================
*/
void idFireSpread::Precache( void ) {
	if ( !Enabled() ) {
		return;
	}
	MakeFlames( FLAMES_SMALL, 1.0f );
	MakeFlames( FLAMES_LARGE, 1.7f );
	renderModelManager->CheckModel( FLAMES_SMALL );
	renderModelManager->CheckModel( FLAMES_LARGE );
	declManager->FindMaterial( FIRE_LIGHT );
	declManager->FindMaterial( SCORCH );
	declManager->FindSound( FIRE_SOUND, false );
	gameLocal.FindEntityDef( FIRE_DAMAGE, false );
	OilMaterial();
}

/*
====================
idFireSpread::FreePicture
====================
*/
void idFireSpread::FreePicture( fire_t &fire ) {
	for ( int i = 0; i < fire.numFlames; i++ ) {
		if ( fire.flames[i] != -1 && gameRenderWorld ) {
			gameRenderWorld->FreeEntityDef( fire.flames[i] );
		}
	}
	if ( fire.lightDef != -1 && gameRenderWorld ) {
		gameRenderWorld->FreeLightDef( fire.lightDef );
	}
	if ( fire.emitter ) {
		fire.emitter->Free( true );
	}
	fire.numFlames = 0;
	fire.lightDef = -1;
	fire.emitter = NULL;
}

/*
====================
idFireSpread::Clear
====================
*/
void idFireSpread::Clear( void ) {
	for ( int i = 0; i < fires.Num(); i++ ) {
		FreePicture( fires[i] );
	}
	fires.Clear();
	warm.Clear();
	burnt.Clear();
	pools.Clear();
	leaks.Clear();
	nextSearch = 0;
}

/*
====================
idFireSpread::CanBurn

	Only props. Items are left alone, or the player loses what they need.
====================
*/
bool idFireSpread::CanBurn( const idEntity *ent, propMaterial_t &material ) {
	if ( ent == NULL || ent->IsHidden() || !( ent->IsType( idMoveable::Type ) || ent->IsType( idStaticEntity::Type ) ) ) {
		return false;
	}
	material = PropMaterial( ent );
	return Fuel( material ).msec > 0;
}

/*
====================
idFireSpread::IsBurnt
====================
*/
bool idFireSpread::IsBurnt( const idEntity *ent ) const {
	for ( int i = 0; i < burnt.Num(); i++ ) {
		if ( burnt[i].ent.GetEntity() == ent ) {
			return true;
		}
	}
	return false;
}

/*
====================
idFireSpread::IsBurning
====================
*/
bool idFireSpread::IsBurning( const idEntity *ent ) const {
	for ( int i = 0; ent && i < fires.Num(); i++ ) {
		if ( fires[i].pool == 0 && fires[i].ent.GetEntity() == ent ) {
			return true;
		}
	}
	return false;
}

/*
====================
idFireSpread::FindPool
====================
*/
idFireSpread::pool_t *idFireSpread::FindPool( int id ) {
	for ( int i = 0; i < pools.Num(); i++ ) {
		if ( pools[i].id == id ) {
			return &pools[i];
		}
	}
	return NULL;
}

/*
====================
idFireSpread::Start
====================
*/
bool idFireSpread::Start( idEntity *ent, int pool, propMaterial_t material, int msec, idEntity *attacker ) {
	if ( fires.Num() >= g_fireSpreadMax.GetInteger() ) {
		return false;
	}
	fire_t &fire = fires.Alloc();
	fire.ent = ent;
	fire.pool = pool;
	fire.attacker = attacker;
	fire.material = material;
	fire.startTime = gameLocal.time;
	fire.endTime = gameLocal.time + (int)( msec * ( 0.85f + 0.3f * random.RandomFloat() ) );
	fire.nextHeat = gameLocal.time + random.RandomInt( HEAT_MSEC );		// so that they don't all look around in the same tic
	fire.nextHurt = gameLocal.time + HURT_MSEC;
	fire.numFlames = 0;
	fire.lightDef = -1;
	fire.emitter = NULL;
	if ( ent ) {
		Char( ent, 0.0f );
	}
	if ( g_fireSpreadDebug.GetBool() ) {
		gameLocal.Printf( "fire: %d %s %s starts, %d burn\n", gameLocal.time, PropMaterialName( material ), ent ? ent->GetName() : "pool", fires.Num() );
	}
	return true;
}

/*
====================
idFireSpread::Ignite
====================
*/
bool idFireSpread::Ignite( idEntity *ent, idEntity *attacker ) {
	propMaterial_t material;
	if ( !Enabled() || !CanBurn( ent, material ) || IsBurnt( ent ) ) {
		return false;
	}
	if ( ent->IsType( idExplodingBarrel::Type ) ) {
		// has its own way to go
		ent->CancelEvents( &EV_Explode );
		ent->PostEventMS( &EV_Explode, 200 + random.RandomInt( 400 ) );
		return true;
	}
	return Start( ent, 0, material, Fuel( material ).msec, attacker );
}

/*
====================
idFireSpread::PassOn

	Only a few pieces of one thing should go on burning, or they use up all the fires there may be.
====================
*/
void idFireSpread::PassOn( idEntity *from, idEntity *to, bool burn ) {
	if ( from == NULL || to == NULL || !Enabled() || IsBurnt( to ) ) {
		return;
	}
	for ( int i = 0; i < burnt.Num(); i++ ) {
		if ( burnt[i].ent.GetEntity() == from ) {
			Char( to, burnt[i].charred );
			break;
		}
	}
	for ( int i = 0; burn && i < fires.Num(); i++ ) {
		if ( fires[i].pool == 0 && fires[i].ent.GetEntity() == from ) {
			const int left = fires[i].endTime - gameLocal.time;
			if ( left > FADE_MSEC ) {
				const propMaterial_t material = fires[i].material;
				idEntity *attacker = fires[i].attacker.GetEntity();
				Start( to, 0, material, (int)( left * 0.6f ), attacker );
			}
			return;
		}
	}
}

/*
====================
idFireSpread::Char
====================
*/
void idFireSpread::Char( idEntity *ent, float charred ) {
	int i;
	for ( i = 0; i < burnt.Num() && burnt[i].ent.GetEntity() != ent; i++ ) {
	}
	if ( i == burnt.Num() ) {
		if ( burnt.Num() >= MAX_BURNT ) {
			burnt.RemoveIndex( 0 );
			i--;
		}
		burnt_t &b = burnt.Alloc();
		b.ent = ent;
		b.charred = 0.0f;
	}
	burnt[i].charred = Max( burnt[i].charred, charred );	// a piece of something black is black from the start
	burnt[i].modelDef = -1;
}

/*
====================
idFireSpread::End

	What is burnt through falls apart, if it is something that breaks and may. The rest stays there, black.
====================
*/
void idFireSpread::End( int index ) {
	fire_t &fire = fires[index];
	idEntity *ent = fire.ent.GetEntity();
	if ( g_fireSpreadDebug.GetBool() ) {
		gameLocal.Printf( "fire: %d %s %s ends\n", gameLocal.time, PropMaterialName( fire.material ), ent ? ent->GetName() : "pool" );
	}
	if ( fire.pool ) {
		for ( int i = 0; i < pools.Num(); i++ ) {
			if ( pools[i].id == fire.pool ) {
				pools.RemoveIndex( i );
				break;
			}
		}
	} else if ( ent ) {
		Char( ent, 1.0f );
	}
	FreePicture( fire );
	fires.RemoveIndex( index );
	// only now, so that the pieces don't take over a fire that is out
	if ( ent && !ent->IsHidden() ) {
		PropBreak_Break( ent, PropBounds( ent ).GetCenter(), idVec3( 0.0f, 0.0f, -1.0f ), COLLAPSE_FORCE );
	}
}

/*
====================
idFireSpread::Place
====================
*/
bool idFireSpread::Place( const fire_t &fire, idBounds &bounds ) {
	if ( fire.pool ) {
		const pool_t *pool = FindPool( fire.pool );
		if ( pool == NULL ) {
			return false;
		}
		bounds = idBounds( pool->origin ).Expand( pool->radius * 0.7f );
		bounds[0].z = pool->origin.z;
		bounds[1].z = pool->origin.z + 6.0f;
		return true;
	}
	idEntity *ent = fire.ent.GetEntity();
	if ( ent == NULL || ent->IsHidden() ) {
		return false;
	}
	bounds = PropBounds( ent );
	return true;
}

/*
====================
idFireSpread::Show
====================
*/
void idFireSpread::Show( fire_t &fire, const idBounds &bounds, bool light, bool sound ) {
	const idVec3 size = bounds[1] - bounds[0];
	const idVec3 center = bounds.GetCenter();
	const int along = size.y > size.x ? 1 : 0;
	const float length = size[along];
	const bool large = Min( size.x, size.y ) > 14.0f;
	const float fade = idMath::ClampFloat( 0.0f, 1.0f, Min( gameLocal.time - fire.startTime, fire.endTime - gameLocal.time ) / (float)FADE_MSEC );

	if ( fire.numFlames == 0 ) {
		fire.numFlames = idMath::ClampInt( 1, (int)MAX_FLAMES, (int)( length / FLAME_SPACE ) );
		for ( int i = 0; i < fire.numFlames; i++ ) {
			fire.flames[i] = -1;
		}
	}
	idRenderModel *model = renderModelManager->CheckModel( large ? FLAMES_LARGE : FLAMES_SMALL );
	for ( int i = 0; model && i < fire.numFlames; i++ ) {
		renderEntity_t flame;
		memset( &flame, 0, sizeof( flame ) );
		flame.origin = center;
		flame.origin[along] = bounds[0][along] + length * ( i + 0.5f ) / fire.numFlames;
		flame.origin.z = bounds[0].z + size.z * 0.8f;
		flame.axis = mat3_identity;
		flame.hModel = model;
		flame.noShadow = true;
		flame.bounds = model->Bounds( &flame );
		flame.shaderParms[SHADERPARM_RED] = flame.shaderParms[SHADERPARM_GREEN] = flame.shaderParms[SHADERPARM_BLUE] = flame.shaderParms[SHADERPARM_ALPHA] = 1.0f;
		flame.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( fire.startTime ) + i * 0.37f;
		flame.shaderParms[SHADERPARM_DIVERSITY] = ( ( fire.startTime + i * 331 ) % 1000 ) * 0.001f;
		flame.shaderParms[SHADERPARM_PARTICLE_STOPTIME] = MS2SEC( fire.endTime - FADE_MSEC );		// the last ones die down by themselves
		if ( fire.flames[i] == -1 ) {
			fire.flames[i] = gameRenderWorld->AddEntityDef( &flame );
		} else {
			gameRenderWorld->UpdateEntityDef( fire.flames[i], &flame );
		}
	}

	if ( light ) {
		renderLight_t glow;
		memset( &glow, 0, sizeof( glow ) );
		glow.axis = mat3_identity;
		glow.origin = center;
		glow.origin.z = bounds[1].z + 16.0f;	// outside of what burns, or it would be in its own shadow
		glow.pointLight = true;
		glow.lightRadius[0] = glow.lightRadius[1] = glow.lightRadius[2] = 110.0f + 2.0f * Min( length, 50.0f );
		glow.shader = declManager->FindMaterial( FIRE_LIGHT );
		glow.shaderParms[SHADERPARM_RED] = fade;
		glow.shaderParms[SHADERPARM_GREEN] = 0.5f * fade;
		glow.shaderParms[SHADERPARM_BLUE] = 0.14f * fade;
		glow.shaderParms[SHADERPARM_ALPHA] = 1.0f;
		glow.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( fire.startTime );
		if ( fire.lightDef == -1 ) {
			fire.lightDef = gameRenderWorld->AddLightDef( &glow );
		} else {
			gameRenderWorld->UpdateLightDef( fire.lightDef, &glow );
		}
	} else if ( fire.lightDef != -1 ) {
		gameRenderWorld->FreeLightDef( fire.lightDef );
		fire.lightDef = -1;
	}

	const idSoundShader *crackle = sound ? declManager->FindSound( FIRE_SOUND, false ) : NULL;
	if ( crackle && gameSoundWorld ) {
		soundShaderParms_t parms;		// 0 = as the shader says
		memset( &parms, 0, sizeof( parms ) );
		parms.volume = crackle->GetParms()->volume - 0.01f - 20.0f * ( 1.0f - fade );	// decibels
		const bool starts = fire.emitter == NULL;
		if ( starts ) {
			fire.emitter = gameSoundWorld->AllocSoundEmitter();
		}
		if ( fire.emitter ) {
			fire.emitter->UpdateEmitter( center, 0, &parms );
			if ( starts ) {
				fire.emitter->StartSound( crackle, SCHANNEL_ANY, random.RandomFloat() );
			}
		}
	} else if ( fire.emitter ) {
		fire.emitter->Free( true );
		fire.emitter = NULL;
	}
}

/*
====================
idFireSpread::Heat
====================
*/
void idFireSpread::Heat( idEntity *ent, float heat, idEntity *attacker ) {
	int i;
	for ( i = 0; i < warm.Num() && warm[i].ent.GetEntity() != ent; i++ ) {
	}
	if ( i == warm.Num() ) {
		warm_t &w = warm.Alloc();
		w.ent = ent;
		w.heat = 0.0f;
	}
	warm[i].heat += heat;
	warm[i].time = gameLocal.time;
	if ( warm[i].heat >= 1.0f && Ignite( ent, attacker ) ) {
		warm.RemoveIndex( i );
	}
}

/*
====================
idFireSpread::HeatPool
====================
*/
void idFireSpread::HeatPool( pool_t &pool, float heat, idEntity *attacker ) {
	pool.heat += heat;
	if ( pool.heat >= 1.0f && !pool.burnt && Start( NULL, pool.id, PROP_FUEL, POOL_MSEC + (int)( pool.radius * 200.0f ), attacker ) ) {
		pool.burnt = true;
		gameLocal.ProjectDecal( pool.origin, -pool.normal, 16.0f, true, pool.radius * 3.0f, SCORCH );
	}
}

/*
====================
idFireSpread::HeatAround

	What a fire does in that many seconds. onlyMoved leaves out what stands where the level put it: id's own fires have burnt
	next to it all the time, and would have eaten it before the player comes.
====================
*/
void idFireSpread::HeatAround( const idBounds &bounds, float seconds, const idEntity *from, int fromPool, idEntity *attacker, bool onlyMoved ) {
	const idVec3 center = bounds.GetCenter();

	// not from the clip sectors, those don't know the props that have no body
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent == from || !( ent->IsType( idMoveable::Type ) || ent->IsType( idStaticEntity::Type ) ) ) {
			continue;
		}
		const idBounds other = PropBounds( ent );
		const float gap = Gap( bounds, other );
		propMaterial_t material;
		if ( gap >= FIRE_REACH || !CanBurn( ent, material ) || IsBurnt( ent ) ) {
			continue;
		}
		if ( onlyMoved && ( ent->GetPhysics()->GetOrigin() - ent->spawnArgs.GetVector( "origin" ) ).LengthSqr() < Square( MOVED ) ) {
			continue;
		}
		trace_t tr;
		gameLocal.clip.TracePoint( tr, center, other.GetCenter(), CONTENTS_SOLID, from );
		if ( tr.fraction < 1.0f && tr.c.entityNum != ent->entityNumber ) {
			// another prop in between burns or falls, a wall doesn't
			const idEntity *between = gameLocal.entities[tr.c.entityNum];
			if ( between == NULL || !between->IsType( idMoveable::Type ) ) {
				continue;
			}
		}
		Heat( ent, seconds * ( 1.0f - gap / FIRE_REACH ) / Fuel( material ).seconds, attacker );
	}

	for ( int i = 0; i < pools.Num(); i++ ) {
		pool_t &pool = pools[i];
		if ( pool.burnt || pool.id == fromPool ) {
			continue;
		}
		idBounds oil = idBounds( pool.origin ).Expand( pool.radius );
		oil[0].z = oil[1].z = pool.origin.z;
		// burning things drip, so what is below them doesn't have to be close
		idBounds fire = bounds;
		fire[0].z -= 24.0f;
		const float gap = Gap( fire, oil );
		if ( gap < 12.0f ) {
			HeatPool( pool, seconds * ( 1.0f - gap / 12.0f ) / POOL_SECONDS, attacker );
		}
	}
}

/*
====================
idFireSpread::Hurt
====================
*/
void idFireSpread::Hurt( fire_t &fire, const idBounds &bounds ) {
	idEntity *list[MAX_GENTITIES];
	idBounds inside = bounds;
	inside[1].z += 24.0f;
	const int num = gameLocal.clip.EntitiesTouchingBounds( inside, CONTENTS_BODY, list, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		// the dead stay as they are
		if ( list[i]->IsType( idActor::Type ) && list[i]->health > 0 && list[i]->fl.takedamage ) {
			idEntity *attacker = fire.attacker.GetEntity();
			list[i]->Damage( gameLocal.world, attacker ? attacker : static_cast<idEntity *>( gameLocal.world ), idVec3( 0.0f, 0.0f, 1.0f ), FIRE_DAMAGE, 1.0f, INVALID_JOINT );
		}
	}
}

/*
====================
idFireSpread::AddOil

	Like the pools of blood, but it gathers faster and stays an even disc.
====================
*/
int idFireSpread::AddOil( const idVec3 &above, float area ) {
	if ( OilMaterial() == NULL ) {
		return 0;
	}
	trace_t tr;
	if ( !gameLocal.clip.TracePoint( tr, above, above - idVec3( 0.0f, 0.0f, 128.0f ), CONTENTS_SOLID, NULL )
		|| tr.c.entityNum != ENTITYNUM_WORLD || tr.c.normal.z < 0.9f ) {
		return 0;	// a lift would leave it behind, and it runs off a slope
	}
	pool_t *into = NULL;
	for ( int i = 0; i < pools.Num(); i++ ) {
		pool_t &pool = pools[i];
		if ( idMath::Fabs( pool.origin.z - tr.endpos.z ) < 4.0f && ( pool.origin - tr.endpos ).LengthSqr() < Square( Max( pool.radius * 0.8f, 8.0f ) ) ) {
			if ( pool.burnt ) {
				return pool.id;		// burns as it falls
			}
			into = &pool;
			break;
		}
	}
	if ( into == NULL ) {
		if ( pools.Num() >= MAX_POOLS ) {
			return 0;
		}
		into = &pools.Alloc();
		into->id = 0x40000000 + ++lastPool;		// the blood counts from 1
		into->origin = tr.endpos;
		into->normal = tr.c.normal;
		into->radius = 2.0f;
		into->full = 0.0f;
		into->drawn = 0.0f;
		into->heat = 0.0f;
		into->burnt = false;
	}
	into->full = Min( idMath::Sqrt( Square( into->full ) + area / idMath::PI ), MAX_POOL_RADIUS );
	return into->id;
}

/*
====================
idFireSpread::ThinkOil
====================
*/
void idFireSpread::ThinkOil( void ) {
	const float seconds = MS2SEC( gameLocal.msec );

	for ( int i = leaks.Num() - 1; i >= 0; i-- ) {
		leak_t &leak = leaks[i];
		idEntity *barrel = leak.barrel.GetEntity();
		if ( barrel == NULL || barrel->IsHidden() || leak.oil <= 0.0f || IsBurnt( barrel ) ) {
			leaks.RemoveIndex( i );
			continue;
		}
		const float area = Min( leak.oil, OIL_SPEED * seconds );
		leak.oil -= area;
		AddOil( barrel->GetPhysics()->GetOrigin() + leak.hole * barrel->GetPhysics()->GetAxis(), area );
	}

	const idMaterial *material = pools.Num() ? OilMaterial() : NULL;
	for ( int i = 0; material && i < pools.Num(); i++ ) {
		pool_t &pool = pools[i];
		if ( pool.burnt ) {
			continue;	// see DrainPool()
		}
		if ( pool.radius < pool.full ) {
			pool.radius = Min( pool.full, pool.radius + 14.0f * seconds );
			// Not over a ledge or through a wall. Four sides are enough, it is small.
			idVec3 s, t;
			pool.normal.NormalVectors( s, t );
			const idVec3 from = pool.origin + pool.normal * 3.0f;
			for ( int k = 0; pool.radius > pool.drawn + 1.5f && k < 4; k++ ) {
				const idVec3 rim = from + ( k & 1 ? s : t ) * ( k & 2 ? pool.radius : -pool.radius );
				trace_t tr;
				if ( gameLocal.clip.TracePoint( tr, from, rim, CONTENTS_SOLID, NULL ) || !gameLocal.clip.TracePoint( tr, rim, rim - pool.normal * 6.0f, CONTENTS_SOLID, NULL ) ) {
					pool.full = pool.radius;
				}
			}
		}
		if ( pool.radius - pool.drawn >= 0.5f || ( pool.radius >= pool.full && pool.radius > pool.drawn ) ) {
			// the outline lies between 0.62 and 0.98 of the picture's half
			gameRenderWorld->ProjectPool( pool.origin, pool.normal, pool.radius / 0.8f, 3.0f, material, gameLocal.time, pool.id );
			pool.drawn = pool.radius;
		}
	}
}

/*
====================
idFireSpread::DrainPool

	The oil burns away from the rim inwards; nothing but the scorched floor is left of it.
====================
*/
void idFireSpread::DrainPool( pool_t &pool, float done ) {
	const float radius = Max( 1.0f, pool.radius * idMath::Sqrt( Max( 0.0f, 1.0f - done ) ) );
	const idMaterial *material = OilMaterial();
	if ( material && idMath::Fabs( radius - pool.drawn ) >= 0.5f ) {
		gameRenderWorld->ProjectPool( pool.origin, pool.normal, radius / 0.8f, 3.0f, material, gameLocal.time, pool.id );
		pool.drawn = radius;
	}
}

/*
====================
idFireSpread::Splash

	A barrel burst: some of its oil lands around it, burning.
====================
*/
void idFireSpread::Splash( const idVec3 &origin, idEntity *attacker ) {
	const int num = 3 + random.RandomInt( 3 );
	const float turn = random.RandomFloat() * idMath::TWO_PI;
	const idVec3 from = origin + idVec3( 0.0f, 0.0f, 20.0f );
	for ( int i = 0; i < num; i++ ) {
		const float angle = turn + idMath::TWO_PI * ( i + 0.6f * random.CRandomFloat() ) / num;
		const float distance = i == 0 ? 0.0f : 35.0f + 65.0f * random.RandomFloat();
		const idVec3 to = from + idVec3( idMath::Cos( angle ), idMath::Sin( angle ), 0.0f ) * distance;
		trace_t tr;
		gameLocal.clip.TracePoint( tr, from, to, CONTENTS_SOLID, NULL );
		const int id = AddOil( from + ( to - from ) * Max( 0.0f, tr.fraction - 0.1f ), 350.0f + 700.0f * random.RandomFloat() );
		pool_t *pool = FindPool( id );
		if ( pool ) {
			pool->radius = pool->full * 0.6f;
			HeatPool( *pool, 1.0f, attacker );
		}
	}
}

/*
====================
idFireSpread::Explosion
====================
*/
void idFireSpread::Explosion( const idVec3 &origin, const char *damageDefName, const idDict &damageDef, idEntity *inflictor, idEntity *attacker ) {
	if ( !Enabled() || !IsHot( damageDefName ) ) {
		return;
	}
	if ( inflictor && inflictor->IsType( idExplodingBarrel::Type ) && PropMaterial( inflictor ) == PROP_FUEL ) {
		Splash( PropBounds( inflictor ).GetCenter(), attacker );
	}
	// the flash is much smaller than the pressure wave, but hotter than any fire
	const float radius = 0.4f * damageDef.GetFloat( "radius", "50" );
	HeatAround( idBounds( origin ).Expand( Max( 4.0f, radius - FIRE_REACH ) ), 5.0f, NULL, 0, attacker, false );
}

/*
====================
idFireSpread::BulletHit
====================
*/
void idFireSpread::BulletHit( const char *damageDefName, const trace_t &collision, idEntity *attacker ) {
	if ( !Enabled() ) {
		return;
	}
	const bool hot = IsHot( damageDefName );
	idEntity *ent = gameLocal.entities[collision.c.entityNum];
	propMaterial_t material;
	if ( CanBurn( ent, material ) && !IsBurnt( ent ) ) {
		if ( hot ) {
			Heat( ent, 1.2f / Fuel( material ).seconds, attacker );
		}
		if ( material == PROP_FUEL && leaks.Num() < 16 ) {
			leak_t *leak = NULL;
			for ( int i = 0; i < leaks.Num(); i++ ) {
				if ( leaks[i].barrel.GetEntity() == ent ) {
					leak = &leaks[i];
				}
			}
			if ( leak == NULL ) {
				leak = &leaks.Alloc();
				leak->barrel = ent;
				leak->oil = 0.0f;
			}
			// just outside, so that it falls past the barrel
			leak->hole = ( collision.endpos + collision.c.normal * 5.0f - ent->GetPhysics()->GetOrigin() ) * ent->GetPhysics()->GetAxis().Transpose();
			leak->oil = Min( leak->oil + BARREL_OIL * 0.5f, BARREL_OIL );
		}
	}
	for ( int i = 0; i < pools.Num(); i++ ) {
		// a shot throws sparks
		if ( !pools[i].burnt && ( pools[i].origin - collision.endpos ).LengthSqr() < Square( pools[i].radius ) && ( hot || random.RandomInt( 3 ) == 0 ) ) {
			HeatPool( pools[i], 1.0f, attacker );
		}
	}
}

/*
====================
idFireSpread::FindLevelFires

	id's fires are emitters with a flame in their name. Some start later, so the search never ends, a few entities per tic.
====================
*/
void idFireSpread::FindLevelFires( void ) {
	for ( int i = 0; i < 32; i++ ) {
		if ( ++nextSearch >= gameLocal.num_entities ) {
			nextSearch = 0;
		}
		idEntity *ent = gameLocal.entities[nextSearch];
		if ( ent == NULL || !ent->IsType( idStaticEntity::Type ) || ent->IsHidden() || ent->GetModelDefHandle() == -1 ) {
			continue;
		}
		const idRenderModel *model = ent->GetRenderEntity()->hModel;
		if ( model == NULL || idStr::FindText( model->Name(), ".prt", false ) < 0 || ( idStr::FindText( model->Name(), "fire", false ) < 0 && idStr::FindText( model->Name(), "flame", false ) < 0 ) ) {
			continue;
		}
		if ( ent->GetRenderEntity()->shaderParms[SHADERPARM_PARTICLE_STOPTIME] == 0.0f ) {
			HeatAround( idBounds( ent->GetPhysics()->GetOrigin() ).Expand( 12.0f ), MS2SEC( gameLocal.msec ) * gameLocal.num_entities / 32.0f, ent, 0, NULL, true );
		}
	}
}

/*
====================
idFireSpread::Think
====================
*/
void idFireSpread::Think( void ) {
	if ( !Enabled() ) {
		if ( fires.Num() || pools.Num() ) {
			Clear();
		}
		return;
	}
	FindLevelFires();
	ThinkOil();

	for ( int i = warm.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time - warm[i].time > COOL_MSEC ) {
			warm.RemoveIndex( i );
		}
	}

	// the nearest ones get light and sound
	const idPlayer *player = gameLocal.GetLocalPlayer();
	const idVec3 eye = player ? player->GetPhysics()->GetOrigin() : vec3_origin;
	const int lights = idMath::ClampInt( 0, 16, g_fireSpreadLights.GetInteger() );
	float nearest[16];
	for ( int i = 0; i < 16; i++ ) {
		nearest[i] = idMath::INFINITY;
	}
	idBounds bounds;
	for ( int i = 0; i < fires.Num(); i++ ) {
		if ( Place( fires[i], bounds ) ) {
			float distance = ( bounds.GetCenter() - eye ).LengthSqr();
			for ( int k = 0; k < lights; k++ ) {
				if ( distance < nearest[k] ) {
					idSwap( distance, nearest[k] );
				}
			}
		}
	}

	for ( int i = fires.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time >= fires[i].endTime || !Place( fires[i], bounds ) ) {
			End( i );
			continue;
		}
		const float distance = ( bounds.GetCenter() - eye ).LengthSqr();
		const bool isNear = lights > 0 && distance <= nearest[lights - 1];
		Show( fires[i], bounds, isNear, isNear );
		const float done = (float)( gameLocal.time - fires[i].startTime ) / ( fires[i].endTime - fires[i].startTime );
		if ( fires[i].pool ) {
			DrainPool( *FindPool( fires[i].pool ), done );
		} else {
			Char( fires[i].ent.GetEntity(), Min( 1.0f, done * 1.5f ) );
		}
		if ( gameLocal.time >= fires[i].nextHurt ) {
			fires[i].nextHurt = gameLocal.time + HURT_MSEC;
			Hurt( fires[i], bounds );
		}
		if ( gameLocal.time >= fires[i].nextHeat ) {
			fires[i].nextHeat = gameLocal.time + HEAT_MSEC;
			// can add fires, so nothing of this one is used after it
			const idEntity *from = fires[i].ent.GetEntity();
			HeatAround( bounds, HEAT_MSEC * 0.001f, from, fires[i].pool, fires[i].attacker.GetEntity(), false );
		}
	}

	for ( int i = burnt.Num() - 1; i >= 0; i-- ) {
		idEntity *ent = burnt[i].ent.GetEntity();
		if ( ent == NULL ) {
			burnt.RemoveIndex( i );
		} else if ( ent->GetModelDefHandle() != burnt[i].modelDef ) {	// new, or it was hidden in the meantime
			burnt[i].modelDef = ent->GetModelDefHandle();
			gameRenderWorld->SetCharred( burnt[i].modelDef, burnt[i].charred );
		}
	}
}

/*
====================
idFireSpread::Save
====================
*/
void idFireSpread::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( fires.Num() );
	for ( int i = 0; i < fires.Num(); i++ ) {
		const fire_t &fire = fires[i];
		fire.ent.Save( savefile );
		savefile->WriteInt( fire.pool );
		fire.attacker.Save( savefile );
		savefile->WriteInt( fire.material );
		savefile->WriteInt( fire.startTime );
		savefile->WriteInt( fire.endTime );
	}
	savefile->WriteInt( burnt.Num() );
	for ( int i = 0; i < burnt.Num(); i++ ) {
		burnt[i].ent.Save( savefile );
		savefile->WriteFloat( burnt[i].charred );
	}
	savefile->WriteInt( lastPool );
	savefile->WriteInt( pools.Num() );
	for ( int i = 0; i < pools.Num(); i++ ) {
		const pool_t &pool = pools[i];
		savefile->WriteInt( pool.id );
		savefile->WriteVec3( pool.origin );
		savefile->WriteVec3( pool.normal );
		savefile->WriteFloat( pool.radius );
		savefile->WriteFloat( pool.full );
		savefile->WriteFloat( pool.heat );
		savefile->WriteBool( pool.burnt );
	}
	savefile->WriteInt( leaks.Num() );
	for ( int i = 0; i < leaks.Num(); i++ ) {
		leaks[i].barrel.Save( savefile );
		savefile->WriteVec3( leaks[i].hole );
		savefile->WriteFloat( leaks[i].oil );
	}
}

/*
====================
idFireSpread::Restore

	The next Think() makes the picture of it again.
====================
*/
void idFireSpread::Restore( idRestoreGame *savefile ) {
	int num;

	Clear();
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		fire_t &fire = fires.Alloc();
		int material;
		fire.ent.Restore( savefile );
		savefile->ReadInt( fire.pool );
		fire.attacker.Restore( savefile );
		savefile->ReadInt( material );
		fire.material = (propMaterial_t)idMath::ClampInt( 0, PROP_NUM_MATERIALS - 1, material );
		savefile->ReadInt( fire.startTime );
		savefile->ReadInt( fire.endTime );
		fire.nextHeat = fire.nextHurt = 0;
		fire.numFlames = 0;
		fire.lightDef = -1;
		fire.emitter = NULL;
	}
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		burnt_t &b = burnt.Alloc();
		b.ent.Restore( savefile );
		savefile->ReadFloat( b.charred );
		b.modelDef = -1;
	}
	savefile->ReadInt( lastPool );
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		pool_t &pool = pools.Alloc();
		savefile->ReadInt( pool.id );
		savefile->ReadVec3( pool.origin );
		savefile->ReadVec3( pool.normal );
		savefile->ReadFloat( pool.radius );
		savefile->ReadFloat( pool.full );
		savefile->ReadFloat( pool.heat );
		savefile->ReadBool( pool.burnt );
		pool.drawn = 0.0f;
	}
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		leak_t &leak = leaks.Alloc();
		leak.barrel.Restore( savefile );
		savefile->ReadVec3( leak.hole );
		savefile->ReadFloat( leak.oil );
	}
}
