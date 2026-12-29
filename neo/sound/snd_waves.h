/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SND_WAVES_H__
#define __SND_WAVES_H__

#include "sound/snd_acoustics.h"

/*
===============================================================================

	Baked sound waves (s_waves): how low sounds, roughly 35 to 175 Hz, spread through a level.

	Rays travel in straight lines, but the waves of low sounds are as long as doors and corridors are wide.
	They bend around corners and pile up in small rooms. idAcousticWaveBaker simulates that once per level and
	idAcousticWaves holds the result: for a few hundred listening points all over the level, how loud a low
	sound arrives from everywhere around, how far it travelled and which way it comes in.

	Like snd_acoustics.cpp this knows nothing about the sound system, the render world or threads.
	snd_raytrace.cpp starts the baking, keeps the files and uses the result.

===============================================================================
*/

const int	WAVE_FINE_PER_CELL	= 4;				// simulated points along the side of a cell
const float	WAVE_FINE			= 0.25f;				// meters between two simulated points
const float	WAVE_CELL			= WAVE_FINE * WAVE_FINE_PER_CELL;	// meters between two results
const float	WAVE_REACH			= 30.0f;			// meters a sound's way may be long
const float	WAVE_DIST			= 0.2f;				// meters per step of waveCell_t::dist
const int	WAVE_MAX_LISTENERS	= 4;				// listening points that are blended

// the result for a sound in one cell, heard at one listening point
typedef struct {
	byte					level;					// see WaveLevelToEnergy
	byte					dist;					// length of the way, WAVE_DIST meters each
	byte					dir[2];					// where it comes from, see WaveDecodeDir
} waveCell_t;

// neighbours in the list of all cells, which lie side by side along x
typedef struct {
	int						firstCell;
	int						firstResult;			// in waveProbe_t::results
} waveRun_t;

// a listening point
typedef struct {
	idVec3							origin;	// Doom units
	idAcousticArray<waveRun_t> *	runs;
	idAcousticArray<waveCell_t> *	results;
} waveProbe_t;

// cells that hold air, side by side along x
typedef struct {
	int						firstCell;
	short					x;
	short					num;
} waveRow_t;

// the listening points around the listener
typedef struct {
	int						num;
	int						probes[WAVE_MAX_LISTENERS];
	float					weights[WAVE_MAX_LISTENERS];	// sum is 1
	idVec3					origin;
} waveListener_t;

// how the low part of a sound reaches the listener
typedef struct {
	float					weight;					// 0 = nothing known, 1 = known
	float					gain;					// amplitude, 1 = as loud as in sight at that distance
	float					dist;					// meters, along the way
	idVec3					dir;					// unit, from the listener
} wavePath_t;

/*
===============================================================================

	idAcousticWaves

===============================================================================
*/
class idAcousticWaves {
public:
	idVec3							origin;			// Doom units, corner of cell 0, 0, 0
	int								dims[3];		// cells
	idAcousticArray<int>			rowStart;		// first row of every y, z; one more at the end
	idAcousticArray<waveRow_t>		rows;
	idAcousticArray<byte>			spots;			// per cell: the simulated point that stands for it
	idAcousticArray<waveProbe_t>	probes;
	float							bakeSeconds;

									idAcousticWaves( void );
									~idAcousticWaves( void );

	void							Clear( void );
	int								NumCells( void ) const { return spots.Num(); }
	size_t							Memory( void ) const;
	int								FindCell( int x, int y, int z ) const;
	idVec3							SpotOrigin( int cell, int x, int y, int z ) const;

	// the listening points that see the listener; false when there are none
	bool							FindListener( const idAcousticScene &scene, const idVec3 &listener, waveListener_t &out ) const;
	void							FindPath( const idAcousticScene &scene, const waveListener_t &listener, const idVec3 &source, wavePath_t &path ) const;
	const waveCell_t *				FindResult( int probe, int cell ) const;
	int								NearestProbe( const idAcousticScene &scene, const idVec3 &point, float maxMeters ) const;

	void							Write( idAcousticArray<byte> &out ) const;
	bool							Read( const byte *data, int size );

private:
									idAcousticWaves( const idAcousticWaves & );
	void							operator=( const idAcousticWaves & );
};

float	WaveLevelToEnergy( byte level );
idVec3	WaveDecodeDir( const byte dir[2] );

/*
===============================================================================

	idAcousticWaveBaker

	Prepare() finds the air of the level and the listening points. BakeProbe() may then run for different
	points on several threads at once, each with a waveScratch_t of its own.

===============================================================================
*/

typedef bool ( *waveInLevel_t )( const void *data, const idVec3 &point );

// a simulated point, WAVE_FINE meters from the next
typedef struct {
	byte					open;					// bit per direction: -x +x -y +y -z +z
	byte					state;
	unsigned short			loss;					// admittance of the walls around it, WAVE_LOSS_SCALE = 1
} waveFine_t;

// a simulated point next to a wall
typedef struct {
	int						index;
	int						open;
	int						firstStep;				// the sound can't be here before
	float					keep;					// how much of the pressure stays
	float					before;					// ... of the one before
	float					around;					// ... of the open neighbours
} waveWall_t;

typedef struct {
	int						index;
	int						num;
	int						firstStep;
} waveSpan_t;

typedef struct {
	int						index[7];
	int						num;
	int						cell;
	int						firstStep;
	int						lastStep;
	double					energy;
} waveEar_t;

typedef struct {
	idAcousticArray<float>		dist;				// per cell
	idAcousticArray<int>		parent;
	idAcousticArray<idVec3>		firstDir;
	idAcousticArray<byte>		done;
	idAcousticArray<int>		reached;
	idAcousticArray<int>		heap;
	idAcousticArray<int>		heapPos;
	idAcousticArray<waveSpan_t>	spans;
	idAcousticArray<waveWall_t>	walls;
	idAcousticArray<waveEar_t>	ears;
	idAcousticArray<float>		sights;				// squared distance of the cells in sight
	double						updates;			// points times steps, to measure the speed
} waveScratch_t;

/*
===============================================================================

	idAcousticWaveBaker

	Works out the waves of a level: Prepare() once, then BakeProbe() for each listening point, on any thread.

===============================================================================
*/

class idAcousticWaveBaker {
public:
	const char *			error;					// why Prepare() failed

							idAcousticWaveBaker( void );
							~idAcousticWaveBaker( void );

	// seeds: places in the open air. quit: set by another thread to give up
	bool					Prepare( const idAcousticScene *scene, waveInLevel_t inLevel, const void *inLevelData,
								const idVec3 *seeds, int numSeeds, idAcousticWaves *out, const volatile bool *quit );
	void					BakeProbe( int probe, waveScratch_t &scratch ) const;
	int						NumFine( void ) const { return numFine; }

	// the loudness of the pulse one meter away in free air, found by simulating that
	static float			ReferenceEnergy( void );

private:
	const idAcousticScene *	scene;
	idAcousticWaves *		waves;
	const volatile bool *	quit;
	int						fineDims[3];
	int						blockDims[3];
	idAcousticArray<waveFine_t *>	blocks;
	int						numFine;
	float					reference;
	idAcousticArray<int>	cellPos;				// x, y, z per cell
	idAcousticArray<int>	linkStart;				// per cell: the cells it sees among its 26 neighbours
	idAcousticArray<int>	links;

	void					FreeBlocks( void );
	waveFine_t *			Fine( int x, int y, int z, bool add );
	const waveFine_t *		Fine( int x, int y, int z ) const;
	idVec3					FineOrigin( int x, int y, int z ) const;
	bool					Flood( waveInLevel_t inLevel, const void *inLevelData, const idVec3 *seeds, int numSeeds );
	void					FindCells( void );
	void					LinkCells( void );
	void					PlaceProbes( void );
	void					FindWays( int probe, waveScratch_t &s ) const;
};

#endif /* !__SND_WAVES_H__ */
