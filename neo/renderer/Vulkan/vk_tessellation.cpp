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
// surface near the camera whose material has a height map (idMaterial::GetDisplacementImage), the GPU
// scene hands the view a dynamic copy whose vertexes and indexes are reserved at the end of this view's
// dynamic pool, and tess_vertices.comp / tess_indexes.comp fill them. Culling, the visibility buffer, the
// material pass, the ray tracing world (shadows, GI, reflections) and the path tracer all read that copy,
// so silhouettes, contact shadows and ray traced shadows show the real depth.
//
// Code Modification - Tessellation LOD: the user asked (2026-12-19) for subdivision that follows the distance of
// every part of a mesh, fewer faces than the original far away, full detail up close, on every object including
// characters. So:
//
// - Level per edge: every edge of a base triangle gets its own level from its own length on screen (about
//   r_vkTessPixels pixels per small edge), never finer than the height map's texels; a triangle is cut into
//   n * n pieces with n the largest level of its edges, and the vertexes on an edge with a lower level snap
//   onto that edge's own points (the extra small triangles collapse to nothing). Both triangles of an edge
//   see the same edge level and the same canonical end points, so the shared vertexes are bit identical and
//   no crack opens, whatever level each triangle has. A big floor is fine near the feet and coarse at the far
//   wall in one surface, and triangles that need no subdivision are copied as they are.
// - The height map is read from the mip whose texels are about one small edge long at that point's distance,
//   so a vertex that appears when the level goes up lands on the surface the coarser level already showed:
//   the shape changes smoothly with distance instead of popping.
// - Below the original: far away surfaces draw a simplified index list (meshoptimizer, borders locked) whose
//   geometric error stays under r_vkLodPixels pixels (VK_Lod_Select), tessellated or not, static or skinned.
// - Characters: skinned meshes get a new static slot every frame, so what is learned about a mesh (the "shape":
//   welded topology, edge list, simplified levels) is cached by its index list, not by slot. Vertexes with the
//   same position are welded, so UV seams are displaced like the rest instead of being pinned (the dark cut at
//   the zombie's shoulder); the displacement on a seam reads the height of one fixed side for both. Animated
//   models are displaced by their height map's fine detail only (the height minus a coarse mip,
//   r_vkTessHighPass), which drops the lumps that integrating a normal map over a texture atlas leaves.
// - Budget: a view keeps r_vkTessMaxVertices and r_vkTessMaxTriangles; when the wanted ones go over, the target edge length of
//   the next frames grows until they fit, and shrinks back when there is room.
//
// Cracks against things that can't move: edges not shared by exactly two triangles of the mesh (open borders,
// where another material continues) and hard edges (normals more than about 45 degrees apart) are "pinned":
// they are subdivided but not displaced, and the displacement fades in over r_vkTessFadeUnits away from them.
//
// Earlier fixes after the first test in game: by default the displacement only goes into the surface (the highest
// point of the height map stays where the surface was, r_vkTessOutward), polygonOffset overlays are never
// displaced, and a vertex moves at most r_vkTessMaxRelative of its shortest edge (thin models keep their shape).
//
// Cost: GPU one invocation per output vertex (one or two height map fetches, 60 bytes written) and per output
// triangle (12 bytes), plus the per frame BLAS build of the displaced copies (like other dynamic geometry);
// memory 60 bytes per output vertex and 12 per output triangle in the dynamic pool (at the default budgets of 15M
// vertexes and 30M triangles up to about 1.26 GB per view; only what is drawn is allocated). CPU per surface and view: the
// shape once (a weld and an edge map, a meshoptimizer simplification for the levels below the original), then
// a few dozen instructions per edge and 32 bytes uploaded per subdivided triangle. Simplified levels cost
// static index pool memory (at most the original's index count again) and draw fewer triangles.
// Off by default (user decision 2026-12-21: SilPOM draws the walls' relief); with r_vkTessellation 0 and
// r_vkMeshLod 0 nothing of this runs.
//
// Limits: decals, alpha tested and translucent surfaces and wind deformed materials are not displaced (but get
// the simplified levels if opaque or translucent); the view weapon is never simplified.

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <meshoptimizer.h>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// defined in RenderCommon.cpp (texture matrix and clamped color of an interaction stage)
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

idCVar r_vkTessellation( "r_vkTessellation", "0",	// Code Modification - SilPOM: off by default (user decision)
	 CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"compute shader tessellation with height map displacement of materials with a displacementMap (or a heightmap() bump map, r_vkTessAuto)" );
// Code Modification - Tessellation LOD: finer by default (the user wants every small depth visible up close); the
// budget below and the texel limit keep it bounded
// Code Modification - Tessellation Culling: user, 2026-12-20: small triangles about 4 to 8 pixels across; below 1 to 2
// pixels the 2x2 pixel quads of the material pass do the work several times over and no silhouette detail is
// gained. A level is ceil( pixels / target ), so a small edge is between half the target and the target: 8 gives
// 4 to 8 pixel edges, and the target never goes below 4 (2 pixel edges).
idCVar r_vkTessPixels( "r_vkTessPixels", "8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"largest length in pixels of a tessellated edge; edges are between half this and this (smaller = more triangles)", 4.0f, 256.0f );
idCVar r_vkTessCull( "r_vkTessCull", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"cut only base triangles that are inside the view frustum (and facing the camera on one sided materials); the rest stay coarse" );
// End of Code Modification - Tessellation Culling
// Code Modification - Tessellation Detail: user, 2026-12-20: about 15 million vertexes per frame, and bolts and grates
// on brush walls must get real depth. A brush face is often two triangles across a whole wall, so a base edge must
// be cut far finer than 32 times (255 is what the level byte holds; the height map's texels still limit it).
idCVar r_vkTessMaxLevel( "r_vkTessMaxLevel", "255", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most subdivisions of a base triangle edge (level n makes n * n triangles)", 2, 255 );
idCVar r_vkTessMaxVertices( "r_vkTessMaxVertices", "15000000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most tessellated vertexes per view (60 bytes of GPU memory each); over it, edges get longer until it fits", 1024, 60000000 );
idCVar r_vkTessMaxTriangles( "r_vkTessMaxTriangles", "30000000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most tessellated triangles per view (12 bytes of GPU memory each); over it, edges get longer until it fits", 1024, 120000000 );
// End of Code Modification - Tessellation Detail
// End of Code Modification - Tessellation LOD
idCVar r_vkTessDistance( "r_vkTessDistance", "1536", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance in world units beyond which surfaces are not displaced (the last quarter fades out)" );
idCVar r_vkTessScale( "r_vkTessScale", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of every material's displacement depth" );
// Code Modification - Tessellation Detail: the fade next to edges that can't move is in world units now. As a share of
// the triangle it flattened a fifth of a big brush triangle, often where the bolts of a panel are.
idCVar r_vkTessFadeUnits( "r_vkTessFadeUnits", "2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"world units over which the displacement fades in next to edges and corners that can't move (borders, hard edges)", 0.0f, 256.0f );
// End of Code Modification - Tessellation Detail
idCVar r_vkTessTopologyMB( "r_vkTessTopologyMB", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"size of the pool of edge data of tessellated meshes in MB (32 bytes per base triangle and 16 per vertex, needs vid_restart)", 1, 1024 );
// Code Modification - Displacement Tessellation Fixes: found in game (Mars City). Pushing walls outwards covered
// the grilles and trims modelled flat on them, and thin models (hanging cables) swelled to twice their width.
idCVar r_vkTessOutward( "r_vkTessOutward", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = displace by ( height - bias ) as the material says, out of the surface too; 0 = the highest point stays on the original surface and everything else goes into it, so details modelled on top of a wall stay visible" );
idCVar r_vkTessMaxRelative( "r_vkTessMaxRelative", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most displacement at a vertex as a share of its shortest edge, so thin models (cables, pipes, trims) keep their shape", 0.0f, 16.0f );
// End of Code Modification - Displacement Tessellation Fixes
// Code Modification - Tessellation LOD
idCVar r_vkTessHighPass( "r_vkTessHighPass", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"displace by the height map's fine detail only (height minus a coarse mip, centred on the surface): 0 = never, 1 = animated models (characters), 2 = everything", 0, 2 );
idCVar r_vkTessHighPassMips( "r_vkTessHighPassMips", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how many mips coarser the subtracted height is (r_vkTessHighPass); larger keeps bigger shapes", 1.0f, 10.0f );
idCVar r_vkMeshLod( "r_vkMeshLod", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"far away meshes draw simplified versions (fewer triangles than the original) whose error stays under r_vkLodPixels" );
idCVar r_vkLodPixels( "r_vkLodPixels", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most geometric error in pixels of a simplified mesh level (r_vkMeshLod)", 0.1f, 64.0f );
idCVar r_vkLodMinTriangles( "r_vkLodMinTriangles", "128", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"meshes with fewer triangles are never simplified (r_vkMeshLod)", 16, 1000000 );
idCVar r_vkLodBuildsPerFrame( "r_vkLodBuildsPerFrame", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most meshes simplified per frame (spreads the CPU work when many meshes first go far)", 1, 1000 );
// End of Code Modification - Tessellation LOD

typedef struct {
	uint32_t	total;
	uint32_t	numItems;
	uint32_t	groupsX;
	uint32_t	vertexBase;		// the tessellation area's place in the dynamic pool
	uint32_t	indexBase;
	uint32_t	pad[3];
} vkTessPush_t;

// Code Modification - Tessellation LOD: what is learned about a mesh once, shared by every slot, entity and frame
// that draws the same index list over the same vertex layout
const int VK_MAX_LODS = VK_SLOT_MAX_LODS;

typedef struct {
	uint64_t				key;
	uint32_t				numVerts;
	uint32_t				numTris;
	uint64_t				lastUsed;		// frame serial

	// topology (tessellation)
	bool					topologyTried;
	bool					topologyOk;
	vkRange_t				topology;		// in the topology pool
	std::vector<uint32_t>	edgeVerts;		// per edge: its two vertexes in canonical (position) order
	std::vector<uint32_t>	triEdges;		// per base triangle: its three edges

	// simplified levels
	bool					lodsTried;
	int						numLods;
	vkRange_t				lodRanges[VK_MAX_LODS];	// static index pool
	float					lodError[VK_MAX_LODS];	// object space units
} vkShape_t;
// End of Code Modification - Tessellation LOD

static struct {
	bool						initialized;
	nvrhi::ShaderHandle			vertexShader;
	nvrhi::ShaderHandle			indexShader;
	nvrhi::BindingLayoutHandle	layout;
	nvrhi::ComputePipelineHandle	vertexPipeline;
	nvrhi::ComputePipelineHandle	indexPipeline;

	// topology pool: persistent, per mesh shape
	nvrhi::BufferHandle			topology;
	vkRangeAllocator			topologyAlloc;
	bool						topologyFullWarned;

	// Code Modification - Tessellation LOD
	std::unordered_map<uint64_t, vkShape_t *>	shapes;
	std::unordered_map<int, uint64_t>			slotShapes;		// static slot -> shape key
	int							lodBuildsThisFrame;
	uint64_t					lastSweep;
	float						quality;		// target edge length divisor, < 1 when the budget is short
	uint32_t					wantedTriangles;	// this view, before the budget
	uint32_t					wantedVertexes;		// Code Modification - Tessellation Detail
	std::vector<uint8_t>		edgeLevels;		// scratch
	std::vector<uint8_t>		triLevels;		// scratch
	int							lodSurfaces;
	// End of Code Modification - Tessellation LOD

	// this view
	const viewDef_t *			view;
	idVec3						viewOrigin;
	float						pixelsPerUnit;	// at distance 1
	// Code Modification - Tessellation Culling
	idPlane						frustum[5];		// global, positive side outside
	bool						mirror;			// facing is inverted
	std::vector<uint8_t>		edgeVisible;	// scratch: the edge belongs to a triangle in view
	uint32_t					culledTriangles;	// this view: base triangles left coarse by the culling
	// End of Code Modification - Tessellation Culling
	float						maxOffset;		// largest displacement of the view (decal tolerance)
	std::vector<vkTessSurface_t>	surfaces;
	std::vector<vkTessItem_t>	items;
	uint32_t					totalVertexes;
	uint32_t					totalTriangles;
	uint32_t					vertexBase;
	uint32_t					indexBase;

	nvrhi::BufferHandle			itemBuffer;
	uint64_t					itemCapacity;
	nvrhi::BufferHandle			surfaceBuffer;
	uint64_t					surfaceCapacity;
	nvrhi::BindingSetHandle		set;
	const void *				setKey[7];
	bool						ready;
} vkt;

static void VK_Shape_FreeAll( void );

void VK_Tess_Init( void ) {
	vkt.initialized = false;
	vkt.ready = false;
	vkt.set = nullptr;
	memset( vkt.setKey, 0, sizeof( vkt.setKey ) );
	vkt.itemCapacity = 0;
	vkt.surfaceCapacity = 0;
	VK_Shape_FreeAll();
	vkt.items.clear();
	vkt.surfaces.clear();
	vkt.topologyFullWarned = false;
	vkt.quality = 1.0f;
	vkt.lastSweep = 0;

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
	for ( int i = 0; i < 5; i++ ) {	// Code Modification - Tessellation LOD: items, static vertexes, static indexes, topology, surfaces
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
	// the scene's static index pool goes away after this (vk_device.cpp): the shapes' simplified levels with it
	VK_Shape_FreeAll();
	vkt.initialized = false;
	vkt.ready = false;
	vkt.set = nullptr;
	memset( vkt.setKey, 0, sizeof( vkt.setKey ) );
	vkt.itemBuffer = nullptr;
	vkt.itemCapacity = 0;
	vkt.surfaceBuffer = nullptr;
	vkt.surfaceCapacity = 0;
	vkt.topology = nullptr;
	vkt.items.clear();
	vkt.surfaces.clear();
	vkt.vertexPipeline = nullptr;
	vkt.indexPipeline = nullptr;
	vkt.layout = nullptr;
	vkt.vertexShader = nullptr;
	vkt.indexShader = nullptr;
}

/*
================================================================================================

	Code Modification - Tessellation LOD: mesh shapes

================================================================================================
*/

static void VK_Shape_Free( vkShape_t *shape ) {
	if ( vkt.initialized && shape->topology.count ) {
		vkt.topologyAlloc.Free( shape->topology );
	}
	for ( int i = 0; i < shape->numLods; i++ ) {
		VK_Scene_FreeIndexes( shape->lodRanges[i] );
	}
	delete shape;
}

static void VK_Shape_FreeAll( void ) {
	for ( std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkt.shapes.begin(); it != vkt.shapes.end(); ++it ) {
		VK_Shape_Free( it->second );
	}
	vkt.shapes.clear();
	vkt.slotShapes.clear();
}

// shapes no frame has used for a while, and that no frame in flight reads, go away (once a second)
static void VK_Shape_Sweep( void ) {
	if ( vkr.frameSerial < vkt.lastSweep + 60 ) {
		return;
	}
	vkt.lastSweep = vkr.frameSerial;
	bool removed = false;
	for ( std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkt.shapes.begin(); it != vkt.shapes.end(); ) {
		vkShape_t *shape = it->second;
		if ( shape->lastUsed + 600 < vkr.frameSerial && shape->lastUsed <= vkr.completedSerial ) {
			VK_Shape_Free( shape );
			it = vkt.shapes.erase( it );
			removed = true;
		} else {
			++it;
		}
	}
	if ( removed ) {
		for ( std::unordered_map<int, uint64_t>::iterator it = vkt.slotShapes.begin(); it != vkt.slotShapes.end(); ) {
			if ( vkt.shapes.find( it->second ) == vkt.shapes.end() ) {
				it = vkt.slotShapes.erase( it );
			} else {
				++it;
			}
		}
	}
}

static inline uint64_t VK_Fnv( uint64_t h, const void *data, size_t bytes ) {
	const uint8_t *p = (const uint8_t *)data;
	for ( size_t i = 0; i < bytes; i++ ) {
		h = ( h ^ p[i] ) * 1099511628211ull;
	}
	return h;
}

// animated models (MD5) move their vertexes every frame; their shape is learned from one frame's pose
static bool VK_Tess_IsAnimated( const drawSurf_t *surf ) {
	const viewEntity_t *space = surf->space;
	// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
	if ( !space || !space->entityDef || !space->hModel ) {
		return false;
	}
	return space->hModel->IsDynamicModel() != DM_STATIC;
	// End of Code Modification - Render Thread
}

// the shape of a slot's mesh, made when first needed. Static meshes are told apart by their indexes and positions;
// animated ones by their indexes and their model (their positions change every frame).
static vkShape_t *VK_Shape_Get( const drawSurf_t *surf, int slot, const void *verts, int numVerts, const void *indexes, int numIndexes ) {
	uint64_t key;
	std::unordered_map<int, uint64_t>::iterator sit = vkt.slotShapes.find( slot );
	if ( sit != vkt.slotShapes.end() ) {
		key = sit->second;
	} else {
		key = VK_Fnv( 14695981039346656037ull, indexes, (size_t)numIndexes * sizeof( glIndex_t ) );
		uint32_t counts[2] = { (uint32_t)numVerts, (uint32_t)numIndexes };
		key = VK_Fnv( key, counts, sizeof( counts ) );
		if ( VK_Tess_IsAnimated( surf ) ) {
			// the index list may move between frames (its vertex cache block is renewed with the vertexes), the
			// model it comes from does not
			// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
			uintptr_t model = (uintptr_t)surf->space->hModel;
			key = VK_Fnv( key, &model, sizeof( model ) );
		} else {
			const idDrawVert *v = (const idDrawVert *)verts;
			for ( int i = 0; i < numVerts; i++ ) {
				key = VK_Fnv( key, v[i].xyz.ToFloatPtr(), sizeof( float ) * 3 );
			}
		}
		vkt.slotShapes[slot] = key;
	}
	std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkt.shapes.find( key );
	vkShape_t *shape;
	if ( it != vkt.shapes.end() ) {
		shape = it->second;
	} else {
		shape = new vkShape_t();
		shape->key = key;
		shape->numVerts = (uint32_t)numVerts;
		shape->numTris = (uint32_t)( numIndexes / 3 );
		shape->topologyTried = shape->topologyOk = false;
		shape->topology.first = shape->topology.count = 0;
		shape->lodsTried = false;
		shape->numLods = 0;
		vkt.shapes[key] = shape;
	}
	shape->lastUsed = vkr.frameSerial;
	return shape;
}

struct vkPosKey_t {
	uint32_t	bits[3];
	bool operator==( const vkPosKey_t &o ) const { return bits[0] == o.bits[0] && bits[1] == o.bits[1] && bits[2] == o.bits[2]; }
};
struct vkPosKeyHash_t {
	size_t operator()( const vkPosKey_t &k ) const { return (size_t)( ( k.bits[0] * 73856093u ) ^ ( k.bits[1] * 19349663u ) ^ ( k.bits[2] * 83492791u ) ); }
};

static vkPosKey_t VK_PosKey( const idVec3 &p ) {
	vkPosKey_t k;
	for ( int i = 0; i < 3; i++ ) {
		float f = p[i] == 0.0f ? 0.0f : p[i];	// -0 welds with 0
		memcpy( &k.bits[i], &f, sizeof( float ) );
	}
	return k;
}

// lexicographic position order, the canonical direction of an edge
static bool VK_PosBefore( const idVec3 &a, const idVec3 &b ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( a[i] != b[i] ) {
			return a[i] < b[i];
		}
	}
	return false;
}

/*
=====================
VK_Shape_Topology

Welds vertexes by position, lists the edges (each with two canonical end vertexes taken from the first triangle
that has it), finds pinned edges (not exactly two triangles, or normals more than ~45 degrees apart) and per
welded vertex its shortest edge and texture density, and uploads it all to the topology pool.
=====================
*/
static bool VK_Shape_Topology( vkShape_t *shape, const idDrawVert *verts, const glIndex_t *indexes ) {
	if ( shape->topologyTried ) {
		return shape->topologyOk;
	}
	shape->topologyTried = true;
	uint32_t numVerts = shape->numVerts, numTris = shape->numTris;
	if ( numTris == 0 ) {
		return false;
	}
	for ( uint32_t i = 0; i < numTris * 3; i++ ) {
		if ( (uint32_t)indexes[i] >= numVerts ) {
			return false;
		}
	}
	uint32_t words = numTris * VK_TESS_TRI_WORDS + numVerts * VK_TESS_VERT_WORDS;
	if ( !vkt.topologyAlloc.Alloc( words, shape->topology ) ) {
		if ( !vkt.topologyFullWarned ) {
			common->Warning( "Vulkan: tessellation topology pool is full, raise r_vkTessTopologyMB" );
			vkt.topologyFullWarned = true;
		}
		shape->topology.first = shape->topology.count = 0;
		return false;
	}

	// weld: every vertex's representative is the first vertex at its position
	std::vector<uint32_t> rep( numVerts );
	{
		std::unordered_map<vkPosKey_t, uint32_t, vkPosKeyHash_t> first;
		first.reserve( numVerts );
		for ( uint32_t v = 0; v < numVerts; v++ ) {
			std::pair<std::unordered_map<vkPosKey_t, uint32_t, vkPosKeyHash_t>::iterator, bool> r = first.insert( std::make_pair( VK_PosKey( verts[v].xyz ), v ) );
			rep[v] = r.first->second;
		}
	}

	// edges by their welded end points
	std::unordered_map<uint64_t, uint32_t> edgeIds;
	edgeIds.reserve( numTris * 2 );
	std::vector<uint32_t> edgeCount;
	std::vector<uint8_t> edgeHard;
	shape->edgeVerts.clear();
	shape->triEdges.resize( numTris * 3 );
	for ( uint32_t t = 0; t < numTris; t++ ) {
		for ( int c = 0; c < 3; c++ ) {
			uint32_t a = (uint32_t)indexes[t * 3 + c];
			uint32_t b = (uint32_t)indexes[t * 3 + ( c + 1 ) % 3];
			uint32_t ra = rep[a], rb = rep[b];
			uint64_t key = ra < rb ? ( (uint64_t)ra << 32 | rb ) : ( (uint64_t)rb << 32 | ra );
			std::pair<std::unordered_map<uint64_t, uint32_t>::iterator, bool> r = edgeIds.insert( std::make_pair( key, (uint32_t)edgeCount.size() ) );
			uint32_t id = r.first->second;
			if ( r.second ) {
				if ( VK_PosBefore( verts[b].xyz, verts[a].xyz ) ) {
					std::swap( a, b );
				}
				shape->edgeVerts.push_back( a );
				shape->edgeVerts.push_back( b );
				edgeCount.push_back( 1 );
				edgeHard.push_back( 0 );
			} else {
				edgeCount[id]++;
				// a hard edge: this side's normals differ from the first side's at the same positions
				uint32_t ca = shape->edgeVerts[id * 2], cb = shape->edgeVerts[id * 2 + 1];
				uint32_t sa = rep[a] == rep[ca] ? a : b;
				uint32_t sb = sa == a ? b : a;
				idVec3 n0 = verts[ca].normal, n1 = verts[sa].normal, n2 = verts[cb].normal, n3 = verts[sb].normal;
				n0.Normalize(); n1.Normalize(); n2.Normalize(); n3.Normalize();
				if ( n0 * n1 < 0.7f || n2 * n3 < 0.7f ) {
					edgeHard[id] = 1;
				}
			}
			shape->triEdges[t * 3 + c] = id;
		}
	}
	uint32_t numEdges = (uint32_t)edgeCount.size();

	// per welded vertex: pinned, shortest edge, st units per world unit
	std::vector<uint8_t> pinned( numVerts, 0 );
	std::vector<float> shortest( numVerts, idMath::INFINITY );
	std::vector<float> density( numVerts, 0.0f );
	for ( uint32_t t = 0; t < numTris; t++ ) {
		for ( int c = 0; c < 3; c++ ) {
			uint32_t a = (uint32_t)indexes[t * 3 + c];
			uint32_t b = (uint32_t)indexes[t * 3 + ( c + 1 ) % 3];
			uint32_t id = shape->triEdges[t * 3 + c];
			float len = ( verts[a].xyz - verts[b].xyz ).Length();
			float st = ( verts[a].st - verts[b].st ).Length();
			uint32_t ra = rep[a], rb = rep[b];
			shortest[ra] = Min( shortest[ra], len );
			shortest[rb] = Min( shortest[rb], len );
			if ( len > 1e-4f ) {
				density[ra] = Max( density[ra], st / len );
				density[rb] = Max( density[rb], st / len );
			}
			if ( edgeCount[id] != 2 || edgeHard[id] ) {
				pinned[ra] = pinned[rb] = 1;
			}
		}
	}

	std::vector<uint32_t> out( words, 0 );
	for ( uint32_t t = 0; t < numTris; t++ ) {
		uint32_t *w = &out[t * VK_TESS_TRI_WORDS];
		for ( int c = 0; c < 3; c++ ) {
			uint32_t id = shape->triEdges[t * 3 + c];
			if ( edgeCount[id] != 2 || edgeHard[id] ) {
				w[0] |= 1u << c;
			}
			w[1 + c * 2] = shape->edgeVerts[id * 2];
			w[2 + c * 2] = shape->edgeVerts[id * 2 + 1];
		}
	}
	for ( uint32_t v = 0; v < numVerts; v++ ) {
		uint32_t *w = &out[numTris * VK_TESS_TRI_WORDS + v * VK_TESS_VERT_WORDS];
		uint32_t r = rep[v];
		w[0] = r | ( pinned[r] ? 0x80000000u : 0u );
		float s = shortest[r] < idMath::INFINITY ? shortest[r] : 0.0f;
		memcpy( &w[1], &s, sizeof( float ) );
		memcpy( &w[2], &density[r], sizeof( float ) );
	}
	// uploads are recorded into the frame list, which executes in front of the frame graph
	VK_FrameList()->writeBuffer( vkt.topology, out.data(), out.size() * sizeof( uint32_t ), (uint64_t)shape->topology.first * sizeof( uint32_t ) );
	(void)numEdges;
	shape->topologyOk = true;
	return true;
}

// simplified levels: each about half the triangles of the one before, borders locked (another surface or material
// continues there), position error plus a little texture coordinate and normal error
static void VK_Shape_Lods( vkShape_t *shape, const idDrawVert *verts, const glIndex_t *indexes ) {
	if ( shape->lodsTried ) {
		return;
	}
	if ( vkt.lodBuildsThisFrame >= r_vkLodBuildsPerFrame.GetInteger() ) {
		return;		// next frame
	}
	vkt.lodBuildsThisFrame++;
	shape->lodsTried = true;
	shape->numLods = 0;
	size_t count = (size_t)shape->numTris * 3;
	for ( size_t i = 0; i < count; i++ ) {
		if ( (uint32_t)indexes[i] >= shape->numVerts ) {
			return;
		}
	}
	const float *positions = verts[0].xyz.ToFloatPtr();
	const float *attributes = verts[0].st.ToFloatPtr();	// st and normal follow each other in idDrawVert
	const float weights[5] = { 0.25f, 0.25f, 0.1f, 0.1f, 0.1f };
	float scale = meshopt_simplifyScale( positions, shape->numVerts, sizeof( idDrawVert ) );
	std::vector<unsigned int> source( (const unsigned int *)indexes, (const unsigned int *)indexes + count );	// glIndex_t is 32 bit
	std::vector<unsigned int> result( count );
	size_t current = count;
	for ( int level = 0; level < VK_MAX_LODS; level++ ) {
		size_t target = ( current / 2 ) / 3 * 3;
		if ( target < 3 * 8 ) {
			break;
		}
		float error = 0.0f;
		size_t made = meshopt_simplifyWithAttributes( result.data(), source.data(), source.size(), positions, shape->numVerts, sizeof( idDrawVert ),
			attributes, sizeof( idDrawVert ), weights, 5, NULL, target, 1.0f, meshopt_SimplifyLockBorder, &error );
		if ( made == 0 || made > current * 85 / 100 ) {
			break;		// no real gain any more
		}
		vkRange_t range;
		if ( !VK_Scene_AllocIndexes( result.data(), (uint32_t)made, range ) ) {
			break;
		}
		shape->lodRanges[shape->numLods] = range;
		// each level simplifies the one before: its error adds to theirs
		shape->lodError[shape->numLods] = error * scale + ( shape->numLods ? shape->lodError[shape->numLods - 1] : 0.0f );
		shape->numLods++;
		source.assign( result.begin(), result.begin() + made );
		current = made;
	}
}
// End of Code Modification - Tessellation LOD

// the vertex cache freed a static slot and no frame reads it any more
void VK_Tess_FreeSlot( int slot ) {
	vkt.slotShapes.erase( slot );	// Code Modification - Tessellation LOD: the shape stays cached for other slots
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
	// Code Modification - SilPOM: SilPOM surfaces show the same height map per pixel; tessellating them too
	// would displace them twice
	if ( VK_SilPom_Wanted( surf ) ) {
		return false;
	}
	// End of Code Modification - SilPOM
	return material->HasDisplacement();
}

// Code Modification - Displacement Tessellation Fixes: the height that stays on the surface (1 = only inwards)
static float VK_Tess_Bias( const idMaterial *material ) {
	return r_vkTessOutward.GetBool() ? material->GetDisplacementBias() : 1.0f;
}
// End of Code Modification - Displacement Tessellation Fixes

// Code Modification - Tessellation LOD: fine detail only (see r_vkTessHighPass)
static bool VK_Tess_HighPass( const drawSurf_t *surf ) {
	int mode = r_vkTessHighPass.GetInteger();
	return mode >= 2 || ( mode == 1 && VK_Tess_IsAnimated( surf ) );
}
// End of Code Modification - Tessellation LOD

void VK_Tess_BeginView( const viewDef_t *view ) {
	vkt.view = view;
	vkt.items.clear();
	vkt.surfaces.clear();
	vkt.totalVertexes = 0;
	vkt.totalTriangles = 0;
	vkt.wantedTriangles = 0;	// Code Modification - Tessellation LOD
	vkt.wantedVertexes = 0;		// Code Modification - Tessellation Detail
	vkt.lodSurfaces = 0;		// Code Modification - Tessellation LOD
	vkt.maxOffset = 0.0f;
	vkt.ready = false;
	if ( !view ) {
		return;
	}
	vkt.viewOrigin = view->renderView.vieworg;
	// projectionMatrix[0] is cot( fov_x / 2 ): half the viewport width in pixels per unit at distance 1
	float width = (float)( view->viewport.x2 - view->viewport.x1 + 1 );
	vkt.pixelsPerUnit = fabsf( view->projectionMatrix[0] ) * width * 0.5f;
	// Code Modification - Tessellation Culling
	for ( int i = 0; i < 5; i++ ) {
		vkt.frustum[i] = view->frustum[i];
	}
	vkt.mirror = view->isMirror;
	vkt.culledTriangles = 0;
	// End of Code Modification - Tessellation Culling
	// Code Modification - Tessellation LOD: once per frame
	static uint64_t lastFrame = 0;
	if ( lastFrame != vkr.frameSerial ) {
		lastFrame = vkr.frameSerial;
		vkt.lodBuildsThisFrame = 0;
		VK_Shape_Sweep();
	}
	// End of Code Modification - Tessellation LOD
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

// Code Modification - Tessellation LOD: distance from p to the segment a b
static float VK_SegmentDistance( const idVec3 &p, const idVec3 &a, const idVec3 &b ) {
	idVec3 ab = b - a;
	float len2 = ab.LengthSqr();
	float t = len2 > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, ( ( p - a ) * ab ) / len2 ) : 0.0f;
	return ( a + ab * t - p ).Length();
}

static float VK_BoundsDistance( const idBounds &bounds, const idVec3 &p ) {
	idVec3 closest;
	for ( int i = 0; i < 3; i++ ) {
		closest[i] = idMath::ClampFloat( bounds[0][i], bounds[1][i], p[i] );
	}
	return ( closest - p ).Length();
}

/*
=====================
VK_Tess_Build

Decides how finely each base triangle of a surface is cut in this view and queues the work. Every edge gets a
level from its own distance and length (see the top of the file); a triangle uses the largest of its three. False
when nothing needs cutting (the caller draws the original or a simplified level), when the surface is too far or
when the view's triangle budget is spent.
=====================
*/
bool VK_Tess_Build( const drawSurf_t *surf, int slot, const idBounds &localBounds, uint32_t staticFirstVertex,
		uint32_t staticFirstIndex, const void *verts, int numVerts, const void *indexes, int numIndexes,
		uint32_t heightTexture, int heightWidth, int heightHeight, vkTessOutput_t &out ) {
	const viewEntity_t *space = surf->space;
	// object space eye (Doom 3 models are rotated and moved, not scaled)
	idVec3 localEye;
	R_GlobalPointToLocal( space->modelMatrix, vkt.viewOrigin, localEye );
	float maxDist = Max( 1.0f, r_vkTessDistance.GetFloat() );
	if ( VK_BoundsDistance( localBounds, localEye ) >= maxDist ) {
		return false;
	}
	vkShape_t *shape = VK_Shape_Get( surf, slot, verts, numVerts, indexes, numIndexes );
	const idDrawVert *v = (const idDrawVert *)verts;
	if ( !VK_Shape_Topology( shape, v, (const glIndex_t *)indexes ) ) {
		return false;
	}

	vkTessSurface_t rec;
	memset( &rec, 0, sizeof( rec ) );
	VK_Tess_HeightMatrix( surf, rec.heightMatrix );
	float stScale = Max( idVec2( rec.heightMatrix[0][0], rec.heightMatrix[0][1] ).Length(),
		idVec2( rec.heightMatrix[1][0], rec.heightMatrix[1][1] ).Length() );
	float texelsPerST = stScale * (float)Max( heightWidth, heightHeight );

	// Code Modification - Tessellation Culling: user, 2026-12-20: off-screen parts must generate no vertexes. The
	// front end already drops surfaces of areas the portals hide and surfaces outside the frustum; this goes down to
	// the base triangles of the surfaces that are left. A triangle is in view unless all three corners are further
	// than the largest displacement outside one frustum plane, or (one sided materials) the eye is further than that
	// behind its plane. Only edges of triangles in view get a level above 1. A triangle out of view next to one in view
	// still gets the shared edge's level, so the two keep identical edge vertexes and no crack opens; triangles with
	// no edge in view stay as they are.
	bool highPass = VK_Tess_HighPass( surf );
	float scale = surf->material->GetDisplacementScale() * Max( 0.0f, r_vkTessScale.GetFloat() );
	float bias = highPass ? 0.0f : VK_Tess_Bias( surf->material );
	float maxOffset = highPass ? scale : scale * Max( bias, 1.0f - bias );
	uint32_t numTris = shape->numTris;
	uint32_t numEdges = (uint32_t)shape->edgeVerts.size() / 2;
	bool cull = r_vkTessCull.GetBool();
	vkt.edgeVisible.assign( numEdges, cull ? 0 : 1 );
	if ( cull ) {
		idPlane planes[5];
		for ( int i = 0; i < 5; i++ ) {
			R_GlobalPlaneToLocal( space->modelMatrix, vkt.frustum[i], planes[i] );
		}
		bool backCull = surf->material->GetCullType() == CT_FRONT_SIDED && !vkt.mirror;
		float pad = maxOffset + 1.0f;
		const glIndex_t *idx = (const glIndex_t *)indexes;
		uint32_t inView = 0;
		for ( uint32_t t = 0; t < numTris; t++ ) {
			const idVec3 &a = v[idx[t * 3]].xyz;
			const idVec3 &b = v[idx[t * 3 + 1]].xyz;
			const idVec3 &c = v[idx[t * 3 + 2]].xyz;
			bool visible = true;
			for ( int i = 0; i < 5 && visible; i++ ) {
				if ( planes[i].Distance( a ) > pad && planes[i].Distance( b ) > pad && planes[i].Distance( c ) > pad ) {
					visible = false;
				}
			}
			if ( visible && backCull ) {
				// Doom 3 winding: the face plane normal is ( c - a ) x ( b - a ), front when the eye is on its side
				idVec3 normal = ( c - a ).Cross( b - a );
				float len = normal.Length();
				if ( len > 1e-6f && ( normal * ( localEye - a ) ) / len < -pad ) {
					visible = false;
				}
			}
			if ( visible ) {
				inView++;
				vkt.edgeVisible[shape->triEdges[t * 3]] = 1;
				vkt.edgeVisible[shape->triEdges[t * 3 + 1]] = 1;
				vkt.edgeVisible[shape->triEdges[t * 3 + 2]] = 1;
			}
		}
		vkt.culledTriangles += numTris - inView;
		if ( inView == 0 ) {
			return false;
		}
	}
	// End of Code Modification - Tessellation Culling

	// edge levels: small edges of about r_vkTessPixels pixels at the edge's own distance, never finer than the height
	// map's texels; beyond r_vkTessDistance nothing is cut
	float targetPixels = Max( 4.0f, r_vkTessPixels.GetFloat() ) / vkt.quality;	// Code Modification - Tessellation Culling: never below 2 pixel edges at full quality
	int maxLevel = idMath::ClampInt( 2, 255, r_vkTessMaxLevel.GetInteger() );	// Code Modification - Tessellation Detail: a byte per level
	vkt.edgeLevels.resize( numEdges );
	for ( uint32_t e = 0; e < numEdges; e++ ) {
		const idDrawVert &a = v[shape->edgeVerts[e * 2]];
		const idDrawVert &b = v[shape->edgeVerts[e * 2 + 1]];
		float dist = VK_SegmentDistance( localEye, a.xyz, b.xyz );
		int level = 1;
		if ( dist < maxDist && vkt.edgeVisible[e] ) {	// Code Modification - Tessellation Culling: edges out of view stay whole
			float pixels = ( a.xyz - b.xyz ).Length() * vkt.pixelsPerUnit / Max( dist, 4.0f );
			float wanted = Min( pixels / targetPixels, ( a.st - b.st ).Length() * texelsPerST );
			level = idMath::ClampInt( 1, maxLevel, (int)ceilf( wanted ) );
		}
		vkt.edgeLevels[e] = (uint8_t)level;
	}

	// triangle levels and the size of the copy
	vkt.triLevels.resize( numTris );
	uint32_t outVerts = (uint32_t)numVerts, outTris = 0;
	bool any = false;
	for ( uint32_t t = 0; t < numTris; t++ ) {
		uint32_t n = Max( vkt.edgeLevels[shape->triEdges[t * 3]], Max( vkt.edgeLevels[shape->triEdges[t * 3 + 1]], vkt.edgeLevels[shape->triEdges[t * 3 + 2]] ) );
		vkt.triLevels[t] = (uint8_t)n;
		if ( n >= 2 ) {
			any = true;
			outVerts += ( n + 1 ) * ( n + 2 ) / 2;
			outTris += n * n;
		} else {
			outTris++;
		}
	}
	if ( !any ) {
		return false;
	}
	vkt.wantedTriangles += outTris;
	// Code Modification - Tessellation Detail: separate vertex and triangle budgets
	vkt.wantedVertexes += outVerts;
	if ( (uint64_t)vkt.totalTriangles + outTris > (uint64_t)r_vkTessMaxTriangles.GetInteger()
		|| (uint64_t)vkt.totalVertexes + outVerts > (uint64_t)r_vkTessMaxVertices.GetInteger() ) {
	// End of Code Modification - Tessellation Detail
		return false;
	}

	// the surface record
	uint32_t surfaceIndex = (uint32_t)vkt.surfaces.size();
	rec.src[0] = staticFirstVertex;
	rec.src[1] = staticFirstIndex;
	rec.src[2] = (uint32_t)numVerts;
	rec.src[3] = shape->topology.first;
	rec.vertexWords[0] = shape->topology.first + shape->numTris * VK_TESS_TRI_WORDS;
	rec.dst[0] = vkt.totalVertexes;
	rec.dst[1] = vkt.totalTriangles;
	rec.dst[2] = heightTexture;
	rec.dst[3] = highPass ? VK_TESS_SURFACE_HIGHPASS : 0;
	rec.parms[0] = scale;
	rec.parms[1] = bias;
	rec.parms[2] = r_vkTessFadeUnits.GetFloat();	// Code Modification - Tessellation Detail: world units
	rec.parms[3] = r_vkTessMaxRelative.GetFloat();
	rec.eye[0] = localEye.x;
	rec.eye[1] = localEye.y;
	rec.eye[2] = localEye.z;
	rec.eye[3] = maxDist;
	rec.lod[0] = texelsPerST;
	rec.lod[1] = targetPixels / Max( vkt.pixelsPerUnit, 1e-3f );
	rec.lod[2] = r_vkTessHighPassMips.GetFloat();
	vkt.surfaces.push_back( rec );

	// the work: the vertex copy, runs of uncut triangles, one item per cut triangle
	uint32_t vtx = vkt.totalVertexes, tri = vkt.totalTriangles;
	vkTessItem_t item;
	memset( &item, 0, sizeof( item ) );
	item.a[0] = surfaceIndex | ( VK_TESS_ITEM_COPY << 24 );
	item.a[2] = (uint32_t)numVerts;
	item.a[3] = vtx;
	item.b[0] = tri;
	vkt.items.push_back( item );
	vtx += (uint32_t)numVerts;
	int run = -1;
	for ( uint32_t t = 0; t < numTris; t++ ) {
		uint32_t n = vkt.triLevels[t];
		if ( n < 2 ) {
			if ( run >= 0 ) {
				vkt.items[run].a[2]++;
			} else {
				memset( &item, 0, sizeof( item ) );
				item.a[0] = surfaceIndex | ( VK_TESS_ITEM_RUN << 24 );
				item.a[1] = t;
				item.a[2] = 1;
				item.a[3] = vtx;
				item.b[0] = tri;
				run = (int)vkt.items.size();
				vkt.items.push_back( item );
			}
			tri++;
			continue;
		}
		run = -1;
		memset( &item, 0, sizeof( item ) );
		item.a[0] = surfaceIndex | ( VK_TESS_ITEM_GRID << 24 );
		item.a[1] = t;
		item.a[2] = n | ( (uint32_t)vkt.edgeLevels[shape->triEdges[t * 3]] << 8 )
			| ( (uint32_t)vkt.edgeLevels[shape->triEdges[t * 3 + 1]] << 16 ) | ( (uint32_t)vkt.edgeLevels[shape->triEdges[t * 3 + 2]] << 24 );
		item.a[3] = vtx;
		item.b[0] = tri;
		vkt.items.push_back( item );
		vtx += ( n + 1 ) * ( n + 2 ) / 2;
		tri += n * n;
	}

	out.firstVertex = vkt.totalVertexes;
	out.numVerts = outVerts;
	out.firstIndex = vkt.totalTriangles * 3;
	out.numIndexes = outTris * 3;
	out.maxOffset = maxOffset;
	vkt.totalVertexes = vtx;
	vkt.totalTriangles = tri;
	vkt.maxOffset = Max( vkt.maxOffset, out.maxOffset );
	return true;
}

/*
=====================
VK_Lod_Select

The coarsest simplified level whose error, seen from the eye at the nearest point of the surface's bounds, stays
under r_vkLodPixels. Levels are made the first time a mesh is far enough to want one.
=====================
*/
bool VK_Lod_Select( const drawSurf_t *surf, int slot, const idBounds &localBounds, const void *verts, int numVerts,
		const void *indexes, int numIndexes, int &lod, uint32_t &firstIndex, uint32_t &count ) {
	if ( !vkt.initialized || !vkt.view || !r_vkMeshLod.GetBool() || !surf->space || !surf->material ) {
		return false;
	}
	if ( numIndexes / 3 < r_vkLodMinTriangles.GetInteger() || surf->space->weaponDepthHack || surf->material->HasGui() ) {
		return false;
	}
	idVec3 localEye;
	R_GlobalPointToLocal( surf->space->modelMatrix, vkt.viewOrigin, localEye );
	float dist = VK_BoundsDistance( localBounds, localEye );
	// world units one pixel covers there, times the allowed pixels
	float allowed = r_vkLodPixels.GetFloat() * Max( dist, 1.0f ) / Max( vkt.pixelsPerUnit, 1e-3f );
	vkShape_t *shape = VK_Shape_Get( surf, slot, verts, numVerts, indexes, numIndexes );
	if ( !shape->lodsTried ) {
		// not worth the work while even a lossless level would barely change anything on screen
		if ( allowed < localBounds.GetRadius() * 0.002f ) {
			return false;
		}
		VK_Shape_Lods( shape, (const idDrawVert *)verts, (const glIndex_t *)indexes );
	}
	int best = -1;
	for ( int i = 0; i < shape->numLods; i++ ) {
		if ( shape->lodError[i] <= allowed ) {
			best = i;
		}
	}
	if ( best < 0 ) {
		return false;
	}
	lod = best + 1;
	firstIndex = shape->lodRanges[best].first;
	count = shape->lodRanges[best].count;
	vkt.lodSurfaces++;
	return true;
}
// End of Code Modification - Tessellation LOD

float VK_Tess_DecalTolerance( void ) {
	return vkt.surfaces.empty() ? 0.0f : vkt.maxOffset;
}

void VK_Tess_Stats( int &surfaces, int &triangles, int &lodSurfaces ) {
	surfaces = (int)vkt.surfaces.size();
	triangles = (int)vkt.totalTriangles;
	lodSurfaces = vkt.lodSurfaces;
}

// Code Modification - Tessellation Culling: base triangles of tessellated surfaces left coarse in this view
int VK_Tess_CulledTriangles( void ) {
	return (int)vkt.culledTriangles;
}
// End of Code Modification - Tessellation Culling

// grows a per view upload buffer to hold count records
static bool VK_Tess_EnsureBuffer( nvrhi::BufferHandle &buffer, uint64_t &capacity, size_t count, uint32_t stride, const char *name ) {
	if ( buffer && capacity >= count ) {
		return true;
	}
	uint64_t want = 256;
	while ( want < count ) {
		want *= 2;
	}
	nvrhi::BufferDesc desc;
	desc.byteSize = want * stride;
	desc.structStride = stride;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	buffer = vkr.device->createBuffer( desc );
	capacity = buffer ? want : 0;
	return buffer != nullptr;
}

// main thread, after the view's scene is built: the area's place behind the CPU written part of the dynamic pool,
// the budget for the next frames, buffers and the binding set for the upload pass
void VK_Tess_PrepareView( nvrhi::IBuffer *staticVertices, nvrhi::IBuffer *staticIndexes, nvrhi::IBuffer *dynamicVertices,
		nvrhi::IBuffer *dynamicIndexes, uint32_t vertexBase, uint32_t indexBase ) {
	vkt.ready = false;
	// Code Modification - Tessellation LOD: over the budget, longer edges next frame; with room, back towards the
	// requested length
	// Code Modification - Tessellation Detail: the fuller of the two budgets decides
	float use = Max( (float)vkt.wantedTriangles / (float)Max( 1, r_vkTessMaxTriangles.GetInteger() ),
		(float)vkt.wantedVertexes / (float)Max( 1, r_vkTessMaxVertices.GetInteger() ) );
	if ( use > 1.0f ) {
		vkt.quality = Max( 0.05f, vkt.quality * idMath::Sqrt( 1.0f / use ) * 0.95f );
	} else if ( use < 0.5f && vkt.quality < 1.0f ) {
	// End of Code Modification - Tessellation Detail
		vkt.quality = Min( 1.0f, vkt.quality * 1.05f );
	}
	// End of Code Modification - Tessellation LOD
	if ( vkt.items.empty() ) {
		return;
	}
	vkt.vertexBase = vertexBase;
	vkt.indexBase = indexBase;
	if ( !VK_Tess_EnsureBuffer( vkt.itemBuffer, vkt.itemCapacity, vkt.items.size(), sizeof( vkTessItem_t ), "tessellation items" )
		|| !VK_Tess_EnsureBuffer( vkt.surfaceBuffer, vkt.surfaceCapacity, vkt.surfaces.size(), sizeof( vkTessSurface_t ), "tessellation surfaces" ) ) {
		return;
	}
	const void *key[7] = { vkt.itemBuffer.Get(), staticVertices, staticIndexes, vkt.topology.Get(), vkt.surfaceBuffer.Get(), dynamicVertices, dynamicIndexes };
	if ( !vkt.set || memcmp( key, vkt.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc desc;
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkt.itemBuffer ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, staticVertices ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, staticIndexes ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, vkt.topology ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 4, vkt.surfaceBuffer ) );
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
	memset( &push, 0, sizeof( push ) );
	push.total = total;
	push.numItems = (uint32_t)vkt.items.size();
	push.groupsX = Min( groups, 65535u );
	push.vertexBase = vkt.vertexBase;
	push.indexBase = vkt.indexBase;
	nvrhi::ComputeState state;
	state.pipeline = pipeline;
	state.bindings = { vkt.set, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( push.groupsX, ( groups + push.groupsX - 1 ) / push.groupsX, 1 );
}

// in the scene upload pass, after the dynamic pool's upload: fills the reserved tessellation area
void VK_Tess_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkt.ready || vkt.items.empty() ) {
		return;
	}
	cmd->writeBuffer( vkt.itemBuffer, vkt.items.data(), vkt.items.size() * sizeof( vkTessItem_t ) );
	cmd->writeBuffer( vkt.surfaceBuffer, vkt.surfaces.data(), vkt.surfaces.size() * sizeof( vkTessSurface_t ) );
	VK_Tess_Dispatch( cmd, vkt.vertexPipeline, vkt.totalVertexes );
	VK_Tess_Dispatch( cmd, vkt.indexPipeline, vkt.totalTriangles );
}
// End of Code Modification - Displacement Tessellation ///////////////////////////////////////////////
