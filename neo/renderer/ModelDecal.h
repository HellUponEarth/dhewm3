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

#ifndef __MODELDECAL_H__
#define __MODELDECAL_H__

#include "idlib/geometry/DrawVert.h"
#include "idlib/geometry/Winding.h"

/*
===============================================================================

	Decals are lightweight primitives for bullet / blood marks.
	Decals with common materials will be merged together, but additional
	decals will be allocated as needed. No light interactions are generated
	for these lightweight surfaces; the Vulkan renderer blends the ones whose
	material receives lighting into the G-buffer.

	FIXME:	Decals on models in portalled off areas do not get freed
			until the area becomes visible again.

===============================================================================
*/

const int NUM_DECAL_BOUNDING_PLANES = 6;

typedef struct decalProjectionInfo_s {
	idVec3						projectionOrigin;
	idBounds					projectionBounds;
	idPlane						boundingPlanes[6];
	idPlane						fadePlanes[2];
	idPlane						textureAxis[2];
	const idMaterial *			material;
	bool						parallel;
	float						fadeDepth;
	int							startTime;
	bool						force;
	int							decalId;	// Code Modification - Joined Decals: 0 = none, see ExpireDecal()
	bool						translucentOnly;	// Code Modification - Decal Volumes: glass has no place in the G-buffer
} decalProjectionInfo_t;

// Code Modification - Decal Normals: the surface triangle a decal winding was clipped from
typedef struct decalBaseTri_s {
	const idDrawVert *			verts[3];
	idVec3						faceNormal;
	idVec3						textureDir[2];	// directions in which s and t grow
} decalBaseTri_t;
// End of Code Modification - Decal Normals


class idRenderModelDecal {
public:
								idRenderModelDecal( void );
								~idRenderModelDecal( void );

	static idRenderModelDecal *	Alloc( void );
	static void					Free( idRenderModelDecal *decal );

								// Creates decal projection info.
	static bool					CreateProjectionInfo( decalProjectionInfo_t &info, const idFixedWinding &winding, const idVec3 &projectionOrigin, const bool parallel, const float fadeDepth, const idMaterial *material, const int startTime );

								// Transform the projection info from global space to local.
	static void					GlobalProjectionInfoToLocal( decalProjectionInfo_t &localInfo, const decalProjectionInfo_t &info, const idVec3 &origin, const idMat3 &axis );

								// Creates a deal on the given model.
	void						CreateDecal( const idRenderModel *model, const decalProjectionInfo_t &localInfo );

	// Code Modification - Joined Decals: makes the triangles of one decal count as completely faded, so
	// the next RemoveFadedDecals() drops them.
	static void					ExpireDecal( idRenderModelDecal *decals, int decalId );
	// End of Code Modification - Joined Decals

								// Remove decals that are completely faded away.
	static idRenderModelDecal *	RemoveFadedDecals( idRenderModelDecal *decals, int time );

								// Updates the vertex colors, removing any faded indexes,
								// then copy the verts to temporary vertex cache and adds a drawSurf.
	void						AddDecalDrawSurf( struct viewEntity_s *space );

	// Code Modification - Decal Batching: one drawSurf per material for a whole chain instead of one per
	// chain link, so thousands of decals on an entity (or a world area) cost a few draws, not thousands.
	static void					AddDecalDrawSurfs( idRenderModelDecal *decals, struct viewEntity_s *space );
	// End of Code Modification - Decal Batching

								// Returns the next decal in the chain.
	idRenderModelDecal *		Next( void ) const { return nextDecal; }

	void						ReadFromDemoFile( class idDemoFile *f );
	void						WriteToDemoFile( class idDemoFile *f ) const;

private:
	// Code Modification - Decal Batching: was 40 / 60, which split every few decals into a new chain link,
	// and every link was walked, faded and drawn on its own each frame. A link is about 25 KB now.
	static const int			MAX_DECAL_VERTS = 256;
	static const int			MAX_DECAL_INDEXES = 900;	// Code Modification - Dense Mesh Decals: was 384, but triangles share vertexes now
	// End of Code Modification - Decal Batching

	const idMaterial *			material;
	srfTriangles_t				tri;
	idDrawVert					verts[MAX_DECAL_VERTS];
	float						vertDepthFade[MAX_DECAL_VERTS];
	glIndex_t					indexes[MAX_DECAL_INDEXES];
	int							indexStartTime[MAX_DECAL_INDEXES];
	int							triDecalId[MAX_DECAL_INDEXES / 3];	// Code Modification - Joined Decals
	idRenderModelDecal *		nextDecal;
	// Code Modification - Decal Batching: the oldest triangle's start time (nothing to fade or remove before
	// it stays its stayTime), and the last time RemoveFadedDecals looked at this chain (a head checked once
	// per time, however many areas and views reach its entity)
	int							oldestStartTime;
	int							lastFadeCheckTime;
	// Code Modification - Dense Mesh Decals: range of the ids in triDecalId, so that ExpireDecal() can pass over a link
	int							minDecalId;
	int							maxDecalId;
	// End of Code Modification - Dense Mesh Decals

	// Code Modification - Kept Decals: see AddDecalDrawSurfs()
	struct keptDecals_s *		kept;			// only the head of a chain has them
	int							revision;		// of everything that is drawn: never used twice, so a new link can't pass for a freed one

	void						Changed( void );
	bool						IsFading( int time ) const;
	static bool					AddKeptDrawSurfs( idRenderModelDecal *decals, struct viewEntity_s *space );
	static void					KeepBatch( idRenderModelDecal *decals, const idMaterial *material, const srfTriangles_t *batch );
	// End of Code Modification - Kept Decals

								// Fades the vertex colors of the triangles past their stay time.
	void						UpdateFade( int time );
	// End of Code Modification - Decal Batching

								// Adds the winding triangles to the appropriate decal in the
								// chain, creating a new one if necessary.
	static void					AddWinding( const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, struct decalWriter_s &writer );	// Code Modification - Decal Normals: base

	// Code Modification - Dense Mesh Decals
								// Makes sure the writer's link has room.
	static bool					Reserve( const decalProjectionInfo_t &localInfo, int numVerts, int numIndexes, struct decalWriter_s &writer );
								// Fills in vertex number index and its depth fade.
	void						SetVertex( int index, const idVec3 &xyz, float s, float t, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base );
								// Adds a triangle that lies inside the decal as a whole.
	static void					AddWholeTriangle( const srfTriangles_t *stri, int triNum, const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, struct decalWriter_s &writer );
								// Projects the decal onto some of the triangles of a surface.
	static void					ProjectTriangles( const srfTriangles_t *stri, int firstIndex, int endIndex, const byte *cullBits, const decalProjectionInfo_t &localInfo, struct decalWriter_s &writer );
	// End of Code Modification - Dense Mesh Decals

								// Adds depth faded triangles for the winding to the appropriate
								// decal in the chain, creating a new one if necessary.
								// The part of the winding at the front side of both fade planes is not faded.
								// The parts at the back sides of the fade planes are faded with the given depth.
	static void					AddDepthFadedWinding( const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, struct decalWriter_s &writer );	// Code Modification - Decal Normals: base
};

// Code Modification - Dense Mesh Decals: with the surface it belongs to
void							R_FreeDecalClusters( srfTriangles_t *tri );
// End of Code Modification - Dense Mesh Decals

#endif /* !__MODELDECAL_H__ */
