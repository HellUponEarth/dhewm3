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

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// Visibility buffer: two phase GPU-driven occlusion culling and the mesh shader raster. See
// "Visibility buffer" in vk_local.h for the pass order.
//
// Why a visibility buffer: the old renderer shades every surface once per light (and the clustered
// forward path once per pixel per surface drawn). Here geometry is rasterized once into depth and a
// 32 bit ID; materials and lighting later run once per pixel in compute, so their cost no longer grows
// with overdraw or triangle count.
//
// Why two phases: the occlusion test needs a depth buffer of this frame. What was visible last frame is
// almost always still visible, so it is drawn first without testing; its depth (as an HZB) then culls
// everything else, and whatever turned out visible is drawn in the second phase. Nothing visible is ever
// missing, even when the camera turns quickly; the cost is only less culling in that frame.
//
// Render targets are allocated at the window size and rendered in the top left area of the dynamic
// resolution size, so resolution changes never reallocate them.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Cheaper Camera Views
idCVar r_vkSubviewScissor( "r_vkSubviewScissor", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: draw and light only the part of a mirror's view that the mirror shows" );
// End of Code Modification - Cheaper Camera Views
idCVar r_vkMaxClusters( "r_vkMaxClusters", "1048576", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: clusters the visibility buffer can draw per frame and list (opaque, alpha tested); "
	"more are dropped", 65536, 16777215 );
idCVar r_vkShowVisBuffer( "r_vkShowVisBuffer", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Vulkan renderer: show the visibility buffer: 1 clusters, 2 triangles, 3 instances", 0, 3 );
idCVar r_vkOcclusionCulling( "r_vkOcclusionCulling", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: two phase HZB occlusion culling; 0 draws everything in the frustum (for comparisons)" );

const int VK_NUM_COUNTERS = 8;
const int VK_MAX_HZB_MIPS = 16;

typedef struct {
	uint32_t	phase;
	uint32_t	list;
	uint32_t	pad[2];
} vkPhaseParms_t;

typedef struct {
	int32_t		sourceSize[2];
	int32_t		destSize[2];
} vkHzbParms_t;

typedef struct {
	int32_t		viewport[4];
	uint32_t	mode;
	uint32_t	pad[3];
} vkVisDebugParms_t;

// Code Modification - Depth Reuse
typedef struct {
	int32_t		viewport[4];
	int32_t		renderSize[2];
	int32_t		pad[2];
} vkVisDepthParms_t;
// End of Code Modification - Depth Reuse

static struct {
	bool							initialized;

	// shaders and pipelines
	nvrhi::ShaderHandle				cullCS, argsCS, hzbCS;
	nvrhi::ShaderHandle				meshMS, meshPS, alphaMS, alphaPS;
	nvrhi::ShaderHandle				debugVS, debugPS;
	nvrhi::BindingLayoutHandle		cullLayout, argsLayout, meshLayout, hzbLayout, debugLayout;
	nvrhi::ComputePipelineHandle	cullPipeline, argsPipeline, hzbPipeline;
	nvrhi::MeshletPipelineHandle	meshPipeline, alphaPipeline;
	nvrhi::GraphicsPipelineHandle	debugPipeline;
	nvrhi::IFramebuffer *			debugPipelineFor;
	// Code Modification - Depth Reuse
	nvrhi::ShaderHandle				depthPS;
	nvrhi::BindingLayoutHandle		depthLayout;
	nvrhi::BindingSetHandle			depthSet;
	nvrhi::GraphicsPipelineHandle	depthPipeline;
	nvrhi::IFramebuffer *			depthPipelineFor;
	// End of Code Modification - Depth Reuse

	// resources
	nvrhi::BufferHandle				viewConstants;
	nvrhi::BufferHandle				counters;
	nvrhi::BufferHandle				args;
	nvrhi::BufferHandle				clusters;
	uint32_t						clusterCapacity;
	nvrhi::BufferHandle				visible[2];			// per persistent id, swapped every frame
	uint32_t						visibleCapacity;
	bool							clearVisible;		// requested: the visibility buffers were (re)created
	bool							recordClearVisible;	// this frame's setup pass clears them
	int								visibleCurrent;		// index of the visibility the next view reads
	int								recordVisible;		// index this frame's passes read (last frame's)
	nvrhi::BufferHandle				readback[VK_MAX_FRAMES];
	bool							readbackPending[VK_MAX_FRAMES];

	nvrhi::TextureHandle			ids;
	nvrhi::TextureHandle			depth;
	nvrhi::FramebufferHandle		framebuffer;
	nvrhi::TextureHandle			hzb;
	int								hzbMips;
	int								targetWidth, targetHeight;

	// binding sets, rebuilt when a buffer they use changed
	nvrhi::BindingSetHandle			cullSets[2];
	nvrhi::BindingSetHandle			argsSet, meshSet, debugSet;
	nvrhi::BindingSetHandle			hzbSets[VK_MAX_HZB_MIPS];
	const void *					setKey[16];

	// this view
	vkViewConstants_t				constants;
	float							prevViewProj[16];
	bool							havePrevViewProj;
	int								renderWidth, renderHeight;
	int								hzbWidth, hzbHeight, hzbLevels;
	nvrhi::Rect						scissor;			// Code Modification - Cheaper Camera Views: the part of the render size that is drawn
	int								viewportRect[4];	// of the last view, top down in the window framebuffer
	bool							haveView;
} vkv;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_LoadShader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

static nvrhi::BindingLayoutDesc VK_LayoutDesc( nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = visibility;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	return desc;
}

static nvrhi::BufferHandle VK_CreateBuffer( const char *name, uint64_t bytes, uint32_t stride, bool uav, nvrhi::ResourceStates state ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.debugName = name;
	desc.canHaveUAVs = uav;
	desc.canHaveRawViews = true;
	desc.initialState = state;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

void VK_VisBuffer_Init( void ) {
	memset( vkv.setKey, 0, sizeof( vkv.setKey ) );
	vkv.cullCS = VK_LoadShader( "cluster_cull.comp", nvrhi::ShaderType::Compute );
	vkv.argsCS = VK_LoadShader( "vis_args.comp", nvrhi::ShaderType::Compute );
	vkv.hzbCS = VK_LoadShader( "hzb_build.comp", nvrhi::ShaderType::Compute );
	vkv.meshMS = VK_LoadShader( "visbuffer.mesh", nvrhi::ShaderType::Mesh );
	vkv.meshPS = VK_LoadShader( "visbuffer.frag", nvrhi::ShaderType::Pixel );
	vkv.alphaMS = VK_LoadShader( "visbuffer_alpha.mesh", nvrhi::ShaderType::Mesh );
	vkv.alphaPS = VK_LoadShader( "visbuffer_alpha.frag", nvrhi::ShaderType::Pixel );
	vkv.debugVS = VK_LoadShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkv.debugPS = VK_LoadShader( "visdebug.frag", nvrhi::ShaderType::Pixel );
	vkv.depthPS = VK_LoadShader( "depth_from_visbuffer.frag", nvrhi::ShaderType::Pixel );	// Code Modification - Depth Reuse

	// culling: view, scene tables, last frame visibility, HZB; cluster lists, counters, next visibility
	nvrhi::BindingLayoutDesc cull = VK_LayoutDesc( nvrhi::ShaderType::Compute );
	cull.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 2 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 3 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 5 ) );	// Code Modification - Posed Clusters
	cull.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 4 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 2 ) );
	cull.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
	vkv.cullLayout = vkr.device->createBindingLayout( cull );

	nvrhi::BindingLayoutDesc args = VK_LayoutDesc( nvrhi::ShaderType::Compute );
	args.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	args.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	args.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );
	args.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
	vkv.argsLayout = vkr.device->createBindingLayout( args );

	// raster: everything a cluster is built from, plus the shared samplers of the alpha tested variant
	nvrhi::BindingLayoutDesc mesh = VK_LayoutDesc( nvrhi::ShaderType::All );
	mesh.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	for ( int i = 0; i <= 10; i++ ) {
		mesh.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	mesh.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	mesh.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
	vkv.meshLayout = vkr.device->createBindingLayout( mesh );

	nvrhi::BindingLayoutDesc hzb = VK_LayoutDesc( nvrhi::ShaderType::Compute );
	hzb.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	hzb.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	hzb.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkHzbParms_t ) ) );
	vkv.hzbLayout = vkr.device->createBindingLayout( hzb );

	nvrhi::BindingLayoutDesc debug = VK_LayoutDesc( nvrhi::ShaderType::All );
	debug.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	debug.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	debug.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 11 ) );
	debug.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkVisDebugParms_t ) ) );
	vkv.debugLayout = vkr.device->createBindingLayout( debug );

	// Code Modification - Depth Reuse
	nvrhi::BindingLayoutDesc depthCopy = VK_LayoutDesc( nvrhi::ShaderType::All );
	depthCopy.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	depthCopy.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	depthCopy.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 11 ) );
	depthCopy.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 12 ) );
	depthCopy.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkVisDepthParms_t ) ) );
	vkv.depthLayout = vkr.device->createBindingLayout( depthCopy );
	// End of Code Modification - Depth Reuse

	if ( vkv.cullCS ) {
		vkv.cullPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkv.cullCS ).addBindingLayout( vkv.cullLayout ) );
	}
	if ( vkv.argsCS ) {
		vkv.argsPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkv.argsCS ).addBindingLayout( vkv.argsLayout ) );
	}
	if ( vkv.hzbCS ) {
		vkv.hzbPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkv.hzbCS ).addBindingLayout( vkv.hzbLayout ) );
	}

	{
		nvrhi::BufferDesc desc;
		desc.byteSize = sizeof( vkViewConstants_t );
		desc.isConstantBuffer = true;
		desc.debugName = "vis view constants";
		desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
		desc.keepInitialState = true;
		vkv.viewConstants = vkr.device->createBuffer( desc );
	}
	vkv.counters = VK_CreateBuffer( "vis counters", VK_NUM_COUNTERS * sizeof( uint32_t ), sizeof( uint32_t ), true, nvrhi::ResourceStates::ShaderResource );
	{
		nvrhi::BufferDesc desc;
		desc.byteSize = 4 * 3 * sizeof( uint32_t );
		desc.structStride = sizeof( uint32_t );
		desc.canHaveUAVs = true;
		desc.isDrawIndirectArgs = true;
		desc.debugName = "vis mesh dispatch args";
		desc.initialState = nvrhi::ResourceStates::IndirectArgument;
		desc.keepInitialState = true;
		vkv.args = vkr.device->createBuffer( desc );
	}
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = VK_NUM_COUNTERS * sizeof( uint32_t );
		desc.cpuAccess = nvrhi::CpuAccessMode::Read;
		desc.debugName = "vis counters readback";
		desc.initialState = nvrhi::ResourceStates::CopyDest;
		desc.keepInitialState = true;
		vkv.readback[i] = vkr.device->createBuffer( desc );
		vkv.readbackPending[i] = false;
	}
	vkv.clusterCapacity = 0;
	vkv.visibleCapacity = 0;
	vkv.visibleCurrent = 0;
	vkv.targetWidth = vkv.targetHeight = 0;
	vkv.havePrevViewProj = false;
	vkv.haveView = false;
	vkv.debugPipelineFor = NULL;
	vkv.depthPipelineFor = NULL;	// Code Modification - Depth Reuse
	vkv.initialized = vkv.cullPipeline && vkv.argsPipeline && vkv.hzbPipeline && vkv.meshMS && vkv.meshPS && vkv.alphaMS && vkv.alphaPS;
	if ( !vkv.initialized ) {
		common->Warning( "Vulkan: the visibility buffer pipelines couldn't be created" );
	}
}

void VK_VisBuffer_Shutdown( void ) {
	vkv.initialized = false;
	vkv.cullSets[0] = vkv.cullSets[1] = nullptr;
	vkv.argsSet = vkv.meshSet = vkv.debugSet = nullptr;
	for ( int i = 0; i < VK_MAX_HZB_MIPS; i++ ) {
		vkv.hzbSets[i] = nullptr;
	}
	vkv.meshPipeline = vkv.alphaPipeline = nullptr;
	vkv.debugPipeline = nullptr;
	// Code Modification - Depth Reuse
	vkv.depthPS = nullptr;
	vkv.depthLayout = nullptr;
	vkv.depthSet = nullptr;
	vkv.depthPipeline = nullptr;
	// End of Code Modification - Depth Reuse
	vkv.cullPipeline = vkv.argsPipeline = vkv.hzbPipeline = nullptr;
	vkv.cullLayout = vkv.argsLayout = vkv.meshLayout = vkv.hzbLayout = vkv.debugLayout = nullptr;
	vkv.cullCS = vkv.argsCS = vkv.hzbCS = vkv.meshMS = vkv.meshPS = vkv.alphaMS = vkv.alphaPS = vkv.debugVS = vkv.debugPS = nullptr;
	vkv.viewConstants = vkv.counters = vkv.args = vkv.clusters = nullptr;
	vkv.visible[0] = vkv.visible[1] = nullptr;
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkv.readback[i] = nullptr;
	}
	vkv.framebuffer = nullptr;
	vkv.ids = vkv.depth = vkv.hzb = nullptr;
	memset( vkv.setKey, 0, sizeof( vkv.setKey ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

// render targets at the window size (dynamic resolution renders into the top left part)
static void VK_EnsureTargets( void ) {
	if ( vkv.ids && vkv.targetWidth == vkr.width && vkv.targetHeight == vkr.height ) {
		return;
	}
	vkv.targetWidth = vkr.width;
	vkv.targetHeight = vkr.height;

	nvrhi::TextureDesc ids;
	ids.width = vkr.width;
	ids.height = vkr.height;
	ids.format = nvrhi::Format::R32_UINT;
	ids.isRenderTarget = true;
	ids.debugName = "visibility buffer";
	ids.initialState = nvrhi::ResourceStates::ShaderResource;
	ids.keepInitialState = true;
	ids.setClearValue( nvrhi::Color( (float)0xffffffffu ) );
	vkv.ids = vkr.device->createTexture( ids );

	nvrhi::TextureDesc depth;
	depth.width = vkr.width;
	depth.height = vkr.height;
	depth.format = nvrhi::Format::D32;
	depth.isRenderTarget = true;
	depth.debugName = "visibility buffer depth";
	depth.initialState = nvrhi::ResourceStates::ShaderResource;
	depth.keepInitialState = true;
	depth.setClearValue( nvrhi::Color( 1.0f ) );
	vkv.depth = vkr.device->createTexture( depth );

	vkv.framebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkv.ids ).setDepthAttachment( vkv.depth ) );

	// HZB mip 0 covers 2x2 pixels
	int w = Max( 1, ( vkr.width + 1 ) / 2 ), h = Max( 1, ( vkr.height + 1 ) / 2 );
	int mips = 1;
	while ( ( ( w >> mips ) > 0 || ( h >> mips ) > 0 ) && mips < VK_MAX_HZB_MIPS ) {
		mips++;
	}
	nvrhi::TextureDesc hzb;
	hzb.width = w;
	hzb.height = h;
	hzb.mipLevels = mips;
	hzb.format = nvrhi::Format::R32_FLOAT;
	hzb.isUAV = true;
	hzb.debugName = "HZB";
	hzb.initialState = nvrhi::ResourceStates::ShaderResource;
	hzb.keepInitialState = true;
	vkv.hzb = vkr.device->createTexture( hzb );
	vkv.hzbMips = mips;

	// the pipelines depend on the framebuffer's formats only, which never change
	if ( !vkv.meshPipeline ) {
		nvrhi::RenderState rs;
		rs.depthStencilState.setDepthTestEnable( true ).setDepthWriteEnable( true ).setDepthFunc( nvrhi::ComparisonFunc::Less ).setStencilEnable( false );
		rs.rasterState.setCullNone();		// the mesh shader culls, with each material's cull type
		rs.rasterState.setFrontCounterClockwise( true );
		rs.rasterState.setDepthClipEnable( true );
		nvrhi::MeshletPipelineDesc desc;
		desc.setMeshShader( vkv.meshMS ).setFragmentShader( vkv.meshPS ).setRenderState( rs );
		desc.addBindingLayout( vkv.meshLayout ).addBindingLayout( VK_BindlessLayout() );
		vkv.meshPipeline = vkr.device->createMeshletPipeline( desc, vkv.framebuffer->getFramebufferInfo() );
		desc.setMeshShader( vkv.alphaMS ).setFragmentShader( vkv.alphaPS );
		vkv.alphaPipeline = vkr.device->createMeshletPipeline( desc, vkv.framebuffer->getFramebufferInfo() );
		if ( !vkv.meshPipeline || !vkv.alphaPipeline ) {
			common->Warning( "Vulkan: creating the visibility buffer mesh pipelines failed" );
			vkv.initialized = false;
		}
	}
	memset( vkv.setKey, 0, sizeof( vkv.setKey ) );
	for ( int i = 0; i < VK_MAX_HZB_MIPS; i++ ) {
		vkv.hzbSets[i] = nullptr;
	}
}

static void VK_EnsureBuffers( void ) {
	uint32_t capacity = (uint32_t)r_vkMaxClusters.GetInteger();
	if ( !vkv.clusters || vkv.clusterCapacity != capacity ) {
		vkv.clusterCapacity = capacity;
		vkv.clusters = VK_CreateBuffer( "vis clusters", (uint64_t)capacity * 2 * sizeof( vkGpuCluster_t ), sizeof( vkGpuCluster_t ), true, nvrhi::ResourceStates::ShaderResource );
	}
	uint32_t ids = (uint32_t)Max( 1024, VK_Scene_PersistentIdCapacity() );
	if ( !vkv.visible[0] || ids > vkv.visibleCapacity ) {
		vkv.visibleCapacity = ids + ids / 2;
		for ( int i = 0; i < 2; i++ ) {
			vkv.visible[i] = VK_CreateBuffer( "vis instance visibility", (uint64_t)vkv.visibleCapacity * sizeof( uint32_t ), sizeof( uint32_t ), true, nvrhi::ResourceStates::ShaderResource );
		}
		vkv.clearVisible = true;	// new buffers: nothing was visible
	}
}

// rebuilds the binding sets when one of the buffers or textures they name changed
static void VK_EnsureSets( void ) {
	const void *key[16] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_Meshlets(), VK_Scene_MeshletVertices(), VK_Scene_MeshletTriangles(),
		VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(),
		vkv.clusters.Get(), vkv.visible[0].Get(), vkv.visible[1].Get(), vkv.ids.Get(), vkv.hzb.Get(), vkv.counters.Get(),
		VK_PoseClusters_Bounds() };	// Code Modification - Posed Clusters
	if ( !memcmp( key, vkv.setKey, sizeof( key ) ) && vkv.meshSet ) {
		return;
	}
	memcpy( vkv.setKey, key, sizeof( key ) );

	for ( int prev = 0; prev < 2; prev++ ) {
		nvrhi::BindingSetDesc cull;
		cull.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkv.viewConstants ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, VK_Scene_Instances() ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, VK_Scene_Geometries() ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, VK_Scene_Meshlets() ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, vkv.visible[prev] ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 5, VK_PoseClusters_Bounds() ) );	// Code Modification - Posed Clusters
		cull.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkv.hzb, nvrhi::Format::UNKNOWN, nvrhi::AllSubresources ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkv.clusters ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkv.counters ) );
		cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 2, vkv.visible[prev ^ 1] ) );
		cull.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
		vkv.cullSets[prev] = vkr.device->createBindingSet( cull, vkv.cullLayout );
	}

	nvrhi::BindingSetDesc args;
	args.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkv.viewConstants ) );
	args.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkv.counters ) );
	args.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkv.args ) );
	args.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
	vkv.argsSet = vkr.device->createBindingSet( args, vkv.argsLayout );

	nvrhi::IBuffer *meshBuffers[11] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_Meshlets(), VK_Scene_MeshletVertices(), VK_Scene_MeshletTriangles(),
		VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(),
		vkv.clusters, vkv.counters };
	nvrhi::BindingSetDesc mesh;
	mesh.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkv.viewConstants ) );
	for ( int i = 0; i <= 10; i++ ) {
		mesh.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( i, meshBuffers[i] ) );
	}
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		mesh.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	mesh.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPhaseParms_t ) ) );
	vkv.meshSet = vkr.device->createBindingSet( mesh, vkv.meshLayout );

	nvrhi::BindingSetDesc debug;
	debug.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkv.viewConstants ) );
	debug.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, vkv.clusters ) );
	debug.addItem( nvrhi::BindingSetItem::Texture_SRV( 11, vkv.ids ) );
	debug.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkVisDebugParms_t ) ) );
	vkv.debugSet = vkr.device->createBindingSet( debug, vkv.debugLayout );

	// Code Modification - Depth Reuse
	nvrhi::BindingSetDesc depthCopy;
	depthCopy.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, VK_Scene_Instances() ) );
	depthCopy.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, vkv.clusters ) );
	depthCopy.addItem( nvrhi::BindingSetItem::Texture_SRV( 11, vkv.ids ) );
	depthCopy.addItem( nvrhi::BindingSetItem::Texture_SRV( 12, vkv.depth ) );
	depthCopy.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkVisDepthParms_t ) ) );
	vkv.depthSet = vkr.device->createBindingSet( depthCopy, vkv.depthLayout );
	// End of Code Modification - Depth Reuse
}

// the HZB pass of a mip: mip 0 reads the depth buffer, every other mip the one above it
static nvrhi::IBindingSet *VK_HzbSet( int mip ) {
	if ( !vkv.hzbSets[mip] ) {
		nvrhi::BindingSetDesc desc;
		if ( mip == 0 ) {
			desc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkv.depth ) );
		} else {
			desc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkv.hzb, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet( mip - 1, 1, 0, 1 ) ) );
		}
		desc.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkv.hzb, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet( mip, 1, 0, 1 ) ) );
		desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkHzbParms_t ) ) );
		vkv.hzbSets[mip] = vkr.device->createBindingSet( desc, vkv.hzbLayout );
	}
	return vkv.hzbSets[mip];
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

static void VK_DispatchInstances( nvrhi::ICommandList *cmd ) {
	uint32_t n = vkv.constants.counts[0];
	uint32_t x = Min( n, 65535u );
	uint32_t y = ( n + 65534u ) / 65535u;
	cmd->dispatch( x, y, 1 );
}

static void VK_VisSetupPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkv.viewConstants, &vkv.constants, sizeof( vkv.constants ) );
	cmd->clearBufferUInt( vkv.counters, 0 );
	if ( vkv.recordClearVisible ) {
		cmd->clearBufferUInt( vkv.visible[0], 0 );
		cmd->clearBufferUInt( vkv.visible[1], 0 );
	}
}

static void VK_CullPhase( nvrhi::ICommandList *cmd, uint32_t phase ) {
	vkPhaseParms_t parms = { phase, 0, { 0, 0 } };
	nvrhi::ComputeState state;
	state.pipeline = vkv.cullPipeline;
	state.bindings = { vkv.cullSets[vkv.recordVisible] };
	cmd->setComputeState( state );
	cmd->setPushConstants( &parms, sizeof( parms ) );
	VK_DispatchInstances( cmd );

	state.pipeline = vkv.argsPipeline;
	state.bindings = { vkv.argsSet };
	cmd->setComputeState( state );
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->dispatch( 1 );
}

static void VK_RasterPhase( nvrhi::ICommandList *cmd, uint32_t phase ) {
	if ( phase == 0 ) {
		cmd->clearTextureUInt( vkv.ids, nvrhi::AllSubresources, 0xffffffffu );
		cmd->clearDepthStencilTexture( vkv.depth, nvrhi::AllSubresources, true, 1.0f, false, 0 );
	}
	for ( uint32_t list = 0; list < 2; list++ ) {
		nvrhi::MeshletState state;
		state.pipeline = list == 0 ? vkv.meshPipeline : vkv.alphaPipeline;
		state.framebuffer = vkv.framebuffer;
		// Code Modification - Cheaper Camera Views: + scissor
		state.viewport.addViewport( nvrhi::Viewport( (float)vkv.renderWidth, (float)vkv.renderHeight ) );
		state.viewport.addScissorRect( vkv.scissor );
		// End of Code Modification - Cheaper Camera Views
		state.bindings = { vkv.meshSet, VK_BindlessTable() };
		state.indirectParams = vkv.args;
		cmd->setMeshletState( state );
		vkPhaseParms_t parms = { phase, list, { 0, 0 } };
		cmd->setPushConstants( &parms, sizeof( parms ) );
		cmd->dispatchMeshIndirect( ( phase * 2 + list ) * 3 * sizeof( uint32_t ), 1 );
	}
}

static void VK_CullPhase0Pass( nvrhi::ICommandList *cmd, void * ) {
	VK_CullPhase( cmd, 0 );
}

static void VK_RasterPhase0Pass( nvrhi::ICommandList *cmd, void * ) {
	VK_RasterPhase( cmd, 0 );
}

static void VK_HzbPass( nvrhi::ICommandList *cmd, void * ) {
	// mip 0 rounds up (2x2 pixels per texel), the others round down like the texture (hzb_build.comp)
	int srcW = vkv.renderWidth, srcH = vkv.renderHeight;
	for ( int mip = 0; mip < vkv.hzbLevels; mip++ ) {
		int dstW = mip == 0 ? vkv.hzbWidth : Max( 1, srcW >> 1 );
		int dstH = mip == 0 ? vkv.hzbHeight : Max( 1, srcH >> 1 );
		vkHzbParms_t parms = { { srcW, srcH }, { dstW, dstH } };
		nvrhi::ComputeState state;
		state.pipeline = vkv.hzbPipeline;
		state.bindings = { VK_HzbSet( mip ) };
		cmd->setComputeState( state );
		cmd->setPushConstants( &parms, sizeof( parms ) );
		cmd->dispatch( ( dstW + 7 ) / 8, ( dstH + 7 ) / 8 );
		srcW = dstW;
		srcH = dstH;
	}
}

static void VK_CullPhase1Pass( nvrhi::ICommandList *cmd, void * ) {
	VK_CullPhase( cmd, 1 );
}

static void VK_RasterPhase1Pass( nvrhi::ICommandList *cmd, void * ) {
	VK_RasterPhase( cmd, 1 );
	// statistics, read when this frame slot comes around again
	cmd->copyBuffer( vkv.readback[vkr.frameIndex], 0, vkv.counters, 0, VK_NUM_COUNTERS * sizeof( uint32_t ) );
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

static void VK_ReadStats( void ) {
	int slot = vkr.frameIndex;
	if ( !vkv.readbackPending[slot] ) {
		return;
	}
	vkv.readbackPending[slot] = false;
	const uint32_t *c = (const uint32_t *)vkr.device->mapBuffer( vkv.readback[slot], nvrhi::CpuAccessMode::Read );
	if ( c ) {
		vkSceneStats_t &stats = VK_Scene_MutableStats();
		stats.visibleInstances = (int)c[4];
		VK_Graph_AddSceneStats( (int)( c[0] + c[1] ), (int)c[4] );	// Code Modification - Benchmark
		if ( c[0] > vkv.clusterCapacity || c[1] > vkv.clusterCapacity ) {
			common->DWarning( "Vulkan: %u / %u clusters requested, r_vkMaxClusters is %u", c[0], c[1], vkv.clusterCapacity );
		}
		vkr.device->unmapBuffer( vkv.readback[slot] );
	}
}

// world to Vulkan clip space: Doom 3's OpenGL projection times the view matrix, depth moved to [0, 1]
void VK_ViewProjection( const viewDef_t *view, float out[16] ) {
	myGlMultMatrix( view->worldSpace.modelViewMatrix, view->projectionMatrix, out );
	for ( int col = 0; col < 4; col++ ) {
		out[2 + col * 4] = 0.5f * out[2 + col * 4] + 0.5f * out[3 + col * 4];
	}
}

void VK_VisBuffer_AddPasses( const viewDef_t *view, int scenePass ) {
	vkv.haveView = false;
	if ( !vkv.initialized || scenePass < 0 || VK_Scene_NumInstances() <= 0 ) {
		return;
	}
	// Code Modification - Vulkan Renderer Stage 6: views other than the history view (subviews, GUI 3D views)
	// have no last frame of their own: they draw everything in the frustum in phase 0 (no HZB, no phase 1)
	// and leave the visibility, the previous view projection and the statistics to the history view
	const bool historyView = VK_Backend_IsHistoryView();
	if ( historyView ) {
		VK_ReadStats();
	}
	// End of Code Modification - Vulkan Renderer Stage 6
	VK_EnsureTargets();
	VK_EnsureBuffers();
	if ( !vkv.initialized ) {
		return;
	}
	VK_EnsureSets();

	// the view's size in the window framebuffer, scaled by dynamic resolution
	const idScreenRect &vp = view->viewport;
	int viewW = vp.x2 + 1 - vp.x1, viewH = vp.y2 + 1 - vp.y1;
	VK_Graph_RenderSize( viewW, viewH, &vkv.renderWidth, &vkv.renderHeight );
	vkv.renderWidth = Min( vkv.renderWidth, vkv.targetWidth );
	vkv.renderHeight = Min( vkv.renderHeight, vkv.targetHeight );
	nvrhi::Rect rect = VK_GLRectToTopDown( vp.x1, vp.y1, viewW, viewH, vkr.height );
	vkv.viewportRect[0] = rect.minX;
	vkv.viewportRect[1] = rect.minY;
	vkv.viewportRect[2] = rect.maxX - rect.minX;
	vkv.viewportRect[3] = rect.maxY - rect.minY;

	// Code Modification - Cheaper Camera Views: a mirror's view has the size of the whole screen, but only the mirror's part of
	// it is seen. Pixels without a surface are skipped by the passes after this one.
	vkv.scissor = nvrhi::Rect( vkv.renderWidth, vkv.renderHeight );
	if ( r_vkSubviewScissor.GetBool() && view->isSubview && vp.x1 == 0 && vp.y1 == 0 && !view->scissor.IsEmpty() ) {
		const float scaleX = (float)vkv.renderWidth / viewW, scaleY = (float)vkv.renderHeight / viewH;
		const int margin = 16;	// what the filters of the lighting read around a pixel
		vkv.scissor.minX = Max( 0, idMath::FtoiFast( view->scissor.x1 * scaleX ) - margin );
		vkv.scissor.maxX = Min( vkv.renderWidth, idMath::FtoiFast( ( view->scissor.x2 + 1 ) * scaleX ) + margin );
		vkv.scissor.minY = Max( 0, idMath::FtoiFast( ( viewH - 1 - view->scissor.y2 ) * scaleY ) - margin );
		vkv.scissor.maxY = Min( vkv.renderHeight, idMath::FtoiFast( ( viewH - view->scissor.y1 ) * scaleY ) + margin );
	}
	// End of Code Modification - Cheaper Camera Views

	vkv.hzbWidth = Max( 1, ( vkv.renderWidth + 1 ) / 2 );
	vkv.hzbHeight = Max( 1, ( vkv.renderHeight + 1 ) / 2 );
	vkv.hzbLevels = 1;
	while ( ( ( vkv.hzbWidth >> vkv.hzbLevels ) > 0 || ( vkv.hzbHeight >> vkv.hzbLevels ) > 0 ) && vkv.hzbLevels < vkv.hzbMips ) {
		vkv.hzbLevels++;
	}

	vkViewConstants_t &c = vkv.constants;
	memset( &c, 0, sizeof( c ) );
	VK_ViewProjection( view, c.viewProj );
	// Code Modification - Vulkan Renderer Stage 6: only the history view moves the previous projection on
	if ( historyView ) {
		memcpy( c.prevViewProj, vkv.havePrevViewProj ? vkv.prevViewProj : c.viewProj, sizeof( c.prevViewProj ) );
		memcpy( vkv.prevViewProj, c.viewProj, sizeof( vkv.prevViewProj ) );
		vkv.havePrevViewProj = true;
	} else {
		memcpy( c.prevViewProj, c.viewProj, sizeof( c.prevViewProj ) );
	}
	// End of Code Modification - Vulkan Renderer Stage 6
	c.viewOrigin[0] = view->renderView.vieworg[0];
	c.viewOrigin[1] = view->renderView.vieworg[1];
	c.viewOrigin[2] = view->renderView.vieworg[2];
	c.viewOrigin[3] = 1.0f;
	for ( int i = 0; i < 5; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			c.frustum[i][j] = view->frustum[i][j];
		}
	}
	c.renderSize[0] = (float)vkv.renderWidth;
	c.renderSize[1] = (float)vkv.renderHeight;
	c.renderSize[2] = 1.0f / vkv.renderWidth;
	c.renderSize[3] = 1.0f / vkv.renderHeight;
	c.hzbSize[0] = (float)vkv.hzbWidth;
	c.hzbSize[1] = (float)vkv.hzbHeight;
	c.hzbSize[2] = (float)vkv.hzbLevels;
	c.hzbSize[3] = VK_WeaponFovScale( view );	// Code Modification - Weapon FOV
	c.counts[0] = (uint32_t)VK_Scene_NumInstances();
	c.counts[1] = vkv.clusterCapacity;
	c.counts[2] = (uint32_t)vkr.frameSerial;
	// without occlusion culling every instance counts as visible last frame: phase 0 draws all of them
	// and phase 1 adds nothing
	c.counts[3] = r_vkOcclusionCulling.GetBool() ? 0u : VIS_FLAG_NO_OCCLUSION;
	// Code Modification - Vulkan Renderer Stage 6: subview flags and the mirror clip plane (world space,
	// the positive side is visible, as R_GlobalPlaneToLocal() uses it for the stage shaders)
	if ( !historyView ) {
		c.counts[3] |= VIS_FLAG_NO_OCCLUSION | VIS_FLAG_NO_HISTORY;
	}
	if ( view->isMirror ) {
		c.counts[3] |= VIS_FLAG_MIRROR;
	}
	if ( view->numClipPlanes > 0 ) {
		for ( int i = 0; i < 4; i++ ) {
			c.clipPlane[i] = view->clipPlanes[0][i];
		}
	} else {
		c.clipPlane[0] = c.clipPlane[1] = c.clipPlane[2] = 0.0f;
		c.clipPlane[3] = 1.0f;
	}
	c.lodParms[0] = VK_ClusterLod_ViewScale( view, vkv.renderWidth );	// Code Modification - Cluster LOD
	c.lodParms[1] = c.lodParms[2] = c.lodParms[3] = 0.0f;
	// End of Code Modification - Vulkan Renderer Stage 6

	// the passes are recorded later (VK_Graph_Execute), so they get their own copy of the frame state
	vkv.recordClearVisible = vkv.clearVisible;
	vkv.clearVisible = false;
	vkv.recordVisible = vkv.visibleCurrent;

	int setup = VK_Graph_AddPass( "vis setup", VKQ_GRAPHICS, VK_VisSetupPass, NULL );
	VK_Graph_AddPass( "cull phase 0", VKQ_GRAPHICS, VK_CullPhase0Pass, NULL );
	VK_Graph_AddPass( "visibility buffer phase 0", VKQ_GRAPHICS, VK_RasterPhase0Pass, NULL );
	(void)setup;
	vkv.haveView = true;
	// Code Modification - Vulkan Renderer Stage 6: phase 1 and the history for the history view only
	if ( !historyView ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer Stage 6
	VK_Graph_AddPass( "HZB", VKQ_GRAPHICS, VK_HzbPass, NULL );
	VK_Graph_AddPass( "cull phase 1", VKQ_GRAPHICS, VK_CullPhase1Pass, NULL );
	VK_Graph_AddPass( "visibility buffer phase 1", VKQ_GRAPHICS, VK_RasterPhase1Pass, NULL );
	vkv.readbackPending[vkr.frameIndex] = true;
	// the next frame reads the visibility this frame writes
	vkv.visibleCurrent ^= 1;
}

/*
================================================================================================

	Debug view

================================================================================================
*/

void VK_VisBuffer_DrawDebug( nvrhi::ICommandList *cmd ) {
	int mode = r_vkShowVisBuffer.GetInteger();
	if ( mode <= 0 || !vkv.haveView || !vkv.debugSet || !vkr.backFramebuffer ) {
		return;
	}
	if ( !vkv.debugPipeline || vkv.debugPipelineFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkv.debugVS;
		desc.PS = vkv.debugPS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone();
		desc.bindingLayouts = { vkv.debugLayout };
		vkv.debugPipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkv.debugPipelineFor = vkr.backFramebuffer.Get();
		if ( !vkv.debugPipeline ) {
			return;
		}
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkv.debugPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { vkv.debugSet };
	cmd->setGraphicsState( state );
	vkVisDebugParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = vkv.viewportRect[i];
	}
	parms.mode = (uint32_t)mode;
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
}

// Code Modification - Depth Reuse /////////////////////////////////////////////////////////////////////
bool VK_VisBuffer_DepthToView( nvrhi::ICommandList *cmd ) {
	if ( !vkv.haveView || !vkv.depthSet || !vkv.debugVS || !vkv.depthPS || !vkr.backFramebuffer ) {
		return false;
	}
	if ( !vkv.depthPipeline || vkv.depthPipelineFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkv.debugVS;
		desc.PS = vkv.depthPS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( true ).setDepthWriteEnable( true )
			.setDepthFunc( nvrhi::ComparisonFunc::Always ).setStencilEnable( false );
		desc.renderState.blendState.targets[0].setColorWriteMask( (nvrhi::ColorMask)0 );
		desc.renderState.rasterState.setCullNone();
		desc.bindingLayouts = { vkv.depthLayout };
		vkv.depthPipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkv.depthPipelineFor = vkr.backFramebuffer.Get();
		if ( !vkv.depthPipeline ) {
			return false;
		}
	}
	vkVisDepthParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = vkv.viewportRect[i];
	}
	// with the post chain the view is drawn at render resolution into the corner of its area
	if ( VK_Post_Active() ) {
		VK_Post_SceneRect( parms.viewport );
	}
	parms.renderSize[0] = vkv.renderWidth;
	parms.renderSize[1] = vkv.renderHeight;
	nvrhi::GraphicsState state;
	state.pipeline = vkv.depthPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { vkv.depthSet };
	cmd->setGraphicsState( state );
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
	return true;
}
// End of Code Modification - Depth Reuse //////////////////////////////////////////////////////////////

nvrhi::ITexture *VK_VisBuffer_IDs( void ) {
	return vkv.ids;
}

nvrhi::ITexture *VK_VisBuffer_Depth( void ) {
	return vkv.depth;
}

nvrhi::ITexture *VK_VisBuffer_HZB( void ) {
	return vkv.hzb;
}

void VK_VisBuffer_HzbSize( int size[3] ) {
	size[0] = vkv.hzbWidth;
	size[1] = vkv.hzbHeight;
	size[2] = vkv.hzbLevels;
}

nvrhi::IBuffer *VK_VisBuffer_Clusters( void ) {
	return vkv.clusters;
}

// Code Modification - Vulkan Renderer Stage 4: what the material passes need of this frame's view
bool VK_VisBuffer_HasView( void ) {
	return vkv.haveView;
}

void VK_VisBuffer_RenderSize( int *width, int *height ) {
	*width = vkv.renderWidth;
	*height = vkv.renderHeight;
}

void VK_VisBuffer_ViewportRect( int rect[4] ) {
	for ( int i = 0; i < 4; i++ ) {
		rect[i] = vkv.viewportRect[i];
	}
}
// End of Code Modification - Vulkan Renderer Stage 4

nvrhi::IBuffer *VK_VisBuffer_ViewConstants( void ) {
	return vkv.viewConstants;
}

// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
