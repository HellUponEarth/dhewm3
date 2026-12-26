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

// Code Modification - FSR Upscaling //////////////////////////////////////////////////////////////////////
// AMD FSR 3.1.4's temporal upscaler as an option in place of post_taa.comp. It rebuilds the picture from about half as many
// pixels, where our own upscaler gets soft below three quarters of the resolution per axis.
//
// The shaders are AMD's GLSL (MIT, neo/libs/fsr3upscaler), wrapped by shaders/fsr_*.comp. This file is what AMD's C++ part
// (ffx_fsr3upscaler.cpp) does, on NVRHI: the resources, the constants and the order of the passes. The upscaler only, there
// is no frame generation.
//
// Cost when it runs: ten compute passes in place of one, a copy of the view and textures: at 1080p about 95 MB for quality, 175 MB for native. Off
// (r_vkFSR 0, the default) nothing here is made or run and our own upscaler works as before.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkFSR( "r_vkFSR", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: upscale with AMD FSR 3.1 instead of our own upscaler. 0 = off, 1 = native: full resolution, better edges, "
	"2 = quality: 67% per axis, 3 = balanced: 59%, 4 = performance: 50%. With r_vkDynamicResolution the resolution can go down "
	"to half per axis from there", 0, 4, idCmdSystem::ArgCompletion_Integer<0, 4> );
idCVar r_vkFSRSharpness( "r_vkFSRSharpness", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: sharpening of the FSR picture, 0 = none, 1 = most (on top of r_vkSharpen)", 0.0f, 1.0f );

enum {
	FSR_MASK,
	FSR_INPUTS,
	FSR_PREPARE_INPUTS,
	FSR_LUMA_PYRAMID,
	FSR_SHADING_CHANGE_PYRAMID,
	FSR_SHADING_CHANGE,
	FSR_PREPARE_REACTIVITY,
	FSR_LUMA_INSTABILITY,
	FSR_ACCUMULATE,
	FSR_ACCUMULATE_SHARPEN,
	FSR_RCAS,
	FSR_COUNT
};

static const char *vkFsrShaders[FSR_COUNT] = {
	"fsr_mask.comp", "fsr_inputs.comp", "fsr_prepare_inputs.comp", "fsr_luma_pyramid.comp", "fsr_shading_change_pyramid.comp",
	"fsr_shading_change.comp", "fsr_prepare_reactivity.comp", "fsr_luma_instability.comp", "fsr_accumulate.comp",
	"fsr_accumulate_sharpen.comp", "fsr_rcas.comp"
};

// cbFSR3UPSCALER_t in ffx_fsr3upscaler_callbacks_glsl.h (std140)
typedef struct {
	int32_t		renderSize[2], previousRenderSize[2];
	int32_t		upscaleSize[2], previousUpscaleSize[2];
	int32_t		maxRenderSize[2], maxUpscaleSize[2];
	float		deviceToViewDepth[4];
	float		jitter[2], previousJitter[2];
	float		motionVectorScale[2], downscaleFactor[2];
	float		motionVectorJitterCancellation[2], tanHalfFov, jitterSequenceLength;
	float		deltaTime, deltaPreExposure, viewSpaceToMeters, frameIndex;
	float		velocityFactor, reactivenessScale, shadingChangeScale, accumulationAddedPerFrame;
	float		minDisocclusionAccumulation, pad[3];
} vkFsrConstants_t;

// cbSPD_t
typedef struct {
	uint32_t	mips, numWorkGroups, workGroupOffset[2];
	uint32_t	renderSize[2], pad[2];
} vkFsrSpdConstants_t;

typedef struct {
	int32_t		sceneRect[4];
	float		jitter[4];
	float		toPrevious[3][4];
} vkFsrInputParms_t;

typedef struct {
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[2];		// even and odd frames read and write the two halves of the history
	nvrhi::BindingSetDesc			setDescs[2];
} vkFsrPass_t;

typedef struct {
	bool							ready;
	bool							failed;			// don't try (and warn) again every frame
	bool							active;			// this view goes through FSR
	float							detail;			// size of an output pixel in render pixels
	bool							maskMade;		// ... and has a mask of its translucent surfaces
	vkFsrPass_t						passes[FSR_COUNT];
	nvrhi::BufferHandle				constants, spdConstants, rcasConstants;

	int								width, height;				// the window: the largest view after upscaling
	int								renderWidth, renderHeight;	// the largest view before it
	// inputs, render resolution
	nvrhi::TextureHandle			solid, mask, color, depth, motion;
	// kept from frame to frame
	nvrhi::TextureHandle			accumulation[2], luma[2], lumaHistory[2], upscaled[2], frameInfo;
	// within the frame
	nvrhi::TextureHandle			intermediate, shadingChange, newLocks, spdMips, spdAtomic, farthestDepthMip1, dilatedMasks;
	nvrhi::TextureHandle			dilatedDepth, dilatedMotion, previousDepth, noMask;
	nvrhi::ITexture *				output;
	bool							clearTargets;

	int								odd;
	vkFsrConstants_t				c;				// the values of the last frame are part of this one's
	float							lastAxis[3][3];
	float							lastTanX, lastTanY;
} vkFsr_t;

static vkFsr_t vkfsr;

// the largest render resolution per axis, 0 when FSR is off
float VK_Fsr_Scale( void ) {
	static const float scales[5] = { 0.0f, 1.0f, 1.0f / 1.5f, 1.0f / 1.7f, 0.5f };
	return vkfsr.failed ? 0.0f : scales[idMath::ClampInt( 0, 4, r_vkFSR.GetInteger() )];
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_Fsr_Texture( const char *name, int width, int height, nvrhi::Format format, int mips = 1 ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( width, 1 );
	desc.height = Max( height, 1 );
	desc.mipLevels = mips;
	desc.format = format;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

static void VK_Fsr_Fill( int pass, nvrhi::BindingSetDesc &d ) {
	const int read = vkfsr.odd, write = vkfsr.odd ^ 1;
	int srv = 0, uav = 0;
	auto in = [&]( nvrhi::ITexture *t ) { d.addItem( nvrhi::BindingSetItem::Texture_SRV( srv++, t ) ); };
	auto out = [&]( nvrhi::ITexture *t ) { d.addItem( nvrhi::BindingSetItem::Texture_UAV( uav++, t ) ); };
	auto outMips = [&]() {
		for ( int i = 0; i < 6; i++ ) {
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( uav++, vkfsr.spdMips, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet( i, 1, 0, 1 ) ) );
		}
	};

	if ( pass == FSR_MASK ) {
		d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( int32_t ) * 4 ) );
		in( vkr.backColor );
		in( vkfsr.solid );
		out( vkfsr.mask );
		return;
	}
	if ( pass == FSR_INPUTS ) {
		d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkFsrInputParms_t ) ) );
		in( vkr.backColor );
		in( VK_Material_ViewDepth() );
		in( VK_Material_GBuffer( VK_GBUFFER_MOTION ) );
		out( vkfsr.color );
		out( vkfsr.depth );
		out( vkfsr.motion );
		return;
	}

	// AMD's passes: the order of the textures is the one of the defines in the shader
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkfsr.constants ) );
	// the headers have the samplers at the bindings 1000 and 1001, our sampler slots start at 128
	d.addItem( nvrhi::BindingSetItem::Sampler( 872, VK_Sampler( 4 ) ) );	// nearest, clamp (declared, but no pass reads it)
	d.addItem( nvrhi::BindingSetItem::Sampler( 873, VK_Sampler( 13 ) ) );	// linear, clamp
	switch ( pass ) {
		case FSR_PREPARE_INPUTS:
			in( vkfsr.motion );
			in( vkfsr.depth );
			in( vkfsr.color );
			out( vkfsr.dilatedMotion );
			out( vkfsr.dilatedDepth );
			out( vkfsr.previousDepth );
			out( vkfsr.intermediate );		// farthest depth
			out( vkfsr.luma[read] );
			break;
		case FSR_LUMA_PYRAMID:
			d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkfsr.spdConstants ) );
			in( vkfsr.luma[read] );
			in( vkfsr.intermediate );
			out( vkfsr.spdAtomic );
			out( vkfsr.frameInfo );
			outMips();
			out( vkfsr.farthestDepthMip1 );
			break;
		case FSR_SHADING_CHANGE_PYRAMID:
			d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkfsr.spdConstants ) );
			in( vkfsr.luma[read] );
			in( vkfsr.luma[write] );		// last frame's
			in( vkfsr.dilatedMotion );
			in( vkfsr.frameInfo );			// the exposure FSR measures itself
			out( vkfsr.spdAtomic );
			outMips();
			break;
		case FSR_SHADING_CHANGE:
			in( vkfsr.spdMips );
			out( vkfsr.shadingChange );
			break;
		case FSR_PREPARE_REACTIVITY:
			in( vkfsr.previousDepth );
			in( vkfsr.dilatedMotion );
			in( vkfsr.dilatedDepth );
			in( vkfsr.mask );
			in( vkfsr.noMask );				// transparency and composition: we have none
			in( vkfsr.accumulation[read] );
			in( vkfsr.shadingChange );
			in( vkfsr.luma[read] );
			in( vkfsr.frameInfo );
			out( vkfsr.dilatedMasks );
			out( vkfsr.newLocks );
			out( vkfsr.accumulation[write] );
			break;
		case FSR_LUMA_INSTABILITY:
			in( vkfsr.frameInfo );
			in( vkfsr.dilatedMasks );
			in( vkfsr.dilatedMotion );
			in( vkfsr.frameInfo );
			in( vkfsr.lumaHistory[read] );
			in( vkfsr.farthestDepthMip1 );
			in( vkfsr.luma[read] );
			out( vkfsr.lumaHistory[write] );
			out( vkfsr.intermediate );		// luma instability
			break;
		case FSR_ACCUMULATE:
		case FSR_ACCUMULATE_SHARPEN:
			in( vkfsr.frameInfo );
			in( vkfsr.dilatedMasks );
			in( vkfsr.dilatedMotion );
			in( vkfsr.upscaled[read] );
			in( vkfsr.farthestDepthMip1 );
			in( vkfsr.luma[read] );
			in( vkfsr.intermediate );
			in( vkfsr.color );
			out( vkfsr.upscaled[write] );
			out( vkfsr.output );
			out( vkfsr.newLocks );
			break;
		case FSR_RCAS:
			d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkfsr.rcasConstants ) );
			in( vkfsr.frameInfo );
			in( vkfsr.upscaled[write] );
			out( vkfsr.output );
			break;
	}
}

static void VK_Fsr_CreatePipelines( void ) {
	for ( int p = 0; p < FSR_COUNT; p++ ) {
		const vkShaderBinary_t *bin = VK_FindShaderBinary( vkFsrShaders[p] );
		nvrhi::ShaderHandle cs = bin ? vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size ) : nullptr;
		if ( cs ) {
			// only the slots and types of the set count here
			nvrhi::BindingSetDesc probe;
			VK_Fsr_Fill( p, probe );
			nvrhi::BindingLayoutDesc layout;
			layout.visibility = nvrhi::ShaderType::Compute;
			layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
			for ( const nvrhi::BindingSetItem &item : probe.bindings ) {
				if ( item.type == nvrhi::ResourceType::PushConstants ) {
					layout.addItem( nvrhi::BindingLayoutItem::PushConstants( item.slot, item.range.byteSize ) );
					continue;
				}
				nvrhi::BindingLayoutItem li = {};
				li.slot = item.slot;
				li.type = item.type;
				li.size = 1;
				layout.addItem( li );
			}
			vkfsr.passes[p].layout = vkr.device->createBindingLayout( layout );
			nvrhi::ComputePipelineDesc desc;
			desc.CS = cs;
			desc.bindingLayouts = { vkfsr.passes[p].layout };
			vkfsr.passes[p].pipeline = vkr.device->createComputePipeline( desc );
		}
		if ( !vkfsr.passes[p].pipeline ) {
			common->Warning( "Vulkan: FSR pipeline %s failed, our own upscaler is used", vkFsrShaders[p] );
			vkfsr.failed = true;
			return;
		}
	}
	auto constants = []( const char *name, int size ) {
		return vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( size ).setIsConstantBuffer( true ).setDebugName( name )
			.setInitialState( nvrhi::ResourceStates::ConstantBuffer ).setKeepInitialState( true ) );
	};
	vkfsr.constants = constants( "FSR constants", sizeof( vkFsrConstants_t ) );
	vkfsr.spdConstants = constants( "FSR pyramid constants", sizeof( vkFsrSpdConstants_t ) );
	vkfsr.rcasConstants = constants( "FSR sharpening constants", 16 );
	vkfsr.ready = true;
}

static void VK_Fsr_FreeTargets( void ) {
	for ( int p = 0; p < FSR_COUNT; p++ ) {
		for ( int i = 0; i < 2; i++ ) {
			vkfsr.passes[p].sets[i] = nullptr;
			vkfsr.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
		}
	}
	vkfsr.solid = vkfsr.mask = vkfsr.color = vkfsr.depth = vkfsr.motion = vkfsr.frameInfo = nullptr;
	for ( int i = 0; i < 2; i++ ) {
		vkfsr.accumulation[i] = vkfsr.luma[i] = vkfsr.lumaHistory[i] = vkfsr.upscaled[i] = nullptr;
	}
	vkfsr.intermediate = vkfsr.shadingChange = vkfsr.newLocks = vkfsr.spdMips = vkfsr.spdAtomic = nullptr;
	vkfsr.farthestDepthMip1 = vkfsr.dilatedMasks = vkfsr.dilatedDepth = vkfsr.dilatedMotion = vkfsr.previousDepth = vkfsr.noMask = nullptr;
	vkfsr.width = vkfsr.height = vkfsr.renderWidth = vkfsr.renderHeight = 0;
	vkfsr.output = NULL;
}

static void VK_Fsr_EnsureTargets( void ) {
	// as large as the setting allows, so the dynamic resolution can go up and down without making them again
	const int w = Min( (int)( vkr.width * VK_Fsr_Scale() ) + 1, vkr.width ), h = Min( (int)( vkr.height * VK_Fsr_Scale() ) + 1, vkr.height );
	if ( vkfsr.width == vkr.width && vkfsr.height == vkr.height && vkfsr.renderWidth == w && vkfsr.renderHeight == h ) {
		return;
	}
	VK_Fsr_FreeTargets();
	const int halfW = Max( w / 2, 1 ), halfH = Max( h / 2, 1 );
	int mips = 1;
	while ( ( Max( halfW, halfH ) >> mips ) > 0 ) {
		mips++;
	}
	vkfsr.solid = VK_Fsr_Texture( "FSR solid scene", w, h, vkr.backColor->getDesc().format );
	vkfsr.mask = VK_Fsr_Texture( "FSR reactive mask", w, h, nvrhi::Format::R8_UNORM );
	vkfsr.color = VK_Fsr_Texture( "FSR color", w, h, nvrhi::Format::RGBA16_FLOAT );
	vkfsr.depth = VK_Fsr_Texture( "FSR depth", w, h, nvrhi::Format::R32_FLOAT );
	vkfsr.motion = VK_Fsr_Texture( "FSR motion", w, h, nvrhi::Format::RG16_FLOAT );
	for ( int i = 0; i < 2; i++ ) {
		vkfsr.accumulation[i] = VK_Fsr_Texture( "FSR accumulation", w, h, nvrhi::Format::R8_UNORM );
		vkfsr.luma[i] = VK_Fsr_Texture( "FSR luma", w, h, nvrhi::Format::R16_FLOAT );
		vkfsr.lumaHistory[i] = VK_Fsr_Texture( "FSR luma history", w, h, nvrhi::Format::RGBA16_FLOAT );
		vkfsr.upscaled[i] = VK_Fsr_Texture( "FSR upscaled", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
	}
	vkfsr.frameInfo = VK_Fsr_Texture( "FSR frame info", 1, 1, nvrhi::Format::RGBA32_FLOAT );
	vkfsr.intermediate = VK_Fsr_Texture( "FSR intermediate", w, h, nvrhi::Format::R16_FLOAT );
	vkfsr.shadingChange = VK_Fsr_Texture( "FSR shading change", halfW, halfH, nvrhi::Format::R8_UNORM );
	vkfsr.newLocks = VK_Fsr_Texture( "FSR new locks", w, h, nvrhi::Format::R8_UNORM );
	vkfsr.spdMips = VK_Fsr_Texture( "FSR pyramid", halfW, halfH, nvrhi::Format::RG16_FLOAT, mips );
	vkfsr.spdAtomic = VK_Fsr_Texture( "FSR pyramid counter", 1, 1, nvrhi::Format::R32_UINT );
	vkfsr.farthestDepthMip1 = VK_Fsr_Texture( "FSR farthest depth", halfW, halfH, nvrhi::Format::R16_FLOAT );
	vkfsr.dilatedMasks = VK_Fsr_Texture( "FSR dilated masks", w, h, nvrhi::Format::RGBA8_UNORM );
	vkfsr.dilatedDepth = VK_Fsr_Texture( "FSR dilated depth", w, h, nvrhi::Format::R32_FLOAT );
	vkfsr.dilatedMotion = VK_Fsr_Texture( "FSR dilated motion", w, h, nvrhi::Format::RG16_FLOAT );
	vkfsr.previousDepth = VK_Fsr_Texture( "FSR previous depth", w, h, nvrhi::Format::R32_UINT );
	vkfsr.noMask = VK_Fsr_Texture( "FSR no mask", 1, 1, nvrhi::Format::R8_UNORM );
	vkfsr.width = vkr.width;
	vkfsr.height = vkr.height;
	vkfsr.renderWidth = w;
	vkfsr.renderHeight = h;
	vkfsr.clearTargets = true;
}

void VK_Fsr_Shutdown( void ) {
	vkfsr = vkFsr_t();
}

/*
================================================================================================

	Per view

================================================================================================
*/

float VK_Fsr_TextureDetail( void ) {
	return vkfsr.active && VK_Post_Active() ? vkfsr.detail : 1.0f;
}

// Called before the passes of a view that goes through the post chain. False: our own upscaler does it.
bool VK_Fsr_BeginView( int renderWidth, int renderHeight, int outWidth ) {
	vkfsr.active = false;
	vkfsr.maskMade = false;
	if ( VK_Fsr_Scale() <= 0.0f ) {
		if ( vkfsr.width ) {
			VK_Fsr_FreeTargets();	// switched off: the memory goes back (NVRHI keeps what a frame in flight still reads)
		}
		return false;
	}
	if ( !vkfsr.ready ) {
		VK_Fsr_CreatePipelines();
		if ( !vkfsr.ready ) {
			return false;
		}
	}
	// the pyramid needs six levels below half the resolution
	if ( renderWidth < 128 || renderHeight < 128 ) {
		return false;
	}
	VK_Fsr_EnsureTargets();
	if ( renderWidth > vkfsr.renderWidth || renderHeight > vkfsr.renderHeight ) {
		return false;	// the resolution hasn't followed a new setting yet
	}
	vkfsr.active = true;
	vkfsr.detail = Min( (float)renderWidth / outWidth, 1.0f );
	return true;
}

static bool VK_Fsr_Dispatch( nvrhi::ICommandList *cmd, int pass, int groupsX, int groupsY, const void *push = NULL, int pushBytes = 0 ) {
	vkFsrPass_t &p = vkfsr.passes[pass];
	nvrhi::BindingSetDesc desc;
	VK_Fsr_Fill( pass, desc );
	if ( !p.sets[vkfsr.odd] || p.setDescs[vkfsr.odd] != desc ) {
		for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
			if ( item.type != nvrhi::ResourceType::PushConstants && !item.resourceHandle ) {
				return false;
			}
		}
		p.sets[vkfsr.odd] = vkr.device->createBindingSet( desc, p.layout );
		p.setDescs[vkfsr.odd] = desc;
	}
	nvrhi::ComputeState state;
	state.pipeline = p.pipeline;
	state.bindings = { p.sets[vkfsr.odd] };
	cmd->setComputeState( state );
	if ( push ) {
		cmd->setPushConstants( push, pushBytes );
	}
	cmd->dispatch( groupsX, groupsY );
	return true;
}

// the scene before anything translucent is drawn over it
void VK_Fsr_KeepSolidScene( nvrhi::ICommandList *cmd ) {
	if ( !vkfsr.active || !VK_Post_Active() ) {
		return;		// also in the views of mirrors and screens, which don't go through the upscaler
	}
	int rect[4];
	VK_Post_SceneRect( rect );
	cmd->copyTexture( vkfsr.solid, nvrhi::TextureSlice().setWidth( rect[2] ).setHeight( rect[3] ).setDepth( 1 ),
		vkr.backColor, nvrhi::TextureSlice().setOrigin( rect[0], rect[1] ).setWidth( rect[2] ).setHeight( rect[3] ).setDepth( 1 ) );
	vkfsr.maskMade = true;
}

// after the translucent surfaces, before the fog lights: fog covers the solid scene and moves with it
void VK_Fsr_MaskTranslucent( nvrhi::ICommandList *cmd ) {
	if ( !vkfsr.active || !vkfsr.maskMade || !VK_Post_Active() ) {
		return;
	}
	int rect[4];
	VK_Post_SceneRect( rect );
	vkfsr.maskMade = VK_Fsr_Dispatch( cmd, FSR_MASK, ( rect[2] + 7 ) / 8, ( rect[3] + 7 ) / 8, rect, sizeof( rect ) );
}

// Upscales the view into output (from texel 0 on). reset: there is no usable last frame. False when nothing was written.
bool VK_Fsr_Upscale( nvrhi::ICommandList *cmd, const viewDef_t *view, nvrhi::ITexture *output, int outWidth, int outHeight,
					 const float jitter[2], const float previousJitter[2], float frameTime, bool reset ) {
	if ( !vkfsr.active ) {
		return false;
	}
	vkfsr.active = false;
	vkfsr.output = output;
	vkfsr.odd ^= 1;

	vkFsrInputParms_t in;
	memset( &in, 0, sizeof( in ) );
	VK_Post_SceneRect( in.sceneRect );
	const int renderW = in.sceneRect[2], renderH = in.sceneRect[3];
	const float nearPlane = Max( r_znear.GetFloat(), 0.1f );
	in.jitter[0] = jitter[0] - previousJitter[0];
	in.jitter[1] = jitter[1] - previousJitter[1];
	in.jitter[2] = nearPlane;

	// where the sky was: this frame's directions of view, seen with last frame's axes
	const idMat3 &axis = view->renderView.viewaxis;		// forward, left, up
	const float tanX = tanf( DEG2RAD( view->renderView.fov_x ) * 0.5f );
	const float tanY = tanf( DEG2RAD( view->renderView.fov_y ) * 0.5f );
	if ( reset ) {
		for ( int i = 0; i < 3; i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				vkfsr.lastAxis[i][j] = axis[i][j];
			}
		}
		vkfsr.lastTanX = tanX;
		vkfsr.lastTanY = tanY;
	}
	const idVec3 column[3] = { axis[1] * ( -2.0f * tanX ), axis[2] * ( -2.0f * tanY ), axis[0] + axis[1] * tanX + axis[2] * tanY };
	for ( int i = 0; i < 3; i++ ) {
		const float *f = vkfsr.lastAxis[0], *l = vkfsr.lastAxis[1], *u = vkfsr.lastAxis[2];
		const float w = column[i][0] * f[0] + column[i][1] * f[1] + column[i][2] * f[2];
		const float left = column[i][0] * l[0] + column[i][1] * l[1] + column[i][2] * l[2];
		const float up = column[i][0] * u[0] + column[i][1] * u[1] + column[i][2] * u[2];
		in.toPrevious[0][i] = 0.5f * w - 0.5f * left / vkfsr.lastTanX;
		in.toPrevious[1][i] = 0.5f * w - 0.5f * up / vkfsr.lastTanY;
		in.toPrevious[2][i] = w;
	}
	for ( int i = 0; i < 3; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			vkfsr.lastAxis[i][j] = axis[i][j];
		}
	}
	vkfsr.lastTanX = tanX;
	vkfsr.lastTanY = tanY;

	// the constants (fsr3upscalerDispatch in AMD's ffx_fsr3upscaler.cpp)
	vkFsrConstants_t &c = vkfsr.c;
	reset = reset || vkfsr.clearTargets;
	c.previousRenderSize[0] = reset ? renderW : c.renderSize[0];
	c.previousRenderSize[1] = reset ? renderH : c.renderSize[1];
	c.previousUpscaleSize[0] = reset ? outWidth : c.upscaleSize[0];
	c.previousUpscaleSize[1] = reset ? outHeight : c.upscaleSize[1];
	c.previousJitter[0] = reset ? jitter[0] * renderW : c.jitter[0];
	c.previousJitter[1] = reset ? jitter[1] * renderH : c.jitter[1];
	c.renderSize[0] = renderW;
	c.renderSize[1] = renderH;
	c.upscaleSize[0] = outWidth;
	c.upscaleSize[1] = outHeight;
	c.maxRenderSize[0] = vkfsr.renderWidth;
	c.maxRenderSize[1] = vkfsr.renderHeight;
	c.maxUpscaleSize[0] = vkfsr.width;
	c.maxUpscaleSize[1] = vkfsr.height;
	c.jitter[0] = jitter[0] * renderW;
	c.jitter[1] = jitter[1] * renderH;
	// view depth = near / ( device depth - ( -epsilon ) ): reversed, infinitely far away at 0
	c.deviceToViewDepth[0] = -1.192092896e-07f;
	c.deviceToViewDepth[1] = nearPlane;
	c.deviceToViewDepth[2] = tanX;
	c.deviceToViewDepth[3] = tanY;
	c.motionVectorScale[0] = c.motionVectorScale[1] = 1.0f;		// fsr_inputs.comp writes uv
	c.downscaleFactor[0] = (float)renderW / outWidth;
	c.downscaleFactor[1] = (float)renderH / outHeight;
	c.tanHalfFov = tanX;
	const float ratio = (float)outWidth / renderW;
	c.jitterSequenceLength = (float)idMath::ClampInt( 8, 32, (int)( 8.0f * ratio * ratio + 0.5f ) );	// as VK_Post_BeginView
	c.deltaTime = idMath::ClampFloat( 0.0f, 1.0f, frameTime );
	c.deltaPreExposure = 1.0f;
	c.viewSpaceToMeters = 0.0254f;		// a unit is an inch
	c.frameIndex = reset ? 0.0f : c.frameIndex + 1.0f;
	c.velocityFactor = c.reactivenessScale = c.shadingChangeScale = 1.0f;
	c.accumulationAddedPerFrame = 1.0f / 3.0f;
	c.minDisocclusionAccumulation = -1.0f / 3.0f;
	cmd->writeBuffer( vkfsr.constants, &c, sizeof( c ) );

	const int tilesX = ( renderW + 63 ) / 64, tilesY = ( renderH + 63 ) / 64;
	vkFsrSpdConstants_t spd;
	memset( &spd, 0, sizeof( spd ) );
	spd.numWorkGroups = tilesX * tilesY;
	while ( spd.mips < 12 && ( Max( renderW, renderH ) >> ( spd.mips + 1 ) ) > 0 ) {
		spd.mips++;
	}
	spd.renderSize[0] = renderW;
	spd.renderSize[1] = renderH;
	cmd->writeBuffer( vkfsr.spdConstants, &spd, sizeof( spd ) );

	const float sharpness = r_vkFSRSharpness.GetFloat();
	const bool sharpen = sharpness > 0.0f;
	if ( sharpen ) {
		// 0 is the strongest, every 1 halves it. The second value is the same as two halves, for 16 bit shaders: not ours
		union { float f; uint32_t u; } linear;
		linear.f = idMath::Pow( 2.0f, -( 2.0f - 2.0f * sharpness ) );
		const uint32_t rcas[4] = { linear.u, 0, 0, 0 };
		cmd->writeBuffer( vkfsr.rcasConstants, rcas, sizeof( rcas ) );
	}

	const nvrhi::Color zero( 0.0f );
	if ( vkfsr.clearTargets ) {
		for ( int i = 0; i < 2; i++ ) {
			cmd->clearTextureFloat( vkfsr.luma[i], nvrhi::AllSubresources, zero );
			cmd->clearTextureFloat( vkfsr.lumaHistory[i], nvrhi::AllSubresources, zero );
			cmd->clearTextureFloat( vkfsr.upscaled[i], nvrhi::AllSubresources, zero );
		}
		cmd->clearTextureFloat( vkfsr.noMask, nvrhi::AllSubresources, zero );
		vkfsr.clearTargets = false;
	}
	if ( reset ) {
		cmd->clearTextureFloat( vkfsr.accumulation[vkfsr.odd], nvrhi::AllSubresources, zero );
		cmd->clearTextureFloat( vkfsr.frameInfo, nvrhi::AllSubresources, nvrhi::Color( -1.0f, 1.0f, 0.0f, 0.0f ) );
	}
	if ( !vkfsr.maskMade ) {
		cmd->clearTextureFloat( vkfsr.mask, nvrhi::AllSubresources, zero );
	}
	cmd->clearTextureUInt( vkfsr.previousDepth, nvrhi::AllSubresources, 0 );
	cmd->clearTextureUInt( vkfsr.spdAtomic, nvrhi::AllSubresources, 0 );
	cmd->clearTextureFloat( vkfsr.spdMips, nvrhi::AllSubresources, zero );

	const int srcX = ( renderW + 7 ) / 8, srcY = ( renderH + 7 ) / 8;
	const int dstX = ( outWidth + 7 ) / 8, dstY = ( outHeight + 7 ) / 8;
	bool ok = VK_Fsr_Dispatch( cmd, FSR_INPUTS, srcX, srcY, &in, sizeof( in ) );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_PREPARE_INPUTS, srcX, srcY );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_LUMA_PYRAMID, tilesX, tilesY );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_SHADING_CHANGE_PYRAMID, tilesX, tilesY );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_SHADING_CHANGE, ( renderW / 2 + 7 ) / 8, ( renderH / 2 + 7 ) / 8 );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_PREPARE_REACTIVITY, srcX, srcY );
	ok = ok && VK_Fsr_Dispatch( cmd, FSR_LUMA_INSTABILITY, srcX, srcY );
	ok = ok && VK_Fsr_Dispatch( cmd, sharpen ? FSR_ACCUMULATE_SHARPEN : FSR_ACCUMULATE, dstX, dstY );
	if ( ok && sharpen ) {
		ok = VK_Fsr_Dispatch( cmd, FSR_RCAS, ( outWidth + 15 ) / 16, ( outHeight + 15 ) / 16 );
	}
	return ok;
}
// End of Code Modification - FSR Upscaling ///////////////////////////////////////////////////////////////
