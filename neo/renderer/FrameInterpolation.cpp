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
R_Interp_RestoreWorld
====================
*/
void R_Interp_RestoreWorld( idRenderWorldLocal *world ) {
	idRenderWorldLocal::frameInterp_t &in = world->interp;
	if ( !in.applied ) {
		return;
	}
	in.applied = false;
	for ( int i = 0; i < in.entities.Num(); i++ ) {
		idRenderEntityLocal *def = in.entities[i] < world->entityDefs.Num() ? world->entityDefs[in.entities[i]] : NULL;
		if ( def && def->interpApplied ) {
			def->interpApplied = false;
			def->parms.origin = def->interpSavedOrigin;
			def->parms.axis = def->interpSavedAxis;
			R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
		}
	}
	for ( int i = 0; i < in.lights.Num(); i++ ) {
		idRenderLightLocal *light = in.lights[i] < world->lightDefs.Num() ? world->lightDefs[in.lights[i]] : NULL;
		if ( light && light->interpApplied ) {
			// the derived planes stay: only drawing reads them, and the next scene derives them again
			light->interpApplied = false;
			light->parms.origin = light->interpSavedOrigin;
			light->parms.axis = light->interpSavedAxis;
		}
	}
}

/*
================================================================================================

	Camera

================================================================================================
*/

/*
====================
R_Interp_View
====================
*/
void R_Interp_View( idRenderWorldLocal *world, renderView_t &view ) {
	idRenderWorldLocal::frameInterp_t &in = world->interp;
	if ( !in.active || in.numViews >= INTERP_MAX_VIEWS ) {
		return;
	}
	// the game draws the same scenes in the same order every frame; if that changes, the jump test catches it
	idRenderWorldLocal::interpView_t &v = in.views[in.numViews++];
	if ( v.tic != in.tic ) {
		v.prev = v.cur;
		v.prevTic = v.tic;
		v.tic = in.tic;
	}
	v.cur = view;

	const int tics = in.tic - v.prevTic;
	if ( v.prevTic >= 0 && tics <= Com_GameTics( INTERP_MAX_TICS ) && idMath::Fabs( v.prev.fov_x - view.fov_x ) <= INTERP_MAX_FOV_CHANGE
		&& !R_Interp_IsJump( v.prev.vieworg, v.prev.viewaxis, view.vieworg, view.viewaxis, tics ) ) {
		// below 60 FPS the camera was last seen several tics ago, the entities know the tic before this one
		const float t = ( tics - 1 + in.fraction ) / tics;
		R_Interp_Transform( v.prev.vieworg, v.prev.viewaxis, v.cur.vieworg, v.cur.viewaxis, t, view.vieworg, view.viewaxis );
		view.fov_x = v.prev.fov_x + ( v.cur.fov_x - v.prev.fov_x ) * t;
		view.fov_y = v.prev.fov_y + ( v.cur.fov_y - v.prev.fov_y ) * t;
		view.time = v.prev.time + idMath::Ftoi( ( v.cur.time - v.prev.time ) * t + 0.5f );
	}
	// smoke and other models the game rebuilds per frame empty themselves and expect a new time each frame
	if ( view.time == v.drawnTime ) {
		view.forceUpdate = true;
	}
	v.drawnTime = view.time;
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
