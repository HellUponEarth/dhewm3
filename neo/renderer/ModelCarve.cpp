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

	idModelCarverLocal: the thread that cuts models for the game (idTearManager), see ModelCarve.h.

	The game starts a task with Start and asks Finish every frame until it is done. Work does the cutting on the thread,
	with a copy of the mesh, so the game never waits. New kind of cut: Apply.

===============================================================================
*/

// before idlib's headers, which redefine names the standard library uses
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/GpuSkinning.h"
#include "renderer/ModelCarve.h"

/*
===============================================================================

	idModelCarverLocal

	Converts between the renderer's MD5 meshes and CarveMesh, see ModelCarve.h

===============================================================================
*/

class idModelCarverLocal : public idModelCarver {
public:
							idModelCarverLocal( void );

	virtual bool			CanCarve( const idRenderModel *model ) const;
	virtual idRenderModel *	Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const idMaterial *flesh );
	virtual void			Free( idRenderModel *model );
	virtual void			BindPose( const idRenderModel *model, int joint, idVec3 &origin, idMat3 &axis );
	virtual void			SetRestPose( const idRenderModel *model, const idJointQuat *pose, int numJoints );
	virtual int				Start( const idRenderModel *model, const carveJob_t &job, bool threaded );
	virtual bool			Finish( int job, const idRenderModel *model, carveResult_t &result );
	virtual void			Cancel( int job );
	virtual idRenderModel *	Tear( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveHole_t &hole, const idMaterial *flesh, softBody_t &soft, tetraFlesh_t *tetra );
	virtual int				Extras( const idRenderModel *model, const carveExtra_t **list );
	virtual int				Flaps( const idRenderModel *model, const carveFlap_t **list );
	virtual void			SetLooks( const carveLook_t *looks, int num );
	virtual idRenderModel *	Sinews( const idRenderModel *model, int seed, int num, float size, const idMaterial *flesh );
	virtual int				SkinCenter( const idRenderModel *model, int joint, idVec3 &center );
	void					Shutdown( void );
	void					FreeNow( void );

private:
	// one new model without the parts only the main thread can make
	typedef struct built_s {
		bool					valid;
		idCarveModel			carve;
		idMD5Mesh *				meshes;	// one per mesh of carve; empty where the source's is shared
		idList<carveOpening_t>	openings;
		int						boxVerts[MAX_CARVE_BOXES];
		idBounds				box[MAX_CARVE_BOXES];
	} built_t;

	typedef struct task_s {
		int					id;
		carveJob_t			job;
		built_t				built[2];		// [0] starts as the copy of the source model
		bool				haveCut;
		carveCut_t			cut;
		bool				tore;
		softBody_t			soft;
		tetraFlesh_t		tets;
		sliceResult_t		sliced;
		int					numTies;
		carveTie_t			ties[MAX_CARVE_TIES];
		int					pits;
		float				msec;
		bool				done;			// guarded by lock
		bool				cancelled;		// main thread only
	} task_t;
	// an explosion in a crowd is dozens of jobs. Each body has one at a time, so
	// different threads never work on the same model.
	enum { MAX_CARVE_THREADS = 4 };

	idList<idRenderModel *>	freed;	// see Free()

	// Everything the thread touches is in the task, a copy: the game can free or replace the model any time.
	idList<task_t *>		tasks;	// main thread only
	int						nextId;
	std::thread				threads[MAX_CARVE_THREADS];	// start with the first hole
	int						numThreads;
	std::mutex				lock;
	std::condition_variable	wake;
	std::deque<task_t *>	queue;
	bool					quit;

	static const idRenderModelMD5 *	MD5( const idRenderModel *model );
	static void				BindJoints( const idRenderModelMD5 &model, idList<idJointMat> &joints );
	static void				Read( const idRenderModelMD5 &model, const idMaterial *flesh, idCarveModel &out );
	static bool				Apply( idCarveModel &carve, const carveOp_t &op, bool &changed, idList<carveOpening_t> &openings );
	static bool				WriteMesh( const idCarveMesh &in, const idCarveModel &model, idMD5Mesh &out );
	static const idRenderModelMD5 *	Cut( const idRenderModel *model, const carveOp_t *ops, int numOps, const idMaterial *flesh, built_t &built, bool &changed );
	static void				WriteMeshes( built_t &built );
	static void				ShareMesh( const idMD5Mesh &in, idMD5Mesh &out );
	static void				MoveMesh( idMD5Mesh &in, idMD5Mesh &out );
	static idRenderModel *	Assemble( const idRenderModelMD5 &source, built_t &built, bool soft );
	static void				Copy( const idCarveModel &in, idCarveModel &out );
	static void				Work( task_t &task );
	static void				FreeTask( task_t *task );
	void					Run( void );
};

static idModelCarverLocal *modelCarver = NULL;		// not a static object: a fatal error exits without stopping the thread

/*
====================
R_GetModelCarver
====================
*/
idModelCarver *R_GetModelCarver( void ) {
	if ( !modelCarver ) {
		modelCarver = new idModelCarverLocal;
	}
	return modelCarver;
}

/*
====================
R_FreeCarvedModels
====================
*/
void R_FreeCarvedModels( void ) {
	if ( modelCarver ) {
		modelCarver->FreeNow();
	}
}

/*
====================
R_ShutdownModelCarver
====================
*/
void R_ShutdownModelCarver( void ) {
	// the object stays, because the game DLL still frees models through it when it is unloaded
	if ( modelCarver ) {
		modelCarver->Shutdown();
	}
}

/*
====================
idModelCarverLocal::MD5
====================
*/
const idRenderModelMD5 *idModelCarverLocal::MD5( const idRenderModel *model ) {
	const idRenderModelMD5 *md5 = dynamic_cast<const idRenderModelMD5 *>( model );
	if ( !md5 || md5->defaulted || md5->joints.Num() == 0 || md5->joints.Num() - md5->carveExtras.Num() > MAX_CARVE_JOINTS ) {
		return NULL;
	}
	if ( md5->purged ) {
		const_cast<idRenderModelMD5 *>( md5 )->LoadModel();
	}
	return md5->meshes.Num() ? md5 : NULL;
}

/*
====================
idModelCarverLocal::CanCarve
====================
*/
bool idModelCarverLocal::CanCarve( const idRenderModel *model ) const {
	return MD5( model ) != NULL;
}

/*
====================
idModelCarverLocal::BindJoints
====================
*/
void idModelCarverLocal::BindJoints( const idRenderModelMD5 &model, idList<idJointMat> &joints ) {
	joints.SetNum( model.joints.Num() );
	for ( int i = 0; i < model.joints.Num(); i++ ) {
		// LoadModel made the default pose relative to the parent
		idMat3 axis = model.RestPose( i ).q.ToMat3();
		idVec3 origin = model.RestPose( i ).t;
		if ( model.joints[i].parent ) {
			const idJointMat &parent = joints[ model.joints[i].parent - model.joints.Ptr() ];
			origin = parent.ToVec3() + origin * parent.ToMat3();
			axis = axis * parent.ToMat3();
		}
		joints[i].SetRotation( axis );
		joints[i].SetTranslation( origin );
	}
}

/*
====================
idModelCarverLocal::Read
====================
*/
void idModelCarverLocal::Read( const idRenderModelMD5 &model, const idMaterial *flesh, idCarveModel &out ) {
	idList<idJointMat> joints;
	BindJoints( model, joints );
	const int numJoints = joints.Num();
	out.extras = model.carveExtras;
	out.flaps = model.carveFlaps;
	out.fleshShader = flesh;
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
		}
		for ( int l = 1; l < MAX_CARVE_LOOKS && in.shader; l++ ) {
			if ( in.shader == idCarveModel::looks[l].inside ) {
				mesh->kind = CARVE_FLESH;
			} else if ( in.shader == idCarveModel::looks[l].rim ) {
				mesh->kind = CARVE_RIM;
			}
		}
		// eyes behind glass, glows and hair have no inside; nor do the caps of the limb stubs in some monster
		// meshes, which are never shown
		mesh->capped = in.shader && mesh->kind != CARVE_RIM && in.shader->Coverage() != MC_TRANSLUCENT && in.shader->GetCullType() != CT_TWO_SIDED &&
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

/*
====================
idModelCarverLocal::ShareMesh
====================
*/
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

/*
====================
idModelCarverLocal::WriteMesh
====================
*/
bool idModelCarverLocal::WriteMesh( const idCarveMesh &in, const idCarveModel &model, idMD5Mesh &out ) {
	const int numVerts = in.NumVerts();
	// R_BuildDeformInfo ends the level with an error on a bad index, which only
	// the main thread may do. None is known; this only keeps a mistake from taking the game down.
	for ( int i = 0; i < in.tris.Num(); i++ ) {
		if ( in.tris[i] < 0 || in.tris[i] >= numVerts ) {
			return false;
		}
	}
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
	R_MD5_PrepareMesh( out.deformInfo, out.scaledWeights, out.weightIndex, out.numWeights, out.texCoords.Ptr() );
	return true;
}

/*
====================
idModelCarverLocal::Apply

	false = this operation leaves nothing to draw
====================
*/
bool idModelCarverLocal::Apply( idCarveModel &carve, const carveOp_t &op, bool &changed, idList<carveOpening_t> &openings ) {
	const int numJoints = carve.NumBase();		// Split looks after the others
	openings.Clear();
	if ( !op.split ) {
		if ( !op.slash || op.hole.extents.x > 0.0f ) {
			changed |= carve.Hole( op.hole, &openings );
		}
		if ( op.slash ) {
			carve.Slash( op.flaps, op.hole );
			changed = true;
		}
		return true;
	}
	if ( op.cut.joint < 0 || op.cut.joint >= numJoints || op.cut.child < ( op.cut.numLine ? 0 : 1 ) || op.cut.child >= numJoints || op.fallback < 0 || op.fallback >= numJoints ) {
		return true;		// a savegame made with another version of the model
	}
	byte keep[MAX_CARVE_JOINTS];
	for ( int j = 0; j < numJoints; j++ ) {
		keep[j] = op.KeepsJoint( j );
	}
	changed = true;
	return carve.Split( op.cut, op.keepFar, keep, op.fallback, &openings );
}

/*
====================
idModelCarverLocal::WriteMeshes

	The expensive half of making a model; any thread
====================
*/
void idModelCarverLocal::WriteMeshes( built_t &built ) {
	built.meshes = new idMD5Mesh[ Max( built.carve.meshes.Num(), 1 ) ];
	int numMeshes = 0;
	for ( int m = 0; m < built.carve.meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *built.carve.meshes[m];
		if ( mesh.tris.Num() == 0 ) {
			continue;
		}
		numMeshes++;
		if ( ( mesh.touched || mesh.sourceMesh < 0 ) && !WriteMesh( mesh, built.carve, built.meshes[m] ) ) {
			built.valid = false;
			return;
		}
	}
	built.valid = numMeshes > 0;
}

/*
====================
idModelCarverLocal::MoveMesh
====================
*/
void idModelCarverLocal::MoveMesh( idMD5Mesh &in, idMD5Mesh &out ) {
	out.texCoords.Swap( in.texCoords );
	out.numWeights = in.numWeights;
	out.scaledWeights = in.scaledWeights;
	out.weightIndex = in.weightIndex;
	out.shader = in.shader;
	out.numTris = in.numTris;
	out.deformInfo = in.deformInfo;
	in.scaledWeights = NULL;
	in.weightIndex = NULL;
	in.deformInfo = NULL;
}

/*
====================
idModelCarverLocal::Assemble

	The cheap half, on the main thread: idStr and the counters of shared meshes are not safe anywhere else.
====================
*/
idRenderModel *idModelCarverLocal::Assemble( const idRenderModelMD5 &source, built_t &built, bool soft ) {
	if ( !built.valid ) {
		return NULL;
	}
	const idCarveModel &carve = built.carve;
	const int numJoints = carve.jointParent.Num();
	int numMeshes = 0;
	for ( int m = 0; m < carve.meshes.Num(); m++ ) {
		numMeshes += carve.meshes[m]->tris.Num() > 0;
	}
	idRenderModelMD5 *result = new idRenderModelMD5;
	result->name = source.name;
	result->bounds = source.bounds;
	result->purged = false;
	result->defaulted = false;
	result->reloadable = false;
	result->timeStamp = source.timeStamp;
	result->joints.SetGranularity( 1 );
	result->joints.SetNum( numJoints );
	for ( int i = 0; i < numJoints; i++ ) {
		result->joints[i].name = soft ? va( "soft%d", i ) :
			i < carve.NumBase() ? source.joints[i].name.c_str() : va( "flap%d", i );
		result->joints[i].parent = carve.jointParent[i] >= 0 ? &result->joints[ carve.jointParent[i] ] : NULL;
	}
	// a soft piece has joints of its own, none with a parent
	if ( soft ) {
		result->defaultPose.SetNum( numJoints );
		for ( int i = 0; i < numJoints; i++ ) {
			result->defaultPose[i].q = carve.jointAxis[i].ToQuat();
			result->defaultPose[i].t = carve.jointOrigin[i];
		}
	} else {
		result->defaultPose = source.defaultPose;
		result->restPose = source.restPose;
		// the pose is relative to the parent, which is the joint they are a copy of
		result->defaultPose.SetNum( numJoints );
		for ( int i = carve.NumBase(); i < numJoints; i++ ) {
			result->defaultPose[i].q.Set( 0.0f, 0.0f, 0.0f, 1.0f );
			result->defaultPose[i].t.Zero();
		}
		result->carveExtras = carve.extras;
		result->carveFlaps = carve.flaps;
	}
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
			MoveMesh( built.meshes[m], result->meshes[next] );
		} else {
			ShareMesh( source.meshes[mesh.sourceMesh], result->meshes[next] );
		}
		next++;
	}
	result->BuildSkinBind();	// joint blending, see r_jointBlend
	return result;
}

/*
====================
idModelCarverLocal::Cut

	Applies the cuts to a copy of the model. Returns the model, NULL if it can't be carved.
====================
*/
const idRenderModelMD5 *idModelCarverLocal::Cut( const idRenderModel *model, const carveOp_t *ops, int numOps, const idMaterial *flesh, built_t &built, bool &changed ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || !flesh ) {
		return NULL;
	}
	built.meshes = NULL;
	Read( *md5, flesh, built.carve );
	changed = false;
	for ( int i = 0; i < numOps; i++ ) {
		if ( !Apply( built.carve, ops[i], changed, built.openings ) ) {
			return NULL;
		}
	}
	return md5;
}

/*
====================
idModelCarverLocal::Carve
====================
*/
idRenderModel *idModelCarverLocal::Carve( const idRenderModel *model, const carveOp_t *ops, int numOps, const idMaterial *flesh ) {
	built_t built;
	bool changed;
	const idRenderModelMD5 *md5 = Cut( model, ops, numOps, flesh, built, changed );
	if ( !md5 ) {
		return NULL;
	}
	if ( !changed ) {
		return NULL;
	}
	WriteMeshes( built );
	idRenderModel *result = Assemble( *md5, built, false );
	delete[] built.meshes;
	return result;
}

/*
====================
idModelCarverLocal::Free

	With a render thread, freeing a model waits until the last frame is drawn. The
	game does this in its tic for every tear, which cost it a good part of a frame each time. The next scene has to
	wait for the same thing anyway, so the models go there.
====================
*/
void idModelCarverLocal::Free( idRenderModel *model ) {
	if ( model && quit ) {
		renderModelManager->FreeModel( model );		// no more scenes: the game DLL is being unloaded
	} else if ( model ) {
		freed.Append( model );
	}
}

/*
====================
idModelCarverLocal::FreeNow
====================
*/
void idModelCarverLocal::FreeNow( void ) {
	for ( int i = 0; i < freed.Num(); i++ ) {
		renderModelManager->FreeModel( freed[i] );
	}
	freed.SetNum( 0, false );
}

/*
===============================================================================

	jobs

===============================================================================
*/

/*
====================
idModelCarverLocal::idModelCarverLocal
====================
*/
idModelCarverLocal::idModelCarverLocal( void ) {
	nextId = 0;
	numThreads = 0;
	quit = false;
}

/*
====================
idModelCarverLocal::Copy
====================
*/
void idModelCarverLocal::Copy( const idCarveModel &in, idCarveModel &out ) {
	out.jointAxis = in.jointAxis;
	out.jointOrigin = in.jointOrigin;
	out.jointParent = in.jointParent;
	out.extras = in.extras;
	out.flaps = in.flaps;
	out.fleshShader = in.fleshShader;
	for ( int m = 0; m < in.meshes.Num(); m++ ) {
		out.meshes.Append( new idCarveMesh( *in.meshes[m] ) );
	}
}

/*
====================
idModelCarverLocal::Work

	Any thread
====================
*/
void idModelCarverLocal::Work( task_t &task ) {
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	carveJob_t &job = task.job;
	const idCarveModel &source = task.built[0].carve;
	if ( job.slice ) {
		if ( !source.PlanSlash( job.blade, job.canCut, job.ops[0].hole, job.ops[0].flaps, task.sliced ) ) {
			task.msec = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - start ).count();
			return;
		}
		job.ops[0].split = false;
		job.ops[0].slash = true;
		job.findCut = false;
		if ( task.sliced.sever && source.CutAtLine( job.blade, job.ops[0].hole, job.ops[0].flaps, task.sliced.left, task.cut ) ) {
			// it falls apart in a moment, there is nothing left to hang from
			task.haveCut = true;
			job.ops[0].flaps.sides = 0;
			job.ops[0].flaps.child = 0;
		}
	}
	carveHole_t *pits[MAX_CARVE_PITS + 1];
	int numPits = 0;
	for ( int p = 0; p < job.numPits; p++ ) {
		pits[numPits++] = &job.pits[p];
	}
	if ( job.onlyPits && job.numOps > 0 ) {
		pits[numPits++] = &job.ops[0].hole;
	}
	if ( numPits > 0 ) {
		source.PutOnSkin( pits, numPits );
	}
	bool burst = false;
	if ( job.burst > 0 ) {
		task.haveCut = burst = source.FitBurst( job.burst, job.burstAnywhere, job.burstAside, job.tearHole, task.cut );
		job.ops[0].hole = job.tearHole;
	} else if ( job.rend ) {
		task.haveCut = burst = source.PlanRend( job.blade, job.rendUp, job.tearHole, task.cut );
		job.ops[0].hole = job.tearHole;
	} else if ( job.findCut && job.numOps > 0 ) {
		// which bone is in the way has to be known before the chunk is gone
		idList<int> skip;
		for ( int i = 0; i < source.jointParent.Num(); i++ ) {
			if ( i >= source.NumBase() || !job.canCut[i] ) {
				skip.Append( i );
			}
		}
		task.haveCut = source.FindCut( job.ops[0].hole, job.boneScale, skip, task.cut );
	}
	if ( job.numOps > 1 ) {
		// both halves start from the same body
		Copy( source, task.built[1].carve );
	}
	if ( ( job.burst > 0 || job.rend ) && !burst ) {
		job.numOps = 0;		// no limb there
	}
	if ( job.tear && job.numOps == 1 && ( burst || source.FitTear( job.tearHole, job.tearDepth > 0.0f ? job.tearDepth : 0.37f ) ) ) {
		built_t &piece = task.built[1];
		Copy( source, piece.carve );
		if ( piece.carve.Chunk( job.tearHole, task.soft, job.tetra ? &task.tets : NULL ) ) {
			WriteMeshes( piece );
			task.tore = piece.valid;
		}
		if ( task.tore ) {
			job.ops[0].hole = job.tearHole;
		}
	}
	for ( int i = 0; i < job.numOps; i++ ) {
		built_t &built = task.built[i];
		bool changed = false;
		if ( !Apply( built.carve, job.ops[i], changed, built.openings ) ) {
			continue;
		}
		for ( int p = 0; p < job.numPits && i == 0; p++ ) {
			if ( built.carve.Hole( job.pits[p], &built.openings ) ) {
				task.pits |= 1 << p;
				changed = true;
			}
		}
		if ( !changed ) {
			continue;
		}
		if ( i == 0 && job.numTies > 0 && job.slice && !task.haveCut && job.ops[0].flaps.sides == 3 ) {
			task.numTies = built.carve.SlitTies( job.ops[0].hole, job.ops[0].hole.seed, job.numTies, task.ties );
		} else if ( i == 1 && job.numTies > 0 ) {
			task.numTies = idCarveModel::HalfTies( source, built.carve, job.ops[0].cut, job.numTies, task.ties );
		}
		WriteMeshes( built );
		for ( int b = 0; b < job.numBoxes; b++ ) {
			byte joints[MAX_CARVE_JOINTS];
			for ( int j = 0; j < MAX_CARVE_JOINTS; j++ ) {
				joints[j] = job.boxOf[j] == b + 1;
			}
			built.boxVerts[b] = built.carve.JointBounds( joints, job.boxJoint[b], built.box[b] );
		}
	}
	if ( task.haveCut ) {
		task.haveCut = source.CheckCut( task.cut );		// source has the hole by now
	}
	task.msec = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - start ).count();
}

/*
====================
idModelCarverLocal::Run
====================
*/
void idModelCarverLocal::Run( void ) {
	std::unique_lock<std::mutex> l( lock );
	for ( ;; ) {
		while ( queue.empty() && !quit ) {
			wake.wait( l );
		}
		if ( quit ) {
			break;
		}
		task_t *task = queue.front();
		queue.pop_front();
		l.unlock();
		Work( *task );
		l.lock();
		task->done = true;
	}
	l.unlock();
	R_FreeTriSurfThreadData();
}

/*
====================
idModelCarverLocal::Start
====================
*/
int idModelCarverLocal::Start( const idRenderModel *model, const carveJob_t &job, bool threaded ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || !job.flesh || quit ) {
		return 0;
	}
	task_t *task = new task_t;
	task->id = ++nextId;
	task->job = job;
	task->haveCut = false;
	task->cut = carveCut_t();
	memset( &task->sliced, 0, sizeof( task->sliced ) );
	task->tore = false;
	task->numTies = 0;
	task->pits = 0;
	task->msec = 0.0f;
	task->done = false;
	task->cancelled = false;
	for ( int i = 0; i < 2; i++ ) {
		task->built[i].valid = false;
		task->built[i].meshes = NULL;
		for ( int b = 0; b < MAX_CARVE_BOXES; b++ ) {
			task->built[i].boxVerts[b] = 0;
			task->built[i].box[b].Clear();
		}
	}
	Read( *md5, job.flesh, task->built[0].carve );
	tasks.Append( task );
	if ( !threaded ) {
		Work( *task );
		task->done = true;
		return task->id;
	}
	if ( numThreads == 0 ) {
		// a quarter of the processor: the game, the renderer and the jobs of the engine need the rest
		numThreads = idMath::ClampInt( 1, MAX_CARVE_THREADS, (int)std::thread::hardware_concurrency() / 4 );
		for ( int i = 0; i < numThreads; i++ ) {
			threads[i] = std::thread( &idModelCarverLocal::Run, this );
		}
	}
	{
		std::lock_guard<std::mutex> l( lock );
		queue.push_back( task );
	}
	wake.notify_one();
	return task->id;
}

/*
====================
idModelCarverLocal::FreeTask
====================
*/
void idModelCarverLocal::FreeTask( task_t *task ) {
	delete[] task->built[0].meshes;
	delete[] task->built[1].meshes;
	delete task;
}

/*
====================
idModelCarverLocal::Finish
====================
*/
bool idModelCarverLocal::Finish( int job, const idRenderModel *model, carveResult_t &result ) {
	result.haveCut = false;
	result.tore = false;
	result.numTies = 0;
	result.pits = 0;
	result.msec = 0.0f;
	memset( &result.sliced, 0, sizeof( result.sliced ) );
	for ( int i = 0; i < 2; i++ ) {
		result.halves[i].model = NULL;
		result.halves[i].numOpenings = 0;
		for ( int b = 0; b < MAX_CARVE_BOXES; b++ ) {
			result.halves[i].boxVerts[b] = 0;
			result.halves[i].box[b].Clear();
		}
	}
	int found = -1;
	for ( int i = tasks.Num() - 1; i >= 0; i-- ) {
		task_t *task = tasks[i];
		if ( task->id != job && !task->cancelled ) {
			continue;
		}
		bool done;
		{
			std::lock_guard<std::mutex> l( lock );
			done = task->done;
		}
		if ( task->id == job ) {
			if ( !done ) {
				return false;
			}
			found = i;
		} else if ( done ) {
			FreeTask( task );
			tasks.RemoveIndex( i );
			found -= found > i;
		}
	}
	const idRenderModelMD5 *md5 = MD5( model );
	if ( found < 0 || !md5 ) {
		Cancel( job );
		return true;
	}
	task_t *task = tasks[found];
	tasks.RemoveIndex( found );
	result.haveCut = task->haveCut;
	result.cut = task->cut;
	result.msec = task->msec;
	result.numTies = task->numTies;
	memcpy( result.ties, task->ties, sizeof( result.ties ) );
	result.pits = task->pits;
	result.firstPit = task->job.ops[0].hole;
	memcpy( result.pitHoles, task->job.pits, sizeof( result.pitHoles ) );
	result.sliced = task->sliced;
	if ( task->sliced.cut ) {
		result.slit = task->job.ops[0].hole;
		result.flaps = task->job.ops[0].flaps;
	}
	for ( int i = 0; i < task->job.numOps; i++ ) {
		carveHalf_t &half = result.halves[i];
		half.model = Assemble( *md5, task->built[i], false );
		if ( !half.model ) {
			continue;
		}
		half.numOpenings = Min( task->built[i].openings.Num(), MAX_CARVE_OPENINGS );
		for ( int o = 0; o < half.numOpenings; o++ ) {
			half.openings[o] = task->built[i].openings[o];
		}
		for ( int b = 0; b < MAX_CARVE_BOXES; b++ ) {
			half.boxVerts[b] = task->built[i].boxVerts[b];
			half.box[b] = task->built[i].box[b];
		}
	}
	if ( task->tore && result.halves[0].model ) {
		result.halves[1].model = Assemble( *md5, task->built[1], true );
		result.tore = result.halves[1].model != NULL;
		result.tearHole = task->job.tearHole;
		result.tetra = task->job.tetra;
		if ( result.tetra ) {
			result.tets = task->tets;
		} else {
			result.soft = task->soft;
		}
	}
	FreeTask( task );
	return true;
}

/*
====================
idModelCarverLocal::Cancel

	The thread may be in the middle of it, so the task goes when it is done.
====================
*/
void idModelCarverLocal::Cancel( int job ) {
	for ( int i = tasks.Num() - 1; i >= 0; i-- ) {
		task_t *task = tasks[i];
		task->cancelled |= task->id == job;
		if ( !task->cancelled ) {
			continue;
		}
		bool done;
		{
			std::lock_guard<std::mutex> l( lock );
			for ( std::deque<task_t *>::iterator it = queue.begin(); it != queue.end(); ++it ) {
				if ( *it == task ) {
					queue.erase( it );
					task->done = true;		// never started
					break;
				}
			}
			done = task->done;
		}
		if ( done ) {
			FreeTask( task );
			tasks.RemoveIndex( i );
		}
	}
}

/*
====================
idModelCarverLocal::Tear
====================
*/
idRenderModel *idModelCarverLocal::Tear( const idRenderModel *model, const carveOp_t *ops, int numOps, const carveHole_t &hole, const idMaterial *flesh, softBody_t &soft, tetraFlesh_t *tetra ) {
	built_t built;
	bool changed;
	const idRenderModelMD5 *md5 = Cut( model, ops, numOps, flesh, built, changed );
	if ( !md5 ) {
		return NULL;
	}
	if ( !built.carve.Chunk( hole, soft, tetra ) ) {
		return NULL;
	}
	WriteMeshes( built );
	idRenderModel *result = Assemble( *md5, built, true );
	delete[] built.meshes;
	return result;
}

/*
====================
idModelCarverLocal::Shutdown
====================
*/
void idModelCarverLocal::Shutdown( void ) {
	{
		std::lock_guard<std::mutex> l( lock );
		quit = true;
	}
	wake.notify_all();
	for ( int i = 0; i < numThreads; i++ ) {
		threads[i].join();
	}
	numThreads = 0;
	FreeNow();
	queue.clear();
	for ( int i = 0; i < tasks.Num(); i++ ) {
		FreeTask( tasks[i] );
	}
	tasks.Clear();
}

/*
====================
idModelCarverLocal::Extras
====================
*/
int idModelCarverLocal::Extras( const idRenderModel *model, const carveExtra_t **list ) {
	const idRenderModelMD5 *md5 = dynamic_cast<const idRenderModelMD5 *>( model );
	*list = md5 ? md5->carveExtras.Ptr() : NULL;
	return md5 ? md5->carveExtras.Num() : 0;
}

/*
====================
idModelCarverLocal::Flaps
====================
*/
int idModelCarverLocal::Flaps( const idRenderModel *model, const carveFlap_t **list ) {
	const idRenderModelMD5 *md5 = dynamic_cast<const idRenderModelMD5 *>( model );
	*list = md5 ? md5->carveFlaps.Ptr() : NULL;
	return md5 ? md5->carveFlaps.Num() : 0;
}

/*
====================
idModelCarverLocal::SetLooks
====================
*/
void idModelCarverLocal::SetLooks( const carveLook_t *looks, int num ) {
	for ( int i = 0; i < num && i < MAX_CARVE_LOOKS; i++ ) {
		idCarveModel::looks[i] = looks[i];
	}
}

/*
====================
idModelCarverLocal::Sinews
====================
*/
idRenderModel *idModelCarverLocal::Sinews( const idRenderModel *model, int seed, int num, float size, const idMaterial *flesh ) {
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || !flesh || num < 1 || num > MAX_CARVE_TIES ) {
		return NULL;
	}
	built_t built;
	built.meshes = NULL;
	built.carve.fleshShader = flesh;
	built.carve.Sinews( seed, num, size );
	WriteMeshes( built );
	idRenderModel *result = Assemble( *md5, built, true );
	delete[] built.meshes;
	return result;
}

/*
====================
idModelCarverLocal::SkinCenter
====================
*/
int idModelCarverLocal::SkinCenter( const idRenderModel *model, int joint, idVec3 &center ) {
	center.Zero();
	const idRenderModelMD5 *md5 = MD5( model );
	if ( !md5 || joint < 0 || joint >= md5->joints.Num() ) {
		return 0;
	}
	idCarveModel carve;
	Read( *md5, NULL, carve );
	idList<byte> below;
	below.SetNum( carve.jointParent.Num() );
	for ( int j = 0; j < below.Num(); j++ ) {
		below[j] = j == joint || ( carve.jointParent[j] >= 0 && below[ carve.jointParent[j] ] );
	}
	int num = 0;
	for ( int m = 0; m < carve.meshes.Num(); m++ ) {
		const idCarveMesh &mesh = *carve.meshes[m];
		for ( int v = 0; v < mesh.NumVerts(); v++ ) {
			float weight = 0.0f;
			for ( int w = mesh.firstWeight[v]; w < mesh.firstWeight[v + 1]; w++ ) {
				weight += below[ mesh.weights[w].joint ] ? mesh.weights[w].sw.w : 0.0f;
			}
			if ( weight > 0.5f ) {
				center += carve.VertPos( mesh, v );
				num++;
			}
		}
	}
	center *= 1.0f / Max( num, 1 );
	return num;
}

/*
====================
idModelCarverLocal::SetRestPose

	The model keeps the first pose it takes: savegames have the holes in it.
====================
*/
void idModelCarverLocal::SetRestPose( const idRenderModel *model, const idJointQuat *pose, int numJoints ) {
	idRenderModelMD5 *md5 = const_cast<idRenderModelMD5 *>( MD5( model ) );
	if ( !md5 || md5->restPose.Num() || numJoints != md5->joints.Num() ) {
		return;
	}
	idList<byte> skinned;
	skinned.SetNum( numJoints );
	memset( skinned.Ptr(), 0, numJoints );
	for ( int m = 0; m < md5->meshes.Num(); m++ ) {
		const idMD5Mesh &mesh = md5->meshes[m];
		for ( int w = 0; w < mesh.numWeights; w++ ) {
			if ( mesh.scaledWeights[w].w > 0.3f ) {
				skinned[ mesh.weightIndex[w * 2] / (int)sizeof( idJointMat ) ] = 1;
			}
		}
	}
	idList<idJointMat> stored, offered;
	BindJoints( *md5, stored );
	md5->restPose.SetGranularity( 1 );
	md5->restPose.SetNum( numJoints );
	for ( int i = 0; i < numJoints; i++ ) {
		md5->restPose[i] = pose[i];
	}
	BindJoints( *md5, offered );
	// folded up = three parts of the body in one spot that are a hand's width away from each other in the other pose
	for ( int i = 0; i < numJoints; i++ ) {
		int others[2];
		int num = 0;
		for ( int j = 0; j < numJoints && skinned[i]; j++ ) {
			if ( !skinned[j] || ( stored[i].ToVec3() - stored[j].ToVec3() ).LengthSqr() > Square( 0.1f ) ) {
				continue;
			}
			bool apart = ( offered[i].ToVec3() - offered[j].ToVec3() ).LengthSqr() > Square( 4.0f );
			for ( int k = 0; k < num; k++ ) {
				apart &= ( offered[ others[k] ].ToVec3() - offered[j].ToVec3() ).LengthSqr() > Square( 4.0f );
			}
			if ( apart ) {
				others[num++] = j;
			}
			if ( num == 2 ) {
				common->DPrintf( "'%s' is stored folded up, holes are cut in its ragdoll pose\n", md5->Name() );
				return;
			}
		}
	}
	md5->restPose.Clear();
}

/*
====================
idModelCarverLocal::BindPose
====================
*/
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
