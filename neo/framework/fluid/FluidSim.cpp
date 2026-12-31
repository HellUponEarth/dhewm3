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

	The blood simulation, see FluidSim.h: particles that keep their distance, held at walls and bodies, and a mesh around them.

	A step:					idFluidSim::SubStep: BuildGrid, BuildNeighbours, then Collide
	On the graphics card:	the Gpu functions pack the same step for Vulkan/vk_fluid.cpp
	The mesh:				BuildSurfaces, MeshBrick
	Stains:					MakeStains

===============================================================================
*/

#include "FluidSim.h"
#include "FluidGpu.h"

#include <math.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>

#if defined( __SSE2__ ) || defined( _M_X64 ) || ( defined( _M_IX86_FP ) && _M_IX86_FP >= 2 )
#include <emmintrin.h>
#define FLUID_SSE2 1
#endif

namespace fluid {

// ---- constants of the liquid ----
static const float H				= 2.6f;		// smoothing length: how far particles feel each other
static const float RADIUS			= 0.6f;		// distance a particle keeps from surfaces
static const float CONTACT_RANGE	= RADIUS * 1.3f;
static const float REST_DENSITY	= 3.0f;		// sum of (1-r/h)^2 at a spacing of about h/2
static const float STIFFNESS		= 0.010f * H;	// per 1/120 s sub step
static const float STIFFNESS_NEAR	= 0.045f * H;
static const float MAX_TENSION		= -0.45f;	// limits how hard thin blood contracts (of REST_DENSITY)
static const float LYING_TENSION	= -0.12f;	// blood that wets a surface spreads instead of standing up like jelly
static const float MAX_SHIFT		= 0.2f * H;	// a sub step's pressure never moves a particle further
static const float VISCOSITY		= 0.15f;
static const float MAX_SPEED		= 1200.0f;
static const float MAX_AGE_AIR		= 12.0f;	// flying this long means it left the level
static const float SUB_STEP		= 1.0f / 120.0f;
static const int   MAX_SUB_STEPS	= 4;
static const int   MAX_NEIGHBOURS	= 40;
static const float FLOOR_DRAG		= 3.0f;		// per second: blood is viscous and sticks to what it runs over
static const float WALL_DRAG		= 22.0f;	// gravity / this = speed of a run down a wall
static const float SLEEP_SPEED		= 2.0f;
static const float SLEEP_TIME		= 0.35f;
static const float DRY_TIME		= 2.5f;		// from wet to gone once it starts to dry
static const float RECYCLE_TIME	= 0.6f;		// the same when its place is needed for fresh blood
static const float DRY_TICK		= 0.2f;		// drying changes the mesh at this rate, not every frame

static const float BLOB_RADIUS		= 2.2f;		// reach of a particle in the surface field
static const float BLOB_ISO		= 0.55f;
static const float BLOB_FLATTEN	= 1.5f;		// lying blood is this much flatter than a ball
static const int   BRICK			= 8;		// cells per side
static const int   REGION			= 10;		// bricks per side

static const float MAX_FRESH_VERTS	= 120000.0f;	// per step, see the end of Step()
static const float MIN_LIMIT_SCALE	= 0.25f;	// a slow machine still gets this share of the particles

static const float STAIN_FINE		= 6.0f;
static const float STAIN_COARSE	= 14.0f;
static const float STAIN_SECONDS	= 300.0f;	// then the same place may get a fresh stain

static inline float Dot( const vec3_t &a, const vec3_t &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/*
====================
Cross
====================
*/
static inline vec3_t Cross( const vec3_t &a, const vec3_t &b ) {
	return vec3_t( a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x );
}
static inline float Length( const vec3_t &a ) { return sqrtf( Dot( a, a ) ); }

/*
====================
Normal
====================
*/
static inline vec3_t Normal( const vec3_t &a ) {
	const float l = Length( a );
	return l > 1e-12f ? a * ( 1.0f / l ) : vec3_t( 0.0f, 0.0f, 1.0f );
}
static inline float ClampF( float v, float lo, float hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }
static inline vec3_t MinV( const vec3_t &a, const vec3_t &b ) { return vec3_t( std::min( a.x, b.x ), std::min( a.y, b.y ), std::min( a.z, b.z ) ); }
static inline vec3_t MaxV( const vec3_t &a, const vec3_t &b ) { return vec3_t( std::max( a.x, b.x ), std::max( a.y, b.y ), std::max( a.z, b.z ) ); }
static inline int FloorI( float v ) { return (int)floorf( v ); }

/*
====================
PackCell

	21 bits per axis: exact for every cell a Doom 3 map (+-65536 units) can have
====================
*/
static inline uint64_t PackCell( int x, int y, int z ) {
	return ( (uint64_t)( (uint32_t)( x + ( 1 << 20 ) ) & 0x1fffff ) << 42 ) |
		( (uint64_t)( (uint32_t)( y + ( 1 << 20 ) ) & 0x1fffff ) << 21 ) |
		(uint64_t)( (uint32_t)( z + ( 1 << 20 ) ) & 0x1fffff );
}

/*
====================
UnpackCell
====================
*/
static inline void UnpackCell( uint64_t k, int &x, int &y, int &z ) {
	x = (int)( ( k >> 42 ) & 0x1fffff ) - ( 1 << 20 );
	y = (int)( ( k >> 21 ) & 0x1fffff ) - ( 1 << 20 );
	z = (int)( k & 0x1fffff ) - ( 1 << 20 );
}

/*
====================
Mix
====================
*/
static inline uint64_t Mix( uint64_t k ) {
	k ^= k >> 33; k *= 0xff51afd7ed558ccdULL;
	k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL;
	k ^= k >> 33;
	return k;
}

/*
====================
Pressure
====================
*/
static inline float Pressure( float density, bool contact ) {
	return STIFFNESS * std::max( density - REST_DENSITY, ( contact ? LYING_TENSION : MAX_TENSION ) * REST_DENSITY );
}

/*
====================
HashFloat
====================
*/
static inline float HashFloat( uint32_t &s ) {
	s = s * 1664525u + 1013904223u;
	return (float)( s >> 8 ) * ( 1.0f / 16777216.0f );
}

/*
===============================================================================

	idThreadPool

	Its own small pool because the engine's job system runs jobs inline on the main thread by default (com_jobs 0),
	and the fluid must never cost the main thread time.

===============================================================================
*/

class idThreadPool {
public:
	explicit					idThreadPool( int threads ) : generation( 0 ), quit( false ), busy( 0 ), total( 0 ), grain( 1 ), next( 0 ), func( NULL ) {
		for ( int i = 1; i < threads; i++ ) {
			workers.push_back( std::thread( &idThreadPool::Run, this, i ) );
		}
	}
								~idThreadPool() {
		{
			std::lock_guard<std::mutex> l( lock );
			quit = true;
		}
		wake.notify_all();
		for ( size_t i = 0; i < workers.size(); i++ ) {
			workers[i].join();
		}
	}
	int							NumThreads() const { return (int)workers.size() + 1; }

	// f( first, end, thread ) for pieces of [0, count); returns when all are done
	void						For( int count, int piece, const std::function<void( int, int, int )> &f ) {
		if ( count <= 0 ) {
			return;
		}
		if ( workers.empty() || count <= piece ) {
			f( 0, count, 0 );
			return;
		}
		{
			std::lock_guard<std::mutex> l( lock );
			func = &f;
			total = count;
			grain = piece;
			next.store( 0 );
			busy = (int)workers.size();
			generation++;
		}
		wake.notify_all();
		Work( 0 );
		std::unique_lock<std::mutex> l( lock );
		while ( busy > 0 ) {
			done.wait( l );
		}
		func = NULL;
	}

private:
	std::vector<std::thread>	workers;
	std::mutex					lock;
	std::condition_variable		wake, done;
	unsigned					generation;
	bool						quit;
	int							busy, total, grain;
	std::atomic<int>			next;
	const std::function<void( int, int, int )> *	func;

	void						Work( int thread ) {
		for ( ;; ) {
			const int first = next.fetch_add( grain );
			if ( first >= total ) {
				return;
			}
			( *func )( first, std::min( first + grain, total ), thread );
		}
	}
	void						Run( int thread ) {
		unsigned seen = 0;
		for ( ;; ) {
			{
				std::unique_lock<std::mutex> l( lock );
				while ( !quit && generation == seen ) {
					wake.wait( l );
				}
				if ( quit ) {
					return;
				}
				seen = generation;
			}
			Work( thread );
			{
				std::lock_guard<std::mutex> l( lock );
				busy--;
			}
			done.notify_one();
		}
	}
};

// ---- triangles ----

/*
====================
ClosestOnTri

	"from Real-Time Collision Detection by Christer Ericson, published by Morgan Kaufmann Publishers, (c) 2005 Elsevier Inc", section 5.1.5
====================
*/
static vec3_t ClosestOnTri( const vec3_t &p, const vec3_t &a, const vec3_t &b, const vec3_t &c ) {
	const vec3_t ab = b - a, ac = c - a, ap = p - a;
	const float d1 = Dot( ab, ap ), d2 = Dot( ac, ap );
	if ( d1 <= 0.0f && d2 <= 0.0f ) {
		return a;
	}
	const vec3_t bp = p - b;
	const float d3 = Dot( ab, bp ), d4 = Dot( ac, bp );
	if ( d3 >= 0.0f && d4 <= d3 ) {
		return b;
	}
	const float vc = d1 * d4 - d3 * d2;
	if ( vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f ) {
		return a + ab * ( d1 / ( d1 - d3 ) );
	}
	const vec3_t cp = p - c;
	const float d5 = Dot( ab, cp ), d6 = Dot( ac, cp );
	if ( d6 >= 0.0f && d5 <= d6 ) {
		return c;
	}
	const float vb = d5 * d2 - d1 * d6;
	if ( vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f ) {
		return a + ac * ( d2 / ( d2 - d6 ) );
	}
	const float va = d3 * d6 - d5 * d4;
	if ( va <= 0.0f && ( d4 - d3 ) >= 0.0f && ( d5 - d6 ) >= 0.0f ) {
		return b + ( c - b ) * ( ( d4 - d3 ) / ( ( d4 - d3 ) + ( d5 - d6 ) ) );
	}
	const float s = 1.0f / ( va + vb + vc );
	return a + ab * ( vb * s ) + ac * ( vc * s );
}

/*
====================
PlaneTouchesCell

	Does the triangle's plane pass through the cell? Together with the triangle's bounds this keeps big sloped
	triangles out of most of the cells their bounding box covers.
====================
*/
static bool PlaneTouchesCell( const idTriMesh::meshTri_t &t, const vec3_t &mid, float half ) {
	const float r = half * ( fabsf( t.n.x ) + fabsf( t.n.y ) + fabsf( t.n.z ) );
	return fabsf( Dot( t.n, mid ) - t.d ) <= r;
}

/*
====================
EdgesTouchCell

	Separating axes of the triangle's edges with the box axes (Akenine-Moller): without them a long thin
	diagonal floor triangle would fill every cell of its rectangle
====================
*/
static bool EdgesTouchCell( const idTriMesh::meshTri_t &t, const vec3_t &mid, float half ) {
	const vec3_t v[3] = { t.a - mid, t.b - mid, t.c - mid };
	for ( int i = 0; i < 3; i++ ) {
		const vec3_t e = v[( i + 1 ) % 3] - v[i];
		const vec3_t axes[3] = { vec3_t( 0.0f, -e.z, e.y ), vec3_t( e.z, 0.0f, -e.x ), vec3_t( -e.y, e.x, 0.0f ) };
		for ( int k = 0; k < 3; k++ ) {
			const float a = Dot( axes[k], v[0] ), b = Dot( axes[k], v[1] ), c = Dot( axes[k], v[2] );
			const float r = half * ( fabsf( axes[k].x ) + fabsf( axes[k].y ) + fabsf( axes[k].z ) );
			if ( std::min( a, std::min( b, c ) ) > r || std::max( a, std::max( b, c ) ) < -r ) {
				return false;
			}
		}
	}
	return true;
}

/*
====================
idTriMesh::Build
====================
*/
void idTriMesh::Build( const std::vector<vec3_t> &points, const std::vector<int> &indexes, const std::vector<uint8_t> &flags, float cell ) {
	tris.clear();
	refs.clear();
	table.clear();
	mask = 0;
	invCell = 1.0f / cell;
	mins = vec3_t( 1e30f, 1e30f, 1e30f );
	maxs = vec3_t( -1e30f, -1e30f, -1e30f );
	std::vector<std::pair<uint64_t, int> > pairs;
	for ( size_t i = 0; i + 2 < indexes.size(); i += 3 ) {
		meshTri_t t;
		t.a = points[indexes[i]];
		t.b = points[indexes[i + 1]];
		t.c = points[indexes[i + 2]];
		const vec3_t n = Cross( t.c - t.a, t.b - t.a );		// clockwise is the front
		const float l = Length( n );
		if ( !( l > 1e-4f ) ) {
			continue;		// degenerate
		}
		t.n = n * ( 1.0f / l );
		t.d = Dot( t.n, t.a );
		t.flags = i / 3 < flags.size() ? flags[i / 3] : 0;
		const int index = (int)tris.size();
		tris.push_back( t );
		const vec3_t lo = MinV( t.a, MinV( t.b, t.c ) ), hi = MaxV( t.a, MaxV( t.b, t.c ) );
		mins = MinV( mins, lo );
		maxs = MaxV( maxs, hi );
		const float half = 0.5f * cell + 0.05f;
		for ( int x = FloorI( lo.x * invCell ); x <= FloorI( hi.x * invCell ); x++ ) {
			for ( int y = FloorI( lo.y * invCell ); y <= FloorI( hi.y * invCell ); y++ ) {
				for ( int z = FloorI( lo.z * invCell ); z <= FloorI( hi.z * invCell ); z++ ) {
					const vec3_t mid( ( x + 0.5f ) * cell, ( y + 0.5f ) * cell, ( z + 0.5f ) * cell );
					if ( PlaneTouchesCell( t, mid, half ) && EdgesTouchCell( t, mid, half ) ) {
						pairs.push_back( std::make_pair( PackCell( x, y, z ), index ) );
					}
				}
			}
		}
	}
	if ( pairs.empty() ) {
		return;
	}
	std::sort( pairs.begin(), pairs.end() );
	int cells = 1;
	for ( size_t i = 1; i < pairs.size(); i++ ) {
		cells += pairs[i].first != pairs[i - 1].first;
	}
	uint32_t size = 16;
	while ( size < (uint32_t)cells * 2 ) {
		size *= 2;
	}
	const meshCell_t none = { 0, 0, 0 };
	table.assign( size, none );
	mask = size - 1;
	refs.resize( pairs.size() );
	for ( size_t i = 0; i < pairs.size(); ) {
		size_t e = i;
		while ( e < pairs.size() && pairs[e].first == pairs[i].first ) {
			refs[e] = pairs[e].second;
			e++;
		}
		uint32_t h = (uint32_t)Mix( pairs[i].first ) & mask;
		while ( table[h].count ) {
			h = ( h + 1 ) & mask;
		}
		table[h].key = pairs[i].first;
		table[h].first = (int)i;
		table[h].count = (int)( e - i );
		i = e;
	}
}

/*
====================
idTriMesh::Find
====================
*/
const idTriMesh::meshCell_t *idTriMesh::Find( uint64_t key ) const {
	uint32_t h = (uint32_t)Mix( key ) & mask;
	while ( table[h].count ) {
		if ( table[h].key == key ) {
			return &table[h];
		}
		h = ( h + 1 ) & mask;
	}
	return NULL;
}

/*
====================
idTriMesh::Gather

	Triangles a particle moving from p0 to p1 could touch from their front
====================
*/
int idTriMesh::Gather( const vec3_t &p0, const vec3_t &p1, float radius, int *list, int maxList ) const {
	if ( table.empty() ) {
		return 0;
	}
	const vec3_t r( radius, radius, radius );
	const vec3_t lo = MinV( p0, p1 ) - r, hi = MaxV( p0, p1 ) + r;
	int num = 0;
	const int x1 = FloorI( hi.x * invCell ), y1 = FloorI( hi.y * invCell ), z1 = FloorI( hi.z * invCell );
	const int x0 = FloorI( lo.x * invCell ), y0 = FloorI( lo.y * invCell ), z0 = FloorI( lo.z * invCell );
	const bool several = x0 != x1 || y0 != y1 || z0 != z1;
	for ( int x = x0; x <= x1; x++ ) {
		for ( int y = y0; y <= y1; y++ ) {
			for ( int z = z0; z <= z1; z++ ) {
				const meshCell_t *c = Find( PackCell( x, y, z ) );
				if ( !c ) {
					continue;
				}
				for ( int i = 0; i < c->count; i++ ) {
					const int index = refs[c->first + i];
					const meshTri_t &t = tris[index];
					const float d0 = Dot( t.n, p0 ) - t.d, d1 = Dot( t.n, p1 ) - t.d;
					if ( std::min( d0, d1 ) > radius || std::max( d0, d1 ) < -radius ) {
						continue;
					}
					bool known = false;
					for ( int k = 0; several && k < num && !known; k++ ) {
						known = list[k] == index;
					}
					if ( !known ) {
						list[num++] = index;
						if ( num == maxList ) {
							return num;
						}
					}
				}
			}
		}
	}
	return num;
}

// ---- simulation ----

/*
====================
idFluidSim::idFluidSim
====================
*/
idFluidSim::idFluidSim( int threads ) : pool( new idThreadPool( std::max( 1, threads ) ) ), cols( NULL ), limitScale( 1.0f ), incomingRate( 0.0f ), freshVerts( 0.0f ), cellSizeUsed( 0.0f ), elsewhere( 0 ), rng( 12345 ), clock( 0.0f ), numBricks( 0 ), numSlots( 0 ), meshCell( 0.0f ) {
	memset( &stats, 0, sizeof( stats ) );
	threadTouches.resize( pool->NumThreads() );
}

/*
====================
idFluidSim::~idFluidSim
====================
*/
idFluidSim::~idFluidSim() {
}

/*
====================
idFluidSim::Random
====================
*/
float idFluidSim::Random() {
	return HashFloat( rng );
}

/*
====================
idFluidSim::Reset
====================
*/
void idFluidSim::Reset() {
	parts.clear();
	stainFine.clear();
	stainCoarse.clear();
	regions.clear();
	numBricks = 0;
	oldBrickTable.clear();
	brickTable.clear();
	freeSlots.clear();
	numSlots = 0;
	elsewhere = 0;
	limitScale = 1.0f;
	incomingRate = freshVerts = 0.0f;
	gone.clear();
	clock = 0.0f;
	memset( &stats, 0, sizeof( stats ) );
}

/*
====================
idFluidSim::SetWorld
====================
*/
void idFluidSim::SetWorld( std::shared_ptr<const idTriMesh> w ) {
	world = w;
}

/*
====================
idFluidSim::Spawn
====================
*/
void idFluidSim::Spawn( const std::vector<emit_t> &emits, float dt ) {
	const int limit = std::max( 64, (int)( settings.maxParticles * limitScale ) );
	stats.limit = limit;
	for ( size_t e = 0; e < emits.size(); e++ ) {
		const emit_t &em = emits[e];
		// Resting blood makes room in time (Recycle), so this only matters while nearly all blood is in motion.
		// Then thin out instead of cutting off: every wound still bleeds a little.
		const float room = ( limit - (float)( elsewhere + parts.size() ) ) / ( 0.12f * limit );
		const float want = em.count * ClampF( room, 0.0f, 1.0f );
		int count = (int)want + ( Random() < want - (int)want ? 1 : 0 );
		count = std::min( count, limit - elsewhere - (int)parts.size() );
		const vec3_t dir = Normal( em.dir );
		const vec3_t side = Normal( fabsf( dir.z ) < 0.9f ? Cross( dir, vec3_t( 0.0f, 0.0f, 1.0f ) ) : Cross( dir, vec3_t( 1.0f, 0.0f, 0.0f ) ) );
		const vec3_t up = Cross( side, dir );
		for ( int i = 0; i < count; i++ ) {
			particle_t p;
			const float a = Random() * 6.2831853f;
			const float r = sqrtf( Random() ) * em.radius;
			// spread: angle to dir up to 90 degrees, denser in the middle
			const float angle = em.spread * 1.5708f * sqrtf( Random() );
			const float b = Random() * 6.2831853f;
			const vec3_t d = dir * cosf( angle ) + ( side * cosf( b ) + up * sinf( b ) ) * sinf( angle );
			// a jet keeps together because all of it is equally fast; sprays are uneven
			const float vary = 0.45f * ClampF( em.spread * 4.0f, 0.0f, 1.0f );
			p.v = em.baseVelocity + d * ( em.speed * ( 1.0f - vary * 0.9f + vary * 1.1f * Random() ) );
			p.p = em.origin + ( side * cosf( a ) + up * sinf( a ) ) * r + p.v * ( dt * Random() );
			// The opening may be wider than the room it is in, and the head start may cross a wall: begin where
			// a straight line from the wound still is in front of everything.
			p.old = em.origin;
			p.n = vec3_t( 0.0f, 0.0f, 1.0f );
			p.age = p.rest = 0.0f;
			p.dry = 1.0f;
			p.density = REST_DENSITY;
			p.collider = -2;
			p.stainKey = 0;
			p.seed = (uint32_t)( rng ^ 0x9e3779b9u );
			p.hang = 0.3f + 5.7f * Random() * Random();
			p.run = ( 50.0f + 110.0f * Random() ) * settings.fineness;
			p.contact = p.asleep = p.dead = p.lone = p.recycled = false;
			p.active = true;
			if ( world ) {
				vec3_t n;
				bool kill = false;
				CollideMesh( *world, em.origin, p.p, n, kill );
			}
			p.old = p.shownPos = p.p;
			p.shownShape = p.v;
			p.shownContact = false;
			parts.push_back( p );
		}
	}
}

/*
====================
idFluidSim::BuildGrid
====================
*/
void idFluidSim::BuildGrid() {
	const int n = (int)parts.size();
	uint32_t size = 1024;
	while ( size < (uint32_t)n * 2 ) {
		size *= 2;
	}
	const uint32_t bmask = size - 1;
	cellKey.resize( n );
	bucket.resize( n );
	order.resize( n );
	bucketStart.assign( size + 1, 0 );
	const float inv = 1.0f / H;
	for ( int i = 0; i < n; i++ ) {
		const vec3_t &p = parts[i].p;
		cellKey[i] = PackCell( FloorI( p.x * inv ), FloorI( p.y * inv ), FloorI( p.z * inv ) );
		bucket[i] = (uint32_t)Mix( cellKey[i] ) & bmask;
		bucketStart[bucket[i] + 1]++;
	}
	for ( uint32_t b = 0; b < size; b++ ) {
		bucketStart[b + 1] += bucketStart[b];
	}
	// fill from the end so that bucketStart ends up at the first entry again
	for ( int i = n - 1; i >= 0; i-- ) {
		order[--bucketStart[bucket[i] + 1]] = i;
	}
	// after the loop bucketStart[b + 1] is the start of b; bucketStart[size + 1] would be n
	bucketStart.push_back( n );
}

/*
====================
idFluidSim::BuildNeighbours
====================
*/
void idFluidSim::BuildNeighbours() {
	const int n = (int)parts.size();
	const uint32_t bmask = (uint32_t)bucketStart.size() - 3;		// size - 1, see BuildGrid
	neighbours.resize( (size_t)n * MAX_NEIGHBOURS );
	numNeighbours.assign( n, 0 );

	// Resting blood is most of the blood after a fight. A sleeping particle only takes part when something
	// moves next to it or was there and dried up, so mark the cells around everything that does.
	std::vector<uint8_t> &marks = activeMarks;
	marks.assign( bmask + 1, 0 );
	const int numGone = (int)gone.size();
	for ( int i = 0; i < n + numGone; i++ ) {
		if ( i < n && parts[i].asleep ) {
			continue;
		}
		int cx, cy, cz;
		UnpackCell( i < n ? cellKey[i] : gone[i - n], cx, cy, cz );
		for ( int k = 0; k < 27; k++ ) {
			marks[(uint32_t)Mix( PackCell( cx + k % 3 - 1, cy + ( k / 3 ) % 3 - 1, cz + k / 9 - 1 ) ) & bmask] = 1;
		}
	}
	// Positions in cell order: the search below reads them in a row instead of jumping between particles.
	// One array per axis, with room behind the end, so that four can be tested at a time.
	gridX.resize( n + 4 );
	gridY.resize( n + 4 );
	gridZ.resize( n + 4 );
	for ( int o = 0; o < n; o++ ) {
		const vec3_t &p = parts[order[o]].p;
		gridX[o] = p.x;
		gridY[o] = p.y;
		gridZ[o] = p.z;
	}
	pool->For( n, 256, [&]( int first, int end, int ) {
		uint64_t lastKey = ~(uint64_t)0;
		int ranges[27][2], numRanges = 0;
		for ( int at = first; at < end; at++ ) {
			const int i = order[at];
			particle_t &p = parts[i];
			p.active = !p.asleep || marks[bucket[i]] != 0;
			if ( !p.active ) {
				continue;
			}
			if ( cellKey[i] != lastKey ) {
				lastKey = cellKey[i];
				numRanges = 0;
				int cx, cy, cz;
				UnpackCell( lastKey, cx, cy, cz );
				for ( int k = 0; k < 27; k++ ) {
					const uint64_t key = PackCell( cx + k % 3 - 1, cy + ( k / 3 ) % 3 - 1, cz + k / 9 - 1 );
					const uint32_t b = (uint32_t)Mix( key ) & bmask;
					// Two cells can share a bucket; its particles must not count twice.
					bool known = bucketStart[b + 1] == bucketStart[b + 2];
					for ( int r = 0; r < numRanges && !known; r++ ) {
						known = ranges[r][0] == bucketStart[b + 1];
					}
					if ( !known ) {
						ranges[numRanges][0] = bucketStart[b + 1];
						ranges[numRanges][1] = bucketStart[b + 2];
						numRanges++;
					}
				}
			}
			int *list = &neighbours[(size_t)i * MAX_NEIGHBOURS];
			int num = 0;
			float density = 0.0f;
			for ( int r = 0; r < numRanges && num < MAX_NEIGHBOURS; r++ ) {
				int o = ranges[r][0];
				const int stop = ranges[r][1];
#ifdef FLUID_SSE2
				for ( ; o < stop && num < MAX_NEIGHBOURS; o += 4 ) {
					const __m128 dx = _mm_sub_ps( _mm_loadu_ps( &gridX[o] ), _mm_set1_ps( p.p.x ) );
					const __m128 dy = _mm_sub_ps( _mm_loadu_ps( &gridY[o] ), _mm_set1_ps( p.p.y ) );
					const __m128 dz = _mm_sub_ps( _mm_loadu_ps( &gridZ[o] ), _mm_set1_ps( p.p.z ) );
					const __m128 d2 = _mm_add_ps( _mm_add_ps( _mm_mul_ps( dx, dx ), _mm_mul_ps( dy, dy ) ), _mm_mul_ps( dz, dz ) );
					int near4 = _mm_movemask_ps( _mm_cmplt_ps( d2, _mm_set1_ps( H * H ) ) );
					if ( stop - o < 4 ) {
						near4 &= ( 1 << ( stop - o ) ) - 1;		// the rest belongs to other cells
					}
					if ( near4 == 0 ) {
						continue;
					}
					float r2[4];
					_mm_storeu_ps( r2, d2 );
					for ( int k = 0; k < 4; k++ ) {
						if ( ( near4 >> k & 1 ) && o + k != at && num < MAX_NEIGHBOURS ) {
							const float q = 1.0f - sqrtf( r2[k] ) * ( 1.0f / H );
							density += q * q;
							list[num++] = order[o + k];
						}
					}
				}
#endif
				for ( ; o < stop && num < MAX_NEIGHBOURS; o++ ) {
					const vec3_t d = vec3_t( gridX[o], gridY[o], gridZ[o] ) - p.p;
					const float r2 = Dot( d, d );
					if ( r2 < H * H && o != at ) {
						const float q = 1.0f - sqrtf( r2 ) * ( 1.0f / H );
						density += q * q;
						list[num++] = order[o];
					}
				}
			}
			numNeighbours[i] = num;
			p.lone = num == 0;
			p.density = density;
		}
	} );
}

/*
====================
idFluidSim::SubStep
====================
*/
void idFluidSim::SubStep( float dt ) {
	const int n = (int)parts.size();
	if ( n == 0 ) {
		return;
	}
	const float dtScale = ( dt / SUB_STEP ) * ( dt / SUB_STEP );
	const float invDt = 1.0f / dt;

	for ( int i = 0; i < n; i++ ) {
		particle_t &p = parts[i];
		p.old = p.p;
		if ( !p.asleep ) {
			p.v += settings.gravity * dt;
			const float s2 = Dot( p.v, p.v );
			if ( s2 > MAX_SPEED * MAX_SPEED ) {
				p.v *= MAX_SPEED / sqrtf( s2 );
			}
			p.p += p.v * dt;
		}
	}
	BuildGrid();
	BuildNeighbours();

	shift.resize( n );
	pool->For( n, 256, [&]( int first, int end, int ) {
		for ( int i = first; i < end; i++ ) {
			const particle_t &p = parts[i];
			shift[i] = vec3_t();
			if ( !p.active ) {
				continue;
			}
			const int *list = &neighbours[(size_t)i * MAX_NEIGHBOURS];
			const float pi = Pressure( p.density, p.contact );
			vec3_t push, visc;
			float weight = 0.0f;
			for ( int k = 0; k < numNeighbours[i]; k++ ) {
				const particle_t &o = parts[list[k]];
				vec3_t d = o.p - p.p;
				float r = Length( d );
				const float q = 1.0f - r * ( 1.0f / H );
				if ( r < 1e-4f ) {
					// exactly on top of each other: part them along a direction both agree on
					d = i < list[k] ? vec3_t( 0.0f, 0.0f, 1.0f ) : vec3_t( 0.0f, 0.0f, -1.0f );
					r = 1.0f;
				}
				const float pj = Pressure( o.density, o.contact );
				// Force of a pair is the same for both, so momentum is kept although all particles are
				// moved at once (which is what allows threads).
				const float f = ( 0.5f * ( pi + pj ) * q + STIFFNESS_NEAR * q * q * q ) * dtScale;
				push -= d * ( f / r );
				visc += ( o.v - p.v ) * q;
				weight += q;
			}
			if ( weight > 0.0f ) {
				push += visc * ( VISCOSITY * dt / std::max( weight, 1.0f ) );
			}
			const float l2 = Dot( push, push );
			if ( l2 > MAX_SHIFT * MAX_SHIFT ) {
				push *= MAX_SHIFT / sqrtf( l2 );
			}
			shift[i] = push;
		}
	} );

	for ( size_t t = 0; t < threadTouches.size(); t++ ) {
		threadTouches[t].clear();
	}
	pool->For( n, 128, [&]( int first, int end, int thread ) {
		for ( int i = first; i < end; i++ ) {
			particle_t &p = parts[i];
			if ( !p.active && p.asleep && colMask.empty() ) {
				continue;
			}
			if ( p.asleep ) {
				// pushed by fresh blood, robbed of its support, or something moved into or away from it
				bool wake = Dot( shift[i], shift[i] ) > ( 0.05f * H ) * ( 0.05f * H ) || ( !p.contact && p.active && p.density < 0.5f );
				uint64_t m = wake ? 0 : ColliderMask( p.p );
				for ( int c = 0; m && !wake; c++, m >>= 1 ) {
					if ( m & 1 ) {
						const collider_t &k = ( *cols )[c];
						wake = k.moved && p.p.x > k.mins.x && p.p.y > k.mins.y && p.p.z > k.mins.z &&
							p.p.x < k.maxs.x && p.p.y < k.maxs.y && p.p.z < k.maxs.z;
					}
				}
				if ( !wake || p.dry < 1.0f || p.recycled ) {
					continue;
				}
				p.asleep = false;
				p.rest = 0.0f;
				continue;		// moves from the next sub step on
			}
			p.p += shift[i];
			contact_t c;
			const bool hit = Collide( p, c );
			p.v = ( p.p - p.old ) * invDt;
			Finish( p, c, hit, dt, threadTouches[thread] );
		}
	} );
}

/*
====================
idFluidSim::CollideMesh

	Moves to so that the way from -> to stays in front of the mesh, at least RADIUS away from it
====================
*/
bool idFluidSim::CollideMesh( const idTriMesh &mesh, const vec3_t &from, vec3_t &to, vec3_t &n, bool &kill ) const {
	enum { MAX_LIST = 96 };
	int list[MAX_LIST];
	const int num = mesh.Gather( from, to, CONTACT_RANGE, list, MAX_LIST );
	if ( num == 0 ) {
		return false;
	}
	bool hit = false;
	vec3_t sum;
	vec3_t start = from, target = to;
	// 1. sweep the middle of the particle, sliding along what it hits, so nothing fast passes through a wall
	for ( int pass = 0; pass < 3; pass++ ) {
		float best = 1.0f;
		int bestTri = -1;
		for ( int i = 0; i < num; i++ ) {
			const idTriMesh::meshTri_t &t = mesh.tris[list[i]];
			const float d0 = Dot( t.n, start ) - t.d, d1 = Dot( t.n, target ) - t.d;
			if ( d0 < -0.02f || d1 >= 0.0f || d1 >= d0 ) {
				continue;
			}
			const float f = ClampF( d0 / ( d0 - d1 ), 0.0f, 1.0f );
			if ( f >= best ) {
				continue;
			}
			const vec3_t x = start + ( target - start ) * f;
			const vec3_t q = ClosestOnTri( x, t.a, t.b, t.c ) - x;
			if ( Dot( q, q ) > 0.05f * 0.05f ) {
				continue;		// passes the plane beside the triangle; a little overlap closes the seams
			}
			best = f;
			bestTri = list[i];
		}
		if ( bestTri < 0 ) {
			break;
		}
		const idTriMesh::meshTri_t &t = mesh.tris[bestTri];
		if ( t.flags & TRI_KILLS ) {
			kill = true;
			return true;
		}
		hit = true;
		sum += t.n;
		const vec3_t x = start + ( target - start ) * best;
		vec3_t rest = target - x;
		rest -= t.n * Dot( rest, t.n );
		start = x + t.n * ( 0.03f - ( Dot( t.n, x ) - t.d ) );
		target = pass < 2 ? start + rest : start;
	}
	// 2. keep its radius away from everything near
	for ( int pass = 0; pass < 3; pass++ ) {
		bool moved = false;
		for ( int i = 0; i < num; i++ ) {
			const idTriMesh::meshTri_t &t = mesh.tris[list[i]];
			const float d = Dot( t.n, target ) - t.d;
			if ( d < -0.05f || d > CONTACT_RANGE ) {
				continue;
			}
			const vec3_t away = target - ClosestOnTri( target, t.a, t.b, t.c );
			const float l2 = Dot( away, away );
			if ( l2 > CONTACT_RANGE * CONTACT_RANGE ) {
				continue;
			}
			const float l = sqrtf( l2 );
			const vec3_t dir = l > 0.02f && d > 0.0f ? away * ( 1.0f / l ) : t.n;
			if ( t.flags & TRI_KILLS ) {
				kill = true;
				return true;
			}
			if ( pass == 0 ) {
				sum += dir * ( 1.01f - l / CONTACT_RANGE );
				hit = true;
			}
			if ( l < RADIUS - 0.005f ) {
				target += dir * ( RADIUS - l );
				moved = true;
			}
		}
		if ( !moved ) {
			break;
		}
	}
	// 3. in tight corners the pushes can fight each other: never end up behind a surface
	for ( int i = 0; hit && i < num; i++ ) {
		const idTriMesh::meshTri_t &t = mesh.tris[list[i]];
		const float d0 = Dot( t.n, from ) - t.d, d1 = Dot( t.n, target ) - t.d;
		if ( d0 >= 0.0f && d1 < 0.0f ) {
			const vec3_t x = from + ( target - from ) * ( d0 / ( d0 - d1 ) );
			const vec3_t q = ClosestOnTri( x, t.a, t.b, t.c ) - x;
			if ( Dot( q, q ) < 0.05f * 0.05f ) {
				target = from;
				break;
			}
		}
	}
	if ( hit ) {
		to = target;
		n = Normal( sum );
	}
	return hit;
}

/*
====================
ToLocal
====================
*/
static vec3_t ToLocal( const vec3_t &p, const vec3_t &origin, const vec3_t axis[3] ) {
	const vec3_t d = p - origin;
	return vec3_t( Dot( d, axis[0] ), Dot( d, axis[1] ), Dot( d, axis[2] ) );
}

/*
====================
RotateOut
====================
*/
static vec3_t RotateOut( const vec3_t &p, const vec3_t axis[3] ) {
	return axis[0] * p.x + axis[1] * p.y + axis[2] * p.z;
}

/*
====================
idFluidSim::Collide
====================
*/
bool idFluidSim::Collide( particle_t &p, contact_t &c ) const {
	bool hit = false;
	c.collider = -1;
	c.kill = false;
	if ( world ) {
		hit = CollideMesh( *world, p.old, p.p, c.n, c.kill );
		if ( c.kill ) {
			return true;
		}
	}
	uint64_t m = ColliderMask( p.p );
	for ( int i = 0; m; i++, m >>= 1 ) {
		if ( !( m & 1 ) ) {
			continue;
		}
		const collider_t &k = ( *cols )[i];
		if ( p.p.x < k.mins.x || p.p.y < k.mins.y || p.p.z < k.mins.z || p.p.x > k.maxs.x || p.p.y > k.maxs.y || p.p.z > k.maxs.z ) {
			continue;
		}
		// in the collider's own space it stands still: a door that closes pushes, a lift carries
		vec3_t from = ToLocal( p.old, k.prevOrigin, k.prevAxis );
		vec3_t to = ToLocal( p.p, k.origin, k.axis );
		vec3_t n;
		bool h = false;
		if ( k.mesh ) {
			bool kill = false;
			h = CollideMesh( *k.mesh, from, to, n, kill );
		} else {
			const float *e = &k.halfExtents.x;
			float *f = &from.x, *t = &to.x;
			// Blood starts inside the body it runs out of: it only collides once it got out.
			bool inside = true, near0 = true;
			int face = -1;
			float best = 1e30f;
			for ( int a = 0; a < 3; a++ ) {
				inside = inside && fabsf( f[a] ) < e[a] - 0.05f;
				const float depth = e[a] + CONTACT_RANGE - fabsf( t[a] );
				near0 = near0 && depth > 0.0f;
				// Leave through the side it came from; without one, through the nearest.
				const float cost = depth + ( fabsf( f[a] ) >= e[a] - 0.05f ? -1000.0f : 0.0f );
				if ( cost < best ) {
					best = cost;
					face = a;
				}
			}
			if ( near0 && !inside ) {
				const float s = ( fabsf( f[face] ) >= e[face] - 0.05f ? f[face] : t[face] ) < 0.0f ? -1.0f : 1.0f;
				if ( t[face] * s < e[face] + RADIUS ) {
					t[face] = s * ( e[face] + RADIUS );
				}
				( &n.x )[face] = s;
				h = true;
			}
		}
		if ( h ) {
			const vec3_t before = p.p;
			p.p = k.origin + RotateOut( to, k.axis );
			c.n = RotateOut( n, k.axis );
			c.collider = i;
			hit = true;
			if ( world ) {
				// pushed by a door or body: still not through the wall behind it
				vec3_t wn;
				bool kill = false;
				if ( CollideMesh( *world, p.old, p.p, wn, kill ) && Dot( before - p.p, before - p.p ) > 0.0f ) {
					c.kill = kill;
				}
			}
		}
	}
	return hit;
}

/*
====================
idFluidSim::Finish

	Velocity after the move: what the surface does to the blood
====================
*/
void idFluidSim::Finish( particle_t &p, const contact_t &c, bool hit, float dt, std::vector<touchEvent_t> &touches ) {
	p.age += dt;
	if ( c.kill || p.age > 60.0f || ( !p.contact && !hit && p.age > MAX_AGE_AIR ) ) {
		p.dead = true;
		return;
	}
	if ( !hit ) {
		p.contact = false;
		p.collider = -2;
		// blood lying on other blood comes to rest too
		if ( p.density > 0.8f && Dot( p.v, p.v ) < SLEEP_SPEED * SLEEP_SPEED ) {
			p.rest += dt;
			p.asleep = p.rest > SLEEP_TIME * 2.0f;
		} else {
			p.rest = 0.0f;
		}
		return;
	}
	const collider_t *k = c.collider >= 0 ? &( *cols )[c.collider] : NULL;
	const vec3_t g = Normal( settings.gravity );
	vec3_t surface;		// velocity of what it touches
	if ( k && k->moved ) {
		const vec3_t local = ToLocal( p.p, k->origin, k->axis );
		surface = ( p.p - ( k->prevOrigin + RotateOut( local, k->prevAxis ) ) ) * ( 1.0f / dt );
	}
	const vec3_t before = p.v;
	vec3_t v = p.v - surface;
	const float up = -Dot( c.n, g );		// 1 = floor, 0 = wall, -1 = ceiling

	// The push out of the surface is not a bounce, and blood clings: only a real pull lifts it off.
	const float vn = Dot( v, c.n );
	bool letGo = false;
	if ( up < -0.3f ) {
		p.hang -= dt;
		letGo = p.hang <= 0.0f;
	}
	if ( !letGo && vn < 120.0f ) {
		v -= c.n * vn;
	}
	float speed = Length( v );
	float drag = up > 0.7f ? FLOOR_DRAG : WALL_DRAG;
	if ( up < -0.3f ) {
		drag = WALL_DRAG;
		if ( letGo && p.hang > -0.1f ) {
			// a drop falls straight down
			v = g * std::max( 0.0f, Dot( v, g ) );
			speed = Length( v );
		}
	} else if ( up <= 0.7f ) {
		// A run gets thinner on its way because it leaves blood on the wall, until what is left sticks.
		p.run -= speed * dt;
		if ( p.run <= 0.0f ) {
			v = vec3_t();
			speed = 0.0f;
			p.p = p.old + surface * dt;
		}
	}
	// No surface is even: spots that hold blood back make fingers and runs out of round pools and sheets.
	{
		uint32_t seed = (uint32_t)Mix( PackCell( FloorI( p.p.x * 0.17f ), FloorI( p.p.y * 0.17f ), up > 0.7f ? 0 : FloorI( p.p.z * 0.06f ) ) );
		drag *= 0.45f + 1.4f * HashFloat( seed );
	}
	v *= expf( -drag * dt );
	if ( up > 0.7f && speed < 10.0f ) {
		// dry friction: a pool ends in an edge instead of thinning out forever
		v *= std::max( 0.0f, 1.0f - 22.0f * dt / std::max( speed, 0.5f ) );
	}
	p.v = v + surface;
	p.contact = true;
	p.collider = c.collider;
	p.n = c.n;

	// blood on whatever it touches, once per place
	// (in the space of a door or lift, else its motion would make every place new again and again)
	const float inv = 1.0f / STAIN_FINE;
	const vec3_t place = k ? ToLocal( p.p, k->origin, k->axis ) : p.p;
	uint64_t key = Mix( PackCell( FloorI( place.x * inv ), FloorI( place.y * inv ), FloorI( place.z * inv ) ) ) ^ ( (uint64_t)( k ? k->id + 2 : 1 ) << 1 );
	if ( key != p.stainKey ) {
		p.stainKey = key;
		const touchEvent_t t = { p.p - c.n * RADIUS, place, c.n, before - surface, k ? k->id : -1, k && !k->mesh, 1.0f };
		touches.push_back( t );
	}

	const bool still = speed < SLEEP_SPEED && !( k && k->moved ) && !( up < -0.3f );
	p.rest = still ? p.rest + dt : 0.0f;
	p.asleep = p.rest > SLEEP_TIME;
}

/*
====================
idFluidSim::PrepareColliders
====================
*/
void idFluidSim::PrepareColliders( const std::vector<collider_t> &colliders ) {
	cols = &colliders;
	colMask.clear();
	if ( colliders.empty() ) {
		return;
	}
	// which colliders are in a 64 unit cell, as bits in a small hash; a wrong bit only costs a bounds check
	colMask.assign( 1024, 0 );
	const float inv = 1.0f / 64.0f;
	for ( size_t i = 0; i < colliders.size() && i < 64; i++ ) {
		const collider_t &c = colliders[i];
		const int x0 = FloorI( c.mins.x * inv ), x1 = FloorI( c.maxs.x * inv );
		const int y0 = FloorI( c.mins.y * inv ), y1 = FloorI( c.maxs.y * inv );
		const int z0 = FloorI( c.mins.z * inv ), z1 = FloorI( c.maxs.z * inv );
		if ( (double)( x1 - x0 + 1 ) * ( y1 - y0 + 1 ) * ( z1 - z0 + 1 ) > 4096.0 ) {
			for ( size_t b = 0; b < colMask.size(); b++ ) {
				colMask[b] |= (uint64_t)1 << i;
			}
			continue;
		}
		for ( int x = x0; x <= x1; x++ ) {
			for ( int y = y0; y <= y1; y++ ) {
				for ( int z = z0; z <= z1; z++ ) {
					colMask[Mix( PackCell( x, y, z ) ) & 1023] |= (uint64_t)1 << i;
				}
			}
		}
	}
}

/*
====================
idFluidSim::ColliderMask
====================
*/
uint64_t idFluidSim::ColliderMask( const vec3_t &p ) const {
	if ( colMask.empty() ) {
		return 0;
	}
	const float inv = 1.0f / 64.0f;
	return colMask[Mix( PackCell( FloorI( p.x * inv ), FloorI( p.y * inv ), FloorI( p.z * inv ) ) ) & 1023];
}

/*
====================
idFluidSim::MakeStains

	Stains are smaller than the liquid that makes them: they are what is left of it, not a halo around it.
	Many particles touch the same spot. Small stains are made on first touch; where a lot of blood arrives they
	give way to few big ones, so a pool costs a handful of decals and not hundreds.
====================
*/
void idFluidSim::MakeStains( const std::vector<touchEvent_t> &touches, std::vector<stain_t> &stains ) {
	// Finer blood leaves finer stains, but not in proportion: a floor would need several times as many.
	const float stainScale = powf( settings.fineness, 0.7f );
	for ( size_t i = 0; i < touches.size(); i++ ) {
		const touchEvent_t &t = touches[i];
		const vec3_t a( fabsf( t.normal.x ), fabsf( t.normal.y ), fabsf( t.normal.z ) );
		uint64_t side = a.x > a.y && a.x > a.z ? ( t.normal.x > 0.0f ? 1 : 2 ) : ( a.y > a.z ? ( t.normal.y > 0.0f ? 3 : 4 ) : ( t.normal.z > 0.0f ? 5 : 6 ) );
		// by the game's id: the index of a collider changes whenever another one comes into range
		side |= (uint64_t)( t.collider + 1 ) << 4;
		stainCell_t *cell[2];
		for ( int l = 0; l < 2; l++ ) {
			const float inv = 1.0f / ( ( l ? STAIN_COARSE : STAIN_FINE ) * stainScale );
			uint64_t key = Mix( PackCell( FloorI( t.place.x * inv ), FloorI( t.place.y * inv ), FloorI( t.place.z * inv ) ) ) ^ Mix( side );
			stainCell_t &c = ( l ? stainCoarse : stainFine )[key];
			if ( c.amount == 0.0f || clock - c.time > STAIN_SECONDS ) {
				c.amount = 0.0f;
				c.level = 0;
				c.time = clock;
			}
			cell[l] = &c;
		}
		const bool body = t.body;
		cell[0]->amount += t.amount;
		cell[1]->amount += t.amount;
		float size = 0.0f;
		if ( cell[1]->level < 2 && cell[1]->amount >= 90.0f && !body ) {
			cell[1]->level = 2;
			size = 16.0f + 4.0f * Random();
		} else if ( cell[1]->level < 1 && cell[1]->amount >= 24.0f && !body ) {
			cell[1]->level = 1;
			size = 10.0f + 4.0f * Random();
		} else if ( cell[1]->level == 0 && cell[0]->level == 0 ) {
			cell[0]->level = 1;
			size = 2.5f + 2.5f * Random();
		}
		if ( size > 0.0f ) {
			stain_t s;
			s.pos = t.pos;
			s.normal = t.normal;
			s.velocity = t.velocity;
			s.size = size * stainScale;
			s.collider = t.collider;
			stains.push_back( s );
		}
	}
	if ( stainFine.size() > 60000 ) {
		stainFine.clear();
	}
	if ( stainCoarse.size() > 60000 ) {
		stainCoarse.clear();
	}
}

/*
====================
idFluidSim::Recycle

	Fresh blood never waits for old blood: when the pool gets full, the blood that has been lying around longest
	dries up at once, what is far from the player first. Its decals stay, so a floor doesn't get clean.
====================
*/
void idFluidSim::Recycle( int incoming, const vec3_t &viewOrigin ) {
	const int limit = std::max( 1, stats.limit );
	// Blood goes on coming for the time the old takes to go, so look ahead that long.
	incomingRate += ( incoming - incomingRate ) * 0.2f;
	const int ahead = (int)std::min( incomingRate * RECYCLE_TIME * 60.0f, 0.35f * limit );
	int excess = (int)parts.size() + ahead - (int)( 0.85f * limit );
	if ( excess <= 0 ) {
		return;
	}
	oldest.clear();
	for ( size_t i = 0; i < parts.size(); i++ ) {
		const particle_t &p = parts[i];
		if ( p.recycled ) {
			excess--;			// already on its way
		} else if ( p.asleep ) {
			oldest.push_back( std::make_pair( -( p.rest + Length( p.p - viewOrigin ) * ( 1.0f / 100.0f ) ), (int)i ) );
		}
	}
	if ( excess <= 0 ) {
		return;
	}
	if ( excess < (int)oldest.size() ) {
		std::nth_element( oldest.begin(), oldest.begin() + excess, oldest.end() );
		oldest.resize( excess );
	}
	for ( size_t i = 0; i < oldest.size(); i++ ) {
		parts[oldest[i].second].recycled = true;
	}
}

/*
====================
idFluidSim::ColliderAt

	A collider in sub step s
====================
*/
collider_t idFluidSim::ColliderAt( const collider_t &full, int s, int steps ) {
	collider_t c = full;
	if ( !full.moved ) {
		return c;
	}
	const float f0 = (float)s / steps, f1 = (float)( s + 1 ) / steps;
	c.prevOrigin = full.prevOrigin + ( full.origin - full.prevOrigin ) * f0;
	c.origin = full.prevOrigin + ( full.origin - full.prevOrigin ) * f1;
	for ( int side = 0; side < 2; side++ ) {
		vec3_t *out = side ? c.axis : c.prevAxis;
		const float f = side ? f1 : f0;
		// blended and made square again: good enough for the few degrees of one frame
		out[0] = Normal( full.prevAxis[0] + ( full.axis[0] - full.prevAxis[0] ) * f );
		const vec3_t y = full.prevAxis[1] + ( full.axis[1] - full.prevAxis[1] ) * f;
		out[1] = Normal( y - out[0] * Dot( y, out[0] ) );
		out[2] = Cross( out[0], out[1] );
	}
	return c;
}

/*
====================
idFluidSim::Step
====================
*/
void idFluidSim::Step( float seconds, const std::vector<emit_t> &emits, const std::vector<collider_t> &colliders,
				const vec3_t &viewOrigin, std::vector<stain_t> &stains, std::vector<mesh_t> &meshes ) {
	std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	clock += seconds;
	const bool tick = FloorI( clock / DRY_TICK ) != FloorI( ( clock - seconds ) / DRY_TICK );

	// After a fight all blood lies still for a while. Then there is only something to do when it dries a bit.
	bool idle = !tick && emits.empty() && stats.awake == 0 && gone.empty() && cellSizeUsed == settings.cellSize;
	for ( size_t i = 0; i < colliders.size() && idle; i++ ) {
		idle = !colliders[i].moved;
	}
	if ( idle ) {
		for ( size_t i = 0; i < parts.size(); i++ ) {
			parts[i].rest += seconds;
		}
		stats.msec *= 0.9f;
		return;
	}
	cellSizeUsed = settings.cellSize;

	// neighbours in space become neighbours in memory; also drops what died
	{
		const float inv = 1.0f / ( H * 2.0f );
		sortKeys.clear();
		for ( size_t i = 0; i < parts.size(); i++ ) {
			const vec3_t &p = parts[i].p;
			if ( !parts[i].dead ) {
				sortKeys.push_back( std::make_pair( PackCell( FloorI( p.x * inv ), FloorI( p.y * inv ), FloorI( p.z * inv ) ), (int)i ) );
			}
		}
		std::sort( sortKeys.begin(), sortKeys.end() );
		sorted.resize( sortKeys.size() );
		for ( size_t i = 0; i < sortKeys.size(); i++ ) {
			sorted[i] = parts[sortKeys[i].second];
		}
		parts.swap( sorted );
	}

	PrepareColliders( colliders );
	Spawn( emits, seconds );

	const int steps = (int)ClampF( ceilf( seconds / SUB_STEP - 0.01f ), 1.0f, (float)MAX_SUB_STEPS );
	const float dt = std::min( seconds / steps, SUB_STEP * 1.25f );
	// Colliders give their motion for the whole step; hand each sub step its share.
	std::vector<collider_t> sub = colliders;
	for ( int s = 0; s < steps; s++ ) {
		for ( size_t i = 0; i < sub.size(); i++ ) {
			sub[i] = ColliderAt( colliders[i], s, steps );
		}
		cols = &sub;
		SubStep( dt );
		gone.clear();
		for ( size_t t = 0; t < threadTouches.size(); t++ ) {
			MakeStains( threadTouches[t], stains );
		}
	}

	int incoming = 0;
	for ( size_t i = 0; i < emits.size(); i++ ) {
		incoming += emits[i].count;
	}
	Recycle( incoming, viewOrigin );

	int awake = 0;
	gone.clear();
	// All blood shrinks on the same tick: a pool whose particles changed one by one would need a new mesh in
	// every frame for seconds.
	for ( size_t i = 0; i < parts.size(); i++ ) {
		particle_t &p = parts[i];
		if ( p.asleep ) {
			p.rest += seconds;
			uint32_t seed = p.seed;
			if ( tick && ( p.recycled || p.dry < 1.0f || p.rest > settings.drySeconds * ( 0.7f + 0.6f * HashFloat( seed ) ) ) ) {
				p.dry -= DRY_TICK / ( p.recycled ? RECYCLE_TIME : DRY_TIME );
				p.dead = p.dead || p.dry <= 0.0f;
			}
			if ( p.dead ) {
				gone.push_back( PackCell( FloorI( p.p.x / H ), FloorI( p.p.y / H ), FloorI( p.p.z / H ) ) );
			}
		} else if ( !p.dead ) {
			awake++;
		}
	}

	cols = &colliders;
	const size_t firstMesh = meshes.size();
	BuildSurfaces( viewOrigin, meshes );
	size_t fresh = 0;
	for ( size_t i = firstMesh; i < meshes.size(); i++ ) {
		fresh += meshes[i].verts.size();
	}
	freshVerts += ( fresh - freshVerts ) * 0.1f;

	const float msec = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - t0 ).count();
	stats.msec += ( msec - stats.msec ) * 0.1f;
	stats.particles = (int)parts.size();
	stats.awake = awake;
	AdjustLimit( (int)parts.size() );
	cols = NULL;
}

/*
====================
idFluidSim::AdjustLimit

	The machine decides how much blood it can afford. New vertices count too: the main thread copies them and
	the graphics card gets them, and neither shows up in the time measured here.
	While there is still more blood than the last limit allows, that limit has not shown yet what it saves:
	lowering it further would end with next to no blood.
====================
*/
void idFluidSim::AdjustLimit( int particles ) {
	if ( stats.msec > settings.maxMsec || freshVerts > MAX_FRESH_VERTS ) {
		if ( (float)particles < 1.02f * settings.maxParticles * limitScale ) {
			limitScale = std::max( MIN_LIMIT_SCALE, limitScale * 0.99f );
		}
	} else if ( stats.msec < settings.maxMsec * 0.85f && freshVerts < MAX_FRESH_VERTS * 0.85f ) {
		limitScale = std::min( 1.0f, limitScale * 1.006f );
	}
}

// Step() in two halves around the graphics card, which does what lies between them. The random numbers, limits and stains are
// made by the code above, so both ways bleed the same.

/*
====================
Put
====================
*/
static inline void Put( float out[4], const vec3_t &v, float w ) {
	out[0] = v.x;
	out[1] = v.y;
	out[2] = v.z;
	out[3] = w;
}

/*
====================
idFluidSim::GpuTick
====================
*/
bool idFluidSim::GpuTick( float seconds ) {
	clock += seconds;
	return FloorI( clock / DRY_TICK ) != FloorI( ( clock - seconds ) / DRY_TICK );
}

/*
====================
idFluidSim::GpuPacketBegin

	present: drops that may be on the graphics card when the packet gets there
====================
*/
void idFluidSim::GpuPacketBegin( gpuPacket_t &out, float seconds, const std::vector<emit_t> &emits, const std::vector<collider_t> &colliders,
		const std::vector<uint32_t> &colliderMeshes, int present, const gpuResult_t &last ) {
	out.steps = (int)ClampF( ceilf( seconds / SUB_STEP - 0.01f ), 1.0f, (float)MAX_SUB_STEPS );
	out.dt = std::min( seconds / out.steps, SUB_STEP * 1.25f );

	parts.clear();
	elsewhere = present;
	Spawn( emits, seconds );	// also sets the limit
	out.drops.resize( parts.size() );
	for ( size_t i = 0; i < parts.size(); i++ ) {
		const particle_t &p = parts[i];
		gpuDrop_t &d = out.drops[i];
		Put( d.pos, p.p, 0.0f );
		Put( d.vel, p.v, 0.0f );
		Put( d.normal, p.n, p.hang );
		Put( d.shownPos, p.shownPos, p.run );
		Put( d.shape, p.shownShape, 1.0f );
		Put( d.old, p.old, p.density );
		d.bits[0] = p.seed;
		d.bits[1] = d.bits[2] = d.bits[3] = 0;
	}
	int incoming = 0;
	for ( size_t i = 0; i < emits.size(); i++ ) {
		incoming += emits[i].count;
	}

	// Recycle() with the numbers of the last result: from which bucket on resting blood has to go
	const int limit = std::max( 1, stats.limit );
	incomingRate += ( incoming - incomingRate ) * 0.2f;
	const int ahead = (int)std::min( incomingRate * RECYCLE_TIME * 60.0f, 0.35f * limit );
	int excess = present + (int)parts.size() + ahead - (int)( 0.85f * limit ) - last.recycled;
	out.recycleBucket = (float)GPU_HISTOGRAM;
	out.recycleShare = 0.0f;
	for ( int b = GPU_HISTOGRAM - 1; b >= 0 && excess > 0; b-- ) {
		const int here = (int)last.histogram[b];
		if ( here == 0 ) {
			continue;
		}
		out.recycleBucket = (float)b;
		out.recycleShare = std::min( 1.0f, (float)excess / here );
		excess -= here;
	}
	parts.clear();
	elsewhere = 0;

	out.numColliders = (int)colliders.size();
	out.colliders.resize( colliders.size() * out.steps );
	for ( int s = 0; s < out.steps; s++ ) {
		for ( size_t i = 0; i < colliders.size(); i++ ) {
			const collider_t c = ColliderAt( colliders[i], s, out.steps );
			gpuCollider_t &g = out.colliders[s * colliders.size() + i];
			Put( g.halfExtents, c.halfExtents, c.moved ? 1.0f : 0.0f );
			Put( g.origin, c.origin, 0.0f );
			Put( g.prevOrigin, c.prevOrigin, 0.0f );
			for ( int a = 0; a < 3; a++ ) {
				Put( g.axis[a], c.axis[a], 0.0f );
				Put( g.prevAxis[a], c.prevAxis[a], 0.0f );
			}
			Put( g.mins, c.mins, 0.0f );
			Put( g.maxs, c.maxs, 0.0f );
			g.mesh[0] = colliderMeshes[i * 2];
			g.mesh[1] = colliderMeshes[i * 2 + 1];
			g.mesh[2] = c.mesh ? 1 : 0;
			g.mesh[3] = (uint32_t)( c.id + 2 );
		}
	}
}

/*
====================
idFluidSim::GpuResultEnd
====================
*/
void idFluidSim::GpuResultEnd( const gpuResult_t &r, std::vector<stain_t> &stains ) {
	std::vector<touchEvent_t> touches( r.touches.size() );
	for ( size_t i = 0; i < r.touches.size(); i++ ) {
		const gpuTouch_t &g = r.touches[i];
		touchEvent_t &t = touches[i];
		uint32_t id;
		memcpy( &id, &g.pos[3], 4 );
		t.pos = vec3_t( g.pos );
		t.place = vec3_t( g.place );
		t.normal = vec3_t( g.normal );
		t.velocity = vec3_t( g.velocity );
		t.collider = (int)id - 2;
		t.body = g.place[3] != 0.0f;
		t.amount = 1.0f;
	}
	MakeStains( touches, stains );
	stats.particles = r.drops;
	stats.awake = r.awake;
	stats.verts = r.verts;
	stats.surfaces = (int)r.regions.size();
	stats.msec += ( r.msec - stats.msec ) * 0.1f;
	freshVerts = 0.0f;		// they never leave the graphics card
	AdjustLimit( r.drops );
}

/*
====================
idFluidSim::GpuFlatten

	Triangles, the hash of their cells and the lists of the cells, as fluid_collide.comp reads them
====================
*/
void idFluidSim::GpuFlatten( const idTriMesh &mesh, gpuMesh_t &out ) {
	out.tris.resize( mesh.tris.size() );
	for ( size_t i = 0; i < mesh.tris.size(); i++ ) {
		const idTriMesh::meshTri_t &t = mesh.tris[i];
		gpuTri_t &g = out.tris[i];
		Put( g.a, t.a, t.n.x );
		Put( g.b, t.b, t.n.y );
		Put( g.c, t.c, t.n.z );
		Put( g.d, vec3_t( t.d, ( t.flags & TRI_KILLS ) ? 1.0f : 0.0f, 0.0f ), 0.0f );
	}
	out.refs.resize( mesh.refs.size() );
	for ( size_t i = 0; i < mesh.refs.size(); i++ ) {
		out.refs[i] = out.firstTri + (uint32_t)mesh.refs[i];
	}
	// the graphics card has no 64 bit numbers everywhere, so this table has a key and a hash of its own
	out.mask = mesh.mask;
	out.cells.assign( mesh.table.size() * 4, 0 );
	for ( size_t i = 0; i < mesh.table.size(); i++ ) {
		const idTriMesh::meshCell_t &c = mesh.table[i];
		if ( c.count == 0 ) {
			continue;
		}
		int x, y, z;
		UnpackCell( c.key, x, y, z );
		uint32_t h = ( (uint32_t)x * 73856093u ) ^ ( (uint32_t)y * 19349663u ) ^ ( (uint32_t)z * 83492791u );
		h ^= h >> 16;
		h *= 0x85ebca6bu;
		h ^= h >> 13;
		h *= 0xc2b2ae35u;
		h ^= h >> 16;
		h &= out.mask;
		while ( out.cells[h * 4 + 3] ) {
			h = ( h + 1 ) & out.mask;
		}
		out.cells[h * 4] = ( (uint32_t)x & 0xffff ) | ( (uint32_t)y << 16 );
		out.cells[h * 4 + 1] = (uint32_t)z & 0xffff;
		out.cells[h * 4 + 2] = out.firstRef + (uint32_t)c.first;
		out.cells[h * 4 + 3] = (uint32_t)c.count;
	}
}

// ---- surface ----

/*
====================
BlobShape

	How far a particle's ball is squeezed or stretched, and along what
	shape: the normal of what it lies on, or its velocity when it flies
	Fine drops are stretched more, or a thin stream would be a row of beads, and get thinner (width) as they get longer:
	near the eye they would look like pills.
====================
*/
static inline void BlobShape( const vec3_t &shape, bool contact, float fineness, vec3_t &axis, float &k, float &reach, float &width ) {
	width = 1.0f;
	reach = BLOB_RADIUS;
	if ( contact ) {
		axis = shape;
		k = BLOB_FLATTEN * BLOB_FLATTEN - 1.0f;
		return;
	}
	const float speed = Length( shape );
	const float len = ClampF( speed * fineness * ( 1.0f / 260.0f ), 1.0f, 1.0f + std::min( fineness, 2.0f ) );
	axis = speed > 1.0f ? shape * ( 1.0f / speed ) : vec3_t( 0.0f, 0.0f, 1.0f );
	width = powf( len, -0.3f * ClampF( fineness - 1.0f, 0.0f, 1.0f ) );
	k = width * width / ( len * len ) - 1.0f;
	reach = BLOB_RADIUS * len;
}

/*
====================
FloatBits
====================
*/
static inline uint64_t FloatBits( float f ) {
	uint32_t u;
	memcpy( &u, &f, 4 );
	return u;
}

/*
====================
idFluidSim::FindBrick
====================
*/
int idFluidSim::FindBrick( const std::vector<int> &table, const std::vector<brick_t> &list, uint64_t key ) {
	if ( table.empty() ) {
		return -1;
	}
	const size_t mask = table.size() - 1;
	for ( size_t at = (size_t)Mix( key ) & mask; table[at] >= 0; at = ( at + 1 ) & mask ) {
		if ( list[table[at]].key == key ) {
			return table[at];
		}
	}
	return -1;
}

/*
====================
idFluidSim::AddBrick
====================
*/
int idFluidSim::AddBrick( uint64_t key ) {
	size_t mask = brickTable.size() - 1;
	size_t at = (size_t)Mix( key ) & mask;
	for ( ; brickTable[at] >= 0; at = ( at + 1 ) & mask ) {
		if ( bricks[brickTable[at]].key == key ) {
			return brickTable[at];
		}
	}
	const int index = numBricks++;
	if ( (int)bricks.size() < numBricks ) {
		bricks.resize( numBricks + numBricks / 2 );
	}
	brick_t &b = bricks[index];		// its vectors keep their memory from an earlier step
	b.key = key;
	b.signature = 0;
	b.count = 0;
	b.first = 0;
	b.dirty = b.meshed = false;
	brickTable[at] = index;
	if ( (size_t)numBricks * 2 > brickTable.size() ) {
		brickTable.assign( brickTable.size() * 2, -1 );
		mask = brickTable.size() - 1;
		for ( int i = 0; i < numBricks; i++ ) {
			for ( at = (size_t)Mix( bricks[i].key ) & mask; brickTable[at] >= 0; at = ( at + 1 ) & mask ) {
			}
			brickTable[at] = i;
		}
	}
	return index;
}

/*
====================
idFluidSim::BuildSurfaces
====================
*/
void idFluidSim::BuildSurfaces( const vec3_t &viewOrigin, std::vector<mesh_t> &meshes ) {
	const float cell = settings.cellSize;
	const float inv = 1.0f / cell;
	const int n = (int)parts.size();

	// the bricks of the last step: whatever did not change since is taken from there
	bricks.swap( oldBricks );
	brickTable.swap( oldBrickTable );
	numBricks = 0;
	brickTable.assign( std::max( brickTable.size(), (size_t)4096 ), -1 );

	if ( cell != meshCell ) {
		// The grid itself changed, so nothing of the old meshes fits anymore.
		for ( std::unordered_map<uint64_t, region_t>::iterator it = regions.begin(); it != regions.end(); ++it ) {
			mesh_t m;
			m.slot = it->second.slot;
			meshes.push_back( m );
			freeSlots.push_back( it->second.slot );
		}
		regions.clear();
		oldBrickTable.clear();
		meshCell = cell;
	}

	// Bricks a particle's blob reaches: brick b computes the nodes 8b-1 .. 8b+8.
	struct range_t {
		static void Of( float p, float reach, float inv, int &b0, int &b1 ) {
			const int lo = (int)ceilf( ( p - reach ) * inv ), hi = FloorI( ( p + reach ) * inv );
			b0 = FloorI( (float)( lo - 1 ) / BRICK );
			b1 = FloorI( (float)( hi + 1 ) / BRICK );
		}
	};
	// A drop on its own needs no field: it gets a ready made ball. Sprays are mostly such drops, and a brick
	// for each of them would cost ten times as much as the drop. The drops are in regions of their own:
	// a drop that flies over a pool must not make the pool's mesh new.
	struct drop_t {
		static bool Is( const particle_t &p ) { return p.lone && !p.contact && !p.asleep; }
	};
	const uint64_t DROPS = (uint64_t)1 << 63;		// PackCell leaves this bit free
	const float regionSize = cell * BRICK * REGION;
	const float dropRegionSize = 256.0f;

	// What the surface is made from follows the particles only when the difference could be seen from where the
	// player is: blood that creeps by a hair would otherwise make its bricks new in every step. All bricks use
	// the same copy, so they still fit together.
	pool->For( n, 1024, [&]( int first, int end, int ) {
		for ( int i = first; i < end; i++ ) {
			particle_t &p = parts[i];
			const vec3_t d = p.p - p.shownPos;
			const float slack = 0.08f + 0.0007f * Length( p.p - viewOrigin );
			if ( Dot( d, d ) > slack * slack || p.contact != p.shownContact || ( p.contact && Dot( p.n, p.shownShape ) < 0.98f ) ) {
				p.shownPos = p.p;
				p.shownContact = p.contact;
				p.shownShape = p.contact ? p.n : p.v;
			}
		}
	} );

	// 1. what is in every brick, as a sum that changes when anything in it does
	brickRefs.clear();
	std::unordered_map<uint64_t, uint64_t> found;
	std::vector<std::pair<uint64_t, int> > drops;
	for ( int i = 0; i < n; i++ ) {
		const particle_t &p = parts[i];
		if ( p.dead ) {
			continue;
		}
		if ( drop_t::Is( p ) ) {
			const float r = 1.0f / dropRegionSize;
			const uint64_t key = DROPS | PackCell( FloorI( p.p.x * r ), FloorI( p.p.y * r ), FloorI( p.p.z * r ) );
			drops.push_back( std::make_pair( key, i ) );
			found[key] += Mix( FloatBits( p.p.x ) ^ Mix( FloatBits( p.p.y ) ^ Mix( FloatBits( p.p.z ) ) ) );
			continue;
		}
		vec3_t axis;
		float k, reach, width;
		BlobShape( p.shownShape, p.shownContact, settings.fineness, axis, k, reach, width );
		int x0, x1, y0, y1, z0, z1;
		range_t::Of( p.shownPos.x, reach, inv, x0, x1 );
		range_t::Of( p.shownPos.y, reach, inv, y0, y1 );
		range_t::Of( p.shownPos.z, reach, inv, z0, z1 );
		uint64_t s = Mix( FloatBits( p.shownPos.x ) | ( FloatBits( p.shownPos.y ) << 32 ) ) ^ Mix( FloatBits( p.shownPos.z ) + ( FloatBits( p.dry ) << 32 ) );
		s = Mix( s + ( p.shownContact ? 1 : 2 ) );
		for ( int x = x0; x <= x1; x++ ) {
			for ( int y = y0; y <= y1; y++ ) {
				for ( int z = z0; z <= z1; z++ ) {
					const int b = AddBrick( PackCell( x, y, z ) );
					bricks[b].signature += s;
					bricks[b].count++;
					brickRefs.push_back( std::make_pair( b, i ) );
				}
			}
		}
	}
	for ( int b = 0; b < numBricks; b++ ) {
		int x, y, z;
		UnpackCell( bricks[b].key, x, y, z );
		bricks[b].regionKey = PackCell( FloorI( (float)x / REGION ), FloorI( (float)y / REGION ), FloorI( (float)z / REGION ) );
		found[bricks[b].regionKey] += Mix( bricks[b].signature ^ bricks[b].key );
	}

	// 2. nearest regions first when there are more than meshes
	for ( std::unordered_map<uint64_t, region_t>::iterator it = regions.begin(); it != regions.end(); ++it ) {
		it->second.seen = false;
	}
	std::vector<std::pair<float, uint64_t> > wanted;
	for ( std::unordered_map<uint64_t, uint64_t>::iterator it = found.begin(); it != found.end(); ++it ) {
		int x, y, z;
		UnpackCell( it->first, x, y, z );
		if ( it->first & DROPS ) {
			x &= ( 1 << 21 ) - 1;		// the marker is above the bits of x
			x -= x >= ( 1 << 20 ) ? ( 1 << 21 ) : 0;
		}
		const float size = ( it->first & DROPS ) ? dropRegionSize : regionSize;
		const float dist = Length( vec3_t( ( x + 0.5f ) * size, ( y + 0.5f ) * size, ( z + 0.5f ) * size ) - viewOrigin );
		if ( dist < settings.viewDistance + size ) {
			// an existing region wins a tie, so meshes do not flip between two regions
			wanted.push_back( std::make_pair( regions.count( it->first ) ? dist - size : dist, it->first ) );
		}
	}
	std::sort( wanted.begin(), wanted.end() );
	if ( (int)wanted.size() > settings.maxSurfaces ) {
		wanted.resize( settings.maxSurfaces );
	}
	for ( size_t i = 0; i < wanted.size(); i++ ) {
		std::unordered_map<uint64_t, region_t>::iterator it = regions.find( wanted[i].second );
		if ( it != regions.end() ) {
			it->second.seen = true;
		}
	}
	for ( std::unordered_map<uint64_t, region_t>::iterator it = regions.begin(); it != regions.end(); ) {
		if ( !it->second.seen ) {
			mesh_t m;
			m.slot = it->second.slot;
			meshes.push_back( m );
			freeSlots.push_back( it->second.slot );
			it = regions.erase( it );
		} else {
			++it;
		}
	}

	// 3. the regions that need a new mesh
	std::unordered_map<uint64_t, int> known;		// region to index in dirtyRegions, -1 = its mesh is still right
	std::vector<region_t *> dirtyRegions;
	for ( size_t i = 0; i < wanted.size(); i++ ) {
		const uint64_t key = wanted[i].second;
		std::unordered_map<uint64_t, region_t>::iterator it = regions.find( key );
		if ( it == regions.end() ) {
			region_t r;
			if ( freeSlots.empty() ) {
				r.slot = numSlots++;
			} else {
				r.slot = freeSlots.back();
				freeSlots.pop_back();
			}
			r.signature = ~found[key];
			r.numVerts = 0;
			r.seen = true;
			it = regions.insert( std::make_pair( key, r ) ).first;
		}
		known[key] = -1;
		if ( it->second.signature != found[key] ) {
			it->second.signature = found[key];
			known[key] = (int)dirtyRegions.size();
			dirtyRegions.push_back( &it->second );
		}
	}

	// 4. the bricks that changed, with their particles in particle order: both sides of a brick border then sum
	//    the same numbers in the same order and get the same vertices, so there are no cracks. Resting blood keeps
	//    its order, so that is also true next to a brick that was made in an earlier step.
	std::vector<int> work;
	std::vector<std::vector<int> > regionBricks( dirtyRegions.size() );
	int refs = 0;
	for ( int b = 0; b < numBricks; b++ ) {
		brick_t &brick = bricks[b];
		std::unordered_map<uint64_t, int>::const_iterator r = known.find( brick.regionKey );
		if ( r == known.end() ) {
			continue;		// too far away
		}
		if ( r->second >= 0 ) {
			regionBricks[r->second].push_back( b );
		}
		const int old = FindBrick( oldBrickTable, oldBricks, brick.key );
		if ( old >= 0 ) {
			brick.mesh.verts.swap( oldBricks[old].mesh.verts );
			brick.mesh.indexes.swap( oldBricks[old].mesh.indexes );
			brick.mesh.mins = oldBricks[old].mesh.mins;
			brick.mesh.maxs = oldBricks[old].mesh.maxs;
			brick.meshed = oldBricks[old].meshed && oldBricks[old].signature == brick.signature;
		}
		if ( !brick.meshed ) {
			brick.meshed = brick.dirty = true;
			brick.first = refs;
			refs += brick.count;
			work.push_back( b );
		}
	}
	brickParts.resize( refs );
	for ( size_t i = 0; i < work.size(); i++ ) {
		bricks[work[i]].count = 0;
	}
	for ( size_t i = 0; i < brickRefs.size(); i++ ) {
		brick_t &brick = bricks[brickRefs[i].first];
		if ( brick.dirty ) {
			brickParts[brick.first + brick.count++] = brickRefs[i].second;
		}
	}
	pool->For( (int)work.size(), 4, [&]( int first, int end, int ) {
		for ( int i = first; i < end; i++ ) {
			brick_t &brick = bricks[work[i]];
			int x, y, z;
			UnpackCell( brick.key, x, y, z );
			MeshBrick( x, y, z, brickParts.data() + brick.first, brick.count, brick.mesh );
		}
	} );

	// 5. one mesh per region
	const size_t base = meshes.size();
	meshes.resize( base + dirtyRegions.size() );
	std::vector<std::vector<int> > regionDrops( dirtyRegions.size() );
	for ( size_t i = 0; i < drops.size(); i++ ) {
		std::unordered_map<uint64_t, int>::const_iterator r = known.find( drops[i].first );
		if ( r != known.end() && r->second >= 0 ) {
			regionDrops[r->second].push_back( drops[i].second );
		}
	}
	pool->For( (int)dirtyRegions.size(), 1, [&]( int first, int end, int ) {
		for ( int r = first; r < end; r++ ) {
			mesh_t &m = meshes[base + r];
			m.slot = dirtyRegions[r]->slot;
			m.mins = vec3_t( 1e30f, 1e30f, 1e30f );
			m.maxs = vec3_t( -1e30f, -1e30f, -1e30f );
			size_t verts = 0, indexes = 0;
			for ( size_t b = 0; b < regionBricks[r].size(); b++ ) {
				verts += bricks[regionBricks[r][b]].mesh.verts.size();
				indexes += bricks[regionBricks[r][b]].mesh.indexes.size();
			}
			m.verts.reserve( verts );
			m.indexes.reserve( indexes );
			for ( size_t b = 0; b < regionBricks[r].size(); b++ ) {
				const mesh_t &from = bricks[regionBricks[r][b]].mesh;
				if ( from.verts.empty() ) {
					continue;
				}
				const int offset = (int)m.verts.size();
				m.verts.insert( m.verts.end(), from.verts.begin(), from.verts.end() );
				for ( size_t i = 0; i < from.indexes.size(); i++ ) {
					m.indexes.push_back( from.indexes[i] + offset );
				}
				m.mins = MinV( m.mins, from.mins );
				m.maxs = MaxV( m.maxs, from.maxs );
			}
			for ( size_t i = 0; i < regionDrops[r].size(); i++ ) {
				AddDrop( parts[regionDrops[r][i]], m );
			}
			dirtyRegions[r]->numVerts = (int)m.verts.size();
		}
	} );
	stats.surfaces = (int)regions.size();
	stats.verts = 0;
	for ( std::unordered_map<uint64_t, region_t>::iterator it = regions.begin(); it != regions.end(); ++it ) {
		stats.verts += it->second.numVerts;
	}
}

/*
====================
idFluidSim::AddDrop

	The ball of a single drop, stretched along its flight like the blob it would be in the field
====================
*/
void idFluidSim::AddDrop( const particle_t &p, mesh_t &out ) const {
	enum { RINGS = 4, SEGMENTS = 6 };		// two tips and three rings: a drop is a few pixels
	vec3_t axis;
	float k, reach, width;
	BlobShape( p.v, false, settings.fineness, axis, k, reach, width );
	float r = BLOB_RADIUS * sqrtf( 1.0f - powf( BLOB_ISO, 1.0f / 3.0f ) );
	const float len = r * reach / BLOB_RADIUS;
	r *= width;
	const vec3_t u = Normal( fabsf( axis.z ) < 0.9f ? Cross( axis, vec3_t( 0.0f, 0.0f, 1.0f ) ) : Cross( axis, vec3_t( 1.0f, 0.0f, 0.0f ) ) );
	const vec3_t w = Cross( axis, u );
	const int base = (int)out.verts.size();
	const float big = std::max( r, len );
	out.mins = MinV( out.mins, p.p - vec3_t( big, big, big ) );
	out.maxs = MaxV( out.maxs, p.p + vec3_t( big, big, big ) );
	vertex_t v;
	v.pos = p.p + axis * len;
	v.normal = axis;
	out.verts.push_back( v );
	v.pos = p.p - axis * len;
	v.normal = -axis;
	out.verts.push_back( v );
	for ( int i = 1; i < RINGS; i++ ) {
		const float a = 3.14159265f * i / RINGS, ca = cosf( a ), sa = sinf( a );
		for ( int j = 0; j < SEGMENTS; j++ ) {
			const float b = 6.2831853f * j / SEGMENTS;
			const vec3_t side = u * cosf( b ) + w * sinf( b );
			v.pos = p.p + axis * ( ca * len ) + side * ( sa * r );
			v.normal = Normal( axis * ( ca / len ) + side * ( sa / r ) );
			out.verts.push_back( v );
		}
	}
	for ( int j = 0; j < SEGMENTS; j++ ) {
		const int j1 = ( j + 1 ) % SEGMENTS;
		const int top[3] = { base, base + 2 + j1, base + 2 + j };
		const int last = base + 2 + ( RINGS - 2 ) * SEGMENTS;
		const int bottom[3] = { base + 1, last + j, last + j1 };
		out.indexes.insert( out.indexes.end(), top, top + 3 );
		out.indexes.insert( out.indexes.end(), bottom, bottom + 3 );
		for ( int i = 0; i < RINGS - 2; i++ ) {
			const int a0 = base + 2 + i * SEGMENTS, b0 = a0 + SEGMENTS;
			const int quad[6] = { a0 + j, a0 + j1, b0 + j1, a0 + j, b0 + j1, b0 + j };
			out.indexes.insert( out.indexes.end(), quad, quad + 6 );
		}
	}
}

/*
====================
idFluidSim::MeshBrick

	Surface nets: one vertex per cell the surface passes through, one quad per crossed edge
====================
*/
void idFluidSim::MeshBrick( int bx, int by, int bz, const int *list, int numList, mesh_t &out ) const {
	const int N = BRICK + 2;				// nodes -1 .. 8
	const int C = BRICK + 1;				// cells -1 .. 7
	const float cell = settings.cellSize;
	const float inv = 1.0f / cell;
	const int base[3] = { bx * BRICK - 1, by * BRICK - 1, bz * BRICK - 1 };
	enum { ROW = 12 };						// N rounded up so whole SSE registers fit
	float field[N * N][ROW];
	memset( field, 0, sizeof( field ) );
	out.verts.clear();
	out.indexes.clear();
	out.mins = vec3_t( 1e30f, 1e30f, 1e30f );
	out.maxs = vec3_t( -1e30f, -1e30f, -1e30f );

	// Half of the bricks only touch the thin outside of the field. Add up the most every particle could give to
	// the nearest node in here; often that is not enough for a surface, and nothing has to be computed.
	{
		const vec3_t lo( base[0] * cell, base[1] * cell, base[2] * cell );
		const vec3_t hi = lo + vec3_t( ( N - 1 ) * cell, ( N - 1 ) * cell, ( N - 1 ) * cell );
		float most = 0.0f;
		for ( int l = 0; l < numList && most <= BLOB_ISO; l++ ) {
			const particle_t &p = parts[list[l]];
			vec3_t axis;
			float k, reach, width;
			BlobShape( p.shownShape, p.shownContact, settings.fineness, axis, k, reach, width );
			const vec3_t d = p.shownPos - MaxV( lo, MinV( hi, p.shownPos ) );
			const float u = 1.0f - Dot( d, d ) / ( reach * reach );
			most += u > 0.0f ? p.dry * u * u * u : 0.0f;
		}
		if ( most <= BLOB_ISO * 0.999f ) {
			return;
		}
	}

	vec3_t lying;
	int used0[3] = { N, N, N }, used1[3] = { -1, -1, -1 };
	for ( int l = 0; l < numList; l++ ) {
		const particle_t &p = parts[list[l]];
		vec3_t axis;
		float k, reach, width;
		BlobShape( p.shownShape, p.shownContact, settings.fineness, axis, k, reach, width );
		const float invR2 = 1.0f / ( BLOB_RADIUS * BLOB_RADIUS * width * width );
		if ( p.shownContact ) {
			lying += p.shownShape;
		}
		const float amount = p.dry;
		int lo[3], hi[3];
		const float *c = &p.shownPos.x;
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = std::max( (int)ceilf( ( c[a] - reach ) * inv ) - base[a], 0 );
			hi[a] = std::min( FloorI( ( c[a] + reach ) * inv ) - base[a], N - 1 );
			used0[a] = std::min( used0[a], lo[a] );
			used1[a] = std::max( used1[a], hi[a] );
		}
		// Groups of four begin at fixed nodes, not at the particle: both bricks at a border then do the very
		// same arithmetic for a shared node.
		const int first = lo[0] & ~3;
		for ( int z = lo[2]; z <= hi[2]; z++ ) {
			const float dz = ( base[2] + z ) * cell - p.shownPos.z;
			for ( int y = lo[1]; y <= hi[1]; y++ ) {
				const float dy = ( base[1] + y ) * cell - p.shownPos.y;
				const float yz = dy * dy + dz * dz, ayz = dy * axis.y + dz * axis.z;
				float *row = field[z * N + y];
#ifdef FLUID_SSE2
				const __m128 one = _mm_set1_ps( 1.0f );
				for ( int x = first; x <= hi[0]; x += 4 ) {
					__m128 dx = _mm_sub_ps( _mm_mul_ps( _mm_cvtepi32_ps( _mm_add_epi32( _mm_set1_epi32( base[0] + x ), _mm_set_epi32( 3, 2, 1, 0 ) ) ),
						_mm_set1_ps( cell ) ), _mm_set1_ps( p.shownPos.x ) );
					__m128 along = _mm_add_ps( _mm_mul_ps( dx, _mm_set1_ps( axis.x ) ), _mm_set1_ps( ayz ) );
					__m128 d2 = _mm_add_ps( _mm_add_ps( _mm_mul_ps( dx, dx ), _mm_set1_ps( yz ) ), _mm_mul_ps( _mm_mul_ps( along, along ), _mm_set1_ps( k ) ) );
					__m128 u = _mm_max_ps( _mm_sub_ps( one, _mm_mul_ps( d2, _mm_set1_ps( invR2 ) ) ), _mm_setzero_ps() );
					__m128 w = _mm_mul_ps( _mm_mul_ps( _mm_set1_ps( amount ), _mm_mul_ps( u, u ) ), u );
					_mm_storeu_ps( row + x, _mm_add_ps( _mm_loadu_ps( row + x ), w ) );
				}
#else
				for ( int x = first; x <= hi[0]; x++ ) {
					const float dx = ( base[0] + x ) * cell - p.shownPos.x;
					const float along = dx * axis.x + ayz;
					const float u = 1.0f - ( dx * dx + yz + along * along * k ) * invR2;
					if ( u > 0.0f ) {
						row[x] += amount * ( u * u ) * u;
					}
				}
#endif
			}
		}
	}

	// most bricks at the edge of the blood only see the thin outside of its field
	uint8_t in[N * N][N];
	int any = 0;
	memset( in, 0, sizeof( in ) );
	for ( int z = used0[2]; z <= used1[2]; z++ ) {
		for ( int y = used0[1]; y <= used1[1]; y++ ) {
			for ( int x = used0[0]; x <= used1[0]; x++ ) {
				any |= in[z * N + y][x] = field[z * N + y][x] > BLOB_ISO ? 1 : 0;
			}
		}
	}
	if ( !any ) {
		return;
	}

	int index[C * C * C];
	memset( index, -1, sizeof( index ) );
	const int z1 = std::min( used1[2], C - 1 ), y1 = std::min( used1[1], C - 1 ), x1 = std::min( used1[0], C - 1 );
	for ( int z = std::max( used0[2] - 1, 0 ); z <= z1; z++ ) {
		for ( int y = std::max( used0[1] - 1, 0 ); y <= y1; y++ ) {
			const uint8_t *i0 = in[z * N + y], *i1 = in[z * N + y + 1], *i2 = in[( z + 1 ) * N + y], *i3 = in[( z + 1 ) * N + y + 1];
			for ( int x = std::max( used0[0] - 1, 0 ); x <= x1; x++ ) {
				const int inside = i0[x] | i0[x + 1] << 1 | i1[x] << 2 | i1[x + 1] << 3 | i2[x] << 4 | i2[x + 1] << 5 | i3[x] << 6 | i3[x + 1] << 7;
				if ( inside == 0 || inside == 255 ) {
					continue;
				}
				float f[8];
				for ( int k = 0; k < 8; k++ ) {
					f[k] = field[( z + ( k >> 2 ) ) * N + y + ( ( k >> 1 ) & 1 )][x + ( k & 1 )];
				}
				vec3_t pos;
				int crossings = 0;
				for ( int a = 0; a < 3; a++ ) {
					for ( int k = 0; k < 8; k++ ) {
						const int k2 = k | ( 1 << a );
						if ( k == k2 || ( ( inside >> k ) & 1 ) == ( ( inside >> k2 ) & 1 ) ) {
							continue;
						}
						vec3_t e( (float)( k & 1 ), (float)( ( k >> 1 ) & 1 ), (float)( k >> 2 ) );
						( &e.x )[a] = ( BLOB_ISO - f[k] ) / ( f[k2] - f[k] );
						pos += e;
						crossings++;
					}
				}
				pos *= 1.0f / crossings;
				// slope of the field at that point, from the corners of the cell
				vec3_t slope;
				for ( int a = 0; a < 3; a++ ) {
					const int b = ( a + 1 ) % 3, c = ( a + 2 ) % 3;
					const float tb = ( &pos.x )[b], tc = ( &pos.x )[c];
					const int o = 1 << a, B = 1 << b, D = 1 << c;
					( &slope.x )[a] = ( f[o] - f[0] ) * ( 1.0f - tb ) * ( 1.0f - tc ) + ( f[o | B] - f[B] ) * tb * ( 1.0f - tc ) +
						( f[o | D] - f[D] ) * ( 1.0f - tb ) * tc + ( f[o | B | D] - f[B | D] ) * tb * tc;
				}
				vertex_t v;
				v.pos = vec3_t( ( base[0] + x + pos.x ) * cell, ( base[1] + y + pos.y ) * cell, ( base[2] + z + pos.z ) * cell );
				v.normal = Normal( -slope );
				index[( z * C + y ) * C + x] = (int)out.verts.size();
				out.verts.push_back( v );
			}
		}
	}
	if ( out.verts.empty() ) {
		return;
	}

	// The underside of lying blood is inside the floor. It would never be seen, but would be stored, put into
	// the ray tracing structures and drawn; it is almost half of a pool.
	std::vector<uint8_t> buried( out.verts.size(), 0 );
	if ( Dot( lying, lying ) > 0.25f ) {
		lying = Normal( lying );
		for ( size_t v = 0; v < out.verts.size(); v++ ) {
			if ( Dot( out.verts[v].normal, lying ) > 0.0f ) {
				continue;
			}
			for ( int l = 0; l < numList; l++ ) {
				const particle_t &p = parts[list[l]];
				const vec3_t d = out.verts[v].pos - p.shownPos;
				const float h = Dot( d, p.shownShape );
				if ( p.shownContact && h < -RADIUS - 0.03f && h > -RADIUS - 2.0f && Dot( d, d ) - h * h < 1.6f * 1.6f ) {
					buried[v] = 1;
					break;
				}
			}
		}
	}

	const int cstep[3] = { 1, C, C * C };
	for ( int z = 1; z <= BRICK; z++ ) {
		for ( int y = 1; y <= BRICK; y++ ) {
			for ( int x = 1; x <= BRICK; x++ ) {
				const int at = ( z * C + y ) * C + x;
				const bool in0 = in[z * N + y][x] != 0;
				const uint8_t next[3] = { in[z * N + y][x + 1], in[z * N + y + 1][x], in[( z + 1 ) * N + y][x] };
				for ( int a = 0; a < 3; a++ ) {
					const bool in1 = next[a] != 0;
					if ( in0 == in1 ) {
						continue;
					}
					const int u = cstep[( a + 1 ) % 3], w = cstep[( a + 2 ) % 3];
					int q[4] = { index[at - u - w], index[at - w], index[at], index[at - u] };		// counter clockwise around +a
					if ( buried[q[0]] && buried[q[1]] && buried[q[2]] && buried[q[3]] ) {
						continue;
					}
					if ( in0 ) {
						std::swap( q[1], q[3] );		// clockwise from outside
					}
					// split along the shorter diagonal
					const vec3_t d0 = out.verts[q[0]].pos - out.verts[q[2]].pos, d1 = out.verts[q[1]].pos - out.verts[q[3]].pos;
					const int s = Dot( d0, d0 ) <= Dot( d1, d1 ) ? 0 : 1;
					const int tri[6] = { q[s], q[s + 1], q[s + 2], q[s], q[s + 2], q[( s + 3 ) & 3] };
					out.indexes.insert( out.indexes.end(), tri, tri + 6 );
				}
			}
		}
	}

	// drop vertices only the neighbour bricks or buried quads use
	std::vector<int> remap( out.verts.size(), -1 );
	int kept = 0;
	for ( size_t i = 0; i < out.indexes.size(); i++ ) {
		int &r = remap[out.indexes[i]];
		if ( r < 0 ) {
			r = kept++;
		}
		out.indexes[i] = r;
	}
	std::vector<vertex_t> verts( kept );
	for ( size_t v = 0; v < remap.size(); v++ ) {
		if ( remap[v] >= 0 ) {
			verts[remap[v]] = out.verts[v];
			out.mins = MinV( out.mins, out.verts[v].pos );
			out.maxs = MaxV( out.maxs, out.verts[v].pos );
		}
	}
	out.verts.swap( verts );
}

}
