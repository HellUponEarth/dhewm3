/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __FLUIDSIM_H__
#define __FLUIDSIM_H__

// the particle fluid behind the blood that pours out of wounds.
//
// Why it is plain C++ without idlib: it runs entirely on its own threads, and idlib's heap, strings and lists
// are not thread safe. It also lets the simulation be tested on its own, without the game or a map.
//
// Method: position based "double density relaxation" (Clavet et al. 2005). One pressure keeps the volume, a
// second, short range one keeps particles apart, and together they give a surface tension that pulls thin
// blood into beads and strings. Units are game units (inches) and seconds; +z is up in the settings only
// through the gravity vector, so odd gravity works.
#include <stdint.h>
#include <vector>
#include <unordered_map>
#include <functional>
#include <utility>
#include <memory>

namespace fluid {

struct vec3_t {
	float		x, y, z;
				vec3_t() : x( 0.0f ), y( 0.0f ), z( 0.0f ) {}
				vec3_t( float inX, float inY, float inZ ) : x( inX ), y( inY ), z( inZ ) {}
	explicit	vec3_t( const float *v ) : x( v[0] ), y( v[1] ), z( v[2] ) {}
	vec3_t		operator+( const vec3_t &b ) const { return vec3_t( x + b.x, y + b.y, z + b.z ); }
	vec3_t		operator-( const vec3_t &b ) const { return vec3_t( x - b.x, y - b.y, z - b.z ); }
	vec3_t		operator*( float s ) const { return vec3_t( x * s, y * s, z * s ); }
	vec3_t		operator-() const { return vec3_t( -x, -y, -z ); }
	vec3_t &	operator+=( const vec3_t &b ) { x += b.x; y += b.y; z += b.z; return *this; }
	vec3_t &	operator-=( const vec3_t &b ) { x -= b.x; y -= b.y; z -= b.z; return *this; }
	vec3_t &	operator*=( float s ) { x *= s; y *= s; z *= s; return *this; }
};

struct settings_t {
	vec3_t	gravity;
	int		maxParticles;
	int		maxSurfaces;	// how many mesh regions may exist at once
	float	maxMsec;		// time one step may take before the particle limit is lowered
	float	drySeconds;		// how long resting blood stays 3D before it dries into its decal
	float	cellSize;		// size of a surface mesh cell
	float	viewDistance;	// no surface mesh beyond this
	float	fineness;		// drops are this much smaller, against the level, than what stains and runs were made for
			settings_t() : gravity( 0.0f, 0.0f, -1066.0f ), maxParticles( 8192 ), maxSurfaces( 96 ), maxMsec( 8.0f ),
		drySeconds( 6.0f ), cellSize( 0.8f ), viewDistance( 2000.0f ), fineness( 1.0f ) {}
};

struct emit_t {
	vec3_t	origin;
	vec3_t	dir;				// normalized
	vec3_t	baseVelocity;		// of the wound itself
	float	radius;				// of the opening
	float	spread;				// 0 = jet, 1 = half sphere
	float	speed;
	int		count;
};

// flags of a triangle
enum { TRI_KILLS = 1 };			// sky: blood that reaches it is gone

/*
===============================================================================

	idTriMesh

	One-sided triangle soup with a sparse grid; clockwise from the front, like Doom 3's collision models.

===============================================================================
*/

class idTriMesh {
	friend class idFluidSim;		// GpuFlatten

public:
	struct meshTri_t {
		vec3_t	a, b, c, n;
		float	d;
		uint8_t	flags;
	};

	std::vector<meshTri_t>	tris;
	vec3_t					mins, maxs;

	void					Build( const std::vector<vec3_t> &points, const std::vector<int> &indexes, const std::vector<uint8_t> &flags, float cell );
	int						Gather( const vec3_t &p0, const vec3_t &p1, float radius, int *list, int maxList ) const;

private:
	struct meshCell_t { uint64_t key; int first, count; };

	std::vector<meshCell_t>	table;	// open addressing, count 0 = free
	std::vector<int>		refs;
	uint32_t				mask;
	float					invCell;

	const meshCell_t *		Find( uint64_t key ) const;
};

struct collider_t {
	int									id;			// the game's number, reported with stains; >= 0
	std::shared_ptr<const idTriMesh>	mesh;		// NULL = box
	vec3_t								halfExtents;
	vec3_t								origin;
	vec3_t								axis[3];	// row i = local axis i in world space
	vec3_t								prevOrigin;
	vec3_t								prevAxis[3];
	bool								moved;
	vec3_t								mins, maxs;	// world, covers both transforms
};

struct stain_t {
	vec3_t	pos, normal, velocity;
	float	size;
	int		collider;				// -1 = the world
};

struct vertex_t { vec3_t pos, normal; };

struct mesh_t {
	int						slot;
	vec3_t					mins, maxs;
	std::vector<vertex_t>	verts;
	std::vector<int>		indexes;	// clockwise from outside; empty = the slot is free
};

struct stats_t {
	int		particles, awake, verts, surfaces, limit;
	float	msec;
};

class idThreadPool;
struct gpuPacket_t;	// FluidGpu.h
struct gpuResult_t;
struct gpuMesh_t;

/*
===============================================================================

	idFluidSim

	The simulation itself: takes what bleeds and what is in the way, gives back surfaces and
	stains.

===============================================================================
*/

class idFluidSim {
public:
	settings_t							settings;

										idFluidSim( int threads );
										~idFluidSim();

	void								Reset();
	void								SetWorld( std::shared_ptr<const idTriMesh> world );
	// advances the fluid and builds the meshes that changed. New stains are added to stains, changed meshes
	// to meshes.
	void								Step( float seconds, const std::vector<emit_t> &emits, const std::vector<collider_t> &colliders,
							const vec3_t &viewOrigin, std::vector<stain_t> &stains, std::vector<mesh_t> &meshes );
	const stats_t &						GetStats() const { return stats; }

	// what the processor still does when the graphics card has the drops
	bool								GpuTick( float seconds );	// true = this step dries blood
	// meshes: first cell and cells - 1 for each collider with a mesh
	void								GpuPacketBegin( gpuPacket_t &out, float seconds, const std::vector<emit_t> &emits, const std::vector<collider_t> &colliders,
							const std::vector<uint32_t> &colliderMeshes, int present, const gpuResult_t &last );
	void								GpuResultEnd( const gpuResult_t &result, std::vector<stain_t> &stains );
	static void							GpuFlatten( const idTriMesh &mesh, gpuMesh_t &out );

	// for tests
	int									NumParticles() const { return (int)parts.size(); }
	vec3_t								ParticlePos( int i ) const { return parts[i].p; }
	vec3_t								ParticleVel( int i ) const { return parts[i].v; }
	bool								ParticleAsleep( int i ) const { return parts[i].asleep; }

private:
	struct particle_t {
		vec3_t		p, v, old;
		vec3_t		n;			// contact normal
		float		age;
		float		rest;		// seconds of lying still
		float		hang;		// ceilings: seconds until it lets go
		float		run;		// walls: units it still runs down before it sticks
		float		dry;		// 1 = wet, falls to 0 while it dries
		float		density;
		int			collider;	// -1 = world, -2 = no contact
		uint64_t	stainKey;	// the last place it left blood on
		uint32_t	seed;
		bool		contact, asleep, dead;
		bool		active;		// takes part in this sub step
		bool		lone;		// nothing near it
		bool		recycled;	// dries up now, to make room
		bool		shownContact;	// what the surface was last made with, see BuildSurfaces
		vec3_t		shownPos, shownShape;
	};
	struct touchEvent_t { vec3_t pos, place, normal, velocity; int collider; bool body; float amount; };	// collider: the game's id, -1 = the level
	struct contact_t { vec3_t n; int collider; bool kill; };

	// The surface grid is made in bricks of 8 cells. They are kept from step to step: after a fight most blood
	// lies still, and only the bricks something moved in are made again.
	struct brick_t {
		uint64_t	key, regionKey, signature;
		int			count, first;
		bool		dirty, meshed;
		mesh_t		mesh;
	};

	struct stainCell_t { float amount, time; int level; };

	struct region_t { int slot; uint64_t signature; int numVerts; bool seen; };

	stats_t								stats;
	std::unique_ptr<idThreadPool>		pool;
	std::shared_ptr<const idTriMesh>	world;
	std::vector<particle_t>				parts, sorted;
	const std::vector<collider_t> *		cols;
	std::vector<uint64_t>				colMask;
	float								limitScale;			// of maxParticles, lowered while steps take too long
	float								incomingRate;		// new particles per step, smoothed
	float								freshVerts;			// new vertices per step, smoothed
	float								cellSizeUsed;
	int									elsewhere;			// drops that count but are on the graphics card
	std::vector<uint64_t>				gone;				// cells where blood dried up in the last step
	std::vector<std::pair<float, int> >	oldest;
	uint32_t							rng;
	float								clock;

	std::vector<uint64_t>				cellKey;
	std::vector<uint32_t>				bucket;
	std::vector<int>					bucketStart, order, neighbours, numNeighbours;
	std::vector<vec3_t>					shift;
	std::vector<uint8_t>				activeMarks;
	std::vector<std::pair<uint64_t, int> >	sortKeys;
	std::vector<brick_t>				bricks, oldBricks;	// the first numBricks are in use
	std::vector<int>					brickTable, oldBrickTable;	// hash of the keys, -1 = free
	int									numBricks;
	std::vector<std::pair<int, int> >	brickRefs;			// brick, particle
	std::vector<int>					brickParts;
	std::vector<float>					gridX, gridY, gridZ;
	std::vector<std::vector<touchEvent_t> >	threadTouches;
	std::unordered_map<uint64_t, stainCell_t>	stainFine, stainCoarse;
	std::unordered_map<uint64_t, region_t>	regions;
	std::vector<int>					freeSlots;
	int									numSlots;
	float								meshCell;			// cell size the regions were made with

	void								Spawn( const std::vector<emit_t> &emits, float dt );
	void								Recycle( int incoming, const vec3_t &viewOrigin );
	void								BuildGrid();
	void								BuildNeighbours();
	void								SubStep( float dt );
	bool								Collide( particle_t &p, contact_t &c ) const;
	bool								CollideMesh( const idTriMesh &mesh, const vec3_t &from, vec3_t &to, vec3_t &n, bool &kill ) const;
	void								Finish( particle_t &p, const contact_t &c, bool hit, float dt, std::vector<touchEvent_t> &touches );
	void								MakeStains( const std::vector<touchEvent_t> &touches, std::vector<stain_t> &stains );
	void								BuildSurfaces( const vec3_t &viewOrigin, std::vector<mesh_t> &meshes );
	void								AddDrop( const particle_t &p, mesh_t &out ) const;
	void								MeshBrick( int bx, int by, int bz, const int *list, int numList, mesh_t &out ) const;
	static collider_t					ColliderAt( const collider_t &full, int subStep, int steps );
	void								AdjustLimit( int particles );
	void								PrepareColliders( const std::vector<collider_t> &colliders );
	uint64_t							ColliderMask( const vec3_t &p ) const;
	int									AddBrick( uint64_t key );
	static int							FindBrick( const std::vector<int> &table, const std::vector<brick_t> &list, uint64_t key );

	float								Random();
};

}

#endif /* !__FLUIDSIM_H__ */
