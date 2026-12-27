/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Quake 4 Support: Whole file is new.
#ifndef __DECLGUIDE_H__
#define __DECLGUIDE_H__

/*
===============================================================================

	Decl guides (Quake 4 data)

	Quake 4 writes most of its materials through templates kept in guides/<file>.guide:

		guide generic_shader( TEXTURE, SPEC ) { ...TEXTURE..., ...SPEC... }
		inlineGuide decal_stage( IMAGE ) { { blend blend map IMAGE } }

	and uses them in decl files either as a whole decl

		guide material textures/base/wall generic_shader( textures/base/wall, _white )
		guide textures/base/wall generic_shader( ... )		(type from the folder)

	or inside a decl body

		material textures/foo { inlineGuide decal_stage( textures/foo_d ) }

	A guide is expanded by replacing each parameter name in its body with the
	matching argument as plain text, parameter by parameter in declaration order,
	which is how the shipped data expects it. An inlineGuide's body is pasted
	without its outer braces.

	Only used under the quake4 game profile; Doom 3 decl parsing never calls it.

===============================================================================
*/

class idLexer;
class idStr;

// (Re)reads every guides/*.guide file. Called before the decl folders are parsed.
void	DeclGuide_LoadAll( void );
void	DeclGuide_Clear( void );

// src is positioned on the guide name of a "guide [type] <name> <guideName>( args )" decl.
// Consumes the guide call and returns the expanded "{ ... }" body in body.
bool	DeclGuide_ExpandCall( idLexer &src, idStr &body );

// Replaces every "inlineGuide <guideName>( args )" in text with the guide's body.
// Returns false (text unchanged) on a missing guide or bad call.
bool	DeclGuide_ExpandInline( idStr &text, const char *sourceName );

#endif /* !__DECLGUIDE_H__ */
// End of Code Modification - Quake 4 Support
