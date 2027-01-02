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
// GPU sparks (r_vkSparks). The level's continuous spark emitters (particle stages whose material is a spark
// and that cycle forever, mostly func_emitter sparks on broken panels and pipes) are taken off the CPU
// particle model and drawn here instead: every r_vkSparkInterval seconds (each emitter has its own jitter and
// phase) an emitter fires one short burst of r_vkSparkCount sparks in its direction (the emitter's +Z axis,
// the axis Doom 3's particle cones are around) within an r_vkSparkCone degree cone, instead of the old
// steady fountain. One-shot effects (bullet impacts) keep the CPU particles with the GPU collisions.
//
// A spark can split in flight (r_vkSparkForks): at some point of its way a few finer sparks leave it to the sides
// and burn out before it does, as welding sparks do. A fork is one more record, flown from where its parent was.
// The game can also ask for a single burst anywhere (VK_Sparks_AddOneShot, through idRenderWorld::AddArcBurst):
// a plasma ball that bursts, a lamp that breaks.
//
// Like the other GPU particles the sparks are stateless: a spark's launch only depends on its emitter, burst
// and index. spark_sim.comp flies it under gravity from its launch with ray queries against the solid world
// (bounces, then rests), cools it from white to orange and writes a small capsule shaped streak along its
// motion. Each burst also flashes a point light at the emitter (ray traced shadows) for a moment, so the
// sparks light their surroundings.
//
// Cost: CPU one registration per visible spark stage per view and the burst records; GPU one thread per live
// spark with r_vkSparkSteps ray segments for its head and its tail, one draw, and a short lived light per
// burst.

#include <nvrhi/nvrhi.h>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_particles.h"

idCVar r_vkSparks( "r_vkSparks", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"GPU sparks replace the level's continuous spark emitters (Vulkan, needs ray tracing)" );
idCVar r_vkSparkInterval( "r_vkSparkInterval", "3", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"average seconds between two bursts of a spark emitter (each emitter varies it by up to 15%)" );
idCVar r_vkSparkCount( "r_vkSparkCount", "40", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "sparks per burst", 1, 512 );
idCVar r_vkSparkCone( "r_vkSparkCone", "14", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"half angle (degrees) of the cone around the emitter's direction that the sparks fly in" );
idCVar r_vkSparkSpeed( "r_vkSparkSpeed", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of the sparks' launch speed (the particle stage's speed, 160 units per second when it has none)" );
idCVar r_vkSparkLife( "r_vkSparkLife", "1.2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "longest life of a spark (seconds)" );
idCVar r_vkSparkSize( "r_vkSparkSize", "0.22", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "half width of a spark (units)" );
idCVar r_vkSparkStreak( "r_vkSparkStreak", "0.025", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"length of a spark's streak, in seconds of its flight" );
// as bright as the embers so they bloom the same way (user,
// 2026-12-21). New name so an archived 6 doesn't keep the old brightness.
idCVar r_vkSparkBrightness( "r_vkSparkIntensity", "9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"spark brightness (above 1 they reach the bloom)" );
idCVar r_vkSparkSteps( "r_vkSparkSteps", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "ray segments of a spark's flight", 2, 32 );
// the first flash (r_vkSparkLight 2.5, 200 units) lit a
// dark room five times brighter. New names so the archived old values don't keep the old strength.
idCVar r_vkSparkLight( "r_vkSparkFlash", "0.9", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the flash a burst lights its surroundings with (0 = none)" );
idCVar r_vkSparkLightRadius( "r_vkSparkFlashRadius", "140", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "radius of that flash (units)" );
idCVar r_vkSparkLightTime( "r_vkSparkLightTime", "0.18", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"seconds the flash takes to fade to a third" );

idCVar r_vkSparkForks( "r_vkSparkForks", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"finer sparks that a spark splits into in flight; about a third of the sparks do (0 = none, as before)", 0, 4 );

extern idCVar r_vkParticleBounce;
extern idCVar r_vkParticleFriction;
extern idCVar r_vkParticleMaxBounces;

const float VK_SPARK_BURST_SPREAD = 0.08f;	// seconds over which a burst's sparks leave the emitter
const float VK_SPARK_FORK_SHARE = 0.35f;	// of the sparks split
const uint32_t VK_SPARK_COLD = 1;			// record flag: electric blue-white instead of white hot metal
const size_t VK_SPARK_MAX_ONE_SHOTS = 64;

// GPU records, mirrored in spark_sim.comp
typedef struct {
	float		origin[4];	// launch position (world), age (seconds)
	float		dir[4];		// emitter direction (world, unit), launch speed
	float		accel[4];	// gravity (world units / s^2), life (seconds)
	float		color[4];	// the stage's color, cone half angle (radians)
	uint32_t	info[4];	// seed, flags (VK_SPARK_COLD), which fork of its parent (0 = no fork), age of the parent at the split (float bits)
} vkSparkRecord_t;

typedef struct {
	float		right[4];	// camera right, unused
	float		up[4];		// camera up, half width
	float		camera[4];	// camera position, streak (seconds)
	float		params[4];	// bounce, friction, rest speed, lift
	uint32_t	counts[4];	// sparks, ray segments, most bounces, unused
} vkSparkConstants_t;

// an emitter the front end registered this frame
typedef struct {
	idVec3		origin;
	idVec3		dir;
	idVec3		accel;
	idVec4		color;
	float		speed;
	float		life;
	float		time;		// the emitter's own time (seconds), as the particle model would see it
	uint32_t	seed;
	int			count;
	float		cone;		// half angle (degrees) of a single burst, 0 = r_vkSparkCone
	float		start;		// of a single burst: the view's time (seconds)
	bool		cold;		// electric sparks
} vkSparkEmitter_t;

// where an emitter was seen, to tell emitters that stand still from moving trails
typedef struct {
	idVec3		origin;
	int			stillSince;	// front end frame since which it hasn't moved
	int			lastFrame;
} vkSparkSeen_t;

static struct {
	bool								initialized;
	nvrhi::BindingLayoutHandle			layout;
	nvrhi::ComputePipelineHandle		pipeline;
	nvrhi::BufferHandle					constants;
	nvrhi::BufferHandle					records, vertexes, indexes;
	uint32_t							capacity;
	nvrhi::BindingSetHandle				set;
	nvrhi::BindingSetDesc				setDesc;	// what the set was made from

	// front end
	std::mutex							lock;
	int									frontFrame;
	std::vector<vkSparkEmitter_t>		emitters;
	std::unordered_map<uint64_t, int>	emitterIndex;
	std::unordered_map<uint64_t, vkSparkSeen_t>	seen;
	std::vector<vkSparkEmitter_t>		oneShots;	// single bursts, until their sparks are out

	// back end, this frame
	std::vector<vkSparkRecord_t>		recordData;
	vkSparkConstants_t					frameConstants;
	uint64_t							drawSerial;
	uint32_t							drawCount;
} vksp;

/*
================================================================================================

	Front end

================================================================================================
*/

/*
====================
VK_Sparks_ReplaceStage
====================
*/
bool VK_Sparks_ReplaceStage( const idParticleStage *stage, int stageNum, const renderEntity_t *ent, const renderView_t *view ) {
	if ( !vksp.initialized || !stage || !ent || !view || !r_vkSparks.GetBool() || !VK_IsActive() || !vkr.rayQuery ) {
		return false;
	}
	// continuous spark stages of the world, not one-shot effects or the view weapon's
	if ( stage->cycles != 0.0f || stage->customPathType != PPATH_STANDARD || ent->weaponDepthHack || !stage->material ) {
		return false;
	}
	if ( idStr::FindText( stage->material->GetName(), "spark", false ) < 0 ) {
		return false;
	}

	vkSparkEmitter_t e;
	e.origin = ent->origin + ent->axis * stage->offset;
	e.dir = ent->axis[2];
	e.dir.Normalize();
	const float g = stage->gravity != 0.0f ? stage->gravity : 150.0f;		// a spark always falls
	// ParticleOrigin() adds gravity * age^2: an acceleration of twice the gravity
	e.accel = stage->worldGravity || stage->gravity == 0.0f ? idVec3( 0.0f, 0.0f, -2.0f * g ) : ent->axis[2] * ( -2.0f * g );
	const float speed = 0.5f * ( idMath::Fabs( stage->speed.from ) + idMath::Fabs( stage->speed.to ) );
	e.speed = ( speed > 1.0f ? speed : 160.0f ) * Max( 0.0f, r_vkSparkSpeed.GetFloat() );
	e.life = Min( Max( 0.2f, stage->particleLife ), Max( 0.2f, r_vkSparkLife.GetFloat() ) );
	e.color = stage->color;
	if ( stage->entityColor ) {
		e.color.Set( ent->shaderParms[SHADERPARM_RED], ent->shaderParms[SHADERPARM_GREEN], ent->shaderParms[SHADERPARM_BLUE], 1.0f );
	}
	e.time = view->time * 0.001f + ent->shaderParms[SHADERPARM_TIMEOFFSET] - stage->timeOffset;
	uint32_t seed = VK_Hash( (uint32_t)stageNum * 977u ^ (uint32_t)idMath::FtoiFast( e.origin.x * 7.0f ) );
	seed = VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( e.origin.y * 13.0f ) );
	seed = VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( e.origin.z * 17.0f ) );
	e.seed = seed;
	e.count = idMath::ClampInt( 1, 512, r_vkSparkCount.GetInteger() );
	e.cone = 0.0f;
	e.start = 0.0f;
	e.cold = false;

	// one emitter per entity and stage, however many views instantiate it this frame
	const uint64_t key = ( (uint64_t)(uintptr_t)ent << 8 ) ^ (uint64_t)stageNum;
	std::lock_guard<std::mutex> guard( vksp.lock );
	if ( vksp.frontFrame != tr.frameCount ) {
		vksp.emitters.clear();
		vksp.emitterIndex.clear();
		vksp.frontFrame = tr.frameCount;
	}
	// only emitters that stay in place (sparking panels and pipes): a moving entity's spark stage is a
	// trail (projectiles), which keeps its CPU particles. An emitter must have stood still for a few frames.
	vkSparkSeen_t &seen = vksp.seen[key];
	if ( seen.lastFrame < tr.frameCount - 30 || ( seen.origin - e.origin ).LengthSqr() > 1.0f ) {
		seen.origin = e.origin;
		seen.stillSince = tr.frameCount;
	}
	seen.lastFrame = tr.frameCount;
	if ( tr.frameCount - seen.stillSince < 3 ) {
		return false;
	}
	if ( vksp.seen.size() > 4096 ) {
		// forget emitters not seen for a while (level changes, removed entities)
		for ( auto it = vksp.seen.begin(); it != vksp.seen.end(); ) {
			it = it->second.lastFrame < tr.frameCount - 300 ? vksp.seen.erase( it ) : std::next( it );
		}
	}
	auto it = vksp.emitterIndex.find( key );
	if ( it == vksp.emitterIndex.end() ) {
		vksp.emitterIndex[key] = (int)vksp.emitters.size();
		vksp.emitters.push_back( e );
	} else {
		vksp.emitters[it->second] = e;
	}
	return true;
}

/*
================================================================================================

	Bursts

================================================================================================
*/

/*
====================
VK_Sparks_Interval

	An emitter's bursts: every interval seconds (its own, 0.85 to 1.15 times the average) from its own phase
	up to 30% let an emitter wait almost 4 s between bursts,
	which read as "only one burst"; 15% keeps neighbouring emitters out of step without long gaps.
====================
*/
static float VK_Sparks_Interval( const vkSparkEmitter_t &e ) {
	uint32_t state = e.seed;
	return Max( 0.25f, r_vkSparkInterval.GetFloat() ) * ( 0.85f + 0.3f * VK_RandomFloat( state ) );
}

/*
====================
VK_Sparks_Phase
====================
*/
static float VK_Sparks_Phase( const vkSparkEmitter_t &e, float interval ) {
	uint32_t state = VK_Hash( e.seed ^ 0x51ed27u );
	return VK_RandomFloat( state ) * interval;
}

/*
====================
VK_Sparks_ForBursts

	Calls func( burstStart, burstIndex ) for the bursts of an emitter that may still be visible or lit
====================
*/
template<typename F>
static void VK_Sparks_ForBursts( const vkSparkEmitter_t &e, float lifeAndLight, F func ) {
	const float interval = VK_Sparks_Interval( e );
	const float phase = VK_Sparks_Phase( e, interval );
	const float local = e.time - phase;
	const int latest = (int)idMath::Floor( local / interval );
	for ( int b = latest; b >= latest - 8; b-- ) {
		const float start = phase + b * interval;
		if ( start > e.time ) {
			continue;
		}
		if ( e.time - start > lifeAndLight ) {
			break;
		}
		func( start, b );
	}
}

/*
====================
VK_Sparks_AddLeaders

	A few sparks of every live burst, launched exactly as spark_sim.comp launches them, carry the light the
	burst casts along its way (vk_spark_lights.cpp)
====================
*/
void VK_Sparks_AddLeaders( void ) {
	std::lock_guard<std::mutex> guard( vksp.lock );
	if ( vksp.frontFrame != tr.frameCount || !r_vkSparks.GetBool() ) {
		return;
	}
	const float cosMax = idMath::Cos( DEG2RAD( idMath::ClampFloat( 0.0f, 89.0f, r_vkSparkCone.GetFloat() ) ) );
	for ( const vkSparkEmitter_t &e : vksp.emitters ) {
		const int stride = Max( 8, e.count / 5 );
		VK_Sparks_ForBursts( e, e.life + VK_SPARK_BURST_SPREAD, [&]( float start, int burst ) {
			for ( int i = 0; i < e.count; i += stride ) {
				uint32_t state = VK_Hash( e.seed ^ VK_Hash( (uint32_t)burst * 7919u + (uint32_t)i ) );
				uint32_t launch = state;	// the shader draws its own numbers from the same seed
				const float delay = VK_RandomFloat( state ) * VK_SPARK_BURST_SPREAD;
				vkSparkLeader_t l;
				l.life = e.life * ( 0.55f + 0.45f * VK_RandomFloat( state ) );
				l.age = e.time - start - delay;
				if ( l.age <= 0.0f || l.age >= l.life ) {
					continue;
				}
				const float z = 1.0f + ( cosMax - 1.0f ) * VK_RandomFloat( launch );
				const float r = idMath::Sqrt( Max( 0.0f, 1.0f - z * z ) );
				const float a = idMath::TWO_PI * VK_RandomFloat( launch );
				const idVec3 helper = idMath::Fabs( e.dir.z ) < 0.9f ? idVec3( 0.0f, 0.0f, 1.0f ) : idVec3( 1.0f, 0.0f, 0.0f );
				idVec3 x = helper.Cross( e.dir );
				x.Normalize();
				const idVec3 y = e.dir.Cross( x );
				const idVec3 dir = e.dir * z + ( x * idMath::Cos( a ) + y * idMath::Sin( a ) ) * r;
				l.key = ( (uint64_t)e.seed << 32 ) ^ ( (uint64_t)(uint32_t)burst << 10 ) ^ (uint64_t)i;
				l.stage = NULL;
				l.origin = e.origin;
				l.axis.Identity();
				l.velocity = dir * ( e.speed * ( 0.6f + 0.55f * VK_RandomFloat( launch ) ) );
				l.accel = e.accel;
				l.sparks = stride;
				VK_SparkLights_AddLeader( l );
			}
		} );
	}
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Sparks_Init
====================
*/
void VK_Sparks_Init( void ) {
	vksp.initialized = false;
	vksp.capacity = 0;
	vksp.set = nullptr;
	vksp.drawSerial = 0;
	vksp.drawCount = 0;
	vksp.frontFrame = -1;
	if ( !vkr.rayQuery ) {
		return;
	}
	nvrhi::ShaderHandle cs = VK_LoadShader( "spark_sim.comp" );
	if ( !cs ) {
		return;
	}
	nvrhi::BindingLayoutDesc layout = VK_LayoutDesc();
	VK_AddSceneLayout( layout );
	layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	layout.addItem( nvrhi::BindingLayoutItem::ConstantBuffer( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::StructuredBuffer_UAV( 0 ) );
	vksp.layout = vkr.device->createBindingLayout( layout );
	vksp.pipeline = VK_CreateComputePipeline( cs, vksp.layout, true );
	if ( !vksp.pipeline ) {
		common->Warning( "Vulkan: the spark pipeline failed" );
		return;
	}
	vksp.constants = VK_CreateConstants( "spark constants", sizeof( vkSparkConstants_t ) );
	vksp.initialized = vksp.constants != nullptr;
}

/*
====================
VK_Sparks_Shutdown
====================
*/
void VK_Sparks_Shutdown( void ) {
	vksp.initialized = false;
	vksp.set = nullptr;
	vksp.pipeline = nullptr;
	vksp.layout = nullptr;
	vksp.constants = vksp.records = vksp.vertexes = vksp.indexes = nullptr;
	vksp.capacity = 0;
	vksp.recordData.clear();
	vksp.drawSerial = 0;
	std::lock_guard<std::mutex> guard( vksp.lock );
	vksp.emitters.clear();
	vksp.emitterIndex.clear();
	vksp.seen.clear();
	vksp.oneShots.clear();
	vksp.frontFrame = -1;
}

/*
================================================================================================

	Back end

================================================================================================
*/

/*
====================
VK_Sparks_Ensure
====================
*/
static bool VK_Sparks_Ensure( uint32_t count, nvrhi::rt::IAccelStruct *tlas ) {
	if ( !vksp.records || vksp.capacity < count ) {
		uint32_t capacity = 256;
		while ( capacity < count ) {
			capacity *= 2;
		}
		vksp.records = vksp.vertexes = vksp.indexes = nullptr;
		vksp.capacity = 0;
		if ( !VK_GlowQuadBuffers( capacity, sizeof( vkSparkRecord_t ), "spark", vksp.records, vksp.vertexes, vksp.indexes ) ) {
			return false;
		}
		vksp.capacity = capacity;
		vksp.set = nullptr;
	}
	nvrhi::BindingSetDesc d;
	VK_AddSceneItems( d, tlas );
	VK_AddSamplers( d );
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vksp.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 0, vksp.records ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 0, vksp.vertexes ) );
	return VK_KeepSet( vksp.set, vksp.setDesc, d, vksp.layout ) != NULL;
}

/*
====================
VK_Sparks_Pass
====================
*/
static void VK_Sparks_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vksp.constants, &vksp.frameConstants, sizeof( vksp.frameConstants ) );
	cmd->writeBuffer( vksp.records, vksp.recordData.data(), vksp.recordData.size() * sizeof( vkSparkRecord_t ) );
	nvrhi::ComputeState state;
	state.pipeline = vksp.pipeline;
	state.bindings = { vksp.set, VK_BindlessTable() };
	cmd->setComputeState( state );
	cmd->dispatch( ( (uint32_t)vksp.recordData.size() + 63 ) / 64, 1, 1 );
}

/*
====================
VK_Sparks_AddRecords

	The live sparks of one burst, and the finer sparks they have split into
====================
*/
static void VK_Sparks_AddRecords( const vkSparkEmitter_t &e, float start, int burst ) {
	const int forks = idMath::ClampInt( 0, 4, r_vkSparkForks.GetInteger() );
	const float cone = DEG2RAD( idMath::ClampFloat( 0.0f, 89.0f, e.cone > 0.0f ? e.cone : r_vkSparkCone.GetFloat() ) );
	for ( int i = 0; i < e.count; i++ ) {
		uint32_t state = VK_Hash( e.seed ^ VK_Hash( (uint32_t)burst * 7919u + (uint32_t)i ) );
		const uint32_t seed = state;
		const float delay = VK_RandomFloat( state ) * VK_SPARK_BURST_SPREAD;
		const float life = e.life * ( 0.55f + 0.45f * VK_RandomFloat( state ) );
		const float age = e.time - start - delay;
		if ( age <= 0.0f || age >= life ) {
			continue;
		}
		vkSparkRecord_t r;
		r.origin[0] = e.origin.x;
		r.origin[1] = e.origin.y;
		r.origin[2] = e.origin.z;
		r.origin[3] = age;
		r.dir[0] = e.dir.x;
		r.dir[1] = e.dir.y;
		r.dir[2] = e.dir.z;
		r.dir[3] = e.speed;
		r.accel[0] = e.accel.x;
		r.accel[1] = e.accel.y;
		r.accel[2] = e.accel.z;
		r.accel[3] = life;
		r.color[0] = e.color.x;
		r.color[1] = e.color.y;
		r.color[2] = e.color.z;
		r.color[3] = cone;
		r.info[0] = seed;
		r.info[1] = e.cold ? VK_SPARK_COLD : 0;
		r.info[2] = r.info[3] = 0;
		vksp.recordData.push_back( r );

		// its forks leave it together and are all out before it is
		uint32_t fork = VK_Hash( seed ^ 0x2f6b1d3u );
		if ( forks == 0 || VK_RandomFloat( fork ) >= VK_SPARK_FORK_SHARE ) {
			continue;
		}
		const float splitAge = life * ( 0.12f + 0.33f * VK_RandomFloat( fork ) );
		for ( int f = 1; f <= forks; f++ ) {
			const float forkLife = ( life - splitAge ) * ( 0.35f + 0.4f * VK_RandomFloat( fork ) );
			if ( age <= splitAge || age - splitAge >= forkLife ) {
				continue;
			}
			r.origin[3] = age - splitAge;
			r.accel[3] = forkLife;
			r.info[2] = (uint32_t)f;
			memcpy( &r.info[3], &splitAge, sizeof( float ) );
			vksp.recordData.push_back( r );
		}
	}
}

/*
====================
VK_Sparks_AddOneShot

	A single burst of sparks at a place of the level, from the view's time start on (seconds). Cold ones are electric:
	blue-white, and they fade to their color instead of cooling to orange.
====================
*/
void VK_Sparks_AddOneShot( const idVec3 &origin, const idVec3 &dir, const idVec3 &color, int count, float speed, float cone, bool cold, float start ) {
	if ( !vksp.initialized || !r_vkSparks.GetBool() || count <= 0 ) {
		return;
	}
	vkSparkEmitter_t e;
	e.origin = origin;
	e.dir = dir;
	if ( e.dir.Normalize() == 0.0f ) {
		e.dir.Set( 0.0f, 0.0f, 1.0f );
	}
	e.accel.Set( 0.0f, 0.0f, -300.0f );		// as the emitters' sparks fall
	e.color.Set( color.x, color.y, color.z, 1.0f );
	e.speed = speed * Max( 0.0f, r_vkSparkSpeed.GetFloat() );
	e.life = Max( 0.2f, r_vkSparkLife.GetFloat() ) * ( cold ? 0.5f : 1.0f );	// a discharge is over sooner than burning metal
	e.time = 0.0f;
	uint32_t seed = VK_Hash( (uint32_t)idMath::FtoiFast( start * 1000.0f ) ^ (uint32_t)idMath::FtoiFast( origin.x * 7.0f ) );
	seed = VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( origin.y * 13.0f ) );
	e.seed = VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( origin.z * 17.0f ) );
	e.count = Min( count, 512 );
	e.cone = cone;
	e.start = start;
	e.cold = cold;
	std::lock_guard<std::mutex> guard( vksp.lock );
	if ( vksp.oneShots.size() >= VK_SPARK_MAX_ONE_SHOTS ) {
		vksp.oneShots.erase( vksp.oneShots.begin() );
	}
	vksp.oneShots.push_back( e );
}

/*
====================
VK_Sparks_AddArcs

	Each burst of a sparking panel or cable may begin with a discharge to what is next to it (vk_arcs.cpp)
====================
*/
void VK_Sparks_AddArcs( float chance, float reach ) {
	std::lock_guard<std::mutex> guard( vksp.lock );
	if ( vksp.frontFrame != tr.frameCount || !r_vkSparks.GetBool() ) {
		return;
	}
	for ( const vkSparkEmitter_t &e : vksp.emitters ) {
		VK_Sparks_ForBursts( e, 0.5f, [&]( float start, int burst ) {
			uint32_t state = VK_Hash( e.seed ^ VK_Hash( (uint32_t)burst * 5381u + 0xa2c5u ) );
			if ( VK_RandomFloat( state ) >= chance ) {
				return;
			}
			vkArcSource_t s;
			memset( &s, 0, sizeof( s ) );
			s.key = ( (uint64_t)e.seed << 32 ) ^ ( (uint64_t)(uint32_t)burst << 4 ) ^ 0xaull;
			s.origin = e.origin + e.dir * 1.0f;
			s.dir = e.dir;
			s.color = VK_Arcs_Color();
			s.reach = reach * ( 0.7f + 0.6f * VK_RandomFloat( state ) );
			s.width = 1.0f;
			s.light = 1.0f;
			s.duration = 0.14f + 0.3f * VK_RandomFloat( state );
			s.age = e.time - start;
			s.numArcs = 1 + (int)( VK_RandomFloat( state ) * 2.99f );
			s.seed = state;
			VK_Arcs_AddSource( s );
		} );
	}
}

/*
====================
VK_Sparks_AddPasses

	The main view: the live sparks of this frame's emitters and their flight pass
====================
*/
void VK_Sparks_AddPasses( const viewDef_t *view, int tlasPass ) {
	vksp.drawCount = 0;
	nvrhi::rt::IAccelStruct *tlas = tlasPass >= 0 ? VK_RT_TLAS() : NULL;
	if ( !vksp.initialized || !r_vkSparks.GetBool() || !VK_Backend_IsHistoryView() || !tlas ) {
		return;
	}
	vksp.recordData.clear();
	{
		std::lock_guard<std::mutex> guard( vksp.lock );
		if ( vksp.frontFrame == backEnd.frameCount ) {
			for ( const vkSparkEmitter_t &e : vksp.emitters ) {
				VK_Sparks_ForBursts( e, e.life + VK_SPARK_BURST_SPREAD, [&]( float start, int burst ) {
					VK_Sparks_AddRecords( e, start, burst );
				} );
			}
		}
		const float now = view->renderView.time * 0.001f;
		for ( size_t i = 0; i < vksp.oneShots.size(); ) {
			vkSparkEmitter_t &e = vksp.oneShots[i];
			e.time = now - e.start;
			// over, or a loaded game went back in time
			if ( e.time > e.life + VK_SPARK_BURST_SPREAD || e.time < -1.0f ) {
				vksp.oneShots.erase( vksp.oneShots.begin() + i );
				continue;
			}
			VK_Sparks_AddRecords( e, 0.0f, 0 );
			i++;
		}
	}
	if ( vksp.recordData.empty() || !VK_Sparks_Ensure( (uint32_t)vksp.recordData.size(), tlas ) ) {
		return;
	}

	vkSparkConstants_t &c = vksp.frameConstants;
	memset( &c, 0, sizeof( c ) );
	const idMat3 &axis = view->renderView.viewaxis;
	c.right[0] = -axis[1].x;
	c.right[1] = -axis[1].y;
	c.right[2] = -axis[1].z;
	c.up[0] = axis[2].x;
	c.up[1] = axis[2].y;
	c.up[2] = axis[2].z;
	c.up[3] = Max( 0.02f, r_vkSparkSize.GetFloat() );
	c.camera[0] = view->renderView.vieworg.x;
	c.camera[1] = view->renderView.vieworg.y;
	c.camera[2] = view->renderView.vieworg.z;
	c.camera[3] = Max( 0.0f, r_vkSparkStreak.GetFloat() );
	c.params[0] = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleBounce.GetFloat() );
	c.params[1] = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleFriction.GetFloat() );
	c.params[2] = 8.0f;		// slower than this after a bounce (units per second): the spark rests
	c.params[3] = 0.5f;		// stays this far off the surface it hit
	c.counts[0] = (uint32_t)vksp.recordData.size();
	c.counts[1] = (uint32_t)idMath::ClampInt( 2, 32, r_vkSparkSteps.GetInteger() );
	c.counts[2] = (uint32_t)idMath::ClampInt( 1, 8, r_vkParticleMaxBounces.GetInteger() );

	const int pass = VK_Graph_AddPass( "sparks", VKQ_GRAPHICS, VK_Sparks_Pass, NULL );
	VK_Graph_DependsOn( pass, tlasPass );
	vksp.drawSerial = vkr.frameSerial;
	vksp.drawCount = (uint32_t)vksp.recordData.size();
}

/*
====================
VK_Sparks_Draw
====================
*/
void VK_Sparks_Draw( void ) {
	if ( !vksp.initialized || vksp.drawCount == 0 || vksp.drawSerial != vkr.frameSerial || !VK_Backend_IsHistoryView() ) {
		return;
	}
	VK_Backend_DrawGlowQuads( vksp.vertexes, vksp.indexes, vksp.drawCount * 6, VK_GlowCapsule(), Max( 0.0f, r_vkSparkBrightness.GetFloat() ) );
}

/*
====================
VK_Sparks_Lights

	The flash of each burst that is still lit: at the emitter, a little way out along its direction
====================
*/
void VK_Sparks_Lights( const viewDef_t *view, std::vector<vkParticleLight_t> &out ) {
	const float strength = r_vkSparkLight.GetFloat();
	if ( !vksp.initialized || !r_vkSparks.GetBool() || strength <= 0.0f ) {
		return;
	}
	const float fadeTime = Max( 0.02f, r_vkSparkLightTime.GetFloat() );
	const float radius = Max( 8.0f, r_vkSparkLightRadius.GetFloat() );
	std::lock_guard<std::mutex> guard( vksp.lock );
	if ( vksp.frontFrame != backEnd.frameCount ) {
		return;
	}
	for ( const vkSparkEmitter_t &e : vksp.emitters ) {
		VK_Sparks_ForBursts( e, fadeTime * 4.0f, [&]( float start, int ) {
			const float t = e.time - start;
			// a flash that fades to a third every fadeTime seconds, rising over the burst's spread
			const float k = Min( 1.0f, t / VK_SPARK_BURST_SPREAD ) * idMath::Exp( -t / fadeTime );
			if ( k < 0.02f ) {
				return;
			}
			vkParticleLight_t l;
			l.origin = e.origin + e.dir * 12.0f;
			l.radius = radius;
			const float scale = strength * k;
			// white hot, tinted by the stage's color
			l.color.Set( scale * ( 0.6f + 0.4f * e.color.x ), scale * ( 0.45f + 0.35f * e.color.y ), scale * ( 0.25f + 0.25f * e.color.z ) );
			l.shadows = true;
			out.push_back( l );
		} );
	}
}
