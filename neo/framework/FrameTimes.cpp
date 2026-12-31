/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	Where the time of a frame goes, see FrameTimes.h. When the game gets slower than com_slowLogFps, SlowLog_Frame writes a
	block that starts with "slow:" to the log.

	New step to measure:	a value in renderStep_t, its name in RenderStep_Name, and idStepWatch::Step where it ends

===============================================================================
*/

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "framework/Benchmark.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h"
#include "framework/Session_local.h"
#include "renderer/RenderStats.h"
#include "framework/FrameTimes.h"
#include "sys/crash_public.h"

static idCVar com_slowLog( "com_slowLog", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE,
	"while the game is slower than com_slowLogFps, write to the log every few seconds where the time goes" );
static idCVar com_slowLogFps( "com_slowLogFps", "50", CVAR_SYSTEM | CVAR_INTEGER | CVAR_ARCHIVE,
	"com_slowLog: frames per second below which the game counts as slow", 1, 1000 );

static const double	SLOWLOG_WINDOW_MS = 1000.0;		// this long under the limit starts a measurement
static const int	SLOWLOG_FRAMES = 40;			// frames to measure
static const double	SLOWLOG_LONGEST_MS = 4000.0;	// ... or this long
static const double	SLOWLOG_PAUSE_MS = 8000.0;		// a long fight must not fill the log
static const int	SLOWLOG_PASSES = 8;
static const double	SLOWLOG_STOP_MS = 100.0;		// a single frame this long gets a line of its own
static const int	SLOWLOG_STOPS = 500;			// ... this often per run of the program
static const double	SLOWLOG_LEVEL_MS = 60000.0;		// the line about the whole level comes this often
static const float	SLOWLOG_PART_MS = 0.3f;			// parts of a pass that take less aren't worth a line

static std::atomic<long long>	timeSums[FRAMETIME_COUNT];		// microseconds
static std::atomic<int>			ticSum;

/*
====================
FrameTimes_Add
====================
*/
void FrameTimes_Add( frameTime_t what, double ms ) {
	timeSums[what].fetch_add( (long long)( ms * 1000.0 ), std::memory_order_relaxed );
}

/*
====================
FrameTimes_AddTic
====================
*/
void FrameTimes_AddTic( void ) {
	ticSum.fetch_add( 1, std::memory_order_relaxed );
}

/*
====================
FrameTimes_Ms
====================
*/
double FrameTimes_Ms( frameTime_t what ) {
	return timeSums[what].load( std::memory_order_relaxed ) * 0.001;
}

/*
====================
FrameTimes_Tics
====================
*/
int FrameTimes_Tics( void ) {
	return ticSum.load( std::memory_order_relaxed );
}

static double					mouseRead;			// of the frame that is being made, main thread
static std::atomic<double>		mouseReadDrawn;		// of the frame the back end draws
static std::atomic<long long>	mouseDelaySum;		// microseconds
static std::atomic<int>			mouseDelayFrames;

/*
====================
MouseDelay_Read
====================
*/
void MouseDelay_Read( double time ) {
	mouseRead = time;
}

/*
====================
MouseDelay_HandOver
====================
*/
void MouseDelay_HandOver( void ) {
	mouseReadDrawn.store( mouseRead );
	mouseRead = 0.0;
}

/*
====================
MouseDelay_TakeRead
====================
*/
double MouseDelay_TakeRead( void ) {
	return mouseReadDrawn.exchange( 0.0 );
}

/*
====================
MouseDelay_Finished
====================
*/
void MouseDelay_Finished( double time ) {
	mouseDelaySum.fetch_add( (long long)( ( Sys_MillisecondsPrecise() - time ) * 1000.0 ), std::memory_order_relaxed );
	mouseDelayFrames.fetch_add( 1, std::memory_order_relaxed );
}

static std::atomic<long long>	stepSums[RENDERSTEP_COUNT];		// microseconds

/*
====================
RenderStep_Add
====================
*/
void RenderStep_Add( renderStep_t step, double ms ) {
	stepSums[step].fetch_add( (long long)( ms * 1000.0 ), std::memory_order_relaxed );
}

/*
====================
RenderStep_Ms
====================
*/
double RenderStep_Ms( renderStep_t step ) {
	return stepSums[step].load( std::memory_order_relaxed ) * 0.001;
}

/*
====================
RenderStep_Name
====================
*/
const char *RenderStep_Name( renderStep_t step ) {
	static const char *names[RENDERSTEP_COUNT] = { "3D walls", "scene", "ray tracing structures", "lighting setup", "effects setup",
		"recording passes", "submitting", "single surfaces", "post", "end of frame",
		"finding what is in sight", "lights", "smoke", "animated bodies", "other models", "decals", "glass", "mirrors and screens" };
	return names[step];
}

static idStr	slowestModel;		// since the window started
static double	slowestModelMs;

/*
====================
ViewStep_Model
====================
*/
void ViewStep_Model( const char *name, double ms ) {
	if ( ms > slowestModelMs ) {
		slowestModelMs = ms;
		slowestModel = name;
	}
}

typedef struct {
	double		ms;
	double		bytes;
	int			surfaces;
} sceneModel_t;

static const int SLOWLOG_SCENE_MODELS = 4;
static std::atomic<bool> sceneMeasuring;
static std::mutex sceneMutex;				// the render thread writes, the main thread reads
static std::unordered_map<std::string, sceneModel_t> sceneModels;

/*
====================
SlowLog_Measuring
====================
*/
bool SlowLog_Measuring( void ) {
	return sceneMeasuring.load( std::memory_order_relaxed );
}

/*
====================
SceneStep_Model
====================
*/
void SceneStep_Model( const char *name, double ms, size_t copiedBytes ) {
	std::lock_guard<std::mutex> lock( sceneMutex );
	sceneModel_t &m = sceneModels[name];		// starts at zero
	m.ms += ms;
	m.bytes += copiedBytes;
	m.surfaces++;
}

/*
====================
MeasureScene
====================
*/
static void MeasureScene( bool on ) {
	std::lock_guard<std::mutex> lock( sceneMutex );
	sceneModels.clear();
	sceneMeasuring.store( on, std::memory_order_relaxed );
}

/*
====================
WriteSceneModels
====================
*/
static void WriteSceneModels( double frames ) {
	std::lock_guard<std::mutex> lock( sceneMutex );
	double bytes = 0.0;
	std::vector< std::pair<double, std::string> > order;
	for ( const std::pair<const std::string, sceneModel_t> &m : sceneModels ) {
		bytes += m.second.bytes;
		order.push_back( std::make_pair( -m.second.ms, m.first ) );
	}
	std::sort( order.begin(), order.end() );
	idStr line = va( "    scene: %.1f MB of meshes copied in each frame; most time:", bytes / frames / ( 1024.0 * 1024.0 ) );
	for ( size_t i = 0; i < order.size() && i < SLOWLOG_SCENE_MODELS; i++ ) {
		const sceneModel_t &m = sceneModels[order[i].second];
		line += va( "%s %.2f ms %.1f MB in %.1f surfaces %s", i ? "," : "", m.ms / frames, m.bytes / frames / ( 1024.0 * 1024.0 ),
			m.surfaces / frames, order[i].second.c_str() );
	}
	common->Printf( "%s\n", line.c_str() );
}

/*
====================
StepLine
====================
*/
static idStr StepLine( const double *before, int first, int end, double frames ) {
	idStr line = "    ";
	for ( int i = first; i < end; i++ ) {
		line += va( "%s%s %.1f", i > first ? ", " : "", RenderStep_Name( (renderStep_t)i ), ( RenderStep_Ms( (renderStep_t)i ) - before[i] ) / frames );
	}
	return line;
}

/*
====================
idStepWatch::idStepWatch
====================
*/
idStepWatch::idStepWatch( void ) {
	last = Sys_MillisecondsPrecise();
}

/*
====================
idStepWatch::Step
====================
*/
void idStepWatch::Step( renderStep_t step ) {
	const double now = Sys_MillisecondsPrecise();
	RenderStep_Add( step, now - last );
	last = now;
}

/*
====================
idViewStepWatch::idViewStepWatch
====================
*/
idViewStepWatch::idViewStepWatch( bool on ) : on( on ), last( 0.0 ) {
	Restart();
}

/*
====================
idViewStepWatch::Restart
====================
*/
void idViewStepWatch::Restart( void ) {
	if ( on ) {
		last = Sys_MillisecondsPrecise();
	}
}

/*
====================
idViewStepWatch::Step
====================
*/
void idViewStepWatch::Step( renderStep_t step ) {
	if ( on ) {
		const double now = Sys_MillisecondsPrecise();
		RenderStep_Add( step, now - last );
		last = now;
	}
}

typedef struct {
	double		start;
	double		last;			// the frame before
	double		worst;
	int			frames;
	int			tics;
	double		sums[FRAMETIME_COUNT];
	double		steps[RENDERSTEP_COUNT];
	int			memoryRequests;
	double		memoryMs;
} slowWindow_t;

/*
====================
StartWindow
====================
*/
static void StartWindow( slowWindow_t &w, double now ) {
	w.start = w.last = now;
	w.worst = 0.0;
	w.frames = 0;
	w.tics = FrameTimes_Tics();
	for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
		w.sums[i] = FrameTimes_Ms( (frameTime_t)i );
	}
	for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
		w.steps[i] = RenderStep_Ms( (renderStep_t)i );
	}
	slowestModel.Clear();
	slowestModelMs = 0.0;
	int live;
	VK_MemoryRequests( w.memoryRequests, w.memoryMs, live );
}

/*
====================
Slowest

	what the frame had to wait for most; the threads work side by side, so the longest one decides
====================
*/
static const char *Slowest( const double *ms ) {
	const double view = ms[FRAMETIME_FRONTEND];
	const double game = ms[FRAMETIME_GAME];
	const double recording = ms[FRAMETIME_BACKEND];
	// waiting for the card is only there if the card is the slowest of them
	if ( ms[FRAMETIME_GPUWAIT] + ms[FRAMETIME_DELAY] > 0.1 * ( game + view + recording ) ) {
		return "the graphics card";
	}
	if ( recording > game + view ) {
		return "the render thread";
	}
	return game > view ? "game logic" : "building the view";
}

// The blocks and stops only show the bad moments. This line says how much of the time in a level they were, and it comes every
// minute, so that a crash takes little of it away.
typedef struct {
	idStr		map;			// kept, because the line may be written when the next level is already named
	double		ms;
	int			frames;
	double		second;			// the second that is being counted
	int			secondFrames;
	int			seconds;
	int			under55;		// not 60: with vsync a perfect second can have 59
	int			under30;
	int			stops;
	double		longestStop;
	double		written;		// ms at the last line
	double		mouseDelay;		// ms, all frames since the program started, at the last line
	int			mouseFrames;
} levelTotals_t;

static levelTotals_t	level;

static const int	SLOWLOG_WAY_SECONDS = 20;		// seconds of the player's way in one line
static idStr		way;							// not written yet
static int			waySeconds;

/*
====================
WriteWay

	The blocks only know the slow places. The way, with the speed of every second of it, also tells which places are fast and
	which were never visited; tools/perf/slowmap.py draws it.
====================
*/
static void WriteWay( void ) {
	if ( waySeconds > 0 ) {
		common->Printf( "way: %s:%s\n", level.map.c_str(), way.c_str() );
	}
	way.Clear();
	waySeconds = 0;
}

/*
====================
AddWaySecond
====================
*/
static void AddWaySecond( double fps ) {
	idVec3 origin( vec3_origin );
	idMat3 axis( mat3_identity );
	R_Stats_View( origin, axis );
	way += va( "%s %.0f %.0f %.0f %.0f %.0f", waySeconds ? "," : "", origin.x, origin.y, origin.z, axis.ToAngles().yaw, fps );
	if ( ++waySeconds == SLOWLOG_WAY_SECONDS ) {
		WriteWay();
	}
}

/*
====================
WriteLevel
====================
*/
static void WriteLevel( void ) {
	WriteWay();
	if ( level.seconds < 1 || level.ms == level.written ) {
		return;
	}
	level.written = level.ms;
	common->Printf( "level: %s, %.0f s played, %.1f FPS on average, %.1f %% of the time under 55 FPS, %.1f %% under 30, %d stops, longest %.0f ms\n",
		level.map.c_str(), level.ms / 1000.0, level.frames * 1000.0 / level.ms, level.under55 * 100.0 / level.seconds,
		level.under30 * 100.0 / level.seconds, level.stops, level.longestStop );
	const double mouseDelay = mouseDelaySum.load() * 0.001;
	const int mouseFrames = mouseDelayFrames.load();
	if ( mouseFrames > level.mouseFrames ) {
		common->Printf( "mouse: a picture is finished %.1f ms after the mouse was read for it, on average since the last such line\n",
			( mouseDelay - level.mouseDelay ) / ( mouseFrames - level.mouseFrames ) );
	}
	level.mouseDelay = mouseDelay;
	level.mouseFrames = mouseFrames;
}

/*
====================
CountLevelFrame
====================
*/
static void CountLevelFrame( double ms ) {
	level.ms += ms;
	level.frames++;
	level.second += ms;
	level.secondFrames++;
	if ( ms >= SLOWLOG_STOP_MS ) {
		level.stops++;
		level.longestStop = Max( level.longestStop, ms );
	}
	if ( level.second >= 1000.0 ) {
		const double fps = level.secondFrames * 1000.0 / level.second;
		level.seconds++;
		level.under55 += fps < 55.0;
		level.under30 += fps < 30.0;
		AddWaySecond( fps );
		level.second = 0.0;
		level.secondFrames = 0;
	}
	if ( level.ms - level.written >= SLOWLOG_LEVEL_MS ) {
		WriteLevel();
	}
}

// Files opened since the last frame. The first name is enough to see what was loaded: a monster's model comes before its
// textures and sounds.
static std::atomic<int>	filesOpened;
static std::mutex		firstFileLock;
static std::string		firstFile;

/*
====================
SlowLog_File
====================
*/
void SlowLog_File( const char *name ) {
	if ( filesOpened++ == 0 ) {
		std::lock_guard<std::mutex> lock( firstFileLock );
		firstFile = name;
	}
}

/*
====================
WriteSlowLog
====================
*/
static void WriteSlowLog( const slowWindow_t &w, double now, const renderStats_t &stats, const idList<renderPassTime_t> &passes ) {
	const double frames = Max( 1, w.frames );
	double ms[FRAMETIME_COUNT];
	for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
		ms[i] = ( FrameTimes_Ms( (frameTime_t)i ) - w.sums[i] ) / frames;
	}
	const double frameMs = ( now - w.start ) / frames;
	idVec3 origin( vec3_origin );
	idMat3 axis( mat3_identity );
	R_Stats_View( origin, axis );
	common->Printf( "slow: %.0f FPS, %.1f ms per frame (worst %.1f) in %s at %.0f %.0f %.0f %.0f, limited by %s\n", 1000.0 / Max( frameMs, 0.001 ), frameMs, w.worst,
		sessLocal.GetCurrentMapName(), origin.x, origin.y, origin.z, axis.ToAngles().yaw, Slowest( ms ) );
	common->Printf( "  main thread: game logic %.1f ms in %.1f tics, building the view %.1f, waiting for the render thread %.1f, frame limit %.1f, reading the mouse later %.1f\n",
		ms[FRAMETIME_GAME], ( FrameTimes_Tics() - w.tics ) / frames, ms[FRAMETIME_FRONTEND], ms[FRAMETIME_SYNC], ms[FRAMETIME_LIMIT],
		ms[FRAMETIME_DELAY] );
	common->Printf( "%s; slowest model %.1f %s\n", StepLine( w.steps, RENDERSTEP_FIRST_VIEW, RENDERSTEP_COUNT, frames ).c_str(), slowestModelMs, slowestModel.c_str() );
	common->Printf( "  render thread: recording %.1f ms, waiting for the graphics card %.1f, for the display %.1f\n",
		ms[FRAMETIME_BACKEND], ms[FRAMETIME_GPUWAIT], ms[FRAMETIME_DISPLAY] );

	const idStr line = StepLine( w.steps, 0, RENDERSTEP_FIRST_VIEW, frames );
	int requests, live;
	double memoryMs;
	VK_MemoryRequests( requests, memoryMs, live );
	common->Printf( "%s; %.1f memory requests taking %.1f, %d held\n", line.c_str(), ( requests - w.memoryRequests ) / frames, ( memoryMs - w.memoryMs ) / frames, live );
	WriteSceneModels( frames );

	if ( stats.frames > 0 ) {
		common->Printf( "  graphics card: %.1f ms (worst %.1f) spread over %.1f, at %dx%d, %d surfaces, memory %d of %d MB\n", stats.gpuMs, stats.gpuWorstMs, stats.gpuWholeMs,
			stats.renderWidth, stats.renderHeight, stats.visibleInstances, stats.memoryUsedMB, stats.memoryBudgetMB );
		int shown = 0;
		for ( int i = 0; i < passes.Num() && shown < SLOWLOG_PASSES; i++ ) {
			if ( passes[i].counted ) {
				common->Printf( "    %5.2f ms  %s\n", passes[i].avgMs, passes[i].name );
				shown++;
			}
		}
		// Not in the sum: what the largest passes are made of (the frame list draws everything from the smoke to the
		// HUD), and the async compute passes, which the graphics queue may have to wait for (GI world, fog)
		idStr parts;
		for ( int i = 0; i < passes.Num(); i++ ) {
			if ( !passes[i].counted && passes[i].avgMs >= SLOWLOG_PART_MS ) {
				parts += va( "%s%s %.2f", parts.Length() ? ", " : "", passes[i].name, passes[i].avgMs );
			}
		}
		if ( parts.Length() ) {
			common->Printf( "    parts of these and async compute: %s\n", parts.c_str() );
		}
	}
	// The card works for all programs in turn: an editor or a recorder in the background makes every frame longer
	// without showing up in the game's own pass times
	const crashShared_t *watcher = Sys_CrashShared();
	if ( watcher && watcher->otherGpuUse[0] ) {
		common->Printf( "  other apps on the graphics card: %s\n", watcher->otherGpuUse );
	}
}

typedef struct {
	double		sums[FRAMETIME_COUNT];
	double		steps[RENDERSTEP_COUNT];
	int			tics;
	int			shaders;
	double		shaderMs;
} frameSums_t;

/*
====================
WriteStop

	One long frame between fast ones hardly shows in the averages of a window, and often no window is open at all, so it gets
	its own line. The render thread is a frame behind: what it did can be in the line of the next frame.
====================
*/
static void WriteStop( double frameMs, frameSums_t &before ) {
	static int written;
	const int files = filesOpened.exchange( 0 );
	frameSums_t now;
	for ( int i = 0; i < FRAMETIME_COUNT; i++ ) {
		now.sums[i] = FrameTimes_Ms( (frameTime_t)i );
	}
	for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
		now.steps[i] = RenderStep_Ms( (renderStep_t)i );
	}
	now.tics = FrameTimes_Tics();
	VK_LatePipelines( now.shaders, now.shaderMs );
	if ( frameMs >= SLOWLOG_STOP_MS && written < SLOWLOG_STOPS ) {
		written++;
		idVec3 origin( vec3_origin );
		idMat3 axis( mat3_identity );
		R_Stats_View( origin, axis );
		idStr line = va( "stop: %.0f ms in %s at %.0f %.0f %.0f: game logic %.0f in %d tics, building the view %.0f, waiting for the render thread %.0f, recording %.0f, graphics card %.0f",
			frameMs, sessLocal.GetCurrentMapName(), origin.x, origin.y, origin.z, now.sums[FRAMETIME_GAME] - before.sums[FRAMETIME_GAME], now.tics - before.tics,
			now.sums[FRAMETIME_FRONTEND] - before.sums[FRAMETIME_FRONTEND], now.sums[FRAMETIME_SYNC] - before.sums[FRAMETIME_SYNC],
			now.sums[FRAMETIME_BACKEND] - before.sums[FRAMETIME_BACKEND], now.sums[FRAMETIME_GPUWAIT] - before.sums[FRAMETIME_GPUWAIT] );
		for ( int i = 0; i < RENDERSTEP_COUNT; i++ ) {
			const double ms = now.steps[i] - before.steps[i];
			if ( ms >= frameMs * 0.1 ) {
				line += va( "; %s %.0f", RenderStep_Name( (renderStep_t)i ), ms );
			}
		}
		if ( now.shaders > before.shaders ) {
			line += va( "; %d shaders prepared, %.0f", now.shaders - before.shaders, now.shaderMs - before.shaderMs );
		}
		if ( files > 0 ) {
			std::lock_guard<std::mutex> lock( firstFileLock );
			line += va( "; %d files opened, first %s", files, firstFile.c_str() );
		}
		common->Printf( "%s\n", line.c_str() );
	}
	before = now;
}

static bool		slowLogFresh = true;		// what was measured so far doesn't count

/*
====================
SlowLog_Frame

	The pass times need a few extra timers on the graphics card, so they are only taken for the frames that get logged.
====================
*/
void SlowLog_Frame( void ) {
	static slowWindow_t	window;
	static bool			measuring;
	static double		quietUntil;
	static frameSums_t	lastFrame;

	// the benchmark collects for itself and starts over whatever was collected here
	const bool benchmark = Benchmark_Active();
	if ( !com_slowLog.GetBool() || benchmark || !sessLocal.IsPlayingSinglePlayer( true ) ) {
		if ( measuring && !benchmark ) {
			renderStats_t stats;
			idList<renderPassTime_t> passes;
			R_Stats_End( stats, passes );
			MeasureScene( false );
		}
		measuring = false;
		slowLogFresh = true;
		if ( !benchmark ) {
			WriteLevel();		// a menu may be the last thing before the player quits or loads a game
		}
		return;
	}
	const double now = Sys_MillisecondsPrecise();
	if ( slowLogFresh ) {
		slowLogFresh = false;
		if ( measuring ) {
			renderStats_t stats;
			idList<renderPassTime_t> passes;
			R_Stats_End( stats, passes );
			MeasureScene( false );
			measuring = false;
		}
		StartWindow( window, now );
		WriteStop( 0.0, lastFrame );
		quietUntil = Max( quietUntil, now + 3000.0 );		// a level that just started is always slow
		return;
	}
	window.worst = Max( window.worst, now - window.last );
	WriteStop( now - window.last, lastFrame );
	CountLevelFrame( now - window.last );
	window.last = now;
	window.frames++;

	if ( measuring ) {
		if ( window.frames >= SLOWLOG_FRAMES || now - window.start >= SLOWLOG_LONGEST_MS ) {
			renderStats_t stats;
			idList<renderPassTime_t> passes;
			R_Stats_End( stats, passes );
			WriteSlowLog( window, now, stats, passes );
			MeasureScene( false );
			measuring = false;
			quietUntil = now + SLOWLOG_PAUSE_MS;
			StartWindow( window, now );
		}
		return;
	}
	if ( now - window.start < SLOWLOG_WINDOW_MS ) {
		return;
	}
	const bool slow = window.frames * 1000.0 / ( now - window.start ) < com_slowLogFps.GetInteger();
	StartWindow( window, now );
	if ( slow && now >= quietUntil ) {
		R_Stats_Begin();
		MeasureScene( true );
		measuring = true;
	}
}

/*
====================
SlowLog_LevelStarts

	The loading of a level is not a frame
====================
*/
void SlowLog_LevelStarts( void ) {
	WriteLevel();
	level = levelTotals_t();
	level.mouseDelay = mouseDelaySum.load() * 0.001;
	level.mouseFrames = mouseDelayFrames.load();
	level.map = sessLocal.GetCurrentMapName();
	// Slow places only compare between sessions with the same version of the level. Seconds since 1970; none inside a pk4.
	ID_TIME_T changed;
	fileSystem->ReadFile( va( "%s.map", level.map.c_str() ), NULL, &changed );
	common->Printf( "level file: %s, %s\n", level.map.c_str(),
		changed == 0 || changed == FILE_NOT_FOUND_TIMESTAMP ? "from a pk4" : va( "changed %lld", (long long)changed ) );
	slowLogFresh = true;
	SlowLog_Frame();
}
