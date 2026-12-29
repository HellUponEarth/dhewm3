/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/SmoothCurves.h"
#include "renderer/Model.h"
#include "renderer/tr_local.h"

// see SmoothCurves.h

idCVar r_smoothCurves( "r_smoothCurves", "3", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "how often the facets of curved level surfaces such as pipes are halved, 0 = original facets, used when a level loads", 0, 4 );

namespace {

const float CURVE_MIN_ANGLE = 4.0f;		// degrees between the normals of an edge's ends, finer curves look round already
const float CURVE_MAX_ANGLE = 100.0f;	// railings are squares with round normals: 90 degrees
const float CURVE_MIN_BULGE = 0.06f;	// units, less is not visible
const float CURVE_SAME_NORMAL = 0.9f;	// cosine, normals in one place that belong to the same curve

struct curveVert_t {
	idDrawVert		v;
	idVec3			shape;		// normal that decides the curve: the same for all vertexes in this place that belong to it
	int				place;
};

struct curvePlace_t {
	idVec3				xyz;
	std::vector<idVec3>	normals;	// sums, one for each curve that meets here
	float				radius;	// of the tightest curve that goes through here
};

struct curveMiddle_t {
	idVec3			xyz, bulge;
	float			radius;
	int				place;
};

struct curveSurface_t {
	srfTriangles_t *			tri;
	std::vector<curveVert_t>	verts;
	std::vector<glIndex_t>		indexes;
	bool						changed;
};

typedef unsigned long long edgeKey_t;

/*
====================
EdgeKey
====================
*/
edgeKey_t EdgeKey( int a, int b ) {
	return ( (edgeKey_t)(unsigned int)Min( a, b ) << 32 ) | (unsigned int)Max( a, b );
}

/*
====================
PlaceKey
====================
*/
edgeKey_t PlaceKey( const idVec3 &p, int dx, int dy, int dz ) {
	// cells of 1/16 unit, the compiler's own snapping is finer. Levels span +-128k units, which fits in 21 bits after wrapping.
	const edgeKey_t x = (edgeKey_t)( (long long)floorf( p.x * 16.0f ) + dx ) & 0x1fffff;
	const edgeKey_t y = (edgeKey_t)( (long long)floorf( p.y * 16.0f ) + dy ) & 0x1fffff;
	const edgeKey_t z = (edgeKey_t)( (long long)floorf( p.z * 16.0f ) + dz ) & 0x1fffff;
	return x | ( y << 21 ) | ( z << 42 );
}

/*
===============================================================================

	idCurveSmoother

	Halves the facets of one curved surface, see SmoothCurves.h.

===============================================================================
*/

class idCurveSmoother {
public:
	std::vector<curvePlace_t>							places;

	// looks for a place within 0.02 units, or makes a new one
	int													FindPlace( const idVec3 &p ) {
		for ( int i = 0; i < 27; i++ ) {
			const std::unordered_map<edgeKey_t, std::vector<int> >::iterator cell = cells.find( PlaceKey( p, i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1 ) );
			if ( cell == cells.end() ) {
				continue;
			}
			for ( size_t j = 0; j < cell->second.size(); j++ ) {
				if ( ( places[cell->second[j]].xyz - p ).LengthSqr() < Square( 0.02f ) ) {
					return cell->second[j];
				}
			}
		}
		curvePlace_t place;
		place.xyz = p;
		place.radius = idMath::INFINITY;
		places.push_back( place );
		cells[PlaceKey( p, 0, 0, 0 )].push_back( (int)places.size() - 1 );
		return (int)places.size() - 1;
	}

	// where several patches meet, their normals can differ a little: the curve needs one for all of them
	void												AddNormal( int place, const idVec3 &normal ) {
		std::vector<idVec3> &n = places[place].normals;
		for ( size_t i = 0; i < n.size(); i++ ) {
			if ( n[i] * normal > CURVE_SAME_NORMAL * n[i].Length() ) {
				n[i] += normal;
				return;
			}
		}
		n.push_back( normal );
	}

	idVec3												ShapeNormal( int place, const idVec3 &normal ) const {
		const std::vector<idVec3> &n = places[place].normals;
		idVec3 best = normal;
		float bestCosine = -2.0f;
		for ( size_t i = 0; i < n.size(); i++ ) {
			const float cosine = n[i] * normal / Max( n[i].Length(), 1e-6f );
			if ( cosine > bestCosine ) {
				bestCosine = cosine;
				best = n[i];
			}
		}
		best.Normalize();
		return best;
	}

	// the way an arc through both vertexes rises above the middle of their edge, false if there is none
	static bool											Arc( const curveVert_t &a, const curveVert_t &b, idVec3 &bulge, float &radius ) {
		const float cosine = a.shape * b.shape;
		if ( cosine > idMath::Cos( DEG2RAD( CURVE_MIN_ANGLE ) ) || cosine < idMath::Cos( DEG2RAD( CURVE_MAX_ANGLE ) ) ) {
			return false;
		}
		const idVec3 edge = b.v.xyz - a.v.xyz;
		const float length = edge.Length();
		const float wa = edge * a.shape, wb = -( edge * b.shape );
		// on an arc both normals lean away from the edge by the same angle
		if ( length < 0.05f || wa * wb <= 0.0f || idMath::Fabs( wa - wb ) > 0.3f * length ) {
			return false;
		}
		// exact for a circle: the arc rises tan( angle / 4 ) / 2 above an edge of length 1
		const float angle = idMath::ACos( cosine );
		bulge = ( a.shape * wa + b.shape * wb ) * ( -0.5f * idMath::Tan( angle * 0.25f ) / idMath::Sin( angle ) );
		radius = length / ( 2.0f * idMath::Sin( angle * 0.5f ) );
		return true;
	}

	void												CollectRadii( const std::vector<curveSurface_t> &surfaces ) {
		for ( size_t s = 0; s < surfaces.size(); s++ ) {
			const curveSurface_t &surf = surfaces[s];
			for ( size_t i = 0; i < surf.indexes.size(); i++ ) {
				const curveVert_t &a = surf.verts[surf.indexes[i]], &b = surf.verts[surf.indexes[i % 3 == 2 ? i - 2 : i + 1]];
				idVec3 bulge;
				float radius;
				if ( a.place != b.place && Arc( a, b, bulge, radius ) ) {
					places[a.place].radius = Min( places[a.place].radius, radius );
					places[b.place].radius = Min( places[b.place].radius, radius );
				}
			}
		}
	}

	// the same for edges that are part of a curve
	bool												Bulge( const curveVert_t &a, const curveVert_t &b, idVec3 &bulge ) const {
		float unused;
		if ( !Arc( a, b, bulge, unused ) ) {
			return false;
		}
		// A straight railing between two mitred corners has the normals of an arc along its whole length. It is told from a
		// real bend by its thickness: a bend of a pipe rises by less than half of the pipe's radius from one ring to the next.
		// The second case is a wide curve with a narrow rounded rim.
		const float height = bulge.Length(), radius = Min( places[a.place].radius, places[b.place].radius );
		return height > CURVE_MIN_BULGE && ( height < 0.5f * radius || ( height < 2.5f && radius < 1.0f && radius < 0.4f * height ) );
	}

	// notes the curves of all edges, true if there are any
	bool												CollectMiddles( const std::vector<curveSurface_t> &surfaces ) {
		middles.clear();
		for ( size_t s = 0; s < surfaces.size(); s++ ) {
			const curveSurface_t &surf = surfaces[s];
			for ( size_t i = 0; i < surf.indexes.size(); i++ ) {
				const curveVert_t &a = surf.verts[surf.indexes[i]], &b = surf.verts[surf.indexes[i % 3 == 2 ? i - 2 : i + 1]];
				idVec3 bulge;
				if ( a.place == b.place || !Bulge( a, b, bulge ) ) {
					continue;
				}
				std::vector<curveMiddle_t> &list = middles[EdgeKey( a.place, b.place )];
				bool known = false;
				for ( size_t k = 0; k < list.size() && !known; k++ ) {
					known = Close( list[k].bulge, bulge );
				}
				if ( !known ) {
					curveMiddle_t m;
					m.bulge = bulge;
					m.xyz = ( places[a.place].xyz + places[b.place].xyz ) * 0.5f + bulge;
					m.place = -1;
					m.radius = Min( places[a.place].radius, places[b.place].radius );
					list.push_back( m );
				}
			}
		}
		for ( std::unordered_map<edgeKey_t, std::vector<curveMiddle_t> >::iterator it = middles.begin(); it != middles.end(); ++it ) {
			for ( size_t k = 0; k < it->second.size(); k++ ) {
				const int place = FindPlace( it->second[k].xyz );
				places[place].radius = Min( places[place].radius, it->second[k].radius );
				it->second[k].place = place;
			}
		}
		return !middles.empty();
	}

	// the new vertex of an edge, false if it stays straight. faceNormal: of the triangle that asks
	bool												Middle( const curveVert_t &a, const curveVert_t &b, const idVec3 &faceNormal, curveVert_t &mid ) const {
		const std::unordered_map<edgeKey_t, std::vector<curveMiddle_t> >::const_iterator found = middles.find( EdgeKey( a.place, b.place ) );
		if ( found == middles.end() ) {
			return false;
		}
		const std::vector<curveMiddle_t> &list = found->second;
		const curveMiddle_t *use = NULL;
		idVec3 bulge;
		const bool curved = Bulge( a, b, bulge );
		for ( size_t k = 0; k < list.size() && !use; k++ ) {
			// a flat neighbour, such as the end of a pipe, follows the curve within its own plane
			if ( curved ? Close( list[k].bulge, bulge ) : idMath::Fabs( list[k].bulge * faceNormal ) < 0.2f * list[k].bulge.Length() ) {
				use = &list[k];
			}
		}
		if ( !use ) {
			return false;
		}
		mid.v = a.v;
		mid.v.xyz = places[use->place].xyz;
		mid.v.st = ( a.v.st + b.v.st ) * 0.5f;
		if ( !curved ) {
			mid.v.normal = a.v.normal;
			mid.shape = a.shape;
		} else {
			mid.v.normal = a.v.normal + b.v.normal;
			mid.shape = a.shape + b.shape;
		}
		mid.v.normal.Normalize();
		mid.shape.Normalize();
		for ( int i = 0; i < 4; i++ ) {
			mid.v.color[i] = (byte)( ( a.v.color[i] + b.v.color[i] ) / 2 );
		}
		mid.place = use->place;
		return true;
	}

private:
	std::unordered_map<edgeKey_t, std::vector<int> >	cells;
	std::unordered_map<edgeKey_t, std::vector<curveMiddle_t> >	middles;	// places of an edge's ends -> its curves

	static bool											Close( const idVec3 &a, const idVec3 &b ) {
		return ( a - b ).LengthSqr() < Square( 0.05f + 0.35f * Max( a.Length(), b.Length() ) );
	}
};

/*
====================
PlaneST

	Texture coordinates of a point in the plane of a triangle
====================
*/
bool PlaneST( const idDrawVert &a, const idDrawVert &b, const idDrawVert &c, const idVec3 &p, idVec2 &st ) {
	const idVec3 e1 = b.xyz - a.xyz, e2 = c.xyz - a.xyz, d = p - a.xyz;
	const float g11 = e1 * e1, g12 = e1 * e2, g22 = e2 * e2, det = g11 * g22 - g12 * g12;
	if ( det < 1e-4f * g11 * g22 ) {
		return false;
	}
	const float u = ( ( d * e1 ) * g22 - ( d * e2 ) * g12 ) / det, v = ( ( d * e2 ) * g11 - ( d * e1 ) * g12 ) / det;
	st = a.st + ( b.st - a.st ) * u + ( c.st - a.st ) * v;
	return true;
}

/*
====================
SplitSurface
====================
*/
void SplitSurface( const idCurveSmoother &smoother, curveSurface_t &surf ) {
	std::unordered_map<edgeKey_t, int> done;	// curved edge -> its new vertex
	std::vector<glIndex_t> finer;
	finer.reserve( surf.indexes.size() * 2 );
	bool any = false;
	for ( size_t i = 0; i + 2 < surf.indexes.size(); i += 3 ) {
		const glIndex_t t[3] = { surf.indexes[i], surf.indexes[i + 1], surf.indexes[i + 2] };
		idVec3 faceNormal = ( surf.verts[t[2]].v.xyz - surf.verts[t[0]].v.xyz ).Cross( surf.verts[t[1]].v.xyz - surf.verts[t[0]].v.xyz );
		faceNormal.Normalize();
		int mid[3], split = 0;
		for ( int j = 0; j < 3; j++ ) {
			const glIndex_t a = t[j], b = t[( j + 1 ) % 3];
			mid[j] = -1;
			curveVert_t v;
			if ( surf.verts[a].place == surf.verts[b].place || !smoother.Middle( surf.verts[a], surf.verts[b], faceNormal, v ) ) {
				continue;
			}
			const std::unordered_map<edgeKey_t, int>::const_iterator found = done.find( EdgeKey( a, b ) );
			if ( found != done.end() ) {
				mid[j] = found->second;
			} else {
				idVec3 bulge;
				if ( !smoother.Bulge( surf.verts[a], surf.verts[b], bulge ) ) {
					PlaneST( surf.verts[t[0]].v, surf.verts[t[1]].v, surf.verts[t[2]].v, v.v.xyz, v.v.st );
				}
				mid[j] = (int)surf.verts.size();
				surf.verts.push_back( v );
				done[EdgeKey( a, b )] = mid[j];
			}
			split++;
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
		const glIndex_t a = t[r], b = t[( r + 1 ) % 3], c = t[( r + 2 ) % 3];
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
	if ( any ) {
		surf.indexes.swap( finer );
		surf.changed = true;
	}
}

/*
====================
HasCurves

	Most brush models are boxes, find that out before anything is copied
====================
*/
bool HasCurves( const srfTriangles_t *tri ) {
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const idDrawVert &a = tri->verts[tri->indexes[i]], &b = tri->verts[tri->indexes[i + 1]], &c = tri->verts[tri->indexes[i + 2]];
		if ( a.normal * b.normal < 0.997f || a.normal * c.normal < 0.997f ) {
			return true;
		}
	}
	return false;
}

}	// namespace

/*
====================
R_SmoothCurves
====================
*/
void R_SmoothCurves( idRenderModel *model ) {
	const int levels = r_smoothCurves.GetInteger();
	if ( levels <= 0 ) {
		return;
	}
	bool curved = false;
	for ( int i = 0; i < model->NumSurfaces() && !curved; i++ ) {
		curved = HasCurves( model->Surface( i )->geometry );
	}
	if ( !curved ) {
		return;
	}

	idCurveSmoother smoother;
	std::vector<curveSurface_t> surfaces;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *from = model->Surface( i );
		// models that stand in for flat pictures (d3r_models/) are finished already
		if ( !from->shader || !from->shader->IsDrawn() || from->shader->Deform() != DFRM_NONE || !idStr::Icmpn( from->shader->GetName(), "d3r_models/", 11 ) ) {
			continue;
		}
		surfaces.push_back( curveSurface_t() );
		curveSurface_t &surf = surfaces.back();
		surf.tri = from->geometry;
		surf.changed = false;
		surf.indexes.assign( surf.tri->indexes, surf.tri->indexes + surf.tri->numIndexes );
		surf.verts.resize( surf.tri->numVerts );
		for ( int j = 0; j < surf.tri->numVerts; j++ ) {
			surf.verts[j].v = surf.tri->verts[j];
			surf.verts[j].place = smoother.FindPlace( surf.verts[j].v.xyz );
			smoother.AddNormal( surf.verts[j].place, surf.verts[j].v.normal );
		}
	}
	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		for ( size_t j = 0; j < surfaces[s].verts.size(); j++ ) {
			curveVert_t &v = surfaces[s].verts[j];
			v.shape = smoother.ShapeNormal( v.place, v.v.normal );
		}
	}
	smoother.CollectRadii( surfaces );
	for ( int level = 0; level < levels && smoother.CollectMiddles( surfaces ); level++ ) {
		for ( size_t s = 0; s < surfaces.size(); s++ ) {
			SplitSurface( smoother, surfaces[s] );
		}
	}

	for ( size_t s = 0; s < surfaces.size(); s++ ) {
		const curveSurface_t &surf = surfaces[s];
		if ( !surf.changed ) {
			continue;
		}
		// resized in place, so that everything else the loader has set on the surface stays
		srfTriangles_t *tri = surf.tri;
		R_ResizeStaticTriSurfVerts( tri, (int)surf.verts.size() );
		R_ResizeStaticTriSurfIndexes( tri, (int)surf.indexes.size() );
		tri->numVerts = (int)surf.verts.size();
		tri->numIndexes = (int)surf.indexes.size();
		for ( int j = 0; j < tri->numVerts; j++ ) {
			tri->verts[j] = surf.verts[j].v;
		}
		memcpy( tri->indexes, surf.indexes.data(), tri->numIndexes * sizeof( tri->indexes[0] ) );
	}
}
