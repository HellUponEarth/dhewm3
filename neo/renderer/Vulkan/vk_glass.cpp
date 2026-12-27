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

// Code Modification - Glass Reflections //////////////////////////////////////////////////////////////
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
// Cost: a window copies its pixels, traces four short rays to find its edges and reads the picture up to 13 times
// where it is frosted, once elsewhere. For all glass: one ray, one to four hash table searches and two texture reads per pixel of glass, and the light of the
// mirrored surfaces (a cache entry per 25 cm cell, up to four shadow rays every r_vkGICacheReshade frames). Views without
// glass pay nothing.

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

// Code Modification - Shared Glass Rays: a mirror ray and four frame rays per pixel make a window that fills the screen
// one of the most expensive things to look at
idCVar r_vkGlassSharedRays( "r_vkGlassSharedRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"glass: every 2x2 pixels share the rays of one (mirror image at half resolution, everything else stays sharp), 0 = rays for every pixel" );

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
} vkGlassUniforms_t;

const uint32_t VK_GLASS_BUMP	= 1;
const uint32_t VK_GLASS_VOLUMES	= 2;
const uint32_t VK_GLASS_PROBES	= 4;
const uint32_t VK_GLASS_SCREEN	= 8;
const uint32_t VK_GLASS_WINDOW	= 16;
const uint32_t VK_GLASS_MASKED	= 32;
const uint32_t VK_GLASS_DIRTMAP	= 64;
const uint32_t VK_GLASS_SHARED	= 128;	// Code Modification - Shared Glass Rays

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				vs;
	nvrhi::ShaderHandle				packedVS;	// Code Modification - Packed Vertexes
	nvrhi::ShaderHandle				ps;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::BufferHandle				cb;
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle> pipelines;	// by cull mode, depth bias and source blend
	nvrhi::IFramebuffer *			pipelinesFor;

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

// everything the shader reads; returns whether the reflection probes are valid for the view
static bool VK_Glass_FillSet( nvrhi::BindingSetDesc &d, nvrhi::IBuffer *lightingConstants, nvrhi::ITexture *litImage,
							  nvrhi::ITexture *viewDepth, nvrhi::rt::IAccelStruct *tlas ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 3, vkgl.cb ) );
	VK_GI_WorldItems( d );
	const bool probes = VK_Reflections_ProbeItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, viewDepth ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 24, litImage ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25, vkgl.behind ) );
	nvrhi::IBuffer *buffers[6] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
		VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
	for ( int i = 0; i < 6; i++ ) {
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, buffers[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	return probes;
}

static nvrhi::BindingLayoutHandle VK_Glass_Layout( void ) {
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::All;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( int i = 0; i <= 2; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( i ) );	// lighting, GI, reflections
	}
	layout.addItem( nvrhi::BindingLayoutItem::VolatileConstantBuffer( 3 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	for ( int i = 11; i <= 16; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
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

static nvrhi::ShaderHandle VK_Glass_Shader( const char *name, nvrhi::ShaderType type, bool packedInput = false ) {	// Code Modification - Packed Vertexes: + packedInput
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name, packedInput );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

void VK_Glass_Init( void ) {
	vkgl.initialized = false;
	vkgl.pipelinesFor = NULL;
	vkgl.view = NULL;
	vkgl.draws = 0;
	vkgl.drawsSerial = 0;
	if ( !vkr.rayQuery ) {
		return;
	}
	vkgl.vs = VK_Glass_Shader( "glass_reflect.vert", nvrhi::ShaderType::Vertex );
	vkgl.packedVS = VK_Glass_Shader( "glass_reflect.vert", nvrhi::ShaderType::Vertex, true );	// Code Modification - Packed Vertexes
	vkgl.ps = VK_Glass_Shader( "glass_reflect.frag", nvrhi::ShaderType::Pixel );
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

void VK_Glass_Shutdown( void ) {
	vkgl.initialized = false;
	vkgl.view = NULL;
	vkgl.set = nullptr;
	vkgl.behind = nullptr;
	vkgl.setDesc = nvrhi::BindingSetDesc();
	vkgl.pipelines.clear();
	vkgl.pipelinesFor = NULL;
	vkgl.cb = nullptr;
	vkgl.layout = nullptr;
	vkgl.ps = nullptr;
	vkgl.vs = nullptr;
	vkgl.packedVS = nullptr;	// Code Modification - Packed Vertexes
}

/*
================================================================================================

	Drawing

================================================================================================
*/

// added to what is behind the glass, scaled by the source blend of the material's stage: textures/glass masks the
// reflection with the destination alpha that an earlier stage wrote
static nvrhi::IGraphicsPipeline *VK_Glass_Pipeline( nvrhi::RasterCullMode cull, int biasIndex, nvrhi::BlendFactor src, bool window, bool packed ) {	// Code Modification - Packed Vertexes: + packed
	const uint32_t key = (uint32_t)cull | ( window ? 8 : 0 ) | ( (uint32_t)biasIndex << 4 ) | ( (uint32_t)src << 16 ) | ( packed ? 0x80000000u : 0u );
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle>::iterator it = vkgl.pipelines.find( key );
	if ( it != vkgl.pipelines.end() ) {
		return it->second;
	}
	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setInputLayout( VK_Backend_StageInput( packed ) );
	desc.setVertexShader( packed ? vkgl.packedVS : vkgl.vs );
	desc.setPixelShader( vkgl.ps );
	desc.addBindingLayout( vkgl.layout );
	desc.addBindingLayout( VK_BindlessLayout() );

	nvrhi::RenderState &rs = desc.renderState;
	rs.blendState.targets[0].enableBlend().setSrcBlend( src ).setDestBlend( window ? nvrhi::BlendFactor::Zero : nvrhi::BlendFactor::One )
		.setSrcBlendAlpha( nvrhi::BlendFactor::Zero ).setDestBlendAlpha( nvrhi::BlendFactor::One );
	rs.depthStencilState.setDepthTestEnable( true ).setDepthWriteEnable( false ).setDepthFunc( nvrhi::ComparisonFunc::LessOrEqual )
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
		common->Warning( "Vulkan: creating a glass pipeline failed" );
	}
	vkgl.pipelines[key] = pipeline;
	return pipeline;
}

void VK_Glass_BeginView( const viewDef_t *view, bool lit ) {
	vkgl.view = NULL;
	if ( !vkgl.initialized || !lit || !r_vkGlassReflections.GetBool() || !vkr.backFramebuffer || !VK_GI_Active() ) {
		return;
	}
	// the first view, not the first window, compiles the shader: that would be a hitch in the game
	if ( vkgl.pipelinesFor != vkr.backFramebuffer.Get() ) {
		vkgl.pipelines.clear();
		vkgl.pipelinesFor = vkr.backFramebuffer.Get();
		const bool packed = VK_SceneVertexBytes() != sizeof( idDrawVert );	// Code Modification - Packed Vertexes: glass is mostly part of the level
		for ( int window = 0; window < 2; window++ ) {
			VK_Glass_Pipeline( nvrhi::RasterCullMode::Front, 0, nvrhi::BlendFactor::One, window != 0, packed );
			VK_Glass_Pipeline( nvrhi::RasterCullMode::None, 0, nvrhi::BlendFactor::One, window != 0, packed );
		}
		VK_Glass_Pipeline( nvrhi::RasterCullMode::None, 0, nvrhi::BlendFactor::DstAlpha, false, packed );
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
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( !item.resourceHandle ) {
			return;
		}
	}
	if ( !vkgl.set || vkgl.setDesc != desc ) {
		vkgl.set = vkr.device->createBindingSet( desc, vkgl.layout );
		vkgl.setDesc = desc;
	}
	if ( !vkgl.set ) {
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

// the framebuffer pixels that the surface covers: its scissor rectangle is often the whole doorway or screen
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

bool VK_Glass_WindowReady( const drawSurf_t *surf ) {
	nvrhi::Rect rect;
	return vkgl.view && vkgl.view == VK_Backend_View() && vkgl.draws < VK_MAX_GLASS_DRAWS && VK_Glass_CoveredRect( surf, rect )
		&& (float)( rect.maxX - rect.minX ) * ( rect.maxY - rect.minY ) <= vkgl.copyBudget;
}

bool VK_Glass_Draw( const drawSurf_t *surf, const shaderStage_t *stage, float polygonOffset, bool window ) {
	const viewDef_t *view = VK_Backend_View();
	if ( !vkgl.view || vkgl.view != view || vkgl.draws >= VK_MAX_GLASS_DRAWS ) {
		return false;
	}
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;

	vkGlassUniforms_t u;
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

	nvrhi::BlendFactor src = nvrhi::BlendFactor::One;
	for ( int i = 0; i < 4; i++ ) {
		u.color[i] = stage ? regs[ stage->color.registers[i] ] : 1.0f;
		u.vertexColorAdd[i] = 1.0f;
	}
	if ( stage ) {
		switch ( stage->drawStateBits & GLS_SRCBLEND_BITS ) {
			case GLS_SRCBLEND_DST_ALPHA:	src = nvrhi::BlendFactor::DstAlpha; break;
			case GLS_SRCBLEND_SRC_ALPHA:	src = nvrhi::BlendFactor::SrcAlpha; break;
			default:						break;
		}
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

	u.params[0] = r_vkGlassReflectBase.GetFloat();
	u.params[1] = r_vkGlassReflectIntensity.GetFloat();
	u.params[2] = Max( r_vkReflRayLength.GetFloat(), 64.0f );
	u.params[3] = vkgl.pixelAngle;
	u.options[1] = vkgl.viewFlags;
	// Code Modification - Shared Glass Rays
	if ( r_vkGlassSharedRays.GetBool() && vkr.quadOperations ) {
		u.options[1] |= VK_GLASS_SHARED;
		u.options[3] = (uint32_t)( vkr.frameSerial & 3 );
	}
	// End of Code Modification - Shared Glass Rays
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
			vkTextureRef_t ref = VK_GetTexture( image->texnum );
			if ( !ref.cube && !ref.is3D ) {
				u.options[0] = (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
				u.options[1] |= VK_GLASS_BUMP;
				memcpy( u.bumpMatrix[0], matrix[0].ToFloatPtr(), sizeof( u.bumpMatrix[0] ) );
				memcpy( u.bumpMatrix[1], matrix[1].ToFloatPtr(), sizeof( u.bumpMatrix[1] ) );
			}
		}
		break;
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
		VK_Backend_DepthBiasIndex( polygonOffset ), window ? nvrhi::BlendFactor::One : src, window, VK_Backend_PackedSurface( surf, false ) );	// Code Modification - Packed Vertexes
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
// End of Code Modification - Glass Reflections ///////////////////////////////////////////////////////
