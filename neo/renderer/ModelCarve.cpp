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

#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/ModelCarve.h"

// Code Modification - Carving: converts between the renderer's MD5 meshes and CarveMesh, see ModelCarve.h
class idModelCarverLocal : public idModelCarver {
public:
	virtual bool			CanCarve( const idRenderModel *model ) const;
	virtual idRenderModel *	Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveMaterials_t &materials,
								carveOpening_t *openings, int maxOpenings, int &numOpenings );
	virtual void			Free( idRenderModel *model );
	virtual bool			FindCut( const idRenderModel *model, const carveHole_t &hole, float boneScale, const byte *canCut, carveCut_t &cut );
	virtual bool			CutAtJoint( const idRenderModel *model, int child, int seed, carveCut_t &cut );
	virtual bool			CheckCut( const idRenderModel *model, carveCut_t &cut );
	virtual int				JointBounds( const idRenderModel *model, const byte *joints, int joint, idBounds &bounds );
	virtual void			BindPose( const idRenderModel *model, int joint, idVec3 &origin, idMat3 &axis );

private:
	static const idRenderModelMD5 *MD5( const idRenderModel *model );
	static void				BindJoints( const idRenderModelMD5 &model, idList<idJointMat> &joints );
	static void				Read( const idRenderModelMD5 &model, const carveMaterials_t *materials, idCarveModel &out );
	static void				WriteMesh( const idCarveMesh &in, const idCarveModel &model, idMD5Mesh &out );
	static void				ShareMesh( const idMD5Mesh &in, idMD5Mesh &out );
};

static idModelCarverLocal modelCarverLocal;

idModelCarver *R_GetModelCarver( void ) {
	return &modelCarverLocal;
}

const idRenderModelMD5 *idModelCarverLocal::MD5( const idRenderModel *model ) {
	const idRenderModelMD5 *md5 = dynamic_cast<const idRenderModelMD5 *>( model );
	if ( !md5 || md5->defaulted || md5->joints.Num() == 0 || md5->joints.Num() > MAX_CARVE_JOINTS ) {
		return NULL;
	}
	if ( md5->purged ) {
		const_cast<idRenderModelMD5 *>( md5 )->LoadModel();
	}
	return md5->meshes.Num() ? md5 : NULL;
}

bool idModelCarverLocal::CanCarve( const idRenderModel *model ) const {
	return MD5( model ) != NULL;
}

void idModelCarverLocal::BindJoints( const idRenderModelMD5 &model, idList<idJointMat> &joints ) {
	joints.SetNum( model.joints.Num() );
	for ( int i = 0; i < model.joints.Num(); i++ ) {
		// LoadModel made the default pose relative to the parent
		idMat3 axis = model.defaultPose[i].q.ToMat3();
		idVec3 origin = model.defaultPose[i].t;
		if ( model.joints[i].parent ) {
			const idJointMat &parent = joints[ model.joints[i].parent - model.joints.Ptr() ];
			origin = parent.ToVec3() + origin * parent.ToMat3();
			axis = axis * parent.ToMat3();
		}
		joints[i].SetRotation( axis );
		joints[i].SetTranslation( origin );
	}
}

void idModelCarverLocal::Read( const idRenderModelMD5 &model, const carveMaterials_t *materials, idCarveModel &out ) {
	idList<idJointMat> joints;
	BindJoints( model, joints );
	const int numJoints = joints.Num();
	const idMaterial *flesh = materials ? materials->flesh : NULL;
	const idMaterial *stump = materials ? materials->stump : NULL;
	out.fleshShader = flesh;
	out.stumpShader = stump;
	out.boneShader = materials ? materials->bone : NULL;
	out.bloodShader = materials ? materials->blood : NULL;
	out.jointAxis.SetNum( numJoints );
	out.jointOrigin.SetNum( numJoints );
	out.jointParent.SetNum( numJoints );
	for ( int i = 0; i < numJoints; i++ ) {
		out.jointAxis[i] = joints[i].ToMat3();
		out.jointOrigin[i] = joints[i].ToVec3();
		out.jointParent[i] = model.joints[i].parent ? model.joints[i].parent - model.joints.Ptr() : -1;
	}
	for ( int m = 0; m < model.meshes.Num(); m++ ) {
		const idMD5Mesh &in = model.meshes[m];
		idCarveMesh *mesh = new idCarveMesh;
		out.meshes.Append( mesh );
		mesh->shader = in.shader;
		mesh->sourceMesh = m;
		if ( flesh && in.shader == flesh ) {
			mesh->kind = CARVE_FLESH;
		} else if ( stump && in.shader == stump ) {
			mesh->kind = CARVE_STUMP;
		}
		// Code Modification - Wound Detail: also without materials, because blood must not count as a body part
		else if ( in.shader && out.boneShader == in.shader ) {
			mesh->kind = CARVE_BONE;
		} else if ( R_MeshDecals_IsDecalMaterial( in.shader ) ) {
			mesh->kind = CARVE_BLOOD;
		}
		// End of Code Modification - Wound Detail
		// eyes behind glass, glows and hair have no inside; nor do the caps of the remaster's limb stumps,
		// which are hidden until a limb is gone
		mesh->capped = in.shader && mesh->kind < CARVE_BONE && in.shader->Coverage() != MC_TRANSLUCENT && in.shader->GetCullType() != CT_TWO_SIDED &&
			( mesh->kind != CARVE_SKIN || idStr::FindText( in.shader->GetName(), "stump", false ) < 0 );

		if ( in.shader ) {
			switch ( in.shader->Deform() ) {
				case DFRM_SPRITE:
				case DFRM_TUBE:
					mesh->whole = CARVE_WHOLE_QUADS;
					break;
				case DFRM_FLARE:
				case DFRM_EYEBALL:
					mesh->whole = CARVE_WHOLE_MESH;
					break;
				case DFRM_PARTICLE2:
					mesh->whole = CARVE_WHOLE_TRIS;
					break;
				default:			// expand, move, turbulent and area particles take any triangles
					break;
			}
			if ( in.shader->HasGui() ) {
				mesh->whole = CARVE_WHOLE_MESH;		// a screen is one flat quad
			}
		}

		mesh->st = in.texCoords;
		mesh->weights.SetNum( in.numWeights );
		mesh->firstWeight.SetNum( in.texCoords.Num() + 1 );
		int v = 0;
		mesh->firstWeight[0] = 0;
		for ( int w = 0; w < in.numWeights; w++ ) {
			mesh->weights[w].joint = in.weightIndex[w * 2] / (int)sizeof( idJointMat );
			mesh->weights[w].sw = in.scaledWeights[w];
			if ( in.weightIndex[w * 2 + 1] && v < in.texCoords.Num() ) {
				mesh->firstWeight[++v] = w + 1;
			}
		}
		// the deform info has extra vertexes at mirrored seams, which are copies of real ones
		const deformInfo_t *deform = in.deformInfo;
		const int base = deform->numOutputVerts - deform->numMirroredVerts;
		mesh->tris.SetNum( deform->numIndexes );
		for ( int i = 0; i < deform->numIndexes; i++ ) {
			const int index = deform->indexes[i];
			mesh->tris[i] = index >= base ? deform->mirroredVerts[index - base] : index;
		}
	}
}

void idModelCarverLocal::ShareMesh( const idMD5Mesh &in, idMD5Mesh &out ) {
	if ( !in.shared ) {
		in.shared = new int( 1 );
	}
	( *in.shared )++;
	out.shared = in.shared;
	out.texCoords = in.texCoords;
	out.numWeights = in.numWeights;
	out.scaledWeights = in.scaledWeights;
	out.weightIndex = in.weightIndex;
	out.shader = in.shader;
	out.numTris = in.numTris;
	out.deformInfo = in.deformInfo;
}

void idModelCarverLocal::WriteMesh( const idCarveMesh &in, const idCarveModel &model, idMD5Mesh &out ) {
	const int numVerts = in.NumVerts();
	out.shader = in.shader;
	out.texCoords = in.st;
	out.numTris = in.tris.Num() / 3;
	out.numWeights = in.weights.Num();
	out.scaledWeights = (idVec4 *) Mem_Alloc16( out.numWeights * sizeof( out.scaledWeights[0] ) );
	out.weightIndex = (int *) Mem_Alloc16( out.numWeights * 2 * sizeof( out.weightIndex[0] ) );
	for ( int w = 0; w < out.numWeights; w++ ) {
		out.scaledWeights[w] = in.weights[w].sw;
		out.weightIndex[w * 2] = in.weights[w].joint * sizeof( idJointMat );
		out.weightIndex[w * 2 + 1] = 0;
	}
	idDrawVert *verts = (idDrawVert *) Mem_Alloc16( numVerts * sizeof( idDrawVert ) );
	for ( int v = 0; v < numVerts; v++ ) {
		out.weightIndex[ ( in.firstWeight[v + 1] - 1 ) * 2 + 1 ] = 1;
		verts[v].Clear();
		verts[v].st = in.st[v];
		verts[v].xyz = model.VertPos( in, v );
	}
	out.deformInfo = R_BuildDeformInfo( numVerts, verts, in.tris.Num(), in.tris.Ptr(), in.shader->UseUnsmoothedTangents() );
	Mem_Free16( verts );
}

/*
====================
idModelCarverLocal::Carve
====================
*/
idRenderModel *idModelCarverLocal::Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveMaterials_t &materials,
		carveOpening_t *openings, int maxOpenings, int &numOpenings ) {
	numOpenings = 0;
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || !materials.flesh || !materials.stump ) {
		return NULL;
	}
	idCarveModel carve;
	Read( *md5, &materials, carve );
	const int numJoints = carve.jointParent.Num();

	bool changed = false;
	idList<carveOpening_t> found;
	for ( int i = 0; i < numOps; i++ ) {
		const carveOp_t &op = ops[i];
		found.Clear();
		if ( !op.split ) {
			changed |= carve.Hole( op.hole, &found );
			continue;
		}
		if ( op.cut.joint < 0 || op.cut.joint >= numJoints || op.cut.child <= 0 || op.cut.child >= numJoints || op.fallback < 0 || op.fallback >= numJoints ) {
			continue;		// a savegame made with another version of the model
		}
		byte keep[MAX_CARVE_JOINTS];
		for ( int j = 0; j < numJoints; j++ ) {
			keep[j] = op.KeepsJoint( j );
		}
		if ( !carve.Split( op.cut, op.keepFar, keep, op.fallback, &found ) ) {
			return NULL;
		}
		changed = true;
	}
	if ( !changed ) {
		return NULL;
	}
	int numMeshes = 0;
	for ( int m = 0; m < carve.meshes.Num(); m++ ) {
		numMeshes += carve.meshes[m]->tris.Num() > 0;
	}
	if ( numMeshes == 0 ) {
		return NULL;
	}

	idRenderModelMD5 *result = new idRenderModelMD5;
	result->name = md5->name;
	result->bounds = md5->bounds;
	result->purged = false;
	result->defaulted = false;
	result->reloadable = false;
	result->timeStamp = md5->timeStamp;
	result->joints.SetGranularity( 1 );
	result->joints.SetNum( numJoints );
	for ( int i = 0; i < numJoints; i++ ) {
		result->joints[i].name = md5->joints[i].name;
		result->joints[i].parent = carve.jointParent[i] >= 0 ? &result->joints[ carve.jointParent[i] ] : NULL;
	}
	result->defaultPose = md5->defaultPose;
	// filled in place: idMD5Mesh owns plain pointers and must never be copied by the list
	result->meshes.SetGranularity( 1 );
	result->meshes.SetNum( numMeshes );
	int next = 0;
	for ( int m = 0; m < carve.meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *carve.meshes[m];
		if ( mesh.tris.Num() == 0 ) {
			continue;
		}
		if ( mesh.touched || mesh.sourceMesh < 0 ) {
			WriteMesh( mesh, carve, result->meshes[next] );
		} else {
			ShareMesh( md5->meshes[mesh.sourceMesh], result->meshes[next] );
		}
		next++;
	}
	if ( openings ) {
		numOpenings = Min( found.Num(), maxOpenings );
		for ( int i = 0; i < numOpenings; i++ ) {
			openings[i] = found[i];
		}
	}
	return result;
}

void idModelCarverLocal::Free( idRenderModel *model ) {
	if ( model ) {
		renderModelManager->FreeModel( model );
	}
}

bool idModelCarverLocal::FindCut( const idRenderModel *model, const carveHole_t &hole, float boneScale, const byte *canCut, carveCut_t &cut ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 ) {
		return false;
	}
	idCarveModel carve;
	Read( *md5, NULL, carve );
	idList<int> skip;
	for ( int i = 0; i < carve.jointParent.Num(); i++ ) {
		if ( !canCut[i] ) {
			skip.Append( i );
		}
	}
	return carve.FindCut( hole, boneScale, skip, cut );
}

bool idModelCarverLocal::CutAtJoint( const idRenderModel *model, int child, int seed, carveCut_t &cut ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || child <= 0 || child >= md5->joints.Num() ) {
		return false;
	}
	idCarveModel carve;
	Read( *md5, NULL, carve );
	return carve.CutAtJoint( child, seed, cut );
}

bool idModelCarverLocal::CheckCut( const idRenderModel *model, carveCut_t &cut ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 ) {
		return false;
	}
	idCarveModel carve;
	Read( *md5, NULL, carve );
	return carve.CheckCut( cut );
}

int idModelCarverLocal::JointBounds( const idRenderModel *model, const byte *joints, int joint, idBounds &bounds ) {
	bounds.Clear();
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 ) {
		return 0;
	}
	idCarveModel carve;
	Read( *md5, NULL, carve );
	return carve.JointBounds( joints, joint, bounds );
}

void idModelCarverLocal::BindPose( const idRenderModel *model, int joint, idVec3 &origin, idMat3 &axis ) {
	origin.Zero();
	axis.Identity();
	const idRenderModelMD5 *md5 = MD5( model );
	if ( md5 && joint >= 0 && joint < md5->joints.Num() ) {
		idList<idJointMat> joints;
		BindJoints( *md5, joints );
		origin = joints[joint].ToVec3();
		axis = joints[joint].ToMat3();
	}
}
// End of Code Modification - Carving
