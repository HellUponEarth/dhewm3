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

// Code Modification - Quake 4 Support: Whole file is new. See framework/DeclGuide.h.

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "idlib/containers/HashIndex.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"

#include "framework/DeclGuide.h"

static const int GUIDE_FILE_LEXER_FLAGS = LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES;
static const int GUIDE_MAX_PARMS = 20;		// the most parameters a shipped guide uses is well below this

typedef struct {
	idStr		name;
	idStrList	parms;
	idStr		body;		// "{ ... }" for guide, the inside of the braces for inlineGuide
} declGuide_t;

static idList<declGuide_t>	guides;
static idHashIndex			guideHash;

void DeclGuide_Clear( void ) {
	guides.Clear();
	guideHash.Clear();
}

static const declGuide_t *FindGuide( const char *name ) {
	const int key = guideHash.GenerateKey( name, false );
	for ( int i = guideHash.First( key ); i != -1; i = guideHash.Next( i ) ) {
		if ( guides[i].name.Icmp( name ) == 0 ) {
			return &guides[i];
		}
	}
	return NULL;
}

// Parses "<name>( p1, p2 ) { body }" after the guide / inlineGuide keyword.
static bool ParseGuideDefinition( idLexer &src, bool isInline ) {
	idToken token;
	declGuide_t guide;

	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	guide.name = token;
	if ( !src.ExpectTokenString( "(" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) && token != ")" ) {
		if ( token == "," ) {
			continue;
		}
		if ( guide.parms.Num() >= GUIDE_MAX_PARMS ) {
			src.Warning( "guide '%s' has more than %d parameters", guide.name.c_str(), GUIDE_MAX_PARMS );
			continue;
		}
		guide.parms.Append( token );
	}
	src.ParseBracedSectionExact( guide.body, -1 );

	if ( isInline ) {
		// an inline guide is pasted into another decl body, so its own braces must go
		const int open = guide.body.Find( '{' );
		const int close = guide.body.Last( '}' );
		if ( open >= 0 && close > open ) {
			guide.body = guide.body.Mid( open + 1, close - open - 1 );
		}
	}

	// a later definition replaces an earlier one with the same name
	const declGuide_t *existing = FindGuide( guide.name );
	if ( existing ) {
		guides[ existing - guides.Ptr() ] = guide;
	} else {
		guideHash.Add( guideHash.GenerateKey( guide.name, false ), guides.Append( guide ) );
	}
	return true;
}

void DeclGuide_LoadAll( void ) {
	DeclGuide_Clear();

	idFileList *files = fileSystem->ListFiles( "guides", ".guide", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idStr path = "guides/";
		path += files->GetFile( i );

		idLexer src( GUIDE_FILE_LEXER_FLAGS );
		if ( !src.LoadFile( path ) ) {
			common->Warning( "couldn't load guide file %s", path.c_str() );
			continue;
		}
		idToken token;
		while ( src.ReadToken( &token ) ) {
			if ( token.Icmp( "guide" ) == 0 ) {
				ParseGuideDefinition( src, false );
			} else if ( token.Icmp( "inlineGuide" ) == 0 ) {
				ParseGuideDefinition( src, true );
			}
		}
	}
	fileSystem->FreeFileList( files );
	common->Printf( "%d decl guides loaded\n", guides.Num() );
}

// Reads "<guideName>( a, b )" from src and builds the guide's text with the arguments filled in.
static bool EvaluateGuide( idLexer &src, idStr &out ) {
	idToken guideName, token;
	if ( !src.ReadToken( &guideName ) ) {
		return false;
	}
	idStrList args;
	if ( !src.ExpectTokenString( "(" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) && token != ")" ) {
		if ( token != "," ) {
			args.Append( token );
		}
	}

	const declGuide_t *guide = FindGuide( guideName );
	if ( guide == NULL ) {
		src.Warning( "unknown guide '%s'", guideName.c_str() );
		return false;
	}
	if ( args.Num() != guide->parms.Num() ) {
		src.Warning( "guide '%s' takes %d arguments, got %d", guideName.c_str(), guide->parms.Num(), args.Num() );
		return false;
	}

	out = guide->body;
	for ( int i = 0; i < guide->parms.Num(); i++ ) {
		const idStr &parm = guide->parms[i];
		if ( parm.Length() == 0 ) {
			continue;
		}
		idStr expanded;
		int pos = 0;
		for ( int hit = out.Find( parm.c_str(), true, pos ); hit >= 0; hit = out.Find( parm.c_str(), true, pos ) ) {
			expanded.Append( out.Mid( pos, hit - pos ) );
			expanded.Append( args[i] );
			pos = hit + parm.Length();
		}
		expanded.Append( out.Mid( pos, out.Length() - pos ) );
		out = expanded;
	}
	return true;
}

bool DeclGuide_ExpandCall( idLexer &src, idStr &body ) {
	return EvaluateGuide( src, body );
}

bool DeclGuide_ExpandInline( idStr &text, const char *sourceName ) {
	if ( text.Find( "inlineGuide", false ) < 0 ) {
		return true;
	}

	// work on a copy so a failure leaves the decl text as it was
	idStr result = text;
	idLexer src( DECL_LEXER_FLAGS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	if ( !src.LoadMemory( text.c_str(), text.Length(), sourceName ) ) {
		return false;
	}

	idToken token;
	int shift = 0;	// result is longer/shorter than text by this much before the current position
	while ( true ) {
		const int start = src.GetFileOffset();
		if ( !src.ReadToken( &token ) ) {
			break;
		}
		if ( token.Icmp( "inlineGuide" ) != 0 ) {
			continue;
		}
		// GetFileOffset() before the read includes the whitespace in front of the keyword,
		// which is kept; the call starts at the keyword itself.
		const int callStart = text.Find( "inlineGuide", false, start );
		idStr expanded;
		if ( callStart < 0 || !EvaluateGuide( src, expanded ) ) {
			common->Warning( "bad inlineGuide in '%s'", sourceName );
			return false;
		}
		const int callEnd = src.GetFileOffset();
		result = result.Left( callStart + shift ) + expanded + result.Mid( callEnd + shift, result.Length() - callEnd - shift );
		shift += expanded.Length() - ( callEnd - callStart );
	}
	text = result;
	return true;
}

// End of Code Modification - Quake 4 Support
