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

// Code Modification - Studio Editor
// Studio's render world: turns the document's entities, brushes, patches and lights into
// render entities and lights of a private idRenderWorld, so the editor shows the map with
// the engine's full renderer (every new renderer feature included) without running the game.

#include "framework/studio/StudioLocal.h"

#include "framework/Common.h"
#include "framework/DeclManager.h"
#include "framework/Game.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/ModelManager.h"

studioScene::studioScene( void ) {
	world = NULL;
}

void studioScene::Init( void ) {
	if ( world ) {
		return;
	}
	world = renderSystem->AllocRenderWorld();
	// no .proc: a single area that every entity and light is linked into
	world->InitFromMap( NULL );
}

void studioScene::FreeEntity( studioEntity *ent ) {
	if ( world ) {
		if ( ent->renderEntity >= 0 ) {
			world->FreeEntityDef( ent->renderEntity );
		}
		if ( ent->lightDef >= 0 ) {
			world->FreeLightDef( ent->lightDef );
		}
	}
	ent->renderEntity = -1;
	ent->lightDef = -1;
	if ( ent->ownModel ) {
		renderModelManager->FreeModel( ent->ownModel );
		ent->ownModel = NULL;
	}
	ent->geometryDirty = true;
	ent->renderDirty = true;
}

void studioScene::FreeAll( studioDoc &doc ) {
	for ( int i = 0; i < doc.entities.Num(); i++ ) {
		FreeEntity( doc.entities[i] );
	}
}

void studioScene::Shutdown( void ) {
	if ( world ) {
		renderSystem->FreeRenderWorld( world );
		world = NULL;
	}
}

/*
================
studioScene::UpdateEntityDisplay

Editor-only display info: the entityDef's editor_color / editor_mins / editor_maxs,
the same keys Radiant uses, so every game and mod's defs show up sensibly.
================
*/
void studioScene::UpdateEntityDisplay( studioEntity *ent ) {
	const idDict *def = gameEdit ? gameEdit->FindEntityDefDict( ent->ClassName(), false ) : NULL;

	idVec3 color( 0.4f, 0.8f, 1.0f );
	if ( def ) {
		def->GetVector( "editor_color", "0.4 0.8 1", color );
	}
	ent->editorColor = idVec4( color.x, color.y, color.z, 1.0f );

	ent->isLight = !idStr::Icmp( ent->ClassName(), "light" ) || ( def && !idStr::Icmp( def->GetString( "spawnclass" ), "idLight" ) );

	idVec3 mins( -8, -8, -8 ), maxs( 8, 8, 8 );
	if ( def && def->GetString( "editor_mins", NULL ) && def->GetString( "editor_maxs", NULL ) ) {
		mins = def->GetVector( "editor_mins" );
		maxs = def->GetVector( "editor_maxs" );
		if ( mins.x > maxs.x || mins.y > maxs.y || mins.z > maxs.z ) {
			// some defs use "?" for brush entities: fall back to a small box
			mins.Set( -8, -8, -8 );
			maxs.Set( 8, 8, 8 );
		}
	}
	ent->localBounds = idBounds( mins, maxs );

	if ( ent->data.brushes.Num() || ent->data.patches.Num() ) {
		idBounds b;
		b.Clear();
		for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
			if ( ent->data.brushes[i].IsValid() ) {
				b.AddBounds( ent->data.brushes[i].bounds );
			}
		}
		for ( int i = 0; i < ent->data.patches.Num(); i++ ) {
			for ( int j = 0; j < ent->data.patches[i].verts.Num(); j++ ) {
				b.AddPoint( ent->data.patches[i].verts[j].xyz );
			}
		}
		if ( !b.IsCleared() ) {
			ent->localBounds = b;
		}
	}
}

/*
================
studioScene::BuildBrushModel

One render model per entity with one surface per material, built from the brush
windings and patch tessellation exactly like dmap does (texture vectors from the
brush primitive matrix, patch subdivision with the default curve error).
================
*/
// file scope, not local: builds without ImGui compile as C++98, which can't use local types as template arguments
struct studioMatSurf_t {
	const idMaterial *	material;
	idList<idDrawVert>	verts;
	idList<glIndex_t>	indexes;
};

idRenderModel *studioScene::BuildBrushModel( studioEntity *ent ) {
	typedef studioMatSurf_t matSurf_t;
	idList<matSurf_t> surfs;
	surfs.SetGranularity( 256 );	// Code Modification - Studio Map Loading: growing copies every surface's lists

	const idVec3 origin = ent->IsWorld() ? vec3_origin : ent->Origin();

	// find or add the surface for a material
	// Code Modification - Studio Map Loading: a level's world surfaces reach many thousands of vertexes, and
	// idList's default growth of 16 copied them over and over while they were filled
	#define STUDIO_SURF_FOR( mat, out ) { out = NULL; \
		for ( int s_ = 0; s_ < surfs.Num(); s_++ ) { if ( surfs[s_].material == mat ) { out = &surfs[s_]; break; } } \
		if ( !out ) { out = &surfs.Alloc(); out->material = mat; \
			out->verts.SetGranularity( 1024 ); out->indexes.SetGranularity( 1536 ); } }
	// End of Code Modification - Studio Map Loading

	for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
		studioBrush &brush = ent->data.brushes[b];
		if ( !brush.windings.Num() ) {
			brush.BuildWindings();
		}
		for ( int s = 0; s < brush.sides.Num(); s++ ) {
			const idWinding &w = brush.windings[s];
			if ( w.GetNumPoints() < 3 ) {
				continue;
			}
			const studioBrushSide_t &side = brush.sides[s];
			const idMaterial *mat = declManager->FindMaterial( side.material );
			matSurf_t *surf;
			STUDIO_SURF_FOR( mat, surf );

			idMapBrushSide tmp;
			idVec4 tv[2];
			tmp.SetPlane( side.plane );
			tmp.SetTextureMatrix( side.texMat );
			tmp.GetTextureVectors( tv );

			int firstVert = surf->verts.Num();
			for ( int k = 0; k < w.GetNumPoints(); k++ ) {
				idDrawVert &dv = surf->verts.Alloc();
				dv.Clear();
				dv.xyz = w[k].ToVec3();
				// texture vectors are world space: st = ( local + entity origin ) . v + offset
				const idVec3 worldPos = dv.xyz + origin;
				dv.st[0] = worldPos * tv[0].ToVec3() + tv[0][3];
				dv.st[1] = worldPos * tv[1].ToVec3() + tv[1][3];
				dv.normal = side.plane.Normal();
				dv.color[0] = dv.color[1] = dv.color[2] = dv.color[3] = 255;
			}
			// same fan order as dmap's WindingToTriList
			for ( int k = 2; k < w.GetNumPoints(); k++ ) {
				surf->indexes.Append( firstVert );
				surf->indexes.Append( firstVert + k - 1 );
				surf->indexes.Append( firstVert + k );
			}
		}
	}

	for ( int p = 0; p < ent->data.patches.Num(); p++ ) {
		const studioPatch_t &patch = ent->data.patches[p];
		if ( patch.width < 3 || patch.height < 3 || patch.verts.Num() != patch.width * patch.height ) {
			continue;
		}
		idSurface_Patch cp( patch.width, patch.height );
		cp.SetSize( patch.width, patch.height );
		for ( int k = 0; k < patch.verts.Num(); k++ ) {
			cp[k] = patch.verts[k];
		}
		if ( patch.explicitSubdivisions ) {
			cp.SubdivideExplicit( patch.horzSubdivisions, patch.vertSubdivisions, true );
		} else {
			cp.Subdivide( DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_LENGTH, true );
		}
		const idMaterial *mat = declManager->FindMaterial( patch.material );
		matSurf_t *surf;
		STUDIO_SURF_FOR( mat, surf );
		int firstVert = surf->verts.Num();
		for ( int k = 0; k < cp.GetNumVertices(); k++ ) {
			idDrawVert &dv = surf->verts.Alloc();
			dv = cp[k];
			dv.color[0] = dv.color[1] = dv.color[2] = dv.color[3] = 255;
		}
		const int *idx = cp.GetIndexes();
		for ( int k = 0; k < cp.GetNumIndexes(); k++ ) {
			surf->indexes.Append( firstVert + idx[k] );
		}
	}
	#undef STUDIO_SURF_FOR

	if ( !surfs.Num() ) {
		return NULL;
	}

	idRenderModel *model = renderModelManager->AllocModel();
	model->InitEmpty( va( "_studio_brushes_%d", ent->data.uid ) );
	for ( int i = 0; i < surfs.Num(); i++ ) {
		matSurf_t &ms = surfs[i];
		if ( !ms.indexes.Num() ) {
			continue;
		}
		srfTriangles_t *tri = model->AllocSurfaceTriangles( ms.verts.Num(), ms.indexes.Num() );
		tri->numVerts = ms.verts.Num();
		tri->numIndexes = ms.indexes.Num();
		memcpy( tri->verts, ms.verts.Ptr(), ms.verts.Num() * sizeof( idDrawVert ) );
		memcpy( tri->indexes, ms.indexes.Ptr(), ms.indexes.Num() * sizeof( glIndex_t ) );
		// faces carry their own normals: generating them would smooth across brush edges
		tri->generateNormals = false;

		modelSurface_t surf;
		surf.id = i;
		surf.shader = ms.material;
		surf.geometry = tri;
		model->AddSurface( surf );
	}
	model->FinishSurfaces();
	return model;
}

/*
================
studioScene::BuildEntity
================
*/
void studioScene::BuildEntity( studioEntity *ent, bool visible, bool allowModel ) {
	// the old handles always go; the model only when the geometry changed
	if ( ent->renderEntity >= 0 ) {
		world->FreeEntityDef( ent->renderEntity );
		ent->renderEntity = -1;
	}
	if ( ent->lightDef >= 0 ) {
		world->FreeLightDef( ent->lightDef );
		ent->lightDef = -1;
	}
	const bool hasPrimitives = ent->data.brushes.Num() || ent->data.patches.Num();
	if ( ent->ownModel && ( ent->geometryDirty || !hasPrimitives ) ) {
		renderModelManager->FreeModel( ent->ownModel );
		ent->ownModel = NULL;
	}

	UpdateEntityDisplay( ent );
	ent->hasModel = false;
	// Code Modification - Studio Light Budget: a rebuilt light starts in the render world; the budget
	// takes it out again if it isn't among the nearest
	ent->lightWanted = false;
	ent->lightCulled = false;
	ent->lightShadowsCut = false;
	// End of Code Modification - Studio Light Budget
	ent->shown = visible;
	ent->renderDirty = false;

	if ( !visible ) {
		ent->geometryDirty = !hasPrimitives ? false : ent->geometryDirty;
		return;
	}

	// spawn args as the game would see them: the map's keys over the entityDef's defaults
	idDict args = ent->data.args;
	const idDict *def = gameEdit ? gameEdit->FindEntityDefDict( ent->ClassName(), false ) : NULL;
	if ( def ) {
		args.SetDefaults( def );
	}
	if ( ent->IsWorld() ) {
		args.Delete( "origin" );
	}

	// lights
	if ( ent->isLight && gameEdit ) {
		memset( &ent->rlight, 0, sizeof( ent->rlight ) );
		gameEdit->ParseSpawnArgsToRenderLight( &args, &ent->rlight );
		ent->lightDef = world->AddLightDef( &ent->rlight );
		// Code Modification - Studio Light Budget
		ent->lightWanted = true;
		ent->lightSpawnNoShadows = ent->rlight.noShadows;
		// End of Code Modification - Studio Light Budget
	}

	memset( &ent->rent, 0, sizeof( ent->rent ) );

	// brush entities: worldspawn, or anything with brushes/patches whose "model" is not a real model
	// (func_* entities store their own name as model, which only exists after dmap)
	const char *modelName = args.GetString( "model" );
	const bool modelIsOwnBrushes = !modelName[0] || !idStr::Icmp( modelName, ent->Name() );
	if ( hasPrimitives && modelIsOwnBrushes ) {
		if ( ent->geometryDirty || !ent->ownModel ) {
			ent->ownModel = BuildBrushModel( ent );
		}
		ent->geometryDirty = false;
		if ( !ent->ownModel ) {
			return;
		}
		if ( gameEdit ) {
			args.Delete( "model" );
			gameEdit->ParseSpawnArgsToRenderEntity( &args, &ent->rent );
		}
		ent->rent.hModel = ent->ownModel;
		if ( ent->IsWorld() ) {
			ent->rent.origin.Zero();
			ent->rent.axis.Identity();
		}
		ent->rent.bounds = ent->ownModel->Bounds( &ent->rent );
		ent->rent.entityNum = ent->data.uid;
		ent->renderEntity = world->AddEntityDef( &ent->rent );
		ent->hasModel = true;
		return;
	}
	ent->geometryDirty = false;

	// point entities with a model (including md5 characters, shown posed in their idle anim)
	if ( modelName[0] && gameEdit && allowModel ) {	// Code Modification - Studio Error Recovery: allowModel
		gameEdit->ParseSpawnArgsToRenderEntity( &args, &ent->rent );
		if ( !ent->rent.hModel || ent->rent.hModel->IsDefaultModel() ) {
			return;
		}
		if ( dynamic_cast<idRenderModelMD5 *>( ent->rent.hModel ) ) {
			// an md5 needs joints every frame; the game provides them, the editor uses a posed snapshot
			idStr animClass = ent->ClassName();
			if ( !idStr::Icmp( animClass, "func_static" ) || !idStr::Icmp( animClass, "func_animate" ) ) {
				if ( args.GetString( "animclass", NULL ) ) {
					animClass = args.GetString( "animclass" );
				}
			}
			const char *anim = args.GetString( "anim", "idle" );
			int frame = args.GetInt( "frame" ) + 1;
			if ( frame < 1 ) {
				frame = 1;
			}
			idRenderModel *posed = gameEdit->ANIM_CreateMeshForAnim( ent->rent.hModel, animClass, anim, frame, false );
			if ( !posed ) {
				posed = gameEdit->ANIM_CreateMeshForAnim( ent->rent.hModel, animClass, "af_pose", 1, false );
			}
			if ( !posed ) {
				return;
			}
			ent->ownModel = posed;
			ent->rent.hModel = posed;
			ent->rent.numJoints = 0;
			ent->rent.joints = NULL;
		} else if ( ent->rent.hModel->IsDynamicModel() == DM_CACHED ) {
			return;	// other skeletal kinds need the game: shown as their editor box
		}
		ent->rent.callback = NULL;
		ent->rent.bounds = ent->rent.hModel->Bounds( &ent->rent );
		ent->rent.entityNum = ent->data.uid;
		ent->renderEntity = world->AddEntityDef( &ent->rent );
		if ( !ent->rent.bounds.IsCleared() && ent->rent.bounds.GetVolume() > 0.0f ) {
			ent->localBounds = ent->rent.bounds;
		}
		ent->hasModel = true;
	}
}

/*
================
studioScene::Sync
================
*/
// Code Modification - Studio Map Loading: returns the dirty entities left once deadlineMs has passed
int studioScene::Sync( studioDoc &doc, const idStrList &hiddenLayers, int deadlineMs ) {
	if ( !world ) {
		return 0;
	}
	int left = 0;
	int built = 0;
	// End of Code Modification - Studio Map Loading
	// Code Modification - Studio Error Recovery: loading an entity's model runs game and decl code that
	// can raise an error (common->Error), for example a model def whose anims don't fit its mesh. With
	// EDITOR_GUI set, as id's GUI editor does, that error only throws an idException: it doesn't stop
	// the session or turn a quick series of errors into a fatal one. The entity is then shown as its
	// editor box, and other entities using the same model skip it instead of failing again.
	const int savedEditors = com_editors;
	com_editors |= EDITOR_GUI | EDITOR_AAS;	// AAS: parsing an entityDef doesn't precache all of its media
	for ( int i = 0; i < doc.entities.Num(); i++ ) {
		studioEntity *ent = doc.entities[i];
		const bool visible = hiddenLayers.FindIndex( ent->Layer() ) < 0;
		if ( ent->renderDirty || ent->geometryDirty || visible != ent->shown ) {
			// Code Modification - Studio Map Loading: once the frame's time is used up, the rest waits for the
			// next frame; at least one entity is built per frame, so a slow one can't stall the load
			if ( deadlineMs && left == 0 && built > 0 && Sys_Milliseconds() >= deadlineMs ) {
				left = 1;
			}
			if ( left ) {
				left++;
				continue;
			}
			built++;
			// End of Code Modification - Studio Map Loading
			const char *modelName = ent->data.args.GetString( "model" );
			const bool modelFailed = modelName[0] && failedModels.FindIndex( modelName ) >= 0;
			// Code Modification - Studio Map Loading: with developer 1 the log names each entity before it is
			// built, and any entity that takes long is named always, so a stall in one can be found
			common->DPrintf( "Studio: building %s (%s, model \"%s\")\n", ent->Name(), ent->ClassName(), modelName );
			const int buildStart = Sys_Milliseconds();
			// End of Code Modification - Studio Map Loading
			try {
				BuildEntity( ent, visible, !modelFailed );
			} catch ( idException &ex ) {
				errors.Append( va( "%s: %s (shown as a box)", ent->Name(), ex.error ) );
				if ( modelName[0] ) {
					failedModels.AddUnique( modelName );
				}
				try {
					BuildEntity( ent, visible, false );
				} catch ( idException & ) {
					// still failing without its model: leave it undrawn rather than retry every frame
					ent->renderDirty = false;
					ent->geometryDirty = false;
					ent->shown = visible;
				}
			}
			// Code Modification - Studio Map Loading
			const int buildTime = Sys_Milliseconds() - buildStart;
			if ( buildTime >= 500 ) {
				common->Printf( "Studio: building %s (%s) took %d ms\n", ent->Name(), ent->ClassName(), buildTime );
			}
			// End of Code Modification - Studio Map Loading
		}
	}
	com_editors = savedEditors;
	// End of Code Modification - Studio Error Recovery
	return left > 0 ? left - 1 : 0;	// Code Modification - Studio Map Loading
}

// Code Modification - Studio Light Budget //////////////////////////////////////////////////////////////////
// The editor's render world has no areas or portals, so unlike a level in game, where portals limit a frame
// to the few lights the player can see, every light of the map was drawn every frame, each with its shadow
// maps: several hundred in a level like delta1, enough to keep the GPU busy for seconds per frame. Only the
// lights nearest the camera stay in the render world now, and only the nearest of those cast shadows.
// Cost: one distance per light entity and a sort per frame; a lightDef is added or freed only when a light
// crosses the limit.
static int StudioLightDistanceCompare( const void *a, const void *b ) {
	const float da = static_cast<const idVec2 *>( a )->x;
	const float db = static_cast<const idVec2 *>( b )->x;
	return da < db ? -1 : ( da > db ? 1 : 0 );
}

void studioScene::ApplyLightBudget( studioDoc &doc, const idVec3 &viewOrg, const idMat3 &viewAxis, float fovX, float fovY,
								float maxRange, int maxLights, int maxShadowLights ) {
	if ( !world ) {
		return;
	}
	// the view's side planes through viewOrg, normals pointing into the view (axis: forward, left, up)
	float sx, cx, sy, cy;
	idMath::SinCos( DEG2RAD( Min( fovX, 179.0f ) * 0.5f ), sx, cx );
	idMath::SinCos( DEG2RAD( Min( fovY, 179.0f ) * 0.5f ), sy, cy );
	const idVec3 sides[5] = {
		viewAxis[0],
		viewAxis[0] * sx - viewAxis[1] * cx,
		viewAxis[0] * sx + viewAxis[1] * cx,
		viewAxis[0] * sy - viewAxis[2] * cy,
		viewAxis[0] * sy + viewAxis[2] * cy
	};
	// x = distance from the view to the light's volume, y = entity index
	idList<idVec2> order;
	order.SetGranularity( 256 );
	for ( int i = 0; i < doc.entities.Num(); i++ ) {
		const studioEntity *ent = doc.entities[i];
		if ( !ent->lightWanted ) {
			continue;
		}
		const renderLight_t &l = ent->rlight;
		idBounds volume;
		if ( l.pointLight ) {
			volume = idBounds( l.origin - l.lightRadius, l.origin + l.lightRadius );
		} else {
			// the projection's pyramid, from its origin out to the far corners
			volume.Clear();
			volume.AddPoint( l.origin );
			const idVec3 farCenter = l.origin + l.target;
			volume.AddPoint( farCenter + l.right + l.up );
			volume.AddPoint( farCenter + l.right - l.up );
			volume.AddPoint( farCenter - l.right + l.up );
			volume.AddPoint( farCenter - l.right - l.up );
		}
		idVec3 nearest;
		for ( int k = 0; k < 3; k++ ) {
			nearest[k] = idMath::ClampFloat( volume[0][k], volume[1][k], viewOrg[k] );
		}
		const float dist = ( nearest - viewOrg ).LengthFast();
		// out of range or out of view: not drawn and not counted against the budget
		bool outside = maxRange > 0.0f && dist > maxRange;
		if ( !outside && dist > 0.0f ) {
			const idVec3 center = volume.GetCenter() - viewOrg;
			const float radius = volume.GetRadius();
			for ( int k = 0; k < 5 && !outside; k++ ) {
				outside = ( sides[k] * center ) < -radius;
			}
		}
		order.Append( idVec2( outside ? idMath::INFINITY : dist, (float)i ) );
	}
	if ( order.Num() ) {
		qsort( order.Ptr(), order.Num(), sizeof( idVec2 ), StudioLightDistanceCompare );
	}
	for ( int rank = 0; rank < order.Num(); rank++ ) {
		studioEntity *ent = doc.entities[ idMath::Ftoi( order[rank].y ) ];
		const bool culled = ( maxLights > 0 && rank >= maxLights ) || order[rank].x == idMath::INFINITY;
		const bool shadowsCut = maxShadowLights > 0 && rank >= maxShadowLights;
		if ( culled ) {
			if ( ent->lightDef >= 0 ) {
				world->FreeLightDef( ent->lightDef );
				ent->lightDef = -1;
			}
			ent->lightCulled = true;
			continue;
		}
		const bool shadowsChanged = shadowsCut != ent->lightShadowsCut;
		ent->lightShadowsCut = shadowsCut;
		ent->rlight.noShadows = ent->lightSpawnNoShadows || shadowsCut;
		if ( ent->lightDef < 0 ) {
			ent->lightDef = world->AddLightDef( &ent->rlight );
		} else if ( shadowsChanged ) {
			world->UpdateLightDef( ent->lightDef, &ent->rlight );
		}
		ent->lightCulled = false;
	}
}
// End of Code Modification - Studio Light Budget //////////////////////////////////////////////////////////////

/*
================
studioScene::TraceModels

Precise picking against what is drawn (brush models, static models, posed md5s).
renderEntity_t::entityNum carries the editor uid.
================
*/
studioEntity *studioScene::TraceModels( studioDoc &doc, const idVec3 &start, const idVec3 &end, float &fraction ) const {
	fraction = 1.0f;
	if ( !world ) {
		return NULL;
	}
	studioEntity *best = NULL;
	for ( int i = 0; i < doc.entities.Num(); i++ ) {
		studioEntity *ent = doc.entities[i];
		if ( ent->renderEntity < 0 || !ent->shown ) {
			continue;
		}
		modelTrace_t tr;
		if ( world->ModelTrace( tr, ent->renderEntity, start, end, 0.0f ) && tr.fraction < fraction ) {
			fraction = tr.fraction;
			best = ent;
		}
	}
	return best;
}

// End of Code Modification - Studio Editor
