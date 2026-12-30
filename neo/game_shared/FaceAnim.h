/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_FACEANIM_H__
#define __GAME_FACEANIM_H__

#include "idlib/math/Quat.h"
#include "sound/sound.h"
#include "anim/Anim.h"

class idEntity;
class idAnimatedEntity;

/*
===============================================================================

	idFaceAnim

	Moves the mouth, cheeks and brows of a character with the voice that plays, on top of the head's animation.
	What the mouth has to do comes from the recording itself (sound/snd_speech.cpp).

	id animated many lines by hand, a few heads don't move their mouth at all. A still mouth is moved completely
	by this layer. Where id's mouth moves, the layer takes over part of the movement and keeps what else the
	face does, a smile or a frown. Where id's mouth rests in the middle of such a line somebody else is
	talking: cutscenes play the voices of several people from one of them.

	The poses are made for the shape of each head: the joints have the same names on all of id's heads, and
	how far they move goes by the width of the mouth. Joints a head doesn't have are left out.

	Nothing is saved, a loaded game finds the voice playing and goes on.

===============================================================================
*/

const int FACE_MAX_JOINTS = 32;

class idFaceAnim {
public:
							idFaceAnim( void );

	// once a frame. head is what has the face, body what else may play the voice; fierce = in a fight or in pain
	void					Update( idAnimatedEntity *head, idEntity *body, bool fierce );

private:
	typedef enum {
		FACE_UPPER_LIP,
		FACE_LOWER_LIP,
		FACE_CORNER,
		FACE_SMILE,
		FACE_CHEEK,
		FACE_SNEER,
		FACE_NOSTRIL,
		FACE_BROW,
		FACE_UPPER_LID
	} faceJointType_t;

	typedef struct {
		jointHandle_t		num;
		faceJointType_t		type;
		float				side;			// 0 = middle of the face, 1 = left corner of the mouth, -1 = right one
		float				height;			// how much of the up and down movement is left there, 0 at the corners
		int					index;			// of the brows, 0 is next to the nose
		idMat3				toParent;		// from the space of the model to the one the joint's position is in
		idVec3				average;		// position in the current animation
	} faceJoint_t;

	const idRenderModel *	model;			// the joints below belong to this one
	faceJoint_t				joints[FACE_MAX_JOINTS];
	int						numJoints;
	idList<int>				animJoints;		// the same joints and the jaw, for reading animations
	jointHandle_t			jaw;
	idVec3					jawAxis;		// opens the mouth, in the space of the jaw
	float					mouthWidth;		// half of it, in units
	bool					modified;		// the joints have modifiers of ours

	const idMD5Anim *		anim;			// what is below belongs to this one
	bool					animStill;		// id didn't move the mouth
	idQuat					jawAverage;
	idVec3					jawOrigin;
	float					lipGap;			// what is between the lips there and has to go to close them, 1 = half the width of the mouth
	idList<byte>			activity;		// how much id's mouth moves, every FACE_ACTIVITY_STEP frames

	speechShape_t			shape;			// smoothed
	float					weight;			// fades in and out with the voice
	float					brow;			// 1 up, -1 knitted
	bool					stressed;

	void					FindJoints( const idAnimator *animator );
	void					StudyAnim( const idMD5Anim *md5anim );
	void					MeasureLipGap( void );
	void					Clear( idAnimator *animator );
	idVec3					JointOffset( const faceJoint_t &joint ) const;
};

#endif /* !__GAME_FACEANIM_H__ */
