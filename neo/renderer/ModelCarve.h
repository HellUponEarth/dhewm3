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

#ifndef __MODELCARVE_H__
#define __MODELCARVE_H__

#include "renderer/CarveMesh.h"

// Code Modification - Carving: the engine side of holes in monsters, for the game DLL.
//
// A carved model is a private copy of the MD5 model with triangles cut away and flesh added. It has the same
// name, joints and default pose as the original, so animations, ragdolls and savegames don't notice; meshes
// that weren't touched share their data with the original. The game gets the interface through
// idCommon::GetAdditionalFunction( FT_ModelCarver ).
class idRenderModel;
class idMaterial;

typedef struct carveOp_s {
	bool					split;			// false = remove hole, true = keep one side of cut
	bool					slash;			// Code Modification - Deep Cuts: the hole is a slit with flaps; without a hole when extents.x is 0
	carveSlash_t			flaps;
	carveHole_t				hole;
	carveCut_t				cut;
	bool					keepFar;		// which side of the cut stays
	int						fallback;		// joint that takes over the skin of joints that are not kept
	byte					keepJoint[MAX_CARVE_JOINTS / 8];

	bool					KeepsJoint( int j ) const { return ( keepJoint[j >> 3] & ( 1 << ( j & 7 ) ) ) != 0; }
	void					SetKeepJoint( int j ) { keepJoint[j >> 3] |= 1 << ( j & 7 ); }
} carveOp_t;

// Code Modification - Carving Thread: a hole takes several milliseconds of mesh work, which cost whole frames when
// it ran inside the frame of the hit. A job copies the model once, on the calling thread, and does the rest on a
// thread of its own; the game goes on with the old model and puts the new one in when it is ready, usually in the
// next frame.
//
// The steps of a job, each of them optional:
//   1. finds the cut: where a limb bursts, or where the hole of ops[0] goes through a bone ( findCut )
//   2. makes one new model for each of the ops. Both start from the same model; two are the halves of a split
//   3. boxOf: bounds of the skin of each new model that follows the joints of a box, in the space of its boxJoint
const int MAX_CARVE_OPENINGS = 16;
const int MAX_CARVE_BOXES = 12;
const int MAX_CARVE_PITS = 5;

typedef struct carveJob_s {
	const idMaterial *		flesh;			// what the inside looks like
	int						burst;			// > 0: tearHole takes a piece out of the limb from this joint, see idCarveModel::FitBurst
	bool					burstAnywhere;
	bool					burstAside;
	bool					findCut;		// see idCarveModel::FindCut
	float					boneScale;
	byte					canCut[MAX_CARVE_JOINTS];	// false for children whose bone never separates
	int						numOps;			// 0 to 2
	carveOp_t				ops[2];
	int						numBoxes;
	byte					boxOf[MAX_CARVE_JOINTS];	// number of the box + 1, 0 = none
	int						boxJoint[MAX_CARVE_BOXES];
	// Code Modification - Flesh Tearing: tears this out instead of ops[0], together with the piece that comes off.
	// It is made to fit the body first; without enough flesh there, ops[0] is cut as if tear was false.
	bool					tear;
	carveHole_t				tearHole;
	// End of Code Modification - Flesh Tearing
	// Code Modification - Deep Cuts: plans the slit and puts it into ops[0]; canCut and findCut work on it
	bool					slice;
	carveSlice_t			blade;
	// The body is torn in half through tearHole, see idCarveModel::PlanRend. blade says what there is of limbs and ragdoll.
	bool					rend;
	idVec3					rendUp;
	float					tearDepth;		// see FitTear, 0 = as always
	// small holes of single pellets, in the same new model as ops[0]
	int						numPits;
	carveHole_t				pits[MAX_CARVE_PITS];
	int						numTies;		// strands of flesh to look for between both walls of a slit, or both halves
} carveJob_t;

typedef struct carveHalf_s {
	idRenderModel *			model;			// NULL = nothing changed or nothing is left; belongs to the caller
	int						numOpenings;
	carveOpening_t			openings[MAX_CARVE_OPENINGS];
	int						boxVerts[MAX_CARVE_BOXES];
	idBounds				box[MAX_CARVE_BOXES];
} carveHalf_t;

typedef struct carveResult_s {
	bool					haveCut;		// both sides of it are big enough
	carveCut_t				cut;
	carveHalf_t				halves[2];
	// Code Modification - Flesh Tearing
	bool					tore;			// halves[1] is the piece
	carveHole_t				tearHole;		// as it was cut
	softBody_t				soft;
	// End of Code Modification - Flesh Tearing
	sliceResult_t			sliced;			// Code Modification - Deep Cuts
	carveHole_t				slit;			// as they were cut
	carveSlash_t			flaps;
	int						numTies;
	carveTie_t				ties[MAX_CARVE_TIES];
	int						pits;			// one bit for each of them that hit something
	float					msec;			// work of the thread
} carveResult_t;
// End of Code Modification - Carving Thread

class idModelCarver {
public:
	virtual					~idModelCarver() {}

	virtual bool			CanCarve( const idRenderModel *model ) const = 0;

	// Applies the operations in order, at once, for savegames. Returns a new model, or NULL when nothing changed
	// or nothing is left.
	virtual idRenderModel *	Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const idMaterial *flesh ) = 0;
	virtual void			Free( idRenderModel *model ) = 0;

	virtual void			BindPose( const idRenderModel *model, int joint, idVec3 &origin, idMat3 &axis ) = 0;
	// Holes are cut and blood is painted in the pose the mesh was made in. The mesh of the maintenance zombie is stored
	// with its arms, neck and waist in one spot, so a hole in one arm went through all of them. The game offers a pose of
	// its own ( relative to the parents ), and only a mesh that is folded up like that takes it.
	virtual void			SetRestPose( const idRenderModel *model, const idJointQuat *pose, int numJoints ) = 0;

	// Code Modification - Carving Thread: main thread only.
	// threaded false = the work is done before Start returns. 0 = the model can't be carved.
	virtual int				Start( const idRenderModel *model, const carveJob_t &job, bool threaded ) = 0;
	// false = not ready yet. model has to be the one the job was started with, because the meshes without a hole
	// are shared with it; when it is gone, or carved in the meantime, call Cancel instead.
	virtual bool			Finish( int job, const idRenderModel *model, carveResult_t &result ) = 0;
	virtual void			Cancel( int job ) = 0;

	// Code Modification - Flesh Tearing: the piece that hole tears out after ops, for savegames
	virtual idRenderModel *	Tear( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveHole_t &hole, const idMaterial *flesh, softBody_t &soft ) = 0;
	// End of Code Modification - Flesh Tearing
	// End of Code Modification - Carving Thread

	// Code Modification - Deep Cuts: a cut model has more joints than the one it was made from, these come last. The
	// lists live as long as the model.
	virtual int				Extras( const idRenderModel *model, const carveExtra_t **list ) = 0;
	virtual int				Flaps( const idRenderModel *model, const carveFlap_t **list ) = 0;

	// Weapon wounds: what carveHole_t::look stands for. Call it before the first job, the threads read it.
	virtual void			SetLooks( const carveLook_t *looks, int num ) = 0;
	// num strands of flesh that can snap in the middle, with SINEW_JOINTS joints each. The same seed makes the same ones.
	virtual idRenderModel *	Sinews( const idRenderModel *model, int seed, int num, float size, const idMaterial *flesh ) = 0;

	// the middle of the skin that mostly follows this joint and those below it, bind pose. Returns how many vertexes.
	virtual int				SkinCenter( const idRenderModel *model, int joint, idVec3 &center ) = 0;
};

typedef idModelCarver *		( *modelCarverFunc_t )( void );

idModelCarver *				R_GetModelCarver( void );	// engine only
void						R_ShutdownModelCarver( void );	// Code Modification - Carving Thread
void						R_FreeCarvedModels( void );	// Code Modification - Flesh Tearing: once per scene, when no older frame is being drawn
// End of Code Modification - Carving

#endif /* !__MODELCARVE_H__ */
