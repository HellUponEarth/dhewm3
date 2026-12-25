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

// Code Modification - GPU Blood Fluid ////////////////////////////////////////////////////////////////
//
// The blood of framework/fluid/FluidSim.cpp on the graphics card (r_vkBloodFluid 1): moving the drops, their pressure on
// each other, collisions with the level, doors and bodies, and the surface mesh. framework/fluid/FluidGpu.h explains how
// it gets its input and who gets the results.
//
//   packet    one step of the game: new drops, colliders, how many sub steps
//   set       the finished meshes of all regions of the level, in one vertex and one index buffer. The game puts regions on
//             screen some frames later (they have to be known to it as render entities), so there is a ring of sets, and the
//             scene copies the regions of the one the game has seen last (VK_Fluid_CopySet).
//
// The compute passes run once per frame in the main view. Nothing is allocated before the first packet, and with
// r_vkBloodFluid 0 there are none.

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "framework/fluid/FluidGpu.h"

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

static idCVar r_vkBloodFluid( "r_vkBloodFluid", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"3D blood is simulated by 1 = the graphics card, 0 = the processor" );
static idCVar r_vkBloodFluidMs( "r_vkBloodFluidMs", "3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"milliseconds per frame the graphics card may spend on 3D blood before the oldest blood dries sooner", 0.1f, 50.0f );

const int FLUID_SETS = 8;
const int FLUID_READBACKS = 4;
const int FLUID_FRAME_PACKETS = 4;			// more than that wait for the next frame
const uint32_t FLUID_GRID = 16384;			// the constants of fluid_common.glsl
const uint32_t FLUID_MESH_PLACES = fluid::GPU_MAX_REGIONS * 1024;
const uint32_t FLUID_REFS_PER_DROP = 16;
const uint32_t FLUID_COUNTERS = 160;
const uint32_t FLUID_FIRST_VERTS = 49152;
const uint32_t FLUID_MOST_VERTS = 196608;

enum { FC_DROPS, FC_AWAKE, FC_TOUCHES, FC_BRICKS, FC_VERTEXES, FC_INDEXES, FC_RECYCLED, FC_REGIONS_FULL, FC_HISTOGRAM = 32 };

enum { FP_COUNT, FP_SPAWN, FP_CLEAR, FP_PREDICT, FP_SCAN, FP_SORT, FP_DENSITY, FP_PRESSURE, FP_COLLIDE, FP_REST, FP_SHOWN, FP_MESH, FP_EMIT, FP_NUM };

enum { FU_DROPS, FU_OTHER_DROPS, FU_GRID, FU_GRID_SUMS, FU_GRID_ITEMS, FU_SHIFTS, FU_COUNTERS, FU_TOUCHES, FU_BRICK_KEYS, FU_BRICKS,
	FU_BRICK_REFS, FU_BRICK_LIST, FU_MESH_COUNTS, FU_MESH_SUMS, FU_REGIONS, FU_SCRATCH_VERTS, FU_SCRATCH_INDEXES, FU_OUT_VERTS,
	FU_OUT_INDEXES, FU_DROP_MESHES, FU_ARGS, FU_NUM };

typedef struct fluidPush_s {
	uint32_t				op, numDrops, firstCollider, value;
} fluidPush_t;

typedef struct fluidParams_s {
	float					gravity[4], view[4], time[4], surface[4];
	uint32_t				counts[4], world[4], limits[4];
	float					recycle[4];
} fluidParams_t;

typedef struct fluidSet_s {
	uint64_t				serial;			// 0 = never written
	uint32_t				epoch;
	uint32_t				numVerts, numIndexes;
	uint32_t				maxVerts;
	nvrhi::BufferHandle		verts, indexes;
	nvrhi::BindingSetHandle	bindings[2];	// by which of the drop buffers is the current one
	std::unordered_map<uint32_t, fluid::GpuRegion> regions;	// known when the result was read
} fluidSet_t;

typedef struct fluidReadback_s {
	nvrhi::BufferHandle		buffer;
	bool					busy;
	uint64_t				frameSerial;
	uint32_t				epoch, number;
	int						set;			// -1 = no surface was made
	uint64_t				setSerial;
	uint32_t				maxVerts;
} fluidReadback_t;

static struct vkFluid_s {
	bool					initialized;
	nvrhi::BindingLayoutHandle layout;
	nvrhi::ComputePipelineHandle pipelines[FP_NUM];

	uint32_t				maxDrops;		// room in the buffers
	uint32_t				maxVerts;		// of a set
	nvrhi::BufferHandle		buffers[FU_NUM];	// the out buffers are in the sets
	nvrhi::BufferHandle		params, colliders, newDrops;
	nvrhi::BufferHandle		tris, cells, refs;
	size_t					trisRoom, cellsRoom, refsRoom;

	bool					clear;			// no blood on the graphics card yet, or another level
	int						current;		// which drop buffer
	uint32_t				epoch;
	std::vector<std::shared_ptr<const fluid::GpuMesh> > meshes;	// of the epoch, for larger buffers and a restarted device
	size_t					uploadedMeshes;

	fluidSet_t				sets[FLUID_SETS];
	uint64_t				nextSet;
	fluidReadback_t			readbacks[FLUID_READBACKS];

	// this frame's pass
	std::vector<std::unique_ptr<fluid::GpuPacket> > packets;
	nvrhi::BufferHandle		oldDrops;		// to be copied, the buffers grew
	uint32_t				oldDropsSize;
	int						writeSet, readback;

	int						viewSet;		// the one the scene of this view shows, -1 = none
} vkfl;

// ---- between the threads ----
static std::atomic<bool>	vkFluidReady( false );
static std::mutex			vkFluidLock;
static std::deque<std::unique_ptr<fluid::GpuPacket> > vkFluidPackets;
static std::deque<std::unique_ptr<fluid::GpuResult> > vkFluidResults;
static std::mutex			vkFluidListenerLock;
static void					(*vkFluidListener)( void );
static uint64_t				vkFluidCollected;		// main thread
static struct { int frameCount; uint64_t set; } vkFluidFrames[8];

bool VK_Fluid_Wanted( void ) {
	return vkFluidReady.load() && r_vkBloodFluid.GetBool();
}

int VK_Fluid_Backlog( void ) {
	std::lock_guard<std::mutex> l( vkFluidLock );
	return (int)vkFluidPackets.size();
}

float VK_Fluid_BudgetMs( void ) {
	return r_vkBloodFluidMs.GetFloat();
}

void VK_Fluid_Submit( std::unique_ptr<fluid::GpuPacket> packet ) {
	std::lock_guard<std::mutex> l( vkFluidLock );
	vkFluidPackets.push_back( std::move( packet ) );
}

bool VK_Fluid_TakeResult( std::unique_ptr<fluid::GpuResult> &result ) {
	std::lock_guard<std::mutex> l( vkFluidLock );
	if ( vkFluidResults.empty() ) {
		return false;
	}
	result = std::move( vkFluidResults.front() );
	vkFluidResults.pop_front();
	return true;
}

void VK_Fluid_DropQueues( void ) {
	std::lock_guard<std::mutex> l( vkFluidLock );
	vkFluidPackets.clear();
	vkFluidResults.clear();
}

void VK_Fluid_SetListener( void (*listener)( void ) ) {
	std::lock_guard<std::mutex> l( vkFluidListenerLock );
	vkFluidListener = listener;
}

void VK_Fluid_Collected( uint64_t set ) {
	vkFluidCollected = set;
}

// The back end may be a frame behind the game: what the game had collected goes along with the frame.
void VK_Fluid_FrontEnd( void ) {
	vkFluidFrames[tr.frameCount & 7].frameCount = tr.frameCount;
	vkFluidFrames[tr.frameCount & 7].set = vkFluidCollected;
}

static uint64_t Fluid_FrameSet( void ) {
	const int i = backEnd.frameCount & 7;
	return vkFluidFrames[i].frameCount == backEnd.frameCount ? vkFluidFrames[i].set : 0;
}

// ---- resources ----

static nvrhi::BufferHandle Fluid_Buffer( const char *name, uint64_t bytes, uint32_t stride, bool writable ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.debugName = name;
	desc.canHaveUAVs = writable;
	desc.initialState = writable ? nvrhi::ResourceStates::UnorderedAccess : nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

static nvrhi::BindingLayoutHandle Fluid_CreateLayout( void ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	desc.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( fluidPush_t ) ) );
	desc.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	for ( int i = 0; i < 5; i++ ) {
		desc.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	for ( int i = 0; i < FU_NUM; i++ ) {
		desc.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( i ) );
	}
	return vkr.device->createBindingLayout( desc );
}

void VK_Fluid_Init( void ) {
	static const char *const shaders[FP_NUM] = { "fluid_count.comp", "fluid_spawn.comp", "fluid_clear.comp", "fluid_predict.comp",
		"fluid_scan.comp", "fluid_sort.comp", "fluid_density.comp", "fluid_pressure.comp", "fluid_collide.comp", "fluid_rest.comp",
		"fluid_shown.comp", "fluid_mesh.comp", "fluid_emit.comp" };
	vkfl.initialized = false;
	vkfl.viewSet = -1;
	vkfl.clear = true;
	vkfl.uploadedMeshes = 0;
	vkfl.maxDrops = 0;
	vkfl.maxVerts = FLUID_FIRST_VERTS;
	vkfl.layout = Fluid_CreateLayout();
	for ( int p = 0; p < FP_NUM; p++ ) {
		const vkShaderBinary_t *bin = VK_FindShaderBinary( shaders[p] );
		nvrhi::ShaderHandle cs;
		if ( bin ) {
			cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
		}
		if ( cs && vkfl.layout ) {
			vkfl.pipelines[p] = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( cs ).addBindingLayout( vkfl.layout ) );
		}
		if ( !vkfl.pipelines[p] ) {
			common->Warning( "Vulkan: the pipeline of %s failed, 3D blood stays on the processor", shaders[p] );
			return;
		}
	}
	vkfl.initialized = true;
	vkFluidReady.store( true );
}

// The meshes the blood collides with stay in memory: a restarted device gets them again, with no blood on them.
void VK_Fluid_Shutdown( void ) {
	vkFluidReady.store( false );
	vkfl.initialized = false;
	vkfl.layout = nullptr;
	for ( int p = 0; p < FP_NUM; p++ ) {
		vkfl.pipelines[p] = nullptr;
	}
	for ( int i = 0; i < FU_NUM; i++ ) {
		vkfl.buffers[i] = nullptr;
	}
	vkfl.params = vkfl.colliders = vkfl.newDrops = vkfl.tris = vkfl.cells = vkfl.refs = vkfl.oldDrops = nullptr;
	vkfl.trisRoom = vkfl.cellsRoom = vkfl.refsRoom = 0;
	for ( int i = 0; i < FLUID_SETS; i++ ) {
		vkfl.sets[i] = fluidSet_t();
	}
	for ( int i = 0; i < FLUID_READBACKS; i++ ) {
		vkfl.readbacks[i] = fluidReadback_t();
	}
	vkfl.packets.clear();
	vkfl.maxDrops = 0;
	vkfl.viewSet = -1;
}

static void Fluid_DropBindings( void ) {
	for ( int i = 0; i < FLUID_SETS; i++ ) {
		vkfl.sets[i].bindings[0] = vkfl.sets[i].bindings[1] = nullptr;
	}
}

static bool Fluid_EnsureBuffers( uint32_t maxDrops ) {
	if ( !vkfl.params ) {
		nvrhi::BufferDesc desc;
		desc.byteSize = sizeof( fluidParams_t );
		desc.debugName = "blood constants";
		desc.isConstantBuffer = true;
		desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
		desc.keepInitialState = true;
		vkfl.params = vkr.device->createBuffer( desc );
		vkfl.colliders = Fluid_Buffer( "blood colliders", 64 * 4 * sizeof( fluid::GpuCollider ), sizeof( fluid::GpuCollider ), false );
		vkfl.buffers[FU_GRID] = Fluid_Buffer( "blood grid", FLUID_GRID * 4 * 4, 4, true );
		vkfl.buffers[FU_GRID_SUMS] = Fluid_Buffer( "blood grid sums", 256 * 4, 4, true );
		vkfl.buffers[FU_COUNTERS] = Fluid_Buffer( "blood counters", FLUID_COUNTERS * 4, 4, true );
		vkfl.buffers[FU_TOUCHES] = Fluid_Buffer( "blood touches", fluid::GPU_MAX_TOUCHES * sizeof( fluid::GpuTouch ), sizeof( fluid::GpuTouch ), true );
		vkfl.buffers[FU_BRICK_KEYS] = Fluid_Buffer( "blood brick keys", FLUID_GRID * 4, 4, true );
		vkfl.buffers[FU_BRICKS] = Fluid_Buffer( "blood bricks", FLUID_GRID * 32, 32, true );
		vkfl.buffers[FU_BRICK_LIST] = Fluid_Buffer( "blood brick list", FLUID_GRID * 4, 4, true );
		vkfl.buffers[FU_MESH_COUNTS] = Fluid_Buffer( "blood mesh sizes", FLUID_MESH_PLACES * 8, 8, true );
		vkfl.buffers[FU_MESH_SUMS] = Fluid_Buffer( "blood mesh sums", FLUID_MESH_PLACES / 256 * 8, 8, true );
		vkfl.buffers[FU_REGIONS] = Fluid_Buffer( "blood regions", fluid::GPU_MAX_REGIONS * sizeof( fluid::GpuRegion ), sizeof( fluid::GpuRegion ), true );
		nvrhi::BufferDesc args;
		args.byteSize = 16;
		args.structStride = 4;
		args.debugName = "blood bricks to mesh";
		args.canHaveUAVs = true;
		args.isDrawIndirectArgs = true;
		args.initialState = nvrhi::ResourceStates::UnorderedAccess;
		args.keepInitialState = true;
		vkfl.buffers[FU_ARGS] = vkr.device->createBuffer( args );
		for ( int i = 0; i < FLUID_READBACKS; i++ ) {
			nvrhi::BufferDesc read;
			read.byteSize = FLUID_COUNTERS * 4 + fluid::GPU_MAX_REGIONS * sizeof( fluid::GpuRegion ) + fluid::GPU_MAX_TOUCHES * sizeof( fluid::GpuTouch );
			read.debugName = "blood readback";
			read.cpuAccess = nvrhi::CpuAccessMode::Read;
			read.initialState = nvrhi::ResourceStates::CopyDest;
			read.keepInitialState = true;
			vkfl.readbacks[i].buffer = vkr.device->createBuffer( read );
			if ( !vkfl.readbacks[i].buffer ) {
				return false;
			}
		}
		vkfl.clear = true;
	}
	if ( maxDrops > vkfl.maxDrops ) {
		uint32_t room = 4096;
		while ( room < maxDrops ) {
			room *= 2;
		}
		if ( vkfl.maxDrops > 0 && !vkfl.clear ) {
			vkfl.oldDrops = vkfl.buffers[vkfl.current ? FU_OTHER_DROPS : FU_DROPS];
			vkfl.oldDropsSize = vkfl.maxDrops * sizeof( fluid::GpuDrop );
		}
		vkfl.current = 0;
		vkfl.maxDrops = room;
		vkfl.newDrops = Fluid_Buffer( "new blood", (uint64_t)room * sizeof( fluid::GpuDrop ), sizeof( fluid::GpuDrop ), false );
		vkfl.buffers[FU_DROPS] = Fluid_Buffer( "blood drops", (uint64_t)room * sizeof( fluid::GpuDrop ), sizeof( fluid::GpuDrop ), true );
		vkfl.buffers[FU_OTHER_DROPS] = Fluid_Buffer( "blood drops, sorted", (uint64_t)room * sizeof( fluid::GpuDrop ), sizeof( fluid::GpuDrop ), true );
		vkfl.buffers[FU_GRID_ITEMS] = Fluid_Buffer( "blood grid items", (uint64_t)room * 16, 16, true );
		vkfl.buffers[FU_SHIFTS] = Fluid_Buffer( "blood shifts", (uint64_t)room * 16, 16, true );
		vkfl.buffers[FU_BRICK_REFS] = Fluid_Buffer( "blood brick lists", (uint64_t)room * FLUID_REFS_PER_DROP * 4, 4, true );
		vkfl.buffers[FU_DROP_MESHES] = Fluid_Buffer( "blood balls", (uint64_t)room * 8, 8, true );
		Fluid_DropBindings();
	}
	if ( !vkfl.buffers[FU_SCRATCH_VERTS] || vkfl.buffers[FU_SCRATCH_VERTS]->getDesc().byteSize < (uint64_t)vkfl.maxVerts * 16 ) {
		vkfl.buffers[FU_SCRATCH_VERTS] = Fluid_Buffer( "blood mesh vertexes", (uint64_t)vkfl.maxVerts * 16, 16, true );
		vkfl.buffers[FU_SCRATCH_INDEXES] = Fluid_Buffer( "blood mesh indexes", (uint64_t)vkfl.maxVerts * 6 * 4, 4, true );
		Fluid_DropBindings();
	}
	for ( int i = 0; i < FU_NUM; i++ ) {
		if ( i != FU_OUT_VERTS && i != FU_OUT_INDEXES && !vkfl.buffers[i] ) {
			return false;
		}
	}
	return vkfl.params && vkfl.colliders && vkfl.newDrops;
}

// room for all triangles; what is in them has to be written again after they grew
static bool Fluid_EnsureMeshRoom( nvrhi::BufferHandle &buffer, size_t &room, size_t need, const char *name, uint32_t stride ) {
	need = Max( need, (size_t)1 );
	if ( buffer && need <= room ) {
		return true;
	}
	room = need + need / 4;
	buffer = Fluid_Buffer( name, (uint64_t)room * stride, stride, false );
	vkfl.uploadedMeshes = 0;
	Fluid_DropBindings();
	return buffer != nullptr;
}

static bool Fluid_EnsureMeshes( void ) {
	size_t tris = 0, cells = 0, refs = 0;
	if ( !vkfl.meshes.empty() ) {
		const fluid::GpuMesh &last = *vkfl.meshes.back();
		tris = last.firstTri + last.tris.size();
		cells = last.firstCell + last.cells.size() / 4;
		refs = last.firstRef + last.refs.size();
	}
	return Fluid_EnsureMeshRoom( vkfl.tris, vkfl.trisRoom, tris, "blood level triangles", sizeof( fluid::GpuTri ) )
		&& Fluid_EnsureMeshRoom( vkfl.cells, vkfl.cellsRoom, cells, "blood level cells", 16 )
		&& Fluid_EnsureMeshRoom( vkfl.refs, vkfl.refsRoom, refs, "blood level lists", 4 );
}

static bool Fluid_EnsureSet( fluidSet_t &set ) {
	if ( !set.verts || set.maxVerts != vkfl.maxVerts ) {
		set.maxVerts = vkfl.maxVerts;
		set.verts = Fluid_Buffer( "blood surface vertexes", (uint64_t)set.maxVerts * VK_SceneVertexBytes(), 4, true );
		set.indexes = Fluid_Buffer( "blood surface indexes", (uint64_t)set.maxVerts * 6 * 4, 4, true );
		set.bindings[0] = set.bindings[1] = nullptr;
		if ( !set.verts || !set.indexes ) {
			set.maxVerts = 0;
			return false;
		}
	}
	for ( int s = 0; s < 2; s++ ) {
		if ( set.bindings[s] ) {
			continue;
		}
		typedef nvrhi::BindingSetItem Item;
		nvrhi::BindingSetDesc d;
		d.addItem( Item::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( fluidPush_t ) ) );
		d.addItem( Item::ConstantBuffer( 0, vkfl.params ) );
		d.addItem( Item::StructuredBuffer_SRV( 0, vkfl.tris ) );
		d.addItem( Item::StructuredBuffer_SRV( 1, vkfl.cells ) );
		d.addItem( Item::StructuredBuffer_SRV( 2, vkfl.refs ) );
		d.addItem( Item::StructuredBuffer_SRV( 3, vkfl.colliders ) );
		d.addItem( Item::StructuredBuffer_SRV( 4, vkfl.newDrops ) );
		for ( int i = 0; i < FU_NUM; i++ ) {
			nvrhi::IBuffer *b = vkfl.buffers[i];
			if ( i == FU_OUT_VERTS ) {
				b = set.verts;
			} else if ( i == FU_OUT_INDEXES ) {
				b = set.indexes;
			} else if ( s == 1 && i == FU_DROPS ) {
				b = vkfl.buffers[FU_OTHER_DROPS];
			} else if ( s == 1 && i == FU_OTHER_DROPS ) {
				b = vkfl.buffers[FU_DROPS];
			}
			d.addItem( Item::StructuredBuffer_UAV( i, b ) );
		}
		set.bindings[s] = vkr.device->createBindingSet( d, vkfl.layout );
		if ( !set.bindings[s] ) {
			return false;
		}
	}
	return true;
}

// ---- results ----

static void Fluid_ReadResults( void ) {
	bool any = false;
	for ( ;; ) {
		fluidReadback_t *r = NULL;
		for ( int i = 0; i < FLUID_READBACKS; i++ ) {
			fluidReadback_t &c = vkfl.readbacks[i];
			if ( c.busy && c.frameSerial <= vkr.completedSerial && ( !r || c.number < r->number ) ) {
				r = &c;
			}
		}
		if ( !r ) {
			break;
		}
		r->busy = false;
		const byte *data = (const byte *)vkr.device->mapBuffer( r->buffer, nvrhi::CpuAccessMode::Read );
		if ( !data ) {
			continue;
		}
		const uint32_t *counters = (const uint32_t *)data;
		const fluid::GpuRegion *regions = (const fluid::GpuRegion *)( data + FLUID_COUNTERS * 4 );
		const fluid::GpuTouch *touches = (const fluid::GpuTouch *)( regions + fluid::GPU_MAX_REGIONS );
		std::unique_ptr<fluid::GpuResult> out( new fluid::GpuResult );
		out->epoch = r->epoch;
		out->number = r->number;
		out->set = 0;
		out->drops = (int)counters[FC_DROPS];
		out->awake = (int)counters[FC_AWAKE];
		out->recycled = (int)counters[FC_RECYCLED];
		out->regionsFull = 0;
		out->verts = out->indexes = 0;
		out->msec = VK_Graph_FluidMs();
		memcpy( out->histogram, counters + FC_HISTOGRAM, sizeof( out->histogram ) );
		out->touches.assign( touches, touches + Min( counters[FC_TOUCHES], (uint32_t)fluid::GPU_MAX_TOUCHES ) );
		if ( r->set >= 0 && vkfl.sets[r->set].serial == r->setSerial ) {
			fluidSet_t &set = vkfl.sets[r->set];
			const uint32_t needVerts = Max( counters[FC_VERTEXES], ( counters[FC_INDEXES] + 5 ) / 6 );
			uint32_t numVerts = 0, numIndexes = 0;
			for ( int i = 0; i < fluid::GPU_MAX_REGIONS; i++ ) {
				const fluid::GpuRegion &g = regions[i];
				if ( g.key == 0 || g.count[1] == 0 ) {
					continue;
				}
				set.regions[g.key] = g;
				out->regions.push_back( g );
				numVerts = Max( numVerts, g.first[0] + g.count[0] );
				numIndexes = Max( numIndexes, g.first[1] + g.count[1] );
			}
			set.numVerts = numVerts;
			set.numIndexes = numIndexes;
			out->verts = (int)numVerts;
			out->indexes = (int)numIndexes;
			out->regionsFull = (int)counters[FC_REGIONS_FULL];
			// Single drops are not in the counters of the bricks but in what the regions sum up to: leave them room.
			const uint32_t want = Max( needVerts, numVerts ) + 4096;
			if ( want > r->maxVerts && r->maxVerts < FLUID_MOST_VERTS ) {
				vkfl.maxVerts = Max( vkfl.maxVerts, Min( FLUID_MOST_VERTS, want + want / 2 ) );
			}
			// a surface with holes is not shown; larger buffers are already on their way
			if ( needVerts <= r->maxVerts || r->maxVerts >= FLUID_MOST_VERTS ) {
				out->set = r->setSerial;
			}
		}
		vkr.device->unmapBuffer( r->buffer );
		{
			std::lock_guard<std::mutex> l( vkFluidLock );
			vkFluidResults.push_back( std::move( out ) );
		}
		any = true;
	}
	if ( any ) {
		std::lock_guard<std::mutex> l( vkFluidListenerLock );
		if ( vkFluidListener ) {
			vkFluidListener();
		}
	}
}

// ---- the pass ----

#define FLUID_BIT( x ) ( 1u << ( x ) )

// written: what later dispatches read. NVRHI places barriers only when the bindings change, and they hardly do.
static void Fluid_Dispatch( nvrhi::ICommandList *cmd, int pass, const fluidPush_t &push, uint32_t groups, uint32_t written ) {
	nvrhi::ComputeState state;
	state.pipeline = vkfl.pipelines[pass];
	const fluidSet_t &set = vkfl.sets[vkfl.writeSet];
	state.bindings = { set.bindings[vkfl.current] };
	if ( groups == 0 ) {
		state.indirectParams = vkfl.buffers[FU_ARGS];
	}
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	if ( groups == 0 ) {
		cmd->dispatchIndirect( 0 );
	} else {
		cmd->dispatch( groups, 1, 1 );
	}
	for ( int i = 0; i < FU_NUM; i++ ) {
		if ( written & FLUID_BIT( i ) ) {
			int b = i;
			if ( vkfl.current && ( i == FU_DROPS || i == FU_OTHER_DROPS ) ) {
				b = FU_DROPS + FU_OTHER_DROPS - i;
			}
			nvrhi::utils::BufferUavBarrier( cmd, i == FU_OUT_VERTS ? set.verts : i == FU_OUT_INDEXES ? set.indexes : vkfl.buffers[b] );
		}
	}
	cmd->commitBarriers();
}

static void Fluid_Write( nvrhi::ICommandList *cmd, nvrhi::IBuffer *buffer, const void *data, size_t bytes, uint64_t offset, nvrhi::ResourceStates after ) {
	if ( bytes == 0 ) {
		return;
	}
	cmd->writeBuffer( buffer, data, bytes, offset );
	cmd->setBufferState( buffer, after );	// not done by the next dispatch when it has the same bindings as the last
}

static void Fluid_WriteParams( nvrhi::ICommandList *cmd, const fluid::GpuPacket &p, const fluidSet_t &set ) {
	fluidParams_t c;
	memset( &c, 0, sizeof( c ) );
	for ( int i = 0; i < 3; i++ ) {
		c.gravity[i] = p.gravity[i];
		c.view[i] = p.view[i];
	}
	c.gravity[3] = p.dt;
	c.view[3] = p.viewDistance;
	c.time[0] = 1.0f / p.dt;
	c.time[1] = Square( p.dt * 120.0f );
	c.time[2] = p.seconds;
	c.time[3] = p.drySeconds;
	c.surface[0] = p.cellSize;
	c.surface[1] = 1.0f / p.cellSize;
	c.surface[2] = p.scale;
	c.counts[0] = (uint32_t)p.drops.size();
	c.counts[1] = Min( (uint32_t)p.maxDrops, vkfl.maxDrops );
	c.counts[2] = (uint32_t)p.numColliders;
	c.counts[3] = p.dryTick ? 1 : 0;
	c.world[0] = p.worldCell;
	c.world[1] = p.worldMask;
	c.limits[0] = set.maxVerts;
	c.limits[1] = set.maxVerts * 6;
	c.limits[2] = vkfl.maxDrops * FLUID_REFS_PER_DROP;
	c.limits[3] = fluid::GPU_MAX_TOUCHES;
	c.recycle[0] = p.recycleBucket;
	c.recycle[1] = p.recycleShare;
	Fluid_Write( cmd, vkfl.params, &c, sizeof( c ), 0, nvrhi::ResourceStates::ConstantBuffer );
}

static void Fluid_Pass( nvrhi::ICommandList *cmd, void * ) {
	const fluidSet_t &set = vkfl.sets[vkfl.writeSet];
	const uint32_t D = FLUID_BIT( FU_DROPS ), G = FLUID_BIT( FU_GRID ), C = FLUID_BIT( FU_COUNTERS ), S = FLUID_BIT( FU_GRID_SUMS );
	const bool surface = vkfl.readbacks[vkfl.readback].set >= 0;

	if ( vkfl.oldDrops ) {
		cmd->copyBuffer( vkfl.buffers[FU_DROPS], 0, vkfl.oldDrops, 0, vkfl.oldDropsSize );
		cmd->setBufferState( vkfl.buffers[FU_DROPS], nvrhi::ResourceStates::UnorderedAccess );
		vkfl.oldDrops = nullptr;
	}
	for ( ; vkfl.uploadedMeshes < vkfl.meshes.size(); vkfl.uploadedMeshes++ ) {
		const fluid::GpuMesh &m = *vkfl.meshes[vkfl.uploadedMeshes];
		const nvrhi::ResourceStates srv = nvrhi::ResourceStates::ShaderResource;
		Fluid_Write( cmd, vkfl.tris, m.tris.data(), m.tris.size() * sizeof( fluid::GpuTri ), (uint64_t)m.firstTri * sizeof( fluid::GpuTri ), srv );
		Fluid_Write( cmd, vkfl.cells, m.cells.data(), m.cells.size() * 4, (uint64_t)m.firstCell * 16, srv );
		Fluid_Write( cmd, vkfl.refs, m.refs.data(), m.refs.size() * 4, (uint64_t)m.firstRef * 4, srv );
	}
	fluidPush_t push = {};
	Fluid_WriteParams( cmd, *vkfl.packets[0], set );
	if ( vkfl.clear ) {
		vkfl.clear = false;
		push.op = 0;
		Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );
		push.op = 1;
		Fluid_Dispatch( cmd, FP_CLEAR, push, FLUID_GRID / 256, G );
	}
	push.op = 1;
	Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );

	uint32_t groups = 1;		// 64 drops each
	for ( size_t n = 0; n < vkfl.packets.size(); n++ ) {
		const fluid::GpuPacket &p = *vkfl.packets[n];
		if ( n > 0 ) {
			Fluid_WriteParams( cmd, p, set );
		}
		push.numDrops = Min( (uint32_t)Max( p.bound, 1 ), vkfl.maxDrops );
		groups = ( push.numDrops + 63 ) / 64;
		Fluid_Write( cmd, vkfl.colliders, p.colliders.data(), p.colliders.size() * sizeof( fluid::GpuCollider ), 0, nvrhi::ResourceStates::ShaderResource );
		if ( !p.drops.empty() ) {
			Fluid_Write( cmd, vkfl.newDrops, p.drops.data(), Min( p.drops.size(), (size_t)vkfl.maxDrops ) * sizeof( fluid::GpuDrop ), 0, nvrhi::ResourceStates::ShaderResource );
			Fluid_Dispatch( cmd, FP_SPAWN, push, (uint32_t)( Min( p.drops.size(), (size_t)vkfl.maxDrops ) + 63 ) / 64, D );
			push.op = 2;
			Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );
		}

		// neighbours in the room become neighbours in memory, and the dead go
		push.op = 0;
		Fluid_Dispatch( cmd, FP_CLEAR, push, FLUID_GRID / 256, G );
		Fluid_Dispatch( cmd, FP_PREDICT, push, groups, G );
		Fluid_Dispatch( cmd, FP_SCAN, push, FLUID_GRID / 256, G | S );
		push.op = 1;
		Fluid_Dispatch( cmd, FP_SCAN, push, 1, S | C );
		push.op = 0;
		Fluid_Dispatch( cmd, FP_SORT, push, groups, G | FLUID_BIT( FU_OTHER_DROPS ) );
		vkfl.current ^= 1;
		push.op = 3;
		Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );

		for ( int s = 0; s < p.steps; s++ ) {
			// what dried up in the last packet wakes its neighbours in the first sub step
			push.op = s == 0 ? 0 : 1;
			Fluid_Dispatch( cmd, FP_CLEAR, push, FLUID_GRID / 256, G );
			push.op = 1;
			Fluid_Dispatch( cmd, FP_PREDICT, push, groups, D | G );
			push.op = 0;
			Fluid_Dispatch( cmd, FP_SCAN, push, FLUID_GRID / 256, G | S );
			push.op = 1;
			Fluid_Dispatch( cmd, FP_SCAN, push, 1, S | C );
			Fluid_Dispatch( cmd, FP_SORT, push, groups, G | FLUID_BIT( FU_GRID_ITEMS ) );
			Fluid_Dispatch( cmd, FP_DENSITY, push, groups, D );
			Fluid_Dispatch( cmd, FP_PRESSURE, push, groups, FLUID_BIT( FU_SHIFTS ) );
			push.firstCollider = (uint32_t)( s * p.numColliders );
			Fluid_Dispatch( cmd, FP_COLLIDE, push, groups, D | C | FLUID_BIT( FU_TOUCHES ) );
		}
		push.op = 1;
		Fluid_Dispatch( cmd, FP_CLEAR, push, FLUID_GRID / 256, G );
		push.op = 4;
		Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );
		Fluid_Dispatch( cmd, FP_REST, push, groups, D | G | C );
	}

	const uint32_t R = FLUID_BIT( FU_REGIONS ), M = FLUID_BIT( FU_MESH_COUNTS ), MS = FLUID_BIT( FU_MESH_SUMS );
	if ( surface ) {
		push.op = 5;
		Fluid_Dispatch( cmd, FP_COUNT, push, 1, C );
		push.op = 2;
		Fluid_Dispatch( cmd, FP_CLEAR, push, FLUID_MESH_PLACES / 256, G | R | M | FLUID_BIT( FU_BRICK_KEYS ) );
		push.op = 0;
		Fluid_Dispatch( cmd, FP_SHOWN, push, groups, D | G | C | R | M | FLUID_BIT( FU_BRICK_KEYS ) | FLUID_BIT( FU_BRICKS ) | FLUID_BIT( FU_BRICK_LIST ) | FLUID_BIT( FU_DROP_MESHES ) );
		Fluid_Dispatch( cmd, FP_SCAN, push, FLUID_GRID / 256, G | S );
		push.op = 1;
		Fluid_Dispatch( cmd, FP_SCAN, push, 1, S | C );
		Fluid_Dispatch( cmd, FP_SHOWN, push, groups, G | FLUID_BIT( FU_BRICK_REFS ) );
		push.op = 6;
		Fluid_Dispatch( cmd, FP_COUNT, push, 1, C | FLUID_BIT( FU_ARGS ) );
		push.op = 0;
		Fluid_Dispatch( cmd, FP_MESH, push, 0, C | R | M | FLUID_BIT( FU_BRICKS ) | FLUID_BIT( FU_SCRATCH_VERTS ) | FLUID_BIT( FU_SCRATCH_INDEXES ) );
		push.op = 2;
		Fluid_Dispatch( cmd, FP_SCAN, push, FLUID_MESH_PLACES / 256, M | MS );
		push.op = 3;
		Fluid_Dispatch( cmd, FP_SCAN, push, 1, MS | C );
		push.op = 0;
		Fluid_Dispatch( cmd, FP_EMIT, push, 0, 0 );
		push.op = 1;
		Fluid_Dispatch( cmd, FP_EMIT, push, groups, R );
		push.op = 2;
		Fluid_Dispatch( cmd, FP_EMIT, push, fluid::GPU_MAX_REGIONS / 64, R );
	}

	nvrhi::IBuffer *to = vkfl.readbacks[vkfl.readback].buffer;
	const uint64_t regionBytes = fluid::GPU_MAX_REGIONS * sizeof( fluid::GpuRegion );
	cmd->copyBuffer( to, 0, vkfl.buffers[FU_COUNTERS], 0, FLUID_COUNTERS * 4 );
	cmd->copyBuffer( to, FLUID_COUNTERS * 4, vkfl.buffers[FU_REGIONS], 0, regionBytes );
	cmd->copyBuffer( to, FLUID_COUNTERS * 4 + regionBytes, vkfl.buffers[FU_TOUCHES], 0, fluid::GPU_MAX_TOUCHES * sizeof( fluid::GpuTouch ) );
}

// once per frame, in the main view
void VK_Fluid_AddPasses( void ) {
	if ( !vkfl.initialized ) {
		return;
	}
	Fluid_ReadResults();
	vkfl.packets.clear();
	int readback = -1;
	for ( int i = 0; i < FLUID_READBACKS && readback < 0; i++ ) {
		readback = vkfl.readbacks[i].busy ? -1 : i;
	}
	if ( readback < 0 ) {
		return;
	}
	{
		std::lock_guard<std::mutex> l( vkFluidLock );
		while ( !vkFluidPackets.empty() && (int)vkfl.packets.size() < FLUID_FRAME_PACKETS ) {
			if ( !vkfl.packets.empty() && vkfl.packets[0]->epoch != vkFluidPackets.front()->epoch ) {
				break;
			}
			vkfl.packets.push_back( std::move( vkFluidPackets.front() ) );
			vkFluidPackets.pop_front();
		}
	}
	if ( vkfl.packets.empty() ) {
		return;
	}
	const fluid::GpuPacket &last = *vkfl.packets.back();
	if ( last.epoch != vkfl.epoch ) {
		vkfl.epoch = last.epoch;
		vkfl.meshes.clear();
		vkfl.uploadedMeshes = 0;
		vkfl.clear = true;
	}
	uint32_t maxDrops = 0;
	for ( size_t i = 0; i < vkfl.packets.size(); i++ ) {
		maxDrops = Max( maxDrops, (uint32_t)vkfl.packets[i]->maxDrops );
		vkfl.meshes.insert( vkfl.meshes.end(), vkfl.packets[i]->meshes.begin(), vkfl.packets[i]->meshes.end() );
	}

	// A set is free when the game has moved on to a newer one: all copies out of it were recorded before this pass. When
	// What was made before a level change will never be shown. When
	// there is none, the blood still moves but this frame makes no new surface; the pass then only borrows the bindings.
	const uint64_t shown = Fluid_FrameSet();
	int free = -1, any = 0;
	for ( int i = 0; i < FLUID_SETS; i++ ) {
		const fluidSet_t &s = vkfl.sets[i];
		if ( s.serial < shown || s.serial == 0 || ( s.epoch != vkfl.epoch && s.serial != shown ) ) {
			if ( free < 0 || vkfl.sets[i].serial < vkfl.sets[free].serial ) {
				free = i;
			}
		} else if ( vkfl.sets[i].serial == shown ) {
			any = i;
		}
	}
	vkfl.writeSet = free >= 0 ? free : any;
	fluidSet_t &set = vkfl.sets[vkfl.writeSet];
	if ( !Fluid_EnsureBuffers( maxDrops ) || !Fluid_EnsureMeshes() || ( free < 0 && vkfl.maxVerts != set.maxVerts )
			|| !Fluid_EnsureSet( set ) ) {
		if ( free >= 0 ) {
			common->Warning( "Vulkan: no memory for 3D blood on the graphics card, the processor takes over" );
			vkFluidReady.store( false );
			vkfl.initialized = false;
		}
		vkfl.packets.clear();
		return;
	}
	fluidReadback_t &r = vkfl.readbacks[readback];
	r.busy = true;
	r.frameSerial = vkr.frameSerial;
	r.epoch = last.epoch;
	r.number = last.number;
	r.set = free;
	r.setSerial = 0;
	r.maxVerts = set.maxVerts;
	if ( free >= 0 ) {
		r.setSerial = set.serial = ++vkfl.nextSet;
		set.epoch = vkfl.epoch;
		set.regions.clear();
		set.numVerts = set.numIndexes = 0;
	}
	vkfl.readback = readback;
	VK_Graph_AddPass( "blood on the graphics card", VKQ_GRAPHICS, Fluid_Pass, NULL );
}

// ---- for the scene (vk_scene.cpp) ----

// Which set this frame shows. False = none
bool VK_Fluid_BeginView( uint32_t *numVerts, uint32_t *numIndexes ) {
	vkfl.viewSet = -1;
	*numVerts = *numIndexes = 0;
	const uint64_t shown = vkfl.initialized ? Fluid_FrameSet() : 0;
	for ( int i = 0; i < FLUID_SETS && shown; i++ ) {
		if ( vkfl.sets[i].serial == shown && vkfl.sets[i].numIndexes > 0 ) {
			vkfl.viewSet = i;
			*numVerts = vkfl.sets[i].numVerts;
			*numIndexes = vkfl.sets[i].numIndexes;
			return true;
		}
	}
	return false;
}

const struct fluid::GpuRegion *VK_Fluid_FindRegion( uint32_t key ) {
	if ( vkfl.viewSet < 0 ) {
		return NULL;
	}
	const auto it = vkfl.sets[vkfl.viewSet].regions.find( key );
	return it == vkfl.sets[vkfl.viewSet].regions.end() ? NULL : &it->second;
}

void VK_Fluid_CopySet( nvrhi::ICommandList *cmd, nvrhi::IBuffer *verts, uint32_t firstVert, nvrhi::IBuffer *indexes, uint32_t firstIndex ) {
	if ( vkfl.viewSet < 0 ) {
		return;
	}
	const fluidSet_t &set = vkfl.sets[vkfl.viewSet];
	const uint64_t bytes = VK_SceneVertexBytes();
	cmd->copyBuffer( verts, firstVert * bytes, set.verts, 0, set.numVerts * bytes );
	cmd->copyBuffer( indexes, (uint64_t)firstIndex * 4, set.indexes, 0, (uint64_t)set.numIndexes * 4 );
}
// End of Code Modification - GPU Blood Fluid /////////////////////////////////////////////////////////
