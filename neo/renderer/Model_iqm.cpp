/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Loads IQM models (Inter-Quake Model, version 2), static and skinned. An .iqm next to a .lwo, .ase or .md5mesh of the same name
// replaces it, so the game's own files keep asking for the names they know. FileSystem_OpenNearest() decides which one counts:
// a mod's .iqm wins over the game's .lwo, and a later mod's .lwo wins over both.
//
// What an artist needs to know:
//  - The material of each mesh is the name of a Doom 3 material.
//  - A model that replaces an .md5mesh keeps the skeleton of that file: only the names of the bones have to match, in any order
//    and with any roll. Animations stay in .md5anim files; the ones inside the .iqm are not read.
//  - Up to 8 weights per vertex are read, 4 is what most exporters write.
//
// To add another vertex attribute: idIQMFile::Get().

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#ifdef D3_VULKAN
#include "libs/meshoptimizer/src/meshoptimizer.h"
#endif

/*
================================================================================================

	The file: a header of 32 bit numbers, then tables it points to. Little endian.

================================================================================================
*/

static const char IQM_MAGIC[16] = "INTERQUAKEMODEL";
static const unsigned int IQM_VERSION = 2;

typedef struct {
	char			magic[16];
	unsigned int	version, fileSize, flags;
	unsigned int	textBytes, textAt;
	unsigned int	meshes, meshesAt;
	unsigned int	arrays, vertexes, arraysAt;
	unsigned int	triangles, trianglesAt, adjacencyAt;
	unsigned int	joints, jointsAt;
	unsigned int	animation[14];					// poses, animations, frames, bounds, comments, extensions
} iqmHeader_t;

typedef struct {
	unsigned int	name, material;					// in the text block
	unsigned int	firstVertex, vertexes;
	unsigned int	firstTriangle, triangles;
} iqmMesh_t;

typedef struct {
	unsigned int	type, flags, format, size, at;	// size = numbers per vertex
} iqmArray_t;

typedef struct {
	unsigned int	name;
	int				parent;							// -1 = none
	float			translate[3], rotate[4], scale[3];	// relative to the parent
} iqmJoint_t;

typedef enum { IQM_POSITION, IQM_TEXCOORD, IQM_NORMAL, IQM_TANGENT, IQM_JOINTS, IQM_WEIGHTS, IQM_COLOR, IQM_ATTRIBUTES } iqmAttribute_t;
typedef enum { IQM_BYTE, IQM_UBYTE, IQM_SHORT, IQM_USHORT, IQM_INT, IQM_UINT, IQM_HALF, IQM_FLOAT, IQM_DOUBLE, IQM_FORMATS } iqmFormat_t;
static const int iqmFormatBytes[IQM_FORMATS] = { 1, 1, 2, 2, 4, 4, 2, 4, 8 };

static const int IQM_MAX_WEIGHTS = 8;

/*
===============================================================================

	idIQMFile

	An IQM file in memory, with every offset checked before it is used.

===============================================================================
*/

class idIQMFile {
public:
	idStr					name;
	ID_TIME_T				timestamp;
	iqmHeader_t				header;

							idIQMFile() { data = NULL; }
							~idIQMFile() { Mem_Free( data ); }

	// false when the model should come from the file with the original name
	bool					Open( const char *modelName );

	const iqmMesh_t &		Mesh( int i ) const { return ( (const iqmMesh_t *)( data + header.meshesAt ) )[i]; }
	const iqmJoint_t &		Joint( int i ) const { return ( (const iqmJoint_t *)( data + header.jointsAt ) )[i]; }
	const char *			Text( unsigned int at ) const { return at < header.textBytes ? (const char *)data + header.textAt + at : ""; }
	bool					Has( iqmAttribute_t a ) const { return arrays[a] != NULL; }
	int						Size( iqmAttribute_t a ) const { return arrays[a] ? arrays[a]->size : 0; }
	// reads up to count numbers of a vertex, the rest of out stays as it is. Whole numbers become 0..1 or -1..1, except joints
	void					Get( iqmAttribute_t a, int vertex, float *out, int count ) const;

	const idMaterial *		Material( const iqmMesh_t &mesh ) const;
	// the triangles of a mesh, counted from its first vertex, in the winding of the engine and in a good order for the card
	void					Triangles( const iqmMesh_t &mesh, bool keepOrder, idList<int> &indexes ) const;

private:
	byte *					data;
	const iqmArray_t *		arrays[IQM_ATTRIBUTES];

	bool					Check( int size );
};

/*
====================
IQM_Open
====================
*/
static bool IQM_Open( const char *modelName, idStr &iqmName, idFile *&file ) {
	iqmName = modelName;
	iqmName.SetFileExtension( "iqm" );
	bool original;
	file = FileSystem_OpenNearest( iqmName, modelName, original );
	if ( file && original ) {
		// for a model that is asked for as .iqm both names are the same and the first one wins
		fileSystem->CloseFile( file );
		file = NULL;
	}
	return file != NULL;
}

/*
====================
R_ModelFileTime
====================
*/
ID_TIME_T R_ModelFileTime( const char *modelName ) {
	ID_TIME_T time;
	fileSystem->ReadFile( modelName, NULL, &time );
	idStr iqmName;
	idFile *f;
	if ( IQM_Open( modelName, iqmName, f ) ) {
		time = Max( time, f->Timestamp() );
		fileSystem->CloseFile( f );
	}
	return time;
}

/*
====================
idIQMFile::Open
====================
*/
bool idIQMFile::Open( const char *modelName ) {
	idFile *f;
	if ( !IQM_Open( modelName, name, f ) ) {
		return false;
	}
	timestamp = f->Timestamp();
	const int size = f->Length();
	bool ok = size >= (int)sizeof( header );
	if ( ok ) {
		data = (byte *)Mem_Alloc( size );
		ok = f->Read( data, size ) == size && Check( size );
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "%s: damaged, or not an IQM version 2 with positions and triangles", name.c_str() );
	}
	return ok;
}

/*
====================
InFile
====================
*/
static bool InFile( unsigned int at, unsigned int count, unsigned int bytes, unsigned int size ) {
	return at % 4 == 0 && at <= size && (unsigned long long)count * bytes <= size - at;
}

/*
====================
Sane

	A single vertex at infinity makes the engine build shadows and lookup tables without end. Tested as whole numbers, because
	we compile with -ffinite-math-only, where a comparison doesn't find a NaN.
====================
*/
static bool Sane( const float *numbers, int count ) {
	for ( int i = 0; i < count; i++ ) {
		unsigned int bits;
		memcpy( &bits, &numbers[i], 4 );
		if ( ( bits & 0x7fffffff ) > 0x48000000 ) {		// 131072, the size of the largest level
			return false;
		}
	}
	return true;
}

/*
====================
idIQMFile::Check

	Everything the functions below read without looking again. The numbers are little endian like every platform we run on.
====================
*/
bool idIQMFile::Check( int fileSize ) {
	const unsigned int size = fileSize;
	memcpy( &header, data, sizeof( header ) );
	memset( arrays, 0, sizeof( arrays ) );
	if ( memcmp( header.magic, IQM_MAGIC, sizeof( IQM_MAGIC ) ) || header.version != IQM_VERSION ) {
		return false;
	}
	if ( !InFile( header.meshesAt, header.meshes, sizeof( iqmMesh_t ), size ) || !InFile( header.arraysAt, header.arrays, sizeof( iqmArray_t ), size )
		 || !InFile( header.trianglesAt, header.triangles, 12, size ) || !InFile( header.jointsAt, header.joints, sizeof( iqmJoint_t ), size )
		 || header.textAt > size || header.textBytes > size - header.textAt || !header.meshes || !header.triangles ) {
		return false;
	}
	if ( header.textBytes ) {
		data[header.textAt + header.textBytes - 1] = 0;
	}
	for ( unsigned int i = 0; i < header.arrays; i++ ) {
		const iqmArray_t *a = (const iqmArray_t *)( data + header.arraysAt ) + i;
		if ( a->type >= IQM_ATTRIBUTES ) {
			continue;		// custom ones
		}
		if ( a->format >= IQM_FORMATS || a->size < 1 || a->size > 16
			 || (unsigned long long)header.vertexes * a->size * iqmFormatBytes[a->format] > size || a->at > size - header.vertexes * a->size * iqmFormatBytes[a->format] ) {
			return false;
		}
		arrays[a->type] = a;
	}
	for ( unsigned int i = 0; i < header.meshes; i++ ) {
		const iqmMesh_t &m = Mesh( i );
		if ( m.firstVertex > header.vertexes || m.vertexes > header.vertexes - m.firstVertex
			 || m.firstTriangle > header.triangles || m.triangles > header.triangles - m.firstTriangle ) {
			return false;
		}
		const unsigned int *tri = (const unsigned int *)( data + header.trianglesAt ) + m.firstTriangle * 3;
		for ( unsigned int j = 0; j < m.triangles * 3; j++ ) {
			if ( tri[j] < m.firstVertex || tri[j] - m.firstVertex >= m.vertexes ) {
				return false;
			}
		}
	}
	for ( unsigned int i = 0; i < header.joints; i++ ) {
		// parents come first, as in .md5mesh files
		if ( Joint( i ).parent >= (int)i || !Sane( Joint( i ).translate, 10 ) ) {
			return false;
		}
	}
	static const iqmAttribute_t shape[] = { IQM_POSITION, IQM_TEXCOORD, IQM_NORMAL };
	for ( int a = 0; a < 3; a++ ) {
		for ( unsigned int v = 0; v < header.vertexes; v++ ) {
			float n[3] = { 0, 0, 0 };
			Get( shape[a], v, n, 3 );
			if ( !Sane( n, 3 ) ) {
				return false;
			}
		}
	}
	return Size( IQM_POSITION ) >= 3;
}

/*
====================
HalfToFloat
====================
*/
static float HalfToFloat( unsigned short h ) {
	const int exponent = ( h >> 10 ) & 31;
	const float m = (float)( h & 1023 ) / 1024.0f;
	const float v = exponent ? ldexpf( 1.0f + m, exponent - 15 ) : ldexpf( m, -14 );
	return h & 0x8000 ? -v : v;
}

template< class type > static float Whole( const byte *in, int i, float scale ) {
	type v;
	memcpy( &v, in + i * sizeof( type ), sizeof( type ) );
	return Max( (float)v / scale, -1.0f );
}

/*
====================
idIQMFile::Get
====================
*/
void idIQMFile::Get( iqmAttribute_t which, int vertex, float *out, int count ) const {
	const iqmArray_t *a = arrays[which];
	if ( !a ) {
		return;
	}
	const byte *in = data + a->at + (size_t)vertex * a->size * iqmFormatBytes[a->format];
	const bool plain = which == IQM_JOINTS;
	count = Min( count, (int)a->size );
	for ( int i = 0; i < count; i++ ) {
		switch ( a->format ) {
			case IQM_BYTE:		out[i] = Whole<signed char>( in, i, plain ? 1.0f : 127.0f ); break;
			case IQM_UBYTE:		out[i] = Whole<byte>( in, i, plain ? 1.0f : 255.0f ); break;
			case IQM_SHORT:		out[i] = Whole<short>( in, i, plain ? 1.0f : 32767.0f ); break;
			case IQM_USHORT:	out[i] = Whole<unsigned short>( in, i, plain ? 1.0f : 65535.0f ); break;
			case IQM_INT:		out[i] = Whole<int>( in, i, plain ? 1.0f : 2147483647.0f ); break;
			case IQM_UINT:		out[i] = Whole<unsigned int>( in, i, plain ? 1.0f : 4294967295.0f ); break;
			case IQM_HALF:		{ unsigned short h; memcpy( &h, in + i * 2, 2 ); out[i] = HalfToFloat( h ); break; }
			case IQM_FLOAT:		memcpy( &out[i], in + i * 4, 4 ); break;
			case IQM_DOUBLE:	{ double d; memcpy( &d, in + i * 8, 8 ); out[i] = (float)d; break; }
		}
	}
}

/*
====================
idIQMFile::Material
====================
*/
const idMaterial *idIQMFile::Material( const iqmMesh_t &mesh ) const {
	idStr material = Text( mesh.material );
	if ( !material.Length() ) {
		material = Text( mesh.name );
	}
	material.BackSlashesToSlashes();
	return declManager->FindMaterial( material );
}

/*
====================
idIQMFile::Triangles
====================
*/
void idIQMFile::Triangles( const iqmMesh_t &mesh, bool keepOrder, idList<int> &indexes ) const {
	const unsigned int *tri = (const unsigned int *)( data + header.trianglesAt ) + mesh.firstTriangle * 3;
	indexes.SetNum( mesh.triangles * 3 );
	for ( int i = 0; i < indexes.Num(); i++ ) {
		indexes[i] = tri[i] - mesh.firstVertex;
	}
	// Exporters disagree about the winding. The normals say which side is the front.
	if ( Has( IQM_NORMAL ) ) {
		int front = 0, back = 0;
		for ( int i = 0; i < indexes.Num(); i += 3 ) {
			idVec3 p[3], n[3];
			for ( int j = 0; j < 3; j++ ) {
				p[j].Zero();
				n[j].Zero();
				Get( IQM_POSITION, mesh.firstVertex + indexes[i + j], p[j].ToFloatPtr(), 3 );
				Get( IQM_NORMAL, mesh.firstVertex + indexes[i + j], n[j].ToFloatPtr(), 3 );
			}
			const float side = ( p[0] - p[1] ).Cross( p[2] - p[1] ) * ( n[0] + n[1] + n[2] );	// as in idPlane::FromPoints()
			front += side > 0.0f;
			back += side < 0.0f;
		}
		if ( back > front ) {
			for ( int i = 0; i < indexes.Num(); i += 3 ) {
				idSwap( indexes[i], indexes[i + 2] );
			}
		}
	}
#ifdef D3_VULKAN
	// neighbours next to each other, so the card transforms most vertexes once. Blended surfaces draw in the order of the file.
	if ( !keepOrder && indexes.Num() ) {
		idList<unsigned int> from;
		from.SetNum( indexes.Num() );
		memcpy( from.Ptr(), indexes.Ptr(), indexes.Num() * sizeof( int ) );
		meshopt_optimizeVertexCache( (unsigned int *)indexes.Ptr(), from.Ptr(), from.Num(), mesh.vertexes );
	}
#endif
}

/*
================================================================================================

	Static models

================================================================================================
*/

/*
====================
idRenderModelStatic::LoadIQM
====================
*/
bool idRenderModelStatic::LoadIQM( const char *fileName ) {
	idIQMFile file;
	if ( !file.Open( fileName ) ) {
		return false;
	}
	timeStamp = file.timestamp;
	idList<int> indexes;
	for ( unsigned int i = 0; i < file.header.meshes; i++ ) {
		const iqmMesh_t &mesh = file.Mesh( i );
		if ( !mesh.triangles ) {
			continue;
		}
		const idMaterial *material = file.Material( mesh );
		file.Triangles( mesh, material->Coverage() == MC_TRANSLUCENT, indexes );

		srfTriangles_t *tri = R_AllocStaticTriSurf();
		tri->generateNormals = !file.Has( IQM_NORMAL );
		tri->numVerts = mesh.vertexes;
		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		for ( int v = 0; v < tri->numVerts; v++ ) {
			idDrawVert &vert = tri->verts[v];
			float color[4] = { 1, 1, 1, 1 };
			vert.Clear();
			file.Get( IQM_POSITION, mesh.firstVertex + v, vert.xyz.ToFloatPtr(), 3 );
			file.Get( IQM_TEXCOORD, mesh.firstVertex + v, vert.st.ToFloatPtr(), 2 );
			file.Get( IQM_NORMAL, mesh.firstVertex + v, vert.normal.ToFloatPtr(), 3 );
			file.Get( IQM_COLOR, mesh.firstVertex + v, color, 4 );
			vert.normal.FixDegenerateNormal();
			for ( int c = 0; c < 4; c++ ) {
				vert.color[c] = (byte)idMath::ClampInt( 0, 255, (int)( color[c] * 255.0f + 0.5f ) );
			}
		}
		tri->numIndexes = indexes.Num();
		R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
		for ( int j = 0; j < tri->numIndexes; j++ ) {
			tri->indexes[j] = indexes[j];
		}

		// one surface for each material, like ConvertLWOToModelSurfaces()
		modelSurface_t *same = NULL;
		for ( int s = 0; s < surfaces.Num() && r_mergeModelSurfaces.GetBool() && !material->IsDiscrete(); s++ ) {
			if ( surfaces[s].shader == material ) {
				same = &surfaces[s];
				break;
			}
		}
		if ( same ) {
			srfTriangles_t *merged = R_MergeTriangles( same->geometry, tri );
			merged->generateNormals = tri->generateNormals;
			R_FreeStaticTriSurf( same->geometry );
			R_FreeStaticTriSurf( tri );
			same->geometry = merged;
		} else {
			modelSurface_t surf;
			memset( &surf, 0, sizeof( surf ) );
			surf.id = NumSurfaces();
			surf.shader = material;
			surf.geometry = tri;
			AddSurface( surf );
		}
	}
	return surfaces.Num() > 0;
}

/*
================================================================================================

	Skinned models

================================================================================================
*/

/*
====================
idRenderModelMD5::LoadReplacedSkeleton

	The skeleton of the .md5mesh that the model replaces: the game's animations and definitions fit no other.
	Returns false when there is no such file. bind gets a matrix per joint in the space of the model, to be freed with Mem_Free16().
====================
*/
bool idRenderModelMD5::LoadReplacedSkeleton( idJointMat *&bind ) {
	idLexer parser( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	if ( fileSystem->ReadFile( name, NULL, NULL ) <= 0 || !parser.LoadFile( name ) ) {
		return false;
	}
	ParseSkeleton( parser, bind );
	return true;
}

/*
====================
idRenderModelMD5::LoadIQMSkeleton
====================
*/
void idRenderModelMD5::LoadIQMSkeleton( const idIQMFile &file, idJointMat *&bind ) {
	const int num = file.header.joints;
	joints.SetGranularity( 1 );
	joints.SetNum( num );
	defaultPose.SetGranularity( 1 );
	defaultPose.SetNum( num );
	bind = (idJointMat *)Mem_Alloc16( num * sizeof( bind[0] ) );
	for ( int i = 0; i < num; i++ ) {
		const iqmJoint_t &j = file.Joint( i );
		joints[i].name = file.Text( j.name );
		joints[i].parent = j.parent < 0 ? NULL : &joints[j.parent];
		// The rows of idMat3 are the turned axes. Written out, because idQuat turns the other way round than the file's quaternion.
		const float x = j.rotate[0], y = j.rotate[1], z = j.rotate[2], w = j.rotate[3];
		const float s = 2.0f / Max( x * x + y * y + z * z + w * w, 1e-12f );
		idMat3 axis( 1 - s * ( y * y + z * z ), s * ( x * y + w * z ), s * ( x * z - w * y ),
					 s * ( x * y - w * z ), 1 - s * ( x * x + z * z ), s * ( y * z + w * x ),
					 s * ( x * z + w * y ), s * ( y * z - w * x ), 1 - s * ( x * x + y * y ) );
		idVec3 origin( j.translate[0], j.translate[1], j.translate[2] );
		defaultPose[i].q = axis.ToQuat();
		defaultPose[i].t = origin;
		if ( j.parent >= 0 ) {
			const idMat3 parent = bind[j.parent].ToMat3();
			origin = origin * parent + bind[j.parent].ToVec3();
			axis = axis * parent;
		}
		bind[i].SetRotation( axis );
		bind[i].SetTranslation( origin );
	}
}

/*
====================
idRenderModelMD5::LoadIQM

	The file has the vertexes in the bind pose and the engine wants an offset from each joint, like in .md5mesh files. The offsets are
	made with the bind pose of the skeleton the engine will use, not with the one in the file. So it doesn't matter how the
	modelling program turned the bones, as long as the body stands in the original pose.
====================
*/
bool idRenderModelMD5::LoadIQM( void ) {
	idIQMFile file;
	if ( !file.Open( name ) ) {
		return false;
	}
	if ( !file.header.joints || !file.Has( IQM_JOINTS ) || !file.Has( IQM_WEIGHTS ) ) {
		common->Warning( "%s has no skeleton or no weights, using %s", file.name.c_str(), name.c_str() );
		return false;
	}
	idJointMat *bind = NULL;
	const bool replaces = LoadReplacedSkeleton( bind );
	if ( !replaces ) {
		LoadIQMSkeleton( file, bind );
	}

	// joints of the file to those of the engine. A bone the original doesn't have moves with the next one up that it has.
	idList<int> jointFor;
	jointFor.SetNum( file.header.joints );
	int unknown = 0;
	for ( int i = 0; i < jointFor.Num(); i++ ) {
		jointFor[i] = replaces ? -1 : i;
		for ( int j = 0; j < joints.Num() && jointFor[i] < 0; j++ ) {
			if ( !joints[j].name.Icmp( file.Text( file.Joint( i ).name ) ) ) {
				jointFor[i] = j;
			}
		}
		if ( jointFor[i] < 0 ) {
			const int parent = file.Joint( i ).parent;
			jointFor[i] = parent >= 0 ? jointFor[parent] : 0;
			unknown++;
		}
	}
	if ( unknown ) {
		common->Warning( "%s: %d of %d bones are not in %s, their vertexes move with the bone above", file.name.c_str(), unknown, jointFor.Num(), name.c_str() );
	}

	int count = 0;
	for ( unsigned int i = 0; i < file.header.meshes; i++ ) {
		count += file.Mesh( i ).triangles ? 1 : 0;
	}
	meshes.SetGranularity( 1 );
	meshes.SetNum( count );
	const int perVertex = Min( Min( file.Size( IQM_JOINTS ), file.Size( IQM_WEIGHTS ) ), IQM_MAX_WEIGHTS );
	idList<int> indexes;
	count = 0;
	for ( unsigned int i = 0; i < file.header.meshes; i++ ) {
		const iqmMesh_t &from = file.Mesh( i );
		if ( !from.triangles ) {
			continue;
		}
		idMD5Mesh &mesh = meshes[count++];
		mesh.shader = file.Material( from );
		mesh.texCoords.SetNum( from.vertexes );
		// room for all weights, most vertexes have fewer
		mesh.scaledWeights = (idVec4 *)Mem_Alloc16( from.vertexes * perVertex * sizeof( mesh.scaledWeights[0] ) );
		mesh.weightIndex = (int *)Mem_Alloc16( from.vertexes * perVertex * 2 * sizeof( mesh.weightIndex[0] ) );
		mesh.numWeights = 0;
		for ( unsigned int v = 0; v < from.vertexes; v++ ) {
			const int vertex = from.firstVertex + v;
			idVec3 position( 0, 0, 0 );
			float joint[IQM_MAX_WEIGHTS] = { 0 }, weight[IQM_MAX_WEIGHTS] = { 0 };
			file.Get( IQM_POSITION, vertex, position.ToFloatPtr(), 3 );
			file.Get( IQM_JOINTS, vertex, joint, perVertex );
			file.Get( IQM_WEIGHTS, vertex, weight, perVertex );
			mesh.texCoords[v].Zero();
			file.Get( IQM_TEXCOORD, vertex, mesh.texCoords[v].ToFloatPtr(), 2 );

			float sum = 0.0f;
			for ( int k = 0; k < perVertex; k++ ) {
				if ( weight[k] <= 0.0f || (unsigned int)(int)joint[k] >= (unsigned int)jointFor.Num() ) {
					weight[k] = 0.0f;
				}
				sum += weight[k];
			}
			if ( sum <= 0.0f ) {
				joint[0] = 0.0f;		// forgotten by the artist: it moves with the first bone
				weight[0] = sum = 1.0f;
			}
			for ( int k = 0; k < perVertex; k++ ) {
				if ( weight[k] <= 0.0f ) {
					continue;
				}
				const int j = jointFor[(int)joint[k]];
				const float w = weight[k] / sum;
				const int n = mesh.numWeights++;
				mesh.scaledWeights[n].ToVec3() = ( position - bind[j].ToVec3() ) * bind[j].ToMat3().Transpose() * w;
				mesh.scaledWeights[n].w = w;
				mesh.weightIndex[n * 2 + 0] = j * sizeof( idJointMat );
				mesh.weightIndex[n * 2 + 1] = 0;
			}
			mesh.weightIndex[mesh.numWeights * 2 - 1] = 1;		// last one of this vertex
		}
		file.Triangles( from, mesh.shader->Coverage() == MC_TRANSLUCENT, indexes );
		mesh.numTris = indexes.Num() / 3;
		mesh.BuildDeformInfo( indexes, bind );
	}
	CalculateBounds( bind );
	Mem_Free16( bind );
	timeStamp = file.timestamp;
	return true;
}
