/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/ModelManager.h"

#include "Entity.h"
#include "Actor.h"
#include "AFEntity.h"
#include "BrittleFracture.h"
#include "Mover.h"
#include "Game_local.h"

#include "Cloth.h"
#include "PropMaterial.h"

// in the order of propMaterial_t
static const char *const names[PROP_NUM_MATERIALS] = { "unknown", "metal", "wood", "cardboard", "cloth", "plastic", "glass", "screen", "stone", "fuel", "flesh" };

typedef struct {
	const char *	text;
	propMaterial_t	material;
	bool			whole;		// not as part of another word: "oil" is in "soil" and "coil"
} propWord_t;

// The first one that is found counts. The folder is part of the name, so the exceptions of a folder come first.
static const propWord_t words[] = {
	{ "p_barrel",		PROP_PLASTIC,	true },		// lies in the folder of the fuel barrels
	{ "fuel_barrel",	PROP_FUEL,		false },
	{ "exp_barrel",		PROP_FUEL,		false },
	{ "gbarrel",		PROP_FUEL,		false },
	{ "fbarrel",		PROP_FUEL,		false },
	{ "oil",			PROP_FUEL,		true },
	{ "metal",			PROP_METAL,		false },
	{ "mattress",		PROP_CLOTH,		false },
	{ "bunkbed",		PROP_CLOTH,		false },
	{ "cot",			PROP_CLOTH,		true },
	{ "couch",			PROP_CLOTH,		false },
	{ "sofa",			PROP_CLOTH,		false },
	{ "modseat",		PROP_CLOTH,		false },
	{ "modarm",			PROP_CLOTH,		false },
	{ "modcorner",		PROP_CLOTH,		false },
	{ "curtain",		PROP_CLOTH,		false },
	{ "canvas",			PROP_CLOTH,		false },
	{ "tarp",			PROP_CLOTH,		true },
	{ "carpet",			PROP_CLOTH,		false },
	{ "flag",			PROP_CLOTH,		true },
	{ "banner",			PROP_CLOTH,		false },
	{ "towel",			PROP_CLOTH,		false },
	{ "blanket",		PROP_CLOTH,		false },
	{ "pillow",			PROP_CLOTH,		false },
	{ "tbox",			PROP_CARDBOARD,	true },
	{ "carton",			PROP_CARDBOARD,	false },
	{ "cardboard",		PROP_CARDBOARD,	false },
	{ "paper",			PROP_CARDBOARD,	true },
	{ "paperwad",		PROP_CARDBOARD,	false },
	{ "lunchbag",		PROP_CARDBOARD,	false },
	{ "binder",			PROP_CARDBOARD,	false },
	{ "book",			PROP_CARDBOARD,	true },
	{ "wood",			PROP_WOOD,		false },
	{ "plank",			PROP_WOOD,		true },
	{ "boards",			PROP_WOOD,		true },
	{ "bark",			PROP_WOOD,		true },
	{ "pallet",			PROP_WOOD,		true },
	{ "monitor",		PROP_SCREEN,	false },
	{ "laptop",			PROP_SCREEN,	false },
	{ "deskcomp",		PROP_SCREEN,	false },
	{ "arcade_machine",	PROP_SCREEN,	false },
	{ "infokiosk",		PROP_SCREEN,	false },
	{ "plastic",		PROP_PLASTIC,	false },
	{ "keyboard",		PROP_PLASTIC,	false },
	{ "foamcup",		PROP_PLASTIC,	false },
	{ "phone",			PROP_PLASTIC,	true },
	{ "glass",			PROP_GLASS,		false },
	{ "bottle",			PROP_GLASS,		false },
	{ "rock",			PROP_STONE,		false },
	{ "rubble",			PROP_STONE,		false },
	{ "caves/s_",		PROP_STONE,		false },	// what the ancients built; the rest of the caves has metal in it
	{ "caves/tem",		PROP_STONE,		false },
	{ "stone",			PROP_STONE,		false },
	{ "concrete",		PROP_STONE,		false },
	{ "brick",			PROP_STONE,		false },
	{ "tile",			PROP_STONE,		false },
	{ "plaster",		PROP_STONE,		false },
	{ "dirt",			PROP_STONE,		true },		// "wall_dirt" is a dirty wall, see HasWord()
	{ "mud",			PROP_STONE,		true },
	{ "flesh",			PROP_FLESH,		false },
	{ "skin",			PROP_FLESH,		true },
	{ "organic",		PROP_FLESH,		false },
	{ "/hell",			PROP_STONE,		false }		// not "shells"
};

/*
====================
IsLetter
====================
*/
static bool IsLetter( char c ) {
	return idStr::CharIsAlpha( c );
}

/*
====================
HasWord

	A number or an underscore after a whole word is fine, models are called tbox4 and flag_mars.
====================
*/
static bool HasWord( const char *name, const propWord_t &word ) {
	const int length = idStr::Length( word.text );
	for ( int at = idStr::FindText( name, word.text, false ); at >= 0; at = idStr::FindText( name, word.text, false, at + 1 ) ) {
		if ( !word.whole || ( ( at == 0 || !IsLetter( name[at - 1] ) ) && !IsLetter( name[at + length] ) ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
FromName
====================
*/
static propMaterial_t FromName( const char *name, bool fuel ) {
	for ( int i = 0; i < (int)( sizeof( words ) / sizeof( words[0] ) ); i++ ) {
		if ( ( fuel || words[i].material != PROP_FUEL ) && HasWord( name, words[i] ) ) {
			return words[i].material;
		}
	}
	return PROP_UNKNOWN;
}

/*
====================
FromSurfaceType
====================
*/
static propMaterial_t FromSurfaceType( const idMaterial *material ) {
	switch ( material->GetSurfaceType() ) {
		case SURFTYPE_METAL:
		case SURFTYPE_RICOCHET:		return PROP_METAL;
		case SURFTYPE_STONE:		return PROP_STONE;
		case SURFTYPE_FLESH:		return PROP_FLESH;
		case SURFTYPE_WOOD:			return PROP_WOOD;
		case SURFTYPE_CARDBOARD:	return PROP_CARDBOARD;
		case SURFTYPE_GLASS:		return PROP_GLASS;
		case SURFTYPE_PLASTIC:		return PROP_PLASTIC;
		default:					return PROP_UNKNOWN;
	}
}

/*
====================
LargestSurface

	The one with the most area, that is what somebody would say the thing is made of.
====================
*/
static const idMaterial *LargestSurface( const idRenderModel *model ) {
	const idMaterial *largest = NULL;
	float most = 0.0f;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surf = model->Surface( i );
		if ( surf->geometry == NULL || surf->geometry->verts == NULL || surf->shader == NULL || !surf->shader->IsDrawn() ) {
			continue;
		}
		const srfTriangles_t *tri = surf->geometry;
		float area = 0.0f;
		for ( int j = 0; j < tri->numIndexes; j += 3 ) {
			area += idWinding::TriangleArea( tri->verts[tri->indexes[j]].xyz, tri->verts[tri->indexes[j + 1]].xyz, tri->verts[tri->indexes[j + 2]].xyz );
		}
		if ( area > most ) {
			most = area;
			largest = surf->shader;
		}
	}
	return largest;
}

/*
====================
PropMaterialName
====================
*/
const char *PropMaterialName( propMaterial_t material ) {
	return names[material];
}

/*
====================
PropMaterial

	Of a surface. Its type is what an artist said, so it goes before the name.
====================
*/
propMaterial_t PropMaterial( const idMaterial *material ) {
	if ( material == NULL ) {
		return PROP_UNKNOWN;
	}
	const propMaterial_t type = FromSurfaceType( material );
	return type != PROP_UNKNOWN ? type : FromName( material->GetName(), false );
}

/*
====================
PropMaterial

	Of a whole thing. Here the name of the model goes before the surface type: a barrel of fuel has metal surfaces.
====================
*/
propMaterial_t PropMaterial( const idEntity *ent ) {
	if ( ent == NULL ) {
		return PROP_UNKNOWN;
	}
	const char *key;
	if ( ent->spawnArgs.GetString( "prop_material", "", &key ) && key[0] != '\0' ) {
		for ( int i = 0; i < PROP_NUM_MATERIALS; i++ ) {
			if ( idStr::Icmp( key, names[i] ) == 0 ) {
				return (propMaterial_t)i;
			}
		}
		gameLocal.DWarning( "entity '%s' has the unknown prop_material '%s'", ent->GetName(), key );
	}
	if ( ent->IsType( idActor::Type ) || ent->IsType( idAFAttachment::Type ) || ent->IsType( idAFEntity_Gibbable::Type ) ) {
		return PROP_FLESH;
	}
	if ( ent->IsType( idCloth::Type ) ) {
		return PROP_CLOTH;
	}
	if ( ent->IsType( idBrittleFracture::Type ) ) {
		return PROP_GLASS;
	}
	const idRenderModel *model = const_cast<idEntity *>( ent )->GetRenderEntity()->hModel;
	if ( model == NULL ) {
		return PROP_UNKNOWN;
	}
	// what the level itself is built of has a number for a name, and doors stay what their surfaces say
	if ( !ent->IsType( idMover_Binary::Type ) && model->Name()[0] != '*' ) {
		const propMaterial_t named = FromName( model->Name(), true );
		if ( named != PROP_UNKNOWN ) {
			return named;
		}
	}
	return PropMaterial( LargestSurface( model ) );
}
