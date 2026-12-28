/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

Changes and additions:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
Most of it is id Software's code, from renderer/tr_render.cpp, draw_arb2.cpp, draw_common.cpp and tr_light.cpp.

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

// Code Modification - Vulkan Renderer Stage 12: backend neutral helpers of the old OpenGL renderer.
// The OpenGL back end (draw_arb2, draw_common, tr_render, tr_backend and the GL feature modules) was
// removed when the Vulkan renderer became the only renderer. The functions and cvars below were
// defined in those files but are still used by the front end, the material system and the Vulkan
// back end, so they live here now, unchanged apart from dropping their GL calls.

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/Vulkan/vk_public.h"

frameData_t		*frameData;
backEndState_t	backEnd;

/*
====================
RB_ExecuteBackEndCommands

The Vulkan back end executes the render command list (renderer/Vulkan/vk_backend.cpp).
====================
*/
void RB_ExecuteBackEndCommands( const emptyCommand_t *cmds ) {
	if ( cmds->commandId == RC_NOP && !cmds->next ) {
		return;
	}
	if ( VK_IsActive() ) {
		RB_VK_ExecuteBackEndCommands( cmds );
	}
}

/*
====================================================================

  Material programs

  Materials name ARB programs ("program", "vertexProgram", "fragmentProgram"). Nothing compiles them
  any more, but each name still gets a stable identifier, because the Vulkan back end recognizes the
  stock programs (heat haze, glass warp) by name to replace them with its own shaders.

====================================================================
*/

typedef struct {
	GLenum			target;
	GLuint			ident;
	char			name[64];
} progDef_t;

static	const int	MAX_GLPROGS = 200;

// a single file can have both a vertex program and a fragment program
static progDef_t	progs[MAX_GLPROGS] = {
	{ GL_VERTEX_PROGRAM_ARB, VPROG_TEST, "test.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_TEST, "test.vfp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_INTERACTION, "interaction.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_INTERACTION, "interaction.vfp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_BUMPY_ENVIRONMENT, "bumpyEnvironment.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_BUMPY_ENVIRONMENT, "bumpyEnvironment.vfp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_AMBIENT, "ambientLight.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_AMBIENT, "ambientLight.vfp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_STENCIL_SHADOW, "shadow.vp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_ENVIRONMENT, "environment.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_ENVIRONMENT, "environment.vfp" },
	{ GL_VERTEX_PROGRAM_ARB, VPROG_GLASSWARP, "arbVP_glasswarp.txt" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_GLASSWARP, "arbFP_glasswarp.txt" },

	// SteveL #3878: Particle softening applied by the engine
	{ GL_VERTEX_PROGRAM_ARB, VPROG_SOFT_PARTICLE, "soft_particle.vfp" },
	{ GL_FRAGMENT_PROGRAM_ARB, FPROG_SOFT_PARTICLE, "soft_particle.vfp" },

	// additional programs can be dynamically specified in materials
};

/*
==================
R_FindARBProgram

Returns the identifier of a program name, adding the name to the table the first time.
==================
*/
int R_FindARBProgram( GLenum target, const char *program ) {
	int		i;
	idStr	stripped = program;

	stripped.StripFileExtension();

	// see if it is already known
	for ( i = 0 ; progs[i].name[0] ; i++ ) {
		if ( progs[i].target != target ) {
			continue;
		}

		idStr	compare = progs[i].name;
		compare.StripFileExtension();

		if ( !idStr::Icmp( stripped.c_str(), compare.c_str() ) ) {
			return progs[i].ident;
		}
	}

	if ( i == MAX_GLPROGS - 1 ) {
		common->Error( "R_FindARBProgram: MAX_GLPROGS" );
	}

	// same identifiers R_LoadARBProgram() handed out for programs named by materials
	progs[i].ident = PROG_USER + i;
	progs[i].target = target;
	idStr::Copynz( progs[i].name, program, sizeof( progs[i].name ) );

	return progs[i].ident;
}

/*
==================
R_ARBProgramName
==================
*/
const char *R_ARBProgramName( GLenum target, int ident ) {
	for ( int i = 0 ; i < MAX_GLPROGS && progs[i].name[0] ; i++ ) {
		if ( progs[i].target == target && (int)progs[i].ident == ident ) {
			return progs[i].name;
		}
	}
	return NULL;
}

/*
====================================================================

  Texture matrices and interaction parameters

====================================================================
*/

/*
======================
RB_GetShaderTextureMatrix
======================
*/
void RB_GetShaderTextureMatrix( const float *shaderRegisters,
							   const textureStage_t *texture, float matrix[16] ) {
	matrix[0] = shaderRegisters[ texture->matrix[0][0] ];
	matrix[4] = shaderRegisters[ texture->matrix[0][1] ];
	matrix[8] = 0;
	matrix[12] = shaderRegisters[ texture->matrix[0][2] ];

	// we attempt to keep scrolls from generating incredibly large texture values, but
	// center rotations and center scales can still generate offsets that need to be > 1
	if ( matrix[12] < -40 || matrix[12] > 40 ) {
		matrix[12] -= (int)matrix[12];
	}

	matrix[1] = shaderRegisters[ texture->matrix[1][0] ];
	matrix[5] = shaderRegisters[ texture->matrix[1][1] ];
	matrix[9] = 0;
	matrix[13] = shaderRegisters[ texture->matrix[1][2] ];
	if ( matrix[13] < -40 || matrix[13] > 40 ) {
		matrix[13] -= (int)matrix[13];
	}

	matrix[2] = 0;
	matrix[6] = 0;
	matrix[10] = 1;
	matrix[14] = 0;

	matrix[3] = 0;
	matrix[7] = 0;
	matrix[11] = 0;
	matrix[15] = 1;
}

/*
=====================
RB_BakeTextureMatrixIntoTexgen
=====================
*/
void RB_BakeTextureMatrixIntoTexgen( idPlane lightProject[3], const float *textureMatrix ) {
	float	genMatrix[16];
	float	final[16];

	genMatrix[0] = lightProject[0][0];
	genMatrix[4] = lightProject[0][1];
	genMatrix[8] = lightProject[0][2];
	genMatrix[12] = lightProject[0][3];

	genMatrix[1] = lightProject[1][0];
	genMatrix[5] = lightProject[1][1];
	genMatrix[9] = lightProject[1][2];
	genMatrix[13] = lightProject[1][3];

	genMatrix[2] = 0;
	genMatrix[6] = 0;
	genMatrix[10] = 0;
	genMatrix[14] = 0;

	genMatrix[3] = lightProject[2][0];
	genMatrix[7] = lightProject[2][1];
	genMatrix[11] = lightProject[2][2];
	genMatrix[15] = lightProject[2][3];

	myGlMultMatrix( genMatrix, backEnd.lightTextureMatrix, final );

	lightProject[0][0] = final[0];
	lightProject[0][1] = final[4];
	lightProject[0][2] = final[8];
	lightProject[0][3] = final[12];

	lightProject[1][0] = final[1];
	lightProject[1][1] = final[5];
	lightProject[1][2] = final[9];
	lightProject[1][3] = final[13];
}

/*
==================
R_SetDrawInteractions
==================
*/
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] ) {
	*image = surfaceStage->texture.image;
	if ( surfaceStage->texture.hasMatrix ) {
		matrix[0][0] = surfaceRegs[surfaceStage->texture.matrix[0][0]];
		matrix[0][1] = surfaceRegs[surfaceStage->texture.matrix[0][1]];
		matrix[0][2] = 0;
		matrix[0][3] = surfaceRegs[surfaceStage->texture.matrix[0][2]];

		matrix[1][0] = surfaceRegs[surfaceStage->texture.matrix[1][0]];
		matrix[1][1] = surfaceRegs[surfaceStage->texture.matrix[1][1]];
		matrix[1][2] = 0;
		matrix[1][3] = surfaceRegs[surfaceStage->texture.matrix[1][2]];

		// we attempt to keep scrolls from generating incredibly large texture values, but
		// center rotations and center scales can still generate offsets that need to be > 1
		if ( matrix[0][3] < -40 || matrix[0][3] > 40 ) {
			matrix[0][3] -= (int)matrix[0][3];
		}
		if ( matrix[1][3] < -40 || matrix[1][3] > 40 ) {
			matrix[1][3] -= (int)matrix[1][3];
		}
	} else {
		matrix[0][0] = 1;
		matrix[0][1] = 0;
		matrix[0][2] = 0;
		matrix[0][3] = 0;

		matrix[1][0] = 0;
		matrix[1][1] = 1;
		matrix[1][2] = 0;
		matrix[1][3] = 0;
	}

	if ( color ) {
		for ( int i = 0 ; i < 4 ; i++ ) {
			color[i] = surfaceRegs[surfaceStage->color.registers[i]];
			// clamp here, so card with greater range don't look different.
			// we could perform overbrighting like we do for lights, but
			// it doesn't currently look worth it.
			if ( color[i] < 0 ) {
				color[i] = 0;
			} else if ( color[i] > 1.0 ) {
				color[i] = 1.0;
			}
		}
	}
}

/*
====================================================================

  Shadow casters

  Every light keeps a list of the original surfaces that cast its shadows. The Vulkan renderer
  traces its shadow rays against them (stencil shadow volumes are no longer built at run time).

====================================================================
*/

/*
==================
R_ShadowMap_AddCaster

Adds a shadow casting surface of an interaction to the light's caster list.
Mirrors the checks the stencil path does for its shadow volumes.
==================
*/
void R_ShadowMap_AddCaster( viewLight_t *vLight, viewEntity_t *vEntity, const idRenderLightLocal *lightDef,
							const idMaterial *shader, srfTriangles_t *tri, bool noSelfShadow, const idScreenRect &scissor ) {
	if ( !tri || !shader ) {
		return;
	}
	// view weapons are drawn with a depth hack and never cast shadows
	if ( vEntity->weaponDepthHack ) {
		return;
	}

	const idRenderEntityLocal *entityDef = vEntity->entityDef;

	// check for view specific shadow suppression (player shadows, etc)
	if ( !r_skipSuppress.GetBool() ) {
		if ( entityDef->parms.suppressShadowInViewID &&
			entityDef->parms.suppressShadowInViewID == tr.viewDef->renderView.viewID ) {
			return;
		}
		if ( entityDef->parms.suppressShadowInLightID &&
			entityDef->parms.suppressShadowInLightID == lightDef->parms.lightId ) {
			return;
		}
	}

	// the shadow map is rendered from the original surface vertexes
	if ( !tri->ambientCache ) {
		if ( !R_CreateAmbientCache( tri, shader->ReceivesLighting() ) ) {
			return;
		}
	}
	vertexCache.Touch( tri->ambientCache );

	if ( !tri->indexCache && r_useIndexBuffers.GetBool() ) {
		vertexCache.Alloc( tri->indexes, tri->numIndexes * sizeof( tri->indexes[0] ), &tri->indexCache, true );
	}
	if ( tri->indexCache ) {
		vertexCache.Touch( tri->indexCache );
	}

	const idMaterial *linkShader = shader;
	R_GlobalShaderOverride( &linkShader );

	// NOSELFSHADOW surfaces cast shadows on other surfaces only, like the stencil path's localShadows
	R_LinkLightSurf( noSelfShadow ? &vLight->shadowMapLocalCasters : &vLight->shadowMapCasters,
		tri, vEntity, lightDef, linkShader, scissor, false );
}

/*
====================================================================

  Decals

====================================================================
*/

/*
==================
R_MeshDecals_IsDecalMaterial

True for lit decal materials that the mesh decal pass replaces.
==================
*/
bool R_MeshDecals_IsDecalMaterial( const idMaterial *material ) {
	if ( !material ) {
		return false;
	}
	const int mode = material->GetMeshDecalMode();
	if ( mode < 0 ) {
		return false;
	}
	// only materials that receive light passes in the original renderer
	if ( !material->IsDrawn() || !material->ReceivesLighting() ) {
		return false;
	}
	// Code Modification - Spectrum Lights: "invisible ink" (hell symbols that only a light of the same spectrum
	// reveals) can't go into the G-buffer, which every light shines on, so the symbols showed all the time. The
	// forward interactions draw them: the front end only links them to lights of their spectrum.
	if ( material->Spectrum() != 0 && material->Coverage() == MC_TRANSLUCENT ) {
		return false;
	}
	// End of Code Modification - Spectrum Lights
	// geometry the decal pass can't represent (or that has its own interaction shader)
	if ( material->Deform() != DFRM_NONE || material->HasGui() || material->GetSort() == SS_SUBVIEW
		|| material->GetSort() >= SS_POST_PROCESS || material->GetVirtualTexture() ) {
		return false;
	}
	if ( mode > 0 ) {
		return true;
	}
	return material->TestMaterialFlag( MF_POLYGONOFFSET ) && material->GetSort() == SS_DECAL;
}

// Code Modification - Additive Decals
/*
====================
R_DecalAdds

Doom 3 only ever adds the light of translucent surfaces to the picture, whatever their alpha. Wall letters and logos count on
it: their textures have no alpha, only a black background, which covered the wall when it was blended like other decals. So
these add their colors to those of the surface. Materials written for this renderer (meshDecal, pbrParms,
decalTransmittance) have an alpha and are blended with it.
====================
*/
bool R_DecalAdds( const idMaterial *material ) {
	return R_MeshDecals_IsDecalMaterial( material ) && material->Coverage() == MC_TRANSLUCENT && material->GetMeshDecalMode() == 0
		&& !material->HasPBR() && !material->HasDecalTransmittance();
}
// End of Code Modification - Additive Decals

// Code Modification - Joined Decals
idCVar r_vkDecalJoin( "r_vkDecalJoin", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"overlapping wet decals (lit decal materials with a pbrParms roughness up to 0.35, like blood) merge into one layer instead of being stacked" );

// Code Modification - Decal Transmittance
/*
====================
R_DecalTransmits

Decals that tint the surface below instead of covering it (decalTransmittance).
====================
*/
bool R_DecalTransmits( const idMaterial *material ) {
	return R_MeshDecals_IsDecalMaterial( material ) && material->HasDecalTransmittance();
}
// End of Code Modification - Decal Transmittance

/*
====================
R_DecalJoins

Liquids: the gore materials and the level blood that the remaster tool converts have pbrParms 0.05 - 0.18.
====================
*/
bool R_DecalJoins( const idMaterial *material ) {
	// Code Modification - Decal Transmittance: always, as tints multiply and that has no order to begin with
	if ( R_DecalTransmits( material ) ) {
		return true;
	}
	// End of Code Modification - Decal Transmittance
	if ( !r_vkDecalJoin.GetBool() || !R_MeshDecals_IsDecalMaterial( material ) ) {
		return false;
	}
	const float roughness = material->GetPBRRoughness();
	return roughness >= 0.0f && roughness <= 0.35f && material->GetPBRMetalness() <= 0.0f;
}
// End of Code Modification - Joined Decals

/*
====================================================================

  Skin subsurface scattering (Vulkan: vk_sss.cpp)

====================================================================
*/

idCVar r_sss( "r_sss", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Screen space subsurface scattering for skin: light bleeds softly through skin materials (\"subsurface\" keyword or r_sssAutoMaterials), with the red reaching furthest. GPU cost: two separable blur passes after deferred lighting that only do work on skin pixels" );
idCVar r_sssStrength( "r_sssStrength", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Overall amount of subsurface scattering (0 = none, 1 = the full skin profile)", 0.0f, 2.0f );
idCVar r_sssWidth( "r_sssWidth", "0.35", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Largest distance light travels under the skin, in world units (1 unit = about 1 inch); materials scale it with subsurfaceParms", 0.0f, 4.0f );
idCVar r_sssQuality( "r_sssQuality", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Samples of the scattering kernel per pass: 1 = 7, 2 = 11, 3 = 17, 4 = 25 (cost scales linearly)", 1, 4 );
idCVar r_sssDepthTolerance( "r_sssDepthTolerance", "2.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Depth difference, in multiples of the scatter width, at which a neighboring pixel stops contributing (keeps the light from bleeding over silhouettes)", 0.1f, 16.0f );
idCVar r_sssSkinTone( "r_sssSkinTone", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "For automatically detected materials (r_sssAutoMaterials), only texels whose diffuse color is a skin tone scatter, so clothes, hair and armor in the same texture stay sharp" );
idCVar r_sssDebug( "r_sssDebug", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = show the subsurface scattering mask (red = strength, green = width)", 0, 1 );

// End of Code Modification - Vulkan Renderer Stage 12
