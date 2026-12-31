// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Strand hair, the back end's half: see renderer/StrandHair.h

	The strands of a head as they were combed are kept on the graphics card (the pool). In every view that shows the head
	shaders/strand_ribbons.comp makes its ribbons from them and from the guides the processor moved, into the same
	vertex pool that the animated models are posed in. From there on a head of hair is a surface like any other: it is in
	the visibility buffer and in the ray tracing world, and its triangles are the same from frame to frame, so its
	acceleration structure is refitted and never built anew.

	What the fields of a strand surface's record hold instead of textures and colors (VK_Strands_Surface), read by
	shaders/material_eval.glsl, EvaluateStrand():
		diffuseColor		the colour of the hair as a whole: what rays that hit it take it for
		diffuseTexture		the dye painted on the scalp, white without one
		specularColor		melanin, redness, how much strands differ, share of grey strands
		emissiveColor		melanin at the root, at the tip (shares of the middle's)
		layerScale			the tint
		roughness			along the strand
		metalness			around the strand

	Cost for a head of 20,000 strands of 8 points in view: 320,000 vertexes written by one compute dispatch (11 MB with
	packed vertexes, 19 MB without), 280,000 triangles to draw and to refit. 3 MB in the pool whether it is in view or not.
	Nothing is allocated before the first head with strands comes into view.

===============================================================================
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
#include "renderer/StrandHair.h"

#include "renderer/RenderStats.h"
#include "renderer/Vulkan/vk_local.h"

static idCVar r_strandHairPixels( "r_strandHairPixels", "1.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"a strand is drawn at least this many pixels wide and only as dense as the hair in it; thinner ones flicker", 0.25f, 8.0f );
static idCVar r_strandHairTwist( "r_strandHairTwist", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strands are turned about their axis by up to this angle (radians) and not all flat towards the viewer, so they shadow each way. 0 = all face the viewer", 0.0f, 1.2f );
static idCVar r_strandHairRays( "r_strandHairRays", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"strands are part of the ray tracing world: they cast shadows and show in reflections. 0 = drawn only, which saves refitting them in every frame" );
static idCVar r_strandHairPoolMB( "r_strandHairPoolMB", "256", CVAR_RENDERER | CVAR_INTEGER,
	"memory for combed strands on the graphics card may grow to this many MB, then the heads unseen for longest leave", 16, 2048 );

// mirrored in strand_ribbons.comp
struct vkStrandJob_t {
	uint32_t	range[4];
	uint32_t	offsets[4];
	float		widths[4];
	float		eye[4];
	float		center[4];
};
struct vkStrandChunk_t {
	uint32_t	job, firstStrand;
};
struct vkStrandPush_t {
	uint32_t	numChunks, groupsPerRow, unused0, unused1;
};

const uint32_t VK_STRAND_POOL_WORDS = 1024 * 1024;		// to start with
const uint32_t VK_STRAND_MEGABYTE = 1024 * 1024 / sizeof( uint32_t );	// in words
const int VK_STRAND_UNSEEN_FRAMES = 60;
const uint32_t VK_STRAND_GROUPS_PER_ROW = 1024;
const uint32_t VK_STRAND_CHUNK = 64;					// strands, the local size of the shader

struct vkStrandFree_t {
	vkRange_t	range;
	uint32_t	generation;
	uint64_t	serial;
};

struct vkStrandResident_t {
	std::weak_ptr<strandGroup_t>	group;		// the front end may let go of it at any time
	uint64_t						usedSerial;
};

struct vkStrands_t {
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				pool, jobs, chunks, joints, guides;
	uint32_t						poolWords;
	idVkRangeAllocator				alloc;
	std::unordered_map<uint32_t, vkStrandResident_t>	residents;	// by group id: what is in the pool
	uint64_t						evictSerial;
	nvrhi::BindingSetHandle			set;
	nvrhi::BindingSetDesc			setDesc;	// what the set was made from

	std::vector<vkStrandJob_t>		viewJobs;
	std::vector<vkStrandChunk_t>	viewChunks;
	std::vector<float>				viewJoints;
	std::vector<float>				viewGuides;
	int								viewStrands;
	nvrhi::IBuffer *				viewVertices;
	bool							ready;
};
static vkStrands_t vkst;

// read by the front end, which decides whether a head gets strands at all
static std::atomic<uint32_t>		vkStrandGeneration( 0 );
static uint32_t						vkStrandLastGeneration = 0;
static std::mutex					vkStrandFreeLock;
static std::vector<vkStrandFree_t>	vkStrandFreed;

/*
====================
VK_Strands_Generation
====================
*/
uint32_t VK_Strands_Generation( void ) {
	return vkStrandGeneration;
}

/*
====================
VK_Strands_InRays
====================
*/
bool VK_Strands_InRays( void ) {
	return r_strandHairRays.GetBool();
}

/*
====================
VK_Strands_FreeGroup

	Any thread: the range is reused once no frame in flight can read it
====================
*/
void VK_Strands_FreeGroup( strandGroup_t *group ) {
	if ( group->generation == 0 || group->poolCount == 0 ) {
		return;
	}
	vkStrandFree_t f;
	f.range.first = group->poolFirst;
	f.range.count = group->poolCount;
	f.generation = group->generation;
	f.serial = 0;
	std::lock_guard<std::mutex> guard( vkStrandFreeLock );
	vkStrandFreed.push_back( f );
}

/*
====================
VK_Strands_Init
====================
*/
void VK_Strands_Init( void ) {
	vkst.initialized = false;
	vkst.ready = false;
	vkst.shader = VK_LoadShader( "strand_ribbons.comp" );
	if ( !vkst.shader ) {
		return;
	}
	nvrhi::BindingLayoutDesc layout = VK_LayoutDesc();
	for ( int i = 0; i < 5; i++ ) {
		layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkStrandPush_t ) ) );
	vkst.layout = vkr.device->createBindingLayout( layout );
	vkst.pipeline = VK_CreateComputePipeline( vkst.shader, vkst.layout );
	if ( !vkst.pipeline ) {
		common->Warning( "Vulkan: the strand hair pipeline failed, heads keep their layered strips" );
		return;
	}
	vkst.initialized = true;
	if ( ++vkStrandLastGeneration == 0 ) {
		vkStrandLastGeneration = 1;
	}
	vkStrandGeneration = vkStrandLastGeneration;
}

/*
====================
VK_Strands_Shutdown
====================
*/
void VK_Strands_Shutdown( void ) {
	vkStrandGeneration = 0;
	vkst.initialized = false;
	vkst.ready = false;
	vkst.set = nullptr;
	vkst.pool = nullptr;
	vkst.jobs = nullptr;
	vkst.chunks = nullptr;
	vkst.joints = nullptr;
	vkst.guides = nullptr;
	vkst.poolWords = 0;
	vkst.residents.clear();
	vkst.evictSerial = 0;
	vkst.pipeline = nullptr;
	vkst.layout = nullptr;
	vkst.shader = nullptr;
	vkst.viewJobs.clear();
	vkst.viewChunks.clear();
	vkst.viewJoints.clear();
	vkst.viewGuides.clear();
	std::lock_guard<std::mutex> guard( vkStrandFreeLock );
	vkStrandFreed.clear();
}

/*
====================
VK_Strands_EnsureBuffer
====================
*/
static void VK_Strands_EnsureBuffer( nvrhi::BufferHandle &buffer, const char *name, uint64_t bytes, uint32_t stride ) {
	if ( !buffer || buffer->getDesc().byteSize < bytes ) {
		buffer = VK_CreateBuffer( name, Max( bytes + bytes / 2, (uint64_t)65536 ) / stride * stride, stride, false );
	}
}

/*
====================
VK_Strands_Reclaim
====================
*/
static void VK_Strands_Reclaim( void ) {
	std::lock_guard<std::mutex> guard( vkStrandFreeLock );
	size_t kept = 0;
	for ( size_t i = 0; i < vkStrandFreed.size(); i++ ) {
		vkStrandFree_t f = vkStrandFreed[i];
		if ( f.generation != vkStrandGeneration ) {
			continue;		// that pool is gone
		}
		if ( f.serial == 0 ) {
			f.serial = vkr.frameSerial;
		}
		if ( f.serial + 4 < vkr.frameSerial ) {
			vkst.alloc.Free( f.range );
			continue;
		}
		vkStrandFreed[kept++] = f;
	}
	vkStrandFreed.resize( kept );
}

/*
====================
VK_Strands_GrowPool

	More room: a larger pool with the old contents at the same places
====================
*/
static bool VK_Strands_GrowPool( uint32_t count ) {
	const uint32_t limit = (uint32_t)r_strandHairPoolMB.GetInteger() * VK_STRAND_MEGABYTE;
	uint32_t words = vkst.poolWords ? vkst.poolWords * 2 : VK_STRAND_POOL_WORDS;
	while ( words < limit && words - vkst.poolWords < count ) {
		words *= 2;
	}
	words = Min( words, limit );
	if ( words <= vkst.poolWords || words - vkst.poolWords < count ) {
		return false;
	}
	nvrhi::BufferHandle pool = VK_CreateBuffer( "combed strands", (uint64_t)words * sizeof( uint32_t ), sizeof( uint32_t ), false );
	if ( !pool ) {
		return false;
	}
	if ( vkst.pool ) {
		VK_FrameList()->copyBuffer( pool, 0, vkst.pool, 0, (uint64_t)vkst.poolWords * sizeof( uint32_t ) );
		const vkRange_t added = { vkst.poolWords, words - vkst.poolWords };
		vkst.alloc.Grow( added );
	} else {
		vkst.alloc.Init( words );
	}
	vkst.pool = pool;
	vkst.poolWords = words;
	return true;
}

/*
====================
VK_Strands_EvictUnseen

	The pool may not grow any more: the heads that no view has had for longest leave. Their words are still in memory, so
	one that comes back into view is only sent again. The room returns when the frames in flight are done.
====================
*/
static void VK_Strands_EvictUnseen( uint32_t count ) {
	if ( vkst.evictSerial + 4 >= vkr.frameSerial && vkst.evictSerial != 0 ) {
		return;		// what left last isn't free yet
	}
	vkst.evictSerial = vkr.frameSerial;
	std::vector<std::pair<uint64_t, uint32_t> > unseen;
	for ( std::unordered_map<uint32_t, vkStrandResident_t>::iterator it = vkst.residents.begin(); it != vkst.residents.end(); ) {
		if ( it->second.group.expired() ) {
			it = vkst.residents.erase( it );
			continue;
		}
		if ( it->second.usedSerial + VK_STRAND_UNSEEN_FRAMES < vkr.frameSerial ) {
			unseen.push_back( std::make_pair( it->second.usedSerial, it->first ) );
		}
		++it;
	}
	std::sort( unseen.begin(), unseen.end() );
	uint64_t freed = 0;
	for ( size_t i = 0; i < unseen.size() && freed < (uint64_t)count * 2; i++ ) {
		// holding it keeps the destructor from giving the range back a second time
		const std::shared_ptr<strandGroup_t> group = vkst.residents[unseen[i].second].group.lock();
		vkst.residents.erase( unseen[i].second );
		if ( !group || group->generation != vkStrandGeneration ) {
			continue;
		}
		freed += group->poolCount;
		VK_Strands_FreeGroup( group.get() );
		group->poolCount = 0;
		group->generation = 0;
	}
}

/*
====================
VK_Strands_Upload
====================
*/
static bool VK_Strands_Upload( const std::shared_ptr<strandGroup_t> &shared ) {
	strandGroup_t &group = *shared;
	if ( group.generation == vkStrandGeneration ) {
		vkst.residents[group.id].usedSerial = vkr.frameSerial;
		return true;
	}
	if ( group.words.empty() ) {
		return false;
	}
	// from before a restart of the renderer: that pool is gone, and so is the claim on it
	group.generation = 0;
	group.poolCount = 0;
	vkRange_t range;
	const uint32_t count = (uint32_t)group.words.size();
	if ( !vkst.pool || !vkst.alloc.Alloc( count, range ) ) {
		if ( !VK_Strands_GrowPool( count ) || !vkst.alloc.Alloc( count, range ) ) {
			VK_Strands_EvictUnseen( count );
			return false;
		}
	}
	VK_FrameList()->writeBuffer( vkst.pool, group.words.data(), (size_t)count * sizeof( uint32_t ), (uint64_t)range.first * sizeof( uint32_t ) );
	group.poolFirst = range.first;
	group.poolCount = range.count;
	group.generation = vkStrandGeneration.load();
	vkStrandResident_t &resident = vkst.residents[group.id];
	resident.group = shared;
	resident.usedSerial = vkr.frameSerial;
	return true;
}

/*
====================
VK_Strands_BeginView
====================
*/
void VK_Strands_BeginView( void ) {
	vkst.viewJobs.clear();
	vkst.viewChunks.clear();
	vkst.viewJoints.clear();
	vkst.viewGuides.clear();
	vkst.viewStrands = 0;
	vkst.ready = false;
	if ( vkst.initialized && vkst.poolWords > 0 ) {
		VK_Strands_Reclaim();
	}
}

/*
====================
VK_Strands_Accept

	false = no ribbons for this surface: the renderer was restarted since its snapshot was made, or the pool is full
====================
*/
bool VK_Strands_Accept( const srfTriangles_t *tri ) {
	if ( !tri->strands || !vkst.initialized || !tri->strands->group ) {
		return false;
	}
	const strandPose_t &pose = *tri->strands;
	const strandGroup_t &group = *pose.group;
	// a snapshot that doesn't fit its group would read past the buffers
	if ( pose.numStrands < 1 || pose.numStrands > group.numStrands || pose.guides.size() != group.guidePoints.size() * 4
			|| pose.joints.size() != group.joints.size() * 12 ) {
		return false;
	}
	return VK_Strands_Upload( pose.group );
}

/*
====================
VK_Strands_AddJob

	eye: the viewer in the space of the entity. pixel: how wide a pixel is at a distance of one unit, in units there.
====================
*/
void VK_Strands_AddJob( const srfTriangles_t *tri, uint32_t dynamicFirst, const idVec3 &eye, float pixel ) {
	const strandPose_t &pose = *tri->strands;
	const strandGroup_t &group = *pose.group;
	vkStrandJob_t job;
	memset( &job, 0, sizeof( job ) );
	job.range[0] = dynamicFirst;
	job.range[1] = (uint32_t)pose.numStrands;
	job.range[2] = (uint32_t)group.pointsPerStrand;
	job.range[3] = (uint32_t)( vkst.viewJoints.size() / 12 );
	job.offsets[0] = group.poolFirst + group.guideOffset;
	job.offsets[1] = group.poolFirst + group.strandOffset;
	job.offsets[2] = group.poolFirst + group.pointOffset;
	job.offsets[3] = (uint32_t)( vkst.viewGuides.size() / 4 );
	job.widths[0] = group.width * pose.widthScale;
	job.widths[1] = group.tipWidth;
	job.widths[2] = pixel * r_strandHairPixels.GetFloat();
	job.widths[3] = r_strandHairTwist.GetFloat();
	job.eye[0] = eye.x;
	job.eye[1] = eye.y;
	job.eye[2] = eye.z;
	// the middle of the head where its joint is now
	const float *rows = &pose.joints[(size_t)group.centerJoint * 12];
	for ( int i = 0; i < 3; i++ ) {
		job.center[i] = rows[i * 4 + 0] * group.center.x + rows[i * 4 + 1] * group.center.y + rows[i * 4 + 2] * group.center.z + rows[i * 4 + 3];
	}
	vkst.viewJoints.insert( vkst.viewJoints.end(), pose.joints.begin(), pose.joints.end() );
	vkst.viewGuides.insert( vkst.viewGuides.end(), pose.guides.begin(), pose.guides.end() );
	vkStrandChunk_t chunk;
	chunk.job = (uint32_t)vkst.viewJobs.size();
	for ( chunk.firstStrand = 0; chunk.firstStrand < job.range[1]; chunk.firstStrand += VK_STRAND_CHUNK ) {
		vkst.viewChunks.push_back( chunk );
	}
	vkst.viewJobs.push_back( job );
	vkst.viewStrands += pose.numStrands;
}

/*
====================
VK_Strands_PrepareView

	Main thread or render thread, after the view's scene is built
====================
*/
void VK_Strands_PrepareView( nvrhi::IBuffer *dynamicVertices ) {
	if ( vkst.viewJobs.empty() ) {
		return;
	}
	VK_Strands_EnsureBuffer( vkst.jobs, "strand jobs", vkst.viewJobs.size() * sizeof( vkStrandJob_t ), sizeof( vkStrandJob_t ) );
	VK_Strands_EnsureBuffer( vkst.chunks, "strand chunks", vkst.viewChunks.size() * sizeof( vkStrandChunk_t ), sizeof( vkStrandChunk_t ) );
	VK_Strands_EnsureBuffer( vkst.joints, "strand joints", vkst.viewJoints.size() * sizeof( float ), sizeof( float ) * 4 );
	VK_Strands_EnsureBuffer( vkst.guides, "strand guides", vkst.viewGuides.size() * sizeof( float ), sizeof( float ) * 4 );
	if ( !vkst.jobs || !vkst.chunks || !vkst.joints || !vkst.guides || !vkst.pool ) {
		return;
	}
	nvrhi::BindingSetDesc desc;
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkst.jobs ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkst.chunks ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vkst.joints ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, vkst.guides ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 4, vkst.pool ) );
	desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, dynamicVertices ) );
	desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkStrandPush_t ) ) );
	vkst.viewVertices = dynamicVertices;
	vkst.ready = VK_KeepSet( vkst.set, vkst.setDesc, desc, vkst.layout ) != NULL;
}

/*
====================
VK_Strands_Record

	In the scene upload pass, after the dynamic pool's upload
====================
*/
void VK_Strands_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkst.ready || vkst.viewJobs.empty() ) {
		return;
	}
	cmd->writeBuffer( vkst.jobs, vkst.viewJobs.data(), vkst.viewJobs.size() * sizeof( vkStrandJob_t ) );
	cmd->writeBuffer( vkst.chunks, vkst.viewChunks.data(), vkst.viewChunks.size() * sizeof( vkStrandChunk_t ) );
	cmd->writeBuffer( vkst.joints, vkst.viewJoints.data(), vkst.viewJoints.size() * sizeof( float ) );
	cmd->writeBuffer( vkst.guides, vkst.viewGuides.data(), vkst.viewGuides.size() * sizeof( float ) );
	vkStrandPush_t push;
	push.numChunks = (uint32_t)vkst.viewChunks.size();
	push.groupsPerRow = VK_STRAND_GROUPS_PER_ROW;
	push.unused0 = push.unused1 = 0;
	const uint32_t rows = ( push.numChunks + VK_STRAND_GROUPS_PER_ROW - 1 ) / VK_STRAND_GROUPS_PER_ROW;
	nvrhi::ComputeState state;
	state.pipeline = vkst.pipeline;
	state.bindings = { vkst.set };
	cmd->setComputeState( state );
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( rows > 1 ? VK_STRAND_GROUPS_PER_ROW : push.numChunks, rows, 1 );
	// the passes that follow read what this wrote
	nvrhi::utils::BufferUavBarrier( cmd, vkst.viewVertices );
	cmd->commitBarriers();
}

/*
====================
VK_Strands_ViewStrands
====================
*/
int VK_Strands_ViewStrands( void ) {
	return vkst.viewStrands;
}

/*
====================
VK_Strands_PoolBytes
====================
*/
uint64_t VK_Strands_PoolBytes( void ) {
	return (uint64_t)vkst.poolWords * sizeof( uint32_t );
}

/*
====================
VK_Strands_Look

	The colour that a head of this hair shows as a whole, in display values: hair_color.glsl without the differences
	between strands. For what has no pixel of the hair to read it from, like a ray of the bounce light.
====================
*/
idVec3 VK_Strands_Look( const idMaterial::strandLook_t &look ) {
	const float amount = -idMath::Log( Max( 1.0f - look.melanin, 1e-4f ) );
	const float around = idMath::ClampFloat( 0.05f, 1.0f, look.radialRoughness );
	const float a2 = around * around;
	const float spread = 5.969f - 0.215f * around + 2.532f * a2 - 10.73f * a2 * around + 5.574f * a2 * a2 + 0.245f * a2 * a2 * around;
	static const float brown[3] = { 0.506f, 0.841f, 1.653f }, red[3] = { 0.343f, 0.733f, 1.924f };
	idVec3 color;
	for ( int i = 0; i < 3; i++ ) {
		const float absorption = amount * ( ( 1.0f - look.redness ) * brown[i] + look.redness * red[i] );
		// the tint is a display value, the colour an amount of light: the root of their product is shown
		color[i] = idMath::Sqrt( idMath::ClampFloat( 0.0f, 1.0f, idMath::Exp( -idMath::Sqrt( absorption ) * spread ) ) ) * look.tint[i];
	}
	return color;
}
