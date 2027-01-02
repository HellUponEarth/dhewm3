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
#include "idlib/containers/UnionFind.h"
#include "renderer/tr_local.h"
#include "renderer/LevelDecals.h"

idCVar r_decalShapes( "r_decalShapes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"level decals that are stretched use the version of their picture with the right proportions, when their material has any; read when a level is loaded, 0 = always the original" );

const float SAME_ST			= 1.0f / 1024.0f;	// half a texel of a 512 texture
const float SAME_PLANE		= 0.05f;			// units
const float FLAT_NORMAL		= 0.9995f;			// cosine, 2 degrees
const float SAME_WALL		= 1.0f;				// decals closer than this can cover the same pixel
const float OVERLAP			= 0.25f;			// neighbors share an edge, and that is no overlap
const float RAY_DEPTH		= 4.0f;				// units in front of and behind a decal where it is found: the walls have real relief
const int MAX_RAY_REPEATS	= 16;				// boxes of one piece, whose picture can repeat
const int MAX_RAY_MATERIALS	= 96;				// the others are for the decals of the fights

/*
====================
idLevelDecals::Clear
====================
*/
void idLevelDecals::Clear( void ) {
	surfaces.Clear();
	hash.Free();
	pieces.Clear();
	rayId = 0;
	rayVolumes.Clear();
	rayBoxes.Clear();
	rayMaterials.Clear();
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
void idLevelDecals::AddSurface( const modelSurface_t *surf, bool numbers ) {
	const srfTriangles_t *tri = surf->geometry;
	surface_t surface;
	surface.tri = tri;
	surface.material = surf->shader;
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
		piece.flat = flat;
		const bool fits = last && last->layer == piece.layer
			&& ( !flat || ( R_FitsPiece( *last, *v[0] ) && R_FitsPiece( *last, *v[1] ) && R_FitsPiece( *last, *v[2] ) ) );
		if ( !fits ) {
			piece.firstIndex = i;
			piece.bounds.Clear();
			piece.st[0].Set( idMath::INFINITY, idMath::INFINITY );
			piece.st[1].Set( -idMath::INFINITY, -idMath::INFINITY );
			last = &pieces[pieces.Append( piece )];
		}
		last->numIndexes += 3;
		for ( int k = 0; k < 3; k++ ) {
			last->bounds.AddPoint( v[k]->xyz );
			for ( int a = 0; a < 2; a++ ) {
				last->st[0][a] = Min( last->st[0][a], v[k]->st[a] );
				last->st[1][a] = Max( last->st[1][a], v[k]->st[a] );
			}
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

	The table that the numbers point into has no colors of vertexes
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
			AddSurface( decals[i], !R_UsesVertexColors( decals[i]->shader ) );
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
	AddRayVolumes();
}

/*
====================
idLevelDecals::AddRayVolumes

	A box shows its picture once, from 0 to 1. A piece whose picture repeats gets one box per repeat, and what the piece
	leaves out of each goes along as four bytes in startTime, which a decal that never fades doesn't need.
====================
*/
void idLevelDecals::AddRayVolumes( void ) {
	static uint32_t lastId;
	rayId = ++lastId;
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		const surface_t &surface = surfaces[i];
		// without constant colors somebody would have to look at them in every frame
		if ( R_DecalVolumeMode( surface.material ) == DECALMODE_NONE || !surface.material->ConstantRegisters() ) {
			continue;
		}
		int material = rayMaterials.FindIndex( surface.material );
		if ( material < 0 ) {
			if ( rayMaterials.Num() >= MAX_RAY_MATERIALS ) {
				continue;
			}
			material = rayMaterials.Append( surface.material );
		}
		for ( int p = surface.firstPiece; p < surface.firstPiece + surface.numPieces; p++ ) {
			const levelDecalPiece_t &piece = pieces[p];
			if ( !piece.flat ) {
				continue;
			}
			const int firstS = idMath::FtoiFast( idMath::Floor( piece.st[0].x + SAME_ST ) ), lastS = idMath::FtoiFast( idMath::Ceil( piece.st[1].x - SAME_ST ) );
			const int firstT = idMath::FtoiFast( idMath::Floor( piece.st[0].y + SAME_ST ) ), lastT = idMath::FtoiFast( idMath::Ceil( piece.st[1].y - SAME_ST ) );
			if ( ( lastS - firstS ) * ( lastT - firstT ) > MAX_RAY_REPEATS ) {
				continue;
			}
			const idVec3 gs( piece.s[0], piece.s[1], piece.s[2] ), gt( piece.t[0], piece.t[1], piece.t[2] );
			const idVec3 normal( piece.plane[0], piece.plane[1], piece.plane[2] );
			const float volume = gs * gt.Cross( normal );
			if ( idMath::Fabs( volume ) < 1e-12f ) {
				continue;
			}
			// the way to go for one picture's width and height, and the place where both coordinates are 0
			const idVec3 alongS = gt.Cross( normal ) / volume, alongT = normal.Cross( gs ) / volume;
			const idVec3 zero = alongS * -piece.s[3] + alongT * -piece.t[3] + normal * -piece.plane[3];
			idVec3 u = gs, v;
			u.Normalize();
			v = normal.Cross( u );
			for ( int s = firstS; s < lastS; s++ ) {
				for ( int t = firstT; t < lastT; t++ ) {
					const float crop[4] = { Max( piece.st[0].x - s, 0.0f ), Max( piece.st[0].y - t, 0.0f ), Min( piece.st[1].x - s, 1.0f ), Min( piece.st[1].y - t, 1.0f ) };
					decalVolume_t volumeOut;
					memset( &volumeOut, 0, sizeof( volumeOut ) );
					uint32_t packed = 0;
					for ( int k = 0; k < 4; k++ ) {
						volumeOut.s[k] = piece.s[k];
						volumeOut.t[k] = piece.t[k];
						volumeOut.z[k] = piece.plane[k] * ( -0.5f / RAY_DEPTH );
						packed |= (uint32_t)idMath::ClampInt( 0, 255, idMath::FtoiFast( crop[k] * 255.0f + 0.5f ) ) << ( k * 8 );
					}
					volumeOut.s[3] -= s;
					volumeOut.t[3] -= t;
					volumeOut.z[3] += 0.5f;
					volumeOut.info = (uint32_t)( MAX_DECAL_MATERIALS - 1 - material ) | DECAL_LEVEL | ( 6553u << 16 );
					volumeOut.startTime = (int)packed;
					volumeOut.order = p - surface.firstPiece;

					// a picture can lie askew, the box around it may not
					idVec2 least( idMath::INFINITY, idMath::INFINITY ), most( -idMath::INFINITY, -idMath::INFINITY );
					for ( int c = 0; c < 4; c++ ) {
						const idVec3 corner = zero + alongS * ( s + crop[( c & 1 ) * 2] ) + alongT * ( t + crop[( c >> 1 ) * 2 + 1] );
						least.Set( Min( least.x, corner * u ), Min( least.y, corner * v ) );
						most.Set( Max( most.x, corner * u ), Max( most.y, corner * v ) );
					}
					const idVec3 center = u * ( ( least.x + most.x ) * 0.5f ) + v * ( ( least.y + most.y ) * 0.5f ) + normal * -piece.plane[3];
					const idVec3 axis[3] = { u * ( Max( most.x - least.x, 0.1f ) * 0.5f ), v * ( Max( most.y - least.y, 0.1f ) * 0.5f ), normal * RAY_DEPTH };
					decalBox_t box;
					memset( &box, 0, sizeof( box ) );
					for ( int k = 0; k < 3; k++ ) {
						box.center[k] = center[k];
						for ( int a = 0; a < 3; a++ ) {
							box.axis[a][k] = axis[a][k];
						}
					}
					rayVolumes.Append( volumeOut );
					rayBoxes.Append( box );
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
	common->Printf( "level decals: %d surfaces, %d pieces, %d can be drawn by number, %d boxes of %d materials for the rays\n",
		surfaces.Num(), pieces.Num(), numbered, rayVolumes.Num(), rayMaterials.Num() );
}

static const char *	shapeNames[] = { "_1x8", "_1x4", "_1x2", "_1x1", "_2x1", "_4x1", "_8x1" };
const int			NUM_SHAPES = sizeof( shapeNames ) / sizeof( shapeNames[0] );
const int			SQUARE_SHAPE = 3;		// each one is twice as wide as the one before

/*
====================
R_NumberDecals

	One surface holds all decals of a material in a room. Gives the vertexes of each decal the same number.
====================
*/
void R_NumberDecals( const srfTriangles_t *tri, idList<int> &decalOfVertex ) {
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
		const int first = UnionFind_Root( decalOfVertex, tri->indexes[i] );
		decalOfVertex[UnionFind_Root( decalOfVertex, tri->indexes[i + 1] )] = first;
		decalOfVertex[UnionFind_Root( decalOfVertex, tri->indexes[i + 2] )] = first;
	}
	for ( int i = 0; i < tri->numVerts; i++ ) {
		decalOfVertex[i] = UnionFind_Root( decalOfVertex, i );
	}
}

/*
====================
R_CopyShape

	The triangles of one shape, NULL = none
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
