/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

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
	CARVE_FLESH,				// inside of a hole, and where a body came apart
	CARVE_RIM					// the skin around a hole once more, with what the weapon did to it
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

const float BURST_NOISE = 0.4f;
const int CARVE_LOBES = 8;
const float CARVE_PIT_DEPTH = 0.3f;	// how far under the skin the middle of a small hole is, 1 = extents.x

// How far a torn cut strays from the way of the blade here, -1 to 1. It only depends on the place on the body, so all the
// slits of a cut and the two halves in the end agree on it.
float CarveRag( const idVec3 &p );

// a chunk to remove, in bind pose model space: a ball stretched by the extents, with a torn surface
typedef struct carveHole_s {
	idVec3					center;
	idMat3					axis;			// [0] = the direction of the shot, into the body
	idVec3					extents;		// half size along each axis
	float					noise;			// 0 = smooth, 0.15 = torn, BURST_NOISE = ragged
	int						seed;
	int						look;			// index in idCarveModel::looks, 0 = plain flesh
	float					rag;			// for a slit: how far its wall strays along axis[2]
	// The outline of a shotgun blast follows its pellets: how far it reaches in eight directions around the shot, from
	// axis[1] to axis[2], 1 = as the extents say. lobe[0] = 0: round.
	float					lobe[CARVE_LOBES];

	float					Lobe( float y, float z ) const {
		const float length = idMath::Sqrt( y * y + z * z );
		if ( lobe[0] <= 0.0f || length < 1e-4f ) {
			return 1.0f;
		}
		float at = atan2f( z, y ) * ( CARVE_LOBES / idMath::TWO_PI );
		at += at < 0.0f ? CARVE_LOBES : 0.0f;
		const int i = (int)at;
		const float f = at - i, s = f * f * ( 3.0f - 2.0f * f );
		return lobe[i % CARVE_LOBES] * ( 1.0f - s ) + lobe[( i + 1 ) % CARVE_LOBES] * s;
	}
} carveHole_t;

// Weapon wounds: what a hole looks like depends on what made it. The skin around it is drawn a second time with a decal
// on top, as a mesh of the model: it moves, splits, saves and loads with the body like everything else that is carved.
const int MAX_CARVE_LOOKS = 8;

typedef struct carveLook_s {
	const idMaterial *		inside;			// NULL = the flesh of the body
	const idMaterial *		rim;			// a decal whose middle is the hole, NULL = none
	float					rimSize;		// how far out it goes, 1 = the edge of the hole
} carveLook_t;

const int MAX_CARVE_JOINTS = 256;
const int MAX_CUT_LINE = 26;

// Where a body comes apart: either across the bone from joint to child, or, when numLine is set, along the way a blade
// went. Such a cut knows nothing of bones. It is the line of the blade, as deep as the body, and whatever it goes
// through ends there; the skeleton is parted to match ( idTearManager::PlanSplit ).
typedef struct carveCut_s {
	int						joint;			// for a line only the nearest one
	int						child;			// everything from here down comes off
	idVec3					point;			// on the bone, bind pose; the middle of a line
	idVec3					normal;			// along the bone, towards the child; out of the near side of a line
	// Code Modification - Deep Cuts
	int						numLine;
	idVec3					through;		// the direction the blade pointed
	idVec3					line[MAX_CUT_LINE];
	// An arm that the blade didn't touch goes with its shoulder, even if the line would meet it farther on.
	signed char				side[MAX_CARVE_JOINTS];	// 0 = the line decides, 1 = far, -1 = near
	unsigned int			nearSkin[2];	// one bit for each body of the ragdoll that has skin on this side
	unsigned int			farSkin[2];
	// End of Code Modification - Deep Cuts
	int						seed;
	float					rag;			// how ragged, see CarveRag; negative when near and far were swapped
	int						farOwnVerts;	// vertexes of joint itself that go with the part that comes off
	int						farVerts;
	int						nearVerts;

	// Code Modification - Deep Cuts: distance from the cut, positive on the far side. The line goes on straight at both ends.
	float					Height( const idVec3 &p ) const {
		if ( numLine < 2 ) {
			return ( p - point ) * normal;
		}
		float best = idMath::INFINITY, height = 0.0f;
		for ( int i = 0; i < numLine - 1; i++ ) {
			idVec3 way = line[i + 1] - line[i], d = p - line[i];
			way -= through * ( way * through );
			d -= through * ( d * through );
			const float length = way.Normalize();
			const float at = d * way;
			idVec3 out = through.Cross( way );
			int corner = 0;
			if ( at < 0.0f && i > 0 ) {
				corner = -1;
			} else if ( at > length && i < numLine - 2 ) {
				corner = 1;
				d -= way * length;
			} else {
				d -= way * at;
			}
			const float dist = d.LengthSqr();
			if ( dist >= best ) {
				continue;
			}
			best = dist;
			if ( corner != 0 ) {
				// nearest to a corner: both of its sides have a say
				idVec3 other = line[i + 1 + corner] - line[i + corner];
				other -= through * ( other * through );
				other.Normalize();
				out += through.Cross( other );
			}
			height = d * out < 0.0f ? -idMath::Sqrt( dist ) : idMath::Sqrt( dist );
		}
		return height;
	}
	// End of Code Modification - Deep Cuts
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

// The same chunk filled with tetrahedra instead ( game_shared/SoftTets.h ). It is divided into grains, uneven lumps that
// can come off each other, and every grain is a closed piece of its own. A vertex follows the four nodes of the
// tetrahedron it is in, also where that one belongs to the grain next door: no gap shows as long as both hold together.
// So the model has a joint for every pair of a node and a grain that needs it, then SOFT_STRAND_JOINTS per grain.
const int MAX_TETRA_NODES = 75;			// 3 x 5 x 5
const int MAX_TETRA_TETS = 160;
const int MAX_TETRA_GRAINS = 14;
const int MAX_TETRA_JOINTS = 480;

typedef struct tetraJoint_s {
	short					node;
	short					grain;
	short					tet;			// of that grain: where the node would be when the grain is torn off
	short					corner;			// of tet, -1 = the grain doesn't have the node
} tetraJoint_t;

typedef struct tetraFlesh_s {
	int						numNodes;
	softCorner_t			nodes[MAX_TETRA_NODES];
	int						numTets;
	short					tets[MAX_TETRA_TETS][4];
	short					grain[MAX_TETRA_TETS];
	int						numGrains;
	int						strandTet[MAX_TETRA_GRAINS];	// where the strand is attached
	idVec4					strandWeight[MAX_TETRA_GRAINS];
	int						numJoints;		// without the strands
	tetraJoint_t			joints[MAX_TETRA_JOINTS];
	idMat3					axis;			// of the hole in the bind pose. [0] = the shot, [1] = along the limb and its muscles
	float					size;			// mean radius of the chunk

	int						NumJoints( void ) const { return numJoints + numGrains * SOFT_STRAND_JOINTS; }
} tetraFlesh_t;
// End of Code Modification - Flesh Tearing

// Code Modification - Deep Cuts: a cut goes through a body along the path of a blade. It is a chain of slits, each a very
// thin hole ( carveHole_t ) with flesh on both sides, so the inside is solid. What opens it is a flap on each side:
// the skin and flesh there follow extra joints, copies of the body's own that the game turns around the end of the slit.
// The next slit goes deeper and has flaps of its own that carry the ones before along, which bends the halves instead of
// folding them. It all stays one skinned mesh: nothing gapes where a half still holds on, and holes, blood, shadows and
// ray tracing need to know nothing about it.
const int MAX_FLAP_CHAIN = 12;			// flaps on top of each other, two per slit at most
const int MAX_SLASH_LIMBS = 8;

typedef struct carveSlash_s {
	idVec3					tip;			// deepest point of the slit, in the middle of the body, bind pose
	idVec3					dir;			// the way the blade went
	idVec3					normal;			// across the slit; for a cut bone towards the part that hangs on it
	float					ramp;			// how much of the flesh bends
	float					depth;			// of the whole cut
	int						prev;			// the slit this one goes on from, counted in the order they were made, -1 = none
	int						child;			// > 0: the bone to this joint is cut, everything below hangs by its flesh
	int						sides;			// bit 0: the flap towards normal, bit 1: the other one
	bool					all;			// for a separate head: every bit of it moves along with the first flap
	int						link;			// >= 0: a separate head, moves like this slit of its body
	// Arms and legs that are not cut themselves go with the flesh at their start, or they would be torn lengthwise.
	int						numLimbs;
	int						limb[MAX_SLASH_LIMBS];
	int						limbMode[MAX_SLASH_LIMBS];
} carveSlash_t;

enum {
	SLASH_LIMB_OWN = 0,			// the cut goes through it
	SLASH_LIMB_RIGID,
	SLASH_LIMB_FIXED			// legs have to stand
};

// one side of a slit, for the game to move
typedef struct carveFlap_s {
	bool					used;
	int						joint;			// of the body, the hinge moves with it
	idVec3					tip;			// the hinge, bind pose
	idVec3					axis;			// turning around it to the right opens the cut
	idVec3					center;			// middle of what hangs on it
	idVec3					probe;			// the farthest point of it
	float					limit;			// widest angle
	int						link;			// index of the flap of the body this one copies, -1 = none
} carveFlap_t;

// an extra joint: base, turned by the flaps from the last to the first
typedef struct carveExtra_s {
	int						base;
	int						num;
	int						flap[MAX_FLAP_CHAIN];
} carveExtra_t;

// what the blade does next; the slit is made to fit the body ( idCarveModel::PlanSlash )
typedef struct carveSlice_s {
	idVec3					point;			// where the blade is on the skin
	idVec3					through;		// into the body
	idVec3					dir;			// across through
	bool					anyDir;			// nobody moves the blade: it comes in from the nearest side
	bool					open;			// comes out of a separate head: there is no skin at the start
	float					length;
	float					maxEntry;		// a slit that starts closer to an edge than this goes in from there
	int						prev;			// goes on from this slit, -1 = a new cut
	carveSlash_t			last;			// that slit
	int						numLimbs;
	int						limb[MAX_SLASH_LIMBS];
	int						limbMode[MAX_SLASH_LIMBS];
	bool					hold;			// must not come out on the other side yet
	bool					canSever;		// the body can come apart
	int						headLimb;		// index in limb, -1 = none
	int						numLine;		// the cut so far: where it began, then the end of every slit
	idVec3					line[MAX_CUT_LINE];
	idVec3					lineThrough;	// into the body, for all of it: every slit of a bent body has its own
	float					rag;			// how ragged the cut is: at most for a new one, exactly for one that goes on
	byte					body[MAX_CARVE_JOINTS];	// of the ragdoll, for every joint
} carveSlice_t;

typedef struct sliceResult_s {
	bool					cut;			// false = no flesh there
	bool					opens;			// not only a gash in the skin
	bool					sever;			// the body comes apart along the cut
	bool					torso;			// not only an arm, a leg or the head
	float					left;			// flesh between the end of the cut and the far side
	bool					through;		// came out on the other side
	float					coverage;		// share of the body's width that is cut
} sliceResult_t;
// End of Code Modification - Deep Cuts

// Strands of flesh between the two walls of a cut ( game/Sinew.h ): where each one holds on, bind pose
const int MAX_CARVE_TIES = 16;

typedef struct carveTie_s {
	idVec3					pos[2];
	int						joint[2];
} carveTie_t;

const int SINEW_JOINTS = 8;			// 4 from each end to the middle, where the two tips meet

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
	static carveLook_t		looks[MAX_CARVE_LOOKS];	// set once by the game, before anything is carved
	// Code Modification - Deep Cuts: the extra joints are the last ones in the lists above
	idList<carveExtra_t>	extras;
	idList<carveFlap_t>		flaps;			// two for every slit

	int						NumBase( void ) const { return jointParent.Num() - extras.Num(); }
	int						Base( int joint ) const { return joint < NumBase() ? joint : extras[ joint - NumBase() ].base; }
	// Decides where the slit goes: from the edge of the body, or the end of the last slit, along the way of the blade.
	// canCut: see FindCut.
	bool					PlanSlash( const carveSlice_t &in, const byte *canCut, carveHole_t &slit, carveSlash_t &slash, sliceResult_t &out ) const;
	// Makes one cut of all the slits, right through the body, and finds out what is on which side of it. The near side has
	// the head, or is the bigger one. false = one of them would be next to nothing.
	bool					CutAtLine( const carveSlice_t &in, const carveHole_t &slit, const carveSlash_t &slash, float left, carveCut_t &cut ) const;
	// ties what is on both sides of a slit to flaps; the slit itself is a Hole
	void					Slash( const carveSlash_t &slash, const carveHole_t &slit );
	// A hit tears the body in half where it went in, whatever bones are there: a ragged line across the body, through point.
	// up = along the spine. Makes the hole go through the middle of the body.
	bool					PlanRend( carveSlice_t &in, const idVec3 &up, carveHole_t &hole, carveCut_t &cut ) const;
	// flesh on both walls of the slit that was made last, or on the ends of two halves
	int						SlitTies( const carveHole_t &slit, int seed, int num, carveTie_t *ties ) const;
	static int				HalfTies( const idCarveModel &a, const idCarveModel &b, const carveCut_t &cut, int num, carveTie_t *ties );
	// makes this the model of num strands
	void					Sinews( int seed, int num, float size );
	// End of Code Modification - Deep Cuts

	idVec3					VertPos( const idCarveMesh &mesh, int vert ) const;

	// removes the chunk; false when it doesn't reach any surface
	bool					Hole( const carveHole_t &hole, idList<carveOpening_t> *openings );

	// the bone the chunk goes through, if any. boneScale: how far past the bone the chunk has to reach, as a
	// share of the limb's thickness there. false = no bone was cut.
	bool					FindCut( const carveHole_t &hole, float boneScale, const idList<int> &skipChildren, carveCut_t &cut ) const;
	// Makes the shape take a whole piece out of the limb that starts at this joint, near the center it has, or anywhere
	// along the bone, and finds the cut that parts what is on both sides of it.
	// aside: it stays on the side that was hit, and the bone breaks askew; what is left on the other side is torn.
	bool					FitBurst( int limb, bool anywhere, bool aside, carveHole_t &hole, carveCut_t &cut ) const;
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
	// depth: at most this share of how thick the body is there
	bool					FitTear( carveHole_t &hole, float depth = 0.37f ) const;
	void					PutOnSkin( carveHole_t *const *holes, int num ) const;
	// The opposite of Hole: keeps only the chunk, closed on its inside, and makes it soft. The joints of the model
	// are those of softBody_t afterwards, or of tetraFlesh_t if there is one. false = nothing usable.
	bool					Chunk( const carveHole_t &hole, softBody_t &soft, tetraFlesh_t *tetra = NULL );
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
	void					CutMask( const carveCut_t &cut, idList<byte> &mask ) const;
	void					CutWeights( const idCarveMesh &mesh, const idList<byte> &mask, idList<float> &wFar, idList<float> &wOther ) const;
	void					Loops( const idList<capPoint_t> &points, const idList<int> &segments, idList<int> &loopStart, idList<int> &loopPoints ) const;
	idCarveMesh *			FleshMesh( int kind, int look = 0 );
	void					AddRim( const carveHole_t &hole );
	void					Compact( idCarveMesh &mesh ) const;
	void					CapHole( const carveHole_t &hole, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings );
	void					BuildCap( idCarveMesh &flesh, const idList<capPoint_t> &points, const idList<int> &rimPoints, const idList<idVec3> &pos, const idList<idVec2> &st, const idList<int> &tris );
	void					CapPlane( const carveCut_t &cut, bool keepFar, const idList<capPoint_t> &points, const idList<int> &segments, idList<carveOpening_t> *openings, float capCell = 0.0f );
	// Code Modification - Flesh Tearing
	typedef struct vertRef_s {
		int					mesh;
		int					vert;
		idVec3				pos;
	} vertRef_t;
	bool					Soften( const carveHole_t &hole, softBody_t &soft );
	bool					FillTetra( const carveHole_t &hole, tetraFlesh_t &tetra );	// CarveTetra.cpp
	bool					SkinCorner( const idList<vertRef_t> &all, softCorner_t &corner ) const;
	void					Flatten( const idList<vertRef_t> &all );
	void					Take( const idCarveModel &from );
	static idCarveMesh *	MergeInto( idList<idCarveMesh *> &list, const idCarveMesh &mesh );
	void					Slice( const idVec3 &point, const idVec3 &normal, bool keepFar, int seed, float capCell = 0.0f );
	void					AddStrands( int firstJoint, int num, const int *used, float size );
	// End of Code Modification - Flesh Tearing
	int						FindExtra( int base, const int *chain, int num );	// Code Modification - Deep Cuts
	void					SkinCorners( const idBounds &area, idList<idVec3> &corners ) const;
	static int				PairTies( const idList<carveTie_t> &a, const idList<carveTie_t> &b, bool moves, int seed, int num, carveTie_t *ties );
	int						NearestJoint( const idVec3 &p ) const;
	void					LimitWeights( idList<carveWeight_t> &list, int first ) const;
	float					LimbRadius( const carveCut_t &cut, float reach, float *widest ) const;
	void					KeepOffOthers( const carveCut_t &cut, float narrowest, carveHole_t &hole ) const;
	int						DominantJoint( const capPoint_t &point ) const;
};
// End of Code Modification - Carving

#endif /* !__CARVEMESH_H__ */
