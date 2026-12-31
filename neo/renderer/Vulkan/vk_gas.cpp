/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

//
// Smoke, steam, dust and fire as live gas (r_vkVolumetricParticles). vk_gas_effects.cpp turns the game's particle
// effects into puffs; this file simulates them in a sparse grid and draws the result.
//
//   blocks       8x8x8 cells, in memory only where there is gas. The GPU reports what every block holds; the CPU adds
//                blocks where gas is about to flow and frees empty ones, two or three frames behind.
//   walls        the level's triangles block the faces between cells, not whole cells, so walls thinner than a cell
//                still hold smoke. Doors, lifts and props are put in again when they move.
//   step         advection, puffs and forces, then a pressure solve (red-black, warm started) that makes the gas flow
//                round things and spreads blasts along floors. Blocks out of sight take fewer, longer steps
//                (r_vkGasHiddenRate): smoke spreads through whole halls that the player isn't looking at.
//   half rate    one step takes two frames (r_vkGasHalfRate). The first one moves the gas, the second one solves the
//                pressure, so every frame has about half of the work. See gasPart_t.
//   light        the level's lights with ray traced shadows, the smoke's own shadow and the irradiance volumes, for a
//                quarter of the blocks per frame.
//   picture      a ray per pixel through the blocks (gas_march.comp), laid over the lit scene in front of the other
//                translucent surfaces, with the heat's distortion; smoke also shadows the level (gas_shadow.comp).
//   embers       rise from fires, carried by the gas.
//
// Cost: about 34 KB per block; 3840 blocks (r_vkGasBlocks) are about 135 MB with the page table. GPU time follows the
// number of blocks and the pixels they cover. r_vkGasBudgetMs holds it: over budget the lighting is refreshed less
// often, then the smoke's shadows, the resolution, the fire's fine grid and finally the farthest effects go. With
// r_vkVolumetricParticles 0 nothing here runs and the memory is freed.

#include <nvrhi/nvrhi.h>
#include <algorithm>
#include <array>
#include <cmath>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_particles.h"
#include "renderer/Vulkan/vk_gas.h"

static idCVar r_vkGasBlocks( "r_vkGasBlocks", "3840", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most blocks of volumetric gas (8x8x8 cells, about 34 KB each)", 256, 8192 );
static idCVar r_vkGasBudgetMs( "r_vkGasBudgetMs", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"GPU milliseconds the volumetric gas may take per frame before it lowers its quality, 0 = no limit" );
static idCVar r_vkGasQuality( "r_vkGasQuality", "-1", CVAR_RENDERER | CVAR_INTEGER,
	"fixes the quality step of the volumetric gas for comparisons: 0 best .. 6, -1 = automatic", -1, VK_GAS_QUALITIES - 1 );
static idCVar r_vkGasHiddenRate( "r_vkGasHiddenRate", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"smoke that is out of sight moves only in every this many steps, in longer ones, 1 = like the rest", 1, 16 );
static idCVar r_vkGasSolves( "r_vkGasSolves", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"rounds of the pressure that keeps volumetric gas from piling up, the dearest part of the simulation (at most 3 once it is over budget)", 1, 8 );
static idCVar r_vkGasDensity( "r_vkGasDensity", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"thickness of the volumetric smoke (1 = about as thick as the original effects)", 0.0f, 8.0f );
static idCVar r_vkGasFire( "r_vkGasFire", "0.05", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of volumetric fire, per unit of flame", 0.0f, 1.0f );
static idCVar r_vkGasHaze( "r_vkGasHaze", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"strength of the heat distortion over volumetric fire", 0.0f, 8.0f );
static idCVar r_vkGasTurbulence( "r_vkGasTurbulence", "220", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how hard volumetric gas swirls (units / s^2)", 0.0f, 2000.0f );
static idCVar r_vkGasBuoyancy( "r_vkGasBuoyancy", "260", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how fast hot gas rises (units / s^2)", 0.0f, 2000.0f );
static idCVar r_vkGasShadows( "r_vkGasShadows", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"volumetric smoke throws shadows on the level" );
static idCVar r_vkFireEmberBrightness( "r_vkFireEmberBrightness", "9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the embers that rise from fires (above 1 they reach the bloom)", 0.0f, 40.0f );
static idCVar r_vkShowGas( "r_vkShowGas", "0", CVAR_RENDERER | CVAR_INTEGER,
	"prints the state of the volumetric gas every this many frames, 0 = off", 0, 100000 );

const uint32_t GAS_NONE = 0xffffffffu;
const int GAS_PAGES = VK_GAS_WINDOW_XY * VK_GAS_WINDOW_XY * VK_GAS_WINDOW_Z;	// per level
const int GAS_ROW = 16;				// bricks along x and y of an atlas
// room for one large effect on top of a full turn of new ones (VK_GAS_FILL_PER_FRAME), and for gas that spreads
const int GAS_NEW_PER_FRAME = 512;
const int GAS_MAX_INDEXES = 65536;
const int GAS_EMBERS = 2048;
const int GAS_READBACKS = VK_MAX_FRAMES + 2;

// mirrored in gas_common.glsl
typedef struct {
	int32_t		coord[4];
	uint32_t	slot;
	uint32_t	flags;
	uint32_t	puffFirst;
	uint32_t	puffCount;
	uint32_t	neighbors[6];
	uint32_t	colliders;
	float		dt;			// seconds this step lasts for it
} gasGpuBlock_t;
const uint32_t GAS_BLOCK_WALLS = 1, GAS_BLOCK_NEW = 2, GAS_BLOCK_LIGHT = 4, GAS_BLOCK_KEEP = 8, GAS_BLOCK_DARK = 16;

typedef struct {
	int32_t		windowMin[2][4];
	float		cell[4];
	uint32_t	counts[4];
	float		sim[4];
	float		look[4];
	float		march[4];
	uint32_t	size[4];
	float		atlas[4];
	float		atlas2[4];
} gasParams_t;
const uint32_t GASF_LIGHTS = 1, GASF_VOLUMES = 2;

typedef struct {
	bool		used;
	int			level;
	int			coord[3];
	uint64_t	born;		// step
	uint64_t	wanted;		// step that last needed it
	uint32_t	stats;		// newest report of the GPU
	uint64_t	statStep;	// step of that report, 0 = none yet
	bool		hasWalls;
	bool		settled;	// velocity[0] and [1] etc. hold the same: it may be left out of a step
	float		waited;		// seconds since its gas last moved
	int			areas[4];	// of the level that it reaches into
	int			numAreas;
	uint32_t	puffFirst, puffCount;
} gasBlock_t;

typedef std::array<uint8_t, 512> gasFaces_t;

// what one door, lift or prop adds to the walls of a block
typedef struct {
	vkGasMover_t						mover;		// where it stood then
	std::shared_ptr<const gasFaces_t>	faces;		// null: nothing
} gasMoverFaces_t;

typedef struct {
	nvrhi::BufferHandle	buffer;
	nvrhi::BufferHandle	sprites;	// drift of the particles
	bool				hasStats;
	bool				hasSprites;
	uint64_t			serial;		// frame it was recorded in
	uint64_t			step;
	bool				busy;
} gasReadback_t;

typedef struct {
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
} gasPass_t;

typedef struct {
	float	mins[4];
	float	maxs[4];
} gasShadowParms_t;

typedef struct {
	int32_t	viewport[4];
	int32_t	size[4];
	int32_t	options[4];
} gasCompositeParms_t;

typedef struct {
	float	right[4];
	float	up[4];
	float	camera[4];
	float	parms[4];
} gasEmberParms_t;

enum {
	GASP_PAGES, GASP_CLEAR, GASP_ADVECT, GASP_DIVERGENCE, GASP_PRESSURE, GASP_PROJECT, GASP_LIGHT, GASP_SHADE, GASP_CATCH_UP,
	GASP_MARCH, GASP_SHADOW, GASP_EMBERS, GASP_SPRITES, GASP_COUNT
};

// What a frame does of a step. At half rate a step is two frames long, and what the picture reads (shaded, heat) changes in
// both, or the smoke would visibly jerk at 30 steps per second:
//
//   GAS_MOVE     first the picture catches up with the last step, then the gas moves and takes in the puffs
//   GAS_SOLVE    pressure and light; the picture goes half of the way to the new state
//
// The full rate does both in every frame, and the picture always shows the newest state. That is 1 to 2 frames sooner.
typedef enum { GAS_REST = 0, GAS_MOVE = 1, GAS_SOLVE = 2, GAS_WHOLE = GAS_MOVE | GAS_SOLVE } gasPart_t;

static struct vkGasBack_s {
	bool							initialized;
	gasPass_t						passes[GASP_COUNT];
	nvrhi::ShaderHandle				compositeVS, compositePS;
	nvrhi::BindingLayoutHandle		compositeLayout;
	nvrhi::GraphicsPipelineHandle	compositePipeline;
	nvrhi::IFramebuffer *			compositeFor;

	// what the fog reads when there is no gas
	nvrhi::BufferHandle				noParams, noPages;
	nvrhi::TextureHandle			noShaded, noHeat;

	int								maxBlocks;				// 0: no memory taken
	nvrhi::TextureHandle			velocity[2], density[2], medium[2], pressure, divergence, light, shaded, heat;
	nvrhi::BufferHandle				params, blockBuffer, pages, pageChanges, faces, puffs, puffIndexes, bodies, stats, tiles;
	nvrhi::BufferHandle				embers, emberVertexes, emberIndexes;
	nvrhi::BufferHandle				sprites, spriteOffsets;	// this frame's particles, and the drift per slot
	int								current;				// velocity[current] etc. hold the newest state
	nvrhi::TextureHandle			image, extra, shadow, sceneCopy;
	int								imageWidth, imageHeight;
	gasReadback_t					readbacks[GAS_READBACKS];

	// blocks
	std::vector<gasBlock_t>			slots;
	std::vector<std::vector<gasMoverFaces_t>>	moverFaces;	// per slot
	std::vector<int>				freeSlots;
	std::vector<uint32_t>			pageTable;				// both levels: slot + 1, 0 = none
	std::vector<uint32_t>			changedPages;
	std::vector<uint8_t>			pageChanged;
	int								windowMin[2][3];
	uint64_t						step;
	int								level;					// of the front end's levels
	bool							clearPages;
	std::unordered_map<uint64_t, std::shared_ptr<const gasFaces_t>>	wallCache;	// null: open
	std::unordered_map<int, vkGasMover_t>	movers;
	int								usedBlocks;
	int								refused;

	// this frame
	bool							active;					// there is gas to draw
	uint64_t						activeSerial;
	int								part;					// gasPart_t
	bool							half;					// this step takes two frames
	bool							unsolved;				// the last frame moved the gas, this one has to solve it
	int								lagging;				// blocks whose picture is only half of the way to the last step
	int								catchUp;				// of them, in this frame
	bool							haze;
	int								quality;
	int								marchScale;
	gasParams_t						frameParams;
	std::vector<gasGpuBlock_t>		gpuBlocks;				// first the ones that move, then the ones that are only kept
	int								moving;					// of them
	const idRenderWorld *			world;
	std::vector<uint32_t>			gpuPages;				// index, value pairs
	std::vector<std::pair<int, std::shared_ptr<const gasFaces_t>>>	gpuFaces;	// slot, faces
	std::vector<vkGasPuff_t>		gpuPuffs;
	std::vector<uint32_t>			gpuIndexes;
	std::vector<vkGasBody_t>		gpuBodies;
	std::vector<float>				gpuTiles;
	std::vector<vkGasEmber_t>		gpuEmbers;
	std::vector<vkGasSprite_t>		gpuSprites;
	int								emberFirst;				// where the new ones go
	int								emberNext;
	float							emberTime;				// the last ember is out at this time
	gasEmberParms_t					emberParms;
	gasShadowParms_t				shadowParms;
	nvrhi::BindingSetHandle			sets[GASP_COUNT];
	int								readback;				// -1 = none
	bool							drawShadow;

	// budget
	float							averageMs;
	int								qualityFrames;
} vkgas;

/*
====================
VK_Gas_MaxBlocks
====================
*/
int VK_Gas_MaxBlocks( void ) {
	static const float share[VK_GAS_QUALITIES] = { 1.0f, 1.0f, 1.0f, 1.0f, 0.75f, 0.6f, 0.4f };
	return (int)( r_vkGasBlocks.GetInteger() * share[idMath::ClampInt( 0, VK_GAS_QUALITIES - 1, vkGasQuality.load() )] );
}

/*
================================================================================================

	Resources

================================================================================================
*/

/*
====================
Gas_GridItems

	What every pass binds of the grid
====================
*/
static void Gas_GridItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 40, vkgas.params ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 42, vkgas.pages ) );
}

/*
====================
Gas_SimItems
====================
*/
static void Gas_SimItems( nvrhi::BindingSetDesc &d ) {
	Gas_GridItems( d );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 41, vkgas.blockBuffer ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 43, vkgas.faces ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 44, vkgas.puffs ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 45, vkgas.puffIndexes ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 46, vkgas.bodies ) );
}

/*
====================
Gas_LightItems

	The scene and its lights for ray traced lighting (set 1: the bindless table)
====================
*/
static void Gas_LightItems( nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	VK_AddSceneItems( d, tlas );
	VK_AddSamplers( d );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, VK_Lighting_Constants() ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, VK_Lighting_Lights() ) );
	VK_GI_WorldItems( d );
	VK_GI_LightGridItems( d );
}

/*
====================
Gas_Fill
====================
*/
static void Gas_Fill( int pass, nvrhi::BindingSetDesc &d, nvrhi::rt::IAccelStruct *tlas ) {
	typedef nvrhi::BindingSetItem bindingItem_t;
	const int cur = vkgas.current, next = cur ^ 1;
	const int newest = ( vkgas.part & GAS_SOLVE ) ? next : cur;		// what has only moved still piles up at walls
	nvrhi::ISampler *linear = VK_Sampler( VK_SAMPLER_LINEAR_CLAMP );
	switch ( pass ) {
		case GASP_PAGES:
			d.addItem( bindingItem_t::StructuredBuffer_SRV( 0, vkgas.pageChanges ) );
			d.addItem( bindingItem_t::StructuredBuffer_UAV( 0, vkgas.pages ) );
			d.addItem( bindingItem_t::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
			break;
		case GASP_CLEAR:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Texture_UAV( 20, vkgas.velocity[cur] ) );
			d.addItem( bindingItem_t::Texture_UAV( 21, vkgas.density[cur] ) );
			d.addItem( bindingItem_t::Texture_UAV( 22, vkgas.medium[cur] ) );
			d.addItem( bindingItem_t::Texture_UAV( 23, vkgas.pressure ) );
			d.addItem( bindingItem_t::Texture_UAV( 25, vkgas.shaded ) );
			d.addItem( bindingItem_t::Texture_UAV( 26, vkgas.heat ) );
			d.addItem( bindingItem_t::Texture_UAV( 27, vkgas.light ) );
			break;
		case GASP_ADVECT:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Sampler( 0, linear ) );
			d.addItem( bindingItem_t::Texture_SRV( 47, vkgas.velocity[cur] ) );
			d.addItem( bindingItem_t::Texture_SRV( 48, vkgas.density[cur] ) );
			d.addItem( bindingItem_t::Texture_SRV( 49, vkgas.medium[cur] ) );
			d.addItem( bindingItem_t::Texture_UAV( 20, vkgas.velocity[next] ) );
			d.addItem( bindingItem_t::Texture_UAV( 21, vkgas.density[next] ) );
			d.addItem( bindingItem_t::Texture_UAV( 22, vkgas.medium[next] ) );
			break;
		case GASP_DIVERGENCE:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Texture_SRV( 47, vkgas.velocity[next] ) );
			d.addItem( bindingItem_t::Texture_UAV( 24, vkgas.divergence ) );
			break;
		case GASP_PRESSURE:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Texture_SRV( 50, vkgas.divergence ) );
			d.addItem( bindingItem_t::Texture_UAV( 23, vkgas.pressure ) );
			break;
		case GASP_PROJECT:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Texture_SRV( 51, vkgas.pressure ) );
			d.addItem( bindingItem_t::Texture_UAV( 20, vkgas.velocity[next] ) );
			break;
		case GASP_LIGHT:
			Gas_SimItems( d );
			Gas_LightItems( d, tlas );
			d.addItem( bindingItem_t::Texture_SRV( 48, vkgas.density[next] ) );
			d.addItem( bindingItem_t::Texture_UAV( 27, vkgas.light ) );
			break;
		case GASP_SHADE:
		case GASP_CATCH_UP:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Texture_SRV( 47, vkgas.velocity[pass == GASP_SHADE ? next : cur] ) );
			d.addItem( bindingItem_t::Texture_SRV( 48, vkgas.density[pass == GASP_SHADE ? next : cur] ) );
			d.addItem( bindingItem_t::Texture_SRV( 52, vkgas.light ) );
			d.addItem( bindingItem_t::Texture_UAV( 25, vkgas.shaded ) );
			d.addItem( bindingItem_t::Texture_UAV( 26, vkgas.heat ) );
			d.addItem( bindingItem_t::StructuredBuffer_UAV( 28, vkgas.stats ) );
			d.addItem( bindingItem_t::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
			break;
		case GASP_MARCH:
			Gas_GridItems( d );
			d.addItem( bindingItem_t::Sampler( 0, linear ) );
			d.addItem( bindingItem_t::ConstantBuffer( 0, VK_Lighting_Constants() ) );
			d.addItem( bindingItem_t::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			d.addItem( bindingItem_t::Texture_SRV( 53, vkgas.shaded ) );
			d.addItem( bindingItem_t::Texture_SRV( 54, vkgas.heat ) );
			d.addItem( bindingItem_t::StructuredBuffer_SRV( 55, vkgas.tiles ) );
			d.addItem( bindingItem_t::Texture_UAV( 0, vkgas.image ) );
			d.addItem( bindingItem_t::Texture_UAV( 1, vkgas.extra ) );
			break;
		case GASP_SHADOW:
			Gas_GridItems( d );
			Gas_LightItems( d, tlas );
			d.addItem( bindingItem_t::Texture_SRV( 1, VK_Material_ViewDepth() ) );
			d.addItem( bindingItem_t::Texture_SRV( 47, VK_Material_GBuffer( VK_GBUFFER_PARAMS ) ) );
			d.addItem( bindingItem_t::Texture_SRV( 53, vkgas.shaded ) );
			d.addItem( bindingItem_t::Texture_SRV( 54, vkgas.heat ) );
			d.addItem( bindingItem_t::Texture_UAV( 0, vkgas.shadow ) );
			d.addItem( bindingItem_t::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( gasShadowParms_t ) ) );
			break;
		case GASP_EMBERS:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Sampler( 0, linear ) );
			d.addItem( bindingItem_t::Texture_SRV( 47, vkgas.velocity[newest] ) );
			d.addItem( bindingItem_t::StructuredBuffer_UAV( 0, vkgas.embers ) );
			d.addItem( bindingItem_t::StructuredBuffer_UAV( 1, vkgas.emberVertexes ) );
			d.addItem( bindingItem_t::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( gasEmberParms_t ) ) );
			break;
		case GASP_SPRITES:
			Gas_SimItems( d );
			d.addItem( bindingItem_t::Sampler( 0, linear ) );
			d.addItem( bindingItem_t::Texture_SRV( 47, vkgas.velocity[newest] ) );
			d.addItem( bindingItem_t::StructuredBuffer_SRV( 48, vkgas.sprites ) );
			d.addItem( bindingItem_t::StructuredBuffer_UAV( 0, vkgas.spriteOffsets ) );
			d.addItem( bindingItem_t::PushConstants( VK_PUSH_CONSTANT_SLOT, 16 ) );
			break;
	}
}

/*
====================
Gas_CompositeItems
====================
*/
static void Gas_CompositeItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, vkgas.image ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkgas.extra ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, VK_Material_ViewDepth() ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 3, vkgas.haze && vkgas.sceneCopy ? vkgas.sceneCopy : vkgas.image ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 4, vkgas.shadow ) );
	d.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( VK_SAMPLER_LINEAR_CLAMP ) ) );
	d.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( gasCompositeParms_t ) ) );
}

/*
====================
Gas_IsBindless
====================
*/
static bool Gas_IsBindless( int pass ) {
	return pass == GASP_LIGHT || pass == GASP_SHADOW;
}

/*
====================
VK_Gas_Init
====================
*/
void VK_Gas_Init( void ) {
	static const char *const shaders[GASP_COUNT] = { "gas_pages.comp", "gas_clear.comp", "gas_advect.comp", "gas_divergence.comp",
		"gas_pressure.comp", "gas_project.comp", "gas_light.comp", "gas_shade.comp", "gas_shade.comp", "gas_march.comp", "gas_shadow.comp", "gas_embers.comp",
		"gas_sprites.comp" };
	vkgas.initialized = false;
	vkgas.maxBlocks = 0;
	vkgas.averageMs = 0.0f;
	vkgas.qualityFrames = 0;
	vkgas.active = false;
	vkGasQuality.store( 0 );
	static bool commands = false;
	if ( !commands ) {
		commands = true;
		VK_Gas_InitCommands();
	}
	// the fog pass always binds something
	vkgas.noParams = VK_CreateBuffer( "no gas", sizeof( gasParams_t ), sizeof( gasParams_t ), true );
	vkgas.noPages = VK_CreateBuffer( "no gas pages", 16, 4, true );
	vkgas.noShaded = VK_CreateImage( "no gas light", 1, 1, nvrhi::Format::RGBA16_FLOAT, 1, 1 );
	vkgas.noHeat = VK_CreateImage( "no gas heat", 1, 1, nvrhi::Format::R16_FLOAT, 1, 1 );
	if ( vkgas.noParams ) {
		const gasParams_t zero = {};
		VK_UploadList()->writeBuffer( vkgas.noParams, &zero, sizeof( zero ) );
	}
	if ( !vkr.rayQuery ) {
		return;
	}
	for ( int p = 0; p < GASP_COUNT; p++ ) {
		nvrhi::ShaderHandle cs = VK_LoadShader( shaders[p] );
		if ( !cs ) {
			return;
		}
		nvrhi::BindingSetDesc probe;
		Gas_Fill( p, probe, NULL );
		vkgas.passes[p].layout = VK_LayoutFromSet( probe );
		vkgas.passes[p].pipeline = VK_CreateComputePipeline( cs, vkgas.passes[p].layout, Gas_IsBindless( p ) );
		if ( !vkgas.passes[p].pipeline ) {
			common->Warning( "Vulkan: the pipeline of %s failed, smoke and fire stay sprites", shaders[p] );
			return;
		}
	}
	vkgas.compositeVS = VK_LoadShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkgas.compositePS = VK_LoadShader( "gas_composite.frag", nvrhi::ShaderType::Pixel );
	nvrhi::BindingSetDesc probe;
	Gas_CompositeItems( probe );
	vkgas.compositeLayout = VK_LayoutFromSet( probe, nvrhi::ShaderType::Pixel );
	vkgas.initialized = vkgas.compositeVS && vkgas.compositePS && vkgas.compositeLayout;
	vkGasReady.store( vkgas.initialized );
}

/*
====================
Gas_FreeResources
====================
*/
static void Gas_FreeResources( void ) {
	vkgas.maxBlocks = 0;
	vkgas.active = false;
	for ( int i = 0; i < 2; i++ ) {
		vkgas.velocity[i] = vkgas.density[i] = vkgas.medium[i] = nullptr;
	}
	vkgas.pressure = vkgas.divergence = vkgas.light = vkgas.shaded = vkgas.heat = nullptr;
	vkgas.params = vkgas.blockBuffer = vkgas.pages = vkgas.pageChanges = vkgas.faces = nullptr;
	vkgas.puffs = vkgas.puffIndexes = vkgas.bodies = vkgas.stats = vkgas.tiles = nullptr;
	vkgas.embers = vkgas.emberVertexes = vkgas.emberIndexes = nullptr;
	vkgas.sprites = vkgas.spriteOffsets = nullptr;
	vkgas.image = vkgas.extra = vkgas.shadow = vkgas.sceneCopy = nullptr;
	vkgas.imageWidth = vkgas.imageHeight = 0;
	for ( int i = 0; i < GAS_READBACKS; i++ ) {
		vkgas.readbacks[i].buffer = vkgas.readbacks[i].sprites = nullptr;
		vkgas.readbacks[i].busy = false;
	}
	for ( int i = 0; i < GASP_COUNT; i++ ) {
		vkgas.sets[i] = nullptr;
	}
	vkgas.slots.clear();
	vkgas.moverFaces.clear();
	vkgas.freeSlots.clear();
	std::vector<uint32_t>().swap( vkgas.pageTable );
	std::vector<uint8_t>().swap( vkgas.pageChanged );
	vkgas.changedPages.clear();
	vkgas.wallCache.clear();
	vkgas.movers.clear();
	vkgas.gpuFaces.clear();
}

/*
====================
VK_Gas_Shutdown
====================
*/
void VK_Gas_Shutdown( void ) {
	vkGasReady.store( false );
	vkgas.initialized = false;
	Gas_FreeResources();
	for ( int i = 0; i < GASP_COUNT; i++ ) {
		vkgas.passes[i].pipeline = nullptr;
		vkgas.passes[i].layout = nullptr;
	}
	vkgas.compositeVS = vkgas.compositePS = nullptr;
	vkgas.compositeLayout = nullptr;
	vkgas.compositePipeline = nullptr;
	vkgas.compositeFor = NULL;
	vkgas.noParams = vkgas.noPages = nullptr;
	vkgas.noShaded = vkgas.noHeat = nullptr;
}

/*
====================
Gas_Reset

	All blocks go: another level
====================
*/
static void Gas_Reset( void ) {
	const int n = vkgas.maxBlocks;
	gasBlock_t none;
	memset( &none, 0, sizeof( none ) );
	vkgas.slots.assign( n, none );
	vkgas.moverFaces.assign( n, std::vector<gasMoverFaces_t>() );
	vkgas.freeSlots.clear();
	for ( int i = n - 1; i >= 0; i-- ) {
		vkgas.freeSlots.push_back( i );
	}
	vkgas.pageTable.assign( GAS_PAGES * 2, 0 );
	vkgas.pageChanged.assign( GAS_PAGES * 2, 0 );
	vkgas.changedPages.clear();
	vkgas.clearPages = true;
	vkgas.wallCache.clear();
	vkgas.movers.clear();
	vkgas.usedBlocks = 0;
	vkgas.emberTime = 0.0f;
	vkgas.unsolved = false;
	vkgas.lagging = 0;
	for ( int i = 0; i < GAS_READBACKS; i++ ) {
		vkgas.readbacks[i].busy = false;
	}
}

/*
====================
Gas_EnsureResources
====================
*/
static bool Gas_EnsureResources( void ) {
	const int row2 = GAS_ROW * GAS_ROW;
	const int want = ( ( r_vkGasBlocks.GetInteger() + row2 - 1 ) / row2 ) * row2;
	if ( vkgas.maxBlocks != want ) {
		Gas_FreeResources();
		const int layers = want / row2;
		const int s = GAS_ROW * 8, sz = layers * 8;
		for ( int i = 0; i < 2; i++ ) {
			vkgas.velocity[i] = VK_CreateImage( "gas velocity", s, s, nvrhi::Format::RGBA16_FLOAT, 1, sz );
			vkgas.density[i] = VK_CreateImage( "gas density", s, s, nvrhi::Format::RGBA16_FLOAT, 1, sz );
			vkgas.medium[i] = VK_CreateImage( "gas medium", s, s, nvrhi::Format::RG16_FLOAT, 1, sz );
		}
		vkgas.pressure = VK_CreateImage( "gas pressure", s, s, nvrhi::Format::R32_FLOAT, 1, sz );
		vkgas.divergence = VK_CreateImage( "gas divergence", s, s, nvrhi::Format::R32_FLOAT, 1, sz );
		vkgas.light = VK_CreateImage( "gas light", GAS_ROW * 4, GAS_ROW * 4, nvrhi::Format::RGBA16_FLOAT, 1, layers * 4 );
		vkgas.shaded = VK_CreateImage( "gas shaded", GAS_ROW * 10, GAS_ROW * 10, nvrhi::Format::RGBA16_FLOAT, 1, layers * 10 );
		vkgas.heat = VK_CreateImage( "gas heat", GAS_ROW * 10, GAS_ROW * 10, nvrhi::Format::R16_FLOAT, 1, layers * 10 );
		vkgas.params = VK_CreateBuffer( "gas constants", sizeof( gasParams_t ), sizeof( gasParams_t ), true );
		vkgas.blockBuffer = VK_CreateBuffer( "gas blocks", (uint64_t)want * sizeof( gasGpuBlock_t ), sizeof( gasGpuBlock_t ), true );
		vkgas.pages = VK_CreateBuffer( "gas page table", (uint64_t)GAS_PAGES * 2 * 4, 4, true );
		vkgas.pageChanges = VK_CreateBuffer( "gas page changes", (uint64_t)want * 4 * 8, 8, true );
		vkgas.faces = VK_CreateBuffer( "gas walls", (uint64_t)want * 512, 4, true );
		vkgas.puffs = VK_CreateBuffer( "gas puffs", VK_GAS_MAX_PUFFS * sizeof( vkGasPuff_t ), sizeof( vkGasPuff_t ), true );
		vkgas.puffIndexes = VK_CreateBuffer( "gas puff lists", GAS_MAX_INDEXES * 4, 4, true );
		vkgas.bodies = VK_CreateBuffer( "gas bodies", VK_GAS_MAX_BODIES * sizeof( vkGasBody_t ), sizeof( vkGasBody_t ), true );
		vkgas.stats = VK_CreateBuffer( "gas reports", (uint64_t)want * 4, 4, true );
		bool ok = vkgas.velocity[1] && vkgas.density[1] && vkgas.medium[1] && vkgas.pressure && vkgas.divergence && vkgas.light && vkgas.shaded
			&& vkgas.heat && vkgas.blockBuffer && vkgas.pages && vkgas.faces && vkgas.puffs && vkgas.stats && vkgas.bodies;
		for ( int i = 0; i < GAS_READBACKS; i++ ) {
			vkgas.readbacks[i].buffer = VK_CreateReadback( "gas report readback", (uint64_t)want * 4 );
			vkgas.readbacks[i].sprites = VK_CreateReadback( "gas drift readback", VK_GAS_MAX_SPRITES * 16 );
			ok = ok && vkgas.readbacks[i].buffer && vkgas.readbacks[i].sprites;
		}
		ok = ok && VK_GlowQuadBuffers( GAS_EMBERS, sizeof( vkGasEmber_t ), "fire ember", vkgas.embers, vkgas.emberVertexes, vkgas.emberIndexes );
		vkgas.embers = VK_CreateBuffer( "fire embers", GAS_EMBERS * sizeof( vkGasEmber_t ), sizeof( vkGasEmber_t ), true );	// the shader writes these
		vkgas.sprites = VK_CreateBuffer( "gas particles", VK_GAS_MAX_SPRITES * sizeof( vkGasSprite_t ), sizeof( vkGasSprite_t ), true );
		vkgas.spriteOffsets = VK_CreateBuffer( "gas drift", VK_GAS_MAX_SPRITES * 16, 16, true );
		if ( !ok || !vkgas.embers || !vkgas.sprites || !vkgas.spriteOffsets ) {
			common->Warning( "Vulkan: no memory for the volumetric gas, smoke and fire stay sprites" );
			Gas_FreeResources();
			vkGasReady.store( false );		// until the next vid_restart
			return false;
		}
		vkgas.maxBlocks = want;
		vkgas.current = 0;
		vkgas.step = 0;
		Gas_Reset();
	}
	int w, h;
	VK_Lighting_RenderSize( &w, &h );
	// made for the largest render resolution, so dynamic resolution doesn't make new ones
	w = Max( w, vkr.width );
	h = Max( h, vkr.height );
	if ( !vkgas.image || vkgas.imageWidth != w || vkgas.imageHeight != h ) {
		vkgas.imageWidth = w;
		vkgas.imageHeight = h;
		vkgas.image = VK_CreateImage( "gas picture", w, h, nvrhi::Format::RGBA16_FLOAT );
		vkgas.extra = VK_CreateImage( "gas haze", w, h, nvrhi::Format::RGBA16_FLOAT );
		vkgas.shadow = VK_CreateImage( "gas shadow", ( w + 1 ) / 2, ( h + 1 ) / 2, nvrhi::Format::R8_UNORM );
		vkgas.tiles = VK_CreateBuffer( "gas tiles", (uint64_t)( ( w + 15 ) / 16 ) * ( ( h + 15 ) / 16 ) * 8, 8, true );
		vkgas.sceneCopy = nullptr;
	}
	return vkgas.image && vkgas.extra && vkgas.shadow && vkgas.tiles;
}

/*
================================================================================================

	Walls

================================================================================================
*/

typedef struct {
	float		above[3][9][8][8];	// depth of the crossing nearest to the cell above the face, and which way it faces
	float		below[3][9][8][8];
	int8_t		aboveFront[3][9][8][8];
	int8_t		belowFront[3][9][8][8];
	bool		any;
} gasRaster_t;

/*
====================
Gas_RasterTriangle

	Marks the faces of a block that a triangle (in cells, relative to the block) lies across: those where the line between
	the centers of the two cells goes through it
====================
*/
static void Gas_RasterTriangle( const double p[3][3], gasRaster_t &r ) {
	// the rows of cell centers it can cover. Detailed models are made of triangles that lie between two of them, or in
	// the block next door: most stop here
	int first[3], last[3];
	int misses = 0;
	for ( int a = 0; a < 3; a++ ) {
		const double lo = Min( p[0][a], Min( p[1][a], p[2][a] ) ), hi = Max( p[0][a], Max( p[1][a], p[2][a] ) );
		first[a] = (int)Max( 0.0, ceil( lo - 0.501 ) );
		last[a] = (int)Min( 7.0, floor( hi - 0.499 ) );
		misses += first[a] > last[a];
	}
	if ( misses > 1 ) {
		return;		// a face takes a row along two of the axes
	}
	double e0[3], e1[3], n[3];
	for ( int i = 0; i < 3; i++ ) {
		e0[i] = p[2][i] - p[0][i];
		e1[i] = p[1][i] - p[0][i];
	}
	n[0] = e0[1] * e1[2] - e0[2] * e1[1];
	n[1] = e0[2] * e1[0] - e0[0] * e1[2];
	n[2] = e0[0] * e1[1] - e0[1] * e1[0];
	for ( int a = 0; a < 3; a++ ) {
		const int u = ( a + 1 ) % 3, v = ( a + 2 ) % 3;
		if ( fabs( n[a] ) < 1e-9 ) {
			continue;
		}
		for ( int iv = first[v]; iv <= last[v]; iv++ ) {
			for ( int iu = first[u]; iu <= last[u]; iu++ ) {
				const double U = iu + 0.5, V = iv + 0.5;
				bool pos = true, neg = true;
				for ( int k = 0; k < 3; k++ ) {
					const double *s = p[k], *t = p[( k + 1 ) % 3];
					const double du = t[u] - s[u], dv = t[v] - s[v];
					const double side = du * ( V - s[v] ) - dv * ( U - s[u] );
					// both triangles at an edge count it: a gap would leak
					const double eps = 1e-4 * ( fabs( du ) + fabs( dv ) ) + 1e-9;
					pos = pos && side >= -eps;
					neg = neg && side <= eps;
				}
				if ( !pos && !neg ) {
					continue;
				}
				const double d = p[0][a] - ( n[u] * ( U - p[0][u] ) + n[v] * ( V - p[0][v] ) ) / n[a];
				const double face = floor( d + 0.5 );
				if ( face < 0.0 || face > 8.0 ) {
					continue;
				}
				const int f = (int)face;
				r.any = true;
				if ( (float)d > r.above[a][f][iv][iu] ) {
					r.above[a][f][iv][iu] = (float)d;
					r.aboveFront[a][f][iv][iu] = n[a] > 0.0;
				}
				if ( (float)d < r.below[a][f][iv][iu] ) {
					r.below[a][f][iv][iu] = (float)d;
					r.belowFront[a][f][iv][iu] = n[a] < 0.0;
				}
			}
		}
	}
}

/*
====================
Gas_AddWalls

	Adds the walls of one mesh to a block's faces; false when it has none there
====================
*/
static bool Gas_AddWalls( const idVkGasMesh &mesh, const idVec3 *origin, const idMat3 *axis, int level, const int coord[3], gasFaces_t &faces ) {
	static thread_local gasRaster_t r;
	static thread_local std::vector<uint32_t> found;
	const float h = VK_Gas_CellSize( level );
	idBounds b;
	for ( int a = 0; a < 3; a++ ) {
		b[0][a] = coord[a] * 8 * h - 0.5f * h;
		b[1][a] = ( coord[a] + 1 ) * 8 * h + 0.5f * h;
	}
	idBounds local = b;
	if ( origin ) {
		local.FromTransformedBounds( b, -( *origin * axis->Transpose() ), axis->Transpose() );
	}
	if ( !local.IntersectsBounds( mesh.bounds.Expand( 1.0f ) ) ) {
		return false;
	}
	found.clear();
	int lo[3], hi[3];
	for ( int a = 0; a < 3; a++ ) {
		lo[a] = (int)idMath::Floor( Max( local[0][a], mesh.bounds[0][a] - 4.0f ) / idVkGasMesh::CELL );
		hi[a] = (int)idMath::Floor( Min( local[1][a], mesh.bounds[1][a] + 4.0f ) / idVkGasMesh::CELL );
	}
	for ( int z = lo[2]; z <= hi[2]; z++ ) {
		for ( int y = lo[1]; y <= hi[1]; y++ ) {
			for ( int x = lo[0]; x <= hi[0]; x++ ) {
				auto it = mesh.cells.find( idVkGasMesh::Key( x, y, z ) );
				if ( it != mesh.cells.end() ) {
					found.insert( found.end(), mesh.lists.begin() + it->second.first, mesh.lists.begin() + it->second.first + it->second.second );
				}
			}
		}
	}
	if ( found.empty() ) {
		return false;
	}
	std::sort( found.begin(), found.end() );
	found.erase( std::unique( found.begin(), found.end() ), found.end() );
	r.any = false;
	std::fill_n( &r.above[0][0][0][0], 3 * 9 * 64, -1e9f );
	std::fill_n( &r.below[0][0][0][0], 3 * 9 * 64, 1e9f );
	for ( uint32_t t : found ) {
		double p[3][3];
		for ( int i = 0; i < 3; i++ ) {
			idVec3 w = mesh.verts[t * 3 + i];
			if ( origin ) {
				w = *origin + w * *axis;
			}
			for ( int a = 0; a < 3; a++ ) {
				p[i][a] = (double)w[a] / h - coord[a] * 8;
			}
		}
		Gas_RasterTriangle( p, r );
	}
	if ( !r.any ) {
		return false;
	}
	for ( int a = 0; a < 3; a++ ) {
		for ( int f = 0; f < 9; f++ ) {
			for ( int iv = 0; iv < 8; iv++ ) {
				for ( int iu = 0; iu < 8; iu++ ) {
					if ( r.above[a][f][iv][iu] < -1e8f ) {
						continue;
					}
					int c[3];
					c[( a + 1 ) % 3] = iu;
					c[( a + 2 ) % 3] = iv;
					if ( f < 8 ) {
						c[a] = f;
						// behind the triangle nearest to it: inside the wall
						faces[( c[2] * 8 + c[1] ) * 8 + c[0]] |= (uint8_t)( ( 1 << a ) | ( r.aboveFront[a][f][iv][iu] ? 0 : 64 ) );
					}
					if ( f > 0 ) {
						c[a] = f - 1;
						faces[( c[2] * 8 + c[1] ) * 8 + c[0]] |= (uint8_t)( ( 8 << a ) | ( r.belowFront[a][f][iv][iu] ? 0 : 64 ) );
					}
				}
			}
		}
	}
	return true;
}

/*
====================
Gas_SameMover
====================
*/
static bool Gas_SameMover( const vkGasMover_t &a, const vkGasMover_t &b ) {
	return a.mesh == b.mesh && a.origin.Compare( b.origin, 0.05f ) && a.axis.Compare( b.axis, 0.001f );
}

/*
====================
Gas_BlockKey
====================
*/
static uint64_t Gas_BlockKey( int level, const int coord[3] ) {
	return ( (uint64_t)level << 63 ) | idVkGasMesh::Key( coord[0], coord[1], coord[2] );
}

/*
====================
Gas_BlockBounds
====================
*/
static idBounds Gas_BlockBounds( int level, const int coord[3] ) {
	const float size = VK_Gas_CellSize( level ) * VK_GAS_BLOCK;
	const idVec3 lo( coord[0] * size, coord[1] * size, coord[2] * size );
	return idBounds( lo, lo + idVec3( size, size, size ) );
}

/*
====================
Gas_BuildWalls

	Works out a block's walls and queues them for the GPU. One part that turns, a fan or a wheel, brings its blocks back in
	here in every step, so what the things that stand still add to them is kept: with detailed models that is most of the work
====================
*/
static void Gas_BuildWalls( int slot, const vkGasFrame_t &frame ) {
	gasBlock_t &b = vkgas.slots[slot];
	const uint64_t key = Gas_BlockKey( b.level, b.coord );
	std::shared_ptr<const gasFaces_t> world;
	auto it = vkgas.wallCache.find( key );
	if ( it != vkgas.wallCache.end() ) {
		world = it->second;
	} else {
		std::shared_ptr<gasFaces_t> faces = std::make_shared<gasFaces_t>();
		faces->fill( 0 );
		if ( Gas_AddWalls( *frame.world, NULL, NULL, b.level, b.coord, *faces ) ) {
			world = faces;
		}
		if ( vkgas.wallCache.size() > 16384 ) {
			vkgas.wallCache.clear();	// 8 MB
		}
		vkgas.wallCache[key] = world;
	}
	std::shared_ptr<gasFaces_t> mixed;
	std::vector<gasMoverFaces_t> &known = vkgas.moverFaces[slot];
	static std::vector<gasMoverFaces_t> now;
	now.clear();
	const idBounds bounds = Gas_BlockBounds( b.level, b.coord ).Expand( 4.0f );
	for ( const vkGasMover_t &m : frame.movers ) {
		if ( !m.bounds.IntersectsBounds( bounds ) ) {
			continue;
		}
		if ( !mixed ) {
			mixed = std::make_shared<gasFaces_t>();
			if ( world ) {
				*mixed = *world;
			} else {
				mixed->fill( 0 );
			}
		}
		gasMoverFaces_t part;
		bool have = false;
		for ( gasMoverFaces_t &old : known ) {
			if ( old.mover.id == m.id && Gas_SameMover( old.mover, m ) ) {
				part = std::move( old );
				have = true;
				break;
			}
		}
		if ( !have ) {
			std::shared_ptr<gasFaces_t> faces = std::make_shared<gasFaces_t>();
			faces->fill( 0 );
			part.mover = m;
			if ( Gas_AddWalls( *m.mesh, &m.origin, &m.axis, b.level, b.coord, *faces ) ) {
				part.faces = faces;
			}
		}
		if ( part.faces ) {
			for ( size_t i = 0; i < mixed->size(); i++ ) {
				( *mixed )[i] |= ( *part.faces )[i];
			}
		}
		now.push_back( std::move( part ) );
	}
	known.swap( now );
	now.clear();
	static const std::shared_ptr<const gasFaces_t> open = std::make_shared<const gasFaces_t>( gasFaces_t{} );
	std::shared_ptr<const gasFaces_t> result = mixed ? std::shared_ptr<const gasFaces_t>( mixed ) : world ? world : open;
	b.hasWalls = result != open;
	vkgas.gpuFaces.push_back( std::make_pair( slot, result ) );
}

/*
================================================================================================

	Blocks

================================================================================================
*/

/*
====================
Gas_PageIndex
====================
*/
static int Gas_PageIndex( int level, const int c[3] ) {
	return level * GAS_PAGES + ( ( c[2] & ( VK_GAS_WINDOW_Z - 1 ) ) * VK_GAS_WINDOW_XY + ( c[1] & ( VK_GAS_WINDOW_XY - 1 ) ) ) * VK_GAS_WINDOW_XY
		+ ( c[0] & ( VK_GAS_WINDOW_XY - 1 ) );
}

/*
====================
Gas_InWindow
====================
*/
static bool Gas_InWindow( int level, const int c[3] ) {
	const int *m = vkgas.windowMin[level];
	return c[0] >= m[0] && c[0] < m[0] + VK_GAS_WINDOW_XY && c[1] >= m[1] && c[1] < m[1] + VK_GAS_WINDOW_XY && c[2] >= m[2] && c[2] < m[2] + VK_GAS_WINDOW_Z;
}

/*
====================
Gas_SetPage
====================
*/
static void Gas_SetPage( int index, uint32_t value ) {
	vkgas.pageTable[index] = value;
	if ( !vkgas.pageChanged[index] ) {
		vkgas.pageChanged[index] = 1;
		vkgas.changedPages.push_back( (uint32_t)index );
	}
}

/*
====================
Gas_FindBlock

	The slot of a block, -1 when there is none
====================
*/
static int Gas_FindBlock( int level, const int c[3] ) {
	return Gas_InWindow( level, c ) ? (int)vkgas.pageTable[Gas_PageIndex( level, c )] - 1 : -1;
}

/*
====================
Gas_FreeBlock
====================
*/
static void Gas_FreeBlock( int slot ) {
	gasBlock_t &b = vkgas.slots[slot];
	Gas_SetPage( Gas_PageIndex( b.level, b.coord ), 0 );
	b.used = false;
	vkgas.freeSlots.push_back( slot );
	vkgas.usedBlocks--;
}

/*
====================
Gas_WantBlock

	The block is needed this step; made when there is room
====================
*/
static int Gas_WantBlock( int level, const int c[3], int &created, const vkGasFrame_t &frame ) {
	if ( !Gas_InWindow( level, c ) ) {
		return -1;
	}
	int slot = Gas_FindBlock( level, c );
	if ( slot < 0 ) {
		if ( vkgas.freeSlots.empty() || created >= GAS_NEW_PER_FRAME || vkgas.usedBlocks >= VK_Gas_MaxBlocks() ) {
			vkgas.refused++;
			return -1;
		}
		created++;
		slot = vkgas.freeSlots.back();
		vkgas.freeSlots.pop_back();
		gasBlock_t &b = vkgas.slots[slot];
		b.used = true;
		vkgas.moverFaces[slot].clear();	// of the block that was here before
		b.level = level;
		b.coord[0] = c[0];
		b.coord[1] = c[1];
		b.coord[2] = c[2];
		b.born = vkgas.step;
		b.stats = 0;
		b.statStep = 0;
		b.settled = false;
		b.waited = 0.0f;
		b.numAreas = vkgas.world->BoundsInAreas( Gas_BlockBounds( level, c ), b.areas, 4 );
		vkgas.usedBlocks++;
		Gas_SetPage( Gas_PageIndex( level, c ), (uint32_t)slot + 1 );
		Gas_BuildWalls( slot, frame );
	}
	vkgas.slots[slot].wanted = vkgas.step;
	return slot;
}

/*
====================
Gas_ReadReports
====================
*/
static void Gas_ReadReports( void ) {
	const gasReadback_t *stats = NULL, *drift = NULL;	// the newest ones
	for ( const gasReadback_t &r : vkgas.readbacks ) {
		if ( r.busy && r.serial <= vkr.completedSerial ) {
			stats = r.hasStats && ( !stats || r.serial > stats->serial ) ? &r : stats;
			drift = r.hasSprites && ( !drift || r.serial > drift->serial ) ? &r : drift;
		}
	}
	if ( stats ) {
		const gasReadback_t &r = *stats;
		const uint32_t *data = (const uint32_t *)vkr.device->mapBuffer( r.buffer, nvrhi::CpuAccessMode::Read );
		if ( data ) {
			for ( int i = 0; i < vkgas.maxBlocks; i++ ) {
				gasBlock_t &b = vkgas.slots[i];
				if ( b.used && b.born <= r.step ) {	// else it is about the brick's last block
					b.stats = data[i];
					b.statStep = r.step;
				}
			}
			vkr.device->unmapBuffer( r.buffer );
		}
	}
	if ( drift ) {
		const gasReadback_t &r = *drift;
		const float *offsets = (const float *)vkr.device->mapBuffer( r.sprites, nvrhi::CpuAccessMode::Read );
		if ( offsets ) {
			VK_Gas_SetSpriteOffsets( offsets );
			vkr.device->unmapBuffer( r.sprites );
		}
	}
	for ( int i = 0; i < GAS_READBACKS; i++ ) {
		if ( vkgas.readbacks[i].busy && vkgas.readbacks[i].serial <= vkr.completedSerial ) {
			vkgas.readbacks[i].busy = false;
		}
	}
}

/*
====================
Gas_HoldsGas
====================
*/
static bool Gas_HoldsGas( const gasBlock_t &b ) {
	return ( ( b.stats >> 6 ) & 4095 ) > 10 || ( b.stats >> 18 ) > 6;
}

/*
====================
Gas_UpdateBlocks

	This step's blocks: around the puffs, and where gas flows to
====================
*/
static void Gas_UpdateBlocks( const vkGasFrame_t &frame ) {
	vkgas.step++;
	vkgas.refused = 0;
	for ( int l = 0; l < 2; l++ ) {
		const float size = VK_Gas_CellSize( l ) * VK_GAS_BLOCK;
		for ( int a = 0; a < 3; a++ ) {
			vkgas.windowMin[l][a] = (int)idMath::Floor( frame.viewOrigin[a] / size ) - ( a == 2 ? VK_GAS_WINDOW_Z : VK_GAS_WINDOW_XY ) / 2;
		}
	}
	Gas_ReadReports();
	std::vector<int> used;
	used.reserve( vkgas.usedBlocks );
	for ( int i = 0; i < vkgas.maxBlocks; i++ ) {
		if ( !vkgas.slots[i].used ) {
			continue;
		}
		if ( !Gas_InWindow( vkgas.slots[i].level, vkgas.slots[i].coord ) ) {
			Gas_FreeBlock( i );
		} else {
			used.push_back( i );
		}
	}

	// doors that moved, props that appeared or went away: the walls of the blocks they touch are worked out again
	std::vector<idBounds> dirty;
	std::unordered_map<int, vkGasMover_t> now;
	for ( const vkGasMover_t &m : frame.movers ) {
		auto old = vkgas.movers.find( m.id );
		if ( old == vkgas.movers.end() ) {
			dirty.push_back( m.bounds.Expand( 4.0f ) );
		} else if ( !Gas_SameMover( old->second, m ) ) {
			dirty.push_back( m.bounds.Expand( 4.0f ) );
			dirty.push_back( old->second.bounds.Expand( 4.0f ) );
		} else {
			now[m.id] = old->second;	// a slow drift adds up against the place the walls were made for
			continue;
		}
		now[m.id] = m;
	}
	for ( const auto &old : vkgas.movers ) {
		if ( now.find( old.first ) == now.end() ) {
			dirty.push_back( old.second.bounds.Expand( 4.0f ) );
		}
	}
	vkgas.movers.swap( now );
	if ( !dirty.empty() ) {
		for ( const int i : used ) {
			const idBounds b = Gas_BlockBounds( vkgas.slots[i].level, vkgas.slots[i].coord );
			for ( const idBounds &d : dirty ) {
				if ( d.IntersectsBounds( b ) ) {
					Gas_BuildWalls( i, frame );
					break;
				}
			}
		}
	}

	int created = 0;
	const int puffs = (int)frame.puffs.size();
	for ( int i = 0; i < puffs; i++ ) {
		const vkGasPuff_t &p = frame.puffs[i];
		const int l = frame.puffLevels[i];
		const float size = VK_Gas_CellSize( l ) * VK_GAS_BLOCK;
		int lo[3], hi[3], c[3];
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = (int)idMath::Floor( ( p.place[a] - p.place[3] ) / size );
			hi[a] = (int)idMath::Floor( ( p.place[a] + p.place[3] ) / size );
		}
		const bool draftOnly = p.density[3] <= 0.0f && p.heat[0] <= 0.0f;	// moves gas, makes none
		for ( c[2] = lo[2]; c[2] <= hi[2]; c[2]++ ) {
			for ( c[1] = lo[1]; c[1] <= hi[1]; c[1]++ ) {
				for ( c[0] = lo[0]; c[0] <= hi[0]; c[0]++ ) {
					if ( !draftOnly ) {
						Gas_WantBlock( l, c, created, frame );
					}
				}
			}
		}
	}
	for ( const int i : used ) {
		const gasBlock_t b = vkgas.slots[i];
		if ( !b.statStep || !Gas_HoldsGas( b ) ) {
			continue;
		}
		vkgas.slots[i].wanted = vkgas.step;
		for ( int s = 0; s < 6; s++ ) {
			if ( b.stats & ( 1u << s ) ) {
				int c[3] = { b.coord[0], b.coord[1], b.coord[2] };
				c[s >> 1] += ( s & 1 ) ? 1 : -1;
				Gas_WantBlock( b.level, c, created, frame );
			}
		}
	}
	for ( const int i : used ) {
		const gasBlock_t &b = vkgas.slots[i];
		// wanted by nobody for a while, and a report from after that says that it is empty
		if ( b.wanted + 6 < vkgas.step && b.statStep > b.wanted && !Gas_HoldsGas( b ) ) {
			Gas_FreeBlock( i );
		}
	}
}

/*
====================
Gas_InSight

	The view may reach the block, or will if it turns a little
====================
*/
static bool Gas_InSight( const gasBlock_t &b, const vkGasFrame_t &frame ) {
	// no area: inside a wall, or the level has none. All four: there may be more of them
	bool seen = b.numAreas == 0 || b.numAreas == 4;
	for ( int i = 0; i < b.numAreas && !seen; i++ ) {
		seen = b.areas[i] >= (int)frame.seenAreas.size() || frame.seenAreas[b.areas[i]];
	}
	if ( !seen ) {
		return false;
	}
	const idBounds bounds = Gas_BlockBounds( b.level, b.coord ).Expand( 48.0f );
	for ( int i = 0; i < 4; i++ ) {
		if ( bounds.PlaneSide( frame.frustum[i] ) == PLANESIDE_FRONT ) {
			return false;
		}
	}
	return true;
}

/*
====================
Gas_BuildLists

	The GPU's lists of blocks, puffs and changes
====================
*/
static void Gas_BuildLists( const vkGasFrame_t &frame ) {
	vkgas.gpuPuffs.assign( frame.puffs.begin(), frame.puffs.begin() + Min( (int)frame.puffs.size(), VK_GAS_MAX_PUFFS ) );
	vkgas.gpuBodies = frame.bodies;
	for ( gasBlock_t &b : vkgas.slots ) {
		b.puffFirst = b.puffCount = 0;
	}
	std::vector<std::pair<int, uint32_t>> pairs;	// slot, puff
	for ( int i = 0; i < (int)vkgas.gpuPuffs.size(); i++ ) {
		const vkGasPuff_t &p = vkgas.gpuPuffs[i];
		const int l = frame.puffLevels[i];
		const float size = VK_Gas_CellSize( l ) * VK_GAS_BLOCK;
		int lo[3], hi[3], c[3];
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = (int)idMath::Floor( ( p.place[a] - p.place[3] ) / size );
			hi[a] = (int)idMath::Floor( ( p.place[a] + p.place[3] ) / size );
		}
		for ( c[2] = lo[2]; c[2] <= hi[2]; c[2]++ ) {
			for ( c[1] = lo[1]; c[1] <= hi[1]; c[1]++ ) {
				for ( c[0] = lo[0]; c[0] <= hi[0]; c[0]++ ) {
					const int slot = Gas_FindBlock( l, c );
					if ( slot >= 0 && (int)pairs.size() < GAS_MAX_INDEXES ) {
						pairs.push_back( std::make_pair( slot, (uint32_t)i ) );
					}
				}
			}
		}
	}
	std::sort( pairs.begin(), pairs.end() );
	vkgas.gpuIndexes.resize( pairs.size() );
	for ( size_t i = 0; i < pairs.size(); i++ ) {
		gasBlock_t &b = vkgas.slots[pairs[i].first];
		if ( b.puffCount++ == 0 ) {
			b.puffFirst = (uint32_t)i;
		}
		vkgas.gpuIndexes[i] = pairs[i].second;
	}

	vkgas.gpuPages.clear();
	for ( uint32_t index : vkgas.changedPages ) {
		vkgas.gpuPages.push_back( index );
		vkgas.gpuPages.push_back( vkgas.pageTable[index] );
		vkgas.pageChanged[index] = 0;
	}
	vkgas.changedPages.clear();

	// both count steps, and those of the half rate are twice as long
	const int lightEvery = ( vkgas.quality == 0 ? 4 : 8 ) / ( vkgas.half ? 2 : 1 );
	const int hiddenRate = r_vkGasHiddenRate.GetInteger() / ( vkgas.half ? 2 : 1 );
	const float dt = frame.step;
	std::vector<gasGpuBlock_t> kept;
	vkgas.gpuBlocks.clear();
	for ( int i = 0; i < vkgas.maxBlocks; i++ ) {
		gasBlock_t &b = vkgas.slots[i];
		if ( !b.used ) {
			continue;
		}
		// Smoke that nobody sees still has to spread and thin out, or it would stand there differently from the smoke next to it
		// when the player looks. But it can do so in a few long steps. Whole groups of 4x4x4 blocks take them together, since the
		// pressure needs neighbors that move too
		float stepTime = dt;
		if ( hiddenRate > 1 && b.puffCount == 0 && b.born != vkgas.step && !Gas_InSight( b, frame ) ) {
			b.waited += dt;
			const uint32_t group = (uint32_t)( ( b.coord[0] >> 2 ) * 3 + ( b.coord[1] >> 2 ) * 5 + ( b.coord[2] >> 2 ) * 7 );
			if ( ( group + (uint32_t)vkgas.step ) % (uint32_t)hiddenRate != 0 ) {
				if ( !b.settled ) {
					// each step writes the other set of textures, so the last state has to go into both once
					gasGpuBlock_t g;
					memset( &g, 0, sizeof( g ) );
					g.slot = (uint32_t)i;
					g.flags = GAS_BLOCK_KEEP;
					kept.push_back( g );
					b.settled = true;
				}
				continue;
			}
			stepTime = Min( b.waited, 0.15f );
		}
		b.waited = 0.0f;
		b.settled = false;
		gasGpuBlock_t g;
		memset( &g, 0, sizeof( g ) );
		for ( int a = 0; a < 3; a++ ) {
			g.coord[a] = b.coord[a];
		}
		g.coord[3] = b.level;
		g.slot = (uint32_t)i;
		g.dt = stepTime;
		g.puffFirst = b.puffFirst;
		g.puffCount = b.puffCount;
		bool walls = b.hasWalls;
		for ( int s = 0; s < 6; s++ ) {
			int c[3] = { b.coord[0], b.coord[1], b.coord[2] };
			c[s >> 1] += ( s & 1 ) ? 1 : -1;
			const int n = Gas_FindBlock( b.level, c );
			g.neighbors[s] = n >= 0 ? (uint32_t)n : GAS_NONE;
			walls = walls || ( n >= 0 && vkgas.slots[n].hasWalls );
		}
		g.flags = ( walls ? GAS_BLOCK_WALLS : 0 ) | ( b.born == vkgas.step ? GAS_BLOCK_NEW | ( vkgas.half ? GAS_BLOCK_DARK : 0 ) : 0 )
			| ( b.born + 2 >= vkgas.step || ( ( i + vkgas.step ) % lightEvery ) == 0 ? GAS_BLOCK_LIGHT : 0 );
		const idBounds bounds = Gas_BlockBounds( b.level, b.coord );
		for ( int j = 0; j < (int)vkgas.gpuBodies.size(); j++ ) {
			const vkGasBody_t &body = vkgas.gpuBodies[j];
			bool touches = true;
			for ( int a = 0; a < 3; a++ ) {
				const float reach = body.extents[a] * VK_GAS_BODY_REACH;	// it stirs the gas around it too
				touches = touches && body.center[a] + reach > bounds[0][a] && body.center[a] - reach < bounds[1][a];
			}
			g.colliders |= touches ? 1u << j : 0;
		}
		vkgas.gpuBlocks.push_back( g );
	}
	vkgas.moving = (int)vkgas.gpuBlocks.size();
	vkgas.gpuBlocks.insert( vkgas.gpuBlocks.end(), kept.begin(), kept.end() );
}

/*
================================================================================================

	Passes

================================================================================================
*/

/*
====================
Gas_State
====================
*/
static void Gas_State( nvrhi::ICommandList *cmd, int pass ) {
	nvrhi::ComputeState state;
	state.pipeline = vkgas.passes[pass].pipeline;
	state.bindings = { vkgas.sets[pass] };
	if ( Gas_IsBindless( pass ) ) {
		state.bindings.push_back( VK_BindlessTable() );
	}
	cmd->setComputeState( state );
}

// the pass times and the log of slow moments list the simulation's steps too. The timers are taken on the main thread, the
// pass is recorded on any
enum { GASS_MOVE, GASS_PRESSURE, GASS_LIGHT, GASS_SHADE, GASS_EMBERS, GASS_COUNT };
static const char *const gasStepNames[GASS_COUNT] = { "  gas movement", "  gas pressure", "  gas light", "  gas bricks", "  gas embers" };
static int gasSpans[GASS_COUNT] = { -1, -1, -1, -1, -1 };

struct gasStepTimer_t {
	nvrhi::ICommandList *	list;
	int						span;
							gasStepTimer_t( nvrhi::ICommandList *cmd, int step ) : list( cmd ), span( gasSpans[step] ) {
		VK_Graph_BeginSpan( list, span );
	}
							~gasStepTimer_t() {
		VK_Graph_EndSpan( list, span );
	}
};

/*
====================
Gas_ShadeBlocks

	Makes the bricks that the picture reads go by share of the way to the newest state
====================
*/
static void Gas_ShadeBlocks( nvrhi::ICommandList *cmd, int pass, uint32_t blocks, float share ) {
	const float parms[4] = { share, 0.0f, 0.0f, 0.0f };
	Gas_State( cmd, pass );
	cmd->setPushConstants( parms, sizeof( parms ) );
	cmd->dispatch( blocks, 1, 1 );
}

/*
====================
Gas_SimulationPass
====================
*/
static void Gas_SimulationPass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkgas.params, &vkgas.frameParams, sizeof( vkgas.frameParams ) );
	const uint32_t blocks = (uint32_t)vkgas.moving, listed = (uint32_t)vkgas.gpuBlocks.size();
	if ( vkgas.catchUp > 0 ) {
		// before the lists of this step replace those of the last one
		const gasStepTimer_t timer( cmd, GASS_SHADE );
		Gas_ShadeBlocks( cmd, GASP_CATCH_UP, vkgas.catchUp, 1.0f );
	}
	if ( vkgas.part & GAS_MOVE ) {
		if ( vkgas.clearPages ) {
			cmd->clearBufferUInt( vkgas.pages, 0 );
			cmd->clearBufferUInt( vkgas.embers, 0 );
			cmd->clearBufferUInt( vkgas.spriteOffsets, 0 );
			vkgas.clearPages = false;
		}
		if ( !vkgas.gpuPages.empty() ) {
			const uint32_t total = (uint32_t)vkgas.gpuPages.size() / 2;
			const uint32_t most = (uint32_t)vkgas.maxBlocks * 4;
			for ( uint32_t first = 0; first < total; first += most ) {
				uint32_t count[4] = { Min( most, total - first ), 0, 0, 0 };
				cmd->writeBuffer( vkgas.pageChanges, &vkgas.gpuPages[first * 2], (size_t)count[0] * 8 );
				Gas_State( cmd, GASP_PAGES );
				cmd->setPushConstants( count, sizeof( count ) );
				cmd->dispatch( ( count[0] + 63 ) / 64, 1, 1 );
			}
		}
		for ( const auto &f : vkgas.gpuFaces ) {
			cmd->writeBuffer( vkgas.faces, f.second->data(), 512, (uint64_t)f.first * 512 );
		}
	}
	if ( vkgas.part != GAS_REST && listed > 0 ) {
		if ( !vkgas.gpuBodies.empty() ) {
			cmd->writeBuffer( vkgas.bodies, vkgas.gpuBodies.data(), vkgas.gpuBodies.size() * sizeof( vkGasBody_t ) );
		}
		if ( vkgas.part & GAS_MOVE ) {
			cmd->writeBuffer( vkgas.blockBuffer, vkgas.gpuBlocks.data(), listed * sizeof( gasGpuBlock_t ) );
			if ( !vkgas.gpuPuffs.empty() ) {
				cmd->writeBuffer( vkgas.puffs, vkgas.gpuPuffs.data(), vkgas.gpuPuffs.size() * sizeof( vkGasPuff_t ) );
			}
			if ( !vkgas.gpuIndexes.empty() ) {
				cmd->writeBuffer( vkgas.puffIndexes, vkgas.gpuIndexes.data(), vkgas.gpuIndexes.size() * 4 );
			}
			const gasStepTimer_t timer( cmd, GASS_MOVE );
			Gas_State( cmd, GASP_CLEAR );
			cmd->dispatch( blocks, 1, 1 );
			Gas_State( cmd, GASP_ADVECT );
			cmd->dispatch( listed, 1, 1 );
		}
		{
			const gasStepTimer_t timer( cmd, GASS_PRESSURE );
			if ( vkgas.part & GAS_MOVE ) {
				Gas_State( cmd, GASP_DIVERGENCE );
				cmd->dispatch( blocks, 1, 1 );
			}
			int solves = vkgas.quality < 2 ? r_vkGasSolves.GetInteger() : Min( r_vkGasSolves.GetInteger(), 3 );
			if ( vkgas.half ) {
				// the pressure is the dearest part: a third of it goes to the first frame, which makes both about equally long
				const int early = solves / 3;
				solves = ( vkgas.part & GAS_MOVE ) ? early : solves - early;
			}
			for ( int i = 0; i < solves; i++ ) {
				// the same bindings again: NVRHI only places a barrier when they change
				cmd->setTextureState( vkgas.pressure, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess );
				cmd->commitBarriers();
				Gas_State( cmd, GASP_PRESSURE );
				cmd->dispatch( blocks, 1, 1 );
			}
			if ( vkgas.part & GAS_SOLVE ) {
				Gas_State( cmd, GASP_PROJECT );
				cmd->dispatch( blocks, 1, 1 );
			}
		}
		if ( vkgas.part & GAS_SOLVE ) {
			if ( vkgas.sets[GASP_LIGHT] ) {
				const gasStepTimer_t timer( cmd, GASS_LIGHT );
				Gas_State( cmd, GASP_LIGHT );
				cmd->dispatch( blocks, 1, 1 );
			}
			const gasStepTimer_t timer( cmd, GASS_SHADE );
			Gas_ShadeBlocks( cmd, GASP_SHADE, blocks, vkgas.half ? 0.5f : 1.0f );
		}
		if ( !vkgas.gpuSprites.empty() ) {
			uint32_t count[4] = { (uint32_t)vkgas.gpuSprites.size(), 0, 0, 0 };
			cmd->writeBuffer( vkgas.sprites, vkgas.gpuSprites.data(), vkgas.gpuSprites.size() * sizeof( vkGasSprite_t ) );
			Gas_State( cmd, GASP_SPRITES );
			cmd->setPushConstants( count, sizeof( count ) );
			cmd->dispatch( ( count[0] + 63 ) / 64, 1, 1 );
		}
		if ( vkgas.readback >= 0 ) {
			const gasReadback_t &r = vkgas.readbacks[vkgas.readback];
			if ( r.hasSprites ) {
				cmd->copyBuffer( r.sprites, 0, vkgas.spriteOffsets, 0, VK_GAS_MAX_SPRITES * 16 );
			}
			if ( r.hasStats ) {
				cmd->copyBuffer( r.buffer, 0, vkgas.stats, 0, (uint64_t)vkgas.maxBlocks * 4 );
			}
		}
	}
	if ( vkgas.sets[GASP_EMBERS] ) {
		const gasStepTimer_t timer( cmd, GASS_EMBERS );
		if ( !vkgas.gpuEmbers.empty() ) {
			const uint32_t first = (uint32_t)vkgas.emberFirst, count = (uint32_t)vkgas.gpuEmbers.size();
			const uint32_t head = Min( count, (uint32_t)GAS_EMBERS - first );
			cmd->writeBuffer( vkgas.embers, vkgas.gpuEmbers.data(), head * sizeof( vkGasEmber_t ), first * sizeof( vkGasEmber_t ) );
			if ( head < count ) {
				cmd->writeBuffer( vkgas.embers, &vkgas.gpuEmbers[head], ( count - head ) * sizeof( vkGasEmber_t ), 0 );
			}
		}
		Gas_State( cmd, GASP_EMBERS );
		cmd->setPushConstants( &vkgas.emberParms, sizeof( vkgas.emberParms ) );
		cmd->dispatch( GAS_EMBERS / 64, 1, 1 );
	}
}

/*
====================
Gas_PicturePass
====================
*/
static void Gas_PicturePass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkgas.tiles, vkgas.gpuTiles.data(), vkgas.gpuTiles.size() * sizeof( float ) );
	Gas_State( cmd, GASP_MARCH );
	cmd->dispatch( ( vkgas.frameParams.size[2] + 7 ) / 8, ( vkgas.frameParams.size[3] + 7 ) / 8, 1 );
}

/*
====================
Gas_ShadowPass
====================
*/
static void Gas_ShadowPass( nvrhi::ICommandList *cmd, void * ) {
	Gas_State( cmd, GASP_SHADOW );
	cmd->setPushConstants( &vkgas.shadowParms, sizeof( vkgas.shadowParms ) );
	cmd->dispatch( ( ( vkgas.frameParams.size[0] + 1 ) / 2 + 7 ) / 8, ( ( vkgas.frameParams.size[1] + 1 ) / 2 + 7 ) / 8, 1 );
}

/*
================================================================================================

	The view

================================================================================================
*/

/*
====================
Gas_UpdateQuality

	Over budget: a step cheaper; well below it for three seconds: a step back
====================
*/
static void Gas_UpdateQuality( void ) {
	int quality = vkGasQuality.load();
	if ( r_vkGasQuality.GetInteger() >= 0 ) {
		vkGasQuality.store( r_vkGasQuality.GetInteger() );
		return;
	}
	const float budget = r_vkGasBudgetMs.GetFloat();
	if ( budget <= 0.0f || VK_Graph_ResolutionHeld() ) {
		vkGasQuality.store( 0 );	// a benchmark compares equal work
		return;
	}
	const float ms = VK_Graph_GasMs();
	vkgas.averageMs += ( ms - vkgas.averageMs ) * 0.1f;
	vkgas.qualityFrames++;
	if ( vkgas.averageMs > budget && quality < VK_GAS_QUALITIES - 1 && vkgas.qualityFrames > 20 ) {
		quality++;
		vkgas.qualityFrames = 0;
	} else if ( vkgas.averageMs > budget * 0.55f ) {
		vkgas.qualityFrames = Min( vkgas.qualityFrames, 21 );
	} else if ( quality > 0 && vkgas.qualityFrames > 180 ) {
		quality--;
		vkgas.qualityFrames = 0;
	}
	vkGasQuality.store( quality );
}

/*
====================
Gas_BuildTiles

	The distance range of the blocks in every 16x16 pixel tile, and the box of all smoke; false when none is in view
====================
*/
static bool Gas_BuildTiles( const viewDef_t *view, int width, int height ) {
	float m[16];
	VK_ViewProjection( view, m );
	const int tilesX = ( width + 15 ) / 16, tilesY = ( height + 15 ) / 16;
	vkgas.gpuTiles.resize( (size_t)tilesX * tilesY * 2 );
	for ( size_t i = 0; i < vkgas.gpuTiles.size(); i += 2 ) {
		vkgas.gpuTiles[i] = 1e9f;
		vkgas.gpuTiles[i + 1] = 0.0f;
	}
	idBounds smoke;
	smoke.Clear();
	bool any = false;
	vkgas.haze = false;
	for ( const gasBlock_t &b : vkgas.slots ) {
		if ( !b.used || ( b.statStep && !Gas_HoldsGas( b ) && b.puffCount == 0 ) ) {
			continue;
		}
		const idBounds bounds = Gas_BlockBounds( b.level, b.coord ).Expand( 1.0f );
		if ( ( b.stats >> 18 ) > 6 ) {
			smoke.AddBounds( bounds );
		}
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, w0 = 1e9f, w1 = -1e9f;
		for ( int i = 0; i < 8; i++ ) {
			const idVec3 p( bounds[i & 1][0], bounds[( i >> 1 ) & 1][1], bounds[i >> 2][2] );
			const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
			w0 = Min( w0, w );
			w1 = Max( w1, w );
			if ( w > 0.01f ) {
				const float x = ( ( m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12] ) / w * 0.5f + 0.5f ) * width;
				const float y = ( 0.5f - ( m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13] ) / w * 0.5f ) * height;
				x0 = Min( x0, x );
				x1 = Max( x1, x );
				y0 = Min( y0, y );
				y1 = Max( y1, y );
			}
		}
		if ( w1 <= 0.01f ) {
			continue;
		}
		if ( w0 <= 1.0f ) {		// reaches past the eye: its corners say nothing about where it is on screen
			x0 = y0 = 0.0f;
			x1 = (float)width;
			y1 = (float)height;
			w0 = 1.0f;
		}
		if ( x1 < 0.0f || y1 < 0.0f || x0 >= width || y0 >= height ) {
			continue;
		}
		any = true;
		vkgas.haze = vkgas.haze || ( ( b.stats >> 6 ) & 4095 ) > 40;
		const int tx0 = (int)Max( x0 / 16.0f, 0.0f ), ty0 = (int)Max( y0 / 16.0f, 0.0f );
		const int tx1 = (int)Min( x1 / 16.0f, tilesX - 1.0f ), ty1 = (int)Min( y1 / 16.0f, tilesY - 1.0f );
		for ( int y = ty0; y <= ty1; y++ ) {
			float *t = &vkgas.gpuTiles[( (size_t)y * tilesX + tx0 ) * 2];
			for ( int x = tx0; x <= tx1; x++, t += 2 ) {
				t[0] = Min( t[0], w0 );
				t[1] = Max( t[1], w1 );
			}
		}
	}
	for ( int a = 0; a < 3; a++ ) {
		vkgas.shadowParms.mins[a] = smoke[0][a];
		vkgas.shadowParms.maxs[a] = smoke[1][a];
	}
	vkgas.drawShadow = !smoke.IsCleared();
	return any;
}

/*
====================
Gas_Set
====================
*/
static nvrhi::BindingSetHandle Gas_Set( int pass, nvrhi::rt::IAccelStruct *tlas ) {
	nvrhi::BindingSetDesc desc;
	Gas_Fill( pass, desc, tlas );
	for ( const nvrhi::BindingSetItem &item : desc.bindings ) {
		if ( !item.resourceHandle && item.type != nvrhi::ResourceType::PushConstants ) {
			return nullptr;		// a part of the lighting that is switched off
		}
	}
	return vkr.device->createBindingSet( desc, vkgas.passes[pass].layout );
}

/*
====================
VK_Gas_AddPasses
====================
*/
void VK_Gas_AddPasses( const viewDef_t *view ) {
	if ( !VK_Backend_IsHistoryView() ) {
		return;
	}
	vkgas.active = false;
	if ( !vkgas.initialized || !vkGasReady.load() ) {
		return;
	}
	const vkGasFrame_t *frame = VK_Gas_Frame( backEnd.frameCount );
	bool tlasReal = false;
	nvrhi::rt::IAccelStruct *tlas = VK_Lighting_FrameTlas( &tlasReal );
	if ( !frame ) {
		if ( vkgas.maxBlocks && !VK_Gas_Wanted() ) {
			Gas_FreeResources();
		}
		return;
	}
	if ( !tlas || !VK_Lighting_LitImage() || !Gas_EnsureResources() ) {
		return;
	}
	Gas_UpdateQuality();
	vkgas.quality = vkGasQuality.load();
	if ( vkgas.level != frame->level ) {
		vkgas.level = frame->level;
		Gas_Reset();
	}
	const bool secondEye = VK_Backend_IsSecondEye();	// sees the gas that the first one has moved
	vkgas.part = GAS_REST;
	vkgas.catchUp = 0;
	vkgas.world = view->renderWorld;
	if ( secondEye ) {
		// the first one has done this frame's part
	} else if ( frame->step > 0.0f ) {
		vkgas.half = frame->spread;
		vkgas.gpuFaces.clear();
		vkgas.gpuPages.clear();
		Gas_UpdateBlocks( *frame );
		Gas_BuildLists( *frame );
		if ( vkgas.usedBlocks > 0 || !vkgas.gpuPages.empty() || vkgas.clearPages ) {
			vkgas.part = vkgas.half ? GAS_MOVE : GAS_WHOLE;
			vkgas.catchUp = vkgas.half ? vkgas.lagging : 0;
		}
		vkgas.lagging = 0;
		// a first half that was never solved, because a frame was left out, is simply lost: velocity[current] is still whole
		vkgas.unsolved = vkgas.part == GAS_MOVE && !vkgas.gpuBlocks.empty();
	} else if ( vkgas.unsolved ) {
		// the lists of blocks and puffs stay those of the first half
		vkgas.part = GAS_SOLVE;
		vkgas.unsolved = false;
		vkgas.gpuBodies = frame->bodies;
	}

	int width, height;
	VK_Lighting_RenderSize( &width, &height );
	const bool visible = vkgas.usedBlocks > 0 && Gas_BuildTiles( view, width, height );
	vkgas.marchScale = vkgas.quality >= 4 ? 2 : 1;
	float fog[4];
	const bool haveGrid = VK_GI_Fog( fog ) || VK_GI_Active();

	gasParams_t &c = vkgas.frameParams;
	memset( &c, 0, sizeof( c ) );
	for ( int l = 0; l < 2; l++ ) {
		for ( int a = 0; a < 3; a++ ) {
			c.windowMin[l][a] = vkgas.windowMin[l][a];
		}
		c.cell[l] = VK_Gas_CellSize( l );
	}
	c.cell[2] = Min( frame->dt, 1.0f / 30.0f );
	c.cell[3] = fmodf( frame->time, 1000.0f );
	c.counts[0] = (uint32_t)vkgas.usedBlocks;
	c.counts[1] = (uint32_t)vkgas.gpuBodies.size();
	c.counts[2] = (uint32_t)vkr.frameSerial;
	c.counts[3] = ( haveGrid ? GASF_LIGHTS : 0 ) | ( VK_GI_VolumesValid() ? GASF_VOLUMES : 0 );
	c.sim[0] = r_vkGasBuoyancy.GetFloat();
	c.sim[1] = r_vkGasTurbulence.GetFloat();
	c.sim[2] = 0.45f;
	c.sim[3] = 0.7f;
	c.look[0] = r_vkGasDensity.GetFloat();
	// the original flame pictures bring the detail, the volume the body and the glow between them
	c.look[1] = r_vkGasFire.GetFloat() * ( 1.0f - 0.6f * r_vkGasSprites.GetFloat() );
	c.look[2] = r_vkGasHaze.GetFloat() * 0.35f;
	c.look[3] = VK_GI_ParticleLightMin();
	// from quality step 3 on the distant smoke is part of the fog grid, when there is one
	const bool farFog = vkgas.quality >= 3 && VK_GI_Fog( fog );
	c.march[0] = vkgas.quality >= 3 ? 1.6f : 1.0f;
	c.march[1] = farFog ? 700.0f : 1e6f;
	c.march[2] = 160.0f;
	c.march[3] = (float)vkgas.marchScale;
	c.size[0] = (uint32_t)width;
	c.size[1] = (uint32_t)height;
	c.size[2] = (uint32_t)( ( width + vkgas.marchScale - 1 ) / vkgas.marchScale );
	c.size[3] = (uint32_t)( ( height + vkgas.marchScale - 1 ) / vkgas.marchScale );
	const int layers = vkgas.maxBlocks / ( GAS_ROW * GAS_ROW );
	c.atlas[0] = c.atlas[1] = 1.0f / ( GAS_ROW * 8 );
	c.atlas[2] = 1.0f / ( layers * 8 );
	c.atlas[3] = 1.0f / ( GAS_ROW * 10 );
	c.atlas2[0] = 1.0f / ( layers * 10 );
	c.atlas2[3] = vkgas.quality < 2 ? 3.0f : 2.0f;

	// embers
	if ( secondEye ) {
		vkgas.gpuEmbers.clear();
	} else {
		vkgas.gpuEmbers = frame->embers;
	}
	vkgas.emberFirst = vkgas.emberNext;
	if ( !vkgas.gpuEmbers.empty() ) {
		vkgas.emberNext = ( vkgas.emberNext + (int)vkgas.gpuEmbers.size() ) % GAS_EMBERS;
		vkgas.emberTime = frame->time + 4.0f;
	}
	const bool embers = frame->time < vkgas.emberTime && frame->time > vkgas.emberTime - 5.0f && !vkgas.clearPages;
	const idMat3 &axis = view->renderView.viewaxis;
	gasEmberParms_t &e = vkgas.emberParms;
	memset( &e, 0, sizeof( e ) );
	for ( int a = 0; a < 3; a++ ) {
		e.right[a] = -axis[1][a];
		e.up[a] = axis[2][a];
		e.camera[a] = view->renderView.vieworg[a];
	}
	e.camera[3] = 1.0f / Max( view->projectionMatrix[0] * width, 1.0f );	// half a pixel at distance 1
	e.parms[0] = secondEye ? 0.0f : Min( frame->dt, 0.05f );
	e.parms[1] = 0.4f;		// the glow around it included
	e.parms[2] = 0.03f;

	for ( int p = 0; p < GASP_COUNT; p++ ) {
		vkgas.sets[p] = nullptr;
	}
	for ( int p = GASP_PAGES; p <= GASP_CATCH_UP; p++ ) {
		const bool runs = p == GASP_CATCH_UP ? vkgas.catchUp > 0 : p == GASP_PRESSURE ? vkgas.part != GAS_REST
			: ( vkgas.part & ( p < GASP_PRESSURE ? GAS_MOVE : GAS_SOLVE ) ) != 0;
		if ( !runs || ( p == GASP_LIGHT && !haveGrid ) ) {
			continue;
		}
		vkgas.sets[p] = Gas_Set( p, tlas );
		if ( !vkgas.sets[p] && p != GASP_LIGHT ) {
			vkgas.part = GAS_REST;
			vkgas.unsolved = false;
			return;
		}
	}
	const bool stepping = vkgas.part != GAS_REST && !vkgas.gpuBlocks.empty();
	const bool solving = stepping && ( vkgas.part & GAS_SOLVE );
	vkgas.gpuSprites.clear();
	if ( stepping && frame->dt > 0.0f && !frame->sprites.empty() ) {
		vkgas.sets[GASP_SPRITES] = Gas_Set( GASP_SPRITES, NULL );
		if ( vkgas.sets[GASP_SPRITES] ) {
			vkgas.gpuSprites = frame->sprites;
		}
	}
	if ( embers ) {
		vkgas.sets[GASP_EMBERS] = Gas_Set( GASP_EMBERS, NULL );
	}
	if ( visible ) {
		vkgas.sets[GASP_MARCH] = Gas_Set( GASP_MARCH, NULL );
		vkgas.drawShadow = vkgas.drawShadow && r_vkGasShadows.GetBool() && vkgas.quality < 2 && haveGrid;
		if ( vkgas.drawShadow ) {
			vkgas.sets[GASP_SHADOW] = Gas_Set( GASP_SHADOW, tlas );
			vkgas.drawShadow = vkgas.sets[GASP_SHADOW] != nullptr;
		}
	}

	vkgas.readback = -1;
	if ( solving || !vkgas.gpuSprites.empty() ) {
		for ( int i = 0; i < GAS_READBACKS; i++ ) {
			if ( !vkgas.readbacks[i].busy ) {
				vkgas.readback = i;
				vkgas.readbacks[i].busy = true;
				vkgas.readbacks[i].serial = vkr.frameSerial;
				vkgas.readbacks[i].step = vkgas.step;
				vkgas.readbacks[i].hasStats = solving;
				vkgas.readbacks[i].hasSprites = !vkgas.gpuSprites.empty();
				break;
			}
		}
	}
	if ( vkgas.part != GAS_REST || embers || visible ) {
		for ( int i = 0; i < GASS_COUNT; i++ ) {
			bool runs = false;
			switch ( i ) {
				case GASS_MOVE:		runs = stepping && ( vkgas.part & GAS_MOVE ); break;
				case GASS_PRESSURE:	runs = stepping; break;
				case GASS_LIGHT:	runs = solving && vkgas.sets[GASP_LIGHT]; break;
				case GASS_SHADE:	runs = solving || vkgas.catchUp > 0; break;
				case GASS_EMBERS:	runs = embers; break;
			}
			gasSpans[i] = runs ? VK_Graph_TakeDetailSpan( gasStepNames[i] ) : -1;
		}
		VK_Graph_AddPass( "gas simulation", VKQ_GRAPHICS, Gas_SimulationPass, NULL );
	}
	if ( vkgas.sets[GASP_MARCH] ) {
		VK_Graph_AddPass( "gas picture", VKQ_GRAPHICS, Gas_PicturePass, NULL );
		if ( vkgas.drawShadow ) {
			VK_Graph_AddPass( "gas shadow", VKQ_GRAPHICS, Gas_ShadowPass, NULL );
		}
		vkgas.active = true;
		vkgas.activeSerial = vkr.frameSerial;
	}
	if ( solving ) {
		vkgas.current ^= 1;		// the sets above were made for the old one
		vkgas.lagging = vkgas.half ? vkgas.moving : 0;
	}
	if ( !embers ) {
		vkgas.gpuEmbers.clear();
	}
	if ( r_vkShowGas.GetInteger() > 0 && ( vkr.frameSerial % r_vkShowGas.GetInteger() ) == 0 ) {
		int holding = 0, fine = 0;
		uint32_t maxDensity = 0, maxHeat = 0;
		idBounds box;
		box.Clear();
		for ( const gasBlock_t &b : vkgas.slots ) {
			if ( b.used ) {
				if ( Gas_HoldsGas( b ) ) {
					holding++;
					box.AddBounds( Gas_BlockBounds( b.level, b.coord ) );
				}
				fine += b.level;
				maxDensity = Max( maxDensity, b.stats >> 18 );
				maxHeat = Max( maxHeat, ( b.stats >> 6 ) & 4095 );
			}
		}
		common->Printf( "gas: %.3f s, step %.3f (part %d), %d blocks (%d fine, %d with gas), %d moved, %d refused, %d puffs, %d movers, %d bodies, player at %.0f, %d new embers, quality %d, %.2f ms, thickest %.4f, hottest %.2f, in (%s)\n",
			frame->time, frame->step, vkgas.part, vkgas.usedBlocks, fine, holding, vkgas.moving, vkgas.refused, (int)frame->puffs.size(), (int)frame->movers.size(), (int)frame->bodies.size(), frame->playerSpeed,
			(int)frame->embers.size(), vkgas.quality, vkgas.averageMs, maxDensity / 65536.0f, maxHeat / 1024.0f, box.IsCleared() ? "-" : va( "%s) - (%s", box[0].ToString( 0 ), box[1].ToString( 0 ) ) );
	}
}

/*
================================================================================================

	Drawing (frame list)

================================================================================================
*/

/*
====================
VK_Gas_Visible
====================
*/
bool VK_Gas_Visible( void ) {
	return vkgas.active && vkgas.activeSerial == vkr.frameSerial && VK_Backend_IsHistoryView();
}

/*
====================
VK_Gas_Composite

	Over the lit scene, before the translucent surfaces
====================
*/
void VK_Gas_Composite( nvrhi::ICommandList *cmd ) {
	if ( !VK_Gas_Visible() || !VK_Lighting_LitImage() || !vkr.backFramebuffer ) {
		return;
	}
	int rect[4];
	float minX, minY;
	VK_Backend_SceneViewport( &minX, &minY );
	int width, height;
	VK_Lighting_RenderSize( &width, &height );
	if ( VK_Post_Active() ) {
		VK_Post_SceneRect( rect );
	} else {
		rect[0] = (int)minX;
		rect[1] = (int)minY;
		rect[2] = width;
		rect[3] = height;
	}
	vkgas.haze = vkgas.haze && r_vkGasHaze.GetFloat() > 0.0f;
	if ( vkgas.haze ) {
		const nvrhi::TextureDesc &src = vkr.backColor->getDesc();
		if ( !vkgas.sceneCopy || vkgas.sceneCopy->getDesc().width != src.width || vkgas.sceneCopy->getDesc().height != src.height
			|| vkgas.sceneCopy->getDesc().format != src.format ) {
			nvrhi::TextureDesc d;
			d.width = src.width;
			d.height = src.height;
			d.format = src.format;
			d.debugName = "scene behind the heat";
			d.initialState = nvrhi::ResourceStates::ShaderResource;
			d.keepInitialState = true;
			vkgas.sceneCopy = vkr.device->createTexture( d );
			vkgas.haze = vkgas.sceneCopy != nullptr;
		}
	}
	if ( vkgas.haze ) {
		nvrhi::TextureSlice slice;
		slice.x = rect[0];
		slice.y = rect[1];
		slice.width = rect[2];
		slice.height = rect[3];
		cmd->copyTexture( vkgas.sceneCopy, slice, vkr.backColor, slice );
	}
	if ( !vkgas.compositePipeline || vkgas.compositeFor != vkr.backFramebuffer.Get() ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.VS = vkgas.compositeVS;
		desc.PS = vkgas.compositePS;
		desc.primType = nvrhi::PrimitiveType::TriangleList;
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone();
		nvrhi::BlendState::RenderTarget &blend = desc.renderState.blendState.targets[0];
		blend.setBlendEnable( true ).setSrcBlend( nvrhi::BlendFactor::One ).setDestBlend( nvrhi::BlendFactor::SrcAlpha );
		blend.setSrcBlendAlpha( nvrhi::BlendFactor::Zero ).setDestBlendAlpha( nvrhi::BlendFactor::One );
		desc.bindingLayouts = { vkgas.compositeLayout };
		vkgas.compositePipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
		vkgas.compositeFor = vkr.backFramebuffer.Get();
	}
	nvrhi::BindingSetDesc items;
	Gas_CompositeItems( items );
	nvrhi::BindingSetHandle set = vkr.device->createBindingSet( items, vkgas.compositeLayout );
	if ( !vkgas.compositePipeline || !set ) {
		return;
	}
	nvrhi::GraphicsState state;
	state.pipeline = vkgas.compositePipeline;
	state.framebuffer = vkr.backFramebuffer;
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.width, (float)vkr.height ) );
	state.bindings = { set };
	cmd->setGraphicsState( state );
	gasCompositeParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	for ( int i = 0; i < 4; i++ ) {
		parms.viewport[i] = rect[i];
		parms.size[i] = (int32_t)vkgas.frameParams.size[i];
	}
	parms.options[0] = vkgas.marchScale;
	parms.options[1] = vkgas.haze;
	parms.options[2] = vkgas.drawShadow;
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
}

/*
====================
VK_Gas_SpriteParms

	What a translucent surface behind the smoke needs to be dimmed by it (stage.frag): bindless slot + 1, corner of the
	scene in the framebuffer, pixels per ray; false when there is no smoke in view
====================
*/
bool VK_Gas_SpriteParms( float parms[4] ) {
	if ( !VK_Gas_Visible() ) {
		return false;
	}
	const int slot = VK_GLEmu_ExternalSlot( 2, vkgas.extra );
	if ( slot < 0 ) {
		return false;
	}
	float minX, minY;
	VK_Backend_SceneViewport( &minX, &minY );
	parms[0] = slot + 1.0f;
	parms[1] = minX;
	parms[2] = minY;
	parms[3] = (float)vkgas.marchScale;
	return true;
}

/*
====================
VK_Gas_DrawEmbers
====================
*/
void VK_Gas_DrawEmbers( void ) {
	if ( vkgas.initialized && vkgas.sets[GASP_EMBERS] && VK_Backend_IsHistoryView() ) {
		VK_Backend_DrawGlowQuads( vkgas.emberVertexes, vkgas.emberIndexes, GAS_EMBERS * 6, VK_GlowCapsule(), r_vkFireEmberBrightness.GetFloat() );
	}
}

/*
====================
VK_Gas_FogItems

	fog_inject.comp: distant smoke as a part of the fog; what it reads is the frame before's
====================
*/
void VK_Gas_FogItems( nvrhi::BindingSetDesc &d ) {
	const bool have = vkgas.maxBlocks > 0;
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 40, have ? vkgas.params : vkgas.noParams ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 42, have ? vkgas.pages : vkgas.noPages ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 53, have ? vkgas.shaded : vkgas.noShaded ) );
	d.addItem( nvrhi::BindingSetItem::Texture_SRV( 54, have ? vkgas.heat : vkgas.noHeat ) );
}

/*
====================
VK_Gas_FogKey
====================
*/
const void *VK_Gas_FogKey( void ) {
	return vkgas.maxBlocks > 0 ? vkgas.shaded.Get() : vkgas.noShaded.Get();
}
