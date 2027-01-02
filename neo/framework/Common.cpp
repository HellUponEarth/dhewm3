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

/*
===============================================================================

	Startup, shutdown and the main loop. idCommonLocal::Init brings up every system in order, idCommonLocal::Frame runs
	once per displayed frame, idCommonLocal::Async runs the 60 Hz clock.

	Follow a frame:			idCommonLocal::Frame -> idSessionLocal::Frame -> idGameLocal::RunFrame -> UpdateScreen
	New engine system:		add it to InitGame, in the place its dependencies allow, and to ShutdownGame
	Messages and errors:	VPrintf, Error (drops to the menu), FatalError (quits)

===============================================================================
*/

#include "sys/sys_sdl.h"

#if SDL_VERSION_ATLEAST(3, 0, 0)
  // DG: compat with SDL2
  #define SDL_setenv SDL_setenv_unsafe
#endif

#include "sys/platform.h"
#include "idlib/containers/HashTable.h"
#include "idlib/LangDict.h"
#include "idlib/MapFile.h"
#include "cm/CollisionModel.h"
#include "framework/async/AsyncNetwork.h"
#include "framework/async/NetworkSystem.h"
#include "framework/BuildVersion.h"
#include "framework/Licensee.h"
#include "framework/Console.h"
#include "framework/Session.h"
#include "framework/Game.h"
#include "framework/KeyInput.h"
#include "framework/EventLoop.h"
#include "framework/JobSystem.h" // Code Modification - Job System
#include "framework/SafeFile.h"	// Code Modification - Safe Files
#include "framework/SettingsBackup.h"	// Code Modification - Safe Files
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/EngineCore.h" // Code Modification - Engine Core
#include "framework/Launcher.h" // Code Modification - Game Launcher
#include "framework/GraphicsPresets.h" // Code Modification - Graphics Presets
#include "framework/OriginalDoom3.h" // Code Modification - Original Doom 3
#include "framework/GameProfile.h" // Code Modification - Game Profiles
#include "framework/EngineModule.h" // Code Modification - Engine Modules
#include "renderer/EffectSystem.h" // Code Modification - Quake 4 Effects
#include "framework/Automation.h" // Code Modification - DarkRadiant Link
#include "framework/EffectPreview.h" // Code Modification - Effect Preview
#include "framework/FrameTimes.h"	// Code Modification - Slow Frame Log
#include "framework/Benchmark.h"	// Code Modification - Benchmark
#include "framework/VoiceControl.h"	// Code Modification - Voice Controls
#include "framework/HDRSetup.h"	// Code Modification - HDR Setup
#include "renderer/Image.h"
#include "renderer/Model.h"
#include "renderer/ModelManager.h"
#include "renderer/ModelCarve.h" // Code Modification - Carving
#include "renderer/RenderSystem.h"
#include "renderer/tr_local.h" // to get swapinterval and refreshrate
#include "renderer/Vulkan/vk_public.h" // Code Modification - GPU Ray Queries
#include "framework/PhysicsService.h" // Code Modification - Jolt Physics
#include "framework/FluidService.h" // Code Modification - Blood Fluid
#include "tools/compilers/compiler_public.h"
#include "tools/compilers/aas/AASFileManager.h"
#include "tools/edit_public.h"

#include "sys/sys_imgui.h"

#include "framework/Common.h"

#include "GameCallbacks_local.h"
#include "Session_local.h" // DG: For FT_IsDemo/isDemo() hack
#include "framework/studio/Studio.h" // Code Modification - Studio Editor

#define	MAX_PRINT_MSG_SIZE	4096
#define MAX_WARNING_LIST	256

// DG: implemented in Dhewm3SettingsMenu.cpp (the only Com_*_f() function not implemented in this file)
extern void Com_Dhewm3Settings_f( const idCmdArgs &args );

typedef enum {
	ERP_NONE,
	ERP_FATAL,						// exit the entire game with a popup window
	ERP_DROP,						// print to console and disconnect from game
	ERP_DISCONNECT					// don't kill server
} errorParm_t;

#if defined( _DEBUG )
	#define BUILD_DEBUG "-debug"
#else
	#define BUILD_DEBUG ""
#endif

struct version_s {
			version_s( void ) { sprintf( string, "%s.%d%s %s-%s %s %s", ENGINE_VERSION, BUILD_NUMBER, BUILD_DEBUG, BUILD_OS, D3_ARCH, ID__DATE__, ID__TIME__ ); }
	char	string[256];
} version;

idCVar com_version( "si_version", version.string, CVAR_SYSTEM|CVAR_ROM|CVAR_SERVERINFO, "engine version" );
idCVar com_skipRenderer( "com_skipRenderer", "0", CVAR_BOOL|CVAR_SYSTEM, "skip the renderer completely" );
idCVar com_machineSpec( "com_machineSpec", "-1", CVAR_INTEGER | CVAR_ARCHIVE | CVAR_SYSTEM, "hardware classification, -1 = not detected, 0 = low quality, 1 = medium quality, 2 = high quality, 3 = ultra quality" );
idCVar com_purgeAll( "com_purgeAll", "0", CVAR_BOOL | CVAR_ARCHIVE | CVAR_SYSTEM, "purge everything between level loads" );
#define ASYNCSOUND_INFO "0: mix sound inline, 1 or 3: async update every 16ms 2: async update about every 100ms (original behavior)"
idCVar com_asyncSound( "com_asyncSound", "1", CVAR_INTEGER|CVAR_SYSTEM, ASYNCSOUND_INFO, 0, 3 );
idCVar com_forceGenericSIMD( "com_forceGenericSIMD", "0", CVAR_BOOL | CVAR_SYSTEM | CVAR_NOCHEAT, "force generic platform independent SIMD" );
idCVar com_developer( "developer", "0", CVAR_BOOL|CVAR_SYSTEM|CVAR_NOCHEAT, "developer mode" );
idCVar com_allowConsole( "com_allowConsole", "0", CVAR_BOOL | CVAR_SYSTEM | CVAR_NOCHEAT, "allow toggling console with the tilde key" );
idCVar com_speeds( "com_speeds", "0", CVAR_BOOL|CVAR_SYSTEM|CVAR_NOCHEAT, "show engine timings" );
idCVar com_showFPS( "com_showFPS", "0", CVAR_INTEGER|CVAR_SYSTEM|CVAR_ARCHIVE|CVAR_NOCHEAT, "show frames rendered per second" );
idCVar com_showMemoryUsage( "com_showMemoryUsage", "0", CVAR_BOOL|CVAR_SYSTEM|CVAR_NOCHEAT, "show total and per frame memory usage" );
idCVar com_showAsyncStats( "com_showAsyncStats", "0", CVAR_BOOL|CVAR_SYSTEM|CVAR_NOCHEAT, "show async network stats" );
idCVar com_showSoundDecoders( "com_showSoundDecoders", "0", CVAR_BOOL|CVAR_SYSTEM|CVAR_NOCHEAT, "show sound decoders" );
idCVar com_timestampPrints( "com_timestampPrints", "0", CVAR_SYSTEM, "print time with each console print, 1 = msec, 2 = sec", 0, 2, idCmdSystem::ArgCompletion_Integer<0,2> );
idCVar com_timescale( "timescale", "1", CVAR_SYSTEM | CVAR_FLOAT, "scales the time", 0.1f, 10.0f );
// Code Modification - Uncapped Frame Rate
idCVar com_maxFPS( "com_maxFPS", "0", CVAR_SYSTEM | CVAR_INTEGER | CVAR_ARCHIVE,
	"with com_uncapFPS: the most frames per second to draw, 0 = no limit. Vsync limits it to the display's rate too", 0, 1000 );
// End of Code Modification - Uncapped Frame Rate
idCVar com_makingBuild( "com_makingBuild", "0", CVAR_BOOL | CVAR_SYSTEM, "1 when making a build" );
idCVar com_updateLoadSize( "com_updateLoadSize", "0", CVAR_BOOL | CVAR_SYSTEM | CVAR_NOCHEAT, "update the load size after loading a map" );

idCVar com_enableDebuggerServer( "com_enableDebuggerServer", "0", CVAR_BOOL | CVAR_SYSTEM, "toggle debugger server and try to connect to com_dbgClientAdr" );
idCVar com_dbgClientAdr( "com_dbgClientAdr", "localhost", CVAR_SYSTEM | CVAR_ARCHIVE, "debuggerApp client address" );

// Code Modification - Gore Levels
static idCVar com_goreVersion( "com_goreVersion", "0", CVAR_INTEGER | CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the gore levels this config was moved to" );
// End of Code Modification - Gore Levels

// Code Modification - Jolt Physics
static idCVar com_physicsVersion( "com_physicsVersion", "0", CVAR_INTEGER | CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the physics settings this config was moved to" );
// End of Code Modification - Jolt Physics

// Code Modification - Carry Objects
static idCVar com_carryKeyVersion( "com_carryKeyVersion", "0", CVAR_INTEGER | CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: 1 = this config was given a key for picking things up" );

/*
===============
Com_BindCarryKey

	  Neither id's default.cfg nor a config from before knows the key, so it gets one that does nothing yet, once. Who
	  takes it away afterwards doesn't get it back. True if the config has to be written.
===============
*/
static bool Com_BindCarryKey( void ) {
	if ( com_carryKeyVersion.GetInteger() >= 1 || !Com_IsDoom3Profile() ) {
		return false;
	}
	com_carryKeyVersion.SetInteger( 1 );
	if ( idKeyInput::NumBinds( "_impulse41" ) > 0 ) {
		return true;
	}
	static const char *const keys[] = { "e", "g", "v", "b", "x", "h", "k", "j" };
	for ( int i = 0; i < int( sizeof( keys ) / sizeof( keys[0] ) ); i++ ) {
		const int key = idKeyInput::StringToKeyNum( keys[i] );
		if ( idKeyInput::GetBinding( key )[0] == '\0' ) {
			idKeyInput::SetBinding( key, "_impulse41" );
			common->Printf( "The key \"%s\" picks up crates and barrels now, see Pick Up / Put Down in the key bindings\n", keys[i] );
			break;
		}
	}
	return true;
}
// End of Code Modification - Carry Objects

idCVar com_product_lang_ext( "com_product_lang_ext", "1", CVAR_INTEGER | CVAR_SYSTEM | CVAR_ARCHIVE, "Extension to use when creating language files." );

// in the high-fps branch, the next three values will be set based on com_gameHz
// here (in the old 60fps-only code) they're const and just to reduce difference to the other branch
//const int    com_gameHzVal = 60;
//const int    com_gameFrameLengthMS = 16; // length of one frame in msec, 1000 / com_gameHz
// Code Modification - Game Steps: no longer const, see Com_SetGameHz
int           com_gameHz = USERCMD_HZ;
static double com_preciseFrameLengthMS = 1000.0 / USERCMD_HZ;
// End of Code Modification - Game Steps

double com_preciseFrameTimeMS = 0; // like com_frameTime but as double: time (since start) for the current frame in milliseconds

// com_speeds times
int				time_gameFrame;
int				time_gameDraw;
int				time_frontend;			// renderSystem frontend time
int				time_backend;			// renderSystem backend time

int				com_frameTime;			// time (since start) for the current frame in milliseconds
int				com_frameNumber;		// variable frame number
volatile int	com_ticNumber;			// com_gameHz tics
int				com_editors;			// currently opened editor(s)
bool			com_editorActive;		//  true if an editor has focus

bool			com_debuggerSupported;	// only set to true when the updateDebugger function is set. see GetAdditionalFunction()

#ifdef _WIN32
HWND			com_hwndMsg = NULL;
bool			com_outputMsg = false;
unsigned int	com_msgID = -1;
#endif

#ifdef __DOOM_DLL__
idGame *		game = NULL;
idGameEdit *	gameEdit = NULL;
#endif

// writes si_version to the config file - in a kinda obfuscated way
//#define ID_WRITE_VERSION

class idCommonLocal : public idCommon {
public:
								idCommonLocal( void );

	virtual void				Init( int argc, char **argv );
	virtual void				Shutdown( void );
	virtual void				Quit( void );
	virtual bool				IsInitialized( void ) const;
	virtual void				Frame( void );
	virtual void				GUIFrame( bool execCmd, bool network );
	virtual void				Async( void );
	virtual void				StartupVariable( const char *match, bool once );
	virtual void				InitTool( const toolFlag_t tool, const idDict *dict );
	virtual void				ActivateTool( bool active );
	virtual void				WriteConfigToFile( const char *filename );
	virtual void				WriteFlaggedCVarsToFile( const char *filename, int flags, const char *setCmd );
	virtual void				BeginRedirect( char *buffer, int buffersize, void (*flush)( const char * ) );
	virtual void				EndRedirect( void );
	virtual void				SetRefreshOnPrint( bool set );
	virtual void				Printf( const char *fmt, ... ) id_attribute((format(printf,2,3)));
	virtual void				VPrintf( const char *fmt, va_list arg );
	virtual void				DPrintf( const char *fmt, ... ) id_attribute((format(printf,2,3)));
	virtual void				Warning( const char *fmt, ... ) id_attribute((format(printf,2,3)));
	virtual void				DWarning( const char *fmt, ...) id_attribute((format(printf,2,3)));
	virtual void				PrintWarnings( void );
	virtual void				ClearWarnings( const char *reason );
	virtual void				Error( const char *fmt, ... ) id_attribute((format(printf,2,3)));
	virtual void				FatalError( const char *fmt, ... ) id_attribute((format(printf,2,3)));
	virtual const idLangDict *	GetLanguageDict( void );

	virtual const char *		KeysFromBinding( const char *bind );
	virtual const char *		BindingFromKey( const char *key );

	virtual int					ButtonState( int key );
	virtual int					KeyState( int key );

	// DG: hack to allow adding callbacks and exporting additional functions without breaking the game ABI
	//     see Common.h for longer explanation...

	// returns true if setting the callback was successful, else false
	// When a game DLL is unloaded the callbacks are automatically removed from the Engine
	// so you usually don't have to worry about that; but you can call this with cb = NULL
	// and userArg = NULL to remove a callback manually (e.g. if userArg refers to an object you deleted)
	virtual bool				SetCallback(idCommon::CallbackType cbt, idCommon::FunctionPointer cb, void* userArg);

	// returns true if that function is available in this version of dhewm3
	// *out_fnptr will be the function (you'll have to cast it probably)
	// *out_userArg will be an argument you have to pass to the function, if appropriate (else NULL)
	// NOTE: this doesn't do anything yet, but allows to add ugly mod-specific hacks without breaking the Game interface
	virtual bool				GetAdditionalFunction(idCommon::FunctionType ft, idCommon::FunctionPointer* out_fnptr, void** out_userArg);

	// DG end

	void						InitGame( void );
	void						ShutdownGame( bool reloading );

	// localization
	void						InitLanguageDict( void );
	void						LocalizeGui( const char *fileName, idLangDict &langDict );

	void						SetMachineSpec( void );

private:
	void						InitCommands( void );
	void						InitRenderSystem( void );
	void						InitSIMD( void );
	bool						AddStartupCommands( void );
	void						ParseCommandLine( int argc, char **argv );
	void						ClearCommandLine( void );
	bool						SafeMode( void );
	void						CheckToolMode( void );
	// Code Modification - Game Launcher: True if the command line already picked a game/mod or runs a command.
	bool						CommandLineSelectsGame( void ) const;
	// End of Code Modification - Game Launcher
	void						WriteConfiguration( void );
	void						DumpWarnings( void );
	void						LoadGameDLL( void );
	void						LoadGameDLLbyName( const char *dll, idStr& s );
	void						UnloadGameDLL( void );
	void						PrintLoadingMessage( const char *msg );
	void						FilterLangList( idStrList* list, idStr lang );

	bool						com_fullyInitialized;
	bool						com_refreshOnPrint;		// update the screen every print for dmap
	int							com_errorEntered;		// 0, ERP_DROP, etc

	char						errorMessage[MAX_PRINT_MSG_SIZE];

	char *						rd_buffer;
	int							rd_buffersize;
	void						(*rd_flush)( const char *buffer );

	idStr						warningCaption;
	idStrList					warningList;
	idStrList					errorList;

	uintptr_t					gameDLL;

	idLangDict					languageDict;

#ifdef ID_WRITE_VERSION
	idCompressor *				config_compressor;
#endif

	static int					AsyncThread(void* arg);
	xthreadInfo					asyncThread;
	volatile bool				runAsyncThread;
};

idCommonLocal	commonLocal;
idCommon *		common = &commonLocal;

static double nextTicTime = 0.0;

// DG: updates the tic number based on the (real) time expired since it has last been updated
void Com_UpdateTicNumber() {
	D3P_CPUSampleFn();
	double now = Sys_MillisecondsPrecise();
	double timeDiff = now - nextTicTime + 0.1; // 0.1 ms tolerance in case we're just a little early
	if ( timeDiff >= 0.0) {
		if ( nextTicTime == 0.0 ) {
			nextTicTime = now + com_preciseFrameLengthMS;
			com_ticNumber = 1;
		} else {
			// usually numTics should be 1, except if timeDiff > com_preciseFrameLengthMS (skipped a frame?)
			// Code Modification - Uncapped Frame Rate: in units of the scaled tic length, like nextTicTime below. A frame
			// that came late in slow motion (timescale 0.1) counted several tics at once and then waited them out.
			int numTics = 1 + timeDiff * ( com_gameHz / 1000.0 ) * com_timescale.GetFloat();	// Code Modification - Game Steps: com_gameHz
			com_ticNumber += numTics;

			// the number of msec per tic can be varied with the timescale cvar
			float timescale = com_timescale.GetFloat();
			if ( timescale == 1.0f ) {
				nextTicTime += numTics * com_preciseFrameLengthMS;
			} else {
				nextTicTime += numTics * com_preciseFrameLengthMS / timescale;
			}
		}
	}
}

// DG: updates com_frameTime based on the current tic number (which is also updated if necessary)
//     and com_preciseFrameLengthMS
void Com_UpdateFrameTime() {
	static int lastTicNum = 0;

	Com_UpdateTicNumber();

	int ticNum = com_ticNumber;
	int ticDiff = ticNum - lastTicNum;

	com_preciseFrameTimeMS += ticDiff * com_preciseFrameLengthMS;
	com_frameTime = idMath::Rint( com_preciseFrameTimeMS );

	lastTicNum = ticNum;
}

// Code Modification - Game Steps
/*
====================
Com_SetGameHz

	The game library decides how many steps a second it wants (gameRateService_t), because everything in it that
	counts steps has to know. One that never asks, like the original one, gets the 60 it was written for.
	Multiples of 60 only: a frame of a 60 Hz display then always holds the same number of steps.
====================
*/
void Com_SetGameHz( int hz ) {
	hz = idMath::ClampInt( 1, 4, hz / USERCMD_HZ ) * USERCMD_HZ;
	if ( hz == com_gameHz ) {
		return;
	}
	Com_UpdateFrameTime();		// what passed until now was in tics of the old length
	com_gameHz = hz;
	com_preciseFrameLengthMS = 1000.0 / hz;
}

/*
====================
Com_GameTics
====================
*/
int Com_GameTics( int tics60 ) {
	return tics60 * ( com_gameHz / USERCMD_HZ );
}
// End of Code Modification - Game Steps

// Code Modification - Uncapped Frame Rate
/*
====================
Com_TicFraction

	How far the clock is into the given tic, 0 to 1. A tic that is not the newest one (the game is
	behind, or paused) is over: 1.
====================
*/
float Com_TicFraction( int tic ) {
	if ( nextTicTime == 0.0 || tic != com_ticNumber ) {
		return 1.0f;
	}
	const double length = com_preciseFrameLengthMS / com_timescale.GetFloat();
	const double fraction = 1.0 - ( nextTicTime - Sys_MillisecondsPrecise() ) / length;
	return (float)( fraction < 0.0 ? 0.0 : ( fraction > 1.0 ? 1.0 : fraction ) );
}

/*
====================
Com_LimitFrameRate

	com_maxFPS while frames are not tied to the tics
====================
*/
static void Com_LimitFrameRate() {
	static double nextFrameTime = 0.0;
	const int maxFPS = Benchmark_Active() ? 0 : com_maxFPS.GetInteger();	// Code Modification - Benchmark
	if ( maxFPS <= 0 ) {
		return;
	}
	const double length = 1000.0 / maxFPS;
	const double now = Sys_MillisecondsPrecise();
	if ( nextFrameTime > now && nextFrameTime <= now + length ) {
		Sys_SleepUntilPrecise( nextFrameTime );
		nextFrameTime += length;
	} else {
		nextFrameTime = now + length;	// a slow frame, or the first one
	}
}
// End of Code Modification - Uncapped Frame Rate

// Code Modification - Late Look
static idCVar com_lowDelay( "com_lowDelay", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = when the graphics card or the display limits the frame rate, start a frame only when they are nearly ready for it, so "
	"that finished frames with old input don't queue up, 0 = start every frame at once. Single player only" );

/*
====================
Com_DelayFrame

	While the processor is faster than the graphics card, it finishes a frame early and the frame then waits for the card, with
	input that gets old. Here the processor waits first and reads the input afterwards.

	The wait of the back end tells how much time there is. When it is longer than the game logic takes, the two needn't run side
	by side: the back end is finished first, and the frame starts after its wait. What is still left then becomes the delay.
	DELAY_RESERVE always stays, or the card would run dry whenever a frame takes the processor a bit longer, and that costs
	frames. A frame that came too late shortens the delay at once, several in a row end it.

	Some drivers wait for the frame they have just been given. No delay makes that wait shorter, it would only cost frames. So the
	delay grows in steps, and growth that didn't shorten the wait is taken back.
====================
*/
static void Com_DelayFrame() {
	static const double	DELAY_RESERVE = 2.0;	// ms
	static const double	DELAY_MAX = 25.0;
	static const int	DELAY_SETTLE = 3;		// frames until a new delay shows in the waits
	static const int	DELAY_WATCH = 8;		// frames that have to agree
	static const double	DELAY_STEP = 4.0;		// the most the delay grows at once
	static const double	DELAY_JUDGE = 2.0;		// less growth can't be told from the usual ups and downs
	static const int	DELAY_USELESS = 3;		// useless growth so many times in a row ends the delay for a while
	static const double	DELAY_PAUSE = 10000.0, DELAY_PAUSE_MAX = 300000.0;
	static bool		hold;						// the back end is finished before the next frame starts
	static double	delay, leastWait, tics;
	static double	lastEnd, lastWaits, lastGame;
	static double	growth, waitBefore;			// growth not judged yet and the wait before it
	static double	pause = DELAY_PAUSE, pauseEnd;
	static int		frames, lateFrames, useless;

	// the benchmark measures what the machine can do
	const bool stopped = Sys_MillisecondsPrecise() - lastEnd > 100.0;		// after a menu or a level load everything is different
	const bool wanted = com_lowDelay.GetBool() && sessLocal.IsPlayingSinglePlayer() && !Benchmark_Active();
	if ( hold && wanted && !stopped ) {
		EngineCore_SyncRenderThread();
	}
	const double start = Sys_MillisecondsPrecise();
	const double waits = FrameTimes_Ms( FRAMETIME_GPUWAIT ) + FrameTimes_Ms( FRAMETIME_DISPLAY );
	const double waited = waits - lastWaits;
	const double game = FrameTimes_Ms( FRAMETIME_GAME );
	tics += ( game - lastGame - tics ) * 0.1;
	lastWaits = waits;
	lastGame = game;
	if ( !wanted || stopped ) {
		hold = false;
		delay = growth = 0.0;
		frames = lateFrames = useless = 0;
		lastEnd = start;
		return;
	}

	frames++;
	if ( hold && waited < DELAY_RESERVE * 0.25 ) {
		lateFrames++;
		delay = lateFrames == 1 ? delay - DELAY_RESERVE * 0.5 : delay * 0.5;
		if ( delay < 0.25 ) {
			delay = 0.0;
			hold = lateFrames < 3;
		}
		growth = 0.0;
		frames = 0;
	} else {
		lateFrames = 0;
		if ( frames > DELAY_SETTLE ) {
			leastWait = frames == DELAY_SETTLE + 1 ? waited : Min( leastWait, waited );
		}
		if ( frames == DELAY_SETTLE + DELAY_WATCH ) {
			const double spare = leastWait - DELAY_RESERVE;
			const bool judge = growth >= DELAY_JUDGE;
			if ( !hold ) {
				hold = spare > tics && start > pauseEnd;
				growth = 0.0;
			} else if ( judge && leastWait > waitBefore - growth * 0.5 ) {
				delay = Max( 0.0, delay - growth );
				growth = 0.0;
				if ( ++useless == DELAY_USELESS ) {
					hold = false;
					delay = 0.0;
					useless = 0;
					pauseEnd = start + pause;
					pause = Min( pause * 2.0, DELAY_PAUSE_MAX );
				}
			} else if ( spare <= 0.0 ) {
				delay = Max( 0.0, delay + spare );
				growth = 0.0;
			} else {
				if ( judge ) {
					useless = 0;
					pause = DELAY_PAUSE;
					growth = 0.0;
				}
				if ( growth == 0.0 ) {
					waitBefore = leastWait;
				}
				const double step = Min( Min( spare * 0.5, DELAY_STEP ), DELAY_MAX - delay );
				delay += step;
				growth += step;
			}
			frames = 0;
		}
	}
	if ( hold && delay > 0.0 ) {
		Sys_SleepUntilPrecise( start + delay );
		FrameTimes_Add( FRAMETIME_DELAY, Sys_MillisecondsPrecise() - start );
	}
	lastEnd = Sys_MillisecondsPrecise();
}
// End of Code Modification - Late Look

// DG: waits until com_ticNumber should be increased and then calls Com_UpdateFrameTime() to make that happen
void Com_WaitForNextTicStart() {
	D3P_CPUSampleFn();
	if ( nextTicTime != 0.0 ) {
		Sys_SleepUntilPrecise( nextTicTime );
	}
	Com_UpdateFrameTime();
}

/*
==================
idCommonLocal::idCommonLocal
==================
*/
idCommonLocal::idCommonLocal( void ) {
	com_fullyInitialized = false;
	com_refreshOnPrint = false;
	com_errorEntered = 0;
	com_debuggerSupported = false;

	strcpy( errorMessage, "" );

	rd_buffer = NULL;
	rd_buffersize = 0;
	rd_flush = NULL;

	gameDLL = 0;

#ifdef ID_WRITE_VERSION
	config_compressor = NULL;
#endif

	memset( &asyncThread, 0, sizeof(asyncThread) );
	runAsyncThread = false;
}

/*
==================
idCommonLocal::BeginRedirect
==================
*/
void idCommonLocal::BeginRedirect( char *buffer, int buffersize, void (*flush)( const char *) ) {
	if ( !buffer || !buffersize || !flush ) {
		return;
	}
	rd_buffer = buffer;
	rd_buffersize = buffersize;
	rd_flush = flush;

	*rd_buffer = 0;
}

/*
==================
idCommonLocal::EndRedirect
==================
*/
void idCommonLocal::EndRedirect( void ) {
	if ( rd_flush && rd_buffer[ 0 ] ) {
		rd_flush( rd_buffer );
	}

	rd_buffer = NULL;
	rd_buffersize = 0;
	rd_flush = NULL;
}

#ifdef _WIN32

/*
==================
EnumWindowsProc
==================
*/
BOOL CALLBACK EnumWindowsProc( HWND hwnd, LPARAM lParam ) {
	char buff[1024];

	::GetWindowText( hwnd, buff, sizeof( buff ) );
	if ( idStr::Icmpn( buff, EDITOR_WINDOWTEXT, strlen( EDITOR_WINDOWTEXT ) ) == 0 ) {
		com_hwndMsg = hwnd;
		return FALSE;
	}
	return TRUE;
}

/*
==================
FindEditor
==================
*/
bool FindEditor( void ) {
	com_hwndMsg = NULL;
	EnumWindows( EnumWindowsProc, 0 );
	return !( com_hwndMsg == NULL );
}

#endif

/*
==================
idCommonLocal::SetRefreshOnPrint
==================
*/
void idCommonLocal::SetRefreshOnPrint( bool set ) {
	com_refreshOnPrint = set;
}

/*
==================
idCommonLocal::VPrintf

A raw string should NEVER be passed as fmt, because of "%f" type crashes.
==================
*/
void idCommonLocal::VPrintf( const char *fmt, va_list args ) {
	char		msg[MAX_PRINT_MSG_SIZE];
	int			timeLength;

	// if the cvar system is not initialized
	if ( !cvarSystem->IsInitialized() ) {
		return;
	}

	// Code Modification - Render Thread: the console, the log file and the redirect buffer are main thread
	// only, so prints of the render thread are queued and printed by the main thread (EngineCore_FlushPrints)
	if ( EngineCore_IsPrintQueueThread() ) {
		idStr::vsnPrintf( msg, MAX_PRINT_MSG_SIZE - 1, fmt, args );
		msg[MAX_PRINT_MSG_SIZE - 1] = '\0';
		EngineCore_QueuePrint( msg );
		return;
	}
	// End of Code Modification - Render Thread
	CrashReport_Heartbeat();	// Code Modification - Crash Reports: work that prints isn't frozen

	// optionally put a timestamp at the beginning of each print,
	// so we can see how long different init sections are taking
	if ( com_timestampPrints.GetInteger() ) {
		int	t = Sys_Milliseconds();
		if ( com_timestampPrints.GetInteger() == 1 ) {
			t /= 1000;
		}
		sprintf( msg, "[%i]", t );
		timeLength = strlen( msg );
	} else {
		timeLength = 0;
	}

	// don't overflow
	if ( idStr::vsnPrintf( msg+timeLength, MAX_PRINT_MSG_SIZE-timeLength-1, fmt, args ) < 0 ) {
		msg[sizeof(msg)-2] = '\n'; msg[sizeof(msg)-1] = '\0'; // avoid output garbling
		Sys_Printf( "idCommon::VPrintf: truncated to %zd characters\n", strlen(msg)-1 );
	}

	if ( rd_buffer ) {
		if ( (int)( strlen( msg ) + strlen( rd_buffer ) ) > ( rd_buffersize - 1 ) ) {
			rd_flush( rd_buffer );
			*rd_buffer = 0;
		}
		strcat( rd_buffer, msg );
		return;
	}

	// Code Modification - DarkRadiant Link: the editor gets the output of the commands it runs
	if ( automationCapturesPrints ) {
		Automation_CapturePrint( msg );
	}
	// End of Code Modification - DarkRadiant Link

	// echo to console buffer
	console->Print( msg );

	// remove any color codes
	idStr::RemoveColors( msg );

	if ( com_enableDebuggerServer.GetBool( ) ) 	{
		// print to script debugger server
		if ( com_editors & EDITOR_DEBUGGER )
			DebuggerServerPrint( msg );
		else
			// only echo to dedicated console and early console when debugger is not running so no 
			// deadlocks occur if engine functions called from the debuggerthread trace stuff..
			Sys_Printf( "%s", msg );
	} else {
		Sys_Printf( "%s", msg );
	}

	// don't trigger any updates if we are in the process of doing a fatal error
	if ( com_errorEntered != ERP_FATAL ) {
		// update the console if we are in a long-running command, like dmap
		if ( com_refreshOnPrint ) {
			session->UpdateScreen();
		}

		// let session redraw the animated loading screen if necessary
		session->PacifierUpdate();
	}

#ifdef _WIN32

	if ( com_outputMsg ) {
		if ( com_msgID == -1 ) {
			com_msgID = ::RegisterWindowMessage( DMAP_MSGID );
			if ( !FindEditor() ) {
				com_outputMsg = false;
			} else {
				Sys_ShowWindow( false );
			}
		}
		if ( com_hwndMsg ) {
			ATOM atom = ::GlobalAddAtom( msg );
			::PostMessage( com_hwndMsg, com_msgID, 0, static_cast<LPARAM>(atom) );
		}
	}

#endif
}

/*
==================
idCommonLocal::Printf

Both client and server can use this, and it will output to the appropriate place.

A raw string should NEVER be passed as fmt, because of "%f" type crashers.
==================
*/
void idCommonLocal::Printf( const char *fmt, ... ) {
	va_list argptr;
	va_start( argptr, fmt );
	VPrintf( fmt, argptr );
	va_end( argptr );
}

/*
==================
idCommonLocal::DPrintf

prints message that only shows up if the "developer" cvar is set
==================
*/
void idCommonLocal::DPrintf( const char *fmt, ... ) {
	va_list		argptr;
	char		msg[MAX_PRINT_MSG_SIZE];

	if ( !cvarSystem->IsInitialized() || !com_developer.GetBool() ) {
		return;			// don't confuse non-developers with techie stuff...
	}

	va_start( argptr, fmt );
	idStr::vsnPrintf( msg, sizeof(msg), fmt, argptr );
	va_end( argptr );
	msg[sizeof(msg)-1] = '\0';

	// Code Modification - Parallel File Reads: other threads only queue the text, com_refreshOnPrint is the main thread's
	if ( EngineCore_IsPrintQueueThread() ) {
		Printf( S_COLOR_RED"%s", msg );
		return;
	}
	// End of Code Modification - Parallel File Reads

	// never refresh the screen, which could cause reentrency problems
	bool temp = com_refreshOnPrint;
	com_refreshOnPrint = false;

	Printf( S_COLOR_RED"%s", msg );

	com_refreshOnPrint = temp;
}

/*
==================
idCommonLocal::DWarning

prints warning message in yellow that only shows up if the "developer" cvar is set
==================
*/
void idCommonLocal::DWarning( const char *fmt, ... ) {
	va_list		argptr;
	char		msg[MAX_PRINT_MSG_SIZE];

	if ( !com_developer.GetBool() ) {
		return;			// don't confuse non-developers with techie stuff...
	}

	va_start( argptr, fmt );
	idStr::vsnPrintf( msg, sizeof(msg), fmt, argptr );
	va_end( argptr );
	msg[sizeof(msg)-1] = '\0';

	Printf( S_COLOR_YELLOW"WARNING: %s\n", msg );
}

/*
==================
idCommonLocal::Warning

prints WARNING %s and adds the warning message to a queue to be printed later on
==================
*/
void idCommonLocal::Warning( const char *fmt, ... ) {
	va_list		argptr;
	char		msg[MAX_PRINT_MSG_SIZE];

	va_start( argptr, fmt );
	idStr::vsnPrintf( msg, sizeof(msg), fmt, argptr );
	va_end( argptr );
	msg[sizeof(msg)-1] = 0;

	Printf( S_COLOR_YELLOW "WARNING: " S_COLOR_RED "%s\n", msg );

	// Code Modification - Render Thread: the warning list has no lock, the queued print above is enough
	if ( warningList.Num() < MAX_WARNING_LIST && !EngineCore_IsPrintQueueThread() ) {
	// End of Code Modification - Render Thread
		warningList.AddUnique( msg );
	}
}

/*
==================
idCommonLocal::PrintWarnings
==================
*/
void idCommonLocal::PrintWarnings( void ) {
	int i;

	if ( !warningList.Num() ) {
		return;
	}

	warningList.Sort();

	Printf( "----- Warnings -----\n" );
	Printf( "during %s...\n", warningCaption.c_str() );

	for ( i = 0; i < warningList.Num(); i++ ) {
		Printf( S_COLOR_YELLOW "WARNING: " S_COLOR_RED "%s\n", warningList[i].c_str() );
	}
	if ( warningList.Num() ) {
		if ( warningList.Num() >= MAX_WARNING_LIST ) {
			Printf( "more than %d warnings\n", MAX_WARNING_LIST );
		} else {
			Printf( "%d warnings\n", warningList.Num() );
		}
	}
}

/*
==================
idCommonLocal::ClearWarnings
==================
*/
void idCommonLocal::ClearWarnings( const char *reason ) {
	warningCaption = reason;
	warningList.Clear();
}

/*
==================
idCommonLocal::DumpWarnings
==================
*/
void idCommonLocal::DumpWarnings( void ) {
	int			i;
	idFile		*warningFile;

	if ( !warningList.Num() ) {
		return;
	}

	warningFile = fileSystem->OpenFileWrite( "warnings.txt", "fs_savepath" );
	if ( warningFile ) {

		warningFile->Printf( "----- Warnings -----\n\n" );
		warningFile->Printf( "during %s...\n", warningCaption.c_str() );
		warningList.Sort();
		for ( i = 0; i < warningList.Num(); i++ ) {
			warningList[i].RemoveColors();
			warningFile->Printf( "WARNING: %s\n", warningList[i].c_str() );
		}
		if ( warningList.Num() >= MAX_WARNING_LIST ) {
			warningFile->Printf( "\nmore than %d warnings!\n", MAX_WARNING_LIST );
		} else {
			warningFile->Printf( "\n%d warnings.\n", warningList.Num() );
		}

		warningFile->Printf( "\n\n----- Errors -----\n\n" );
		errorList.Sort();
		for ( i = 0; i < errorList.Num(); i++ ) {
			errorList[i].RemoveColors();
			warningFile->Printf( "ERROR: %s", errorList[i].c_str() );
		}

		warningFile->ForceFlush();

		fileSystem->CloseFile( warningFile );

#if defined(_WIN32) && !defined(_DEBUG)
		idStr	osPath;
		osPath = fileSystem->RelativePathToOSPath( "warnings.txt", "fs_savepath" );
		WinExec( va( "Notepad.exe %s", osPath.c_str() ), SW_SHOW );
#endif
	}
}

/*
==================
idCommonLocal::Error
==================
*/
void idCommonLocal::Error( const char *fmt, ... ) {
	va_list		argptr;
	static int	lastErrorTime;
	static int	errorCount;
	int			currentTime;

	int code = ERP_DROP;

	// Code Modification - Render Thread: an error of the render thread ends its back end here and is raised
	// again by the main thread (EngineCore_TakeThreadError); the session can only be stopped from the main thread
	if ( EngineCore_IsPrintQueueThread() ) {
		char threadMsg[MAX_STRING_CHARS];
		va_start( argptr, fmt );
		idStr::vsnPrintf( threadMsg, sizeof( threadMsg ), fmt, argptr );
		va_end( argptr );
		threadMsg[sizeof( threadMsg ) - 1] = '\0';
		if ( EngineCore_DeferThreadError( threadMsg, false ) ) {
			throw idException( threadMsg );
		}
	}
	// End of Code Modification - Render Thread

	// always turn this off after an error
	com_refreshOnPrint = false;

	// when we are running automated scripts, make sure we
	// know if anything failed
	if ( cvarSystem->GetCVarInteger( "fs_copyfiles" ) ) {
		code = ERP_FATAL;
	}

	// if we don't have GL running, make it a fatal error
	if ( !renderSystem->IsOpenGLRunning() ) {
		code = ERP_FATAL;
	}

	// if we got a recursive error, make it fatal
	if ( com_errorEntered ) {
		// if we are recursively erroring while exiting
		// from a fatal error, just kill the entire
		// process immediately, which will prevent a
		// full screen rendering window covering the
		// error dialog
		if ( com_errorEntered == ERP_FATAL ) {
			Sys_Quit();
		}
		code = ERP_FATAL;
	}

	// if we are getting a solid stream of ERP_DROP, do an ERP_FATAL
	currentTime = Sys_Milliseconds();
	if ( currentTime - lastErrorTime < 100 ) {
		if ( ++errorCount > 3 ) {
			code = ERP_FATAL;
		}
	} else {
		errorCount = 0;
	}
	lastErrorTime = currentTime;

	com_errorEntered = code;

	va_start (argptr,fmt);
	idStr::vsnPrintf( errorMessage, sizeof(errorMessage), fmt, argptr );
	va_end (argptr);
	errorMessage[sizeof(errorMessage)-1] = '\0';

	// copy the error message to the clip board
	Sys_SetClipboardData( errorMessage );

	// add the message to the error list
	errorList.AddUnique( errorMessage );

	// Dont shut down the session for gui editor or debugger
	if ( !( com_editors & ( EDITOR_GUI | EDITOR_DEBUGGER ) ) ) {
		session->Stop();
	}

	if ( code == ERP_DISCONNECT ) {
		com_errorEntered = 0;
		throw idException( errorMessage );
	// The gui editor doesnt want thing to com_error so it handles exceptions instead
	} else if( com_editors & ( EDITOR_GUI | EDITOR_DEBUGGER ) ) {
		com_errorEntered = 0;
		throw idException( errorMessage );
	} else if ( code == ERP_DROP ) {
		Printf( "********************\nERROR: %s\n********************\n", errorMessage );
		com_errorEntered = 0;
		throw idException( errorMessage );
	} else {
		Printf( "********************\nERROR: %s\n********************\n", errorMessage );
		CrashReport_Fatal( errorMessage );	// Code Modification - Crash Reports
	}

	if ( cvarSystem->GetCVarBool( "r_fullscreen" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "vid_restart partial windowed\n" );
	}

	Shutdown();

	Sys_Error( "%s", errorMessage );
}

/*
==================
idCommonLocal::FatalError

Dump out of the game to a system dialog
==================
*/
void idCommonLocal::FatalError( const char *fmt, ... ) {
	va_list		argptr;

	// Code Modification - Render Thread: see Error(), the main thread shuts down
	if ( EngineCore_IsPrintQueueThread() ) {
		char threadMsg[MAX_STRING_CHARS];
		va_start( argptr, fmt );
		idStr::vsnPrintf( threadMsg, sizeof( threadMsg ), fmt, argptr );
		va_end( argptr );
		threadMsg[sizeof( threadMsg ) - 1] = '\0';
		CrashReport_Fatal( threadMsg );	// Code Modification - Crash Reports: this is the thread that failed
		if ( EngineCore_DeferThreadError( threadMsg, true ) ) {
			throw idException( threadMsg );
		}
	}
	// End of Code Modification - Render Thread

	// if we got a recursive error, make it fatal
	if ( com_errorEntered ) {
		// if we are recursively erroring while exiting
		// from a fatal error, just kill the entire
		// process immediately, which will prevent a
		// full screen rendering window covering the
		// error dialog

		Sys_Printf( "FATAL: recursed fatal error:\n%s\n", errorMessage );

		va_start( argptr, fmt );
		idStr::vsnPrintf( errorMessage, sizeof(errorMessage), fmt, argptr );
		va_end( argptr );
		errorMessage[sizeof(errorMessage)-1] = '\0';

		Sys_Printf( "%s\n", errorMessage );

		// write the console to a log file?
		Sys_Quit();
	}
	com_errorEntered = ERP_FATAL;

	va_start( argptr, fmt );
	idStr::vsnPrintf( errorMessage, sizeof(errorMessage), fmt, argptr );
	va_end( argptr );
	errorMessage[sizeof(errorMessage)-1] = '\0';

	// Code Modification - Crash Reports: while everything is still there
	CrashReport_Fatal( errorMessage );
	// End of Code Modification - Crash Reports

	if ( cvarSystem->GetCVarBool( "r_fullscreen" ) ) {
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "vid_restart partial windowed\n" );
	}

	Sys_Printf( "shutting down: %s\n", errorMessage );

	Shutdown();

	Sys_Error( "%s", errorMessage );
}

/*
==================
idCommonLocal::Quit
==================
*/
void idCommonLocal::Quit( void ) {

	// don't try to shutdown if we are in a recursive error
	if ( !com_errorEntered ) {
		Shutdown();
	}

	Sys_Quit();
}


/*
============================================================================

COMMAND LINE FUNCTIONS

+ characters separate the commandLine string into multiple console
command lines.

All of these are valid:

doom +set test blah +map test
doom set test blah+map test
doom set test blah + map test

============================================================================
*/

#define		MAX_CONSOLE_LINES	32
int			com_numConsoleLines;
idCmdArgs	com_consoleLines[MAX_CONSOLE_LINES];

/*
==================
idCommonLocal::ParseCommandLine
==================
*/
void idCommonLocal::ParseCommandLine( int argc, char **argv ) {
	int i;

	com_numConsoleLines = 0;
	// API says no program path
	for ( i = 0; i < argc; i++ ) {
		if ( argv[ i ][ 0 ] == '+' ) {
			com_numConsoleLines++;
			com_consoleLines[ com_numConsoleLines-1 ].AppendArg( argv[ i ] + 1 );
		} else {
			if ( !com_numConsoleLines ) {
				com_numConsoleLines++;
			}
			com_consoleLines[ com_numConsoleLines-1 ].AppendArg( argv[ i ] );
		}
	}
}

/*
==================
idCommonLocal::ClearCommandLine
==================
*/
void idCommonLocal::ClearCommandLine( void ) {
	com_numConsoleLines = 0;
}

/*
==================
idCommonLocal::SafeMode

Check for "safe" on the command line, which will
skip loading of config file (DoomConfig.cfg)
==================
*/
bool idCommonLocal::SafeMode( void ) {
	int			i;

	for ( i = 0 ; i < com_numConsoleLines ; i++ ) {
		if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "safe" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "cvar_restart" ) ) {
			com_consoleLines[ i ].Clear();
			return true;
		}
	}
	return false;
}

// Code Modification - Game Launcher
/*
==================
idCommonLocal::CommandLineSelectsGame

The launcher must not get in the way of scripted starts: anything but plain cvar
settings (+map, +connect, +dmap, +exec, editors, ...) or an explicit game/mod choice
means the command line already knows what to run.
==================
*/
bool idCommonLocal::CommandLineSelectsGame( void ) const {
	for ( int i = 0; i < com_numConsoleLines; i++ ) {
		const idCmdArgs &line = com_consoleLines[ i ];
		if ( line.Argc() == 0 ) {
			continue;
		}
		const char *cmd = line.Argv( 0 );
		bool isSet = !idStr::Icmp( cmd, "set" ) || !idStr::Icmp( cmd, "seta" ) || !idStr::Icmp( cmd, "sets" )
			|| !idStr::Icmp( cmd, "sett" ) || !idStr::Icmp( cmd, "setu" );
		if ( !isSet ) {
			return true;
		}
		if ( line.Argc() > 1 ) {
			const char *cvar = line.Argv( 1 );
			if ( !idStr::Icmp( cvar, "fs_game" ) || !idStr::Icmp( cvar, "fs_game_base" ) || !idStr::Icmp( cvar, "fs_addons" )
				|| !idStr::Icmp( cvar, "com_originalDoom3" ) // Code Modification - Original Doom 3: lets a shortcut start it directly
				|| !idStr::Icmp( cvar, "com_gameProfile" ) ) { // Code Modification - Game Profiles: an explicit game choice
				return true;
			}
		}
	}
	return false;
}
// End of Code Modification - Game Launcher

/*
==================
idCommonLocal::CheckToolMode

Check for "renderbump", "dmap", or "editor" on the command line,
and force fullscreen off in those cases
==================
*/
void idCommonLocal::CheckToolMode( void ) {
	int			i;

	for ( i = 0 ; i < com_numConsoleLines ; i++ ) {
		if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "guieditor" ) ) {
			com_editors |= EDITOR_GUI;
		}
		else if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "debugger" ) ) {
			com_editors |= EDITOR_DEBUGGER;
		}
		else if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "editor" ) ) {
			com_editors |= EDITOR_RADIANT;
		}
		// Nerve: Add support for the material editor
		else if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "materialEditor" ) ) {
			com_editors |= EDITOR_MATERIAL;
		}

		if ( !idStr::Icmp( com_consoleLines[ i ].Argv(0), "renderbump" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "editor" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "guieditor" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "debugger" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "dmap" )
			|| !idStr::Icmp( com_consoleLines[ i ].Argv(0), "materialEditor" )
			) {
			cvarSystem->SetCVarBool( "r_fullscreen", false );
			return;
		}
	}
}

/*
==================
idCommonLocal::StartupVariable

Searches for command line parameters that are set commands.
If match is not NULL, only that cvar will be looked for.
That is necessary because cddir and basedir need to be set
before the filesystem is started, but all other sets should
be after execing the config and default.
==================
*/
void idCommonLocal::StartupVariable( const char *match, bool once ) {
	int			i;
	const char *s;

	i = 0;
	while (	i < com_numConsoleLines ) {
		if ( strcmp( com_consoleLines[ i ].Argv( 0 ), "set" ) ) {
			i++;
			continue;
		}

		s = com_consoleLines[ i ].Argv(1);

		if ( !match || !idStr::Icmp( s, match ) ) {
			cvarSystem->SetCVarString( s, com_consoleLines[ i ].Argv( 2 ) );
			if ( once ) {
				// kill the line
				int j = i + 1;
				while ( j < com_numConsoleLines ) {
					com_consoleLines[ j - 1 ] = com_consoleLines[ j ];
					j++;
				}
				com_numConsoleLines--;
				continue;
			}
		}
		i++;
	}
}

/*
==================
idCommonLocal::AddStartupCommands

Adds command line parameters as script statements
Commands are separated by + signs

Returns true if any late commands were added, which
will keep the demoloop from immediately starting
==================
*/
bool idCommonLocal::AddStartupCommands( void ) {
	int		i;
	bool	added;

	added = false;
	// quote every token, so args with semicolons can work
	for ( i = 0; i < com_numConsoleLines; i++ ) {
		if ( !com_consoleLines[i].Argc() ) {
			continue;
		}

		// set commands won't override menu startup
		if ( idStr::Icmpn( com_consoleLines[i].Argv(0), "set", 3 ) ) {
			added = true;
		}
		// directly as tokenized so nothing gets screwed
		cmdSystem->BufferCommandArgs( CMD_EXEC_APPEND, com_consoleLines[i] );
	}

	return added;
}

/*
=================
idCommonLocal::InitTool
=================
*/
void idCommonLocal::InitTool( const toolFlag_t tool, const idDict *dict ) {
}

/*
==================
idCommonLocal::ActivateTool

Activates or Deactivates a tool
==================
*/
void idCommonLocal::ActivateTool( bool active ) {
	com_editorActive = active;
}

/*
==================
idCommonLocal::WriteFlaggedCVarsToFile
==================
*/
void idCommonLocal::WriteFlaggedCVarsToFile( const char *filename, int flags, const char *setCmd ) {
	idFile *f;

	f = fileSystem->OpenFileWrite( filename, "fs_configpath" );
	if ( !f ) {
		Printf( "Couldn't write %s.\n", filename );
		return;
	}
	cvarSystem->WriteFlaggedVariables( flags, setCmd, f );
	fileSystem->CloseFile( f );
}

/*
==================
idCommonLocal::WriteConfigToFile
==================
*/
void idCommonLocal::WriteConfigToFile( const char *filename ) {
	idFile *f;
#ifdef ID_WRITE_VERSION
	ID_TIME_T t;
	char *curtime;
	idStr runtag;
	idFile_Memory compressed( "compressed" );
	idBase64 out;
#endif

	f = SafeFile_OpenWrite( filename, SAFEFILE_SETTINGS, "fs_configpath" );	// Code Modification - Safe Files

#ifdef ID_WRITE_VERSION
	assert( config_compressor );
	t = time( NULL );
	curtime = ctime( &t );
	sprintf( runtag, "%s - %s", cvarSystem->GetCVarString( "si_version" ), curtime );
	config_compressor->Init( &compressed, true, 8 );
	config_compressor->Write( runtag.c_str(), runtag.Length() );
	config_compressor->FinishCompress( );
	out.Encode( (const byte *)compressed.GetDataPtr(), compressed.Length() );
	f->Printf( "// %s\n", out.c_str() );
#endif

	idKeyInput::WriteBindings( f );
	cvarSystem->WriteFlaggedVariables( CVAR_ARCHIVE, "seta", f );
	fileSystem->CloseFile( f );
}

/*
===============
idCommonLocal::WriteConfiguration

Writes key bindings and archived cvars to config file if modified
===============
*/
void idCommonLocal::WriteConfiguration( void ) {
	D3P_ScopedCPUSample(WriteConfiguration);
	// if we are quiting without fully initializing, make sure
	// we don't write out anything
	if ( !com_fullyInitialized ) {
		return;
	}
	// Code Modification - Effect Preview: its settings are not the player's
	if ( EffectPreview_Active() ) {
		return;
	}
	// End of Code Modification - Effect Preview

	if ( !( cvarSystem->GetModifiedFlags() & CVAR_ARCHIVE ) ) {
		return;
	}
	cvarSystem->ClearModifiedFlags( CVAR_ARCHIVE );

	// disable printing out the "Writing to:" message
	bool developer = com_developer.GetBool();
	com_developer.SetBool( false );

	WriteConfigToFile( CONFIG_FILE );
	session->WriteCDKey( );

	// restore the developer cvar
	com_developer.SetBool( developer );
}

/*
===============
KeysFromBinding()
Returns the key bound to the command
===============
*/
const char* idCommonLocal::KeysFromBinding( const char *bind ) {
	return idKeyInput::KeysFromBinding( bind );
}

/*
===============
BindingFromKey()
Returns the binding bound to key
===============
*/
const char* idCommonLocal::BindingFromKey( const char *key ) {
	return idKeyInput::BindingFromKey( key );
}

/*
===============
ButtonState()
Returns the state of the button
===============
*/
int	idCommonLocal::ButtonState( int key ) {
	return usercmdGen->ButtonState(key);
}

/*
===============
ButtonState()
Returns the state of the key
===============
*/
int	idCommonLocal::KeyState( int key ) {
	return usercmdGen->KeyState(key);
}

//============================================================================

/*
============
idCmdSystemLocal::PrintMemInfo_f

This prints out memory debugging data
============
*/
static void PrintMemInfo_f( const idCmdArgs &args ) {
	MemInfo_t mi;

	memset( &mi, 0, sizeof( mi ) );
	mi.filebase = session->GetCurrentMapName();

	renderSystem->PrintMemInfo( &mi );			// textures and models
	soundSystem->PrintMemInfo( &mi );			// sounds

	common->Printf( " Used image memory: %s bytes\n", idStr::FormatNumber( mi.imageAssetsTotal ).c_str() );
	mi.assetTotals += mi.imageAssetsTotal;

	common->Printf( " Used model memory: %s bytes\n", idStr::FormatNumber( mi.modelAssetsTotal ).c_str() );
	mi.assetTotals += mi.modelAssetsTotal;

	common->Printf( " Used sound memory: %s bytes\n", idStr::FormatNumber( mi.soundAssetsTotal ).c_str() );
	mi.assetTotals += mi.soundAssetsTotal;

	common->Printf( " Used asset memory: %s bytes\n", idStr::FormatNumber( mi.assetTotals ).c_str() );

	// write overview file
	idFile *f;

	f = fileSystem->OpenFileAppend( "maps/printmeminfo.txt" );
	if ( !f ) {
		return;
	}

	f->Printf( "total(%s ) image(%s ) model(%s ) sound(%s ): %s\n", idStr::FormatNumber( mi.assetTotals ).c_str(), idStr::FormatNumber( mi.imageAssetsTotal ).c_str(),
		idStr::FormatNumber( mi.modelAssetsTotal ).c_str(), idStr::FormatNumber( mi.soundAssetsTotal ).c_str(), mi.filebase.c_str() );

	fileSystem->CloseFile( f );
}

/*
==================
Com_Error_f

Just throw a fatal error to test error shutdown procedures.
==================
*/
static void Com_Error_f( const idCmdArgs &args ) {
	if ( !com_developer.GetBool() ) {
		commonLocal.Printf( "error may only be used in developer mode\n" );
		return;
	}

	if ( args.Argc() > 1 ) {
		commonLocal.FatalError( "Testing fatal error" );
	} else {
		commonLocal.Error( "Testing drop error" );
	}
}

/*
==================
Com_Freeze_f

Just freeze in place for a given number of seconds to test error recovery.
==================
*/
static void Com_Freeze_f( const idCmdArgs &args ) {
	float	s;
	int		start, now;

	if ( args.Argc() != 2 ) {
		commonLocal.Printf( "freeze <seconds>\n" );
		return;
	}

	if ( !com_developer.GetBool() ) {
		commonLocal.Printf( "freeze may only be used in developer mode\n" );
		return;
	}

	s = atof( args.Argv(1) );

	start = eventLoop->Milliseconds();

	while ( 1 ) {
		now = eventLoop->Milliseconds();
		if ( ( now - start ) * 0.001f > s ) {
			break;
		}
	}
}

/*
=================
Com_Crash_f

A way to force a bus error for development reasons
=================
*/
static void Com_Crash_f( const idCmdArgs &args ) {
	if ( !com_developer.GetBool() ) {
		commonLocal.Printf( "crash may only be used in developer mode\n" );
		return;
	}

#ifdef __GNUC__
	__builtin_trap();
#else
	* ( volatile int * ) 0 = 0x12345678;	// Code Modification - Crash Reports: without volatile compilers may drop it
#endif
}

/*
=================
Com_Quit_f
=================
*/
static void Com_Quit_f( const idCmdArgs &args ) {
	commonLocal.Quit();
}

/*
===============
Com_WriteConfig_f

Write the config file to a specific name
===============
*/
void Com_WriteConfig_f( const idCmdArgs &args ) {
	idStr	filename;

	if ( args.Argc() != 2 ) {
		commonLocal.Printf( "Usage: writeconfig <filename>\n" );
		return;
	}

	filename = args.Argv(1);
	filename.DefaultFileExtension( ".cfg" );
	commonLocal.Printf( "Writing %s.\n", filename.c_str() );
	commonLocal.WriteConfigToFile( filename );
}

/*
=================
Com_SetMachineSpecs_f
=================
*/
void Com_SetMachineSpec_f( const idCmdArgs &args ) {
	commonLocal.SetMachineSpec();
}

/*
=================
Com_ExecMachineSpecs_f
=================
*/
#ifdef MACOS_X
void OSX_GetVideoCard( int& outVendorId, int& outDeviceId );
bool OSX_GetCPUIdentification( int& cpuId, bool& oldArchitecture );
#endif
void Com_ExecMachineSpec_f( const idCmdArgs &args ) {
	// DG: add an optional "nores" argument for "don't change the resolution" (r_mode)
	bool nores = args.Argc() > 1 && idStr::Icmp( args.Argv(1), "nores" ) == 0;
	cvarSystem->SetCVarInteger( "r_useSoftParticles", 0, CVAR_ARCHIVE ); // DG: disable soft particles for all but ultra
	if ( com_machineSpec.GetInteger() == 3 ) { // ultra
		//cvarSystem->SetCVarInteger( "image_anisotropy", 1, CVAR_ARCHIVE ); DG: redundant, set again below
		cvarSystem->SetCVarInteger( "image_lodbias", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_forceDownSize", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_roundDown", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_preload", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useAllFormats", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecular", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBump", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecularLimit", 64, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBumpLimit", 256, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_usePrecompressedTextures", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downsize", 0			, CVAR_ARCHIVE );
		cvarSystem->SetCVarString( "image_filter", "GL_LINEAR_MIPMAP_LINEAR", CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_anisotropy", 8, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useCompression", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_ignoreHighQuality", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "s_maxSoundsPerShader", 0, CVAR_ARCHIVE );
		if ( !nores ) // DG: added optional "nores" argument
			cvarSystem->SetCVarInteger( "r_mode", 5, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useNormalCompression", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "r_multiSamples", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "r_useSoftParticles", 1, CVAR_ARCHIVE ); // DG: enable soft particles for ultra preset
	} else if ( com_machineSpec.GetInteger() == 2 ) { // high
		cvarSystem->SetCVarString( "image_filter", "GL_LINEAR_MIPMAP_LINEAR", CVAR_ARCHIVE );
		//cvarSystem->SetCVarInteger( "image_anisotropy", 1, CVAR_ARCHIVE ); DG: redundant, set again below
		cvarSystem->SetCVarInteger( "image_lodbias", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_forceDownSize", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_roundDown", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_preload", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useAllFormats", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecular", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBump", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecularLimit", 64, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBumpLimit", 256, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_usePrecompressedTextures", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downsize", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_anisotropy", 8, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useCompression", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_ignoreHighQuality", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "s_maxSoundsPerShader", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useNormalCompression", 0, CVAR_ARCHIVE );
		if ( !nores ) // DG: added optional "nores" argument
			cvarSystem->SetCVarInteger( "r_mode", 4, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "r_multiSamples", 0, CVAR_ARCHIVE );
	} else if ( com_machineSpec.GetInteger() == 1 ) { // medium
		cvarSystem->SetCVarString( "image_filter", "GL_LINEAR_MIPMAP_LINEAR", CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_anisotropy", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_lodbias", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSize", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_forceDownSize", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_roundDown", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_preload", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useCompression", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useAllFormats", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_usePrecompressedTextures", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecular", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBump", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecularLimit", 64, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBumpLimit", 256, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useNormalCompression", 2, CVAR_ARCHIVE );
		if ( !nores ) // DG: added optional "nores" argument
			cvarSystem->SetCVarInteger( "r_mode", 3, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "r_multiSamples", 0, CVAR_ARCHIVE );
	} else { // low
		cvarSystem->SetCVarString( "image_filter", "GL_LINEAR_MIPMAP_LINEAR", CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_anisotropy", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_lodbias", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_roundDown", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_preload", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useAllFormats", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_usePrecompressedTextures", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSize", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_anisotropy", 0, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useCompression", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_ignoreHighQuality", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "s_maxSoundsPerShader", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecular", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBump", 1, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeSpecularLimit", 64, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_downSizeBumpLimit", 256, CVAR_ARCHIVE );
		if ( !nores ) // DG: added optional "nores" argument
			cvarSystem->SetCVarInteger( "r_mode", 3	, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "image_useNormalCompression", 2, CVAR_ARCHIVE );
		cvarSystem->SetCVarInteger( "r_multiSamples", 0, CVAR_ARCHIVE );
	}

	cvarSystem->SetCVarBool( "com_purgeAll", false, CVAR_ARCHIVE );
	cvarSystem->SetCVarBool( "r_forceLoadImages", false, CVAR_ARCHIVE );

	cvarSystem->SetCVarBool( "g_decals", true, CVAR_ARCHIVE );
	cvarSystem->SetCVarBool( "g_projectileLights", true, CVAR_ARCHIVE );
	cvarSystem->SetCVarBool( "g_doubleVision", true, CVAR_ARCHIVE );
	cvarSystem->SetCVarBool( "g_muzzleFlash", true, CVAR_ARCHIVE );

#if MACOS_X
	// On low settings, G4 systems & 64MB FX5200/NV34 Systems should default shadows off
	bool oldArch;
	int vendorId, deviceId, cpuId;
	OSX_GetVideoCard( vendorId, deviceId );
	OSX_GetCPUIdentification( cpuId, oldArch );
	bool isFX5200 = vendorId == 0x10DE && ( deviceId & 0x0FF0 ) == 0x0320;
	if ( oldArch && ( com_machineSpec.GetInteger() == 0 ) ) {
		cvarSystem->SetCVarBool( "r_shadows", false, CVAR_ARCHIVE );
	} else {
		cvarSystem->SetCVarBool( "r_shadows", true, CVAR_ARCHIVE );
	}
#endif
}

/*
=================
Com_ReloadEngine_f
=================
*/
void Com_ReloadEngine_f( const idCmdArgs &args ) {
	bool menu = false;

	if ( !commonLocal.IsInitialized() ) {
		return;
	}

	if ( args.Argc() > 1 && idStr::Icmp( args.Argv( 1 ), "menu" ) == 0 ) {
		menu = true;
	}

	common->Printf( "============= ReloadEngine start =============\n" );
	if ( !menu ) {
		Sys_ShowConsole( 1, false );
	}
	commonLocal.ShutdownGame( true );
	commonLocal.InitGame();
	if ( !menu && !idAsyncNetwork::serverDedicated.GetBool() ) {
		Sys_ShowConsole( 0, false );
	}
	common->Printf( "============= ReloadEngine end ===============\n" );

	if ( !cmdSystem->PostReloadEngine() ) {
		if ( menu ) {
			session->StartMenu( );
		}
	}
}

/*
===============
idCommonLocal::GetLanguageDict
===============
*/
const idLangDict *idCommonLocal::GetLanguageDict( void ) {
	return &languageDict;
}

/*
===============
idCommonLocal::FilterLangList
===============
*/
void idCommonLocal::FilterLangList( idStrList* list, idStr lang ) {

	idStr temp;
	for( int i = 0; i < list->Num(); i++ ) {
		temp = (*list)[i];
		temp = temp.Right(temp.Length()-strlen("strings/"));
		temp = temp.Left(lang.Length());
		if(idStr::Icmp(temp, lang) != 0) {
			list->RemoveIndex(i);
			i--;
		}
	}
}

/*
===============
idCommonLocal::InitLanguageDict
===============
*/
void idCommonLocal::InitLanguageDict( void ) {
	idStr fileName;
	languageDict.Clear();

	//D3XP: Instead of just loading a single lang file for each language
	//we are going to load all files that begin with the language name
	//similar to the way pak files work. So you can place english001.lang
	//to add new strings to the english language dictionary
	idFileList*	langFiles;
	langFiles =  fileSystem->ListFilesTree( "strings", ".lang", true );

	idStrList langList = langFiles->GetList();

	StartupVariable( "sys_lang", false );	// let it be set on the command line - this is needed because this init happens very early
	idStr langName = cvarSystem->GetCVarString( "sys_lang" );

	//Loop through the list and filter
	idStrList currentLangList = langList;
	FilterLangList(&currentLangList, langName);

	if ( currentLangList.Num() == 0 ) {
		// reset cvar to default and try to load again
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "reset sys_lang" );
		langName = cvarSystem->GetCVarString( "sys_lang" );
		currentLangList = langList;
		FilterLangList(&currentLangList, langName);
	}

	for( int i = 0; i < currentLangList.Num(); i++ ) {
		languageDict.Load( currentLangList[i], false );
	}

	fileSystem->FreeFileList(langFiles);

	Sys_InitScanTable();
}

/*
================
AppendQuoted

Tabs and line ends are written as \t and \n again.
================
*/
static void AppendQuoted( idStr &out, const idStr &text ) {
	out += "\"";
	for ( int i = 0; i < text.Length(); i++ ) {
		if ( text[i] == '\t' ) {
			out += "\\t";
		} else if ( text[i] == '\n' || text[i] == '\r' ) {
			out += "\\n";
		} else {
			out += text[i];
		}
	}
	out += "\"";
}

/*
===============
idCommonLocal::LocalizeGui
===============
*/
void idCommonLocal::LocalizeGui( const char *fileName, idLangDict &langDict ) {
	idStr out, ws, work;
	const char *buffer = NULL;
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT );
	if ( fileSystem->ReadFile( fileName, (void**)&buffer ) > 0 ) {
		src.LoadMemory( buffer, strlen(buffer), fileName );
		if ( src.IsLoaded() ) {
			idFile *outFile = fileSystem->OpenFileWrite( fileName );
			common->Printf( "Processing %s\n", fileName );
			session->UpdateScreen();
			idToken token;
			while( src.ReadToken( &token ) ) {
				src.GetLastWhiteSpace( ws );
				out += ws;
				if ( token.type == TT_STRING ) {
					out += va( "\"%s\"", token.c_str() );
				} else {
					out += token;
				}
				if ( out.Length() > 200000 ) {
					outFile->Write( out.c_str(), out.Length() );
					out = "";
				}
				work = token.Right( 6 );
				if ( token.Icmp( "text" ) == 0 || work.Icmp( "::text" ) == 0 || token.Icmp( "choices" ) == 0 ) {
					if ( src.ReadToken( &token ) ) {
						// see if already exists, if so save that id to this position in this file
						// otherwise add this to the list and save the id to this position in this file
						src.GetLastWhiteSpace( ws );
						out += ws;
						token = langDict.AddString( token );
						AppendQuoted( out, token );
					}
				} else if ( token.Icmp( "comment" ) == 0 ) {
					if ( src.ReadToken( &token ) ) {
						// need to write these out by hand to preserve any \n's
						// see if already exists, if so save that id to this position in this file
						// otherwise add this to the list and save the id to this position in this file
						src.GetLastWhiteSpace( ws );
						out += ws;
						AppendQuoted( out, token );
					}
				}
			}
			outFile->Write( out.c_str(), out.Length() );
			fileSystem->CloseFile( outFile );
		}
		fileSystem->FreeFile( (void*)buffer );
	}
}

/*
=================
ReloadLanguage_f
=================
*/
void Com_ReloadLanguage_f( const idCmdArgs &args ) {
	commonLocal.InitLanguageDict();
}

typedef idHashTable<idStrList> ListHash;
void LoadMapLocalizeData(ListHash& listHash) {

	idStr fileName = "map_localize.cfg";
	const char *buffer = NULL;
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT );

	if ( fileSystem->ReadFile( fileName, (void**)&buffer ) > 0 ) {
		src.LoadMemory( buffer, strlen(buffer), fileName );
		if ( src.IsLoaded() ) {
			idStr classname;
			idToken token;



			while ( src.ReadToken( &token ) ) {
				classname = token;
				src.ExpectTokenString( "{" );

				idStrList list;
				while ( src.ReadToken( &token) ) {
					if ( token == "}" ) {
						break;
					}
					list.Append(token);
				}

				listHash.Set(classname, list);
			}
		}
		fileSystem->FreeFile( (void*)buffer );
	}

}

void LoadGuiParmExcludeList(idStrList& list) {

	idStr fileName = "guiparm_exclude.cfg";
	const char *buffer = NULL;
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT );

	if ( fileSystem->ReadFile( fileName, (void**)&buffer ) > 0 ) {
		src.LoadMemory( buffer, strlen(buffer), fileName );
		if ( src.IsLoaded() ) {
			idStr classname;
			idToken token;



			while ( src.ReadToken( &token ) ) {
				list.Append(token);
			}
		}
		fileSystem->FreeFile( (void*)buffer );
	}
}

bool TestMapVal(idStr& str) {
	//Already Localized?
	if(str.Find("#str_") != -1) {
		return false;
	}

	return true;
}

bool TestGuiParm(const char* parm, const char* value, idStrList& excludeList) {

	idStr testVal = value;

	//Already Localized?
	if(testVal.Find("#str_") != -1) {
		return false;
	}

	//Numeric
	if(testVal.IsNumeric()) {
		return false;
	}

	//Contains ::
	if(testVal.Find("::") != -1) {
		return false;
	}

	//Contains /
	if(testVal.Find("/") != -1) {
		return false;
	}

	if(excludeList.Find(testVal)) {
		return false;
	}

	return true;
}

void GetFileList(const char* dir, const char* ext, idStrList& list) {

	//Recurse Subdirectories
	idStrList dirList;
	Sys_ListFiles(dir, "/", dirList);
	for(int i = 0; i < dirList.Num(); i++) {
		if(dirList[i] == "." || dirList[i] == "..") {
			continue;
		}
		idStr fullName = va("%s/%s", dir, dirList[i].c_str());
		GetFileList(fullName, ext, list);
	}

	idStrList fileList;
	Sys_ListFiles(dir, ext, fileList);
	for(int i = 0; i < fileList.Num(); i++) {
		idStr fullName = va("%s/%s", dir, fileList[i].c_str());
		list.Append(fullName);
	}
}

int LocalizeMap(const char* mapName, idLangDict &langDict, ListHash& listHash, idStrList& excludeList, bool writeFile) {

	common->Printf("Localizing Map '%s'\n", mapName);

	int strCount = 0;

	idMapFile map;
	if ( map.Parse(mapName, false, false ) ) {
		int count = map.GetNumEntities();
		for ( int j = 0; j < count; j++ ) {
			idMapEntity *ent = map.GetEntity( j );
			if ( ent ) {

				idStr classname = ent->epairs.GetString("classname");

				//Hack: for info_location
				bool hasLocation = false;

				idStrList* list;
				listHash.Get(classname, &list);
				if(list) {

					for(int k = 0; k < list->Num(); k++) {

						idStr val = ent->epairs.GetString((*list)[k], "");

						if(val.Length() && classname == "info_location" && (*list)[k] == "location") {
							hasLocation = true;
						}

						if(val.Length() && TestMapVal(val)) {

							if(!hasLocation || (*list)[k] == "location") {
								//Localize it!!!
								strCount++;
								ent->epairs.Set( (*list)[k], langDict.AddString( val ) );
							}
						}
					}
				}

				listHash.Get("all", &list);
				if(list) {
					for(int k = 0; k < list->Num(); k++) {
						idStr val = ent->epairs.GetString((*list)[k], "");
						if(val.Length() && TestMapVal(val)) {
							//Localize it!!!
							strCount++;
							ent->epairs.Set( (*list)[k], langDict.AddString( val ) );
						}
					}
				}

				//Localize the gui_parms
				const idKeyValue* kv = ent->epairs.MatchPrefix("gui_parm");
				while( kv ) {
					if(TestGuiParm(kv->GetKey(), kv->GetValue(), excludeList)) {
						//Localize It!
						strCount++;
						ent->epairs.Set( kv->GetKey(), langDict.AddString( kv->GetValue() ) );
					}
					kv = ent->epairs.MatchPrefix( "gui_parm", kv );
				}
			}
		}
		if(writeFile && strCount > 0)  {
			//Before we write the map file lets make a backup of the original
			idStr file =  fileSystem->RelativePathToOSPath(mapName);
			idStr bak = file.Left(file.Length() - 4);
			bak.Append(".bak_loc");
			fileSystem->CopyFile( file, bak );

			map.Write( mapName, ".map" );
		}
	}

	common->Printf("Count: %d\n", strCount);
	return strCount;
}

/*
=================
LocalizeMaps_f
=================
*/
void Com_LocalizeMaps_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "Usage: localizeMaps <count | dictupdate | all> <map>\n" );
		return;
	}

	int strCount = 0;

	bool count = false;
	bool dictUpdate = false;
	bool write = false;

	if ( idStr::Icmp( args.Argv(1), "count" ) == 0 ) {
		count = true;
	} else if ( idStr::Icmp( args.Argv(1), "dictupdate" ) == 0 ) {
		count = true;
		dictUpdate = true;
	} else if ( idStr::Icmp( args.Argv(1), "all" ) == 0 ) {
		count = true;
		dictUpdate = true;
		write = true;
	} else {
		common->Printf( "Invalid Command\n" );
		common->Printf( "Usage: localizeMaps <count | dictupdate | all>\n" );
		return;

	}

	idLangDict strTable;
	idStr filename = va("strings/english%.3i.lang", com_product_lang_ext.GetInteger());
	if(strTable.Load( filename ) == false) {
		//This is a new file so set the base index
		strTable.SetBaseID(com_product_lang_ext.GetInteger()*100000);
	}

	common->SetRefreshOnPrint( true );

	ListHash listHash;
	LoadMapLocalizeData(listHash);

	idStrList excludeList;
	LoadGuiParmExcludeList(excludeList);

	if(args.Argc() == 3) {
		strCount += LocalizeMap(args.Argv(2), strTable, listHash, excludeList, write);
	} else {
		idStrList files;
		//wow, what now? a hardcoded path?
		GetFileList("z:/d3xp/d3xp/maps/game", "*.map", files);
		for ( int i = 0; i < files.Num(); i++ ) {
			idStr file =  fileSystem->OSPathToRelativePath(files[i]);
			strCount += LocalizeMap(file, strTable, listHash, excludeList, write);
		}
	}

	if(count) {
		common->Printf("Localize String Count: %d\n", strCount);
	}

	common->SetRefreshOnPrint( false );

	if(dictUpdate) {
		strTable.Save( filename );
	}
}

/*
=================
LocalizeGuis_f
=================
*/
void Com_LocalizeGuis_f( const idCmdArgs &args ) {

	if ( args.Argc() != 2 ) {
		common->Printf( "Usage: localizeGuis <all | gui>\n" );
		return;
	}

	idLangDict strTable;

	idStr filename = va("strings/english%.3i.lang", com_product_lang_ext.GetInteger());
	if(strTable.Load( filename ) == false) {
		//This is a new file so set the base index
		strTable.SetBaseID(com_product_lang_ext.GetInteger()*100000);
	}

	idFileList *files;
	if ( idStr::Icmp( args.Argv(1), "all" ) == 0 ) {
		idStr game = cvarSystem->GetCVarString( "fs_game" );
		if(game.Length()) {
			files = fileSystem->ListFilesTree( "guis", "*.gui", true, game );
		} else {
			files = fileSystem->ListFilesTree( "guis", "*.gui", true );
		}
		for ( int i = 0; i < files->GetNumFiles(); i++ ) {
			commonLocal.LocalizeGui( files->GetFile( i ), strTable );
		}
		fileSystem->FreeFileList( files );

		if(game.Length()) {
			files = fileSystem->ListFilesTree( "guis", "*.pd", true, game );
		} else {
			files = fileSystem->ListFilesTree( "guis", "*.pd", true, "d3xp" );
		}

		for ( int i = 0; i < files->GetNumFiles(); i++ ) {
			commonLocal.LocalizeGui( files->GetFile( i ), strTable );
		}
		fileSystem->FreeFileList( files );

	} else {
		commonLocal.LocalizeGui( args.Argv(1), strTable );
	}
	strTable.Save( filename );
}

/*
=================
Com_StartBuild_f
=================
*/
void Com_StartBuild_f( const idCmdArgs &args ) {
	globalImages->StartBuild();
}

/*
=================
Com_FinishBuild_f
=================
*/
void Com_FinishBuild_f( const idCmdArgs &args ) {
	if ( game ) {
		game->CacheDictionaryMedia( NULL );
	}
	globalImages->FinishBuild( ( args.Argc() > 1 ) );
}

/*
==============
Com_Help_f
==============
*/
void Com_Help_f( const idCmdArgs &args ) {
	common->Printf( "\nCommonly used commands:\n" );
	common->Printf( "  spawnServer      - start the server.\n" );
	common->Printf( "  disconnect       - shut down the server.\n" );
	common->Printf( "  listCmds         - list all console commands.\n" );
	common->Printf( "  listCVars        - list all console variables.\n" );
	common->Printf( "  kick             - kick a client by number.\n" );
	common->Printf( "  gameKick         - kick a client by name.\n" );
	common->Printf( "  serverNextMap    - immediately load next map.\n" );
	common->Printf( "  serverMapRestart - restart the current map.\n" );
	common->Printf( "  serverForceReady - force all players to ready status.\n" );
	common->Printf( "\nCommonly used variables:\n" );
	common->Printf( "  si_name          - server name (change requires a restart to see)\n" );
	common->Printf( "  si_gametype      - type of game.\n" );
	common->Printf( "  si_fragLimit     - max kills to win (or lives in Last Man Standing).\n" );
	common->Printf( "  si_timeLimit     - maximum time a game will last.\n" );
	common->Printf( "  si_warmup        - do pre-game warmup.\n" );
	common->Printf( "  si_pure          - pure server.\n" );
	common->Printf( "  g_mapCycle       - name of .scriptcfg file for cycling maps.\n" );
	common->Printf( "See mapcycle.scriptcfg for an example of a mapcyle script.\n\n" );
}

/*
=================
idCommonLocal::InitCommands
=================
*/
void idCommonLocal::InitCommands( void ) {
	cmdSystem->AddCommand( "error", Com_Error_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "causes an error" );
	cmdSystem->AddCommand( "crash", Com_Crash_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "causes a crash" );
	cmdSystem->AddCommand( "freeze", Com_Freeze_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "freezes the game for a number of seconds" );
	cmdSystem->AddCommand( "quit", Com_Quit_f, CMD_FL_SYSTEM, "quits the game" );
	cmdSystem->AddCommand( "exit", Com_Quit_f, CMD_FL_SYSTEM, "exits the game" );
	cmdSystem->AddCommand( "writeConfig", Com_WriteConfig_f, CMD_FL_SYSTEM, "writes a config file" );
	cmdSystem->AddCommand( "restoreSettings", SettingsBackup_Restore_f, CMD_FL_SYSTEM, "lists the backups of the settings, or loads one of them" );	// Code Modification - Safe Files
	cmdSystem->AddCommand( "reloadEngine", Com_ReloadEngine_f, CMD_FL_SYSTEM, "reloads the engine down to including the file system" );
	cmdSystem->AddCommand( "setMachineSpec", Com_SetMachineSpec_f, CMD_FL_SYSTEM, "detects system capabilities and sets com_machineSpec to appropriate value" );
	cmdSystem->AddCommand( "execMachineSpec", Com_ExecMachineSpec_f, CMD_FL_SYSTEM, "execs the appropriate config files and sets cvars based on com_machineSpec" );
	cmdSystem->AddCommand( "graphicsPreset", GraphicsPreset_f, CMD_FL_SYSTEM, "sets the graphics to what fits a card: auto, or one of the names it lists" );	// Code Modification - Graphics Presets

	cmdSystem->AddCommand( "dhewm3Settings", Com_Dhewm3Settings_f, CMD_FL_SYSTEM, "Toggles (opens/closes) the (advanced) dhewm3 settings menu" );

	Studio_RegisterCommands(); // Code Modification - Studio Editor: "studio" opens the in-engine level editor

#if	!defined( ID_DEDICATED )
	// compilers
	cmdSystem->AddCommand( "dmap", Dmap_f, CMD_FL_TOOL, "compiles a map", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "renderbump", RenderBump_f, CMD_FL_TOOL, "renders a bump map", idCmdSystem::ArgCompletion_ModelName );
	cmdSystem->AddCommand( "renderbumpFlat", RenderBumpFlat_f, CMD_FL_TOOL, "renders a flat bump map", idCmdSystem::ArgCompletion_ModelName );
	cmdSystem->AddCommand( "runAAS", RunAAS_f, CMD_FL_TOOL, "compiles an AAS file for a map", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "runAASDir", RunAASDir_f, CMD_FL_TOOL, "compiles AAS files for all maps in a folder", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "runReach", RunReach_f, CMD_FL_TOOL, "calculates reachability for an AAS file", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "roq", RoQFileEncode_f, CMD_FL_TOOL, "encodes a roq file" );
#endif

	cmdSystem->AddCommand( "printMemInfo", PrintMemInfo_f, CMD_FL_SYSTEM, "prints memory debugging data" );

	// idLib commands
	cmdSystem->AddCommand( "memoryDump", Mem_Dump_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "creates a memory dump" );
	cmdSystem->AddCommand( "memoryDumpCompressed", Mem_DumpCompressed_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "creates a compressed memory dump" );
	cmdSystem->AddCommand( "showStringMemory", idStr::ShowMemoryUsage_f, CMD_FL_SYSTEM, "shows memory used by strings" );
	cmdSystem->AddCommand( "showDictMemory", idDict::ShowMemoryUsage_f, CMD_FL_SYSTEM, "shows memory used by dictionaries" );
	cmdSystem->AddCommand( "listDictKeys", idDict::ListKeys_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "lists all keys used by dictionaries" );
	cmdSystem->AddCommand( "listDictValues", idDict::ListValues_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "lists all values used by dictionaries" );
	cmdSystem->AddCommand( "testSIMD", idSIMD::Test_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "test SIMD code" );

	// localization
	cmdSystem->AddCommand( "localizeGuis", Com_LocalizeGuis_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "localize guis" );
	cmdSystem->AddCommand( "localizeMaps", Com_LocalizeMaps_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "localize maps" );
	cmdSystem->AddCommand( "reloadLanguage", Com_ReloadLanguage_f, CMD_FL_SYSTEM, "reload language dict" );

	//D3XP Localization

	// build helpers
	Benchmark_Init();	// Code Modification - Benchmark
	Voice_Init();	// Code Modification - Voice Controls
	HDRSetup_Init();	// Code Modification - HDR Setup
	cmdSystem->AddCommand( "startBuild", Com_StartBuild_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "prepares to make a build" );
	cmdSystem->AddCommand( "finishBuild", Com_FinishBuild_f, CMD_FL_SYSTEM|CMD_FL_CHEAT, "finishes the build process" );

#ifdef ID_DEDICATED
	cmdSystem->AddCommand( "help", Com_Help_f, CMD_FL_SYSTEM, "shows help" );
#endif
}

/*
=================
idCommonLocal::InitRenderSystem
=================
*/
void idCommonLocal::InitRenderSystem( void ) {
	if ( com_skipRenderer.GetBool() ) {
		return;
	}

	renderSystem->InitOpenGL();
	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04343" ) );
}

/*
=================
idCommonLocal::PrintLoadingMessage
=================
*/
void idCommonLocal::PrintLoadingMessage( const char *msg ) {
	if ( !( msg && *msg ) ) {
		return;
	}
	renderSystem->BeginFrame( renderSystem->GetScreenWidth(), renderSystem->GetScreenHeight() );
	renderSystem->DrawStretchPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 1, 1, declManager->FindMaterial( "splashScreen" ) );
	int len = strlen( msg );
	// Code Modification - Quake 4 Console Font: Quake 4 has no textures/bigchars; its console font is fonts/english/bigchars.
	const idMaterial *charSet = declManager->FindMaterial( Com_IsQuake4() ? "fonts/english/bigchars" : "textures/bigchars" );
	renderSystem->DrawSmallStringExt( ( 640 - len * SMALLCHAR_WIDTH ) / 2, 410, msg, idVec4( 0.0f, 0.81f, 0.94f, 1.0f ), true, charSet );
	// End of Code Modification - Quake 4 Console Font
	renderSystem->EndFrame( NULL, NULL );
}

/*
=================
idCommonLocal::InitSIMD
=================
*/
void idCommonLocal::InitSIMD( void ) {
	idSIMD::InitProcessor( "doom", com_forceGenericSIMD.GetBool() );
	com_forceGenericSIMD.ClearModified();
}

/*
=================
idCommonLocal::Frame
=================
*/
void idCommonLocal::Frame( void ) {
	D3P_ScopedCPUSample(Common_Frame);
	try {
		CrashReport_Frame();	// Code Modification - Crash Reports
		CrashReport_Phase( "events and commands" );	// Code Modification - Crash Reports

		// DG: update tic number here for ticNumAtStart (used below to decide whether to sleep before next frame)
		Com_UpdateTicNumber();
		int ticNumAtStart = com_ticNumber;

		// pump all the events
		Sys_GenerateEvents();

		// write config file if anything changed
		WriteConfiguration();
		SafeFile_Frame();	// Code Modification - Safe Files

		// Code Modification - Job System: Apply com_jobs / com_jobThreads changes between frames,
		// when no job list can be running, and roll the per-frame statistics.
		jobSystem->BeginFrame();
		// End of Code Modification - Job System

		// Code Modification - Engine Core: reset this frame's memory arena, report memory budget overruns,
		// apply com_simdSoA changes. Must run while no job list is running, like jobSystem->BeginFrame().
		EngineCore_BeginFrame();
		// End of Code Modification - Engine Core

		// change SIMD implementation if required
		if ( com_forceGenericSIMD.IsModified() ) {
			InitSIMD();
		}

		if ( com_enableDebuggerServer.IsModified() ) {
			if ( com_enableDebuggerServer.GetBool() ) {
				DebuggerServerInit();
			} else {
				DebuggerServerShutdown();
			}
		}

		eventLoop->RunEventLoop();

		// Code Modification - DarkRadiant Link: here, because console commands of the player run at this point too
		Automation_Frame();
		// Code Modification - Effect Preview: the pictures were drawn right there, and there is no game to run
		if ( EffectPreview_Active() ) {
			EffectPreview_Frame( Automation_IsConnected() );
			Com_UpdateFrameTime();
			com_frameNumber++;
			idLib::frameNumber = com_frameNumber;
			Sys_Sleep( 1 );
			return;
		}
		// End of Code Modification - Effect Preview
		Benchmark_Frame();	// Code Modification - Benchmark
		Voice_Frame();	// Code Modification - Voice Controls
		SlowLog_Frame();	// Code Modification - Slow Frame Log
		// End of Code Modification - DarkRadiant Link

		// Code Modification - Render Thread: with the render thread, the previous frame's ImGui draw data is
		// rendered by the back end while the game tics run (inside session->Frame()), so the new ImGui frame
		// starts after them, see below. Without it this is the original place.
		const bool renderThreadFrame = EngineCore_RenderThreadActive();
		if ( !renderThreadFrame ) {
		// End of Code Modification - Render Thread
		// DG: prepare new ImGui frame - I guess this is a good place, as all new events should be available?
		D3::ImGuiHooks::NewFrame();
		// Code Modification - Render Thread
		}
		// End of Code Modification - Render Thread

		Com_UpdateFrameTime(); // DG: put updating com_frameTime into a function

		idAsyncNetwork::RunFrame();

		if ( idAsyncNetwork::IsActive() ) {
			if ( idAsyncNetwork::serverDedicated.GetInteger() != 1 ) {
				// Code Modification - Render Thread: no overlap window here, the ImGui frame starts once the
				// previous back end is done
				if ( renderThreadFrame ) {
					EngineCore_SyncRenderThread();
					EngineCore_FlushPrints();
					D3::ImGuiHooks::NewFrame();
				}
				// End of Code Modification - Render Thread
				session->GuiFrameEvents();
				session->UpdateScreen( false );
			}
		} else {
			session->Frame();

			// Code Modification - Render Thread: the game tics are done and the back end is idle again
			// (session->Frame() closed the overlap window), now the ImGui frame can start
			EngineCore_SyncRenderThread();
			EngineCore_FlushPrints();
			if ( renderThreadFrame ) {
				D3::ImGuiHooks::NewFrame();
			}
			// End of Code Modification - Render Thread

			// normal, in-sequence screen update
			session->UpdateScreen( false );
		}

		// report timing information
		if ( com_speeds.GetBool() ) {
			static int	lastTime;
			int		nowTime = Sys_Milliseconds();
			int		com_frameMsec = nowTime - lastTime;
			lastTime = nowTime;
			Printf( "frame:%i all:%3i gfr:%3i rf:%3i bk:%3i\n", com_frameNumber, com_frameMsec, time_gameFrame, time_frontend, time_backend );
			time_gameFrame = 0;
			time_gameDraw = 0;
		}

		com_frameNumber++;

		// set idLib frame number for frame based memory dumps
		idLib::frameNumber = com_frameNumber;

		{
			CrashReport_Phase( "waiting for the next frame" );	// Code Modification - Crash Reports
			Com_DelayFrame();	// Code Modification - Late Look: before the tics are timed below
			const double limitStart = Sys_MillisecondsPrecise();	// Code Modification - Slow Frame Log
			// Code Modification - Uncapped Frame Rate: the next frame starts at once, whether or not a tic is due
			if ( Com_UncappedFrames() ) {
				Com_LimitFrameRate();
			} else
			// End of Code Modification - Uncapped Frame Rate
			if ( com_timescale.GetFloat() == 1.0f && GLimp_GetSwapInterval() != 0
				&& fabsf(60.0f - GLimp_GetDisplayRefresh()) < 1.0f ) {
				// if we're using vsync and the display is running at about 60Hz, start next tic
				// immediately so our internal tic time and vsync don't drift apart
				// Code Modification - Game Steps: all tics of the frame are due now, not only the next one. Waiting for the others
				// would start every frame late.
				double now = Sys_MillisecondsPrecise() - ( Com_GameTics( 1 ) - 1 ) * com_preciseFrameLengthMS;
				// End of Code Modification - Game Steps
				if ( nextTicTime > now ) {
					nextTicTime = now;
				} // else a new tic is started anyway (which often means that this frame was too long)
			}
			else if ( com_ticNumber == ticNumAtStart ) {
				Com_WaitForNextTicStart();
			}
			// else the com_ticNumber has already been updated and it's past time to start the next frame
			FrameTimes_Add( FRAMETIME_LIMIT, Sys_MillisecondsPrecise() - limitStart );	// Code Modification - Slow Frame Log
		}

		D3P_FRAMEMARK // tell profiler (tracy) that this is the end of a frame
	}

	catch( idException & ) {
		return;			// an ERP_DROP was thrown
	}
}

/*
=================
idCommonLocal::GUIFrame
=================
*/
void idCommonLocal::GUIFrame( bool execCmd, bool network ) {
	Sys_GenerateEvents();
	eventLoop->RunEventLoop( execCmd );	// and execute any commands
	Com_UpdateFrameTime(); // DG: put updating com_frameTime into a function
	if ( network ) {
		idAsyncNetwork::RunFrame();
	}
	session->Frame();
	session->UpdateScreen( false );
}

/*
=================
idCommonLocal::Async

Called 60 times per second (by AsyncThread), updates audio.

We are not using thread safe libraries, so any functionality put here must
be VERY VERY careful about what it calls.
=================
*/
void idCommonLocal::Async( void ) {
	// main thread code can prevent this from happening while modifying
	// critical data structures

	Sys_EnterCriticalSection();

	int now = Sys_Milliseconds();

	switch ( com_asyncSound.GetInteger() ) {
		case 1:
		case 3:
			// DG: these are now used for the new default behavior of "update every async tic (every 16ms)"
			soundSystem->AsyncUpdateWrite( now );
			break;
		case 2:
			// DG: use 2 for the old "update only 10x/second" behavior in case anyone likes that..
			soundSystem->AsyncUpdate( now );
			break;
	}

	// Note: com_ticNumber is now updated in the main thread.

	Sys_LeaveCriticalSection();
}

/*
=================
idCommonLocal::LoadGameDLLbyName

Helper for LoadGameDLL() to make it less painful to try different dll names.
=================
*/
void idCommonLocal::LoadGameDLLbyName( const char *dll, idStr& s ) {
	// try fs_dllpath first, if set
	const char* dllpath = cvarSystem->GetCVarString("fs_gameDllPath");
	if (dllpath != NULL && dllpath[0] != '\0') {
		s = dllpath;
		s.AppendPath(dll);
		gameDLL = sys->DLL_Load(s);
	}

	#if defined(__AROS__)
	if (!gameDLL) {
		s.CapLength(0);
		// check in the launch (mod) directory first on AROS
		if (Sys_GetPath(PATH_LAUNCH, s)) {
			s.AppendPath(dll);
			gameDLL = sys->DLL_Load(s);
			if (gameDLL)
				return;
		}
	}
	#endif

	// try next to the binary second (build tree)
	if (!gameDLL && Sys_GetPath(PATH_EXE, s)) {
		// "s = " seems superfluous, but works around g++ 4.7 bug else StripFilename()
		// (and possibly even CapLength()) seems to be "optimized" away and the string contains garbage
		s = s.StripFilename();
		s.AppendPath(dll);
		gameDLL = sys->DLL_Load(s);
	}

	#if defined(_WIN32)
		// then the lib/ dir relative to the binary on windows
		if (!gameDLL && Sys_GetPath(PATH_EXE, s)) {
			s.StripFilename();
			s.AppendPath("lib");
			s.AppendPath(dll);
			gameDLL = sys->DLL_Load(s);
		}
	#elif defined(MACOS_X)
		// then the binary dir in the bundle on osx
		if (!gameDLL && Sys_GetPath(PATH_EXE, s)) {
			s.StripFilename();
			s.AppendPath(dll);
			gameDLL = sys->DLL_Load(s);
		}

		// if not found in the bundle's directory, try in the bundle itself
		if (!gameDLL && Sys_GetPath(PATH_EXE, s)) {
			s.AppendPath("Contents/MacOS/base");
			s.AppendPath(dll);
			gameDLL = sys->DLL_Load(s);
		}
	#elif !defined(__AROS__)
		// then the install folder on *nix
		if (!gameDLL) {
			s = BUILD_LIBDIR;
			s.AppendPath(dll);
			gameDLL = sys->DLL_Load(s);
		}
	#endif
}

/*
=================
idCommonLocal::LoadGameDLL
=================
*/
void idCommonLocal::LoadGameDLL( void ) {
#ifdef __DOOM_DLL__
	const char		*fs_game;
	char			dll[MAX_OSPATH];
	idStr			s;

	gameImport_t	gameImport;
	gameExport_t	gameExport;
	GetGameAPI_t	GetGameAPI;

	fs_game = cvarSystem->GetCVarString("fs_game");
	if (!fs_game || !fs_game[0])
		fs_game = BASE_GAMEDIR;

	// Code Modification - Game Profiles: Other games name their library after the game, not the base folder
	// (Prey's base folder is "base" too, and its library must not be confused with Doom 3's).
	const gameProfileInfo_t &profileInfo = Com_GameProfileInfo();
	const char *baseGameLib = profileInfo.gameLibName;
	if ( !Com_IsDoom3Profile() && ( !fs_game[0] || !idStr::Icmp( fs_game, BASE_GAMEDIR ) || !idStr::Icmp( fs_game, profileInfo.baseGameDir ) ) ) {
		fs_game = baseGameLib;
	}
	// End of Code Modification - Game Profiles

	gameDLL = 0;

	sys->DLL_GetFileName(fs_game, dll, sizeof(dll));
	LoadGameDLLbyName(dll, s);

	// there was no gamelib for this mod, use default one from base game
	if (!gameDLL) {
		common->Printf( "\n" );

		const char *fs_base = cvarSystem->GetCVarString("fs_game_base");
		if (fs_base && fs_base[0]) {
			common->Warning( "couldn't load mod-specific %s, defaulting to library of fs_game_base (%s)!\n", dll, fs_base);
			sys->DLL_GetFileName(fs_base, dll, sizeof(dll));
			LoadGameDLLbyName(dll, s);
			if ( !gameDLL ) {
				common->Warning( "couldn't load fs_game_base lib %s either, defaulting to base game's library!\n", dll);
			}
		} else {
			common->Warning( "couldn't load mod-specific %s, defaulting to base game's library!\n", dll );
		}

		if ( !gameDLL ) {
			sys->DLL_GetFileName(baseGameLib, dll, sizeof(dll)); // Code Modification - Game Profiles: was BASE_GAMEDIR
			LoadGameDLLbyName(dll, s);
		}
	}

	if ( !gameDLL ) {
		common->FatalError( "couldn't load game dynamic library '%s'", dll );
		return;
	}

	common->Printf("loaded game library '%s'.\n", s.c_str());

	GetGameAPI = (GetGameAPI_t) Sys_DLL_GetProcAddress( gameDLL, "GetGameAPI" );
	if ( !GetGameAPI ) {
		Sys_DLL_Unload( gameDLL );
		gameDLL = 0;
		common->FatalError( "couldn't find game DLL API" );
		return;
	}

	gameImport.version					= GAME_API_VERSION;
	gameImport.sys						= ::sys;
	gameImport.common					= ::common;
	gameImport.cmdSystem				= ::cmdSystem;
	gameImport.cvarSystem				= ::cvarSystem;
	gameImport.fileSystem				= ::fileSystem;
	gameImport.networkSystem			= ::networkSystem;
	gameImport.renderSystem				= ::renderSystem;
	gameImport.soundSystem				= ::soundSystem;
	gameImport.renderModelManager		= ::renderModelManager;
	gameImport.uiManager				= ::uiManager;
	gameImport.declManager				= ::declManager;
	gameImport.AASFileManager			= ::AASFileManager;
	gameImport.collisionModelManager	= ::collisionModelManager;
	gameImport.jobSystem				= ::jobSystem; // Code Modification - Job System

	// Code Modification - Game Profiles: Refuse a library made for another game before it runs any code
	// against data it doesn't understand, and hand out the extension lookup.
	{
		GetGameProfile_t GetGameProfile = (GetGameProfile_t) Sys_DLL_GetProcAddress( gameDLL, "GetGameProfile" );
		const int libProfile = GetGameProfile ? GetGameProfile() : GAMEPROFILE_DOOM3;
		if ( libProfile != Com_GameProfile() ) {
			Sys_DLL_Unload( gameDLL );
			gameDLL = 0;
			common->FatalError( "game library '%s' is for %s, but the engine runs %s (com_gameProfile)", s.c_str(),
				Com_GameProfileInfoFor( (gameProfile_t)libProfile ).title, Com_GameProfileInfo().title );
			return;
		}
	}
	static gameImportEx_t gameImportEx;
	static gameRateService_t gameRateService;	// Code Modification - Game Steps
	gameRateService.SetGameHz			= Com_SetGameHz;	// Code Modification - Game Steps
	Com_RegisterEngineExtension( GAME_RATE_EXTENSION, GAME_RATE_VERSION, &gameRateService );
	gameImportEx.version				= GAME_IMPORT_EX_VERSION;
	gameImportEx.structSize				= sizeof( gameImportEx );
	gameImportEx.gameProfile			= Com_GameProfile();
	gameImportEx.GetEngineExtension		= Com_GetEngineExtension;
	gameImport.importEx					= &gameImportEx;
	// End of Code Modification - Game Profiles

	gameExport							= *GetGameAPI( &gameImport);

	if ( gameExport.version != GAME_API_VERSION ) {
		Sys_DLL_Unload( gameDLL );
		gameDLL = 0;
		common->FatalError( "wrong game DLL API version" );
		return;
	}

	game								= gameExport.game;
	gameEdit							= gameExport.gameEdit;

#endif

	// initialize the game object
	if ( game != NULL ) {
		game->Init();
	}
}

/*
=================
idCommonLocal::UnloadGameDLL
=================
*/
void idCommonLocal::UnloadGameDLL( void ) {

	// shut down the game object
	if ( game != NULL ) {
		game->Shutdown();
	}

#ifdef __DOOM_DLL__

	if ( gameDLL ) {
		Sys_DLL_Unload( gameDLL );
		gameDLL = 0;
	}
	game = NULL;
	gameEdit = NULL;

#endif

	com_debuggerSupported = false; // HvG: Reset debugger availability.
	gameCallbacks.Reset(); // DG: these callbacks are invalid now because DLL has been unloaded
}

/*
=================
idCommonLocal::IsInitialized
=================
*/
bool idCommonLocal::IsInitialized( void ) const {
	return com_fullyInitialized;
}

/*
=================
idCommonLocal::SetMachineSpec
=================
*/
void idCommonLocal::SetMachineSpec( void ) {
	int sysRam = Sys_GetSystemRam();

	Printf( "Detected\n\t%i MB of System memory\n\n", sysRam );

	if ( sysRam >= 1024 ) {
		Printf( "This system qualifies for Ultra quality!\n" );
		com_machineSpec.SetInteger( 3 );
	} else if ( sysRam >= 512 ) {
		Printf( "This system qualifies for High quality!\n" );
		com_machineSpec.SetInteger( 2 );
	} else if ( sysRam >= 384 ) {
		Printf( "This system qualifies for Medium quality.\n" );
		com_machineSpec.SetInteger( 1 );
	} else {
		Printf( "This system qualifies for Low quality.\n" );
		com_machineSpec.SetInteger( 0 );
	}
}


int idCommonLocal::AsyncThread(void* arg)
{
	idCommonLocal* self = (idCommonLocal*)arg;

	double nextTicTargetMsec = Sys_MillisecondsPrecise();
	CrashReport_InitThread( "sound" );	// Code Modification - Crash Reports

	while ( self->runAsyncThread ) {
		D3P_ScopedCPUSample(Async_Frame);
		self->Async();

		// TODO: Should this be synchronized with the main thread somehow?
		//       Might make sense to run this when game tics are done, while main thread is rendering?
		//       For now I'll assume that just doing this 60 times per second works well enough...
		nextTicTargetMsec += 1000.0 / 60.0;	// Code Modification - Game Steps: the sound doesn't need the steps of the game
		Sys_SleepUntilPrecise( nextTicTargetMsec );
	}
	return 0;
}

#ifdef _WIN32
#include "../sys/win32/win_local.h" // for Conbuf_AppendText()
#endif // _WIN32

static bool checkForHelp(int argc, char **argv)
{
	const char* helpArgs[] = { "--help", "-h", "-help", "-?", "/?" };
	const int numHelpArgs = sizeof(helpArgs)/sizeof(helpArgs[0]);

	for (int i=0; i<argc; ++i)
	{
		const char* arg = argv[i];
		for (int h=0; h<numHelpArgs; ++h)
		{
			if (idStr::Icmp(arg, helpArgs[h]) == 0)
			{
#ifdef _WIN32
				// write it to the Windows-only console window
				#define WriteString(s) Conbuf_AppendText(s)
#else // not windows
				// write it to stdout
				#define WriteString(s) fputs(s, stdout);
#endif // _WIN32
				WriteString(ENGINE_VERSION " - http://dhewm3.org\n");
				WriteString("Commandline arguments:\n");
				WriteString("-h or --help: Show this help\n");
				WriteString("+<command> [command arguments]\n");
				WriteString("  executes a command (with optional arguments)\n");

				WriteString("\nSome interesting commands:\n");
				WriteString("+map <map>\n");
				WriteString("  directly loads the given level, e.g. +map game/hell1\n");
				WriteString("+exec <config>\n");
				WriteString("  execute the given config (mainly relevant for dedicated servers)\n");
				WriteString("+disconnect\n");
				WriteString("  starts the game, goes directly into main menu without showing\n  logo video\n");
				WriteString("+connect <host>[:port]\n");
				WriteString("  directly connect to multiplayer server at given host/port\n");
				WriteString("  e.g. +connect d3.example.com\n");
				WriteString("  e.g. +connect d3.example.com:27667\n");
				WriteString("  e.g. +connect 192.168.0.42:27666\n");
				WriteString("+set <cvarname> <value>\n");
				WriteString("  Set the given cvar to the given value, e.g. +set r_fullscreen 0\n");
				WriteString("+seta <cvarname> <value>\n");
				WriteString("  like +set, but also makes sure the changed cvar is saved (\"archived\")\n  in a cfg\n");

				WriteString("\nSome interesting cvars:\n");
				WriteString("+set fs_basepath <gamedata path>\n");
				WriteString("  set path to your Doom3 game data (the directory base/ is in)\n");
				WriteString("+set fs_game <modname>\n");
				WriteString("  start the given addon/mod, e.g. +set fs_game d3xp\n");
				WriteString("+set fs_game_base <base-modname>\n");
				WriteString("  some mods are based on other mods, usually d3xp.\n");
				WriteString("  This specifies the base mod e.g. +set fs_game d3le +set fs_game_base d3xp\n");
				WriteString("+set fs_gameDllPath <additional game lib path>");
				WriteString("  sets a path to look for game/mod libs (.dll/.so/.dylib) in.");
				WriteString("  It's searched before all the other default paths (like next to the executable");
				WriteString("  Especially useful when developing/testing/debugging a mod DLL");
#ifndef ID_DEDICATED
				// Code Modification - Game Launcher
				WriteString("+set com_launcher <0, 1 or 2>\n");
				WriteString("  startup game/mod launcher: 0 never show it, 1 show it (default), 2 always show it\n");
				WriteString("+set fs_addons <path;path;...>\n");
				WriteString("  mod folders or .pk4 files (absolute paths) to load on top of fs_game\n");
				// End of Code Modification - Game Launcher
				WriteString("+set r_fullscreen <0 or 1>\n");
				WriteString("  start game in windowed (0) or fullscreen (1) mode\n");
				WriteString("+set r_mode <modenumber>\n");
				WriteString("  start game in resolution belonging to <modenumber>,\n");
				WriteString("  use -1 for custom resolutions:\n");
				WriteString("+set r_customWidth  <size in pixels>\n");
				WriteString("+set r_customHeight <size in pixels>\n");
				WriteString("  if r_mode is set to -1, these cvars allow you to specify the\n");
				WriteString("  width/height of your custom resolution\n");
#endif // !ID_DEDICATED
				WriteString("\nSee https://modwiki.dhewm3.org/CVars_%28Doom_3%29 for more cvars\n");
				WriteString("See https://modwiki.dhewm3.org/Commands_%28Doom_3%29 for more commands\n");

				#undef WriteString

				return true;
			}
		}
	}
	return false;
}

#ifdef UINTPTR_MAX // DG: make sure D3_SIZEOFPTR is consistent with reality

#if D3_SIZEOFPTR == 4
  #if UINTPTR_MAX != 0xFFFFFFFFUL
    #error "CMake assumes that we're building for a 32bit architecture, but UINTPTR_MAX doesn't match!"
  #endif
#elif D3_SIZEOFPTR == 8
  #if UINTPTR_MAX != 18446744073709551615ULL
    #error "CMake assumes that we're building for a 64bit architecture, but UINTPTR_MAX doesn't match!"
  #endif
#else
  // Hello future person with a 128bit(?) CPU, I hope the future doesn't suck too much and that you don't still use CMake.
  // Also, please adapt this check and send a pull request (or whatever way we have to send patches in the future)
  #error "D3_SIZEOFPTR should really be 4 (for 32bit targets) or 8 (for 64bit targets), what kind of machine is this?!"
#endif

#endif // UINTPTR_MAX defined

/*
=================
idCommonLocal::Init
=================
*/
void idCommonLocal::Init( int argc, char **argv ) {

	// in case UINTPTR_MAX isn't defined (or wrong), do a runtime check at startup
	if ( D3_SIZEOFPTR != sizeof(void*) ) {
		Sys_Error( "Something went wrong in your build: CMake assumed that sizeof(void*) == %d but in reality it's %d!\n",
		           (int)D3_SIZEOFPTR, (int)sizeof(void*) );
	}

	if(checkForHelp(argc, argv))
	{
		// game has been started with --help (or similar), usage message has been shown => quit
#ifdef _WIN32
		// this enforces that the console window is shown until the user closes it
		// => checkForHelp() writes to the console window on Windows
		Sys_Error(".");
#endif // _WIN32
		exit(1);
	}

#ifdef ID_DEDICATED
	// we want to use the SDL event queue for dedicated servers. That
	// requires video to be initialized, so we just use the dummy
	// driver for headless boxen
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
#elif SDL_VERSION_ATLEAST(2, 0, 0)
	SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
#else
	char dummy[] = "SDL_VIDEODRIVER=dummy\0";
	SDL_putenv(dummy);
#endif
#endif

#if SDL_VERSION_ATLEAST(3, 0, 0)
	if ( ! SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD) )
	{
		if ( SDL_Init(SDL_INIT_VIDEO) ) { // retry without joystick/gamepad if it failed
			Sys_Printf( "WARNING: Couldn't get SDL gamepad support! Gamepads won't work!\n" );
		} else
#elif SDL_VERSION_ATLEAST(2, 0, 0)
	if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0)
	{
		if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO) == 0) { // retry without joystick/gamecontroller if it failed
			Sys_Printf( "WARNING: Couldn't get SDL gamecontroller support! Gamepads won't work!\n" );
		} else
#else // SDL1.2
	if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO) != 0) // no gamecontroller support in SDL1
	{
#endif
		{
			Sys_Error("Error while initializing SDL: %s", SDL_GetError());
		}
	}

	Sys_InitThreads();

#if SDL_VERSION_ATLEAST(2, 0, 0)
	/* Force the window to minimize when focus is lost. This was the
	 * default behavior until SDL 2.0.12 and changed with 2.0.14.
	 * The windows staying maximized has some odd implications for
	 * window ordering under Windows and some X11 window managers
	 * like kwin. See:
	 *  * https://github.com/libsdl-org/SDL/issues/4039
	 *  * https://github.com/libsdl-org/SDL/issues/3656 */
	SDL_SetHint( SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "1" );
  #ifdef SDL_HINT_ENABLE_SCREEN_KEYBOARD
	SDL_SetHint( SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0" );
  #else
	// fallback for older SDL2 versions, maybe at least the runtime version is new enough
	// for this hint if the compile time SDL2 version wasn't (and if not this won't hurt)
	if (SDL_getenv("SDL_ENABLE_SCREEN_KEYBOARD") == NULL) {
		SDL_setenv("SDL_ENABLE_SCREEN_KEYBOARD", "0", 0);
	}
  #endif
#endif

	try {

		// set interface pointers used by idLib
		idLib::sys			= sys;
		idLib::common		= common;
		idLib::cvarSystem	= cvarSystem;
		idLib::fileSystem	= fileSystem;

		// initialize idLib
		idLib::Init();

		// clear warning buffer
		ClearWarnings( GAME_NAME " initialization" );

		// parse command line options
		ParseCommandLine( argc, argv );

		// init console command system
		cmdSystem->Init();

		// init CVar system
		cvarSystem->Init();

		// start file logging right away, before early console or whatever
		StartupVariable( "win_outputDebugString", false );

		// register all static CVars
		idCVar::RegisterStaticVars();

		// print engine version
#if SDL_VERSION_ATLEAST(3, 0, 0)
		int sdlv = SDL_GetVersion();
		int sdlvmaj = SDL_VERSIONNUM_MAJOR(sdlv);
		int sdlvmin = SDL_VERSIONNUM_MINOR(sdlv);
		int sdlvmicro = SDL_VERSIONNUM_MICRO(sdlv);
		Printf( "%s using SDL v%d.%d.%d\n", version.string, sdlvmaj, sdlvmin, sdlvmicro );
#else
  #if SDL_VERSION_ATLEAST(2, 0, 0)
		SDL_version sdlv;
		SDL_GetVersion(&sdlv);
  #else
		SDL_version sdlv = *SDL_Linked_Version();
  #endif
		Printf( "%s using SDL v%u.%u.%u\n",
				version.string, sdlv.major, sdlv.minor, sdlv.patch );
#endif

#if SDL_VERSION_ATLEAST(2, 0, 0)
		Printf( "SDL video driver: %s\n", SDL_GetCurrentVideoDriver() );
#endif

		// initialize key input/binding, done early so bind command exists
		idKeyInput::Init();

		// init the console so we can take prints
		console->Init();

		// get architecture info
		Sys_Init();

		// initialize networking
		Sys_InitNetworking();

		// override cvars from command line
		StartupVariable( NULL, false );

		// set fpu double extended precision
		Sys_FPU_SetPrecision();

		// initialize processor specific SIMD implementation
		InitSIMD();

		// init commands
		InitCommands();

		// Code Modification - Job System: Create the job system's sync primitives early so every subsystem
		// can use it. Worker threads are only started in the first BeginFrame(), after the configs set com_jobs.
		jobSystem->Init();
		// End of Code Modification - Job System

		// Code Modification - Engine Core: memory system (tags, frame arenas, pools) and the SoA math kernels
		EngineCore_Init();
		// End of Code Modification - Engine Core

#ifdef ID_WRITE_VERSION
		config_compressor = idCompressor::AllocArithmetic();
#endif

		// Code Modification - Game Launcher: Let the player pick the game and mods before the file system
		// is set up from fs_basepath/fs_game. Runs only once, reloadEngine goes straight to InitGame().
		if ( !Com_RunStartupLauncher( CommandLineSelectsGame() ) ) {
			Sys_Quit();
		}
		// End of Code Modification - Game Launcher

		// game specific initialization
		InitGame();

		CrashReport_Init();	// Code Modification - Crash Reports: after the configs set its cvars

		// don't add startup commands if no CD key is present
#if ID_ENFORCE_KEY
		if ( !session->CDKeysAreValid( false ) || !AddStartupCommands() ) {
#else
		if ( !AddStartupCommands() ) {
#endif
			// Code Modification - Studio Editor: the launcher's Editor button opens Studio instead of the main menu
			if ( Com_LauncherStartsStudio() ) {
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "studio\n" );
			} else
			// End of Code Modification - Studio Editor
			if ( !EffectPreview_Active() )	// Code Modification - Effect Preview
			// if the user didn't give any commands, run default action
			session->StartMenu( true );
		}

		// print all warnings queued during initialization
		PrintWarnings();

#ifdef	ID_DEDICATED
		Printf( "\nType 'help' for dedicated server info.\n\n" );
#endif

		// remove any prints from the notify lines
		console->ClearNotifyLines();

		ClearCommandLine();

		// load the persistent console history
		console->LoadHistory();

		com_fullyInitialized = true;
	}

	catch( idException & ) {
		Sys_Error( "Error during initialization" );
	}

	runAsyncThread = true;
	Sys_CreateThread( AsyncThread, this, asyncThread, "AsyncThread" );
}


/*
=================
idCommonLocal::Shutdown
=================
*/
void idCommonLocal::Shutdown( void ) {
	CrashReport_Phase( "shutting down" );	// Code Modification - Crash Reports
	if ( asyncThread.threadHandle != NULL ) {
		runAsyncThread = false;
		Sys_DestroyThread( asyncThread );
		memset( &asyncThread, 0, sizeof(asyncThread) );
	}

	Automation_Shutdown(); // Code Modification - DarkRadiant Link

	idAsyncNetwork::server.Kill();
	idAsyncNetwork::client.Shutdown();

	// save persistent console history
	if ( !EffectPreview_Active() )	// Code Modification - Effect Preview: the player's history stays
	console->SaveHistory();

	// game specific shut down
	ShutdownGame( false );

	// Code Modification - Jolt Physics: the game is gone, so are its bodies; stop Jolt's worker threads.
#ifdef D3_JOLT
	Physics_ShutdownService();
#endif
	// End of Code Modification - Jolt Physics

	// Code Modification - Job System: Join the worker threads once nothing (game, renderer) can submit jobs anymore.
	jobSystem->Shutdown();
	// End of Code Modification - Job System

	// Code Modification - Engine Core: after the workers are gone nothing can use frame memory or the pools
	EngineCore_Shutdown();
	// End of Code Modification - Engine Core

	// shut down non-portable system services
	Sys_Shutdown();

	// shut down the console
	console->Shutdown();

	// shut down the key system
	idKeyInput::Shutdown();

	// shut down the cvar system
	cvarSystem->Shutdown();

	// shut down the console command system
	cmdSystem->Shutdown();

#ifdef ID_WRITE_VERSION
	delete config_compressor;
	config_compressor = NULL;
#endif

	// free any buffered warning messages
	ClearWarnings( GAME_NAME " shutdown" );
	warningCaption.Clear();
	errorList.Clear();

	// free language dictionary
	languageDict.Clear();

	// enable leak test
	Mem_EnableLeakTest( "doom" );

	// shutdown idLib
	idLib::ShutDown();

	Sys_ShutdownThreads();

	SDL_Quit();
}

/*
=================
idCommonLocal::InitGame
=================
*/
void idCommonLocal::InitGame( void ) {
	// initialize the file system
	// Code Modification - Game Profiles: The profile picks the base folder, so it is fixed before the file system starts.
	Com_LatchGameProfile();

	fileSystem->Init();

	// initialize the declaration manager
	declManager->Init();

	// force r_fullscreen 0 if running a tool
	CheckToolMode();

	idFile *file = fileSystem->OpenExplicitFileRead( fileSystem->RelativePathToOSPath( CONFIG_SPEC, "fs_configpath" ) );
	bool sysDetect = ( file == NULL );
	if ( file ) {
		fileSystem->CloseFile( file );
	} else if ( !EffectPreview_Active() ) {	// Code Modification - Effect Preview: the game's own first start looks for it too
		file = fileSystem->OpenFileWrite( CONFIG_SPEC, "fs_configpath" );
		fileSystem->CloseFile( file );
	}

	idCmdArgs args;
	if ( sysDetect ) {
		SetMachineSpec();
		Com_ExecMachineSpec_f( args );
	}

	// initialize the renderSystem data structures, but don't start OpenGL yet
	renderSystem->Init();

	// initialize string database right off so we can use it for loading messages
	InitLanguageDict();

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04344" ) );

	// load the font, etc
	console->LoadGraphics();

	// init journalling, etc
	eventLoop->Init();

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04345" ) );

	// exec the startup scripts
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "exec editor.cfg\n" );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "exec default.cfg\n" );

	const idStr settings = SettingsBackup_FileToLoad();	// Code Modification - Safe Files

	// Code Modification - Graphics Presets: Only somebody who has no settings yet gets those that fit the card, below.
	const bool noSettings = sysDetect && fileSystem->ReadFile( settings, NULL ) <= 0;
	// End of Code Modification - Graphics Presets

	// skip the config file if "safe" is on the command line
	if ( !SafeMode() ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "exec \"%s\"\n", settings.c_str() ) );	// Code Modification - Safe Files
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "exec autoexec.cfg\n" );

	// reload the language dictionary now that we've loaded config files
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "reloadLanguage\n" );

	// run cfg execution
	cmdSystem->ExecuteCommandBuffer();

	// Code Modification - Launcher Graphics: The effects picked in the launcher win over the config,
	// but the command line (re-applied below) still wins over both.
	const bool launcherGraphics = Com_ApplyLauncherGraphics();
	// End of Code Modification - Launcher Graphics

	// Code Modification - Gore Levels: Configs hold the former default, which would be 4X now, so they start at Standard
	// once. Whoever turned the gore off keeps it off. It has to come before Original Doom 3, which hides the saved value.
	const bool moveGore = com_goreVersion.GetInteger() < 1;
	if ( moveGore ) {
		if ( cvarSystem->GetCVarInteger( "g_gore" ) > 1 ) {
			cvarSystem->SetCVarInteger( "g_gore", 1 );
			common->Printf( "Gore starts at Standard now (g_gore 1), see Gore Amount in the Game options\n" );
		}
		com_goreVersion.SetInteger( 1 );
	}
	// End of Code Modification - Gore Levels

	// Code Modification - Jolt Physics: Jolt used to be off and configs hold that, so it is switched on once. Whoever turns it
	// off afterwards keeps it off.
	const bool movePhysics = com_physicsVersion.GetInteger() < 1;
	if ( movePhysics ) {
		cvarSystem->SetCVarBool( "g_physicsJolt", true );
		com_physicsVersion.SetInteger( 1 );
	}
	// End of Code Modification - Jolt Physics

	const bool newKey = Com_BindCarryKey(); // Code Modification - Carry Objects

	Com_ApplyOriginalDoom3(); // Code Modification - Original Doom 3: after the configs, before the command line

	// re-override anything from the config files with command line args
	StartupVariable( NULL, false );

	// Code Modification - Effect Preview
	if ( EffectPreview_Active() ) {
		EffectPreview_SetCvars();
	}
	// End of Code Modification - Effect Preview

	// if any archived cvars are modified after this, we will trigger a writing of the config file
	cvarSystem->ClearModifiedFlags( CVAR_ARCHIVE );

	// Code Modification - Launcher Graphics: Save the launcher's choice into the config, so it stays
	// in effect when the game is started without the launcher.
	if ( launcherGraphics ) {
		cvarSystem->SetModifiedFlags( CVAR_ARCHIVE );
	}
	// End of Code Modification - Launcher Graphics

	// Code Modification - Gore Levels: write it down, or a level picked later would be replaced at the next start
	if ( moveGore ) {
		cvarSystem->SetModifiedFlags( CVAR_ARCHIVE );
	}
	// End of Code Modification - Gore Levels

	// Code Modification - Safe Files: write what came from a backup
	if ( settings != CONFIG_FILE ) {
		cvarSystem->SetModifiedFlags( CVAR_ARCHIVE );
	}
	// End of Code Modification - Safe Files

	// Code Modification - Jolt Physics: the same for the physics
	if ( movePhysics ) {
		cvarSystem->SetModifiedFlags( CVAR_ARCHIVE );
	}
	// End of Code Modification - Jolt Physics

	// Code Modification - Carry Objects: and for the key
	if ( newKey ) {
		cvarSystem->SetModifiedFlags( CVAR_ARCHIVE );
	}
	// End of Code Modification - Carry Objects

	// init the user command input code
	usercmdGen->Init();

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04346" ) );

	// start the sound system, but don't do any hardware operations yet
	soundSystem->Init();

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04347" ) );

	// init async network
	idAsyncNetwork::Init();

#ifdef	ID_DEDICATED
	idAsyncNetwork::server.InitPort();
	cvarSystem->SetCVarBool( "s_noSound", true );
#else
	if ( idAsyncNetwork::serverDedicated.GetInteger() == 1 ) {
		idAsyncNetwork::server.InitPort();
		cvarSystem->SetCVarBool( "s_noSound", true );
	} else {
		// init OpenGL, which will open a window and connect sound and input hardware
		PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04348" ) );
		InitRenderSystem();

		// Code Modification - Graphics Presets: The card is only known now. What was picked in the launcher or
		// given on the command line counts more.
		if ( noSettings && !launcherGraphics && !com_skipRenderer.GetBool() && !EffectPreview_Active() ) {
			const int preset = GraphicsPreset_ForThisCard();
			if ( preset >= 0 ) {
				GraphicsPreset_Apply( preset, false );
				StartupVariable( NULL, false );
			}
		}
		// End of Code Modification - Graphics Presets
	}
#endif

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04349" ) );

	// initialize the user interfaces
	uiManager->Init();

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04350" ) );

	// Code Modification - Engine Modules: game-specific engine code comes up before its game library,
	// which looks up the module's services while it initializes.
	FX_Init(); // Code Modification - Quake 4 Effects: engine services come up before modules and the game look them up

	EngineModules_List();
	EngineModules_Init();
	// End of Code Modification - Engine Modules

	// load the game dll
	LoadGameDLL();

	// startup the script debugger
	if ( com_enableDebuggerServer.GetBool( ) )
		DebuggerServerInit( );

	PrintLoadingMessage( common->GetLanguageDict()->GetString( "#str_04351" ) );

	// init the session
	session->Init();

	// have to do this twice.. first one sets the correct r_mode for the renderer init
	// this time around the backend is all setup correct.. a bit fugly but do not want
	// to mess with all the gl init at this point.. an old vid card will never qualify for
	if ( sysDetect ) {
		SetMachineSpec();
		Com_ExecMachineSpec_f( args );
		cvarSystem->SetCVarInteger( "s_numberOfSpeakers", 6 );
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "s_restart\n" );
		cmdSystem->ExecuteCommandBuffer();
	}
}

/*
=================
idCommonLocal::ShutdownGame
=================
*/
void idCommonLocal::ShutdownGame( bool reloading ) {

	// Code Modification - Render Thread: it may still draw the last frame, which reads the render worlds that the session and
	// the menus free below
	R_RenderThread_Sync();
	// End of Code Modification - Render Thread
	Voice_Shutdown();	// Code Modification - Voice Controls: its thread must not outlive what it reports to

	// kill sound first
	idSoundWorld *sw = soundSystem->GetPlayingSoundWorld();
	if ( sw ) {
		sw->StopAllSounds();
	}

	// shutdown the script debugger
	if ( com_enableDebuggerServer.GetBool() )	
		DebuggerServerShutdown();

	idAsyncNetwork::client.Shutdown();

	// Code Modification - Studio Editor: free the editor's render world and models while the renderer is still up
	Studio_Shutdown();
	// End of Code Modification - Studio Editor

	EffectPreview_Shutdown(); // Code Modification - Effect Preview: same reason

	// shut down the session
	session->Shutdown();

	// shut down the user interfaces
	uiManager->Shutdown();

	// shut down the sound system
	soundSystem->Shutdown();

	// shut down async networking
	idAsyncNetwork::Shutdown();

	// shut down the user command input code
	usercmdGen->Shutdown();

	// shut down the event loop
	eventLoop->Shutdown();

	// Code Modification - Blood Fluid: its models belong to the renderer's model manager, which frees them now
	Fluid_ShutdownService();
	// End of Code Modification - Blood Fluid

	// Code Modification - Carving Thread: its unfinished meshes live in the renderer's allocators
	R_ShutdownModelCarver();
	// End of Code Modification - Carving Thread

	// shut down the renderSystem
	renderSystem->Shutdown();

	// shutdown the decl manager
	declManager->Shutdown();

	// unload the game dll
	UnloadGameDLL();

	FX_Shutdown(); // Code Modification - Quake 4 Effects
	EngineModules_Shutdown(); // Code Modification - Engine Modules

	// dump warnings to "warnings.txt"
#ifdef DEBUG
	DumpWarnings();
#endif

	// shut down the file system
	fileSystem->Shutdown( reloading );
}

// DG: below here are hacks to allow adding callbacks and exporting additional functions to the
//     Game DLL without breaking the ABI. See Common.h for longer explanation...


// returns true if setting the callback was successful, else false
// When a game DLL is unloaded the callbacks are automatically removed from the Engine
// so you usually don't have to worry about that; but you can call this with cb = NULL
// and userArg = NULL to remove a callback manually (e.g. if userArg refers to an object you deleted)
bool idCommonLocal::SetCallback(idCommon::CallbackType cbt, idCommon::FunctionPointer cb, void* userArg)
{
	switch(cbt)
	{
		case idCommon::CB_ReloadImages:
			gameCallbacks.reloadImagesCB = (idGameCallbacks::ReloadImagesCallback)cb;
			gameCallbacks.reloadImagesUserArg = userArg;
			return true;

		default:
			Warning("Called idCommon::SetCallback() with unknown CallbackType %d!\n", cbt);
			return false;
	}
}

static bool isDemo( void )
{
	return sessLocal.IsDemoVersion();
}

static bool updateDebugger( idInterpreter *interpreter, idProgram *program, int instructionPointer )
{
	if (com_editors & EDITOR_DEBUGGER) 
	{
		DebuggerServerCheckBreakpoint( interpreter, program, instructionPointer );
		return true;
	}
	return false;
}

// returns true if that function is available in this version of dhewm3
// *out_fnptr will be the function (you'll have to cast it probably)
// *out_userArg will be an argument you have to pass to the function, if appropriate (else NULL)
bool idCommonLocal::GetAdditionalFunction(idCommon::FunctionType ft, idCommon::FunctionPointer* out_fnptr, void** out_userArg)
{
	if(out_userArg != NULL)
		*out_userArg = NULL;

	if(out_fnptr == NULL)
	{
		Warning("Called idCommon::GetAdditionalFunction() with out_fnptr == NULL!\n");
		return false;
	}

	switch(ft)
	{
		case idCommon::FT_IsDemo:
			*out_fnptr = (idCommon::FunctionPointer)isDemo;
			// don't set *out_userArg, this function takes no arguments
			return true;

		case idCommon::FT_UpdateDebugger:
			*out_fnptr = (idCommon::FunctionPointer)updateDebugger;
			com_debuggerSupported = true;
			return true;

		// Code Modification - GPU Ray Queries
		case idCommon::FT_GpuRayQuery:
			*out_fnptr = (idCommon::FunctionPointer)VK_RayQuery_Submit;
			return true;

		case idCommon::FT_GpuRayQueryResult:
			*out_fnptr = (idCommon::FunctionPointer)VK_RayQuery_Result;
			return true;
		// End of Code Modification - GPU Ray Queries

		// Code Modification - Jolt Physics
		case idCommon::FT_PhysicsService:
#ifdef D3_JOLT
			*out_fnptr = (idCommon::FunctionPointer)Physics_GetService;
			return true;
#else
			*out_fnptr = NULL;
			return false;
#endif
		// End of Code Modification - Jolt Physics

		// Code Modification - Blood Fluid
		case idCommon::FT_FluidService:
			*out_fnptr = (idCommon::FunctionPointer)Fluid_GetService;
			return true;
		// End of Code Modification - Blood Fluid
		// Code Modification - Carving
		case idCommon::FT_ModelCarver:
			*out_fnptr = (idCommon::FunctionPointer)R_GetModelCarver;
			return true;
		// End of Code Modification - Carving
		// Code Modification - Blood Kinds
		case idCommon::FT_SecondFluidService:
			*out_fnptr = (idCommon::FunctionPointer)Fluid_GetSecondService;
			return true;
		// End of Code Modification - Blood Kinds

		default:
			*out_fnptr = NULL;
			Warning("Called idCommon::SetCallback() with unknown FunctionType %d!\n", ft);
			return false;
	}
}

idGameCallbacks gameCallbacks;

idGameCallbacks::idGameCallbacks()
: reloadImagesCB(NULL), reloadImagesUserArg(NULL)
{}

void idGameCallbacks::Reset()
{
	reloadImagesCB = NULL;
	reloadImagesUserArg = NULL;
}
