// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

// See MarsSky.h.
//
// Cost: with r_vkMarsSky 0 or in a level without this sky, nothing. Otherwise loading the level takes a few hundredths
// of a second more, and a view that sees the outside has one more light with ray traced shadows.

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/JobSystem.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

static idCVar r_vkMarsSky( "r_vkMarsSky", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"a real sky over Mars with haze, a sun, moving dust and storms; 0 = the original pictures of a sky" );
static idCVar r_vkMarsStorm( "r_vkMarsStorm", "-1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"dust storms on Mars: -1 = one rolls in every few minutes, 0 = never, up to 1 = always, this strong", -1.0f, 1.0f );
static idCVar r_vkMarsSun( "r_vkMarsSun", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"brightness of the sun of r_vkMarsSky on the ground and through windows, 0 = the sky is only seen (needs r_vkGI 1)", 0.0f, 4.0f );

extern idCVar r_vkGI;
extern idCVar r_vkGIMode;
extern idCVar r_vkGIWorld;

static const float MARS_MIN_CELL = 64.0f;
static const int MARS_MAX_CELLS = 200000;
static const float MARS_AIR_HEIGHT = 3500.0f;	// the dust stays near the ground, some skies are 12000 units high
static const float MARS_SUN_REACH = 768.0f;		// how deep into a room behind a window the sun is a light

/*
====================
R_IsMarsSky

	By name: what a mod makes of these two is still the sky of Mars, and no pointer goes stale when the engine restarts
====================
*/
bool R_IsMarsSky( const idMaterial *material ) {
	static const char FOLDER[] = "textures/skies/";
	const int length = sizeof( FOLDER ) - 1;
	if ( material == NULL || idStr::Icmpn( material->GetName(), FOLDER, length ) != 0 ) {
		return false;
	}
	const char *name = material->GetName() + length;
	return idStr::Icmp( name, "desert" ) == 0 || idStr::Icmp( name, "commoutside" ) == 0;
}

/*
====================
Mars_Random

	0 to 1, the same for the same number
====================
*/
static float Mars_Random( uint32_t n ) {
	n = ( n ^ 61u ) ^ ( n >> 16 );
	n *= 9u;
	n ^= n >> 4;
	n *= 0x27d4eb2du;
	n ^= n >> 15;
	return ( n & 0xffff ) / 65535.0f;
}

/*
====================
Mars_Smooth
====================
*/
static float Mars_Smooth( float from, float to, float x ) {
	const float f = idMath::ClampFloat( 0.0f, 1.0f, ( x - from ) / ( to - from ) );
	return f * f * ( 3.0f - 2.0f * f );
}

/*
====================
Mars_AreaModels

	The geometry of every area of this world. By name one would find the areas of the level for a menu's world, too.
====================
*/
static void Mars_AreaModels( const idRenderWorldLocal &world, idList<const idRenderModel *> &models ) {
	models.AssureSize( world.numPortalAreas, NULL );
	for ( int i = 0; i < world.entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world.entityDefs[i];
		if ( def != NULL && def->worldArea >= 0 && def->worldArea < models.Num() ) {
			models[def->worldArea] = def->parms.hModel;
		}
	}
}

/*
====================
idMarsSky::idMarsSky
====================
*/
idMarsSky::idMarsSky( void ) {
	Clear();
}

/*
====================
idMarsSky::Clear
====================
*/
void idMarsSky::Clear( void ) {
	built = false;
	places.Clear();
	placeOfArea.Clear();
	open.Clear();
	memset( &air, 0, sizeof( air ) );
}

/*
====================
idMarsSky::Build

	Every area with a piece of sky in its walls. Such areas next to each other are one place under one sun.
====================
*/
void idMarsSky::Build( const idRenderWorldLocal &world ) {
	Clear();
	built = true;
	placeOfArea.AssureSize( world.numPortalAreas, -1 );
	idList<const idRenderModel *> models;
	Mars_AreaModels( world, models );
	idList<bool> cloudy;
	cloudy.AssureSize( world.numPortalAreas, false );
	idList<int> skyAreas;
	for ( int i = 0; i < world.numPortalAreas; i++ ) {
		const idRenderModel *model = models[i];
		for ( int j = 0; model != NULL && j < model->NumSurfaces(); j++ ) {
			const modelSurface_t *surf = model->Surface( j );
			if ( surf->geometry != NULL && R_IsMarsSky( surf->shader ) ) {
				cloudy[i] = idStr::FindText( surf->shader->GetName(), "commoutside", false ) >= 0;
				skyAreas.Append( i );
				break;
			}
		}
	}
	for ( int i = 0; i < skyAreas.Num(); i++ ) {
		if ( placeOfArea[skyAreas[i]] >= 0 ) {
			continue;
		}
		const int number = places.Num();
		openPlace_t &place = places.Alloc();
		place.areas.Clear();
		place.bounds.Clear();
		place.overcast = cloudy[skyAreas[i]];
		place.inView = false;
		place.areas.Append( skyAreas[i] );
		placeOfArea[skyAreas[i]] = number;
		for ( int j = 0; j < place.areas.Num(); j++ ) {
			const int area = place.areas[j];
			place.bounds.AddBounds( models[area]->Bounds() );
			for ( const portal_t *p = world.portalAreas[area].portals; p; p = p->next ) {
				if ( placeOfArea[p->intoArea] < 0 && skyAreas.FindIndex( p->intoArea ) >= 0 ) {
					placeOfArea[p->intoArea] = number;
					place.areas.Append( p->intoArea );
				}
			}
		}
	}
	if ( places.Num() > 0 ) {
		BuildAir( world, models );
	}
}

// what the threads of BuildAir() share
typedef struct {
	const idRenderWorldLocal *	world;
	const idList<int> *			placeOfArea;
	idList< idList<idVec3> >	sky;		// per place, three corners per triangle
	marsAir_t					air;
	byte *						open;
} marsAirJob_t;

/*
====================
Mars_SeesSky

	Is there a piece of sky in this direction with nothing of the level in front of it?
====================
*/
static bool Mars_SeesSky( const marsAirJob_t &job, const idList<idVec3> &sky, const idVec3 &from, const idVec3 &dir ) {
	float nearest = idMath::INFINITY;
	for ( int i = 0; i + 2 < sky.Num(); i += 3 ) {
		const idVec3 e1 = sky[i + 1] - sky[i], e2 = sky[i + 2] - sky[i];
		const idVec3 p = dir.Cross( e2 );
		const float det = e1 * p;
		if ( idMath::Fabs( det ) < 1e-6f ) {
			continue;
		}
		const idVec3 s = from - sky[i];
		const float u = ( s * p ) / det;
		const idVec3 q = s.Cross( e1 );
		const float v = ( dir * q ) / det;
		const float t = ( e2 * q ) / det;
		if ( u >= 0.0f && v >= 0.0f && u + v <= 1.0f && t > 0.0f ) {
			nearest = Min( nearest, t );
		}
	}
	if ( nearest == idMath::INFINITY ) {
		return false;
	}
	modelTrace_t trace;
	return !job.world->FastWorldTrace( trace, from, from + dir * Max( nearest - 4.0f, 0.0f ) );
}

/*
====================
Mars_AirJob

	Layers of cells
====================
*/
static void Mars_AirJob( void *data, int begin, int end ) {
	marsAirJob_t &job = *(marsAirJob_t *)data;
	static const idVec3 dirs[5] = { idVec3( 0, 0, 1 ), idVec3( 0.7071f, 0, 0.7071f ), idVec3( -0.7071f, 0, 0.7071f ),
		idVec3( 0, 0.7071f, 0.7071f ), idVec3( 0, -0.7071f, 0.7071f ) };
	const marsAir_t &air = job.air;
	for ( int z = begin; z < end; z++ ) {
		for ( int y = 0; y < air.size[1]; y++ ) {
			for ( int x = 0; x < air.size[0]; x++ ) {
				const idVec3 p = air.origin + idVec3( x + 0.5f, y + 0.5f, z + 0.5f ) * air.cell;
				byte &open = job.open[( z * air.size[1] + y ) * air.size[0] + x];
				open = 0;
				const int area = job.world->PointInArea( p );
				const int place = area >= 0 ? ( *job.placeOfArea )[area] : -1;
				if ( place < 0 ) {
					continue;
				}
				int seen = 0;
				for ( int i = 0; i < 5; i++ ) {
					seen += Mars_SeesSky( job, job.sky[place], p, dirs[i] ) ? 1 : 0;
				}
				open = (byte)( seen * 51 );
			}
		}
	}
}

/*
====================
idMarsSky::BuildAir

	The fog must know where it is outdoors. Areas don't tell: many have a roofed part.
====================
*/
void idMarsSky::BuildAir( const idRenderWorldLocal &world, const idList<const idRenderModel *> &models ) {
	static int serial = 0;
	idBounds bounds;
	bounds.Clear();
	marsAirJob_t job;
	job.sky.SetNum( places.Num() );
	for ( int i = 0; i < places.Num(); i++ ) {
		// a window with a view, nobody gets there: no dust
		const idVec3 size = places[i].bounds[1] - places[i].bounds[0];
		if ( size[0] > 1000.0f && size[1] > 1000.0f ) {
			bounds.AddBounds( places[i].bounds );
		}
		for ( int j = 0; j < places[i].areas.Num(); j++ ) {
			const idRenderModel *model = models[places[i].areas[j]];
			for ( int k = 0; k < model->NumSurfaces(); k++ ) {
				const modelSurface_t *surf = model->Surface( k );
				const srfTriangles_t *tri = surf->geometry;
				for ( int v = 0; tri != NULL && R_IsMarsSky( surf->shader ) && v < tri->numIndexes; v++ ) {
					job.sky[i].Append( tri->verts[tri->indexes[v]].xyz );
				}
			}
		}
	}
	if ( bounds.IsCleared() ) {
		return;
	}
	bounds[1][2] = Min( bounds[1][2], bounds[0][2] + MARS_AIR_HEIGHT );
	const idVec3 size = bounds[1] - bounds[0];
	air.cell = Max( MARS_MIN_CELL, idMath::Pow( size[0] * size[1] * size[2] / MARS_MAX_CELLS, 1.0f / 3.0f ) );
	for ( int i = 0; i < 3; i++ ) {
		air.size[i] = idMath::ClampInt( 1, 256, (int)idMath::Ceil( size[i] / air.cell ) );
	}
	air.origin = bounds[0];
	air.serial = ++serial;
	open.SetNum( air.size[0] * air.size[1] * air.size[2] );
	air.open = open.Ptr();
	job.world = &world;
	job.placeOfArea = &placeOfArea;
	job.air = air;
	job.open = open.Ptr();
	const int start = Sys_Milliseconds();
	jobSystem->ParallelFor( "air of Mars", Mars_AirJob, &job, air.size[2] );
	common->DPrintf( "sky of Mars: %d places, %d x %d x %d cells of air in %d ms\n", places.Num(), air.size[0], air.size[1], air.size[2],
		Sys_Milliseconds() - start );
}

/*
====================
idMarsSky::ReachAreas

	The sun shines through the open portals of a place into the next rooms, and on into the ones behind those
====================
*/
uint64_t idMarsSky::ReachAreas( const idRenderWorldLocal &world, const openPlace_t &place ) const {
	uint64_t bits = 0;
	for ( int i = 0; i < place.areas.Num(); i++ ) {
		bits |= (uint64_t)1 << ( place.areas[i] & 63 );
		for ( const portal_t *p = world.portalAreas[place.areas[i]].portals; p; p = p->next ) {
			if ( p->doublePortal->blockingBits & PS_BLOCK_VIEW ) {
				continue;
			}
			bits |= (uint64_t)1 << ( p->intoArea & 63 );
			for ( const portal_t *q = world.portalAreas[p->intoArea].portals; q; q = q->next ) {
				if ( !( q->doublePortal->blockingBits & PS_BLOCK_VIEW ) ) {
					bits |= (uint64_t)1 << ( q->intoArea & 63 );
				}
			}
		}
	}
	return bits;
}

/*
====================
idMarsSky::SetWeather

	Four minutes make one round with one storm in it. It follows from the time alone, so a savegame needs no room for it
	and it is the same for everybody in a multiplayer game.
====================
*/
void idMarsSky::SetWeather( marsSkyView_t &sky, int time ) const {
	const int ROUND = 240000;
	const uint32_t round = (uint32_t)( time / ROUND );
	const float t = ( time % ROUND ) * 0.001f;
	sky.time = time * 0.001f;
	const float start = 50.0f + 60.0f * Mars_Random( round * 7 + 1 );
	const float length = 45.0f + 35.0f * Mars_Random( round * 7 + 2 );
	sky.front = Mars_Smooth( start, start + 28.0f, t ) * ( 1.0f - Mars_Smooth( start + 28.0f + length, start + 60.0f + length, t ) );
	// the wall is seen long before the dust is here
	sky.storm = Mars_Smooth( start + 14.0f, start + 32.0f, t ) * ( 1.0f - Mars_Smooth( start + 24.0f + length, start + 60.0f + length, t ) );
	sky.frontYaw = idMath::TWO_PI * Mars_Random( round * 7 + 3 );
	if ( r_vkMarsStorm.GetFloat() >= 0.0f ) {
		sky.front = sky.storm = r_vkMarsStorm.GetFloat();
	}
	// two or three flickers of a tenth of a second each, now and then
	const int SPARK = 2600;
	const uint32_t spark = (uint32_t)( time / SPARK );
	const float s = ( time % SPARK ) * 0.001f - Mars_Random( spark * 3 + 11 ) * 1.6f;
	sky.flashYaw = idMath::TWO_PI * Mars_Random( spark * 3 + 12 );
	sky.flash = 0.0f;
	if ( s > 0.0f && Mars_Random( spark * 3 + 13 ) > 0.45f ) {
		sky.flash = ( idMath::Exp( -s * 14.0f ) + ( s > 0.17f ? 0.8f * idMath::Exp( -( s - 0.17f ) * 9.0f ) : 0.0f ) ) * sky.front;
	}
	// a noise picture repeats after 512 texels, this after 65536 units: whole periods of everything that uses it
	const double drift = time * 0.001 * 170.0;
	sky.wind.Set( (float)fmod( drift * 0.94, 65536.0 ), (float)fmod( drift * 0.34, 65536.0 ) );
}

/*
====================
idMarsSky::AddView
====================
*/
const marsSkyView_t *idMarsSky::AddView( const idRenderWorldLocal &world, const viewDef_t *view ) {
	for ( int i = 0; i < places.Num(); i++ ) {
		places[i].inView = false;
	}
	if ( !r_vkMarsSky.GetBool() || world.numPortalAreas <= 0 || view->areaNum < 0 ) {
		return NULL;
	}
	if ( !built ) {
		Build( world );
	}
	if ( places.Num() == 0 ) {
		return NULL;
	}

	bool overcast = places[0].overcast;
	int numInView = 0;
	for ( int i = 0; i < places.Num(); i++ ) {
		openPlace_t &place = places[i];
		for ( int j = 0; j < place.areas.Num() && !place.inView; j++ ) {
			place.inView = world.portalAreas[place.areas[j]].viewCount == tr.viewCount;
			for ( const portal_t *p = world.portalAreas[place.areas[j]].portals; p && !place.inView; p = p->next ) {
				place.inView = !( p->doublePortal->blockingBits & PS_BLOCK_VIEW ) && world.portalAreas[p->intoArea].viewCount == tr.viewCount;
			}
		}
		if ( place.inView ) {
			overcast = place.overcast;
			numInView++;
		}
	}
	if ( numInView == 0 ) {
		return NULL;
	}

	marsSkyView_t *sky = (marsSkyView_t *)R_ClearedFrameAlloc( sizeof( *sky ) );
	SetWeather( *sky, view->renderView.time );
	sky->overcast = overcast ? 1.0f : 0.0f;
	// where id's pictures have it, behind the base on the horizon; the clouds hide a higher one
	const float height = overcast ? 24.0f : 11.0f;
	sky->sunDir = idAngles( -height, 171.0f, 0.0f ).ToForward();
	const float strength = r_vkMarsSun.GetFloat() * ( 1.0f - 0.92f * sky->storm );
	sky->sunColor = ( overcast ? idVec3( 0.20f, 0.105f, 0.06f ) : idVec3( 0.95f, 0.60f, 0.34f ) ) * strength;
	const idVec3 calm = overcast ? idVec3( 0.13f, 0.065f, 0.04f ) : idVec3( 0.46f, 0.30f, 0.18f );
	const idVec3 dusty = overcast ? idVec3( 0.16f, 0.085f, 0.048f ) : idVec3( 0.36f, 0.22f, 0.125f );
	sky->dustColor = calm + ( dusty - calm ) * sky->storm + idVec3( 0.5f, 0.42f, 0.4f ) * ( 0.25f * sky->flash );
	sky->air = air;

	// the sun's shadows need the surroundings outside the screen, which AddGlassReflections() collects for the bounce light
	const bool sun = r_vkMarsSun.GetFloat() > 0.0f && r_vkGI.GetBool() && r_vkGIMode.GetInteger() > 0 && r_vkGIWorld.GetBool() && !view->isSubview;
	for ( int i = 0; i < places.Num(); i++ ) {
		openPlace_t &place = places[i];
		place.inView = place.inView && sun && sky->numSuns < MARS_SKY_MAX_SUNS;
		if ( !place.inView ) {
			continue;
		}
		marsSun_t &out = sky->suns[sky->numSuns++];
		out.bounds = place.bounds;
		out.bounds.AddBounds( place.bounds.Translate( sky->sunDir * -MARS_SUN_REACH ) );
		out.areas = ReachAreas( world, place );
		out.id = &place;
	}
	return sky;
}

/*
====================
idMarsSky::AreaInSun
====================
*/
bool idMarsSky::AreaInSun( int area ) const {
	return area >= 0 && area < placeOfArea.Num() && placeOfArea[area] >= 0 && places[placeOfArea[area]].inView;
}
