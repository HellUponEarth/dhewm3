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
#include "framework/FileSystem.h"

#include "gamesys/SysCvar.h"
#include "Actor.h"
#include "Guts.h"	// Code Modification - Guts
#include "AFEntity.h"
#include "Game_local.h"
#include "Gore.h"
#include "ai/AI.h"
#include "Dismember.h"
#include "Bleeding.h"	// Code Modification - Bleed Damage
#include "Carve.h"	// Code Modification - Carving

// Code Modification - Dismemberment
extern idCVar g_keepCorpses;	// Code Modification - Keep Corpses (ai/AI_events.cpp)
// Code Modification - Gore Defaults: the gore used to be switched on by the d3remaster mod's config, which
// was removed; heavy gore (4x blood, dismemberment, limb damage, red mist, kept corpses) is now the game's own default
idCVar g_dismember( "g_dismember", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"heads, arms and legs come off enemies that are killed or shot after death (0 = original)" );
idCVar g_dismemberDamage( "g_dismemberDamage", "60", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"damage a limb has to take (in total) before it comes off a dead enemy", 1.0f, 1000.0f );

// Code Modification - Limb Damage
idCVar g_limbDamage( "g_limbDamage", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"locational damage: limbs come off living enemies, fly off bleeding, some limbs kill outright, "
	"needs g_dismember 1; 0 = limbs only come off the dead" );
idCVar g_limbHealth( "g_limbHealth", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"damage a limb of a living enemy takes before it comes off, as a fraction of the enemy's full health", 0.05f, 5.0f );
idCVar g_limbKillZones( "g_limbKillZones", "head legs", CVAR_GAME | CVAR_ARCHIVE,
	"damage zones (head left_arm right_arm legs) whose loss kills an enemy outright, bosses too; "
	"a monster def can say \"limb_kill_<zone>\" \"0\"/\"1\"" );
// Code Modification - Guts: these were g_gutDamage .35 and g_gutJoints and needed g_dismember and g_limbDamage.
// Saved configs keep the values of old defaults (0 for those two), so nobody saw guts: new names, no such needs.
idCVar g_guts( "g_guts", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"guts pour out of enemies that are hit in the belly, killed by a hit to the body or torn in half (0 = never)" );
idCVar g_gutsHealth( "g_gutsHealth", "0.1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"damage to the belly before the guts come out, as a fraction of the enemy's full health; chest hits count half", 0.0f, 5.0f );
idCVar g_gutsCount( "g_gutsCount", "3", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"strands that pour out at a time", 1, 8 );
idCVar g_gutsMax( "g_gutsMax", "24", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"strands that can lie around; the oldest one goes when there are more", 1, 64 );
idCVar g_gutsJoints( "g_gutsJoints", "waist stomach belly abdomen hips pelvis spine1 spine_1 spine_2 lowerback", CVAR_GAME | CVAR_ARCHIVE,
	"joint names (parts of names, any case) that count as the belly" );
// End of Code Modification - Guts
idCVar g_limbGibHead( "g_limbGibHead", "moveable_item_head_pork", CVAR_GAME | CVAR_ARCHIVE,
	"entityDef thrown when a head comes off (a monster def's \"def_limb_head\" wins)" );
idCVar g_limbGibArm( "g_limbGibArm", "moveable_item_rup_arm_pork", CVAR_GAME | CVAR_ARCHIVE,
	"entityDef thrown when an arm comes off (\"def_limb_left_arm\" / \"def_limb_right_arm\" win)" );
idCVar g_limbGibLeg( "g_limbGibLeg", "moveable_item_lup_leg_pork", CVAR_GAME | CVAR_ARCHIVE,
	"entityDef thrown when a leg comes off (\"def_limb_legs\" wins)" );
// Code Modification - Guts: was g_gutGib; configs saved before the intestines existed still name the stock pork piece
idCVar g_gutsGib( "g_gutsGib", "d3remaster_gibs_intestines", CVAR_GAME | CVAR_ARCHIVE,
	"entityDef of the guts that spill out: the remaster's intestines; without it the stock "
	"moveable_item_left_waist_pork (\"def_guts\" wins; empty = blood only)" );
static const char *GUT_GIB_FALLBACK = "moveable_item_left_waist_pork";
idCVar g_limbGibTime( "g_limbGibTime", "60", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"seconds a severed limb stays on the floor", 1.0f, 600.0f );
idCVar g_limbBleedTime( "g_limbBleedTime", "8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"seconds a severed limb trails blood", 0.0f, 60.0f );
idCVar g_limbThrowSpeed( "g_limbThrowSpeed", "260", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"speed a severed limb flies off at", 0.0f, 2000.0f );
// Code Modification - Explosive Gore
// Code Modification - Keep Corpses: 1 used to be the red mist that hides the body. The user wants every body
// to stay exactly where it fell (2026-12-24), so 1, the value saved in existing configs, now tears the body
// open and leaves it; the red mist moved to 2.
idCVar g_goreExplode( "g_goreExplode", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"barrels, rockets and grenades that kill an enemy (or hit a corpse): 0 = original, 1 = tear the body open "
	"(limbs and guts fly, blood everywhere, the body stays), 2 = burst it into a red mist (the body is gone)", 0, 2 );
// End of Code Modification - Keep Corpses
idCVar g_goreExplodeDamage( "g_goreExplodeDamage", "40", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"least splash damage of one explosion that bursts a dead enemy", 1.0f, 1000.0f );
// End of Code Modification - Explosive Gore
// End of Code Modification - Limb Damage

static const char *limbGroups[] = { "head", "left_arm", "right_arm", "legs" };
static const int NUM_LIMB_GROUPS = sizeof( limbGroups ) / sizeof( limbGroups[0] );

// joints that were cut off, as joint names separated by spaces
static const char *SEVERED_KEY = "remaster_severed";
// Code Modification - Guts: how often the guts came out
static const char *GUTS_KEY = "remaster_guts";
// End of Code Modification - Limb Damage

// Code Modification - Guts
static const int	MAX_GUT_SPILLS = 3;		// per monster
// End of Code Modification - Guts

/*
=====================
idDismember::Damage
=====================
*/
void idDismember::Damage( idActor *actor, idEntity *inflictor, idEntity *attacker, const idVec3 &dir, int damage, int location ) {
	if ( gameLocal.isMultiplayer || !actor || damage <= 0 || location == INVALID_JOINT ) {
		return;
	}
	if ( !actor->IsType( idAI::Type ) || !actor->GetAnimator()->ModelDef() ) {
		return;
	}
	// Code Modification - Limb Damage: every monster with head, arm or leg damage zones takes part.
	// The first version asked for mtr_splat_flesh and gib, which most stock monster defs (imp, hell
	// knight, the bosses) do not set, so they never lost a limb. Bots have no such zones; a def can
	// still say "dismember" "0".
	if ( !actor->spawnArgs.GetBool( "dismember", "1" ) ) {
		return;
	}
	// End of Code Modification - Limb Damage

	const char *group = actor->GetDamageGroup( location );
	const bool alive = actor->health > 0;

	// Code Modification - Guts
	GutDamage( actor, dir, damage, location );
	if ( !g_dismember.GetBool() ) {
		return;
	}
	// End of Code Modification - Guts

	int limb;
	for ( limb = 0; limb < NUM_LIMB_GROUPS; limb++ ) {
		if ( idStr::Icmp( group, limbGroups[limb] ) == 0 ) {
			break;
		}
	}
	if ( limb == NUM_LIMB_GROUPS ) {
		return;
	}

	// legs are one damage zone for both legs, so the total is kept per joint chain instead
	const jointHandle_t root = LimbRoot( actor, location, group );
	if ( root == INVALID_JOINT || actor->GetAnimator()->IsJointCollapsed( root ) ||
		carveManager.IsSevered( actor, root ) ) {	// Code Modification - Carving
		return;
	}
	const char *jointName = actor->GetAnimator()->GetJointName( root );
	const idStr key = va( "remaster_limbdamage_%s", jointName );
	const float total = actor->spawnArgs.GetFloat( key ) + damage;
	actor->spawnArgs.SetFloat( key, total );

	// Code Modification - Limb Damage: living enemies lose a limb once it took its share of their
	// health; the dead keep the first version's fixed amount
	float needed = g_dismemberDamage.GetFloat();
	if ( alive ) {
		if ( !g_limbDamage.GetBool() ) {
			return;
		}
		needed = g_limbHealth.GetFloat() * FullHealth( actor );
	}
	if ( total < needed ) {
		return;
	}
	Sever( actor, root, dir, group );

	// losing this limb kills, whatever is left of the health bar
	if ( alive && actor->health > 0 ) {
		int bit;
		bool stumpKill = false;
		StumpInfo( actor, jointName, bit, stumpKill );
		if ( stumpKill || IsKillZone( actor, group ) ) {
			actor->health = 0;
			actor->Killed( inflictor, attacker, damage, dir, location );
		}
	}
	// End of Code Modification - Limb Damage
}

/*
=====================
idDismember::LimbRoot

The joint a limb is cut at. Head and arms: the top joint of the damage zone. Legs: the zone also
holds the hips and the origin, so the walk up stops below the first joint the zone branches at.
A root has to carry a chain of joints and nothing of another zone, so a zone that is the whole
body (cacodemon head) or holds a shield never comes off.
=====================
*/
jointHandle_t idDismember::LimbRoot( idActor *actor, int location, const char *group ) {
	idAnimator *animator = actor->GetAnimator();
	const idDeclModelDef *modelDef = animator->ModelDef();
	const int numJoints = modelDef->NumJoints();
	const int *parents = modelDef->JointParents();
	if ( location <= 0 || location >= numJoints ) {
		return INVALID_JOINT;
	}
	const bool branchStop = ( idStr::Icmp( group, "legs" ) == 0 );

	int root = location;
	while ( parents[root] > 0 && idStr::Icmp( actor->GetDamageGroup( parents[root] ), group ) == 0 ) {
		if ( branchStop ) {
			int children = 0;
			for ( int j = parents[root] + 1; j < numJoints; j++ ) {
				if ( parents[j] == parents[root] && idStr::Icmp( actor->GetDamageGroup( j ), group ) == 0 ) {
					children++;
				}
			}
			if ( children > 1 ) {
				break;
			}
		}
		root = parents[root];
	}

	// a chain below the root, all of it in the same zone
	int descendants = 0;
	idList<bool> below;
	below.SetNum( numJoints );
	for ( int j = 0; j < numJoints; j++ ) {
		below[j] = ( j == root );
	}
	for ( int j = root + 1; j < numJoints; j++ ) {
		if ( parents[j] >= 0 && below[ parents[j] ] ) {
			below[j] = true;
			descendants++;
			const char *other = actor->GetDamageGroup( j );
			if ( other[0] != '\0' && idStr::Icmp( other, group ) != 0 ) {
				return INVALID_JOINT;
			}
		}
	}
	if ( descendants < 2 ) {
		return INVALID_JOINT;
	}
	return ( jointHandle_t )root;
}

/*
=====================
idDismember::Sever
=====================
*/
void idDismember::Sever( idActor *actor, jointHandle_t root, const idVec3 &dir, const char *group ) {
	// where the cut is, before the limb is collapsed into it
	idVec3 origin;
	idMat3 axis;
	if ( !actor->GetJointWorldTransform( root, gameLocal.time, origin, axis ) ) {
		origin = actor->GetPhysics()->GetAbsBounds().GetCenter();
	}

	// Code Modification - Carving: the monster's own limb comes off as a ragdoll of its own. Models that can't
	// be cut there keep the old way: the limb shrinks into the stump and a stock gib flies off.
	if ( !carveManager.SeverLimb( actor, root, dir, group ) ) {
		CollapseLimb( actor, root, dir, group );
	}
	// End of Code Modification - Carving

	// blood from the stump; the stump keeps dripping while the body lies there
	goreManager.LimbBurst( actor, root, origin, dir );
}

/*
=====================
idDismember::CollapseLimb

Code Modification - Carving Thread: the second half of Sever, on its own because the carving thread may find out
a few frames later that a limb can't be cut.
=====================
*/
void idDismember::CollapseLimb( idActor *actor, jointHandle_t root, const idVec3 &dir, const char *group ) {
	idAnimator *animator = actor->GetAnimator();
	idVec3 origin;
	idMat3 axis;
	if ( !actor->GetJointWorldTransform( root, gameLocal.time, origin, axis ) ) {
		origin = actor->GetPhysics()->GetAbsBounds().GetCenter();
	}

	animator->CollapseJoint( root );
	idStr severed = actor->spawnArgs.GetString( SEVERED_KEY );
	if ( severed.Length() ) {
		severed += " ";
	}
	severed += animator->GetJointName( root );
	actor->spawnArgs.Set( SEVERED_KEY, severed );
	bleeding.LimbLost( actor );	// Code Modification - Bleed Damage

	// Code Modification - Limb Damage: the cap of the stump, the head model of a zombie, and the
	// limb itself flying off
	ApplyStumpCaps( actor );
	const bool head = idStr::Icmp( group, "head" ) == 0;
	if ( head && actor->head.GetEntity() ) {
		actor->head.GetEntity()->Hide();
	}
	if ( g_limbDamage.GetBool() ) {
		const char *defName = actor->spawnArgs.GetString( va( "def_limb_%s", group ),
			head ? g_limbGibHead.GetString() : ( idStr::Icmp( group, "legs" ) == 0 ? g_limbGibLeg.GetString() : g_limbGibArm.GetString() ) );
		ThrowGib( actor, defName, origin, dir, g_limbThrowSpeed.GetFloat() );
	}
	// End of Code Modification - Limb Damage

	actor->UpdateAnimation();
	actor->UpdateVisuals();
}

/*
=====================
idDismember::Restore
=====================
*/
void idDismember::Restore( idActor *actor ) {
	const char *severed = actor->spawnArgs.GetString( SEVERED_KEY );
	if ( !severed[0] || !actor->GetAnimator()->ModelDef() ) {
		return;
	}
	idLexer src( severed, idStr::Length( severed ), SEVERED_KEY, LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		const jointHandle_t joint = actor->GetAnimator()->GetJointHandle( token );
		if ( joint != INVALID_JOINT ) {
			actor->GetAnimator()->CollapseJoint( joint );
			// Code Modification - Limb Damage: a zombie's separate head model stays hidden
			if ( idStr::Icmp( actor->GetDamageGroup( joint ), "head" ) == 0 && actor->head.GetEntity() ) {
				actor->head.GetEntity()->Hide();
			}
			// End of Code Modification - Limb Damage
		}
	}
	ApplyStumpCaps( actor );	// Code Modification - Limb Damage
}
// End of Code Modification - Dismemberment

// Code Modification - Limb Damage
/*
=====================
idDismember::FullHealth

The health the monster spawned with: limb and gut amounts are shares of it, so a boss's limbs
take as much more as its health bar does.
=====================
*/
int idDismember::FullHealth( idActor *actor ) {
	return Max( actor->spawnArgs.GetInt( "health", "100" ), 20 );
}

/*
=====================
idDismember::StumpInfo

The remaster meshes come with "<mesh>.stumps" beside the .md5mesh (tools/remaster/d3stumps.py):
one line per cut, "<joint> <bit> <zone> <kill 0/1>". The cap surface of a cut draws while its
bit of shaderParms[10] is set. Without the file there are no caps and nothing kills by itself.
=====================
*/
bool idDismember::StumpInfo( idActor *actor, const char *jointName, int &bit, bool &kill ) {
	bit = -1;
	kill = false;
	const idRenderModel *model = actor->GetAnimator()->ModelHandle();
	if ( !model ) {
		return false;
	}
	idStr path = model->Name();
	path.SetFileExtension( "stumps" );
	char *text = NULL;
	const int len = fileSystem->ReadFile( path, ( void ** )&text );
	if ( len <= 0 || !text ) {
		return false;
	}
	bool found = false;
	idLexer src( text, len, path, LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	idToken joint, num, zone, killFlag;
	while ( src.ReadToken( &joint ) && src.ReadToken( &num ) && src.ReadToken( &zone ) && src.ReadToken( &killFlag ) ) {
		if ( joint.Icmp( jointName ) == 0 ) {
			bit = num.GetIntValue();
			kill = killFlag.GetIntValue() != 0;
			found = true;
			break;
		}
	}
	fileSystem->FreeFile( text );
	return found && bit >= 0 && bit < 24;	// shaderParms are floats: 24 bits stay exact
}

/*
=====================
idDismember::ApplyStumpCaps
=====================
*/
void idDismember::ApplyStumpCaps( idActor *actor ) {
	const char *severed = actor->spawnArgs.GetString( SEVERED_KEY );
	if ( !severed[0] ) {
		return;
	}
	int bits = 0;
	idLexer src( severed, idStr::Length( severed ), SEVERED_KEY, LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		int bit;
		bool kill;
		if ( StumpInfo( actor, token, bit, kill ) ) {
			bits |= 1 << bit;
		}
	}
	if ( bits ) {
		renderEntity_t *re = actor->GetRenderEntity();
		re->shaderParms[10] = ( float )( ( int )re->shaderParms[10] | bits );
		actor->UpdateVisuals();
	}
}

/*
=====================
idDismember::IsKillZone
=====================
*/
bool idDismember::IsKillZone( idActor *actor, const char *group ) {
	const char *defKey = va( "limb_kill_%s", group );
	if ( actor->spawnArgs.FindKey( defKey ) ) {
		return actor->spawnArgs.GetBool( defKey );
	}
	const char *list = g_limbKillZones.GetString();
	idLexer src( list, idStr::Length( list ), "g_limbKillZones", LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( group ) == 0 ) {
			return true;
		}
	}
	return false;
}

/*
=====================
idDismember::IsGutJoint
=====================
*/
bool idDismember::IsGutJoint( idActor *actor, int location ) {
	// Code Modification - Guts: the lower belly is skinned to the hips, which are in the legs zone; some monsters have no zones
	const char *group = actor->GetDamageGroup( location );
	if ( group[0] != '\0' && idStr::Icmp( group, "chest" ) != 0 && idStr::Icmp( group, "legs" ) != 0 ) {
		return false;
	}
	// End of Code Modification - Guts
	const char *name = actor->GetAnimator()->GetJointName( ( jointHandle_t )location );
	if ( !name || !name[0] ) {
		return false;
	}
	const char *list = g_gutsJoints.GetString();
	idLexer src( list, idStr::Length( list ), "g_gutsJoints", LEXFL_NOERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( idStr::FindText( name, token, false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
=====================
idDismember::ThrowGib

Spawns the severed part as a moveable thrown along the shot and a little up, tumbling, and lets
the gore layer trail blood from it while it bleeds out. The stock "pork" gibs stand in until the
remaster's own limb models exist; a monster def's def_limb_<zone> / def_guts picks another.
=====================
*/
idEntity *idDismember::ThrowGib( idActor *actor, const char *defName, const idVec3 &origin, const idVec3 &dir, float speed, float squirm ) {
	if ( !defName || !defName[0] || !gameLocal.FindEntityDefDict( defName, false ) ) {
		return NULL;
	}
	idVec3 d = dir;
	if ( d.Normalize() < 0.001f ) {
		d = actor->GetPhysics()->GetAxis()[0];
	}
	idDict args;
	args.Set( "classname", defName );
	args.SetVector( "origin", origin + d * 8.0f );
	args.SetMatrix( "rotation", d.ToMat3() );
	idEntity *ent = NULL;
	if ( !gameLocal.SpawnEntityDef( args, &ent ) || !ent ) {
		return NULL;
	}
	idVec3 up = -gameLocal.GetGravity();
	if ( up.Normalize() < 0.001f ) {
		up.Set( 0.0f, 0.0f, 1.0f );
	}
	idVec3 vel = d * speed + up * ( speed * 0.5f );
	vel += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() ) * ( speed * 0.2f );
	// every body of a ragdoll (the intestines), the one body of a moveable
	const idVec3 spin = idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() ) * 12.0f;
	for ( int i = 0; i < Max( ent->GetPhysics()->GetNumClipModels(), 1 ); i++ ) {
		ent->GetPhysics()->SetLinearVelocity( vel, i );
		ent->GetPhysics()->SetAngularVelocity( spin, i );
	}
	// Code Modification - Keep Corpses: severed limbs and guts stay with the bodies
	if ( !g_keepCorpses.GetBool() ) {
		ent->PostEventSec( &EV_Remove, g_limbGibTime.GetFloat() );
	}
	// End of Code Modification - Keep Corpses

	const char *splat = actor->spawnArgs.GetString( "mtr_splat_flesh", "textures/decals/dsplat2" );
	if ( !splat[0] ) {
		splat = "textures/decals/dsplat2";
	}
	goreManager.AddTrail( ent, g_limbBleedTime.GetFloat(), splat, squirm );
	return ent;
}

// Code Modification - Guts
/*
=====================
idDismember::GutDamage

Belly hits pile up until the guts come out, and more of them later. The shot that kills always brings them
out when it went into the body.
=====================
*/
void idDismember::GutDamage( idActor *actor, const idVec3 &dir, int damage, int location ) {
	if ( !g_guts.GetBool() || !actor->spawnArgs.GetBool( "bleed" ) ) {
		return;
	}
	const bool belly = IsGutJoint( actor, location );
	if ( !belly && idStr::Icmp( actor->GetDamageGroup( location ), "chest" ) != 0 ) {
		return;
	}
	const float total = actor->spawnArgs.GetFloat( "remaster_gutdamage" ) + ( belly ? damage : damage * 0.5f );
	actor->spawnArgs.SetFloat( "remaster_gutdamage", total );
	const int spills = actor->spawnArgs.GetInt( GUTS_KEY );
	const float full = FullHealth( actor );
	const bool killed = actor->health <= 0 && actor->health + damage > 0;
	if ( ( killed && spills == 0 ) || total >= ( g_gutsHealth.GetFloat() + spills * 0.5f ) * full ) {
		SpillGuts( actor, ( jointHandle_t )location, dir );
	}
}

/*
=====================
idDismember::SpillGuts

g_gutsCount strands slump out of the wound. The first comes out towards the shooter, where it is seen, the
second is a loop with both ends in the wound, the third goes where the shot left the body, the rest anywhere.
=====================
*/
void idDismember::SpillGuts( idActor *actor, jointHandle_t joint, const idVec3 &dir ) {
	const int spills = actor->spawnArgs.GetInt( GUTS_KEY );
	if ( !g_guts.GetBool() || gameLocal.isMultiplayer || spills >= MAX_GUT_SPILLS || !actor->spawnArgs.GetBool( "bleed" ) ||
		!actor->spawnArgs.GetBool( "dismember", "1" ) ) {
		return;
	}
	actor->spawnArgs.SetInt( GUTS_KEY, spills + 1 );
	idVec3 origin;
	idMat3 axis;
	if ( !actor->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		return;
	}
	idVec3 shot = dir;
	if ( shot.Normalize() < 0.001f ) {
		shot = -actor->GetPhysics()->GetAxis()[0];
	}
	for ( int i = 0; i < g_gutsCount.GetInteger(); i++ ) {
		idVec3 out = i < 2 ? -shot : ( i == 2 ? shot : vec3_origin );
		out += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), 0.0f ) * ( i < 3 ? 0.35f : 1.0f );
		out.z *= 0.3f;
		if ( out.Normalize() < 0.001f ) {
			out = -shot;
		}
		// not into the wall behind the monster
		trace_t trace;
		gameLocal.clip.TracePoint( trace, origin, origin + out * 28.0f, CONTENTS_SOLID, actor );
		if ( trace.fraction < 1.0f ) {
			out = -out;
		}
		// out of the skin, not out of the bone
		idVec3 wound = origin + out * 7.0f;
		gameLocal.clip.TracePoint( trace, origin + out * 48.0f, origin, MASK_SHOT_RENDERMODEL, NULL );
		if ( trace.fraction < 1.0f && trace.c.entityNum == actor->entityNumber ) {
			wound = trace.endpos - out * 1.5f;
		}
		ThrowGuts( actor, joint, wound, out, g_limbThrowSpeed.GetFloat() * 0.25f, true, i == 1 );
	}
	goreManager.GutSpill( actor, joint, origin, dir );
}

/*
=====================
idDismember::PrecacheGuts
=====================
*/
void idDismember::PrecacheGuts( void ) {
	if ( g_guts.GetBool() && !gameLocal.isMultiplayer && g_gutsGib.GetString()[0] ) {
		idGutStrand::Precache( g_gutsGib.GetString() );
	}
}

/*
=====================
idDismember::ThrowGuts

One strand: idGutStrand when the def is the intestine model, else the def as a gib.
=====================
*/
void idDismember::ThrowGuts( idActor *actor, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir, float speed, bool hang, bool loop ) {
	const char *defName = actor->spawnArgs.GetString( "def_guts", g_gutsGib.GetString() );
	if ( defName[0] && !gameLocal.FindEntityDefDict( defName, false ) ) {
		defName = GUT_GIB_FALLBACK;
	}
	idVec3 velocity = dir * speed;
	velocity -= gameLocal.GetGravity() * ( speed * 0.0004f );
	idGutStrand *gut = idGutStrand::Throw( defName, hang ? actor : NULL, joint, origin, velocity, loop );
	if ( !gut ) {
		ThrowGib( actor, defName, origin, dir, speed, 4.0f );
		return;
	}
	const char *splat = actor->spawnArgs.GetString( "mtr_splat_flesh", "textures/decals/dsplat2" );
	goreManager.AddTrail( gut, g_limbBleedTime.GetFloat(), splat[0] ? splat : "textures/decals/dsplat2" );
	if ( !g_keepCorpses.GetBool() ) {
		gut->PostEventSec( &EV_Remove, g_limbGibTime.GetFloat() );
	}

	// make room: the oldest one goes
	int count = 0;
	idEntity *oldest = NULL;
	int oldestTime = 0;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idGutStrand::Type ) || ent->IsHidden() ) {
			continue;
		}
		count++;
		const int time = static_cast<idGutStrand *>( ent )->StartTime();
		if ( !oldest || time < oldestTime ) {
			oldest = ent;
			oldestTime = time;
		}
	}
	if ( count > Max( 1, g_gutsMax.GetInteger() ) && oldest ) {
		oldest->Hide();
		oldest->PostEventMS( &EV_Remove, 0 );
	}
}
// End of Code Modification - Guts
// End of Code Modification - Limb Damage

// Code Modification - Keep Corpses
/*
=====================
idDismember::TearOpen

What an explosion or an overkill gib does to an enemy while bodies stay (user 2026-12-24: dead bodies
stay exactly where they are, never vanish): the red mist of blood all around, some of the limbs torn
off and thrown (with their stumps), and the guts spilled, but the body itself stays where it is.
=====================
*/
void idDismember::TearOpen( idActor *actor, const idVec3 &dir, const idDict *damageDef ) {
	if ( !actor || gameLocal.isMultiplayer || actor->spawnArgs.GetBool( "remaster_torn" ) ) {
		return;
	}
	actor->spawnArgs.SetBool( "remaster_torn", true );
	idVec3 blast = dir;
	if ( blast.Normalize() < 0.001f ) {
		blast.Set( 0.0f, 0.0f, 1.0f );
	}
	idDict none;
	goreManager.RedMist( actor, blast, damageDef ? *damageDef : none );

	idAnimator *animator = actor->GetAnimator();
	if ( !animator->ModelDef() || !actor->spawnArgs.GetBool( "dismember", "1" ) ) {
		return;
	}
	const int numJoints = animator->NumJoints();
	// head 50%, each arm 60%, the legs 50%; at least one limb comes off
	static const float chance[NUM_LIMB_GROUPS] = { 0.5f, 0.6f, 0.6f, 0.5f };
	bool severedOne = false;
	for ( int pass = 0; pass < 2 && !severedOne; pass++ ) {
		for ( int limb = 0; limb < NUM_LIMB_GROUPS; limb++ ) {
			if ( pass == 0 && gameLocal.random.RandomFloat() >= chance[limb] ) {
				continue;
			}
			for ( int j = 1; j < numJoints; j++ ) {
				if ( idStr::Icmp( actor->GetDamageGroup( j ), limbGroups[limb] ) != 0 ) {
					continue;
				}
				const jointHandle_t root = LimbRoot( actor, j, limbGroups[limb] );
				if ( root != INVALID_JOINT && !animator->IsJointCollapsed( root ) ) {
					idVec3 d = blast + idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.RandomFloat() );
					d.Normalize();
					Sever( actor, root, d, limbGroups[limb] );
					severedOne = true;
				}
				break;
			}
			if ( pass == 1 && severedOne ) {
				break;
			}
		}
	}
	if ( g_limbDamage.GetBool() && !actor->spawnArgs.GetBool( GUTS_KEY ) ) {
		for ( int j = 1; j < numJoints; j++ ) {
			if ( IsGutJoint( actor, j ) ) {
				SpillGuts( actor, ( jointHandle_t )j, blast );
				break;
			}
		}
	}
}
// End of Code Modification - Keep Corpses

// Code Modification - Explosive Gore
/*
=====================
idDismember::Explode

Splash damage (location INVALID_JOINT, from idGameLocal::RadiusDamage, or a damage def with a
radius) that leaves the enemy dead bursts it: the stock gib (sounds, gib models where the def has
them, removal), the body hidden, a red mist of blood thrown everywhere, and the head, both arms,
both legs and the guts thrown out of the blast. Monsters whose def says "dismember" "0" (bots)
are left to the stock code.
=====================
*/
void idDismember::Explode( idActor *actor, const idVec3 &dir, const char *damageDefName, const idDict &damageDef, int damage, int location ) {
	if ( g_goreExplode.GetInteger() <= 0 || gameLocal.isMultiplayer || !actor || actor->health > 0 ) {
		return;
	}
	// Only splash damage (idGameLocal::RadiusDamage) counts. Location-less damage from triggers,
	// crushers and map scripts that kill enemies has no radius, and bursting those broke map
	// scripts that still use the enemy at level start.
	if ( damageDef.GetFloat( "radius" ) <= 0.0f || gameLocal.GameState() != GAMESTATE_ACTIVE ) {
		return;		// not an explosion
	}
	if ( damage < g_goreExplodeDamage.GetFloat() || !actor->IsType( idAI::Type ) || actor->IsHidden() ||
		!actor->spawnArgs.GetBool( "dismember", "1" ) || actor->spawnArgs.GetBool( "remaster_exploded" ) ) {
		return;
	}
	actor->spawnArgs.SetBool( "remaster_exploded", true );

	// Code Modification - Keep Corpses: g_goreExplode 1 leaves the body where it fell, torn open
	if ( g_goreExplode.GetInteger() < 2 ) {
		TearOpen( actor, dir, &damageDef );
		return;
	}
	// End of Code Modification - Keep Corpses

	const idVec3 center = actor->GetPhysics()->GetAbsBounds().GetCenter();
	idVec3 blast = dir;
	if ( blast.Normalize() < 0.001f ) {
		blast.Set( 0.0f, 0.0f, 1.0f );
	}

	// the red mist: the gore layer's gib burst (sprays, ceiling, pool), on top of the stock gib
	goreManager.RedMist( actor, blast, damageDef );
	// the stock gib only where the monster def has it set up, like idActor::Damage; Gib on an
	// enemy without "gib" crashed (NULL entity in idAFEntity_Gibbable::Gib)
	if ( actor->spawnArgs.GetBool( "gib" ) ) {
		actor->Gib( blast, damageDefName );
	}
	actor->Hide();
	if ( actor->head.GetEntity() ) {
		actor->head.GetEntity()->Hide();
	}
	actor->GetPhysics()->SetContents( 0 );
	actor->PostEventSec( &EV_Remove, 4.0f );

	// the pieces fly out of the blast, mostly away from it and up
	const char *pieces[5] = {
		actor->spawnArgs.GetString( "def_limb_head", g_limbGibHead.GetString() ),
		actor->spawnArgs.GetString( "def_limb_left_arm", g_limbGibArm.GetString() ),
		actor->spawnArgs.GetString( "def_limb_right_arm", g_limbGibArm.GetString() ),
		actor->spawnArgs.GetString( "def_limb_legs", g_limbGibLeg.GetString() ),
		actor->spawnArgs.GetString( "def_limb_legs", g_limbGibLeg.GetString() ),
	};
	const float speed = g_limbThrowSpeed.GetFloat() * 1.6f;
	const int numGuts = ( g_guts.GetBool() && actor->spawnArgs.GetBool( "bleed" ) ) ? g_gutsCount.GetInteger() : 0;	// Code Modification - Guts
	for ( int i = 0; i < 5 + numGuts; i++ ) {
		idVec3 d = blast + idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.RandomFloat() );
		d.Normalize();
		const float pieceSpeed = speed * ( 0.6f + 0.6f * gameLocal.random.RandomFloat() );
		// Code Modification - Guts
		if ( i >= 5 ) {
			ThrowGuts( actor, INVALID_JOINT, center + d * 8.0f, d, pieceSpeed, false, false );
			continue;
		}
		// End of Code Modification - Guts
		ThrowGib( actor, pieces[i], center + d * 8.0f, d, pieceSpeed );
	}
}
// End of Code Modification - Explosive Gore
