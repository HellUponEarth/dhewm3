/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Blood Fluid: the engine side of idFluidService (framework/FluidService.h): the thread that
// runs the simulation (framework/fluid/FluidSim.h) and the render models that show its surface.

// before idlib's headers, which redefine names the standard library uses
#include <vector>
#include <memory>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include <algorithm>
#include <map>	// Code Modification - GPU Blood Fluid
#include "framework/fluid/FluidSim.h"
#include "framework/fluid/FluidGpu.h"	// Code Modification - GPU Blood Fluid

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/ModelManager.h"
#include "framework/FluidService.h"

/*
================================================================================

	idRenderModelFluid

	A piece of the surface. The mesh is swapped in by Collect; the renderer copies it when the entity was
	updated (DM_CACHED), so blood at rest costs nothing per frame. It is an ordinary lit opaque surface to the
	renderer: lights, shadows, reflections and path tracing work without anything made for blood.

================================================================================
*/
class idRenderModelFluid : public idRenderModelStatic {
public:
								idRenderModelFluid( void ) : material( NULL ), gpuMesh( 0 ) { meshBounds.Clear(); }

	virtual dynamicModel_t		IsDynamicModel( void ) const { return DM_CACHED; }
	virtual idBounds			Bounds( const struct renderEntity_s *ent ) const { return meshBounds; }
	virtual idRenderModel *		InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel );

	std::vector<idDrawVert>		verts;		// complete, made by the fluid's thread
	std::vector<int>			indexes;
	idBounds					meshBounds;
	const idMaterial *			material;
	unsigned int				gpuMesh;	// Code Modification - GPU Blood Fluid: not 0 = the mesh is on the graphics card
};

idRenderModel *idRenderModelFluid::InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel ) {
	// The cached copy is always the previous mesh with another size, so there is nothing to reuse.
	delete cachedModel;
	if ( ( indexes.empty() && !gpuMesh ) || material == NULL ) {
		return NULL;
	}
	srfTriangles_t *tri = R_AllocStaticTriSurf();
	// Code Modification - GPU Blood Fluid
	if ( gpuMesh ) {
		// one triangle without area in the middle: decals, traces and caches that read this surface find nothing to hit
		R_AllocStaticTriSurfVerts( tri, 3 );
		R_AllocStaticTriSurfIndexes( tri, 3 );
		for ( int i = 0; i < 3; i++ ) {
			idDrawVert &v = tri->verts[i];
			v.Clear();
			v.xyz = meshBounds.GetCenter();
			v.normal.Set( 0.0f, 0.0f, 1.0f );
			v.tangents[0].Set( 1.0f, 0.0f, 0.0f );
			v.tangents[1].Set( 0.0f, 1.0f, 0.0f );
			v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
			tri->indexes[i] = i;
		}
		tri->numVerts = tri->numIndexes = 3;
		tri->gpuMesh = gpuMesh;
	} else {
	// End of Code Modification - GPU Blood Fluid
	R_AllocStaticTriSurfVerts( tri, (int)verts.size() );
	R_AllocStaticTriSurfIndexes( tri, (int)indexes.size() );
	memcpy( (void *)tri->verts, &verts[0], verts.size() * sizeof( tri->verts[0] ) );
	assert( sizeof( tri->indexes[0] ) == sizeof( indexes[0] ) );
	memcpy( tri->indexes, &indexes[0], indexes.size() * sizeof( tri->indexes[0] ) );
	tri->numVerts = (int)verts.size();
	tri->numIndexes = (int)indexes.size();
	}	// Code Modification - GPU Blood Fluid
	tri->bounds = meshBounds;
	tri->tangentsCalculated = true;

	idRenderModelStatic *model = new idRenderModelStatic;
	model->InitEmpty( "_fluid_snapshot" );
	modelSurface_t surf;
	memset( &surf, 0, sizeof( surf ) );
	surf.id = 0;
	surf.shader = material;
	surf.geometry = tri;
	model->AddSurface( surf );
	return model;
}

static fluid::Vec3 ToFluid( const float *v ) {
	return fluid::Vec3( v[0], v[1], v[2] );
}

/*
================================================================================

	idFluidServiceLocal

================================================================================
*/
class idFluidServiceLocal : public idFluidService {
public:
							idFluidServiceLocal( bool second );
	virtual					~idFluidServiceLocal( void );
	virtual int				Version( void ) const { return FLUID_SERVICE_VERSION; }
	virtual void			Reset( void );
	virtual void			SetWorld( const float *points, int numPoints, const int *indexes, const unsigned char *triangleFlags, int numTriangles );
	virtual int				AddMesh( const float *points, int numPoints, const int *indexes, int numTriangles );
	virtual bool			Collect( const fluidSurface_t **surfaces, int *numSurfaces, const fluidStain_t **stains, int *numStains );
	virtual bool			Step( float seconds, const fluidSettings_t &settings, const float viewOrigin[3],
								const fluidEmit_t *emits, int numEmits, const fluidCollider_t *colliders, int numColliders );
	virtual void			GetStats( fluidStats_t &stats ) const { stats = lastStats; }

private:
	typedef struct triangleInput_s {
		std::vector<fluid::Vec3> points;
		std::vector<int>	indexes;
		std::vector<uint8_t> flags;
	} triangleInput_t;

	// places, distances and speeds; ToFluid is for directions
	fluid::Vec3				ToFluidScaled( const float *v ) const { return ToFluid( v ) * ( 1.0f / scale ); }
	void					Run( void );
	std::unique_lock<std::mutex> Wait( void );		// Code Modification - GPU Blood Fluid: the thread stays idle while the caller has the lock
	void					BuildWorld( void );
	idRenderModelFluid *	SlotModel( int slot );
	void					MakeDrawVerts( void );

	// Code Modification - GPU Blood Fluid: the same steps with the drops on the graphics card. The thread only prepares the
	// input and sorts out the results, which come a few frames later (framework/fluid/FluidGpu.h).
	typedef struct gpuRegion_s {
		int					slot;
		uint32_t			hash;
		float				distance;			// not in the last result: < 0
	} gpuRegion_t;
	typedef struct gpuChange_s {
		uint32_t			key;				// 0 = the piece is gone
		fluid::Vec3			mins, maxs;			// game units
	} gpuChange_t;

	void					RunGpu( void );
	void					GpuStep( void );
	void					GpuResult( const fluid::GpuResult &result );
	const fluid::GpuMesh *	GpuPlace( const std::shared_ptr<const fluid::TriMesh> &mesh );
	void					GpuForget( void );
	void					SwitchTo( bool gpu );
	static void				GpuListener( void );

	float					scale;				// r_bloodDropSize; only changes in Reset, while the thread is idle
	const bool				second;				// see Fluid_GetSecondService(): never touches the graphics card's fluid
	bool					useGpu;				// changed by the game thread while the other one has nothing to do
	bool					gpuResultWaiting;	// under the lock
	// the fluid thread's
	uint32_t				gpuEpoch, gpuNumber;
	fluid::GpuResult		gpuLast;			// without its lists
	std::map<uint32_t, int>	gpuSpawned;			// number of a packet -> new drops, of those not in gpuLast
	std::map<const fluid::TriMesh *, std::shared_ptr<const fluid::GpuMesh> > gpuPlaces;
	std::vector<std::shared_ptr<const fluid::GpuMesh> > gpuNewMeshes;
	uint32_t				gpuTris, gpuCells, gpuRefs;
	std::unordered_map<uint32_t, gpuRegion_t> gpuRegions;
	std::vector<int>		gpuFreeSlots;
	int						gpuNumSlots;
	float					gpuRestSeconds;		// passed without a packet, all blood lay still
	float					gpuCellSize, gpuViewScale;
	// what Collect hands out next, under the lock
	std::map<int, gpuChange_t> gpuChanges;
	std::vector<fluid::Stain> gpuStains;
	fluid::Stats			gpuStats;
	uint64_t				gpuSet;
	int						gpuPending;			// packets without a result
	// End of Code Modification - GPU Blood Fluid

	fluid::Sim				sim;
	std::thread				thread;
	std::mutex				lock;
	std::condition_variable	wake, idle;
	bool					busy;			// a step belongs to the thread; everything below it is off limits
	bool					working;		// Code Modification - GPU Blood Fluid: the thread is not waiting; it also is when results of the graphics card arrive
	bool					quit;

	// input and output of a step, owned by the thread while busy
	std::unique_ptr<triangleInput_t> newWorld;
	std::shared_ptr<const fluid::TriMesh> world;	// Code Modification - GPU Blood Fluid
	float					seconds;
	fluid::Vec3				viewOrigin;
	// Code Modification - GPU Blood Fluid: the thread reads the settings for results too, so it takes new ones over itself
	fluid::Vec3				nextView;
	fluid::Settings			nextSettings;
	std::vector<fluid::Emit> emits;
	std::vector<fluid::Collider> colliders;
	std::vector<fluid::Mesh> meshes;
	std::vector<std::vector<idDrawVert> > drawVerts;	// of meshes
	std::vector<fluid::Stain> stains;

	// game thread only
	bool					collected;
	const idMaterial *		material;
	std::vector<std::shared_ptr<const fluid::TriMesh> > meshList;
	std::unordered_map<int, fluid::Collider> lastColliders;
	std::vector<idRenderModelFluid *> models;	// owned by the model manager
	std::vector<fluidSurface_t> outSurfaces;
	std::vector<fluidStain_t> outStains;
	int						generation;
	fluidStats_t			lastStats;
};

static idFluidServiceLocal *fluidService = NULL;
static idFluidServiceLocal *secondFluidService = NULL;

static int Fluid_NumThreads( void ) {
	// leave the main and the render thread their cores
	const int cores = (int)std::thread::hardware_concurrency();
	return cores >= 12 ? 6 : idMath::ClampInt( 1, 4, cores - 2 );
}

// The simulation sees the level this much bigger or smaller, so this is the size of its drops in the game. Finer blood costs
// the same per drop, but there is less of it: half the size is an eighth of the volume. The game's nozzles (BloodFluid.cpp)
// go by it too, and start the fluid again when it changes.
static idCVar r_bloodDropSize( "r_bloodDropSize", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: how thick its drops and streams are; 1.2 = the thick blood it had at first", 0.4f, 1.2f );

static void FromFluid( const fluid::Vec3 &v, float *out ) {
	out[0] = v.x;
	out[1] = v.y;
	out[2] = v.z;
}

idFluidServiceLocal::idFluidServiceLocal( bool _second ) : second( _second ), sim( _second ? Min( Fluid_NumThreads(), 2 ) : Fluid_NumThreads() ), busy( false ), working( false ), quit( false ), seconds( 0.0f ), collected( false ), material( NULL ), generation( 0 ) {
	memset( &lastStats, 0, sizeof( lastStats ) );
	scale = r_bloodDropSize.GetFloat();
	// Code Modification - GPU Blood Fluid
	useGpu = gpuResultWaiting = false;
	gpuEpoch = gpuNumber = 0;
	gpuNumSlots = 0;
	GpuForget();
	if ( !second ) {
		VK_Fluid_SetListener( GpuListener );
	}
	// End of Code Modification - GPU Blood Fluid
	thread = std::thread( &idFluidServiceLocal::Run, this );
}

idFluidServiceLocal::~idFluidServiceLocal( void ) {
	// Code Modification - GPU Blood Fluid
	if ( !second ) {
		VK_Fluid_SetListener( NULL );
	}
	// End of Code Modification - GPU Blood Fluid
	{
		std::lock_guard<std::mutex> l( lock );
		quit = true;
	}
	wake.notify_all();
	thread.join();
}

void idFluidServiceLocal::Run( void ) {
	for ( ;; ) {
		{
			std::unique_lock<std::mutex> l( lock );
			while ( !busy && !quit && !gpuResultWaiting ) {	// Code Modification - GPU Blood Fluid: + gpuResultWaiting
				wake.wait( l );
			}
			if ( quit ) {
				return;
			}
			working = true;
		}
		// Code Modification - GPU Blood Fluid
		if ( useGpu || !busy ) {
			RunGpu();
			{
				std::lock_guard<std::mutex> l( lock );
				working = false;
			}
			idle.notify_all();
			continue;
		}
		// End of Code Modification - GPU Blood Fluid
		BuildWorld();
		viewOrigin = nextView;
		sim.settings = nextSettings;
		sim.Step( seconds, emits, colliders, viewOrigin, stains, meshes );
		MakeDrawVerts();
		{
			std::lock_guard<std::mutex> l( lock );
			busy = working = false;
		}
		idle.notify_all();
	}
}

void idFluidServiceLocal::BuildWorld( void ) {
	if ( newWorld ) {
		// a big level has a few hundred thousand triangles; sorting them in here keeps it out of the load time
		std::shared_ptr<fluid::TriMesh> mesh( new fluid::TriMesh );
		mesh->Build( newWorld->points, newWorld->indexes, newWorld->flags, 16.0f );
		sim.SetWorld( mesh );
		gpuPlaces.erase( world.get() );	// Code Modification - GPU Blood Fluid: a later mesh may get its address
		world = mesh;
		newWorld.reset();
	}
}

// Code Modification - GPU Blood Fluid ////////////////////////////////////////////////////////////////////

// from the renderer's back end
void idFluidServiceLocal::GpuListener( void ) {
	{
		std::lock_guard<std::mutex> l( fluidService->lock );
		fluidService->gpuResultWaiting = true;
	}
	fluidService->wake.notify_all();
}

void idFluidServiceLocal::RunGpu( void ) {
	bool step;
	{
		std::lock_guard<std::mutex> l( lock );
		gpuResultWaiting = false;
		step = busy && useGpu;
	}
	std::unique_ptr<fluid::GpuResult> result;
	while ( VK_Fluid_TakeResult( result ) ) {
		if ( useGpu && result->epoch == gpuEpoch ) {
			GpuResult( *result );
		}
	}
	if ( !step ) {
		return;
	}
	BuildWorld();
	viewOrigin = nextView;
	sim.settings = nextSettings;
	GpuStep();
	std::lock_guard<std::mutex> l( lock );
	busy = false;
}

// where a mesh is in the renderer's buffers; the first time it goes along with the next packet
const fluid::GpuMesh *idFluidServiceLocal::GpuPlace( const std::shared_ptr<const fluid::TriMesh> &mesh ) {
	std::shared_ptr<const fluid::GpuMesh> &place = gpuPlaces[mesh.get()];
	if ( !place ) {
		std::shared_ptr<fluid::GpuMesh> flat( new fluid::GpuMesh );
		flat->firstTri = gpuTris;
		flat->firstCell = gpuCells;
		flat->firstRef = gpuRefs;
		fluid::Sim::GpuFlatten( *mesh, *flat );
		gpuTris += (uint32_t)flat->tris.size();
		gpuCells += (uint32_t)flat->cells.size() / 4;
		gpuRefs += (uint32_t)flat->refs.size();
		place = flat;
		gpuNewMeshes.push_back( flat );
	}
	return place.get();
}

void idFluidServiceLocal::GpuStep( void ) {
	const bool tick = sim.GpuTick( seconds );
	bool still = !tick && emits.empty() && gpuSpawned.empty() && gpuLast.awake == 0 && gpuCellSize == sim.settings.cellSize;
	for ( size_t i = 0; i < colliders.size() && still; i++ ) {
		still = !colliders[i].moved;
	}
	gpuRestSeconds += seconds;
	if ( still ) {
		return;
	}
	gpuCellSize = sim.settings.cellSize;

	std::unique_ptr<fluid::GpuPacket> packet( new fluid::GpuPacket );
	std::vector<uint32_t> places( colliders.size() * 2, 0 );
	for ( size_t i = 0; i < colliders.size(); i++ ) {
		if ( colliders[i].mesh ) {
			const fluid::GpuMesh *m = GpuPlace( colliders[i].mesh );
			places[i * 2] = m->firstCell;
			places[i * 2 + 1] = m->mask;
		}
	}
	packet->worldCell = packet->worldMask = 0;
	if ( world && !world->tris.empty() ) {
		const fluid::GpuMesh *m = GpuPlace( world );
		packet->worldCell = m->firstCell;
		packet->worldMask = m->mask;
	}
	packet->meshes.swap( gpuNewMeshes );

	int present = gpuLast.drops;
	for ( std::map<uint32_t, int>::const_iterator it = gpuSpawned.begin(); it != gpuSpawned.end(); ++it ) {
		present += it->second;
	}
	sim.GpuPacketBegin( *packet, seconds, emits, colliders, places, present, gpuLast );
	packet->epoch = gpuEpoch;
	packet->number = ++gpuNumber;
	packet->seconds = gpuRestSeconds;
	gpuRestSeconds = 0.0f;
	packet->gravity[0] = sim.settings.gravity.x;
	packet->gravity[1] = sim.settings.gravity.y;
	packet->gravity[2] = sim.settings.gravity.z;
	packet->view[0] = viewOrigin.x;
	packet->view[1] = viewOrigin.y;
	packet->view[2] = viewOrigin.z;
	packet->viewDistance = sim.settings.viewDistance * gpuViewScale;
	packet->drySeconds = sim.settings.drySeconds;
	packet->cellSize = sim.settings.cellSize;
	packet->scale = scale;
	packet->fineness = sim.settings.fineness;
	packet->maxDrops = sim.settings.maxParticles;
	packet->bound = present + (int)packet->drops.size();
	packet->dryTick = tick;
	gpuSpawned[packet->number] = (int)packet->drops.size();
	{
		std::lock_guard<std::mutex> l( lock );
		gpuPending = (int)gpuSpawned.size();
	}
	VK_Fluid_Submit( std::move( packet ) );
}

void idFluidServiceLocal::GpuResult( const fluid::GpuResult &r ) {
	std::vector<fluid::Stain> newStains;
	sim.settings.maxMsec = VK_Fluid_BudgetMs();
	sim.GpuResultEnd( r, newStains );
	gpuSpawned.erase( gpuSpawned.begin(), gpuSpawned.upper_bound( r.number ) );
	gpuLast.drops = r.drops;
	gpuLast.awake = r.awake;
	gpuLast.recycled = r.recycled;
	memcpy( gpuLast.histogram, r.histogram, sizeof( r.histogram ) );

	std::map<int, gpuChange_t> changes;
	if ( r.set ) {
		// more pieces of the level than there is room for: the far ones have to go
		if ( r.regionsFull > 0 ) {
			gpuViewScale = Max( 0.1f, gpuViewScale * 0.9f );
		} else if ( r.regions.size() < fluid::GPU_MAX_REGIONS / 2 ) {
			gpuViewScale = Min( 1.0f, gpuViewScale * 1.01f );
		}
		std::vector<std::pair<float, const fluid::GpuRegion *> > wanted;
		for ( size_t i = 0; i < r.regions.size(); i++ ) {
			const fluid::GpuRegion &g = r.regions[i];
			const fluid::Vec3 middle( ( g.mins[0] + g.maxs[0] ) * ( 1.0f / 32.0f ), ( g.mins[1] + g.maxs[1] ) * ( 1.0f / 32.0f ), ( g.mins[2] + g.maxs[2] ) * ( 1.0f / 32.0f ) );
			const fluid::Vec3 d = middle - viewOrigin * scale;
			wanted.push_back( std::make_pair( d.x * d.x + d.y * d.y + d.z * d.z, &g ) );
		}
		if ( (int)wanted.size() > sim.settings.maxSurfaces ) {
			std::sort( wanted.begin(), wanted.end() );
			wanted.resize( sim.settings.maxSurfaces );
		}
		for ( std::unordered_map<uint32_t, gpuRegion_t>::iterator it = gpuRegions.begin(); it != gpuRegions.end(); ++it ) {
			it->second.distance = -1.0f;
		}
		for ( size_t i = 0; i < wanted.size(); i++ ) {
			const std::unordered_map<uint32_t, gpuRegion_t>::iterator it = gpuRegions.find( wanted[i].second->key );
			if ( it != gpuRegions.end() ) {
				it->second.distance = wanted[i].first;
			}
		}
		for ( std::unordered_map<uint32_t, gpuRegion_t>::iterator it = gpuRegions.begin(); it != gpuRegions.end(); ) {
			if ( it->second.distance < 0.0f ) {
				gpuChange_t gone;
				gone.key = 0;
				changes[it->second.slot] = gone;
				gpuFreeSlots.push_back( it->second.slot );
				it = gpuRegions.erase( it );
			} else {
				++it;
			}
		}
		for ( size_t i = 0; i < wanted.size(); i++ ) {
			const fluid::GpuRegion &g = *wanted[i].second;
			std::unordered_map<uint32_t, gpuRegion_t>::iterator it = gpuRegions.find( g.key );
			if ( it != gpuRegions.end() && it->second.hash == g.hash ) {
				continue;
			}
			if ( it == gpuRegions.end() ) {
				gpuRegion_t fresh;
				if ( gpuFreeSlots.empty() ) {
					fresh.slot = gpuNumSlots++;
				} else {
					fresh.slot = gpuFreeSlots.back();
					gpuFreeSlots.pop_back();
				}
				fresh.distance = wanted[i].first;
				it = gpuRegions.insert( std::make_pair( g.key, fresh ) ).first;
			}
			it->second.hash = g.hash;
			gpuChange_t c;
			c.key = g.key;
			c.mins = fluid::Vec3( (float)g.mins[0], (float)g.mins[1], (float)g.mins[2] ) * ( 1.0f / 16.0f );
			c.maxs = fluid::Vec3( (float)g.maxs[0], (float)g.maxs[1], (float)g.maxs[2] ) * ( 1.0f / 16.0f );
			changes[it->second.slot] = c;
		}
	}

	std::lock_guard<std::mutex> l( lock );
	for ( std::map<int, gpuChange_t>::const_iterator it = changes.begin(); it != changes.end(); ++it ) {
		gpuChanges[it->first] = it->second;
	}
	gpuStains.insert( gpuStains.end(), newStains.begin(), newStains.end() );
	gpuStats = sim.GetStats();
	gpuStats.surfaces = (int)gpuRegions.size();		// also when this result came without a surface
	gpuPending = (int)gpuSpawned.size();
	if ( r.set ) {
		gpuSet = r.set;
	}
}

// Everything about the blood of the graphics card. The slots stay: the game may still show them.
void idFluidServiceLocal::GpuForget( void ) {
	if ( !second ) {
		VK_Fluid_DropQueues();
	}
	gpuEpoch++;
	gpuNumber = 0;
	gpuLast = fluid::GpuResult();
	gpuSpawned.clear();
	gpuPlaces.clear();
	gpuNewMeshes.clear();
	gpuTris = gpuCells = gpuRefs = 0;
	gpuRegions.clear();
	gpuFreeSlots.clear();
	gpuNumSlots = 0;
	gpuRestSeconds = 0.0f;
	gpuCellSize = 0.0f;
	gpuViewScale = 1.0f;
	gpuChanges.clear();
	gpuStains.clear();
	gpuStats = fluid::Stats();
	gpuSet = 0;
	gpuPending = 0;
}

// r_vkBloodFluid was changed: the blood that is there goes, the level stays. Game thread, no step is running.
void idFluidServiceLocal::SwitchTo( bool gpu ) {
	const std::unique_lock<std::mutex> threadIsIdle = Wait();
	useGpu = gpu;
	sim.Reset();
	GpuForget();
	stains.clear();
	meshes.clear();
	drawVerts.clear();
	// the next Collect takes all pieces off the screen
	for ( size_t i = 0; i < models.size(); i++ ) {
		fluid::Mesh none;
		none.slot = (int)i;
		meshes.push_back( none );
	}
	drawVerts.resize( meshes.size() );
	collected = false;
}
// End of Code Modification - GPU Blood Fluid /////////////////////////////////////////////////////////////

// Tangents and the rest of the renderer's vertex are made here, so the main thread only copies them.
void idFluidServiceLocal::MakeDrawVerts( void ) {
	drawVerts.resize( meshes.size() );
	for ( size_t m = 0; m < meshes.size(); m++ ) {
		const std::vector<fluid::Vertex> &from = meshes[m].verts;
		std::vector<idDrawVert> &to = drawVerts[m];
		to.resize( from.size() );
		for ( size_t i = 0; i < from.size(); i++ ) {
			const fluid::Vertex &f = from[i];
			idDrawVert &v = to[i];
			v.xyz.Set( f.pos.x * scale, f.pos.y * scale, f.pos.z * scale );
			v.normal.Set( f.normal.x, f.normal.y, f.normal.z );
			// the material has no texture that needs real coordinates; these keep one usable
			v.st.Set( ( v.xyz.x + v.xyz.z ) * ( 1.0f / 32.0f ), ( v.xyz.y - v.xyz.z ) * ( 1.0f / 32.0f ) );
			const idVec3 side = idMath::Fabs( v.normal.z ) < 0.9f ? idVec3( v.normal.y, -v.normal.x, 0.0f ) : idVec3( 0.0f, v.normal.z, -v.normal.y );
			v.tangents[0] = side * ( 1.0f / sqrtf( side.x * side.x + side.y * side.y + side.z * side.z ) );
			v.tangents[1] = v.normal.Cross( v.tangents[0] );
			v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
		}
	}
}

std::unique_lock<std::mutex> idFluidServiceLocal::Wait( void ) {
	std::unique_lock<std::mutex> l( lock );
	while ( busy || working ) {
		idle.wait( l );
	}
	return l;
}

void idFluidServiceLocal::Reset( void ) {
	const std::unique_lock<std::mutex> threadIsIdle = Wait();
	scale = r_bloodDropSize.GetFloat();
	// Code Modification - GPU Blood Fluid
	world.reset();
	GpuForget();
	// End of Code Modification - GPU Blood Fluid
	sim.Reset();
	sim.SetWorld( std::shared_ptr<const fluid::TriMesh>() );
	newWorld.reset();
	emits.clear();
	colliders.clear();
	meshes.clear();
	drawVerts.clear();
	stains.clear();
	meshList.clear();
	lastColliders.clear();
	outSurfaces.clear();
	outStains.clear();
	collected = false;
	for ( size_t i = 0; i < models.size(); i++ ) {
		std::vector<idDrawVert>().swap( models[i]->verts );
		std::vector<int>().swap( models[i]->indexes );
		models[i]->meshBounds.Clear();
		models[i]->gpuMesh = 0;	// Code Modification - GPU Blood Fluid
	}
	memset( &lastStats, 0, sizeof( lastStats ) );
}

void idFluidServiceLocal::SetWorld( const float *points, int numPoints, const int *indexes, const unsigned char *triangleFlags, int numTriangles ) {
	const std::unique_lock<std::mutex> threadIsIdle = Wait();
	std::unique_ptr<triangleInput_t> in( new triangleInput_t );
	in->points.resize( numPoints );
	for ( int i = 0; i < numPoints; i++ ) {
		in->points[i] = ToFluidScaled( points + i * 3 );
	}
	in->indexes.assign( indexes, indexes + numTriangles * 3 );
	if ( triangleFlags ) {
		in->flags.assign( triangleFlags, triangleFlags + numTriangles );
	}
	newWorld = std::move( in );
}

int idFluidServiceLocal::AddMesh( const float *points, int numPoints, const int *indexes, int numTriangles ) {
	if ( numTriangles <= 0 ) {
		return 0;
	}
	std::vector<fluid::Vec3> p( numPoints );
	for ( int i = 0; i < numPoints; i++ ) {
		p[i] = ToFluidScaled( points + i * 3 );
	}
	std::shared_ptr<fluid::TriMesh> mesh( new fluid::TriMesh );
	mesh->Build( p, std::vector<int>( indexes, indexes + numTriangles * 3 ), std::vector<uint8_t>(), 16.0f );
	if ( mesh->tris.empty() ) {
		return 0;
	}
	meshList.push_back( mesh );
	return (int)meshList.size();
}

idRenderModelFluid *idFluidServiceLocal::SlotModel( int slot ) {
	while ( (int)models.size() <= slot ) {
		// Kept by the model manager under a name, so a demo that recorded the entity finds an (empty) model
		// on playback instead of drawing a default box.
		idRenderModelFluid *model = new idRenderModelFluid;
		model->InitEmpty( va( second ? "_fluidSecond%i" : "_fluid%i", (int)models.size() ) );
		model->SetLevelLoadReferenced( true );
		renderModelManager->AddModel( model );
		models.push_back( model );
	}
	return models[slot];
}

bool idFluidServiceLocal::Collect( const fluidSurface_t **surfaces, int *numSurfaces, const fluidStain_t **stainList, int *numStains ) {
	*numSurfaces = *numStains = 0;
	{
		std::lock_guard<std::mutex> l( lock );
		if ( busy ) {
			return false;
		}
	}
	// Code Modification - GPU Blood Fluid
	if ( useGpu && VK_Fluid_Wanted() && VK_Fluid_Backlog() >= 3 ) {
		return false;		// the picture is behind (or there is none, in a menu): the blood waits for it
	}
	uint64_t gpuShown = 0;
	std::map<int, gpuChange_t> changes;
	if ( useGpu ) {
		std::lock_guard<std::mutex> l( lock );
		changes.swap( gpuChanges );
		stains.swap( gpuStains );
		gpuStains.clear();
		gpuShown = gpuSet;
	}
	// End of Code Modification - GPU Blood Fluid
	collected = true;
	outSurfaces.clear();
	outStains.clear();
	for ( size_t i = 0; i < meshes.size(); i++ ) {
		fluid::Mesh &m = meshes[i];
		idRenderModelFluid *model = SlotModel( m.slot );
		model->gpuMesh = 0;	// Code Modification - GPU Blood Fluid
		model->verts.swap( drawVerts[i] );
		model->indexes.swap( m.indexes );
		model->material = material;
		model->meshBounds.Clear();
		fluidSurface_t s;
		memset( &s, 0, sizeof( s ) );
		s.index = m.slot;
		s.generation = ++generation & 0xffff;
		if ( !model->indexes.empty() ) {
			model->meshBounds[0] = idVec3( m.mins.x, m.mins.y, m.mins.z ) * scale;
			model->meshBounds[1] = idVec3( m.maxs.x, m.maxs.y, m.maxs.z ) * scale;
			model->meshBounds.ExpandSelf( 0.1f );
			s.model = model;
			for ( int k = 0; k < 3; k++ ) {
				s.mins[k] = model->meshBounds[0][k];
				s.maxs[k] = model->meshBounds[1][k];
			}
		}
		// A slot that was freed and used again in the same step is in the list twice; the last one counts, and
		// the game handles them in order.
		outSurfaces.push_back( s );
	}
	// Code Modification - GPU Blood Fluid: the mesh stays where it is, the model only gets its name
	for ( std::map<int, gpuChange_t>::const_iterator it = changes.begin(); it != changes.end(); ++it ) {
		idRenderModelFluid *model = SlotModel( it->first );
		const gpuChange_t &c = it->second;
		std::vector<idDrawVert>().swap( model->verts );
		std::vector<int>().swap( model->indexes );
		model->material = material;
		model->gpuMesh = c.key;
		model->meshBounds.Clear();
		fluidSurface_t s;
		memset( &s, 0, sizeof( s ) );
		s.index = it->first;
		s.generation = ++generation & 0xffff;
		if ( c.key ) {
			model->meshBounds[0] = idVec3( c.mins.x, c.mins.y, c.mins.z );
			model->meshBounds[1] = idVec3( c.maxs.x, c.maxs.y, c.maxs.z );
			model->meshBounds.ExpandSelf( 0.1f );
			s.model = model;
			for ( int k = 0; k < 3; k++ ) {
				s.mins[k] = model->meshBounds[0][k];
				s.maxs[k] = model->meshBounds[1][k];
			}
		}
		outSurfaces.push_back( s );
	}
	if ( gpuShown ) {
		VK_Fluid_Collected( gpuShown );
	}
	// End of Code Modification - GPU Blood Fluid
	for ( size_t i = 0; i < stains.size(); i++ ) {
		fluidStain_t s;
		FromFluid( stains[i].pos * scale, s.pos );
		FromFluid( stains[i].normal, s.normal );
		FromFluid( stains[i].velocity * scale, s.velocity );
		s.size = stains[i].size * scale;
		s.collider = stains[i].collider;
		outStains.push_back( s );
	}
	meshes.clear();
	stains.clear();
	// Code Modification - GPU Blood Fluid
	fluid::Stats st;
	if ( useGpu ) {
		std::lock_guard<std::mutex> l( lock );
		st = gpuStats;
	} else {
		st = sim.GetStats();
	}
	// End of Code Modification - GPU Blood Fluid
	lastStats.particles = st.particles;
	lastStats.awake = st.awake;
	lastStats.limit = st.limit;
	lastStats.verts = st.verts;
	lastStats.surfaces = st.surfaces;
	lastStats.msec = st.msec;
	*surfaces = outSurfaces.empty() ? NULL : &outSurfaces[0];
	*numSurfaces = (int)outSurfaces.size();
	*stainList = outStains.empty() ? NULL : &outStains[0];
	*numStains = (int)outStains.size();
	return true;
}

bool idFluidServiceLocal::Step( float sec, const fluidSettings_t &s, const float view[3],
								const fluidEmit_t *emitList, int numEmits, const fluidCollider_t *colliderList, int numColliders ) {
	if ( !collected || sec <= 0.0f ) {
		return false;
	}
	// Code Modification - GPU Blood Fluid
	if ( useGpu != ( !second && VK_Fluid_Wanted() ) ) {
		SwitchTo( !useGpu );
		if ( !models.empty() ) {
			return false;		// Collect has to take the old pieces away first
		}
	}
	int pending = 0;
	if ( useGpu ) {
		std::lock_guard<std::mutex> l( lock );
		pending = gpuPending;
	}
	// End of Code Modification - GPU Blood Fluid
	if ( numEmits == 0 && lastStats.particles == 0 && lastStats.surfaces == 0 && pending == 0 ) {
		lastColliders.clear();
		return false;
	}
	collected = false;
	material = s.material;
	seconds = sec;
	nextView = ToFluidScaled( view );
	nextSettings.gravity = ToFluidScaled( s.gravity );
	nextSettings.maxParticles = idMath::ClampInt( 256, 65536, s.maxParticles );
	nextSettings.maxSurfaces = idMath::ClampInt( 1, 1024, s.maxSurfaces );
	nextSettings.maxMsec = s.maxMsec;
	nextSettings.drySeconds = s.drySeconds;
	nextSettings.cellSize = idMath::ClampFloat( 0.5f, 2.0f, s.cellSize );
	nextSettings.viewDistance = s.viewDistance / scale;
	nextSettings.fineness = 1.2f / scale;
	nextSettings.cellSize *= 0.95f + 0.05f * nextSettings.fineness;	// finer blood is seen as streaks; its mesh can be a bit coarser

	emits.resize( numEmits );
	for ( int i = 0; i < numEmits; i++ ) {
		emits[i].origin = ToFluidScaled( emitList[i].origin );
		emits[i].dir = ToFluid( emitList[i].dir );
		emits[i].baseVelocity = ToFluidScaled( emitList[i].baseVelocity );
		emits[i].radius = emitList[i].radius / scale;
		emits[i].spread = emitList[i].spread;
		emits[i].speed = emitList[i].speed / scale;
		emits[i].count = emitList[i].count;
	}

	colliders.clear();
	std::unordered_map<int, fluid::Collider> now;
	for ( int i = 0; i < numColliders && i < FLUID_MAX_COLLIDERS; i++ ) {
		const fluidCollider_t &in = colliderList[i];
		if ( in.mesh < 0 || in.mesh > (int)meshList.size() ) {
			continue;
		}
		fluid::Collider c;
		c.id = in.id;
		if ( in.mesh ) {
			c.mesh = meshList[in.mesh - 1];
		}
		c.halfExtents = ToFluidScaled( in.halfExtents );
		c.origin = ToFluidScaled( in.origin );
		for ( int a = 0; a < 3; a++ ) {
			c.axis[a] = ToFluid( in.axis + a * 3 );
		}
		// Where it was in the last step. Something new, or that jumped, has not moved: it must not sweep blood
		// across the room.
		std::unordered_map<int, fluid::Collider>::const_iterator last = lastColliders.find( in.id );
		c.prevOrigin = c.origin;
		memcpy( c.prevAxis, c.axis, sizeof( c.axis ) );
		c.moved = false;
		if ( last != lastColliders.end() ) {
			const fluid::Vec3 d = last->second.origin - c.origin;
			float turn = 0.0f;
			for ( int a = 0; a < 3; a++ ) {
				const fluid::Vec3 t = last->second.axis[a] - c.axis[a];
				turn += t.x * t.x + t.y * t.y + t.z * t.z;
			}
			const float dist2 = d.x * d.x + d.y * d.y + d.z * d.z;
			if ( dist2 < 48.0f * 48.0f && turn < 1.0f && ( dist2 > 0.0001f || turn > 0.000001f ) ) {
				c.prevOrigin = last->second.origin;
				memcpy( c.prevAxis, last->second.axis, sizeof( c.axis ) );
				c.moved = true;
			}
		}
		const fluid::Vec3 lo = c.mesh ? c.mesh->mins : fluid::Vec3() - c.halfExtents;
		const fluid::Vec3 hi = c.mesh ? c.mesh->maxs : c.halfExtents;
		idBounds b;
		b.Clear();
		for ( int k = 0; k < 8; k++ ) {
			const fluid::Vec3 p( ( k & 1 ) ? hi.x : lo.x, ( k & 2 ) ? hi.y : lo.y, ( k & 4 ) ? hi.z : lo.z );
			const fluid::Vec3 w = c.origin + c.axis[0] * p.x + c.axis[1] * p.y + c.axis[2] * p.z;
			const fluid::Vec3 v = c.prevOrigin + c.prevAxis[0] * p.x + c.prevAxis[1] * p.y + c.prevAxis[2] * p.z;
			b.AddPoint( idVec3( w.x, w.y, w.z ) );
			b.AddPoint( idVec3( v.x, v.y, v.z ) );
		}
		b.ExpandSelf( 2.0f );
		c.mins = fluid::Vec3( b[0].x, b[0].y, b[0].z );
		c.maxs = fluid::Vec3( b[1].x, b[1].y, b[1].z );
		colliders.push_back( c );
		now[in.id] = c;
	}
	lastColliders.swap( now );

	{
		std::lock_guard<std::mutex> l( lock );
		busy = true;
	}
	wake.notify_all();
	return true;
}

/*
====================
Fluid_GetService

Created on first use, so a game without this gore has no extra threads.
====================
*/
idFluidService *Fluid_GetService( void ) {
	if ( !fluidService ) {
		fluidService = new idFluidServiceLocal( false );
	}
	return fluidService;
}

idFluidService *Fluid_GetSecondService( void ) {
	if ( !secondFluidService ) {
		secondFluidService = new idFluidServiceLocal( true );
	}
	return secondFluidService;
}

void Fluid_ShutdownService( void ) {
	delete fluidService;
	fluidService = NULL;
	delete secondFluidService;
	secondFluidService = NULL;
}
// End of Code Modification - Blood Fluid
