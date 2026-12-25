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

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/GpuSkinning.h"

// Code Modification - GPU Skinning: the front end's half, see GpuSkinning.h

idCVar r_vkGpuSkinning( "r_vkGpuSkinning", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"pose animated models in a compute shader (Vulkan). 0 = the original skinning on the CPU" );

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

static std::atomic<uint32_t>	gpuMeshIds( 0 );	// Code Modification - Monster Crowds

md5GpuMesh_t::md5GpuMesh_t() {
	id = ++gpuMeshIds;	// Code Modification - Monster Crowds
	numVerts = 0;
	dominant = false;
	usable = false;
	vertexOffset = weightOffset = triangleOffset = indexOffset = 0;
	weightError = 0.0f;
	poolFirst = poolCount = 0;
	generation = 0;
}

md5GpuMesh_t::~md5GpuMesh_t() {
	VK_Skin_FreeMesh( this );
}

// Only the snapshots of render entities are left without vertexes. The game instantiates models for itself
// too (ragdolls, collision bounds) and reads their vertexes at once.
void R_MD5_AllowGpuPoses( bool allow ) {
	gpuPosesAllowed = allow;
}

static uint32_t R_FloatBits( float f ) {
	uint32_t u;
	memcpy( &u, &f, sizeof( u ) );
	return u;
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
	std::unordered_map<int, idBounds> boxes;
	for ( int i = 0; i < numWeights; i++ ) {
		if ( weights[i].w <= 1e-6f ) {
			continue;
		}
		const int joint = weightIndex[i * 2] / (int)sizeof( idJointMat );
		std::unordered_map<int, idBounds>::iterator it = boxes.find( joint );
		if ( it == boxes.end() ) {
			idBounds empty;
			empty.Clear();
			it = boxes.insert( std::make_pair( joint, empty ) ).first;
		}
		it->second.AddPoint( weights[i].ToVec3() * ( 1.0f / weights[i].w ) );
	}
	mesh.jointBoxes.clear();
	for ( std::unordered_map<int, idBounds>::const_iterator it = boxes.begin(); it != boxes.end(); ++it ) {
		md5GpuMesh_t::jointBox_t box;
		box.joint = it->first;
		box.bounds = it->second;
		mesh.jointBoxes.push_back( box );
	}

	const int stride = mesh.dominant ? 8 : 6;
	const int numIndexes = deform->numIndexes;
	mesh.vertexOffset = 0;
	mesh.weightOffset = (uint32_t)( numVerts * stride );
	mesh.triangleOffset = mesh.weightOffset + (uint32_t)numWeights * 5;
	mesh.indexOffset = mesh.triangleOffset + ( mesh.dominant ? 0 : (uint32_t)numIndexes );
	mesh.words.assign( mesh.indexOffset + ( mesh.dominant ? 0 : (uint32_t)numIndexes ), 0 );
	uint32_t *out = mesh.words.data();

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

static bool R_MD5_GpuMaterial( const idMaterial *shader ) {
	// only what goes through the visibility buffer; the other kinds are cut up or drawn from the CPU's vertexes
	return shader->IsDrawn() && ( shader->Coverage() == MC_OPAQUE || shader->Coverage() == MC_PERFORATED )
		&& shader->Deform() == DFRM_NONE && !shader->HasGui() && !shader->HasSubview() && shader->GetGpuDeform() == GPUDEFORM_NONE
		&& shader->Texgen() != TG_SKYBOX_CUBE && shader->Texgen() != TG_WOBBLESKY_CUBE;
}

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

void R_MD5_ForgetDeformInfo( const deformInfo_t *deform ) {
	std::shared_ptr<md5GpuMesh_t> last;		// freed after the lock
	std::lock_guard<std::mutex> guard( gpuMeshLock );
	std::unordered_map<const deformInfo_t *, gpuMeshEntry_t>::iterator it = gpuMeshes.find( deform );
	if ( it != gpuMeshes.end() ) {
		last = it->second.mesh;
		gpuMeshes.erase( it );
	}
}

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
R_MD5_PoseOnGpu
====================
*/
void R_MD5_PoseOnGpu( srfTriangles_t *tri, const std::shared_ptr<md5GpuMesh_t> &mesh, const deformInfo_t *deform,
		const idJointMat *joints, int numJoints, float skinScale, const idVec4 *weights, const int *weightIndex, int numWeights ) {
	if ( !tri->pose ) {
		tri->pose = new md5Pose_t;
	}
	md5Pose_t &pose = *tri->pose;
	pose.mesh = mesh;
	pose.joints.assign( joints, joints + numJoints );
	pose.skinScale = skinScale;
	pose.onCpu = false;
	pose.weights = weights;
	pose.weightIndex = weightIndex;
	pose.numWeights = numWeights;
	pose.numSourceVerts = deform->numSourceVerts;

	// A vertex is a weighted average of points that each lie in the box of a joint, so the boxes contain it.
	// Somewhat larger than the exact bounds, and a hundred boxes instead of all vertexes.
	const float scale = skinScale != 0.0f ? skinScale : 1.0f;
	tri->bounds.Clear();
	for ( size_t i = 0; i < mesh->jointBoxes.size(); i++ ) {
		const md5GpuMesh_t::jointBox_t &box = mesh->jointBoxes[i];
		const idVec3 center = box.bounds.GetCenter() * scale;
		const idVec3 extents = ( box.bounds[1] - box.bounds[0] ) * ( 0.5f * idMath::Fabs( scale ) );
		const float *m = joints[box.joint].ToFloatPtr();
		idVec3 c, e;
		for ( int r = 0; r < 3; r++ ) {
			c[r] = m[r * 4 + 0] * center[0] + m[r * 4 + 1] * center[1] + m[r * 4 + 2] * center[2] + m[r * 4 + 3];
			e[r] = idMath::Fabs( m[r * 4 + 0] ) * extents[0] + idMath::Fabs( m[r * 4 + 1] ) * extents[1] + idMath::Fabs( m[r * 4 + 2] ) * extents[2];
		}
		tri->bounds.AddPoint( c - e );
		tri->bounds.AddPoint( c + e );
	}
	if ( mesh->weightError > 1e-4f ) {
		float reach = 0.0f;
		for ( int i = 0; i < 3; i++ ) {
			reach = Max( reach, Max( idMath::Fabs( tri->bounds[0][i] ), idMath::Fabs( tri->bounds[1][i] ) ) );
		}
		tri->bounds.ExpandSelf( reach * mesh->weightError );
	}
}

void R_MD5_FreePose( srfTriangles_t *tri ) {
	delete tri->pose;
	tri->pose = NULL;
}

/*
====================
R_MD5_PoseOnCpu

Brings tri->verts up to date, as idMD5Mesh::UpdateSurface() did. Nothing to do for any other surface.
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

// one vertex of the pose, for overlays
idVec3 R_MD5_PosedVertex( const srfTriangles_t *tri, int vertexNum ) {
	if ( !tri->pose || tri->pose->onCpu ) {
		return tri->verts[vertexNum].xyz;
	}
	const md5Pose_t &pose = *tri->pose;
	const uint32_t range = pose.mesh->vertexWeights[vertexNum];
	const int first = (int)( range >> 8 ), count = (int)( range & 255 );
	const float scale = pose.skinScale != 0.0f ? pose.skinScale : 1.0f;
	idVec3 sum = vec3_origin;
	for ( int i = first; i < first + count; i++ ) {
		idVec4 weight = pose.weights[i];
		weight.x *= scale;
		weight.y *= scale;
		weight.z *= scale;
		sum += pose.joints[pose.weightIndex[i * 2] / (int)sizeof( idJointMat )] * weight;
	}
	return sum;
}
// End of Code Modification - GPU Skinning
