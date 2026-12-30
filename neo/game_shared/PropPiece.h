/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_PROPPIECE_H__
#define __GAME_PROPPIECE_H__

#include "GlassBits.h"

/*
===============================================================================

	Prop Piece

	What an idDebris looks like when it is a piece of something that broke, and
	not a model from the disk. Either one solid piece that tumbles, or a heap of
	small bits (GlassBits.h) that fly on their own. PropBreak.cpp cuts them.

===============================================================================
*/

class idPropPiece {
public:
	typedef struct piecePart_s {
		const idMaterial *		material;
		idList<idDrawVert>		verts;				// only place, texture and normal count
		idList<int>				indexes;
	} piecePart_t;

	idList<piecePart_t *>		parts;
	idGlassBits					bits;
	const idMaterial *			bitMaterial;		// NULL = there are none
	idRandom2					random;

								idPropPiece( void );
								~idPropPiece( void );

	bool						HasBits( void ) const { return bitMaterial != NULL; }
	piecePart_t *				PartFor( const idMaterial *material );
								// a corner that is there already is used again
	static int					AddVert( piecePart_t *part, idHashIndex &hash, const idDrawVert &v );

	idBounds					GetBounds( void ) const;
	void						FillModel( idRenderModel *model ) const;

	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile );
};

#endif /* !__GAME_PROPPIECE_H__ */
