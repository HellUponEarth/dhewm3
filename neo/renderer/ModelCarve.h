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

const int MAX_CARVE_JOINTS = 256;

typedef struct carveOp_s {
	bool					split;			// false = remove hole, true = keep one side of cut
	carveHole_t				hole;
	carveCut_t				cut;
	bool					keepFar;		// which side of the cut stays
	int						fallback;		// joint that takes over the skin of joints that are not kept
	byte					keepJoint[MAX_CARVE_JOINTS / 8];

	bool					KeepsJoint( int j ) const { return ( keepJoint[j >> 3] & ( 1 << ( j & 7 ) ) ) != 0; }
	void					SetKeepJoint( int j ) { keepJoint[j >> 3] |= 1 << ( j & 7 ); }
} carveOp_t;

// what the inside looks like. The last two may be NULL: an older gore pack doesn't have them.
typedef struct carveMaterials_s {
	const idMaterial *		flesh;
	const idMaterial *		stump;
	const idMaterial *		bone;			// Code Modification - Wound Detail: ribs
	const idMaterial *		blood;			// Code Modification - Wound Detail: decal on the skin around a hole
} carveMaterials_t;

class idModelCarver {
public:
	virtual					~idModelCarver() {}

	virtual bool			CanCarve( const idRenderModel *model ) const = 0;

	// Applies the operations in order. Returns a new model, or NULL when nothing changed or nothing is left.
	// openings (may be NULL): where the last operation broke through the skin, for the blood.
	virtual idRenderModel *	Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveMaterials_t &materials,
								carveOpening_t *openings, int maxOpenings, int &numOpenings ) = 0;
	virtual void			Free( idRenderModel *model ) = 0;

	// see idCarveModel::FindCut. canCut: one byte per joint, false for children whose bone never separates
	virtual bool			FindCut( const idRenderModel *model, const carveHole_t &hole, float boneScale, const byte *canCut, carveCut_t &cut ) = 0;
	// prepares a cut at a given joint, without a hole
	virtual bool			CutAtJoint( const idRenderModel *model, int child, int seed, carveCut_t &cut ) = 0;
	virtual bool			CheckCut( const idRenderModel *model, carveCut_t &cut ) = 0;

	// bounds of the skin that follows the joints (one byte each), in the space of joint; returns the vertex count
	virtual int				JointBounds( const idRenderModel *model, const byte *joints, int joint, idBounds &bounds ) = 0;
	virtual void			BindPose( const idRenderModel *model, int joint, idVec3 &origin, idMat3 &axis ) = 0;
};

typedef idModelCarver *		( *modelCarverFunc_t )( void );

idModelCarver *				R_GetModelCarver( void );	// engine only
// End of Code Modification - Carving

#endif /* !__MODELCARVE_H__ */
