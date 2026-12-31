// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

// See LevelMood.h.
//
// Cost: none in a frame. The file is read when a level starts; a view looks its mood up by a pointer compare.

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h"
#include "renderer/LevelMood.h"

static idCVar r_vkLevelMoodTry( "r_vkLevelMoodTry", "", CVAR_RENDERER,
	"try a mood without a file: ten numbers, the shadows' red green blue, the middle tones', the highlights', the saturation" );

static const char MOOD_FILE[] = "levelmoods.txt";

// Where to start when a level should feel different: its line here, or the same name in levelmoods.txt.
// Doom 3, then Resurrection of Evil. Levels of other games and multiplayer maps have no mood.
static const char MOOD_BUILT_IN[] =
"// Colour mood of each level. A name stands for every level that starts with it; the longest name that fits wins.\n"
"// Tints are red green blue around 1. Only their hue counts: a mood never makes a level brighter or darker.\n"
"// saturation: 1 = as the level is, below 1 = paler. Blood keeps its red.\n"
"// After a change: reloadLevelMoods in the console, or load the level again. r_vkLevelTint sets how strong all moods are.\n"
"\n"
"// before the invasion: clean, cold steel\n"
"\"mars_city1\"		{ \"shadows\" \"0.90 1.00 1.12\"	\"mids\" \"0.96 1.00 1.05\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.95\" }\n"
"// the same halls with the power failing: colder, the emergency lamps warm against it\n"
"\"mars_city2\"		{ \"shadows\" \"0.88 1.02 1.10\"	\"mids\" \"0.98 1.00 1.02\"	\"highlights\" \"1.06 1.00 0.92\"	\"saturation\" \"0.92\" }\n"
"\"mc_underground\"	{ \"shadows\" \"0.90 1.03 1.07\"	\"mids\" \"0.98 1.01 1.01\"	\"highlights\" \"1.05 1.00 0.93\"	\"saturation\" \"0.95\" }\n"
"// offices: pale and sterile\n"
"\"admin\"			{ \"shadows\" \"0.92 1.01 1.08\"	\"mids\" \"0.98 1.00 1.02\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.86\" }\n"
"// laboratories: a sickly green\n"
"\"alphalabs\"		{ \"shadows\" \"0.88 1.07 0.99\"	\"mids\" \"0.96 1.03 0.99\"	\"highlights\" \"1.02 1.01 0.96\"	\"saturation\" \"0.95\" }\n"
"// the reactor: heat in the light, cold in the dark\n"
"\"enpro\"			{ \"shadows\" \"0.93 1.02 1.05\"	\"mids\" \"1.07 1.00 0.89\"	\"highlights\" \"1.09 1.00 0.86\"	\"saturation\" \"1.05\" }\n"
"// the surface of Mars: red dust\n"
"\"commoutside\"		{ \"shadows\" \"1.12 0.97 0.86\"	\"mids\" \"1.07 0.99 0.90\"	\"highlights\" \"1.03 1.00 0.95\"	\"saturation\" \"1.00\" }\n"
"\"comm1\"			{ \"shadows\" \"0.88 1.00 1.15\"	\"mids\" \"0.96 1.00 1.05\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.90\" }\n"
"// waste and poison: yellow green murk\n"
"\"recycling\"		{ \"shadows\" \"0.97 1.07 0.80\"	\"mids\" \"1.00 1.03 0.88\"	\"highlights\" \"1.03 1.02 0.90\"	\"saturation\" \"0.95\" }\n"
"\"monorail\"		{ \"shadows\" \"0.91 1.00 1.11\"	\"mids\" \"0.98 1.00 1.02\"	\"highlights\" \"1.05 1.00 0.93\"	\"saturation\" \"0.95\" }\n"
"// Delta Labs: a deep, clinical blue\n"
"\"delta\"			{ \"shadows\" \"0.86 0.99 1.19\"	\"mids\" \"0.94 1.00 1.07\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.90\" }\n"
"// where the portal is: hell bleeds into the blue\n"
"\"delta4\"			{ \"shadows\" \"0.97 0.93 1.15\"	\"mids\" \"1.03 0.97 1.02\"	\"highlights\" \"1.09 0.98 0.90\"	\"saturation\" \"1.00\" }\n"
"\"delta5\"			{ \"shadows\" \"0.97 0.93 1.15\"	\"mids\" \"1.03 0.97 1.02\"	\"highlights\" \"1.09 0.98 0.90\"	\"saturation\" \"1.00\" }\n"
"\"hell\"			{ \"shadows\" \"1.24 0.92 0.80\"	\"mids\" \"1.13 0.96 0.84\"	\"highlights\" \"1.07 1.00 0.88\"	\"saturation\" \"1.10\" }\n"
"// the machine halls: electric cyan\n"
"\"cpu\"				{ \"shadows\" \"0.88 1.04 1.10\"	\"mids\" \"0.95 1.01 1.05\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.92\" }\n"
"// the dig and the caverns: old dust, sepia\n"
"\"site3\"			{ \"shadows\" \"1.09 1.00 0.86\"	\"mids\" \"1.05 1.00 0.91\"	\"highlights\" \"1.02 1.00 0.96\"	\"saturation\" \"0.90\" }\n"
"\"caverns\"			{ \"shadows\" \"1.07 1.02 0.82\"	\"mids\" \"1.05 1.01 0.90\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.88\" }\n"
"\"hellhole\"		{ \"shadows\" \"1.20 0.90 0.90\"	\"mids\" \"1.11 0.95 0.88\"	\"highlights\" \"1.05 1.00 0.91\"	\"saturation\" \"1.00\" }\n"
"\n"
"// Resurrection of Evil\n"
"\"erebus\"			{ \"shadows\" \"1.06 1.03 0.83\"	\"mids\" \"1.04 1.01 0.91\"	\"highlights\" \"1.00 1.00 1.00\"	\"saturation\" \"0.90\" }\n"
"\"phobos\"			{ \"shadows\" \"0.88 1.00 1.15\"	\"mids\" \"0.95 1.00 1.06\"	\"highlights\" \"1.03 1.00 0.96\"	\"saturation\" \"0.92\" }\n";

typedef struct {
	idStr			name;
	levelMood_t		mood;
} namedMood_t;

static idList<namedMood_t>	moods;
static bool					moodsLoaded;
static idStr				moodLevel;			// the level the file was last read for
static const namedMood_t *	moodOfLevel;

static const levelMood_t MOOD_NONE = { idVec3( 1.0f, 1.0f, 1.0f ), idVec3( 1.0f, 1.0f, 1.0f ), idVec3( 1.0f, 1.0f, 1.0f ), 1.0f };

/*
====================
Mood_Parse

	Entries of the same name replace earlier ones. A broken file gives a warning and keeps what was read before it.
====================
*/
static void Mood_Parse( const char *text, int length, const char *fileName ) {
	idLexer src( text, length, fileName, LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	idToken name, key, value;

	while ( src.ReadToken( &name ) ) {
		if ( !src.ExpectTokenString( "{" ) ) {
			return;
		}
		namedMood_t entry;
		entry.name = name;
		entry.mood = MOOD_NONE;
		while ( true ) {
			if ( !src.ReadToken( &key ) ) {
				src.Warning( "'%s' has no closing brace", name.c_str() );
				return;
			}
			if ( key == "}" ) {
				break;
			}
			if ( !src.ReadToken( &value ) ) {
				src.Warning( "'%s' of '%s' has no value", key.c_str(), name.c_str() );
				return;
			}
			idVec3 tint( 1.0f, 1.0f, 1.0f );
			sscanf( value.c_str(), "%f %f %f", &tint.x, &tint.y, &tint.z );
			if ( key.Icmp( "shadows" ) == 0 ) {
				entry.mood.shadows = tint;
			} else if ( key.Icmp( "mids" ) == 0 ) {
				entry.mood.mids = tint;
			} else if ( key.Icmp( "highlights" ) == 0 ) {
				entry.mood.highlights = tint;
			} else if ( key.Icmp( "saturation" ) == 0 ) {
				entry.mood.saturation = idMath::ClampFloat( 0.0f, 2.0f, tint.x );
			} else {
				src.Warning( "'%s' of '%s' is no setting of a mood (shadows, mids, highlights, saturation)", key.c_str(), name.c_str() );
			}
		}
		int i;
		for ( i = 0; i < moods.Num(); i++ ) {
			if ( moods[i].name.Icmp( entry.name ) == 0 ) {
				moods[i] = entry;
				break;
			}
		}
		if ( i == moods.Num() ) {
			moods.Append( entry );
		}
	}
}

/*
====================
Mood_Load
====================
*/
static void Mood_Load( void ) {
	moods.Clear();
	moodLevel.Clear();
	moodOfLevel = NULL;
	Mood_Parse( MOOD_BUILT_IN, sizeof( MOOD_BUILT_IN ) - 1, "built in moods" );

	void *buffer = NULL;
	const int length = fileSystem->ReadFile( MOOD_FILE, &buffer );
	if ( length > 0 && buffer != NULL ) {
		Mood_Parse( (const char *)buffer, length, MOOD_FILE );
	}
	if ( buffer != NULL ) {
		fileSystem->FreeFile( buffer );
	}
	moodsLoaded = true;
}

/*
====================
Mood_Find

	NULL = the level has none
====================
*/
static const namedMood_t *Mood_Find( const char *mapName ) {
	idStr level = mapName;
	level.StripPath();
	level.StripFileExtension();

	const namedMood_t *best = NULL;
	for ( int i = 0; i < moods.Num(); i++ ) {
		const namedMood_t &m = moods[i];
		if ( m.name.Length() > 0 && level.Icmpn( m.name, m.name.Length() ) == 0 && ( best == NULL || m.name.Length() > best->name.Length() ) ) {
			best = &m;
		}
	}
	return best;
}

/*
====================
Mood_Tint

	The share of a tint, brought to the brightness of white
====================
*/
static idVec3 Mood_Tint( const idVec3 &tint, float amount ) {
	idVec3 t;
	for ( int i = 0; i < 3; i++ ) {
		t[i] = Max( 0.0f, 1.0f + ( tint[i] - 1.0f ) * amount );
	}
	const float luminance = 0.2126f * t.x + 0.7152f * t.y + 0.0722f * t.z;
	return t * ( 1.0f / Max( luminance, 0.1f ) );
}

/*
====================
R_LevelMood
====================
*/
levelMood_t R_LevelMood( const char *mapName, float amount ) {
	levelMood_t mood = MOOD_NONE;
	if ( amount <= 0.0f || mapName == NULL || mapName[0] == '\0' ) {
		return mood;
	}
	// a new level reads the file again, so that an edit needs no command
	if ( !moodsLoaded || moodLevel.Icmp( mapName ) != 0 ) {
		Mood_Load();
		moodLevel = mapName;
		moodOfLevel = Mood_Find( mapName );
	}
	if ( r_vkLevelMoodTry.GetString()[0] != '\0' ) {
		sscanf( r_vkLevelMoodTry.GetString(), "%f %f %f %f %f %f %f %f %f %f", &mood.shadows.x, &mood.shadows.y, &mood.shadows.z,
			&mood.mids.x, &mood.mids.y, &mood.mids.z, &mood.highlights.x, &mood.highlights.y, &mood.highlights.z, &mood.saturation );
	} else if ( moodOfLevel != NULL ) {
		mood = moodOfLevel->mood;
	} else {
		return mood;
	}
	mood.shadows = Mood_Tint( mood.shadows, amount );
	mood.mids = Mood_Tint( mood.mids, amount );
	mood.highlights = Mood_Tint( mood.highlights, amount );
	mood.saturation = Max( 0.0f, 1.0f + ( mood.saturation - 1.0f ) * amount );
	return mood;
}

/*
====================
R_ReloadLevelMoods_f
====================
*/
static void R_ReloadLevelMoods_f( const idCmdArgs &args ) {
	Mood_Load();
	common->Printf( "%d moods, %s\n", moods.Num(), fileSystem->ReadFile( MOOD_FILE, NULL ) > 0 ? "levelmoods.txt read" : "no levelmoods.txt" );
}

/*
====================
R_WriteLevelMoods_f

	Never over a file that is there: it may hold the player's own moods
====================
*/
static void R_WriteLevelMoods_f( const idCmdArgs &args ) {
	if ( fileSystem->ReadFile( MOOD_FILE, NULL ) > 0 ) {
		common->Printf( "%s is there already, it stays as it is\n", MOOD_FILE );
		return;
	}
	fileSystem->WriteFile( MOOD_FILE, MOOD_BUILT_IN, sizeof( MOOD_BUILT_IN ) - 1 );
	common->Printf( "wrote %s\n", fileSystem->RelativePathToOSPath( MOOD_FILE, "fs_savepath" ) );
}

/*
====================
R_LevelMood_f
====================
*/
static void R_LevelMood_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: levelMood <level>, for example levelMood delta2a\n" );
		return;
	}
	if ( !moodsLoaded ) {
		Mood_Load();
	}
	const namedMood_t *m = Mood_Find( args.Argv( 1 ) );
	if ( m == NULL ) {
		common->Printf( "%s has no mood\n", args.Argv( 1 ) );
		return;
	}
	common->Printf( "%s uses \"%s\": shadows %s, mids %s, highlights %s, saturation %g\n", args.Argv( 1 ), m->name.c_str(),
		m->mood.shadows.ToString( 2 ), m->mood.mids.ToString( 2 ), m->mood.highlights.ToString( 2 ), m->mood.saturation );
}

/*
====================
R_LevelMood_Init
====================
*/
void R_LevelMood_Init( void ) {
	cmdSystem->AddCommand( "reloadLevelMoods", R_ReloadLevelMoods_f, CMD_FL_RENDERER, "reads levelmoods.txt again" );
	cmdSystem->AddCommand( "writeLevelMoods", R_WriteLevelMoods_f, CMD_FL_RENDERER, "writes the engine's colour moods to levelmoods.txt, to change them there" );
	cmdSystem->AddCommand( "levelMood", R_LevelMood_f, CMD_FL_RENDERER, "prints the colour mood of a level" );
}
