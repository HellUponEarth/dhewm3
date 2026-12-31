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

	idTearManager: tears monsters and bodies apart, see Tear.h.

	From hit to hole:		Hit, Blast > Add adds up the damage > Process > StartTask, the engine cuts > FinishTear
	Losing a limb:			ProcessLimb > CutLimb > PlanSplit, StartSplit, Split
	How much it takes:		Strength, BoneStrength, and the g_tear cvars below
	Loading a savegame:		Restore

===============================================================================
*/

// before idlib's headers, which redefine names the standard library uses
#include <chrono>

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/DeclEntityDef.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Actor.h"
#include "AFEntity.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"
#include "Bleeding.h"
#include "Player.h"
#include "ai/AI.h"
#include "Guts.h"
#include "Organs.h"
#include "Flesh.h"
#include "TetFlesh.h"
#include "Tear.h"
#include "GoreLevel.h"
#include "Sinew.h"
#include "Watchers.h"
#include "GoreSounds.h"

// see Tear.h. These few, and the two of the soft bodies in Flesh.cpp, are all there
// is to tune.
idCVar g_tear( "g_tear", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"soft body tearing: monsters are blown to pieces where they take damage (0 = original). Costs CPU time on a thread of its own when something tears" );
idCVar g_tearDamage( "g_tearDamage", "0.25", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"damage one area of a body takes before its flesh tears off, as a share of the monster's full health; lower = more gore", 0.02f, 2.0f );
idCVar g_tearBone( "g_tearBone", "2", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many times more than the flesh the bone in it takes: then that part of the arm, leg, neck or body bursts and what is beyond it comes off (0 = never)", 0.0f, 10.0f );
idCVar g_tearSize( "g_tearSize", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"size of the pieces that tear off", 0.4f, 2.5f );
idCVar g_tearTetra( "g_tearTetra", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"torn flesh is made of tetrahedra: it stretches, then rips where it is pulled the hardest; 0 = of 3 x 3 soft boxes" );
idCVar g_tearPieces( "g_tearPieces", "128", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"torn pieces of flesh that can lie around; the oldest one goes when there are more. Bodies and what came off them always stay", 1, 256 );
// a pellet does little and only 13 of them together are a blast, so the blast
// tears harder than its damage says. The health it takes is not changed.
idCVar g_tearShotgun( "g_tearShotgun", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much harder a close shotgun blast tears than its damage (1 = like any other weapon). A single pellet, from far away, gets nothing extra", 1.0f, 10.0f );
idCVar g_tearPellets( "g_tearPellets", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"a shotgun wound has the shape its pellets make: up to this many smaller holes around the big one, which is larger the closer the shot was. Limbs and bodies break where they are hit (-1 = one even hole, breaks through the middle; costs less)", -1, MAX_CARVE_PITS );
idCVar g_tearBullets( "g_tearBullets", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"size of the holes that pistol, machine gun and chaingun bullets leave in a body; they tear nothing off (0 = no small holes, enough bullets tear out chunks like other weapons)", 0.0f, 3.0f );
idCVar g_tearExit( "g_tearExit", "2.4", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how many times wider the hole is where a bullet or a pellet comes out of the body than where it went in (0 = no exit holes; costs less)", 0.0f, 5.0f );
idCVar g_tearRip( "g_tearRip", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"cuts look ripped: ragged edges and strands of flesh that stretch between both sides until they snap (0 = clean cuts, costs less)", 0.0f, 2.0f );
idCVar g_tearThrow( "g_tearThrow", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how fast torn off parts fly along with the shot or away from the explosion", 0.0f, 4.0f );
idCVar g_tearCut( "g_tearCut", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"the chainsaw cuts bodies open along its path, and the halves sag and hang by their flesh (0 = it tears like other weapons). Costs CPU time on a thread of its own for every cut" );
idCVar g_tearSag( "g_tearSag", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far cut halves bend open and hang down", 0.2f, 3.0f );
idCVar g_tearMouse( "g_tearMouse", "0", CVAR_GAME | CVAR_BOOL,
	"test mode: hold the left mouse button and move it across a body to cut, hold the right one to grab and pull" );
static idCVar g_tearThread( "g_tearThread", "1", CVAR_GAME | CVAR_BOOL,
	"cut the meshes on a thread of their own (0 = in the frame of the hit, for debugging)" );
idCVar g_tearDebug( "g_tearDebug", "0", CVAR_GAME | CVAR_BOOL, "prints every tear and every cut" );

extern idCVar		g_keepCorpses;

static const char *	OP_KEY			= "carve_op_";
static const char *	CUT_KEY			= "carve_cut_";		// + name of the joint below the cut
static const int	MAX_QUEUED		= 192;	// an explosion in a crowd
static const int	MAX_TASKS		= 6;		// bodies in work at once
static const int	MAX_HOLES		= 40;		// per body; each one adds a few hundred triangles
static const int	MAX_LIMBS		= 160;		// parts in a level; bodies stop coming apart after that, none is removed
static const int	MAX_PELLET_HOLES = 28;		// single pellets leave the rest for what tears flesh off
static const float	BULLET_DAMAGE	= 30.0f;	// a single hit that does more is no bullet

/*
====================
BulletSize
====================
*/
static float BulletSize( float damage ) {		// 9 to 20 damage: about as wide as a thumb
	return ( 0.45f + 0.012f * damage ) * g_tearBullets.GetFloat() * GoreLevel().bullet;
}

/*
====================
HoleSize
====================
*/
static float HoleSize( void ) {					// of what tears flesh out
	return g_tearSize.GetFloat() * GoreLevel().hole;
}

/*
====================
Parts
====================
*/
static int Parts( int num ) {					// of a body that is blown apart
	return Max( 1, idMath::Ftoi( num * GoreLevel().parts + 0.5f ) );
}
static const int	BULLET_TIME		= 120;		// ms between the meshes a body gets for its bullet holes: a chaingun would ask for one every frame
static const int	APART_PELLETS	= 8;		// of the 20 of the super shotgun
static const float	MAX_EXIT		= 72.0f;	// a shot doesn't come out of a thicker body
static const int	MAX_THROUGH		= 3;		// holes right through a torso, then it gives way
static const float	LOOSE_SHARE		= 0.55f;	// of the damage that tears the flesh off: now it hangs loose
static const int	BLAST_TIME		= 50;		// ms in which the pellets of one shot arrive
static const float	BLAST_SIZE		= 22.0f;	// units between them
static const float	THROUGH_SHARE	= 2.0f;		// a single hit this much stronger than the flesh goes right through
static const float	TORSO_TOUGHNESS	= 1.6f;		// of the living, compared with the bones of a leg or the neck
static const float	HOLLOW_TOUGHNESS = 0.8f;	// with a hole through it: nothing may walk around without a chest
static const float	THINK_MSEC		= 1.5f;		// new models are taken in for this long per frame

idTearManager		tearManager;

/*
====================
idTearManager::Carver
====================
*/
idModelCarver *idTearManager::Carver( void ) {
	// asked once: the engine can't change while the game is loaded
	static idModelCarver *carver = NULL;
	static bool asked = false;
	if ( !asked ) {
		asked = true;
		modelCarverFunc_t getCarver = NULL;
		if ( common->GetAdditionalFunction( idCommon::FT_ModelCarver, (idCommon::FunctionPointer *)&getCarver, NULL ) && getCarver ) {
			carver = getCarver();
			if ( carver ) {
				SetLooks( carver );
			}
		}
	}
	return carver;
}

/*
====================
idTearManager::idTearManager
====================
*/
idTearManager::idTearManager( void ) {
	ignoreHits = false;
	warned = false;
	lastExit.time = -1;
	kind = testKind = WOUND_BULLET;
	mouseCuts = false;
	mouseEnters = false;
	mouseDist = 0.0f;
	mouseJoint = INVALID_JOINT;
	pullJoint = INVALID_JOINT;
	pullDist = 0.0f;
	pullTime = 0;
	strokeFrame = strokeFrames = 0;
	strokePull = false;
}

/*
====================
idTearManager::Clear
====================
*/
void idTearManager::Clear( void ) {
	CancelTasks( NULL );
	lastExit.time = -1;
	hits.Clear();
	bodies.Clear();
	flesh.Clear();
	jaws.Clear();
	watchers.Clear();
	kind = WOUND_BULLET;
	ignoreHits = false;
	links.Clear();
	linkOps.Clear();
	mouseCuts = false;
	mouseEnt = NULL;
	pulled = NULL;
	strokeFrame = strokeFrames = 0;
}

/*
====================
idTearManager::CanTear
====================
*/
bool idTearManager::CanTear( idAnimatedEntity *ent ) {
	if ( !g_tear.GetBool() || goreManager.Level() == 0 || gameLocal.isMultiplayer || !ent || ent->IsHidden() || ent->IsType( idPlayer::Type ) || !Carver() ) {
		return false;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( idGoreManager::BloodOf( ent ) == BLOOD_NONE ) {
		return false;		// it explodes
	}
	// "carve" "0" in a def: this one stays whole
	return ent->animator.ModelHandle() && re->hModel && re->joints && Carver()->CanCarve( re->hModel ) && ent->spawnArgs.GetBool( "carve", "1" );
}

/*
====================
idTearManager::FullHealth

	What the monster spawned with. A separate head counts as a part of its body.
====================
*/
float idTearManager::FullHealth( idAnimatedEntity *ent ) {
	const idEntity *owner = ent;
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( ent )->GetBody() ) {
		owner = static_cast<idAFAttachment *>( ent )->GetBody();
	}
	return Max( owner->spawnArgs.GetFloat( "tear_health", owner->spawnArgs.GetString( "health", "100" ) ), 20.0f );
}

/*
====================
idTearManager::tearHit_s::Init
====================
*/
void idTearManager::tearHit_s::Init( idEntity *owner, jointHandle_t hitJoint ) {
	ent = owner;
	joint = hitJoint;
	localOrigin.Zero();
	localDir.Zero();
	origin.Zero();
	time = gameLocal.time;
	damage = 0.0f;
	raw = 0.0f;
	pellets = 0;
	spread = 0.0f;
	burst = false;
	exitJoint = INVALID_JOINT;
	exitOrigin.Zero();
	forced = false;
	limb = INVALID_JOINT;
	anywhere = false;
	more = 0;
	kind = tearManager.kind;
	numPoints = 0;
	aside = false;
	rend = false;
	apart = false;
	fleshOnly = false;
	bullet = false;
	outlet = 0.0f;
}

/*
====================
idTearManager::IsLiving

	A separate head lives as long as its body
====================
*/
bool idTearManager::IsLiving( const idAnimatedEntity *ent ) {
	const idEntity *owner = ent;
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<const idAFAttachment *>( ent )->GetBody() ) {
		owner = static_cast<const idAFAttachment *>( ent )->GetBody();
	}
	return owner->IsType( idActor::Type ) && owner->health > 0;
}

/*
====================
idTearManager::Zone
====================
*/
int idTearManager::Zone( idAnimatedEntity *ent, jointHandle_t joint ) {
	if ( ent->IsType( idAFAttachment::Type ) ) {
		return ZONE_HEAD;
	}
	if ( !ent->IsType( idActor::Type ) || joint < 0 ) {
		return ZONE_BODY;
	}
	idActor *actor = static_cast<idActor *>( ent );
	joint = BaseJoint( ent, joint );
	const char *name = actor->GetDamageGroup( joint );
	if ( idStr::Icmp( name, "left_arm" ) == 0 || idStr::Icmp( name, "right_arm" ) == 0 ) {
		return ZONE_ARM;
	}
	if ( idStr::Icmp( name, "head" ) == 0 ) {
		return ZONE_HEAD;
	}
	// many monsters count the hips as legs
	return idStr::Icmp( name, "legs" ) == 0 && !idGutStrand::IsBelly( actor, joint ) ? ZONE_LEGS : ZONE_BODY;
}

/*
====================
idTearManager::Strength

	The damage that tears flesh off. Not without limits: a boss should lose some as well, and an imp not to every pellet
====================
*/
float idTearManager::Strength( idAnimatedEntity *ent ) {
	return idMath::ClampFloat( 12.0f, 160.0f, FullHealth( ent ) * g_tearDamage.GetFloat() ) * GoreLevel().toughness;
}

/*
====================
idTearManager::BoneStrength

	The damage that breaks the bone. Losing the head or a leg kills, so for the living there is no upper limit: it
	would make short work of the big ones.
====================
*/
float idTearManager::BoneStrength( idAnimatedEntity *ent ) {
	const idEntity *owner = ent;
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( ent )->GetBody() ) {
		owner = static_cast<idAFAttachment *>( ent )->GetBody();
	}
	float strength = Strength( ent );
	if ( owner->IsType( idActor::Type ) && owner->health > 0 ) {
		strength = Max( strength, FullHealth( ent ) * g_tearDamage.GetFloat() * GoreLevel().toughness );
	}
	return strength * g_tearBone.GetFloat();
}

/*
====================
idTearManager::FleshMaterial

	What the inside of this body looks like. It comes with the gore pack (mods/d3remaster).
====================
*/
const idMaterial *idTearManager::FleshMaterial( const idDict &args ) {
	const char *name = args.GetString( "mtr_carve_flesh", "d3remaster/gore/carve_flesh" );
	if ( idGoreManager::BloodOfArgs( args ) == BLOOD_GREEN && !args.FindKey( "mtr_carve_flesh" ) ) {
		const idDecl *green = declManager->FindType( DECL_MATERIAL, "d3remaster/gore/green/carve_flesh", false );
		if ( green ) {
			return static_cast<const idMaterial *>( green );
		}
	}
	const idMaterial *material = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, name, false ) );
	if ( !material && !warned ) {
		warned = true;
		gameLocal.Warning( "g_tear needs the material '%s' from zz_d3remaster_gore.pk4", name );
	}
	return material;
}

/*
====================
idTearManager::Precache

	While a level loads. The first hit loaded the textures before, which stopped the game for a moment.
====================
*/
void idTearManager::Precache( void ) {
	if ( g_tear.GetBool() && !gameLocal.isMultiplayer && Carver() ) {
		declManager->FindType( DECL_MATERIAL, "d3remaster/gore/carve_flesh", false );
		declManager->FindType( DECL_MATERIAL, "d3remaster/gore/green/carve_flesh", false );
		SetLooks( Carver() );		// loads their textures for this level
	}
}

/*
===============================================================================

	Damage

===============================================================================
*/

/*
====================
idTearManager::IsShotgun

	Every damage def knows its own name. All shotguns of the game and Resurrection of Evil have it there.
====================
*/
bool idTearManager::IsShotgun( const idDict &damageDef ) {
	return idStr::FindText( damageDef.GetString( "classname" ), "shotgun", false ) >= 0;
}

/*
====================
idTearManager::BlowsApart

	Nearly every weapon has "gib" in its damage def, the pistol and the flashlight too, so any body that took enough went to
	pieces as a whole. Now it takes a rocket or the super shotgun of Resurrection of Evil (user 2026-12-29). Any other weapon
	only does to a body what it does where it hits. "blow_apart" in a damage def overrules the name.
====================
*/
bool idTearManager::BlowsApart( const idDict *damageDef ) {
	if ( !damageDef ) {
		return false;
	}
	if ( damageDef->FindKey( "blow_apart" ) ) {
		return damageDef->GetBool( "blow_apart" );
	}
	const char *name = damageDef->GetString( "classname" );
	return idStr::FindText( name, "damage_rocket", false ) >= 0 || idStr::FindText( name, "shotgun_double", false ) >= 0;
}

/*
====================
IsBlade

	The chainsaw, or whatever weapon has "tear_cut" "1" in its damage def
====================
*/
static bool IsBlade( const idDict &damageDef ) {
	return g_tearCut.GetBool() && ( damageDef.GetBool( "tear_cut" ) || idStr::FindText( damageDef.GetString( "classname" ), "chainsaw", false ) >= 0 );
}

/*
====================
idTearManager::Hit
====================
*/
void idTearManager::Hit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin, const idVec3 &localDir, const idDict &damageDef ) {
	if ( ignoreHits || !CanTear( ent ) || joint < 0 || joint >= ent->GetRenderEntity()->numJoints ) {
		return;
	}
	tearHit_t hit;
	kind = KindOf( damageDef );
	hit.Init( ent, joint );
	hit.localOrigin = localOrigin;
	hit.localDir = localDir;
	hit.damage = damageDef.GetFloat( "damage", "20" );
	hit.raw = hit.damage;
	hit.pellets = IsShotgun( damageDef );
	hit.apart = BlowsApart( &damageDef );
	hit.bullet = kind == WOUND_BULLET && hit.damage <= BULLET_DAMAGE && g_tearBullets.GetFloat() > 0.0f;
	if ( ent->GetRenderEntity()->numJoints > ent->animator.NumJoints() ) {
		// the trace only knows the joints of the skeleton: find the flap again that was hit
		idVec3 origin;
		idMat3 axis;
		tearHit_t skin;
		JointFrame( ent, joint, origin, axis );
		const idVec3 at = origin + localOrigin * axis, dir = localDir * axis;
		if ( TraceHit( ent, at - dir * 3.0f, at + dir * 6.0f, skin ) || TraceHit( ent, at + dir * 3.0f, at - dir * 6.0f, skin ) ) {
			hit.joint = skin.joint;
			JointFrame( ent, hit.joint, origin, axis );
			hit.localOrigin = ( at - origin ) * axis.Transpose();
			hit.localDir = dir * axis.Transpose();
		}
	}
	if ( hit.damage > 0.0f && IsBlade( damageDef ) && gameLocal.GetLocalPlayer() ) {
		// The damage only knows the skin's normal. The blade points where the player looks.
		if ( Saw( ent, hit, gameLocal.GetLocalPlayer()->firstPersonViewAxis[0], hit.damage, false, NULL ) ) {
			return;
		}
	}
	if ( hit.damage > 0.0f ) {
		Add( ent, hit );
		// now, not when the holes are made: the body moves on, and the blood comes
		// out right away. A shotgun waits until it is known which of the pellets make a hole of their own.
		idVec3 origin;
		idMat3 axis;
		if ( hit.bullet && JointFrame( ent, joint, origin, axis ) ) {
			AddOutlet( ent, origin + localOrigin * axis, localDir * axis, BulletSize( hit.damage ) );
		}
	}
}

/*
====================
idTearManager::HitAttachment

	Zombies have their head as a model of its own; hits on it are passed on to the body.
====================
*/
void idTearManager::HitAttachment( idAnimatedEntity *ent, idEntity *body, const trace_t &collision, const idVec3 &velocity, const char *damageDefName ) {
	const idDeclEntityDef *def = gameLocal.FindEntityDef( damageDefName, false );
	const jointHandle_t joint = CLIPMODEL_ID_TO_JOINT_HANDLE( collision.c.id );
	idVec3 origin;
	idMat3 axis;
	if ( !def || !g_bloodEffects.GetBool() || !body->spawnArgs.GetBool( "bleed" ) || !JointFrame( ent, joint, origin, axis ) ) {
		return;
	}
	const surfTypes_t type = collision.c.material ? collision.c.material->GetSurfaceType() : SURFTYPE_NONE;
	if ( type != SURFTYPE_NONE && type != SURFTYPE_FLESH ) {
		return;		// a helmet
	}
	idVec3 dir = velocity;
	dir.Normalize();
	Hit( ent, joint, ( collision.c.point - origin ) * axis.Transpose(), dir * axis.Transpose(), def->dict );
}

/*
====================
idTearManager::Blast

	An explosion hits the body in several places at once. A rocket tears whatever is dead by then to pieces.
====================
*/
void idTearManager::Blast( idEntity *target, const idVec3 &origin, const idDict &damageDef, float damageScale ) {
	const float damage = damageDef.GetFloat( "damage", "20" ) * damageScale;
	if ( damage < 10.0f || !target || !target->IsType( idAnimatedEntity::Type ) ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	if ( !CanTear( ent ) || !ent->spawnArgs.GetBool( "bleed" ) ) {
		return;
	}
	kind = KindOf( damageDef, WOUND_EXPLOSION );
	const bool apart = BlowsApart( &damageDef );
	if ( apart && !IsLiving( ent ) && damage >= 20.0f ) {
		Shred( ent, origin, damage );
		return;
	}
	const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
	const idVec3 size = bounds[1] - bounds[0];
	const int num = Parts( idMath::ClampInt( 3, 6, (int)( 2.0f * damage / Strength( ent ) ) ) );
	bool broken = false;
	for ( int i = 0; i < num; i++ ) {
		idVec3 end = bounds.GetCenter();
		end.x += gameLocal.random.CRandomFloat() * size.x * 0.25f;
		end.y += gameLocal.random.CRandomFloat() * size.y * 0.25f;
		end.z += gameLocal.random.CRandomFloat() * size.z * 0.4f;
		idVec3 dir = end - origin;
		if ( dir.Normalize() < 0.1f ) {
			continue;
		}
		tearHit_t hit;
		// start outside the body: a rocket goes off on or inside the bounds, and a trace that starts inside the mesh only sees back faces
		const float back = Max( ( end - origin ).Length() + 8.0f, size.Length() );
		if ( TraceHit( ent, end - dir * back, end + dir * 64.0f, hit ) ) {
			hit.damage = damage * ( 1.0f + 0.5f * GoreLevel().boost );		// what lives through a rocket should look like it
			hit.raw = damage * 0.6f;
			// every one of the hits could break a bone, which left nothing of a
			// zombie either. One limb is enough for a grenade.
			hit.apart = apart;
			hit.fleshOnly = !apart && broken;
			broken = true;
			Add( ent, hit );
		}
	}
}

/*
====================
idTearManager::Shred

	Tears a body to pieces: flesh, then whole pieces of the limbs and the body, thrown away from origin. The closer the explosion and the weaker the
	monster, the more pieces. Every burst is a job of its own, so a crowd comes apart over a few frames, not in one.
====================
*/
void idTearManager::Shred( idAnimatedEntity *ent, const idVec3 &origin, float damage ) {
	tearBody_t &body = Body( ent );
	if ( body.shredTime == gameLocal.time ) {
		return;			// killed and gibbed by the same explosion
	}
	body.shredTime = gameLocal.time;
	const float level = damage / ( 2.0f * Strength( ent ) );
	const bool whole = ent->IsType( idActor::Type );
	// flesh first, while the body is whole
	TearFlesh( ent, origin, whole ? Parts( idMath::ClampInt( 2, 5, 2 + (int)level ) ) : 1, Strength( ent ) * idMath::ClampFloat( 1.2f, 3.0f, level ) );
	BurstLimbs( ent, origin, whole ? Parts( idMath::ClampInt( 3, 8, 3 + (int)( level * 2.0f ) ) ) : idMath::ClampInt( 1, 2, (int)level ), damage, 7.0f );
}

/*
====================
idTearManager::TearFlesh

	Tears flesh off all over the body, mostly on the side of origin.
====================
*/
void idTearManager::TearFlesh( idAnimatedEntity *ent, const idVec3 &origin, int num, float amount ) {
	const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
	const idVec3 size = bounds[1] - bounds[0];
	const float reach = Max( size.Length(), 16.0f );
	for ( int i = 0; i < num; i++ ) {
		idVec3 end = bounds.GetCenter(), from;
		for ( int j = 0; j < 3; j++ ) {
			end[j] += gameLocal.random.CRandomFloat() * size[j] * 0.35f;
			from[j] = gameLocal.random.CRandomFloat() * 0.8f;
		}
		idVec3 blast = origin - end;
		blast.Normalize();
		from += blast;
		if ( from.Normalize() < 0.1f ) {
			continue;
		}
		tearHit_t hit;
		if ( TraceHit( ent, end + from * reach, end - from * reach, hit ) ) {
			hit.damage = amount;
			hit.forced = true;
			Add( ent, hit );
		}
	}
}

/*
====================
idTearManager::BurstLimbs

	Up to num limbs burst somewhere along their length, away from origin.
====================
*/
void idTearManager::BurstLimbs( idAnimatedEntity *ent, const idVec3 &origin, int num, float damage, float radius ) {
	byte canCut[MAX_CARVE_JOINTS];
	if ( num <= 0 || g_tearBone.GetFloat() <= 0.0f || !MayCut( ent, canCut ) ) {
		return;
	}
	idAFEntity_Base *figure = static_cast<idAFEntity_Base *>( ent );
	idList<int> joints;
	for ( int b = 0; b < figure->af.jointMods.Num(); b++ ) {
		const int joint = figure->af.jointMods[b].jointHandle;
		if ( joint > 0 && joint < MAX_CARVE_JOINTS && canCut[joint] && !IsCutOff( ent, (jointHandle_t)joint ) ) {
			joints.AddUnique( joint );
		}
	}
	while ( joints.Num() > num ) {
		joints.RemoveIndex( gameLocal.random.RandomInt( joints.Num() ) );
	}
	// From the hands and feet up: once an arm is off, the hand on it belongs to another body and would stay on.
	// Parents come before their children in a skeleton.
	joints.Sort();
	for ( int i = joints.Num() - 1; i >= 0; i-- ) {
		idVec3 at;
		idMat3 axis;
		JointFrame( ent, joints[i], at, axis );
		idVec3 dir = at - origin;
		dir.Normalize();
		dir += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.RandomFloat() ) * 0.5f;
		Burst( ent, (jointHandle_t)joints[i], dir, damage * ( 0.6f + 0.6f * gameLocal.random.RandomFloat() ), radius * HoleSize(), NULL, 0 );
	}
}

/*
====================
idTearManager::TearApart

	Bodies stay where they fall (user 2026-12-24), so what used to burst into gibs goes to pieces instead.
====================
*/
void idTearManager::TearApart( idAFEntity_Base *ent, const idVec3 &dir, const idDict *damageDef ) {
	if ( gameLocal.isMultiplayer ) {
		return;
	}
	if ( !WillBurst( ent, damageDef ) || ( damageDef && CanTear( ent ) && IsShotgun( *damageDef ) ) ) {
		return;			// a shotgun does it with its whole blast, see Process
	}
	const idDict none;
	BlowApart( ent, dir, damageDef ? damageDef->GetFloat( "damage", "100" ) : 100.0f, damageDef ? *damageDef : none );
}

/*
====================
idTearManager::WillBurst

	Does this damage def make an overkilled body burst? The flying heads still do it with everything, they bleed nothing.
====================
*/
bool idTearManager::WillBurst( const idEntity *ent, const idDict *damageDef ) {
	return BlowsApart( damageDef ) || idGoreManager::BloodOf( ent ) == BLOOD_NONE;
}

/*
====================
idTearManager::BlowApart
====================
*/
void idTearManager::BlowApart( idAnimatedEntity *ent, const idVec3 &dir, float damage, const idDict &damageDef ) {
	idVec3 blast = dir;
	if ( blast.Normalize() < 0.001f ) {
		blast.Set( 0.0f, 0.0f, 1.0f );
	}
	const idVec3 center = ent->GetPhysics()->GetAbsBounds().GetCenter();
	goreManager.GibBurst( ent, blast, damageDef );
	kind = KindOf( damageDef, WOUND_EXPLOSION );
	goreSounds.Play( GORE_BURST, center );
	if ( CanTear( ent ) ) {
		Shred( ent, center - blast * 40.0f, damage );
	}
}

/*
====================
idTearManager::Damaged
====================
*/
void idTearManager::Damaged( idActor *actor, idEntity *attacker, const idVec3 &dir, int damage, int location ) {
	if ( gameLocal.isMultiplayer || !actor->IsType( idAI::Type ) || damage <= 0 ) {
		return;
	}
	Body( actor ).attacker = attacker;
	// the shot that kills brings the guts out when it went into the body
	if ( location != INVALID_JOINT && actor->health <= 0 && actor->health + damage > 0 &&
		( idStr::Icmp( actor->GetDamageGroup( location ), "chest" ) == 0 || idGutStrand::IsBelly( actor, location ) ) &&
		!actor->spawnArgs.GetInt( "remaster_guts" ) && ( GoreLevel().gutsOnKill >= 1.0f || gameLocal.random.RandomFloat() < GoreLevel().gutsOnKill ) ) {
		idGutStrand::Spill( actor, (jointHandle_t)location, dir );
	}
}

/*
====================
idTearManager::Guts
====================
*/
void idTearManager::Guts( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &dir ) {
	joint = BaseJoint( ent, joint );
	if ( ent->IsType( idAI::Type ) && idGutStrand::IsBelly( static_cast<idActor *>( ent ), joint ) ) {
		idGutStrand::Spill( static_cast<idActor *>( ent ), joint, dir );
	}
}

/*
====================
idTearManager::OrganPlace

	Which organs are behind the skin there. A piece of a body has no damage zones any more, so it goes by its joints.
====================
*/
int idTearManager::OrganPlace( idAnimatedEntity *ent, jointHandle_t joint ) {
	joint = BaseJoint( ent, joint );
	const char *name = joint >= 0 ? ent->GetAnimator()->GetJointName( joint ) : "";
	// a spider's legs have no zone of their own
	static const char *limbs[] = { "arm", "leg", "hand", "foot", "claw", "finger", "wing", "tail", "elbow", "knee", "wrist", "ankle" };
	for ( int i = 0; i < (int)( sizeof( limbs ) / sizeof( limbs[0] ) ); i++ ) {
		if ( idStr::FindText( name, limbs[i], false ) >= 0 ) {
			return idOrgan::NOWHERE;
		}
	}
	// the damage zone of a whole trite is called "head"
	if ( idGoreManager::BloodOf( ent ) == BLOOD_GREEN ) {
		return idStr::FindText( name, "body", false ) >= 0 ? idOrgan::BELLY : idOrgan::CHEST;
	}
	if ( ent->IsType( idActor::Type ) || ent->IsType( idAFAttachment::Type ) ) {
		const int zone = Zone( ent, joint );
		if ( zone == ZONE_BODY ) {
			return idGutStrand::IsBelly( static_cast<idActor *>( ent ), joint ) ? idOrgan::BELLY : idOrgan::CHEST;
		}
		return zone == ZONE_HEAD ? idOrgan::HEAD : idOrgan::NOWHERE;
	}
	if ( idStr::FindText( name, "head", false ) >= 0 ) {
		return idOrgan::HEAD;
	}
	static const char *chest[] = { "chest", "spine", "torso", "ribs", "rib_", "body" };
	for ( int i = 0; i < (int)( sizeof( chest ) / sizeof( chest[0] ) ); i++ ) {
		if ( idStr::FindText( name, chest[i], false ) >= 0 ) {
			return idOrgan::CHEST;
		}
	}
	return idOrgan::NOWHERE;
}

/*
====================
idTearManager::Organs

	What lies behind the flesh that is gone now
====================
*/
void idTearManager::Organs( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &point, const idVec3 &dir, float radius ) {
	idOrgan::TornOpen( ent, BaseJoint( ent, joint ), (idOrgan::place_t)OrganPlace( ent, joint ), point, dir, radius );
}

/*
====================
idTearManager::JointFrame
====================
*/
bool idTearManager::JointFrame( idAnimatedEntity *ent, int joint, idVec3 &origin, idMat3 &axis ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !re->joints || joint < 0 || joint >= re->numJoints ) {
		return false;
	}
	axis = re->joints[joint].ToMat3() * re->axis;
	origin = re->origin + re->joints[joint].ToVec3() * re->axis;
	return true;
}

/*
====================
idTearManager::TraceHit

	Where a line hits the skin; false when it misses.
====================
*/
bool idTearManager::TraceHit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &end, tearHit_t &hit ) {
	modelTrace_t trace;
	idVec3 origin;
	idMat3 axis;
	if ( ent->GetModelDefHandle() < 0 || !gameRenderWorld->ModelTrace( trace, ent->GetModelDefHandle(), start, end, 0.0f ) ||
		!JointFrame( ent, trace.jointNumber, origin, axis ) ) {
		return false;
	}
	idVec3 dir = end - start;
	dir.Normalize();
	hit.Init( ent, (jointHandle_t)trace.jointNumber );
	hit.localOrigin = ( trace.point - origin ) * axis.Transpose();
	hit.localDir = dir * axis.Transpose();
	return true;
}

/*
====================
idTearManager::GoesThrough
====================
*/
bool idTearManager::GoesThrough( const idDict &damageDef ) {
	return IsShotgun( damageDef ) || ( KindOf( damageDef, WOUND_BULLET ) == WOUND_BULLET && damageDef.GetFloat( "damage", "20" ) <= BULLET_DAMAGE );
}

/*
====================
idTearManager::FindExit

	Looks back at the shot from farther and farther behind the skin. From inside a body the trace sees no skin at all, so the
	first that is seen is where the shot comes out: of the arm that was hit, not of the chest behind it.
====================
*/
bool idTearManager::FindExit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &dir, jointHandle_t &exitJoint, idVec3 &exitPoint ) {
	if ( lastExit.time != gameLocal.time || lastExit.entityNum != ent->entityNumber || !lastExit.start.Compare( start, 0.1f ) || !lastExit.dir.Compare( dir, 0.01f ) ) {
		lastExit.time = gameLocal.time;
		lastExit.entityNum = ent->entityNumber;
		lastExit.start = start;
		lastExit.dir = dir;
		lastExit.found = false;
		idVec3 way = dir;
		if ( way.Normalize() > 0.001f && ent->GetRenderEntity()->hModel && ent->GetRenderEntity()->joints ) {
			for ( float dist = 2.5f; dist < MAX_EXIT && !lastExit.found; dist = dist * 1.25f + 0.5f ) {
				tearHit_t skin;
				idVec3 origin;
				idMat3 axis;
				if ( TraceHit( ent, start + way * dist, start + way * 0.5f, skin ) && JointFrame( ent, skin.joint, origin, axis ) ) {
					lastExit.found = true;
					lastExit.joint = skin.joint;
					lastExit.point = origin + skin.localOrigin * axis;
				}
			}
		}
	}
	exitJoint = lastExit.joint;
	exitPoint = lastExit.point;
	return lastExit.found;
}

/*
====================
idTearManager::AddOutlet

	A shot went in at start and left a hole of that size: a bigger, ragged hole where it comes out. Tears nothing off either.
====================
*/
void idTearManager::AddOutlet( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &dir, float size ) {
	jointHandle_t joint;
	idVec3 point, origin;
	idMat3 axis;
	if ( g_tearExit.GetFloat() <= 0.0f || hits.Num() >= MAX_QUEUED ) {
		return;
	}
	if ( !FindExit( ent, start, dir, joint, point ) ) {
		// under the chin of a separate head: the back of the neck is part of the body. The blood looks there too.
		idEntity *body = ent->IsType( idAFAttachment::Type ) ? static_cast<idAFAttachment *>( ent )->GetBody() : NULL;
		if ( !body || !body->IsType( idAnimatedEntity::Type ) ) {
			return;
		}
		ent = static_cast<idAnimatedEntity *>( body );
		if ( !CanTear( ent ) || !FindExit( ent, start, dir, joint, point ) ) {
			return;
		}
	}
	if ( IsCutOff( ent, joint ) || !JointFrame( ent, joint, origin, axis ) ) {
		return;
	}
	tearHit_t hit;
	hit.Init( ent, joint );
	hit.localOrigin = ( point - origin ) * axis.Transpose();
	hit.localDir = dir * axis.Transpose();
	hit.origin = point;
	hit.damage = 1.0f;
	hit.bullet = true;
	// not wider than a hand or a foot can take
	hit.outlet = Min( size * Max( g_tearExit.GetFloat() * GoreLevel().exit, 1.3f ), Max( ( point - start ).Length() * 0.35f, size * 1.3f ) );
	hits.Append( hit );
}

/*
====================
idTearManager::WoundOrigin
====================
*/
bool idTearManager::WoundOrigin( idEntity *ent, jointHandle_t joint, const idVec3 &local, idVec3 &origin ) const {
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) ) {
		return false;
	}
	idAnimatedEntity *body = static_cast<idAnimatedEntity *>( ent );
	idVec3 jointOrigin;
	idMat3 axis;
	if ( IsCutOff( body, joint ) || !body->GetJointWorldTransform( joint, gameLocal.time, jointOrigin, axis ) ) {
		return false;
	}
	origin = jointOrigin + local * axis;
	return true;
}

/*
====================
idTearManager::SlidePoint
====================
*/
bool idTearManager::SlidePoint( const idEntity *self, const idVec3 &from, idVec3 &to, float radius, float slide, trace_t &hit ) {
	idBounds box( vec3_origin );
	box.ExpandSelf( radius );
	gameLocal.clip.TraceBounds( hit, from, to, box, CONTENTS_SOLID, self );
	if ( hit.fraction >= 1.0f ) {
		return false;
	}
	idVec3 rest = to - hit.endpos;
	rest -= hit.c.normal * ( rest * hit.c.normal );
	rest *= slide;
	to = hit.endpos;
	if ( rest.LengthSqr() > Square( 0.02f ) ) {
		trace_t trace;
		gameLocal.clip.TraceBounds( trace, hit.endpos, hit.endpos + rest, box, CONTENTS_SOLID, self );
		to = trace.endpos;
	}
	return true;
}

/*
====================
idTearManager::TurnMatrix

	idRotation turns the other way, and in degrees.
====================
*/
idMat3 idTearManager::TurnMatrix( const idVec3 &axis, float angle ) {
	return idRotation( vec3_origin, axis, -RAD2DEG( angle ) ).ToMat3();
}

/*
====================
idTearManager::Test
====================
*/
void idTearManager::Test( idEntity *target, float amount, const char *jointName, const char *damageDefName ) {
	kind = amount == -1.0f ? WOUND_SHOTGUN : testKind;
	idVec3 start, end;
	idAnimatedEntity *body = target && target->IsType( idAnimatedEntity::Type ) ? static_cast<idAnimatedEntity *>( target ) : NULL;
	const jointHandle_t joint = body ? body->GetAnimator()->GetJointHandle( jointName ) : INVALID_JOINT;
	idVec3 farEnd;
	idMat3 axis;
	if ( joint != INVALID_JOINT && body->GetJointWorldTransform( joint, gameLocal.time, end, axis ) &&
		body->GetJointWorldTransform( body->GetAnimator()->GetFirstChild( joint ), gameLocal.time, farEnd, axis ) ) {
		// the middle of that bone, from the front
		end = ( end + farEnd ) * 0.5f;
		start = end + target->GetRenderEntity()->axis[0] * 64.0f;
		end += end - start;
	} else if ( target ) {
		// from a random side at a random height
		const idBounds &bounds = target->GetPhysics()->GetAbsBounds();
		const float angle = gameLocal.random.RandomFloat() * idMath::TWO_PI;
		end = bounds.GetCenter();
		end.z = bounds[0].z + ( bounds[1].z - bounds[0].z ) * gameLocal.random.RandomFloat();
		start = end + idVec3( idMath::Cos( angle ), idMath::Sin( angle ), 0.2f ) * 96.0f;
		end += end - start;
	} else {
		idPlayer *player = gameLocal.GetLocalPlayer();
		start = player->GetEyePosition();
		end = start + player->viewAxis[0] * 4096.0f;
		trace_t tr;
		gameLocal.clip.TracePoint( tr, start, end, MASK_SHOT_RENDERMODEL, player );
		target = gameLocal.entities[ tr.c.entityNum ];
	}
	tearHit_t hit;
	if ( !target || !target->IsType( idAnimatedEntity::Type ) || !CanTear( static_cast<idAnimatedEntity *>( target ) ) ||
		!TraceHit( static_cast<idAnimatedEntity *>( target ), start, end, hit ) ) {
		gameLocal.Printf( "tearTest: nothing to tear there (%s)\n", target ? target->name.c_str() : "no entity" );
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	// exactly what this weapon does, health included
	const idDeclEntityDef *weapon = damageDefName[0] ? gameLocal.FindEntityDef( damageDefName, false ) : NULL;
	if ( weapon ) {
		idPlayer *player = gameLocal.GetLocalPlayer();
		const idMat3 view = ( end - start ).ToAngles().ToMat3();
		if ( weapon->dict.FindKey( "radius" ) ) {
			idVec3 origin;
			idMat3 frame;
			JointFrame( ent, hit.joint, origin, frame );
			gameLocal.RadiusDamage( origin + hit.localOrigin * frame - view[0] * 4.0f, player, player, player, NULL, damageDefName );
			return;
		}
		const int shots = IsShotgun( weapon->dict ) ? ( BlowsApart( &weapon->dict ) ? 20 : 13 ) : Max( (int)amount, 1 );
		for ( int i = 0; i < shots; i++ ) {
			const float spread = idMath::Sin( DEG2RAD( IsShotgun( weapon->dict ) ? 11.0f : 3.0f ) * gameLocal.random.RandomFloat() ), turn = gameLocal.random.RandomFloat() * idMath::TWO_PI;
			const idVec3 dir = view[0] + ( view[1] * idMath::Cos( turn ) + view[2] * idMath::Sin( turn ) ) * spread;
			if ( TraceHit( ent, start, start + dir * 1024.0f, hit ) ) {
				ent->Damage( player, player, view[0], damageDefName, 1.0f, hit.joint );
				if ( ent->IsType( idAFAttachment::Type ) ) {
					Hit( ent, hit.joint, hit.localOrigin, hit.localDir, weapon->dict );		// as HitAttachment does
				} else {
					ent->AddLocalDamageEffect( hit.joint, hit.localOrigin, -hit.localDir, hit.localDir, weapon, declManager->FindMaterial( "_default" ) );
				}
			}
		}
		gameLocal.Printf( "tearTest: %s, '%s' has %d health\n", damageDefName, ent->name.c_str(), ent->health );
		return;
	}
	const idDict *bullet = amount >= 5.0f ? gameLocal.FindEntityDefDict( "damage_bullet_machinegun", false ) : NULL;
	if ( bullet ) {
		// a real hit with that much damage: what the monster does about it
		idVec3 dir = end - start;
		dir.Normalize();
		ent->Damage( gameLocal.GetLocalPlayer(), gameLocal.GetLocalPlayer(), dir, "damage_bullet_machinegun", amount / Max( bullet->GetFloat( "damage", "1" ), 1.0f ), hit.joint );
		ent->AddLocalDamageEffect( hit.joint, hit.localOrigin, -hit.localDir, hit.localDir, gameLocal.FindEntityDef( "damage_bullet_machinegun" ), declManager->FindMaterial( "_default" ) );
		return;
	}
	if ( amount == -2.0f ) {
		Saw( ent, hit, gameLocal.GetLocalPlayer()->firstPersonViewAxis[0], 20.0f, false, NULL );
		return;
	}
	if ( amount < 0.0f ) {
		// the 13 pellets of the shotgun, without what they do to the health
		const idMat3 view = ( end - start ).ToAngles().ToMat3();
		for ( int i = 0; i < 13; i++ ) {
			const float spread = idMath::Sin( DEG2RAD( 11.0f ) * gameLocal.random.RandomFloat() ), turn = gameLocal.random.RandomFloat() * idMath::TWO_PI;
			const idVec3 dir = view[0] + ( view[1] * idMath::Cos( turn ) + view[2] * idMath::Sin( turn ) ) * spread;
			if ( TraceHit( ent, start, start + dir * 1024.0f, hit ) ) {
				hit.damage = hit.raw = 14.0f;
				hit.pellets = 1;
				Add( ent, hit );
			}
		}
		return;
	}
	hit.damage = amount >= 2.0f ? BoneStrength( ent ) * amount * 0.5f : Strength( ent ) * amount;
	hit.raw = hit.damage;
	Add( ent, hit );
}

/*
====================
idTearManager::Add

	Hits that arrive close together in the same frame are one, and so are the pellets of one shotgun blast that hit the
	same part of the body.
====================
*/
void idTearManager::Add( idAnimatedEntity *ent, const tearHit_t &newHit ) {
	tearHit_t hit = newHit;
	idVec3 origin;
	idMat3 axis;
	if ( !JointFrame( ent, hit.joint, origin, axis ) ) {
		return;
	}
	hit.origin = origin + hit.localOrigin * axis;
	if ( hit.pellets > 0 ) {
		hit.numPoints = 1;
		hit.points[0].Zero();
	}

	for ( int i = 0; i < hits.Num(); i++ ) {
		tearHit_t &other = hits[i];
		const bool blast = hit.pellets > 0 && other.pellets > 0;
		if ( other.ent.GetEntity() != ent || other.limb != INVALID_JOINT || other.exitJoint != INVALID_JOINT || other.forced || hit.forced || other.bullet || hit.bullet || other.fleshOnly != hit.fleshOnly ||
			( other.pellets > 0 ) != ( hit.pellets > 0 ) || hit.time - other.time > ( blast ? BLAST_TIME : 0 ) || !JointFrame( ent, other.joint, origin, axis ) ) {
			continue;
		}
		// the body may have moved on since
		const idVec3 at = origin + other.localOrigin * axis;
		const float dist = ( at - hit.origin ).Length();
		if ( dist > ( blast ? BLAST_SIZE : 12.0f ) || ( blast && Zone( ent, other.joint ) != Zone( ent, hit.joint ) ) ) {
			continue;
		}
		idVec3 hitOrigin;
		idMat3 hitAxis;
		JointFrame( ent, hit.joint, hitOrigin, hitAxis );
		other.damage += hit.damage;
		other.raw += hit.raw;
		other.pellets += hit.pellets;
		const float share = hit.damage / other.damage;
		const idVec3 shift = at - ( at + ( hit.origin - at ) * share );
		for ( int p = 0; p < other.numPoints; p++ ) {
			other.points[p] += shift;
		}
		if ( hit.pellets > 0 && other.numPoints < MAX_BLAST_POINTS ) {
			other.points[other.numPoints++] = hit.origin - at + shift;
		}
		other.origin = at + ( hit.origin - at ) * share;
		other.spread = Max( other.spread, dist * ( 1.0f - share ) );
		other.localOrigin = ( other.origin - origin ) * axis.Transpose();
		idVec3 dir = other.localDir * axis * ( 1.0f - share ) + hit.localDir * hitAxis * share;
		dir.Normalize();
		other.localDir = dir * axis.Transpose();
		return;
	}
	if ( hits.Num() < MAX_QUEUED ) {
		hits.Append( hit );
	}
}

/*
====================
idTearManager::Body
====================
*/
idTearManager::tearBody_t &idTearManager::Body( idEntity *ent ) {
	for ( int i = bodies.Num() - 1; i >= 0; i-- ) {
		if ( !bodies[i].ent.IsValid() ) {
			bodies.RemoveIndex( i );
		}
	}
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( bodies[i].ent.GetEntity() == ent ) {
			return bodies[i];
		}
	}
	tearBody_t &body = bodies.Alloc();
	body.ent = ent;
	body.attacker = NULL;
	body.shredTime = -1;
	body.bulletTime = 0;
	body.areas.Clear();
	body.flaps.Clear();
	memset( &body.blade, 0, sizeof( body.blade ) );
	body.opened = false;
	body.path.Clear();
	return body;
}

/*
====================
idTearManager::Area

	The area that is hit: the nearest one close enough, or a new one around this hit.
====================
*/
idTearManager::tearArea_t &idTearManager::Area( idAnimatedEntity *ent, const tearHit_t &hit, float radius ) {
	idList<tearArea_t> &areas = Body( ent ).areas;
	idVec3 origin, at = hit.origin;
	idMat3 axis;
	if ( JointFrame( ent, hit.joint, origin, axis ) ) {
		at = origin + hit.localOrigin * axis;
	}
	int best = -1;
	float bestDist = Square( radius * 1.3f );
	for ( int i = 0; i < areas.Num(); i++ ) {
		if ( JointFrame( ent, areas[i].joint, origin, axis ) ) {
			const float dist = ( origin + areas[i].localOrigin * axis - at ).LengthSqr();
			if ( dist < bestDist ) {
				bestDist = dist;
				best = i;
			}
		}
	}
	if ( best >= 0 ) {
		return areas[best];
	}
	tearArea_t &area = areas.Alloc();
	area.joint = hit.joint;
	area.localOrigin = hit.localOrigin;
	area.damage = 0.0f;
	area.raw = 0.0f;
	area.tears = 0;
	area.bone = false;
	area.through = false;
	return area;
}

/*
====================
idTearManager::Think

	A hit goes through up to three steps, each a job of the engine's carving thread ( renderer/ModelCarve.h ): the flesh,
	finding the place where a limb comes off, and the split. Only one job per body at a time, because each needs the
	model the one before it made.
====================
*/
void idTearManager::Think( void ) {
	if ( !gameLocal.newTic60 ) {
		return;
	}
	if ( bodies.Num() > 0 || strokeFrames > 0 ) {
		ThinkBlades();
	}
	MoveJaws();
	watchers.Think();
	if ( hits.Num() == 0 && tasks.Num() == 0 && links.Num() == 0 ) {
		return;
	}
	const std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
	// the renderer has to take every new model in: at least one per frame, more only while there is time
	for ( int i = 0; i < tasks.Num(); ) {
		if ( !FinishTask( i ) ) {
			i++;
		} else if ( std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - startTime ).count() > THINK_MSEC ) {
			break;
		}
	}
	bool started = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - startTime ).count() > THINK_MSEC;
	StartLinks();
	for ( int i = 0; i < hits.Num() && !started && tasks.Num() < MAX_TASKS; ) {
		const idEntity *ent = hits[i].ent.GetEntity();
		// a blast is complete when its last pellets are there
		if ( ent && ( FindTask( ent ) >= 0 || MustWait( hits[i] ) ) ) {
			i++;
			continue;
		}
		const tearHit_t hit = hits[i];
		hits.RemoveIndex( i );
		kind = hit.kind;
		if ( hit.limb != INVALID_JOINT ) {
			ProcessBurst( hit );
		} else if ( hit.exitJoint != INVALID_JOINT ) {
			ProcessThrough( hit );
		} else if ( hit.bullet ) {
			ProcessBullets( hit );
		} else {
			Process( hit );
		}
		// most hits only add up
		started = ent && FindTask( ent ) >= 0;
	}
	const float msec = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - startTime ).count();
	if ( g_tearDebug.GetBool() && msec > 0.05f ) {
		gameLocal.Printf( "tear: %.2f ms in this frame, %d ms\n", msec, gameLocal.time );
	}
}

/*
====================
idTearManager::FindTask
====================
*/
int idTearManager::FindTask( const idEntity *ent ) const {
	for ( int i = 0; i < tasks.Num(); i++ ) {
		if ( tasks[i].hit.ent.GetEntity() == ent ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idTearManager::CancelTasks

	Ent NULL = all of them
====================
*/
void idTearManager::CancelTasks( const idEntity *ent ) {
	for ( int i = tasks.Num() - 1; i >= 0; i-- ) {
		if ( !ent || tasks[i].hit.ent.GetEntity() == ent ) {
			Carver()->Cancel( tasks[i].job );
			tasks.RemoveIndex( i );
		}
	}
}

/*
====================
idTearManager::StartTask
====================
*/
bool idTearManager::StartTask( idAnimatedEntity *ent, tearTask_t &task, const carveJob_t &job ) {
	task.model = ent->GetRenderEntity()->hModel;
	task.job = Carver()->Start( task.model, job, g_tearThread.GetBool() );
	if ( !task.job ) {
		return false;
	}
	tasks.Append( task );
	if ( !g_tearThread.GetBool() ) {
		FinishTask( tasks.Num() - 1 );		// starts the next step itself
	}
	return true;
}

/*
====================
idTearManager::FinishTask

	false = still in work. A task that has another step is replaced by a new one at the end of the list.
====================
*/
bool idTearManager::FinishTask( int index ) {
	tearTask_t task = tasks[index];
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( task.hit.ent.GetEntity() );
	if ( !ent || ent->IsHidden() || ent->GetRenderEntity()->hModel != task.model ) {
		Carver()->Cancel( task.job );
		tasks.RemoveIndex( index );
		return true;
	}
	carveResult_t result;
	if ( !Carver()->Finish( task.job, task.model, result ) ) {
		return false;
	}
	tasks.RemoveIndex( index );
	kind = task.hit.kind;

	if ( task.step == STEP_TEAR ) {
		FinishTear( ent, task, result );
		return true;
	}
	if ( task.step == STEP_SLASH || task.step == STEP_LINK ) {
		FinishSlash( ent, task, result );
		return true;
	}
	idCarvedPiece *part = Split( static_cast<idAFEntity_Base *>( ent ), task.cut, task.dir, task.push, task.slit, result );
	if ( part && task.hit.more > 0 ) {
		// a strong hit doesn't stop at the gap: what came off bursts as well
		const idVec3 from = part->GetPhysics()->GetAbsBounds().GetCenter() - task.dir * 40.0f;
		TearFlesh( part, from, 1, Strength( part ) * 1.5f );
		BurstLimbs( part, from, task.hit.more, task.hit.raw, 5.0f );
	}
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: split of '%s' %s, %.1f ms on the thread\n", ent->name.c_str(), part ? "done" : "failed", result.msec );
	}
	return true;
}

/*
====================
idTearManager::FinishTear
====================
*/
void idTearManager::FinishTear( idAnimatedEntity *ent, tearTask_t &task, carveResult_t &result ) {
	const carveHalf_t &hole = result.halves[0];
	idRenderModel *piece = result.halves[1].model;
	const renderEntity_t *re = ent->GetRenderEntity();
	task.dir = task.hit.localDir * re->joints[task.hit.joint].ToMat3() * re->axis;
	task.push = ThrowSpeed( task.hit.raw );
	if ( hole.model ) {
		idList<carveOp_t> ops;
		ReadOps( ent->spawnArgs, ops );
		if ( result.tore ) {
			task.op.hole = result.tearHole;
		} else if ( task.onlyPits ) {
			task.op.hole = result.firstPit;
		}
		AddOp( ent->spawnArgs, task.op );
		for ( int p = 0; p < task.numPits; p++ ) {
			carveOp_t pit = task.op;
			pit.hole = result.pitHoles[p];
			if ( result.pits & ( 1 << p ) ) {
				AddOp( ent->spawnArgs, pit );
			}
		}
		if ( task.off ) {
			Guts( ent, task.hit.joint, task.dir );
		}
		SetModel( ent, hole.model );
		// a bullet drew its blood when it hit
		if ( !task.hit.bullet ) {
			Bleed( ent, hole.openings, hole.numOpenings, FlowOf( task.op.hole.look ) );
		}
		idVec3 origin;
		idMat3 axis;
		if ( task.off && JointFrame( ent, task.hit.joint, origin, axis ) ) {
			Organs( ent, task.hit.joint, origin + task.hit.localOrigin * axis, task.dir, task.radius );
		}
		if ( result.tore && piece ) {
			const bool burst = task.hit.limb != INVALID_JOINT;
			idTornFlesh *torn;
			if ( result.tetra ) {
				torn = idTetFlesh::CreateTetra( ent, piece, result.tets, result.tearHole, ops, task.hit.joint, task.dir, task.off, task.force, burst, task.hit.kind );
			} else {
				torn = idTornFlesh::Create( ent, piece, result.soft, result.tearHole, ops, task.hit.joint, task.dir, task.off, task.force, burst, task.hit.kind );
			}
			piece = NULL;
			if ( torn && task.off ) {
				Dangle( ent, torn, task, result );
			}
		}
	}
	if ( piece ) {
		Carver()->Free( piece );
	}
	if ( g_tearDebug.GetBool() ) {
		const bool cells = result.tore && !result.tetra;
		if ( result.tore && result.tetra ) {
			gameLocal.Printf( "tear: %d tetrahedra, %d grains, %d joints\n", result.tets.numTets, result.tets.numGrains, result.tets.NumJoints() );
		}
		gameLocal.Printf( "tear: %s in '%s' at %s, radius %.1f, %d x %d cells%s; %.1f ms on the thread\n", !hole.model ? "nothing" : !result.tore ? "plain hole" : task.hit.limb != INVALID_JOINT ? "burst" : task.off ? "torn off" : "loose",
			ent->name.c_str(), ent->animator.GetJointName( BaseJoint( ent, task.hit.joint ) ), task.radius, cells ? result.soft.num[0] : 0, cells ? result.soft.num[1] : 0,
			result.haveCut ? ", in two" : "", result.msec );
	}
	if ( task.hit.rend && !result.haveCut ) {
		// next to nothing would be left above or below it: at a bone then
		const jointHandle_t limb = task.hit.limb;
		task.hit.rend = false;
		Burst( ent, limb, task.dir, task.hit.raw, task.hit.spread, &task.hit, task.hit.more );
	} else if ( result.haveCut ) {
		task.slit = -1;
		StartSplit( static_cast<idAFEntity_Base *>( ent ), task, result.cut );
	} else if ( hole.model && task.hit.limb != INVALID_JOINT ) {
		LimbGone( static_cast<idAFEntity_Base *>( ent ), result.cut.child, task.dir );
	}
}

/*
====================
idTearManager::InitTearTask

	  a tear with one round cut, the caller shapes the hole
====================
*/
void idTearManager::InitTearTask( tearTask_t &task, const tearHit_t &hit, float radius, bool off, float force ) {
	task.step = STEP_TEAR;
	task.hit = hit;
	task.radius = radius;
	task.off = off;
	task.force = force;
	carveOp_t &op = task.op;
	op.split = false;
	op.slash = false;
	op.keepFar = false;
	op.fallback = 0;
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	op.cut = carveCut_t();
	op.hole.seed = gameLocal.random.RandomInt( 30000 );
}

/*
====================
idTearManager::Process
====================
*/
void idTearManager::Process( const tearHit_t &newHit ) {
	tearHit_t hit = newHit;
	idEntity *target = hit.ent.GetEntity();
	if ( !target || !target->IsType( idAnimatedEntity::Type ) ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	if ( !CanTear( ent ) || IsCutOff( ent, hit.joint ) ) {
		return;
	}
	// what the super shotgun killed, or hits when it is dead already. Most of the pellets have to be in it.
	if ( hit.apart && hit.pellets >= APART_PELLETS && !IsLiving( ent ) ) {
		idVec3 at;
		idMat3 frame;
		JointFrame( ent, hit.joint, at, frame );
		BlowApart( ent, hit.localDir * frame, hit.raw, idDict() );
		return;
	}
	const bool blast = hit.pellets > 1;
	const bool shaped = hit.pellets > 0 && g_tearPellets.GetInteger() >= 0;
	idList<idVec3> strays;
	float punch = 0.0f;			// 1 = all the pellets in one place
	if ( blast ) {
		// full strength from 5 pellets in one place on: from farther away they spread and tear less by themselves
		hit.damage *= 1.0f + ( g_tearShotgun.GetFloat() - 1.0f ) * GoreLevel().boost * Min( ( hit.pellets - 1 ) * 0.25f, 1.0f );
		if ( shaped ) {
			punch = FitPellets( ent, hit, strays );
		}
		// the middle between the pellets is somewhere above or below the skin
		idVec3 at;
		idMat3 frame;
		tearHit_t skin;
		JointFrame( ent, hit.joint, at, frame );
		at += hit.localOrigin * frame;
		const idVec3 dir = hit.localDir * frame;
		if ( TraceHit( ent, at - dir * 24.0f, at + dir * 24.0f, skin ) && Zone( ent, skin.joint ) == Zone( ent, hit.joint ) ) {
			hit.joint = skin.joint;
			hit.localOrigin = skin.localOrigin;
			hit.localDir = skin.localDir;
		}
	}
	// a shot that does more than it takes tears more out
	const float strength = Strength( ent );
	float radius = idMath::ClampFloat( 4.0f, 10.0f, 1.5f * idMath::Pow( Max( strength, Min( hit.damage, 4.0f * strength ) ), 1.0f / 3.0f ) ) * HoleSize();
	tearArea_t &area = Area( ent, hit, idMath::ClampFloat( 4.0f, 10.0f, 1.5f * idMath::Pow( strength, 1.0f / 3.0f ) ) * HoleSize() );
	if ( shaped ) {
		radius = Min( idMath::ClampFloat( 4.0f, 10.0f, 1.5f * idMath::Pow( strength, 1.0f / 3.0f ) ) * ( 0.75f + 1.25f * punch ), 13.0f ) * HoleSize();
	} else if ( blast ) {
		radius = Max( radius, Min( hit.spread, 12.0f ) * HoleSize() );
	}
	if ( hit.burst ) {
		// the way out is bigger than the way in
		radius = Max( radius * 1.35f, Min( hit.spread * 1.3f, 15.0f * HoleSize() ) );
	}
	area.damage += hit.damage;
	area.raw += hit.raw;
	if ( hit.forced ) {
		area.damage = Max( area.damage, strength * ( area.tears + 1 ) );
	}
	const float level = area.damage / strength;
	const bool off = level >= 1.0f;
	HurtJaw( ent, hit, level );

	idVec3 origin;
	idMat3 axis;
	JointFrame( ent, hit.joint, origin, axis );
	const idVec3 point = origin + hit.localOrigin * axis;
	const idVec3 worldDir = hit.localDir * axis;
	const float force = idMath::ClampFloat( 0.8f, blast || hit.burst ? 2.6f : 1.8f, hit.damage / strength );
	bool ripped = false;
	for ( int i = 0; i < flesh.Num(); i++ ) {
		idTornFlesh *piece = flesh[i].GetEntity();
		if ( piece && piece->HangsOn( ent ) && piece->IsNear( point ) ) {
			if ( off ) {
				piece->Rip( worldDir, force );
				ripped = true;
			} else {
				piece->Shake( worldDir );
			}
		}
	}
	if ( ripped ) {
		Guts( ent, hit.joint, worldDir );
		Organs( ent, hit.joint, point, worldDir, radius );
	}

	// the bone. A separate head comes off the neck of its body.
	jointHandle_t limb = INVALID_JOINT;
	idAnimatedEntity *owner = ent;
	const int zone = Zone( ent, hit.joint );
	const bool living = IsLiving( ent );
	const bool strong = hit.damage >= strength * THROUGH_SHARE * GoreLevel().through && !hit.forced && !hit.fleshOnly;
	// What kills when it comes off takes what the weapon really does, or a shotgun would behead the big ones at once.
	float boneDamage = living && zone != ZONE_ARM ? area.raw : area.damage;
	// Next to a hole that goes through, only strips hold the body together: everything the torso took counts then, not
	// just this spot. Otherwise shots along the edge of the hole would leave it standing on a strip of skin for ever.
	idList<tearArea_t> &areas = Body( ent ).areas;
	bool hollow = false;
	int numThrough = 0;
	float torsoDamage = 0.0f;
	for ( int i = 0; zone == ZONE_BODY && i < areas.Num(); i++ ) {
		if ( !areas[i].bone && Zone( ent, areas[i].joint ) == ZONE_BODY ) {
			hollow |= areas[i].through;
			numThrough += areas[i].through;
			torsoDamage += living ? areas[i].raw : areas[i].damage;
		}
	}
	if ( shaped && !area.through && numThrough < MAX_THROUGH ) {
		hollow = false;			// every blast in a new place makes a new hole before the body gives way
	}
	if ( hollow ) {
		boneDamage = Max( boneDamage, torsoDamage );
	}
	const float boneStrength = BoneStrength( ent ) * ( living && zone == ZONE_BODY ? ( hollow ? HOLLOW_TOUGHNESS : TORSO_TOUGHNESS ) : 1.0f ) * ( zone == ZONE_BODY ? GoreLevel().through : 1.0f );
	const bool breaks = !area.bone && g_tearBone.GetFloat() > 0.0f && boneDamage >= boneStrength && !hit.forced && !hit.fleshOnly;
	// a blast into the chest or belly makes a hole right through first; more of them tear the body in half
	const bool through = strong && !hollow && !area.through && ( zone == ZONE_BODY || !breaks ) && GoThrough( ent, hit, radius, shaped ? 0.22f + 0.2f * punch : 0.38f );
	area.through |= through;
	if ( blast && g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: blast of %d pellets at %s of '%s': %.0f damage tears like %.0f, flesh %.0f, bone %.0f of %.0f%s\n", hit.pellets, ent->animator.GetJointName( BaseJoint( ent, hit.joint ) ),
			ent->name.c_str(), hit.raw, hit.damage, strength, boneDamage, boneStrength, through ? ", goes through" : "" );
	}
	if ( breaks && !through ) {
		area.bone = true;
		for ( int i = 0; hollow && i < areas.Num(); i++ ) {
			areas[i].bone |= Zone( ent, areas[i].joint ) == ZONE_BODY;		// used up by this break
		}
		jointHandle_t joint = BaseJoint( ent, hit.joint );
		if ( ent->IsType( idAFAttachment::Type ) ) {
			idAFAttachment *head = static_cast<idAFAttachment *>( ent );
			if ( head->GetBody() && head->GetBody()->IsType( idAnimatedEntity::Type ) ) {
				owner = static_cast<idAnimatedEntity *>( head->GetBody() );
				joint = head->attachJoint;
			}
		}
		limb = LimbAbove( owner, joint );
		// a blast into the chest or belly tears the body in half, it doesn't just take the shoulder beside it off
		byte spine[MAX_CARVE_JOINTS];
		if ( zone == ZONE_BODY && ( strong || hollow ) && owner->IsType( idActor::Type ) && MayCut( owner, spine ) && SpineOnly( owner, spine ) ) {
			const int *parents = owner->animator.ModelDef()->JointParents();
			int j = joint;
			while ( j > 0 && !spine[j] ) {
				j = parents[j];
			}
			for ( int i = 1; j <= 0 && i < owner->animator.ModelDef()->NumJoints(); i++ ) {
				if ( spine[i] ) {
					j = i;		// parents come first: the lowest one, for the hips
				}
			}
			limb = (jointHandle_t)j;
		}
	}

	if ( limb != INVALID_JOINT ) {
		// the part that comes off only goes to pieces as well when a shotgun or a rocket did it
		const int more = !strong || ( !hit.apart && hit.pellets == 0 ) ? 0 : hit.damage < strength * 4.0f ? 1 : 2;
		tearHit_t at = hit;
		if ( owner != ent ) {
			at.joint = static_cast<idAFAttachment *>( ent )->attachJoint;
			at.localOrigin.Zero();
		}
		at.aside = shaped;
		at.rend = zone == ZONE_BODY && ( strong || hollow ) && g_tearPellets.GetInteger() >= 0 && owner->IsType( idActor::Type );
		Burst( owner, limb, worldDir, hit.raw, radius, &at, more );
		if ( owner == ent ) {
			return;		// takes the flesh here with it
		}
		if ( more ) {
			TearFlesh( ent, point - worldDir * 40.0f, more, strength * 1.5f );
		}
	}

	const idMaterial *material = FleshMaterial( ent->spawnArgs );
	const float needed = area.tears == 0 ? LOOSE_SHARE : area.tears + 1.0f;
	const bool tears = !( ripped && !blast ) && level >= needed;
	if ( ent->spawnArgs.GetInt( "carve_num" ) >= MAX_HOLES || !material ) {
		return;
	}
	tearTask_t task;
	if ( shaped && hit.raw >= strength * 0.08f * hit.pellets ) {
		if ( !tears ) {
			strays.Insert( point, 0 );		// too little to tear anything off, but it leaves its mark
		}
		task.numPits = PelletHoles( ent, hit, strays, task.pits );
	}
	if ( !tears && task.numPits == 0 ) {
		return;
	}
	if ( tears ) {
		area.tears = Max( area.tears + 1, (int)level );
	}

	// from the joint the shot hit into the bind pose
	idVec3 bindOrigin;
	idMat3 bindAxis;
	Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.joint, bindOrigin, bindAxis );
	idVec3 dir = hit.localDir * bindAxis;
	if ( dir.Normalize() < 0.1f ) {
		return;
	}
	InitTearTask( task, hit, radius, off && tears, force );
	carveOp_t &op = task.op;
	op.hole.noise = 0.2f;
	// flat and wide, the way skin and muscle come off
	op.hole.extents.Set( radius * 0.65f, radius * 1.1f, radius );
	op.hole.center = hit.localOrigin * bindAxis + bindOrigin + dir * ( op.hole.extents.x * 0.35f );
	op.hole.axis[0] = dir;
	idVec3 left, down;
	dir.NormalVectors( left, down );
	const float roll = gameLocal.random.RandomFloat() * idMath::TWO_PI;
	op.hole.axis[1] = left * idMath::Cos( roll ) + down * idMath::Sin( roll );
	op.hole.axis[2] = op.hole.axis[1].Cross( dir );
	memset( op.hole.lobe, 0, sizeof( op.hole.lobe ) );
	op.hole.rag = 0.0f;
	ShapeWound( ent, op.hole, hit.kind );
	if ( shaped && hit.numPoints > 2 ) {
		// it reaches as far to each side as the pellets do there
		const idMat3 toBind = axis.Transpose() * bindAxis;
		float sum = 0.0f;
		for ( int l = 0; l < CARVE_LOBES; l++ ) {
			const float turn = l * ( idMath::TWO_PI / CARVE_LOBES );
			const idVec3 out = op.hole.axis[1] * idMath::Cos( turn ) + op.hole.axis[2] * idMath::Sin( turn );
			float most = 0.0f;
			for ( int p = 0; p < hit.numPoints; p++ ) {
				most = Max( most, ( hit.points[p] * toBind ) * out );
			}
			op.hole.lobe[l] = most + 1.0f + gameLocal.random.RandomFloat();
			sum += op.hole.lobe[l];
		}
		for ( int l = 0; l < CARVE_LOBES; l++ ) {
			op.hole.lobe[l] = idMath::ClampFloat( 0.6f, 1.6f, op.hole.lobe[l] * CARVE_LOBES / sum );
		}
	}

	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	job.flesh = material;
	job.numOps = 1;
	if ( tears ) {
		job.tear = true;
		job.tetra = g_tearTetra.GetBool();
		job.tearHole = op.hole;
		job.tearDepth = shaped ? 0.37f + 0.18f * punch : 0.0f;
	} else {
		op.hole = task.pits[--task.numPits];
		task.onlyPits = job.onlyPits = true;
	}
	job.ops[0] = op;
	job.numPits = task.numPits;
	for ( int p = 0; p < task.numPits; p++ ) {
		job.pits[p] = task.pits[p];
	}
	StartTask( ent, task, job );
}

/*
====================
idTearManager::MustWait

	A blast is complete when its last pellets are there, and bullets are collected for a moment.
====================
*/
bool idTearManager::MustWait( const tearHit_t &hit ) {
	if ( hit.bullet ) {
		return gameLocal.time - Body( hit.ent.GetEntity() ).bulletTime < BULLET_TIME;
	}
	return hit.pellets > 0 && gameLocal.time - hit.time < BLAST_TIME;
}

/*
====================
idTearManager::ProcessBullets

	This bullet and all others that wait for the same body: one small deep hole each, all in one job. They don't count
	for the flesh or the bone around them, or a body full of holes would lose a limb to the next punch.
====================
*/
void idTearManager::ProcessBullets( const tearHit_t &first ) {
	idEntity *target = first.ent.GetEntity();
	if ( !target || !target->IsType( idAnimatedEntity::Type ) ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	idList<tearHit_t> shots;
	shots.Append( first );
	for ( int i = 0; i < hits.Num() && shots.Num() < MAX_CARVE_PITS; ) {
		if ( hits[i].bullet && hits[i].ent.GetEntity() == ent ) {
			shots.Append( hits[i] );
			hits.RemoveIndex( i );
		} else {
			i++;
		}
	}
	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	if ( !CanTear( ent ) || ( job.flesh = FleshMaterial( ent->spawnArgs ) ) == NULL ) {
		return;
	}
	idList<carveOp_t> ops;
	ReadOps( ent->spawnArgs, ops );
	tearTask_t task;
	for ( int i = 0; i < shots.Num(); i++ ) {
		const tearHit_t &hit = shots[i];
		idVec3 origin, bindOrigin;
		idMat3 axis, bindAxis;
		if ( IsCutOff( ent, hit.joint ) || !JointFrame( ent, hit.joint, origin, axis ) ) {
			continue;
		}
		if ( hit.outlet <= 0.0f ) {
			HurtJaw( ent, hit, hit.damage / Strength( ent ) );
		}
		for ( int f = 0; f < flesh.Num() && hit.outlet <= 0.0f; f++ ) {
			idTornFlesh *piece = flesh[f].GetEntity();
			if ( piece && piece->HangsOn( ent ) && piece->IsNear( origin + hit.localOrigin * axis ) ) {
				piece->Shake( hit.localDir * axis );
			}
		}
		// the last ones are for where bullets go in: that has to show
		if ( ops.Num() + task.numPits >= ( hit.outlet > 0.0f ? MAX_PELLET_HOLES - 8 : MAX_PELLET_HOLES ) ) {
			continue;		// the rest of the room is for what tears
		}
		Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.joint, bindOrigin, bindAxis );
		carveHole_t pit;
		memset( &pit, 0, sizeof( pit ) );
		const float size = ( hit.outlet > 0.0f ? hit.outlet : BulletSize( hit.damage ) ) * ( 0.9f + 0.2f * gameLocal.random.RandomFloat() );
		pit.axis[0] = hit.localDir * bindAxis;
		if ( hit.outlet > 0.0f ) {
			pit.axis[0] = -pit.axis[0];		// into the body from the far side
		}
		if ( pit.axis[0].Normalize() < 0.1f ) {
			continue;
		}
		pit.axis[0].NormalVectors( pit.axis[1], pit.axis[2] );
		pit.axis[2] = pit.axis[1].Cross( pit.axis[0] );
		pit.extents.Set( size * 2.5f, size, size );
		pit.center = bindOrigin + hit.localOrigin * bindAxis + pit.axis[0] * ( pit.extents.x * CARVE_PIT_DEPTH );
		pit.noise = 0.15f;
		if ( hit.outlet > 0.0f ) {
			// torn open from inside: shallow, and no two alike
			pit.extents.x = size * 1.1f;
			pit.center = bindOrigin + hit.localOrigin * bindAxis + pit.axis[0] * ( pit.extents.x * CARVE_PIT_DEPTH );
			pit.noise = 0.4f;
			for ( int l = 0; l < CARVE_LOBES; l++ ) {
				pit.lobe[l] = 0.7f + 0.65f * gameLocal.random.RandomFloat();
			}
		}
		pit.seed = gameLocal.random.RandomInt( 30000 );
		pit.look = LookOf( ent, hit.kind );
		// into a hole that is there already
		bool inside = false;
		for ( int o = 0; o < ops.Num() && !inside; o++ ) {
			const carveHole_t &old = ops[o].hole;
			inside = !ops[o].split && !ops[o].slash && ( old.center - pit.center ).LengthSqr() < Square( Min( old.extents.y, old.extents.z ) );
		}
		for ( int o = 0; o < task.numPits && !inside; o++ ) {
			inside = ( task.pits[o].center - pit.center ).LengthSqr() < Square( size );
		}
		if ( !inside ) {
			if ( task.numPits == 0 ) {
				task.hit = hit;
			}
			task.pits[task.numPits++] = pit;
		}
	}
	if ( task.numPits == 0 ) {
		return;
	}
	Body( ent ).bulletTime = gameLocal.time;
	task.step = STEP_TEAR;
	task.radius = task.pits[0].extents.y;
	task.off = false;
	task.force = 1.0f;
	carveOp_t &op = task.op;
	op.split = false;
	op.slash = false;
	op.keepFar = false;
	op.fallback = 0;
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	op.cut = carveCut_t();
	op.hole = task.pits[--task.numPits];
	task.onlyPits = job.onlyPits = true;
	job.numOps = 1;
	job.ops[0] = op;
	job.numPits = task.numPits;
	for ( int p = 0; p < task.numPits; p++ ) {
		job.pits[p] = task.pits[p];
	}
	StartTask( ent, task, job );
}

/*
====================
idTearManager::FitPellets

	Moves the hit to where most of the pellets are. The others become strays, world space. Returns how close together they all
	were: 1 = a full blast from point blank.
====================
*/
float idTearManager::FitPellets( idAnimatedEntity *ent, tearHit_t &hit, idList<idVec3> &strays ) {
	const float GROUP = 5.0f;
	idVec3 origin;
	idMat3 axis;
	if ( hit.numPoints < 2 || !JointFrame( ent, hit.joint, origin, axis ) ) {
		return 0.0f;
	}
	const idVec3 dir = hit.localDir * axis;
	const idVec3 at = origin + hit.localOrigin * axis;
	idVec3 flat[MAX_BLAST_POINTS];		// seen along the shot
	int best = 0, most = -1;
	for ( int i = 0; i < hit.numPoints; i++ ) {
		flat[i] = hit.points[i] - dir * ( hit.points[i] * dir );
	}
	for ( int i = 0; i < hit.numPoints; i++ ) {
		int num = 0;
		for ( int j = 0; j < hit.numPoints; j++ ) {
			num += ( flat[i] - flat[j] ).LengthSqr() < Square( GROUP );
		}
		if ( num > most ) {
			most = num;
			best = i;
		}
	}
	idVec3 middle( 0.0f, 0.0f, 0.0f );
	idVec3 group[MAX_BLAST_POINTS];
	int num = 0;
	for ( int i = 0; i < hit.numPoints; i++ ) {
		if ( ( flat[i] - flat[best] ).LengthSqr() < Square( GROUP ) ) {
			middle += hit.points[i];
			group[num++] = hit.points[i];
		} else {
			strays.Append( at + hit.points[i] );
		}
	}
	middle *= 1.0f / num;
	float spread = 0.0f;
	for ( int i = 0; i < num; i++ ) {
		group[i] -= middle;
		spread += ( group[i] - dir * ( group[i] * dir ) ).LengthSqr();
		hit.points[i] = group[i];
	}
	hit.numPoints = num;
	hit.spread = idMath::Sqrt( spread / num );
	hit.localOrigin = ( at + middle - origin ) * axis.Transpose();
	return Min( num / 11.0f, 1.0f ) / ( 1.0f + Square( hit.spread / 5.0f ) );
}

/*
====================
idTearManager::PelletHoles

	Small and deep, one for pellets that are next to each other. Returns how many.
====================
*/
int idTearManager::PelletHoles( idAnimatedEntity *ent, const tearHit_t &hit, const idList<idVec3> &strays, carveHole_t *pits ) {
	idVec3 origin;
	idMat3 axis;
	const int room = MAX_PELLET_HOLES - ent->spawnArgs.GetInt( "carve_num" );
	const int most = Min( Min( g_tearPellets.GetInteger(), MAX_CARVE_PITS ), room );
	if ( !JointFrame( ent, hit.joint, origin, axis ) ) {
		return 0;
	}
	const idVec3 dir = hit.localDir * axis;
	idList<idVec3> middle;
	idList<int> count;
	for ( int i = 0; i < strays.Num(); i++ ) {
		int found = -1;
		for ( int j = 0; j < middle.Num() && found < 0; j++ ) {
			found = ( middle[j] - strays[i] ).LengthSqr() < Square( 3.0f ) ? j : -1;
		}
		if ( found < 0 ) {
			middle.Append( strays[i] );
			count.Append( 1 );
		} else {
			count[found]++;
			middle[found] += ( strays[i] - middle[found] ) * ( 1.0f / count[found] );
		}
	}
	int num = 0;
	for ( int i = 0; i < middle.Num() && num < most; i++ ) {
		tearHit_t skin;
		if ( !TraceHit( ent, middle[i] - dir * 16.0f, middle[i] + dir * 16.0f, skin ) ) {
			continue;
		}
		idVec3 bindOrigin;
		idMat3 bindAxis;
		Carver()->BindPose( ent->GetRenderEntity()->hModel, skin.joint, bindOrigin, bindAxis );
		carveHole_t &pit = pits[num++];
		memset( &pit, 0, sizeof( pit ) );
		const float size = ( 0.9f + 0.45f * idMath::Sqrt( (float)count[i] ) + 0.3f * gameLocal.random.RandomFloat() ) * HoleSize();
		pit.axis[0] = skin.localDir * bindAxis;
		pit.axis[0].Normalize();
		pit.axis[0].NormalVectors( pit.axis[1], pit.axis[2] );
		pit.axis[2] = pit.axis[1].Cross( pit.axis[0] );
		pit.extents.Set( size * 1.5f, size * ( 0.9f + 0.4f * gameLocal.random.RandomFloat() ), size );
		pit.center = bindOrigin + skin.localOrigin * bindAxis + pit.axis[0] * ( pit.extents.x * CARVE_PIT_DEPTH );
		pit.noise = 0.3f;
		pit.seed = gameLocal.random.RandomInt( 30000 );
		pit.look = LookOf( ent, hit.kind );
		idVec3 out;
		idMat3 frame;
		if ( hit.damage > 0.0f && JointFrame( ent, skin.joint, out, frame ) ) {
			AddOutlet( ent, out + skin.localOrigin * frame, dir, size );
		}
	}
	return num;
}

/*
====================
idTearManager::GoThrough

	Looks for the skin on the far side along the shot. The flesh there bursts out and a tunnel joins both wounds, wider
	at the way out. Both are jobs that follow the one for the skin that was hit.
====================
*/
bool idTearManager::GoThrough( idAnimatedEntity *ent, const tearHit_t &hit, float radius, float share ) {
	idVec3 origin;
	idMat3 axis;
	if ( hits.Num() + 2 > MAX_QUEUED || !JointFrame( ent, hit.joint, origin, axis ) ) {
		return false;
	}
	const idVec3 start = origin + hit.localOrigin * axis;
	const idVec3 dir = hit.localDir * axis;
	const int zone = Zone( ent, hit.joint );
	tearHit_t exit;
	idVec3 end;
	float thick = 0.0f;
	// from outside back to the shot; from closer when an arm or a wing is in between
	for ( float dist = 96.0f; dist > 8.0f && thick <= 0.0f; dist *= 0.75f ) {
		if ( TraceHit( ent, start + dir * dist, start, exit ) && Zone( ent, exit.joint ) == zone && JointFrame( ent, exit.joint, origin, axis ) ) {
			end = origin + exit.localOrigin * axis;
			thick = ( end - start ) * dir;
		}
	}
	if ( thick < 3.0f ) {
		return false;
	}
	// not wider than what holds the body together on both sides of it
	float hole = radius * 0.9f;
	idVec3 side[2];
	dir.NormalVectors( side[0], side[1] );
	const idVec3 middle = ( start + end ) * 0.5f;
	for ( int i = 0; i < 2; i++ ) {
		tearHit_t a, b;
		idVec3 aOrigin, bOrigin;
		idMat3 aAxis, bAxis;
		if ( TraceHit( ent, middle + side[i] * 64.0f, middle, a ) && TraceHit( ent, middle - side[i] * 64.0f, middle, b ) &&
			JointFrame( ent, a.joint, aOrigin, aAxis ) && JointFrame( ent, b.joint, bOrigin, bAxis ) ) {
			const float width = ( aOrigin + a.localOrigin * aAxis - bOrigin - b.localOrigin * bAxis ).Length();
			hole = Min( hole, width * share );
		}
	}
	if ( hole < 1.0f ) {
		return false;
	}
	exit.damage = hit.damage;
	exit.forced = true;
	exit.burst = true;
	exit.spread = radius;
	Add( ent, exit );
	tearHit_t tunnel = hit;
	tunnel.pellets = 0;
	tunnel.forced = true;
	tunnel.spread = hole;
	tunnel.exitJoint = exit.joint;
	tunnel.exitOrigin = exit.localOrigin;
	hits.Append( tunnel );
	bloodFluid.Burst( ent, end, dir, 0.5f, 260.0f, 8.0f );
	return true;
}

/*
====================
idTearManager::ProcessThrough
====================
*/
void idTearManager::ProcessThrough( const tearHit_t &hit ) {
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( hit.ent.GetEntity() );
	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	if ( !ent || !CanTear( ent ) || IsCutOff( ent, hit.joint ) || IsCutOff( ent, hit.exitJoint ) || ent->spawnArgs.GetInt( "carve_num" ) >= MAX_HOLES ||
		( job.flesh = FleshMaterial( ent->spawnArgs ) ) == NULL ) {
		return;
	}
	idVec3 origin;
	idMat3 axis;
	Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.joint, origin, axis );
	const idVec3 start = origin + hit.localOrigin * axis;
	Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.exitJoint, origin, axis );
	const idVec3 end = origin + hit.exitOrigin * axis;
	idVec3 dir = end - start;
	const float thick = dir.Normalize();
	if ( thick < 2.0f ) {
		return;
	}
	tearTask_t task;
	InitTearTask( task, hit, hit.spread, true, 1.0f );
	carveOp_t &op = task.op;
	op.hole.noise = 0.15f;
	op.hole.look = LookOf( ent, hit.kind );
	// Its widest place is behind the middle, and both ends are well outside: about half as wide at the way in.
	op.hole.extents.Set( thick * 0.85f, hit.spread, hit.spread );
	op.hole.center = start + dir * ( thick * 0.7f );
	op.hole.axis[0] = dir;
	dir.NormalVectors( op.hole.axis[1], op.hole.axis[2] );
	op.hole.axis[2] = op.hole.axis[1].Cross( dir );
	memset( op.hole.lobe, 0, sizeof( op.hole.lobe ) );
	op.hole.rag = 0.0f;
	job.numOps = 1;
	job.ops[0] = op;
	StartTask( ent, task, job );
}

/*
====================
idTearManager::Bleed
====================
*/
void idTearManager::Bleed( idAnimatedEntity *ent, const carveOpening_t *openings, int numOpenings, float flow ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	for ( int i = 0; i < numOpenings; i++ ) {
		const carveOpening_t &o = openings[i];
		if ( o.radius < 0.5f || o.joint < 0 || o.joint >= re->numJoints ) {
			continue;
		}
		idVec3 bindOrigin;
		idMat3 bindAxis;
		Carver()->BindPose( re->hModel, o.joint, bindOrigin, bindAxis );
		const idMat3 axis = bindAxis.Transpose() * re->joints[o.joint].ToMat3() * re->axis;
		bloodWound_t wound;
		wound.ent = ent;
		wound.joint = (jointHandle_t)o.joint;
		wound.origin = re->origin + re->joints[o.joint].ToVec3() * re->axis + ( o.center - bindOrigin ) * axis;
		wound.dir = o.normal * axis;
		wound.radius = o.radius;
		wound.flow = idMath::ClampFloat( 1.0f, 10.0f, o.radius * o.radius * 0.2f ) * flow;
		wound.seconds = 4.0f + o.radius * 1.5f;
		bloodFluid.AddWound( wound );
	}
}

/*
===============================================================================

	Cutting a body in two

===============================================================================
*/

/*
====================
idTearManager::MaySplit

	Bones that lead to at least one body of the ragdoll can break. Ribs, fingers and helper joints can't: a part
	without a body of its own would have nothing to fall down with.
====================
*/
bool idTearManager::MaySplit( idAnimatedEntity *target ) {
	// "dismember" "0" in a def: nothing comes off this one
	if ( !target->IsType( idAFEntity_Base::Type ) || !target->spawnArgs.GetBool( "dismember", "1" ) ) {
		return false;
	}
	idAFEntity_Base *ent = static_cast<idAFEntity_Base *>( target );
	if ( !ent->af.IsLoaded() ) {
		return false;
	}
	idActor *actor = ent->IsType( idActor::Type ) ? static_cast<idActor *>( ent ) : NULL;
	if ( actor && actor->finalBoss ) {
		return false;
	}
	int pieces = 0;
	for ( idEntity *e = gameLocal.spawnedEntities.Next(); e != NULL; e = e->spawnNode.Next() ) {
		pieces += e->IsType( idCarvedPiece::Type );
	}
	if ( pieces >= MAX_LIMBS ) {
		return false;
	}

	const int numJoints = ent->animator.ModelDef()->NumJoints();
	return numJoints <= MAX_CARVE_JOINTS && ent->af.jointBody.Num() >= numJoints;
}

/*
====================
idTearManager::MayCut
====================
*/
bool idTearManager::MayCut( idAnimatedEntity *target, byte *canCut ) {
	memset( canCut, 0, MAX_CARVE_JOINTS );
	if ( !MaySplit( target ) ) {
		return false;
	}
	const idAF &af = static_cast<idAFEntity_Base *>( target )->af;
	const idDeclModelDef *modelDef = target->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		// never above the body the whole figure hangs on
		if ( af.jointMods[b].bodyId == 0 ) {
			continue;
		}
		for ( int j = af.jointMods[b].jointHandle; j > 0; j = parents[j] ) {
			canCut[j] = 1;
		}
	}
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		if ( af.jointMods[b].bodyId == 0 ) {
			for ( int j = af.jointMods[b].jointHandle; j >= 0; j = parents[j] ) {
				canCut[j] = 0;
			}
		}
	}
	bool any = false;
	for ( int j = 0; j < numJoints; j++ ) {
		any |= canCut[j] != 0;
	}
	return any;
}

/*
====================
idTearManager::LimbAbove

	The nearest place where the body can come apart above this joint
====================
*/
jointHandle_t idTearManager::LimbAbove( idAnimatedEntity *ent, jointHandle_t joint ) {
	byte canCut[MAX_CARVE_JOINTS];
	if ( !MayCut( ent, canCut ) || joint >= ent->animator.ModelDef()->NumJoints() ) {
		return INVALID_JOINT;
	}
	const int *parents = ent->animator.ModelDef()->JointParents();
	for ( int j = joint; j > 0; j = parents[j] ) {
		if ( canCut[j] ) {
			return (jointHandle_t)j;
		}
	}
	return INVALID_JOINT;
}

/*
====================
idTearManager::SpineOnly

	Leaves only the bones between the hips and the neck in canCut. False when there are none.
====================
*/
bool idTearManager::SpineOnly( idAnimatedEntity *ent, byte *canCut ) {
	const int numJoints = ent->animator.ModelDef()->NumJoints();
	const int *parents = ent->animator.ModelDef()->JointParents();
	byte spine[MAX_CARVE_JOINTS];
	memset( spine, 0, sizeof( spine ) );
	bool any = false;
	for ( int i = 0; i < numJoints && i < MAX_CARVE_JOINTS; i++ ) {
		if ( Zone( ent, (jointHandle_t)i ) != ZONE_HEAD ) {
			continue;
		}
		for ( int j = parents[i]; j > 0; j = parents[j] ) {
			spine[j] = canCut[j] && Zone( ent, (jointHandle_t)j ) == ZONE_BODY;
			any |= spine[j] != 0;
		}
	}
	if ( any ) {
		memcpy( canCut, spine, sizeof( spine ) );
	}
	return any;
}

/*
====================
idTearManager::ThrowSpeed

	A pistol drops a limb beside the body, a close shotgun blast or a rocket throws it across the room.
====================
*/
float idTearManager::ThrowSpeed( float raw ) {
	return ( 120.0f + 4.4f * idMath::ClampFloat( 0.0f, 180.0f, raw ) ) * g_tearThrow.GetFloat() * GoreLevel().speed;
}

/*
====================
idTearManager::Burst

	A piece of the limb that starts at this joint is blown out, at a hit or anywhere along it, and the rest comes off.
	dir in world space.
====================
*/
void idTearManager::Burst( idAnimatedEntity *ent, jointHandle_t limb, const idVec3 &dir, float raw, float radius, const tearHit_t *at, int more ) {
	if ( hits.Num() >= MAX_QUEUED ) {
		return;
	}
	tearHit_t hit;
	hit.Init( ent, limb );
	if ( at ) {
		hit.joint = at->joint;
		hit.localOrigin = at->localOrigin;
		hit.aside = at->aside;
		hit.rend = at->rend;
	}
	hit.anywhere = at == NULL;
	hit.localDir = dir;
	hit.raw = raw;
	hit.spread = radius;
	hit.forced = true;
	hit.limb = limb;
	hit.more = more;
	hits.Append( hit );
}

/*
====================
idTearManager::ProcessBurst
====================
*/
void idTearManager::ProcessBurst( const tearHit_t &hit ) {
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( hit.ent.GetEntity() );
	byte canCut[MAX_CARVE_JOINTS];
	idVec3 origin, bindOrigin;
	idMat3 axis, bindAxis;
	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	if ( !ent || !CanTear( ent ) || IsCutOff( ent, hit.limb ) || IsCutOff( ent, hit.joint ) || !JointFrame( ent, hit.joint, origin, axis ) ||
		( job.flesh = FleshMaterial( ent->spawnArgs ) ) == NULL || !MayCut( ent, canCut ) || !canCut[hit.limb] ) {
		return;
	}
	tearTask_t task;
	const float force = idMath::ClampFloat( 1.0f, 2.6f, hit.raw * 0.02f );
	InitTearTask( task, hit, hit.spread, true, force );
	task.hit.localDir = hit.localDir * axis.Transpose();
	task.hit.localDir.Normalize();
	Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.joint, bindOrigin, bindAxis );
	carveOp_t &op = task.op;
	op.hole.noise = BURST_NOISE;
	op.hole.look = LookOf( ent, hit.kind );
	op.hole.extents.Set( hit.spread, hit.spread, hit.spread );		// fitted to the limb by the job
	op.hole.center = bindOrigin + hit.localOrigin * bindAxis;
	op.hole.axis = mat3_identity;
	op.hole.axis[0] = task.hit.localDir * bindAxis;
	memset( op.hole.lobe, 0, sizeof( op.hole.lobe ) );
	op.hole.rag = 0.0f;
	if ( hit.rend && RendPlan( static_cast<idAFEntity_Base *>( ent ), job.blade, job.rendUp ) ) {
		job.rend = true;
	} else {
		task.hit.rend = false;
		job.burst = hit.limb;
		job.burstAnywhere = hit.anywhere;
		job.burstAside = hit.aside;
	}
	job.numOps = 1;
	job.ops[0] = op;
	job.tear = true;
	job.tetra = g_tearTetra.GetBool();
	job.tearHole = op.hole;
	StartTask( ent, task, job );
}

/*
====================
idTearManager::RendPlan

	What idCarveModel::PlanRend has to know about a body that is torn in half.
====================
*/
bool idTearManager::RendPlan( idAFEntity_Base *ent, carveSlice_t &in, idVec3 &up ) {
	byte spine[MAX_CARVE_JOINTS];
	if ( !MayCut( ent, spine ) || !SpineOnly( ent, spine ) ) {
		return false;
	}
	const int numJoints = ent->animator.NumJoints();
	const int *parents = ent->animator.ModelDef()->JointParents();
	in.prev = -1;
	in.canSever = true;
	in.rag = 1.2f;			// a blast is no blade, whatever g_tearRip says
	in.numLimbs = Limbs( ent, in.limb, in.limbMode, in.headLimb );
	int low = -1, top = -1;
	for ( int j = 0; j < numJoints; j++ ) {
		in.body[j] = (byte)idMath::ClampInt( 0, 63, ent->af.jointBody[j] );
		if ( spine[j] ) {
			low = low < 0 ? parents[j] : low;
			top = j;
		}
	}
	if ( in.headLimb >= 0 ) {
		top = in.limb[in.headLimb];
	}
	idVec3 a, b;
	idMat3 unused;
	Carver()->BindPose( ent->GetRenderEntity()->hModel, Max( low, 0 ), a, unused );
	Carver()->BindPose( ent->GetRenderEntity()->hModel, top, b, unused );
	up = b - a;
	if ( up.Normalize() < 2.0f ) {
		up.Set( 0.0f, 0.0f, 1.0f );
	}
	return true;
}

/*
====================
idTearManager::LimbGone

	The burst left nothing beyond it, like a head that is blown to pieces: no part comes off, but it is gone all the same.
====================
*/
void idTearManager::LimbGone( idAFEntity_Base *ent, int child, const idVec3 &dir ) {
	if ( child <= 0 || child >= ent->animator.ModelDef()->NumJoints() ) {
		return;
	}
	ent->spawnArgs.SetBool( va( "%s%s", CUT_KEY, ent->animator.GetJointName( (jointHandle_t)child ) ), true );
	// what it held or wore has nothing to hang on any more
	for ( idEntity *bound = ent->GetNextTeamEntity(); bound != NULL; bound = bound->GetNextTeamEntity() ) {
		if ( bound->GetBindMaster() == ent && bound->GetBindJoint() != INVALID_JOINT && !bound->IsType( idAFAttachment::Type ) && IsCutOff( ent, bound->GetBindJoint() ) ) {
			bound->Hide();
		}
	}
	if ( ent->IsType( idActor::Type ) ) {
		bleeding.LimbLost( static_cast<idActor *>( ent ) );
	}
	idVec3 origin;
	idMat3 axis;
	if ( JointFrame( ent, child, origin, axis ) ) {
		goreSounds.Play( GORE_BONE, origin );
	}
	KillBy( ent, dir, (jointHandle_t)child );
	PartLost( ent, (jointHandle_t)child, dir );
}

/*
====================
idTearManager::PartLost

	A living monster reacts to it, see WoundReact.h.
====================
*/
void idTearManager::PartLost( idAFEntity_Base *ent, jointHandle_t joint, const idVec3 &dir ) {
	if ( ent->IsType( idAI::Type ) && ent->health > 0 ) {
		static_cast<idAI *>( ent )->WoundReact().PartLost( BaseJoint( ent, joint ), dir );
	}
}

/*
====================
AddBodyName

	"|a|b|" lists of body names; names can contain spaces
====================
*/
static void AddBodyName( idDict &args, const char *name ) {
	idStr list = args.GetString( "carve_drop" );
	if ( list.Length() == 0 ) {
		list = "|";
	}
	if ( list.Find( va( "|%s|", name ), false ) < 0 ) {
		list += name;
		list += "|";
		args.Set( "carve_drop", list );
	}
}

/*
====================
SetCarveBox

	The collision box for what is left of a bone: a bit smaller than the skin, like the boxes of the .af files,
	because the skin is round and a box is not.
====================
*/
static void SetCarveBox( idDict &args, const char *bodyName, idBounds skin, int numVerts, bool empty ) {
	idBounds box;
	if ( numVerts < 6 ) {
		if ( !empty ) {
			return;			// as it is in the .af file
		}
		skin.Zero();		// only holds others together
	}
	const idVec3 center = skin.GetCenter();
	for ( int i = 0; i < 3; i++ ) {
		const float half = Max( ( skin[1][i] - skin[0][i] ) * 0.5f * 0.85f, 1.5f );
		box[0][i] = center[i] - half;
		box[1][i] = center[i] + half;
	}
	args.Set( va( "carve_box_%s", bodyName ), va( "%f %f %f %f %f %f", box[0].x, box[0].y, box[0].z, box[1].x, box[1].y, box[1].z ) );
}

/*
====================
idTearManager::PlanSplit

	Who gets what when a body is cut: joints, ragdoll bodies and skin.
====================
*/
bool idTearManager::PlanSplit( idAFEntity_Base *ent, const carveCut_t &cut, splitPlan_t &plan ) {
	memset( plan.farJoint, 0, sizeof( plan.farJoint ) );
	memset( plan.boxOf, 0, sizeof( plan.boxOf ) );
	plan.numBoxes = 0;
	if ( cut.numLine > 0 ) {
		return PlanLineSplit( ent, cut, plan );
	}
	idAF &af = ent->af;
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();
	for ( int j = 0; j < numJoints; j++ ) {
		plan.farJoint[j] = j == cut.child || ( parents[j] >= 0 && plan.farJoint[ parents[j] ] );
	}
	// the body the bone belongs to: the nearest one above the cut that moves a joint above the cut
	int cutBody = 0;
	for ( int p = cut.joint; p >= 0; p = parents[p] ) {
		const int body = Max( af.jointBody[p], 0 );
		bool above = false;
		for ( int b = 0; b < af.jointMods.Num(); b++ ) {
			above |= af.jointMods[b].bodyId == body && !plan.farJoint[ af.jointMods[b].jointHandle ];
		}
		if ( above ) {
			cutBody = body;
			break;
		}
	}
	for ( int j = 0; j < numJoints; j++ ) {
		plan.boxOf[j] = af.jointBody[j] == cutBody;
	}
	plan.boxOf[cut.joint] = 1;

	// which ragdoll bodies go where. The body of the bone that was cut stays with both halves.
	int farBaseJoint = MAX_CARVE_JOINTS;
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		const idStr &name = af.physicsObj.GetBody( af.jointMods[b].bodyId )->GetName();
		const int joint = af.jointMods[b].jointHandle;
		if ( af.jointMods[b].bodyId == cutBody ) {
			plan.numBoxes = 1;
			plan.boxJoint[0] = joint;
			plan.boxName[0] = name;
		} else if ( plan.farJoint[joint] ) {
			plan.nearDrop.Append( name );
			if ( joint < farBaseJoint ) {
				farBaseJoint = joint;
				plan.farBase = name;
			}
		} else {
			plan.farDrop.Append( name );
		}
	}
	if ( plan.numBoxes == 0 ) {
		return false;
	}
	// two legs without the hip between them would be two loose bodies in one skin
	int farTrees = 0;
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		const int joint = af.jointMods[b].jointHandle, own = af.jointMods[b].bodyId;
		if ( own == cutBody || !plan.farJoint[joint] ) {
			continue;
		}
		int p = parents[joint];
		while ( p >= 0 && plan.farJoint[p] && ( af.jointBody[p] < 0 || af.jointBody[p] == own || af.jointBody[p] == cutBody ) ) {
			p = parents[p];
		}
		farTrees += p < 0 || !plan.farJoint[p];
	}
	const bool farKeepsCutBody = plan.nearDrop.Num() == 0 || cut.farOwnVerts >= 6 || farTrees > 1;
	if ( farKeepsCutBody ) {
		plan.farBase = plan.boxName[0];
	} else {
		plan.farDrop.Append( plan.boxName[0] );
	}
	plan.vital = cut.child;
	plan.torso = Zone( ent, (jointHandle_t)cut.child ) == ZONE_BODY;

	carveOp_t &op = plan.nearOp;
	memset( &op.hole, 0, sizeof( op.hole ) );
	op.split = true;
	op.slash = false;
	op.cut = cut;
	op.keepFar = false;
	op.fallback = cut.joint;
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	plan.farOp = op;
	plan.farOp.keepFar = true;
	plan.farOp.fallback = farKeepsCutBody ? cut.joint : cut.child;
	for ( int j = 0; j < numJoints; j++ ) {
		if ( !plan.farJoint[j] ) {
			op.SetKeepJoint( j );
		}
		if ( plan.farJoint[j] || ( farKeepsCutBody && plan.boxOf[j] ) ) {
			plan.farOp.SetKeepJoint( j );
		}
	}
	return true;
}

/*
====================
idTearManager::PlanLineSplit

	A cut that goes anywhere: each half keeps the ragdoll bodies it has skin of, and those between them, so that it falls as one.
	The skeleton itself stays complete in both, a monster can go on being animated with the joints it has left.
====================
*/
bool idTearManager::PlanLineSplit( idAFEntity_Base *ent, const carveCut_t &cut, splitPlan_t &plan ) {
	idAF &af = ent->af;
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();
	const int numBodies = Min( af.physicsObj.GetNumBodies(), 64 );

	// the tree of the ragdoll
	int joint[64], parent[64], depth[64];
	for ( int b = 0; b < numBodies; b++ ) {
		joint[b] = parent[b] = -1;
		depth[b] = 0;
	}
	for ( int m = 0; m < af.jointMods.Num(); m++ ) {
		if ( af.jointMods[m].bodyId < numBodies ) {
			joint[ af.jointMods[m].bodyId ] = af.jointMods[m].jointHandle;
		}
	}
	for ( int b = 1; b < numBodies; b++ ) {
		int p = joint[b];
		while ( p >= 0 && ( af.jointBody[p] < 0 || af.jointBody[p] == b ) ) {
			p = parents[p];
		}
		parent[b] = p >= 0 && af.jointBody[p] < numBodies ? af.jointBody[p] : 0;
	}
	for ( int b = 1; b < numBodies; b++ ) {
		for ( int p = b; p > 0 && depth[b] < numBodies; p = parent[p] ) {
			depth[b]++;
		}
		if ( joint[b] < 0 || depth[b] >= numBodies ) {
			return false;
		}
	}
	if ( numBodies == 0 || joint[0] < 0 ) {
		return false;
	}

	bool keep[2][64], skin[2][64];
	int base[2];
	for ( int s = 0; s < 2; s++ ) {
		const unsigned int *bits = s ? cut.farSkin : cut.nearSkin;
		for ( int b = 0; b < numBodies; b++ ) {
			keep[s][b] = skin[s][b] = ( bits[b >> 5] & ( 1u << ( b & 31 ) ) ) != 0;
		}
		for ( ;; ) {
			// two legs need the hip between them
			int tops = 0;
			base[s] = -1;
			for ( int b = 0; b < numBodies; b++ ) {
				if ( keep[s][b] && ( b == 0 || !keep[s][ parent[b] ] ) ) {
					tops++;
					if ( base[s] < 0 || depth[b] > depth[ base[s] ] ) {
						base[s] = b;
					}
				}
			}
			if ( tops < 2 ) {
				break;
			}
			keep[s][ parent[ base[s] ] ] = true;
		}
		if ( base[s] < 0 ) {
			return false;
		}
	}
	for ( int b = 0; b < numBodies; b++ ) {
		const idStr &name = af.physicsObj.GetBody( b )->GetName();
		if ( !keep[0][b] ) {
			plan.nearDrop.Append( name );
		}
		if ( !keep[1][b] ) {
			plan.farDrop.Append( name );
		}
		// also around nothing, where it only holds others together
		const bool boxed = ( skin[0][b] && skin[1][b] ) || ( keep[0][b] && !skin[0][b] ) || ( keep[1][b] && !skin[1][b] );
		if ( boxed && plan.numBoxes < MAX_CARVE_BOXES ) {
			plan.boxJoint[plan.numBoxes] = joint[b];
			plan.boxName[plan.numBoxes++] = name;
			for ( int j = 0; j < numJoints; j++ ) {
				if ( Max( af.jointBody[j], 0 ) == b ) {
					plan.boxOf[j] = plan.numBoxes;
				}
			}
		}
	}
	plan.nearBase = base[0] > 0 ? af.physicsObj.GetBody( base[0] )->GetName() : "";
	plan.farBase = af.physicsObj.GetBody( base[1] )->GetName();

	memset( &plan.nearOp, 0, sizeof( plan.nearOp ) );
	plan.nearOp.split = true;
	plan.nearOp.cut = cut;
	plan.farOp = plan.nearOp;
	plan.farOp.keepFar = true;
	plan.nearOp.fallback = joint[ base[0] ];
	plan.farOp.fallback = joint[ base[1] ];
	plan.vital = -1;
	plan.torso = false;
	for ( int j = 0; j < numJoints; j++ ) {
		const int b = Max( af.jointBody[j], 0 );
		if ( b >= numBodies ) {
			return false;
		}
		if ( keep[0][b] ) {
			plan.nearOp.SetKeepJoint( j );
		}
		if ( keep[1][b] ) {
			plan.farOp.SetKeepJoint( j );
		}
		// what is held or worn there
		float height = cut.side[j];
		if ( cut.side[j] == 0 ) {
			idVec3 origin;
			idMat3 axis;
			Carver()->BindPose( ent->GetRenderEntity()->hModel, j, origin, axis );
			height = cut.Height( origin );
		}
		plan.farJoint[j] = !keep[0][b] || ( keep[1][b] && height > 0.0f );
		if ( skin[1][b] ) {
			const int zone = Zone( ent, (jointHandle_t)j );
			plan.torso |= zone == ZONE_BODY;
			if ( zone != ZONE_ARM && plan.vital < 0 ) {
				plan.vital = j;
			}
		}
	}
	return true;
}

/*
====================
idTearManager::StartSplit
====================
*/
bool idTearManager::StartSplit( idAFEntity_Base *ent, tearTask_t &task, const carveCut_t &cut ) {
	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	splitPlan_t plan;
	if ( ( job.flesh = FleshMaterial( ent->spawnArgs ) ) == NULL || !PlanSplit( ent, cut, plan ) ) {
		return false;
	}
	job.numOps = 2;
	job.ops[0] = plan.nearOp;
	job.ops[1] = plan.farOp;
	job.numBoxes = plan.numBoxes;
	memcpy( job.boxOf, plan.boxOf, sizeof( job.boxOf ) );
	memcpy( job.boxJoint, plan.boxJoint, sizeof( job.boxJoint ) );
	job.numTies = cut.numLine > 0 && g_tearRip.GetFloat() > 0.0f ? 12 : 0;
	task.step = STEP_SPLIT;
	task.cut = cut;
	return StartTask( ent, task, job );
}

/*
====================
idTearManager::Split

	Both halves of the mesh are ready: makes two bodies of them. Owns the models.
====================
*/
idCarvedPiece *idTearManager::Split( idAFEntity_Base *ent, const carveCut_t &cut, const idVec3 &dir, float push, int slit, const carveResult_t &result ) {
	idModelCarver *carver = Carver();
	idRenderModel *nearModel = result.halves[0].model;
	idRenderModel *farModel = result.halves[1].model;
	splitPlan_t plan;
	if ( !nearModel || !farModel || !PlanSplit( ent, cut, plan ) ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		return NULL;
	}
	// The half with the head may crawl on, see idWoundReact
	const bool crawlsOn = plan.vital >= 0 && ent->health > 0 && ent->IsType( idAI::Type ) && static_cast<idAI *>( ent )->WoundReact().SurvivesCut( plan.farJoint );
	// nobody lives without a head, a leg or half of the body
	if ( plan.vital >= 0 && !crawlsOn && !KillBy( ent, dir, (jointHandle_t)plan.vital ) ) {	// a function of its own
		carver->Free( nearModel );
		carver->Free( farModel );
		return NULL;
	}
	// a body that is cut in two doesn't finish its death animation
	if ( ent->IsType( idActor::Type ) && ent->health <= 0 && !ent->af.IsActive() ) {
		static_cast<idActor *>( ent )->StartRagdoll();
	}
	idAF &af = ent->af;
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const byte *farJoint = plan.farJoint;
	idVec3 bindOrigin;
	idMat3 bindAxis;
	carver->BindPose( ent->GetRenderEntity()->hModel, cut.joint, bindOrigin, bindAxis );

	// where everything is and how it moves, before anything changes
	const bool wasActive = af.IsActive();
	idList<afJointFrame_t> frames;
	af.GetJointFrames( frames );
	const renderEntity_t *re = ent->GetRenderEntity();
	const idMat3 toWorld = bindAxis.Transpose() * re->joints[cut.joint].ToMat3() * re->axis;
	const idVec3 cutOrigin = re->origin + re->joints[cut.joint].ToVec3() * re->axis + ( cut.point - bindOrigin ) * toWorld;
	const idVec3 cutDir = cut.normal * toWorld;

	// the new body starts as a copy of the old one, without what makes the old one a character
	idDict args;
	for ( int i = 0; i < ent->spawnArgs.GetNumKeyVals(); i++ ) {
		static const char *skip[] = { "name", "spawnclass", "bind", "target", "scriptobject", "def_", "gib", "model_gib", "skin_drop", "health",
			"hide", "anim", "size", "mins", "maxs", "clipmodel", "origin", "angle", "rotation", "cinematic", "team", "guiTarget", "cameraTarget",
			"s_", "remaster_", "body ", "trigger", "call", "item", "state_", "constraint", "networkSync", "remove", NULL };
		const idKeyValue *kv = ent->spawnArgs.GetKeyVal( i );
		bool copy = true;
		for ( int s = 0; skip[s] && copy; s++ ) {
			copy = idStr::Icmpn( kv->GetKey(), skip[s], idStr::Length( skip[s] ) ) != 0;
		}
		if ( copy ) {
			args.Set( kv->GetKey(), kv->GetValue() );
		}
	}
	idGoreManager::SetBlood( args, idGoreManager::BloodOf( ent ) );
	args.Set( "articulatedFigure", ent->GetAFName() );
	args.Set( "model", modelDef->GetName() );
	args.SetBool( "noclipmodel", true );
	args.SetFloat( "tear_health", FullHealth( ent ) );
	args.SetVector( "origin", re->origin );
	args.SetMatrix( "rotation", re->axis );
	idEntity *spawned = gameLocal.SpawnEntityType( idCarvedPiece::Type, &args );
	if ( !spawned || !spawned->IsType( idCarvedPiece::Type ) ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		return NULL;
	}
	idCarvedPiece *piece = static_cast<idCarvedPiece *>( spawned );
	renderEntity_t *pieceEnt = piece->GetRenderEntity();
	pieceEnt->customSkin = re->customSkin;
	memcpy( pieceEnt->shaderParms, re->shaderParms, sizeof( pieceEnt->shaderParms ) );
	pieceEnt->noShadow = re->noShadow;

	// the far half: its own list of what is missing
	AddOp( piece->spawnArgs, plan.farOp );
	for ( int i = 0; i < plan.farDrop.Num(); i++ ) {
		AddBodyName( piece->spawnArgs, plan.farDrop[i] );
	}
	piece->spawnArgs.Set( "carve_base", plan.farBase );
	for ( int b = 0; b < plan.numBoxes; b++ ) {
		if ( plan.farDrop.FindIndex( plan.boxName[b] ) < 0 ) {
			SetCarveBox( piece->spawnArgs, plan.boxName[b], result.halves[1].box[b], result.halves[1].boxVerts[b], cut.numLine > 0 );
		}
	}
	piece->af.SetAnimator( piece->GetAnimator() );
	if ( !piece->af.Load( piece, ent->GetAFName() ) ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		piece->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}
	const int sinews = idSinews::Divide( ent, piece, plan.nearOp, plan.farOp );		// before ent gets its new model
	SetModel( piece, farModel );
	LooseJaw( piece, 0.0f );
	piece->af.Start();
	idList<afJointFrame_t> farFrames = frames;
	SplitFlaps( ent, piece, plan.farOp, cut.numLine ? -1 : cut.child, farFrames );
	CloseFlaps( piece, ent->spawnArgs, slit );
	CloseFlaps( ent, ent->spawnArgs, slit );
	Body( ent ).opened = false;		// whether it dies was decided above
	piece->af.SetJointFrames( farFrames );
	piece->spawnOrigin = re->origin;
	piece->spawnAxis = re->axis;

	// a body that is torn in half empties itself
	const jointHandle_t belly = crawlsOn ? static_cast<idAI *>( ent )->WoundReact().Belly( plan.farJoint ) : INVALID_JOINT;
	if ( belly != INVALID_JOINT ) {
		// the half that crawls on drags them behind it, also when the cut went through below the belly
		idGutStrand::Spill( static_cast<idActor *>( ent ), belly, dir );
	} else if ( ent->IsType( idActor::Type ) && ( cut.numLine ? plan.torso : idStr::Icmp( static_cast<idActor *>( ent )->GetDamageGroup( cut.child ), "chest" ) == 0 ) ) {
		idGutStrand::Spill( static_cast<idActor *>( ent ), (jointHandle_t)cut.joint, dir );
	}

	// the near half
	AddOp( ent->spawnArgs, plan.nearOp );
	if ( cut.numLine == 0 ) {
		ent->spawnArgs.SetBool( va( "%s%s", CUT_KEY, ent->animator.GetJointName( (jointHandle_t)cut.child ) ), true );
	} else {
		// the key is good for everything below a joint, so there must be nothing left of that
		byte left[MAX_CARVE_JOINTS];
		const int *parents = modelDef->JointParents();
		for ( int j = 0; j < numJoints; j++ ) {
			left[j] = plan.nearOp.KeepsJoint( j );
		}
		for ( int j = numJoints - 1; j > 0; j-- ) {
			if ( left[j] && parents[j] >= 0 ) {
				left[ parents[j] ] = 1;
			}
		}
		for ( int j = 1; j < numJoints; j++ ) {
			if ( !left[j] && parents[j] >= 0 && left[ parents[j] ] ) {
				ent->spawnArgs.SetBool( va( "%s%s", CUT_KEY, ent->animator.GetJointName( (jointHandle_t)j ) ), true );
			}
		}
		if ( plan.nearBase.Length() ) {
			ent->spawnArgs.Set( "carve_base", plan.nearBase );
		}
	}
	for ( int i = 0; i < plan.nearDrop.Num(); i++ ) {
		AddBodyName( ent->spawnArgs, plan.nearDrop[i] );
	}
	for ( int b = 0; b < plan.numBoxes; b++ ) {
		if ( plan.nearDrop.FindIndex( plan.boxName[b] ) < 0 ) {
			SetCarveBox( ent->spawnArgs, plan.boxName[b], result.halves[0].box[b], result.halves[0].boxVerts[b], cut.numLine > 0 );
		}
	}
	SetModel( ent, nearModel );
	af.Reload();
	if ( wasActive ) {
		af.SetJointFrames( frames );
		af.UpdateAnimation();
	}

	// it flies off with the shot, tumbling
	idVec3 pushDir = dir;
	pushDir.Normalize();
	if ( plan.torso && ent->IsType( idActor::Type ) ) {
		push *= 0.4f;		// half a body is heavier than an arm
	}
	const float side = Min( push, 200.0f ) * 0.4f;		// away from the body, whatever the shot does
	idVec3 kick = pushDir * push + cutDir * side + idVec3( 0.0f, 0.0f, side + push * 0.25f );
	float turn = 4.0f + push * 0.012f;
	// a blade throws nothing, the halves slide off each other
	if ( cut.numLine > 0 && slit >= 0 ) {
		// one half would land right on the other when the cut is level
		idVec3 aside( pushDir.x, pushDir.y, 0.0f );
		aside.Normalize();
		kick = cutDir * 30.0f + aside * ( 55.0f * idMath::Fabs( cutDir.z ) );
		turn = 1.0f;
		if ( ent->IsActiveAF() ) {
			idPhysics_AF *rest = ent->GetAFPhysics();
			for ( int i = 0; i < rest->GetNumBodies(); i++ ) {
				rest->SetLinearVelocity( rest->GetLinearVelocity( i ) - kick, i );
			}
			rest->Activate();
		}
	}
	// It turns as one: with every bone turning around itself the joints would pull against each other. An arm may
	// tumble, half a body only rolls over.
	idPhysics_AF *physics = piece->GetAFPhysics();
	const int numBodies = physics->GetNumBodies();
	turn *= 2.0f / Max( numBodies, 2 );
	const idVec3 spin( gameLocal.random.CRandomFloat() * turn, gameLocal.random.CRandomFloat() * turn, gameLocal.random.CRandomFloat() * turn );
	idVec3 middle = vec3_origin;
	for ( int i = 0; i < numBodies; i++ ) {
		middle += physics->GetBody( i )->GetWorldOrigin() / numBodies;
	}
	for ( int i = 0; i < numBodies; i++ ) {
		const idVec3 around = spin.Cross( physics->GetBody( i )->GetWorldOrigin() - middle );
		physics->SetLinearVelocity( physics->GetLinearVelocity( i ) + kick + around, i );
		physics->SetAngularVelocity( physics->GetAngularVelocity( i ) + spin, i );
	}
	// Both halves start inside each other. The piece only collides with the level, so that they don't
	// blast each other away; shots hit its render model.
	physics->SetContents( 0 );
	for ( int i = 0; i < physics->GetNumBodies(); i++ ) {
		physics->GetBody( i )->SetClipMask( CONTENTS_SOLID );
	}
	physics->Activate();
	piece->af.UpdateAnimation();
	piece->animator.CreateFrame( gameLocal.time, true );
	piece->animator.GetBounds( gameLocal.time, piece->GetRenderEntity()->bounds );
	piece->Present();
	piece->SetCombatModel();
	piece->LinkCombat();
	piece->BecomeActive( TH_THINK );
	idSinews::Create( ent, piece, result.ties, Min( result.numTies, 14 - sinews ), 1.0f );

	// what is left inside stays in one of them, and both ends of a torso that is torn in two are open
	const int place = OrganPlace( ent, (jointHandle_t)cut.child );
	idOrgan::Divide( ent, piece, (idOrgan::place_t)place );
	if ( place == idOrgan::CHEST || place == idOrgan::BELLY ) {
		Organs( ent, (jointHandle_t)cut.joint, cutOrigin, -cutDir, 8.0f );
		Organs( piece, (jointHandle_t)cut.child, cutOrigin, cutDir, 12.0f );
	}

	// weapons, heads and whatever else hangs on the part that came off goes with it
	idEntity *next;
	for ( idEntity *bound = ent->GetNextTeamEntity(); bound != NULL; bound = next ) {
		next = bound->GetNextTeamEntity();
		if ( bound->GetBindMaster() != ent || bound->GetBindJoint() == INVALID_JOINT || bound->GetBindJoint() >= numJoints ) {
			continue;
		}
		jointHandle_t joint = bound->GetBindJoint();
		bool neckCut = false;		// a cut elsewhere leaves the neck whole
		if ( bound->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( bound )->attachJoint != INVALID_JOINT ) {
			// A head is bound to the shoulders and copies how the neck bends. It belongs to whoever has the neck.
			const jointHandle_t neck = static_cast<idAFAttachment *>( bound )->attachJoint;
			if ( farJoint[neck] != farJoint[joint] ) {
				joint = neck;
				neckCut = true;
			}
			if ( !farJoint[neck] && joint == neck && joint != bound->GetBindJoint() ) {
				bound->Unbind();
				bound->BindToJoint( ent, neck, true );
				if ( ent->IsType( idActor::Type ) ) {
					static_cast<idActor *>( ent )->copyJoints.Clear();
				}
				TrimNeck( static_cast<idAnimatedEntity *>( bound ) );
				next = ent->GetNextTeamEntity();
				continue;
			}
		}
		if ( !farJoint[joint] ) {
			continue;
		}
		bound->Unbind();
		bound->BindToJoint( piece, joint, true );
		if ( bound->IsType( idAFAttachment::Type ) ) {
			idAFAttachment *head = static_cast<idAFAttachment *>( bound );
			head->body = piece;
			head->attachJoint = joint;
			if ( head->combatModel ) {
				head->combatModel->SetOwner( piece );
			}
			if ( neckCut ) {
				TrimNeck( head );
			}
		}
		if ( ent->IsType( idActor::Type ) ) {
			// the body must neither animate nor remove them any more
			idActor *actor = static_cast<idActor *>( ent );
			if ( actor->head.GetEntity() == bound ) {
				actor->head = NULL;
				actor->copyJoints.Clear();
				actor->headAnim.Init( actor, &actor->animator, ANIMCHANNEL_HEAD );
			}
			for ( int i = actor->attachments.Num() - 1; i >= 0; i-- ) {
				if ( actor->attachments[i].ent.GetEntity() == bound ) {
					actor->attachments.RemoveIndex( i );
				}
			}
		}
		// the team list changed
		next = ent->GetNextTeamEntity();
	}

	// blood: open wounds move along, and both ends pour
	idList<jointHandle_t> moved;
	for ( int j = 0; j < numJoints; j++ ) {
		if ( farJoint[j] ) {
			moved.Append( (jointHandle_t)j );
		}
	}
	for ( int j = numJoints; j < ent->GetRenderEntity()->numJoints; j++ ) {
		if ( farJoint[ BaseJoint( ent, (jointHandle_t)j ) ] ) {
			moved.Append( (jointHandle_t)j );
		}
	}
	if ( ent->IsType( idActor::Type ) ) {
		bleeding.LimbLost( static_cast<idActor *>( ent ) );
	}
	bloodFluid.MoveWounds( ent, piece, moved );
	bloodWound_t wound;
	wound.joint = (jointHandle_t)( plan.nearOp.KeepsJoint( cut.joint ) ? cut.joint : plan.nearOp.fallback );
	wound.origin = cutOrigin;
	wound.radius = result.halves[0].numOpenings && cut.numLine == 0 ? result.halves[0].openings[0].radius : 3.0f;
	wound.flow = 10.0f;
	wound.seconds = 12.0f;
	wound.ent = ent;
	wound.dir = cutDir;
	bloodFluid.AddWound( wound );
	wound.ent = piece;
	wound.joint = (jointHandle_t)plan.farOp.fallback;
	wound.dir = -cutDir;
	bloodFluid.AddWound( wound );
	bloodFluid.Burst( ent, cutOrigin, pushDir, 0.8f, 180.0f, 8.0f );
	goreManager.AddTrail( piece, 8.0f );
	goreSounds.Play( GORE_BONE, cutOrigin );
	goreSounds.Play( GORE_TEAR, cutOrigin );
	if ( crawlsOn ) {
		static_cast<idAI *>( ent )->WoundReact().StartCrawl( false );
	} else {
		PartLost( ent, (jointHandle_t)cut.child, dir );
	}
	ent->UpdateVisuals();
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: '%s' cut at %s, %d ragdoll bodies left; '%s' came off with %d%s\n", ent->name.c_str(),
			cut.numLine ? va( "a line of %d", cut.numLine ) : ent->animator.GetJointName( (jointHandle_t)cut.child ), ent->GetAFPhysics()->GetNumBodies(), piece->name.c_str(), physics->GetNumBodies(), crawlsOn ? "; crawls on" : "" );
	}
	return piece;
}

/*
====================
idTearManager::IsCutOff
====================
*/
bool idTearManager::IsCutOff( idAnimatedEntity *ent, jointHandle_t joint ) const {
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	joint = BaseJoint( ent, joint );
	if ( !modelDef || joint < 0 || joint >= modelDef->NumJoints() ) {
		return false;
	}
	for ( int j = joint; j >= 0; j = modelDef->JointParents()[j] ) {
		if ( ent->spawnArgs.GetBool( va( "%s%s", CUT_KEY, ent->animator.GetJointName( (jointHandle_t)j ) ) ) ) {
			return true;
		}
	}
	return false;
}

/*
===============================================================================

	Models and savegames

===============================================================================
*/

/*
====================
idTearManager::SetModel
====================
*/
void idTearManager::SetModel( idAnimatedEntity *ent, idRenderModel *model ) {
	idRenderModel *old = ent->carvedModel;
	ent->carvedModel = model;
	ent->GetRenderEntity()->hModel = model;
	SetFlaps( ent );	// the new model can have more joints
	// the renderer has to let go of the old model before it is freed
	if ( ent->GetModelDefHandle() != -1 ) {
		gameRenderWorld->UpdateEntityDef( ent->GetModelDefHandle(), ent->GetRenderEntity() );
	}
	if ( old ) {
		Carver()->Free( old );
	}
	ent->UpdateVisuals();
}

/*
====================
idTearManager::FreeModel
====================
*/
void idTearManager::FreeModel( idAnimatedEntity *ent ) {
	CancelTasks( ent );
	if ( ent->carvedModel && Carver() ) {
		Carver()->Free( ent->carvedModel );
	}
	ent->carvedModel = NULL;
}

/*
====================
idTearManager::Forget
====================
*/
void idTearManager::Forget( idAnimatedEntity *ent ) {
	CancelTasks( ent );
	if ( !ent->carvedModel ) {
		return;		// also while a savegame or a new piece still has to cut its holes
	}
	FreeModel( ent );
	for ( int i = ent->spawnArgs.GetInt( "carve_num" ) - 1; i >= 0; i-- ) {
		ent->spawnArgs.Delete( va( "%s%d", OP_KEY, i ) );
	}
	ent->spawnArgs.Delete( "carve_num" );
	Body( ent ).areas.Clear();
	Body( ent ).flaps.Clear();
	Body( ent ).blade.active = false;
	ent->spawnArgs.Delete( "carve_flaps" );
}

/*
====================
idTearManager::Restore
====================
*/
void idTearManager::Restore( idAnimatedEntity *ent ) {
	idList<carveOp_t> ops;
	ReadOps( ent->spawnArgs, ops );
	const idMaterial *material = FleshMaterial( ent->spawnArgs );
	LooseJaw( ent, 0.0f );
	if ( ops.Num() == 0 || !Carver() || !ent->animator.ModelHandle() || !material ) {
		return;
	}
	idRenderModel *model = Carver()->Carve( ent->animator.ModelHandle(), ops.Ptr(), ops.Num(), material );
	if ( model ) {
		SetModel( ent, model );
	}
}

/*
====================
idTearManager::AddFlesh
====================
*/
void idTearManager::AddFlesh( idTornFlesh *piece ) {
	idEntityPtr<idTornFlesh> ptr;
	ptr = piece;
	flesh.Append( ptr );
	int num = 0;
	for ( int i = flesh.Num() - 1; i >= 0; i-- ) {
		idTornFlesh *old = flesh[i].GetEntity();
		if ( old && ++num <= g_tearPieces.GetInteger() ) {
			continue;
		}
		if ( old ) {
			old->Hide();
			old->PostEventMS( &EV_Remove, 0 );
		}
		flesh.RemoveIndex( i );
	}
}

/*
====================
idTearManager::WriteTear

	What a savegame needs to cut the same piece again
====================
*/
void idTearManager::WriteTear( idDict &args, const carveHole_t &hole, const idList<carveOp_t> &ops, const char *modelName ) {
	for ( int i = 0; i < ops.Num(); i++ ) {
		AddOp( args, ops[i] );
	}
	idDict last;
	carveOp_t op;
	op.split = false;
	op.slash = false;
	op.hole = hole;
	AddOp( last, op );
	args.Set( "tear_hole", last.GetString( va( "%s0", OP_KEY ) ) );
	args.Set( "tear_model", modelName );
}

/*
====================
idTearManager::TearAgain
====================
*/
idRenderModel *idTearManager::TearAgain( const idRenderModel *model, const idDict &args, softBody_t &soft, tetraFlesh_t *tetra ) {
	const char *name = args.GetString( "tear_model" );
	const idMaterial *material = FleshMaterial( args );
	carveOp_t op;
	if ( !Carver() || !name[0] || !ReadOp( args.GetString( "tear_hole" ), op ) || op.split || !material ) {
		return NULL;
	}
	model = renderModelManager->FindModel( name );
	idList<carveOp_t> ops;
	ReadOps( args, ops );
	return model && Carver()->CanCarve( model ) ? Carver()->Tear( model, ops.Ptr(), ops.Num(), op.hole, material, soft, tetra ) : NULL;
}

/*
====================
idTearManager::ReadOps
====================
*/
void idTearManager::ReadOps( const idDict &args, idList<carveOp_t> &ops ) {
	const int num = args.GetInt( "carve_num" );
	for ( int i = 0; i < num; i++ ) {
		carveOp_t op;
		if ( ReadOp( args.GetString( va( "%s%d", OP_KEY, i ) ), op ) ) {
			ops.Append( op );
		}
	}
}

/*
====================
idTearManager::AddOp
====================
*/
void idTearManager::AddOp( idDict &args, const carveOp_t &op ) {
	const int num = args.GetInt( "carve_num" );
	idStr text;
	if ( !op.split ) {
		const carveHole_t &h = op.hole;
		text = va( "hole 0 %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d", h.center.x, h.center.y, h.center.z,
			h.axis[0].x, h.axis[0].y, h.axis[0].z, h.axis[1].x, h.axis[1].y, h.axis[1].z, h.axis[2].x, h.axis[2].y, h.axis[2].z,
			h.extents.x, h.extents.y, h.extents.z, h.noise, h.seed );
		if ( h.look ) {
			text += va( " look %d", h.look );
		}
		if ( h.rag != 0.0f ) {
			text += va( " rag %.9g", h.rag );
		}
		if ( h.lobe[0] > 0.0f ) {
			text += " lobes";
			for ( int i = 0; i < CARVE_LOBES; i++ ) {
				text += va( " %.9g", h.lobe[i] );
			}
		}
		if ( op.slash ) {
			const carveSlash_t &s = op.flaps;
			text += va( " slash %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %d %d %d %d %d", s.tip.x, s.tip.y, s.tip.z, s.dir.x, s.dir.y, s.dir.z,
				s.normal.x, s.normal.y, s.normal.z, s.ramp, s.depth, s.prev, s.child, s.sides, s.all, s.link, s.numLimbs );
			for ( int i = 0; i < s.numLimbs; i++ ) {
				text += va( " %d %d", s.limb[i], s.limbMode[i] );
			}
		}
	} else {
		const carveCut_t &c = op.cut;
		text = va( "part %d %d %.9g %.9g %.9g %.9g %.9g %.9g %d %d %d ", c.joint, c.child,
			c.point.x, c.point.y, c.point.z, c.normal.x, c.normal.y, c.normal.z, c.seed, op.keepFar, op.fallback );
		for ( int i = 0; i < MAX_CARVE_JOINTS / 8; i++ ) {
			text += va( "%02x", op.keepJoint[i] );
		}
		if ( c.rag != 0.0f ) {
			text += va( " rag %.9g", c.rag );
		}
		// the line, then a letter for each joint
		if ( c.numLine > 0 ) {
			text += va( " line %d %.9g %.9g %.9g", c.numLine, c.through.x, c.through.y, c.through.z );
			for ( int i = 0; i < c.numLine; i++ ) {
				text += va( " %.9g %.9g %.9g", c.line[i].x, c.line[i].y, c.line[i].z );
			}
			text += " ";
			for ( int i = 0; i < MAX_CARVE_JOINTS; i++ ) {
				text += c.side[i] > 0 ? 'f' : c.side[i] < 0 ? 'n' : 'c';
			}
		}
	}
	args.Set( va( "%s%d", OP_KEY, num ), text );
	args.SetInt( "carve_num", num + 1 );
}

/*
====================
idTearManager::ReadOp
====================
*/
bool idTearManager::ReadOp( const char *text, carveOp_t &op ) {
	memset( &op.hole, 0, sizeof( op.hole ) );
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	op.cut = carveCut_t();
	op.keepFar = false;
	op.fallback = 0;
	carveHole_t &h = op.hole;
	op.split = false;
	op.slash = false;
	// the first number was the shape (sphere or box), and older savegames have more numbers after these
	int shape;
	if ( sscanf( text, "hole %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d", &shape, &h.center.x, &h.center.y, &h.center.z,
			&h.axis[0].x, &h.axis[0].y, &h.axis[0].z, &h.axis[1].x, &h.axis[1].y, &h.axis[1].z, &h.axis[2].x, &h.axis[2].y, &h.axis[2].z,
			&h.extents.x, &h.extents.y, &h.extents.z, &h.noise, &h.seed ) == 18 ) {
		const char *look = strstr( text, " look " );
		h.look = look ? atoi( look + 6 ) : 0;
		const char *rag = strstr( text, " rag " );
		h.rag = rag ? (float)atof( rag + 5 ) : 0.0f;
		const char *lobes = strstr( text, " lobes " );
		if ( lobes ) {
			lobes += 6;
			for ( int i = 0; i < CARVE_LOBES && lobes; i++ ) {
				h.lobe[i] = (float)atof( lobes + 1 );
				lobes = strchr( lobes + 1, ' ' );
			}
		}
		const char *more = strstr( text, " slash " );
		carveSlash_t &s = op.flaps;
		memset( &s, 0, sizeof( s ) );
		int all = 0;
		if ( more && sscanf( more, " slash %f %f %f %f %f %f %f %f %f %f %f %d %d %d %d %d %d", &s.tip.x, &s.tip.y, &s.tip.z, &s.dir.x, &s.dir.y, &s.dir.z,
				&s.normal.x, &s.normal.y, &s.normal.z, &s.ramp, &s.depth, &s.prev, &s.child, &s.sides, &all, &s.link, &s.numLimbs ) == 17 ) {
			s.all = all != 0;
			s.numLimbs = idMath::ClampInt( 0, MAX_SLASH_LIMBS, s.numLimbs );
			// 17 numbers after the word, then the limbs
			for ( int skip = 0; more && skip < 19; skip++ ) {
				more = strchr( more + ( skip > 0 ), ' ' );
			}
			for ( int i = 0; i < s.numLimbs; i++ ) {
				if ( !more || sscanf( more, " %d %d", &s.limb[i], &s.limbMode[i] ) != 2 ) {
					return false;
				}
				more = strchr( more + 1, ' ' );
				more = more ? strchr( more + 1, ' ' ) : NULL;
			}
			op.slash = true;
			return s.ramp > 0.0f;
		}
		return h.extents.x > 0.0f && h.extents.y > 0.0f && h.extents.z > 0.0f;
	}
	carveCut_t &c = op.cut;
	int keepFar;
	char mask[MAX_CARVE_JOINTS / 4 + 1];
	op.split = true;
	assert( MAX_CARVE_JOINTS / 4 == 64 );
	// older savegames have "cut", with the ends of the bone that stuck out of the flesh
	if ( sscanf( text, "part %d %d %f %f %f %f %f %f %d %d %d %64s", &c.joint, &c.child, &c.point.x, &c.point.y, &c.point.z,
			&c.normal.x, &c.normal.y, &c.normal.z, &c.seed, &keepFar, &op.fallback, mask ) != 12 &&
		sscanf( text, "cut %d %d %f %f %f %f %f %f %*f %*f %*f %*f %*f %*f %*d %*d %*f %d %d %d %64s", &c.joint, &c.child, &c.point.x, &c.point.y, &c.point.z,
			&c.normal.x, &c.normal.y, &c.normal.z, &c.seed, &keepFar, &op.fallback, mask ) != 12 ) {
		return false;
	}
	op.keepFar = keepFar != 0;
	for ( int i = 0; i < MAX_CARVE_JOINTS / 8; i++ ) {
		unsigned int value = 0;
		if ( sscanf( mask + i * 2, "%2x", &value ) != 1 ) {
			return false;
		}
		op.keepJoint[i] = (byte)value;
	}
	const char *rag = strstr( text, " rag " );
	c.rag = rag ? (float)atof( rag + 5 ) : 0.0f;
	const char *at = strstr( text, " line " );
	if ( at ) {
		int num = 0, used = 0;
		if ( sscanf( at, " line %d %f %f %f%n", &num, &c.through.x, &c.through.y, &c.through.z, &used ) != 4 || num < 2 || num > MAX_CUT_LINE ) {
			return false;
		}
		for ( int i = 0; i < num; i++ ) {
			at += used;
			if ( sscanf( at, " %f %f %f%n", &c.line[i].x, &c.line[i].y, &c.line[i].z, &used ) != 3 ) {
				return false;
			}
		}
		at += used + 1;
		if ( strlen( at ) != MAX_CARVE_JOINTS ) {
			return false;
		}
		for ( int i = 0; i < MAX_CARVE_JOINTS; i++ ) {
			c.side[i] = at[i] == 'f' ? 1 : at[i] == 'n' ? -1 : 0;
		}
		c.numLine = num;
	}
	return true;
}

/*
===============================================================================

	idCarvedPiece

===============================================================================
*/

CLASS_DECLARATION( idAFEntity_Gibbable, idCarvedPiece )
END_CLASS

/*
====================
idCarvedPiece::Spawn
====================
*/
void idCarvedPiece::Spawn( void ) {
	// the rest is up to idTearManager::Split, which knows the body it came from
	fl.takedamage = true;
}

/*
====================
idCarvedPiece::Save
====================
*/
void idCarvedPiece::Save( idSaveGame *savefile ) const {
}

/*
====================
idCarvedPiece::Restore
====================
*/
void idCarvedPiece::Restore( idRestoreGame *savefile ) {
	// idAF loaded the contents from its file again
	af.GetPhysics()->SetContents( 0 );
}

/*
====================
idCarvedPiece::Damage

	It has no health to lose. Hits still push it, bleed and tear it, which the callers of Damage do on their own.
====================
*/
void idCarvedPiece::Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location ) {
}
