/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include <map>
#include <utility>
#include <vector>

#include "sys/platform.h"
#include "renderer/SmoothCurves.h"
#include "renderer/tr_local.h"

// Code Modification - Smooth Curves: see SmoothCurves.h

idCVar r_smoothCurves( "r_smoothCurves", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "how often the facets of curved level surfaces such as pipes are halved, 0 = original facets, used when a level loads", 0, 4 );

namespace {

const float CURVE_MIN_ANGLE = 4.0f;		// degrees between the normals of an edge's ends, finer curves look round already
const float CURVE_MAX_ANGLE = 64.0f;	// more is a corner with averaged normals, not a curve
const float CURVE_MIN_BULGE = 0.03f;	// units, less is not visible

bool PositionLess( const idVec3 &a, const idVec3 &b ) {
	return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z;
}

// The point of the curve half way between two vertexes, false if the edge is straight. The ends are taken in a fixed
// order, so that the triangles on both sides get exactly the same point, also when they belong to different surfaces.
bool CurveMiddle( const idDrawVert &v0, const idDrawVert &v1, idDrawVert &mid ) {
	const bool swap = PositionLess( v1.xyz, v0.xyz );
	const idDrawVert &a = swap ? v1 : v0, &b = swap ? v0 : v1;
	const float cosine = a.normal * b.normal;
	if ( cosine > idMath::Cos( DEG2RAD( CURVE_MIN_ANGLE ) ) || cosine < idMath::Cos( DEG2RAD( CURVE_MAX_ANGLE ) ) ) {
		return false;
	}
	const idVec3 edge = b.xyz - a.xyz;
	const float length = edge.Length();
	const float wa = edge * a.normal, wb = -( edge * b.normal );
	// on an arc both normals lean away from the edge by the same angle
	if ( length < 0.05f || wa * wb <= 0.0f || idMath::Fabs( wa - wb ) > 0.12f * length ) {
		return false;
	}
	// exact for a circle: the arc rises tan( angle / 4 ) / 2 above an edge of length 1
	const float angle = idMath::ACos( cosine );
	const idVec3 bulge = ( a.normal * wa + b.normal * wb ) * ( -0.5f * idMath::Tan( angle * 0.25f ) / idMath::Sin( angle ) );
	if ( bulge.LengthSqr() < Square( CURVE_MIN_BULGE ) ) {
		return false;
	}
	mid = a;
	mid.xyz = ( a.xyz + b.xyz ) * 0.5f + bulge;
	mid.st = ( a.st + b.st ) * 0.5f;
	mid.normal = a.normal + b.normal;
	mid.normal.Normalize();
	for ( int i = 0; i < 4; i++ ) {
		mid.color[i] = (byte)( ( a.color[i] + b.color[i] ) / 2 );
	}
	return true;
}

}	// namespace

void R_SmoothCurves( const idMaterial *material, srfTriangles_t *tri ) {
	const int levels = r_smoothCurves.GetInteger();
	if ( levels <= 0 || !material || !material->IsDrawn() || material->Deform() != DFRM_NONE || !tri || tri->numIndexes < 3 ) {
		return;
	}
	std::vector<idDrawVert> verts;
	std::vector<glIndex_t> indexes;
	for ( int level = 0; level < levels; level++ ) {
		if ( level == 0 ) {
			// most surfaces are flat, find that out before anything is copied
			bool curved = false;
			for ( int i = 0; i + 2 < tri->numIndexes && !curved; i += 3 ) {
				idDrawVert mid;
				for ( int j = 0; j < 3 && !curved; j++ ) {
					curved = CurveMiddle( tri->verts[tri->indexes[i + j]], tri->verts[tri->indexes[i + ( j + 1 ) % 3]], mid );
				}
			}
			if ( !curved ) {
				return;
			}
			verts.assign( tri->verts, tri->verts + tri->numVerts );
			indexes.assign( tri->indexes, tri->indexes + tri->numIndexes );
		}
		std::map<std::pair<glIndex_t, glIndex_t>, int> middles;		// edge -> its middle vertex, -1 = straight
		std::vector<glIndex_t> finer;
		finer.reserve( indexes.size() * 4 );
		bool any = false;
		for ( size_t i = 0; i + 2 < indexes.size(); i += 3 ) {
			int mid[3], split = 0;
			for ( int j = 0; j < 3; j++ ) {
				const glIndex_t a = indexes[i + j], b = indexes[i + ( j + 1 ) % 3];
				const std::pair<glIndex_t, glIndex_t> edge( Min( a, b ), Max( a, b ) );
				std::map<std::pair<glIndex_t, glIndex_t>, int>::iterator found = middles.find( edge );
				if ( found == middles.end() ) {
					idDrawVert v;
					int index = -1;
					if ( CurveMiddle( verts[a], verts[b], v ) ) {
						index = (int)verts.size();
						verts.push_back( v );
					}
					found = middles.insert( std::make_pair( edge, index ) ).first;
				}
				mid[j] = found->second;
				split += mid[j] >= 0;
			}
			any |= split > 0;
			// turn the triangle so that one case is left for each number of split edges
			int r = 0;
			if ( split == 1 ) {
				while ( mid[r] < 0 ) {
					r++;
				}
			} else if ( split == 2 ) {
				while ( mid[( r + 2 ) % 3] >= 0 ) {
					r++;
				}
			}
			const glIndex_t a = indexes[i + r], b = indexes[i + ( r + 1 ) % 3], c = indexes[i + ( r + 2 ) % 3];
			const glIndex_t ab = mid[r], bc = mid[( r + 1 ) % 3], ca = mid[( r + 2 ) % 3];
			#define SMOOTH_TRI( x, y, z ) finer.push_back( x ), finer.push_back( y ), finer.push_back( z )
			if ( split == 0 ) {
				SMOOTH_TRI( a, b, c );
			} else if ( split == 1 ) {
				SMOOTH_TRI( a, ab, c );
				SMOOTH_TRI( ab, b, c );
			} else if ( split == 2 ) {
				SMOOTH_TRI( ab, b, bc );
				SMOOTH_TRI( a, ab, bc );
				SMOOTH_TRI( a, bc, c );
			} else {
				SMOOTH_TRI( a, ab, ca );
				SMOOTH_TRI( ab, b, bc );
				SMOOTH_TRI( ca, bc, c );
				SMOOTH_TRI( ab, bc, ca );
			}
			#undef SMOOTH_TRI
		}
		indexes.swap( finer );
		if ( !any ) {
			break;
		}
	}

	// resized in place, so that everything else the loader has set on the surface stays
	R_ResizeStaticTriSurfVerts( tri, (int)verts.size() );
	R_ResizeStaticTriSurfIndexes( tri, (int)indexes.size() );
	tri->numVerts = (int)verts.size();
	tri->numIndexes = (int)indexes.size();
	memcpy( (void *)tri->verts, (const void *)verts.data(), tri->numVerts * sizeof( tri->verts[0] ) );
	memcpy( tri->indexes, indexes.data(), tri->numIndexes * sizeof( tri->indexes[0] ) );
}
// End of Code Modification - Smooth Curves
