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

// Code Modification - Vulkan Renderer Stage 7b ///////////////////////////////////////////////////////
//
// Particle collisions with the ray tracing world (r_vkParticleCollisions).
//
// Doom 3 particles are analytic: idParticleStage::ParticleOrigin() gives a particle's position from its
// age, and the particle model (Model_prt.cpp) builds every visible quad on the CPU each frame. Gameplay
// never reads them, so collisions only have to look right. While the model builds a colliding stage's
// quads it registers the surface and, per particle, its path sampled at r_vkParticleSteps + 1 evenly
// spaced ages from 0 to the current age (model space; ParticleOrigin() with the particle's original
// random state, so the last sample is exactly the quad's center).
//
// The back end copies the registered surfaces' vertexes into one buffer and particle_collide.comp walks
// each path with ray queries against the solid scene (opaque and alpha tested surfaces in the TLAS, also
// off screen, without the view weapon). After the first hit the particle bounces and flies on under its
// stage's gravity until its age; its quad moves to that position. The forward passes draw these surfaces
// from that buffer (VK_GetGeometry). The result only depends on the particle's age, so there is no
// particle pool, no history and nothing to reset: every view of every frame agrees.
//
// Colliding stages: translucent materials (opaque particles go through the visibility buffer), no speed
// table (ParticleOrigin can't integrate it) and some motion (speed, gravity or a custom path).
// Code Modification - Vulkan Renderer Particles: aimed stages (sparks, tracer streaks) collide too. Their
// quads are a trail of points at earlier ages (ParticleVerts: point j at age - j * trailTime / (trails + 1)),
// so the CPU also samples those points and the GPU moves each pair of trail vertexes by the difference
// between its point on the bounced path and on the original one. Strip animated aimed stages (two cross
// faded copies of the trail) are left out.
// End of Code Modification - Vulkan Renderer Particles Up to r_vkParticleMax particles per frame collide, the
// surfaces after that draw their CPU quads unchanged.
//
// Cost: CPU r_vkParticleSteps + 1 extra ParticleOrigin() calls per colliding particle; GPU one thread per
// particle with up to r_vkParticleSteps rays along the path and r_vkParticleSteps * 2 after a hit, and an
// upload of the surfaces' vertexes (the same bytes the forward pass would upload otherwise).

#include <nvrhi/nvrhi.h>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_particles.h"

idCVar r_vkParticleCollisions( "r_vkParticleCollisions", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"particles bounce off the ray tracing world (Vulkan, needs r_vkRayTracing)" );
// Code Modification - Particle Stop At Hit: blood drops bounced back up off the floor and flew on head first
// (upside down) for the rest of their life, and the game already puts a splat where they land (2026-12-23).
// A stage whose material has the particleStopAtHit keyword now vanishes at its first hit instead of bouncing
// (not noImpact: 193 falling stock stages use noImpact materials, sparks and blood sprays among them).
idCVar r_vkParticleStopAtHit( "r_vkParticleStopAtHit", "1", CVAR_RENDERER | CVAR_BOOL,
	"particles of a stage whose material has the particleStopAtHit keyword vanish at their first hit instead of bouncing" );
// End of Code Modification - Particle Stop At Hit
idCVar r_vkParticleBounce( "r_vkParticleBounce", "0.35", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of a colliding particle's speed into the surface that it keeps, reversed" );
idCVar r_vkParticleFriction( "r_vkParticleFriction", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of a colliding particle's speed along the surface that it loses per bounce" );
idCVar r_vkParticleMaxBounces( "r_vkParticleMaxBounces", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"bounces before a particle stops where it hits", 1, 8 );
idCVar r_vkParticleSteps( "r_vkParticleSteps", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"ray segments along a particle's path (and half the ballistic steps after a bounce)", 2, 16 );
idCVar r_vkParticleLift( "r_vkParticleLift", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"a collided particle stays this share of its size off the surface (at least half a unit)" );
idCVar r_vkParticleMax( "r_vkParticleMax", "65536", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most colliding particles per frame", 0, 1048576 );

// GPU records, mirrored in particle_collide.comp
typedef struct {
	uint32_t	info[4];	// first vertex, vertex count, first sample, surface
	float		params[4];	// age, lift, segments, trail points (0: one quad, not aimed)
} vkParticleRecord_t;

typedef struct {
	float		model[3][4];
	float		inverse[3][4];
	float		accel[4];
} vkParticleSurface_t;

typedef struct {
	uint32_t	counts[4];	// particles, most bounces, ballistic steps, unused
	float		params[4];	// bounce, friction, rest speed, unused
} vkParticleConstants_t;

// a surface the front end registered this frame
typedef struct {
	const srfTriangles_t *			tri;
	vkParticleSurface_t				gpu;
	int								segments;
	std::vector<vkParticleRecord_t>	particles;		// info.x and info.z relative to the surface
	std::vector<idVec4>				samples;
} vkParticleFrontSurface_t;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				shader;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;

	// front end: this frame's surfaces (one thread per surface while it adds particles)
	std::mutex						lock;
	int								frontFrame;
	std::deque<vkParticleFrontSurface_t>	front;
	std::unordered_map<const void *, int>	frontIndex;

	// back end
	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				vertexes, records, samples, surfaces;
	uint64_t						vertexCapacity, recordCapacity, sampleCapacity, surfaceCapacity;	// elements
	nvrhi::BindingSetHandle			set;
	const void *					setKey[8];		// TLAS and scene buffers the set was made with
	uint64_t						passSerial;		// frame that decided about collisions
	bool							active;			// this frame's collision pass is recorded
	std::unordered_map<const void *, uint32_t>	vertexBase;	// tri -> first vertex in vertexes
	std::vector<idDrawVert>			vertexData;
	std::vector<vkParticleRecord_t>	recordData;
	std::vector<idVec4>				sampleData;
	std::vector<vkParticleSurface_t>	surfaceData;
	vkParticleConstants_t			frameConstants;
} vkp;

/*
================================================================================================

	Front end

================================================================================================
*/

static bool VK_Particles_StageCollides( const idParticleStage *stage ) {
	if ( !stage || !stage->material || stage->material->Coverage() != MC_TRANSLUCENT ) {
		return false;
	}
	if ( stage->speed.table ) {
		return false;
	}
	// Code Modification - Vulkan Renderer Particles: aimed trails collide, unless strip animation doubles them
	if ( stage->orientation == POR_AIMED && stage->animationFrames > 1 ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer Particles
	bool moves = stage->gravity != 0.0f || stage->speed.from != 0.0f || stage->speed.to != 0.0f
		|| stage->customPathType != PPATH_STANDARD;
	return moves;
}

int VK_Particles_BeginSurface( const srfTriangles_t *tri, const idParticleStage *stage, const renderEntity_t *ent ) {
	if ( !vkp.initialized || !tri || !ent || !r_vkParticleCollisions.GetBool() || !VK_IsActive() ) {
		return -1;
	}
	if ( !VK_Particles_StageCollides( stage ) ) {
		return -1;
	}

	vkParticleSurface_t gpu;
	memset( &gpu, 0, sizeof( gpu ) );
	// R_AxisToModelMatrix(): world = origin + local.x * axis[0] + local.y * axis[1] + local.z * axis[2]
	const idMat3 &axis = ent->axis;
	for ( int i = 0; i < 3; i++ ) {
		gpu.model[i][0] = axis[0][i];
		gpu.model[i][1] = axis[1][i];
		gpu.model[i][2] = axis[2][i];
		gpu.model[i][3] = ent->origin[i];
	}
	// world offsets back to model offsets (entity axes may carry a scale)
	idMat3 toWorld( gpu.model[0][0], gpu.model[0][1], gpu.model[0][2],
					gpu.model[1][0], gpu.model[1][1], gpu.model[1][2],
					gpu.model[2][0], gpu.model[2][1], gpu.model[2][2] );
	idMat3 toModel;
	if ( !toWorld.InverseSelf() ) {
		return -1;
	}
	toModel = toWorld;
	for ( int i = 0; i < 3; i++ ) {
		gpu.inverse[i][0] = toModel[i][0];
		gpu.inverse[i][1] = toModel[i][1];
		gpu.inverse[i][2] = toModel[i][2];
	}
	// ParticleOrigin() adds gravity * age^2: an acceleration of twice the gravity, straight down in the
	// world (worldGravity) or along the model's -Z
	idVec3 accel = stage->worldGravity ? idVec3( 0.0f, 0.0f, -2.0f * stage->gravity ) : axis[2] * ( -2.0f * stage->gravity );
	gpu.accel[0] = accel.x;
	gpu.accel[1] = accel.y;
	gpu.accel[2] = accel.z;

	std::lock_guard<std::mutex> guard( vkp.lock );
	if ( vkp.frontFrame != tr.frameCount ) {
		vkp.front.clear();
		vkp.frontIndex.clear();
		vkp.frontFrame = tr.frameCount;
	}
	int index;
	std::unordered_map<const void *, int>::iterator it = vkp.frontIndex.find( tri );
	if ( it != vkp.frontIndex.end() ) {
		// generated again this frame: the latest quads count
		index = it->second;
	} else {
		index = (int)vkp.front.size();
		vkp.front.emplace_back();
		vkp.frontIndex[tri] = index;
	}
	vkParticleFrontSurface_t &surf = vkp.front[index];
	surf.tri = tri;
	surf.gpu = gpu;
	surf.segments = idMath::ClampInt( 2, 16, r_vkParticleSteps.GetInteger() );
	surf.particles.clear();
	surf.samples.clear();
	return index;
}

void VK_Particles_AddParticle( int surface, const idParticleStage *stage, const particleGen_t *g, int firstVert, int numVerts ) {
	if ( surface < 0 || numVerts <= 0 ) {
		return;
	}
	// the deque doesn't move existing elements when the other threads add surfaces
	vkParticleFrontSurface_t *surf;
	{
		std::lock_guard<std::mutex> guard( vkp.lock );
		if ( surface >= (int)vkp.front.size() ) {
			return;
		}
		surf = &vkp.front[surface];
	}
	const int segments = surf->segments;

	vkParticleRecord_t r;
	r.info[0] = (uint32_t)firstVert;
	r.info[1] = (uint32_t)numVerts;
	r.info[2] = (uint32_t)surf->samples.size();
	r.info[3] = 0;
	r.params[0] = g->age;
	idRandom random = g->originalRandom;
	float size = stage->size.Eval( g->frac, random );
	r.params[1] = Max( 0.5f, r_vkParticleLift.GetFloat() * size );
	r.params[2] = (float)segments;
	// Code Modification - Particle Stop At Hit: a negative segment count tells the shader
	if ( r_vkParticleStopAtHit.GetBool() && stage->material && stage->material->ParticleStopsAtHit() ) {
		r.params[2] = -r.params[2];
	}
	// End of Code Modification - Particle Stop At Hit
	r.params[3] = 0.0f;
	surf->particles.push_back( r );

	// CreateParticle() calls ParticleOrigin() with the random state the particle started with
	particleGen_t sample = *g;
	for ( int k = 0; k <= segments; k++ ) {
		sample.random = g->originalRandom;
		if ( k == segments ) {
			sample.frac = g->frac;
			sample.age = g->age;
		} else {
			float t = (float)k / segments;
			sample.frac = g->frac * t;
			sample.age = g->age * t;
		}
		idVec3 origin;
		stage->ParticleOrigin( &sample, origin );
		surf->samples.push_back( idVec4( origin.x, origin.y, origin.z, sample.age ) );
	}

	// Code Modification - Vulkan Renderer Particles: the trail points of an aimed particle, as ParticleVerts()
	// places them (point 0 is the quad's head at the particle's age, point j + 1 the tail of quad j)
	if ( stage->orientation == POR_AIMED ) {
		const int trails = Max( 0, idMath::Ftoi( stage->orientationParms[0] ) );
		float trailTime = stage->orientationParms[1];
		if ( trailTime == 0.0f ) {
			trailTime = 0.5f;
		}
		if ( numVerts != 4 * ( trails + 1 ) ) {
			surf->particles.back().params[3] = 0.0f;
			return;
		}
		for ( int j = 0; j <= trails + 1; j++ ) {
			sample.random = g->originalRandom;
			sample.age = g->age - j * trailTime / ( trails + 1 );
			sample.frac = stage->particleLife > 0.0f ? sample.age / stage->particleLife : 0.0f;
			idVec3 origin;
			stage->ParticleOrigin( &sample, origin );
			surf->samples.push_back( idVec4( origin.x, origin.y, origin.z, sample.age ) );
		}
		surf->particles.back().params[3] = (float)( trails + 2 );
	}
	// End of Code Modification - Vulkan Renderer Particles
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static void VK_Particles_FillSet( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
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
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkp.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkp.records ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkp.samples ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vkp.surfaces ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkp.vertexes ) );
}

void VK_Particles_Init( void ) {
	vkp.initialized = false;
	vkp.frontFrame = -1;
	vkp.passSerial = 0;
	vkp.active = false;
	vkp.set = nullptr;
	memset( vkp.setKey, 0, sizeof( vkp.setKey ) );
	vkp.vertexCapacity = vkp.recordCapacity = vkp.sampleCapacity = vkp.surfaceCapacity = 0;
	if ( !vkr.rayQuery ) {
		return;
	}
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "particle_collide.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader particle_collide.comp is missing" );
		return;
	}
	vkp.shader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );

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
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 2 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vkp.layout = vkr.device->createBindingLayout( layout );

	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( vkp.shader ).addBindingLayout( vkp.layout ).addBindingLayout( VK_BindlessLayout() );
	vkp.pipeline = vkp.shader ? vkr.device->createComputePipeline( desc ) : nullptr;
	if ( !vkp.pipeline ) {
		common->Warning( "Vulkan: the particle collision pipeline failed" );
		return;
	}

	nvrhi::BufferDesc cb;
	cb.byteSize = sizeof( vkParticleConstants_t );
	cb.isConstantBuffer = true;
	cb.debugName = "particle constants";
	cb.initialState = nvrhi::ResourceStates::ConstantBuffer;
	cb.keepInitialState = true;
	vkp.constants = vkr.device->createBuffer( cb );
	vkp.initialized = true;
}

void VK_Particles_Shutdown( void ) {
	vkp.initialized = false;
	vkp.active = false;
	vkp.set = nullptr;
	memset( vkp.setKey, 0, sizeof( vkp.setKey ) );
	vkp.pipeline = nullptr;
	vkp.layout = nullptr;
	vkp.shader = nullptr;
	vkp.constants = nullptr;
	vkp.vertexes = vkp.records = vkp.samples = vkp.surfaces = nullptr;
	vkp.vertexCapacity = vkp.recordCapacity = vkp.sampleCapacity = vkp.surfaceCapacity = 0;
	vkp.vertexBase.clear();
	{
		std::lock_guard<std::mutex> guard( vkp.lock );
		vkp.front.clear();
		vkp.frontIndex.clear();
		vkp.frontFrame = -1;
	}
}

/*
================================================================================================

	Back end

================================================================================================
*/

// grows a buffer to the next power of two elements; the binding set is made again
static bool VK_Particles_Ensure( nvrhi::BufferHandle &buffer, uint64_t &capacity, uint64_t needed, uint32_t stride,
		bool vertexes, const char *name ) {
	if ( buffer && capacity >= needed ) {
		return true;
	}
	uint64_t elements = 1024;
	while ( elements < needed ) {
		elements *= 2;
	}
	nvrhi::BufferDesc desc;
	desc.byteSize = elements * stride;
	desc.structStride = vertexes ? 4 : stride;		// the shader reads the vertexes as floats
	desc.debugName = name;
	desc.canHaveUAVs = vertexes;
	desc.isVertexBuffer = vertexes;
	// shared between the graph's lists and the frame list
	desc.initialState = vertexes ? nvrhi::ResourceStates::VertexBuffer : nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	buffer = vkr.device->createBuffer( desc );
	capacity = buffer ? elements : 0;
	vkp.set = nullptr;
	return buffer != nullptr;
}

static void VK_Particles_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkp.constants, &vkp.frameConstants, sizeof( vkp.frameConstants ) );
	cmd->writeBuffer( vkp.vertexes, vkp.vertexData.data(), vkp.vertexData.size() * sizeof( idDrawVert ) );
	cmd->writeBuffer( vkp.records, vkp.recordData.data(), vkp.recordData.size() * sizeof( vkParticleRecord_t ) );
	cmd->writeBuffer( vkp.samples, vkp.sampleData.data(), vkp.sampleData.size() * sizeof( idVec4 ) );
	cmd->writeBuffer( vkp.surfaces, vkp.surfaceData.data(), vkp.surfaceData.size() * sizeof( vkParticleSurface_t ) );
	nvrhi::ComputeState state;
	state.pipeline = vkp.pipeline;
	state.bindings = { vkp.set, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->dispatch( ( (uint32_t)vkp.recordData.size() + 63 ) / 64, 1, 1 );
}

void VK_Particles_AddPasses( int tlasPass ) {
	if ( vkp.passSerial == vkr.frameSerial ) {
		return;		// decided in an earlier view of this frame
	}
	vkp.passSerial = vkr.frameSerial;
	vkp.active = false;
	vkp.vertexBase.clear();
	nvrhi::rt::IAccelStruct *tlas = tlasPass >= 0 ? VK_RT_TLAS() : NULL;
	if ( !vkp.initialized || !tlas || !r_vkParticleCollisions.GetBool() ) {
		return;
	}

	vkp.vertexData.clear();
	vkp.recordData.clear();
	vkp.sampleData.clear();
	vkp.surfaceData.clear();
	{
		std::lock_guard<std::mutex> guard( vkp.lock );
		// only what the front end registered for the frame being drawn
		if ( vkp.frontFrame != backEnd.frameCount ) {
			return;
		}
		const size_t maxParticles = (size_t)Max( 0, r_vkParticleMax.GetInteger() );
		for ( size_t s = 0; s < vkp.front.size(); s++ ) {
			const vkParticleFrontSurface_t &surf = vkp.front[s];
			const srfTriangles_t *tri = surf.tri;
			if ( surf.particles.empty() || !tri->verts || tri->numVerts <= 0 ) {
				continue;
			}
			if ( vkp.recordData.size() + surf.particles.size() > maxParticles ) {
				break;
			}
			uint32_t vertexBase = (uint32_t)vkp.vertexData.size();
			uint32_t sampleBase = (uint32_t)vkp.sampleData.size();
			uint32_t surfaceIndex = (uint32_t)vkp.surfaceData.size();
			vkp.vertexData.insert( vkp.vertexData.end(), tri->verts, tri->verts + tri->numVerts );
			vkp.sampleData.insert( vkp.sampleData.end(), surf.samples.begin(), surf.samples.end() );
			vkp.surfaceData.push_back( surf.gpu );
			for ( const vkParticleRecord_t &p : surf.particles ) {
				if ( (int)( p.info[0] + p.info[1] ) > tri->numVerts ) {
					continue;
				}
				vkParticleRecord_t r = p;
				r.info[0] += vertexBase;
				r.info[2] += sampleBase;
				r.info[3] = surfaceIndex;
				vkp.recordData.push_back( r );
			}
			vkp.vertexBase[tri] = vertexBase;
		}
	}
	if ( vkp.recordData.empty() ) {
		vkp.vertexBase.clear();
		return;
	}

	bool ok = VK_Particles_Ensure( vkp.vertexes, vkp.vertexCapacity, vkp.vertexData.size(), sizeof( idDrawVert ), true, "particle vertexes" )
		&& VK_Particles_Ensure( vkp.records, vkp.recordCapacity, vkp.recordData.size(), sizeof( vkParticleRecord_t ), false, "particle records" )
		&& VK_Particles_Ensure( vkp.samples, vkp.sampleCapacity, vkp.sampleData.size(), sizeof( idVec4 ), false, "particle paths" )
		&& VK_Particles_Ensure( vkp.surfaces, vkp.surfaceCapacity, vkp.surfaceData.size(), sizeof( vkParticleSurface_t ), false, "particle surfaces" );
	if ( !ok ) {
		vkp.vertexBase.clear();
		return;
	}
	// the TLAS alternates between frame slots and the scene buffers are replaced when they grow
	const void *key[8] = { tlas, VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(),
		VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(), NULL };
	if ( !vkp.set || memcmp( key, vkp.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc desc;
		VK_Particles_FillSet( desc, tlas );
		vkp.set = vkr.device->createBindingSet( desc, vkp.layout );
		memcpy( vkp.setKey, key, sizeof( key ) );
	}
	if ( !vkp.set ) {
		vkp.vertexBase.clear();
		return;
	}

	vkParticleConstants_t &c = vkp.frameConstants;
	c.counts[0] = (uint32_t)vkp.recordData.size();
	c.counts[1] = (uint32_t)idMath::ClampInt( 1, 8, r_vkParticleMaxBounces.GetInteger() );
	c.counts[2] = (uint32_t)( 2 * idMath::ClampInt( 2, 16, r_vkParticleSteps.GetInteger() ) );
	c.counts[3] = 0;
	c.params[0] = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleBounce.GetFloat() );
	c.params[1] = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleFriction.GetFloat() );
	c.params[2] = 8.0f;		// slower than this (world units per second) after a bounce: the particle rests
	c.params[3] = 0.0f;

	int pass = VK_Graph_AddPass( "particle collisions", VKQ_GRAPHICS, VK_Particles_Pass, NULL );
	VK_Graph_DependsOn( pass, tlasPass );
	vkp.active = true;
}

bool VK_Particles_Geometry( const srfTriangles_t *tri, nvrhi::IBuffer **buffer, uint64_t *offset ) {
	if ( !vkp.active || vkp.passSerial != vkr.frameSerial ) {
		return false;
	}
	std::unordered_map<const void *, uint32_t>::const_iterator it = vkp.vertexBase.find( tri );
	if ( it == vkp.vertexBase.end() ) {
		return false;
	}
	*buffer = vkp.vertexes;
	*offset = (uint64_t)it->second * sizeof( idDrawVert );
	return true;
}
// End of Code Modification - Vulkan Renderer Stage 7b ////////////////////////////////////////////////
