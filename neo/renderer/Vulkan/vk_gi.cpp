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

// Code Modification - Vulkan Renderer Stage 7 ////////////////////////////////////////////////////////
//
// Global illumination and volumetric fog of the Vulkan renderer.
//
// World passes (once per view, on the async compute queue with r_vkGIAsync 1):
//   light grid      camera centered cascades of 16^3 cells listing the lights that touch them
//   probe trace     the rays of one irradiance volume cascade (round robin), hits registered in the
//                   world radiance cache
//   cache shade     the cache entries on the request list: direct light through the light grid with ray
//                   traced shadows, emissive, further bounces from last frame's volumes
//   probe update    the traced cascade's octahedral irradiance and visibility tiles (DDGI)
//   fog             froxel injection (lights, shadows, volumes) and front to back integration
// View passes (graphics queue, before the deferred lighting):
//   final gather    one ray per gather pixel (r_vkGIResolution pixels apart): cache radiance, volume
//                   fallback, projected to 2 band SH per color channel
//   denoise         separable bilateral blur at gather resolution (normal, depth, hit distance weights)
//   resolve         temporal accumulation at gather resolution
// The deferred lighting pass upsamples the result (joint bilateral) and evaluates the SH for the pixel's
// normal (LIGHTING_GI); the lighting composite applies the fog (scattered light and transmittance at the
// pixel's view distance). Nothing GI related is stored at full resolution.
//
// Everything here needs the ray tracing world: without a TLAS (r_vkRayTracing 0) only the fog runs, unshadowed.

#include <nvrhi/nvrhi.h>
#include <unordered_map>	// Code Modification - Vulkan Renderer Particles
#include <vector>

#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"	// Code Modification - Vulkan Renderer Particles: idRenderModelPrt

#include "renderer/Vulkan/vk_local.h"
#include "framework/GameProfile.h"	// Code Modification - Quake 4 Vulkan

idCVar r_vkGI( "r_vkGI", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced global illumination (irradiance volumes, radiance cache, final gather); 0 = direct light only" );
// Code Modification - Vulkan Renderer Doom Look: Doom 3's levels were lit for direct light only; a full bounce
// fills the dark corners the art relies on, so the default keeps the bounce faint
idCVar r_vkGIIntensity( "r_vkGIIntensity", "0.4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of the indirect diffuse light (1 = physically full bounce, brighter than Doom 3 was lit for)" );
// End of Code Modification - Vulkan Renderer Doom Look
idCVar r_vkGIAsync( "r_vkGIAsync", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"run the GI world passes and the fog on the async compute queue (needs r_vkAsyncCompute)" );
idCVar r_vkGIResolution( "r_vkGIResolution", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"pixels per final gather ray in x and y (1 full resolution, 2 a quarter of the rays, 4 a sixteenth)", 1, 4 );
idCVar r_vkGIRayLength( "r_vkGIRayLength", "2048", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "length of the final gather rays (world units)" );
idCVar r_vkGIDenoise( "r_vkGIDenoise", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "bilateral blur of the gathered GI" );
idCVar r_vkGITemporal( "r_vkGITemporal", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "temporal accumulation of the GI" );
idCVar r_vkGIMaxFrames( "r_vkGIMaxFrames", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most frames the temporal filter averages (more: smoother, slower to react)", 1, 64 );
idCVar r_vkGIProbeCascades( "r_vkGIProbeCascades", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"irradiance volume cascades of 16^3 probes around the camera", 1, 6 );
idCVar r_vkGIProbeSpacing( "r_vkGIProbeSpacing", "64", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"distance between the probes of the finest cascade (world units, doubles per cascade)" );
idCVar r_vkGIProbeRays( "r_vkGIProbeRays", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "rays per probe update (16, 32 or 64)", 16, 64 );
idCVar r_vkGIProbeHysteresis( "r_vkGIProbeHysteresis", "0.97", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of a probe's old irradiance kept per update" );
idCVar r_vkGICacheEntries( "r_vkGICacheEntries", "262144", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"world radiance cache entries (rounded to a power of 2, 64 bytes each)" );
idCVar r_vkGICacheRequests( "r_vkGICacheRequests", "32768", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most radiance cache entries shaded per frame" );
idCVar r_vkGICacheCell( "r_vkGICacheCell", "10", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"radiance cache cell size near the camera (world units, grows with distance)" );
idCVar r_vkGICacheReshade( "r_vkGICacheReshade", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"frames a radiance cache entry is reused before it is shaded again" );
idCVar r_vkGICacheLights( "r_vkGICacheLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"lights with shadow rays per radiance cache entry (more lights of a cell are left out)" );
idCVar r_vkGIBounce( "r_vkGIBounce", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the further bounces (0 = one bounce)" );
idCVar r_vkGIGridCell( "r_vkGIGridCell", "128", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light grid cell size of the finest cascade (world units, doubles per cascade)" );
idCVar r_vkGIGridCascades( "r_vkGIGridCascades", "6", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "light grid cascades", 1, 8 );
idCVar r_vkGIGridLights( "r_vkGIGridLights", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "most lights per light grid cell", 4, 64 );

idCVar r_vkVolumetricFog( "r_vkVolumetricFog", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"froxel volumetric fog lit by the Doom 3 lights and the irradiance volumes" );
// Code Modification - Quake 4 Vulkan: this fog is tuned for Doom 3's small dark rooms. Quake 4 has space
// scenes and wide outdoor areas lit by very large lights, which turned them grey to white. It has its own
// switch, because an existing Quake 4 config already has r_vkVolumetricFog 1 archived.
static idCVar r_vkQuake4Fog( "r_vkQuake4Fog", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"allow r_vkVolumetricFog in Quake 4 too" );
// End of Code Modification - Quake 4 Vulkan
idCVar r_vkFogDensity( "r_vkFogDensity", "0.0002", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "fog extinction per world unit" );
idCVar r_vkFogAnisotropy( "r_vkFogAnisotropy", "0.3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Henyey-Greenstein g of the fog (0 even, towards 1 bright towards the lights)", -0.9f, 0.9f );
idCVar r_vkFogDistance( "r_vkFogDistance", "4096", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "far end of the fog volume (world units)" );
idCVar r_vkFogGridWidth( "r_vkFogGridWidth", "160", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxels across the view", 16, 480 );
idCVar r_vkFogGridHeight( "r_vkFogGridHeight", "90", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxels down the view", 9, 270 );
idCVar r_vkFogSlices( "r_vkFogSlices", "64", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "froxel depth slices", 16, 128 );
idCVar r_vkFogShadowedLights( "r_vkFogShadowedLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"lights with shadow rays per froxel (more lights of a cell are left out)" );
idCVar r_vkFogAmbient( "r_vkFogAmbient", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "scale of the irradiance volumes' light in the fog" );
idCVar r_vkFogTemporal( "r_vkFogTemporal", "0.9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of last frame's froxels kept (0 = no temporal filter)", 0.0f, 0.98f );
// Code Modification - Vulkan Renderer Particles: steam, smoke and dust take the light of their place instead of
// glowing with their full texture color in dark rooms. Cost: one compute thread per lit particle system per
// view (a light grid cell walk and up to r_vkParticleShadowedLights shadow rays), a few microseconds.
idCVar r_vkParticleLighting( "r_vkParticleLighting", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"light smoke, steam and dust particles with the scene lights and the indirect light (needs r_vkGI or the fog)" );
idCVar r_vkParticleShadowedLights( "r_vkParticleShadowedLights", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"lights with a shadow ray per lit particle system", 0, 16 );
idCVar r_vkParticleLightMin( "r_vkParticleLightMin", "0.05", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"least light a lit particle gets (keeps smoke in pitch dark places faintly visible)", 0.0f, 1.0f );
const int VK_GI_MAX_PARTICLE_LIGHTS = 256;	// lit particle surfaces per view
// End of Code Modification - Vulkan Renderer Particles

const int VK_GI_GRID			= 16;	// light grid cells per cascade side
const int VK_GI_MAX_GRID		= 8;
const int VK_GI_PROBES			= 16;	// probes per cascade side
const int VK_GI_MAX_CASCADES	= 6;
const int VK_GI_PROBE_TILE		= 10;	// octahedral tile with border
const int VK_GI_CACHE_ENTRY		= 64;	// bytes, CacheEntry in gi_common.glsl
const float VK_FOG_NEAR			= 8.0f;

const uint32_t VK_GI_GATHER_HISTORY	= 1;
const uint32_t VK_GI_GATHER_VOLUMES	= 2;
const uint32_t VK_FOG_HISTORY		= 1;
const uint32_t VK_FOG_SHADOWS		= 2;

// mirrors GIConstants in shaders/gi_common.glsl (std140)
typedef struct {
	float		gridCascades[VK_GI_MAX_GRID][4];
	uint32_t	gridParams[4];
	int32_t		probeOrigin[VK_GI_MAX_CASCADES][4];
	float		probeSpacing[VK_GI_MAX_CASCADES][4];
	uint32_t	probeParams[4];
	float		probeParams2[4];
	float		rayRotation[3][4];
	uint32_t	cacheParams[4];
	float		cacheParams2[4];
	uint32_t	cacheParams3[4];
	uint32_t	gatherParams[4];
	float		gatherParams2[4];
	float		prevViewProj[16];
	float		fogParams[4];
	uint32_t	fogGrid[4];
	float		fogParams2[4];
} vkGIConstants_t;

// a pass's shader, its binding layout (derived from its binding set description) and its sets per TLAS
typedef void ( *vkGIFill_t )( nvrhi::BindingSetDesc &desc, nvrhi::rt::IAccelStruct *tlas );

typedef struct {
	const char *					shader;
	vkGIFill_t						fill;
	bool							bindless;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BindingSetHandle			sets[VK_MAX_FRAMES + 2];
	const void *					setTlas[VK_MAX_FRAMES + 2];
} vkGIPass_t;

enum {
	GIP_GRID,
	GIP_TRACE,
	GIP_ARGS,
	GIP_SHADE,
	GIP_UPDATE,
	GIP_GATHER,
	GIP_DENOISE_H,
	GIP_DENOISE_V,
	GIP_RESOLVE,
	GIP_FOG_INJECT,
	GIP_FOG_INTEGRATE,
	GIP_PARTICLE_LIGHT,		// Code Modification - Vulkan Renderer Particles
	GIP_COUNT
};

static struct {
	bool							initialized;
	vkGIPass_t						passes[GIP_COUNT];

	nvrhi::BufferHandle				constants;
	// world
	nvrhi::BufferHandle				lightBounds;
	uint32_t						boundsCapacity;
	nvrhi::BufferHandle				grid;
	int								gridCascades, gridLights;
	nvrhi::TextureHandle			probeIrradiance, probeVisibility;
	nvrhi::BufferHandle				probeStates, probeRays;
	int								probeCascades;
	nvrhi::BufferHandle				cacheKeys, cacheEntries, cacheRequests, cacheCounter, cacheArgs;
	uint32_t						cacheCapacity, requestCapacity;
	bool							clearWorld;		// new world resources: keys, states and counter start at 0
	// gather resolution (window size / r_vkGIResolution)
	nvrhi::TextureHandle			gatherA[3], gatherB[3], guide;
	nvrhi::TextureHandle			irradiance[3], count, history[3], historyCount, historyGuide;
	int								gatherScale;
	int								targetWidth, targetHeight;
	// fog
	nvrhi::TextureHandle			froxels, froxelHistory, fogVolume;
	int								fogSize[3];
	// Code Modification - Vulkan Renderer Particles: the places of this view's lit particle surfaces and
	// their light (read by the stage shader through the bindless table)
	nvrhi::BufferHandle				particlePoints;
	nvrhi::TextureHandle			particleLight;
	std::vector<idVec4>				particlePlaces;
	std::unordered_map<const drawSurf_t *, int> particleIndex;
	const viewDef_t *				particleView;
	// End of Code Modification - Vulkan Renderer Particles

	const void *					setKey[24];

	// this view (main thread -> recording threads)
	vkGIConstants_t					frameConstants;
	std::vector<vkLightBounds_t>	bounds;
	nvrhi::IBuffer *				lightingConstants;
	nvrhi::IBuffer *				lights;
	nvrhi::rt::IAccelStruct *		tlas;
	bool							giActive, fogActive, worldUpdate, historyView;
	int								renderWidth, renderHeight;
	int								gatherWidth, gatherHeight;
	int								updatedCascade;		// -1 none this view
	int								worldPass;			// Code Modification - Vulkan Renderer Stage 8: this view's world pass, -1 none

	// history
	uint64_t						lastHistorySerial;
	int								historyWidth, historyHeight;
	bool							haveHistory, haveFogHistory;
	float							prevViewProj[16];
	bool							havePrevViewProj;
	int								nextCascade;
	int								cascadeUpdates;		// cascades updated since the volumes were created
} vkgi;

/*
================================================================================================

	Binding sets

================================================================================================
*/

static void VK_GI_Constants( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkgi.lightingConstants ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkgi.constants ) );
}

// the ray tracing world (instances, geometry, TLAS), the samplers and optionally the surface records
static void VK_GI_SceneItems( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas, bool surfaces ) {
	nvrhi::IBuffer *scene[6] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
		VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
	for ( int i = 0; i < 6; i++ ) {
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, scene[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
	if ( surfaces ) {
		d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, VK_Scene_Surfaces() ) );
	}
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
}

static void VK_GI_VolumeItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 19, vkgi.probeIrradiance ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 20, vkgi.probeVisibility ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 22, vkgi.probeStates ) );
}

static void VK_GI_LightItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkgi.lights ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 21, vkgi.grid ) );
}

static void VK_GI_CacheItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkgi.cacheKeys ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 2, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 3, vkgi.cacheRequests ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
}

static void VK_GI_FillGrid( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 8, vkgi.lightBounds ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkgi.grid ) );
}

static void VK_GI_FillTrace( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_CacheItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 5, vkgi.probeRays ) );
}

static void VK_GI_FillArgs( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 6, vkgi.cacheArgs ) );
}

static void VK_GI_FillShade( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 2, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 3, vkgi.cacheRequests ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 4, vkgi.cacheCounter ) );
}

static void VK_GI_FillUpdate( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.probeRays ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 24, vkgi.cacheEntries ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 7, vkgi.probeIrradiance ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 8, vkgi.probeVisibility ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 9, vkgi.probeStates ) );
}

static void VK_GI_FillGather( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, true );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10 + i, vkgi.gatherA[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 13, vkgi.guide ) );
}

static void VK_GI_FillDenoise( nvrhi::BindingSetDesc &d, nvrhi::TextureHandle *in, nvrhi::TextureHandle *out ) {
	VK_GI_Constants( d );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25 + i, in[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 10 + i, out[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkgi.guide ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
}

static void VK_GI_FillDenoiseH( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillDenoise( d, vkgi.gatherA, vkgi.gatherB );
}

static void VK_GI_FillDenoiseV( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_FillDenoise( d, vkgi.gatherB, vkgi.gatherA );
}

static void VK_GI_FillResolve( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 18, VK_Material_GBuffer( VK_GBUFFER_MOTION ) ) );
	for ( int i = 0; i < 3; i++ ) {
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 25 + i, vkgi.gatherA[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_SRV( 29 + i, vkgi.history[i] ) );
		d.addItem( nvrhi::BindingSetItem::Texture_UAV( 14 + i, vkgi.irradiance[i] ) );
	}
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 28, vkgi.guide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 32, vkgi.historyCount ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 33, vkgi.historyGuide ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 17, vkgi.count ) );
}

static void VK_GI_FillFogInject( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkgi.froxelHistory ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.froxels ) );
}

// Code Modification - Vulkan Renderer Particles
static void VK_GI_FillParticleLight( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_GI_Constants( d );
	VK_GI_SceneItems( d, tlas, false );
	VK_GI_VolumeItems( d );
	VK_GI_LightItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 23, vkgi.particlePoints ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.particleLight ) );
}
// End of Code Modification - Vulkan Renderer Particles

static void VK_GI_FillFogIntegrate( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct * ) {
	VK_GI_Constants( d );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkgi.froxels ) );
	d.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkgi.fogVolume ) );
}

// the layout that matches a binding set description: one item per slot and type, arrays sized by the
// highest array element
static nvrhi::BindingLayoutDesc VK_GI_LayoutFromSet( const nvrhi::BindingSetDesc &set ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = nvrhi::ShaderType::Compute;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	for ( const nvrhi::BindingSetItem &item : set.bindings ) {
		if ( item.type == nvrhi::ResourceType::PushConstants ) {
			desc.addItem( nvrhi::BindingLayoutItem::PushConstants( item.slot, item.range.byteSize ) );
			continue;
		}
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

// the binding set of a pass for a TLAS, made once per resource change
static nvrhi::IBindingSet *VK_GI_Set( int index, nvrhi::rt::IAccelStruct *tlas ) {
	vkGIPass_t &pass = vkgi.passes[index];
	int freeSlot = -1;
	for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
		if ( pass.sets[i] && pass.setTlas[i] == tlas ) {
			return pass.sets[i];
		}
		if ( !pass.sets[i] && freeSlot < 0 ) {
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 ) {
		for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
			pass.sets[i] = nullptr;
			pass.setTlas[i] = NULL;
		}
		freeSlot = 0;
	}
	nvrhi::BindingSetDesc desc;
	pass.fill( desc, tlas );
	pass.sets[freeSlot] = vkr.device->createBindingSet( desc, pass.layout );
	pass.setTlas[freeSlot] = tlas;
	return pass.sets[freeSlot];
}

static void VK_GI_ForgetSets( void ) {
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		for ( int i = 0; i < VK_MAX_FRAMES + 2; i++ ) {
			vkgi.passes[p].sets[i] = nullptr;
			vkgi.passes[p].setTlas[i] = NULL;
		}
	}
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static void VK_GI_SetupPass( int index, const char *shader, vkGIFill_t fill, bool bindless ) {
	vkGIPass_t &pass = vkgi.passes[index];
	pass.shader = shader;
	pass.fill = fill;
	pass.bindless = bindless;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( shader );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", shader );
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	// the layout comes from the set description with no resources yet: only the slots and types matter
	nvrhi::BindingSetDesc probe;
	fill( probe, NULL );
	pass.layout = vkr.device->createBindingLayout( VK_GI_LayoutFromSet( probe ) );
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( pass.layout );
	if ( bindless ) {
		desc.addBindingLayout( VK_BindlessLayout() );
	}
	pass.pipeline = cs ? vkr.device->createComputePipeline( desc ) : nullptr;
}

// Code Modification - Vulkan Renderer Particles: defined with the other resources below
static nvrhi::TextureHandle VK_GI_Texture( const char *name, int width, int height, int depth, nvrhi::Format format );
static nvrhi::BufferHandle VK_GI_Buffer( const char *name, uint64_t bytes, uint32_t stride, bool indirectArgs );
// End of Code Modification - Vulkan Renderer Particles

void VK_GI_Init( void ) {
	memset( vkgi.setKey, 0, sizeof( vkgi.setKey ) );
	vkgi.initialized = false;
	if ( !vkr.rayQuery ) {
		return;
	}
	VK_GI_SetupPass( GIP_GRID, "light_grid.comp", VK_GI_FillGrid, false );
	VK_GI_SetupPass( GIP_TRACE, "gi_probe_trace.comp", VK_GI_FillTrace, true );
	VK_GI_SetupPass( GIP_ARGS, "gi_cache_args.comp", VK_GI_FillArgs, false );
	VK_GI_SetupPass( GIP_SHADE, "gi_cache_shade.comp", VK_GI_FillShade, true );
	VK_GI_SetupPass( GIP_UPDATE, "gi_probe_update.comp", VK_GI_FillUpdate, false );
	VK_GI_SetupPass( GIP_GATHER, "gi_gather.comp", VK_GI_FillGather, true );
	VK_GI_SetupPass( GIP_DENOISE_H, "gi_denoise.comp", VK_GI_FillDenoiseH, false );
	VK_GI_SetupPass( GIP_DENOISE_V, "gi_denoise.comp", VK_GI_FillDenoiseV, false );
	VK_GI_SetupPass( GIP_RESOLVE, "gi_resolve.comp", VK_GI_FillResolve, false );
	VK_GI_SetupPass( GIP_FOG_INJECT, "fog_inject.comp", VK_GI_FillFogInject, true );
	VK_GI_SetupPass( GIP_FOG_INTEGRATE, "fog_integrate.comp", VK_GI_FillFogIntegrate, false );
	VK_GI_SetupPass( GIP_PARTICLE_LIGHT, "particle_light.comp", VK_GI_FillParticleLight, true );	// Code Modification - Vulkan Renderer Particles

	nvrhi::BufferDesc desc;
	desc.byteSize = sizeof( vkGIConstants_t );
	desc.isConstantBuffer = true;
	desc.debugName = "GI constants";
	desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
	desc.keepInitialState = true;
	vkgi.constants = vkr.device->createBuffer( desc );
	// Code Modification - Vulkan Renderer Particles
	vkgi.particlePoints = VK_GI_Buffer( "particle light places", VK_GI_MAX_PARTICLE_LIGHTS * sizeof( idVec4 ), sizeof( idVec4 ), false );
	vkgi.particleLight = VK_GI_Texture( "particle light", VK_GI_MAX_PARTICLE_LIGHTS, 1, 1, nvrhi::Format::RGBA16_FLOAT );
	vkgi.particlePlaces.clear();
	vkgi.particleIndex.clear();
	vkgi.particleView = NULL;
	// End of Code Modification - Vulkan Renderer Particles

	vkgi.boundsCapacity = 0;
	vkgi.gridCascades = vkgi.gridLights = 0;
	vkgi.probeCascades = 0;
	vkgi.cacheCapacity = vkgi.requestCapacity = 0;
	vkgi.gatherScale = 0;
	vkgi.targetWidth = vkgi.targetHeight = 0;
	vkgi.fogSize[0] = vkgi.fogSize[1] = vkgi.fogSize[2] = 0;
	vkgi.lastHistorySerial = 0;
	vkgi.haveHistory = vkgi.haveFogHistory = vkgi.havePrevViewProj = false;
	vkgi.nextCascade = 0;
	vkgi.cascadeUpdates = 0;
	vkgi.giActive = vkgi.fogActive = false;

	vkgi.initialized = true;
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		if ( !vkgi.passes[p].pipeline ) {
			vkgi.initialized = false;
		}
	}
	if ( !vkgi.initialized ) {
		common->Warning( "Vulkan: the GI pipelines couldn't be created, no indirect light or volumetric fog" );
	}
}

void VK_GI_Shutdown( void ) {
	vkgi.initialized = false;
	// Code Modification - Vulkan Renderer vid_restart Fix: the last view's inputs are raw pointers to resources of other modules,
	// which vid_restart destroys. The probe sets that Init() builds read them (BindingSetItem::ConstantBuffer
	// asks the buffer for its description), so a stale pointer crashed the second Init().
	vkgi.lightingConstants = nullptr;
	vkgi.lights = nullptr;
	vkgi.tlas = nullptr;
	// End of Code Modification - Vulkan Renderer vid_restart Fix
	vkgi.giActive = vkgi.fogActive = false;
	VK_GI_ForgetSets();
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		vkgi.passes[p].pipeline = nullptr;
		vkgi.passes[p].layout = nullptr;
	}
	vkgi.constants = vkgi.lightBounds = vkgi.grid = nullptr;
	vkgi.probeIrradiance = vkgi.probeVisibility = nullptr;
	vkgi.probeStates = vkgi.probeRays = nullptr;
	vkgi.cacheKeys = vkgi.cacheEntries = vkgi.cacheRequests = vkgi.cacheCounter = vkgi.cacheArgs = nullptr;
	for ( int i = 0; i < 3; i++ ) {
		vkgi.gatherA[i] = vkgi.gatherB[i] = vkgi.irradiance[i] = vkgi.history[i] = nullptr;
	}
	vkgi.guide = vkgi.count = vkgi.historyCount = vkgi.historyGuide = nullptr;
	vkgi.froxels = vkgi.froxelHistory = vkgi.fogVolume = nullptr;
	// Code Modification - Vulkan Renderer Particles
	vkgi.particlePoints = nullptr;
	vkgi.particleLight = nullptr;
	vkgi.particlePlaces.clear();
	vkgi.particleIndex.clear();
	vkgi.particleView = NULL;
	// End of Code Modification - Vulkan Renderer Particles
	vkgi.boundsCapacity = 0;
	vkgi.gridCascades = vkgi.gridLights = vkgi.probeCascades = 0;
	vkgi.cacheCapacity = vkgi.requestCapacity = 0;
	vkgi.gatherScale = vkgi.targetWidth = vkgi.targetHeight = 0;
	vkgi.fogSize[0] = vkgi.fogSize[1] = vkgi.fogSize[2] = 0;
	vkgi.bounds.clear();
	memset( vkgi.setKey, 0, sizeof( vkgi.setKey ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_GI_Texture( const char *name, int width, int height, int depth, nvrhi::Format format ) {
	nvrhi::TextureDesc desc;
	desc.width = Max( width, 1 );
	desc.height = Max( height, 1 );
	desc.depth = Max( depth, 1 );
	desc.dimension = depth > 1 ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D;
	desc.format = format;
	desc.isUAV = true;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

static nvrhi::BufferHandle VK_GI_Buffer( const char *name, uint64_t bytes, uint32_t stride, bool indirectArgs = false ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = Max( bytes, (uint64_t)stride );
	desc.structStride = stride;
	desc.canHaveUAVs = true;
	desc.isDrawIndirectArgs = indirectArgs;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

static uint32_t VK_GI_PowerOfTwo( int value, uint32_t minimum ) {
	uint32_t v = minimum;
	while ( v < (uint32_t)value && v < ( 1u << 24 ) ) {
		v <<= 1;
	}
	return v;
}

// the gather resolution targets and the fog volumes; called by the lighting module before it makes its
// binding sets (the lighting pass and the composite bind them whether GI and fog run or not)
void VK_GI_EnsureTargets( void ) {
	if ( !vkgi.initialized ) {
		return;
	}
	int scale = r_vkGIResolution.GetInteger();
	if ( !vkgi.guide || vkgi.targetWidth != vkr.width || vkgi.targetHeight != vkr.height || vkgi.gatherScale != scale ) {
		vkgi.targetWidth = vkr.width;
		vkgi.targetHeight = vkr.height;
		vkgi.gatherScale = scale;
		int gw = ( vkr.width + scale - 1 ) / scale;
		int gh = ( vkr.height + scale - 1 ) / scale;
		static const char *names[3] = { "GI SH red", "GI SH green", "GI SH blue" };
		static const char *historyNames[3] = { "GI history red", "GI history green", "GI history blue" };
		for ( int i = 0; i < 3; i++ ) {
			vkgi.gatherA[i] = VK_GI_Texture( "GI gather", gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
			vkgi.gatherB[i] = VK_GI_Texture( "GI gather blurred", gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
			vkgi.irradiance[i] = VK_GI_Texture( names[i], gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
			vkgi.history[i] = VK_GI_Texture( historyNames[i], gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
		}
		vkgi.guide = VK_GI_Texture( "GI gather guide", gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
		vkgi.historyGuide = VK_GI_Texture( "GI history guide", gw, gh, 1, nvrhi::Format::RGBA16_FLOAT );
		vkgi.count = VK_GI_Texture( "GI frames", gw, gh, 1, nvrhi::Format::R16_FLOAT );
		vkgi.historyCount = VK_GI_Texture( "GI history frames", gw, gh, 1, nvrhi::Format::R16_FLOAT );
		vkgi.haveHistory = false;
	}
	int fx = r_vkFogGridWidth.GetInteger(), fy = r_vkFogGridHeight.GetInteger(), fz = r_vkFogSlices.GetInteger();
	if ( !vkgi.fogVolume || vkgi.fogSize[0] != fx || vkgi.fogSize[1] != fy || vkgi.fogSize[2] != fz ) {
		vkgi.fogSize[0] = fx;
		vkgi.fogSize[1] = fy;
		vkgi.fogSize[2] = fz;
		vkgi.froxels = VK_GI_Texture( "fog froxels", fx, fy, fz, nvrhi::Format::RGBA16_FLOAT );
		vkgi.froxelHistory = VK_GI_Texture( "fog froxel history", fx, fy, fz, nvrhi::Format::RGBA16_FLOAT );
		vkgi.fogVolume = VK_GI_Texture( "fog integrated", fx, fy, fz, nvrhi::Format::RGBA16_FLOAT );
		vkgi.haveFogHistory = false;
	}
}

static void VK_GI_EnsureWorld( int numLights ) {
	if ( !vkgi.lightBounds || vkgi.boundsCapacity < (uint32_t)numLights ) {
		vkgi.boundsCapacity = Max( 64u, (uint32_t)numLights * 2 );
		vkgi.lightBounds = VK_GI_Buffer( "light bounds", (uint64_t)vkgi.boundsCapacity * sizeof( vkLightBounds_t ), sizeof( vkLightBounds_t ) );
	}
	int gridCascades = r_vkGIGridCascades.GetInteger();
	int gridLights = r_vkGIGridLights.GetInteger();
	if ( !vkgi.grid || vkgi.gridCascades != gridCascades || vkgi.gridLights != gridLights ) {
		vkgi.gridCascades = gridCascades;
		vkgi.gridLights = gridLights;
		uint64_t cells = (uint64_t)gridCascades * VK_GI_GRID * VK_GI_GRID * VK_GI_GRID;
		vkgi.grid = VK_GI_Buffer( "light grid", cells * ( gridLights + 1 ) * sizeof( uint32_t ), sizeof( uint32_t ) );
	}
	int cascades = r_vkGIProbeCascades.GetInteger();
	if ( !vkgi.probeIrradiance || vkgi.probeCascades != cascades ) {
		vkgi.probeCascades = cascades;
		int atlasW = VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBE_TILE;
		int atlasH = VK_GI_PROBES * cascades * VK_GI_PROBE_TILE;
		vkgi.probeIrradiance = VK_GI_Texture( "GI probe irradiance", atlasW, atlasH, 1, nvrhi::Format::RGBA16_FLOAT );
		vkgi.probeVisibility = VK_GI_Texture( "GI probe visibility", atlasW, atlasH, 1, nvrhi::Format::RG16_FLOAT );
		uint64_t probes = (uint64_t)cascades * VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBES;
		vkgi.probeStates = VK_GI_Buffer( "GI probe states", probes * 16, 16 );
		vkgi.probeRays = VK_GI_Buffer( "GI probe rays", probes * 64 * 16, 16 );
		vkgi.nextCascade = 0;
		vkgi.cascadeUpdates = 0;
		vkgi.clearWorld = true;
	}
	uint32_t capacity = VK_GI_PowerOfTwo( r_vkGICacheEntries.GetInteger(), 4096 );
	uint32_t requests = (uint32_t)Max( 1024, r_vkGICacheRequests.GetInteger() );
	if ( !vkgi.cacheKeys || vkgi.cacheCapacity != capacity || vkgi.requestCapacity != requests ) {
		vkgi.cacheCapacity = capacity;
		vkgi.requestCapacity = requests;
		vkgi.cacheKeys = VK_GI_Buffer( "GI cache keys", (uint64_t)capacity * 4, 4 );
		vkgi.cacheEntries = VK_GI_Buffer( "GI cache entries", (uint64_t)capacity * VK_GI_CACHE_ENTRY, VK_GI_CACHE_ENTRY );
		vkgi.cacheRequests = VK_GI_Buffer( "GI cache requests", (uint64_t)requests * 4, 4 );
		vkgi.cacheCounter = VK_GI_Buffer( "GI cache counter", 16, 4 );
		vkgi.cacheArgs = VK_GI_Buffer( "GI cache shading arguments", 16, 4, true );
		vkgi.clearWorld = true;
	}
}

// binding sets made for other resources are dropped
static void VK_GI_CheckSetKey( void ) {
	const void *key[24] = {
		vkgi.lightingConstants, vkgi.lights, vkgi.lightBounds.Get(), vkgi.grid.Get(), vkgi.probeIrradiance.Get(),
		vkgi.cacheKeys.Get(), vkgi.gatherA[0].Get(), vkgi.irradiance[0].Get(), vkgi.fogVolume.Get(),
		VK_Material_ViewDepth(), VK_VisBuffer_IDs(), VK_Material_GBuffer( VK_GBUFFER_NORMAL ),
		VK_Material_GBuffer( VK_GBUFFER_MOTION ), VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(),
		VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(), VK_Scene_Surfaces(),
		NULL, NULL, NULL, NULL };
	if ( memcmp( key, vkgi.setKey, sizeof( key ) ) ) {
		memcpy( vkgi.setKey, key, sizeof( key ) );
		VK_GI_ForgetSets();
	}
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

typedef struct {
	nvrhi::IBindingSet *	sets[GIP_COUNT];
} vkGIFrameSets_t;

static vkGIFrameSets_t vkgiSets;

static void VK_GI_Dispatch( nvrhi::ICommandList *cmd, int pass, uint32_t x, uint32_t y, uint32_t z ) {
	nvrhi::ComputeState state;
	state.pipeline = vkgi.passes[pass].pipeline;
	state.bindings = { vkgiSets.sets[pass] };
	if ( vkgi.passes[pass].bindless ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
	cmd->dispatch( x, y, z );
}

// the world passes: light grid, probe cascade and radiance cache, fog
static void VK_GI_WorldPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkgi.constants, &vkgi.frameConstants, sizeof( vkgi.frameConstants ) );
	if ( vkgi.clearWorld ) {
		cmd->clearBufferUInt( vkgi.cacheKeys, 0 );
		cmd->clearBufferUInt( vkgi.probeStates, 0 );
		cmd->clearBufferUInt( vkgi.cacheCounter, 0 );
		vkgi.clearWorld = false;
	}
	if ( !vkgi.bounds.empty() ) {
		cmd->writeBuffer( vkgi.lightBounds, vkgi.bounds.data(), vkgi.bounds.size() * sizeof( vkLightBounds_t ) );
	}
	const uint32_t groupsPerSide = VK_GI_GRID / 4;
	VK_GI_Dispatch( cmd, GIP_GRID, groupsPerSide, groupsPerSide, groupsPerSide * vkgi.gridCascades );

	if ( vkgi.giActive && vkgi.worldUpdate ) {
		const uint32_t probes = VK_GI_PROBES * VK_GI_PROBES * VK_GI_PROBES;
		if ( vkgi.updatedCascade >= 0 ) {
			VK_GI_Dispatch( cmd, GIP_TRACE, probes, 1, 1 );
		}
		// the shading list holds this frame's probe hits and the gather requests of the views since the
		// last shading
		VK_GI_Dispatch( cmd, GIP_ARGS, 1, 1, 1 );
		nvrhi::ComputeState state;
		state.pipeline = vkgi.passes[GIP_SHADE].pipeline;
		state.bindings = { vkgiSets.sets[GIP_SHADE], VK_BindlessTable() };
		state.indirectParams = vkgi.cacheArgs;
		cmd->setComputeState( state );
		cmd->dispatchIndirect( 0 );
		cmd->clearBufferUInt( vkgi.cacheCounter, 0 );
		if ( vkgi.updatedCascade >= 0 ) {
			VK_GI_Dispatch( cmd, GIP_UPDATE, probes, 1, 1 );
		}
	}

	if ( vkgi.fogActive ) {
		VK_GI_Dispatch( cmd, GIP_FOG_INJECT, ( vkgi.fogSize[0] + 3 ) / 4, ( vkgi.fogSize[1] + 3 ) / 4, ( vkgi.fogSize[2] + 3 ) / 4 );
		VK_GI_Dispatch( cmd, GIP_FOG_INTEGRATE, ( vkgi.fogSize[0] + 7 ) / 8, ( vkgi.fogSize[1] + 7 ) / 8, 1 );
		if ( vkgi.historyView ) {
			cmd->copyTexture( vkgi.froxelHistory, nvrhi::TextureSlice(), vkgi.froxels, nvrhi::TextureSlice() );
		}
	}

	// Code Modification - Vulkan Renderer Particles: after the grid and this frame's volume update
	if ( !vkgi.particlePlaces.empty() ) {
		cmd->writeBuffer( vkgi.particlePoints, vkgi.particlePlaces.data(), vkgi.particlePlaces.size() * sizeof( idVec4 ) );
		VK_GI_Dispatch( cmd, GIP_PARTICLE_LIGHT, ( (uint32_t)vkgi.particlePlaces.size() + 63 ) / 64, 1, 1 );
	}
	// End of Code Modification - Vulkan Renderer Particles
}

// the view passes: final gather, denoise, resolve
static void VK_GI_GatherPass( nvrhi::ICommandList *cmd, void * ) {
	uint32_t gx = ( vkgi.gatherWidth + 7 ) / 8, gy = ( vkgi.gatherHeight + 7 ) / 8;
	VK_GI_Dispatch( cmd, GIP_GATHER, gx, gy, 1 );
	if ( r_vkGIDenoise.GetBool() ) {
		int32_t horizontal[4] = { 1, 0, 0, 0 };
		int32_t vertical[4] = { 0, 1, 0, 0 };
		nvrhi::ComputeState state;
		state.pipeline = vkgi.passes[GIP_DENOISE_H].pipeline;
		state.bindings = { vkgiSets.sets[GIP_DENOISE_H] };
		cmd->setComputeState( state );
		cmd->setPushConstants( horizontal, sizeof( horizontal ) );
		cmd->dispatch( gx, gy );
		state.pipeline = vkgi.passes[GIP_DENOISE_V].pipeline;
		state.bindings = { vkgiSets.sets[GIP_DENOISE_V] };
		cmd->setComputeState( state );
		cmd->setPushConstants( vertical, sizeof( vertical ) );
		cmd->dispatch( gx, gy );
	}
	VK_GI_Dispatch( cmd, GIP_RESOLVE, gx, gy, 1 );
	if ( vkgi.historyView ) {
		for ( int i = 0; i < 3; i++ ) {
			cmd->copyTexture( vkgi.history[i], nvrhi::TextureSlice(), vkgi.irradiance[i], nvrhi::TextureSlice() );
		}
		cmd->copyTexture( vkgi.historyCount, nvrhi::TextureSlice(), vkgi.count, nvrhi::TextureSlice() );
		cmd->copyTexture( vkgi.historyGuide, nvrhi::TextureSlice(), vkgi.guide, nvrhi::TextureSlice() );
	}
}

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

// a uniformly distributed random rotation (Shoemake's quaternion method)
static void VK_GI_RandomRotation( uint32_t seed, float rows[3][4] ) {
	idRandom rnd( (int)( seed * 2654435761u ) );
	float u1 = rnd.RandomFloat(), u2 = rnd.RandomFloat() * idMath::TWO_PI, u3 = rnd.RandomFloat() * idMath::TWO_PI;
	float a = idMath::Sqrt( 1.0f - u1 ), b = idMath::Sqrt( u1 );
	idQuat q( a * idMath::Sin( u2 ), a * idMath::Cos( u2 ), b * idMath::Sin( u3 ), b * idMath::Cos( u3 ) );
	idMat3 m = q.ToMat3();
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 3; c++ ) {
			rows[r][c] = m[r][c];
		}
		rows[r][3] = 0.0f;
	}
}

// radical inverse in base 2 of the frame: a well spread depth jitter for the froxels
static float VK_GI_Halton2( uint32_t i ) {
	float f = 0.5f, r = 0.0f;
	while ( i ) {
		r += f * ( i & 1 );
		i >>= 1;
		f *= 0.5f;
	}
	return r;
}

// Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////////////
static bool VK_GI_NameHas( const char *name, const char *const *words ) {
	for ( int i = 0; words[i]; i++ ) {
		if ( idStr::FindText( name, words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

// particles that are a medium the light passes through (steam, smoke, dust) rather than a light source
// (fire, sparks, flares, muzzle flashes, energy): blended particles unless their name says they glow, and
// additive ones whose name says they are a medium (Doom 3 draws much of its steam additively)
static bool VK_GI_IsLitParticle( const drawSurf_t *surf ) {
	static const char *const glowWords[] = { "fire", "flame", "spark", "glow", "flare", "ember", "muzzle", "plasma",
		"electric", "lightning", "energy", "explo", "bfg", "laser", "beam", "teleport", NULL };
	static const char *const mediumWords[] = { "smoke", "steam", "dust", "mist", "fog", "cloud", "vapor", "vapour",
		"haze", "debris", NULL };
	const idMaterial *material = surf->material;
	if ( !material || material->ReceivesLighting() || !surf->space || !surf->space->entityDef ) {
		return false;
	}
	// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
	if ( !dynamic_cast<const idRenderModelPrt *>( surf->space->hModel ) ) {
		return false;
	}
	const char *name = material->GetName();
	// "explosion_smoke" is smoke: a medium word wins over a glow word
	const bool medium = VK_GI_NameHas( name, mediumWords );
	if ( !medium && VK_GI_NameHas( name, glowWords ) ) {
		return false;
	}
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( stage->lighting != SL_AMBIENT ) {
			continue;
		}
		const int blend = stage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
		if ( blend == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) ) {
			return true;
		}
		if ( ( blend == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) || blend == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE ) )
			&& medium ) {
			return true;
		}
		return false;
	}
	return false;
}

// the lit particle surfaces of the view get a place in the light table (their bounds center in world space)
static void VK_GI_CollectParticles( const viewDef_t *view ) {
	vkgi.particlePlaces.clear();
	vkgi.particleIndex.clear();
	vkgi.particleView = view;
	if ( !r_vkParticleLighting.GetBool() || !vkgi.particleLight ) {
		return;
	}
	const float shadowed = (float)idMath::ClampInt( 0, 16, r_vkParticleShadowedLights.GetInteger() );
	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		if ( !surf->geo || surf->material->GetSort() < SS_DECAL || !VK_GI_IsLitParticle( surf ) ) {
			continue;
		}
		if ( (int)vkgi.particlePlaces.size() >= VK_GI_MAX_PARTICLE_LIGHTS ) {
			break;
		}
		idVec3 local = surf->geo->bounds.GetCenter();
		idVec3 world;
		R_LocalPointToGlobal( surf->space->modelMatrix, local, world );
		vkgi.particleIndex[surf] = (int)vkgi.particlePlaces.size();
		vkgi.particlePlaces.push_back( idVec4( world.x, world.y, world.z, shadowed ) );
	}
}

// the light table slot and the surface's entry, false when it isn't lit this view
bool VK_GI_ParticleLight( const drawSurf_t *surf, int &slot, int &index ) {
	if ( vkgi.particleView != VK_Backend_View() || vkgi.particlePlaces.empty() || !( vkgi.giActive || vkgi.fogActive ) ) {
		return false;
	}
	auto it = vkgi.particleIndex.find( surf );
	if ( it == vkgi.particleIndex.end() ) {
		return false;
	}
	slot = VK_GLEmu_ExternalSlot( 1, vkgi.particleLight );
	index = it->second;
	return slot >= 0;
}

float VK_GI_ParticleLightMin( void ) {
	return r_vkParticleLightMin.GetFloat();
}
// End of Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////

int VK_GI_AddPasses( const viewDef_t *view, const vkGIInputs_t &in ) {
	vkgi.giActive = vkgi.fogActive = false;
	// Code Modification - Vulkan Renderer Particles: no lit particles unless this view runs the world pass
	vkgi.particlePlaces.clear();
	vkgi.particleIndex.clear();
	vkgi.particleView = NULL;
	// End of Code Modification - Vulkan Renderer Particles
	vkgi.updatedCascade = -1;
	vkgi.worldPass = -1;	// Code Modification - Vulkan Renderer Stage 8
	if ( !vkgi.initialized || !in.tlas || !in.lights ) {
		return -1;
	}
	bool gi = r_vkGI.GetBool() && in.tlasReal;
	bool fog = r_vkVolumetricFog.GetBool() && r_vkFogDensity.GetFloat() > 0.0f
		&& ( r_vkQuake4Fog.GetBool() || !Com_IsQuake4() );	// Code Modification - Quake 4 Vulkan
	if ( !gi && !fog ) {
		vkgi.haveHistory = false;
		vkgi.haveFogHistory = false;
		return -1;
	}
	VK_GI_EnsureTargets();
	VK_GI_EnsureWorld( in.numLights );

	vkgi.lightingConstants = in.lightingConstants;
	vkgi.lights = in.lights;
	vkgi.tlas = in.tlas;
	vkgi.bounds.assign( in.bounds, in.bounds + in.numLights );
	vkgi.renderWidth = in.renderWidth;
	vkgi.renderHeight = in.renderHeight;
	int scale = vkgi.gatherScale;
	vkgi.gatherWidth = ( in.renderWidth + scale - 1 ) / scale;
	vkgi.gatherHeight = ( in.renderHeight + scale - 1 ) / scale;
	vkgi.historyView = VK_Backend_IsHistoryView();
	// the probes and the cache shading follow the main view; subviews (mirrors, cameras) read them
	vkgi.worldUpdate = vkgi.historyView;
	VK_GI_CheckSetKey();

	// history: the previous main view of the last frame at the same render size
	bool continuous = vkgi.lastHistorySerial + 1 == vkr.frameSerial && vkgi.historyWidth == in.renderWidth
		&& vkgi.historyHeight == in.renderHeight;
	bool history = vkgi.historyView && continuous;

	float viewProj[16];
	VK_ViewProjection( view, viewProj );
	const idVec3 &origin = view->renderView.vieworg;

	vkGIConstants_t &c = vkgi.frameConstants;
	memset( &c, 0, sizeof( c ) );
	// light grid
	float cell = r_vkGIGridCell.GetFloat();
	for ( int i = 0; i < vkgi.gridCascades; i++ ) {
		float size = cell * (float)( 1 << i );
		for ( int a = 0; a < 3; a++ ) {
			c.gridCascades[i][a] = ( idMath::Floor( origin[a] / size ) - VK_GI_GRID / 2 ) * size;
		}
		c.gridCascades[i][3] = size;
	}
	c.gridParams[0] = (uint32_t)vkgi.gridCascades;
	c.gridParams[1] = (uint32_t)vkgi.gridLights;
	c.gridParams[2] = (uint32_t)in.numLights;
	// irradiance volumes
	float spacing = r_vkGIProbeSpacing.GetFloat();
	for ( int i = 0; i < vkgi.probeCascades; i++ ) {
		float s = spacing * (float)( 1 << i );
		for ( int a = 0; a < 3; a++ ) {
			c.probeOrigin[i][a] = (int32_t)idMath::Floor( origin[a] / s ) - VK_GI_PROBES / 2;
		}
		c.probeSpacing[i][0] = s;
	}
	if ( gi && vkgi.worldUpdate ) {
		vkgi.updatedCascade = vkgi.nextCascade;
		vkgi.nextCascade = ( vkgi.nextCascade + 1 ) % vkgi.probeCascades;
	}
	c.probeParams[0] = (uint32_t)vkgi.probeCascades;
	c.probeParams[1] = (uint32_t)idMath::ClampInt( 16, 64, r_vkGIProbeRays.GetInteger() );
	c.probeParams[2] = vkgi.updatedCascade >= 0 ? (uint32_t)vkgi.updatedCascade : ~0u;
	c.probeParams[3] = (uint32_t)vkr.frameSerial;
	c.probeParams2[0] = idMath::ClampFloat( 0.0f, 0.999f, r_vkGIProbeHysteresis.GetFloat() );
	c.probeParams2[1] = spacing * (float)( 1 << ( vkgi.probeCascades - 1 ) ) * VK_GI_PROBES;	// longest probe ray
	c.probeParams2[2] = 0.3f;	// sample point offset, in probe spacings
	c.probeParams2[3] = 0.25f;	// share of back face hits that turns a probe off
	VK_GI_RandomRotation( (uint32_t)vkr.frameSerial, c.rayRotation );
	// radiance cache
	c.cacheParams[0] = vkgi.cacheCapacity;
	c.cacheParams[1] = vkgi.requestCapacity;
	c.cacheParams[2] = Max( (uint32_t)vkr.frameSerial, 1u );	// 0 marks an entry that was never shaded
	c.cacheParams[3] = (uint32_t)Max( 1, r_vkGICacheReshade.GetInteger() );
	c.cacheParams2[0] = r_vkGICacheCell.GetFloat();
	c.cacheParams2[1] = 256.0f;	// distance where the cells start to grow
	c.cacheParams2[2] = 0.5f;	// share of an entry's old radiance kept when it is shaded again
	c.cacheParams2[3] = r_vkGIBounce.GetFloat();
	c.cacheParams3[0] = (uint32_t)Max( 0, r_vkGICacheLights.GetInteger() );
	// gather
	c.gatherParams[0] = (uint32_t)vkgi.gatherWidth;
	c.gatherParams[1] = (uint32_t)vkgi.gatherHeight;
	c.gatherParams[2] = (uint32_t)scale;
	c.gatherParams[3] = ( history && vkgi.haveHistory && r_vkGITemporal.GetBool() ? VK_GI_GATHER_HISTORY : 0 )
		| ( vkgi.cascadeUpdates >= vkgi.probeCascades ? VK_GI_GATHER_VOLUMES : 0 );
	c.gatherParams2[0] = r_vkGIRayLength.GetFloat();
	c.gatherParams2[1] = r_vkGIIntensity.GetFloat();
	c.gatherParams2[2] = (float)r_vkGIMaxFrames.GetInteger();
	c.gatherParams2[3] = 0.05f;	// depth difference, relative to the view distance, that separates surfaces
	memcpy( c.prevViewProj, history && vkgi.havePrevViewProj ? vkgi.prevViewProj : viewProj, sizeof( c.prevViewProj ) );
	// fog
	c.fogParams[0] = r_vkFogDensity.GetFloat();
	c.fogParams[1] = r_vkFogAnisotropy.GetFloat();
	c.fogParams[2] = VK_FOG_NEAR;
	c.fogParams[3] = Max( r_vkFogDistance.GetFloat(), VK_FOG_NEAR * 2.0f );
	c.fogGrid[0] = (uint32_t)vkgi.fogSize[0];
	c.fogGrid[1] = (uint32_t)vkgi.fogSize[1];
	c.fogGrid[2] = (uint32_t)vkgi.fogSize[2];
	float fogHistory = r_vkFogTemporal.GetFloat();
	c.fogGrid[3] = ( history && vkgi.haveFogHistory && fogHistory > 0.0f ? VK_FOG_HISTORY : 0 )
		| ( in.tlasReal && in.shadows ? VK_FOG_SHADOWS : 0 );
	c.fogParams2[0] = r_vkFogAmbient.GetFloat();
	c.fogParams2[1] = fogHistory;
	c.fogParams2[2] = ( c.fogGrid[3] & VK_FOG_HISTORY ) ? VK_GI_Halton2( (uint32_t)( vkr.frameSerial & 15 ) + 1 ) : 0.5f;
	c.fogParams2[3] = (float)Max( 0, r_vkFogShadowedLights.GetInteger() );

	vkgi.giActive = gi;
	vkgi.fogActive = fog;
	VK_GI_CollectParticles( view );	// Code Modification - Vulkan Renderer Particles
	for ( int p = 0; p < GIP_COUNT; p++ ) {
		vkgiSets.sets[p] = VK_GI_Set( p, in.tlas );
		if ( !vkgiSets.sets[p] ) {
			vkgi.giActive = vkgi.fogActive = false;
			return -1;
		}
	}

	// the world passes wait for this view's light tile pass: it uploads the lights and the lighting
	// constants, and everything the earlier views read is done on the graphics queue by then
	vkQueue_t worldQueue = r_vkGIAsync.GetBool() ? VKQ_ASYNC : VKQ_GRAPHICS;
	int worldPass = VK_Graph_AddPass( "GI world, fog", worldQueue, VK_GI_WorldPass, NULL );
	vkgi.worldPass = worldPass;	// Code Modification - Vulkan Renderer Stage 8
	VK_Graph_DependsOn( worldPass, in.lightTilePass );
	VK_Graph_DependsOn( worldPass, in.tlasPass );
	int lastPass = worldPass;
	if ( gi ) {
		int gatherPass = VK_Graph_AddPass( "GI gather", VKQ_GRAPHICS, VK_GI_GatherPass, NULL );
		VK_Graph_DependsOn( gatherPass, worldPass );
		VK_Graph_DependsOn( gatherPass, in.tlasPass );
		lastPass = gatherPass;
	}

	if ( vkgi.historyView ) {
		vkgi.lastHistorySerial = vkr.frameSerial;
		vkgi.historyWidth = in.renderWidth;
		vkgi.historyHeight = in.renderHeight;
		memcpy( vkgi.prevViewProj, viewProj, sizeof( vkgi.prevViewProj ) );
		vkgi.havePrevViewProj = true;
		vkgi.haveHistory = gi;
		vkgi.haveFogHistory = fog;
		if ( vkgi.updatedCascade >= 0 ) {
			vkgi.cascadeUpdates++;
		}
	}
	return lastPass;
}

bool VK_GI_Active( void ) {
	return vkgi.giActive;
}

// 0..2: the resolved SH of red, green, blue, 3: the gather guide
nvrhi::ITexture *VK_GI_Irradiance( int channel ) {
	return channel < 3 ? vkgi.irradiance[channel].Get() : vkgi.guide.Get();
}

int VK_GI_GatherScale( void ) {
	return Max( vkgi.gatherScale, 1 );
}

bool VK_GI_Fog( float params[4] ) {
	params[0] = vkgi.frameConstants.fogParams[2];
	params[1] = vkgi.frameConstants.fogParams[3];
	params[2] = (float)vkgi.fogSize[2];
	params[3] = vkgi.fogActive ? 1.0f : 0.0f;
	return vkgi.fogActive;
}

// Code Modification - Vulkan Renderer Stage 8: the reflection passes trace into the same world: the GI
// constants, the surface records, the irradiance volumes and the radiance cache at the GI shaders' slots
void VK_GI_WorldItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkgi.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, VK_Scene_Surfaces() ) );
	VK_GI_VolumeItems( d );
	VK_GI_CacheItems( d );
}

// Code Modification - Vulkan Renderer Stage 10: the path tracer samples lights from the world light grid
void VK_GI_LightGridItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 21, vkgi.grid ) );
}
// End of Code Modification - Vulkan Renderer Stage 10

int VK_GI_WorldPassHandle( void ) {
	return vkgi.giActive ? vkgi.worldPass : -1;
}

bool VK_GI_VolumesValid( void ) {
	return vkgi.giActive && ( vkgi.frameConstants.gatherParams[3] & VK_GI_GATHER_VOLUMES ) != 0;
}
// End of Code Modification - Vulkan Renderer Stage 8

nvrhi::ITexture *VK_GI_FogVolume( void ) {
	return vkgi.fogVolume;
}
// End of Code Modification - Vulkan Renderer Stage 7 /////////////////////////////////////////////////
