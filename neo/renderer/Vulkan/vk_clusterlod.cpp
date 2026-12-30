/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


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
#include <memory>
#include <vector>
#include <meshoptimizer.h>
#define CLUSTERLOD_IMPLEMENTATION
#include <clusterlod.h>

// before idlib, whose macros the standard headers do not survive
#include "renderer/Vulkan/vk_workerthread.h"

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

// a copy, the vertex cache may free or reuse the block
struct vkClusterSource_t {
	std::vector<float>			vertexes;	// VKC_FLOATS each
	std::vector<unsigned int>	indexes;
};

struct vkClusterJob_t {
	int							slot;
	uint32_t					ticket;
	bool						levels;		// the coarser versions as well, not only the plain meshlets
	std::shared_ptr<const vkClusterSource_t>	source;
	// result
	vkMeshletData_t				data;
	uint32_t					numFull;	// 0 = plain meshlets
	std::vector<uint32_t>		levelTris;
	int							msec;
};

/*
====================
VK_ClusterLod_LockBorders

	Vertexes on an open edge of the mesh: another surface may continue there, and it knows nothing of this one's levels
====================
*/
static void VK_ClusterLod_LockBorders( const vkClusterSource_t &source, size_t numVerts, std::vector<unsigned char> &locks ) {
	const size_t stride = VKC_FLOATS * sizeof( float );
	std::vector<unsigned int> remap( numVerts );
	meshopt_generatePositionRemap( remap.data(), source.vertexes.data(), numVerts, stride );
	std::vector<uint64_t> edges( source.indexes.size() );
	for ( size_t i = 0; i < source.indexes.size(); i++ ) {
		const unsigned int a = remap[source.indexes[i]];
		const unsigned int b = remap[source.indexes[i % 3 == 2 ? i - 2 : i + 1]];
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

/*
====================
VK_ClusterLod_Build

	Must not use common, idStr or the frame memory: it runs on the thread
====================
*/
static void VK_ClusterLod_Build( vkClusterJob_t &job ) {
	const vkClusterSource_t &source = *job.source;
	const size_t numVerts = source.vertexes.size() / VKC_FLOATS;
	const size_t stride = VKC_FLOATS * sizeof( float );
	job.numFull = 0;
	for ( size_t i = 0; i < source.indexes.size(); i++ ) {
		if ( source.indexes[i] >= numVerts ) {
			return;
		}
	}
	std::vector<unsigned char> locks;
	VK_ClusterLod_LockBorders( source, numVerts, locks );

	clodConfig config = clodDefaultConfig( VK_MESHLET_MAX_TRIS );
	config.max_vertices = VK_MESHLET_MAX_VERTS;
	// texture stretching counts in full: these surfaces are mostly texture, and it must not be seen sliding
	config.simplify_error_clamped = false;
	config.simplify_fallback_sloppy = false;	// it ignores texture coordinates

	// colors choose between texture layers on some surfaces
	const float weights[9] = { 0.25f, 0.25f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
	clodMesh mesh;
	memset( &mesh, 0, sizeof( mesh ) );
	mesh.indices = source.indexes.data();
	mesh.index_count = source.indexes.size();
	mesh.vertex_count = numVerts;
	mesh.vertex_positions = source.vertexes.data();
	mesh.vertex_positions_stride = stride;
	mesh.vertex_attributes = source.vertexes.data() + 3;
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
			VK_AppendMeshlet( source.vertexes.data(), stride, numVerts, verts, (unsigned int)clusterVerts, tris, (unsigned int)( c.index_count / 3 ), job.data );
			vkGpuMeshlet_t &g = job.data.meshlets.back();
			// the same numbers end up in the clusters of this group and in the ones made from it, so both decide alike
			memcpy( g.parentSphere, group.simplified.center, sizeof( float ) * 3 );
			g.parentSphere[3] = group.simplified.radius;
			g.parentError = Min( group.simplified.error, 1e30f );
			if ( c.refined < 0 ) {
				g.lodError = -1.0f;
				job.numFull++;		// the library hands these out before all others
			} else {
				const clodBounds &own = groups[c.refined];
				memcpy( g.lodSphere, own.center, sizeof( float ) * 3 );
				g.lodSphere[3] = own.radius;
				g.lodError = own.error;
			}
			if ( job.levelTris.size() <= (size_t)group.depth ) {
				job.levelTris.resize( group.depth + 1, 0 );
			}
			job.levelTris[group.depth] += (uint32_t)( c.index_count / 3 );
		}
		groups.push_back( group.simplified );
		return (int)groups.size() - 1;
	} );
}

/*
====================
VK_ClusterLod_Work
====================
*/
static void VK_ClusterLod_Work( vkClusterJob_t &job ) {
	const int start = Sys_Milliseconds();
	if ( job.levels ) {
		VK_ClusterLod_Build( job );
	} else {
		const vkClusterSource_t &source = *job.source;
		VK_ComputeMeshlets( source.vertexes.data(), source.vertexes.size() / VKC_FLOATS, source.indexes.data(), source.indexes.size(), job.data, VKC_FLOATS * sizeof( float ) );
	}
	job.msec = Sys_Milliseconds() - start;
	job.source.reset();
}

static idVkWorkerThread<vkClusterJob_t> clusterThread( VK_ClusterLod_Work );

/*
====================
VK_ClusterLod_Init
====================
*/
void VK_ClusterLod_Init( void ) {
	clusterThread.Stop();
}

/*
====================
VK_ClusterLod_Shutdown
====================
*/
void VK_ClusterLod_Shutdown( void ) {
	clusterThread.Stop();
}

/*
====================
VK_ClusterLod_Enabled
====================
*/
bool VK_ClusterLod_Enabled( void ) {
	return r_vkClusterLod.GetBool();
}

/*
====================
VK_ClusterLod_Wanted
====================
*/
bool VK_ClusterLod_Wanted( const drawSurf_t *surf, int numIndexes ) {
	if ( !r_vkClusterLod.GetBool() || numIndexes / 3 < r_vkClusterLodMinTriangles.GetInteger() ) {
		return false;
	}
	// the view weapon always draws in full, screens are flat
	return surf->space && !surf->space->weaponDepthHack && !surf->space->q4SuppressLOD && surf->material && !surf->material->HasGui();
}

/*
====================
VK_ClusterLod_Request

	Two jobs that share one copy of the mesh. The levels wait until no mesh is without its plain meshlets.
====================
*/
void VK_ClusterLod_Request( int slot, uint32_t ticket, const idDrawVert *verts, int numVerts, const uint32_t *indexes, int numIndexes, bool levels ) {
	std::shared_ptr<vkClusterSource_t> source = std::make_shared<vkClusterSource_t>();
	source->indexes.assign( indexes, indexes + numIndexes );
	source->vertexes.resize( (size_t)numVerts * VKC_FLOATS );
	float *out = source->vertexes.data();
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
	for ( int i = 0; i < ( levels ? 2 : 1 ); i++ ) {
		vkClusterJob_t *job = new vkClusterJob_t;
		job->slot = slot;
		job->ticket = ticket;
		job->levels = i == 1;
		job->source = source;
		job->numFull = 0;
		clusterThread.Add( job, job->levels );
	}
}

/*
====================
VK_ClusterLod_Cancel

	The mesh was freed (a level change frees them all): don't spend time on it. One already being worked on is thrown away
	by VK_Scene_SetMeshlets.
====================
*/
void VK_ClusterLod_Cancel( uint32_t ticket ) {
	if ( !ticket ) {
		return;
	}
	clusterThread.Cancel( [ticket]( const vkClusterJob_t &job ) { return job.ticket == ticket; } );
}

/*
====================
VK_ClusterLod_Collect
====================
*/
void VK_ClusterLod_Collect( void ) {
	// a few per frame, so that uploading them is not felt
	size_t bytes = 0;
	while ( bytes < 4 * 1024 * 1024 ) {
		vkClusterJob_t *job = clusterThread.Finished();
		if ( !job ) {
			break;
		}
		const vkMeshletData_t &data = job->data;
		bytes += data.meshlets.size() * sizeof( vkGpuMeshlet_t ) + ( data.verts.size() + data.tris.size() ) * sizeof( uint32_t );
		// a mesh that has no coarser levels keeps its plain meshlets
		if ( !job->levels || job->data.meshlets.size() > job->numFull ) {
			VK_Scene_SetMeshlets( job->slot, job->ticket, job->data, job->numFull );
		}
		if ( r_vkShowClusterLod.GetBool() && !job->levelTris.empty() ) {
			idStr levels;
			for ( size_t l = 0; l < job->levelTris.size(); l++ ) {
				levels += va( " %u", job->levelTris[l] );
			}
			common->Printf( "cluster LOD: slot %d,%s triangles, %d + %d clusters, %d ms\n", job->slot, levels.c_str(), (int)job->numFull,
				(int)( job->data.meshlets.size() - job->numFull ), job->msec );
		}
		delete job;
	}
}

/*
====================
VK_ClusterLod_ViewScale

	Pixels one unit covers at distance 1, over the pixels an error may cover
====================
*/
float VK_ClusterLod_ViewScale( const viewDef_t *view, int renderWidth ) {
	// projectionMatrix[0] is cot( fov_x / 2 )
	return fabsf( view->projectionMatrix[0] ) * renderWidth * 0.5f / Max( r_vkClusterLodPixels.GetFloat(), 0.1f );
}
