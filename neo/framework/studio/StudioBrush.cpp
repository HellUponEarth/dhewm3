/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Studio stage 2: brush geometry tools (convex hull rebuild for vertex/edge/face edits, clipping,
// CSG subtract/hollow/merge, primitive shapes) and brush face texture alignment.
// Everything here works on one convex brush in its entity's space and knows nothing about the UI.

#include "framework/studio/StudioLocal.h"

#include "framework/Common.h"

static const float STUDIO_POINT_EPSILON = 0.01f;		// points closer than this are the same vertex
static const float STUDIO_PLANE_EPSILON = 0.02f;		// points closer than this to a plane are on it

/*
===============================================================================

	Validity and cleanup

===============================================================================
*/

/*
====================
Studio_BrushIsValid
====================
*/
bool Studio_BrushIsValid( const idStudioBrush &b ) {
	if ( b.sides.Num() < 4 || b.windings.Num() != b.sides.Num() || b.bounds.IsCleared() ) {
		return false;
	}
	int faces = 0;
	for ( int i = 0; i < b.windings.Num(); i++ ) {
		if ( b.windings[i].GetNumPoints() >= 3 ) {
			faces++;
		}
	}
	const idVec3 size = b.bounds[1] - b.bounds[0];
	return faces >= 4 && size.x > 0.05f && size.y > 0.05f && size.z > 0.05f;
}

/*
====================
Studio_CleanBrush

	Drops sides that ended up with no face (their plane doesn't touch the volume), the
	way the classic editor tidies a brush after clipping, so the saved brush stays minimal.
====================
*/
void Studio_CleanBrush( idStudioBrush &b ) {
	b.BuildWindings();
	for ( int i = b.sides.Num() - 1; i >= 0; i-- ) {
		if ( b.windings[i].GetNumPoints() < 3 ) {
			b.sides.RemoveIndex( i );
		}
	}
	b.BuildWindings();
}

/*
====================
Studio_BrushPoints
====================
*/
void Studio_BrushPoints( const idStudioBrush &b, idList<idVec3> &pts ) {
	pts.Clear();
	for ( int i = 0; i < b.windings.Num(); i++ ) {
		const idWinding &w = b.windings[i];
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const idVec3 p = w[k].ToVec3();
			bool found = false;
			for ( int j = 0; j < pts.Num() && !found; j++ ) {
				found = pts[j].Compare( p, STUDIO_POINT_EPSILON );
			}
			if ( !found ) {
				pts.Append( p );
			}
		}
	}
}

/*
===============================================================================

	Texture matrices

	A Doom 3 brush face maps a point to texture space with
		s = texMat[0] . ( x, y, 1 ),  t = texMat[1] . ( x, y, 1 )
	where x, y are the point's coordinates on the face's default texture axes
	(idMapBrushSide::GetTextureVectors) and s, t are in texture repeats.
	The editor shows that as size (world units per repeat), rotation and offset.

===============================================================================
*/

/*
====================
Studio_DefaultTexMat
====================
*/
void Studio_DefaultTexMat( idVec3 texMat[2], float size ) {
	texMat[0].Set( 1.0f / size, 0.0f, 0.0f );
	texMat[1].Set( 0.0f, 1.0f / size, 0.0f );
}

/*
====================
FaceTextureAxes

	The face's default texture axes (the x, y above) in the brush's space
====================
*/
static void FaceTextureAxes( const idPlane &plane, idVec3 &texX, idVec3 &texY ) {
	idMapBrushSide tmp;
	idVec3 ident[2];
	ident[0].Set( 1.0f, 0.0f, 0.0f );
	ident[1].Set( 0.0f, 1.0f, 0.0f );
	tmp.SetPlane( plane );
	tmp.SetTextureMatrix( ident );
	idVec4 v[2];
	tmp.GetTextureVectors( v );
	texX = v[0].ToVec3();
	texY = v[1].ToVec3();
}

/*
====================
Studio_TexMatToParams
====================
*/
void Studio_TexMatToParams( const idVec3 texMat[2], studioTexParams_t &p ) {
	const float lenS = idMath::Sqrt( texMat[0].x * texMat[0].x + texMat[0].y * texMat[0].y );
	const float lenT = idMath::Sqrt( texMat[1].x * texMat[1].x + texMat[1].y * texMat[1].y );
	p.sizeS = lenS > 1e-8f ? 1.0f / lenS : 128.0f;
	p.sizeT = lenT > 1e-8f ? 1.0f / lenT : 128.0f;
	p.rotation = RAD2DEG( idMath::ATan( texMat[0].y, texMat[0].x ) );
	// a mirrored T row shows as a negative size
	const float det = texMat[0].x * texMat[1].y - texMat[0].y * texMat[1].x;
	if ( det < 0.0f ) {
		p.sizeT = -p.sizeT;
	}
	p.offsetS = texMat[0].z;
	p.offsetT = texMat[1].z;
}

/*
====================
Studio_ParamsToTexMat
====================
*/
void Studio_ParamsToTexMat( const studioTexParams_t &p, idVec3 texMat[2] ) {
	float s, c;
	idMath::SinCos( DEG2RAD( p.rotation ), s, c );
	const float sizeS = idMath::Fabs( p.sizeS ) > 1e-4f ? p.sizeS : 1e-4f;
	const float sizeT = idMath::Fabs( p.sizeT ) > 1e-4f ? p.sizeT : 1e-4f;
	texMat[0].Set( c / sizeS, s / sizeS, p.offsetS );
	texMat[1].Set( -s / sizeT, c / sizeT, p.offsetT );
}

/*
====================
Studio_FitTexture

	Scales and shifts the face's texture so it repeats exactly repeatS x repeatT times across
	the face, keeping its rotation. origin is the entity origin (textures use world positions).
====================
*/
void Studio_FitTexture( idStudioBrush &b, int side, float repeatS, float repeatT, const idVec3 &origin ) {
	if ( side < 0 || side >= b.sides.Num() || b.windings[side].GetNumPoints() < 3 ) {
		return;
	}
	studioBrushSide_t &s = b.sides[side];
	studioTexParams_t p;
	Studio_TexMatToParams( s.texMat, p );
	idVec3 texX, texY;
	FaceTextureAxes( s.plane, texX, texY );
	float sn, cs;
	idMath::SinCos( DEG2RAD( p.rotation ), sn, cs );
	float minU = idMath::INFINITY, maxU = -idMath::INFINITY, minV = idMath::INFINITY, maxV = -idMath::INFINITY;
	const idWinding &w = b.windings[side];
	for ( int k = 0; k < w.GetNumPoints(); k++ ) {
		const idVec3 world = w[k].ToVec3() + origin;
		const float x = world * texX;
		const float y = world * texY;
		const float u = cs * x + sn * y;
		const float v = -sn * x + cs * y;
		minU = Min( minU, u ); maxU = Max( maxU, u );
		minV = Min( minV, v ); maxV = Max( maxV, v );
	}
	if ( repeatS <= 0.0f ) {
		repeatS = 1.0f;
	}
	if ( repeatT <= 0.0f ) {
		repeatT = 1.0f;
	}
	p.sizeS = Max( maxU - minU, 0.01f ) / repeatS;
	p.sizeT = Max( maxV - minV, 0.01f ) / repeatT;
	p.offsetS = -minU / p.sizeS;
	p.offsetT = -minV / p.sizeT;
	Studio_ParamsToTexMat( p, s.texMat );
}

/*
====================
CopyTextureFrom

	Keeps a face's texture where it was when its plane changed slightly (vertex edits, clipping caps)
====================
*/
static void CopyTextureFrom( studioBrushSide_t &dst, const idStudioBrush *source, const char *fallbackMaterial ) {
	int best = -1;
	float bestDot = -2.0f;
	if ( source ) {
		for ( int i = 0; i < source->sides.Num(); i++ ) {
			const float d = source->sides[i].plane.Normal() * dst.plane.Normal();
			if ( d > bestDot ) {
				bestDot = d;
				best = i;
			}
		}
	}
	if ( best >= 0 && bestDot > 0.5f ) {
		dst.material = source->sides[best].material;
		dst.texMat[0] = source->sides[best].texMat[0];
		dst.texMat[1] = source->sides[best].texMat[1];
	} else {
		dst.material = ( best >= 0 && !fallbackMaterial ) ? source->sides[best].material.c_str() : ( fallbackMaterial ? fallbackMaterial : "_default" );
		Studio_DefaultTexMat( dst.texMat, 128.0f );
	}
}

/*
===============================================================================

	Convex hull: the brush that is exactly the hull of some points. Used for vertex, edge
	and face moves (move the points, rebuild the hull), merges and primitive shapes.

===============================================================================
*/

/*
====================
Studio_BrushFromPoints
====================
*/
bool Studio_BrushFromPoints( const idList<idVec3> &input, const idStudioBrush *texSource, const char *material, idStudioBrush &out ) {
	idList<idVec3> pts;
	for ( int i = 0; i < input.Num(); i++ ) {
		bool found = false;
		for ( int j = 0; j < pts.Num() && !found; j++ ) {
			found = pts[j].Compare( input[i], STUDIO_POINT_EPSILON );
		}
		if ( !found ) {
			pts.Append( input[i] );
		}
	}
	if ( pts.Num() < 4 || pts.Num() > 256 ) {
		return false;
	}

	idList<idPlane> planes;
	for ( int i = 0; i < pts.Num(); i++ ) {
		for ( int j = i + 1; j < pts.Num(); j++ ) {
			for ( int k = j + 1; k < pts.Num(); k++ ) {
				idVec3 n = ( pts[j] - pts[i] ).Cross( pts[k] - pts[i] );
				if ( n.Normalize() < 1e-6f ) {
					continue;
				}
				const float d = n * pts[i];
				int front = 0, back = 0;
				for ( int m = 0; m < pts.Num() && !( front && back ); m++ ) {
					const float s = n * pts[m] - d;
					if ( s > STUDIO_PLANE_EPSILON ) {
						front++;
					} else if ( s < -STUDIO_PLANE_EPSILON ) {
						back++;
					}
				}
				if ( front && back ) {
					continue;	// not a hull face
				}
				if ( !front && !back ) {
					return false;	// all points on one plane: no volume
				}
				// outward normal: away from the points
				idPlane p = front ? idPlane( -n, -d ) : idPlane( n, d );
				bool dup = false;
				for ( int q = 0; q < planes.Num() && !dup; q++ ) {
					dup = planes[q].Normal() * p.Normal() > 0.9999f && idMath::Fabs( planes[q].Dist() - p.Dist() ) < STUDIO_PLANE_EPSILON;
				}
				if ( !dup ) {
					planes.Append( p );
				}
			}
		}
	}
	if ( planes.Num() < 4 ) {
		return false;
	}

	out.sides.Clear();
	out.epairs.Clear();
	if ( texSource ) {
		out.epairs = texSource->epairs;
	}
	for ( int i = 0; i < planes.Num(); i++ ) {
		studioBrushSide_t &s = out.sides.Alloc();
		s.plane = planes[i];
		CopyTextureFrom( s, texSource, texSource ? NULL : material );
		if ( !texSource && material ) {
			s.material = material;
		}
	}
	Studio_CleanBrush( out );
	return Studio_BrushIsValid( out );
}

/*
===============================================================================

	Clipping and CSG

===============================================================================
*/

/*
====================
Studio_ClipBrush

	Keeps the part of the brush in front of the plane (keepFront) or behind it. The new face
	gets capMaterial, or the material of the brush face most like it when capMaterial is NULL.
	Returns false when nothing is left.
====================
*/
bool Studio_ClipBrush( const idStudioBrush &in, const idPlane &plane, bool keepFront, const char *capMaterial, idStudioBrush &out ) {
	out = in;
	studioBrushSide_t cap;
	// brush planes face outward: keeping the front means the new face looks back along the plane
	cap.plane = keepFront ? -plane : plane;
	CopyTextureFrom( cap, &in, NULL );
	if ( capMaterial && capMaterial[0] ) {
		cap.material = capMaterial;
	}
	out.sides.Append( cap );
	Studio_CleanBrush( out );
	return Studio_BrushIsValid( out );
}

/*
====================
Studio_BrushCrossesPlane

	True when the brush has volume on both sides of the plane
====================
*/
bool Studio_BrushCrossesPlane( const idStudioBrush &b, const idPlane &plane ) {
	bool front = false, back = false;
	for ( int i = 0; i < b.windings.Num(); i++ ) {
		const idWinding &w = b.windings[i];
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const float d = plane.Distance( w[k].ToVec3() );
			if ( d > STUDIO_PLANE_EPSILON ) {
				front = true;
			} else if ( d < -STUDIO_PLANE_EPSILON ) {
				back = true;
			}
		}
	}
	return front && back;
}

/*
====================
Studio_SubtractBrush

	Classic carve: peel off the parts of target outside each plane of the cutter; what is
	left at the end is inside the cutter and goes away. Returns false (and no fragments) when
	the brushes don't overlap, so the target is left alone.
====================
*/
bool Studio_SubtractBrush( const idStudioBrush &target, const idStudioBrush &cutter, idList<idStudioBrush> &fragments ) {
	fragments.Clear();
	if ( !target.bounds.IntersectsBounds( cutter.bounds ) ) {
		return false;
	}
	idStudioBrush rest = target;
	for ( int i = 0; i < cutter.sides.Num(); i++ ) {
		const idPlane &p = cutter.sides[i].plane;
		if ( !Studio_BrushCrossesPlane( rest, p ) ) {
			// entirely outside this plane: no overlap at all; entirely inside: nothing to peel
			bool outside = true;
			for ( int s = 0; s < rest.windings.Num() && outside; s++ ) {
				for ( int k = 0; k < rest.windings[s].GetNumPoints() && outside; k++ ) {
					outside = p.Distance( rest.windings[s][k].ToVec3() ) > -STUDIO_PLANE_EPSILON;
				}
			}
			if ( outside ) {
				fragments.Clear();
				return false;
			}
			continue;
		}
		idStudioBrush outsidePart;
		if ( Studio_ClipBrush( rest, p, true, NULL, outsidePart ) ) {
			fragments.Append( outsidePart );
		}
		idStudioBrush insidePart;
		if ( !Studio_ClipBrush( rest, p, false, NULL, insidePart ) ) {
			fragments.Clear();
			return false;
		}
		rest = insidePart;
	}
	return true;
}

/*
====================
Studio_HollowBrush

	One wall per face, thickness units deep, like the classic editor's hollow. The walls
	overlap at the edges, which dmap handles fine.
====================
*/
void Studio_HollowBrush( const idStudioBrush &b, float thickness, idList<idStudioBrush> &walls ) {
	walls.Clear();
	for ( int i = 0; i < b.sides.Num(); i++ ) {
		if ( b.windings[i].GetNumPoints() < 3 ) {
			continue;
		}
		const idPlane &face = b.sides[i].plane;
		// keep what lies within thickness of this face: in front of the plane moved inward
		const idPlane inner( face.Normal(), face.Dist() - thickness );
		idStudioBrush wall;
		if ( Studio_ClipBrush( b, inner, true, NULL, wall ) ) {
			walls.Append( wall );
		}
	}
}

/*
===============================================================================

	Primitive shapes, fitted into bounds. upAxis is the axis the shape stands along
	(the depth axis of the grid view it was drawn in).

===============================================================================
*/

/*
====================
Studio_MakeShape
====================
*/
bool Studio_MakeShape( studioShape_t shape, const idBounds &bounds, int upAxis, int numSides, const char *material, idStudioBrush &out ) {
	const int ua = upAxis;
	const int a0 = ( ua + 1 ) % 3;
	const int a1 = ( ua + 2 ) % 3;
	const idVec3 c = bounds.GetCenter();
	const idVec3 h = ( bounds[1] - bounds[0] ) * 0.5f;
	idList<idVec3> pts;

	// a point on the base or top ring, angle in radians, level 0 = bottom, 1 = top
	#define STUDIO_RING( angle, level, scale ) { idVec3 ringPoint; ringPoint[a0] = c[a0] + idMath::Cos( angle ) * h[a0] * ( scale ); \
		ringPoint[a1] = c[a1] + idMath::Sin( angle ) * h[a1] * ( scale ); ringPoint[ua] = bounds[ level ][ua]; pts.Append( ringPoint ); }

	switch ( shape ) {
		case SHAPE_BOX: {
			for ( int i = 0; i < 8; i++ ) {
				pts.Append( idVec3( bounds[ i & 1 ].x, bounds[ ( i >> 1 ) & 1 ].y, bounds[ ( i >> 2 ) & 1 ].z ) );
			}
			break;
		}
		case SHAPE_CYLINDER:
		case SHAPE_CONE: {
			numSides = idMath::ClampInt( 3, 64, numSides );
			// rotate by half a step so a 4 or 8 sided cylinder has flat sides along the axes
			const float offset = idMath::PI / numSides;
			// scale the ring so its flat sides (not its corners) touch the bounds
			const float scale = 1.0f / idMath::Cos( idMath::PI / numSides );
			for ( int i = 0; i < numSides; i++ ) {
				const float a = offset + idMath::TWO_PI * i / numSides;
				STUDIO_RING( a, 0, scale );
				if ( shape == SHAPE_CYLINDER ) {
					STUDIO_RING( a, 1, scale );
				}
			}
			if ( shape == SHAPE_CONE ) {
				idVec3 tip = c;
				tip[ua] = bounds[1][ua];
				pts.Append( tip );
			}
			break;
		}
		case SHAPE_PYRAMID: {
			for ( int i = 0; i < 4; i++ ) {
				idVec3 p;
				p[a0] = bounds[ i & 1 ][a0];
				p[a1] = bounds[ ( i >> 1 ) & 1 ][a1];
				p[ua] = bounds[0][ua];
				pts.Append( p );
			}
			idVec3 tip = c;
			tip[ua] = bounds[1][ua];
			pts.Append( tip );
			break;
		}
		case SHAPE_WEDGE: {
			// a ramp: full height on the +a0 side, down to nothing on the -a0 side
			for ( int i = 0; i < 4; i++ ) {
				idVec3 p;
				p[a0] = bounds[ i & 1 ][a0];
				p[a1] = bounds[ ( i >> 1 ) & 1 ][a1];
				p[ua] = bounds[0][ua];
				pts.Append( p );
			}
			for ( int i = 0; i < 2; i++ ) {
				idVec3 p;
				p[a0] = bounds[1][a0];
				p[a1] = bounds[i][a1];
				p[ua] = bounds[1][ua];
				pts.Append( p );
			}
			break;
		}
		case SHAPE_SPHERE: {
			numSides = idMath::ClampInt( 4, 24, numSides );
			const int rings = Max( 2, numSides / 2 );
			for ( int r = 0; r <= rings; r++ ) {
				const float phi = idMath::PI * r / rings - idMath::HALF_PI;
				for ( int i = 0; i < numSides; i++ ) {
					const float th = idMath::TWO_PI * i / numSides;
					idVec3 p;
					p[a0] = c[a0] + idMath::Cos( th ) * idMath::Cos( phi ) * h[a0];
					p[a1] = c[a1] + idMath::Sin( th ) * idMath::Cos( phi ) * h[a1];
					p[ua] = c[ua] + idMath::Sin( phi ) * h[ua];
					pts.Append( p );
					if ( r == 0 || r == rings ) {
						break;	// the poles are single points
					}
				}
			}
			break;
		}
	}
	#undef STUDIO_RING

	if ( !Studio_BrushFromPoints( pts, NULL, material, out ) ) {
		return false;
	}
	for ( int i = 0; i < out.sides.Num(); i++ ) {
		out.sides[i].material = material;
		Studio_DefaultTexMat( out.sides[i].texMat, 128.0f );
	}
	return true;
}

/*
===============================================================================

	Vertex / edge / face moves

===============================================================================
*/

/*
====================
Studio_MoveBrushPoints

	Moves every brush vertex that matches one of the given points by delta and rebuilds the
	brush as the hull of the result, keeping each face's texture from the most similar old
	face. Fails (leaving out untouched) if the result has no volume.
====================
*/
bool Studio_MoveBrushPoints( const idStudioBrush &in, const idList<idVec3> &points, const idVec3 &delta, idStudioBrush &out ) {
	idList<idVec3> pts;
	Studio_BrushPoints( in, pts );
	bool moved = false;
	for ( int i = 0; i < pts.Num(); i++ ) {
		for ( int j = 0; j < points.Num(); j++ ) {
			if ( pts[i].Compare( points[j], 0.05f ) ) {
				pts[i] += delta;
				moved = true;
				break;
			}
		}
	}
	if ( !moved ) {
		out = in;
		return true;
	}
	return Studio_BrushFromPoints( pts, &in, NULL, out );
}

