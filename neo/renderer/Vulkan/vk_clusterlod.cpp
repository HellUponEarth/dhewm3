/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


// Code Modification - Cluster LOD ////////////////////////////////////////////////////////////////////
//
// Level of detail in small pieces, the idea behind Nanite. A mesh is cut into clusters of up to 124 triangles; groups of
// neighbouring clusters are simplified together to half their triangles with the group's outline kept, cut into
// clusters again, and so on. The culling shader then picks a version per piece from its size on screen, so the far end of a
// long wall or pipe is drawn coarse while the near end keeps every triangle. vk_meshlod.cpp can only
// swap a whole mesh at the distance of its nearest point, which never helps with level geometry around the player.
//
// Made on a thread of its own from a copy of the mesh. The same thread first makes the plain meshlets of every larger mesh:
// done where the mesh is first drawn, a new room full of 3D walls stopped the picture for 0.1 to 0.3 seconds. Until they
// arrive, a few frames later, the mesh is drawn as linear clusters, which look the same and are only culled less well. The versions share
// the original vertexes, so only index data is added: about as much again as the mesh's own clusters. The ray tracing
// world keeps the full mesh: a cluster structure there needs an extension that only some cards have.
// Cost: the culling shader looks at about twice as many clusters of these meshes. With r_vkClusterLod 0 nothing of this runs
// for newly loaded meshes, and loaded ones draw their full version without looking at the others.

#include <nvrhi/nvrhi.h>
#include <assert.h>
#include <float.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
#include <meshoptimizer.h>
#define CLUSTERLOD_IMPLEMENTATION
#include <clusterlod.h>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkClusterLod( "r_vkClusterLod", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"detailed walls, pipes and props are simplified piece by piece with distance (0 = always every triangle, or whole mesh levels)" );
idCVar r_vkClusterLodPixels( "r_vkClusterLodPixels", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far, in pixels, a simplified piece may be off the original", 0.1f, 16.0f );
idCVar r_vkClusterLodMinTriangles( "r_vkClusterLodMinTriangles", "512", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"only meshes with at least this many triangles are cut into levels", 128, 1000000 );
idCVar r_vkShowClusterLod( "r_vkShowClusterLod", "0", CVAR_RENDERER | CVAR_BOOL,
	"print each mesh whose levels are finished, with its triangles per level and the time taken" );

const int VKC_FLOATS = 12;	// position 3, texture coordinate 2, normal 3, color 4

struct vkClusterJob_t {
	int						slot;
	uint32_t				ticket;
	bool					levels;			// wanted after the plain meshlets
	std::vector<float>		vertexes;		// VKC_FLOATS each: a copy, the vertex cache may free or reuse the block
	std::vector<unsigned int>	indexes;
};

struct vkClusterResult_t {
	int						slot;
	uint32_t				ticket;
	vkMeshletData_t			data;
	uint32_t				numFull;		// 0 = plain meshlets
	std::vector<uint32_t>	levelTris;
	int						msec;
};

struct vkClusterThread_s {
	std::mutex					lock;
	std::condition_variable		wake;
	std::thread					thread;
	std::deque<vkClusterJob_t *>	todo;
	std::deque<vkClusterJob_t *>	levels;		// has its plain meshlets; only worked on while todo is empty
	std::deque<vkClusterResult_t *>	done;
	bool						quit;
};
static vkClusterThread_s vkcThread;

// vertexes on an open edge of the mesh: another surface may continue there, and it knows nothing of this one's levels
static void VK_ClusterLod_LockBorders( const vkClusterJob_t &job, size_t numVerts, std::vector<unsigned char> &locks ) {
	const size_t stride = VKC_FLOATS * sizeof( float );
	std::vector<unsigned int> remap( numVerts );
	meshopt_generatePositionRemap( remap.data(), job.vertexes.data(), numVerts, stride );
	std::vector<uint64_t> edges( job.indexes.size() );
	for ( size_t i = 0; i < job.indexes.size(); i++ ) {
		const unsigned int a = remap[job.indexes[i]];
		const unsigned int b = remap[job.indexes[i % 3 == 2 ? i - 2 : i + 1]];
		edges[i] = ( (uint64_t)a << 32 ) | b;
	}
	std::vector<uint64_t> sorted( edges );
	std::sort( sorted.begin(), sorted.end() );
	std::vector<unsigned char> open( numVerts, 0 );
	for ( size_t i = 0; i < edges.size(); i++ ) {
		if ( !std::binary_search( sorted.begin(), sorted.end(), ( edges[i] << 32 ) | ( edges[i] >> 32 ) ) ) {
			open[edges[i] >> 32] = 1;
			open[edges[i] & 0xffffffffu] = 1;
		}
	}
	locks.resize( numVerts );
	for ( size_t i = 0; i < numVerts; i++ ) {
		locks[i] = open[remap[i]] ? (unsigned char)meshopt_SimplifyVertex_Lock : 0;
	}
}

// must not use common, idStr or the frame memory: it runs on the thread
static void VK_ClusterLod_Build( const vkClusterJob_t &job, vkClusterResult_t &out ) {
	const size_t numVerts = job.vertexes.size() / VKC_FLOATS;
	const size_t stride = VKC_FLOATS * sizeof( float );
	out.numFull = 0;
	for ( size_t i = 0; i < job.indexes.size(); i++ ) {
		if ( job.indexes[i] >= numVerts ) {
			return;
		}
	}
	std::vector<unsigned char> locks;
	VK_ClusterLod_LockBorders( job, numVerts, locks );

	clodConfig config = clodDefaultConfig( VK_MESHLET_MAX_TRIS );
	config.max_vertices = VK_MESHLET_MAX_VERTS;
	// texture stretching counts in full: these surfaces are mostly texture, and it must not be seen sliding
	config.simplify_error_clamped = false;
	config.simplify_fallback_sloppy = false;	// it ignores texture coordinates

	// colors choose between texture layers on some surfaces
	const float weights[9] = { 0.25f, 0.25f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
	clodMesh mesh;
	memset( &mesh, 0, sizeof( mesh ) );
	mesh.indices = job.indexes.data();
	mesh.index_count = job.indexes.size();
	mesh.vertex_count = numVerts;
	mesh.vertex_positions = job.vertexes.data();
	mesh.vertex_positions_stride = stride;
	mesh.vertex_attributes = job.vertexes.data() + 3;
	mesh.vertex_attributes_stride = stride;
	mesh.vertex_lock = locks.data();
	mesh.attribute_weights = weights;
	mesh.attribute_count = 9;
	mesh.attribute_protect_mask = 3;	// texture seams stay where they are

	std::vector<clodBounds> groups;
	clodBuild( config, mesh, [&]( clodGroup group, const clodCluster *clusters, size_t count ) -> int {
		for ( size_t i = 0; i < count; i++ ) {
			const clodCluster &c = clusters[i];
			unsigned int verts[VK_MESHLET_MAX_VERTS];
			unsigned char tris[VK_MESHLET_MAX_TRIS * 3];
			const size_t clusterVerts = clodLocalIndices( verts, tris, c.indices, c.index_count );
			VK_AppendMeshlet( job.vertexes.data(), stride, numVerts, verts, (unsigned int)clusterVerts, tris, (unsigned int)( c.index_count / 3 ), out.data );
			vkGpuMeshlet_t &g = out.data.meshlets.back();
			// the same numbers end up in the clusters of this group and in the ones made from it, so both decide alike
			memcpy( g.parentSphere, group.simplified.center, sizeof( float ) * 3 );
			g.parentSphere[3] = group.simplified.radius;
			g.parentError = Min( group.simplified.error, 1e30f );
			if ( c.refined < 0 ) {
				g.lodError = -1.0f;
				out.numFull++;		// the library hands these out before all others
			} else {
				const clodBounds &own = groups[c.refined];
				memcpy( g.lodSphere, own.center, sizeof( float ) * 3 );
				g.lodSphere[3] = own.radius;
				g.lodError = own.error;
			}
			if ( out.levelTris.size() <= (size_t)group.depth ) {
				out.levelTris.resize( group.depth + 1, 0 );
			}
			out.levelTris[group.depth] += (uint32_t)( c.index_count / 3 );
		}
		groups.push_back( group.simplified );
		return (int)groups.size() - 1;
	} );
}

static void VK_ClusterLod_Thread( void ) {
	std::unique_lock<std::mutex> guard( vkcThread.lock );
	for ( ;; ) {
		while ( !vkcThread.quit && vkcThread.todo.empty() && vkcThread.levels.empty() ) {
			vkcThread.wake.wait( guard );
		}
		if ( vkcThread.quit ) {
			return;
		}
		const bool plain = !vkcThread.todo.empty();
		std::deque<vkClusterJob_t *> &queue = plain ? vkcThread.todo : vkcThread.levels;
		vkClusterJob_t *job = queue.front();
		queue.pop_front();
		guard.unlock();
		vkClusterResult_t *result = new vkClusterResult_t;
		result->slot = job->slot;
		result->ticket = job->ticket;
		result->numFull = 0;
		const int start = Sys_Milliseconds();
		if ( plain ) {
			VK_ComputeMeshlets( job->vertexes.data(), job->vertexes.size() / VKC_FLOATS, job->indexes.data(), job->indexes.size(), result->data,
				VKC_FLOATS * sizeof( float ) );
		} else {
			VK_ClusterLod_Build( *job, *result );
		}
		result->msec = Sys_Milliseconds() - start;
		const bool again = plain && job->levels;
		if ( !again ) {
			delete job;
		}
		guard.lock();
		if ( again ) {
			vkcThread.levels.push_back( job );
		}
		vkcThread.done.push_back( result );
	}
}

static void VK_ClusterLod_StopThread( void ) {
	{
		std::lock_guard<std::mutex> guard( vkcThread.lock );
		vkcThread.quit = true;
	}
	vkcThread.wake.notify_all();
	if ( vkcThread.thread.joinable() ) {
		vkcThread.thread.join();
	}
	for ( size_t i = 0; i < vkcThread.todo.size(); i++ ) {
		delete vkcThread.todo[i];
	}
	for ( size_t i = 0; i < vkcThread.levels.size(); i++ ) {
		delete vkcThread.levels[i];
	}
	for ( size_t i = 0; i < vkcThread.done.size(); i++ ) {
		delete vkcThread.done[i];
	}
	vkcThread.todo.clear();
	vkcThread.levels.clear();
	vkcThread.done.clear();
	vkcThread.quit = false;
}

void VK_ClusterLod_Init( void ) {
	VK_ClusterLod_StopThread();
}

void VK_ClusterLod_Shutdown( void ) {
	VK_ClusterLod_StopThread();
}

bool VK_ClusterLod_Enabled( void ) {
	return r_vkClusterLod.GetBool();
}

bool VK_ClusterLod_Wanted( const drawSurf_t *surf, int numIndexes ) {
	if ( !r_vkClusterLod.GetBool() || numIndexes / 3 < r_vkClusterLodMinTriangles.GetInteger() ) {
		return false;
	}
	// the view weapon always draws in full, screens are flat
	return surf->space && !surf->space->weaponDepthHack && !surf->space->q4SuppressLOD && surf->material && !surf->material->HasGui();
}

void VK_ClusterLod_Request( int slot, uint32_t ticket, const idDrawVert *verts, int numVerts, const uint32_t *indexes, int numIndexes, bool levels ) {
	vkClusterJob_t *job = new vkClusterJob_t;
	job->slot = slot;
	job->ticket = ticket;
	job->levels = levels;
	job->indexes.assign( indexes, indexes + numIndexes );
	job->vertexes.resize( (size_t)numVerts * VKC_FLOATS );
	float *out = job->vertexes.data();
	for ( int i = 0; i < numVerts; i++, out += VKC_FLOATS ) {
		const idDrawVert &v = verts[i];
		out[0] = v.xyz[0];
		out[1] = v.xyz[1];
		out[2] = v.xyz[2];
		out[3] = v.st[0];
		out[4] = v.st[1];
		out[5] = v.normal[0];
		out[6] = v.normal[1];
		out[7] = v.normal[2];
		for ( int k = 0; k < 4; k++ ) {
			out[8 + k] = v.color[k] * ( 1.0f / 255.0f );
		}
	}
	{
		std::lock_guard<std::mutex> guard( vkcThread.lock );
		vkcThread.todo.push_back( job );
	}
	if ( !vkcThread.thread.joinable() ) {
		vkcThread.thread = std::thread( VK_ClusterLod_Thread );
	}
	vkcThread.wake.notify_all();
}

// the mesh was freed (a level change frees them all): don't spend time on it. One already being worked on is thrown away
// by VK_Scene_SetMeshlets.
void VK_ClusterLod_Cancel( uint32_t ticket ) {
	if ( !ticket ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkcThread.lock );
	std::deque<vkClusterJob_t *> *queues[2] = { &vkcThread.todo, &vkcThread.levels };
	for ( int i = 0; i < 2; i++ ) {
		for ( std::deque<vkClusterJob_t *>::iterator it = queues[i]->begin(); it != queues[i]->end(); ++it ) {
			if ( ( *it )->ticket == ticket ) {
				delete *it;
				queues[i]->erase( it );
				return;
			}
		}
	}
}

void VK_ClusterLod_Collect( void ) {
	std::vector<vkClusterResult_t *> done;
	{
		std::lock_guard<std::mutex> guard( vkcThread.lock );
		// a few per frame, so that uploading them is not felt
		size_t bytes = 0, count = 0;
		while ( count < vkcThread.done.size() && bytes < 4 * 1024 * 1024 ) {
			const vkMeshletData_t &data = vkcThread.done[count]->data;
			bytes += data.meshlets.size() * sizeof( vkGpuMeshlet_t ) + ( data.verts.size() + data.tris.size() ) * sizeof( uint32_t );
			count++;
		}
		done.assign( vkcThread.done.begin(), vkcThread.done.begin() + count );
		vkcThread.done.erase( vkcThread.done.begin(), vkcThread.done.begin() + count );
	}
	for ( size_t i = 0; i < done.size(); i++ ) {
		vkClusterResult_t *result = done[i];
		// a mesh that has no coarser levels keeps its plain meshlets
		if ( result->levelTris.empty() || result->data.meshlets.size() > result->numFull ) {
			VK_Scene_SetMeshlets( result->slot, result->ticket, result->data, result->numFull );
		}
		if ( r_vkShowClusterLod.GetBool() && !result->levelTris.empty() ) {
			idStr levels;
			for ( size_t l = 0; l < result->levelTris.size(); l++ ) {
				levels += va( " %u", result->levelTris[l] );
			}
			common->Printf( "cluster LOD: slot %d,%s triangles, %d + %d clusters, %d ms\n", result->slot, levels.c_str(), (int)result->numFull,
				(int)( result->data.meshlets.size() - result->numFull ), result->msec );
		}
		delete result;
	}
}

// pixels one unit covers at distance 1, over the pixels an error may cover
float VK_ClusterLod_ViewScale( const viewDef_t *view, int renderWidth ) {
	// projectionMatrix[0] is cot( fov_x / 2 )
	return fabsf( view->projectionMatrix[0] ) * renderWidth * 0.5f / Max( r_vkClusterLodPixels.GetFloat(), 0.1f );
}
// End of Code Modification - Cluster LOD /////////////////////////////////////////////////////////////
