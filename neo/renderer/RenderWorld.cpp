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

	idRenderWorldLocal: the functions the game calls, see RenderWorld.h for what each one does.

	An entity or light changes:	UpdateEntityDef, UpdateLightDef
	A frame:					RenderScene. It ends in R_RenderView (tr_main.cpp)
	Bullets and use:			Trace, ModelTrace, GuiTrace
	Blood and bullet holes:		ProjectDecalOntoWorld, ProjectDecal, ProjectOverlay

===============================================================================
*/

#include "sys/platform.h"
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/Session.h"
#include "framework/DeclSkin.h"
#include "idlib/geometry/JointTransform.h"	// Code Modification - Unchanged Pose: sizeof( idJointMat )
#include "renderer/GuiModel.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Model_local.h"	// Code Modification - Fast Model Traces
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"	// Code Modification - Benchmark
#include "framework/GameProfile.h"	// Code Modification - Original Game Code
#include "framework/FrameTimes.h"	// Code Modification - Slow Frame Log
#include "renderer/ModelCarve.h"	// Code Modification - Flesh Tearing
#include "renderer/Vulkan/vk_public.h"	// Code Modification - Electric Arcs

static void R_DropPendingOverlays( const idRenderWorldLocal *world, qhandle_t entity );	// Code Modification - Render Thread

/*
===================
R_ListRenderLightDefs_f
===================
*/
void R_ListRenderLightDefs_f( const idCmdArgs &args ) {
	int			i;
	idRenderLightLocal	*ldef;

	if ( !tr.primaryWorld ) {
		return;
	}
	int active = 0;
	int	totalRef = 0;
	int	totalIntr = 0;

	for ( i = 0 ; i < tr.primaryWorld->lightDefs.Num() ; i++ ) {
		ldef = tr.primaryWorld->lightDefs[i];
		if ( !ldef ) {
			common->Printf( "%4i: FREED\n", i );
			continue;
		}

		// count up the interactions
		int	iCount = 0;
		for ( idInteraction *inter = ldef->firstInteraction; inter != NULL; inter = inter->lightNext ) {
			iCount++;
		}
		totalIntr += iCount;

		// count up the references
		int	rCount = 0;
		for ( areaReference_t *ref = ldef->references ; ref ; ref = ref->ownerNext ) {
			rCount++;
		}
		totalRef += rCount;

		common->Printf( "%4i: %3i intr %2i refs %s\n", i, iCount, rCount, ldef->lightShader->GetName());
		active++;
	}

	common->Printf( "%i lightDefs, %i interactions, %i areaRefs\n", active, totalIntr, totalRef );
}

/*
===================
R_ListRenderEntityDefs_f
===================
*/
void R_ListRenderEntityDefs_f( const idCmdArgs &args ) {
	int			i;
	idRenderEntityLocal	*mdef;

	if ( !tr.primaryWorld ) {
		return;
	}
	int active = 0;
	int	totalRef = 0;
	int	totalIntr = 0;

	for ( i = 0 ; i < tr.primaryWorld->entityDefs.Num() ; i++ ) {
		mdef = tr.primaryWorld->entityDefs[i];
		if ( !mdef ) {
			common->Printf( "%4i: FREED\n", i );
			continue;
		}

		// count up the interactions
		int	iCount = 0;
		for ( idInteraction *inter = mdef->firstInteraction; inter != NULL; inter = inter->entityNext ) {
			iCount++;
		}
		totalIntr += iCount;

		// count up the references
		int	rCount = 0;
		for ( areaReference_t *ref = mdef->entityRefs ; ref ; ref = ref->ownerNext ) {
			rCount++;
		}
		totalRef += rCount;

		common->Printf( "%4i: %3i intr %2i refs %s\n", i, iCount, rCount, mdef->parms.hModel->Name());
		active++;
	}

	common->Printf( "total active: %i\n", active );
}

/*
===================
idRenderWorldLocal::idRenderWorldLocal
===================
*/
idRenderWorldLocal::idRenderWorldLocal() {
	pendingViewFlags = 0;	// Code Modification - Game Profiles
	wallPanelsWanted = false;	// Code Modification - Wall Panels
	ClearMeshesAhead();	// Code Modification - Meshes Ahead
	mapName.Clear();
	mapTimeStamp = FILE_NOT_FOUND_TIMESTAMP;

	generateAllInteractionsCalled = false;

	areaNodes = NULL;
	numAreaNodes = 0;

	portalAreas = NULL;
	numPortalAreas = 0;

	doublePortals = NULL;
	numInterAreaPortals = 0;

	interactionTable = 0;
	interactionTableSize = 0;
	interactionTableCount = 0;

	// Code Modification - Uncapped Frame Rate
	interp.active = interp.applied = false;
	interp.tic = 0;
	interp.fraction = 1.0f;
	interp.pass = 0;
	interp.numViews = 0;
	for ( int i = 0; i < INTERP_MAX_VIEWS; i++ ) {
		interp.views[i].prevTic = interp.views[i].tic = -1;
		interp.views[i].drawnTime = -1;
	}
	interp.look.on = interp.look.turned = false;	// Code Modification - Late Look
	interp.look.follows[0] = interp.look.follows[1] = false;
	interp.look.judged.time = 0.0;
	// End of Code Modification - Uncapped Frame Rate
	lastDecalId = 0;	// Code Modification - Joined Decals
}

/*
===================
idRenderWorldLocal::~idRenderWorldLocal
===================
*/
idRenderWorldLocal::~idRenderWorldLocal() {
	// free all the entityDefs, lightDefs, portals, etc
	FreeWorld();

	// free up the debug lines, polys, and text
	RB_ClearDebugPolygons( 0 );
	RB_ClearDebugLines( 0 );
	RB_ClearDebugText( 0 );
}

// Code Modification - Growing Interaction Table
/*
===================
idRenderWorldLocal::InteractionSlot

The entities a light touches mostly follow each other in the list, so their slots do too.
===================
*/
ID_INLINE int idRenderWorldLocal::InteractionSlot( const idRenderLightLocal *ldef, const idRenderEntityLocal *edef ) const {
	return (int)( ( (unsigned int)ldef->index * 2654435761u + (unsigned int)edef->index ) & (unsigned int)( interactionTableSize - 1 ) );
}

/*
===================
idRenderWorldLocal::FindInteraction

Only with an interactionTable. NULL if the two have no interaction. Worker threads call it as well.
===================
*/
idInteraction *idRenderWorldLocal::FindInteraction( const idRenderLightLocal *ldef, const idRenderEntityLocal *edef ) const {
	idInteraction *inter = interactionTable[ InteractionSlot( ldef, edef ) ];
	while ( inter && ( inter->lightDef != ldef || inter->entityDef != edef ) ) {
		inter = inter->tableNext;
	}
	return inter;
}

/*
===================
idRenderWorldLocal::AddToInteractionTable
===================
*/
void idRenderWorldLocal::AddToInteractionTable( idInteraction *inter ) {
	if ( interactionTableCount >= interactionTableSize / 2 ) {
		ResizeInteractionTable( interactionTableSize * 2 );
	}
	idInteraction **slot = &interactionTable[ InteractionSlot( inter->lightDef, inter->entityDef ) ];
	inter->tableNext = *slot;
	*slot = inter;
	interactionTableCount++;
}

/*
===================
idRenderWorldLocal::RemoveFromInteractionTable
===================
*/
void idRenderWorldLocal::RemoveFromInteractionTable( idInteraction *inter ) {
	idInteraction **link = &interactionTable[ InteractionSlot( inter->lightDef, inter->entityDef ) ];
	while ( *link && *link != inter ) {
		link = &(*link)->tableNext;
	}
	if ( !*link ) {
		common->Error( "idRenderWorldLocal::RemoveFromInteractionTable: the interaction wasn't in the table" );
	}
	*link = inter->tableNext;
	inter->tableNext = NULL;
	interactionTableCount--;
}

/*
===================
idRenderWorldLocal::ResizeInteractionTable

Makes the table if there is none, and puts every interaction of the world into it.
===================
*/
void idRenderWorldLocal::ResizeInteractionTable( int size ) {
	if ( interactionTable ) {
		R_StaticFree( interactionTable );
	}
	interactionTable = (idInteraction **)R_ClearedStaticAlloc( size * sizeof( *interactionTable ) );
	interactionTableSize = size;
	interactionTableCount = 0;

	for ( int i = 0; i < lightDefs.Num(); i++ ) {
		if ( !lightDefs[i] ) {
			continue;
		}
		for ( idInteraction *inter = lightDefs[i]->firstInteraction; inter; inter = inter->lightNext ) {
			idInteraction **slot = &interactionTable[ InteractionSlot( inter->lightDef, inter->entityDef ) ];
			inter->tableNext = *slot;
			*slot = inter;
			interactionTableCount++;
		}
	}
}
// End of Code Modification - Growing Interaction Table

/*
===================
AddEntityDef
===================
*/
qhandle_t idRenderWorldLocal::AddEntityDef( const renderEntity_t *re ){
	// try and reuse a free spot
	int entityHandle = entityDefs.FindNull();
	if ( entityHandle == -1 ) {
		entityHandle = entityDefs.Append( NULL );
	}

	UpdateEntityDef( entityHandle, re );

	return entityHandle;
}

/*
==============
UpdateEntityDef

Does not write to the demo file, which will only be updated for
visible entities
==============
*/
int c_callbackUpdate;

// Code Modification - Unchanged Pose: the game updates an animated entity every frame it thinks, and every
// update of an entity with joints threw its skinned snapshot away, so the model was skinned again and got a
// new vertex cache block (and a new ray tracing BLAS) each frame even when the pose had not changed: 85
// surfaces of corpses at rest were rebuilt every frame on delta1 (2026-12-23). An update whose joints and
// other parms are the same as the last one now keeps the snapshot.
idCVar r_skipUnchangedPose( "r_skipUnchangedPose", "1", CVAR_RENDERER | CVAR_BOOL,
	"keep the skinned snapshot of an animated entity whose update has the same pose and parms as the last one" );

/*
====================
R_JointsHash

	0 = no joints; never 0 otherwise
====================
*/
static uint64_t R_JointsHash( const renderEntity_t *re ) {
	if ( !re->joints || re->numJoints <= 0 ) {
		return 0;
	}
	// FNV-1a over the joint matrices
	const byte *p = (const byte *)re->joints;
	const size_t n = (size_t)re->numJoints * sizeof( idJointMat );
	uint64_t h = 1469598103934665603ull;
	for ( size_t i = 0; i < n; i++ ) {
		h = ( h ^ p[i] ) * 1099511628211ull;
	}
	return h ? h : 1;
}
// End of Code Modification - Unchanged Pose

void idRenderWorldLocal::UpdateEntityDef( qhandle_t entityHandle, const renderEntity_t *re ) {
	if ( r_skipUpdates.GetBool() ) {
		return;
	}

	tr.pc.c_entityUpdates++;

	if ( !re->hModel && !re->callback ) {
		common->Error( "idRenderWorld::UpdateEntityDef: NULL hModel" );
	}

	// create new slots if needed
	if ( entityHandle < 0 || entityHandle > LUDICROUS_INDEX ) {
		common->Error( "idRenderWorld::UpdateEntityDef: index = %i", entityHandle );
	}
	renderEntity_t whole;	// Code Modification - Original Game Code: see Com_StructFromGame()
	re = Com_StructFromGame( re, whole );
	while ( entityHandle >= entityDefs.Num() ) {
		entityDefs.Append( NULL );
	}

	idRenderEntityLocal	*def = entityDefs[entityHandle];
	if ( def ) {

		if ( !re->forceUpdate ) {

			// check for exact match (OPTIMIZE: check through pointers more)
			if ( !re->joints && !re->callbackData && !def->dynamicModel && !memcmp( re, &def->parms, sizeof( *re ) ) ) {
				return;
			}

			// Code Modification - Unchanged Pose: same pose and parms as the snapshot was made from
			if ( r_skipUnchangedPose.GetBool() && re->joints && !re->callback && !re->callbackData && def->dynamicModel
				&& def->jointsHash != 0 && re->hModel == def->parms.hModel && re->numJoints == def->parms.numJoints ) {
				renderEntity_t same = *re;
				same.joints = def->parms.joints;	// the animator may hand over the same array with a new pose
				if ( !memcmp( &same, &def->parms, sizeof( same ) ) && R_JointsHash( re ) == def->jointsHash ) {
					def->parms.joints = re->joints;
					def->keptPoseFrame = tr.frameCount;	// Code Modification - Kept Pose Streaming: see vk_scene.cpp
					return;
				}
			}
			// End of Code Modification - Unchanged Pose

			// if the only thing that changed was shaderparms, we can just leave things as they are
			// after updating parms

			// if we have a callback function and the bounds, origin, axis and model match,
			// then we can leave the references as they are
			if ( re->callback ) {

				bool axisMatch = ( re->axis == def->parms.axis );
				bool originMatch = ( re->origin == def->parms.origin );
				bool boundsMatch = ( re->bounds == def->referenceBounds );
				bool modelMatch = ( re->hModel == def->parms.hModel );

				if ( boundsMatch && originMatch && axisMatch && modelMatch ) {
					// only clear the dynamic model and interaction surfaces if they exist
					c_callbackUpdate++;
					R_ClearEntityDefDynamicModel( def );
					def->parms = *re;
					return;
				}
			}
		}

		R_Interp_EntityUpdate( this, def, re );	// Code Modification - Uncapped Frame Rate

		// save any decals if the model is the same, allowing marks to move with entities
		if ( def->parms.hModel == re->hModel ) {
			R_FreeEntityDefDerivedData( def, true, true );
		} else {
			decalVolumes.ChangeModel( def, re->hModel );	// Code Modification - Decal Volumes: a body that is carved keeps its blood
			R_FreeEntityDefDerivedData( def, false, false );
			decalVolumes.ChangeModel( NULL, NULL );	// Code Modification - Decal Volumes
		}
	} else {
		// creating a new one
		def = new idRenderEntityLocal;
		entityDefs[entityHandle] = def;

		def->world = this;
		def->index = entityHandle;
	}

	def->parms = *re;
	def->jointsHash = r_skipUnchangedPose.GetBool() ? R_JointsHash( re ) : 0;	// Code Modification - Unchanged Pose
	R_Interp_HoldEntity( this, def, re );	// Code Modification - Late Look

	R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );

	def->lastModifiedFrameNum = tr.frameCount;
	if ( session->writeDemo && def->archived ) {
		WriteFreeEntity( entityHandle );
		def->archived = false;
	}

	// optionally immediately issue any callbacks
	if ( !r_useEntityCallbacks.GetBool() && def->parms.callback ) {
		R_IssueEntityDefCallback( def );
	}

	// based on the model bounds, add references in each area
	// that may contain the updated surface
	R_CreateEntityRefs( def );
}

/*
===================
FreeEntityDef

Frees all references and lit surfaces from the model, and
NULL's out it's entry in the world list
===================
*/
void idRenderWorldLocal::FreeEntityDef( qhandle_t entityHandle ) {
	idRenderEntityLocal	*def;

	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		common->Printf( "idRenderWorld::FreeEntityDef: handle %i > %i\n", entityHandle, entityDefs.Num() );
		return;
	}

	def = entityDefs[entityHandle];
	if ( !def ) {
		common->Printf( "idRenderWorld::FreeEntityDef: handle %i is NULL\n", entityHandle );
		return;
	}

	R_DropPendingOverlays( this, entityHandle );	// Code Modification - Render Thread
	R_FreeEntityDefDerivedData( def, false, false );
	R_Interp_FreePose( def );	// Code Modification - Uncapped Frame Rate

	if ( session->writeDemo && def->archived ) {
		WriteFreeEntity( entityHandle );
	}

	// if we are playing a demo, these will have been freed
	// in R_FreeEntityDefDerivedData(), otherwise the gui
	// object still exists in the game

	def->parms.gui[ 0 ] = NULL;
	def->parms.gui[ 1 ] = NULL;
	def->parms.gui[ 2 ] = NULL;

	delete def;
	entityDefs[ entityHandle ] = NULL;
}

/*
==================
GetRenderEntity
==================
*/
const renderEntity_t *idRenderWorldLocal::GetRenderEntity( qhandle_t entityHandle ) const {
	idRenderEntityLocal	*def;

	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		common->Printf( "idRenderWorld::GetRenderEntity: invalid handle %i [0, %i]\n", entityHandle, entityDefs.Num() );
		return NULL;
	}

	def = entityDefs[entityHandle];
	if ( !def ) {
		common->Printf( "idRenderWorld::GetRenderEntity: handle %i is NULL\n", entityHandle );
		return NULL;
	}

	return &def->parms;
}

/*
==================
AddLightDef
==================
*/
qhandle_t idRenderWorldLocal::AddLightDef( const renderLight_t *rlight ) {
	// try and reuse a free spot
	int lightHandle = lightDefs.FindNull();

	if ( lightHandle == -1 ) {
		lightHandle = lightDefs.Append( NULL );
	}
	UpdateLightDef( lightHandle, rlight );

	return lightHandle;
}

/*
=================
UpdateLightDef

The generation of all the derived interaction data will
usually be deferred until it is visible in a scene

Does not write to the demo file, which will only be done for visible lights
=================
*/
void idRenderWorldLocal::UpdateLightDef( qhandle_t lightHandle, const renderLight_t *rlight ) {
	if ( r_skipUpdates.GetBool() ) {
		return;
	}

	tr.pc.c_lightUpdates++;

	// create new slots if needed
	if ( lightHandle < 0 || lightHandle > LUDICROUS_INDEX ) {
		common->Error( "idRenderWorld::UpdateLightDef: index = %i", lightHandle );
	}
	renderLight_t whole;	// Code Modification - Original Game Code: see Com_StructFromGame()
	rlight = Com_StructFromGame( rlight, whole );
	while ( lightHandle >= lightDefs.Num() ) {
		lightDefs.Append( NULL );
	}

	bool justUpdate = false;
	idRenderLightLocal *light = lightDefs[lightHandle];
	if ( light ) {
		// if the shape of the light stays the same, we don't need to dump
		// any of our derived data, because shader parms are calculated every frame
		if ( rlight->axis == light->parms.axis && rlight->end == light->parms.end &&
			 rlight->lightCenter == light->parms.lightCenter && rlight->lightRadius == light->parms.lightRadius &&
			 rlight->noShadows == light->parms.noShadows && rlight->origin == light->parms.origin &&
			 rlight->parallel == light->parms.parallel && rlight->pointLight == light->parms.pointLight &&
			 rlight->right == light->parms.right && rlight->start == light->parms.start &&
			 rlight->target == light->parms.target && rlight->up == light->parms.up &&
			 rlight->shader == light->lightShader && rlight->prelightModel == light->parms.prelightModel ) {
			justUpdate = true;
		} else {
			// if we are updating shadows, the prelight model is no longer valid
			light->lightHasMoved = true;
			light->lastMovedFrameNum = tr.frameCount;	// Code Modification - Moving Lights
			R_Interp_LightUpdate( this, light, rlight );	// Code Modification - Uncapped Frame Rate
			R_FreeLightDefDerivedData( light );
		}
	} else {
		// create a new one
		light = new idRenderLightLocal;
		lightDefs[lightHandle] = light;

		light->world = this;
		light->index = lightHandle;
	}

	light->parms = *rlight;
	R_Interp_HoldLight( this, light );	// Code Modification - Late Look
	light->lastModifiedFrameNum = tr.frameCount;
	if ( session->writeDemo && light->archived ) {
		WriteFreeLight( lightHandle );
		light->archived = false;
	}

	if ( light->lightHasMoved ) {
		light->parms.prelightModel = NULL;
	}

	if (!justUpdate) {
		R_DeriveLightData( light );
		R_CreateLightRefs( light );
		R_CreateLightDefFogPortals( light );
	}
}

/*
====================
FreeLightDef

Frees all references and lit surfaces from the light, and
NULL's out it's entry in the world list
====================
*/
void idRenderWorldLocal::FreeLightDef( qhandle_t lightHandle ) {
	idRenderLightLocal	*light;

	if ( lightHandle < 0 || lightHandle >= lightDefs.Num() ) {
		common->Printf( "idRenderWorld::FreeLightDef: invalid handle %i [0, %i]\n", lightHandle, lightDefs.Num() );
		return;
	}

	light = lightDefs[lightHandle];
	if ( !light ) {
		common->Printf( "idRenderWorld::FreeLightDef: handle %i is NULL\n", lightHandle );
		return;
	}

	R_FreeLightDefDerivedData( light );

	if ( session->writeDemo && light->archived ) {
		WriteFreeLight( lightHandle );
	}

	delete light;
	lightDefs[lightHandle] = NULL;
}

/*
==================
GetRenderLight
==================
*/
const renderLight_t *idRenderWorldLocal::GetRenderLight( qhandle_t lightHandle ) const {
	idRenderLightLocal *def;

	if ( lightHandle < 0 || lightHandle >= lightDefs.Num() ) {
		common->Printf( "idRenderWorld::GetRenderLight: handle %i > %i\n", lightHandle, lightDefs.Num() );
		return NULL;
	}

	def = lightDefs[lightHandle];
	if ( !def ) {
		common->Printf( "idRenderWorld::GetRenderLight: handle %i is NULL\n", lightHandle );
		return NULL;
	}

	return &def->parms;
}

// Code Modification - Joined Decals: overlapping wet decals are drawn as one layer, so past a few of them a new
// splat on the same spot changes nothing visible but still costs its pixels. The oldest one it covers is
// dropped instead, which bounds the overdraw of a floor that keeps getting bled on. CPU cost: a scan of at
// most MAX_JOINED_DECALS entries per new wet decal.
idCVar r_decalMaxOverlap( "r_decalMaxOverlap", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"wet decals (blood) that may lie on one spot; the oldest one covered by a new decal is removed (0 = no limit)", 0, 256 );

static const int MAX_JOINED_DECALS = 4096;

/*
================
idRenderWorldLocal::NoteJoinedDecal

Returns the id for a new decal (0 = it isn't tracked) and the id of the decal it replaces (0 = none).
================
*/
int idRenderWorldLocal::NoteJoinedDecal( const idFixedWinding &winding, const idVec3 &projectionOrigin, const idMaterial *material, int startTime, int &replacedId ) {
	replacedId = 0;
	const int maxOverlap = r_decalMaxOverlap.GetInteger();
	if ( maxOverlap <= 0 || !R_DecalJoins( material ) ) {
		return 0;
	}

	joinedDecal_t decal;
	idPlane plane;
	winding.GetPlane( plane );
	const decalInfo_t info = material->GetDecalInfo();
	decal.startTime = startTime;
	decal.endTime = startTime + info.stayTime + info.fadeTime;
	decal.normal = plane.Normal();
	decal.origin = ( winding.GetCenter() + projectionOrigin ) * 0.5f;	// the winding is as far behind the surface
	// the short side: a long streak is not taken for something that covers a circle
	decal.radius = 0.5f * Min( ( winding[1].ToVec3() - winding[0].ToVec3() ).Length(), ( winding[2].ToVec3() - winding[1].ToVec3() ).Length() );

	int overlaps = 0;
	int replace = -1;
	int oldest = -1;
	for ( int i = 0; i < joinedDecals.Num(); i++ ) {
		const joinedDecal_t &d = joinedDecals[i];
		// faded, or from before the map was restarted
		if ( d.endTime <= startTime || d.startTime > startTime ) {
			joinedDecals[i] = joinedDecals[joinedDecals.Num() - 1];
			joinedDecals.SetNum( joinedDecals.Num() - 1, false );
			i--;
			continue;
		}
		if ( oldest < 0 || d.id < joinedDecals[oldest].id ) {
			oldest = i;
		}
		if ( d.normal * decal.normal < 0.9f ) {
			continue;
		}
		const float distSqr = ( d.origin - decal.origin ).LengthSqr();
		const float reach = Max( d.radius, decal.radius );
		if ( distSqr >= reach * reach ) {
			continue;	// neither lies on the other's center
		}
		overlaps++;
		// covered: the blood of a splat ends before the corners of its image
		const float inside = decal.radius - 0.6f * d.radius;
		if ( inside > 0.0f && distSqr < inside * inside && ( replace < 0 || d.id < joinedDecals[replace].id ) ) {
			replace = i;
		}
	}

	decal.id = ++lastDecalId;
	if ( overlaps >= maxOverlap && replace >= 0 ) {
		replacedId = joinedDecals[replace].id;
		joinedDecals[replace] = decal;
	} else if ( joinedDecals.Num() >= MAX_JOINED_DECALS ) {
		joinedDecals[oldest] = decal;	// stays on the world until it fades, it just isn't tracked anymore
	} else {
		joinedDecals.Append( decal );
	}
	return decal.id;
}
// End of Code Modification - Joined Decals

// Code Modification - Decal Volumes
/*
====================
R_HasTranslucentSurface
====================
*/
static bool R_HasTranslucentSurface( const idRenderModel *model ) {
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const idMaterial *shader = model->Surface( i )->shader;
		if ( shader && shader->Coverage() == MC_TRANSLUCENT && shader->IsDrawn() ) {
			return true;
		}
	}
	return false;
}
// End of Code Modification - Decal Volumes

/*
================
idRenderWorldLocal::ProjectDecalOntoWorld
================
*/
void idRenderWorldLocal::ProjectDecalOntoWorld( const idFixedWinding &winding, const idVec3 &projectionOrigin, const bool parallel, const float fadeDepth, const idMaterial *material, const int startTime ) {
	int i, areas[10], numAreas;
	const areaReference_t *ref;
	const portalArea_t *area;
	const idRenderModel *model;
	idRenderEntityLocal *def;
	decalProjectionInfo_t info, localInfo;

	if ( !idRenderModelDecal::CreateProjectionInfo( info, winding, projectionOrigin, parallel, fadeDepth, material, startTime ) ) {
		return;
	}

	// Code Modification - Joined Decals
	int replacedId;
	info.decalId = NoteJoinedDecal( winding, projectionOrigin, material, startTime, replacedId );
	// End of Code Modification - Joined Decals

	// Code Modification - Decal Volumes: one record for the level and one for each door or prop it touches, instead of
	// triangles cut from all of them. Glass still gets those, it isn't in the G-buffer.
	if ( replacedId ) {
		decalVolumes.Expire( replacedId );
	}
	const decalInfo_t times = material->GetDecalInfo();
	const decalRequest_t request = { -1, idFixedWinding( winding ), projectionOrigin, parallel, fadeDepth, material, startTime,
		startTime + times.stayTime + times.fadeTime, info.decalId };
	decalVolumes.Note( request );
	const bool volume = idDecalVolumes::Enabled()
		&& decalVolumes.BeginDecal( winding, projectionOrigin, parallel, fadeDepth, material, startTime, info.decalId );
	info.translucentOnly = volume;
	bool onLevel = false;
	idList<const idRenderEntityLocal *> receivers;	// an entity can be in several areas
	// End of Code Modification - Decal Volumes

	// get the world areas touched by the projection volume
	numAreas = BoundsInAreas( info.projectionBounds, areas, 10 );

	// check all areas for models
	for ( i = 0; i < numAreas; i++ ) {

		area = &portalAreas[ areas[i] ];

		// check all models in this area
		for ( ref = area->entityRefs.areaNext; ref != &area->entityRefs; ref = ref->areaNext ) {
			def = ref->entity;

			// completely ignore any dynamic or callback models
			model = def->parms.hModel;
			if ( model == NULL || model->IsDynamicModel() != DM_STATIC || def->parms.callback ) {
				continue;
			}

			if ( def->parms.customShader != NULL && !def->parms.customShader->AllowOverlays() ) {
				continue;
			}

			// Code Modification - Gore Textures: Blood landing near the player stuck to the player's own
			// weapon models (the view weapon and the world weapon hidden from the player's view), so
			// splats showed up on the gun. Models drawn only in or hidden from one view belong to a player.
			if ( def->parms.weaponDepthHack || def->parms.allowSurfaceInViewID || def->parms.suppressSurfaceInViewID ) {
				continue;
			}
			// End of Code Modification - Gore Textures

			idBounds bounds;
			bounds.FromTransformedBounds( model->Bounds( &def->parms ), def->parms.origin, def->parms.axis );

			// if the model bounds do not overlap with the projection bounds
			if ( !info.projectionBounds.IntersectsBounds( bounds ) ) {
				continue;
			}

			// transform the bounding planes, fade planes and texture axis into local space
			idRenderModelDecal::GlobalProjectionInfoToLocal( localInfo, info, def->parms.origin, def->parms.axis );
			localInfo.force = ( def->parms.customShader != NULL );

			// Code Modification - Decal Volumes
			if ( volume ) {
				if ( def->worldArea >= 0 ) {
					onLevel = true;
				} else if ( receivers.FindIndex( def ) < 0 ) {
					receivers.Append( def );
					decalVolumes.AddToEntity( def );
				}
				if ( !R_HasTranslucentSurface( model ) ) {
					continue;
				}
			}
			// End of Code Modification - Decal Volumes

			if ( !def->decals ) {
				def->decals = idRenderModelDecal::Alloc();
			}
			// Code Modification - Joined Decals
			if ( replacedId ) {
				idRenderModelDecal::ExpireDecal( def->decals, replacedId );
			}
			// End of Code Modification - Joined Decals
			def->decals->CreateDecal( model, localInfo );
		}
	}
	// Code Modification - Decal Volumes
	if ( onLevel ) {
		decalVolumes.AddToLevel( this );
	}
	// End of Code Modification - Decal Volumes
}

/*
====================
idRenderWorldLocal::ProjectDecal
====================
*/
void idRenderWorldLocal::ProjectDecal( qhandle_t entityHandle, const idFixedWinding &winding, const idVec3 &projectionOrigin, const bool parallel, const float fadeDepth, const idMaterial *material, const int startTime ) {
	decalProjectionInfo_t info, localInfo;

	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		common->Error( "idRenderWorld::ProjectOverlay: index = %i", entityHandle );
		return;
	}

	idRenderEntityLocal	*def = entityDefs[ entityHandle ];
	if ( !def ) {
		return;
	}

	const idRenderModel *model = def->parms.hModel;

	if ( model == NULL || model->IsDynamicModel() != DM_STATIC || def->parms.callback ) {
		return;
	}

	if ( !idRenderModelDecal::CreateProjectionInfo( info, winding, projectionOrigin, parallel, fadeDepth, material, startTime ) ) {
		return;
	}

	idBounds bounds;
	bounds.FromTransformedBounds( model->Bounds( &def->parms ), def->parms.origin, def->parms.axis );

	// if the model bounds do not overlap with the projection bounds
	if ( !info.projectionBounds.IntersectsBounds( bounds ) ) {
		return;
	}

	// Code Modification - Decal Volumes
	const decalInfo_t times = material->GetDecalInfo();
	const decalRequest_t request = { entityHandle, idFixedWinding( winding ), projectionOrigin, parallel, fadeDepth, material, startTime,
		startTime + times.stayTime + times.fadeTime, 0 };
	decalVolumes.Note( request );
	if ( idDecalVolumes::Enabled() && decalVolumes.BeginDecal( winding, projectionOrigin, parallel, fadeDepth, material, startTime, 0 ) ) {
		if ( def->worldArea >= 0 ) {
			decalVolumes.AddToLevel( this );
		} else {
			decalVolumes.AddToEntity( def );
		}
		if ( !R_HasTranslucentSurface( model ) ) {
			return;
		}
		info.translucentOnly = true;
	}
	// End of Code Modification - Decal Volumes

	// transform the bounding planes, fade planes and texture axis into local space
	idRenderModelDecal::GlobalProjectionInfoToLocal( localInfo, info, def->parms.origin, def->parms.axis );
	localInfo.force = ( def->parms.customShader != NULL );

	if ( def->decals == NULL ) {
		def->decals = idRenderModelDecal::Alloc();
	}
	def->decals->CreateDecal( model, localInfo );
}

// Code Modification - Render Thread: blood that runs down a body needs its posed vertexes, and posing them again in the middle
// of a game tic waited for the render thread and the graphics card. Such an overlay is put on after the last tic of the
// frame instead, before anything is drawn, so nobody sees a difference.
typedef struct {
	idRenderWorldLocal *	world;
	qhandle_t				entity;
	const idRenderModel *	model;
	idPlane					axis[2];
	const idMaterial *		material;
} pendingOverlay_t;

static idList<pendingOverlay_t>	pendingOverlays;

/*
====================
R_DropPendingOverlays
====================
*/
static void R_DropPendingOverlays( const idRenderWorldLocal *world, qhandle_t entity ) {
	for ( int i = pendingOverlays.Num() - 1; i >= 0; i-- ) {
		if ( pendingOverlays[i].world == world && ( entity < 0 || pendingOverlays[i].entity == entity ) ) {
			pendingOverlays.RemoveIndex( i );
		}
	}
}

/*
====================
R_ProjectPendingOverlays
====================
*/
void R_ProjectPendingOverlays( void ) {
	for ( int i = 0; i < pendingOverlays.Num(); i++ ) {
		const pendingOverlay_t o = pendingOverlays[i];
		const idRenderEntityLocal *def = o.world->entityDefs[o.entity];
		if ( def && def->parms.hModel == o.model ) {
			o.world->ProjectOverlay( o.entity, o.axis, o.material );
		}
	}
	pendingOverlays.SetNum( 0, false );
}
// End of Code Modification - Render Thread

/*
====================
idRenderWorldLocal::ProjectOverlay
====================
*/
void idRenderWorldLocal::ProjectOverlay( qhandle_t entityHandle, const idPlane localTextureAxis[2], const idMaterial *material ) {
	ProjectDryingOverlay( entityHandle, localTextureAxis, material, 0 );
}

/*
====================
idRenderWorldLocal::ProjectSkinOverlay
====================
*/
// Code Modification - Blood On Bodies
/*
====================
idRenderWorldLocal::ProjectSkinOverlay
====================
*/
void idRenderWorldLocal::ProjectSkinOverlay( qhandle_t entityHandle, const idPlane localTextureAxis[2], const idMaterial *material, const idVec3 &localPoint, const idVec3 &localNormal, const int joint, const int shape, const int id ) {
	idRenderEntityLocal *def = entityHandle >= 0 && entityHandle < entityDefs.Num() ? entityDefs[entityHandle] : NULL;
	if ( !def || def->parms.hModel->IsDynamicModel() != DM_CACHED ) {
		return;
	}
	if ( idDecalVolumes::Enabled() && decalVolumes.AddToSkin( def, localTextureAxis, material, localPoint, -localNormal, joint, shape, id ) ) {
		return;
	}
	// the old overlays only know pictures, and can't be moved
	if ( shape == SKIN_PICTURE && id == 0 ) {
		ProjectOverlay( entityHandle, localTextureAxis, material );
	}
}

bool idRenderWorldLocal::ProjectPool( const idVec3 &origin, const idVec3 &normal, const float radius, const float depth, const idMaterial *material, const int startTime, const int id ) {
	return idDecalVolumes::Enabled() && decalVolumes.AddPool( this, origin, normal, radius, depth, material, startTime, id );
}
// End of Code Modification - Blood On Bodies

// Code Modification - Spreading Fire
/*
====================
idRenderWorldLocal::SetCharred
====================
*/
void idRenderWorldLocal::SetCharred( qhandle_t entityHandle, const float charred ) {
	idRenderEntityLocal *def = entityHandle >= 0 && entityHandle < entityDefs.Num() ? entityDefs[entityHandle] : NULL;
	if ( def ) {
		def->charred = idMath::ClampFloat( 0.0f, 1.0f, charred );
	}
}
// End of Code Modification - Spreading Fire

// Code Modification - Electric Arcs
/*
====================
idRenderWorldLocal::AddArcBurst
====================
*/
void idRenderWorldLocal::AddArcBurst( const arcBurst_t &burst ) {
	VK_Arcs_AddBurst( this, burst );
}
// End of Code Modification - Electric Arcs

// Code Modification - Room Temperature
/*
====================
idRenderWorldLocal::Temperature
====================
*/
float idRenderWorldLocal::Temperature( const idVec3 &point ) {
	return roomTemperature.At( *this, point );
}

/*
====================
idRenderWorldLocal::SetAreaTemperature
====================
*/
void idRenderWorldLocal::SetAreaTemperature( int areaNum, const float celsius, const char *roomName ) {
	roomTemperature.SetArea( areaNum, celsius, roomName );
}
// End of Code Modification - Room Temperature

/*
====================
idRenderWorldLocal::ProjectDryingOverlay
====================
*/
// Code Modification - Blood Tracks: startTime, for overlays that dry
void idRenderWorldLocal::ProjectDryingOverlay( qhandle_t entityHandle, const idPlane localTextureAxis[2], const idMaterial *material, const int startTime ) {

	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		common->Error( "idRenderWorld::ProjectOverlay: index = %i", entityHandle );
		return;
	}

	idRenderEntityLocal	*def = entityDefs[ entityHandle ];
	if ( !def ) {
		return;
	}

	const renderEntity_t *refEnt = &def->parms;

	idRenderModel *model = refEnt->hModel;
	if ( model->IsDynamicModel() != DM_CACHED ) {	// FIXME: probably should be MD5 only
		return;
	}
	// Code Modification - Decal Volumes
	if ( idDecalVolumes::Enabled() && decalVolumes.AddToBody( def, localTextureAxis, material, startTime ) ) {
		return;
	}
	// End of Code Modification - Decal Volumes
	// Code Modification - Render Thread
	if ( R_RenderThread_Busy() ) {
		pendingOverlay_t o;
		o.world = this;
		o.entity = entityHandle;
		o.model = model;
		o.axis[0] = localTextureAxis[0];
		o.axis[1] = localTextureAxis[1];
		o.material = material;
		pendingOverlays.Append( o );
		return;
	}
	// End of Code Modification - Render Thread
	model = R_EntityDefDynamicModel( def );

	if ( def->overlay == NULL ) {
		def->overlay = idRenderModelOverlay::Alloc();
	}
	def->overlay->CreateOverlay( model, localTextureAxis, material );
	// Code Modification - Unchanged Pose: the snapshot gets the new overlay only when it is made again, so the
	// next update must not keep it
	def->jointsHash = 0;
	// End of Code Modification - Unchanged Pose
}

/*
====================
idRenderWorldLocal::RemoveDecals
====================
*/
void idRenderWorldLocal::RemoveDecals( qhandle_t entityHandle ) {
	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		common->Error( "idRenderWorld::ProjectOverlay: index = %i", entityHandle );
		return;
	}

	idRenderEntityLocal	*def = entityDefs[ entityHandle ];
	if ( !def ) {
		return;
	}
	R_DropPendingOverlays( this, entityHandle );	// Code Modification - Render Thread

	R_FreeEntityDefDecals( def );
	R_FreeEntityDefOverlay( def );
}

/*
====================
SetRenderView

Sets the current view so any calls to the render world will use the correct parms.
====================
*/
void idRenderWorldLocal::SetRenderView( const renderView_t *renderView ) {
	renderView_t whole;	// Code Modification - Original Game Code: see Com_StructFromGame()
	tr.primaryRenderView = *Com_StructFromGame( renderView, whole );
}

/*
====================
idRenderWorldLocal::RenderSceneWithFlags

Code Modification - Game Profiles: Quake 4 renders its portal sky as a view of its own before the
primary view. The flags reach the renderer through viewDef_t::renderView.q4.viewFlags.
====================
*/
void idRenderWorldLocal::RenderSceneWithFlags( const renderView_t *renderView, int viewFlags ) {
	pendingViewFlags = viewFlags;
	RenderScene( renderView );
	pendingViewFlags = 0;	// also when RenderScene returned early
}
// End of Code Modification - Game Profiles

/*
====================
RenderScene

Draw a 3D view into a part of the window, then return
to 2D drawing.

Rendering a scene may require multiple views to be rendered
to handle mirrors,
====================
*/
extern void R_SetupViewFrustum( viewDef_t* viewDef );
extern void R_SetupProjection( viewDef_t * viewDef );
// Code Modification - Render Thread: see R_FrontEndBusy(). A destructor also counts down when an error leaves the scene.
static int sceneDepth = 0;
struct sceneScope_t {
	sceneScope_t( void ) { sceneDepth++; }
	~sceneScope_t( void ) { sceneDepth--; }
};

/*
====================
R_FrontEndBusy
====================
*/
bool R_FrontEndBusy( void ) {
	return sceneDepth > 0 || tr.currentRenderCrop > 0;
}
// End of Code Modification - Render Thread

// Code Modification - Two Eyes
/*
====================
SetupEye

	Moves the view to one eye and to its half of the picture. Real headsets look a little outward with each eye, which
	needs lopsided projections; for the cost, the size and the angle count (vrTest, framework/Benchmark.cpp).
====================
*/
static void SetupEye( viewDef_t *view, int eye ) {
	const int width = tr.renderCrops[tr.currentRenderCrop].width / 2;
	view->viewport.x1 = eye * width;
	view->viewport.x2 = view->viewport.x1 + width - 1;
	view->scissor.x1 = 0;
	view->scissor.x2 = width - 1;
	view->renderView.fov_y = EYE_FOV_Y;
	view->renderView.fov_x = 2.0f * RAD2DEG( idMath::ATan( idMath::Tan( DEG2RAD( EYE_FOV_Y * 0.5f ) ) * EYE_WIDTH / EYE_HEIGHT ) );
	view->renderView.vieworg += view->renderView.viewaxis[1] * ( eye ? -0.5f * EYE_DISTANCE : 0.5f * EYE_DISTANCE );
}
// End of Code Modification - Two Eyes

void idRenderWorldLocal::RenderScene( const renderView_t *renderView ) {
	const sceneScope_t scope;	// Code Modification - Render Thread
	// Code Modification - Render Thread: the back end is idle before this touches renderer state
	R_RenderThread_Sync();
	// End of Code Modification - Render Thread
#ifndef	ID_DEDICATED
	renderView_t	copy;

	if ( !glConfig.isInitialized ) {
		return;
	}

	renderView_t whole;	// Code Modification - Original Game Code: see Com_StructFromGame()
	renderView = Com_StructFromGame( renderView, whole );
	copy = *renderView;
	// Code Modification - Uncapped Frame Rate: the camera and everything that moved are drawn part of the way from the previous tic to
	// this one. The game's own values are back in place before this returns.
	if ( interp.active || interp.look.on ) {	// Code Modification - Late Look
		R_Interp_View( this, copy );
		renderView = &copy;
	}
	// End of Code Modification - Uncapped Frame Rate

	// skip front end rendering work, which will result
	// in only gui drawing
	if ( r_skipFrontEnd.GetBool() ) {
		return;
	}

	if ( renderView->fov_x <= 0 || renderView->fov_y <= 0 ) {
		common->Error( "idRenderWorld::RenderScene: bad FOVs: %f, %f", renderView->fov_x, renderView->fov_y );
	}

	R_Interp_ApplyWorld( this );	// Code Modification - Uncapped Frame Rate
	R_Interp_ApplyLook( this );	// Code Modification - Late Look
	TurnWallPanels( renderView->time );	// Code Modification - Turning Fans

	// close any gui drawing
	tr.guiModel->EmitFullScreen();
	tr.guiModel->Clear();

	decalVolumes.FollowSwitch( this );	// Code Modification - Decal Volumes
	R_FreeCarvedModels();	// Code Modification - Flesh Tearing: the bodies' old meshes, see idModelCarverLocal::Free

	int startTime = Sys_Milliseconds();
	const double preciseStart = Sys_MillisecondsPrecise();	// Code Modification - Benchmark

	// setup view parms for the initial view
	//
	viewDef_t		*parms = (viewDef_t *)R_ClearedFrameAlloc( sizeof( *parms ) );
	parms->renderView = *renderView;
	// Code Modification - Game Profiles: only RenderSceneWithFlags sets view flags
	parms->renderView.q4.viewFlags = pendingViewFlags;
	pendingViewFlags = 0;
	// End of Code Modification - Game Profiles

	if ( tr.takingScreenshot ) {
		parms->renderView.forceUpdate = true;
	}

	// set up viewport, adjusted for resolution and OpenGL style 0 at the bottom
	tr.RenderViewToViewport( &parms->renderView, &parms->viewport );

	// the scissor bounds may be shrunk in subviews even if
	// the viewport stays the same
	// this scissor range is local inside the viewport
	parms->scissor.x1 = 0;
	parms->scissor.y1 = 0;
	parms->scissor.x2 = parms->viewport.x2 - parms->viewport.x1;
	parms->scissor.y2 = parms->viewport.y2 - parms->viewport.y1;


	const int eyes = renderView->viewID != 0 && mapName.Length() > 0 ? R_Stats_Eyes() : 0;	// Code Modification - Two Eyes
	if ( eyes > 0 ) {
		SetupEye( parms, 0 );	// Code Modification - Two Eyes
	}

	parms->isSubview = false;
	parms->initialViewAreaOrigin = renderView->vieworg;
	parms->floatTime = parms->renderView.time * 0.001f;
	parms->renderWorld = this;

	// use this time for any subsequent 2D rendering, so damage blobs/etc
	// can use level time
	tr.frameShaderTime = parms->floatTime;

	// see if the view needs to reverse the culling sense in mirrors
	// or environment cube sides
	idVec3	cross;
	cross = parms->renderView.viewaxis[1].Cross( parms->renderView.viewaxis[2] );
	if ( cross * parms->renderView.viewaxis[0] > 0 ) {
		parms->isMirror = false;
	} else {
		parms->isMirror = true;
	}

	if ( r_lockSurfaces.GetBool() ) {
		tr.lockSurfacesRealViewDef = *parms;

		// usually the following are called later in R_RenderView(), but we pass
		// the locked viewDef to that function so do these calculations here
		// (the results are needed for some special cases like in-world GUIs and mirrors)
		R_SetViewMatrix( &tr.lockSurfacesRealViewDef );
		R_SetupViewFrustum( &tr.lockSurfacesRealViewDef);
		R_SetupProjection( &tr.lockSurfacesRealViewDef );

		const viewDef_t* origParms = &tr.lockSurfacesRealViewDef;
		*parms = tr.lockSurfacesViewDef;
		parms->renderWorld = origParms->renderWorld;
		parms->floatTime = origParms->floatTime;
		parms->drawSurfs = origParms->drawSurfs; // should be NULL I think
		parms->numDrawSurfs = origParms->numDrawSurfs;
		parms->maxDrawSurfs = origParms->maxDrawSurfs;
		parms->viewLights = origParms->viewLights;
		parms->viewEntitys = origParms->viewEntitys;
		parms->connectedAreas = origParms->connectedAreas;

	} else {
		// save current viewDef so it can be used if we enable r_lockSurfaces in the next frame
		tr.lockSurfacesViewDef = *parms;
	}


	// save this world for use by some console commands
	tr.primaryWorld = this;
	tr.primaryRenderView = *renderView;
	tr.primaryView = parms;
	CrashReport_View( renderView->vieworg.ToFloatPtr(), renderView->viewaxis[0].ToFloatPtr() );	// Code Modification - Crash Reports

	// rendering this view may cause other views to be rendered
	// for mirrors / portals / shadows / environment maps
	// this will also cause any necessary entities and lights to be
	// updated to the demo file
	// Code Modification - Two Eyes: copied before the first one fills in its surfaces and lights
	viewDef_t *secondEye = NULL;
	if ( eyes > 1 ) {
		secondEye = (viewDef_t *)R_FrameAlloc( sizeof( *secondEye ) );
		*secondEye = *parms;
		secondEye->renderView.vieworg = renderView->vieworg;
		secondEye->isSecondEye = true;
		SetupEye( secondEye, 1 );
	}
	// End of Code Modification - Two Eyes
	R_RenderView( parms );
	// Code Modification - Two Eyes
	if ( secondEye ) {
		R_RenderView( secondEye );
	}
	// End of Code Modification - Two Eyes

	// now write delete commands for any modified-but-not-visible entities, and
	// add the renderView command to the demo
	if ( session->writeDemo ) {
		WriteRenderView( renderView );
	}


	R_Interp_RestoreWorld( this );	// Code Modification - Uncapped Frame Rate

	int endTime = Sys_Milliseconds();

	tr.pc.frontEndMsec += endTime - startTime;
	R_Stats_AddFrontEnd( Sys_MillisecondsPrecise() - preciseStart );	// Code Modification - Benchmark
	FrameTimes_Add( FRAMETIME_FRONTEND, Sys_MillisecondsPrecise() - preciseStart );	// Code Modification - Slow Frame Log

	// prepare for any 2D drawing after this
	tr.guiModel->Clear();
#endif
}

/*
===================
NumAreas
===================
*/
int idRenderWorldLocal::NumAreas( void ) const {
	return numPortalAreas;
}

/*
===================
NumPortalsInArea
===================
*/
int idRenderWorldLocal::NumPortalsInArea( int areaNum ) {
	portalArea_t	*area;
	int				count;
	portal_t		*portal;

	if ( areaNum >= numPortalAreas || areaNum < 0 ) {
		common->Error( "idRenderWorld::NumPortalsInArea: bad areanum %i", areaNum );
	}
	area = &portalAreas[areaNum];

	count = 0;
	for ( portal = area->portals ; portal ; portal = portal->next ) {
		count++;
	}
	return count;
}

/*
===================
GetPortal
===================
*/
exitPortal_t idRenderWorldLocal::GetPortal( int areaNum, int portalNum ) {
	portalArea_t	*area;
	int				count;
	portal_t		*portal;
	exitPortal_t	ret;

	if ( areaNum > numPortalAreas ) {
		common->Error( "idRenderWorld::GetPortal: areaNum > numAreas" );
	}
	area = &portalAreas[areaNum];

	count = 0;
	for ( portal = area->portals ; portal ; portal = portal->next ) {
		if ( count == portalNum ) {
			ret.areas[0] = areaNum;
			ret.areas[1] = portal->intoArea;
			ret.w = portal->w;
			ret.blockingBits = portal->doublePortal->blockingBits;
			ret.portalHandle = portal->doublePortal - doublePortals + 1;
			return ret;
		}
		count++;
	}

	common->Error( "idRenderWorld::GetPortal: portalNum > numPortals" );

	memset( &ret, 0, sizeof( ret ) );
	return ret;
}

/*
===============
PointInAreaNum

Will return -1 if the point is not in an area, otherwise
it will return 0 <= value < tr.world->numPortalAreas
===============
*/
int idRenderWorldLocal::PointInArea( const idVec3 &point ) const {
	areaNode_t	*node;
	int			nodeNum;
	float		d;

	node = areaNodes;
	if ( !node ) {
		return -1;
	}
	while( 1 ) {
		d = point * node->plane.Normal() + node->plane[3];
		if (d > 0) {
			nodeNum = node->children[0];
		} else {
			nodeNum = node->children[1];
		}
		if ( nodeNum == 0 ) {
			return -1;		// in solid
		}
		if ( nodeNum < 0 ) {
			nodeNum = -1 - nodeNum;
			if ( nodeNum >= numPortalAreas ) {
				common->Error( "idRenderWorld::PointInArea: area out of range" );
			}
			return nodeNum;
		}
		node = areaNodes + nodeNum;
	}

	return -1;
}

/*
===================
BoundsInAreas_r
===================
*/
void idRenderWorldLocal::BoundsInAreas_r( int nodeNum, const idBounds &bounds, int *areas, int *numAreas, int maxAreas ) const {
	int side, i;
	areaNode_t *node;

	do {
		if ( nodeNum < 0 ) {
			nodeNum = -1 - nodeNum;

			for ( i = 0; i < (*numAreas); i++ ) {
				if ( areas[i] == nodeNum ) {
					break;
				}
			}
			if ( i >= (*numAreas) && (*numAreas) < maxAreas ) {
				areas[(*numAreas)++] = nodeNum;
			}
			return;
		}

		node = areaNodes + nodeNum;

		side = bounds.PlaneSide( node->plane );
		if ( side == PLANESIDE_FRONT ) {
			nodeNum = node->children[0];
		}
		else if ( side == PLANESIDE_BACK ) {
			nodeNum = node->children[1];
		}
		else {
			if ( node->children[1] != 0 ) {
				BoundsInAreas_r( node->children[1], bounds, areas, numAreas, maxAreas );
				if ( (*numAreas) >= maxAreas ) {
					return;
				}
			}
			nodeNum = node->children[0];
		}
	} while( nodeNum != 0 );

	return;
}

/*
===================
BoundsInAreas

  fills the *areas array with the number of the areas the bounds are in
  returns the total number of areas the bounds are in
===================
*/
int idRenderWorldLocal::BoundsInAreas( const idBounds &bounds, int *areas, int maxAreas ) const {
	int numAreas = 0;

	assert( areas );
	// DG: apparently this happens sometimes, so warn instead of asserting
	if ( bounds[0][0] > bounds[1][0] || bounds[0][1] > bounds[1][1] || bounds[0][2] > bounds[1][2] ) {
		common->Warning( "idRenderWorld::BoundsInAreas() called with invalid bounds: { { %f %f %f }, { %f %f %f } } !",
		                 bounds[0][0], bounds[0][1], bounds[0][2], bounds[1][0], bounds[1][1], bounds[1][2] );
		return numAreas;
	}

	assert( bounds[1][0] - bounds[0][0] < 1e4f && bounds[1][1] - bounds[0][1] < 1e4f && bounds[1][2] - bounds[0][2] < 1e4f );

	if ( !areaNodes ) {
		return numAreas;
	}
	BoundsInAreas_r( 0, bounds, areas, &numAreas, maxAreas );
	return numAreas;
}

/*
================
GuiTrace

checks a ray trace against any gui surfaces in an entity, returning the
fraction location of the trace on the gui surface, or -1,-1 if no hit.
this doesn't do any occlusion testing, simply ignoring non-gui surfaces.
start / end are in global world coordinates.
================
*/
guiPoint_t	idRenderWorldLocal::GuiTrace( qhandle_t entityHandle, const idVec3 start, const idVec3 end ) const {
	localTrace_t	local;
	idVec3			localStart, localEnd, bestPoint;
	int				j;
	idRenderModel	*model;
	srfTriangles_t	*tri;
	const idMaterial *shader;
	guiPoint_t	pt;

	pt.x = pt.y = -1;
	pt.guiId = 0;

	if ( ( entityHandle < 0 ) || ( entityHandle >= entityDefs.Num() ) ) {
		common->Printf( "idRenderWorld::GuiTrace: invalid handle %i\n", entityHandle );
		return pt;
	}

	idRenderEntityLocal *def = entityDefs[entityHandle];
	if ( !def ) {
		common->Printf( "idRenderWorld::GuiTrace: handle %i is NULL\n", entityHandle );
		return pt;
	}

	model = def->parms.hModel;
	if ( def->parms.callback || !def->parms.hModel || def->parms.hModel->IsDynamicModel() != DM_STATIC ) {
		return pt;
	}

	// transform the points into local space
	R_GlobalPointToLocal( def->modelMatrix, start, localStart );
	R_GlobalPointToLocal( def->modelMatrix, end, localEnd );

	for ( j = 0 ; j < model->NumSurfaces() ; j++ ) {
		const modelSurface_t *surf = model->Surface( j );

		tri = surf->geometry;
		if ( !tri ) {
			continue;
		}

		shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
		if ( !shader ) {
			continue;
		}
		// only trace against gui surfaces
		if (!shader->HasGui()) {
			continue;
		}

		local = R_LocalTrace( localStart, localEnd, 0.0f, tri );
		if ( local.fraction < 1.0 ) {
			idVec3				origin, axis[3];
			idVec3				cursor;
			float				axisLen[2];

			R_SurfaceToTextureAxis( tri, origin, axis );
			cursor = local.point - origin;

			axisLen[0] = axis[0].Length();
			axisLen[1] = axis[1].Length();

			pt.x = ( cursor * axis[0] ) / ( axisLen[0] * axisLen[0] );
			pt.y = ( cursor * axis[1] ) / ( axisLen[1] * axisLen[1] );
			pt.guiId = shader->GetEntityGui();

			return pt;
		}
	}

	return pt;
}

// Code Modification - Fast Model Traces: 0 = not possible, trace the snapshot, 1 = traced, 2 = traced, but compare with the snapshot
extern idCVar r_fastModelTrace;

/*
====================
R_ModelTracePose
====================
*/
static int R_ModelTracePose( idRenderEntityLocal *def, const idVec3 &start, const idVec3 &end, const float radius, modelTrace_t &trace ) {
	// inside a view the snapshot is there already
	if ( r_fastModelTrace.GetInteger() == 0 || tr.viewDef || !def->parms.joints || !def->parms.hModel ) {
		return 0;
	}
	if ( def->parms.callback && R_IssueEntityDefCallback( def ) ) {
		def->poseKept = true;		// the callback won't say it again, so the next view has to know
	}
	// The game may have blended this tic's joints before (a joint's position is enough), then its callback has nothing new to
	// tell either and the snapshot still shows the tic before. The traces used to miss that. A fair comparison needs both alike.
	if ( r_fastModelTrace.GetInteger() == 2 ) {
		def->poseKept = true;
	}
	const idRenderModelMD5 *model = dynamic_cast<const idRenderModelMD5 *>( def->parms.hModel );
	if ( !model ) {
		return 0;
	}
	float modelMatrix[16];
	idVec3 localStart, localEnd;
	R_AxisToModelMatrix( def->parms.axis, def->parms.origin, modelMatrix );
	R_GlobalPointToLocal( modelMatrix, start, localStart );
	R_GlobalPointToLocal( modelMatrix, end, localEnd );
	localTrace_t hit;
	const idMaterial *shader = NULL;
	int joint = 0;
	if ( !model->TracePose( &def->parms, localStart, localEnd, radius, hit, shader, joint ) ) {
		return 0;
	}
	trace.fraction = 1.0f;
	if ( hit.fraction < 1.0f ) {
		trace.fraction = hit.fraction;
		R_LocalPointToGlobal( modelMatrix, hit.point, trace.point );
		trace.normal = hit.normal * def->parms.axis;
		trace.material = shader;
		trace.entity = &def->parms;
		trace.jointNumber = joint;
	}
	return r_fastModelTrace.GetInteger();
}
// End of Code Modification - Fast Model Traces

/*
===================
idRenderWorldLocal::ModelTrace
===================
*/
bool idRenderWorldLocal::ModelTrace( modelTrace_t &trace, qhandle_t entityHandle, const idVec3 &start, const idVec3 &end, const float radius ) const {
	int i;
	bool collisionSurface;
	const modelSurface_t *surf;
	localTrace_t localTrace;
	idRenderModel *model;
	float modelMatrix[16];
	idVec3 localStart, localEnd;
	const idMaterial *shader;

	trace.fraction = 1.0f;

	if ( entityHandle < 0 || entityHandle >= entityDefs.Num() ) {
		return false;
	}

	idRenderEntityLocal	*def = entityDefs[entityHandle];
	if ( !def ) {
		return false;
	}

	renderEntity_t *refEnt = &def->parms;

	// Code Modification - Fast Model Traces
	modelTrace_t poseTrace;
	const int fastTrace = R_ModelTracePose( def, start, end, radius, poseTrace );
	if ( fastTrace == 1 ) {
		trace = poseTrace;
		return ( trace.fraction < 1.0f );
	}
	// End of Code Modification - Fast Model Traces

	model = R_EntityDefDynamicModel( def );
	if ( !model ) {
		return false;
	}

	// transform the points into local space
	R_AxisToModelMatrix( refEnt->axis, refEnt->origin, modelMatrix );
	R_GlobalPointToLocal( modelMatrix, start, localStart );
	R_GlobalPointToLocal( modelMatrix, end, localEnd );

	// if we have explicit collision surfaces, only collide against them
	// (FIXME, should probably have a parm to control this)
	collisionSurface = false;
	for ( i = 0; i < model->NumBaseSurfaces(); i++ ) {
		surf = model->Surface( i );

		shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );

		if ( shader->GetSurfaceFlags() & SURF_COLLISION ) {
			collisionSurface = true;
			break;
		}
	}

	// only use baseSurfaces, not any overlays
	for ( i = 0; i < model->NumBaseSurfaces(); i++ ) {
		surf = model->Surface( i );

		shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );

		if ( !surf->geometry || !shader ) {
			continue;
		}

		if ( collisionSurface ) {
			// only trace vs collision surfaces
			if ( !( shader->GetSurfaceFlags() & SURF_COLLISION ) ) {
				continue;
			}
		} else {
			// skip if not drawn or translucent
			if ( !shader->IsDrawn() || ( shader->Coverage() != MC_OPAQUE && shader->Coverage() != MC_PERFORATED ) ) {
				continue;
			}
		}
		// Code Modification - Real Hair: a shot goes through the hair and hits the head
		if ( surf->shader->IsHair() ) {
			continue;
		}
		// End of Code Modification - Real Hair

		localTrace = R_LocalTrace( localStart, localEnd, radius, surf->geometry );

		if ( localTrace.fraction < trace.fraction ) {
			trace.fraction = localTrace.fraction;
			R_LocalPointToGlobal( modelMatrix, localTrace.point, trace.point );
			trace.normal = localTrace.normal * refEnt->axis;
			trace.material = shader;
			trace.entity = &def->parms;
			trace.jointNumber = refEnt->hModel->NearestJoint( i, localTrace.indexes[0], localTrace.indexes[1], localTrace.indexes[2] );
		}
	}

	// Code Modification - Fast Model Traces
	if ( fastTrace == 2 ) {
		static int count, different;
		if ( idMath::Fabs( trace.fraction - poseTrace.fraction ) > 1e-4f || ( trace.fraction < 1.0f
			&& ( trace.jointNumber != poseTrace.jointNumber || trace.material != poseTrace.material || !trace.normal.Compare( poseTrace.normal, 0.01f ) ) ) ) {
			different++;
			common->Printf( "r_fastModelTrace: pose trace %f joint %d instead of %f joint %d\n", poseTrace.fraction, poseTrace.jointNumber,
				trace.fraction, trace.jointNumber );
		}
		if ( ++count % 100 == 0 ) {
			common->Printf( "r_fastModelTrace: %d pose traces, %d different\n", count, different );
		}
	}
	// End of Code Modification - Fast Model Traces

	return ( trace.fraction < 1.0f );
}

// FIXME: _D3XP added those.
static const char* playerModelExcludeList[] = {
	"models/md5/characters/player/d3xp_spplayer.md5mesh",
	"models/md5/characters/player/head/d3xp_head.md5mesh",
	"models/md5/weapons/pistol_world/worldpistol.md5mesh",
	NULL
};

static const char* playerMaterialExcludeList[] = {
	"muzzlesmokepuff",
	NULL
};

/*
====================
R_NameInList
====================
*/
static bool R_NameInList( const char *name, const char * const *list ) {
	for ( ; *list; list++ ) {
		if ( !idStr::Cmp( name, *list ) ) {
			return true;
		}
	}
	return false;
}

/*
===================
idRenderWorldLocal::Trace
===================
*/
bool idRenderWorldLocal::Trace( modelTrace_t &trace, const idVec3 &start, const idVec3 &end, const float radius, bool skipDynamic, bool skipPlayer /*_D3XP*/ ) const {
	areaReference_t * ref;
	idRenderEntityLocal *def;
	portalArea_t * area;
	idRenderModel * model;
	srfTriangles_t * tri;
	localTrace_t localTrace;
	int areas[128], numAreas, i, j, numSurfaces;
	idBounds traceBounds, bounds;
	float modelMatrix[16];
	idVec3 localStart, localEnd;
	const idMaterial *shader;

	trace.fraction = 1.0f;
	trace.point = end;

	// bounds for the whole trace
	traceBounds.Clear();
	traceBounds.AddPoint( start );
	traceBounds.AddPoint( end );

	// get the world areas the trace is in
	numAreas = BoundsInAreas( traceBounds, areas, 128 );

	numSurfaces = 0;

	// check all areas for models
	for ( i = 0; i < numAreas; i++ ) {

		area = &portalAreas[ areas[i] ];

		// check all models in this area
		for ( ref = area->entityRefs.areaNext; ref != &area->entityRefs; ref = ref->areaNext ) {
			def = ref->entity;

			model = def->parms.hModel;
			if ( !model ) {
				continue;
			}

			if ( model->IsDynamicModel() != DM_STATIC ) {
				if ( skipDynamic ) {
					continue;
				}

				if ( skipPlayer && R_NameInList( model->Name(), playerModelExcludeList ) ) {
					continue;
				}

				model = R_EntityDefDynamicModel( def );
				if ( !model ) {
					continue;	// can happen with particle systems, which don't instantiate without a valid view
				}
			}

			bounds.FromTransformedBounds( model->Bounds( &def->parms ), def->parms.origin, def->parms.axis );

			// if the model bounds do not overlap with the trace bounds
			if ( !traceBounds.IntersectsBounds( bounds ) || !bounds.LineIntersection( start, trace.point ) ) {
				continue;
			}

			// check all model surfaces
			for ( j = 0; j < model->NumSurfaces(); j++ ) {
				const modelSurface_t *surf = model->Surface( j );

				shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );

				// if no geometry or no shader
				if ( !surf->geometry || !shader ) {
					continue;
				}

				if ( skipPlayer && R_NameInList( shader->GetName(), playerMaterialExcludeList ) ) {
					continue;
				}

				tri = surf->geometry;

				bounds.FromTransformedBounds( tri->bounds, def->parms.origin, def->parms.axis );

				// if triangle bounds do not overlap with the trace bounds
				if ( !traceBounds.IntersectsBounds( bounds ) || !bounds.LineIntersection( start, trace.point ) ) {
					continue;
				}

				numSurfaces++;

				// transform the points into local space
				R_AxisToModelMatrix( def->parms.axis, def->parms.origin, modelMatrix );
				R_GlobalPointToLocal( modelMatrix, start, localStart );
				R_GlobalPointToLocal( modelMatrix, end, localEnd );

				localTrace = R_LocalTrace( localStart, localEnd, radius, surf->geometry );

				if ( localTrace.fraction < trace.fraction ) {
					trace.fraction = localTrace.fraction;
					R_LocalPointToGlobal( modelMatrix, localTrace.point, trace.point );
					trace.normal = localTrace.normal * def->parms.axis;
					trace.material = shader;
					trace.entity = &def->parms;
					trace.jointNumber = model->NearestJoint( j, localTrace.indexes[0], localTrace.indexes[1], localTrace.indexes[2] );

					traceBounds.Clear();
					traceBounds.AddPoint( start );
					traceBounds.AddPoint( start + trace.fraction * (end - start) );
				}
			}
		}
	}
	return ( trace.fraction < 1.0f );
}

/*
==================
idRenderWorldLocal::RecurseProcBSP
==================
*/
void idRenderWorldLocal::RecurseProcBSP_r( modelTrace_t *results, int parentNodeNum, int nodeNum, float p1f, float p2f, const idVec3 &p1, const idVec3 &p2 ) const {
	float		t1, t2;
	float		frac;
	idVec3		mid;
	int			side;
	float		midf;
	areaNode_t *node;

	if ( results->fraction <= p1f) {
		return;		// already hit something nearer
	}
	// empty leaf
	if ( nodeNum < 0 ) {
		return;
	}
	// if solid leaf node
	if ( nodeNum == 0 ) {
		if ( parentNodeNum != -1 ) {

			results->fraction = p1f;
			results->point = p1;
			node = &areaNodes[parentNodeNum];
			results->normal = node->plane.Normal();
			return;
		}
	}
	node = &areaNodes[nodeNum];

	// distance from plane for trace start and end
	t1 = node->plane.Normal() * p1 + node->plane[3];
	t2 = node->plane.Normal() * p2 + node->plane[3];

	if ( t1 >= 0.0f && t2 >= 0.0f ) {
		RecurseProcBSP_r( results, nodeNum, node->children[0], p1f, p2f, p1, p2 );
		return;
	}
	if ( t1 < 0.0f && t2 < 0.0f ) {
		RecurseProcBSP_r( results, nodeNum, node->children[1], p1f, p2f, p1, p2 );
		return;
	}
	side = t1 < t2;
	frac = t1 / (t1 - t2);
	midf = p1f + frac*(p2f - p1f);
	mid[0] = p1[0] + frac*(p2[0] - p1[0]);
	mid[1] = p1[1] + frac*(p2[1] - p1[1]);
	mid[2] = p1[2] + frac*(p2[2] - p1[2]);
	RecurseProcBSP_r( results, nodeNum, node->children[side], p1f, midf, p1, mid );
	RecurseProcBSP_r( results, nodeNum, node->children[side^1], midf, p2f, mid, p2 );
}

/*
==================
idRenderWorldLocal::FastWorldTrace
==================
*/
bool idRenderWorldLocal::FastWorldTrace( modelTrace_t &results, const idVec3 &start, const idVec3 &end ) const {
	memset( &results, 0, sizeof( modelTrace_t ) );
	results.fraction = 1.0f;
	if ( areaNodes != NULL ) {
		RecurseProcBSP_r( &results, -1, 0, 0.0f, 1.0f, start, end );
		return ( results.fraction < 1.0f );
	}
	return false;
}

/*
=================================================================================

CREATE MODEL REFS

=================================================================================
*/

/*
=================
AddEntityRefToArea

This is called by R_PushVolumeIntoTree and also directly
for the world model references that are precalculated.
=================
*/
void idRenderWorldLocal::AddEntityRefToArea( idRenderEntityLocal *def, portalArea_t *area ) {
	areaReference_t	*ref;

	if ( !def ) {
		common->Error( "idRenderWorldLocal::AddEntityRefToArea: NULL def" );
	}

	ref = areaReferenceAllocator.Alloc();

	tr.pc.c_entityReferences++;

	ref->entity = def;

	// link to entityDef
	ref->ownerNext = def->entityRefs;
	def->entityRefs = ref;

	// link to end of area list
	ref->area = area;
	ref->areaNext = &area->entityRefs;
	ref->areaPrev = area->entityRefs.areaPrev;
	ref->areaNext->areaPrev = ref;
	ref->areaPrev->areaNext = ref;
}

/*
===================
AddLightRefToArea

===================
*/
void idRenderWorldLocal::AddLightRefToArea( idRenderLightLocal *light, portalArea_t *area ) {
	areaReference_t	*lref;

	// add a lightref to this area
	lref = areaReferenceAllocator.Alloc();
	lref->light = light;
	lref->area = area;
	lref->ownerNext = light->references;
	light->references = lref;
	tr.pc.c_lightReferences++;

	// doubly linked list so we can free them easily later
	area->lightRefs.areaNext->areaPrev = lref;
	lref->areaNext = area->lightRefs.areaNext;
	lref->areaPrev = &area->lightRefs;
	area->lightRefs.areaNext = lref;
}

/*
===================
GenerateAllInteractions

Force the generation of all light / surface interactions at the start of a level
If this isn't called, they will all be dynamically generated

This really isn't all that helpful anymore, because the calculation of shadows
and light interactions is deferred from idRenderWorldLocal::CreateLightDefInteractions(), but we
use it as an oportunity to size the interactionTable
===================
*/
void idRenderWorldLocal::GenerateAllInteractions() {
	if ( !glConfig.isInitialized ) {
		return;
	}

	int start = Sys_Milliseconds();

	generateAllInteractionsCalled = false;

	// watch how much memory we allocate
	tr.staticAllocCount = 0;

	// let idRenderWorldLocal::CreateLightDefInteractions() know that it shouldn't
	// try and do any view specific optimizations
	tr.viewDef = NULL;

	for ( int i = 0 ; i < this->lightDefs.Num() ; i++ ) {
		idRenderLightLocal	*ldef = this->lightDefs[i];
		if ( !ldef ) {
			continue;
		}
		this->CreateLightDefInteractions( ldef );
	}

	int end = Sys_Milliseconds();
	int	msec = end - start;

	common->Printf( "idRenderWorld::GenerateAllInteractions, msec = %i, staticAllocCount = %i.\n", msec, tr.staticAllocCount );


	// build the interaction table
	if ( r_useInteractionTable.GetBool() ) {
		int count = 0;
		for ( int i = 0 ; i < this->lightDefs.Num() ; i++ ) {
			for ( const idInteraction *inter = lightDefs[i] ? lightDefs[i]->firstInteraction : NULL; inter; inter = inter->lightNext ) {
				count++;
			}
		}
		// Code Modification - Growing Interaction Table: twice the room they need now, so that it seldom grows in play
		ResizeInteractionTable( idMath::CeilPowerOfTwo( Max( count, 4096 ) * 4 ) );

		common->Printf( "interactionTable size: %i bytes\n", interactionTableSize * (int)sizeof( *interactionTable ) );
		common->Printf( "%d interaction take %zd bytes\n", count, count * sizeof( idInteraction ) );
	}

	// entities flagged as noDynamicInteractions will no longer make any
	generateAllInteractionsCalled = true;
}

/*
===================
idRenderWorldLocal::FreeInteractions
===================
*/
void idRenderWorldLocal::FreeInteractions() {
	int			i;
	idRenderEntityLocal	*def;

	for ( i = 0 ; i < entityDefs.Num(); i++ ) {
		def = entityDefs[i];
		if ( !def ) {
			continue;
		}
		// free all the interactions
		while ( def->firstInteraction != NULL ) {
			def->firstInteraction->UnlinkAndFree();
		}
	}
}

/*
==================
PushVolumeIntoTree

Used for both light volumes and model volumes.

This does not clip the points by the planes, so some slop
occurs.

tr.viewCount should be bumped before calling, allowing it
to prevent double checking areas.

We might alternatively choose to do this with an area flow.
==================
*/
void idRenderWorldLocal::PushVolumeIntoTree_r( idRenderEntityLocal *def, idRenderLightLocal *light, const idSphere *sphere, int numPoints, const idVec3 (*points),
								 int nodeNum ) {
	int			i;
	areaNode_t	*node;
	bool	front, back;

	if ( nodeNum < 0 ) {
		portalArea_t	*area;
		int		areaNum = -1 - nodeNum;

		area = &portalAreas[ areaNum ];
		if ( area->viewCount == tr.viewCount ) {
			return;	// already added a reference here
		}
		area->viewCount = tr.viewCount;

		if ( def ) {
			AddEntityRefToArea( def, area );
		}
		if ( light ) {
			AddLightRefToArea( light, area );
		}

		return;
	}

	node = areaNodes + nodeNum;

	// if we know that all possible children nodes only touch an area
	// we have already marked, we can early out
	if ( r_useNodeCommonChildren.GetBool() &&
		node->commonChildrenArea != CHILDREN_HAVE_MULTIPLE_AREAS ) {
		// note that we do NOT try to set a reference in this area
		// yet, because the test volume may yet wind up being in the
		// solid part, which would cause bounds slightly poked into
		// a wall to show up in the next room
		if ( portalAreas[ node->commonChildrenArea ].viewCount == tr.viewCount ) {
			return;
		}
	}

	// if the bounding sphere is completely on one side, don't
	// bother checking the individual points
	float sd = node->plane.Distance( sphere->GetOrigin() );
	if ( sd >= sphere->GetRadius() ) {
		nodeNum = node->children[0];
		if ( nodeNum ) {	// 0 = solid
			PushVolumeIntoTree_r( def, light, sphere, numPoints, points, nodeNum );
		}
		return;
	}
	if ( sd <= -sphere->GetRadius() ) {
		nodeNum = node->children[1];
		if ( nodeNum ) {	// 0 = solid
			PushVolumeIntoTree_r( def, light, sphere, numPoints, points, nodeNum );
		}
		return;
	}

	// exact check all the points against the node plane
	front = back = false;
	for ( i = 0 ; i < numPoints ; i++ ) {
		float d;

		d = points[i] * node->plane.Normal() + node->plane[3];
		if ( d >= 0.0f ) {
			front = true;
		} else if ( d <= 0.0f ) {
			back = true;
		}
		if ( back && front ) {
			break;
		}
	}
	if ( front ) {
		nodeNum = node->children[0];
		if ( nodeNum ) {	// 0 = solid
			PushVolumeIntoTree_r( def, light, sphere, numPoints, points, nodeNum );
		}
	}
	if ( back ) {
		nodeNum = node->children[1];
		if ( nodeNum ) {	// 0 = solid
			PushVolumeIntoTree_r( def, light, sphere, numPoints, points, nodeNum );
		}
	}
}

/*
==============
PushVolumeIntoTree
==============
*/
void idRenderWorldLocal::PushVolumeIntoTree( idRenderEntityLocal *def, idRenderLightLocal *light, int numPoints, const idVec3 (*points) ) {
	int i;
	float radSquared, lr;
	idVec3 mid, dir;

	if ( areaNodes == NULL ) {
		return;
	}

	// calculate a bounding sphere for the points
	mid.Zero();
	for ( i = 0; i < numPoints; i++ ) {
		mid += points[i];
	}
	mid *= ( 1.0f / numPoints );

	radSquared = 0;

	for ( i = 0; i < numPoints; i++ ) {
		dir = points[i] - mid;
		lr = dir * dir;
		if ( lr > radSquared ) {
			radSquared = lr;
		}
	}

	idSphere sphere( mid, sqrt( radSquared ) );

	PushVolumeIntoTree_r( def, light, &sphere, numPoints, points, 0 );
}

//===================================================================

/*
====================
idRenderWorldLocal::DebugClearLines
====================
*/
void idRenderWorldLocal::DebugClearLines( int time ) {
	RB_ClearDebugLines( time );
	RB_ClearDebugText( time );
}

/*
====================
idRenderWorldLocal::DebugLine
====================
*/
void idRenderWorldLocal::DebugLine( const idVec4 &color, const idVec3 &start, const idVec3 &end, const int lifetime, const bool depthTest ) {
	RB_AddDebugLine( color, start, end, lifetime, depthTest );
}

/*
================
idRenderWorldLocal::DebugArrow
================
*/
void idRenderWorldLocal::DebugArrow( const idVec4 &color, const idVec3 &start, const idVec3 &end, int size, const int lifetime ) {
	idVec3 forward, right, up, v1, v2;
	float a, s;
	int i;
	static float arrowCos[40];
	static float arrowSin[40];
	static int arrowStep;

	DebugLine( color, start, end, lifetime );

	if ( r_debugArrowStep.GetInteger() <= 10 ) {
		return;
	}
	// calculate sine and cosine when step size changes
	if ( arrowStep != r_debugArrowStep.GetInteger() ) {
		arrowStep = r_debugArrowStep.GetInteger();
		for (i = 0, a = 0; a < 360.0f; a += arrowStep, i++) {
			arrowCos[i] = idMath::Cos16( DEG2RAD( a ) );
			arrowSin[i] = idMath::Sin16( DEG2RAD( a ) );
		}
		arrowCos[i] = arrowCos[0];
		arrowSin[i] = arrowSin[0];
	}
	// draw a nice arrow
	forward = end - start;
	forward.Normalize();
	forward.NormalVectors( right, up);
	for (i = 0, a = 0; a < 360.0f; a += arrowStep, i++) {
		s = 0.5f * size * arrowCos[i];
		v1 = end - size * forward;
		v1 = v1 + s * right;
		s = 0.5f * size * arrowSin[i];
		v1 = v1 + s * up;

		s = 0.5f * size * arrowCos[i+1];
		v2 = end - size * forward;
		v2 = v2 + s * right;
		s = 0.5f * size * arrowSin[i+1];
		v2 = v2 + s * up;

		DebugLine( color, v1, end, lifetime );
		DebugLine( color, v1, v2, lifetime );
	}
}

/*
====================
idRenderWorldLocal::DebugWinding
====================
*/
void idRenderWorldLocal::DebugWinding( const idVec4 &color, const idWinding &w, const idVec3 &origin, const idMat3 &axis, const int lifetime, const bool depthTest ) {
	int i;
	idVec3 point, lastPoint;

	if ( w.GetNumPoints() < 2 ) {
		return;
	}

	lastPoint = origin + w[w.GetNumPoints()-1].ToVec3() * axis;
	for ( i = 0; i < w.GetNumPoints(); i++ ) {
		point = origin + w[i].ToVec3() * axis;
		DebugLine( color, lastPoint, point, lifetime, depthTest );
		lastPoint = point;
	}
}

/*
====================
idRenderWorldLocal::DebugCircle
====================
*/
void idRenderWorldLocal::DebugCircle( const idVec4 &color, const idVec3 &origin, const idVec3 &dir, const float radius, const int numSteps, const int lifetime, const bool depthTest ) {
	int i;
	float a;
	idVec3 left, up, point, lastPoint;

	dir.OrthogonalBasis( left, up );
	left *= radius;
	up *= radius;
	lastPoint = origin + up;
	for ( i = 1; i <= numSteps; i++ ) {
		a = idMath::TWO_PI * i / numSteps;
		point = origin + idMath::Sin16( a ) * left + idMath::Cos16( a ) * up;
		DebugLine( color, lastPoint, point, lifetime, depthTest );
		lastPoint = point;
	}
}

/*
============
idRenderWorldLocal::DebugSphere
============
*/
void idRenderWorldLocal::DebugSphere( const idVec4 &color, const idSphere &sphere, const int lifetime, const bool depthTest /*_D3XP*/ ) {
	int i, j, n, num;
	float s, c;
	idVec3 p, lastp, *lastArray;

	num = 360 / 15;
	lastArray = (idVec3 *) _alloca16( num * sizeof( idVec3 ) );
	lastArray[0] = sphere.GetOrigin() + idVec3( 0, 0, sphere.GetRadius() );
	for ( n = 1; n < num; n++ ) {
		lastArray[n] = lastArray[0];
	}

	for ( i = 15; i <= 360; i += 15 ) {
		s = idMath::Sin16( DEG2RAD(i) );
		c = idMath::Cos16( DEG2RAD(i) );
		lastp[0] = sphere.GetOrigin()[0];
		lastp[1] = sphere.GetOrigin()[1] + sphere.GetRadius() * s;
		lastp[2] = sphere.GetOrigin()[2] + sphere.GetRadius() * c;
		for ( n = 0, j = 15; j <= 360; j += 15, n++ ) {
			p[0] = sphere.GetOrigin()[0] + idMath::Sin16( DEG2RAD(j) ) * sphere.GetRadius() * s;
			p[1] = sphere.GetOrigin()[1] + idMath::Cos16( DEG2RAD(j) ) * sphere.GetRadius() * s;
			p[2] = lastp[2];

			DebugLine( color, lastp, p, lifetime,depthTest );
			DebugLine( color, lastp, lastArray[n], lifetime, depthTest );

			lastArray[n] = lastp;
			lastp = p;
		}
	}
}

/*
====================
idRenderWorldLocal::DebugBounds
====================
*/
void idRenderWorldLocal::DebugBounds( const idVec4 &color, const idBounds &bounds, const idVec3 &org, const int lifetime ) {
	int i;
	idVec3 v[8];

	if ( bounds.IsCleared() ) {
		return;
	}

	for ( i = 0; i < 8; i++ ) {
		v[i][0] = org[0] + bounds[(i^(i>>1))&1][0];
		v[i][1] = org[1] + bounds[(i>>1)&1][1];
		v[i][2] = org[2] + bounds[(i>>2)&1][2];
	}
	for ( i = 0; i < 4; i++ ) {
		DebugLine( color, v[i], v[(i+1)&3], lifetime );
		DebugLine( color, v[4+i], v[4+((i+1)&3)], lifetime );
		DebugLine( color, v[i], v[4+i], lifetime );
	}
}

/*
====================
idRenderWorldLocal::DebugBox
====================
*/
void idRenderWorldLocal::DebugBox( const idVec4 &color, const idBox &box, const int lifetime ) {
	int i;
	idVec3 v[8];

	box.ToPoints( v );
	for ( i = 0; i < 4; i++ ) {
		DebugLine( color, v[i], v[(i+1)&3], lifetime );
		DebugLine( color, v[4+i], v[4+((i+1)&3)], lifetime );
		DebugLine( color, v[i], v[4+i], lifetime );
	}
}

/*
================
idRenderWorldLocal::DebugFrustum
================
*/
void idRenderWorldLocal::DebugFrustum( const idVec4 &color, const idFrustum &frustum, const bool showFromOrigin, const int lifetime ) {
	int i;
	idVec3 v[8];

	frustum.ToPoints( v );

	if ( frustum.GetNearDistance() > 0.0f ) {
		for ( i = 0; i < 4; i++ ) {
			DebugLine( color, v[i], v[(i+1)&3], lifetime );
		}
		if ( showFromOrigin ) {
			for ( i = 0; i < 4; i++ ) {
				DebugLine( color, frustum.GetOrigin(), v[i], lifetime );
			}
		}
	}
	for ( i = 0; i < 4; i++ ) {
		DebugLine( color, v[4+i], v[4+((i+1)&3)], lifetime );
		DebugLine( color, v[i], v[4+i], lifetime );
	}
}

/*
============
idRenderWorldLocal::DebugCone

  dir is the cone axis
  radius1 is the radius at the apex
  radius2 is the radius at apex+dir
============
*/
void idRenderWorldLocal::DebugCone( const idVec4 &color, const idVec3 &apex, const idVec3 &dir, float radius1, float radius2, const int lifetime ) {
	int i;
	idMat3 axis;
	idVec3 top, p1, p2, lastp1, lastp2, d;

	axis[2] = dir;
	axis[2].Normalize();
	axis[2].NormalVectors( axis[0], axis[1] );
	axis[1] = -axis[1];

	top = apex + dir;
	lastp2 = top + radius2 * axis[1];

	if ( radius1 == 0.0f ) {
		for ( i = 20; i <= 360; i += 20 ) {
			d = idMath::Sin16( DEG2RAD(i) ) * axis[0] + idMath::Cos16( DEG2RAD(i) ) * axis[1];
			p2 = top + d * radius2;
			DebugLine( color, lastp2, p2, lifetime );
			DebugLine( color, p2, apex, lifetime );
			lastp2 = p2;
		}
	} else {
		lastp1 = apex + radius1 * axis[1];
		for ( i = 20; i <= 360; i += 20 ) {
			d = idMath::Sin16( DEG2RAD(i) ) * axis[0] + idMath::Cos16( DEG2RAD(i) ) * axis[1];
			p1 = apex + d * radius1;
			p2 = top + d * radius2;
			DebugLine( color, lastp1, p1, lifetime );
			DebugLine( color, lastp2, p2, lifetime );
			DebugLine( color, p1, p2, lifetime );
			lastp1 = p1;
			lastp2 = p2;
		}
	}
}

/*
================
idRenderWorldLocal::DebugAxis
================
*/
void idRenderWorldLocal::DebugAxis( const idVec3 &origin, const idMat3 &axis ) {
	idVec3 start = origin;
	idVec3 end = start + axis[0] * 20.0f;
	DebugArrow( colorWhite, start, end, 2 );
	end = start + axis[0] * -20.0f;
	DebugArrow( colorWhite, start, end, 2 );
	end = start + axis[1] * +20.0f;
	DebugArrow( colorGreen, start, end, 2 );
	end = start + axis[1] * -20.0f;
	DebugArrow( colorGreen, start, end, 2 );
	end = start + axis[2] * +20.0f;
	DebugArrow( colorBlue, start, end, 2 );
	end = start + axis[2] * -20.0f;
	DebugArrow( colorBlue, start, end, 2 );
}

/*
====================
idRenderWorldLocal::DebugClearPolygons
====================
*/
void idRenderWorldLocal::DebugClearPolygons( int time ) {
	RB_ClearDebugPolygons( time );
}

/*
====================
idRenderWorldLocal::DebugPolygon
====================
*/
void idRenderWorldLocal::DebugPolygon( const idVec4 &color, const idWinding &winding, const int lifeTime, const bool depthTest ) {
	RB_AddDebugPolygon( color, winding, lifeTime, depthTest );
}

/*
================
idRenderWorldLocal::DebugScreenRect
================
*/
void idRenderWorldLocal::DebugScreenRect( const idVec4 &color, const idScreenRect &rect, const viewDef_t *viewDef, const int lifetime ) {
	int i;
	float centerx, centery, dScale, hScale, vScale;
	idBounds bounds;
	idVec3 p[4];

	centerx = ( viewDef->viewport.x2 - viewDef->viewport.x1 ) * 0.5f;
	centery = ( viewDef->viewport.y2 - viewDef->viewport.y1 ) * 0.5f;

	dScale = r_znear.GetFloat() + 1.0f;
	hScale = dScale * idMath::Tan16( DEG2RAD( viewDef->renderView.fov_x * 0.5f ) );
	vScale = dScale * idMath::Tan16( DEG2RAD( viewDef->renderView.fov_y * 0.5f ) );

	bounds[0][0] = bounds[1][0] = dScale;
	bounds[0][1] = -( rect.x1 - centerx ) / centerx * hScale;
	bounds[1][1] = -( rect.x2 - centerx ) / centerx * hScale;
	bounds[0][2] = ( rect.y1 - centery ) / centery * vScale;
	bounds[1][2] = ( rect.y2 - centery ) / centery * vScale;

	for ( i = 0; i < 4; i++ ) {
		p[i].x = bounds[0][0];
		p[i].y = bounds[(i^(i>>1))&1].y;
		p[i].z = bounds[(i>>1)&1].z;
		p[i] = viewDef->renderView.vieworg + p[i] * viewDef->renderView.viewaxis;
	}
	for ( i = 0; i < 4; i++ ) {
		DebugLine( color, p[i], p[(i+1)&3], false );
	}
}

/*
================
idRenderWorldLocal::DrawText

  oriented on the viewaxis
  align can be 0-left, 1-center (default), 2-right
================
*/
void idRenderWorldLocal::DrawText( const char *text, const idVec3 &origin, float scale, const idVec4 &color, const idMat3 &viewAxis, const int align, const int lifetime, const bool depthTest ) {
	RB_AddDebugText( text, origin, scale, color, viewAxis, align, lifetime, depthTest );
}

/*
===============
idRenderWorldLocal::RegenerateWorld
===============
*/
void idRenderWorldLocal::RegenerateWorld() {
	R_RegenerateWorld_f( idCmdArgs() );
}

/*
===============
R_GlobalShaderOverride
===============
*/
bool R_GlobalShaderOverride( const idMaterial **shader ) {

	if ( !(*shader)->IsDrawn() ) {
		return false;
	}

	if ( tr.primaryRenderView.globalMaterial ) {
		*shader = tr.primaryRenderView.globalMaterial;
		return true;
	}

	if ( r_materialOverride.GetString()[0] != '\0' ) {
		*shader = declManager->FindMaterial( r_materialOverride.GetString() );
		return true;
	}

	return false;
}

/*
===============
R_RemapShaderBySkin
===============
*/
const idMaterial *R_RemapShaderBySkin( const idMaterial *shader, const idDeclSkin *skin, const idMaterial *customShader ) {

	if ( !shader ) {
		return NULL;
	}

	// never remap surfaces that were originally nodraw, like collision hulls
	if ( !shader->IsDrawn() ) {
		return shader;
	}

	if ( customShader ) {
		// this is sort of a hack, but cause deformed surfaces to map to empty surfaces,
		// so the item highlight overlay doesn't highlight the autosprite surface
		if ( shader->Deform() ) {
			return NULL;
		}
		return const_cast<idMaterial *>(customShader);
	}

	if ( !skin || !shader ) {
		return const_cast<idMaterial *>(shader);
	}

	return skin->RemapShaderBySkin( shader );
}
