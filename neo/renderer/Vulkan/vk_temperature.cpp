// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

//
// Room temperature on the graphics card (renderer/RoomTemperature.h says where the temperatures come from).
//
// The level's temperatures are one small 3D texture, uploaded when a level starts. Two things read it:
//   - the material passes, which lay frost on the surfaces of freezing rooms (shaders/frost_surface.glsl)
//   - VK_Temperature_Shimmer, which bends the lit scene where the eye looks through hot air (shaders/room_shimmer.frag),
//     after the smoke and before the upscaler, so everything behind the air shimmers with it
//
// Cost: frost is a part of the material passes and has no pass of its own. The shimmer is one copy of the scene and one
// full screen triangle, and only runs while the player is within TEMP_HOT_REACH of a hot room. A level without a cold or
// hot room costs nothing: no volume, MATERIAL_FROST clear, no shimmer.
//

// NVRHI pulls in C++ standard headers, which must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/RoomTemperature.h"
#include "renderer/Vulkan/vk_local.h"

static idCVar r_vkFrost( "r_vkFrost", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"frost on the surfaces of rooms below freezing: 0 = none, 1 = everything is covered at 20 below, 2 = already at 10 below", 0.0f, 2.0f );
static idCVar r_vkFrostBrightness( "r_vkFrostBrightness", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how light the frost is; 1 is a grey blue that stays dark in a dark room", 0.2f, 1.6f );
static idCVar r_vkHeatShimmer( "r_vkHeatShimmer", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"shimmering air in rooms hotter than 35 degrees: 0 = none, 1 = normal, 2 = strongest", 0.0f, 2.0f );
extern idCVar r_vkRoomTemperature;	// RoomTemperature.cpp

static const float FROST_FULL_BELOW = 20.0f;	// degrees below freezing
static const float SHIMMER_FULL_ABOVE = 25.0f;	// degrees above ROOM_TEMP_SHIMMER

// std140, mirrors RoomTempConstants in shaders/room_temperature.glsl
typedef struct {
	float		scale[4];
	float		bias[4];
	float		frost[4];
	float		shimmer[4];
} vkRoomTempConstants_t;

// push constants of room_shimmer.frag
typedef struct {
	int32_t		viewport[4];
	int32_t		size[4];
	float		origin[4];
	float		forward[4];
	float		right[4];
	float		up[4];
} vkShimmerParms_t;

static struct {
	bool							initialized;
	nvrhi::TextureHandle			volume;			// 1 x 1 x 1 until a level has one, so the sets always have something
	int								volumeSize[3];
	int								generation;		// of the uploaded volume, 0 = none
	nvrhi::BufferHandle				constants;
	vkRoomTempConstants_t			written;
	bool							seeded;			// the first view gave both something to read

	nvrhi::ShaderHandle				shimmerVS, shimmerPS;
	nvrhi::BindingLayoutHandle		shimmerLayout;
	nvrhi::GraphicsPipelineHandle	shimmerPipeline;
	nvrhi::TextureHandle			sceneCopy;

	// this frame's view of the player
	bool							shimmer;
	vkShimmerParms_t				shimmerParms;
} vkt;

/*
====================
Temperature_CreateVolume
====================
*/
static void Temperature_CreateVolume( const int size[3] ) {
	nvrhi::TextureDesc desc;
	desc.width = size[0];
	desc.height = size[1];
	desc.depth = size[2];
	desc.dimension = nvrhi::TextureDimension::Texture3D;
	desc.format = nvrhi::Format::R8_UNORM;
	desc.debugName = "room temperatures";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	vkt.volume = vkr.device->createTexture( desc );
	vkt.volumeSize[0] = size[0];
	vkt.volumeSize[1] = size[1];
	vkt.volumeSize[2] = size[2];
	vkt.generation = 0;
}

/*
====================
Temperature_ShimmerItems
====================
*/
static void Temperature_ShimmerItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkt.sceneCopy ? vkt.sceneCopy : vkr.backColor ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 20, vkt.volume ) );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 1, vkt.constants ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( VK_SAMPLER_LINEAR_CLAMP ) ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkShimmerParms_t ) ) );
}

/*
====================
VK_Temperature_Init
====================
*/
void VK_Temperature_Init( void ) {
	memset( &vkt.written, 0, sizeof( vkt.written ) );
	vkt.shimmer = false;
	vkt.sceneCopy = nullptr;
	const int one[3] = { 1, 1, 1 };
	Temperature_CreateVolume( one );
	vkt.constants = vkr.device->createBuffer( nvrhi::BufferDesc().setByteSize( sizeof( vkRoomTempConstants_t ) ).setIsConstantBuffer( true )
		.setDebugName( "room temperature constants" ).setInitialState( nvrhi::ResourceStates::ConstantBuffer ).setKeepInitialState( true ) );
	vkt.shimmerVS = VK_LoadShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkt.shimmerPS = VK_LoadShader( "room_shimmer.frag", nvrhi::ShaderType::Pixel );
	if ( !vkt.volume || !vkt.constants || !vkt.shimmerVS || !vkt.shimmerPS ) {
		return;
	}
	vkt.seeded = false;

	nvrhi::BindingSetDesc probe;
	Temperature_ShimmerItems( probe );
	vkt.shimmerLayout = VK_LayoutFromSet( probe, nvrhi::ShaderType::Pixel );
	nvrhi::GraphicsPipelineDesc desc = VK_FullscreenDesc( vkt.shimmerVS, vkt.shimmerPS, vkt.shimmerLayout );
	// the colour is replaced, what the target keeps in alpha stays
	desc.renderState.blendState.targets[0].enableBlend().setSrcBlend( nvrhi::BlendFactor::One ).setDestBlend( nvrhi::BlendFactor::Zero )
		.setSrcBlendAlpha( nvrhi::BlendFactor::Zero ).setDestBlendAlpha( nvrhi::BlendFactor::One );
	vkt.shimmerPipeline = VK_CreateGraphicsPipeline( desc, VK_BackTarget() );
	vkt.initialized = vkt.shimmerPipeline != nullptr;
}

/*
====================
VK_Temperature_Shutdown
====================
*/
void VK_Temperature_Shutdown( void ) {
	vkt.initialized = false;
	vkt.shimmer = false;
	vkt.volume = nullptr;
	vkt.constants = nullptr;
	vkt.sceneCopy = nullptr;
	vkt.shimmerVS = vkt.shimmerPS = nullptr;
	vkt.shimmerLayout = nullptr;
	vkt.shimmerPipeline = nullptr;
	vkt.generation = 0;
}

/*
====================
VK_Temperature_Volume

	What the material passes bind (texture 20 and constant buffer 1 of shaders/room_temperature.glsl)
====================
*/
nvrhi::ITexture *VK_Temperature_Volume( void ) {
	return vkt.volume;
}

/*
====================
VK_Temperature_Constants
====================
*/
nvrhi::IBuffer *VK_Temperature_Constants( void ) {
	return vkt.constants;
}

/*
====================
VK_Temperature_BeginView

	Main thread, before the material passes make their sets: uploads a new level's volume, which may be another texture.
	True when the view's surfaces can have frost.
====================
*/
bool VK_Temperature_BeginView( const viewDef_t *view ) {
	const bool player = VK_Backend_IsHistoryView();
	if ( player ) {
		vkt.shimmer = false;
	}
	idRenderWorldLocal *world = view->renderWorld;
	if ( !vkt.volume || !vkt.constants || world == NULL ) {
		return false;
	}
	if ( !vkt.seeded ) {
		// a mild room, should a pass read the volume before a level set it
		static const byte mild = (byte)( ( ROOM_TEMP_MILD - ROOM_TEMP_LOWEST ) * ( 255.0f / ROOM_TEMP_RANGE ) );
		if ( vkt.generation == 0 ) {
			VK_UploadList()->writeTexture( vkt.volume, 0, 0, &mild, 1, 1 );
		}
		VK_UploadList()->writeBuffer( vkt.constants, &vkt.written, sizeof( vkt.written ) );
		vkt.seeded = true;
	}
	const idVec3 &origin = view->renderView.vieworg;
	if ( player && world == tr.primaryWorld && view->renderView.viewID != 0 && r_vkRoomTemperature.GetBool() ) {
		R_RoomTemperature_Visor( world->roomTemperature.At( *world, origin ), view->renderView.time );
	}
	const roomTempVolume_t *vol = world->roomTemperature.Volume( *world );
	if ( vol == NULL ) {
		return false;
	}
	if ( vol->size[0] != vkt.volumeSize[0] || vol->size[1] != vkt.volumeSize[1] || vol->size[2] != vkt.volumeSize[2] ) {
		Temperature_CreateVolume( vol->size );
		if ( !vkt.volume ) {
			return false;
		}
	}
	if ( vkt.generation != vol->generation ) {
		const size_t rowPitch = (size_t)vol->size[0];
		VK_UploadList()->writeTexture( vkt.volume, 0, 0, vol->texels.Ptr(), rowPitch, rowPitch * vol->size[1] );
		VK_NoteUpload( rowPitch * vol->size[1] * vol->size[2] );
		vkt.generation = vol->generation;
	}

	vkRoomTempConstants_t c;
	memset( &c, 0, sizeof( c ) );
	const idVec3 extent = vol->bounds[1] - vol->bounds[0];
	for ( int i = 0; i < 3; i++ ) {
		c.scale[i] = 1.0f / extent[i];
		c.bias[i] = -vol->bounds[0][i] / extent[i];
	}
	c.frost[0] = r_vkFrost.GetFloat();
	c.frost[1] = FROST_FULL_BELOW;
	c.frost[2] = r_vkFrostBrightness.GetFloat();
	c.shimmer[0] = r_vkHeatShimmer.GetFloat();
	c.shimmer[1] = SHIMMER_FULL_ABOVE;
	c.shimmer[2] = ROOM_TEMP_SHIMMER;
	if ( memcmp( &c, &vkt.written, sizeof( c ) ) ) {
		VK_UploadList()->writeBuffer( vkt.constants, &c, sizeof( c ) );
		vkt.written = c;
	}

	if ( player && vkt.initialized && r_vkHeatShimmer.GetFloat() > 0.0f && vol->hottest > ROOM_TEMP_SHIMMER && world->roomTemperature.HotNear( origin ) ) {
		const idMat3 &axis = view->renderView.viewaxis;	// forward, left, up
		const idVec3 right = axis[1] * -idMath::Tan( DEG2RAD( view->renderView.fov_x * 0.5f ) );
		const idVec3 up = axis[2] * idMath::Tan( DEG2RAD( view->renderView.fov_y * 0.5f ) );
		vkShimmerParms_t &p = vkt.shimmerParms;
		memset( &p, 0, sizeof( p ) );
		for ( int i = 0; i < 3; i++ ) {
			p.origin[i] = origin[i];
			p.forward[i] = axis[0][i];
			p.right[i] = right[i];
			p.up[i] = up[i];
		}
		// the noise only has 24 bits: the same shimmer again every 1000 seconds, which nobody can tell
		p.origin[3] = ( view->renderView.time % 1000000 ) * 0.001f;
		vkt.shimmer = true;
	}
	return r_vkFrost.GetFloat() > 0.0f && vol->coldest < ROOM_TEMP_FROST;
}

/*
====================
VK_Temperature_Shimmer

	Over the lit scene of the player's view, like the heat of the fires in VK_Gas_Composite
====================
*/
void VK_Temperature_Shimmer( nvrhi::ICommandList *cmd ) {
	if ( !vkt.initialized || !vkt.shimmer || !VK_Backend_IsHistoryView() || !VK_Lighting_LitImage() || !vkr.backFramebuffer || !VK_Material_ViewDepth() ) {
		return;
	}
	vkt.shimmer = false;
	const idVkDetailTimer timer( "heat shimmer" );
	int rect[4];
	int width, height;
	VK_Lighting_RenderSize( &width, &height );
	if ( VK_Post_Active() ) {
		VK_Post_SceneRect( rect );
	} else {
		float minX, minY;
		VK_Backend_SceneViewport( &minX, &minY );
		rect[0] = (int)minX;
		rect[1] = (int)minY;
		rect[2] = width;
		rect[3] = height;
	}
	const nvrhi::TextureDesc &src = vkr.backColor->getDesc();
	if ( !vkt.sceneCopy || vkt.sceneCopy->getDesc().width != src.width || vkt.sceneCopy->getDesc().height != src.height
		|| vkt.sceneCopy->getDesc().format != src.format ) {
		nvrhi::TextureDesc d;
		d.width = src.width;
		d.height = src.height;
		d.format = src.format;
		d.debugName = "scene behind the hot air";
		d.initialState = nvrhi::ResourceStates::ShaderResource;
		d.keepInitialState = true;
		vkt.sceneCopy = vkr.device->createTexture( d );
		if ( !vkt.sceneCopy ) {
			return;
		}
	}
	nvrhi::TextureSlice slice;
	slice.x = rect[0];
	slice.y = rect[1];
	slice.width = rect[2];
	slice.height = rect[3];
	cmd->copyTexture( vkt.sceneCopy, slice, vkr.backColor, slice );

	nvrhi::BindingSetDesc items;
	Temperature_ShimmerItems( items );
	nvrhi::BindingSetHandle set = vkr.device->createBindingSet( items, vkt.shimmerLayout );
	if ( !set ) {
		return;
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkt.shimmerPipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { set };
	cmd->setGraphicsState( state );
	vkShimmerParms_t parms = vkt.shimmerParms;
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = rect[i];
	}
	parms.size[0] = width;
	parms.size[1] = height;
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
}
