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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
===============================================================================

	R_LocalTrace: does a line hit a triangle surface, and where. Bullets on monsters and the crosshair end up here.
	r_fastModelTrace skips the parts of a posed model the line can't touch, see R_LocalTracePosed.

===============================================================================
*/

#if defined( __SSE2__ ) || defined( _M_X64 )
	#include <emmintrin.h>	// Code Modification - Fast Model Traces
#endif
#include <atomic>
#include <memory>
#include <utility>
#include <vector>

#include "sys/platform.h"

#include "renderer/tr_local.h"
#include "renderer/GpuSkinning.h"	// Code Modification - Fast Model Traces

//#define TEST_TRACE

// Code Modification - Fast Model Traces: the test of one triangle, taken out of R_LocalTrace() unchanged so that both ways to
// get at the vertexes share it
static void R_TraceTriangle( localTrace_t &hit, const idVec3 &start, const idVec3 &end, const idVec3 &startDir, const float radiusSqr,
		const idPlane &plane, const idVec3 &v0, const idVec3 &v1, const idVec3 &v2, const glIndex_t *indexes ) {
	float		d1, d2, f, d;
	float		edgeLengthSqr;
	idVec3		point;
	idVec3		dir[3];
	idVec3		cross;
	idVec3		edge;

	d1 = plane.Distance( start );
	d2 = plane.Distance( end );

	if ( d1 <= d2 ) {
		return;		// comning at it from behind or parallel
	}

	if ( d1 < 0.0f ) {
		return;		// starts past it
	}

	if ( d2 > 0.0f ) {
		return;		// finishes in front of it
	}

	f = d1 / ( d1 - d2 );

	if ( f < 0.0f ) {
		return;		// shouldn't happen
	}

	if ( f >= hit.fraction ) {
		return;		// have already hit something closer
	}

	// find the exact point of impact with the plane
	point = start + f * startDir;

	// see if the point is within the three edges
	// if radius > 0 the triangle is expanded with a circle in the triangle plane

	dir[0] = v0 - point;
	dir[1] = v1 - point;

	cross = dir[0].Cross( dir[1] );
	d = plane.Normal() * cross;
	if ( d > 0.0f ) {
		if ( radiusSqr <= 0.0f ) {
			return;
		}
		edge = v0 - v1;
		edgeLengthSqr = edge.LengthSqr();
		if ( cross.LengthSqr() > edgeLengthSqr * radiusSqr ) {
			return;
		}
		d = edge * dir[0];
		if ( d < 0.0f ) {
			edge = v0 - v2;
			d = edge * dir[0];
			if ( d < 0.0f ) {
				if ( dir[0].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		} else if ( d > edgeLengthSqr ) {
			edge = v1 - v2;
			d = edge * dir[1];
			if ( d < 0.0f ) {
				if ( dir[1].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		}
	}

	dir[2] = v2 - point;

	cross = dir[1].Cross( dir[2] );
	d = plane.Normal() * cross;
	if ( d > 0.0f ) {
		if ( radiusSqr <= 0.0f ) {
			return;
		}
		edge = v1 - v2;
		edgeLengthSqr = edge.LengthSqr();
		if ( cross.LengthSqr() > edgeLengthSqr * radiusSqr ) {
			return;
		}
		d = edge * dir[1];
		if ( d < 0.0f ) {
			edge = v1 - v0;
			d = edge * dir[1];
			if ( d < 0.0f ) {
				if ( dir[1].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		} else if ( d > edgeLengthSqr ) {
			edge = v2 - v0;
			d = edge * dir[2];
			if ( d < 0.0f ) {
				if ( dir[2].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		}
	}

	cross = dir[2].Cross( dir[0] );
	d = plane.Normal() * cross;
	if ( d > 0.0f ) {
		if ( radiusSqr <= 0.0f ) {
			return;
		}
		edge = v2 - v0;
		edgeLengthSqr = edge.LengthSqr();
		if ( cross.LengthSqr() > edgeLengthSqr * radiusSqr ) {
			return;
		}
		d = edge * dir[2];
		if ( d < 0.0f ) {
			edge = v2 - v1;
			d = edge * dir[2];
			if ( d < 0.0f ) {
				if ( dir[2].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		} else if ( d > edgeLengthSqr ) {
			edge = v0 - v1;
			d = edge * dir[0];
			if ( d < 0.0f ) {
				if ( dir[0].LengthSqr() > radiusSqr ) {
					return;
				}
			}
		}
	}

	// we hit it
	hit.fraction = f;
	hit.normal = plane.Normal();
	hit.point = point;
	hit.indexes[0] = indexes[0];
	hit.indexes[1] = indexes[1];
	hit.indexes[2] = indexes[2];
}

idCVar r_fastModelTrace( "r_fastModelTrace", "1", CVAR_RENDERER | CVAR_INTEGER,
	"traces against animated models: 1 = pose only the parts of the model the line comes near, 0 = the drawn model, "
	"2 = both, and report every difference (slow)", 0, 2 );

/*
=================
R_TraceRowsCull

idSIMD::TracePointCull() for vertexes in rows, the same bits. num is a multiple of 4.
=================
*/
static byte R_TraceRowsCull( byte *cullBits, const float radius, const idPlane *planes, const float *x, const float *y, const float *z, const uint32_t num ) {
	byte totalOr = 0;
#if defined( __SSE2__ ) || defined( _M_X64 )
	const __m128 r = _mm_set1_ps( radius );
	for ( uint32_t i = 0; i < num; i += 4 ) {
		const __m128 vx = _mm_loadu_ps( x + i ), vy = _mm_loadu_ps( y + i ), vz = _mm_loadu_ps( z + i );
		int inside[4], beyond[4];
		for ( int p = 0; p < 4; p++ ) {
			const __m128 d = _mm_add_ps( _mm_add_ps( _mm_add_ps( _mm_mul_ps( _mm_set1_ps( planes[p][0] ), vx ), _mm_mul_ps( _mm_set1_ps( planes[p][1] ), vy ) ),
				_mm_mul_ps( _mm_set1_ps( planes[p][2] ), vz ) ), _mm_set1_ps( planes[p][3] ) );
			inside[p] = _mm_movemask_ps( _mm_add_ps( d, r ) ) ^ 15;
			beyond[p] = _mm_movemask_ps( _mm_sub_ps( d, r ) );
		}
		for ( int k = 0; k < 4; k++ ) {
			byte bits = 0;
			for ( int p = 0; p < 4; p++ ) {
				bits |= ( ( inside[p] >> k ) & 1 ) << p;
				bits |= ( ( beyond[p] >> k ) & 1 ) << ( p + 4 );
			}
			cullBits[i + k] = bits;
			totalOr |= bits;
		}
	}
#else
	for ( uint32_t i = 0; i < num; i++ ) {
		byte bits = 0;
		for ( int p = 0; p < 4; p++ ) {
			const float d = planes[p].Distance( idVec3( x[i], y[i], z[i] ) );
			bits |= ( d + radius < 0.0f ? 0 : 1 ) << p;
			bits |= ( d - radius < 0.0f ? 1 : 0 ) << ( p + 4 );
		}
		cullBits[i] = bits;
		totalOr |= bits;
	}
#endif
	return totalOr;
}

/*
=================
R_LocalTracePosed

A monster posed by the graphics card has no vertexes on the CPU. Posing all of them for one line made every sight
check of a monster past a detailed one cost milliseconds, for the few triangles around the line. False = not such a surface.
=================
*/
bool R_LocalTracePosed( localTrace_t &hit, const idVec3 &start, const idVec3 &end, const float radius, const srfTriangles_t *tri ) {
	static thread_local std::vector<std::pair<float, int>> groups;
	// a snapshot may be traced by several threads, so only a pose that is made for traces keeps its results
	static thread_local md5TraceCache_t scratch;
	md5TraceCache_t &cache = tri->pose && tri->pose->trace ? *tri->pose->trace : scratch;
	if ( !R_MD5_TraceGroups( tri, start, end, radius, cache, groups ) ) {
		return false;
	}
	hit.fraction = 1.0f;
	if ( groups.empty() ) {
		return true;
	}
	// the planes of R_LocalTraceAll()
	idPlane planes[4];
	idVec3 startDir = end - start;
	startDir.Normalize();
	startDir.NormalVectors( planes[0].Normal(), planes[1].Normal() );
	planes[0][3] = - start * planes[0].Normal();
	planes[1][3] = - start * planes[1].Normal();
	planes[2] = startDir;
	planes[2][3] = - start * planes[2].Normal();
	planes[3] = -startDir;
	planes[3][3] = - end * planes[3].Normal();
	startDir = end - start;
	const float radiusSqr = Square( radius );
	idDrawVert triVerts[3];
	byte cullBits[MD5_TRACE_GROUP * 3 + 3];
	const md5GpuMesh_t &mesh = *tri->pose->mesh;
	for ( size_t g = 0; g < groups.size(); g++ ) {
		if ( groups[g].first > hit.fraction ) {
			break;		// everything else is behind the hit
		}
		const md5GpuMesh_t::traceGroup_t &group = mesh.traceGroups[groups[g].second];
		const float *x = R_MD5_TraceVerts( tri, cache, groups[g].second );
		const uint32_t row = ( group.numVerts + 3 ) & ~3u;
		const float *y = x + row, *z = y + row;
		const byte totalOr = R_TraceRowsCull( cullBits, radius, planes, x, y, z, row );
		if ( ( ( totalOr ^ ( totalOr >> 4 ) ) & 3 ) || ( ( totalOr ^ ( totalOr >> 1 ) ) & 4 ) ) {
			continue;
		}
		for ( uint32_t t = group.firstTri; t < group.firstTri + group.numTris; t++ ) {
			const uint8_t *c = &mesh.traceCorners[t * 3];
			const byte triOr = cullBits[c[0]] | cullBits[c[1]] | cullBits[c[2]];
			if ( ( ( triOr ^ ( triOr >> 4 ) ) & 3 ) || ( ( triOr ^ ( triOr >> 1 ) ) & 4 ) ) {
				continue;
			}
			// half of them face away, and a wide trace finds most of the others behind the hit it already has: see that
			// before the exact plane is made. The margin leaves every close call to the exact test.
			const idVec3 v0( x[c[0]], y[c[0]], z[c[0]] ), v1( x[c[1]], y[c[1]], z[c[1]] ), v2( x[c[2]], y[c[2]], z[c[2]] );
			const idVec3 normal = ( v2 - v0 ).Cross( v1 - v0 );
			const float before = normal * ( start - v0 );
			const float after = normal * ( end - v0 );
			const float margin = 1e-3f * ( idMath::Fabs( before ) + idMath::Fabs( after ) );
			if ( before < after - margin || before < -margin || after > margin || before > ( hit.fraction + 1e-3f ) * ( before - after ) + margin ) {
				continue;
			}
			const int corners[3] = { 0, 1, 2 };
			idPlane plane;
			triVerts[0].xyz = v0;
			triVerts[1].xyz = v1;
			triVerts[2].xyz = v2;
			SIMDProcessor->DeriveTriPlanes( &plane, triVerts, 3, corners, 3 );
			R_TraceTriangle( hit, start, end, startDir, radiusSqr, plane, v0, v1, v2,
				tri->indexes + mesh.traceTris[t] );
		}
	}
	return true;
}
// End of Code Modification - Fast Model Traces

/*
=================
R_LocalTraceAll

If we resort the vertexes so all silverts come first, we can save some work here.
=================
*/
static localTrace_t R_LocalTraceAll( const idVec3 &start, const idVec3 &end, const float radius, const srfTriangles_t *tri ) {
	int			i, j;
	byte *		cullBits;
	idPlane		planes[4];
	localTrace_t	hit;
	idVec3		startDir;
	byte		totalOr;
	float		radiusSqr;

#ifdef TEST_TRACE
	idTimer		trace_timer;
	trace_timer.Start();
#endif

	hit.fraction = 1.0f;


	// create two planes orthogonal to each other that intersect along the trace
	startDir = end - start;
	startDir.Normalize();
	startDir.NormalVectors( planes[0].Normal(), planes[1].Normal() );
	planes[0][3] = - start * planes[0].Normal();
	planes[1][3] = - start * planes[1].Normal();

	// create front and end planes so the trace is on the positive sides of both
	planes[2] = startDir;
	planes[2][3] = - start * planes[2].Normal();
	planes[3] = -startDir;
	planes[3][3] = - end * planes[3].Normal();

	R_MD5_PoseOnCpu( tri );	// Code Modification - GPU Skinning

	// catagorize each point against the four planes
	cullBits = (byte *) _alloca16( tri->numVerts );
	SIMDProcessor->TracePointCull( cullBits, totalOr, radius, planes, tri->verts, tri->numVerts );

	// if we don't have points on both sides of both the ray planes, no intersection
	if ( ( totalOr ^ ( totalOr >> 4 ) ) & 3 ) {
		//common->Printf( "nothing crossed the trace planes\n" );
		return hit;
	}

	// if we don't have any points between front and end, no intersection
	if ( ( totalOr ^ ( totalOr >> 1 ) ) & 4 ) {
		return hit;
	}

	// scan for triangles that cross both planes
	radiusSqr = Square( radius );
	startDir = end - start;

	if ( !tri->facePlanes || !tri->facePlanesCalculated ) {
		R_DeriveFacePlanes( const_cast<srfTriangles_t *>( tri ) );
	}

	for ( i = 0, j = 0; i < tri->numIndexes; i += 3, j++ ) {
		byte		triOr;

		// get sidedness info for the triangle
		triOr  = cullBits[ tri->indexes[i+0] ];
		triOr |= cullBits[ tri->indexes[i+1] ];
		triOr |= cullBits[ tri->indexes[i+2] ];

		// if we don't have points on both sides of both the ray planes, no intersection
		if ( ( triOr ^ ( triOr >> 4 ) ) & 3 ) {
			continue;
		}

		// if we don't have any points between front and end, no intersection
		if ( ( triOr ^ ( triOr >> 1 ) ) & 4 ) {
			continue;
		}

		// Code Modification - Fast Model Traces
		R_TraceTriangle( hit, start, end, startDir, radiusSqr, tri->facePlanes[j], tri->verts[ tri->indexes[i+0] ].xyz,
			tri->verts[ tri->indexes[i+1] ].xyz, tri->verts[ tri->indexes[i+2] ].xyz, tri->indexes + i );
		// End of Code Modification - Fast Model Traces
	}


#ifdef TEST_TRACE
	trace_timer.Stop();
	common->Printf( "testVerts:%i msec:%u
", tri->numVerts, trace_timer.Milliseconds() );
#endif

	return hit;
}

// Code Modification - Fast Model Traces
localTrace_t R_LocalTrace( const idVec3 &start, const idVec3 &end, const float radius, const srfTriangles_t *tri ) {
	const int mode = r_fastModelTrace.GetInteger();
	localTrace_t hit;
	if ( mode == 0 || !tri->pose ) {
		return R_LocalTraceAll( start, end, radius, tri );
	}
	const double startTime = mode == 2 ? Sys_MillisecondsPrecise() : 0.0;
	if ( !R_LocalTracePosed( hit, start, end, radius, tri ) ) {
		return R_LocalTraceAll( start, end, radius, tri );
	}
	if ( mode == 2 ) {
		static int count, hits, different;
		static double fastMs, allMs;
		const double middle = Sys_MillisecondsPrecise();
		const localTrace_t all = R_LocalTraceAll( start, end, radius, tri );
		fastMs += middle - startTime;
		allMs += Sys_MillisecondsPrecise() - middle;
		hits += all.fraction < 1.0f;
		if ( idMath::Fabs( all.fraction - hit.fraction ) > 1e-4f || ( all.fraction < 1.0f && all.indexes[0] != hit.indexes[0] ) ) {
			different++;
			common->Printf( "r_fastModelTrace: fraction %f instead of %f, triangle at %d instead of %d\n", hit.fraction, all.fraction,
				hit.fraction < 1.0f ? hit.indexes[0] : -1, all.fraction < 1.0f ? all.indexes[0] : -1 );
		}
		if ( ++count % 100 == 0 ) {
			common->Printf( "r_fastModelTrace: %d traces, %d hits, %d different, %.3f ms each instead of %.3f ms, radius %.1f\n", count, hits, different,
				fastMs / count, allMs / count, radius );
		}
	}
	return hit;
}
// End of Code Modification - Fast Model Traces
