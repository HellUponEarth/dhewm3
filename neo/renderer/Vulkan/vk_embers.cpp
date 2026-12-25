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


// Code Modification - Vulkan Renderer Particles //////////////////////////////////////////////////////
//
// Embers of burning bodies (r_vkEmbers). When a monster burns away (idAI::Event_Burn sets
// shaderParms[SHADERPARM_TIME_OF_DEATH] to the time the burn started and its burn skin dissolves it), glowing
// embers rise from its body for r_vkEmberBurnTime seconds and live r_vkEmberLife seconds each.
//
// Like the particle collisions the embers are stateless: ember k of a body was born at a time that only
// depends on k and the burn's age, and it starts on a random point of the body's current triangles (picked
// on the CPU from the skinned mesh the frame draws, a hash of the entity and k; each ember is born once). The
// compute pass (ember_sim.comp) does the rest on the GPU: the rise, drift and swirl, the cooling from yellow
// to dark red, the flicker and a small capsule shaped streak along its motion, written as idDrawVert quads that
// the main view draws additively after its shader passes. The HDR target lets them reach the bloom. Each
// burning body also gives off a flickering orange light (VK_Embers_Lights, ray traced shadows) for its embers,
// since thousands of single lights would cost far more than they add.
//
// Cost: CPU a few hundred random triangle picks per burning body per frame; GPU one thread per ember (at most
// r_vkEmberMax) and an additive draw of their quads, only while something burns.

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>
#include <algorithm>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "framework/GameProfile.h"	// Code Modification - Quake 4 Vulkan

idCVar r_vkEmbers( "r_vkEmbers", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "GPU embers rise from burning bodies" );
// Code Modification - Quake 4 Vulkan: Quake 4 has its own death effects and sets SHADERPARM_TIME_OF_DEATH on
// its dying monsters too, so each of them burst into Doom 3's embers. Its own switch, because an existing
// Quake 4 config already has r_vkEmbers 1 archived.
static idCVar r_vkQuake4Embers( "r_vkQuake4Embers", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"allow r_vkEmbers in Quake 4 too" );

static bool VK_Embers_Enabled( void ) {
	return r_vkEmbers.GetBool() && ( r_vkQuake4Embers.GetBool() || !Com_IsQuake4() );
}
// End of Code Modification - Quake 4 Vulkan
// Code Modification - Vulkan Renderer Particles: several thousand small embers per body (user, 2026-12-19)
// Code Modification - Vulkan Renderer Ember Look: about 4,000 bright red capsule embers per burning body (user,
// 2026-12-21, reference: a dense cloud of small glowing streaks drifting up). New name so an archived 3000
// doesn't keep the old amount.
idCVar r_vkEmberCount( "r_vkEmberParticles", "4000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"embers a burning body gives off over its burn (all alive at once when r_vkEmberLifetime >= r_vkEmberBurnTime)", 0, 16384 );
// End of Code Modification - Vulkan Renderer Ember Look
idCVar r_vkEmberMax( "r_vkEmberMax", "32768", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "most embers per frame", 0, 262144 );
idCVar r_vkEmberBurnTime( "r_vkEmberBurnTime", "3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"seconds after a body starts to burn that it gives off embers" );
// Code Modification - Vulkan Renderer Ember Look: longer lives so the cloud rises higher above the body (user,
// 2026-12-21: "the embers' lifetime needs to be longer"). New name so an archived value doesn't keep the old one.
idCVar r_vkEmberLife( "r_vkEmberLifetime", "5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "seconds an ember glows" );
// End of Code Modification - Vulkan Renderer Ember Look
idCVar r_vkEmberRise( "r_vkEmberRise", "48", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "rising speed of an ember (units per second)" );
// Code Modification - Vulkan Renderer Ember Glow: wider scatter, so the embers don't merge into one clipped
// glowing area around the body (seen in game); new name so an archived 18 doesn't stay
idCVar r_vkEmberDrift( "r_vkEmberScatter", "32", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "sideways scatter speed of an ember (units per second)" );
// Code Modification - Ember Swirl: how much each ember's path bends and curls as it rises (user, 2026-12-21:
// embers should bend and swirl in the air). 0 = straight paths, as before.
// Code Modification - Ember Smoulder: embers from kept corpses (entity shaderParm 9, set by the game's g_keepCorpses)
static const int SHADERPARM_SMOULDER_TIME = 9;	// game: AI_events.cpp
idCVar r_vkEmberSmoulder( "r_vkEmberSmoulder", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"embers also rise from a smouldering corpse the game keeps (entity shaderParm 9 = smoulder start time, md5 bodies only)" );
// End of Code Modification - Ember Smoulder
idCVar r_vkEmberSwirl( "r_vkEmberSwirl", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much an ember's path bends and curls as it rises (0 = straight)", 0.0f, 4.0f );
// End of Code Modification - Ember Swirl
// End of Code Modification - Vulkan Renderer Ember Glow
// Code Modification - Vulkan Renderer Ember Look: smaller embers (user, 2026-12-21: "still need to be
// smaller"). New name so an archived 0.3 doesn't keep the old size.
idCVar r_vkEmberSize( "r_vkEmberWidth", "0.15", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "half width of an ember (units)" );
// End of Code Modification - Vulkan Renderer Ember Look
// Code Modification - Vulkan Renderer Ember Look: a slightly longer capsule, like the reference's streaks
// Code Modification - Vulkan Renderer Ember Glow: round glowing dots like the glow reference, with only a
// short trail (new name, an archived 0.08 would keep the long streaks)
idCVar r_vkEmberStreak( "r_vkEmberTrail", "0.025", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"length of an ember's streak, in seconds of its travel" );
// End of Code Modification - Vulkan Renderer Ember Glow
// End of Code Modification - Vulkan Renderer Ember Look
// Code Modification - Vulkan Renderer Embers Visibility: the first light (1.5, 220 units) turned a whole room
// orange within three seconds. New names so the archived old values don't keep the old strength.
// (r_vkEmberGlow 0.8 / r_vkEmberGlowRadius 160 were replaced by r_vkEmberLightIntensity / r_vkEmberLightRadius)
// End of Code Modification - Vulkan Renderer Embers Visibility
// Code Modification - Vulkan Renderer Ember Look: the user wants the embers' light "really bright" and red
// (2026-12-21). The light is stronger and wider, the embers themselves three times as bright so they all
// bloom. New names so archived older values don't keep the old strength. Still one light per body, so the
// cost doesn't change with the ember count.
// (In game 3 flooded the room around a burning imp red, mean wall colour 132, 42, 16 against 13, 13, 12 unlit:
// 1.5 under a new name, so an archived 3 doesn't stay.)
idCVar r_vkEmberLightIntensity( "r_vkEmberLightLevel", "1.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the red light a burning body's embers give off (0 = none)" );
idCVar r_vkEmberLightRadius( "r_vkEmberLightRadius", "256", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "radius of that light (units)" );
// End of Code Modification - Vulkan Renderer Ember Look
// End of Code Modification - Vulkan Renderer Particles
// Code Modification - Vulkan Renderer Ember Look: brighter emissive embers (was r_vkEmberBrightness 3)
idCVar r_vkEmberBrightness( "r_vkEmberIntensity", "9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"ember brightness (above 1 they reach the bloom)" );
// End of Code Modification - Vulkan Renderer Ember Look

// GPU records, mirrored in ember_sim.comp
typedef struct {
	float		spawn[4];	// world position at birth, age (seconds)
	uint32_t	info[4];	// seed, unused
} vkEmberRecord_t;

typedef struct {
	float		right[4];	// camera right, life
	float		up[4];		// camera up, rise speed
	float		params[4];	// half width, view time, streak seconds, drift speed
	float		camera[4];	// camera position
	uint32_t	counts[4];	// embers
} vkEmberConstants_t;

static struct {
	bool							initialized;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::BufferHandle				constants;
	nvrhi::BufferHandle				records, vertexes, indexes;
	uint32_t						capacity;			// embers the buffers hold
	nvrhi::BindingSetHandle			set;
	idImage *						image;
	// this frame
	std::vector<vkEmberRecord_t>	recordData;
	vkEmberConstants_t				frameConstants;
	uint64_t						drawSerial;			// frame whose history view has embers to draw
	// Code Modification - Vulkan Renderer Ember Look: the embers of each burning body as last picked, with
	// their birth times, so they keep rising for their whole (now long) lives after the body is removed or
	// leaves the view; keyed by entity index
	struct cachedBody_t {
		float							lastSeen;
		std::vector<vkEmberRecord_t>	records;	// spawn[3] = birth time (view time, seconds)
	};
	std::unordered_map<int, cachedBody_t>	cache;
	// End of Code Modification - Vulkan Renderer Ember Look
	uint32_t						drawCount;
} vke;

// a capsule 1 wide and 4 long (round ends in the first and last eighth of t), hot white in the middle; the
// GPU embers and sparks draw their streaks with it (glow_quad.glsl)
static void VK_GlowCapsuleImage( idImage *image ) {
	const int width = 16, height = 64;
	static byte data[height][width][4];
	const float radius = width * 0.5f;
	for ( int y = 0; y < height; y++ ) {
		for ( int x = 0; x < width; x++ ) {
			float px = x + 0.5f - radius;
			float py = idMath::ClampFloat( radius, height - radius, y + 0.5f ) - ( y + 0.5f );
			float d = idMath::Sqrt( px * px + py * py ) / radius;
			float v = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - d );
			v = v * v * ( 3.0f - 2.0f * v );
			byte b = (byte)idMath::FtoiFast( v * 255.0f );
			data[y][x][0] = data[y][x][1] = data[y][x][2] = data[y][x][3] = b;
		}
	}
	image->GenerateImage( (byte *)data, width, height, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

idImage *VK_GlowCapsule( void ) {
	static idImage *image = NULL;
	if ( !image ) {
		image = globalImages->ImageFromFunction( "_vkGlowCapsule", VK_GlowCapsuleImage );
	}
	return image;
}

// Code Modification - Vulkan Renderer Ember Glow: the user's glow reference (2026-12-21) shows each ember as
// a small hot yellow-white core inside a soft orange-red halo. Same capsule layout as VK_GlowCapsuleImage
// (1 wide, 4 long, round ends in the first and last eighth of t), but the core fills only the inner
// EMBER_CORE of the width and a dimmer, redder halo falls off around it to the edge. The ember's colour
// multiplies it, so the core (white here) takes the ember's hot colour and, with r_vkEmberIntensity, goes past
// 1 into the bloom, while the halo stays a dim red glow around it. ember_sim.comp widens the quad by
// 1 / EMBER_CORE so r_vkEmberWidth stays the size of the core.
static const float EMBER_CORE = 0.3f;

static void VK_EmberGlowImage( idImage *image ) {
	const int width = 32, height = 128;
	static byte data[height][width][4];
	const float radius = width * 0.5f;
	for ( int y = 0; y < height; y++ ) {
		for ( int x = 0; x < width; x++ ) {
			float px = x + 0.5f - radius;
			float py = idMath::ClampFloat( radius, height - radius, y + 0.5f ) - ( y + 0.5f );
			float d = idMath::Sqrt( px * px + py * py ) / radius;	// 0 in the middle, 1 at the quad's edge
			// the core: full white, a smooth edge
			float core = idMath::ClampFloat( 0.0f, 1.0f, ( EMBER_CORE - d ) / ( 0.35f * EMBER_CORE ) + 0.5f );
			core = core * core * ( 3.0f - 2.0f * core );
			// the halo: falls off exponentially from the core and reaches 0 at the edge
			float h = idMath::ClampFloat( 0.0f, 1.0f, ( d - EMBER_CORE ) / ( 1.0f - EMBER_CORE ) );
			// (stronger and wider than first written: in game only the core was seen)
			float halo = 0.55f * idMath::Exp( -2.5f * h ) * ( 1.0f - h );
			// the halo is redder than the core (orange-red against yellow-white once the ember colour multiplies)
			float r = Max( core, halo );
			float g = Max( core, halo * 0.35f );
			float b = Max( core, halo * 0.08f );
			data[y][x][0] = (byte)idMath::FtoiFast( r * 255.0f );
			data[y][x][1] = (byte)idMath::FtoiFast( g * 255.0f );
			data[y][x][2] = (byte)idMath::FtoiFast( b * 255.0f );
			data[y][x][3] = (byte)idMath::FtoiFast( r * 255.0f );
		}
	}
	image->GenerateImage( (byte *)data, width, height, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

static idImage *VK_EmberGlow( void ) {
	static idImage *image = NULL;
	if ( !image ) {
		image = globalImages->ImageFromFunction( "_vkEmberGlow", VK_EmberGlowImage );
	}
	return image;
}
// End of Code Modification - Vulkan Renderer Ember Glow

void VK_Embers_Init( void ) {
	vke.initialized = false;
	vke.capacity = 0;
	vke.set = nullptr;
	vke.image = NULL;
	vke.drawSerial = 0;
	vke.drawCount = 0;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "ember_sim.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader ember_sim.comp is missing" );
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vke.layout = vkr.device->createBindingLayout( layout );
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( vke.layout );
	vke.pipeline = cs ? vkr.device->createComputePipeline( desc ) : nullptr;
	if ( !vke.pipeline ) {
		common->Warning( "Vulkan: the ember pipeline failed" );
		return;
	}
	nvrhi::BufferDesc cb;
	cb.byteSize = sizeof( vkEmberConstants_t );
	cb.isConstantBuffer = true;
	cb.debugName = "ember constants";
	cb.initialState = nvrhi::ResourceStates::ConstantBuffer;
	cb.keepInitialState = true;
	vke.constants = vkr.device->createBuffer( cb );
	vke.initialized = vke.constants != nullptr;
}

void VK_Embers_Shutdown( void ) {
	vke.initialized = false;
	vke.set = nullptr;
	vke.pipeline = nullptr;
	vke.layout = nullptr;
	vke.constants = vke.records = vke.vertexes = vke.indexes = nullptr;
	vke.capacity = 0;
	vke.image = NULL;		// the image manager owns it
	vke.recordData.clear();
	vke.cache.clear();	// Code Modification - Vulkan Renderer Ember Look
	vke.drawSerial = 0;
}

// the buffers of count glow quads: records of recordStride bytes for the simulation, the quads' vertexes it
// writes and their index buffer, which never changes (shared by the embers and the sparks)
bool VK_GlowQuadBuffers( uint32_t count, uint32_t recordStride, const char *name,
	nvrhi::BufferHandle &records, nvrhi::BufferHandle &vertexes, nvrhi::BufferHandle &indexes ) {
	nvrhi::BufferDesc rd;
	rd.byteSize = (uint64_t)count * recordStride;
	rd.structStride = recordStride;
	rd.debugName = va( "%s records", name );
	rd.initialState = nvrhi::ResourceStates::ShaderResource;
	rd.keepInitialState = true;
	records = vkr.device->createBuffer( rd );

	nvrhi::BufferDesc vd;
	vd.byteSize = (uint64_t)count * 4 * sizeof( idDrawVert );
	vd.structStride = 4;		// the shader writes the vertexes as floats
	vd.debugName = va( "%s vertexes", name );
	vd.canHaveUAVs = true;
	vd.isVertexBuffer = true;
	vd.initialState = nvrhi::ResourceStates::VertexBuffer;
	vd.keepInitialState = true;
	vertexes = vkr.device->createBuffer( vd );

	nvrhi::BufferDesc id;
	id.byteSize = (uint64_t)count * 6 * sizeof( uint32_t );
	id.debugName = va( "%s indexes", name );
	id.isIndexBuffer = true;
	id.initialState = nvrhi::ResourceStates::IndexBuffer;
	id.keepInitialState = true;
	indexes = vkr.device->createBuffer( id );
	if ( !records || !vertexes || !indexes ) {
		records = vertexes = indexes = nullptr;
		return false;
	}
	// the particle model's quad order (0 1 / 2 3)
	std::vector<uint32_t> idx( (size_t)count * 6 );
	for ( uint32_t q = 0; q < count; q++ ) {
		uint32_t v = q * 4;
		uint32_t *i = &idx[(size_t)q * 6];
		i[0] = v; i[1] = v + 2; i[2] = v + 3; i[3] = v; i[4] = v + 3; i[5] = v + 1;
	}
	VK_FrameList()->writeBuffer( indexes, idx.data(), idx.size() * sizeof( uint32_t ) );
	return true;
}

// grows the buffers to hold count embers (power of two)
static bool VK_Embers_Ensure( uint32_t count ) {
	if ( vke.records && vke.capacity >= count ) {
		return true;
	}
	uint32_t capacity = 256;
	while ( capacity < count ) {
		capacity *= 2;
	}
	vke.set = nullptr;
	vke.capacity = 0;
	if ( !VK_GlowQuadBuffers( capacity, sizeof( vkEmberRecord_t ), "ember", vke.records, vke.vertexes, vke.indexes ) ) {
		return false;
	}
	vke.capacity = capacity;

	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vke.constants ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vke.records ) );
	set.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vke.vertexes ) );
	vke.set = vkr.device->createBindingSet( set, vke.layout );
	return vke.set != nullptr;
}

static uint32_t VK_Embers_Hash( uint32_t x ) {
	// lowbias32 (Chris Wellons)
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

static float VK_Embers_Random( uint32_t &state ) {
	state = VK_Embers_Hash( state + 0x9e3779b9U );
	return (float)( state >> 8 ) * ( 1.0f / 16777216.0f );
}

// the triangles of one burning body this frame
typedef struct {
	const drawSurf_t *				surf;
	int								firstTri;		// triangles of the body before this surface
} vkEmberSurface_t;

typedef struct {
	// Code Modification - Render Thread: the entity's index from the render snapshot, the entityDef may be gone
	int								entityIndex;
	// End of Code Modification - Render Thread
	float							burnAge;
	int								numTris;
	std::vector<vkEmberSurface_t>	surfaces;
} vkEmberBody_t;

// Code Modification - Render Thread: reads the render snapshot (viewEntity_t), the entityDef may be gone
static bool VK_Embers_IsBurning( const viewEntity_t *space, float now, float &burnAge ) {
	float burnStart = space->shaderParms[SHADERPARM_TIME_OF_DEATH];
	// Code Modification - Ember Smoulder: a corpse the game keeps (g_keepCorpses) doesn't burn away: the game
	// leaves parm 7 at 0, so nothing dissolves, and puts the time its smoulder started in parm 9 instead. Its
	// embers rise for r_vkEmberBurnTime and fade out the same way as a burning body's. Parm 9 is read on
	// animated (md5) bodies only (below): md3, beam, sprite and liquid models use it for other things.
	if ( burnStart <= 0.0f && r_vkEmberSmoulder.GetBool() ) {
		burnStart = space->shaderParms[SHADERPARM_SMOULDER_TIME];
	}
	// End of Code Modification - Ember Smoulder
	if ( burnStart <= 0.0f ) {
		return false;
	}
	// only animated bodies burn away: other entities use parm 7 for their own things
	if ( !dynamic_cast<const idRenderModelMD5 *>( space->hModel ) ) {
// End of Code Modification - Render Thread
		return false;
	}
	burnAge = now - burnStart;
	return burnAge >= 0.0f && burnAge <= r_vkEmberBurnTime.GetFloat() + r_vkEmberLife.GetFloat();
}

static void VK_Embers_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vke.constants, &vke.frameConstants, sizeof( vke.frameConstants ) );
	cmd->writeBuffer( vke.records, vke.recordData.data(), vke.recordData.size() * sizeof( vkEmberRecord_t ) );
	nvrhi::ComputeState state;
	state.pipeline = vke.pipeline;
	state.bindings = { vke.set };
	cmd->setComputeState( state );
	cmd->dispatch( ( (uint32_t)vke.recordData.size() + 63 ) / 64, 1, 1 );
}

// the main view's embers: picks the birth places on the CPU and adds the simulation pass
void VK_Embers_AddPasses( const viewDef_t *view ) {
	vke.drawCount = 0;
	if ( !vke.initialized || !VK_Embers_Enabled() /* Code Modification - Quake 4 Vulkan */ || !VK_Backend_IsHistoryView() ) {
		return;
	}
	const float now = view->floatTime;
	const float life = Max( 0.1f, r_vkEmberLife.GetFloat() );
	const float burnTime = Max( 0.0f, r_vkEmberBurnTime.GetFloat() );
	const int perBody = Max( 0, r_vkEmberCount.GetInteger() );
	const uint32_t maxEmbers = (uint32_t)Max( 0, r_vkEmberMax.GetInteger() );
	if ( perBody == 0 || maxEmbers == 0 ) {
		return;
	}

	// the burning bodies and their triangles, as this view draws them
	std::vector<vkEmberBody_t> bodies;
	std::unordered_map<const idRenderEntityLocal *, int> bodyIndex;
	for ( int i = 0; i < view->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = view->drawSurfs[i];
		if ( !surf->space || !surf->space->entityDef || !surf->geo || !surf->geo->verts || !surf->geo->indexes
			|| surf->geo->numIndexes < 3 || surf->space->weaponDepthHack ) {
			continue;
		}
		const idRenderEntityLocal *def = surf->space->entityDef;
		int index;
		auto it = bodyIndex.find( def );
		if ( it == bodyIndex.end() ) {
			float burnAge;
			// Code Modification - Render Thread: render snapshot
			if ( !VK_Embers_IsBurning( surf->space, now, burnAge ) ) {
				bodyIndex[def] = -1;
				continue;
			}
			index = (int)bodies.size();
			bodyIndex[def] = index;
			bodies.emplace_back();
			// Code Modification - Render Thread: render snapshot
			bodies.back().entityIndex = surf->space->entityIndex;
			bodies.back().burnAge = burnAge;
			bodies.back().numTris = 0;
		} else {
			index = it->second;
		}
		if ( index < 0 ) {
			continue;
		}
		vkEmberBody_t &body = bodies[index];
		vkEmberSurface_t s;
		s.surf = surf;
		s.firstTri = body.numTris;
		body.surfaces.push_back( s );
		body.numTris += surf->geo->numIndexes / 3;
	}
	// Code Modification - Vulkan Renderer Ember Look: removed or unseen bodies still have embers in vke.cache
	if ( bodies.empty() && vke.cache.empty() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer Ember Look

	vke.recordData.clear();
	std::vector<vkEmberRecord_t> bodyRecords;	// Code Modification - Vulkan Renderer Ember Look
	for ( const vkEmberBody_t &body : bodies ) {
		if ( body.numTris <= 0 ) {
			continue;
		}
		// Code Modification - Render Thread: render snapshot
		const uint32_t bodySeed = VK_Embers_Hash( (uint32_t)body.entityIndex * 7919u + 17u );
		// Code Modification - Vulkan Renderer Ember Look: every ember is born once, spread evenly over the burn
		// (was: reborn every life seconds), so with long lives the whole cloud of r_vkEmberParticles rises
		// together and each ember lives its full r_vkEmberLifetime
		bodyRecords.clear();
		const int cycle = 0;
		for ( int k = 0; k < perBody; k++ ) {
			float born = burnTime * ( (float)k / perBody );
			float age = body.burnAge - born;
			if ( age < 0.0f || age > life ) {
				continue;
			}
		// End of Code Modification - Vulkan Renderer Ember Look
			uint32_t state = VK_Embers_Hash( bodySeed ^ VK_Embers_Hash( (uint32_t)k * 65537u + (uint32_t)(int)cycle ) );
			const uint32_t seed = state;
			// a random triangle of the body (uniform by count), a random point on it
			int tri = Min( (int)( VK_Embers_Random( state ) * body.numTris ), body.numTris - 1 );
			int s = (int)body.surfaces.size() - 1;
			while ( s > 0 && body.surfaces[s].firstTri > tri ) {
				s--;
			}
			const drawSurf_t *surf = body.surfaces[s].surf;
			const srfTriangles_t *geo = surf->geo;
			int first = ( tri - body.surfaces[s].firstTri ) * 3;
			if ( first + 2 >= geo->numIndexes ) {
				continue;
			}
			R_MD5_PoseOnCpu( geo );	// Code Modification - GPU Skinning
			const idVec3 &a = geo->verts[geo->indexes[first]].xyz;
			const idVec3 &b = geo->verts[geo->indexes[first + 1]].xyz;
			const idVec3 &c = geo->verts[geo->indexes[first + 2]].xyz;
			float u = VK_Embers_Random( state ), v = VK_Embers_Random( state );
			if ( u + v > 1.0f ) {
				u = 1.0f - u;
				v = 1.0f - v;
			}
			idVec3 local = a + ( b - a ) * u + ( c - a ) * v;
			idVec3 world;
			R_LocalPointToGlobal( surf->space->modelMatrix, local, world );
			vkEmberRecord_t r;
			r.spawn[0] = world.x;
			r.spawn[1] = world.y;
			r.spawn[2] = world.z;
			r.spawn[3] = age;
			r.info[0] = seed;
			r.info[1] = r.info[2] = r.info[3] = 0;
			// Code Modification - Vulkan Renderer Ember Look: kept with its birth time (see vke.cache)
			bodyRecords.push_back( r );
			bodyRecords.back().spawn[3] = now - age;
			// End of Code Modification - Vulkan Renderer Ember Look
		}
		// Code Modification - Vulkan Renderer Ember Look
		auto &cached = vke.cache[body.entityIndex];
		cached.lastSeen = now;
		cached.records.swap( bodyRecords );
		// End of Code Modification - Vulkan Renderer Ember Look
	}
	// Code Modification - Vulkan Renderer Ember Look: every cached body (seen this frame or not) gives its
	// living embers; bodies whose embers have all died are dropped
	for ( auto it = vke.cache.begin(); it != vke.cache.end(); ) {
		bool alive = false;
		for ( const vkEmberRecord_t &cr : it->second.records ) {
			const float age = now - cr.spawn[3];
			if ( age < 0.0f || age > life ) {
				continue;
			}
			alive = true;
			if ( vke.recordData.size() < maxEmbers ) {
				vkEmberRecord_t r = cr;
				r.spawn[3] = age;
				vke.recordData.push_back( r );
			}
		}
		// a time jump back (a new map, a loaded game) leaves no stale bodies either
		if ( !alive || now < it->second.lastSeen ) {
			it = vke.cache.erase( it );
		} else {
			++it;
		}
	}
	// End of Code Modification - Vulkan Renderer Ember Look
	if ( vke.recordData.empty() || !VK_Embers_Ensure( (uint32_t)vke.recordData.size() ) ) {
		return;
	}
	if ( !vke.image ) {
		vke.image = VK_EmberGlow();	// Code Modification - Vulkan Renderer Ember Glow: core and halo
	}

	vkEmberConstants_t &c = vke.frameConstants;
	memset( &c, 0, sizeof( c ) );
	// Doom's view axis: forward, left, up
	const idMat3 &axis = view->renderView.viewaxis;
	c.right[0] = -axis[1].x;
	c.right[1] = -axis[1].y;
	c.right[2] = -axis[1].z;
	c.right[3] = life;
	c.up[0] = axis[2].x;
	c.up[1] = axis[2].y;
	c.up[2] = axis[2].z;
	c.up[3] = r_vkEmberRise.GetFloat();
	c.params[0] = Max( 0.02f, r_vkEmberSize.GetFloat() );
	c.params[1] = now;
	c.params[2] = Max( 0.0f, r_vkEmberStreak.GetFloat() );
	c.params[3] = Max( 0.0f, r_vkEmberDrift.GetFloat() );
	c.camera[0] = view->renderView.vieworg.x;
	c.camera[1] = view->renderView.vieworg.y;
	c.camera[2] = view->renderView.vieworg.z;
	// Code Modification - Vulkan Renderer Embers Visibility: the width of one pixel at one unit of distance,
	// for the embers' smallest size (ember_sim.comp)
	{
		const int width = Max( 1, view->viewport.x2 - view->viewport.x1 + 1 );
		c.camera[3] = 2.0f * idMath::Tan( DEG2RAD( view->renderView.fov_x ) * 0.5f ) / width;
	}
	// End of Code Modification - Vulkan Renderer Embers Visibility
	c.counts[0] = (uint32_t)vke.recordData.size();
	// Code Modification - Vulkan Renderer Ember Glow: how much wider the quad is than the core (the halo)
	{
		const float haloScale = 1.0f / EMBER_CORE;
		memcpy( &c.counts[1], &haloScale, sizeof( haloScale ) );
	}
	// End of Code Modification - Vulkan Renderer Ember Glow
	// Code Modification - Ember Swirl
	{
		const float swirl = Max( 0.0f, r_vkEmberSwirl.GetFloat() );
		memcpy( &c.counts[2], &swirl, sizeof( swirl ) );
	}
	// End of Code Modification - Ember Swirl

	VK_Graph_AddPass( "embers", VKQ_GRAPHICS, VK_Embers_Pass, NULL );
	vke.drawSerial = vkr.frameSerial;
	vke.drawCount = (uint32_t)vke.recordData.size();
}

// after the main view's shader passes
void VK_Embers_Draw( void ) {
	if ( !vke.initialized || vke.drawCount == 0 || vke.drawSerial != vkr.frameSerial || !VK_Backend_IsHistoryView() ) {
		return;
	}
	VK_Backend_DrawGlowQuads( vke.vertexes, vke.indexes, vke.drawCount * 6, vke.image, Max( 0.0f, r_vkEmberBrightness.GetFloat() ) );
}

// one flickering orange light per burning body for its embers, above the middle of its bounds, rising and
// fading with the burn
void VK_Embers_Lights( const viewDef_t *view, std::vector<vkParticleLight_t> &out ) {
	const float strength = r_vkEmberLightIntensity.GetFloat();
	if ( !vke.initialized || !VK_Embers_Enabled() /* Code Modification - Quake 4 Vulkan */ || strength <= 0.0f || r_vkEmberCount.GetInteger() <= 0 ) {
		return;
	}
	const float now = view->floatTime;
	const float burnTime = Max( 0.01f, r_vkEmberBurnTime.GetFloat() );
	const float life = Max( 0.1f, r_vkEmberLife.GetFloat() );
	const float radius = Max( 8.0f, r_vkEmberLightRadius.GetFloat() );
	for ( viewEntity_t *v = view->viewEntitys; v; v = v->next ) {
		// Code Modification - Render Thread: the render snapshot, the entityDef may be gone
		float burnAge;
		if ( !v->entityDef || v->weaponDepthHack || !VK_Embers_IsBurning( v, now, burnAge ) ) {
		// End of Code Modification - Render Thread
			continue;
		}
		// up over the first fifth of the burn, down after the last embers are born
		float k = Min( 1.0f, burnAge / ( 0.2f * burnTime ) );
		if ( burnAge > burnTime ) {
			k *= 1.0f - ( burnAge - burnTime ) / life;
		}
		// Code Modification - Render Thread: render snapshot
		uint32_t state = VK_Embers_Hash( (uint32_t)v->entityIndex * 31u + (uint32_t)idMath::FtoiFast( now * 20.0f ) );
		k *= 0.8f + 0.2f * VK_Embers_Random( state );
		if ( k <= 0.02f ) {
			continue;
		}
		// Code Modification - Render Thread: render snapshot
		const idBounds &b = v->referenceBounds;
		idVec3 local( 0.5f * ( b[0].x + b[1].x ), 0.5f * ( b[0].y + b[1].y ), b[0].z + 0.6f * ( b[1].z - b[0].z ) );
		vkParticleLight_t l;
		l.origin = v->origin + v->axis * local;
		// End of Code Modification - Render Thread
		l.radius = radius;
		// Code Modification - Vulkan Renderer Ember Look: a red light (was orange 1, 0.42, 0.12)
		l.color.Set( strength * k * 1.0f, strength * k * 0.2f, strength * k * 0.04f );
		// End of Code Modification - Vulkan Renderer Ember Look
		l.shadows = true;
		out.push_back( l );
	}
}
// End of Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////
