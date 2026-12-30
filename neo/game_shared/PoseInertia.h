/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_POSEINERTIA_H__
#define __GAME_POSEINERTIA_H__

/*
===============================================================================

	idPoseInertia

	A monster that changes from one animation to the next used to snap: scripts ask for blends of 0 to 4 frames, and
	a blend that is interrupted jumps to another mix of poses. With this the new animation starts exactly when it
	always did, but the body arrives with the pose and the speed it had. The difference between the two dies out in
	about a fifth of a second.

	It works on the joints before inverse kinematics, looking around and flinching are added, so those stay exact.

	Nothing is saved: after loading a savegame the first change of animation is an original one.

===============================================================================
*/

extern idCVar g_smoothAnims;

class idPoseInertia {
public:
							idPoseInertia( void );

	// forgets the pose: a camera cut, a teleport
	void					Reset( void );

	// changes the pose the animations give at that time. start is any number that changes when another animation starts.
	// More than one call per tic is fine. The first joint, the origin, keeps its position: monsters walk by it.
	void					Smooth( idJointQuat *pose, int numJoints, int time, int start );

private:
	typedef struct {
		idVec3				turn;		// axis * radians
		idVec3				turnVel;	// per second
		idVec3				move;		// units
		idVec3				moveVel;
	} jointOffset_t;

	idList<idJointQuat>		poses[3];	// as shown in this tic and in the two before
	int						times[3];
	int						numPoses;
	int						firstTime;	// of the first pose
	int						starts[2];	// of this tic and the one before

	idList<jointOffset_t>	offsets;
	idList<idJointQuat>		firstTarget;	// what the animations gave in the tic of the change
	int						offsetTime;
	bool					active;
	bool					needSpeed;	// the speed of the new animation is known one tic after it starts

	void					Begin( idJointQuat *pose );
	void					SubtractSpeed( const idJointQuat *pose );
	void					Decay( idJointQuat *pose );
};

#endif /* !__GAME_POSEINERTIA_H__ */
