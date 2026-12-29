/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/LevelDecals.h"

idCVar r_decalShapes( "r_decalShapes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"level decals that are stretched use the version of their picture with the right proportions, when their material has any; read when a level is loaded, 0 = always the original" );

const float SAME_ST			= 1.0f / 1024.0f;	// half a texel of a 512 texture
const float SAME_PLANE		= 0.05f;			// units
const float FLAT_NORMAL		= 0.9995f;			// cosine, 2 degrees
const float SAME_WALL		= 1.0f;				// decals closer than this can cover the same pixel
const float OVERLAP			= 0.25f;			// neighbors share an edge, and that is no overlap

/*
====================
idLevelDecals::Clear
====================
*/
void idLevelDecals::Clear( void ) {
	surfaces.Clear();
	hash.Free();
	pieces.Clear();
}

/*
====================
R_DecalLayout

	How a triangle lies and how its texture is laid out. False when it has no area or no texture.
====================
*/
static bool R_DecalLayout( const idDrawVert &a, const idDrawVert &b, const idDrawVert &c, levelDecalPiece_t &out ) {
	const idVec3 e1 = b.xyz - a.xyz, e2 = c.xyz - a.xyz;
	idVec3 normal = e2.Cross( e1 );		// clockwise is the front
	const float area = normal.Normalize();
	if ( area < 1e-4f ) {
		return false;
	}
	// The gradient of a value that is known at the corners: combine the directions along which only one edge's
	// share changes.
	const idVec3 g1 = normal.Cross( e2 ) / area, g2 = e1.Cross( normal ) / area;
	for ( int i = 0; i < 2; i++ ) {
		const idVec3 g = g1 * ( b.st[i] - a.st[i] ) + g2 * ( c.st[i] - a.st[i] );
		if ( g.LengthSqr() < 1e-12f ) {
			return false;
		}
		float *row = i == 0 ? out.s : out.t;
		row[0] = g.x;
		row[1] = g.y;
		row[2] = g.z;
		row[3] = a.st[i] - g * a.xyz;
	}
	out.plane[0] = normal.x;
	out.plane[1] = normal.y;
	out.plane[2] = normal.z;
	out.plane[3] = -( normal * a.xyz );
	return true;
}

/*
====================
R_RowAt
====================
*/
static float R_RowAt( const float row[4], const idVec3 &p ) {
	return row[0] * p.x + row[1] * p.y + row[2] * p.z + row[3];
}

/*
====================
R_FitsPiece
====================
*/
static bool R_FitsPiece( const levelDecalPiece_t &piece, const idDrawVert &v ) {
	return idMath::Fabs( R_RowAt( piece.plane, v.xyz ) ) < SAME_PLANE && idMath::Fabs( R_RowAt( piece.s, v.xyz ) - v.st[0] ) < SAME_ST
		&& idMath::Fabs( R_RowAt( piece.t, v.xyz ) - v.st[1] ) < SAME_ST
		&& v.normal.x * piece.plane[0] + v.normal.y * piece.plane[1] + v.normal.z * piece.plane[2] > FLAT_NORMAL;
}

/*
====================
idLevelDecals::AddSurface
====================
*/
void idLevelDecals::AddSurface( const srfTriangles_t *tri, bool numbers ) {
	surface_t surface;
	surface.tri = tri;
	surface.numIndexes = tri->numIndexes;
	surface.firstPiece = pieces.Num();
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const idDrawVert *v[3];
		for ( int k = 0; k < 3; k++ ) {
			v[k] = &tri->verts[tri->indexes[i + k]];
		}
		levelDecalPiece_t *last = pieces.Num() > surface.firstPiece ? &pieces[pieces.Num() - 1] : NULL;
		levelDecalPiece_t piece;
		memset( (void *)&piece, 0, sizeof( piece ) );
		const bool flat = numbers && R_DecalLayout( *v[0], *v[1], *v[2], piece ) && R_FitsPiece( piece, *v[0] ) && R_FitsPiece( piece, *v[1] ) && R_FitsPiece( piece, *v[2] );
		piece.layer = flat ? 0 : -1;
		const bool fits = last && last->layer == piece.layer
			&& ( !flat || ( R_FitsPiece( *last, *v[0] ) && R_FitsPiece( *last, *v[1] ) && R_FitsPiece( *last, *v[2] ) ) );
		if ( !fits ) {
			piece.firstIndex = i;
			piece.bounds.Clear();
			last = &pieces[pieces.Append( piece )];
		}
		last->numIndexes += 3;
		for ( int k = 0; k < 3; k++ ) {
			last->bounds.AddPoint( v[k]->xyz );
		}
	}
	surface.numPieces = pieces.Num() - surface.firstPiece;
	hash.Add( Key( tri ), surfaces.Append( surface ) );
}

/*
====================
R_PiecesOverlap

	Whether both could be at the same pixel of the same wall. Boxes, so it can say yes once too often, which only costs speed.
====================
*/
static bool R_PiecesOverlap( const idBounds &a, const idBounds &b ) {
	for ( int i = 0; i < 3; i++ ) {
		const float shared = Min( a[1][i], b[1][i] ) - Max( a[0][i], b[0][i] );
		const bool thin = Min( a[1][i] - a[0][i], b[1][i] - b[0][i] ) < SAME_WALL;
		if ( shared < ( thin ? -SAME_WALL : OVERLAP ) ) {
			return false;
		}
	}
	return true;
}

/*
====================
R_UsesVertexColors

	the table that the numbers point into has no colors of vertexes
====================
*/
static bool R_UsesVertexColors( const idMaterial *material ) {
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		if ( material->GetStage( i )->vertexColor != SVC_IGNORE ) {
			return true;
		}
	}
	return false;
}

/*
====================
idLevelDecals::Build
====================
*/
void idLevelDecals::Build( const idList<const idRenderModel *> &models ) {
	Clear();
	for ( int m = 0; m < models.Num(); m++ ) {
		// in the order they are drawn in (VK_Scene's decalOrder)
		idList<const modelSurface_t *> decals;
		for ( int i = 0; i < models[m]->NumSurfaces(); i++ ) {
			const modelSurface_t *surf = models[m]->Surface( i );
			const srfTriangles_t *tri = surf->geometry;
			if ( !tri || !tri->verts || !tri->indexes || !surf->shader || !R_MeshDecals_IsDecalMaterial( surf->shader ) ) {
				continue;
			}
			int at = decals.Num();
			while ( at > 0 && decals[at - 1]->shader->Index() > surf->shader->Index() ) {
				at--;
			}
			decals.Insert( surf, at );
		}
		const int first = pieces.Num();
		for ( int i = 0; i < decals.Num(); i++ ) {
			AddSurface( decals[i]->geometry, !R_UsesVertexColors( decals[i]->shader ) );
		}
		// a decal on top of another one goes into the next byte. All numbers come before the meshes, so it has to be a mesh
		// too when that one is.
		for ( int i = first; i < pieces.Num(); i++ ) {
			int &layer = pieces[i].layer;
			for ( int k = first; k < i && layer >= 0; k++ ) {
				if ( pieces[k].layer >= 0 && pieces[k].layer < layer ) {
					continue;
				}
				if ( R_PiecesOverlap( pieces[i].bounds, pieces[k].bounds ) ) {
					layer = pieces[k].layer >= 0 && pieces[k].layer + 1 < LEVEL_DECAL_LAYERS ? pieces[k].layer + 1 : -1;
				}
			}
		}
	}
}

/*
====================
idLevelDecals::Find
====================
*/
const levelDecalPiece_t *idLevelDecals::Find( const srfTriangles_t *tri, int &numPieces ) const {
	for ( int i = hash.First( Key( tri ) ); i != -1; i = hash.Next( i ) ) {
		if ( surfaces[i].tri == tri && surfaces[i].numIndexes == tri->numIndexes ) {
			numPieces = surfaces[i].numPieces;
			return numPieces > 0 ? &pieces[surfaces[i].firstPiece] : NULL;
		}
	}
	numPieces = 0;
	return NULL;
}

/*
====================
idLevelDecals::PrintStats
====================
*/
void idLevelDecals::PrintStats( void ) const {
	int numbered = 0;
	for ( int i = 0; i < pieces.Num(); i++ ) {
		numbered += pieces[i].layer >= 0;
	}
	common->Printf( "level decals: %d surfaces, %d pieces, %d can be drawn by number\n", surfaces.Num(), pieces.Num(), numbered );
}

static const char *	shapeNames[] = { "_1x8", "_1x4", "_1x2", "_1x1", "_2x1", "_4x1", "_8x1" };
const int			NUM_SHAPES = sizeof( shapeNames ) / sizeof( shapeNames[0] );
const int			SQUARE_SHAPE = 3;		// each one is twice as wide as the one before

/*
====================
R_DecalRoot

	the end of a vertex's chain, which gets shorter on the way
====================
*/
static int R_DecalRoot( idList<int> &decalOfVertex, int vertex ) {
	while ( decalOfVertex[vertex] != vertex ) {
		decalOfVertex[vertex] = decalOfVertex[decalOfVertex[vertex]];
		vertex = decalOfVertex[vertex];
	}
	return vertex;
}

/*
====================
R_NumberDecals

	One surface holds all decals of a material in a room. Gives the vertexes of each decal the same number.
====================
*/
static void R_NumberDecals( const srfTriangles_t *tri, idList<int> &decalOfVertex ) {
	idHashIndex corners( 1024, Max( tri->numVerts, 1 ) );
	decalOfVertex.SetNum( tri->numVerts );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		const idVec3 &p = tri->verts[i].xyz;
		const int key = corners.GenerateKey( p );
		int same = corners.First( key );
		while ( same != -1 && tri->verts[same].xyz != p ) {
			same = corners.Next( same );
		}
		decalOfVertex[i] = same != -1 ? same : i;
		if ( same == -1 ) {
			corners.Add( key, i );
		}
	}
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const int first = R_DecalRoot( decalOfVertex, tri->indexes[i] );
		decalOfVertex[R_DecalRoot( decalOfVertex, tri->indexes[i + 1] )] = first;
		decalOfVertex[R_DecalRoot( decalOfVertex, tri->indexes[i + 2] )] = first;
	}
	for ( int i = 0; i < tri->numVerts; i++ ) {
		decalOfVertex[i] = R_DecalRoot( decalOfVertex, i );
	}
}

/*
====================
R_CopyShape

	the triangles of one shape, NULL = none
====================
*/
static srfTriangles_t *R_CopyShape( const srfTriangles_t *tri, const idList<int> &shapeOfTriangle, int shape ) {
	idList<int> newVertex, oldVertex, indexes;
	newVertex.SetNum( tri->numVerts );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		newVertex[i] = -1;
	}
	for ( int i = 0; i < shapeOfTriangle.Num(); i++ ) {
		for ( int k = 0; k < 3 && shapeOfTriangle[i] == shape; k++ ) {
			const int v = tri->indexes[i * 3 + k];
			if ( newVertex[v] < 0 ) {
				newVertex[v] = oldVertex.Append( v );
			}
			indexes.Append( newVertex[v] );
		}
	}
	if ( indexes.Num() == 0 ) {
		return NULL;
	}
	srfTriangles_t *out = R_AllocStaticTriSurf();
	out->mapGeometry = tri->mapGeometry;
	out->numVerts = oldVertex.Num();
	out->numIndexes = indexes.Num();
	R_AllocStaticTriSurfVerts( out, out->numVerts );
	R_AllocStaticTriSurfIndexes( out, out->numIndexes );
	for ( int i = 0; i < out->numVerts; i++ ) {
		out->verts[i] = tri->verts[oldVertex[i]];
	}
	for ( int i = 0; i < out->numIndexes; i++ ) {
		out->indexes[i] = indexes[i];
	}
	return out;
}

/*
====================
R_AddDecalShapes
====================
*/
bool R_AddDecalShapes( const modelSurface_t &surf, idRenderModel *model ) {
	if ( !r_decalShapes.GetBool() || !surf.shader || !surf.geometry || !R_MeshDecals_IsDecalMaterial( surf.shader ) ) {
		return false;
	}
	const idMaterial *materials[NUM_SHAPES];
	bool any = false;
	for ( int i = 0; i < NUM_SHAPES; i++ ) {
		materials[i] = static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, va( "%s%s", surf.shader->GetName(), shapeNames[i] ), false ) );
		any |= materials[i] != NULL;
	}
	if ( !any ) {
		return false;
	}

	// The proportions of a decal are the average of its triangles, as logarithms. Bent ones are not the same everywhere, but
	// they need one picture.
	const srfTriangles_t *tri = surf.geometry;
	idList<int> decalOfVertex;
	R_NumberDecals( tri, decalOfVertex );
	idList<float> shapes, areas;
	shapes.SetNum( tri->numVerts );
	areas.SetNum( tri->numVerts );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		shapes[i] = areas[i] = 0.0f;
	}
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const idDrawVert &a = tri->verts[tri->indexes[i]], &b = tri->verts[tri->indexes[i + 1]], &c = tri->verts[tri->indexes[i + 2]];
		levelDecalPiece_t layout;
		if ( !R_DecalLayout( a, b, c, layout ) ) {
			continue;
		}
		// the faster a coordinate grows, the smaller the picture is in that direction
		const float area = ( b.xyz - a.xyz ).Cross( c.xyz - a.xyz ).Length();
		const float widthToHeight = idVec3( layout.t[0], layout.t[1], layout.t[2] ).Length() / idVec3( layout.s[0], layout.s[1], layout.s[2] ).Length();
		const int decal = decalOfVertex[tri->indexes[i]];
		shapes[decal] += area * idMath::Log( widthToHeight ) / idMath::Log( 2.0f );
		areas[decal] += area;
	}

	idList<int> shapeOfTriangle;
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const int decal = decalOfVertex[tri->indexes[i]];
		const float wanted = SQUARE_SHAPE + ( areas[decal] > 0.0f ? shapes[decal] / areas[decal] : 0.0f );
		int best = -1;
		for ( int k = 0; k < NUM_SHAPES; k++ ) {
			if ( materials[k] && ( best < 0 || idMath::Fabs( k - wanted ) < idMath::Fabs( best - wanted ) ) ) {
				best = k;
			}
		}
		shapeOfTriangle.Append( best );
	}
	for ( int i = 0; i < NUM_SHAPES; i++ ) {
		modelSurface_t shape = surf;
		shape.geometry = R_CopyShape( tri, shapeOfTriangle, i );
		if ( shape.geometry ) {
			shape.shader = materials[i];
			const_cast<idMaterial *>( materials[i] )->AddReference();
			model->AddSurface( shape );
		}
	}
	R_FreeStaticTriSurf( surf.geometry );
	return true;
}
