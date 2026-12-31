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

	Loads a level's .proc file: InitFromMap calls a Parse function for each block. tools/compilers/dmap/output.cpp writes it.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/Session.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/tr_local.h"
#include "framework/GameProfile.h" // Code Modification - Quake 4 Support
#include "renderer/Vulkan/vk_public.h"
#include "renderer/Vulkan/vk_particles.h"	// Code Modification - Volumetric Gas
#include "renderer/SmoothCurves.h"	// Code Modification - Smooth Curves
#include "renderer/BlendLayers.h"	// Code Modification - Blend Layers
#include "renderer/LevelDecals.h"	// Code Modification - Decal Shapes
#include "renderer/SurfaceShine.h"	// Code Modification - Surface Shine

/*
================
idRenderWorldLocal::FreeWorld
================
*/
void idRenderWorldLocal::FreeWorld() {
	joinedDecals.Clear();	// Code Modification - Joined Decals
	decalVolumes.Clear();	// Code Modification - Decal Volumes
	levelDecals.Clear();	// Code Modification - Decal Volumes
	ClearMeshesAhead();		// Code Modification - Meshes Ahead
	marsSky.Clear();		// Code Modification - Mars Sky
	roomTemperature.Clear();	// Code Modification - Room Temperature
	int i;

	// this will free all the lightDefs and entityDefs
	FreeDefs();
	wallHoles.Restore( this );	// Code Modification - Wall Holes: needs the portals

	// free all the portals and check light/model references
	for ( i = 0 ; i < numPortalAreas ; i++ ) {
		portalArea_t	*area;
		portal_t		*portal, *nextPortal;

		area = &portalAreas[i];
		for ( portal = area->portals ; portal ; portal = nextPortal ) {
			nextPortal = portal->next;
			delete portal->w;
			R_StaticFree( portal );
		}

		// there shouldn't be any remaining lightRefs or entityRefs
		if ( area->lightRefs.areaNext != &area->lightRefs ) {
			common->Error( "FreeWorld: unexpected remaining lightRefs" );
		}
		if ( area->entityRefs.areaNext != &area->entityRefs ) {
			common->Error( "FreeWorld: unexpected remaining entityRefs" );
		}
	}

	if ( portalAreas ) {
		R_StaticFree( portalAreas );
		portalAreas = NULL;
		numPortalAreas = 0;
		R_StaticFree( areaScreenRect );
		areaScreenRect = NULL;
	}

	if ( doublePortals ) {
		R_StaticFree( doublePortals );
		doublePortals = NULL;
		numInterAreaPortals = 0;
	}

	if ( areaNodes ) {
		R_StaticFree( areaNodes );
		areaNodes = NULL;
	}

	VK_Relief_FreeWorld( localModels );	// Code Modification - Texture Relief: made from the surfaces of these

	// free all the inline idRenderModels
	for ( i = 0 ; i < localModels.Num() ; i++ ) {
		renderModelManager->RemoveModel( localModels[i] );
		delete localModels[i];
	}
	localModels.Clear();
	wallPanels.Clear();		// Code Modification - Wall Panels
	turningPanels.Clear();	// Code Modification - Turning Fans
	skyAreas.Clear();		// Code Modification - Quake 4 Portal Sky

	areaReferenceAllocator.Shutdown();
	interactionAllocator.Shutdown();
	areaNumRefAllocator.Shutdown();

	mapName = "<FREED>";
}

/*
================
idRenderWorldLocal::TouchWorldModels
================
*/
void idRenderWorldLocal::TouchWorldModels( void ) {
	int i;

	for ( i = 0 ; i < localModels.Num() ; i++ ) {
		renderModelManager->CheckModel( localModels[i]->Name() );
	}
}

/*
================
idRenderWorldLocal::ParseModel
================
*/
idRenderModel *idRenderWorldLocal::ParseModel( idLexer *src ) {
	idRenderModel	*model;
	idToken			token;
	int				i, j;
	srfTriangles_t	*tri;
	modelSurface_t	surf;

	src->ExpectTokenString( "{" );

	// parse the name
	src->ExpectAnyToken( &token );

	model = renderModelManager->AllocModel();
	model->InitEmpty( token );

	int numSurfaces = src->ParseInt();
	if ( numSurfaces < 0 ) {
		src->Error( "R_ParseModel: bad numSurfaces" );
	}

	// Code Modification - Quake 4 Support: Quake 4 .proc models may carry a sky flag after the surface count: the
	// area sees the portal sky. The map has no sky surfaces, so the game asks for the flag with AreaHasSky().
	const bool quake4Proc = Com_IsQuake4();
	if ( quake4Proc && !src->PeekTokenString( "{" ) && !src->PeekTokenString( "}" ) ) {
		const int skyFlag = src->ParseInt();
		if ( skyFlag && token.Icmpn( "_area", 5 ) == 0 ) {
			skyAreas.AddUnique( atoi( token.c_str() + 5 ) );
		}
	}
	// End of Code Modification - Quake 4 Support

	for ( i = 0 ; i < numSurfaces ; i++ ) {
		src->ExpectTokenString( "{" );

		src->ExpectAnyToken( &token );

		surf.shader = declManager->FindMaterial( token );

		((idMaterial*)surf.shader)->AddReference();

		tri = R_AllocStaticTriSurf();
		tri->mapGeometry = true;	// Code Modification - Texture Relief
		surf.geometry = tri;

		tri->numVerts = src->ParseInt();
		tri->numIndexes = src->ParseInt();

		// Code Modification - Quake 4 Support: Untrusted counts from a retail file must not size a huge
		// allocation or index outside the vertex array.
		if ( quake4Proc && ( tri->numVerts < 0 || tri->numIndexes < 0 || ( tri->numIndexes % 3 ) != 0 ) ) {
			src->Error( "R_ParseModel: bad surface counts" );
		}
		// End of Code Modification - Quake 4 Support

		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		for ( j = 0 ; j < tri->numVerts ; j++ ) {
			float	vec[12];

			// Code Modification - Quake 4 Support: Quake 4 vertices are either the Doom 3 eight floats
			// ( x y z s t nx ny nz ) or twelve with an RGBA vertex color appended.
			if ( quake4Proc ) {
				int numFloats = 0;
				src->ExpectTokenString( "(" );
				while ( !src->CheckTokenString( ")" ) ) {
					if ( numFloats >= 12 ) {
						src->Error( "R_ParseModel: too many vertex values" );
					}
					vec[ numFloats++ ] = src->ParseFloat();
				}
				if ( numFloats != 8 && numFloats != 12 ) {
					src->Error( "R_ParseModel: bad vertex (%d values)", numFloats );
				}
				if ( numFloats == 12 ) {
					tri->verts[j].color[0] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, vec[8] ) * 255.0f );
					tri->verts[j].color[1] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, vec[9] ) * 255.0f );
					tri->verts[j].color[2] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, vec[10] ) * 255.0f );
					tri->verts[j].color[3] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, vec[11] ) * 255.0f );
				}
			} else
			// End of Code Modification - Quake 4 Support
			src->Parse1DMatrix( 8, vec );

			tri->verts[j].xyz[0] = vec[0];
			tri->verts[j].xyz[1] = vec[1];
			tri->verts[j].xyz[2] = vec[2];
			tri->verts[j].st[0] = vec[3];
			tri->verts[j].st[1] = vec[4];
			tri->verts[j].normal[0] = vec[5];
			tri->verts[j].normal[1] = vec[6];
			tri->verts[j].normal[2] = vec[7];
		}

		R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
		for ( j = 0 ; j < tri->numIndexes ; j++ ) {
			tri->indexes[j] = src->ParseInt();
			// Code Modification - Quake 4 Support: reject indexes outside the surface
			if ( quake4Proc && ( tri->indexes[j] < 0 || tri->indexes[j] >= tri->numVerts ) ) {
				src->Error( "R_ParseModel: index %d out of range (%d verts)", (int)tri->indexes[j], tri->numVerts );
			}
			// End of Code Modification - Quake 4 Support
		}
		src->ExpectTokenString( "}" );

		// Code Modification - Wall Panels: modelled panels take the place of flat pictures
		if ( wallPanelsWanted ) {
			const bool isArea = !idStr::Cmpn( model->Name(), "_area", 5 );
			R_WallPanels_Replace( surf.shader, surf.geometry, isArea ? atoi( model->Name() + 5 ) : -1, wallPanels, localModels, isArea ? NULL : model );
			if ( !surf.geometry ) {
				continue;	// nothing of the flat wall is left
			}
		}
		// End of Code Modification - Wall Panels

		// Code Modification - Decal Shapes: a decal that the mapper stretched gets a picture made for its proportions
		if ( R_AddDecalShapes( surf, model ) ) {
			continue;
		}
		// End of Code Modification - Decal Shapes

		// add the completed surface to the model
		model->AddSurface( surf );
	}

	src->ExpectTokenString( "}" );

	// Code Modification - Wall Panels: a sign lies a hair's breadth off its wall, the panel would hide it
	if ( wallPanelsWanted && !idStr::Cmpn( model->Name(), "_area", 5 ) ) {
		R_WallPanels_LiftDecals( model, atoi( model->Name() + 5 ), wallPanels );
	}
	// End of Code Modification - Wall Panels

	R_SmoothCurves( model );	// Code Modification - Smooth Curves: rounds the facets of pipes and railings
	model->FinishSurfaces();

	return model;
}

/*
================
idRenderWorldLocal::ParseShadowModel
================
*/
idRenderModel *idRenderWorldLocal::ParseShadowModel( idLexer *src ) {
	idRenderModel	*model;
	idToken			token;

	src->ExpectTokenString( "{" );

	// parse the name
	src->ExpectAnyToken( &token );

	model = renderModelManager->AllocModel();
	model->InitEmpty( token );

	// Code Modification - Original Shadows Removed: only the name counts. The game and R_CreateLightRefs() ask whether a
	// light has such a model; the shadow volume in it was for the stencil shadows and took memory for nothing.
	const int numVerts = src->ParseInt();
	src->ParseInt();	// indexes without caps
	src->ParseInt();	// indexes without front caps
	const int numIndexes = src->ParseInt();
	src->ParseInt();	// planes with caps
	for ( int i = 0; i < numVerts; i++ ) {
		float vec[3];
		src->Parse1DMatrix( 3, vec );
	}
	for ( int i = 0; i < numIndexes; i++ ) {
		src->ParseInt();
	}
	// End of Code Modification - Original Shadows Removed

	src->ExpectTokenString( "}" );

	// we do NOT do a model->FinishSurfaceces, because we don't need sil edges, planes, tangents, etc.

	return model;
}

/*
================
idRenderWorldLocal::SetupAreaRefs
================
*/
void idRenderWorldLocal::SetupAreaRefs() {
	int		i;

	connectedAreaNum = 0;
	for ( i = 0 ; i < numPortalAreas ; i++ ) {
		portalAreas[i].areaNum = i;
		portalAreas[i].lightRefs.areaNext =
		portalAreas[i].lightRefs.areaPrev =
			&portalAreas[i].lightRefs;
		portalAreas[i].entityRefs.areaNext =
		portalAreas[i].entityRefs.areaPrev =
			&portalAreas[i].entityRefs;
	}
}

/*
================
idRenderWorldLocal::ParseInterAreaPortals
================
*/
void idRenderWorldLocal::ParseInterAreaPortals( idLexer *src ) {
	int i, j;

	src->ExpectTokenString( "{" );

	numPortalAreas = src->ParseInt();
	if ( numPortalAreas < 0 ) {
		src->Error( "R_ParseInterAreaPortals: bad numPortalAreas" );
		return;
	}
	portalAreas = (portalArea_t *)R_ClearedStaticAlloc( numPortalAreas * sizeof( portalAreas[0] ) );
	areaScreenRect = (idScreenRect *) R_ClearedStaticAlloc( numPortalAreas * sizeof( idScreenRect ) );

	// set the doubly linked lists
	SetupAreaRefs();

	numInterAreaPortals = src->ParseInt();
	if ( numInterAreaPortals < 0 ) {
		src->Error(  "R_ParseInterAreaPortals: bad numInterAreaPortals" );
		return;
	}

	doublePortals = (doublePortal_t *)R_ClearedStaticAlloc( ( numInterAreaPortals + MAX_HOLE_PORTALS ) *	// Code Modification - Wall Holes
		sizeof( doublePortals [0] ) );

	for ( i = 0 ; i < numInterAreaPortals ; i++ ) {
		int		numPoints, a1, a2;
		idWinding	*w;
		portal_t	*p;

		numPoints = src->ParseInt();
		a1 = src->ParseInt();
		a2 = src->ParseInt();

		w = new idWinding( numPoints );
		w->SetNumPoints( numPoints );
		for ( j = 0 ; j < numPoints ; j++ ) {
			src->Parse1DMatrix( 3, (*w)[j].ToFloatPtr() );
			// no texture coordinates
			(*w)[j][3] = 0;
			(*w)[j][4] = 0;
		}

		// Code Modification - Quake 4 Support: Quake 4 portals may end with a distance fade
		// ( fadeImage near far ). Portal fading isn't implemented, so it is read and ignored.
		if ( Com_IsQuake4() && src->CheckTokenString( "(" ) ) {
			idToken fadeImage;
			src->ExpectAnyToken( &fadeImage );
			src->ParseFloat();
			src->ParseFloat();
			src->ExpectTokenString( ")" );
		}
		// End of Code Modification - Quake 4 Support

		// add the portal to a1
		p = (portal_t *)R_ClearedStaticAlloc( sizeof( *p ) );
		p->intoArea = a2;
		p->doublePortal = &doublePortals[i];
		p->w = w;
		p->w->GetPlane( p->plane );

		p->next = portalAreas[a1].portals;
		portalAreas[a1].portals = p;

		doublePortals[i].portals[0] = p;

		// reverse it for a2
		p = (portal_t *)R_ClearedStaticAlloc( sizeof( *p ) );
		p->intoArea = a1;
		p->doublePortal = &doublePortals[i];
		p->w = w->Reverse();
		p->w->GetPlane( p->plane );

		p->next = portalAreas[a2].portals;
		portalAreas[a2].portals = p;

		doublePortals[i].portals[1] = p;
	}

	src->ExpectTokenString( "}" );
}

/*
================
idRenderWorldLocal::ParseNodes
================
*/
void idRenderWorldLocal::ParseNodes( idLexer *src ) {
	int			i;

	src->ExpectTokenString( "{" );

	numAreaNodes = src->ParseInt();
	if ( numAreaNodes < 0 ) {
		src->Error( "R_ParseNodes: bad numAreaNodes" );
	}
	areaNodes = (areaNode_t *)R_ClearedStaticAlloc( numAreaNodes * sizeof( areaNodes[0] ) );

	for ( i = 0 ; i < numAreaNodes ; i++ ) {
		areaNode_t	*node;

		node = &areaNodes[i];

		src->Parse1DMatrix( 4, node->plane.ToFloatPtr() );
		node->children[0] = src->ParseInt();
		node->children[1] = src->ParseInt();
	}

	src->ExpectTokenString( "}" );
}

/*
================
idRenderWorldLocal::CommonChildrenArea_r
================
*/
int idRenderWorldLocal::CommonChildrenArea_r( areaNode_t *node ) {
	int	nums[2];

	for ( int i = 0 ; i < 2 ; i++ ) {
		if ( node->children[i] <= 0 ) {
			nums[i] = -1 - node->children[i];
		} else {
			nums[i] = CommonChildrenArea_r( &areaNodes[ node->children[i] ] );
		}
	}

	// solid nodes will match any area
	if ( nums[0] == AREANUM_SOLID ) {
		nums[0] = nums[1];
	}
	if ( nums[1] == AREANUM_SOLID ) {
		nums[1] = nums[0];
	}

	int	common;
	if ( nums[0] == nums[1] ) {
		common = nums[0];
	} else {
		common = CHILDREN_HAVE_MULTIPLE_AREAS;
	}

	node->commonChildrenArea = common;

	return common;
}

/*
=================
idRenderWorldLocal::ClearWorld

Sets up for a single area world
=================
*/
void idRenderWorldLocal::ClearWorld() {
	numPortalAreas = 1;
	portalAreas = (portalArea_t *)R_ClearedStaticAlloc( sizeof( portalAreas[0] ) );
	areaScreenRect = (idScreenRect *) R_ClearedStaticAlloc( sizeof( idScreenRect ) );

	SetupAreaRefs();

	// even though we only have a single area, create a node
	// that has both children pointing at it so we don't need to
	//
	areaNodes = (areaNode_t *)R_ClearedStaticAlloc( sizeof( areaNodes[0] ) );
	areaNodes[0].plane[3] = 1;
	areaNodes[0].children[0] = -1;
	areaNodes[0].children[1] = -1;
}

/*
=================
idRenderWorldLocal::FreeDefs

dump all the interactions
=================
*/
void idRenderWorldLocal::FreeDefs() {
	int		i;

	generateAllInteractionsCalled = false;

	if ( interactionTable ) {
		R_StaticFree( interactionTable );
		interactionTable = NULL;
	}

	// free all lightDefs
	for ( i = 0 ; i < lightDefs.Num() ; i++ ) {
		idRenderLightLocal	*light;

		light = lightDefs[i];
		if ( light && light->world == this ) {
			FreeLightDef( i );
			lightDefs[i] = NULL;
		}
	}

	decalVolumes.Clear();	// Code Modification - Decal Volumes: a restarted map keeps the level

	// free all entityDefs
	for ( i = 0 ; i < entityDefs.Num() ; i++ ) {
		idRenderEntityLocal	*mod;

		mod = entityDefs[i];
		if ( mod && mod->world == this ) {
			FreeEntityDef( i );
			entityDefs[i] = NULL;
		}
	}
}

/*
=================
idRenderWorldLocal::InitFromMap

A NULL or empty name will make a world without a map model, which
is still useful for displaying a bare model
=================
*/
bool idRenderWorldLocal::InitFromMap( const char *name ) {
	idLexer *		src;
	idToken			token;
	idStr			filename;
	idRenderModel *	lastModel;

	// if this is an empty world, initialize manually
	if ( !name || !name[0] ) {
		FreeWorld();
		mapName.Clear();
		ClearWorld();
		return true;
	}

	VK_Gas_LevelChanged();	// Code Modification - Volumetric Gas

	// DG: this must be set to false somewhere as a default, here feels safe
	//     (it will be properly set in idRenderSystemLocal::EndLevelLoad())
	tr.allowNoSpecular = false;

	// Code Modification - Blend Layers: the painted layer weights saved next to the map by the level
	// editor (before the "retaining existing map" shortcut, so new painting is picked up).
	R_BlendLayers_LoadMapVolume( name );
	// End of Code Modification - Blend Layers

	// load it
	filename = name;
	filename.SetFileExtension( PROC_FILE_EXT );

	// if we are reloading the same map, check the timestamp
	// and try to skip all the work
	ID_TIME_T currentTimeStamp;
	fileSystem->ReadFile( filename, NULL, &currentTimeStamp );

	if ( name == mapName && wallPanelsWanted == cvarSystem->GetCVarBool( "r_wallPanels" ) ) {	// Code Modification - Wall Panels: switched since
		if ( currentTimeStamp != FILE_NOT_FOUND_TIMESTAMP && currentTimeStamp == mapTimeStamp ) {
			common->Printf( "idRenderWorldLocal::InitFromMap: retaining existing map\n" );
			FreeDefs();
			wallHoles.Restore( this );	// Code Modification - Wall Holes
			TouchWorldModels();
			AddWorldModelEntities();
			ClearPortalStates();
			VK_Relief_LoadWorld( localModels );	// Code Modification - Texture Relief
			roomTemperature.LoadMap( *this );	// Code Modification - Room Temperature: the game names the rooms again
			return true;
		}
		common->Printf( "idRenderWorldLocal::InitFromMap: timestamp has changed, reloading.\n" );
	}

	FreeWorld();

	src = new idLexer( filename, LEXFL_NOSTRINGCONCAT | LEXFL_NODOLLARPRECOMPILE );
	if ( !src->IsLoaded() ) {
		common->Printf( "idRenderWorldLocal::InitFromMap: %s not found\n", filename.c_str() );
		ClearWorld();
		return false;
	}


	mapName = name;
	mapTimeStamp = currentTimeStamp;

	// if we are writing a demo, archive the load command
	if ( session->writeDemo ) {
		WriteLoadMap();
	}

	// Code Modification - Quake 4 Support: Quake 4 maps start with "PROC" "4" <map crc> instead of PROC_FILE_ID.
	const char *procFileId = Com_IsQuake4() ? "PROC" : PROC_FILE_ID;
	if ( !src->ReadToken( &token ) || token.Icmp( procFileId ) ) {
		common->Printf( "idRenderWorldLocal::InitFromMap: bad id '%s' instead of '%s'\n", token.c_str(), procFileId );
		delete src;
		return false;
	}
	if ( Com_IsQuake4() ) {
		if ( !src->ReadToken( &token ) || token != "4" ) {
			common->Printf( "idRenderWorldLocal::InitFromMap: bad Quake 4 proc version '%s' instead of '4'\n", token.c_str() );
			delete src;
			return false;
		}
		src->ReadToken( &token ); // map file crc, only used by the collision files
	}
	// End of Code Modification - Quake 4 Support

	// Code Modification - Wall Panels
	wallPanelsWanted = cvarSystem->GetCVarBool( "r_wallPanels" );
	R_WallPanels_BeginMap( name );
	// End of Code Modification - Wall Panels
	R_Lamps_BeginMap();		// Code Modification - Lamp Shapes
	R_Shine_LoadLists();	// Code Modification - Surface Shine: a mod's lists in shine/*.txt

	// parse the file
	while ( 1 ) {
		if ( !src->ReadToken( &token ) ) {
			break;
		}

		if ( token == "model" ) {
			lastModel = ParseModel( src );

			// add it to the model manager list
			renderModelManager->AddModel( lastModel );

			// save it in the list to free when clearing this map
			localModels.Append( lastModel );
			continue;
		}

		if ( token == "shadowModel" ) {
			lastModel = ParseShadowModel( src );

			// add it to the model manager list
			renderModelManager->AddModel( lastModel );

			// save it in the list to free when clearing this map
			localModels.Append( lastModel );
			continue;
		}

		if ( token == "interAreaPortals" ) {
			ParseInterAreaPortals( src );
			continue;
		}

		if ( token == "nodes" ) {
			ParseNodes( src );
			continue;
		}

		src->Error( "idRenderWorldLocal::InitFromMap: bad token \"%s\"", token.c_str() );
	}

	delete src;
	// Code Modification - Wall Panels
	if ( wallPanelsWanted && areaNodes ) {
		R_WallPanels_FitThinWalls( *this, wallPanels, localModels );
		R_WallPanels_CloseEnds( *this, wallPanels, localModels );
	}
	R_WallPanels_EndMap( wallPanels );
	// End of Code Modification - Wall Panels

	// if it was a trivial map without any areas, create a single area
	if ( !numPortalAreas ) {
		ClearWorld();
	}

	// find the points where we can early-our of reference pushing into the BSP tree
	CommonChildrenArea_r( &areaNodes[0] );

	AddWorldModelEntities();
	ClearPortalStates();

	VK_Relief_LoadWorld( localModels );	// Code Modification - Texture Relief: heights of the map's materials
	roomTemperature.LoadMap( *this );	// Code Modification - Room Temperature

	// done!
	return true;
}

/*
=====================
idRenderWorldLocal::ClearPortalStates
=====================
*/
void idRenderWorldLocal::ClearPortalStates() {
	int		i, j;

	// all portals start off open
	for ( i = 0 ; i < numInterAreaPortals ; i++ ) {
		doublePortals[i].blockingBits = PS_BLOCK_NONE;
	}

	// flood fill all area connections
	for ( i = 0 ; i < numPortalAreas ; i++ ) {
		for ( j = 0 ; j < NUM_PORTAL_ATTRIBUTES ; j++ ) {
			connectedAreaNum++;
			FloodConnectedAreas( &portalAreas[i], j );
		}
	}
}

/*
=====================
idRenderWorldLocal::AddWorldModelEntities
=====================
*/
void idRenderWorldLocal::AddWorldModelEntities() {
	int		i;

	// add the world model for each portal area
	// we can't just call AddEntityDef, because that would place the references
	// based on the bounding box, rather than explicitly into the correct area
	for ( i = 0 ; i < numPortalAreas ; i++ ) {
		idRenderEntityLocal	*def;
		int			index;

		def = new idRenderEntityLocal;

		// try and reuse a free spot
		index = entityDefs.FindNull();
		if ( index == -1 ) {
			index = entityDefs.Append(def);
		} else {
			entityDefs[index] = def;
		}

		def->index = index;
		def->world = this;

		def->parms.hModel = renderModelManager->FindModel( va("_area%i", i ) );
		def->worldArea = i;	// Code Modification - Light Reach
		if ( def->parms.hModel->IsDefaultModel() || !def->parms.hModel->IsStaticWorldModel() ) {
			common->Error( "idRenderWorldLocal::InitFromMap: bad area model lookup" );
		}

		idRenderModel *hModel = def->parms.hModel;

		for ( int j = 0; j < hModel->NumSurfaces(); j++ ) {
			const modelSurface_t *surf = hModel->Surface( j );

			if ( ( surf->shader->GetName() ==  idStr( "textures/smf/portal_sky" ) ) || ( surf->shader->GetName() == idStr( "textures/editor/portal_sky" ) ) ) { 
				def->needsPortalSky = true;
			}
		}

		def->referenceBounds = def->parms.hModel->Bounds();

		def->parms.axis[0][0] = 1;
		def->parms.axis[1][1] = 1;
		def->parms.axis[2][2] = 1;

		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );

		// in case an explicit shader is used on the world, we don't
		// want it to have a 0 alpha or color
		def->parms.shaderParms[0] =
		def->parms.shaderParms[1] =
		def->parms.shaderParms[2] =
		def->parms.shaderParms[3] = 1;

		AddEntityRefToArea( def, &portalAreas[i] );
	}

	// Code Modification - Decal Volumes: the grime on the walls, which a byte per pixel can point to
	idList<const idRenderModel *> areaModels;
	for ( i = 0 ; i < numPortalAreas ; i++ ) {
		areaModels.Append( renderModelManager->FindModel( va( "_area%i", i ) ) );
	}
	levelDecals.Build( areaModels );
	// End of Code Modification - Decal Volumes

	// Code Modification - Wall Panels: after the areas, whose entities are found by their number. Like the areas they are
	// put into their area directly, because their bounds lie inside the solid wall.
	turningPanels.Clear();	// Code Modification - Turning Fans
	for ( i = 0 ; i < wallPanels.Num() ; i++ ) {
		const wallPanel_t &panel = wallPanels[i];
		if ( panel.area < 0 || panel.area >= numPortalAreas ) {
			continue;
		}
		idRenderEntityLocal *def = new idRenderEntityLocal;
		int index = entityDefs.FindNull();
		if ( index == -1 ) {
			index = entityDefs.Append( def );
		} else {
			entityDefs[index] = def;
		}
		def->index = index;
		def->world = this;
		def->wallPanelArea = panel.area;
		def->parms.hModel = panel.model;
		def->parms.customSkin = panel.skin;
		def->parms.origin = panel.origin;
		def->parms.axis = panel.axis;
		def->parms.bounds = panel.model->Bounds();
		def->referenceBounds = def->parms.bounds;
		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, def->modelMatrix );
		for ( int j = 0 ; j < 4 ; j++ ) {
			def->parms.shaderParms[j] = 1;
		}
		AddEntityRefToArea( def, &portalAreas[panel.area] );
		if ( panel.spin != 0.0f ) {
			const turningPanel_t turning = { i, index };	// Code Modification - Turning Fans
			turningPanels.Append( turning );
		}
	}
	// End of Code Modification - Wall Panels
}

// Code Modification - Turning Fans
/*
====================
idRenderWorldLocal::TurnWallPanels

	The game doesn't know the panels, so nobody else moves them. The time is that of the view, so
	they stand still in a paused game and are where they were after a loaded one.
====================
*/
void idRenderWorldLocal::TurnWallPanels( int time ) {
	for ( int i = 0 ; i < turningPanels.Num() ; i++ ) {
		const wallPanel_t &panel = wallPanels[turningPanels[i].panel];
		idRenderEntityLocal *def = entityDefs[turningPanels[i].def];
		idVec3 origin;
		idMat3 axis;
		R_WallPanels_Turned( panel, time, origin, axis );
		if ( !def || ( def->parms.origin == origin && def->parms.axis == axis ) ) {
			continue;
		}
		// as in UpdateEntityDef(), but the panel stays in its area
		R_FreeEntityDefDerivedData( def, true, true );
		def->parms.origin = origin;
		def->parms.axis = axis;
		R_AxisToModelMatrix( axis, origin, def->modelMatrix );
		def->lastModifiedFrameNum = tr.frameCount;
		AddEntityRefToArea( def, &portalAreas[panel.area] );
	}
}
// End of Code Modification - Turning Fans

/*
=====================
CheckAreaForPortalSky
=====================
*/
bool idRenderWorldLocal::CheckAreaForPortalSky( int areaNum ) {
	areaReference_t	*ref;

	assert( areaNum >= 0 && areaNum < numPortalAreas );

	for ( ref = portalAreas[areaNum].entityRefs.areaNext; ref->entity; ref = ref->areaNext ) {
		assert( ref->area == &portalAreas[areaNum] );

		if ( ref->entity && ref->entity->needsPortalSky ) {
			return true;
		}
	}

	return false;
}
