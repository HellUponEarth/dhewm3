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

#ifndef __GAME_PROCANIM_H__
#define __GAME_PROCANIM_H__

#include "anim/Anim.h"

// Code Modification - Procedural Animation: Layer of procedural motion on top of the authored animations.

/*
===============================================================================

	idProceduralAnim

	Adds small procedural rotations to the spine and head joints of a monster,
	on top of whatever animation plays:

	- hit flinch: a damped spring kicked by each hit, bending the upper body
	  along the direction of the damage
	- breathing: a slow sway of the chest and head
	- leaning into turns while moving

	All rotations are in model space and applied with JOINTMOD_WORLD, the same
	way the AI's look joints are. When a joint is also a look joint, the AI
	multiplies the procedural rotation into its look rotation instead (see
	idAI::UpdateAnimationControllers), since a joint can only hold one modifier.

	Nothing is saved: the springs restart at rest after loading a savegame, so
	savegames keep their format.

===============================================================================
*/

class idProceduralAnim {
public:
							idProceduralAnim( void );

	// finds the joints; "proc_spine_joint" / "proc_head_joint" override the defaults
	void					Init( const idAnimator *animator, const idDict &spawnArgs );

	// g_livingMonsters is on and at least one joint was found
	bool					IsActive( void ) const;

	// kicks the springs; dir is the world space direction of the damage, side how far left of the middle it hit
	void					OnPain( const idVec3 &dir, int damage, const idMat3 &modelAxis, float side = 0.0f );

	// the hit pushes the body away while the feet stay ( idIK_Walk::SetBodyShift ); model space
	const idVec3 &			GetShift( void ) const { return shift; }

	// how the chest is held for now, on top of the rest ( idWoundReact )
	void					SetPosture( const idAngles &angles ) { posture = angles; }

	// advances the springs, call once per frame
	void					Update( int msec, float yaw, float speed );

	// extra model space rotation for the joint; false when the joint isn't driven
	bool					GetJointRotation( jointHandle_t joint, idMat3 &mat ) const;

	// sets the modifiers of the driven joints that are not in skipJoints
	void					ApplyToJoints( idAnimator *animator, const idList<jointHandle_t> &skipJoints );

	// removes the modifiers set by ApplyToJoints (cvar turned off, death)
	void					Clear( idAnimator *animator, const idList<jointHandle_t> &skipJoints );

private:
	jointHandle_t			spineJoint;
	jointHandle_t			headJoint;

	idVec2					flinch;				// pitch, roll in degrees
	idVec2					flinchVel;			// degrees per second
	idAngles				posture;
	idVec3					shift;				// units
	idVec3					shiftVel;
	float					twist;				// yaw in degrees
	float					twistVel;
	float					breathPhase;		// radians
	float					breathRate;			// radians per second
	float					lean;				// roll in degrees
	float					lastYaw;
	bool					hasLastYaw;
	bool					jointsModified;

	idAngles				JointAngles( float flinchFrac, float breathFrac, float leanFrac ) const;
};

// End of Code Modification - Procedural Animation

#endif /* !__GAME_PROCANIM_H__ */
