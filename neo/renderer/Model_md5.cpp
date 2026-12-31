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

	idRenderModelMD5: animated models. The file holds joints and, for every vertex, weights to joints; the game hands in the
	joints of the frame and the vertexes follow from them.

	Reading a file:			LoadModel, idMD5Mesh::ParseMesh
	Posing a model:			InstantiateDynamicModel, idMD5Mesh::PrepareSkinJob. Usually only the pose is noted here and the
							graphics card does the work, see GpuSkinning.h
	On the processor:		SkinSurfacesJob, for all monsters of a view at once
	Elbows, wrists:			r_jointBlend, R_MD5_SkinJoints; the same in R_MD5_PosedVertex and Vulkan/shaders/skin.comp
	Hits on a posed model:	ModelTrace

===============================================================================
*/

#include <atomic>	// Code Modification - GPU Skinning: for GpuSkinning.h
#include <memory>
#include <vector>

#include "sys/platform.h"
#include "framework/Session.h"
#include "renderer/tr_local.h"

#include "framework/GameProfile.h" // Code Modification - Quake 4 Render Options
#include "renderer/Model_local.h"
#include "framework/JobSystem.h" // Code Modification - Job System
#include "renderer/GpuSkinning.h" // Code Modification - GPU Skinning
#include "renderer/DecalVolumes.h"	// Code Modification - Decal Volumes
#include "renderer/Hair.h"	// Code Modification - Real Hair

static const char *MD5_SnapshotName = "_MD5_Snapshot_";

/***********************************************************************

	idMD5Mesh

***********************************************************************/

static int c_numVerts = 0;
static int c_numWeights = 0;
static int c_numWeightJoints = 0;

typedef struct vertexWeight_s {
	int							vert;
	int							joint;
	idVec3						offset;
	float						jointWeight;
} vertexWeight_t;

/*
====================
idMD5Mesh::idMD5Mesh
====================
*/
idMD5Mesh::idMD5Mesh() {
	scaledWeights	= NULL;
	weightIndex		= NULL;
	shader			= NULL;
	numTris			= 0;
	deformInfo		= NULL;
	surfaceNum		= 0;
	shared			= NULL;		// Code Modification - Carving
}

/*
====================
idMD5Mesh::~idMD5Mesh
====================
*/
idMD5Mesh::~idMD5Mesh() {
	// Code Modification - Carving: the last mesh that uses the data frees it
	if ( shared && --( *shared ) > 0 ) {
		return;
	}
	delete shared;
	// End of Code Modification - Carving
	Mem_Free16( scaledWeights );
	Mem_Free16( weightIndex );
	if ( deformInfo ) {
		R_FreeDeformInfo( deformInfo );
		deformInfo = NULL;
	}
}

/*
====================
idMD5Mesh::ParseMesh
====================
*/
void idMD5Mesh::ParseMesh( idLexer &parser, int numJoints, const idJointMat *joints ) {
	idToken		token;
	idToken		name;
	int			num;
	int			count;
	int			jointnum;
	idStr		shaderName;
	int			i, j;
	idList<int>	tris;
	idList<int>	firstWeightForVertex;
	idList<int>	numWeightsForVertex;
	int			maxweight;
	idList<vertexWeight_t> tempWeights;

	parser.ExpectTokenString( "{" );

	//
	// parse name
	//
	if ( parser.CheckTokenString( "name" ) ) {
		parser.ReadToken( &name );
	}

	//
	// parse shader
	//
	parser.ExpectTokenString( "shader" );

	parser.ReadToken( &token );
	shaderName = token;

	shader = declManager->FindMaterial( shaderName );

	//
	// parse texture coordinates
	//
	parser.ExpectTokenString( "numverts" );
	count = parser.ParseInt();
	if ( count < 0 ) {
		parser.Error( "Invalid size: %s", token.c_str() );
	}

	texCoords.SetNum( count );
	firstWeightForVertex.SetNum( count );
	numWeightsForVertex.SetNum( count );

	numWeights = 0;
	maxweight = 0;
	for( i = 0; i < texCoords.Num(); i++ ) {
		parser.ExpectTokenString( "vert" );
		parser.ParseInt();

		parser.Parse1DMatrix( 2, texCoords[ i ].ToFloatPtr() );

		firstWeightForVertex[ i ]	= parser.ParseInt();
		numWeightsForVertex[ i ]	= parser.ParseInt();

		if ( !numWeightsForVertex[ i ] ) {
			parser.Error( "Vertex without any joint weights." );
		}

		numWeights += numWeightsForVertex[ i ];
		if ( numWeightsForVertex[ i ] + firstWeightForVertex[ i ] > maxweight ) {
			maxweight = numWeightsForVertex[ i ] + firstWeightForVertex[ i ];
		}
	}

	//
	// parse tris
	//
	parser.ExpectTokenString( "numtris" );
	count = parser.ParseInt();
	if ( count < 0 ) {
		parser.Error( "Invalid size: %d", count );
	}

	tris.SetNum( count * 3 );
	numTris = count;
	for( i = 0; i < count; i++ ) {
		parser.ExpectTokenString( "tri" );
		parser.ParseInt();

		tris[ i * 3 + 0 ] = parser.ParseInt();
		tris[ i * 3 + 1 ] = parser.ParseInt();
		tris[ i * 3 + 2 ] = parser.ParseInt();
	}

	//
	// parse weights
	//
	parser.ExpectTokenString( "numweights" );
	count = parser.ParseInt();
	if ( count < 0 ) {
		parser.Error( "Invalid size: %d", count );
	}

	if ( maxweight > count ) {
		parser.Warning( "Vertices reference out of range weights in model (%d of %d weights).", maxweight, count );
	}

	tempWeights.SetNum( count );

	for( i = 0; i < count; i++ ) {
		parser.ExpectTokenString( "weight" );
		parser.ParseInt();

		jointnum = parser.ParseInt();
		if ( ( jointnum < 0 ) || ( jointnum >= numJoints ) ) {
			parser.Error( "Joint Index out of range(%d): %d", numJoints, jointnum );
		}

		tempWeights[ i ].joint			= jointnum;
		tempWeights[ i ].jointWeight	= parser.ParseFloat();

		parser.Parse1DMatrix( 3, tempWeights[ i ].offset.ToFloatPtr() );
	}

	// create pre-scaled weights and an index for the vertex/joint lookup
	scaledWeights = (idVec4 *) Mem_Alloc16( numWeights * sizeof( scaledWeights[0] ) );
	weightIndex = (int *) Mem_Alloc16( numWeights * 2 * sizeof( weightIndex[0] ) );
	memset( weightIndex, 0, numWeights * 2 * sizeof( weightIndex[0] ) );

	count = 0;
	for( i = 0; i < texCoords.Num(); i++ ) {
		num = firstWeightForVertex[i];
		for( j = 0; j < numWeightsForVertex[i]; j++, num++, count++ ) {
			scaledWeights[count].ToVec3() = tempWeights[num].offset * tempWeights[num].jointWeight;
			scaledWeights[count].w = tempWeights[num].jointWeight;
			weightIndex[count * 2 + 0] = tempWeights[num].joint * sizeof( idJointMat );
		}
		weightIndex[count * 2 - 1] = 1;
	}

	tempWeights.Clear();
	numWeightsForVertex.Clear();
	firstWeightForVertex.Clear();

	parser.ExpectTokenString( "}" );

	// update counters
	c_numVerts += texCoords.Num();
	c_numWeights += numWeights;
	c_numWeightJoints++;
	for ( i = 0; i < numWeights; i++ ) {
		c_numWeightJoints += weightIndex[i*2+1];
	}

	BuildDeformInfo( tris, joints );	// Code Modification - IQM Models: a function of its own, for LoadIQM()
}

/*
====================
idMD5Mesh::BuildDeformInfo
====================
*/
void idMD5Mesh::BuildDeformInfo( const idList<int> &tris, const idJointMat *joints ) {
	int i;

	//
	// build the information that will be common to all animations of this mesh:
	// silhouette edge connectivity and normal / tangent generation information
	//
	bool onStack;
	idDrawVert *verts = (idDrawVert*)Mem_MallocA( texCoords.Num()*sizeof(idDrawVert), onStack );

	for ( i = 0; i < texCoords.Num(); i++ ) {
		verts[i].Clear();
		verts[i].st = texCoords[i];
	}
	TransformVerts( verts, joints );
	deformInfo = R_BuildDeformInfo( texCoords.Num(), verts, tris.Num(), tris.Ptr(), shader->UseUnsmoothedTangents() );
	Mem_FreeA( verts, onStack );
}

// Code Modification - Joint Blending
idCVar r_jointBlend( "r_jointBlend", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much the skin between two bones follows the average of their motions instead of the average of their matrices: a bent elbow or knee keeps its volume, a twisted wrist or shoulder no longer pinches. 0 = the original blend, 1 = all the way",
	0.0f, 1.0f );

/*
====================
R_MD5_BlendJoints

	For the vertexes that hang on more than one joint
====================
*/
void R_MD5_BlendJoints( idDrawVert *verts, const int numVerts, const idJointMat *joints, const idJointDualQuat *skin, const float blend,
		const idVec4 *weights, const int *index ) {
	for ( int i = 0, j = 0; i < numVerts; i++ ) {
		const int first = j;
		while ( index[j * 2 + 1] == 0 ) {
			j++;
		}
		j++;
		if ( j - first > 1 ) {
			verts[i].xyz += blend * idJointDualQuat::BlendOffset( skin, joints, weights + first, index + first * 2, j - first );
		}
	}
}

/*
====================
R_MD5_SkinJoints

	Once per pose of a model, for all its meshes. NULL = the joints blend as they always did. A body that is made fat or
	thin has no pose its weights agree in, so it is left alone.
====================
*/
static std::shared_ptr<const md5Skin_t> R_MD5_SkinJoints( const idList<idJointMat> &skinBind, const struct renderEntity_s *ent, float &blend ) {
	blend = idMath::ClampFloat( 0.0f, 1.0f, r_jointBlend.GetFloat() );
	if ( blend <= 0.0f || skinBind.Num() == 0 || skinBind.Num() != ent->numJoints || ent->shaderParms[ SHADERPARM_MD5_SKINSCALE ] != 0.0f ) {
		blend = 0.0f;
		return std::shared_ptr<const md5Skin_t>();
	}
	const std::shared_ptr<md5Skin_t> skin = std::make_shared<md5Skin_t>( ent->numJoints );
	for ( int i = 0; i < ent->numJoints; i++ ) {
		idJointMat moved = skinBind[i];
		moved *= ent->joints[i];
		( *skin )[i].Set( moved );
	}
	return skin;
}
// End of Code Modification - Joint Blending

/*
====================
idMD5Mesh::TransformVerts
====================
*/
void idMD5Mesh::TransformVerts( idDrawVert *verts, const idJointMat *entJoints ) {
	SIMDProcessor->TransformVerts( verts, texCoords.Num(), entJoints, scaledWeights, weightIndex, numWeights );
}

/*
====================
idMD5Mesh::TransformScaledVerts

Special transform to make the mesh seem fat or skinny.  May be used for zombie deaths
====================
*/
void idMD5Mesh::TransformScaledVerts( idDrawVert *verts, const idJointMat *entJoints, float scale ) {
	idVec4 *tmpScaledWeights = (idVec4 *) _alloca16( numWeights * sizeof( scaledWeights[0] ) );
	// DG: for this effect to work, we must scale x, y, z but not w (when also scaling w it just shrinks)
	//     (still doesn't look right with all monsters, e.g. the fat zombies face looks real weird,
	//      but I don't think that can be fixed here)
	for( int i=0, n=numWeights; i < n; ++i ) {
		const idVec4& sw = this->scaledWeights[i];
		tmpScaledWeights[i].x = sw.x * scale;
		tmpScaledWeights[i].y = sw.y * scale;
		tmpScaledWeights[i].z = sw.z * scale;
		tmpScaledWeights[i].w = sw.w;
	}
	SIMDProcessor->TransformVerts( verts, texCoords.Num(), entJoints, tmpScaledWeights, weightIndex, numWeights );
}

// Code Modification - Job System: Multithreaded MD5 mesh skinning

// Only used when com_jobs is 1. Waking worker threads costs a few microseconds, so tiny models are
// still skinned inline; the threshold lets players tune that for their CPU.
idCVar r_jobsSkinningMinVerts( "r_jobsSkinningMinVerts", "1500", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"with com_jobs 1: minimum number of deformed vertexes of an MD5 model with several meshes before its meshes are skinned in parallel on job threads. 0 = never use jobs for skinning" );

typedef struct md5SkinJob_s {
	idMD5Mesh *				mesh;
	srfTriangles_t *		tri;
	const idJointMat *		joints;
	float					skinScale;
	bool					deriveTangents;
	// Code Modification - Joint Blending
	const idJointDualQuat *	skin;			// NULL = none
	float					jointBlend;
	// End of Code Modification - Joint Blending
} md5SkinJob_t;

// Code Modification - Parallel Monsters: while the batch is open, InstantiateDynamicModel() only allocates and queues its
// meshes. One job list then skins the meshes of every monster in view, so the cores share a crowd evenly instead
// of taking turns monster by monster. The snapshots have no vertexes and no bounds before the batch ends.
typedef struct {
	bool							open;
	idList<md5SkinJob_t>			jobs;
	idList<idRenderModelStatic *>	models;		// the snapshot each job belongs to
	std::vector<std::shared_ptr<const md5Skin_t>>	skins;	// Code Modification - Joint Blending: kept until the jobs ran
} md5SkinBatch_t;
static md5SkinBatch_t md5Batch;

/*
====================
R_MD5_BeginSkinBatch
====================
*/
void R_MD5_BeginSkinBatch( void ) {
	md5Batch.jobs.SetNum( 0, false );
	md5Batch.models.SetNum( 0, false );
	md5Batch.skins.clear();		// Code Modification - Joint Blending
	md5Batch.open = false;		// an error may have left the last one half way
}

/*
====================
R_MD5_QueueSkinning

	The batch is only open around the calls whose snapshots wait for R_MD5_EndSkinBatch(). An entity callback can
	instantiate a model for the game, which needs its vertexes at once and may free the model before the batch runs.
====================
*/
void R_MD5_QueueSkinning( bool queue ) {
	md5Batch.open = queue;
}
// End of Code Modification - Parallel Monsters

/*
====================
idMD5Mesh::PrepareSkinJob

The serial half of posing a mesh: everything that allocates memory or updates shared counters.
That includes the face planes R_DeriveTangents() would otherwise allocate on the job thread.
====================
*/
void idMD5Mesh::PrepareSkinJob( const struct renderEntity_s *ent, modelSurface_t *surf, bool deriveTangents,
		const idJointDualQuat *skin, float jointBlend, md5SkinJob_t &job ) {
	surf->shader = shader;

	if ( surf->geometry ) {
		R_MD5_FreePose( surf->geometry );	// Code Modification - GPU Skinning

		// if the number of verts and indexes are the same we can re-use the triangle surface
		// the number of indexes must be the same to assure the correct amount of memory is allocated for the facePlanes
		if ( surf->geometry->numVerts == deformInfo->numOutputVerts && surf->geometry->numIndexes == deformInfo->numIndexes ) {
			R_FreeStaticTriSurfVertexCaches( surf->geometry );
		} else {
			R_FreeStaticTriSurf( surf->geometry );
			surf->geometry = R_AllocStaticTriSurf();
		}
	} else {
		surf->geometry = R_AllocStaticTriSurf();
	}

	srfTriangles_t *tri = surf->geometry;
	R_ReferenceDeformInfo( tri, deformInfo );
	tri->tangentsCalculated = false;
	tri->facePlanesCalculated = false;

	if ( tri->verts == NULL ) {
		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		for ( int i = 0; i < deformInfo->numSourceVerts; i++ ) {
			tri->verts[i].Clear();
			tri->verts[i].st = texCoords[i];
		}
	}

	// do what R_DeriveTangents() would do with the frame allocator and the stats on this thread
	if ( deriveTangents && tri->dominantTris == NULL ) {
		tr.pc.c_tangentIndexes += tri->numIndexes;
		if ( !tri->facePlanes ) {
			R_AllocStaticTriSurfPlanes( tri, tri->numIndexes );
		}
	}

	job.mesh = this;
	job.tri = tri;
	job.joints = ent->joints;
	job.skinScale = ent->shaderParms[ SHADERPARM_MD5_SKINSCALE ];
	job.deriveTangents = deriveTangents;
	// Code Modification - Joint Blending
	job.skin = skin;
	job.jointBlend = jointBlend;
	// End of Code Modification - Joint Blending
}

/*
====================
idMD5Mesh::SkinSurfacesJob

The compute half. Every job owns its srfTriangles_t; the mesh,
deformInfo and joints are only read, so jobs never write shared memory.
====================
*/
void idMD5Mesh::SkinSurfacesJob( void *data, int begin, int end ) {
	md5SkinJob_t *jobs = (md5SkinJob_t *)data;

	for ( int j = begin; j < end; j++ ) {
		md5SkinJob_t &job = jobs[j];
		idMD5Mesh *mesh = job.mesh;
		srfTriangles_t *tri = job.tri;

		if ( job.skinScale != 0.0f ) {
			mesh->TransformScaledVerts( tri->verts, job.joints, job.skinScale );
		} else {
			mesh->TransformVerts( tri->verts, job.joints );
			// Code Modification - Joint Blending
			if ( job.skin ) {
				R_MD5_BlendJoints( tri->verts, mesh->texCoords.Num(), job.joints, job.skin, job.jointBlend, mesh->scaledWeights, mesh->weightIndex );
			}
			// End of Code Modification - Joint Blending
		}

		R_ReplicateMirroredVerts( tri );
		R_BoundTriSurf( tri );

		if ( job.deriveTangents ) {
			// If a surface is going to be have a lighting interaction generated, it will also have to call
			// R_DeriveTangents() to get normals, tangents, and face planes.  If it only
			// needs shadows generated, it will only have to generate face planes.  If it only
			// has ambient drawing, or is culled, no additional work will be necessary
			// The face planes were allocated by PrepareSkinJob(), the stats counted there too
			R_DeriveTangents( tri, false, false );
		}
	}
}

// End of Code Modification - Job System


// Code Modification - Parallel Monsters
/*
====================
R_MD5_EndSkinBatch
====================
*/
void R_MD5_EndSkinBatch( void ) {
	md5Batch.open = false;
	const int numJobs = md5Batch.jobs.Num();
	if ( numJobs == 0 ) {
		return;
	}
	jobSystem->ParallelFor( "md5SkinBatch", idMD5Mesh::SkinSurfacesJob, md5Batch.jobs.Ptr(), numJobs, 1 );
	// in the queued order, so the bounds are what the serial path gets
	for ( int i = 0; i < numJobs; i++ ) {
		md5Batch.models[i]->bounds.AddPoint( md5Batch.jobs[i].tri->bounds[0] );
		md5Batch.models[i]->bounds.AddPoint( md5Batch.jobs[i].tri->bounds[1] );
	}
	md5Batch.skins.clear();		// Code Modification - Joint Blending
}
// End of Code Modification - Parallel Monsters

/*
====================
idMD5Mesh::CalcBounds
====================
*/
idBounds idMD5Mesh::CalcBounds( const idJointMat *entJoints ) {
	idBounds	bounds;
	bool onStack;
	idDrawVert *verts = (idDrawVert*)Mem_MallocA( texCoords.Num()*sizeof(idDrawVert), onStack );

	TransformVerts( verts, entJoints );

	SIMDProcessor->MinMax( bounds[0], bounds[1], verts, texCoords.Num() );

	Mem_FreeA( verts, onStack );

	return bounds;
}

/*
====================
idMD5Mesh::NearestJoint
====================
*/
int idMD5Mesh::NearestJoint( int a, int b, int c ) const {
	int i, bestJoint, vertNum, weightVertNum;
	float bestWeight;

	// duplicated vertices might not have weights
	if ( a >= 0 && a < texCoords.Num() ) {
		vertNum = a;
	} else if ( b >= 0 && b < texCoords.Num() ) {
		vertNum = b;
	} else if ( c >= 0 && c < texCoords.Num() ) {
		vertNum = c;
	} else {
		// all vertices are duplicates which shouldn't happen
		return 0;
	}

	// find the first weight for this vertex
	weightVertNum = 0;
	for( i = 0; weightVertNum < vertNum; i++ ) {
		weightVertNum += weightIndex[i*2+1];
	}

	// get the joint for the largest weight
	bestWeight = scaledWeights[i].w;
	bestJoint = weightIndex[i*2+0] / sizeof( idJointMat );
	for( ; weightIndex[i*2+1] == 0; i++ ) {
		if ( scaledWeights[i].w > bestWeight ) {
			bestWeight = scaledWeights[i].w;
			bestJoint = weightIndex[i*2+0] / sizeof( idJointMat );
		}
	}
	return bestJoint;
}

/*
====================
idMD5Mesh::NumVerts
====================
*/
int idMD5Mesh::NumVerts( void ) const {
	return texCoords.Num();
}

/*
====================
idMD5Mesh::NumTris
====================
*/
int	idMD5Mesh::NumTris( void ) const {
	return numTris;
}

/*
====================
idMD5Mesh::NumWeights
====================
*/
int	idMD5Mesh::NumWeights( void ) const {
	return numWeights;
}

/***********************************************************************

	idRenderModelMD5

***********************************************************************/

/*
====================
idRenderModelMD5::ParseJoint
====================
*/
void idRenderModelMD5::ParseJoint( idLexer &parser, idMD5Joint *joint, idJointQuat *defaultPose ) {
	idToken	token;
	int		num;

	//
	// parse name
	//
	parser.ReadToken( &token );
	joint->name = token;

	//
	// parse parent
	//
	num = parser.ParseInt();
	if ( num < 0 ) {
		joint->parent = NULL;
	} else {
		if ( num >= joints.Num() - 1 ) {
			parser.Error( "Invalid parent for joint '%s'", joint->name.c_str() );
		}
		joint->parent = &joints[ num ];
	}

	//
	// parse default pose
	//
	parser.Parse1DMatrix( 3, defaultPose->t.ToFloatPtr() );
	parser.Parse1DMatrix( 3, defaultPose->q.ToFloatPtr() );
	defaultPose->q.w = defaultPose->q.CalcW();
}

/*
====================
idRenderModelMD5::InitFromFile
====================
*/
void idRenderModelMD5::InitFromFile( const char *fileName ) {
	name = fileName;
	LoadModel();
}

// Code Modification - IQM Models: the head and the joints of the file were part of LoadModel(). An .iqm needs them too.
/*
====================
idRenderModelMD5::ParseSkeleton

Returns the number of meshes that follow. poseMat3 gets a matrix per joint, to be freed with Mem_Free16().
====================
*/
int idRenderModelMD5::ParseSkeleton( idLexer &parser, idJointMat *&poseMat3 ) {
	int			version;
	int			i;
	int			num, numMeshes;
	int			parentNum;
	idToken		token;
	idJointQuat	*pose;
	idMD5Joint	*joint;

	parser.ExpectTokenString( MD5_VERSION_STRING );
	version = parser.ParseInt();

	if ( version != MD5_VERSION ) {
		parser.Error( "Invalid version %d.  Should be version %d\n", version, MD5_VERSION );
	}

	//
	// skip commandline
	//
	parser.ExpectTokenString( "commandline" );
	parser.ReadToken( &token );

	// parse num joints
	parser.ExpectTokenString( "numJoints" );
	num  = parser.ParseInt();
	joints.SetGranularity( 1 );
	joints.SetNum( num );
	defaultPose.SetGranularity( 1 );
	defaultPose.SetNum( num );
	poseMat3 = ( idJointMat * )Mem_Alloc16( num * sizeof( *poseMat3 ) );

	// parse num meshes
	parser.ExpectTokenString( "numMeshes" );
	numMeshes = parser.ParseInt();
	if ( numMeshes < 0 ) {
		parser.Error( "Invalid size: %d", numMeshes );
	}

	//
	// parse joints
	//
	parser.ExpectTokenString( "joints" );
	parser.ExpectTokenString( "{" );
	pose = defaultPose.Ptr();
	joint = joints.Ptr();
	for( i = 0; i < joints.Num(); i++, joint++, pose++ ) {
		ParseJoint( parser, joint, pose );
		poseMat3[ i ].SetRotation( pose->q.ToMat3() );
		poseMat3[ i ].SetTranslation( pose->t );
		if ( joint->parent ) {
			parentNum = joint->parent - joints.Ptr();
			pose->q = ( poseMat3[ i ].ToMat3() * poseMat3[ parentNum ].ToMat3().Transpose() ).ToQuat();
			pose->t = ( poseMat3[ i ].ToVec3() - poseMat3[ parentNum ].ToVec3() ) * poseMat3[ parentNum ].ToMat3().Transpose();
		}
	}
	parser.ExpectTokenString( "}" );
	return numMeshes;
}
// End of Code Modification - IQM Models

/*
====================
idRenderModelMD5::LoadModel

used for initial loads, reloadModel, and reloading the data of purged models
Upon exit, the model will absolutely be valid, but possibly as a default model
====================
*/
void idRenderModelMD5::LoadModel() {
	int			i;
	idLexer		parser( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	idJointMat *poseMat3;

	if ( !purged ) {
		PurgeModel();
	}
	purged = false;

	// Code Modification - IQM Models: an .iqm of the same name replaces the file
	if ( LoadIQM() ) {
		LoadHair();		// Code Modification - Real Hair
		BuildSkinBind();	// Code Modification - Joint Blending
		return;
	}
	// End of Code Modification - IQM Models

	if ( !parser.LoadFile( name ) ) {
		MakeDefaultModel();
		return;
	}

	// Code Modification - IQM Models
	const int numMeshes = ParseSkeleton( parser, poseMat3 );
	meshes.SetGranularity( 1 );
	meshes.SetNum( numMeshes );
	// End of Code Modification - IQM Models

	for( i = 0; i < meshes.Num(); i++ ) {
		parser.ExpectTokenString( "mesh" );
		meshes[ i ].ParseMesh( parser, defaultPose.Num(), poseMat3 );
	}

	//
	// calculate the bounds of the model
	//
	CalculateBounds( poseMat3 );
	Mem_Free16( poseMat3 );		// Code Modification - IQM Models

	// set the timestamp for reloadmodels
	fileSystem->ReadFile( name, NULL, &timeStamp );
	LoadHair();		// Code Modification - Real Hair
	BuildSkinBind();	// Code Modification - Joint Blending
}

// Code Modification - Joint Blending
/*
====================
idRenderModelMD5::BuildSkinBind

	Once the joints, the default pose and the meshes are there
====================
*/
void idRenderModelMD5::BuildSkinBind( void ) {
	skinBind.Clear();
	bool blends = false;
	for ( int m = 0; m < meshes.Num() && !blends; m++ ) {
		for ( int w = 0; w < meshes[m].numWeights && !blends; w++ ) {
			blends = meshes[m].weightIndex[w * 2 + 1] == 0;		// a vertex with another weight
		}
	}
	if ( !blends ) {
		return;
	}
	idList<idJointMat> bind;
	bind.SetNum( joints.Num() );
	skinBind.SetGranularity( 1 );
	skinBind.SetNum( joints.Num() );
	for ( int i = 0; i < joints.Num(); i++ ) {
		// LoadModel made the default pose relative to the parent
		idMat3 axis = defaultPose[i].q.ToMat3();
		idVec3 origin = defaultPose[i].t;
		if ( joints[i].parent ) {
			const idJointMat &parent = bind[ joints[i].parent - joints.Ptr() ];
			origin = parent.ToVec3() + origin * parent.ToMat3();
			axis = axis * parent.ToMat3();
		}
		bind[i].SetRotation( axis );
		bind[i].SetTranslation( origin );
		skinBind[i].SetRotation( axis.Transpose() );
		skinBind[i].SetTranslation( -( skinBind[i] * origin ) );
	}
}
// End of Code Modification - Joint Blending

/*
==============
idRenderModelMD5::Print
==============
*/
void idRenderModelMD5::Print() const {
	const idMD5Mesh	*mesh;
	int			i;

	common->Printf( "%s\n", name.c_str() );
	common->Printf( "Dynamic model.\n" );
	common->Printf( "Generated smooth normals.\n" );
	common->Printf( "    verts  tris weights material\n" );
	int	totalVerts = 0;
	int	totalTris = 0;
	int	totalWeights = 0;
	for( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		totalVerts += mesh->NumVerts();
		totalTris += mesh->NumTris();
		totalWeights += mesh->NumWeights();
		common->Printf( "%2i: %5i %5i %7i %s\n", i, mesh->NumVerts(), mesh->NumTris(), mesh->NumWeights(), mesh->shader->GetName() );
	}
	common->Printf( "-----\n" );
	common->Printf( "%4i verts.\n", totalVerts );
	common->Printf( "%4i tris.\n", totalTris );
	common->Printf( "%4i weights.\n", totalWeights );
	common->Printf( "%4i joints.\n", joints.Num() );
}

/*
==============
idRenderModelMD5::List
==============
*/
void idRenderModelMD5::List() const {
	int			i;
	const idMD5Mesh	*mesh;
	int			totalTris = 0;
	int			totalVerts = 0;

	for( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		totalTris += mesh->numTris;
		totalVerts += mesh->NumVerts();
	}
	common->Printf( " %4ik %3i %4i %4i %s(MD5)", Memory()/1024, meshes.Num(), totalVerts, totalTris, Name() );

	if ( defaulted ) {
		common->Printf( " (DEFAULTED)" );
	}

	common->Printf( "\n" );
}

/*
====================
idRenderModelMD5::CalculateBounds
====================
*/

void idRenderModelMD5::CalculateBounds( const idJointMat *entJoints ) {
	int			i;
	idMD5Mesh	*mesh;

	bounds.Clear();
	for( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		bounds.AddBounds( mesh->CalcBounds( entJoints ) );
	}
}

/*
====================
idRenderModelMD5::Bounds

This calculates a rough bounds by using the joint radii without
transforming all the points
====================
*/
idBounds idRenderModelMD5::Bounds( const renderEntity_t *ent ) const {

	if ( !ent ) {
		// this is the bounds for the reference pose
		return bounds;
	}

	return ent->bounds;
}

/*
====================
idRenderModelMD5::DrawJoints
====================
*/
void idRenderModelMD5::DrawJoints( const renderEntity_t *ent, const struct viewDef_s *view ) const {
	int					i;
	int					num;
	idVec3				pos;
	const idJointMat	*joint;
	const idMD5Joint	*md5Joint;
	int					parentNum;

	num = ent->numJoints;
	joint = ent->joints;
	md5Joint = joints.Ptr();
	for( i = 0; i < num; i++, joint++, md5Joint++ ) {
		pos = ent->origin + joint->ToVec3() * ent->axis;
		if ( md5Joint->parent ) {
			parentNum = md5Joint->parent - joints.Ptr();
			session->rw->DebugLine( colorWhite, ent->origin + ent->joints[ parentNum ].ToVec3() * ent->axis, pos );
		}

		session->rw->DebugLine( colorRed,	pos, pos + joint->ToMat3()[ 0 ] * 2.0f * ent->axis );
		session->rw->DebugLine( colorGreen,	pos, pos + joint->ToMat3()[ 1 ] * 2.0f * ent->axis );
		session->rw->DebugLine( colorBlue,	pos, pos + joint->ToMat3()[ 2 ] * 2.0f * ent->axis );
	}

	idBounds bounds;

	bounds.FromTransformedBounds( ent->bounds, vec3_zero, ent->axis );
	session->rw->DebugBounds( colorMagenta, bounds, ent->origin );

	if ( ( r_jointNameScale.GetFloat() != 0.0f ) && ( bounds.Expand( 128.0f ).ContainsPoint( view->renderView.vieworg - ent->origin ) ) ) {
		idVec3	offset( 0, 0, r_jointNameOffset.GetFloat() );
		float	scale;

		scale = r_jointNameScale.GetFloat();
		joint = ent->joints;
		num = ent->numJoints;
		for( i = 0; i < num; i++, joint++ ) {
			pos = ent->origin + joint->ToVec3() * ent->axis;
			session->rw->DrawText( joints[ i ].name, pos + offset, scale, colorWhite, view->renderView.viewaxis, 1 );
		}
	}
}

/*
====================
idRenderModelMD5::GetSurfaceMask

Code Modification - Quake 4 Render Options: MD5 bits are mesh indices, matched by the mesh material's name
====================
*/
int idRenderModelMD5::GetSurfaceMask( const char *surfaceName ) const {
	int mask = 0;
	if ( !surfaceName || !surfaceName[0] ) {
		return 0;
	}
	for ( int i = 0; i < meshes.Num() && i < 32; i++ ) {
		if ( meshes[i].shader && !idStr::Icmp( meshes[i].shader->GetName(), surfaceName ) ) {
			mask |= 1 << i;
		}
	}
	return mask;
}
// End of Code Modification - Quake 4 Render Options

/*
====================
idRenderModelMD5::InstantiateDynamicModel
====================
*/
idRenderModel *idRenderModelMD5::InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel ) {
	int					i, surfaceNum;
	idMD5Mesh			*mesh;
	idRenderModelStatic	*staticModel;

	if ( cachedModel && !r_useCachedDynamicModels.GetBool() ) {
		delete cachedModel;
		cachedModel = NULL;
	}

	if ( purged ) {
		common->DWarning( "model %s instantiated while purged", Name() );
		LoadModel();
	}

	if ( !ent->joints ) {
		common->Printf( "idRenderModelMD5::InstantiateDynamicModel: NULL joints on renderEntity for '%s'\n", Name() );
		delete cachedModel;
		return NULL;
	} else if ( ent->numJoints != joints.Num() ) {
		common->Printf( "idRenderModelMD5::InstantiateDynamicModel: renderEntity has different number of joints than model for '%s'\n", Name() );
		delete cachedModel;
		return NULL;
	}

	tr.pc.c_generateMd5++;

	if ( cachedModel ) {
		assert( dynamic_cast<idRenderModelStatic *>(cachedModel) != NULL );
		assert( idStr::Icmp( cachedModel->Name(), MD5_SnapshotName ) == 0 );
		staticModel = static_cast<idRenderModelStatic *>(cachedModel);
	} else {
		staticModel = new idRenderModelStatic;
		staticModel->InitEmpty( MD5_SnapshotName );
	}

	staticModel->bounds.Clear();

	if ( r_showSkel.GetInteger() ) {
		if ( ( view != NULL ) && ( !r_skipSuppress.GetBool() || !ent->suppressSurfaceInViewID || ( ent->suppressSurfaceInViewID != view->renderView.viewID ) ) ) {
			// only draw the skeleton
			DrawJoints( ent, view );
		}

		if ( r_showSkel.GetInteger() > 1 ) {
			// turn off the model when showing the skeleton
			staticModel->InitEmpty( MD5_SnapshotName );
			return staticModel;
		}
	}

	// Code Modification - Job System: Decide whether this model's meshes are skinned in parallel.
	// Off (original path) unless com_jobs is 1, the model has several meshes and enough vertexes.
	md5SkinJob_t *skinJobs = NULL;
	int numSkinJobs = 0;
	const bool deriveTangents = !r_useDeferredTangents.GetBool();
	if ( md5Batch.open ) {
		// every mesh goes into the batch, see R_MD5_BeginSkinBatch()
	} else	// Code Modification - Parallel Monsters
	if ( jobSystem->IsMultithreaded() && r_jobsSkinningMinVerts.GetInteger() > 0 && meshes.Num() > 1 ) {
		int totalVerts = 0;
		for ( i = 0; i < meshes.Num(); i++ ) {
			totalVerts += meshes[i].deformInfo->numOutputVerts;
		}
		if ( totalVerts >= r_jobsSkinningMinVerts.GetInteger() ) {
			skinJobs = (md5SkinJob_t *)_alloca( meshes.Num() * sizeof( md5SkinJob_t ) );
		}
	}
	// End of Code Modification - Job System

	// Code Modification - Joint Blending
	float jointBlend;
	const std::shared_ptr<const md5Skin_t> skin = R_MD5_SkinJoints( skinBind, ent, jointBlend );
	const idJointDualQuat *skinJoints = skin ? skin->data() : NULL;
	if ( skin && md5Batch.open ) {
		md5Batch.skins.push_back( skin );
	}
	// End of Code Modification - Joint Blending

	// create all the surfaces
	for( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		// avoid deforming the surface if it will be a nodraw due to a skin remapping
		// FIXME: may have to still deform clipping hulls
		const idMaterial *shader = mesh->shader;

		shader = R_RemapShaderBySkin( shader, ent->customSkin, ent->customShader );

		// Code Modification - Quake 4 Render Options: a mesh hidden through the Quake 4 surface mask is
		// treated like a skin nodraw, so it is neither skinned nor drawn nor shadowed
		const bool q4Hidden = Com_IsQuake4() && i < 32 && ( ent->q4.suppressSurfaceMask & ( 1 << i ) );
		// End of Code Modification - Quake 4 Render Options
		const bool noHair = mesh->shader->IsHair() && !R_Hair_IsShown();	// Code Modification - Real Hair
		if ( !shader || q4Hidden || noHair || ( !shader->IsDrawn() && !shader->SurfaceCastsShadow() ) ) {
			staticModel->DeleteSurfaceWithId( i );
			mesh->surfaceNum = -1;
			continue;
		}

		modelSurface_t *surf;

		if ( staticModel->FindSurfaceWithId( i, surfaceNum ) ) {
			mesh->surfaceNum = surfaceNum;
			surf = &staticModel->surfaces[surfaceNum];
		} else {

			// Remove Overlays before adding new surfaces
			idRenderModelOverlay::RemoveOverlaySurfacesFromModel( staticModel );

			mesh->surfaceNum = staticModel->NumSurfaces();
			surf = &staticModel->surfaces.Alloc();
			surf->geometry = NULL;
			surf->shader = NULL;
			surf->id = i;
		}


		// Code Modification - GPU Skinning: allocate only, the graphics card poses the vertexes
		std::shared_ptr<md5GpuMesh_t> gpuMesh = R_MD5_GpuMesh( mesh->deformInfo, shader, mesh->scaledWeights, mesh->weightIndex,
			mesh->numWeights, mesh->texCoords.Ptr() );
		if ( gpuMesh ) {
			md5SkinJob_t job;
			mesh->PrepareSkinJob( ent, surf, false, skinJoints, jointBlend, job );
			R_MD5_PoseOnGpu( job.tri, gpuMesh, mesh->deformInfo, ent->joints, ent->numJoints, ent->shaderParms[ SHADERPARM_MD5_SKINSCALE ],
				mesh->scaledWeights, mesh->weightIndex, mesh->numWeights, skin, jointBlend );
			staticModel->bounds.AddPoint( job.tri->bounds[0] );
			staticModel->bounds.AddPoint( job.tri->bounds[1] );
			continue;
		}
		// End of Code Modification - GPU Skinning

		// Code Modification - Parallel Monsters: allocate now, skinned with all other monsters by R_MD5_EndSkinBatch().
		// The tangents were left for the main thread, one surface at a time, when the surface was drawn first: the
		// largest part of its work with a crowd on screen. A surface drawn lit needs them anyway.
		if ( md5Batch.open ) {
			md5SkinJob_t job;
			mesh->PrepareSkinJob( ent, surf, deriveTangents || shader->ReceivesLighting(), skinJoints, jointBlend, job );
			md5Batch.jobs.Append( job );
			md5Batch.models.Append( staticModel );
			continue;
		}
		// End of Code Modification - Parallel Monsters

		// Code Modification - Job System: Allocate now, skin later on the job threads.
		if ( skinJobs != NULL ) {
			mesh->PrepareSkinJob( ent, surf, deriveTangents, skinJoints, jointBlend, skinJobs[numSkinJobs++] );
			continue;
		}
		// End of Code Modification - Job System

		md5SkinJob_t job;
		mesh->PrepareSkinJob( ent, surf, deriveTangents, skinJoints, jointBlend, job );
		idMD5Mesh::SkinSurfacesJob( &job, 0, 1 );

		staticModel->bounds.AddPoint( surf->geometry->bounds[0] );
		staticModel->bounds.AddPoint( surf->geometry->bounds[1] );
	}

	// Code Modification - Job System: Skin all prepared meshes in parallel, then accumulate the
	// bounds in the original mesh order so the result is identical to the serial path.
	if ( numSkinJobs > 0 ) {
		jobSystem->ParallelFor( "md5Skinning", idMD5Mesh::SkinSurfacesJob, skinJobs, numSkinJobs, 1 );
		for ( i = 0; i < numSkinJobs; i++ ) {
			staticModel->bounds.AddPoint( skinJobs[i].tri->bounds[0] );
			staticModel->bounds.AddPoint( skinJobs[i].tri->bounds[1] );
		}
	}
	// End of Code Modification - Job System

	return staticModel;
}

// Code Modification - Fast Model Traces
/*
====================
idRenderModelMD5::TracePose

The game's traces went against the snapshot that is drawn. A monster that moved since needs a new one, and the snapshot is
rebuilt in place, so the first sight check of a tic waited until the render thread, and with it the graphics card and vsync,
had finished the frame before. That undid the frame pipelining in every fight. The surfaces are the ones that
InstantiateDynamicModel() makes and idRenderWorldLocal::ModelTrace() looks at.
====================
*/
bool idRenderModelMD5::TracePose( const struct renderEntity_s *ent, const idVec3 &start, const idVec3 &end, const float radius,
		struct localTrace_s &hit, const idMaterial *&hitShader, int &hitJoint ) const {
	hit.fraction = 1.0f;
	if ( purged || !ent->joints || ent->numJoints != joints.Num() || Com_IsQuake4() ) {
		return false;
	}
	bool collisionSurface = false;
	for ( int i = 0; i < meshes.Num() && !collisionSurface; i++ ) {
		const idMaterial *shader = R_RemapShaderBySkin( meshes[i].shader, ent->customSkin, ent->customShader );
		collisionSurface = shader && ( shader->IsDrawn() || shader->SurfaceCastsShadow() ) && ( shader->GetSurfaceFlags() & SURF_COLLISION );
	}

	// The poses of the monsters traced last. One that didn't move since needs no work but the triangles around the line.
	// Costs memory only for the groups that were hit, 12 bytes per vertex.
	struct tracedMesh_t {
		srfTriangles_t				tri;		// just the counts, indexes and pose
		std::weak_ptr<md5GpuMesh_t>	mesh;
	};
	struct tracedModel_t {
		const idJointMat *			joints;
		int							used;
		std::vector<tracedMesh_t>	meshes;
	};
	const size_t maxTraced = 96;
	static thread_local std::vector<tracedModel_t> tracedModels;
	static thread_local int traceCount;
	traceCount++;
	size_t slot = 0;
	while ( slot < tracedModels.size() && tracedModels[slot].joints != ent->joints ) {
		slot++;
	}
	if ( slot == tracedModels.size() ) {
		if ( slot < maxTraced ) {
			tracedModels.push_back( tracedModel_t() );
		} else {
			slot = 0;
			for ( size_t i = 1; i < maxTraced; i++ ) {
				if ( tracedModels[i].used - tracedModels[slot].used < 0 ) {
					slot = i;
				}
			}
		}
		tracedModels[slot].joints = ent->joints;
	}
	tracedModel_t &cached = tracedModels[slot];
	cached.used = traceCount;
	while ( cached.meshes.size() < (size_t)meshes.Num() ) {
		cached.meshes.push_back( tracedMesh_t() );
		memset( (void *)&cached.meshes.back().tri, 0, sizeof( srfTriangles_t ) );
	}
	// Code Modification - Joint Blending: a shot has to hit the skin where it is drawn
	float jointBlend = idMath::ClampFloat( 0.0f, 1.0f, r_jointBlend.GetFloat() );
	if ( skinBind.Num() == 0 || ent->shaderParms[ SHADERPARM_MD5_SKINSCALE ] != 0.0f ) {
		jointBlend = 0.0f;
	}
	std::shared_ptr<const md5Skin_t> skin;	// made for the first mesh that has a new pose
	// End of Code Modification - Joint Blending
	bool traced = true;
	for ( int i = 0; i < meshes.Num() && traced; i++ ) {
		const idMD5Mesh &mesh = meshes[i];
		const idMaterial *shader = R_RemapShaderBySkin( mesh.shader, ent->customSkin, ent->customShader );
		if ( !shader || ( !shader->IsDrawn() && !shader->SurfaceCastsShadow() ) ) {
			continue;
		}
		if ( collisionSurface ) {
			if ( !( shader->GetSurfaceFlags() & SURF_COLLISION ) ) {
				continue;
			}
		} else if ( !shader->IsDrawn() || ( shader->Coverage() != MC_OPAQUE && shader->Coverage() != MC_PERFORATED ) ) {
			continue;
		}
		// Code Modification - Real Hair: a shot goes through the hair and hits the head
		if ( mesh.shader->IsHair() ) {
			continue;
		}
		// End of Code Modification - Real Hair
		const std::shared_ptr<md5GpuMesh_t> traceMesh = R_MD5_TraceMesh( mesh.deformInfo, mesh.scaledWeights, mesh.weightIndex,
			mesh.numWeights, mesh.texCoords.Ptr() );
		if ( !traceMesh ) {
			traced = false;		// used too seldom to be packed, or it can't be
			break;
		}
		srfTriangles_t &tri = cached.meshes[i].tri;
		const float skinScale = ent->shaderParms[ SHADERPARM_MD5_SKINSCALE ];
		tri.numIndexes = mesh.deformInfo->numIndexes;
		tri.indexes = mesh.deformInfo->indexes;
		tri.numVerts = mesh.deformInfo->numOutputVerts;
		if ( tri.pose && cached.meshes[i].mesh.lock() == traceMesh && tri.pose->skinScale == skinScale
				&& tri.pose->jointBlend == jointBlend	// Code Modification - Joint Blending
				&& tri.pose->joints.size() == (size_t)ent->numJoints
				&& memcmp( (const void *)tri.pose->joints.data(), (const void *)ent->joints, ent->numJoints * sizeof( idJointMat ) ) == 0 ) {
			tri.pose->mesh = traceMesh;
			tri.pose->weights = mesh.scaledWeights;		// another model may share the mesh
			tri.pose->weightIndex = mesh.weightIndex;
		} else {
			// Code Modification - Joint Blending
			if ( !skin && jointBlend > 0.0f ) {
				skin = R_MD5_SkinJoints( skinBind, ent, jointBlend );
			}
			// End of Code Modification - Joint Blending
			R_MD5_PoseOnGpu( &tri, traceMesh, mesh.deformInfo, ent->joints, ent->numJoints, skinScale,
				mesh.scaledWeights, mesh.weightIndex, mesh.numWeights, skin, jointBlend );
			cached.meshes[i].mesh = traceMesh;
			if ( !tri.pose->trace ) {
				tri.pose->trace.reset( new md5TraceCache_t );
			}
		}
		localTrace_t local;
		local.fraction = 1.0f;
		R_LocalTracePosed( local, start, end, radius, &tri );
		tri.pose->mesh.reset();		// a mesh goes with the last pose that uses it
		if ( local.fraction < hit.fraction ) {
			hit = local;
			hitShader = shader;
			// NearestJoint() counts through the weights of all vertexes before this one, tens of thousands
			hitJoint = 0;
			for ( int k = 0; k < 3; k++ ) {
				const int v = local.indexes[k];
				if ( v < 0 || v >= mesh.texCoords.Num() ) {
					continue;	// duplicated vertexes might not have weights
				}
				const uint32_t range = traceMesh->vertexWeights[v];
				int best = (int)( range >> 8 );
				// it never looks at the last weight, and damage zones have always gone by that
				for ( int j = best + 1; j < (int)( range >> 8 ) + (int)( range & 255 ) - 1; j++ ) {
					if ( mesh.scaledWeights[j].w > mesh.scaledWeights[best].w ) {
						best = j;
					}
				}
				hitJoint = mesh.weightIndex[best * 2] / (int)sizeof( idJointMat );
				break;
			}
		}
	}
	return traced;
}
// End of Code Modification - Fast Model Traces

// Code Modification - Decal Volumes
/*
====================
idRenderModelMD5::RestJoint
====================
*/
void idRenderModelMD5::RestJoint( int joint, float rows[12] ) const {
	// the default pose is relative to the parents
	idMat3 axis = mat3_identity;
	idVec3 origin = vec3_origin;
	for ( int i = joint; i >= 0; i = joints[i].parent ? (int)( joints[i].parent - joints.Ptr() ) : -1 ) {
		const idMat3 parent = RestPose( i ).q.ToMat3();
		origin = origin * parent + RestPose( i ).t;
		axis *= parent;
	}
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 3; c++ ) {
			rows[r * 4 + c] = axis[c][r];
		}
		rows[r * 4 + 3] = origin[r];
	}
}

/*
====================
idRenderModelMD5::RestMeshes

The vertexes are worked out once per mesh, for the first body of its kind that is hit, and go with the deform info.
====================
*/
void idRenderModelMD5::RestMeshes( idList<decalRestMesh_s> &list ) const {
	static uint32_t lastId;
	for ( int m = 0; m < meshes.Num(); m++ ) {
		deformInfo_t *deform = meshes[m].deformInfo;
		if ( !deform ) {
			continue;
		}
		if ( !deform->restXyz ) {
			idJointMat *rest = (idJointMat *)Mem_Alloc16( joints.Num() * sizeof( idJointMat ) );
			for ( int i = 0; i < joints.Num(); i++ ) {
				RestJoint( i, rest[i].ToFloatPtr() );
			}
			idDrawVert *verts = (idDrawVert *)Mem_ClearedAlloc( deform->numOutputVerts * sizeof( idDrawVert ) );
			SIMDProcessor->TransformVerts( verts, meshes[m].texCoords.Num(), rest, meshes[m].scaledWeights, meshes[m].weightIndex, meshes[m].numWeights );
			const int base = deform->numOutputVerts - deform->numMirroredVerts;
			for ( int i = 0; i < deform->numMirroredVerts; i++ ) {
				verts[base + i].xyz = verts[deform->mirroredVerts[i]].xyz;
			}
			deform->restXyz = (idVec3 *)R_StaticAlloc( deform->numOutputVerts * sizeof( idVec3 ) );
			for ( int i = 0; i < deform->numOutputVerts; i++ ) {
				deform->restXyz[i] = verts[i].xyz;
			}
			deform->restId = ++lastId;
			Mem_Free( verts );
			Mem_Free16( rest );
		}
		decalRestMesh_t mesh;
		mesh.indexes = deform->indexes;
		mesh.id = deform->restId;
		mesh.numVerts = deform->numOutputVerts;
		mesh.xyz = deform->restXyz;
		list.Append( mesh );
	}
}
// End of Code Modification - Decal Volumes

/*
====================
idRenderModelMD5::IsDynamicModel
====================
*/
dynamicModel_t idRenderModelMD5::IsDynamicModel() const {
	return DM_CACHED;
}

/*
====================
idRenderModelMD5::NumJoints
====================
*/
int idRenderModelMD5::NumJoints( void ) const {
	return joints.Num();
}

/*
====================
idRenderModelMD5::GetJoints
====================
*/
const idMD5Joint *idRenderModelMD5::GetJoints( void ) const {
	return joints.Ptr();
}

/*
====================
idRenderModelMD5::GetDefaultPose
====================
*/
const idJointQuat *idRenderModelMD5::GetDefaultPose( void ) const {
	return defaultPose.Ptr();
}

/*
====================
idRenderModelMD5::GetJointHandle
====================
*/
jointHandle_t idRenderModelMD5::GetJointHandle( const char *name ) const {
	const idMD5Joint *joint;
	int	i;

	joint = joints.Ptr();
	for( i = 0; i < joints.Num(); i++, joint++ ) {
		if ( idStr::Icmp( joint->name.c_str(), name ) == 0 ) {
			return ( jointHandle_t )i;
		}
	}

	return INVALID_JOINT;
}

/*
=====================
idRenderModelMD5::GetJointName
=====================
*/
const char *idRenderModelMD5::GetJointName( jointHandle_t handle ) const {
	if ( ( handle < 0 ) || ( handle >= joints.Num() ) ) {
		return "<invalid joint>";
	}

	return joints[ handle ].name;
}

/*
====================
idRenderModelMD5::NearestJoint
====================
*/
int idRenderModelMD5::NearestJoint( int surfaceNum, int a, int b, int c ) const {
	int i;
	const idMD5Mesh *mesh;

	if ( surfaceNum > meshes.Num() ) {
		// Code Modification - Carving: blood overlays come after the meshes, and a cut body has few meshes. No
		// reason to end the level: such a surface belongs to the root like any other unknown one
		return 0;
		// End of Code Modification - Carving
	}

	for ( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		if ( mesh->surfaceNum == surfaceNum ) {
			return mesh->NearestJoint( a, b, c );
		}
	}
	return 0;
}

/*
====================
idRenderModelMD5::TouchData

models that are already loaded at level start time
will still touch their materials to make sure they
are kept loaded
====================
*/
void idRenderModelMD5::TouchData() {
	idMD5Mesh	*mesh;
	int			i;

	for( mesh = meshes.Ptr(), i = 0; i < meshes.Num(); i++, mesh++ ) {
		declManager->FindMaterial( mesh->shader->GetName() );
	}
}

/*
===================
idRenderModelMD5::PurgeModel

frees all the data, but leaves the class around for dangling references,
which can regenerate the data with LoadModel()
===================
*/
void idRenderModelMD5::PurgeModel() {
	purged = true;
	joints.Clear();
	defaultPose.Clear();
	meshes.Clear();
	skinBind.Clear();	// Code Modification - Joint Blending
}

/*
===================
idRenderModelMD5::Memory
===================
*/
int	idRenderModelMD5::Memory() const {
	int		total, i;

	total = sizeof( *this );
	total += joints.MemoryUsed() + defaultPose.MemoryUsed() + meshes.MemoryUsed();
	total += skinBind.MemoryUsed();		// Code Modification - Joint Blending

	// count up strings
	for ( i = 0; i < joints.Num(); i++ ) {
		total += joints[i].name.DynamicMemoryUsed();
	}

	// count up meshes
	for ( i = 0 ; i < meshes.Num() ; i++ ) {
		const idMD5Mesh *mesh = &meshes[i];

		total += mesh->texCoords.MemoryUsed() + mesh->numWeights * ( sizeof( mesh->scaledWeights[0] ) + sizeof( mesh->weightIndex[0] ) * 2 );

		// sum up deform info
		total += sizeof( mesh->deformInfo );
		total += R_DeformInfoMemoryUsed( mesh->deformInfo );
	}
	return total;
}
