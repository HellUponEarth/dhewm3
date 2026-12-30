/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __GAME_PROPMATERIAL_H__
#define __GAME_PROPMATERIAL_H__

/*
===============================================================================

	Prop Material

	What a thing is made of, for all that depends on it: how it breaks, whether
	it burns, whether it dents. There is one answer for all of them, so wood that
	splinters is also wood that catches fire.

	id's levels hardly say it. Boxes and paper have a surface type, a few hell
	textures are wood, and nearly all the rest has none. So the name of the model
	or the material decides, see words[] in PropMaterial.cpp. A def or an entity
	in a level overrides all of it with "prop_material" "wood".

===============================================================================
*/

typedef enum {
	PROP_UNKNOWN,		// nothing says it. In a base that is nearly always metal.
	PROP_METAL,
	PROP_WOOD,
	PROP_CARDBOARD,		// and paper
	PROP_CLOTH,			// and upholstery, mattresses, carpets
	PROP_PLASTIC,
	PROP_GLASS,
	PROP_SCREEN,		// monitors and computers
	PROP_STONE,			// rock, concrete, tiles
	PROP_FUEL,			// a barrel full of it, only for entities: its surfaces are metal
	PROP_FLESH,
	PROP_NUM_MATERIALS
} propMaterial_t;

propMaterial_t	PropMaterial( const idMaterial *material );
propMaterial_t	PropMaterial( const idEntity *ent );
const char *	PropMaterialName( propMaterial_t material );

#endif /* !__GAME_PROPMATERIAL_H__ */
