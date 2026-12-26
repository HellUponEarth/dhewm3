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

#ifndef __FLUIDSIM_H__
#define __FLUIDSIM_H__

// Code Modification - Blood Fluid: the particle fluid behind the blood that pours out of wounds.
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

struct Vec3 {
	float x, y, z;
	Vec3() : x( 0.0f ), y( 0.0f ), z( 0.0f ) {}
	Vec3( float X, float Y, float Z ) : x( X ), y( Y ), z( Z ) {}
	explicit Vec3( const float *v ) : x( v[0] ), y( v[1] ), z( v[2] ) {}
	Vec3 operator+( const Vec3 &b ) const { return Vec3( x + b.x, y + b.y, z + b.z ); }
	Vec3 operator-( const Vec3 &b ) const { return Vec3( x - b.x, y - b.y, z - b.z ); }
	Vec3 operator*( float s ) const { return Vec3( x * s, y * s, z * s ); }
	Vec3 operator-() const { return Vec3( -x, -y, -z ); }
	Vec3 &operator+=( const Vec3 &b ) { x += b.x; y += b.y; z += b.z; return *this; }
	Vec3 &operator-=( const Vec3 &b ) { x -= b.x; y -= b.y; z -= b.z; return *this; }
	Vec3 &operator*=( float s ) { x *= s; y *= s; z *= s; return *this; }
};

struct Settings {
	Vec3	gravity;
	int		maxParticles;
	int		maxSurfaces;		// how many mesh regions may exist at once
	float	maxMsec;			// time one step may take before the particle limit is lowered
	float	drySeconds;			// how long resting blood stays 3D before it dries into its decal
	float	cellSize;			// size of a surface mesh cell
	float	viewDistance;		// no surface mesh beyond this
	Settings() : gravity( 0.0f, 0.0f, -1066.0f ), maxParticles( 8192 ), maxSurfaces( 96 ), maxMsec( 8.0f ),
		drySeconds( 6.0f ), cellSize( 0.8f ), viewDistance( 2000.0f ) {}
};

struct Emit {
	Vec3	origin;
	Vec3	dir;				// normalized
	Vec3	baseVelocity;		// of the wound itself
	float	radius;				// of the opening
	float	spread;				// 0 = jet, 1 = half sphere
	float	speed;
	int		count;
};

// flags of a triangle
enum { TRI_KILLS = 1 };			// sky: blood that reaches it is gone

// One-sided triangle soup with a sparse grid; clockwise from the front, like Doom 3's collision models.
class TriMesh {
public:
	struct Tri {
		Vec3	a, b, c, n;
		float	d;
		uint8_t	flags;
	};
	void	Build( const std::vector<Vec3> &points, const std::vector<int> &indexes, const std::vector<uint8_t> &flags, float cell );
	int		Gather( const Vec3 &p0, const Vec3 &p1, float radius, int *list, int maxList ) const;

	std::vector<Tri> tris;
	Vec3	mins, maxs;
private:
	friend class Sim;		// Code Modification - GPU Blood Fluid: GpuFlatten
	struct Cell { uint64_t key; int first, count; };
	std::vector<Cell> table;		// open addressing, count 0 = free
	std::vector<int> refs;
	uint32_t mask;
	float	invCell;
	const Cell *Find( uint64_t key ) const;
};

struct Collider {
	int		id;						// the game's number, reported with stains; >= 0
	std::shared_ptr<const TriMesh> mesh;	// NULL = box
	Vec3	halfExtents;
	Vec3	origin;
	Vec3	axis[3];				// row i = local axis i in world space
	Vec3	prevOrigin;
	Vec3	prevAxis[3];
	bool	moved;
	Vec3	mins, maxs;				// world, covers both transforms
};

struct Stain {
	Vec3	pos, normal, velocity;
	float	size;
	int		collider;				// -1 = the world
};

struct Vertex { Vec3 pos, normal; };

struct Mesh {
	int		slot;
	Vec3	mins, maxs;
	std::vector<Vertex> verts;
	std::vector<int> indexes;		// clockwise from outside; empty = the slot is free
};

struct Stats {
	int		particles, awake, verts, surfaces, limit;
	float	msec;
};

class Pool;
struct GpuPacket;	// Code Modification - GPU Blood Fluid: FluidGpu.h
struct GpuResult;
struct GpuMesh;

class Sim {
public:
					Sim( int threads );
					~Sim();

	Settings		settings;

	void			Reset();
	void			SetWorld( std::shared_ptr<const TriMesh> world );
	// advances the fluid and builds the meshes that changed. New stains are added to stains, changed meshes
	// to meshes.
	void			Step( float seconds, const std::vector<Emit> &emits, const std::vector<Collider> &colliders,
							const Vec3 &viewOrigin, std::vector<Stain> &stains, std::vector<Mesh> &meshes );
	const Stats &	GetStats() const { return stats; }

	// Code Modification - GPU Blood Fluid: what the processor still does when the graphics card has the drops
	bool			GpuTick( float seconds );		// true = this step dries blood
	// meshes: first cell and cells - 1 for each collider with a mesh
	void			GpuPacketBegin( GpuPacket &out, float seconds, const std::vector<Emit> &emits, const std::vector<Collider> &colliders,
							const std::vector<uint32_t> &colliderMeshes, int present, const GpuResult &last );
	void			GpuResultEnd( const GpuResult &result, std::vector<Stain> &stains );
	static void		GpuFlatten( const TriMesh &mesh, GpuMesh &out );
	// End of Code Modification - GPU Blood Fluid

	// for tests
	int				NumParticles() const { return (int)parts.size(); }
	Vec3			ParticlePos( int i ) const { return parts[i].p; }
	Vec3			ParticleVel( int i ) const { return parts[i].v; }
	bool			ParticleAsleep( int i ) const { return parts[i].asleep; }

private:
	struct Particle {
		Vec3	p, v, old;
		Vec3	n;				// contact normal
		float	age;
		float	rest;			// seconds of lying still
		float	hang;			// ceilings: seconds until it lets go
		float	run;			// walls: units it still runs down before it sticks
		float	dry;			// 1 = wet, falls to 0 while it dries
		float	density;
		int		collider;		// -1 = world, -2 = no contact
		uint64_t stainKey;		// the last place it left blood on
		uint32_t seed;
		bool	contact, asleep, dead;
		bool	active;			// takes part in this sub step
		bool	lone;			// nothing near it
		bool	recycled;		// dries up now, to make room
		bool	shownContact;	// what the surface was last made with, see BuildSurfaces
		Vec3	shownPos, shownShape;
	};
	struct TouchEvent { Vec3 pos, place, normal, velocity; int collider; bool body; float amount; };	// collider: the game's id, -1 = the level
	struct Contact { Vec3 n; int collider; bool kill; };

	void			Spawn( const std::vector<Emit> &emits, float dt );
	void			Recycle( int incoming, const Vec3 &viewOrigin );
	void			BuildGrid();
	void			BuildNeighbours();
	void			SubStep( float dt );
	bool			Collide( Particle &p, Contact &c ) const;
	bool			CollideMesh( const TriMesh &mesh, const Vec3 &from, Vec3 &to, Vec3 &n, bool &kill ) const;
	void			Finish( Particle &p, const Contact &c, bool hit, float dt, std::vector<TouchEvent> &touches );
	void			MakeStains( const std::vector<TouchEvent> &touches, std::vector<Stain> &stains );
	void			BuildSurfaces( const Vec3 &viewOrigin, std::vector<Mesh> &meshes );
	void			AddDrop( const Particle &p, Mesh &out ) const;
	void			MeshBrick( int bx, int by, int bz, const int *list, int numList, Mesh &out ) const;
	static Collider	ColliderAt( const Collider &full, int subStep, int steps );
	void			AdjustLimit( int particles );
	void			PrepareColliders( const std::vector<Collider> &colliders );
	uint64_t		ColliderMask( const Vec3 &p ) const;

	Stats			stats;
	std::unique_ptr<Pool> pool;
	std::shared_ptr<const TriMesh> world;
	std::vector<Particle> parts, sorted;
	const std::vector<Collider> *cols;
	std::vector<uint64_t> colMask;
	float			limitScale;		// of maxParticles, lowered while steps take too long
	float			incomingRate;	// new particles per step, smoothed
	float			freshVerts;		// new vertices per step, smoothed
	float			cellSizeUsed;
	int				elsewhere;		// Code Modification - GPU Blood Fluid: drops that count but are on the graphics card
	std::vector<uint64_t> gone;		// cells where blood dried up in the last step
	std::vector<std::pair<float, int> > oldest;
	uint32_t		rng;
	float			clock;

	std::vector<uint64_t> cellKey;
	std::vector<uint32_t> bucket;
	std::vector<int> bucketStart, order, neighbours, numNeighbours;
	std::vector<Vec3> shift;
	std::vector<uint8_t> activeMarks;
	std::vector<std::pair<uint64_t, int> > sortKeys;

	// The surface grid is made in bricks of 8 cells. They are kept from step to step: after a fight most blood
	// lies still, and only the bricks something moved in are made again.
	struct Brick {
		uint64_t key, regionKey, signature;
		int		count, first;
		bool	dirty, meshed;
		Mesh	mesh;
	};
	std::vector<Brick> bricks, oldBricks;			// the first numBricks are in use
	std::vector<int> brickTable, oldBrickTable;		// hash of the keys, -1 = free
	int				numBricks;
	std::vector<std::pair<int, int> > brickRefs;	// brick, particle
	std::vector<int> brickParts;
	int				AddBrick( uint64_t key );
	static int		FindBrick( const std::vector<int> &table, const std::vector<Brick> &list, uint64_t key );
	std::vector<float> gridX, gridY, gridZ;
	std::vector<std::vector<TouchEvent> > threadTouches;

	struct StainCell { float amount, time; int level; };
	std::unordered_map<uint64_t, StainCell> stainFine, stainCoarse;

	struct Region { int slot; uint64_t signature; int numVerts; bool seen; };
	std::unordered_map<uint64_t, Region> regions;
	std::vector<int> freeSlots;
	int				numSlots;
	float			meshCell;		// cell size the regions were made with

	float			Random();
};

}
// End of Code Modification - Blood Fluid

#endif /* !__FLUIDSIM_H__ */
