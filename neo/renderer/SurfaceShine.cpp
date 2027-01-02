// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

// See SurfaceShine.h.
//
// Cost: nothing on the processor worth measuring (one name search per material and level). On the graphics card only
// the pixels of such materials pay: a few more multiplications for brushed metal, a second highlight for lacquer and
// cloth, and lacquer can add reflection rays, because its coat is smoother than the paint it covers.

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "renderer/tr_local.h"
#include "renderer/SurfaceShine.h"

idCVar r_vkShine( "r_vkShine", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"brushed metal, lacquer and cloth catch the light each in its own way (PBR materials, needs r_pbr 1): "
	"0 = all of them have the same round highlight" );

static const char * const shineNames[] = { "none", "brushed", "lacquer", "cloth" };

// the numbers of a kind when nobody gives any
static const shine_t shineUsual[] = {
	{ SHINE_NONE, 0.0f, 0.0f },
	{ SHINE_BRUSHED, 0.7f, 0.0f },
	{ SHINE_LACQUER, 1.0f, 0.12f },
	{ SHINE_CLOTH, 0.6f, 0.5f }
};

// Names that say what a thing is made of. Few on purpose: a word that fits by accident puts a sheen on something that
// has none, and shine/*.txt or the material's own keyword can always say more. What a word asks for is still weighed
// against each texel's roughness and metalness (shine_gbuffer.glsl), so "cloth" on a uniform leaves its buckles alone.
static const struct {
	int				kind;
	const char *	word;
} shineWords[] = {
	{ SHINE_BRUSHED, "brushed" },
	{ SHINE_BRUSHED, "stainless" },
	{ SHINE_BRUSHED, "alumin" },
	{ SHINE_LACQUER, "lacquer" },
	{ SHINE_LACQUER, "enamel" },
	{ SHINE_LACQUER, "varnish" },
	{ SHINE_CLOTH, "cloth" },
	{ SHINE_CLOTH, "fabric" },
	{ SHINE_CLOTH, "labcoat" },
	{ SHINE_CLOTH, "jumpsuit" },
	{ SHINE_CLOTH, "uniform" },
	{ SHINE_CLOTH, "carpet" },
	{ SHINE_CLOTH, "curtain" }
};

typedef struct {
	idStr		pattern;
	shine_t		shine;
} shineRule_t;

// A list is never changed once the back end can see it: a reload makes a new one. The old ones stay allocated, a few
// hundred bytes per level load, which is cheaper than a lock around every lookup.
typedef idList<shineRule_t> shineRules_t;
static const shineRules_t * volatile shineRules;

/*
====================
R_Shine_Parse
====================
*/
bool R_Shine_Parse( idLexer &src, idStr *pattern, shine_t &shine ) {
	idToken token;

	shine = shineUsual[SHINE_NONE];
	// a line of a list starts with the kind, in a material it follows the keyword
	if ( pattern ) {
		if ( !src.ReadToken( &token ) ) {
			return false;	// the end of the file
		}
	} else if ( !src.ReadTokenOnLine( &token ) ) {
		src.Warning( "shine: missing kind" );
		return false;
	}
	int kind;
	for ( kind = 0; kind < (int)( sizeof( shineNames ) / sizeof( shineNames[0] ) ); kind++ ) {
		if ( !token.Icmp( shineNames[kind] ) ) {
			break;
		}
	}
	if ( kind == sizeof( shineNames ) / sizeof( shineNames[0] ) ) {
		src.Warning( "shine: unknown kind '%s' (none, brushed, lacquer, cloth)", token.c_str() );
		if ( pattern ) {
			src.SkipRestOfLine();
		}
		return false;
	}
	shine = shineUsual[kind];
	if ( pattern ) {
		if ( !src.ReadTokenOnLine( &token ) ) {
			src.Warning( "shine: missing material name" );
			return false;
		}
		*pattern = token;
		pattern->BackSlashesToSlashes();
	}
	// a material may go on with something else on the same line
	for ( int i = 0; i < 2 && src.ReadTokenOnLine( &token ); i++ ) {
		if ( token.type != TT_NUMBER ) {
			src.UnreadToken( &token );
			break;
		}
		if ( i == 0 ) {
			shine.first = idMath::ClampFloat( 0.0f, 1.0f, token.GetFloatValue() );
		} else {
			// only brushing has an angle, and it is the same again after half a turn
			shine.second = kind == SHINE_BRUSHED ? token.GetFloatValue() : idMath::ClampFloat( 0.0f, 1.0f, token.GetFloatValue() );
		}
	}
	if ( pattern ) {
		src.SkipRestOfLine();
	}
	return true;
}

/*
====================
R_Shine_LoadLists
====================
*/
void R_Shine_LoadLists( void ) {
	shineRules_t *rules = new shineRules_t;
	idFileList *files = fileSystem->ListFiles( "shine", ".txt", true, true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idLexer src( files->GetFile( i ), LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS );
		if ( !src.IsLoaded() ) {
			continue;
		}
		while ( !src.EndOfFile() ) {
			shineRule_t rule;
			if ( R_Shine_Parse( src, &rule.pattern, rule.shine ) ) {
				rules->Append( rule );
			}
		}
	}
	fileSystem->FreeFileList( files );
	shineRules = rules;
}

/*
====================
R_Shine_Find

	Reads no state but the published list, so any thread may ask
====================
*/
static shine_t R_Shine_Find( const idMaterial *material, const char *&from ) {
	shine_t shine;

	from = "";
	if ( !material->HasPBR() ) {
		return shineUsual[SHINE_NONE];
	}
	if ( material->GetShineKind() != SHINE_UNSET ) {
		from = "material";
		shine.kind = material->GetShineKind();
		shine.first = material->GetShineFirst();
		shine.second = material->GetShineSecond();
		return shine;
	}
	const char *name = material->GetName();
	const shineRules_t *rules = shineRules;
	for ( int i = 0; rules && i < rules->Num(); i++ ) {
		if ( idStr::Filter( ( *rules )[i].pattern, name, false ) ) {
			from = "list";
			return ( *rules )[i].shine;
		}
	}
	for ( int i = 0; i < (int)( sizeof( shineWords ) / sizeof( shineWords[0] ) ); i++ ) {
		if ( idStr::FindText( name, shineWords[i].word, false ) >= 0 ) {
			from = "name";
			return shineUsual[shineWords[i].kind];
		}
	}
	return shineUsual[SHINE_NONE];
}

/*
====================
R_Shine_Pack

	kind | 7 bits << 2 | 7 bits << 9, as SHINE_Write of shaders/shine_gbuffer.glsl takes it apart
====================
*/
unsigned int R_Shine_Pack( const idMaterial *material ) {
	static idList<int> packed;				// by material index, -1 = not asked yet
	static const shineRules_t *packedWith;

	if ( !r_vkShine.GetBool() || !r_pbr.GetBool() ) {
		return 0;
	}
	// the material's own keyword is not remembered: reloadDecls can change it
	if ( material->GetShineKind() == SHINE_UNSET ) {
		const shineRules_t *rules = shineRules;
		if ( rules != packedWith ) {
			packedWith = rules;
			packed.Clear();
		}
		const int index = material->Index();
		if ( index >= 0 && index < packed.Num() && packed[index] >= 0 ) {
			return (unsigned int)packed[index];
		}
	}
	const char *from;
	const shine_t shine = R_Shine_Find( material, from );
	unsigned int bits = 0;
	if ( shine.kind > SHINE_NONE && shine.first > 0.0f ) {
		float second = shine.second;
		if ( shine.kind == SHINE_BRUSHED ) {
			second = second / 180.0f;
			second -= idMath::Floor( second );
		}
		bits = (unsigned int)shine.kind
			| ( (unsigned int)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, shine.first ) * 127.0f + 0.5f ) << 2 )
			| ( (unsigned int)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, second ) * 127.0f + 0.5f ) << 9 );
	}
	if ( material->GetShineKind() == SHINE_UNSET && material->Index() >= 0 ) {
		const int index = material->Index();
		if ( index >= packed.Num() ) {
			const int old = packed.Num();
			packed.SetNum( index + 256 );
			for ( int i = old; i < packed.Num(); i++ ) {
				packed[i] = -1;
			}
		}
		packed[index] = (int)bits;
	}
	return bits;
}

/*
====================
R_ListShine_f

	Every loaded material that got a kind and where the answer came from, to check a list against a level
====================
*/
void R_ListShine_f( const idCmdArgs &args ) {
	int counts[4] = { 0, 0, 0, 0 };
	const int num = declManager->GetNumDecls( DECL_MATERIAL );
	for ( int i = 0; i < num; i++ ) {
		const idMaterial *material = static_cast<const idMaterial *>( declManager->DeclByIndex( DECL_MATERIAL, i, false ) );
		if ( !material || material->GetState() != DS_PARSED ) {
			continue;
		}
		const char *from;
		const shine_t shine = R_Shine_Find( material, from );
		if ( shine.kind <= SHINE_NONE ) {
			continue;
		}
		counts[shine.kind]++;
		common->Printf( "%-8s %4.2f %6.2f  %-8s %s\n", shineNames[shine.kind], shine.first, shine.second, from, material->GetName() );
	}
	common->Printf( "%d brushed, %d lacquer, %d cloth of the PBR materials in use. r_vkShine %d, r_pbr %d\n",
		counts[SHINE_BRUSHED], counts[SHINE_LACQUER], counts[SHINE_CLOTH], r_vkShine.GetInteger(), r_pbr.GetInteger() );
}

/*
====================
R_ReloadShine_f
====================
*/
void R_ReloadShine_f( const idCmdArgs &args ) {
	R_Shine_LoadLists();
	common->Printf( "%d rules from shine/*.txt\n", shineRules ? shineRules->Num() : 0 );
}
