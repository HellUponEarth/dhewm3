/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The orange light that flying sparks cast (r_vkSparkGlow).
//
// Doom 3 lights a spark effect with one lamp at the broken panel for half a second, while the sparks fly for
// more than a second and land somewhere else. Here a few sparks of every effect, its leaders, carry a small
// light each: along their flight, on the wall, door or floor they bounce off, until they have cooled down.
//
//   sparks of particle models   VK_SparkLights_BeginStage() and _AddParticle(), from idRenderModelPrt
//   sparks of the game's smoke  VK_SparkLights_AddSmoke(), from idParticleStage (bullets on metal)
//   sparks made on the GPU      VK_Sparks_AddLeaders(), from vk_sparks.cpp
//   VK_SparkLights_FrontEnd()   flies the leaders on by one frame and makes the frame's lights
//   VK_SparkLights_Lights()     hands them to the light list (vk_lighting.cpp), ray traced shadows included
//
// The sparks on screen bounce on the GPU, which the CPU can't read back in time. So a leader is flown a second
// time here, from the same launch, with one trace per frame. After its first bounce it can drift a little away
// from the spark it stands for, which nobody can tell among dozens of them.
//
// Cost: CPU one trace per leader and frame; GPU one small shadowed light per group of leaders, at most
// r_vkSparkGlowLights, and only while sparks fly. With r_vkSparkGlow 0 nothing is collected, flown or lit.

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_particles.h"

idCVar r_vkSparkGlow( "r_vkSparkGlow", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the orange light that flying sparks cast on walls, doors and floors (0 = none)", 0.0f, 10.0f );
idCVar r_vkSparkGlowRadius( "r_vkSparkGlowRadius", "110", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far that light reaches (units)", 16.0f, 512.0f );
idCVar r_vkSparkGlowLights( "r_vkSparkGlowLights", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most lights of flying sparks in one picture, the brightest and nearest first", 0, 64 );

extern idCVar r_vkParticleBounce;
extern idCVar r_vkParticleFriction;

static const int	MAX_LEADERS			= 6;		// of one stage or burst
static const int	SPARKS_PER_LEADER	= 12;
static const float	MIN_SPEED			= 40.0f;	// slower "sparks" are glows and drips that go nowhere
static const float	MAX_DISTANCE		= 1500.0f;	// from the eye; the last quarter fades
static const float	MERGE_DISTANCE		= 16.0f;	// leaders this close share a light: at the launch all of them do
static const float	HOVER				= 12.0f;	// a light in the wall's own plane would not light the wall
static const float	LONGEST_STEP		= 0.05f;	// seconds of flight per trace
static const int	MAX_STEPS			= 24;		// for a leader first seen in the middle of its flight
static const float	LEADER_LIGHT		= 0.4f;		// of a dozen sparks. The levels are nearly black, a brighter light floods the room
static const int	BOX_TRIANGLES		= 2000;		// a denser surface is traced as its box: remade doors have 100,000

typedef struct {
	idVec3		origin;
	idVec3		velocity;
	idVec3		normal;			// of the last surface hit
	float		age;
	float		hitAge;			// negative before the first bounce: the particle stage still says where the spark is
	bool		resting;
	int			lastFrame;
} sparkFlight_t;

static struct {
	std::mutex									lock;	// particle models may be made on several threads
	int											frame;	// tr.frameCount of leaders and lights
	std::vector<vkSparkLeader_t>				leaders;
	std::vector<vkParticleLight_t>				lights;
	std::unordered_map<uint64_t, sparkFlight_t>	flights;
} vksl;

/*
====================
SparkKey
====================
*/
static uint64_t SparkKey( const void *owner, uint32_t a, uint32_t b, uint32_t c ) {
	uint64_t h = 1469598103934665603ull;
	const uint64_t words[4] = { (uint64_t)(uintptr_t)owner, a, b, c };
	for ( uint64_t w : words ) {
		h = ( h ^ w ) * 1099511628211ull;
	}
	return h;
}

/*
================================================================================================

	Collecting the leaders

================================================================================================
*/

/*
====================
VK_SparkLights_Wanted
====================
*/
bool VK_SparkLights_Wanted( void ) {
	return r_vkSparkGlow.GetFloat() > 0.0f && r_vkSparkGlowLights.GetInteger() > 0 && VK_IsActive()
		&& tr.viewDef && !tr.viewDef->isSubview;
}

/*
====================
SparkIsHot

	The light of a spark: white hot metal cools to orange and red. Blue and green "sparks" (plasma, the BFG) belong to
	effects that have a light of their own.
====================
*/
static bool SparkIsHot( const idVec4 &color ) {
	return color.x > 0.0f && color.x >= color.y && color.y >= color.z;
}

/*
====================
SparkStage
====================
*/
static bool SparkStage( const idParticleStage *stage, const renderEntity_t *ent ) {
	if ( !stage->material || !ent || ent->weaponDepthHack || stage->customPathType != PPATH_STANDARD ) {
		return false;
	}
	if ( Max( idMath::Fabs( stage->speed.from ), idMath::Fabs( stage->speed.to ) ) < MIN_SPEED ) {
		return false;
	}
	const char *name = stage->material->GetName();
	// flamesparks rise from fires, which light the room themselves
	if ( idStr::FindText( name, "spark", false ) < 0 || idStr::FindText( name, "flamespark", false ) >= 0 ) {
		return false;
	}
	return stage->entityColor || SparkIsHot( stage->color );
}

/*
====================
LeaderStride
====================
*/
static int LeaderStride( int sparks ) {
	const int leaders = idMath::ClampInt( 1, MAX_LEADERS, sparks / SPARKS_PER_LEADER );
	return Max( 1, sparks / leaders );
}

/*
====================
AddParticleLeader
====================
*/
static void AddParticleLeader( const idParticleStage *stage, const particleGen_t *g, int sparks, uint64_t key ) {
	vkSparkLeader_t l;
	l.key = key;
	l.stage = stage;
	l.gen = *g;
	l.gen.random = g->originalRandom;
	l.origin = g->renderEnt->origin;
	l.axis = g->renderEnt->axis;
	l.velocity.Zero();
	// ParticleOrigin() adds gravity * age^2: an acceleration of twice the gravity
	l.accel = stage->worldGravity ? idVec3( 0.0f, 0.0f, -2.0f * stage->gravity ) : l.axis[2] * ( -2.0f * stage->gravity );
	l.age = g->age;
	l.life = stage->particleLife;
	l.sparks = sparks;
	VK_SparkLights_AddLeader( l );
}

/*
====================
VK_SparkLights_AddLeader
====================
*/
void VK_SparkLights_AddLeader( const vkSparkLeader_t &leader ) {
	std::lock_guard<std::mutex> guard( vksl.lock );
	if ( vksl.frame != tr.frameCount ) {
		vksl.frame = tr.frameCount;
		vksl.leaders.clear();
		vksl.lights.clear();
	}
	vksl.leaders.push_back( leader );
}

/*
====================
VK_SparkLights_BeginStage
====================
*/
int VK_SparkLights_BeginStage( const idParticleStage *stage, const renderEntity_t *ent ) {
	return VK_SparkLights_Wanted() && SparkStage( stage, ent ) ? LeaderStride( stage->totalParticles ) : 0;
}

/*
====================
VK_SparkLights_AddParticle
====================
*/
void VK_SparkLights_AddParticle( int stride, const idParticleStage *stage, int stageNum, const particleGen_t *g, int cycle ) {
	if ( g->index % stride || g->index / stride >= MAX_LEADERS ) {
		return;
	}
	const uint32_t started = (uint32_t)idMath::FtoiFast( g->renderEnt->shaderParms[SHADERPARM_TIMEOFFSET] * 1000.0f );
	AddParticleLeader( stage, g, stride, SparkKey( g->renderEnt, (uint32_t)( stageNum * 4096 + g->index ), (uint32_t)cycle, started ) );
}

/*
====================
VK_SparkLights_AddSmoke
====================
*/
void VK_SparkLights_AddSmoke( const idParticleStage *stage, const particleGen_t *g ) {
	if ( !VK_SparkLights_Wanted() || !g->renderEnt || !g->renderEnt->hModel || !SparkStage( stage, g->renderEnt ) ) {
		return;
	}
	if ( idStr::Cmp( g->renderEnt->hModel->Name(), "_SmokeParticle_Snapshot_" ) ) {
		return;		// a particle model, which adds its own leaders
	}
	// a bullet throws only two sparks a stage, and the game may leave out the first: each of so few is a leader
	const bool few = stage->totalParticles <= 4;
	const int stride = few ? 1 : LeaderStride( stage->totalParticles );
	if ( g->index % stride ) {
		return;
	}
	uint32_t place[3];
	memcpy( place, &g->origin, sizeof( place ) );
	const uint32_t seed = (uint32_t)g->originalRandom.GetSeed();
	AddParticleLeader( stage, g, few ? stage->totalParticles : stride, SparkKey( stage, place[0] ^ ( place[1] << 1 ), place[2] ^ ( seed << 1 ), (uint32_t)g->index ) );
}

/*
================================================================================================

	Flying them

================================================================================================
*/

/*
====================
VK_SparkLights_Trace

	The first surface of the level, a door or another solid thing between two points
====================
*/
bool VK_SparkLights_Trace( const idRenderWorldLocal *world, const idVec3 &start, const idVec3 &end, idVec3 &point, idVec3 &normal ) {
	const idVec3 delta = end - start;
	float fraction = 1.0f;

	// the walls. A fraction of 0 is a panel's sparks that start inside of its wall: they come out first
	modelTrace_t trace;
	if ( world->FastWorldTrace( trace, start, end ) && trace.fraction > 0.0f ) {
		fraction = trace.fraction;
		normal = trace.normal * delta > 0.0f ? -trace.normal : trace.normal;
	}

	idBounds path( start );
	path.AddPoint( end );
	int areas[16];
	const int numAreas = world->BoundsInAreas( path, areas, 16 );
	for ( int i = 0; i < numAreas; i++ ) {
		const portalArea_t *area = &world->portalAreas[areas[i]];
		for ( const areaReference_t *ref = area->entityRefs.areaNext; ref != &area->entityRefs; ref = ref->areaNext ) {
			const renderEntity_t &ent = ref->entity->parms;
			const idRenderModel *model = ent.hModel;
			if ( !model || model->IsDynamicModel() != DM_STATIC || model->IsStaticWorldModel() ) {
				continue;
			}
			idBounds bounds;
			bounds.FromTransformedBounds( model->Bounds( &ent ), ent.origin, ent.axis );
			if ( !path.IntersectsBounds( bounds ) ) {
				continue;
			}
			const idMat3 toLocal = ent.axis.Transpose();
			const idVec3 localStart = ( start - ent.origin ) * toLocal;
			const idVec3 localEnd = ( end - ent.origin ) * toLocal;
			const idVec3 localDelta = localEnd - localStart;
			for ( int j = 0; j < model->NumSurfaces(); j++ ) {
				const modelSurface_t *surf = model->Surface( j );
				const srfTriangles_t *tri = surf->geometry;
				if ( !tri || !surf->shader || surf->shader->Coverage() == MC_TRANSLUCENT
					|| !tri->bounds.Expand( 0.5f ).LineIntersection( localStart, localEnd ) ) {
					continue;
				}
				if ( tri->numIndexes <= BOX_TRIANGLES * 3 ) {
					const localTrace_t hit = R_LocalTrace( localStart, localEnd, 0.0f, tri );
					if ( hit.fraction < fraction ) {
						fraction = hit.fraction;
						normal = hit.normal * ent.axis;
					}
					continue;
				}
				// the box: where the path comes into it, and through which side
				if ( tri->bounds.ContainsPoint( localStart ) ) {
					continue;
				}
				float enter = 0.0f, leave = 1.0f;
				int side = -1;
				for ( int a = 0; a < 3; a++ ) {
					if ( idMath::Fabs( localDelta[a] ) < 1e-6f ) {
						if ( localStart[a] < tri->bounds[0][a] || localStart[a] > tri->bounds[1][a] ) {
							leave = -1.0f;
						}
						continue;
					}
					float t0 = ( tri->bounds[0][a] - localStart[a] ) / localDelta[a];
					float t1 = ( tri->bounds[1][a] - localStart[a] ) / localDelta[a];
					if ( t0 > t1 ) {
						idSwap( t0, t1 );
					}
					if ( t0 > enter ) {
						enter = t0;
						side = a;
					}
					leave = Min( leave, t1 );
				}
				if ( side >= 0 && enter <= leave && enter < fraction ) {
					fraction = enter;
					idVec3 n( 0.0f, 0.0f, 0.0f );
					n[side] = localDelta[side] > 0.0f ? -1.0f : 1.0f;
					normal = n * ent.axis;
				}
			}
		}
	}
	if ( fraction >= 1.0f ) {
		return false;
	}
	normal.Normalize();
	point = start + delta * fraction;
	return true;
}

/*
====================
FreeFlight

	Where the spark would be if nothing were in its way
====================
*/
static idVec3 FreeFlight( const vkSparkLeader_t &l, float age ) {
	if ( !l.stage ) {
		return l.origin + l.velocity * age + l.accel * ( 0.5f * age * age );
	}
	particleGen_t g = l.gen;
	g.age = age;
	g.frac = age / l.life;
	idVec3 p;
	l.stage->ParticleOrigin( &g, p );
	return l.origin + p * l.axis;
}

/*
====================
FlyLeader
====================
*/
static void FlyLeader( const idRenderWorldLocal *world, const vkSparkLeader_t &l, sparkFlight_t &f ) {
	const float bounce = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleBounce.GetFloat() );
	const float friction = idMath::ClampFloat( 0.0f, 1.0f, r_vkParticleFriction.GetFloat() );
	for ( int i = 0; i < MAX_STEPS && !f.resting && f.age < l.age; i++ ) {
		const float dt = Min( LONGEST_STEP, l.age - f.age );
		idVec3 next;
		if ( f.hitAge < 0.0f ) {
			next = FreeFlight( l, f.age + dt );
			f.velocity = ( next - f.origin ) * ( 1.0f / dt );
		} else {
			next = f.origin + f.velocity * dt + l.accel * ( 0.5f * dt * dt );
			f.velocity += l.accel * dt;
		}
		f.age += dt;
		idVec3 point, normal;
		if ( !VK_SparkLights_Trace( world, f.origin, next, point, normal ) ) {
			f.origin = next;
			continue;
		}
		// the speed into the surface turns round and shrinks, the speed along it rubs off
		const idVec3 into = normal * ( f.velocity * normal );
		f.velocity = ( f.velocity - into ) * ( 1.0f - friction ) - into * bounce;
		f.origin = point + normal * 0.5f;
		f.normal = normal;
		if ( f.hitAge < 0.0f ) {
			f.hitAge = f.age;
		}
		f.resting = f.velocity.LengthSqr() < Square( 20.0f ) && normal.z > 0.7f;
	}
	f.age = l.age;
}

/*
================================================================================================

	Their lights

================================================================================================
*/

/*
====================
LightLeader
====================
*/
static void LightLeader( const idRenderWorldLocal *world, const vkSparkLeader_t &l, const sparkFlight_t &f, const idVec3 &eye ) {
	const float distance = ( f.origin - eye ).Length();
	const float heat = 1.0f - idMath::ClampFloat( 0.0f, 1.0f, l.age / l.life );		// 1 at the launch, 0 when it is out
	float bright = r_vkSparkGlow.GetFloat() * LEADER_LIGHT * idMath::Sqrt( Min( l.sparks, 16 ) / 12.0f );
	bright *= idMath::ClampFloat( 0.0f, 1.0f, heat * 2.5f );
	bright *= idMath::ClampFloat( 0.0f, 1.0f, ( MAX_DISTANCE - distance ) / ( 0.25f * MAX_DISTANCE ) );
	// at the launch all leaders are in one place, next to the lamp that the effect has there
	bright *= Min( 1.0f, 0.4f + l.age * 3.0f );
	// burning metal crackles
	idRandom crackle( (int)( l.key ^ ( l.key >> 32 ) ) + idMath::FtoiFast( l.age * 30.0f ) * 7919 );
	crackle.RandomInt();
	bright *= 0.75f + 0.25f * crackle.RandomFloat();
	if ( bright < 0.004f ) {
		return;
	}

	vkParticleLight_t light;
	light.origin = f.origin;
	if ( f.hitAge >= 0.0f ) {
		// off the surface, but not into the one opposite
		const idVec3 hover = f.origin + f.normal * ( HOVER * Min( 1.0f, ( l.age - f.hitAge ) * 12.0f + 0.25f ) );
		idVec3 point, normal;
		light.origin = VK_SparkLights_Trace( world, f.origin, hover, point, normal ) ? ( f.origin + point ) * 0.5f : hover;
	}
	light.radius = r_vkSparkGlowRadius.GetFloat();
	light.color.Set( bright, bright * ( 0.4f + 0.14f * heat ), bright * ( 0.1f + 0.09f * heat ) );
	light.shadows = true;

	for ( vkParticleLight_t &other : vksl.lights ) {
		if ( ( other.origin - light.origin ).LengthSqr() < Square( MERGE_DISTANCE ) ) {
			// the middle, nearer to the brighter one
			other.origin.Lerp( other.origin, light.origin, light.color.x / ( light.color.x + other.color.x ) );
			other.color += light.color;
			return;
		}
	}
	vksl.lights.push_back( light );
}

/*
====================
VK_SparkLights_FrontEnd

	The main view, after its models are made
====================
*/
void VK_SparkLights_FrontEnd( const viewDef_t *view ) {
	if ( !VK_SparkLights_Wanted() ) {
		return;
	}
	VK_Sparks_AddLeaders();
	std::lock_guard<std::mutex> guard( vksl.lock );
	if ( vksl.frame != tr.frameCount || vksl.leaders.empty() ) {
		return;
	}
	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( view->renderWorld );
	const idVec3 &eye = view->renderView.vieworg;
	for ( const vkSparkLeader_t &l : vksl.leaders ) {
		if ( l.age <= 0.0f || l.age >= l.life ) {
			continue;
		}
		sparkFlight_t &f = vksl.flights[l.key];
		if ( f.lastFrame == tr.frameCount ) {
			continue;	// made twice in this frame
		}
		if ( !f.lastFrame || l.age < f.age ) {
			// new, or a loaded game went back in time
			f.origin = FreeFlight( l, 0.0f );
			f.velocity.Zero();
			f.normal.Zero();
			f.age = 0.0f;
			f.hitAge = -1.0f;
			f.resting = false;
		}
		f.lastFrame = tr.frameCount;
		if ( ( f.origin - eye ).LengthSqr() > Square( MAX_DISTANCE ) ) {
			continue;
		}
		FlyLeader( world, l, f );
		LightLeader( world, l, f, eye );
	}
	vksl.leaders.clear();
	if ( vksl.flights.size() > 256 ) {
		for ( auto it = vksl.flights.begin(); it != vksl.flights.end(); ) {
			it = it->second.lastFrame < tr.frameCount - 30 ? vksl.flights.erase( it ) : std::next( it );
		}
	}

	const size_t most = (size_t)r_vkSparkGlowLights.GetInteger();
	if ( vksl.lights.size() > most ) {
		std::sort( vksl.lights.begin(), vksl.lights.end(), [&eye]( const vkParticleLight_t &a, const vkParticleLight_t &b ) {
			return a.color.x * ( b.origin - eye ).LengthSqr() > b.color.x * ( a.origin - eye ).LengthSqr();
		} );
		vksl.lights.resize( most );
	}
}

/*
====================
VK_SparkLights_Lights
====================
*/
void VK_SparkLights_Lights( std::vector<vkParticleLight_t> &out ) {
	std::lock_guard<std::mutex> guard( vksl.lock );
	if ( vksl.frame == backEnd.frameCount ) {
		out.insert( out.end(), vksl.lights.begin(), vksl.lights.end() );
	}
}
