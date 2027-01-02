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

// The calls every pass of the renderer starts with: load a shader, describe what it reads and writes,
// make its pipeline, buffers and images.
//
// New compute pass, in this order (vk_sparks.cpp is a short one to copy):
//   shader		write shaders/name.comp, run compile_shaders.py
//   Init		VK_LoadShader, VK_LayoutDesc + addItem for each binding, VK_CreateComputePipeline
//   AddPasses	VK_KeepSet with the buffers of this frame, VK_Graph_AddPass
//   Shutdown	set every handle to nullptr
// Call the first and the last from vk_device.cpp, AddPasses from VK_DrawView in vk_backend.cpp.
//
// A shader names its bindings by kind and slot. In SPIR-V they share one range of numbers, so each kind
// starts at its own offset: textures and buffers that are read 0, samplers 128, constants 256, written 384
// (common.glsl has the same numbers).

#include <nvrhi/nvrhi.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <unordered_set>
#include <vector>

#include "sys/platform.h"
#include "framework/FrameTimes.h"
#include "framework/JobSystem.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

/*
====================
VK_LoadShader
====================
*/
nvrhi::ShaderHandle VK_LoadShader( const char *name, nvrhi::ShaderType type, bool packedInput ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name, packedInput );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ).setDebugName( name ), bin->code, bin->size );
}

/*
====================
VK_LayoutDesc
====================
*/
nvrhi::BindingLayoutDesc VK_LayoutDesc( nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = visibility;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	return desc;
}

/*
====================
VK_LayoutFromSet
====================
*/
nvrhi::BindingLayoutHandle VK_LayoutFromSet( const nvrhi::BindingSetDesc &set, nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc = VK_LayoutDesc( visibility );
	for ( const nvrhi::BindingSetItem &item : set.bindings ) {
		if ( item.type == nvrhi::ResourceType::PushConstants ) {
			desc.addItem( nvrhi::BindingLayoutItem::PushConstants( item.slot, item.range.byteSize ) );
			continue;
		}
		// the elements of an array are items of their own in the set, but one item in the layout
		bool found = false;
		for ( nvrhi::BindingLayoutItem &existing : desc.bindings ) {
			if ( existing.slot == item.slot && existing.type == item.type ) {
				existing.setSize( Max( (uint32_t)existing.size, item.arrayElement + 1 ) );
				found = true;
				break;
			}
		}
		if ( !found ) {
			nvrhi::BindingLayoutItem li = {};
			li.slot = item.slot;
			li.type = item.type;
			li.size = (uint16_t)( item.arrayElement + 1 );
			desc.addItem( li );
		}
	}
	return vkr.device->createBindingLayout( desc );
}

/*
====================
VK_KeepSet
====================
*/
nvrhi::IBindingSet *VK_KeepSet( nvrhi::BindingSetHandle &set, nvrhi::BindingSetDesc &madeFrom, const nvrhi::BindingSetDesc &desc, nvrhi::IBindingLayout *layout ) {
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( item.type != nvrhi::ResourceType::PushConstants && !item.resourceHandle ) {
			return NULL;
		}
	}
	if ( !set || madeFrom != desc ) {
		set = vkr.device->createBindingSet( desc, layout );
		madeFrom = desc;
	}
	return set;
}

/*
================================================================================================

	Pipelines

	The driver translates a shader for the graphics card when a pipeline is made of it, which takes from a millisecond to
	most of a second. So every pipeline is made here, before the level starts:
		the ones that are always the same		in the Init of their pass
		one for each kind of material			VK_PrepareMaterials (vk_backend.cpp), on all cores
	One that is still made in play gets a line in the log, with the name of its shader. Then its place is one of the two.

================================================================================================
*/

typedef struct {
	nvrhi::GraphicsPipelineHandle *	pipeline;
	nvrhi::GraphicsPipelineDesc		desc;
	nvrhi::FramebufferInfo			target;
} vkPipelineOrder_t;

static bool								vkOrdering;			// between VK_BeginPipelines and VK_EndPipelines
static std::vector<vkPipelineOrder_t>	vkPipelineOrders;

static std::atomic<int>					vkLatePipelines;	// made in play
static std::atomic<int>					vkLateMicroseconds;

/*
====================
VK_LatePipelines
====================
*/
void VK_LatePipelines( int &made, double &ms ) {
	made = vkLatePipelines;
	ms = vkLateMicroseconds * 0.001;
}

/*
====================
VK_PipelineMade

	On any thread
====================
*/
static void VK_PipelineMade( const nvrhi::IShader *shader, bool made, double start ) {
	const char *name = shader->getDesc().debugName.c_str();
	if ( !made ) {
		VK_QueueMessage( true, "Vulkan: ", va( "the pipeline of %s couldn't be created", name ) );
	} else if ( vkr.active && vkr.levelReady && !globalImages->insideLevelLoad ) {
		const double ms = Sys_MillisecondsPrecise() - start;
		vkLatePipelines++;
		vkLateMicroseconds += (int)( ms * 1000.0 );
		VK_QueueMessage( false, "Vulkan: ", va( "%s was prepared in play, %.1f ms", name, ms ) );
	}
}

/*
====================
VK_CreateGraphicsPipeline
====================
*/
nvrhi::GraphicsPipelineHandle VK_CreateGraphicsPipeline( const nvrhi::GraphicsPipelineDesc &desc, const nvrhi::FramebufferInfo &target ) {
	if ( !desc.VS || !desc.PS ) {
		return nullptr;
	}
	const double start = Sys_MillisecondsPrecise();
	nvrhi::GraphicsPipelineHandle pipeline = vkr.device->createGraphicsPipeline( desc, target );
	VK_PipelineMade( desc.PS, pipeline != nullptr, start );
	return pipeline;
}

/*
====================
VK_CreateMeshletPipeline
====================
*/
nvrhi::MeshletPipelineHandle VK_CreateMeshletPipeline( const nvrhi::MeshletPipelineDesc &desc, const nvrhi::FramebufferInfo &target ) {
	const double start = Sys_MillisecondsPrecise();
	nvrhi::MeshletPipelineHandle pipeline = vkr.device->createMeshletPipeline( desc, target );
	VK_PipelineMade( desc.MS, pipeline != nullptr, start );
	return pipeline;
}

/*
====================
VK_CreateComputePipeline
====================
*/
nvrhi::ComputePipelineHandle VK_CreateComputePipeline( const nvrhi::ComputePipelineDesc &desc ) {
	if ( !desc.CS ) {
		return nullptr;
	}
	const double start = Sys_MillisecondsPrecise();
	nvrhi::ComputePipelineHandle pipeline = vkr.device->createComputePipeline( desc );
	VK_PipelineMade( desc.CS, pipeline != nullptr, start );
	return pipeline;
}

/*
====================
VK_CreateComputePipeline
====================
*/
nvrhi::ComputePipelineHandle VK_CreateComputePipeline( nvrhi::IShader *shader, nvrhi::IBindingLayout *layout, bool bindless ) {
	if ( !shader || !layout ) {
		return nullptr;
	}
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( shader ).addBindingLayout( layout );
	if ( bindless ) {
		desc.addBindingLayout( VK_BindlessLayout() );
	}
	return VK_CreateComputePipeline( desc );
}

/*
====================
VK_FullscreenDesc
====================
*/
nvrhi::GraphicsPipelineDesc VK_FullscreenDesc( nvrhi::IShader *vs, nvrhi::IShader *ps, nvrhi::IBindingLayout *layout ) {
	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList ).setVertexShader( vs ).setPixelShader( ps ).addBindingLayout( layout );
	desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
	desc.renderState.rasterState.setCullNone().setDepthClipEnable( true ).setScissorEnable( true );
	return desc;
}

/*
====================
VK_BackTarget
====================
*/
nvrhi::FramebufferInfo VK_BackTarget( void ) {
	return nvrhi::FramebufferInfo().addColorFormat( VK_BACK_COLOR_FORMAT ).setDepthFormat( vkr.depthFormat );
}

/*
====================
VK_OrderPipeline
====================
*/
void VK_OrderPipeline( nvrhi::GraphicsPipelineHandle &pipeline, const nvrhi::GraphicsPipelineDesc &desc, const nvrhi::FramebufferInfo &target ) {
	if ( vkOrdering ) {
		vkPipelineOrders.push_back( { std::addressof( pipeline ), desc, target } );	// a handle has its own &
	} else {
		pipeline = VK_CreateGraphicsPipeline( desc, target );
	}
}

/*
====================
VK_BeginPipelines
====================
*/
void VK_BeginPipelines( void ) {
	vkOrdering = true;
}

/*
====================
VK_PipelinesJob
====================
*/
static void VK_PipelinesJob( void *data, int begin, int end ) {
	vkPipelineOrder_t *orders = (vkPipelineOrder_t *)data;
	for ( int i = begin; i < end; i++ ) {
		*orders[i].pipeline = VK_CreateGraphicsPipeline( orders[i].desc, orders[i].target );
	}
}

/*
====================
VK_EndPipelines

	One of each shader first: the driver keeps the translation, and the others, which only differ in blending or culling,
	find it instead of all translating the same shader at once
====================
*/
int VK_EndPipelines( void ) {
	vkOrdering = false;
	std::unordered_set<nvrhi::IShader *> seen;
	const std::vector<vkPipelineOrder_t>::iterator others = std::stable_partition( vkPipelineOrders.begin(), vkPipelineOrders.end(),
		[&seen]( const vkPipelineOrder_t &order ) { return seen.insert( order.desc.PS.Get() ).second; } );
	const int numFirst = (int)( others - vkPipelineOrders.begin() );
	const int made = (int)vkPipelineOrders.size();
	jobSystem->ParallelFor( "shaders", VK_PipelinesJob, vkPipelineOrders.data(), numFirst );
	jobSystem->ParallelFor( "shader variants", VK_PipelinesJob, vkPipelineOrders.data() + numFirst, made - numFirst );
	vkPipelineOrders.clear();
	return made;
}

/*
================================================================================================

	Buffers and images

	All of them keep their initial state between command lists, because passes record in parallel (vk_graph.cpp).

================================================================================================
*/

/*
====================
VK_CreateBuffer
====================
*/
nvrhi::BufferHandle VK_CreateBuffer( const char *name, uint64_t bytes, uint32_t stride, bool written, nvrhi::ResourceStates state ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.canHaveUAVs = written;
	desc.debugName = name;
	desc.initialState = state;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

/*
====================
VK_CreateIndirectArgs
====================
*/
nvrhi::BufferHandle VK_CreateIndirectArgs( const char *name, uint64_t bytes, nvrhi::ResourceStates state ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = sizeof( uint32_t );
	desc.canHaveUAVs = true;
	desc.isDrawIndirectArgs = true;
	desc.debugName = name;
	desc.initialState = state;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

/*
====================
VK_CreateConstants
====================
*/
nvrhi::BufferHandle VK_CreateConstants( const char *name, uint64_t bytes ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.isConstantBuffer = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

/*
====================
VK_CreateReadback
====================
*/
nvrhi::BufferHandle VK_CreateReadback( const char *name, uint64_t bytes ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.cpuAccess = nvrhi::CpuAccessMode::Read;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::CopyDest;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

/*
====================
VK_CreateImage
====================
*/
nvrhi::TextureHandle VK_CreateImage( const char *name, int width, int height, nvrhi::Format format, int mips, int depth ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( width, 1 );
	desc.height = Max( height, 1 );
	desc.depth = Max( depth, 1 );
	desc.dimension = depth > 0 ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D;
	desc.mipLevels = mips;
	desc.format = format;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

/*
================================================================================================

	The scene for shaders that trace rays (rt_scene.glsl): slots 11-16 the tables of vk_scene.cpp, 17 the TLAS

================================================================================================
*/

/*
====================
VK_SceneBuffers
====================
*/
void VK_SceneBuffers( nvrhi::IBuffer *buffers[VK_NUM_SCENE_BUFFERS] ) {
	buffers[0] = VK_Scene_Instances();
	buffers[1] = VK_Scene_Geometries();
	buffers[2] = VK_Scene_StaticVertices();
	buffers[3] = VK_Scene_DynamicVertices();
	buffers[4] = VK_Scene_StaticIndexes();
	buffers[5] = VK_Scene_DynamicIndexes();
}

/*
====================
VK_AddSceneItems
====================
*/
void VK_AddSceneItems( nvrhi::BindingSetDesc &set, nvrhi::rt::IAccelStruct *tlas ) {
	nvrhi::IBuffer *buffers[VK_NUM_SCENE_BUFFERS];
	VK_SceneBuffers( buffers );
	for ( int i = 0; i < VK_NUM_SCENE_BUFFERS; i++ ) {
		set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, buffers[i] ) );
	}
	set.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
}

/*
====================
VK_AddSceneLayout
====================
*/
void VK_AddSceneLayout( nvrhi::BindingLayoutDesc &layout ) {
	for ( int i = 0; i < VK_NUM_SCENE_BUFFERS; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 11 + i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
}

/*
====================
VK_AddSamplers
====================
*/
void VK_AddSamplers( nvrhi::BindingSetDesc &set ) {
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		set.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
}
