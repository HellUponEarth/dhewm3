// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

//
// A mesh is copied to the graphics card the first time a view has it. The meshes of a whole room came together in the frame
// in which its door opened, and the game stood still for it. Now
//
//		- the meshes of the rooms around the player are copied while they are still out of sight, a few per frame,
//		  the nearest room first, closed doors or not (AddMeshesAhead),
//		- what only the bounce light and the mirror images see of a room waits its turn (R_MeshMayWait).
//
// What is on screen, or throws a shadow into it, is always copied at once: nothing is ever missing from the picture.
//
// The back end's part is VK_Scene_MeshesAhead in Vulkan/vk_scene.cpp.
//

#include "sys/platform.h"
#include "framework/Game.h"
#include "renderer/VertexCache.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/tr_local.h"

idCVar r_vkMeshCopyKB( "r_vkMeshCopyKB", "2048", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"KB of new meshes per frame that may be copied for what isn't on screen, 0 = no limit, and nothing ahead of time", 0, 1024 * 1024 );
idCVar r_vkMeshAheadRooms( "r_vkMeshAheadRooms", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"how many doorways away the meshes of a room are copied before the player gets there, 0 = off", 0, 16 );

static const int	AHEAD_LOOK_AGAIN = 60;		// frames until the rooms are looked through again, for things the game has made since

/*
====================
R_MeshMayWait

	For surfaces that aren't on screen: true if the mesh is new and this frame has copied enough
====================
*/
bool R_MeshMayWait( const srfTriangles_t *tri ) {
	const int limit = r_vkMeshCopyKB.GetInteger() * 1024;
	return limit > 0 && tr.viewDef->renderWorld->meshesAhead.started && ( tri->ambientCache == NULL || !tri->ambientCache->used )
		&& vertexCache.NewBytes() >= limit;
}

/*
====================
R_AddMeshAhead

	False when the frame has copied enough
====================
*/
static bool R_AddMeshAhead( idRenderEntityLocal *def ) {
	const renderEntity_t &parms = def->parms;
	if ( !parms.hModel || parms.hModel->IsDynamicModel() != DM_STATIC || parms.weaponDepthHack || parms.modelDepthHack != 0.0f ) {
		return true;
	}
	viewEntity_t *space = NULL;
	for ( int i = 0; i < parms.hModel->NumSurfaces(); i++ ) {
		const modelSurface_t *modelSurf = parms.hModel->Surface( i );
		srfTriangles_t *tri = modelSurf->geometry;
		if ( !tri || tri->numIndexes <= 0 || tri->numVerts <= 0 || !modelSurf->shader || ( tri->ambientCache && tri->ambientCache->used ) ) {
			continue;
		}
		const idMaterial *shader = R_RemapShaderBySkin( modelSurf->shader, parms.customSkin, parms.customShader );
		// a deformed surface is made anew for every view
		if ( !shader || !shader->IsDrawn() || shader->Deform() != DFRM_NONE ) {
			continue;
		}
		if ( R_MeshMayWait( tri ) ) {
			return false;
		}
		if ( !tri->ambientCache && !R_CreateAmbientCache( tri, shader->ReceivesLighting() ) ) {
			continue;
		}
		if ( !space ) {
			// not in the view's list: it isn't drawn
			viewEntity_t *const viewEntitys = tr.viewDef->viewEntitys;
			space = R_SetEntityDefViewEntity( def );
			tr.viewDef->viewEntitys = viewEntitys;
		}
		vertexCache.Touch( tri->ambientCache );
		R_LinkLightSurf( &tr.viewDef->aheadSurfs, tri, space, shader, space->scissorRect );
	}
	return true;
}

/*
====================
idRenderWorldLocal::ClearMeshesAhead
====================
*/
void idRenderWorldLocal::ClearMeshesAhead( void ) {
	meshesAhead.started = false;
	meshesAhead.fromArea = -1;
	meshesAhead.areas.Clear();
	meshesAhead.next = 0;
	meshesAhead.doneFrame = 0;
}

/*
====================
idRenderWorldLocal::AddMeshesAhead

	After everything the view itself needs, which has used up its share of the frame by then
====================
*/
void idRenderWorldLocal::AddMeshesAhead( void ) {
	viewDef_t *view = tr.viewDef;
	view->aheadSurfs = NULL;	// a subview starts as a copy of its parent
	// only the player walks into the next room: cameras have no id, and would start the search anew in every frame
	if ( view->isSubview || view->areaNum < 0 || !view->viewEntitys || view->renderView.viewID == 0 ) {
		return;
	}
	// from the player's second view on: the first one, and the pictures taken while loading, belong to the loading screen
	meshesAhead.started = true;
	const int rooms = r_vkMeshAheadRooms.GetInteger();
	if ( rooms <= 0 || r_vkMeshCopyKB.GetInteger() <= 0 ) {
		return;
	}

	idList<int> &areas = meshesAhead.areas;
	if ( meshesAhead.fromArea != view->areaNum ) {
		meshesAhead.fromArea = view->areaNum;
		meshesAhead.next = 0;
		areas.SetNum( 0, false );
		areas.Append( view->areaNum );
		bool *listed = (bool *)_alloca( numPortalAreas * sizeof( bool ) );
		memset( listed, 0, numPortalAreas * sizeof( bool ) );
		listed[view->areaNum] = true;
		for ( int room = 0, first = 0; room < rooms; room++ ) {
			const int end = areas.Num();
			for ( ; first < end; first++ ) {
				for ( const portal_t *p = portalAreas[areas[first]].portals; p; p = p->next ) {
					if ( !listed[p->intoArea] ) {
						listed[p->intoArea] = true;
						areas.Append( p->intoArea );
					}
				}
			}
		}
	} else if ( meshesAhead.next >= areas.Num() ) {
		if ( tr.frameCount - meshesAhead.doneFrame < AHEAD_LOOK_AGAIN ) {
			return;
		}
		meshesAhead.next = 0;
	}

	for ( ; meshesAhead.next < areas.Num(); meshesAhead.next++ ) {
		const portalArea_t &area = portalAreas[areas[meshesAhead.next]];
		for ( const areaReference_t *ref = area.entityRefs.areaNext; ref != &area.entityRefs; ref = ref->areaNext ) {
			if ( !R_AddMeshAhead( ref->entity ) ) {
				return;		// goes on here in the next frame
			}
		}
	}
	meshesAhead.doneFrame = tr.frameCount;
}
