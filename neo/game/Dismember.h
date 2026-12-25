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

#ifndef __GAME_DISMEMBER_H__
#define __GAME_DISMEMBER_H__

// Code Modification - Dismemberment: heads, arms and legs come off enemies.
//
// Damage taken by each limb (the def's damage_zone groups head, left_arm, right_arm, legs) is
// added up on the actor. Once the actor is dead, a limb that has taken g_dismemberDamage comes
// off: idAnimator collapses the limb's top joint and everything below it into the cut, so the
// limb disappears and a stump is left, and the gore layer sprays blood from the stump and keeps
// it dripping. Only actors whose def bleeds flesh (mtr_splat_flesh) and that can be gibbed take
// part, so bots and bosses keep their limbs; a def can force it with "dismember" "0"/"1".
//
// The severed joints are kept in the actor's spawnArgs, which savegames already store, so a
// loaded game keeps them without a savegame format change. g_dismember 0 (default) does nothing.
//
// Code Modification - Limb Damage: with g_limbDamage 1 limbs also come off LIVING enemies. Every hit
// goes to the limb it lands on as well as to the enemy's health: a limb that took g_limbHealth of
// the enemy's full health comes off, flies away as a physics gib that trails blood, and a limb
// in g_limbKillZones (or marked "kill" in the model's .stumps file) kills the enemy outright,
// bosses included. Guts (g_guts) work without g_dismember and g_limbDamage.
// Cut stumps get their caps from the remaster meshes: the model's <mesh>.stumps file gives each
// cut joint a bit of shaderParms[10] that turns its cap surface on.
class idActor;
class idEntity;

class idDismember {
public:
	// after idActor::Damage applied damage to a joint (location) of the actor
	static void			Damage( idActor *actor, idEntity *inflictor, idEntity *attacker, const idVec3 &dir, int damage, int location );
	// re-applies the severed limbs after a savegame was loaded
	static void			Restore( idActor *actor );
	// Code Modification - Explosive Gore: a lethal explosion bursts the enemy into a red mist,
	// its limbs and guts flying ( idActor::Damage with splash damage )
	static void			Explode( idActor *actor, const idVec3 &dir, const char *damageDefName, const idDict &damageDef, int damage, int location );
	static void			TearOpen( idActor *actor, const idVec3 &dir, const idDict *damageDef );	// Code Modification - Keep Corpses
	// End of Code Modification - Explosive Gore
	// Code Modification - Guts: guts pour out of a joint; also used when a body is torn in half ( Carve.cpp )
	static void			SpillGuts( idActor *actor, jointHandle_t joint, const idVec3 &dir );
	// while a level loads
	static void			PrecacheGuts( void );
	// End of Code Modification - Guts

	// Code Modification - Carving Thread: a limb goes without a cut through the mesh ( idCarveManager::SeverLimb failed )
	static void			CollapseLimb( idActor *actor, jointHandle_t root, const idVec3 &dir, const char *group );

private:
	static jointHandle_t LimbRoot( idActor *actor, int location, const char *group );
	static void			Sever( idActor *actor, jointHandle_t root, const idVec3 &dir, const char *group );
	// Code Modification - Limb Damage
	static int			FullHealth( idActor *actor );
	static bool			StumpInfo( idActor *actor, const char *jointName, int &bit, bool &kill );
	static void			ApplyStumpCaps( idActor *actor );
	static bool			IsKillZone( idActor *actor, const char *group );
	static bool			IsGutJoint( idActor *actor, int location );
	static idEntity *	ThrowGib( idActor *actor, const char *defName, const idVec3 &origin, const idVec3 &dir, float speed, float squirm = 0.0f );
	// Code Modification - Guts
	static void			GutDamage( idActor *actor, const idVec3 &dir, int damage, int location );
	static void			ThrowGuts( idActor *actor, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir, float speed, bool hang, bool loop );
	// End of Code Modification - Guts
	// End of Code Modification - Limb Damage
};
// End of Code Modification - Dismemberment

#endif /* !__GAME_DISMEMBER_H__ */
