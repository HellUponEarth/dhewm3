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

// Code Modification - GPU Deformation /////////////////////////////////////////////////////////////////
//
// Wind motion of foliage and cloth on the GPU (r_vkDeform): materials with "sway" or "flutter" (see
// idMaterial::GetGpuDeform()). The GPU scene keeps every static model once in its static pool; for a
// deformed surface the scene gives the view a dynamic copy instead (its index list in the dynamic pool,
// its vertexes reserved there), and deform.comp fills those vertexes from the static pool with the wind
// applied, inside the scene upload pass. Everything after it (culling, the visibility buffer, materials,
// the BLAS of the view's dynamic geometry, shadows, GI) sees the moved surface, so shadows sway too.
//
// Cost: GPU one thread per deformed vertex per view (a copy of 60 bytes and a few sines); CPU the index
// list copy per deformed surface per view (as for any dynamic surface), no vertex copy. The deformed
// surfaces are drawn as linear clusters (no meshlet cone culling) and their BLAS is rebuilt per frame like
// other dynamic geometry. With r_vkDeform 0 or no deformed materials, nothing runs.
//
// Not yet: motion vectors of the moving vertexes (TAA and motion blur see the surface as still, so a
// fast flutter can ghost a little), normals of fluttering cloth stay unrotated.

#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkDeform( "r_vkDeform", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"GPU wind motion of materials with sway or flutter (Vulkan)" );
idCVar r_vkWindStrength( "r_vkWindStrength", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of the sway and flutter amplitudes (0 = still)" );
idCVar r_vkWindYaw( "r_vkWindYaw", "30", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"direction the wind blows towards, degrees around the world z axis" );
idCVar r_vkWindGust( "r_vkWindGust", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much of the sway lean comes and goes in slow gusts (0..1)" );

// GPU records, mirrored in deform.comp
typedef struct {
	uint32_t	range[4];	// static first vertex, dynamic first vertex, count, mode
	float		parms[4];	// amplitude, frequency, height / wavelength, lowest z (sway) / top z (flutter)
	float		wind[4];	// model space direction, strength
	float		model[3][4];
} vkDeformJob_t;

typedef struct {
	float		time[4];	// seconds, gust, unused, unused
} vkDeformConstants_t;

static struct {
	bool						initialized;
	nvrhi::ShaderHandle			shader;
	nvrhi::BindingLayoutHandle	layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle			constants;
	nvrhi::BufferHandle			jobs;
	uint64_t					jobCapacity;
	nvrhi::BindingSetHandle		set;
	const void *				setKey[3];

	// this view's jobs, recorded by the scene upload pass
	std::vector<vkDeformJob_t>	viewJobs;
	vkDeformConstants_t			viewConstants;
	uint32_t					maxCount;
	bool						ready;		// the view's set and buffers exist
} vkd;

void VK_Deform_Init( void ) {
	vkd.initialized = false;
	vkd.jobCapacity = 0;
	vkd.set = nullptr;
	memset( vkd.setKey, 0, sizeof( vkd.setKey ) );
	vkd.viewJobs.clear();
	vkd.ready = false;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "deform.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader deform.comp is missing" );
		return;
	}
	vkd.shader = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );

	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vkd.layout = vkr.device->createBindingLayout( layout );

	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( vkd.shader ).addBindingLayout( vkd.layout );
	vkd.pipeline = vkd.shader ? vkr.device->createComputePipeline( desc ) : nullptr;
	if ( !vkd.pipeline ) {
		common->Warning( "Vulkan: the GPU deformation pipeline failed" );
		return;
	}
	nvrhi::BufferDesc cb;
	cb.byteSize = sizeof( vkDeformConstants_t );
	cb.isConstantBuffer = true;
	cb.debugName = "deform constants";
	cb.initialState = nvrhi::ResourceStates::ConstantBuffer;
	cb.keepInitialState = true;
	vkd.constants = vkr.device->createBuffer( cb );
	vkd.initialized = vkd.constants != nullptr;
}

void VK_Deform_Shutdown( void ) {
	vkd.initialized = false;
	vkd.ready = false;
	vkd.set = nullptr;
	memset( vkd.setKey, 0, sizeof( vkd.setKey ) );
	vkd.jobs = nullptr;
	vkd.jobCapacity = 0;
	vkd.constants = nullptr;
	vkd.pipeline = nullptr;
	vkd.layout = nullptr;
	vkd.shader = nullptr;
	vkd.viewJobs.clear();
}

bool VK_Deform_Wanted( const idMaterial *material ) {
	return vkd.initialized && material && material->GetGpuDeform() != GPUDEFORM_NONE && r_vkDeform.GetBool();
}

void VK_Deform_BeginView( void ) {
	vkd.viewJobs.clear();
	vkd.maxCount = 0;
	vkd.ready = false;
}

void VK_Deform_AddJob( const idMaterial *material, const float modelMatrix[16], const idBounds &bounds,
		uint32_t staticFirst, uint32_t dynamicFirst, uint32_t count ) {
	vkDeformJob_t job;
	memset( &job, 0, sizeof( job ) );
	const float *parms = material->GetGpuDeformParms();
	job.range[0] = staticFirst;
	job.range[1] = dynamicFirst;
	job.range[2] = count;
	job.range[3] = material->GetGpuDeform() == GPUDEFORM_SWAY ? 1u : 2u;
	job.parms[0] = parms[0];
	job.parms[1] = parms[1];
	job.parms[2] = parms[2];
	job.parms[3] = material->GetGpuDeform() == GPUDEFORM_SWAY ? bounds[0][2] : bounds[1][2];
	// the wind blows horizontally in the world; the model sees it through the inverse of its rotation
	// (Doom 3 model matrices are rotations and translations, so the inverse is the transpose)
	float yaw = DEG2RAD( r_vkWindYaw.GetFloat() );
	idVec3 windWorld( idMath::Cos( yaw ), idMath::Sin( yaw ), 0.0f );
	idVec3 windModel;
	for ( int i = 0; i < 3; i++ ) {
		// modelMatrix is column major (OpenGL): column i is the model's axis i in the world
		windModel[i] = modelMatrix[i * 4 + 0] * windWorld.x + modelMatrix[i * 4 + 1] * windWorld.y + modelMatrix[i * 4 + 2] * windWorld.z;
	}
	windModel.Normalize();
	job.wind[0] = windModel.x;
	job.wind[1] = windModel.y;
	job.wind[2] = windModel.z;
	job.wind[3] = Max( 0.0f, r_vkWindStrength.GetFloat() );
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 4; c++ ) {
			job.model[r][c] = modelMatrix[c * 4 + r];
		}
	}
	vkd.viewJobs.push_back( job );
	vkd.maxCount = Max( vkd.maxCount, count );
}

// how far a deformed surface can leave its bounds (for the culling bounds)
float VK_Deform_MaxOffset( const idMaterial *material ) {
	const float *parms = material->GetGpuDeformParms();
	float strength = Max( 0.0f, r_vkWindStrength.GetFloat() );
	// sway: the height factor is clamped to 2, squared 4, and the lean plus oscillation reach 1.5
	return parms[0] * strength * ( material->GetGpuDeform() == GPUDEFORM_SWAY ? 6.0f : 1.35f );
}

// main thread, after the view's scene is built: buffers and the binding set for the upload pass
void VK_Deform_PrepareView( const viewDef_t *view, nvrhi::IBuffer *staticVertices, nvrhi::IBuffer *dynamicVertices ) {
	vkd.ready = false;
	if ( vkd.viewJobs.empty() ) {
		return;
	}
	if ( !vkd.jobs || vkd.jobCapacity < vkd.viewJobs.size() ) {
		uint64_t capacity = 64;
		while ( capacity < vkd.viewJobs.size() ) {
			capacity *= 2;
		}
		nvrhi::BufferDesc desc;
		desc.byteSize = capacity * sizeof( vkDeformJob_t );
		desc.structStride = sizeof( vkDeformJob_t );
		desc.debugName = "deform jobs";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vkd.jobs = vkr.device->createBuffer( desc );
		vkd.jobCapacity = vkd.jobs ? capacity : 0;
		if ( !vkd.jobs ) {
			return;
		}
	}
	const void *key[3] = { vkd.jobs.Get(), staticVertices, dynamicVertices };
	if ( !vkd.set || memcmp( key, vkd.setKey, sizeof( key ) ) ) {
		nvrhi::BindingSetDesc desc;
		desc.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkd.constants ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkd.jobs ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, staticVertices ) );
		desc.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, dynamicVertices ) );
		vkd.set = vkr.device->createBindingSet( desc, vkd.layout );
		memcpy( vkd.setKey, key, sizeof( key ) );
	}
	if ( !vkd.set ) {
		return;
	}
	vkd.viewConstants.time[0] = view ? view->floatTime : 0.0f;
	vkd.viewConstants.time[1] = idMath::ClampFloat( 0.0f, 1.0f, r_vkWindGust.GetFloat() );
	vkd.viewConstants.time[2] = vkd.viewConstants.time[3] = 0.0f;
	vkd.ready = true;
}

// in the scene upload pass, after the dynamic pool's upload: the deformed vertexes overwrite their
// reserved ranges
void VK_Deform_Record( nvrhi::ICommandList *cmd ) {
	if ( !vkd.ready || vkd.viewJobs.empty() ) {
		return;
	}
	cmd->writeBuffer( vkd.constants, &vkd.viewConstants, sizeof( vkd.viewConstants ) );
	cmd->writeBuffer( vkd.jobs, vkd.viewJobs.data(), vkd.viewJobs.size() * sizeof( vkDeformJob_t ) );
	nvrhi::ComputeState state;
	state.pipeline = vkd.pipeline;
	state.bindings = { vkd.set };
	cmd->setComputeState( state );
	cmd->dispatch( ( vkd.maxCount + 63 ) / 64, (uint32_t)vkd.viewJobs.size(), 1 );
}
// End of Code Modification - GPU Deformation //////////////////////////////////////////////////////////
