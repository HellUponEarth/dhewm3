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
#include "Player.h"
#include "ai/AI.h"
#include "Carve.h"
#include "Dismember.h"

// Code Modification - Carving: see Carve.h
idCVar g_carve( "g_carve", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"shots, blades and explosions blow holes with flesh inside into monsters (0 = original). Costs a few ms of CPU time per hit" );
idCVar g_carveSplit( "g_carveSplit", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"a hole through a bone tears the body into two ragdolls (needs g_carve 1)" );
idCVar g_carveScale( "g_carveScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"size of the holes", 0.25f, 4.0f );
idCVar g_carveLiving( "g_carveLiving", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"living enemies get holes too and can lose arms; 0 = only the dead" );
idCVar g_carveBoneThickness( "g_carveBoneThickness", "0.35", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far past the bone a hole has to reach to cut it, as a share of the limb's thickness; lower = bodies come apart sooner", 0.0f, 2.0f );
idCVar g_carveMinDamage( "g_carveMinDamage", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"hits that do less damage than this leave no hole", 0.0f, 1000.0f );
idCVar g_carveMaxHoles( "g_carveMaxHoles", "40", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"holes one body can have; each one adds a few hundred triangles", 1, 200 );
idCVar g_carveMaxPieces( "g_carveMaxPieces", "48", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"torn off parts that can lie around in a level; bodies stop coming apart after that, nothing is removed", 0, 500 );
idCVar g_carvePerFrame( "g_carvePerFrame", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"holes cut per frame; the rest waits for the next frames", 1, 16 );

// Code Modification - Wound Detail
idCVar g_carveBlood( "g_carveBlood", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"blood splattered on the skin and clothes around a hole: how far it reaches (0 = none)", 0.0f, 2.0f );
idCVar g_carveDetail( "g_carveDetail", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"holes get a torn edge, and ribs show in chest wounds (0 = plain holes)" );
// End of Code Modification - Wound Detail

idCVar g_carveDebug( "g_carveDebug", "0", CVAR_GAME | CVAR_BOOL, "prints every hole and every cut" );

static const char *	OP_KEY			= "carve_op_";
static const char *	CUT_KEY			= "carve_cut_";		// + name of the joint below the cut
static const int	MAX_QUEUED		= 64;
static const int	MAX_OPENINGS	= 16;
static const int	MAX_STAINS		= 96;
static const int	MAX_STAINS_PER_BODY = 6;

idCarveManager		carveManager;

static idModelCarver *Carver( void ) {
	// asked once: the engine can't change while the game is loaded
	static idModelCarver *carver = NULL;
	static bool asked = false;
	if ( !asked ) {
		asked = true;
		modelCarverFunc_t getCarver = NULL;
		if ( common->GetAdditionalFunction( idCommon::FT_ModelCarver, (idCommon::FunctionPointer *)&getCarver, NULL ) && getCarver ) {
			carver = getCarver();
		}
	}
	return carver;
}

idCarveManager::idCarveManager( void ) {
	ignoreHits = false;
	warned = false;
}

void idCarveManager::Clear( void ) {
	hits.Clear();
	stains.Clear();
	ignoreHits = false;
}

/*
================
idCarveManager::CanCarve
================
*/
bool idCarveManager::CanCarve( idAnimatedEntity *ent ) {
	if ( !g_carve.GetBool() || gameLocal.isMultiplayer || !ent || ent->IsHidden() || ent->IsType( idPlayer::Type ) || !Carver() ) {
		return false;
	}
	if ( ent->IsType( idActor::Type ) && static_cast<idActor *>( ent )->health > 0 && !g_carveLiving.GetBool() ) {
		return false;
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	return ent->animator.ModelHandle() && re->hModel && re->joints && Carver()->CanCarve( re->hModel ) && ent->spawnArgs.GetBool( "carve", "1" );
}

/*
================
idCarveManager::Materials

What the inside of this body looks like. They come with the gore pack (mods/d3remaster).
================
*/
bool idCarveManager::Materials( idAnimatedEntity *ent, carveMaterials_t &materials ) {
	const char *model = ent->animator.ModelHandle()->Name();
	const bool human = idStr::FindText( model, "zomb", false ) >= 0 || idStr::FindText( model, "/zsec", false ) >= 0 ||
		idStr::FindText( model, "/zfat", false ) >= 0 || idStr::FindText( model, "/char", false ) >= 0 || idStr::FindText( model, "/npc", false ) >= 0;
	const char *stumpName = ent->spawnArgs.GetString( "mtr_carve_stump", human ? "d3remaster/gore/carve_stump_human" : "d3remaster/gore/carve_stump_demon" );
	const char *fleshName = ent->spawnArgs.GetString( "mtr_carve_flesh", "d3remaster/gore/carve_flesh" );
	materials.flesh = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, fleshName, false ) );
	materials.stump = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, stumpName, false ) );
	materials.bone = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, ent->spawnArgs.GetString( "mtr_carve_bone", "d3remaster/gore/carve_bone" ), false ) );
	materials.blood = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, ent->spawnArgs.GetString( "mtr_carve_blood", "d3remaster/gore/carve_blood" ), false ) );
	if ( materials.flesh && materials.stump ) {
		return true;
	}
	if ( !warned ) {
		warned = true;
		gameLocal.Warning( "g_carve needs the materials '%s' and '%s' from zz_d3remaster_gore.pk4", fleshName, stumpName );
	}
	return false;
}

/*
===============================================================================

	Hits

===============================================================================
*/

void idCarveManager::Hit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin, const idVec3 &localDir, const idDict &damageDef ) {
	if ( ignoreHits || !CanCarve( ent ) || joint < 0 || joint >= ent->GetRenderEntity()->numJoints ) {
		return;
	}
	const float damage = damageDef.GetFloat( "damage", "20" );
	if ( damage < g_carveMinDamage.GetFloat() && !damageDef.FindKey( "carve_radius" ) ) {
		return;
	}
	carveHit_t hit;
	hit.ent = ent;
	hit.joint = joint;
	hit.localOrigin = localOrigin;
	hit.localDir = localDir;
	hit.time = gameLocal.time;
	hit.hits = 1;
	// a damage def can say how it cuts: "carve_radius", "carve_shape" "sphere" / "box" / "blade"
	const float radius = damageDef.GetFloat( "carve_radius", va( "%f", 0.8f * idMath::Pow( damage, 1.0f / 3.0f ) ) );
	hit.volume = radius * radius * radius;
	const char *shape = damageDef.GetString( "carve_shape" );
	if ( !shape[0] && idStr::FindText( damageDef.GetString( "classname" ), "chainsaw", false ) >= 0 ) {
		shape = "blade";
	}
	hit.slab = idStr::Icmp( shape, "blade" ) == 0;
	hit.shape = hit.slab || idStr::Icmp( shape, "box" ) == 0 ? CARVE_BOX : CARVE_SPHERE;
	Add( ent, hit );
}

/*
================
idCarveManager::HitAttachment

Zombies have their head as a model of its own; hits on it are passed on to the body.
================
*/
void idCarveManager::HitAttachment( idAnimatedEntity *ent, idEntity *body, const trace_t &collision, const idVec3 &velocity, const char *damageDefName ) {
	const idDeclEntityDef *def = gameLocal.FindEntityDef( damageDefName, false );
	const jointHandle_t joint = CLIPMODEL_ID_TO_JOINT_HANDLE( collision.c.id );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !def || !g_bloodEffects.GetBool() || !body->spawnArgs.GetBool( "bleed" ) || !re->joints || joint < 0 || joint >= re->numJoints ) {
		return;
	}
	if ( body->health > 0 && !g_carveLiving.GetBool() ) {
		return;
	}
	const surfTypes_t type = collision.c.material ? collision.c.material->GetSurfaceType() : SURFTYPE_NONE;
	if ( type != SURFTYPE_NONE && type != SURFTYPE_FLESH ) {
		return;		// a helmet
	}
	const idMat3 toJoint = ( re->joints[joint].ToMat3() * re->axis ).Transpose();
	idVec3 dir = velocity;
	dir.Normalize();
	Hit( ent, joint, ( collision.c.point - re->origin - re->joints[joint].ToVec3() * re->axis ) * toJoint, dir * toJoint, def->dict );
}

void idCarveManager::Blast( idEntity *target, const idVec3 &origin, const idDict &damageDef, float damageScale ) {
	const float damage = damageDef.GetFloat( "damage", "20" ) * damageScale;
	if ( damage < Max( 10.0f, g_carveMinDamage.GetFloat() ) || !target || !target->IsType( idAnimatedEntity::Type ) ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	if ( !CanCarve( ent ) || !ent->spawnArgs.GetBool( "bleed" ) ) {
		return;
	}
	// where the blast looks at the body: a random point of it, so that a second one digs somewhere else
	const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
	const idVec3 size = bounds[1] - bounds[0];
	idVec3 end = bounds.GetCenter();
	end.x += gameLocal.random.CRandomFloat() * size.x * 0.15f;
	end.y += gameLocal.random.CRandomFloat() * size.y * 0.15f;
	end.z += gameLocal.random.CRandomFloat() * size.z * 0.3f;
	idVec3 dir = end - origin;
	if ( dir.Normalize() < 0.1f ) {
		return;
	}
	carveHit_t hit;
	// start outside the body: a rocket goes off on or inside the bounds, and a trace that starts inside the mesh only sees back faces
	const float back = Max( ( end - origin ).Length() + 8.0f, size.Length() );
	if ( TraceHit( ent, end - dir * back, end + dir * 64.0f, hit ) ) {
		const float radius = damageDef.GetFloat( "carve_radius", va( "%f", 1.2f * idMath::Pow( damage, 1.0f / 3.0f ) ) );
		hit.volume = radius * radius * radius;
		Add( ent, hit );
	}
}

/*
================
idCarveManager::TraceHit

Where a line hits the skin; false when it misses.
================
*/
bool idCarveManager::TraceHit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &end, carveHit_t &hit ) {
	modelTrace_t trace;
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( ent->GetModelDefHandle() < 0 || !gameRenderWorld->ModelTrace( trace, ent->GetModelDefHandle(), start, end, 0.0f ) ||
		trace.jointNumber < 0 || trace.jointNumber >= re->numJoints ) {
		return false;
	}
	const idMat3 axis = re->joints[trace.jointNumber].ToMat3() * re->axis;
	const idVec3 jointOrigin = re->origin + re->joints[trace.jointNumber].ToVec3() * re->axis;
	idVec3 dir = end - start;
	dir.Normalize();
	hit.ent = ent;
	hit.joint = (jointHandle_t)trace.jointNumber;
	hit.localOrigin = ( trace.point - jointOrigin ) * axis.Transpose();
	hit.localDir = dir * axis.Transpose();
	hit.time = gameLocal.time;
	hit.hits = 1;
	hit.shape = CARVE_SPHERE;
	hit.slab = false;
	return true;
}

/*
================
idCarveManager::Test
================
*/
void idCarveManager::Test( idEntity *target, float radius, const char *shape ) {
	idVec3 start, end;
	if ( target ) {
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
	carveHit_t hit;
	if ( !target || !target->IsType( idAnimatedEntity::Type ) || !CanCarve( static_cast<idAnimatedEntity *>( target ) ) ||
		!TraceHit( static_cast<idAnimatedEntity *>( target ), start, end, hit ) ) {
		gameLocal.Printf( "carveTest: nothing to carve there (%s)\n", target ? target->name.c_str() : "no entity" );
		return;
	}
	hit.volume = radius * radius * radius;
	hit.slab = idStr::Icmp( shape, "blade" ) == 0;
	hit.shape = hit.slab || idStr::Icmp( shape, "box" ) == 0 ? CARVE_BOX : CARVE_SPHERE;
	Add( static_cast<idAnimatedEntity *>( target ), hit );
}

/*
================
idCarveManager::Add

Pellets that arrive close together in the same frame are one big hole instead of ten small ones: it looks like
a shotgun and costs a tenth.
================
*/
void idCarveManager::Add( idAnimatedEntity *ent, const carveHit_t &newHit ) {
	carveHit_t hit = newHit;
	const renderEntity_t *re = ent->GetRenderEntity();
	const idMat3 axis = re->joints[hit.joint].ToMat3() * re->axis;
	const idVec3 jointOrigin = re->origin + re->joints[hit.joint].ToVec3() * re->axis;
	hit.origin = jointOrigin + hit.localOrigin * axis;

	for ( int i = 0; i < hits.Num(); i++ ) {
		carveHit_t &other = hits[i];
		if ( other.ent.GetEntity() != ent || other.time != hit.time || other.slab || hit.slab || ( other.origin - hit.origin ).LengthSqr() > 12.0f * 12.0f ) {
			continue;
		}
		const float share = hit.volume / ( hit.volume + other.volume );
		const idVec3 middle = other.origin + ( hit.origin - other.origin ) * share;
		const idMat3 otherAxis = re->joints[other.joint].ToMat3() * re->axis;
		const idVec3 otherOrigin = re->origin + re->joints[other.joint].ToVec3() * re->axis;
		other.localOrigin = ( middle - otherOrigin ) * otherAxis.Transpose();
		other.origin = middle;
		other.volume += hit.volume;
		other.shape = CARVE_BOX;
		other.hits++;
		return;
	}
	if ( hits.Num() < MAX_QUEUED ) {
		hits.Append( hit );
	}
}

void idCarveManager::Think( void ) {
	for ( int i = 0; i < g_carvePerFrame.GetInteger() && hits.Num(); i++ ) {
		const carveHit_t hit = hits[0];
		hits.RemoveIndex( 0 );
		Process( hit );
	}
}

/*
================
idCarveManager::Process
================
*/
void idCarveManager::Process( const carveHit_t &hit ) {
	idEntity *target = hit.ent.GetEntity();
	if ( !target || !target->IsType( idAnimatedEntity::Type ) ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	carveMaterials_t materials;
	if ( !CanCarve( ent ) || !Materials( ent, materials ) || ent->spawnArgs.GetInt( "carve_num" ) >= g_carveMaxHoles.GetInteger() ) {
		return;
	}
	idModelCarver *carver = Carver();
	idRenderModel *model = ent->GetRenderEntity()->hModel;

	// from the joint the shot hit into the bind pose
	idVec3 bindOrigin;
	idMat3 bindAxis;
	carver->BindPose( model, hit.joint, bindOrigin, bindAxis );
	idVec3 dir = hit.localDir * bindAxis;
	if ( dir.Normalize() < 0.1f ) {
		return;
	}
	const float radius = idMath::ClampFloat( 0.75f, 9.0f, idMath::Pow( hit.volume, 1.0f / 3.0f ) ) * g_carveScale.GetFloat();

	carveOp_t op;
	op.split = false;
	op.keepFar = false;
	op.fallback = 0;
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	op.cut = carveCut_t();
	op.hole.shape = hit.shape;
	op.hole.seed = gameLocal.random.RandomInt( 30000 );
	op.hole.noise = hit.slab ? 0.06f : 0.16f;
	if ( hit.slab ) {
		op.hole.extents.Set( radius * 1.4f, radius * 1.8f, radius * 0.35f );
	} else if ( hit.shape == CARVE_BOX ) {
		op.hole.extents.Set( radius * 1.4f, radius * 1.05f, radius * 0.85f );
	} else {
		op.hole.extents.Set( radius * 1.6f, radius, radius );
	}
	op.hole.extents.z = Max( op.hole.extents.z, 0.5f );
	op.hole.center = hit.localOrigin * bindAxis + bindOrigin + dir * ( op.hole.extents.x * 0.35f );
	op.hole.axis[0] = dir;
	idVec3 left, down;
	dir.NormalVectors( left, down );
	const float roll = gameLocal.random.RandomFloat() * idMath::TWO_PI;
	op.hole.axis[1] = left * idMath::Cos( roll ) + down * idMath::Sin( roll );
	op.hole.axis[2] = op.hole.axis[1].Cross( dir );

	// Code Modification - Wound Detail: kept in the operation, so a loaded game looks the same whatever the cvars are now
	op.hole.splat = 0.0f;
	if ( g_carveBlood.GetFloat() > 0.0f ) {
		// small wounds splash relatively far, but not even a rocket's hole paints more than a large monster
		const float side = Min( op.hole.extents.y, op.hole.extents.z );
		op.hole.splat = 1.0f + ( hit.slab ? 1.2f : idMath::ClampFloat( 0.7f, 2.4f, 9.0f / side ) ) * g_carveBlood.GetFloat();
	}
	op.hole.lip = g_carveDetail.GetBool() ? ( hit.slab ? 0.6f : 1.0f ) : 0.0f;
	op.hole.ribs.Zero();
	if ( g_carveDetail.GetBool() ) {
		Ribs( ent, hit.joint, op.hole.center, op.hole.ribs );
	}
	// End of Code Modification - Wound Detail

	// which bone is in the way has to be known before the chunk is gone
	carveCut_t cut;
	byte canCut[MAX_CARVE_JOINTS];
	bool haveCut = MayCut( ent, canCut ) && carver->FindCut( model, op.hole, g_carveBoneThickness.GetFloat(), canCut, cut );

	carveOpening_t openings[MAX_OPENINGS];
	int numOpenings;
	idRenderModel *carved = carver->Carve( model, &op, 1, materials, openings, MAX_OPENINGS, numOpenings );
	if ( carved ) {
		AddOp( ent->spawnArgs, op );
		SetModel( ent, carved );
		Bleed( ent, openings, numOpenings, 1.0f );
	}
	if ( g_carveDebug.GetBool() ) {
		gameLocal.Printf( "carve: %s in '%s' at %s, radius %.1f, %d hits, %d openings%s\n", carved ? "hole" : "no hole", ent->name.c_str(),
			ent->animator.GetJointName( hit.joint ), radius, hit.hits, numOpenings, haveCut ? ", bone hit" : "" );
	}

	if ( haveCut && carver->CheckCut( ent->GetRenderEntity()->hModel, cut ) ) {
		const renderEntity_t *re = ent->GetRenderEntity();
		const idVec3 worldDir = hit.localDir * re->joints[hit.joint].ToMat3() * re->axis;
		Split( static_cast<idAFEntity_Base *>( ent ), cut, worldDir, 40.0f + radius * 15.0f );
	}
}

// Code Modification - Wound Detail
/*
================
idCarveManager::Ribs

Whether there are ribs at a place in the bind pose, and which way they are stacked. The game knows where the
chest and the head are from the monster's damage zones; the ribs are in the upper part of the line between
them, the rest is belly. The result stays in the spawnArgs, because a part that came off has no damage zones.
================
*/
void idCarveManager::Ribs( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &center, idVec3 &ribs ) {
	if ( !ent->spawnArgs.GetBool( "carve_ribs", "1" ) ) {
		return;
	}
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const idRenderModel *model = ent->GetRenderEntity()->hModel;
	idActor *actor = ent->IsType( idActor::Type ) ? static_cast<idActor *>( ent ) : NULL;
	if ( actor && idStr::Icmp( actor->GetDamageGroup( joint ), "chest" ) != 0 ) {
		return;
	}
	if ( actor && !ent->spawnArgs.FindKey( "carve_spine" ) ) {
		int neck = -1;
		for ( int j = 0; j < modelDef->NumJoints() && neck < 0; j++ ) {
			if ( idStr::Icmp( actor->GetDamageGroup( j ), "head" ) == 0 ) {
				neck = j;
			}
		}
		int waist = -1;
		for ( int j = neck; j >= 0; j = modelDef->JointParents()[j] ) {
			if ( idStr::Icmp( actor->GetDamageGroup( j ), "chest" ) == 0 ) {
				waist = j;
			}
		}
		idVec3 top( 0.0f, 0.0f, 0.0f ), bottom( 0.0f, 0.0f, 0.0f );
		idMat3 axis;
		if ( neck >= 0 && waist >= 0 ) {
			Carver()->BindPose( model, neck, top, axis );
			Carver()->BindPose( model, waist, bottom, axis );
		}
		ent->spawnArgs.Set( "carve_spine", va( "%f %f %f %f %f %f", bottom.x, bottom.y, bottom.z, top.x, top.y, top.z ) );
	}
	idVec3 bottom( 0.0f, 0.0f, 0.0f ), top( 0.0f, 0.0f, 0.0f );
	sscanf( ent->spawnArgs.GetString( "carve_spine" ), "%f %f %f %f %f %f", &bottom.x, &bottom.y, &bottom.z, &top.x, &top.y, &top.z );
	idVec3 spine = top - bottom;
	const float length = spine.Normalize();
	if ( length < 6.0f ) {
		return;
	}
	const float along = ( center - bottom ) * spine;
	const float beside = ( center - bottom - spine * along ).Length();
	if ( along > length * 0.35f && along < length * 1.05f && ( actor || beside < length * 0.6f ) ) {
		ribs = spine * idMath::ClampFloat( 1.6f, 4.5f, length * 0.115f );
	}
}
// End of Code Modification - Wound Detail

/*
================
idCarveManager::Bleed
================
*/
void idCarveManager::Bleed( idAnimatedEntity *ent, const carveOpening_t *openings, int numOpenings, float flowScale ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	const char *splat = ent->spawnArgs.RandomPrefix( "mtr_wound_flesh", gameLocal.random );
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
		wound.flow = idMath::ClampFloat( 1.0f, 10.0f, o.radius * o.radius * 0.2f * flowScale );
		wound.seconds = 4.0f + o.radius * 1.5f;
		bloodFluid.AddWound( wound );
		// a new model starts without the blood that was projected on the old one
		if ( i < 2 && splat[0] && g_carveBlood.GetFloat() <= 0.0f ) {		// Code Modification - Wound Detail: g_carveBlood is a better one
			AddStain( ent, wound, 12.0f + o.radius * 5.0f, declManager->FindMaterial( splat ) );
		}
	}
}

/*
===============================================================================

	Cutting a body in two

===============================================================================
*/

/*
================
idCarveManager::MayCut

Bones that lead to at least one body of the ragdoll can break. Ribs, fingers and helper joints can't: a part
without a body of its own would have nothing to fall down with.
================
*/
bool idCarveManager::MayCut( idAnimatedEntity *target, byte *canCut ) {
	if ( !g_carveSplit.GetBool() || !target->IsType( idAFEntity_Base::Type ) || !target->spawnArgs.GetBool( "dismember", "1" ) ) {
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
	if ( pieces >= g_carveMaxPieces.GetInteger() ) {
		return false;
	}

	const idAF &af = ent->af;
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();
	if ( numJoints > MAX_CARVE_JOINTS || af.jointBody.Num() < numJoints ) {
		return false;
	}
	memset( canCut, 0, MAX_CARVE_JOINTS );
	bool any = false;
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		// never above the body the whole figure hangs on
		if ( af.jointMods[b].bodyId == 0 ) {
			continue;
		}
		for ( int j = af.jointMods[b].jointHandle; j > 0; j = parents[j] ) {
			canCut[j] = 1;
			any = true;
		}
	}
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		if ( af.jointMods[b].bodyId == 0 ) {
			for ( int j = af.jointMods[b].jointHandle; j >= 0; j = parents[j] ) {
				canCut[j] = 0;
			}
		}
	}
	if ( actor && actor->health > 0 ) {
		// the living only lose arms; what kills them is up to their health
		for ( int j = 0; j < numJoints; j++ ) {
			const char *group = canCut[j] ? actor->GetDamageGroup( j ) : "";
			if ( idStr::Icmp( group, "left_arm" ) != 0 && idStr::Icmp( group, "right_arm" ) != 0 ) {
				canCut[j] = 0;
			}
		}
	}
	return any;
}

// "|a|b|" lists of body names; names can contain spaces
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

// The collision box for what is left of a bone: a bit smaller than the skin, like the boxes of the .af files,
// because the skin is round and a box is not.
static void SetCarveBox( idDict &args, const char *bodyName, const idBounds &skin ) {
	idBounds box;
	const idVec3 center = skin.GetCenter();
	for ( int i = 0; i < 3; i++ ) {
		const float half = Max( ( skin[1][i] - skin[0][i] ) * 0.5f * 0.85f, 1.5f );
		box[0][i] = center[i] - half;
		box[1][i] = center[i] + half;
	}
	args.Set( va( "carve_box_%s", bodyName ), va( "%f %f %f %f %f %f", box[0].x, box[0].y, box[0].z, box[1].x, box[1].y, box[1].z ) );
}

/*
================
idCarveManager::Split
================
*/
bool idCarveManager::Split( idAFEntity_Base *ent, const carveCut_t &cut, const idVec3 &dir, float push ) {
	idModelCarver *carver = Carver();
	carveMaterials_t materials;
	if ( !Materials( ent, materials ) ) {
		return false;
	}
	// a body that is cut in two doesn't finish its death animation
	if ( ent->IsType( idActor::Type ) && ent->health <= 0 && !ent->af.IsActive() ) {
		static_cast<idActor *>( ent )->StartRagdoll();
	}
	idAF &af = ent->af;
	idRenderModel *model = ent->GetRenderEntity()->hModel;
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();

	byte farJoint[MAX_CARVE_JOINTS];
	byte cutBodyJoint[MAX_CARVE_JOINTS];
	memset( farJoint, 0, sizeof( farJoint ) );
	memset( cutBodyJoint, 0, sizeof( cutBodyJoint ) );
	for ( int j = 0; j < numJoints; j++ ) {
		farJoint[j] = j == cut.child || ( parents[j] >= 0 && farJoint[ parents[j] ] );
	}
	// the body the bone belongs to: the nearest one above the cut that moves a joint above the cut
	int cutBody = 0;
	int cutBodyMod = -1;
	for ( int p = cut.joint; p >= 0; p = parents[p] ) {
		const int body = Max( af.jointBody[p], 0 );
		bool above = false;
		for ( int b = 0; b < af.jointMods.Num(); b++ ) {
			above |= af.jointMods[b].bodyId == body && !farJoint[ af.jointMods[b].jointHandle ];
		}
		if ( above ) {
			cutBody = body;
			break;
		}
	}
	for ( int j = 0; j < numJoints; j++ ) {
		cutBodyJoint[j] = af.jointBody[j] == cutBody;
	}
	cutBodyJoint[cut.joint] = 1;

	// which ragdoll bodies go where. The body of the bone that was cut stays with both halves, each with a
	// box around what is left of it.
	idStrList nearBodies, farBodies;
	idStr farBase;
	int farBaseJoint = MAX_CARVE_JOINTS;
	for ( int b = 0; b < af.jointMods.Num(); b++ ) {
		const idStr &name = af.physicsObj.GetBody( af.jointMods[b].bodyId )->GetName();
		const int joint = af.jointMods[b].jointHandle;
		if ( af.jointMods[b].bodyId == cutBody ) {
			cutBodyMod = joint;
		} else if ( farJoint[joint] ) {
			farBodies.Append( name );
			if ( joint < farBaseJoint ) {
				farBaseJoint = joint;
				farBase = name;
			}
		} else {
			nearBodies.Append( name );
		}
	}
	if ( cutBodyMod < 0 ) {
		return false;
	}
	const idStr cutName = af.physicsObj.GetBody( cutBody )->GetName();
	const bool farKeepsCutBody = farBodies.Num() == 0 || cut.farOwnVerts >= 6;

	carveOp_t op;
	memset( &op.hole, 0, sizeof( op.hole ) );
	op.split = true;
	op.cut = cut;
	op.keepFar = false;
	op.fallback = cut.joint;
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	carveOp_t farOp = op;
	farOp.keepFar = true;
	farOp.fallback = farKeepsCutBody ? cut.joint : cut.child;
	for ( int j = 0; j < numJoints; j++ ) {
		if ( !farJoint[j] ) {
			op.SetKeepJoint( j );
		}
		if ( farJoint[j] || ( farKeepsCutBody && cutBodyJoint[j] ) ) {
			farOp.SetKeepJoint( j );
		}
	}

	carveOpening_t nearOpenings[MAX_OPENINGS], farOpenings[MAX_OPENINGS];
	int numNear, numFar;
	idRenderModel *nearModel = carver->Carve( model, &op, 1, materials, nearOpenings, MAX_OPENINGS, numNear );
	idRenderModel *farModel = carver->Carve( model, &farOp, 1, materials, farOpenings, MAX_OPENINGS, numFar );
	if ( !nearModel || !farModel ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		return false;
	}
	idBounds nearBox, farBox;
	const int nearBoxVerts = carver->JointBounds( nearModel, cutBodyJoint, cutBodyMod, nearBox );
	const int farBoxVerts = carver->JointBounds( farModel, cutBodyJoint, cutBodyMod, farBox );
	idVec3 bindOrigin;
	idMat3 bindAxis;
	carver->BindPose( model, cut.joint, bindOrigin, bindAxis );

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
	args.Set( "articulatedFigure", ent->GetAFName() );
	args.Set( "model", modelDef->GetName() );
	args.SetBool( "noclipmodel", true );
	args.SetVector( "origin", re->origin );
	args.SetMatrix( "rotation", re->axis );
	idEntity *spawned = gameLocal.SpawnEntityType( idCarvedPiece::Type, &args );
	if ( !spawned || !spawned->IsType( idCarvedPiece::Type ) ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		return false;
	}
	idCarvedPiece *piece = static_cast<idCarvedPiece *>( spawned );
	renderEntity_t *pieceEnt = piece->GetRenderEntity();
	pieceEnt->customSkin = re->customSkin;
	memcpy( pieceEnt->shaderParms, re->shaderParms, sizeof( pieceEnt->shaderParms ) );
	pieceEnt->noShadow = re->noShadow;

	// the far half: its own list of what is missing
	AddOp( piece->spawnArgs, farOp );
	for ( int i = 0; i < nearBodies.Num(); i++ ) {
		AddBodyName( piece->spawnArgs, nearBodies[i] );
	}
	if ( farKeepsCutBody ) {
		piece->spawnArgs.Set( "carve_base", cutName );
		if ( farBoxVerts >= 6 ) {
			SetCarveBox( piece->spawnArgs, cutName, farBox );
		}
	} else {
		AddBodyName( piece->spawnArgs, cutName );
		piece->spawnArgs.Set( "carve_base", farBase );
	}
	piece->af.SetAnimator( piece->GetAnimator() );
	if ( !piece->af.Load( piece, ent->GetAFName() ) ) {
		carver->Free( nearModel );
		carver->Free( farModel );
		piece->PostEventMS( &EV_Remove, 0 );
		return false;
	}
	SetModel( piece, farModel );
	piece->af.Start();
	piece->af.SetJointFrames( frames );
	piece->spawnOrigin = re->origin;
	piece->spawnAxis = re->axis;

	// the near half
	AddOp( ent->spawnArgs, op );
	ent->spawnArgs.SetBool( va( "%s%s", CUT_KEY, ent->animator.GetJointName( (jointHandle_t)cut.child ) ), true );
	for ( int i = 0; i < farBodies.Num(); i++ ) {
		AddBodyName( ent->spawnArgs, farBodies[i] );
	}
	if ( nearBoxVerts >= 6 ) {
		SetCarveBox( ent->spawnArgs, cutName, nearBox );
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
	const idVec3 kick = pushDir * push + cutDir * ( push * 0.5f ) + idVec3( 0.0f, 0.0f, push * 0.5f );
	const idVec3 spin( gameLocal.random.CRandomFloat() * 4.0f, gameLocal.random.CRandomFloat() * 4.0f, gameLocal.random.CRandomFloat() * 4.0f );
	idPhysics_AF *physics = piece->GetAFPhysics();
	for ( int i = 0; i < physics->GetNumBodies(); i++ ) {
		physics->SetLinearVelocity( physics->GetLinearVelocity( i ) + kick, i );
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
	for ( int i = 0; i < stains.Num(); i++ ) {
		if ( stains[i].ent.GetEntity() == ent && stains[i].joint < numJoints && farJoint[ stains[i].joint ] ) {
			stains[i].ent = piece;
			DrawStain( stains[i] );
		}
	}
	piece->BecomeActive( TH_THINK );

	// weapons, heads and whatever else hangs on the part that came off goes with it
	idEntity *next;
	for ( idEntity *bound = ent->GetNextTeamEntity(); bound != NULL; bound = next ) {
		next = bound->GetNextTeamEntity();
		if ( bound->GetBindMaster() != ent || bound->GetBindJoint() == INVALID_JOINT || bound->GetBindJoint() >= numJoints || !farJoint[ bound->GetBindJoint() ] ) {
			continue;
		}
		const jointHandle_t joint = bound->GetBindJoint();
		bound->Unbind();
		bound->BindToJoint( piece, joint, true );
		if ( bound->IsType( idAFAttachment::Type ) ) {
			idAFAttachment *head = static_cast<idAFAttachment *>( bound );
			head->body = piece;
			head->attachJoint = joint;
			if ( head->combatModel ) {
				head->combatModel->SetOwner( piece );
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
	bloodFluid.MoveWounds( ent, piece, moved );
	bloodWound_t wound;
	wound.joint = (jointHandle_t)cut.joint;
	wound.origin = cutOrigin;
	wound.radius = numNear ? nearOpenings[0].radius : 3.0f;
	wound.flow = 10.0f;
	wound.seconds = 12.0f;
	wound.ent = ent;
	wound.dir = cutDir;
	bloodFluid.AddWound( wound );
	wound.ent = piece;
	wound.joint = (jointHandle_t)farOp.fallback;
	wound.dir = -cutDir;
	bloodFluid.AddWound( wound );
	bloodFluid.Burst( cutOrigin, pushDir, 0.8f, 180.0f, 8.0f );
	const char *splat = ent->spawnArgs.GetString( "mtr_splat_flesh", "textures/decals/dsplat2" );
	goreManager.AddTrail( piece, 8.0f, splat[0] ? splat : "textures/decals/dsplat2" );
	ent->UpdateVisuals();
	// Code Modification - Guts: a body that is torn in half empties itself
	if ( ent->IsType( idActor::Type ) && idStr::Icmp( static_cast<idActor *>( ent )->GetDamageGroup( cut.child ), "chest" ) == 0 ) {
		idDismember::SpillGuts( static_cast<idActor *>( ent ), (jointHandle_t)cut.joint, dir );
	}
	// End of Code Modification - Guts
	if ( g_carveDebug.GetBool() ) {
		gameLocal.Printf( "carve: '%s' cut at %s, %d ragdoll bodies left; '%s' came off with %d\n", ent->name.c_str(),
			ent->animator.GetJointName( (jointHandle_t)cut.child ), ent->GetAFPhysics()->GetNumBodies(), piece->name.c_str(), physics->GetNumBodies() );
	}
	return true;
}

/*
================
idCarveManager::SeverLimb
================
*/
bool idCarveManager::SeverLimb( idActor *actor, jointHandle_t root, const idVec3 &dir ) {
	byte canCut[MAX_CARVE_JOINTS];
	if ( !CanCarve( actor ) || root <= 0 ) {
		return false;
	}
	// the caller decided that this limb comes off, alive or not
	const int health = actor->health;
	actor->health = 0;
	const bool may = MayCut( actor, canCut );
	actor->health = health;
	carveCut_t cut;
	if ( !may || !Carver()->CutAtJoint( actor->GetRenderEntity()->hModel, root, gameLocal.random.RandomInt( 30000 ), cut ) || !canCut[cut.child] ) {
		return false;
	}
	return Split( actor, cut, dir, 130.0f );
}

bool idCarveManager::IsSevered( idAnimatedEntity *ent, jointHandle_t root ) const {
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
	if ( !modelDef ) {
		return false;
	}
	for ( const idKeyValue *kv = ent->spawnArgs.MatchPrefix( CUT_KEY ); kv; kv = ent->spawnArgs.MatchPrefix( CUT_KEY, kv ) ) {
		const jointHandle_t child = ent->animator.GetJointHandle( kv->GetKey().c_str() + idStr::Length( CUT_KEY ) );
		if ( child != INVALID_JOINT && ( child == root || modelDef->JointParents()[child] == root ) ) {
			return true;
		}
	}
	return false;
}

bool idCarveManager::IsCutOff( idAnimatedEntity *ent, jointHandle_t joint ) const {
	const idDeclModelDef *modelDef = ent->animator.ModelDef();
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

void idCarveManager::SetModel( idAnimatedEntity *ent, idRenderModel *model ) {
	idRenderModel *old = ent->carvedModel;
	ent->carvedModel = model;
	ent->GetRenderEntity()->hModel = model;
	// the renderer has to let go of the old model before it is freed
	if ( ent->GetModelDefHandle() != -1 ) {
		gameRenderWorld->UpdateEntityDef( ent->GetModelDefHandle(), ent->GetRenderEntity() );
	}
	if ( old ) {
		Carver()->Free( old );
	}
	ent->UpdateVisuals();
	for ( int i = 0; i < stains.Num(); i++ ) {
		if ( stains[i].ent.GetEntity() == ent ) {
			DrawStain( stains[i] );
		}
	}
}

/*
================
idCarveManager::AddStain

Blood on the skin belongs to the model it was projected on. The last splashes of each body are remembered, so
that the next hole doesn't wipe it clean.
================
*/
void idCarveManager::AddStain( idAnimatedEntity *ent, const bloodWound_t &wound, float size, const idMaterial *material ) {
	const renderEntity_t *re = ent->GetRenderEntity();
	const idMat3 axis = re->joints[wound.joint].ToMat3() * re->axis;
	carveStain_t stain;
	stain.ent = ent;
	stain.joint = wound.joint;
	stain.origin = ( wound.origin - re->origin - re->joints[wound.joint].ToVec3() * re->axis ) * axis.Transpose();
	stain.dir = -wound.dir * axis.Transpose();
	stain.size = size;
	stain.material = material;
	int count = 0;
	for ( int i = stains.Num() - 1; i >= 0; i-- ) {
		if ( !stains[i].ent.IsValid() || ( stains[i].ent.GetEntity() == ent && ++count >= MAX_STAINS_PER_BODY ) ) {
			stains.RemoveIndex( i );
		}
	}
	if ( stains.Num() >= MAX_STAINS ) {
		stains.RemoveIndex( 0 );
	}
	stains.Append( stain );
	DrawStain( stain );
}

void idCarveManager::DrawStain( const carveStain_t &stain ) {
	// Code Modification - Blood Fluid: no painted blood while the 3D blood is the only one
	if ( bloodFluid.Replaces() ) {
		return;
	}
	// End of Code Modification - Blood Fluid
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( stain.ent.GetEntity() );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( stain.joint < 0 || stain.joint >= re->numJoints ) {
		return;
	}
	const idMat3 axis = re->joints[stain.joint].ToMat3() * re->axis;
	ent->idEntity::ProjectOverlay( re->origin + re->joints[stain.joint].ToVec3() * re->axis + stain.origin * axis, stain.dir * axis, stain.size, stain.material->GetName() );
}

void idCarveManager::FreeModel( idAnimatedEntity *ent ) {
	if ( ent->carvedModel && Carver() ) {
		Carver()->Free( ent->carvedModel );
	}
	ent->carvedModel = NULL;
}

void idCarveManager::Forget( idAnimatedEntity *ent ) {
	if ( !ent->carvedModel ) {
		return;		// also while a savegame or a new piece still has to cut its holes
	}
	FreeModel( ent );
	for ( int i = ent->spawnArgs.GetInt( "carve_num" ) - 1; i >= 0; i-- ) {
		ent->spawnArgs.Delete( va( "%s%d", OP_KEY, i ) );
	}
	ent->spawnArgs.Delete( "carve_num" );
	ent->spawnArgs.Delete( "carve_spine" );
}

void idCarveManager::Restore( idAnimatedEntity *ent ) {
	const int num = ent->spawnArgs.GetInt( "carve_num" );
	carveMaterials_t materials;
	if ( num <= 0 || !Carver() || !ent->animator.ModelHandle() || !Materials( ent, materials ) ) {
		return;
	}
	idList<carveOp_t> ops;
	for ( int i = 0; i < num; i++ ) {
		carveOp_t op;
		if ( ReadOp( ent->spawnArgs.GetString( va( "%s%d", OP_KEY, i ) ), op ) ) {
			ops.Append( op );
		}
	}
	int numOpenings;
	idRenderModel *model = Carver()->Carve( ent->animator.ModelHandle(), ops.Ptr(), ops.Num(), materials, NULL, 0, numOpenings );
	if ( model ) {
		SetModel( ent, model );
	}
}

void idCarveManager::AddOp( idDict &args, const carveOp_t &op ) {
	const int num = args.GetInt( "carve_num" );
	idStr text;
	if ( !op.split ) {
		const carveHole_t &h = op.hole;
		text = va( "hole %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %.9g %.9g %.9g %.9g %.9g", h.shape, h.center.x, h.center.y, h.center.z,
			h.axis[0].x, h.axis[0].y, h.axis[0].z, h.axis[1].x, h.axis[1].y, h.axis[1].z, h.axis[2].x, h.axis[2].y, h.axis[2].z,
			h.extents.x, h.extents.y, h.extents.z, h.noise, h.seed, h.splat, h.lip, h.ribs.x, h.ribs.y, h.ribs.z );
	} else {
		const carveCut_t &c = op.cut;
		text = va( "cut %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %d %.9g %d %d %d ", c.joint, c.child,
			c.point.x, c.point.y, c.point.z, c.normal.x, c.normal.y, c.normal.z, c.gapStart.x, c.gapStart.y, c.gapStart.z,
			c.gapEnd.x, c.gapEnd.y, c.gapEnd.z, c.boneAtStart, c.boneAtEnd, c.boneRadius, c.seed, op.keepFar, op.fallback );
		for ( int i = 0; i < MAX_CARVE_JOINTS / 8; i++ ) {
			text += va( "%02x", op.keepJoint[i] );
		}
	}
	args.Set( va( "%s%d", OP_KEY, num ), text );
	args.SetInt( "carve_num", num + 1 );
}

bool idCarveManager::ReadOp( const char *text, carveOp_t &op ) {
	memset( &op.hole, 0, sizeof( op.hole ) );
	memset( op.keepJoint, 0, sizeof( op.keepJoint ) );
	op.cut = carveCut_t();
	op.keepFar = false;
	op.fallback = 0;
	carveHole_t &h = op.hole;
	op.split = false;
	// the last five are missing in older savegames
	if ( sscanf( text, "hole %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d %f %f %f %f %f", &h.shape, &h.center.x, &h.center.y, &h.center.z,
			&h.axis[0].x, &h.axis[0].y, &h.axis[0].z, &h.axis[1].x, &h.axis[1].y, &h.axis[1].z, &h.axis[2].x, &h.axis[2].y, &h.axis[2].z,
			&h.extents.x, &h.extents.y, &h.extents.z, &h.noise, &h.seed,
			&h.splat, &h.lip, &h.ribs.x, &h.ribs.y, &h.ribs.z ) >= 18 ) {
		return h.extents.x > 0.0f && h.extents.y > 0.0f && h.extents.z > 0.0f;
	}
	carveCut_t &c = op.cut;
	int start, end, keepFar;
	char mask[MAX_CARVE_JOINTS / 4 + 1];
	op.split = true;
	assert( MAX_CARVE_JOINTS / 4 == 64 );
	if ( sscanf( text, "cut %d %d %f %f %f %f %f %f %f %f %f %f %f %f %d %d %f %d %d %d %64s", &c.joint, &c.child,
			&c.point.x, &c.point.y, &c.point.z, &c.normal.x, &c.normal.y, &c.normal.z, &c.gapStart.x, &c.gapStart.y, &c.gapStart.z,
			&c.gapEnd.x, &c.gapEnd.y, &c.gapEnd.z, &start, &end, &c.boneRadius, &c.seed, &keepFar, &op.fallback, mask ) != 21 ) {
		return false;
	}
	c.boneAtStart = start != 0;
	c.boneAtEnd = end != 0;
	op.keepFar = keepFar != 0;
	for ( int i = 0; i < MAX_CARVE_JOINTS / 8; i++ ) {
		unsigned int value = 0;
		if ( sscanf( mask + i * 2, "%2x", &value ) != 1 ) {
			return false;
		}
		op.keepJoint[i] = (byte)value;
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

void idCarvedPiece::Spawn( void ) {
	// the rest is up to idCarveManager::Split, which knows the body it came from
	fl.takedamage = true;
}

void idCarvedPiece::Save( idSaveGame *savefile ) const {
}

void idCarvedPiece::Restore( idRestoreGame *savefile ) {
	// idAF loaded the contents from its file again
	af.GetPhysics()->SetContents( 0 );
}

// It has no health to lose. Hits still push it, bleed and carve it, which the callers of Damage do on their own.
void idCarvedPiece::Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location ) {
}
// End of Code Modification - Carving
