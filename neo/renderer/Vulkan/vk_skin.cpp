/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/GpuSkinning.h"

#include "renderer/VertexCache.h"
#include "renderer/RenderStats.h"
#include "renderer/Vulkan/vk_local.h"

// the back end's half, see renderer/GpuSkinning.h
//
// Cost: GPU two short dispatches in the scene upload pass; video memory about 3 MB for a mesh of 50,000 triangles,
// in a pool that starts at 4 MB and doubles, and the same again in main memory. CPU a copy of the joints per surface, instead of transforming every
// vertex, deriving its tangents and copying it three times on its way to the graphics card.
// With r_jointBlend above 0 the joints of a surface are sent a second time as dual quaternions (32 more bytes a joint).
// With r_vkGpuSkinning 0 no surface has a pose and nothing here runs or is allocated.

// mirrored in skin.comp
struct vkSkinJob_t {
	uint32_t	range[4];
	uint32_t	offsets[4];
	float		parms[4];
	uint32_t	wrinkle[4];
};
struct vkSkinChunk_t {
	uint32_t	job, firstVertex;
};
struct vkSkinPush_t {
	uint32_t	numChunks, groupsPerRow, pass, unused;
};

const uint32_t VK_SKIN_POOL_WORDS = 1024 * 1024;			// to start with
const uint32_t VK_SKIN_MEGABYTE = 1024 * 1024 / sizeof( uint32_t );	// in words

// Every torn body has a mesh of its own, and bodies stay for the whole level. The pool used to hold 256 MB and kept every
// mesh, seen or not: a level with many dead filled it, and from then on every new monster was posed on the processor and its
// whole mesh sent in every frame. The level got slower the longer the fight went on, until the next one started.
static idCVar r_vkSkinPoolMB( "r_vkSkinPoolMB", "0", CVAR_RENDERER | CVAR_INTEGER,
	"memory for the meshes of animated models on the graphics card may grow to this many MB, then the ones unseen for longest leave. 0 = a sixteenth of the card's memory", 0, 2048 );
const int VK_SKIN_UNSEEN_FRAMES = 60;
const uint32_t VK_SKIN_GROUPS_PER_ROW = 1024;

struct vkSkinFree_t {
	vkRange_t	range;
	uint32_t	generation;
	uint64_t	serial;
};

struct vkSkinResident_t {
	std::weak_ptr<md5GpuMesh_t>	mesh;		// the front end may let go of it at any time
	uint64_t					usedSerial;
};

struct vkSkin_t {
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				pool, jobs, chunks, joints;
	uint32_t						poolWords;
	idVkRangeAllocator				alloc;
	std::unordered_map<uint32_t, vkSkinResident_t>	residents;	// by mesh id: what is in the pool
	uint64_t						evictSerial;
	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;	// what the set was made from

	std::vector<vkSkinJob_t>		viewJobs;
	std::vector<vkSkinChunk_t>		viewChunks;
	std::vector<float>				viewJoints;
	nvrhi::IBuffer *				viewVertices;
	bool							ready;
};
static vkSkin_t vksk;

// read by the front end, which decides whether a surface keeps its vertexes
static std::atomic<uint32_t>		vkSkinGeneration( 0 );
static uint32_t						vkSkinLastGeneration = 0;
static std::mutex					vkSkinFreeLock;
static std::vector<vkSkinFree_t>	vkSkinFreed;

/*
====================
VK_Skin_Generation
====================
*/
uint32_t VK_Skin_Generation( void ) {
	return vkSkinGeneration;
}

/*
====================
VK_Skin_FreeMesh

	Any thread: the range is reused once no frame in flight can read it
====================
*/
void VK_Skin_FreeMesh( md5GpuMesh_t *mesh ) {
	if ( mesh->generation == 0 || mesh->poolCount == 0 ) {
		return;
	}
	vkSkinFree_t f;
	f.range.first = mesh->poolFirst;
	f.range.count = mesh->poolCount;
	f.generation = mesh->generation;
	f.serial = 0;
	std::lock_guard<std::mutex> guard( vkSkinFreeLock );
	vkSkinFreed.push_back( f );
}

/*
====================
VK_Skin_Init
====================
*/
void VK_Skin_Init( void ) {
	vksk.initialized = false;
	vksk.ready = false;
	vksk.shader = VK_LoadShader( "skin.comp" );
	if ( !vksk.shader ) {
		return;
	}
	nvrhi::BindingLayoutDesc layout = VK_LayoutDesc();
	for ( int i = 0; i < 4; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkSkinPush_t ) ) );
	vksk.layout = vkr.device->createBindingLayout( layout );
	vksk.pipeline = VK_CreateComputePipeline( vksk.shader, vksk.layout );
	if ( !vksk.pipeline ) {
		common->Warning( "Vulkan: the GPU skinning pipeline failed" );
		return;
	}
	vksk.initialized = true;
	if ( ++vkSkinLastGeneration == 0 ) {
		vkSkinLastGeneration = 1;
	}
	vkSkinGeneration = vkSkinLastGeneration;
}

/*
====================
VK_Skin_Shutdown
====================
*/
void VK_Skin_Shutdown( void ) {
	vkSkinGeneration = 0;
	vksk.initialized = false;
	vksk.ready = false;
	vksk.set = nullptr;
	vksk.pool = nullptr;
	vksk.jobs = nullptr;
	vksk.chunks = nullptr;
	vksk.joints = nullptr;
	vksk.poolWords = 0;
	vksk.residents.clear();
	vksk.evictSerial = 0;
	vksk.pipeline = nullptr;
	vksk.layout = nullptr;
	vksk.shader = nullptr;
	vksk.viewJobs.clear();
	vksk.viewChunks.clear();
	vksk.viewJoints.clear();
	std::lock_guard<std::mutex> guard( vkSkinFreeLock );
	vkSkinFreed.clear();
}

/*
====================
VK_Skin_EnsureBuffer
====================
*/
static void VK_Skin_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride ) {
	if ( !buffer || buffer->getDesc().byteSize < bytes ) {
		buffer = VK_CreateBuffer( name, Max( bytes + bytes / 2, (uint64_t)65536 ) / stride * stride, stride, false );
	}
}

/*
====================
VK_Skin_Reclaim
====================
*/
static void VK_Skin_Reclaim( void ) {
	std::lock_guard<std::mutex> guard( vkSkinFreeLock );
	size_t kept = 0;
	for ( size_t i = 0; i < vkSkinFreed.size(); i++ ) {
		vkSkinFree_t f = vkSkinFreed[i];
		if ( f.generation != vkSkinGeneration ) {
			continue;		// that pool is gone
		}
		if ( f.serial == 0 ) {
			f.serial = vkr.frameSerial;
		}
		if ( f.serial + 4 < vkr.frameSerial ) {
			vksk.alloc.Free( f.range );
			continue;
		}
		vkSkinFreed[kept++] = f;
	}
	vkSkinFreed.resize( kept );
}

/*
====================
VK_Skin_PoolLimit
====================
*/
static uint32_t VK_Skin_PoolLimit( void ) {
	uint32_t megabytes = (uint32_t)r_vkSkinPoolMB.GetInteger();
	if ( megabytes == 0 ) {
		int used, budget, card;
		R_Stats_VideoMemory( &used, &budget, &card );
		megabytes = (uint32_t)idMath::ClampInt( 256, 1024, card / 16 );
	}
	return megabytes * VK_SKIN_MEGABYTE;
}

/*
====================
VK_Skin_GrowPool

	More room: a larger pool with the old contents at the same places
====================
*/
static bool VK_Skin_GrowPool( uint32_t count ) {
	const uint32_t limit = VK_Skin_PoolLimit();
	uint32_t words = vksk.poolWords ? vksk.poolWords * 2 : VK_SKIN_POOL_WORDS;
	while ( words < limit && words - vksk.poolWords < count ) {
		words *= 2;
	}
	words = Min( words, limit );
	if ( words <= vksk.poolWords || words - vksk.poolWords < count ) {
		return false;
	}
	nvrhi::BufferHandle pool = VK_CreateBuffer( "skinned meshes", (uint64_t)words * sizeof( uint32_t ), sizeof( uint32_t ), false );
	if ( !pool ) {
		return false;
	}
	if ( vksk.pool ) {
		VK_FrameList()->copyBuffer( pool, 0, vksk.pool, 0, (uint64_t)vksk.poolWords * sizeof( uint32_t ) );
		const vkRange_t added = { vksk.poolWords, words - vksk.poolWords };
		vksk.alloc.Grow( added );
	} else {
		vksk.alloc.Init( words );
	}
	vksk.pool = pool;
	vksk.poolWords = words;
	return true;
}

/*
====================
VK_Skin_EvictUnseen

	The pool may not grow any more: the meshes that no view has had for longest leave. Their words are still in memory, so one
	that comes back into view is only sent again. The room returns when the frames in flight are done.
====================
*/
static void VK_Skin_EvictUnseen( uint32_t count ) {
	if ( vksk.evictSerial + 4 >= vkr.frameSerial && vksk.evictSerial != 0 ) {
		return;		// what left last isn't free yet
	}
	vksk.evictSerial = vkr.frameSerial;
	std::vector<std::pair<uint64_t, uint32_t>> unseen;
	for ( auto it = vksk.residents.begin(); it != vksk.residents.end(); ) {
		if ( it->second.mesh.expired() ) {
			it = vksk.residents.erase( it );
			continue;
		}
		if ( it->second.usedSerial + VK_SKIN_UNSEEN_FRAMES < vkr.frameSerial ) {
			unseen.push_back( std::make_pair( it->second.usedSerial, it->first ) );
		}
		++it;
	}
	std::sort( unseen.begin(), unseen.end() );
	// more than asked for, the free ranges are rarely in one piece
	const uint64_t wanted = Max( (uint64_t)count * 4, (uint64_t)vksk.poolWords / 8 );
	uint64_t freed = 0;
	for ( size_t i = 0; i < unseen.size() && freed < wanted; i++ ) {
		// holding it keeps the destructor from giving the range back a second time
		const std::shared_ptr<md5GpuMesh_t> mesh = vksk.residents[unseen[i].second].mesh.lock();
		vksk.residents.erase( unseen[i].second );
		if ( !mesh || mesh->generation != vkSkinGeneration || mesh->words.empty() ) {
			continue;
		}
		freed += mesh->poolCount;
		VK_Skin_FreeMesh( mesh.get() );
		mesh->poolCount = 0;
		mesh->generation = 0;
	}
}

/*
====================
VK_Skin_Upload
====================
*/
static bool VK_Skin_Upload( const std::shared_ptr<md5GpuMesh_t> &shared ) {
	md5GpuMesh_t &mesh = *shared;
	if ( mesh.generation == vkSkinGeneration ) {
		vksk.residents[mesh.id].usedSerial = vkr.frameSerial;
		return true;
	}
	if ( mesh.generation != 0 || mesh.words.empty() ) {
		return false;		// from before a restart, the front end packs it again
	}
	vkRange_t range;
	const uint32_t count = (uint32_t)mesh.words.size();
	if ( !vksk.pool || !vksk.alloc.Alloc( count, range ) ) {
		if ( !VK_Skin_GrowPool( count ) || !vksk.alloc.Alloc( count, range ) ) {
			VK_Skin_EvictUnseen( count );
			return false;
		}
	}
	VK_FrameList()->writeBuffer( vksk.pool, mesh.words.data(), (size_t)count * sizeof( uint32_t ), (uint64_t)range.first * sizeof( uint32_t ) );
	mesh.poolFirst = range.first;
	mesh.poolCount = range.count;
	mesh.generation = vkSkinGeneration.load();
	vkSkinResident_t &resident = vksk.residents[mesh.id];
	resident.mesh = shared;
	resident.usedSerial = vkr.frameSerial;
	return true;
}

/*
====================
VK_Skin_BeginView
====================
*/
void VK_Skin_BeginView( void ) {
	vksk.viewJobs.clear();
	vksk.viewChunks.clear();
	vksk.viewJoints.clear();
	vksk.ready = false;
	if ( vksk.initialized ) {
		VK_Skin_Reclaim();
		// room ahead of time: without it a new monster would be posed on the processor until the frames in flight are done
		const uint32_t spare = vksk.poolWords / 8;
		if ( vksk.poolWords > 0 && vksk.poolWords >= VK_Skin_PoolLimit() && vksk.alloc.Capacity() - vksk.alloc.Used() < spare ) {
			VK_Skin_EvictUnseen( 0 );
		}
	}
}

/*
====================
VK_Skin_Accept

	false = the surface has no pose for the GPU, or no room: its vertexes come from the CPU
====================
*/
bool VK_Skin_Accept( const srfTriangles_t *tri ) {
	return tri->pose && vksk.initialized && VK_Skin_Upload( tri->pose->mesh );
}

/*
====================
VK_Skin_Wrinkles

	The vertexes skin.comp writes for this surface say how far its skin is pressed together, where a vertex color would be
====================
*/
bool VK_Skin_Wrinkles( const srfTriangles_t *tri ) {
	return tri->pose && tri->pose->mesh->wrinkleOffset != 0 && r_vkSkinWrinkles.GetBool();
}

/*
====================
VK_Skin_AddJob
====================
*/
void VK_Skin_AddJob( const srfTriangles_t *tri, uint32_t dynamicFirst ) {
	const md5Pose_t &pose = *tri->pose;
	const md5GpuMesh_t &mesh = *pose.mesh;
	vkSkinJob_t job;
	memset( &job, 0, sizeof( job ) );
	job.range[0] = dynamicFirst;
	job.range[1] = (uint32_t)mesh.numVerts;
	job.range[2] = (uint32_t)( vksk.viewJoints.size() / 4 );
	job.range[3] = mesh.dominant ? 1u : 0u;
	job.offsets[0] = mesh.poolFirst + mesh.vertexOffset;
	job.offsets[1] = mesh.poolFirst + mesh.weightOffset;
	job.offsets[2] = mesh.poolFirst + mesh.triangleOffset;
	job.offsets[3] = mesh.poolFirst + mesh.indexOffset;
	job.parms[0] = pose.skinScale != 0.0f ? pose.skinScale : 1.0f;
	// a mesh packed while r_vkSkinWrinkles was on keeps its numbers; the switch works at once all the same
	job.wrinkle[0] = mesh.wrinkleOffset != 0 && r_vkSkinWrinkles.GetBool() ? mesh.poolFirst + mesh.wrinkleOffset : 0;
	const float lengthScale = job.parms[0] * job.parms[0];
	memcpy( &job.wrinkle[1], &lengthScale, sizeof( lengthScale ) );
	const float *joints = pose.joints[0].ToFloatPtr();
	vksk.viewJoints.insert( vksk.viewJoints.end(), joints, joints + pose.joints.size() * 12 );
	// joint blending (r_jointBlend): two more rows per joint, after the matrices
	if ( pose.skin && pose.skin->size() == pose.joints.size() ) {
		const uint32_t first = (uint32_t)( vksk.viewJoints.size() / 4 );
		job.parms[1] = pose.jointBlend;
		memcpy( &job.parms[2], &first, sizeof( first ) );
		const float *skin = ( *pose.skin )[0].real.ToFloatPtr();
		vksk.viewJoints.insert( vksk.viewJoints.end(), skin, skin + pose.skin->size() * 8 );
	}
	vkSkinChunk_t chunk;
	chunk.job = (uint32_t)vksk.viewJobs.size();
	for ( chunk.firstVertex = 0; chunk.firstVertex < job.range[1]; chunk.firstVertex += 64 ) {
		vksk.viewChunks.push_back( chunk );
	}
	vksk.viewJobs.push_back( job );
}

/*
====================
VK_Skin_PrepareView

	Main thread or render thread, after the view's scene is built
====================
*/
void VK_Skin_PrepareView( nvrhi::IBuffer *dynamicVertices ) {
	if ( vksk.viewJobs.empty() ) {
		return;
	}
	VK_Skin_EnsureBuffer( vksk.jobs, "skinning jobs", vksk.viewJobs.size() * sizeof( vkSkinJob_t ), sizeof( vkSkinJob_t ) );
	VK_Skin_EnsureBuffer( vksk.chunks, "skinning chunks", vksk.viewChunks.size() * sizeof( vkSkinChunk_t ), sizeof( vkSkinChunk_t ) );
	VK_Skin_EnsureBuffer( vksk.joints, "skinning joints", vksk.viewJoints.size() * sizeof( float ), sizeof( float ) * 4 );
	if ( !vksk.jobs || !vksk.chunks || !vksk.joints ) {
		return;
	}
	nvrhi::BindingSetDesc desc;
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vksk.jobs ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vksk.chunks ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vksk.joints ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, vksk.pool ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, dynamicVertices ) );
	desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkSkinPush_t ) ) );
	vksk.viewVertices = dynamicVertices;
	vksk.ready = VK_KeepSet( vksk.set, vksk.setDesc, desc, vksk.layout ) != NULL;
}

/*
====================
VK_Skin_Record

	In the scene upload pass, after the dynamic pool's upload
====================
*/
void VK_Skin_Record( nvrhi::ICommandList *cmd ) {
	if ( !vksk.ready || vksk.viewJobs.empty() ) {
		return;
	}
	cmd->writeBuffer( vksk.jobs, vksk.viewJobs.data(), vksk.viewJobs.size() * sizeof( vkSkinJob_t ) );
	cmd->writeBuffer( vksk.chunks, vksk.viewChunks.data(), vksk.viewChunks.size() * sizeof( vkSkinChunk_t ) );
	cmd->writeBuffer( vksk.joints, vksk.viewJoints.data(), vksk.viewJoints.size() * sizeof( float ) );
	vkSkinPush_t push;
	push.numChunks = (uint32_t)vksk.viewChunks.size();
	push.groupsPerRow = VK_SKIN_GROUPS_PER_ROW;
	push.unused = 0;
	const uint32_t rows = ( push.numChunks + VK_SKIN_GROUPS_PER_ROW - 1 ) / VK_SKIN_GROUPS_PER_ROW;
	for ( push.pass = 0; push.pass < 2; push.pass++ ) {
		nvrhi::ComputeState state;
		state.pipeline = vksk.pipeline;
		state.bindings = { vksk.set };
		cmd->setComputeState( state );
		cmd->setPushConstants( &push, sizeof( push ) );
		cmd->dispatch( rows > 1 ? VK_SKIN_GROUPS_PER_ROW : push.numChunks, rows, 1 );
		// the normals read the positions of the first pass
		nvrhi::utils::BufferUavBarrier( cmd, vksk.viewVertices );
		cmd->commitBarriers();
	}
}

/*
====================
VK_SurfaceVertexes
====================
*/
const void *VK_SurfaceVertexes( const srfTriangles_t *tri ) {
	if ( tri->ambientSurface ? tri->ambientSurface->pose != NULL : tri->pose != NULL ) {
		R_MD5_PoseOnCpu( tri->ambientSurface ? tri->ambientSurface : tri );
		return tri->verts;
	}
	return vertexCache.Position( tri->ambientCache );
}

/*
====================
VK_Skin_ViewSurfaces
====================
*/
int VK_Skin_ViewSurfaces( void ) {
	return (int)vksk.viewJobs.size();
}

/*
====================
VK_Skin_PoolBytes
====================
*/
uint64_t VK_Skin_PoolBytes( void ) {
	return (uint64_t)vksk.poolWords * sizeof( uint32_t );
}

/*
====================
VK_Skin_UsedBytes
====================
*/
uint64_t VK_Skin_UsedBytes( void ) {
	return vksk.poolWords ? (uint64_t)vksk.alloc.Used() * sizeof( uint32_t ) : 0;
}
