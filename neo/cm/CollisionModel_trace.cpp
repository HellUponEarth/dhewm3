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

	Walks the tree of a model with the volume of a trace and hands each node's polygons and brushes to the tests.

===============================================================================
*/

/*
===============================================================================

	Trace model vs. polygonal model collision detection.

===============================================================================
*/

#include "sys/platform.h"

#include "cm/CollisionModel_local.h"

/*
===============================================================================

Trace through the spatial subdivision

===============================================================================
*/

// Code Modification - Wide Collision
/*
================
idCollisionModelManagerLocal::SetupWideTrace

  Prepares the test that throws out eight polygons or brushes at a time. It repeats the first tests of
  TranslateTrmThroughPolygon, RotateTrmThroughPolygon, TestTrmInPolygon and TestTrmVertsInBrush with some slack, and
  whatever passes still goes through those, so the result of a trace never depends on it.

  Call this right before TraceThroughModel, when the trace is set up.
================
*/
void idCollisionModelManagerLocal::SetupWideTrace( cm_traceWork_t *tw ) {
	int i;
	float size, slack;

	tw->wide = idSIMDSoA::GetLevel() > idSIMDSoA::LEVEL_SCALAR;
	if ( !tw->wide || !tw->model->refGroups ) {
		return;
	}

	// the largest numbers in the plane distances below, floats are good for about 1e-7 of that
	size = 0.0f;
	for ( i = 0; i < 3; i++ ) {
		size += Max( idMath::Fabs( tw->model->bounds[0][i] ), idMath::Fabs( tw->model->bounds[1][i] ) );
		size += Max( idMath::Fabs( tw->bounds[0][i] ), idMath::Fabs( tw->bounds[1][i] ) );
	}
	slack = size * 1e-5f;

	boxGroupQuery_t &q = tw->groupQuery;
	memset( &q, 0, sizeof( q ) );
	q.contents = tw->contents;
	q.sideSlack = idMath::INFINITY;

	if ( !tw->positionTest ) {
		for ( i = 0; i < 4; i++ ) {
			q.slab[0][i] = tw->heartPlane1[i];
		}
		q.slabDist[0] = tw->maxDistFromHeartPlane1 + slack;
	}
	if ( !tw->positionTest && !tw->rotation ) {
		for ( i = 0; i < 4; i++ ) {
			q.slab[1][i] = tw->heartPlane2[i];
		}
		q.slabDist[1] = tw->maxDistFromHeartPlane2 + slack;
		for ( i = 0; i < 3; i++ ) {
			q.dir[i] = tw->dir[i];
			q.dirSlack += idMath::Fabs( tw->dir[i] ) * 1e-5f;
		}
	} else if ( !tw->model->isConvex ) {
		// the bounds have to cross the polygon plane. A convex model needs id's test, which ends the trace in front of one
		for ( i = 0; i < 3; i++ ) {
			q.center[i] = ( tw->bounds[0][i] + tw->bounds[1][i] ) * 0.5f;
			q.extents[i] = tw->bounds[1][i] - q.center[i];
		}
		q.sideSlack = slack;
	}
}

/*
================
CM_CullGroups

  A polygon in several nodes is thrown out in each of them without setting its checkcount. That gives the same
  result: the bounds of a trace only get smaller on the way, all else stays, so it would not pass later on either.
  (Rounding may move them out by a hair when they shrink. What passes only because of that is still about
  CM_BOX_EPSILON away from the movement, too far to be hit.)
================
*/
static ID_INLINE int CM_CullGroups( cm_traceWork_t *tw, const cm_refGroups_t *groups, int first, byte passed[CM_GROUPS_PER_CULL] ) {
	int i, num;

	for ( i = 0; i < 3; i++ ) {
		tw->groupQuery.mins[i] = tw->bounds[0][i];
		tw->groupQuery.maxs[i] = tw->bounds[1][i];
	}
	num = Min( groups->numGroups - first, CM_GROUPS_PER_CULL );
	idSIMDSoA::CullBoxGroups( tw->groupQuery, groups->boxes + first, num, passed );
	return num;
}

/*
================
idCollisionModelManagerLocal::TraceTrmThroughPolygonGroups

  returns true if the trace is done
================
*/
bool idCollisionModelManagerLocal::TraceTrmThroughPolygonGroups( cm_traceWork_t *tw, const cm_refGroups_t *groups ) {
	int first, num, i, bits;
	byte passed[CM_GROUPS_PER_CULL];
	bool done;

	for ( first = 0; first < groups->numGroups; first += num ) {
		num = CM_CullGroups( tw, groups, first, passed );
		for ( i = 0; i < num; i++ ) {
			cm_polygon_t **p = (cm_polygon_t **)groups->items + ( first + i ) * SOA_BOX_GROUP;
			for ( bits = passed[i]; bits; bits >>= 1, p++ ) {
				if ( !( bits & 1 ) ) {
					continue;
				}
				if ( tw->positionTest ) {
					done = TestTrmInPolygon( tw, *p );
				} else if ( tw->rotation ) {
					done = RotateTrmThroughPolygon( tw, *p );
				} else {
					done = TranslateTrmThroughPolygon( tw, *p );
				}
				if ( done ) {
					return true;
				}
			}
		}
	}
	return false;
}

/*
================
idCollisionModelManagerLocal::TestTrmVertsInBrushGroups

  returns true if any of the trm vertices is inside a brush
================
*/
bool idCollisionModelManagerLocal::TestTrmVertsInBrushGroups( cm_traceWork_t *tw, const cm_refGroups_t *groups ) {
	int first, num, i, bits;
	byte passed[CM_GROUPS_PER_CULL];

	for ( first = 0; first < groups->numGroups; first += num ) {
		num = CM_CullGroups( tw, groups, first, passed );
		for ( i = 0; i < num; i++ ) {
			cm_brush_t **b = (cm_brush_t **)groups->items + ( first + i ) * SOA_BOX_GROUP;
			for ( bits = passed[i]; bits; bits >>= 1, b++ ) {
				if ( ( bits & 1 ) && TestTrmVertsInBrush( tw, *b ) ) {
					return true;
				}
			}
		}
	}
	return false;
}
// End of Code Modification - Wide Collision

/*
================
idCollisionModelManagerLocal::TraceTrmThroughNode
================
*/
void idCollisionModelManagerLocal::TraceTrmThroughNode( cm_traceWork_t *tw, cm_node_t *node ) {
	cm_polygonRef_t *pref;
	cm_brushRef_t *bref;

	// Code Modification - Wide Collision
	const cm_refGroups_t *polygonGroups = tw->wide ? node->polygonGroups : NULL;
	const cm_refGroups_t *brushGroups = tw->wide ? node->brushGroups : NULL;
	// End of Code Modification - Wide Collision

	// position test
	if ( tw->positionTest ) {
		// if already stuck in solid
		if ( tw->trace.fraction == 0.0f ) {
			return;
		}
		// test if any of the trm vertices is inside a brush
		// Code Modification - Wide Collision
		if ( brushGroups ) {
			if ( TestTrmVertsInBrushGroups( tw, brushGroups ) ) {
				return;
			}
		}
		// End of Code Modification - Wide Collision
		else for ( bref = node->brushes; bref; bref = bref->next ) {
			if ( idCollisionModelManagerLocal::TestTrmVertsInBrush( tw, bref->b ) ) {
				return;
			}
		}
		// if just testing a point we're done
		if ( tw->pointTrace ) {
			return;
		}
		// Code Modification - Wide Collision
		if ( polygonGroups ) {
			TraceTrmThroughPolygonGroups( tw, polygonGroups );
			return;
		}
		// End of Code Modification - Wide Collision
		// test if the trm is stuck in any polygons
		for ( pref = node->polygons; pref; pref = pref->next ) {
			if ( idCollisionModelManagerLocal::TestTrmInPolygon( tw, pref->p ) ) {
				return;
			}
		}
	}
	// Code Modification - Wide Collision
	else if ( polygonGroups ) {
		TraceTrmThroughPolygonGroups( tw, polygonGroups );
	}
	// End of Code Modification - Wide Collision
	else if ( tw->rotation ) {
		// rotate through all polygons in this leaf
		for ( pref = node->polygons; pref; pref = pref->next ) {
			if ( idCollisionModelManagerLocal::RotateTrmThroughPolygon( tw, pref->p ) ) {
				return;
			}
		}
	}
	else {
		// trace through all polygons in this leaf
		for ( pref = node->polygons; pref; pref = pref->next ) {
			if ( idCollisionModelManagerLocal::TranslateTrmThroughPolygon( tw, pref->p ) ) {
				return;
			}
		}
	}
}

/*
================
idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r
================
*/
//#define NO_SPATIAL_SUBDIVISION

void idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( cm_traceWork_t *tw, cm_node_t *node, float p1f, float p2f, idVec3 &p1, idVec3 &p2) {
	float		t1, t2, offset;
	float		frac, frac2;
	float		idist;
	idVec3		mid;
	int			side;
	float		midf;

	if ( !node ) {
		return;
	}

	if ( tw->quickExit ) {
		return;		// stop immediately
	}

	if ( tw->trace.fraction <= p1f ) {
		return;		// already hit something nearer
	}

	// if we need to test this node for collisions
	if ( node->polygons || (tw->positionTest && node->brushes) ) {
		// trace through node with collision data
		idCollisionModelManagerLocal::TraceTrmThroughNode( tw, node );
	}
	// if already stuck in solid
	if ( tw->positionTest && tw->trace.fraction == 0.0f ) {
		return;
	}
	// if this is a leaf node
	if ( node->planeType == -1 ) {
		return;
	}
#ifdef NO_SPATIAL_SUBDIVISION
	idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[0], p1f, p2f, p1, p2 );
	idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[1], p1f, p2f, p1, p2 );
	return;
#endif
	// distance from plane for trace start and end
	t1 = p1[node->planeType] - node->planeDist;
	t2 = p2[node->planeType] - node->planeDist;
	// adjust the plane distance appropriately for mins/maxs
	offset = tw->extents[node->planeType];
	// see which sides we need to consider
	if ( t1 >= offset && t2 >= offset ) {
		idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[0], p1f, p2f, p1, p2 );
		return;
	}

	if ( t1 < -offset && t2 < -offset ) {
		idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[1], p1f, p2f, p1, p2 );
		return;
	}

	if ( t1 < t2 ) {
		idist = 1.0f / (t1-t2);
		side = 1;
		frac2 = (t1 + offset) * idist;
		frac = (t1 - offset) * idist;
	} else if (t1 > t2) {
		idist = 1.0f / (t1-t2);
		side = 0;
		frac2 = (t1 - offset) * idist;
		frac = (t1 + offset) * idist;
	} else {
		side = 0;
		frac = 1.0f;
		frac2 = 0.0f;
	}

	// move up to the node
	if ( frac < 0.0f ) {
		frac = 0.0f;
	}
	else if ( frac > 1.0f ) {
		frac = 1.0f;
	}

	midf = p1f + (p2f - p1f)*frac;

	mid[0] = p1[0] + frac*(p2[0] - p1[0]);
	mid[1] = p1[1] + frac*(p2[1] - p1[1]);
	mid[2] = p1[2] + frac*(p2[2] - p1[2]);

	idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[side], p1f, midf, p1, mid );


	// go past the node
	if ( frac2 < 0.0f ) {
		frac2 = 0.0f;
	}
	else if ( frac2 > 1.0f ) {
		frac2 = 1.0f;
	}

	midf = p1f + (p2f - p1f)*frac2;

	mid[0] = p1[0] + frac2*(p2[0] - p1[0]);
	mid[1] = p1[1] + frac2*(p2[1] - p1[1]);
	mid[2] = p1[2] + frac2*(p2[2] - p1[2]);

	idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, node->children[side^1], midf, p2f, mid, p2 );
}

/*
================
idCollisionModelManagerLocal::TraceThroughModel
================
*/
void idCollisionModelManagerLocal::TraceThroughModel( cm_traceWork_t *tw ) {
	float d;
	int i, numSteps;
	idVec3 start, end;
	idRotation rot;

	if ( !tw->rotation ) {
		// trace through spatial subdivision and then through leafs
		idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, tw->model->node, 0, 1, tw->start, tw->end );
	}
	else {
		// approximate the rotation with a series of straight line movements
		// total length covered along circle
		d = tw->radius * DEG2RAD( tw->angle );
		// if more than one step
		if ( d > CIRCLE_APPROXIMATION_LENGTH ) {
			// number of steps for the approximation
			numSteps = (int) (CIRCLE_APPROXIMATION_LENGTH / d);
			// start of approximation
			start = tw->start;
			// trace circle approximation steps through the BSP tree
			for ( i = 0; i < numSteps; i++ ) {
				// calculate next point on approximated circle
				rot.Set( tw->origin, tw->axis, tw->angle * ((float) (i+1) / numSteps) );
				end = start * rot;
				// trace through spatial subdivision and then through leafs
				idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, tw->model->node, 0, 1, start, end );
				// no need to continue if something was hit already
				if ( tw->trace.fraction < 1.0f ) {
					return;
				}
				start = end;
			}
		}
		else {
			start = tw->start;
		}
		// last step of the approximation
		idCollisionModelManagerLocal::TraceThroughAxialBSPTree_r( tw, tw->model->node, 0, 1, start, tw->end );
	}
}
