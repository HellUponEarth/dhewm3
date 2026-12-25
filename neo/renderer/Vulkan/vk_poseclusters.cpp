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

// Code Modification - Posed Clusters /////////////////////////////////////////////////////////////////
//
// Walls and props are cut into clusters that the culling shader skips when they face away, are off screen or hidden.
// Animated models had no such clusters, because their bounds change with the pose: a monster of 50,000 triangles went
// through the mesh shader whole, with three vertexes per triangle, also when only its shoulder was in view.
//
// Which triangles make up a cluster doesn't depend on the pose. A thread works that out once per kind of monster and
// simplified level, all monsters of that kind share it. The bounds of the clusters come from the posed vertexes, by
// pose_clusters.comp, only when a monster was posed again. Until a list is ready the model is drawn as before.
//
// Needs the kept poses (r_vkKeepPoses). Cost: 32 bytes per cluster and monster (about 16 KB for 50,000 triangles), one
// short dispatch in the scene upload pass, and about 8 bytes per triangle in the meshlet pools per kind and level.
// With r_vkPoseClusters 0 nothing here runs and nothing is allocated.

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/GpuSkinning.h"

#include "renderer/VertexCache.h"
#include "renderer/Vulkan/vk_local.h"

idCVar r_vkPoseClusters( "r_vkPoseClusters", "1", CVAR_RENDERER | CVAR_BOOL,
	"skip the parts of animated models that face away, are off screen or hidden (needs r_vkKeepPoses 1); 0 = draw them whole" );

const uint32_t VKPC_MAX_BOUNDS = 1024 * 1024;		// 32 MB; monsters beyond that are drawn whole
const uint32_t VKPC_GROUPS_PER_ROW = 1024;
const uint64_t VKPC_POSE_FRAMES = 30;				// a monster out of view this long gives its bounds back
const uint64_t VKPC_MESH_FRAMES = 1200;				// the same for the cluster list of a kind
const uint64_t VKPC_FRAMES_IN_FLIGHT = 4;

struct vkPoseBounds_t {			// mirrored in scene.glsl (PosedBounds)
	float					sphere[4];
	float					cone[4];
};
struct vkPoseJob_t {
	uint32_t				firstVertex, firstMeshlet, firstBounds, numClusters;
};
struct vkPoseChunk_t {
	uint32_t				job, firstCluster;
};
struct vkPosePush_t {
	uint32_t				numChunks, groupsPerRow;
};

struct vkPoseBuild_t {
	uint64_t				key;
	uint32_t				ticket;
	std::vector<idDrawVert>	verts;
	std::vector<uint32_t>	indexes;
	vkMeshletData_t			data;
};

struct vkPoseMesh_t {
	uint32_t				ticket;
	bool					ready;
	bool					failed;			// no room in the pools
	vkMeshletRanges_t		ranges;
	uint64_t				lastSerial;
};
struct vkPoseKept_t {
	vkRange_t				range;
	uint32_t				ticket;			// of the cluster list
	uint64_t				version;		// of the pose the bounds are from, 0 = none
	uint64_t				lastSerial;
};
struct vkPoseCommit_t {
	uint64_t				key, version;
};
struct vkPoseOld_t {
	vkMeshletRanges_t		ranges;
	uint64_t				serial;
};

struct vkPoseThread_s {
	std::mutex					lock;
	std::condition_variable		wake;
	std::thread					thread;
	std::deque<vkPoseBuild_t *>	todo;
	std::vector<vkPoseBuild_t *>	done;
	bool						quit;
};
static vkPoseThread_s vkpcThread;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				bounds, jobs, chunks;
	nvrhi::BindingSetHandle			set;
	const void *					setKey[7];

	std::unordered_map<uint64_t, vkPoseMesh_t>	meshes;		// ( mesh id, level )
	std::unordered_map<uint64_t, vkPoseKept_t>	kept;		// the key of the kept pose
	std::vector<vkPoseOld_t>		old;
	uint32_t						nextTicket;
	vkRangeAllocator				alloc;
	uint32_t						capacity, missing;
	uint64_t						sweepSerial, requestSerial;

	std::vector<vkPoseJob_t>		viewJobs;
	std::vector<vkPoseChunk_t>		viewChunks;
	std::vector<vkPoseCommit_t>		viewCommits;
	bool							ready;
} vkpc;

// must not use common, idStr or the frame memory
static void VK_PoseClusters_Thread( void ) {
	std::unique_lock<std::mutex> guard( vkpcThread.lock );
	while ( true ) {
		vkpcThread.wake.wait( guard, [] { return vkpcThread.quit || !vkpcThread.todo.empty(); } );
		if ( vkpcThread.quit ) {
			return;
		}
		vkPoseBuild_t *job = vkpcThread.todo.front();
		vkpcThread.todo.pop_front();
		guard.unlock();
		VK_ComputeMeshlets( job->verts.data(), job->verts.size(), job->indexes.data(), job->indexes.size(), job->data );
		std::vector<idDrawVert>().swap( job->verts );
		std::vector<uint32_t>().swap( job->indexes );
		guard.lock();
		vkpcThread.done.push_back( job );
	}
}

static void VK_PoseClusters_StopThread( void ) {
	{
		std::lock_guard<std::mutex> guard( vkpcThread.lock );
		vkpcThread.quit = true;
	}
	vkpcThread.wake.notify_all();
	if ( vkpcThread.thread.joinable() ) {
		vkpcThread.thread.join();
	}
	for ( size_t i = 0; i < vkpcThread.todo.size(); i++ ) {
		delete vkpcThread.todo[i];
	}
	for ( size_t i = 0; i < vkpcThread.done.size(); i++ ) {
		delete vkpcThread.done[i];
	}
	vkpcThread.todo.clear();
	vkpcThread.done.clear();
	vkpcThread.quit = false;
}

void VK_PoseClusters_Init( void ) {
	vkpc.initialized = false;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "pose_clusters.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader pose_clusters.comp is missing" );
		return;
	}
	vkpc.shader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( int i = 0; i < 6; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPosePush_t ) ) );
	vkpc.layout = vkr.device->createBindingLayout( layout );
	vkpc.pipeline = vkpc.shader ? vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkpc.shader ).addBindingLayout( vkpc.layout ) ) : nullptr;
	if ( !vkpc.pipeline ) {
		common->Warning( "Vulkan: the posed cluster pipeline failed" );
		return;
	}
	vkpc.initialized = true;
}

// the GPU scene's pools are gone or about to go
void VK_PoseClusters_Shutdown( void ) {
	VK_PoseClusters_StopThread();
	vkpc.initialized = false;
	vkpc.ready = false;
	vkpc.set = nullptr;
	vkpc.bounds = nullptr;
	vkpc.jobs = nullptr;
	vkpc.chunks = nullptr;
	vkpc.pipeline = nullptr;
	vkpc.layout = nullptr;
	vkpc.shader = nullptr;
	vkpc.meshes.clear();
	vkpc.kept.clear();
	vkpc.old.clear();
	vkpc.alloc.Init( 0 );
	vkpc.capacity = vkpc.missing = 0;
	vkpc.sweepSerial = vkpc.requestSerial = 0;
	vkpc.viewJobs.clear();
	vkpc.viewChunks.clear();
	vkpc.viewCommits.clear();
}

static void VK_PoseClusters_Retire( const vkPoseMesh_t &mesh ) {
	if ( mesh.ready && !mesh.failed ) {
		vkPoseOld_t old;
		old.ranges = mesh.ranges;
		old.serial = vkr.frameSerial;
		vkpc.old.push_back( old );
	}
}

// the index lists the clusters were made from are thrown away (vk_scene.cpp). Work under way is recognized by its ticket.
void VK_PoseClusters_Clear( void ) {
	for ( std::unordered_map<uint64_t, vkPoseMesh_t>::iterator it = vkpc.meshes.begin(); it != vkpc.meshes.end(); ++it ) {
		VK_PoseClusters_Retire( it->second );
	}
	vkpc.meshes.clear();
	vkpc.kept.clear();
	vkpc.alloc.Init( vkpc.capacity );
}

static void VK_PoseClusters_Collect( void ) {
	std::vector<vkPoseBuild_t *> done;
	{
		std::lock_guard<std::mutex> guard( vkpcThread.lock );
		done.swap( vkpcThread.done );
	}
	for ( size_t i = 0; i < done.size(); i++ ) {
		vkPoseBuild_t *job = done[i];
		std::unordered_map<uint64_t, vkPoseMesh_t>::iterator it = vkpc.meshes.find( job->key );
		if ( it != vkpc.meshes.end() && it->second.ticket == job->ticket ) {
			it->second.ready = true;
			it->second.failed = !VK_Scene_AddMeshlets( job->data, it->second.ranges );
		}
		delete job;
	}
}

void VK_PoseClusters_BeginView( void ) {
	vkpc.viewJobs.clear();
	vkpc.viewChunks.clear();
	vkpc.viewCommits.clear();
	vkpc.ready = false;
	if ( !vkpc.initialized ) {
		return;
	}
	if ( vkpc.sweepSerial != vkr.frameSerial ) {
		vkpc.sweepSerial = vkr.frameSerial;
		size_t left = 0;
		for ( size_t i = 0; i < vkpc.old.size(); i++ ) {
			if ( vkpc.old[i].serial + VKPC_FRAMES_IN_FLIGHT < vkr.frameSerial ) {
				VK_Scene_FreeMeshlets( vkpc.old[i].ranges );
			} else {
				vkpc.old[left++] = vkpc.old[i];
			}
		}
		vkpc.old.resize( left );
		for ( std::unordered_map<uint64_t, vkPoseKept_t>::iterator it = vkpc.kept.begin(); it != vkpc.kept.end(); ) {
			if ( it->second.lastSerial + VKPC_POSE_FRAMES < vkr.frameSerial ) {
				vkpc.alloc.Free( it->second.range );
				it = vkpc.kept.erase( it );
			} else {
				++it;
			}
		}
		for ( std::unordered_map<uint64_t, vkPoseMesh_t>::iterator it = vkpc.meshes.begin(); it != vkpc.meshes.end(); ) {
			if ( it->second.lastSerial + VKPC_MESH_FRAMES < vkr.frameSerial ) {
				VK_PoseClusters_Retire( it->second );
				it = vkpc.meshes.erase( it );
			} else {
				++it;
			}
		}
		VK_PoseClusters_Collect();
	}
	// a larger buffer starts empty, before any surface of the view has asked for its bounds
	if ( vkpc.missing > 0 && vkpc.capacity < VKPC_MAX_BOUNDS ) {
		const uint32_t capacity = Min( Max( vkpc.capacity * 2, vkpc.capacity + vkpc.missing + 4096 ), VKPC_MAX_BOUNDS );
		nvrhi::BufferDesc desc;
		desc.byteSize = (uint64_t)capacity * sizeof( vkPoseBounds_t );
		desc.structStride = sizeof( vkPoseBounds_t );
		desc.debugName = "posed cluster bounds";
		desc.canHaveUAVs = true;
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		nvrhi::BufferHandle bounds = vkr.device->createBuffer( desc );
		if ( bounds ) {
			vkpc.bounds = bounds;
			vkpc.capacity = capacity;
			vkpc.kept.clear();
			vkpc.alloc.Init( capacity );
		}
	}
	vkpc.missing = 0;
}

// tri: posed on the graphics card, its vertexes kept at firstVertex. poseKey and version name the pose, indexes is the kept
// list that all models with this mesh id and level share. False = no clusters (yet), draw it whole.
bool VK_PoseClusters_Use( const srfTriangles_t *tri, int lod, const uint32_t *indexes, uint32_t numIndexes, uint64_t poseKey, uint64_t version,
		uint32_t firstVertex, vkGpuGeometry_t &g ) {
	if ( !vkpc.initialized || !r_vkPoseClusters.GetBool() ) {
		return false;
	}
	const uint64_t key = ( (uint64_t)tri->pose->mesh->id << 32 ) | (uint32_t)lod;
	std::unordered_map<uint64_t, vkPoseMesh_t>::iterator m = vkpc.meshes.find( key );
	if ( m == vkpc.meshes.end() ) {
		// one per frame: this poses and copies the mesh on this thread
		if ( vkpc.requestSerial == vkr.frameSerial ) {
			return false;
		}
		vkpc.requestSerial = vkr.frameSerial;
		R_MD5_PoseOnCpu( tri );
		vkPoseBuild_t *job = new vkPoseBuild_t;
		if ( ++vkpc.nextTicket == 0 ) {
			vkpc.nextTicket = 1;
		}
		job->key = key;
		job->ticket = vkpc.nextTicket;
		job->verts.assign( tri->verts, tri->verts + tri->numVerts );
		job->indexes.assign( indexes, indexes + numIndexes );
		vkPoseMesh_t mesh;
		memset( &mesh, 0, sizeof( mesh ) );
		mesh.ticket = job->ticket;
		mesh.lastSerial = vkr.frameSerial;
		vkpc.meshes[key] = mesh;
		{
			std::lock_guard<std::mutex> guard( vkpcThread.lock );
			vkpcThread.todo.push_back( job );
		}
		if ( !vkpcThread.thread.joinable() ) {
			vkpcThread.thread = std::thread( VK_PoseClusters_Thread );
		}
		vkpcThread.wake.notify_all();
		return false;
	}
	m->second.lastSerial = vkr.frameSerial;
	if ( !m->second.ready || m->second.failed ) {
		return false;
	}
	const uint32_t count = m->second.ranges.meshlets.count;
	std::unordered_map<uint64_t, vkPoseKept_t>::iterator k = vkpc.kept.find( poseKey );
	if ( k != vkpc.kept.end() && k->second.ticket != m->second.ticket ) {
		// another level: its clusters are others. Frames in flight are done with the old bounds before this view's upload
		// pass writes new ones, all of it runs in order on the graphics queue.
		vkpc.alloc.Free( k->second.range );
		vkpc.kept.erase( k );
		k = vkpc.kept.end();
	}
	if ( k == vkpc.kept.end() ) {
		vkPoseKept_t entry;
		if ( !vkpc.alloc.Alloc( count, entry.range ) ) {
			vkpc.missing += count;
			return false;
		}
		entry.ticket = m->second.ticket;
		entry.version = 0;
		k = vkpc.kept.insert( std::make_pair( poseKey, entry ) ).first;
	}
	k->second.lastSerial = vkr.frameSerial;
	if ( k->second.version != version ) {
		vkPoseChunk_t chunk;
		chunk.job = (uint32_t)vkpc.viewJobs.size();
		for ( chunk.firstCluster = 0; chunk.firstCluster < count; chunk.firstCluster += 64 ) {
			vkpc.viewChunks.push_back( chunk );
		}
		const vkPoseJob_t job = { firstVertex, m->second.ranges.meshlets.first, k->second.range.first, count };
		vkpc.viewJobs.push_back( job );
		const vkPoseCommit_t commit = { poseKey, version };
		vkpc.viewCommits.push_back( commit );
	}
	g.flags = ( g.flags & ~VK_GEOMETRY_LINEAR ) | VK_GEOMETRY_POSED_CLUSTERS;
	g.firstMeshlet = m->second.ranges.meshlets.first;
	g.numMeshlets = count;
	g.firstBounds = k->second.range.first;
	return true;
}

static void VK_PoseClusters_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride ) {
	if ( buffer && buffer->getDesc().byteSize >= bytes ) {
		return;
	}
	nvrhi::BufferDesc desc;
	desc.byteSize = Max( bytes + bytes / 2, (uint64_t)16384 ) / stride * stride;
	desc.structStride = stride;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	buffer = vkr.device->createBuffer( desc );
}

// the culling shader binds it in every frame, so there is one even if nothing animated was ever in view
nvrhi::IBuffer *VK_PoseClusters_Bounds( void ) {
	if ( !vkpc.bounds ) {
		VK_PoseClusters_EnsureBuffer( vkpc.bounds, "posed cluster bounds", sizeof( vkPoseBounds_t ), sizeof( vkPoseBounds_t ) );
	}
	return vkpc.bounds;
}

// the view's buffers exist and it will be drawn
void VK_PoseClusters_PrepareView( nvrhi::IBuffer *dynamicVertices ) {
	if ( vkpc.viewJobs.empty() ) {
		return;
	}
	VK_PoseClusters_EnsureBuffer( vkpc.jobs, "posed cluster jobs", vkpc.viewJobs.size() * sizeof( vkPoseJob_t ), sizeof( vkPoseJob_t ) );
	VK_PoseClusters_EnsureBuffer( vkpc.chunks, "posed cluster chunks", vkpc.viewChunks.size() * sizeof( vkPoseChunk_t ), sizeof( vkPoseChunk_t ) );
	nvrhi::IBuffer *buffers[6] = { vkpc.jobs, vkpc.chunks, VK_Scene_Meshlets(), VK_Scene_MeshletVertices(), VK_Scene_MeshletTriangles(), dynamicVertices };
	const void *key[7] = { buffers[0], buffers[1], buffers[2], buffers[3], buffers[4], buffers[5], vkpc.bounds.Get() };
	if ( !vkpc.set || memcmp( key, vkpc.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc desc;
		for ( int i = 0; i < 6; i++ ) {
			desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( i, buffers[i] ) );
		}
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkpc.bounds ) );
		desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkPosePush_t ) ) );
		vkpc.set = vkr.device->createBindingSet( desc, vkpc.layout );
		memcpy( vkpc.setKey, key, sizeof( key ) );
	}
	vkpc.ready = true;
	for ( size_t i = 0; i < vkpc.viewCommits.size(); i++ ) {
		vkpc.kept[vkpc.viewCommits[i].key].version = vkpc.viewCommits[i].version;
	}
}

// in the scene upload pass, after skin.comp
void VK_PoseClusters_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkpc.ready || vkpc.viewJobs.empty() ) {
		return;
	}
	cmd->writeBuffer( vkpc.jobs, vkpc.viewJobs.data(), vkpc.viewJobs.size() * sizeof( vkPoseJob_t ) );
	cmd->writeBuffer( vkpc.chunks, vkpc.viewChunks.data(), vkpc.viewChunks.size() * sizeof( vkPoseChunk_t ) );
	vkPosePush_t push;
	push.numChunks = (uint32_t)vkpc.viewChunks.size();
	push.groupsPerRow = VKPC_GROUPS_PER_ROW;
	const uint32_t rows = ( push.numChunks + VKPC_GROUPS_PER_ROW - 1 ) / VKPC_GROUPS_PER_ROW;
	nvrhi::ComputeState state;
	state.pipeline = vkpc.pipeline;
	state.bindings = { vkpc.set };
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( rows > 1 ? VKPC_GROUPS_PER_ROW : push.numChunks, rows, 1 );
}

int VK_PoseClusters_ViewJobs( void ) {
	return (int)vkpc.viewJobs.size();
}
// End of Code Modification - Posed Clusters /////////////////////////////////////////////////////////
