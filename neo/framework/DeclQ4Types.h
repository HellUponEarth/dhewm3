/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// the two small Quake 4 decl types the engine itself needs,
// written from the retail files (materials/types/*.mtt, lipsync/*.lipsync):
//   materialType <name> { description "<text>" rgb r,g,b }
//   lipSync <name> { description "<text>" text "#str_..." visemes "<language>" "<viseme string>" ... }
//   playback <name> { sequence { origin x,y,z frameRate f } data { { pos x,y,z } { ang p,y } { rotate p,y,r } { } ... } }
// Materials point at a material type ("materialType <name>") or at an image whose pixel colours
// match the rgb of a type ("materialImage <image>"); the game uses both for impact effects.

#ifndef __DECLQ4TYPES_H__
#define __DECLQ4TYPES_H__

#include "idlib/Str.h"
#include "idlib/containers/StrList.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Angles.h"
#include "framework/DeclManager.h"

class idMaterial;

// see DeclEffect.h for the slot plan (Quake 4 owns 15-19 and 24-27)
const declType_t DECL_Q4_MATERIALTYPE = static_cast<declType_t>( 16 );
const declType_t DECL_Q4_LIPSYNC = static_cast<declType_t>( 17 );
const declType_t DECL_Q4_PLAYBACK = static_cast<declType_t>( 18 );

/*
===============================================================================

	idDeclMaterialType

	What a surface is made of in Quake 4, for the sounds and effects of a hit.

===============================================================================
*/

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

/*
===============================================================================

	idDeclLipSync

	The mouth shapes of one line of speech in Quake 4.

===============================================================================
*/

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
	// virtual so a game DLL can call it through the object (the game cannot link engine methods)
	virtual const char *	GetVisemes( const char *language ) const;
	int						GetNumLanguages( void ) const { return languages.Num(); }
	const char *			GetLanguage( int index ) const { return languages[index].c_str(); }

private:
	idStr					description;
	idStr					text;
	idStrList				languages;
	idStrList				visemes;
};

// one recorded frame of a playback; values missing from a frame carry over from the frame before
typedef struct {
	int						flags;			// PBF_* bits set for values written in this very frame
	idVec3					position;		// "pos"
	idVec2					viewAngles;		// "ang" pitch, yaw
	idAngles				rotation;		// "rotate" pitch, yaw, roll
} q4PlaybackFrame_t;

enum {
	PBF_POSITION			= 1,
	PBF_VIEWANGLES			= 2,
	PBF_ROTATION			= 4
};

/*
===============================================================================

	idDeclPlayback

	A recorded path of view positions and angles in Quake 4.

===============================================================================
*/

class idDeclPlayback : public idDecl {
public:
	virtual size_t				Size( void ) const { return sizeof( idDeclPlayback ); }
	virtual const char *		DefaultDefinition( void ) const { return "{ sequence { frameRate 15 } data { } }"; }
	virtual bool				Parse( const char *text, const int textLength );
	virtual void				FreeData( void );

	const idVec3 &				GetOrigin( void ) const { return origin; }
	float						GetFrameRate( void ) const { return frameRate; }
	int							GetNumFrames( void ) const { return frames.Num(); }
	// length in milliseconds
	int							GetDuration( void ) const { return idMath::FtoiFast( frames.Num() * 1000.0f / frameRate ); }	// inline: called from the game DLL
	// frame values with earlier frames carried forward; flags tell what this frame itself wrote
	const q4PlaybackFrame_t &	GetFrame( int index ) const { return frames[ idMath::ClampInt( 0, frames.Num() - 1, index ) ]; }
	// linear blend between the frames around a time in milliseconds from the start
	virtual void				GetFrameAtTime( int timeMS, q4PlaybackFrame_t &out ) const;	// virtual: called from the game DLL

private:
	idVec3						origin;
	float						frameRate;
	idList<q4PlaybackFrame_t>	frames;
};

// registers the decl types and their folders; called by the decl manager under the Quake 4 profile
void DeclQ4Types_Register( idDeclManager *manager );

// material type data read from "materialType" / "materialImage" in a material. Kept beside
// idMaterial instead of inside it so the class layout stays the one game DLLs were built with.
void						Q4_SetMaterialTypeInfo( const idMaterial *material, const char *typeName, const char *typeImage );
const idDeclMaterialType *	Q4_GetMaterialType( const idMaterial *material );
const char *				Q4_GetMaterialTypeImage( const idMaterial *material );
const char *				Q4_GetMaterialTypeName( const idMaterial *material );

// the game library reads the material type side table through this engine extension
#define Q4_MATERIALS_EXTENSION		"quake4.materials"
#define Q4_MATERIALS_VERSION		1
typedef struct {
	const idDeclMaterialType *	( *GetMaterialType )( const idMaterial *material );
	const char *				( *GetMaterialTypeImage )( const idMaterial *material );
} q4MaterialsExtension_t;

#endif // !__DECLQ4TYPES_H__

