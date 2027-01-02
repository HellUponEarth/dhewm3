/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


// Frame rate problems were found by playing until something felt slow and then guessing at the cause. This runs the
// same views of a level the same way every time and writes down what each drawing step costs, so that the most
// expensive one gets fixed first and a change can be compared with the build before it.
//
// GPU times come from the timers that dynamic resolution takes anyway. The resolution is held at its maximum during
// a run, otherwise a slow view would hide by dropping it.
//
// vrTest looks at a few of the views once more the way a headset would need them: two pictures, side by side in the
// window. It answers whether the frame rate is within reach before any work goes into headset support.

#include <time.h>

#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "idlib/MapFile.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Console.h"
#include "framework/FileSystem.h"
#include "framework/Game.h"
#include "framework/KeyInput.h"
#include "framework/Session_local.h"
#include "renderer/RenderStats.h"
#include "framework/Benchmark.h"
#include "framework/FrameTimes.h"

bool GLimp_SetSwapInterval( int swapInterval );	// sys/glimp.cpp

static idCVar com_benchmarkSpots( "com_benchmarkSpots", "12", CVAR_SYSTEM | CVAR_INTEGER,
	"benchmark: how many places of a level without a list of views to look at, four directions each", 1, 100 );
static idCVar com_benchmarkFrames( "com_benchmarkFrames", "60", CVAR_SYSTEM | CVAR_INTEGER,
	"benchmark: how many frames to measure per view", 10, 1000 );
static idCVar com_benchmarkMonster( "com_benchmarkMonster", "monster_zombie_maint", CVAR_SYSTEM,
	"benchmark: which monster 'benchmark <map> <number>' fills the last view with" );

static idCVar com_benchmarkSettle( "com_benchmarkSettle", "60", CVAR_SYSTEM | CVAR_INTEGER,
	"benchmark: frames to wait after the jump to a view, textures stream in and the temporal passes build up their history", 1, 10000 );
static idCVar com_benchmarkWalk( "com_benchmarkWalk", "0", CVAR_SYSTEM | CVAR_FLOAT,
	"walk back and forth along the view by this many units per frame while measuring: 3D walls and ray tracing structures are made as "
	"the camera moves, which a benchmark that stands still doesn't show" );
static idCVar com_benchmarkQuit( "com_benchmarkQuit", "0", CVAR_SYSTEM | CVAR_BOOL,
	"benchmark: quit the game when it is done, for runs from a script" );
static idCVar com_benchmarkShots( "com_benchmarkShots", "0", CVAR_SYSTEM | CVAR_BOOL,
	"benchmark: also save a picture of every view" );

static const int	BENCHMARK_LOAD_SECONDS = 600;
static const int	BENCHMARK_CINEMATIC_SECONDS = 120;
static const float	BENCHMARK_EYE_HEIGHT = 68.0f;
static const float	BENCHMARK_TARGET_MS = 1000.0f / 60.0f;

static const char *	VR_MAP = "game/mars_city1";
static const int	VR_SPOTS = 3;
static const int	VR_MAX_VIEWS = 12;

typedef struct {
	const char *	name;
	int				eyes;		// R_Stats_SetEyes
	float			scale;
} benchmarkPicture_t;

// each one is measured over all views before the next, because a new size makes all render targets anew
static const benchmarkPicture_t vrPictures[] = {
	{ "normal picture", 0, 1.0f },
	{ "one eye, half resolution", 1, 0.5f },
	{ "both eyes, half resolution", 2, 0.5f },
	{ "both eyes, two thirds", 2, 2.0f / 3.0f }
};
static const int	VR_PICTURES = sizeof( vrPictures ) / sizeof( vrPictures[0] );

typedef enum {
	BENCHMARK_OFF,
	BENCHMARK_LOADING,
	BENCHMARK_GO,			// jump to the view
	BENCHMARK_SETTLE,
	BENCHMARK_MEASURE
} benchmarkState_t;

typedef struct {
	idVec3		origin;
	idAngles	angles;
	idStr		name;
	bool		monsters;	// spawn the crowd in front of it
	idStr		commands;	// console commands on arrival, for effects that are not always on (trigger, spawn)
} benchmarkView_t;

typedef struct {
	idStr						name;
	renderStats_t				stats;
	idList<renderPassTime_t>	passes;
	float						frameMs;	// real time from frame to frame
	float						times[FRAMETIME_COUNT];	// per frame
	float						tics;		// per frame
	float						steps[RENDERSTEP_COUNT];	// per frame, of the recording
	float						memoryRequests, memoryMs;	// per frame
	int							memoryHeld;
	bool						valid;
} benchmarkResult_t;

typedef struct {
	benchmarkState_t			state;
	idStr						map;
	int							monsters;
	bool						vr;				// the views are there once per vrPictures
	bool						showConsole;	// once the menu is back, which closes it
	idList<benchmarkView_t>		views;
	idList<benchmarkResult_t>	results;
	int							current;
	int							frames;			// in the current state
	int							stateTime;		// Sys_Milliseconds() when it began
	double						measureStart;
	double						startTimes[FRAMETIME_COUNT];
	int							startTics;
	double						startSteps[RENDERSTEP_COUNT];
	int							startRequests;
	double						startMemoryMs;
	int							measuredFrames;
	int							tries;
} benchmark_t;

static benchmark_t	bench;

/*
====================
Benchmark_Active
====================
*/
bool Benchmark_Active( void ) {
	return bench.state != BENCHMARK_OFF;
}

/*
====================
SetState
====================
*/
static void SetState( benchmarkState_t state ) {
	bench.state = state;
	bench.frames = 0;
	bench.stateTime = Sys_Milliseconds();
}

/*
====================
ViewFileName
====================
*/
static idStr ViewFileName( const char *map ) {
	idStr name = map;
	name.StripFileExtension();
	return va( "benchmarks/%s.txt", name.c_str() );
}

/*
====================
ReadViews

	One view per line: x y z pitch yaw roll "name" ["console commands"]
====================
*/
static void ReadViews( void ) {
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT );
	if ( !src.LoadFile( ViewFileName( bench.map ) ) ) {
		return;
	}
	idToken token;
	while ( src.ReadToken( &token ) ) {
		src.UnreadToken( &token );
		benchmarkView_t view;
		view.origin.x = src.ParseFloat();
		view.origin.y = src.ParseFloat();
		view.origin.z = src.ParseFloat();
		view.angles.pitch = src.ParseFloat();
		view.angles.yaw = src.ParseFloat();
		view.angles.roll = src.ParseFloat();
		view.monsters = false;
		if ( src.HadError() || !src.ReadToken( &token ) ) {
			common->Warning( "benchmark: '%s' is damaged after %d views", ViewFileName( bench.map ).c_str(), bench.views.Num() );
			return;
		}
		view.name = token;
		if ( src.ReadToken( &token ) ) {
			if ( token.type == TT_STRING ) {
				view.commands = token;
			} else {
				src.UnreadToken( &token );
			}
		}
		bench.views.Append( view );
	}
}

/*
====================
MakeViews

	A tour for levels without a list: places where somebody stands (monsters, items, players), as far apart from each
	other as possible, looking in four directions.
====================
*/
static void MakeViews( int maxSpots ) {
	idMapFile map;
	if ( !map.Parse( va( "maps/%s", bench.map.c_str() ), true ) ) {
		return;
	}
	idList<idVec3> places;
	idList<float> distances;
	for ( int i = 0; i < map.GetNumEntities(); i++ ) {
		const idDict &dict = map.GetEntity( i )->epairs;
		const char *classname = dict.GetString( "classname" );
		static const char *prefixes[] = { "info_player_start", "monster_", "item_", "ammo_", "weapon_", "char_", "ai_" };
		for ( int j = 0; j < (int)( sizeof( prefixes ) / sizeof( prefixes[0] ) ); j++ ) {
			if ( !idStr::Icmpn( classname, prefixes[j], idStr::Length( prefixes[j] ) ) ) {
				const idVec3 place = dict.GetVector( "origin" );
				if ( j == 0 && places.Num() > 0 ) {		// the tour starts at the player
					places.Insert( place, 0 );
				} else {
					places.Append( place );
				}
				break;
			}
		}
	}
	distances.SetNum( places.Num() );
	for ( int i = 0; i < distances.Num(); i++ ) {
		distances[i] = idMath::INFINITY;
	}
	const int spots = Min( maxSpots, places.Num() );
	int next = 0;
	for ( int i = 0; i < spots; i++ ) {
		const idVec3 place = places[next];
		for ( int yaw = 0; yaw < 360; yaw += 90 ) {
			benchmarkView_t view;
			view.origin = place + idVec3( 0.0f, 0.0f, BENCHMARK_EYE_HEIGHT );
			view.angles.Set( 0.0f, (float)yaw, 0.0f );
			view.name = va( "place %d, direction %d", i + 1, yaw );
			view.monsters = false;
			bench.views.Append( view );
		}
		float farthest = -1.0f;
		for ( int j = 0; j < places.Num(); j++ ) {
			distances[j] = Min( distances[j], ( places[j] - place ).LengthSqr() );
			if ( distances[j] > farthest ) {
				farthest = distances[j];
				next = j;
			}
		}
	}
}

/*
====================
WriteVrResults

	The averages of each picture, over the views that were measured in all of them
====================
*/
static void WriteVrResults( idFile *file ) {
	const int numViews = bench.views.Num() / VR_PICTURES;
	double frameMs[VR_PICTURES] = {}, worstMs[VR_PICTURES] = {}, gpuMs[VR_PICTURES] = {}, buildMs[VR_PICTURES] = {}, recordMs[VR_PICTURES] = {};
	int memoryMB[VR_PICTURES] = {}, size[VR_PICTURES][2] = {}, counted = 0;
	for ( int i = 0; i < numViews; i++ ) {
		bool all = true;
		for ( int p = 0; p < VR_PICTURES; p++ ) {
			const int at = p * numViews + i;
			all &= at < bench.results.Num() && bench.results[at].valid;
		}
		if ( !all ) {
			continue;
		}
		counted++;
		for ( int p = 0; p < VR_PICTURES; p++ ) {
			const benchmarkResult_t &r = bench.results[p * numViews + i];
			frameMs[p] += r.frameMs;
			worstMs[p] = Max( worstMs[p], (double)r.frameMs );
			gpuMs[p] += r.stats.gpuMs;
			buildMs[p] += r.stats.frontEndMs;
			recordMs[p] += r.stats.backEndMs;
			memoryMB[p] = Max( memoryMB[p], r.stats.memoryUsedMB );
			// the target always has room for both
			size[p][0] = vrPictures[p].eyes ? r.stats.renderWidth / 2 : r.stats.renderWidth;
			size[p][1] = r.stats.renderHeight;
		}
	}
	idStr text = va( "Two-eye test: %d views, the size of a Quest 3 (%dx%d per eye), no headset involved\n", counted, EYE_WIDTH, EYE_HEIGHT );
	if ( counted == 0 ) {
		text += "It was stopped before every picture was measured.\n";
	}
	for ( int p = 0; p < VR_PICTURES && counted > 0; p++ ) {
		text += va( "  %-27s %5.1f FPS on average, %5.1f in the slowest view\n", vrPictures[p].name, 1000.0 * counted / Max( frameMs[p], 0.001 ), 1000.0 / Max( worstMs[p], 0.001 ) );
		text += va( "  %-27s graphics card %.1f ms; processor: building the view %.1f, recording it %.1f ms; %dx%d%s, %d MB\n", "", gpuMs[p] / counted,
			buildMs[p] / counted, recordMs[p] / counted, size[p][0], size[p][1], vrPictures[p].eyes ? " per eye" : "", memoryMB[p] );
	}
	if ( counted > 0 ) {
		text += "A headset needs 72 or 90 FPS, or 36 or 45 when its software fills in every second frame.\n";
		text += "Both eyes build the whole view here. Finished support would build most of it once, so of the\n";
		text += va( "second eye's %.1f ms of building, much would go away. The headset's own software (about 1 ms or more) is not in here.\n", ( buildMs[2] - buildMs[1] ) / counted );
	}
	common->Printf( "%s", text.c_str() );
	if ( file ) {
		file->Printf( "%s\n", text.c_str() );
	}
}

/*
====================
WriteResults
====================
*/
static void WriteResults( void ) {
	int numValid = 0, numSlow = 0;
	idList<int> order;
	for ( int i = 0; i < bench.results.Num(); i++ ) {
		if ( !bench.results[i].valid ) {
			continue;
		}
		numValid++;
		if ( bench.results[i].stats.gpuMs > BENCHMARK_TARGET_MS ) {
			numSlow++;
		}
		int at = 0;
		while ( at < order.Num() && bench.results[order[at]].stats.gpuMs >= bench.results[i].stats.gpuMs ) {
			at++;
		}
		order.Insert( i, at );
	}
	if ( numValid == 0 ) {
		common->Printf( "benchmark: nothing was measured\n" );
		return;
	}

	idStr name = bench.vr ? "vr_" + bench.map : bench.map;
	name.Replace( "/", "_" );
	idStr fileName;
	for ( int i = 1; i < 1000; i++ ) {
		fileName = va( "benchmarks/results/%s_%03d.txt", name.c_str(), i );
		if ( fileSystem->ReadFile( fileName, NULL, NULL ) < 0 ) {
			break;		// earlier results stay, to compare with
		}
	}
	idFile *file = fileSystem->OpenFileWrite( fileName, "fs_savepath" );
	if ( !file ) {
		common->Warning( "benchmark: can't write '%s'", fileName.c_str() );
	} else {
		const renderStats_t &first = bench.results[order[0]].stats;
		file->Printf( "Benchmark of %s, %s\n%s\n%s, driver %s, video memory %d MB\n", bench.map.c_str(),
			Sys_TimeStampToStr( time( NULL ) ), cvarSystem->GetCVarString( "si_version" ), first.gpuName, first.driver, first.memoryCardMB );
		if ( bench.vr ) {
			file->Printf( "\n" );
			WriteVrResults( file );
		} else {
			file->Printf( "output %dx%d, drawn at %dx%d, %d monsters added\n\n", first.outputWidth, first.outputHeight,
				first.renderWidth, first.renderHeight, bench.monsters );
		}
		file->Printf( "%d of %d views take the graphics card longer than %.1f ms.\n", numSlow, numValid, BENCHMARK_TARGET_MS );
		file->Printf( "Lines in brackets are a part of another line or run beside it, they are not in the total.\n" );
		for ( int i = 0; i < order.Num(); i++ ) {
			const benchmarkResult_t &r = bench.results[order[i]];
			const benchmarkView_t &view = bench.views[order[i]];
			file->Printf( "\n%s: %.2f ms graphics card (worst %.2f), %d frames\n", r.name.c_str(), r.stats.gpuMs, r.stats.gpuWorstMs, r.stats.frames );
			file->Printf( "  at setviewpos %.0f %.0f %.0f %.0f %.0f 0\n", view.origin.x, view.origin.y, view.origin.z, view.angles.pitch, view.angles.yaw );
			file->Printf( "  processor per frame: building the view %.2f ms, recording it %.2f ms; frame to frame %.2f ms\n",
				r.stats.frontEndMs, r.stats.backEndMs, r.frameMs );
			file->Printf( "  game logic per frame: %.2f ms in %.2f tics; waiting for the render thread %.2f ms, for the graphics card %.2f ms, for the display %.2f ms\n",
				r.times[FRAMETIME_GAME], r.tics, r.times[FRAMETIME_SYNC], r.times[FRAMETIME_GPUWAIT], r.times[FRAMETIME_DISPLAY] );
			file->Printf( "  recording:" );
			for ( int j = 0; j < RENDERSTEP_FIRST_VIEW; j++ ) {
				file->Printf( "%s %s %.2f", j ? "," : "", RenderStep_Name( (renderStep_t)j ), r.steps[j] );
			}
			file->Printf( " ms; %.2f memory requests taking %.2f ms, %d held\n", r.memoryRequests, r.memoryMs, r.memoryHeld );
			file->Printf( "  video memory used %d MB of %d MB allowed; %d surfaces, %d clusters drawn, %.1f MB of meshes copied per frame\n", r.stats.memoryUsedMB, r.stats.memoryBudgetMB,
				r.stats.visibleInstances, r.stats.clusters, r.stats.copiedMB );
			for ( int j = 0; j < r.passes.Num(); j++ ) {
				const renderPassTime_t &p = r.passes[j];
				if ( p.avgMs >= 0.005f ) {
					file->Printf( p.counted ? "  %8.3f ms (worst %7.3f)  %s\n" : "  %8.3f ms (worst %7.3f)  [%s]\n", p.avgMs, p.worstMs, p.name );
				}
			}
		}
		for ( int i = 0; i < bench.results.Num(); i++ ) {
			if ( !bench.results[i].valid ) {
				file->Printf( "\n%s: left out, the game didn't show this view\n", bench.results[i].name.c_str() );
			}
		}
		fileSystem->CloseFile( file );
	}

	if ( bench.vr ) {
		common->Printf( "Everything is in %s\n", fileName.c_str() );
		return;
	}
	common->Printf( "---- benchmark of %s ----\n", bench.map.c_str() );
	for ( int i = 0; i < Min( 5, order.Num() ); i++ ) {
		const benchmarkResult_t &r = bench.results[order[i]];
		common->Printf( "%6.2f ms  %s\n", r.stats.gpuMs, r.name.c_str() );
	}
	common->Printf( "%d of %d views are over %.1f ms. Everything is in %s\n", numSlow, numValid, BENCHMARK_TARGET_MS, fileName.c_str() );
}

/*
====================
Finish
====================
*/
static void Finish( const char *why ) {
	if ( bench.state == BENCHMARK_MEASURE ) {
		renderStats_t stats;
		idList<renderPassTime_t> passes;
		R_Stats_End( stats, passes );
	}
	bench.state = BENCHMARK_OFF;
	R_Stats_HoldResolution( false );
	R_Stats_SetEyes( 0, 1.0f );
	GLimp_SetSwapInterval( cvarSystem->GetCVarInteger( "r_swapInterval" ) );
	if ( why ) {
		common->Printf( "benchmark: %s\n", why );
	}
	WriteResults();
	bench.views.Clear();
	bench.results.Clear();
	// back to the menu: the player has been moved around and can fly
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "disconnect\n" );
	bench.showConsole = bench.vr;
	if ( com_benchmarkQuit.GetBool() ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	}
}

/*
====================
Start
====================
*/
static void Start( void ) {
	bench.tries = 0;
	bench.current = 0;
	bench.results.Clear();
	SetState( BENCHMARK_LOADING );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "devmap %s\n", bench.map.c_str() ) );
}

/*
====================
VrTest_f
====================
*/
static void VrTest_f( const idCmdArgs &args ) {
	if ( bench.state != BENCHMARK_OFF ) {
		common->Printf( "vrTest: a benchmark is already running\n" );
		return;
	}
	bench.map = args.Argc() > 1 ? args.Argv( 1 ) : VR_MAP;
	bench.map.StripFileExtension();
	bench.monsters = 0;
	bench.vr = true;
	bench.views.Clear();
	ReadViews();
	if ( bench.views.Num() == 0 ) {
		MakeViews( VR_SPOTS );
	}
	const int numViews = Min( bench.views.Num(), VR_MAX_VIEWS );
	if ( numViews == 0 ) {
		common->Printf( "vrTest: can't find anything to look at in map '%s'\n", bench.map.c_str() );
		return;
	}
	bench.views.SetNum( numViews );
	for ( int p = 1; p < VR_PICTURES; p++ ) {
		for ( int i = 0; i < numViews; i++ ) {
			benchmarkView_t view = bench.views[i];
			view.name = va( "%s, %s", vrPictures[p].name, view.name.c_str() );
			view.commands = "";		// a second trigger would switch the effect off again
			bench.views.Append( view );
		}
	}
	Start();
}

/*
====================
Benchmark_f
====================
*/
static void Benchmark_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: benchmark <map> [number of monsters]\n" );
		return;
	}
	if ( bench.state != BENCHMARK_OFF ) {
		common->Printf( "benchmark: already running\n" );
		return;
	}
	bench.map = args.Argv( 1 );
	bench.map.StripFileExtension();
	bench.monsters = args.Argc() > 2 ? idMath::ClampInt( 0, 200, atoi( args.Argv( 2 ) ) ) : 0;
	bench.vr = false;
	bench.views.Clear();

	ReadViews();
	const bool listed = bench.views.Num() > 0;
	if ( !listed ) {
		MakeViews( com_benchmarkSpots.GetInteger() );
	}
	if ( bench.views.Num() == 0 ) {
		common->Printf( "benchmark: can't find anything to look at in map '%s'\n", bench.map.c_str() );
		return;
	}
	if ( bench.monsters > 0 ) {
		// last, because they stay: the level's list can name the place, a tour uses its first one
		benchmarkView_t view = bench.views[listed ? bench.views.Num() - 1 : 0];
		view.name = va( "%d monsters at %s", bench.monsters, view.name.c_str() );
		view.monsters = true;
		view.commands = "";		// a second trigger would switch the effect off again
		bench.views.Append( view );
	}
	Start();
}

/*
====================
BenchmarkStop_f
====================
*/
static void BenchmarkStop_f( const idCmdArgs &args ) {
	if ( bench.state != BENCHMARK_OFF ) {
		Finish( "stopped" );
	}
}

/*
====================
BenchmarkAdd_f
====================
*/
static void BenchmarkAdd_f( const idCmdArgs &args ) {
	idVec3 origin;
	idMat3 axis;
	if ( !sessLocal.IsPlayingSinglePlayer() || !R_Stats_View( origin, axis ) ) {
		common->Printf( "benchmarkAdd: only while playing\n" );
		return;
	}
	idStr map = sessLocal.GetCurrentMapName();
	map.StripLeading( "maps/" );
	const idStr fileName = ViewFileName( map );
	const idAngles angles = axis.ToAngles();
	idStr name = args.Argc() > 1 ? args.Args() : va( "%.0f %.0f %.0f", origin.x, origin.y, origin.z );
	name.Replace( "\"", "" );
	idFile *file = fileSystem->OpenFileAppend( fileName, false, "fs_savepath" );
	if ( !file ) {
		common->Warning( "benchmarkAdd: can't write '%s'", fileName.c_str() );
		return;
	}
	file->Printf( "%.1f %.1f %.1f %.1f %.1f 0 \"%s\"\n", origin.x, origin.y, origin.z, angles.pitch, angles.yaw, name.c_str() );
	fileSystem->CloseFile( file );
	common->Printf( "benchmarkAdd: '%s' is in %s\n", name.c_str(), fileName.c_str() );
}

/*
====================
Benchmark_Init
====================
*/
void Benchmark_Init( void ) {
	cmdSystem->AddCommand( "benchmark", Benchmark_f, CMD_FL_SYSTEM, "measures what each drawing step costs in a level: benchmark <map> [number of monsters]", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "vrTest", VrTest_f, CMD_FL_SYSTEM, "measures the frame rate with both eyes of a headset drawn into the window, takes a few minutes: vrTest [map]", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "benchmarkAdd", BenchmarkAdd_f, CMD_FL_SYSTEM, "adds the current view to the level's benchmark" );
	cmdSystem->AddCommand( "benchmarkStop", BenchmarkStop_f, CMD_FL_SYSTEM, "ends the benchmark and writes down what it has" );
}

/*
====================
GoToView
====================
*/
static void GoToView( const benchmarkView_t &view ) {
	cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "setviewpos %f %f %f %f %f 0\n", view.origin.x, view.origin.y, view.origin.z,
		view.angles.pitch, view.angles.yaw ) );
}

/*
====================
ShowsView

	Cutscenes and scripted cameras show something else than the player's view
====================
*/
static bool ShowsView( const benchmarkView_t &view ) {
	idVec3 origin;
	idMat3 axis;
	if ( !R_Stats_View( origin, axis ) ) {
		return false;
	}
	// the player may land or duck there, which moves the eyes down
	const idVec3 off = origin - view.origin;
	return off.ToVec2().LengthSqr() < Square( 32.0f ) && idMath::Fabs( off.z ) < 80.0f;
}

/*
====================
SpawnMonsters
====================
*/
static void SpawnMonsters( const benchmarkView_t &view ) {
	const idAngles yaw( 0.0f, view.angles.yaw, 0.0f );
	const idVec3 forward = yaw.ToForward();
	const idVec3 right = yaw.ToMat3()[1];
	const int perRow = 6;
	for ( int i = 0; i < bench.monsters; i++ ) {
		const float side = ( ( i % perRow ) - ( perRow - 1 ) * 0.5f ) * 48.0f;
		const idVec3 at = view.origin + forward * ( 120.0f + ( i / perRow ) * 56.0f ) + right * side - idVec3( 0.0f, 0.0f, BENCHMARK_EYE_HEIGHT - 4.0f );
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "spawn %s origin \"%.1f %.1f %.1f\"\n", com_benchmarkMonster.GetString(), at.x, at.y, at.z ) );
	}
}

/*
====================
ShowConsole

	The player started vrTest from a menu button, and the console is where the numbers are
====================
*/
static void ShowConsole( void ) {
	if ( !console->Active() ) {
		sysEvent_t event = {};
		event.evType = SE_KEY;
		event.evValue = K_CONSOLE;
		event.evValue2 = 1;
		console->ProcessEvent( &event, false );
	}
}

/*
====================
Benchmark_Frame
====================
*/
void Benchmark_Frame( void ) {
	if ( bench.state == BENCHMARK_OFF ) {
		if ( bench.showConsole && sessLocal.GetActiveMenu() ) {
			bench.showConsole = false;
			ShowConsole();
		}
		return;
	}
	bench.frames++;
	const int seconds = ( Sys_Milliseconds() - bench.stateTime ) / 1000;

	// com_fixedTic 1 gives every frame one step of the game, so a slow test machine
	// animates and updates the monsters like a game at 60 FPS
	if ( !sessLocal.IsPlayingSinglePlayer( true ) ) {
		// the level is loading, or the player left it
		if ( bench.state != BENCHMARK_LOADING ) {
			Finish( "the level was left" );
		} else if ( seconds > BENCHMARK_LOAD_SECONDS || ( bench.frames > 10 && !sessLocal.IsLoadingMap() && seconds > 5 ) ) {
			Finish( "the level didn't start" );
		}
		return;
	}

	const benchmarkView_t &view = bench.views[bench.current];
	switch ( bench.state ) {
		case BENCHMARK_LOADING:
			console->Close();
			GLimp_SetSwapInterval( 0 );		// not the cvar: a crash must not leave the player without vsync
			R_Stats_HoldResolution( true );
			cmdSystem->BufferCommandText( CMD_EXEC_NOW, "god\nnotarget\nnoclip\n" );
			SetState( BENCHMARK_GO );
			break;
		case BENCHMARK_GO:
			if ( bench.vr ) {
				const benchmarkPicture_t &picture = vrPictures[bench.current / ( bench.views.Num() / VR_PICTURES )];
				R_Stats_SetEyes( picture.eyes, picture.scale );
			}
			GoToView( view );
			if ( bench.tries == 0 && view.commands.Length() ) {
				cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "%s\n", view.commands.c_str() ) );
			}
			if ( view.monsters && bench.tries == 0 ) {
				SpawnMonsters( view );
			}
			SetState( BENCHMARK_SETTLE );
			break;
		case BENCHMARK_SETTLE:
			if ( bench.frames < com_benchmarkSettle.GetInteger() ) {
				break;
			}
			if ( !ShowsView( view ) ) {
				// a cutscene at the start of the level can be skipped like the player does it, or plays to its end
				if ( bench.current == 0 && bench.tries * com_benchmarkSettle.GetInteger() < BENCHMARK_CINEMATIC_SECONDS * 60 ) {
					idUserInterface *gui = NULL;
					game->HandleESC( &gui );
					if ( bench.tries++ % 10 == 0 ) {
						idVec3 origin( vec3_origin );
						idMat3 axis;
						R_Stats_View( origin, axis );
						common->Printf( "benchmark: waiting for the first view, the camera is at %s (a cutscene?)\n", origin.ToString( 0 ) );
					}
					SetState( BENCHMARK_GO );
					break;
				}
				benchmarkResult_t skipped;
				memset( &skipped.stats, 0, sizeof( skipped.stats ) );
				skipped.name = view.name;
				skipped.frameMs = 0.0f;
				skipped.valid = false;
				bench.results.Append( skipped );
			} else {
				R_Stats_Begin();
				bench.measureStart = Sys_MillisecondsPrecise();
				for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
					bench.startTimes[i] = FrameTimes_Ms( (frameTime_t)i );
				}
				bench.startTics = FrameTimes_Tics();
				for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
					bench.startSteps[i] = RenderStep_Ms( (renderStep_t)i );
				}
				int held;
				VK_MemoryRequests( bench.startRequests, bench.startMemoryMs, held );
				SetState( BENCHMARK_MEASURE );
				break;
			}
			bench.tries = 0;
			if ( ++bench.current >= bench.views.Num() ) {
				Finish( NULL );
			} else {
				SetState( BENCHMARK_GO );
			}
			break;
		case BENCHMARK_MEASURE: {
			// at least a few frames, however long a slow machine takes for them
			if ( R_Stats_Frames() < com_benchmarkFrames.GetInteger() && ( seconds < 60 || ( R_Stats_Frames() < 3 && seconds < 600 ) ) ) {
				if ( com_benchmarkWalk.GetFloat() != 0.0f ) {
					// 60 frames forward, 60 back
					const int step = bench.frames % 120;
					benchmarkView_t at = view;
					at.origin += idAngles( 0.0f, view.angles.yaw, 0.0f ).ToForward() * ( com_benchmarkWalk.GetFloat() * ( step < 60 ? step : 120 - step ) );
					GoToView( at );
				}
				break;
			}
			benchmarkResult_t result;
			result.name = view.name;
			result.frameMs = (float)( ( Sys_MillisecondsPrecise() - bench.measureStart ) / Max( 1, bench.frames ) );
			for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
				result.times[i] = (float)( ( FrameTimes_Ms( (frameTime_t)i ) - bench.startTimes[i] ) / Max( 1, bench.frames ) );
			}
			result.tics = (float)( FrameTimes_Tics() - bench.startTics ) / Max( 1, bench.frames );
			for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
				result.steps[i] = (float)( ( RenderStep_Ms( (renderStep_t)i ) - bench.startSteps[i] ) / Max( 1, bench.frames ) );
			}
			int requests;
			double memoryMs;
			VK_MemoryRequests( requests, memoryMs, result.memoryHeld );
			result.memoryRequests = (float)( requests - bench.startRequests ) / Max( 1, bench.frames );
			result.memoryMs = (float)( memoryMs - bench.startMemoryMs ) / Max( 1, bench.frames );
			R_Stats_End( result.stats, result.passes );
			result.valid = result.stats.frames > 0;
			bench.results.Append( result );
			if ( com_benchmarkShots.GetBool() && !bench.vr ) {	// screenshots only take a part as large as the window
				idStr shot = bench.map;
				shot.Replace( "/", "_" );
				cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "screenshot benchmarks/pictures/%s_view%02d.tga\n", shot.c_str(), bench.current + 1 ) );
			}
			common->Printf( "benchmark %d/%d: %s %.2f ms\n", bench.current + 1, bench.views.Num(), result.name.c_str(), result.stats.gpuMs );
			bench.tries = 0;
			SetState( BENCHMARK_GO );
			if ( ++bench.current >= bench.views.Num() ) {
				Finish( NULL );
			}
			break;
		}
		default:
			break;
	}
}
