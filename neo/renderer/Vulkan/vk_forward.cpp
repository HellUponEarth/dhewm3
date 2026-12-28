/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
The light interactions are adapted from id Software's renderer/tr_render.cpp.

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

// Code Modification - Vulkan Renderer Stage 6 ////////////////////////////////////////////////////////
// Forward lighting of translucent surfaces.
//
// Translucent surfaces (glass, energy fields, liquids) are not in the visibility buffer, so the deferred
// lighting pass never sees them. The old renderer drew their light interactions as extra additive passes
// before their ambient stages (vLight->translucentInteractions, depth func less). This file does the same
// on the frame list after the lit image is composited: one draw per light stage and interaction of the
// surface (the decomposition of RB_CreateSingleDrawInteractions, ported here so it survives the removal
// of the old back end), shaded by forward_interaction.frag with the deferred pass's math and, unlike the
// old renderer, with ray traced shadows from the view's TLAS (r_vkTranslucentShadows).
//
// Cost: one draw per light stage and interaction of each lit translucent surface in the light, as in the
// old renderer; a shadow ray per pixel of those draws. Scenes without lit translucent surfaces pay nothing.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkTranslucentLighting( "r_vkTranslucentLighting", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: light translucent surfaces (glass, liquids) with forward interaction passes" );
idCVar r_vkTranslucentShadows( "r_vkTranslucentShadows", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: ray traced shadows on lit translucent surfaces (the old renderer never shadowed them)" );

extern idCVar r_vkShadows;
extern idCVar r_vkShadowBias;
extern idCVar r_vkShadowBiasScale;

// tr_render.cpp: a surface stage's image, texture matrix and clamped color
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						   idImage **image, idVec4 matrix[2], float color[4] );

// draws per frame of the forward pass; NVRHI keeps the constant buffer versions of all frames in flight
static const uint32_t VK_MAX_FORWARD_DRAWS = 8192;

// must match ForwardBlock in shaders/forward_common.glsl (std140)
typedef struct {
	float		mvp[16];
	float		clipPlane[4];
	float		modelRows[3][4];
	float		localLightOrigin[4];
	float		localViewOrigin[4];
	float		globalLightOrigin[4];
	float		lightProject[4][4];
	float		bumpMatrix[2][4];
	float		diffuseMatrix[2][4];
	float		specularMatrix[2][4];
	float		diffuseColor[4];
	float		specularColor[4];
	uint32_t	textures0[4];		// light image, falloff, bump, diffuse
	uint32_t	textures1[4];		// specular, VK_FORWARD_* flags, vertex color mode, unused
	float		shadow[4];
} vkForwardUniforms_t;

const uint32_t VK_FORWARD_AMBIENT	= 1;
const uint32_t VK_FORWARD_SHADOWS	= 2;
const uint32_t VK_FORWARD_SPECULAR	= 4;
const uint32_t VK_FORWARD_WORLD_SHADOWS	= 8;	// Code Modification - Quake 4 Vulkan
const uint32_t VK_FORWARD_LINEAR			= 16;	// Code Modification - Linear Light

enum {
	VK_FORWARD_VERTEX_COLOR_IGNORE,
	VK_FORWARD_VERTEX_COLOR_MODULATE,
	VK_FORWARD_VERTEX_COLOR_INVERSE
};

// the old renderer's drawInteraction_t, reduced to what the forward pass needs
typedef struct {
	idImage *			lightImage;
	idImage *			bumpImage;
	idImage *			diffuseImage;
	idImage *			specularImage;
	idVec4				diffuseColor;
	idVec4				specularColor;
	stageVertexColor_t	vertexColor;
	idVec4				lightProjection[4];
	idVec4				bumpMatrix[2];
	idVec4				diffuseMatrix[2];
	idVec4				specularMatrix[2];
} vkInteraction_t;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				vs;
	nvrhi::ShaderHandle				packedVS;	// Code Modification - Packed Vertexes
	nvrhi::ShaderHandle				ps;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::BufferHandle				cb;
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle> pipelines;	// by cull mode and depth bias
	nvrhi::IFramebuffer *			pipelinesFor;

	// binding set of the scene buffers and TLAS it was made for
	nvrhi::BindingSetHandle			set;
	const void *					setKey[8];

	// the light and surface being drawn
	const viewLight_t *				vLight;
	const drawSurf_t *				surf;
	idVec3							localLightOrigin;
	idVec3							localViewOrigin;
	bool							ambient;
	bool							allowSpecular;
	bool							shadows;
	int								draws;
	uint64_t						drawsSerial;
} vkf;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_ForwardShader( const char *name, nvrhi::ShaderType type, bool packedInput = false ) {	// Code Modification - Packed Vertexes: + packedInput
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name, packedInput );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

void VK_Forward_Init( void ) {
	memset( vkf.setKey, 0, sizeof( vkf.setKey ) );
	vkf.pipelinesFor = NULL;
	vkf.draws = 0;
	vkf.drawsSerial = 0;
	vkf.initialized = false;
	if ( !vkr.rayQuery ) {
		return;
	}
	vkf.vs = VK_ForwardShader( "forward_interaction.vert", nvrhi::ShaderType::Vertex );
	vkf.packedVS = VK_ForwardShader( "forward_interaction.vert", nvrhi::ShaderType::Vertex, true );	// Code Modification - Packed Vertexes
	vkf.ps = VK_ForwardShader( "forward_interaction.frag", nvrhi::ShaderType::Pixel );
	if ( !vkf.vs || !vkf.ps ) {
		return;
	}

	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::All;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::VolatileConstantBuffer( 0 ) );
	for ( int i = 11; i <= 16; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	vkf.layout = vkr.device->createBindingLayout( layout );

	nvrhi::BufferDesc cbDesc;
	cbDesc.setByteSize( sizeof( vkForwardUniforms_t ) ).setIsConstantBuffer( true ).setIsVolatile( true )
		.setMaxVersions( VK_MAX_FORWARD_DRAWS * ( VK_MAX_FRAMES + 1 ) ).setDebugName( "forward interaction uniforms" );
	vkf.cb = vkr.device->createBuffer( cbDesc );
	vkf.initialized = vkf.layout && vkf.cb;
}

void VK_Forward_Shutdown( void ) {
	vkf.initialized = false;
	vkf.set = nullptr;
	memset( vkf.setKey, 0, sizeof( vkf.setKey ) );
	vkf.pipelines.clear();
	vkf.pipelinesFor = NULL;
	vkf.cb = nullptr;
	vkf.layout = nullptr;
	vkf.ps = nullptr;
	vkf.vs = nullptr;
	vkf.packedVS = nullptr;	// Code Modification - Packed Vertexes
}

/*
================================================================================================

	Pipelines and bindings

================================================================================================
*/

// additive, depth tested (less) without depth writes: the old renderer's translucent interaction state
static nvrhi::IGraphicsPipeline *VK_ForwardPipeline( nvrhi::RasterCullMode cull, int biasIndex, bool packed ) {	// Code Modification - Packed Vertexes: + packed
	if ( vkf.pipelinesFor != vkr.backFramebuffer.Get() ) {
		vkf.pipelines.clear();
		vkf.pipelinesFor = vkr.backFramebuffer.Get();
	}
	uint32_t key = (uint32_t)cull | ( (uint32_t)biasIndex << 4 ) | ( packed ? 0x80000000u : 0u );
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle>::iterator it = vkf.pipelines.find( key );
	if ( it != vkf.pipelines.end() ) {
		return it->second;
	}
	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setInputLayout( VK_Backend_StageInput( packed ) );
	desc.setVertexShader( packed ? vkf.packedVS : vkf.vs );
	desc.setPixelShader( vkf.ps );
	desc.addBindingLayout( vkf.layout );
	desc.addBindingLayout( VK_BindlessLayout() );

	nvrhi::RenderState &rs = desc.renderState;
	rs.blendState.targets[0].enableBlend().setSrcBlend( nvrhi::BlendFactor::One ).setDestBlend( nvrhi::BlendFactor::One )
		.setSrcBlendAlpha( nvrhi::BlendFactor::Zero ).setDestBlendAlpha( nvrhi::BlendFactor::One );
	rs.depthStencilState.setDepthTestEnable( true ).setDepthWriteEnable( false ).setDepthFunc( nvrhi::ComparisonFunc::Less )
		.setStencilEnable( false );
	rs.rasterState.setCullMode( cull ).setFrontCounterClockwise( true ).setDepthClipEnable( true ).setScissorEnable( true );
	if ( biasIndex > 0 ) {
		float factor, units;
		VK_Backend_GetDepthBias( biasIndex, &factor, &units );
		rs.rasterState.setSlopeScaleDepthBias( factor );
		rs.rasterState.setDepthBias( (int)units );
	}
	nvrhi::GraphicsPipelineHandle pipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
	if ( !pipeline ) {
		common->Warning( "Vulkan: creating a forward interaction pipeline failed" );
	}
	vkf.pipelines[key] = pipeline;
	return pipeline;
}

static nvrhi::IBindingSet *VK_ForwardSet( nvrhi::rt::IAccelStruct *tlas ) {
	nvrhi::IBuffer *buffers[6] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
		VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
	const void *key[8] = { buffers[0], buffers[1], buffers[2], buffers[3], buffers[4], buffers[5], tlas, vkf.cb.Get() };
	for ( int i = 0; i < 6; i++ ) {
		if ( !buffers[i] ) {
			return NULL;
		}
	}
	if ( vkf.set && !memcmp( key, vkf.setKey, sizeof( key ) ) ) {
		return vkf.set;
	}
	nvrhi::BindingSetDesc desc;
	desc.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkf.cb ) );
	for ( int i = 0; i < 6; i++ ) {
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, buffers[i] ) );
	}
	desc.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		desc.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	vkf.set = vkr.device->createBindingSet( desc, vkf.layout );
	memcpy( vkf.setKey, key, sizeof( key ) );
	return vkf.set;
}

/*
================================================================================================

	Interactions

================================================================================================
*/

static void VK_CopyVec4( float dst[4], const idVec4 &v ) {
	dst[0] = v[0];
	dst[1] = v[1];
	dst[2] = v[2];
	dst[3] = v[3];
}

// a 2D image as a bindless code; cube and 3D images (not valid here) become the fallback
static uint32_t VK_ForwardTextureCode( idImage *image, idImage *fallback ) {
	if ( !image ) {
		image = fallback;
	}
	image->Bind();	// loads it and puts it into the bindless table
	vkTextureRef_t ref = VK_GetTexture( image->texnum );
	if ( ref.cube || ref.is3D ) {
		fallback->Bind();
		ref = VK_GetTexture( fallback->texnum );
	}
	return (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
}

// RB_ARB2_DrawInteraction for the forward pass: one draw of the surface with one interaction
static void VK_DrawForwardInteraction( const vkInteraction_t &din, nvrhi::IBindingSet *set ) {
	if ( vkf.draws >= (int)VK_MAX_FORWARD_DRAWS ) {
		return;		// the constant buffer ring is exhausted, drop the rest of the frame
	}
	const drawSurf_t *surf = vkf.surf;
	const viewDef_t *view = VK_Backend_View();
	vkForwardUniforms_t u;
	memset( &u, 0, sizeof( u ) );
	VK_Backend_SurfaceMVP( surf, u.mvp );
	if ( view->numClipPlanes ) {
		idPlane plane;
		R_GlobalPlaneToLocal( surf->space->modelMatrix, view->clipPlanes[0], plane );
		for ( int i = 0; i < 4; i++ ) {
			u.clipPlane[i] = plane[i];
		}
	} else {
		u.clipPlane[3] = 1.0f;
	}
	const float *m = surf->space->modelMatrix;
	for ( int r = 0; r < 3; r++ ) {
		u.modelRows[r][0] = m[r];
		u.modelRows[r][1] = m[4 + r];
		u.modelRows[r][2] = m[8 + r];
		u.modelRows[r][3] = m[12 + r];
	}
	u.localLightOrigin[0] = vkf.localLightOrigin.x;
	u.localLightOrigin[1] = vkf.localLightOrigin.y;
	u.localLightOrigin[2] = vkf.localLightOrigin.z;
	u.localViewOrigin[0] = vkf.localViewOrigin.x;
	u.localViewOrigin[1] = vkf.localViewOrigin.y;
	u.localViewOrigin[2] = vkf.localViewOrigin.z;
	u.localViewOrigin[3] = 1.0f;
	u.globalLightOrigin[0] = vkf.vLight->globalLightOrigin.x;
	u.globalLightOrigin[1] = vkf.vLight->globalLightOrigin.y;
	u.globalLightOrigin[2] = vkf.vLight->globalLightOrigin.z;
	for ( int i = 0; i < 4; i++ ) {
		VK_CopyVec4( u.lightProject[i], din.lightProjection[i] );
	}
	for ( int i = 0; i < 2; i++ ) {
		VK_CopyVec4( u.bumpMatrix[i], din.bumpMatrix[i] );
		VK_CopyVec4( u.diffuseMatrix[i], din.diffuseMatrix[i] );
		VK_CopyVec4( u.specularMatrix[i], din.specularMatrix[i] );
	}
	VK_CopyVec4( u.diffuseColor, din.diffuseColor );
	VK_CopyVec4( u.specularColor, din.specularColor );
	u.textures0[0] = VK_ForwardTextureCode( din.lightImage, globalImages->whiteImage );
	u.textures0[1] = VK_ForwardTextureCode( vkf.vLight->falloffImage, globalImages->whiteImage );
	u.textures0[2] = VK_ForwardTextureCode( din.bumpImage, globalImages->flatNormalMap );
	u.textures0[3] = VK_ForwardTextureCode( din.diffuseImage, globalImages->blackImage );
	u.textures1[0] = VK_ForwardTextureCode( din.specularImage, globalImages->blackImage );
	u.textures1[1] = ( vkf.ambient ? VK_FORWARD_AMBIENT : 0 ) | ( vkf.shadows ? VK_FORWARD_SHADOWS : 0 )
		| ( vkf.allowSpecular && din.specularImage != globalImages->blackImage ? VK_FORWARD_SPECULAR : 0 )
		| ( vkf.vLight && vkf.vLight->q4NoDynamicShadows ? VK_FORWARD_WORLD_SHADOWS : 0 )
		| ( VK_LinearLight() ? VK_FORWARD_LINEAR : 0 );	// Code Modification - Quake 4 Vulkan
	switch ( din.vertexColor ) {
		case SVC_MODULATE:			u.textures1[2] = VK_FORWARD_VERTEX_COLOR_MODULATE; break;
		case SVC_INVERSE_MODULATE:	u.textures1[2] = VK_FORWARD_VERTEX_COLOR_INVERSE; break;
		default:					u.textures1[2] = VK_FORWARD_VERTEX_COLOR_IGNORE; break;
	}
	u.shadow[0] = r_vkShadowBias.GetFloat();
	u.shadow[1] = r_vkShadowBiasScale.GetFloat();
	u.shadow[2] = VK_LampRadius( vkf.vLight );	// Code Modification - Lamp Sizes

	const idMaterial *material = surf->material;
	float polygonOffset = material->TestMaterialFlag( MF_POLYGONOFFSET ) ? material->GetPolygonOffset() : 0.0f;
	nvrhi::IGraphicsPipeline *pipeline = VK_ForwardPipeline( VK_Backend_CullMode( material->GetCullType() ),
		VK_Backend_DepthBiasIndex( polygonOffset ), VK_Backend_PackedSurface( surf, false ) );	// Code Modification - Packed Vertexes
	if ( VK_Backend_DrawSurfaceWith( surf, pipeline, set, vkf.cb, &u, sizeof( u ), false ) ) {
		vkf.draws++;
	}
}

// RB_SubmittInteraction
static void VK_SubmitInteraction( vkInteraction_t &din, nvrhi::IBindingSet *set ) {
	if ( !din.bumpImage ) {
		return;
	}
	if ( !din.diffuseImage || r_skipDiffuse.GetBool() ) {
		din.diffuseImage = globalImages->blackImage;
	}
	if ( !din.specularImage || r_skipSpecular.GetBool() || vkf.ambient ) {
		din.specularImage = globalImages->blackImage;
	}
	if ( r_skipBump.GetBool() ) {
		din.bumpImage = globalImages->flatNormalMap;
	}
	// if we wouldn't draw anything, don't draw
	bool diffuse = ( din.diffuseColor[0] > 0 || din.diffuseColor[1] > 0 || din.diffuseColor[2] > 0 ) && din.diffuseImage != globalImages->blackImage;
	bool specular = ( din.specularColor[0] > 0 || din.specularColor[1] > 0 || din.specularColor[2] > 0 ) && din.specularImage != globalImages->blackImage;
	if ( diffuse || specular ) {
		VK_DrawForwardInteraction( din, set );
	}
}

// RB_CreateSingleDrawInteractions: every light stage times every bump / diffuse / specular group
static void VK_SurfaceInteractions( const drawSurf_t *surf, nvrhi::IBindingSet *set ) {
	const idMaterial *surfaceShader = surf->material;
	const float *surfaceRegs = surf->shaderRegisters;
	const viewLight_t *vLight = vkf.vLight;
	const idMaterial *lightShader = vLight->lightShader;
	const float *lightRegs = vLight->shaderRegisters;
	if ( !surf->geo || !surf->geo->ambientCache || !surfaceRegs ) {
		return;
	}
	vkf.surf = surf;
	R_GlobalPointToLocal( surf->space->modelMatrix, vLight->globalLightOrigin, vkf.localLightOrigin );
	R_GlobalPointToLocal( surf->space->modelMatrix, VK_Backend_View()->renderView.vieworg, vkf.localViewOrigin );

	// the base projections may be modified by texture matrix on light stages
	idPlane lightProject[4];
	for ( int i = 0; i < 4; i++ ) {
		R_GlobalPlaneToLocal( surf->space->modelMatrix, vLight->lightProject[i], lightProject[i] );
	}

	int noSpecVar = r_supportNoSpecular.GetInteger();
	bool allowNoSpecular = noSpecVar == 1 || ( noSpecVar == -1 && tr.allowNoSpecular );
	// Code Modification - Render Thread: render snapshot, the lightDef may be gone (r_renderThread)
	bool lightNoSpecular = allowNoSpecular && vLight->noSpecular;

	vkInteraction_t din;
	for ( int lightStageNum = 0; lightStageNum < lightShader->GetNumStages(); lightStageNum++ ) {
		const shaderStage_t *lightStage = lightShader->GetStage( lightStageNum );
		if ( !lightRegs[ lightStage->conditionRegister ] ) {
			continue;
		}
		memset( &din, 0, sizeof( din ) );
		din.lightImage = VK_LightStageImage( vLight, lightStage->texture.image );	// Code Modification - Flashlight Beam
		for ( int i = 0; i < 4; i++ ) {
			din.lightProjection[i] = idVec4( lightProject[i][0], lightProject[i][1], lightProject[i][2], lightProject[i][3] );
		}
		if ( lightStage->texture.hasMatrix ) {
			float lightTextureMatrix[16];
			RB_GetShaderTextureMatrix( lightRegs, &lightStage->texture, lightTextureMatrix );
			RB_BakeTextureMatrixIntoTexgen( reinterpret_cast<class idPlane *>( din.lightProjection ), lightTextureMatrix );
		}
		din.bumpMatrix[0].Set( 1, 0, 0, 0 );
		din.bumpMatrix[1].Set( 0, 1, 0, 0 );
		din.diffuseMatrix[0].Set( 1, 0, 0, 0 );
		din.diffuseMatrix[1].Set( 0, 1, 0, 0 );
		din.specularMatrix[0].Set( 1, 0, 0, 0 );
		din.specularMatrix[1].Set( 0, 1, 0, 0 );
		din.vertexColor = SVC_IGNORE;

		// the light scale of the old back end (backEnd.lightScale = r_lightScale)
		float lightColor[4];
		for ( int i = 0; i < 3; i++ ) {
			lightColor[i] = r_lightScale.GetFloat() * lightRegs[ lightStage->color.registers[i] ];
		}
		lightColor[3] = lightRegs[ lightStage->color.registers[3] ];

		for ( int surfaceStageNum = 0; surfaceStageNum < surfaceShader->GetNumStages(); surfaceStageNum++ ) {
			const shaderStage_t *surfaceStage = surfaceShader->GetStage( surfaceStageNum );
			if ( !surfaceRegs[ surfaceStage->conditionRegister ] ) {
				continue;
			}
			switch ( surfaceStage->lighting ) {
				case SL_BUMP:
					// draw any previous interaction
					VK_SubmitInteraction( din, set );
					din.diffuseImage = NULL;
					din.specularImage = NULL;
					R_SetDrawInteraction( surfaceStage, surfaceRegs, &din.bumpImage, din.bumpMatrix, NULL );
					break;
				case SL_DIFFUSE:
					if ( din.diffuseImage ) {
						VK_SubmitInteraction( din, set );
					}
					R_SetDrawInteraction( surfaceStage, surfaceRegs, &din.diffuseImage, din.diffuseMatrix, din.diffuseColor.ToFloatPtr() );
					for ( int i = 0; i < 4; i++ ) {
						din.diffuseColor[i] *= lightColor[i];
					}
					din.vertexColor = surfaceStage->vertexColor;
					break;
				case SL_SPECULAR:
					if ( din.specularImage ) {
						VK_SubmitInteraction( din, set );
					}
					// lights with the nospecular parm (where the map or the user allows it)
					if ( !lightNoSpecular ) {
						R_SetDrawInteraction( surfaceStage, surfaceRegs, &din.specularImage, din.specularMatrix, din.specularColor.ToFloatPtr() );
						for ( int i = 0; i < 4; i++ ) {
							din.specularColor[i] *= lightColor[i];
						}
						din.vertexColor = surfaceStage->vertexColor;
					}
					break;
				default:
					break;	// ambient stages are drawn by the shader passes
			}
		}
		// draw the final interaction
		VK_SubmitInteraction( din, set );
	}
}

void VK_Forward_DrawTranslucentInteractions( const viewDef_t *view ) {
	if ( !vkf.initialized || !r_vkTranslucentLighting.GetBool() || r_skipInteractions.GetBool() || r_skipTranslucent.GetBool() ) {
		return;
	}
	if ( vkf.drawsSerial != vkr.frameSerial ) {
		vkf.drawsSerial = vkr.frameSerial;
		vkf.draws = 0;
	}
	bool haveTlas;
	nvrhi::rt::IAccelStruct *tlas = VK_Lighting_FrameTlas( &haveTlas );
	if ( !tlas ) {
		return;
	}
	nvrhi::IBindingSet *set = NULL;
	for ( const viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
		const idMaterial *lightShader = vLight->lightShader;
		if ( lightShader->IsFogLight() || lightShader->IsBlendLight() || !vLight->translucentInteractions ) {
			continue;
		}
		if ( !set ) {
			set = VK_ForwardSet( tlas );
			if ( !set ) {
				return;
			}
		}
		vkf.vLight = vLight;
		vkf.ambient = lightShader->IsAmbientLight();
		vkf.allowSpecular = !r_skipSpecular.GetBool() && !vkf.ambient;
		// the deferred pass's rule: the front end leaves the caster lists empty when nothing may shadow
		vkf.shadows = haveTlas && r_vkShadows.GetBool() && r_vkTranslucentShadows.GetBool() && !vkf.ambient
			&& ( vLight->shadowMapCasters || vLight->shadowMapLocalCasters ) && !vLight->fillShadows;	// Code Modification - Fill Light Shadows: + fillShadows
		for ( const drawSurf_t *surf = vLight->translucentInteractions; surf; surf = surf->nextOnLight ) {
			VK_SurfaceInteractions( surf, set );
		}
	}
}
// End of Code Modification - Vulkan Renderer Stage 6 /////////////////////////////////////////////////
