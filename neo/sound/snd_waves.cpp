/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"

#include <float.h>
#include <stdlib.h>
#include <string.h>

#include "idlib/math/Math.h"
#include "sound/sound.h"
#include "sound/snd_waves.h"

// The step functions run hundreds of millions of times per listening point. SSE2 is part of every x64 processor.
#if defined( __SSE2__ ) || defined( _M_X64 ) || ( defined( _M_IX86_FP ) && _M_IX86_FP >= 2 )
	#include <emmintrin.h>
	#define WAVE_SSE2 1
#else
	#define WAVE_SSE2 0
#endif

/*
	The simulation is the standard finite difference scheme for the wave equation on a cubic grid (Botteldooren
	1995, "Finite-difference time-domain simulation of low-frequency room acoustic problems"), at its stability
	limit of c * dt / dx = 1 / sqrt( 3 ), with walls that absorb by their admittance (Kowalczyk and van Walstijn
	2008, "Modeling frequency-dependent boundaries as digital impedance filters", without the filters). With a
	quarter of a meter between two points a wave of 175 Hz is 7.8 points long.

	Sound takes the same way back, so one simulation with the source at the listening point gives the result for
	a sound at every place around it.
*/

static const float	WAVE_SPEED			= 343.0f;		// meters per second
static const float	WAVE_FINE_UNITS		= WAVE_FINE * METERS_TO_DOOM;
static const float	WAVE_CELL_UNITS		= WAVE_CELL * METERS_TO_DOOM;
static const float	WAVE_COURANT2		= 1.0f / 3.0f;
static const float	WAVE_STEP			= WAVE_FINE / ( WAVE_SPEED * 1.7320508f );		// seconds
static const float	WAVE_PULSE			= 80.0f;		// Hz, middle of the pulse
static const float	WAVE_WINDOW			= 0.05f;		// seconds of sound after the first that count
static const float	WAVE_LOSS_SCALE		= 8192.0f;
static const float	WAVE_LISTENER_REACH	= 5.5f;			// meters from a listening point it is used at
static const float	WAVE_PROBE_GAP		= 4.0f;			// meters between listening points
static const int	WAVE_MAX_FINE		= 60000000;
static const int	WAVE_BLOCK			= 16;			// simulated points along the side of a block
static const byte	WAVE_NO_SPOT		= 255;

enum {
	FINE_AIR	= 1,
	FINE_DONE	= 2
};

static const int fineDirs[6][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };

/*
====================
PulseSteps

	How long the pulse is, in steps
====================
*/
static int PulseSteps( void ) {
	return (int)( 2.4f / ( WAVE_PULSE * WAVE_STEP ) );
}

/*
====================
Pulse

	A Ricker wavelet: most of it lies between 45 and 220 Hz
====================
*/
static float Pulse( int step ) {
	const float t = ( step * WAVE_STEP - 1.2f / WAVE_PULSE ) * WAVE_PULSE * idMath::PI;
	return step > PulseSteps() ? 0.0f : ( 1.0f - 2.0f * t * t ) * expf( -t * t );
}

/*
====================
WaveLevelToEnergy

	0.25 dB steps from -47.75 dB on, 0 = nothing arrives
====================
*/
float WaveLevelToEnergy( byte level ) {
	return level ? powf( 10.0f, ( level * 0.25f - 48.0f ) * 0.1f ) : 0.0f;
}

/*
====================
EnergyToWaveLevel
====================
*/
static byte EnergyToWaveLevel( double energy ) {
	if ( energy <= 1e-12 ) {
		return 0;
	}
	return (byte)idMath::ClampInt( 0, 255, (int)floorf( ( 10.0f * log10f( (float)energy ) + 48.0f ) * 4.0f + 0.5f ) );
}

/*
====================
WaveDecodeDir

	The direction lies on an octahedron that is folded into a square
====================
*/
idVec3 WaveDecodeDir( const byte dir[2] ) {
	const float x = dir[0] * ( 2.0f / 254.0f ) - 1.0f;
	const float y = dir[1] * ( 2.0f / 254.0f ) - 1.0f;
	idVec3 v( x, y, 1.0f - idMath::Fabs( x ) - idMath::Fabs( y ) );
	if ( v.z < 0.0f ) {
		v.x = ( 1.0f - idMath::Fabs( y ) ) * ( x < 0.0f ? -1.0f : 1.0f );
		v.y = ( 1.0f - idMath::Fabs( x ) ) * ( y < 0.0f ? -1.0f : 1.0f );
	}
	v.Normalize();
	return v;
}

/*
====================
WaveEncodeDir
====================
*/
static void WaveEncodeDir( const idVec3 &v, byte dir[2] ) {
	const float sum = idMath::Fabs( v.x ) + idMath::Fabs( v.y ) + idMath::Fabs( v.z );
	float x = v.x / sum;
	float y = v.y / sum;
	if ( v.z < 0.0f ) {
		const float fold = ( 1.0f - idMath::Fabs( y ) ) * ( x < 0.0f ? -1.0f : 1.0f );
		y = ( 1.0f - idMath::Fabs( x ) ) * ( y < 0.0f ? -1.0f : 1.0f );
		x = fold;
	}
	dir[0] = (byte)idMath::ClampInt( 0, 254, (int)( ( x + 1.0f ) * 127.0f + 0.5f ) );
	dir[1] = (byte)idMath::ClampInt( 0, 254, (int)( ( y + 1.0f ) * 127.0f + 0.5f ) );
}

/*
===============================================================================

	idAcousticWaves

===============================================================================
*/

/*
====================
idAcousticWaves::idAcousticWaves
====================
*/
idAcousticWaves::idAcousticWaves( void ) {
	origin.Zero();
	dims[0] = dims[1] = dims[2] = 0;
	bakeSeconds = 0.0f;
}

/*
====================
idAcousticWaves::~idAcousticWaves
====================
*/
idAcousticWaves::~idAcousticWaves( void ) {
	Clear();
}

/*
====================
idAcousticWaves::Clear
====================
*/
void idAcousticWaves::Clear( void ) {
	for ( int i = 0; i < probes.Num(); i++ ) {
		delete probes[i].runs;
		delete probes[i].results;
	}
	probes.Free();
	rowStart.Free();
	rows.Free();
	spots.Free();
	dims[0] = dims[1] = dims[2] = 0;
}

/*
====================
idAcousticWaves::Memory
====================
*/
size_t idAcousticWaves::Memory( void ) const {
	size_t bytes = rowStart.Memory() + rows.Memory() + spots.Memory() + probes.Memory();
	for ( int i = 0; i < probes.Num(); i++ ) {
		bytes += probes[i].runs->Memory() + probes[i].results->Memory();
	}
	return bytes;
}

/*
====================
idAcousticWaves::FindCell

	-1 when no sound can be there
====================
*/
int idAcousticWaves::FindCell( int x, int y, int z ) const {
	if ( x < 0 || y < 0 || z < 0 || x >= dims[0] || y >= dims[1] || z >= dims[2] ) {
		return -1;
	}
	const int line = z * dims[1] + y;
	for ( int i = rowStart[line]; i < rowStart[line + 1]; i++ ) {
		if ( x >= rows[i].x && x < rows[i].x + rows[i].num ) {
			const int cell = rows[i].firstCell + x - rows[i].x;
			return spots[cell] == WAVE_NO_SPOT ? -1 : cell;
		}
	}
	return -1;
}

/*
====================
idAcousticWaves::SpotOrigin
====================
*/
idVec3 idAcousticWaves::SpotOrigin( int cell, int x, int y, int z ) const {
	const int spot = spots[cell];
	return origin + idVec3( x * WAVE_FINE_PER_CELL + ( spot & 3 ) + 0.5f, y * WAVE_FINE_PER_CELL + ( ( spot >> 2 ) & 3 ) + 0.5f,
		z * WAVE_FINE_PER_CELL + ( spot >> 4 ) + 0.5f ) * WAVE_FINE_UNITS;
}

/*
====================
idAcousticWaves::FindResult
====================
*/
const waveCell_t *idAcousticWaves::FindResult( int probe, int cell ) const {
	const idAcousticArray<waveRun_t> &runs = *probes[probe].runs;
	const idAcousticArray<waveCell_t> &results = *probes[probe].results;
	int low = 0;
	int high = runs.Num() - 1;
	while ( low <= high ) {
		const int mid = ( low + high ) >> 1;
		if ( cell < runs[mid].firstCell ) {
			high = mid - 1;
			continue;
		}
		const int end = mid + 1 < runs.Num() ? runs[mid + 1].firstResult : results.Num();
		const int result = runs[mid].firstResult + cell - runs[mid].firstCell;
		if ( result < end ) {
			return &results[result];
		}
		low = mid + 1;
	}
	return NULL;
}

/*
====================
idAcousticWaves::FindListener
====================
*/
bool idAcousticWaves::FindListener( const idAcousticScene &scene, const idVec3 &listener, waveListener_t &out ) const {
	const float reach = WAVE_LISTENER_REACH * METERS_TO_DOOM;
	bool tested[64];
	int nearby[64];
	float dist2[64];
	int num = 0;

	for ( int i = 0; i < probes.Num() && num < 64; i++ ) {
		const float d = ( probes[i].origin - listener ).LengthSqr();
		if ( d < reach * reach ) {
			nearby[num] = i;
			tested[num] = false;
			dist2[num++] = d;
		}
	}
	out.num = 0;
	out.origin = listener;
	float sum = 0.0f;
	while ( out.num < WAVE_MAX_LISTENERS ) {
		int best = -1;
		for ( int i = 0; i < num; i++ ) {
			if ( !tested[i] && ( best == -1 || dist2[i] < dist2[best] ) ) {
				best = i;
			}
		}
		if ( best == -1 ) {
			break;
		}
		tested[best] = true;
		if ( !scene.Open( listener, probes[nearby[best]].origin ) ) {
			continue;		// in the room next door
		}
		const float w = 1.0f - sqrtf( dist2[best] ) / reach;
		out.probes[out.num] = nearby[best];
		out.weights[out.num++] = w * w + 1e-4f;
		sum += w * w + 1e-4f;
	}
	for ( int i = 0; i < out.num; i++ ) {
		out.weights[i] /= sum;
	}
	return out.num > 0;
}

/*
====================
idAcousticWaves::NearestProbe

	-1 when none is in sight
====================
*/
int idAcousticWaves::NearestProbe( const idAcousticScene &scene, const idVec3 &point, float maxMeters ) const {
	float bestDist = Square( maxMeters * METERS_TO_DOOM );
	int best = -1;
	for ( int i = 0; i < probes.Num(); i++ ) {
		const float d = ( probes[i].origin - point ).LengthSqr();
		if ( d < bestDist && scene.Open( point, probes[i].origin ) ) {
			bestDist = d;
			best = i;
		}
	}
	return best;
}

/*
====================
idAcousticWaves::FindPath

	Blends the cells around the source that see it, and for each the listening points around the listener
====================
*/
void idAcousticWaves::FindPath( const idAcousticScene &scene, const waveListener_t &listener, const idVec3 &source, wavePath_t &path ) const {
	path.weight = 0.0f;
	path.gain = 1.0f;
	path.dist = ( source - listener.origin ).Length() * DOOM_TO_METERS;
	path.dir.Zero();
	const float straight = path.dist;

	const idVec3 local = ( source - origin ) * ( 1.0f / WAVE_CELL_UNITS ) - idVec3( 0.5f, 0.5f, 0.5f );
	const int x0 = (int)floorf( local.x );
	const int y0 = (int)floorf( local.y );
	const int z0 = (int)floorf( local.z );
	float weightSum = 0.0f;
	float energySum = 0.0f;
	float distSum = 0.0f;
	idVec3 dirSum( 0.0f, 0.0f, 0.0f );

	for ( int i = 0; i < 8; i++ ) {
		const int x = x0 + ( i & 1 );
		const int y = y0 + ( ( i >> 1 ) & 1 );
		const int z = z0 + ( i >> 2 );
		const int cell = FindCell( x, y, z );
		if ( cell == -1 ) {
			continue;
		}
		const idVec3 spot = SpotOrigin( cell, x, y, z );
		if ( !scene.Open( source, spot ) ) {
			continue;		// the other side of a wall
		}
		const float cellWeight = 1.0f / ( 0.1f + ( spot - source ).LengthSqr() * Square( 1.0f / WAVE_CELL_UNITS ) );
		for ( int j = 0; j < listener.num; j++ ) {
			const waveCell_t *result = FindResult( listener.probes[j], cell );
			if ( !result ) {
				continue;
			}
			const float w = cellWeight * listener.weights[j];
			const idVec3 dir = WaveDecodeDir( result->dir );
			// closer to where the sound comes in than the listening point is: the way is that much shorter
			const idVec3 offset = listener.origin - probes[listener.probes[j]].origin;
			weightSum += w;
			energySum += w * WaveLevelToEnergy( result->level );
			distSum += w * ( result->dist * WAVE_DIST - ( offset * dir ) * DOOM_TO_METERS );
			dirSum += dir * w;
		}
	}
	if ( weightSum <= 0.0f ) {
		return;
	}
	path.weight = 1.0f;
	path.gain = sqrtf( energySum / weightSum );
	path.dist = Max( straight, distSum / weightSum );
	path.dir = dirSum;
	path.dir.Normalize();
}

/*
	File: "D3WV", version, then everything as it is in memory. The caller compresses it.
*/
static const int WAVE_FILE_ID		= ( 'V' << 24 ) | ( 'W' << 16 ) | ( '3' << 8 ) | 'D';
static const int WAVE_FILE_VERSION	= 1;

/*
====================
Append
====================
*/
static void Append( idAcousticArray<byte> &out, const void *data, int size ) {
	const int start = out.Num();
	if ( start + size > (int)out.Memory() ) {
		out.Reserve( Max( start + size, (int)out.Memory() * 2 ) );
	}
	out.SetNum( start + size );
	if ( size ) {
		memcpy( out.Ptr() + start, data, size );
	}
}

/*
====================
AppendArray
====================
*/
template< class type >
static void AppendArray( idAcousticArray<byte> &out, const idAcousticArray<type> &list ) {
	const int num = list.Num();
	Append( out, &num, sizeof( num ) );
	Append( out, list.Ptr(), num * sizeof( type ) );
}

typedef struct {
	const byte *			data;
	int						left;
	bool					failed;
} waveReader_t;

/*
====================
Take
====================
*/
static void Take( waveReader_t &r, void *out, int size ) {
	if ( r.failed || size < 0 || size > r.left ) {
		r.failed = true;
		memset( out, 0, Max( 0, size ) );
		return;
	}
	if ( size ) {
		memcpy( out, r.data, size );
	}
	r.data += size;
	r.left -= size;
}

/*
====================
TakeArray
====================
*/
template< class type >
static void TakeArray( waveReader_t &r, idAcousticArray<type> &list ) {
	int num = 0;
	Take( r, &num, sizeof( num ) );
	if ( r.failed || num < 0 || num > r.left / (int)sizeof( type ) ) {
		r.failed = true;
		return;
	}
	list.SetNum( num );
	Take( r, list.Ptr(), num * sizeof( type ) );
}

/*
====================
idAcousticWaves::Write
====================
*/
void idAcousticWaves::Write( idAcousticArray<byte> &out ) const {
	const int numProbes = probes.Num();
	Append( out, &WAVE_FILE_ID, sizeof( int ) );
	Append( out, &WAVE_FILE_VERSION, sizeof( int ) );
	Append( out, &origin, sizeof( origin ) );
	Append( out, dims, sizeof( dims ) );
	Append( out, &bakeSeconds, sizeof( bakeSeconds ) );
	AppendArray( out, rowStart );
	AppendArray( out, rows );
	AppendArray( out, spots );
	Append( out, &numProbes, sizeof( numProbes ) );
	for ( int i = 0; i < numProbes; i++ ) {
		Append( out, &probes[i].origin, sizeof( probes[i].origin ) );
		AppendArray( out, *probes[i].runs );
		AppendArray( out, *probes[i].results );
	}
}

/*
====================
idAcousticWaves::Read

	A damaged file must not crash the game, so every index in it is checked
====================
*/
bool idAcousticWaves::Read( const byte *data, int size ) {
	Clear();
	waveReader_t r;
	r.data = data;
	r.left = size;
	r.failed = false;

	int id = 0;
	int version = 0;
	int numProbes = 0;
	Take( r, &id, sizeof( id ) );
	Take( r, &version, sizeof( version ) );
	if ( id != WAVE_FILE_ID || version != WAVE_FILE_VERSION ) {
		return false;
	}
	Take( r, &origin, sizeof( origin ) );
	Take( r, dims, sizeof( dims ) );
	Take( r, &bakeSeconds, sizeof( bakeSeconds ) );
	TakeArray( r, rowStart );
	TakeArray( r, rows );
	TakeArray( r, spots );
	Take( r, &numProbes, sizeof( numProbes ) );
	bool ok = !r.failed && numProbes >= 0 && numProbes < 1000000;
	for ( int i = 0; i < 3; i++ ) {
		ok = ok && dims[i] > 0 && dims[i] < 4096;
	}
	ok = ok && rowStart.Num() == dims[1] * dims[2] + 1;
	for ( int i = 0; ok && i < rowStart.Num(); i++ ) {
		ok = rowStart[i] >= ( i ? rowStart[i - 1] : 0 ) && rowStart[i] <= rows.Num();
	}
	for ( int i = 0; ok && i < rows.Num(); i++ ) {
		ok = rows[i].num >= 0 && rows[i].firstCell >= 0 && rows[i].firstCell <= spots.Num() - rows[i].num;
	}
	for ( int i = 0; ok && i < numProbes; i++ ) {
		waveProbe_t &probe = probes.Alloc();
		probe.runs = new idAcousticArray<waveRun_t>;
		probe.results = new idAcousticArray<waveCell_t>;
		Take( r, &probe.origin, sizeof( probe.origin ) );
		TakeArray( r, *probe.runs );
		TakeArray( r, *probe.results );
		ok = !r.failed;
		for ( int j = 0; ok && j < probe.runs->Num(); j++ ) {
			const waveRun_t &run = ( *probe.runs )[j];
			ok = run.firstResult >= ( j ? ( *probe.runs )[j - 1].firstResult : 0 ) && run.firstResult <= probe.results->Num();
		}
	}
	if ( !ok ) {
		Clear();
	}
	return ok;
}

/*
===============================================================================

	idAcousticWaveBaker

===============================================================================
*/

/*
====================
idAcousticWaveBaker::idAcousticWaveBaker
====================
*/
idAcousticWaveBaker::idAcousticWaveBaker( void ) {
	error = "";
	scene = NULL;
	waves = NULL;
	quit = NULL;
	numFine = 0;
	reference = 1.0f;
	memset( fineDims, 0, sizeof( fineDims ) );
	memset( blockDims, 0, sizeof( blockDims ) );
}

/*
====================
idAcousticWaveBaker::~idAcousticWaveBaker
====================
*/
idAcousticWaveBaker::~idAcousticWaveBaker( void ) {
	FreeBlocks();
}

/*
====================
idAcousticWaveBaker::FreeBlocks
====================
*/
void idAcousticWaveBaker::FreeBlocks( void ) {
	for ( int i = 0; i < blocks.Num(); i++ ) {
		free( blocks[i] );
	}
	blocks.Free();
}

/*
====================
idAcousticWaveBaker::Fine

	Most of a level's box is solid, so only the blocks with air in them exist
====================
*/
waveFine_t *idAcousticWaveBaker::Fine( int x, int y, int z, bool add ) {
	if ( x < 0 || y < 0 || z < 0 || x >= fineDims[0] || y >= fineDims[1] || z >= fineDims[2] ) {
		return NULL;
	}
	waveFine_t *&block = blocks[( ( z / WAVE_BLOCK ) * blockDims[1] + y / WAVE_BLOCK ) * blockDims[0] + x / WAVE_BLOCK];
	if ( !block ) {
		if ( !add ) {
			return NULL;
		}
		block = (waveFine_t *)calloc( WAVE_BLOCK * WAVE_BLOCK * WAVE_BLOCK, sizeof( waveFine_t ) );
		if ( !block ) {
			abort();
		}
	}
	return block + ( ( z % WAVE_BLOCK ) * WAVE_BLOCK + y % WAVE_BLOCK ) * WAVE_BLOCK + x % WAVE_BLOCK;
}

/*
====================
idAcousticWaveBaker::Fine

	NULL when no sound can be there
====================
*/
const waveFine_t *idAcousticWaveBaker::Fine( int x, int y, int z ) const {
	if ( x < 0 || y < 0 || z < 0 || x >= fineDims[0] || y >= fineDims[1] || z >= fineDims[2] ) {
		return NULL;
	}
	const waveFine_t *block = blocks[( ( z / WAVE_BLOCK ) * blockDims[1] + y / WAVE_BLOCK ) * blockDims[0] + x / WAVE_BLOCK];
	if ( !block ) {
		return NULL;
	}
	block += ( ( z % WAVE_BLOCK ) * WAVE_BLOCK + y % WAVE_BLOCK ) * WAVE_BLOCK + x % WAVE_BLOCK;
	return ( block->state & FINE_AIR ) ? block : NULL;
}

/*
====================
idAcousticWaveBaker::FineOrigin
====================
*/
idVec3 idAcousticWaveBaker::FineOrigin( int x, int y, int z ) const {
	return waves->origin + idVec3( x + 0.5f, y + 0.5f, z + 0.5f ) * WAVE_FINE_UNITS;
}

/*
====================
idAcousticWaveBaker::Prepare
====================
*/
bool idAcousticWaveBaker::Prepare( const idAcousticScene *_scene, waveInLevel_t inLevel, const void *inLevelData,
		const idVec3 *seeds, int numSeeds, idAcousticWaves *out, const volatile bool *_quit ) {
	scene = _scene;
	waves = out;
	quit = _quit;
	waves->Clear();
	FreeBlocks();

	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < scene->instances.Num(); i++ ) {
		bounds += scene->instances[i].bounds;
	}
	if ( bounds.IsCleared() ) {
		error = "there is no level";
		return false;
	}
	// not on whole units: a grid point exactly in a wall belongs to neither side of it
	waves->origin = bounds[0] - idVec3( 10.37f, 10.53f, 10.71f );
	for ( int i = 0; i < 3; i++ ) {
		waves->dims[i] = (int)( ( bounds[1][i] + 10.0f - waves->origin[i] ) / WAVE_CELL_UNITS ) + 1;
		if ( waves->dims[i] >= 4096 ) {
			error = "the level is too large";
			return false;
		}
		fineDims[i] = waves->dims[i] * WAVE_FINE_PER_CELL;
		blockDims[i] = ( fineDims[i] + WAVE_BLOCK - 1 ) / WAVE_BLOCK;
	}
	blocks.SetNum( blockDims[0] * blockDims[1] * blockDims[2] );
	memset( blocks.Ptr(), 0, blocks.Num() * sizeof( blocks[0] ) );

	if ( !Flood( inLevel, inLevelData, seeds, numSeeds ) ) {
		return false;
	}
	FindCells();
	LinkCells();
	PlaceProbes();
	reference = ReferenceEnergy();
	if ( !*quit && !waves->probes.Num() ) {
		error = "found no place to listen from";
		return false;
	}
	return !*quit;
}

/*
====================
idAcousticWaveBaker::Flood

	Fills the level with simulated points, starting at the seeds. Two neighbours are connected when nothing
	lies between them, so even the thinnest wall is tight, and no wall is thicker than it really is.
====================
*/
bool idAcousticWaveBaker::Flood( waveInLevel_t inLevel, const void *inLevelData, const idVec3 *seeds, int numSeeds ) {
	typedef struct {
		short x, y, z;
	} spot_t;
	idAcousticArray<spot_t> open;
	numFine = 0;
	for ( int i = 0; i < numSeeds; i++ ) {
		if ( !inLevel( inLevelData, seeds[i] ) ) {
			continue;
		}
		const idVec3 local = ( seeds[i] - waves->origin ) * ( 1.0f / WAVE_FINE_UNITS );
		spot_t s;
		s.x = (short)floorf( local.x );
		s.y = (short)floorf( local.y );
		s.z = (short)floorf( local.z );
		if ( !inLevel( inLevelData, FineOrigin( s.x, s.y, s.z ) ) || !scene->NothingBetween( seeds[i], FineOrigin( s.x, s.y, s.z ) ) ) {
			continue;
		}
		waveFine_t *fine = Fine( s.x, s.y, s.z, true );
		if ( fine && !( fine->state & FINE_AIR ) ) {
			fine->state |= FINE_AIR;
			open.Alloc() = s;
			numFine++;
		}
	}
	if ( !open.Num() ) {
		error = "found no open air in it";
		return false;
	}
	while ( open.Num() ) {
		if ( *quit ) {
			return false;
		}
		const spot_t s = open[open.Num() - 1];
		open.SetNum( open.Num() - 1 );
		waveFine_t *fine = Fine( s.x, s.y, s.z, true );
		const idVec3 here = FineOrigin( s.x, s.y, s.z );
		float loss = 0.0f;
		for ( int d = 0; d < 6; d++ ) {
			const int x = s.x + fineDirs[d][0];
			const int y = s.y + fineDirs[d][1];
			const int z = s.z + fineDirs[d][2];
			const idVec3 there = FineOrigin( x, y, z );
			bool clear;
			const waveFine_t *old = Fine( x, y, z );
			if ( old && ( old->state & FINE_DONE ) ) {
				clear = ( old->open & ( 1 << ( d ^ 1 ) ) ) != 0;
			} else {
				clear = inLevel( inLevelData, there ) && scene->NothingBetween( here, there ) && scene->NothingBetween( there, here );
			}
			waveFine_t *next = clear ? Fine( x, y, z, true ) : NULL;
			if ( next ) {
				fine->open |= 1 << d;
				if ( !( next->state & FINE_AIR ) ) {
					next->state |= FINE_AIR;
					spot_t &n = open.Alloc();
					n.x = (short)x;
					n.y = (short)y;
					n.z = (short)z;
					numFine++;
				}
				continue;
			}
			acousticHit_t hit;
			idVec3 dir( (float)fineDirs[d][0], (float)fineDirs[d][1], (float)fineDirs[d][2] );
			const int material = scene->Trace( here, dir, 0.0f, 1.5f * WAVE_FINE_UNITS, hit ) ? hit.material : ACOUSTIC_MAT_DEFAULT;
			const float reflect = sqrtf( 1.0f - AcousticAbsorption( material, ACOUSTIC_LOW ) );
			loss += ( 1.0f - reflect ) / ( 1.0f + reflect );
		}
		fine->loss = (unsigned short)Min( 65535.0f, loss * WAVE_LOSS_SCALE );
		fine->state |= FINE_DONE;
		if ( numFine > WAVE_MAX_FINE ) {
			error = "the level is too large";
			return false;
		}
	}
	return true;
}

/*
====================
idAcousticWaveBaker::FindCells

	The spot that stands for a cell is the one closest to its middle, preferably away from the walls
====================
*/
void idAcousticWaveBaker::FindCells( void ) {
	for ( int z = 0; z < waves->dims[2]; z++ ) {
		for ( int y = 0; y < waves->dims[1]; y++ ) {
			waves->rowStart.Alloc() = waves->rows.Num();
			int rowEnd = -1;
			for ( int x = 0; x < waves->dims[0]; x++ ) {
				int spot = -1;
				float best = FLT_MAX;
				for ( int i = 0; i < 64; i++ ) {
					const int fx = i & 3;
					const int fy = ( i >> 2 ) & 3;
					const int fz = i >> 4;
					const waveFine_t *fine = Fine( x * WAVE_FINE_PER_CELL + fx, y * WAVE_FINE_PER_CELL + fy, z * WAVE_FINE_PER_CELL + fz );
					if ( !fine ) {
						if ( i == 0 && !blocks[( ( z * WAVE_FINE_PER_CELL / WAVE_BLOCK ) * blockDims[1] + y * WAVE_FINE_PER_CELL / WAVE_BLOCK )
								* blockDims[0] + x * WAVE_FINE_PER_CELL / WAVE_BLOCK] ) {
							break;
						}
						continue;
					}
					const float score = Square( fx - 1.5f ) + Square( fy - 1.5f ) + Square( fz - 1.5f ) + ( fine->open == 63 ? 0.0f : 3.0f );
					if ( score < best ) {
						best = score;
						spot = i;
					}
				}
				if ( spot == -1 ) {
					continue;
				}
				const int cell = waves->spots.Num();
				if ( rowEnd != x ) {
					waveRow_t &row = waves->rows.Alloc();
					row.firstCell = cell;
					row.x = (short)x;
					row.num = 0;
				}
				waves->rows[waves->rows.Num() - 1].num++;
				rowEnd = x + 1;
				waves->spots.Alloc() = (byte)spot;
				cellPos.Alloc() = x;
				cellPos.Alloc() = y;
				cellPos.Alloc() = z;
			}
		}
	}
	waves->rowStart.Alloc() = waves->rows.Num();
}

/*
====================
idAcousticWaveBaker::LinkCells
====================
*/
void idAcousticWaveBaker::LinkCells( void ) {
	linkStart.Clear();
	links.Clear();
	for ( int cell = 0; cell < waves->NumCells() && !*quit; cell++ ) {
		linkStart.Alloc() = links.Num();
		const int *pos = &cellPos[cell * 3];
		const idVec3 here = waves->SpotOrigin( cell, pos[0], pos[1], pos[2] );
		for ( int i = 0; i < 27; i++ ) {
			const int x = pos[0] + i % 3 - 1;
			const int y = pos[1] + ( i / 3 ) % 3 - 1;
			const int z = pos[2] + i / 9 - 1;
			const int other = i == 13 ? -1 : waves->FindCell( x, y, z );
			if ( other == -1 ) {
				continue;
			}
			const idVec3 there = waves->SpotOrigin( other, x, y, z );
			if ( scene->NothingBetween( here, there ) && scene->NothingBetween( there, here ) ) {
				links.Alloc() = other;
			}
		}
	}
	linkStart.Alloc() = links.Num();
}

/*
====================
idAcousticWaveBaker::PlaceProbes

	Where a player's ears can be: 1.7 meters above a floor, or as high as there is room. A place becomes a
	listening point when no other one is close by and in sight.
====================
*/
void idAcousticWaveBaker::PlaceProbes( void ) {
	const int EARS = (int)( 1.7f / WAVE_FINE + 0.5f );
	const int CROUCHED = (int)( 0.9f / WAVE_FINE + 0.5f );
	const int WALL = (int)( 0.8f / WAVE_FINE + 0.5f );

	// in the open first: right at a wall every sound is louder than in the rest of the room
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int cell = 0; cell < waves->NumCells() && !*quit; cell++ ) {
			const int *pos = &cellPos[cell * 3];
			const int x = pos[0] * WAVE_FINE_PER_CELL + ( waves->spots[cell] & 3 );
			const int y = pos[1] * WAVE_FINE_PER_CELL + ( ( waves->spots[cell] >> 2 ) & 3 );
			for ( int i = 0; i < WAVE_FINE_PER_CELL; i++ ) {
				int z = pos[2] * WAVE_FINE_PER_CELL + i;
				const waveFine_t *fine = Fine( x, y, z );
				if ( !fine || ( fine->open & 16 ) ) {
					continue;		// not right above a floor
				}
				int up = 0;
				while ( up < EARS && ( fine->open & 32 ) && ( fine = Fine( x, y, z + 1 ) ) != NULL ) {
					z++;
					up++;
				}
				if ( up < CROUCHED ) {
					continue;
				}
				if ( pass == 0 && !( Fine( x - WALL, y, z ) && Fine( x + WALL, y, z ) && Fine( x, y - WALL, z ) && Fine( x, y + WALL, z ) ) ) {
					continue;
				}
				const idVec3 point = FineOrigin( x, y, z );
				bool covered = false;
				for ( int p = 0; p < waves->probes.Num() && !covered; p++ ) {
					const idVec3 offset = waves->probes[p].origin - point;
					covered = offset.LengthSqr() < Square( WAVE_PROBE_GAP * METERS_TO_DOOM ) && idMath::Fabs( offset.z ) < 1.5f * METERS_TO_DOOM
						&& scene->NothingBetween( point, waves->probes[p].origin );
				}
				if ( covered ) {
					continue;
				}
				waveProbe_t &probe = waves->probes.Alloc();
				probe.origin = point;
				probe.runs = new idAcousticArray<waveRun_t>;
				probe.results = new idAcousticArray<waveCell_t>;
			}
		}
	}
}

/*
====================
HeapUp
====================
*/
static void HeapUp( waveScratch_t &s, int i ) {
	const int cell = s.heap[i];
	while ( i > 0 ) {
		const int up = ( i - 1 ) >> 1;
		if ( s.dist[s.heap[up]] <= s.dist[cell] ) {
			break;
		}
		s.heap[i] = s.heap[up];
		s.heapPos[s.heap[i]] = i;
		i = up;
	}
	s.heap[i] = cell;
	s.heapPos[cell] = i;
}

/*
====================
HeapPop
====================
*/
static int HeapPop( waveScratch_t &s ) {
	const int top = s.heap[0];
	const int cell = s.heap[s.heap.Num() - 1];
	s.heap.SetNum( s.heap.Num() - 1 );
	const int num = s.heap.Num();
	if ( num ) {
		int i = 0;
		while ( 1 ) {
			int down = i * 2 + 1;
			if ( down >= num ) {
				break;
			}
			if ( down + 1 < num && s.dist[s.heap[down + 1]] < s.dist[s.heap[down]] ) {
				down++;
			}
			if ( s.dist[s.heap[down]] >= s.dist[cell] ) {
				break;
			}
			s.heap[i] = s.heap[down];
			s.heapPos[s.heap[i]] = i;
			i = down;
		}
		s.heap[i] = cell;
		s.heapPos[cell] = i;
	}
	return top;
}

/*
====================
idAcousticWaveBaker::FindWays

	The shortest way from the listening point to every cell, as lines from corner to corner: Dijkstra's
	algorithm, but a cell's way skips the last corner whenever the one before is in sight (Theta*, Nash and
	others 2007). It says when the sound arrives and from where.
====================
*/
void idAcousticWaveBaker::FindWays( int probe, waveScratch_t &s ) const {
	const int numCells = waves->NumCells();
	const idVec3 start = waves->probes[probe].origin;
	s.dist.SetNum( numCells );
	s.parent.SetNum( numCells );
	s.firstDir.SetNum( numCells );
	s.done.SetNum( numCells );
	s.heapPos.SetNum( numCells );
	s.reached.Clear();
	s.heap.Clear();
	for ( int i = 0; i < numCells; i++ ) {
		s.dist[i] = FLT_MAX;
		s.parent[i] = -1;
		s.done[i] = 0;
	}

	const idVec3 local = ( start - waves->origin ) * ( 1.0f / WAVE_CELL_UNITS );
	for ( int i = 0; i < 27; i++ ) {
		const int x = (int)local.x + i % 3 - 1;
		const int y = (int)local.y + ( i / 3 ) % 3 - 1;
		const int z = (int)local.z + i / 9 - 1;
		const int cell = waves->FindCell( x, y, z );
		if ( cell == -1 ) {
			continue;
		}
		const idVec3 spot = waves->SpotOrigin( cell, x, y, z );
		if ( !scene->NothingBetween( start, spot ) ) {
			continue;
		}
		s.dist[cell] = ( spot - start ).Length();
		s.firstDir[cell] = ( spot - start ) * ( 1.0f / Max( 0.01f, s.dist[cell] ) );
		s.heap.Alloc() = cell;
		HeapUp( s, s.heap.Num() - 1 );
	}

	const float reach = WAVE_REACH * METERS_TO_DOOM;
	while ( s.heap.Num() ) {
		const int cell = HeapPop( s );
		if ( s.dist[cell] > reach ) {
			break;
		}
		s.done[cell] = 1;
		s.reached.Alloc() = cell;
		const int *pos = &cellPos[cell * 3];
		const idVec3 here = waves->SpotOrigin( cell, pos[0], pos[1], pos[2] );
		const int corner = s.parent[cell];		// -1: the listening point itself
		const int *cornerPos = corner == -1 ? NULL : &cellPos[corner * 3];
		const idVec3 cornerSpot = corner == -1 ? start : waves->SpotOrigin( corner, cornerPos[0], cornerPos[1], cornerPos[2] );
		const float cornerDist = corner == -1 ? 0.0f : s.dist[corner];

		for ( int i = linkStart[cell]; i < linkStart[cell + 1]; i++ ) {
			const int next = links[i];
			if ( s.done[next] ) {
				continue;
			}
			const int *nextPos = &cellPos[next * 3];
			const idVec3 there = waves->SpotOrigin( next, nextPos[0], nextPos[1], nextPos[2] );
			const float direct = ( there - cornerSpot ).Length();
			if ( cornerDist + direct >= s.dist[next] ) {
				continue;		// the way over this cell is even longer
			}
			float dist = cornerDist + direct;
			int parent = corner;
			if ( !scene->NothingBetween( cornerSpot, there ) ) {
				dist = s.dist[cell] + ( there - here ).Length();
				parent = cell;
				if ( dist >= s.dist[next] ) {
					continue;
				}
			}
			const bool known = s.dist[next] < FLT_MAX;
			s.dist[next] = dist;
			s.parent[next] = parent;
			if ( parent == -1 ) {
				s.firstDir[next] = ( there - start ) * ( 1.0f / Max( 0.01f, dist ) );
			} else {
				s.firstDir[next] = s.firstDir[parent];
			}
			if ( !known ) {
				s.heap.Alloc() = next;
				HeapUp( s, s.heap.Num() - 1 );
			} else {
				HeapUp( s, s.heapPos[next] );
			}
		}
	}
	// what is still in the heap lies out of reach
	for ( int i = 0; i < s.heap.Num(); i++ ) {
		s.dist[s.heap[i]] = FLT_MAX;
	}
}

/*
====================
StepSpan

	One time step for neighbours along x that have air all around. after comes in as the pressure before now.
	The plain version is the last loop.
====================
*/
static void StepSpan( float *after, const float *now, int num, int row, int slice ) {
	int i = 0;
#if WAVE_SSE2
	const __m128 third = _mm_set1_ps( WAVE_COURANT2 );
	for ( ; i + 4 <= num; i += 4 ) {
		const float *p = now + i;
		__m128 sum = _mm_add_ps( _mm_loadu_ps( p - 1 ), _mm_loadu_ps( p + 1 ) );
		sum = _mm_add_ps( sum, _mm_add_ps( _mm_loadu_ps( p - row ), _mm_loadu_ps( p + row ) ) );
		sum = _mm_add_ps( sum, _mm_add_ps( _mm_loadu_ps( p - slice ), _mm_loadu_ps( p + slice ) ) );
		_mm_storeu_ps( after + i, _mm_sub_ps( _mm_mul_ps( sum, third ), _mm_loadu_ps( after + i ) ) );
	}
#endif
	for ( ; i < num; i++ ) {
		const float *p = now + i;
		// ( 2 - 6 / 3 ) * p is gone at the stability limit
		after[i] = ( p[-1] + p[1] + p[-row] + p[row] + p[-slice] + p[slice] ) * WAVE_COURANT2 - after[i];
	}
}

/*
====================
StepWalls
====================
*/
static void StepWalls( float *after, const float *now, const waveWall_t *walls, int num, int row, int slice, int step ) {
	const int neighbour[6] = { -1, 1, -row, row, -slice, slice };
	for ( int i = 0; i < num; i++ ) {
		const waveWall_t &w = walls[i];
		if ( w.firstStep > step ) {
			continue;
		}
		const float *p = now + w.index;
		float sum = 0.0f;
		for ( int d = 0; d < 6; d++ ) {
			if ( w.open & ( 1 << d ) ) {
				sum += p[neighbour[d]];
			}
		}
		after[w.index] = w.keep * p[0] + w.around * sum - w.before * after[w.index];
	}
}

/*
====================
SetWall
====================
*/
static void SetWall( waveWall_t &w, int index, int open, float loss ) {
	int numOpen = 0;
	for ( int d = 0; d < 6; d++ ) {
		numOpen += ( open >> d ) & 1;
	}
	const float half = 0.5f * sqrtf( WAVE_COURANT2 ) * loss;
	w.index = index;
	w.open = open;
	w.keep = ( 2.0f - numOpen * WAVE_COURANT2 ) / ( 1.0f + half );
	w.around = WAVE_COURANT2 / ( 1.0f + half );
	w.before = ( 1.0f - half ) / ( 1.0f + half );
}

/*
====================
idAcousticWaveBaker::ReferenceEnergy
====================
*/
float idAcousticWaveBaker::ReferenceEnergy( void ) {
	const int SIZE = 74;
	const int MIDDLE = SIZE / 2;
	const int DIST = 10;			// 2 meters; the walls are far enough away for their echo to come too late
	const int row = SIZE;
	const int slice = SIZE * SIZE;
	float *now = (float *)calloc( SIZE * SIZE * SIZE, sizeof( float ) );
	float *after = (float *)calloc( SIZE * SIZE * SIZE, sizeof( float ) );
	if ( !now || !after ) {
		abort();
	}
	const int source = MIDDLE * ( 1 + row + slice );
	const int steps = PulseSteps() + (int)( DIST * 1.7320508f ) + 6;
	double energy = 0.0;
	for ( int step = 0; step < steps; step++ ) {
		for ( int z = 1; z < SIZE - 1; z++ ) {
			for ( int y = 1; y < SIZE - 1; y++ ) {
				const int index = z * slice + y * row + 1;
				StepSpan( after + index, now + index, SIZE - 2, row, slice );
			}
		}
		after[source] += Pulse( step );
		float *t = now;
		now = after;
		after = t;
		energy += Square( now[source + DIST] ) + Square( now[source + DIST * row] ) + Square( now[source + DIST * slice] );
	}
	free( now );
	free( after );
	return (float)( energy / 3.0 * Square( DIST * WAVE_FINE ) );
}

/*
====================
idAcousticWaveBaker::BakeProbe
====================
*/
void idAcousticWaveBaker::BakeProbe( int probe, waveScratch_t &s ) const {
	FindWays( probe, s );
	if ( !s.reached.Num() ) {
		return;
	}

	// The box around everything in reach, with a border of one point that always stays zero. Cells at the edge
	// of the reach continue into nothing, which swallows the sound.
	int mins[3] = { 1 << 30, 1 << 30, 1 << 30 };
	int maxs[3] = { -1, -1, -1 };
	for ( int i = 0; i < s.reached.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			mins[j] = Min( mins[j], cellPos[s.reached[i] * 3 + j] );
			maxs[j] = Max( maxs[j], cellPos[s.reached[i] * 3 + j] );
		}
	}
	int size[3];
	int base[3];
	for ( int j = 0; j < 3; j++ ) {
		base[j] = mins[j] * WAVE_FINE_PER_CELL - 1;
		size[j] = ( maxs[j] - mins[j] + 1 ) * WAVE_FINE_PER_CELL + 2;
	}
	const int row = size[0];
	const int slice = size[0] * size[1];
	const size_t total = (size_t)slice * size[2];
	float *now = (float *)calloc( total, sizeof( float ) );
	float *after = (float *)calloc( total, sizeof( float ) );
	if ( !now || !after ) {
		abort();
	}

	s.spans.Clear();
	s.walls.Clear();
	const idVec3 local = ( waves->probes[probe].origin - waves->origin ) * ( 1.0f / WAVE_FINE_UNITS );
	const int sourcePos[3] = { (int)local.x - base[0], (int)local.y - base[1], (int)local.z - base[2] };
	const int source = sourcePos[2] * slice + sourcePos[1] * row + sourcePos[0];
	for ( int z = 1; z < size[2] - 1; z++ ) {
		for ( int y = 1; y < size[1] - 1; y++ ) {
			for ( int cx = 0; cx < ( size[0] - 2 ) / WAVE_FINE_PER_CELL; cx++ ) {
				const int cell = waves->FindCell( mins[0] + cx, ( base[1] + y ) / WAVE_FINE_PER_CELL, ( base[2] + z ) / WAVE_FINE_PER_CELL );
				if ( cell == -1 ) {
					continue;
				}
				for ( int i = 0; i < WAVE_FINE_PER_CELL; i++ ) {
					const int x = 1 + cx * WAVE_FINE_PER_CELL + i;
					const waveFine_t *fine = Fine( base[0] + x, base[1] + y, base[2] + z );
					if ( !fine ) {
						continue;
					}
					const int index = z * slice + y * row + x;
					// the front moves one point per sqrt( 3 ) steps; what the grid sends ahead of it is next to nothing
					const int firstStep = (int)( sqrtf( Square( (float)( x - sourcePos[0] ) ) + Square( (float)( y - sourcePos[1] ) )
						+ Square( (float)( z - sourcePos[2] ) ) ) * 1.7320508f ) - 8;
					int open = fine->open;
					float loss = fine->loss * ( 1.0f / WAVE_LOSS_SCALE );
					const int edge[6] = { x == 1, x == size[0] - 2, y == 1, y == size[1] - 2, z == 1, z == size[2] - 2 };
					for ( int d = 0; d < 6; d++ ) {
						if ( edge[d] && ( open & ( 1 << d ) ) ) {
							open &= ~( 1 << d );
							loss += 1.0f;
						}
					}
					if ( open != 63 ) {
						waveWall_t &wall = s.walls.Alloc();
						SetWall( wall, index, open, loss );
						wall.firstStep = firstStep;
					} else if ( s.spans.Num() && s.spans[s.spans.Num() - 1].index + s.spans[s.spans.Num() - 1].num == index ) {
						s.spans[s.spans.Num() - 1].num++;
						s.spans[s.spans.Num() - 1].firstStep = Min( s.spans[s.spans.Num() - 1].firstStep, firstStep );
					} else {
						waveSpan_t &span = s.spans.Alloc();
						span.index = index;
						span.num = 1;
						span.firstStep = firstStep;
					}
				}
			}
		}
	}

	s.ears.Clear();
	const int window = PulseSteps() + (int)( WAVE_WINDOW / WAVE_STEP );
	int numSteps = 0;
	for ( int i = 0; i < s.reached.Num(); i++ ) {
		const int cell = s.reached[i];
		const int *pos = &cellPos[cell * 3];
		const int spot = waves->spots[cell];
		const int x = pos[0] * WAVE_FINE_PER_CELL + ( spot & 3 );
		const int y = pos[1] * WAVE_FINE_PER_CELL + ( ( spot >> 2 ) & 3 );
		const int z = pos[2] * WAVE_FINE_PER_CELL + ( spot >> 4 );
		const int open = Fine( x, y, z )->open;
		waveEar_t &ear = s.ears.Alloc();
		ear.cell = cell;
		ear.index[0] = ( z - base[2] ) * slice + ( y - base[1] ) * row + x - base[0];
		ear.num = 1;
		const int neighbour[6] = { -1, 1, -row, row, -slice, slice };
		for ( int d = 0; d < 6; d++ ) {
			if ( open & ( 1 << d ) ) {
				ear.index[ear.num++] = ear.index[0] + neighbour[d];
			}
		}
		// the ways are a bit longer than the real ones, so listen a bit earlier
		ear.firstStep = Max( 0, (int)( s.dist[cell] * DOOM_TO_METERS * 0.93f / ( WAVE_SPEED * WAVE_STEP ) ) - 4 );
		ear.lastStep = ear.firstStep + window;
		ear.energy = 0.0;
		numSteps = Max( numSteps, ear.lastStep + 1 );
	}

	double numUpdates = 0.0;
	int firstEar = 0;
	for ( int step = 0; step < numSteps && !*quit; step++ ) {
		for ( int i = 0; i < s.spans.Num(); i++ ) {
			if ( s.spans[i].firstStep <= step ) {
				StepSpan( after + s.spans[i].index, now + s.spans[i].index, s.spans[i].num, row, slice );
				numUpdates += s.spans[i].num;
			}
		}
		StepWalls( after, now, s.walls.Ptr(), s.walls.Num(), row, slice, step );
		if ( step <= PulseSteps() ) {
			after[source] += Pulse( step );
		}
		float *t = now;
		now = after;
		after = t;
		// they are sorted by distance
		while ( firstEar < s.ears.Num() && s.ears[firstEar].lastStep < step ) {
			firstEar++;
		}
		for ( int i = firstEar; i < s.ears.Num() && s.ears[i].firstStep <= step; i++ ) {
			waveEar_t &ear = s.ears[i];
			float sum = 0.0f;
			for ( int j = 0; j < ear.num; j++ ) {
				sum += Square( now[ear.index[j]] );
			}
			ear.energy += sum / ear.num;
		}
	}
	s.updates += numUpdates;
	free( now );
	free( after );

	// The game's volumes stand for a sound in sight, so that is what the results compare with, not free air: in a
	// room the walls' reflections make up most of a low sound. They are the same everywhere in it, while what
	// comes straight falls with the square of the distance, so together they are 1 + echo * distance ^ 2.
	// echo is found by halving, so that the cells in sight are at 0 dB on average.
	double meanLog = 0.0;
	float sight = 0.0f;
	s.sights.Clear();
	for ( int i = 0; i < s.ears.Num(); i++ ) {
		waveEar_t &ear = s.ears[i];
		const float meters = s.dist[ear.cell] * DOOM_TO_METERS;
		ear.energy *= Square( meters ) / reference;
		if ( s.parent[ear.cell] == -1 && meters > 1.2f ) {
			meanLog += log( Max( 1e-4, ear.energy ) );
			sight = Max( sight, meters );
			s.sights.Alloc() = Square( meters );
		}
	}
	double echo = 0.0;
	if ( meanLog > 0.0 ) {
		double most = 10.0;
		for ( int step = 0; step < 24; step++ ) {
			const double tried = ( echo + most ) * 0.5;
			double sum = 0.0;
			for ( int i = 0; i < s.sights.Num(); i++ ) {
				sum += log( 1.0 + tried * s.sights[i] );
			}
			if ( sum < meanLog ) {
				echo = tried;
			} else {
				most = tried;
			}
		}
	}

	// back into the order of the cells
	for ( int i = 0; i < s.ears.Num(); i++ ) {
		s.parent[s.ears[i].cell] = i;
	}
	idAcousticArray<waveRun_t> &runs = *waves->probes[probe].runs;
	idAcousticArray<waveCell_t> &results = *waves->probes[probe].results;
	results.Reserve( s.ears.Num() );
	int lastCell = -2;
	for ( int cell = 0; cell < waves->NumCells(); cell++ ) {
		if ( !s.done[cell] ) {
			continue;
		}
		const waveEar_t &ear = s.ears[s.parent[cell]];
		if ( cell != lastCell + 1 ) {
			waveRun_t &run = runs.Alloc();
			run.firstCell = cell;
			run.firstResult = results.Num();
		}
		lastCell = cell;
		const float meters = s.dist[cell] * DOOM_TO_METERS;
		waveCell_t &result = results.Alloc();
		// right at the source the grid is too coarse to say anything
		result.level = EnergyToWaveLevel( meters < 1.2f ? 1.0 : ear.energy / ( 1.0 + echo * Square( Min( meters, sight ) ) ) );
		result.dist = (byte)idMath::ClampInt( 0, 255, (int)( meters / WAVE_DIST + 0.5f ) );
		WaveEncodeDir( s.firstDir[cell], result.dir );
	}
}
