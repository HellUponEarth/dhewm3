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

	Reads the fonts the original tools made (fontImage_<size>.dat with one or more pictures of letters) in three sizes.

	Load a font:			idRenderSystemLocal::RegisterFont
	Draw text:				ui/DeviceContext.cpp

===============================================================================
*/

#include "sys/platform.h"

#include "renderer/tr_local.h"
#include "framework/GameProfile.h" // Code Modification - Quake 4 Support

#define FILESIZE_fontInfo_t (20548)

static int fdOffset;
static byte	*fdFile;

/*
============
readInt
============
*/
int readInt( void ) {
	int i = fdFile[fdOffset]+(fdFile[fdOffset+1]<<8)+(fdFile[fdOffset+2]<<16)+(fdFile[fdOffset+3]<<24);
	fdOffset += 4;
	return i;
}

/*
============
readFloat
============
*/
float readFloat( void ) {
	float f;
	memcpy(&f, &fdFile[fdOffset], sizeof(float));
	fdOffset += sizeof(float);
	return LittleFloat(f);
}

// Code Modification - Quake 4 Support: Quake 4 ships its fonts as fonts/<lang>/<name>_<size>.fontdat
// next to a <name>_<size> texture, instead of Doom 3's fonts/<lang>/<name>/fontImage_<size>.dat.
// Layout read from the retail files: 256 glyphs of 9 floats (width, height, advance, left
// offset, top above the baseline, s, t, s2, t2), then the point size and three font metrics.
// The left offset has no field in glyphInfo_t; it is kept in the unused "pitch" field and
// applied by idDeviceContext when drawing under the Quake 4 profile.
static const int Q4_FONTDAT_SIZE = GLYPHS_PER_FONT * 9 * 4 + 5 * 4;

/*
====================
Q4_LoadFontDat
====================
*/
static bool Q4_LoadFontDat( const char *fontName, int pointSize, fontInfo_t *outFont, int &maxWidth, int &maxHeight ) {
	idStr baseName = fontName;
	// the default font is registered as plain "fonts/<lang>": Quake 4 has no such font, so use
	// the one its menus use most
	if ( baseName.Find( '/' ) == baseName.Last( '/' ) ) {
		baseName += "/chain";
	}
	idStr fileName = va( "%s_%i.fontdat", baseName.c_str(), pointSize );
	void *data = NULL;
	int len = fileSystem->ReadFile( fileName, &data );
	if ( len != Q4_FONTDAT_SIZE || data == NULL ) {
		if ( data ) {
			fileSystem->FreeFile( data );
		}
		return false;
	}
	idStr::Copynz( outFont->name, fileName, sizeof( outFont->name ) );
	idStr materialName = va( "%s_%i", baseName.c_str(), pointSize );
	const idMaterial *mat = declManager->FindMaterial( materialName );
	if ( mat ) {
		mat->SetSort( SS_GUI );
	}
	fdFile = reinterpret_cast<unsigned char*>( data );
	fdOffset = 0;
	maxWidth = maxHeight = 0;
	for ( int i = 0; i < GLYPHS_PER_FONT; i++ ) {
		glyphInfo_t &g = outFont->glyphs[i];
		float w = readFloat();
		float h = readFloat();
		float advance = readFloat();
		float left = readFloat();
		float top = readFloat();
		g.s = readFloat();
		g.t = readFloat();
		g.s2 = readFloat();
		g.t2 = readFloat();
		g.imageWidth = idMath::FtoiFast( w + 0.5f );
		g.imageHeight = idMath::FtoiFast( h + 0.5f );
		g.height = g.imageHeight;
		g.top = idMath::FtoiFast( top + 0.5f );
		g.bottom = g.imageHeight - g.top;
		g.xSkip = idMath::FtoiFast( advance + 0.5f );
		g.pitch = idMath::FtoiFast( left + ( left >= 0.0f ? 0.5f : -0.5f ) );
		g.glyph = mat;
		idStr::Copynz( g.shaderName, materialName.Right( Min( materialName.Length(), 31 ) ), sizeof( g.shaderName ) );
		maxHeight = Max( maxHeight, g.height );
		maxWidth = Max( maxWidth, g.xSkip );
	}
	// same convention as Doom 3: gui text scales are relative to a 48 point font
	outFont->glyphScale = 48.0f / pointSize;
	fileSystem->FreeFile( data );
	return true;
}
// End of Code Modification - Quake 4 Support

/*
============
RegisterFont

Loads 3 point sizes, 12, 24, and 48
============
*/
bool idRenderSystemLocal::RegisterFont( const char *fontName, fontInfoEx_t &font ) {
	assert( sizeof( float ) == 4 && "if this is false, readFloat() won't work" );

	memset( &font, 0, sizeof( font ) );

	const struct {
		int			pointSize;
		fontInfo_t *info;
		int *		maxWidth;
		int *		maxHeight;
	} sizes[3] = {
		{ 12, &font.fontInfoSmall,	&font.maxWidthSmall,	&font.maxHeightSmall },
		{ 24, &font.fontInfoMedium,	&font.maxWidthMedium,	&font.maxHeightMedium },
		{ 48, &font.fontInfoLarge,	&font.maxWidthLarge,	&font.maxHeightLarge }
	};

	for ( int size = 0; size < 3; size++ ) {
		const int	pointSize = sizes[size].pointSize;
		fontInfo_t *outFont = sizes[size].info;
		char		name[1024];
		void *		faceData;
		ID_TIME_T	ftime;
		int			mw = 0, mh = 0;

		idStr::snPrintf( name, sizeof( name ), "%s/fontImage_%i.dat", fontName, pointSize );
		idStr::Copynz( outFont->name, name, sizeof( outFont->name ) );

		if ( fileSystem->ReadFile( name, NULL, &ftime ) != FILESIZE_fontInfo_t ) {
			// Code Modification - Quake 4 Support: fall back to Quake 4's .fontdat layout
			if ( Com_IsQuake4() && Q4_LoadFontDat( fontName, pointSize, outFont, mw, mh ) ) {
				*sizes[size].maxWidth = mw;
				*sizes[size].maxHeight = mh;
				continue;
			}
			// End of Code Modification - Quake 4 Support
			common->Warning( "RegisterFont: couldn't find font: '%s'", name );
			return false;
		}

		fileSystem->ReadFile( name, &faceData, &ftime );
		fdOffset = 0;
		fdFile = reinterpret_cast<unsigned char *>( faceData );
		for ( int i = 0; i < GLYPHS_PER_FONT; i++ ) {
			glyphInfo_t &glyph = outFont->glyphs[i];
			glyph.height		= readInt();
			glyph.top			= readInt();
			glyph.bottom		= readInt();
			glyph.pitch			= readInt();
			// Code Modification - Quake 4 Support: pitch holds the glyph's left offset for Quake 4
			// fonts (see Q4_LoadFontDat); Doom 3 format fonts have none
			if ( Com_IsQuake4() ) {
				glyph.pitch = 0;
			}
			// End of Code Modification - Quake 4 Support
			glyph.xSkip			= readInt();
			glyph.imageWidth	= readInt();
			glyph.imageHeight	= readInt();
			glyph.s				= readFloat();
			glyph.t				= readFloat();
			glyph.s2			= readFloat();
			glyph.t2			= readFloat();
			readInt();			// the material pointer, which means nothing in a file
			//FIXME: the +6, -6 skips the embedded fonts/
			memcpy( glyph.shaderName, &fdFile[fdOffset + 6], 32 - 6 );
			fdOffset += 32;
		}
		// text scales in the guis are relative to a 48 point font
		outFont->glyphScale = readFloat();

		for ( int i = GLYPH_START; i < GLYPH_END; i++ ) {
			glyphInfo_t &glyph = outFont->glyphs[i];
			idStr::snPrintf( name, sizeof( name ), "%s/%s", fontName, glyph.shaderName );
			glyph.glyph = declManager->FindMaterial( name );
			glyph.glyph->SetSort( SS_GUI );
			mh = Max( mh, glyph.height );
			mw = Max( mw, glyph.xSkip );
		}
		*sizes[size].maxWidth = mw;
		*sizes[size].maxHeight = mh;
		fileSystem->FreeFile( faceData );
	}

	return true;
}
