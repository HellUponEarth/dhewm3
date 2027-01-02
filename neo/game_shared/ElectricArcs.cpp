/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/RenderWorld.h"

#include "Entity.h"
#include "Game_local.h"

#include "ElectricArcs.h"

static idCVar g_arcs( "g_arcs", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"plasma hits, breaking lamps and breaking screens throw electric arcs and sparks that light the room" );

static const idVec3	PLASMA_COLOR( 0.4f, 0.7f, 1.0f );
static const idVec3	HOT_SPARKS( 1.0f, 0.8f, 0.5f );		// burning metal, the renderer cools it to orange

// A plasma gun fires eight balls a second and a fight has several of them: each burst is small, short and has few sparks.
const int	PLASMA_MSEC = 110;
const float	PLASMA_REACH = 26.0f;
const float	PLASMA_LIGHT = 0.6f;
const int	PLASMA_SPARKS = 10;

const int	BROKEN_MSEC = 1800;
const float	BROKEN_REACH = 48.0f;
const int	BROKEN_SPARKS = 36;

/*
====================
idElectricArcs::PlasmaHit
====================
*/
void idElectricArcs::PlasmaHit( const idDict &projectile, const char *projectileName, const trace_t &collision ) {
	if ( !g_arcs.GetBool() || gameRenderWorld == NULL ) {
		return;
	}
	const bool plasma = idStr::FindText( projectileName, "plasma", false ) >= 0;
	if ( !projectile.GetBool( "arcs", plasma ? "1" : "0" ) ) {
		return;
	}
	arcBurst_t burst;
	memset( &burst, 0, sizeof( burst ) );
	burst.dir = collision.c.normal;
	burst.crawl = burst.dir.LengthSqr() > 0.5f;		// one that went off in the air has no surface to run over
	if ( !burst.crawl ) {
		burst.dir.Set( 0.0f, 0.0f, 1.0f );
	}
	burst.origin = collision.endpos + burst.dir * 2.0f;
	burst.color = projectile.GetVector( "arcs_color", PLASMA_COLOR.ToString() );
	burst.sparkColor = burst.color;
	burst.reach = PLASMA_REACH;
	burst.light = PLASMA_LIGHT;
	burst.sparkSpeed = 140.0f;
	burst.numArcs = 2 + gameLocal.random.RandomInt( 2 );
	// flesh doesn't spark
	const bool flesh = collision.c.material != NULL && collision.c.material->GetSurfaceType() == SURFTYPE_FLESH;
	burst.numSparks = flesh ? 0 : PLASMA_SPARKS;
	burst.startTime = gameLocal.time;
	burst.duration = PLASMA_MSEC;
	gameRenderWorld->AddArcBurst( burst );
}

/*
====================
idElectricArcs::Broken
====================
*/
void idElectricArcs::Broken( const idVec3 &origin, const idVec3 &dir ) {
	if ( !g_arcs.GetBool() || gameRenderWorld == NULL ) {
		return;
	}
	arcBurst_t burst;
	memset( &burst, 0, sizeof( burst ) );
	burst.origin = origin;
	burst.dir = dir;
	burst.color.Set( 0.5f, 0.72f, 1.0f );
	burst.sparkColor = HOT_SPARKS;
	burst.reach = BROKEN_REACH;
	burst.light = 1.0f;
	burst.numArcs = 3;
	burst.numSparks = BROKEN_SPARKS;
	burst.startTime = gameLocal.time;
	burst.duration = BROKEN_MSEC;
	gameRenderWorld->AddArcBurst( burst );
}
