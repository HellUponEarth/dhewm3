/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "ui/UserInterface.h"
#include "gamesys/SysCvar.h"
#include "script/Script_Program.h"
#include "Entity.h"
#include "Fx.h"
#include "Item.h"
#include "Misc.h"
#include "Moveable.h"
#include "Projectile.h"
#include "Game_local.h"

#include "GoreLevel.h"
#include "FireSpread.h"
#include "PropMaterial.h"
#include "PropPiece.h"
#include "SteamLeaks.h"

#include "PropBreak.h"
#include "ElectricArcs.h"

static idCVar g_propBreak( "g_propBreak", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"crates, boxes and other props break by their material, screens shatter, pipes leak steam (0 = as in the original)" );
static idCVar g_propPieces( "g_propPieces", "160", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"pieces of broken props that stay in the level, the oldest make room", 20, 1000, idCmdSystem::ArgCompletion_Integer<20, 1000> );

typedef enum {
	CUT_ANYHOW,				// shards of any shape
	CUT_SIDES,				// each side of a box comes off, tears, gets holes and bends
	CUT_GRAIN				// and splits into planks along its longer way
} cutKind_t;

typedef struct {
	propMaterial_t	material;
	cutKind_t		cut;
	int				numPieces;		// with a body, of something the size of a crate
	float			crumble;		// share of it that ends up as bits
	float			bitArea;
	float			bitLength;		// how many times longer than wide a bit is
	float			thickness;		// of the walls. 0 = solid
	float			toughness;		// damage that a crate of it takes
	float			mass;			// of a piece
	float			bounce;
	const char *	breakSound;
	const char *	bounceSound;
} breakStyle_t;

static const breakStyle_t breakStyles[] = {
	{ PROP_WOOD,		CUT_GRAIN,	22, 0.20f, 2.0f, 6.0f, 0.9f, 40.0f, 3.0f, 0.25f, "bullet_impact_wood",		"bullet_impact_wood" },
	{ PROP_CARDBOARD,	CUT_SIDES,	16, 0.00f, 0.0f, 1.0f, 0.2f, 22.0f, 0.6f, 0.05f, "bullet_impact_cardboard",	NULL },
	{ PROP_PLASTIC,		CUT_ANYHOW,	10, 0.30f, 1.0f, 1.5f, 0.3f, 26.0f, 1.0f, 0.35f, "large_plastic",			"small_plastic" },
	{ PROP_SCREEN,		CUT_ANYHOW,	 9, 0.35f, 0.8f, 1.0f, 0.3f, 20.0f, 1.5f, 0.30f, "glass_shatter",			"small_plastic" },
	{ PROP_GLASS,		CUT_ANYHOW,	 6, 0.60f, 0.4f, 1.5f, 0.2f,  5.0f, 1.0f, 0.10f, "glass_shatter",			NULL },
	{ PROP_STONE,		CUT_ANYHOW,	 8, 0.25f, 1.5f, 1.0f, 0.0f, 80.0f, 8.0f, 0.15f, "bullet_impact_wood",		NULL },
};

static const float		CRATE_SIZE			= 30.0f;	// what the table above is about
static const int		MAX_PROP_TRIS		= 60000;	// cutting more would be a hitch
static const float		TEAR_STEP			= 3.6f;		// between two corners of a torn edge or a fold
static const float		HOLE_RADIUS			= 1.3f;		// of a shot through cardboard
static const int		MAX_BREAK_BITS		= 700;		// of one prop, a trace or so each
static const int		MAX_BURNING_PIECES	= 3;		// of a prop that burnt when it broke
static const float		MAX_STEP_OVER		= 44.0f;	// a player jumps over this
static const float		LEAK_CHANCE			= 0.6f;		// of a shot into a pipe

// behind the glass of a screen, and the glass itself
static const char *		SCREEN_BACK			= "textures/sfx/black";
static const char *		SCREEN_GLASS		= "textures/glass/breakyglass1";

idPropBreaker			propBreaker;

typedef struct {
	idDrawVert			v[3];
	const idMaterial *	material;
} cutTri_t;

typedef idList<cutTri_t> chunk_t;

/*
====================
StyleOf
====================
*/
static const breakStyle_t *StyleOf( const propMaterial_t material ) {
	for ( int i = 0; i < (int)( sizeof( breakStyles ) / sizeof( breakStyles[0] ) ); i++ ) {
		if ( breakStyles[i].material == material ) {
			return &breakStyles[i];
		}
	}
	return NULL;
}

/*
====================
BoxSize
====================
*/
static idVec3 BoxSize( const idBounds &bounds ) {
	return bounds[1] - bounds[0];
}

/*
====================
SizeOf

	1 = a crate
====================
*/
static float SizeOf( const idEntity *prop ) {
	const idVec3 size = BoxSize( const_cast<idEntity *>( prop )->GetRenderEntity()->bounds );
	return idMath::Pow( Max( 0.0f, size.x * size.y * size.z ), 1.0f / 3.0f ) / CRATE_SIZE;
}

/*
====================
Toughness

	A higher gore level takes less for the same.
====================
*/
static float Toughness( const breakStyle_t &style, const idEntity *prop ) {
	const int level = Max( 1, cvarSystem->GetCVarInteger( "g_gore" ) );
	return style.toughness * idMath::ClampFloat( 0.3f, 3.0f, SizeOf( prop ) ) / ( 1.0f + 0.35f * ( level - 1 ) );
}

/*
====================
MustStay

	Whatever a level or a script may still want something from.
====================
*/
static bool MustStay( const idEntity *prop ) {
	if ( prop->GetBindMaster() || prop->spawnArgs.MatchPrefix( "target" ) || prop->spawnArgs.MatchPrefix( "guiTarget" )
		|| prop->spawnArgs.MatchPrefix( "call" ) || prop->spawnArgs.MatchPrefix( "def_drop" ) || prop->spawnArgs.FindKey( "scriptobject" ) || prop->cinematic ) {
		return true;
	}
	// the compiler makes one of these for each entity that a script names
	if ( gameLocal.program.GetDefList( va( "$%s", prop->name.c_str() ) ) ) {
		return true;
	}
	for ( const idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		for ( int i = 0; i < ent->targets.Num(); i++ ) {
			if ( ent->targets[i].GetEntity() == prop ) {
				return true;
			}
		}
		if ( ent->GetBindMaster() == prop ) {
			return true;
		}
	}
	return false;
}

/*
====================
BlocksWay

	Loose props can be pushed out of the way, so the level can't rely on them. One that is fixed may be there to close a
	way, unless a player gets over it anyway.
====================
*/
static bool BlocksWay( const idEntity *prop ) {
	if ( prop->IsType( idMoveable::Type ) ) {
		return false;
	}
	const idBounds &bounds = prop->GetPhysics()->GetAbsBounds();
	if ( bounds[1].z - bounds[0].z > MAX_STEP_OVER ) {
		return true;
	}
	// ammo or a PDA on top of it would float
	idEntity *touching[32];
	const int num = gameLocal.clip.EntitiesTouchingBounds( bounds.Expand( 2.0f ), -1, touching, 32 );
	for ( int i = 0; i < num; i++ ) {
		if ( touching[i]->IsType( idItem::Type ) ) {
			return true;
		}
	}
	// a low one below a gap or in the air, or with something on top
	const idVec3 middle = bounds.GetCenter();
	trace_t below, above;
	gameLocal.clip.TracePoint( below, idVec3( middle.x, middle.y, bounds[0].z + 1.0f ), idVec3( middle.x, middle.y, bounds[0].z - 8.0f ), MASK_SOLID, prop );
	const idBounds player( idVec3( -16.0f, -16.0f, 0.0f ), idVec3( 16.0f, 16.0f, 74.0f ) );
	const idVec3 top( middle.x, middle.y, bounds[1].z + 1.0f );
	gameLocal.clip.TraceBounds( above, top, top, player, MASK_PLAYERSOLID, prop );
	return below.fraction >= 1.0f || above.fraction < 1.0f;
}

/*
====================
CanBreak

	Not in co-op: the pieces only exist on the server, the others would see the prop vanish.
====================
*/
static const breakStyle_t *CanBreak( const idEntity *prop ) {
	if ( !g_propBreak.GetBool() || gameLocal.isMultiplayer || gameLocal.isCoop || prop == NULL || prop->IsHidden() || prop->IsType( idExplodingBarrel::Type )
		|| !( prop->IsType( idMoveable::Type ) || prop->IsType( idStaticEntity::Type ) ) ) {
		return NULL;
	}
	const renderEntity_t *render = const_cast<idEntity *>( prop )->GetRenderEntity();
	if ( render->hModel == NULL || render->callback != NULL || render->hModel->IsDynamicModel() != DM_STATIC || render->hModel->IsDefaultModel() ) {
		return NULL;
	}
	// made of the brushes of the level: a part of the building, whatever it says it is made of
	if ( prop->IsType( idStaticEntity::Type ) && prop->name.Icmp( prop->spawnArgs.GetString( "model" ) ) == 0 ) {
		return NULL;
	}
	return StyleOf( PropMaterial( prop ) );
}

/*
===============================================================================

	Cutting

===============================================================================
*/

/*
====================
cutShape_t

	Where to cut: a plane, or a ball if it has a radius. A ragged one wanders by that much, but the chunk needs
	corners that are close enough for it, see Refine().
====================
*/
typedef struct cutShape_s {
	idPlane				plane;
	idVec3				center;
	float				radius;
	float				ragged;
	float				phase;

	float				Distance( const idVec3 &p ) const {
		float dist = radius > 0.0f ? ( p - center ).Length() - radius : plane.Distance( p );
		if ( ragged > 0.0f ) {
			// the same for every triangle that has this corner, so nothing gapes
			dist += ragged * ( 0.6f * idMath::Sin( ( p.x + 1.3f * p.y + 0.7f * p.z ) * 0.9f + phase )
				+ 0.4f * idMath::Sin( ( 1.7f * p.x - p.y - 1.4f * p.z ) * 2.3f + 2.0f * phase ) );
		}
		return dist;
	}
} cutShape_t;

/*
====================
Refine

	Smaller triangles until no edge is longer. An edge is halved for its length alone, so both its triangles do the same.
====================
*/
static void Refine( chunk_t &chunk, const float longest ) {
	static const int MAX_REFINED = 6000;		// a very detailed one doesn't need it, and must not take forever
	chunk_t done;

	done.SetGranularity( 1024 );
	while ( chunk.Num() > 0 ) {
		const cutTri_t tri = chunk[chunk.Num() - 1];
		chunk.SetNum( chunk.Num() - 1, false );
		int split = -1;
		float length = longest * longest;
		for ( int i = 0; i < 3; i++ ) {
			const float d = ( tri.v[( i + 1 ) % 3].xyz - tri.v[i].xyz ).LengthSqr();
			if ( d > length * 1.0001f ) {
				length = d;
				split = i;
			}
		}
		if ( split < 0 || done.Num() + chunk.Num() > MAX_REFINED ) {
			done.Append( tri );
			continue;
		}
		const int next = ( split + 1 ) % 3;
		idDrawVert middle;
		middle.LerpAll( tri.v[split], tri.v[next], 0.5f );
		middle.normal.Normalize();
		cutTri_t half = tri;
		half.v[next] = middle;
		chunk.Append( half );
		half = tri;
		half.v[split] = middle;
		chunk.Append( half );
	}
	chunk.Swap( done );
}

/*
====================
CutChunk
====================
*/
static void CutChunk( const chunk_t &chunk, const cutShape_t &shape, chunk_t &front, chunk_t &back ) {
	front.SetGranularity( 64 );
	back.SetGranularity( 64 );
	for ( int i = 0; i < chunk.Num(); i++ ) {
		const cutTri_t &tri = chunk[i];
		float dist[3];
		int numFront = 0, numBack = 0;
		for ( int j = 0; j < 3; j++ ) {
			dist[j] = shape.Distance( tri.v[j].xyz );
			if ( idMath::Fabs( dist[j] ) < 0.01f ) {
				dist[j] = 0.0f;
			}
			numFront += dist[j] > 0.0f;
			numBack += dist[j] < 0.0f;
		}
		if ( numBack == 0 ) {
			front.Append( tri );
			continue;
		}
		if ( numFront == 0 ) {
			back.Append( tri );
			continue;
		}
		for ( int side = 0; side < 2; side++ ) {
			const float sign = side ? -1.0f : 1.0f;
			idDrawVert poly[4];
			int num = 0;
			for ( int j = 0; j < 3; j++ ) {
				const int k = ( j + 1 ) % 3;
				if ( dist[j] * sign >= 0.0f ) {
					poly[num++] = tri.v[j];
				}
				if ( dist[j] * dist[k] < 0.0f ) {
					// always from the same end, so that both sides and both triangles of an edge get the very same corner
					const int a = dist[j] > 0.0f ? j : k;
					const int b = dist[j] > 0.0f ? k : j;
					poly[num].LerpAll( tri.v[a], tri.v[b], dist[a] / ( dist[a] - dist[b] ) );
					poly[num].normal.Normalize();
					num++;
				}
			}
			for ( int j = 2; j < num; j++ ) {
				cutTri_t part;
				part.v[0] = poly[0];
				part.v[1] = poly[j - 1];
				part.v[2] = poly[j];
				part.material = tri.material;
				( side ? back : front ).Append( part );
			}
		}
	}
}

/*
====================
FaceNormal

	Its length is twice the area.
====================
*/
static idVec3 FaceNormal( const cutTri_t &tri ) {
	return ( tri.v[2].xyz - tri.v[0].xyz ).Cross( tri.v[1].xyz - tri.v[0].xyz );
}

/*
====================
AreaOf
====================
*/
static float AreaOf( const chunk_t &chunk ) {
	float area = 0.0f;
	for ( int i = 0; i < chunk.Num(); i++ ) {
		area += 0.5f * FaceNormal( chunk[i] ).Length();
	}
	return area;
}

/*
====================
BoundsOf
====================
*/
static idBounds BoundsOf( const chunk_t &chunk ) {
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < chunk.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			bounds.AddPoint( chunk[i].v[j].xyz );
		}
	}
	return bounds;
}

/*
====================
LongestAxis
====================
*/
static int LongestAxis( const idVec3 &size ) {
	return size.x > size.y ? ( size.x > size.z ? 0 : 2 ) : ( size.y > size.z ? 1 : 2 );
}

/*
====================
SplitChunk

	Replaces a chunk of the list by its two halves. False if there was nothing to divide.
====================
*/
static bool SplitChunk( idList<chunk_t *> &chunks, const int num, const idVec3 &normal, const idVec3 &through, const float ragged = 0.0f, const float phase = 0.0f ) {
	cutShape_t shape;
	shape.plane.SetNormal( normal );
	shape.plane.Normalize();
	shape.plane.FitThroughPoint( through );
	shape.center.Zero();
	shape.radius = 0.0f;
	shape.ragged = ragged;
	shape.phase = phase;

	chunk_t *front = new chunk_t;
	chunk_t *back = new chunk_t;
	CutChunk( *chunks[num], shape, *front, *back );
	if ( front->Num() == 0 || back->Num() == 0 ) {
		delete front;
		delete back;
		return false;
	}
	delete chunks[num];
	chunks[num] = front;
	chunks.Append( back );
	return true;
}

/*
====================
TakeSides

	One chunk for each side of the box around the prop. By place more than by direction, or the grooves of a detailed
	model would go with the wrong side.
====================
*/
static void TakeSides( const chunk_t &whole, idList<chunk_t *> &chunks, int sideAxis[6] ) {
	const idBounds bounds = BoundsOf( whole );
	chunk_t *sides[6];

	for ( int i = 0; i < 6; i++ ) {
		sides[i] = new chunk_t;
		sides[i]->SetGranularity( 64 );
	}
	for ( int i = 0; i < whole.Num(); i++ ) {
		const idVec3 middle = ( whole[i].v[0].xyz + whole[i].v[1].xyz + whole[i].v[2].xyz ) * ( 1.0f / 3.0f );
		idVec3 normal = FaceNormal( whole[i] );
		normal.Normalize();
		int best = 0;
		float bestDist = idMath::INFINITY;
		for ( int j = 0; j < 6; j++ ) {
			const int axis = j >> 1;
			const float dist = ( j & 1 ) ? bounds[1][axis] - middle[axis] : middle[axis] - bounds[0][axis];
			const float facing = ( j & 1 ) ? normal[axis] : -normal[axis];
			const float score = dist - facing * 0.3f * ( bounds[1][axis] - bounds[0][axis] );
			if ( score < bestDist ) {
				bestDist = score;
				best = j;
			}
		}
		sides[best]->Append( whole[i] );
	}
	int num = 0;
	for ( int i = 0; i < 6; i++ ) {
		if ( sides[i]->Num() == 0 ) {
			delete sides[i];
			continue;
		}
		sideAxis[num++] = i >> 1;
		chunks.Append( sides[i] );
	}
}

/*
====================
CutUp
====================
*/
static void CutUp( const chunk_t &whole, const breakStyle_t &style, const int numPieces, idRandom2 &random, idList<chunk_t *> &chunks ) {
	if ( style.cut == CUT_ANYHOW ) {
		chunks.Append( new chunk_t( whole ) );
	} else {
		int sideAxis[6];
		TakeSides( whole, chunks, sideAxis );
		const int numSides = chunks.Num();
		for ( int i = 0; i < numSides; i++ ) {
			const idBounds bounds = BoundsOf( *chunks[i] );
			const idVec3 size = BoxSize( bounds );
			const int normalAxis = sideAxis[i];
			int along = ( normalAxis + 1 ) % 3;
			int across = ( normalAxis + 2 ) % 3;
			if ( size[across] > size[along] ) {
				idSwap( along, across );
			}
			if ( style.cut == CUT_SIDES ) {
				Refine( *chunks[i], Max( TEAR_STEP, size[along] / 8.0f ) );
				continue;
			}
			const int numPlanks = idMath::ClampInt( 1, 6, idMath::Ftoi( size[across] / 6.0f + 0.5f ) );
			for ( int j = 1; j < numPlanks; j++ ) {
				// what is left of the side stays in its place in the list or goes to the end, the front half is the far one
				idVec3 normal = vec3_origin;
				normal[across] = 1.0f;
				normal[along] = random.CRandomFloat() * 0.06f;
				idVec3 through = bounds.GetCenter();
				through[across] = bounds[0][across] + size[across] * ( j + random.CRandomFloat() * 0.15f ) / numPlanks;
				SplitChunk( chunks, i, normal, through );
			}
		}
	}

	// the largest one breaks, until there are enough
	idList<float> areas;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		areas.Append( AreaOf( *chunks[i] ) );
	}
	for ( int tries = 0; chunks.Num() < numPieces && tries < numPieces * 3; tries++ ) {
		int largest = 0;
		for ( int i = 1; i < areas.Num(); i++ ) {
			if ( areas[i] > areas[largest] ) {
				largest = i;
			}
		}
		const idBounds bounds = BoundsOf( *chunks[largest] );
		const idVec3 size = BoxSize( bounds );
		const int longest = LongestAxis( size );
		idVec3 normal = vec3_origin;
		normal[longest] = 1.0f;
		// a plank breaks at a slant, that is what makes it pointed
		const float slant = style.cut == CUT_GRAIN ? 1.3f : 0.6f;
		normal[( longest + 1 ) % 3] = random.CRandomFloat() * slant;
		normal[( longest + 2 ) % 3] = random.CRandomFloat() * slant;
		idVec3 through = bounds.GetCenter();
		through[longest] += size[longest] * 0.2f * random.CRandomFloat();
		const float ragged = style.cut == CUT_SIDES ? 1.6f : 0.0f;
		if ( SplitChunk( chunks, largest, normal, through, ragged, ragged > 0.0f ? random.RandomFloat() * idMath::TWO_PI : 0.0f ) ) {
			areas[largest] = AreaOf( *chunks[largest] );
			areas.Append( AreaOf( *chunks[chunks.Num() - 1] ) );
		} else {
			areas[largest] = 0.0f;
		}
	}
}

/*
====================
PunchHole
====================
*/
static void PunchHole( idList<chunk_t *> &chunks, const idVec3 &center, const float radius, const float phase ) {
	cutShape_t shape;
	shape.plane.Zero();
	shape.center = center;
	shape.radius = radius;
	shape.ragged = radius * 0.5f;
	shape.phase = phase;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		if ( BoundsOf( *chunks[i] ).Expand( radius * 1.5f ).ContainsPoint( center ) ) {
			// the triangles around it have to be smaller than the hole
			chunk_t nearby, away;
			for ( int j = 0; j < chunks[i]->Num(); j++ ) {
				const cutTri_t &tri = ( *chunks[i] )[j];
				const idVec3 middle = ( tri.v[0].xyz + tri.v[1].xyz + tri.v[2].xyz ) * ( 1.0f / 3.0f );
				( ( middle - center ).Length() < radius * 1.5f + TEAR_STEP ? nearby : away ).Append( tri );
			}
			Refine( nearby, radius * 0.7f );
			chunk_t outside, inside;
			CutChunk( nearby, shape, outside, inside );
			if ( inside.Num() > 0 && outside.Num() + away.Num() > 0 ) {
				away.Append( outside );
				chunks[i]->Swap( away );
			}
		}
	}
}

/*
===============================================================================

	Pieces

===============================================================================
*/

/*
====================
fold_t

	How a piece of cardboard is bent: it curls, and has a few creases. In the space of the piece, where it lies flat.
====================
*/
typedef struct fold_s {
	static const int	NUM_CREASES = 3;
	float				curl;			// height at one unit from the middle, grows with the square
	idVec2				curlDir;
	idVec2				creaseDir[NUM_CREASES];
	float				creaseAt[NUM_CREASES];
	float				creaseSlope[NUM_CREASES];

	void				Init( const float size, idRandom2 &random );
	void				Bend( idDrawVert &v ) const;
} fold_t;

/*
====================
fold_t::Init
====================
*/
void fold_t::Init( const float size, idRandom2 &random ) {
	float angle = random.RandomFloat() * idMath::TWO_PI;
	curlDir.Set( idMath::Cos( angle ), idMath::Sin( angle ) );
	curl = random.CRandomFloat() * 0.9f / Max( size, 4.0f );
	for ( int i = 0; i < NUM_CREASES; i++ ) {
		angle = random.RandomFloat() * idMath::TWO_PI;
		creaseDir[i].Set( idMath::Cos( angle ), idMath::Sin( angle ) );
		creaseAt[i] = random.CRandomFloat() * 0.3f * size;
		creaseSlope[i] = ( random.RandomInt( 2 ) ? 1.0f : -1.0f ) * ( 0.2f + 0.4f * random.RandomFloat() );
	}
}

/*
====================
fold_t::Bend
====================
*/
void fold_t::Bend( idDrawVert &v ) const {
	const idVec2 p( v.xyz.x, v.xyz.y );
	const float along = p * curlDir;
	float height = curl * along * along;
	idVec2 slope = curlDir * ( 2.0f * curl * along );
	for ( int i = 0; i < NUM_CREASES; i++ ) {
		const float past = p * creaseDir[i] - creaseAt[i];
		if ( past > 0.0f ) {
			height += past * creaseSlope[i];
			slope += creaseDir[i] * creaseSlope[i];
		}
	}
	v.xyz.z += height;
	v.normal.x -= slope.x * v.normal.z;
	v.normal.y -= slope.y * v.normal.z;
	v.normal.Normalize();
}

/*
====================
FrameOf

	A piece lies flat in the first two axes of its own space, so that the box it collides with fits.
====================
*/
static void FrameOf( const chunk_t &chunk, idVec3 &origin, idMat3 &axis ) {
	idVec3 normal = vec3_origin;
	float area = 0.0f;

	for ( int i = 0; i < chunk.Num(); i++ ) {
		const idVec3 n = FaceNormal( chunk[i] );
		normal += n;
		area += n.Length();
	}
	if ( normal.Length() < 0.3f * area ) {
		// goes around a corner or all the way
		const idVec3 size = BoxSize( BoundsOf( chunk ) );
		int thin = 0;
		for ( int i = 1; i < 3; i++ ) {
			if ( size[i] < size[thin] ) {
				thin = i;
			}
		}
		normal.Zero();
		normal[thin] = 1.0f;
	}
	if ( normal.Normalize() < 1e-6f ) {
		normal.Set( 0.0f, 0.0f, 1.0f );
	}

	// turned so that the box around it is as small as it gets, a loose one would not fit where the piece came from
	static const int NUM_TURNS = 18;
	idVec3 right, up;
	normal.NormalVectors( right, up );
	const int step = 1 + chunk.Num() / 400;
	float smallest = idMath::INFINITY;
	idVec3 along = right;
	for ( int turn = 0; turn < NUM_TURNS; turn++ ) {
		float s, c;
		idMath::SinCos( idMath::HALF_PI * turn / NUM_TURNS, s, c );
		const idVec3 dirs[2] = { right * c + up * s, up * c - right * s };
		float size[2];
		for ( int i = 0; i < 2; i++ ) {
			float low = idMath::INFINITY;
			float high = -idMath::INFINITY;
			for ( int j = 0; j < chunk.Num(); j += step ) {
				for ( int k = 0; k < 3; k++ ) {
					const float d = chunk[j].v[k].xyz * dirs[i];
					low = Min( low, d );
					high = Max( high, d );
				}
			}
			size[i] = high - low;
		}
		if ( size[0] * size[1] < smallest ) {
			smallest = size[0] * size[1];
			along = size[0] > size[1] ? dirs[0] : dirs[1];
		}
	}
	axis[0] = along;
	axis[2] = normal;
	axis[1] = normal.Cross( along );

	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < chunk.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			const idVec3 &p = chunk[i].v[j].xyz;
			bounds.AddPoint( idVec3( p * axis[0], p * axis[1], p * axis[2] ) );
		}
	}
	origin = bounds.GetCenter() * axis;
}

/*
====================
CornerKey

	The same for corners in the same place, which can have several texture coordinates.
====================
*/
static int CornerKey( idList<idVec3> &corners, idHashIndex &hash, const idVec3 &p ) {
	static const float CELLS = 16.0f;		// per unit
	static const float SAME = 0.02f;
	int first[3], last[3];
	for ( int i = 0; i < 3; i++ ) {
		first[i] = idMath::Ftoi( idMath::Floor( ( p[i] - SAME ) * CELLS ) );
		last[i] = idMath::Ftoi( idMath::Floor( ( p[i] + SAME ) * CELLS ) );
	}
	for ( int x = first[0]; x <= last[0]; x++ ) {
		for ( int y = first[1]; y <= last[1]; y++ ) {
			for ( int z = first[2]; z <= last[2]; z++ ) {
				for ( int j = hash.First( x * 73 + y * 1291 + z * 7919 ); j != -1; j = hash.Next( j ) ) {
					if ( corners[j].Compare( p, SAME ) ) {
						return j;
					}
				}
			}
		}
	}
	const int num = corners.Append( p );
	const int cell[3] = { idMath::Ftoi( idMath::Floor( p.x * CELLS ) ), idMath::Ftoi( idMath::Floor( p.y * CELLS ) ), idMath::Ftoi( idMath::Floor( p.z * CELLS ) ) };
	hash.Add( cell[0] * 73 + cell[1] * 1291 + cell[2] * 7919, num );
	return num;
}

/*
====================
MakePiece

	Gives the skin of the prop the thickness its material has: an inside, and a rim where it broke.
====================
*/
static idPropPiece *MakePiece( const chunk_t &chunk, const float thickness, const idVec3 &middle, const idVec3 &origin, const idMat3 &axis, const fold_t *fold ) {
	idPropPiece *piece = new idPropPiece;
	idList<idVec3> corners;
	idHashIndex cornerHash;
	idHashIndex edgeHash;
	idList<int> edges;				// from, to
	idList<idHashIndex *> vertHash;	// one for each part

	// remade props have 10000 triangles and more
	const int hashSize = idMath::CeilPowerOfTwo( Max( 1024, chunk.Num() ) );
	cornerHash.Clear( hashSize, hashSize );
	edgeHash.Clear( hashSize, chunk.Num() * 3 );
	corners.SetGranularity( 4096 );
	edges.Resize( chunk.Num() * 6 );
	for ( int i = 0; i < chunk.Num(); i++ ) {
		int c[3];
		for ( int j = 0; j < 3; j++ ) {
			c[j] = CornerKey( corners, cornerHash, chunk[i].v[j].xyz );
		}
		for ( int j = 0; j < 3; j++ ) {
			edgeHash.Add( edgeHash.GenerateKey( c[j], c[( j + 1 ) % 3] ), edges.Num() >> 1 );
			edges.Append( c[j] );
			edges.Append( c[( j + 1 ) % 3] );
		}
	}

	for ( int i = 0; i < chunk.Num(); i++ ) {
		const cutTri_t &tri = chunk[i];
		idPropPiece::piecePart_t *part = piece->PartFor( tri.material );
		while ( vertHash.Num() < piece->parts.Num() ) {
			vertHash.Append( new idHashIndex( hashSize, hashSize ) );
			piece->parts[vertHash.Num() - 1]->verts.SetGranularity( 4096 );
			piece->parts[vertHash.Num() - 1]->indexes.SetGranularity( 16384 );
		}
		idHashIndex &hash = *vertHash[piece->parts.FindIndex( part )];

		idDrawVert out[3], in[3];
		for ( int j = 0; j < 3; j++ ) {
			idVec3 inside;
			if ( thickness > 0.0f ) {
				inside = tri.v[j].xyz - tri.v[j].normal * thickness;
			} else {
				inside = tri.v[j].xyz + ( middle - tri.v[j].xyz ) * 0.8f;
			}
			const idVec3 a = tri.v[j].xyz - origin;
			const idVec3 b = inside - origin;
			const idVec3 &n = tri.v[j].normal;
			out[j].Clear();
			out[j].xyz.Set( a * axis[0], a * axis[1], a * axis[2] );
			out[j].st = tri.v[j].st;
			out[j].normal.Set( n * axis[0], n * axis[1], n * axis[2] );
			in[j] = out[j];
			in[j].xyz.Set( b * axis[0], b * axis[1], b * axis[2] );
			in[j].normal = -out[j].normal;
			if ( fold ) {
				fold->Bend( out[j] );
				fold->Bend( in[j] );
			}
		}
		for ( int j = 0; j < 3; j++ ) {
			part->indexes.Append( idPropPiece::AddVert( part, hash, out[j] ) );
		}
		for ( int j = 2; j >= 0; j-- ) {
			part->indexes.Append( idPropPiece::AddVert( part, hash, in[j] ) );
		}

		for ( int j = 0; j < 3; j++ ) {
			const int k = ( j + 1 ) % 3;
			const int from = edges[( i * 3 + j ) * 2];
			const int to = edges[( i * 3 + j ) * 2 + 1];
			bool shared = false;
			for ( int e = edgeHash.First( edgeHash.GenerateKey( to, from ) ); e != -1 && !shared; e = edgeHash.Next( e ) ) {
				shared = edges[e * 2] == to && edges[e * 2 + 1] == from;
			}
			if ( shared || from == to ) {
				continue;
			}
			idDrawVert rim[4] = { out[k], out[j], in[j], in[k] };
			idVec3 normal = ( rim[2].xyz - rim[0].xyz ).Cross( rim[1].xyz - rim[0].xyz );
			if ( normal.Normalize() < 1e-6f ) {
				continue;
			}
			int index[4];
			for ( int r = 0; r < 4; r++ ) {
				rim[r].normal = normal;
				if ( r >= 2 ) {
					// or the texture would have no direction there
					rim[r].st += idVec2( 0.01f, 0.01f );
				}
				index[r] = idPropPiece::AddVert( part, hash, rim[r] );
			}
			part->indexes.Append( index[0] );
			part->indexes.Append( index[1] );
			part->indexes.Append( index[2] );
			part->indexes.Append( index[0] );
			part->indexes.Append( index[2] );
			part->indexes.Append( index[3] );
		}
	}
	vertHash.DeleteContents( true );
	for ( int i = 0; i < piece->parts.Num(); i++ ) {
		piece->parts[i]->verts.Condense();
		piece->parts[i]->indexes.Condense();
	}
	return piece;
}

/*
====================
CrumbleTri

	Squeezed while it is cut, for bits that are longer than wide. x of the frame is the grain.
====================
*/
static void CrumbleTri( idGlassBits &bits, const cutTri_t &tri, const idMat3 &entAxis, const idVec3 &entOrigin, const idVec3 &grain, const float bitArea,
						const float bitLength, const idVec3 &velocity, const float scatter, idRandom2 &random ) {
	idVec3 normal = FaceNormal( tri );
	if ( normal.Normalize() < 1e-6f ) {
		return;
	}
	idVec3 along = grain - normal * ( grain * normal );
	if ( along.Normalize() < 0.1f ) {
		idVec3 other;
		normal.NormalVectors( along, other );
	}
	idMat3 axis;
	axis[0] = along;
	axis[2] = normal;
	axis[1] = normal.Cross( along );

	const idVec3 &origin = tri.v[0].xyz;
	idGlassBits::glassPoly_t poly;
	poly.numPoints = 3;
	for ( int i = 0; i < 3; i++ ) {
		const cutTri_t &t = tri;
		const int j = ( i == 0 ) ? 0 : 3 - i;		// the bits go around the other way
		const idVec3 d = t.v[j].xyz - origin;
		poly.points[i].Set( ( d * axis[0] ) / bitLength, d * axis[1], t.v[j].st.x, t.v[j].st.y );
	}

	idList<idGlassBits::glassPoly_t> cut;
	cut.SetGranularity( 64 );
	idGlassBits::Cut( poly, bitArea / bitLength, random, cut );
	for ( int i = 0; i < cut.Num(); i++ ) {
		for ( int j = 0; j < cut[i].numPoints; j++ ) {
			cut[i].points[j].x *= bitLength;
		}
		// it is small enough already
		bits.Crumble( cut[i], entOrigin + origin * entAxis, axis * entAxis, idMath::INFINITY, velocity, scatter, random );
	}
}

/*
===============================================================================

	idPropBreaker

===============================================================================
*/

/*
====================
idPropBreaker::Clear
====================
*/
void idPropBreaker::Clear( void ) {
	worn.Clear();
	pieces.Clear();
}

/*
====================
idPropBreaker::Save
====================
*/
void idPropBreaker::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile, "propBreaker" );
	savefile->WriteInt( worn.Num() );
	for ( int i = 0; i < worn.Num(); i++ ) {
		worn[i].prop.Save( savefile );
		savefile->WriteFloat( worn[i].damage );
		savefile->WriteInt( worn[i].hits.Num() );
		for ( int j = 0; j < worn[i].hits.Num(); j++ ) {
			savefile->WriteVec3( worn[i].hits[j] );
		}
	}
	savefile->WriteInt( pieces.Num() );
	for ( int i = 0; i < pieces.Num(); i++ ) {
		pieces[i].Save( savefile );
	}
}

/*
====================
idPropBreaker::Restore
====================
*/
void idPropBreaker::Restore( idRestoreGame *savefile ) {
	idRestoreBlock block( savefile, "propBreaker" );
	int num;

	Clear();
	if ( !block.Found() ) {
		return;
	}
	savefile->ReadInt( num );
	worn.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		worn[i].prop.Restore( savefile );
		savefile->ReadFloat( worn[i].damage );
		int numHits;
		savefile->ReadInt( numHits );
		worn[i].hits.SetNum( numHits );
		for ( int j = 0; j < numHits; j++ ) {
			savefile->ReadVec3( worn[i].hits[j] );
		}
	}
	savefile->ReadInt( num );
	pieces.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		pieces[i].Restore( savefile );
	}
}

/*
====================
idPropBreaker::Wear

	True once it has had enough.
====================
*/
bool idPropBreaker::Wear( idEntity *prop, const float damage, const idVec3 *hit ) {
	const breakStyle_t *style = CanBreak( prop );
	if ( style == NULL || damage <= 0.0f ) {
		return false;
	}
	int num = -1;
	for ( int i = worn.Num() - 1; i >= 0; i-- ) {
		if ( worn[i].prop.GetEntity() == NULL ) {
			worn.RemoveIndex( i );
			if ( num > i ) {
				num--;
			}
		} else if ( worn[i].prop.GetEntity() == prop ) {
			num = i;
		}
	}
	if ( num < 0 ) {
		wear_t &wear = worn.Alloc();
		wear.prop = prop;
		wear.damage = 0.0f;
		num = worn.Num() - 1;
	}
	worn[num].damage += damage;
	if ( hit && style->cut == CUT_SIDES && worn[num].hits.Num() < MAX_HITS ) {
		const renderEntity_t *render = prop->GetRenderEntity();
		worn[num].hits.Append( ( *hit - render->origin ) * render->axis.Transpose() );
	}
	return worn[num].damage >= Toughness( *style, prop );
}

/*
====================
IsPipe
====================
*/
static bool IsPipe( const idEntity *ent, const idMaterial *material ) {
	const char *name = material->GetName();
	const propMaterial_t made = PropMaterial( material );	// nearly nothing in the levels says what it is
	// braided ones are cables, and the caps are painted on
	if ( idStr::FindText( name, "braid", false ) >= 0 || idStr::FindText( name, "decals/", false ) >= 0 || ( made != PROP_METAL && made != PROP_UNKNOWN ) ) {
		return false;
	}
	if ( idStr::FindText( name, "pipe", false ) >= 0 ) {
		return true;
	}
	return ent->entityNumber != ENTITYNUM_WORLD && ent->IsType( idStaticEntity::Type ) && idStr::FindText( ent->spawnArgs.GetString( "model" ), "pipe", false ) >= 0;
}

/*
====================
FindFlatScreens

	A trace goes through the surface of a screen, so what it finds is the case or the wall behind it.
====================
*/
static void FindFlatScreens( const idBounds &bounds, idList<idEntity *> &screens ) {
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		const renderEntity_t *render = ent->GetRenderEntity();
		if ( ( render->gui[0] == NULL && render->gui[1] == NULL && render->gui[2] == NULL ) || !ent->IsType( idStaticEntity::Type ) ) {
			continue;
		}
		idBounds absBounds;
		absBounds.FromTransformedBounds( render->bounds, render->origin, render->axis );
		if ( absBounds.IntersectsBounds( bounds ) ) {
			screens.Append( ent );
		}
	}
}

/*
====================
idPropBreaker::Hit
====================
*/
void idPropBreaker::Hit( const trace_t &collision, const idVec3 &dir, const char *damageDefName, const float damageScale ) {
	if ( !g_propBreak.GetBool() || gameLocal.isMultiplayer || gameLocal.isCoop || collision.fraction >= 1.0f || collision.c.entityNum == ENTITYNUM_NONE ) {
		return;
	}
	idEntity *ent = gameLocal.entities[collision.c.entityNum];
	const idDict *damageDef = gameLocal.FindEntityDefDict( damageDefName, false );
	if ( ent == NULL || damageDef == NULL ) {
		return;
	}
	const float damage = damageDef->GetInt( "damage" ) * damageScale;
	const float force = idMath::ClampFloat( 60.0f, 260.0f, 60.0f + 3.0f * damage );
	if ( damage <= 0.0f || ent->IsType( idActor::Type ) ) {
		return;
	}

	if ( collision.c.material && IsPipe( ent, collision.c.material ) ) {
		if ( gameLocal.random.RandomFloat() < LEAK_CHANCE ) {
			steamLeaks.Add( collision.c.point, collision.c.normal, idMath::ClampFloat( 0.3f, 1.0f, damage / 40.0f ), ent->entityNumber == ENTITYNUM_WORLD ? NULL : ent );
		}
		return;
	}
	if ( ShatterScreens( ent, collision.c.point, 2.0f, dir, force ) ) {
		return;
	}
	if ( ent->entityNumber == ENTITYNUM_WORLD ) {
		// the case of many a screen is part of the level
		idList<idEntity *> screens;
		FindFlatScreens( idBounds( collision.c.point ).Expand( 3.0f ), screens );
		for ( int i = 0; i < screens.Num(); i++ ) {
			ShatterScreens( screens[i], collision.c.point, 3.0f, dir, force );
		}
		return;
	}
	if ( Wear( ent, damage, &collision.c.point ) ) {
		Break( ent, collision.c.point, dir, force );
	}
}

/*
====================
idPropBreaker::Explosion
====================
*/
void idPropBreaker::Explosion( const idVec3 &origin, const idDict &damageDef, const float damageScale ) {
	idEntity *list[MAX_GENTITIES];

	if ( !g_propBreak.GetBool() || gameLocal.isMultiplayer || gameLocal.isCoop ) {
		return;
	}
	const float radius = damageDef.GetFloat( "radius", "50" );
	const float full = damageDef.GetFloat( "damage", "20" ) * damageScale;
	if ( radius < 1.0f || full <= 0.0f ) {
		return;
	}
	idList<idEntity *> screens;
	FindFlatScreens( idBounds( origin ).Expand( radius ), screens );
	for ( int i = 0; i < screens.Num(); i++ ) {
		idVec3 middle = screens[i]->GetRenderEntity()->bounds.GetCenter() * screens[i]->GetRenderEntity()->axis + screens[i]->GetRenderEntity()->origin;
		idVec3 dir = middle - origin;
		const float dist = dir.Normalize();
		trace_t trace;
		gameLocal.clip.TracePoint( trace, origin, middle - dir * Min( dist, 4.0f ), MASK_SOLID, NULL );
		if ( trace.fraction >= 1.0f && dist < radius ) {
			ShatterScreens( screens[i], origin, radius * 0.6f, dir, 100.0f + 200.0f * ( 1.0f - dist / radius ) );
		}
	}
	const int num = gameLocal.clip.EntitiesTouchingBounds( idBounds( origin ).Expand( radius ), -1, list, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		idEntity *ent = list[i];
		if ( !ent->IsType( idMoveable::Type ) && !ent->IsType( idStaticEntity::Type ) ) {
			continue;
		}
		const idBounds &bounds = ent->GetPhysics()->GetAbsBounds();
		idVec3 nearest;
		for ( int j = 0; j < 3; j++ ) {
			nearest[j] = idMath::ClampFloat( bounds[0][j], bounds[1][j], origin[j] );
		}
		const float share = 1.0f - ( nearest - origin ).Length() / radius;
		idVec3 damagePoint;
		if ( share <= 0.0f || !ent->CanDamage( origin, damagePoint ) ) {
			continue;
		}
		idVec3 dir = bounds.GetCenter() - origin;
		dir.Normalize();
		const float force = idMath::ClampFloat( 100.0f, 420.0f, 100.0f + 3.0f * full * share );
		if ( !ShatterScreens( ent, origin, radius * 0.6f, dir, force ) && Wear( ent, full * share ) ) {
			Break( ent, nearest, dir, force );
		}
	}
}

/*
====================
SpawnPiece
====================
*/
static idDebris *SpawnPiece( const renderEntity_t *looks ) {
	idDict args;

	args.Set( "classname", "debris_prop" );
	idEntity *ent = gameLocal.SpawnEntityType( idDebris::Type, &args );
	if ( ent == NULL || !ent->IsType( idDebris::Type ) ) {
		return NULL;
	}
	if ( looks ) {
		// its materials are those of the model, the same skin goes over them
		ent->GetRenderEntity()->customSkin = looks->customSkin;
		ent->GetRenderEntity()->customShader = looks->customShader;
		memcpy( ent->GetRenderEntity()->shaderParms, looks->shaderParms, sizeof( looks->shaderParms ) );
	}
	return static_cast<idDebris *>( ent );
}

/*
====================
idPropBreaker::Litter

	The oldest pieces make room for new ones.
====================
*/
void idPropBreaker::Litter( idDebris *piece ) {
	for ( int i = pieces.Num() - 1; i >= 0; i-- ) {
		if ( pieces[i].GetEntity() == NULL ) {
			pieces.RemoveIndex( i );
		}
	}
	while ( pieces.Num() >= g_propPieces.GetInteger() ) {
		pieces[0].GetEntity()->PostEventMS( &EV_Remove, 0 );
		pieces.RemoveIndex( 0 );
	}
	pieces.Alloc() = piece;
}

/*
====================
idPropBreaker::Break
====================
*/
bool idPropBreaker::Break( idEntity *prop, const idVec3 &point, const idVec3 &dir, const float force ) {
	const breakStyle_t *style = CanBreak( prop );
	if ( style == NULL || MustStay( prop ) || BlocksWay( prop ) ) {
		return false;
	}
	const renderEntity_t *render = prop->GetRenderEntity();
	const idRenderModel *model = render->hModel;
	const idVec3 entOrigin = render->origin;
	const idMat3 entAxis = render->axis;

	int numTris = 0;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		numTris += model->Surface( i )->geometry ? model->Surface( i )->geometry->numIndexes / 3 : 0;
	}
	if ( numTris == 0 || numTris > MAX_PROP_TRIS ) {
		return false;
	}

	chunk_t whole;
	whole.SetGranularity( 1024 );
	const idMaterial *mainMaterial = NULL;
	float mainArea = 0.0f;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surface = model->Surface( i );
		const idMaterial *material = surface->shader;
		if ( material == NULL || surface->geometry == NULL || !material->IsDrawn() || material->HasGui()
			|| ( material->Coverage() == MC_TRANSLUCENT && style->material != PROP_GLASS ) ) {
			continue;
		}
		const srfTriangles_t *tris = surface->geometry;
		const int first = whole.Num();
		for ( int j = 0; j + 2 < tris->numIndexes; j += 3 ) {
			cutTri_t tri;
			for ( int k = 0; k < 3; k++ ) {
				tri.v[k] = tris->verts[tris->indexes[j + k]];
			}
			tri.material = material;
			whole.Append( tri );
		}
		float area = 0.0f;
		for ( int j = first; j < whole.Num(); j++ ) {
			area += FaceNormal( whole[j] ).Length();
		}
		if ( area > mainArea ) {
			mainArea = area;
			mainMaterial = material;
		}
	}
	if ( mainMaterial == NULL ) {
		return false;
	}

	idRandom2 random( gameLocal.random.RandomInt() );
	const float size = SizeOf( prop );
	const int numPieces = idMath::ClampInt( 2, 28, idMath::Ftoi( style->numPieces * idMath::ClampFloat( 0.3f, 1.6f, size ) / ( 1.0f - style->crumble ) ) );
	idList<chunk_t *> chunks;
	CutUp( whole, *style, numPieces, random, chunks );
	if ( style->cut == CUT_SIDES ) {
		for ( int i = 0; i < worn.Num(); i++ ) {
			for ( int j = 0; worn[i].prop.GetEntity() == prop && j < worn[i].hits.Num(); j++ ) {
				// the last one tore it apart
				const float radius = HOLE_RADIUS * ( j == worn[i].hits.Num() - 1 ? 2.0f : 0.7f + 0.7f * random.RandomFloat() );
				PunchHole( chunks, worn[i].hits[j], radius, random.RandomFloat() * idMath::TWO_PI );
			}
		}
	}

	// what is closest to the blow crumbles
	const idVec3 blow = ( point - entOrigin ) * entAxis.Transpose();
	const idVec3 middle = BoundsOf( whole ).GetCenter();
	idList<float> dists;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		dists.Append( ( BoundsOf( *chunks[i] ).GetCenter() - blow ).Length() );
	}
	const int numCrumbled = idMath::Ftoi( chunks.Num() * style->crumble + 0.5f );
	idList<bool> crumbled;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		int closer = 0;
		for ( int j = 0; j < chunks.Num(); j++ ) {
			closer += dists[j] < dists[i] || ( dists[j] == dists[i] && j < i );
		}
		crumbled.Append( closer < numCrumbled );
	}

	// out of the way of its own pieces, and whatever stood on it falls
	idVec3 propVelocity = prop->GetPhysics()->GetLinearVelocity();
	const idBounds absBounds = prop->GetPhysics()->GetAbsBounds();
	idEntity *resting[64];
	const int numResting = gameLocal.clip.EntitiesTouchingBounds( absBounds.Expand( 2.0f ), CONTENTS_SOLID | CONTENTS_CORPSE, resting, 64 );
	prop->Hide();
	prop->GetPhysics()->SetContents( 0 );
	for ( int i = 0; i < numResting; i++ ) {
		if ( resting[i] != prop && resting[i]->IsType( idMoveable::Type ) ) {
			resting[i]->ActivatePhysics( prop );
		}
	}

	idVec3 up = -gameLocal.GetGravity();
	up.Normalize();
	const idSoundShader *bounceSound = style->bounceSound ? declManager->FindSound( style->bounceSound ) : NULL;
	idDebris *speaker = NULL;
	int numPassedOn = 0;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		if ( crumbled[i] ) {
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		FrameOf( *chunks[i], origin, axis );
		fold_t fold;
		if ( style->cut == CUT_SIDES ) {
			fold.Init( BoxSize( BoundsOf( *chunks[i] ) ).Length() * 0.7f, random );
		}
		idPropPiece *piece = MakePiece( *chunks[i], style->thickness, middle, origin, axis, style->cut == CUT_SIDES ? &fold : NULL );

		// The box around a piece is thicker than the piece, so it may stick in the floor. If there is no room at all it crumbles.
		const idMat3 worldAxis = axis * entAxis;
		const idVec3 inward = ( middle - origin ) * entAxis;
		idVec3 worldOrigin;
		idClipModel box( idTraceModel( idDebris::PieceClipBounds( piece->GetBounds() ) ) );
		bool fits = false;
		for ( int j = 0; j < 5 && !fits; j++ ) {
			worldOrigin = entOrigin + origin * entAxis + inward * ( 0.2f * j ) + up * 0.75f;
			fits = gameLocal.clip.Contents( worldOrigin, &box, worldAxis, MASK_SOLID, prop ) == 0;
		}
		if ( !fits ) {
			delete piece;
			crumbled[i] = true;
			continue;
		}
		idDebris *debris = SpawnPiece( render );
		if ( debris == NULL ) {
			delete piece;
			continue;
		}
		idVec3 away = worldOrigin - point;
		const float falloff = idMath::ClampFloat( 0.25f, 1.0f, 1.0f - away.Normalize() / ( 3.0f * CRATE_SIZE ) );
		const idVec3 velocity = propVelocity + dir * ( force * falloff * ( 0.4f + 0.6f * random.RandomFloat() ) )
			+ away * ( force * 0.35f * falloff ) + up * ( 30.0f + 40.0f * random.RandomFloat() );
		const idVec3 spin( random.CRandomFloat() * 7.0f, random.CRandomFloat() * 7.0f, random.CRandomFloat() * 7.0f );
		// all of them at once would be a rattle
		Litter( debris );
		debris->LaunchPiece( piece, worldOrigin, worldAxis, velocity, spin, style->mass, style->bounce, ( i & 3 ) == 0 ? bounceSound : NULL );
		fireSpread.PassOn( prop, debris, numPassedOn++ < MAX_BURNING_PIECES );
		if ( speaker == NULL ) {
			speaker = debris;
		}
	}

	float crumbledArea = 0.0f;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		crumbledArea += crumbled[i] ? AreaOf( *chunks[i] ) : 0.0f;
	}
	// cardboard and the like has no bits, a piece without room is just gone
	if ( crumbledArea > 0.0f && style->bitArea > 0.0f ) {
		idPropPiece *heap = new idPropPiece;
		const float bitArea = Max( style->bitArea, crumbledArea / MAX_BREAK_BITS );
		heap->bitMaterial = mainMaterial;
		for ( int i = 0; i < chunks.Num(); i++ ) {
			if ( !crumbled[i] ) {
				continue;
			}
			idVec3 origin;
			idMat3 axis;
			FrameOf( *chunks[i], origin, axis );
			for ( int j = 0; j < chunks[i]->Num(); j++ ) {
				const cutTri_t &tri = ( *chunks[i] )[j];
				// their picture would be somewhere else on the main one, and a very detailed model has too many
				if ( tri.material != mainMaterial || random.RandomFloat() * bitArea > FaceNormal( tri ).Length() ) {
					continue;
				}
				CrumbleTri( heap->bits, tri, entAxis, entOrigin, axis[0], bitArea, style->bitLength, propVelocity + dir * ( force * 0.6f ) + up * 30.0f, force * 0.4f, random );
			}
		}
		idDebris *debris = heap->bits.Num() > 0 ? SpawnPiece( render ) : NULL;
		if ( debris ) {
			Litter( debris );
			debris->LaunchPiece( heap, vec3_origin, mat3_identity, vec3_origin, vec3_origin, 0.0f, 0.0f, NULL );
			fireSpread.PassOn( prop, debris, false );
		} else {
			delete heap;
		}
	}
	chunks.DeleteContents( true );

	if ( speaker ) {
		speaker->StartSoundShader( declManager->FindSound( style->breakSound ), SND_CHANNEL_ANY, 0, false, NULL );
	}
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idDebris::Type ) && static_cast<idDebris *>( ent )->IsPieceOf( prop ) ) {
			ent->PostEventMS( &EV_Remove, 0 );
		}
	}
	prop->PostEventMS( &EV_Remove, 0 );
	return true;
}

/*
====================
idPropBreaker::ShatterScreens

	The screens of an entity within reach. Its glass falls out except for the jagged rest around the edge, and behind it is
	nothing but black. True if one broke.
====================
*/
bool idPropBreaker::ShatterScreens( idEntity *prop, const idVec3 &point, const float reach, const idVec3 &dir, const float force ) {
	renderEntity_t *render = prop->GetRenderEntity();
	const idRenderModel *model = render->hModel;
	// a PDA has a screen as well, but it is there to be picked up. And what is behind the glass doesn't move along.
	if ( !prop->IsType( idStaticEntity::Type ) ) {
		return false;
	}
	if ( model == NULL || render->callback != NULL || prop->IsHidden() || model->IsDynamicModel() != DM_STATIC ) {
		return false;
	}
	bool broke = false;
	int stays = -1;		// not known yet
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surface = model->Surface( i );
		const srfTriangles_t *tris = surface->geometry;
		const int guiNum = surface->shader ? surface->shader->GetEntityGui() - 1 : -1;
		if ( tris == NULL || guiNum < 0 || guiNum >= MAX_RENDERENTITY_GUI || render->gui[guiNum] == NULL ) {
			continue;
		}
		// one with buttons opens a door or heals
		if ( render->gui[guiNum]->IsInteractive() ) {
			continue;
		}
		const idVec3 local = ( point - render->origin ) * render->axis.Transpose();
		if ( tris->bounds.Expand( reach ).ContainsPoint( local ) == false ) {
			continue;
		}
		if ( stays < 0 ) {
			stays = MustStay( prop );
		}
		if ( stays ) {
			return false;
		}

		chunk_t screen;
		for ( int j = 0; j + 2 < tris->numIndexes; j += 3 ) {
			cutTri_t tri;
			for ( int k = 0; k < 3; k++ ) {
				tri.v[k] = tris->verts[tris->indexes[j + k]];
			}
			tri.material = declManager->FindMaterial( SCREEN_BACK );
			screen.Append( tri );
		}
		idVec3 origin;
		idMat3 axis;
		FrameOf( screen, origin, axis );
		idBounds flat;
		flat.Clear();
		for ( int j = 0; j < screen.Num(); j++ ) {
			for ( int k = 0; k < 3; k++ ) {
				const idVec3 d = screen[j].v[k].xyz - origin;
				flat.AddPoint( idVec3( d * axis[0], d * axis[1], 0.0f ) );
			}
		}

		idPropPiece *piece = new idPropPiece;
		piece->bitMaterial = declManager->FindMaterial( SCREEN_GLASS );
		idPropPiece *back = new idPropPiece;		// apart from the glass, it stays as long as the case does
		idPropPiece::piecePart_t *part = back->PartFor( screen[0].material );
		const float bitArea = Max( 0.35f, AreaOf( screen ) / MAX_BREAK_BITS );
		const idVec3 worldNormal = axis[2] * render->axis;
		const float rim = 0.12f * Min( BoxSize( flat ).x, BoxSize( flat ).y );
		for ( int j = 0; j < screen.Num(); j++ ) {
			for ( int k = 0; k < 3; k++ ) {
				idDrawVert v = screen[j].v[k];
				v.xyz = render->origin + v.xyz * render->axis;
				v.normal = worldNormal;
				part->indexes.Append( part->verts.Append( v ) );
			}
			idGlassBits::glassPoly_t poly;
			poly.numPoints = 3;
			for ( int k = 0; k < 3; k++ ) {
				const idDrawVert &v = screen[j].v[k == 0 ? 0 : 3 - k];
				const idVec3 d = v.xyz - origin;
				poly.points[k].Set( d * axis[0], d * axis[1], v.st.x, v.st.y );
			}
			idList<idGlassBits::glassPoly_t> cut;
			cut.SetGranularity( 256 );
			idGlassBits::Cut( poly, bitArea, piece->random, cut );
			const idVec3 worldOrigin = render->origin + origin * render->axis;
			for ( int k = 0; k < cut.Num(); k++ ) {
				const idVec2 c = cut[k].Center();
				const float edge = Min( Min( c.x - flat[0].x, flat[1].x - c.x ), Min( c.y - flat[0].y, flat[1].y - c.y ) );
				if ( edge < rim * ( 0.3f + piece->random.RandomFloat() ) ) {
					piece->bits.AddResting( cut[k], worldOrigin + worldNormal * 0.1f, axis * render->axis );
				} else {
					// out of the screen, whatever way the shot went
					const idVec3 out = dir - worldNormal * ( 2.0f * Min( 0.0f, dir * worldNormal ) );
					piece->bits.Crumble( cut[k], worldOrigin + worldNormal * 0.2f, axis * render->axis, idMath::INFINITY, out * ( force * 0.35f ), force * 0.2f, piece->random );
				}
			}
		}
		idDebris *debris = SpawnPiece( NULL );
		idDebris *dark = SpawnPiece( NULL );
		if ( debris == NULL || dark == NULL ) {
			delete debris;
			delete dark;
			delete piece;
			delete back;
			continue;
		}
		dark->LaunchPiece( back, vec3_origin, mat3_identity, vec3_origin, vec3_origin, 0.0f, 0.0f, NULL );
		dark->SetPieceOf( prop );
		Litter( debris );
		debris->LaunchPiece( piece, vec3_origin, mat3_identity, vec3_origin, vec3_origin, 0.0f, 0.0f, NULL );
		render->gui[guiNum] = NULL;		// nothing is drawn there any more
		const idVec3 middle = render->origin + origin * render->axis + worldNormal * 1.0f;
		idMat3 fxAxis = worldNormal.ToMat3();
		idEntityFx::StartFx( "fx/sparks", &middle, &fxAxis, NULL, false );
		idElectricArcs::Broken( middle, worldNormal );
		prop->StartSoundShader( declManager->FindSound( "glass_shatter" ), SND_CHANNEL_ANY, 0, false, NULL );
		broke = true;
	}
	if ( broke ) {
		prop->UpdateVisuals();
	}
	return broke;
}
