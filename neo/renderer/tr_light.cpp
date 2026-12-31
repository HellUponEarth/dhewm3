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

	Second part of a view: for the lights and entities RenderWorld_portals.cpp found, make what will be drawn.

	A light in the view:		R_SetLightDefViewLight, R_AddLightSurfaces
	An entity in the view:		R_SetEntityDefViewEntity, R_AddModelSurfaces, R_AddAmbientDrawsurfs
	Posing models:				R_EntityDefDynamicModel, R_PrepareAnimatedModels
	Distant monsters:			R_PoseInterval, how often they are posed (r_monsterUpdateLod)
	One surface:				R_AddDrawSurf, R_LinkLightSurf for the ones lights need

===============================================================================
*/

#include <atomic>	// Code Modification - Strand Hair: for StrandHair.h
#include <memory>
#include <vector>

#include "sys/platform.h"
#include "idlib/math/Interpolate.h"
#include "framework/Game.h"
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/Session.h"	// Code Modification - Monster Crowds
#include "renderer/VertexCache.h"
#include "renderer/RenderWorld_local.h"
#include "ui/Window.h"

#include "renderer/tr_local.h"
#include "framework/JobSystem.h"	// Code Modification - Parallel Monsters
#include "framework/FrameTimes.h"	// Code Modification - Slow Frame Log
#include "renderer/FrameInterpolation.h"	// Code Modification - Uncapped Frame Rate
#include "framework/GameProfile.h" // Code Modification - Game Profiles
#include "renderer/Hair.h"	// Code Modification - Real Hair

#include "Model_local.h"
#include "renderer/StrandHair.h"	// Code Modification - Strand Hair


static const float CHECK_BOUNDS_EPSILON = 1.0f;


// Code Modification - Projectile Light Shadows: the dynamic lights of projectiles (plasma bolts, rockets) have
// "noshadows" light materials, which made sense for stencil shadow volumes. With ray traced shadows a small
// moving light costs one shadow ray per lit pixel inside its radius, so they may cast shadows (user,
// 2026-12-21). The game marks them with light shaderParm SHADERPARM_LIGHT_PROJECTILE = 1. Off keeps the
// original no-shadow lights; the d3remaster mod turns it on.
idCVar r_vkProjectileLightShadows( "r_vkProjectileLightShadows", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced shadows for projectile lights (light shaderParm 11 = 1), even with noshadows light materials" );

// Code Modification - Fill Light Shadows: one in three of id's lamps has "noshadows", because a stencil shadow volume of every
// monster per lamp was too slow in 2004. People stood in their light without a shadow, and light came through everything.
// Costs no more rays than r_vkShadowRays allows a pixel (path tracing: the one ray a pixel has anyway). Every lamp counts,
// however small or far away (user, 2026-12-30). Lights of the game itself (an id or a view of their own) are left as they
// are. The bounce light, fog and smoke keep id's rule: they leave out lights beyond their ray budget.
idCVar r_vkFillLightShadows( "r_vkFillLightShadows", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"lamps that id marked as casting no shadows cast them as well; complete after a level load" );

/*
====================
R_IsShadowingFillLight
====================
*/
bool R_IsShadowingFillLight( const idRenderLightLocal *light ) {
	const renderLight_t &parms = light->parms;
	const idMaterial *shader = light->lightShader;
	return r_vkFillLightShadows.GetBool() && ( parms.noShadows || !shader->LightCastsShadows() )
		&& parms.pointLight && !parms.parallel && !parms.lightId && !parms.allowLightInViewID && !parms.suppressLightInViewID
		&& !shader->IsAmbientLight() && !shader->IsFogLight() && !shader->IsBlendLight()
		&& Com_IsDoom3Profile() && r_shadows.GetBool();
}
// End of Code Modification - Fill Light Shadows

/*
====================
R_LightCastsShadows
====================
*/
bool R_LightCastsShadows( const idRenderLightLocal *light ) {
	if ( R_IsShadowingFillLight( light ) ) {
		return true;
	}
	if ( light->parms.noShadows ) {
		return false;
	}
	if ( light->lightShader->LightCastsShadows() ) {
		return true;
	}
	return r_vkProjectileLightShadows.GetBool() && !light->lightShader->IsAmbientLight()
		&& light->parms.shaderParms[SHADERPARM_LIGHT_PROJECTILE] == 1.0f;
}
// End of Code Modification - Projectile Light Shadows

/*
===========================================================================================

VERTEX CACHE GENERATORS

===========================================================================================
*/

/*
==================
R_CreateAmbientCache

Create it if needed
==================
*/
bool R_CreateAmbientCache( srfTriangles_t *tri, bool needsLighting ) {
	if ( tri->ambientCache ) {
		return true;
	}
	// Code Modification - GPU Skinning: the vertexes are made on the graphics card. The block only stands for the pose,
	// so it is as small as possible; the back end asks R_MD5_PoseOnCpu() in the cases where it needs the vertexes.
	if ( tri->pose ) {
		static byte token[16];
		vertexCache.Alloc( token, sizeof( token ), &tri->ambientCache );
		return tri->ambientCache != NULL;
	}
	// End of Code Modification - GPU Skinning
	// we are going to use it for drawing, so make sure we have the tangents and normals
	if ( needsLighting && !tri->tangentsCalculated ) {
		R_DeriveTangents( tri );
	}

	vertexCache.Alloc( tri->verts, tri->numVerts * sizeof( tri->verts[0] ), &tri->ambientCache );
	if ( !tri->ambientCache ) {
		return false;
	}
	return true;
}

/*
==================
R_SkyboxTexGen
==================
*/
void R_SkyboxTexGen( drawSurf_t *surf, const idVec3 &viewOrg ) {
	int		i;
	idVec3	localViewOrigin;

	R_GlobalPointToLocal( surf->space->modelMatrix, viewOrg, localViewOrigin );

	int numVerts = surf->geo->numVerts;
	int size = numVerts * sizeof( idVec3 );
	idVec3 *texCoords = (idVec3 *) _alloca16( size );

	const idDrawVert *verts = surf->geo->verts;
	for ( i = 0; i < numVerts; i++ ) {
		texCoords[i][0] = verts[i].xyz[0] - localViewOrigin[0];
		texCoords[i][1] = verts[i].xyz[1] - localViewOrigin[1];
		texCoords[i][2] = verts[i].xyz[2] - localViewOrigin[2];
	}

	surf->dynamicTexCoords = vertexCache.AllocFrameTemp( texCoords, size );
}

/*
==================
R_WobbleskyTexGen
==================
*/
void R_WobbleskyTexGen( drawSurf_t *surf, const idVec3 &viewOrg ) {
	int		i;
	idVec3	localViewOrigin;

	const int *parms = surf->material->GetTexGenRegisters();

	float	wobbleDegrees = surf->shaderRegisters[ parms[0] ];
	float	wobbleSpeed = surf->shaderRegisters[ parms[1] ];
	float	rotateSpeed = surf->shaderRegisters[ parms[2] ];

	wobbleDegrees = wobbleDegrees * idMath::PI / 180;
	wobbleSpeed = wobbleSpeed * 2 * idMath::PI / 60;
	rotateSpeed = rotateSpeed * 2 * idMath::PI / 60;

	// very ad-hoc "wobble" transform
	float	transform[16];
	float	a = tr.viewDef->floatTime * wobbleSpeed;
	float	s = sin( a ) * sin( wobbleDegrees );
	float	c = cos( a ) * sin( wobbleDegrees );
	float	z = cos( wobbleDegrees );

	idVec3	axis[3];

	axis[2][0] = c;
	axis[2][1] = s;
	axis[2][2] = z;

	axis[1][0] = -sin( a * 2 ) * sin( wobbleDegrees );
	axis[1][2] = -s * sin( wobbleDegrees );
	axis[1][1] = sqrt( 1.0f - ( axis[1][0] * axis[1][0] + axis[1][2] * axis[1][2] ) );

	// make the second vector exactly perpendicular to the first
	axis[1] -= ( axis[2] * axis[1] ) * axis[2];
	axis[1].Normalize();

	// construct the third with a cross
	axis[0].Cross( axis[1], axis[2] );

	// add the rotate
	s = sin( rotateSpeed * tr.viewDef->floatTime );
	c = cos( rotateSpeed * tr.viewDef->floatTime );

	transform[0] = axis[0][0] * c + axis[1][0] * s;
	transform[4] = axis[0][1] * c + axis[1][1] * s;
	transform[8] = axis[0][2] * c + axis[1][2] * s;

	transform[1] = axis[1][0] * c - axis[0][0] * s;
	transform[5] = axis[1][1] * c - axis[0][1] * s;
	transform[9] = axis[1][2] * c - axis[0][2] * s;

	transform[2] = axis[2][0];
	transform[6] = axis[2][1];
	transform[10] = axis[2][2];

	transform[3] = transform[7] = transform[11] = 0.0f;
	transform[12] = transform[13] = transform[14] = 0.0f;

	R_GlobalPointToLocal( surf->space->modelMatrix, viewOrg, localViewOrigin );

	int numVerts = surf->geo->numVerts;
	int size = numVerts * sizeof( idVec3 );
	idVec3 *texCoords = (idVec3 *) _alloca16( size );

	const idDrawVert *verts = surf->geo->verts;
	for ( i = 0; i < numVerts; i++ ) {
		idVec3 v;

		v[0] = verts[i].xyz[0] - localViewOrigin[0];
		v[1] = verts[i].xyz[1] - localViewOrigin[1];
		v[2] = verts[i].xyz[2] - localViewOrigin[2];

		R_LocalPointToGlobal( transform, v, texCoords[i] );
	}

	surf->dynamicTexCoords = vertexCache.AllocFrameTemp( texCoords, size );
}

//=======================================================================================================

/*
=============
R_SetEntityDefViewEntity

If the entityDef isn't already on the viewEntity list, create
a viewEntity and add it to the list with an empty scissor rect.

This does not instantiate dynamic models for the entity yet.
=============
*/
viewEntity_t *R_SetEntityDefViewEntity( idRenderEntityLocal *def ) {
	viewEntity_t		*vModel;

	if ( def->viewCount == tr.viewCount ) {
		return def->viewEntity;
	}
	def->viewCount = tr.viewCount;

	// set the model and modelview matricies
	vModel = (viewEntity_t *)R_ClearedFrameAlloc( sizeof( *vModel ) );
	vModel->entityDef = def;

	// the scissorRect will be expanded as the model bounds is accepted into visible portal chains
	vModel->scissorRect.Clear();

	// copy the model and weapon depth hack for back-end use
	vModel->modelDepthHack = def->parms.modelDepthHack;
	vModel->weaponDepthHack = def->parms.weaponDepthHack;

	R_AxisToModelMatrix( def->parms.axis, def->parms.origin, vModel->modelMatrix );

	// Code Modification - Render Thread: the render snapshot, what the back end reads instead of the entityDef
	vModel->hModel = def->parms.hModel;
	// one frame of slack for a back end that runs behind the front end, one more as before, and the frames
	// com_uncapFPS drew since the last tic, in which nothing is updated
	vModel->animatedAge = 2 + R_Interp_FramesSinceTic();	// Code Modification - Uncapped Frame Rate
	const int sinceKept = tr.frameCount - def->keptPoseFrame;
	vModel->keptPose = sinceKept >= 0 && sinceKept <= vModel->animatedAge;
	vModel->entityIndex = def->index;
	vModel->xrayIndex = def->parms.xrayIndex;
	vModel->worldArea = def->worldArea;	// Code Modification - Light Reach
	vModel->charred = def->charred;	// Code Modification - Spreading Fire
	// Code Modification - Vertex Motion Vectors: a mesh from a file is never made anew, whatever its callback does
	vModel->callbackMesh = def->parms.callback != NULL && def->parms.hModel != NULL && !def->parms.hModel->IsReloadable();
	// Code Modification - Quake 4 Vulkan: Doom 3 game code never fills renderEntity_t::q4
	vModel->q4ShadowLODDistance = Com_IsQuake4() ? def->parms.q4.shadowLODDistance : 0.0f;
	vModel->q4SuppressLOD = Com_IsQuake4() && def->parms.q4.suppressLOD != 0;
	// End of Code Modification - Quake 4 Vulkan
	vModel->noShadow = def->parms.noShadow;
	// Code Modification - Glass Reflections: these can still be in the ray tracing world as shadow casters
	vModel->notMirrored = ( def->parms.allowSurfaceInViewID != 0 && def->parms.allowSurfaceInViewID != ONLY_IN_MIRRORS ) || ( tr.viewDef && def->parms.suppressSurfaceInViewID
		&& def->parms.suppressSurfaceInViewID == tr.viewDef->renderView.viewID && !r_vkGlassReflectPlayer.GetBool() );
	// End of Code Modification - Glass Reflections
	memcpy( vModel->shaderParms, def->parms.shaderParms, sizeof( vModel->shaderParms ) );
	vModel->origin = def->parms.origin;
	vModel->axis = def->parms.axis;
	vModel->referenceBounds = def->referenceBounds;
	// End of Code Modification - Render Thread

	// we may not have a viewDef if we are just creating shadows at entity creation time
	if ( tr.viewDef ) {
		myGlMultMatrix( vModel->modelMatrix, tr.viewDef->worldSpace.modelViewMatrix, vModel->modelViewMatrix );

		vModel->next = tr.viewDef->viewEntitys;
		tr.viewDef->viewEntitys = vModel;
	}

	def->viewEntity = vModel;

	return vModel;
}

/*
====================
R_TestPointInViewLight
====================
*/
static const float INSIDE_LIGHT_FRUSTUM_SLOP = 32;
// this needs to be greater than the dist from origin to corner of near clip plane
static bool R_TestPointInViewLight( const idVec3 &org, const idRenderLightLocal *light ) {
	int		i;
	idVec3	local;

	for ( i = 0 ; i < 6 ; i++ ) {
		float d = light->frustum[i].Distance( org );
		if ( d > INSIDE_LIGHT_FRUSTUM_SLOP ) {
			return false;
		}
	}

	return true;
}

/*
===================
R_PointInFrustum

Assumes positive sides face outward
===================
*/
static bool R_PointInFrustum( idVec3 &p, idPlane *planes, int numPlanes ) {
	for ( int i = 0 ; i < numPlanes ; i++ ) {
		float d = planes[i].Distance( p );
		if ( d > 0 ) {
			return false;
		}
	}
	return true;
}

// Code Modification - Lamp Sizes: Doom 3's lights are points and the levels don't say how big the lamp is that a light
// stands for, but its reach and its material tell: a light that fills a hall is a big fixture, a flashlight is a bulb of
// a few millimeters. Small lamps give the hard, long shadows, wide ones the soft ones. World units (about 2.5 cm).
// Code Modification - Light Reach
float VK_LampExtent( const viewLight_t *vLight );
idCVar r_vkLightAreas( "r_vkLightAreas", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: no shadow rays from walls and floors to lights whose light can't get into their part of the level through its doorways; 0 = every light in range is traced" );
// End of Code Modification - Light Reach

/*
====================
R_LampRadius
====================
*/
static float R_LampRadius( const renderLight_t &parms, const idMaterial *shader, bool flashlight ) {
	if ( parms.parallel ) {
		return 500.0f;		// 100000 units away: about the half degree of the sun
	}
	if ( flashlight ) {
		return 0.4f;
	}
	if ( !parms.pointLight ) {
		return 1.5f;		// spots
	}
	// Code Modification - Muzzle Flash Light: a flame the size of a fist, however far it shines
	if ( shader && !idStr::Icmp( shader->GetName(), "muzzleflash" ) ) {
		return 1.5f;
	}
	// End of Code Modification - Muzzle Flash Light
	const float reach = Min( parms.lightRadius[0], Min( parms.lightRadius[1], parms.lightRadius[2] ) );
	float radius = idMath::ClampFloat( 1.0f, 6.0f, reach * 0.016f );
	const char *name = shader ? shader->GetName() : "";
	static const char *wide[] = { "fluor", "tube", "strip", "panel", "long", "square", "biground", "fire", "flame" };
	for ( int i = 0; i < (int)( sizeof( wide ) / sizeof( wide[0] ) ); i++ ) {
		if ( idStr::FindText( name, wide[i], false ) >= 0 ) {
			return Min( radius * 1.6f + 1.0f, 10.0f );
		}
	}
	return radius;
}
// End of Code Modification - Lamp Sizes

/*
=============
R_SetLightDefViewLight

If the lightDef isn't already on the viewLight list, create
a viewLight and add it to the list with an empty scissor rect.
=============
*/
viewLight_t *R_SetLightDefViewLight( idRenderLightLocal *light ) {
	viewLight_t *vLight;

	if ( light->viewCount == tr.viewCount ) {
		return light->viewLight;
	}
	light->viewCount = tr.viewCount;

	// add to the view light chain
	vLight = (viewLight_t *)R_ClearedFrameAlloc( sizeof( *vLight ) );
	vLight->lightDef = light;

	// the scissorRect will be expanded as the light bounds is accepted into visible portal chains
	vLight->scissorRect.Clear();
	vLight->litRect.Clear();	// Code Modification - View Jobs

	vLight->viewInsideLight = R_TestPointInViewLight( tr.viewDef->renderView.vieworg, light );

	// see if the light center is in view, which will allow us to cull invisible shadows
	vLight->viewSeesGlobalLightOrigin = R_PointInFrustum( light->globalLightOrigin, tr.viewDef->frustum, 4 );

	// copy data used by backend
	vLight->globalLightOrigin = light->globalLightOrigin;
	vLight->lightProject[0] = light->lightProject[0];
	vLight->lightProject[1] = light->lightProject[1];
	vLight->lightProject[2] = light->lightProject[2];
	vLight->lightProject[3] = light->lightProject[3];
	vLight->fogPlane = light->frustum[5];
	vLight->frustumTris = light->frustumTris;
	vLight->falloffImage = light->falloffImage;
	vLight->lightShader = light->lightShader;
	vLight->shaderRegisters = NULL;		// allocated and evaluated in R_AddLightSurfaces
	// Code Modification - Render Thread: the render snapshot, what the back end reads instead of the lightDef
	vLight->noSpecular = light->parms.noSpecular;
	vLight->parallel = light->parms.parallel;
	vLight->q4NoDynamicShadows = Com_IsQuake4() && light->parms.q4.noDynamicShadows;	// Code Modification - Quake 4 Vulkan
	// End of Code Modification - Render Thread
	// Code Modification - Lamp Sizes
	vLight->flashlight = light->lightShader && idStr::FindText( light->lightShader->GetName(), "flashlight", false ) >= 0;
	vLight->held = light->parms.lightId >= 100 && light->parms.lightId < 100 + 32;	// LIGHTID_VIEW_MUZZLE_FLASH + client number
	vLight->lampRadius = R_LampRadius( light->parms, light->lightShader, vLight->flashlight );
	// End of Code Modification - Lamp Sizes
	vLight->fillShadows = R_IsShadowingFillLight( light );	// Code Modification - Fill Light Shadows
	// Code Modification - Turning Fans: ten units above the blades, a lamp of the usual size would leave no shadow of them on the floor
	vLight->shafts = light->shafts;
	if ( vLight->shafts > 0.0f ) {
		vLight->lampRadius = 0.3f;
	}
	// End of Code Modification - Turning Fans
	// Code Modification - Lamp Shapes: before the reach, a tube shines around more corners than a ball
	if ( !light->lampKnown ) {
		R_Lamps_Resolve( light );
	}
	vLight->lamp = light->lamp;
	// End of Code Modification - Lamp Shapes
	// Code Modification - Light Reach: once per light, and again when it moves or its lamp changes size
	if ( r_vkLightAreas.GetBool() && light->world ) {
		const float radius = VK_LampExtent( vLight );
		if ( light->reachRadius != radius ) {
			light->reachAreas = light->world->LightReachAreas( light, radius );
			light->reachRadius = radius;
		}
		vLight->reachAreas = light->reachAreas;
	}
	// End of Code Modification - Light Reach

	// link the view light
	vLight->next = tr.viewDef->viewLights;
	tr.viewDef->viewLights = vLight;

	light->viewLight = vLight;

	return vLight;
}

// Code Modification - Moving Lights
/*
====================
R_ChangedJustNow

	The game changes things 60 times a second, the frames between two tics count as well
====================
*/
static bool R_ChangedJustNow( int frameNum ) {
	return tr.frameCount - frameNum <= 2 + R_Interp_FramesSinceTic();
}
// End of Code Modification - Moving Lights

/*
=================
The interactions of a light

When a lightDef is determined to effect the view (contact the frustum and non-0 light), it will check to
make sure that it has interactions for all the entityDefs that it might possibly contact.

This does not guarantee that all possible interactions for this light are generated, only that
the ones that may effect the current view are generated. so it does need to be called every view.

This does not cause entityDefs to create dynamic models, all work is done on the referenceBounds.

All entities that have non-empty interactions with viewLights will
have viewEntities made for them and be put on the viewEntity list,
even if their surfaces aren't visible, because they may need to cast shadows.

Interactions are usually removed when a entityDef or lightDef is modified, unless the change
is known to not effect them, so there is no danger of getting a stale interaction, we just need to
check that needed ones are created.

An interaction can be at several levels:

Don't interact (but share an area) (numSurfaces = 0)
Entity reference bounds touches light frustum, but surfaces haven't been generated (numSurfaces = -1)
Shadow surfaces have been generated, but light surfaces have not.  The shadow surface may still be empty due to bounds being conservative.
Both shadow and light surfaces have been generated.  Either or both surfaces may still be empty due to conservative bounds.

=================
*/
// Code Modification - View Jobs: was one loop. Nearly all entities of a light's areas have been dealt with in an earlier
// frame, and looking that up in the interaction table for every light is most of the time this takes.
/*
=================
idRenderWorldLocal::CollectLightEntities

Leaves out the entities that CreateLightEntityInteraction() would do nothing for. The ones that are known to touch the
light but weren't in the view yet go into touched: once one light has brought them in, the other lights can skip them.
Returns false if an area's entity list is broken.
=================
*/
bool idRenderWorldLocal::CollectLightEntities( const idRenderLightLocal *ldef, idList<idRenderEntityLocal *> &entities, idList<idRenderEntityLocal *> &touched ) const {
	bool intact = true;
	for ( const areaReference_t *lref = ldef->references ; lref ; lref = lref->ownerNext ) {
		const portalArea_t *area = lref->area;

		// check all the models in this area
		// Code Modification - Area Reference Guard: Studio's first frames spun here forever (a cycle in the area's
		// entity list); a list can't hold more references than there are entity defs, so stop and say which
		int areaRefCount = 0;
		for ( const areaReference_t *eref = area->entityRefs.areaNext ; eref != &area->entityRefs ; eref = eref->areaNext ) {
			if ( ++areaRefCount > entityDefs.Num() + 1 ) {
				intact = false;
				break;
			}
			// End of Code Modification - Area Reference Guard
			idRenderEntityLocal *edef = eref->entity;
			if ( r_useInteractionTable.GetBool() && interactionTable ) {
				const idInteraction *inter = FindInteraction( ldef, edef );
				if ( inter ) {
					if ( !inter->IsEmpty() && edef->viewCount != tr.viewCount ) {
						touched.Append( edef );
					}
					continue;
				}
			}
			entities.Append( edef );
		}
	}
	return intact;
}

/*
=================
idRenderWorldLocal::CreateLightDefInteractions
=================
*/
void idRenderWorldLocal::CreateLightDefInteractions( idRenderLightLocal *ldef ) {
	static idList<idRenderEntityLocal *> entities( 1024 );
	static idList<idRenderEntityLocal *> touched( 1024 );
	entities.SetNum( 0, false );
	touched.SetNum( 0, false );
	if ( !CollectLightEntities( ldef, entities, touched ) ) {
		common->Warning( "CreateLightDefInteractions: the entity list of an area loops (light %d '%s'), skipping the rest of it",
			ldef->index, ldef->lightShader ? ldef->lightShader->GetName() : "" );
	}
	CreateLightEntityInteractions( ldef, entities, touched );
}

/*
=================
idRenderWorldLocal::CreateLightEntityInteractions

Main thread, takes what CollectLightEntities() found
=================
*/
void idRenderWorldLocal::CreateLightEntityInteractions( idRenderLightLocal *ldef, const idList<idRenderEntityLocal *> &entities, const idList<idRenderEntityLocal *> &touched ) {
	for ( int i = 0; i < entities.Num(); i++ ) {
		CreateLightEntityInteraction( ldef, entities[i] );
	}
	for ( int i = 0; i < touched.Num(); i++ ) {
		if ( touched[i]->viewCount != tr.viewCount ) {
			CreateLightEntityInteraction( ldef, touched[i] );
		}
	}
}

/*
=================
idRenderWorldLocal::CreateLightEntityInteraction
=================
*/
void idRenderWorldLocal::CreateLightEntityInteraction( idRenderLightLocal *ldef, idRenderEntityLocal *edef ) {
	idInteraction *inter;

	// if the entity isn't viewed
	if ( tr.viewDef && edef->viewCount != tr.viewCount ) {
		// if the light doesn't cast shadows, skip
		// Code Modification - Projectile Light Shadows: R_LightCastsShadows (was lightShader->LightCastsShadows())
		if ( !R_LightCastsShadows( ldef ) ) {
			return;
		}
		// if we are suppressing its shadow in this view, skip
		if ( !r_skipSuppress.GetBool() ) {
			if ( edef->parms.suppressShadowInViewID && edef->parms.suppressShadowInViewID == tr.viewDef->renderView.viewID ) {
				return;
			}
			if ( edef->parms.suppressShadowInLightID && edef->parms.suppressShadowInLightID == ldef->parms.lightId ) {
				return;
			}
		}
	}

	// some big outdoor meshes are flagged to not create any dynamic interactions
	// when the level designer knows that nearby moving lights shouldn't actually hit them
	if ( edef->parms.noDynamicInteractions && edef->world->generateAllInteractionsCalled ) {
		return;
	}

	// if any of the edef's interaction match this light, we don't
	// need to consider it.
	if ( r_useInteractionTable.GetBool() && this->interactionTable ) {
		// allocating these tables may take several megs on big maps, but it saves 3% to 5% of
		// the CPU time.  The table is updated at interaction::AllocAndLink() and interaction::UnlinkAndFree()
		inter = FindInteraction( ldef, edef );	// Code Modification - Growing Interaction Table: was an index into a full table
		if ( inter ) {
			// if this entity wasn't in view already, the scissor rect will be empty,
			// so it will only be used for shadow casting
			if ( !inter->IsEmpty() ) {
				R_SetEntityDefViewEntity( edef );
			}
			return;
		}
	} else {
		// scan the doubly linked lists, which may have several dozen entries

		// we could check either model refs or light refs for matches, but it is
		// assumed that there will be less lights in an area than models
		// so the entity chains should be somewhat shorter (they tend to be fairly close).
		// Code Modification - Area Reference Guard: same guard for the entity's interaction chain
		int chainCount = 0;
		for ( inter = edef->firstInteraction; inter != NULL; inter = inter->entityNext ) {
			if ( inter->lightDef == ldef ) {
				break;
			}
			if ( ++chainCount > lightDefs.Num() + 1 ) {
				static int chainWarnings = 0;
				if ( chainWarnings++ < 10 ) common->Warning( "CreateLightDefInteractions: the interaction chain of entity %d '%s' loops",
					edef->index, edef->parms.hModel ? edef->parms.hModel->Name() : "" );
				inter = NULL;
				break;
			}
		}
		if ( chainCount > lightDefs.Num() + 1 ) {
			return;	// don't link a new interaction into a broken chain
		}
		// End of Code Modification - Area Reference Guard

		// if we already have an interaction, we don't need to do anything
		if ( inter != NULL ) {
			// if this entity wasn't in view already, the scissor rect will be empty,
			// so it will only be used for shadow casting
			if ( !inter->IsEmpty() ) {
				R_SetEntityDefViewEntity( edef );
			}
			return;
		}
	}

	// do a check of the entity reference bounds against the light frustum,
	// trying to avoid creating a viewEntity if it hasn't been already
	float	modelMatrix[16];
	float	*m;

	if ( edef->viewCount == tr.viewCount ) {
		m = edef->viewEntity->modelMatrix;
	} else {
		R_AxisToModelMatrix( edef->parms.axis, edef->parms.origin, modelMatrix );
		m = modelMatrix;
	}
	const bool culled = R_CullLocalBox( edef->referenceBounds, m, 6, ldef->frustum );

	// Code Modification - Single Area Interactions: Studio's render world is one area with every entity and
	// light of a map and no interaction table, so the empty interactions kept for culled pairs made each
	// entity's chain as long as the light count: the chain scans above cost lights x entities x lights per
	// frame and the editor's first frame on delta1 never finished. Without a table, culled pairs get no
	// interaction and are culled again next time; maps loaded by the game (areas, table) are unchanged.
	if ( culled && !this->interactionTable ) {
		return;
	}
	// End of Code Modification - Single Area Interactions

	// Code Modification - Moving Lights: a move throws away everything the light had. The crane of Mars City
	// Underground carries eight lamps past 900 entities, and 98 of 100 pairs made here for them in each frame were
	// only a note that the two don't touch. Such a note pays off when both stay where they are.
	if ( culled && ( R_ChangedJustNow( ldef->lastMovedFrameNum ) || R_ChangedJustNow( edef->lastModifiedFrameNum ) ) ) {
		return;
	}
	// End of Code Modification - Moving Lights

	//
	// create a new interaction, but don't do any work other than bbox to frustum culling
	//
	inter = idInteraction::AllocAndLink( edef, ldef );

	if ( culled ) {
		inter->MakeEmpty();
		return;
	}

	// we will do a more precise per-surface check when we are checking the entity

	// if this entity wasn't in view already, the scissor rect will be empty,
	// so it will only be used for shadow casting
	R_SetEntityDefViewEntity( edef );
}
// End of Code Modification - View Jobs

//===============================================================================================================

/*
=================
R_LinkLightSurf
=================
*/
void R_LinkLightSurf( const drawSurf_t **link, const srfTriangles_t *tri, const viewEntity_t *space,
				   const idMaterial *shader, const idScreenRect &scissor ) {
	drawSurf_t		*drawSurf;

	if ( !space ) {
		space = &tr.viewDef->worldSpace;
	}

	drawSurf = (drawSurf_t *)R_FrameAlloc( sizeof( *drawSurf ) );

	drawSurf->geo = tri;
	drawSurf->space = space;
	drawSurf->material = shader;
	drawSurf->scissorRect = scissor;
	drawSurf->dsFlags = 0;
	drawSurf->particle_radius = 0.0f; // #3878

	if ( !shader ) {
		// shadows won't have a shader
		drawSurf->shaderRegisters = NULL;
	} else {
		// process the shader expressions for conditionals / color / texcoords
		const float *constRegs = shader->ConstantRegisters();
		if ( constRegs ) {
			// this shader has only constants for parameters
			drawSurf->shaderRegisters = constRegs;
		} else {
			// FIXME: share with the ambient surface?
			float *regs = (float *)R_FrameAlloc( shader->GetNumRegisters() * sizeof( float ) );
			drawSurf->shaderRegisters = regs;
			shader->EvaluateRegisters( regs, space->entityDef->parms.shaderParms, tr.viewDef, space->entityDef->parms.referenceSound );
		}
	}

	// actually link it in
	drawSurf->nextOnLight = *link;
	*link = drawSurf;
}

/*
======================
R_AddClipPointToRect

Adds a point in clip space to a rectangle on the screen, moved to the edge of the scissor if it is outside.
======================
*/
static void R_AddClipPointToRect( const idPlane &clip, idScreenRect &r ) {
	const viewDef_t *view = tr.viewDef;
	idVec3			ndc;

	R_TransformClipToDevice( clip, view, ndc );

	const float windowX = 0.5f * ( 1.0f + ndc[0] ) * ( view->viewport.x2 - view->viewport.x1 );
	const float windowY = 0.5f * ( 1.0f + ndc[1] ) * ( view->viewport.y2 - view->viewport.y1 );

	r.AddPoint( idMath::ClampFloat( view->scissor.x1, view->scissor.x2, windowX ),
				idMath::ClampFloat( view->scissor.y1, view->scissor.y2, windowY ) );
}

/*
======================
R_ClippedLightScissorRectangle
======================
*/
idScreenRect R_ClippedLightScissorRectangle( viewLight_t *vLight ) {
	int i, j;
	const idRenderLightLocal *light = vLight->lightDef;
	idScreenRect r;
	idFixedWinding w;

	r.Clear();

	for ( i = 0 ; i < 6 ; i++ ) {
		const idWinding *ow = light->frustumWindings[i];

		// projected lights may have one of the frustums degenerated
		if ( !ow ) {
			continue;
		}

		// the light frustum planes face out from the light,
		// so the planes that have the view origin on the negative
		// side will be the "back" faces of the light, which must have
		// some fragment inside the portalStack to be visible
		if ( light->frustum[i].Distance( tr.viewDef->renderView.vieworg ) >= 0 ) {
			continue;
		}

		w = *ow;

		// now check the winding against each of the frustum planes
		for ( j = 0; j < 5; j++ ) {
			if ( !w.ClipInPlace( -tr.viewDef->frustum[j] ) ) {
				break;
			}
		}

		// project these points to the screen and add to bounds
		for ( j = 0; j < w.GetNumPoints(); j++ ) {
			idPlane		eye, clip;

			R_TransformModelToClip( w[j].ToVec3(), tr.viewDef->worldSpace.modelViewMatrix, tr.viewDef->projectionMatrix, eye, clip );

			if ( clip[3] <= 0.01f ) {
				clip[3] = 0.01f;
			}

			R_AddClipPointToRect( clip, r );
		}
	}

	// add the fudge boundary
	r.Expand();

	return r;
}

/*
==================
R_CalcLightScissorRectangle

The light screen bounds will be used to crop the scissor rect during
stencil clears and interaction drawing
==================
*/
int	c_clippedLight, c_unclippedLight;

idScreenRect	R_CalcLightScissorRectangle( viewLight_t *vLight ) {
	idScreenRect	r;
	srfTriangles_t *tri;
	idPlane			eye, clip;

	if ( vLight->lightDef->parms.pointLight ) {
		idBounds bounds;
		idRenderLightLocal *lightDef = vLight->lightDef;
		tr.viewDef->viewFrustum.ProjectionBounds( idBox( lightDef->parms.origin, lightDef->parms.lightRadius, lightDef->parms.axis ), bounds );
		return R_ScreenRectFromViewFrustumBounds( bounds );
	}

	if ( r_useClippedLightScissors.GetInteger() == 2 ) {
		return R_ClippedLightScissorRectangle( vLight );
	}

	r.Clear();

	tri = vLight->lightDef->frustumTris;
	for ( int i = 0 ; i < tri->numVerts ; i++ ) {
		R_TransformModelToClip( tri->verts[i].xyz, tr.viewDef->worldSpace.modelViewMatrix,
			tr.viewDef->projectionMatrix, eye, clip );

		// if it is near clipped, clip the winding polygons to the view frustum
		if ( clip[3] <= 1 ) {
			c_clippedLight++;
			if ( r_useClippedLightScissors.GetInteger() ) {
				return R_ClippedLightScissorRectangle( vLight );
			} else {
				r.x1 = r.y1 = 0;
				r.x2 = ( tr.viewDef->viewport.x2 - tr.viewDef->viewport.x1 ) - 1;
				r.y2 = ( tr.viewDef->viewport.y2 - tr.viewDef->viewport.y1 ) - 1;
				return r;
			}
		}

		R_AddClipPointToRect( clip, r );
	}

	// add the fudge boundary
	r.Expand();

	c_unclippedLight++;

	return r;
}

// Code Modification - View Jobs
static idCVar r_jobsView( "r_jobsView", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"with com_jobs 1: find out on several threads what is in view and what each light touches, 0 = all on the main thread" );

/*
=================
R_ViewJobs
=================
*/
static bool R_ViewJobs( void ) {
	// the debug tools draw while they look
	return r_jobsView.GetBool() && jobSystem->IsMultithreaded() && r_useInteractionScissors.GetInteger() >= 0
		&& !r_showInteractionScissors.GetInteger() && !r_showInteractionFrustums.GetInteger();
}

typedef struct {
	const idRenderWorldLocal *		world;
	idRenderLightLocal *			light;
	idList<idRenderEntityLocal *>	entities;
	idList<idRenderEntityLocal *>	touched;
	bool							intact;
} lightWork_t;

/*
=================
R_CollectLightEntitiesJob
=================
*/
static void R_CollectLightEntitiesJob( void *data, int begin, int end ) {
	lightWork_t **work = (lightWork_t **)data;
	for ( int i = begin; i < end; i++ ) {
		work[i]->intact = work[i]->world->CollectLightEntities( work[i]->light, work[i]->entities, work[i]->touched );
	}
}

/*
=================
R_CreateViewInteractions

create interactions with all entities the lights may touch, and add viewEntities
that may cast shadows, even if they aren't directly visible.  Any real work
will be deferred until we walk through the viewEntities
=================
*/
static void R_CreateViewInteractions( void ) {
	idRenderWorldLocal *world = tr.viewDef->renderWorld;
	if ( !R_ViewJobs() ) {
		for ( viewLight_t *vLight = tr.viewDef->viewLights; vLight; vLight = vLight->next ) {
			world->CreateLightDefInteractions( vLight->lightDef );
		}
		return;
	}

	static idList<lightWork_t *> work( 256 );	// kept, so that the lists don't grow again in every frame
	int numLights = 0;
	for ( viewLight_t *vLight = tr.viewDef->viewLights; vLight; vLight = vLight->next ) {
		if ( numLights == work.Num() ) {
			work.Append( new lightWork_t );
			work[numLights]->entities.SetGranularity( 256 );
			work[numLights]->touched.SetGranularity( 256 );
		}
		work[numLights]->world = world;
		work[numLights]->light = vLight->lightDef;
		work[numLights]->entities.SetNum( 0, false );
		work[numLights]->touched.SetNum( 0, false );
		numLights++;
	}
	jobSystem->ParallelFor( "view lights", R_CollectLightEntitiesJob, work.Ptr(), numLights, 4 );

	// one after the other: an entity that one light brings into the view is there for the lights after it
	for ( int i = 0; i < numLights; i++ ) {
		if ( !work[i]->intact ) {
			common->Warning( "R_CreateViewInteractions: the entity list of an area loops (light %d), skipping the rest of it", work[i]->light->index );
		}
		world->CreateLightEntityInteractions( work[i]->light, work[i]->entities, work[i]->touched );
	}
}
// End of Code Modification - View Jobs

/*
=================
R_AddLightSurfaces

Calc the light shader values, removing any light from the viewLight list
if it is determined to not have any visible effect due to being flashed off or turned off.

Adds entities to the viewEntity list if they are needed for shadow casting.

Add any precomputed shadow volumes.

Removes lights from the viewLights list if they are completely
turned off, or completely off screen.

Create any new interactions needed between the viewLights
and the viewEntitys due to game movement
=================
*/
void R_AddLightSurfaces( void ) {
	viewLight_t		*vLight;
	idRenderLightLocal *light;
	viewLight_t		**ptr;

	// go through each visible light, possibly removing some from the list
	ptr = &tr.viewDef->viewLights;
	while ( *ptr ) {
		vLight = *ptr;
		light = vLight->lightDef;

		const idMaterial	*lightShader = light->lightShader;
		if ( !lightShader ) {
			common->Error( "R_AddLightSurfaces: NULL lightShader" );
		}

		// see if we are suppressing the light in this view
		if ( !r_skipSuppress.GetBool() ) {
			if ( light->parms.suppressLightInViewID
			&& light->parms.suppressLightInViewID == tr.viewDef->renderView.viewID ) {
				*ptr = vLight->next;
				light->viewCount = -1;
				continue;
			}
			if ( light->parms.allowLightInViewID
			&& light->parms.allowLightInViewID != tr.viewDef->renderView.viewID
			&& !( light->parms.allowLightInViewID == ONLY_IN_MIRRORS && tr.viewDef->isMirror ) ) {	// Code Modification - Horror Director
				*ptr = vLight->next;
				light->viewCount = -1;
				continue;
			}
		}

		// evaluate the light shader registers
		float *lightRegs =(float *)R_FrameAlloc( lightShader->GetNumRegisters() * sizeof( float ) );
		vLight->shaderRegisters = lightRegs;
		lightShader->EvaluateRegisters( lightRegs, light->parms.shaderParms, tr.viewDef, light->parms.referenceSound );

		// if this is a purely additive light and no stage in the light shader evaluates
		// to a positive light value, we can completely skip the light
		if ( !lightShader->IsFogLight() && !lightShader->IsBlendLight() ) {
			int lightStageNum;
			for ( lightStageNum = 0 ; lightStageNum < lightShader->GetNumStages() ; lightStageNum++ ) {
				const shaderStage_t	*lightStage = lightShader->GetStage( lightStageNum );

				// ignore stages that fail the condition
				if ( !lightRegs[ lightStage->conditionRegister ] ) {
					continue;
				}

				const int *registers = lightStage->color.registers;

				// snap tiny values to zero to avoid lights showing up with the wrong color
				if ( lightRegs[ registers[0] ] < 0.001f ) {
					lightRegs[ registers[0] ] = 0.0f;
				}
				if ( lightRegs[ registers[1] ] < 0.001f ) {
					lightRegs[ registers[1] ] = 0.0f;
				}
				if ( lightRegs[ registers[2] ] < 0.001f ) {
					lightRegs[ registers[2] ] = 0.0f;
				}

				if ( lightRegs[ registers[0] ] > 0.0f ||
						lightRegs[ registers[1] ] > 0.0f ||
							lightRegs[ registers[2] ] > 0.0f ) {
					break;
				}
			}
			if ( lightStageNum == lightShader->GetNumStages() ) {
				// we went through all the stages and didn't find one that adds anything
				// remove the light from the viewLights list, and change its frame marker
				// so interaction generation doesn't think the light is visible and
				// create a shadow for it
				*ptr = vLight->next;
				light->viewCount = -1;
				continue;
			}
		}

		if ( r_useLightScissors.GetBool() ) {
			// calculate the screen area covered by the light frustum
			// which will be used to crop the stencil cull
			idScreenRect scissorRect = R_CalcLightScissorRectangle( vLight );
			// intersect with the portal crossing scissor rectangle
			vLight->scissorRect.Intersect( scissorRect );

			if ( r_showLightScissors.GetBool() ) {
				R_ShowColoredScreenRect( vLight->scissorRect, light->index );
			}
		}


		// this one stays on the list
		ptr = &vLight->next;

		// if we are doing a soft-shadow novelty test, regenerate the light with
		// a random offset every time
		if ( r_lightSourceRadius.GetFloat() != 0.0f ) {
			for ( int i = 0 ; i < 3 ; i++ ) {
				light->globalLightOrigin[i] += r_lightSourceRadius.GetFloat() * ( -1 + 2 * (rand()&0xfff)/(float)0xfff );
			}
		}

		// create interactions with all entities the light may touch, and add viewEntities
		// that may cast shadows, even if they aren't directly visible.  Any real work
		// will be deferred until we walk through the viewEntities
		// Code Modification - View Jobs: after this loop, on several threads (was CreateLightDefInteractions)
		tr.pc.c_viewLights++;

		// fog lights will need to draw the light frustum triangles, so make sure they
		// are in the vertex cache
		if ( lightShader->IsFogLight() ) {
			if ( !light->frustumTris->ambientCache ) {
				if ( !R_CreateAmbientCache( light->frustumTris, false ) ) {
					// skip if we are out of vertex memory
					continue;
				}
			}
			// touch the surface so it won't get purged
			vertexCache.Touch( light->frustumTris->ambientCache );
		}

		// Code Modification - Vulkan Renderer: the prelight (optimized) shadow volumes of the static
		// world are no longer drawn; shadows are ray traced against the original surfaces.
		// End of Code Modification - Vulkan Renderer
	}

	R_CreateViewInteractions();	// Code Modification - View Jobs
}

//===============================================================================================================

/*
==================
R_IssueEntityDefCallback
==================
*/
bool R_IssueEntityDefCallback( idRenderEntityLocal *def ) {
	bool update;
	idBounds	oldBounds;
	const bool checkBounds = r_checkBounds.GetBool();

	if ( checkBounds ) {
		oldBounds = def->referenceBounds;
	}

	def->archived = false;		// will need to be written to the demo file
	tr.pc.c_entityDefCallbacks++;
	if ( tr.viewDef ) {
		update = def->parms.callback( &def->parms, &tr.viewDef->renderView );
	} else {
		update = def->parms.callback( &def->parms, NULL );
	}

	if ( !def->parms.hModel ) {
		common->Error( "R_IssueEntityDefCallback: dynamic entity callback didn't set model" );
		return false;
	}

	if ( checkBounds ) {
		if (	oldBounds[0][0] > def->referenceBounds[0][0] + CHECK_BOUNDS_EPSILON ||
				oldBounds[0][1] > def->referenceBounds[0][1] + CHECK_BOUNDS_EPSILON ||
				oldBounds[0][2] > def->referenceBounds[0][2] + CHECK_BOUNDS_EPSILON ||
				oldBounds[1][0] < def->referenceBounds[1][0] - CHECK_BOUNDS_EPSILON ||
				oldBounds[1][1] < def->referenceBounds[1][1] - CHECK_BOUNDS_EPSILON ||
				oldBounds[1][2] < def->referenceBounds[1][2] - CHECK_BOUNDS_EPSILON ) {
			common->Printf( "entity %i callback extended reference bounds\n", def->index );
		}
	}

	return update;
}

// Code Modification - Parallel Monsters
static idList<idRenderEntityLocal *> preparedModels;		// their snapshots wait for the skinning batch

/*
====================
R_FinishDynamicModel

	moved out of R_EntityDefDynamicModel() unchanged, it reads the skinned vertexes
====================
*/
static void R_FinishDynamicModel( idRenderEntityLocal *def ) {
	// add any overlays to the snapshot of the dynamic model
	if ( def->overlay && !r_skipOverlays.GetBool() ) {
		def->overlay->AddOverlaySurfacesToModel( def->cachedDynamicModel );
	} else {
		idRenderModelOverlay::RemoveOverlaySurfacesFromModel( def->cachedDynamicModel );
	}

	if ( r_checkBounds.GetBool() ) {
		idBounds b = def->cachedDynamicModel->Bounds();
		if (	b[0][0] < def->referenceBounds[0][0] - CHECK_BOUNDS_EPSILON ||
				b[0][1] < def->referenceBounds[0][1] - CHECK_BOUNDS_EPSILON ||
				b[0][2] < def->referenceBounds[0][2] - CHECK_BOUNDS_EPSILON ||
				b[1][0] > def->referenceBounds[1][0] + CHECK_BOUNDS_EPSILON ||
				b[1][1] > def->referenceBounds[1][1] + CHECK_BOUNDS_EPSILON ||
				b[1][2] > def->referenceBounds[1][2] + CHECK_BOUNDS_EPSILON ) {
			common->Printf( "entity %i dynamic model exceeded reference bounds\n", def->index );
		}
	}
}
// End of Code Modification - Parallel Monsters

/*
===================
R_EntityDefDynamicModel

Issues a deferred entity callback if necessary.
If the model isn't dynamic, it returns the original.
Returns the cached dynamic model if present, otherwise creates
it and any necessary overlays
===================
*/
// Code Modification - Monster Crowds: a monster that is small on screen, or only casts a shadow into the view, gets a new
// pose 60, 30, 20 or 15 times a second instead of in every frame. In between it moves with its old pose, which saves
// blending its animations, posing its vertexes and refitting its ray tracing data. The turns are spread by entity number.
// Heads and guns are entities of their own that follow the joints in every frame, so the steps start at sizes where the
// body lags behind them by about a pixel at 1080p.
idCVar r_monsterUpdateLod( "r_monsterUpdateLod", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distant monsters get a new pose less often: 0 = every monster in every frame, 1 = default, higher = starts closer to the player", 0.0f, 4.0f );

// In a crowd the size alone doesn't help, most of them stand close by. The largest ones on screen keep every frame, the
// next ones share the time of the rest, so that 60 monsters cost about as many poses and refits as 30.
idCVar r_monsterFullRate( "r_monsterFullRate", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"with r_monsterUpdateLod: this many monsters, the largest on screen, move in every frame, as many again 30 times a second and the others 20 times; 0 = no limit", 0, 200 );

/*
====================
R_PoseSize
====================
*/
static float R_PoseSize( const idRenderEntityLocal *def ) {
	const float distance = Max( 1.0f, ( def->parms.origin - tr.viewDef->renderView.vieworg ).Length() );
	return def->referenceBounds.GetRadius() * tr.viewDef->projectionMatrix[5] / ( distance * r_monsterUpdateLod.GetFloat() );
}

/*
====================
R_ComparePoseSizes
====================
*/
static int R_ComparePoseSizes( const float *a, const float *b ) {
	return *a > *b ? -1 : ( *a < *b ? 1 : 0 );
}

/*
====================
R_CrowdSizes

	how large a monster of this view must be for the full and the half rate
====================
*/
static void R_CrowdSizes( float &fullRate, float &halfRate ) {
	static int viewCount = -1;
	static float full = 0.0f, half = 0.0f;
	static idList<float> sizes;
	if ( viewCount != tr.viewCount ) {
		viewCount = tr.viewCount;
		full = half = 0.0f;
		const int limit = r_monsterFullRate.GetInteger();
		sizes.SetNum( 0, false );
		for ( const viewEntity_t *vEntity = tr.viewDef->viewEntitys; limit > 0 && vEntity; vEntity = vEntity->next ) {
			const idRenderEntityLocal *def = vEntity->entityDef;
			if ( def && def->parms.joints && !def->parms.weaponDepthHack && !vEntity->scissorRect.IsEmpty() ) {
				sizes.Append( R_PoseSize( def ) );
			}
		}
		if ( sizes.Num() > limit ) {
			sizes.Sort( R_ComparePoseSizes );
			full = sizes[limit - 1];
			half = sizes[Min( limit * 2, sizes.Num() ) - 1];
		}
	}
	fullRate = full;
	halfRate = half;
}

/*
====================
R_PoseInterval

	ms between two poses, 0 = every frame
====================
*/
static int R_PoseInterval( const idRenderEntityLocal *def ) {
	const renderEntity_t &parms = def->parms;
	if ( r_monsterUpdateLod.GetFloat() <= 0.0f || !tr.viewDef || !parms.joints || !parms.hModel || parms.hModel->IsDynamicModel() != DM_CACHED
		|| parms.weaponDepthHack || parms.modelDepthHack != 0.0f || parms.timeGroup || parms.xrayIndex || parms.forceUpdate
		|| parms.allowSurfaceInViewID || def->viewCount != tr.viewCount || !def->viewEntity || session->readDemo || session->writeDemo ) {
		return 0;
	}
	// height on screen, 1 = all of it
	const float size = R_PoseSize( def );
	if ( def->viewEntity->scissorRect.IsEmpty() ) {
		return size > 0.4f ? 33 : 66;
	}
	const int interval = size > 0.3f ? 0 : ( size > 0.1f ? 16 : ( size > 0.06f ? 33 : ( size > 0.03f ? 50 : 66 ) ) );
	float fullRate, halfRate;
	R_CrowdSizes( fullRate, halfRate );
	return Max( interval, size >= fullRate ? 0 : ( size >= halfRate ? 33 : 50 ) );
}

/*
====================
R_KeepsDistantPose
====================
*/
static bool R_KeepsDistantPose( idRenderEntityLocal *def ) {
	const int interval = R_PoseInterval( def );
	const int slice = interval > 0 ? ( tr.viewDef->renderView.time + def->index * 7 ) / interval : 0;
	const renderEntity_t &parms = def->parms;
	if ( interval > 0 && def->cachedDynamicModel && def->poseSlice == slice && def->poseInterval == interval && def->poseSliceModel == parms.hModel
		&& def->poseSliceSkin == parms.customSkin && def->poseSliceShader == parms.customShader && def->poseSliceOverlay == def->overlay ) {
		def->dynamicModel = def->cachedDynamicModel;
		def->keptPoseFrame = tr.frameCount;
		def->poseKept = true;
		def->viewEntity->keptPose = true;	// its vertex blocks are older than those of the others
		return true;
	}
	// the game may have blended the joints for this tic already, then its callback has nothing new to tell
	if ( def->poseKept ) {
		def->poseKept = false;
		R_RenderThread_Sync();		// the back end may still draw it
		R_ClearEntityDefDynamicModel( def );
	}
	def->poseSlice = slice;
	def->poseInterval = interval;
	def->poseSliceModel = parms.hModel;
	def->poseSliceSkin = parms.customSkin;
	def->poseSliceShader = parms.customShader;
	def->poseSliceOverlay = def->overlay;
	return false;
}
// End of Code Modification - Monster Crowds

// Code Modification - Double Free Guard
/*
====================
R_ClearStaleInteractions

	The callbacks of glass, cloth and smoke throw the surfaces of their model away and
	make new ones. What the lights had made for the old surfaces must go with them.
====================
*/
static void R_ClearStaleInteractions( idRenderEntityLocal *def, const idRenderModel *model ) {
	for ( idInteraction *inter = def->firstInteraction; inter != NULL && !inter->IsEmpty(); inter = inter->entityNext ) {
		for ( int i = 0; i < inter->numSurfaces; i++ ) {
			const srfTriangles_t *tri = inter->surfaces[i].ambientTris;
			if ( tri && ( i >= model->NumSurfaces() || model->Surface( i )->geometry != tri ) ) {
				inter->FreeSurfaces();
				break;
			}
		}
	}
}
// End of Code Modification - Double Free Guard

static idRenderModel *R_BuildDynamicModel( idRenderEntityLocal *def, bool deferSkinning ) {	// Code Modification - Parallel Monsters
	bool callbackUpdate;

	// Code Modification - Monster Crowds
	if ( R_KeepsDistantPose( def ) ) {
		return def->dynamicModel;
	}
	// End of Code Modification - Monster Crowds

	// allow deferred entities to construct themselves
	if ( def->parms.callback ) {
		callbackUpdate = R_IssueEntityDefCallback( def );
	} else {
		callbackUpdate = false;
	}

	// Code Modification - Uncapped Frame Rate: the pose between two tics while a scene is drawn
	renderEntity_t interpCopy;
	const renderEntity_t *poseParms = R_Interp_Pose( def, interpCopy );
	// End of Code Modification - Uncapped Frame Rate

	idRenderModel *model = def->parms.hModel;

	if ( !model ) {
		common->Error( "R_EntityDefDynamicModel: NULL model" );
	}

	if ( model->IsDynamicModel() == DM_STATIC ) {
		// Code Modification - Double Free Guard
		if ( def->parms.callback ) {
			R_ClearStaleInteractions( def, model );
		}
		// End of Code Modification - Double Free Guard
		def->dynamicModel = NULL;
		def->dynamicModelFrameCount = 0;
		return model;
	}

	// continously animating models (particle systems, etc) will have their snapshot updated every single view
	if ( callbackUpdate || ( model->IsDynamicModel() == DM_CONTINUOUS && def->dynamicModelFrameCount != tr.frameCount ) ) {
		// Code Modification - Render Thread: game code (model traces) can get here while the back end of the
		// previous frame draws this same snapshot; it is rebuilt in place, so the back end finishes first
		R_RenderThread_Sync();
		// End of Code Modification - Render Thread
		R_ClearEntityDefDynamicModel( def );
	}

	// Code Modification - Real Hair: the hair comes and goes with the distance and with r_hair, also on a body that lies still
	if ( R_Hair_Update( def ) && def->dynamicModel ) {
		R_RenderThread_Sync();
		R_ClearEntityDefDynamicModel( def );
	}
	// End of Code Modification - Real Hair
	// Code Modification - Strand Hair: the same for single strands, which also swing on while the body itself keeps still
	if ( R_Strands_Update( def ) && def->dynamicModel ) {
		R_RenderThread_Sync();
		R_ClearEntityDefDynamicModel( def );
	}
	// End of Code Modification - Strand Hair

	// if we don't have a snapshot of the dynamic model, generate it now
	if ( !def->dynamicModel ) {
		// Code Modification - Render Thread: see above, the cached snapshot is reused in place
		R_RenderThread_Sync();
		// End of Code Modification - Render Thread

		// instantiate the snapshot of the dynamic model, possibly reusing memory from the cached snapshot
		R_MD5_QueueSkinning( deferSkinning );		// Code Modification - Parallel Monsters
		R_MD5_AllowGpuPoses( true );				// Code Modification - GPU Skinning
		R_Hair_Show( def->hairShown );				// Code Modification - Real Hair
		R_Strands_Show( def );						// Code Modification - Strand Hair
		def->cachedDynamicModel = model->InstantiateDynamicModel( poseParms, tr.viewDef, def->cachedDynamicModel );	// Code Modification - Uncapped Frame Rate
		R_MD5_AllowGpuPoses( false );				// Code Modification - GPU Skinning
		R_Hair_Show( true );						// Code Modification - Real Hair
		R_Strands_Show( NULL );						// Code Modification - Strand Hair
		R_MD5_QueueSkinning( false );				// Code Modification - Parallel Monsters

		if ( def->cachedDynamicModel ) {

			// Code Modification - Parallel Monsters: a queued snapshot has no vertexes yet, R_PrepareAnimatedModels() does
			// this part after the batch
			if ( deferSkinning ) {
				preparedModels.Append( def );
			} else {
				R_FinishDynamicModel( def );
			}
			// End of Code Modification - Parallel Monsters
		}

		def->dynamicModel = def->cachedDynamicModel;
		def->dynamicModelFrameCount = tr.frameCount;
	}

	// set model depth hack value
	if ( def->dynamicModel && model->DepthHack() != 0.0f && tr.viewDef ) {
		idPlane eye, clip;
		idVec3 ndc;
		R_TransformModelToClip( def->parms.origin, tr.viewDef->worldSpace.modelViewMatrix, tr.viewDef->projectionMatrix, eye, clip );
		R_TransformClipToDevice( clip, tr.viewDef, ndc );
		def->parms.modelDepthHack = model->DepthHack() * ( 1.0f - ndc.z );
	}

	// FIXME: if any of the surfaces have deforms, create a frame-temporary model with references to the
	// undeformed surfaces.  This would allow deforms to be light interacting.

	return def->dynamicModel;
}

// Code Modification - Parallel Monsters
idCVar r_jobsMonsters( "r_jobsMonsters", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"with com_jobs 1: skin all animated models of a view in one parallel batch before the surfaces are added, "
	"0 = one model after the other" );

/*
====================
R_EntityDefDynamicModel
====================
*/
idRenderModel *R_EntityDefDynamicModel( idRenderEntityLocal *def ) {
	// asking the callback again could throw the prepared snapshot away
	if ( tr.viewDef && def->preparedViewCount == tr.viewCount && def->dynamicModel ) {
		return def->dynamicModel;
	}
	return R_BuildDynamicModel( def, false );
}

/*
====================
R_PrepareAnimatedModels

	Skins every animated model that is on screen, in parallel, before R_AddModelSurfaces() walks the entities.
	The callbacks (the game's joint blending) and the allocations stay on the main thread, in the same order.
====================
*/
static void R_PrepareAnimatedModels( void ) {
	if ( !r_jobsMonsters.GetBool() || !jobSystem->IsMultithreaded() ) {
		return;
	}
	preparedModels.SetNum( 0, false );
	R_MD5_BeginSkinBatch();
	for ( viewEntity_t *vEntity = tr.viewDef->viewEntitys; vEntity; vEntity = vEntity->next ) {
		idRenderEntityLocal *def = vEntity->entityDef;
		// plain MD5 monsters only: other models depend on the view or the time group's clock
		if ( !def->parms.joints || !def->parms.hModel || def->parms.timeGroup || def->parms.xrayIndex
			|| def->parms.hModel->IsDynamicModel() != DM_CACHED || vEntity->scissorRect.IsEmpty() ) {
			continue;
		}
		game->SelectTimeGroup( def->parms.timeGroup );
		R_BuildDynamicModel( def, true );
		def->preparedViewCount = tr.viewCount;
	}
	R_MD5_EndSkinBatch();
	for ( int i = 0; i < preparedModels.Num(); i++ ) {
		R_FinishDynamicModel( preparedModels[i] );
	}
}
// End of Code Modification - Parallel Monsters

/*
=================
R_AddDrawSurf
=================
*/
void R_AddDrawSurf( const srfTriangles_t *tri, const viewEntity_t *space, const renderEntity_t *renderEntity,
					const idMaterial *shader, const idScreenRect &scissor, const float soft_particle_radius )
{
	drawSurf_t		*drawSurf;
	const float		*shaderParms;
	static float	refRegs[MAX_EXPRESSION_REGISTERS];	// don't put on stack, or VC++ will do a page touch
	float			generatedShaderParms[MAX_ENTITY_SHADER_PARMS];

	drawSurf = (drawSurf_t *)R_FrameAlloc( sizeof( *drawSurf ) );
	drawSurf->geo = tri;
	drawSurf->space = space;
	drawSurf->material = shader;
	drawSurf->scissorRect = scissor;
	drawSurf->sort = shader->GetSort() + tr.sortOffset;

	if ( soft_particle_radius != -1.0f )	// #3878
	{
		drawSurf->dsFlags = DSF_SOFT_PARTICLE;
		drawSurf->particle_radius = soft_particle_radius;
	}
	else
	{
		drawSurf->dsFlags = 0;
		drawSurf->particle_radius = 0.0f;
	}

	// bumping this offset each time causes surfaces with equal sort orders to still
	// deterministically draw in the order they are added
	tr.sortOffset += 0.000001f;

	// if it doesn't fit, resize the list
	if ( tr.viewDef->numDrawSurfs == tr.viewDef->maxDrawSurfs ) {
		drawSurf_t	**old = tr.viewDef->drawSurfs;
		int			count;

		if ( tr.viewDef->maxDrawSurfs == 0 ) {
			tr.viewDef->maxDrawSurfs = INITIAL_DRAWSURFS;
			count = 0;
		} else {
			count = tr.viewDef->maxDrawSurfs * sizeof( tr.viewDef->drawSurfs[0] );
			tr.viewDef->maxDrawSurfs *= 2;
		}
		tr.viewDef->drawSurfs = (drawSurf_t **)R_FrameAlloc( tr.viewDef->maxDrawSurfs * sizeof( tr.viewDef->drawSurfs[0] ) );
		if(count > 0)
			memcpy( tr.viewDef->drawSurfs, old, count );
	}
	tr.viewDef->drawSurfs[tr.viewDef->numDrawSurfs] = drawSurf;
	tr.viewDef->numDrawSurfs++;

	// process the shader expressions for conditionals / color / texcoords
	const float	*constRegs = shader->ConstantRegisters();
	if ( constRegs ) {
		// shader only uses constant values
		drawSurf->shaderRegisters = constRegs;
	} else {
		float *regs = (float *)R_FrameAlloc( shader->GetNumRegisters() * sizeof( float ) );
		drawSurf->shaderRegisters = regs;

		// a reference shader will take the calculated stage color value from another shader
		// and use that for the parm0-parm3 of the current shader, which allows a stage of
		// a light model and light flares to pick up different flashing tables from
		// different light shaders
		if ( renderEntity->referenceShader ) {
			// evaluate the reference shader to find our shader parms
			const shaderStage_t *pStage;

			renderEntity->referenceShader->EvaluateRegisters( refRegs, renderEntity->shaderParms, tr.viewDef, renderEntity->referenceSound );
			pStage = renderEntity->referenceShader->GetStage(0);

			memcpy( generatedShaderParms, renderEntity->shaderParms, sizeof( generatedShaderParms ) );
			generatedShaderParms[0] = refRegs[ pStage->color.registers[0] ];
			generatedShaderParms[1] = refRegs[ pStage->color.registers[1] ];
			generatedShaderParms[2] = refRegs[ pStage->color.registers[2] ];

			shaderParms = generatedShaderParms;
		} else {
			// evaluate with the entityDef's shader parms
			shaderParms = renderEntity->shaderParms;
		}

		float oldFloatTime = 0.0f;
		int oldTime = 0;

		if ( space->entityDef && space->entityDef->parms.timeGroup ) {
			oldFloatTime = tr.viewDef->floatTime;
			oldTime = tr.viewDef->renderView.time;

			tr.viewDef->floatTime = game->GetTimeGroupTime( space->entityDef->parms.timeGroup ) * 0.001;
			tr.viewDef->renderView.time = game->GetTimeGroupTime( space->entityDef->parms.timeGroup );
		}

		shader->EvaluateRegisters( regs, shaderParms, tr.viewDef, renderEntity->referenceSound );

		if ( space->entityDef && space->entityDef->parms.timeGroup ) {
			tr.viewDef->floatTime = oldFloatTime;
			tr.viewDef->renderView.time = oldTime;
		}
	}

	// check for deformations
	R_DeformDrawSurf( drawSurf );

	// skybox surfaces need a dynamic texgen
	switch( shader->Texgen() ) {
		case TG_SKYBOX_CUBE:
			R_SkyboxTexGen( drawSurf, tr.viewDef->renderView.vieworg );
			break;
		case TG_WOBBLESKY_CUBE:
			R_WobbleskyTexGen( drawSurf, tr.viewDef->renderView.vieworg );
			break;
	}

	// check for gui surfaces
	idUserInterface	*gui = NULL;

	if ( !space->entityDef ) {
		gui = shader->GlobalGui();
	} else {
		int guiNum = shader->GetEntityGui() - 1;
		if ( guiNum >= 0 && guiNum < MAX_RENDERENTITY_GUI ) {
			gui = renderEntity->gui[ guiNum ];
		}
		if ( gui == NULL ) {
			gui = shader->GlobalGui();
		}
	}

	if ( gui ) {
		// force guis on the fast time
		float oldFloatTime;
		int oldTime;

		oldFloatTime = tr.viewDef->floatTime;
		oldTime = tr.viewDef->renderView.time;

		tr.viewDef->floatTime = game->GetTimeGroupTime( 1 ) * 0.001;
		tr.viewDef->renderView.time = game->GetTimeGroupTime( 1 );

		idBounds ndcBounds;

		if ( !R_PreciseCullSurface( drawSurf, ndcBounds ) ) {
			R_RenderGuiSurf( gui, drawSurf );
		}

		tr.viewDef->floatTime = oldFloatTime;
		tr.viewDef->renderView.time = oldTime;
	}

	// we can't add subviews at this point, because that would
	// increment tr.viewCount, messing up the rest of the surface
	// adds for this view
}

/*
===============
R_AddAmbientDrawsurfs

Adds surfaces for the given viewEntity
Walks through the viewEntitys list and creates drawSurf_t for each surface of
each viewEntity that has a non-empty scissorRect
===============
*/
static void R_AddAmbientDrawsurfs( viewEntity_t *vEntity ) {
	int					i, total;
	idRenderEntityLocal	*def;
	srfTriangles_t		*tri;
	idRenderModel		*model;
	const idMaterial	*shader;

	def = vEntity->entityDef;

	if ( def->dynamicModel ) {
		model = def->dynamicModel;
	} else {
		model = def->parms.hModel;
	}

	// add all the surfaces
	total = model->NumSurfaces();
	for ( i = 0 ; i < total ; i++ ) {
		const modelSurface_t	*surf = model->Surface( i );

		// for debugging, only show a single surface at a time
		if ( r_singleSurface.GetInteger() >= 0 && i != r_singleSurface.GetInteger() ) {
			continue;
		}

		// Code Modification - Game Profiles: Quake 4 hides model surfaces by index (e.g. gibbed body parts).
		// Static models only: an MD5 drops hidden meshes when it is instantiated, because its dynamic
		// surface order is not the mesh order the mask uses.
		if ( i < 32 && !def->dynamicModel && ( def->parms.q4.suppressSurfaceMask & ( 1 << i ) ) && Com_IsQuake4() ) {
			continue;
		}
		// End of Code Modification - Game Profiles

		tri = surf->geometry;
		if ( !tri ) {
			continue;
		}
		if ( !tri->numIndexes ) {
			continue;
		}
		shader = surf->shader;
		shader = R_RemapShaderBySkin( shader, def->parms.customSkin, def->parms.customShader );

		R_GlobalShaderOverride( &shader );

		if ( !shader ) {
			continue;
		}
		if ( !shader->IsDrawn() ) {
			continue;
		}

		// debugging tool to make sure we are have the correct pre-calculated bounds
		if ( r_checkBounds.GetBool() ) {
			int j, k;
			for ( j = 0 ; j < tri->numVerts ; j++ ) {
				for ( k = 0 ; k < 3 ; k++ ) {
					if ( tri->verts[j].xyz[k] > tri->bounds[1][k] + CHECK_BOUNDS_EPSILON
						|| tri->verts[j].xyz[k] < tri->bounds[0][k] - CHECK_BOUNDS_EPSILON ) {
						common->Printf( "bad tri->bounds on %s:%s\n", def->parms.hModel->Name(), shader->GetName() );
						break;
					}
					if ( tri->verts[j].xyz[k] > def->referenceBounds[1][k] + CHECK_BOUNDS_EPSILON
						|| tri->verts[j].xyz[k] < def->referenceBounds[0][k] - CHECK_BOUNDS_EPSILON ) {
						common->Printf( "bad referenceBounds on %s:%s\n", def->parms.hModel->Name(), shader->GetName() );
						break;
					}
				}
				if ( k != 3 ) {
					break;
				}
			}
		}

		if ( !R_CullLocalBox( tri->bounds, vEntity->modelMatrix, 5, tr.viewDef->frustum ) ) {

			def->visibleCount = tr.viewCount;

			// make sure we have an ambient cache
			if ( !R_CreateAmbientCache( tri, shader->ReceivesLighting() ) ) {
				// don't add anything if the vertex cache was too full to give us an ambient cache
				return;
			}
			// touch it so it won't get purged
			vertexCache.Touch( tri->ambientCache );

			// Soft Particles -- SteveL #3878
			float particle_radius = -1.0f;		// Default = disallow softening, but allow modelDepthHack if specified in the decl.
			if ( r_useSoftParticles.GetBool() && r_enableDepthCapture.GetInteger() != 0
				&& !shader->ReceivesLighting()          // don't soften surfaces that are meant to be solid
				&& tr.viewDef->renderView.viewID >= 0 ) // Skip during "invisible" rendering passes (e.g. lightgem)
			{
				const idRenderModelPrt* prt = dynamic_cast<const idRenderModelPrt*>( def->parms.hModel ); // yuck.
				if ( prt )
				{
					particle_radius = prt->SofteningRadius( surf->id );
				}
			}

			// add the surface for drawing
			R_AddDrawSurf( tri, vEntity, &vEntity->entityDef->parms, shader, vEntity->scissorRect, particle_radius );

			// Code Modification - Liquid Overlay: the overlay draws the same triangles after the scene,
			// and liquid surfaces of the main view tell the ripple field where entities can make waves
			const idMaterial *overlay = shader->GetPostProcessOverlay();
			if ( overlay && overlay->IsDrawn() ) {
				R_AddDrawSurf( tri, vEntity, &vEntity->entityDef->parms, overlay, vEntity->scissorRect, -1.0f );
			}
			if ( overlay || shader->GetSurfaceType() == SURFTYPE_LIQUID ) {
				R_LiquidRipples_NoteSurface( tri, vEntity );
			}
			// End of Code Modification - Liquid Overlay

			// Code Modification - Quake 4 Render Options: Quake 4's entity overlay shader (shields, damage and
			// spawn-in effects) draws over every surface of the model, on the same triangles. It is drawn like
			// any other material on the surface, so the material's own blend and sort decide how it combines.
			if ( Com_IsQuake4() && vEntity->entityDef->parms.q4.overlayShader ) {
				const idMaterial *q4Overlay = vEntity->entityDef->parms.q4.overlayShader;
				if ( q4Overlay->IsDrawn() ) {
					R_AddDrawSurf( tri, vEntity, &vEntity->entityDef->parms, q4Overlay, vEntity->scissorRect, -1.0f );
					// Code Modification - Quake 4 Vulkan: marked, so the Vulkan renderer keeps it out of the visibility
					// buffer, where it would fight the base surface over the same pixels
					tr.viewDef->drawSurfs[tr.viewDef->numDrawSurfs - 1]->dsFlags |= DSF_Q4_OVERLAY;
					// End of Code Modification - Quake 4 Vulkan
				}
			}
			// End of Code Modification - Quake 4 Render Options

			// ambientViewCount is used to allow light interactions to be rejected
			// if the ambient surface isn't visible at all
			tri->ambientViewCount = tr.viewCount;
		}
	}

	// add the lightweight decal surfaces
	// Code Modification - Decal Batching: one drawSurf per material for the whole chain
	idRenderModelDecal::AddDecalDrawSurfs( def->decals, vEntity );
	// End of Code Modification - Decal Batching
}

/*
==================
R_CalcEntityScissorRectangle
==================
*/
idScreenRect R_CalcEntityScissorRectangle( viewEntity_t *vEntity ) {
	idBounds bounds;
	idRenderEntityLocal *def = vEntity->entityDef;

	tr.viewDef->viewFrustum.ProjectionBounds( idBox( def->referenceBounds, def->parms.origin, def->parms.axis ), bounds );

	return R_ScreenRectFromViewFrustumBounds( bounds );
}

// Code Modification - Slow Frame Log
/*
===============================================================================

	idModelStopwatch

	The loop in R_AddModelSurfaces leaves a model at several places, so the destructor takes the time.

===============================================================================
*/

class idModelStopwatch {
public:
	explicit				idModelStopwatch( const idRenderModel *model ) : model( model ), start( Sys_MillisecondsPrecise() ) {}
							~idModelStopwatch() { ViewStep_Model( model ? model->Name() : "", Sys_MillisecondsPrecise() - start ); }

private:
	const idRenderModel *	model;
	double					start;
};
// End of Code Modification - Slow Frame Log

// Code Modification - View Jobs
/*
===================
R_ActiveEntities

The entities of the view whose lights are still to be added, in the order of the view
===================
*/
static idList<viewEntity_t *> &R_ActiveEntities( void ) {
	static idList<viewEntity_t *> entities( 1024 );
	return entities;
}

/*
===================
R_ScissorViewEntitiesJob
===================
*/
static void R_ScissorViewEntitiesJob( void *data, int begin, int end ) {
	viewEntity_t **entities = (viewEntity_t **)data;
	for ( int i = begin; i < end; i++ ) {
		// intersect the screen area covered by the entity with the portal crossing scissor rectangle
		if ( !entities[i]->scissorRect.IsEmpty() ) {
			entities[i]->scissorRect.Intersect( R_CalcEntityScissorRectangle( entities[i] ) );
		}
	}
}

/*
===================
R_ScissorViewEntities
===================
*/
static void R_ScissorViewEntities( bool jobs ) {
	if ( !r_useEntityScissors.GetBool() ) {
		return;
	}
	static idList<viewEntity_t *> entities( 1024 );
	entities.SetNum( 0, false );
	for ( viewEntity_t *vEntity = tr.viewDef->viewEntitys; vEntity; vEntity = vEntity->next ) {
		entities.Append( vEntity );
	}
	if ( jobs ) {
		jobSystem->ParallelFor( "view scissors", R_ScissorViewEntitiesJob, entities.Ptr(), entities.Num(), 32 );
	} else {
		R_ScissorViewEntitiesJob( entities.Ptr(), 0, entities.Num() );
	}
}

/*
===================
R_CollectEntityLights

What the lights of the view do to one entity. Those that only the main thread can work out are noted.
===================
*/
static void R_CollectEntityLights( const viewEntity_t *vEntity, activeSurfs_t &active, bool onWorker ) {
	idInteraction *inter, *next;

	if ( tr.viewDef->isXraySubview && vEntity->entityDef->parms.xrayIndex != 2 ) {
		return;
	}
	memset( active.casterListed.Ptr(), 0, active.casterListed.Num() );

	// all empty interactions are at the end of the list so once the
	// first is encountered all the remaining interactions are empty
	for ( inter = vEntity->entityDef->firstInteraction; inter != NULL && !inter->IsEmpty(); inter = next ) {
		next = inter->entityNext;

		// skip any lights that aren't currently visible
		// this is run after any lights that are turned off have already
		// been removed from the viewLights list, and had their viewCount cleared
		if ( inter->lightDef->viewCount != tr.viewCount ) {
			continue;
		}
		if ( !inter->AddActiveInteraction( active, onWorker ) ) {
			activeLight_t later;
			memset( &later, 0, sizeof( later ) );
			later.inter = inter;
			later.onMainThread = true;
			active.lights.Append( later );
		}
	}
}

/*
===================
R_LinkActiveSurfs

Puts what R_CollectEntityLights() found into the lists of the view and its lights
===================
*/
static void R_LinkActiveSurfs( const activeSurfs_t &active, int firstLight, int numLights ) {
	for ( int i = firstLight; i < firstLight + numLights; i++ ) {
		const activeLight_t &light = active.lights[i];
		viewLight_t *vLight = light.inter->lightDef->viewLight;
		const viewEntity_t *vEntity = light.inter->entityDef->viewEntity;
		vLight->hasCasters |= light.casts;
		if ( !light.lit.IsEmpty() ) {
			vLight->litRect.Union( light.lit );
		}
		for ( int j = 0; j < light.numSurfs; j++ ) {
			const activeSurf_t &surf = active.surfs[light.firstSurf + j];
			// touch the ambient surface so it won't get purged
			vertexCache.Touch( surf.tri->ambientCache );
			const idMaterial *shader = surf.shader;
			R_GlobalShaderOverride( &shader );
			const drawSurf_t **link =
				surf.list == ACTIVE_CASTER ? &tr.viewDef->shadowCasters :
				surf.list == ACTIVE_LOCAL ? &vLight->localInteractions :
				surf.list == ACTIVE_TRANSLUCENT ? &vLight->translucentInteractions : &vLight->globalInteractions;
			R_LinkLightSurf( link, surf.tri, vEntity, shader, surf.scissor );
		}
	}
}

// entities of a job: few enough that the level's walls, which touch every light, don't keep others waiting
static const int ENTITIES_PER_JOB = 8;

typedef struct {
	activeSurfs_t	surfs;
	int				firstLight[ENTITIES_PER_JOB + 1];	// of each entity, in surfs.lights
} entityWork_t;

/*
===================
R_CollectEntityLightsJob
===================
*/
static void R_CollectEntityLightsJob( void *data, int begin, int end ) {
	entityWork_t **work = (entityWork_t **)data;
	const idList<viewEntity_t *> &entities = R_ActiveEntities();
	for ( int i = begin; i < end; i++ ) {
		activeSurfs_t &surfs = work[i]->surfs;
		surfs.surfs.SetNum( 0, false );
		surfs.lights.SetNum( 0, false );
		for ( int j = 0; j < ENTITIES_PER_JOB; j++ ) {
			work[i]->firstLight[j] = surfs.lights.Num();
			if ( i * ENTITIES_PER_JOB + j < entities.Num() ) {
				R_CollectEntityLights( entities[i * ENTITIES_PER_JOB + j], surfs, true );
			}
		}
		work[i]->firstLight[ENTITIES_PER_JOB] = surfs.lights.Num();
	}
}

/*
===================
R_AddActiveInteractions

For all the entity / light interactions of the entities, add them to the view
===================
*/
static void R_AddActiveInteractions( bool jobs ) {
	const idList<viewEntity_t *> &entities = R_ActiveEntities();
	static idList<entityWork_t *> work( 64 );	// kept, so that the lists don't grow again in every frame
	static activeSurfs_t here;
	if ( jobs ) {
		const int numJobs = ( entities.Num() + ENTITIES_PER_JOB - 1 ) / ENTITIES_PER_JOB;
		while ( work.Num() < numJobs ) {
			work.Append( new entityWork_t );
		}
		jobSystem->ParallelFor( "view interactions", R_CollectEntityLightsJob, work.Ptr(), numJobs, 1 );
	}

	const float oldFloatTime = tr.viewDef->floatTime;
	const int oldTime = tr.viewDef->renderView.time;
	for ( int i = 0; i < entities.Num(); i++ ) {
		const viewEntity_t *vEntity = entities[i];
		const idRenderModel *model = vEntity->entityDef->parms.hModel;
		idCrashNote crashNote( CRASH_NOTE_MODEL, model ? model->Name() : NULL );	// Code Modification - Crash Reports
		const idModelStopwatch modelWatch( model );	// Code Modification - Slow Frame Log
		const int timeGroup = vEntity->entityDef->parms.timeGroup;
		game->SelectTimeGroup( timeGroup );
		if ( timeGroup ) {
			tr.viewDef->floatTime = game->GetTimeGroupTime( timeGroup ) * 0.001;
			tr.viewDef->renderView.time = game->GetTimeGroupTime( timeGroup );
		}

		here.surfs.SetNum( 0, false );
		here.lights.SetNum( 0, false );
		if ( !jobs ) {
			R_CollectEntityLights( vEntity, here, false );
			R_LinkActiveSurfs( here, 0, here.lights.Num() );
		} else {
			const entityWork_t &found = *work[i / ENTITIES_PER_JOB];
			memset( here.casterListed.Ptr(), 0, here.casterListed.Num() );
			for ( int j = found.firstLight[i % ENTITIES_PER_JOB]; j < found.firstLight[i % ENTITIES_PER_JOB + 1]; j++ ) {
				if ( !found.surfs.lights[j].onMainThread ) {
					R_LinkActiveSurfs( found.surfs, j, 1 );
					continue;
				}
				const int first = here.lights.Num();
				found.surfs.lights[j].inter->AddActiveInteraction( here, false );
				R_LinkActiveSurfs( here, first, here.lights.Num() - first );
			}
		}

		if ( timeGroup ) {
			tr.viewDef->floatTime = oldFloatTime;
			tr.viewDef->renderView.time = oldTime;
		}
	}
}
// End of Code Modification - View Jobs

/*
===================
R_AddModelSurfaces

Here is where dynamic models actually get instantiated, and necessary
interactions get created.  This is all done on a sort-by-model basis
to keep source data in cache (most likely L2) as any interactions and
shadows are generated, since dynamic models will typically be lit by
two or more lights.
===================
*/
void R_AddModelSurfaces( void ) {
	viewEntity_t		*vEntity;
	idRenderModel		*model;

	// clear the ambient surface list
	tr.viewDef->numDrawSurfs = 0;
	tr.viewDef->maxDrawSurfs = 0;	// will be set to INITIAL_DRAWSURFS on R_AddDrawSurf

	idViewStepWatch watch( !tr.viewDef->isSubview );	// Code Modification - Slow Frame Log

	// Code Modification - View Jobs
	tr.viewDef->shadowCasters = NULL;
	R_ActiveEntities().SetNum( 0, false );
	const bool jobs = R_ViewJobs();
	R_ScissorViewEntities( jobs );
	// End of Code Modification - View Jobs

	R_PrepareAnimatedModels();	// Code Modification - Parallel Monsters

	watch.Step( VIEWSTEP_BODIES );	// Code Modification - Slow Frame Log

	// go through each entity that is either visible to the view, or to
	// any light that intersects the view (for shadows)
	for ( vEntity = tr.viewDef->viewEntitys; vEntity; vEntity = vEntity->next ) {
		// Code Modification - Crash Reports
		const idRenderModel *entityModel = vEntity->entityDef->parms.hModel;
		idCrashNote crashNote( CRASH_NOTE_MODEL, entityModel ? entityModel->Name() : NULL );
		// End of Code Modification - Crash Reports
		const idModelStopwatch modelWatch( entityModel );	// Code Modification - Slow Frame Log

		// Code Modification - View Jobs: the scissor is worked out already
		if ( r_useEntityScissors.GetBool() && r_showEntityScissors.GetBool() ) {
			R_ShowColoredScreenRect( vEntity->scissorRect, vEntity->entityDef->index );
		}

		float oldFloatTime = 0.0f;
		int oldTime = 0;

		game->SelectTimeGroup( vEntity->entityDef->parms.timeGroup );

		if ( vEntity->entityDef->parms.timeGroup ) {
			oldFloatTime = tr.viewDef->floatTime;
			oldTime = tr.viewDef->renderView.time;

			tr.viewDef->floatTime = game->GetTimeGroupTime( vEntity->entityDef->parms.timeGroup ) * 0.001;
			tr.viewDef->renderView.time = game->GetTimeGroupTime( vEntity->entityDef->parms.timeGroup );
		}

		if ( tr.viewDef->isXraySubview && vEntity->entityDef->parms.xrayIndex == 1 ) {
			if ( vEntity->entityDef->parms.timeGroup ) {
				tr.viewDef->floatTime = oldFloatTime;
				tr.viewDef->renderView.time = oldTime;
			}
			continue;
		} else if ( !tr.viewDef->isXraySubview && vEntity->entityDef->parms.xrayIndex == 2 ) {
			if ( vEntity->entityDef->parms.timeGroup ) {
				tr.viewDef->floatTime = oldFloatTime;
				tr.viewDef->renderView.time = oldTime;
			}
			continue;
		}

		// Don't let particle entities re-instantiate their dynamic model during non-visible 
		// views (in TDM, the light gem render) -- SteveL #3970
		if ( tr.viewDef->renderView.viewID < 0
			&& dynamic_cast<const idRenderModelPrt*>( vEntity->entityDef->parms.hModel ) != NULL ) // yuck.
		{
			continue;
		}

		// add the ambient surface if it has a visible rectangle
		if ( !vEntity->scissorRect.IsEmpty() ) {
			model = R_EntityDefDynamicModel( vEntity->entityDef );
			if ( model == NULL || model->NumSurfaces() <= 0 ) {
				if ( vEntity->entityDef->parms.timeGroup ) {
					tr.viewDef->floatTime = oldFloatTime;
					tr.viewDef->renderView.time = oldTime;
				}
				continue;
			}

			vEntity->entityDef->preparedViewCount = tr.viewCount;	// Code Modification - View Jobs: the lights take this snapshot

			R_AddAmbientDrawsurfs( vEntity );
			tr.pc.c_visibleViewEntities++;
		} else {
			tr.pc.c_shadowViewEntities++;
		}

		// all the entity / light interactions on this entity are added to the view below
		R_ActiveEntities().Append( vEntity );	// Code Modification - View Jobs

		if ( vEntity->entityDef->parms.timeGroup ) {
			tr.viewDef->floatTime = oldFloatTime;
			tr.viewDef->renderView.time = oldTime;
		}

	}
	R_AddActiveInteractions( jobs );	// Code Modification - View Jobs
	watch.Step( VIEWSTEP_MODELS );	// Code Modification - Slow Frame Log
}

/*
=====================
R_ShrinkViewLightScissors

Shrink the light scissor rect to only intersect the surfaces that will actually be drawn.
This doesn't seem to actually help, perhaps because the surface scissor
rects aren't actually the surface, but only the portal clippings.
=====================
*/
void R_ShrinkViewLightScissors( void ) {
	if ( !r_useShadowSurfaceScissor.GetBool() ) {
		return;
	}
	for ( viewLight_t *vLight = tr.viewDef->viewLights ; vLight ; vLight = vLight->next ) {
		if ( !vLight->lightShader->LightCastsShadows() ) {
			continue;
		}

		vLight->scissorRect.Intersect( vLight->litRect );	// Code Modification - View Jobs
	}
}
