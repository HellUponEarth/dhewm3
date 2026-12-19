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
#include "Actor.h"
#include "Game_local.h"
#include "Gore.h"
#include "ai/AI.h"
#include "Dismember.h"

// Code Modification - Dismemberment
idCVar g_dismember( "g_dismember", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"heads, arms and legs come off enemies that are killed or shot after death (0 = original)" );
idCVar g_dismemberDamage( "g_dismemberDamage", "60", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"damage a limb has to take (in total) before it comes off a dead enemy", 1.0f, 1000.0f );

static const char *limbGroups[] = { "head", "left_arm", "right_arm", "legs" };
static const int NUM_LIMB_GROUPS = sizeof( limbGroups ) / sizeof( limbGroups[0] );

// joints that were cut off, as joint names separated by spaces
static const char *SEVERED_KEY = "remaster_severed";

/*
=====================
idDismember::Damage
=====================
*/
void idDismember::Damage( idActor *actor, idEntity *attacker, const idVec3 &dir, int damage, int location ) {
	if ( !g_dismember.GetBool() || gameLocal.isMultiplayer || !actor || damage <= 0 || location == INVALID_JOINT ) {
		return;
	}
	if ( !actor->IsType( idAI::Type ) || !actor->GetAnimator()->ModelDef() ) {
		return;
	}
	// things that bleed flesh and can be gibbed; the def may say otherwise
	const bool fleshy = actor->spawnArgs.GetString( "mtr_splat_flesh" )[0] != '\0' && actor->spawnArgs.GetBool( "gib" );
	if ( !actor->spawnArgs.GetBool( "dismember", fleshy ? "1" : "0" ) ) {
		return;
	}

	const char *group = actor->GetDamageGroup( location );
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
	if ( root == INVALID_JOINT || actor->GetAnimator()->IsJointCollapsed( root ) ) {
		return;
	}
	const char *jointName = actor->GetAnimator()->GetJointName( root );
	const idStr key = va( "remaster_limbdamage_%s", jointName );
	const float total = actor->spawnArgs.GetFloat( key ) + damage;
	actor->spawnArgs.SetFloat( key, total );

	if ( actor->health > 0 || total < g_dismemberDamage.GetFloat() ) {
		return;
	}
	Sever( actor, root, dir );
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
void idDismember::Sever( idActor *actor, jointHandle_t root, const idVec3 &dir ) {
	idAnimator *animator = actor->GetAnimator();

	// where the cut is, before the limb is collapsed into it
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

	// blood from the stump; the stump keeps dripping while the body lies there
	goreManager.LimbBurst( actor, root, origin, dir );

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
		}
	}
}
// End of Code Modification - Dismemberment
