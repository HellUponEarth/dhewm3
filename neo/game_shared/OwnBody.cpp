/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// The body a player sees when he looks down: idPlayer's part of it. The file is the same in game and d3xp.
//
// Doom 3 hides the player's model in the view from his own eyes (suppressSurfaceInViewID) and draws nothing but the
// arms of the view weapon. Here a second render entity shows the same model in that view alone, in the pose of the tic,
// with the head and the arms shrunk into the chest: the eyes sit in the neck, and the view weapon brings its own arms.
// Mirrors, other players and the shadow keep the whole model.
//
//   UpdateOwnBody       every tic after Present(): the pose and the render entity
//   OwnBodyOffset       the model stands a little behind the eyes, which would look down into the chest otherwise.
//                       The whole model moves, not only what the eyes see, so its shadow and its mirror image stay
//                       where the body is.
//   "bone_hideOwnBody"  in the player's entityDef: the joints that are not shown, as a joint list ("*Luparm" is
//                       the joint and everything below it). Another skeleton needs its own.
//
// Start here to show more of the body (arms without a weapon, hands on a ladder): the pose is made in PoseOwnBody.
// g_ownBody 0 is Doom 3 again. Nothing of this is saved.

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "AFEntity.h"
#include "Player.h"

static idCVar g_ownBody( "g_ownBody", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"see your own body when you look down; 0 = no body below the eyes, as in Doom 3" );
static idCVar g_ownBodyBack( "g_ownBodyBack", "13", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far behind the eyes the chest of the own body is, in units; more shows less of it", 0.0f, 32.0f );

static const char *	OWN_BODY_HIDDEN		= "*Luparm *Ruparm *loneckcontrol";	// of id's marine, alone and in multiplayer
static const float	OWN_BODY_SHRINK		= 0.01f;	// not 0: a normal has to stay a direction
static const float	OWN_BODY_CHEST_DROP	= 5.0f;		// the chest joint is at least this far below the eyes

/*
================
idPlayer::OwnBodyInView

	  CalculateRenderView() gives the view from the eyes the number of the player. Cameras of cutscenes, the third
	  person and a vehicle's chase camera have none, and they show the model as it is.
================
*/
bool idPlayer::OwnBodyInView( void ) const {
	if ( !g_ownBody.GetBool() || entityNumber != gameLocal.localClientNum || renderView == NULL ) {
		return false;
	}
	if ( renderView->viewID != entityNumber + 1 ) {
		return false;
	}
	// a driver sits, and nobody made him a pose for that
	return health > 0 && !spectating && !noclip && !IsHidden() && !af.IsActive() && idAFEntity_Vehicle::DrivenBy( this ) == NULL;
}

/*
================
idPlayer::OwnBodyOffset

	  For GetPhysicsToVisualTransform(): origin is in the space of the model, x ahead and z up.
	  The chest hangs below the eyes as a neck would hold it, whatever the pose does with it: a runner leans forward
	  into the view, and the crouching model is taller than the eyes of a crouching player are high.
================
*/
void idPlayer::OwnBodyOffset( idVec3 &origin ) const {
	if ( !ownBodyShown ) {
		return;
	}
	if ( chestJoint != INVALID_JOINT && chestJoint < renderEntity.numJoints && renderEntity.joints != NULL ) {
		const idVec3 chest = renderEntity.joints[chestJoint].ToVec3();
		const float tooHigh = origin.z + chest.z - ( eyeOffset.z - OWN_BODY_CHEST_DROP );

		origin.x = -g_ownBodyBack.GetFloat() - chest.x;
		if ( tooHigh > 0.0f ) {
			origin.z -= tooHigh;
		}
	} else {
		origin.x -= g_ownBodyBack.GetFloat();
	}

	// the eyes take STEPUP_TIME to climb a stair (BobCycle), and the body below them must not get there first
	const int deltaTime = gameLocal.time - stepUpTime;
	if ( deltaTime >= 0 && deltaTime < STEPUP_TIME ) {
		origin.z -= stepUpDelta * ( STEPUP_TIME - deltaTime ) / STEPUP_TIME;
	}
}

/*
================
idPlayer::SetupOwnBody

	  For every joint the joint it shrinks into: the first one above it that is shown
================
*/
void idPlayer::SetupOwnBody( void ) {
	const int numJoints = renderEntity.numJoints;

	Mem_Free16( ownBodyJoints );
	ownBodyJoints = (idJointMat *)Mem_Alloc16( numJoints * sizeof( ownBodyJoints[0] ) );
	ownBodyModel = renderEntity.hModel;
	ownBodyShrink.SetNum( numJoints, false );
	for ( int i = 0; i < numJoints; i++ ) {
		ownBodyShrink[i] = -1;
	}

	const idDeclModelDef *modelDef = animator.ModelDef();
	if ( modelDef == NULL ) {
		return;
	}
	idList<jointHandle_t> hidden;
	modelDef->GetJointList( spawnArgs.GetString( "bone_hideOwnBody", OWN_BODY_HIDDEN ), hidden );

	// joints of a cut model come after those of the skeleton and have no parents here
	const int numSkeleton = Min( numJoints, modelDef->NumJoints() );
	const int *parents = modelDef->JointParents();
	idList<bool> isHidden;
	isHidden.SetNum( numSkeleton, false );
	for ( int i = 0; i < numSkeleton; i++ ) {
		isHidden[i] = false;
	}
	for ( int i = 0; i < hidden.Num(); i++ ) {
		if ( hidden[i] >= 0 && hidden[i] < numSkeleton ) {
			isHidden[hidden[i]] = true;
		}
	}
	for ( int i = 0; i < numSkeleton; i++ ) {
		if ( !isHidden[i] ) {
			continue;
		}
		int shown = parents[i];
		while ( shown >= 0 && isHidden[shown] ) {
			shown = parents[shown];
		}
		ownBodyShrink[i] = shown;	// -1 when the whole skeleton is named: then nothing is hidden
	}
}

/*
================
idPlayer::PoseOwnBody

	  The pose of the model without what the eyes must not see. A hidden joint keeps its directions at a hundredth
	  of their length, so its vertices end up in one point inside the body.
================
*/
void idPlayer::PoseOwnBody( void ) {
	const idJointMat *pose = renderEntity.joints;

	SIMDProcessor->Memcpy( ownBodyJoints, pose, renderEntity.numJoints * sizeof( ownBodyJoints[0] ) );
	for ( int i = 0; i < ownBodyShrink.Num(); i++ ) {
		if ( ownBodyShrink[i] < 0 ) {
			continue;
		}
		ownBodyJoints[i].SetRotation( pose[i].ToMat3() * OWN_BODY_SHRINK );
		ownBodyJoints[i].SetTranslation( pose[ownBodyShrink[i]].ToVec3() );
	}
}

/*
================
idPlayer::UpdateOwnBody
================
*/
void idPlayer::UpdateOwnBody( void ) {
	const bool show = OwnBodyInView() && modelDefHandle != -1 && renderEntity.hModel != NULL
		&& renderEntity.joints != NULL && renderEntity.numJoints > 0;

	if ( show != ownBodyShown ) {
		ownBodyShown = show;
		UpdateVisuals();	// GetPhysicsToVisualTransform() moves the model, see OwnBodyOffset
	}
	if ( !show ) {
		FreeOwnBody();
		return;
	}

	if ( ownBodyModel != renderEntity.hModel || ownBodyShrink.Num() != renderEntity.numJoints ) {
		SetupOwnBody();
	}
	PoseOwnBody();

	// the skin, the shader parms and the bounds of the model, whatever they are in this tic
	renderEntity_t body = renderEntity;
	body.joints = ownBodyJoints;
	body.callback = NULL;
	body.callbackData = NULL;
	body.suppressSurfaceInViewID = 0;
	body.allowSurfaceInViewID = entityNumber + 1;
	body.suppressShadowInViewID = 0;
	body.suppressShadowInLightID = 0;
	body.noShadow = true;	// the whole model casts it

	if ( ownBodyHandle == -1 ) {
		ownBodyHandle = gameRenderWorld->AddEntityDef( &body );
	} else {
		gameRenderWorld->UpdateEntityDef( ownBodyHandle, &body );
	}
}

/*
================
idPlayer::FreeOwnBody
================
*/
void idPlayer::FreeOwnBody( void ) {
	if ( ownBodyHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( ownBodyHandle );
		ownBodyHandle = -1;
	}
	// the renderer read the pose from here until now
	Mem_Free16( ownBodyJoints );
	ownBodyJoints = NULL;
	ownBodyModel = NULL;
	ownBodyShrink.Clear();
}
