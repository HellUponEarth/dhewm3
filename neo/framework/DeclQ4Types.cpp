/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// parsers for the Quake 4 material type and lip sync decls
// (see DeclQ4Types.h). Written from the retail data files only.

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "renderer/Material.h"

#include "framework/DeclQ4Types.h"
#include "framework/GameProfile.h"

static const int Q4_DECL_LEXER_FLAGS = LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES
	| LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT | LEXFL_NOFATALERRORS;

/*
====================
idDeclMaterialType::Parse
====================
*/
bool idDeclMaterialType::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( Q4_DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	rgb[0] = rgb[1] = rgb[2] = 0;
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "description" ) ) {
			src.ReadToken( &token );
			description = token;
		} else if ( !token.Icmp( "rgb" ) ) {
			for ( int i = 0; i < 3; i++ ) {
				if ( i > 0 ) {
					src.ExpectTokenString( "," );
				}
				rgb[i] = idMath::ClampInt( 0, 255, src.ParseInt() );
			}
		} else {
			src.Warning( "materialType '%s': unknown key '%s'", GetName(), token.c_str() );
			src.SkipRestOfLine();
		}
	}
	if ( src.HadError() ) {
		MakeDefault();
		return false;
	}
	return true;
}

/*
====================
idDeclMaterialType::FreeData
====================
*/
void idDeclMaterialType::FreeData( void ) {
	description.Clear();
	rgb[0] = rgb[1] = rgb[2] = 0;
}

/*
====================
idDeclLipSync::Parse
====================
*/
bool idDeclLipSync::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token, language;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( Q4_DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "description" ) ) {
			src.ReadToken( &token );
			description = token;
		} else if ( !token.Icmp( "text" ) ) {
			src.ReadToken( &token );
			this->text = token;
		} else if ( !token.Icmp( "visemes" ) ) {
			src.ReadToken( &language );
			src.ReadToken( &token );
			languages.Append( language );
			visemes.Append( token );
		} else {
			src.Warning( "lipSync '%s': unknown key '%s'", GetName(), token.c_str() );
			src.SkipRestOfLine();
		}
	}
	if ( src.HadError() ) {
		MakeDefault();
		return false;
	}
	return true;
}

/*
====================
idDeclLipSync::FreeData
====================
*/
void idDeclLipSync::FreeData( void ) {
	description.Clear();
	text.Clear();
	languages.Clear();
	visemes.Clear();
}

/*
====================
idDeclLipSync::GetVisemes
====================
*/
const char *idDeclLipSync::GetVisemes( const char *language ) const {
	for ( int i = 0; i < languages.Num(); i++ ) {
		if ( !languages[i].Icmp( language ) ) {
			return visemes[i].c_str();
		}
	}
	for ( int i = 0; i < languages.Num(); i++ ) {
		if ( !languages[i].Icmp( "english" ) ) {
			return visemes[i].c_str();
		}
	}
	return "";
}

/*
====================
PB_ReadFloats
====================
*/
static bool PB_ReadFloats( idLexer &src, float *out, int count ) {
	for ( int i = 0; i < count; i++ ) {
		if ( i > 0 && !src.ExpectTokenString( "," ) ) {
			return false;
		}
		out[i] = src.ParseFloat();
	}
	return !src.HadError();
}

/*
====================
idDeclPlayback::Parse
====================
*/
bool idDeclPlayback::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( Q4_DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	origin.Zero();
	frameRate = 15.0f;
	frames.Clear();

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "sequence" ) ) {
			src.ExpectTokenString( "{" );
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "origin" ) ) {
					PB_ReadFloats( src, origin.ToFloatPtr(), 3 );
				} else if ( !token.Icmp( "frameRate" ) ) {
					frameRate = src.ParseFloat();
				} else {
					src.Warning( "playback '%s': unknown sequence key '%s'", GetName(), token.c_str() );
					src.SkipRestOfLine();
				}
			}
		} else if ( !token.Icmp( "data" ) ) {
			src.ExpectTokenString( "{" );
			q4PlaybackFrame_t current;
			current.flags = 0;
			current.position.Zero();
			current.viewAngles.Zero();
			current.rotation.Zero();
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( token != "{" ) {
					src.Error( "playback '%s': expected '{' for a frame, found '%s'", GetName(), token.c_str() );
					break;
				}
				current.flags = 0;
				while ( src.ReadToken( &token ) && token != "}" ) {
					if ( !token.Icmp( "pos" ) ) {
						PB_ReadFloats( src, current.position.ToFloatPtr(), 3 );
						current.flags |= PBF_POSITION;
					} else if ( !token.Icmp( "ang" ) ) {
						PB_ReadFloats( src, current.viewAngles.ToFloatPtr(), 2 );
						current.flags |= PBF_VIEWANGLES;
					} else if ( !token.Icmp( "rotate" ) ) {
						PB_ReadFloats( src, current.rotation.ToFloatPtr(), 3 );
						current.flags |= PBF_ROTATION;
					} else {
						src.Warning( "playback '%s': unknown frame key '%s'", GetName(), token.c_str() );
					}
				}
				frames.Append( current );
			}
		} else {
			src.Warning( "playback '%s': unknown key '%s'", GetName(), token.c_str() );
			src.SkipBracedSection( false );
		}
	}
	if ( frameRate <= 0.0f ) {
		frameRate = 15.0f;
	}
	if ( src.HadError() ) {
		MakeDefault();
		return false;
	}
	return true;
}

/*
====================
idDeclPlayback::FreeData
====================
*/
void idDeclPlayback::FreeData( void ) {
	origin.Zero();
	frameRate = 15.0f;
	frames.Clear();
}

/*
====================
idDeclPlayback::GetFrameAtTime
====================
*/
void idDeclPlayback::GetFrameAtTime( int timeMS, q4PlaybackFrame_t &out ) const {
	if ( frames.Num() == 0 ) {
		out.flags = 0;
		out.position.Zero();
		out.viewAngles.Zero();
		out.rotation.Zero();
		return;
	}
	const float f = Max( 0, timeMS ) * frameRate / 1000.0f;
	const int i = idMath::FtoiFast( idMath::Floor( f ) );
	if ( i >= frames.Num() - 1 ) {
		out = frames[frames.Num() - 1];
		return;
	}
	const float lerp = f - i;
	const q4PlaybackFrame_t &a = frames[i];
	const q4PlaybackFrame_t &b = frames[i + 1];
	out.flags = a.flags;
	out.position.Lerp( a.position, b.position, lerp );
	out.viewAngles = a.viewAngles + ( b.viewAngles - a.viewAngles ) * lerp;
	out.rotation = a.rotation + ( b.rotation - a.rotation ) * lerp;
}

/*
====================
Material type side table
====================
*/
typedef struct {
	const idMaterial *	material;
	idStr				typeName;
	idStr				typeImage;
} q4MaterialTypeInfo_t;

static idList<q4MaterialTypeInfo_t> q4MaterialTypes;

// hashed by material pointer: the game asks for every impact and footstep
static idHashIndex q4MaterialTypeHash;

/*
====================
Q4_MaterialTypeKey
====================
*/
static int Q4_MaterialTypeKey( const idMaterial *material ) {
	return static_cast<int>( reinterpret_cast<uintptr_t>( material ) >> 4 );
}

/*
====================
Q4_FindMaterialTypeInfo
====================
*/
static int Q4_FindMaterialTypeInfo( const idMaterial *material ) {
	const int key = Q4_MaterialTypeKey( material );
	for ( int i = q4MaterialTypeHash.First( key ); i != -1; i = q4MaterialTypeHash.Next( i ) ) {
		if ( q4MaterialTypes[i].material == material ) {
			return i;
		}
	}
	return -1;
}

/*
====================
Q4_SetMaterialTypeInfo
====================
*/
void Q4_SetMaterialTypeInfo( const idMaterial *material, const char *typeName, const char *typeImage ) {
	int index = Q4_FindMaterialTypeInfo( material );
	// a reparsed material without either key clears its old entry (entries are never removed,
	// which keeps the hash indices valid)
	if ( ( typeName == NULL || !typeName[0] ) && ( typeImage == NULL || !typeImage[0] ) ) {
		if ( index >= 0 ) {
			q4MaterialTypes[index].typeName.Clear();
			q4MaterialTypes[index].typeImage.Clear();
		}
		return;
	}
	if ( index < 0 ) {
		index = q4MaterialTypes.Num();
		q4MaterialTypes.Append( q4MaterialTypeInfo_t() );
		q4MaterialTypes[index].material = material;
		q4MaterialTypeHash.Add( Q4_MaterialTypeKey( material ), index );
	}
	q4MaterialTypes[index].typeName = typeName ? typeName : "";
	q4MaterialTypes[index].typeImage = typeImage ? typeImage : "";
}

/*
====================
Q4_GetMaterialType
====================
*/
const idDeclMaterialType *Q4_GetMaterialType( const idMaterial *material ) {
	const int index = Q4_FindMaterialTypeInfo( material );
	if ( index < 0 || !q4MaterialTypes[index].typeName.Length() ) {
		return NULL;
	}
	// looked up on use, so material types may be parsed after the materials that name them
	return static_cast<const idDeclMaterialType *>( declManager->FindType( DECL_Q4_MATERIALTYPE, q4MaterialTypes[index].typeName, false ) );
}

/*
====================
Q4_GetMaterialTypeImage
====================
*/
const char *Q4_GetMaterialTypeImage( const idMaterial *material ) {
	const int index = Q4_FindMaterialTypeInfo( material );
	return index < 0 ? "" : q4MaterialTypes[index].typeImage.c_str();
}

/*
====================
Q4_GetMaterialTypeName
====================
*/
const char *Q4_GetMaterialTypeName( const idMaterial *material ) {
	const int index = Q4_FindMaterialTypeInfo( material );
	return index < 0 ? "" : q4MaterialTypes[index].typeName.c_str();
}

/*
====================
DeclQ4Types_Register
====================
*/
static const q4MaterialsExtension_t q4MaterialsExtension = {
	Q4_GetMaterialType,
	Q4_GetMaterialTypeImage
};

/*
====================
DeclQ4Types_Register
====================
*/
void DeclQ4Types_Register( idDeclManager *manager ) {
	Com_RegisterEngineExtension( Q4_MATERIALS_EXTENSION, Q4_MATERIALS_VERSION, const_cast<q4MaterialsExtension_t *>( &q4MaterialsExtension ) );
	manager->RegisterDeclType( "materialType", DECL_Q4_MATERIALTYPE, idDeclAllocator<idDeclMaterialType> );
	manager->RegisterDeclType( "lipSync", DECL_Q4_LIPSYNC, idDeclAllocator<idDeclLipSync> );
	manager->RegisterDeclFolder( "materials/types", ".mtt", DECL_Q4_MATERIALTYPE );
	manager->RegisterDeclFolder( "lipsync", ".lipsync", DECL_Q4_LIPSYNC );
	manager->RegisterDeclType( "playback", DECL_Q4_PLAYBACK, idDeclAllocator<idDeclPlayback> );
	// playbacks sit in subfolders (playbacks/fighter/...), and decl folders are not recursive
	idStrList dirs;
	idFileList *files = fileSystem->ListFilesTree( "playbacks", ".playback", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idStr dir = files->GetFile( i );
		dir.StripFilename();
		if ( dir.Length() && dirs.FindIndex( dir ) < 0 ) {
			dirs.Append( dir );
		}
	}
	fileSystem->FreeFileList( files );
	if ( dirs.FindIndex( "playbacks" ) < 0 ) {
		dirs.Insert( "playbacks" );
	}
	for ( int i = 0; i < dirs.Num(); i++ ) {
		manager->RegisterDeclFolder( dirs[i], ".playback", DECL_Q4_PLAYBACK );
	}
}

