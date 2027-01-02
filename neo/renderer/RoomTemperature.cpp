// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

// See RoomTemperature.h.
//
// Cost: none in a frame but a lookup per breathing character. The volume is made once per level
// (a point in area test per cell, well under a second) and again after roomTemp or a changed cvar.

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"
#include "framework/FileSystem.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/RoomTemperature.h"

idCVar r_vkRoomTemperature( "r_vkRoomTemperature", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"rooms have a temperature: frost and breath in cold ones, shimmering air in hot ones. 0 = every room is mild, the former picture" );
static idCVar r_vkRoomTemperatureTry( "r_vkRoomTemperatureTry", "", CVAR_RENDERER,
	"try a temperature without a file: every room of the level has this many degrees Celsius, for example -20 or 50" );

static const char TEMP_FILE[] = "leveltemps.txt";

// volume: at most this many cells a side, and no cell smaller than this (world units)
static const int	TEMP_MAX_CELLS[3] = { 128, 128, 64 };
static const float	TEMP_MIN_CELL = 24.0f;
static const float	TEMP_HOT_REACH = 1024.0f;		// from that far a hot room's air is looked for

// what the level's own surfaces say about a room
static const float	TEMP_OPEN_SKY = -6.0f;			// thin air of Mars: a light frost, not snow
static const float	TEMP_HELL_FLESH = 44.0f;
static const float	TEMP_LAVA = 60.0f;

// Where to start when a room should be colder or hotter: here, or the same lines in leveltemps.txt.
// The words and numbers are guesses made without walking the levels; roomTemp in the game corrects a room.
static const char TEMP_BUILT_IN[] =
"// Temperature of the rooms, in degrees Celsius. Below 0 a room frosts over, below 7 breath shows, above 35 the air shimmers.\n"
"// A block is for every level whose name starts with its name; the longest name that fits wins.\n"
"//   \"default\" \"18\"         every room nothing else is said about\n"
"//   \"Kitchen\" \"-18\"        the room with these words in its name (the name the HUD shows)\n"
"//   \"at 120 -340 64\" \"-18\"  the room around this place (roomTemp writes these lines)\n"
"// The block \"*\" holds words looked for in the room names of every level.\n"
"// After a change: reloadLevelTemps in the console, or load the level again.\n"
"\n"
"\"*\" {\n"
"	\"freezer\" \"-18\"	\"cold storage\" \"-15\"	\"cryo\" \"-25\"	\"morgue\" \"1\"\n"
"	\"coolant\" \"-4\"	\"cooling\" \"-2\"	\"refriger\" \"-12\"\n"
"	\"airlock\" \"2\"	\"exterior\" \"-8\"	\"surface\" \"-8\"	\"outside\" \"-8\"\n"
"	\"cavern\" \"3\"	\"cave\" \"3\"	\"excavation\" \"4\"	\"dig site\" \"4\"	\"tunnel\" \"6\"\n"
"	\"hangar\" \"5\"	\"cargo\" \"6\"	\"warehouse\" \"6\"	\"storage\" \"9\"	\"sewer\" \"10\"\n"
"	\"reactor\" \"39\"	\"furnace\" \"52\"	\"boiler\" \"44\"	\"incinerat\" \"50\"	\"smelt\" \"55\"\n"
"	\"plasma\" \"40\"	\"heat exchang\" \"42\"	\"generator\" \"37\"	\"lava\" \"60\"	\"magma\" \"60\"\n"
"}\n"
"\n"
"// Doom 3\n"
"\"enpro\"		{ \"default\" \"30\" }		// the plasma plant is warm everywhere\n"
"\"recycling\"	{ \"default\" \"27\" }\n"
"\"monorail\"	{ \"default\" \"12\" }\n"
"\"site3\"		{ \"default\" \"8\" }\n"
"\"caverns\"		{ \"default\" \"4\" }\n"
"\"hell\"		{ \"default\" \"46\" }\n"
"\"hellhole\"	{ \"default\" \"38\" }\n"
"\n"
"// Resurrection of Evil\n"
"\"erebus1\"		{ \"default\" \"5\" }		// the dig\n"
"\"hell\"		{ \"default\" \"46\" }\n";

typedef struct {
	idStr		name;
	idDict		values;
} tempBlock_t;

static idList<tempBlock_t>	tempBlocks;		// built in, with the file's on top
static idList<tempBlock_t>	tempFile;		// the file alone, to write it again
static int					tempGeneration;

/*
====================
Temp_Block

	NULL without create
====================
*/
static tempBlock_t *Temp_Block( idList<tempBlock_t> &blocks, const char *name, bool create ) {
	for ( int i = 0; i < blocks.Num(); i++ ) {
		if ( blocks[i].name.Icmp( name ) == 0 ) {
			return &blocks[i];
		}
	}
	if ( !create ) {
		return NULL;
	}
	tempBlock_t block;
	block.name = name;
	return &blocks[blocks.Append( block )];
}

/*
====================
Temp_Parse

	A key that is there already gets the new value. A broken file gives a warning and keeps what was read before it.
====================
*/
static void Temp_Parse( const char *text, int length, const char *fileName, idList<tempBlock_t> &blocks ) {
	idLexer src( text, length, fileName, LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	idToken name, key, value;

	while ( src.ReadToken( &name ) ) {
		if ( !src.ExpectTokenString( "{" ) ) {
			return;
		}
		tempBlock_t *block = Temp_Block( blocks, name, true );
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
			block->values.Set( key, value );
		}
	}
}

/*
====================
Temp_Load
====================
*/
static void Temp_Load( void ) {
	tempBlocks.Clear();
	tempFile.Clear();
	Temp_Parse( TEMP_BUILT_IN, sizeof( TEMP_BUILT_IN ) - 1, "built in temperatures", tempBlocks );

	void *buffer = NULL;
	const int length = fileSystem->ReadFile( TEMP_FILE, &buffer );
	if ( length > 0 && buffer != NULL ) {
		Temp_Parse( (const char *)buffer, length, TEMP_FILE, tempBlocks );
		Temp_Parse( (const char *)buffer, length, TEMP_FILE, tempFile );
	}
	if ( buffer != NULL ) {
		fileSystem->FreeFile( buffer );
	}
}

/*
====================
Temp_Write

	Only what the file held and what roomTemp added: the built in table stays in the engine, where a later build can better it
====================
*/
static void Temp_Write( void ) {
	idStr text = "// Temperature of the rooms, in degrees Celsius. Below 0 a room frosts over, below 7 breath shows, above 35 the air shimmers.\n"
		"// \"default\" = every room of the level, \"words of a room's name\", or \"at x y z\" = the room around that place.\n"
		"// The block \"*\" holds words looked for in the room names of every level. writeLevelTemps shows the engine's own table.\n\n";
	for ( int i = 0; i < tempFile.Num(); i++ ) {
		text += va( "\"%s\" {\n", tempFile[i].name.c_str() );
		for ( int k = 0; k < tempFile[i].values.GetNumKeyVals(); k++ ) {
			const idKeyValue *kv = tempFile[i].values.GetKeyVal( k );
			text += va( "\t\"%s\" \"%s\"\n", kv->GetKey().c_str(), kv->GetValue().c_str() );
		}
		text += "}\n";
	}
	fileSystem->WriteFile( TEMP_FILE, text.c_str(), text.Length() );
}

/*
====================
Temp_LevelBlock

	The block with the longest name the level's name starts with, NULL = none
====================
*/
static const tempBlock_t *Temp_LevelBlock( const char *level ) {
	const tempBlock_t *best = NULL;
	for ( int i = 0; i < tempBlocks.Num(); i++ ) {
		const idStr &name = tempBlocks[i].name;
		if ( name.Length() > 0 && name != "*" && idStr::Icmpn( level, name, name.Length() ) == 0 && ( best == NULL || name.Length() > best->name.Length() ) ) {
			best = &tempBlocks[i];
		}
	}
	return best;
}

/*
====================
Temp_Place

	"at x y z"
====================
*/
static bool Temp_Place( const char *key, idVec3 &place ) {
	return idStr::Icmpn( key, "at ", 3 ) == 0 && sscanf( key + 3, "%f %f %f", &place.x, &place.y, &place.z ) == 3;
}

/*
====================
Temp_AreaOfModel

	-1: not the model of an area
====================
*/
static int Temp_AreaOfModel( const idRenderModel *model ) {
	const char *name = model->Name();
	return idStr::Icmpn( name, "_area", 5 ) == 0 && name[5] >= '0' && name[5] <= '9' ? atoi( name + 5 ) : -1;
}

/*
====================
Temp_FromSurfaces

	ROOM_TEMP_UNKNOWN = they say nothing. A room counts as a part of hell when a third of its triangles is.
====================
*/
static float Temp_FromSurfaces( const idRenderModel *model ) {
	int all = 0, sky = 0, hell = 0, lava = 0;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surf = model->Surface( i );
		if ( surf->shader == NULL || surf->geometry == NULL ) {
			continue;
		}
		const idStr name = surf->shader->GetName();
		const int indexes = surf->geometry->numIndexes;
		all += indexes;
		if ( R_IsMarsSky( surf->shader ) || name.Find( "/skies/", false ) >= 0 ) {
			sky += indexes;
		} else if ( name.Find( "lava", false ) >= 0 || name.Find( "magma", false ) >= 0 ) {
			lava += indexes;
		} else if ( name.Find( "textures/hell/", false ) >= 0 ) {
			hell += indexes;
		}
	}
	if ( lava > 0 ) {
		return TEMP_LAVA;
	}
	if ( hell * 3 > all ) {
		return TEMP_HELL_FLESH;
	}
	return sky > 0 ? TEMP_OPEN_SKY : ROOM_TEMP_UNKNOWN;
}

/*
====================
idRoomTemperature::idRoomTemperature
====================
*/
idRoomTemperature::idRoomTemperature( void ) {
	haveVolume = false;
	resolved = false;
	volume.generation = 0;
	volume.coldest = volume.hottest = ROOM_TEMP_MILD;
}

/*
====================
idRoomTemperature::Clear
====================
*/
void idRoomTemperature::Clear( void ) {
	level.Clear();
	rooms.Clear();
	hot.Clear();
	volume.texels.Clear();
	haveVolume = false;
	resolved = false;
}

/*
====================
idRoomTemperature::LoadMap

	The file is read with every level, so an edit needs no command
====================
*/
void idRoomTemperature::LoadMap( const idRenderWorldLocal &world ) {
	Clear();
	Temp_Load();
	level = world.mapName;
	level.StripPath();
	level.StripFileExtension();

	room_t none;
	none.fromMap = none.fromSurfaces = ROOM_TEMP_UNKNOWN;
	none.celsius = ROOM_TEMP_MILD;
	none.source = FROM_DEFAULT;
	rooms.AssureSize( world.numPortalAreas, none );
	for ( int i = 0; i < world.localModels.Num(); i++ ) {
		const int area = Temp_AreaOfModel( world.localModels[i] );
		if ( area >= 0 && area < rooms.Num() ) {
			rooms[area].fromSurfaces = Temp_FromSurfaces( world.localModels[i] );
		}
	}
}

/*
====================
idRoomTemperature::SetArea
====================
*/
void idRoomTemperature::SetArea( int areaNum, float celsius, const char *roomName ) {
	if ( areaNum < 0 || areaNum >= rooms.Num() ) {
		return;
	}
	rooms[areaNum].fromMap = celsius;
	rooms[areaNum].name = roomName ? roomName : "";
	resolved = false;
}

/*
====================
idRoomTemperature::Resolve
====================
*/
void idRoomTemperature::Resolve( const idRenderWorldLocal &world ) {
	const tempBlock_t *ofLevel = Temp_LevelBlock( level );
	const tempBlock_t *words = Temp_Block( tempBlocks, "*", false );
	const float levelDefault = ofLevel ? ofLevel->values.GetFloat( "default", va( "%f", ROOM_TEMP_MILD ) ) : ROOM_TEMP_MILD;
	const char *tryAll = r_vkRoomTemperatureTry.GetString();

	for ( int i = 0; i < rooms.Num(); i++ ) {
		room_t &room = rooms[i];
		room.celsius = levelDefault;
		room.source = FROM_DEFAULT;
		if ( room.fromSurfaces != ROOM_TEMP_UNKNOWN ) {
			room.celsius = room.fromSurfaces;
			room.source = FROM_SURFACES;
		}
		// the longest word says the most about the room: "cold storage" before "storage"
		int longest = 0;
		for ( int k = 0; words && room.name.Length() > 0 && k < words->values.GetNumKeyVals(); k++ ) {
			const idKeyValue *kv = words->values.GetKeyVal( k );
			if ( kv->GetKey().Length() > longest && room.name.Find( kv->GetKey(), false ) >= 0 ) {
				longest = kv->GetKey().Length();
				room.celsius = (float)atof( kv->GetValue() );
				room.source = FROM_WORD;
			}
		}
		if ( room.fromMap != ROOM_TEMP_UNKNOWN ) {
			room.celsius = room.fromMap;
			room.source = FROM_MAP;
		}
		for ( int k = 0; ofLevel && room.name.Length() > 0 && k < ofLevel->values.GetNumKeyVals(); k++ ) {
			const idKeyValue *kv = ofLevel->values.GetKeyVal( k );
			idVec3 place;
			if ( kv->GetKey().Icmp( "default" ) != 0 && !Temp_Place( kv->GetKey(), place ) && room.name.Find( kv->GetKey(), false ) >= 0 ) {
				room.celsius = (float)atof( kv->GetValue() );
				room.source = FROM_FILE;
			}
		}
	}
	for ( int k = 0; ofLevel && k < ofLevel->values.GetNumKeyVals(); k++ ) {
		const idKeyValue *kv = ofLevel->values.GetKeyVal( k );
		idVec3 place;
		if ( Temp_Place( kv->GetKey(), place ) ) {
			const int area = world.PointInArea( place );
			if ( area >= 0 && area < rooms.Num() ) {
				rooms[area].celsius = (float)atof( kv->GetValue() );
				rooms[area].source = FROM_FILE;
			}
		}
	}

	bool shows = false;
	volume.coldest = volume.hottest = ROOM_TEMP_MILD;
	for ( int i = 0; i < rooms.Num(); i++ ) {
		if ( tryAll[0] != '\0' ) {
			rooms[i].celsius = (float)atof( tryAll );
		}
		rooms[i].celsius = idMath::ClampFloat( ROOM_TEMP_LOWEST, ROOM_TEMP_LOWEST + ROOM_TEMP_RANGE, rooms[i].celsius );
		shows = shows || rooms[i].celsius < ROOM_TEMP_FROST || rooms[i].celsius > ROOM_TEMP_SHIMMER;
		volume.coldest = Min( volume.coldest, rooms[i].celsius );
		volume.hottest = Max( volume.hottest, rooms[i].celsius );
	}
	r_vkRoomTemperatureTry.ClearModified();
	resolved = true;

	hot.Clear();
	volume.texels.Clear();
	haveVolume = false;
	if ( shows ) {
		Build( world );
	}
}

/*
====================
idRoomTemperature::Build

	A cell has the temperature of the room its middle is in. Cells inside the walls take it from the cells around them,
	since the surfaces of a room lie on its walls; then everything is blurred once, so a door has no hard line across it
	and cold creeps a little through a wall.
====================
*/
void idRoomTemperature::Build( const idRenderWorldLocal &world ) {
	const int start = Sys_Milliseconds();
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < world.localModels.Num(); i++ ) {
		const int area = Temp_AreaOfModel( world.localModels[i] );
		if ( area < 0 || area >= rooms.Num() ) {
			continue;
		}
		const idBounds room = world.localModels[i]->Bounds();
		bounds.AddBounds( room );
		if ( rooms[area].celsius > ROOM_TEMP_SHIMMER ) {
			hot.Append( room.Expand( TEMP_HOT_REACH ) );
		}
	}
	if ( bounds.IsCleared() ) {
		return;
	}
	bounds.ExpandSelf( TEMP_MIN_CELL );
	const idVec3 extent = bounds[1] - bounds[0];
	float cell = TEMP_MIN_CELL;
	for ( int a = 0; a < 3; a++ ) {
		cell = Max( cell, extent[a] / TEMP_MAX_CELLS[a] );
	}
	int *size = volume.size;
	for ( int a = 0; a < 3; a++ ) {
		size[a] = idMath::ClampInt( 1, TEMP_MAX_CELLS[a], (int)idMath::Ceil( extent[a] / cell ) );
		bounds[1][a] = bounds[0][a] + size[a] * cell;
	}
	volume.bounds = bounds;

	const int num = size[0] * size[1] * size[2];
	const int step[3] = { 1, size[0], size[0] * size[1] };
	idList<float> temp, from;
	idList<byte> known, knownFrom;
	temp.SetNum( num );
	known.SetNum( num );
	for ( int z = 0, n = 0; z < size[2]; z++ ) {
		for ( int y = 0; y < size[1]; y++ ) {
			for ( int x = 0; x < size[0]; x++, n++ ) {
				const int area = world.PointInArea( bounds[0] + idVec3( x + 0.5f, y + 0.5f, z + 0.5f ) * cell );
				known[n] = area >= 0 && area < rooms.Num();
				temp[n] = known[n] ? rooms[area].celsius : ROOM_TEMP_MILD;
			}
		}
	}
	// two cells deep into the walls: the blur below reaches one cell
	for ( int pass = 0; pass < 2; pass++ ) {
		from = temp;
		knownFrom = known;
		for ( int z = 0, n = 0; z < size[2]; z++ ) {
			for ( int y = 0; y < size[1]; y++ ) {
				for ( int x = 0; x < size[0]; x++, n++ ) {
					if ( knownFrom[n] ) {
						continue;
					}
					const int at[3] = { x, y, z };
					float sum = 0.0f;
					int count = 0;
					for ( int a = 0; a < 3; a++ ) {
						if ( at[a] > 0 && knownFrom[n - step[a]] ) {
							sum += from[n - step[a]];
							count++;
						}
						if ( at[a] < size[a] - 1 && knownFrom[n + step[a]] ) {
							sum += from[n + step[a]];
							count++;
						}
					}
					if ( count > 0 ) {
						temp[n] = sum / count;
						known[n] = true;
					}
				}
			}
		}
	}
	// 1 2 1 along each axis; rock nobody is near counts for nothing
	for ( int a = 0; a < 3; a++ ) {
		from = temp;
		for ( int z = 0, n = 0; z < size[2]; z++ ) {
			for ( int y = 0; y < size[1]; y++ ) {
				for ( int x = 0; x < size[0]; x++, n++ ) {
					if ( !known[n] ) {
						continue;
					}
					const int at[3] = { x, y, z };
					float sum = 2.0f * from[n], weight = 2.0f;
					if ( at[a] > 0 && known[n - step[a]] ) {
						sum += from[n - step[a]];
						weight += 1.0f;
					}
					if ( at[a] < size[a] - 1 && known[n + step[a]] ) {
						sum += from[n + step[a]];
						weight += 1.0f;
					}
					temp[n] = sum / weight;
				}
			}
		}
	}
	volume.texels.SetNum( num );
	for ( int n = 0; n < num; n++ ) {
		volume.texels[n] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( temp[n] - ROOM_TEMP_LOWEST ) * ( 255.0f / ROOM_TEMP_RANGE ) + 0.5f ) );
	}
	volume.generation = ++tempGeneration;
	haveVolume = true;
	common->DPrintf( "room temperatures: %d x %d x %d cells of %.0f units, %d msec\n", size[0], size[1], size[2], cell, Sys_Milliseconds() - start );
}

/*
====================
idRoomTemperature::Volume
====================
*/
const roomTempVolume_t *idRoomTemperature::Volume( const idRenderWorldLocal &world ) {
	if ( rooms.Num() == 0 || !r_vkRoomTemperature.GetBool() ) {
		return NULL;
	}
	if ( !resolved || r_vkRoomTemperatureTry.IsModified() ) {
		Resolve( world );
	}
	return haveVolume ? &volume : NULL;
}

/*
====================
idRoomTemperature::At

	From the volume where there is one, so that breath starts where the frost does
====================
*/
float idRoomTemperature::At( const idRenderWorldLocal &world, const idVec3 &point ) {
	if ( rooms.Num() == 0 || !r_vkRoomTemperature.GetBool() ) {
		return ROOM_TEMP_MILD;
	}
	const roomTempVolume_t *vol = Volume( world );
	if ( vol == NULL || !vol->bounds.ContainsPoint( point ) ) {
		const int area = world.PointInArea( point );
		return area >= 0 && area < rooms.Num() ? rooms[area].celsius : ROOM_TEMP_MILD;
	}
	const idVec3 extent = vol->bounds[1] - vol->bounds[0];
	int low[3], high[3];
	float part[3];
	for ( int a = 0; a < 3; a++ ) {
		const float cell = ( point[a] - vol->bounds[0][a] ) / extent[a] * vol->size[a] - 0.5f;
		const float base = idMath::Floor( cell );
		low[a] = idMath::ClampInt( 0, vol->size[a] - 1, (int)base );
		high[a] = idMath::ClampInt( 0, vol->size[a] - 1, (int)base + 1 );
		part[a] = cell - base;
	}
	float sum = 0.0f;
	for ( int corner = 0; corner < 8; corner++ ) {
		const int x = ( corner & 1 ) ? high[0] : low[0];
		const int y = ( corner & 2 ) ? high[1] : low[1];
		const int z = ( corner & 4 ) ? high[2] : low[2];
		const float weight = ( ( corner & 1 ) ? part[0] : 1.0f - part[0] ) * ( ( corner & 2 ) ? part[1] : 1.0f - part[1] ) * ( ( corner & 4 ) ? part[2] : 1.0f - part[2] );
		sum += weight * vol->texels[( z * vol->size[1] + y ) * vol->size[0] + x];
	}
	return ROOM_TEMP_LOWEST + sum * ( ROOM_TEMP_RANGE / 255.0f );
}

/*
====================
idRoomTemperature::HotNear
====================
*/
bool idRoomTemperature::HotNear( const idVec3 &origin ) const {
	for ( int i = 0; i < hot.Num(); i++ ) {
		if ( hot[i].ContainsPoint( origin ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idRoomTemperature::Describe
====================
*/
void idRoomTemperature::Describe( const idRenderWorldLocal &world, const idVec3 &point ) {
	static const char *sources[] = { "the level's default", "its surfaces (sky, lava, hell)", "a word in its name", "the map", "leveltemps.txt or the level's block" };
	if ( rooms.Num() == 0 ) {
		common->Printf( "no level is loaded\n" );
		return;
	}
	Volume( world );
	const int area = world.PointInArea( point );
	if ( area < 0 || area >= rooms.Num() ) {
		common->Printf( "you are inside a wall\n" );
		return;
	}
	const room_t &room = rooms[area];
	common->Printf( "level %s, room %d '%s': %.0f degrees, from %s. Here: %.0f degrees.\n", level.c_str(), area, room.name.c_str(), room.celsius, sources[room.source], At( world, point ) );
	common->Printf( "frost below %.0f, breath below %.0f, shimmer above %.0f. roomTemp <degrees> changes this room, roomTemp clear takes that back.\n",
		ROOM_TEMP_FROST, ROOM_TEMP_BREATH, ROOM_TEMP_SHIMMER );
}

/*
====================
idRoomTemperature::Pin

	One "at" line per room in the file's block of exactly this level. ROOM_TEMP_UNKNOWN takes the room's line out.
====================
*/
void idRoomTemperature::Pin( const idRenderWorldLocal &world, const idVec3 &point, float celsius ) {
	const int area = world.PointInArea( point );
	if ( rooms.Num() == 0 || area < 0 || area >= rooms.Num() ) {
		common->Printf( "you are in no room\n" );
		return;
	}
	tempBlock_t *block = Temp_Block( tempFile, level, true );
	for ( int k = block->values.GetNumKeyVals() - 1; k >= 0; k-- ) {
		idVec3 place;
		const idStr key = block->values.GetKeyVal( k )->GetKey();
		if ( Temp_Place( key, place ) && world.PointInArea( place ) == area ) {
			block->values.Delete( key );
		}
	}
	if ( celsius != ROOM_TEMP_UNKNOWN ) {
		block->values.Set( va( "at %d %d %d", (int)point.x, (int)point.y, (int)point.z ), va( "%g", celsius ) );
	}
	Temp_Write();
	Reload();
	Describe( world, point );
}

/*
====================
idRoomTemperature::Reload

	What the game said about the rooms stays
====================
*/
void idRoomTemperature::Reload( void ) {
	Temp_Load();
	resolved = false;
}

/*
====================
R_RoomTemp_f
====================
*/
static void R_RoomTemp_f( const idCmdArgs &args ) {
	if ( tr.primaryWorld == NULL ) {
		common->Printf( "no level is loaded\n" );
		return;
	}
	idRenderWorldLocal &world = *tr.primaryWorld;
	const idVec3 &point = tr.primaryRenderView.vieworg;
	if ( args.Argc() < 2 ) {
		world.roomTemperature.Describe( world, point );
	} else if ( idStr::Icmp( args.Argv( 1 ), "clear" ) == 0 ) {
		world.roomTemperature.Pin( world, point, ROOM_TEMP_UNKNOWN );
	} else {
		// "roomTemp -20" arrives as "-", "20"
		const idStr number = args.Args( 1 );
		idStr packed;
		for ( int i = 0; i < number.Length(); i++ ) {
			if ( number[i] != ' ' ) {
				packed += number[i];
			}
		}
		world.roomTemperature.Pin( world, point, (float)atof( packed ) );
	}
}

/*
====================
R_ReloadLevelTemps_f
====================
*/
static void R_ReloadLevelTemps_f( const idCmdArgs &args ) {
	if ( tr.primaryWorld == NULL ) {
		return;
	}
	tr.primaryWorld->roomTemperature.Reload();
	common->Printf( "%s\n", fileSystem->ReadFile( TEMP_FILE, NULL ) > 0 ? "leveltemps.txt read" : "no leveltemps.txt" );
}

/*
====================
R_WriteLevelTemps_f

	Never over a file that is there: it holds the rooms the player set
====================
*/
static void R_WriteLevelTemps_f( const idCmdArgs &args ) {
	if ( fileSystem->ReadFile( TEMP_FILE, NULL ) > 0 ) {
		common->Printf( "%s is there already, it stays as it is\n", TEMP_FILE );
		return;
	}
	fileSystem->WriteFile( TEMP_FILE, TEMP_BUILT_IN, sizeof( TEMP_BUILT_IN ) - 1 );
	common->Printf( "wrote %s\n", fileSystem->RelativePathToOSPath( TEMP_FILE, "fs_savepath" ) );
}

/*
====================
R_RoomTemperature_Init
====================
*/
void R_RoomTemperature_Init( void ) {
	cmdSystem->AddCommand( "roomTemp", R_RoomTemp_f, CMD_FL_RENDERER, "prints the temperature of the room you stand in; roomTemp <degrees Celsius> sets it and keeps it in leveltemps.txt, roomTemp clear takes that back" );
	cmdSystem->AddCommand( "reloadLevelTemps", R_ReloadLevelTemps_f, CMD_FL_RENDERER, "reads leveltemps.txt again" );
	cmdSystem->AddCommand( "writeLevelTemps", R_WriteLevelTemps_f, CMD_FL_RENDERER, "writes the engine's room temperatures to leveltemps.txt, to change them there" );
}

/*
====================
R_RoomTemperature_Shutdown

	The blocks hold dictionaries, whose strings live in a pool that is gone by the time static objects are destroyed.
====================
*/
void R_RoomTemperature_Shutdown( void ) {
	tempBlocks.Clear();
	tempFile.Clear();
}

/*
====================
R_RoomTemperature_Visor

	The visor is a thing with a temperature of its own that follows the room's slowly. Ice grows on it while it is below
	freezing, and it fogs up for a few seconds when it comes out of the cold into warm air, like glasses do. In the cold
	every breath fogs it a little. The two cvars belong to the visor layer and are missing in a build without it.
====================
*/
void R_RoomTemperature_Visor( float celsius, int time ) {
	static float	visor = ROOM_TEMP_MILD, frost, mist;
	static int		lastTime;
	static idCVar *	frostVar, *mistVar;
	static bool		looked;

	if ( !looked ) {
		looked = true;
		frostVar = cvarSystem->Find( "r_vkVisorFrost" );
		mistVar = cvarSystem->Find( "r_vkVisorMist" );
	}
	if ( frostVar == NULL && mistVar == NULL ) {
		return;
	}
	const float dt = idMath::ClampFloat( 0.0f, 0.25f, ( time - lastTime ) * 0.001f );
	// another level or a loaded game: nothing carries over
	if ( time < lastTime || time - lastTime > 2000 ) {
		visor = celsius;
		frost = mist = 0.0f;
	}
	lastTime = time;

	const float before = visor;
	visor += ( celsius - visor ) * ( 1.0f - idMath::Exp( -dt / 12.0f ) );
	const float wanted = idMath::ClampFloat( 0.0f, 1.0f, ( ROOM_TEMP_FROST - visor ) / 20.0f );
	frost += ( wanted - frost ) * ( 1.0f - idMath::Exp( -dt / ( wanted > frost ? 10.0f : 4.0f ) ) );
	// warm, damp air on cold glass
	const float fogging = before < 8.0f && celsius > before + 10.0f ? idMath::ClampFloat( 0.0f, 1.0f, ( celsius - before ) / 25.0f ) : 0.0f;
	mist += ( fogging - mist ) * ( 1.0f - idMath::Exp( -dt / ( fogging > mist ? 0.8f : 3.0f ) ) );
	// one breath every four seconds, as the game's breath of the player at rest
	const float breath = celsius < ROOM_TEMP_BREATH ? 0.12f * Square( Max( 0.0f, idMath::Sin( time * 0.001f * idMath::TWO_PI / 4.0f ) ) ) : 0.0f;

	if ( frostVar != NULL ) {
		frostVar->SetFloat( r_vkRoomTemperature.GetBool() ? frost : 0.0f );
	}
	if ( mistVar != NULL ) {
		mistVar->SetFloat( r_vkRoomTemperature.GetBool() ? Max( mist, breath ) : 0.0f );
	}
}
