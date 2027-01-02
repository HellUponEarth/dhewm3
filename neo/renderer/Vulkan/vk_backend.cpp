/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI), with a fix by HellUponEarth.
The fog and the loop over material stages are adapted from id Software's renderer/draw_common.cpp, tr_render.cpp and RenderSystem_init.cpp.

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

// The back end: takes the frame's command list from the front end (RB_VK_ExecuteBackEndCommands) and draws
// every view in it (VK_DrawView).
//
// A 3D view runs in this order; each line is a file of its own:
//   vk_scene.cpp		VK_Scene_BuildView		what is in the view, as buffers for the graphics card
//   vk_visbuffer.cpp	VK_VisBuffer_AddPasses	which triangle is in which pixel
//   vk_material.cpp	VK_Material_AddPasses	colour, normal and roughness of each pixel, decals
//   vk_raytrace.cpp	VK_RT_AddPasses			the world the shadow and reflection rays go through
//   vk_lighting.cpp	VK_Lighting_AddPasses	lights, shadows, bounce light, reflections
//   vk_particles.cpp, vk_gas.cpp, vk_fluid.cpp	smoke, fire and blood that are simulated
//   vk_graph.cpp		VK_Graph_Execute		records all of it, on several threads
//   here:				glass, particles, screens and fog on top, one surface after the other
//   vk_post.cpp		VK_Post_Resolve			upscaling, bloom, tone mapping
//
// Menus, the HUD, the console and everything translucent go through VK_RenderShaderPasses: every stage of a
// material with its blend, alpha test, texgen and texture matrix. New stage keyword: there, and in Material.cpp.
// Their vertexes come from the vertex cache and are copied into the frame's stream buffer once per frame.
//
// The window framebuffer (vkr.backColor / backDepth) is drawn into at the old renderer's resolution
// and blitted into the swapchain image with r_brightness / r_gamma applied (VK_Backend_Present).

// NVRHI pulls in C++ standard headers, which must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>

#include "sys/platform.h"
#include "sys/sys_imgui.h"
#include "framework/CrashReport.h"
#include "renderer/VertexCache.h"
#include "renderer/Cinematic.h"
#include "renderer/tr_local.h"
#include "renderer/MarsSky.h"
#include "renderer/RenderStats.h"
#include "renderer/Model_local.h"	// idRenderModelPrt

#include <unordered_map>

#include "framework/FrameTimes.h"
#include "renderer/Vulkan/vk_local.h"


// must match StageParms in shaders/common.glsl (std140, every member 16 byte aligned)
typedef struct {
	float	mvp[16];
	float	texMatrixS[4];
	float	texMatrixT[4];
	float	texGenS[4];
	float	texGenT[4];
	float	texGenQ[4];
	float	modelMatrixX[4];
	float	modelMatrixY[4];
	float	modelMatrixZ[4];
	float	localViewOrigin[4];
	float	color[4];
	float	vertexColorScale[4];
	float	vertexColorAdd[4];
	float	clipPlane[4];
	int		texInfo[4];
	int		bumpInfo[4];
	float	alphaTest[4];
	// the second and third texture and four program
	// specific vectors of the light volume (fog / blend light) and heat haze programs
	int		tex1Info[4];
	int		tex2Info[4];
	float	extra[4][4];
	// the fourth and fifth texture and the stage's vertexParms
	// of the remaster glass and liquid programs
	int		tex3Info[4];
	int		tex4Info[4];
	float	prog[4][4];
} vkStageUniforms_t;

// texgen and texture type values of common.glsl
enum {
	VK_TG_EXPLICIT,
	VK_TG_DIFFUSE_CUBE,
	VK_TG_SKYBOX_CUBE,
	VK_TG_SCREEN,
	VK_TG_REFLECT_CUBE
};
enum {
	VK_TT_2D,
	VK_TT_CUBE,
	VK_TT_3D
};
enum {
	VK_ATEST_NONE,
	VK_ATEST_GREATER,
	VK_ATEST_EQ_255,
	VK_ATEST_LT_128,
	VK_ATEST_GE_128
};

// the fragment programs of the stage pipelines
enum {
	VK_PROGRAM_STAGE,			// stage.frag: one material stage
	VK_PROGRAM_LIGHT_VOLUME,	// lightvolume.frag: fog and blend lights
	VK_PROGRAM_HEAT_HAZE,		// heathaze.frag: the stock heatHaze ARB programs
	VK_PROGRAM_REMASTER_GLASS,	// remaster_glass.frag: stages that name d3remaster_glass.vfp
	VK_PROGRAM_REMASTER_LIQUID,	// remaster_liquid.frag: stages that name d3remaster_liquid.vfp
	VK_PROGRAM_SKY,				// sky.frag: the sky of Mars
	VK_NUM_PROGRAMS
};

// stage draws per frame; every draw writes a new version of the volatile constant buffer, and NVRHI
// keeps the versions of all frames in flight in one ring
static const uint32_t VK_MAX_STAGE_DRAWS = 32768;

// geometry of a surface copied into the stream buffer this frame
typedef struct {
	nvrhi::IBuffer *	vertexBuffer;
	uint64_t			vertexOffset;
	nvrhi::IBuffer *	indexBuffer;
	uint64_t			indexOffset;
	nvrhi::IBuffer *	texCoordBuffer;		// skybox texgen coordinates, NULL when not needed
	uint64_t			texCoordOffset;
	uint32_t			numIndexes;			// the relief mesh has its own
	bool				packed;				// from the scene pools
} vkGeometry_t;

// geometry is keyed by its vertexes and its indexes, because
// the light interaction surfaces (fog, blend lights, translucent interactions) share the vertexes of
// their surface but have their own index lists
typedef struct {
	const void *	vertexes;
	const void *	indexes;
} vkGeometryKey_t;

struct vkGeometryKeyHash_t {
	size_t operator()( const vkGeometryKey_t &k ) const {
		return std::hash<const void *>()( k.vertexes ) ^ ( std::hash<const void *>()( k.indexes ) * 31 );
	}
};

struct vkGeometryKeyEqual_t {
	bool operator()( const vkGeometryKey_t &a, const vkGeometryKey_t &b ) const {
		return a.vertexes == b.vertexes && a.indexes == b.indexes;
	}
};

// a framebuffer for drawing into one mip level / cube face of a texture (copies)
typedef struct {
	nvrhi::FramebufferHandle	fb;
	uint64_t					lastUsed;
} vkTargetFramebuffer_t;

static struct {
	bool							initialized;

	// shaders
	nvrhi::ShaderHandle				stageVS;
	nvrhi::ShaderHandle				stageFS;
	nvrhi::ShaderHandle				programFS[VK_NUM_PROGRAMS];
	nvrhi::ShaderHandle				fullscreenVS;
	nvrhi::ShaderHandle				presentFS;
	nvrhi::ShaderHandle				hdrFS;
	nvrhi::BindingLayoutHandle		hdrLayout;
	nvrhi::GraphicsPipelineHandle	hdrPipeline;
	nvrhi::Format					hdrFormat;
	nvrhi::BindingSetHandle			hdrSet;
	nvrhi::ITexture *				hdrSetFor[2];
	nvrhi::ShaderHandle				copyFS;

	// material stages
	nvrhi::InputLayoutHandle		stageInput;
	nvrhi::InputLayoutHandle		packedInput;
	nvrhi::ShaderHandle				packedVS;
	const drawSurf_t *				foundSurf;		// VK_Backend_PackedSurface() found its geometry for the draw that follows
	bool							foundSky;
	uint64_t						foundSerial;
	vkGeometry_t					foundGeometry;
	nvrhi::BindingLayoutHandle		stageLayout;
	nvrhi::BufferHandle				stageCB;
	nvrhi::BindingSetHandle			stageSet;
	std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle>	stagePipelines;
	idList<idVec2>					depthBiases;	// (factor, units) pairs, indexed by the pipeline key

	// present / copies: one texture and push constants
	nvrhi::BindingLayoutHandle		blitLayout;
	std::unordered_map<nvrhi::ITexture *, nvrhi::BindingSetHandle>	blitSets;
	nvrhi::ITexture *				blitSetsFor;	// backColor the blit sets were made for
	nvrhi::GraphicsPipelineHandle	presentPipeline;
	nvrhi::Format					presentFormat;
	std::unordered_map<int, nvrhi::GraphicsPipelineHandle>	copyPipelines;	// by format
	std::unordered_map<uint64_t, vkTargetFramebuffer_t>	copyTargets;

	// per frame geometry of the surfaces, keyed by the vertex cache blocks of vertexes and indexes
	std::unordered_map<vkGeometryKey_t, vkGeometry_t, vkGeometryKeyHash_t, vkGeometryKeyEqual_t>	geometry;
	uint64_t						geometrySerial;

	// current view
	const viewDef_t *				view;
	bool							is3D;
	bool							lit;			// the lit image was composited
	// the view whose results the next frame reuses (the first
	// main view of a frame; subviews and GUI 3D views come before or after it)
	bool							historyView;
	uint64_t						historyViewSerial;	// frame that has its history view
	nvrhi::Viewport					viewport;		// top-down window framebuffer pixels
	int								draws;			// stage draws this frame
	// why the last stage draw did (or didn't) draw
	int								lastDrawResult;
	// soft particles read a copy of the view's opaque depth,
	// made once per view at its first soft particle surface (backDepth itself is the bound attachment)
	nvrhi::TextureHandle			sceneDepthCopy;
	int								sceneDepthSlot;	// bindless slot of the copy, -1 none this view
	bool							sceneDepthCopied;	// tried this view
	int								halfState;		// this view: 0 = not tried yet, 1 = ready, -1 = full resolution only
	int								halfDepthSlot;	// bindless slot of the layer's depth
	bool							halfDrawing;	// stage draws go into the layer
	bool							halfUsed;		// the layer holds something that isn't in the picture yet
	nvrhi::Rect						halfRect;		// where, in window pixels
	int								halfComposites;	// of this view
} vkb;

// vkDumpSurfaces: prints every surface of the next main view with the result of its depth fill draw, so a
// surface that the visibility buffer shows but the stage passes miss can be found in a log.
enum {
	VK_DRAW_SKIPPED = -1,		// the material rules drew nothing (no enabled stage, translucent, ...)
	VK_DRAW_OK = 0,
	VK_DRAW_NO_PIPELINE,
	VK_DRAW_NO_GEOMETRY,
	VK_DRAW_EMPTY_SCISSOR,
	VK_DRAW_RING_FULL
};
static bool vkDumpSurfacesNextView = false;

/*
====================
VK_DumpSurfaces_f
====================
*/
static void VK_DumpSurfaces_f( const idCmdArgs &args ) {
	vkDumpSurfacesNextView = true;
	common->Printf( "the next main view's surfaces will be printed\n" );
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_CreateShader
====================
*/
static nvrhi::ShaderHandle VK_CreateShader( const char *name, nvrhi::ShaderType type, bool packedInput = false ) {	// + packedInput
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name, packedInput );
	if ( !bin ) {
		common->FatalError( "Vulkan: shader %s is missing", name );
	}
	nvrhi::ShaderDesc desc;
	desc.setShaderType( type ).setDebugName( name ).setEntryName( "main" );
	nvrhi::ShaderHandle shader = vkr.device->createShader( desc, bin->code, bin->size );
	if ( !shader ) {
		common->FatalError( "Vulkan: creating shader %s failed", name );
	}
	return shader;
}

/*
====================
VK_Backend_Init
====================
*/
void VK_Backend_Init( void ) {
	nvrhi::IDevice *device = vkr.device;

	vkb.stageVS = VK_CreateShader( "stage.vert", nvrhi::ShaderType::Vertex );
	vkb.stageFS = VK_CreateShader( "stage.frag", nvrhi::ShaderType::Pixel );
	vkb.programFS[VK_PROGRAM_STAGE] = vkb.stageFS;
	vkb.programFS[VK_PROGRAM_LIGHT_VOLUME] = VK_CreateShader( "lightvolume.frag", nvrhi::ShaderType::Pixel );
	vkb.programFS[VK_PROGRAM_HEAT_HAZE] = VK_CreateShader( "heathaze.frag", nvrhi::ShaderType::Pixel );
	vkb.programFS[VK_PROGRAM_REMASTER_GLASS] = VK_CreateShader( "remaster_glass.frag", nvrhi::ShaderType::Pixel );
	vkb.programFS[VK_PROGRAM_REMASTER_LIQUID] = VK_CreateShader( "remaster_liquid.frag", nvrhi::ShaderType::Pixel );
	vkb.programFS[VK_PROGRAM_SKY] = VK_CreateShader( "sky.frag", nvrhi::ShaderType::Pixel );
	vkb.historyViewSerial = 0;
	vkb.historyView = false;
	cmdSystem->RemoveCommand( "vkDumpSurfaces" );
	cmdSystem->AddCommand( "vkDumpSurfaces", VK_DumpSurfaces_f, CMD_FL_RENDERER, "prints the next main view's surfaces and their depth fill results" );
	vkb.fullscreenVS = VK_CreateShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkb.presentFS = VK_CreateShader( "present.frag", nvrhi::ShaderType::Pixel );
	vkb.copyFS = VK_CreateShader( "copy.frag", nvrhi::ShaderType::Pixel );

	// idDrawVert in buffer 0 (locations follow the attribute order), skybox coordinates in buffer 1
	// the tangents (locations 5, 6) for the forward interaction
	// pass; the stage shaders don't read them
	nvrhi::VertexAttributeDesc attribs[7];
	attribs[0].setName( "POSITION" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, xyz ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[1].setName( "TEXCOORD" ).setFormat( nvrhi::Format::RG32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, st ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[2].setName( "NORMAL" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, normal ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[3].setName( "COLOR" ).setFormat( nvrhi::Format::RGBA8_UNORM ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, color ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[4].setName( "TEXCOORD3" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 1 )
		.setOffset( 0 ).setElementStride( sizeof( idVec3 ) );
	attribs[5].setName( "TANGENT" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, tangents ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[6].setName( "BINORMAL" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, tangents ) + sizeof( idVec3 ) ).setElementStride( sizeof( idDrawVert ) );
	vkb.stageInput = device->createInputLayout( attribs, 7 );
	if ( VK_SceneVertexBytes() != sizeof( idDrawVert ) ) {
		const uint32_t stride = VK_SceneVertexBytes();
		attribs[0].setElementStride( stride );
		attribs[1].setElementStride( stride );
		attribs[2].setFormat( nvrhi::Format::RG16_SNORM ).setOffset( 20 ).setElementStride( stride );
		attribs[5].setFormat( nvrhi::Format::RG16_SNORM ).setOffset( 24 ).setElementStride( stride );
		attribs[6].setFormat( nvrhi::Format::RG16_SNORM ).setOffset( 28 ).setElementStride( stride );
		attribs[3].setOffset( 32 ).setElementStride( stride );
		vkb.packedInput = device->createInputLayout( attribs, 7 );
		vkb.packedVS = VK_CreateShader( "stage.vert", nvrhi::ShaderType::Vertex, true );
	}
	vkb.foundSurf = NULL;

	nvrhi::BindingLayoutDesc stageLayout;
	stageLayout.setVisibility( nvrhi::ShaderType::All );
	stageLayout.addItem( nvrhi::BindingLayoutItem::VolatileConstantBuffer( 0 ) );
	stageLayout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	vkb.stageLayout = device->createBindingLayout( stageLayout );

	nvrhi::BufferDesc cbDesc;
	cbDesc.setByteSize( sizeof( vkStageUniforms_t ) ).setIsConstantBuffer( true ).setIsVolatile( true )
		.setMaxVersions( VK_MAX_STAGE_DRAWS * ( VK_MAX_FRAMES + 1 ) ).setDebugName( "stage uniforms" );
	vkb.stageCB = device->createBuffer( cbDesc );

	nvrhi::BindingSetDesc stageSet;
	stageSet.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkb.stageCB ) );
	VK_AddSamplers( stageSet );
	vkb.stageSet = device->createBindingSet( stageSet, vkb.stageLayout );

	nvrhi::BindingLayoutDesc blitLayout;
	blitLayout.setVisibility( nvrhi::ShaderType::All );
	blitLayout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	blitLayout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 32 ) );
	vkb.blitLayout = device->createBindingLayout( blitLayout );
	// _currentRender and the pictures of mirrors
	vkb.copyPipelines[(int)nvrhi::Format::RGBA8_UNORM] = VK_CreateGraphicsPipeline( VK_FullscreenDesc( vkb.fullscreenVS, vkb.copyFS, vkb.blitLayout ),
		nvrhi::FramebufferInfo().addColorFormat( nvrhi::Format::RGBA8_UNORM ) );
	VK_HalfRes_Init();

	vkb.depthBiases.Clear();
	vkb.depthBiases.Append( idVec2( 0.0f, 0.0f ) );
	vkb.geometrySerial = 0;
	vkb.initialized = true;
}

/*
====================
VK_Backend_Shutdown
====================
*/
void VK_Backend_Shutdown( void ) {
	if ( !vkb.initialized ) {
		return;
	}
	vkb.geometry.clear();
	vkb.sceneDepthCopy = nullptr;
	vkb.copyTargets.clear();
	vkb.copyPipelines.clear();
	vkb.presentPipeline = nullptr;
	vkb.blitSets.clear();
	vkb.blitSetsFor = NULL;
	vkb.blitLayout = nullptr;
	vkb.stagePipelines.clear();
	VK_HalfRes_Shutdown();
	vkb.stageSet = nullptr;
	vkb.stageCB = nullptr;
	vkb.stageLayout = nullptr;
	vkb.stageInput = nullptr;
	vkb.copyFS = nullptr;
	vkb.presentFS = nullptr;
	vkb.hdrFS = nullptr;
	vkb.hdrLayout = nullptr;
	vkb.hdrPipeline = nullptr;
	vkb.hdrSet = nullptr;
	vkb.hdrSetFor[0] = vkb.hdrSetFor[1] = NULL;
	vkb.fullscreenVS = nullptr;
	vkb.stageFS = nullptr;
	vkb.stageVS = nullptr;
	vkb.packedVS = nullptr;
	vkb.packedInput = nullptr;
	for ( int i = 0; i < VK_NUM_PROGRAMS; i++ ) {
		vkb.programFS[i] = nullptr;
	}
	vkb.initialized = false;
}

/*
================================================================================================

	Pipelines

================================================================================================
*/

/*
====================
VK_SrcBlend
====================
*/
static nvrhi::BlendFactor VK_SrcBlend( int bits ) {
	switch ( bits & GLS_SRCBLEND_BITS ) {
		case GLS_SRCBLEND_ZERO:					return nvrhi::BlendFactor::Zero;
		case GLS_SRCBLEND_DST_COLOR:			return nvrhi::BlendFactor::DstColor;
		case GLS_SRCBLEND_ONE_MINUS_DST_COLOR:	return nvrhi::BlendFactor::InvDstColor;
		case GLS_SRCBLEND_SRC_ALPHA:			return nvrhi::BlendFactor::SrcAlpha;
		case GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA:	return nvrhi::BlendFactor::InvSrcAlpha;
		case GLS_SRCBLEND_DST_ALPHA:			return nvrhi::BlendFactor::DstAlpha;
		case GLS_SRCBLEND_ONE_MINUS_DST_ALPHA:	return nvrhi::BlendFactor::InvDstAlpha;
		case GLS_SRCBLEND_ALPHA_SATURATE:		return nvrhi::BlendFactor::SrcAlphaSaturate;
		default:								return nvrhi::BlendFactor::One;
	}
}

/*
====================
VK_DstBlend
====================
*/
static nvrhi::BlendFactor VK_DstBlend( int bits ) {
	switch ( bits & GLS_DSTBLEND_BITS ) {
		case GLS_DSTBLEND_ONE:					return nvrhi::BlendFactor::One;
		case GLS_DSTBLEND_SRC_COLOR:			return nvrhi::BlendFactor::SrcColor;
		case GLS_DSTBLEND_ONE_MINUS_SRC_COLOR:	return nvrhi::BlendFactor::InvSrcColor;
		case GLS_DSTBLEND_SRC_ALPHA:			return nvrhi::BlendFactor::SrcAlpha;
		case GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA:	return nvrhi::BlendFactor::InvSrcAlpha;
		case GLS_DSTBLEND_DST_ALPHA:			return nvrhi::BlendFactor::DstAlpha;
		case GLS_DSTBLEND_ONE_MINUS_DST_ALPHA:	return nvrhi::BlendFactor::InvDstAlpha;
		default:								return nvrhi::BlendFactor::Zero;
	}
}

// the state bits that are pipeline state (the alpha test bits are handled in the shader)
static const int VK_PIPELINE_STATE_BITS = GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS | GLS_DEPTHMASK | GLS_REDMASK | GLS_GREENMASK
										| GLS_BLUEMASK | GLS_ALPHAMASK | GLS_POLYMODE_LINE | GLS_DEPTHFUNC_ALWAYS | GLS_DEPTHFUNC_EQUAL;

/*
====================
VK_DepthBiasIndex
====================
*/
static int VK_DepthBiasIndex( float factor, float units ) {
	if ( factor == 0.0f && units == 0.0f ) {
		return 0;
	}
	for ( int i = 1; i < vkb.depthBiases.Num(); i++ ) {
		if ( vkb.depthBiases[i].x == factor && vkb.depthBiases[i].y == units ) {
			return i;
		}
	}
	if ( vkb.depthBiases.Num() >= 255 ) {
		return 0;	// r_offsetFactor / r_offsetUnits changed a lot at runtime, give up on the bias
	}
	return vkb.depthBiases.Append( idVec2( factor, units ) );
}

/*
====================
VK_CullMode

	GL_Cull() as a Vulkan cull mode: Doom 3's triangles are clockwise, so "front sided" materials cull the
	front faces of OpenGL's default (counter clockwise) winding, and mirrors swap the culled side
====================
*/
static nvrhi::RasterCullMode VK_CullMode( int cullType, bool mirror ) {
	if ( cullType == CT_TWO_SIDED ) {
		return nvrhi::RasterCullMode::None;
	}
	bool cullFront = ( cullType != CT_BACK_SIDED );
	if ( mirror ) {
		cullFront = !cullFront;
	}
	return cullFront ? nvrhi::RasterCullMode::Front : nvrhi::RasterCullMode::Back;
}

/*
====================
VK_StagePipeline

	Program selects the fragment shader (VK_PROGRAM_*), halfRes the layer of vk_halfres.cpp. A new use of a program or of
	state bits belongs into VK_PrepareMaterial, too
====================
*/
static nvrhi::IGraphicsPipeline *VK_StagePipeline( int stateBits, nvrhi::RasterCullMode cull, bool depthTest, int biasIndex,
		int program = VK_PROGRAM_STAGE, bool packed = false, bool halfRes = false ) {
	stateBits &= VK_PIPELINE_STATE_BITS;
	uint64_t key = (uint64_t)(uint32_t)stateBits | ( (uint64_t)cull << 32 ) | ( (uint64_t)depthTest << 34 ) | ( (uint64_t)biasIndex << 35 )
		| ( (uint64_t)program << 43 ) | ( (uint64_t)halfRes << 60 ) | ( (uint64_t)packed << 61 );
	if ( program < 0 || program >= VK_NUM_PROGRAMS || !vkb.programFS[program] ) {
		return NULL;
	}
	auto it = vkb.stagePipelines.find( key );
	if ( it != vkb.stagePipelines.end() ) {
		return it->second;
	}
	nvrhi::GraphicsPipelineHandle &pipeline = vkb.stagePipelines[key];

	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setInputLayout( packed ? vkb.packedInput : vkb.stageInput );
	desc.setVertexShader( packed ? vkb.packedVS : vkb.stageVS );
	desc.setPixelShader( vkb.programFS[program] );
	desc.addBindingLayout( vkb.stageLayout );
	desc.addBindingLayout( VK_BindlessLayout() );

	nvrhi::RenderState &rs = desc.renderState;

	// GL_State(): blending is off for ( ONE, ZERO )
	nvrhi::BlendState::RenderTarget &rt = rs.blendState.targets[0];
	const nvrhi::BlendFactor src = VK_SrcBlend( stateBits );
	const nvrhi::BlendFactor dst = VK_DstBlend( stateBits );
	if ( src != nvrhi::BlendFactor::One || dst != nvrhi::BlendFactor::Zero ) {
		rt.enableBlend().setSrcBlend( src ).setDestBlend( dst ).setSrcBlendAlpha( src ).setDestBlendAlpha( dst );
	}
	// the layer's alpha is the share of the picture that shows through,
	// so covering stages (1 - source alpha) scale it and adding stages leave it alone
	if ( halfRes ) {
		rt.enableBlend().setSrcBlend( src ).setDestBlend( dst ).setSrcBlendAlpha( nvrhi::BlendFactor::Zero )
			.setDestBlendAlpha( dst == nvrhi::BlendFactor::One ? nvrhi::BlendFactor::One : nvrhi::BlendFactor::InvSrcAlpha );
	}
	int mask = 0;
	if ( !( stateBits & GLS_REDMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Red;
	}
	if ( !( stateBits & GLS_GREENMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Green;
	}
	if ( !( stateBits & GLS_BLUEMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Blue;
	}
	if ( !( stateBits & GLS_ALPHAMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Alpha;
	}
	rt.setColorWriteMask( (nvrhi::ColorMask)mask );

	nvrhi::DepthStencilState &ds = rs.depthStencilState;
	ds.setDepthTestEnable( depthTest );
	ds.setDepthWriteEnable( depthTest && !( stateBits & GLS_DEPTHMASK ) );
	if ( stateBits & GLS_DEPTHFUNC_EQUAL ) {
		ds.setDepthFunc( nvrhi::ComparisonFunc::Equal );
	} else if ( stateBits & GLS_DEPTHFUNC_ALWAYS ) {
		ds.setDepthFunc( nvrhi::ComparisonFunc::Always );
	} else {
		ds.setDepthFunc( nvrhi::ComparisonFunc::LessOrEqual );
	}
	ds.setStencilEnable( false );

	nvrhi::RasterState &raster = rs.rasterState;
	raster.setCullMode( cull );
	raster.setFrontCounterClockwise( true );
	raster.setDepthClipEnable( true );
	raster.setScissorEnable( true );
	if ( stateBits & GLS_POLYMODE_LINE ) {
		raster.setFillWireframe();
	}
	if ( biasIndex > 0 ) {
		raster.setSlopeScaleDepthBias( vkb.depthBiases[biasIndex].x );
		raster.setDepthBias( (int)vkb.depthBiases[biasIndex].y );
	}

	// the layer has no depth buffer
	if ( halfRes ) {
		ds.setDepthTestEnable( false ).setDepthWriteEnable( false );
	}
	VK_OrderPipeline( pipeline, desc, halfRes ? VK_HalfRes_Target() : VK_BackTarget() );
	return pipeline;
}

/*
================================================================================================

	Geometry

================================================================================================
*/

idCVar r_vkReuseStatic( "r_vkReuseStatic", "1", CVAR_RENDERER | CVAR_BOOL,
	"draw walls and props from the copy in video memory; 0 = copy their vertexes to the graphics card again in every frame" );

idCVar r_vkDepthReuse( "r_vkDepthReuse", "1", CVAR_RENDERER | CVAR_BOOL,
	"take the depth of walls, props and monsters from the visibility buffer; 0 = draw them a second time for it" );

/*
====================
VK_StreamIndexes

	The index list of a surface whose vertexes are in video memory already, copied once per frame
====================
*/
static bool VK_StreamIndexes( const srfTriangles_t *tri, vkGeometry_t &out ) {
	vkGeometryKey_t key;
	key.vertexes = NULL;
	key.indexes = tri->indexes;
	auto it = vkb.geometry.find( key );
	if ( it == vkb.geometry.end() ) {
		vkGeometry_t geo = {};
		geo.indexBuffer = VK_CurrentFrame().stream.Alloc( tri->indexes, (uint64_t)tri->numIndexes * sizeof( glIndex_t ), 16, &geo.indexOffset );
		if ( !geo.indexBuffer ) {
			return false;
		}
		it = vkb.geometry.insert( std::make_pair( key, geo ) ).first;
	}
	out.indexBuffer = it->second.indexBuffer;
	out.indexOffset = it->second.indexOffset;
	return true;
}

/*
====================
VK_GetGeometry
====================
*/
static bool VK_GetGeometry( const drawSurf_t *surf, bool needSkyCoords, vkGeometry_t &out ) {
	const srfTriangles_t *tri = surf->geo;
	if ( !tri || !tri->ambientCache || tri->numIndexes <= 0 || tri->numVerts <= 0 ) {
		return false;
	}
	if ( vkb.geometrySerial != vkr.frameSerial ) {
		vkb.geometry.clear();
		vkb.geometrySerial = vkr.frameSerial;
	}

	// passes that draw over the visibility buffer's depth (glow stages, fog, blend
	// lights: GLS_DEPTHFUNC_EQUAL) must rasterize the mesh that it drew, or nothing passes the depth test. A light's
	// index list is a part of the original triangles; the whole relief mesh covers it, and what lies outside
	// the light gets nothing from its textures.
	const int relief = needSkyCoords ? -1 : VK_Relief_DrawnSlot( surf );
	vkRange_t reliefVerts, reliefIndexes;
	if ( relief >= 0 && VK_Scene_StaticMeshRanges( relief, reliefVerts, reliefIndexes ) ) {
		out.vertexBuffer = VK_Scene_StaticVertices();
		out.vertexOffset = (uint64_t)reliefVerts.first * VK_SceneVertexBytes();
		out.indexBuffer = VK_Scene_StaticIndexes();
		out.indexOffset = (uint64_t)reliefIndexes.first * sizeof( uint32_t );
		out.texCoordBuffer = out.vertexBuffer;
		out.texCoordOffset = out.vertexOffset;
		out.numIndexes = reliefIndexes.count;
		out.packed = VK_SceneVertexBytes() != sizeof( idDrawVert );
		return true;
	}

	// the vertexes and indexes the visibility buffer drew, for the same depths
	uint32_t posedVertex, posedIndex, posedCount;
	if ( !needSkyCoords && VK_Scene_PosedMesh( surf, posedVertex, posedIndex, posedCount ) ) {
		out.vertexBuffer = VK_Scene_DynamicVertices();
		out.vertexOffset = (uint64_t)posedVertex * VK_SceneVertexBytes();
		out.indexBuffer = VK_Scene_DynamicIndexes();
		out.indexOffset = (uint64_t)posedIndex * sizeof( uint32_t );
		out.texCoordBuffer = out.vertexBuffer;
		out.texCoordOffset = out.vertexOffset;
		out.numIndexes = posedCount;
		out.packed = VK_SceneVertexBytes() != sizeof( idDrawVert );
		return true;
	}

	if ( !needSkyCoords && r_vkReuseStatic.GetBool() ) {
		vkRange_t vertexRange, indexRange;
		if ( VK_Scene_StaticSurface( surf, tri->indexes, vertexRange, indexRange ) ) {
			out.indexBuffer = VK_Scene_StaticIndexes();
			out.indexOffset = (uint64_t)indexRange.first * sizeof( uint32_t );
			// fog copied the vertexes of every wall it touches in every frame, half of the render thread's time in a large hall
			if ( indexRange.count == 0 && !VK_StreamIndexes( tri, out ) ) {
				return false;
			}
			out.vertexBuffer = VK_Scene_StaticVertices();
			out.vertexOffset = (uint64_t)vertexRange.first * VK_SceneVertexBytes();
			out.texCoordBuffer = out.vertexBuffer;
			out.texCoordOffset = out.vertexOffset;
			out.numIndexes = (uint32_t)tri->numIndexes;
			out.packed = VK_SceneVertexBytes() != sizeof( idDrawVert );
			return true;
		}
	}

	idVkStreamBuffer &stream = VK_CurrentFrame().stream;
	// vertexes and indexes together (interaction surfaces)
	vkGeometryKey_t key;
	key.vertexes = tri->ambientCache;
	key.indexes = tri->indexes;
	auto it = vkb.geometry.find( key );
	if ( it == vkb.geometry.end() ) {
		vkGeometry_t geo = {};
		const void *verts = VK_SurfaceVertexes( tri );
		if ( !verts || !tri->indexes ) {
			return false;
		}
		// colliding particles draw the collision pass's vertexes
		if ( !VK_Particles_Geometry( tri, &geo.vertexBuffer, &geo.vertexOffset ) ) {
			geo.vertexBuffer = stream.Alloc( verts, (uint64_t)tri->numVerts * sizeof( idDrawVert ), 16, &geo.vertexOffset );
		}
		geo.indexBuffer = stream.Alloc( tri->indexes, (uint64_t)tri->numIndexes * sizeof( glIndex_t ), 16, &geo.indexOffset );
		if ( !geo.vertexBuffer || !geo.indexBuffer ) {
			return false;
		}
		it = vkb.geometry.insert( std::make_pair( key, geo ) ).first;
	}
	out = it->second;
	out.packed = false;
	out.numIndexes = (uint32_t)tri->numIndexes;
	out.texCoordBuffer = NULL;
	out.texCoordOffset = 0;

	if ( needSkyCoords ) {
		// sky box coordinates are per view and per surface, never shared
		const void *tc = surf->dynamicTexCoords ? vertexCache.Position( surf->dynamicTexCoords ) : NULL;
		if ( !tc ) {
			return false;
		}
		out.texCoordBuffer = stream.Alloc( tc, (uint64_t)tri->numVerts * sizeof( idVec3 ), 16, &out.texCoordOffset );
		if ( !out.texCoordBuffer ) {
			return false;
		}
	} else {
		// the shader reads the second stream anyway; any buffer with enough data will do
		out.texCoordBuffer = out.vertexBuffer;
		out.texCoordOffset = out.vertexOffset;
	}
	return true;
}

/*
================================================================================================

	Stage drawing

================================================================================================
*/

/*
====================
VK_SetVec4
====================
*/
static void VK_SetVec4( float *dst, float x, float y, float z, float w ) {
	dst[0] = x;
	dst[1] = y;
	dst[2] = z;
	dst[3] = w;
}

// the view weapon is drawn with its own field of view, so a wide world
// FOV doesn't push the gun into the corner of the screen. Narrowing or widening the projection is a
// scale of clip space x and y around the view centre by tan(world fov / 2) / tan(weapon fov / 2).
// r_weaponFov uses g_fov's convention (horizontal degrees of a 4:3 screen); 0 keeps the world FOV.
idCVar r_weaponFov( "r_weaponFov", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"field of view of the view weapon in g_fov's degrees (0 = same as the world)", 0.0f, 150.0f );

/*
====================
VK_WeaponFovScale
====================
*/
float VK_WeaponFovScale( const viewDef_t *view ) {
	const float weaponFov = r_weaponFov.GetFloat();
	if ( weaponFov <= 0.0f || view == NULL || view->renderView.fov_y <= 0.0f || view->isSubview ) {
		return 1.0f;
	}
	// vertical half angle tangent of the weapon FOV: a 4:3 screen's height is 3/4 of its width
	const float weaponTan = idMath::Tan( DEG2RAD( idMath::ClampFloat( 10.0f, 150.0f, weaponFov ) ) * 0.5f ) * 0.75f;
	const float worldTan = idMath::Tan( DEG2RAD( view->renderView.fov_y ) * 0.5f );
	return worldTan / weaponTan;
}

/*
====================
VK_Backend_SurfaceMVP

	The OpenGL clip space transform of a surface with the depth
	hacks applied, shared with the forward interaction pass so both rasterize the same depths
====================
*/
void VK_Backend_SurfaceMVP( const drawSurf_t *surf, float mvp[16] ) {
	const viewEntity_t *space = surf->space;
	float projection[16];
	memcpy( projection, vkb.view->projectionMatrix, sizeof( projection ) );
	// RB_EnterModelDepthHack(), soft particles don't want it (#3878)
	if ( space->modelDepthHack != 0.0f && !( surf->dsFlags & DSF_SOFT_PARTICLE ) ) {
		projection[14] -= space->modelDepthHack;
	}
	// RB_EnterWeaponDepthHack(): the depth range is set in the viewport, the projection is changed here
	if ( space->weaponDepthHack ) {
		projection[14] *= 0.25f;
		// rows of clip x and y (column major)
		const float k = VK_WeaponFovScale( vkb.view );
		for ( int c = 0; c < 4; c++ ) {
			projection[c * 4 + 0] *= k;
			projection[c * 4 + 1] *= k;
		}
	}
	myGlMultMatrix( space->modelViewMatrix, projection, mvp );
}

/*
====================
VK_SetupSurfaceUniforms

	The uniforms every draw of a surface shares (matrices, clip plane, view origin)
====================
*/
static void VK_SetupSurfaceUniforms( const drawSurf_t *surf, vkStageUniforms_t &u ) {
	memset( &u, 0, sizeof( u ) );

	const viewEntity_t *space = surf->space;
	VK_Backend_SurfaceMVP( surf, u.mvp );

	VK_SetVec4( u.texMatrixS, 1, 0, 0, 0 );
	VK_SetVec4( u.texMatrixT, 0, 1, 0, 0 );

	// screen texgen planes (RB_PrepareStageTexturing)
	float mat[16];
	myGlMultMatrix( space->modelViewMatrix, vkb.view->projectionMatrix, mat );
	VK_SetVec4( u.texGenS, mat[0], mat[4], mat[8], mat[12] );
	VK_SetVec4( u.texGenT, mat[1], mat[5], mat[9], mat[13] );
	VK_SetVec4( u.texGenQ, mat[3], mat[7], mat[11], mat[15] );

	const float *m = space->modelMatrix;
	VK_SetVec4( u.modelMatrixX, m[0], m[4], m[8], 0 );
	VK_SetVec4( u.modelMatrixY, m[1], m[5], m[9], 0 );
	VK_SetVec4( u.modelMatrixZ, m[2], m[6], m[10], 0 );

	idVec3 localViewOrigin;
	R_GlobalPointToLocal( m, vkb.view->renderView.vieworg, localViewOrigin );
	VK_SetVec4( u.localViewOrigin, localViewOrigin.x, localViewOrigin.y, localViewOrigin.z, 1 );

	// mirrors and portals keep the positive side of their clip plane
	if ( vkb.is3D && vkb.view->numClipPlanes ) {
		idPlane plane;
		R_GlobalPlaneToLocal( m, vkb.view->clipPlanes[0], plane );
		VK_SetVec4( u.clipPlane, plane[0], plane[1], plane[2], plane[3] );
	} else {
		VK_SetVec4( u.clipPlane, 0, 0, 0, 1 );
	}

	VK_SetVec4( u.color, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorScale, 0, 0, 0, 0 );
	VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 1 );
	u.bumpInfo[0] = -1;
	// no second / third texture
	u.tex1Info[0] = -1;
	u.tex2Info[0] = -1;
	// no fourth / fifth texture
	u.tex3Info[0] = -1;
	u.tex4Info[0] = -1;
}

/*
====================
VK_StageTexture

	RB_BindVariableStageImage() for the new renderer: the texture of a stage, cinematics are uploaded first
====================
*/
static vkTextureRef_t VK_StageTexture( const textureStage_t *texture, const float *regs ) {
	idImage *image = texture->image;
	if ( texture->cinematic ) {
		if ( r_skipDynamicTextures.GetBool() ) {
			image = globalImages->defaultImage;
		} else {
			const int cinTime = (int)( 1000 * ( vkb.view->floatTime + vkb.view->renderView.shaderParms[11] ) );
			// a pipelined back end never decodes, the main thread did it
			// in R_RenderThread_Prepass() (the decoder and the file system have no lock)
			const cinData_t cin = R_RenderThread_Pipelined() ? texture->cinematic->LatestImage( cinTime ) : texture->cinematic->ImageForTime( cinTime );
			// remastered videos keep a texture of their own
			idImage *own = cin.image ? texture->cinematic->LatestTexture() : NULL;
			if ( own ) {
				image = own;
			} else if ( cin.image ) {
				globalImages->cinematicImage->UploadScratch( cin.image, cin.imageWidth, cin.imageHeight );
				image = globalImages->cinematicImage;
			} else {
				image = globalImages->blackImage;
			}
		}
	}
	if ( !image ) {
		return VK_WhiteTexture( false );
	}
	// Bind() loads the image on demand and counts it as used, our glBindTexture keeps it
	image->Bind();
	return VK_GetTexture( image->texnum );
}

/*
====================
VK_SetStageTexture
====================
*/
static void VK_SetStageTexture( const shaderStage_t *pStage, const drawSurf_t *surf, vkStageUniforms_t &u, bool *needSkyCoords ) {
	const textureStage_t *texture = &pStage->texture;
	const vkTextureRef_t ref = VK_StageTexture( texture, surf->shaderRegisters );
	u.texInfo[0] = ref.slot;
	u.texInfo[1] = ref.sampler;
	u.texInfo[2] = ref.cube ? VK_TT_CUBE : ( ref.is3D ? VK_TT_3D : VK_TT_2D );

	*needSkyCoords = false;
	switch ( texture->texgen ) {
		case TG_DIFFUSE_CUBE:
			u.texInfo[3] = VK_TG_DIFFUSE_CUBE;
			break;
		case TG_SKYBOX_CUBE:
		case TG_WOBBLESKY_CUBE:
			u.texInfo[3] = VK_TG_SKYBOX_CUBE;
			*needSkyCoords = true;
			break;
		case TG_SCREEN:
		case TG_SCREEN2:
		case TG_GLASSWARP:	// the glass warp program is drawn by the new material passes
			u.texInfo[3] = VK_TG_SCREEN;
			break;
		case TG_REFLECT_CUBE:
			u.texInfo[3] = VK_TG_REFLECT_CUBE;
			break;
		default:
			u.texInfo[3] = VK_TG_EXPLICIT;
			break;
	}

	if ( texture->hasMatrix ) {
		float matrix[16];
		RB_GetShaderTextureMatrix( surf->shaderRegisters, texture, matrix );
		// rows of the column major matrix that transform ( s, t, r, q )
		VK_SetVec4( u.texMatrixS, matrix[0], matrix[4], matrix[8], matrix[12] );
		VK_SetVec4( u.texMatrixT, matrix[1], matrix[5], matrix[9], matrix[13] );
	}
}

/*
====================
VK_SetVertexColor
====================
*/
static void VK_SetVertexColor( stageVertexColor_t vertexColor, const float color[4], vkStageUniforms_t &u ) {
	VK_SetVec4( u.color, color[0], color[1], color[2], color[3] );
	switch ( vertexColor ) {
		case SVC_MODULATE:
			VK_SetVec4( u.vertexColorScale, 1, 1, 1, 1 );
			VK_SetVec4( u.vertexColorAdd, 0, 0, 0, 0 );
			break;
		case SVC_INVERSE_MODULATE:
			// the texture environment combines with ( 1 - vertex rgb ), the alpha stays modulated
			VK_SetVec4( u.vertexColorScale, -1, -1, -1, 1 );
			VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 0 );
			break;
		default:
			VK_SetVec4( u.vertexColorScale, 0, 0, 0, 0 );
			VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 1 );
			break;
	}
}

/*
====================
VK_SetAlphaTest
====================
*/
static void VK_SetAlphaTest( int stateBits, vkStageUniforms_t &u ) {
	switch ( stateBits & GLS_ATEST_BITS ) {
		case GLS_ATEST_EQ_255:	u.alphaTest[0] = VK_ATEST_EQ_255; break;
		case GLS_ATEST_LT_128:	u.alphaTest[0] = VK_ATEST_LT_128; break;
		case GLS_ATEST_GE_128:	u.alphaTest[0] = VK_ATEST_GE_128; break;
		default:				break;	// keeps a GREATER test that was set by the caller
	}
}

/*
====================
VK_ScissorRect

	The draw of a surface with any pipeline whose set 0 has one
	volatile constant buffer (the stage programs and the forward interaction pass): geometry, viewport with
	the weapon depth range, the surface's scissor, uniforms and the indexed draw. False when nothing drew.
	the scissor of VK_Backend_DrawSurfaceWith, shared with the
	ember draw; false when it is empty
====================
*/
static bool VK_ScissorRect( const idScreenRect &sc, nvrhi::Rect &scissor ) {
	// scissor: the surface's scissor rectangle is local inside the view's viewport
	const idScreenRect &vp = vkb.view->viewport;
	if ( r_useScissor.GetBool() ) {
		scissor = VK_GLRectToTopDown( vp.x1 + sc.x1, vp.y1 + sc.y1, sc.x2 + 1 - sc.x1, sc.y2 + 1 - sc.y1, vkr.height );
	} else {
		scissor = VK_GLRectToTopDown( vp.x1, vp.y1, vp.x2 + 1 - vp.x1, vp.y2 + 1 - vp.y1, vkr.height );
	}
	// with the post chain the view is drawn at render resolution
	// into the bottom left corner of its area: the scissor shrinks with it (rounded outwards)
	if ( VK_Post_Active() ) {
		int scene[4];
		VK_Post_SceneRect( scene );
		const nvrhi::Rect view = VK_GLRectToTopDown( vp.x1, vp.y1, vp.x2 + 1 - vp.x1, vp.y2 + 1 - vp.y1, vkr.height );
		const float sx = (float)scene[2] / Max( view.maxX - view.minX, 1 );
		const float sy = (float)scene[3] / Max( view.maxY - view.minY, 1 );
		// distances from the view's bottom left corner, which the scene rect shares
		const float x0 = ( scissor.minX - view.minX ) * sx, x1 = ( scissor.maxX - view.minX ) * sx;
		const float y0 = ( view.maxY - scissor.maxY ) * sy, y1 = ( view.maxY - scissor.minY ) * sy;
		const int sceneBottom = scene[1] + scene[3];
		scissor.minX = scene[0] + (int)floorf( x0 );
		scissor.maxX = scene[0] + (int)ceilf( x1 );
		scissor.minY = sceneBottom - (int)ceilf( y1 );
		scissor.maxY = sceneBottom - (int)floorf( y0 );
	}
	scissor.minX = Max( scissor.minX, 0 );
	scissor.minY = Max( scissor.minY, 0 );
	scissor.maxX = Min( scissor.maxX, vkr.width );
	scissor.maxY = Min( scissor.maxY, vkr.height );
	if ( scissor.maxX <= scissor.minX || scissor.maxY <= scissor.minY ) {
		return false;
	}
	return true;
}

/*
====================
VK_Backend_DrawSurfaceWith
====================
*/
bool VK_Backend_DrawSurfaceWith( const drawSurf_t *surf, nvrhi::IGraphicsPipeline *pipeline, nvrhi::IBindingSet *set0,
								 nvrhi::IBuffer *volatileCB, const void *uniforms, size_t uniformBytes, bool needSkyCoords ) {
	if ( !pipeline || !set0 ) {
		vkb.lastDrawResult = VK_DRAW_NO_PIPELINE;
		return false;
	}
	vkGeometry_t geo;
	const bool found = vkb.foundSurf == surf && vkb.foundSky == needSkyCoords && vkb.foundSerial == vkr.frameSerial;
	vkb.foundSurf = NULL;
	if ( found ) {
		geo = vkb.foundGeometry;
	} else
	if ( !VK_GetGeometry( surf, needSkyCoords, geo ) ) {
		vkb.lastDrawResult = VK_DRAW_NO_GEOMETRY;
		return false;
	}

	nvrhi::ICommandList *cmd = VK_FrameList();

	// viewport, with the weapon depth hack's depth range
	nvrhi::Viewport viewport = vkb.viewport;
	if ( surf->space->weaponDepthHack ) {
		viewport.minZ = 0.0f;
		viewport.maxZ = 0.5f;
	}
	// the scissor is worked out by VK_ScissorRect
	nvrhi::Rect scissor;
	if ( !VK_ScissorRect( surf->scissorRect, scissor ) ) {
		vkb.lastDrawResult = VK_DRAW_EMPTY_SCISSOR;
		return false;
	}
	vkb.lastDrawResult = VK_DRAW_OK;

	nvrhi::GraphicsState state;
	state.setPipeline( pipeline );
	state.setFramebuffer( vkr.backFramebuffer );
	if ( vkb.halfDrawing ) {
		state.setFramebuffer( VK_HalfRes_Framebuffer() );
		viewport.minX *= 0.5f;
		viewport.maxX *= 0.5f;
		viewport.minY *= 0.5f;
		viewport.maxY *= 0.5f;
		scissor = nvrhi::Rect( scissor.minX / 2, ( scissor.maxX + 1 ) / 2, scissor.minY / 2, ( scissor.maxY + 1 ) / 2 );
	}
	state.viewport.addViewport( viewport );
	state.viewport.addScissorRect( scissor );
	state.bindings.push_back( set0 );
	state.bindings.push_back( VK_BindlessTable() );

	nvrhi::VertexBufferBinding vb0;
	vb0.buffer = geo.vertexBuffer;
	vb0.slot = 0;
	vb0.offset = geo.vertexOffset;
	nvrhi::VertexBufferBinding vb1;
	vb1.buffer = geo.texCoordBuffer;
	vb1.slot = 1;
	vb1.offset = geo.texCoordOffset;
	state.vertexBuffers.push_back( vb0 );
	state.vertexBuffers.push_back( vb1 );

	nvrhi::IndexBufferBinding ib;
	ib.buffer = geo.indexBuffer;
	ib.format = ( sizeof( glIndex_t ) == 4 ) ? nvrhi::Format::R32_UINT : nvrhi::Format::R16_UINT;
	ib.offset = (uint32_t)geo.indexOffset;
	state.setIndexBuffer( ib );

	cmd->writeBuffer( volatileCB, uniforms, uniformBytes );
	cmd->setGraphicsState( state );

	nvrhi::DrawArguments args;
	args.setVertexCount( geo.numIndexes );
	cmd->drawIndexed( args );

	backEnd.pc.c_drawElements++;
	backEnd.pc.c_drawIndexes += geo.numIndexes;
	backEnd.pc.c_drawVertexes += surf->geo->numVerts;
	return true;
}

static const int VK_GLOW_STATE = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_LESS;

/*
====================
VK_Backend_DrawGlowQuads

	The GPU embers and sparks (vk_embers.cpp, vk_sparks.cpp): world space quads that their compute passes wrote,
	drawn additively with depth test and no depth write, through the plain stage program
====================
*/
void VK_Backend_DrawGlowQuads( nvrhi::IBuffer *vertexes, nvrhi::IBuffer *indexes, uint32_t numIndexes, idImage *image, float brightness ) {
	if ( !vkb.is3D || !vertexes || !indexes || numIndexes == 0 || !image || vkb.draws >= (int)VK_MAX_STAGE_DRAWS ) {
		return;
	}
	const viewDef_t *view = vkb.view;
	drawSurf_t surf;
	memset( &surf, 0, sizeof( surf ) );
	surf.space = &view->worldSpace;
	surf.scissorRect.x1 = 0;
	surf.scissorRect.y1 = 0;
	surf.scissorRect.x2 = view->viewport.x2 - view->viewport.x1;
	surf.scissorRect.y2 = view->viewport.y2 - view->viewport.y1;

	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( &surf, u );
	image->Bind();
	const vkTextureRef_t ref = VK_GetTexture( image->texnum );
	u.texInfo[0] = ref.slot;
	u.texInfo[1] = ref.sampler;
	u.texInfo[2] = VK_TT_2D;
	u.texInfo[3] = VK_TG_EXPLICIT;
	// the quads carry their color (vertex color modulate), the stage color takes it above 1 for the bloom
	const float color[4] = { brightness, brightness, brightness, 1.0f };
	VK_SetVertexColor( SVC_MODULATE, color, u );

	nvrhi::IGraphicsPipeline *pipeline = VK_StagePipeline( VK_GLOW_STATE, nvrhi::RasterCullMode::None, true, 0 );
	nvrhi::Rect scissor;
	if ( !pipeline || !VK_ScissorRect( surf.scissorRect, scissor ) ) {
		return;
	}

	nvrhi::ICommandList *cmd = VK_FrameList();
	nvrhi::GraphicsState state;
	state.setPipeline( pipeline );
	state.setFramebuffer( vkr.backFramebuffer );
	state.viewport.addViewport( vkb.viewport );
	state.viewport.addScissorRect( scissor );
	state.bindings.push_back( vkb.stageSet );
	state.bindings.push_back( VK_BindlessTable() );
	nvrhi::VertexBufferBinding vb0;
	vb0.buffer = vertexes;
	vb0.slot = 0;
	vb0.offset = 0;
	// the skybox coordinate stream isn't read with explicit texture coordinates: any buffer that is long enough
	nvrhi::VertexBufferBinding vb1;
	vb1.buffer = vertexes;
	vb1.slot = 1;
	vb1.offset = 0;
	state.vertexBuffers.push_back( vb0 );
	state.vertexBuffers.push_back( vb1 );
	nvrhi::IndexBufferBinding ib;
	ib.buffer = indexes;
	ib.format = nvrhi::Format::R32_UINT;
	ib.offset = 0;
	state.setIndexBuffer( ib );

	cmd->writeBuffer( vkb.stageCB, &u, sizeof( u ) );
	cmd->setGraphicsState( state );
	nvrhi::DrawArguments args;
	args.setVertexCount( numIndexes );
	cmd->drawIndexed( args );
	vkb.draws++;
	backEnd.pc.c_drawElements++;
	backEnd.pc.c_drawIndexes += numIndexes;
}

/*
====================
VK_Backend_DepthBiasIndex
====================
*/
int VK_Backend_DepthBiasIndex( float polygonOffset ) {
	if ( polygonOffset == 0.0f ) {
		return 0;
	}
	return VK_DepthBiasIndex( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * polygonOffset );
}

/*
====================
VK_Backend_CullMode
====================
*/
nvrhi::RasterCullMode VK_Backend_CullMode( int cullType ) {
	return VK_CullMode( cullType, vkb.view && vkb.view->isMirror );
}

/*
====================
VK_Backend_StageInput
====================
*/
nvrhi::IInputLayout *VK_Backend_StageInput( bool packed ) {
	return packed ? vkb.packedInput : vkb.stageInput;
}

/*
====================
VK_Backend_OrderSurfacePipeline

	For surfaces that are added to the picture: tested against the depth buffer but not written to it, the alpha stays
====================
*/
void VK_Backend_OrderSurfacePipeline( nvrhi::GraphicsPipelineHandle &pipeline, nvrhi::IShader *vs, nvrhi::IShader *ps, nvrhi::IBindingLayout *layout, bool packed,
		nvrhi::RasterCullMode cull, int biasIndex, nvrhi::ComparisonFunc depthFunc, nvrhi::BlendFactor src, nvrhi::BlendFactor dst ) {
	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setInputLayout( VK_Backend_StageInput( packed ) );
	desc.setVertexShader( vs );
	desc.setPixelShader( ps );
	desc.addBindingLayout( layout );
	desc.addBindingLayout( VK_BindlessLayout() );

	nvrhi::RenderState &rs = desc.renderState;
	rs.blendState.targets[0].enableBlend().setSrcBlend( src ).setDestBlend( dst )
		.setSrcBlendAlpha( nvrhi::BlendFactor::Zero ).setDestBlendAlpha( nvrhi::BlendFactor::One );
	rs.depthStencilState.setDepthTestEnable( true ).setDepthWriteEnable( false ).setDepthFunc( depthFunc )
		.setStencilEnable( false );
	rs.rasterState.setCullMode( cull ).setFrontCounterClockwise( true ).setDepthClipEnable( true ).setScissorEnable( true );
	if ( biasIndex > 0 ) {
		rs.rasterState.setSlopeScaleDepthBias( vkb.depthBiases[biasIndex].x );
		rs.rasterState.setDepthBias( (int)vkb.depthBiases[biasIndex].y );
	}
	VK_OrderPipeline( pipeline, desc, VK_BackTarget() );
}

/*
====================
VK_Backend_PackedSurface
====================
*/
bool VK_Backend_PackedSurface( const drawSurf_t *surf, bool needSkyCoords ) {
	vkb.foundSurf = NULL;
	if ( !vkb.packedInput || !VK_GetGeometry( surf, needSkyCoords, vkb.foundGeometry ) ) {
		return false;
	}
	vkb.foundSky = needSkyCoords;
	vkb.foundSerial = vkr.frameSerial;
	vkb.foundSurf = surf;	// VK_Backend_DrawSurfaceWith() need not look again
	return vkb.foundGeometry.packed;
}

/*
====================
VK_Backend_SceneViewport
====================
*/
void VK_Backend_SceneViewport( float *minX, float *minY ) {
	*minX = vkb.viewport.minX;
	*minY = vkb.viewport.minY;
}

/*
====================
VK_Backend_SurfaceRect
====================
*/
bool VK_Backend_SurfaceRect( const drawSurf_t *surf, nvrhi::Rect &rect ) {
	return VK_ScissorRect( surf->scissorRect, rect );
}

/*
====================
VK_Backend_View
====================
*/
const viewDef_t *VK_Backend_View( void ) {
	return vkb.view;
}

/*
====================
VK_Backend_IsHistoryView
====================
*/
bool VK_Backend_IsHistoryView( void ) {
	return vkb.historyView;
}

/*
====================
VK_Backend_IsSecondEye
====================
*/
bool VK_Backend_IsSecondEye( void ) {
	return vkb.view && vkb.view->isSecondEye;
}

/*
====================
VK_DrawSurface

	Records one draw of a surface with the given uniforms and GL state bits; program is a VK_PROGRAM_*,
	cullType overrides the material's cull type when >= 0 (the fog volume's back faces)
====================
*/
static void VK_DrawSurface( const drawSurf_t *surf, const vkStageUniforms_t &u, int stateBits, float polygonOffset, bool needSkyCoords,
							int program = VK_PROGRAM_STAGE, int cullType = -1 ) {
	if ( vkb.draws >= (int)VK_MAX_STAGE_DRAWS ) {
		vkb.lastDrawResult = VK_DRAW_RING_FULL;
		return;		// the constant buffer ring is exhausted, drop the rest of the frame
	}
	const int biasIndex = VK_Backend_DepthBiasIndex( polygonOffset );
	const idMaterial *material = surf->material;
	// the back faces that close a fog volume (VK_FogLight) have no material,
	// reading its name crashed as soon as a fog light was in view
	const idCrashNote crashNote( CRASH_NOTE_MATERIAL, material ? material->GetName() : "_fogVolume" );
	if ( cullType < 0 ) {
		cullType = material ? material->GetCullType() : CT_FRONT_SIDED;
	}
	const nvrhi::RasterCullMode cull = VK_CullMode( cullType, vkb.view->isMirror );
	if ( !vkb.is3D ) {
		stateBits |= GLS_DEPTHMASK;
	}
	nvrhi::IGraphicsPipeline *pipeline = VK_StagePipeline( stateBits, cull, vkb.is3D, biasIndex, program,
		VK_Backend_PackedSurface( surf, needSkyCoords ), vkb.halfDrawing );
	if ( VK_Backend_DrawSurfaceWith( surf, pipeline, vkb.stageSet, vkb.stageCB, &u, sizeof( u ), needSkyCoords ) ) {
		vkb.draws++;
	}
}

/*
================================================================================================

	Views

================================================================================================
*/

// Mirrors and other framebuffer subviews: the old renderer drew the subview into the framebuffer first and
// the main view kept those pixels (its depth fill multiplies the subview surface by 1). The new pipeline
// composites the lit image over the whole view afterwards, which erased the picture. So the subview's
// area is copied into a texture when the subview is done, and the main view draws its subview surfaces
// with that copy (screen texgen) after the composite, before their own stages blend over them.
static const int VK_MAX_SUBVIEW_COPIES = 4;
typedef struct {
	const drawSurf_t *	surf;		// the parent view's surface the subview was made for
	idImage *			image;
	int					width, height;
} vkSubviewCopy_t;
static vkSubviewCopy_t	vkSubviewCopies[VK_MAX_SUBVIEW_COPIES];
static idImage *		vkSubviewImages[VK_MAX_SUBVIEW_COPIES];
static int				vkNumSubviewCopies;
static uint64_t			vkSubviewCopySerial;

/*
====================
VK_SubviewImage
====================
*/
static void VK_SubviewImage( idImage *image ) {
	byte data[4 * 4 * 4];
	memset( data, 0, sizeof( data ) );
	image->GenerateImage( data, 4, 4, TF_LINEAR, false, TR_CLAMP, TD_DEFAULT );
}

/*
====================
VK_IsFramebufferSubview
====================
*/
static bool VK_IsFramebufferSubview( const drawSurf_t *surf ) {
	return surf && surf->material && surf->material->GetSort() == SS_SUBVIEW;
}

/*
====================
VK_SaveSubview

	End of a subview: keep its picture for the parent view
====================
*/
static void VK_SaveSubview( const viewDef_t *view ) {
	if ( !view->isSubview || !VK_IsFramebufferSubview( view->subviewSurface ) ) {
		return;
	}
	if ( vkSubviewCopySerial != vkr.frameSerial ) {
		vkSubviewCopySerial = vkr.frameSerial;
		vkNumSubviewCopies = 0;
	}
	if ( vkNumSubviewCopies >= VK_MAX_SUBVIEW_COPIES ) {
		return;		// more mirrors in one frame than copies: the rest show their surface only
	}
	const int index = vkNumSubviewCopies;
	if ( !vkSubviewImages[index] ) {
		vkSubviewImages[index] = globalImages->ImageFromFunction( va( "_vkSubview%d", index ), VK_SubviewImage );
	}
	const idScreenRect &vp = view->viewport;
	const int w = vp.x2 + 1 - vp.x1, h = vp.y2 + 1 - vp.y1;
	if ( w <= 0 || h <= 0 || !vkSubviewImages[index] ) {
		return;
	}
	vkSubviewImages[index]->CopyFramebuffer( vp.x1, vp.y1, w, h, true );
	vkSubviewCopy_t &c = vkSubviewCopies[index];
	c.surf = view->subviewSurface;
	c.image = vkSubviewImages[index];
	c.width = w;
	c.height = h;
	vkNumSubviewCopies++;
}

/*
====================
VK_FindSubviewCopy
====================
*/
static const vkSubviewCopy_t *VK_FindSubviewCopy( const drawSurf_t *surf ) {
	if ( vkSubviewCopySerial != vkr.frameSerial ) {
		return NULL;
	}
	for ( int i = 0; i < vkNumSubviewCopies; i++ ) {
		const drawSurf_t *s = vkSubviewCopies[i].surf;
		// the same test R_GenerateSurfaceSubview uses to find the surface again
		if ( s == surf || ( s->geo == surf->geo && s->space->entityDef == surf->space->entityDef ) ) {
			return &vkSubviewCopies[i];
		}
	}
	return NULL;
}

/*
====================
VK_DrawSubviewCopies

	After the composite: the subview pictures into their surfaces (same depth as the depth fill drew)
====================
*/
static void VK_DrawSubviewCopies( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( surf->material->GetSort() > SS_SUBVIEW ) {
			break;		// sorted: the subview surfaces come first
		}
		const vkSubviewCopy_t *copy = VK_FindSubviewCopy( surf );
		if ( !copy ) {
			continue;
		}
		vkStageUniforms_t u;
		VK_SetupSurfaceUniforms( surf, u );
		copy->image->Bind();
		const vkTextureRef_t ref = VK_GetTexture( copy->image->texnum );
		u.texInfo[0] = ref.slot;
		u.texInfo[1] = ref.sampler;
		u.texInfo[2] = VK_TT_2D;
		u.texInfo[3] = VK_TG_SCREEN;
		// clip space to the copied area of the (power of two) texture: s = ( x / w * 0.5 + 0.5 ) * used part
		const float sx = (float)copy->width / Max( copy->image->uploadWidth, 1 );
		const float sy = (float)copy->height / Max( copy->image->uploadHeight, 1 );
		VK_SetVec4( u.texMatrixS, 0.5f * sx, 0, 0, 0.5f * sx );
		VK_SetVec4( u.texMatrixT, 0, 0.5f * sy, 0, 0.5f * sy );
		const float white[4] = { 1, 1, 1, 1 };
		VK_SetVertexColor( SVC_IGNORE, white, u );
		const float polygonOffset = surf->material->TestMaterialFlag( MF_POLYGONOFFSET ) ? surf->material->GetPolygonOffset() : 0.0f;
		VK_DrawSurface( surf, u, GLS_DEPTHMASK, polygonOffset, false );
	}
}

// portal skies. Quake 4 renders the portal sky camera as a view of its
// own (Q4VIEW_PORTAL_SKY) before the primary view; the surfaces with a portalSky material (SS_PORTAL_SKY)
// show that picture. The sky view's finished image is copied like a mirror's, and the primary view draws it
// into those surfaces in screen space after the composite, instead of their own stages.
static idImage *		vkPortalSkyImage;
static int				vkPortalSkyWidth, vkPortalSkyHeight;
static uint64_t			vkPortalSkySerial;		// frame whose sky view the image holds (0: none)

/*
====================
VK_IsPortalSkyView
====================
*/
static bool VK_IsPortalSkyView( const viewDef_t *view ) {
	return view && ( view->renderView.q4.viewFlags & Q4VIEW_PORTAL_SKY ) != 0;
}

/*
====================
VK_SavePortalSky

	End of a portal sky view: keep its picture for the primary view
====================
*/
static void VK_SavePortalSky( const viewDef_t *view ) {
	if ( !VK_IsPortalSkyView( view ) ) {
		return;
	}
	if ( !vkPortalSkyImage ) {
		vkPortalSkyImage = globalImages->ImageFromFunction( "_vkPortalSky", VK_SubviewImage );
	}
	const idScreenRect &vp = view->viewport;
	const int w = vp.x2 + 1 - vp.x1, h = vp.y2 + 1 - vp.y1;
	if ( w <= 0 || h <= 0 || !vkPortalSkyImage ) {
		return;
	}
	vkPortalSkyImage->CopyFramebuffer( vp.x1, vp.y1, w, h, true );
	vkPortalSkyWidth = w;
	vkPortalSkyHeight = h;
	vkPortalSkySerial = vkr.frameSerial;
}

/*
====================
VK_PortalSkyReplaces

	true: this surface shows this frame's portal sky picture instead of its own stages
====================
*/
static bool VK_PortalSkyReplaces( const drawSurf_t *surf ) {
	return surf->material->GetSort() == SS_PORTAL_SKY && vkPortalSkySerial == vkr.frameSerial && vkPortalSkyImage
		&& !VK_IsPortalSkyView( vkb.view );
}

/*
====================
VK_DrawPortalSky

	After the composite (like the mirror copies): the sky picture into the portal sky surfaces
====================
*/
static void VK_DrawPortalSky( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( surf->material->GetSort() > SS_PORTAL_SKY ) {
			break;		// sorted
		}
		if ( !VK_PortalSkyReplaces( surf ) ) {
			continue;
		}
		vkStageUniforms_t u;
		VK_SetupSurfaceUniforms( surf, u );
		vkPortalSkyImage->Bind();
		const vkTextureRef_t ref = VK_GetTexture( vkPortalSkyImage->texnum );
		u.texInfo[0] = ref.slot;
		u.texInfo[1] = ref.sampler;
		u.texInfo[2] = VK_TT_2D;
		u.texInfo[3] = VK_TG_SCREEN;
		const float sx = (float)vkPortalSkyWidth / Max( vkPortalSkyImage->uploadWidth, 1 );
		const float sy = (float)vkPortalSkyHeight / Max( vkPortalSkyImage->uploadHeight, 1 );
		VK_SetVec4( u.texMatrixS, 0.5f * sx, 0, 0, 0.5f * sx );
		VK_SetVec4( u.texMatrixT, 0, 0.5f * sy, 0, 0.5f * sy );
		const float white[4] = { 1, 1, 1, 1 };
		VK_SetVertexColor( SVC_IGNORE, white, u );
		// depth written too: a translucent sky material left no depth in the fill
		VK_DrawSurface( surf, u, 0, 0.0f, false );
	}
}

// added to the black that the sky left in the lit image, with the glow of the fog in front of it
static const int VK_MARS_SKY_STATE = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK;

/*
====================
VK_DrawMarsSky

	After the composite, before the smoke that floats in front of it
====================
*/
static void VK_DrawMarsSky( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	const marsSkyView_t *sky = VK_Sky_View();
	if ( !sky ) {
		return;
	}
	const idVkDetailTimer timer( "sky of Mars, pixels" );
	vkSkyTextures_t textures;
	VK_Sky_Textures( textures );
	float fog[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if ( !vkb.lit || !VK_GI_Fog( fog ) || textures.fog[0] < 0 ) {
		fog[3] = 0.0f;
	}
	vkSkyDust_t dust;
	VK_Sky_Dust( dust );
	const nvrhi::Viewport &vp = vkb.viewport;
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( !R_IsMarsSky( surf->material ) ) {
			continue;
		}
		vkStageUniforms_t u;
		VK_SetupSurfaceUniforms( surf, u );
		VK_SetVec4( u.extra[0], sky->sunDir.x, sky->sunDir.y, sky->sunDir.z, sky->storm );
		VK_SetVec4( u.extra[1], sky->time, sky->front, sky->frontYaw, sky->overcast );
		VK_SetVec4( u.extra[2], sky->flash, sky->flashYaw, sky->wind.x, sky->wind.y );
		VK_SetVec4( u.extra[3], fog[0], fog[1], fog[2], fog[3] );
		VK_SetVec4( u.prog[0], vp.minX, vp.minY, 1.0f / Max( vp.maxX - vp.minX, 1.0f ), 1.0f / Max( vp.maxY - vp.minY, 1.0f ) );
		VK_SetVec4( u.prog[1], dust.color[0], dust.color[1], dust.color[2], dust.origin[3] );
		for ( int j = 0; j < 2; j++ ) {
			u.texInfo[j] = textures.noise[j];
			u.tex1Info[j] = textures.land[j];
			u.tex2Info[j] = textures.landDepth[j];
			u.tex3Info[j] = textures.fog[j];
		}
		VK_DrawSurface( surf, u, VK_MARS_SKY_STATE, 0.0f, false, VK_PROGRAM_SKY );
	}
}

/*
====================
VK_FillDepth

	RB_T_FillDepthBuffer(): opaque surfaces black, perforated ones through their alpha tested stages
====================
*/
static void VK_FillDepth( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const idCrashNote crashNote( CRASH_NOTE_MATERIAL, shader->GetName() );
	if ( !shader->IsDrawn() || shader->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	int stage;
	for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
		if ( regs[ shader->GetStage( stage )->conditionRegister ] != 0 ) {
			break;
		}
	}
	if ( stage == shader->GetNumStages() ) {
		return;
	}
	const float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;

	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( surf, u );
	const float black[4] = { 0, 0, 0, 1 };
	int stateBits = GLS_DEPTHFUNC_LESS;
	if ( shader->GetSort() == SS_SUBVIEW ) {
		// keep the subview's picture that was drawn into the framebuffer before
		const float keep[4] = { 1, 1, 1, 1 };
		VK_SetVertexColor( SVC_IGNORE, keep, u );
		stateBits = GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO | GLS_DEPTHFUNC_LESS;
	} else {
		VK_SetVertexColor( SVC_IGNORE, black, u );
	}
	const vkTextureRef_t white = VK_WhiteTexture( false );

	if ( shader->Coverage() == MC_OPAQUE ) {
		u.texInfo[0] = white.slot;
		u.texInfo[1] = white.sampler;
		VK_DrawSurface( surf, u, stateBits, polygonOffset, false );
		return;
	}

	// perforated: every enabled stage with an alpha test
	// like RB_T_FillDepthBuffer(), a perforated
	// surface whose alpha tested stages are all switched off by their condition is filled solid. Without
	// this the male NPC jumpsuit (perforated, alpha test only in a conditional stage) never reached the
	// depth buffer, so GUIs, glass and decals drew over the characters, and r_vkLighting 0 lost them.
	bool didDraw = false;
	for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( !pStage->hasAlphaTest || regs[ pStage->conditionRegister ] <= 0 ) {
			continue;
		}
		didDraw = true;
		float color[4];
		color[0] = black[0];
		color[1] = black[1];
		color[2] = black[2];
		color[3] = regs[ pStage->color.registers[3] ];
		if ( color[3] <= 0 ) {
			continue;		// a fully transparent stage doesn't fill depth
		}
		vkStageUniforms_t su = u;
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, su, &needSkyCoords );
		VK_SetVertexColor( SVC_IGNORE, color, su );
		su.alphaTest[0] = VK_ATEST_GREATER;
		su.alphaTest[1] = regs[ pStage->alphaTestRegister ];
		// cover the same pixels as the visibility buffer, which keeps the average
		// coverage of minified textures (stage.frag, alpha_test.glsl)
		su.alphaTest[3] = 1.0f;
		const float offset = pStage->privatePolygonOffset != 0.0f ? pStage->privatePolygonOffset : polygonOffset;
		VK_DrawSurface( surf, su, stateBits, offset, needSkyCoords );
	}
	if ( !didDraw ) {
		u.texInfo[0] = white.slot;
		u.texInfo[1] = white.sampler;
		VK_DrawSurface( surf, u, stateBits, polygonOffset, false );
	}
}

/*
====================
VK_DrawResultName
====================
*/
static const char *VK_DrawResultName( int result ) {
	switch ( result ) {
		case VK_DRAW_SKIPPED:		return "skipped";
		case VK_DRAW_OK:			return "drawn";
		case VK_DRAW_NO_PIPELINE:	return "NO PIPELINE";
		case VK_DRAW_NO_GEOMETRY:	return "NO GEOMETRY";
		case VK_DRAW_EMPTY_SCISSOR:	return "EMPTY SCISSOR";
		case VK_DRAW_RING_FULL:		return "RING FULL";
		default:					return "?";
	}
}

/*
====================
VK_DumpSurface

	One line per surface: what it is, the depth fill result, and where its first vertex and its bounds
	centre land in clip space with the matrix the stage passes use (depth in Vulkan's 0..1)
====================
*/
static void VK_DumpSurface( int index, const drawSurf_t *surf, int fillResult ) {
	const idMaterial *material = surf->material;
	const idCrashNote crashNote( CRASH_NOTE_MATERIAL, material ? material->GetName() : NULL );
	const srfTriangles_t *tri = surf->geo;
	const viewEntity_t *space = surf->space;
	// the render snapshot, the entityDef may be gone (r_renderThread)
	const int entityIndex = ( space && space->entityDef ) ? space->entityIndex : -1;
	const char *model = ( space && space->entityDef && space->hModel ) ? space->hModel->Name() : "-";
	static const char *coverages[] = { "bad", "opaque", "perforated", "translucent" };
	const int coverage = material ? (int)material->Coverage() : 0;

	float mvp[16];
	VK_Backend_SurfaceMVP( surf, mvp );
	idVec4 clipVert( 0, 0, 0, 0 ), clipCenter( 0, 0, 0, 0 );
	idVec3 vert( 0, 0, 0 );
	const char *tag = "-";
	if ( tri && tri->ambientCache ) {
		tag = tri->ambientCache->tag == TAG_TEMP ? "temp" : "static";
		const idDrawVert *v = (const idDrawVert *)VK_SurfaceVertexes( tri );
		if ( v && tri->numVerts > 0 ) {
			vert = v[0].xyz;
		}
	}
	const idVec3 center = tri ? tri->bounds.GetCenter() : vec3_origin;
	for ( int r = 0; r < 4; r++ ) {
		// column major, like glLoadMatrixf
		clipVert[r] = mvp[r] * vert.x + mvp[4 + r] * vert.y + mvp[8 + r] * vert.z + mvp[12 + r];
		clipCenter[r] = mvp[r] * center.x + mvp[4 + r] * center.y + mvp[8 + r] * center.z + mvp[12 + r];
	}
	const float zv = clipVert.w != 0.0f ? ( clipVert.z / clipVert.w ) * 0.5f + 0.5f : -1.0f;
	const float zc = clipCenter.w != 0.0f ? ( clipCenter.z / clipCenter.w ) * 0.5f + 0.5f : -1.0f;
	const idScreenRect &sc = surf->scissorRect;
	common->Printf( "%4d sort %5.2f %-11s ent %4d %-40s %-48s %s v%d i%d scissor %d,%d-%d,%d fill %s"
		" v0 (%.1f %.1f %.1f) clip v0 w %.1f z %.5f centre w %.1f z %.5f%s%s\n",
		index, material ? material->GetSort() : 0.0f, coverages[coverage & 3], entityIndex,
		model, material ? material->GetName() : "-", tag, tri ? tri->numVerts : 0, tri ? tri->numIndexes : 0,
		sc.x1, sc.y1, sc.x2, sc.y2, VK_DrawResultName( fillResult ), vert.x, vert.y, vert.z,
		clipVert.w, zv, clipCenter.w, zc, space && space->weaponDepthHack ? " weaponhack" : "",
		space && space->modelDepthHack != 0.0f ? " modelhack" : "" );
}

/*
====================
VK_DrawDiffusePreview

	Preview lighting: the diffuse stage of a lit material with a headlight term, added on the black depth pass
====================
*/
static void VK_DrawDiffusePreview( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const idCrashNote crashNote( CRASH_NOTE_MATERIAL, shader->GetName() );
	if ( !shader->ReceivesLighting() || shader->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	const float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;
	for ( int stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( pStage->lighting != SL_DIFFUSE || regs[ pStage->conditionRegister ] == 0 ) {
			continue;
		}
		float color[4];
		for ( int i = 0; i < 4; i++ ) {
			color[i] = regs[ pStage->color.registers[i] ];
		}
		vkStageUniforms_t u;
		VK_SetupSurfaceUniforms( surf, u );
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, u, &needSkyCoords );
		VK_SetVertexColor( pStage->vertexColor, color, u );
		u.bumpInfo[2] = 1;
		VK_DrawSurface( surf, u, GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL, polygonOffset, needSkyCoords );
		return;		// the first diffuse stage is enough for a preview
	}
}

/*
================================================================================================

	Fog lights, blend lights and heat haze

	Ports of the old back end's RB_FogPass, RB_BlendLight and the heat haze distortion: the same
	texgen planes, images and blend states, drawn with the stage vertex shader so their depths equal the
	depth pass (GLS_DEPTHFUNC_EQUAL). lightvolume.frag evaluates the two projected textures per pixel
	from the object space position.

================================================================================================
*/

// the file name of a program the material parser registered
const char *R_ARBProgramName( unsigned int target, int ident );

/*
====================
VK_SetPlane
====================
*/
static void VK_SetPlane( float dst[4], const idPlane &p ) {
	VK_SetVec4( dst, p[0], p[1], p[2], p[3] );
}

/*
====================
VK_SetTextureInfo
====================
*/
static void VK_SetTextureInfo( int info[4], const vkTextureRef_t &ref ) {
	info[0] = ref.slot;
	info[1] = ref.sampler;
	info[2] = ref.cube ? VK_TT_CUBE : ( ref.is3D ? VK_TT_3D : VK_TT_2D );
	info[3] = 0;
}

/*
====================
VK_ImageRef
====================
*/
static vkTextureRef_t VK_ImageRef( idImage *image ) {
	if ( !image ) {
		return VK_WhiteTexture( false );
	}
	image->Bind();
	return VK_GetTexture( image->texnum );
}

/*
====================
VK_SetReliefLightVolume

	See lightvolume.frag
====================
*/
static void VK_SetReliefLightVolume( const drawSurf_t *surf, const viewLight_t *vLight, vkStageUniforms_t &u ) {
	if ( VK_Relief_DrawnSlot( surf ) < 0 ) {
		return;
	}
	for ( int i = 0; i < 4; i++ ) {
		idPlane local;
		R_GlobalPlaneToLocal( surf->space->modelMatrix, vLight->lightProject[i], local );
		VK_SetPlane( u.prog[i], local );
	}
	u.tex2Info[1] = 1;
}

static const int VK_FOG_STATE = GLS_DEPTHMASK | GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;

/*
====================
VK_FogSurface

	RB_T_BasicFog: the fog image along the view direction, faded by the fog enter image at the light's top plane
====================
*/
static void VK_FogSurface( const viewLight_t *vLight, const drawSurf_t *surf, const idPlane fogPlanes[4], const float color[4], const vkTextureRef_t &fog,
						   const vkTextureRef_t &fogEnter, int stateBits, int cullType ) {
	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( surf, u );
	const float *m = surf->space->modelMatrix;
	idPlane local;
	R_GlobalPlaneToLocal( m, fogPlanes[0], local );
	local[3] += 0.5f;
	VK_SetPlane( u.texGenS, local );
	VK_SetVec4( u.texGenT, 0, 0, 0, 0.5f );
	VK_SetVec4( u.texGenQ, 0, 0, 0, 1 );
	// texture 1: s is constant per viewer, t follows the fade plane
	R_GlobalPlaneToLocal( m, fogPlanes[3], local );
	VK_SetPlane( u.extra[0], local );
	R_GlobalPlaneToLocal( m, fogPlanes[2], local );
	local[3] += FOG_ENTER;
	VK_SetPlane( u.extra[1], local );
	VK_SetTextureInfo( u.texInfo, fog );
	VK_SetTextureInfo( u.tex1Info, fogEnter );
	// glColor3fv: the alpha comes from the fog images only
	VK_SetVec4( u.color, color[0], color[1], color[2], 1.0f );
	VK_SetReliefLightVolume( surf, vLight, u );
	VK_DrawSurface( surf, u, stateBits, 0.0f, false, VK_PROGRAM_LIGHT_VOLUME, cullType );
}

/*
====================
VK_FogLight

	RB_FogPass
====================
*/
static void VK_FogLight( const viewLight_t *vLight ) {
	const srfTriangles_t *frustumTris = vLight->frustumTris;
	const idMaterial *lightShader = vLight->lightShader;
	if ( !frustumTris || !frustumTris->ambientCache || lightShader->GetNumStages() < 1 ) {
		return;
	}
	const float *regs = vLight->shaderRegisters;
	// fog shaders have a single stage: its color is the fog color, its alpha the fog distance
	const shaderStage_t *stage = lightShader->GetStage( 0 );
	float color[4];
	for ( int i = 0; i < 4; i++ ) {
		color[i] = regs[ stage->color.registers[i] ];
	}
	const float a = color[3] <= 1.0f ? -0.5f / DEFAULT_FOG_DISTANCE : -0.5f / color[3];

	const float *mv = vkb.view->worldSpace.modelViewMatrix;
	idPlane fogPlanes[4];
	fogPlanes[0][0] = a * mv[2];
	fogPlanes[0][1] = a * mv[6];
	fogPlanes[0][2] = a * mv[10];
	fogPlanes[0][3] = a * mv[14];
	fogPlanes[1][0] = a * mv[0];
	fogPlanes[1][1] = a * mv[4];
	fogPlanes[1][2] = a * mv[8];
	fogPlanes[1][3] = a * mv[12];
	// the fade plane is the "top" plane of unrotated lights
	fogPlanes[2] = vLight->fogPlane;
	fogPlanes[2][0] *= 0.001f;
	fogPlanes[2][1] *= 0.001f;
	fogPlanes[2][2] *= 0.001f;
	fogPlanes[2][3] *= 0.001f;
	const float s = vkb.view->renderView.vieworg * fogPlanes[2].Normal() + fogPlanes[2][3];
	fogPlanes[3][0] = 0;
	fogPlanes[3][1] = 0;
	fogPlanes[3][2] = 0;
	fogPlanes[3][3] = FOG_ENTER + s;

	const vkTextureRef_t fog = VK_ImageRef( globalImages->fogImage );
	const vkTextureRef_t fogEnter = VK_ImageRef( globalImages->fogEnterImage );
	const drawSurf_t *lists[2] = { vLight->globalInteractions, vLight->localInteractions };
	for ( int l = 0; l < 2; l++ ) {
		for ( const drawSurf_t *surf = lists[l]; surf; surf = surf->nextOnLight ) {
			VK_FogSurface( vLight, surf, fogPlanes, color, fog, fogEnter, VK_FOG_STATE | GLS_DEPTHFUNC_EQUAL, -1 );
		}
	}
	// the light frustum's back faces close the fog volume where no surface is (depth less, not equal)
	drawSurf_t ds;
	memset( &ds, 0, sizeof( ds ) );
	ds.space = &vkb.view->worldSpace;
	ds.geo = frustumTris;
	ds.scissorRect = vkb.view->scissor;
	VK_FogSurface( vLight, &ds, fogPlanes, color, fog, fogEnter, VK_FOG_STATE, CT_BACK_SIDED );
}

/*
====================
VK_BlendLight

	RB_BlendLight: the light's projected and falloff images, blended with each stage's blend mode
====================
*/
static void VK_BlendLight( const viewLight_t *vLight ) {
	if ( r_skipBlendLights.GetBool() || ( !vLight->globalInteractions && !vLight->localInteractions ) ) {
		return;
	}
	const idMaterial *lightShader = vLight->lightShader;
	const float *regs = vLight->shaderRegisters;
	const vkTextureRef_t falloff = VK_ImageRef( vLight->falloffImage );
	for ( int i = 0; i < lightShader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = lightShader->GetStage( i );
		if ( !regs[ stage->conditionRegister ] ) {
			continue;
		}
		float matrix[16];
		if ( stage->texture.hasMatrix ) {
			RB_GetShaderTextureMatrix( regs, &stage->texture, matrix );
		}
		const vkTextureRef_t image = VK_StageTexture( &stage->texture, regs );
		const drawSurf_t *lists[2] = { vLight->globalInteractions, vLight->localInteractions };
		for ( int l = 0; l < 2; l++ ) {
			for ( const drawSurf_t *surf = lists[l]; surf; surf = surf->nextOnLight ) {
				vkStageUniforms_t u;
				VK_SetupSurfaceUniforms( surf, u );
				idPlane lightProject[4];
				for ( int p = 0; p < 4; p++ ) {
					R_GlobalPlaneToLocal( surf->space->modelMatrix, vLight->lightProject[p], lightProject[p] );
				}
				VK_SetPlane( u.texGenS, lightProject[0] );
				VK_SetPlane( u.texGenT, lightProject[1] );
				VK_SetPlane( u.texGenQ, lightProject[2] );
				VK_SetPlane( u.extra[0], lightProject[3] );
				VK_SetReliefLightVolume( surf, vLight, u );
				VK_SetVec4( u.extra[1], 0, 0, 0, 0.5f );
				if ( stage->texture.hasMatrix ) {
					VK_SetVec4( u.texMatrixS, matrix[0], matrix[4], matrix[8], matrix[12] );
					VK_SetVec4( u.texMatrixT, matrix[1], matrix[5], matrix[9], matrix[13] );
				}
				VK_SetTextureInfo( u.texInfo, image );
				u.texInfo[2] = VK_TT_2D;	// projected light images are 2D
				VK_SetTextureInfo( u.tex1Info, falloff );
				// the modulate values come from the light, including alpha, unlike normal lights
				VK_SetVec4( u.color, regs[ stage->color.registers[0] ], regs[ stage->color.registers[1] ],
					regs[ stage->color.registers[2] ], regs[ stage->color.registers[3] ] );
				VK_DrawSurface( surf, u, GLS_DEPTHMASK | stage->drawStateBits | GLS_DEPTHFUNC_EQUAL, 0.0f, false,
					VK_PROGRAM_LIGHT_VOLUME );
			}
		}
	}
}

/*
====================
VK_FogAllLights

	RB_STD_FogAllLights
====================
*/
static void VK_FogAllLights( void ) {
	if ( r_skipFogLights.GetBool() || r_showOverDraw.GetInteger() != 0 || vkb.view->isXraySubview ) {
		return;
	}
	for ( const viewLight_t *vLight = vkb.view->viewLights; vLight; vLight = vLight->next ) {
		if ( vLight->lightShader->IsFogLight() ) {
			VK_FogLight( vLight );
		} else if ( vLight->lightShader->IsBlendLight() ) {
			VK_BlendLight( vLight );
		}
	}
}

// The stock heatHaze, heatHazeWithMask and heatHazeWithMaskAndVertex programs: a scrolled normal map shifts
// the _currentRender lookup, scaled down with distance. Same math as the old renderer's distortion map
// port (RB_PostProcess_DrawDistortion), drawn directly with the stage's own blend state like the stock
// programs. Other ARB program stages stay undrawn.
static void VK_DrawRemasterProgram( const drawSurf_t *surf, const shaderStage_t *pStage, int program );

/*
====================
VK_NewStageProgram

	The VK_PROGRAM_* that stands in for a stage's ARB program, -1 when there is none and the stage stays undrawn
====================
*/
static int VK_NewStageProgram( const newShaderStage_t *newStage ) {
	if ( !newStage || newStage->numFragmentProgramImages < 2 || !newStage->fragmentProgramImages[1] ) {
		return -1;
	}
	const char *name = R_ARBProgramName( GL_FRAGMENT_PROGRAM_ARB, newStage->fragmentProgram );
	if ( !name ) {
		return -1;
	}
	if ( idStr::FindText( name, "d3remaster_glass", false ) >= 0 ) {
		return VK_PROGRAM_REMASTER_GLASS;
	}
	if ( idStr::FindText( name, "d3remaster_liquid", false ) >= 0 ) {
		return VK_PROGRAM_REMASTER_LIQUID;
	}
	return idStr::FindText( name, "heathaze", false ) >= 0 ? VK_PROGRAM_HEAT_HAZE : -1;
}

/*
====================
VK_ScreenMapping

	For shaders that read what is behind the surface: extra[2] = viewport origin and reciprocal size,
	extra[3] = the part of _currentRender that holds the view
====================
*/
static void VK_ScreenMapping( vkStageUniforms_t &u, const idImage *current ) {
	const idScreenRect &vp = vkb.view->viewport;
	int w = vp.x2 + 1 - vp.x1, h = vp.y2 + 1 - vp.y1;
	// the scene's size when it is drawn at render resolution
	if ( VK_Post_Active() ) {
		int scene[4];
		VK_Post_SceneRect( scene );
		w = scene[2];
		h = scene[3];
	}
	VK_SetVec4( u.extra[2], (float)vp.x1, (float)vp.y1, 1.0f / Max( w, 1 ), 1.0f / Max( h, 1 ) );
	// _currentRender holds the view in its lower left corner, inside a power of two texture
	const float npotS = current->uploadWidth > 0 ? (float)w / current->uploadWidth : 1.0f;
	const float npotT = current->uploadHeight > 0 ? (float)h / current->uploadHeight : 1.0f;
	VK_SetVec4( u.extra[3], Min( npotS, 1.0f ), Min( npotT, 1.0f ), 0, 0 );
}

/*
====================
VK_DrawHeatHaze
====================
*/
static void VK_DrawHeatHaze( const drawSurf_t *surf, const shaderStage_t *pStage ) {
	const newShaderStage_t *newStage = pStage->newStage;
	const int program = VK_NewStageProgram( newStage );
	if ( !vkb.is3D || program < 0 ) {
		return;
	}
	if ( program != VK_PROGRAM_HEAT_HAZE ) {
		VK_DrawRemasterProgram( surf, pStage, program );
		return;
	}
	const char *name = R_ARBProgramName( GL_FRAGMENT_PROGRAM_ARB, newStage->fragmentProgram );
	const bool useMask = idStr::FindText( name, "mask", false ) >= 0 && newStage->numFragmentProgramImages > 2
		&& newStage->fragmentProgramImages[2];
	const bool useVertexColor = idStr::FindText( name, "vertex", false ) >= 0;
	const float *regs = surf->shaderRegisters;
	float scroll[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float magnitude[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	if ( newStage->numVertexParms > 0 ) {
		for ( int i = 0; i < 4; i++ ) {
			scroll[i] = regs[ newStage->vertexParms[0][i] ];
		}
	}
	if ( newStage->numVertexParms > 1 ) {
		for ( int i = 0; i < 4; i++ ) {
			magnitude[i] = regs[ newStage->vertexParms[1][i] ];
		}
	}

	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( surf, u );
	// texture 0: the normal map with the scroll in the texture matrix (s + scroll.x, t + scroll.y)
	VK_SetVec4( u.texMatrixS, 1, 0, 0, scroll[0] );
	VK_SetVec4( u.texMatrixT, 0, 1, 0, scroll[1] );
	VK_SetTextureInfo( u.texInfo, VK_ImageRef( newStage->fragmentProgramImages[1] ) );
	u.texInfo[3] = VK_TG_EXPLICIT;
	idImage *current = newStage->fragmentProgramImages[0] ? newStage->fragmentProgramImages[0] : globalImages->currentRenderImage;
	VK_SetTextureInfo( u.tex1Info, VK_ImageRef( current ) );
	if ( useMask ) {
		VK_SetTextureInfo( u.tex2Info, VK_ImageRef( newStage->fragmentProgramImages[2] ) );
	}
	// the vertex color reaches the shader unscaled
	VK_SetVec4( u.color, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorScale, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorAdd, 0, 0, 0, 0 );

	VK_SetVec4( u.extra[0], scroll[0], scroll[1], magnitude[0], magnitude[1] );
	VK_SetVec4( u.extra[1], vkb.view->projectionMatrix[0], useMask ? 1.0f : 0.0f, useVertexColor ? 1.0f : 0.0f, (float)vkr.height );
	VK_ScreenMapping( u, current );

	const float polygonOffset = surf->material->TestMaterialFlag( MF_POLYGONOFFSET ) ? surf->material->GetPolygonOffset() : 0.0f;
	VK_DrawSurface( surf, u, pStage->drawStateBits, polygonOffset, false, VK_PROGRAM_HEAT_HAZE );
}

// The d3remaster mod's glass and liquid ARB programs as GLSL shaders (remaster_glass.frag,
// remaster_liquid.frag). The mod's materials name a .vfp, which is only a name: no such file exists. The
// stage's images and vertexParms are used. Nothing in the base game uses these programs.

/*
====================
VK_RemasterScreenUniforms

	The screen mapping both shaders share with heathaze.frag: extra[0] = projection[0][0], window height,
	time; extra[2] = viewport origin and reciprocal size; extra[3] = _currentRender's used area
====================
*/
static void VK_RemasterScreenUniforms( vkStageUniforms_t &u, idImage *current ) {
	VK_SetVec4( u.extra[0], vkb.view->projectionMatrix[0], (float)vkr.height, vkb.view->floatTime, 0 );
	VK_ScreenMapping( u, current );
}

/*
====================
VK_RemasterImage
====================
*/
static void VK_RemasterImage( int info[4], const newShaderStage_t *newStage, int unit ) {
	if ( unit < newStage->numFragmentProgramImages && newStage->fragmentProgramImages[unit] ) {
		VK_SetTextureInfo( info, VK_ImageRef( newStage->fragmentProgramImages[unit] ) );
	} else {
		info[0] = -1;
	}
}

/*
====================
VK_DrawRemasterProgram
====================
*/
static void VK_DrawRemasterProgram( const drawSurf_t *surf, const shaderStage_t *pStage, int program ) {
	const bool glass = program == VK_PROGRAM_REMASTER_GLASS;
	const newShaderStage_t *newStage = pStage->newStage;
	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( surf, u );
	const float *regs = surf->shaderRegisters;
	for ( int p = 0; p < newStage->numVertexParms && p < 4; p++ ) {
		for ( int i = 0; i < 4; i++ ) {
			u.prog[p][i] = regs[ newStage->vertexParms[p][i] ];
		}
	}
	idImage *current = globalImages->currentRenderImage;
	VK_SetTextureInfo( u.tex1Info, VK_ImageRef( current ) );
	VK_RemasterScreenUniforms( u, current );
	VK_SetVec4( u.color, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorScale, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorAdd, 0, 0, 0, 0 );
	if ( glass ) {
		// d3remaster_glass.vfp units: 0 _currentRender, 1 normal, 2 tint, 3 frost, 4 _currentRenderBlur
		// (not used: the shader blurs _currentRender), 5 environment cube, 6 overlay, 7 reflection mask
		VK_RemasterImage( u.texInfo, newStage, 1 );
		if ( u.texInfo[0] < 0 ) {
			VK_SetTextureInfo( u.texInfo, VK_ImageRef( globalImages->whiteImage ) );
			u.prog[0][1] = 0.0f;	// no normal map: flat
		}
		VK_RemasterImage( u.tex2Info, newStage, 2 );
		if ( u.tex2Info[0] < 0 ) {
			VK_SetTextureInfo( u.tex2Info, VK_ImageRef( globalImages->whiteImage ) );
		}
		VK_RemasterImage( u.tex3Info, newStage, 3 );
		VK_RemasterImage( u.tex4Info, newStage, 5 );
		VK_RemasterImage( u.bumpInfo, newStage, 6 );
	} else {
		// d3remaster_liquid.vfp units: 0 _currentRender, 1 _liquidRipples, 2 flow normal map, 3 environment cube
		VK_RemasterImage( u.texInfo, newStage, 2 );
		if ( u.texInfo[0] < 0 ) {
			VK_SetTextureInfo( u.texInfo, VK_ImageRef( globalImages->whiteImage ) );
			u.prog[0][1] = 0.0f;
		}
		VK_SetTextureInfo( u.tex2Info, VK_ImageRef( globalImages->liquidRipplesImage ) );
		VK_RemasterImage( u.tex3Info, newStage, 3 );
		R_LiquidRipples_GetMapping( u.prog[3] );
		// the shader needs local to world with the translation (ripples lie in world xy)
		const float *m = surf->space->modelMatrix;
		u.modelMatrixX[3] = m[12];
		u.modelMatrixY[3] = m[13];
		u.modelMatrixZ[3] = m[14];
		// the liquid itself is an opaque PBR surface (pbrParms): with the renderer's own reflections it
		// already mirrors the room in the image the overlay reads back, so the cube map only adds a sheen
		extern idCVar r_vkReflections;
		if ( vkb.lit && r_vkReflections.GetBool() ) {
			u.prog[1][3] *= 0.15f;
		}
	}
	// a cube map where a 2D texture is expected (or the other way round) would read garbage
	if ( u.tex4Info[0] >= 0 && u.tex4Info[2] != VK_TT_CUBE ) {
		u.tex4Info[0] = -1;
	}
	if ( !glass && u.tex3Info[0] >= 0 && u.tex3Info[2] != VK_TT_CUBE ) {
		u.tex3Info[0] = -1;
	}
	const float polygonOffset = surf->material->TestMaterialFlag( MF_POLYGONOFFSET ) ? surf->material->GetPolygonOffset() : 0.0f;
	VK_DrawSurface( surf, u, pStage->drawStateBits, polygonOffset, false, program );
}

// Soft particles (#3878 in the old renderer): particle quads fade where they get close to the opaque scene
// behind them and to the near plane, instead of cutting hard lines into walls and floors. The fade needs the
// view's depth while backDepth is the bound attachment, so the first soft surface of a view copies it.
// Cost: one depth copy per view that has soft particles (about 15 MB of copy at 1440p) and one texel fetch
// per particle pixel.
idCVar r_vkSoftParticles( "r_vkSoftParticles", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"fade particles against the scene depth (needs r_useSoftParticles)" );

/*
====================
VK_SceneDepthSlot
====================
*/
static int VK_SceneDepthSlot( void ) {
	if ( vkb.sceneDepthCopied ) {
		return vkb.sceneDepthSlot;
	}
	vkb.sceneDepthCopied = true;
	vkb.sceneDepthSlot = -1;
	const nvrhi::TextureDesc &src = vkr.backDepth->getDesc();
	if ( !vkb.sceneDepthCopy || vkb.sceneDepthCopy->getDesc().width != src.width
		|| vkb.sceneDepthCopy->getDesc().height != src.height || vkb.sceneDepthCopy->getDesc().format != src.format ) {
		nvrhi::TextureDesc d;
		d.width = src.width;
		d.height = src.height;
		d.format = src.format;
		d.debugName = "soft particle depth";
		d.isRenderTarget = true;		// depth usage: the read only depth state below needs it
		d.isShaderResource = true;
		// sampled depth images are in the depth read only layout (the descriptor table writes them so)
		d.initialState = nvrhi::ResourceStates::ShaderResource | nvrhi::ResourceStates::DepthRead;
		d.keepInitialState = true;
		vkb.sceneDepthCopy = vkr.device->createTexture( d );
		if ( !vkb.sceneDepthCopy ) {
			return -1;
		}
	}
	nvrhi::ICommandList *cmd = VK_FrameList();
	cmd->copyTexture( vkb.sceneDepthCopy, nvrhi::TextureSlice(), vkr.backDepth, nvrhi::TextureSlice() );
	cmd->setTextureState( vkb.sceneDepthCopy, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource | nvrhi::ResourceStates::DepthRead );
	cmd->commitBarriers();
	vkb.sceneDepthSlot = VK_GLEmu_ExternalSlot( 0, vkb.sceneDepthCopy );
	return vkb.sceneDepthSlot;
}

/*
====================
VK_SetSoftParticle

	extra[0] = ( enable, depth slot, 1 / fade range, 1 / near fade ), extra[1] = channels kept (1) or faded (0),
	extra[2] = ( projection [10], projection [14] ) to turn the stored depth back into view distance
====================
*/
static void VK_SetSoftParticle( const drawSurf_t *surf, const shaderStage_t *pStage, vkStageUniforms_t &u ) {
	if ( !( surf->dsFlags & DSF_SOFT_PARTICLE ) || surf->particle_radius <= 0.0f || !vkb.is3D
		|| !r_vkSoftParticles.GetBool() ) {
		return;
	}
	const int srcBlend = pStage->drawStateBits & GLS_SRCBLEND_BITS;
	const int dstBlend = pStage->drawStateBits & GLS_DSTBLEND_BITS;
	float fadeRange;
	if ( srcBlend == GLS_SRCBLEND_SRC_ALPHA && dstBlend == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) {
		fadeRange = surf->particle_radius * 2.0f;	// blended: fade the alpha (as the old renderer did)
		VK_SetVec4( u.extra[1], 1, 1, 1, 0 );
	} else if ( srcBlend == GLS_SRCBLEND_ONE && dstBlend == GLS_DSTBLEND_ONE ) {
		fadeRange = surf->particle_radius;			// additive: fade the color
		VK_SetVec4( u.extra[1], 0, 0, 0, 1 );
	} else if ( srcBlend == GLS_SRCBLEND_SRC_ALPHA && dstBlend == GLS_DSTBLEND_ONE ) {
		fadeRange = surf->particle_radius;			// additive with alpha: fading the alpha is enough
		VK_SetVec4( u.extra[1], 1, 1, 1, 0 );
	} else {
		return;		// modulating and other blends have no neutral value to fade to
	}
	const int slot = vkb.halfDrawing ? vkb.halfDepthSlot : VK_SceneDepthSlot();
	if ( slot < 0 ) {
		return;
	}
	const float *proj = vkb.view->projectionMatrix;
	const float zNear = Max( 1.0f, proj[14] * -0.5f );
	VK_SetVec4( u.extra[0], 1.0f, (float)slot, 1.0f / Max( fadeRange, 0.1f ), 1.0f / Max( surf->particle_radius, 0.1f ) );
	VK_SetVec4( u.extra[2], proj[10], proj[14], zNear, 0.0f );
}

/*
====================
VK_SetParticleLight

	extra[3] = ( one entry for the surface, light table slot, first entry, least light ): steam, smoke and dust take
	the light of their place (vk_gi.cpp works out which particle surfaces are a medium and lights them). With an entry
	per particle or per corner bumpInfo[3] = 1 + vertexes per entry as a shift, and stage.vert reads the table
====================
*/
static void VK_SetParticleLight( const drawSurf_t *surf, const shaderStage_t *pStage, vkStageUniforms_t &u ) {
	int slot, index, shift;
	if ( !vkb.is3D || !VK_GI_ParticleLight( surf, slot, index, shift ) ) {
		return;
	}
	VK_SetVec4( u.extra[3], shift < 0 ? 1.0f : 0.0f, (float)slot, (float)index, VK_GI_ParticleLightMin() );
	u.bumpInfo[3] = shift + 1;
}

/*
====================
VK_SetBehindGas

	prog[0] = ( slot + 1 of the smoke's transmittance, corner of the scene in rays, rays
	per pixel ), prog[1] = channels kept (1) or dimmed (0). The smoke is drawn before the translucent surfaces, so those
	behind it have to be dimmed by it here. Cost: a texel fetch per translucent pixel, only while smoke is in view.
====================
*/
static void VK_SetBehindGas( int blendBits, vkStageUniforms_t &u ) {
	float parms[4];
	if ( !vkb.is3D || !vkb.lit || !VK_Gas_SpriteParms( parms ) ) {
		return;
	}
	const int dst = blendBits & GLS_DSTBLEND_BITS;
	if ( ( blendBits & GLS_SRCBLEND_BITS ) == GLS_SRCBLEND_SRC_ALPHA ) {
		VK_SetVec4( u.prog[1], 1, 1, 1, 0 );
	} else if ( dst == GLS_DSTBLEND_ONE ) {
		VK_SetVec4( u.prog[1], 0, 0, 0, 1 );
	} else {
		return;
	}
	const float perPixel = ( vkb.halfDrawing ? 2.0f : 1.0f ) / parms[3];	// the half resolution particle layer
	VK_SetVec4( u.prog[0], parms[0], parms[1] / parms[3], parms[2] / parms[3], perPixel );
}

// the game's own spark particles (bullet impacts, the sparks of
// effects that the GPU sparks don't replace) are drawn as plain additive stages at brightness 1 or less, so they
// never reach the bloom. The user wants them as bright as the embers (2026-12-21) with their shape unchanged:
// additive particle stages whose material is a spark get their colour scaled into HDR. Only the stage colour
// changes, so the cost is nothing.
static idCVar r_vkSparkParticleIntensity( "r_vkSparkParticleIntensity", "9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the game's spark particles (1 = original; above 1 they reach the bloom)" );

/*
====================
VK_IsSparkParticleStage
====================
*/
static bool VK_IsSparkParticleStage( const drawSurf_t *surf, const shaderStage_t *pStage, int blendBits ) {
	if ( blendBits != ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) && blendBits != ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE ) ) {
		return false;
	}
	// the render snapshot's model (r_renderThread: the entityDef may be gone)
	if ( !surf->space || !dynamic_cast<const idRenderModelPrt *>( surf->space->hModel ) ) {
		return false;
	}
	return idStr::FindText( surf->material->GetName(), "spark", false ) >= 0;
}

// see vk_halfres.cpp
idCVar r_vkHalfResParticles( "r_vkHalfResParticles", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"draw large smoke, steam and fire particles with a quarter of the pixels, 0 = all particles at full resolution" );
idCVar r_vkHalfResParticlesSize( "r_vkHalfResParticlesSize", "48", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"r_vkHalfResParticles: smallest width of a particle on the screen in pixels, smaller ones stay at full resolution", 0.0f, 4096.0f );
idCVar r_vkHalfResParticlesLayers( "r_vkHalfResParticlesLayers", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"r_vkHalfResParticles: particles that cover their part of the screen fewer times than this stay at full resolution, "
	"because putting the layer over the picture would cost more than it saves", 0.0f, 1000.0f );

// a view that keeps switching between the layer and other surfaces would pay more for the switches than it saves
static const int VK_HALFRES_MAX_COMPOSITES = 6;

/*
====================
VK_HalfResFlush

	The layer goes over the picture
====================
*/
static void VK_HalfResFlush( void ) {
	if ( !vkb.halfUsed ) {
		return;
	}
	vkb.halfUsed = false;
	vkb.halfComposites++;
	VK_HalfRes_Composite( VK_FrameList(), vkb.halfRect, vkb.view->projectionMatrix );
}

/*
====================
VK_HalfResMaterial
====================
*/
static bool VK_HalfResMaterial( const idMaterial *material ) {
	return !material->TestMaterialFlag( MF_POLYGONOFFSET ) && material->GetSort() < SS_POST_PROCESS;
}

/*
====================
VK_HalfResStage

	Whether the layer can hold it. VK_SetSoftParticle fades just these three blends, and only a faded stage hides behind
	the scene
====================
*/
static bool VK_HalfResStage( const shaderStage_t *stage ) {
	const int bits = stage->drawStateBits;
	const int src = bits & GLS_SRCBLEND_BITS, dst = bits & GLS_DSTBLEND_BITS;
	return !stage->newStage && stage->privatePolygonOffset == 0.0f && !( bits & ( GLS_REDMASK | GLS_GREENMASK | GLS_BLUEMASK ) )
		&& ( ( src == GLS_SRCBLEND_SRC_ALPHA && dst == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA )
			|| ( src == GLS_SRCBLEND_ONE && dst == GLS_DSTBLEND_ONE ) || ( src == GLS_SRCBLEND_SRC_ALPHA && dst == GLS_DSTBLEND_ONE ) );
}

/*
====================
VK_HalfResSurface

	Whether a surface can go into the layer: soft particles (the layer has no depth test, their shader does it), large
	enough on screen that the picture on them is magnified, with stages that add or cover.
====================
*/
static bool VK_HalfResSurface( const drawSurf_t *surf, nvrhi::Rect &rect ) {
	if ( !vkb.is3D || !vkb.lit || vkb.halfState < 0 || !r_vkHalfResParticles.GetBool() || !r_vkSoftParticles.GetBool()
		|| !( surf->dsFlags & DSF_SOFT_PARTICLE ) || surf->particle_radius <= 0.0f || surf->space->weaponDepthHack
		|| vkb.halfComposites >= VK_HALFRES_MAX_COMPOSITES || !surf->geo || !VK_ScissorRect( surf->scissorRect, rect ) ) {
		return false;
	}
	const float viewWidth = vkb.viewport.maxX - vkb.viewport.minX, viewHeight = vkb.viewport.maxY - vkb.viewport.minY;
	if ( (float)( rect.maxX - rect.minX ) * ( rect.maxY - rect.minY ) < 0.01f * viewWidth * viewHeight ) {
		return false;
	}
	// the softening radius is 0.8 of half a particle's width (Model_prt.cpp)
	const idVec3 center = surf->geo->bounds.GetCenter();
	const float *mv = surf->space->modelViewMatrix;
	const float distance = Max( 1.0f, -( center.x * mv[2] + center.y * mv[6] + center.z * mv[10] + mv[14] ) );
	const float width = surf->particle_radius * 2.5f * vkb.view->projectionMatrix[0] * 0.5f * viewWidth / distance;
	if ( width < r_vkHalfResParticlesSize.GetFloat() ) {
		return false;
	}
	// two triangles per particle. A layer that is in use already is put over the picture anyway.
	const float layers = ( surf->geo->numIndexes / 6 ) * width * width / Max( 1.0f, (float)( rect.maxX - rect.minX ) * ( rect.maxY - rect.minY ) );
	if ( !vkb.halfUsed && layers < r_vkHalfResParticlesLayers.GetFloat() ) {
		return false;
	}
	const idMaterial *shader = surf->material;
	if ( !VK_HalfResMaterial( shader ) ) {
		return false;
	}
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = shader->GetStage( i );
		if ( surf->shaderRegisters[ stage->conditionRegister ] != 0 && stage->lighting == SL_AMBIENT && !VK_HalfResStage( stage ) ) {
			return false;
		}
	}
	// the first one of the view makes the layer's depth
	if ( vkb.halfState == 0 ) {
		vkb.halfState = -1;
		const nvrhi::Rect view( (int)vkb.viewport.minX, (int)vkb.viewport.maxX, (int)vkb.viewport.minY, (int)vkb.viewport.maxY );
		if ( VK_SceneDepthSlot() >= 0 && VK_HalfRes_BeginView( VK_FrameList(), vkb.sceneDepthCopy, view ) ) {
			vkb.halfDepthSlot = VK_GLEmu_ExternalSlot( 2, VK_HalfRes_Depth() );
			vkb.halfState = vkb.halfDepthSlot >= 0 ? 1 : -1;
		}
	}
	return vkb.halfState == 1;
}

/*
====================
VK_HalfResChoose

	Decides where the surface is drawn; keeps the order of everything that overlaps
====================
*/
static void VK_HalfResChoose( const drawSurf_t *surf ) {
	vkb.halfDrawing = false;
	nvrhi::Rect rect;
	if ( VK_HalfResSurface( surf, rect ) ) {
		if ( !vkb.halfUsed ) {
			VK_HalfRes_Clear( VK_FrameList() );
			vkb.halfRect = rect;
			vkb.halfUsed = true;
		} else {
			vkb.halfRect.minX = Min( vkb.halfRect.minX, rect.minX );
			vkb.halfRect.minY = Min( vkb.halfRect.minY, rect.minY );
			vkb.halfRect.maxX = Max( vkb.halfRect.maxX, rect.maxX );
			vkb.halfRect.maxY = Max( vkb.halfRect.maxY, rect.maxY );
		}
		vkb.halfDrawing = true;
		return;
	}
	if ( vkb.halfUsed && ( surf->material->HasAmbient() || surf->material->Coverage() == MC_TRANSLUCENT ) && VK_ScissorRect( surf->scissorRect, rect )
		&& rect.minX < vkb.halfRect.maxX && rect.maxX > vkb.halfRect.minX && rect.minY < vkb.halfRect.maxY && rect.maxY > vkb.halfRect.minY ) {
		VK_HalfResFlush();
	}
}

extern idCVar r_vkPTGlowBright;		// vk_pathtracer.cpp

/*
====================
VK_SetGlowBright

	The screens and signs of a path traced view that are GUIs (r_vkPTGlowBright): the forward passes draw them over the lit
	image, where pt_compose.comp can't make them brighter. Not the one on a weapon, and not a stage that multiplies or covers
	what is below it.
====================
*/
static void VK_SetGlowBright( const drawSurf_t *surf, int blendBits, vkStageUniforms_t &u ) {
	// only idGuiModel::EmitSurface() makes a space without an entity in a 3D view
	if ( !vkb.is3D || !vkb.lit || surf->space->entityDef || surf->space == &vkb.view->worldSpace || surf->space->weaponDepthHack ) {
		return;
	}
	const int src = blendBits & GLS_SRCBLEND_BITS, dst = blendBits & GLS_DSTBLEND_BITS;
	if ( ( src != GLS_SRCBLEND_ONE && src != GLS_SRCBLEND_SRC_ALPHA ) || dst == GLS_DSTBLEND_SRC_COLOR || !VK_PT_Wanted() || !VK_GI_Active() ) {
		return;
	}
	u.alphaTest[2] = idMath::Sqrt( Max( r_vkPTGlowBright.GetFloat(), 1.0f ) );	// this target has display values, the path tracer's is linear
}

/*
====================
VK_RenderShaderPasses

	RB_STD_T_RenderShaderPasses(): the ambient stages of a surface
====================
*/
static void VK_RenderShaderPasses( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const idCrashNote crashNote( CRASH_NOTE_MATERIAL, shader->GetName() );
	// before the test for ambient stages: a lit see-through surface needs none
	if ( vkb.is3D && vkb.lit && !vkb.halfDrawing ) {
		VK_Glass_DrawLitSurface( surf );
	}
	// before the test for ambient stages, which most framed pictures don't have
	const int glassStage = vkb.is3D && vkb.lit && r_vkGlassReflections.GetBool() && R_IsReflectiveGlass( surf ) ? R_GlassReflectStage( shader ) : GLASS_NONE;
	if ( glassStage == GLASS_ADD_STAGE && !shader->HasAmbient() && !shader->IsPortalSky() ) {
		VK_Glass_Draw( surf, NULL, shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f, false );
		return;
	}
	if ( !shader->HasAmbient() || shader->IsPortalSky() ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	const float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;

	vkStageUniforms_t base;
	VK_SetupSurfaceUniforms( surf, base );

	// a window is drawn whole, with what is behind it, in place of its reflection
	const bool window = glassStage != GLASS_NONE && R_IsWindowGlass( surf ) && VK_Glass_WindowReady( surf );
	bool windowDrawn = false;

	for ( int stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( regs[ pStage->conditionRegister ] == 0 ) {
			continue;
		}
		if ( pStage->lighting != SL_AMBIENT ) {
			continue;
		}
		const int blendBits = pStage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
		// ( GL_ZERO, GL_ONE ) stages are only used for some alpha masks
		if ( blendBits == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE ) ) {
			continue;
		}
		// ARB program stages: the stock heat haze programs have a replacement, the others are
		// left out (the material evaluation of the new pipeline draws the lit surfaces)
		// the window's own refraction takes the place of the heat haze
		if ( window && pStage->newStage ) {
			continue;
		}
		if ( window && stage == glassStage ) {
			windowDrawn = VK_Glass_Draw( surf, pStage, polygonOffset, true );
			if ( windowDrawn ) {
				continue;
			}
		}
		if ( pStage->newStage ) {
			VK_DrawHeatHaze( surf, pStage );
			continue;
		}
		// the material pass took this stage as the surface's
		// emissive, which the lit image already holds
		if ( vkb.lit && stage == VK_Scene_EmissiveStage( surf ) ) {
			continue;
		}

		float color[4];
		for ( int i = 0; i < 4; i++ ) {
			color[i] = regs[ pStage->color.registers[i] ];
		}
		// skip the entire stage if an add would be black, or a blend completely transparent
		if ( blendBits == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) && color[0] <= 0 && color[1] <= 0 && color[2] <= 0 ) {
			continue;
		}
		if ( blendBits == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) && color[3] <= 0 ) {
			continue;
		}

		if ( vkb.is3D && VK_IsSparkParticleStage( surf, pStage, blendBits ) ) {
			const float intensity = Max( 0.0f, r_vkSparkParticleIntensity.GetFloat() );
			color[0] *= intensity;
			color[1] *= intensity;
			color[2] *= intensity;
		}

		// the traced reflection replaces the static cube map
		if ( stage == glassStage && VK_Glass_Draw( surf, pStage, polygonOffset, false ) ) {
			continue;
		}

		vkStageUniforms_t u = base;
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, u, &needSkyCoords );
		VK_SetVertexColor( pStage->vertexColor, color, u );
		VK_SetAlphaTest( pStage->drawStateBits, u );
		// soft edges and the light of the particle's place
		VK_SetSoftParticle( surf, pStage, u );
		VK_SetParticleLight( surf, pStage, u );
		VK_SetBehindGas( blendBits, u );
		VK_SetGlowBright( surf, blendBits, u );

		const float offset = pStage->privatePolygonOffset != 0.0f ? pStage->privatePolygonOffset : polygonOffset;
		VK_DrawSurface( surf, u, pStage->drawStateBits, offset, needSkyCoords );
	}
	// glass that has no reflection stage of its own
	if ( glassStage == GLASS_ADD_STAGE || ( window && !windowDrawn ) ) {
		VK_Glass_Draw( surf, NULL, polygonOffset, window );
	}
}

/*
====================
VK_DrawShaderPasses

	RB_STD_DrawShaderPasses()
====================
*/
static int VK_DrawShaderPasses( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	if ( numDrawSurfs <= 0 ) {
		return 0;
	}
	if ( vkb.is3D && r_skipAmbient.GetBool() ) {
		return numDrawSurfs;
	}
	bool copied = false;
	if ( drawSurfs[0]->material->GetSort() >= SS_POST_PROCESS ) {
		if ( r_skipPostProcess.GetBool() ) {
			return 0;
		}
		if ( vkb.is3D ) {
			const idScreenRect &vp = vkb.view->viewport;
			// with the post chain only the render resolution
			// corner of the view's area holds the scene (heat haze maps its pixels with the same size)
			int w = vp.x2 - vp.x1 + 1, h = vp.y2 - vp.y1 + 1;
			if ( VK_Post_Active() ) {
				int scene[4];
				VK_Post_SceneRect( scene );
				w = scene[2];
				h = scene[3];
			}
			globalImages->currentRenderImage->CopyFramebuffer( vp.x1, vp.y1, w, h, true );
		}
		backEnd.currentRenderCopied = true;
		copied = true;
	}

	int i;
	for ( i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( surf->material->SuppressInSubview() ) {
			continue;
		}
		if ( vkb.view->isXraySubview && surf->space->entityDef ) {
			// render snapshot, the entityDef may be gone (r_renderThread)
			if ( surf->space->xrayIndex != 2 ) {
				continue;
			}
		}
		if ( !copied && surf->material->GetSort() >= SS_POST_PROCESS && !backEnd.currentRenderCopied ) {
			break;
		}
		// VK_DrawPortalSky drew the sky picture there
		if ( vkb.is3D && VK_PortalSkyReplaces( surf ) ) {
			continue;
		}
		if ( vkb.is3D ) {
			VK_HalfResChoose( surf );
			if ( VK_Sky_View() && R_IsMarsSky( surf->material ) ) {
				continue;	// VK_DrawMarsSky
			}
		}
		VK_RenderShaderPasses( surf );
		vkb.halfDrawing = false;
	}
	if ( vkb.is3D ) {
		VK_HalfResFlush();
	}
	return i;
}

/*
================================================================================================

	Preparing the pipelines of a level

================================================================================================
*/

/*
====================
VK_PrepareMaterial

	What the functions above ask for when they draw the material, in this winding and vertex format. The conditions of
	its stages can change at any time, so all stages count.
====================
*/
static void VK_PrepareMaterial( const idMaterial *material, bool mirror, bool packed ) {
	const nvrhi::RasterCullMode cull = VK_CullMode( material->GetCullType(), mirror );
	const float polygonOffset = material->TestMaterialFlag( MF_POLYGONOFFSET ) ? material->GetPolygonOffset() : 0.0f;
	const int materialBias = VK_Backend_DepthBiasIndex( polygonOffset );

	// VK_FillDepth, VK_DrawDiffusePreview
	if ( material->Coverage() != MC_TRANSLUCENT ) {
		VK_StagePipeline( GLS_DEPTHFUNC_LESS, cull, true, materialBias, VK_PROGRAM_STAGE, packed );
		VK_StagePipeline( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL, cull, true, materialBias, VK_PROGRAM_STAGE, packed );
	}
	if ( material->GetSort() == SS_SUBVIEW ) {
		VK_StagePipeline( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO | GLS_DEPTHFUNC_LESS, cull, true, materialBias, VK_PROGRAM_STAGE, packed );
		VK_StagePipeline( GLS_DEPTHMASK, cull, true, materialBias, VK_PROGRAM_STAGE, packed );	// VK_DrawSubviewCopies
	}
	if ( material->GetSort() == SS_PORTAL_SKY ) {
		VK_StagePipeline( 0, cull, true, 0, VK_PROGRAM_STAGE, packed );
	}
	if ( R_IsMarsSky( material ) ) {
		VK_StagePipeline( VK_MARS_SKY_STATE, cull, true, 0, VK_PROGRAM_SKY, packed );
	}
	VK_Glass_PrepareMaterial( material, cull, packed );
	VK_Forward_PrepareMaterial( material, cull, materialBias, packed );

	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		const int bias = stage->privatePolygonOffset != 0.0f ? VK_Backend_DepthBiasIndex( stage->privatePolygonOffset ) : materialBias;
		if ( material->Coverage() == MC_PERFORATED && stage->hasAlphaTest ) {
			VK_StagePipeline( GLS_DEPTHFUNC_LESS, cull, true, bias, VK_PROGRAM_STAGE, packed );
		}
		if ( stage->lighting != SL_AMBIENT ) {
			continue;		// the visibility buffer draws these
		}
		if ( stage->newStage ) {
			const int program = VK_NewStageProgram( stage->newStage );
			if ( program >= 0 ) {
				VK_StagePipeline( stage->drawStateBits, cull, true, materialBias, program, packed );
			}
			continue;
		}
		VK_StagePipeline( stage->drawStateBits, cull, true, bias, VK_PROGRAM_STAGE, packed );
		// particles are made anew in every frame, and so are GUIs, which have no depth
		if ( !packed && VK_HalfResMaterial( material ) && VK_HalfResStage( stage ) ) {
			VK_StagePipeline( stage->drawStateBits, cull, true, 0, VK_PROGRAM_STAGE, false, true );
		}
		if ( !packed && !mirror ) {
			VK_StagePipeline( stage->drawStateBits | GLS_DEPTHMASK, cull, false, bias );
		}
	}
}

/*
====================
VK_PrepareLightVolume

	Fog and blend lights are drawn over whatever surfaces they reach
====================
*/
static void VK_PrepareLightVolume( const idMaterial *lightShader, bool packed ) {
	const nvrhi::RasterCullMode culls[3] = { nvrhi::RasterCullMode::Front, nvrhi::RasterCullMode::Back, nvrhi::RasterCullMode::None };
	for ( int c = 0; c < 3; c++ ) {
		if ( lightShader->IsFogLight() ) {
			VK_StagePipeline( VK_FOG_STATE | GLS_DEPTHFUNC_EQUAL, culls[c], true, 0, VK_PROGRAM_LIGHT_VOLUME, packed );
			if ( !packed && culls[c] != nvrhi::RasterCullMode::None ) {
				VK_StagePipeline( VK_FOG_STATE, culls[c], true, 0, VK_PROGRAM_LIGHT_VOLUME );	// the volume's back faces
			}
			continue;
		}
		for ( int i = 0; i < lightShader->GetNumStages(); i++ ) {
			VK_StagePipeline( GLS_DEPTHMASK | lightShader->GetStage( i )->drawStateBits | GLS_DEPTHFUNC_EQUAL, culls[c], true, 0,
				VK_PROGRAM_LIGHT_VOLUME, packed );
		}
	}
}

/*
====================
VK_PrepareMaterials
====================
*/
int VK_PrepareMaterials( void ) {
	VK_BeginPipelines();
	VK_StagePipeline( VK_GLOW_STATE, nvrhi::RasterCullMode::None, true, 0 );
	const int numMaterials = declManager->GetNumDecls( DECL_MATERIAL );
	for ( int i = 0; i < numMaterials; i++ ) {
		// only what is parsed; DeclByIndex( ..., false ) doesn't parse the rest
		const idMaterial *material = static_cast<const idMaterial *>( declManager->DeclByIndex( DECL_MATERIAL, i, false ) );
		if ( !material || material->GetState() != DS_PARSED || !material->IsDrawn() ) {
			continue;
		}
		// once for vertexes of the frame, once for those of the scene pools
		for ( int packed = 0; packed < ( vkb.packedInput ? 2 : 1 ); packed++ ) {
			if ( material->IsFogLight() || material->IsBlendLight() ) {
				VK_PrepareLightVolume( material, packed != 0 );
				continue;
			}
			VK_PrepareMaterial( material, false, packed != 0 );
			VK_PrepareMaterial( material, true, packed != 0 );
		}
	}
	return VK_EndPipelines();
}

/*
====================
VK_EndLevelLoad
====================
*/
void VK_EndLevelLoad( void ) {
	if ( !vkr.active ) {
		return;
	}
	vkr.levelReady = false;
	const double start = Sys_MillisecondsPrecise();
	const int made = VK_PrepareMaterials();
	const double saving = Sys_MillisecondsPrecise();
	VK_SavePipelineCache();
	common->Printf( "Vulkan: %d shaders prepared for the level in %.0f ms, saved in %.0f\n", made, saving - start, Sys_MillisecondsPrecise() - saving );
	VK_Relief_EndLevelLoad();
	VK_FlushMessages();
	vkr.levelReady = true;
}

/*
====================
VK_DrawView
====================
*/
static void VK_DrawView( const viewDef_t *view ) {
	backEnd.viewDef = view;
	backEnd.currentRenderCopied = false;
	vkb.view = view;
	vkb.is3D = ( view->viewEntitys != NULL );
	vkb.lit = false;
	vkb.sceneDepthCopied = false;
	vkb.halfState = 0;
	vkb.halfDrawing = false;
	vkb.halfUsed = false;
	vkb.halfComposites = 0;
	// the first main 3D view of the frame keeps the history the
	// next frame reads (last frame's visibility, transforms, VRCS image); subviews (mirrors, cameras, drawn
	// before it) and GUI 3D views (drawn after it) render through the same passes without touching it
	vkb.historyView = vkb.is3D && !view->isSubview && ( vkb.historyViewSerial != vkr.frameSerial || view->isSecondEye )
		&& !( view->renderView.q4.viewFlags & Q4VIEW_PORTAL_SKY );	// the sky camera comes first
	if ( vkb.historyView ) {
		// the eyes take turns: each one goes on from what the other left, a few pixels beside it
		vkr.historySerial += vkb.historyViewSerial + 1 >= vkr.frameSerial ? 1 : 2;
		vkb.historyViewSerial = vkr.frameSerial;
	}

	// skip render bypasses everything that has models, assuming them to be 3D views
	if ( r_skipRender.GetBool() && vkb.is3D ) {
		return;
	}

	const idScreenRect &vp = view->viewport;
	const nvrhi::Rect rect = VK_GLRectToTopDown( vp.x1, vp.y1, vp.x2 + 1 - vp.x1, vp.y2 + 1 - vp.y1, vkr.height );
	vkb.viewport = nvrhi::Viewport( (float)rect.minX, (float)rect.maxX, (float)rect.minY, (float)rect.maxY, 0.0f, 1.0f );

	if ( vkb.is3D ) {
		// RB_BeginDrawingView(): depth and the stencil value 128 for the views with models
		VK_FrameList()->clearDepthStencilTexture( vkr.backDepth, nvrhi::AllSubresources, true, 1.0f, true, 128 );
	}

	drawSurf_t **drawSurfs = view->drawSurfs;
	const int numDrawSurfs = view->numDrawSurfs;
	if ( numDrawSurfs <= 0 ) {
		return;
	}

	// the main view goes through the temporal upscaler and the
	// post chain: it is drawn at render resolution into the bottom left corner of its area, with the jitter
	// in its projection (set here, before any pass reads the matrix)
	if ( vkb.is3D && VK_Post_BeginView( view, vkb.historyView ) ) {
		int scene[4];
		VK_Post_SceneRect( scene );
		vkb.viewport = nvrhi::Viewport( (float)scene[0], (float)( scene[0] + scene[2] ), (float)scene[1], (float)( scene[1] + scene[3] ), 0.0f, 1.0f );
	}

	if ( vkb.is3D ) {
		// everything up to VK_Graph_Execute runs on the graphics card without a draw call per surface;
		// the lit image is composited from the frame list below
		idStepWatch steps;
		const double relief = RenderStep_Ms( RENDERSTEP_RELIEF );
		VK_Graph_Begin();
		VK_Sky_BeginView( view );
		const int scenePass = VK_Scene_BuildView( view );
		steps.Step( RENDERSTEP_SCENE );
		RenderStep_Add( RENDERSTEP_SCENE, relief - RenderStep_Ms( RENDERSTEP_RELIEF ) );	// timed in there
		// two phase culling and the visibility buffer raster.
		VK_VisBuffer_AddPasses( view, scenePass );
		// compute materials, decals, G-buffer update.
		VK_Material_AddPasses( view );
		// the ray tracing world (BLAS builds, TLAS on async
		// compute), then light tiles, SSDO and deferred lighting with ray traced shadows.
		steps.Step( RENDERSTEP_LIGHTING );
		const int tlasPass = VK_RT_AddPasses( scenePass );
		steps.Step( RENDERSTEP_RAYTRACING );
		// particles bounce off the ray tracing world (once per frame, before any view draws them and before
		// the lighting gives each of them the light of its place)
		VK_Particles_AddPasses( tlasPass );
		VK_Lighting_AddPasses( view, tlasPass );
		steps.Step( RENDERSTEP_LIGHTING );
		VK_RayQueries_AddPasses( tlasPass );	// the frame's batch
		VK_Embers_AddPasses( view );	// embers of burning bodies
		VK_Sparks_AddPasses( view, tlasPass );	// GPU sparks
		VK_Arcs_AddPasses( view );
		VK_Gas_AddPasses( view );
		// for the next frames, this one's scene was built already
		if ( vkb.historyView && !view->isSecondEye ) {
			VK_Fluid_AddPasses();
		}
		steps.Step( RENDERSTEP_EFFECTS );
		VK_Graph_Execute();		// has steps of its own
		VK_RayQueries_AfterExecute();

		{
		idStepWatch composeSteps;
		const idVkDetailTimer composeTimer( "depth copy and lit image into the view" );
		// vkDumpSurfaces prints the main view's surfaces
		const bool dumpSurfaces = vkDumpSurfacesNextView && vkb.historyView;
		if ( dumpSurfaces ) {
			vkDumpSurfacesNextView = false;
			common->Printf( "---- vkDumpSurfaces: %d surfaces, view origin (%.1f %.1f %.1f) ----\n", numDrawSurfs,
				view->renderView.vieworg.x, view->renderView.vieworg.y, view->renderView.vieworg.z );
		}
		// the visibility buffer already found the depth of the solid surfaces. Rasterizing
		// all of them again at full detail took a fifth of the frame in a machine room of Alpha Labs 1 (software driver).
		// The black it also painted only shows without the lit image.
		const bool depthCopied = !dumpSurfaces && r_vkDepthReuse.GetBool() && VK_Lighting_CanComposite() && VK_VisBuffer_DepthToView( VK_FrameList() );
		for ( int i = 0; i < numDrawSurfs; i++ ) {
			if ( drawSurfs[i]->material->GetSort() >= SS_POST_PROCESS ) {
				break;
			}
			if ( depthCopied && VK_Scene_DepthInVisBuffer( i ) ) {
				continue;
			}
			vkb.lastDrawResult = VK_DRAW_SKIPPED;
			VK_FillDepth( drawSurfs[i] );
			if ( dumpSurfaces ) {
				VK_DumpSurface( i, drawSurfs[i], vkb.lastDrawResult );
			}
		}
		if ( dumpSurfaces ) {
			common->Printf( "---- end of vkDumpSurfaces ----\n" );
		}
		// the lit image replaces the unlit preview, which stays
		// for r_vkLighting 0 (or when the lighting pipelines are missing)
		vkb.lit = VK_Lighting_Composite( VK_FrameList() );
		if ( !vkb.lit && !r_skipInteractions.GetBool() ) {
			for ( int i = 0; i < numDrawSurfs; i++ ) {
				if ( drawSurfs[i]->material->GetSort() >= SS_POST_PROCESS ) {
					break;
				}
				VK_DrawDiffusePreview( drawSurfs[i] );
			}
		}
		// mirror pictures back over the composite
		VK_DrawSubviewCopies( drawSurfs, numDrawSurfs );
		VK_DrawPortalSky( drawSurfs, numDrawSurfs );
		VK_DrawMarsSky( drawSurfs, numDrawSurfs );
		if ( vkb.lit ) {
			VK_Gas_Composite( VK_FrameList() );
			VK_Temperature_Shimmer( VK_FrameList() );	// the smoke of a hot room shimmers with the room
		}
		// r_vkShowVisBuffer draws the IDs over the preview.
		VK_VisBuffer_DrawDebug( VK_FrameList() );
		// r_vkShowGBuffer draws the G-buffer over it.
		VK_Material_DrawDebug( VK_FrameList() );
		composeSteps.Step( RENDERSTEP_SURFACES );
		}	// composeTimer
		VK_Fsr_KeepSolidScene( VK_FrameList() );
		// lit translucent surfaces get their light interactions
		// before their ambient stages, as in the old renderer (forward, additive, ray traced shadows)
		if ( vkb.lit ) {
			const idVkDetailTimer timer( "lights on translucent surfaces" );
			VK_Forward_DrawTranslucentInteractions( view );
		}
	}

	idStepWatch surfaceSteps;
	VK_Glass_BeginView( view, vkb.lit );
	int processed;
	{
		const idVkDetailTimer timer( vkb.is3D ? "translucent surfaces: smoke, particles, glass" : "2D: HUD, menus" );
		processed = VK_DrawShaderPasses( drawSurfs, numDrawSurfs );
	}
	// the embers glow over the translucent surfaces
	if ( vkb.is3D ) {
		const idVkDetailTimer timer( "embers and sparks" );
		VK_Embers_Draw();
		VK_Sparks_Draw();
		VK_Arcs_Draw();
		VK_Gas_DrawEmbers();
	}
	// fog and blend lights over everything but the post
	// processing surfaces (RB_STD_DrawView order)
	if ( vkb.is3D ) {
		VK_Fsr_MaskTranslucent( VK_FrameList() );
		const idVkDetailTimer timer( "fog and blend lights" );
		VK_FogAllLights();
	}
	// the post processing stages read _currentRender
	if ( processed < numDrawSurfs ) {
		const idVkDetailTimer timer( "heat haze and other screen effects" );
		VK_DrawShaderPasses( drawSurfs + processed, numDrawSurfs - processed );
	}
	surfaceSteps.Step( RENDERSTEP_SURFACES );
	// temporal upscale, motion blur, exposure, bloom, tone map,
	// sharpening into the view's area (nothing when the view is not in the post chain)
	if ( vkb.is3D ) {
		const idVkDetailTimer timer( "upscale and post effects" );
		VK_Post_Resolve( VK_FrameList(), view, vkb.lit );
	}
	// keep a mirror's picture for its parent view
	if ( vkb.is3D ) {
		VK_SaveSubview( view );
		VK_SavePortalSky( view );
	}
	surfaceSteps.Step( RENDERSTEP_POST );
}

/*
================================================================================================

	Commands

================================================================================================
*/

/*
====================
VK_SetBuffer
====================
*/
static void VK_SetBuffer( const setBufferCommand_t *cmd ) {
	backEnd.frameCount = cmd->frameCount;
	VK_EnsureBackBuffer();

	// clear the screen for debugging, like RB_SetBuffer()
	if ( r_clear.GetFloat() || idStr::Length( r_clear.GetString() ) != 1 || r_lockSurfaces.GetBool() || r_singleArea.GetBool() || r_showOverDraw.GetBool() ) {
		float c[3];
		nvrhi::Color color( 0.4f, 0.0f, 0.25f, 1.0f );
		if ( sscanf( r_clear.GetString(), "%f %f %f", &c[0], &c[1], &c[2] ) == 3 ) {
			color = nvrhi::Color( c[0], c[1], c[2], 1.0f );
		} else if ( r_clear.GetInteger() == 2 ) {
			color = nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f );
		} else if ( r_showOverDraw.GetBool() ) {
			color = nvrhi::Color( 1.0f, 1.0f, 1.0f, 1.0f );
		}
		VK_FrameList()->clearTextureFloat( vkr.backColor, nvrhi::AllSubresources, color );
	}
}

/*
====================
RB_VK_ExecuteBackEndCommands
====================
*/
void RB_VK_ExecuteBackEndCommands( const emptyCommand_t *cmds ) {
	if ( cmds->commandId == RC_NOP && !cmds->next ) {
		return;
	}
	const int startTime = Sys_Milliseconds();
	const double preciseStart = Sys_MillisecondsPrecise();
	VK_TakeGpuWaitMs();
	const double displayWait = FrameTimes_Ms( FRAMETIME_DISPLAY );
	bool wholeFrame = false;

	VK_EnsureBackBuffer();
	// on the render thread the main thread did this before handing the
	// commands over (R_RenderThread_Prepass), the file system has no lock
	if ( !R_RenderThread_IsCurrent() ) {
		globalImages->CompleteBackgroundImageLoads();
	}

	for ( ; cmds; cmds = (const emptyCommand_t *)cmds->next ) {
		switch ( cmds->commandId ) {
			case RC_NOP:
				break;
			case RC_DRAW_VIEW:
				VK_DrawView( ( (const drawSurfsCommand_t *)cmds )->viewDef );
				break;
			case RC_SET_BUFFER:
				VK_SetBuffer( (const setBufferCommand_t *)cmds );
				break;
			case RC_SWAP_BUFFERS:
				// ImGui's draw data is drawn into the swapchain image by VK_Backend_Present()
				D3::ImGuiHooks::EndFrame();
				{	// the waits in it have lines of their own
					idStepWatch finish;
					const double waited = VK_GpuWaitMs() + FrameTimes_Ms( FRAMETIME_DISPLAY );
					VK_EndFrame();
					finish.Step( RENDERSTEP_FINISH );
					RenderStep_Add( RENDERSTEP_FINISH, waited - VK_GpuWaitMs() - FrameTimes_Ms( FRAMETIME_DISPLAY ) );
				}
				wholeFrame = true;
				vkb.draws = 0;
				break;
			case RC_COPY_RENDER: {
				const copyRenderCommand_t *copy = (const copyRenderCommand_t *)cmds;
				if ( !r_skipCopyTexture.GetBool() && copy->image ) {
					copy->image->CopyFramebuffer( copy->x, copy->y, copy->imageWidth, copy->imageHeight, false );
				}
				break;
			}
			default:
				common->Error( "RB_VK_ExecuteBackEndCommands: bad commandId" );
				break;
		}
	}
	backEnd.viewDef = NULL;
	backEnd.pc.msec = Sys_Milliseconds() - startTime;
	if ( wholeFrame ) {
		// vsync counted as recording before
		const double gpuWait = VK_TakeGpuWaitMs();
		const double recording = Sys_MillisecondsPrecise() - preciseStart - gpuWait - ( FrameTimes_Ms( FRAMETIME_DISPLAY ) - displayWait );
		FrameTimes_Add( FRAMETIME_GPUWAIT, gpuWait );
		FrameTimes_Add( FRAMETIME_BACKEND, recording );
		R_Stats_AddBackEnd( recording );
	}
	// print what the validation layer / NVRHI reported during the frame
	VK_FlushMessages();
}

/*
================================================================================================

	Copies and present

================================================================================================
*/

/*
====================
VK_BlitSet
====================
*/
static nvrhi::IBindingSet *VK_BlitSet( nvrhi::ITexture *texture ) {
	// the sets keep their textures alive, so they are dropped whenever the window framebuffer changes
	if ( vkb.blitSetsFor != vkr.backColor.Get() ) {
		vkb.blitSets.clear();
		vkb.blitSetsFor = vkr.backColor.Get();
	}
	auto it = vkb.blitSets.find( texture );
	if ( it != vkb.blitSets.end() ) {
		return it->second;
	}
	nvrhi::BindingSetDesc desc;
	desc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, texture ) );
	desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 32 ) );
	nvrhi::BindingSetHandle set = vkr.device->createBindingSet( desc, vkb.blitLayout );
	vkb.blitSets[texture] = set;
	return set;
}

/*
====================
VK_Backend_CopyToTexture
====================
*/
void VK_Backend_CopyToTexture( nvrhi::ITexture *dst, int dstLevel, int dstFace, int dstX, int dstY,
							   nvrhi::ITexture *src, int srcX, int srcY, int w, int h ) {
	if ( !dst || !src || w <= 0 || h <= 0 ) {
		return;
	}
	const nvrhi::TextureDesc &dstDesc = dst->getDesc();
	const nvrhi::TextureDesc &srcDesc = src->getDesc();

	// a framebuffer for the destination level / face, kept while it is used
	uint64_t key = (uint64_t)(uintptr_t)dst ^ ( (uint64_t)dstLevel << 56 ) ^ ( (uint64_t)dstFace << 60 );
	vkTargetFramebuffer_t &target = vkb.copyTargets[key];
	if ( !target.fb || target.fb->getDesc().colorAttachments[0].texture != dst ) {
		nvrhi::FramebufferDesc fbDesc;
		fbDesc.addColorAttachment( dst, nvrhi::TextureSubresourceSet( dstLevel, 1, dstFace, 1 ) );
		target.fb = vkr.device->createFramebuffer( fbDesc );
	}
	target.lastUsed = vkr.frameSerial;
	if ( !target.fb ) {
		return;
	}

	nvrhi::GraphicsPipelineHandle &pipeline = vkb.copyPipelines[(int)dstDesc.format];
	if ( !pipeline ) {
		pipeline = VK_CreateGraphicsPipeline( VK_FullscreenDesc( vkb.fullscreenVS, vkb.copyFS, vkb.blitLayout ), target.fb->getFramebufferInfo() );
		if ( !pipeline ) {
			return;
		}
	}

	const int levelW = Max( 1, (int)dstDesc.width >> dstLevel );
	const int levelH = Max( 1, (int)dstDesc.height >> dstLevel );
	// the destination keeps OpenGL's row order, its rows are not flipped (see vk_local.h)
	const nvrhi::Rect rect( dstX, Min( dstX + w, levelW ), dstY, Min( dstY + h, levelH ) );
	if ( rect.maxX <= rect.minX || rect.maxY <= rect.minY ) {
		return;
	}

	nvrhi::ICommandList *cmd = VK_FrameList();
	nvrhi::GraphicsState state;
	state.setPipeline( pipeline );
	state.setFramebuffer( target.fb );
	state.viewport.addViewport( nvrhi::Viewport( (float)levelW, (float)levelH ) );
	state.viewport.addScissorRect( rect );
	state.bindings.push_back( VK_BlitSet( src ) );
	cmd->setGraphicsState( state );

	int pc[8] = { dstX, dstY, srcX, srcY, (int)srcDesc.width, (int)srcDesc.height, 0, 0 };
	cmd->setPushConstants( pc, sizeof( pc ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );

}

/*
====================
VK_PresentHDR

	Everything is made when it is first needed: a normal monitor doesn't pay for it.
====================
*/
static bool VK_PresentHDR( nvrhi::ICommandList *cmd, nvrhi::IFramebuffer *fb ) {
	int view[4] = { 0, 0, 0, 0 };
	nvrhi::ITexture *toned = VK_Post_TonedView( view );
	if ( !toned ) {
		toned = vkr.backColor;
		view[2] = 0;
	}
	if ( !vkb.hdrFS ) {
		vkb.hdrFS = VK_CreateShader( "present_hdr.frag", nvrhi::ShaderType::Pixel );
		nvrhi::BindingLayoutDesc layout;
		layout.setVisibility( nvrhi::ShaderType::All );
		layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
		layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
		layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 64 ) );
		vkb.hdrLayout = vkr.device->createBindingLayout( layout );
	}
	if ( !vkb.hdrFS || !vkb.hdrLayout ) {
		return false;
	}
	if ( !vkb.hdrPipeline || vkb.hdrFormat != vkr.swapFormat ) {
		vkb.hdrPipeline = VK_CreateGraphicsPipeline( VK_FullscreenDesc( vkb.fullscreenVS, vkb.hdrFS, vkb.hdrLayout ), fb->getFramebufferInfo() );
		vkb.hdrFormat = vkr.swapFormat;
	}
	// the set keeps its textures alive, so their addresses can't be reused while it exists
	if ( !vkb.hdrSet || vkb.hdrSetFor[0] != vkr.backColor.Get() || vkb.hdrSetFor[1] != toned ) {
		nvrhi::BindingSetDesc set;
		set.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkr.backColor ) );
		set.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, toned ) );
		set.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 64 ) );
		vkb.hdrSet = vkr.device->createBindingSet( set, vkb.hdrLayout );
		vkb.hdrSetFor[0] = vkr.backColor;
		vkb.hdrSetFor[1] = toned;
	}
	if ( !vkb.hdrPipeline || !vkb.hdrSet ) {
		return false;
	}
	nvrhi::GraphicsState state;
	state.setPipeline( vkb.hdrPipeline );
	state.setFramebuffer( fb );
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.swapWidth, (float)vkr.swapHeight ) );
	state.bindings.push_back( vkb.hdrSet );
	cmd->setGraphicsState( state );
	struct {
		int		sourceSize[4];
		float	gamma[4];
		int		view[4];
		float	nits[4];
	} pc = {
		{ vkr.width, vkr.height, vkr.swapWidth, vkr.swapHeight },
		{ r_brightness.GetFloat(), 1.0f / ( r_gamma.GetFloat() > 0.1f ? r_gamma.GetFloat() : 1.0f ), cvarSystem->GetCVarFloat( "r_vkToneMapKnee" ), (float)vkr.hdrOutput },
		{ view[0], view[1], view[2], view[3] },
		{ r_vkHDRPaperWhite.GetFloat(), r_vkHDRPeak.GetFloat(), r_vkHDRTest.GetBool() ? 1.0f : 0.0f, 0.0f }
	};
	cmd->setPushConstants( &pc, sizeof( pc ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
	return true;
}

/*
====================
VK_Backend_Present
====================
*/
void VK_Backend_Present( nvrhi::ICommandList *cmd, int swapIndex ) {
	if ( swapIndex < 0 || swapIndex >= vkr.numSwapImages || !vkr.backColor ) {
		return;
	}
	nvrhi::IFramebuffer *fb = vkr.swapFramebuffers[swapIndex];

	if ( !vkr.hdrOutput || !VK_PresentHDR( cmd, fb ) ) {
	if ( !vkb.presentPipeline || vkb.presentFormat != vkr.swapFormat ) {
		vkb.presentPipeline = VK_CreateGraphicsPipeline( VK_FullscreenDesc( vkb.fullscreenVS, vkb.presentFS, vkb.blitLayout ), fb->getFramebufferInfo() );
		vkb.presentFormat = vkr.swapFormat;
		if ( !vkb.presentPipeline ) {
			return;
		}
	}

	nvrhi::GraphicsState state;
	state.setPipeline( vkb.presentPipeline );
	state.setFramebuffer( fb );
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.swapWidth, (float)vkr.swapHeight ) );
	state.bindings.push_back( VK_BlitSet( vkr.backColor ) );
	cmd->setGraphicsState( state );

	// r_brightness and r_gamma like r_gammaInShader (the old renderer's hardware gamma ramps don't exist here)
	struct {
		int		sourceSize[4];
		float	gamma[4];
	} pc;
	pc.sourceSize[0] = vkr.width;
	pc.sourceSize[1] = vkr.height;
	pc.sourceSize[2] = vkr.swapWidth;
	pc.sourceSize[3] = vkr.swapHeight;
	const float brightness = r_brightness.GetFloat();
	const float gamma = r_gamma.GetFloat() > 0.1f ? r_gamma.GetFloat() : 1.0f;
	pc.gamma[0] = pc.gamma[1] = pc.gamma[2] = brightness;
	pc.gamma[3] = 1.0f / gamma;
	cmd->setPushConstants( &pc, sizeof( pc ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
	}

	VK_ImGui_Draw( cmd, fb, vkr.swapWidth, vkr.swapHeight );

	// copy framebuffers of textures that weren't copied into for a while
	for ( auto it = vkb.copyTargets.begin(); it != vkb.copyTargets.end(); ) {
		if ( it->second.lastUsed + 8 < vkr.frameSerial ) {
			it = vkb.copyTargets.erase( it );
		} else {
			++it;
		}
	}
}

/*
================================================================================================

	Engine setup

================================================================================================
*/

/*
====================
VK_InitGLEmulation
====================
*/
void VK_InitGLEmulation( void ) {
	VK_GLEmu_InstallProcs();
}

/*
====================
VK_SetupGLConfig
====================
*/
void VK_SetupGLConfig( void ) {
	glConfig.vendor_string = (const char *)qglGetString( GL_VENDOR );
	glConfig.renderer_string = (const char *)qglGetString( GL_RENDERER );
	glConfig.version_string = (const char *)qglGetString( GL_VERSION );
	glConfig.extensions_string = (const char *)qglGetString( GL_EXTENSIONS );

	glConfig.maxTextureSize = 16384;
	glConfig.maxTextureUnits = 8;
	glConfig.maxTextureAnisotropy = vkr.maxAnisotropy;

	// what the GL texture emulation (vk_glemu.cpp) handles
	glConfig.textureCompressionAvailable = true;
	glConfig.bptcTextureCompressionAvailable = true;
	glConfig.anisotropicAvailable = vkr.maxAnisotropy > 1.0f;
	glConfig.textureLODBiasAvailable = true;
	glConfig.cubeMapAvailable = true;
	glConfig.sharedTexturePaletteAvailable = false;

	// the material parser asks for it ("fragmentPrograms")
	glConfig.ARBFragmentProgramAvailable = true;
}

