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

// Code Modification - Vulkan Renderer Stage 12 ///////////////////////////////////////////////////////
//
// Skin subsurface scattering on the Vulkan renderer (r_sss and the other r_sss* cvars of the OpenGL
// version, same meaning). The material pass writes the scattering mask of skin surfaces (subsurface
// keywords or r_sssAutoMaterials, see vk_scene.cpp) into the G-buffer params; after the lighting has
// filled the lit image, two compute passes (shaders/sss.comp) blur it along x and then y with the skin
// profile kernel built here. Like the OpenGL version it runs before reflections, TAA and bloom, on the
// main view only, and also blurs the specular light (the lit image holds the sum).
//
// Cost (r_sss 1 only, nothing runs or is allocated otherwise): one RGBA16F image the size of the window,
// and two passes that read one G-buffer texel per pixel and do the kernel (7 to 25 taps, r_sssQuality)
// only on skin pixels.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

// tr_postprocess.cpp
extern idCVar r_sss;
extern idCVar r_sssStrength;
extern idCVar r_sssWidth;
extern idCVar r_sssQuality;
extern idCVar r_sssDepthTolerance;
extern idCVar r_sssDebug;

// std140, mirrors SSSConstants in shaders/sss.comp
typedef struct {
	float		kernel[25][4];
	float		size[4];
	float		parms[4];
	float		proj[4];
} vkSSSConstants_t;

typedef struct {
	uint32_t	horizontal;
	uint32_t	last;
} vkSSSPush_t;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				cs;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				constants;
	nvrhi::TextureHandle			temp;
	nvrhi::BindingSetHandle			sets[2];		// lit -> temp, temp -> lit
	const void *					setKey[6];
	int								kernelSamples;
	float							kernel[25][4];
	vkSSSConstants_t				frameConstants;	// copied for the recording thread
	int								renderWidth, renderHeight;
} vksss;

/*
==================
VK_SSS_SampleCount
==================
*/
static int VK_SSS_SampleCount( void ) {
	static const int counts[4] = { 7, 11, 17, 25 };
	return counts[ idMath::ClampInt( 1, 4, r_sssQuality.GetInteger() ) - 1 ];
}

/*
==================
VK_SSS_BuildKernel

1D kernel of the skin diffusion profile as a sum of six gaussians (variances in mm^2 and RGB weights from
d'Eon and Luebke, GPU Gems 3 chapter 14), the same as the OpenGL version's. The offsets cover three
standard deviations of the widest gaussian and are spaced quadratically, so most samples sit near the
center where the profile changes fastest. Each sample's weight is the profile times the interval it stands
for, normalized per channel so the kernel keeps the energy. Stored center first, offsets in -1..1 of
r_sssWidth.
==================
*/
static void VK_SSS_BuildKernel( int samples ) {
	static const float variance[6] = { 0.0064f, 0.0484f, 0.187f, 0.567f, 1.99f, 7.41f };
	static const float weight[6][3] = {
		{ 0.233f, 0.455f, 0.649f },
		{ 0.100f, 0.336f, 0.344f },
		{ 0.118f, 0.198f, 0.0f },
		{ 0.113f, 0.007f, 0.007f },
		{ 0.358f, 0.004f, 0.0f },
		{ 0.078f, 0.0f, 0.0f }
	};
	const float range = 3.0f * idMath::Sqrt( variance[5] );	// mm

	samples = idMath::ClampInt( 3, 25, samples | 1 );
	float offset[25];
	for ( int i = 0; i < samples; i++ ) {
		const float t = -1.0f + 2.0f * i / ( samples - 1 );
		offset[i] = t * idMath::Fabs( t );
	}

	float kernel[25][4];
	float sum[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < samples; i++ ) {
		const float lo = ( i > 0 ) ? 0.5f * ( offset[i - 1] + offset[i] ) : offset[i];
		const float hi = ( i < samples - 1 ) ? 0.5f * ( offset[i] + offset[i + 1] ) : offset[i];
		const float area = ( hi - lo ) * range;
		const float x = offset[i] * range;
		for ( int c = 0; c < 3; c++ ) {
			float p = 0.0f;
			for ( int g = 0; g < 6; g++ ) {
				p += weight[g][c] * idMath::Exp( -x * x / ( 2.0f * variance[g] ) ) / idMath::Sqrt( idMath::TWO_PI * variance[g] );
			}
			kernel[i][c] = p * area;
			sum[c] += kernel[i][c];
		}
		kernel[i][3] = offset[i];
	}
	for ( int i = 0; i < samples; i++ ) {
		for ( int c = 0; c < 3; c++ ) {
			kernel[i][c] /= Max( sum[c], 1e-6f );
		}
	}

	const int center = samples / 2;
	memcpy( vksss.kernel[0], kernel[center], sizeof( kernel[center] ) );
	int n = 1;
	for ( int i = 0; i < samples; i++ ) {
		if ( i != center ) {
			memcpy( vksss.kernel[n++], kernel[i], sizeof( kernel[i] ) );
		}
	}
	vksss.kernelSamples = samples;
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static void VK_SSS_FillSet( nvrhi::BindingSetDesc &d, nvrhi::ITexture *src, nvrhi::ITexture *dst ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vksss.constants ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, src ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_GBuffer( VK_GBUFFER_PARAMS ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_VisBuffer_IDs() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, dst ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkSSSPush_t ) ) );
}

void VK_SSS_Init( void ) {
	memset( vksss.setKey, 0, sizeof( vksss.setKey ) );
	vksss.kernelSamples = 0;
	vksss.initialized = false;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "sss.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader sss.comp is missing, subsurface scattering is off" );
		return;
	}
	vksss.cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );

	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	desc.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	for ( int i = 0; i < 4; i++ ) {
		desc.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	desc.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	desc.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkSSSPush_t ) ) );
	vksss.layout = vkr.device->createBindingLayout( desc );
	if ( vksss.cs && vksss.layout ) {
		vksss.pipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vksss.cs ).addBindingLayout( vksss.layout ) );
	}
	vksss.constants = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( sizeof( vkSSSConstants_t ) ).setIsConstantBuffer( true )
		.setDebugName( "subsurface constants" ).setInitialState( nvrhi::ResourceStates::ConstantBuffer ).setKeepInitialState( true ) );
	vksss.initialized = vksss.pipeline && vksss.constants;
	if ( !vksss.initialized ) {
		common->Warning( "Vulkan: the subsurface scattering pipeline couldn't be created" );
	}
}

void VK_SSS_Shutdown( void ) {
	vksss.initialized = false;
	vksss.sets[0] = vksss.sets[1] = nullptr;
	vksss.temp = nullptr;
	vksss.constants = nullptr;
	vksss.pipeline = nullptr;
	vksss.layout = nullptr;
	vksss.cs = nullptr;
	memset( vksss.setKey, 0, sizeof( vksss.setKey ) );
}

/*
================================================================================================

	Passes

================================================================================================
*/

static void VK_SSSPass( nvrhi::ICommandList *cmd, void *data ) {
	const bool horizontal = data == NULL;
	if ( horizontal ) {
		cmd->writeBuffer( vksss.constants, &vksss.frameConstants, sizeof( vksss.frameConstants ) );
	}
	nvrhi::ComputeState state;
	state.pipeline = vksss.pipeline;
	state.bindings = { vksss.sets[horizontal ? 0 : 1] };
	cmd->setComputeState( state );
	vkSSSPush_t push = { horizontal ? 1u : 0u, horizontal ? 0u : 1u };
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( ( vksss.renderWidth + 7 ) / 8, ( vksss.renderHeight + 7 ) / 8 );
}

/*
==================
VK_SSS_AddPasses

After the lit image of the main view is complete (deferred lighting or the path tracer), before the
reflections are added. Returns the last pass, -1 when scattering is off.
==================
*/
int VK_SSS_AddPasses( const viewDef_t *view, nvrhi::ITexture *litImage, int renderWidth, int renderHeight ) {
	if ( !vksss.initialized || !r_sss.GetBool() || !VK_Backend_IsHistoryView() || !litImage ) {
		return -1;
	}
	const float strength = idMath::ClampFloat( 0.0f, 2.0f, r_sssStrength.GetFloat() );
	const float width = idMath::ClampFloat( 0.0f, 4.0f, r_sssWidth.GetFloat() );
	if ( ( strength <= 0.0f || width <= 0.0f ) && !r_sssDebug.GetBool() ) {
		return -1;
	}

	const nvrhi::TextureDesc &litDesc = litImage->getDesc();
	if ( !vksss.temp || vksss.temp->getDesc().width != litDesc.width || vksss.temp->getDesc().height != litDesc.height ) {
		nvrhi::TextureDesc desc;
		desc.width = litDesc.width;
		desc.height = litDesc.height;
		desc.format = nvrhi::Format::RGBA16_FLOAT;
		desc.isUAV = true;
		desc.debugName = "subsurface scattering";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		vksss.temp = vkr.device->createTexture( desc );
		if ( !vksss.temp ) {
			return -1;
		}
	}
	const void *key[6] = { litImage, vksss.temp.Get(), VK_Material_ViewDepth(), VK_Material_GBuffer( VK_GBUFFER_PARAMS ), VK_VisBuffer_IDs(), NULL };
	if ( memcmp( key, vksss.setKey, sizeof( key ) ) || !vksss.sets[0] || !vksss.sets[1] ) {
		memcpy( vksss.setKey, key, sizeof( key ) );
		nvrhi::BindingSetDesc h, v;
		VK_SSS_FillSet( h, litImage, vksss.temp );
		VK_SSS_FillSet( v, vksss.temp, litImage );
		vksss.sets[0] = vkr.device->createBindingSet( h, vksss.layout );
		vksss.sets[1] = vkr.device->createBindingSet( v, vksss.layout );
		if ( !vksss.sets[0] || !vksss.sets[1] ) {
			memset( vksss.setKey, 0, sizeof( vksss.setKey ) );
			return -1;
		}
	}

	const int samples = VK_SSS_SampleCount();
	if ( samples != vksss.kernelSamples ) {
		VK_SSS_BuildKernel( samples );
	}
	vkSSSConstants_t &c = vksss.frameConstants;
	memset( &c, 0, sizeof( c ) );
	memcpy( c.kernel, vksss.kernel, sizeof( c.kernel ) );
	c.size[0] = (float)renderWidth;
	c.size[1] = (float)renderHeight;
	c.parms[0] = strength;
	c.parms[1] = width;
	c.parms[2] = idMath::ClampFloat( 0.1f, 16.0f, r_sssDepthTolerance.GetFloat() );
	// a face filling the screen would otherwise blur over a quarter of it: at most 48 pixels per step
	c.parms[3] = 48.0f;
	c.proj[0] = view->projectionMatrix[0];
	c.proj[1] = view->projectionMatrix[5];
	c.proj[2] = (float)vksss.kernelSamples;
	c.proj[3] = r_sssDebug.GetBool() ? 1.0f : 0.0f;
	vksss.renderWidth = renderWidth;
	vksss.renderHeight = renderHeight;

	VK_Graph_AddPass( "subsurface x", VKQ_GRAPHICS, VK_SSSPass, NULL );
	return VK_Graph_AddPass( "subsurface y", VKQ_GRAPHICS, VK_SSSPass, (void *)&vksss );
}
// End of Code Modification - Vulkan Renderer Stage 12 /////////////////////////////////////////////////
