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
// What lies on the glass in front of the player's eyes: drops of water, blood that splashed there,
// and (driven by the room, see r_vkVisorFrost and r_vkVisorMist) frost and fogging. This file keeps
// the drops and paints them into one small picture; Vulkan/vk_visor.cpp draws the view through it.
//
// Where to start a change:
//  - how drops behave (slide, leave beads, merge, dry)	R_Visor_MoveDrop, R_Visor_Advance
//  - what a splash looks like							R_Visor_AddSplash
//  - what the shader gets								R_Visor_Paint (RG slope, B thickness, A blood)
//  - how it looks on screen							Vulkan/shaders/post_visor.comp
//
// The drops:
//  - a drop is a circle on the glass, in units of the view's height. Small ones stick where they
//    landed and dry up. Large ones are too heavy to stick: they run down, wander a little, swallow
//    what they touch and leave a row of beads behind, each of which takes some of their water.
//  - blood is thick. It runs a short way, slower every second, and paints a film behind it. Its
//    drops shrink into that film, and the film fades (r_vkVisorDry), so the glass is clean again
//    well within half a minute.
//  - turning the head fast pushes loose drops sideways.
//  - a circle around the crosshair takes no drops (r_vkVisorAim): a splash that would land there
//    is moved to its rim, and the shader fades what runs through it.
//
// The picture is a field of soft blobs (each drop adds a bump, the liquid is where the sum is
// high), so drops that touch flow into each other without any more work.
//
// The game adds splashes from its own thread with the visorSplash command, the renderer advances
// and paints them when it begins the view: the list of new splashes is the only thing they share.
// Nothing is saved: a loaded game starts with a clean visor.
//
// Cost: nothing while the visor is clean. Otherwise up to 256 drops, five 512 x 288 float fields
// and one 590 KB texture upload per frame.
//

#include "sys/platform.h"

#include <mutex>

#include "framework/CmdSystem.h"
#include "renderer/tr_local.h"

idCVar r_vkVisor( "r_vkVisor", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"water drops, blood, frost and fogging on the glass in front of the player's eyes. 0 = a clean view, as before" );
idCVar r_vkVisorRefract( "r_vkVisorRefract", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how strongly a drop on the visor bends the picture behind it", 0.0f, 4.0f );
idCVar r_vkVisorAim( "r_vkVisorAim", "0.1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"radius around the crosshair that the visor keeps clear, as a share of the view's height (0 = drops everywhere)", 0.0f, 0.4f );
idCVar r_vkVisorDry( "r_vkVisorDry", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how long drops and blood stay on the visor: 2 = twice as long, 0.5 = half", 0.1f, 10.0f );
// Written every frame by whoever knows the room (renderer/RoomTemperature.cpp), like r_vkFear by the game.
idCVar r_vkVisorFrost( "r_vkVisorFrost", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_NOCHEAT,
	"internal: how far ice has grown in from the rim of the visor", 0.0f, 1.0f );
idCVar r_vkVisorMist( "r_vkVisorMist", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_NOCHEAT,
	"internal: how fogged the visor is", 0.0f, 1.0f );

static const int	VISOR_MAX_DROPS			= 256;
static const int	VISOR_MAX_NEW			= 16;		// splashes waiting for the renderer
static const float	VISOR_BUMP				= 1.7f;		// a drop's bump in the field reaches this many radii
static const float	VISOR_FIELD_MOST		= 2.0f;		// the texels hold fields up to this; VISOR_EDGE in post_visor.comp is where the liquid begins
static const float	VISOR_LENS_RADIUS		= 0.02f;	// drops of this size and larger bend the picture the most

static const float	WATER_SLIDE_RADIUS		= 0.016f;	// larger drops run down
static const float	WATER_GRAVITY			= 0.9f;		// view heights per second^2, for a drop twice that size
static const float	WATER_DRAG				= 2.5f;		// per second
static const float	WATER_DRY_TIME			= 20.0f;		// seconds for a drop of the slide radius
static const float	BLOOD_SLIDE_RADIUS		= 0.014f;
static const float	BLOOD_GRAVITY			= 0.35f;
static const float	BLOOD_DRAG				= 5.0f;
static const float	BLOOD_THICKEN_TIME		= 2.5f;		// seconds until it runs half as fast
static const float	BLOOD_DRY_TIME			= 7.0f;		// seconds until a drop is only film
static const float	BLOOD_FILM_TIME			= 6.0f;		// seconds until the film has half faded
static const float	TURN_PUSH				= 0.012f;	// view heights per second per radian per second
static const float	VISOR_FILM_GONE			= 0.25f;	// film below this is under the shader's edge everywhere
static const float	MAX_STEP				= 0.05f;	// seconds: longer frames are not caught up on

typedef struct {
	idVec2		pos;			// view heights, x from 0 to the aspect ratio, y down
	idVec2		velocity;
	float		radius;
	float		age;			// seconds
	float		sinceBead;		// distance run since the last bead
	float		wander;			// phase of its sideways drift
	visorKind_t	kind;
} visorDrop_t;

typedef struct {
	visorKind_t	kind;
	float		amount;
	float		x, y;			// 0..1 across and down the view, below 0 = anywhere
	float		spread;			// view heights
} visorSplash_t;

static struct {
	visorDrop_t		drops[VISOR_MAX_DROPS];
	int				numDrops;
	float			field[VISOR_WIDTH * VISOR_HEIGHT];		// all liquid
	float			bloodField[VISOR_WIDTH * VISOR_HEIGHT];	// the blood's share of it
	float			slope[2][VISOR_WIDTH * VISOR_HEIGHT];	// which way the surface leans, weighted by the field
	float			film[VISOR_WIDTH * VISOR_HEIGHT];		// dried blood
	bool			haveFilm;
	byte			texels[VISOR_WIDTH * VISOR_HEIGHT * 4];
	bool			clean;				// texels are all "nothing"
	int				serial;				// of texels
	int				lastTime;
	idMat3			lastAxis;
	bool			haveAxis;
	idRandom2		random;

	std::mutex		newLock;			// the game thread adds, the renderer takes
	visorSplash_t	newSplashes[VISOR_MAX_NEW];
	int				numNew;
	bool			clear;
} visor;

/*
====================
R_Visor_Splash
====================
*/
void R_Visor_Splash( visorKind_t kind, float amount, float x, float y, float spread ) {
	if ( amount <= 0.0f || !r_vkVisor.GetBool() ) {
		return;
	}
	std::lock_guard<std::mutex> lock( visor.newLock );
	if ( visor.numNew >= VISOR_MAX_NEW ) {
		return;		// more than the eye could tell apart in one frame
	}
	visorSplash_t &s = visor.newSplashes[visor.numNew++];
	s.kind = kind;
	s.amount = Min( amount, 4.0f );
	s.x = x;
	s.y = y;
	s.spread = spread;
}

/*
====================
R_Visor_Clear
====================
*/
void R_Visor_Clear( void ) {
	std::lock_guard<std::mutex> lock( visor.newLock );
	visor.numNew = 0;
	visor.clear = true;
}

/*
====================
R_Visor_AddDrop
====================
*/
static visorDrop_t *R_Visor_AddDrop( visorKind_t kind, const idVec2 &pos, float radius ) {
	if ( visor.numDrops >= VISOR_MAX_DROPS ) {
		return NULL;	// a visor this wet shows no difference
	}
	visorDrop_t &drop = visor.drops[visor.numDrops++];
	drop.pos = pos;
	drop.velocity.Zero();
	drop.radius = radius;
	drop.age = 0.0f;
	drop.sinceBead = 0.0f;
	drop.wander = visor.random.RandomFloat() * idMath::TWO_PI;
	drop.kind = kind;
	return &drop;
}

/*
====================
R_Visor_OutOfAim

	Moves a point out of the circle around the crosshair
====================
*/
static void R_Visor_OutOfAim( idVec2 &pos, float radius, float aspect ) {
	const float keep = r_vkVisorAim.GetFloat() * 1.5f + radius;
	const idVec2 centre( aspect * 0.5f, 0.5f );
	idVec2 out = pos - centre;
	const float distance = out.Length();
	if ( distance >= keep ) {
		return;
	}
	if ( distance < 1e-4f ) {
		out.Set( 1.0f, 0.0f );
	} else {
		out *= 1.0f / distance;
	}
	pos = centre + out * keep;
}

/*
====================
R_Visor_AddSplash

	Water arrives as a handful of drops of all sizes. Blood arrives as a few heavy drops that were thrown
	outwards from where it hit, so they smear before they stop, and a spray of fine ones around them.
====================
*/
static void R_Visor_AddSplash( const visorSplash_t &splash, float aspect ) {
	idRandom2 &rnd = visor.random;
	idVec2 centre;
	if ( splash.x < 0.0f || splash.y < 0.0f ) {
		centre.Set( aspect * ( 0.1f + 0.8f * rnd.RandomFloat() ), 0.1f + 0.7f * rnd.RandomFloat() );
	} else {
		centre.Set( aspect * idMath::ClampFloat( 0.0f, 1.0f, splash.x ), idMath::ClampFloat( 0.0f, 1.0f, splash.y ) );
	}
	const float spread = Max( splash.spread, 0.02f );
	const bool blood = splash.kind == VISOR_BLOOD;
	const int count = idMath::Ftoi( splash.amount * ( blood ? 9.0f : 12.0f ) + rnd.RandomFloat() );
	const int heavy = blood ? Max( 1, count / 4 ) : 0;
	for ( int i = 0; i < count; i++ ) {
		// two random numbers added lean towards the middle, without a table for a real bell curve
		const float angle = rnd.RandomFloat() * idMath::TWO_PI;
		const float distance = spread * ( rnd.RandomFloat() + rnd.RandomFloat() ) * ( i < heavy ? 0.4f : 1.0f );
		float s, c;
		idMath::SinCos( angle, s, c );
		idVec2 pos = centre + idVec2( c, s ) * distance;
		float radius;
		if ( i < heavy ) {
			radius = 0.012f + 0.014f * rnd.RandomFloat();
		} else if ( blood ) {
			radius = 0.0035f + 0.0055f * Square( rnd.RandomFloat() );
		} else {
			// mostly small, now and then one that will run
			radius = 0.004f + 0.012f * Square( rnd.RandomFloat() ) + ( rnd.RandomFloat() < 0.12f ? 0.008f : 0.0f );
		}
		radius *= 0.8f + 0.2f * Min( splash.amount, 2.0f );
		R_Visor_OutOfAim( pos, radius, aspect );
		if ( pos.x < -radius || pos.x > aspect + radius || pos.y < -radius || pos.y > 1.0f + radius ) {
			continue;
		}
		visorDrop_t *drop = R_Visor_AddDrop( splash.kind, pos, radius );
		if ( drop && i < heavy ) {
			drop->velocity = idVec2( c, s ) * ( 0.25f + 0.5f * rnd.RandomFloat() ) + idVec2( 0.0f, 0.1f );
		}
	}
}

/*
====================
R_Visor_MoveDrop

	false = it is gone
====================
*/
static bool R_Visor_MoveDrop( visorDrop_t &drop, float dt, const idVec2 &turn, float aspect, float dry ) {
	const bool blood = drop.kind == VISOR_BLOOD;
	const float slideRadius = blood ? BLOOD_SLIDE_RADIUS : WATER_SLIDE_RADIUS;
	// how much heavier it is than what the glass can hold
	const float loose = idMath::ClampFloat( 0.0f, 2.5f, drop.radius / slideRadius - 1.0f );
	drop.age += dt;

	idVec2 accel( 0.0f, 0.0f );
	if ( loose > 0.0f ) {
		accel.y = ( blood ? BLOOD_GRAVITY : WATER_GRAVITY ) * loose;
		// no drop runs straight: it follows the dirt on the glass
		drop.wander += dt * ( 2.0f + 3.0f * visor.random.RandomFloat() );
		accel.x = accel.y * 0.35f * idMath::Sin( drop.wander );
		accel += turn * ( loose + 0.3f );
	}
	float drag = blood ? BLOOD_DRAG : WATER_DRAG;
	if ( blood ) {
		drag *= 1.0f + drop.age / BLOOD_THICKEN_TIME;
		accel *= 1.0f / ( 1.0f + drop.age / BLOOD_THICKEN_TIME );
	}
	drop.velocity += accel * dt;
	drop.velocity *= idMath::Exp( -drag * dt );
	if ( loose <= 0.0f && drop.velocity.LengthSqr() < Square( 0.01f ) ) {
		drop.velocity.Zero();
	}
	const idVec2 step = drop.velocity * dt;
	drop.pos += step;

	// water leaves beads behind, each takes its share
	if ( !blood ) {
		drop.sinceBead += step.Length();
		if ( drop.sinceBead > drop.radius * 1.6f && drop.radius > 0.008f ) {
			drop.sinceBead = 0.0f;
			const float bead = drop.radius * ( 0.22f + 0.2f * visor.random.RandomFloat() );
			idVec2 behind = drop.pos - drop.velocity * ( drop.radius * 1.2f / Max( drop.velocity.Length(), 1e-4f ) );
			behind.x += ( visor.random.RandomFloat() - 0.5f ) * drop.radius * 0.6f;
			if ( R_Visor_AddDrop( VISOR_WATER, behind, bead ) ) {
				drop.radius = idMath::Sqrt( Max( Square( drop.radius ) - Square( bead ), 0.0f ) );
			}
		}
	}

	// drying: small drops first, by losing surface
	const float dryTime = ( blood ? BLOOD_DRY_TIME : WATER_DRY_TIME ) * dry;
	drop.radius -= slideRadius * dt / dryTime * ( blood ? 1.0f + drop.age * 0.25f : 1.0f );
	if ( drop.radius < 0.002f ) {
		return false;
	}
	const float reach = drop.radius * VISOR_BUMP;
	return drop.pos.y < 1.0f + reach && drop.pos.x > -reach && drop.pos.x < aspect + reach && drop.pos.y > -reach;
}

/*
====================
R_Visor_Merge

	A running drop takes up what it touches
====================
*/
static void R_Visor_Merge( void ) {
	for ( int i = 0; i < visor.numDrops; i++ ) {
		visorDrop_t &a = visor.drops[i];
		if ( a.radius <= 0.0f || a.velocity.LengthSqr() < Square( 0.02f ) ) {
			continue;
		}
		for ( int j = 0; j < visor.numDrops; j++ ) {
			visorDrop_t &b = visor.drops[j];
			if ( j == i || b.radius <= 0.0f || b.radius > a.radius || ( b.pos - a.pos ).LengthSqr() > Square( ( a.radius + b.radius ) * 0.8f ) ) {
				continue;
			}
			const float areaA = Square( a.radius ), areaB = Square( b.radius );
			a.velocity *= areaA / ( areaA + areaB );
			a.radius = idMath::Sqrt( areaA + areaB );
			// water that meets blood runs red
			if ( b.kind == VISOR_BLOOD && areaB > areaA * 0.3f ) {
				a.kind = VISOR_BLOOD;
			}
			b.radius = 0.0f;	// taken out below
		}
	}
	for ( int i = visor.numDrops - 1; i >= 0; i-- ) {
		if ( visor.drops[i].radius <= 0.0f ) {
			visor.drops[i] = visor.drops[--visor.numDrops];
		}
	}
}

/*
====================
R_Visor_Advance
====================
*/
static void R_Visor_Advance( float dt, const idVec2 &turn, float aspect ) {
	const float dry = r_vkVisorDry.GetFloat();
	for ( int i = visor.numDrops - 1; i >= 0; i-- ) {
		if ( !R_Visor_MoveDrop( visor.drops[i], dt, turn, aspect, dry ) ) {
			visor.drops[i] = visor.drops[--visor.numDrops];
		}
	}
	R_Visor_Merge();
	if ( visor.haveFilm ) {
		const float keep = idMath::Pow( 0.5f, dt / ( BLOOD_FILM_TIME * dry ) );
		float most = 0.0f;
		for ( int i = 0; i < VISOR_WIDTH * VISOR_HEIGHT; i++ ) {
			visor.film[i] *= keep;
			most = Max( most, visor.film[i] );
		}
		if ( most < VISOR_FILM_GONE ) {
			memset( visor.film, 0, sizeof( visor.film ) );
			visor.haveFilm = false;
		}
	}
}

/*
====================
R_Visor_Paint

	The drops into the fields, the fields into texels: RG = which way the liquid's surface leans (128 = flat), B = the
	field of all liquid, A = the field of the blood, film included. The shader draws the liquid's edge where a field
	crosses VISOR_EDGE: between texels the field is still smooth, so small drops stay round, which an edge drawn here
	would not.
====================
*/
static void R_Visor_Paint( float aspect ) {
	if ( visor.numDrops == 0 && !visor.haveFilm ) {
		if ( !visor.clean ) {
			for ( int i = 0; i < VISOR_WIDTH * VISOR_HEIGHT; i++ ) {
				visor.texels[i * 4 + 0] = visor.texels[i * 4 + 1] = 128;
				visor.texels[i * 4 + 2] = visor.texels[i * 4 + 3] = 0;
			}
			visor.clean = true;
			visor.serial++;
		}
		return;
	}
	memset( visor.field, 0, sizeof( visor.field ) );
	memset( visor.bloodField, 0, sizeof( visor.bloodField ) );
	memset( visor.slope, 0, sizeof( visor.slope ) );
	// texels are not square in view heights unless the view is 16:9
	const float cellsX = VISOR_WIDTH / aspect, cellsY = (float)VISOR_HEIGHT;
	for ( int d = 0; d < visor.numDrops; d++ ) {
		const visorDrop_t &drop = visor.drops[d];
		// a drop that moves is drawn out along its way
		const float speed = drop.velocity.Length();
		const float longer = 1.0f + Min( speed * 2.5f, 1.5f );
		const idVec2 along = speed > 1e-4f ? drop.velocity * ( 1.0f / speed ) : idVec2( 0.0f, 1.0f );
		const float reach = drop.radius * VISOR_BUMP;
		const float reachLong = reach * longer;
		const int x0 = Max( idMath::Ftoi( ( drop.pos.x - reachLong ) * cellsX ), 0 );
		const int x1 = Min( idMath::Ftoi( ( drop.pos.x + reachLong ) * cellsX ) + 1, VISOR_WIDTH - 1 );
		const int y0 = Max( idMath::Ftoi( ( drop.pos.y - reachLong ) * cellsY ), 0 );
		const int y1 = Min( idMath::Ftoi( ( drop.pos.y + reachLong ) * cellsY ) + 1, VISOR_HEIGHT - 1 );
		const float invReach = 1.0f / reach;
		// A drop is a lens: it shows what is behind it turned around, so the picture has to move by about the drop's own
		// radius at its rim, and a small drop is the stronger lens. The lean is stored with that in it; VISOR_LENS_RADIUS and
		// larger is the full 8 bit range.
		const float lens = idMath::Sqrt( Min( drop.radius / VISOR_LENS_RADIUS, 1.0f ) ) * 1.5f * invReach;
		for ( int y = y0; y <= y1; y++ ) {
			for ( int x = x0; x <= x1; x++ ) {
				const idVec2 offset( ( x + 0.5f ) / cellsX - drop.pos.x, ( y + 0.5f ) / cellsY - drop.pos.y );
				const float a = ( offset * along ) / longer;
				const float b = offset.x * along.y - offset.y * along.x;
				const float d2 = ( a * a + b * b ) * invReach * invReach;
				if ( d2 >= 1.0f ) {
					continue;
				}
				const float bump = Square( 1.0f - d2 );
				const int cell = y * VISOR_WIDTH + x;
				visor.field[cell] += bump;
				visor.slope[0][cell] += ( along.x * a + along.y * b ) * lens * bump;
				visor.slope[1][cell] += ( along.y * a - along.x * b ) * lens * bump;
				if ( drop.kind == VISOR_BLOOD ) {
					visor.bloodField[cell] += bump;
				}
			}
		}
	}
	bool film = false;
	for ( int cell = 0; cell < VISOR_WIDTH * VISOR_HEIGHT; cell++ ) {
		const float f = visor.field[cell];
		byte *out = &visor.texels[cell * 4];
		out[0] = out[1] = 128;
		if ( f > 0.0f ) {
			out[0] = (byte)idMath::ClampInt( 0, 255, 128 - idMath::Ftoi( visor.slope[0][cell] / f * 127.0f ) );
			out[1] = (byte)idMath::ClampInt( 0, 255, 128 - idMath::Ftoi( visor.slope[1][cell] / f * 127.0f ) );
			// blood stays where it stood
			visor.film[cell] = Max( visor.film[cell], Min( visor.bloodField[cell], VISOR_FIELD_MOST ) );
		}
		film = film || visor.film[cell] > 0.0f;
		out[2] = (byte)idMath::Ftoi( Min( f, VISOR_FIELD_MOST ) * ( 255.0f / VISOR_FIELD_MOST ) );
		out[3] = (byte)idMath::Ftoi( visor.film[cell] * ( 255.0f / VISOR_FIELD_MOST ) );
	}
	visor.haveFilm = film;
	visor.clean = false;
	visor.serial++;
}

/*
====================
R_Visor_Frame

	Called once when the renderer begins the player's view. time is the view's, so a paused game keeps its drops.
	Returns false while there is nothing on the visor. texels is always a picture, and serial changes when it does.
====================
*/
bool R_Visor_Frame( int time, const idMat3 &viewAxis, float aspect, const byte **texels, int *serial ) {
	visorSplash_t splashes[VISOR_MAX_NEW];
	int numSplashes;
	bool clear;
	{
		std::lock_guard<std::mutex> lock( visor.newLock );
		numSplashes = visor.numNew;
		memcpy( splashes, visor.newSplashes, numSplashes * sizeof( splashes[0] ) );
		visor.numNew = 0;
		clear = visor.clear;
		visor.clear = false;
	}
	// a time that runs backwards is another level or a loaded game
	if ( clear || !r_vkVisor.GetBool() || time < visor.lastTime ) {
		visor.numDrops = 0;
		memset( visor.film, 0, sizeof( visor.film ) );
		visor.haveFilm = false;
		visor.haveAxis = false;
	}
	float dt = visor.lastTime ? ( time - visor.lastTime ) * 0.001f : 0.0f;
	visor.lastTime = time;
	aspect = idMath::ClampFloat( 0.5f, 4.0f, aspect );
	if ( r_vkVisor.GetBool() ) {
		for ( int i = 0; i < numSplashes; i++ ) {
			R_Visor_AddSplash( splashes[i], aspect );
		}
	}
	if ( visor.numDrops > 0 || visor.haveFilm ) {
		// how fast the head turns, as seen on the glass: to the right pushes drops to the left
		idVec2 turn( 0.0f, 0.0f );
		if ( visor.haveAxis && dt > 0.0f ) {
			const idVec3 &ahead = viewAxis[0];
			turn.x = idMath::ClampFloat( -0.5f, 0.5f, ( ahead * visor.lastAxis[1] ) / dt * TURN_PUSH );
			turn.y = idMath::ClampFloat( -0.5f, 0.5f, ( ahead * visor.lastAxis[2] ) / dt * TURN_PUSH );
		}
		visor.lastAxis = viewAxis;
		visor.haveAxis = true;
		// a long stop (a loading screen, the debugger) is not caught up on
		if ( dt > MAX_STEP * 4.0f ) {
			dt = MAX_STEP;
		}
		while ( dt > 0.0f ) {
			const float step = Min( dt, MAX_STEP );
			R_Visor_Advance( step, turn, aspect );
			dt -= step;
		}
	} else {
		visor.haveAxis = false;
	}
	R_Visor_Paint( aspect );
	*texels = visor.texels;
	*serial = visor.serial;
	return !visor.clean;
}

/*
====================
R_Visor_Splash_f
====================
*/
static void R_Visor_Splash_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: visorSplash <water|blood> [amount] [x y] [spread]\n"
			"  x, y: 0 0 = top left of the view, 1 1 = bottom right; left out = anywhere\n"
			"  spread: share of the view's height\n" );
		return;
	}
	const visorKind_t kind = idStr::Icmp( args.Argv( 1 ), "blood" ) == 0 ? VISOR_BLOOD : VISOR_WATER;
	const float amount = args.Argc() > 2 ? atof( args.Argv( 2 ) ) : 1.0f;
	const float x = args.Argc() > 4 ? atof( args.Argv( 3 ) ) : -1.0f;
	const float y = args.Argc() > 4 ? atof( args.Argv( 4 ) ) : -1.0f;
	const float spread = args.Argc() > 5 ? atof( args.Argv( 5 ) ) : 0.2f;
	R_Visor_Splash( kind, amount, x, y, spread );
}

/*
====================
R_Visor_Clear_f
====================
*/
static void R_Visor_Clear_f( const idCmdArgs &args ) {
	R_Visor_Clear();
}

/*
====================
R_Visor_Init
====================
*/
void R_Visor_Init( void ) {
	visor.clean = true;
	for ( int i = 0; i < VISOR_WIDTH * VISOR_HEIGHT; i++ ) {
		visor.texels[i * 4 + 0] = visor.texels[i * 4 + 1] = 128;
	}
	// The game library has no other way to the renderer that an older library would not break, and a command can be tried by hand.
	cmdSystem->AddCommand( "visorSplash", R_Visor_Splash_f, CMD_FL_RENDERER, "throws water or blood onto the visor" );
	cmdSystem->AddCommand( "visorClear", R_Visor_Clear_f, CMD_FL_RENDERER, "wipes the visor" );
}
