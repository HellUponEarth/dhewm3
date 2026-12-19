/*
===========================================================================

Dhewm3Enhanced - Quake 4 material type and lip sync declarations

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

// Code Modification - Quake 4 Support: the two small Quake 4 decl types the engine itself needs,
// written from the retail files (materials/types/*.mtt, lipsync/*.lipsync):
//   materialType <name> { description "<text>" rgb r,g,b }
//   lipSync <name> { description "<text>" text "#str_..." visemes "<language>" "<viseme string>" ... }
// Materials point at a material type ("materialType <name>") or at an image whose pixel colours
// match the rgb of a type ("materialImage <image>"); the game uses both for impact effects.

#ifndef __DECLQ4TYPES_H__
#define __DECLQ4TYPES_H__

#include "idlib/Str.h"
#include "idlib/containers/StrList.h"
#include "framework/DeclManager.h"

class idMaterial;

// see DeclEffect.h for the slot plan (Quake 4 owns 15-19 and 24-27)
const declType_t DECL_Q4_MATERIALTYPE = static_cast<declType_t>( 16 );
const declType_t DECL_Q4_LIPSYNC = static_cast<declType_t>( 17 );

class idDeclMaterialType : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclMaterialType ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ rgb 0,0,0 }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	const char *			GetDescription( void ) const { return description.c_str(); }
	// colour that marks this type in a materialImage, 0-255 per channel
	int						GetRed( void ) const { return rgb[0]; }
	int						GetGreen( void ) const { return rgb[1]; }
	int						GetBlue( void ) const { return rgb[2]; }
	int						GetPackedColor( void ) const { return ( rgb[0] << 16 ) | ( rgb[1] << 8 ) | rgb[2]; }

private:
	idStr					description;
	int						rgb[3];
};

class idDeclLipSync : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclLipSync ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	const char *			GetDescription( void ) const { return description.c_str(); }
	// string table id of the spoken line (#str_...)
	const char *			GetText( void ) const { return text.c_str(); }
	// viseme string for a language, falling back to english, or "" when there is none
	const char *			GetVisemes( const char *language ) const;
	int						GetNumLanguages( void ) const { return languages.Num(); }
	const char *			GetLanguage( int index ) const { return languages[index].c_str(); }

private:
	idStr					description;
	idStr					text;
	idStrList				languages;
	idStrList				visemes;
};

// registers both decl types and their folders; called by the decl manager under the Quake 4 profile
void DeclQ4Types_Register( idDeclManager *manager );

// material type data read from "materialType" / "materialImage" in a material. Kept beside
// idMaterial instead of inside it so the class layout stays the one game DLLs were built with.
void						Q4_SetMaterialTypeInfo( const idMaterial *material, const char *typeName, const char *typeImage );
const idDeclMaterialType *	Q4_GetMaterialType( const idMaterial *material );
const char *				Q4_GetMaterialTypeImage( const idMaterial *material );
const char *				Q4_GetMaterialTypeName( const idMaterial *material );

#endif // !__DECLQ4TYPES_H__

// End of Code Modification - Quake 4 Support
