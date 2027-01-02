// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// see FrameInterpolation.h.
//
// How it works: the first time a tic changes an entity or light, its transform before the change is kept. While
// a scene is drawn, the moved definitions hold a transform between the two (R_Interp_ApplyWorld), and right after
// it the game's own values are put back (R_Interp_RestoreWorld), so the game never sees an in-between state.
// Skinned models blend the joints of the last two tics they were drawn in, which means they are skinned again
// every frame: that is the CPU cost of the feature.

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/Common.h"
#include "framework/FrameTimes.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/FrameInterpolation.h"

// a longer way in one tic is a teleport, not a movement: 7680 units a second, the fastest projectiles do 2000
static const float	INTERP_MAX_MOVE = 128.0f;
static const float	INTERP_MIN_ROW_DOT = 0.5f;		// 60 degrees in one tic: a camera cut
static const float	INTERP_MAX_FOV_CHANGE = 10.0f;
static const int	INTERP_MAX_TICS = 4;			// of 60 Hz, older states are not blended

static int interpFramesSinceTic = 0;

/*
====================
R_Interp_FramesSinceTic
====================
*/
int R_Interp_FramesSinceTic( void ) {
	return interpFramesSinceTic;
}

/*
================================================================================================

	Blending

================================================================================================
*/

/*
====================
R_Interp_IsJump
====================
*/
static bool R_Interp_IsJump( const idVec3 &origin0, const idMat3 &axis0, const idVec3 &origin1, const idMat3 &axis1, int tics ) {
	const float maxMove = INTERP_MAX_MOVE * tics;
	if ( ( origin1 - origin0 ).LengthSqr() > maxMove * maxMove ) {
		return true;
	}
	for ( int i = 0; i < 3; i++ ) {
		// the rows can carry a scale
		if ( axis0[i] * axis1[i] < INTERP_MIN_ROW_DOT * idMath::Sqrt( axis0[i].LengthSqr() * axis1[i].LengthSqr() ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
R_Interp_Transform

	The weapon and the camera are blended with the same linear formula on purpose: with two different ones the
	weapon would shake in the hand while turning.
====================
*/
static void R_Interp_Transform( const idVec3 &origin0, const idMat3 &axis0, const idVec3 &origin1, const idMat3 &axis1, float t,
		idVec3 &origin, idMat3 &axis ) {
	origin = origin0 + ( origin1 - origin0 ) * t;
	for ( int i = 0; i < 3; i++ ) {
		const float len0 = axis0[i].Length();
		const float len1 = axis1[i].Length();
		idVec3 row = axis0[i] + ( axis1[i] - axis0[i] ) * t;
		const float len = row.Length();
		if ( len > 1e-6f ) {
			row *= ( len0 + ( len1 - len0 ) * t ) / len;	// a blend of two directions is shorter than either
		}
		axis[i] = row;
	}
}

/*
================================================================================================

	Session

================================================================================================
*/

/*
====================
R_Interp_SetActive
====================
*/
void R_Interp_SetActive( idRenderWorld *world, bool active ) {
	idRenderWorldLocal *w = static_cast<idRenderWorldLocal *>( world );
	if ( !w || w->interp.active == active ) {
		return;
	}
	w->interp.active = active;
	w->interp.fraction = 1.0f;
	w->interp.numViews = 0;
	for ( int i = 0; i < INTERP_MAX_VIEWS; i++ ) {
		w->interp.views[i].tic = w->interp.views[i].prevTic = -1;
	}
	// nothing recorded before a pause may be blended with after it
	w->interp.tic += Com_GameTics( INTERP_MAX_TICS ) + 1;
	interpFramesSinceTic = 0;
}

/*
====================
R_Interp_BeginTic
====================
*/
void R_Interp_BeginTic( idRenderWorld *world ) {
	idRenderWorldLocal *w = static_cast<idRenderWorldLocal *>( world );
	if ( w && w->interp.active ) {
		w->interp.tic++;
		interpFramesSinceTic = 0;
	}
}

/*
====================
R_Interp_BeginFrame
====================
*/
void R_Interp_BeginFrame( idRenderWorld *world, float fraction ) {
	idRenderWorldLocal *w = static_cast<idRenderWorldLocal *>( world );
	if ( w && w->interp.active ) {
		w->interp.fraction = idMath::ClampFloat( 0.0f, 1.0f, fraction );
		w->interp.numViews = 0;
		interpFramesSinceTic++;
	}
}

/*
====================
R_Interp_TicLook
====================
*/
void R_Interp_TicLook( idRenderWorld *world, const mouseLook_t &look ) {
	idRenderWorldLocal *w = static_cast<idRenderWorldLocal *>( world );
	if ( w ) {
		w->interp.look.tic = look;
	}
}

/*
====================
R_Interp_FrameLook
====================
*/
void R_Interp_FrameLook( idRenderWorld *world, const mouseLook_t *look ) {
	idRenderWorldLocal *w = static_cast<idRenderWorldLocal *>( world );
	if ( w ) {
		w->interp.look.on = look != NULL;
		if ( look ) {
			w->interp.look.now = *look;
		}
	}
}

/*
================================================================================================

	Entities and lights

================================================================================================
*/

/*
====================
R_Interp_EntityUpdate
====================
*/
void R_Interp_EntityUpdate( idRenderWorldLocal *world, idRenderEntityLocal *def, const renderEntity_t *re ) {
	if ( !world->interp.active ) {
		return;
	}
	if ( def->interpTic != world->interp.tic ) {
		def->interpTic = world->interp.tic;
		def->interpOrigin = def->parms.origin;
		def->interpAxis = def->parms.axis;
	}
	if ( !def->interpListed && ( re->origin != def->interpOrigin || re->axis != def->interpAxis ) ) {
		def->interpListed = true;
		world->interp.entities.Append( def->index );
	}
}

/*
====================
R_Interp_LightUpdate
====================
*/
void R_Interp_LightUpdate( idRenderWorldLocal *world, idRenderLightLocal *light, const renderLight_t *rl ) {
	if ( !world->interp.active ) {
		return;
	}
	if ( light->interpTic != world->interp.tic ) {
		light->interpTic = world->interp.tic;
		light->interpOrigin = light->parms.origin;
		light->interpAxis = light->parms.axis;
	}
	if ( !light->interpListed && ( rl->origin != light->interpOrigin || rl->axis != light->interpAxis ) ) {
		light->interpListed = true;
		world->interp.lights.Append( light->index );
	}
}

/*
====================
R_Interp_ApplyWorld
====================
*/
void R_Interp_ApplyWorld( idRenderWorldLocal *world ) {
	idRenderWorldLocal::frameInterp_t &in = world->interp;
	R_Interp_RestoreWorld( world );		// left over from a scene that ended in an error
	if ( !in.active && in.entities.Num() == 0 && in.lights.Num() == 0 ) {
		return;
	}
	in.applied = in.active;
	// a freed and reused slot can be listed twice, blending it twice would lose the game's transform
	in.pass++;

	int kept = 0;
	for ( int i = 0; i < in.entities.Num(); i++ ) {
		const int index = in.entities[i];
		idRenderEntityLocal *def = index < world->entityDefs.Num() ? world->entityDefs[index] : NULL;
		if ( !def || !def->interpListed ) {
			continue;	// freed, the slot may be another entity's by now
		}
		if ( !in.active || def->interpTic != in.tic ) {
			def->interpListed = false;		// it stopped, its own transform is in place already
			continue;
		}
		if ( def->interpPass == in.pass ) {
			continue;
		}
		def->interpPass = in.pass;
		in.entities[kept++] = index;
		if ( in.fraction >= 1.0f || R_Interp_IsJump( def->interpOrigin, def->interpAxis, def->parms.origin, def->parms.axis, 1 ) ) {
			continue;
		}
		def->interpSavedOrigin = def->parms.origin;
		def->interpSavedAxis = def->parms.axis;
		def->interpApplied = true;
		R_Interp_Transform( def->interpOrigin, def->interpAxis, def->interpSavedOrigin, def->interpSavedAxis, in.fraction,
			def->parms.origin, def->parms.axis );
		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
	}
	in.entities.SetNum( kept, false );

	kept = 0;
	for ( int i = 0; i < in.lights.Num(); i++ ) {
		const int index = in.lights[i];
		idRenderLightLocal *light = index < world->lightDefs.Num() ? world->lightDefs[index] : NULL;
		if ( !light || !light->interpListed ) {
			continue;
		}
		if ( !in.active || light->interpTic != in.tic ) {
			light->interpListed = false;
			R_DeriveLightData( light );		// its planes still belong to the last in-between position
			continue;
		}
		if ( light->interpPass == in.pass ) {
			continue;
		}
		light->interpPass = in.pass;
		in.lights[kept++] = index;
		if ( in.fraction >= 1.0f || R_Interp_IsJump( light->interpOrigin, light->interpAxis, light->parms.origin, light->parms.axis, 1 ) ) {
			R_DeriveLightData( light );
			continue;
		}
		light->interpSavedOrigin = light->parms.origin;
		light->interpSavedAxis = light->parms.axis;
		light->interpApplied = true;
		R_Interp_Transform( light->interpOrigin, light->interpAxis, light->interpSavedOrigin, light->interpSavedAxis, in.fraction,
			light->parms.origin, light->parms.axis );
		R_DeriveLightData( light );
	}
	in.lights.SetNum( kept, false );
}

/*
====================
R_Interp_Restore
====================
*/
static void R_Interp_Restore( idRenderWorldLocal *world, const idList<int> &entities, const idList<int> &lights ) {
	for ( int i = 0; i < entities.Num(); i++ ) {
		idRenderEntityLocal *def = entities[i] < world->entityDefs.Num() ? world->entityDefs[entities[i]] : NULL;
		if ( def && def->interpApplied ) {
			def->interpApplied = false;
			def->parms.origin = def->interpSavedOrigin;
			def->parms.axis = def->interpSavedAxis;
			R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
		}
	}
	for ( int i = 0; i < lights.Num(); i++ ) {
		idRenderLightLocal *light = lights[i] < world->lightDefs.Num() ? world->lightDefs[lights[i]] : NULL;
		if ( light && light->interpApplied ) {
			// the derived planes stay: only drawing reads them, and the next scene derives them again
			light->interpApplied = false;
			light->parms.origin = light->interpSavedOrigin;
			light->parms.axis = light->interpSavedAxis;
		}
	}
}

/*
====================
R_Interp_RestoreWorld
====================
*/
void R_Interp_RestoreWorld( idRenderWorldLocal *world ) {
	idRenderWorldLocal::frameInterp_t &in = world->interp;
	if ( in.applied ) {
		in.applied = false;
		R_Interp_Restore( world, in.entities, in.lights );
	}
	R_Interp_Restore( world, in.look.entities, in.look.lights );
}

/*
================================================================================================

	Late look

	The game reads the mouse at the start of a tic. A frame shows the time between two tics, after the game logic has run, so
	its camera is one tic and more behind the hand. What the mouse did since then is known, though: the camera is turned by it,
	and everything the player holds turns around the eye with it. The game never sees this. Its next tic gets the same mouse
	movement and arrives at the same angles, and a shot goes where that tic looks.

================================================================================================
*/

static const float	LOOK_JUDGE_ANGLE = 0.5f;	// degrees the mouse has to turn before the view is compared with it
static const float	LOOK_FOLLOW_SHARE = 0.25f;	// a view that turns by less than this share doesn't follow
static const float	LOOK_MAX_PITCH = 89.0f;		// the game's own limit

/*
====================
R_Interp_CheckFollow

	The PDA, a cutscene or a hallucination takes the mouse away from the view. The game doesn't tell, and the original game
	library never will, but it shows: the mouse turns and the view stands still. Pitch and yaw apart, because at the end of its
	range the pitch stands still alone. Recoil only adds movement, so it can't be mistaken for standing still.
====================
*/
static void R_Interp_CheckFollow( idRenderWorldLocal::lateLook_t &look, const idMat3 &viewaxis ) {
	if ( look.tic.time == look.judged.time ) {
		return;
	}
	const idAngles angles = viewaxis[0].ToAngles();
	const float view[2] = { angles.pitch, angles.yaw };
	const float mouse[2] = { (float)( look.tic.pitch - look.judged.pitch ), (float)( look.tic.yaw - look.judged.yaw ) };
	for ( int i = 0; i < 2; i++ ) {
		if ( look.judged.time == 0.0 ) {
			look.mouseMoved[i] = look.viewMoved[i] = 0.0f;
		} else {
			look.mouseMoved[i] += mouse[i];
			look.viewMoved[i] += idMath::AngleNormalize180( view[i] - look.judgedView[i] );
			if ( idMath::Fabs( look.mouseMoved[i] ) >= LOOK_JUDGE_ANGLE ) {
				look.follows[i] = idMath::Fabs( look.viewMoved[i] ) >= LOOK_FOLLOW_SHARE * idMath::Fabs( look.mouseMoved[i] );
				look.mouseMoved[i] = look.viewMoved[i] = 0.0f;
			}
		}
		look.judgedView[i] = view[i];
	}
	look.judged = look.tic;
}

/*
====================
R_Interp_TurnView

	shown: what the mouse had done at the time the view shows
====================
*/
static void R_Interp_TurnView( idRenderWorldLocal::lateLook_t &look, const mouseLook_t &shown, renderView_t &view ) {
	const float pitch = look.follows[0] ? (float)( look.now.pitch - shown.pitch ) : 0.0f;
	const float yaw = look.follows[1] ? (float)( look.now.yaw - shown.yaw ) : 0.0f;
	if ( pitch == 0.0f && yaw == 0.0f ) {
		return;
	}
	const idAngles from( idMath::AngleNormalize180( view.viewaxis[0].ToAngles().pitch ), view.viewaxis[0].ToYaw(), 0.0f );
	idAngles to( from.pitch + pitch, from.yaw + yaw, 0.0f );
	// recoil can be beyond the limit already
	to.pitch = idMath::ClampFloat( Min( -LOOK_MAX_PITCH, from.pitch ), Max( LOOK_MAX_PITCH, from.pitch ), to.pitch );
	view.viewaxis *= from.ToMat3().Transpose() * to.ToMat3();
}

/*
====================
R_Interp_HoldEntity
====================
*/
void R_Interp_HoldEntity( idRenderWorldLocal *world, idRenderEntityLocal *def, const renderEntity_t *re ) {
	if ( !def->lookListed && re->weaponDepthHack && re->allowSurfaceInViewID ) {
		def->lookListed = true;
		world->interp.look.entities.AddUnique( def->index );
	}
}

/*
====================
R_Interp_HoldLight
====================
*/
void R_Interp_HoldLight( idRenderWorldLocal *world, idRenderLightLocal *light ) {
	if ( !light->lookListed && light->parms.allowLightInViewID ) {
		light->lookListed = true;
		world->interp.look.lights.AddUnique( light->index );
	}
}

/*
====================
R_Interp_ApplyLook
====================
*/
void R_Interp_ApplyLook( idRenderWorldLocal *world ) {
	idRenderWorldLocal::lateLook_t &look = world->interp.look;

	for ( int i = look.entities.Num() - 1; i >= 0; i-- ) {
		const int index = look.entities[i];
		idRenderEntityLocal *def = index < world->entityDefs.Num() ? world->entityDefs[index] : NULL;
		if ( !def || !def->lookListed ) {
			look.entities.RemoveIndex( i );		// freed, or another entity's by now
			continue;
		}
		if ( !look.turned || !def->parms.weaponDepthHack || def->parms.allowSurfaceInViewID != look.viewID ) {
			continue;
		}
		if ( !def->interpApplied ) {
			def->interpSavedOrigin = def->parms.origin;
			def->interpSavedAxis = def->parms.axis;
			def->interpApplied = true;
		}
		if ( look.fromTic ) {
			def->parms.origin = def->interpSavedOrigin;
			def->parms.axis = def->interpSavedAxis;
		}
		def->parms.origin = look.eye + ( def->parms.origin - look.eyeBefore ) * look.turn;
		def->parms.axis *= look.turn;
		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
	}

	for ( int i = look.lights.Num() - 1; i >= 0; i-- ) {
		const int index = look.lights[i];
		idRenderLightLocal *light = index < world->lightDefs.Num() ? world->lightDefs[index] : NULL;
		if ( !light || !light->lookListed ) {
			look.lights.RemoveIndex( i );
			continue;
		}
		if ( !look.turned || light->parms.allowLightInViewID != look.viewID ) {
			if ( light->lookTurned ) {
				light->lookTurned = false;
				R_DeriveLightData( light );		// its planes still belong to the last turned view
			}
			continue;
		}
		if ( !light->interpApplied ) {
			light->interpSavedOrigin = light->parms.origin;
			light->interpSavedAxis = light->parms.axis;
			light->interpApplied = true;
		}
		if ( look.fromTic ) {
			light->parms.origin = light->interpSavedOrigin;
			light->parms.axis = light->interpSavedAxis;
		}
		light->parms.origin = look.eye + ( light->parms.origin - look.eyeBefore ) * look.turn;
		light->parms.axis *= look.turn;
		light->lookTurned = true;
		R_DeriveLightData( light );
	}
}

/*
================================================================================================

	Camera

================================================================================================
*/

/*
====================
R_Interp_ViewBetweenTics

	shown: what the mouse had done at the time the view shows
	Returns true if there was more than one tic since the last frame.
====================
*/
static bool R_Interp_ViewBetweenTics( idRenderWorldLocal *world, renderView_t &view, mouseLook_t &shown ) {
	idRenderWorldLocal::frameInterp_t &in = world->interp;
	if ( !in.active || in.numViews >= INTERP_MAX_VIEWS ) {
		return false;
	}
	// the game draws the same scenes in the same order every frame; if that changes, the jump test catches it
	idRenderWorldLocal::interpView_t &v = in.views[in.numViews++];
	if ( v.tic != in.tic ) {
		v.prev = v.cur;
		v.prevLook = v.look;
		v.prevTic = v.tic;
		v.tic = in.tic;
	}
	v.cur = view;
	v.look = in.look.tic;

	const int tics = in.tic - v.prevTic;
	if ( v.prevTic >= 0 && tics <= Com_GameTics( INTERP_MAX_TICS ) && idMath::Fabs( v.prev.fov_x - view.fov_x ) <= INTERP_MAX_FOV_CHANGE
		&& !R_Interp_IsJump( v.prev.vieworg, v.prev.viewaxis, view.vieworg, view.viewaxis, tics ) ) {
		// below 60 FPS the camera was last seen several tics ago, the entities know the tic before this one
		const float t = ( tics - 1 + in.fraction ) / tics;
		R_Interp_Transform( v.prev.vieworg, v.prev.viewaxis, v.cur.vieworg, v.cur.viewaxis, t, view.vieworg, view.viewaxis );
		view.fov_x = v.prev.fov_x + ( v.cur.fov_x - v.prev.fov_x ) * t;
		view.fov_y = v.prev.fov_y + ( v.cur.fov_y - v.prev.fov_y ) * t;
		view.time = v.prev.time + idMath::Ftoi( ( v.cur.time - v.prev.time ) * t + 0.5f );
		shown.pitch = v.prevLook.pitch + ( v.look.pitch - v.prevLook.pitch ) * t;
		shown.yaw = v.prevLook.yaw + ( v.look.yaw - v.prevLook.yaw ) * t;
		shown.time = v.prevLook.time + ( v.look.time - v.prevLook.time ) * t;
	}
	// smoke and other models the game rebuilds per frame empty themselves and expect a new time each frame
	if ( view.time == v.drawnTime ) {
		view.forceUpdate = true;
	}
	v.drawnTime = view.time;
	return v.prevTic >= 0 && tics > 1;
}

/*
====================
R_Interp_View
====================
*/
void R_Interp_View( idRenderWorldLocal *world, renderView_t &view ) {
	idRenderWorldLocal::lateLook_t &look = world->interp.look;
	const bool player = view.viewID != 0;		// what a camera of the level shows has none
	look.turned = false;
	if ( player ) {
		R_Interp_CheckFollow( look, view.viewaxis );
	}
	mouseLook_t shown = look.tic;
	const renderView_t tic = view;
	const bool severalTics = R_Interp_ViewBetweenTics( world, view, shown );
	if ( player ) {
		// Several tics since the last frame: the first of them got all of the mouse movement, so the view, which moves evenly
		// through them all, and the gun, which knows the last two, would come apart. The gun goes where the last tic had it.
		look.fromTic = severalTics;
		const renderView_t before = severalTics ? tic : view;
		if ( look.on ) {
			R_Interp_TurnView( look, shown, view );
		}
		look.turned = before.vieworg != view.vieworg || before.viewaxis != view.viewaxis || severalTics;
		look.turn = before.viewaxis.Transpose() * view.viewaxis;
		look.eyeBefore = before.vieworg;
		look.eye = view.vieworg;
		look.viewID = view.viewID;
		MouseDelay_Read( look.on && look.follows[1] ? look.now.time : shown.time );
	}
}

/*
================================================================================================

	Skinned models

================================================================================================
*/

/*
====================
R_Interp_FreePose
====================
*/
void R_Interp_FreePose( idRenderEntityLocal *def ) {
	for ( int i = 0; i < 2; i++ ) {
		if ( def->poseJoints[i] ) {
			Mem_Free16( def->poseJoints[i] );
			def->poseJoints[i] = NULL;
		}
		def->poseTic[i] = -1;
	}
	def->poseNumJoints = 0;
}

/*
====================
R_Interp_Pose
====================
*/
const renderEntity_t *R_Interp_Pose( idRenderEntityLocal *def, renderEntity_t &copy ) {
	const idRenderWorldLocal *world = def->world;
	if ( !world->interp.applied || !def->parms.joints || def->parms.numJoints <= 0 ) {
		// not drawing a scene of the smooth world: a model trace of the game wants the pose of the tic
		if ( def->poseBlended ) {
			def->poseBlended = false;
			R_RenderThread_Sync();		// the back end may still draw it
			R_ClearEntityDefDynamicModel( def );
		}
		return &def->parms;
	}
	const int tic = world->interp.tic;
	const int numJoints = def->parms.numJoints;
	const size_t size = numJoints * sizeof( idJointMat );
	if ( def->poseNumJoints != numJoints || def->poseModel != def->parms.hModel ) {
		R_Interp_FreePose( def );
		def->poseNumJoints = numJoints;
		def->poseModel = def->parms.hModel;
		def->poseJoints[0] = (idJointMat *)Mem_Alloc16( size );
		def->poseJoints[1] = (idJointMat *)Mem_Alloc16( size );
	}
	if ( def->poseTic[def->poseCur] != tic ) {
		def->poseCur ^= 1;
		def->poseTic[def->poseCur] = tic;
		memcpy( def->poseJoints[def->poseCur], def->parms.joints, size );
		def->poseMoved = def->poseTic[def->poseCur ^ 1] >= 0
			&& memcmp( def->poseJoints[0], def->poseJoints[1], size ) != 0;
	}
	const int prev = def->poseCur ^ 1;
	const int tics = tic - def->poseTic[prev];
	float t = 1.0f;
	if ( def->poseMoved && def->poseTic[prev] >= 0 && tics <= Com_GameTics( INTERP_MAX_TICS ) ) {
		t = ( tics - 1 + world->interp.fraction ) / tics;
	}
	if ( t >= 1.0f ) {
		if ( def->poseBlended ) {
			def->poseBlended = false;
			R_ClearEntityDefDynamicModel( def );
		}
		return &def->parms;
	}
	if ( !def->poseBlended || def->poseBlendFrame != tr.frameCount ) {
		def->poseBlended = true;
		def->poseBlendFrame = tr.frameCount;
		R_ClearEntityDefDynamicModel( def );
	}
	if ( def->dynamicModel ) {
		return &def->parms;		// skinned for this frame already
	}
	// frame memory: the skinning jobs read it after this returns
	idJointMat *joints = (idJointMat *)R_FrameAlloc( size + 16 );
	joints = (idJointMat *)( ( (uintptr_t)joints + 15 ) & ~(uintptr_t)15 );
	const float *from = def->poseJoints[prev]->ToFloatPtr();
	const float *to = def->poseJoints[def->poseCur]->ToFloatPtr();
	float *out = joints->ToFloatPtr();
	for ( int i = 0; i < numJoints * 12; i++ ) {
		out[i] = from[i] + ( to[i] - from[i] ) * t;
	}
	copy = def->parms;
	copy.joints = joints;
	return &copy;
}
