/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

//
// Real 3D geometry from textures, for the brushes and patches of a map.
//
// User, 2026-12-23: generate real 3D data from a texture in game, in real time, that works with the path tracing.
// What was there before could not do that: the compute tessellation made new vertexes every frame, so ray tracing it
// meant rebuilding the acceleration structures every frame (20-31 ms at 1080p) and the path tracer was given the flat
// walls instead; silhouette parallax mapping never makes geometry at all.
//
// Here a surface near the camera gets a mesh with the shape of its texture ONCE: background threads build it
// (renderer/ReliefMesh.cpp), it goes into the GPU scene's static pools with its meshlets, and from then on it is an
// ordinary static mesh. Rasterizer, shadows, GI, reflections and the path tracer all see the same triangles, the
// acceleration structure is built once, and a still camera costs nothing per frame. When the camera has moved so far
// that the detail no longer fits its distance, a new mesh is built in the background while the old one stays.
//
// Where the heights come from: the material's displacementMap (a height map), or else its normal map, whose slopes
// are integrated back into heights. They are worked out once per texture at level load on the same threads and
// cached in reliefcache/ under the save path.
//
// Threads and data: the height fields are requested by the main thread while the back end is idle
// (VK_Relief_LoadWorld), since images can't be decoded anywhere else. Everything per surface belongs to the back
// end's thread. The background threads only see jobs, which own copies of all they need.
//
// Cost: about 45 bytes per triangle in the pools plus its acceleration structure (r_vkReliefMaxTriangles limits it),
// one BLAS build per new mesh (r_vkReliefUploadTriangles limits them per frame), 1 MB of memory per material.
//
// Static models of the level (crates, pipes, machinery) get the same (user, 2026-12-23: props that don't move). Many
// instances share a model, each at its own distance, so a prop's mesh isn't made for a camera position but for a range
// of distances (PROP_LEVELS), and every instance draws the one for where it is. Thin parts get less depth.
//
// Left out: animated models, weapons and gibs, decals, translucent, two sided, swaying and polygon offset
// materials, and bump maps with a texture matrix. Collision stays with the original brushes, so by default the relief
// only goes into the wall.

#include <nvrhi/nvrhi.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <algorithm>

#include "sys/platform.h"
#include "idlib/containers/UnionFind.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "framework/Session.h"
#include "framework/StreamingIO.h"
#include "framework/DeclSkin.h"

#include "renderer/ReliefMesh.h"
#include "renderer/Vulkan/vk_local.h"

typedef char reliefVertSizeCheck_t[sizeof( reliefVert_t ) == sizeof( idDrawVert ) ? 1 : -1];
typedef char reliefVertColorCheck_t[offsetof( reliefVert_t, color ) == offsetof( idDrawVert, color ) ? 1 : -1];
typedef char reliefIndexSizeCheck_t[sizeof( glIndex_t ) == sizeof( int ) ? 1 : -1];

idCVar r_vkRelief( "r_vkRelief", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"real 3D geometry from the height or normal maps of map brushes, seen by path tracing and ray tracing too (turning it on needs vid_restart and a map load)" );
idCVar r_vkReliefProps( "r_vkReliefProps", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"static models of the level (crates, pipes, machinery) get real 3D geometry too (turning it on needs reloadRelief or a map load)" );
idCVar r_vkReliefAuto( "r_vkReliefAuto", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"materials without a displacementMap get their heights from the normal map (reloadRelief or a map load applies it)" );
idCVar r_vkReliefScale( "r_vkReliefScale", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of every relief's depth", 0.0f, 16.0f );
idCVar r_vkReliefAutoScale( "r_vkReliefAutoScale", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"scale of the depth recovered from normal maps (1 = as deep as their slopes say)", 0.0f, 16.0f );
idCVar r_vkReliefMaxDepth( "r_vkReliefMaxDepth", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"deepest relief in world units", 0.0f, 64.0f );
idCVar r_vkReliefFade( "r_vkReliefFade", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"world units over which the relief fades in next to the edges of a surface, which can't move", 0.05f, 32.0f );
idCVar r_vkReliefOutward( "r_vkReliefOutward", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"let heights above the material's bias stand out of the original surface instead of only going into it" );
idCVar r_vkReliefPixels( "r_vkReliefPixels", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"allowed error of a relief mesh in pixels (larger = fewer triangles)", 0.25f, 16.0f );
idCVar r_vkReliefPropPixels( "r_vkReliefPropPixels", "2", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"the same for props, of which many are in view", 0.25f, 16.0f );
idCVar r_vkReliefPropTriangles( "r_vkReliefPropTriangles", "1000000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most triangles of all props' relief meshes, on top of r_vkReliefMaxTriangles (pool memory, needs vid_restart)", 50000, 20000000 );
idCVar r_vkReliefMinError( "r_vkReliefMinError", "0.05", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"relief meshes are never more precise than this, in world units", 0.005f, 4.0f );
idCVar r_vkReliefDistance( "r_vkReliefDistance", "2048", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"world units beyond which surfaces stay flat", 64.0f, 65536.0f );
idCVar r_vkReliefMaxTriangles( "r_vkReliefMaxTriangles", "4000000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most triangles of the relief meshes of walls and floors; over it they get coarser (pool memory, needs vid_restart)", 100000, 40000000 );
idCVar r_vkReliefUploadTriangles( "r_vkReliefUploadTriangles", "150000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most new relief triangles per frame (a bigger mesh comes alone), limits the cost of a frame's BLAS builds", 1000, 10000000 );
idCVar r_vkReliefTextureSize( "r_vkReliefTextureSize", "512", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"resolution of the height data of a texture (power of two; reloadRelief or a map load applies it)", 64, 2048 );
idCVar r_vkReliefThreads( "r_vkReliefThreads", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"background threads that build relief meshes while playing, 0 = by the number of CPU cores (needs vid_restart)", 0, 32 );
idCVar r_vkReliefCache( "r_vkReliefCache", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"keep the height data of textures in reliefcache/ for the next load" );
idCVar r_vkShowRelief( "r_vkShowRelief", "0", CVAR_RENDERER | CVAR_BOOL,
	"print the state of the relief meshes every frame" );

/*
================================================================================================

	Background threads

================================================================================================
*/

typedef enum {
	RSRC_WORKING,
	RSRC_READY,
	RSRC_NONE			// flat, or the image is missing
} reliefSourceState_t;

// the heights of one texture. Written by one thread, then published through state.
typedef struct reliefSource_s {
	std::string				program;	// image program
	bool					isHeightMap;
	bool					atlas;		// of a prop, from a normal map
	reliefField_t			field;
	std::atomic<int>		state;
	bool					saveCache;	// main thread: not in the cache yet
	int						request;	// main thread: the I/O threads look for its cache file, 0 = done
	bool					needsImage;	// what they found: not in the cache
	std::vector<uint8_t>	rgba;		// input, empty when the heights came from the cache
	int						width, height;
	int						size;
							reliefSource_s() : isHeightMap( false ), atlas( false ), state( RSRC_WORKING ), saveCache( false ), request( 0 ), needsImage( false ), width( 0 ), height( 0 ), size( 0 ) {}
							~reliefSource_s() { if ( request ) { StreamIO_Release( request ); } }	// may still be reading into it
} reliefSource_t;

typedef struct {
	// input
	uint64_t								ticket;	// 0: a height field job (source), else a mesh
	std::shared_ptr<reliefSource_t>			source;
	std::vector<reliefVert_t>				verts;
	std::vector<int>						indexes;
	reliefParms_t							parms;
	std::shared_ptr<std::vector<float> >	solid;	// parms.solid
	std::vector<float>						others;	// parms.others (Relief Contact Fix)
	std::shared_ptr<const std::vector<idVec3> >	worldTris;	// that others is picked from, null = none
	float									modelMatrix[16];
	// output
	reliefResult_t							result;
	reliefMesh_t							mesh;
	vkMeshletData_t							meshlets;
} reliefJob_t;

typedef std::shared_ptr<reliefJob_t> reliefJobPtr_t;

// named: MSVC names an anonymous struct after its variable, and the linker then merges the constructors of two
// files that use the same variable name
static struct reliefThreads_s {
	std::mutex						lock;
	std::condition_variable			wake;			// for the threads
	std::condition_variable			finished;		// for the main thread
	std::vector<std::thread>		threads;
	int								playThreads;	// that take mesh jobs; the others only help with the height fields
	bool							quit;
	std::deque<reliefJobPtr_t>		fieldJobs;
	std::deque<reliefJobPtr_t>		meshJobs;
	std::deque<reliefJobPtr_t>		done;			// meshes
	int								fieldsLeft;		// queued or running
	size_t							fieldBytes;		// of the images waiting
} vkrq;

/*
====================
VK_Relief_RunField
====================
*/
static void VK_Relief_RunField( reliefSource_t &src ) {
	bool ok = false;
	try {
		if ( src.rgba.empty() ) {
			Relief_BuildErrors( src.field );	// from the cache
			ok = true;
		} else if ( src.isHeightMap ) {
			ok = Relief_FieldFromHeights( src.rgba.data(), src.width, src.height, src.size, src.field );
		} else {
			ok = Relief_FieldFromNormals( src.rgba.data(), src.width, src.height, src.size, src.field, src.atlas );
		}
	} catch ( const std::bad_alloc & ) {
		ok = false;
	}
	std::vector<uint8_t>().swap( src.rgba );
	src.state.store( ok ? RSRC_READY : RSRC_NONE, std::memory_order_release );
}

static void VK_Relief_CollectOthers( reliefJob_t &job );

/*
====================
VK_Relief_RunMesh
====================
*/
static void VK_Relief_RunMesh( reliefJob_t &job ) {
	try {
		if ( job.worldTris ) {
			VK_Relief_CollectOthers( job );
		}
		job.result = Relief_BuildMesh( job.source->field, job.verts.data(), (int)job.verts.size(), job.indexes.data(), (int)job.indexes.size(),
			job.parms, job.mesh );
		if ( job.result == RELIEF_OK ) {
			VK_ComputeMeshlets( job.mesh.verts.data(), job.mesh.verts.size(), job.mesh.indexes.data(), job.mesh.indexes.size(), job.meshlets );
		}
	} catch ( const std::bad_alloc & ) {
		job.result = RELIEF_FLAT;
	}
	if ( job.result != RELIEF_OK ) {
		// the half made mesh of a build that gave up: nothing to upload, and it must not count as that
		std::vector<reliefVert_t>().swap( job.mesh.verts );
		std::vector<uint32_t>().swap( job.mesh.indexes );
	}
	std::vector<reliefVert_t>().swap( job.verts );
	std::vector<int>().swap( job.indexes );
	std::vector<float>().swap( job.others );
	job.worldTris.reset();
}

/*
====================
VK_Relief_Thread
====================
*/
static void VK_Relief_Thread( int number ) {
	std::unique_lock<std::mutex> guard( vkrq.lock );
	while ( !vkrq.quit ) {
		if ( !vkrq.fieldJobs.empty() ) {
			reliefJobPtr_t job = vkrq.fieldJobs.front();
			vkrq.fieldJobs.pop_front();
			const size_t bytes = job->source->rgba.size();
			guard.unlock();
			VK_Relief_RunField( *job->source );
			guard.lock();
			vkrq.fieldBytes -= bytes;
			vkrq.fieldsLeft--;
			vkrq.finished.notify_all();
		} else if ( number < vkrq.playThreads && !vkrq.meshJobs.empty() ) {
			reliefJobPtr_t job = vkrq.meshJobs.front();
			vkrq.meshJobs.pop_front();
			guard.unlock();
			VK_Relief_RunMesh( *job );
			guard.lock();
			vkrq.done.push_back( job );
		} else {
			vkrq.wake.wait( guard );
		}
	}
}

/*
====================
VK_Relief_StartThreads
====================
*/
static void VK_Relief_StartThreads( void ) {
	if ( !vkrq.threads.empty() ) {
		return;
	}
	const int cores = Max( 1, (int)std::thread::hardware_concurrency() );
	// the game, its render thread and its jobs come first while playing; a level load can use nearly everything
	vkrq.playThreads = r_vkReliefThreads.GetInteger() > 0 ? r_vkReliefThreads.GetInteger() : Min( Max( cores / 4, 1 ), 4 );
	const int count = Max( vkrq.playThreads, Min( cores - 1, 12 ) );
	vkrq.quit = false;
	for ( int i = 0; i < count; i++ ) {
		vkrq.threads.push_back( std::thread( VK_Relief_Thread, i ) );
	}
}

/*
====================
VK_Relief_StopThreads
====================
*/
static void VK_Relief_StopThreads( void ) {
	{
		std::lock_guard<std::mutex> guard( vkrq.lock );
		vkrq.quit = true;
		vkrq.meshJobs.clear();	// height fields stay queued: a vid_restart keeps the map
	}
	vkrq.wake.notify_all();
	for ( size_t i = 0; i < vkrq.threads.size(); i++ ) {
		vkrq.threads[i].join();
	}
	vkrq.threads.clear();
	vkrq.done.clear();
}

/*
================================================================================================

	Height data of the materials (main thread, back end idle)

================================================================================================
*/

typedef struct {
	std::shared_ptr<reliefSource_t>	source;
	float							scale;
	float							bias;
} reliefMaterial_t;

// what a mesh is made for
struct reliefKey_t {
	const srfTriangles_t *	tri;
	const idMaterial *		material;	// a skin can change it
	int						level;	// of distance, props only; -1 = made for a camera position (map geometry)
	bool					operator==( const reliefKey_t &o ) const { return tri == o.tri && material == o.material && level == o.level; }
};
struct reliefKeyHash_t {
	size_t operator()( const reliefKey_t &k ) const {
		return std::hash<const void *>()( k.tri ) * 31 + std::hash<const void *>()( k.material ) * 7 + (size_t)( k.level + 1 );
	}
};
// what a view drew: the light passes find it by vertexes and entity, instances of a prop can have different meshes
struct reliefDrawnKey_t {
	const void *	block;
	const void *	space;
	bool			operator==( const reliefDrawnKey_t &o ) const { return block == o.block && space == o.space; }
};
struct reliefDrawnHash_t {
	size_t operator()( const reliefDrawnKey_t &k ) const { return std::hash<const void *>()( k.block ) * 31 + std::hash<const void *>()( k.space ); }
};

// distance ranges of props: below 64 units, then doubling
const int PROP_LEVELS = 7;

/*
====================
VK_Relief_PropLevel
====================
*/
static int VK_Relief_PropLevel( float distance ) {
	int level = 0;
	for ( float end = 64.0f; distance >= end && level < PROP_LEVELS - 1; end *= 2.0f ) {
		level++;
	}
	return level;
}

/*
====================
VK_Relief_PropDistance

	The nearest distance of a range, where the mesh must be good enough
====================
*/
static float VK_Relief_PropDistance( int level ) {
	return level == 0 ? 24.0f : 32.0f * (float)( 1 << level );
}

struct reliefProp_t {
	std::shared_ptr<std::vector<float> >	solid;	// the triangles of its whole model
	bool									atlas;	// its parts use separate pieces of the image
	float									area;
};

// a surface with (or waiting for) a relief mesh
typedef struct {
	uint64_t		id;				// finds it again when a job is done
	int				slot;			// static mesh of the GPU scene, -1 = none
	int				tris;
	float			depth;
	bool			built;			// there was a result, maybe that it looks flat from there
	bool			pending;
	bool			outdated;		// built with other settings
	idVec3			camera;			// it was built for, object space
	float			reuseRadius;
	float			errorPerUnit;
	float			boost;			// coarser because the surface alone was too big
	idVec3			askedCamera;	// of the pending job
	float			askedReuse;
	float			askedError;
	uint64_t		lastUsed;		// frame serial
	uint64_t		lastBuilt;
	int				group;			// of the budget
} reliefEntry_t;

typedef struct {
	float				distance;
	reliefKey_t			key;
	const idDrawVert *	verts;
	const glIndex_t *	indexes;
	idVec3				camera;
	float				reuseRadius;
	float				errorPerUnit;
	float				modelMatrix[16];	// where the surface is in the world
} reliefRequest_t;

typedef std::unordered_map<reliefKey_t, reliefEntry_t, reliefKeyHash_t>	reliefEntries_t;

// Walls and props have separate budgets: a room full of machinery must not make the walls coarser.
typedef struct {
	int				liveTris;
	float			quality;		// error multiplier while over the budget
	uint64_t		lastQuality;
} reliefBudget_t;

// named: MSVC names an anonymous struct after its variable, and the linker then merges the constructors of two
// files that use the same variable name
static struct reliefState_s {
	bool														initialized;
	uint32_t													poolTriangles;		// what the static pools have room for

	std::unordered_map<std::string, std::shared_ptr<reliefSource_t> >	sources;
	std::unordered_map<const idMaterial *, reliefMaterial_t>	materials;
	std::unordered_map<const idMaterial *, reliefMaterial_t>	propMaterials[2];	// [1]: heights for an atlas
	std::unordered_map<const srfTriangles_t *, reliefProp_t>	props;
	// opaque triangles of the areas, 3 corners each. The threads read it: never changed while a job holds it.
	std::shared_ptr<std::vector<idVec3> >						worldTris;
	int															loadMsec;			// what the level load spent here

	reliefEntries_t												entries;
	std::unordered_map<uint64_t, reliefKey_t>					byId;
	uint64_t													nextId;
	reliefBudget_t												budget[2];			// [0] map geometry, [1] props
	int															pending;
	uint32_t													settings;			// checksum of the cvars that shape a mesh

	// this view
	uint64_t													viewSerial;
	const viewDef_t *											view;
	bool														historyView;
	float														pixelsPerUnit;
	float														decalTolerance;
	std::unordered_map<reliefDrawnKey_t, std::pair<const idMaterial *, int>, reliefDrawnHash_t>	drawn;	// -> material, slot
	std::vector<reliefRequest_t>								requests;
} vkrl;

const int RELIEF_CACHE_MAGIC = ( '2' << 24 ) | ( 'F' << 16 ) | ( 'L' << 8 ) | 'R';

/*
====================
VK_Relief_TextureSize
====================
*/
static int VK_Relief_TextureSize( void ) {
	int size = 64;
	while ( size * 2 <= r_vkReliefTextureSize.GetInteger() ) {
		size *= 2;
	}
	return size;
}

/*
====================
VK_Relief_CacheName
====================
*/
static idStr VK_Relief_CacheName( const reliefSource_t &src ) {
	uint64_t h = 14695981039346656037ull;
	for ( size_t i = 0; i < src.program.size(); i++ ) {
		h = ( h ^ (uint8_t)src.program[i] ) * 1099511628211ull;
	}
	return idStr( va( "reliefcache/%08x%08x_%c%d.rlf", (unsigned int)( h >> 32 ), (unsigned int)h, src.isHeightMap ? 'h' : ( src.atlas ? 'a' : 'n' ), src.size ) );
}

/*
====================
VK_Relief_ReadCache

	false: not cached, or older than its image
====================
*/
static bool VK_Relief_ReadCache( reliefSource_t &src, ID_TIME_T sourceTime, bool &flat ) {
	if ( !r_vkReliefCache.GetBool() ) {
		return false;
	}
	const idStr name = VK_Relief_CacheName( src );
	void *buffer = NULL;
	ID_TIME_T cacheTime = FILE_NOT_FOUND_TIMESTAMP;
	const int length = fileSystem->ReadFile( name, &buffer, &cacheTime );
	if ( !buffer ) {
		return false;
	}
	bool ok = false;
	int head[6];
	float range[2];
	const size_t headBytes = sizeof( head ) + sizeof( range );
	if ( sourceTime <= cacheTime && length >= (int)headBytes ) {
		const byte *data = (const byte *)buffer;
		memcpy( head, data, sizeof( head ) );
		memcpy( range, data + sizeof( head ), sizeof( range ) );
		const int size = head[1], nameLength = head[5];
		// two programs may have the same checksum, so the file repeats its own
		if ( head[0] == RELIEF_CACHE_MAGIC && size >= 0 && size <= src.size && ( size & ( size - 1 ) ) == 0 && size != 1 && nameLength == (int)src.program.size()
			&& length == (int)( headBytes + nameLength + (size_t)size * size * sizeof( uint16_t ) )
			&& !memcmp( data + headBytes, src.program.data(), nameLength ) ) {
			flat = size == 0;
			ok = flat || ( head[2] > 0 && head[3] > 0 && range[1] > range[0] );
			if ( ok && !flat ) {
				src.field.size = size;
				src.field.sourceWidth = head[2];
				src.field.sourceHeight = head[3];
				src.field.inTexels = head[4] != 0;
				src.field.lo = range[0];
				src.field.hi = range[1];
				src.field.heights.resize( (size_t)size * size );
				memcpy( src.field.heights.data(), data + headBytes + nameLength, src.field.heights.size() * sizeof( uint16_t ) );
			}
		}
	}
	fileSystem->FreeFile( buffer );
	return ok;
}

/*
====================
VK_Relief_WriteCache
====================
*/
static void VK_Relief_WriteCache( reliefSource_t &src ) {
	src.saveCache = false;
	idFile *f = fileSystem->OpenFileWrite( VK_Relief_CacheName( src ) );
	if ( !f ) {
		return;
	}
	const bool flat = src.state.load( std::memory_order_acquire ) != RSRC_READY;
	const int head[6] = { RELIEF_CACHE_MAGIC, flat ? 0 : src.field.size, src.field.sourceWidth, src.field.sourceHeight, src.field.inTexels ? 1 : 0,
		(int)src.program.size() };
	const float range[2] = { src.field.lo, src.field.hi };
	f->Write( head, sizeof( head ) );
	f->Write( range, sizeof( range ) );
	f->Write( src.program.data(), (int)src.program.size() );
	if ( !flat ) {
		f->Write( src.field.heights.data(), (int)( src.field.heights.size() * sizeof( uint16_t ) ) );
	}
	fileSystem->CloseFile( f );
}

/*
====================
VK_Relief_HalfImage

	Halves an image, so that the queue doesn't hold hundreds of 4K images (the heights are coarser anyway)
====================
*/
static void VK_Relief_HalfImage( std::vector<uint8_t> &rgba, int &width, int &height ) {
	const int w = width / 2, h = height / 2;
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			const uint8_t *a = &rgba[( (size_t)y * 2 * width + x * 2 ) * 4], *b = a + (size_t)width * 4;
			uint8_t *out = &rgba[( (size_t)y * w + x ) * 4];	// never ahead of what is read
			for ( int k = 0; k < 4; k++ ) {
				out[k] = (uint8_t)( ( a[k] + a[k + 4] + b[k] + b[k + 4] + 2 ) >> 2 );
			}
		}
	}
	width = w;
	height = h;
	rgba.resize( (size_t)w * h * 4 );
}

/*
====================
VK_Relief_FindCached

	Any thread
====================
*/
static bool VK_Relief_FindCached( idFile *, void *, void *data ) {
	reliefSource_t &src = *(reliefSource_t *)data;
	ID_TIME_T sourceTime = FILE_NOT_FOUND_TIMESTAMP;
	R_LoadImageProgram( src.program.c_str(), NULL, NULL, NULL, &sourceTime );
	bool flat = false;
	if ( sourceTime == FILE_NOT_FOUND_TIMESTAMP ) {
		src.state = RSRC_NONE;
	} else if ( !VK_Relief_ReadCache( src, sourceTime, flat ) ) {
		src.needsImage = true;
	} else if ( flat ) {
		src.state = RSRC_NONE;
	}
	return true;
}

/*
====================
VK_Relief_FinishSource

	Reads the image if the heights weren't cached, and queues the work on them
====================
*/
static void VK_Relief_FinishSource( const std::shared_ptr<reliefSource_t> &src ) {
	if ( src->request ) {
		const bool read = StreamIO_Wait( src->request ) == STREAMIO_DONE;
		StreamIO_Release( src->request );
		src->request = 0;
		if ( !read ) {
			src->state = RSRC_NONE;
		}
	}
	if ( src->state == RSRC_NONE ) {
		return;
	}
	if ( src->needsImage ) {
		byte *pic = NULL;
		int width = 0, height = 0;
		R_LoadImageProgram( src->program.c_str(), &pic, &width, &height, NULL );
		if ( !pic || width < 1 || height < 1 ) {
			if ( pic ) {
				R_StaticFree( pic );
			}
			src->state = RSRC_NONE;
			return;
		}
		src->rgba.assign( pic, pic + (size_t)width * height * 4 );
		R_StaticFree( pic );
		while ( Min( width, height ) >= 2 * Max( 2, src->size ) && ( width & 1 ) == 0 && ( height & 1 ) == 0 ) {
			VK_Relief_HalfImage( src->rgba, width, height );
		}
		src->width = width;
		src->height = height;
		src->saveCache = r_vkReliefCache.GetBool();
	}
	reliefJobPtr_t job = std::make_shared<reliefJob_t>();
	job->ticket = 0;
	job->source = src;
	{
		std::unique_lock<std::mutex> guard( vkrq.lock );
		// don't read images much faster than they are worked on
		while ( vkrq.fieldBytes > 256u * 1024 * 1024 ) {
			vkrq.finished.wait( guard );
		}
		vkrq.fieldBytes += src->rgba.size();
		vkrq.fieldsLeft++;
		vkrq.fieldJobs.push_back( job );
	}
	vkrq.wake.notify_all();		// not notify_one: it could wake a thread that is only here for the other kind
}

/*
====================
VK_Relief_FinishSources
====================
*/
static void VK_Relief_FinishSources( void ) {
	for ( std::unordered_map<std::string, std::shared_ptr<reliefSource_t> >::iterator it = vkrl.sources.begin(); it != vkrl.sources.end(); ++it ) {
		if ( it->second->request ) {
			VK_Relief_FinishSource( it->second );
			session->PacifierUpdate();
		}
	}
}

/*
====================
VK_Relief_Source

	The heights of an image program, from memory, the cache or the image; state is RSRC_NONE if there are none.
	While a level loads the I/O threads look for the cache files, and VK_Relief_EndLevelLoad() waits for them.
====================
*/
static std::shared_ptr<reliefSource_t> VK_Relief_Source( const char *program, bool isHeightMap, bool prop ) {
	const int size = VK_Relief_TextureSize();
	const std::string key = std::string( va( "%c%d ", isHeightMap ? 'h' : ( prop ? 'a' : 'n' ), size ) ) + program;
	std::unordered_map<std::string, std::shared_ptr<reliefSource_t> >::iterator it = vkrl.sources.find( key );
	if ( it != vkrl.sources.end() ) {
		return it->second;
	}
	std::shared_ptr<reliefSource_t> src = std::make_shared<reliefSource_t>();
	src->program = program;
	src->isHeightMap = isHeightMap;
	src->atlas = prop && !isHeightMap;
	src->size = size;
	vkrl.sources[key] = src;
	if ( StreamIO_ReadsInParallel() ) {
		src->request = StreamIO_ReadWith( NULL, 0, NULL, 0, VK_Relief_FindCached, src.get() );
	}
	if ( !src->request ) {
		VK_Relief_FindCached( NULL, NULL, src.get() );
		VK_Relief_FinishSource( src );
	}
	return src;
}

/*
====================
VK_Relief_MaterialSource

	Can this material have relief, and where do its heights come from
====================
*/
static bool VK_Relief_MaterialSource( const idMaterial *material, idStr &program, bool &isHeightMap ) {
	if ( !material || !material->IsDrawn() || !material->ReceivesLighting() || material->NoDisplacement() || material->HasGui()
		|| material->HasSubview() || material->IsPortalSky() || material->Deform() != DFRM_NONE || material->GetGpuDeform() != GPUDEFORM_NONE
		|| material->ShouldCreateBackSides() || material->TestMaterialFlag( MF_POLYGONOFFSET ) || R_MeshDecals_IsDecalMaterial( material ) ) {
		return false;
	}
	isHeightMap = material->GetDisplacementImageName()[0] != '\0';
	// a grate's holes are in its alpha channel; only a map made for it may move its bars
	if ( material->Coverage() != MC_OPAQUE && !( isHeightMap && material->Coverage() == MC_PERFORATED ) ) {
		return false;
	}
	if ( isHeightMap ) {
		program = material->GetDisplacementImageName();
	} else if ( !r_vkReliefAuto.GetBool() ) {
		return false;
	}
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( stage->lighting != SL_BUMP || !stage->texture.image ) {
			continue;
		}
		// the first bump stage is the one the G-buffer uses
		if ( stage->texture.hasMatrix || stage->texture.image->repeat != TR_REPEAT ) {
			return false;	// the heights are in untransformed, wrapping texture coordinates
		}
		if ( !isHeightMap ) {
			program = stage->texture.image->imgName;
		}
		break;
	}
	return program.Length() > 0 && program[0] != '_';	// _flat and other generated images
}

/*
====================
VK_Relief_FreeEntry
====================
*/
static void VK_Relief_FreeEntry( reliefEntry_t &e ) {
	if ( e.slot >= 0 ) {
		VK_Scene_FreeStaticMesh( e.slot );
		vkrl.budget[e.group].liveTris -= e.tris;
		e.slot = -1;
		e.tris = 0;
	}
}

/*
====================
VK_Relief_ClearEntries
====================
*/
static void VK_Relief_ClearEntries( void ) {
	for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ++it ) {
		VK_Relief_FreeEntry( it->second );
	}
	vkrl.entries.clear();
	vkrl.byId.clear();		// jobs still running find nobody
	vkrl.drawn.clear();
	vkrl.requests.clear();
	vkrl.pending = 0;
	vkrl.decalTolerance = 0.0f;
}

/*
====================
VK_Relief_EraseEntry
====================
*/
static void VK_Relief_EraseEntry( reliefEntries_t::iterator &it ) {
	VK_Relief_FreeEntry( it->second );
	vkrl.pending -= it->second.pending ? 1 : 0;
	vkrl.byId.erase( it->second.id );
	it = vkrl.entries.erase( it );
}

/*
====================
VK_Relief_AddMaterial

	Looks up the heights of a material once
====================
*/
static void VK_Relief_AddMaterial( std::unordered_map<const idMaterial *, reliefMaterial_t> &table, const idMaterial *material, bool prop ) {
	if ( table.find( material ) != table.end() ) {
		return;
	}
	reliefMaterial_t m;
	m.scale = m.bias = 0.0f;
	idStr program;
	bool isHeightMap;
	if ( VK_Relief_MaterialSource( material, program, isHeightMap ) ) {
		m.source = VK_Relief_Source( program, isHeightMap, prop );
		m.scale = isHeightMap ? material->GetDisplacementScale() : 1.0f;
		m.bias = isHeightMap ? material->GetDisplacementBias() : 0.5f;
	}
	table[material] = m;
	session->PacifierUpdate();
}

/*
====================
VK_Relief_IsProp

	Monsters and weapons stay as they are (user), so do the pieces of the former
====================
*/
static bool VK_Relief_IsProp( const idRenderModel *model ) {
	static const char *leftOut[] = { "models/weapons/", "models/md5/", "models/monsters/", "models/gibs/", "models/particles/", "models/characters/" };
	if ( model->IsDynamicModel() != DM_STATIC || idStr::Icmpn( model->Name(), "models/", 7 ) ) {
		return false;
	}
	for ( size_t i = 0; i < sizeof( leftOut ) / sizeof( leftOut[0] ); i++ ) {
		if ( !idStr::Icmpn( model->Name(), leftOut[i], (int)strlen( leftOut[i] ) ) ) {
			return false;
		}
	}
	return true;
}

/*
====================
VK_Relief_IsAtlas

	Do most of a surface's parts use only a piece of the image, or is it covered or tiled like on a wall? The heights of
	the latter can keep their widest shapes, the ones of an atlas can't (Relief_FieldFromNormals).
====================
*/
static bool VK_Relief_IsAtlas( const srfTriangles_t *tri, float &surfaceArea ) {
	std::vector<int> part( tri->numVerts );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		part[i] = i;
	}
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		part[UnionFind_Root( part, tri->indexes[i + 1] )] = UnionFind_Root( part, tri->indexes[i] );
		part[UnionFind_Root( part, tri->indexes[i + 2] )] = UnionFind_Root( part, tri->indexes[i] );
	}
	std::vector<idBounds> extent( tri->numVerts );
	for ( int i = 0; i < tri->numVerts; i++ ) {
		extent[i].Clear();
	}
	for ( int i = 0; i < tri->numVerts; i++ ) {
		extent[UnionFind_Root( part, i )].AddPoint( idVec3( tri->verts[i].st[0], tri->verts[i].st[1], 0.0f ) );
	}
	float pieces = 0.0f, whole = 0.0f;
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const idVec3 &a = tri->verts[tri->indexes[i]].xyz;
		const float area = ( tri->verts[tri->indexes[i + 1]].xyz - a ).Cross( tri->verts[tri->indexes[i + 2]].xyz - a ).Length();
		const idVec3 size = extent[UnionFind_Root( part, tri->indexes[i] )][1] - extent[UnionFind_Root( part, tri->indexes[i] )][0];
		( Max( size.x, size.y ) >= 0.75f ? whole : pieces ) += area;
	}
	surfaceArea = ( pieces + whole ) * 0.5f;
	return pieces > whole;
}

/*
====================
VK_Relief_LoadProps

	The static models that the level loaded. Entities don't exist in the renderer yet, so the models count, with every
	skin that was asked for.
====================
*/
static void VK_Relief_LoadProps( void ) {
	if ( !r_vkReliefProps.GetBool() ) {
		return;
	}
	idList<const idDeclSkin *> skins;
	for ( int i = 0; i < declManager->GetNumDecls( DECL_SKIN ); i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_SKIN, i, false );
		if ( decl && decl->GetState() == DS_PARSED && decl->EverReferenced() ) {
			skins.Append( static_cast<const idDeclSkin *>( decl ) );
		}
	}
	idList<idRenderModel *> models;
	R_ListLoadedModels( models );
	for ( int i = 0; i < models.Num(); i++ ) {
		if ( !VK_Relief_IsProp( models[i] ) ) {
			continue;
		}
		std::shared_ptr<std::vector<float> > solid;
		for ( int j = 0; j < models[i]->NumSurfaces(); j++ ) {
			const modelSurface_t *surf = models[i]->Surface( j );
			srfTriangles_t *tri = surf->geometry;
			if ( !tri || tri->mapGeometry || !tri->verts || !tri->indexes || !surf->shader || tri->numIndexes < 3 || tri->numIndexes > 3 * 50000 ) {
				continue;
			}
			float area;
			const bool atlas = VK_Relief_IsAtlas( tri, area );
			std::unordered_map<const idMaterial *, reliefMaterial_t> &table = vkrl.propMaterials[atlas];
			VK_Relief_AddMaterial( table, surf->shader, atlas );
			bool any = table[surf->shader].source != nullptr;
			for ( int k = 0; k < skins.Num(); k++ ) {
				const idMaterial *skinned = skins[k]->RemapShaderBySkin( surf->shader );
				if ( skinned && skinned != surf->shader ) {
					VK_Relief_AddMaterial( table, skinned, atlas );
					any |= table[skinned].source != nullptr;
				}
			}
			if ( !any || vkrl.props.find( tri ) != vkrl.props.end() ) {
				continue;
			}
			if ( !solid ) {
				solid = std::make_shared<std::vector<float> >();
				for ( int n = 0; n < models[i]->NumSurfaces(); n++ ) {
					const srfTriangles_t *part = models[i]->Surface( n )->geometry;
					if ( !part || !part->verts || !part->indexes ) {
						continue;
					}
					for ( int k = 0; k + 2 < part->numIndexes; k += 3 ) {
						for ( int c = 0; c < 3; c++ ) {
							const idVec3 &p = part->verts[part->indexes[k + c]].xyz;
							solid->push_back( p.x );
							solid->push_back( p.y );
							solid->push_back( p.z );
						}
					}
				}
			}
			tri->propGeometry = true;
			reliefProp_t p;
			p.solid = solid;
			p.atlas = atlas;
			p.area = area;
			vkrl.props[tri] = p;
		}
	}
}

/*
====================
VK_Relief_FreeSurface
====================
*/
void VK_Relief_FreeSurface( const srfTriangles_t *tri ) {
	R_RenderThread_Sync();
	vkrl.props.erase( tri );
	for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ) {
		if ( it->first.tri == tri ) {
			VK_Relief_EraseEntry( it );
		} else {
			++it;
		}
	}
	vkrl.drawn.clear();
}

/*
====================
VK_Relief_CopySurface

	to is another surface with the same shape as from.
====================
*/
void VK_Relief_CopySurface( const srfTriangles_t *from, srfTriangles_t *to ) {
	std::unordered_map<const srfTriangles_t *, reliefProp_t>::const_iterator prop = vkrl.props.find( from );
	if ( prop != vkrl.props.end() ) {
		const reliefProp_t copy = prop->second;		// the insertion can move what the iterator points to
		vkrl.props[to] = copy;
		to->propGeometry = true;
	}
}

/*
====================
VK_Relief_MoveSurface

	to is from with a hole in it, and shows from's mesh until its own is made.
====================
*/
void VK_Relief_MoveSurface( const srfTriangles_t *from, srfTriangles_t *to ) {
	VK_Relief_CopySurface( from, to );
	std::vector<std::pair<reliefKey_t, reliefEntry_t> > moved;
	for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ) {
		if ( it->first.tri == from ) {
			moved.push_back( *it );
			it = vkrl.entries.erase( it );
		} else {
			++it;
		}
	}
	for ( size_t i = 0; i < moved.size(); i++ ) {
		moved[i].first.tri = to;
		reliefEntry_t &e = moved[i].second;
		e.outdated = true;
		// a mesh that is in work still has the triangles of the hole, under a new number nobody waits for it
		vkrl.byId.erase( e.id );
		vkrl.pending -= e.pending ? 1 : 0;
		e.pending = false;
		e.id = ++vkrl.nextId;
		vkrl.byId[e.id] = moved[i].first;
		vkrl.entries.insert( moved[i] );
	}
	vkrl.drawn.clear();
}

/*
====================
VK_Relief_LoadWorld
====================
*/
void VK_Relief_LoadWorld( const idList<idRenderModel *> &models ) {
	if ( !vkrl.initialized || !r_vkRelief.GetBool() || !vkrl.poolTriangles ) {
		return;
	}
	R_RenderThread_Sync();
	const int start = Sys_Milliseconds();
	vkrl.worldTris = vkrl.worldTris ? std::make_shared<std::vector<idVec3> >( *vkrl.worldTris ) : std::make_shared<std::vector<idVec3> >();
	for ( int i = 0; i < models.Num(); i++ ) {
		for ( int j = 0; j < models[i]->NumSurfaces(); j++ ) {
			const modelSurface_t *surf = models[i]->Surface( j );
			if ( surf->geometry && surf->geometry->mapGeometry ) {
				VK_Relief_AddMaterial( vkrl.materials, surf->shader, false );
				// only the areas, brush entities have no place in the world yet
				const srfTriangles_t *tri = surf->geometry;
				if ( !idStr::Icmpn( models[i]->Name(), "_area", 5 ) && tri->verts && tri->indexes && surf->shader->IsDrawn()
					&& surf->shader->Coverage() != MC_TRANSLUCENT && !R_MeshDecals_IsDecalMaterial( surf->shader ) ) {
					for ( int k = 0; k < tri->numIndexes - tri->numIndexes % 3; k++ ) {
						vkrl.worldTris->push_back( tri->verts[tri->indexes[k]].xyz );
					}
				}
			}
		}
	}
	vkrl.loadMsec += Sys_Milliseconds() - start;
}

/*
====================
VK_Relief_FreeWorld
====================
*/
void VK_Relief_FreeWorld( const idList<idRenderModel *> &models ) {
	if ( models.Num() == 0 || ( vkrl.entries.empty() && vkrl.materials.empty() ) ) {
		return;
	}
	R_RenderThread_Sync();
	std::unordered_map<const srfTriangles_t *, bool> gone;
	for ( int i = 0; i < models.Num(); i++ ) {
		for ( int j = 0; j < models[i]->NumSurfaces(); j++ ) {
			gone[models[i]->Surface( j )->geometry] = true;
		}
	}
	for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ) {
		if ( gone.find( it->first.tri ) != gone.end() ) {
			VK_Relief_EraseEntry( it );
		} else {
			++it;
		}
	}
	vkrl.drawn.clear();
	// the next map looks its materials up again (they may have been reloaded); jobs keep what they work on
	vkrl.worldTris.reset();
	vkrl.materials.clear();
	vkrl.propMaterials[0].clear();
	vkrl.propMaterials[1].clear();
	vkrl.sources.clear();
}

/*
====================
VK_Relief_EndLevelLoad
====================
*/
void VK_Relief_EndLevelLoad( void ) {
	if ( !vkrl.initialized || !r_vkRelief.GetBool() || !vkrl.poolTriangles ) {
		return;
	}
	const int start = Sys_Milliseconds();
	VK_Relief_LoadProps();
	if ( vkrl.sources.empty() ) {
		return;
	}
	VK_Relief_FinishSources();
	const int waitStart = Sys_Milliseconds();
	{
		std::unique_lock<std::mutex> guard( vkrq.lock );
		while ( vkrq.fieldsLeft > 0 ) {
			vkrq.finished.wait_for( guard, std::chrono::milliseconds( 50 ) );
			guard.unlock();
			session->PacifierUpdate();
			guard.lock();
		}
	}
	const int waited = Sys_Milliseconds() - waitStart;
	int ready = 0, flat = 0, cached = 0;
	for ( std::unordered_map<std::string, std::shared_ptr<reliefSource_t> >::iterator it = vkrl.sources.begin(); it != vkrl.sources.end(); ++it ) {
		if ( it->second->saveCache ) {
			VK_Relief_WriteCache( *it->second );
		} else {
			cached++;
		}
		if ( it->second->state.load( std::memory_order_acquire ) == RSRC_READY ) {
			ready++;
		} else {
			flat++;
		}
	}
	common->Printf( "Relief: heights of %d textures (%d flat or missing, %d from the cache), %d prop surfaces, added %d ms to the load (%d ms of it waiting)\n", ready, flat, cached,
		r_vkReliefProps.GetBool() ? (int)vkrl.props.size() : 0, vkrl.loadMsec + Sys_Milliseconds() - start, waited );
	vkrl.loadMsec = 0;
}

/*
====================
VK_ReloadRelief_f
====================
*/
static void VK_ReloadRelief_f( const idCmdArgs &args ) {
	R_RenderThread_Sync();
	VK_Relief_ClearEntries();
	vkrl.worldTris.reset();
	vkrl.materials.clear();
	vkrl.propMaterials[0].clear();
	vkrl.propMaterials[1].clear();
	vkrl.sources.clear();
	for ( int i = 0; i < tr.worlds.Num(); i++ ) {
		if ( tr.worlds[i] ) {
			VK_Relief_LoadWorld( tr.worlds[i]->localModels );
		}
	}
	VK_Relief_EndLevelLoad();
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Relief_PoolTriangles

	Asked by VK_Scene_Init, before VK_Relief_Init
====================
*/
uint32_t VK_Relief_PoolTriangles( void ) {
	// a quarter more: a mesh and its replacement exist side by side for a few frames
	vkrl.poolTriangles = r_vkRelief.GetBool() ? (uint32_t)( r_vkReliefMaxTriangles.GetInteger() + r_vkReliefPropTriangles.GetInteger() ) / 4 * 5 : 0;
	return vkrl.poolTriangles;
}

/*
====================
VK_Relief_Init
====================
*/
void VK_Relief_Init( void ) {
	for ( int i = 0; i < 2; i++ ) {
		vkrl.budget[i].liveTris = 0;
		vkrl.budget[i].quality = 1.0f;
		vkrl.budget[i].lastQuality = 0;
	}
	vkrl.settings = 0;
	vkrl.viewSerial = 0;
	vkrl.view = NULL;
	vkrl.pending = 0;
	vkrl.initialized = true;
	cmdSystem->RemoveCommand( "reloadRelief" );
	cmdSystem->AddCommand( "reloadRelief", VK_ReloadRelief_f, CMD_FL_RENDERER, "reads the height data of the map's textures again" );
	if ( vkrl.poolTriangles ) {
		VK_Relief_StartThreads();
	}
}

/*
====================
VK_Relief_Shutdown

	Before VK_Scene_Shutdown. The height data doesn't live on the GPU and stays for a vid_restart.
====================
*/
void VK_Relief_Shutdown( void ) {
	VK_Relief_StopThreads();
	VK_Relief_ClearEntries();
	vkrl.view = NULL;
	vkrl.initialized = false;
}

/*
================================================================================================

	Per frame (back end)

================================================================================================
*/

/*
====================
VK_Relief_Integrate

	A finished mesh takes the place of the one it was made for
====================
*/
static void VK_Relief_Integrate( reliefJob_t &job ) {
	std::unordered_map<uint64_t, reliefKey_t>::iterator id = vkrl.byId.find( job.ticket );
	if ( id == vkrl.byId.end() ) {
		return;		// its map is gone
	}
	reliefEntry_t &e = vkrl.entries[id->second];
	e.pending = false;
	vkrl.pending--;
	if ( job.result == RELIEF_TOO_BIG ) {
		e.boost *= 1.6f;	// asked again right away
		return;
	}
	int slot = -1;
	if ( job.result == RELIEF_OK ) {
		const idBounds bounds( idVec3( job.mesh.mins[0], job.mesh.mins[1], job.mesh.mins[2] ), idVec3( job.mesh.maxs[0], job.mesh.maxs[1], job.mesh.maxs[2] ) );
		slot = VK_Scene_AddStaticMesh( job.mesh.verts.data(), (uint32_t)job.mesh.verts.size(), job.mesh.indexes.data(), (uint32_t)job.mesh.indexes.size(),
			job.meshlets, bounds );
		if ( slot < 0 ) {
			// no room: keep what is there, everything gets coarser until it fits
			vkrl.budget[e.group].quality = Min( vkrl.budget[e.group].quality * 1.5f, 64.0f );
			e.lastBuilt = vkr.frameSerial;
			return;
		}
	}
	VK_Relief_FreeEntry( e );
	e.slot = slot;
	e.tris = slot >= 0 ? (int)( job.mesh.indexes.size() / 3 ) : 0;
	e.depth = slot >= 0 ? job.mesh.depth : 0.0f;
	vkrl.budget[e.group].liveTris += e.tris;
	e.built = true;
	e.outdated = false;
	e.camera = e.askedCamera;
	e.reuseRadius = e.askedReuse;
	e.errorPerUnit = e.askedError;
	e.lastBuilt = vkr.frameSerial;
}

/*
====================
VK_Relief_Settings
====================
*/
static uint32_t VK_Relief_Settings( void ) {
	const float values[6] = { r_vkReliefScale.GetFloat(), r_vkReliefAutoScale.GetFloat(), r_vkReliefMaxDepth.GetFloat(), r_vkReliefFade.GetFloat(),
		r_vkReliefOutward.GetFloat(), r_vkReliefMinError.GetFloat() };
	uint32_t h = 2166136261u;
	const byte *p = (const byte *)values;
	for ( size_t i = 0; i < sizeof( values ); i++ ) {
		h = ( h ^ p[i] ) * 16777619u;
	}
	return h;
}

/*
====================
VK_Relief_BeginFrame
====================
*/
void VK_Relief_BeginFrame( void ) {
	if ( !vkrl.initialized ) {
		return;
	}
	if ( !r_vkRelief.GetBool() ) {
		if ( !vkrl.entries.empty() ) {
			VK_Relief_ClearEntries();
		}
		return;
	}

	const uint32_t settings = VK_Relief_Settings();
	if ( settings != vkrl.settings ) {
		vkrl.settings = settings;
		for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ++it ) {
			it->second.outdated = true;
		}
	}

	size_t uploaded = 0;
	for ( ; ; ) {
		reliefJobPtr_t job;
		{
			std::lock_guard<std::mutex> guard( vkrq.lock );
			if ( vkrq.done.empty() ) {
				break;
			}
			const size_t tris = vkrq.done.front()->mesh.indexes.size() / 3;
			if ( uploaded && uploaded + tris > (size_t)r_vkReliefUploadTriangles.GetInteger() ) {
				break;
			}
			uploaded += tris;
			job = vkrq.done.front();
			vkrq.done.pop_front();
		}
		VK_Relief_Integrate( *job );
	}

	// surfaces out of sight for a while go away, sooner when the budget is short
	const int budgets[2] = { r_vkReliefMaxTriangles.GetInteger(), r_vkReliefPropTriangles.GetInteger() };
	if ( ( vkr.frameSerial & 15 ) == 0 ) {
		for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ) {
			const int group = it->second.group;
			const uint64_t keep = vkrl.budget[group].liveTris > budgets[group] / 10 * 9 ? 30 : 600;
			if ( !it->second.pending && it->second.lastUsed + keep < vkr.frameSerial ) {
				VK_Relief_EraseEntry( it );
			} else {
				++it;
			}
		}
	}
	// what is in sight doesn't fit: allow more error. In steps, so that meshes aren't rebuilt for every little change.
	for ( int i = 0; i < 2 && vkrl.pending == 0; i++ ) {
		reliefBudget_t &b = vkrl.budget[i];
		if ( b.lastQuality + 45 >= vkr.frameSerial ) {
			continue;
		}
		b.lastQuality = vkr.frameSerial;
		if ( b.liveTris > budgets[i] / 10 * 9 ) {
			b.quality = Min( b.quality * 1.5f, 64.0f );
		} else if ( b.quality > 1.0f && b.liveTris < budgets[i] / 3 ) {
			b.quality = Max( b.quality / 1.5f, 1.0f );
		}
	}
	if ( r_vkShowRelief.GetBool() ) {
		int surfaces[2] = { 0, 0 }, meshes[2] = { 0, 0 };
		for ( reliefEntries_t::iterator it = vkrl.entries.begin(); it != vkrl.entries.end(); ++it ) {
			surfaces[it->second.group]++;
			meshes[it->second.group] += it->second.slot >= 0 ? 1 : 0;
		}
		common->Printf( "Relief: map %d surfaces, %d meshes, %d triangles, error x%.2f; props %d surfaces, %d meshes, %d triangles, error x%.2f; %d in work, %d uploaded\n",
			surfaces[0], meshes[0], vkrl.budget[0].liveTris, vkrl.budget[0].quality, surfaces[1], meshes[1], vkrl.budget[1].liveTris, vkrl.budget[1].quality,
			vkrl.pending, (int)uploaded );
	}
}

/*
====================
VK_Relief_BeginView
====================
*/
void VK_Relief_BeginView( const viewDef_t *view, bool historyView ) {
	vkrl.drawn.clear();
	vkrl.requests.clear();
	vkrl.decalTolerance = 0.0f;
	vkrl.view = view;
	vkrl.historyView = historyView;
	vkrl.viewSerial = vkr.frameSerial;
	// projectionMatrix[0] is cot( fov_x / 2 ): half the viewport width in pixels per unit at distance 1
	const float width = (float)( view->viewport.x2 - view->viewport.x1 + 1 );
	vkrl.pixelsPerUnit = Max( fabsf( view->projectionMatrix[0] ) * width * 0.5f, 1.0f );
}

/*
====================
VK_Relief_Slot
====================
*/
int VK_Relief_Slot( const drawSurf_t *surf, const idBounds &localBounds, const void *verts, const void *indexes ) {
	const srfTriangles_t *tri = surf->geo;
	const bool prop = tri->propGeometry;
	if ( !( tri->mapGeometry || ( prop && r_vkReliefProps.GetBool() ) ) || !vkrl.initialized || !r_vkRelief.GetBool() || !surf->space || !surf->material || !vkrl.view
		|| surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return -1;
	}
	std::unordered_map<const srfTriangles_t *, reliefProp_t>::const_iterator p = vkrl.props.end();
	if ( prop ) {
		p = vkrl.props.find( tri );
		if ( p == vkrl.props.end() ) {
			return -1;
		}
	}
	const std::unordered_map<const idMaterial *, reliefMaterial_t> &table = prop ? vkrl.propMaterials[p->second.atlas] : vkrl.materials;
	std::unordered_map<const idMaterial *, reliefMaterial_t>::const_iterator m = table.find( surf->material );
	if ( m == table.end() || !m->second.source || m->second.source->state.load( std::memory_order_acquire ) != RSRC_READY ) {
		return -1;
	}
	idVec3 eye;
	R_GlobalPointToLocal( surf->space->modelMatrix, vkrl.view->renderView.vieworg, eye );
	idVec3 nearest;
	for ( int i = 0; i < 3; i++ ) {
		nearest[i] = idMath::ClampFloat( localBounds[0][i], localBounds[1][i], eye[i] );
	}
	const float distance = ( nearest - eye ).Length();

	reliefKey_t key;
	key.tri = tri;
	key.material = surf->material;
	key.level = prop ? VK_Relief_PropLevel( distance ) : -1;
	reliefEntries_t::iterator it = vkrl.entries.find( key );
	if ( it == vkrl.entries.end() ) {
		// only the player's own view asks for meshes: cameras and mirrors would fight over the detail
		if ( !vkrl.historyView || distance > r_vkReliefDistance.GetFloat() ) {
			return -1;
		}
		reliefEntry_t e;
		memset( (void *)&e, 0, sizeof( e ) );
		e.id = ++vkrl.nextId;
		e.group = prop ? 1 : 0;
		e.slot = -1;
		e.boost = 1.0f;
		it = vkrl.entries.insert( std::make_pair( key, e ) ).first;
		vkrl.byId[e.id] = key;
	}
	reliefEntry_t &e = it->second;
	if ( distance > r_vkReliefDistance.GetFloat() * 1.1f ) {
		return -1;		// not used: it ages and goes
	}
	e.lastUsed = vkr.frameSerial;

	if ( vkrl.historyView && !e.pending ) {
		const float wanted = ( prop ? r_vkReliefPropPixels : r_vkReliefPixels ).GetFloat() * vkrl.budget[prop].quality / vkrl.pixelsPerUnit;
		const bool moved = !prop && e.built && ( eye - e.camera ).LengthSqr() > e.reuseRadius * e.reuseRadius;
		const float ratio = e.built ? wanted * e.boost / e.errorPerUnit : 1.0f;
		// a surface that is walked along isn't rebuilt more than a few times per second
		const bool rested = !e.lastBuilt || e.lastBuilt + 15 < vkr.frameSerial;
		if ( !e.built || e.outdated || ( rested && ( moved || ratio > 1.4f || ratio < 0.7f ) ) ) {
			// from a new place it may fit with less error. Compared with the place last asked for, not the one of the mesh
			// that is there: that one stays until a build fits, so every retry would take back what the failure before it
			// added, and a wall would keep the coarse mesh of a far camera forever (black shards up close).
			if ( !prop && e.boost > 1.0f && ( eye - e.askedCamera ).LengthSqr() > e.askedReuse * e.askedReuse ) {
				e.boost = Max( e.boost / 1.6f, 1.0f );
			}
			reliefRequest_t r;
			r.distance = distance;
			r.key = key;
			r.verts = (const idDrawVert *)verts;
			r.indexes = (const glIndex_t *)indexes;
			r.camera = eye;
			r.reuseRadius = Max( 64.0f, distance * 0.35f );
			r.errorPerUnit = wanted * e.boost;
			memcpy( r.modelMatrix, surf->space->modelMatrix, sizeof( r.modelMatrix ) );
			vkrl.requests.push_back( r );
		}
	}
	int slot = e.slot;
	float depth = e.depth;
	if ( prop && !e.built ) {
		// until its own is there, the mesh of another range: the next finer one, else the next coarser one
		for ( int step = 1; step < PROP_LEVELS * 2 && slot < 0; step++ ) {
			reliefKey_t other = key;
			other.level = step < PROP_LEVELS ? key.level - step : key.level + step - PROP_LEVELS + 1;
			if ( other.level < 0 || other.level >= PROP_LEVELS ) {
				continue;
			}
			reliefEntries_t::iterator o = vkrl.entries.find( other );
			if ( o != vkrl.entries.end() && o->second.slot >= 0 ) {
				slot = o->second.slot;
				depth = o->second.depth;
				o->second.lastUsed = vkr.frameSerial;
			}
		}
	}
	if ( slot < 0 ) {
		return -1;
	}
	vkrl.decalTolerance = Max( vkrl.decalTolerance, depth );
	const reliefDrawnKey_t drawn = { tri->ambientCache, surf->space };
	vkrl.drawn[drawn] = std::make_pair( surf->material, slot );
	return slot;
}

/*
====================
VK_Relief_DrawnSlot
====================
*/
int VK_Relief_DrawnSlot( const drawSurf_t *surf ) {
	if ( vkrl.drawn.empty() || vkrl.viewSerial != vkr.frameSerial || !surf->geo ) {
		return -1;
	}
	const reliefDrawnKey_t key = { surf->geo->ambientCache, surf->space };
	std::unordered_map<reliefDrawnKey_t, std::pair<const idMaterial *, int>, reliefDrawnHash_t>::const_iterator it = vkrl.drawn.find( key );
	return it != vkrl.drawn.end() && it->second.first == surf->material ? it->second.second : -1;
}

/*
====================
VK_Relief_DecalTolerance
====================
*/
float VK_Relief_DecalTolerance( void ) {
	return vkrl.decalTolerance;
}

/*
====================
VK_Relief_CollectOthers

	The world triangles near a surface, in its space: one pass over all triangles of the level. On the thread that builds
	the mesh, because with a dozen new meshes in a frame of a moving camera these passes held up the render thread.
====================
*/
static void VK_Relief_CollectOthers( reliefJob_t &job ) {
	const std::vector<idVec3> &tris = *job.worldTris;
	idBounds bounds;
	bounds.Clear();
	for ( size_t i = 0; i < job.verts.size(); i++ ) {
		idVec3 global;
		R_LocalPointToGlobal( job.modelMatrix, idVec3( job.verts[i].xyz[0], job.verts[i].xyz[1], job.verts[i].xyz[2] ), global );
		bounds.AddPoint( global );
	}
	bounds.ExpandSelf( Max( job.parms.maxDepth, job.parms.fade ) );
	for ( size_t i = 0; i + 2 < tris.size(); i += 3 ) {
		const idVec3 *p = &tris[i];
		bool outside = false;
		for ( int k = 0; k < 3 && !outside; k++ ) {
			outside = Min3( p[0][k], p[1][k], p[2][k] ) > bounds[1][k] || Max3( p[0][k], p[1][k], p[2][k] ) < bounds[0][k];
		}
		if ( outside ) {
			continue;
		}
		for ( int c = 0; c < 3; c++ ) {
			idVec3 local;
			R_GlobalPointToLocal( job.modelMatrix, p[c], local );
			job.others.push_back( local.x );
			job.others.push_back( local.y );
			job.others.push_back( local.z );
		}
	}
	job.parms.others = job.others.data();
	job.parms.numOthers = (int)( job.others.size() / 9 );
}

/*
====================
VK_Relief_EndView
====================
*/
void VK_Relief_EndView( void ) {
	if ( vkrl.requests.empty() ) {
		return;
	}
	// nearest first, and only a few at a time: the camera may be elsewhere when a long queue is done
	std::sort( vkrl.requests.begin(), vkrl.requests.end(), []( const reliefRequest_t &a, const reliefRequest_t &b ) { return a.distance < b.distance; } );
	const int room = vkrq.playThreads * 3 - vkrl.pending;
	int added = 0;
	for ( size_t i = 0; i < vkrl.requests.size() && added < room; i++ ) {
		const reliefRequest_t &r = vkrl.requests[i];
		reliefEntry_t &e = vkrl.entries[r.key];
		const srfTriangles_t *tri = r.key.tri;
		const bool prop = r.key.level >= 0;
		if ( e.pending ) {
			continue;	// the surface and its shadow caster both asked
		}
		const reliefMaterial_t &m = prop ? vkrl.propMaterials[vkrl.props[tri].atlas][r.key.material] : vkrl.materials[r.key.material];
		reliefJobPtr_t job = std::make_shared<reliefJob_t>();
		job->ticket = e.id;
		job->source = m.source;
		job->verts.resize( tri->numVerts );
		memcpy( (void *)job->verts.data(), (const void *)r.verts, job->verts.size() * sizeof( reliefVert_t ) );
		job->indexes.resize( tri->numIndexes );
		memcpy( job->indexes.data(), r.indexes, job->indexes.size() * sizeof( int ) );
		job->result = RELIEF_FLAT;
		reliefParms_t &p = job->parms;
		memset( &p, 0, sizeof( p ) );
		p.scale = m.scale * r_vkReliefScale.GetFloat() * ( m.source->isHeightMap ? 1.0f : r_vkReliefAutoScale.GetFloat() );
		p.bias = m.bias;
		p.outward = r_vkReliefOutward.GetBool();
		p.maxDepth = r_vkReliefMaxDepth.GetFloat();
		for ( int k = 0; k < 3; k++ ) {
			p.camera[k] = r.camera[k];
		}
		p.reuseRadius = r.reuseRadius;
		p.errorPerUnit = r.errorPerUnit;
		p.minError = r_vkReliefMinError.GetFloat() * Max( vkrl.budget[e.group].quality * e.boost, 1.0f );
		p.fade = r_vkReliefFade.GetFloat();
		p.maxTriangles = (uint32_t)Max( r_vkReliefMaxTriangles.GetInteger() / 8, 20000 );
		if ( prop ) {
			p.prop = true;
			p.uniformDistance = VK_Relief_PropDistance( r.key.level );
			// one triangle per 4 pixels that the visible half can cover is plenty; never fewer than the original has
			const float perUnit = vkrl.pixelsPerUnit / p.uniformDistance;
			const float covered = vkrl.props[tri].area * perUnit * perUnit * 0.5f / 4.0f;
			p.maxTriangles = Min( p.maxTriangles, Max( (uint32_t)Min( covered, 60000.0f ), (uint32_t)( tri->numIndexes / 3 * 2 + 200 ) ) );
			job->solid = vkrl.props[tri].solid;
			if ( job->solid ) {
				p.solid = job->solid->data();
				p.numSolidTris = (int)( job->solid->size() / 9 );
			}
		}
		if ( !prop ) {
			job->worldTris = vkrl.worldTris;
			memcpy( job->modelMatrix, r.modelMatrix, sizeof( job->modelMatrix ) );
		}
		e.pending = true;
		e.askedCamera = r.camera;
		e.askedReuse = r.reuseRadius;
		e.askedError = r.errorPerUnit;
		vkrl.pending++;
		added++;
		std::lock_guard<std::mutex> guard( vkrq.lock );
		vkrq.meshJobs.push_back( job );
	}
	vkrl.requests.clear();
	if ( added ) {
		vkrq.wake.notify_all();
	}
}
