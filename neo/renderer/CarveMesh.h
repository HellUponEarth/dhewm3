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

#ifndef __CARVEMESH_H__
#define __CARVEMESH_H__

// Code Modification - Carving: cuts chunks out of a skinned mesh and closes the hole with flesh.
//
// Everything happens in the model's bind pose, on the CPU, once per hit. The result is an ordinary skinned
// mesh, so rasterisation, shadows, ray tracing, path tracing and hit detection see the same hole without
// knowing about carving, and a hole costs nothing per frame beyond its few extra triangles.
//
// Why no accuracy is lost: a skinned vertex is a weighted sum of joint space offsets. A point on an edge is
// a weighted sum of the edge's two ends, so it can be written as one more vertex with the weights of both,
// and it stays exactly on that edge in every pose. The rim of a hole therefore never opens a crack.
//
// This file only needs idlib; ModelCarve.cpp converts from and to the renderer's MD5 meshes.
class idMaterial;

typedef struct carveWeight_s {
	int						joint;
	idVec4					sw;			// joint space offset * weight, weight
} carveWeight_t;

enum {
	CARVE_SKIN = 0,				// original surface of the model
	CARVE_FLESH,				// inside of a hole
	CARVE_STUMP					// cross section where a body was cut in two
};

// Some materials rebuild their surface every frame and need it whole: glow sprites and tubes are quads of four
// vertexes in a row, an eyeball is one eye with a triangle in front of it and one behind. Half of one is an
// error for the renderer that ended the level, so a hole takes such a part completely or leaves it alone.
enum {
	CARVE_WHOLE_NO = 0,			// any triangle can be cut
	CARVE_WHOLE_TRIS,			// every triangle emits its own particles: more triangles would mean more of them
	CARVE_WHOLE_QUADS,
	CARVE_WHOLE_MESH
};

class idCarveMesh {
public:
							idCarveMesh( void );

	const idMaterial *		shader;
	int						kind;			// CARVE_*
	bool					capped;			// holes in this mesh get flesh (not in glass, hair cards, glows)
	int						whole;			// CARVE_WHOLE_*
	bool					touched;		// differs from the mesh it was made from
	int						sourceMesh;		// index in the model it was made from, -1 = new

	idList<idVec2>			st;
	idList<int>				firstWeight;	// numVerts + 1 entries
	idList<carveWeight_t>	weights;
	idList<int>				tris;

	int						NumVerts( void ) const { return st.Num(); }
	int						AddVert( const idVec2 &uv, const carveWeight_t *w, int numWeights );
};

// a chunk to remove, in bind pose model space: a ball stretched by the extents, with a torn surface
typedef struct carveHole_s {
	idVec3					center;
	idMat3					axis;			// [0] = the direction of the shot, into the body
	idVec3					extents;		// half size along each axis
	float					noise;			// 0 = smooth, 0.15 = torn
	int						seed;
} carveHole_t;

// a cut through the bone from joint to child
typedef struct carveCut_s {
	int						joint;
	int						child;			// everything from here down comes off
	idVec3					point;			// on the bone, bind pose
	idVec3					normal;			// along the bone, towards the child
	idVec3					gapStart;		// the bone is missing between these two points
	idVec3					gapEnd;
	bool					boneAtStart;	// the broken ends are still there
	bool					boneAtEnd;
	float					boneRadius;		// 0 = no broken bone in the wound
	int						seed;
	int						farOwnVerts;	// vertexes of joint itself that go with the part that comes off
	int						farVerts;
	int						nearVerts;
} carveCut_t;

// Code Modification - Flesh Tearing: a chunk that is torn out keeps the skin and flesh the hole takes away. It is
// divided into a grid of up to 3 x 3 cells, one layer deep, each a closed piece of its own. The game moves the
// eight corners of every cell like soft flesh ( Flesh.h ) and holds neighbours together until they are pulled too
// far apart; then the chunk splits there. The idea is from Tim McGraw, "Mesh Mortal Kombat: Real-time voxelized
// soft-body destruction" (SIGGRAPH Real-Time Live! 2024), which does it with whole models on the GPU.
//
// The corners of the grid know their place on the body, so the chunk starts exactly where it was cut out, in any
// pose, and can hang on there by a strand of flesh per cell.
const int MAX_SOFT_CELLS = 9;
const int MAX_SOFT_CORNERS = 32;
const int SOFT_CELL_JOINTS = 8;			// corners: bit 0 along the shot, bit 1 and 2 across it
const int SOFT_STRAND_JOINTS = 4;		// at the body, two in the middle where it snaps, at the chunk

typedef struct softCorner_s {
	idVec3					rest;			// bind pose
	int						numJoints;
	int						joint[4];		// of the body
	idVec4					sw[4];			// joint space offset * weight, weight
} softCorner_t;

// The chunk's model has SOFT_CELL_JOINTS joints for every cell of the grid, then SOFT_STRAND_JOINTS for the strand of
// each. Their axes are the identity in the bind pose; the [0] axis of a strand's joints points from body to chunk.
typedef struct softBody_s {
	int						num[2];			// cells across the shot
	int						used[MAX_SOFT_CELLS];	// cell y + num[0] * z has flesh in it
	idMat3					axis;			// of the grid in the bind pose, [0] = the shot, into the body
	idVec3					cell;			// size of a cell
	softCorner_t			corners[MAX_SOFT_CORNERS];
	idVec3					strandAt[MAX_SOFT_CELLS];	// where the strand is attached, 0 to 1 in the cell
	float					size;			// mean radius of the chunk

	int						NumCells( void ) const { return num[0] * num[1]; }
	int						NumJoints( void ) const { return NumCells() * ( SOFT_CELL_JOINTS + SOFT_STRAND_JOINTS ); }
	int						Corner( int c, int i ) const { return ( i & 1 ) + 2 * ( c % num[0] + ( ( i >> 1 ) & 1 ) + ( num[0] + 1 ) * ( c / num[0] + ( i >> 2 ) ) ); }
	static float			CornerWeight( int i, const idVec3 &at ) { return ( i & 1 ? at.x : 1.0f - at.x ) * ( i & 2 ? at.y : 1.0f - at.y ) * ( i & 4 ? at.z : 1.0f - at.z ); }
} softBody_t;
// End of Code Modification - Flesh Tearing

// where a hole breaks through the skin: blood comes out here
typedef struct carveOpening_s {
	idVec3					center;			// bind pose
	idVec3					normal;			// out of the body
	float					radius;
	int						joint;
} carveOpening_t;

class idCarveModel {
public:
							~idCarveModel( void );

	idList<idMat3>			jointAxis;		// bind pose, model space
	idList<idVec3>			jointOrigin;
	idList<int>				jointParent;	// -1 for the root
	idList<idCarveMesh *>	meshes;
	const idMaterial *		fleshShader;
	const idMaterial *		stumpShader;

	idVec3					VertPos( const idCarveMesh &mesh, int vert ) const;

	// removes the chunk; false when it doesn't reach any surface
	bool					Hole( const carveHole_t &hole, idList<carveOpening_t> *openings );

	// the bone the chunk goes through, if any. boneScale: how far past the bone the chunk has to reach, as a
	// share of the limb's thickness there. false = no bone was cut.
	bool					FindCut( const carveHole_t &hole, float boneScale, const idList<int> &skipChildren, carveCut_t &cut ) const;
	// a cut right at the start of the limb below child, for limbs that come off without a hole
	bool					CutAtJoint( int child, int seed, carveCut_t &cut ) const;
	// fills in the vertex counts of a cut; false when one of the sides would be next to nothing
	bool					CheckCut( carveCut_t &cut ) const;
	// keeps one side of the cut. Weights on joints that are not in keepJoint (numJoints bytes) move to the
	// fallback joint, because those joints belong to the other body from now on.
	bool					Split( const carveCut_t &cut, bool keepFar, const byte *keepJoint, int fallback, idList<carveOpening_t> *openings );

	// bounds, in the space of joint, of the skin that mostly follows the joints in the mask
	int						JointBounds( const byte *joints, int joint, idBounds &bounds ) const;

	// Code Modification - Flesh Tearing
	// Makes the shape no wider and no deeper than the part of the body it is in, so that it tears flesh off and
	// not the whole limb. false = there is not enough flesh here.
	bool					FitTear( carveHole_t &hole ) const;
	// The opposite of Hole: keeps only the chunk, closed on its inside, and makes it soft. The joints of the model
	// are those of softBody_t afterwards. false = nothing usable.
	bool					Chunk( const carveHole_t &hole, softBody_t &soft );
	// End of Code Modification - Flesh Tearing

private:
	class idField;
	typedef struct capPoint_s {
		idVec3				pos;
		int					mesh;
		int					vert;
	} capPoint_t;

	bool					Cut( const idField &field, idList<capPoint_t> &points, idList<int> &segments );
	bool					CutWhole( idCarveMesh &mesh, const idList<idVec3> &pos, const idList<float> &wFar, const idList<float> &wOther, const idField &field ) const;
	void					Subdivide( idCarveMesh &mesh, idList<idVec3> &pos, idList<float> &wFar, idList<float> &wOther, const idField &field );
	void					JointMask( int joint, idList<byte> &mask ) const;
	void					CutWeights( const idCarveMesh &mesh, const carveCut_t &cut, const idList<byte> &farMask, idList<float> &wFar, idList<float> &wOther ) const;
	void					Loops( const idList<capPoint_t> &points, const idList<int> &segments, idList<int> &loopStart, idList<int> &loopPoints ) const;
	idCarveMesh *			FleshMesh( int kind );
	void					Compact( idCarveMesh &mesh ) const;
	void					CapHole( const carveHole_t &hole, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings );
	void					BuildCap( idCarveMesh &flesh, const idList<capPoint_t> &points, const idList<int> &rimPoints, const idList<idVec3> &pos, const idList<idVec2> &st, const idList<int> &tris );
	void					CapPlane( const carveCut_t &cut, bool keepFar, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings );
	void					AddBone( const carveCut_t &cut, bool keepFar );
	// Code Modification - Flesh Tearing
	bool					Soften( const carveHole_t &hole, softBody_t &soft );
	void					Slice( const idVec3 &point, const idVec3 &normal, bool keepFar, int seed );
	void					AddStrands( const softBody_t &soft );
	// End of Code Modification - Flesh Tearing
	float					LimbRadius( const carveCut_t &cut ) const;
	int						DominantJoint( const capPoint_t &point ) const;
};
// End of Code Modification - Carving

#endif /* !__CARVEMESH_H__ */
