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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
===============================================================================

	idRenderEntityLocal and idRenderLightLocal, the renderer's own record of a model or light in the world. The game only
	holds their number, see idRenderWorldLocal::AddEntityDef.

===============================================================================
*/

#include <atomic>	// Code Modification - Strand Hair: for StrandHair.h
#include <memory>
#include <vector>

#include "sys/platform.h"

#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/StrandHair.h"	// Code Modification - Strand Hair

idRenderEntityLocal::idRenderEntityLocal() {
	memset( &parms, 0, sizeof( parms ) );
	memset( modelMatrix, 0, sizeof( modelMatrix ) );

	world					= NULL;
	index					= 0;
	lastModifiedFrameNum	= 0;
	archived				= false;
	dynamicModel			= NULL;
	dynamicModelFrameCount	= 0;
	cachedDynamicModel		= NULL;
	jointsHash				= 0;	// Code Modification - Unchanged Pose
	preparedViewCount		= -1;	// Code Modification - Parallel Monsters
	keptPoseFrame			= -1000;	// Code Modification - Kept Pose Streaming
	// Code Modification - Monster Crowds
	poseSlice				= 0;
	poseInterval			= 0;
	poseKept				= false;
	poseSliceModel			= NULL;
	poseSliceSkin			= NULL;
	poseSliceShader			= NULL;
	poseSliceOverlay		= NULL;
	// End of Code Modification - Monster Crowds
	// Code Modification - Real Hair
	hairShown				= true;
	hairFrame				= -1;
	// End of Code Modification - Real Hair
	// Code Modification - Strand Hair
	strandsShown			= false;
	strandLevel				= 0;
	strandFrame				= -1;
	strandSim				= NULL;
	// End of Code Modification - Strand Hair
	worldArea				= -1;	// Code Modification - Light Reach
	wallPanelArea			= -1;	// Code Modification - Wall Panels
	charred					= 0.0f;	// Code Modification - Spreading Fire
	referenceBounds			= bounds_zero;
	viewCount				= 0;
	viewEntity				= NULL;
	reflectionViewCount		= 0;	// Code Modification - Glass Reflections
	visibleCount			= 0;
	decals					= NULL;
	overlay					= NULL;
	entityRefs				= NULL;
	firstInteraction		= NULL;
	lastInteraction			= NULL;
	needsPortalSky			= false;
	// Code Modification - Uncapped Frame Rate
	interpTic				= -1;
	interpListed			= false;
	interpApplied			= false;
	interpPass				= 0;
	poseJoints[0]			= NULL;
	poseJoints[1]			= NULL;
	poseTic[0]				= -1;
	poseTic[1]				= -1;
	poseCur					= 0;
	poseNumJoints			= 0;
	poseModel				= NULL;
	poseMoved				= false;
	poseBlended				= false;
	poseBlendFrame			= -1;
	lookListed				= false;	// Code Modification - Late Look
	// End of Code Modification - Uncapped Frame Rate
}

// Code Modification - Strand Hair
/*
====================
idRenderEntityLocal::~idRenderEntityLocal
====================
*/
idRenderEntityLocal::~idRenderEntityLocal() {
	R_Strands_FreeSim( this );
}
// End of Code Modification - Strand Hair

void idRenderEntityLocal::FreeRenderEntity() {
}

void idRenderEntityLocal::UpdateRenderEntity( const renderEntity_t *re, bool forceUpdate ) {
}

void idRenderEntityLocal::GetRenderEntity( renderEntity_t *re ) {
}

void idRenderEntityLocal::ForceUpdate() {
}

int idRenderEntityLocal::GetIndex() {
	return index;
}

void idRenderEntityLocal::ProjectOverlay( const idPlane localTextureAxis[2], const idMaterial *material ) {
}
void idRenderEntityLocal::RemoveDecals() {
}

//======================================================================

idRenderLightLocal::idRenderLightLocal() {
	memset( &parms, 0, sizeof( parms ) );
	memset( modelMatrix, 0, sizeof( modelMatrix ) );
	memset( shadowFrustums, 0, sizeof( shadowFrustums ) );
	memset( lightProject, 0, sizeof( lightProject ) );
	memset( frustum, 0, sizeof( frustum ) );
	memset( frustumWindings, 0, sizeof( frustumWindings ) );

	lightHasMoved			= false;
	lastMovedFrameNum		= 0;	// Code Modification - Moving Lights
	world					= NULL;
	index					= 0;
	areaNum					= 0;
	lastModifiedFrameNum	= 0;
	archived				= false;
	lightShader				= NULL;
	falloffImage			= NULL;
	globalLightOrigin		= vec3_zero;
	// Code Modification - Light Reach
	reachAreas				= 0;
	reachRadius				= -1.0f;
	// End of Code Modification - Light Reach
	// Code Modification - Lamp Shapes
	R_Lamps_Clear( lamp );
	lampKnown				= false;
	// End of Code Modification - Lamp Shapes
	frustumTris				= NULL;
	numShadowFrustums		= 0;
	viewCount				= 0;
	viewLight				= NULL;
	reflectionViewCount		= 0;	// Code Modification - Glass Reflections
	references				= NULL;
	foggedPortals			= NULL;
	firstInteraction		= NULL;
	lastInteraction			= NULL;
	// Code Modification - Uncapped Frame Rate
	interpTic				= -1;
	interpListed			= false;
	interpApplied			= false;
	interpPass				= 0;
	lookListed				= false;	// Code Modification - Late Look
	lookTurned				= false;
	// End of Code Modification - Uncapped Frame Rate
}

void idRenderLightLocal::FreeRenderLight() {
}
void idRenderLightLocal::UpdateRenderLight( const renderLight_t *re, bool forceUpdate ) {
}
void idRenderLightLocal::GetRenderLight( renderLight_t *re ) {
}
void idRenderLightLocal::ForceUpdate() {
}
int idRenderLightLocal::GetIndex() {
	return index;
}
