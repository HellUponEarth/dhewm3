/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	Poses animated models on the graphics card, see GpuSkinning.h.

	Can this model be posed there:		R_MD5_GpuMaterial, R_MD5_AllowGpuPoses
	Handing a pose over:				R_MD5_PoseOnGpu, then Vulkan/vk_skin.cpp
	Somebody needs the vertexes here:	R_MD5_PoseOnCpu
	Elbows that keep their volume:		md5Pose_t::skin, see r_jointBlend in Model_md5.cpp. Every way to pose a vertex adds
										the same offset: skin.comp, R_MD5_PoseOnCpu, R_MD5_PosedVertex
	Hits:								R_MD5_TraceMesh tests groups of triangles by their joints' boxes first

===============================================================================
*/

#include <algorithm>
#if defined( __SSE2__ ) || defined( _M_X64 )
	#include <emmintrin.h>
#endif
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/GpuSkinning.h"

// the front end's half, see GpuSkinning.h

idCVar r_vkGpuSkinning( "r_vkGpuSkinning", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"pose animated models in a compute shader (Vulkan). 0 = the original skinning on the CPU" );

// Cost: three more numbers per vertex in the mesh pool (a tenth more), one more loop over the triangles around each vertex
// in skin.comp, and a few folds worked out per pixel of skin that is pressed together (shaders/skin_wrinkles.glsl).
// With 0 the meshes are packed without the numbers and neither shader does any of it.
idCVar r_vkSkinWrinkles( "r_vkSkinWrinkles", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"skin folds where an animation presses it together and tightens where it is stretched: faces, necks, elbows, knees, of people and "
	"monsters. Needs r_vkGpuSkinning 1. 0 = off, the former picture" );

// a mesh is packed once it was drawn this often: carved bodies get new meshes with every hit
const int GPUSKIN_MIN_USES = 3;
// packing 50,000 triangles takes about a millisecond, so a new room full of monsters is spread over frames
const int GPUSKIN_VERTS_PER_FRAME = 40000;

struct gpuMeshEntry_t {
	std::shared_ptr<md5GpuMesh_t>	mesh;
	int								uses;
};

// by deform info: carved copies of a model share it with the meshes that have no hole
static std::unordered_map<const deformInfo_t *, gpuMeshEntry_t>	gpuMeshes;
static std::mutex		gpuMeshLock;		// models may be freed by another thread
static std::mutex		cpuPoseLock;		// the front end and the render thread can want the same pose
static bool				gpuPosesAllowed;
static int				packFrame = -1;
static int				packedVerts;

static std::atomic<uint32_t>	gpuMeshIds( 0 );

/*
====================
md5GpuMesh_t::md5GpuMesh_t
====================
*/
md5GpuMesh_t::md5GpuMesh_t() {
	id = ++gpuMeshIds;
	numVerts = 0;
	dominant = false;
	usable = false;
	vertexOffset = weightOffset = triangleOffset = indexOffset = 0;
	wrinkleOffset = 0;
	weightError = 0.0f;
	traceReady = false;
	poolFirst = poolCount = 0;
	generation = 0;
}

/*
====================
md5GpuMesh_t::~md5GpuMesh_t
====================
*/
md5GpuMesh_t::~md5GpuMesh_t() {
	VK_Skin_FreeMesh( this );
}

/*
====================
R_MD5_AllowGpuPoses

	Only the snapshots of render entities are left without vertexes. The game instantiates models for itself
	too (ragdolls, collision bounds) and reads their vertexes at once.
====================
*/
void R_MD5_AllowGpuPoses( bool allow ) {
	gpuPosesAllowed = allow;
}

/*
====================
R_FloatBits
====================
*/
static uint32_t R_FloatBits( float f ) {
	uint32_t u;
	memcpy( &u, &f, sizeof( u ) );
	return u;
}

/*
====================
R_BlendReach

	How far joint blending moves this vertex at most. A vertex between two bones is a point on a sphere around
	the joint between them, and so is the place either bone alone would carry it to: blending moves it along the sphere
	instead of along the line between the two, never further from that line than the radius. The joint is the origin of the
	bone further from the root, and parents come before their children in the list of joints. With three bones the
	spheres add up: measured at most 2.4 times the larger radius, for any pose.
====================
*/
static float R_BlendReach( const idVec4 *weights, const int *weightIndex, int first, int count ) {
	int base = -1;
	for ( int i = first; i < first + count; i++ ) {
		if ( weights[i].w > 1e-6f && ( base < 0 || weightIndex[i * 2] < weightIndex[base * 2] ) ) {
			base = i;
		}
	}
	float reach = 0.0f;
	int others = 0;
	for ( int i = first; i < first + count && base >= 0; i++ ) {
		if ( weights[i].w > 1e-6f && weightIndex[i * 2] != weightIndex[base * 2] ) {
			reach = Max( reach, weights[i].ToVec3().Length() / weights[i].w );
			others++;
		}
	}
	return others > 1 ? reach * 3.0f : reach;
}

/*
====================
R_AddBoxVertex

	What a vertex with these weights adds to the box of one of its joints
====================
*/
static void R_AddBoxVertex( md5GpuMesh_t::jointBox_t &box, const idVec4 *weights, const int *weightIndex, int first, int count, int weight, float reach ) {
	box.bounds.AddPoint( weights[weight].ToVec3() * ( 1.0f / weights[weight].w ) );
	box.reach = Max( box.reach, reach );
	for ( int i = first; i < first + count && box.numPartners >= 0; i++ ) {
		const int joint = weightIndex[i * 2] / (int)sizeof( idJointMat );
		if ( weights[i].w <= 1e-6f || joint == box.joint ) {
			continue;
		}
		int p = 0;
		while ( p < box.numPartners && box.partners[p] != joint ) {
			p++;
		}
		if ( p < box.numPartners ) {
			continue;
		}
		if ( box.numPartners == MD5_BOX_PARTNERS ) {
			box.numPartners = -1;
		} else {
			box.partners[box.numPartners++] = joint;
		}
	}
}

/*
====================
R_BoxReach

	For this pose. The reach is for a joint turned half way round against the one next to it, and an elbow rarely
	bends that far: the distance between the sphere and the line grows with 1 - cos( half the angle ), which is
	what the two quaternions tell. A tenth of the reach at 50 degrees, a third at 90.
====================
*/
static inline float R_BoxReach( const md5GpuMesh_t::jointBox_t &box, const md5Skin_t *skin, const float jointBlend ) {
	if ( !skin || box.reach == 0.0f ) {
		return 0.0f;
	}
	float apart = box.numPartners < 0 ? 1.0f : 0.0f;
	const idVec4 &real = ( *skin )[box.joint].real;
	for ( int i = 0; i < box.numPartners; i++ ) {
		apart = Max( apart, 1.0f - idMath::Fabs( real * ( *skin )[ box.partners[i] ].real ) );
	}
	return box.reach * jointBlend * apart * 1.02f;
}

/*
====================
R_MD5_WantsWrinkles

	The mesh is to be packed with the rest lengths of its skin
====================
*/
static bool R_MD5_WantsWrinkles( const deformInfo_t *deform ) {
	return r_vkSkinWrinkles.GetBool() && deform->restMetric != NULL && deform->dominantTris == NULL;
}

/*
====================
R_PackGpuMesh

	Everything skin.comp needs, so that it can do what TransformVerts() and R_DeriveTangents() do: the normals still
	come from the posed triangles, not from rotated normals of the bind pose, and look the same as before.
====================
*/
static void R_PackGpuMesh( md5GpuMesh_t &mesh, const deformInfo_t *deform, const idVec4 *weights, const int *weightIndex,
		int numWeights, const idVec2 *texCoords ) {
	const int numSource = deform->numSourceVerts;
	const int numVerts = deform->numOutputVerts;
	mesh.numVerts = numVerts;
	mesh.dominant = deform->dominantTris != NULL;
	mesh.usable = false;
	if ( numWeights >= ( 1 << 24 ) || numVerts < numSource ) {
		return;
	}

	// the weights of each vertex; a mirrored vertex uses those of the one it was split from
	mesh.vertexWeights.assign( numVerts, 0 );
	int w = 0;
	for ( int v = 0; v < numSource; v++ ) {
		const int first = w;
		float sum = 0.0f;
		do {
			if ( w >= numWeights || weights[w].w < 0.0f ) {
				return;		// a negative weight would leave the joints' boxes
			}
			sum += weights[w].w;
		} while ( weightIndex[2 * w++ + 1] == 0 );
		if ( w - first > 255 ) {
			return;
		}
		mesh.vertexWeights[v] = ( (uint32_t)first << 8 ) | (uint32_t)( w - first );
		mesh.weightError = Max( mesh.weightError, idMath::Fabs( sum - 1.0f ) );
	}
	if ( mesh.weightError > 0.05f ) {
		return;
	}
	const int firstMirrored = numVerts - deform->numMirroredVerts;
	std::vector<int> source( numVerts );
	for ( int v = 0; v < numVerts; v++ ) {
		source[v] = v < firstMirrored ? v : deform->mirroredVerts[v - firstMirrored];
		if ( source[v] < 0 || source[v] >= numSource ) {
			return;
		}
		mesh.vertexWeights[v] = mesh.vertexWeights[source[v]];
	}

	// boxes for the bounds
	std::unordered_map<int, md5GpuMesh_t::jointBox_t> boxes;
	for ( int v = 0; v < numSource; v++ ) {
		const int first = (int)( mesh.vertexWeights[v] >> 8 ), count = (int)( mesh.vertexWeights[v] & 255 );
		const float reach = R_BlendReach( weights, weightIndex, first, count );
		for ( int i = first; i < first + count; i++ ) {
			if ( weights[i].w <= 1e-6f ) {
				continue;
			}
			const int joint = weightIndex[i * 2] / (int)sizeof( idJointMat );
			std::unordered_map<int, md5GpuMesh_t::jointBox_t>::iterator it = boxes.find( joint );
			if ( it == boxes.end() ) {
				md5GpuMesh_t::jointBox_t empty;
				empty.joint = joint;
				empty.bounds.Clear();
				empty.reach = 0.0f;
				empty.numPartners = 0;
				it = boxes.insert( std::make_pair( joint, empty ) ).first;
			}
			R_AddBoxVertex( it->second, weights, weightIndex, first, count, i, reach );
		}
	}
	mesh.jointBoxes.clear();
	for ( std::unordered_map<int, md5GpuMesh_t::jointBox_t>::const_iterator it = boxes.begin(); it != boxes.end(); ++it ) {
		mesh.jointBoxes.push_back( it->second );
	}

	const int stride = mesh.dominant ? 8 : 6;
	const int numIndexes = deform->numIndexes;

	mesh.vertexOffset = 0;
	mesh.weightOffset = (uint32_t)( numVerts * stride );
	mesh.triangleOffset = mesh.weightOffset + (uint32_t)numWeights * 5;
	mesh.indexOffset = mesh.triangleOffset + ( mesh.dominant ? 0 : (uint32_t)numIndexes );
	uint32_t numWords = mesh.indexOffset + ( mesh.dominant ? 0 : (uint32_t)numIndexes );
	if ( R_MD5_WantsWrinkles( deform ) ) {
		mesh.wrinkleOffset = numWords;
		numWords += (uint32_t)numVerts * 3;
	}
	mesh.words.assign( numWords, 0 );
	uint32_t *out = mesh.words.data();
	if ( mesh.wrinkleOffset != 0 ) {
		memcpy( out + mesh.wrinkleOffset, deform->restMetric, (size_t)numVerts * 3 * sizeof( float ) );
	}

	for ( int v = 0; v < numVerts; v++ ) {
		uint32_t *o = out + v * stride;
		o[0] = R_FloatBits( texCoords[source[v]].x );
		o[1] = R_FloatBits( texCoords[source[v]].y );
		o[2] = mesh.vertexWeights[v];
		if ( mesh.dominant ) {
			const dominantTri_t &dt = deform->dominantTris[v];
			o[3] = (uint32_t)dt.v2;
			o[4] = (uint32_t)dt.v3;
			for ( int i = 0; i < 3; i++ ) {
				o[5 + i] = R_FloatBits( dt.normalizationScale[i] );
			}
		} else {
			o[5] = 0xffffffffu;
		}
	}
	for ( int i = 0; i < numWeights; i++ ) {
		uint32_t *o = out + mesh.weightOffset + i * 5;
		for ( int j = 0; j < 4; j++ ) {
			o[j] = R_FloatBits( weights[i][j] );
		}
		o[4] = (uint32_t)( weightIndex[i * 2] / (int)sizeof( idJointMat ) );
	}
	if ( !mesh.dominant ) {
		// the triangles around each vertex
		std::vector<uint32_t> next( numVerts + 1, 0 );
		for ( int i = 0; i < numIndexes; i++ ) {
			out[mesh.indexOffset + i] = (uint32_t)deform->indexes[i];
			next[deform->indexes[i] + 1]++;
		}
		for ( int v = 0; v < numVerts; v++ ) {
			out[v * stride + 4] = next[v + 1];
			next[v + 1] += next[v];
			out[v * stride + 3] = next[v];
		}
		for ( int i = 0; i < numIndexes; i++ ) {
			out[mesh.triangleOffset + next[deform->indexes[i]]++] = (uint32_t)( i / 3 );
		}
		// A vertex at the same place as another adds that one's triangles to its normal. R_DeriveTangents() goes
		// through the pairs in order, so the second of a pair ends up with the normal of its last partner.
		for ( int i = 0; i < deform->numDupVerts; i++ ) {
			const int a = deform->dupVerts[i * 2 + 0], b = deform->dupVerts[i * 2 + 1];
			out[a * stride + 5] = (uint32_t)b;
			out[b * stride + 5] = (uint32_t)a;
		}
	}
	mesh.usable = true;
}

/*
====================
R_MD5_GpuMaterial
====================
*/
static bool R_MD5_GpuMaterial( const idMaterial *shader ) {
	// only what goes through the visibility buffer; the other kinds are cut up or drawn from the CPU's vertexes
	return shader->IsDrawn() && ( shader->Coverage() == MC_OPAQUE || shader->Coverage() == MC_PERFORATED )
		&& shader->Deform() == DFRM_NONE && !shader->HasGui() && !shader->HasSubview() && shader->GetGpuDeform() == GPUDEFORM_NONE
		&& shader->Texgen() != TG_SKYBOX_CUBE && shader->Texgen() != TG_WOBBLESKY_CUBE;
}

/*
====================
R_FindGpuMesh
====================
*/
static std::shared_ptr<md5GpuMesh_t> R_FindGpuMesh( const deformInfo_t *deform, uint32_t generation, const idVec4 *weights,
		const int *weightIndex, int numWeights, const idVec2 *texCoords ) {
	std::lock_guard<std::mutex> guard( gpuMeshLock );
	std::unordered_map<const deformInfo_t *, gpuMeshEntry_t>::iterator it = gpuMeshes.find( deform );
	if ( it == gpuMeshes.end() ) {
		gpuMeshEntry_t entry;
		entry.uses = 0;
		it = gpuMeshes.insert( std::make_pair( deform, entry ) ).first;
	}
	gpuMeshEntry_t &entry = it->second;
	if ( entry.uses < GPUSKIN_MIN_USES ) {
		entry.uses++;
		return std::shared_ptr<md5GpuMesh_t>();
	}
	// packed for a renderer that was restarted since: the words are gone
	if ( entry.mesh && entry.mesh->usable && entry.mesh->generation != 0 && entry.mesh->generation != generation ) {
		entry.mesh.reset();
	}
	// r_vkSkinWrinkles was switched on since: packed again, with the rest lengths. The poses in use keep the old one alive
	if ( entry.mesh && entry.mesh->usable && entry.mesh->wrinkleOffset == 0 && R_MD5_WantsWrinkles( deform ) ) {
		entry.mesh.reset();
	}
	if ( !entry.mesh ) {
		if ( packFrame != tr.frameCount ) {
			packFrame = tr.frameCount;
			packedVerts = 0;
		}
		if ( packedVerts > 0 && packedVerts + deform->numOutputVerts > GPUSKIN_VERTS_PER_FRAME ) {
			return std::shared_ptr<md5GpuMesh_t>();
		}
		packedVerts += deform->numOutputVerts;
		entry.mesh = std::make_shared<md5GpuMesh_t>();
		R_PackGpuMesh( *entry.mesh, deform, weights, weightIndex, numWeights, texCoords );
	}
	return entry.mesh->usable ? entry.mesh : std::shared_ptr<md5GpuMesh_t>();
}

/*
====================
R_MD5_ForgetDeformInfo
====================
*/
void R_MD5_ForgetDeformInfo( const deformInfo_t *deform ) {
	std::shared_ptr<md5GpuMesh_t> last;		// freed after the lock
	std::lock_guard<std::mutex> guard( gpuMeshLock );
	std::unordered_map<const deformInfo_t *, gpuMeshEntry_t>::iterator it = gpuMeshes.find( deform );
	if ( it != gpuMeshes.end() ) {
		last = it->second.mesh;
		gpuMeshes.erase( it );
	}
}

/*
====================
R_MD5_GpuMesh
====================
*/
std::shared_ptr<md5GpuMesh_t> R_MD5_GpuMesh( const deformInfo_t *deform, const idMaterial *shader, const idVec4 *weights,
		const int *weightIndex, int numWeights, const idVec2 *texCoords ) {
	const uint32_t generation = VK_Skin_Generation();
	if ( !gpuPosesAllowed || generation == 0 || !r_vkGpuSkinning.GetBool() || r_checkBounds.GetBool() || !R_MD5_GpuMaterial( shader ) ) {
		return std::shared_ptr<md5GpuMesh_t>();
	}
	return R_FindGpuMesh( deform, generation, weights, weightIndex, numWeights, texCoords );
}

/*
====================
R_AddJointBox

	The box of a joint's weights in the space of the model
====================
*/
static inline void R_AddJointBox( idBounds &bounds, const md5GpuMesh_t::jointBox_t &box, const idJointMat *joints, const float scale,
		const float reach ) {
	const idVec3 center = box.bounds.GetCenter() * scale;
	const idVec3 extents = ( box.bounds[1] - box.bounds[0] ) * ( 0.5f * idMath::Fabs( scale ) );
	const float *m = joints[box.joint].ToFloatPtr();
	idVec3 c, e;
	for ( int r = 0; r < 3; r++ ) {
		c[r] = m[r * 4 + 0] * center[0] + m[r * 4 + 1] * center[1] + m[r * 4 + 2] * center[2] + m[r * 4 + 3];
		e[r] = idMath::Fabs( m[r * 4 + 0] ) * extents[0] + idMath::Fabs( m[r * 4 + 1] ) * extents[1] + idMath::Fabs( m[r * 4 + 2] ) * extents[2] + reach;
	}
	bounds.AddPoint( c - e );
	bounds.AddPoint( c + e );
}

/*
====================
R_JointBoxBounds

	All boxes of a group. The callers leave room for rounding
====================
*/
static void R_JointBoxBounds( idBounds &bounds, const md5GpuMesh_t::jointBox_t *boxes, uint32_t numBoxes, const idJointMat *joints, const float scale,
		const md5Skin_t *skin, const float jointBlend ) {
#if defined( __SSE2__ ) || defined( _M_X64 )
	__m128 mins = _mm_set1_ps( idMath::INFINITY ), maxs = _mm_set1_ps( -idMath::INFINITY );
	const __m128 absMask = _mm_castsi128_ps( _mm_set1_epi32( 0x7fffffff ) );
	const __m128 half = _mm_set1_ps( 0.5f * scale );
	for ( uint32_t b = 0; b < numBoxes; b++ ) {
		const idBounds &box = boxes[b].bounds;
		const __m128 lo = _mm_set_ps( 0.0f, box[0][2], box[0][1], box[0][0] );
		const __m128 hi = _mm_set_ps( 0.0f, box[1][2], box[1][1], box[1][0] );
		const __m128 center = _mm_mul_ps( _mm_add_ps( hi, lo ), half );
		const __m128 extents = _mm_and_ps( _mm_mul_ps( _mm_sub_ps( hi, lo ), half ), absMask );
		const float *m = joints[boxes[b].joint].ToFloatPtr();
		__m128 x = _mm_loadu_ps( m ), y = _mm_loadu_ps( m + 4 ), z = _mm_loadu_ps( m + 8 ), t = _mm_setzero_ps();
		_MM_TRANSPOSE4_PS( x, y, z, t );	// the columns, t = the translation
		const __m128 cx = _mm_shuffle_ps( center, center, _MM_SHUFFLE( 0, 0, 0, 0 ) );
		const __m128 cy = _mm_shuffle_ps( center, center, _MM_SHUFFLE( 1, 1, 1, 1 ) );
		const __m128 cz = _mm_shuffle_ps( center, center, _MM_SHUFFLE( 2, 2, 2, 2 ) );
		const __m128 ex = _mm_shuffle_ps( extents, extents, _MM_SHUFFLE( 0, 0, 0, 0 ) );
		const __m128 ey = _mm_shuffle_ps( extents, extents, _MM_SHUFFLE( 1, 1, 1, 1 ) );
		const __m128 ez = _mm_shuffle_ps( extents, extents, _MM_SHUFFLE( 2, 2, 2, 2 ) );
		const __m128 c = _mm_add_ps( _mm_add_ps( _mm_mul_ps( x, cx ), _mm_mul_ps( y, cy ) ), _mm_add_ps( _mm_mul_ps( z, cz ), t ) );
		const __m128 e = _mm_add_ps( _mm_add_ps( _mm_add_ps( _mm_mul_ps( _mm_and_ps( x, absMask ), ex ), _mm_mul_ps( _mm_and_ps( y, absMask ), ey ) ),
			_mm_mul_ps( _mm_and_ps( z, absMask ), ez ) ), _mm_set1_ps( R_BoxReach( boxes[b], skin, jointBlend ) ) );
		mins = _mm_min_ps( mins, _mm_sub_ps( c, e ) );
		maxs = _mm_max_ps( maxs, _mm_add_ps( c, e ) );
	}
	float out[2][4];
	_mm_storeu_ps( out[0], mins );
	_mm_storeu_ps( out[1], maxs );
	bounds[0].Set( out[0][0], out[0][1], out[0][2] );
	bounds[1].Set( out[1][0], out[1][1], out[1][2] );
#else
	bounds.Clear();
	for ( uint32_t b = 0; b < numBoxes; b++ ) {
		R_AddJointBox( bounds, boxes[b], joints, scale, R_BoxReach( boxes[b], skin, jointBlend ) );
	}
#endif
}

/*
====================
R_TraceBox

	The box of this joint in a group that starts at firstBox
====================
*/
static md5GpuMesh_t::jointBox_t &R_TraceBox( std::vector<md5GpuMesh_t::jointBox_t> &boxes, size_t firstBox, int joint ) {
	size_t b = firstBox;
	while ( b < boxes.size() && boxes[b].joint != joint ) {
		b++;
	}
	if ( b == boxes.size() ) {
		md5GpuMesh_t::jointBox_t box;
		box.joint = joint;
		box.bounds.Clear();
		box.reach = 0.0f;
		box.numPartners = 0;
		boxes.push_back( box );
	}
	return boxes[b];
}

/*
====================
R_SpreadBits
====================
*/
static uint32_t R_SpreadBits( uint32_t v ) {	// 10 bits, two zeros between them
	v = ( v | ( v << 16 ) ) & 0x030000FF;
	v = ( v | ( v << 8 ) ) & 0x0300F00F;
	v = ( v | ( v << 4 ) ) & 0x030C30C3;
	v = ( v | ( v << 2 ) ) & 0x09249249;
	return v;
}

/*
====================
R_BuildTraceGroups

	Once per mesh, main thread. Triangles of the same joint that lie next to each other in the space of that joint stay
	together in every pose, which is what keeps the boxes small.
====================
*/
static void R_BuildTraceGroups( md5GpuMesh_t &mesh, const glIndex_t *indexes, int numIndexes, const idVec4 *weights, const int *weightIndex ) {
	mesh.traceReady = true;

	std::unordered_map<int, const idBounds *> jointBounds;
	for ( size_t i = 0; i < mesh.jointBoxes.size(); i++ ) {
		jointBounds[mesh.jointBoxes[i].joint] = &mesh.jointBoxes[i].bounds;
	}
	const int numTris = numIndexes / 3;
	std::vector<std::pair<uint64_t, int>> order( numTris );
	for ( int t = 0; t < numTris; t++ ) {
		const uint32_t range = mesh.vertexWeights[indexes[t * 3]];
		const int first = (int)( range >> 8 ), count = (int)( range & 255 );
		int best = first;
		for ( int j = first + 1; j < first + count; j++ ) {
			if ( weights[j].w > weights[best].w ) {
				best = j;
			}
		}
		const int joint = weightIndex[best * 2] / (int)sizeof( idJointMat );
		uint32_t code = 0;
		const std::unordered_map<int, const idBounds *>::const_iterator it = jointBounds.find( joint );
		if ( it != jointBounds.end() && weights[best].w > 1e-6f ) {
			const idVec3 offset = weights[best].ToVec3() * ( 1.0f / weights[best].w );
			const idBounds &b = *it->second;
			float size = 0.001f;	// the same scale in all directions keeps the groups round
			for ( int k = 0; k < 3; k++ ) {
				size = Max( size, b[1][k] - b[0][k] );
			}
			for ( int k = 0; k < 3; k++ ) {
				code |= R_SpreadBits( (uint32_t)idMath::ClampFloat( 0.0f, 1023.0f, ( offset[k] - b[0][k] ) / size * 1023.0f ) ) << k;
			}
		}
		order[t] = std::make_pair( ( (uint64_t)joint << 32 ) | code, t * 3 );
	}
	std::sort( order.begin(), order.end() );

	mesh.traceTris.resize( numTris );
	mesh.traceCorners.resize( numTris * 3 );
	for ( int firstTri = 0; firstTri < numTris; ) {
		md5GpuMesh_t::traceGroup_t group;
		group.firstTri = (uint32_t)firstTri;
		group.firstBox = (uint32_t)mesh.traceBoxes.size();
		group.firstVert = (uint32_t)mesh.traceVerts.size();
		// a group ends with its joint, a box over two joints that move apart would be large
		int t = firstTri;
		for ( ; t < numTris && t < firstTri + MD5_TRACE_GROUP && ( order[t].first >> 32 ) == ( order[firstTri].first >> 32 ); t++ ) {
			mesh.traceTris[t] = order[t].second;
			for ( int k = 0; k < 3; k++ ) {
				const int v = indexes[order[t].second + k];
				size_t c = group.firstVert;
				while ( c < mesh.traceVerts.size() && mesh.traceVerts[c] != v ) {
					c++;
				}
				if ( c == mesh.traceVerts.size() ) {
					mesh.traceVerts.push_back( v );
					const uint32_t range = mesh.vertexWeights[v];
					const int first = (int)( range >> 8 ), count = (int)( range & 255 );
					const float reach = R_BlendReach( weights, weightIndex, first, count );
					for ( int j = first; j < first + count; j++ ) {
						if ( weights[j].w > 1e-6f ) {
							R_AddBoxVertex( R_TraceBox( mesh.traceBoxes, group.firstBox, weightIndex[j * 2] / (int)sizeof( idJointMat ) ),
								weights, weightIndex, first, count, j, reach );
						}
					}
				}
				mesh.traceCorners[t * 3 + k] = (uint8_t)( c - group.firstVert );
			}
		}
		group.numTris = (uint32_t)( t - firstTri );
		group.numBoxes = (uint32_t)mesh.traceBoxes.size() - group.firstBox;
		group.numVerts = (uint32_t)mesh.traceVerts.size() - group.firstVert;
		mesh.traceGroups.push_back( group );
		firstTri = t;
	}
	const size_t numGroups = mesh.traceGroups.size();
	const size_t groupsPerParent = 12;
	for ( size_t g = 0; g < numGroups; g += groupsPerParent ) {
		md5GpuMesh_t::traceGroup_t parent;
		memset( &parent, 0, sizeof( parent ) );
		parent.firstTri = (uint32_t)g;
		parent.numTris = (uint32_t)( Min( g + groupsPerParent, numGroups ) - g );
		parent.firstBox = (uint32_t)mesh.traceBoxes.size();
		for ( size_t i = g; i < g + parent.numTris; i++ ) {
			const md5GpuMesh_t::traceGroup_t group = mesh.traceGroups[i];
			for ( uint32_t b = group.firstBox; b < group.firstBox + group.numBoxes; b++ ) {
				const md5GpuMesh_t::jointBox_t box = mesh.traceBoxes[b];
				md5GpuMesh_t::jointBox_t &all = R_TraceBox( mesh.traceBoxes, parent.firstBox, box.joint );
				all.bounds.AddBounds( box.bounds );
				all.reach = Max( all.reach, box.reach );
				// the partners of all groups rarely fit, and a parent is only a first look
				all.numPartners = -1;
			}
		}
		parent.numBoxes = (uint32_t)mesh.traceBoxes.size() - parent.firstBox;
		mesh.traceParents.push_back( parent );
	}
}

/*
====================
md5TraceCache_t::Reset
====================
*/
void md5TraceCache_t::Reset( const md5GpuMesh_t &mesh ) {
	idBounds none;
	none.Clear();
	bounds.assign( mesh.traceParents.size() + mesh.traceGroups.size(), none );
	firstVert.assign( mesh.traceGroups.size(), -1 );
	verts.clear();
}

/*
====================
R_TraceGroupHit
====================
*/
static inline bool R_TraceGroupHit( const md5GpuMesh_t &mesh, const md5GpuMesh_t::traceGroup_t &group, idBounds &bounds, const idJointMat *joints,
		float scale, const md5Skin_t *skin, float jointBlend, float margin, const idVec3 &start, const idVec3 &end, float &fraction ) {
	if ( bounds[0][0] > bounds[1][0] ) {
		R_JointBoxBounds( bounds, mesh.traceBoxes.data() + group.firstBox, group.numBoxes, joints, scale, skin, jointBlend );
	}
	const idBounds wide = bounds.Expand( margin );
	if ( !wide.LineIntersection( start, end ) ) {
		return false;
	}
	// where the line enters the box
	fraction = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		const float dir = end[i] - start[i];
		if ( idMath::Fabs( dir ) > 1e-3f ) {
			fraction = Max( fraction, ( ( dir > 0.0f ? wide[0][i] : wide[1][i] ) - start[i] ) / dir );
		}
	}
	return true;
}

/*
====================
R_MD5_TraceVerts
====================
*/
const float *R_MD5_TraceVerts( const srfTriangles_t *tri, md5TraceCache_t &cache, int groupNum ) {
	int &first = cache.firstVert[groupNum];
	if ( first < 0 ) {
		const md5GpuMesh_t &mesh = *tri->pose->mesh;
		const md5GpuMesh_t::traceGroup_t &group = mesh.traceGroups[groupNum];
		const uint32_t row = ( group.numVerts + 3 ) & ~3u;
		first = (int)cache.verts.size();
		cache.verts.resize( first + row * 3 );
		float *out = cache.verts.data() + first;
		for ( uint32_t i = 0; i < row; i++ ) {
			const idVec3 v = R_MD5_PosedVertex( tri, mesh.traceVerts[group.firstVert + Min( i, group.numVerts - 1 )] );
			out[i] = v.x;
			out[row + i] = v.y;
			out[row * 2 + i] = v.z;
		}
	}
	return cache.verts.data() + first;
}

/*
====================
R_MD5_TraceGroups
====================
*/
bool R_MD5_TraceGroups( const srfTriangles_t *tri, const idVec3 &start, const idVec3 &end, float radius, md5TraceCache_t &cache,
		std::vector<std::pair<float, int>> &groups ) {
	groups.clear();
	if ( !tri->pose ) {
		return false;
	}
	const md5Pose_t &pose = *tri->pose;
	const md5GpuMesh_t &mesh = *pose.mesh;
	// room for rounding, and for vertexes whose weights don't add up to 1 exactly, see R_MD5_PoseOnGpu()
	float reach = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		reach = Max( reach, Max( idMath::Fabs( tri->bounds[0][i] ), idMath::Fabs( tri->bounds[1][i] ) ) );
	}
	const float margin = radius + reach * mesh.weightError + 0.05f;
	if ( !tri->bounds.Expand( margin ).LineIntersection( start, end ) ) {
		return true;
	}
	if ( !mesh.traceReady ) {
		R_BuildTraceGroups( *pose.mesh, tri->indexes, tri->numIndexes, pose.weights, pose.weightIndex );
	}
	if ( cache.firstVert.size() != mesh.traceGroups.size() || &cache != pose.trace.get() ) {
		cache.Reset( mesh );
	}
	const float scale = pose.skinScale != 0.0f ? pose.skinScale : 1.0f;
	const idJointMat *joints = pose.joints.data();
	idBounds *groupBounds = cache.bounds.data() + mesh.traceParents.size();
	float fraction;
	for ( size_t p = 0; p < mesh.traceParents.size(); p++ ) {
		const md5GpuMesh_t::traceGroup_t &parent = mesh.traceParents[p];
		if ( !R_TraceGroupHit( mesh, parent, cache.bounds[p], joints, scale, pose.skin.get(), pose.jointBlend, margin, start, end, fraction ) ) {
			continue;
		}
		for ( uint32_t g = parent.firstTri; g < parent.firstTri + parent.numTris; g++ ) {
			if ( R_TraceGroupHit( mesh, mesh.traceGroups[g], groupBounds[g], joints, scale, pose.skin.get(), pose.jointBlend, margin, start, end, fraction ) ) {
				groups.push_back( std::make_pair( fraction, (int)g ) );
			}
		}
	}
	std::sort( groups.begin(), groups.end() );
	return true;
}

/*
====================
R_MD5_TraceMesh
====================
*/
std::shared_ptr<md5GpuMesh_t> R_MD5_TraceMesh( const deformInfo_t *deform, const idVec4 *weights, const int *weightIndex, int numWeights,
		const idVec2 *texCoords ) {
	const uint32_t generation = VK_Skin_Generation();
	if ( generation == 0 || !r_vkGpuSkinning.GetBool() ) {
		return std::shared_ptr<md5GpuMesh_t>();
	}
	return R_FindGpuMesh( deform, generation, weights, weightIndex, numWeights, texCoords );
}

/*
====================
R_MD5_PrepareMesh

	A torn body gets a new mesh with every hit, and the next shot at it had to pack that mesh and sort its triangles into
	groups on the main thread: 8 ms for a monster of 50,000 triangles. The thread that made the mesh does it instead.
====================
*/
void R_MD5_PrepareMesh( const deformInfo_t *deform, const idVec4 *weights, const int *weightIndex, int numWeights, const idVec2 *texCoords ) {
	if ( VK_Skin_Generation() == 0 || !r_vkGpuSkinning.GetBool() ) {
		return;
	}
	gpuMeshEntry_t entry;
	entry.uses = GPUSKIN_MIN_USES;
	entry.mesh = std::make_shared<md5GpuMesh_t>();
	R_PackGpuMesh( *entry.mesh, deform, weights, weightIndex, numWeights, texCoords );
	if ( entry.mesh->usable ) {
		R_BuildTraceGroups( *entry.mesh, deform->indexes, deform->numIndexes, weights, weightIndex );
	}
	std::lock_guard<std::mutex> guard( gpuMeshLock );
	gpuMeshes[deform] = entry;
}

/*
====================
R_MD5_PoseOnGpu
====================
*/
void R_MD5_PoseOnGpu( srfTriangles_t *tri, const std::shared_ptr<md5GpuMesh_t> &mesh, const deformInfo_t *deform,
		const idJointMat *joints, int numJoints, float skinScale, const idVec4 *weights, const int *weightIndex, int numWeights,
		const std::shared_ptr<const md5Skin_t> &skin, float jointBlend ) {
	if ( !tri->pose ) {
		tri->pose = new md5Pose_t;
	}
	md5Pose_t &pose = *tri->pose;
	pose.mesh = mesh;
	pose.joints.assign( joints, joints + numJoints );
	pose.skinScale = skinScale;
	pose.skin = skin;
	pose.jointBlend = skin ? jointBlend : 0.0f;
	pose.onCpu = false;
	pose.weights = weights;
	pose.weightIndex = weightIndex;
	pose.numWeights = numWeights;
	pose.numSourceVerts = deform->numSourceVerts;
	// made for the pose before
	if ( pose.trace ) {
		pose.trace->firstVert.clear();
	}

	// A vertex is a weighted average of points that each lie in the box of a joint, so the boxes contain it.
	// Somewhat larger than the exact bounds, and a hundred boxes instead of all vertexes.
	const float scale = skinScale != 0.0f ? skinScale : 1.0f;
	tri->bounds.Clear();
	for ( size_t i = 0; i < mesh->jointBoxes.size(); i++ ) {
		R_AddJointBox( tri->bounds, mesh->jointBoxes[i], joints, scale, R_BoxReach( mesh->jointBoxes[i], skin.get(), pose.jointBlend ) );	// shared
	}
	if ( mesh->weightError > 1e-4f ) {
		float reach = 0.0f;
		for ( int i = 0; i < 3; i++ ) {
			reach = Max( reach, Max( idMath::Fabs( tri->bounds[0][i] ), idMath::Fabs( tri->bounds[1][i] ) ) );
		}
		tri->bounds.ExpandSelf( reach * mesh->weightError );
	}
}

/*
====================
R_MD5_FreePose
====================
*/
void R_MD5_FreePose( srfTriangles_t *tri ) {
	delete tri->pose;
	tri->pose = NULL;
}

/*
====================
R_MD5_PoseOnCpu

	Brings tri->verts up to date, as idMD5Mesh::SkinSurfacesJob() does. Nothing to do for any other surface.
====================
*/
void R_MD5_PoseOnCpu( const srfTriangles_t *constTri ) {
	if ( !constTri || !constTri->pose || constTri->pose->onCpu ) {
		return;
	}
	std::lock_guard<std::mutex> guard( cpuPoseLock );
	srfTriangles_t *tri = const_cast<srfTriangles_t *>( constTri );
	md5Pose_t &pose = *tri->pose;
	if ( pose.onCpu ) {
		return;
	}
	const idVec4 *weights = pose.weights;
	idVec4 *scaled = NULL;
	if ( pose.skinScale != 0.0f ) {
		scaled = (idVec4 *)Mem_Alloc16( pose.numWeights * sizeof( idVec4 ) );
		for ( int i = 0; i < pose.numWeights; i++ ) {
			scaled[i].ToVec3() = pose.weights[i].ToVec3() * pose.skinScale;
			scaled[i].w = pose.weights[i].w;
		}
		weights = scaled;
	}
	// the SIMD code wants aligned joints, which a vector does not promise
	idJointMat *joints = (idJointMat *)Mem_Alloc16( (int)( pose.joints.size() * sizeof( idJointMat ) ) );
	memcpy( (void *)joints, pose.joints.data(), pose.joints.size() * sizeof( idJointMat ) );
	SIMDProcessor->TransformVerts( tri->verts, pose.numSourceVerts, joints, weights, pose.weightIndex, pose.numWeights );
	if ( pose.skin ) {
		R_MD5_BlendJoints( tri->verts, pose.numSourceVerts, joints, pose.skin->data(), pose.jointBlend, pose.weights, pose.weightIndex );
	}
	Mem_Free16( joints );
	if ( scaled ) {
		Mem_Free16( scaled );
	}
	const int base = tri->numVerts - tri->numMirroredVerts;
	for ( int i = 0; i < tri->numMirroredVerts; i++ ) {
		tri->verts[base + i] = tri->verts[tri->mirroredVerts[i]];
	}
	// no allocations and no counters: this may be the render thread
	R_DeriveTangents( tri, false, false );
	pose.onCpu = true;
}

/*
====================
R_MD5_PosedVertex

	One vertex of the pose, for overlays
====================
*/
idVec3 R_MD5_PosedVertex( const srfTriangles_t *tri, int vertexNum ) {
	if ( !tri->pose || tri->pose->onCpu ) {
		return tri->verts[vertexNum].xyz;
	}
	const md5Pose_t &pose = *tri->pose;
	const uint32_t range = pose.mesh->vertexWeights[vertexNum];
	const int first = (int)( range >> 8 ), count = (int)( range & 255 );
	const float scale = pose.skinScale != 0.0f ? pose.skinScale : 1.0f;
#if defined( __SSE2__ ) || defined( _M_X64 )
	// a trace poses thousands of vertexes. The additions are in the order of the
	// code below, so the result is the same to the last bit.
	__m128 total = _mm_setzero_ps();
	const __m128 scales = _mm_set_ps( 1.0f, scale, scale, scale );
	for ( int i = first; i < first + count; i++ ) {
		const float *m = pose.joints.data()[pose.weightIndex[i * 2] / (int)sizeof( idJointMat )].ToFloatPtr();
		const __m128 w = _mm_mul_ps( _mm_loadu_ps( pose.weights[i].ToFloatPtr() ), scales );
		__m128 x = _mm_mul_ps( _mm_loadu_ps( m ), w );
		__m128 y = _mm_mul_ps( _mm_loadu_ps( m + 4 ), w );
		__m128 z = _mm_mul_ps( _mm_loadu_ps( m + 8 ), w );
		__m128 none = _mm_setzero_ps();
		_MM_TRANSPOSE4_PS( x, y, z, none );
		total = _mm_add_ps( total, _mm_add_ps( _mm_add_ps( _mm_add_ps( x, y ), z ), none ) );
	}
	float out[4];
	_mm_storeu_ps( out, total );
	idVec3 sum( out[0], out[1], out[2] );
#else
	idVec3 sum = vec3_origin;
	for ( int i = first; i < first + count; i++ ) {
		idVec4 weight = pose.weights[i];
		weight.x *= scale;
		weight.y *= scale;
		weight.z *= scale;
		sum += pose.joints[pose.weightIndex[i * 2] / (int)sizeof( idJointMat )] * weight;
	}
#endif
	if ( pose.skin && count > 1 ) {
		sum += pose.jointBlend * idJointDualQuat::BlendOffset( pose.skin->data(), pose.joints.data(), pose.weights + first, pose.weightIndex + first * 2, count );
	}
	return sum;
}
