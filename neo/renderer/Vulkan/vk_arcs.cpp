/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Electric arcs (r_vkArcs): forked discharges that jump from a sparking panel, a broken cable or a plasma hit to
// what is next to them, and light the room for the moment they last.
//
// An arc comes from one of three places, and all of them end up as a vkArcSource_t of the frame:
//
//   the level's sparking panels and cables   VK_Sparks_AddArcs(), a burst of the GPU sparks may begin with one
//   the game                                  idRenderWorld::AddArcBurst(), here VK_Arcs_AddBurst()
//   a lightning model                         idRenderModelLightning, here VK_Arcs_AddBolt()
//
//   VK_Arcs_FrontEnd()    finds where each source's arcs end, draws their shapes and makes their lights
//   VK_Arcs_AddPasses()   hands the shapes to the graphics card
//   VK_Arcs_Draw()        with the embers and sparks, as glowing quads
//   VK_Arcs_Lights()      into the light list (vk_lighting.cpp), ray traced shadows included
//
// Nothing is kept from frame to frame. A discharge is a row of strokes, STROKE_TIME long each: whether a stroke
// strikes, how bright it is and which way it forks only depends on the source's seed and on the number of the stroke,
// so every frame draws the same stroke the same way and the next stroke is a new shape. Between two strokes there
// is no arc and no light: the room goes dark again, which is what makes it read as a flash.
//
// Where to start a change:
//   how an arc looks       AddArc(), ArcPath(), the segment counts
//   how it flickers        Stroke()
//   where it jumps to      FindEnds()
//   how bright the room    VK_Arcs_FrontEnd(), r_vkArcFlash
//
// Cost: CPU a few traces once per discharge and about 60 quads per arc and frame; GPU those quads and one small
// shadowed light per discharge while it strikes, at most r_vkArcLights. With r_vkArcs 0 nothing is collected.

#include <nvrhi/nvrhi.h>
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkArcs( "r_vkArcs", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"electric arcs: forked discharges at sparking panels and cables, plasma hits, breaking lamps and lightning models" );
idCVar r_vkArcSparks( "r_vkArcSparks", "0.75", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"share of the spark bursts of the level's panels and cables that begin with an arc (0 = none)", 0.0f, 1.0f );
idCVar r_vkArcReach( "r_vkArcReach", "56", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how far such an arc jumps to the next surface (units)", 8.0f, 256.0f );
idCVar r_vkArcWidth( "r_vkArcWidth", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "half width of an arc's core (units)", 0.05f, 4.0f );
idCVar r_vkArcBrightness( "r_vkArcBrightness", "8", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the arcs themselves (above 1 they reach the bloom)", 0.0f, 64.0f );
idCVar r_vkArcFlash( "r_vkArcFlash", "1.6", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the flash an arc lights the room with while it strikes (0 = none)", 0.0f, 16.0f );
idCVar r_vkArcFlashRadius( "r_vkArcFlashRadius", "260", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "how far that flash reaches (units)", 16.0f, 1024.0f );
idCVar r_vkArcLights( "r_vkArcLights", "6", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most flashes of arcs in one picture, the brightest and nearest first", 0, 32 );
idCVar r_vkArcMax( "r_vkArcMax", "24", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most discharges drawn in one picture, the nearest first", 0, 256 );

static const int	MAX_ARCS			= 4;		// of one discharge
static const int	MAIN_SEGMENTS		= 16;		// powers of two: ArcPath() halves them
static const int	BRANCH_SEGMENTS		= 8;
static const int	TWIG_SEGMENTS		= 4;
static const float	STROKE_TIME			= 0.045f;	// seconds a shape stays before the arc strikes anew
static const float	MAX_DISTANCE		= 2000.0f;	// from the eye; the last quarter fades
static const float	DETAIL_DISTANCE		= 700.0f;	// farther arcs have one branch, no twigs and no halo
static const float	MERGE_DISTANCE		= 24.0f;	// discharges this close share a light
static const float	HALO_WIDTH			= 4.0f;		// times the core's
static const float	HALO_LIGHT			= 0.22f;
static const size_t	MAX_BURSTS			= 64;
static const float	MIN_PIXELS			= 2.0f;		// half width of a main arc's core on the screen: a thinner line flickers

// what the game asked for, until it is over
typedef struct {
	const idRenderWorld *	world;
	arcBurst_t				burst;
	uint32_t				seed;
} arcPending_t;

// where the arcs of a discharge end. Found again from the seed if it is forgotten, so keeping it only saves traces.
typedef struct {
	idVec3		ends[MAX_ARCS];
	bool		grounded[MAX_ARCS];	// on a surface: bright to the end. A loose arc thins out in the air.
	int			lastFrame;
} arcEnds_t;

static struct {
	// back end
	nvrhi::BufferHandle			records, vertexes, indexes;		// records is not used: VK_GlowQuadBuffers() makes all three
	uint32_t					capacity;						// quads
	std::vector<idDrawVert>		upload;
	uint64_t					drawSerial;
	uint32_t					drawCount;

	// both ends
	std::mutex					lock;
	int							frame;			// tr.frameCount of sources
	std::vector<vkArcSource_t>	sources;
	std::vector<arcPending_t>	pending;
	int							readyFrame;		// tr.frameCount of verts and lights
	std::vector<idDrawVert>		verts;
	std::vector<vkParticleLight_t>	lights;

	// front end
	std::unordered_map<uint64_t, arcEnds_t>	ends;
} vkarc;

/*
================================================================================================

	Collecting the sources

================================================================================================
*/

/*
====================
VK_Arcs_Wanted
====================
*/
static bool VK_Arcs_Wanted( void ) {
	return r_vkArcs.GetBool() && VK_IsActive() && tr.viewDef && !tr.viewDef->isSubview;
}

/*
====================
VK_Arcs_Color

	Of an arc in air, when nothing says otherwise
====================
*/
idVec3 VK_Arcs_Color( void ) {
	return idVec3( 0.5f, 0.72f, 1.0f );
}

/*
====================
VK_Arcs_AddSource
====================
*/
void VK_Arcs_AddSource( const vkArcSource_t &source ) {
	std::lock_guard<std::mutex> guard( vkarc.lock );
	if ( vkarc.frame != tr.frameCount ) {
		vkarc.frame = tr.frameCount;
		vkarc.sources.clear();
	}
	vkarc.sources.push_back( source );
}

/*
====================
PlaceSeed
====================
*/
static uint32_t PlaceSeed( const idVec3 &origin, uint32_t salt ) {
	uint32_t seed = VK_Hash( salt ^ (uint32_t)idMath::FtoiFast( origin.x * 7.0f ) );
	seed = VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( origin.y * 13.0f ) );
	return VK_Hash( seed ^ (uint32_t)idMath::FtoiFast( origin.z * 17.0f ) );
}

/*
====================
VK_Arcs_AddBurst

	idRenderWorld::AddArcBurst(). The game's thread: the burst waits for the next view of its world.
====================
*/
void VK_Arcs_AddBurst( const idRenderWorld *world, const arcBurst_t &burst ) {
	if ( !r_vkArcs.GetBool() || !VK_IsActive() ) {
		return;
	}
	arcPending_t p;
	p.world = world;
	p.burst = burst;
	if ( p.burst.dir.Normalize() == 0.0f ) {
		p.burst.dir.Set( 0.0f, 0.0f, 1.0f );
	}
	p.seed = PlaceSeed( burst.origin, (uint32_t)burst.startTime );
	if ( burst.numSparks > 0 ) {
		// electric sparks are blue, burning metal is not
		const bool cold = burst.sparkColor.z > burst.sparkColor.x;
		VK_Sparks_AddOneShot( burst.origin, p.burst.dir, burst.sparkColor, burst.numSparks, burst.sparkSpeed > 0.0f ? burst.sparkSpeed : 160.0f,
			burst.crawl ? 75.0f : 40.0f, cold, burst.startTime * 0.001f );
	}
	if ( burst.numArcs <= 0 || burst.duration <= 0 ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkarc.lock );
	if ( vkarc.pending.size() >= MAX_BURSTS ) {
		vkarc.pending.erase( vkarc.pending.begin() );
	}
	vkarc.pending.push_back( p );
}

/*
====================
VK_Arcs_AddBolt

	A lightning model in view. From its entity:

	  origin                      where the arc starts
	  SHADERPARM_BEAM_END_X/Y/Z   where it ends, in the world. All zero: it jumps to the surfaces next to it, along the
	                              entity's forward axis, as far as SHADERPARM_BEAM_WIDTH says ( 0 = r_vkArcReach ).
	  SHADERPARM_BEAM_WIDTH       with an end: width of the core in units ( 0 = r_vkArcWidth )
	  SHADERPARM_RED/GREEN/BLUE   tints the arc and its light, white leaves them blue-white
	  SHADERPARM_MODE             0 = strikes now and then, like a broken cable; 1 = never stops
	  SHADERPARM_DIVERSITY        tells two of them apart
====================
*/
void VK_Arcs_AddBolt( const renderEntity_t *ent, const viewDef_t *view ) {
	if ( !ent || !view || view->isSubview || !r_vkArcs.GetBool() || !VK_IsActive() ) {
		return;
	}
	vkArcSource_t s;
	memset( &s, 0, sizeof( s ) );
	s.origin = ent->origin;
	s.end.Set( ent->shaderParms[SHADERPARM_BEAM_END_X], ent->shaderParms[SHADERPARM_BEAM_END_Y], ent->shaderParms[SHADERPARM_BEAM_END_Z] );
	s.fixed = s.end != vec3_origin;
	const float size = ent->shaderParms[SHADERPARM_BEAM_WIDTH];
	if ( s.fixed ) {
		s.dir = s.end - s.origin;
		s.dir.Normalize();
		s.width = size > 0.0f ? size * 0.5f / r_vkArcWidth.GetFloat() : 1.0f;
	} else {
		s.dir = ent->axis[0];
		s.reach = size > 0.0f ? size : r_vkArcReach.GetFloat();
		s.width = 1.0f;
	}
	const idVec3 tint( ent->shaderParms[SHADERPARM_RED], ent->shaderParms[SHADERPARM_GREEN], ent->shaderParms[SHADERPARM_BLUE] );
	const idVec3 color = VK_Arcs_Color();
	s.color.Set( color.x * tint.x, color.y * tint.y, color.z * tint.z );
	s.light = 1.0f;

	const uint32_t seed = PlaceSeed( s.origin, (uint32_t)idMath::FtoiFast( ent->shaderParms[SHADERPARM_DIVERSITY] * 65535.0f ) );
	const float time = view->renderView.time * 0.001f + ent->shaderParms[SHADERPARM_TIMEOFFSET];
	uint32_t state = seed;
	if ( ent->shaderParms[SHADERPARM_MODE] != 0.0f ) {
		s.steady = true;
		s.age = Max( 0.0f, time );
		s.duration = idMath::INFINITY;
		s.seed = seed;
		s.key = ( (uint64_t)seed << 32 ) ^ 0xbull;
	} else {
		// every period of its own length holds one discharge, somewhere in its first part
		const float period = 1.2f + 2.3f * VK_RandomFloat( state );
		const float local = time + period * VK_RandomFloat( state );
		const int cycle = (int)idMath::Floor( local / period );
		state = VK_Hash( seed ^ VK_Hash( (uint32_t)cycle * 40503u ) );
		const float start = period * 0.6f * VK_RandomFloat( state );
		s.duration = 0.12f + 0.3f * VK_RandomFloat( state );
		s.age = local - cycle * period - start;
		if ( s.age < 0.0f || s.age >= s.duration ) {
			return;
		}
		s.seed = state;
		s.key = ( (uint64_t)seed << 32 ) ^ ( (uint64_t)(uint32_t)cycle << 4 ) ^ 0xcull;
	}
	s.numArcs = s.fixed ? 1 + (int)( VK_RandomFloat( state ) * 1.4f ) : 1 + (int)( VK_RandomFloat( state ) * 2.99f );
	VK_Arcs_AddSource( s );
}

/*
====================
AddPending

	The game's bursts that strike in this view; those that are over go
====================
*/
static void AddPending( const viewDef_t *view, std::vector<vkArcSource_t> &sources ) {
	const float now = view->renderView.time * 0.001f;
	for ( size_t i = 0; i < vkarc.pending.size(); ) {
		const arcPending_t &p = vkarc.pending[i];
		if ( p.world != view->renderWorld ) {
			i++;
			continue;
		}
		const arcBurst_t &b = p.burst;
		const float age = now - b.startTime * 0.001f;
		// over, or a loaded game went back in time
		if ( age >= b.duration * 0.001f || age < -1.0f ) {
			vkarc.pending.erase( vkarc.pending.begin() + i );
			continue;
		}
		i++;
		if ( age < 0.0f ) {
			continue;
		}
		vkArcSource_t s;
		memset( &s, 0, sizeof( s ) );
		s.key = ( (uint64_t)p.seed << 32 ) ^ ( (uint64_t)(uint32_t)b.startTime << 4 ) ^ 0xdull;
		s.origin = b.origin;
		s.dir = b.dir;
		s.color = b.color;
		s.reach = b.reach;
		s.width = 1.0f;
		s.light = b.light;
		s.age = age;
		s.duration = b.duration * 0.001f;
		s.numArcs = Min( b.numArcs, MAX_ARCS );
		s.seed = p.seed;
		s.crawl = b.crawl;
		sources.push_back( s );
	}
}

/*
================================================================================================

	The shape of an arc

================================================================================================
*/

/*
====================
RandomDirection
====================
*/
static idVec3 RandomDirection( uint32_t &state ) {
	const float z = 2.0f * VK_RandomFloat( state ) - 1.0f;
	const float r = idMath::Sqrt( Max( 0.0f, 1.0f - z * z ) );
	const float a = idMath::TWO_PI * VK_RandomFloat( state );
	return idVec3( r * idMath::Cos( a ), r * idMath::Sin( a ), z );
}

/*
====================
Stroke

	How bright the discharge is at its age, 0 between two strokes; shape is the seed of the stroke's forks
====================
*/
static float Stroke( const vkArcSource_t &s, uint32_t &shape ) {
	if ( s.age < 0.0f || s.age >= s.duration ) {
		return 0.0f;
	}
	const float strokes = s.age / STROKE_TIME;
	const int stroke = (int)strokes;
	uint32_t state = VK_Hash( s.seed ^ VK_Hash( (uint32_t)stroke * 2654435761u + 17u ) );
	shape = state;
	const float chance = VK_RandomFloat( state );
	const float level = VK_RandomFloat( state );
	// the first stroke always strikes. Later ones leave gaps, more of them as the discharge dies
	const float density = s.steady ? 0.85f : 1.0f - 0.65f * ( s.age / s.duration );
	if ( stroke > 0 && chance > density ) {
		return 0.0f;
	}
	return ( 0.55f + 0.45f * level ) * ( 1.0f - 0.5f * ( strokes - stroke ) );
}

/*
====================
ArcPath

	A crooked way between two points: the middle of every stretch is pushed aside, by half as much each time the
	stretches halve
====================
*/
static void ArcPath( const idVec3 &from, const idVec3 &to, float sway, uint32_t &state, idVec3 *points, int segments ) {
	points[0] = from;
	points[segments] = to;
	float push = ( to - from ).Length() * sway;
	for ( int step = segments / 2; step >= 1; step /= 2 ) {
		for ( int i = step; i < segments; i += step * 2 ) {
			points[i] = ( points[i - step] + points[i + step] ) * 0.5f + RandomDirection( state ) * ( push * VK_RandomFloat( state ) );
		}
		push *= 0.6f;
	}
}

/*
====================
AddRibbon

	Quads along a path that face the eye, in the vertex order of VK_GlowQuadBuffers(). Width and light run from their
	values at the start to those at the tip. Only the middle of the capsule picture is used: its round ends would
	make a bead at every joint. No part gets thinner on the screen than thinnest, which is a half width per unit of
	distance: a shape that lasts three frames and is thinner than a pixel is lost in the anti-aliasing.
====================
*/
static void AddRibbon( std::vector<idDrawVert> &verts, const idVec3 *points, int segments, const idVec3 &eye, float thinnest,
					   float width, float tipWidth, const idVec3 &color, float light, float tipLight ) {
	idVec3 lastSide( 0.0f, 0.0f, 1.0f );
	idDrawVert edge[2], lastEdge[2];
	for ( int i = 0; i <= segments; i++ ) {
		const idVec3 along = points[Min( i + 1, segments )] - points[Max( i - 1, 0 )];
		idVec3 side = along.Cross( eye - points[i] );
		if ( side.Normalize() < 1e-6f ) {
			side = lastSide;	// seen from its end
		}
		lastSide = side;
		const float f = (float)i / segments;
		float w = width + ( tipWidth - width ) * f;
		const float l = light + ( tipLight - light ) * f;
		w = Max( w, thinnest * ( eye - points[i] ).Length() );
		const byte c[4] = {
			(byte)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.x * l ) * 255.0f ),
			(byte)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.y * l ) * 255.0f ),
			(byte)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.z * l ) * 255.0f ),
			255
		};
		for ( int j = 0; j < 2; j++ ) {
			edge[j].Clear();
			edge[j].xyz = points[i] + side * ( j ? w : -w );
			edge[j].st.Set( (float)j, 0.5f );
			memcpy( edge[j].color, c, sizeof( c ) );
		}
		if ( i > 0 ) {
			verts.push_back( lastEdge[0] );
			verts.push_back( lastEdge[1] );
			verts.push_back( edge[0] );
			verts.push_back( edge[1] );
		}
		lastEdge[0] = edge[0];
		lastEdge[1] = edge[1];
	}
}

/*
====================
AddArc

	One arc of a stroke: its main way, the branches that leave it and their twigs
====================
*/
static void AddArc( std::vector<idDrawVert> &verts, const idVec3 &from, const idVec3 &to, bool grounded, uint32_t state,
					const idVec3 &eye, float thinnest, float width, const idVec3 &color, float light, bool detail ) {
	const idVec3 delta = to - from;
	const float length = delta.Length();
	if ( length < 1.0f ) {
		return;
	}
	const idVec3 dir = delta * ( 1.0f / length );
	// white hot inside, its color around it
	const idVec3 core = color * 0.45f + idVec3( 0.55f, 0.55f, 0.55f );
	const float tip = grounded ? 1.0f : 0.25f;

	idVec3 main[MAIN_SEGMENTS + 1];
	ArcPath( from, to, grounded ? 0.16f : 0.22f, state, main, MAIN_SEGMENTS );
	if ( detail ) {
		AddRibbon( verts, main, MAIN_SEGMENTS, eye, thinnest * HALO_WIDTH, width * HALO_WIDTH, width * HALO_WIDTH * tip, color, light * HALO_LIGHT, light * HALO_LIGHT * tip );
	}
	AddRibbon( verts, main, MAIN_SEGMENTS, eye, thinnest, width, width * tip, core, light, light * tip );

	const int branches = detail ? 2 + (int)( VK_RandomFloat( state ) * 2.99f ) : 1;
	for ( int b = 0; b < branches; b++ ) {
		const int at = 2 + (int)( VK_RandomFloat( state ) * ( MAIN_SEGMENTS - 5 ) );
		idVec3 way = dir * 0.7f + RandomDirection( state ) * 0.75f;
		way.Normalize();
		// shorter the later it leaves
		const float reach = length * ( ( 1.0f - (float)at / MAIN_SEGMENTS ) * ( 0.35f + 0.45f * VK_RandomFloat( state ) ) + 0.08f );
		idVec3 branch[BRANCH_SEGMENTS + 1];
		ArcPath( main[at], main[at] + way * reach, 0.2f, state, branch, BRANCH_SEGMENTS );
		AddRibbon( verts, branch, BRANCH_SEGMENTS, eye, thinnest, width * 0.7f, width * 0.3f, core, light * 0.8f, light * 0.3f );
		if ( !detail || VK_RandomFloat( state ) > 0.6f ) {
			continue;
		}
		const int from2 = 2 + (int)( VK_RandomFloat( state ) * ( BRANCH_SEGMENTS - 4 ) );
		idVec3 way2 = way * 0.6f + RandomDirection( state ) * 0.8f;
		way2.Normalize();
		idVec3 twig[TWIG_SEGMENTS + 1];
		ArcPath( branch[from2], branch[from2] + way2 * ( reach * ( 0.3f + 0.2f * VK_RandomFloat( state ) ) ), 0.2f, state, twig, TWIG_SEGMENTS );
		AddRibbon( verts, twig, TWIG_SEGMENTS, eye, thinnest * 0.8f, width * 0.45f, width * 0.2f, core, light * 0.55f, light * 0.2f );
	}
}

/*
================================================================================================

	Where it jumps to

================================================================================================
*/

/*
====================
FindEnds

	An arc takes the nearest way to ground: a few directions are tried and the first that meets a surface within
	reach wins. If none does, the arc ends in the air, shorter. Arcs that crawl stay on the surface they start from.
====================
*/
static const arcEnds_t &FindEnds( const idRenderWorldLocal *world, const vkArcSource_t &s ) {
	arcEnds_t &e = vkarc.ends[s.key];
	if ( e.lastFrame ) {
		e.lastFrame = tr.frameCount;
		return e;
	}
	e.lastFrame = tr.frameCount;
	uint32_t state = VK_Hash( s.seed ^ 0xa5c3e1u );
	for ( int i = 0; i < MAX_ARCS; i++ ) {
		e.ends[i] = s.end;
		e.grounded[i] = true;
		if ( s.fixed ) {
			continue;
		}
		e.grounded[i] = false;
		idVec3 way, point, normal;
		for ( int attempt = 0; attempt < 3 && !e.grounded[i]; attempt++ ) {
			way = RandomDirection( state );
			if ( s.crawl ) {
				way -= s.dir * ( way * s.dir );
			} else {
				way += s.dir * 0.7f;
			}
			if ( way.Normalize() < 1e-4f ) {
				continue;
			}
			const float reach = s.reach * ( s.crawl ? 0.5f + 0.5f * VK_RandomFloat( state ) : 1.0f );
			e.ends[i] = s.origin + way * reach;
			if ( VK_SparkLights_Trace( world, s.origin, e.ends[i], point, normal ) ) {
				e.ends[i] = point + normal * 0.3f;
				e.grounded[i] = true;
			} else if ( s.crawl ) {
				e.ends[i] -= s.dir * 1.5f;		// back down onto the surface that the burst stands off
				e.grounded[i] = true;
			}
		}
		if ( !e.grounded[i] ) {
			e.ends[i] = s.origin + way * ( s.reach * ( 0.35f + 0.25f * VK_RandomFloat( state ) ) );
		}
	}
	return e;
}

/*
================================================================================================

	Front end

================================================================================================
*/

/*
====================
VK_Arcs_FrontEnd

	The main view, after its models are made
====================
*/
void VK_Arcs_FrontEnd( const viewDef_t *view ) {
	if ( !VK_Arcs_Wanted() ) {
		return;
	}
	VK_Sparks_AddArcs( r_vkArcSparks.GetFloat(), r_vkArcReach.GetFloat() );

	// one front end at a time: these keep their memory between frames
	static std::vector<vkArcSource_t> sources;
	static std::vector<idDrawVert> verts;
	static std::vector<vkParticleLight_t> lights;
	sources.clear();
	verts.clear();
	lights.clear();
	{
		std::lock_guard<std::mutex> guard( vkarc.lock );
		if ( vkarc.frame == tr.frameCount ) {
			sources.swap( vkarc.sources );
		}
		AddPending( view, sources );
	}

	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( view->renderWorld );
	const idVec3 &eye = view->renderView.vieworg;
	std::sort( sources.begin(), sources.end(), [&eye]( const vkArcSource_t &a, const vkArcSource_t &b ) {
		return ( a.origin - eye ).LengthSqr() < ( b.origin - eye ).LengthSqr();
	} );
	if ( sources.size() > (size_t)r_vkArcMax.GetInteger() ) {
		sources.resize( (size_t)r_vkArcMax.GetInteger() );
	}

	const float width = r_vkArcWidth.GetFloat();
	const float flash = r_vkArcFlash.GetFloat();
	// the size of a pixel, one unit away
	const float pixel = 2.0f * idMath::Tan( DEG2RAD( view->renderView.fov_x ) * 0.5f ) / Max( 1, view->viewport.x2 - view->viewport.x1 + 1 );
	for ( const vkArcSource_t &s : sources ) {
		const float distance = ( s.origin - eye ).Length();
		uint32_t shape = 0;
		const float level = Stroke( s, shape ) * idMath::ClampFloat( 0.0f, 1.0f, ( MAX_DISTANCE - distance ) / ( 0.25f * MAX_DISTANCE ) );
		if ( level <= 0.0f ) {
			continue;
		}
		const arcEnds_t &ends = FindEnds( world, s );
		for ( int i = 0; i < s.numArcs && i < MAX_ARCS; i++ ) {
			AddArc( verts, s.origin, ends.ends[i], ends.grounded[i], VK_Hash( shape + (uint32_t)i * 7919u ), eye, MIN_PIXELS * pixel, width * s.width, s.color,
					level * ( ends.grounded[i] ? 1.0f : 0.7f ), distance < DETAIL_DISTANCE );
		}

		const float bright = flash * s.light * level;
		if ( bright < 0.01f ) {
			continue;
		}
		vkParticleLight_t light;
		// off the surface the arc starts on; a bolt between two points lights from its middle
		light.origin = s.fixed ? ( s.origin + s.end ) * 0.5f : s.origin + ( s.crawl ? s.dir * 6.0f : ( ends.ends[0] - s.origin ) * 0.3f );
		light.radius = r_vkArcFlashRadius.GetFloat() * Min( 1.0f, 0.5f + 0.5f * s.light );		// a weak one doesn't reach as far
		light.color = s.color * bright;
		light.shadows = true;
		bool merged = false;
		for ( vkParticleLight_t &other : lights ) {
			if ( ( other.origin - light.origin ).LengthSqr() < Square( MERGE_DISTANCE ) ) {
				// as bright as the brighter of them: two arcs in one place are still one flash
				if ( light.color.z > other.color.z ) {
					other = light;
				}
				merged = true;
				break;
			}
		}
		if ( !merged ) {
			lights.push_back( light );
		}
	}

	if ( vkarc.ends.size() > 256 ) {
		for ( auto it = vkarc.ends.begin(); it != vkarc.ends.end(); ) {
			it = it->second.lastFrame < tr.frameCount - 30 ? vkarc.ends.erase( it ) : std::next( it );
		}
	}
	const size_t most = (size_t)r_vkArcLights.GetInteger();
	if ( lights.size() > most ) {
		std::sort( lights.begin(), lights.end(), [&eye]( const vkParticleLight_t &a, const vkParticleLight_t &b ) {
			return a.color.z * ( b.origin - eye ).LengthSqr() > b.color.z * ( a.origin - eye ).LengthSqr();
		} );
		lights.resize( most );
	}

	std::lock_guard<std::mutex> guard( vkarc.lock );
	vkarc.readyFrame = tr.frameCount;
	vkarc.verts.swap( verts );
	vkarc.lights.swap( lights );
}

/*
================================================================================================

	Back end

================================================================================================
*/

/*
====================
VK_Arcs_Init
====================
*/
void VK_Arcs_Init( void ) {
	vkarc.records = vkarc.vertexes = vkarc.indexes = nullptr;
	vkarc.capacity = 0;
	vkarc.drawSerial = 0;
	vkarc.drawCount = 0;
}

/*
====================
VK_Arcs_Shutdown
====================
*/
void VK_Arcs_Shutdown( void ) {
	VK_Arcs_Init();
	vkarc.upload.clear();
	std::lock_guard<std::mutex> guard( vkarc.lock );
	vkarc.sources.clear();
	vkarc.pending.clear();
	vkarc.verts.clear();
	vkarc.lights.clear();
	vkarc.frame = vkarc.readyFrame = -1;
}

/*
====================
VK_Arcs_Pass
====================
*/
static void VK_Arcs_Pass( nvrhi::ICommandList *cmd, void * ) {
	cmd->writeBuffer( vkarc.vertexes, vkarc.upload.data(), vkarc.upload.size() * sizeof( idDrawVert ) );
}

/*
====================
VK_Arcs_AddPasses

	The main view: this frame's quads go to the graphics card
====================
*/
void VK_Arcs_AddPasses( const viewDef_t *view ) {
	vkarc.drawCount = 0;
	if ( !r_vkArcs.GetBool() || !VK_Backend_IsHistoryView() ) {
		return;
	}
	{
		std::lock_guard<std::mutex> guard( vkarc.lock );
		if ( vkarc.readyFrame != backEnd.frameCount || vkarc.verts.empty() ) {
			return;
		}
		vkarc.upload = vkarc.verts;
	}
	const uint32_t quads = (uint32_t)( vkarc.upload.size() / 4 );
	if ( !vkarc.vertexes || vkarc.capacity < quads ) {
		uint32_t capacity = 1024;
		while ( capacity < quads ) {
			capacity *= 2;
		}
		vkarc.capacity = 0;
		if ( !VK_GlowQuadBuffers( capacity, 16, "arc", vkarc.records, vkarc.vertexes, vkarc.indexes ) ) {
			return;
		}
		vkarc.capacity = capacity;
	}
	VK_Graph_AddPass( "arcs", VKQ_GRAPHICS, VK_Arcs_Pass, NULL );
	vkarc.drawSerial = vkr.frameSerial;
	vkarc.drawCount = quads;
}

/*
====================
VK_Arcs_Draw
====================
*/
void VK_Arcs_Draw( void ) {
	if ( vkarc.drawCount == 0 || vkarc.drawSerial != vkr.frameSerial || !VK_Backend_IsHistoryView() ) {
		return;
	}
	VK_Backend_DrawGlowQuads( vkarc.vertexes, vkarc.indexes, vkarc.drawCount * 6, VK_GlowCapsule(), r_vkArcBrightness.GetFloat() );
}

/*
====================
VK_Arcs_Lights
====================
*/
void VK_Arcs_Lights( std::vector<vkParticleLight_t> &out ) {
	if ( !r_vkArcs.GetBool() ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkarc.lock );
	if ( vkarc.readyFrame == backEnd.frameCount ) {
		out.insert( out.end(), vkarc.lights.begin(), vkarc.lights.end() );
	}
}
