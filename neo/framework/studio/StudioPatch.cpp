/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Studio stage 3: patch (bezier mesh) tools. Doom 3 patches are grids of quadratic bezier
// sections: odd width and height, every second control point an "on curve" point.
// Shapes, texture mapping, caps, thickening and adding/removing sections, all on plain
// control point grids so the UI and undo treat them like any other entity data.

#include "framework/studio/StudioLocal.h"

#include "idlib/geometry/Surface_Patch.h"

static idDrawVert &CP( studioPatch_t &p, int row, int col ) {
	return p.verts[ row * p.width + col ];
}

static const idDrawVert &CP( const studioPatch_t &p, int row, int col ) {
	return p.verts[ row * p.width + col ];
}

/*
====================
InitPatch
====================
*/
static void InitPatch( studioPatch_t &p, int width, int height, const char *material ) {
	p.material = material;
	p.width = width;
	p.height = height;
	p.explicitSubdivisions = false;
	p.horzSubdivisions = 0;
	p.vertSubdivisions = 0;
	p.epairs.Clear();
	p.verts.SetNum( width * height );
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		p.verts[i].Clear();
	}
}

/*
====================
FrontAgreement

	How well the side the renderer draws agrees with a wanted direction: the sum over the
	tessellated triangles of (front normal . wanted). The renderer's front normal of a
	triangle a, b, c is ( c - a ) x ( b - a ), the same order brush faces are built in.
	wanted() gives the direction the visible side should face at a point.
====================
*/
typedef idVec3 ( *studioWantedDir_t )( const idVec3 &p, const void *ctx );

/*
====================
FrontAgreement
====================
*/
static float FrontAgreement( const studioPatch_t &p, studioWantedDir_t wanted, const void *ctx ) {
	idSurface_Patch s( p.width, p.height );
	s.SetSize( p.width, p.height );
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		s[i] = p.verts[i];
	}
	s.SubdivideExplicit( 2, 2, false );
	const int *idx = s.GetIndexes();
	float sum = 0.0f;
	for ( int i = 0; i + 2 < s.GetNumIndexes(); i += 3 ) {
		const idVec3 &a = s[ idx[i] ].xyz;
		const idVec3 &b = s[ idx[i + 1] ].xyz;
		const idVec3 &c = s[ idx[i + 2] ].xyz;
		const idVec3 n = ( c - a ).Cross( b - a );
		sum += n * wanted( ( a + b + c ) * ( 1.0f / 3.0f ), ctx );
	}
	return sum;
}

/*
====================
OrientPatch
====================
*/
static void OrientPatch( studioPatch_t &p, studioWantedDir_t wanted, const void *ctx ) {
	if ( FrontAgreement( p, wanted, ctx ) < 0.0f ) {
		Studio_PatchInvert( p );
	}
}

struct studioShapeCtx_t {
	idBounds	bounds;
	int			ua;
};

/*
====================
WantedRadial
====================
*/
static idVec3 WantedRadial( const idVec3 &p, const void *ctx ) {
	const studioShapeCtx_t *c = static_cast<const studioShapeCtx_t *>( ctx );
	idVec3 d = p - c->bounds.GetCenter();
	d[ c->ua ] = 0.0f;
	return d;
}

/*
====================
WantedUp
====================
*/
static idVec3 WantedUp( const idVec3 &p, const void *ctx ) {
	const studioShapeCtx_t *c = static_cast<const studioShapeCtx_t *>( ctx );
	idVec3 d( 0, 0, 0 );
	d[ c->ua ] = 1.0f;
	return d;
}

/*
====================
WantedInward
====================
*/
static idVec3 WantedInward( const idVec3 &p, const void *ctx ) {
	const studioShapeCtx_t *c = static_cast<const studioShapeCtx_t *>( ctx );
	return c->bounds.GetCenter() - p;
}

/*
====================
Studio_MakePatch

	A patch shape fitted into bounds (world or entity space, whatever the bounds are in).
	upAxis is what a cylinder stands along and what a plane faces; planeSize is the number of
	control points per side of a plane patch (odd, 3 or more). The visible side faces out of
	cylinders and cones, up for planes, and into the bounds for bevels and end caps (they
	round off the corner or ceiling of a room). Natural texture mapping, 128 units per repeat.
====================
*/
bool Studio_MakePatch( studioPatchShape_t shape, const idBounds &bounds, int upAxis, int planeSize, const char *material, studioPatch_t &out ) {
	const int ua = upAxis;
	const int a0 = ( ua + 1 ) % 3;
	const int a1 = ( ua + 2 ) % 3;
	const idVec3 c = bounds.GetCenter();
	const idVec3 h = ( bounds[1] - bounds[0] ) * 0.5f;
	if ( h.x < 0.05f || h.y < 0.05f || h.z < 0.05f ) {
		if ( shape != PATCH_PLANE || h[a0] < 0.05f || h[a1] < 0.05f ) {
			return false;
		}
	}
	studioShapeCtx_t ctx;
	ctx.bounds = bounds;
	ctx.ua = ua;

	switch ( shape ) {
		case PATCH_PLANE: {
			const int n = Max( 3, planeSize | 1 );
			InitPatch( out, n, n, material );
			for ( int row = 0; row < n; row++ ) {
				for ( int col = 0; col < n; col++ ) {
					idVec3 p;
					p[a0] = bounds[0][a0] + ( bounds[1][a0] - bounds[0][a0] ) * col / ( n - 1 );
					p[a1] = bounds[0][a1] + ( bounds[1][a1] - bounds[0][a1] ) * row / ( n - 1 );
					p[ua] = c[ua];
					CP( out, row, col ).xyz = p;
				}
			}
			Studio_PatchNaturalTexture( out, 128.0f );
			OrientPatch( out, WantedUp, &ctx );
			return true;
		}
		case PATCH_CYLINDER:
		case PATCH_CONE: {
			// a circle from four quadratic sections: on-curve points on the circle, control
			// points on the corners of the square around it (the classic editor's cylinder)
			InitPatch( out, 9, 3, material );
			for ( int row = 0; row < 3; row++ ) {
				const float scale = ( shape == PATCH_CONE ) ? 1.0f - row * 0.5f : 1.0f;
				for ( int col = 0; col < 9; col++ ) {
					const float a = idMath::PI * 0.25f * col;
					const float r = ( col & 1 ) ? idMath::SQRT_TWO : 1.0f;
					idVec3 p;
					p[a0] = c[a0] + idMath::Cos( a ) * r * h[a0] * scale;
					p[a1] = c[a1] + idMath::Sin( a ) * r * h[a1] * scale;
					p[ua] = bounds[0][ua] + ( bounds[1][ua] - bounds[0][ua] ) * row * 0.5f;
					CP( out, row, col ).xyz = p;
				}
			}
			Studio_PatchNaturalTexture( out, 128.0f );
			OrientPatch( out, WantedRadial, &ctx );
			return true;
		}
		case PATCH_BEVEL: {
			InitPatch( out, 3, 3, material );
			for ( int row = 0; row < 3; row++ ) {
				const float z = bounds[0][ua] + ( bounds[1][ua] - bounds[0][ua] ) * row * 0.5f;
				idVec3 p0, p1, p2;
				p0[a0] = bounds[1][a0]; p0[a1] = bounds[0][a1]; p0[ua] = z;
				p1[a0] = bounds[1][a0]; p1[a1] = bounds[1][a1]; p1[ua] = z;
				p2[a0] = bounds[0][a0]; p2[a1] = bounds[1][a1]; p2[ua] = z;
				CP( out, row, 0 ).xyz = p0;
				CP( out, row, 1 ).xyz = p1;
				CP( out, row, 2 ).xyz = p2;
			}
			Studio_PatchNaturalTexture( out, 128.0f );
			OrientPatch( out, WantedInward, &ctx );
			return true;
		}
		case PATCH_ENDCAP: {
			// an arch across a0, rising along ua, running along a1
			InitPatch( out, 5, 3, material );
			for ( int row = 0; row < 3; row++ ) {
				const float y = bounds[0][a1] + ( bounds[1][a1] - bounds[0][a1] ) * row * 0.5f;
				const float xs[5] = { bounds[0][a0], bounds[0][a0], c[a0], bounds[1][a0], bounds[1][a0] };
				const float zs[5] = { bounds[0][ua], bounds[1][ua], bounds[1][ua], bounds[1][ua], bounds[0][ua] };
				for ( int col = 0; col < 5; col++ ) {
					idVec3 p;
					p[a0] = xs[col];
					p[a1] = y;
					p[ua] = zs[col];
					CP( out, row, col ).xyz = p;
				}
			}
			Studio_PatchNaturalTexture( out, 128.0f );
			OrientPatch( out, WantedInward, &ctx );
			return true;
		}
		default:
			return false;
	}
}

/*
====================
Studio_PatchNaturalTexture

	Texture repeats every unitsPerRepeat world units along the surface: s follows the
	distance along the middle row, t the distance along the middle column.
====================
*/
void Studio_PatchNaturalTexture( studioPatch_t &p, float unitsPerRepeat ) {
	if ( unitsPerRepeat <= 0.0f ) {
		unitsPerRepeat = 128.0f;
	}
	const int midRow = p.height / 2;
	const int midCol = p.width / 2;
	idList<float> s, t;
	s.SetNum( p.width );
	t.SetNum( p.height );
	s[0] = 0.0f;
	for ( int col = 1; col < p.width; col++ ) {
		s[col] = s[col - 1] + ( CP( p, midRow, col ).xyz - CP( p, midRow, col - 1 ).xyz ).Length() / unitsPerRepeat;
	}
	t[0] = 0.0f;
	for ( int row = 1; row < p.height; row++ ) {
		t[row] = t[row - 1] + ( CP( p, row, midCol ).xyz - CP( p, row - 1, midCol ).xyz ).Length() / unitsPerRepeat;
	}
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < p.width; col++ ) {
			CP( p, row, col ).st.Set( s[col], t[row] );
		}
	}
}

/*
====================
Studio_PatchFitTexture

	The texture repeats exactly repeatS x repeatT times over the patch
====================
*/
void Studio_PatchFitTexture( studioPatch_t &p, float repeatS, float repeatT ) {
	if ( repeatS <= 0.0f ) {
		repeatS = 1.0f;
	}
	if ( repeatT <= 0.0f ) {
		repeatT = 1.0f;
	}
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < p.width; col++ ) {
			CP( p, row, col ).st.Set( repeatS * col / ( p.width - 1 ), repeatT * row / ( p.height - 1 ) );
		}
	}
}

/*
====================
Studio_PatchInvert

	Shows the other side: mirrors the columns, which reverses every triangle
====================
*/
void Studio_PatchInvert( studioPatch_t &p ) {
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < p.width / 2; col++ ) {
			idSwap( CP( p, row, col ), CP( p, row, p.width - 1 - col ) );
		}
	}
}

/*
====================
Studio_PatchCaps

	Closes the first and last rows (a cylinder's ends): each cap runs from the edge to the
	centre of the edge, a fan that tessellates into a flat disc. The caps face away from the
	patch, so they close it from the outside.
====================
*/
struct studioCapCtx_t {
	idVec3		away;
};

/*
====================
WantedAway
====================
*/
static idVec3 WantedAway( const idVec3 &p, const void *ctx ) {
	return static_cast<const studioCapCtx_t *>( ctx )->away;
}

/*
====================
Studio_PatchCaps
====================
*/
void Studio_PatchCaps( const studioPatch_t &p, idList<studioPatch_t> &caps ) {
	caps.Clear();
	idVec3 patchCenter( 0, 0, 0 );
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		patchCenter += p.verts[i].xyz;
	}
	patchCenter /= (float)p.verts.Num();

	for ( int end = 0; end < 2; end++ ) {
		const int row = end ? p.height - 1 : 0;
		idVec3 center( 0, 0, 0 );
		// the edge's on-curve points only: control points lie outside the curve
		int count = 0;
		for ( int col = 0; col < p.width; col += 2 ) {
			center += CP( p, row, col ).xyz;
			count++;
		}
		// a closed loop repeats its first point at the end
		if ( CP( p, row, 0 ).xyz.Compare( CP( p, row, p.width - 1 ).xyz, 0.01f ) && count > 1 ) {
			center -= CP( p, row, p.width - 1 ).xyz;
			count--;
		}
		center /= (float)count;
		studioPatch_t cap;
		InitPatch( cap, p.width, 3, p.material );
		for ( int col = 0; col < p.width; col++ ) {
			const idDrawVert &e = CP( p, row, col );
			CP( cap, 0, col ) = e;
			CP( cap, 2, col ).xyz = center;
			CP( cap, 1, col ).xyz = ( e.xyz + center ) * 0.5f;
		}
		Studio_PatchNaturalTexture( cap, 128.0f );
		studioCapCtx_t ctx;
		ctx.away = center - patchCenter;
		if ( ctx.away.LengthSqr() < 1e-6f ) {
			continue;
		}
		OrientPatch( cap, WantedAway, &ctx );
		caps.Append( cap );
	}
}

/*
====================
Studio_PatchThicken

	A back copy of the patch thickness units behind its visible side, facing the other way,
	and optionally the four seams that join their edges into a closed slab.
====================
*/
struct studioSeamCtx_t {
	idVec3		center;
};

/*
====================
WantedFromCenter
====================
*/
static idVec3 WantedFromCenter( const idVec3 &p, const void *ctx ) {
	return p - static_cast<const studioSeamCtx_t *>( ctx )->center;
}

/*
====================
TessellatedFront
====================
*/
static idVec3 TessellatedFront( const studioPatch_t &p ) {
	idSurface_Patch s( p.width, p.height );
	s.SetSize( p.width, p.height );
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		s[i] = p.verts[i];
	}
	s.SubdivideExplicit( 2, 2, false );
	const int *idx = s.GetIndexes();
	idVec3 sum( 0, 0, 0 );
	for ( int i = 0; i + 2 < s.GetNumIndexes(); i += 3 ) {
		const idVec3 &a = s[ idx[i] ].xyz;
		const idVec3 &b = s[ idx[i + 1] ].xyz;
		const idVec3 &c = s[ idx[i + 2] ].xyz;
		sum += ( c - a ).Cross( b - a );
	}
	return sum;
}

/*
====================
Studio_PatchThicken
====================
*/
void Studio_PatchThicken( const studioPatch_t &p, float thickness, bool seams, idList<studioPatch_t> &out ) {
	out.Clear();
	// control point normals from the grid, signed to agree with the side the renderer draws
	idList<idVec3> normals;
	normals.SetNum( p.verts.Num() );
	idVec3 avg( 0, 0, 0 );
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < p.width; col++ ) {
			const idVec3 du = CP( p, row, Min( col + 1, p.width - 1 ) ).xyz - CP( p, row, Max( col - 1, 0 ) ).xyz;
			const idVec3 dv = CP( p, Min( row + 1, p.height - 1 ), col ).xyz - CP( p, Max( row - 1, 0 ), col ).xyz;
			idVec3 n = du.Cross( dv );
			n.Normalize();
			normals[ row * p.width + col ] = n;
			avg += n;
		}
	}
	if ( avg * TessellatedFront( p ) < 0.0f ) {
		for ( int i = 0; i < normals.Num(); i++ ) {
			normals[i] = -normals[i];
		}
	}
	studioPatch_t back = p;
	for ( int i = 0; i < back.verts.Num(); i++ ) {
		back.verts[i].xyz -= normals[i] * thickness;
	}
	Studio_PatchInvert( back );
	out.Append( back );
	if ( !seams ) {
		return;
	}

	studioSeamCtx_t ctx;
	ctx.center.Zero();
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		ctx.center += p.verts[i].xyz - normals[i] * ( thickness * 0.5f );
	}
	ctx.center /= (float)p.verts.Num();
	// the four borders: first/last row, first/last column
	for ( int edge = 0; edge < 4; edge++ ) {
		const bool alongRow = edge < 2;
		const int n = alongRow ? p.width : p.height;
		studioPatch_t seam;
		InitPatch( seam, n, 3, p.material );
		for ( int k = 0; k < n; k++ ) {
			const int row = alongRow ? ( edge == 0 ? 0 : p.height - 1 ) : k;
			const int col = alongRow ? k : ( edge == 2 ? 0 : p.width - 1 );
			const idVec3 front = CP( p, row, col ).xyz;
			const idVec3 rear = front - normals[ row * p.width + col ] * thickness;
			CP( seam, 0, k ).xyz = front;
			CP( seam, 1, k ).xyz = ( front + rear ) * 0.5f;
			CP( seam, 2, k ).xyz = rear;
		}
		Studio_PatchNaturalTexture( seam, 128.0f );
		OrientPatch( seam, WantedFromCenter, &ctx );
		out.Append( seam );
	}
}

/*
====================
Mid
====================
*/
static idDrawVert Mid( const idDrawVert &a, const idDrawVert &b ) {
	idDrawVert v;
	v.LerpAll( a, b, 0.5f );
	return v;
}

/*
====================
Transpose
====================
*/
static void Transpose( studioPatch_t &p ) {
	idList<idDrawVert> v;
	v.SetNum( p.verts.Num() );
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < p.width; col++ ) {
			v[ col * p.height + row ] = p.verts[ row * p.width + col ];
		}
	}
	p.verts = v;
	idSwap( p.width, p.height );
	idSwap( p.horzSubdivisions, p.vertSubdivisions );
}

/*
====================
Studio_PatchInsert_r / Studio_PatchRemove_r

	Insert splits the last bezier section of every row (columns) or column (rows) in half
	with de Casteljau, which adds two control points and leaves the shape exactly as it was.
	Remove does the opposite: the last two sections become one through their middle point.
====================
*/
bool Studio_PatchInsert_r( studioPatch_t &p, bool columns ) {
	if ( !columns ) {
		// work on columns of the transposed grid; transposing twice keeps the winding
		Transpose( p );
		const bool ok = Studio_PatchInsert_r( p, true );
		Transpose( p );
		return ok;
	}
	if ( p.width + 2 > 31 ) {
		return false;	// idMapPatch and the classic editor stop well below this
	}
	const int w = p.width;
	idList<idDrawVert> v;
	v.SetNum( ( w + 2 ) * p.height );
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < w - 3; col++ ) {
			v[ row * ( w + 2 ) + col ] = CP( p, row, col );
		}
		const idDrawVert &p0 = CP( p, row, w - 3 );
		const idDrawVert &p1 = CP( p, row, w - 2 );
		const idDrawVert &p2 = CP( p, row, w - 1 );
		const idDrawVert q0 = Mid( p0, p1 );
		const idDrawVert q1 = Mid( p1, p2 );
		idDrawVert *dst = &v[ row * ( w + 2 ) + w - 3 ];
		dst[0] = p0;
		dst[1] = q0;
		dst[2] = Mid( q0, q1 );
		dst[3] = q1;
		dst[4] = p2;
	}
	p.verts = v;
	p.width = w + 2;
	return true;
}

/*
====================
Studio_PatchRemove_r
====================
*/
bool Studio_PatchRemove_r( studioPatch_t &p, bool columns ) {
	if ( !columns ) {
		Transpose( p );
		const bool ok = Studio_PatchRemove_r( p, true );
		Transpose( p );
		return ok;
	}
	if ( p.width < 5 ) {
		return false;
	}
	const int w = p.width;
	idList<idDrawVert> v;
	v.SetNum( ( w - 2 ) * p.height );
	for ( int row = 0; row < p.height; row++ ) {
		for ( int col = 0; col < w - 5; col++ ) {
			v[ row * ( w - 2 ) + col ] = CP( p, row, col );
		}
		const idDrawVert &p0 = CP( p, row, w - 5 );
		const idDrawVert &mid = CP( p, row, w - 3 );
		const idDrawVert &p4 = CP( p, row, w - 1 );
		// the control point that makes the single section pass through the old middle point
		idDrawVert ctrl;
		ctrl.LerpAll( Mid( p0, p4 ), mid, 2.0f );
		idDrawVert *dst = &v[ row * ( w - 2 ) + w - 5 ];
		dst[0] = p0;
		dst[1] = ctrl;
		dst[2] = p4;
	}
	p.verts = v;
	p.width = w - 2;
	return true;
}

