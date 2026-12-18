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

// Code Modification - Game Launcher
// Startup launcher: detects game installations and mods, lets the player pick
// a game plus any number of mods, then hands the choice to the file system.
// Written from scratch for this engine (no code taken from other source ports).

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/containers/List.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h" // MAX_OSPATH
#include "framework/Licensee.h"
#include "sys/sys_public.h"

#include "framework/Launcher.h"

#include <stdio.h>
#include <stdlib.h>

// The launcher only knows the canonical names of the mods that depend on RoE.
// (moved here from Session_menu.cpp so the main menu's mod list and the launcher agree)
bool Com_ModNeedsD3XP( const char *modDir ) {
	static const char* d3xpMods[] = {
		// if there are more mods that need d3xp as base (and that are supported by dhewm3), add them here
		"bloodmod_roe",
		"d3le", // The Lost Mission
		"librecoopd3xp",
		"perfected_roe",
		"sikkmodd3xp",
		// Doom 3: Phobos (they haven't released source yet, so it won't work yet, but who knows)
		"tfphobos"
	};
	if ( modDir == NULL ) {
		return false;
	}
	for ( size_t i = 0; i < sizeof( d3xpMods ) / sizeof( d3xpMods[0] ); ++i ) {
		if ( idStr::Icmp( modDir, d3xpMods[i] ) == 0 ) {
			return true;
		}
	}
	return false;
}

// Command line only: the config files are executed after the file system is up, which is
// too late for a choice that decides how the file system is set up. The persistent
// "show at startup" choice lives in launcher.cfg instead (see LoadSettings()).
static idCVar com_launcher( "com_launcher", "1", CVAR_SYSTEM | CVAR_INIT | CVAR_INTEGER,
	"startup game/mod launcher: 0 = never show it (original startup), 1 = show it unless disabled in the launcher, 2 = always show it", 0, 2 );

#if defined( IMGUI_DISABLE ) || defined( ID_DEDICATED )

bool Com_RunStartupLauncher( bool commandLineSelectsGame ) {
	// no ImGui (or no window at all): keep the original startup path
	return true;
}

#else // ImGui available

#include "sys/sys_sdl.h"
#include "sys/sys_imgui.h"
#include "renderer/qgl.h"

#include "../libs/imgui/backends/imgui_impl_opengl2.h"
#if SDL_VERSION_ATLEAST(3, 0, 0)
  #include "../libs/imgui/backends/imgui_impl_sdl3.h"
  #define ImGui_ImplSDLx_InitForOpenGL ImGui_ImplSDL3_InitForOpenGL
  #define ImGui_ImplSDLx_Shutdown ImGui_ImplSDL3_Shutdown
  #define ImGui_ImplSDLx_NewFrame ImGui_ImplSDL3_NewFrame
  #define ImGui_ImplSDLx_ProcessEvent ImGui_ImplSDL3_ProcessEvent
#else
  #include "../libs/imgui/backends/imgui_impl_sdl2.h"
  #define ImGui_ImplSDLx_InitForOpenGL ImGui_ImplSDL2_InitForOpenGL
  #define ImGui_ImplSDLx_Shutdown ImGui_ImplSDL2_Shutdown
  #define ImGui_ImplSDLx_NewFrame ImGui_ImplSDL2_NewFrame
  #define ImGui_ImplSDLx_ProcessEvent ImGui_ImplSDL2_ProcessEvent
#endif

namespace D3 { namespace ImGuiHooks {
	// sys_imgui.cpp: adds the font the dhewm3 menus use to the current ImGui context
	extern void AddDhewm3Font();
}}

namespace {

/*
===============================================================================

	Data model and detection

===============================================================================
*/

struct launcherGame_t {
	idStr	root;		// installation folder (becomes fs_basepath)
	idStr	gameDir;	// BASE_GAMEDIR or "d3xp"
	idStr	title;
};

struct launcherMod_t {
	idStr	path;		// absolute path of the mod folder or the .pk4 file
	idStr	root;		// folder the mod was found in
	idStr	dirName;	// folder name (what fs_game would be), or the pk4 file name
	idStr	title;
	bool	isPk4;
	bool	hasGameCode;	// a game library for it exists, so it must be fs_game
	bool	needsD3XP;
	bool	caseWarning;	// uppercase folder name on a case sensitive OS: the file system lowercases it
	bool	enabled;
};

struct launcherState_t {
	idList<launcherGame_t>	games;
	idList<launcherMod_t>	mods;		// enabled mods first, in load order
	idStrList				searchPaths;	// user-added folders
	bool					showAtStartup;
	int						selectedGame;
	idStr					wantedGameRoot;	// from launcher.cfg, used to restore the selection
	idStr					wantedGameDir;
	idStrList				wantedMods;
	bool					basePathFromCommandLine;
	idStr					status;
	char					newPath[ MAX_OSPATH ];
};

static void NormalizePath( idStr &path ) {
	path.BackSlashesToSlashes();
	while ( path.Length() > 1 && path[ path.Length() - 1 ] == '/' ) {
		path.CapLength( path.Length() - 1 );
	}
}

static bool SamePath( const idStr &a, const idStr &b ) {
	idStr na = a, nb = b;
	NormalizePath( na );
	NormalizePath( nb );
#ifdef _WIN32
	return na.Icmp( nb ) == 0;
#else
	return na.Cmp( nb ) == 0;
#endif
}

static idStr JoinPath( const idStr &a, const char *b ) {
	idStr ret = a;
	NormalizePath( ret );
	if ( ret.Length() && ret[ ret.Length() - 1 ] != '/' ) {
		ret += "/";
	}
	ret += b;
	return ret;
}

static bool FileExists( const idStr &path ) {
	FILE *f = fopen( path.c_str(), "rb" );
	if ( f ) {
		fclose( f );
		return true;
	}
	return false;
}

static void ListDirs( const idStr &path, idStrList &out ) {
	out.Clear();
	if ( Sys_ListFiles( path.c_str(), "/", out ) < 0 ) {
		out.Clear();
		return;
	}
	out.Remove( "." );
	out.Remove( ".." );
}

static void ListPk4s( const idStr &path, idStrList &out ) {
	out.Clear();
	if ( Sys_ListFiles( path.c_str(), ".pk4", out ) < 0 ) {
		out.Clear();
	}
}

static void AddUniquePath( idStrList &list, const idStr &path ) {
	if ( path.Length() == 0 ) {
		return;
	}
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( SamePath( list[i], path ) ) {
			return;
		}
	}
	idStr p = path;
	NormalizePath( p );
	list.Append( p );
}

// Reads the "path" entries of Steam's libraryfolders.vdf, so games installed in
// secondary Steam libraries are found too.
static void AddSteamLibraries( const idStr &steamRoot, idStrList &libraries ) {
	AddUniquePath( libraries, steamRoot );

	idStr vdf = JoinPath( steamRoot, "steamapps/libraryfolders.vdf" );
	FILE *f = fopen( vdf.c_str(), "rb" );
	if ( !f ) {
		return;
	}
	char line[ 1024 ];
	while ( fgets( line, sizeof( line ), f ) ) {
		const char *key = strstr( line, "\"path\"" );
		if ( !key ) {
			continue;
		}
		const char *start = strchr( key + 6, '"' );
		if ( !start ) {
			continue;
		}
		start++;
		idStr value;
		for ( const char *c = start; *c && *c != '"'; c++ ) {
			if ( c[0] == '\\' && c[1] == '\\' ) {
				c++; // vdf escapes backslashes
			}
			value.Append( *c );
		}
		AddUniquePath( libraries, value );
	}
	fclose( f );
}

// Default install locations of the store versions of Doom 3. Only folders that exist are scanned.
static void AddStoreInstallPaths( idStrList &roots ) {
	idStrList steamRoots;
#ifdef _WIN32
	const char *pf86 = getenv( "ProgramFiles(x86)" );
	const char *pf = getenv( "ProgramFiles" );
	if ( pf86 ) {
		steamRoots.Append( JoinPath( pf86, "Steam" ) );
		roots.Append( JoinPath( pf86, "GOG Galaxy/Games/Doom 3" ) );
		roots.Append( JoinPath( pf86, "GOG.com/Doom 3" ) );
	}
	if ( pf ) {
		steamRoots.Append( JoinPath( pf, "Steam" ) );
	}
	roots.Append( "C:/GOG Games/Doom 3" );
#elif defined( MACOS_X )
	const char *home = getenv( "HOME" );
	if ( home ) {
		steamRoots.Append( JoinPath( home, "Library/Application Support/Steam" ) );
	}
#else
	const char *home = getenv( "HOME" );
	if ( home ) {
		steamRoots.Append( JoinPath( home, ".steam/steam" ) );
		steamRoots.Append( JoinPath( home, ".local/share/Steam" ) );
		steamRoots.Append( JoinPath( home, ".var/app/com.valvesoftware.Steam/.local/share/Steam" ) );
	}
#endif
	idStrList libraries;
	for ( int i = 0; i < steamRoots.Num(); i++ ) {
		AddSteamLibraries( steamRoots[i], libraries );
	}
	for ( int i = 0; i < libraries.Num(); i++ ) {
		roots.Append( JoinPath( libraries[i], "steamapps/common/Doom 3" ) );
	}
}

// Same places LoadGameDLLbyName() looks in, so "has game code" matches what will really be loaded.
static bool GameLibraryExists( const char *modDir ) {
	char dll[ MAX_OSPATH ];
	sys->DLL_GetFileName( modDir, dll, sizeof( dll ) );

	const char *dllPath = cvarSystem->GetCVarString( "fs_gameDllPath" );
	if ( dllPath && dllPath[0] && FileExists( JoinPath( dllPath, dll ) ) ) {
		return true;
	}

	idStr exe;
	if ( Sys_GetPath( PATH_EXE, exe ) ) {
		exe.BackSlashesToSlashes();
		exe.StripFilename();
		if ( FileExists( JoinPath( exe, dll ) ) ) {
			return true;
		}
#if defined( _WIN32 )
		if ( FileExists( JoinPath( JoinPath( exe, "lib" ), dll ) ) ) {
			return true;
		}
#elif defined( MACOS_X )
		idStr bundle;
		if ( Sys_GetPath( PATH_EXE, bundle ) && FileExists( JoinPath( JoinPath( bundle, "Contents/MacOS/base" ), dll ) ) ) {
			return true;
		}
#endif
	}
#if !defined( _WIN32 ) && !defined( MACOS_X ) && !defined( __AROS__ )
	if ( FileExists( JoinPath( BUILD_LIBDIR, dll ) ) ) {
		return true;
	}
#endif
	return false;
}

static idStr ReadModTitle( const idStr &modPath, const idStr &fallback ) {
	idStr title = fallback;
	FILE *f = fopen( JoinPath( modPath, "description.txt" ).c_str(), "rb" );
	if ( f ) {
		char line[ 256 ];
		if ( fgets( line, sizeof( line ), f ) ) {
			idStr desc = line;
			desc.StripTrailingWhitespace();
			desc.StripLeading( ' ' );
			if ( desc.Length() ) {
				title = desc;
			}
		}
		fclose( f );
	}
	return title;
}

static bool IsReservedDir( const idStr &dir ) {
	return dir.Icmp( BASE_GAMEDIR ) == 0 || dir.Icmp( "d3xp" ) == 0 || dir.Icmp( "demo" ) == 0
		|| dir.Icmp( "pb" ) == 0 || dir.Icmp( "addons" ) == 0;
}

static void AddMod( launcherState_t &st, const idStr &root, const idStr &path, const idStr &dirName, bool isPk4 ) {
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( SamePath( st.mods[i].path, path ) ) {
			return;
		}
	}
	launcherMod_t mod;
	mod.root = root;
	mod.path = path;
	mod.dirName = dirName;
	mod.isPk4 = isPk4;
	mod.enabled = false;
	mod.caseWarning = false;
	if ( isPk4 ) {
		mod.title = dirName;
		mod.hasGameCode = false;
		mod.needsD3XP = false;
	} else {
		mod.title = ReadModTitle( path, dirName );
		mod.hasGameCode = GameLibraryExists( dirName );
		mod.needsD3XP = Com_ModNeedsD3XP( dirName );
#ifndef _WIN32
		// BuildOSPath() lowercases game folder names on case sensitive systems (fs_caseSensitiveOS)
		mod.caseWarning = cvarSystem->GetCVarBool( "fs_caseSensitiveOS" ) && dirName.HasUpper();
#endif
	}
	st.mods.Append( mod );
}

static void ScanRoot( launcherState_t &st, const idStr &root, bool lookForGames ) {
	idStrList dirs, pk4s;
	ListDirs( root, dirs );
	if ( dirs.Num() == 0 ) {
		return;
	}

	if ( lookForGames ) {
		bool hasDoom3 = false;
		for ( int i = 0; i < dirs.Num(); i++ ) {
			if ( dirs[i].Icmp( BASE_GAMEDIR ) == 0 && FileExists( JoinPath( JoinPath( root, dirs[i] ), "pak000.pk4" ) ) ) {
				hasDoom3 = true;
			}
		}
		if ( hasDoom3 ) {
			launcherGame_t game;
			game.root = root;
			game.gameDir = BASE_GAMEDIR;
			game.title = "Doom 3";
			bool dup = false;
			for ( int i = 0; i < st.games.Num(); i++ ) {
				dup |= SamePath( st.games[i].root, root ) && st.games[i].gameDir.Icmp( BASE_GAMEDIR ) == 0;
			}
			if ( !dup ) {
				st.games.Append( game );
			}
			for ( int i = 0; i < dirs.Num(); i++ ) {
				if ( dirs[i].Icmp( "d3xp" ) == 0 && FileExists( JoinPath( JoinPath( root, dirs[i] ), "pak000.pk4" ) ) ) {
					game.gameDir = "d3xp";
					game.title = "Doom 3: Resurrection of Evil";
					st.games.Append( game );
				}
			}
		}
	}

	// mod folders: anything (but the games themselves) that holds pk4 files
	for ( int i = 0; i < dirs.Num(); i++ ) {
		idStr dirPath = JoinPath( root, dirs[i] );
		if ( dirs[i].Icmp( "addons" ) == 0 ) {
			// drop-in folder for single pk4 mods
			ListPk4s( dirPath, pk4s );
			for ( int j = 0; j < pk4s.Num(); j++ ) {
				AddMod( st, root, JoinPath( dirPath, pk4s[j] ), pk4s[j], true );
			}
			continue;
		}
		if ( IsReservedDir( dirs[i] ) || dirs[i][0] == '.' ) {
			continue;
		}
		ListPk4s( dirPath, pk4s );
		if ( pk4s.Num() ) {
			AddMod( st, root, dirPath, dirs[i], false );
		}
	}

	// pk4 files lying directly in a user-added mod folder
	if ( !lookForGames ) {
		ListPk4s( root, pk4s );
		for ( int j = 0; j < pk4s.Num(); j++ ) {
			AddMod( st, root, JoinPath( root, pk4s[j] ), pk4s[j], true );
		}
	}
}

static idStr SettingsFile() {
	idStr path;
	if ( !Sys_GetPath( PATH_CONFIG, path ) ) {
		return idStr();
	}
	return JoinPath( path, "launcher.cfg" );
}

static void LoadSettings( launcherState_t &st ) {
	st.showAtStartup = true;
	idStr file = SettingsFile();
	FILE *f = file.Length() ? fopen( file.c_str(), "rb" ) : NULL;
	if ( !f ) {
		return;
	}
	char line[ MAX_OSPATH + 64 ];
	while ( fgets( line, sizeof( line ), f ) ) {
		idStr l = line;
		l.StripTrailingWhitespace();
		if ( l.Length() == 0 || l[0] == '/' ) {
			continue;
		}
		int space = l.Find( ' ' );
		if ( space < 0 ) {
			continue;
		}
		idStr key = l.Left( space );
		idStr value = l.Right( l.Length() - space - 1 );
		if ( key == "showAtStartup" ) {
			st.showAtStartup = atoi( value.c_str() ) != 0;
		} else if ( key == "gameDir" ) {
			st.wantedGameDir = value;
		} else if ( key == "gameRoot" ) {
			st.wantedGameRoot = value;
		} else if ( key == "mod" ) {
			st.wantedMods.Append( value );
		} else if ( key == "searchPath" ) {
			AddUniquePath( st.searchPaths, value );
		}
	}
	fclose( f );
}

static void SaveSettings( const launcherState_t &st ) {
	idStr file = SettingsFile();
	if ( file.Length() == 0 ) {
		return;
	}
	idStr dir = file;
	dir.StripFilename();
	Sys_Mkdir( dir.c_str() );
	FILE *f = fopen( file.c_str(), "wb" );
	if ( !f ) {
		common->Warning( "Launcher: couldn't write %s", file.c_str() );
		return;
	}
	fprintf( f, "// dhewm3 startup launcher settings, written by the launcher\n" );
	fprintf( f, "showAtStartup %d\n", st.showAtStartup ? 1 : 0 );
	if ( st.selectedGame >= 0 && st.selectedGame < st.games.Num() ) {
		fprintf( f, "gameRoot %s\n", st.games[ st.selectedGame ].root.c_str() );
		fprintf( f, "gameDir %s\n", st.games[ st.selectedGame ].gameDir.c_str() );
	}
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( st.mods[i].enabled ) {
			fprintf( f, "mod %s\n", st.mods[i].path.c_str() );
		}
	}
	for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
		fprintf( f, "searchPath %s\n", st.searchPaths[i].c_str() );
	}
	fclose( f );
}

// Keeps enabled mods at the top, in their load order.
static void SortMods( launcherState_t &st ) {
	idList<launcherMod_t> sorted;
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( st.mods[i].enabled == ( pass == 0 ) ) {
				sorted.Append( st.mods[i] );
			}
		}
	}
	st.mods = sorted;
}

static void Rescan( launcherState_t &st ) {
	// remember the current choice so a rescan doesn't lose it
	if ( st.selectedGame >= 0 && st.selectedGame < st.games.Num() ) {
		st.wantedGameRoot = st.games[ st.selectedGame ].root;
		st.wantedGameDir = st.games[ st.selectedGame ].gameDir;
	}
	if ( st.mods.Num() ) {
		st.wantedMods.Clear();
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( st.mods[i].enabled ) {
				st.wantedMods.Append( st.mods[i].path );
			}
		}
	}

	st.games.Clear();
	st.mods.Clear();

	idStrList gameRoots;
	idStr path;
	const char *cmdBase = cvarSystem->GetCVarString( "fs_basepath" );
	if ( st.basePathFromCommandLine ) {
		// fs_basepath was forced on the command line and the file system would re-apply it anyway
		AddUniquePath( gameRoots, cmdBase );
	} else {
		if ( Sys_GetPath( PATH_BASE, path ) ) {
			AddUniquePath( gameRoots, path );
		}
		if ( Sys_GetPath( PATH_EXE, path ) ) {
			path.BackSlashesToSlashes();
			path.StripFilename();
			AddUniquePath( gameRoots, path );
		}
		if ( Sys_GetPath( PATH_SAVE, path ) ) {
			AddUniquePath( gameRoots, path );
		}
		for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
			AddUniquePath( gameRoots, st.searchPaths[i] );
		}
		idStrList storeRoots;
		AddStoreInstallPaths( storeRoots );
		for ( int i = 0; i < storeRoots.Num(); i++ ) {
			AddUniquePath( gameRoots, storeRoots[i] );
		}
	}

	for ( int i = 0; i < gameRoots.Num(); i++ ) {
		ScanRoot( st, gameRoots[i], true );
	}

	// mods can also live in the user's save/config folders and in user-added mod folders
	idStrList modRoots;
	if ( Sys_GetPath( PATH_SAVE, path ) ) {
		AddUniquePath( modRoots, path );
	}
	if ( Sys_GetPath( PATH_CONFIG, path ) ) {
		AddUniquePath( modRoots, path );
	}
	for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
		AddUniquePath( modRoots, st.searchPaths[i] );
	}
	for ( int i = 0; i < modRoots.Num(); i++ ) {
		ScanRoot( st, modRoots[i], false );
	}

	// restore the selection
	st.selectedGame = st.games.Num() ? 0 : -1;
	for ( int i = 0; i < st.games.Num(); i++ ) {
		if ( SamePath( st.games[i].root, st.wantedGameRoot ) && st.games[i].gameDir.Icmp( st.wantedGameDir ) == 0 ) {
			st.selectedGame = i;
			break;
		}
	}
	idList<launcherMod_t> ordered;
	for ( int w = 0; w < st.wantedMods.Num(); w++ ) {
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			if ( !st.mods[i].enabled && SamePath( st.mods[i].path, st.wantedMods[w] ) ) {
				st.mods[i].enabled = true;
				ordered.Append( st.mods[i] );
			}
		}
	}
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		if ( !st.mods[i].enabled ) {
			ordered.Append( st.mods[i] );
		}
	}
	st.mods = ordered;
}

static bool SelectedIsRoE( const launcherState_t &st ) {
	return st.selectedGame >= 0 && st.games[ st.selectedGame ].gameDir.Icmp( "d3xp" ) == 0;
}

// Mods that can't run on the selected game are hidden instead of shown disabled.
static bool ModVisible( const launcherState_t &st, const launcherMod_t &mod ) {
	return !mod.needsD3XP || SelectedIsRoE( st );
}

/*
===============================================================================

	Applying the selection

===============================================================================
*/

static void ApplySelection( launcherState_t &st ) {
	const launcherGame_t &game = st.games[ st.selectedGame ];
	bool roe = SelectedIsRoE( st );

	if ( !st.basePathFromCommandLine ) {
		cvarSystem->SetCVarString( "fs_basepath", game.root );
	}

	// the (single) mod with its own game code becomes fs_game, everything else is layered via fs_addons
	const launcherMod_t *gameMod = NULL;
	idStr addons;
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		const launcherMod_t &mod = st.mods[i];
		if ( !mod.enabled || !ModVisible( st, mod ) ) {
			continue;
		}
		if ( mod.hasGameCode && gameMod == NULL ) {
			gameMod = &mod;
			continue;
		}
		if ( addons.Length() ) {
			addons += ";";
		}
		addons += mod.path;
	}

	if ( gameMod ) {
		cvarSystem->SetCVarString( "fs_game", gameMod->dirName );
		cvarSystem->SetCVarString( "fs_game_base", roe ? "d3xp" : "" );

		// fs_game is only searched for in fs_basepath, fs_savepath and fs_configpath. If the mod was found
		// somewhere else, mount its folder explicitly (below all other add-ons, so they still override it).
		idStr savePath, configPath;
		Sys_GetPath( PATH_SAVE, savePath );
		Sys_GetPath( PATH_CONFIG, configPath );
		if ( !SamePath( gameMod->root, game.root ) && !SamePath( gameMod->root, savePath ) && !SamePath( gameMod->root, configPath ) ) {
			idStr withGameMod = gameMod->path;
			if ( addons.Length() ) {
				withGameMod += ";";
				withGameMod += addons;
			}
			addons = withGameMod;
		}
	} else {
		cvarSystem->SetCVarString( "fs_game", roe ? "d3xp" : "" );
		cvarSystem->SetCVarString( "fs_game_base", "" );
	}
	cvarSystem->SetCVarString( "fs_addons", addons );

	common->Printf( "Launcher: fs_basepath \"%s\" fs_game \"%s\" fs_game_base \"%s\" fs_addons \"%s\"\n",
		cvarSystem->GetCVarString( "fs_basepath" ), cvarSystem->GetCVarString( "fs_game" ),
		cvarSystem->GetCVarString( "fs_game_base" ), cvarSystem->GetCVarString( "fs_addons" ) );
}

/*
===============================================================================

	User interface

===============================================================================
*/

enum launcherResult_t {
	LAUNCHER_RUNNING,
	LAUNCHER_PLAY,
	LAUNCHER_QUIT
};

static void AddSearchPath( launcherState_t &st, const char *path ) {
	idStr p = path;
	p.StripTrailingWhitespace();
	p.StripLeading( ' ' );
	if ( p.Length() == 0 ) {
		return;
	}
	NormalizePath( p );
	idStr ext;
	p.ExtractFileExtension( ext );
	if ( ext.Icmp( "pk4" ) == 0 ) {
		// a dropped pk4: its folder becomes a mod folder
		p.StripFilename();
	}
	idStrList probe;
	if ( Sys_ListFiles( p.c_str(), "/", probe ) < 0 ) {
		st.status = va( "Folder not found: %s", p.c_str() );
		return;
	}
	AddUniquePath( st.searchPaths, p );
	Rescan( st );
	st.status = va( "Added search folder %s", p.c_str() );
}

static launcherResult_t DrawLauncher( launcherState_t &st ) {
	launcherResult_t result = LAUNCHER_RUNNING;
	ImGuiIO &io = ImGui::GetIO();

	ImGui::SetNextWindowPos( ImVec2( 0, 0 ) );
	ImGui::SetNextWindowSize( io.DisplaySize );
	ImGui::Begin( "dhewm3 launcher", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus );

	ImGui::TextUnformatted( ENGINE_VERSION );
	ImGui::Separator();

	const float footerHeight = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetStyle().ItemSpacing.y * 2.0f;
	ImGui::BeginChild( "content", ImVec2( 0, -footerHeight ) );

	// --- games ---
	ImGui::SeparatorText( "Game" );
	if ( st.games.Num() == 0 ) {
		ImGui::TextWrapped( "No Doom 3 installation was found. Copy the game data (base/pak000.pk4 ...) next to the engine, "
			"or add the folder of an existing installation under \"Search folders\" below (you can also drag it onto this window)." );
	} else if ( ImGui::BeginTable( "games", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp ) ) {
		ImGui::TableSetupColumn( "Game", ImGuiTableColumnFlags_WidthStretch, 1.0f );
		ImGui::TableSetupColumn( "Location", ImGuiTableColumnFlags_WidthStretch, 2.0f );
		ImGui::TableHeadersRow();
		for ( int i = 0; i < st.games.Num(); i++ ) {
			ImGui::PushID( i );
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if ( ImGui::Selectable( st.games[i].title.c_str(), st.selectedGame == i, ImGuiSelectableFlags_SpanAllColumns ) ) {
				st.selectedGame = i;
			}
			if ( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
				st.selectedGame = i;
				result = LAUNCHER_PLAY;
			}
			ImGui::TableNextColumn();
			ImGui::TextDisabled( "%s", st.games[i].root.c_str() );
			if ( ImGui::IsItemHovered() ) {
				ImGui::SetTooltip( "%s", st.games[i].root.c_str() );
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// --- mods ---
	ImGui::SeparatorText( "Mods" );
	int numVisible = 0;
	for ( int i = 0; i < st.mods.Num(); i++ ) {
		numVisible += ModVisible( st, st.mods[i] ) ? 1 : 0;
	}
	if ( numVisible == 0 ) {
		ImGui::TextWrapped( "No mods found. Put mod folders next to the game's base folder, single .pk4 mods into an \"addons\" folder there, "
			"or add your mod folder under \"Search folders\"." );
	} else {
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
		ImGui::TextWrapped( "Ticked mods are loaded from top to bottom, later ones override earlier ones. "
			"Only one mod with its own game code can be active, it is always loaded first." );
		ImGui::PopStyleColor();
		int moveFrom = -1, moveTo = -1;
		if ( ImGui::BeginTable( "mods", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp ) ) {
			ImGui::TableSetupColumn( "Mod", ImGuiTableColumnFlags_WidthStretch, 2.0f );
			ImGui::TableSetupColumn( "Type", ImGuiTableColumnFlags_WidthStretch, 1.0f );
			ImGui::TableSetupColumn( "Location", ImGuiTableColumnFlags_WidthStretch, 2.5f );
			ImGui::TableSetupColumn( "Order", ImGuiTableColumnFlags_WidthFixed );
			ImGui::TableHeadersRow();
			for ( int i = 0; i < st.mods.Num(); i++ ) {
				launcherMod_t &mod = st.mods[i];
				if ( !ModVisible( st, mod ) ) {
					continue;
				}
				ImGui::PushID( i );
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				bool enabled = mod.enabled;
				if ( ImGui::Checkbox( mod.title.c_str(), &enabled ) ) {
					mod.enabled = enabled;
					if ( enabled && mod.hasGameCode ) {
						// two game libraries can't be loaded at once: the newly ticked one wins
						for ( int j = 0; j < st.mods.Num(); j++ ) {
							if ( j != i && st.mods[j].enabled && st.mods[j].hasGameCode ) {
								st.mods[j].enabled = false;
								st.status = va( "\"%s\" was unticked: it has its own game code too", st.mods[j].title.c_str() );
							}
						}
					}
					SortMods( st );
					ImGui::PopID();
					break; // the list was reordered, draw it again next frame
				}
				if ( mod.title.Icmp( mod.dirName ) != 0 && ImGui::IsItemHovered() ) {
					ImGui::SetTooltip( "%s", mod.dirName.c_str() );
				}
				ImGui::TableNextColumn();
				idStr type = mod.isPk4 ? "Single pk4" : ( mod.hasGameCode ? "Game code + assets" : "Assets" );
				if ( mod.needsD3XP ) {
					type += ", needs RoE";
				}
				ImGui::TextUnformatted( type.c_str() );
				if ( mod.caseWarning ) {
					ImGui::SameLine();
					ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.2f, 1.0f ), "(!)" );
					if ( ImGui::IsItemHovered() ) {
						idStr lower = mod.dirName;
						lower.ToLower();
						ImGui::SetTooltip( "The folder name has uppercase letters. This engine looks for mod folders in lowercase\n"
							"on this system, so rename the folder to \"%s\" for it to load.", lower.c_str() );
					}
				}
				ImGui::TableNextColumn();
				ImGui::TextDisabled( "%s", mod.path.c_str() );
				if ( ImGui::IsItemHovered() ) {
					ImGui::SetTooltip( "%s", mod.path.c_str() );
				}
				ImGui::TableNextColumn();
				if ( mod.enabled ) {
					if ( i > 0 && ImGui::ArrowButton( "up", ImGuiDir_Up ) ) {
						moveFrom = i; moveTo = i - 1;
					}
					if ( i + 1 < st.mods.Num() && st.mods[ i + 1 ].enabled ) {
						if ( i > 0 ) {
							ImGui::SameLine();
						}
						if ( ImGui::ArrowButton( "down", ImGuiDir_Down ) ) {
							moveFrom = i; moveTo = i + 1;
						}
					}
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if ( moveFrom >= 0 ) {
			launcherMod_t tmp = st.mods[ moveFrom ];
			st.mods[ moveFrom ] = st.mods[ moveTo ];
			st.mods[ moveTo ] = tmp;
		}
	}

	// --- search folders ---
	ImGui::Spacing();
	if ( ImGui::CollapsingHeader( "Search folders", st.games.Num() == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0 ) ) {
		ImGui::TextDisabled( "Folders with other Doom 3 installations or with mods. Folders can also be dragged onto this window." );
		int removeIdx = -1;
		for ( int i = 0; i < st.searchPaths.Num(); i++ ) {
			ImGui::PushID( i );
			if ( ImGui::SmallButton( "Remove" ) ) {
				removeIdx = i;
			}
			ImGui::SameLine();
			ImGui::TextUnformatted( st.searchPaths[i].c_str() );
			ImGui::PopID();
		}
		if ( removeIdx >= 0 ) {
			st.searchPaths.RemoveIndex( removeIdx );
			Rescan( st );
		}
		ImGui::SetNextItemWidth( -ImGui::CalcTextSize( "Add  Rescan" ).x - ImGui::GetStyle().ItemSpacing.x * 3 - ImGui::GetStyle().FramePadding.x * 4 );
		bool add = ImGui::InputTextWithHint( "##newpath", "Folder path", st.newPath, sizeof( st.newPath ), ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::SameLine();
		add |= ImGui::Button( "Add" );
		if ( add ) {
			AddSearchPath( st, st.newPath );
			st.newPath[0] = '\0';
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Rescan" ) ) {
			Rescan( st );
			st.status = "Rescanned all folders";
		}
	}
	ImGui::EndChild();

	// --- footer ---
	ImGui::Separator();
	if ( st.status.Length() ) {
		ImGui::TextUnformatted( st.status.c_str() );
	} else if ( st.selectedGame >= 0 ) {
		int numMods = 0;
		for ( int i = 0; i < st.mods.Num(); i++ ) {
			numMods += ( st.mods[i].enabled && ModVisible( st, st.mods[i] ) ) ? 1 : 0;
		}
		ImGui::Text( "%s with %d mod(s)", st.games[ st.selectedGame ].title.c_str(), numMods );
	} else {
		ImGui::TextUnformatted( " " );
	}
	ImGui::Checkbox( "Show this launcher at startup", &st.showAtStartup );
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Start with \"+set com_launcher 2\" to bring it back when it's hidden." );
	}
	const float buttonWidth = ImGui::CalcTextSize( "Quit" ).x * 3.0f;
	ImGui::SameLine( ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - buttonWidth * 2.0f - ImGui::GetStyle().ItemSpacing.x );
	// without a game there is nothing to play, so the button is hidden rather than greyed out
	if ( st.selectedGame >= 0 ) {
		if ( ImGui::Button( "Play", ImVec2( buttonWidth, 0 ) ) || ( ImGui::IsKeyPressed( ImGuiKey_Enter, false ) && !ImGui::IsAnyItemActive() ) ) {
			result = LAUNCHER_PLAY;
		}
	} else {
		ImGui::Dummy( ImVec2( buttonWidth, 0 ) );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Quit", ImVec2( buttonWidth, 0 ) ) || ( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) && !ImGui::IsAnyItemActive() ) ) {
		result = LAUNCHER_QUIT;
	}

	ImGui::End();
	return result;
}

/*
===============================================================================

	Window

	A temporary SDL window with its own GL context and ImGui context. Everything is
	torn down again before the renderer creates the game window, so the regular
	startup is untouched apart from the cvars set by ApplySelection().

===============================================================================
*/

static launcherResult_t RunLauncherWindow( launcherState_t &st ) {
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 0 );
	SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, 0 );

	const int baseW = 1000, baseH = 680;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_Window *window = SDL_CreateWindow( ENGINE_VERSION " - Launcher", baseW, baseH,
		SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN );
#else
	SDL_Window *window = SDL_CreateWindow( ENGINE_VERSION " - Launcher", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		baseW, baseH, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN );
#endif
	if ( !window ) {
		common->Warning( "Launcher: couldn't create window (%s), starting without it", SDL_GetError() );
		return LAUNCHER_PLAY;
	}
	SDL_GLContext context = SDL_GL_CreateContext( window );
	if ( !context ) {
		common->Warning( "Launcher: couldn't create OpenGL context (%s), starting without it", SDL_GetError() );
		SDL_DestroyWindow( window );
		return LAUNCHER_PLAY;
	}
	SDL_GL_MakeCurrent( window, context );
	SDL_GL_SetSwapInterval( 1 );

	// ImGui's OpenGL2 backend calls the qgl function pointers, which the renderer only loads later.
	// Load them for this context; R_InitOpenGL() reloads all of them for the game window.
#define QGLPROC(name, rettype, args) q##name = (rettype(APIENTRYP)args)SDL_GL_GetProcAddress(#name);
#include "renderer/qgl_proc.h"
#undef QGLPROC

	if ( !qglClear || !qglViewport || !qglDrawElements ) {
		common->Warning( "Launcher: OpenGL functions missing, starting without it" );
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GL_DestroyContext( context );
#else
		SDL_GL_DeleteContext( context );
#endif
		SDL_DestroyWindow( window );
		return LAUNCHER_PLAY;
	}

	// a separate ImGui context, so the menus' context (created later with the game window) starts fresh
	ImGuiContext *prevCtx = ImGui::GetCurrentContext();
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGui::SetCurrentContext( ctx );
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = NULL; // nothing worth persisting, and imgui.ini belongs to the in-game menus
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	D3::ImGuiHooks::SetImGuiStyle( D3::ImGuiHooks::Style::Dhewm3 );
	D3::ImGuiHooks::AddDhewm3Font();

	// same DPI heuristic as the in-game menus: if the OS already scales the framebuffer, don't scale twice
	float scale = 1.0f;
	{
		int ww = 0, wh = 0, pw = 0, ph = 0;
		SDL_GetWindowSize( window, &ww, &wh );
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GetWindowSizeInPixels( window, &pw, &ph );
		if ( ww == pw ) {
			scale = SDL_GetWindowDisplayScale( window );
		}
#else
		SDL_GL_GetDrawableSize( window, &pw, &ph );
		if ( ww == pw ) {
			scale = ImGui_ImplSDL2_GetContentScaleForWindow( window );
		}
#endif
		if ( scale <= 0.0f || scale > 10.0f ) {
			scale = 1.0f;
		}
		scale = floorf( scale * 2.0f + 0.5f ) * 0.5f;
		if ( scale < 1.0f ) {
			scale = 1.0f;
		}
	}
	float userScale = cvarSystem->GetCVarFloat( "imgui_scale" );
	if ( userScale > 0.0f ) {
		scale = userScale;
	}
	ImGui::GetStyle().FontScaleDpi = scale;
	if ( scale != 1.0f ) {
		SDL_SetWindowSize( window, (int)( baseW * scale ), (int)( baseH * scale ) );
		SDL_SetWindowPosition( window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED );
	}

	bool backendsOk = ImGui_ImplSDLx_InitForOpenGL( window, context );
	if ( backendsOk && !ImGui_ImplOpenGL2_Init() ) {
		ImGui_ImplSDLx_Shutdown();
		backendsOk = false;
	}

	launcherResult_t result = LAUNCHER_PLAY;
	if ( backendsOk ) {
		SDL_ShowWindow( window );
		SDL_RaiseWindow( window );
		result = LAUNCHER_RUNNING;
	} else {
		common->Warning( "Launcher: couldn't initialize ImGui backends, starting without it" );
	}

	while ( result == LAUNCHER_RUNNING ) {
		SDL_Event ev;
		while ( SDL_PollEvent( &ev ) ) {
			ImGui_ImplSDLx_ProcessEvent( &ev );
#if SDL_VERSION_ATLEAST(3, 0, 0)
			if ( ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ) {
				result = LAUNCHER_QUIT;
			} else if ( ev.type == SDL_EVENT_DROP_FILE && ev.drop.data ) {
				AddSearchPath( st, ev.drop.data );
			}
#else
			if ( ev.type == SDL_QUIT || ( ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE ) ) {
				result = LAUNCHER_QUIT;
			} else if ( ev.type == SDL_DROPFILE && ev.drop.file ) {
				AddSearchPath( st, ev.drop.file );
				SDL_free( ev.drop.file );
			}
#endif
		}
		if ( result != LAUNCHER_RUNNING ) {
			break;
		}

		if ( SDL_GetWindowFlags( window ) & SDL_WINDOW_MINIMIZED ) {
			SDL_Delay( 20 );
			continue;
		}

		ImGui_ImplOpenGL2_NewFrame();
		ImGui_ImplSDLx_NewFrame();
		ImGui::NewFrame();
		result = DrawLauncher( st );
		ImGui::Render();

		int pw = 0, ph = 0;
#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_GetWindowSizeInPixels( window, &pw, &ph );
#else
		SDL_GL_GetDrawableSize( window, &pw, &ph );
#endif
		qglViewport( 0, 0, pw, ph );
		qglClearColor( 0.05f, 0.05f, 0.05f, 1.0f );
		qglClear( GL_COLOR_BUFFER_BIT );
		ImGui_ImplOpenGL2_RenderDrawData( ImGui::GetDrawData() );
		SDL_GL_SwapWindow( window );
	}

	if ( backendsOk ) {
		ImGui_ImplOpenGL2_Shutdown();
		ImGui_ImplSDLx_Shutdown();
	}
	ImGui::DestroyContext( ctx );
	ImGui::SetCurrentContext( prevCtx );

#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_GL_DestroyContext( context );
#else
	SDL_GL_DeleteContext( context );
#endif
	SDL_DestroyWindow( window );
	return result;
}

} // anonymous namespace

bool Com_RunStartupLauncher( bool commandLineSelectsGame ) {
	int mode = com_launcher.GetInteger();
	if ( mode == 0 ) {
		return true;
	}
	if ( commandLineSelectsGame && mode != 2 ) {
		return true;
	}
	if ( cvarSystem->GetCVarInteger( "net_serverDedicated" ) != 0 || cvarSystem->GetCVarBool( "com_skipRenderer" ) ) {
		return true;
	}

	launcherState_t *st = new launcherState_t;
	st->selectedGame = -1;
	st->newPath[0] = '\0';
	st->basePathFromCommandLine = cvarSystem->GetCVarString( "fs_basepath" )[0] != '\0';
	LoadSettings( *st );
	if ( !st->showAtStartup && mode != 2 ) {
		delete st;
		return true;
	}

	Rescan( *st );
	common->Printf( "Launcher: found %d game(s) and %d mod(s)\n", st->games.Num(), st->mods.Num() );

	launcherResult_t result = RunLauncherWindow( *st );

	bool play = ( result == LAUNCHER_PLAY );
	if ( play && st->selectedGame >= 0 ) {
		ApplySelection( *st );
	}
	SaveSettings( *st );
	delete st;
	return play;
}

#endif // IMGUI_DISABLE || ID_DEDICATED
// End of Code Modification - Game Launcher
