/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
How light stages become projections is adapted from id Software's renderer/tr_render.cpp.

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

// Code Modification - Vulkan Renderer Stage 5 ////////////////////////////////////////////////////////
// Deferred direct lighting: the light list, light tiles, SSDO, the lighting pass and its composite into
// the view. See "Lighting" in vk_local.h.
//
// Doom 3's lights are materials: each stage of a light shader is an image projected through the light's
// frustum, times the falloff image, times the stage color. The light list keeps that model exactly (one
// entry per stage, texture matrices baked into the projection planes like RB_CreateSingleDrawInteractions
// does), so every map light keeps its look; only the shadow changes from a stencil volume to a ray
// traced test, which gives the same hard shadow (and soft ones with r_vkShadowSoftness).
//
// Costs: the light tile pass reads the view depth once; SSDO takes 8 samples per half resolution pixel
// plus a 5x5 blur; the lighting pass costs per pixel per light in its tile, plus one shadow ray for each
// lit, shadowed light. r_vkShadows 0 and r_vkSSDO 0 skip those parts (the SSDO passes aren't recorded).

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkLighting( "r_vkLighting", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: deferred lighting of the visibility buffer surfaces; 0 shows the unlit preview" );
idCVar r_vkShadows( "r_vkShadows", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: ray traced shadows of every shadow casting light" );
// Code Modification - Vulkan Renderer Doom Look: soft by default; 0 gave the same hard edges the stencil
// shadows had. Same ray count either way: the penumbra is sampled one point per pixel and frame and
// averaged by the temporal upscaler.
idCVar r_vkShadowSoftness( "r_vkShadowSoftness", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: radius in world units of the lights for soft ray traced shadows (one ray per pixel per "
	"light, smoothed by the temporal upscaler); 0 gives Doom 3's hard shadows", 0.0f, 64.0f );
// End of Code Modification - Vulkan Renderer Doom Look
// Code Modification - Fewer Shadow Rays
idCVar r_vkShadowRays( "r_vkShadowRays", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most shadow rays per pixel: where more lights than this overlap, the brightest keep their own ray and the others "
	"take turns, which adds a little noise there. 0 = one ray for every light", 0, 8, idCmdSystem::ArgCompletion_Integer<0,8> );
// End of Code Modification - Fewer Shadow Rays
// Code Modification - Shadow Memory: see lighting.comp. Costs nine buffer reads per 8x8 pixels and 1 MB at 1080p.
idCVar r_vkShadowMemory( "r_vkShadowMemory", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"where the last frame found a light fully visible or fully blocked, only some pixels trace its shadow again; 0 = every pixel does" );
// End of Code Modification - Shadow Memory
idCVar r_vkShadowBias( "r_vkShadowBias", "0.25", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: world units a shadow ray starts off its surface", 0.0f, 16.0f );
idCVar r_vkShadowBiasScale( "r_vkShadowBiasScale", "0.001", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: plus this fraction of the view distance", 0.0f, 0.1f );
idCVar r_vkSSDO( "r_vkSSDO", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: screen space directional occlusion (contact shadows of every light, half resolution)" );
idCVar r_vkSSDORadius( "r_vkSSDORadius", "12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: SSDO sample radius in world units", 1.0f, 128.0f );
idCVar r_vkSSDOStrength( "r_vkSSDOStrength", "0.7", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: how much SSDO darkens the light from occluded directions", 0.0f, 1.0f );
// Code Modification - Linear Light: no measurable cost (a square per light and a root per pixel). Not archived: 0 is for
// comparisons, the lights of a level can't be judged with both
idCVar r_vkLinearLight( "r_vkLinearLight", "1", CVAR_RENDERER | CVAR_BOOL,
	"light is added up as light: overlapping lamps don't burn out and shapes are rounder; 0 = Doom 3's way, which adds "
	"the values that the monitor shows" );
// Code Modification - Lamp Overlap
// Code Modification - Dark Look: 0.8 -> 0
idCVar r_vkLampOverlap( "r_vkLampOverlap", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"with r_vkLinearLight, how much of the brightness that Doom 3's levels had where lamps overlap is kept: 1 = all, 0 = none (darker rooms)", 0.0f, 1.0f );
// Code Modification - Lamp Sizes: no cost, the same rays
idCVar r_vkLampSizes( "r_vkLampSizes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"soft shadows after the size of the lamp: hard ones from the flashlight, soft ones from big fixtures "
	"(r_vkShadowSoftness 4 = as measured, 8 = twice as soft); 0 = r_vkShadowSoftness is the radius of every light" );
// Code Modification - Visible Penumbras: half of id's lamps came out smaller than 1.3 units (3 cm), and half shadows of a
// pixel or two look like the stencil shadows of 2004. At 3 a ceiling lamp is as wide as the fixtures it hangs in, so a
// shadow is sharp where something touches the floor and dissolves with the distance.
idCVar r_vkLampScale( "r_vkLampScale", "3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"with r_vkLampSizes, how large the lamps are for soft shadows: 1 = small ones, whose shadows look much like Doom 3's hard ones", 0.0f, 8.0f );
// Code Modification - Flashlight Beam: a picture instead of the game's, same cost
idCVar r_vkFlashlightBeam( "r_vkFlashlightBeam", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"the flashlight's beam looks like a real one: hot center, dim spill, the rings of its reflector; 0 = the game's own picture" );
// Code Modification - Shadow Filter: about 0.4 ms at 1080p (an estimate, from the number of texture reads); 0 records
// no pass, and the lighting pass writes the finished image as before
idCVar r_vkShadowFilter( "r_vkShadowFilter", "40", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"smooths the noise of soft shadows: widest half shadow in pixels at 1080p that is filtered; 0 = off", 0.0f, 64.0f );
// End of Code Modification - Shadow Filter
// Code Modification - Vulkan Renderer SSAO: ground truth ambient occlusion (gtao.comp) of the light without a
// direction: Doom 3's ambient light shaders and the GI bounce. About 0.3 ms at 1080p (half resolution, 24
// samples per pixel, plus a 5x5 blur); 0 skips both passes and the lighting reads nothing more.
idCVar r_vkSSAO( "r_vkSSAO", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: screen space ambient occlusion (GTAO) of the ambient lights and the bounce light" );
idCVar r_vkSSAORadius( "r_vkSSAORadius", "32", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: SSAO search radius in world units", 4.0f, 256.0f );
idCVar r_vkSSAOStrength( "r_vkSSAOStrength", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: SSAO strength (0 = none, 1 = full occlusion)", 0.0f, 1.0f );
idCVar r_vkSSAOMultiBounce( "r_vkSSAOMultiBounce", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: SSAO gives back the light bright surfaces bounce inside a crease" );
idCVar r_vkSSAOMaxPixels( "r_vkSSAOMaxPixels", "96", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: longest SSAO search on screen in render pixels (close surfaces)", 8, 512 );
// End of Code Modification - Vulkan Renderer SSAO
// Code Modification - Light Reach: a little more work per tile in the light tile pass, less for each of its pixels
idCVar r_vkLightVolumes( "r_vkLightVolumes", "1", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: a light tile leaves out the lights whose volume none of its pixels is in; 0 = it only looks at their screen rectangle and distance" );
extern idCVar r_vkLightAreas;	// tr_light.cpp
// End of Code Modification - Light Reach
idCVar r_vkMaxLights( "r_vkMaxLights", "1024", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: most light stages lit per view", 16, 8192 );
idCVar r_vkLightsPerTile( "r_vkLightsPerTile", "128", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: most lights per 16x16 pixel tile (further ones are dropped)", 8, 1024 );
idCVar r_vkFanShafts( "r_vkFanShafts", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strength of the light shafts below turning fans (\"shafts\" in wallpanels/*.txt), 0 = none; needs r_vkVolumetricFog 1" );	// Code Modification - Turning Fans
idCVar r_vkVRCSLighting( "r_vkVRCSLighting", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: the lighting pass uses the material pass's VRCS rates (with r_vkVRCS)" );
idCVar r_vkShowLighting( "r_vkShowLighting", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Vulkan renderer: instead of the lit image: 1 the SSDO visibility, 2 the ambient occlusion (r_vkSSAO or r_vkRTAO), 3 the bounce light alone, as strong as it would be on white surfaces with r_vkGIIntensity 1", 0, 3 );

extern idCVar r_vkVRCS;		// vk_material.cpp
extern idCVar r_vkVRCSSharp;	// vk_material.cpp
extern idCVar r_vkGIIntensity;	// Code Modification - Vulkan Renderer Stage 7: vk_gi.cpp

const int VK_LIGHT_TILE = 16;
const int VK_LIGHTING_GROUP = 8;

// mirrors LightingConstants in shaders/lighting_common.glsl (std140)
typedef struct {
	float		viewProj[16];
	float		invRows[3][4];
	float		w0[4];
	float		viewOrigin[4];
	float		renderSize[4];
	uint32_t	counts[4];		// lights, tiles x, tiles y, lights per tile
	uint32_t	options[4];		// VK_LIGHTING_* bits, frame number, GI gather scale (stage 7)
	float		shadow[4];		// bias, bias per view distance, light radius
	float		ssdo[4];		// radius, strength, depth tolerance, GI intensity (stage 7)
	float		ssao[4];		// Code Modification - Vulkan Renderer SSAO: radius, strength, multi bounce, most pixels
	float		penumbra[4];	// Code Modification - Shadow Filter: pixels per unit at distance 1, widest blur in pixels
	// Code Modification - Shadow Memory
	float		prevViewProj[16];
	uint32_t	shadowMemory[4];	// first tile of last frame's half, of this frame's half, tiles per row, 1 = in use
	float		prevRenderSize[4];	// width, height, 1 = last frame's half holds something
	// End of Code Modification - Shadow Memory
} vkLightingConstants_t;

const uint32_t VK_LIGHTING_SHADOWS		= 1;
const uint32_t VK_LIGHTING_SSDO			= 2;
const uint32_t VK_LIGHTING_VRCS			= 4;
// Code Modification - Light Reach
const uint32_t VK_LIGHTING_TIGHT		= 512;
const uint32_t VK_LIGHTING_AREAS		= 1024;
// End of Code Modification - Light Reach
const uint32_t VK_LIGHTING_PBR			= 8;
const uint32_t VK_LIGHTING_SPECULAR		= 16;
const uint32_t VK_LIGHTING_GI			= 32;	// Code Modification - Vulkan Renderer Stage 7: indirect diffuse
const uint32_t VK_LIGHTING_SSAO			= 64;	// Code Modification - Vulkan Renderer SSAO
const uint32_t VK_LIGHTING_LINEAR		= 128;	// Code Modification - Linear Light
const uint32_t VK_LIGHTING_FILTER		= 256;	// Code Modification - Shadow Filter
const uint32_t VK_LIGHTING_SHARP		= 2048;
const uint32_t VK_LIGHTING_BOUNCE_OPEN	= 4096;
const uint32_t VK_LIGHTING_SHOW_BOUNCE	= 8192;

typedef struct {
	int32_t		viewport[4];
	int32_t		renderSize[2];
	uint32_t	mode;
	uint32_t	hdr;			// Code Modification - Vulkan Renderer Stage 9: 1 = no clamp (the post chain tone maps)
	float		fog[4];			// Code Modification - Vulkan Renderer Stage 7: near, far, slices, enabled
} vkCompositeParms_t;

static struct vkLightingState_t {	// Code Modification - Static Struct Names: a named type (was anonymous): MSVC gives anonymous structs of the same variable name in different files one shared constructor (vk_meshlod.cpp also has a vkl)
	bool							initialized;

	nvrhi::ShaderHandle				cullCS, ssdoCS, blurCS, lightCS, compositeVS, compositePS;
	nvrhi::BindingLayoutHandle		cullLayout, ssdoLayout, blurLayout, lightLayout, compositeLayout;
	nvrhi::ComputePipelineHandle	cullPipeline, ssdoPipeline, blurPipeline, lightPipeline;
	// Code Modification - Vulkan Renderer SSAO: GTAO and its blur share the SSDO passes' layouts
	nvrhi::ShaderHandle				ssaoCS, ssaoBlurCS;
	nvrhi::ComputePipelineHandle	ssaoPipeline, ssaoBlurPipeline;
	nvrhi::TextureHandle			ssaoRaw, ssaoBlurred;
	nvrhi::BindingSetHandle			ssaoSet, ssaoBlurSet;
	// End of Code Modification - Vulkan Renderer SSAO
	nvrhi::GraphicsPipelineHandle	compositePipeline;
	nvrhi::IFramebuffer *			compositePipelineFor;

	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				lightBuffer;
	uint32_t						lightCapacity;
	nvrhi::BufferHandle				tileLights;
	uint64_t						tileLightsBytes;
	nvrhi::rt::AccelStructHandle	emptyTlas;		// bound when there is no ray tracing world
	// Code Modification - Shadow Memory: two halves, last frame's and this frame's
	nvrhi::BufferHandle				shadowMemory;
	uint32_t						shadowMemoryTiles;	// per half
	uint64_t						shadowMemorySerial;	// frame that filled a half last
	uint32_t						shadowMemoryHalf;
	float							shadowPrevViewProj[16];
	int								shadowPrevSize[2];
	const void *					slotLight[32];		// which light has which bit (compared only, it may be gone)
	int								slotStage[32];
	uint64_t						slotSerial[32];		// frame it was last seen
	// End of Code Modification - Shadow Memory

	// window sized targets
	nvrhi::TextureHandle			litImage;
	nvrhi::TextureHandle			ssdoRaw, ssdoBlurred;
	int								targetWidth, targetHeight;

	nvrhi::BindingSetHandle			cullSet, ssdoSet, blurSet, compositeSet;
	nvrhi::BindingSetHandle			lightSets[VK_MAX_FRAMES + 1];
	const void *					lightSetTlas[VK_MAX_FRAMES + 1];
	const void *					setKey[19];	// Code Modification - Vulkan Renderer SSAO: + the SSAO target; Shadow Filter: + the share
	// Code Modification - Shadow Filter: 50 MB at 1080p while r_vkShadowFilter is on, one texel each while it is off
	nvrhi::ShaderHandle				filterCS;
	nvrhi::BindingLayoutHandle		filterLayout;
	nvrhi::ComputePipelineHandle	filterPipeline;
	nvrhi::TextureHandle			unshadowed, share[2];
	nvrhi::BindingSetHandle			filterSets[2];
	bool							filterTargets;
	// End of Code Modification - Shadow Filter

	// this view (main thread -> recording threads)
	std::vector<vkGpuLight_t>		lights;
	std::vector<vkLightBounds_t>	lightBounds;	// Code Modification - Vulkan Renderer Stage 7: world bounds per light (light grid)
	vkLightingConstants_t			frameConstants;
	nvrhi::BindingSetHandle			frameLightSet;
	bool							buildEmptyTlas;
	int								renderWidth, renderHeight;
	int								viewportRect[4];
	bool							haveView;
	int								numViewLights;	// Code Modification - Glass Reflections: the lights after these are only for mirror images
	// Code Modification - Vulkan Renderer Stage 6: the TLAS this view's shadow rays use (the empty one when
	// there is none), for the forward interaction pass
	nvrhi::rt::IAccelStruct *		frameTlas;
	bool							frameTlasReal;
	// End of Code Modification - Vulkan Renderer Stage 6
} vkl;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_LightingShader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->Warning( "Vulkan: shader %s is missing", name );
		return nullptr;
	}
	return vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( type ), bin->code, bin->size );
}

static nvrhi::BindingLayoutDesc VK_LightingLayoutDesc( nvrhi::ShaderType visibility ) {
	nvrhi::BindingLayoutDesc desc;
	desc.visibility = visibility;
	desc.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	return desc;
}

void VK_Lighting_Init( void ) {
	memset( vkl.setKey, 0, sizeof( vkl.setKey ) );
	memset( vkl.lightSetTlas, 0, sizeof( vkl.lightSetTlas ) );
	vkl.cullCS = VK_LightingShader( "light_cull.comp", nvrhi::ShaderType::Compute );
	vkl.ssdoCS = VK_LightingShader( "ssdo.comp", nvrhi::ShaderType::Compute );
	vkl.blurCS = VK_LightingShader( "ssdo_blur.comp", nvrhi::ShaderType::Compute );
	// Code Modification - Vulkan Renderer SSAO
	vkl.ssaoCS = VK_LightingShader( "gtao.comp", nvrhi::ShaderType::Compute );
	vkl.ssaoBlurCS = VK_LightingShader( "gtao_blur.comp", nvrhi::ShaderType::Compute );
	// End of Code Modification - Vulkan Renderer SSAO
	vkl.lightCS = vkr.rayQuery ? VK_LightingShader( "lighting.comp", nvrhi::ShaderType::Compute ) : nullptr;
	vkl.compositeVS = VK_LightingShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkl.compositePS = VK_LightingShader( "lighting_composite.frag", nvrhi::ShaderType::Pixel );

	// light tiles: constants, lights, view depth, IDs -> tile lists
	nvrhi::BindingLayoutDesc cull = VK_LightingLayoutDesc( nvrhi::ShaderType::Compute );
	cull.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	cull.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	cull.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 2 ) );
	// Code Modification - Light Reach: instances and clusters
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 3 ) );
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 4 ) );
	// End of Code Modification - Light Reach
	cull.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vkl.cullLayout = vkr.device->createBindingLayout( cull );

	// SSDO: constants, view depth, IDs, normals -> half resolution occlusion
	nvrhi::BindingLayoutDesc ssdo = VK_LightingLayoutDesc( nvrhi::ShaderType::Compute );
	ssdo.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	ssdo.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	ssdo.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 2 ) );
	ssdo.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 3 ) );
	ssdo.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	vkl.ssdoLayout = vkr.device->createBindingLayout( ssdo );

	nvrhi::BindingLayoutDesc blur = VK_LightingLayoutDesc( nvrhi::ShaderType::Compute );
	blur.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	blur.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	blur.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 4 ) );
	blur.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	vkl.blurLayout = vkr.device->createBindingLayout( blur );

	// lighting: G-buffer, light tiles, SSDO, the scene (alpha tested shadow casters), the TLAS
	nvrhi::BindingLayoutDesc light = VK_LightingLayoutDesc( nvrhi::ShaderType::Compute );
	light.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	light.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	for ( int i = 1; i <= 8; i++ ) {
		light.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	light.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 9 ) );
	light.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 10 ) );
	for ( int i = 11; i <= 16; i++ ) {
		light.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( i ) );
	}
	light.addItem( nvrhi::BindingLayoutItem::RayTracingAccelStruct( 17 ) );
	// Code Modification - Vulkan Renderer Stage 7: the GI result (SH red, green, blue, gather guide)
	for ( int i = 18; i <= 21; i++ ) {
		light.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
	}
	// End of Code Modification - Vulkan Renderer Stage 7
	light.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 22 ) );	// Code Modification - Vulkan Renderer SSAO
	light.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	light.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	// Code Modification - Shadow Filter
	light.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 2 ) );
	light.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 3 ) );
	vkl.filterCS = VK_LightingShader( "shadow_filter.comp", nvrhi::ShaderType::Compute );
	nvrhi::BindingLayoutDesc filter = VK_LightingLayoutDesc( nvrhi::ShaderType::Compute );
	filter.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 3 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 23 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 24 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	filter.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 1 ) );
	filter.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( uint32_t ) ) );
	vkl.filterLayout = vkr.device->createBindingLayout( filter );
	if ( vkl.filterCS ) {
		vkl.filterPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.filterCS ).addBindingLayout( vkl.filterLayout ) );
	}
	if ( !vkl.filterPipeline ) {
		common->Warning( "Vulkan: the shadow filter couldn't be created, r_vkShadowFilter does nothing" );
	}
	// End of Code Modification - Shadow Filter
	light.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 1 ) );	// Code Modification - Shadow Memory
	vkl.lightLayout = vkr.device->createBindingLayout( light );

	nvrhi::BindingLayoutDesc composite = VK_LightingLayoutDesc( nvrhi::ShaderType::All );
	composite.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	composite.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 1 ) );
	// Code Modification - Vulkan Renderer Stage 7: the fog (view distance, integrated froxels, sampler)
	composite.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 2 ) );
	composite.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 3 ) );
	composite.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ) );
	composite.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 4 ) );	// ambient occlusion, for r_vkShowLighting 2
	// End of Code Modification - Vulkan Renderer Stage 7
	composite.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkCompositeParms_t ) ) );
	vkl.compositeLayout = vkr.device->createBindingLayout( composite );

	if ( vkl.cullCS ) {
		vkl.cullPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.cullCS ).addBindingLayout( vkl.cullLayout ) );
	}
	if ( vkl.ssdoCS ) {
		vkl.ssdoPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.ssdoCS ).addBindingLayout( vkl.ssdoLayout ) );
	}
	if ( vkl.blurCS ) {
		vkl.blurPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.blurCS ).addBindingLayout( vkl.blurLayout ) );
	}
	// Code Modification - Vulkan Renderer SSAO: same bindings as SSDO (gtao.comp) and its blur
	if ( vkl.ssaoCS ) {
		vkl.ssaoPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.ssaoCS ).addBindingLayout( vkl.ssdoLayout ) );
	}
	if ( vkl.ssaoBlurCS ) {
		vkl.ssaoBlurPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.ssaoBlurCS ).addBindingLayout( vkl.blurLayout ) );
	}
	if ( !vkl.ssaoPipeline || !vkl.ssaoBlurPipeline ) {
		common->Warning( "Vulkan: the SSAO pipelines couldn't be created, r_vkSSAO does nothing" );
	}
	// End of Code Modification - Vulkan Renderer SSAO
	if ( vkl.lightCS ) {
		vkl.lightPipeline = vkr.device->createComputePipeline( nvrhi::ComputePipelineDesc().setComputeShader( vkl.lightCS )
			.addBindingLayout( vkl.lightLayout ).addBindingLayout( VK_BindlessLayout() ) );
	}

	{
		nvrhi::BufferDesc desc;
		desc.byteSize = sizeof( vkLightingConstants_t );
		desc.isConstantBuffer = true;
		desc.debugName = "lighting constants";
		desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
		desc.keepInitialState = true;
		vkl.constants = vkr.device->createBuffer( desc );
	}
	if ( vkr.rayQuery ) {
		nvrhi::rt::AccelStructDesc desc;
		desc.setDebugName( "empty TLAS" );
		desc.setTopLevelMaxInstances( 1 );
		vkl.emptyTlas = vkr.device->createAccelStruct( desc );
	}
	vkl.buildEmptyTlas = true;
	vkl.lightCapacity = 0;
	vkl.tileLightsBytes = 0;
	vkl.targetWidth = vkl.targetHeight = 0;
	vkl.compositePipelineFor = NULL;
	vkl.haveView = false;
	vkl.initialized = vkl.cullPipeline && vkl.ssdoPipeline && vkl.blurPipeline && vkl.lightPipeline && vkl.compositePS
		&& vkl.compositeVS && vkl.emptyTlas;
	if ( !vkl.initialized ) {
		common->Warning( "Vulkan: the lighting pipelines couldn't be created, 3D views stay unlit" );
	}
}

void VK_Lighting_Shutdown( void ) {
	vkl.initialized = false;
	vkl.haveView = false;
	vkl.cullSet = vkl.ssdoSet = vkl.blurSet = vkl.compositeSet = vkl.frameLightSet = nullptr;
	// Code Modification - Vulkan Renderer SSAO
	vkl.ssaoSet = vkl.ssaoBlurSet = nullptr;
	vkl.ssaoPipeline = vkl.ssaoBlurPipeline = nullptr;
	vkl.ssaoCS = vkl.ssaoBlurCS = nullptr;
	vkl.ssaoRaw = vkl.ssaoBlurred = nullptr;
	// End of Code Modification - Vulkan Renderer SSAO
	// Code Modification - Shadow Filter
	vkl.filterCS = nullptr;
	vkl.filterLayout = nullptr;
	vkl.filterPipeline = nullptr;
	vkl.unshadowed = vkl.share[0] = vkl.share[1] = nullptr;
	vkl.filterSets[0] = vkl.filterSets[1] = nullptr;
	// End of Code Modification - Shadow Filter
	for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
		vkl.lightSets[i] = nullptr;
		vkl.lightSetTlas[i] = NULL;
	}
	vkl.cullPipeline = vkl.ssdoPipeline = vkl.blurPipeline = vkl.lightPipeline = nullptr;
	vkl.compositePipeline = nullptr;
	vkl.cullLayout = vkl.ssdoLayout = vkl.blurLayout = vkl.lightLayout = vkl.compositeLayout = nullptr;
	vkl.cullCS = vkl.ssdoCS = vkl.blurCS = vkl.lightCS = vkl.compositeVS = vkl.compositePS = nullptr;
	vkl.constants = vkl.lightBuffer = vkl.tileLights = nullptr;
	vkl.emptyTlas = nullptr;
	vkl.litImage = vkl.ssdoRaw = vkl.ssdoBlurred = nullptr;
	vkl.shadowMemory = nullptr;	// Code Modification - Shadow Memory
	vkl.lightCapacity = 0;
	vkl.tileLightsBytes = 0;
	vkl.targetWidth = vkl.targetHeight = 0;
	vkl.lights.clear();
	vkl.lightBounds.clear();	// Code Modification - Vulkan Renderer Stage 7
	memset( vkl.setKey, 0, sizeof( vkl.setKey ) );
}

/*
================================================================================================

	Resources

================================================================================================
*/

static nvrhi::TextureHandle VK_LightingTarget( const char *name, int width, int height, nvrhi::Format format ) {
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

static nvrhi::BufferHandle VK_LightingBuffer( const char *name, uint64_t bytes, uint32_t stride, bool uav ) {
	nvrhi::BufferDesc desc;
	desc.byteSize = bytes;
	desc.structStride = stride;
	desc.canHaveUAVs = uav;
	desc.debugName = name;
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createBuffer( desc );
}

static bool VK_ShadowFilterOn( void ) {
	return r_vkShadowFilter.GetFloat() > 0.0f && r_vkShadowSoftness.GetFloat() > 0.0f && r_vkShadows.GetBool() && vkl.filterPipeline;
}

static void VK_EnsureLightingResources( int numLights, int lightsPerTile ) {
	// Code Modification - Shadow Filter
	const bool filter = VK_ShadowFilterOn();
	if ( !vkl.unshadowed || vkl.filterTargets != filter || vkl.targetWidth != vkr.width || vkl.targetHeight != vkr.height ) {
		vkl.filterTargets = filter;
		const int w = filter ? vkr.width : 1, h = filter ? vkr.height : 1;
		vkl.unshadowed = VK_LightingTarget( "unshadowed light", w, h, nvrhi::Format::RGBA16_FLOAT );
		vkl.share[0] = VK_LightingTarget( "shadow share", w, h, nvrhi::Format::RGBA16_FLOAT );
		vkl.share[1] = VK_LightingTarget( "shadow share filtered", w, h, nvrhi::Format::RGBA16_FLOAT );
	}
	// End of Code Modification - Shadow Filter
	if ( !vkl.litImage || vkl.targetWidth != vkr.width || vkl.targetHeight != vkr.height ) {
		vkl.targetWidth = vkr.width;
		vkl.targetHeight = vkr.height;
		vkl.litImage = VK_LightingTarget( "lit image", vkr.width, vkr.height, nvrhi::Format::RGBA16_FLOAT );
		vkl.ssdoRaw = VK_LightingTarget( "SSDO", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::RGBA8_UNORM );
		vkl.ssdoBlurred = VK_LightingTarget( "SSDO blurred", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::RGBA8_UNORM );
		// Code Modification - Vulkan Renderer SSAO: 2 x 0.5 MB at 1080p
		vkl.ssaoRaw = VK_LightingTarget( "SSAO", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::R8_UNORM );
		vkl.ssaoBlurred = VK_LightingTarget( "SSAO blurred", ( vkr.width + 1 ) / 2, ( vkr.height + 1 ) / 2, nvrhi::Format::R8_UNORM );
		// End of Code Modification - Vulkan Renderer SSAO
		// Code Modification - Shadow Memory: made with the lit image, whose change also makes new binding sets
		vkl.shadowMemoryTiles = (uint32_t)( ( ( vkr.width + 7 ) / 8 ) * ( ( vkr.height + 7 ) / 8 ) );
		vkl.shadowMemory = VK_LightingBuffer( "shadow memory", (uint64_t)vkl.shadowMemoryTiles * 2 * 16, 16, true );
		vkl.shadowMemorySerial = 0;
		// End of Code Modification - Shadow Memory
	}
	if ( !vkl.lightBuffer || vkl.lightCapacity < (uint32_t)numLights ) {
		vkl.lightCapacity = Max( 64u, (uint32_t)numLights * 2 );
		vkl.lightBuffer = VK_LightingBuffer( "lights", (uint64_t)vkl.lightCapacity * sizeof( vkGpuLight_t ), sizeof( vkGpuLight_t ), false );
	}
	int tilesX = ( vkr.width + VK_LIGHT_TILE - 1 ) / VK_LIGHT_TILE;
	int tilesY = ( vkr.height + VK_LIGHT_TILE - 1 ) / VK_LIGHT_TILE;
	uint64_t bytes = (uint64_t)tilesX * tilesY * ( lightsPerTile + 1 ) * sizeof( uint32_t );
	if ( !vkl.tileLights || vkl.tileLightsBytes < bytes ) {
		vkl.tileLightsBytes = bytes;
		vkl.tileLights = VK_LightingBuffer( "light tiles", bytes, sizeof( uint32_t ), true );
	}
	VK_GI_EnsureTargets();	// Code Modification - Vulkan Renderer Stage 7: bound by the lighting and composite sets
}

static void VK_EnsureLightingSets( void ) {
	const void *key[19] = {	// Code Modification - Vulkan Renderer SSAO: 17 (+ the SSAO target)
		vkl.lightBuffer.Get(), vkl.tileLights.Get(), vkl.litImage.Get(), vkl.ssdoRaw.Get(), VK_Material_ViewDepth(),
		VK_VisBuffer_IDs(), VK_Material_GBuffer( 0 ), VK_Material_TileRates(), VK_Scene_Instances(), VK_Scene_Geometries(),
		VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(), VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes(),
		VK_GI_Irradiance( 0 ), VK_GI_FogVolume(),	// Code Modification - Vulkan Renderer Stage 7: GI targets
		vkl.ssaoRaw.Get(),	// Code Modification - Vulkan Renderer SSAO
		vkl.unshadowed.Get(),	// Code Modification - Shadow Filter
		VK_VisBuffer_Clusters() };	// Code Modification - Light Reach
	if ( !memcmp( key, vkl.setKey, sizeof( key ) ) && vkl.cullSet ) {
		return;
	}
	memcpy( vkl.setKey, key, sizeof( key ) );
	for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
		vkl.lightSets[i] = nullptr;
		vkl.lightSetTlas[i] = NULL;
	}

	nvrhi::BindingSetDesc cull;
	cull.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkl.lightBuffer ) );
	cull.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	cull.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	// Code Modification - Light Reach
	cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 3, VK_Scene_Instances() ) );
	cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 4, VK_VisBuffer_Clusters() ) );
	// End of Code Modification - Light Reach
	cull.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vkl.tileLights ) );
	vkl.cullSet = vkr.device->createBindingSet( cull, vkl.cullLayout );

	nvrhi::BindingSetDesc ssdo;
	ssdo.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	ssdo.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	ssdo.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	ssdo.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
	ssdo.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.ssdoRaw ) );
	vkl.ssdoSet = vkr.device->createBindingSet( ssdo, vkl.ssdoLayout );

	nvrhi::BindingSetDesc blur;
	blur.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkl.ssdoRaw ) );
	blur.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.ssdoBlurred ) );
	vkl.blurSet = vkr.device->createBindingSet( blur, vkl.blurLayout );

	// Code Modification - Vulkan Renderer SSAO: the SSDO layouts, other targets
	nvrhi::BindingSetDesc ssao;
	ssao.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	ssao.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	ssao.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_VisBuffer_IDs() ) );
	ssao.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
	ssao.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.ssaoRaw ) );
	vkl.ssaoSet = vkr.device->createBindingSet( ssao, vkl.ssdoLayout );

	nvrhi::BindingSetDesc ssaoBlur;
	ssaoBlur.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	ssaoBlur.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	ssaoBlur.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkl.ssaoRaw ) );
	ssaoBlur.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.ssaoBlurred ) );
	vkl.ssaoBlurSet = vkr.device->createBindingSet( ssaoBlur, vkl.blurLayout );
	// End of Code Modification - Vulkan Renderer SSAO

	// Code Modification - Shadow Filter: pass 0 filters share 0 into 1, pass 1 reads that and completes the lit image
	for ( int i = 0; i < 2 && vkl.filterPipeline; i++ ) {
		nvrhi::BindingSetDesc filter;
		filter.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_Material_GBuffer( VK_GBUFFER_NORMAL ) ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_SRV( 23, vkl.share[i] ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_SRV( 24, vkl.unshadowed ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.litImage ) );
		filter.addItem( nvrhi::BindingSetItem::Texture_UAV( 1, vkl.share[i ^ 1] ) );
		filter.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( uint32_t ) ) );
		vkl.filterSets[i] = vkr.device->createBindingSet( filter, vkl.filterLayout );
	}
	// End of Code Modification - Shadow Filter

	nvrhi::BindingSetDesc composite;
	composite.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkl.litImage ) );
	composite.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkl.ssdoBlurred ) );
	// Code Modification - Vulkan Renderer Stage 7
	composite.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_ViewDepth() ) );
	composite.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, VK_GI_FogVolume() ) );
	composite.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( 13 ) ) );	// linear, clamp
	composite.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkl.ssaoBlurred ) );
	// End of Code Modification - Vulkan Renderer Stage 7
	composite.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkCompositeParms_t ) ) );
	vkl.compositeSet = vkr.device->createBindingSet( composite, vkl.compositeLayout );
}

// the lighting set of a TLAS (one per frame slot, plus the empty one), made once per resource change
static nvrhi::IBindingSet *VK_LightingSet( nvrhi::rt::IAccelStruct *tlas ) {
	int freeSlot = -1;
	for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
		if ( vkl.lightSets[i] && vkl.lightSetTlas[i] == tlas ) {
			return vkl.lightSets[i];
		}
		if ( !vkl.lightSets[i] && freeSlot < 0 ) {
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 ) {
		// a TLAS was replaced (grown): start over
		for ( int i = 0; i <= VK_MAX_FRAMES; i++ ) {
			vkl.lightSets[i] = nullptr;
			vkl.lightSetTlas[i] = NULL;
		}
		freeSlot = 0;
	}
	nvrhi::IResource *srvTextures[8] = {
		VK_Material_ViewDepth(), VK_VisBuffer_IDs(), VK_Material_GBuffer( VK_GBUFFER_NORMAL ), vkl.ssdoBlurred,
		VK_Material_GBuffer( VK_GBUFFER_ALBEDO ), VK_Material_GBuffer( VK_GBUFFER_SPECULAR ), VK_Material_GBuffer( VK_GBUFFER_PARAMS ),
		VK_Material_GBuffer( VK_GBUFFER_EMISSIVE ) };
	nvrhi::IBuffer *sceneBuffers[6] = {
		VK_Scene_Instances(), VK_Scene_Geometries(), VK_Scene_StaticVertices(), VK_Scene_DynamicVertices(),
		VK_Scene_StaticIndexes(), VK_Scene_DynamicIndexes() };
	nvrhi::BindingSetDesc light;
	light.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkl.constants ) );
	light.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vkl.lightBuffer ) );
	for ( int i = 0; i < 8; i++ ) {
		light.addItem( nvrhi::BindingSetItem::Texture_SRV( i + 1, static_cast<nvrhi::ITexture *>( srvTextures[i] ) ) );
	}
	light.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 9, vkl.tileLights ) );
	light.addItem( nvrhi::BindingSetItem::Texture_SRV( 10, VK_Material_TileRates() ) );
	for ( int i = 0; i < 6; i++ ) {
		light.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 11 + i, sceneBuffers[i] ) );
	}
	light.addItem( nvrhi::BindingSetItem::RayTracingAccelStruct( 17, tlas ) );
	// Code Modification - Vulkan Renderer Stage 7
	for ( int i = 0; i < 4; i++ ) {
		light.addItem( nvrhi::BindingSetItem::Texture_SRV( 18 + i, VK_GI_Irradiance( i ) ) );
	}
	// End of Code Modification - Vulkan Renderer Stage 7
	light.addItem( nvrhi::BindingSetItem::Texture_SRV( 22, vkl.ssaoBlurred ) );	// Code Modification - Vulkan Renderer SSAO
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		light.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	light.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vkl.litImage ) );
	// Code Modification - Shadow Filter
	light.addItem( nvrhi::BindingSetItem::Texture_UAV( 2, vkl.unshadowed ) );
	light.addItem( nvrhi::BindingSetItem::Texture_UAV( 3, vkl.share[0] ) );
	// End of Code Modification - Shadow Filter
	light.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 1, vkl.shadowMemory ) );	// Code Modification - Shadow Memory
	vkl.lightSets[freeSlot] = vkr.device->createBindingSet( light, vkl.lightLayout );
	vkl.lightSetTlas[freeSlot] = tlas;
	return vkl.lightSets[freeSlot];
}

/*
================================================================================================

	Light list (main thread)

================================================================================================
*/

// a light image as a 2D bindless code; cube and 3D projections (rare in light shaders) light as white
static uint32_t VK_LightTextureCode( idImage *image ) {
	vkTextureRef_t ref;
	if ( image ) {
		image->Bind();	// loads it and puts it into the bindless table
		ref = VK_GetTexture( image->texnum );
	} else {
		ref = VK_WhiteTexture( false );
	}
	if ( ref.cube || ref.is3D ) {
		ref = VK_WhiteTexture( false );
	}
	return (uint32_t)ref.slot | ( (uint32_t)ref.sampler << 24 );
}

static void VK_CopyPlane( float dest[4], const idPlane &p ) {
	dest[0] = p[0];
	dest[1] = p[1];
	dest[2] = p[2];
	dest[3] = p[3];
}

// Code Modification - Lamp Sizes: r_vkShadowSoftness was the radius of every lamp and stays the slider: at its default of 4
// the lamps have their own size
float VK_LampRadius( const viewLight_t *vLight ) {
	if ( !vLight || !r_vkLampSizes.GetBool() ) {
		return r_vkShadowSoftness.GetFloat();
	}
	const float softness = r_vkShadowSoftness.GetFloat() * 0.25f;
	// Code Modification - Visible Penumbras
	if ( vLight->parallel || vLight->shafts > 0.0f ) {
		return vLight->lampRadius * softness;
	}
	return Min( Min( vLight->lampRadius * r_vkLampScale.GetFloat(), 16.0f ) * softness, 24.0f );
	// End of Code Modification - Visible Penumbras
}
// End of Code Modification - Lamp Sizes

// Code Modification - Linear Light
bool VK_LinearLight( void ) {
	return r_vkLinearLight.GetBool();
}
// End of Code Modification - Linear Light
// Code Modification - Shadow Memory: a light keeps its bit while it is in view. A bit is given to another light
// only after eight frames, when nothing of the old one is left in the tiles. Without a free bit (more than 32
// lights at once) the light is traced by every pixel, as before.
static uint32_t VK_ShadowSlot( const void *light, int stage ) {
	if ( !light || !r_vkShadowMemory.GetBool() || !VK_Backend_IsHistoryView() ) {
		return 0;
	}
	int unused = -1;
	for ( int i = 0; i < 32; i++ ) {
		if ( vkl.slotLight[i] == light && vkl.slotStage[i] == stage && vkl.slotSerial[i] + 8 >= vkr.frameSerial ) {
			vkl.slotSerial[i] = vkr.frameSerial;
			return VK_LIGHT_HAS_SLOT | ( (uint32_t)i << VK_LIGHT_SLOT_SHIFT );
		}
		if ( unused < 0 && ( !vkl.slotLight[i] || vkl.slotSerial[i] + 8 < vkr.frameSerial ) ) {
			unused = i;
		}
	}
	if ( unused < 0 ) {
		return 0;
	}
	vkl.slotLight[unused] = light;
	vkl.slotStage[unused] = stage;
	vkl.slotSerial[unused] = vkr.frameSerial;
	return VK_LIGHT_HAS_SLOT | ( (uint32_t)unused << VK_LIGHT_SLOT_SHIFT );
}
// End of Code Modification - Shadow Memory

// Code Modification - Flashlight Beam: what a cheap bulb and a dented reflector throw on a wall. Black at the rim, as the
// light's volume ends there. The brightness of the middle is that of the game's picture, so monsters stay as visible.
static void VK_FlashlightImage( idImage *image ) {
	const int size = 256;
	static byte data[size][size][4];
	for ( int y = 0; y < size; y++ ) {
		for ( int x = 0; x < size; x++ ) {
			const float dx = ( x + 0.5f ) / size * 2.0f - 1.0f, dy = ( y + 0.5f ) / size * 2.0f - 1.0f;
			const float angle = atan2f( dy, dx );
			// the bulb sits a little off its axis: nothing is quite round
			const float r = sqrtf( ( dx - 0.02f ) * ( dx - 0.02f ) + ( dy + 0.015f ) * ( dy + 0.015f ) ) * ( 1.0f + 0.018f * sinf( angle * 3.0f + 0.7f ) );
			const float hot = expf( -r * r * 11.0f );
			const float ring = expf( -Square( ( r - 0.47f ) / 0.055f ) ) * ( 0.8f + 0.2f * sinf( angle * 5.0f + 1.0f ) );
			const float dark = expf( -Square( ( r - 0.34f ) / 0.06f ) );
			const float facets = 0.008f * sinf( angle * 24.0f ) * idMath::ClampFloat( 0.0f, 1.0f, r * 3.0f );
			float v = 0.46f + 0.54f * hot + 0.12f * ring - 0.04f * dark + facets;
			const float rim = idMath::ClampFloat( 0.0f, 1.0f, ( 0.94f - r ) / 0.14f );
			v = idMath::ClampFloat( 0.0f, 1.0f, v * rim * rim * ( 3.0f - 2.0f * rim ) );
			// warm in the middle, colder in the spill
			data[y][x][0] = (byte)idMath::FtoiFast( 255.0f * v );
			data[y][x][1] = (byte)idMath::FtoiFast( 255.0f * v * ( 0.955f + 0.02f * ( 1.0f - hot ) ) );
			data[y][x][2] = (byte)idMath::FtoiFast( 255.0f * v * ( 0.86f + 0.12f * ( 1.0f - hot ) ) );
			data[y][x][3] = 255;
		}
	}
	image->GenerateImage( (byte *)data, size, size, TF_LINEAR, false, TR_CLAMP_TO_ZERO, TD_HIGH_QUALITY );
}

idImage *VK_LightStageImage( const viewLight_t *vLight, idImage *image ) {
	if ( !vLight->flashlight || !r_vkFlashlightBeam.GetBool() ) {
		return image;
	}
	static idImage *beam = NULL;
	if ( !beam ) {
		beam = globalImages->ImageFromFunction( "_vkFlashlight", VK_FlashlightImage );
	}
	return beam;
}
// End of Code Modification - Flashlight Beam

static const int VK_MAX_MIRRORED_LIGHTS = 64;	// Code Modification - Glass Reflections: every cache entry of a glass ray tests them all

// Code Modification - Glass Reflections: also for the lights that only a mirror image sees (mirrored): they have no
// place on screen
// Code Modification - Lumen GI: + single: only this light, not the chain behind it; lights of the view that have nothing to
// light on screen are remembered, they still light the surroundings
static std::vector<const viewLight_t *> vk_offScreenLights;
static void VK_AddLevelLights( const viewDef_t *view, const viewLight_t *first, bool mirrored, int maxLights, bool single = false ) {
// End of Code Modification - Lumen GI
// End of Code Modification - Glass Reflections
	int noSpecVar = r_supportNoSpecular.GetInteger();
	bool allowNoSpecular = noSpecVar == 1 || ( noSpecVar == -1 && tr.allowNoSpecular );

	const idScreenRect &vp = view->viewport;
	int vpWidth = vp.x2 + 1 - vp.x1;
	int vpHeight = vp.y2 + 1 - vp.y1;
	float sx = (float)vkl.renderWidth / Max( vpWidth, 1 );
	float sy = (float)vkl.renderHeight / Max( vpHeight, 1 );
	const idVec3 &viewOrigin = view->renderView.vieworg;
	const idVec3 &forward = view->renderView.viewaxis[0];

	for ( const viewLight_t *vLight = first; vLight; vLight = single ? NULL : vLight->next ) {	// Code Modification - Lumen GI
		const idMaterial *lightShader = vLight->lightShader;
		const float *regs = vLight->shaderRegisters;
		if ( !lightShader || !regs || lightShader->IsFogLight() || lightShader->IsBlendLight() ) {
			continue;	// fog and blend lights draw with the translucent passes (stage 6)
		}
		// Code Modification - Spectrum Lights: a light with a spectrum only reveals surfaces of the same spectrum
		// (idInteraction::CreateInteraction). Those are translucent decals, lit by the forward interactions; in
		// this list the light would shine on everything else.
		if ( lightShader->Spectrum() != 0 ) {
			continue;
		}
		// End of Code Modification - Spectrum Lights
		if ( vLight->scissorRect.IsEmpty() && !mirrored ) {
			vk_offScreenLights.push_back( vLight );	// Code Modification - Lumen GI
			continue;
		}

		vkGpuLight_t base;
		memset( &base, 0, sizeof( base ) );
		// the scissor rectangle is relative to the viewport, bottom up, in viewport pixels
		const idScreenRect &sr = vLight->scissorRect;
		base.rect[0] = Max( 0, (int)idMath::Floor( sr.x1 * sx ) );
		base.rect[2] = Min( vkl.renderWidth - 1, (int)idMath::Ceil( ( sr.x2 + 1 ) * sx ) - 1 );
		base.rect[1] = Max( 0, (int)idMath::Floor( ( vpHeight - 1 - sr.y2 ) * sy ) );
		base.rect[3] = Min( vkl.renderHeight - 1, (int)idMath::Ceil( ( vpHeight - sr.y1 ) * sy ) - 1 );
		if ( ( base.rect[0] > base.rect[2] || base.rect[1] > base.rect[3] ) && !mirrored ) {
			vk_offScreenLights.push_back( vLight );	// Code Modification - Lumen GI
			continue;
		}
		// view distance range of the light volume (clip w = distance along the view axis)
		base.depthRange[0] = 0.0f;
		base.depthRange[1] = idMath::INFINITY;
		if ( vLight->frustumTris ) {
			const idBounds &b = vLight->frustumTris->bounds;
			float zMin = idMath::INFINITY, zMax = -idMath::INFINITY;
			for ( int c = 0; c < 8; c++ ) {
				idVec3 corner( b[c & 1][0], b[( c >> 1 ) & 1][1], b[( c >> 2 ) & 1][2] );
				float z = ( corner - viewOrigin ) * forward;
				zMin = Min( zMin, z );
				zMax = Max( zMax, z );
			}
			base.depthRange[0] = Max( zMin, 0.0f );
			base.depthRange[1] = zMax;
			if ( zMax < 0.0f && !mirrored ) {
				vk_offScreenLights.push_back( vLight );	// Code Modification - Lumen GI
				continue;	// behind the view
			}
		}
		// Code Modification - Vulkan Renderer Stage 7: the light's world bounds for the light grid
		vkLightBounds_t bounds;
		if ( vLight->frustumTris ) {
			const idBounds &b = vLight->frustumTris->bounds;
			for ( int a = 0; a < 3; a++ ) {
				bounds.mins[a] = b[0][a];
				bounds.maxs[a] = b[1][a];
			}
		} else {
			for ( int a = 0; a < 3; a++ ) {
				bounds.mins[a] = -idMath::INFINITY;
				bounds.maxs[a] = idMath::INFINITY;
			}
		}
		bounds.mins[3] = bounds.maxs[3] = 0.0f;
		// End of Code Modification - Vulkan Renderer Stage 7
		base.origin[0] = vLight->globalLightOrigin[0];
		base.origin[1] = vLight->globalLightOrigin[1];
		base.origin[2] = vLight->globalLightOrigin[2];
		base.origin[3] = VK_LampRadius( vLight );	// Code Modification - Lamp Sizes
		// Code Modification - Flashlight Beam
		if ( vLight->flashlight ) {
			base.flags |= VK_LIGHT_FLASHLIGHT;
		}
		// End of Code Modification - Flashlight Beam
		// Code Modification - Own Shadow
		if ( vLight->held ) {
			base.flags |= VK_LIGHT_HELD;
		}
		// End of Code Modification - Own Shadow
		// Code Modification - Light Reach
		base.areas[0] = (uint32_t)vLight->reachAreas;
		base.areas[1] = (uint32_t)( vLight->reachAreas >> 32 );
		// End of Code Modification - Light Reach
		VK_CopyPlane( base.falloff, vLight->lightProject[3] );
		// Code Modification - Light Volume Bounds: a scrolling or scaled light image must not move the volume
		VK_CopyPlane( base.volumeS, vLight->lightProject[0] );
		VK_CopyPlane( base.volumeT, vLight->lightProject[1] );
		// End of Code Modification - Light Volume Bounds
		base.falloffTexture = VK_LightTextureCode( vLight->falloffImage );
		if ( lightShader->IsAmbientLight() ) {
			base.flags |= VK_LIGHT_AMBIENT | VK_LIGHT_NO_SHADOWS | VK_LIGHT_NO_SPECULAR;
		}
		// the front end leaves the caster lists empty when nothing may shadow (noshadows lights, r_shadows 0)
		if ( mirrored ? vLight->castsNoShadows : ( !vLight->shadowMapCasters && !vLight->shadowMapLocalCasters ) ) {	// Code Modification - Glass Reflections
			base.flags |= VK_LIGHT_NO_SHADOWS;
		}
		// Code Modification - Fill Light Shadows
		else if ( vLight->fillShadows ) {
			base.flags |= VK_LIGHT_NO_SHADOWS | VK_LIGHT_FILL_SHADOWS;
		}
		// End of Code Modification - Fill Light Shadows
		// Code Modification - Render Thread: render snapshot of the lightDef's parms (r_renderThread)
		if ( allowNoSpecular && vLight->lightDef && vLight->noSpecular ) {
			base.flags |= VK_LIGHT_NO_SPECULAR;
		}
		// Code Modification - Render Thread: render snapshot
		if ( vLight->lightDef && vLight->parallel ) {
			base.flags |= VK_LIGHT_PARALLEL;
		}
		// Code Modification - Quake 4 Vulkan: renderLight_t::q4.noDynamicShadows (render snapshot)
		if ( vLight->q4NoDynamicShadows ) {
			base.flags |= VK_LIGHT_WORLD_SHADOWS;
		}
		// End of Code Modification - Quake 4 Vulkan

		for ( int s = 0; s < lightShader->GetNumStages(); s++ ) {
			const shaderStage_t *stage = lightShader->GetStage( s );
			if ( !regs[ stage->conditionRegister ] ) {
				continue;
			}
			vkGpuLight_t l = base;
			for ( int c = 0; c < 3; c++ ) {
				l.color[c] = r_lightScale.GetFloat() * regs[ stage->color.registers[c] ];
				// Code Modification - Flashlight Beam: on a wall that other lamps light too, adding up linear light leaves
				// less of the beam than the player is used to
				if ( vLight->flashlight && VK_LinearLight() ) {
					l.color[c] *= 1.3f;
				}
				// End of Code Modification - Flashlight Beam
			}
			if ( l.color[0] <= 0.0f && l.color[1] <= 0.0f && l.color[2] <= 0.0f ) {
				continue;
			}
			l.color[3] = vLight->shafts * r_vkFanShafts.GetFloat();	// Code Modification - Turning Fans
			// the stage's texture matrix is baked into the projection planes (RB_CreateSingleDrawInteractions)
			idPlane project[3] = { vLight->lightProject[0], vLight->lightProject[1], vLight->lightProject[2] };
			if ( stage->texture.hasMatrix ) {
				RB_GetShaderTextureMatrix( regs, &stage->texture, backEnd.lightTextureMatrix );
				RB_BakeTextureMatrixIntoTexgen( project, backEnd.lightTextureMatrix );
			}
			VK_CopyPlane( l.projectS, project[0] );
			VK_CopyPlane( l.projectT, project[1] );
			VK_CopyPlane( l.projectQ, project[2] );
			l.projectionTexture = VK_LightTextureCode( VK_LightStageImage( vLight, stage->texture.image ) );	// Code Modification - Flashlight Beam
			// Code Modification - Lumen GI: the address stands for the light, nothing is read through it (render thread)
			l.pad = ( (uint32_t)( (uintptr_t)vLight->lightDef >> 4 ) * 16u + (uint32_t)( s & 15 ) ) | 0x80000000u;
			// End of Code Modification - Lumen GI
			// Code Modification - Shadow Memory
			if ( !mirrored && !( l.flags & VK_LIGHT_NO_SHADOWS ) ) {
				l.flags |= VK_ShadowSlot( vLight->lightDef, s );
			}
			// End of Code Modification - Shadow Memory
			vkl.lights.push_back( l );
			vkl.lightBounds.push_back( bounds );	// Code Modification - Vulkan Renderer Stage 7
			if ( (int)vkl.lights.size() >= maxLights ) {
				return;
			}
		}
	}
}

// Code Modification - Vulkan Renderer Particles //////////////////////////////////////////////////////
// Particle effects that glow (embers of burning bodies, spark bursts) light their surroundings as point
// lights with ray traced shadows: one light per burning body or burst, not per particle, which would cost far
// more than it adds. They go after the level's lights within r_vkMaxLights.

// a soft round spot, 0 at its rim (the projection of the particle lights)
static void VK_PointDiscImage( idImage *image ) {
	const int size = 32;
	static byte data[size][size][4];
	for ( int y = 0; y < size; y++ ) {
		for ( int x = 0; x < size; x++ ) {
			float dx = ( x + 0.5f ) / size * 2.0f - 1.0f, dy = ( y + 0.5f ) / size * 2.0f - 1.0f;
			float v = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( dx * dx + dy * dy ) * 1.08f );
			byte b = (byte)idMath::FtoiFast( v * 255.0f );
			data[y][x][0] = data[y][x][1] = data[y][x][2] = data[y][x][3] = b;
		}
	}
	image->GenerateImage( (byte *)data, size, size, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

// 1 - z^2 across the light's height, 0 at both ends (its falloff)
static void VK_PointFalloffImage( idImage *image ) {
	const int size = 32;
	static byte data[2][size][4];
	for ( int x = 0; x < size; x++ ) {
		float d = ( x + 0.5f ) / size * 2.0f - 1.0f;
		float v = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - d * d * 1.08f );
		byte b = (byte)idMath::FtoiFast( v * 255.0f );
		for ( int y = 0; y < 2; y++ ) {
			data[y][x][0] = data[y][x][1] = data[y][x][2] = data[y][x][3] = b;
		}
	}
	image->GenerateImage( (byte *)data, size, 2, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

// the light's pixels at render resolution (top down) from its bounds; the whole view when the camera is
// inside or close to them
static bool VK_ParticleLightRect( const viewDef_t *view, const idBounds &b, int rect[4] ) {
	rect[0] = 0;
	rect[1] = 0;
	rect[2] = vkl.renderWidth - 1;
	rect[3] = vkl.renderHeight - 1;
	float x1 = 1.0f, y1 = 1.0f, x2 = -1.0f, y2 = -1.0f;
	for ( int c = 0; c < 8; c++ ) {
		idVec3 corner( b[c & 1][0], b[( c >> 1 ) & 1][1], b[( c >> 2 ) & 1][2] );
		idPlane eye, clip;
		R_TransformModelToClip( corner, view->worldSpace.modelViewMatrix, view->projectionMatrix, eye, clip );
		if ( clip[3] <= 1.0f ) {
			return true;
		}
		float nx = clip[0] / clip[3], ny = clip[1] / clip[3];
		x1 = Min( x1, nx );
		x2 = Max( x2, nx );
		y1 = Min( y1, ny );
		y2 = Max( y2, ny );
	}
	if ( x2 < -1.0f || x1 > 1.0f || y2 < -1.0f || y1 > 1.0f ) {
		return false;
	}
	x1 = idMath::ClampFloat( -1.0f, 1.0f, x1 );
	x2 = idMath::ClampFloat( -1.0f, 1.0f, x2 );
	y1 = idMath::ClampFloat( -1.0f, 1.0f, y1 );
	y2 = idMath::ClampFloat( -1.0f, 1.0f, y2 );
	rect[0] = Max( 0, (int)idMath::Floor( ( x1 * 0.5f + 0.5f ) * vkl.renderWidth ) );
	rect[2] = Min( vkl.renderWidth - 1, (int)idMath::Ceil( ( x2 * 0.5f + 0.5f ) * vkl.renderWidth ) );
	rect[1] = Max( 0, (int)idMath::Floor( ( 0.5f - y2 * 0.5f ) * vkl.renderHeight ) );
	rect[3] = Min( vkl.renderHeight - 1, (int)idMath::Ceil( ( 0.5f - y1 * 0.5f ) * vkl.renderHeight ) );
	return rect[0] <= rect[2] && rect[1] <= rect[3];
}

static void VK_AddParticleLights( const viewDef_t *view ) {
	static std::vector<vkParticleLight_t> particleLights;
	particleLights.clear();
	VK_Embers_Lights( view, particleLights );
	VK_Sparks_Lights( view, particleLights );
	VK_SparkLights_Lights( particleLights );
	if ( particleLights.empty() ) {
		return;
	}
	static idImage *disc = NULL, *falloff = NULL;
	if ( !disc ) {
		disc = globalImages->ImageFromFunction( "_vkPointDisc", VK_PointDiscImage );
		falloff = globalImages->ImageFromFunction( "_vkPointFalloff", VK_PointFalloffImage );
	}
	const uint32_t discCode = VK_LightTextureCode( disc );
	const uint32_t falloffCode = VK_LightTextureCode( falloff );
	const idVec3 &viewOrigin = view->renderView.vieworg;
	const idVec3 &forward = view->renderView.viewaxis[0];
	const int maxLights = r_vkMaxLights.GetInteger();
	for ( const vkParticleLight_t &p : particleLights ) {
		if ( (int)vkl.lights.size() >= maxLights ) {
			return;
		}
		const float r = p.radius;
		idBounds b( p.origin - idVec3( r, r, r ), p.origin + idVec3( r, r, r ) );
		vkGpuLight_t l;
		memset( &l, 0, sizeof( l ) );
		if ( !VK_ParticleLightRect( view, b, l.rect ) ) {
			continue;
		}
		float z = ( p.origin - viewOrigin ) * forward;
		if ( z + r < 0.0f ) {
			continue;
		}
		l.depthRange[0] = Max( 0.0f, z - r * 1.74f );	// the box's corners
		l.depthRange[1] = z + r * 1.74f;
		// Doom's point light planes: s, t and the falloff run 0..1 across the light's box
		const float inv = 0.5f / r;
		l.projectS[0] = inv;
		l.projectS[3] = 0.5f - p.origin.x * inv;
		l.projectT[1] = inv;
		l.projectT[3] = 0.5f - p.origin.y * inv;
		l.projectQ[3] = 1.0f;
		// Code Modification - Light Volume Bounds
		memcpy( l.volumeS, l.projectS, sizeof( l.volumeS ) );
		memcpy( l.volumeT, l.projectT, sizeof( l.volumeT ) );
		// End of Code Modification - Light Volume Bounds
		l.falloff[2] = inv;
		l.falloff[3] = 0.5f - p.origin.z * inv;
		l.origin[0] = p.origin.x;
		l.origin[1] = p.origin.y;
		l.origin[2] = p.origin.z;
		l.origin[3] = r_vkLampSizes.GetBool() ? 0.3f * r_vkShadowSoftness.GetFloat() : r_vkShadowSoftness.GetFloat();	// Code Modification - Lamp Sizes: a spark
		l.color[0] = r_lightScale.GetFloat() * p.color.x;
		l.color[1] = r_lightScale.GetFloat() * p.color.y;
		l.color[2] = r_lightScale.GetFloat() * p.color.z;
		l.color[3] = 0.0f;	// Code Modification - Turning Fans: no shafts
		l.projectionTexture = discCode;
		l.falloffTexture = falloffCode;
		l.flags = p.shadows ? 0 : VK_LIGHT_NO_SHADOWS;
		vkLightBounds_t bounds;
		for ( int a = 0; a < 3; a++ ) {
			bounds.mins[a] = b[0][a];
			bounds.maxs[a] = b[1][a];
		}
		bounds.mins[3] = bounds.maxs[3] = 0.0f;
		vkl.lights.push_back( l );
		vkl.lightBounds.push_back( bounds );
	}
}

static void VK_BuildLightList( const viewDef_t *view ) {
	vkl.lights.clear();
	vkl.lightBounds.clear();	// Code Modification - Vulkan Renderer Stage 7
	vk_offScreenLights.clear();	// Code Modification - Lumen GI
	VK_AddLevelLights( view, view->viewLights, false, r_vkMaxLights.GetInteger() );
	VK_AddParticleLights( view );
	// Code Modification - Glass Reflections: after the view's lights and not in their count, so neither the light tiles nor
	// the light grid see them; only the radiance cache entries of glass rays go through them
	vkl.numViewLights = (int)vkl.lights.size();
	if ( view->reflectionLights ) {
		VK_AddLevelLights( view, view->reflectionLights, true, vkl.numViewLights + VK_MAX_MIRRORED_LIGHTS );
	}
	// Code Modification - Lumen GI
	for ( size_t i = 0; view->giSurroundings && i < vk_offScreenLights.size() && (int)vkl.lights.size() < vkl.numViewLights + VK_MAX_MIRRORED_LIGHTS; i++ ) {
		VK_AddLevelLights( view, vk_offScreenLights[i], true, vkl.numViewLights + VK_MAX_MIRRORED_LIGHTS, true );
	}
	// End of Code Modification - Lumen GI
	// End of Code Modification - Glass Reflections
}
// End of Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////

// rows 0, 1 and 3 of the view projection, inverted: world position from ndc and clip w
static void VK_SetReconstruction( vkLightingConstants_t &c ) {
	const float *m = c.viewProj;	// column major: element ( row, col ) = m[col * 4 + row]
	const int rows[3] = { 0, 1, 3 };
	idMat3 a;
	for ( int r = 0; r < 3; r++ ) {
		for ( int col = 0; col < 3; col++ ) {
			a[r][col] = m[col * 4 + rows[r]];
		}
		c.w0[r] = m[12 + rows[r]];
	}
	c.w0[3] = 0.0f;
	idMat3 inv = a;
	if ( !inv.InverseSelf() ) {
		inv.Identity();
	}
	for ( int r = 0; r < 3; r++ ) {
		for ( int col = 0; col < 3; col++ ) {
			c.invRows[r][col] = inv[r][col];
		}
		c.invRows[r][3] = 0.0f;
	}
}

/*
================================================================================================

	Passes (recorded on worker threads: see the rules in vk_local.h)

================================================================================================
*/

static void VK_LightTilePass( nvrhi::ICommandList *cmd, void * ) {
	if ( vkl.buildEmptyTlas ) {
		cmd->buildTopLevelAccelStruct( vkl.emptyTlas, NULL, 0 );
		vkl.buildEmptyTlas = false;
	}
	cmd->writeBuffer( vkl.constants, &vkl.frameConstants, sizeof( vkl.frameConstants ) );
	if ( !vkl.lights.empty() ) {
		cmd->writeBuffer( vkl.lightBuffer, vkl.lights.data(), vkl.lights.size() * sizeof( vkGpuLight_t ) );
	}
	nvrhi::ComputeState state;
	state.pipeline = vkl.cullPipeline;
	state.bindings = { vkl.cullSet };
	cmd->setComputeState( state );
	cmd->dispatch( vkl.frameConstants.counts[1], vkl.frameConstants.counts[2] );
}

static void VK_SSDOPass( nvrhi::ICommandList *cmd, void * ) {
	int halfW = ( vkl.renderWidth + 1 ) / 2;
	int halfH = ( vkl.renderHeight + 1 ) / 2;
	nvrhi::ComputeState state;
	state.pipeline = vkl.ssdoPipeline;
	state.bindings = { vkl.ssdoSet };
	cmd->setComputeState( state );
	cmd->dispatch( ( halfW + 7 ) / 8, ( halfH + 7 ) / 8 );
	state.pipeline = vkl.blurPipeline;
	state.bindings = { vkl.blurSet };
	cmd->setComputeState( state );
	cmd->dispatch( ( halfW + 7 ) / 8, ( halfH + 7 ) / 8 );
}

// Code Modification - Vulkan Renderer SSAO
static void VK_SSAOPass( nvrhi::ICommandList *cmd, void * ) {
	int halfW = ( vkl.renderWidth + 1 ) / 2;
	int halfH = ( vkl.renderHeight + 1 ) / 2;
	nvrhi::ComputeState state;
	state.pipeline = vkl.ssaoPipeline;
	state.bindings = { vkl.ssaoSet };
	cmd->setComputeState( state );
	cmd->dispatch( ( halfW + 7 ) / 8, ( halfH + 7 ) / 8 );
	state.pipeline = vkl.ssaoBlurPipeline;
	state.bindings = { vkl.ssaoBlurSet };
	cmd->setComputeState( state );
	cmd->dispatch( ( halfW + 7 ) / 8, ( halfH + 7 ) / 8 );
}
// End of Code Modification - Vulkan Renderer SSAO

static void VK_LightingPass( nvrhi::ICommandList *cmd, void * ) {
	nvrhi::ComputeState state;
	state.pipeline = vkl.lightPipeline;
	state.bindings = { vkl.frameLightSet, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->dispatch( ( vkl.renderWidth + VK_LIGHTING_GROUP - 1 ) / VK_LIGHTING_GROUP, ( vkl.renderHeight + VK_LIGHTING_GROUP - 1 ) / VK_LIGHTING_GROUP );
}

// Code Modification - Shadow Filter
static void VK_ShadowFilterPass( nvrhi::ICommandList *cmd, void * ) {
	for ( uint32_t last = 0; last < 2; last++ ) {
		nvrhi::ComputeState state;
		state.pipeline = vkl.filterPipeline;
		state.bindings = { vkl.filterSets[last] };
		cmd->setComputeState( state );
		cmd->setPushConstants( &last, sizeof( last ) );
		cmd->dispatch( ( vkl.renderWidth + VK_LIGHTING_GROUP - 1 ) / VK_LIGHTING_GROUP, ( vkl.renderHeight + VK_LIGHTING_GROUP - 1 ) / VK_LIGHTING_GROUP );
	}
}
// End of Code Modification - Shadow Filter

/*
================================================================================================

	Building the passes of a view (main thread)

================================================================================================
*/

void VK_Lighting_AddPasses( const viewDef_t *view, int tlasPass ) {
	vkl.haveView = false;
	if ( !vkl.initialized || !r_vkLighting.GetBool() || !VK_Material_HasView() ) {
		return;
	}
	VK_VisBuffer_RenderSize( &vkl.renderWidth, &vkl.renderHeight );
	VK_VisBuffer_ViewportRect( vkl.viewportRect );
	VK_BuildLightList( view );

	int lightsPerTile = r_vkLightsPerTile.GetInteger();
	VK_EnsureLightingResources( (int)vkl.lights.size(), lightsPerTile );
	VK_EnsureLightingSets();

	nvrhi::rt::IAccelStruct *tlas = tlasPass >= 0 ? VK_RT_TLAS() : NULL;
	vkl.frameLightSet = VK_LightingSet( tlas ? tlas : vkl.emptyTlas.Get() );
	// Code Modification - Vulkan Renderer Stage 6
	vkl.frameTlas = tlas ? tlas : vkl.emptyTlas.Get();
	vkl.frameTlasReal = tlas != NULL;
	// End of Code Modification - Vulkan Renderer Stage 6
	if ( !vkl.frameLightSet ) {
		return;
	}

	vkLightingConstants_t &c = vkl.frameConstants;
	memset( &c, 0, sizeof( c ) );
	VK_ViewProjection( view, c.viewProj );
	VK_SetReconstruction( c );
	for ( int i = 0; i < 3; i++ ) {
		c.viewOrigin[i] = view->renderView.vieworg[i];
	}
	c.viewOrigin[3] = 1.0f;
	c.renderSize[0] = (float)vkl.renderWidth;
	c.renderSize[1] = (float)vkl.renderHeight;
	c.renderSize[2] = 1.0f / vkl.renderWidth;
	c.renderSize[3] = 1.0f / vkl.renderHeight;
	c.counts[0] = (uint32_t)vkl.numViewLights;	// Code Modification - Glass Reflections
	c.counts[1] = (uint32_t)( ( vkl.renderWidth + VK_LIGHT_TILE - 1 ) / VK_LIGHT_TILE );
	c.counts[2] = (uint32_t)( ( vkl.renderHeight + VK_LIGHT_TILE - 1 ) / VK_LIGHT_TILE );
	c.counts[3] = (uint32_t)lightsPerTile;
	bool ssdo = r_vkSSDO.GetBool() && r_vkSSDOStrength.GetFloat() > 0.0f;
	c.options[0] = ( r_vkShadows.GetBool() && tlas ? VK_LIGHTING_SHADOWS : 0 )
		| ( ssdo ? VK_LIGHTING_SSDO : 0 )
		| ( r_vkVRCS.GetBool() && r_vkVRCSLighting.GetBool() ? VK_LIGHTING_VRCS : 0 )
		| ( r_vkVRCSSharp.GetBool() ? VK_LIGHTING_SHARP : 0 )
		| ( r_pbr.GetBool() ? VK_LIGHTING_PBR : 0 )
		| ( r_skipSpecular.GetBool() ? 0 : VK_LIGHTING_SPECULAR )
		| ( r_vkLinearLight.GetBool() ? VK_LIGHTING_LINEAR : 0 )	// Code Modification - Linear Light
		// Code Modification - Light Reach
		| ( r_vkLightVolumes.GetBool() ? VK_LIGHTING_TIGHT : 0 )
		| ( r_vkLightAreas.GetBool() ? VK_LIGHTING_AREAS : 0 );
		// End of Code Modification - Light Reach
	// Code Modification - Shadow Filter
	const bool shadowFilter = VK_ShadowFilterOn() && tlas;
	if ( shadowFilter ) {
		c.options[0] |= VK_LIGHTING_FILTER;
	}
	// the lit image is written by the row: pixels per unit from the vertical field of view
	c.penumbra[0] = 0.5f * vkl.renderHeight * view->projectionMatrix[5];
	c.penumbra[2] = cvarSystem->GetCVarBool( "g_ownShadow" ) ? 26.0f : 0.0f;	// Code Modification - Own Shadow
	c.penumbra[3] = r_vkLinearLight.GetBool()	// Code Modification - Lamp Overlap, Peace Light
		? VK_Look_Value( view, r_vkLampOverlap.GetFloat(), Max( r_vkLampOverlap.GetFloat(), 0.8f ) ) : 0.0f;
	c.penumbra[1] = r_vkShadowFilter.GetFloat() * vkl.renderHeight / 1080.0f;
	// End of Code Modification - Shadow Filter
	c.options[1] = (uint32_t)vkr.frameSerial;
	c.options[3] = (uint32_t)vkl.lights.size() - (uint32_t)vkl.numViewLights;	// Code Modification - Glass Reflections
	c.shadow[0] = r_vkShadowBias.GetFloat();
	c.shadow[1] = r_vkShadowBiasScale.GetFloat();
	c.shadow[2] = r_vkShadowSoftness.GetFloat();
	c.shadow[3] = (float)idMath::ClampInt( 0, 8, r_vkShadowRays.GetInteger() );	// Code Modification - Fewer Shadow Rays
	c.ssdo[0] = r_vkSSDORadius.GetFloat();
	c.ssdo[1] = r_vkSSDOStrength.GetFloat();
	c.ssdo[2] = 0.5f;	// world units a sample must be behind the surface before it counts as occluded
	// Code Modification - Vulkan Renderer SSAO
	bool ssao = r_vkSSAO.GetBool() && r_vkSSAOStrength.GetFloat() > 0.0f && vkl.ssaoPipeline && vkl.ssaoBlurPipeline;
	c.ssao[0] = r_vkSSAORadius.GetFloat();
	c.ssao[1] = r_vkSSAOStrength.GetFloat();
	c.ssao[2] = r_vkSSAOMultiBounce.GetBool() ? 1.0f : 0.0f;
	c.ssao[3] = (float)r_vkSSAOMaxPixels.GetInteger();
	// End of Code Modification - Vulkan Renderer SSAO

	// Code Modification - Shadow Memory: only the main view, and only while it writes a half every frame
	if ( r_vkShadowMemory.GetBool() && ( c.options[0] & VK_LIGHTING_SHADOWS ) && VK_Backend_IsHistoryView() ) {
		const bool filled = vkl.shadowMemorySerial != 0 && vkl.shadowMemorySerial + 1 == vkr.frameSerial;
		c.shadowMemory[0] = vkl.shadowMemoryHalf * vkl.shadowMemoryTiles;
		vkl.shadowMemoryHalf ^= 1;
		c.shadowMemory[1] = vkl.shadowMemoryHalf * vkl.shadowMemoryTiles;
		c.shadowMemory[2] = (uint32_t)( ( vkr.width + 7 ) / 8 );
		c.shadowMemory[3] = 1;
		memcpy( c.prevViewProj, filled ? vkl.shadowPrevViewProj : c.viewProj, sizeof( c.prevViewProj ) );
		c.prevRenderSize[0] = (float)( filled ? vkl.shadowPrevSize[0] : vkl.renderWidth );
		c.prevRenderSize[1] = (float)( filled ? vkl.shadowPrevSize[1] : vkl.renderHeight );
		c.prevRenderSize[2] = filled ? 1.0f : 0.0f;
		memcpy( vkl.shadowPrevViewProj, c.viewProj, sizeof( vkl.shadowPrevViewProj ) );
		vkl.shadowPrevSize[0] = vkl.renderWidth;
		vkl.shadowPrevSize[1] = vkl.renderHeight;
		vkl.shadowMemorySerial = vkr.frameSerial;
	}
	// End of Code Modification - Shadow Memory

	int tilePass = VK_Graph_AddPass( "light tiles", VKQ_GRAPHICS, VK_LightTilePass, NULL );
	// Code Modification - Vulkan Renderer Stage 7: GI and fog passes (world passes on the async queue)
	vkGIInputs_t gi;
	gi.lightingConstants = vkl.constants;
	gi.lights = vkl.lightBuffer;
	gi.bounds = vkl.lightBounds.data();
	gi.numLights = vkl.numViewLights;	// Code Modification - Glass Reflections
	// Code Modification - Lumen GI
	gi.numWorldLights = view->giSurroundings ? (int)vkl.lights.size() - vkl.numViewLights : 0;
	gi.lightList = vkl.lights.data();
	gi.litImage = vkl.litImage;
	// End of Code Modification - Lumen GI
	gi.tlas = vkl.frameTlas;
	gi.tlasReal = vkl.frameTlasReal;
	gi.shadows = r_vkShadows.GetBool();
	gi.tlasPass = tlasPass;
	gi.lightTilePass = tilePass;
	gi.renderWidth = vkl.renderWidth;
	gi.renderHeight = vkl.renderHeight;
	int giPass = VK_GI_AddPasses( view, gi );
	if ( VK_GI_Active() ) {
		c.options[0] |= VK_LIGHTING_GI | ( VK_GI_BounceOpen() ? VK_LIGHTING_BOUNCE_OPEN : 0 )
			| ( r_vkShowLighting.GetInteger() == 3 ? VK_LIGHTING_SHOW_BOUNCE : 0 );
		c.options[2] = (uint32_t)VK_GI_GatherScale();
		c.ssdo[3] = VK_Look_Value( view, r_vkGIIntensity.GetFloat(), Max( r_vkGIIntensity.GetFloat(), 0.4f ) );	// Code Modification - Peace Light
	}
	// End of Code Modification - Vulkan Renderer Stage 7
	// Code Modification - Vulkan Renderer Stage 10: the path tracer writes the lit image instead of the
	// deferred lighting and the reflections (r_vkPathTracing, the main view only)
	vkPathTracerInputs_t ptIn;
	ptIn.lightingConstants = vkl.constants;
	ptIn.lights = vkl.lightBuffer;
	ptIn.litImage = vkl.litImage;
	ptIn.tlas = vkl.frameTlas;
	ptIn.tlasReal = vkl.frameTlasReal;
	ptIn.tlasPass = tlasPass;
	ptIn.giPass = giPass;
	ptIn.renderWidth = vkl.renderWidth;
	ptIn.renderHeight = vkl.renderHeight;
	ptIn.invRows = c.invRows[0];	// Code Modification - Path Reuse
	ptIn.w0 = c.w0;
	ptIn.viewOrigin = c.viewOrigin;
	if ( VK_PT_AddPasses( view, ptIn ) ) {
		VK_SSS_AddPasses( view, vkl.litImage, vkl.renderWidth, vkl.renderHeight );	// Code Modification - Vulkan Renderer Stage 12
		vkl.haveView = true;
		return;
	}
	// End of Code Modification - Vulkan Renderer Stage 10
	if ( ssdo ) {
		VK_Graph_AddPass( "SSDO", VKQ_GRAPHICS, VK_SSDOPass, NULL );
	}
	// Code Modification - Vulkan Renderer SSAO
	// with rays instead (r_vkRTAO), into the same image. The passes above only copy the constants when they are recorded,
	// so the lighting still learns here that there is one
	vkRTAOInputs_t ao;
	ao.lightingConstants = vkl.constants;
	ao.tlas = vkl.frameTlasReal ? vkl.frameTlas : NULL;
	ao.tlasPass = tlasPass;
	ao.output = vkl.ssaoBlurred;
	ao.renderWidth = vkl.renderWidth;
	ao.renderHeight = vkl.renderHeight;
	const bool rtao = r_vkSSAOStrength.GetFloat() > 0.0f && VK_RTAO_AddPass( view, ao );
	if ( ssao && !rtao ) {
		VK_Graph_AddPass( "SSAO", VKQ_GRAPHICS, VK_SSAOPass, NULL );
	}
	if ( ssao || rtao ) {
		c.options[0] |= VK_LIGHTING_SSAO;
	}
	// End of Code Modification - Vulkan Renderer SSAO
	int lightingPass = VK_Graph_AddPass( "deferred lighting", VKQ_GRAPHICS, VK_LightingPass, NULL );
	if ( tlasPass >= 0 ) {
		VK_Graph_DependsOn( lightingPass, tlasPass );
	}
	// Code Modification - Vulkan Renderer Stage 7: the fog volume of the composite comes from the async queue
	VK_Graph_DependsOn( lightingPass, giPass );
	// End of Code Modification - Vulkan Renderer Stage 7
	// Code Modification - Shadow Filter
	if ( shadowFilter ) {
		VK_Graph_AddPass( "shadow filter", VKQ_GRAPHICS, VK_ShadowFilterPass, NULL );
	}
	// End of Code Modification - Shadow Filter
	// Code Modification - Vulkan Renderer Stage 12: skin scattering on the lit image, before the reflections
	// are added (as in the OpenGL post chain, where it comes before SSR)
	VK_SSS_AddPasses( view, vkl.litImage, vkl.renderWidth, vkl.renderHeight );
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Vulkan Renderer Stage 8: reflections are added to the lit image before the composite
	vkReflectionInputs_t refl;
	refl.lightingConstants = vkl.constants;
	refl.litImage = vkl.litImage;
	refl.ssdo = vkl.ssdoBlurred;
	refl.tlas = vkl.frameTlas;
	refl.tlasReal = vkl.frameTlasReal;
	refl.tlasPass = tlasPass;
	refl.renderWidth = vkl.renderWidth;
	refl.renderHeight = vkl.renderHeight;
	VK_Reflections_AddPasses( view, refl );
	VK_Material_AddDetailPass( vkl.litImage );	// with the reflections: they are most of what a metal shows
	VK_GI_AddDebugPass();	// Code Modification - Lumen GI
	// End of Code Modification - Vulkan Renderer Stage 8
	vkl.haveView = true;
}

// Code Modification - Vulkan Renderer Stage 6
nvrhi::rt::IAccelStruct *VK_Lighting_FrameTlas( bool *real ) {
	*real = vkl.haveView && vkl.frameTlasReal;
	return vkl.haveView ? vkl.frameTlas : NULL;
}
// End of Code Modification - Vulkan Renderer Stage 6

// Code Modification - Glass Reflections
nvrhi::IBuffer *VK_Lighting_Constants( void ) {
	return vkl.constants;
}

// Code Modification - Volumetric Gas
nvrhi::IBuffer *VK_Lighting_Lights( void ) {
	return vkl.lightBuffer;
}
// End of Code Modification - Volumetric Gas

nvrhi::ITexture *VK_Lighting_LitImage( void ) {
	return vkl.haveView ? vkl.litImage.Get() : NULL;
}

void VK_Lighting_RenderSize( int *width, int *height ) {
	*width = vkl.renderWidth;
	*height = vkl.renderHeight;
}
// End of Code Modification - Glass Reflections

/*
================================================================================================

	Composite (frame list, after the graph)

================================================================================================
*/

// Code Modification - Depth Reuse
bool VK_Lighting_CanComposite( void ) {
	return vkl.haveView && vkl.compositeSet && vkr.backFramebuffer && vkl.compositePipeline && vkl.compositePipelineFor == vkr.backFramebuffer.Get();
}
// End of Code Modification - Depth Reuse

bool VK_Lighting_Composite( nvrhi::ICommandList *cmd ) {
	if ( !vkl.haveView || !vkl.compositeSet || !vkr.backFramebuffer ) {
		return false;
	}
	if ( !vkl.compositePipeline || vkl.compositePipelineFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkl.compositeVS;
		desc.PS = vkl.compositePS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone();
		desc.bindingLayouts = { vkl.compositeLayout };
		vkl.compositePipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkl.compositePipelineFor = vkr.backFramebuffer.Get();
		if ( !vkl.compositePipeline ) {
			return false;
		}
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkl.compositePipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { vkl.compositeSet };
	cmd->setGraphicsState( state );
	vkCompositeParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = vkl.viewportRect[i];
	}
	// Code Modification - Vulkan Renderer Stage 9: with the post chain the view is drawn at render resolution
	// into the corner of its area (one lit texel per pixel), unclamped
	if ( VK_Post_Active() ) {
		VK_Post_SceneRect( parms.viewport );
		parms.hdr = 1;
	}
	// End of Code Modification - Vulkan Renderer Stage 9
	parms.hdr |= ( vkl.frameConstants.options[0] & VK_LIGHTING_LINEAR ) != 0 ? 2 : 0;	// Code Modification - Linear Light
	parms.renderSize[0] = vkl.renderWidth;
	parms.renderSize[1] = vkl.renderHeight;
	parms.mode = r_vkShowLighting.GetInteger() == 3 ? 0u : (uint32_t)r_vkShowLighting.GetInteger();	// 3 is in the lit image
	VK_GI_Fog( parms.fog );	// Code Modification - Vulkan Renderer Stage 7
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
	return true;
}
// End of Code Modification - Vulkan Renderer Stage 5 /////////////////////////////////////////////////
