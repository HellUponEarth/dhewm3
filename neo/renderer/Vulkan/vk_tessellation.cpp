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

// Code Modification - Displacement Tessellation //////////////////////////////////////////////////////
//
// Software (compute shader) tessellation with height map displacement (r_vkTessellation). The renderer
// has no hardware tessellation stage (the visibility buffer is drawn by mesh shaders), so the subdivision
// is done by two compute passes in the scene upload pass, the same way GPU deformation works: for each
// static surface near the camera whose material has a height map (idMaterial::GetDisplacementImage), the
// GPU scene hands the view a dynamic copy whose vertexes and indexes are reserved at the end of this view's
// dynamic pool, and tess_vertices.comp / tess_indexes.comp fill them. Culling, the visibility buffer, the
// material pass, the ray tracing world (shadows, GI, reflections) and the path tracer all read that copy,
// so silhouettes, contact shadows and ray traced shadows show the real depth.
//
// Level of detail: one subdivision level per surface and view, from the surface's average edge length,
// its distance and the screen resolution (about r_vkTessPixels pixels per small edge), limited by the
// height map's resolution (no more than one vertex per texel), by r_vkTessMaxLevel and by the triangle
// budget r_vkTessMaxTriangles (nearest surfaces first get what they asked for, later ones less). The level
// keeps its last value while the wanted one stays within 25 percent, so it doesn't flicker. The displacement
// fades out towards r_vkTessDistance, beyond which the original geometry is drawn.
//
// Cracks: the CPU marks edges and vertexes "pinned" once per static geometry (topology pool): edges not
// shared by exactly two triangles of the index list (open borders, UV seams and hard edges, where the two
// sides have different vertexes). Those are not displaced; see tess_common.glsl for why the rest is crack
// free.
//
// Fixes after the first test in game: by default the displacement only goes into the surface (the highest
// point of the height map stays where the surface was, r_vkTessOutward), polygonOffset overlays are never
// displaced, and a vertex moves at most r_vkTessMaxRelative of its shortest edge (thin models keep their shape).
//
// Cost: GPU one invocation per output vertex (a height map fetch, 60 bytes written) and per output triangle
// (12 bytes), plus the per frame BLAS build of the displaced copies (like other dynamic geometry); memory up
// to about 85 bytes per output triangle in the dynamic pool (r_vkTessMaxTriangles 1M: about 85 MB per view).
// CPU: the topology of a geometry once (an edge map), then a few hundred instructions per surface and view.
// On by default (user decision); with r_vkTessellation 0 nothing of this runs and no height map is loaded.
//
// Limits: static geometry only (world, func_static and static models; skinned characters are not
// displaced); one level per surface; decals, alpha tested and translucent surfaces are not displaced.

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>
#include <algorithm>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// defined in RenderCommon.cpp (texture matrix and clamped color of an interaction stage)
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

idCVar r_vkTessellation( "r_vkTessellation", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"compute shader tessellation with height map displacement of materials with a displacementMap (or a heightmap() bump map, r_vkTessAuto)" );
idCVar r_vkTessPixels( "r_vkTessPixels", "8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"target length in pixels of a tessellated edge (smaller = more triangles)", 1.0f, 256.0f );
idCVar r_vkTessMaxLevel( "r_vkTessMaxLevel", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most subdivisions of a base triangle edge (level n makes n * n triangles)", 2, 64 );
idCVar r_vkTessMaxTriangles( "r_vkTessMaxTriangles", "1000000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most tessellated triangles per view (about 85 bytes of GPU memory each)", 1024, 16000000 );
idCVar r_vkTessDistance( "r_vkTessDistance", "1536", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance in world units beyond which surfaces are not displaced (the last quarter fades out)" );
idCVar r_vkTessScale( "r_vkTessScale", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of every material's displacement depth" );
idCVar r_vkTessEdgeFade( "r_vkTessEdgeFade", "0.15", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of a triangle over which the displacement fades in next to edges that can't move (borders, seams)", 0.0f, 1.0f );
idCVar r_vkTessTopologyMB( "r_vkTessTopologyMB", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"size of the pool of edge flags and limits of tessellated geometry in MB (16 bytes per base triangle, needs vid_restart)", 1, 1024 );
// Code Modification - Displacement Tessellation Fixes: found in game (Mars City). Pushing walls outwards covered
// the grilles and trims modelled flat on them, and thin models (hanging cables) swelled to twice their width.
idCVar r_vkTessOutward( "r_vkTessOutward", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = displace by ( height - bias ) as the material says, out of the surface too; 0 = the highest point stays on the original surface and everything else goes into it, so details modelled on top of a wall stay visible" );
idCVar r_vkTessMaxRelative( "r_vkTessMaxRelative", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most displacement at a vertex as a share of its shortest edge, so thin models (cables, pipes, trims) keep their shape", 0.0f, 16.0f );
// End of Code Modification - Displacement Tessellation Fixes

typedef struct {
	uint32_t	total;
	uint32_t	numJobs;
	uint32_t	groupsX;
	uint32_t	pad;
} vkTessPush_t;

// what the topology pass found out about a static geometry slot
typedef struct {
	vkRange_t	range;			// in the topology pool (four words per base triangle, see VK_Tess_Topology)
	float		avgEdge;		// average object space edge length
	float		avgEdgeST;		// average texture space edge length (st units)
	uint32_t	numTris;
} vkTessTopology_t;

typedef struct {
	int			level;
	uint64_t	serial;
} vkTessLevel_t;

static struct {
	bool						initialized;
	nvrhi::ShaderHandle			vertexShader;
	nvrhi::ShaderHandle			indexShader;
	nvrhi::BindingLayoutHandle	layout;
	nvrhi::ComputePipelineHandle	vertexPipeline;
	nvrhi::ComputePipelineHandle	indexPipeline;

	// topology pool: persistent, one word per base triangle of every tessellated static geometry
	nvrhi::BufferHandle			topology;
	vkRangeAllocator			topologyAlloc;
	bool						topologyFullWarned;
	std::unordered_map<int, vkTessTopology_t>	slots;

	// level hysteresis: ( slot, space ) -> level
	std::unordered_map<uint64_t, vkTessLevel_t>	levels;

	// this view
	const viewDef_t *			view;
	idVec3						viewOrigin;
	float						pixelsPerUnit;	// at distance 1
	uint32_t					viewTriangles;	// tessellated triangles so far
	float						maxOffset;		// largest displacement of the view (decal tolerance)
	std::vector<vkTessJob_t>	jobs;
	uint32_t					totalVertexes;
	uint32_t					totalTriangles;

	nvrhi::BufferHandle			jobBuffer;
	uint64_t					jobCapacity;
	nvrhi::BindingSetHandle		set;
	const void *				setKey[6];
	bool						ready;
} vkt;

void VK_Tess_Init( void ) {
	vkt.initialized = false;
	vkt.ready = false;
	vkt.set = nullptr;
	memset( vkt.setKey, 0, sizeof( vkt.setKey ) );
	vkt.jobCapacity = 0;
	vkt.slots.clear();
	vkt.levels.clear();
	vkt.jobs.clear();
	vkt.topologyFullWarned = false;

	const vkShaderBinary_t *vbin = VK_FindShaderBinary( "tess_vertices.comp" );
	const vkShaderBinary_t *ibin = VK_FindShaderBinary( "tess_indexes.comp" );
	if ( !vbin || !ibin ) {
		common->Warning( "Vulkan: the tessellation shaders are missing" );
		return;
	}
	vkt.vertexShader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), vbin->code, vbin->size );
	vkt.indexShader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), ibin->code, ibin->size );

	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( int i = 0; i < 4; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkTessPush_t ) ) );
	vkt.layout = vkr.device->createBindingLayout( layout );
	if ( !vkt.layout || !vkt.vertexShader || !vkt.indexShader ) {
		common->Warning( "Vulkan: the tessellation pipelines failed" );
		return;
	}
	vkt.vertexPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkt.vertexShader )
		.addBindingLayout( vkt.layout ).addBindingLayout( VK_BindlessLayout() ) );
	vkt.indexPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkt.indexShader )
		.addBindingLayout( vkt.layout ).addBindingLayout( VK_BindlessLayout() ) );
	if ( !vkt.vertexPipeline || !vkt.indexPipeline ) {
		common->Warning( "Vulkan: the tessellation pipelines failed" );
		return;
	}

	uint32_t words = (uint32_t)r_vkTessTopologyMB.GetInteger() * ( 1024 * 1024 / 4 );
	nvrhi::BufferDesc desc;
	desc.byteSize = (uint64_t)words * sizeof( uint32_t );
	desc.structStride = sizeof( uint32_t );
	desc.debugName = "tessellation topology";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;	// shared by passes in different command lists (vk_local.h)
	vkt.topology = vkr.device->createBuffer( desc );
	if ( !vkt.topology ) {
		common->Warning( "Vulkan: the tessellation topology pool failed" );
		return;
	}
	vkt.topologyAlloc.Init( words );
	vkt.initialized = true;
}

void VK_Tess_Shutdown( void ) {
	vkt.initialized = false;
	vkt.ready = false;
	vkt.set = nullptr;
	memset( vkt.setKey, 0, sizeof( vkt.setKey ) );
	vkt.jobBuffer = nullptr;
	vkt.jobCapacity = 0;
	vkt.topology = nullptr;
	vkt.slots.clear();
	vkt.levels.clear();
	vkt.jobs.clear();
	vkt.vertexPipeline = nullptr;
	vkt.indexPipeline = nullptr;
	vkt.layout = nullptr;
	vkt.vertexShader = nullptr;
	vkt.indexShader = nullptr;
}

// the vertex cache freed a static slot and no frame reads it any more
void VK_Tess_FreeSlot( int slot ) {
	std::unordered_map<int, vkTessTopology_t>::iterator it = vkt.slots.find( slot );
	if ( it == vkt.slots.end() ) {
		return;
	}
	vkt.topologyAlloc.Free( it->second.range );
	vkt.slots.erase( it );
}

bool VK_Tess_Wanted( const drawSurf_t *surf ) {
	if ( !vkt.initialized || !r_vkTessellation.GetBool() || !surf->material || !surf->space || !vkt.view ) {
		return false;
	}
	const idMaterial *material = surf->material;
	if ( material->Coverage() != MC_OPAQUE || material->GetGpuDeform() != GPUDEFORM_NONE ) {
		return false;	// alpha tested edges and wind deformation keep their own paths
	}
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	// Code Modification - Displacement Tessellation Fixes: overlay meshes (grilles, trims, signs) sit on another
	// surface and must stay flat on it
	if ( material->TestMaterialFlag( MF_POLYGONOFFSET ) ) {
		return false;
	}
	// End of Code Modification - Displacement Tessellation Fixes
	return material->HasDisplacement();
}

// Code Modification - Displacement Tessellation Fixes: the height that stays on the surface (1 = only inwards)
static float VK_Tess_Bias( const idMaterial *material ) {
	return r_vkTessOutward.GetBool() ? material->GetDisplacementBias() : 1.0f;
}
// End of Code Modification - Displacement Tessellation Fixes

float VK_Tess_MaxOffset( const idMaterial *material ) {
	float scale = material->GetDisplacementScale() * Max( 0.0f, r_vkTessScale.GetFloat() );
	float bias = VK_Tess_Bias( material );	// Code Modification - Displacement Tessellation Fixes
	return scale * Max( bias, 1.0f - bias );
}

void VK_Tess_BeginView( const viewDef_t *view ) {
	vkt.view = view;
	vkt.jobs.clear();
	vkt.viewTriangles = 0;
	vkt.totalVertexes = 0;
	vkt.totalTriangles = 0;
	vkt.maxOffset = 0.0f;
	vkt.ready = false;
	if ( !view ) {
		return;
	}
	vkt.viewOrigin = view->renderView.vieworg;
	// projectionMatrix[0] is cot( fov_x / 2 ): half the viewport width in pixels per unit at distance 1
	float width = (float)( view->viewport.x2 - view->viewport.x1 + 1 );
	vkt.pixelsPerUnit = fabsf( view->projectionMatrix[0] ) * width * 0.5f;
	// drop the hysteresis of surfaces not seen for a while
	if ( vkt.levels.size() > 8192 ) {
		for ( std::unordered_map<uint64_t, vkTessLevel_t>::iterator it = vkt.levels.begin(); it != vkt.levels.end(); ) {
			if ( it->second.serial + 60 < vkr.frameSerial ) {
				it = vkt.levels.erase( it );
			} else {
				++it;
			}
		}
	}
}

// the topology of a static slot: pinned edges and corners of every base triangle, average edge lengths
static const vkTessTopology_t *VK_Tess_Topology( int slot, const idDrawVert *verts, int numVerts, const glIndex_t *indexes, int numIndexes ) {
	std::unordered_map<int, vkTessTopology_t>::iterator it = vkt.slots.find( slot );
	if ( it != vkt.slots.end() ) {
		return &it->second;
	}
	uint32_t numTris = (uint32_t)( numIndexes / 3 );
	vkTessTopology_t topo;
	memset( &topo, 0, sizeof( topo ) );
	if ( numTris == 0 || !vkt.topologyAlloc.Alloc( numTris * VK_TESS_TOPOLOGY_WORDS, topo.range ) ) {
		if ( numTris && !vkt.topologyFullWarned ) {
			common->Warning( "Vulkan: tessellation topology pool is full, raise r_vkTessTopologyMB" );
			vkt.topologyFullWarned = true;
		}
		return NULL;
	}
	topo.numTris = numTris;

	// edges by their (unordered) vertex pair: an edge with exactly two triangles is interior
	std::unordered_map<uint64_t, int> edgeCount;
	edgeCount.reserve( numTris * 3 );
	for ( uint32_t t = 0; t < numTris; t++ ) {
		for ( int e = 0; e < 3; e++ ) {
			uint32_t a = (uint32_t)indexes[t * 3 + e];
			uint32_t b = (uint32_t)indexes[t * 3 + ( e + 1 ) % 3];
			uint64_t key = a < b ? ( (uint64_t)a << 32 | b ) : ( (uint64_t)b << 32 | a );
			edgeCount[key]++;
		}
	}
	std::vector<uint8_t> pinnedVertex( numVerts, 0 );
	std::vector<uint32_t> words( numTris * VK_TESS_TOPOLOGY_WORDS, 0 );
	// Code Modification - Displacement Tessellation Fixes: the shortest edge at each vertex (index topology), the
	// scale of the displacement limit there. A per vertex value interpolated along an edge from its two corners
	// only, so both copies of a shared edge vertex get the same limit and no crack opens.
	std::vector<float> shortestEdge( numVerts, idMath::INFINITY );
	// End of Code Modification - Displacement Tessellation Fixes
	double edgeSum = 0.0, stSum = 0.0;
	for ( uint32_t t = 0; t < numTris; t++ ) {
		for ( int e = 0; e < 3; e++ ) {
			uint32_t a = (uint32_t)indexes[t * 3 + e];
			uint32_t b = (uint32_t)indexes[t * 3 + ( e + 1 ) % 3];
			uint64_t key = a < b ? ( (uint64_t)a << 32 | b ) : ( (uint64_t)b << 32 | a );
			if ( a < (uint32_t)numVerts && b < (uint32_t)numVerts ) {
				// Code Modification - Displacement Tessellation Fixes
				float len = ( verts[a].xyz - verts[b].xyz ).Length();
				shortestEdge[a] = Min( shortestEdge[a], len );
				shortestEdge[b] = Min( shortestEdge[b], len );
				// End of Code Modification - Displacement Tessellation Fixes
			}
			if ( edgeCount[key] != 2 ) {
				words[t * VK_TESS_TOPOLOGY_WORDS] |= 1u << e;
				if ( a < (uint32_t)numVerts ) {
					pinnedVertex[a] = 1;
				}
				if ( b < (uint32_t)numVerts ) {
					pinnedVertex[b] = 1;
				}
			}
			if ( a < (uint32_t)numVerts && b < (uint32_t)numVerts ) {
				edgeSum += ( verts[a].xyz - verts[b].xyz ).Length();
				stSum += ( verts[a].st - verts[b].st ).Length();
			}
		}
	}
	for ( uint32_t t = 0; t < numTris; t++ ) {
		for ( int c = 0; c < 3; c++ ) {
			uint32_t v = (uint32_t)indexes[t * 3 + c];
			if ( v >= (uint32_t)numVerts || pinnedVertex[v] ) {
				words[t * VK_TESS_TOPOLOGY_WORDS] |= 8u << c;
			}
			// Code Modification - Displacement Tessellation Fixes: corner c's shortest edge (world units, model scale 1)
			float shortest = v < (uint32_t)numVerts && shortestEdge[v] < idMath::INFINITY ? shortestEdge[v] : 0.0f;
			memcpy( &words[t * VK_TESS_TOPOLOGY_WORDS + 1 + c], &shortest, sizeof( float ) );
			// End of Code Modification - Displacement Tessellation Fixes
		}
	}
	topo.avgEdge = (float)( edgeSum / ( numTris * 3.0 ) );
	topo.avgEdgeST = (float)( stSum / ( numTris * 3.0 ) );
	// uploads are recorded into the frame list, which executes in front of the frame graph
	VK_FrameList()->writeBuffer( vkt.topology, words.data(), words.size() * sizeof( uint32_t ), (uint64_t)topo.range.first * sizeof( uint32_t ) );
	vkt.slots[slot] = topo;
	return &vkt.slots[slot];
}

// the bump stage's texture matrix: the height map is in the bump map's texture space
static void VK_Tess_HeightMatrix( const drawSurf_t *surf, float out[2][4] ) {
	idVec4 matrix[2] = { idVec4( 1, 0, 0, 0 ), idVec4( 0, 1, 0, 0 ) };
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	for ( int i = 0; i < material->GetNumStages() && regs; i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( stage->lighting == SL_BUMP && regs[stage->conditionRegister] ) {
			idImage *image = NULL;
			R_SetDrawInteraction( stage, regs, &image, matrix, NULL );
			break;
		}
	}
	for ( int r = 0; r < 2; r++ ) {
		for ( int c = 0; c < 4; c++ ) {
			out[r][c] = matrix[r][c];
		}
	}
}

/*
=====================
VK_Tess_Plan

Decides whether and how finely a static surface is tessellated in this view. Fills the job (except the
output ranges, which VK_Tess_AddJob sets) and returns the level, 0 = draw the original geometry.
=====================
*/
int VK_Tess_Plan( const drawSurf_t *surf, int slot, const idBounds &localBounds, const void *verts, int numVerts,
		const void *indexes, int numIndexes, uint32_t heightTexture, int heightWidth, int heightHeight, vkTessJob_t &job ) {
	const viewEntity_t *space = surf->space;
	// distance from the eye to the surface (object space: Doom 3 models are rotated and moved, not scaled)
	idVec3 localEye;
	R_GlobalPointToLocal( space->modelMatrix, vkt.viewOrigin, localEye );
	idVec3 closest;
	for ( int i = 0; i < 3; i++ ) {
		closest[i] = idMath::ClampFloat( localBounds[0][i], localBounds[1][i], localEye[i] );
	}
	float dist = ( closest - localEye ).Length();
	float maxDist = Max( 1.0f, r_vkTessDistance.GetFloat() );
	if ( dist >= maxDist ) {
		return 0;
	}
	const vkTessTopology_t *topo = VK_Tess_Topology( slot, (const idDrawVert *)verts, numVerts, (const glIndex_t *)indexes, numIndexes );
	if ( !topo || topo->avgEdge <= 0.0f ) {
		return 0;
	}

	VK_Tess_HeightMatrix( surf, job.heightMatrix );
	float stScale = Max( idVec2( job.heightMatrix[0][0], job.heightMatrix[0][1] ).Length(),
		idVec2( job.heightMatrix[1][0], job.heightMatrix[1][1] ).Length() );
	float texels = topo->avgEdgeST * stScale * (float)Max( heightWidth, heightHeight );

	// small edges of about r_vkTessPixels pixels, never finer than the height map's texels
	float projected = topo->avgEdge * vkt.pixelsPerUnit / Max( dist, 8.0f );
	int wanted = (int)ceilf( projected / Max( 1.0f, r_vkTessPixels.GetFloat() ) );
	wanted = Min( wanted, (int)ceilf( texels ) );
	wanted = idMath::ClampInt( 1, r_vkTessMaxLevel.GetInteger(), wanted );

	// hysteresis: keep last frame's level while the wanted one is close
	uint64_t key = ( (uint64_t)slot << 40 ) ^ (uint64_t)(uintptr_t)space->entityDef ^ (uint64_t)(uintptr_t)surf->material;
	vkTessLevel_t &last = vkt.levels[key];
	int level = wanted;
	if ( last.level > 0 && last.serial + 2 >= vkr.frameSerial && wanted * 4 >= last.level * 3 && wanted * 4 <= last.level * 5 ) {
		level = idMath::ClampInt( 1, r_vkTessMaxLevel.GetInteger(), last.level );
	}

	// the triangle budget of the view
	uint32_t budget = (uint32_t)r_vkTessMaxTriangles.GetInteger();
	uint32_t left = budget > vkt.viewTriangles ? budget - vkt.viewTriangles : 0;
	if ( (uint64_t)topo->numTris * level * level > left ) {
		level = (int)idMath::Sqrt( (float)left / (float)topo->numTris );
	}
	last.serial = vkr.frameSerial;
	if ( level < 2 ) {
		last.level = 0;
		return 0;
	}
	last.level = level;

	float scale = surf->material->GetDisplacementScale() * Max( 0.0f, r_vkTessScale.GetFloat() );
	// fade out over the last quarter of r_vkTessDistance
	scale *= idMath::ClampFloat( 0.0f, 1.0f, ( maxDist - dist ) / ( maxDist * 0.25f ) );
	float bias = VK_Tess_Bias( surf->material );	// Code Modification - Displacement Tessellation Fixes

	memset( job.src, 0, sizeof( job.src ) );
	memset( job.dst, 0, sizeof( job.dst ) );
	memset( job.info, 0, sizeof( job.info ) );
	job.src[2] = topo->numTris;
	job.src[3] = topo->range.first;
	job.dst[2] = (uint32_t)level;
	job.info[0] = heightTexture;
	// Code Modification - Displacement Tessellation Fixes: limit as a share of the shortest edge, 0 = no limit
	float relative = r_vkTessMaxRelative.GetFloat();
	memcpy( &job.info[2], &relative, sizeof( float ) );
	// End of Code Modification - Displacement Tessellation Fixes
	job.parms[0] = scale;
	job.parms[1] = bias;
	job.parms[2] = r_vkTessEdgeFade.GetFloat();
	// the mip whose texels are about the size of a small triangle
	job.parms[3] = idMath::ClampFloat( 0.0f, 16.0f, log2f( Max( 1.0f, texels / (float)level ) ) );

	vkt.viewTriangles += topo->numTris * level * level;
	vkt.maxOffset = Max( vkt.maxOffset, scale * Max( bias, 1.0f - bias ) );
	return level;
}

// the job's output ranges, relative to the start of the view's tessellation area of the dynamic pool
void VK_Tess_AddJob( vkTessJob_t &job, uint32_t staticFirstVertex, uint32_t staticFirstIndex, uint32_t dstVertex, uint32_t dstIndex ) {
	job.src[0] = staticFirstVertex;
	job.src[1] = staticFirstIndex;
	job.dst[0] = dstVertex;
	job.dst[1] = dstIndex;
	uint32_t level = job.dst[2];
	job.dst[3] = vkt.totalVertexes;
	job.info[1] = vkt.totalTriangles;
	vkt.totalVertexes += job.src[2] * ( level + 1 ) * ( level + 2 ) / 2;
	vkt.totalTriangles += job.src[2] * level * level;
	vkt.jobs.push_back( job );
}

uint32_t VK_Tess_JobVertexes( const vkTessJob_t &job ) {
	return job.src[2] * ( job.dst[2] + 1 ) * ( job.dst[2] + 2 ) / 2;
}

uint32_t VK_Tess_JobIndexes( const vkTessJob_t &job ) {
	return job.src[2] * job.dst[2] * job.dst[2] * 3;
}

float VK_Tess_DecalTolerance( void ) {
	return vkt.jobs.empty() ? 0.0f : vkt.maxOffset;
}

void VK_Tess_Stats( int &jobs, int &triangles ) {
	jobs = (int)vkt.jobs.size();
	triangles = (int)vkt.totalTriangles;
}

// main thread, after the view's scene is built: the output ranges move behind the CPU written part of the
// dynamic pool, buffers and the binding set for the upload pass
void VK_Tess_PrepareView( nvrhi::IBuffer *staticVertices, nvrhi::IBuffer *staticIndexes, nvrhi::IBuffer *dynamicVertices,
		nvrhi::IBuffer *dynamicIndexes, uint32_t vertexBase, uint32_t indexBase ) {
	vkt.ready = false;
	if ( vkt.jobs.empty() ) {
		return;
	}
	for ( size_t i = 0; i < vkt.jobs.size(); i++ ) {
		vkt.jobs[i].dst[0] += vertexBase;
		vkt.jobs[i].dst[1] += indexBase;
	}
	if ( !vkt.jobBuffer || vkt.jobCapacity < vkt.jobs.size() ) {
		uint64_t capacity = 256;
		while ( capacity < vkt.jobs.size() ) {
			capacity *= 2;
		}
		nvrhi::BufferDesc desc;
		desc.byteSize = capacity * sizeof( vkTessJob_t );
		desc.structStride = sizeof( vkTessJob_t );
		desc.debugName = "tessellation jobs";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkt.jobBuffer = vkr.device->createBuffer( desc );
		vkt.jobCapacity = vkt.jobBuffer ? capacity : 0;
		if ( !vkt.jobBuffer ) {
			return;
		}
	}
	const void *key[6] = { vkt.jobBuffer.Get(), staticVertices, staticIndexes, vkt.topology.Get(), dynamicVertices, dynamicIndexes };
	if ( !vkt.set || memcmp( key, vkt.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc desc;
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkt.jobBuffer ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, staticVertices ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, staticIndexes ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, vkt.topology ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, dynamicVertices ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, dynamicIndexes ) );
		for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
			desc.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
		}
		desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkTessPush_t ) ) );
		vkt.set = vkr.device->createBindingSet( desc, vkt.layout );
		memcpy( vkt.setKey, key, sizeof( key ) );
	}
	vkt.ready = vkt.set != nullptr;
}

static void VK_Tess_Dispatch( nvrhi::ICommandList *cmd, nvrhi::IComputePipeline *pipeline, uint32_t total ) {
	if ( total == 0 ) {
		return;
	}
	uint32_t groups = ( total + 63 ) / 64;
	vkTessPush_t push;
	push.total = total;
	push.numJobs = (uint32_t)vkt.jobs.size();
	push.groupsX = Min( groups, 65535u );
	push.pad = 0;
	nvrhi::ComputeState state;
	state.pipeline = pipeline;
	state.bindings = { vkt.set, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( push.groupsX, ( groups + push.groupsX - 1 ) / push.groupsX, 1 );
}

// in the scene upload pass, after the dynamic pool's upload: fills the reserved tessellation area
void VK_Tess_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkt.ready || vkt.jobs.empty() ) {
		return;
	}
	cmd->writeBuffer( vkt.jobBuffer, vkt.jobs.data(), vkt.jobs.size() * sizeof( vkTessJob_t ) );
	VK_Tess_Dispatch( cmd, vkt.vertexPipeline, vkt.totalVertexes );
	VK_Tess_Dispatch( cmd, vkt.indexPipeline, vkt.totalTriangles );
}
// End of Code Modification - Displacement Tessellation ///////////////////////////////////////////////
