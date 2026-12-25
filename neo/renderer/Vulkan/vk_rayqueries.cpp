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

// Code Modification - GPU Ray Queries /////////////////////////////////////////////////////////////////
//
// Rays against the GPU's ray tracing world for gameplay and engine code (r_vkRayQueries): impact
// materials (which sound or decal to spawn), line of sight, placement and tool picking. Callers queue a
// ray (VK_RayQuery_Submit, any thread, also the game DLL through idCommon::FT_GpuRayQuery) and get a
// ticket; once per frame the main view batches every queued ray into one dispatch (ray_query.comp) after
// its TLAS build, and copies the answers into a readback buffer. When the GPU has finished that frame (an
// event query, polled without waiting) the answers are moved into a table that VK_RayQuery_Result reads.
// An answer is usually ready one frame after the ray was queued, two when the GPU runs a frame behind;
// gameplay that can't wait keeps using the collision model (idClip), which stays authoritative.
//
// What the rays see: the ray tracing world of the main view, the surfaces in view plus the shadow casters
// of the lights in view (vk_raytrace.cpp). Geometry far out of sight isn't in it, so a miss means "nothing
// in the rendered world", not "nothing in the map". The first person weapon and its hands are left out.
//
// Cost: one thread per ray (a ray query with alpha tests) and 48 bytes read back per ray; nothing when no
// rays are queued. At most r_vkRayQueryMax rays per frame, the rest wait for the next frame.

#include <nvrhi/nvrhi.h>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_public.h"

idCVar r_vkRayQueries( "r_vkRayQueries", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"answer GPU ray queries of the game and engine (Vulkan, needs ray tracing)" );
idCVar r_vkRayQueryMax( "r_vkRayQueryMax", "8192", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most GPU ray queries per frame, the rest wait for the next frame", 64, 1048576 );

// GPU records, mirrored in ray_query.comp
typedef struct {
	float		start[4];
	float		dir[4];		// unit direction, length
	uint32_t	info[4];	// ray mask
} vkRayRequest_t;

typedef struct {
	float		point[4];	// position, distance (-1: no hit)
	float		normal[4];	// facing the ray, 1 = front
	uint32_t	ids[4];		// instance, material, entity + 1, triangle
} vkRayResult_t;

static const int VK_RAY_SLOTS = 4;				// batches in flight
static const int VK_RAY_KEEP_FRAMES = 60;		// answers and queued rays live this long
static const int VK_RAY_TICKET_MASK = 0x3fffffff;

typedef struct {
	int				ticket;
	vkRayRequest_t	request;
	float			length;		// start -> end, for the fraction
	uint64_t		serial;		// frame it was queued in
} vkQueuedRay_t;

typedef struct {
	gpuRayResult_t	result;
	uint64_t		serial;		// frame it was answered in
	// Code Modification - Render Thread: answers are collected by the back end, which may run on the render
	// thread while the game parses decls; the material is looked up by the caller of VK_RayQuery_Result()
	int				materialIndex;	// -1 none
	// End of Code Modification - Render Thread
} vkRayAnswer_t;

typedef struct {
	nvrhi::BufferHandle		requests;
	nvrhi::BufferHandle		results;
	nvrhi::BufferHandle		readback;
	uint32_t				capacity;
	nvrhi::EventQueryHandle	query;
	bool					busy;		// recorded, answers not read yet
	bool					submitted;	// the event query is set
	std::vector<vkQueuedRay_t>	rays;
	nvrhi::BindingSetHandle	set;
	const void *			setKey[8];
} vkRaySlot_t;

static struct vkRayQueryState_t {	// Code Modification - Static Struct Names: a named type (was anonymous): MSVC gave this and vk_relief.cpp's anonymous vkrq one shared constructor, which never built the answers map (crash in VK_RayQueries_Poll)
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				constants;

	std::mutex						lock;		// the queue, the answers and the ticket counter
	std::vector<vkQueuedRay_t>		queued;
	std::unordered_map<int, vkRayAnswer_t>	answers;
	std::unordered_map<int, uint64_t>		inFlight;	// tickets recorded into a batch
	int								nextTicket;
	uint64_t						serial;		// the back end's frame serial, for ageing

	vkRaySlot_t						slots[VK_RAY_SLOTS];
	int								recordSlot;	// the batch recorded this frame, -1 none
	uint64_t						passSerial;

	idList<int>						testTickets;	// testGpuRay
} vkrq;

static void VK_RayQueries_Test_f( const idCmdArgs &args );

void VK_RayQueries_Init( void ) {
	vkrq.initialized = false;
	vkrq.recordSlot = -1;
	vkrq.passSerial = 0;
	for ( int i = 0; i < VK_RAY_SLOTS; i++ ) {
		vkrq.slots[i].busy = vkrq.slots[i].submitted = false;
		vkrq.slots[i].capacity = 0;
	}
	if ( !vkr.rayQuery ) {
		return;
	}
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "ray_query.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader ray_query.comp is missing" );
		return;
	}
	vkrq.shader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );

	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( int i = 0; i < 6; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 11 + i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vkrq.layout = vkr.device->createBindingLayout( layout );

	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( vkrq.shader ).addBindingLayout( vkrq.layout ).addBindingLayout( VK_BindlessLayout() );
	vkrq.pipeline = vkrq.shader ? vkr.device->createComputePipeline( desc ) : nullptr;
	if ( !vkrq.pipeline ) {
		common->Warning( "Vulkan: the ray query pipeline failed" );
		return;
	}
	nvrhi::BufferDesc cb;
	cb.byteSize = 16;
	cb.isConstantBuffer = true;
	cb.debugName = "ray query constants";
	cb.initialState = nvrhi::ResourceStates::ConstantBuffer;
	cb.keepInitialState = true;
	vkrq.constants = vkr.device->createBuffer( cb );
	for ( int i = 0; i < VK_RAY_SLOTS; i++ ) {
		vkrq.slots[i].query = vkr.device->createEventQuery();
	}
	cmdSystem->AddCommand( "testGpuRay", VK_RayQueries_Test_f, CMD_FL_RENDERER, "queues a GPU ray query along the view and prints its answer" );
	vkrq.initialized = vkrq.constants != nullptr;
}

void VK_RayQueries_Shutdown( void ) {
	cmdSystem->RemoveCommand( "testGpuRay" );
	if ( vkr.device ) {
		vkr.device->waitForIdle();
	}
	vkrq.initialized = false;
	std::lock_guard<std::mutex> guard( vkrq.lock );
	for ( int i = 0; i < VK_RAY_SLOTS; i++ ) {
		vkRaySlot_t &s = vkrq.slots[i];
		s = vkRaySlot_t();
		s.busy = s.submitted = false;
		s.capacity = 0;
	}
	// rays waiting for a GPU that is going away won't be answered
	vkrq.queued.clear();
	vkrq.inFlight.clear();
	vkrq.answers.clear();
	vkrq.testTickets.Clear();
	vkrq.recordSlot = -1;
	vkrq.constants = nullptr;
	vkrq.pipeline = nullptr;
	vkrq.layout = nullptr;
	vkrq.shader = nullptr;
}

/*
================================================================================================

	Public

================================================================================================
*/

int VK_RayQuery_Submit( const float start[3], const float end[3], int flags ) {
	if ( !vkrq.initialized || !start || !end || !r_vkRayQueries.GetBool() ) {
		return -1;
	}
	idVec3 s( start[0], start[1], start[2] ), e( end[0], end[1], end[2] );
	idVec3 dir = e - s;
	float length = dir.Normalize();
	if ( !std::isfinite( length ) || !std::isfinite( s.x ) || !std::isfinite( s.y ) || !std::isfinite( s.z ) ) {
		return -1;
	}
	vkQueuedRay_t ray;
	memset( &ray, 0, sizeof( ray ) );
	for ( int i = 0; i < 3; i++ ) {
		ray.request.start[i] = s[i];
		ray.request.dir[i] = dir[i];
	}
	ray.request.dir[3] = length;
	// solid: what particles collide with (opaque, alpha tested); all: everything visible
	ray.request.info[0] = ( flags & GPURAY_ALL ) ? ( VK_RT_MASK_VISIBLE | VK_RT_MASK_SHADOW ) : VK_RT_MASK_SOLID;
	ray.length = length;
	std::lock_guard<std::mutex> guard( vkrq.lock );
	ray.ticket = vkrq.nextTicket;
	vkrq.nextTicket = ( vkrq.nextTicket + 1 ) & VK_RAY_TICKET_MASK;
	ray.serial = vkrq.serial;
	vkrq.queued.push_back( ray );
	return ray.ticket;
}

int VK_RayQuery_Result( int ticket, gpuRayResult_t *result ) {
	if ( ticket < 0 ) {
		return GPURAY_UNKNOWN;
	}
	std::lock_guard<std::mutex> guard( vkrq.lock );
	std::unordered_map<int, vkRayAnswer_t>::const_iterator it = vkrq.answers.find( ticket );
	if ( it != vkrq.answers.end() ) {
		if ( result ) {
			*result = it->second.result;
			// Code Modification - Render Thread: the material on the caller's (game) thread, see vkRayAnswer_t
			const int m = it->second.materialIndex;
			result->material = m >= 0 && m < declManager->GetNumDecls( DECL_MATERIAL ) ? declManager->MaterialByIndex( m, false ) : NULL;
			// End of Code Modification - Render Thread
		}
		return it->second.result.status;
	}
	if ( vkrq.inFlight.count( ticket ) ) {
		return GPURAY_PENDING;
	}
	for ( size_t i = 0; i < vkrq.queued.size(); i++ ) {
		if ( vkrq.queued[i].ticket == ticket ) {
			return GPURAY_PENDING;
		}
	}
	return GPURAY_UNKNOWN;
}

/*
================================================================================================

	Back end

================================================================================================
*/

// a finished batch's answers into the table (lock held)
static void VK_RayQueries_Collect( vkRaySlot_t &s ) {
	const vkRayResult_t *gpu = (const vkRayResult_t *)vkr.device->mapBuffer( s.readback, nvrhi::CpuAccessMode::Read );
	for ( size_t i = 0; i < s.rays.size(); i++ ) {
		const vkQueuedRay_t &ray = s.rays[i];
		vkrq.inFlight.erase( ray.ticket );
		vkRayAnswer_t answer;
		memset( &answer, 0, sizeof( answer ) );
		answer.materialIndex = -1;	// Code Modification - Render Thread
		gpuRayResult_t &r = answer.result;
		r.status = GPURAY_MISS;
		r.fraction = 1.0f;
		r.entity = -1;
		if ( gpu && gpu[i].point[3] >= 0.0f ) {
			const vkRayResult_t &g = gpu[i];
			r.status = GPURAY_HIT;
			r.fraction = ray.length > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, g.point[3] / ray.length ) : 0.0f;
			for ( int k = 0; k < 3; k++ ) {
				r.point[k] = g.point[k];
				r.normal[k] = g.normal[k];
			}
			r.frontFace = g.normal[3] > 0.5f;
			// Code Modification - Render Thread: resolved in VK_RayQuery_Result(), see vkRayAnswer_t
			r.material = NULL;
			answer.materialIndex = g.ids[1] < 0x7fffffffu ? (int)g.ids[1] : -1;
			// End of Code Modification - Render Thread
			r.entity = g.ids[2] > 0 ? (int)g.ids[2] - 1 : -1;
		} else {
			for ( int k = 0; k < 3; k++ ) {
				r.point[k] = ray.request.start[k] + ray.request.dir[k] * ray.length;
			}
		}
		answer.serial = vkrq.serial;
		vkrq.answers[ray.ticket] = answer;
		if ( vkrq.testTickets.Remove( ray.ticket ) ) {
			if ( r.status == GPURAY_HIT ) {
				// Code Modification - Render Thread: the material's decl index, its name would need the decl manager
				// on the render thread
				common->Printf( "testGpuRay %d: hit at ( %.1f %.1f %.1f ), fraction %.4f, normal ( %.2f %.2f %.2f )%s, material #%d, entity %d\n",
					ray.ticket, r.point[0], r.point[1], r.point[2], r.fraction, r.normal[0], r.normal[1], r.normal[2],
					r.frontFace ? "" : " (back face)", answer.materialIndex, r.entity );
				// End of Code Modification - Render Thread
			} else {
				common->Printf( "testGpuRay %d: no hit\n", ray.ticket );
			}
		}
	}
	if ( gpu ) {
		vkr.device->unmapBuffer( s.readback );
	}
	s.rays.clear();
	s.busy = s.submitted = false;
}

// collects every finished batch without waiting, and ages the answers and the queue (lock held)
static void VK_RayQueries_Poll( void ) {
	for ( int i = 0; i < VK_RAY_SLOTS; i++ ) {
		vkRaySlot_t &s = vkrq.slots[i];
		if ( s.busy && s.submitted && VK_PollEventQuery( s.query, NULL ) ) {	// Code Modification - Crash Reports: the wait for the frame reports a lost device
			VK_RayQueries_Collect( s );
		}
	}
	for ( std::unordered_map<int, vkRayAnswer_t>::iterator it = vkrq.answers.begin(); it != vkrq.answers.end(); ) {
		if ( it->second.serial + VK_RAY_KEEP_FRAMES < vkrq.serial ) {
			it = vkrq.answers.erase( it );
		} else {
			++it;
		}
	}
	// rays that found no frame to run in (no 3D view, no ray tracing) are dropped after a while
	size_t keep = 0;
	for ( size_t i = 0; i < vkrq.queued.size(); i++ ) {
		if ( vkrq.queued[i].serial + VK_RAY_KEEP_FRAMES >= vkrq.serial ) {
			vkrq.queued[keep++] = vkrq.queued[i];
		}
	}
	vkrq.queued.resize( keep );
}

static void VK_RayQueries_Pass( nvrhi::ICommandList *cmd, void *data ) {
	vkRaySlot_t &s = vkrq.slots[(intptr_t)data];
	std::vector<vkRayRequest_t> requests( s.rays.size() );
	for ( size_t i = 0; i < s.rays.size(); i++ ) {
		requests[i] = s.rays[i].request;
	}
	uint32_t counts[4] = { (uint32_t)s.rays.size(), 0, 0, 0 };
	cmd->writeBuffer( vkrq.constants, counts, sizeof( counts ) );
	cmd->writeBuffer( s.requests, requests.data(), requests.size() * sizeof( vkRayRequest_t ) );
	nvrhi::ComputeState state;
	state.pipeline = vkrq.pipeline;
	state.bindings = { s.set, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->dispatch( ( counts[0] + 63 ) / 64, 1, 1 );
	cmd->copyBuffer( s.readback, 0, s.results, 0, s.rays.size() * sizeof( vkRayResult_t ) );
}

static nvrhi::BufferHandle VK_RayQueries_Buffer( const char *name, uint64_t bytes, uint32_t stride, bool uav, bool readback ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = readback ? 0 : stride;
	desc.debugName = name;
	desc.canHaveUAVs = uav;
	if ( readback ) {
		desc.cpuAccess = nvrhi::CpuAccessMode::Read;
		desc.initialState = nvrhi::ResourceStates::CopyDest;
	} else {
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
	}
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

void VK_RayQueries_AddPasses( int tlasPass ) {
	if ( !vkrq.initialized || vkrq.passSerial == vkr.frameSerial ) {
		return;		// once per frame, in the first view with a TLAS
	}
	std::lock_guard<std::mutex> guard( vkrq.lock );
	vkrq.serial = vkr.frameSerial;
	vkrq.recordSlot = -1;
	VK_RayQueries_Poll();
	nvrhi::rt::IAccelStruct *tlas = tlasPass >= 0 ? VK_RT_TLAS() : NULL;
	if ( !tlas || vkrq.queued.empty() || !r_vkRayQueries.GetBool() ) {
		return;
	}
	vkrq.passSerial = vkr.frameSerial;
	int slot = -1;
	for ( int i = 0; i < VK_RAY_SLOTS; i++ ) {
		if ( !vkrq.slots[i].busy ) {
			slot = i;
			break;
		}
	}
	if ( slot < 0 ) {
		return;		// the GPU is behind: the rays wait
	}
	vkRaySlot_t &s = vkrq.slots[slot];
	size_t count = Min( vkrq.queued.size(), (size_t)r_vkRayQueryMax.GetInteger() );
	if ( !s.requests || s.capacity < count ) {
		uint32_t capacity = 256;
		while ( capacity < count ) {
			capacity *= 2;
		}
		s.requests = VK_RayQueries_Buffer( "ray query requests", (uint64_t)capacity * sizeof( vkRayRequest_t ), sizeof( vkRayRequest_t ), false, false );
		s.results = VK_RayQueries_Buffer( "ray query results", (uint64_t)capacity * sizeof( vkRayResult_t ), sizeof( vkRayResult_t ), true, false );
		s.readback = VK_RayQueries_Buffer( "ray query readback", (uint64_t)capacity * sizeof( vkRayResult_t ), 0, false, true );
		s.capacity = ( s.requests && s.results && s.readback ) ? capacity : 0;
		s.set = nullptr;
		if ( !s.capacity ) {
			return;
		}
	}
	const void *key[8] = { tlas, VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(),
		VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(), s.requests.Get() };
	if ( !s.set || memcmp( key, s.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc d;
		nvrhi::IBuffer *scene[6] = {
			VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
			VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
		for ( int i = 0; i < 6; i++ ) {
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, scene[i] ) );
		}
		d.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
		for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
			d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
		}
		d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkrq.constants ) );
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, s.requests ) );
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, s.results ) );
		s.set = vkr.device->createBindingSet( d, vkrq.layout );
		memcpy( s.setKey, key, sizeof( key ) );
	}
	if ( !s.set ) {
		return;
	}
	s.rays.assign( vkrq.queued.begin(), vkrq.queued.begin() + count );
	vkrq.queued.erase( vkrq.queued.begin(), vkrq.queued.begin() + count );
	for ( size_t i = 0; i < s.rays.size(); i++ ) {
		vkrq.inFlight[s.rays[i].ticket] = vkrq.serial;
	}
	s.busy = true;
	s.submitted = false;
	vkrq.recordSlot = slot;
	int pass = VK_Graph_AddPass( "ray queries", VKQ_GRAPHICS, VK_RayQueries_Pass, (void *)(intptr_t)slot );
	VK_Graph_DependsOn( pass, tlasPass );
}

// after the view's graph was submitted: the batch is finished when the graphics queue passes this point
void VK_RayQueries_AfterExecute( void ) {
	std::lock_guard<std::mutex> guard( vkrq.lock );
	if ( vkrq.recordSlot < 0 ) {
		return;
	}
	vkRaySlot_t &s = vkrq.slots[vkrq.recordSlot];
	vkr.device->resetEventQuery( s.query );
	vkr.device->setEventQuery( s.query, nvrhi::CommandQueue::Graphics );
	s.submitted = true;
	vkrq.recordSlot = -1;
}

// a ray along the view, its answer printed when it arrives
static void VK_RayQueries_Test_f( const idCmdArgs &args ) {
	if ( !vkrq.initialized ) {
		common->Printf( "GPU ray queries need the Vulkan renderer with ray tracing\n" );
		return;
	}
	const renderView_t &view = tr.primaryRenderView;
	float length = args.Argc() > 1 ? atof( args.Argv( 1 ) ) : 4096.0f;
	idVec3 end = view.vieworg + view.viewaxis[0] * length;
	int ticket = VK_RayQuery_Submit( view.vieworg.ToFloatPtr(), end.ToFloatPtr(), args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : GPURAY_SOLID );
	if ( ticket < 0 ) {
		common->Printf( "testGpuRay: not queued (r_vkRayQueries 0?)\n" );
		return;
	}
	std::lock_guard<std::mutex> guard( vkrq.lock );
	vkrq.testTickets.Append( ticket );
	common->Printf( "testGpuRay %d queued from ( %.1f %.1f %.1f )\n", ticket, view.vieworg.x, view.vieworg.y, view.vieworg.z );
}
// End of Code Modification - GPU Ray Queries //////////////////////////////////////////////////////////
