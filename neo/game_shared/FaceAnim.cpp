/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/Model.h"

#include "Game_local.h"
#include "Actor.h"
#include "FaceAnim.h"

// See FaceAnim.h for the description.

static idCVar g_talkingFaces( "g_talkingFaces", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"mouths and expressions follow the recorded voices; scales the movement, 0 = original faces", 0.0f, 1.5f );
static idCVar g_talkingFacesBlend( "g_talkingFacesBlend", "0.6", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"where a mouth was animated by hand: how much of its movement follows the voice instead", 0.0f, 1.0f );

static const float	FACE_JAW_ANGLE		= 18.0f;	// degrees at the widest vowel
static const int	FACE_ACTIVITY_STEP	= 3;		// frames of an animation, 24 of them are a second
static const float	FACE_STILL			= 0.05f;	// units; a mouth that moves less all through an animation wasn't animated
static const float	FACE_DRIFTS			= 0.1f;		// of the movement of a talking mouth
static const float	FACE_LIPS_MEET		= 0.17f;	// between the joints of lips that touch, 1 = half the width of the mouth
static const float	FACE_AHEAD			= 0.055f;	// seconds: the smoothing's delay, and lips move before one hears them
static const float	FACE_SMOOTH			= 0.025f;	// seconds
static const float	FACE_FADE			= 0.10f;	// seconds

/*
====================
idFaceAnim::idFaceAnim
====================
*/
idFaceAnim::idFaceAnim( void ) {
	model = NULL;
	numJoints = 0;
	jaw = INVALID_JOINT;
	jawAxis.Zero();
	mouthWidth = 1.0f;
	modified = false;
	anim = NULL;
	animStill = false;
	jawAverage.Set( 0.0f, 0.0f, 0.0f, 1.0f );
	jawOrigin.Zero();
	lipGap = 0.0f;
	memset( &shape, 0, sizeof( shape ) );
	weight = 0.0f;
	brow = 1.0f;
	stressed = false;
}

/*
====================
idFaceAnim::FindJoints

Measures the head in the pose it was modelled in, looking along the x axis with the left side on y
====================
*/
void idFaceAnim::FindJoints( const idAnimator *animator ) {
	static const struct {
		const char *		name;		// without the L or R in front
		faceJointType_t		type;
		int					index;
		bool				sides;
	} names[] = {
		{ "mouth1",		FACE_UPPER_LIP,	0, false },
		{ "mouth2",		FACE_UPPER_LIP,	0, false },
		{ "mouth10",	FACE_UPPER_LIP,	0, false },
		{ "mouth11",	FACE_UPPER_LIP,	0, false },
		{ "mouth12",	FACE_UPPER_LIP,	0, false },
		{ "mouth4",		FACE_LOWER_LIP,	0, false },
		{ "mouth5",		FACE_LOWER_LIP,	0, false },
		{ "mouth6",		FACE_LOWER_LIP,	0, false },
		{ "mouth7",		FACE_LOWER_LIP,	0, false },
		{ "mouth8",		FACE_LOWER_LIP,	0, false },
		{ "mouth3",		FACE_CORNER,	0, false },
		{ "mouth9",		FACE_CORNER,	0, false },
		{ "smile",		FACE_SMILE,		0, true },
		{ "cheek",		FACE_CHEEK,		0, true },
		{ "sneer",		FACE_SNEER,		0, true },
		{ "nostril",	FACE_NOSTRIL,	0, true },
		{ "brow1",		FACE_BROW,		0, true },
		{ "brow2",		FACE_BROW,		1, true },
		{ "brow3",		FACE_BROW,		2, true },
		{ "uplid",		FACE_UPPER_LID,	0, true },
	};
	const idRenderModel *head = animator->ModelHandle();
	const int num = head->NumJoints();
	const idMD5Joint *skeleton = head->GetJoints();
	const idJointQuat *pose = head->GetDefaultPose();
	idList<idVec3> origins;
	idList<idMat3> axes;

	model = head;
	numJoints = 0;
	animJoints.Clear();
	anim = NULL;
	modified = true;		// a savegame made in the middle of a word brings our joint positions back with the animator
	jaw = animator->GetJointHandle( "Jaw" );

	if ( !num || !skeleton || !pose ) {
		jaw = INVALID_JOINT;
		return;
	}

	origins.SetNum( num );
	axes.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		origins[i] = pose[i].t;
		axes[i] = pose[i].q.ToMat3();
		if ( skeleton[i].parent ) {
			const int parent = skeleton[i].parent - skeleton;
			origins[i] = origins[parent] + origins[i] * axes[parent];
			axes[i] = axes[i] * axes[parent];
		}
	}

	const jointHandle_t left = animator->GetJointHandle( "mouth3" );
	const jointHandle_t right = animator->GetJointHandle( "mouth9" );
	float middle = 0.0f;
	mouthWidth = 1.0f;
	if ( left != INVALID_JOINT && right != INVALID_JOINT ) {
		middle = ( origins[left].y + origins[right].y ) * 0.5f;
		mouthWidth = Max( ( origins[left].y - origins[right].y ) * 0.5f, 0.1f );
	}

	for ( int i = 0; i < (int)( sizeof( names ) / sizeof( names[0] ) ); i++ ) {
		for ( int side = 0; side < ( names[i].sides ? 2 : 1 ); side++ ) {
			const char *prefix = names[i].sides ? ( side ? "R" : "L" ) : "";
			const jointHandle_t handle = animator->GetJointHandle( va( "%s%s", prefix, names[i].name ) );
			if ( handle == INVALID_JOINT || !skeleton[handle].parent || numJoints == FACE_MAX_JOINTS ) {
				continue;
			}
			faceJoint_t &joint = joints[numJoints++];
			joint.num = handle;
			joint.type = names[i].type;
			joint.index = names[i].index;
			joint.side = ( origins[handle].y - middle ) / mouthWidth;
			joint.height = idMath::Sqrt( Max( 1.0f - Square( joint.side ), 0.0f ) );
			joint.toParent = axes[ skeleton[handle].parent - skeleton ].Transpose();
			joint.average = pose[handle].t;
			animJoints.Append( handle );
		}
	}

	if ( jaw != INVALID_JOINT ) {
		animJoints.Append( jaw );
		jawAxis = idVec3( 0.0f, 1.0f, 0.0f ) * axes[jaw].Transpose();
		// the way round that moves the chin, in front of the joint, down
		const idVec3 chin = idVec3( 1.0f, 0.0f, 0.0f ) * axes[jaw].Transpose();
		if ( ( chin * idRotation( vec3_origin, jawAxis, 10.0f ).ToMat3() * axes[jaw] ).z > 0.0f ) {
			jawAxis = -jawAxis;
		}
		jawAverage = pose[jaw].q;
		jawOrigin = pose[jaw].t;
	}
	MeasureLipGap();
}

/*
====================
idFaceAnim::MeasureLipGap

id's artists left the mouth of some heads and in some animations further open than of others
====================
*/
void idFaceAnim::MeasureLipGap( void ) {
	const idVec3 *upper = NULL;
	const idVec3 *lower = NULL;

	// the ones nearest to the middle
	float upperSide = 0.3f;
	float lowerSide = 0.3f;
	for ( int i = 0; i < numJoints; i++ ) {
		const float side = idMath::Fabs( joints[i].side );
		if ( joints[i].type == FACE_UPPER_LIP && side < upperSide ) {
			upper = &joints[i].average;
			upperSide = side;
		} else if ( joints[i].type == FACE_LOWER_LIP && side < lowerSide ) {
			lower = &joints[i].average;
			lowerSide = side;
		}
	}
	lipGap = 0.0f;
	if ( upper && lower && jaw != INVALID_JOINT ) {
		const float gap = ( *upper - ( jawOrigin + *lower * jawAverage.ToMat3() ) ).Length() / mouthWidth;
		lipGap = idMath::ClampFloat( 0.0f, 0.8f, gap - FACE_LIPS_MEET );
	}
}

/*
====================
idFaceAnim::StudyAnim

Finds out what id's animator did with the mouth, once for each animation that is spoken over
====================
*/
void idFaceAnim::StudyAnim( const idMD5Anim *md5anim ) {
	anim = md5anim;
	animStill = true;
	activity.Clear();

	if ( !md5anim || md5anim->NumJoints() != model->NumJoints() ) {
		anim = NULL;
		return;
	}

	const int numSamples = ( md5anim->NumFrames() + FACE_ACTIVITY_STEP - 1 ) / FACE_ACTIVITY_STEP;
	idJointQuat *frame = (idJointQuat *)_alloca16( md5anim->NumJoints() * sizeof( idJointQuat ) );
	idList<float> moved;
	idBounds range[FACE_MAX_JOINTS];
	idVec3 last[FACE_MAX_JOINTS];
	idQuat lastJaw;

	moved.SetNum( numSamples );
	for ( int j = 0; j < numJoints; j++ ) {
		range[j].Clear();
		joints[j].average.Zero();
	}
	jawAverage.Set( 0.0f, 0.0f, 0.0f, 0.0f );
	jawOrigin.Zero();

	for ( int i = 0; i < numSamples; i++ ) {
		md5anim->GetSingleFrame( i * FACE_ACTIVITY_STEP, frame, animJoints.Ptr(), animJoints.Num() );
		moved[i] = 0.0f;
		for ( int j = 0; j < numJoints; j++ ) {
			const idVec3 &pos = frame[ joints[j].num ].t;
			joints[j].average += pos / (float)numSamples;
			if ( joints[j].type > FACE_CORNER ) {
				continue;
			}
			range[j].AddPoint( pos );
			if ( i > 0 ) {
				moved[i] += ( pos - last[j] ).LengthFast();
			}
			last[j] = pos;
		}
		if ( jaw != INVALID_JOINT ) {
			// a quaternion and its negative are the same turn
			idQuat q = frame[jaw].q;
			if ( i > 0 && q.x * lastJaw.x + q.y * lastJaw.y + q.z * lastJaw.z + q.w * lastJaw.w < 0.0f ) {
				q = -q;
			}
			if ( i > 0 ) {
				const float turn = idMath::Fabs( q.x - lastJaw.x ) + idMath::Fabs( q.y - lastJaw.y ) + idMath::Fabs( q.z - lastJaw.z );
				moved[i] += turn * 20.0f;
				animStill &= turn < 0.005f;
			}
			lastJaw = q;
			jawAverage += q;
			jawOrigin += frame[jaw].t / (float)numSamples;
		}
	}
	if ( jaw != INVALID_JOINT ) {
		jawAverage.Normalize();
	}
	for ( int j = 0; j < numJoints; j++ ) {
		if ( joints[j].type <= FACE_CORNER ) {
			const idVec3 size = range[j][1] - range[j][0];
			animStill &= Max( size.x, Max( size.y, size.z ) ) < FACE_STILL;
		}
	}
	MeasureLipGap();

	// within a third of a second to both sides, a word has short stops too
	float most = 0.0f;
	activity.SetNum( numSamples );
	for ( int i = 0; i < numSamples; i++ ) {
		float sum = 0.0f;
		for ( int j = Max( i - 2, 0 ); j <= Min( i + 2, numSamples - 1 ); j++ ) {
			sum += moved[j];
		}
		const float moves = idMath::ClampFloat( 0.0f, 1.0f, sum / 5.0f * 1.5f - 0.1f );
		activity[i] = (byte)( moves * 255.0f );
		most = Max( most, moves );
	}

	// a mouth that only drifts, as in Swann's idle, wasn't animated either
	animStill |= most < FACE_DRIFTS;
}

/*
====================
idFaceAnim::Clear
====================
*/
void idFaceAnim::Clear( idAnimator *animator ) {
	if ( !modified ) {
		return;
	}
	for ( int i = 0; i < numJoints; i++ ) {
		animator->ClearJoint( joints[i].num );
	}
	if ( jaw != INVALID_JOINT ) {
		animator->ClearJoint( jaw );
	}
	modified = false;
}

/*
====================
idFaceAnim::JointOffset

The poses: how far the joint moves in the space of the model (x forward, y left, z up), 1 = half the width of the
mouth. The lower lip also goes down with the jaw it hangs on
====================
*/
idVec3 idFaceAnim::JointOffset( const faceJoint_t &joint ) const {
	const float wide = Max( shape.lips, 0.0f );
	const float round = Max( -shape.lips, 0.0f );
	const float open = 1.0f - shape.closed;
	const float side = ( joint.side < 0.0f ) ? -1.0f : 1.0f;
	const float raised = shape.stress * Max( brow, 0.0f );
	const float knitted = shape.stress * Max( -brow, 0.0f );
	idVec3 offset( 0.0f, 0.0f, 0.0f );

	switch ( joint.type ) {
		case FACE_UPPER_LIP:
			offset.x = 0.20f * round - 0.06f * wide + 0.04f * shape.closed;
			offset.y = ( 0.13f * wide - 0.33f * round ) * joint.side;
			offset.z = ( 0.10f * shape.jaw + ( 0.16f * shape.teeth + 0.05f * round ) * open - 0.35f * lipGap * shape.closed ) * joint.height;
			break;
		case FACE_LOWER_LIP:
			offset.x = 0.20f * round - 0.06f * wide - 0.03f * shape.closed;
			offset.y = ( 0.13f * wide - 0.33f * round ) * joint.side;
			offset.z = ( 0.65f * lipGap * shape.closed - 0.17f * shape.teeth * open - 0.03f * round ) * joint.height;
			break;
		case FACE_CORNER:
			offset.x = 0.14f * round - 0.10f * wide;
			offset.y = ( 0.17f * wide - 0.30f * round - 0.10f * shape.jaw + 0.05f * shape.teeth ) * side;
			offset.z = 0.06f * wide - 0.26f * shape.jaw;
			break;
		case FACE_SMILE:
			offset.y = ( 0.10f * wide - 0.12f * round ) * side;
			offset.z = 0.06f * wide - 0.10f * shape.jaw;
			break;
		case FACE_CHEEK:
			offset.y = ( 0.04f * wide - 0.05f * round ) * side;
			offset.z = 0.07f * wide - 0.05f * shape.jaw;
			break;
		case FACE_SNEER:
			offset.z = 0.05f * shape.teeth + 0.05f * wide + 0.12f * knitted;
			break;
		case FACE_NOSTRIL:
			offset.y = 0.03f * shape.stress * side;
			offset.z = 0.03f * shape.stress;
			break;
		case FACE_BROW: {
			static const float up[3] = { 0.30f, 0.36f, 0.20f };
			static const float down[3] = { 0.28f, 0.14f, 0.0f };
			offset.y = -0.10f * knitted * side * ( joint.index < 2 );
			offset.z = up[joint.index] * raised - down[joint.index] * knitted;
			break;
		}
		case FACE_UPPER_LID:
			offset.z = 0.06f * raised - 0.04f * knitted;
			break;
	}
	return offset * mouthWidth;
}

/*
====================
idFaceAnim::Update
====================
*/
void idFaceAnim::Update( idAnimatedEntity *head, idEntity *body, bool fierce ) {
	idAnimator *animator = head->GetAnimator();

	if ( animator->ModelHandle() != model ) {
		if ( !animator->ModelHandle() ) {
			return;
		}
		FindJoints( animator );
	}
	if ( !numJoints && jaw == INVALID_JOINT ) {
		return;			// a helmet, or something without a face
	}

	// the frame commands of the head play their voices there, everything else speaks from the body
	speechShape_t target;
	idSoundEmitter *emitter = head->GetSoundEmitter();
	bool speaking = false;
	if ( g_talkingFaces.GetFloat() > 0.0f ) {
		speaking = emitter && emitter->SpeechShape( SND_CHANNEL_VOICE, FACE_AHEAD, target );
		if ( !speaking && body && body != head ) {
			emitter = body->GetSoundEmitter();
			speaking = emitter && emitter->SpeechShape( SND_CHANNEL_VOICE, FACE_AHEAD, target );
		}
	}
	if ( !speaking ) {
		if ( weight <= 0.0f ) {
			Clear( animator );
			return;
		}
		memset( &target, 0, sizeof( target ) );
	}

	const float seconds = MS2SEC( gameLocal.msec );
	const float fade = seconds / FACE_FADE;
	const float smooth = seconds / ( seconds + FACE_SMOOTH );
	weight = idMath::ClampFloat( 0.0f, 1.0f, weight + ( speaking ? fade : -fade ) );

	const idAnimBlend *blend = animator->CurrentAnim( ANIMCHANNEL_ALL );
	const idMD5Anim *md5anim = ( blend && blend->Anim() ) ? blend->Anim()->MD5Anim( 0 ) : NULL;
	if ( md5anim != anim ) {
		StudyAnim( md5anim );
	}

	// in the pauses of a line a mouth that wasn't animated would stay as open as id left it
	if ( animStill && speaking ) {
		target.closed = Max( target.closed, 0.8f * ( 1.0f - target.talking ) );
	}
	// the teeth meet for an s, and the lips can't touch in a wide open mouth
	target.jaw *= ( 1.0f - target.closed ) * ( 1.0f - 0.8f * target.teeth );

	shape.jaw += ( target.jaw - shape.jaw ) * smooth;
	shape.lips += ( target.lips - shape.lips ) * smooth;
	shape.closed += ( target.closed - shape.closed ) * smooth;
	shape.teeth += ( target.teeth - shape.teeth ) * smooth;
	shape.talking += ( target.talking - shape.talking ) * smooth;
	shape.stress += ( target.stress - shape.stress ) * smooth * 0.5f;		// brows are slower than lips

	// most people raise their brows at a word they stress, sometimes they knit them
	if ( target.stress > 0.3f && !stressed ) {
		// not gameLocal.random: a fight has to go the same way with and without the faces
		idRandom random( gameLocal.time );
		brow = ( random.RandomFloat() < ( fierce ? 0.9f : 0.3f ) ) ? -1.0f : 1.0f;
	}
	stressed = target.stress > 0.1f;

	// id's pose without our modifiers, and how much of it to replace
	idJointQuat *frame = NULL;
	float mouth = weight;
	float expression = weight;
	if ( anim ) {
		frameBlend_t time;
		const int animTime = blend->AnimTime( gameLocal.time );
		anim->ConvertTimeToFrame( animTime, 1, time );
		if ( !animStill ) {
			const float moves = activity[ Min( time.frame1 / FACE_ACTIVITY_STEP, activity.Num() - 1 ) ] / 255.0f;
			mouth *= g_talkingFacesBlend.GetFloat() * moves;
			expression *= 0.5f * moves;
			frame = (idJointQuat *)_alloca16( anim->NumJoints() * sizeof( idJointQuat ) );
			anim->GetInterpolatedFrame( time, frame, animJoints.Ptr(), animJoints.Num() );
		}
	}

	const float scale = g_talkingFaces.GetFloat();
	for ( int i = 0; i < numJoints; i++ ) {
		const faceJoint_t &joint = joints[i];
		const bool lips = joint.type <= FACE_CORNER;
		idVec3 offset = JointOffset( joint ) * joint.toParent * ( scale * ( lips ? mouth : expression ) );
		if ( lips && frame ) {
			offset += ( joint.average - frame[joint.num].t ) * mouth;
		}
		animator->SetJointPos( joint.num, JOINTMOD_LOCAL, offset );
	}

	if ( jaw != INVALID_JOINT ) {
		const float angle = ( FACE_JAW_ANGLE * shape.jaw + 1.2f * shape.teeth ) * scale * mouth;
		idMat3 mat = idRotation( vec3_origin, jawAxis, angle ).ToMat3();
		if ( frame ) {
			idQuat jawQuat;
			jawQuat.Slerp( frame[jaw].q, jawAverage, mouth );
			mat = mat * jawQuat.ToMat3() * frame[jaw].q.ToMat3().Transpose();
		}
		animator->SetJointAxis( jaw, JOINTMOD_LOCAL, mat );
	}
	modified = true;
}
