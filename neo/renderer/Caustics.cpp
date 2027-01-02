/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The surfaces that make light ripples, see Caustics.h.
//
// A window behind the player still lights the floor in front of him, so what the view sees is not enough. A few times a
// second the entities around the viewer are searched instead (the rooms of the level are entities too), and what they
// have of liquid surfaces and window panes is kept until the next search. Between two searches only the kept ones are
// looked at again, for a pane that moves with its door.
//
// Cost here: a walk over the level's entities every quarter of a second, which reads the surfaces of those in reach,
// and a walk through the vertices of each pane found.

#include "sys/platform.h"

#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"
#include "renderer/Caustics.h"

idCVar r_vkCaustics( "r_vkCaustics", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"light ripples from water and glass: water throws a moving net of light onto the walls above it and the floor below it, "
	"window panes leave faint bands of light behind them and a patch of light in front of them. 0 = none, as before" );
idCVar r_vkCausticsSurfaces( "r_vkCausticsSurfaces", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"light ripples: the most liquid surfaces and panes that make them at once, the nearest ones", 1, CAUSTICS_MAX_SURFACES );
idCVar r_vkCausticsReach( "r_vkCausticsReach", "384", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: how far from a liquid surface or a pane they show, in world units", 32.0f, 2048.0f );

static const int	CAUSTICS_KEPT = 64;					// surfaces of one search, the nearest ones
static const int	CAUSTICS_SEARCH_MSEC = 250;
static const float	CAUSTICS_SEARCH_MOVE = 64.0f;		// or once the viewer went this far
static const int	CAUSTICS_MAX_FIT_VERTS = 512;		// of a surface that are looked at
static const float	CAUSTICS_MIN_EXTENT = 6.0f;			// half size: smaller surfaces make no ripples worth their cost
static const float	CAUSTICS_MIN_PANE = 10.0f;			// half size: smaller panes, and the narrow sides of thick ones, make none
static const float	CAUSTICS_PANE_DEPTH = 24.0f;		// a pane's two sides are at most this far apart
static const int	CAUSTICS_MAX_PARTS = 6;				// panes of one surface that make ripples, the first found
static const float	CAUSTICS_TUBE_UNLIKE = 0.3f;		// a tube's two sizes across differ by at most this share
static const float	CAUSTICS_SAME = 4.0f;				// two surfaces this close in place and size are one

// wave numbers and speeds of the water's wave trains relative to the longest one (the shader has the same
// wave numbers). Deep water waves: the speed grows with the square root of the wave number.
static const float	causticWaveNumbers[CAUSTICS_WAVES] = { 1.0f, 1.55f, 2.4f, 3.7f, 5.8f, 8.9f, 13.8f, 21.4f };
static const float	CAUSTICS_BASE_SPEED = 1.1f;			// of the longest train, radians per second

typedef struct {
	int					entityIndex;
	int					surfaceNum;
	int					part;				// which of the surface's panes
	const idRenderModel *	model;			// compared only
	idVec3				origin;				// of the entity when the rectangle was made
	idMat3				axis;
	float				distance;			// from the viewer at the search
	causticSurface_t	surface;
} causticEntry_t;

static struct {
	const idRenderWorld *	world;
	int					searchTime;			// renderView.time of the last search
	idVec3				searchOrigin;
	int					numEntries;
	causticEntry_t		entries[CAUSTICS_KEPT];	// nearest first
} caustics;

/*
====================
R_Caustics_FitWater

	Liquids lie level: the top of the surface's bounds (local: in the entity's space)
====================
*/
static bool R_Caustics_FitWater( const idBounds &local, const idVec3 &origin, const idMat3 &axis, causticSurface_t &out ) {
	idBounds b;
	b.FromTransformedBounds( local, origin, axis );
	const idVec3 size = b[1] - b[0];
	// falls and tanks seen from the side are walls of liquid, as for the ripple field (LiquidRipples.cpp)
	if ( size.z > 64.0f || size.z > Max( size.x, size.y ) ) {
		return false;
	}
	out.center.Set( 0.5f * ( b[0].x + b[1].x ), 0.5f * ( b[0].y + b[1].y ), b[1].z );
	out.axis.Identity();
	out.extents[0] = 0.5f * size.x;
	out.extents[1] = 0.5f * size.y;
	out.type = CAUSTIC_WATER;
	out.whole = 1.0f;
	return out.extents[0] >= CAUSTICS_MIN_EXTENT && out.extents[1] >= CAUSTICS_MIN_EXTENT;
}

/*
====================
R_Caustics_FitPanes

	The flat rectangles around a glass surface's triangles. The level compiler makes one surface of all the glass of
	a model, so a booth with three windows is one surface and so is a thick pane, whose two sides are two sheets of
	triangles: the triangles are sorted by the plane they lie in, planes that lie close behind each other count as
	one pane, and every pane that is large enough gets its rectangle.
	Returns how many, at most CAUSTICS_MAX_PARTS.
====================
*/
static int R_Caustics_FitPanes( const srfTriangles_t *tri, const idVec3 &origin, const idMat3 &axis, causticSurface_t out[CAUSTICS_MAX_PARTS] ) {
	typedef struct {
		idVec3	normal;		// faces the way of its first triangle
		float	dist;		// of its first triangle
		float	area;
		idVec3	mins, maxs;	// along side, up, normal
		idVec3	side, up;
	} pane_t;
	pane_t panes[CAUSTICS_MAX_PARTS];
	int numPanes = 0;

	if ( !tri->verts || !tri->indexes || tri->numIndexes < 3 ) {
		return 0;
	}
	const int triStep = Max( 1, tri->numIndexes / 3 / CAUSTICS_MAX_FIT_VERTS ) * 3;
	for ( int i = 0; i + 2 < tri->numIndexes; i += triStep ) {
		idVec3 corners[3];
		for ( int c = 0; c < 3; c++ ) {
			corners[c] = origin + tri->verts[ tri->indexes[i + c] ].xyz * axis;
		}
		idVec3 normal = ( corners[1] - corners[0] ).Cross( corners[2] - corners[0] );
		const float area = 0.5f * normal.Normalize() * ( triStep / 3 );
		if ( area <= 0.0f ) {
			continue;
		}
		pane_t *pane = NULL;
		for ( int n = 0; n < numPanes && !pane; n++ ) {
			const float facing = normal * panes[n].normal;
			if ( idMath::Fabs( facing ) > 0.985f && idMath::Fabs( corners[0] * panes[n].normal - panes[n].dist ) < CAUSTICS_PANE_DEPTH ) {
				pane = &panes[n];
			}
		}
		if ( !pane ) {
			if ( numPanes == CAUSTICS_MAX_PARTS ) {
				continue;
			}
			pane = &panes[numPanes++];
			pane->normal = normal;
			pane->dist = corners[0] * normal;
			pane->area = 0.0f;
			// the sides: level and upright for a window in a wall
			if ( idMath::Fabs( normal.z ) < 0.9f ) {
				pane->side = idVec3( 0.0f, 0.0f, 1.0f ).Cross( normal );
			} else {
				pane->side = idVec3( 1.0f, 0.0f, 0.0f ) - normal * normal.x;
			}
			pane->side.Normalize();
			pane->up = normal.Cross( pane->side );
			pane->mins.Set( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY );
			pane->maxs = -pane->mins;
		}
		pane->area += area;
		for ( int c = 0; c < 3; c++ ) {
			const idVec3 local( corners[c] * pane->side, corners[c] * pane->up, corners[c] * pane->normal );
			for ( int a = 0; a < 3; a++ ) {
				pane->mins[a] = Min( pane->mins[a], local[a] );
				pane->maxs[a] = Max( pane->maxs[a], local[a] );
			}
		}
	}

	int num = 0;
	for ( int n = 0; n < numPanes; n++ ) {
		const pane_t &pane = panes[n];
		causticSurface_t &s = out[num];
		const idVec3 mid = ( pane.mins + pane.maxs ) * 0.5f;
		s.extents[0] = 0.5f * ( pane.maxs[0] - pane.mins[0] );
		s.extents[1] = 0.5f * ( pane.maxs[1] - pane.mins[1] );
		if ( s.extents[0] < CAUSTICS_MIN_PANE || s.extents[1] < CAUSTICS_MIN_PANE ) {
			continue;	// also the narrow sides of a thick pane
		}
		s.axis[0] = pane.side;
		s.axis[1] = pane.up;
		s.axis[2] = pane.normal;
		s.center = pane.side * mid[0] + pane.up * mid[1] + pane.normal * mid[2];
		s.type = CAUSTIC_GLASS;
		// A pane with a hole shot into it (idBrittleFracture) gathers less light, and the light that comes through the
		// hole has no ripples. There is one rectangle, so the ripples fade with the glass that is gone. A pane has
		// one sheet of triangles or two.
		const float covered = pane.area / ( 4.0f * s.extents[0] * s.extents[1] );
		s.whole = idMath::ClampFloat( 0.0f, 1.0f, ( covered > 1.25f ? 0.5f * covered : covered ) * 1.1f );
		if ( s.whole > 0.2f ) {
			num++;
		}
	}
	return num;
}

/*
====================
R_Caustics_FitTube

	Glass that is round: the tubes, tanks and bell jars of the labs. Round means round about one of the model's
	three axes, which is how they are all built; a box of glass, whose corners are far from its middle line, is none.
====================
*/
static bool R_Caustics_FitTube( const srfTriangles_t *tri, const idVec3 &origin, const idMat3 &axis, causticSurface_t &out ) {
	if ( !tri->verts || tri->numVerts < 8 ) {
		return false;
	}
	const idVec3 size = tri->bounds[1] - tri->bounds[0];
	const idVec3 mid = tri->bounds.GetCenter();
	// along the axis across which the two other sizes are most alike
	int along = 0;
	float best = idMath::INFINITY;
	for ( int a = 0; a < 3; a++ ) {
		const float u = size[( a + 1 ) % 3], v = size[( a + 2 ) % 3];
		const float unlike = idMath::Fabs( u - v ) / Max( Max( u, v ), 1.0f );
		if ( unlike < best ) {
			best = unlike;
			along = a;
		}
	}
	const int u = ( along + 1 ) % 3, v = ( along + 2 ) % 3;
	const float radius = 0.25f * ( size[u] + size[v] );
	if ( best > CAUSTICS_TUBE_UNLIKE || radius < CAUSTICS_MIN_EXTENT || size[along] < 2.0f * CAUSTICS_MIN_EXTENT ) {
		return false;
	}
	// the wall of a tube is at its radius; a box has its vertices at 1.4 times that
	int onWall = 0, looked = 0;
	const int vertStep = Max( 1, tri->numVerts / CAUSTICS_MAX_FIT_VERTS );
	for ( int i = 0; i < tri->numVerts; i += vertStep ) {
		const idVec3 p = tri->verts[i].xyz - mid;
		const float far = idMath::Sqrt( p[u] * p[u] + p[v] * p[v] ) / radius;
		onWall += ( far > 0.8f && far < 1.15f ) ? 1 : 0;
		looked++;
	}
	if ( onWall * 10 < looked * 6 ) {
		return false;
	}
	out.center = origin + mid * axis;
	out.axis[2] = axis[along];
	out.axis[0] = axis[u];
	out.axis[1] = axis[v];
	out.extents[0] = radius;
	out.extents[1] = 0.5f * size[along];
	out.type = CAUSTIC_TUBE;
	out.whole = 1.0f;
	return true;
}

/*
====================
R_Caustics_Distance

	From a point to the nearest point of a surface's rectangle
====================
*/
static float R_Caustics_Distance( const causticSurface_t &s, const idVec3 &p ) {
	const idVec3 local = p - s.center;
	if ( s.type == CAUSTIC_TUBE ) {
		const float along = local * s.axis[2];
		const float across = Max( ( local - s.axis[2] * along ).Length() - s.extents[0], 0.0f );
		const float past = Max( idMath::Fabs( along ) - s.extents[1], 0.0f );
		return idMath::Sqrt( across * across + past * past );
	}
	const float u = Max( idMath::Fabs( local * s.axis[0] ) - s.extents[0], 0.0f );
	const float v = Max( idMath::Fabs( local * s.axis[1] ) - s.extents[1], 0.0f );
	const float n = local * s.axis[2];
	return idMath::Sqrt( u * u + v * v + n * n );
}

/*
====================
R_Caustics_Fit

	The rectangles and tubes of surface surfaceNum of an entity, and how many: 0 when it is neither liquid nor glass,
	or has no shape that fits
====================
*/
static int R_Caustics_Fit( const idRenderEntityLocal *def, int surfaceNum, causticSurface_t out[CAUSTICS_MAX_PARTS], const char **why = NULL ) {
	const char *unused;
	const char *&reason = why ? *why : unused;
	reason = NULL;
	const idRenderModel *model = def->parms.hModel;
	if ( surfaceNum < 0 || surfaceNum >= model->NumSurfaces() ) {
		return 0;
	}
	const modelSurface_t *surf = model->Surface( surfaceNum );
	const srfTriangles_t *tri = surf->geometry;
	const idMaterial *material = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
	if ( !tri || !material || !material->IsDrawn() ) {
		return 0;
	}
	if ( material->GetPostProcessOverlay() != NULL || material->GetSurfaceType() == SURFTYPE_LIQUID ) {
		reason = "liquid that is no level pool";
		return R_Caustics_FitWater( tri->bounds, def->parms.origin, def->parms.axis, out[0] ) ? 1 : 0;
	}
	if ( R_GlassReflectStage( material ) == GLASS_NONE ) {
		return 0;
	}
	if ( !R_IsWindowPane( material, model ) ) {
		reason = "glass that is no pane to look through (a screen, a picture, not see-through)";
		return 0;
	}
	reason = "glass that is neither flat nor a tube, or under 20 units";
	const int num = R_Caustics_FitPanes( tri, def->parms.origin, def->parms.axis, out );
	if ( num > 0 ) {
		return num;
	}
	return R_Caustics_FitTube( tri, def->parms.origin, def->parms.axis, out[0] ) ? 1 : 0;
}

/*
====================
R_Caustics_List_f

	listCaustics: every liquid and glass surface of the level, and whether it makes light ripples. For finding out
	why a window or a pool makes none.
====================
*/
void R_Caustics_List_f( const idCmdArgs &args ) {
	const idRenderWorldLocal *world = tr.primaryWorld;
	if ( !world ) {
		return;
	}
	int numFit = 0, numNot = 0;
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel ) {
			continue;
		}
		const idRenderModel *model = def->parms.hModel;
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			causticSurface_t parts[CAUSTICS_MAX_PARTS];
			const char *why;
			const int numParts = model->IsDynamicModel() == DM_STATIC ? R_Caustics_Fit( def, s, parts, &why ) : 0;
			const bool fits = numParts > 0;
			const modelSurface_t *surf = model->Surface( s );
			if ( !fits && model->IsDynamicModel() != DM_STATIC ) {
				const idMaterial *material = surf->shader;
				if ( !material || ( R_GlassReflectStage( material ) == GLASS_NONE && material->GetSurfaceType() != SURFTYPE_LIQUID ) ) {
					continue;
				}
				why = "on a model that changes its shape";
			} else if ( !fits && !why ) {
				continue;	// neither glass nor liquid
			}
			idBounds b;
			b.FromTransformedBounds( surf->geometry ? surf->geometry->bounds : def->referenceBounds, def->parms.origin, def->parms.axis );
			const idVec3 mid = b.GetCenter(), size = b[1] - b[0];
			static const char *kinds[] = { "WATER  ", "PANE   ", "TUBE   " };
			common->Printf( "%s %i %-40s at %5.0f %5.0f %5.0f size %4.0f %4.0f %4.0f %s%s%s\n", fits ? kinds[parts[0].type] : "none   ", numParts, surf->shader->GetName(),
				mid.x, mid.y, mid.z, size.x, size.y, size.z, model->Name(), fits ? "" : ": ", fits ? "" : why );
			( fits ? numFit : numNot )++;
		}
	}
	common->Printf( "%i surfaces make light ripples, %i liquid or glass surfaces make none\n", numFit, numNot );
}

/*
====================
R_Caustics_Keep

	Into the list, which stays sorted by distance and drops the farthest when it is full
====================
*/
static void R_Caustics_Keep( const idRenderEntityLocal *def, int surfaceNum, int part, const causticSurface_t &surface, const idVec3 &viewOrigin, float farthest ) {
	const float distance = R_Caustics_Distance( surface, viewOrigin );
	if ( distance > farthest ) {
		return;
	}
	// the two sides of a pane, the inside and the outside of a tube: one surface each for the modeller, one here
	for ( int i = 0; i < caustics.numEntries; i++ ) {
		const causticSurface_t &other = caustics.entries[i].surface;
		if ( other.type == surface.type && ( other.center - surface.center ).LengthSqr() < CAUSTICS_SAME * CAUSTICS_SAME
			&& idMath::Fabs( other.extents[0] - surface.extents[0] ) < CAUSTICS_SAME && idMath::Fabs( other.extents[1] - surface.extents[1] ) < CAUSTICS_SAME ) {
			return;
		}
	}
	int slot = caustics.numEntries;
	if ( slot == CAUSTICS_KEPT ) {
		if ( distance >= caustics.entries[slot - 1].distance ) {
			return;
		}
		slot--;
	} else {
		caustics.numEntries++;
	}
	for ( ; slot > 0 && caustics.entries[slot - 1].distance > distance; slot-- ) {
		caustics.entries[slot] = caustics.entries[slot - 1];
	}
	causticEntry_t &entry = caustics.entries[slot];
	entry.entityIndex = def->index;
	entry.surfaceNum = surfaceNum;
	entry.part = part;
	entry.model = def->parms.hModel;
	entry.origin = def->parms.origin;
	entry.axis = def->parms.axis;
	entry.distance = distance;
	entry.surface = surface;
}

/*
====================
R_Caustics_Search

	The liquid surfaces and panes of the entities around the viewer
====================
*/
static void R_Caustics_Search( const idRenderWorldLocal *world, const idVec3 &viewOrigin, float farthest ) {
	caustics.numEntries = 0;
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel || def->parms.weaponDepthHack || def->parms.modelDepthHack != 0.0f ) {
			continue;
		}
		idBounds bounds;
		bounds.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
		if ( bounds.Expand( farthest ).ContainsPoint( viewOrigin ) == false ) {
			continue;
		}
		const idRenderModel *model = def->parms.hModel;
		causticSurface_t surface;
		causticSurface_t parts[CAUSTICS_MAX_PARTS];
		if ( dynamic_cast<const idRenderModelLiquid *>( model ) != NULL ) {
			// func_liquid: its surface is made anew for every view, its bounds stay
			if ( R_Caustics_FitWater( def->referenceBounds, def->parms.origin, def->parms.axis, surface ) ) {
				R_Caustics_Keep( def, -1, 0, surface, viewOrigin, farthest );
			}
			continue;
		}
		if ( model->IsDynamicModel() != DM_STATIC ) {
			continue;	// monsters and particles: no pools, no panes
		}
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			const int numParts = R_Caustics_Fit( def, s, parts );
			for ( int part = 0; part < numParts; part++ ) {
				R_Caustics_Keep( def, s, part, parts[part], viewOrigin, farthest );
			}
		}
	}
}

/*
====================
R_Caustics_AddView

	Front end, R_RenderView after the surfaces are added: the surfaces nearest to the viewer, in frame memory.
	NULL when there are none; views of mirrors and cameras, and worlds that are no level, get none.
====================
*/
causticsView_t *R_Caustics_AddView( viewDef_t *viewDef ) {
	if ( !r_vkCaustics.GetBool() || !viewDef || viewDef->isSubview || !viewDef->renderWorld ) {
		return NULL;
	}
	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( viewDef->renderWorld );
	if ( world->mapName.Length() == 0 ) {
		return NULL;	// the worlds of the menus and of the screens in a level
	}
	const int time = viewDef->renderView.time;
	const idVec3 &viewOrigin = viewDef->renderView.vieworg;
	// the ripples of a surface show up to reach away from it, and the view sees them from afar
	const float farthest = r_vkCausticsReach.GetFloat() * 4.0f;

	if ( world != caustics.world || time < caustics.searchTime || time - caustics.searchTime >= CAUSTICS_SEARCH_MSEC
		|| ( viewOrigin - caustics.searchOrigin ).LengthSqr() > CAUSTICS_SEARCH_MOVE * CAUSTICS_SEARCH_MOVE ) {
		caustics.world = world;
		caustics.searchTime = time;
		caustics.searchOrigin = viewOrigin;
		R_Caustics_Search( world, viewOrigin, farthest );
	}

	const int most = idMath::ClampInt( 1, CAUSTICS_MAX_SURFACES, r_vkCausticsSurfaces.GetInteger() );
	causticsView_t *view = NULL;
	for ( int i = 0; i < caustics.numEntries && ( !view || view->numSurfaces < most ); i++ ) {
		causticEntry_t &e = caustics.entries[i];
		// an entity that moved takes its surface along, one that went takes it away
		const idRenderEntityLocal *def = e.entityIndex < world->entityDefs.Num() ? world->entityDefs[ e.entityIndex ] : NULL;
		if ( !def || def->parms.hModel != e.model ) {
			continue;
		}
		if ( def->parms.origin != e.origin || def->parms.axis != e.axis ) {
			causticSurface_t parts[CAUSTICS_MAX_PARTS];
			if ( e.surfaceNum < 0 || R_Caustics_Fit( def, e.surfaceNum, parts ) <= e.part ) {
				continue;	// until the next search
			}
			e.surface = parts[e.part];
			e.origin = def->parms.origin;
			e.axis = def->parms.axis;
		}
		if ( !view ) {
			view = (causticsView_t *)R_FrameAlloc( sizeof( causticsView_t ) );
			view->numSurfaces = 0;
		}
		view->surfaces[ view->numSurfaces++ ] = e.surface;
	}
	if ( !view ) {
		return NULL;
	}
	// here and not in the shader: a float of the level's time in seconds has no bits left for a phase after an hour
	const double seconds = time * 0.001;
	for ( int i = 0; i < CAUSTICS_WAVES; i++ ) {
		const double speed = CAUSTICS_BASE_SPEED * sqrt( (double)causticWaveNumbers[i] );
		view->phases[i] = (float)fmod( seconds * speed, 2.0 * idMath::PI );
	}
	return view;
}
