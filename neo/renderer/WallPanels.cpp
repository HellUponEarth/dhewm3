/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// The standard headers go first: MSVC cannot compile them after the string macros of idlib.
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include "sys/platform.h"
#include "idlib/geometry/Winding.h"
#include "idlib/hashing/MD4.h"
#include "framework/FileSystem.h"
#include "framework/DeclSkin.h"
#include "idlib/containers/UnionFind.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/tr_local.h"
#include "renderer/LevelDecals.h"
#include "renderer/WallPanels.h"

// see WallPanels.h

idCVar r_wallPanels( "r_wallPanels", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "put modelled panels in place of flat wall pictures that a mod has panels for (wallpanels/*.txt), used when a level loads" );

namespace {

struct panelDef_t {
	std::string					model;
	std::string					skin;
	bool						entities;		// also on lights, doors and other entities made of brushes
	bool						ceiling;		// only on ceilings, for pictures that are on many floors too
	bool						lettering;		// never mirrored, so that it can be read
	bool						step;			// lies on the steps of stairs instead of standing in a wall
	float						width, height;
	float						spin;
	std::string					light;
	float						shafts;
	float						pipe;			// the model is a joint for pipes of this radius, 0 = a panel
	float						pipeMin, pipeMax;
	bool						bend;			// also bends around curved surfaces
};

// one model at one spot of the level
struct placedModel_t {
	std::string					model;
	std::string					skin;
	std::string					entity;			// empty = part of the level itself
	idVec3						origin;
	float						angle;
	idBounds					clear;			// what stood there before
	bool						placed;
};

// one flat piece of wall with one placement of the picture
struct panelFace_t {
	idVec3															normal;
	idVec3															s, t;	// world vectors along one whole picture
	idVec3															origin;	// where the picture's corner (0,0) is
	idVec3															point;	// a corner of the first triangle, close by unlike the origin
	idVec2															pointSt;
	std::vector<int>												tris;	// first index of each triangle
	std::vector<idVec2>												st;		// three for each triangle, in this face's picture coordinates
	std::map<std::pair<int, int>, float>							covered;	// copy of the picture -> covered part of it
	std::map<std::pair<int, int>, std::vector<std::vector<idVec2>>>	pieces;	// the same as polygons, 0..1 inside the copy
};

std::unordered_map<std::string, panelDef_t>	panelDefs;
std::unordered_map<std::string, std::vector<panelDef_t>> stepDefs;	// one for each size that has been modelled
std::vector<placedModel_t> placedModels;	// this level's
std::string mapBlock;						// name of the blocks that belong to this level
std::unordered_map<std::string, idRenderModel *> panelModels;	// this level's scaled copies
std::unordered_map<const idRenderModel *, std::vector<std::vector<idVec2>>> cutPieces;	// the shapes of those cut to a part of the picture

const float PANEL_COVERED = 0.995f;		// the level compiler snaps corners a little
const float PANEL_LEAST = 0.01f;		// slivers of a picture stay flat
const float PANEL_BENT_PART = 0.4f;		// straight pieces of a bent picture up to this part of a copy stay flat
const int PANEL_MAX_COPIES = 64;		// pictures along one triangle, against absurd texture coordinates

typedef std::vector<idDrawVert> panelPoly_t;

/*
====================
ClipPoly

	Keeps the part of the polygon with side * st[axis] >= side * value
====================
*/
void ClipPoly( panelPoly_t &poly, int axis, float value, float side ) {
	panelPoly_t out;
	const int num = (int)poly.size();
	for ( int i = 0; i < num; i++ ) {
		const idDrawVert &a = poly[i], &b = poly[( i + 1 ) % num];
		const float da = ( a.st[axis] - value ) * side, db = ( b.st[axis] - value ) * side;
		if ( da >= 0.0f ) {
			out.push_back( a );
		}
		if ( ( da > 0.0f && db < 0.0f ) || ( da < 0.0f && db > 0.0f ) ) {
			idDrawVert v = a;
			const float f = da / ( da - db );
			v.xyz = a.xyz + ( b.xyz - a.xyz ) * f;
			v.st = a.st + ( b.st - a.st ) * f;
			v.st[axis] = value;
			out.push_back( v );
		}
	}
	poly.swap( out );
}

/*
====================
PolyArea
====================
*/
float PolyArea( const panelPoly_t &poly ) {
	float area = 0.0f;
	for ( size_t i = 0; i < poly.size(); i++ ) {
		const idVec2 &a = poly[i].st, &b = poly[( i + 1 ) % poly.size()].st;
		area += a.x * b.y - b.x * a.y;
	}
	return idMath::Fabs( area ) * 0.5f;
}

/*
====================
PieceArea
====================
*/
float PieceArea( const std::vector<idVec2> &piece ) {
	float area = 0.0f;
	for ( size_t i = 0; i < piece.size(); i++ ) {
		const idVec2 &a = piece[i], &b = piece[( i + 1 ) % piece.size()];
		area += a.x * b.y - b.x * a.y;
	}
	return idMath::Fabs( area ) * 0.5f;
}

/*
====================
CellRange
====================
*/
void CellRange( const idVec2 *st, int cell[4] ) {
	for ( int k = 0; k < 2; k++ ) {
		cell[k] = (int)floorf( Min( st[0][k], Min( st[1][k], st[2][k] ) ) + 0.002f );
		cell[2 + k] = (int)ceilf( Max( st[0][k], Max( st[1][k], st[2][k] ) ) - 0.002f );
	}
}

/*
====================
CellPoly
====================
*/
panelPoly_t CellPoly( const srfTriangles_t *tri, int index, const idVec2 *st, int x, int y ) {
	panelPoly_t poly( 3 );
	for ( int k = 0; k < 3; k++ ) {
		poly[k] = tri->verts[tri->indexes[index + k]];
		poly[k].st = st[k];
	}
	ClipPoly( poly, 0, (float)x, 1.0f );
	ClipPoly( poly, 0, (float)( x + 1 ), -1.0f );
	ClipPoly( poly, 1, (float)y, 1.0f );
	ClipPoly( poly, 1, (float)( y + 1 ), -1.0f );
	return poly;
}

/*
====================
TrianglePlacement

	The picture's placement on a triangle, false if it is bent, skewed or has no area
====================
*/
bool TrianglePlacement( const srfTriangles_t *tri, int index, panelFace_t &face ) {
	const idDrawVert &a = tri->verts[tri->indexes[index]], &b = tri->verts[tri->indexes[index + 1]], &c = tri->verts[tri->indexes[index + 2]];
	const idVec3 e1 = b.xyz - a.xyz, e2 = c.xyz - a.xyz;
	const idVec2 d1 = b.st - a.st, d2 = c.st - a.st;
	const float det = d1.x * d2.y - d2.x * d1.y;
	idVec3 normal = e2.Cross( e1 );
	if ( idMath::Fabs( det ) < 1e-7f || normal.Normalize() < 1e-4f ) {
		return false;
	}
	// curved surfaces have normals of their own
	if ( a.normal * normal < 0.999f || b.normal * normal < 0.999f || c.normal * normal < 0.999f ) {
		return false;
	}
	face.normal = normal;
	face.s = ( e1 * d2.y - e2 * d1.y ) / det;
	face.t = ( e2 * d1.x - e1 * d2.x ) / det;
	face.origin = a.xyz - face.s * a.st.x - face.t * a.st.y;
	const float s = face.s.Length(), t = face.t.Length();
	return s > 1.0f && t > 1.0f && idMath::Fabs( face.s * face.t ) < 0.02f * s * t;
}

/*
====================
FindBentPictures

	Some door frames bend one picture around an arch, whose curve no panel fits. A panel on the straight pieces would break off
	where the curve begins, so small pieces that run on into a curved or skewed one stay flat with it. Larger walls keep their
	panels.
====================
*/
void FindBentPictures( const srfTriangles_t *tri, std::vector<bool> &bent ) {
	const int numTris = tri->numIndexes / 3;
	std::vector<panelFace_t> placement( numTris );
	std::vector<bool> placed( numTris );
	bool any = false;
	bent.assign( numTris, false );
	for ( int i = 0; i < numTris; i++ ) {
		placed[i] = TrianglePlacement( tri, 3 * i, placement[i] );
		any = any || !placed[i];
	}
	if ( !any ) {
		return;
	}

	// corners in the same place have different numbers if anything else about them differs
	std::map<std::array<int, 3>, int> places;
	std::map<std::pair<int, int>, std::vector<int>> edges;
	for ( int i = 0; i < numTris; i++ ) {
		int corner[3];
		for ( int j = 0; j < 3; j++ ) {
			const idVec3 &p = tri->verts[tri->indexes[3 * i + j]].xyz;
			const std::array<int, 3> place = { { (int)idMath::Rint( p.x * 8.0f ), (int)idMath::Rint( p.y * 8.0f ), (int)idMath::Rint( p.z * 8.0f ) } };
			corner[j] = places.insert( std::make_pair( place, (int)places.size() ) ).first->second;
		}
		for ( int j = 0; j < 3; j++ ) {
			const int a = corner[j], b = corner[( j + 1 ) % 3];
			edges[std::make_pair( Min( a, b ), Max( a, b ) )].push_back( i );
		}
	}

	// join the triangles that continue the same picture, and note which of these pieces run on into one without a placement
	std::vector<idVec3> normals( numTris );
	std::vector<bool> touched( numTris, false );
	std::vector<int> parent( numTris );
	for ( int i = 0; i < numTris; i++ ) {
		const idVec3 &a = tri->verts[tri->indexes[3 * i]].xyz;
		normals[i] = ( tri->verts[tri->indexes[3 * i + 2]].xyz - a ).Cross( tri->verts[tri->indexes[3 * i + 1]].xyz - a );
		if ( normals[i].Normalize() < 1e-3f ) {
			normals[i].Zero();
		}
		parent[i] = i;
	}
	for ( std::map<std::pair<int, int>, std::vector<int>>::const_iterator it = edges.begin(); it != edges.end(); ++it ) {
		for ( size_t j = 0; j < it->second.size(); j++ ) {
			const int a = it->second[j];
			if ( !placed[a] ) {
				continue;
			}
			const panelFace_t &f = placement[a];
			for ( size_t k = 0; k < it->second.size(); k++ ) {
				const int b = it->second[k];
				if ( !placed[b] ) {
					touched[a] = touched[a] || normals[b] * f.normal > 0.93f;
				} else if ( k > j && f.normal * placement[b].normal > 0.999f
					&& ( f.s - placement[b].s ).LengthSqr() < Square( 0.01f * f.s.Length() ) && ( f.t - placement[b].t ).LengthSqr() < Square( 0.01f * f.t.Length() ) ) {
					parent[UnionFind_Root( parent, a )] = UnionFind_Root( parent, b );
				}
			}
		}
	}
	std::vector<float> area( numTris, 0.0f );
	std::vector<bool> touches( numTris, false );
	for ( int i = 0; i < numTris; i++ ) {
		if ( placed[i] ) {
			const idVec3 &a = tri->verts[tri->indexes[3 * i]].xyz;
			const int root = UnionFind_Root( parent, i );
			area[root] += 0.5f * ( tri->verts[tri->indexes[3 * i + 1]].xyz - a ).Cross( tri->verts[tri->indexes[3 * i + 2]].xyz - a ).Length();
			touches[root] = touches[root] || touched[i];
		}
	}
	for ( int i = 0; i < numTris; i++ ) {
		const int root = UnionFind_Root( parent, i );
		bent[i] = placed[i] && touches[root] && area[root] <= PANEL_BENT_PART * placement[i].s.Length() * placement[i].t.Length();
	}
}

// One convex piece of wall inside a copy of the picture, in the panel's own y and z, counter-clockwise seen from the room.
typedef std::vector<idVec2> panelPiece_t;

/*
====================
ClipModelPoly

	Keeps the part of the polygon on the left of the line from a to b, in y and z
====================
*/
void ClipModelPoly( panelPoly_t &poly, const idVec2 &a, const idVec2 &b ) {
	panelPoly_t out;
	const idVec2 d = b - a;
	const float scale = 1.0f / Max( d.Length(), 1e-6f );
	const int num = (int)poly.size();
	for ( int i = 0; i < num; i++ ) {
		const idDrawVert &p = poly[i], &q = poly[( i + 1 ) % num];
		const float dp = ( d.x * ( p.xyz.z - a.y ) - d.y * ( p.xyz.y - a.x ) ) * scale;
		const float dq = ( d.x * ( q.xyz.z - a.y ) - d.y * ( q.xyz.y - a.x ) ) * scale;
		if ( dp >= 0.0f ) {
			out.push_back( p );
		}
		if ( ( dp > 0.0f && dq < 0.0f ) || ( dp < 0.0f && dq > 0.0f ) ) {
			// always from the inner to the outer point, so that both neighbours of an edge get the same corner
			const idDrawVert &from = dp > 0.0f ? p : q, &to = dp > 0.0f ? q : p;
			const float f = idMath::Fabs( dp > 0.0f ? dp : dq ) / ( idMath::Fabs( dp ) + idMath::Fabs( dq ) );
			idDrawVert v = from;
			v.xyz = from.xyz + ( to.xyz - from.xyz ) * f;
			v.st = from.st + ( to.st - from.st ) * f;
			v.normal = from.normal + ( to.normal - from.normal ) * f;
			v.normal.Normalize();
			out.push_back( v );
		}
	}
	poly.swap( out );
}

const float PANEL_CUT_RECESS = 1.0f;	// how deep a recess in a moving panel has to be before its cut side is closed, a shallow one would get a dark line
const float PANEL_END_RECESS = 0.1f;	// the same in the level, where only the ends of a wall are closed
const int	PANEL_SIDE_PARTS = 4;		// a side of a picture is closed in this many parts, the wall can go on beside only some
const int	PANEL_ALL_PARTS = ( 1 << PANEL_SIDE_PARTS ) - 1;

// a piece of a panel's surface that ends at a cut, between two places along the cut
struct panelRim_t {
	float						from, to;
	idDrawVert					a, b;
};

/*
====================
CopyTris
====================
*/
srfTriangles_t *CopyTris( const std::vector<idDrawVert> &verts, const std::vector<glIndex_t> &indexes ) {
	srfTriangles_t *out = R_AllocStaticTriSurf();
	out->numVerts = (int)verts.size();
	out->numIndexes = (int)indexes.size();
	R_AllocStaticTriSurfVerts( out, out->numVerts );
	R_AllocStaticTriSurfIndexes( out, out->numIndexes );
	memcpy( (void *)out->verts, (const void *)verts.data(), out->numVerts * sizeof( out->verts[0] ) );
	memcpy( out->indexes, indexes.data(), out->numIndexes * sizeof( out->indexes[0] ) );
	return out;
}

/*
====================
AddRims

	Finds the edges of a polygon that lie on the line from p in the direction d.
====================
*/
void AddRims( const idDrawVert *poly, int num, const idVec2 &p, const idVec2 &d, float tolerance, std::vector<panelRim_t> &rims ) {
	for ( int j = 0; j < num; j++ ) {
		panelRim_t rim;
		rim.a = poly[j];
		rim.b = poly[( j + 1 ) % num];
		const idVec2 u( rim.a.xyz.y - p.x, rim.a.xyz.z - p.y ), v( rim.b.xyz.y - p.x, rim.b.xyz.z - p.y );
		if ( idMath::Fabs( d.x * u.y - d.y * u.x ) > tolerance || idMath::Fabs( d.x * v.y - d.y * v.x ) > tolerance ) {
			continue;
		}
		rim.from = u * d;
		rim.to = v * d;
		if ( rim.from > rim.to ) {
			std::swap( rim.from, rim.to );
			std::swap( rim.a, rim.b );
		}
		if ( rim.to - rim.from > 0.001f ) {
			rims.push_back( rim );
		}
	}
}

/*
====================
CloseRecesses

	Closes the recesses that the cut from a to b opens, from their floor up to the wall's plane. Only the topmost surface
	counts, and places less than shallowest deep stay open. Of a side in PANEL_SIDE_PARTS equal
	parts only those with their bit in parts are closed.
====================
*/
void CloseRecesses( const std::vector<panelRim_t> &rims, const idVec2 &a, const idVec2 &b, std::vector<idDrawVert> &verts, std::vector<glIndex_t> &indexes, float shallowest, int parts ) {
	std::vector<float> stops;
	const float partLength = ( b - a ).Length() / PANEL_SIDE_PARTS;
	for ( int i = 0; i <= PANEL_SIDE_PARTS; i++ ) {
		stops.push_back( partLength * i );
	}
	for ( size_t i = 0; i < rims.size(); i++ ) {
		stops.push_back( rims[i].from );
		stops.push_back( rims[i].to );
	}
	std::sort( stops.begin(), stops.end() );
	idVec3 normal( 0.0f, a.y - b.y, b.x - a.x );	// into the piece
	normal.Normalize();
	for ( size_t i = 0; i + 1 < stops.size(); i++ ) {
		if ( stops[i + 1] - stops[i] < 0.02f ) {
			continue;
		}
		const float mid = ( stops[i] + stops[i + 1] ) * 0.5f;
		if ( mid < 0.0f || mid >= partLength * PANEL_SIDE_PARTS || !( parts & ( 1 << (int)( mid / partLength ) ) ) ) {
			continue;
		}
		const panelRim_t *top = NULL;
		float highest = -idMath::INFINITY;
		for ( size_t j = 0; j < rims.size(); j++ ) {
			if ( rims[j].from < mid && rims[j].to > mid ) {
				const float x = rims[j].a.xyz.x + ( rims[j].b.xyz.x - rims[j].a.xyz.x ) * ( mid - rims[j].from ) / ( rims[j].to - rims[j].from );
				if ( x > highest ) {
					highest = x;
					top = &rims[j];
				}
			}
		}
		if ( !top || highest > -shallowest ) {
			continue;
		}
		const int first = (int)verts.size();
		for ( int j = 0; j < 4; j++ ) {
			const float f = ( stops[i + ( j == 1 || j == 2 )] - top->from ) / ( top->to - top->from );
			idDrawVert v = top->a;
			v.xyz += ( top->b.xyz - top->a.xyz ) * f;
			v.st += ( top->b.st - top->a.st ) * f;
			v.normal = normal;
			if ( j >= 2 ) {
				v.xyz.x = 0.0f;
			}
			verts.push_back( v );
		}
		// front faces are clockwise
		const idVec3 cross = ( verts[first + 2].xyz - verts[first].xyz ).Cross( verts[first + 1].xyz - verts[first].xyz );
		static const int order[2][6] = { { 0, 1, 2, 0, 2, 3 }, { 0, 2, 1, 0, 3, 2 } };
		for ( int j = 0; j < 6; j++ ) {
			indexes.push_back( first + order[cross * normal > 0.0f ? 0 : 1][j] );
		}
	}
}

/*
====================
ClipTris

	Cuts a panel to the shape of a wall that shows only a part of the picture. The cut can run through a recess, without closed
	sides one could look past the panel into the void. The level's own walls get them in R_WallPanels_CloseEnds().
====================
*/
srfTriangles_t *ClipTris( const srfTriangles_t *tri, const std::vector<panelPiece_t> &pieces, float width, float height, bool closed ) {
	std::vector<idDrawVert> verts;
	std::vector<glIndex_t> indexes;
	for ( size_t k = 0; k < pieces.size(); k++ ) {
		const panelPiece_t &piece = pieces[k];
		const size_t sides = piece.size();
		idVec2 lo = piece[0], hi = piece[0];
		for ( size_t e = 1; e < sides; e++ ) {
			lo.Set( Min( lo.x, piece[e].x ), Min( lo.y, piece[e].y ) );
			hi.Set( Max( hi.x, piece[e].x ), Max( hi.y, piece[e].y ) );
		}
		std::vector<int> moved( tri->numVerts, -1 );
		std::vector<std::vector<panelRim_t>> rims( sides );
		for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
			const glIndex_t *index = &tri->indexes[i];
			const idVec3 &a = tri->verts[index[0]].xyz, &b = tri->verts[index[1]].xyz, &c = tri->verts[index[2]].xyz;
			if ( Max( a.y, Max( b.y, c.y ) ) < lo.x || Min( a.y, Min( b.y, c.y ) ) > hi.x || Max( a.z, Max( b.z, c.z ) ) < lo.y || Min( a.z, Min( b.z, c.z ) ) > hi.y ) {
				continue;
			}
			bool inside = true;
			for ( size_t e = 0; e < sides && inside; e++ ) {
				const idVec2 &p = piece[e], d = piece[( e + 1 ) % sides] - p;
				for ( int j = 0; j < 3 && inside; j++ ) {
					const idVec3 &v = tri->verts[index[j]].xyz;
					inside = d.x * ( v.z - p.y ) - d.y * ( v.y - p.x ) >= 0.0f;
				}
			}
			if ( inside ) {
				for ( int j = 0; j < 3; j++ ) {
					int &to = moved[index[j]];
					if ( to < 0 ) {
						to = (int)verts.size();
						verts.push_back( tri->verts[index[j]] );
					}
					indexes.push_back( to );
				}
			}
			panelPoly_t poly( 3 );
			for ( int j = 0; j < 3; j++ ) {
				poly[j] = tri->verts[index[j]];
			}
			for ( size_t e = 0; e < sides && poly.size() >= 3 && !inside; e++ ) {
				ClipModelPoly( poly, piece[e], piece[( e + 1 ) % sides] );
			}
			if ( poly.size() < 3 ) {
				continue;
			}
			const int first = (int)verts.size();
			for ( size_t j = 0; j < poly.size() && !inside; j++ ) {
				verts.push_back( poly[j] );
				if ( j >= 2 ) {
					indexes.push_back( first );
					indexes.push_back( first + (int)j - 1 );
					indexes.push_back( first + (int)j );
				}
			}
			// a triangle inside counts too: models have edges along the middle, where many walls are cut
			for ( size_t e = 0; e < sides; e++ ) {
				const idVec2 &p = piece[e];
				idVec2 d = piece[( e + 1 ) % sides] - p;
				if ( d.Normalize() < 0.05f ) {
					continue;
				}
				AddRims( poly.data(), (int)poly.size(), p, d, 0.002f, rims[e] );
			}
		}
		for ( size_t e = 0; e < sides && closed; e++ ) {
			const idVec2 &a = piece[e], &b = piece[( e + 1 ) % sides];
			const idVec2 mid = ( a + b ) * 0.5f;
			const idVec2 d = b - a;
			const float length = d.Length();
			bool open = length > 0.05f;
			// a whole panel ends at the picture's edge by itself
			open = open && !( Max( a.x, b.x ) < 0.05f || Min( a.x, b.x ) > width - 0.05f || Max( a.y, b.y ) < 0.05f || Min( a.y, b.y ) > height - 0.05f );
			for ( size_t o = 0; o < pieces.size() && open; o++ ) {
				if ( o == k ) {
					continue;
				}
				// a point just outside that lies in another piece: the wall goes on there
				const idVec2 out( mid.x + d.y / length * 0.05f, mid.y - d.x / length * 0.05f );
				bool in = true;
				for ( size_t n = 0; n < pieces[o].size() && in; n++ ) {
					const idVec2 &p = pieces[o][n], q = pieces[o][( n + 1 ) % pieces[o].size()] - p;
					in = q.x * ( out.y - p.y ) - q.y * ( out.x - p.x ) >= 0.0f;
				}
				open = !in;
			}
			if ( open ) {
				CloseRecesses( rims[e], a, b, verts, indexes, PANEL_CUT_RECESS, PANEL_ALL_PARTS );
			}
		}
	}
	if ( indexes.empty() ) {
		return NULL;
	}
	return CopyTris( verts, indexes );
}

/*
====================
ScaledModel

	The scaled copy of a panel's model. The scale is in the vertexes, because an entity's axis has to stay a rotation.
====================
*/
idRenderModel *ScaledModel( const panelDef_t &def, float width, float height, bool mirrored, const std::vector<panelPiece_t> *pieces, bool closed, idList<idRenderModel *> &models ) {
	idStr name = va( "_panel_%s_%d_%d%s", def.model.c_str(), idMath::FtoiFast( width * 16.0f + 0.5f ), idMath::FtoiFast( height * 16.0f + 0.5f ), mirrored ? "_m" : "" );
	if ( pieces ) {
		// walls cut the same way share one model
		std::vector<int> key;
		for ( size_t i = 0; i < pieces->size(); i++ ) {
			key.push_back( -1 );
			for ( size_t j = 0; j < ( *pieces )[i].size(); j++ ) {
				key.push_back( idMath::FtoiFast( ( *pieces )[i][j].x * 8.0f + 0.5f ) );
				key.push_back( idMath::FtoiFast( ( *pieces )[i][j].y * 8.0f + 0.5f ) );
			}
		}
		name += va( "_%s%08x", closed ? "closed" : "cut", (unsigned int)MD4_BlockChecksum( key.data(), (int)( key.size() * sizeof( key[0] ) ) ) );
	}
	std::unordered_map<std::string, idRenderModel *>::iterator found = panelModels.find( name.c_str() );
	if ( found != panelModels.end() ) {
		return found->second;
	}
	idRenderModel *copy = NULL;
	const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
	if ( source && source->NumSurfaces() > 0 && source->IsDynamicModel() == DM_STATIC ) {
		const float sy = width / def.width, sz = height / def.height, sx = def.step ? 1.0f : Min( sy, sz );
		copy = renderModelManager->AllocModel();
		copy->InitEmpty( name );
		for ( int i = 0; i < source->NumSurfaces(); i++ ) {
			const modelSurface_t *from = source->Surface( i );
			if ( !from->geometry || !from->geometry->verts || !from->shader || !from->shader->IsDrawn() ) {
				continue;	// a collision hull, the level has its own
			}
			modelSurface_t surf;
			surf.id = copy->NumSurfaces();
			surf.shader = from->shader;
			surf.geometry = R_AllocStaticTriSurf();
			srfTriangles_t *tri = surf.geometry;
			tri->numVerts = from->geometry->numVerts;
			tri->numIndexes = from->geometry->numIndexes;
			R_AllocStaticTriSurfVerts( tri, tri->numVerts );
			R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
			for ( int j = 0; j < tri->numVerts; j++ ) {
				idDrawVert &v = tri->verts[j];
				v = from->geometry->verts[j];
				v.xyz.Set( v.xyz.x * sx, ( mirrored ? def.width - v.xyz.y : v.xyz.y ) * sy, v.xyz.z * sz );
				v.normal.Set( v.normal.x / sx, ( mirrored ? -v.normal.y : v.normal.y ) / sy, v.normal.z / sz );
				v.normal.Normalize();
			}
			for ( int j = 0; j < tri->numIndexes; j += 3 ) {
				tri->indexes[j] = from->geometry->indexes[j];
				tri->indexes[j + 1] = from->geometry->indexes[j + ( mirrored ? 2 : 1 )];
				tri->indexes[j + 2] = from->geometry->indexes[j + ( mirrored ? 1 : 2 )];
			}
			if ( pieces ) {
				srfTriangles_t *cut = ClipTris( tri, *pieces, width, height, closed );
				R_FreeStaticTriSurf( tri );
				if ( !cut ) {
					continue;
				}
				surf.geometry = cut;
			}
			copy->AddSurface( surf );
		}
		copy->FinishSurfaces();
		renderModelManager->AddModel( copy );
		models.Append( copy );
		if ( pieces ) {
			cutPieces[copy] = *pieces;
		}
	} else {
		common->Warning( "wall panel model '%s' not found", def.model.c_str() );
	}
	panelModels[name.c_str()] = copy;
	return copy;
}

/*
====================
AddToModel

	Puts a panel into the model of an entity (a light, a mover), so that it moves with the entity and gets its shader parms.
====================
*/
void AddToModel( const wallPanel_t &panel, idRenderModel *model ) {
	for ( int i = 0; i < panel.model->NumSurfaces(); i++ ) {
		const modelSurface_t *from = panel.model->Surface( i );
		modelSurface_t surf;
		surf.id = model->NumSurfaces();
		surf.shader = panel.skin ? panel.skin->RemapShaderBySkin( from->shader ) : from->shader;
		if ( !surf.shader || !from->geometry ) {
			continue;
		}
		const_cast<idMaterial *>( surf.shader )->AddReference();
		srfTriangles_t *tri = surf.geometry = R_AllocStaticTriSurf();
		tri->numVerts = from->geometry->numVerts;
		tri->numIndexes = from->geometry->numIndexes;
		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
		memcpy( tri->indexes, from->geometry->indexes, tri->numIndexes * sizeof( tri->indexes[0] ) );
		for ( int j = 0; j < tri->numVerts; j++ ) {
			idDrawVert &v = tri->verts[j];
			v = from->geometry->verts[j];
			v.xyz = v.xyz * panel.axis + panel.origin;
			v.normal = v.normal * panel.axis;
		}
		model->AddSurface( surf );
	}
}

/*
====================
AddJoints

	Puts a joint around a straight pipe wherever its picture starts anew. The pipe itself stays as it is.
====================
*/
void AddJoints( const panelDef_t &def, const srfTriangles_t *tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel ) {
	const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
	if ( !source ) {
		return;
	}
	const float half = Max( source->Bounds()[1].z, -source->Bounds()[0].z );
	std::vector<idVec3> placed;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		// an edge along the pipe has the same normal at both ends, the triangle's third corner tells the radius
		const int first = i - i % 3;
		const idDrawVert &a = tri->verts[tri->indexes[i]], &b = tri->verts[tri->indexes[first + ( i + 1 ) % 3]], &c = tri->verts[tri->indexes[first + ( i + 2 ) % 3]];
		idVec3 along = b.xyz - a.xyz;
		const float length = along.Normalize(), pictures = b.st.y - a.st.y;
		if ( a.normal * b.normal < 0.999f || idMath::Fabs( along * a.normal ) > 0.01f || idMath::Fabs( pictures ) < 0.1f || idMath::Fabs( pictures ) > PANEL_MAX_COPIES ) {
			continue;
		}
		const idVec3 turn = c.normal - a.normal;
		if ( turn.LengthSqr() < 0.02f || idMath::Fabs( turn * along ) > 0.02f ) {
			continue;	// flat, or a bend
		}
		const float radius = ( c.xyz - a.xyz ) * turn / turn.LengthSqr();
		if ( radius < def.pipeMin || radius > def.pipeMax ) {
			continue;	// also pipes seen from inside, their radius is negative
		}
		const float scale = radius / def.pipe, room = half * scale;
		for ( int k = (int)ceilf( Min( a.st.y, b.st.y ) ); k <= (int)floorf( Max( a.st.y, b.st.y ) ); k++ ) {
			const float at = ( k - a.st.y ) / pictures * length;
			if ( at < room || at > length - room ) {
				continue;
			}
			wallPanel_t p = {};
			p.origin = a.xyz + along * at - a.normal * radius;
			bool known = false;
			for ( size_t j = 0; j < placed.size() && !known; j++ ) {
				known = ( placed[j] - p.origin ).LengthSqr() < Square( 0.5f * radius );
			}
			if ( known ) {
				continue;
			}
			placed.push_back( p.origin );
			p.model = ScaledModel( def, radius, radius, false, NULL, false, models );
			if ( !p.model ) {
				return;
			}
			p.skin = def.skin.empty() ? NULL : declManager->FindSkin( def.skin.c_str() );
			p.area = area;
			// the model's x axis points up, or north on upright pipes
			idVec3 up( 0.0f, 0.0f, 1.0f );
			if ( idMath::Fabs( along.z ) > 0.9f ) {
				up.Set( 0.0f, 1.0f, 0.0f );
			}
			up -= along * ( up * along );
			up.Normalize();
			p.axis = idMat3( up, along.Cross( up ), along );
			if ( entityModel ) {
				AddToModel( p, entityModel );
			} else {
				panels.Append( p );
			}
		}
	}
}

/*
====================
PlaceModels

	Takes away what stood at the spots of placed models and puts the models there.
====================
*/
void PlaceModels( const idMaterial *material, srfTriangles_t *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel ) {
	if ( material->Coverage() != MC_OPAQUE ) {
		return;		// blood and papers stay
	}
	for ( size_t i = 0; i < placedModels.size() && tri; i++ ) {
		placedModel_t &place = placedModels[i];
		if ( idStr::Icmp( place.entity.c_str(), entityModel ? entityModel->Name() : "" ) ) {
			continue;
		}
		const idBounds box = place.clear.Expand( 0.1f );
		int left = 0;
		for ( int j = 0; j + 2 < tri->numIndexes; j += 3 ) {
			const glIndex_t a = tri->indexes[j], b = tri->indexes[j + 1], c = tri->indexes[j + 2];
			if ( box.ContainsPoint( tri->verts[a].xyz ) && box.ContainsPoint( tri->verts[b].xyz ) && box.ContainsPoint( tri->verts[c].xyz ) ) {
				continue;
			}
			tri->indexes[left++] = a;
			tri->indexes[left++] = b;
			tri->indexes[left++] = c;
		}
		if ( left == tri->numIndexes ) {
			continue;
		}
		if ( !place.placed ) {
			panelDef_t def = {};
			def.model = place.model;
			def.width = def.height = 1.0f;		// as it is
			wallPanel_t p = {};
			p.model = ScaledModel( def, 1.0f, 1.0f, false, NULL, false, models );
			if ( !p.model ) {
				continue;
			}
			p.skin = place.skin.empty() ? NULL : declManager->FindSkin( place.skin.c_str() );
			p.area = area;
			p.origin = place.origin;
			p.axis = idAngles( 0.0f, place.angle, 0.0f ).ToMat3();
			if ( entityModel ) {
				AddToModel( p, entityModel );
			} else {
				panels.Append( p );
			}
			place.placed = true;
		}
		tri->numIndexes = left;
		if ( !left ) {
			R_FreeStaticTriSurf( tri );
			tri = NULL;
		}
	}
}

/*
====================
ParseFile
====================
*/
void ParseFile( const char *fileName ) {
	idLexer src( fileName, LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS );
	idToken token;
	while ( src.IsLoaded() && src.ReadToken( &token ) ) {
		idStr material = token;
		material.ToLower();
		panelDef_t def;
		def.width = def.height = 0.0f;
		def.pipe = def.pipeMin = def.pipeMax = 0.0f;
		def.entities = false;
		def.ceiling = def.lettering = def.step = def.bend = false;
		placedModel_t place;
		place.origin.Zero();
		place.angle = 0.0f;
		place.clear.Zero();
		place.placed = false;
		def.spin = def.shafts = 0.0f;
		if ( !src.ExpectTokenString( "{" ) ) {
			return;
		}
		while ( src.ReadToken( &token ) && token != "}" ) {
			idToken value;
			if ( !token.Icmp( "model" ) && src.ReadToken( &value ) ) {
				def.model = value.c_str();
			} else if ( !token.Icmp( "skin" ) && src.ReadToken( &value ) ) {
				def.skin = value.c_str();
			} else if ( !token.Icmp( "size" ) ) {
				def.width = src.ParseFloat();
				def.height = src.ParseFloat();
			} else if ( !token.Icmp( "pipe" ) ) {
				def.pipe = src.ParseFloat();
				def.pipeMin = src.ParseFloat();
				def.pipeMax = src.ParseFloat();
			} else if ( !token.Icmp( "origin" ) ) {
				for ( int i = 0; i < 3; i++ ) {
					place.origin[i] = src.ParseFloat();
				}
			} else if ( !token.Icmp( "angle" ) ) {
				place.angle = src.ParseFloat();
			} else if ( !token.Icmp( "clear" ) ) {
				for ( int i = 0; i < 6; i++ ) {
					place.clear[i / 3][i % 3] = src.ParseFloat();
				}
			} else if ( !token.Icmp( "entity" ) && src.ReadToken( &value ) ) {
				place.entity = value.c_str();
			} else if ( !token.Icmp( "entities" ) ) {
				def.entities = src.ParseBool();
			} else if ( !token.Icmp( "step" ) ) {
				def.step = src.ParseBool();
			} else if ( !token.Icmp( "bend" ) ) {
				def.bend = src.ParseBool();
			} else if ( !token.Icmp( "ceiling" ) ) {
				def.ceiling = src.ParseBool();
			} else if ( !token.Icmp( "lettering" ) ) {
				def.lettering = src.ParseBool();
			} else if ( !token.Icmp( "spin" ) ) {
				def.spin = src.ParseFloat();
			} else if ( !token.Icmp( "light" ) && src.ReadToken( &value ) ) {
				def.light = value.c_str();
			} else if ( !token.Icmp( "shafts" ) ) {
				def.shafts = src.ParseFloat();
			} else {
				src.Warning( "unknown wall panel keyword '%s'", token.c_str() );
			}
		}
		if ( def.pipe > 0.0f ) {
			def.width = def.height = def.pipe;	// ScaledModel() scales by the radius then
		}
		if ( def.model.empty() ) {
			src.Warning( "wall panel '%s' has no model", material.c_str() );
			continue;
		}
		if ( !material.Cmpn( "maps/", 5 ) ) {
			if ( !material.Cmp( mapBlock.c_str() ) ) {
				place.model = def.model;
				place.skin = def.skin;
				placedModels.push_back( place );
			}
			continue;
		}
		if ( def.step ) {
			if ( def.width > 0.0f && def.height > 0.0f ) {
				stepDefs[material.c_str()].push_back( def );
			} else {
				src.Warning( "step '%s' needs a size", material.c_str() );
			}
			continue;
		}
		panelDefs.insert( std::make_pair( std::string( material.c_str() ), def ) );	// the first one wins, as with materials
	}
}

// ---- curved surfaces

const float BEND_SAG = 0.12f;				// units, a panel is split so often that no part of it is further away from the curve
const int	BEND_MAX_STEPS = 48;			// along one picture
const float BEND_ROUND = 0.5f;				// how far the facets of the level are rounded towards their normals, a half makes circles
const float BEND_MOST_STRETCH = 3.0f;
const float BEND_SLIVER = 4.0f;				// square units, a triangle without width in the picture may be this large
const float BEND_LEAST_PART = 0.25f;		// square units, smaller parts of a copy are left out
const float BEND_SAME = 0.05f;				// units, curved copies that differ less share a model

// The part of one copy of the picture that lies on one triangle of the level. The place, the normal and the pull towards the
// triangle's three tangent planes are known for every point of the picture.
struct bentPart_t {
	panelPiece_t				shape;			// in the copy, both sides 0..1, counter-clockwise
	panelPiece_t				edges;			// the direction from each corner of it to the next, see JoinParts()
	idVec2						st;				// the triangle's first corner
	idVec3						xyz, xyzS, xyzT;	// there, and the change along the picture
	idVec3						normal, normalS, normalT;
	idVec3						weight, weightS, weightT;	// of the three corners
	idVec3						corner[3], cornerNormal[3];

	void						Place( const idVec2 &p, idVec3 &outXyz, idVec3 &outNormal ) const;
};

// a model that has been bent already, for other pieces of pipe with the same shape
struct bentModel_t {
	std::vector<idVec3>			shape;		// places on the surface in the model's space
	idRenderModel *				model;
};

typedef std::vector<panelPoly_t> splitSurface_t;	// a surface's triangles, split. The place in the picture is in xyz.y and xyz.z

std::map<std::string, std::vector<bentModel_t>> bentModels;
std::map<std::string, std::vector<splitSurface_t>> splitModels;	// panels split into smaller triangles, one entry for each number of steps

/*
====================
bentPart_t::Place
====================
*/
void bentPart_t::Place( const idVec2 &p, idVec3 &outXyz, idVec3 &outNormal ) const {
	const idVec2 d = p - st;
	const idVec3 flat = xyz + xyzS * d.x + xyzT * d.y, w = weight + weightS * d.x + weightT * d.y;
	outNormal = normal + normalS * d.x + normalT * d.y;
	outNormal.Normalize();
	outXyz = flat;
	// Phong tessellation: halfway to where the corners' tangent planes would have the point
	for ( int i = 0; i < 3; i++ ) {
		outXyz -= cornerNormal[i] * ( ( flat - corner[i] ) * cornerNormal[i] * w[i] * BEND_ROUND );
	}
}

/*
====================
JoinParts

	A quad of the level is two triangles, and where their common edge crosses a copy depends on the copy's place along the pipe.
	Copies can only share a model if both parts become one.
====================
*/
void JoinParts( std::vector<bentPart_t> &parts ) {
	for ( size_t i = 0; i < parts.size(); i++ ) {
		for ( size_t j = i + 1; j < parts.size(); j++ ) {
			idFixedWinding hull[2];
			for ( int k = 0; k < 2; k++ ) {
				const panelPiece_t &shape = parts[k ? j : i].shape;
				for ( size_t n = 0; n < shape.size(); n++ ) {
					hull[k].AddPoint( idVec3( shape[n].x, shape[n].y, 0.0f ) );
				}
			}
			hull[0].AddToConvexHull( &hull[1], idVec3( 0.0f, 0.0f, -1.0f ), 1e-4f );
			panelPiece_t shape;
			bool same = true;
			for ( int k = 0; k < hull[0].GetNumPoints() && same; k++ ) {
				idVec3 xyz[2], normal[2];
				shape.push_back( hull[0][k].ToVec3().ToVec2() );
				parts[i].Place( shape.back(), xyz[0], normal[0] );
				parts[j].Place( shape.back(), xyz[1], normal[1] );
				same = ( xyz[0] - xyz[1] ).LengthSqr() < Square( 0.02f ) && normal[0] * normal[1] > 0.9999f;
			}
			// the hull is only good if it has no more area than both parts
			if ( !same || PieceArea( shape ) > ( PieceArea( parts[i].shape ) + PieceArea( parts[j].shape ) ) * 1.0005f + 1e-5f ) {
				continue;
			}
			parts[i].shape = shape;
			parts.erase( parts.begin() + j );
			j = i;		// what did not fit before may fit now
		}
	}
	for ( size_t i = 0; i < parts.size(); i++ ) {
		// the same corner first, whichever triangle the part comes from
		panelPiece_t &shape = parts[i].shape;
		size_t first = 0;
		for ( size_t k = 1; k < shape.size(); k++ ) {
			if ( shape[k].x + shape[k].y * 0.01f < shape[first].x + shape[first].y * 0.01f - 1e-3f ) {
				first = k;
			}
		}
		std::rotate( shape.begin(), shape.begin() + first, shape.end() );
		// PartAt() asks for every corner of a panel, normalizing there took a sixth of EnPro's loading time
		parts[i].edges.resize( shape.size() );
		for ( size_t k = 0; k < shape.size(); k++ ) {
			parts[i].edges[k] = shape[( k + 1 ) % shape.size()] - shape[k];
			parts[i].edges[k].Normalize();
		}
	}
	std::sort( parts.begin(), parts.end(), []( const bentPart_t &a, const bentPart_t &b ) {
		const int x = idMath::FtoiFast( a.shape[0].x * 1000.0f ), y = idMath::FtoiFast( b.shape[0].x * 1000.0f );
		return x < y || ( x == y && a.shape[0].y < b.shape[0].y );
	} );
}

/*
====================
PartsTouch

	true if a corner of the one lies on the other, in the picture and in the level
====================
*/
bool PartsTouch( const bentPart_t &a, const bentPart_t &b ) {
	for ( size_t i = 0; i < a.shape.size(); i++ ) {
		const idVec2 &p = a.shape[i];
		bool inside = true;
		for ( size_t k = 0; k < b.shape.size() && inside; k++ ) {
			const idVec2 d = p - b.shape[k];
			inside = b.edges[k].x * d.y - b.edges[k].y * d.x > -1e-3f;
		}
		idVec3 xyz[2], normal;
		if ( inside ) {
			a.Place( p, xyz[0], normal );
			b.Place( p, xyz[1], normal );
			if ( ( xyz[0] - xyz[1] ).LengthSqr() < Square( 0.25f ) ) {
				return true;
			}
		}
	}
	return false;
}

/*
====================
PartsOverlap

	true if both have the same piece of the picture, or see it from different sides
====================
*/
bool PartsOverlap( const bentPart_t &a, const bentPart_t &b ) {
	if ( ( a.xyzS.Cross( a.xyzT ) * a.normal > 0.0f ) != ( b.xyzS.Cross( b.xyzT ) * b.normal > 0.0f ) ) {
		return true;
	}
	panelPiece_t common = a.shape;
	for ( size_t e = 0; e < b.shape.size() && common.size() >= 3; e++ ) {
		panelPiece_t kept;
		for ( size_t i = 0; i < common.size(); i++ ) {
			const idVec2 &from = common[i], &to = common[( i + 1 ) % common.size()];
			const float df = b.edges[e].x * ( from.y - b.shape[e].y ) - b.edges[e].y * ( from.x - b.shape[e].x );
			const float dt = b.edges[e].x * ( to.y - b.shape[e].y ) - b.edges[e].y * ( to.x - b.shape[e].x );
			if ( df >= 0.0f ) {
				kept.push_back( from );
			}
			if ( ( df > 0.0f && dt < 0.0f ) || ( df < 0.0f && dt > 0.0f ) ) {
				kept.push_back( from + ( to - from ) * ( df / ( df - dt ) ) );
			}
		}
		common.swap( kept );
	}
	// the level compiler snaps corners a little, neighbours overlap by a hair
	return common.size() >= 3 && PieceArea( common ) > Max( 1e-5f, 0.05f * Min( PieceArea( a.shape ), PieceArea( b.shape ) ) );
}

/*
====================
SeparateParts

	Where the picture runs around a shaft and back along another, the same copy of it lies in two places of the level. Each needs
	a panel of its own, one of them would stay empty otherwise. The places may hang together, where the picture turns back or
	meets itself behind a pipe. A panel with parts of both would reach across the shaft.
====================
*/
void SeparateParts( const std::vector<bentPart_t> &parts, std::vector<std::vector<bentPart_t>> &places ) {
	std::vector<bool> taken( parts.size(), false );
	for ( size_t first = 0; first < parts.size(); first++ ) {
		if ( taken[first] ) {
			continue;
		}
		std::vector<size_t> open( 1, first );
		taken[first] = true;
		for ( size_t next = 0; next < open.size(); next++ ) {
			for ( size_t i = 0; i < parts.size(); i++ ) {
				if ( !taken[i] && ( PartsTouch( parts[i], parts[open[next]] ) || PartsTouch( parts[open[next]], parts[i] ) ) ) {
					bool fits = true;
					for ( size_t k = 0; k < open.size() && fits; k++ ) {
						fits = !PartsOverlap( parts[i], parts[open[k]] );
					}
					if ( !fits ) {
						continue;
					}
					taken[i] = true;
					open.push_back( i );
				}
			}
		}
		std::sort( open.begin(), open.end() );		// as JoinParts() left them
		places.push_back( std::vector<bentPart_t>() );
		for ( size_t i = 0; i < open.size(); i++ ) {
			places.back().push_back( parts[open[i]] );
		}
	}
}

/*
====================
SplitPoly

	Cuts a triangle into strips along one direction of the picture. One that is no longer than a strip stays whole, small details
	need no more corners.
====================
*/
void SplitPoly( const panelPoly_t &poly, int axis, int steps, splitSurface_t &out ) {
	const float SAME = 0.02f;		// of a strip
	float lo = idMath::INFINITY, hi = -idMath::INFINITY;
	for ( size_t i = 0; i < poly.size(); i++ ) {
		lo = Min( lo, poly[i].xyz[axis] * steps );
		hi = Max( hi, poly[i].xyz[axis] * steps );
	}
	if ( hi - lo <= 1.0f + SAME ) {
		out.push_back( poly );
		return;
	}
	for ( int strip = (int)floorf( lo + SAME ); strip < hi - SAME; strip++ ) {
		panelPoly_t part = poly;
		for ( int side = 0; side < 2; side++ ) {
			const float value = (float)( strip + side ), sign = side ? -1.0f : 1.0f;
			// the first and the last strip take what sticks out by less than SAME
			if ( side ? hi <= value + SAME : lo >= value - SAME ) {
				continue;
			}
			panelPoly_t kept;
			for ( size_t i = 0; i < part.size(); i++ ) {
				const idDrawVert &from = part[i], &to = part[( i + 1 ) % part.size()];
				const float df = ( from.xyz[axis] * steps - value ) * sign, dt = ( to.xyz[axis] * steps - value ) * sign;
				if ( df >= 0.0f ) {
					kept.push_back( from );
				}
				if ( ( df > 0.0f && dt < 0.0f ) || ( df < 0.0f && dt > 0.0f ) ) {
					const float f = df / ( df - dt );
					idDrawVert v = from;
					v.xyz = from.xyz + ( to.xyz - from.xyz ) * f;
					v.xyz[axis] = value / steps;
					v.st = from.st + ( to.st - from.st ) * f;
					v.normal = from.normal + ( to.normal - from.normal ) * f;
					v.normal.Normalize();
					kept.push_back( v );
				}
			}
			part.swap( kept );
		}
		if ( part.size() >= 3 ) {
			out.push_back( part );
		}
	}
}

// corners of a panel, found by their place in the picture
struct cornerGrid_t {
	std::set<std::array<int, 3>>							known;
	std::map<std::pair<int, int>, std::vector<idVec3>>		cells;

	void						Add( const idVec3 &p, const panelDef_t &def );
};

const float CORNER_CELL = 4.0f;		// units
const float CORNER_NEAR = 0.01f;

void cornerGrid_t::Add( const idVec3 &p, const panelDef_t &def ) {
	const std::array<int, 3> place = { { idMath::FtoiFast( p.x * 256.0f ), idMath::FtoiFast( p.y * def.width * 256.0f ), idMath::FtoiFast( p.z * def.height * 256.0f ) } };
	if ( known.insert( place ).second ) {
		cells[std::make_pair( (int)floorf( p.y * def.width / CORNER_CELL ), (int)floorf( p.z * def.height / CORNER_CELL ) )].push_back( p );
	}
}

/*
====================
ShareCorners

	Gives the edges of a polygon the corners of its neighbours that lie on them. That makes no difference on a flat panel, on a
	curve a gap would open there. border has points on the four sides of the picture that count at every depth.
====================
*/
void ShareCorners( panelPoly_t &poly, const cornerGrid_t &grid, const std::vector<idVec2> &border, const panelDef_t &def ) {
	panelPoly_t out;
	std::vector<std::pair<float, idVec3>> on;
	for ( size_t j = 0; j < poly.size(); j++ ) {
		const idDrawVert &a = poly[j], &b = poly[( j + 1 ) % poly.size()];
		out.push_back( a );
		idVec3 d( b.xyz.x - a.xyz.x, ( b.xyz.y - a.xyz.y ) * def.width, ( b.xyz.z - a.xyz.z ) * def.height );
		const float length = d.Normalize();
		on.clear();
		const float loY = Min( a.xyz.y, b.xyz.y ) * def.width - CORNER_NEAR, hiY = Max( a.xyz.y, b.xyz.y ) * def.width + CORNER_NEAR;
		const float loZ = Min( a.xyz.z, b.xyz.z ) * def.height - CORNER_NEAR, hiZ = Max( a.xyz.z, b.xyz.z ) * def.height + CORNER_NEAR;
		for ( int y = (int)floorf( loY / CORNER_CELL ); y <= (int)floorf( hiY / CORNER_CELL ); y++ ) {
			for ( int z = (int)floorf( loZ / CORNER_CELL ); z <= (int)floorf( hiZ / CORNER_CELL ); z++ ) {
				const std::map<std::pair<int, int>, std::vector<idVec3>>::const_iterator cell = grid.cells.find( std::make_pair( y, z ) );
				for ( size_t k = 0; cell != grid.cells.end() && k < cell->second.size(); k++ ) {
					const idVec3 &corner = cell->second[k];
					const idVec3 p( corner.x - a.xyz.x, ( corner.y - a.xyz.y ) * def.width, ( corner.z - a.xyz.z ) * def.height );
					const float t = p * d;
					if ( t > CORNER_NEAR && t < length - CORNER_NEAR && ( p - d * t ).LengthSqr() < Square( CORNER_NEAR ) ) {
						on.push_back( std::make_pair( t / length, corner ) );
					}
				}
			}
		}
		for ( int k = 0; k < 2; k++ ) {
			// k is the direction across the side of the picture that the edge lies on
			const float side = a.xyz[1 + k] < 0.5f ? 0.0f : 1.0f, from = a.xyz[2 - k], to = b.xyz[2 - k];
			if ( idMath::Fabs( a.xyz[1 + k] - side ) > 1e-4f || idMath::Fabs( b.xyz[1 + k] - side ) > 1e-4f || idMath::Fabs( to - from ) < 1e-3f ) {
				continue;
			}
			for ( size_t n = 0; n < border.size(); n++ ) {
				const float t = ( border[n][1 - k] - from ) / ( to - from );
				if ( idMath::Fabs( border[n][k] - side ) < 1e-4f && t > 1e-3f && t < 0.999f ) {
					on.push_back( std::make_pair( t, a.xyz + ( b.xyz - a.xyz ) * t ) );
				}
			}
		}
		std::sort( on.begin(), on.end(), []( const std::pair<float, idVec3> &l, const std::pair<float, idVec3> &r ) {
			return l.first < r.first;
		} );
		for ( size_t k = 0; k < on.size(); k++ ) {
			if ( k > 0 && on[k].first - on[k - 1].first < 1e-4f ) {
				continue;
			}
			idDrawVert v = a;
			v.xyz = on[k].second;
			v.st = a.st + ( b.st - a.st ) * on[k].first;
			v.normal = a.normal + ( b.normal - a.normal ) * on[k].first;
			v.normal.Normalize();
			out.push_back( v );
		}
	}
	poly.swap( out );
}

/*
====================
SplitPanel

	Splits the large triangles of a panel, a plate could not bend otherwise
====================
*/
const std::vector<splitSurface_t> &SplitPanel( const panelDef_t &def, const idRenderModel *source, const int steps[2] ) {
	const std::string name = va( "%s_%d_%d_%g_%g", def.model.c_str(), steps[0], steps[1], def.width, def.height );
	std::map<std::string, std::vector<splitSurface_t>>::iterator known = splitModels.find( name );
	if ( known != splitModels.end() ) {
		return known->second;
	}
	std::vector<splitSurface_t> &surfaces = splitModels[name];
	for ( int s = 0; s < source->NumSurfaces(); s++ ) {
		surfaces.push_back( splitSurface_t() );
		const modelSurface_t *from = source->Surface( s );
		if ( !from->geometry || !from->geometry->verts || !from->shader || !from->shader->IsDrawn() ) {
			continue;
		}
		const srfTriangles_t *tri = from->geometry;
		for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
			panelPoly_t corners( 3 );
			for ( int j = 0; j < 3; j++ ) {
				idDrawVert &v = corners[j];
				v = tri->verts[tri->indexes[i + j]];
				v.xyz.y = idMath::ClampFloat( 0.0f, 1.0f, v.xyz.y / def.width );
				v.xyz.z = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - v.xyz.z / def.height );
			}
			splitSurface_t strips;
			SplitPoly( corners, 1, steps[0], strips );
			for ( size_t j = 0; j < strips.size(); j++ ) {
				SplitPoly( strips[j], 2, steps[1], surfaces.back() );
			}
		}
	}
	cornerGrid_t grid;
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		for ( size_t i = 0; i < surfaces[s].size(); i++ ) {
			for ( size_t j = 0; j < surfaces[s][i].size(); j++ ) {
				idVec3 p = surfaces[s][i][j].xyz;
				grid.Add( p, def );
				// the next copy begins where this one ends, so that both sides of the picture need the same corners
				for ( int k = 1; k < 3; k++ ) {
					if ( p[k] < 1e-4f || p[k] > 0.9999f ) {
						idVec3 other = p;
						other[k] = p[k] < 0.5f ? 1.0f : 0.0f;
						grid.Add( other, def );
					}
				}
			}
		}
	}
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		for ( size_t i = 0; i < surfaces[s].size(); i++ ) {
			ShareCorners( surfaces[s][i], grid, std::vector<idVec2>(), def );
		}
	}
	return surfaces;
}

struct bentMesh_t {
	std::vector<idDrawVert>				verts;
	std::vector<glIndex_t>				indexes;
	std::map<std::array<int, 7>, int>	places;		// corners that several pieces share
};

/*
====================
PartAt

	The part that has a point of the picture in it, or is the closest to it
====================
*/
const bentPart_t &PartAt( const std::vector<bentPart_t> &parts, const idVec2 &p, bool *found = NULL ) {
	const float NEAR_EDGE = -1e-4f;		// parts of a picture
	if ( parts.size() == 1 && !found ) {
		return parts[0];
	}
	size_t best = 0;
	float farthest = -idMath::INFINITY;
	for ( size_t i = 0; i < parts.size() && farthest < NEAR_EDGE; i++ ) {
		const panelPiece_t &shape = parts[i].shape;
		float inside = idMath::INFINITY;
		// an edge that is further away than the best part rules this one out
		for ( size_t e = 0; e < shape.size() && inside > farthest; e++ ) {
			const idVec2 &d = parts[i].edges[e];
			inside = Min( inside, d.x * ( p.y - shape[e].y ) - d.y * ( p.x - shape[e].x ) );
		}
		if ( inside > farthest ) {
			farthest = inside;
			best = i;
		}
	}
	if ( found ) {
		*found = farthest >= NEAR_EDGE;
	}
	return parts[best];
}

/*
====================
AddBent

	Bends one polygon of a panel. under has the part below each of its corners, or a single one for all
====================
*/
void AddBent( const panelPoly_t &poly, const std::vector<const bentPart_t *> &under, const panelDef_t &def, float depth, const idVec3 &origin, const idMat3 &toLocal, bentMesh_t &bent ) {
	std::vector<int> corners;
	for ( size_t j = 0; j < poly.size(); j++ ) {
		const bentPart_t &part = *under[under.size() > 1 ? j : 0];
		idDrawVert v = poly[j];
		idVec3 xyz, out;
		part.Place( idVec2( v.xyz.y, v.xyz.z ), xyz, out );
		idVec3 along = part.xyzS - out * ( part.xyzS * out ), up = out * ( part.xyzT * out ) - part.xyzT;
		along.Normalize();
		up.Normalize();
		xyz += out * ( v.xyz.x * depth );
		const idVec3 normal = out * ( v.normal.x / depth ) + along * ( v.normal.y * def.width / part.xyzS.Length() ) + up * ( v.normal.z * def.height / part.xyzT.Length() );
		v.xyz = ( xyz - origin ) * toLocal;
		v.normal = normal * toLocal;
		v.normal.Normalize();
		const std::array<int, 7> place = { { idMath::FtoiFast( v.xyz.x * 256.0f ), idMath::FtoiFast( v.xyz.y * 256.0f ), idMath::FtoiFast( v.xyz.z * 256.0f ),
			idMath::FtoiFast( v.st.x * 4096.0f ), idMath::FtoiFast( v.st.y * 4096.0f ), idMath::FtoiFast( v.normal.x * 32.0f ) * 256 + idMath::FtoiFast( v.normal.y * 32.0f ), idMath::FtoiFast( v.normal.z * 32.0f ) } };
		const std::pair<std::map<std::array<int, 7>, int>::iterator, bool> added = bent.places.insert( std::make_pair( place, (int)bent.verts.size() ) );
		if ( added.second ) {
			bent.verts.push_back( v );
		}
		corners.push_back( added.first->second );
	}
	// the picture's t runs down, so a picture that is not mirrored has its s x t against the normal
	const bool mirrored = under[0]->xyzS.Cross( under[0]->xyzT ) * under[0]->normal > 0.0f;
	for ( size_t j = 2; j < corners.size(); j++ ) {
		const int a = corners[0], b = corners[mirrored ? j : j - 1], c = corners[mirrored ? j - 1 : j];
		if ( a != b && b != c && c != a ) {
			bent.indexes.push_back( a );
			bent.indexes.push_back( b );
			bent.indexes.push_back( c );
		}
	}
}

/*
====================
BentModel

	The panel bent over the parts, in the space given by origin and axis
====================
*/
idRenderModel *BentModel( const panelDef_t &def, const std::vector<bentPart_t> &parts, const int steps[2], float depth, const idVec3 &origin, const idMat3 &axis, idList<idRenderModel *> &models ) {
	const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
	if ( !source || source->IsDynamicModel() != DM_STATIC ) {
		return NULL;
	}
	const std::string key = va( "%s_%d_%d_%d_%g_%g", def.model.c_str(), steps[0], steps[1], idMath::FtoiFast( depth * 16.0f ), def.width, def.height );
	const idMat3 toLocal = axis.Transpose();
	std::vector<idVec3> shape;
	for ( size_t i = 0; i < parts.size(); i++ ) {
		for ( size_t j = 0; j < parts[i].shape.size(); j++ ) {
			idVec3 xyz, normal;
			parts[i].Place( parts[i].shape[j], xyz, normal );
			shape.push_back( ( xyz - origin ) * toLocal );
			shape.push_back( normal * toLocal );
			shape.push_back( idVec3( parts[i].shape[j].x, parts[i].shape[j].y, 0.0f ) * 16.0f );
		}
	}
	std::vector<bentModel_t> &known = bentModels[key];
	for ( size_t i = 0; i < known.size(); i++ ) {
		bool same = known[i].shape.size() == shape.size();
		for ( size_t j = 0; j < shape.size() && same; j++ ) {
			same = ( known[i].shape[j] - shape[j] ).LengthSqr() < Square( BEND_SAME );
		}
		if ( same ) {
			return known[i].model;
		}
	}

	idRenderModel *model = renderModelManager->AllocModel();
	model->InitEmpty( va( "_bent%d_%s", (int)known.size(), key.c_str() ) );
	const std::vector<splitSurface_t> &surfaces = SplitPanel( def, source, steps );
	float covered = 0.0f;
	for ( size_t i = 0; i < parts.size(); i++ ) {
		covered += PieceArea( parts[i].shape );
	}
	const bool whole = covered > PANEL_COVERED;

	// What lies on an end of the pipe has to be cut. The rest follows the curve by itself, cutting it at every triangle of the
	// level would only cost triangles.
	struct cutPoly_t {
		panelPoly_t				poly;
		const bentPart_t		*part;		// NULL = each corner has its own
	};
	std::vector<std::vector<cutPoly_t>> polys( surfaces.size() );
	cornerGrid_t cutCorners;
	std::vector<idVec2> border;
	for ( size_t k = 0; k < parts.size(); k++ ) {
		for ( size_t j = 0; j < parts[k].shape.size(); j++ ) {
			const idVec2 &p = parts[k].shape[j];
			if ( p.x < 1e-4f || p.x > 0.9999f || p.y < 1e-4f || p.y > 0.9999f ) {
				border.push_back( p );
			}
		}
	}
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		std::vector<const panelPoly_t *> across;
		for ( size_t i = 0; i < surfaces[s].size(); i++ ) {
			const panelPoly_t &poly = surfaces[s][i];
			idVec2 middle( 0.0f, 0.0f );
			bool found = true;
			for ( size_t j = 0; j < poly.size() && found && !whole; j++ ) {
				const idVec2 p( poly[j].xyz.y, poly[j].xyz.z );
				PartAt( parts, p, &found );
				middle += p / (float)poly.size();
			}
			if ( found && !whole ) {
				PartAt( parts, middle, &found );
			}
			if ( found || whole ) {
				cutPoly_t in;
				in.poly = poly;
				in.part = NULL;
				polys[s].push_back( in );
			} else {
				across.push_back( &poly );
			}
		}
		for ( size_t k = 0; k < parts.size() && !across.empty(); k++ ) {
			const bentPart_t &part = parts[k];
			idVec2 lo = part.shape[0], hi = part.shape[0];
			for ( size_t j = 1; j < part.shape.size(); j++ ) {
				lo.Set( Min( lo.x, part.shape[j].x ), Min( lo.y, part.shape[j].y ) );
				hi.Set( Max( hi.x, part.shape[j].x ), Max( hi.y, part.shape[j].y ) );
			}
			for ( size_t i = 0; i < across.size(); i++ ) {
				panelPoly_t poly = *across[i];
				bool outside[4] = { true, true, true, true };
				for ( size_t j = 0; j < poly.size(); j++ ) {
					outside[0] = outside[0] && poly[j].xyz.y < lo.x;
					outside[1] = outside[1] && poly[j].xyz.y > hi.x;
					outside[2] = outside[2] && poly[j].xyz.z < lo.y;
					outside[3] = outside[3] && poly[j].xyz.z > hi.y;
				}
				if ( outside[0] || outside[1] || outside[2] || outside[3] ) {
					continue;
				}
				// A side of a rib or a slot stands on the surface and has no width in the picture. It may stand just where two parts
				// meet: a little beside it only one of them has it.
				const idVec2 beside( poly[0].xyz.y < 0.5f ? 1.3e-4f : -1.3e-4f, poly[0].xyz.z < 0.5f ? 0.9e-4f : -0.9e-4f );
				float size = 0.0f;
				for ( size_t j = 2; j < poly.size(); j++ ) {
					const idVec3 a = poly[j - 1].xyz - poly[0].xyz, b = poly[j].xyz - poly[0].xyz;
					size += idMath::Fabs( a.y * b.z - a.z * b.y );
				}
				const bool upright = size < 1e-8f;
				for ( size_t j = 0; j < poly.size() && upright; j++ ) {
					poly[j].xyz += idVec3( 0.0f, beside.x, beside.y );
				}
				for ( size_t e = 0; e < part.shape.size() && poly.size() >= 3; e++ ) {
					ClipModelPoly( poly, part.shape[e], part.shape[( e + 1 ) % part.shape.size()] );
				}
				for ( size_t j = 0; j < poly.size() && upright; j++ ) {
					poly[j].xyz -= idVec3( 0.0f, beside.x, beside.y );
				}
				if ( poly.size() < 3 ) {
					continue;
				}
				for ( size_t j = 0; j < poly.size(); j++ ) {
					cutCorners.Add( poly[j].xyz, def );
				}
				cutPoly_t in;
				in.poly = poly;
				in.part = &part;
				polys[s].push_back( in );
			}
		}
	}
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		bentMesh_t bent;
		for ( size_t i = 0; i < polys[s].size(); i++ ) {
			panelPoly_t &poly = polys[s][i].poly;
			ShareCorners( poly, cutCorners, border, def );
			std::vector<const bentPart_t *> under( 1, polys[s][i].part );
			if ( !under[0] ) {
				under.clear();
				for ( size_t j = 0; j < poly.size(); j++ ) {
					under.push_back( &PartAt( parts, idVec2( poly[j].xyz.y, poly[j].xyz.z ) ) );
				}
			}
			AddBent( poly, under, def, depth, origin, toLocal, bent );
		}
		if ( bent.indexes.empty() ) {
			continue;
		}
		modelSurface_t surf;
		surf.id = model->NumSurfaces();
		surf.shader = source->Surface( (int)s )->shader;
		surf.geometry = CopyTris( bent.verts, bent.indexes );
		model->AddSurface( surf );
	}
	model->FinishSurfaces();
	renderModelManager->AddModel( model );
	models.Append( model );
	panelModels[model->Name()] = model;
	bentModel_t entry;
	entry.shape = shape;
	entry.model = model;
	known.push_back( entry );
	return model;
}

// triangles that hang together, with one run of the picture over all of them
struct bentChart_t {
	std::vector<int>			tris;		// first index of each triangle
	std::vector<idVec2>			shift;		// whole pictures to add to its texture coordinates
	int							wrap[2];	// the picture starts anew after so many copies, where a pipe closes. 0 = never
};

/*
====================
FindCharts

	Finds the runs of the triangles in curved. The level compiler moves texture coordinates by whole pictures from one triangle
	to the next.
====================
*/
void FindCharts( const srfTriangles_t *tri, const std::vector<bool> &curved, std::vector<bentChart_t> &charts ) {
	typedef std::array<int, 3> corner_t;
	std::map<std::pair<corner_t, corner_t>, std::vector<int>> edges;	// first index of the edge in its triangle
	const int numTris = tri->numIndexes / 3;
	std::vector<std::pair<corner_t, corner_t>> edgeOf( numTris * 3 );
	for ( int i = 0; i < numTris * 3; i++ ) {
		if ( !curved[i / 3] ) {
			continue;
		}
		const idVec3 &a = tri->verts[tri->indexes[i]].xyz, &b = tri->verts[tri->indexes[i - i % 3 + ( i + 1 ) % 3]].xyz;
		corner_t from, to;
		for ( int k = 0; k < 3; k++ ) {
			from[k] = idMath::FtoiFast( a[k] * 8.0f );
			to[k] = idMath::FtoiFast( b[k] * 8.0f );
		}
		edgeOf[i] = from < to ? std::make_pair( from, to ) : std::make_pair( to, from );
		edges[edgeOf[i]].push_back( i );
	}
	std::vector<int> chartOf( numTris, -1 );
	std::vector<idVec2> shiftOf( numTris );
	for ( int first = 0; first < numTris; first++ ) {
		if ( !curved[first] || chartOf[first] >= 0 ) {
			continue;
		}
		const int self = (int)charts.size();
		charts.push_back( bentChart_t() );
		bentChart_t &chart = charts.back();
		chart.wrap[0] = chart.wrap[1] = 0;
		chartOf[first] = self;
		const idVec2 &start = tri->verts[tri->indexes[first * 3]].st;
		shiftOf[first].Set( -floorf( start.x ), -floorf( start.y ) );
		std::vector<int> open( 1, first );
		while ( !open.empty() ) {
			const int t = open.back();
			open.pop_back();
			chart.tris.push_back( t * 3 );
			chart.shift.push_back( shiftOf[t] );
			for ( int e = 0; e < 3; e++ ) {
				const std::vector<int> &others = edges[edgeOf[t * 3 + e]];
				for ( size_t o = 0; o < others.size(); o++ ) {
					const int u = others[o] / 3;
					if ( u == t || ( chartOf[u] >= 0 && chartOf[u] != self ) ) {
						continue;
					}
					idVec2 shift[2];
					bool same = true;
					for ( int k = 0; k < 2 && same; k++ ) {
						const idDrawVert &a = tri->verts[tri->indexes[t * 3 + ( e + k ) % 3]];
						const idDrawVert *b = &tri->verts[tri->indexes[u * 3 + others[o] % 3]];
						const idDrawVert *c = &tri->verts[tri->indexes[u * 3 + ( others[o] % 3 + 1 ) % 3]];
						if ( ( c->xyz - a.xyz ).LengthSqr() < ( b->xyz - a.xyz ).LengthSqr() ) {
							b = c;
						}
						const idVec2 d = a.st + shiftOf[t] - b->st;
						shift[k].Set( idMath::Rint( d.x ), idMath::Rint( d.y ) );
						same = ( d - shift[k] ).LengthSqr() < Square( 0.02f ) && a.normal * b->normal > 0.9f;
					}
					if ( !same || shift[0] != shift[1] ) {
						continue;
					}
					if ( chartOf[u] < 0 ) {
						chartOf[u] = self;
						shiftOf[u] = shift[0];
						open.push_back( u );
						continue;
					}
					const int around[2] = { abs( idMath::FtoiFast( shiftOf[u].x - shift[0].x ) ), abs( idMath::FtoiFast( shiftOf[u].y - shift[0].y ) ) };
					for ( int k = 0; k < 2; k++ ) {
						if ( around[k] && !around[1 - k] && ( !chart.wrap[k] || around[k] < chart.wrap[k] ) ) {
							chart.wrap[k] = around[k];
						}
					}
				}
			}
		}
	}
}

/*
====================
BendPanels

	Puts panels on the curved triangles of a picture and takes those away. The flat ones are left for R_WallPanels_Replace().
====================
*/
void BendPanels( const panelDef_t &def, srfTriangles_t *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel ) {
	const int numTris = tri->numIndexes / 3;
	std::vector<bool> curved;
	FindBentPictures( tri, curved );
	for ( int i = 0; i < numTris; i++ ) {
		panelFace_t face;
		curved[i] = curved[i] || !TrianglePlacement( tri, i * 3, face );
	}
	std::vector<bentChart_t> charts;
	FindCharts( tri, curved, charts );

	std::vector<bool> gone( numTris, false );
	for ( size_t c = 0; c < charts.size(); c++ ) {
		const bentChart_t &chart = charts[c];
		std::map<std::pair<int, int>, std::vector<bentPart_t>> copies;
		float sum = 0.0f, width = 0.0f, height = 0.0f;
		bool good = true;
		for ( size_t i = 0; i < chart.tris.size() && good; i++ ) {
			const int index = chart.tris[i];
			const idDrawVert *v[3];
			idVec2 st[3];
			for ( int j = 0; j < 3; j++ ) {
				v[j] = &tri->verts[tri->indexes[index + j]];
				st[j] = v[j]->st + chart.shift[i];
			}
			const idVec2 d1 = st[1] - st[0], d2 = st[2] - st[0];
			const float det = d1.x * d2.y - d2.x * d1.y;
			int cell[4];
			CellRange( st, cell );
			if ( idMath::Fabs( det ) < 1e-7f ) {
				// The level compiler leaves slivers without any width in the picture where it closes gaps between edges. The panels
				// beside one cover it, and it must not keep a whole shaft flat.
				const float size = ( v[1]->xyz - v[0]->xyz ).Cross( v[2]->xyz - v[0]->xyz ).Length() * 0.5f;
				if ( size < BEND_SLIVER ) {
					continue;
				}
				good = false;
				break;
			}
			if ( cell[2] - cell[0] > PANEL_MAX_COPIES || cell[3] - cell[1] > PANEL_MAX_COPIES ) {
				good = false;
				break;
			}
			bentPart_t part;
			part.xyz = v[0]->xyz;
			part.xyzS = ( ( v[1]->xyz - v[0]->xyz ) * d2.y - ( v[2]->xyz - v[0]->xyz ) * d1.y ) / det;
			part.xyzT = ( ( v[2]->xyz - v[0]->xyz ) * d1.x - ( v[1]->xyz - v[0]->xyz ) * d2.x ) / det;
			part.normal = v[0]->normal;
			part.normalS = ( ( v[1]->normal - v[0]->normal ) * d2.y - ( v[2]->normal - v[0]->normal ) * d1.y ) / det;
			part.normalT = ( ( v[2]->normal - v[0]->normal ) * d1.x - ( v[1]->normal - v[0]->normal ) * d2.x ) / det;
			part.weight.Set( 1.0f, 0.0f, 0.0f );
			part.weightS = idVec3( d1.y - d2.y, d2.y, -d1.y ) / det;
			part.weightT = idVec3( d2.x - d1.x, -d2.x, d1.x ) / det;
			for ( int j = 0; j < 3; j++ ) {
				part.corner[j] = v[j]->xyz;
				part.cornerNormal[j] = v[j]->normal;
			}
			const float weight = idMath::Fabs( det );
			sum += weight;
			width += part.xyzS.Length() * weight;
			height += part.xyzT.Length() * weight;
			for ( int x = cell[0]; x < cell[2]; x++ ) {
				for ( int y = cell[1]; y < cell[3]; y++ ) {
					const panelPoly_t poly = CellPoly( tri, index, st, x, y );
					if ( poly.size() < 3 || PolyArea( poly ) < 1e-6f ) {
						continue;
					}
					part.shape.clear();
					for ( size_t j = 0; j < poly.size(); j++ ) {
						const idVec2 p( poly[j].st.x - x, poly[j].st.y - y );
						if ( part.shape.empty() || ( ( p - part.shape.back() ).LengthSqr() > 1e-8f && ( p - part.shape[0] ).LengthSqr() > 1e-8f ) ) {
							part.shape.push_back( p );
						}
					}
					// A hair of the picture stretched over a wide triangle: the panels beside it cover it, but a corner that falls
					// next to it would be thrown far off.
					if ( part.shape.size() < 3 || PieceArea( part.shape ) * part.xyzS.Cross( part.xyzT ).Length() < BEND_LEAST_PART ) {
						continue;
					}
					if ( det < 0.0f ) {
						std::reverse( part.shape.begin(), part.shape.end() );
					}
					part.st.Set( st[0].x - x, st[0].y - y );
					const int column = chart.wrap[0] ? ( x % chart.wrap[0] + chart.wrap[0] ) % chart.wrap[0] : x;
					const int row = chart.wrap[1] ? ( y % chart.wrap[1] + chart.wrap[1] ) % chart.wrap[1] : y;
					copies[std::make_pair( column, row )].push_back( part );
				}
			}
		}
		if ( !good || sum <= 0.0f ) {
			continue;
		}
		width /= sum * def.width;
		height /= sum * def.height;
		if ( width > height * BEND_MOST_STRETCH || height > width * BEND_MOST_STRETCH ) {
			continue;
		}
		// in steps, so that pipes with almost the same size share models
		const float depth = Max( 1.0f, idMath::Rint( Min( width, height ) * 16.0f ) ) / 16.0f;
		// Copies that share an edge need the same number of steps along it, slits would open between them otherwise: those in one
		// column share the edges along the picture's s, those in one row the ones along its t.
		std::map<int, int> along[2];
		for ( std::map<std::pair<int, int>, std::vector<bentPart_t>>::iterator it = copies.begin(); it != copies.end(); ++it ) {
			std::vector<bentPart_t> &parts = it->second;
			JoinParts( parts );
			for ( int k = 0; k < 2; k++ ) {
				int &steps = along[k][k ? it->first.second : it->first.first];
				steps = Max( steps, 1 );
				for ( size_t i = 0; i < parts.size(); i++ ) {
					// an arc of the length l with the angle t is l * t / 8 away from its chord
					const float sag = ( k ? parts[i].xyzT : parts[i].xyzS ).Length() * ( k ? parts[i].normalT : parts[i].normalS ).Length() / 8.0f;
					while ( steps < BEND_MAX_STEPS && sag > BEND_SAG * Square( steps ) ) {
						steps += Max( steps / 4, 1 );		// not every number, so that copies with almost the same curve share models
					}
				}
			}
		}
		for ( std::map<std::pair<int, int>, std::vector<bentPart_t>>::iterator it = copies.begin(); it != copies.end(); ++it ) {
			std::vector<std::vector<bentPart_t>> places;
			SeparateParts( it->second, places );
			const int steps[2] = { along[0][it->first.first], along[1][it->first.second] };
			for ( size_t n = 0; n < places.size(); n++ ) {
				const std::vector<bentPart_t> &parts = places[n];
				wallPanel_t p = {};
				// the space of the model: x out of the surface and z up the picture, at the first part
				const bentPart_t &first = parts[0];
				first.Place( first.shape[0], p.origin, p.axis[0] );
				p.axis[2] = p.axis[0] * ( first.xyzT * p.axis[0] ) - first.xyzT;
				p.axis[2].Normalize();
				p.axis[1] = p.axis[2].Cross( p.axis[0] );
				p.model = BentModel( def, parts, steps, depth, p.origin, p.axis, models );
				if ( !p.model ) {
					return;
				}
				p.skin = def.skin.empty() ? NULL : declManager->FindSkin( def.skin.c_str() );
				p.area = area;
				if ( entityModel ) {
					AddToModel( p, entityModel );
				} else {
					panels.Append( p );
				}
			}
		}
		for ( size_t i = 0; i < chart.tris.size(); i++ ) {
			gone[chart.tris[i] / 3] = true;
		}
	}

	int left = 0;
	for ( int i = 0; i < numTris; i++ ) {
		for ( int j = 0; j < 3 && !gone[i]; j++ ) {
			tri->indexes[left++] = tri->indexes[i * 3 + j];
		}
	}
	tri->numIndexes = left;
	if ( !left ) {
		R_FreeStaticTriSurf( tri );
		tri = NULL;
	}
}

// ---- stairs

const float STEP_LEAST_RISE = 3.0f, STEP_MOST_RISE = 18.0f;		// what the player can walk up, and a little more
const float STEP_LEAST_WIDTH = 24.0f;
const float STEP_LEAST_DEPTH = 6.0f, STEP_MOST_DEPTH = 70.0f;	// the deepest ones are landings
const float STEP_FILLED = 0.98f;								// of its rectangle, anything else is not a plain step
const float STEP_MOST_STRETCH = 1.7f;

// the flat top of one step
struct stepTop_t {
	std::vector<int>			tris;		// first index of each triangle
	idVec3						center;
	idVec3						along;		// the long side
	idVec3						front;		// the way down
	float						width, depth;
	bool						valid;
};

/*
====================
MeasureStep

	Fits a rectangle around the triangles, one of its sides runs along one of their edges
====================
*/
void MeasureStep( const srfTriangles_t *tri, stepTop_t &top ) {
	float best = idMath::INFINITY, area = 0.0f;
	top.valid = false;
	for ( size_t i = 0; i < top.tris.size(); i++ ) {
		const glIndex_t *index = &tri->indexes[top.tris[i]];
		const idVec3 &a = tri->verts[index[0]].xyz;
		area += ( tri->verts[index[1]].xyz - a ).Cross( tri->verts[index[2]].xyz - a ).Length() * 0.5f;
		for ( int e = 0; e < 3; e++ ) {
			idVec3 along = tri->verts[index[( e + 1 ) % 3]].xyz - tri->verts[index[e]].xyz;
			along.z = 0.0f;
			if ( along.Normalize() < 1.0f ) {
				continue;
			}
			const idVec3 across( -along.y, along.x, 0.0f );
			idBounds b;
			b.Clear();
			for ( size_t j = 0; j < top.tris.size(); j++ ) {
				for ( int k = 0; k < 3; k++ ) {
					const idVec3 &v = tri->verts[tri->indexes[top.tris[j] + k]].xyz;
					b.AddPoint( idVec3( v * along, v * across, v.z ) );
				}
			}
			const idVec3 size = b[1] - b[0], mid = b.GetCenter();
			if ( size.x * size.y >= best - 0.01f ) {
				continue;
			}
			best = size.x * size.y;
			top.along = size.x >= size.y ? along : across;
			top.width = Max( size.x, size.y );
			top.depth = Min( size.x, size.y );
			top.center = along * mid.x + across * mid.y + idVec3( 0.0f, 0.0f, mid.z );
			top.valid = size.z < 0.1f;
		}
	}
	top.valid = top.valid && area > STEP_FILLED * best && area < ( 2.0f - STEP_FILLED ) * best
		&& top.width >= STEP_LEAST_WIDTH && top.depth >= STEP_LEAST_DEPTH && top.depth <= STEP_MOST_DEPTH;
}

/*
====================
FindFront

	A step's front is where the next lower step lies. The lowest step looks away from the one above it. A lone flat piece could
	be a shelf or a floor and stays as it is.
====================
*/
bool FindFront( std::vector<stepTop_t> &tops, size_t self ) {
	stepTop_t &top = tops[self];
	const idVec3 across( -top.along.y, top.along.x, 0.0f );
	bool found = false;
	for ( size_t i = 0; i < tops.size(); i++ ) {
		const idVec3 apart = tops[i].center - top.center;
		const float rise = idMath::Fabs( apart.z ), run = apart * across;
		if ( i == self || !tops[i].valid || rise < STEP_LEAST_RISE || rise > STEP_MOST_RISE || idMath::Fabs( apart * top.along ) > top.width * 0.3f
			|| idMath::Fabs( run ) < STEP_LEAST_RISE || idMath::Fabs( run ) > ( top.depth + tops[i].depth ) * 0.8f + 4.0f ) {
			continue;
		}
		const bool lower = apart.z < 0.0f;
		if ( lower || !found ) {
			top.front = ( run > 0.0f ) == lower ? across : -across;
		}
		if ( lower ) {
			return true;
		}
		found = true;
	}
	return found;
}

/*
====================
ReplaceSteps

	Puts modelled treads on the stairs in tri and takes the flat tops away. The risers and undersides stay.
====================
*/
void ReplaceSteps( const std::vector<panelDef_t> &defs, srfTriangles_t *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel ) {
	// triangles that share an edge and look up belong to one top
	std::vector<int> up, parent;
	typedef std::array<int, 3> corner_t;
	std::map<std::pair<corner_t, corner_t>, int> edges;
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const idVec3 &a = tri->verts[tri->indexes[i]].xyz, &b = tri->verts[tri->indexes[i + 1]].xyz, &c = tri->verts[tri->indexes[i + 2]].xyz;
		idVec3 normal = ( c - a ).Cross( b - a );
		if ( normal.Normalize() < 1e-4f || normal.z < 0.999f ) {
			continue;
		}
		const int self = (int)up.size();
		up.push_back( i );
		parent.push_back( self );
		for ( int e = 0; e < 3; e++ ) {
			const idVec3 &p = tri->verts[tri->indexes[i + e]].xyz, &q = tri->verts[tri->indexes[i + ( e + 1 ) % 3]].xyz;
			corner_t from, to;
			for ( int k = 0; k < 3; k++ ) {
				from[k] = idMath::FtoiFast( p[k] * 8.0f );
				to[k] = idMath::FtoiFast( q[k] * 8.0f );
			}
			if ( to < from ) {
				std::swap( from, to );
			}
			const std::pair<std::map<std::pair<corner_t, corner_t>, int>::iterator, bool> added = edges.insert( std::make_pair( std::make_pair( from, to ), self ) );
			if ( !added.second ) {
				parent[UnionFind_Root( parent, self )] = UnionFind_Root( parent, added.first->second );
			}
		}
	}
	std::map<int, stepTop_t> groups;
	for ( size_t i = 0; i < up.size(); i++ ) {
		groups[UnionFind_Root( parent, (int)i )].tris.push_back( up[i] );
	}
	std::vector<stepTop_t> tops;
	for ( std::map<int, stepTop_t>::iterator it = groups.begin(); it != groups.end(); ++it ) {
		MeasureStep( tri, it->second );
		tops.push_back( it->second );
	}

	std::vector<bool> gone( tri->numIndexes / 3, false );
	bool any = false;
	for ( size_t i = 0; i < tops.size(); i++ ) {
		stepTop_t &top = tops[i];
		if ( !top.valid || !FindFront( tops, i ) ) {
			continue;
		}
		// the size that has to be stretched least. Landings take several rows, very wide stairs several treads side by side.
		const panelDef_t *def = NULL;
		float least = STEP_MOST_STRETCH;
		int rows = 1, columns = 1;
		for ( size_t j = 0; j < defs.size(); j++ ) {
			if ( entityModel && !defs[j].entities ) {
				continue;
			}
			const int n = Max( 1, (int)idMath::Rint( top.depth / defs[j].height ) ), m = Max( 1, (int)idMath::Rint( top.width / defs[j].width ) );
			const float w = top.width / ( m * defs[j].width ), d = top.depth / ( n * defs[j].height );
			// a hair in favour of fewer pieces
			const float stretch = Max( Max( w, 1.0f / w ), Max( d, 1.0f / d ) ) + 0.05f * ( m - 1 );
			if ( stretch < least ) {
				least = stretch;
				def = &defs[j];
				rows = n;
				columns = m;
			}
		}
		if ( !def ) {
			continue;
		}
		const float width = top.width / columns, depth = top.depth / rows;
		idRenderModel *model = ScaledModel( *def, width, depth, false, NULL, false, models );
		if ( !model ) {
			continue;
		}
		wallPanel_t p = {};	// these stand still and have no light
		const idVec3 normal( 0.0f, 0.0f, 1.0f ), back = -top.front;
		p.model = model;
		p.skin = def->skin.empty() ? NULL : declManager->FindSkin( def->skin.c_str() );
		p.area = area;
		p.axis = idMat3( normal, back.Cross( normal ), back );
		const idVec3 corner = top.center - p.axis[1] * ( top.width * 0.5f ) - back * ( top.depth * 0.5f );
		for ( int row = 0; row < rows; row++ ) {
			for ( int column = 0; column < columns; column++ ) {
				p.origin = corner + p.axis[1] * ( width * column ) + back * ( depth * row );
				if ( entityModel ) {
					AddToModel( p, entityModel );
				} else {
					panels.Append( p );
				}
			}
		}
		for ( size_t j = 0; j < top.tris.size(); j++ ) {
			gone[top.tris[j] / 3] = true;
		}
		any = true;
	}
	if ( !any ) {
		return;
	}
	int left = 0;
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		if ( !gone[i / 3] ) {
			for ( int j = 0; j < 3; j++ ) {
				tri->indexes[left++] = tri->indexes[i + j];
			}
		}
	}
	tri->numIndexes = left;
	if ( !left ) {
		R_FreeStaticTriSurf( tri );
		tri = NULL;
	}
}

}	// namespace

/*
====================
R_WallPanels_BeginMap
====================
*/
bool R_WallPanels_BeginMap( const char *mapName ) {
	panelDefs.clear();
	stepDefs.clear();
	placedModels.clear();
	panelModels.clear();
	if ( !r_wallPanels.GetBool() ) {
		return false;
	}
	idStr map = mapName;
	map.BackSlashesToSlashes();
	map.StripFileExtension();
	map.ToLower();
	mapBlock = map.c_str();
	idFileList *files = fileSystem->ListFiles( "wallpanels", ".txt", true, true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		ParseFile( files->GetFile( i ) );
	}
	fileSystem->FreeFileList( files );
	return !panelDefs.empty() || !stepDefs.empty() || !placedModels.empty();
}

/*
====================
R_WallPanels_Replace
====================
*/
void R_WallPanels_Replace( const idMaterial *material, srfTriangles_t *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models, idRenderModel *entityModel ) {
	if ( ( panelDefs.empty() && stepDefs.empty() && placedModels.empty() ) || !material || !tri || tri->numIndexes < 3 ) {
		return;
	}
	PlaceModels( material, tri, area, panels, models, entityModel );
	if ( !tri ) {
		return;
	}
	idStr name = material->GetName();
	name.ToLower();
	std::unordered_map<std::string, std::vector<panelDef_t>>::iterator steps = stepDefs.find( name.c_str() );
	if ( steps != stepDefs.end() ) {
		ReplaceSteps( steps->second, tri, area, panels, models, entityModel );
		if ( !tri ) {
			return;
		}
	}
	std::unordered_map<std::string, panelDef_t>::iterator found = panelDefs.find( name.c_str() );
	if ( found == panelDefs.end() ) {
		return;
	}
	panelDef_t &def = found->second;
	if ( entityModel && !def.entities ) {
		return;
	}
	if ( def.pipe > 0.0f ) {
		AddJoints( def, tri, area, panels, models, entityModel );
		return;
	}
	if ( def.width <= 0.0f || def.height <= 0.0f ) {
		const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
		if ( !source ) {
			return;
		}
		const idBounds bounds = source->Bounds();
		def.width = Max( bounds[1].y, 1.0f );
		def.height = Max( bounds[1].z, 1.0f );
	}

	if ( def.bend ) {
		BendPanels( def, tri, area, panels, models, entityModel );
		if ( !tri ) {
			return;
		}
	}

	// gather the triangles that lie in one plane and continue the same picture
	std::vector<panelFace_t> faces;
	std::vector<int> triFace( tri->numIndexes / 3, -1 );
	std::vector<bool> bent;
	FindBentPictures( tri, bent );
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		panelFace_t face;
		if ( bent[i / 3] || !TrianglePlacement( tri, i, face ) || ( def.ceiling && face.normal.z > -0.7f ) ) {
			continue;
		}
		int k;
		idVec2 shift( 0.0f, 0.0f );
		for ( k = 0; k < (int)faces.size(); k++ ) {
			// Measured at the triangle, because the pictures' origins can be far away and would multiply the rounding: two halves
			// of one wall would get a panel each, with a seam between them.
			const panelFace_t &f = faces[k];
			const idDrawVert &v = tri->verts[tri->indexes[i]];
			const idVec3 p = v.xyz - f.point;
			if ( f.normal * face.normal < 0.9999f || idMath::Fabs( p * f.normal ) > 0.05f + 1e-3f * p.Length()
				|| ( f.s - face.s ).LengthSqr() > Square( 0.004f * f.s.Length() ) || ( f.t - face.t ).LengthSqr() > Square( 0.004f * f.t.Length() ) ) {
				continue;
			}
			// the level compiler moves texture coordinates by whole pictures from one triangle to the next
			const idVec2 here( f.pointSt.x + p * f.s / f.s.LengthSqr(), f.pointSt.y + p * f.t / f.t.LengthSqr() );
			shift.Set( idMath::Rint( here.x - v.st.x ), idMath::Rint( here.y - v.st.y ) );
			if ( idMath::Fabs( here.x - v.st.x - shift.x ) < 0.01f && idMath::Fabs( here.y - v.st.y - shift.y ) < 0.01f ) {
				break;
			}
		}
		if ( k == (int)faces.size() ) {
			shift.Zero();
			// count from this triangle's own copy of the picture, so that the numbers stay small
			const idVec2 &st = tri->verts[tri->indexes[i]].st;
			shift.Set( -floorf( st.x ), -floorf( st.y ) );
			face.origin -= face.s * shift.x + face.t * shift.y;
			face.point = tri->verts[tri->indexes[i]].xyz;
			face.pointSt = st + shift;
			faces.push_back( face );
		}
		panelFace_t &f = faces[k];
		triFace[i / 3] = k;
		f.tris.push_back( i );
		idVec2 st[3];
		for ( int j = 0; j < 3; j++ ) {
			st[j] = tri->verts[tri->indexes[i + j]].st + shift;
			f.st.push_back( st[j] );
		}
		int cell[4];
		CellRange( st, cell );
		if ( cell[2] - cell[0] > PANEL_MAX_COPIES || cell[3] - cell[1] > PANEL_MAX_COPIES ) {
			continue;
		}
		for ( int x = cell[0]; x < cell[2]; x++ ) {
			for ( int y = cell[1]; y < cell[3]; y++ ) {
				const panelPoly_t poly = CellPoly( tri, i, st, x, y );
				const float part = PolyArea( poly );
				if ( part < 1e-6f ) {
					continue;
				}
				f.covered[std::make_pair( x, y )] += part;
				std::vector<idVec2> piece;
				for ( size_t j = 0; j < poly.size(); j++ ) {
					const idVec2 p( poly[j].st.x - x, poly[j].st.y - y );
					if ( piece.empty() || ( p - piece.back() ).LengthSqr() > 1e-8f ) {
						piece.push_back( p );
					}
				}
				if ( piece.size() >= 3 ) {
					f.pieces[std::make_pair( x, y )].push_back( piece );
				}
			}
		}
	}

	// place a panel on every copy, cut to the wall's shape where the wall shows only a part of it
	bool any = false;
	for ( size_t k = 0; k < faces.size(); k++ ) {
		panelFace_t &f = faces[k];
		const float width = f.s.Length(), height = f.t.Length();
		const float stretch = ( width / def.width ) / ( height / def.height );
		for ( std::map<std::pair<int, int>, float>::iterator it = f.covered.begin(); it != f.covered.end(); ) {
			idRenderModel *model = NULL;
			const idVec3 s = f.s / width, up = f.t / -height;
			const bool mirrored = f.normal.Cross( s ) * up < 0.0f;
			// a second wall in the same place would count twice
			// The light and its shafts are tuned for a duct of one size. The lamp above a fan three times as large fills a whole
			// room with light, so that fan stays as the level has it.
			const bool fits = def.light.empty() || idMath::Fabs( width / def.width - 1.0f ) < 0.25f;
			if ( fits && it->second > PANEL_LEAST && it->second < 2.0f - PANEL_COVERED && stretch > 0.4f && stretch < 2.5f ) {
				std::vector<panelPiece_t> pieces;
				if ( it->second <= PANEL_COVERED && def.spin == 0.0f ) {
					pieces = f.pieces[it->first];
					for ( size_t i = 0; i < pieces.size(); i++ ) {
						float area = 0.0f;
						for ( size_t j = 0; j < pieces[i].size(); j++ ) {
							idVec2 &p = pieces[i][j];
							p.Set( ( mirrored ? 1.0f - p.x : p.x ) * width, ( 1.0f - p.y ) * height );
						}
						for ( size_t j = 0; j < pieces[i].size(); j++ ) {
							const idVec2 &p = pieces[i][j], &q = pieces[i][( j + 1 ) % pieces[i].size()];
							area += p.x * q.y - q.x * p.y;
						}
						if ( area < 0.0f ) {
							std::reverse( pieces[i].begin(), pieces[i].end() );
						}
					}
					// most cut walls are rectangles, whichever way the level compiler split them: one piece makes them share models
					idVec2 lo( width, height ), hi( 0.0f, 0.0f );
					for ( size_t i = 0; i < pieces.size(); i++ ) {
						for ( size_t j = 0; j < pieces[i].size(); j++ ) {
							lo.Set( Min( lo.x, pieces[i][j].x ), Min( lo.y, pieces[i][j].y ) );
							hi.Set( Max( hi.x, pieces[i][j].x ), Max( hi.y, pieces[i][j].y ) );
						}
					}
					if ( it->second * width * height > PANEL_COVERED * ( hi.x - lo.x ) * ( hi.y - lo.y ) ) {
						panelPiece_t whole;
						whole.push_back( lo );
						whole.push_back( idVec2( hi.x, lo.y ) );
						whole.push_back( hi );
						whole.push_back( idVec2( lo.x, hi.y ) );
						pieces.assign( 1, whole );
					}
				}
				model = ScaledModel( def, width, height, mirrored && !def.lettering, pieces.empty() ? NULL : &pieces, entityModel != NULL, models );
			}
			if ( !model ) {
				it = f.covered.erase( it );
				continue;
			}
			wallPanel_t p = {};
			p.model = model;
			p.skin = def.skin.empty() ? NULL : declManager->FindSkin( def.skin.c_str() );
			p.area = area;
			p.axis = idMat3( f.normal, mirrored ? -s : s, up );
			p.origin = f.origin + f.s * (float)( it->first.first + ( mirrored ? 1 : 0 ) ) + f.t * (float)( it->first.second + 1 );
			p.spin = def.spin;
			p.middle = f.origin + f.s * ( it->first.first + 0.5f ) + f.t * ( it->first.second + 0.5f );
			p.radius = 0.5f * Min( width, height );
			p.light = def.light.empty() ? NULL : declManager->FindMaterial( def.light.c_str() );
			p.shafts = def.shafts;
			p.size.Set( width, height );
			if ( entityModel ) {
				AddToModel( p, entityModel );
			} else {
				panels.Append( p );
			}
			any = true;
			++it;
		}
	}
	if ( !any ) {
		return;
	}

	// take the replaced copies out of the flat wall, cutting triangles that reach over their edges
	std::vector<idDrawVert> verts;
	std::vector<glIndex_t> indexes;
	std::vector<int> moved( tri->numVerts, -1 );
	std::vector<int> number( faces.size(), 0 );
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const int k = triFace[i / 3];
		const idVec2 *st = NULL;
		bool cut = false;
		int cell[4] = { 0, 0, 0, 0 };
		if ( k >= 0 ) {
			st = &faces[k].st[3 * number[k]++];
			CellRange( st, cell );
			for ( std::map<std::pair<int, int>, float>::iterator it = faces[k].covered.begin(); it != faces[k].covered.end() && !cut; ++it ) {
				cut = it->first.first >= cell[0] && it->first.first < cell[2] && it->first.second >= cell[1] && it->first.second < cell[3];
			}
		}
		if ( !cut ) {
			for ( int j = 0; j < 3; j++ ) {
				const int v = tri->indexes[i + j];
				if ( moved[v] < 0 ) {
					moved[v] = (int)verts.size();
					verts.push_back( tri->verts[v] );
				}
				indexes.push_back( moved[v] );
			}
			continue;
		}
		const idVec2 back = tri->verts[tri->indexes[i]].st - st[0];
		for ( int x = cell[0]; x < cell[2]; x++ ) {
			for ( int y = cell[1]; y < cell[3]; y++ ) {
				if ( faces[k].covered.find( std::make_pair( x, y ) ) != faces[k].covered.end() ) {
					continue;
				}
				const panelPoly_t poly = CellPoly( tri, i, st, x, y );
				if ( poly.size() < 3 || PolyArea( poly ) < 1e-5f ) {
					continue;
				}
				const int first = (int)verts.size();
				for ( size_t j = 0; j < poly.size(); j++ ) {
					verts.push_back( poly[j] );
					verts.back().st += back;
					if ( j >= 2 ) {
						indexes.push_back( first );
						indexes.push_back( first + (int)j - 1 );
						indexes.push_back( first + (int)j );
					}
				}
			}
		}
	}
	const bool mapGeometry = tri->mapGeometry;
	R_FreeStaticTriSurf( tri );
	tri = NULL;
	if ( !indexes.empty() ) {
		tri = R_AllocStaticTriSurf();
		tri->mapGeometry = mapGeometry;
		tri->numVerts = (int)verts.size();
		tri->numIndexes = (int)indexes.size();
		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
		memcpy( (void *)tri->verts, (const void *)verts.data(), tri->numVerts * sizeof( tri->verts[0] ) );
		memcpy( tri->indexes, indexes.data(), tri->numIndexes * sizeof( tri->indexes[0] ) );
	}
}

/*
====================
PanelFront

	How far the panel reaches into the room under a triangle, whose corners are given in the panel's own space
====================
*/
static float PanelFront( const idRenderModel *model, const idVec3 corner[3] ) {
	const idVec2 lo( Min( corner[0].y, Min( corner[1].y, corner[2].y ) ), Min( corner[0].z, Min( corner[1].z, corner[2].z ) ) );
	const idVec2 hi( Max( corner[0].y, Max( corner[1].y, corner[2].y ) ), Max( corner[0].z, Max( corner[1].z, corner[2].z ) ) );
	float front = 0.0f;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const srfTriangles_t *tri = model->Surface( i )->geometry;
		for ( int j = 0; tri && j + 2 < tri->numIndexes; j += 3 ) {
			const idVec3 &a = tri->verts[tri->indexes[j]].xyz, &b = tri->verts[tri->indexes[j + 1]].xyz, &c = tri->verts[tri->indexes[j + 2]].xyz;
			const float x = Max( a.x, Max( b.x, c.x ) );
			if ( x > front && Max( a.y, Max( b.y, c.y ) ) > lo.x && Min( a.y, Min( b.y, c.y ) ) < hi.x && Max( a.z, Max( b.z, c.z ) ) > lo.y && Min( a.z, Min( b.z, c.z ) ) < hi.y ) {
				front = x;
			}
		}
	}
	return front;
}

/*
====================
R_WallPanels_LiftDecals
====================
*/
void R_WallPanels_LiftDecals( idRenderModel *model, int area, const idList<wallPanel_t> &panels ) {
	const float DECAL_FARTHEST = 1.0f;		// from the wall
	const float PLATE_FARTHEST = 0.3f;		// a solid thing this thin is a picture too, the sides of a thicker one would tear off
	const float MOST_LIFT = 4.0f;

	std::vector<const wallPanel_t *> here;
	for ( int i = 0; i < panels.Num(); i++ ) {
		if ( panels[i].area == area && panels[i].spin == 0.0f ) {
			here.push_back( &panels[i] );
		}
	}
	for ( int s = 0; s < model->NumSurfaces() && !here.empty(); s++ ) {
		const modelSurface_t *surf = model->Surface( s );
		srfTriangles_t *tri = surf->geometry;
		if ( !tri || !tri->verts || !surf->shader ) {
			continue;
		}
		const float farthest = surf->shader->Coverage() == MC_OPAQUE ? PLATE_FARTHEST : DECAL_FARTHEST;

		// a picture stays in one piece: everything that shares corners moves as far as its highest part has to
		idList<int> decal;
		R_NumberDecals( tri, decal );
		std::vector<float> lift( tri->numVerts, 0.0f );
		std::vector<bool> flat( tri->numVerts, true );
		bool any = false;
		for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
			const idVec3 &a = tri->verts[tri->indexes[i]].xyz, &b = tri->verts[tri->indexes[i + 1]].xyz, &c = tri->verts[tri->indexes[i + 2]].xyz;
			const int root = decal[tri->indexes[i]];
			idVec3 normal = ( c - a ).Cross( b - a );
			if ( normal.Normalize() < 1e-4f ) {
				continue;
			}
			if ( normal * tri->verts[root].normal < 0.999f ) {
				flat[root] = false;
				continue;
			}
			for ( size_t p = 0; p < here.size(); p++ ) {
				const wallPanel_t &panel = *here[p];
				const float away = ( a - panel.origin ) * panel.axis[0];
				if ( away < 0.01f || away > farthest || normal * panel.axis[0] < 0.999f ) {
					continue;
				}
				idVec3 corner[3] = { a - panel.origin, b - panel.origin, c - panel.origin };
				for ( int k = 0; k < 3; k++ ) {
					corner[k].Set( corner[k] * panel.axis[0], corner[k] * panel.axis[1], corner[k] * panel.axis[2] );
				}
				// its distance from the wall is kept on top of the lift, so that pictures on pictures stay in order
				lift[root] = Max( lift[root], Min( PanelFront( panel.model, corner ), MOST_LIFT ) );
				any = any || lift[root] > 0.0f;
			}
		}
		if ( !any ) {
			continue;
		}
		for ( int i = 0; i < tri->numVerts; i++ ) {
			if ( flat[decal[i]] ) {
				tri->verts[i].xyz += tri->verts[decal[i]].normal * lift[decal[i]];
			}
		}
	}
}

// one side of a panel and the edges of its surface that end there
struct panelSide_t {
	idVec2						a, b;
	std::vector<panelRim_t>		rims;
};

/*
====================
FindSides

	Lists the sides at which a recess ends.
====================
*/
static void FindSides( const idRenderModel *model, const std::vector<panelPiece_t> &pieces, std::vector<panelSide_t> &sides ) {
	for ( size_t k = 0; k < pieces.size(); k++ ) {
		for ( size_t e = 0; e < pieces[k].size(); e++ ) {
			panelSide_t side;
			side.a = pieces[k][e];
			side.b = pieces[k][( e + 1 ) % pieces[k].size()];
			idVec2 d = side.b - side.a;
			const float length = d.Normalize();
			if ( length < 0.05f ) {
				continue;
			}
			for ( int i = 0; i < model->NumSurfaces(); i++ ) {
				const srfTriangles_t *tri = model->Surface( i )->geometry;
				for ( int j = 0; tri && j + 2 < tri->numIndexes; j += 3 ) {
					const idDrawVert poly[3] = { tri->verts[tri->indexes[j]], tri->verts[tri->indexes[j + 1]], tri->verts[tri->indexes[j + 2]] };
					AddRims( poly, 3, side.a, d, 0.02f, side.rims );
				}
			}
			bool recess = false;
			for ( size_t i = 0; i < side.rims.size() && !recess; i++ ) {
				recess = side.rims[i].to > 0.0f && side.rims[i].from < length && Min( side.rims[i].a.xyz.x, side.rims[i].b.xyz.x ) < -PANEL_END_RECESS;
			}
			if ( recess ) {
				sides.push_back( side );
			}
		}
	}
}

/*
====================
ThinWall

	How far one can go into the wall behind the panel before coming out on its other side, at most depth
====================
*/
static float ThinWall( const idRenderWorld &world, const wallPanel_t &panel, float depth ) {
	const float STEP = 1.0f;
	std::vector<panelPiece_t> pieces;
	const std::unordered_map<const idRenderModel *, std::vector<panelPiece_t>>::const_iterator cut = cutPieces.find( panel.model );
	if ( cut != cutPieces.end() ) {
		pieces = cut->second;
	} else {
		panelPiece_t whole;
		whole.push_back( idVec2( 0.0f, 0.0f ) );
		whole.push_back( idVec2( panel.size.x, 0.0f ) );
		whole.push_back( panel.size );
		whole.push_back( idVec2( 0.0f, panel.size.y ) );
		pieces.push_back( whole );
	}
	float thin = depth;
	for ( size_t i = 0; i < pieces.size(); i++ ) {
		idVec2 middle( 0.0f, 0.0f );
		for ( size_t j = 0; j < pieces[i].size(); j++ ) {
			middle += pieces[i][j] / (float)pieces[i].size();
		}
		// the middle, and half way from there to every corner
		for ( size_t j = 0; j <= pieces[i].size(); j++ ) {
			const idVec2 p = j ? ( middle + pieces[i][j - 1] ) * 0.5f : middle;
			const idVec3 at = panel.origin + panel.axis[1] * p.x + panel.axis[2] * p.y;
			for ( float d = 0.5f * STEP; d < thin; d += STEP ) {
				if ( world.PointInArea( at - panel.axis[0] * d ) < 0 ) {
					continue;
				}
				float solid = Max( d - STEP, 0.0f ), open = d;
				for ( int k = 0; k < 4; k++ ) {
					const float half = 0.5f * ( solid + open );
					( world.PointInArea( at - panel.axis[0] * half ) < 0 ? solid : open ) = half;
				}
				thin = solid;
			}
		}
	}
	return thin;
}

/*
====================
R_WallPanels_FitThinWalls
====================
*/
void R_WallPanels_FitThinWalls( const idRenderWorld &world, idList<wallPanel_t> &panels, idList<idRenderModel *> &models ) {
	const float LEAST_DEPTH = 0.1f;
	for ( int i = 0; i < panels.Num(); i++ ) {
		wallPanel_t &panel = panels[i];
		if ( panel.size.x <= 0.0f || panel.spin != 0.0f || panel.area < 0 || !panel.model->NumSurfaces() ) {
			continue;
		}
		const float depth = -panel.model->Bounds( NULL )[0].x;
		if ( depth <= LEAST_DEPTH ) {
			continue;
		}
		const float thin = ThinWall( world, panel, depth );
		if ( thin >= depth ) {
			continue;
		}
		// half of the wall for each of its two sides, in steps so that panels can share models
		const float fit = Max( LEAST_DEPTH, 0.25f * idMath::Floor( 2.0f * thin ) );
		if ( fit >= depth ) {
			continue;
		}
		const idStr name = va( "%s_thin%d", panel.model->Name(), idMath::FtoiFast( fit * 100.0f + 0.5f ) );
		std::unordered_map<std::string, idRenderModel *>::iterator found = panelModels.find( name.c_str() );
		if ( found != panelModels.end() ) {
			panel.model = found->second;
			continue;
		}
		const float scale = fit / depth;
		idRenderModel *copy = renderModelManager->AllocModel();
		copy->InitEmpty( name );
		for ( int j = 0; j < panel.model->NumSurfaces(); j++ ) {
			modelSurface_t surf = *panel.model->Surface( j );
			surf.id = copy->NumSurfaces();
			surf.geometry = R_CopyStaticTriSurf( surf.geometry );
			for ( int k = 0; k < surf.geometry->numVerts; k++ ) {
				idDrawVert &v = surf.geometry->verts[k];
				// what stands out in front of the wall keeps its shape
				if ( v.xyz.x < 0.0f ) {
					v.xyz.x *= scale;
					v.normal.x /= scale;
					v.normal.Normalize();
				}
			}
			copy->AddSurface( surf );
		}
		copy->FinishSurfaces();
		renderModelManager->AddModel( copy );
		models.Append( copy );
		panelModels[name.c_str()] = copy;
		const std::unordered_map<const idRenderModel *, std::vector<panelPiece_t>>::const_iterator cut = cutPieces.find( panel.model );
		if ( cut != cutPieces.end() ) {
			const std::vector<panelPiece_t> pieces = cut->second;
			cutPieces[copy] = pieces;
		}
		panel.model = copy;
	}
}

/*
====================
R_WallPanels_CloseEnds
====================
*/
void R_WallPanels_CloseEnds( const idRenderWorld &world, idList<wallPanel_t> &panels, idList<idRenderModel *> &models ) {
	const float BESIDE = 0.5f;		// how far from the picture's edge and the wall's plane to look for the wall
	struct ends_t {
		std::vector<idDrawVert>	verts;
		std::vector<glIndex_t>	indexes;
	};
	std::map<int, std::map<const idMaterial *, ends_t>> areas;
	std::unordered_map<const idRenderModel *, std::vector<panelSide_t>> found;

	for ( int i = 0; i < panels.Num(); i++ ) {
		const wallPanel_t &panel = panels[i];
		if ( panel.size.x <= 0.0f || panel.spin != 0.0f || panel.area < 0 || !panel.model->NumSurfaces() ) {
			continue;
		}
		std::unordered_map<const idRenderModel *, std::vector<panelSide_t>>::iterator known = found.find( panel.model );
		if ( known == found.end() ) {
			known = found.insert( std::make_pair( panel.model, std::vector<panelSide_t>() ) ).first;
			const std::unordered_map<const idRenderModel *, std::vector<panelPiece_t>>::const_iterator cut = cutPieces.find( panel.model );
			if ( cut != cutPieces.end() ) {
				FindSides( panel.model, cut->second, known->second );
			} else {
				panelPiece_t whole;
				whole.push_back( idVec2( 0.0f, 0.0f ) );
				whole.push_back( idVec2( panel.size.x, 0.0f ) );
				whole.push_back( panel.size );
				whole.push_back( idVec2( 0.0f, panel.size.y ) );
				FindSides( panel.model, std::vector<panelPiece_t>( 1, whole ), known->second );
			}
		}
		const std::vector<panelSide_t> &sides = known->second;
		std::vector<idDrawVert> verts;
		std::vector<glIndex_t> indexes;
		for ( size_t s = 0; s < sides.size(); s++ ) {
			const idVec2 &a = sides[s].a, &b = sides[s].b;
			idVec2 out( b.y - a.y, a.x - b.x );
			out.Normalize();
			int parts = 0;
			for ( int k = 0; k < PANEL_SIDE_PARTS; k++ ) {
				const idVec2 p = a + ( b - a ) * ( ( k + 0.5f ) / PANEL_SIDE_PARTS ) + out * BESIDE;
				const idVec3 beside = panel.origin + panel.axis[1] * p.x + panel.axis[2] * p.y;
				// the wall goes on where there is room in front of its plane and none behind it
				if ( world.PointInArea( beside + panel.axis[0] * BESIDE ) < 0 || world.PointInArea( beside - panel.axis[0] * BESIDE ) >= 0 ) {
					parts |= 1 << k;
				}
			}
			if ( parts ) {
				CloseRecesses( sides[s].rims, a, b, verts, indexes, PANEL_END_RECESS, parts );
			}
		}
		if ( indexes.empty() ) {
			continue;
		}
		const idMaterial *material = panel.model->Surface( 0 )->shader;
		ends_t &ends = areas[panel.area][panel.skin ? panel.skin->RemapShaderBySkin( material ) : material];
		const int first = (int)ends.verts.size();
		for ( size_t j = 0; j < verts.size(); j++ ) {
			verts[j].xyz = verts[j].xyz * panel.axis + panel.origin;
			verts[j].normal = verts[j].normal * panel.axis;
			ends.verts.push_back( verts[j] );
		}
		for ( size_t j = 0; j < indexes.size(); j++ ) {
			ends.indexes.push_back( first + indexes[j] );
		}
	}

	for ( std::map<int, std::map<const idMaterial *, ends_t>>::const_iterator area = areas.begin(); area != areas.end(); ++area ) {
		idRenderModel *model = renderModelManager->AllocModel();
		model->InitEmpty( va( "_panelends%d", area->first ) );
		for ( std::map<const idMaterial *, ends_t>::const_iterator it = area->second.begin(); it != area->second.end(); ++it ) {
			const ends_t &ends = it->second;
			if ( !it->first ) {
				continue;
			}
			const_cast<idMaterial *>( it->first )->AddReference();
			modelSurface_t surf;
			surf.id = model->NumSurfaces();
			surf.shader = it->first;
			surf.geometry = CopyTris( ends.verts, ends.indexes );
			model->AddSurface( surf );
		}
		model->FinishSurfaces();
		renderModelManager->AddModel( model );
		models.Append( model );
		panelModels[model->Name()] = model;
		wallPanel_t p = {};
		p.model = model;
		p.area = area->first;
		p.axis = mat3_identity;
		panels.Append( p );
	}
}

/*
====================
R_WallPanels_Turned
====================
*/
void R_WallPanels_Turned( const wallPanel_t &panel, int time, idVec3 &origin, idMat3 &axis ) {
	// in double: after an hour a float only knows the angle to a tenth of a degree, and the blades would stutter
	const float angle = (float)fmod( time * 0.001 * panel.spin, 360.0 );
	const idMat3 turn = idRotation( vec3_origin, panel.axis[0], angle ).ToMat3();
	axis = panel.axis * turn;
	origin = panel.middle + ( panel.origin - panel.middle ) * turn;
}

/*
====================
R_WallPanels_OfLight
====================
*/
const wallPanel_t *R_WallPanels_OfLight( const idList<wallPanel_t> &panels, const idVec3 &lightOrigin ) {
	const float FARTHEST = 64.0f;	// a duct is not deeper
	for ( int i = 0; i < panels.Num(); i++ ) {
		const wallPanel_t &panel = panels[i];
		if ( !panel.light && panel.shafts <= 0.0f ) {
			continue;
		}
		const idVec3 d = lightOrigin - panel.middle;
		const float behind = -( d * panel.axis[0] );
		if ( behind > 0.0f && behind < FARTHEST && ( d + panel.axis[0] * behind ).LengthSqr() < Square( panel.radius ) ) {
			return &panel;
		}
	}
	return NULL;
}

/*
====================
R_WallPanels_EndMap
====================
*/
void R_WallPanels_EndMap( const idList<wallPanel_t> &panels ) {
	if ( panels.Num() ) {
		int tris = 0;
		for ( std::unordered_map<std::string, idRenderModel *>::iterator it = panelModels.begin(); it != panelModels.end(); ++it ) {
			for ( int i = 0; it->second && i < it->second->NumSurfaces(); i++ ) {
				tris += it->second->Surface( i )->geometry->numIndexes / 3;
			}
		}
		common->Printf( "Wall panels: %d walls replaced, %d shapes of panels, %d triangles\n", panels.Num(), (int)panelModels.size(), tris );
	}
	panelDefs.clear();
	stepDefs.clear();
	placedModels.clear();
	panelModels.clear();
	cutPieces.clear();
	bentModels.clear();
	splitModels.clear();
}
