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

// Code Modification - Vulkan Renderer Stage 5 ////////////////////////////////////////////////////////
// The ray tracing world: bottom level acceleration structures of the scene's geometry and the top level
// structure of each frame. See "Ray tracing world" in vk_local.h.
//
// Why this split: static geometry (map surfaces, idle models) keeps its vertex cache block for many
// frames, so its BLAS is built once, when the slot first shows up (the first frame of a level builds most
// of them), and is dropped when the vertex cache frees the slot. Frame temporary geometry (CPU deformed
// or skinned surfaces) changes every frame and gets a fast build from a per frame pool of BLASes, which
// costs less than tracking which ones could be refit. The TLAS is rebuilt every frame from the instance
// table (moving entities just change their transforms), on the async compute queue when there is one;
// each frame slot has its own TLAS, so a frame in flight never sees the next one's build.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Ray Tracing Statistics: mars_city1 spent 10 to 45 ms per frame in BLAS builds
idCVar r_vkShowBlas( "r_vkShowBlas", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print the BLAS builds of every view (static / dynamic counts and triangles, instances)" );
// End of Code Modification - Ray Tracing Statistics
idCVar r_vkRayTracing( "r_vkRayTracing", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: build the ray tracing world (needed by the ray traced shadows); 0 turns every ray traced "
	"effect off" );

const int VK_DRAWVERT_BYTES = 15 * sizeof( float );	// idDrawVert, as the scene pools store it

typedef struct {
	nvrhi::rt::AccelStructHandle	as;
	uint32_t						maxTriangles;
	uint32_t						maxVertexes;
} vkDynamicBlas_t;

typedef struct {
	nvrhi::rt::IAccelStruct *		as;
	nvrhi::rt::GeometryDesc			geometry;
} vkBlasBuild_t;

static struct {
	bool										initialized;

	std::unordered_map<int, nvrhi::rt::AccelStructHandle>	staticBlas;		// geometry slot -> BLAS

	nvrhi::rt::AccelStructHandle				tlas[VK_MAX_FRAMES];
	uint32_t									tlasCapacity[VK_MAX_FRAMES];
	std::vector<vkDynamicBlas_t>				dynamicBlas[VK_MAX_FRAMES];

	// this frame, captured on the main thread for the recording threads
	std::vector<vkBlasBuild_t>					builds;
	std::vector<nvrhi::rt::InstanceDesc>		instances;
	nvrhi::rt::IAccelStruct *					frameTlas;
	nvrhi::rt::IAccelStruct *					builtTlas;		// what VK_RT_TLAS() returns
} vkrt;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

void VK_RT_Init( void ) {
	vkrt.initialized = vkr.rayQuery;
	vkrt.frameTlas = vkrt.builtTlas = NULL;
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkrt.tlasCapacity[i] = 0;
	}
	if ( !vkrt.initialized ) {
		common->Warning( "Vulkan: no ray query support, the ray traced effects are off" );
	}
}

void VK_RT_Shutdown( void ) {
	vkrt.initialized = false;
	vkrt.builds.clear();
	vkrt.instances.clear();
	vkrt.staticBlas.clear();
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkrt.tlas[i] = nullptr;
		vkrt.tlasCapacity[i] = 0;
		vkrt.dynamicBlas[i].clear();
	}
	vkrt.frameTlas = vkrt.builtTlas = NULL;
}

void VK_RT_FreeSlot( int slot ) {
	// NVRHI keeps the structure alive until the command lists that use it have finished
	vkrt.staticBlas.erase( slot );
	// Code Modification - Tessellation LOD: and the BLASes of its simplified levels
	for ( int lod = 1; lod <= VK_SLOT_MAX_LODS; lod++ ) {
		vkrt.staticBlas.erase( slot | ( lod << VK_SLOT_LOD_SHIFT ) );
	}
	// End of Code Modification - Tessellation LOD
}

nvrhi::rt::IAccelStruct *VK_RT_TLAS( void ) {
	return vkrt.builtTlas;
}

/*
================================================================================================

	Building

================================================================================================
*/

static nvrhi::rt::GeometryDesc VK_BlasGeometry( const vkGpuGeometry_t &geo, bool opaque ) {
	bool dynamic = ( geo.flags & VK_GEOMETRY_DYNAMIC ) != 0;
	nvrhi::rt::GeometryTriangles tris;
	tris.setVertexBuffer( dynamic ? VK_Scene_DynamicVertices() : VK_Scene_StaticVertices() )
		.setVertexOffset( (uint64_t)geo.firstVertex * VK_DRAWVERT_BYTES )
		.setVertexCount( geo.numVerts )
		.setVertexStride( VK_DRAWVERT_BYTES )
		.setVertexFormat( nvrhi::Format::RGB32_FLOAT )
		.setIndexBuffer( dynamic ? VK_Scene_DynamicIndexes() : VK_Scene_StaticIndexes() )
		.setIndexOffset( (uint64_t)geo.firstIndex * sizeof( uint32_t ) )
		.setIndexCount( geo.numIndexes )
		.setIndexFormat( nvrhi::Format::R32_UINT );
	nvrhi::rt::GeometryDesc desc;
	desc.setTriangles( tris );
	// alpha tested instances override this per instance (ForceNonOpaque), so the any hit candidates
	// reach the shaders' alpha test only for them
	desc.setFlags( opaque ? nvrhi::rt::GeometryFlags::Opaque : nvrhi::rt::GeometryFlags::None );
	return desc;
}

static uint32_t VK_RoundUpPow2( uint32_t v ) {
	uint32_t p = 64;
	while ( p < v ) {
		p <<= 1;
	}
	return p;
}

// a BLAS of the frame slot's pool big enough for this geometry (each one is used once per frame)
static nvrhi::rt::IAccelStruct *VK_DynamicBlas( const vkGpuGeometry_t &geo, size_t &used ) {
	std::vector<vkDynamicBlas_t> &pool = vkrt.dynamicBlas[vkr.frameIndex];
	uint32_t tris = geo.numIndexes / 3;
	// pool entries are handed out in order; a smaller one is replaced by a larger one
	if ( used < pool.size() && pool[used].maxTriangles >= tris && pool[used].maxVertexes >= geo.numVerts ) {
		return pool[used++].as;
	}
	vkDynamicBlas_t entry;
	entry.maxTriangles = VK_RoundUpPow2( tris );
	entry.maxVertexes = VK_RoundUpPow2( geo.numVerts );
	if ( used < pool.size() ) {
		entry.maxTriangles = Max( entry.maxTriangles, pool[used].maxTriangles );
		entry.maxVertexes = Max( entry.maxVertexes, pool[used].maxVertexes );
	}
	nvrhi::rt::GeometryTriangles sizing;
	sizing.setVertexCount( entry.maxVertexes ).setVertexStride( VK_DRAWVERT_BYTES ).setVertexFormat( nvrhi::Format::RGB32_FLOAT )
		.setIndexCount( entry.maxTriangles * 3 ).setIndexFormat( nvrhi::Format::R32_UINT );
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName( "dynamic BLAS" );
	desc.addBottomLevelGeometry( nvrhi::rt::GeometryDesc().setTriangles( sizing ) );
	desc.setBuildFlags( nvrhi::rt::AccelStructBuildFlags::PreferFastBuild );
	entry.as = vkr.device->createAccelStruct( desc );
	if ( !entry.as ) {
		return NULL;
	}
	if ( used < pool.size() ) {
		pool[used] = entry;
	} else {
		pool.push_back( entry );
	}
	return pool[used++].as;
}

static nvrhi::rt::IAccelStruct *VK_StaticBlas( int slot, const vkGpuGeometry_t &geo, bool opaque ) {
	std::unordered_map<int, nvrhi::rt::AccelStructHandle>::iterator it = vkrt.staticBlas.find( slot );
	if ( it != vkrt.staticBlas.end() ) {
		return it->second;
	}
	nvrhi::rt::GeometryDesc geometry = VK_BlasGeometry( geo, opaque );
	nvrhi::rt::AccelStructDesc desc;
	desc.setDebugName( "static BLAS" );
	desc.addBottomLevelGeometry( geometry );
	desc.setBuildFlags( nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
	nvrhi::rt::AccelStructHandle as = vkr.device->createAccelStruct( desc );
	if ( !as ) {
		return NULL;
	}
	vkrt.staticBlas[slot] = as;
	vkBlasBuild_t build = { as, geometry };
	vkrt.builds.push_back( build );
	return as;
}

static void VK_BlasPass( nvrhi::ICommandList *cmd, void * ) {
	for ( size_t i = 0; i < vkrt.builds.size(); i++ ) {
		const vkBlasBuild_t &b = vkrt.builds[i];
		nvrhi::rt::AccelStructBuildFlags flags = b.as->getDesc().buildFlags;
		cmd->buildBottomLevelAccelStruct( b.as, &b.geometry, 1, flags );
	}
}

static void VK_TlasPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->buildTopLevelAccelStruct( vkrt.frameTlas, vkrt.instances.data(), vkrt.instances.size(),
		nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

int VK_RT_AddPasses( int scenePass ) {
	vkrt.builds.clear();
	vkrt.instances.clear();
	if ( !vkrt.initialized || !r_vkRayTracing.GetBool() || scenePass < 0 ) {
		vkrt.builtTlas = NULL;
		return -1;
	}

	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuGeometry_t> &geometries = VK_Scene_GeometryTable();
	size_t dynamicUsed = 0;
	std::unordered_map<uint32_t, nvrhi::rt::IAccelStruct *> frameDynamic;	// geometry index -> this frame's BLAS
	for ( size_t i = 0; i < instances.size(); i++ ) {
		const vkGpuInstance_t &inst = instances[i];
		if ( !( inst.flags & ( VK_INSTANCE_OPAQUE | VK_INSTANCE_PERFORATED ) ) || ( inst.flags & VK_INSTANCE_DECAL ) ) {
			continue;	// translucent surfaces and decals don't block light
		}
		// Code Modification - Tessellation Ray Tracing Proxy: a proxy with the base mesh is traced instead
		if ( inst.flags & VK_INSTANCE_NO_RT ) {
			continue;
		}
		// End of Code Modification - Tessellation Ray Tracing Proxy
		if ( inst.geometry >= geometries.size() ) {
			continue;
		}
		const vkGpuGeometry_t &geo = geometries[inst.geometry];
		if ( geo.numIndexes < 3 || geo.numVerts == 0 ) {
			continue;
		}
		// Code Modification - Tessellation Ray Tracing Proxy: proxies go through CandidateBlocks (rt_shadow.glsl)
		bool opaque = ( inst.flags & ( VK_INSTANCE_PERFORATED | VK_INSTANCE_TESS_PROXY ) ) == 0;
		// End of Code Modification - Tessellation Ray Tracing Proxy
		nvrhi::rt::IAccelStruct *blas = NULL;
		if ( geo.flags & VK_GEOMETRY_DYNAMIC ) {
			std::unordered_map<uint32_t, nvrhi::rt::IAccelStruct *>::iterator it = frameDynamic.find( inst.geometry );
			if ( it != frameDynamic.end() ) {
				blas = it->second;
			} else {
				blas = VK_DynamicBlas( geo, dynamicUsed );
				if ( blas ) {
					vkBlasBuild_t build = { blas, VK_BlasGeometry( geo, true ) };
					build.geometry.setFlags( nvrhi::rt::GeometryFlags::None );
					vkrt.builds.push_back( build );
				}
				frameDynamic[inst.geometry] = blas;
			}
		} else {
			int slot = VK_Scene_GeometrySlot( (int)inst.geometry );
			if ( slot < 0 ) {
				continue;
			}
			// the geometry flag only matters for the any hit candidates; instance flags decide per instance
			blas = VK_StaticBlas( slot, geo, false );
		}
		if ( !blas ) {
			continue;
		}

		nvrhi::rt::InstanceDesc desc;
		memcpy( desc.transform, inst.model, sizeof( desc.transform ) );
		desc.instanceID = (uint32_t)i;		// the scene instance: the shaders' alpha test reads it
		desc.instanceMask = ( ( inst.flags & VK_INSTANCE_CASTS_SHADOWS ) ? VK_RT_MASK_SHADOW : 0 )
			| ( ( inst.flags & VK_INSTANCE_RT_ONLY ) ? 0 : VK_RT_MASK_VISIBLE )
			// Code Modification - Vulkan Renderer Stage 7b: what particles collide with
			| ( ( inst.flags & ( VK_INSTANCE_TRANSLUCENT | VK_INSTANCE_WEAPON | VK_INSTANCE_MODEL_HACK | VK_INSTANCE_DECAL ) ) ? 0 : VK_RT_MASK_SOLID );
		desc.instanceContributionToHitGroupIndex = 0;
		// Doom 3 shadows don't depend on facing (shadow volumes cap both sides)
		// Code Modification - Alpha Textures: surfaces with a reversed copy in the same plane keep triangle culling, which only
		// the closest hit rays ask for (RT_CLOSEST_HIT_FLAGS in rt_shadow.glsl), shadow rays still see both sides
		desc.flags = ( inst.flags & VK_INSTANCE_BACK_TWIN ) ? nvrhi::rt::InstanceFlags::None : nvrhi::rt::InstanceFlags::TriangleCullDisable;
		desc.flags = desc.flags | ( opaque ? nvrhi::rt::InstanceFlags::ForceOpaque : nvrhi::rt::InstanceFlags::ForceNonOpaque );
		// End of Code Modification - Alpha Textures
		desc.bottomLevelAS = blas;
		vkrt.instances.push_back( desc );
	}
	if ( vkrt.instances.empty() ) {
		vkrt.builtTlas = NULL;
		return -1;
	}

	// this frame slot's TLAS, grown as needed
	int slot = vkr.frameIndex;
	if ( !vkrt.tlas[slot] || vkrt.tlasCapacity[slot] < vkrt.instances.size() ) {
		uint32_t capacity = VK_RoundUpPow2( (uint32_t)vkrt.instances.size() );
		nvrhi::rt::AccelStructDesc desc;
		desc.setDebugName( "TLAS" );
		desc.setIsTopLevel( true );
		desc.setTopLevelMaxInstances( capacity );
		desc.setBuildFlags( nvrhi::rt::AccelStructBuildFlags::PreferFastTrace );
		vkrt.tlas[slot] = vkr.device->createAccelStruct( desc );
		vkrt.tlasCapacity[slot] = vkrt.tlas[slot] ? capacity : 0;
		if ( !vkrt.tlas[slot] ) {
			vkrt.builtTlas = NULL;
			return -1;
		}
	}
	vkrt.frameTlas = vkrt.tlas[slot];
	vkrt.builtTlas = vkrt.frameTlas;

	// Code Modification - Ray Tracing Statistics
	if ( r_vkShowBlas.GetBool() ) {
		int staticBuilds = 0, dynamicBuilds = 0;
		uint64_t staticTris = 0, dynamicTris = 0;
		for ( size_t i = 0; i < vkrt.builds.size(); i++ ) {
			const nvrhi::rt::GeometryTriangles &t = vkrt.builds[i].geometry.geometryData.triangles;
			if ( vkrt.builds[i].as->getDesc().buildFlags == nvrhi::rt::AccelStructBuildFlags::PreferFastBuild ) {
				dynamicBuilds++;
				dynamicTris += t.indexCount / 3;
			} else {
				staticBuilds++;
				staticTris += t.indexCount / 3;
			}
		}
		common->Printf( "BLAS %s view: %d static builds (%llu tris), %d dynamic builds (%llu tris), %d instances, %d static BLASes kept\n",
			VK_Backend_IsHistoryView() ? "main" : "sub", staticBuilds, (unsigned long long)staticTris, dynamicBuilds,
			(unsigned long long)dynamicTris, (int)vkrt.instances.size(), (int)vkrt.staticBlas.size() );
	}
	// End of Code Modification - Ray Tracing Statistics

	// BLAS builds read the scene pools the scene pass uploads; the TLAS reads the BLASes
	int blasPass = -1;
	if ( !vkrt.builds.empty() ) {
		blasPass = VK_Graph_AddPass( "BLAS builds", VKQ_GRAPHICS, VK_BlasPass, NULL );
		VK_Graph_DependsOn( blasPass, scenePass );
	}
	int tlasPass = VK_Graph_AddPass( "TLAS build", VKQ_ASYNC, VK_TlasPass, NULL );
	VK_Graph_DependsOn( tlasPass, scenePass );
	if ( blasPass >= 0 ) {
		VK_Graph_DependsOn( tlasPass, blasPass );
	}
	return tlasPass;
}
// End of Code Modification - Vulkan Renderer Stage 5 /////////////////////////////////////////////////
