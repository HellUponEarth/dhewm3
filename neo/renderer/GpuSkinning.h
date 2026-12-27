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

#ifndef __GPUSKINNING_H__
#define __GPUSKINNING_H__

// Code Modification - GPU Skinning ///////////////////////////////////////////////////////////////////
//
// Animated MD5 surfaces posed by a compute shader (r_vkGpuSkinning). The front end no longer transforms the
// vertexes of a monster's snapshot: it keeps the joints next to the surface (srfTriangles_t::pose), and the
// GPU scene has skin.comp write the posed vertexes straight into the view's dynamic vertex pool, where the
// visibility buffer, the materials and the ray tracing BLAS read them.
//
// tri->verts of such a surface is NOT up to date. Code that reads it calls R_MD5_PoseOnCpu() first, which runs
// the original CPU skinning once per pose (bullet traces, new wounds). Overlays need a few vertexes only and
// ask for them one by one.
//
// Needs <atomic>, <memory> and <vector>, which have to come before the idlib headers.

const int MD5_TRACE_GROUP = 32;		// Code Modification - Fast Model Traces: triangles

// what the GPU needs of a mesh, packed once. Shared by the poses, freed with the last one.
struct md5GpuMesh_t {
	int							numVerts;		// output vertexes, mirrored ones included
	uint32_t					id;				// Code Modification - Monster Crowds: never used again for another mesh
	bool						dominant;		// unsmoothed tangents: one triangle per vertex
	bool						usable;			// false = the weights can't be packed, stays on the CPU
	std::vector<uint32_t>		vertexWeights;	// first weight << 8 | count, per output vertex; kept for single vertexes
	std::vector<uint32_t>		words;			// see skin.comp; kept, the pool may drop a mesh nobody sees
	uint32_t					vertexOffset, weightOffset, triangleOffset, indexOffset;	// in words

	// box of the weights' offsets in the space of each joint, for bounds without posing
	struct jointBox_t {
		int						joint;
		idBounds				bounds;
	};
	std::vector<jointBox_t>		jointBoxes;
	float						weightError;	// how far the weights of a vertex are from a sum of 1

	// Code Modification - Fast Model Traces: made at the first trace. The triangles in groups that lie close together, each
	// with the boxes of its own weights: a trace skips a group without posing any of its vertexes.
	struct traceGroup_t {
		uint32_t				firstBox, numBoxes;		// traceBoxes
		uint32_t				firstVert, numVerts;	// traceVerts
		uint32_t				firstTri, numTris;		// traceTris, and three traceCorners each
	};
	bool						traceReady;
	std::vector<jointBox_t>		traceBoxes;
	std::vector<traceGroup_t>	traceGroups;
	std::vector<traceGroup_t>	traceParents;	// firstTri and numTris count groups here
	std::vector<int>			traceVerts;
	std::vector<uint8_t>		traceCorners;	// of the group's vertexes
	std::vector<int>			traceTris;		// index of the first corner in tri->indexes
	// End of Code Modification - Fast Model Traces

	// owned by vk_skin.cpp (back end)
	uint32_t					poolFirst, poolCount;
	std::atomic<uint32_t>		generation;		// of the pool that has it, 0 = not uploaded

								md5GpuMesh_t();
								~md5GpuMesh_t();	// gives the pool range back
private:
								md5GpuMesh_t( const md5GpuMesh_t & );
	void						operator=( const md5GpuMesh_t & );
};

// Code Modification - Fast Model Traces: what traces worked out for one pose. In a crowd many monsters look past the same one
// in the same tic, so most traces find everything here.
struct md5TraceCache_t {
	std::vector<idBounds>		bounds;			// the parents, then the groups. Cleared = not made yet
	std::vector<int>			firstVert;		// of each group in verts, -1 = not posed yet
	std::vector<float>			verts;			// x, y and z of a group each in one row, rows filled up to a multiple of 4

	void						Reset( const md5GpuMesh_t &mesh );
};
// End of Code Modification - Fast Model Traces

struct md5Pose_t {
	std::shared_ptr<md5GpuMesh_t>	mesh;
	std::vector<idJointMat>		joints;
	float						skinScale;		// 0 = none
	std::atomic<bool>			onCpu;			// tri->verts has this pose too
	// the mesh's own arrays, for posing on the CPU. They live as long as tri->indexes, which is the mesh's as well.
	const idVec4 *				weights;
	const int *					weightIndex;
	int							numWeights;
	int							numSourceVerts;
	std::unique_ptr<md5TraceCache_t>	trace;	// Code Modification - Fast Model Traces: NULL = traces keep nothing
};

// for Model_md5.cpp. The packed mesh, NULL = pose this one on the CPU
std::shared_ptr<md5GpuMesh_t>	R_MD5_GpuMesh( const deformInfo_t *deform, const idMaterial *shader, const idVec4 *weights,
				const int *weightIndex, int numWeights, const idVec2 *texCoords );
// keeps the pose with a surface that has its counts and indexes, and sets the bounds
void		R_MD5_PoseOnGpu( srfTriangles_t *tri, const std::shared_ptr<md5GpuMesh_t> &mesh, const deformInfo_t *deform,
				const idJointMat *joints, int numJoints, float skinScale, const idVec4 *weights, const int *weightIndex, int numWeights );

// Code Modification - Fast Model Traces: the packed mesh for a trace, whatever its material is
std::shared_ptr<md5GpuMesh_t>	R_MD5_TraceMesh( const deformInfo_t *deform, const idVec4 *weights, const int *weightIndex, int numWeights,
				const idVec2 *texCoords );
// any thread: does the work of the first uses of a new mesh ahead of them. Not for a mesh that is in use already
void		R_MD5_PrepareMesh( const deformInfo_t *deform, const idVec4 *weights, const int *weightIndex, int numWeights, const idVec2 *texCoords );
// the vertexes of a group in this pose, in rows of ( numVerts + 3 ) & ~3
const float *	R_MD5_TraceVerts( const srfTriangles_t *tri, md5TraceCache_t &cache, int group );
// the groups of triangles a line of this radius can touch (tri->pose->mesh->traceGroups)
// with the fraction of the line at which it reaches them, nearest first. False = has none, look at all triangles
bool		R_MD5_TraceGroups( const srfTriangles_t *tri, const idVec3 &start, const idVec3 &end, float radius,
				md5TraceCache_t &cache, std::vector<std::pair<float, int>> &groups );

// vk_skin.cpp: 0 = the GPU can't pose, otherwise changes when the pool was made anew
#ifdef D3_VULKAN
uint32_t	VK_Skin_Generation( void );
void		VK_Skin_FreeMesh( md5GpuMesh_t *mesh );
#else	// dedicated server
inline uint32_t VK_Skin_Generation( void ) { return 0; }
inline void VK_Skin_FreeMesh( md5GpuMesh_t * ) {}
#endif
// End of Code Modification - GPU Skinning ////////////////////////////////////////////////////////////

#endif /* !__GPUSKINNING_H__ */
