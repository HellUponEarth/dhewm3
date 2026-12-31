/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "gamesys/SysCvar.h"
#include "script/Script_Program.h"
#include "Game_local.h"

/*
	Everything that stands in the map file is loaded with the level. What a script spawns later was
	loaded in the middle of the fight instead: the model, animations, sounds and textures of a monster
	take a third of a second. Here the scripts that the level can run are searched for the names of
	things to spawn. All scripts of the game are compiled for every level, so only the files count
	that the level's entities call or that belong to the script objects in it.
*/

idCVar g_precacheSpawns( "g_precacheSpawns", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "load the monsters and items that the scripts of a level can spawn together with the level, 0 = when they are spawned" );

/*
====================
PrecacheSpawn

	Returns true if the name was that of an entityDef that wasn't loaded yet
====================
*/
static bool PrecacheSpawn( const char *name ) {
	if ( !name || !name[0] ) {
		return false;
	}
	const idDecl *decl = declManager->FindDeclWithoutParsing( DECL_ENTITYDEF, name, false );
	if ( !decl || decl->GetState() != DS_UNPARSED ) {
		return false;
	}
	gameLocal.FindEntityDef( name, false );
	gameLocal.Printf( "precached '%s'\n", name );
	return true;
}

/*
====================
idProgram::PrecacheSpawns
====================
*/
void idProgram::PrecacheSpawns( const idMapFile *map ) {
	if ( !g_precacheSpawns.GetBool() || !map ) {
		return;
	}
	int numSpawns = 0;
	idList<bool> used;
	used.AssureSize( fileList.Num(), false );

	// the level's own script: maps/game/x.script, or id's script/map_x.script, whose functions screens can call as well
	idStr mapName = map->GetName();
	mapName.StripPath();
	mapName.StripFileExtension();
	for ( int i = 0; i < fileList.Num(); i++ ) {
		idStr file = fileList[i];
		file.StripPath();
		file.StripFileExtension();
		used[i] = file.Icmp( mapName ) == 0 || file.Icmp( "map_" + mapName ) == 0;
	}
	for ( int i = 0; i < map->GetNumEntities(); i++ ) {
		const idDict &args = map->GetEntity( i )->epairs;	// those of other skill levels too, that costs next to nothing
		for ( int k = 0; k < args.GetNumKeyVals(); k++ ) {
			const idKeyValue *kv = args.GetKeyVal( k );
			const idStr &value = kv->GetValue();
			if ( kv->GetKey().Icmpn( "call", 4 ) == 0 || value.Find( "::" ) >= 0 ) {
				const function_t *func = FindFunction( value );
				if ( func ) {
					used[func->filenum] = true;
				}
			} else if ( kv->GetKey().Icmp( "name" ) != 0 && kv->GetKey().Icmpn( "target", 6 ) != 0 ) {
				numSpawns += PrecacheSpawn( value ) ? 1 : 0;	// e.g. what a spawner makes
			}
		}
	}

	// a monster can bring a script object that spawns others
	idList<bool> searched;
	searched.AssureSize( fileList.Num(), false );
	bool more = true;
	while ( more ) {
		more = false;
		for ( int i = 0; i < declManager->GetNumDecls( DECL_ENTITYDEF ); i++ ) {
			const idDecl *decl = declManager->DeclByIndex( DECL_ENTITYDEF, i, false );
			if ( decl->GetState() != DS_PARSED ) {
				continue;
			}
			const idDict &dict = static_cast<const idDeclEntityDef *>( decl )->dict;
			// CacheDictionaryMedia takes everything called def_ for an entityDef, but a head is a model
			const char *head = dict.GetString( "def_head" );
			if ( head[0] ) {
				declManager->FindType( DECL_MODELDEF, head, false );
			}
			const char *object = dict.GetString( "scriptobject" );
			for ( const idTypeDef *type = object[0] ? FindType( object ) : NULL; type && type->Inherits( &type_object ); type = type->SuperClass() ) {
				for ( int f = 0; f < type->NumFunctions(); f++ ) {
					used[type->GetFunction( f )->filenum] = true;
				}
			}
		}
		for ( int i = 0; i < functions.Num(); i++ ) {
			const function_t &func = functions[i];
			if ( func.eventdef || !used[func.filenum] || searched[func.filenum] ) {
				continue;
			}
			for ( int s = 0; s < func.numStatements; s++ ) {
				const statement_t &statement = statements[func.firstStatement + s];
				const idVarDef *operands[3] = { statement.a, statement.b, statement.c };
				for ( int o = 0; o < 3; o++ ) {
					const idVarDef *def = operands[o];
					if ( def && def->Type() == ev_string && def->initialized == idVarDef::initializedConstant && PrecacheSpawn( def->value.stringPtr ) ) {
						numSpawns++;
						more = true;
					}
				}
			}
		}
		for ( int i = 0; i < used.Num(); i++ ) {
			searched[i] = used[i];
		}
	}
	gameLocal.Printf( "...%d kinds of things that only scripts spawn precached\n", numSpawns );
}
