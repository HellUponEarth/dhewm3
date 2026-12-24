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

#ifndef __GAME_BLOODFLUID_H__
#define __GAME_BLOODFLUID_H__

// Code Modification - Blood Fluid: 3D blood that pours out of wounds.
//
// Wounds bleed particles of a real fluid simulation: the blood flies, falls, spreads into pools, runs down
// walls and stairs, hangs from ceilings and drips off them. Wherever it touches the level it leaves the gore
// layer's blood decals (idGoreManager::FluidStain), so the blood stays after the fluid has dried up.
//
// The split: the engine simulates and builds the surface meshes on its own threads (framework/FluidService.h);
// this class decides where blood comes out (wounds that follow a joint through the animation or the ragdoll),
// tells the engine about doors, lifts and bodies the blood can hit, puts the meshes into the render world and
// turns contacts into decals.
//
// Purely visual, like the rest of the gore: own random numbers, not saved, cleared on map change. It needs
// g_gore > 0 and g_bloodFluid 1; otherwise every call returns at once.
class idEntity;

typedef struct bloodWound_s {
	idEntity *		ent;		// bleeds for as long as it exists; NULL = a fixed place in the world
	jointHandle_t	joint;		// the wound follows this joint; INVALID_JOINT = follows the entity itself (gibs)
	idVec3			origin;		// world space, now
	idVec3			dir;		// world space, now: out of the body, the way the blood leaves
	float			radius;		// size of the opening in units (box carves: half the smaller side)
	float			flow;		// 1 = a bullet hole, about 4 = a big carved hole, about 10 = a body cut in two
	float			seconds;	// how long it bleeds; the flow thins out towards the end
} bloodWound_t;

class idBloodFluid {
public:
						idBloodFluid( void );

	// map start / shutdown and savegame load: drops everything
	void				Clear( void );
	// once per game frame, from idGoreManager::Think
	void				Think( void );

	// a wound starts bleeding. Wounds closer than one radius on the same joint are merged into one.
	void				AddWound( const bloodWound_t &wound );
	// blood thrown out at once; spread 0 = a jet along dir, 1 = a half sphere; amount on the scale of flow
	void				Burst( const idVec3 &origin, const idVec3 &dir, float spread, float speed, float amount );
	// a body was split: wounds of from on these joints go on bleeding on to, which has the same skeleton
	void				MoveWounds( idEntity *from, idEntity *to, const idList<jointHandle_t> &joints );
	void				RemoveWounds( idEntity *ent, jointHandle_t joint );

	static bool			Enabled( void );
};

extern idBloodFluid		bloodFluid;
// End of Code Modification - Blood Fluid

#endif /* !__GAME_BLOODFLUID_H__ */
