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
static const float	CAUSTICS_PANE_DEPTH = 8.0f;			// a pane's two sides are at most this far apart

// wave numbers and speeds of the water's wave trains relative to the longest one (the shader has the same
// wave numbers). Deep water waves: the speed grows with the square root of the wave number.
static const float	causticWaveNumbers[CAUSTICS_WAVES] = { 1.0f, 1.55f, 2.4f, 3.7f, 5.8f, 8.9f, 13.8f, 21.4f };
static const float	CAUSTICS_BASE_SPEED = 1.1f;			// of the longest train, radians per second

typedef struct {
	int					entityIndex;
	int					surfaceNum;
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
	return out.extents[0] >= CAUSTICS_MIN_EXTENT && out.extents[1] >= CAUSTICS_MIN_EXTENT;
}

/*
====================
R_Caustics_FitPane

	The flat rectangle around a pane's triangles. A pane that is a thin box has two large sides that face away
	from each other, so the normals are added up facing the way of the first.
====================
*/
static bool R_Caustics_FitPane( const srfTriangles_t *tri, const idVec3 &origin, const idMat3 &axis, causticSurface_t &out ) {
	if ( !tri->verts || !tri->indexes || tri->numIndexes < 3 ) {
		return false;
	}
	const int triStep = Max( 1, tri->numIndexes / 3 / CAUSTICS_MAX_FIT_VERTS ) * 3;
	idVec3 normal = vec3_origin;
	for ( int i = 0; i + 2 < tri->numIndexes; i += triStep ) {
		const idVec3 &a = tri->verts[ tri->indexes[i] ].xyz;
		const idVec3 &b = tri->verts[ tri->indexes[i + 1] ].xyz;
		const idVec3 &c = tri->verts[ tri->indexes[i + 2] ].xyz;
		const idVec3 n = ( b - a ).Cross( c - a );
		normal += ( n * normal < 0.0f ) ? -n : n;
	}
	normal = normal * axis;
	if ( normal.Normalize() < 1.0f ) {
		return false;
	}
	// the sides: level and upright for a window in a wall
	idVec3 side;
	if ( idMath::Fabs( normal.z ) < 0.9f ) {
		side = idVec3( 0.0f, 0.0f, 1.0f ).Cross( normal );
	} else {
		side = idVec3( 1.0f, 0.0f, 0.0f ) - normal * normal.x;
	}
	side.Normalize();
	out.axis[0] = side;
	out.axis[1] = normal.Cross( side );
	out.axis[2] = normal;

	idVec3 mins( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY );
	idVec3 maxs = -mins;
	const int vertStep = Max( 1, tri->numVerts / CAUSTICS_MAX_FIT_VERTS );
	for ( int i = 0; i < tri->numVerts; i += vertStep ) {
		const idVec3 p = origin + tri->verts[i].xyz * axis;
		for ( int a = 0; a < 3; a++ ) {
			const float d = p * out.axis[a];
			mins[a] = Min( mins[a], d );
			maxs[a] = Max( maxs[a], d );
		}
	}
	if ( maxs[2] - mins[2] > CAUSTICS_PANE_DEPTH ) {
		return false;	// bent glass, or a block of it
	}
	const idVec3 mid = ( mins + maxs ) * 0.5f;
	out.center = out.axis[0] * mid[0] + out.axis[1] * mid[1] + out.axis[2] * mid[2];
	out.extents[0] = 0.5f * ( maxs[0] - mins[0] );
	out.extents[1] = 0.5f * ( maxs[1] - mins[1] );
	out.type = CAUSTIC_GLASS;
	return out.extents[0] >= CAUSTICS_MIN_EXTENT && out.extents[1] >= CAUSTICS_MIN_EXTENT;
}

/*
====================
R_Caustics_Distance

	From a point to the nearest point of a surface's rectangle
====================
*/
static float R_Caustics_Distance( const causticSurface_t &s, const idVec3 &p ) {
	const idVec3 local = p - s.center;
	const float u = Max( idMath::Fabs( local * s.axis[0] ) - s.extents[0], 0.0f );
	const float v = Max( idMath::Fabs( local * s.axis[1] ) - s.extents[1], 0.0f );
	const float n = local * s.axis[2];
	return idMath::Sqrt( u * u + v * v + n * n );
}

/*
====================
R_Caustics_Fit

	The rectangle of surface surfaceNum of an entity; false when it is neither a liquid nor a pane, or has no
	rectangle that fits
====================
*/
static bool R_Caustics_Fit( const idRenderEntityLocal *def, int surfaceNum, causticSurface_t &out ) {
	const idRenderModel *model = def->parms.hModel;
	if ( surfaceNum < 0 || surfaceNum >= model->NumSurfaces() ) {
		return false;
	}
	const modelSurface_t *surf = model->Surface( surfaceNum );
	const srfTriangles_t *tri = surf->geometry;
	const idMaterial *material = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
	if ( !tri || !material || !material->IsDrawn() ) {
		return false;
	}
	if ( material->GetPostProcessOverlay() != NULL || material->GetSurfaceType() == SURFTYPE_LIQUID ) {
		return R_Caustics_FitWater( tri->bounds, def->parms.origin, def->parms.axis, out );
	}
	if ( R_GlassReflectStage( material ) != GLASS_NONE && R_IsWindowPane( material, model ) ) {
		return R_Caustics_FitPane( tri, def->parms.origin, def->parms.axis, out );
	}
	return false;
}

/*
====================
R_Caustics_Keep

	Into the list, which stays sorted by distance and drops the farthest when it is full
====================
*/
static void R_Caustics_Keep( const idRenderEntityLocal *def, int surfaceNum, const causticSurface_t &surface, const idVec3 &viewOrigin, float farthest ) {
	const float distance = R_Caustics_Distance( surface, viewOrigin );
	if ( distance > farthest ) {
		return;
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
		if ( dynamic_cast<const idRenderModelLiquid *>( model ) != NULL ) {
			// func_liquid: its surface is made anew for every view, its bounds stay
			if ( R_Caustics_FitWater( def->referenceBounds, def->parms.origin, def->parms.axis, surface ) ) {
				R_Caustics_Keep( def, -1, surface, viewOrigin, farthest );
			}
			continue;
		}
		if ( model->IsDynamicModel() != DM_STATIC ) {
			continue;	// monsters and particles: no pools, no panes
		}
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			if ( R_Caustics_Fit( def, s, surface ) ) {
				R_Caustics_Keep( def, s, surface, viewOrigin, farthest );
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
			if ( e.surfaceNum < 0 || !R_Caustics_Fit( def, e.surfaceNum, e.surface ) ) {
				continue;	// until the next search
			}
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
