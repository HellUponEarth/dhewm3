/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_PROPBREAK_H__
#define __GAME_PROPBREAK_H__

/*
===============================================================================

	Prop Break

	Props come apart the way their material does (PropMaterial.h): wood splits
	along the grain into planks and splinters, cardboard tears into flaps and
	scraps, plastic and glass burst into shards, rock into lumps. The screen of
	a monitor shatters and goes dark while its case stays, and pipes leak steam
	where they are shot. Metal doesn't break, it bends (WallDamage.h).

	The pieces are cut out of the model that broke, so together they are that
	prop. The larger ones are idDebris with a body, the rest are bits
	(PropPiece.h).

	What a level needs stays whole: see MustStay(). Pieces are never solid, and
	what stood in the way of the player before still does, see BlocksWay().

	To change how much a prop takes, see Toughness(). To change how a material
	breaks, see its row in breakStyles. A new material needs a row there.

===============================================================================
*/

class idDebris;

class idPropBreaker {
public:
	void						Clear( void );
	void						Save( idSaveGame *savefile ) const;
	void						Restore( idRestoreGame *savefile );

	// a shot or a blow. Call it after the damage was done
	void						Hit( const trace_t &collision, const idVec3 &dir, const char *damageDefName, const float damageScale );
	void						Explosion( const idVec3 &origin, const idDict &damageDef, const float damageScale );

	// Breaks it no matter how much it takes. False if it has to stay, or isn't something that breaks
	bool						Break( idEntity *prop, const idVec3 &point, const idVec3 &dir, const float force );

private:
	typedef struct {
		idEntityPtr<idEntity>	prop;
		float					damage;
		idList<idVec3>			hits;		// in the space of the prop, cardboard has holes there
	} wear_t;

	static const int			MAX_HITS = 12;	// remembered of one prop

	idList<wear_t>				worn;		// hit, but not broken yet
	idList< idEntityPtr<idDebris> >	pieces;	// oldest first

	bool						Wear( idEntity *prop, const float damage, const idVec3 *hit = NULL );
	bool						ShatterScreens( idEntity *prop, const idVec3 &point, const float reach, const idVec3 &dir, const float force );
	void						Litter( idDebris *piece );
};

extern idPropBreaker			propBreaker;

ID_INLINE bool PropBreak_Break( idEntity *prop, const idVec3 &point, const idVec3 &dir, const float force ) {
	return propBreaker.Break( prop, point, dir, force );
}

#endif /* !__GAME_PROPBREAK_H__ */
