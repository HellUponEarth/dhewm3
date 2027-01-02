/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Real-time reflections on glass (r_vkGlassReflections).
//
// Glass is translucent, so the deferred reflections (vk_reflections.cpp) never see it: windows, booths and
// display covers kept Doom 3's static cube maps of rooms that aren't there. This pass draws in their place, with the
// blend mode and tint of the material stage it replaces, and traces one mirror ray per pixel from the pane
// (glass_reflect.frag). GlassReflections.cpp says which materials are glass and collects what a pane mirrors from outside
// of the view.
//
// It needs the ray tracing world and the GI's radiance cache (r_vkRayTracing, r_vkGI). Without them, and with the cvar at
// 0, VK_Glass_Draw() draws nothing and the caller draws the original stage.
//
// Windows (r_vkGlassDetail, R_IsWindowGlass) are drawn whole instead: the picture behind the pane is copied and
// comes back bent, dimmed by dirt and blurred where the edges are frosted. Dirt and frost are laid out in the space
// of the object, so they stick to a moving door. The dirt comes from r_vkGlassDirtTexture when that file is there; the
// rest, and the dirt without it, is computed in the shader.
//
// Other see-through surfaces that lamps light (r_vkTranslucentBounce, VK_Glass_DrawLitSurface): plastic sheets, tinted
// panes, tubes and tanks. vk_forward.cpp gave them their lamps and nothing else, so in a room that is lit by its bounce light
// they stayed black, and none of them mirrored anything. The same shader adds the bounce light of the irradiance volumes to
// their diffuse texture and, where the material has a specular map, a mirror ray scaled by it (r_vkTranslucentReflections).
//
// Cost: a window copies its pixels, traces four short rays to find its edges and reads the picture up to 13 times
// where it is frosted, once elsewhere. For all glass: one ray, one to four hash table searches and two texture reads per pixel of glass, and the light of the
// mirrored surfaces (a cache entry per 25 cm cell, up to four shadow rays every r_vkGICacheReshade frames). Views without
// glass pay nothing. A lit see-through surface: 8 probe reads per pixel, and the mirror ray with what follows it when it has a
// specular map; none of that with r_vkTranslucentBounce 0.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkGlassReflectBase( "r_vkGlassReflectBase", "0.15", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of the light that glass reflects when seen straight on (real window glass: 0.08); it rises to 1 at grazing angles", 0.0f, 1.0f );
idCVar r_vkGlassReflectIntensity( "r_vkGlassReflectIntensity", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the reflections on glass", 0.0f, 8.0f );
idCVar r_vkGlassClean( "r_vkGlassClean", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much clean glass reflects: 0 = only the smudges on a pane, as in 2004, 1 = the whole pane", 0.0f, 1.0f );
idCVar r_vkGlassReflectScreen( "r_vkGlassReflectScreen", "1", CVAR_RENDERER | CVAR_BOOL,
	"glass reflections take what is on screen from the lit picture, 0 = always from the radiance cache" );

idCVar r_vkGlassRefract( "r_vkGlassRefract", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "how far windows bend the view through them", 0.0f, 8.0f );
idCVar r_vkGlassDirt( "r_vkGlassDirt", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "amount of dirt on windows", 0.0f, 3.0f );
idCVar r_vkGlassDirtSize( "r_vkGlassDirtSize", "20", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"world units that one tile of r_vkGlassDirtTexture covers (20 = half a meter)", 1.0f, 1024.0f );
idCVar r_vkGlassFrost( "r_vkGlassFrost", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "strength of the frosted edges of windows", 0.0f, 1.0f );
idCVar r_vkGlassFrostWidth( "r_vkGlassFrostWidth", "9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "width of the frosted edges of windows (world units)", 0.5f, 32.0f );

// a mirror ray and four frame rays per pixel make a window that fills the screen
// one of the most expensive things to look at
idCVar r_vkGlassSharedRays( "r_vkGlassSharedRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"glass: every 2x2 pixels share the rays of one (mirror image at half resolution, everything else stays sharp), 0 = rays for every pixel" );

idCVar r_vkTranslucentBounce( "r_vkTranslucentBounce", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"see-through surfaces that lamps light also get the bounce light (needs r_vkGI and r_vkRayTracing), 0 = their lamps only" );
idCVar r_vkTranslucentReflections( "r_vkTranslucentReflections", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"see-through surfaces with a specular map mirror the room, one ray per pixel (needs r_vkTranslucentBounce), 0 = no mirror image" );

extern idCVar r_vkReflRayLength;

// windows copy the picture behind them: most pixels a view copies, in screens. Windows after that only reflect.
static const float VK_GLASS_COPY_SCREENS = 4.0f;

// draws per frame; NVRHI keeps the constant buffer versions of all frames in flight
static const uint32_t VK_MAX_GLASS_DRAWS = 1024;

// must match GlassBlock in shaders/glass_common.glsl (std140)
typedef struct {
	float		mvp[16];
	float		clipPlane[4];
	float		modelRows[3][4];
	float		color[4];
	float		vertexColorScale[4];
	float		vertexColorAdd[4];
	float		bumpMatrix[2][4];
	float		params[4];
	uint32_t	options[4];
	float		window[4];
	float		copyRect[4];
	float		shine[4];
	float		sceneOffset[4];
	float		dirtScale[4];
	float		diffuseMatrix[2][4];
	float		specularMatrix[2][4];
	float		diffuseColor[4];
	float		specularColor[4];
	uint32_t	surface[4];
} vkGlassUniforms_t;

const uint32_t VK_GLASS_BUMP	= 1;
const uint32_t VK_GLASS_VOLUMES	= 2;
const uint32_t VK_GLASS_PROBES	= 4;
const uint32_t VK_GLASS_SCREEN	= 8;
const uint32_t VK_GLASS_WINDOW	= 16;
const uint32_t VK_GLASS_MASKED	= 32;
const uint32_t VK_GLASS_DIRTMAP	= 64;
const uint32_t VK_GLASS_SHARED	= 128;
const uint32_t VK_GLASS_SURFACE	= 256;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				vs;
	nvrhi::ShaderHandle				packedVS;
	nvrhi::ShaderHandle				ps;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::BufferHandle				cb;
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle>	pipelines;	// by cull mode, depth bias and source blend

	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;

	const viewDef_t *				view;		// the view that glass can be drawn in, NULL: none
	uint32_t						viewFlags;
	float							pixelAngle;	// width of a pixel at distance 1
	uint32_t						draws;
	uint64_t						drawsSerial;

	nvrhi::TextureHandle			behind;		// copy of the picture so far, where a window is about to be drawn
	float							copyBudget;	// pixels left for this view
} vkgl;

/*
================================================================================================

	Bindings

================================================================================================
*/

/*
====================
VK_Glass_FillSet

	Everything the shader reads; returns whether the reflection probes are valid for the view
====================
*/
static bool VK_Glass_FillSet( nvrhi::BindingSetDesc &d, nvrhi::IBuffer *lightingConstants, nvrhi::ITexture *litImage,
							  nvrhi::ITexture *viewDepth, nvrhi::rt::IAccelStruct *tlas ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 3, vkgl.cb ) );
	VK_GI_WorldItems( d );
	const bool probes = VK_Reflections_ProbeItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, viewDepth ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 24, litImage ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25, vkgl.behind ) );
	VK_AddSceneItems( d, tlas );
	VK_AddSamplers( d );
	return probes;
}

/*
====================
VK_Glass_Layout
====================
*/
static nvrhi::BindingLayoutHandle VK_Glass_Layout( void ) {
	nvrhi::BindingLayoutDesc layout = VK_LayoutDesc( nvrhi::ShaderType::All );
	for ( int i = 0; i <= 2; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( i ) );	// lighting, GI, reflections
	}
	layout.addItem( nvrhi::BindingLayoutItem::VolatileConstantBuffer( 3 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	VK_AddSceneLayout( layout );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 19 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 20 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 22 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 24 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 25 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 26 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 27 ) );
	for ( int i = 1; i <= 4; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( i ) );	// the radiance cache
	}
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	return vkr.device->createBindingLayout( layout );
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Glass_Init
====================
*/
void VK_Glass_Init( void ) {
	vkgl.initialized = false;
	vkgl.view = NULL;
	vkgl.draws = 0;
	vkgl.drawsSerial = 0;
	if ( !vkr.rayQuery ) {
		return;
	}
	vkgl.vs = VK_LoadShader( "glass_reflect.vert", nvrhi::ShaderType::Vertex );
	vkgl.packedVS = VK_LoadShader( "glass_reflect.vert", nvrhi::ShaderType::Vertex, true );
	vkgl.ps = VK_LoadShader( "glass_reflect.frag", nvrhi::ShaderType::Pixel );
	if ( !vkgl.vs || !vkgl.ps ) {
		return;
	}
	vkgl.layout = VK_Glass_Layout();
	nvrhi::BufferDesc cbDesc;
	cbDesc.setByteSize( sizeof( vkGlassUniforms_t ) ).setIsConstantBuffer( true ).setIsVolatile( true )
		.setMaxVersions( VK_MAX_GLASS_DRAWS * ( VK_MAX_FRAMES + 1 ) ).setDebugName( "glass uniforms" );
	vkgl.cb = vkr.device->createBuffer( cbDesc );
	vkgl.initialized = vkgl.layout && vkgl.cb;
}

/*
====================
VK_Glass_Shutdown
====================
*/
void VK_Glass_Shutdown( void ) {
	vkgl.initialized = false;
	vkgl.view = NULL;
	vkgl.set = nullptr;
	vkgl.behind = nullptr;
	vkgl.setDesc = nvrhi::BindingSetDesc();
	vkgl.pipelines.clear();
	vkgl.cb = nullptr;
	vkgl.layout = nullptr;
	vkgl.ps = nullptr;
	vkgl.vs = nullptr;
	vkgl.packedVS = nullptr;
}

/*
================================================================================================

	Drawing

================================================================================================
*/

/*
====================
VK_Glass_Pipeline

	Added to what is behind the glass, scaled by the source blend of the material's stage: textures/glass masks the
	reflection with the destination alpha that an earlier stage wrote
====================
*/
static nvrhi::IGraphicsPipeline *VK_Glass_Pipeline( nvrhi::RasterCullMode cull, int biasIndex, nvrhi::BlendFactor src, bool window, bool packed ) {	// + packed
	const uint32_t key = (uint32_t)cull | ( window ? 8 : 0 ) | ( (uint32_t)biasIndex << 4 ) | ( (uint32_t)src << 16 ) | ( packed ? 0x80000000u : 0u );
	const bool made = vkgl.pipelines.find( key ) != vkgl.pipelines.end();
	nvrhi::GraphicsPipelineHandle &pipeline = vkgl.pipelines[key];
	if ( !made ) {
		VK_Backend_OrderSurfacePipeline( pipeline, packed ? vkgl.packedVS : vkgl.vs, vkgl.ps, vkgl.layout, packed, cull, biasIndex,
			nvrhi::ComparisonFunc::LessOrEqual, src, window ? nvrhi::BlendFactor::Zero : nvrhi::BlendFactor::One );
	}
	return pipeline;
}

/*
====================
VK_Glass_SrcBlend

	stage NULL: the reflection goes on top of the material's own stages
====================
*/
static nvrhi::BlendFactor VK_Glass_SrcBlend( const shaderStage_t *stage ) {
	switch ( stage ? stage->drawStateBits & GLS_SRCBLEND_BITS : GLS_SRCBLEND_ONE ) {
		case GLS_SRCBLEND_DST_ALPHA:	return nvrhi::BlendFactor::DstAlpha;
		case GLS_SRCBLEND_SRC_ALPHA:	return nvrhi::BlendFactor::SrcAlpha;
		default:						return nvrhi::BlendFactor::One;
	}
}

/*
====================
VK_Glass_IsLitSurface

	A see-through material that lamps light. Blood and scorch marks are blended into the G-buffer and get their bounce light
	with the wall under them.
====================
*/
static bool VK_Glass_IsLitSurface( const idMaterial *material ) {
	return material->Coverage() == MC_TRANSLUCENT && material->ReceivesLighting() && !R_MeshDecals_IsDecalMaterial( material );
}

/*
====================
VK_Glass_PrepareMaterial

	What VK_Glass_Draw can ask for
====================
*/
void VK_Glass_PrepareMaterial( const idMaterial *material, nvrhi::RasterCullMode cull, bool packed ) {
	const int stageNum = R_GlassReflectStage( material );
	if ( !vkgl.initialized ) {
		return;
	}
	const float polygonOffset = material->TestMaterialFlag( MF_POLYGONOFFSET ) ? material->GetPolygonOffset() : 0.0f;
	if ( VK_Glass_IsLitSurface( material ) ) {
		VK_Glass_Pipeline( cull, VK_Backend_DepthBiasIndex( polygonOffset ), nvrhi::BlendFactor::One, false, packed );
	}
	if ( stageNum == GLASS_NONE ) {
		return;
	}
	const shaderStage_t *stage = stageNum >= 0 ? material->GetStage( stageNum ) : NULL;
	const int biasIndex = VK_Backend_DepthBiasIndex( stage && stage->privatePolygonOffset != 0.0f ? stage->privatePolygonOffset : polygonOffset );
	VK_Glass_Pipeline( cull, biasIndex, VK_Glass_SrcBlend( stage ), false, packed );
	VK_Glass_Pipeline( cull, biasIndex, nvrhi::BlendFactor::One, false, packed );	// r_vkGlassClean
	VK_Glass_Pipeline( cull, biasIndex, nvrhi::BlendFactor::One, true, packed );
}

/*
====================
VK_Glass_BeginView
====================
*/
void VK_Glass_BeginView( const viewDef_t *view, bool lit ) {
	vkgl.view = NULL;
	if ( !vkgl.initialized || !lit || !r_vkGlassReflections.GetBool() || !vkr.backFramebuffer || !VK_GI_Active() ) {
		return;
	}
	bool haveTlas;
	nvrhi::rt::IAccelStruct *tlas = VK_Lighting_FrameTlas( &haveTlas );
	if ( !tlas || !haveTlas ) {
		return;
	}
	const nvrhi::TextureDesc &back = vkr.backColor->getDesc();
	if ( !vkgl.behind || vkgl.behind->getDesc().width != back.width || vkgl.behind->getDesc().height != back.height ) {
		nvrhi::TextureDesc d;
		d.width = back.width;
		d.height = back.height;
		d.format = back.format;
		d.debugName = "behind glass";
		d.initialState = nvrhi::ResourceStates::ShaderResource;
		d.keepInitialState = true;
		vkgl.behind = vkr.device->createTexture( d );
	}
	nvrhi::BindingSetDesc desc;
	const bool probes = VK_Glass_FillSet( desc, VK_Lighting_Constants(), VK_Lighting_LitImage(), VK_Material_ViewDepth(), tlas );
	if ( !VK_KeepSet( vkgl.set, vkgl.setDesc, desc, vkgl.layout ) ) {
		return;
	}
	if ( vkgl.drawsSerial != vkr.frameSerial ) {
		vkgl.drawsSerial = vkr.frameSerial;
		vkgl.draws = 0;
	}
	int width, height;
	VK_Lighting_RenderSize( &width, &height );
	vkgl.copyBudget = VK_GLASS_COPY_SCREENS * width * height;
	vkgl.pixelAngle = 2.0f / Max( idMath::Fabs( view->projectionMatrix[5] ) * height, 1.0f );
	vkgl.viewFlags = ( VK_GI_VolumesValid() ? VK_GLASS_VOLUMES : 0 ) | ( probes ? VK_GLASS_PROBES : 0 )
		| ( r_vkGlassReflectScreen.GetBool() ? VK_GLASS_SCREEN : 0 );
	vkgl.view = view;
}

// tr_render.cpp: a surface stage's image, texture matrix and clamped color
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						   idImage **image, idVec4 matrix[2], float color[4] );

/*
====================
VK_Glass_CoveredRect

	The framebuffer pixels that the surface covers: its scissor rectangle is often the whole doorway or screen
====================
*/
static bool VK_Glass_CoveredRect( const drawSurf_t *surf, nvrhi::Rect &rect ) {
	if ( !VK_Backend_SurfaceRect( surf, rect ) ) {
		return false;
	}
	rect.minX = Max( rect.minX, 0 );
	rect.minY = Max( rect.minY, 0 );
	rect.maxX = Min( rect.maxX, (int)vkr.backColor->getDesc().width );
	rect.maxY = Min( rect.maxY, (int)vkr.backColor->getDesc().height );

	float mvp[16];
	VK_Backend_SurfaceMVP( surf, mvp );
	const idBounds &b = surf->geo->bounds;
	idBounds ndc;
	ndc.Clear();
	bool behindEye = false;
	for ( int i = 0; i < 8 && !behindEye; i++ ) {
		const float p[3] = { b[i & 1].x, b[( i >> 1 ) & 1].y, b[i >> 2].z };
		float clip[4];
		for ( int r = 0; r < 4; r++ ) {
			clip[r] = mvp[r] * p[0] + mvp[4 + r] * p[1] + mvp[8 + r] * p[2] + mvp[12 + r];
		}
		if ( clip[3] < 1.0f ) {
			behindEye = true;
		} else {
			ndc.AddPoint( idVec3( clip[0] / clip[3], clip[1] / clip[3], 0.0f ) );
		}
	}
	if ( !behindEye ) {
		float x, y;
		int w, h;
		VK_Backend_SceneViewport( &x, &y );
		VK_Lighting_RenderSize( &w, &h );
		// two pixels more for the filter
		rect.minX = Max( rect.minX, (int)( x + ( Max( ndc[0].x, -1.0f ) + 1.0f ) * 0.5f * w ) - 2 );
		rect.maxX = Min( rect.maxX, (int)( x + ( Min( ndc[1].x, 1.0f ) + 1.0f ) * 0.5f * w ) + 3 );
		rect.minY = Max( rect.minY, (int)( y + ( 1.0f - Min( ndc[1].y, 1.0f ) ) * 0.5f * h ) - 2 );
		rect.maxY = Min( rect.maxY, (int)( y + ( 1.0f - Max( ndc[0].y, -1.0f ) ) * 0.5f * h ) + 3 );
	}
	return rect.maxX > rect.minX && rect.maxY > rect.minY;
}

/*
====================
VK_Glass_WindowReady
====================
*/
bool VK_Glass_WindowReady( const drawSurf_t *surf ) {
	nvrhi::Rect rect;
	return vkgl.view && vkgl.view == VK_Backend_View() && vkgl.draws < VK_MAX_GLASS_DRAWS && VK_Glass_CoveredRect( surf, rect )
		&& (float)( rect.maxX - rect.minX ) * ( rect.maxY - rect.minY ) <= vkgl.copyBudget;
}

/*
====================
VK_Glass_SurfaceUniforms

	What every draw of the surface has: where it is, the rays' settings and its normal map
====================
*/
static void VK_Glass_SurfaceUniforms( const drawSurf_t *surf, vkGlassUniforms_t &u ) {
	const viewDef_t *view = VK_Backend_View();
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;

	memset( &u, 0, sizeof( u ) );
	VK_Backend_SurfaceMVP( surf, u.mvp );
	const float *m = surf->space->modelMatrix;
	if ( view->numClipPlanes ) {
		idPlane plane;
		R_GlobalPlaneToLocal( m, view->clipPlanes[0], plane );
		for ( int i = 0; i < 4; i++ ) {
			u.clipPlane[i] = plane[i];
		}
	} else {
		u.clipPlane[3] = 1.0f;
	}
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 4; c++ ) {
			u.modelRows[r][c] = m[c * 4 + r];
		}
	}

	u.params[0] = r_vkGlassReflectBase.GetFloat();
	u.params[1] = r_vkGlassReflectIntensity.GetFloat();
	u.params[2] = Max( r_vkReflRayLength.GetFloat(), 64.0f );
	u.params[3] = vkgl.pixelAngle;
	u.options[1] = vkgl.viewFlags;
	if ( r_vkGlassSharedRays.GetBool() && vkr.quadOperations ) {
		u.options[1] |= VK_GLASS_SHARED;
		u.options[3] = (uint32_t)( vkr.frameSerial & 3 );
	}
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *bumpStage = material->GetStage( i );
		if ( bumpStage->lighting != SL_BUMP || !regs[ bumpStage->conditionRegister ] || r_skipBump.GetBool() ) {
			continue;
		}
		idImage *image = NULL;
		idVec4 matrix[2];
		R_SetDrawInteraction( bumpStage, regs, &image, matrix, NULL );
		if ( image && image != globalImages->flatNormalMap ) {
			image->Bind();	// loads it and puts it into the bindless table
			const vkTextureRef_t ref = VK_GetTexture( image->texnum );
			if ( !ref.cube && !ref.is3D ) {
				u.options[0] = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
				u.options[1] |= VK_GLASS_BUMP;
				memcpy( u.bumpMatrix[0], matrix[0].ToFloatPtr(), sizeof( u.bumpMatrix[0] ) );
				memcpy( u.bumpMatrix[1], matrix[1].ToFloatPtr(), sizeof( u.bumpMatrix[1] ) );
			}
		}
		break;
	}
}

/*
====================
VK_Glass_StageTexture

	A diffuse or specular stage for the shader; false when it has nothing to show
====================
*/
static bool VK_Glass_StageTexture( const shaderStage_t *stage, const float *regs, float scale, uint32_t &code, float matrix[2][4], float color[4] ) {
	idImage *image = NULL;
	idVec4 rows[2];
	R_SetDrawInteraction( stage, regs, &image, rows, color );
	if ( !image || image == globalImages->blackImage || ( color[0] <= 0.0f && color[1] <= 0.0f && color[2] <= 0.0f ) ) {
		return false;
	}
	image->Bind();	// loads it and puts it into the bindless table
	const vkTextureRef_t ref = VK_GetTexture( image->texnum );
	if ( ref.cube || ref.is3D ) {
		return false;
	}
	code = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
	memcpy( matrix[0], rows[0].ToFloatPtr(), 4 * sizeof( float ) );
	memcpy( matrix[1], rows[1].ToFloatPtr(), 4 * sizeof( float ) );
	for ( int i = 0; i < 3; i++ ) {
		color[i] *= scale;
	}
	return true;
}

/*
====================
VK_Glass_DrawLitSurface

	The bounce light and the mirror image of a see-through surface that lamps light, added to the picture before the
	surface's own stages, like its lamps (vk_forward.cpp). Of a material with several groups of bump, diffuse and specular
	stages the first of each counts. A pane that has a traced reflection already gets no second one here.
====================
*/
void VK_Glass_DrawLitSurface( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	if ( !vkgl.view || vkgl.view != VK_Backend_View() || vkgl.draws >= VK_MAX_GLASS_DRAWS || !r_vkTranslucentBounce.GetBool() ) {
		return;
	}
	if ( !regs || !surf->space || !VK_Glass_IsLitSurface( material ) ) {
		return;
	}

	vkGlassUniforms_t u;
	VK_Glass_SurfaceUniforms( surf, u );
	// the mirror ray starts on the surface where it is in the room, which a gun in the player's hands isn't
	const bool mirrors = r_vkTranslucentReflections.GetBool() && !r_skipSpecular.GetBool() && !R_IsReflectiveGlass( surf )
		&& !surf->space->weaponDepthHack && surf->space->modelDepthHack == 0.0f;
	const bool bounces = ( vkgl.viewFlags & VK_GLASS_VOLUMES ) != 0 && !r_skipDiffuse.GetBool();
	bool diffuse = false, specular = false;
	int vertexColor = SVC_IGNORE;
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( !regs[ stage->conditionRegister ] ) {
			continue;
		}
		if ( stage->lighting == SL_DIFFUSE && !diffuse && bounces ) {
			diffuse = VK_Glass_StageTexture( stage, regs, VK_CharredDiffuse( surf->space->charred ), u.surface[0], u.diffuseMatrix, u.diffuseColor );
			vertexColor = diffuse ? stage->vertexColor : vertexColor;
		} else if ( stage->lighting == SL_SPECULAR && !specular && mirrors ) {
			specular = VK_Glass_StageTexture( stage, regs, VK_CharredSpecular( surf->space->charred ), u.surface[1], u.specularMatrix, u.specularColor );
			vertexColor = specular ? stage->vertexColor : vertexColor;
		}
	}
	if ( !diffuse && !specular ) {
		return;
	}
	u.options[1] |= VK_GLASS_SURFACE;
	u.surface[2] = ( diffuse ? 1 : 0 ) | ( specular ? 2 : 0 );
	// the vertex shader hands on the stage's share of the vertex color (VK_SetVertexColor)
	for ( int i = 0; i < 4; i++ ) {
		u.color[i] = 1.0f;
		u.vertexColorAdd[i] = 1.0f;
		if ( vertexColor == SVC_MODULATE || ( vertexColor == SVC_INVERSE_MODULATE && i == 3 ) ) {
			u.vertexColorScale[i] = 1.0f;
			u.vertexColorAdd[i] = 0.0f;
		} else if ( vertexColor == SVC_INVERSE_MODULATE ) {
			u.vertexColorScale[i] = -1.0f;
		}
	}
	// no lift over the dark look's black point: that is for the panes (r_vkDarkShine), these keep the light they get
	VK_Backend_SceneViewport( &u.sceneOffset[0], &u.sceneOffset[1] );

	const float polygonOffset = material->TestMaterialFlag( MF_POLYGONOFFSET ) ? material->GetPolygonOffset() : 0.0f;
	nvrhi::IGraphicsPipeline *pipeline = VK_Glass_Pipeline( VK_Backend_CullMode( material->GetCullType() ),
		VK_Backend_DepthBiasIndex( polygonOffset ), nvrhi::BlendFactor::One, false, VK_Backend_PackedSurface( surf, false ) );
	if ( pipeline && VK_Backend_DrawSurfaceWith( surf, pipeline, vkgl.set, vkgl.cb, &u, sizeof( u ), false ) ) {
		vkgl.draws++;
	}
}

/*
====================
VK_Glass_Draw
====================
*/
bool VK_Glass_Draw( const drawSurf_t *surf, const shaderStage_t *stage, float polygonOffset, bool window ) {
	const viewDef_t *view = VK_Backend_View();
	if ( !vkgl.view || vkgl.view != view || vkgl.draws >= VK_MAX_GLASS_DRAWS ) {
		return false;
	}
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;

	vkGlassUniforms_t u;
	VK_Glass_SurfaceUniforms( surf, u );

	nvrhi::BlendFactor src = VK_Glass_SrcBlend( stage );
	for ( int i = 0; i < 4; i++ ) {
		u.color[i] = stage ? regs[ stage->color.registers[i] ] : 1.0f;
		u.vertexColorAdd[i] = 1.0f;
	}
	if ( stage ) {
		// VK_SetVertexColor
		for ( int i = 0; i < 4; i++ ) {
			if ( stage->vertexColor == SVC_MODULATE || ( stage->vertexColor == SVC_INVERSE_MODULATE && i == 3 ) ) {
				u.vertexColorScale[i] = 1.0f;
				u.vertexColorAdd[i] = 0.0f;
			} else if ( stage->vertexColor == SVC_INVERSE_MODULATE ) {
				u.vertexColorScale[i] = -1.0f;
			}
		}
		if ( stage->privatePolygonOffset != 0.0f ) {
			polygonOffset = stage->privatePolygonOffset;
		}
	}

	VK_Look_Shine( vkgl.view, u.shine );
	// id's panes show their cube map through a picture of smudges and in a dark color (textures/glass/outdoor_glass1: 0.3),
	// because the cube map is far brighter than the room. Of a true mirror image that leaves next to nothing. In broken panes
	// the same mask is the shape of the shards; those have vertex colors.
	const bool wholePane = src == nvrhi::BlendFactor::DstAlpha && stage->vertexColor == SVC_IGNORE;
	const float brightest = Max( u.color[0], Max( u.color[1], u.color[2] ) );
	if ( wholePane && r_vkGlassClean.GetFloat() > 0.0f && brightest > 0.0f ) {
		const float clean = r_vkGlassClean.GetFloat();
		const float scale = 1.0f + ( Max( 1.0f, 1.0f / brightest ) - 1.0f ) * clean;
		for ( int i = 0; i < 3; i++ ) {
			u.color[i] *= window ? scale : scale * clean;
		}
		u.shine[3] = clean;
		if ( !window ) {
			src = nvrhi::BlendFactor::One;
		}
	}
	VK_Backend_SceneViewport( &u.sceneOffset[0], &u.sceneOffset[1] );
	if ( window && src == nvrhi::BlendFactor::DstAlpha ) {
		u.options[1] |= VK_GLASS_MASKED;	// the shader reads the mask from the copy
	}
	nvrhi::IGraphicsPipeline *pipeline = VK_Glass_Pipeline( VK_Backend_CullMode( material->GetCullType() ),
		VK_Backend_DepthBiasIndex( polygonOffset ), window ? nvrhi::BlendFactor::One : src, window, VK_Backend_PackedSurface( surf, false ) );
	if ( !pipeline ) {
		return false;
	}
	if ( window ) {
		// what is behind the pane so far, the panes and the smoke that were drawn before it included
		nvrhi::Rect rect;
		if ( !VK_Glass_CoveredRect( surf, rect ) ) {
			return true;	// nothing of it is on screen
		}
		const int w = rect.maxX - rect.minX, h = rect.maxY - rect.minY;
		vkgl.copyBudget -= (float)w * h;
		const nvrhi::TextureSlice slice = nvrhi::TextureSlice().setOrigin( rect.minX, rect.minY ).setSize( w, h );
		VK_FrameList()->copyTexture( vkgl.behind, slice, vkr.backColor, slice );
		u.options[1] |= VK_GLASS_WINDOW;
		u.window[0] = r_vkGlassRefract.GetFloat();
		u.window[1] = r_vkGlassDirt.GetFloat();
		u.window[2] = r_vkGlassFrost.GetFloat();
		u.window[3] = r_vkGlassFrostWidth.GetFloat();
		if ( idImage *dirt = R_GlassDirtImage() ) {
			dirt->Bind();
			const vkTextureRef_t ref = VK_GetTexture( dirt->texnum );
			if ( !ref.cube && !ref.is3D ) {
				u.options[1] |= VK_GLASS_DIRTMAP;
				u.options[2] = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
				u.dirtScale[0] = 1.0f / Max( r_vkGlassDirtSize.GetFloat(), 1.0f );
			}
		}
		u.copyRect[0] = rect.minX + 0.5f;
		u.copyRect[1] = rect.minY + 0.5f;
		u.copyRect[2] = rect.maxX - 0.5f;
		u.copyRect[3] = rect.maxY - 0.5f;
		u.sceneOffset[2] = 1.0f / vkgl.behind->getDesc().width;
		u.sceneOffset[3] = 1.0f / vkgl.behind->getDesc().height;
	}
	if ( VK_Backend_DrawSurfaceWith( surf, pipeline, vkgl.set, vkgl.cb, &u, sizeof( u ), false ) ) {
		vkgl.draws++;
	}
	return true;
}
