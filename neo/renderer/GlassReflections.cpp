/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
How surfaces are linked to a light is adapted from id Software's renderer/tr_light.cpp.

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

// Code Modification - Glass Reflections //////////////////////////////////////////////////////////////
//
// The front end's part of r_vkGlassReflections (the back end's part is Vulkan/vk_glass.cpp).
//
// Doom 3's glass shows a static cube map of some other room (env/gen2, env/bland ...). The Vulkan renderer
// traces real reflections in its place. What a window mirrors is mostly behind the camera, and a view only
// carries what is on screen plus whatever throws a shadow into it, so a traced ray would find an incomplete
// room without lights. When a view has reflective glass on screen, this file collects the rest: the models and
// the lights of the areas in view and of the areas next to them. They are kept in lists of their own, which only
// the glass rays use, so nothing else in the picture changes with a window coming into view.
//
// Cost: nothing with r_vkGlassReflections 0 or without glass in the view. Otherwise CPU time for the
// collected surfaces (a skinned monster behind the camera is animated for its mirror image) and their share of
// the ray tracing world.

#include "sys/platform.h"
#include "framework/Game.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/VertexCache.h"
#include "renderer/GuiModel.h"	// Code Modification - Glowing Screens
#include "renderer/ScreenColor.h"	// Code Modification - Glowing Screens
#include "framework/GameProfile.h"	// Code Modification - Glowing Screens
#include "renderer/tr_local.h"

idCVar r_vkGlassReflections( "r_vkGlassReflections", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: real-time ray traced reflections on glass, 0 = the original static cube maps (needs r_vkRayTracing and r_vkGI)" );
idCVar r_vkGlassReflectDistance( "r_vkGlassReflectDistance", "1536", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far from the view things outside the screen are still collected for glass reflections (world units)", 0.0f, 16384.0f );
idCVar r_vkGlassReflectPlayer( "r_vkGlassReflectPlayer", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"the player's own body shows in glass reflections" );

idCVar r_vkGlassDetail( "r_vkGlassDetail", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"window glass bends the view, is dirty and has frosted edges, 0 = only the reflections (needs r_vkGlassReflections)" );

idCVar r_vkGlassDirtTexture( "r_vkGlassDirtTexture", "textures/glass/window_dirt", CVAR_RENDERER | CVAR_ARCHIVE,
	"tiling picture of the dirt on windows: red = dirt, green = roughness; read at level load, windows get computed dirt without it" );

extern idCVar r_vkRayTracing;

// Code Modification - Lumen GI: the bounce light needs the same collection. The ray tracing world held only what the view
// draws and what shadows into it, so a wall that left the screen turned into a grey caster or a hole, its lamps went
// out, and the indirect light of the room changed with the direction the player looked in.
// Cost: CPU time per collected surface and light, and their share of the TLAS. Static models only.
idCVar r_vkGIWorld( "r_vkGIWorld", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"bounce light also comes from the surroundings outside the screen (needs r_vkGIMode 1 or 2); 0 = only what the view and its lights reach" );
idCVar r_vkGIWorldDistance( "r_vkGIWorldDistance", "1024", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far from the view things outside the screen are still collected for the bounce light (world units)", 0.0f, 16384.0f );
extern idCVar r_vkGI;
extern idCVar r_vkGIMode;
// End of Code Modification - Lumen GI

/*
================================================================================================

	Which materials are glass

================================================================================================
*/

static bool R_IsGlassName( const char *name ) {
	static const char *words[] = { "glass", "visor", "goggle", "zsgog", "secgog", "window" };
	for ( int i = 0; i < (int)( sizeof( words ) / sizeof( words[0] ) ); i++ ) {
		if ( idStr::FindText( name, words[i], false ) >= 0 ) {
			return true;
		}
	}
	// "pane" but not "panel"
	const int pane = idStr::FindText( name, "pane", false );
	return pane >= 0 && idStr::ToLower( name[pane + 4] ) != 'l';
}

// id's posters hang in frames; only one of them has a reflection stage. The D3R texture mod keeps the names.
static bool R_IsFramedPicture( const idMaterial *material ) {
	return material->Coverage() == MC_OPAQUE && !idStr::Icmpn( material->GetName(), "textures/decals/p_", 18 );
}

static int R_FindGlassStage( const idMaterial *material ) {
	if ( R_IsFramedPicture( material ) ) {
		for ( int i = 0; i < material->GetNumStages(); i++ ) {
			const shaderStage_t *stage = material->GetStage( i );
			if ( !stage->newStage && stage->lighting == SL_AMBIENT && stage->texture.texgen == TG_REFLECT_CUBE ) {
				return i;
			}
		}
		return GLASS_ADD_STAGE;
	}
	if ( material->Coverage() != MC_TRANSLUCENT || !material->HasAmbient() || material->HasGui() ) {
		return GLASS_NONE;
	}
	const bool glassSurface = material->GetSurfaceType() == SURFTYPE_GLASS;
	if ( !glassSurface && !R_IsGlassName( material->GetName() ) ) {
		return GLASS_NONE;
	}
	bool reflectStage = false;
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( stage->newStage || stage->lighting != SL_AMBIENT || stage->texture.texgen != TG_REFLECT_CUBE ) {
			continue;
		}
		reflectStage = true;
		const int src = stage->drawStateBits & GLS_SRCBLEND_BITS;
		const int dst = stage->drawStateBits & GLS_DSTBLEND_BITS;
		// only light that is added to what is behind the glass is a reflection; soul cube and hell crystal style
		// filters (blend filter with a cube map) are something else
		if ( dst == GLS_DSTBLEND_ONE && ( src == GLS_SRCBLEND_ONE || src == GLS_SRCBLEND_DST_ALPHA || src == GLS_SRCBLEND_SRC_ALPHA ) ) {
			return i;
		}
	}
	if ( reflectStage || !glassSurface ) {
		return GLASS_NONE;
	}
	// glass that id left without any reflection. Cracks and dirt that lie on a pane, and the cherub's wings
	// (whose surface type is glass for the sound of it), aren't panes themselves.
	if ( material->TestMaterialFlag( MF_POLYGONOFFSET ) || material->GetSort() == SS_DECAL || material->Deform() != DFRM_NONE
		|| idStr::FindText( material->GetName(), "wing", false ) >= 0 || idStr::FindText( material->GetName(), "cherub", false ) >= 0 ) {
		return GLASS_NONE;
	}
	return GLASS_ADD_STAGE;
}

/*
==================
R_GlassReflectStage

The stage of a glass material that the traced reflection replaces, GLASS_ADD_STAGE when the material has none and
the reflection goes on top, GLASS_NONE when it isn't glass.
==================
*/
int R_GlassReflectStage( const idMaterial *material ) {
	if ( material->glassStage == GLASS_UNKNOWN ) {
		material->glassStage = R_FindGlassStage( material );
	}
	return material->glassStage;
}

// a drawn surface that gets a traced reflection
bool R_IsReflectiveGlass( const drawSurf_t *surf ) {
	const int stage = R_GlassReflectStage( surf->material );
	if ( stage == GLASS_NONE || !surf->space || surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	// Only what a GUI draws has no model (idGuiModel::EmitSurface). Many of id's screens end with a faint shine
	// over the whole page (gui/fadeglass3): as a pane it would cover the text and buttons under it with dirt.
	if ( !surf->space->hModel ) {
		return false;
	}
	// a monster's part with the surface type glass but no cube map isn't a pane
	return stage >= 0 || surf->space->hModel->IsDynamicModel() == DM_STATIC;
}

// Glass that gets refraction, dirt and frosted edges (r_vkGlassDetail): panes one looks through. Not the glass over a
// picture or a screen, which must stay readable, and nothing that a character wears.
bool R_IsWindowGlass( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	if ( !r_vkGlassDetail.GetBool() || material->Coverage() != MC_TRANSLUCENT ) {
		return false;
	}
	if ( surf->space->hModel && surf->space->hModel->IsDynamicModel() != DM_STATIC ) {
		return false;
	}
	static const char *words[] = { "monitor", "monglass", "guisurfaces", "visor", "goggle", "helmet", "characters/" };
	for ( int i = 0; i < (int)( sizeof( words ) / sizeof( words[0] ) ); i++ ) {
		if ( idStr::FindText( material->GetName(), words[i], false ) >= 0 ) {
			return false;
		}
	}
	return true;
}

/*
==================
R_LoadGlassDirt

During the level load, so that the images that the level keeps include it and the first window doesn't wait for it.
The picture isn't part of the engine: without the file nothing is loaded, and no default image shows up on the glass.
==================
*/
static idImage *r_glassDirtImage = NULL;

void R_LoadGlassDirt( void ) {
	r_glassDirtImage = NULL;
	idStr name = r_vkGlassDirtTexture.GetString();
	if ( name.IsEmpty() || !r_vkGlassReflections.GetBool() || !r_vkGlassDetail.GetBool() ) {
		return;
	}
	name.DefaultFileExtension( ".tga" );
	if ( fileSystem->ReadFile( name, NULL, NULL ) <= 0 ) {
		return;
	}
	// uncompressed: the faint dirt would show the blocks
	r_glassDirtImage = globalImages->ImageFromFile( name, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
}

idImage *R_GlassDirtImage( void ) {
	return r_glassDirtImage && !r_glassDirtImage->defaulted ? r_glassDirtImage : NULL;
}

/*
================================================================================================

	Collecting what the glass mirrors

================================================================================================
*/

// Code Modification - Glowing Screens
/*
==================
R_NoteScreenGlow

Monitors and panels are drawn over the finished picture, so the room never knew that they shine. Their surfaces join
the bounce light's world with the mean colour of what they show. A screen behind the player keeps the colour it had
when it was last drawn; one that was never seen stays dark.
Cost: one small sum per drawn screen, one ray tracing instance per screen around the view.
==================
*/
// A screen is the brightest thing around it, but its picture is stored no brighter than white paint in the light. The
// room gets this many times the picture's light; reflections show the screen as the eye sees it.
static const float SCREEN_LIGHT = 160.0f;

static idCVar r_vkScreenGlow( "r_vkScreenGlow", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"monitors and panels light the room and show in reflections: brightness, 0 = off (needs r_vkGIMode 1 or 2)", 0.0f, 8.0f );

static const int SCREEN_GLOWS = 256;	// a level has a few dozen; when two share a slot the last one drawn wins
static struct screenGlow_t {
	const idUserInterface *	gui;
	idVec3					color;
} r_screenGlows[SCREEN_GLOWS];

static screenGlow_t &R_ScreenGlowSlot( const idUserInterface *gui ) {
	const uintptr_t key = (uintptr_t)gui;
	return r_screenGlows[ ( ( key >> 4 ) ^ ( key >> 12 ) ) & ( SCREEN_GLOWS - 1 ) ];
}

static int r_screenColorAsked = -1000;	// frame in which a light last asked for a screen's colour

void R_NoteScreenGlow( const idUserInterface *gui ) {
	const bool lightsRoom = r_vkScreenGlow.GetFloat() > 0.0f && r_vkGI.GetBool() && r_vkGIMode.GetInteger() > 0;
	if ( !lightsRoom && tr.frameCount - r_screenColorAsked > 60 ) {
		return;
	}
	screenGlow_t &glow = R_ScreenGlowSlot( gui );
	glow.gui = gui;
	tr.guiModel->AverageColor( glow.color );
}

// the colour of an entity's gui surface; false = dark or not known
static bool R_ScreenGlow( const renderEntity_t &parms, const idMaterial *shader, idVec3 &color ) {
	if ( r_vkScreenGlow.GetFloat() <= 0.0f ) {
		return false;
	}
	const int guiNum = shader->GetEntityGui() - 1;
	const idUserInterface *gui = guiNum >= 0 && guiNum < MAX_RENDERENTITY_GUI ? parms.gui[ guiNum ] : NULL;
	if ( !gui ) {
		gui = shader->GlobalGui();
	}
	const screenGlow_t &glow = R_ScreenGlowSlot( gui );
	if ( !gui || glow.gui != gui || glow.color.LengthSqr() < 0.0004f ) {
		return false;
	}
	color = glow.color;
	return true;
}

static bool R_GetScreenColor( const idUserInterface *gui, idVec3 &color ) {
	r_screenColorAsked = tr.frameCount;
	const screenGlow_t &glow = R_ScreenGlowSlot( gui );
	if ( !gui || glow.gui != gui ) {
		return false;
	}
	color = glow.color;
	return true;
}

void R_InitScreenColor( void ) {
	static screenColorService_t service = { R_GetScreenColor };
	Com_RegisterEngineExtension( SCREEN_COLOR_EXTENSION, SCREEN_COLOR_VERSION, &service );
}
// End of Code Modification - Glowing Screens

static bool R_ViewHasGlass( const viewDef_t *view ) {
	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		if ( R_IsReflectiveGlass( view->drawSurfs[i] ) ) {
			return true;
		}
	}
	return false;
}

// off screen, or on screen with some of its surfaces culled
// Code Modification - Lumen GI: + for whom the entity is collected
static void R_AddReflectionEntity( idRenderEntityLocal *def, bool forGlass, bool forGI ) {
// End of Code Modification - Lumen GI
	const renderEntity_t &parms = def->parms;
	if ( !parms.hModel || parms.weaponDepthHack || parms.modelDepthHack != 0.0f || parms.xrayIndex == 2 ) {
		return;
	}
	// particles, sprites and beams are translucent, rays don't see them: don't simulate them for nothing
	if ( parms.hModel->IsDynamicModel() == DM_CONTINUOUS ) {
		return;
	}
	// things that only the player's eyes see (the view weapon's flash) have no mirror image; things that are
	// hidden from them because the eyes are inside (body, head, the weapon in the hands) do have one
	if ( parms.allowSurfaceInViewID && parms.allowSurfaceInViewID != ONLY_IN_MIRRORS ) {
		return;
	}
	// Code Modification - Lumen GI: animating a monster behind the camera for the light it reflects isn't worth its CPU
	// time, and the player's own body around the camera would darken every probe on the floor below
	if ( parms.hModel->IsDynamicModel() != DM_STATIC || parms.suppressSurfaceInViewID == tr.viewDef->renderView.viewID ) {
		forGI = false;
	}
	if ( !forGlass && !forGI ) {
		return;
	}
	// End of Code Modification - Lumen GI
	if ( parms.suppressSurfaceInViewID && parms.suppressSurfaceInViewID == tr.viewDef->renderView.viewID && !r_vkGlassReflectPlayer.GetBool() ) {
		return;
	}

	game->SelectTimeGroup( parms.timeGroup );
	const float oldFloatTime = tr.viewDef->floatTime;
	const int oldTime = tr.viewDef->renderView.time;
	if ( parms.timeGroup ) {
		tr.viewDef->floatTime = game->GetTimeGroupTime( parms.timeGroup ) * 0.001;
		tr.viewDef->renderView.time = game->GetTimeGroupTime( parms.timeGroup );
	}

	// an entity that is new to this view gets a viewEntity, but not in the view's list: it isn't drawn
	viewEntity_t *const viewEntitys = tr.viewDef->viewEntitys;
	viewEntity_t *space = R_SetEntityDefViewEntity( def );
	tr.viewDef->viewEntitys = viewEntitys;

	idRenderModel *model = R_EntityDefDynamicModel( def );
	const int numSurfaces = model ? model->NumSurfaces() : 0;
	for ( int i = 0; i < numSurfaces; i++ ) {
		const modelSurface_t *modelSurf = model->Surface( i );
		srfTriangles_t *tri = modelSurf->geometry;
		if ( !tri || !tri->numIndexes || !modelSurf->shader ) {
			continue;
		}
		// Code Modification - Glowing Screens: also the ones on screen, the rays don't find what the view draws of them
		idVec3 glow;
		const idMaterial *screen = modelSurf->shader->HasGui() || parms.customSkin ? R_RemapShaderBySkin( modelSurf->shader, parms.customSkin, parms.customShader ) : NULL;
		if ( screen && screen->HasGui() ) {
			if ( forGI && R_ScreenGlow( parms, screen, glow ) && ( tri->ambientCache || R_CreateAmbientCache( tri, false ) ) ) {
				vertexCache.Touch( tri->ambientCache );
				if ( !tri->indexCache && r_useIndexBuffers.GetBool() ) {
					vertexCache.Alloc( tri->indexes, tri->numIndexes * sizeof( tri->indexes[0] ), &tri->indexCache, true );
				}
				if ( tri->indexCache ) {
					vertexCache.Touch( tri->indexCache );
				}
				R_LinkLightSurf( &tr.viewDef->reflectionSurfs, tri, space, NULL, screen, space->scissorRect, false );
				drawSurf_t *surf = const_cast<drawSurf_t *>( tr.viewDef->reflectionSurfs );
				float *color = (float *)R_FrameAlloc( 4 * sizeof( float ) );
				color[0] = glow[0];
				color[1] = glow[1];
				color[2] = glow[2];
				color[3] = SCREEN_LIGHT * r_vkScreenGlow.GetFloat();
				surf->shaderRegisters = color;
				surf->dsFlags |= DSF_SCREEN | DSF_FOR_GI | ( forGlass ? DSF_FOR_GLASS : 0 );
			}
			continue;
		}
		// End of Code Modification - Glowing Screens
		if ( tri->ambientViewCount == tr.viewCount ) {
			continue;	// ambientViewCount: the view draws it, the rays find it anyway
		}
		const idMaterial *shader = R_RemapShaderBySkin( modelSurf->shader, parms.customSkin, parms.customShader );
		R_GlobalShaderOverride( &shader );
		if ( !shader || !shader->IsDrawn() || shader->HasGui() || shader->Coverage() == MC_TRANSLUCENT ) {
			continue;
		}
		if ( !tri->ambientCache && !R_CreateAmbientCache( tri, shader->ReceivesLighting() ) ) {
			continue;
		}
		vertexCache.Touch( tri->ambientCache );
		if ( !tri->indexCache && r_useIndexBuffers.GetBool() ) {
			vertexCache.Alloc( tri->indexes, tri->numIndexes * sizeof( tri->indexes[0] ), &tri->indexCache, true );
		}
		if ( tri->indexCache ) {
			vertexCache.Touch( tri->indexCache );
		}
		R_LinkLightSurf( &tr.viewDef->reflectionSurfs, tri, space, NULL, shader, space->scissorRect, false );
		// Code Modification - Lumen GI
		const_cast<drawSurf_t *>( tr.viewDef->reflectionSurfs )->dsFlags |= ( forGlass ? DSF_FOR_GLASS : 0 ) | ( forGI ? DSF_FOR_GI : 0 );
		// End of Code Modification - Lumen GI
	}

	if ( parms.timeGroup ) {
		tr.viewDef->floatTime = oldFloatTime;
		tr.viewDef->renderView.time = oldTime;
	}
}

static void R_AddReflectionLight( idRenderLightLocal *light ) {
	const idMaterial *lightShader = light->lightShader;
	if ( !lightShader || lightShader->IsFogLight() || lightShader->IsBlendLight() ) {
		return;
	}
	if ( !r_skipSuppress.GetBool() ) {
		if ( light->parms.suppressLightInViewID && light->parms.suppressLightInViewID == tr.viewDef->renderView.viewID ) {
			return;
		}
		if ( light->parms.allowLightInViewID && light->parms.allowLightInViewID != tr.viewDef->renderView.viewID
			&& light->parms.allowLightInViewID != ONLY_IN_MIRRORS ) {
			return;
		}
	}

	viewLight_t *const viewLights = tr.viewDef->viewLights;
	viewLight_t *vLight = R_SetLightDefViewLight( light );
	tr.viewDef->viewLights = viewLights;
	light->viewCount = 0;	// it is not on the view's list

	float *regs = (float *)R_FrameAlloc( lightShader->GetNumRegisters() * sizeof( float ) );
	lightShader->EvaluateRegisters( regs, light->parms.shaderParms, tr.viewDef, light->parms.referenceSound );
	vLight->shaderRegisters = regs;
	vLight->castsNoShadows = light->parms.noShadows || !lightShader->LightCastsShadows();
	vLight->next = tr.viewDef->reflectionLights;
	tr.viewDef->reflectionLights = vLight;
}

/*
==================
idRenderWorldLocal::AddGlassReflections

Fills viewDef->reflectionSurfs and reflectionLights when the view shows reflective glass. After the view's own
surfaces and lights are known.
==================
*/
void idRenderWorldLocal::AddGlassReflections( void ) {
	viewDef_t *view = tr.viewDef;
	// a subview starts as a copy of its parent
	view->glassReflections = false;
	view->reflectionSurfs = NULL;
	view->reflectionLights = NULL;
	// Code Modification - Lumen GI: glass on screen or bounce light (was: glass only)
	view->giSurroundings = false;
	if ( !r_vkRayTracing.GetBool() || view->isSubview || !view->viewEntitys || view->areaNum < 0 ) {
		return;
	}
	const bool glass = r_vkGlassReflections.GetBool() && R_ViewHasGlass( view );
	const bool gi = r_vkGI.GetBool() && r_vkGIMode.GetInteger() > 0 && r_vkGIWorld.GetBool();
	if ( !glass && !gi ) {
		return;
	}
	view->glassReflections = glass;
	view->giSurroundings = gi;
	if ( gi ) {
		// the back end may take a light of the view that ends up with nothing to light on screen as one of the surroundings
		for ( viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
			vLight->castsNoShadows = vLight->lightDef->parms.noShadows || !vLight->lightShader->LightCastsShadows();
			vLight->lightDef->reflectionViewCount = tr.viewCount;
		}
	}
	// End of Code Modification - Lumen GI

	// the areas in view and the ones behind their open portals
	bool *areas = (bool *)_alloca( numPortalAreas * sizeof( bool ) );
	for ( int i = 0; i < numPortalAreas; i++ ) {
		areas[i] = portalAreas[i].viewCount == tr.viewCount;
	}
	for ( int i = 0; i < numPortalAreas; i++ ) {
		if ( portalAreas[i].viewCount != tr.viewCount ) {
			continue;
		}
		for ( const portal_t *p = portalAreas[i].portals; p; p = p->next ) {
			if ( !( p->doublePortal->blockingBits & PS_BLOCK_VIEW ) ) {
				areas[p->intoArea] = true;
			}
		}
	}

	// Code Modification - Lumen GI: a distance for each user (was: the glass distance)
	const idBounds nearGlass = idBounds( view->renderView.vieworg ).Expand( glass ? r_vkGlassReflectDistance.GetFloat() : 0.0f );
	const idBounds nearGI = idBounds( view->renderView.vieworg ).Expand( gi ? r_vkGIWorldDistance.GetFloat() : 0.0f );
	// End of Code Modification - Lumen GI
	for ( int i = 0; i < numPortalAreas; i++ ) {
		if ( !areas[i] ) {
			continue;
		}
		const portalArea_t &area = portalAreas[i];
		for ( const areaReference_t *ref = area.lightRefs.areaNext; ref != &area.lightRefs; ref = ref->areaNext ) {
			idRenderLightLocal *light = ref->light;
			// Code Modification - Lumen GI: with gi the loop above marked the view's lights. The ones that the front end took
			// off its list again (nothing of them on screen) still light what is behind the camera.
			if ( light->reflectionViewCount == tr.viewCount || ( !gi && light->viewCount == tr.viewCount ) ) {
			// End of Code Modification - Lumen GI
				continue;	// collected through another area, or one of the view's own lights
			}
			light->reflectionViewCount = tr.viewCount;
			if ( light->frustumTris && ( ( glass && nearGlass.IntersectsBounds( light->frustumTris->bounds ) )
				|| ( gi && nearGI.IntersectsBounds( light->frustumTris->bounds ) ) ) ) {	// Code Modification - Lumen GI
				R_AddReflectionLight( light );
			}
		}
		for ( const areaReference_t *ref = area.entityRefs.areaNext; ref != &area.entityRefs; ref = ref->areaNext ) {
			idRenderEntityLocal *def = ref->entity;
			if ( def->reflectionViewCount == tr.viewCount ) {
				continue;
			}
			def->reflectionViewCount = tr.viewCount;
			idBounds bounds;
			bounds.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
			// Code Modification - Lumen GI
			const bool forGlass = glass && nearGlass.IntersectsBounds( bounds );
			const bool forGI = gi && nearGI.IntersectsBounds( bounds );
			if ( forGlass || forGI ) {
				R_AddReflectionEntity( def, forGlass, forGI );
			}
			// End of Code Modification - Lumen GI
		}
	}
}
// End of Code Modification - Glass Reflections ///////////////////////////////////////////////////////
