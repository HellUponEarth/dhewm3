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

	idRenderModelDecal: bullet holes, scorch marks and blood on walls and other things that don't move. A decal is a copy of
	the triangles under it, clipped to the picture. Monsters get idRenderModelOverlay instead.

	Making one:				CreateProjectionInfo, then CreateDecal goes through the model's triangles
	Look and fading:		decalInfo in the material; UpdateFade, RemoveFadedDecals
	Drawing:				AddDecalDrawSurfs. With r_keepDecals 1 decals that don't change stay in the vertex cache

===============================================================================
*/

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Model_local.h"

// decalFade	filter 5 0.1
// polygonOffset
// {
// map invertColor( textures/splat )
// blend GL_ZERO GL_ONE_MINUS_SRC
// vertexColor
// clamp
// }

// Code Modification - Kept Decals
static idCVar r_keepDecals( "r_keepDecals", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"blood stains and bullet holes that no longer change stay on the graphics card. 0 = copy all of them again in every frame" );

const int KEEP_DECALS_AFTER = 30;	// frames without a change: while blood still lands, every change would be a new upload
const int KEEP_DECALS_PER_FRAME = 4;	// chunks copied in one frame, the others wait for the next one
const int MAX_CHUNK_LINKS = 32;		// up to 8192 vertexes
const int MAX_LOOSE_LINKS = 8;		// new ones that are copied in every frame before they are worth a new upload
const int EXPIRED_DECALS_MSEC = 2000;	// stains under newer ones are taken out together, this long after the first

// Up to 32 links of a chain with the same material, in the order they were made. The first ones are kept on the graphics card
// as one surface, the rest is copied in every frame until there are enough of them. A fight adds stains for minutes, and with
// the whole chain as one piece each new stain meant copying every stain of the room again in every frame.
struct decalChunk_s {
	const idMaterial *		material;
	int						numLinks;
	idRenderModelDecal *	links[MAX_CHUNK_LINKS];
	int						numKept;		// links in the kept surface
	srfTriangles_t *		kept;			// NULL = none
	int						changedFrame;	// tr.frameCount of the last new stain
	int						fadedFrame;		// ... and when it was last fading, which changes it in every frame
	int						oldestStartTime;	// of all links

	void					DropKept( void ) {
								if ( kept ) {
									R_FreeStaticTriSurf( kept );		// once no frame draws it any more
								}
								kept = NULL;
								numKept = 0;
							}
};

struct decalChain_s {
	idList<decalChunk_s *>	chunks;			// by material, then by age: the order they are drawn in
	idRenderModelDecal *	tail;			// last link
	bool					expired;		// ExpireDecal() marked some
	int						cleanTime;		// when they are taken out, 0 = not decided

							~decalChain_s( void ) {
								for ( int i = 0; i < chunks.Num(); i++ ) {
									chunks[i]->DropKept();
									delete chunks[i];
								}
							}
	// the newest chunk of a material, or -1 - the place where its first one goes
	int						LastChunk( const idMaterial *material ) const {
								int i = chunks.Num() - 1;
								while ( i >= 0 && chunks[i]->material->Index() > material->Index() ) {
									i--;
								}
								return i >= 0 && chunks[i]->material == material ? i : -1 - ( i + 1 );
							}
};
// End of Code Modification - Kept Decals

/*
==================
idRenderModelDecal::idRenderModelDecal
==================
*/
idRenderModelDecal::idRenderModelDecal( void ) {
	memset( &tri, 0, sizeof( tri ) );
	tri.verts = verts;
	tri.indexes = indexes;
	material = NULL;
	nextDecal = NULL;
	oldestStartTime = 0;		// Code Modification - Decal Batching
	lastFadeCheckTime = -1;		// Code Modification - Decal Batching
	minDecalId = 0x7fffffff;	// Code Modification - Dense Mesh Decals
	maxDecalId = 0;
	// Code Modification - Kept Decals
	chain = NULL;
	chunk = NULL;
	// End of Code Modification - Kept Decals
}

/*
==================
idRenderModelDecal::~idRenderModelDecal
==================
*/
idRenderModelDecal::~idRenderModelDecal( void ) {
	// Code Modification - Kept Decals
	delete chain;
	// End of Code Modification - Kept Decals
}

/*
==================
idRenderModelDecal::idRenderModelDecal
==================
*/
idRenderModelDecal *idRenderModelDecal::Alloc( void ) {
	return new idRenderModelDecal;
}

/*
==================
idRenderModelDecal::idRenderModelDecal
==================
*/
void idRenderModelDecal::Free( idRenderModelDecal *decal ) {
	delete decal;
}

/*
=================
idRenderModelDecal::CreateProjectionInfo
=================
*/
bool idRenderModelDecal::CreateProjectionInfo( decalProjectionInfo_t &info, const idFixedWinding &winding, const idVec3 &projectionOrigin, const bool parallel, const float fadeDepth, const idMaterial *material, const int startTime ) {

	if ( winding.GetNumPoints() != NUM_DECAL_BOUNDING_PLANES - 2 ) {
		common->Printf( "idRenderModelDecal::CreateProjectionInfo: winding must have %d points\n", NUM_DECAL_BOUNDING_PLANES - 2 );
		return false;
	}

	assert( material != NULL );

	info.projectionOrigin = projectionOrigin;
	info.material = material;
	info.parallel = parallel;
	info.fadeDepth = fadeDepth;
	info.startTime = startTime;
	info.force = false;
	info.decalId = 0;	// Code Modification - Joined Decals
	info.translucentOnly = false;	// Code Modification - Decal Volumes

	// get the winding plane and the depth of the projection volume
	idPlane windingPlane;
	winding.GetPlane( windingPlane );
	float depth = windingPlane.Distance( projectionOrigin );

	// find the bounds for the projection
	winding.GetBounds( info.projectionBounds );
	if ( parallel ) {
		info.projectionBounds.ExpandSelf( depth );
	} else {
		info.projectionBounds.AddPoint( projectionOrigin );
	}

	// calculate the world space projection volume bounding planes, positive sides face outside the decal
	if ( parallel ) {
		for ( int i = 0; i < winding.GetNumPoints(); i++ ) {
			idVec3 edge = winding[(i+1)%winding.GetNumPoints()].ToVec3() - winding[i].ToVec3();
			info.boundingPlanes[i].Normal().Cross( windingPlane.Normal(), edge );
			info.boundingPlanes[i].Normalize();
			info.boundingPlanes[i].FitThroughPoint( winding[i].ToVec3() );
		}
	} else {
		for ( int i = 0; i < winding.GetNumPoints(); i++ ) {
			info.boundingPlanes[i].FromPoints( projectionOrigin, winding[i].ToVec3(), winding[(i+1)%winding.GetNumPoints()].ToVec3() );
		}
	}
	info.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 2] = windingPlane;
	info.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 2][3] -= depth;
	info.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 1] = -windingPlane;

	// fades will be from these plane
	info.fadePlanes[0] = windingPlane;
	info.fadePlanes[0][3] -= fadeDepth;
	info.fadePlanes[1] = -windingPlane;
	info.fadePlanes[1][3] += depth - fadeDepth;

	// calculate the texture vectors for the winding
	float	len, texArea, inva;
	idVec3	temp;
	idVec5	d0, d1;

	const idVec5 &a = winding[0];
	const idVec5 &b = winding[1];
	const idVec5 &c = winding[2];

	d0 = b.ToVec3() - a.ToVec3();
	d0.s = b.s - a.s;
	d0.t = b.t - a.t;
	d1 = c.ToVec3() - a.ToVec3();
	d1.s = c.s - a.s;
	d1.t = c.t - a.t;

	texArea = ( d0[3] * d1[4] ) - ( d0[4] * d1[3] );
	inva = 1.0f / texArea;

	temp[0] = ( d0[0] * d1[4] - d0[4] * d1[0] ) * inva;
	temp[1] = ( d0[1] * d1[4] - d0[4] * d1[1] ) * inva;
	temp[2] = ( d0[2] * d1[4] - d0[4] * d1[2] ) * inva;
	len = temp.Normalize();
	info.textureAxis[0].Normal() = temp * ( 1.0f / len );
	info.textureAxis[0][3] = winding[0].s - ( winding[0].ToVec3() * info.textureAxis[0].Normal() );

	temp[0] = ( d0[3] * d1[0] - d0[0] * d1[3] ) * inva;
	temp[1] = ( d0[3] * d1[1] - d0[1] * d1[3] ) * inva;
	temp[2] = ( d0[3] * d1[2] - d0[2] * d1[3] ) * inva;
	len = temp.Normalize();
	info.textureAxis[1].Normal() = temp * ( 1.0f / len );
	info.textureAxis[1][3] = winding[0].t - ( winding[0].ToVec3() * info.textureAxis[1].Normal() );

	return true;
}

/*
=================
idRenderModelDecal::CreateProjectionInfo
=================
*/
void idRenderModelDecal::GlobalProjectionInfoToLocal( decalProjectionInfo_t &localInfo, const decalProjectionInfo_t &info, const idVec3 &origin, const idMat3 &axis ) {
	float modelMatrix[16];

	R_AxisToModelMatrix( axis, origin, modelMatrix );

	for ( int j = 0; j < NUM_DECAL_BOUNDING_PLANES; j++ ) {
		R_GlobalPlaneToLocal( modelMatrix, info.boundingPlanes[j], localInfo.boundingPlanes[j] );
	}
	R_GlobalPlaneToLocal( modelMatrix, info.fadePlanes[0], localInfo.fadePlanes[0] );
	R_GlobalPlaneToLocal( modelMatrix, info.fadePlanes[1], localInfo.fadePlanes[1] );
	R_GlobalPlaneToLocal( modelMatrix, info.textureAxis[0], localInfo.textureAxis[0] );
	R_GlobalPlaneToLocal( modelMatrix, info.textureAxis[1], localInfo.textureAxis[1] );
	R_GlobalPointToLocal( modelMatrix, info.projectionOrigin, localInfo.projectionOrigin );
	localInfo.projectionBounds = info.projectionBounds;
	localInfo.projectionBounds.TranslateSelf( -origin );
	localInfo.projectionBounds.RotateSelf( axis.Transpose() );
	localInfo.material = info.material;
	localInfo.parallel = info.parallel;
	localInfo.fadeDepth = info.fadeDepth;
	localInfo.startTime = info.startTime;
	localInfo.force = info.force;
	localInfo.decalId = info.decalId;	// Code Modification - Joined Decals
	localInfo.translucentOnly = info.translucentOnly;	// Code Modification - Decal Volumes
}

// Code Modification - Decal Normals: decals only had positions, texture coordinates and colors, because
// Doom 3's own decals are unlit. Lit decals (wet blood) go through the G-buffer, which also reads the normal
// and tangents: those were uninitialized memory, so every splat was lit in its own random direction and
// failed the coplanar depth test in its own places. Where splats overlapped they swapped in triangle shaped
// patches as the camera moved, which looked like Z-fighting. Cost: a few dot products per decal vertex, once,
// when the decal is made.
/*
=================
R_DecalVertexFrame

Normal and tangents of a decal vertex: the surface's own (smooth) normal at that point, and the directions
in which the decal's texture coordinates grow along the surface.
=================
*/
static void R_DecalVertexFrame( idDrawVert &v, const decalBaseTri_t &base ) {
	const idVec3 e0 = base.verts[1]->xyz - base.verts[0]->xyz;
	const idVec3 e1 = base.verts[2]->xyz - base.verts[0]->xyz;
	const idVec3 p = v.xyz - base.verts[0]->xyz;
	const float d00 = e0 * e0, d01 = e0 * e1, d11 = e1 * e1;
	const float denom = d00 * d11 - d01 * d01;

	idVec3 normal = base.faceNormal;
	if ( denom > 1e-12f ) {
		const float b1 = ( d11 * ( p * e0 ) - d01 * ( p * e1 ) ) / denom;
		const float b2 = ( d00 * ( p * e1 ) - d01 * ( p * e0 ) ) / denom;
		idVec3 smooth = base.verts[0]->normal * ( 1.0f - b1 - b2 ) + base.verts[1]->normal * b1 + base.verts[2]->normal * b2;
		// surfaces that never needed lighting may not have normals
		if ( smooth.Normalize() > 0.1f && smooth * base.faceNormal > 0.1f ) {
			normal = smooth;
		}
	}
	v.normal = normal;
	for ( int i = 0; i < 2; i++ ) {
		v.tangents[i] = base.textureDir[i] - normal * ( base.textureDir[i] * normal );
		if ( v.tangents[i].Normalize() < 0.001f ) {
			// projected along the surface: any direction in it
			idVec3 other;
			normal.NormalVectors( v.tangents[i], other );
		}
	}
}
// End of Code Modification - Decal Normals

// Code Modification - Dense Mesh Decals: remade models have 100 times the triangles of the originals, and one blood stain
// covers thousands of them. Every one of those walked the whole chain of links again to find a free place, every
// decal looked at all vertexes of the model, and every triangle got three vertexes of its own. Blood on a detailed
// crate took over 400 ms per frame and filled gigabytes. Now the chain is walked once per decal, only the triangles
// near the decal are looked at, and triangles inside a decal share their vertexes. The picture is the same.
static const int DECAL_CLUSTER_INDEXES = 128 * 3;
static const int DECAL_CLUSTER_MIN_INDEXES = 1024 * 3;	// smaller surfaces are quicker to test as a whole

typedef struct decalClusters_s {
	int							numIndexes;		// of the surface when this was made
	int							num;
	idBounds *					bounds;
} decalClusters_t;

// where the triangles of one decal go
typedef struct decalWriter_s {
	enum { NUM_SHARED = 512 };
	idRenderModelDecal *		target;
	idRenderModelDecal *		head;
	int							source[NUM_SHARED];	// vertexes of the surface that are in target already
	int							place[NUM_SHARED];
	void						ForgetShared( void ) { memset( source, -1, sizeof( source ) ); }
} decalWriter_t;

/*
=================
R_FreeDecalClusters
=================
*/
void R_FreeDecalClusters( srfTriangles_t *tri ) {
	if ( tri->decalClusters ) {
		delete[] tri->decalClusters->bounds;
		delete tri->decalClusters;
		tri->decalClusters = NULL;
	}
}

/*
====================
R_DecalClusters
====================
*/
static const decalClusters_t *R_DecalClusters( srfTriangles_t *tri ) {
	if ( tri->numIndexes < DECAL_CLUSTER_MIN_INDEXES ) {
		return NULL;
	}
	if ( tri->decalClusters && tri->decalClusters->numIndexes != tri->numIndexes ) {
		R_FreeDecalClusters( tri );
	}
	if ( !tri->decalClusters ) {
		decalClusters_t *clusters = new decalClusters_t;
		clusters->numIndexes = tri->numIndexes;
		clusters->num = ( tri->numIndexes + DECAL_CLUSTER_INDEXES - 1 ) / DECAL_CLUSTER_INDEXES;
		clusters->bounds = new idBounds[clusters->num];
		for ( int c = 0; c < clusters->num; c++ ) {
			clusters->bounds[c].Clear();
			const int end = Min( ( c + 1 ) * DECAL_CLUSTER_INDEXES, tri->numIndexes );
			for ( int i = c * DECAL_CLUSTER_INDEXES; i < end; i++ ) {
				clusters->bounds[c].AddPoint( tri->verts[tri->indexes[i]].xyz );
			}
		}
		tri->decalClusters = clusters;
	}
	return tri->decalClusters;
}

/*
=================
idRenderModelDecal::Reserve
=================
*/
bool idRenderModelDecal::Reserve( const decalProjectionInfo_t &localInfo, int numVerts, int numIndexes, decalWriter_t &writer ) {
	if ( numVerts >= MAX_DECAL_VERTS || numIndexes >= MAX_DECAL_INDEXES ) {
		return false;
	}
	idRenderModelDecal *target = writer.target;
	if ( !target || target->tri.numVerts + numVerts >= MAX_DECAL_VERTS || target->tri.numIndexes + numIndexes >= MAX_DECAL_INDEXES ) {
		// Code Modification - Kept Decals: room in an older link than the newest chunk's stays unused. Filling it would change
		// a chunk that has settled, and walking the whole chain for each stain took longer than making the stain.
		decalChain_s &chain = *writer.head->chain;
		int last = chain.LastChunk( localInfo.material );
		if ( !target && last >= 0 ) {
			const decalChunk_s &newest = *chain.chunks[last];
			for ( int i = newest.numLinks - 1; i >= 0 && !target; i-- ) {
				idRenderModelDecal *d = newest.links[i];
				if ( d->tri.numVerts + numVerts < MAX_DECAL_VERTS && d->tri.numIndexes + numIndexes < MAX_DECAL_INDEXES ) {
					target = d;
				}
			}
		} else {
			target = NULL;
		}
		if ( !target ) {
			if ( writer.head->material == NULL ) {
				target = writer.head;		// a new chain, nothing in it yet
			} else {
				target = chain.tail->nextDecal = idRenderModelDecal::Alloc();
				chain.tail = target;
			}
			if ( last < 0 || chain.chunks[last]->numLinks == MAX_CHUNK_LINKS ) {
				decalChunk_s *added = new decalChunk_s;
				added->material = localInfo.material;
				added->numLinks = 0;
				added->oldestStartTime = localInfo.startTime;
				added->numKept = 0;
				added->kept = NULL;
				added->fadedFrame = -KEEP_DECALS_AFTER;
				last = last < 0 ? -1 - last : last + 1;
				chain.chunks.Insert( added, last );
			}
			target->chunk = chain.chunks[last];
			target->chunk->links[target->chunk->numLinks++] = target;
		}
		// End of Code Modification - Kept Decals
		writer.target = target;
		writer.ForgetShared();
	}

	if ( target->tri.numIndexes == 0 || localInfo.startTime < target->oldestStartTime ) {
		target->oldestStartTime = localInfo.startTime;
	}
	target->material = localInfo.material;
	// Code Modification - Kept Decals
	target->chunk->oldestStartTime = Min( target->chunk->oldestStartTime, target->oldestStartTime );
	target->chunk->changedFrame = tr.frameCount;
	for ( int i = 0; i < target->chunk->numKept; i++ ) {
		if ( target->chunk->links[i] == target ) {
			target->chunk->DropKept();		// it had some room left
		}
	}
	// End of Code Modification - Kept Decals
	target->minDecalId = Min( target->minDecalId, localInfo.decalId );
	target->maxDecalId = Max( target->maxDecalId, localInfo.decalId );
	return true;
}

/*
=================
idRenderModelDecal::SetVertex
=================
*/
void idRenderModelDecal::SetVertex( int index, const idVec3 &xyz, float s, float t, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base ) {
	const decalInfo_t decalInfo = localInfo.material->GetDecalInfo();
	const float invFadeDepth = -1.0f / localInfo.fadeDepth;

	float fade = localInfo.fadePlanes[0].Distance( xyz ) * invFadeDepth;
	if ( fade < 0.0f ) {
		fade = localInfo.fadePlanes[1].Distance( xyz ) * invFadeDepth;
	}
	if ( fade < 0.0f ) {
		fade = 0.0f;
	} else if ( fade > 0.99f ) {
		fade = 1.0f;
	}
	fade = 1.0f - fade;
	vertDepthFade[index] = fade;
	idDrawVert &v = verts[index];
	v.xyz = xyz;
	v.st[0] = s;
	v.st[1] = t;
	R_DecalVertexFrame( v, base );	// Code Modification - Decal Normals
	for ( int k = 0 ; k < 4 ; k++ ) {
		v.color[k] = idMath::ClampInt( 0, 255, idMath::FtoiFast( decalInfo.start[k] * fade * 255.0f ) );
	}
}

/*
=================
idRenderModelDecal::AddWinding
=================
*/
void idRenderModelDecal::AddWinding( const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, decalWriter_t &writer ) {
	const int numPoints = w.GetNumPoints();
	if ( numPoints < 3 || !Reserve( localInfo, numPoints, ( numPoints - 2 ) * 3, writer ) ) {
		return;
	}
	idRenderModelDecal *target = writer.target;
	srfTriangles_t &t = target->tri;
	int i;

	for ( i = 0; i < numPoints; i++ ) {
		target->SetVertex( t.numVerts + i, w[i].ToVec3(), w[i].s, w[i].t, localInfo, base );
	}
	for ( i = 2; i < numPoints; i++ ) {
		t.indexes[t.numIndexes + 0] = t.numVerts;
		t.indexes[t.numIndexes + 1] = t.numVerts + i - 1;
		t.indexes[t.numIndexes + 2] = t.numVerts + i;
		target->indexStartTime[t.numIndexes] =
		target->indexStartTime[t.numIndexes + 1] =
		target->indexStartTime[t.numIndexes + 2] = localInfo.startTime;
		target->triDecalId[t.numIndexes / 3] = localInfo.decalId;	// Code Modification - Joined Decals
		t.numIndexes += 3;
	}
	t.numVerts += numPoints;
}

/*
=================
idRenderModelDecal::AddWholeTriangle
=================
*/
void idRenderModelDecal::AddWholeTriangle( const srfTriangles_t *stri, int triNum, const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, decalWriter_t &writer ) {
	if ( !Reserve( localInfo, 3, 3, writer ) ) {
		return;
	}
	idRenderModelDecal *target = writer.target;
	srfTriangles_t &t = target->tri;
	for ( int i = 0; i < 3; i++ ) {
		const int source = stri->indexes[triNum * 3 + i];
		const int slot = source & ( decalWriter_t::NUM_SHARED - 1 );
		if ( writer.source[slot] != source ) {
			writer.source[slot] = source;
			writer.place[slot] = t.numVerts;
			target->SetVertex( t.numVerts, w[i].ToVec3(), w[i].s, w[i].t, localInfo, base );
			t.numVerts++;
		}
		t.indexes[t.numIndexes + i] = writer.place[slot];
		target->indexStartTime[t.numIndexes + i] = localInfo.startTime;
	}
	target->triDecalId[t.numIndexes / 3] = localInfo.decalId;	// Code Modification - Joined Decals
	t.numIndexes += 3;
}

/*
=================
idRenderModelDecal::AddDepthFadedWinding
=================
*/
void idRenderModelDecal::AddDepthFadedWinding( const idWinding &w, const decalProjectionInfo_t &localInfo, const decalBaseTri_t &base, decalWriter_t &writer ) {
	idFixedWinding front, back;

	front = w;
	if ( front.Split( &back, localInfo.fadePlanes[0], 0.1f ) == SIDE_CROSS ) {
		AddWinding( back, localInfo, base, writer );
	}

	if ( front.Split( &back, localInfo.fadePlanes[1], 0.1f ) == SIDE_CROSS ) {
		AddWinding( back, localInfo, base, writer );
	}

	AddWinding( front, localInfo, base, writer );
}

/*
====================
R_DecalFadeSplits

	a fade plane goes through the triangle, as idFixedWinding::Split() sees it
====================
*/
static bool R_DecalFadeSplits( const idWinding &w, const idPlane &plane ) {
	bool front = false, back = false;
	for ( int i = 0; i < 3; i++ ) {
		const float d = plane.Distance( w[i].ToVec3() );
		front |= d > 0.1f;
		back |= d < -0.1f;
	}
	return front && back;
}

/*
=================
idRenderModelDecal::ProjectTriangles

cullBits can be NULL
=================
*/
void idRenderModelDecal::ProjectTriangles( const srfTriangles_t *stri, int firstIndex, int endIndex, const byte *cullBits, const decalProjectionInfo_t &localInfo, decalWriter_t &writer ) {
	for ( int triNum = firstIndex / 3, index = firstIndex; index < endIndex; index += 3, triNum++ ) {
		const int v1 = stri->indexes[index+0];
		const int v2 = stri->indexes[index+1];
		const int v3 = stri->indexes[index+2];
		byte bits[3];
		if ( cullBits ) {
			bits[0] = cullBits[v1];
			bits[1] = cullBits[v2];
			bits[2] = cullBits[v3];
		} else {
			// the same as idSIMDProcessor::DecalPointCull()
			for ( int j = 0; j < 3; j++ ) {
				const idVec3 &p = stri->verts[stri->indexes[index+j]].xyz;
				bits[j] = 0;
				for ( int k = 0; k < NUM_DECAL_BOUNDING_PLANES; k++ ) {
					const float d = localInfo.boundingPlanes[k].Distance( p );
					bits[j] |= ( FLOATSIGNBITSET( d ) ^ 1 ) << k;
				}
			}
		}

		// skip triangles completely off one side
		if ( bits[0] & bits[1] & bits[2] ) {
			continue;
		}

		// skip back facing triangles
		if ( stri->facePlanes && stri->facePlanesCalculated &&
				stri->facePlanes[triNum].Normal() * localInfo.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 2].Normal() < -0.1f ) {
			continue;
		}

		// create a winding with texture coordinates for the triangle
		idFixedWinding fw;
		fw.SetNumPoints( 3 );
		if ( localInfo.parallel ) {
			for ( int j = 0; j < 3; j++ ) {
				fw[j] = stri->verts[stri->indexes[index+j]].xyz;
				fw[j].s = localInfo.textureAxis[0].Distance( fw[j].ToVec3() );
				fw[j].t = localInfo.textureAxis[1].Distance( fw[j].ToVec3() );
			}
		} else {
			for ( int j = 0; j < 3; j++ ) {
				idVec3 dir;
				float scale;

				fw[j] = stri->verts[stri->indexes[index+j]].xyz;
				dir = fw[j].ToVec3() - localInfo.projectionOrigin;
				if (!localInfo.boundingPlanes[NUM_DECAL_BOUNDING_PLANES - 1].RayIntersection( fw[j].ToVec3(), dir, scale ))
					scale = 0.0f;
				dir = fw[j].ToVec3() + scale * dir;
				fw[j].s = localInfo.textureAxis[0].Distance( dir );
				fw[j].t = localInfo.textureAxis[1].Distance( dir );
			}
		}

		const int orBits = bits[0] | bits[1] | bits[2];

		// clip the exact surface triangle to the projection volume
		for ( int j = 0; j < NUM_DECAL_BOUNDING_PLANES; j++ ) {
			if ( orBits & ( 1 << j ) ) {
				if ( !fw.ClipInPlace( -localInfo.boundingPlanes[j] ) ) {
					break;
				}
			}
		}

		if ( fw.GetNumPoints() == 0 ) {
			continue;
		}

		// Code Modification - Decal Normals
		decalBaseTri_t base;
		base.verts[0] = &stri->verts[v1];
		base.verts[1] = &stri->verts[v2];
		base.verts[2] = &stri->verts[v3];
		// front faces are clockwise, as in R_DeriveFacePlanes()
		base.faceNormal = ( base.verts[2]->xyz - base.verts[0]->xyz ).Cross( base.verts[1]->xyz - base.verts[0]->xyz );
		if ( base.faceNormal.Normalize() < 1e-6f ) {
			continue;	// no area, nothing to draw
		}
		base.textureDir[0] = localInfo.textureAxis[0].Normal();
		base.textureDir[1] = localInfo.textureAxis[1].Normal();
		// End of Code Modification - Decal Normals
		if ( orBits == 0 && !R_DecalFadeSplits( fw, localInfo.fadePlanes[0] ) && !R_DecalFadeSplits( fw, localInfo.fadePlanes[1] ) ) {
			AddWholeTriangle( stri, triNum, fw, localInfo, base, writer );
		} else {
			AddDepthFadedWinding( fw, localInfo, base, writer );
		}
	}
}

/*
=================
idRenderModelDecal::CreateDecal
=================
*/
void idRenderModelDecal::CreateDecal( const idRenderModel *model, const decalProjectionInfo_t &localInfo ) {
	decalWriter_t writer;
	writer.target = NULL;
	// Code Modification - Kept Decals: this is the head of the chain
	writer.head = this;
	if ( !chain ) {
		chain = new decalChain_s;
		chain->tail = this;
		chain->expired = false;
		chain->cleanTime = 0;
	}
	// End of Code Modification - Kept Decals

	// check all model surfaces
	for ( int surfNum = 0; surfNum < model->NumSurfaces(); surfNum++ ) {
		const modelSurface_t *surf = model->Surface( surfNum );

		// if no geometry or no shader
		if ( !surf->geometry || !surf->shader ) {
			continue;
		}

		// decals and overlays use the same rules
		if ( !localInfo.force && !surf->shader->AllowOverlays() ) {
			continue;
		}
		// Code Modification - Decal Volumes
		if ( localInfo.translucentOnly && surf->shader->Coverage() != MC_TRANSLUCENT ) {
			continue;
		}
		// End of Code Modification - Decal Volumes

		srfTriangles_t *stri = surf->geometry;

		// if the triangle bounds do not overlap with projection bounds
		if ( !localInfo.projectionBounds.IntersectsBounds( stri->bounds ) ) {
			continue;
		}

		writer.ForgetShared();	// they were vertexes of another surface
		const decalClusters_t *clusters = R_DecalClusters( stri );
		if ( !clusters ) {
			// allocate memory for the cull bits
			byte *cullBits = (byte *)_alloca16( stri->numVerts * sizeof( cullBits[0] ) );

			// catagorize all points by the planes
			SIMDProcessor->DecalPointCull( cullBits, localInfo.boundingPlanes, stri->verts, stri->numVerts );

			// find triangles inside the projection volume
			ProjectTriangles( stri, 0, stri->numIndexes, cullBits, localInfo, writer );
			continue;
		}
		for ( int c = 0; c < clusters->num; c++ ) {
			bool outside = false;
			for ( int k = 0; k < NUM_DECAL_BOUNDING_PLANES && !outside; k++ ) {
				outside = clusters->bounds[c].PlaneDistance( localInfo.boundingPlanes[k] ) > 0.0f;
			}
			if ( !outside ) {
				ProjectTriangles( stri, c * DECAL_CLUSTER_INDEXES, Min( ( c + 1 ) * DECAL_CLUSTER_INDEXES, stri->numIndexes ), NULL, localInfo, writer );
			}
		}
	}
}
// End of Code Modification - Dense Mesh Decals

// Code Modification - Joined Decals
/*
=====================
idRenderModelDecal::ExpireDecal
=====================
*/
void idRenderModelDecal::ExpireDecal( idRenderModelDecal *decals, int decalId ) {
	const int longAgo = -0x40000000;	// far enough back for any stay time, without overflowing time - startTime
	for ( idRenderModelDecal *d = decals; d; d = d->nextDecal ) {
		// Code Modification - Dense Mesh Decals
		if ( decalId < d->minDecalId || decalId > d->maxDecalId ) {
			continue;
		}
		// End of Code Modification - Dense Mesh Decals
		for ( int i = 0; i < d->tri.numIndexes; i += 3 ) {
			if ( d->triDecalId[i / 3] == decalId ) {
				d->indexStartTime[i] = d->indexStartTime[i + 1] = d->indexStartTime[i + 2] = longAgo;
				decals->chain->expired = true;	// Code Modification - Kept Decals: was d->oldestStartTime = longAgo
			}
		}
	}
}
// End of Code Modification - Joined Decals

/*
=====================
idRenderModelDecal::RemoveFadedDecals
=====================
*/
// Code Modification - Decal Batching: iterative (the original recursed down the whole chain), runs once per
// chain and time however many areas and views reach the entity, and skips links whose oldest triangle has
// not faded yet instead of compacting every link every frame.
idRenderModelDecal *idRenderModelDecal::RemoveFadedDecals( idRenderModelDecal *decals, int time ) {
	int i, j, minTime, newNumIndexes, newNumVerts;
	int inUse[MAX_DECAL_VERTS];
	decalInfo_t	decalInfo;

	if ( decals == NULL ) {
		return NULL;
	}
	if ( decals->lastFadeCheckTime == time ) {
		return decals;
	}

	// Code Modification - Kept Decals: the chunks know if there is anything to do, without looking at thousands of links
	decalChain_s *chain = decals->chain;
	bool clean = false;		// nobody sees a stain that lies under others, so there is no hurry
	if ( chain && chain->expired ) {
		if ( chain->cleanTime == 0 || chain->cleanTime - time > EXPIRED_DECALS_MSEC ) {
			chain->cleanTime = time + EXPIRED_DECALS_MSEC;
		}
		clean = time >= chain->cleanTime;
		if ( clean ) {
			chain->expired = false;
			chain->cleanTime = 0;
		}
	}
	bool faded = clean || chain == NULL;
	for ( i = 0; !faded && i < chain->chunks.Num(); i++ ) {
		decalInfo = chain->chunks[i]->material->GetDecalInfo();
		faded = chain->chunks[i]->oldestStartTime <= time - ( decalInfo.stayTime + decalInfo.fadeTime );
	}
	if ( !faded ) {
		decals->lastFadeCheckTime = time;
		return decals;
	}
	decals->chain = NULL;		// the head may go, the chain stays
	idRenderModelDecal *tail = NULL;
	// End of Code Modification - Kept Decals

	idRenderModelDecal *head = NULL;
	idRenderModelDecal **link = &head;
	idRenderModelDecal *next;
	for ( idRenderModelDecal *d = decals; d; d = next ) {
		next = d->nextDecal;
		d->nextDecal = NULL;

		// free the decals if no material set
		if ( d->material == NULL ) {
			Free( d );
			continue;
		}

		decalInfo = d->material->GetDecalInfo();
		minTime = time - ( decalInfo.stayTime + decalInfo.fadeTime );

		// Code Modification - Kept Decals: + the ones that are covered by others
		bool covered = false;
		for ( i = 0; clean && !covered && i < d->tri.numIndexes; i += 3 ) {
			covered = d->indexStartTime[i] <= minTime;
		}
		// End of Code Modification - Kept Decals
		if ( covered || d->oldestStartTime <= minTime ) {
			newNumIndexes = 0;
			int oldest = 0x7fffffff;
			for ( i = 0; i < d->tri.numIndexes; i += 3 ) {
				if ( d->indexStartTime[i] > minTime ) {
					// keep this triangle
					if ( newNumIndexes != i ) {
						for ( j = 0; j < 3; j++ ) {
							d->tri.indexes[newNumIndexes+j] = d->tri.indexes[i+j];
							d->indexStartTime[newNumIndexes+j] = d->indexStartTime[i+j];
						}
					}
					d->triDecalId[newNumIndexes / 3] = d->triDecalId[i / 3];	// Code Modification - Joined Decals
					oldest = Min( oldest, d->indexStartTime[i] );
					newNumIndexes += 3;
				}
			}

			// free the decals if all trianges faded away
			if ( newNumIndexes == 0 ) {
				// Code Modification - Kept Decals
				decalChunk_s &chunk = *d->chunk;
				chunk.DropKept();
				for ( i = j = 0; i < chunk.numLinks; i++ ) {
					if ( chunk.links[i] != d ) {
						chunk.links[j++] = chunk.links[i];
					}
				}
				chunk.numLinks = j;
				// End of Code Modification - Kept Decals
				Free( d );
				continue;
			}

			d->tri.numIndexes = newNumIndexes;
			d->oldestStartTime = oldest;
			d->chunk->DropKept();	// Code Modification - Kept Decals

			memset( inUse, 0, sizeof( inUse ) );
			for ( i = 0; i < d->tri.numIndexes; i++ ) {
				inUse[d->tri.indexes[i]] = 1;
			}

			newNumVerts = 0;
			for ( i = 0; i < d->tri.numVerts; i++ ) {
				if ( !inUse[i] ) {
					continue;
				}
				d->tri.verts[newNumVerts] = d->tri.verts[i];
				d->vertDepthFade[newNumVerts] = d->vertDepthFade[i];
				inUse[i] = newNumVerts;
				newNumVerts++;
			}
			d->tri.numVerts = newNumVerts;

			for ( i = 0; i < d->tri.numIndexes; i++ ) {
				d->tri.indexes[i] = inUse[d->tri.indexes[i]];
			}
		}

		*link = d;
		link = &d->nextDecal;
		tail = d;	// Code Modification - Kept Decals
	}
	// Code Modification - Kept Decals
	for ( i = chain ? chain->chunks.Num() - 1 : -1; i >= 0; i-- ) {
		decalChunk_s *chunk = chain->chunks[i];
		if ( chunk->numLinks == 0 ) {
			delete chunk;
			chain->chunks.RemoveIndex( i );
			continue;
		}
		chunk->oldestStartTime = chunk->links[0]->oldestStartTime;
		for ( j = 1; j < chunk->numLinks; j++ ) {
			chunk->oldestStartTime = Min( chunk->oldestStartTime, chunk->links[j]->oldestStartTime );
		}
	}
	if ( head ) {
		head->chain = chain;
		if ( chain ) {
			chain->tail = tail;
		}
	} else {
		delete chain;
	}
	// End of Code Modification - Kept Decals
	if ( head ) {
		head->lastFadeCheckTime = time;
	}
	return head;
}
// End of Code Modification - Decal Batching

// Code Modification - Decal Batching: the fade of the original AddDecalDrawSurf, skipped while even the
// oldest triangle of the link is within its stay time (the common case)
/*
=====================
idRenderModelDecal::UpdateFade
=====================
*/
void idRenderModelDecal::UpdateFade( int time ) {
	int i, j;
	float f;

	if ( tri.numIndexes == 0 || material == NULL ) {
		return;
	}

	// fade down all the verts with time
	const decalInfo_t &decalInfo = material->GetDecalInfo();
	const int maxTime = decalInfo.stayTime + decalInfo.fadeTime;
	if ( time - oldestStartTime <= decalInfo.stayTime ) {
		return;
	}

	// Code Modification - Kept Decals
	chunk->DropKept();
	chunk->fadedFrame = tr.frameCount;
	// End of Code Modification - Kept Decals

	// set vertex colors and remove faded triangles
	for ( i = 0 ; i < tri.numIndexes ; i += 3 ) {
		int	deltaTime = time - indexStartTime[i];

		if ( deltaTime > maxTime ) {
			continue;
		}

		if ( deltaTime <= decalInfo.stayTime ) {
			continue;
		}

		deltaTime -= decalInfo.stayTime;
		f = (float)deltaTime / decalInfo.fadeTime;

		for ( j = 0; j < 3; j++ ) {
			int	ind = tri.indexes[i+j];

			for ( int k = 0; k < 4; k++ ) {
				float fcolor = decalInfo.start[k] + ( decalInfo.end[k] - decalInfo.start[k] ) * f;
				int icolor = idMath::FtoiFast( fcolor * vertDepthFade[ind] * 255.0f );
				if ( icolor < 0 ) {
					icolor = 0;
				} else if ( icolor > 255 ) {
					icolor = 255;
				}
				tri.verts[ind].color[k] = icolor;
			}
		}
	}
}
// End of Code Modification - Decal Batching

// Code Modification - Decal Order
/*
====================
R_MarkProjectedDecal

	Tells the back end that the drawSurf just added holds decals made during
	play (blood, bullet holes), which belong on top of the level's own decals
====================
*/
static void R_MarkProjectedDecal( const srfTriangles_t *tri ) {
	if ( tr.viewDef->numDrawSurfs > 0 && tr.viewDef->drawSurfs[tr.viewDef->numDrawSurfs - 1]->geo == tri ) {
		tr.viewDef->drawSurfs[tr.viewDef->numDrawSurfs - 1]->dsFlags |= DSF_PROJECTED_DECAL;
	}
}
// End of Code Modification - Decal Order

// Code Modification - Kept Decals: a room after a fight has thousands of stains, and each frame copied the vertexes of all of
// them four times on the way to the graphics card. Now most of them are uploaded once, like the level itself. Costs the memory
// of one more copy of the vertexes.
/*
=====================
idRenderModelDecal::DrawLinks

The faded vertexes and the indexes of some links as one drawSurf, which is kept or lives for this frame only
=====================
*/
srfTriangles_t *idRenderModelDecal::DrawLinks( const decalChunk_s &chunk, int first, int end, bool keep, viewEntity_t *space ) {
	int numVerts = 0, numIndexes = 0;
	for ( int i = first; i < end; i++ ) {
		numVerts += chunk.links[i]->tri.numVerts;
		numIndexes += chunk.links[i]->tri.numIndexes;
	}
	if ( numIndexes == 0 ) {
		return NULL;
	}

	srfTriangles_t *tri;
	if ( keep ) {
		tri = R_AllocStaticTriSurf();
		R_AllocStaticTriSurfVerts( tri, numVerts );
		R_AllocStaticTriSurfIndexes( tri, numIndexes );
	} else {
		tri = (srfTriangles_t *)R_ClearedFrameAlloc( sizeof( *tri ) );
		tri->verts = (idDrawVert *)R_FrameAlloc( numVerts * sizeof( idDrawVert ) );
		tri->indexes = (glIndex_t *)R_FrameAlloc( numIndexes * sizeof( glIndex_t ) );
	}
	for ( int i = first; i < end; i++ ) {
		const srfTriangles_t &link = chunk.links[i]->tri;
		memcpy( (void *)( tri->verts + tri->numVerts ), (const void *)link.verts, link.numVerts * sizeof( idDrawVert ) );
		for ( int k = 0; k < link.numIndexes; k++ ) {
			tri->indexes[tri->numIndexes + k] = link.indexes[k] + tri->numVerts;
		}
		tri->numVerts += link.numVerts;
		tri->numIndexes += link.numIndexes;
	}
	SIMDProcessor->MinMax( tri->bounds[0], tri->bounds[1], tri->verts, tri->numVerts );
	if ( !keep ) {
		AddDrawSurf( tri, false, chunk.material, space );
	}
	return tri;
}

/*
=====================
idRenderModelDecal::AddDrawSurf
=====================
*/
void idRenderModelDecal::AddDrawSurf( srfTriangles_t *tri, bool keep, const idMaterial *material, viewEntity_t *space ) {
	if ( R_CullLocalBox( tri->bounds, space->modelMatrix, 5, tr.viewDef->frustum ) ) {
		return;
	}
	if ( !keep ) {
		tri->ambientCache = vertexCache.AllocFrameTemp( tri->verts, tri->numVerts * sizeof( idDrawVert ) );
	} else {
		if ( !tri->ambientCache ) {		// new, or purged
			vertexCache.Alloc( tri->verts, tri->numVerts * sizeof( idDrawVert ), &tri->ambientCache );
			if ( !tri->ambientCache ) {
				return;
			}
		}
		vertexCache.Touch( tri->ambientCache );
	}
	R_AddDrawSurf( tri, space, &space->entityDef->parms, material, space->scissorRect );
	R_MarkProjectedDecal( tri );	// Code Modification - Decal Order
}

/*
=====================
idRenderModelDecal::AddDecalDrawSurfs

Decals of one material draw in the order they were made, and the materials in a fixed order, so overlapping decals never
swap places.
=====================
*/
void idRenderModelDecal::AddDecalDrawSurfs( idRenderModelDecal *decals, viewEntity_t *space ) {
	static int keptFrame = -1;
	static int uploads = 0;

	if ( !decals || !decals->chain ) {
		return;
	}
	if ( keptFrame != tr.frameCount ) {
		keptFrame = tr.frameCount;
		uploads = 0;
	}
	const int time = tr.viewDef->renderView.time;
	const idList<decalChunk_s *> &chunks = decals->chain->chunks;
	for ( int c = 0; c < chunks.Num(); c++ ) {
		decalChunk_s &chunk = *chunks[c];
		if ( time - chunk.oldestStartTime > chunk.material->GetDecalInfo().stayTime ) {
			for ( int i = 0; i < chunk.numLinks; i++ ) {
				chunk.links[i]->UpdateFade( time );
			}
		}
		if ( !r_keepDecals.GetBool() ) {
			chunk.DropKept();
		} else if ( chunk.numKept < chunk.numLinks && uploads < KEEP_DECALS_PER_FRAME && tr.frameCount - chunk.fadedFrame >= KEEP_DECALS_AFTER
				&& ( chunk.numLinks - chunk.numKept > MAX_LOOSE_LINKS || tr.frameCount - chunk.changedFrame >= KEEP_DECALS_AFTER ) ) {
			// the newest one still fills up, unless nothing happens here any more
			const int end = tr.frameCount - chunk.changedFrame >= KEEP_DECALS_AFTER ? chunk.numLinks : chunk.numLinks - 1;
			chunk.DropKept();
			chunk.kept = DrawLinks( chunk, 0, end, true, space );
			chunk.numKept = end;
			uploads++;
		}
		if ( chunk.kept ) {
			AddDrawSurf( chunk.kept, true, chunk.material, space );
		}
		if ( chunk.numKept < chunk.numLinks ) {
			DrawLinks( chunk, chunk.numKept, chunk.numLinks, false, space );
		}
	}
}
// End of Code Modification - Kept Decals

/*
====================
idRenderModelDecal::ReadFromDemoFile
====================
*/
void idRenderModelDecal::ReadFromDemoFile( idDemoFile *f ) {
	// FIXME: implement
}

/*
====================
idRenderModelDecal::WriteToDemoFile
====================
*/
void idRenderModelDecal::WriteToDemoFile( idDemoFile *f ) const {
	// FIXME: implement
}
