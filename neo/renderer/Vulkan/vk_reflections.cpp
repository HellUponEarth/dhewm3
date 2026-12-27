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

// Code Modification - Vulkan Renderer Stage 8 ////////////////////////////////////////////////////////
//
// Reflections of the Vulkan renderer (r_vkReflections): indirect specular light.
//
// Reflection probes: a camera centered grid of 4 x 4 x 2 cells r_vkReflProbeSpacing apart, a probe at each
// cell coordinate * spacing, kept toroidally (a cell keeps its slot while the grid moves). Doom 3 maps have
// no probe entities and nothing is baked: one probe per frame is captured with r_vkReflProbeSize^2 rays
// per cube face into the ray tracing world (radiance cache), GGX prefiltered into its mips and averaged.
// Probes whose cells came into the grid go first (nearest first); otherwise the probes are refreshed round
// robin, so lights that change reach them within 32 frames.
//
// Per view, after the deferred lighting, at 1 / r_vkReflResolution resolution:
//   trace     one ray per trace pixel (mirror or GGX sampled direction): screen space reflections first
//             (this frame's lit image), ray traced hits shaded from the radiance cache on smooth surfaces
//             (roughness <= r_vkReflRTRoughness), probes rescaled to the pixel's GI for the rest
//   resolve   joint bilateral filter and temporal accumulation (fewer frames on smooth surfaces)
//   apply     joint bilateral upsample, split sum environment BRDF, specular occlusion; added to the lit
//             image before the composite
// Everything needs the GI world (radiance cache and irradiance volumes): with r_vkGI 0 or without a TLAS
// there are no reflections.

#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

extern idCVar r_vkSwapHistory;	// Code Modification - Swapped Histories
idCVar r_vkReflections( "r_vkReflections", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"reflections: screen space, ray traced on smooth surfaces, reflection probes (Vulkan, needs r_vkGI)" );
idCVar r_vkReflIntensity( "r_vkReflIntensity", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the reflections" );
idCVar r_vkReflResolution( "r_vkReflResolution", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"pixels per reflection ray along each side (1 = every pixel, 2 = a quarter of them)", 1, 4 );
idCVar r_vkReflRT( "r_vkReflRT", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "ray traced reflections on smooth surfaces" );
idCVar r_vkReflRTRoughness( "r_vkReflRTRoughness", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"roughest surface that gets ray traced reflections" );
idCVar r_vkReflRayLength( "r_vkReflRayLength", "4096", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "length of the reflection rays (world units)" );
idCVar r_vkSSR( "r_vkSSR", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "screen space reflections before the rays" );
idCVar r_vkSSRRoughness( "r_vkSSRRoughness", "0.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "roughest surface that gets screen space reflections" );
idCVar r_vkSSRDistance( "r_vkSSRDistance", "1024", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "longest screen space reflection march (world units)" );
idCVar r_vkSSRSteps( "r_vkSSRSteps", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "screen space reflection steps", 4, 128 );
idCVar r_vkSSRThickness( "r_vkSSRThickness", "16", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far behind the depth buffer a screen space ray still hits (world units, grows with distance)" );
idCVar r_vkReflProbes( "r_vkReflProbes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "reflection probes (ray traced captures)" );
idCVar r_vkReflProbeSpacing( "r_vkReflProbeSpacing", "384", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance between reflection probes (world units)" );
idCVar r_vkReflProbeSize( "r_vkReflProbeSize", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"reflection probe cube face size (16, 32, 64 or 128)", 16, 128 );
idCVar r_vkReflDenoise( "r_vkReflDenoise", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "bilateral filter of the reflections" );
idCVar r_vkReflTemporal( "r_vkReflTemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "temporal accumulation of the reflections" );

// Code Modification - Lumen GI: cost: more pixels trace a ray (roughness up to 0.4 instead of 0.3 at r_vkGIQuality 2), and a few
// more texture reads per ray and pixel; surfaces above the limit save their reflection probe reads
idCVar r_vkReflLumen( "r_vkReflLumen", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"with r_vkGIMode 1: textured, steadier ray traced reflections; rough surfaces reflect the screen probes' light. Its roughness limit follows r_vkGIQuality" );
idCVar r_vkReflFast( "r_vkReflFast", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"with r_vkReflLumen: fewer reflection rays: a lower roughness limit, and none for surfaces that hardly reflect (most of Doom 3's specular maps)" );
extern idCVar r_vkGIQuality;
// End of Code Modification - Lumen GI

static const int VK_REFL_DIMS[3] = { 4, 4, 2 };
static const int VK_REFL_SLOTS = 4 * 4 * 2;
static const int VK_REFL_MAX_MIPS = 6;

const uint32_t VK_REFL_RT		= 1;
const uint32_t VK_REFL_SSR		= 2;
const uint32_t VK_REFL_PROBES	= 4;
const uint32_t VK_REFL_HISTORY	= 8;
const uint32_t VK_REFL_VOLUMES	= 16;
const uint32_t VK_REFL_LUMEN	= 32;	// Code Modification - Lumen GI
const uint32_t VK_REFL_FAST		= 64;	// Code Modification - Lumen GI

// std140, mirrors ReflectConstants in reflect_common.glsl
typedef struct {
	int32_t		probeOrigin[4];
	int32_t		probeDims[4];
	float		probeParams[4];
	int32_t		captureCell[4];
	uint32_t	traceParams[4];
	float		traceParams2[4];
	float		ssrParams[4];
	float		resolveParams[4];
	float		shine[4];
} vkReflectConstants_t;

typedef void ( *vkReflFill_t )( nvrhi::BindingSetDesc &desc, int variant );

enum {
	RFP_PROBE_TRACE,
	RFP_PROBE_FILTER,	// one set per mip
	RFP_PROBE_AVERAGE,
	RFP_TRACE,
	RFP_RESOLVE,
	RFP_APPLY,
	RFP_COUNT
};

typedef struct {
	const char *					shader;
	vkReflFill_t					fill;
	bool							bindless;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_REFL_MAX_MIPS];
	nvrhi::BindingSetDesc			setDescs[VK_REFL_MAX_MIPS];
	// Code Modification - Swapped Histories: the sets for the other role of the swapped textures
	nvrhi::BindingSetHandle			otherSets[VK_REFL_MAX_MIPS];
	nvrhi::BindingSetDesc			otherSetDescs[VK_REFL_MAX_MIPS];
	// End of Code Modification - Swapped Histories
} vkReflPass_t;

static struct {
	bool							initialized;
	vkReflPass_t					passes[RFP_COUNT];
	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				filterConstants[VK_REFL_MAX_MIPS];	// per mip (roughness of the mip)

	// probes
	nvrhi::TextureHandle			probeCubes;
	nvrhi::BufferHandle				probeInfos, captureCounter;
	int								probeSize, probeMips;
	bool							clearProbes;
	int								slotCell[VK_REFL_SLOTS][3];
	bool							slotUsed[VK_REFL_SLOTS];
	bool							slotCaptured[VK_REFL_SLOTS];
	int								nextRefresh;
	int								gridOrigin[3];		// of the main view: subviews read the same probes
	bool							haveGrid;
	bool							viewProbes;			// Code Modification - Glass Reflections: valid probes and constants for this view

	// trace resolution targets (window size / scale)
	nvrhi::TextureHandle			raw, guide, resolved, count, history, historyGuide, historyCount;
	int								targetScale, targetWidth, targetHeight;

	// this view (main thread -> recording threads)
	vkReflectConstants_t			frameConstants;
	vkReflectionInputs_t			in;
	bool							capture;
	bool							historyView;
	int								traceWidth, traceHeight;

	// history
	uint64_t						lastHistorySerial;
	int								historyWidth, historyHeight;
	bool							haveHistory;
	bool							swapPending;		// Code Modification - Swapped Histories: the last main view's results become the history
} vkrf;

/*
================================================================================================

	Binding sets

================================================================================================
*/

static void VK_Refl_Common( nvrhi::BindingSetDesc &d, bool scene ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkrf.in.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkrf.constants ) );
	VK_GI_WorldItems( d );
	if ( scene ) {
		nvrhi::IBuffer *buffers[6] = {
			VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
			VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
		for ( int i = 0; i < 6; i++ ) {
			d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, buffers[i] ) );
		}
		d.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, vkrf.in.tlas ) );
	}
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
}

static nvrhi::TextureSubresourceSet VK_Refl_Mip( int mip ) {
	return nvrhi::TextureSubresourceSet( mip, 1, 0, nvrhi::TextureSubresourceSet::AllArraySlices );
}

static void VK_Refl_FillProbeTrace( nvrhi::BindingSetDesc &d, int ) {
	VK_Refl_Common( d, true );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10, vkrf.probeCubes, nvrhi::Format::UNKNOWN, VK_Refl_Mip( 0 ), nvrhi::TextureDimension::Texture2DArray ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 11, vkrf.captureCounter ) );
}

static void VK_Refl_FillProbeFilter( nvrhi::BindingSetDesc &d, int mip ) {
	// the constants of this mip replace the shared ones
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkrf.in.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkrf.filterConstants[mip] ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkrf.probeCubes, nvrhi::Format::UNKNOWN, VK_Refl_Mip( mip - 1 ), nvrhi::TextureDimension::TextureCubeArray ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10, vkrf.probeCubes, nvrhi::Format::UNKNOWN, VK_Refl_Mip( mip ), nvrhi::TextureDimension::Texture2DArray ) );
}

static void VK_Refl_FillProbeAverage( nvrhi::BindingSetDesc &d, int ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkrf.in.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkrf.constants ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkrf.probeCubes, nvrhi::Format::UNKNOWN, VK_Refl_Mip( Max( vkrf.probeMips - 1, 0 ) ), nvrhi::TextureDimension::Texture2DArray ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 27, vkrf.captureCounter ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 10, vkrf.probeInfos ) );
}

static void VK_Refl_GBufferItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 5, VK_Material_GBuffer( VK_GBUFFER_ALBEDO ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 6, VK_Material_GBuffer( VK_GBUFFER_SPECULAR ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 7, VK_Material_GBuffer( VK_GBUFFER_PARAMS ) ) );
}

static void VK_Refl_FillTrace( nvrhi::BindingSetDesc &d, int ) {
	VK_Refl_Common( d, true );
	VK_Refl_GBufferItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 24, vkrf.in.litImage ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkrf.probeCubes, nvrhi::Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::TextureCubeArray ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 27, vkrf.probeInfos ) );
	// Code Modification - Lumen GI
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28 + i, VK_GI_Irradiance( i ) ) );
	}
	// End of Code Modification - Lumen GI
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 12, vkrf.raw ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkrf.guide ) );
}

static void VK_Refl_FillResolve( nvrhi::BindingSetDesc &d, int ) {
	VK_Refl_Common( d, false );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkrf.raw ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 29, vkrf.guide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 30, vkrf.history ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 31, vkrf.historyGuide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 32, vkrf.historyCount ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 14, vkrf.resolved ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 15, vkrf.count ) );
}

static void VK_Refl_FillApply( nvrhi::BindingSetDesc &d, int ) {
	VK_Refl_Common( d, false );
	VK_Refl_GBufferItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkrf.in.ssdo ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkrf.resolved ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 34, vkrf.guide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkrf.in.litImage ) );
}

// the binding layout from a set description: only the slots and types matter (as in vk_gi.cpp)
static nvrhi::BindingLayoutDesc VK_Refl_LayoutFromSet( const nvrhi::BindingSetDesc &set ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( const nvrhi::BindingSetItem &item : set.bindings ) {
		bool found = false;
		for ( nvrhi::BindingLayoutItem &existing : desc.bindings ) {
			if ( existing.slot == item.slot && existing.type == item.type ) {
				existing.setSize( Max( (uint32_t)existing.size, item.arrayElement + 1 ) );
				found = true;
				break;
			}
		}
		if ( !found ) {
			nvrhi::BindingLayoutItem li = {};
			li.slot = item.slot;
			li.type = item.type;
			li.size = (uint16_t)( item.arrayElement + 1 );
			desc.addItem( li );
		}
	}
	return desc;
}

// a pass's set for this frame's resources, made again only when one of them changed
static nvrhi::IBindingSet *VK_Refl_Set( int index, int variant ) {
	vkReflPass_t &pass = vkrf.passes[index];
	nvrhi::BindingSetDesc desc;
	pass.fill( desc, variant );
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( !item.resourceHandle ) {
			return NULL;
		}
	}
	if ( !pass.sets[variant] || pass.setDescs[variant] != desc ) {
		pass.sets[variant] = vkr.device->createBindingSet( desc, pass.layout );
		pass.setDescs[variant] = desc;
	}
	return pass.sets[variant];
}

static void VK_Refl_ForgetSets( void ) {
	for ( int p = 0; p < RFP_COUNT; p++ ) {
		for ( int i = 0; i < VK_REFL_MAX_MIPS; i++ ) {
			vkrf.passes[p].sets[i] = nullptr;
			vkrf.passes[p].setDescs[i] = nvrhi::BindingSetDesc();
			// Code Modification - Swapped Histories
			vkrf.passes[p].otherSets[i] = nullptr;
			vkrf.passes[p].otherSetDescs[i] = nvrhi::BindingSetDesc();
			// End of Code Modification - Swapped Histories
		}
	}
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static void VK_Refl_SetupPass( int index, const char *shader, vkReflFill_t fill, bool bindless ) {
	vkReflPass_t &pass = vkrf.passes[index];
	pass.shader = shader;
	pass.fill = fill;
	pass.bindless = bindless;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( shader );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", shader );
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	// the layout comes from a description with no resources yet (variant 1: a filter mip)
	vkReflectionInputs_t saved = vkrf.in;
	memset( &vkrf.in, 0, sizeof( vkrf.in ) );
	nvrhi::BindingSetDesc probe;
	fill( probe, 1 );
	vkrf.in = saved;
	pass.layout = vkr.device->createBindingLayout( VK_Refl_LayoutFromSet( probe ) );
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( pass.layout );
	if ( bindless ) {
		desc.addBindingLayout( VK_BindlessLayout() );
	}
	pass.pipeline = cs ? vkr.device->createComputePipeline( desc ) : nullptr;
}

static nvrhi::BufferHandle VK_Refl_ConstantBuffer( const char *name ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = sizeof( vkReflectConstants_t );
	desc.isConstantBuffer = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

void VK_Reflections_Init( void ) {
	vkrf.initialized = false;
	vkrf.probeSize = vkrf.probeMips = 0;
	vkrf.targetScale = vkrf.targetWidth = vkrf.targetHeight = 0;
	vkrf.haveHistory = false;
	vkrf.lastHistorySerial = 0;
	vkrf.nextRefresh = 0;
	vkrf.haveGrid = false;
	memset( vkrf.slotUsed, 0, sizeof( vkrf.slotUsed ) );
	memset( vkrf.slotCaptured, 0, sizeof( vkrf.slotCaptured ) );
	memset( &vkrf.in, 0, sizeof( vkrf.in ) );
	if ( !vkr.rayQuery ) {
		return;
	}
	VK_Refl_SetupPass( RFP_PROBE_TRACE, "reflect_probe_trace.comp", VK_Refl_FillProbeTrace, true );
	VK_Refl_SetupPass( RFP_PROBE_FILTER, "reflect_probe_filter.comp", VK_Refl_FillProbeFilter, false );
	VK_Refl_SetupPass( RFP_PROBE_AVERAGE, "reflect_probe_average.comp", VK_Refl_FillProbeAverage, false );
	VK_Refl_SetupPass( RFP_TRACE, "reflect_trace.comp", VK_Refl_FillTrace, true );
	VK_Refl_SetupPass( RFP_RESOLVE, "reflect_resolve.comp", VK_Refl_FillResolve, false );
	VK_Refl_SetupPass( RFP_APPLY, "reflect_apply.comp", VK_Refl_FillApply, false );
	for ( int p = 0; p < RFP_COUNT; p++ ) {
		if ( !vkrf.passes[p].pipeline ) {
			common->Warning( "Vulkan: reflection pipeline %s failed, reflections are off", vkrf.passes[p].shader );
			return;
		}
	}
	vkrf.constants = VK_Refl_ConstantBuffer( "reflection constants" );
	for ( int i = 0; i < VK_REFL_MAX_MIPS; i++ ) {
		vkrf.filterConstants[i] = VK_Refl_ConstantBuffer( "reflection probe filter constants" );
	}
	vkrf.initialized = true;
}

void VK_Reflections_Shutdown( void ) {
	vkrf.initialized = false;
	// Code Modification - Vulkan Renderer vid_restart Fix: the last view's inputs are raw pointers to resources of other modules,
	// which vid_restart destroys. The probe sets that Init() builds read them (BindingSetItem::ConstantBuffer
	// asks the buffer for its description), so a stale pointer crashed the second Init().
	memset( &vkrf.in, 0, sizeof( vkrf.in ) );
	// End of Code Modification - Vulkan Renderer vid_restart Fix
	VK_Refl_ForgetSets();
	for ( int p = 0; p < RFP_COUNT; p++ ) {
		vkrf.passes[p].pipeline = nullptr;
		vkrf.passes[p].layout = nullptr;
	}
	vkrf.constants = nullptr;
	for ( int i = 0; i < VK_REFL_MAX_MIPS; i++ ) {
		vkrf.filterConstants[i] = nullptr;
	}
	vkrf.probeCubes = nullptr;
	vkrf.probeInfos = vkrf.captureCounter = nullptr;
	vkrf.raw = vkrf.guide = vkrf.resolved = vkrf.count = vkrf.history = vkrf.historyGuide = vkrf.historyCount = nullptr;
	vkrf.probeSize = vkrf.probeMips = 0;
	vkrf.targetScale = vkrf.targetWidth = vkrf.targetHeight = 0;
	vkrf.swapPending = false;	// Code Modification - Swapped Histories
	vkrf.haveHistory = false;
	memset( &vkrf.in, 0, sizeof( vkrf.in ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_Refl_Texture( const char *name, int width, int height, nvrhi::Format format ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( width, 1 );
	desc.height = Max( height, 1 );
	desc.format = format;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

static nvrhi::BufferHandle VK_Refl_Buffer( const char *name, uint64_t bytes, uint32_t stride ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.canHaveUAVs = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

static void VK_Refl_EnsureProbes( void ) {
	int size = r_vkReflProbeSize.GetInteger();
	size = size >= 128 ? 128 : size >= 64 ? 64 : size >= 32 ? 32 : 16;
	if ( vkrf.probeCubes && vkrf.probeSize == size ) {
		return;
	}
	// mips down to 4 texels: size 64 has 64, 32, 16, 8, 4
	int mips = 1;
	while ( ( size >> mips ) >= 4 && mips < VK_REFL_MAX_MIPS ) {
		mips++;
	}
	nvrhi::TextureDesc desc;
	desc.width = desc.height = size;
	desc.arraySize = VK_REFL_SLOTS * 6;
	desc.mipLevels = mips;
	desc.dimension = nvrhi::TextureDimension::TextureCubeArray;
	desc.format = nvrhi::Format::RGBA16_FLOAT;
	desc.isUAV = true;
	desc.debugName = "reflection probes";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	vkrf.probeCubes = vkr.device->createTexture( desc );
	vkrf.probeInfos = VK_Refl_Buffer( "reflection probe infos", VK_REFL_SLOTS * 32, 32 );
	vkrf.captureCounter = VK_Refl_Buffer( "reflection probe counter", 16, 4 );
	vkrf.probeSize = size;
	vkrf.probeMips = mips;
	vkrf.clearProbes = true;
	vkrf.haveGrid = false;
	memset( vkrf.slotUsed, 0, sizeof( vkrf.slotUsed ) );
	memset( vkrf.slotCaptured, 0, sizeof( vkrf.slotCaptured ) );
}

static void VK_Refl_EnsureTargets( void ) {
	int scale = idMath::ClampInt( 1, 4, r_vkReflResolution.GetInteger() );
	int width = ( vkr.width + scale - 1 ) / scale;
	int height = ( vkr.height + scale - 1 ) / scale;
	if ( vkrf.raw && vkrf.targetScale == scale && vkrf.targetWidth == width && vkrf.targetHeight == height ) {
		return;
	}
	vkrf.raw = VK_Refl_Texture( "reflections traced", width, height, nvrhi::Format::RGBA16_FLOAT );
	vkrf.guide = VK_Refl_Texture( "reflection guide", width, height, nvrhi::Format::RGBA16_FLOAT );
	vkrf.resolved = VK_Refl_Texture( "reflections resolved", width, height, nvrhi::Format::RGBA16_FLOAT );
	vkrf.count = VK_Refl_Texture( "reflection frames", width, height, nvrhi::Format::R16_FLOAT );
	vkrf.history = VK_Refl_Texture( "reflection history", width, height, nvrhi::Format::RGBA16_FLOAT );
	vkrf.historyGuide = VK_Refl_Texture( "reflection history guide", width, height, nvrhi::Format::RGBA16_FLOAT );
	vkrf.historyCount = VK_Refl_Texture( "reflection history frames", width, height, nvrhi::Format::R16_FLOAT );
	vkrf.targetScale = scale;
	vkrf.targetWidth = width;
	vkrf.targetHeight = height;
	vkrf.haveHistory = false;
}

/*
================================================================================================

	Probe scheduling

================================================================================================
*/

static int VK_Refl_Slot( const int cell[3] ) {
	int m[3];
	for ( int a = 0; a < 3; a++ ) {
		m[a] = ( ( cell[a] % VK_REFL_DIMS[a] ) + VK_REFL_DIMS[a] ) % VK_REFL_DIMS[a];
	}
	return m[0] + VK_REFL_DIMS[0] * ( m[1] + VK_REFL_DIMS[1] * m[2] );
}

// the grid around the camera and the probe to capture this frame (-1: none)
static int VK_Refl_ScheduleProbes( const idVec3 &viewOrigin, float spacing, int origin[3], int captureCell[3] ) {
	int camera[3];
	for ( int a = 0; a < 3; a++ ) {
		camera[a] = (int)floorf( viewOrigin[a] / spacing );
		// the camera's cell is an interior cell of the grid
		origin[a] = camera[a] - ( VK_REFL_DIMS[a] / 2 - 1 );
	}
	int best = -1;
	float bestDistance = 0.0f;
	for ( int z = 0; z < VK_REFL_DIMS[2]; z++ ) {
		for ( int y = 0; y < VK_REFL_DIMS[1]; y++ ) {
			for ( int x = 0; x < VK_REFL_DIMS[0]; x++ ) {
				int cell[3] = { origin[0] + x, origin[1] + y, origin[2] + z };
				int slot = VK_Refl_Slot( cell );
				if ( !vkrf.slotUsed[slot] || vkrf.slotCell[slot][0] != cell[0] || vkrf.slotCell[slot][1] != cell[1] || vkrf.slotCell[slot][2] != cell[2] ) {
					vkrf.slotUsed[slot] = true;
					vkrf.slotCaptured[slot] = false;
					memcpy( vkrf.slotCell[slot], cell, sizeof( cell ) );
				}
				if ( !vkrf.slotCaptured[slot] ) {
					idVec3 p( cell[0] * spacing, cell[1] * spacing, cell[2] * spacing );
					float d = ( p - viewOrigin ).LengthSqr();
					if ( best < 0 || d < bestDistance ) {
						best = slot;
						bestDistance = d;
					}
				}
			}
		}
	}
	if ( best < 0 ) {
		// every probe has data: refresh them in turn (lights change, the radiance cache fills in)
		best = vkrf.nextRefresh;
		vkrf.nextRefresh = ( vkrf.nextRefresh + 1 ) % VK_REFL_SLOTS;
	}
	vkrf.slotCaptured[best] = true;
	memcpy( captureCell, vkrf.slotCell[best], sizeof( int ) * 3 );
	return best;
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

typedef struct {
	nvrhi::IBindingSet *	sets[RFP_COUNT];
	nvrhi::IBindingSet *	filterSets[VK_REFL_MAX_MIPS];
} vkReflFrameSets_t;

static vkReflFrameSets_t vkrfSets;

static void VK_Refl_Dispatch( nvrhi::ICommandList *cmd, int pass, nvrhi::IBindingSet *set, uint32_t x, uint32_t y, uint32_t z ) {
	nvrhi::ComputeState state;
	state.pipeline = vkrf.passes[pass].pipeline;
	state.bindings = { set };
	if ( vkrf.passes[pass].bindless ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	cmd->dispatch( x, y, z );
}

static void VK_Refl_ProbePass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkrf.constants, &vkrf.frameConstants, sizeof( vkrf.frameConstants ) );
	if ( vkrf.clearProbes ) {
		cmd->clearBufferUInt( vkrf.probeInfos, 0 );
		vkrf.clearProbes = false;
	}
	cmd->clearBufferUInt( vkrf.captureCounter, 0 );
	uint32_t groups = (uint32_t)( vkrf.probeSize + 7 ) / 8;
	VK_Refl_Dispatch( cmd, RFP_PROBE_TRACE, vkrfSets.sets[RFP_PROBE_TRACE], groups, groups, 6 );
	for ( int mip = 1; mip < vkrf.probeMips; mip++ ) {
		vkReflectConstants_t c = vkrf.frameConstants;
		c.resolveParams[2] = (float)mip;
		c.resolveParams[3] = (float)mip / (float)( vkrf.probeMips - 1 );
		cmd->writeBuffer( vkrf.filterConstants[mip], &c, sizeof( c ) );
		uint32_t g = (uint32_t)( Max( vkrf.probeSize >> mip, 1 ) + 7 ) / 8;
		VK_Refl_Dispatch( cmd, RFP_PROBE_FILTER, vkrfSets.filterSets[mip], g, g, 6 );
	}
	VK_Refl_Dispatch( cmd, RFP_PROBE_AVERAGE, vkrfSets.sets[RFP_PROBE_AVERAGE], 1, 1, 1 );
}

static void VK_Refl_ViewPass( nvrhi::ICommandList *cmd, void * ) {
	// the probe pass writes the same constants first when it runs (same queue, earlier)
	cmd->writeBuffer( vkrf.constants, &vkrf.frameConstants, sizeof( vkrf.frameConstants ) );
	if ( vkrf.clearProbes ) {
		cmd->clearBufferUInt( vkrf.probeInfos, 0 );
		vkrf.clearProbes = false;
	}
	uint32_t tx = (uint32_t)( vkrf.traceWidth + 7 ) / 8;
	uint32_t ty = (uint32_t)( vkrf.traceHeight + 7 ) / 8;
	VK_Refl_Dispatch( cmd, RFP_TRACE, vkrfSets.sets[RFP_TRACE], tx, ty, 1 );
	VK_Refl_Dispatch( cmd, RFP_RESOLVE, vkrfSets.sets[RFP_RESOLVE], tx, ty, 1 );
	VK_Refl_Dispatch( cmd, RFP_APPLY, vkrfSets.sets[RFP_APPLY], ( vkrf.in.renderWidth + 7 ) / 8, ( vkrf.in.renderHeight + 7 ) / 8, 1 );
	if ( vkrf.historyView && !vkrf.swapPending ) {	// Code Modification - Swapped Histories: + swapPending
		cmd->copyTexture( vkrf.history, nvrhi::TextureSlice(), vkrf.resolved, nvrhi::TextureSlice() );
		cmd->copyTexture( vkrf.historyGuide, nvrhi::TextureSlice(), vkrf.guide, nvrhi::TextureSlice() );
		cmd->copyTexture( vkrf.historyCount, nvrhi::TextureSlice(), vkrf.count, nvrhi::TextureSlice() );
	}
}

int VK_Reflections_AddPasses( const viewDef_t *view, const vkReflectionInputs_t &in ) {
	// Code Modification - Swapped Histories: see VK_GI_SwapHistories()
	if ( vkrf.swapPending ) {
		vkrf.swapPending = false;
		std::swap( vkrf.resolved, vkrf.history );
		std::swap( vkrf.guide, vkrf.historyGuide );
		std::swap( vkrf.count, vkrf.historyCount );
		for ( int p = 0; p < RFP_COUNT; p++ ) {
			std::swap( vkrf.passes[p].sets, vkrf.passes[p].otherSets );
			std::swap( vkrf.passes[p].setDescs, vkrf.passes[p].otherSetDescs );
		}
	}
	// End of Code Modification - Swapped Histories
	if ( !vkrf.initialized || !r_vkReflections.GetBool() || !in.tlasReal || !in.litImage || !in.ssdo || !VK_GI_Active() ) {
		vkrf.haveHistory = false;
		vkrf.viewProbes = false;	// Code Modification - Glass Reflections
		return -1;
	}
	vkrf.viewProbes = false;	// Code Modification - Glass Reflections
	vkrf.in = in;
	VK_Refl_EnsureProbes();
	VK_Refl_EnsureTargets();
	int scale = vkrf.targetScale;
	vkrf.traceWidth = Min( ( in.renderWidth + scale - 1 ) / scale, vkrf.targetWidth );
	vkrf.traceHeight = Min( ( in.renderHeight + scale - 1 ) / scale, vkrf.targetHeight );
	vkrf.historyView = VK_Backend_IsHistoryView();

	bool continuous = vkrf.lastHistorySerial + 1 == vkr.frameSerial && vkrf.historyWidth == in.renderWidth
		&& vkrf.historyHeight == in.renderHeight;
	bool history = vkrf.historyView && continuous && vkrf.haveHistory && r_vkReflTemporal.GetBool();
	bool probes = r_vkReflProbes.GetBool();

	vkReflectConstants_t &c = vkrf.frameConstants;
	memset( &c, 0, sizeof( c ) );
	float spacing = Max( r_vkReflProbeSpacing.GetFloat(), 16.0f );
	int origin[3] = { 0, 0, 0 }, captureCell[3] = { 0, 0, 0 };
	int captureSlot = -1;
	if ( probes ) {
		// probes are captured for the main view only; mirrors and cameras read them
		if ( vkrf.historyView ) {
			captureSlot = VK_Refl_ScheduleProbes( view->renderView.vieworg, spacing, origin, captureCell );
			memcpy( vkrf.gridOrigin, origin, sizeof( origin ) );
			vkrf.haveGrid = true;
		} else if ( vkrf.haveGrid ) {
			// a remote camera far away must not move the grid (its probes would be captured again and again)
			memcpy( origin, vkrf.gridOrigin, sizeof( origin ) );
		} else {
			probes = false;
		}
	}
	vkrf.capture = captureSlot >= 0;
	for ( int a = 0; a < 3; a++ ) {
		c.probeOrigin[a] = origin[a];
		c.probeDims[a] = VK_REFL_DIMS[a];
		c.captureCell[a] = captureCell[a];
	}
	c.probeOrigin[3] = vkrf.probeSize;
	c.probeDims[3] = vkrf.probeMips;
	c.captureCell[3] = captureSlot;
	c.probeParams[0] = spacing;
	c.probeParams[1] = 0.1f;		// GI rescale of a probe: at most 10x darker ...
	c.probeParams[2] = 4.0f;		// ... or 4x brighter than where it was captured
	c.probeParams[3] = Max( r_vkReflRayLength.GetFloat(), 64.0f );
	c.traceParams[0] = (uint32_t)vkrf.traceWidth;
	c.traceParams[1] = (uint32_t)vkrf.traceHeight;
	c.traceParams[2] = (uint32_t)scale;
	c.traceParams[3] = ( r_vkReflRT.GetBool() ? VK_REFL_RT : 0 )
		| ( r_vkSSR.GetBool() ? VK_REFL_SSR : 0 )
		| ( probes ? VK_REFL_PROBES : 0 )
		| ( history ? VK_REFL_HISTORY : 0 )
		| ( VK_GI_VolumesValid() ? VK_REFL_VOLUMES : 0 )
		| ( r_vkReflLumen.GetBool() && VK_GI_Mode() >= 1 ? VK_REFL_LUMEN : 0 );	// Code Modification - Lumen GI
	c.traceParams2[0] = r_vkReflRTRoughness.GetFloat();
	// Code Modification - Lumen GI
	if ( c.traceParams[3] & VK_REFL_LUMEN ) {
		static const float cutoffs[4] = { 0.2f, 0.3f, 0.4f, 0.5f };
		static const float fastCutoffs[4] = { 0.15f, 0.25f, 0.3f, 0.4f };
		const bool fast = r_vkReflFast.GetBool() || VK_GI_Load() > 0;
		c.traceParams2[0] = ( fast ? fastCutoffs : cutoffs )[idMath::ClampInt( 0, 3, r_vkGIQuality.GetInteger() )];
		if ( VK_GI_Load() >= 2 ) {
			c.traceParams2[0] *= 0.5f;
		}
		if ( fast ) {
			c.traceParams[3] |= VK_REFL_FAST;
		}
	}
	// End of Code Modification - Lumen GI
	c.traceParams2[1] = r_vkSSRRoughness.GetFloat();
	c.traceParams2[2] = Max( r_vkReflRayLength.GetFloat(), 64.0f );
	c.traceParams2[3] = r_vkReflIntensity.GetFloat();
	c.ssrParams[0] = Max( r_vkSSRDistance.GetFloat(), 16.0f );
	c.ssrParams[1] = (float)idMath::ClampInt( 4, 128, r_vkSSRSteps.GetInteger() );
	c.ssrParams[2] = Max( r_vkSSRThickness.GetFloat(), 0.5f );
	c.ssrParams[3] = 0.1f;			// share of the screen at its edges where screen space hits fade out
	c.resolveParams[0] = 16.0f;		// most frames of history (rough surfaces)
	c.resolveParams[1] = r_vkReflDenoise.GetBool() ? 1.0f : 0.0f;
	VK_Look_Shine( view, c.shine );

	for ( int p = 0; p < RFP_COUNT; p++ ) {
		vkrfSets.sets[p] = NULL;
		if ( p == RFP_PROBE_FILTER ) {
			continue;
		}
		if ( ( p == RFP_PROBE_TRACE || p == RFP_PROBE_AVERAGE ) && !vkrf.capture ) {
			continue;
		}
		vkrfSets.sets[p] = VK_Refl_Set( p, 0 );
		if ( !vkrfSets.sets[p] ) {
			return -1;
		}
	}
	if ( vkrf.capture ) {
		for ( int mip = 1; mip < vkrf.probeMips; mip++ ) {
			vkrfSets.filterSets[mip] = VK_Refl_Set( RFP_PROBE_FILTER, mip );
			if ( !vkrfSets.filterSets[mip] ) {
				return -1;
			}
		}
	}

	// after the deferred lighting on the graphics queue; the GI world pass (radiance cache) and the TLAS
	// come from the async queue
	int worldPass = VK_GI_WorldPassHandle();
	if ( vkrf.capture ) {
		int probePass = VK_Graph_AddPass( "reflection probe", VKQ_GRAPHICS, VK_Refl_ProbePass, NULL );
		VK_Graph_DependsOn( probePass, in.tlasPass );
		VK_Graph_DependsOn( probePass, worldPass );
	}
	vkrf.viewProbes = probes;	// Code Modification - Glass Reflections
	int pass = VK_Graph_AddPass( "reflections", VKQ_GRAPHICS, VK_Refl_ViewPass, NULL );
	VK_Graph_DependsOn( pass, in.tlasPass );
	VK_Graph_DependsOn( pass, worldPass );

	if ( vkrf.historyView ) {
		vkrf.swapPending = r_vkSwapHistory.GetBool();	// Code Modification - Swapped Histories
		vkrf.lastHistorySerial = vkr.frameSerial;
		vkrf.historyWidth = in.renderWidth;
		vkrf.historyHeight = in.renderHeight;
		vkrf.haveHistory = true;
	}
	return pass;
}

// Code Modification - Glass Reflections: rays that leave the collected surroundings fall back to the probes
bool VK_Reflections_ProbeItems( nvrhi::BindingSetDesc &d ) {
	if ( vkrf.initialized ) {
		VK_Refl_EnsureProbes();
	}
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 2, vkrf.constants ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 26, vkrf.probeCubes, nvrhi::Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::TextureCubeArray ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 27, vkrf.probeInfos ) );
	return vkrf.initialized && vkrf.viewProbes;
}
// End of Code Modification - Glass Reflections
// End of Code Modification - Vulkan Renderer Stage 8 /////////////////////////////////////////////////
