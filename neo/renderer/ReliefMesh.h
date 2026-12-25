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


// Code Modification - Texture Relief /////////////////////////////////////////////////////////////////
/*
================================================================================================

	Texture relief: real 3D geometry from a texture

	Turns the height data of a texture (a height map, or heights recovered from a normal map) into a
	triangle mesh laid over the triangles of a map surface. This file is the pure part: no engine state,
	no allocations from the engine's heaps, so it runs on background threads and in stand alone tests.
	renderer/Vulkan/vk_relief.cpp decides what to build and gives the result to the GPU scene.

	Why it is done this way:
	- The mesh follows the height field with as few triangles as its shape needs. The field is a right
	  triangulated irregular network (RTIN, Evans et al. 2001): a quadtree like hierarchy of triangles
	  over one texture tile where every vertex knows the largest error of leaving it out. Flat panels get
	  a handful of triangles, the bevel of a panel or a bolt gets many, and one tile of the network fits
	  the next one because the errors of opposite borders are shared.
	- A surface is meshed by walking that network over the texture space of its triangles and cutting it
	  at the surface's outline, so the expensive analysis is done once per texture.
	- Outlines, corners and texture seams do not move (another surface continues there, and it knows
	  nothing about this one), the relief fades in next to them. Inside a surface nothing is pinned.

================================================================================================
*/
#ifndef __RELIEFMESH_H__
#define __RELIEFMESH_H__

#include <stddef.h>
#include <stdint.h>
#include <vector>

// same layout as idDrawVert (vk_relief.cpp checks it)
typedef struct {
	float		xyz[3];
	float		st[2];
	float		normal[3];
	float		tangents[2][3];
	uint8_t		color[4];
} reliefVert_t;

// the height field of one texture tile, wrapping around at its borders
typedef struct {
	int						size;			// cells along each side, a power of two
	int						sourceWidth;	// of the image it was made from
	int						sourceHeight;
	bool					inTexels;		// lo and hi are in texels of the source (from a normal map), else in 0..1
	float					lo;				// height of value 0
	float					hi;				// height of value 65535
	std::vector<uint16_t>	heights;		// size * size
	std::vector<uint16_t>	errors;			// size * size: largest height error, here and in all finer levels, of
											// leaving the vertex out
} reliefField_t;

typedef struct {
	float		scale;				// world units per unit of height (height map: from 0 to 1; normal map: 1 = as deep
									// as the normals say)
	float		bias;				// outward only: height that stays on the surface
	bool		outward;			// false: the highest point stays on the surface, everything else goes into it
	float		maxDepth;			// world units
	float		camera[3];			// in the surface's space
	float		reuseRadius;		// the mesh must stay good enough while the camera is this close to there
	float		errorPerUnit;		// allowed error in world units at distance 1
	float		minError;			// never finer than this, world units
	float		fade;				// world units over which the relief fades in next to edges that can't move
	uint32_t	maxTriangles;		// gives up above it
	// props: many instances share one mesh, their textures are atlases, and parts can be thin
	bool		prop;
	float		uniformDistance;	// props: the whole mesh is made for this distance, camera and reuseRadius don't matter
	const float *	solid;			// props: triangles of the whole model (9 floats each), to find how thick its parts are
	int			numSolidTris;
	// Code Modification - Relief Contact Fix: the opaque world triangles around the surface (9 floats each, in its space). Without
	// them a poster 0.25 units in front of a wall sank through the wall, and the wall sank away under picture frames.
	const float *	others;
	int			numOthers;
	// End of Code Modification - Relief Contact Fix
} reliefParms_t;

typedef struct {
	std::vector<reliefVert_t>	verts;
	std::vector<uint32_t>		indexes;
	float						depth;		// largest distance of a vertex from the original surface
	float						mins[3];
	float						maxs[3];
} reliefMesh_t;

typedef enum {
	RELIEF_OK,
	RELIEF_FLAT,		// nothing deep enough to see from there: draw the original surface
	RELIEF_TOO_BIG		// over maxTriangles: try again with a larger error
} reliefResult_t;

// heights from an RGBA image: the average of r, g and b. size is the largest cell count (a power of two)
bool			Relief_FieldFromHeights( const uint8_t *rgba, int width, int height, int size, reliefField_t &field );
// heights from an RGBA tangent space normal map in Doom 3's convention, by integrating its slopes
// atlas: unrelated parts of a model share the image. Heights can't be followed from one part to the next, so only shapes
// up to about a third of the image are kept; slower waves are errors that would tilt and bulge whole parts.
bool			Relief_FieldFromNormals( const uint8_t *rgba, int width, int height, int size, reliefField_t &field, bool atlas = false );
// computes field.errors from field.heights
void			Relief_BuildErrors( reliefField_t &field );

reliefResult_t	Relief_BuildMesh( const reliefField_t &field, const reliefVert_t *verts, int numVerts, const int *indexes, int numIndexes,
					const reliefParms_t &parms, reliefMesh_t &out );

#endif /* !__RELIEFMESH_H__ */
// End of Code Modification - Texture Relief //////////////////////////////////////////////////////////
