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

// Code Modification - Mesh LOD ///////////////////////////////////////////////////////////////////////
//
// Far away meshes draw a simplified index list (meshoptimizer, borders locked) whose geometric error stays under
// r_vkLodPixels pixels. This was part of the compute tessellation, which was removed (2026-12-23): real depth now
// comes from meshes built once per surface (vk_relief.cpp).
//
// Skinned meshes get a new static slot every frame, so what is learned about a mesh (its "shape": the simplified
// levels) is cached by its index list, not by slot. The view weapon is never simplified. CPU: one meshoptimizer
// run per mesh the first time it is far enough, on a thread of its own; memory: at most the original's index count again in the static
// index pool. With r_vkMeshLod 0 nothing of this runs.

#include <nvrhi/nvrhi.h>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <meshoptimizer.h>

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkMeshLod( "r_vkMeshLod", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"far away meshes draw simplified versions (fewer triangles than the original) whose error stays under r_vkLodPixels" );
// Code Modification - Cheaper Monsters: moving monsters are streamed (r_vkStreamAnimated), and that path had lost the
// simplified levels: every zombie of a crowd was drawn, traced and refit with its full mesh at any distance
idCVar r_vkMeshLodAnimated( "r_vkMeshLodAnimated", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"far away moving monsters and characters use simplified meshes too (needs r_vkMeshLod)" );
// stricter than r_vkLodPixels: the player looks at monsters, and a mesh within one pixel of the original still
// loses visible shading (its normals are interpolated over larger triangles)
idCVar r_vkLodPixelsAnimated( "r_vkLodPixelsAnimated", "0.5", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"like r_vkLodPixels, for monsters and characters", 0.05f, 64.0f );
// End of Code Modification - Cheaper Monsters
idCVar r_vkLodPixels( "r_vkLodPixels", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"most geometric error in pixels of a simplified mesh level (r_vkMeshLod)", 0.1f, 64.0f );
idCVar r_vkLodMinTriangles( "r_vkLodMinTriangles", "128", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"meshes with fewer triangles are never simplified (r_vkMeshLod)", 16, 1000000 );
idCVar r_vkLodBuildsPerFrame( "r_vkLodBuildsPerFrame", "4", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"most meshes handed to the simplifier thread per frame (spreads the copying when many meshes first go far)", 1, 1000 );
// Code Modification - Changing Meshes: a wound that tears open, a severed limb and the surface of the blood fluid are
// dynamic models whose triangles change, up to every frame. Each change looked like a new mesh worth simplifying:
// with one torn monster of 86,000 triangles this cost up to 88 ms inside a frame, for levels used only once.
idCVar r_vkLodStableFrames( "r_vkLodStableFrames", "30", CVAR_RENDERER | CVAR_INTEGER,
	"frames a dynamic model must keep the same triangles before it gets simplified levels", 0, 1000 );
// End of Code Modification - Changing Meshes
// Code Modification - Monster Crowds
idCVar r_vkLodRays( "r_vkLodRays", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: monsters off screen, seen only as shadows and in reflections, may be this many times coarser; 1 = as on screen", 1.0f, 16.0f );
// End of Code Modification - Monster Crowds

// what is learned about a mesh once, shared by every slot, entity and frame that draws the same index list over the
// same vertex layout
const int VK_MAX_LODS = VK_SLOT_MAX_LODS;

typedef struct {
	uint64_t				key;
	uint32_t				numVerts;
	uint32_t				numTris;
	uint64_t				lastUsed;		// frame serial
	bool					lodsTried;
	// Code Modification - Changing Meshes
	bool					lodsPending;	// at the simplifier thread
	int						framesSeen;
	// End of Code Modification - Changing Meshes
	int						numLods;
	vkRange_t				lodRanges[VK_MAX_LODS];	// static index pool
	float					lodError[VK_MAX_LODS];	// object space units
	std::vector<uint32_t>	lodIndexes[VK_MAX_LODS];	// Code Modification - Cheaper Monsters: animated meshes only, for the streamed copies
} vkShape_t;

// Code Modification - Changing Meshes: the simplifier runs on its own thread, because one large mesh takes longer than
// a whole frame may. A job owns copies of all it reads, so the mesh may go away meanwhile.
struct vkLodJob_t {
	uint64_t				key;
	uint32_t				numVerts;
	bool					keepIndexes;
	std::vector<float>		vertexes;		// 8 per vertex: position, texture coordinate, normal
	std::vector<uint32_t>	indexes;
	int						numLods;
	std::vector<uint32_t>	lodIndexes[VK_MAX_LODS];
	float					lodError[VK_MAX_LODS];
};

struct vkLodThread_s {
	std::mutex					lock;
	std::condition_variable		wake;
	std::thread					thread;
	std::deque<vkLodJob_t *>	todo;
	std::vector<vkLodJob_t *>	done;
	bool						quit;
};
static vkLodThread_s vklThread;
// End of Code Modification - Changing Meshes

// named: MSVC names an anonymous struct after its variable, and the linker then merges the constructors of two
// files that use the same variable name
static struct meshLodState_s {
	bool						initialized;
	std::unordered_map<uint64_t, vkShape_t *>	shapes;
	std::unordered_map<int, uint64_t>			slotShapes;		// static slot -> shape key
	int							lodBuildsThisFrame;
	uint64_t					lastFrame;
	uint64_t					lastSweep;

	// this view
	const viewDef_t *			view;
	idVec3						viewOrigin;
	float						pixelsPerUnit;	// at distance 1
	int							lodSurfaces;
} vkl;

static void VK_Shape_FreeAll( void );

// Code Modification - Changing Meshes
static void VK_Lod_Thread( void );

static void VK_Lod_StopThread( void ) {
	{
		std::lock_guard<std::mutex> guard( vklThread.lock );
		vklThread.quit = true;
	}
	vklThread.wake.notify_all();
	if ( vklThread.thread.joinable() ) {
		vklThread.thread.join();
	}
	for ( size_t i = 0; i < vklThread.todo.size(); i++ ) {
		delete vklThread.todo[i];
	}
	for ( size_t i = 0; i < vklThread.done.size(); i++ ) {
		delete vklThread.done[i];
	}
	vklThread.todo.clear();
	vklThread.done.clear();
	vklThread.quit = false;
}
// End of Code Modification - Changing Meshes

void VK_Lod_Init( void ) {
	VK_Lod_StopThread();	// Code Modification - Changing Meshes
	VK_Shape_FreeAll();
	vkl.lastSweep = 0;
	vkl.lastFrame = 0;
	vkl.view = NULL;
	vkl.initialized = true;
}

void VK_Lod_Shutdown( void ) {
	VK_Lod_StopThread();	// Code Modification - Changing Meshes
	// the scene's static index pool goes away after this (vk_device.cpp): the simplified levels with it
	VK_Shape_FreeAll();
	vkl.view = NULL;
	vkl.initialized = false;
}

static void VK_Shape_Free( vkShape_t *shape ) {
	for ( int i = 0; i < shape->numLods; i++ ) {
		VK_Scene_FreeIndexes( shape->lodRanges[i] );
	}
	delete shape;
}

static void VK_Shape_FreeAll( void ) {
	for ( std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkl.shapes.begin(); it != vkl.shapes.end(); ++it ) {
		VK_Shape_Free( it->second );
	}
	vkl.shapes.clear();
	vkl.slotShapes.clear();
}

// shapes no frame has used for a while, and that no frame in flight reads, go away (once a second)
static void VK_Shape_Sweep( void ) {
	if ( vkr.frameSerial < vkl.lastSweep + 60 ) {
		return;
	}
	vkl.lastSweep = vkr.frameSerial;
	bool removed = false;
	for ( std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkl.shapes.begin(); it != vkl.shapes.end(); ) {
		vkShape_t *shape = it->second;
		// Code Modification - Changing Meshes: one without levels is only a counter, and blood makes dozens per frame
		const uint64_t keep = shape->lodsTried || shape->lodsPending ? 600 : 60;
		if ( shape->lastUsed + keep < vkr.frameSerial && shape->lastUsed <= vkr.completedSerial ) {
			VK_Shape_Free( shape );
			it = vkl.shapes.erase( it );
			removed = true;
		} else {
			++it;
		}
	}
	if ( removed ) {
		for ( std::unordered_map<int, uint64_t>::iterator it = vkl.slotShapes.begin(); it != vkl.slotShapes.end(); ) {
			if ( vkl.shapes.find( it->second ) == vkl.shapes.end() ) {
				it = vkl.slotShapes.erase( it );
			} else {
				++it;
			}
		}
	}
}

static inline uint64_t VK_Fnv( uint64_t h, const void *data, size_t bytes ) {
	const uint8_t *p = (const uint8_t *)data;
	for ( size_t i = 0; i < bytes; i++ ) {
		h = ( h ^ p[i] ) * 1099511628211ull;
	}
	return h;
}

// animated models (MD5) move their vertexes every frame; their shape is learned from one frame's pose
static bool VK_Lod_IsAnimated( const drawSurf_t *surf ) {
	const viewEntity_t *space = surf->space;
	// Code Modification - Render Thread: render snapshot, the entityDef may be gone (r_renderThread)
	if ( !space || !space->entityDef || !space->hModel ) {
		return false;
	}
	return space->hModel->IsDynamicModel() != DM_STATIC;
	// End of Code Modification - Render Thread
}

// Code Modification - Cheaper Monsters: the identity of an animated mesh. Every instance of an MD5 model points at the
// index list its mesh owns, so the address and a few samples (a reloaded model may get the same address) tell
// meshes apart without hashing the whole list for every monster and frame. Streamed and static copies of a mesh get
// the same key, so a monster that stops moving keeps its level.
static uint64_t VK_Shape_AnimatedKey( const drawSurf_t *surf, int numVerts, const void *indexes, int numIndexes ) {
	const glIndex_t *list = surf->geo->indexes ? surf->geo->indexes : (const glIndex_t *)indexes;
	const uintptr_t source[2] = { (uintptr_t)surf->space->hModel, (uintptr_t)list };
	const uint32_t counts[2] = { (uint32_t)numVerts, (uint32_t)numIndexes };
	uint32_t samples[64];
	for ( int i = 0; i < 64; i++ ) {
		samples[i] = (uint32_t)list[(size_t)numIndexes * i / 64];
	}
	uint64_t key = VK_Fnv( 14695981039346656037ull, source, sizeof( source ) );
	key = VK_Fnv( key, counts, sizeof( counts ) );
	return VK_Fnv( key, samples, sizeof( samples ) );
}
// End of Code Modification - Cheaper Monsters

// the shape of a slot's mesh, made when first needed. Static meshes are told apart by their indexes and positions;
// animated ones by their indexes and their model (their positions change every frame).
static vkShape_t *VK_Shape_Get( const drawSurf_t *surf, int slot, const void *verts, int numVerts, const void *indexes, int numIndexes ) {
	uint64_t key;
	std::unordered_map<int, uint64_t>::iterator sit = vkl.slotShapes.find( slot );
	// Code Modification - Cheaper Monsters: slot -1 = streamed, only for animated meshes
	if ( slot < 0 ) {
		key = VK_Shape_AnimatedKey( surf, numVerts, indexes, numIndexes );
	} else if ( sit != vkl.slotShapes.end() ) {
		key = sit->second;
	} else if ( VK_Lod_IsAnimated( surf ) ) {
		key = VK_Shape_AnimatedKey( surf, numVerts, indexes, numIndexes );
		vkl.slotShapes[slot] = key;
	// End of Code Modification - Cheaper Monsters
	} else {
		key = VK_Fnv( 14695981039346656037ull, indexes, (size_t)numIndexes * sizeof( glIndex_t ) );
		uint32_t counts[2] = { (uint32_t)numVerts, (uint32_t)numIndexes };
		key = VK_Fnv( key, counts, sizeof( counts ) );
		const idDrawVert *v = (const idDrawVert *)verts;
		for ( int i = 0; i < numVerts; i++ ) {
			key = VK_Fnv( key, v[i].xyz.ToFloatPtr(), sizeof( float ) * 3 );
		}
		vkl.slotShapes[slot] = key;
	}
	std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkl.shapes.find( key );
	vkShape_t *shape;
	if ( it != vkl.shapes.end() ) {
		shape = it->second;
	} else {
		shape = new vkShape_t();
		shape->key = key;
		shape->numVerts = (uint32_t)numVerts;
		shape->numTris = (uint32_t)( numIndexes / 3 );
		shape->lodsTried = false;
		shape->lodsPending = false;	// Code Modification - Changing Meshes
		shape->framesSeen = 0;
		shape->numLods = 0;
		vkl.shapes[key] = shape;
	}
	// Code Modification - Changing Meshes: frames in a row (with a small gap for a missed one)
	if ( shape->lastUsed != vkr.frameSerial ) {
		shape->framesSeen = shape->lastUsed + 4 >= vkr.frameSerial ? shape->framesSeen + 1 : 1;
	}
	// End of Code Modification - Changing Meshes
	shape->lastUsed = vkr.frameSerial;
	return shape;
}

// simplified levels: each about half the triangles of the one before, borders locked (another surface or material
// continues there), position error plus a little texture coordinate and normal error
// Code Modification - Changing Meshes: moved off the render thread. It must not use common, idStr or the frame memory.
static void VK_Lod_Simplify( vkLodJob_t &job ) {
	const size_t stride = 8 * sizeof( float );
	const float *positions = job.vertexes.data();
	const float *attributes = positions + 3;
	const float weights[5] = { 0.25f, 0.25f, 0.1f, 0.1f, 0.1f };
	job.numLods = 0;
	for ( size_t i = 0; i < job.indexes.size(); i++ ) {
		if ( job.indexes[i] >= job.numVerts ) {
			return;
		}
	}
	const float scale = meshopt_simplifyScale( positions, job.numVerts, stride );
	std::vector<unsigned int> source( job.indexes.begin(), job.indexes.end() );
	std::vector<unsigned int> result( source.size() );
	size_t current = source.size();
	for ( int level = 0; level < VK_MAX_LODS; level++ ) {
		size_t target = ( current / 2 ) / 3 * 3;
		if ( target < 3 * 8 ) {
			break;
		}
		float error = 0.0f;
		size_t made = meshopt_simplifyWithAttributes( result.data(), source.data(), source.size(), positions, job.numVerts, stride,
			attributes, stride, weights, 5, NULL, target, 1.0f, meshopt_SimplifyLockBorder, &error );
		if ( made == 0 || made > current * 85 / 100 ) {
			break;		// no real gain any more
		}
		job.lodIndexes[level].assign( result.begin(), result.begin() + made );
		// each level simplifies the one before: its error adds to theirs
		job.lodError[level] = error * scale + ( level ? job.lodError[level - 1] : 0.0f );
		job.numLods++;
		source.assign( result.begin(), result.begin() + made );
		current = made;
	}
}

static void VK_Lod_Thread( void ) {
	std::unique_lock<std::mutex> guard( vklThread.lock );
	for ( ;; ) {
		while ( !vklThread.quit && vklThread.todo.empty() ) {
			vklThread.wake.wait( guard );
		}
		if ( vklThread.quit ) {
			return;
		}
		vkLodJob_t *job = vklThread.todo.front();
		vklThread.todo.pop_front();
		guard.unlock();
		VK_Lod_Simplify( *job );
		guard.lock();
		vklThread.done.push_back( job );
	}
}

static void VK_Shape_RequestLods( vkShape_t *shape, const idDrawVert *verts, const glIndex_t *indexes, bool keepIndexes ) {
	if ( shape->lodsPending || vkl.lodBuildsThisFrame >= r_vkLodBuildsPerFrame.GetInteger() ) {
		return;
	}
	vkl.lodBuildsThisFrame++;
	shape->lodsPending = true;
	vkLodJob_t *job = new vkLodJob_t;
	job->key = shape->key;
	job->numVerts = shape->numVerts;
	job->keepIndexes = keepIndexes;
	job->numLods = 0;
	job->indexes.assign( (const uint32_t *)indexes, (const uint32_t *)indexes + (size_t)shape->numTris * 3 );	// glIndex_t is 32 bit
	job->vertexes.resize( (size_t)shape->numVerts * 8 );
	float *out = job->vertexes.data();
	for ( uint32_t i = 0; i < shape->numVerts; i++, out += 8 ) {
		out[0] = verts[i].xyz[0];
		out[1] = verts[i].xyz[1];
		out[2] = verts[i].xyz[2];
		out[3] = verts[i].st[0];
		out[4] = verts[i].st[1];
		out[5] = verts[i].normal[0];
		out[6] = verts[i].normal[1];
		out[7] = verts[i].normal[2];
	}
	{
		std::lock_guard<std::mutex> guard( vklThread.lock );
		vklThread.todo.push_back( job );
	}
	if ( !vklThread.thread.joinable() ) {
		vklThread.thread = std::thread( VK_Lod_Thread );
	}
	vklThread.wake.notify_all();
}

// render thread, once per frame: finished levels go into the static index pool
static void VK_Lod_Collect( void ) {
	std::vector<vkLodJob_t *> done;
	{
		std::lock_guard<std::mutex> guard( vklThread.lock );
		done.swap( vklThread.done );
	}
	for ( size_t i = 0; i < done.size(); i++ ) {
		vkLodJob_t *job = done[i];
		std::unordered_map<uint64_t, vkShape_t *>::iterator it = vkl.shapes.find( job->key );
		if ( it != vkl.shapes.end() && it->second->lodsPending ) {
			vkShape_t *shape = it->second;
			shape->lodsPending = false;
			shape->lodsTried = true;
			for ( int level = 0; level < job->numLods; level++ ) {
				vkRange_t range;
				if ( !VK_Scene_AllocIndexes( job->lodIndexes[level].data(), (uint32_t)job->lodIndexes[level].size(), range ) ) {
					break;
				}
				shape->lodRanges[level] = range;
				shape->lodError[level] = job->lodError[level];
				if ( job->keepIndexes ) {
					shape->lodIndexes[level].swap( job->lodIndexes[level] );
				}
				shape->numLods++;
			}
		}
		delete job;
	}
}
// End of Code Modification - Changing Meshes

// the vertex cache freed a static slot and no frame reads it any more
void VK_Lod_FreeSlot( int slot ) {
	vkl.slotShapes.erase( slot );	// the shape stays cached for other slots
}

void VK_Lod_BeginView( const viewDef_t *view ) {
	vkl.view = view;
	vkl.lodSurfaces = 0;
	if ( !view ) {
		return;
	}
	vkl.viewOrigin = view->renderView.vieworg;
	// projectionMatrix[0] is cot( fov_x / 2 ): half the viewport width in pixels per unit at distance 1
	float width = (float)( view->viewport.x2 - view->viewport.x1 + 1 );
	vkl.pixelsPerUnit = fabsf( view->projectionMatrix[0] ) * width * 0.5f;
	if ( vkl.lastFrame != vkr.frameSerial ) {
		vkl.lastFrame = vkr.frameSerial;
		vkl.lodBuildsThisFrame = 0;
		VK_Lod_Collect();	// Code Modification - Changing Meshes
		VK_Shape_Sweep();
	}
}

static float VK_BoundsDistance( const idBounds &bounds, const idVec3 &p ) {
	idVec3 closest;
	for ( int i = 0; i < 3; i++ ) {
		closest[i] = idMath::ClampFloat( bounds[0][i], bounds[1][i], p[i] );
	}
	return ( closest - p ).Length();
}

/*
=====================
VK_Lod_Pick

The coarsest simplified level whose error, seen from the eye at the nearest point of the surface's bounds, stays
under r_vkLodPixels. Levels are made the first time a mesh is far enough to want one.
=====================
*/
// Code Modification - Cheaper Monsters: split out of VK_Lod_Select, shared with VK_Lod_SelectStreamed (slot -1)
static const vkShape_t *VK_Lod_Pick( const drawSurf_t *surf, int slot, const idBounds &localBounds, const void *verts, int numVerts,
		const void *indexes, int numIndexes, int &best ) {
	if ( !vkl.initialized || !vkl.view || !r_vkMeshLod.GetBool() || !surf->space || !surf->material ) {
		return NULL;
	}
	if ( numIndexes / 3 < r_vkLodMinTriangles.GetInteger() || surf->space->weaponDepthHack || surf->material->HasGui() ) {
		return NULL;
	}
	idVec3 localEye;
	R_GlobalPointToLocal( surf->space->modelMatrix, vkl.viewOrigin, localEye );
	float dist = VK_BoundsDistance( localBounds, localEye );
	// world units one pixel covers there, times the allowed pixels
	const float pixels = VK_Lod_IsAnimated( surf ) ? r_vkLodPixelsAnimated.GetFloat() : r_vkLodPixels.GetFloat();	// Code Modification - Cheaper Monsters
	float allowed = pixels * Max( dist, 1.0f ) / Max( vkl.pixelsPerUnit, 1e-3f );
	// Code Modification - Monster Crowds: off screen it is only seen as a shadow or in a reflection. On screen the rays
	// need the mesh that is drawn, another one would throw shadows on its own skin.
	if ( surf->space->scissorRect.IsEmpty() && VK_Lod_IsAnimated( surf ) ) {
		allowed *= r_vkLodRays.GetFloat();
	}
	// End of Code Modification - Monster Crowds
	vkShape_t *shape = VK_Shape_Get( surf, slot, verts, numVerts, indexes, numIndexes );
	if ( !shape->lodsTried ) {
		// not worth the work while even a lossless level would barely change anything on screen
		if ( allowed < localBounds.GetRadius() * 0.002f ) {
			return NULL;
		}
		// Code Modification - Changing Meshes
		const bool animated = VK_Lod_IsAnimated( surf );
		if ( animated && shape->framesSeen < r_vkLodStableFrames.GetInteger() ) {
			return NULL;
		}
		// Code Modification - GPU Skinning: once per mesh, the simplifier wants the vertexes
		if ( surf->geo->pose ) {
			verts = VK_SurfaceVertexes( surf->geo );
		}
		// End of Code Modification - GPU Skinning
		VK_Shape_RequestLods( shape, (const idDrawVert *)verts, (const glIndex_t *)indexes, animated );
		// End of Code Modification - Changing Meshes
	}
	best = -1;
	for ( int i = 0; i < shape->numLods; i++ ) {
		if ( shape->lodError[i] <= allowed ) {
			best = i;
		}
	}
	if ( best < 0 ) {
		return NULL;
	}
	vkl.lodSurfaces++;
	return shape;
}

bool VK_Lod_Select( const drawSurf_t *surf, int slot, const idBounds &localBounds, const void *verts, int numVerts,
		const void *indexes, int numIndexes, int &lod, uint32_t &firstIndex, uint32_t &count ) {
	int best;
	const vkShape_t *shape = VK_Lod_Pick( surf, slot, localBounds, verts, numVerts, indexes, numIndexes, best );
	if ( !shape ) {
		return false;
	}
	lod = best + 1;
	firstIndex = shape->lodRanges[best].first;
	count = shape->lodRanges[best].count;
	return true;
}

bool VK_Lod_SelectStreamed( const drawSurf_t *surf, const idBounds &localBounds, const void *verts, int numVerts,
		const void *indexes, int numIndexes, int &lod, const uint32_t *&list, uint32_t &count ) {
	if ( !r_vkMeshLodAnimated.GetBool() || !VK_Lod_IsAnimated( surf ) ) {
		return false;
	}
	int best;
	const vkShape_t *shape = VK_Lod_Pick( surf, -1, localBounds, verts, numVerts, indexes, numIndexes, best );
	if ( !shape || shape->lodIndexes[best].empty() ) {
		return false;
	}
	lod = best + 1;
	list = shape->lodIndexes[best].data();
	count = (uint32_t)shape->lodIndexes[best].size();
	return true;
}
// End of Code Modification - Cheaper Monsters

int VK_Lod_Surfaces( void ) {
	return vkl.lodSurfaces;
}
// End of Code Modification - Mesh LOD ////////////////////////////////////////////////////////////////
