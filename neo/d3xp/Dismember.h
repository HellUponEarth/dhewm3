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
class idActor;
class idEntity;

class idDismember {
public:
	// after idActor::Damage applied damage to a joint (location) of the actor
	static void			Damage( idActor *actor, idEntity *attacker, const idVec3 &dir, int damage, int location );
	// re-applies the severed limbs after a savegame was loaded
	static void			Restore( idActor *actor );

private:
	static jointHandle_t LimbRoot( idActor *actor, int location, const char *group );
	static void			Sever( idActor *actor, jointHandle_t root, const idVec3 &dir );
};
// End of Code Modification - Dismemberment

#endif /* !__GAME_DISMEMBER_H__ */
