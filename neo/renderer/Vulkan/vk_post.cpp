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

// Code Modification - Vulkan Renderer Stage 9 ////////////////////////////////////////////////////////
//
// Resolve and post-processing of the Vulkan renderer (r_vkPost).
//
// The main 3D view of the frame (the history view) is drawn at render resolution (dynamic resolution) into
// the bottom left corner of its area of the window framebuffer, which is RGBA16F, with a sub pixel jitter
// (Halton 2, 3) in its projection. After all of the view's surfaces (the lit image, forward translucent
// surfaces, fog lights, the post process surfaces such as heat haze) these passes run on the frame's
// command list and write the view's whole area at output resolution:
//
//   TAA / upscale   3x3 reconstruction of the jittered samples at the output pixel, history reprojected by
//                   the motion vectors of the G-buffer (Catmull-Rom) and clipped to the samples' variance
//   motion blur     along the motion vectors, camera and objects (r_vkMotionBlur)
//   exposure        log average luminance of the image, adapted over time (r_vkAutoExposure), or manual
//   bloom           dual Kawase down and up chain with a soft threshold (r_vkBloom)
//   tone map        chromatic aberration, exposure, bloom, vignette, ACES (Narkowicz) or clamp, saturation
//                   and contrast
//   final           contrast adaptive sharpening, film grain and dither, drawn into the view's area
//
// Subviews (mirrors, cameras) and the GUI 3D views keep the output resolution path without post. The 2D
// GUI drawn after the view (HUD, menus) is at full output resolution over the result. Depth of field,
// HDR10 output, FSR and color grading LUT files are later work.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkPost( "r_vkPost", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"temporal upscaling and post-processing of the main 3D view (Vulkan)" );
idCVar r_vkTAA( "r_vkTAA", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"temporal anti-aliasing and upscaling (jittered frames accumulated); 0 = spatial upscale only" );
idCVar r_vkTAAFeedback( "r_vkTAAFeedback", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of the new frame in the temporal accumulation (smaller = smoother, more ghosting)", 0.02f, 1.0f );
idCVar r_vkMotionBlur( "r_vkMotionBlur", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"motion blur shutter (share of a frame's motion, 0 = off)", 0.0f, 2.0f );
idCVar r_vkMotionBlurMax( "r_vkMotionBlurMax", "32", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"longest motion blur streak in output pixels", 1.0f, 128.0f );
idCVar r_vkMotionBlurSamples( "r_vkMotionBlurSamples", "12", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"motion blur samples per pixel", 4, 32 );
idCVar r_vkExposure( "r_vkExposure", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "manual exposure (scale before tone mapping)" );
idCVar r_vkAutoExposure( "r_vkAutoExposure", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "eye adaptation to the scene's average luminance" );
idCVar r_vkExposureKey( "r_vkExposureKey", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "average luminance auto exposure aims for" );
idCVar r_vkExposureMin( "r_vkExposureMin", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "smallest auto exposure" );
// Code Modification - Vulkan Renderer Doom Look: eye adaptation may darken bright scenes but never brightens
// a dark room above how the level was lit (4 turned Doom 3's dark corridors into grey ones)
idCVar r_vkExposureMax( "r_vkExposureMax", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "largest auto exposure (above 1 brightens dark scenes)" );
// End of Code Modification - Vulkan Renderer Doom Look
idCVar r_vkExposureSpeed( "r_vkExposureSpeed", "1.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "auto exposure adaptation speed (per second)" );
idCVar r_vkBloom( "r_vkBloom", "0.15", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "bloom intensity (0 = off)", 0.0f, 4.0f );
idCVar r_vkBloomThreshold( "r_vkBloomThreshold", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "brightness where bloom starts" );
idCVar r_vkBloomKnee( "r_vkBloomKnee", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "softness of the bloom threshold" );
// Code Modification - Vulkan Renderer Doom Look: the scene is in Doom 3's gamma space, where the ACES fit lifts
// the mid tones by about half (0.18 becomes 0.28) and washes out the dark. Mode 2 keeps every value below the
// knee as the old renderer showed it and only rolls the overbright highlights off; it is the default.
idCVar r_vkToneMap( "r_vkToneMap", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"tone mapping: 0 = clamp, 1 = ACES filmic (brighter mid tones), 2 = Doom 3 (unchanged below r_vkToneMapKnee, "
	"highlights rolled off)", 0, 2 );
idCVar r_vkToneMapKnee( "r_vkToneMapKnee", "0.8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkToneMap 2: brightness where the highlight roll off starts", 0.5f, 1.0f );
// Configs archive every cvar, so a changed default would never reach an existing config: this version moves
// the look cvars of older configs to the new defaults once.
static idCVar r_vkLookVersion( "r_vkLookVersion", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the default look settings this config was moved to" );
extern idCVar r_vkGIIntensity;
extern idCVar r_vkShadowSoftness;
extern idCVar r_vkDynResMin;	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
// End of Code Modification - Vulkan Renderer Doom Look
idCVar r_vkChromaticAberration( "r_vkChromaticAberration", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "chromatic aberration strength", 0.0f, 4.0f );
idCVar r_vkVignette( "r_vkVignette", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "vignette strength", 0.0f, 2.0f );
idCVar r_vkSaturation( "r_vkSaturation", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "color saturation after tone mapping", 0.0f, 2.0f );
idCVar r_vkContrast( "r_vkContrast", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "contrast after tone mapping", 0.5f, 2.0f );
idCVar r_vkFilmGrain( "r_vkFilmGrain", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "film grain strength", 0.0f, 1.0f );
idCVar r_vkSharpen( "r_vkSharpen", "0.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "contrast adaptive sharpening (0 = off)", 0.0f, 1.0f );

extern idCVar r_vkShowVisBuffer;
extern idCVar r_vkShowGBuffer;
extern idCVar r_vkShowLighting;

static const int VK_POST_BLOOM_MIPS = 6;

// std140, mirrors PostConstants in post_common.glsl
typedef struct {
	int32_t		sceneRect[4];
	int32_t		outRect[4];
	float		jitter[4];
	float		taa[4];
	float		motionBlur[4];
	float		exposure[4];
	float		exposure2[4];
	float		bloom[4];
	float		lens[4];
	float		film[4];
	float		sizes[4];
} vkPostConstants_t;

// push constants of the bloom passes (post_bloom_down / up)
typedef struct {
	int32_t		destSize[2];
	int32_t		level;
	int32_t		pad;
	float		sourceScale[2];
	float		sourceTexel[2];
} vkBloomParms_t;

enum {
	PP_TAA,
	PP_MOTION_BLUR,
	PP_EXPOSURE,
	PP_BLOOM_DOWN,		// one set per level
	PP_BLOOM_UP,		// one set per level
	PP_TONEMAP,
	PP_COUNT
};

typedef struct {
	const char *					shader;
	int								pushBytes;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_POST_BLOOM_MIPS];
	nvrhi::BindingSetDesc			setDescs[VK_POST_BLOOM_MIPS];
} vkPostPass_t;

static struct {
	bool							initialized;
	vkPostPass_t					passes[PP_COUNT];
	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				exposure;
	bool							clearExposure;

	// final pass (graphics, into the window framebuffer)
	nvrhi::ShaderHandle				finalVS, finalPS;
	nvrhi::BindingLayoutHandle		finalLayout;
	nvrhi::GraphicsPipelineHandle	finalPipeline;
	nvrhi::IFramebuffer *			finalPipelineFor;
	nvrhi::BindingSetHandle			finalSet;
	nvrhi::BindingSetDesc			finalSetDesc;

	// output resolution targets (window size)
	nvrhi::TextureHandle			history[2], blurred, toned, bloomDown, bloomUp;
	int								targetWidth, targetHeight;

	// this view
	bool							active;
	int								sceneRect[4];		// top down
	int								outRect[4];			// top down
	float							jitter[2];			// render uv, top down
	int								current;			// history[current] is written this frame
	bool							useBlur;			// motion blur runs: later passes read its output
	int								bloomLevels;

	// history
	bool							haveHistory;
	uint64_t						historySerial;		// frame that wrote history[current ^ 1]
	int								historyOut[2];
	float							prevJitter[2];
	int								jitterIndex;
	int								lastTime;
} vkpp;

/*
================================================================================================

	Binding sets

================================================================================================
*/

static nvrhi::TextureSubresourceSet VK_Post_Mip( int mip ) {
	return nvrhi::TextureSubresourceSet( mip, 1, 0, 1 );
}

static void VK_Post_Common( nvrhi::BindingSetDesc &d, int pushBytes ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( 13 ) ) );	// linear, clamp
	if ( pushBytes > 0 ) {
		d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, pushBytes ) );
	}
}

// the input of the exposure, bloom and tone map passes: motion blur's output, or the TAA output
static nvrhi::ITexture *VK_Post_Image( void ) {
	return vkpp.useBlur ? vkpp.blurred.Get() : vkpp.history[vkpp.current].Get();
}

static void VK_Post_Fill( int pass, int level, nvrhi::BindingSetDesc &d ) {
	VK_Post_Common( d, vkpp.passes[pass].pushBytes );
	switch ( pass ) {
		case PP_TAA:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkr.backColor ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkpp.history[vkpp.current ^ 1] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.history[vkpp.current] ) );
			break;
		case PP_MOTION_BLUR:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.history[vkpp.current] ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_ViewDepth() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.blurred ) );
			break;
		case PP_EXPOSURE:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkpp.exposure ) );
			break;
		case PP_BLOOM_DOWN:
			if ( level == 0 ) {
				d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			} else {
				d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level - 1 ) ) );
			}
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 1, vkpp.exposure ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			break;
		case PP_BLOOM_UP:
			// level: the level written; the first up step reads the smallest downsample
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, level + 1 >= vkpp.bloomLevels - 1 ? vkpp.bloomDown : vkpp.bloomUp,
				nvrhi::Format::UNKNOWN, VK_Post_Mip( Min( level + 1, VK_POST_BLOOM_MIPS - 1 ) ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.bloomUp, nvrhi::Format::UNKNOWN, VK_Post_Mip( level ) ) );
			break;
		case PP_TONEMAP:
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, VK_Post_Image() ) );
			d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, level ? vkpp.bloomUp : vkpp.bloomDown, nvrhi::Format::UNKNOWN, VK_Post_Mip( 0 ) ) );
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 2, vkpp.exposure ) );
			d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkpp.toned ) );
			break;
	}
}

// the binding layout from a set description: only the slots and types matter (as in vk_reflections.cpp)
static nvrhi::BindingLayoutDesc VK_Post_LayoutFromSet( const nvrhi::BindingSetDesc &set, nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = visibility;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( const nvrhi::BindingSetItem &item : set.bindings ) {
		if ( item.type == nvrhi::ResourceType::PushConstants ) {
			desc.addItem( nvrhi::BindingLayoutItem::PushConstants( item.slot, item.range.byteSize ) );
			continue;
		}
		nvrhi::BindingLayoutItem li = {};
		li.slot = item.slot;
		li.type = item.type;
		li.size = 1;
		desc.addItem( li );
	}
	return desc;
}

static nvrhi::IBindingSet *VK_Post_Set( int pass, int level ) {
	vkPostPass_t &p = vkpp.passes[pass];
	nvrhi::BindingSetDesc desc;
	VK_Post_Fill( pass, level, desc );
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( item.type != nvrhi::ResourceType::PushConstants && !item.resourceHandle ) {
			return NULL;
		}
	}
	if ( !p.sets[level] || p.setDescs[level] != desc ) {
		p.sets[level] = vkr.device->createBindingSet( desc, p.layout );
		p.setDescs[level] = desc;
	}
	return p.sets[level];
}

static void VK_Post_ForgetSets( void ) {
	for ( int p = 0; p < PP_COUNT; p++ ) {
		for ( int i = 0; i < VK_POST_BLOOM_MIPS; i++ ) {
			vkpp.passes[p].sets[i] = nullptr;
			vkpp.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
		}
	}
	vkpp.finalSet = nullptr;
	vkpp.finalSetDesc = nvrhi::BindingSetDesc();
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_Post_Shader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

static void VK_Post_SetupPass( int index, const char *shader, int pushBytes ) {
	vkPostPass_t &pass = vkpp.passes[index];
	pass.shader = shader;
	pass.pushBytes = pushBytes;
	nvrhi::ShaderHandle cs = VK_Post_Shader( shader, nvrhi::ShaderType::Compute );
	// the layout comes from a description of the set (resources may not exist yet: only slots and types count)
	nvrhi::BindingSetDesc probe;
	VK_Post_Fill( index, 1, probe );
	pass.layout = vkr.device->createBindingLayout( VK_Post_LayoutFromSet( probe, nvrhi::ShaderType::Compute ) );
	pass.pipeline = cs ? vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( cs ).addBindingLayout( pass.layout ) ) : nullptr;
}

void VK_Post_Init( void ) {
	// Code Modification - Vulkan Renderer Doom Look: one time move of older configs to the darker defaults
	if ( r_vkLookVersion.GetInteger() < 1 ) {
		r_vkToneMap.SetInteger( 2 );
		r_vkGIIntensity.SetFloat( 0.4f );
		r_vkShadowSoftness.SetFloat( 4.0f );
		r_vkExposureMax.SetFloat( 1.0f );
		r_vkLookVersion.SetInteger( 1 );
		common->Printf( "Vulkan: look settings moved to the Doom 3 defaults (r_vkToneMap 2, r_vkGIIntensity 0.4, r_vkShadowSoftness 4, r_vkExposureMax 1)\n" );
	}
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix: version 2 raises the smallest dynamic
	// resolution scale to 0.75 (half resolution read as a depth of field blur)
	if ( r_vkLookVersion.GetInteger() < 2 ) {
		if ( r_vkDynResMin.GetFloat() < 0.75f ) {
			r_vkDynResMin.SetFloat( 0.75f );
		}
		r_vkLookVersion.SetInteger( 2 );
	}
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	// End of Code Modification - Vulkan Renderer Doom Look
	memset( vkpp.sceneRect, 0, sizeof( vkpp.sceneRect ) );
	vkpp.initialized = false;
	vkpp.active = false;
	vkpp.haveHistory = false;
	vkpp.historySerial = 0;
	vkpp.current = 0;
	vkpp.jitterIndex = 0;
	vkpp.lastTime = 0;
	vkpp.targetWidth = vkpp.targetHeight = 0;
	vkpp.finalPipelineFor = NULL;
	vkpp.useBlur = false;
	vkpp.bloomLevels = 0;

	vkpp.constants = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( sizeof( vkPostConstants_t ) ).setIsConstantBuffer( true )
		.setDebugName( "post constants" ).setInitialState( nvrhi::ResourceStates::ConstantBuffer ).setKeepInitialState( true ) );
	vkpp.exposure = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( 16 ).setStructStride( 16 ).setCanHaveUAVs( true )
		.setDebugName( "exposure" ).setInitialState( nvrhi::ResourceStates::ShaderResource ).setKeepInitialState( true ) );
	vkpp.clearExposure = true;

	VK_Post_SetupPass( PP_TAA, "post_taa.comp", 0 );
	VK_Post_SetupPass( PP_MOTION_BLUR, "post_motionblur.comp", 0 );
	VK_Post_SetupPass( PP_EXPOSURE, "post_exposure.comp", 0 );
	VK_Post_SetupPass( PP_BLOOM_DOWN, "post_bloom_down.comp", sizeof( vkBloomParms_t ) );
	VK_Post_SetupPass( PP_BLOOM_UP, "post_bloom_up.comp", sizeof( vkBloomParms_t ) );
	VK_Post_SetupPass( PP_TONEMAP, "post_tonemap.comp", 16 );
	for ( int p = 0; p < PP_COUNT; p++ ) {
		if ( !vkpp.passes[p].pipeline ) {
			common->Warning( "Vulkan: post pipeline %s failed, post-processing is off", vkpp.passes[p].shader );
			return;
		}
	}

	vkpp.finalVS = VK_Post_Shader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkpp.finalPS = VK_Post_Shader( "post_final.frag", nvrhi::ShaderType::Pixel );
	nvrhi::BindingSetDesc probe;
	probe.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	probe.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, NULL ) );
	vkpp.finalLayout = vkr.device->createBindingLayout( VK_Post_LayoutFromSet( probe, nvrhi::ShaderType::Pixel ) );
	if ( !vkpp.finalVS || !vkpp.finalPS || !vkpp.finalLayout ) {
		common->Warning( "Vulkan: post_final.frag failed, post-processing is off" );
		return;
	}
	vkpp.initialized = true;
}

void VK_Post_Shutdown( void ) {
	vkpp.initialized = false;
	vkpp.active = false;
	VK_Post_ForgetSets();
	for ( int p = 0; p < PP_COUNT; p++ ) {
		vkpp.passes[p].pipeline = nullptr;
		vkpp.passes[p].layout = nullptr;
	}
	vkpp.finalPipeline = nullptr;
	vkpp.finalPipelineFor = NULL;
	vkpp.finalLayout = nullptr;
	vkpp.finalVS = vkpp.finalPS = nullptr;
	vkpp.constants = vkpp.exposure = nullptr;
	vkpp.history[0] = vkpp.history[1] = vkpp.blurred = vkpp.toned = vkpp.bloomDown = vkpp.bloomUp = nullptr;
	vkpp.targetWidth = vkpp.targetHeight = 0;
	vkpp.haveHistory = false;
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_Post_Texture( const char *name, int width, int height, int mips ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( width, 1 );
	desc.height = Max( height, 1 );
	desc.mipLevels = mips;
	desc.format = nvrhi::Format::RGBA16_FLOAT;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

static void VK_Post_EnsureTargets( void ) {
	if ( vkpp.history[0] && vkpp.targetWidth == vkr.width && vkpp.targetHeight == vkr.height ) {
		return;
	}
	vkpp.history[0] = VK_Post_Texture( "post history 0", vkr.width, vkr.height, 1 );
	vkpp.history[1] = VK_Post_Texture( "post history 1", vkr.width, vkr.height, 1 );
	vkpp.blurred = VK_Post_Texture( "motion blur", vkr.width, vkr.height, 1 );
	vkpp.toned = VK_Post_Texture( "tone mapped", vkr.width, vkr.height, 1 );
	vkpp.bloomDown = VK_Post_Texture( "bloom down", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, VK_POST_BLOOM_MIPS );
	vkpp.bloomUp = VK_Post_Texture( "bloom up", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, VK_POST_BLOOM_MIPS );
	vkpp.targetWidth = vkr.width;
	vkpp.targetHeight = vkr.height;
	vkpp.haveHistory = false;
}

// size of a bloom mip level's texture, and the part of it this view uses
static void VK_Post_BloomLevel( int level, int *texW, int *texH, int *usedW, int *usedH ) {
	*texW = Max( 1, ( ( vkr.width + 1 ) / 2 ) >> level );
	*texH = Max( 1, ( ( vkr.height + 1 ) / 2 ) >> level );
	*usedW = Min( Max( 1, vkpp.outRect[2] >> ( level + 1 ) ), *texW );
	*usedH = Min( Max( 1, vkpp.outRect[3] >> ( level + 1 ) ), *texH );
}

/*
================================================================================================

	Per view

================================================================================================
*/

static float VK_Post_Halton( int index, int base ) {
	float f = 1.0f, r = 0.0f;
	while ( index > 0 ) {
		f /= base;
		r += f * ( index % base );
		index /= base;
	}
	return r;
}

bool VK_Post_Active( void ) {
	return vkpp.active;
}

void VK_Post_SceneRect( int rect[4] ) {
	memcpy( rect, vkpp.sceneRect, sizeof( vkpp.sceneRect ) );
}

bool VK_Post_BeginView( const viewDef_t *view, bool historyView ) {
	vkpp.active = false;
	if ( !vkpp.initialized || !historyView || !r_vkPost.GetBool() || r_vkShowVisBuffer.GetInteger() != 0
		|| r_vkShowGBuffer.GetInteger() != 0 || r_vkShowLighting.GetInteger() != 0 ) {
		vkpp.haveHistory = false;
		return false;
	}
	VK_Post_EnsureTargets();

	const idScreenRect &vp = view->viewport;
	int viewW = vp.x2 + 1 - vp.x1, viewH = vp.y2 + 1 - vp.y1;
	if ( viewW <= 0 || viewH <= 0 ) {
		return false;
	}
	int renderW, renderH;
	VK_Graph_RenderSize( viewW, viewH, &renderW, &renderH );
	renderW = Min( renderW, viewW );
	renderH = Min( renderH, viewH );

	// output: the view's area; scene: its bottom left corner at render resolution (top down rows)
	nvrhi::Rect rect = VK_GLRectToTopDown( vp.x1, vp.y1, viewW, viewH, vkr.height );
	vkpp.outRect[0] = rect.minX;
	vkpp.outRect[1] = rect.minY;
	vkpp.outRect[2] = rect.maxX - rect.minX;
	vkpp.outRect[3] = rect.maxY - rect.minY;
	vkpp.sceneRect[0] = rect.minX;
	vkpp.sceneRect[1] = rect.maxY - renderH;
	vkpp.sceneRect[2] = renderW;
	vkpp.sceneRect[3] = renderH;

	// history from the frame before, at the same output size
	vkpp.current ^= 1;
	bool historyValid = vkpp.haveHistory && vkpp.historySerial + 1 == vkr.frameSerial
		&& vkpp.historyOut[0] == vkpp.outRect[2] && vkpp.historyOut[1] == vkpp.outRect[3];

	// the jitter: Halton (2, 3) over 8 frames per render pixel, scaled up when the render resolution is low
	// so every output pixel keeps getting samples
	float jx = 0.0f, jy = 0.0f;
	if ( r_vkTAA.GetBool() ) {
		float ratio = (float)viewW / renderW;
		int phases = idMath::ClampInt( 8, 32, (int)( 8.0f * ratio * ratio + 0.5f ) );
		vkpp.jitterIndex = ( vkpp.jitterIndex % phases ) + 1;
		jx = VK_Post_Halton( vkpp.jitterIndex, 2 ) - 0.5f;
		jy = VK_Post_Halton( vkpp.jitterIndex, 3 ) - 0.5f;
	} else {
		historyValid = false;
	}
	vkpp.prevJitter[0] = historyValid ? vkpp.prevJitter[0] : jx / renderW;
	vkpp.prevJitter[1] = historyValid ? vkpp.prevJitter[1] : jy / renderH;
	vkpp.jitter[0] = jx / renderW;
	vkpp.jitter[1] = jy / renderH;
	vkpp.haveHistory = historyValid;

	// OpenGL projection, column major: ndc x moves by +2 jitter.x, ndc y (up) by -2 jitter.y (top down uv);
	// everything that draws the view (visibility buffer, forward surfaces, motion vectors) reads this matrix
	float *proj = const_cast<viewDef_t *>( view )->projectionMatrix;
	proj[8] -= 2.0f * vkpp.jitter[0];
	proj[9] += 2.0f * vkpp.jitter[1];

	vkpp.active = true;
	return true;
}

static void VK_Post_Dispatch( nvrhi::ICommandList *cmd, int pass, int level, int width, int height, int groupSize,
							  const void *push = NULL, int pushBytes = 0 ) {
	nvrhi::IBindingSet *set = VK_Post_Set( pass, level );
	if ( !set ) {
		return;
	}
	nvrhi::ComputeState state;
	state.pipeline = vkpp.passes[pass].pipeline;
	state.bindings = { set };
	cmd->setComputeState( state );
	if ( push ) {
		cmd->setPushConstants( push, pushBytes );
	}
	cmd->dispatch( ( width + groupSize - 1 ) / groupSize, ( height + groupSize - 1 ) / groupSize );
}

void VK_Post_Resolve( nvrhi::ICommandList *cmd, bool lit ) {
	if ( !vkpp.active ) {
		return;
	}
	vkpp.active = false;
	if ( !VK_Material_ViewDepth() || !VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) {
		return;
	}
	if ( vkpp.clearExposure ) {
		cmd->clearBufferUInt( vkpp.exposure, 0 );
		vkpp.clearExposure = false;
	}

	int outW = vkpp.outRect[2], outH = vkpp.outRect[3];
	// bloom levels while the smallest stays at least 2 pixels
	int bloomLevels = 0;
	if ( r_vkBloom.GetFloat() > 0.0f ) {
		while ( bloomLevels < VK_POST_BLOOM_MIPS && ( outW >> ( bloomLevels + 1 ) ) >= 2 && ( outH >> ( bloomLevels + 1 ) ) >= 2 ) {
			bloomLevels++;
		}
	}

	// frame time for the exposure adaptation
	int now = Sys_Milliseconds();
	float frameTime = vkpp.lastTime ? Min( ( now - vkpp.lastTime ) * 0.001f, 0.25f ) : 0.0f;
	vkpp.lastTime = now;

	vkPostConstants_t c;
	memset( &c, 0, sizeof( c ) );
	memcpy( c.sceneRect, vkpp.sceneRect, sizeof( c.sceneRect ) );
	memcpy( c.outRect, vkpp.outRect, sizeof( c.outRect ) );
	c.jitter[0] = vkpp.jitter[0];
	c.jitter[1] = vkpp.jitter[1];
	c.jitter[2] = vkpp.prevJitter[0];
	c.jitter[3] = vkpp.prevJitter[1];
	c.taa[0] = r_vkTAAFeedback.GetFloat();
	// without the lit image this frame the depth and motion are stale: no history
	c.taa[1] = ( vkpp.haveHistory && lit ) ? 1.0f : 0.0f;
	// the reconstruction kernel widens with the upscale so it covers a render pixel
	c.taa[2] = Max( 1.0f, (float)outW / vkpp.sceneRect[2] );
	c.motionBlur[0] = r_vkMotionBlur.GetFloat();
	c.motionBlur[1] = r_vkMotionBlurMax.GetFloat();
	c.motionBlur[2] = (float)r_vkMotionBlurSamples.GetInteger();
	c.motionBlur[3] = lit && r_vkMotionBlur.GetFloat() > 0.0f ? 1.0f : 0.0f;
	c.exposure[0] = r_vkExposure.GetFloat();
	c.exposure[1] = r_vkAutoExposure.GetBool() ? 1.0f : 0.0f;
	c.exposure[2] = r_vkExposureKey.GetFloat();
	c.exposure[3] = 1.0f - expf( -frameTime * r_vkExposureSpeed.GetFloat() );
	c.exposure2[0] = r_vkExposureMin.GetFloat();
	c.exposure2[1] = Max( r_vkExposureMax.GetFloat(), r_vkExposureMin.GetFloat() );
	c.exposure2[2] = frameTime;
	// the up chain adds one level each step: the intensity is shared out over them
	c.bloom[0] = bloomLevels > 0 ? r_vkBloom.GetFloat() / bloomLevels : 0.0f;
	c.bloom[1] = r_vkBloomThreshold.GetFloat();
	c.bloom[2] = r_vkBloomKnee.GetFloat();
	c.bloom[3] = (float)bloomLevels;
	c.lens[0] = r_vkChromaticAberration.GetFloat();
	c.lens[1] = r_vkVignette.GetFloat();
	c.lens[2] = r_vkSaturation.GetFloat();
	c.lens[3] = r_vkContrast.GetFloat();
	c.film[0] = r_vkFilmGrain.GetFloat();
	c.film[1] = r_vkSharpen.GetFloat();
	c.film[2] = (float)( vkr.frameSerial & 1023 );
	c.film[3] = (float)r_vkToneMap.GetInteger();
	c.exposure2[3] = r_vkToneMapKnee.GetFloat();	// Code Modification - Vulkan Renderer Doom Look
	c.sizes[0] = (float)vkpp.targetWidth;
	c.sizes[1] = (float)vkpp.targetHeight;
	c.sizes[2] = (float)vkr.width;
	c.sizes[3] = (float)vkr.height;
	cmd->writeBuffer( vkpp.constants, &c, sizeof( c ) );

	// temporal upscale, motion blur, exposure
	vkpp.useBlur = c.motionBlur[3] > 0.0f;
	vkpp.bloomLevels = bloomLevels;
	VK_Post_Dispatch( cmd, PP_TAA, 0, outW, outH, 8 );
	if ( vkpp.useBlur ) {
		VK_Post_Dispatch( cmd, PP_MOTION_BLUR, 0, outW, outH, 8 );
	}
	VK_Post_Dispatch( cmd, PP_EXPOSURE, 0, 1, 1, 1 );

	// bloom: down to the smallest level, then up again
	for ( int level = 0; level < bloomLevels; level++ ) {
		int texW, texH, usedW, usedH;
		VK_Post_BloomLevel( level, &texW, &texH, &usedW, &usedH );
		vkBloomParms_t bp;
		bp.destSize[0] = usedW;
		bp.destSize[1] = usedH;
		bp.level = level;
		bp.pad = 0;
		if ( level == 0 ) {
			bp.sourceScale[0] = (float)outW / vkpp.targetWidth;
			bp.sourceScale[1] = (float)outH / vkpp.targetHeight;
			bp.sourceTexel[0] = 1.0f / vkpp.targetWidth;
			bp.sourceTexel[1] = 1.0f / vkpp.targetHeight;
		} else {
			int sTexW, sTexH, sUsedW, sUsedH;
			VK_Post_BloomLevel( level - 1, &sTexW, &sTexH, &sUsedW, &sUsedH );
			bp.sourceScale[0] = (float)sUsedW / sTexW;
			bp.sourceScale[1] = (float)sUsedH / sTexH;
			bp.sourceTexel[0] = 1.0f / sTexW;
			bp.sourceTexel[1] = 1.0f / sTexH;
		}
		VK_Post_Dispatch( cmd, PP_BLOOM_DOWN, level, usedW, usedH, 8, &bp, sizeof( bp ) );
	}
	for ( int level = bloomLevels - 2; level >= 0; level-- ) {
		int texW, texH, usedW, usedH, lTexW, lTexH, lUsedW, lUsedH;
		VK_Post_BloomLevel( level, &texW, &texH, &usedW, &usedH );
		VK_Post_BloomLevel( level + 1, &lTexW, &lTexH, &lUsedW, &lUsedH );
		vkBloomParms_t bp;
		bp.destSize[0] = usedW;
		bp.destSize[1] = usedH;
		bp.level = level;
		bp.pad = 0;
		bp.sourceScale[0] = (float)lUsedW / lTexW;
		bp.sourceScale[1] = (float)lUsedH / lTexH;
		bp.sourceTexel[0] = 1.0f / lTexW;
		bp.sourceTexel[1] = 1.0f / lTexH;
		VK_Post_Dispatch( cmd, PP_BLOOM_UP, level, usedW, usedH, 8, &bp, sizeof( bp ) );
	}

	// tone map
	{
		int texW, texH, usedW, usedH;
		VK_Post_BloomLevel( 0, &texW, &texH, &usedW, &usedH );
		float tp[4] = { (float)usedW / texW, (float)usedH / texH, 1.0f / texW, 1.0f / texH };
		// variant 1 reads the up chain, 0 the first downsample (a one level chain, or no bloom)
		VK_Post_Dispatch( cmd, PP_TONEMAP, bloomLevels > 1 ? 1 : 0, outW, outH, 8, tp, sizeof( tp ) );
	}

	// final: sharpen, grain, dither into the view's area of the window framebuffer
	if ( !vkpp.finalPipeline || vkpp.finalPipelineFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkpp.finalVS;
		desc.PS = vkpp.finalPS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone().setScissorEnable( true );
		desc.bindingLayouts = { vkpp.finalLayout };
		vkpp.finalPipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkpp.finalPipelineFor = vkr.backFramebuffer.Get();
		if ( !vkpp.finalPipeline ) {
			return;
		}
	}
	nvrhi::BindingSetDesc fdesc;
	fdesc.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkpp.constants ) );
	fdesc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkpp.toned ) );
	if ( !vkpp.finalSet || vkpp.finalSetDesc != fdesc ) {
		vkpp.finalSet = vkr.device->createBindingSet( fdesc, vkpp.finalLayout );
		vkpp.finalSetDesc = fdesc;
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkpp.finalPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewport( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.viewport.addScissorRect( nvrhi::Rect( vkpp.outRect[0], vkpp.outRect[0] + outW, vkpp.outRect[1], vkpp.outRect[1] + outH ) );
	state.bindings = { vkpp.finalSet };
	cmd->setGraphicsState( state );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );

	// this frame's output is the next frame's history
	vkpp.haveHistory = true;
	vkpp.historySerial = vkr.frameSerial;
	vkpp.historyOut[0] = outW;
	vkpp.historyOut[1] = outH;
	vkpp.prevJitter[0] = vkpp.jitter[0];
	vkpp.prevJitter[1] = vkpp.jitter[1];
}

// End of Code Modification - Vulkan Renderer Stage 9 /////////////////////////////////////////////////
