/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Weathering: dust, grime and rust that the engine adds, so nobody has to paint them into each texture.
//
// Mars City is old. Dust lies on what faces up (tops of pipes, ledges, floors along the walls), grime gathers where
// surfaces meet and runs down walls, rust eats bare metal. Two compute passes after the materials and before the decals:
//
//  1. weather_corners.comp	where surfaces meet, at every second pixel of every second row, into one byte each
//  2. weather.comp			changes the finished G-buffer: color, roughness, metalness and specular color, never the normal
//
// The path tracer starts from the same G-buffer, so it shows the same; what a ray hits on its way (a reflection, bounce
// light) is the clean material.
//
// Two places decide the result:
//	VK_Weather_MaterialAmounts	how much of each a material takes at most, from its name, its level or its
//								"weathering <dust> <grime> <rust>" keyword; packed into vkGpuSurface_t::weather
//	Weather() in weather.comp	where on the surface it shows
//
// Cost: the first pass reads 4 + r_vkWeatherTaps view distances for a quarter of the pixels, the second about seven noise
// lookups and a dozen reads per pixel of the level; pixels of monsters, the weapon, the sky and unlit surfaces leave after
// two reads. Memory: half a megabyte at 1080p. r_vkWeather 0 adds no pass at all.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkWeather( "r_vkWeather", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"the engine adds dust on what faces up, grime in corners and rust on bare metal; 0 = off, every surface as its textures are" );
idCVar r_vkWeatherDust( "r_vkWeatherDust", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkWeather: amount of dust, 0 = none, 2 = twice as much", 0.0f, 2.0f );
idCVar r_vkWeatherGrime( "r_vkWeatherGrime", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkWeather: amount of grime in corners, crevices and streaks down walls, 0 = none, 2 = twice as much", 0.0f, 2.0f );
idCVar r_vkWeatherRust( "r_vkWeatherRust", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkWeather: amount of rust on bare metal, 0 = none, 2 = twice as much", 0.0f, 2.0f );
idCVar r_vkWeatherCorners( "r_vkWeatherCorners", "20", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkWeather: how far from where two surfaces meet the dirt reaches, in world units; 0 = corners are not searched for "
	"(faster: grime then only shows in the crevices of textures and in streaks)", 0.0f, 64.0f );
idCVar r_vkWeatherTaps( "r_vkWeatherTaps", "12", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"r_vkWeather: points looked at around each pixel to find corners; fewer is faster and blotchier", 4, 24 );
idCVar r_vkShowWeather( "r_vkShowWeather", "0", CVAR_RENDERER | CVAR_BOOL,
	"r_vkWeather: surfaces glow where it adds something: red rust, green dust, blue grime" );

const uint32_t WEATHER_IMAGE	= 40;		// a binding number no other set of the material passes has
const int WEATHER_CORNER_STEP	= 2;		// CORNER_STEP in shaders/weather_common.glsl
const float WEATHER_MOST_PIXELS	= 256.0f;	// at 1080p: a wider corner search reads all over the view distances, and they leave the cache
const int WEATHER_BITS			= 10;		// per amount in vkGpuSurface_t::weather

// mirror of Parms in shaders/weather_common.glsl
typedef struct {
	float	invRows[3][4];	// VK_DecalUnproject()
	float	dustColor[4];	// a = r_vkShowWeather
	float	corners[4];		// reach, pixels per world unit at view distance 1, most pixels, points
} vkWeatherParms_t;

static struct {
	bool							initialized;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	cornerPipeline, pipeline;
	nvrhi::TextureHandle			corners;		// R8, a quarter of the view's pixels
	nvrhi::BindingSetHandle			set;

	// the view
	vkWeatherParms_t				parms;
	int								renderWidth, renderHeight;
} vkw;

/*
====================
VK_Weather_Init
====================
*/
void VK_Weather_Init( void ) {
	vkw.initialized = false;
	if ( !VK_Material_Layout() || sizeof( vkWeatherParms_t ) > VK_Material_PushBytes() ) {
		return;
	}
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_UAV( WEATHER_IMAGE ) );
	vkw.layout = vkr.device->createBindingLayout( layout );
	nvrhi::ComputePipelineDesc desc;
	desc.bindingLayouts = { VK_Material_Layout(), VK_BindlessLayout(), vkw.layout };
	desc.CS = VK_LoadShader( "weather_corners.comp" );
	if ( vkw.layout && desc.CS ) {
		vkw.cornerPipeline = VK_CreateComputePipeline( desc );
	}
	desc.CS = VK_LoadShader( "weather.comp" );
	if ( vkw.layout && desc.CS ) {
		vkw.pipeline = VK_CreateComputePipeline( desc );
	}
	vkw.initialized = vkw.cornerPipeline && vkw.pipeline;
	if ( !vkw.initialized ) {
		common->Warning( "Vulkan: no weathering (r_vkWeather)" );
	}
}

/*
====================
VK_Weather_Shutdown
====================
*/
void VK_Weather_Shutdown( void ) {
	vkw.set = nullptr;
	vkw.corners = nullptr;
	vkw.cornerPipeline = nullptr;
	vkw.pipeline = nullptr;
	vkw.layout = nullptr;
	vkw.initialized = false;
}

/*
====================
VK_WeatherNameHas
====================
*/
static bool VK_WeatherNameHas( const idStr &name, const char * const *parts ) {
	for ( int i = 0; parts[i]; i++ ) {
		if ( name.Find( parts[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
VK_Weather_MaterialAmounts

	How much dust, grime and rust a material takes at most, 0 to 1 each, before the r_vkWeather* amounts. The material's
	"weathering" keyword wins; without one the name of the material and of the level have to do, as for the wet floors.
	The shader only rusts pixels that are bare metal, so a painted wall with a metal name keeps its paint.
====================
*/
void VK_Weather_MaterialAmounts( const idMaterial *material, const char *mapName, float amounts[3] ) {
	amounts[0] = amounts[1] = amounts[2] = 0.0f;
	const float *set = material->GetWeathering();
	if ( set ) {
		amounts[0] = set[0];
		amounts[1] = set[1];
		amounts[2] = set[2];
		return;
	}
	const idStr name = material->GetName();
	// alive, carried, liquid, lit from inside, or not a thing at all
	static const char * const never[] = { "models/monsters", "models/characters", "models/weapons", "models/items", "models/md5",
		"models/d3remaster", "/gore", "blood", "flesh", "gibs", "guts", "organ", "skin", "/glass", "glass_", "/skies", "/sky", "/sfx",
		"/decals", "/particles", "/common", "/editor", "gui", "monitor", "screen", "light", "lamp", "water", "lava", "fire", NULL };
	if ( VK_WeatherNameHas( name, never ) || material->HasDecalTransmittance() ) {
		return;
	}
	amounts[0] = 0.6f;
	// more takes the light out of narrow rooms: at 0.7 a corridor of Mars City Underground came out 8 % darker
	amounts[1] = 0.45f;
	static const char * const metal[] = { "metal", "steel", "iron", "pipe", "duct", "vent", "grate", "grill", "girder", "beam", "rail",
		"tank", "barrel", "drum", "panel", "plate", "trim", "mach", "pump", "valve", "cable", "chain", "crane", "hatch", "locker",
		"base_", "mcity", "enpro", "recyc", "stor", "comm", "monorail", "delta", "alphalabs", "site3", "rust", NULL };
	if ( VK_WeatherNameHas( name, metal ) ) {
		amounts[2] = 0.5f;
	}
	// rock and the flesh of hell: no dust of its own to see, nothing to rust
	static const char * const ground[] = { "/rock", "/caves", "cave", "/hell", "/outside", "marsrock", "canyon", "sand", "dirt", "stone", NULL };
	if ( VK_WeatherNameHas( name, ground ) ) {
		amounts[0] = 0.25f;
		amounts[2] = 0.0f;
	}
	// kept clean while people still worked there, left to rot where they didn't, eaten where it is wet
	static const char * const cleanMaps[] = { "mars_city1", "admin", "delta", "alphalabs", "cpu", "erebus5", NULL };
	static const char * const oldMaps[] = { "mars_city2", "mc_underground", "enpro", "recycling", "commout", "comm1", "monorail", "site3",
		"caverns", "hell", "phobos", "erebus", NULL };
	static const char * const wetMaps[] = { "recycling", "enpro", "caverns", "mc_underground", NULL };
	const idStr map = mapName;
	float scale = 1.0f;
	if ( VK_WeatherNameHas( map, cleanMaps ) ) {
		scale = 0.6f;
	} else if ( VK_WeatherNameHas( map, oldMaps ) ) {
		scale = 1.25f;
	}
	amounts[0] = Min( amounts[0] * scale, 1.0f );
	amounts[1] = Min( amounts[1] * scale, 1.0f );
	amounts[2] = Min( amounts[2] * scale * ( VK_WeatherNameHas( map, wetMaps ) ? 1.4f : 1.0f ), 1.0f );
}

/*
====================
VK_Weather_Pack

	The amounts of a material with the settings applied, for vkGpuSurface_t::weather. 0 = the pass skips the surface.
====================
*/
uint32_t VK_Weather_Pack( const float amounts[3] ) {
	if ( !vkw.initialized || !r_vkWeather.GetBool() ) {
		return 0;
	}
	const float most = (float)( ( 1 << WEATHER_BITS ) - 1 );
	const uint32_t dust = (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, amounts[0] * r_vkWeatherDust.GetFloat() ) * most );
	const uint32_t grime = (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, amounts[1] * r_vkWeatherGrime.GetFloat() ) * most );
	const uint32_t rust = (uint32_t)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, amounts[2] * r_vkWeatherRust.GetFloat() ) * most );
	return dust | ( grime << WEATHER_BITS ) | ( rust << ( 2 * WEATHER_BITS ) );
}

/*
====================
VK_WeatherPass
====================
*/
static void VK_WeatherPass( nvrhi::ICommandList *cmd, void * ) {
	// the layout is the material passes', and all of its block has to be set
	std::vector<byte> block( VK_Material_PushBytes(), 0 );
	memcpy( block.data(), &vkw.parms, sizeof( vkw.parms ) );
	nvrhi::ComputeState state;
	state.bindings = { VK_Material_Set(), VK_BindlessTable(), vkw.set };
	if ( vkw.parms.corners[0] > 0.0f ) {
		const int width = ( vkw.renderWidth + WEATHER_CORNER_STEP - 1 ) / WEATHER_CORNER_STEP;
		const int height = ( vkw.renderHeight + WEATHER_CORNER_STEP - 1 ) / WEATHER_CORNER_STEP;
		state.pipeline = vkw.cornerPipeline;
		cmd->setComputeState( state );
		cmd->setPushConstants( block.data(), block.size() );
		cmd->dispatch( ( width + 7 ) / 8, ( height + 7 ) / 8 );
	}
	state.pipeline = vkw.pipeline;
	cmd->setComputeState( state );
	cmd->setPushConstants( block.data(), block.size() );
	cmd->dispatch( ( vkw.renderWidth + 7 ) / 8, ( vkw.renderHeight + 7 ) / 8 );
}

/*
====================
VK_WeatherTargets
====================
*/
static bool VK_WeatherTargets( void ) {
	const int width = ( vkr.width + WEATHER_CORNER_STEP - 1 ) / WEATHER_CORNER_STEP;
	const int height = ( vkr.height + WEATHER_CORNER_STEP - 1 ) / WEATHER_CORNER_STEP;
	if ( vkw.corners && (int)vkw.corners->getDesc().width == width && (int)vkw.corners->getDesc().height == height ) {
		return true;
	}
	nvrhi::TextureDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = nvrhi::Format::R8_UNORM;
	desc.isUAV = true;
	desc.debugName = "weathering corners";
	desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
	desc.keepInitialState = true;
	vkw.corners = vkr.device->createTexture( desc );
	if ( !vkw.corners ) {
		return false;
	}
	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::Texture_UAV( WEATHER_IMAGE, vkw.corners ) );
	vkw.set = vkr.device->createBindingSet( set, vkw.layout );
	return vkw.set != nullptr;
}

/*
====================
VK_Weather_AddPass

	After the material passes of the view, before anything else changes the G-buffer
====================
*/
void VK_Weather_AddPass( const viewDef_t *view ) {
	if ( !vkw.initialized || !r_vkWeather.GetBool() || !view->renderWorld ) {
		return;
	}
	if ( r_vkWeatherDust.GetFloat() <= 0.0f && r_vkWeatherGrime.GetFloat() <= 0.0f && r_vkWeatherRust.GetFloat() <= 0.0f ) {
		return;
	}
	if ( !VK_WeatherTargets() ) {
		vkw.initialized = false;
		return;
	}
	vkWeatherParms_t &p = vkw.parms;
	float viewProj[16];
	VK_ViewProjection( view, viewProj );
	VK_DecalUnproject( viewProj, p.invRows );
	VK_VisBuffer_RenderSize( &vkw.renderWidth, &vkw.renderHeight );

	// the red dust of Mars comes in with every airlock; hell has ash. As the G-buffer stores colors, and dark:
	// the look of the game is, and a pale layer would light the floors up.
	static const idVec3 marsDust( 0.27f, 0.20f, 0.15f );
	static const idVec3 ash( 0.15f, 0.14f, 0.13f );
	const idVec3 &dust = view->renderWorld->mapName.Find( "hell", false ) >= 0 ? ash : marsDust;
	p.dustColor[0] = dust[0];
	p.dustColor[1] = dust[1];
	p.dustColor[2] = dust[2];
	p.dustColor[3] = r_vkShowWeather.GetBool() ? 1.0f : 0.0f;

	p.corners[0] = r_vkWeatherCorners.GetFloat();
	// projectionMatrix[5] is 1 / tan( fovY / 2 ): half the height of the view covers that many units at distance 1
	p.corners[1] = idMath::Fabs( view->projectionMatrix[5] ) * 0.5f * vkw.renderHeight;
	p.corners[2] = WEATHER_MOST_PIXELS * vkw.renderHeight / 1080.0f;
	p.corners[3] = (float)r_vkWeatherTaps.GetInteger();
	VK_Graph_AddPass( "weathering", VKQ_GRAPHICS, VK_WeatherPass, NULL );
}
