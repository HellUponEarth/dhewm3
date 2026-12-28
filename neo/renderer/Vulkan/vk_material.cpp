/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Vulkan Renderer Stage 4 ////////////////////////////////////////////////////////
// Compute material evaluation (deferred texturing), variable rate compute shading, decals and the
// deferred G-buffer update. See "Materials" in vk_local.h for the pass order.
//
// Why compute: with a visibility buffer every pixel is shaded exactly once, whatever the overdraw, and
// pixels can be grouped by material instead of by draw call. VRCS is the software variable rate shading
// that id Software and Microsoft's ATG built for DOOM: The Dark Ages, since hardware VRS doesn't apply
// to compute: low contrast, dark or fast moving tiles shade one pixel per pair or quad. The cost is a
// classification pass (one texel fetch and an atomic per pixel) and a pass that measures the finished G-buffer
// (material_detail.comp, six fetches per pixel); r_vkVRCS 0 shades every pixel.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/BlendLayers.h"	// Code Modification - Vulkan Renderer Stage 12

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Material Shine: a few instructions per pixel, and fewer reflection rays: matte surfaces trace none
idCVar r_vkMaterialShine( "r_vkMaterialShine", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"materials without a roughness map get their roughness from the specular map, and distant bumps stop glittering; "
	"0 = every original material reflects like a mirror" );
// End of Code Modification - Material Shine
idCVar r_vkVRCS( "r_vkVRCS", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: variable rate compute shading of the material pass (coarse rates on low contrast, dark "
	"or fast moving tiles); 0 shades every pixel" );
idCVar r_vkVRCSContrast( "r_vkVRCSContrast", "0.03", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: VRCS halves the rate along an axis when neighboring pixels differ less than this: relative "
	"difference times the brightness on the screen (r_vkVRCSSharp 0: luminance of the material alone)", 0.0f, 1.0f );
// More tiles are shaded in full: at worst the cost of r_vkVRCS 0, most where walls are detailed or half in shadow.
idCVar r_vkVRCSSharp( "r_vkVRCSSharp", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: VRCS keeps the detail of dark walls, metal, bumps and screens, and half shadows get their rays per "
	"pixel; 0 = coarser: faster, but textures blur in blinking squares and soft shadows are grainy" );
idCVar r_vkVRCSMotion( "r_vkVRCSMotion", "12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: VRCS shades 2x2 where the image moves more than this many pixels per frame", 0.0f, 10000.0f );
idCVar r_vkVRCSDark( "r_vkVRCSDark", "0.02", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: VRCS shades 2x2 where the tile's average luminance is below this", 0.0f, 1.0f );
idCVar r_vkShowGBuffer( "r_vkShowGBuffer", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Vulkan renderer: show the G-buffer: 1 albedo, 2 normal, 3 specular, 4 roughness / metalness / occlusion, "
	"5 emissive, 6 motion, 7 VRCS rates", 0, 7 );
idCVar r_vkDecalDepthTolerance( "r_vkDecalDepthTolerance", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: world units a decal may be off the surface below it", 0.0f, 100.0f );
idCVar r_vkDecalDepthScale( "r_vkDecalDepthScale", "0.002", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: plus this fraction of the view distance", 0.0f, 1.0f );

const int VK_NUM_MATERIAL_TYPES = 2;	// MATERIAL_TYPE_LIT, MATERIAL_TYPE_UNLIT (material_tiles.glsl)
const int VK_MATERIAL_TILE = 8;

// Code Modification - Wet Decals: decal accumulation targets. The fourth holds the roughness of decal materials
// that give one ("pbrParms <roughness> <metalness>"), so blood and other wet decals can make the surface below
// them glossy for the reflection passes (user, 2026-12-21: blood "less rough and more reflective"). Decals
// without pbrParms write zero coverage there and keep the surface's roughness, as before. Cost: one more
// RGBA8 render target (8 MB at 1080p), cleared each frame and written where decals are.
static const int VK_DECAL_TARGETS = 4;
// End of Code Modification - Wet Decals
// Code Modification - Deep Blood: joined decals lost the look of blood piling up, because the pool only takes the
// largest coverage. The sum of the coverages goes into the roughness target (joined decals keep their
// roughness in the specular target's alpha), so it costs no memory, only the writes to that target.
idCVar r_vkDecalJoinDeepen( "r_vkDecalJoinDeepen", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much darker joined wet decals get at most where many overlap; thin spots fill up too (0 = off). Not for decalTransmittance materials (blood), which darken by their thickness", 0.0f, 0.8f );
// End of Code Modification - Deep Blood
// Code Modification - Visible Blood: with the measured values, deep or piled-up blood took nearly all the light of
// Doom 3's dark floors and turned black (user, 2026-12-24: raise it a little so it is visible; later that day: a very dark red, so 0.22, was 0.35). The cost is a few
// instructions per pixel under blood.
idCVar r_vkLiquidMinLight( "r_vkLiquidMinLight", "0.22", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"decalTransmittance materials (blood): part of the surface's color that the deepest pool still lets through in its brightest channel; higher = brighter red, 0 = the material's exact values, which get nearly black", 0.0f, 0.9f );
// End of Code Modification - Visible Blood
extern idCVar r_vkLiquidBody;	// Code Modification - Blood Body: vk_scene.cpp

typedef struct {
	uint32_t	tileCapacity;
	uint32_t	vrcs;
	uint32_t	refresh;
	uint32_t	pad;
	float		previousScale[2];
	int32_t		previousTiles[2];
} vkClassifyParms_t;

typedef struct {
	int32_t		renderSize[2];
	float		contrastLimit;
	float		motionLimit;
	float		darkLimit;
	uint32_t	sharp;
} vkDetailParms_t;

typedef struct {
	uint32_t	tileCapacity;
	uint32_t	vrcs;
	// Code Modification - Vulkan Renderer Stage 12: blend layers (material_eval.glsl)
	uint32_t	blendVolume;
	uint32_t	blendDebug;
	float		volumeScale[4];
	float		volumeBias[4];
	// virtual texturing (vkVTViewParms_t)
	float		vtCache[4];
	uint32_t	vtLayers[4];
	uint32_t	vtFeedbackWidth;
	uint32_t	vtFeedbackScale;
	float		vtLodBias;
	uint32_t	vtFlags;
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming: MIP feedback (VK_Stream_BeginView)
	uint32_t	streamFlags;
	// End of Code Modification - Texture Streaming
	float		textureDetail;	// Code Modification - FSR Upscaling
} vkMaterialParms_t;

typedef struct {
	uint32_t	tileCapacity;
	uint32_t	numTypes;
	uint32_t	pad[2];
} vkMaterialArgsParms_t;


typedef struct {
	int32_t		size[2];
	int32_t		join;		// Code Modification - Joined Decals (was pad)
	float		deepen;		// Code Modification - Deep Blood (was pad); join 2: largest optical depth, 0 = no limit
	float	body;		// Code Modification - Blood Body: see r_vkLiquidBody
} vkUpdateParms_t;

typedef struct {
	int32_t		viewport[4];
	int32_t		renderSize[2];
	uint32_t	mode;
	uint32_t	pad;
} vkGBufferDebugParms_t;

static const nvrhi::Format vkGBufferFormats[VK_GBUFFER_COUNT] = {
	nvrhi::Format::RGBA8_UNORM,		// albedo, occlusion
	nvrhi::Format::RG16_UNORM,		// octahedral normal
	nvrhi::Format::RGBA8_UNORM,		// specular color, roughness
	nvrhi::Format::RGBA8_UNORM,		// metalness, shading model
	nvrhi::Format::R11G11B10_FLOAT,	// emissive
	nvrhi::Format::RG16_FLOAT,		// motion
};
static const char *vkGBufferNames[VK_GBUFFER_COUNT] = {
	"G-buffer albedo", "G-buffer normal", "G-buffer specular", "G-buffer params", "G-buffer emissive", "G-buffer motion"
};

static struct {
	bool							initialized;

	nvrhi::ShaderHandle				classifyCS, detailCS, argsCS, litCS, unlitCS, updateCS;
	nvrhi::ShaderHandle				decalVS, decalPS, debugVS, debugPS;
	nvrhi::BindingLayoutHandle		classifyLayout, detailLayout, argsLayout, materialLayout, updateLayout, debugLayout;
	nvrhi::ComputePipelineHandle	classifyPipeline, detailPipeline, argsPipeline, typePipelines[VK_NUM_MATERIAL_TYPES], updatePipeline;
	nvrhi::GraphicsPipelineHandle	decalPipeline;
	nvrhi::GraphicsPipelineHandle	debugPipeline;
	nvrhi::IFramebuffer *			debugPipelineFor;

	// window sized targets
	nvrhi::TextureHandle			gbuffer[VK_GBUFFER_COUNT];
	// Code Modification - Wet Decals: a fourth target carries the decal's own roughness (was decalTargets[3])
	nvrhi::TextureHandle			decalTargets[VK_DECAL_TARGETS];	// premultiplied albedo, normal, specular, roughness
	// End of Code Modification - Wet Decals
	nvrhi::FramebufferHandle		decalFramebuffer;
	// Code Modification - Joined Decals
	nvrhi::GraphicsPipelineHandle	joinedDecalPipeline;
	int								numJoinedDecals;	// at the end of decals
	int								numTransmittingDecals;	// Code Modification - Decal Transmittance: the last ones of those
	// End of Code Modification - Joined Decals
	nvrhi::TextureHandle			tileRates;
	nvrhi::TextureHandle			viewDepth;		// Code Modification - Vulkan Renderer Stage 5: R32F clip w
	// what the history view's tiles showed, the VRCS rate source of the next frame (subviews drawn before the main
	// view overwrite the G-buffer itself)
	nvrhi::TextureHandle			tileDetail;
	nvrhi::ITexture *				detailLit;		// the lit image detailSet was made for
	int								targetWidth, targetHeight;
	uint32_t						tileCapacity;		// per material type

	nvrhi::BufferHandle				tiles;
	nvrhi::BufferHandle				tileCounts;
	nvrhi::BufferHandle				args;

	nvrhi::BindingSetHandle			classifySet, detailSet, argsSet, materialSet, updateSet, debugSet;
	// Code Modification - Texture Streaming: 23 with the MIP feedback buffer
	const void *					setKey[23];	// Code Modification - Vulkan Renderer Stage 12: + virtual texturing buffers
	int								vtSlot;		// Code Modification - Vulkan Renderer Stage 12: feedback readback, -1 = none

	// this view
	int								renderWidth, renderHeight;
	int								prevRenderWidth, prevRenderHeight;
	int								viewportRect[4];
	vkClassifyParms_t				classifyParms;
	vkDetailParms_t					detailParms;
	float							depthAlpha, depthBeta;
	std::vector<vkDecalDraw_t>		decals;			// copied for the recording thread
	vkDecalParms_t					decalParms;		// what all of them have in common
	bool							haveView;
	// Code Modification - Vulkan Renderer Stage 12: the painted blend layer volume (BlendLayers.h) as an
	// RGBA8 3D texture; 1x1x1 black when there is none, so the binding set never changes shape
	nvrhi::TextureHandle			paintVolume;
	int								paintSize[3];
	int								paintGeneration;
	vkMaterialParms_t				materialParms;
	// End of Code Modification - Vulkan Renderer Stage 12
} vkm;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_MaterialShader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

static nvrhi::BindingLayoutDesc VK_MaterialLayoutDesc( nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = visibility;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	return desc;
}

void VK_Material_Init( void ) {
	memset( vkm.setKey, 0, sizeof( vkm.setKey ) );
	vkm.classifyCS = VK_MaterialShader( "material_classify.comp", nvrhi::ShaderType::Compute );
	vkm.detailCS = VK_MaterialShader( "material_detail.comp", nvrhi::ShaderType::Compute );
	vkm.argsCS = VK_MaterialShader( "material_args.comp", nvrhi::ShaderType::Compute );
	vkm.litCS = VK_MaterialShader( "material_lit.comp", nvrhi::ShaderType::Compute );
	vkm.unlitCS = VK_MaterialShader( "material_unlit.comp", nvrhi::ShaderType::Compute );
	vkm.updateCS = VK_MaterialShader( "gbuffer_update.comp", nvrhi::ShaderType::Compute );
	vkm.decalVS = VK_MaterialShader( "decal.vert", nvrhi::ShaderType::Vertex );
	vkm.decalPS = VK_MaterialShader( "decal.frag", nvrhi::ShaderType::Pixel );
	vkm.debugVS = VK_MaterialShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkm.debugPS = VK_MaterialShader( "gbuffer_debug.frag", nvrhi::ShaderType::Pixel );

	// classification: view, clusters, surfaces, IDs, last frame's tile details; tile lists, counts, rates
	nvrhi::BindingLayoutDesc classify = VK_MaterialLayoutDesc( nvrhi::ShaderType::Compute );
	classify.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	classify.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	classify.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 10 ) );
	classify.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 13 ) );
	classify.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 15 ) );
	classify.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	classify.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );
	classify.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 2 ) );
	classify.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkClassifyParms_t ) ) );
	vkm.classifyLayout = vkr.device->createBindingLayout( classify );

	nvrhi::BindingLayoutDesc detail = VK_MaterialLayoutDesc( nvrhi::ShaderType::Compute );
	for ( int i = 0; i < 7; i++ ) {
		detail.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	detail.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	detail.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkDetailParms_t ) ) );
	vkm.detailLayout = vkr.device->createBindingLayout( detail );

	nvrhi::BindingLayoutDesc args = VK_MaterialLayoutDesc( nvrhi::ShaderType::Compute );
	args.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	args.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );
	args.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkMaterialArgsParms_t ) ) );
	vkm.argsLayout = vkr.device->createBindingLayout( args );

	// material passes and decals: the whole scene, tile lists, IDs, depth, samplers; G-buffer images
	nvrhi::BindingLayoutDesc material = VK_MaterialLayoutDesc( nvrhi::ShaderType::All );
	material.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	for ( int i = 0; i <= 12; i++ ) {
		material.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	material.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 13 ) );
	material.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 14 ) );
	material.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 15 ) );	// Code Modification - Vulkan Renderer Stage 12: paint volume
	material.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 16 ) );	// Code Modification - Vulkan Renderer Stage 12: page tables
	material.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	for ( int i = 0; i < VK_GBUFFER_COUNT; i++ ) {
		material.addItem( nvrhi::BindingLayoutItem::Texture_UAV( i ) );
	}
	material.addItem( nvrhi::BindingLayoutItem::Texture_UAV( VK_GBUFFER_COUNT ) );	// Code Modification - Vulkan Renderer Stage 5: view depth
	material.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( VK_GBUFFER_COUNT + 1 ) );	// Code Modification - Vulkan Renderer Stage 12: VT feedback
	// Code Modification - Texture Streaming: MIP feedback (binding 392 in material_common.glsl)
	material.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( VK_GBUFFER_COUNT + 2 ) );
	// End of Code Modification - Texture Streaming
	// Code Modification - Vulkan Renderer Stage 12: the material and decal passes share the push constants
	material.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, Max( sizeof( vkDecalParms_t ), sizeof( vkMaterialParms_t ) ) ) );
	vkm.materialLayout = vkr.device->createBindingLayout( material );

	nvrhi::BindingLayoutDesc update = VK_MaterialLayoutDesc( nvrhi::ShaderType::Compute );
	for ( int i = 0; i < 3; i++ ) {
		update.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
		update.addItem( nvrhi::BindingLayoutItem::Texture_UAV( i ) );
	}
	update.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 3 ) );	// Code Modification - Wet Decals: decal roughness
	update.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 3 ) );	// Code Modification - Decal Metalness: G-buffer params
	update.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkUpdateParms_t ) ) );
	vkm.updateLayout = vkr.device->createBindingLayout( update );

	nvrhi::BindingLayoutDesc debug = VK_MaterialLayoutDesc( nvrhi::ShaderType::All );
	for ( int i = 0; i < 8; i++ ) {
		debug.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	debug.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkGBufferDebugParms_t ) ) );
	vkm.debugLayout = vkr.device->createBindingLayout( debug );

	if ( vkm.classifyCS ) {
		vkm.classifyPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkm.classifyCS ).addBindingLayout( vkm.classifyLayout ) );
	}
	if ( vkm.detailCS ) {
		vkm.detailPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkm.detailCS ).addBindingLayout( vkm.detailLayout ) );
	}
	if ( vkm.argsCS ) {
		vkm.argsPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkm.argsCS ).addBindingLayout( vkm.argsLayout ) );
	}
	nvrhi::IShader *typeShaders[VK_NUM_MATERIAL_TYPES] = { vkm.litCS, vkm.unlitCS };
	for ( int i = 0; i < VK_NUM_MATERIAL_TYPES; i++ ) {
		if ( typeShaders[i] ) {
			vkm.typePipelines[i] = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( typeShaders[i] )
				.addBindingLayout( vkm.materialLayout ).addBindingLayout( VK_BindlessLayout() ) );
		}
	}
	if ( vkm.updateCS ) {
		vkm.updatePipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkm.updateCS ).addBindingLayout( vkm.updateLayout ) );
	}

	{
		nvrhi::BufferDesc desc;
		desc.byteSize = 4 * sizeof( uint32_t );
		desc.structStride = sizeof( uint32_t );
		desc.canHaveUAVs = true;
		desc.debugName = "material tile counts";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkm.tileCounts = vkr.device->createBuffer( desc );
	}
	{
		nvrhi::BufferDesc desc;
		desc.byteSize = VK_NUM_MATERIAL_TYPES * 3 * sizeof( uint32_t );
		desc.structStride = sizeof( uint32_t );
		desc.canHaveUAVs = true;
		desc.isDrawIndirectArgs = true;
		desc.debugName = "material dispatch args";
		desc.initialState = nvrhi::ResourceStates::IndirectArgument;
		desc.keepInitialState = true;
		vkm.args = vkr.device->createBuffer( desc );
	}
	vkm.targetWidth = vkm.targetHeight = 0;
	vkm.prevRenderWidth = vkm.prevRenderHeight = 0;
	vkm.debugPipelineFor = NULL;
	vkm.haveView = false;
	vkm.initialized = vkm.classifyPipeline && vkm.detailPipeline && vkm.argsPipeline && vkm.typePipelines[0] && vkm.typePipelines[1] && vkm.updatePipeline
		&& vkm.decalVS && vkm.decalPS;
	if ( !vkm.initialized ) {
		common->Warning( "Vulkan: the material pipelines couldn't be created" );
	}
}

void VK_Material_Shutdown( void ) {
	vkm.initialized = false;
	vkm.haveView = false;
	vkm.classifySet = vkm.detailSet = vkm.argsSet = vkm.materialSet = vkm.updateSet = vkm.debugSet = nullptr;
	vkm.decalPipeline = vkm.debugPipeline = nullptr;
	vkm.joinedDecalPipeline = nullptr;	// Code Modification - Joined Decals
	vkm.classifyPipeline = vkm.detailPipeline = vkm.argsPipeline = vkm.updatePipeline = nullptr;
	for ( int i = 0; i < VK_NUM_MATERIAL_TYPES; i++ ) {
		vkm.typePipelines[i] = nullptr;
	}
	vkm.classifyLayout = vkm.detailLayout = vkm.argsLayout = vkm.materialLayout = vkm.updateLayout = vkm.debugLayout = nullptr;
	vkm.classifyCS = vkm.detailCS = vkm.argsCS = vkm.litCS = vkm.unlitCS = vkm.updateCS = nullptr;
	vkm.decalVS = vkm.decalPS = vkm.debugVS = vkm.debugPS = nullptr;
	for ( int i = 0; i < VK_GBUFFER_COUNT; i++ ) {
		vkm.gbuffer[i] = nullptr;
	}
	for ( int i = 0; i < VK_DECAL_TARGETS; i++ ) {	// Code Modification - Wet Decals (was 3)
		vkm.decalTargets[i] = nullptr;
	}
	vkm.decalFramebuffer = nullptr;
	vkm.tileRates = nullptr;
	vkm.viewDepth = nullptr;	// Code Modification - Vulkan Renderer Stage 5
	vkm.tileDetail = nullptr;
	// Code Modification - Vulkan Renderer Stage 12
	vkm.paintVolume = nullptr;
	vkm.paintSize[0] = vkm.paintSize[1] = vkm.paintSize[2] = 0;
	// End of Code Modification - Vulkan Renderer Stage 12
	vkm.tiles = vkm.tileCounts = vkm.args = nullptr;
	vkm.targetWidth = vkm.targetHeight = 0;
	memset( vkm.setKey, 0, sizeof( vkm.setKey ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_MaterialTarget( const char *name, int width, int height, nvrhi::Format format, bool uav, bool renderTarget ) {
	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = format;
	desc.isUAV = uav;
	desc.isRenderTarget = renderTarget;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	if ( renderTarget ) {
		desc.setClearValue( nvrhi::Color( 0.0f ) );
	}
	return vkr.device->createTexture( desc );
}

static void VK_EnsureMaterialTargets( void ) {
	if ( vkm.gbuffer[0] && vkm.targetWidth == vkr.width && vkm.targetHeight == vkr.height ) {
		return;
	}
	vkm.targetWidth = vkr.width;
	vkm.targetHeight = vkr.height;
	for ( int i = 0; i < VK_GBUFFER_COUNT; i++ ) {
		vkm.gbuffer[i] = VK_MaterialTarget( vkGBufferNames[i], vkr.width, vkr.height, vkGBufferFormats[i], true, false );
	}
	vkm.viewDepth = VK_MaterialTarget( "G-buffer view depth", vkr.width, vkr.height, nvrhi::Format::R32_FLOAT, true, false );	// Code Modification - Vulkan Renderer Stage 5
	vkm.prevRenderWidth = vkm.prevRenderHeight = 0;	// no tile details at the new size
	// Code Modification - Joined Decals: albedo and specular hold weighted sums there, so half floats (were
	// RGBA8). 16 MB more at 1080p.
	vkm.decalTargets[0] = VK_MaterialTarget( "decal albedo", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT, false, true );
	vkm.decalTargets[1] = VK_MaterialTarget( "decal normal", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT, false, true );
	vkm.decalTargets[2] = VK_MaterialTarget( "decal specular", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT, false, true );
	// End of Code Modification - Joined Decals
	// Code Modification - Wet Decals: roughness target (r roughness, g metalness, both * coverage, a coverage)
	vkm.decalTargets[3] = VK_MaterialTarget( "decal roughness", vkr.width, vkr.height, nvrhi::Format::RGBA8_UNORM, false, true );
	vkm.decalFramebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkm.decalTargets[0] )
		.addColorAttachment( vkm.decalTargets[1] ).addColorAttachment( vkm.decalTargets[2] ).addColorAttachment( vkm.decalTargets[3] ) );
	// End of Code Modification - Wet Decals

	int tilesX = ( vkr.width + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE;
	int tilesY = ( vkr.height + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE;
	vkm.tileRates = VK_MaterialTarget( "VRCS tile rates", tilesX, tilesY, nvrhi::Format::RGBA8_UNORM, true, false );
	vkm.tileDetail = VK_MaterialTarget( "VRCS tile details", tilesX, tilesY, nvrhi::Format::RGBA8_UNORM, true, false );
	vkm.tileCapacity = (uint32_t)( tilesX * tilesY );
	nvrhi::BufferDesc desc;
	desc.byteSize = (uint64_t)vkm.tileCapacity * VK_NUM_MATERIAL_TYPES * sizeof( uint32_t );
	desc.structStride = sizeof( uint32_t );
	desc.canHaveUAVs = true;
	desc.debugName = "material tiles";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	vkm.tiles = vkr.device->createBuffer( desc );

	// blending premultiplied decals over each other: one, one minus source alpha on every target
	if ( !vkm.decalPipeline ) {
		nvrhi::GraphicsPipelineDesc pd;
		pd.VS = vkm.decalVS;
		pd.PS = vkm.decalPS;
		pd.primType = nvrhi::PrimitiveType::TriangleList;
		pd.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		pd.renderState.rasterState.setCullNone();
		for ( int i = 0; i < VK_DECAL_TARGETS; i++ ) {	// Code Modification - Wet Decals (was 3)
			nvrhi::BlendState::RenderTarget &rt = pd.renderState.blendState.targets[i];
			rt.setBlendEnable( true ).setSrcBlend( nvrhi::BlendFactor::One ).setDestBlend( nvrhi::BlendFactor::InvSrcAlpha )
				.setSrcBlendAlpha( nvrhi::BlendFactor::One ).setDestBlendAlpha( nvrhi::BlendFactor::InvSrcAlpha );
		}
		pd.bindingLayouts = { vkm.materialLayout, VK_BindlessLayout() };
		vkm.decalPipeline = vkr.device->createGraphicsPipeline( pd, vkm.decalFramebuffer->getFramebufferInfo() );
		if ( !vkm.decalPipeline ) {
			common->Warning( "Vulkan: creating the decal pipeline failed" );
			vkm.initialized = false;
		}
		// Code Modification - Joined Decals: everything adds up, except the coverage (alpha of the first
		// target), which keeps the largest
		for ( int i = 0; i < VK_DECAL_TARGETS; i++ ) {
			nvrhi::BlendState::RenderTarget &rt = pd.renderState.blendState.targets[i];
			rt.setDestBlend( nvrhi::BlendFactor::One ).setDestBlendAlpha( nvrhi::BlendFactor::One );
			if ( i == 0 ) {
				rt.setBlendOpAlpha( nvrhi::BlendOp::Max );
			}
		}
		vkm.joinedDecalPipeline = vkr.device->createGraphicsPipeline( pd, vkm.decalFramebuffer->getFramebufferInfo() );
		if ( !vkm.joinedDecalPipeline ) {
			common->Warning( "Vulkan: creating the joined decal pipeline failed" );
			vkm.initialized = false;
		}
		// End of Code Modification - Joined Decals
	}
	memset( vkm.setKey, 0, sizeof( vkm.setKey ) );
}

// Code Modification - Vulkan Renderer Stage 12 ///////////////////////////////////////////////////////
// Blend layers: uploads the painted volume when it changed (map load, editor strokes; at most 8 MB, once
// per change) and fills in the volume parameters of the material passes.
extern idCVar r_showBlendLayers;	// tr_blendlayers.cpp

static void VK_UpdatePaintVolume( void ) {
	int generation = 0;
	const blendPaintVolume_t *vol = R_BlendLayers_ActiveVolume( &generation );
	const int size[3] = { vol ? vol->size[0] : 1, vol ? vol->size[1] : 1, vol ? vol->size[2] : 1 };
	bool upload = !vkm.paintVolume || generation != vkm.paintGeneration;
	if ( !vkm.paintVolume || size[0] != vkm.paintSize[0] || size[1] != vkm.paintSize[1] || size[2] != vkm.paintSize[2] ) {
		nvrhi::TextureDesc desc;
		desc.width = size[0];
		desc.height = size[1];
		desc.depth = size[2];
		desc.dimension = nvrhi::TextureDimension::Texture3D;
		desc.format = nvrhi::Format::RGBA8_UNORM;
		desc.debugName = "blend paint volume";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkm.paintVolume = vkr.device->createTexture( desc );
		vkm.paintSize[0] = size[0];
		vkm.paintSize[1] = size[1];
		vkm.paintSize[2] = size[2];
		upload = true;
	}
	// a volume switched off by r_blendLayers keeps its texture; the shader ignores it
	if ( upload && vkm.paintVolume ) {
		static const byte black[4] = { 0, 0, 0, 0 };
		const byte *data = vol ? vol->texels.Ptr() : black;
		const size_t rowPitch = (size_t)size[0] * 4;
		VK_UploadList()->writeTexture( vkm.paintVolume, 0, 0, data, rowPitch, rowPitch * size[1] );
		VK_NoteUpload( rowPitch * size[1] * size[2] );
		vkm.paintGeneration = generation;
	}

	vkMaterialParms_t &p = vkm.materialParms;
	memset( &p, 0, sizeof( p ) );
	if ( vol ) {
		const idVec3 extent = vol->bounds[1] - vol->bounds[0];
		p.blendVolume = 1;
		p.blendDebug = r_showBlendLayers.GetInteger() == 2 ? 1 : 0;
		for ( int i = 0; i < 3; i++ ) {
			p.volumeScale[i] = 1.0f / extent[i];
			p.volumeBias[i] = -vol->bounds[0][i] / extent[i];
		}
	}
}
// End of Code Modification - Vulkan Renderer Stage 12 /////////////////////////////////////////////////

static void VK_EnsureMaterialSets( void ) {
	// Code Modification - Texture Streaming: 23 with the MIP feedback buffer
	const void *key[23] = {	// Code Modification - Vulkan Renderer Stage 12: 22
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_Meshlets(), VK_Scene_MeshletVertices(), VK_Scene_MeshletTriangles(),
		VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(),
		VK_VisBuffer_Clusters(), VK_Scene_Surfaces(), vkm.tiles.Get(), VK_VisBuffer_IDs(), VK_VisBuffer_Depth(),
		vkm.gbuffer[0].Get(), vkm.decalTargets[0].Get(), vkm.tileRates.Get(), VK_VisBuffer_ViewConstants(),
		vkm.paintVolume.Get(), VK_VT_TableBuffer(), VK_VT_FeedbackBuffer(), VK_Stream_FeedbackBuffer(), NULL };	// Code Modification - Vulkan Renderer Stage 12
	if ( !memcmp( key, vkm.setKey, sizeof( key ) ) && vkm.materialSet ) {
		return;
	}
	memcpy( vkm.setKey, key, sizeof( key ) );

	nvrhi::BindingSetDesc classify;
	classify.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, VK_VisBuffer_ViewConstants() ) );
	classify.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, VK_VisBuffer_Clusters() ) );
	classify.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 10, VK_Scene_Surfaces() ) );
	classify.addItem( nvrhi::BindingSetItem::Texture_SRV( 13, VK_VisBuffer_IDs() ) );
	classify.addItem( nvrhi::BindingSetItem::Texture_SRV( 15, vkm.tileDetail ) );
	classify.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkm.tiles ) );
	classify.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkm.tileCounts ) );
	classify.addItem( nvrhi::BindingSetItem::Texture_UAV( 2, vkm.tileRates ) );
	classify.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkClassifyParms_t ) ) );
	vkm.classifySet = vkr.device->createBindingSet( classify, vkm.classifyLayout );

	vkm.detailSet = nullptr;	// VK_Material_AddDetailPass

	nvrhi::BindingSetDesc args;
	args.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkm.tileCounts ) );
	args.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkm.args ) );
	args.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkMaterialArgsParms_t ) ) );
	vkm.argsSet = vkr.device->createBindingSet( args, vkm.argsLayout );

	nvrhi::IBuffer *buffers[13] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_Meshlets(), VK_Scene_MeshletVertices(), VK_Scene_MeshletTriangles(),
		VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(),
		VK_VisBuffer_Clusters(), VK_Scene_Surfaces(), vkm.tiles, vkm.tileCounts };
	nvrhi::BindingSetDesc material;
	material.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, VK_VisBuffer_ViewConstants() ) );
	for ( int i = 0; i <= 12; i++ ) {
		material.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( i, buffers[i] ) );
	}
	material.addItem( nvrhi::BindingSetItem::Texture_SRV( 13, VK_VisBuffer_IDs() ) );
	material.addItem( nvrhi::BindingSetItem::Texture_SRV( 14, VK_VisBuffer_Depth() ) );
	material.addItem( nvrhi::BindingSetItem::Texture_SRV( 15, vkm.paintVolume ) );	// Code Modification - Vulkan Renderer Stage 12
	material.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 16, VK_VT_TableBuffer() ) );	// Code Modification - Vulkan Renderer Stage 12
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		material.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	for ( int i = 0; i < VK_GBUFFER_COUNT; i++ ) {
		material.addItem( nvrhi::BindingSetItem::Texture_UAV( i, vkm.gbuffer[i] ) );
	}
	material.addItem( nvrhi::BindingSetItem::Texture_UAV( VK_GBUFFER_COUNT, vkm.viewDepth ) );	// Code Modification - Vulkan Renderer Stage 5
	material.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( VK_GBUFFER_COUNT + 1, VK_VT_FeedbackBuffer() ) );	// Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming
	material.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( VK_GBUFFER_COUNT + 2, VK_Stream_FeedbackBuffer() ) );
	// End of Code Modification - Texture Streaming
	material.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, Max( sizeof( vkDecalParms_t ), sizeof( vkMaterialParms_t ) ) ) );	// Code Modification - Vulkan Renderer Stage 12
	vkm.materialSet = vkr.device->createBindingSet( material, vkm.materialLayout );

	nvrhi::BindingSetDesc update;
	for ( int i = 0; i < 3; i++ ) {
		update.addItem( nvrhi::BindingSetItem::Texture_SRV( i, vkm.decalTargets[i] ) );
		update.addItem( nvrhi::BindingSetItem::Texture_UAV( i, vkm.gbuffer[i == 0 ? VK_GBUFFER_ALBEDO : ( i == 1 ? VK_GBUFFER_NORMAL : VK_GBUFFER_SPECULAR )] ) );
	}
	update.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkm.decalTargets[3] ) );	// Code Modification - Wet Decals
	update.addItem( nvrhi::BindingSetItem::Texture_UAV( 3, vkm.gbuffer[VK_GBUFFER_PARAMS] ) );	// Code Modification - Decal Metalness
	update.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkUpdateParms_t ) ) );
	vkm.updateSet = vkr.device->createBindingSet( update, vkm.updateLayout );

	nvrhi::BindingSetDesc debug;
	for ( int i = 0; i < VK_GBUFFER_COUNT; i++ ) {
		debug.addItem( nvrhi::BindingSetItem::Texture_SRV( i, vkm.gbuffer[i] ) );
	}
	debug.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, VK_VisBuffer_IDs() ) );
	debug.addItem( nvrhi::BindingSetItem::Texture_SRV( 7, vkm.tileRates ) );
	debug.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkGBufferDebugParms_t ) ) );
	vkm.debugSet = vkr.device->createBindingSet( debug, vkm.debugLayout );
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

static void VK_MaterialPass( nvrhi::ICommandList *cmd, void * ) {
	// classification and VRCS rates, then the dispatch arguments
	cmd->clearBufferUInt( vkm.tileCounts, 0 );
	nvrhi::ComputeState state;
	state.pipeline = vkm.classifyPipeline;
	state.bindings = { vkm.classifySet };
	cmd->setComputeState( state );
	cmd->setPushConstants( &vkm.classifyParms, sizeof( vkm.classifyParms ) );
	cmd->dispatch( ( vkm.renderWidth + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE, ( vkm.renderHeight + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE );

	vkMaterialArgsParms_t argsParms = { vkm.tileCapacity, (uint32_t)VK_NUM_MATERIAL_TYPES, { 0, 0 } };
	state.pipeline = vkm.argsPipeline;
	state.bindings = { vkm.argsSet };
	cmd->setComputeState( state );
	cmd->setPushConstants( &argsParms, sizeof( argsParms ) );
	cmd->dispatch( 1 );

	// one indirect dispatch per material type
	// Code Modification - Vulkan Renderer Stage 12: with the blend layer volume parameters
	vkMaterialParms_t parms = vkm.materialParms;
	parms.tileCapacity = vkm.tileCapacity;
	parms.vrcs = vkm.classifyParms.vrcs;
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Vulkan Renderer Stage 12: virtual texture page requests, "none" where nothing writes
	if ( vkm.vtSlot >= 0 ) {
		VK_VT_ClearFeedback( cmd );
	}
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming: "not sampled" for every slot, then the passes write their requests
	VK_Stream_ClearFeedback( cmd );
	// End of Code Modification - Texture Streaming
	for ( int type = 0; type < VK_NUM_MATERIAL_TYPES; type++ ) {
		nvrhi::ComputeState typeState;
		typeState.pipeline = vkm.typePipelines[type];
		typeState.bindings = { vkm.materialSet, VK_BindlessTable() };
		typeState.indirectParams = vkm.args;
		cmd->setComputeState( typeState );
		cmd->setPushConstants( &parms, sizeof( parms ) );
		cmd->dispatchIndirect( type * 3 * sizeof( uint32_t ) );
	}
	// Code Modification - Vulkan Renderer Stage 12: to the CPU, read when the GPU finished this frame
	if ( vkm.vtSlot >= 0 ) {
		VK_VT_CopyFeedback( cmd, vkm.vtSlot );
	}
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming
	VK_Stream_CopyFeedback( cmd );
	// End of Code Modification - Texture Streaming
}

// Code Modification - Joined Decals: the decal pass runs in up to two rounds (it was one). First the decals
// that are stacked in order (bullet holes, scorch marks, the level's decals), then the wet ones, whose blending
// gives the same result in any order: sums of color, normal, specular and roughness weighted by coverage, and
// the largest coverage. The G-buffer update divides by the weights, so a pool made of many splats is one
// layer: no edges of one splat on top of another, and nothing that could swap places. A round without decals is
// skipped. Cost of the second round: clearing the targets and one more G-buffer update over the view.
// Code Modification - Decal Transmittance: join 2 = transmitting decals (blood): a third round, as its color target
// holds sums of optical depths. They multiply the albedo below, stacked and joined decals included.
static void VK_DecalRound( nvrhi::ICommandList *cmd, size_t first, size_t count, int join ) {
	if ( count == 0 ) {
		return;
	}
	for ( int i = 0; i < VK_DECAL_TARGETS; i++ ) {
		cmd->clearTextureFloat( vkm.decalTargets[i], nvrhi::AllSubresources, nvrhi::Color( 0.0f ) );
	}
	nvrhi::GraphicsState state;
	state.pipeline = join ? vkm.joinedDecalPipeline : vkm.decalPipeline;
	state.framebuffer = vkm.decalFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkm.renderWidth, (float)vkm.renderHeight ) );
	state.bindings = { vkm.materialSet, VK_BindlessTable() };
	cmd->setGraphicsState( state );
	for ( size_t i = first; i < first + count; i++ ) {
		vkDecalParms_t parms = vkm.decalParms;
		parms.instance = vkm.decals[i].instance;
		parms.join = (uint32_t)join;
		// the pipeline's layout is shared with the material passes: its whole push constant block has to be set
		// (NVRHI's validation layer drops the draw otherwise, so there were no decals with r_vkValidation)
		byte block[sizeof( vkDecalParms_t ) > sizeof( vkMaterialParms_t ) ? sizeof( vkDecalParms_t ) : sizeof( vkMaterialParms_t )] = {};
		memcpy( block, &parms, sizeof( parms ) );
		cmd->setPushConstants( block, sizeof( block ) );
		cmd->draw( nvrhi::DrawArguments().setStartVertexLocation( vkm.decals[i].firstIndex ).setVertexCount( vkm.decals[i].numIndexes ) );
	}

	// the deferred G-buffer update
	vkUpdateParms_t update = { { vkm.renderWidth, vkm.renderHeight }, join, join == 1 ? r_vkDecalJoinDeepen.GetFloat() : 0.0f };
	// Code Modification - Visible Blood
	if ( join == 2 && r_vkLiquidMinLight.GetFloat() > 0.0f ) {
		update.deepen = -idMath::Log( Max( r_vkLiquidMinLight.GetFloat(), 0.001f ) ) / idMath::Log( 2.0f );
	}
	// End of Code Modification - Visible Blood
	update.body = join == 2 ? r_vkLiquidBody.GetFloat() : 0.0f;	// Code Modification - Blood Body
	nvrhi::ComputeState cs;
	cs.pipeline = vkm.updatePipeline;
	cs.bindings = { vkm.updateSet };
	cmd->setComputeState( cs );
	cmd->setPushConstants( &update, sizeof( update ) );
	cmd->dispatch( ( vkm.renderWidth + 7 ) / 8, ( vkm.renderHeight + 7 ) / 8 );
}

static void VK_DecalPass( nvrhi::ICommandList *cmd, void * ) {
	const size_t numJoined = Min( (size_t)vkm.numJoinedDecals, vkm.decals.size() );
	const size_t numStacked = vkm.decals.size() - numJoined;
	const size_t numTransmitting = Min( (size_t)vkm.numTransmittingDecals, numJoined );	// Code Modification - Decal Transmittance
	VK_DecalRound( cmd, 0, numStacked, 0 );
	VK_DecalRound( cmd, numStacked, numJoined - numTransmitting, 1 );
	VK_DecalRound( cmd, vkm.decals.size() - numTransmitting, numTransmitting, 2 );	// Code Modification - Decal Transmittance
}
// End of Code Modification - Joined Decals

// Measures the history view's finished G-buffer (after decals) for the next frame's VRCS classification: six reads
// per pixel, instead of the two copies of the picture kept for it before.
static void VK_TileDetailPass( nvrhi::ICommandList *cmd, void * ) {
	nvrhi::ComputeState state;
	state.pipeline = vkm.detailPipeline;
	state.bindings = { vkm.detailSet };
	cmd->setComputeState( state );
	cmd->setPushConstants( &vkm.detailParms, sizeof( vkm.detailParms ) );
	cmd->dispatch( ( vkm.renderWidth + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE, ( vkm.renderHeight + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE );
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

void VK_Material_AddPasses( const viewDef_t *view ) {
	vkm.haveView = false;
	vkm.vtSlot = -1;	// Code Modification - Vulkan Renderer Stage 12
	if ( !vkm.initialized || !VK_VisBuffer_HasView() ) {
		return;
	}
	VK_EnsureMaterialTargets();
	if ( !vkm.initialized ) {
		return;
	}
	VK_UpdatePaintVolume();	// Code Modification - Vulkan Renderer Stage 12: before the sets, it may recreate the texture
	// Code Modification - Vulkan Renderer Stage 12: virtual texturing streams in last frames' requests and
	// may grow its buffers, so before the sets too. Nothing below returns early: a started feedback is
	// always written and copied.
	{
		int w = 0, h = 0;
		VK_VisBuffer_RenderSize( &w, &h );
		vkVTViewParms_t vt;
		VK_VT_BeginView( VK_Backend_IsHistoryView(), w, h, vt );
		vkMaterialParms_t &p = vkm.materialParms;
		memcpy( p.vtCache, vt.cache, sizeof( p.vtCache ) );
		memcpy( p.vtLayers, vt.cacheTextures, sizeof( p.vtLayers ) );
		p.vtFeedbackWidth = vt.feedbackWidth;
		p.vtFeedbackScale = vt.feedbackScale;
		p.vtLodBias = vt.lodBias;
		p.vtFlags = vt.flags;
		vkm.vtSlot = VK_VT_RecordSlot();
	}
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Texture Streaming: the history view reports which texture sizes it sampled
	vkm.materialParms.streamFlags = VK_Stream_BeginView( VK_Backend_IsHistoryView() );
	vkm.materialParms.streamFlags |= r_vkMaterialShine.GetBool() ? 2 : 0;	// Code Modification - Material Shine
	// End of Code Modification - Texture Streaming
	vkm.materialParms.textureDetail = VK_Fsr_TextureDetail();	// Code Modification - FSR Upscaling
	VK_EnsureMaterialSets();

	VK_VisBuffer_RenderSize( &vkm.renderWidth, &vkm.renderHeight );
	VK_VisBuffer_ViewportRect( vkm.viewportRect );

	vkClassifyParms_t &c = vkm.classifyParms;
	memset( &c, 0, sizeof( c ) );
	c.tileCapacity = vkm.tileCapacity;
	// last frame's tile details are the rate source; there is none in the first frame (or after a resize)
	// Code Modification - Vulkan Renderer Stage 6: and none for subviews and GUI 3D views, which shade
	// every pixel and keep the history view's size
	const bool historyView = VK_Backend_IsHistoryView();
	c.vrcs = r_vkVRCS.GetBool() && historyView && vkm.prevRenderWidth > 0 ? ( r_vkVRCSSharp.GetBool() ? 2 : 1 ) : 0;
	// End of Code Modification - Vulkan Renderer Stage 6
	c.refresh = r_vkVRCSSharp.GetBool() ? 8 + ( (uint32_t)vkr.frameSerial & 7 ) : 0;
	c.previousTiles[0] = ( vkm.prevRenderWidth + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE;
	c.previousTiles[1] = ( vkm.prevRenderHeight + VK_MATERIAL_TILE - 1 ) / VK_MATERIAL_TILE;
	c.previousScale[0] = vkm.prevRenderWidth > 0 ? (float)vkm.prevRenderWidth / vkm.renderWidth : 1.0f;
	c.previousScale[1] = vkm.prevRenderHeight > 0 ? (float)vkm.prevRenderHeight / vkm.renderHeight : 1.0f;
	if ( historyView ) {
		vkm.prevRenderWidth = vkm.prevRenderHeight = 0;	// until VK_Material_AddDetailPass has measured this one
	}

	// Vulkan depth of the view's projection as depth = alpha + beta / w (VK_ViewProjection moves the
	// OpenGL depth range to [0, 1]): the decal pass's distance test
	vkm.depthAlpha = 0.5f * ( 1.0f - view->projectionMatrix[10] );
	vkm.depthBeta = 0.5f * view->projectionMatrix[14];

	VK_Graph_AddPass( "materials", VKQ_GRAPHICS, VK_MaterialPass, NULL );

	const std::vector<uint32_t> &decals = VK_Scene_DecalInstances();
	vkm.numJoinedDecals = VK_Scene_NumJoinedDecals();	// Code Modification - Joined Decals
	vkm.numTransmittingDecals = VK_Scene_NumTransmittingDecals();	// Code Modification - Decal Transmittance
	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuGeometry_t> &geometries = VK_Scene_GeometryTable();
	vkm.decals.resize( decals.size() );
	for ( size_t i = 0; i < decals.size(); i++ ) {
		vkm.decals[i].instance = decals[i];
		vkm.decals[i].firstIndex = 0;
		vkm.decals[i].numIndexes = geometries[instances[decals[i]].geometry].numIndexes;
	}
	vkDecalParms_t &dp = vkm.decalParms;
	memset( &dp, 0, sizeof( dp ) );
	dp.depthAlpha = vkm.depthAlpha;
	dp.depthBeta = vkm.depthBeta;
	// Code Modification - Texture Relief: walls under decals may be this much deeper than the flat decal
	dp.depthTolerance = r_vkDecalDepthTolerance.GetFloat() + VK_Relief_DecalTolerance();
	dp.depthScale = r_vkDecalDepthScale.GetFloat();
	// most of the level's decals need no blending with others, and leave the list
	VK_LevelDecals_AddPass( view, dp, vkm.decals, vkm.decals.size() - Min( (size_t)vkm.numJoinedDecals, vkm.decals.size() ) );
	if ( !vkm.decals.empty() && vkm.decalPipeline ) {
		VK_Graph_AddPass( "decals + G-buffer update", VKQ_GRAPHICS, VK_DecalPass, NULL );
	}
	VK_Decals_AddPasses( view );
	vkm.haveView = true;
}

// After the lighting, whose image tells how bright a tile is on the screen.
void VK_Material_AddDetailPass( nvrhi::ITexture *litImage ) {
	if ( !vkm.haveView || !litImage || !r_vkVRCS.GetBool() || !VK_Backend_IsHistoryView() ) {
		return;
	}
	if ( !vkm.detailSet || vkm.detailLit != litImage ) {
		nvrhi::BindingSetDesc detail;
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkm.gbuffer[VK_GBUFFER_ALBEDO] ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkm.gbuffer[VK_GBUFFER_NORMAL] ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, vkm.gbuffer[VK_GBUFFER_SPECULAR] ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkm.gbuffer[VK_GBUFFER_EMISSIVE] ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkm.gbuffer[VK_GBUFFER_MOTION] ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 5, vkm.tileRates ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, litImage ) );
		detail.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkm.tileDetail ) );
		detail.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkDetailParms_t ) ) );
		vkm.detailSet = vkr.device->createBindingSet( detail, vkm.detailLayout );
		vkm.detailLit = litImage;
	}
	vkDetailParms_t &d = vkm.detailParms;
	d.renderSize[0] = vkm.renderWidth;
	d.renderSize[1] = vkm.renderHeight;
	d.contrastLimit = r_vkVRCSContrast.GetFloat();
	d.motionLimit = r_vkVRCSMotion.GetFloat();
	d.darkLimit = r_vkVRCSDark.GetFloat();
	d.sharp = r_vkVRCSSharp.GetBool() ? 1 : 0;
	VK_Graph_AddPass( "VRCS tile details", VKQ_GRAPHICS, VK_TileDetailPass, NULL );
	vkm.prevRenderWidth = vkm.renderWidth;
	vkm.prevRenderHeight = vkm.renderHeight;
}

/*
================================================================================================

	Debug view

================================================================================================
*/

void VK_Material_DrawDebug( nvrhi::ICommandList *cmd ) {
	int mode = r_vkShowGBuffer.GetInteger();
	if ( mode <= 0 || !vkm.haveView || !vkm.debugSet || !vkr.backFramebuffer || !vkm.debugPS ) {
		return;
	}
	if ( !vkm.debugPipeline || vkm.debugPipelineFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkm.debugVS;
		desc.PS = vkm.debugPS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone();
		desc.bindingLayouts = { vkm.debugLayout };
		vkm.debugPipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkm.debugPipelineFor = vkr.backFramebuffer.Get();
		if ( !vkm.debugPipeline ) {
			return;
		}
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkm.debugPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { vkm.debugSet };
	cmd->setGraphicsState( state );
	vkGBufferDebugParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = vkm.viewportRect[i];
	}
	parms.renderSize[0] = vkm.renderWidth;
	parms.renderSize[1] = vkm.renderHeight;
	parms.mode = (uint32_t)mode;
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
}

nvrhi::ITexture *VK_Material_GBuffer( int index ) {
	if ( index < 0 || index >= VK_GBUFFER_COUNT ) {
		return NULL;
	}
	return vkm.gbuffer[index];
}

// Code Modification - Vulkan Renderer Stage 5: inputs of the lighting passes
nvrhi::ITexture *VK_Material_ViewDepth( void ) {
	return vkm.viewDepth;
}

bool VK_Material_HasView( void ) {
	return vkm.haveView;
}

nvrhi::IBindingLayout *VK_Material_Layout( void ) {
	return vkm.materialLayout;
}

nvrhi::IBindingSet *VK_Material_Set( void ) {
	return vkm.materialSet;
}

size_t VK_Material_PushBytes( void ) {
	return Max( sizeof( vkDecalParms_t ), sizeof( vkMaterialParms_t ) );
}

nvrhi::ITexture *VK_Material_TileRates( void ) {
	return vkm.tileRates;
}
// End of Code Modification - Vulkan Renderer Stage 5

// End of Code Modification - Vulkan Renderer Stage 4 /////////////////////////////////////////////////
