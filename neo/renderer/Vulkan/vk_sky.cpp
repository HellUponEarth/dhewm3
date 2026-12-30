// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sky of Mars (r_vkMarsSky, see renderer/MarsSky.h). This file makes the pictures the sky is put together from:
//
//   the noise			once: four kinds of clouds in one picture that repeats
//   the landscape		once per level: hills, crater rim and the base, 360 degrees around (sky_land.comp)
//   the map for rays	every frame: 128 x 64 pixels of the finished sky (sky_map.comp), so that it lights rooms
//   the air			once per level: which cells of the fog are outdoors, where the wind carries dust
//
// sky.frag draws it (VK_DrawMarsSky in vk_backend.cpp), fog_inject.comp has the dust, VK_AddSuns in vk_lighting.cpp the sun.
//
// Cost: about 14 MB of video memory in a level that has the sky, the map takes 32 groups of a compute shader, sky.frag
// about 12 texture reads for each pixel of sky. Nothing at all in other levels and with r_vkMarsSky 0.

#include <nvrhi/nvrhi.h>

#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/MarsSky.h"

#include "renderer/Vulkan/vk_local.h"

static idCVar r_vkMarsDust( "r_vkMarsDust", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"thickness of the dust in the open air of Mars: 0 = none, 1 = as designed. Needs r_vkVolumetricFog 1", 0.0f, 10.0f );

const int SKY_NOISE_SIZE		= 512;
const int SKY_LAND_WIDTH		= 6144;		// a pixel of a 1080p view at 90 degrees is about as wide
const int SKY_LAND_HEIGHT		= 384;
const float SKY_LAND_LOW		= -10.0f;	// LAND_LOW and LAND_HIGH in sky_common.glsl
const float SKY_LAND_HIGH		= 12.5f;
const int SKY_MAP_WIDTH			= 128;
const int SKY_MAP_HEIGHT		= 64;
// around the horizon the pictures go on, up and down they end
const int SKY_SAMPLER			= VKR_FILTER_LINEAR * VKR_NUM_WRAPS * VKR_NUM_WRAPS + VKR_WRAP_REPEAT * VKR_NUM_WRAPS + VKR_WRAP_CLAMP;

// VK_GLEmu_ExternalSlot
enum {
	SKY_SLOT_LAND = 3,
	SKY_SLOT_LAND_DEPTH,
	SKY_SLOT_MAP,
	SKY_SLOT_FOG
};

// push constants of sky_map.comp
typedef struct {
	float		sun[4];
	float		front[4];
	float		flash[4];
	int32_t		noiseLand[4];
	int32_t		landDepth[4];
} skyMapParms_t;

// push constants of sky_land.comp
typedef struct {
	float		sun[4];
	float		rows[4];
} skyLandParms_t;

static struct {
	bool							initialized;
	nvrhi::ShaderHandle				landCS, mapCS;
	nvrhi::BindingLayoutHandle		landLayout, mapLayout;
	nvrhi::ComputePipelineHandle	landPipeline, mapPipeline;
	nvrhi::TextureHandle			land, landDepth, map;
	nvrhi::BindingSetHandle			landSet, mapSet;
	idVec3							landSun;		// the shadows in the landscape were made for it
	nvrhi::TextureHandle			air;
	int								airSerial;
	nvrhi::TextureHandle			noAir;			// stands in for it
	bool							active;			// this view shows the sky
	marsSkyView_t					sky;
} vksky;

/*
================================================================================================

	The noise

================================================================================================
*/

/*
====================
Sky_Lattice

	A random number for a corner of the grid
====================
*/
static float Sky_Lattice( int x, int y, uint32_t seed ) {
	uint32_t n = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ seed * 83492791u;
	n = ( n ^ ( n >> 15 ) ) * 747796405u;
	n = ( n ^ ( n >> 13 ) ) * 277803737u;
	n ^= n >> 16;
	return ( n & 0xffff ) / 65535.0f;
}

/*
====================
Sky_Noise

	Smooth noise from -1 to 1 that repeats after period cells
====================
*/
static float Sky_Noise( float x, float y, int period, uint32_t seed ) {
	const int ix = (int)x, iy = (int)y;
	const float fx = x - ix, fy = y - iy;
	const float sx = fx * fx * fx * ( fx * ( fx * 6.0f - 15.0f ) + 10.0f );
	const float sy = fy * fy * fy * ( fy * ( fy * 6.0f - 15.0f ) + 10.0f );
	const int x0 = ix % period, x1 = ( ix + 1 ) % period;
	const int y0 = iy % period, y1 = ( iy + 1 ) % period;
	const float a = Sky_Lattice( x0, y0, seed ), b = Sky_Lattice( x1, y0, seed );
	const float c = Sky_Lattice( x0, y1, seed ), d = Sky_Lattice( x1, y1, seed );
	return ( a + ( b - a ) * sx + ( c - a + ( a - b - c + d ) * sx ) * sy ) * 2.0f - 1.0f;
}

/*
====================
VK_SkyNoiseImage

	r: large clouds, g: smaller ones, b: billows with sharp creases between them, a: grains
====================
*/
static void VK_SkyNoiseImage( idImage *image ) {
	static const int first[4] = { 4, 7, 6, 32 };	// cells of the largest octave
	static const int octaves[4] = { 6, 6, 5, 4 };
	const int size = SKY_NOISE_SIZE;
	idList<float> values;
	values.SetNum( size * size );
	idList<byte> data;
	data.SetNum( size * size * 4 );
	for ( int c = 0; c < 4; c++ ) {
		float lowest = idMath::INFINITY, highest = -idMath::INFINITY;
		for ( int i = 0; i < size * size; i++ ) {
			const float u = ( i % size + 0.5f ) / size, v = ( i / size + 0.5f ) / size;
			float sum = 0.0f, scale = 1.0f;
			for ( int o = 0; o < octaves[c]; o++ ) {
				const int period = first[c] << o;
				const float n = Sky_Noise( u * period, v * period, period, (uint32_t)( c * 16 + o + 1 ) );
				sum += ( c == 2 ? idMath::Fabs( n ) : n ) * scale;
				scale *= 0.52f;
			}
			values[i] = sum;
			lowest = Min( lowest, sum );
			highest = Max( highest, sum );
		}
		for ( int i = 0; i < size * size; i++ ) {
			data[i * 4 + c] = (byte)idMath::FtoiFast( ( values[i] - lowest ) / ( highest - lowest ) * 255.0f );
		}
	}
	image->GenerateImage( data.Ptr(), size, size, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
}

/*
====================
VK_SkyNoise
====================
*/
static uint32_t VK_SkyNoise( void ) {
	static idImage *noise = NULL;
	if ( noise == NULL ) {
		noise = globalImages->ImageFromFunction( "_marsNoise", VK_SkyNoiseImage );
	}
	return VK_TextureCode( noise, globalImages->whiteImage );
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_SkySet
====================
*/
static void VK_SkySet( nvrhi::BindingSetDesc &desc, bool land ) {
	if ( land ) {
		desc.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vksky.land ) );
		desc.addItem( nvrhi::BindingSetItem::Texture_UAV( 1, vksky.landDepth ) );
		desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( skyLandParms_t ) ) );
		return;
	}
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		desc.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	desc.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, vksky.map ) );
	desc.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( skyMapParms_t ) ) );
}

/*
====================
VK_Sky_Init
====================
*/
void VK_Sky_Init( void ) {
	vksky.active = false;
	vksky.airSerial = 0;
	vksky.landSun.Zero();
	vksky.noAir = VK_CreateImage( "no air of Mars", 1, 1, nvrhi::Format::R8_UNORM, 1, 1 );
	vksky.landCS = VK_LoadShader( "sky_land.comp" );
	vksky.mapCS = VK_LoadShader( "sky_map.comp" );
	nvrhi::BindingSetDesc land, map;
	VK_SkySet( land, true );
	VK_SkySet( map, false );
	vksky.landLayout = VK_LayoutFromSet( land );
	vksky.mapLayout = VK_LayoutFromSet( map );
	vksky.landPipeline = VK_CreateComputePipeline( vksky.landCS, vksky.landLayout );
	vksky.mapPipeline = VK_CreateComputePipeline( vksky.mapCS, vksky.mapLayout, true );
	vksky.initialized = vksky.landPipeline && vksky.mapPipeline && vksky.noAir;
	if ( !vksky.initialized ) {
		common->Warning( "Vulkan: the pipelines for the sky of Mars couldn't be created" );
	}
}

/*
====================
VK_Sky_Shutdown
====================
*/
void VK_Sky_Shutdown( void ) {
	vksky.initialized = vksky.active = false;
	vksky.landSet = vksky.mapSet = nullptr;
	vksky.land = vksky.landDepth = vksky.map = vksky.air = vksky.noAir = nullptr;
	vksky.landPipeline = vksky.mapPipeline = nullptr;
	vksky.landLayout = vksky.mapLayout = nullptr;
	vksky.landCS = vksky.mapCS = nullptr;
}

/*
================================================================================================

	Each view

================================================================================================
*/

/*
====================
VK_SkyImages

	Only levels with this sky need them
====================
*/
static bool VK_SkyImages( void ) {
	if ( vksky.landSet && vksky.mapSet ) {
		return true;
	}
	vksky.land = VK_CreateImage( "landscape of Mars", SKY_LAND_WIDTH, SKY_LAND_HEIGHT, nvrhi::Format::RGBA8_UNORM );
	vksky.landDepth = VK_CreateImage( "landscape distance", SKY_LAND_WIDTH, SKY_LAND_HEIGHT, nvrhi::Format::R16_FLOAT );
	vksky.map = VK_CreateImage( "sky for rays", SKY_MAP_WIDTH, SKY_MAP_HEIGHT, nvrhi::Format::RGBA16_FLOAT );
	if ( !vksky.land || !vksky.landDepth || !vksky.map ) {
		return false;
	}
	nvrhi::BindingSetDesc land, map;
	VK_SkySet( land, true );
	VK_SkySet( map, false );
	vksky.landSet = vkr.device->createBindingSet( land, vksky.landLayout );
	vksky.mapSet = vkr.device->createBindingSet( map, vksky.mapLayout );
	vksky.landSun.Zero();
	return vksky.landSet && vksky.mapSet;
}

/*
====================
VK_SkyAir
====================
*/
static void VK_SkyAir( nvrhi::ICommandList *cmd, const marsAir_t &air ) {
	if ( !air.open || air.serial == vksky.airSerial ) {
		return;
	}
	vksky.airSerial = air.serial;
	vksky.air = VK_CreateImage( "air of Mars", air.size[0], air.size[1], nvrhi::Format::R8_UNORM, 1, air.size[2] );
	if ( vksky.air ) {
		cmd->writeTexture( vksky.air, 0, 0, air.open, air.size[0], air.size[0] * air.size[1] );
	}
}

/*
====================
VK_SkySlot
====================
*/
static void VK_SkySlot( uint32_t code, int out[2] ) {
	out[0] = (int)( code & 0xffffff );
	out[1] = (int)( code >> 24 );
}

/*
====================
VK_Sky_BeginView

	Before the surfaces of the view are collected, whose records name the map. Everything goes into the frame's own command
	list, which runs before the passes of the view.
====================
*/
void VK_Sky_BeginView( const viewDef_t *view ) {
	vksky.active = false;
	if ( !vksky.initialized || !view->marsSky || !VK_SkyImages() ) {
		return;
	}
	vksky.sky = *view->marsSky;
	const marsSkyView_t &sky = vksky.sky;
	nvrhi::ICommandList *cmd = VK_FrameList();
	const idVkDetailTimer timer( "sky of Mars" );
	VK_SkyAir( cmd, sky.air );

	if ( ( sky.sunDir - vksky.landSun ).LengthSqr() > 1e-6f ) {
		vksky.landSun = sky.sunDir;
		skyLandParms_t parms = { { sky.sunDir.x, sky.sunDir.y, sky.sunDir.z, 0.0f }, { SKY_LAND_LOW, SKY_LAND_HIGH, 0.0f, 0.0f } };
		nvrhi::ComputeState state;
		state.pipeline = vksky.landPipeline;
		state.bindings = { vksky.landSet };
		cmd->setComputeState( state );
		cmd->setPushConstants( &parms, sizeof( parms ) );
		cmd->dispatch( SKY_LAND_WIDTH / 64 );
		cmd->setTextureState( vksky.land, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource );
		cmd->setTextureState( vksky.landDepth, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource );
		cmd->commitBarriers();
	}

	vkSkyTextures_t textures;
	VK_Sky_Textures( textures );
	skyMapParms_t parms;
	const float sun[4] = { sky.sunDir.x, sky.sunDir.y, sky.sunDir.z, sky.storm };
	const float front[4] = { sky.time, sky.front, sky.frontYaw, sky.overcast };
	const float flash[4] = { sky.flash, sky.flashYaw, sky.wind.x, sky.wind.y };
	memcpy( parms.sun, sun, sizeof( sun ) );
	memcpy( parms.front, front, sizeof( front ) );
	memcpy( parms.flash, flash, sizeof( flash ) );
	memcpy( parms.noiseLand, textures.noise, sizeof( textures.noise ) );
	memcpy( parms.noiseLand + 2, textures.land, sizeof( textures.land ) );
	memcpy( parms.landDepth, textures.landDepth, sizeof( textures.landDepth ) );
	parms.landDepth[2] = parms.landDepth[3] = 0;
	nvrhi::ComputeState state;
	state.pipeline = vksky.mapPipeline;
	state.bindings = { vksky.mapSet, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->dispatch( SKY_MAP_WIDTH / 8, SKY_MAP_HEIGHT / 8 );
	cmd->setTextureState( vksky.map, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource );
	cmd->commitBarriers();
	vksky.active = true;
}

/*
====================
VK_Sky_View
====================
*/
const marsSkyView_t *VK_Sky_View( void ) {
	return vksky.active ? &vksky.sky : NULL;
}

/*
====================
VK_Sky_Textures
====================
*/
void VK_Sky_Textures( vkSkyTextures_t &out ) {
	VK_SkySlot( VK_SkyNoise(), out.noise );
	out.land[0] = Max( 0, VK_GLEmu_ExternalSlot( SKY_SLOT_LAND, vksky.land ) );
	out.landDepth[0] = Max( 0, VK_GLEmu_ExternalSlot( SKY_SLOT_LAND_DEPTH, vksky.landDepth ) );
	out.land[1] = out.landDepth[1] = SKY_SAMPLER;
	out.fog[0] = VK_GI_FogVolume() ? VK_GLEmu_ExternalSlot( SKY_SLOT_FOG, VK_GI_FogVolume() ) : -1;
	out.fog[1] = VK_SAMPLER_LINEAR_CLAMP;
}

/*
====================
VK_Sky_MapCode
====================
*/
uint32_t VK_Sky_MapCode( void ) {
	const int slot = vksky.active ? VK_GLEmu_ExternalSlot( SKY_SLOT_MAP, vksky.map ) : -1;
	return slot < 0 ? 0 : (uint32_t)slot | ( (uint32_t)SKY_SAMPLER << 24 );
}

/*
====================
VK_Sky_Air
====================
*/
nvrhi::ITexture *VK_Sky_Air( void ) {
	return vksky.air ? vksky.air : vksky.noAir;
}

/*
====================
VK_Sky_Dust

	What fog_inject.comp needs to know (dust* in gi_common.glsl), all 0 = no dust
====================
*/
void VK_Sky_Dust( vkSkyDust_t &out ) {
	memset( &out, 0, sizeof( out ) );
	const marsSkyView_t &sky = vksky.sky;
	if ( !vksky.active || !vksky.air || !sky.air.open ) {
		return;
	}
	for ( int i = 0; i < 3; i++ ) {
		out.origin[i] = sky.air.origin[i];
		out.size[i] = 1.0f / ( sky.air.size[i] * sky.air.cell );
		out.color[i] = sky.dustColor[i];
	}
	// a clear day still has more dust in its air than any room; in the storm one sees a few hundred units far
	out.origin[3] = r_vkMarsDust.GetFloat() * ( 0.00005f + 0.00085f * sky.storm );
	out.wind[0] = sky.wind.x;
	out.wind[1] = sky.wind.y;
	out.wind[2] = sky.storm;
	out.wind[3] = sky.flash;
	out.noise[0] = VK_SkyNoise();
}
