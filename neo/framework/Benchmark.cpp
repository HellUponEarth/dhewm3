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

===========================================================================
*/


// Code Modification - Benchmark: this whole file is new.
// Frame rate problems were found by playing until something felt slow and then guessing at the cause. This runs the
// same views of a level the same way every time and writes down what each drawing step costs, so that the most
// expensive one gets fixed first and a change can be compared with the build before it.
//
// GPU times come from the timers that dynamic resolution takes anyway. The resolution is held at its maximum during
// a run, otherwise a slow view would hide by dropping it.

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
#include "framework/Session_local.h"
#include "renderer/RenderStats.h"
#include "framework/Benchmark.h"
#include "framework/FrameTimes.h"	// Code Modification - Slow Frame Log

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
	float						times[FRAMETIME_COUNT];	// per frame	// Code Modification - Slow Frame Log
	float						tics;		// per frame	// Code Modification - Slow Frame Log
	float						steps[RENDERSTEP_COUNT];	// per frame, of the recording
	float						memoryRequests, memoryMs;	// per frame
	int							memoryHeld;
	bool						valid;
} benchmarkResult_t;

typedef struct {
	benchmarkState_t			state;
	idStr						map;
	int							monsters;
	idList<benchmarkView_t>		views;
	idList<benchmarkResult_t>	results;
	int							current;
	int							frames;			// in the current state
	int							stateTime;		// Sys_Milliseconds() when it began
	double						measureStart;
	double						startTimes[FRAMETIME_COUNT];	// Code Modification - Slow Frame Log
	int							startTics;		// Code Modification - Slow Frame Log
	double						startSteps[RENDERSTEP_COUNT];
	int							startRequests;
	double						startMemoryMs;
	int							measuredFrames;
	int							tries;
} benchmark_t;

static benchmark_t	bench;

bool Benchmark_Active( void ) {
	return bench.state != BENCHMARK_OFF;
}

static void SetState( benchmarkState_t state ) {
	bench.state = state;
	bench.frames = 0;
	bench.stateTime = Sys_Milliseconds();
}

static idStr ViewFileName( const char *map ) {
	idStr name = map;
	name.StripFileExtension();
	return va( "benchmarks/%s.txt", name.c_str() );
}

/*
=================
ReadViews

One view per line: x y z pitch yaw roll "name" ["console commands"]
=================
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
=================
MakeViews

A tour for levels without a list: places where somebody stands (monsters, items, players), as far apart from each
other as possible, looking in four directions.
=================
*/
static void MakeViews( void ) {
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
	const int spots = Min( com_benchmarkSpots.GetInteger(), places.Num() );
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
=================
WriteResults
=================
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

	idStr name = bench.map;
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
		file->Printf( "output %dx%d, drawn at %dx%d, %d monsters added\n\n", first.outputWidth, first.outputHeight,
			first.renderWidth, first.renderHeight, bench.monsters );
		file->Printf( "%d of %d views take the graphics card longer than %.1f ms.\n", numSlow, numValid, BENCHMARK_TARGET_MS );
		file->Printf( "Lines in brackets are a part of another line or run beside it, they are not in the total.\n" );
		for ( int i = 0; i < order.Num(); i++ ) {
			const benchmarkResult_t &r = bench.results[order[i]];
			const benchmarkView_t &view = bench.views[order[i]];
			file->Printf( "\n%s: %.2f ms graphics card (worst %.2f), %d frames\n", r.name.c_str(), r.stats.gpuMs, r.stats.gpuWorstMs, r.stats.frames );
			file->Printf( "  at setviewpos %.0f %.0f %.0f %.0f %.0f 0\n", view.origin.x, view.origin.y, view.origin.z, view.angles.pitch, view.angles.yaw );
			file->Printf( "  processor per frame: building the view %.2f ms, recording it %.2f ms; frame to frame %.2f ms\n",
				r.stats.frontEndMs, r.stats.backEndMs, r.frameMs );
			// Code Modification - Slow Frame Log
			file->Printf( "  game logic per frame: %.2f ms in %.2f tics; waiting for the render thread %.2f ms, for the graphics card %.2f ms, for the display %.2f ms\n",
				r.times[FRAMETIME_GAME], r.tics, r.times[FRAMETIME_SYNC], r.times[FRAMETIME_GPUWAIT], r.times[FRAMETIME_DISPLAY] );
			// End of Code Modification - Slow Frame Log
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

	common->Printf( "---- benchmark of %s ----\n", bench.map.c_str() );
	for ( int i = 0; i < Min( 5, order.Num() ); i++ ) {
		const benchmarkResult_t &r = bench.results[order[i]];
		common->Printf( "%6.2f ms  %s\n", r.stats.gpuMs, r.name.c_str() );
	}
	common->Printf( "%d of %d views are over %.1f ms. Everything is in %s\n", numSlow, numValid, BENCHMARK_TARGET_MS, fileName.c_str() );
}

static void Finish( const char *why ) {
	if ( bench.state == BENCHMARK_MEASURE ) {
		renderStats_t stats;
		idList<renderPassTime_t> passes;
		R_Stats_End( stats, passes );
	}
	bench.state = BENCHMARK_OFF;
	R_Stats_HoldResolution( false );
	GLimp_SetSwapInterval( cvarSystem->GetCVarInteger( "r_swapInterval" ) );
	if ( why ) {
		common->Printf( "benchmark: %s\n", why );
	}
	WriteResults();
	bench.views.Clear();
	bench.results.Clear();
	// back to the menu: the player has been moved around and can fly
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "disconnect\n" );
	if ( com_benchmarkQuit.GetBool() ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	}
}

/*
=================
Benchmark_f
=================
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
	bench.views.Clear();
	bench.results.Clear();
	bench.current = 0;

	ReadViews();
	const bool listed = bench.views.Num() > 0;
	if ( !listed ) {
		MakeViews();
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
	bench.tries = 0;
	SetState( BENCHMARK_LOADING );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "devmap %s\n", bench.map.c_str() ) );
}

static void BenchmarkStop_f( const idCmdArgs &args ) {
	if ( bench.state != BENCHMARK_OFF ) {
		Finish( "stopped" );
	}
}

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

void Benchmark_Init( void ) {
	cmdSystem->AddCommand( "benchmark", Benchmark_f, CMD_FL_SYSTEM, "measures what each drawing step costs in a level: benchmark <map> [number of monsters]", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "benchmarkAdd", BenchmarkAdd_f, CMD_FL_SYSTEM, "adds the current view to the level's benchmark" );
	cmdSystem->AddCommand( "benchmarkStop", BenchmarkStop_f, CMD_FL_SYSTEM, "ends the benchmark and writes down what it has" );
}

static void GoToView( const benchmarkView_t &view ) {
	cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "setviewpos %f %f %f %f %f 0\n", view.origin.x, view.origin.y, view.origin.z,
		view.angles.pitch, view.angles.yaw ) );
}

// cutscenes and scripted cameras show something else than the player's view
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

void Benchmark_Frame( void ) {
	if ( bench.state == BENCHMARK_OFF ) {
		return;
	}
	bench.frames++;
	const int seconds = ( Sys_Milliseconds() - bench.stateTime ) / 1000;

	// Code Modification - Monster Crowds: com_fixedTic 1 gives every frame one step of the game, so a slow test machine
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
				// Code Modification - Slow Frame Log
				for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
					bench.startTimes[i] = FrameTimes_Ms( (frameTime_t)i );
				}
				bench.startTics = FrameTimes_Tics();
				for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
					bench.startSteps[i] = RenderStep_Ms( (renderStep_t)i );
				}
				int held;
				VK_MemoryRequests( bench.startRequests, bench.startMemoryMs, held );
				// End of Code Modification - Slow Frame Log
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
			// Code Modification - Slow Frame Log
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
			// End of Code Modification - Slow Frame Log
			R_Stats_End( result.stats, result.passes );
			result.valid = result.stats.frames > 0;
			bench.results.Append( result );
			if ( com_benchmarkShots.GetBool() ) {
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
// End of Code Modification - Benchmark
