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
#include "framework/fluid/FluidSim.h"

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
								idRenderModelFluid( void ) : material( NULL ) { meshBounds.Clear(); }

	virtual dynamicModel_t		IsDynamicModel( void ) const { return DM_CACHED; }
	virtual idBounds			Bounds( const struct renderEntity_s *ent ) const { return meshBounds; }
	virtual idRenderModel *		InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel );

	std::vector<idDrawVert>		verts;		// complete, made by the fluid's thread
	std::vector<int>			indexes;
	idBounds					meshBounds;
	const idMaterial *			material;
};

idRenderModel *idRenderModelFluid::InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel ) {
	// The cached copy is always the previous mesh with another size, so there is nothing to reuse.
	delete cachedModel;
	if ( indexes.empty() || material == NULL ) {
		return NULL;
	}
	srfTriangles_t *tri = R_AllocStaticTriSurf();
	R_AllocStaticTriSurfVerts( tri, (int)verts.size() );
	R_AllocStaticTriSurfIndexes( tri, (int)indexes.size() );
	memcpy( (void *)tri->verts, &verts[0], verts.size() * sizeof( tri->verts[0] ) );
	assert( sizeof( tri->indexes[0] ) == sizeof( indexes[0] ) );
	memcpy( tri->indexes, &indexes[0], indexes.size() * sizeof( tri->indexes[0] ) );
	tri->numVerts = (int)verts.size();
	tri->numIndexes = (int)indexes.size();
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

/*
================================================================================

	idFluidServiceLocal

================================================================================
*/
class idFluidServiceLocal : public idFluidService {
public:
							idFluidServiceLocal( void );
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

	void					Run( void );
	void					Wait( void );
	void					MakeDrawVerts( void );

	fluid::Sim				sim;
	std::thread				thread;
	std::mutex				lock;
	std::condition_variable	wake, idle;
	bool					busy;			// a step belongs to the thread; everything below it is off limits
	bool					quit;

	// input and output of a step, owned by the thread while busy
	std::unique_ptr<triangleInput_t> newWorld;
	float					seconds;
	fluid::Vec3				viewOrigin;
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

static int Fluid_NumThreads( void ) {
	// leave the main and the render thread their cores
	const int cores = (int)std::thread::hardware_concurrency();
	return cores >= 12 ? 6 : idMath::ClampInt( 1, 4, cores - 2 );
}

// The simulation sees the level this much smaller, so its drops are this much bigger in the game. That is 1.7
// times the blood for the same number of particles and vertices, and thicker streams.
static const float FLUID_SCALE = 1.2f;

static fluid::Vec3 ToFluid( const float *v ) {
	return fluid::Vec3( v[0], v[1], v[2] );
}

// places, distances and speeds; ToFluid is for directions
static fluid::Vec3 ToFluidScaled( const float *v ) {
	return ToFluid( v ) * ( 1.0f / FLUID_SCALE );
}

static void FromFluid( const fluid::Vec3 &v, float *out ) {
	out[0] = v.x;
	out[1] = v.y;
	out[2] = v.z;
}

idFluidServiceLocal::idFluidServiceLocal( void ) : sim( Fluid_NumThreads() ), busy( false ), quit( false ), seconds( 0.0f ), collected( false ), material( NULL ), generation( 0 ) {
	memset( &lastStats, 0, sizeof( lastStats ) );
	thread = std::thread( &idFluidServiceLocal::Run, this );
}

idFluidServiceLocal::~idFluidServiceLocal( void ) {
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
			while ( !busy && !quit ) {
				wake.wait( l );
			}
			if ( quit ) {
				return;
			}
		}
		if ( newWorld ) {
			// a big level has a few hundred thousand triangles; sorting them in here keeps it out of the load time
			std::shared_ptr<fluid::TriMesh> mesh( new fluid::TriMesh );
			mesh->Build( newWorld->points, newWorld->indexes, newWorld->flags, 16.0f );
			sim.SetWorld( mesh );
			newWorld.reset();
		}
		sim.Step( seconds, emits, colliders, viewOrigin, stains, meshes );
		MakeDrawVerts();
		{
			std::lock_guard<std::mutex> l( lock );
			busy = false;
		}
		idle.notify_all();
	}
}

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
			v.xyz.Set( f.pos.x * FLUID_SCALE, f.pos.y * FLUID_SCALE, f.pos.z * FLUID_SCALE );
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

void idFluidServiceLocal::Wait( void ) {
	std::unique_lock<std::mutex> l( lock );
	while ( busy ) {
		idle.wait( l );
	}
}

void idFluidServiceLocal::Reset( void ) {
	Wait();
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
	}
	memset( &lastStats, 0, sizeof( lastStats ) );
}

void idFluidServiceLocal::SetWorld( const float *points, int numPoints, const int *indexes, const unsigned char *triangleFlags, int numTriangles ) {
	Wait();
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

bool idFluidServiceLocal::Collect( const fluidSurface_t **surfaces, int *numSurfaces, const fluidStain_t **stainList, int *numStains ) {
	*numSurfaces = *numStains = 0;
	{
		std::lock_guard<std::mutex> l( lock );
		if ( busy ) {
			return false;
		}
	}
	collected = true;
	outSurfaces.clear();
	outStains.clear();
	for ( size_t i = 0; i < meshes.size(); i++ ) {
		fluid::Mesh &m = meshes[i];
		while ( (int)models.size() <= m.slot ) {
			// Kept by the model manager under a name, so a demo that recorded the entity finds an (empty) model
			// on playback instead of drawing a default box.
			idRenderModelFluid *model = new idRenderModelFluid;
			model->InitEmpty( va( "_fluid%i", (int)models.size() ) );
			model->SetLevelLoadReferenced( true );
			renderModelManager->AddModel( model );
			models.push_back( model );
		}
		idRenderModelFluid *model = models[m.slot];
		model->verts.swap( drawVerts[i] );
		model->indexes.swap( m.indexes );
		model->material = material;
		model->meshBounds.Clear();
		fluidSurface_t s;
		memset( &s, 0, sizeof( s ) );
		s.index = m.slot;
		s.generation = ++generation & 0xffff;
		if ( !model->indexes.empty() ) {
			model->meshBounds[0] = idVec3( m.mins.x, m.mins.y, m.mins.z ) * FLUID_SCALE;
			model->meshBounds[1] = idVec3( m.maxs.x, m.maxs.y, m.maxs.z ) * FLUID_SCALE;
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
	for ( size_t i = 0; i < stains.size(); i++ ) {
		fluidStain_t s;
		FromFluid( stains[i].pos * FLUID_SCALE, s.pos );
		FromFluid( stains[i].normal, s.normal );
		FromFluid( stains[i].velocity * FLUID_SCALE, s.velocity );
		s.size = stains[i].size * FLUID_SCALE;
		s.collider = stains[i].collider;
		outStains.push_back( s );
	}
	meshes.clear();
	stains.clear();
	const fluid::Stats &st = sim.GetStats();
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
	if ( numEmits == 0 && lastStats.particles == 0 && lastStats.surfaces == 0 ) {
		lastColliders.clear();
		return false;
	}
	collected = false;
	material = s.material;
	seconds = sec;
	viewOrigin = ToFluidScaled( view );
	sim.settings.gravity = ToFluidScaled( s.gravity );
	sim.settings.maxParticles = idMath::ClampInt( 256, 65536, s.maxParticles );
	sim.settings.maxSurfaces = idMath::ClampInt( 1, 1024, s.maxSurfaces );
	sim.settings.maxMsec = s.maxMsec;
	sim.settings.drySeconds = s.drySeconds;
	sim.settings.cellSize = idMath::ClampFloat( 0.5f, 2.0f, s.cellSize );
	sim.settings.viewDistance = s.viewDistance / FLUID_SCALE;

	emits.resize( numEmits );
	for ( int i = 0; i < numEmits; i++ ) {
		emits[i].origin = ToFluidScaled( emitList[i].origin );
		emits[i].dir = ToFluid( emitList[i].dir );
		emits[i].baseVelocity = ToFluidScaled( emitList[i].baseVelocity );
		emits[i].radius = emitList[i].radius / FLUID_SCALE;
		emits[i].spread = emitList[i].spread;
		emits[i].speed = emitList[i].speed / FLUID_SCALE;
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
		fluidService = new idFluidServiceLocal;
	}
	return fluidService;
}

void Fluid_ShutdownService( void ) {
	delete fluidService;
	fluidService = NULL;
}
// End of Code Modification - Blood Fluid
