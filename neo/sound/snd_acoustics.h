/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SND_ACOUSTICS_H__
#define __SND_ACOUSTICS_H__

#include <stdlib.h>

#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/bv/Bounds.h"

/*
===============================================================================

	The acoustic simulation of the ray traced sound (snd_acoustics.cpp): bounding volume hierarchies over
	copies of the level's triangles, and the rays that work out how sound gets from a source to the listener.
	It knows nothing about the sound system, the render world or threads; snd_raytrace.cpp connects it.

	Positions are Doom units, lengths that matter for the sound are meters. Every value per frequency band is
	an energy (amplitude squared).

===============================================================================
*/

enum {
	ACOUSTIC_LOW,			// around 250 Hz
	ACOUSTIC_MID,			// around 1 kHz
	ACOUSTIC_HIGH,			// around 5 kHz, the reference frequency of OpenAL's low pass filter
	ACOUSTIC_BANDS
};

typedef enum {
	ACOUSTIC_MAT_DEFAULT,
	ACOUSTIC_MAT_METAL,
	ACOUSTIC_MAT_STONE,
	ACOUSTIC_MAT_FLESH,
	ACOUSTIC_MAT_WOOD,
	ACOUSTIC_MAT_CARDBOARD,
	ACOUSTIC_MAT_LIQUID,
	ACOUSTIC_MAT_GLASS,
	ACOUSTIC_MAT_PLASTIC,
	ACOUSTIC_MAT_SKY,		// sound that gets there never comes back
	ACOUSTIC_NUM_MATS
} acousticMaterial_t;

const int ACOUSTIC_TWOSIDED = 0x80;	// or'ed to a triangle's material: a sheet that blocks sound from both sides

float	AcousticAbsorption( int material, int band );		// share of the energy that a reflection loses

/*
===============================================================================

	idAcousticArray

	Growing array of plain data. idList would do, but it constructs and copies elements one at a time

===============================================================================
*/

template< class type >
class idAcousticArray {
public:
							idAcousticArray( void ) { list = NULL; num = size = 0; }
							~idAcousticArray( void ) { Free(); }
	void					Free( void ) { free( list ); list = NULL; num = size = 0; }
	void					Clear( void ) { num = 0; }
	int						Num( void ) const { return num; }
	type *					Ptr( void ) { return list; }
	const type *			Ptr( void ) const { return list; }
	type &					operator[]( int i ) { return list[i]; }
	const type &			operator[]( int i ) const { return list[i]; }
	void					SetNum( int n ) { Reserve( n ); num = n; }
	type &					Alloc( void ) { if ( num == size ) { Reserve( size ? size * 2 : 64 ); } return list[num++]; }
	void					Reserve( int n ) {
								if ( n > size ) {
									type *grown = (type *)realloc( (void *)list, n * sizeof( type ) );
									if ( !grown ) {
										abort();
									}
									list = grown;
									size = n;
								}
							}
	size_t					Memory( void ) const { return size * sizeof( type ); }

private:
	type *					list;
	int						num;
	int						size;

							idAcousticArray( const idAcousticArray & );
	void					operator=( const idAcousticArray & );
};

typedef struct {
	float					mins[3];
	int						first;			// leaf: first item, node: the second child (the first one follows the node)
	float					maxs[3];
	int						count;			// leaf: number of items, 0 = node
} acousticNode_t;

typedef struct {
	idVec3					v0;
	idVec3					e1;
	idVec3					e2;
	idVec3					normal;			// unit, points out of the solid (into the room)
	int						material;		// acousticMaterial_t, maybe | ACOUSTIC_TWOSIDED
} acousticTri_t;

typedef struct {
	float					dist;			// Doom units
	idVec3					normal;			// world space, points out of the solid
	int						material;
	bool					front;			// the ray came from the room side of the surface
} acousticHit_t;

/*
===============================================================================

	idAcousticMesh

	The triangles of one render model, in model space

===============================================================================
*/

class idAcousticMesh {
public:
	idBounds						bounds;
	idAcousticArray<acousticTri_t>	tris;
	idAcousticArray<acousticNode_t>	nodes;

	void							AddTriangle( const idVec3 &a, const idVec3 &b, const idVec3 &c, const idVec3 &outside, int material );
	void							Build( void );
};

typedef struct {
	const idAcousticMesh *	mesh;
	idVec3					origin;
	idMat3					axis;
	idBounds				bounds;			// world space
} acousticInstance_t;

/*
===============================================================================

	idAcousticScene

	Where the models are: rebuilt for every update, never changed while it is traced

===============================================================================
*/

class idAcousticScene {
public:
	idAcousticArray<acousticInstance_t>	instances;
	idAcousticArray<acousticNode_t>	nodes;

	void							Clear( void ) { instances.Clear(); nodes.Clear(); }
	void							AddInstance( const idAcousticMesh *mesh, const idVec3 &origin, const idMat3 &axis );
	void							Build( void );

	// nearest surface along dir (unit length) in minDist .. maxDist
	bool							Trace( const idVec3 &start, const idVec3 &dir, float minDist, float maxDist, acousticHit_t &hit ) const;
	// true when nothing solid begins between the points. Leaving a solid is free: speakers, doors and the like
	// have their origin inside the thing that makes the sound
	bool							Open( const idVec3 &start, const idVec3 &end ) const;
	// the same over a point in the middle of the air. Open() forgives surfaces that touch its end points, which
	// would let a point right on a wall connect both sides of it
	bool							OpenVia( const idVec3 &start, const idVec3 &middle, const idVec3 &end ) const;
	// nothing at all between the points, not even right at them
	bool							NothingBetween( const idVec3 &start, const idVec3 &end ) const;
	// energy that makes it straight from start to end, through the walls
	void							Transmission( const idVec3 &start, const idVec3 &end, float energy[ACOUSTIC_BANDS] ) const;
	bool							GlassBetween( const idVec3 &start, const idVec3 &end ) const;

private:
	bool							TraceInstance( const acousticInstance_t &inst, const idVec3 &start, const idVec3 &dir, float minDist,
								bool frontOnly, bool any, acousticHit_t &hit ) const;
	bool							TraceScene( const idVec3 &start, const idVec3 &dir, float minDist, float maxDist, bool frontOnly, bool any, acousticHit_t &hit ) const;
};

// how a source reaches the listener
typedef struct {
	float					direct[ACOUSTIC_BANDS];		// straight, through walls or bent around one edge; 1 = nothing in between
	float					indirect[ACOUSTIC_BANDS];	// reflected by the rooms, 1 = as much as the straight sound in free air
	idVec3					directDir;					// unit, from the listener to where it seems to come from
	idVec3					indirectDir;				// not normalized: short = from all around
	idVec3					directLeave;				// unit, from the source to where the sound of directDir goes
	idVec3					indirectLeave;				// the same for indirectDir, not normalized
} acousticPath_t;

// the room around the listener
typedef struct {
	float					decayTime[ACOUSTIC_BANDS];	// seconds until an echo has dropped by 60 dB
	float					criticalDistance;			// meters: farther from a source its echo is louder than itself
	float					openness;					// 0 = closed room, 1 = nothing around
	float					firstEcho;					// seconds
	float					meanFreePath;				// meters between two walls
	idVec3					nearWalls;					// world space, length 0 .. 1: where the first reflections come from
} acousticRoom_t;

const int ACOUSTIC_MAX_RAYS		= 1024;
const int ACOUSTIC_MAX_BOUNCES	= 16;

// a place where one of the listener's rays met a wall
typedef struct {
	idVec3					point;
	idVec3					normal;
	idVec3					firstDir;					// direction the ray left the listener in
	float					energy[ACOUSTIC_BANDS];		// what a reflection here still brings to the listener
} acousticBounce_t;

/*
===============================================================================

	idAcousticListener

	The listener's rays; one set serves every source of an update

===============================================================================
*/

class idAcousticListener {
public:
	idVec3								origin;
	acousticRoom_t						room;
	int									numRays;
	idAcousticArray<acousticBounce_t>	bounces;

	// scatters the rays around the listener and measures the room with them. seed: a new one for every update
	void								Trace( const idAcousticScene &scene, const idVec3 &origin, int numRays, int numBounces, float absorptionScale, int seed );
	// quick: a rough answer with about a hundred rays, for sounds that start right now
	// echoInSight: find the reflections even when nothing is in between, where they don't change the volume
	void								TracePath( const idAcousticScene &scene, const idVec3 &source, bool quick, bool echoInSight, int seed, acousticPath_t &path ) const;
};


#endif /* !__SND_ACOUSTICS_H__ */
