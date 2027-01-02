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

#include "sys/sys_sdl.h"
#include "sys/sys_public.h"
#include "idlib/MapFile.h"
#include "idlib/hashing/CRC32.h"
#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/FileSystem.h"
#include "framework/miniz/miniz.h"
#include "renderer/ModelManager.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "sound/snd_local.h"
#include "sound/snd_wavebake.h"

// Costs nothing at 0. At 1 it rebuilds a model of up to WAVE_MAX_DOTS dots every frame.
static idCVar s_showWaves( "s_showWaves", "0", CVAR_SOUND | CVAR_INTEGER,
	"debug view: 1 = every sound spreads through the level as a cloud of dots, red is loud and blue is quiet; 2 = also lines along its way to you", 0, 2 );
static idCVar s_showWavesSpeed( "s_showWavesSpeed", "8", CVAR_SOUND | CVAR_FLOAT,
	"debug view: how fast the sounds spread, in meters per second (343 is real)", 0.5f, 343.0f );
static idCVar s_wavesBakeThreads( "s_wavesBakeThreads", "0", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE,
	"processor cores that bakeSoundWaves uses, 0 = all but two", 0, 64 );

static const int	WAVE_MAX_DOTS		= 4000;
static const int	WAVE_MAX_THREADS	= 64;
static const char *	WAVE_VIEW_MATERIAL	= "_soundWaves";

#if !defined( ID_DEDICATED ) && ( SDL_VERSION_ATLEAST( 3, 0, 0 ) || SDL_VERSION_ATLEAST( 2, 0, 9 ) )
	#define WAVE_HAVE_THREADS 1
#else
	#define WAVE_HAVE_THREADS 0
#endif

#if WAVE_HAVE_THREADS
#if SDL_VERSION_ATLEAST( 3, 0, 0 )
typedef SDL_AtomicInt	waveAtomic_t;
#define WaveAtomicSet	SDL_SetAtomicInt
#define WaveAtomicGet	SDL_GetAtomicInt
typedef SDL_Mutex		waveMutex_t;
#define WaveCores		SDL_GetNumLogicalCPUCores
#define WaveLowPriority()	SDL_SetCurrentThreadPriority( SDL_THREAD_PRIORITY_LOW )
#else
typedef SDL_atomic_t	waveAtomic_t;
#define WaveAtomicSet	SDL_AtomicSet
#define WaveAtomicGet	SDL_AtomicGet
typedef SDL_mutex		waveMutex_t;
#define WaveCores		SDL_GetCPUCount
#define WaveLowPriority()	SDL_SetThreadPriority( SDL_THREAD_PRIORITY_LOW )
#endif
#endif

/*
===============================================================================

	idSoundWaveBake

	One baking. It works on copies of everything, so the level may end and the models may be reloaded.

===============================================================================
*/
class idSoundWaveBake {
public:
	idStr					fileName;
	int						levelHash;
	idList<idAcousticMesh *>	meshes;
	idAcousticScene			scene;
	idList<areaNode_t>		areaNodes;
	idList<idVec3>			seeds;
	idAcousticWaveBaker		baker;
	idAcousticWaves *		waves;
	volatile bool			quit;
	int						startTime;
	int						printedPercent;

							idSoundWaveBake( void );
							~idSoundWaveBake( void );

	void					Start( int numThreads );
	bool					IsDone( void );
	int						Percent( void );
	bool					Failed( void ) const { return failed; }

private:
	void *					threads[WAVE_MAX_THREADS];
	int						numThreads;
	void *					lock;
	bool					prepared;		// all of these under the lock
	bool					failed;
	int						nextProbe;
	int						numDone;
	int						numRunning;

	static bool				InLevel( const void *data, const idVec3 &point );
	static int				ThreadMain( void *data );
	void					Work( bool first );
};

/*
====================
idSoundWaveBake::idSoundWaveBake
====================
*/
idSoundWaveBake::idSoundWaveBake( void ) {
	levelHash = 0;
	waves = new idAcousticWaves;
	quit = false;
	startTime = 0;
	printedPercent = 0;
	numThreads = 0;
	lock = NULL;
	prepared = false;
	failed = false;
	nextProbe = 0;
	numDone = 0;
	numRunning = 0;
}

/*
====================
idSoundWaveBake::~idSoundWaveBake
====================
*/
idSoundWaveBake::~idSoundWaveBake( void ) {
	quit = true;
#if WAVE_HAVE_THREADS
	for ( int i = 0; i < numThreads; i++ ) {
		SDL_WaitThread( (SDL_Thread *)threads[i], NULL );
	}
	if ( lock ) {
		SDL_DestroyMutex( (waveMutex_t *)lock );
	}
#endif
	meshes.DeleteContents( true );
	delete waves;
}

/*
====================
idSoundWaveBake::InLevel

	idRenderWorldLocal::PointInArea on a copy of the level's tree
====================
*/
bool idSoundWaveBake::InLevel( const void *data, const idVec3 &point ) {
	const idList<areaNode_t> &nodes = ( (const idSoundWaveBake *)data )->areaNodes;
	int nodeNum = 0;
	while ( 1 ) {
		const areaNode_t &node = nodes[nodeNum];
		nodeNum = node.children[point * node.plane.Normal() + node.plane[3] > 0.0f ? 0 : 1];
		if ( nodeNum <= 0 ) {
			return nodeNum < 0;
		}
	}
}

/*
====================
idSoundWaveBake::Work
====================
*/
void idSoundWaveBake::Work( bool first ) {
#if WAVE_HAVE_THREADS
	WaveLowPriority();
	if ( first ) {
		const bool ok = baker.Prepare( &scene, InLevel, this, seeds.Ptr(), seeds.Num(), waves, &quit );
		SDL_LockMutex( (waveMutex_t *)lock );
		prepared = true;
		failed = !ok;
		SDL_UnlockMutex( (waveMutex_t *)lock );
	}
	waveScratch_t scratch;
	scratch.updates = 0.0;
	while ( !quit ) {
		SDL_LockMutex( (waveMutex_t *)lock );
		const bool ready = prepared;
		const bool stop = failed || ( ready && nextProbe >= waves->probes.Num() );
		const int probe = ready && !stop ? nextProbe++ : -1;
		SDL_UnlockMutex( (waveMutex_t *)lock );
		if ( stop ) {
			break;
		}
		if ( probe == -1 ) {
			SDL_Delay( 20 );
			continue;
		}
		baker.BakeProbe( probe, scratch );
		SDL_LockMutex( (waveMutex_t *)lock );
		numDone++;
		SDL_UnlockMutex( (waveMutex_t *)lock );
	}
	SDL_LockMutex( (waveMutex_t *)lock );
	numRunning--;
	SDL_UnlockMutex( (waveMutex_t *)lock );
#endif
}

/*
====================
idSoundWaveBake::ThreadMain
====================
*/
int idSoundWaveBake::ThreadMain( void *data ) {
	idSoundWaveBake *self = (idSoundWaveBake *)data;
#if WAVE_HAVE_THREADS
	SDL_LockMutex( (waveMutex_t *)self->lock );
	const bool first = self->numRunning++ == 0;
	SDL_UnlockMutex( (waveMutex_t *)self->lock );
	self->Work( first );
#endif
	return 0;
}

/*
====================
idSoundWaveBake::Start
====================
*/
void idSoundWaveBake::Start( int wantedThreads ) {
	startTime = Sys_Milliseconds();
#if WAVE_HAVE_THREADS
	if ( wantedThreads <= 0 ) {
		wantedThreads = WaveCores() - 2;
	}
	wantedThreads = idMath::ClampInt( 1, WAVE_MAX_THREADS, wantedThreads );
	lock = SDL_CreateMutex();
	if ( lock ) {
		// none may think it is the last one before all have started
		SDL_LockMutex( (waveMutex_t *)lock );
		for ( int i = 0; i < wantedThreads; i++ ) {
			threads[numThreads] = SDL_CreateThread( ThreadMain, "soundWaveBake", this );
			if ( threads[numThreads] ) {
				numThreads++;
			}
		}
		SDL_UnlockMutex( (waveMutex_t *)lock );
	}
#endif
	if ( !numThreads ) {
		failed = true;
		baker.error = "couldn't start a thread";
	}
}

/*
====================
idSoundWaveBake::IsDone
====================
*/
bool idSoundWaveBake::IsDone( void ) {
	bool done = failed;
#if WAVE_HAVE_THREADS
	if ( numThreads ) {
		SDL_LockMutex( (waveMutex_t *)lock );
		done = prepared && numRunning == 0;
		SDL_UnlockMutex( (waveMutex_t *)lock );
	}
#endif
	return done;
}

/*
====================
idSoundWaveBake::Percent
====================
*/
int idSoundWaveBake::Percent( void ) {
	int percent = 0;
#if WAVE_HAVE_THREADS
	if ( numThreads ) {
		SDL_LockMutex( (waveMutex_t *)lock );
		if ( prepared && !failed ) {
			percent = numDone * 100 / Max( 1, waves->probes.Num() );
		}
		SDL_UnlockMutex( (waveMutex_t *)lock );
	}
#endif
	return percent;
}

/*
===============================================================================

	idSoundWaves

===============================================================================
*/

/*
====================
idSoundWaves::idSoundWaves
====================
*/
idSoundWaves::idSoundWaves( void ) {
	waves = NULL;
	load = NULL;
	bake = NULL;
	memset( (void *)fronts, 0, sizeof( fronts ) );
	viewModel = NULL;
	viewDef = -1;
	viewWorld = NULL;
	viewTime = -1;
}

/*
====================
idSoundWaves::~idSoundWaves
====================
*/
idSoundWaves::~idSoundWaves( void ) {
	Free();
}

/*
====================
idSoundWaves::FileName
====================
*/
idStr idSoundWaves::FileName( const idRenderWorldLocal *rw ) {
	idStr name = rw->mapName;
	name.SetFileExtension( ".waves" );
	return name;
}

/*
====================
idSoundWaves::LevelHash

	Tells an edited level from the one that was baked. The tree of its areas changes with every wall that
	moves, but not with a texture or model pack.
====================
*/
int idSoundWaves::LevelHash( const idRenderWorldLocal *rw ) {
	if ( !rw->areaNodes ) {
		return 0;
	}
	unsigned int crc;
	CRC32_InitChecksum( crc );
	for ( int i = 0; i < rw->numAreaNodes; i++ ) {
		const areaNode_t &node = rw->areaNodes[i];
		CRC32_UpdateChecksum( crc, &node.plane, sizeof( node.plane ) );
		CRC32_UpdateChecksum( crc, node.children, sizeof( node.children ) );
	}
	CRC32_FinishChecksum( crc );
	return (int)crc;
}

/*
===============================================================================

	idSoundWaveLoad

	Reads and unpacks a level's waves on a thread of its own. They are large, and the game would stand still
	for half a second right after the loading screen otherwise.

===============================================================================
*/
class idSoundWaveLoad {
public:
	idStr					fileName;
	idFile *				file;			// opened and closed by the main thread
	int						packedSize;
	int						size;
	idAcousticWaves *		waves;			// NULL when the file is damaged

							idSoundWaveLoad( idFile *_file, const char *_fileName );
							~idSoundWaveLoad( void );

	void					Start( void );
	bool					IsDone( void );

private:
	void *					thread;
#if WAVE_HAVE_THREADS
	waveAtomic_t			done;
#endif

	static int				ThreadMain( void *data );
	void					Work( void );
};

/*
====================
idSoundWaves::Free

	The render world is about to lose all its entities or already has, so the view must not touch it any more.
	Defined after idSoundWaveLoad so that deleting a running loader waits for its thread and closes the file.
====================
*/
void idSoundWaves::Free( void ) {
	StopBake();
	delete load;
	load = NULL;
	delete waves;
	waves = NULL;
	viewWorld = NULL;
	viewDef = -1;
	viewTime = -1;
	memset( (void *)fronts, 0, sizeof( fronts ) );
}

/*
====================
idSoundWaveLoad::idSoundWaveLoad
====================
*/
idSoundWaveLoad::idSoundWaveLoad( idFile *_file, const char *_fileName ) {
	fileName = _fileName;
	file = _file;
	packedSize = 0;
	size = 0;
	waves = NULL;
	thread = NULL;
#if WAVE_HAVE_THREADS
	WaveAtomicSet( &done, 0 );
#endif
}

/*
====================
idSoundWaveLoad::~idSoundWaveLoad
====================
*/
idSoundWaveLoad::~idSoundWaveLoad( void ) {
#if WAVE_HAVE_THREADS
	if ( thread ) {
		SDL_WaitThread( (SDL_Thread *)thread, NULL );
	}
#endif
	fileSystem->CloseFile( file );
	delete waves;
}

/*
====================
idSoundWaveLoad::Start
====================
*/
void idSoundWaveLoad::Start( void ) {
#if WAVE_HAVE_THREADS
	thread = SDL_CreateThread( ThreadMain, "soundWaveLoad", this );
#endif
	if ( !thread ) {
		Work();
	}
}

/*
====================
idSoundWaveLoad::IsDone
====================
*/
bool idSoundWaveLoad::IsDone( void ) {
#if WAVE_HAVE_THREADS
	return !thread || WaveAtomicGet( &done ) != 0;
#else
	return true;
#endif
}

/*
====================
idSoundWaveLoad::ThreadMain
====================
*/
int idSoundWaveLoad::ThreadMain( void *data ) {
#if WAVE_HAVE_THREADS
	idSoundWaveLoad *load = (idSoundWaveLoad *)data;
	load->Work();
	WaveAtomicSet( &load->done, 1 );
#endif
	return 0;
}

/*
====================
idSoundWaveLoad::Work
====================
*/
void idSoundWaveLoad::Work( void ) {
	idAcousticArray<byte> packed;
	idAcousticArray<byte> data;
	packed.SetNum( packedSize );
	data.SetNum( size );
	mz_ulong unpackedSize = size;
	idAcousticWaves *loaded = new idAcousticWaves;
	if ( file->Read( packed.Ptr(), packedSize ) == packedSize
			&& mz_uncompress( data.Ptr(), &unpackedSize, packed.Ptr(), packedSize ) == MZ_OK
			&& loaded->Read( data.Ptr(), (int)unpackedSize ) ) {
		waves = loaded;
	} else {
		delete loaded;
	}
}

/*
====================
idSoundWaves::Load

	Only starts it, FinishLoad has the result
====================
*/
void idSoundWaves::Load( const idRenderWorldLocal *rw ) {
	delete load;
	load = NULL;
	delete waves;
	waves = NULL;
	const idStr name = FileName( rw );
	idFile *file = fileSystem->OpenFileRead( name );
	if ( !file ) {
		return;
	}
	int levelHash = 0;
	idSoundWaveLoad *newLoad = new idSoundWaveLoad( file, name );
	file->ReadInt( levelHash );
	file->ReadInt( newLoad->size );
	newLoad->packedSize = file->Length() - 2 * (int)sizeof( int );
	if ( levelHash != LevelHash( rw ) ) {
		common->Printf( "%s belongs to another version of this level, use bakeSoundWaves\n", name.c_str() );
		delete newLoad;
		return;
	}
	if ( newLoad->size <= 0 || newLoad->size >= ( 1 << 30 ) || newLoad->packedSize <= 0 ) {
		common->Warning( "%s is damaged, use bakeSoundWaves", name.c_str() );
		delete newLoad;
		return;
	}
	load = newLoad;
	load->Start();
}

/*
====================
idSoundWaves::FinishLoad
====================
*/
void idSoundWaves::FinishLoad( void ) {
	if ( !load || !load->IsDone() ) {
		return;
	}
	if ( load->waves ) {
		Use( load->waves );
		load->waves = NULL;
		common->Printf( "baked sound waves: %s, %d listening points, %.1f MB\n", load->fileName.c_str(), waves->probes.Num(), waves->Memory() / 1048576.0f );
	} else {
		common->Warning( "%s is damaged, use bakeSoundWaves", load->fileName.c_str() );
	}
	delete load;
	load = NULL;
}

/*
====================
idSoundWaves::Save
====================
*/
void idSoundWaves::Save( const idAcousticWaves &out, const char *fileName, int levelHash ) const {
	idAcousticArray<byte> data;
	out.Write( data );
	idAcousticArray<byte> packed;
	mz_ulong packedSize = mz_compressBound( data.Num() );
	packed.SetNum( (int)packedSize );
	idFile *file = NULL;
	if ( mz_compress( packed.Ptr(), &packedSize, data.Ptr(), data.Num() ) == MZ_OK ) {
		file = fileSystem->OpenFileWrite( fileName );
	}
	if ( !file ) {
		common->Warning( "couldn't write %s, the baked sound waves are lost when the level ends", fileName );
		return;
	}
	file->WriteInt( levelHash );
	file->WriteInt( data.Num() );
	file->Write( packed.Ptr(), (int)packedSize );
	common->Printf( "wrote %s, %.1f MB\n", file->GetFullPath(), packedSize / 1048576.0f );
	fileSystem->CloseFile( file );
}

/*
====================
idSoundWaves::StartBake

	Only what never moves may be baked: the level itself and the entities the map calls func_static or light.
	Doors are left out, idSoundTracer closes the way for the waves when one is shut.
====================
*/
void idSoundWaves::StartBake( const idSoundWorldLocal *world ) {
	const idRenderWorldLocal *rw = static_cast< const idRenderWorldLocal * >( world->rw );
	if ( !rw || !rw->areaNodes || !rw->numAreaNodes || !rw->localModels.Num() ) {
		common->Printf( "bakeSoundWaves needs a loaded level\n" );
		return;
	}
	StopBake();

	idMapFile map;
	if ( !map.Parse( rw->mapName ) ) {
		common->Printf( "bakeSoundWaves needs the level's .map file, to tell doors from walls\n" );
		return;
	}
	bake = new idSoundWaveBake;
	bake->fileName = FileName( rw );
	bake->levelHash = LevelHash( rw );
	bake->areaNodes.SetNum( rw->numAreaNodes );
	for ( int i = 0; i < rw->numAreaNodes; i++ ) {
		bake->areaNodes[i] = rw->areaNodes[i];
	}

	idHashIndex hash;
	idList<const idMapEntity *> statics;
	for ( int i = 0; i < map.GetNumEntities(); i++ ) {
		const idMapEntity *ent = map.GetEntity( i );
		const char *className = ent->epairs.GetString( "classname" );
		if ( !idStr::Icmpn( className, "func_static", 11 ) || !idStr::Icmpn( className, "light", 5 ) ) {
			hash.Add( hash.GenerateKey( ent->epairs.GetString( "model" ), false ), statics.Append( ent ) );
		} else if ( !idStr::Icmpn( className, "info_player", 11 ) || !idStr::Icmpn( className, "monster_", 8 )
				|| !idStr::Icmpn( className, "char_", 5 ) || !idStr::Icmpn( className, "item_", 5 ) || !idStr::Icmpn( className, "ammo_", 5 ) ) {
			// people and things stand in the open, the middle of a person is about here
			bake->seeds.Append( ent->epairs.GetVector( "origin" ) + idVec3( 0.0f, 0.0f, 32.0f ) );
		}
	}
	bake->seeds.Append( world->listenerQU );

	idList<const idRenderModel *> models;
	int numEntities = 0;
	for ( int i = 0; i < rw->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = rw->entityDefs[i];
		if ( !def || !def->parms.hModel || def->parms.hModel->IsDynamicModel() != DM_STATIC ) {
			continue;
		}
		const idRenderModel *model = def->parms.hModel;
		bool fixed = model->IsStaticWorldModel();
		if ( !fixed ) {
			const int key = hash.GenerateKey( model->Name(), false );
			for ( int j = hash.First( key ); j != -1 && !fixed; j = hash.Next( j ) ) {
				fixed = !idStr::Icmp( statics[j]->epairs.GetString( "model" ), model->Name() )
					&& ( statics[j]->epairs.GetVector( "origin" ) - def->parms.origin ).LengthSqr() < 1.0f;
			}
		}
		if ( !fixed ) {
			continue;
		}
		int index = models.FindIndex( model );
		if ( index == -1 ) {
			index = models.Append( model );
			bake->meshes.Append( new idAcousticMesh );
			if ( idSoundTracer::CopyModel( model, bake->meshes[index] ) ) {
				bake->meshes[index]->Build();
			}
		}
		if ( bake->meshes[index]->tris.Num() ) {
			bake->scene.AddInstance( bake->meshes[index], def->parms.origin, def->parms.axis );
			numEntities++;
		}
	}
	bake->scene.Build();
	bake->Start( s_wavesBakeThreads.GetInteger() );
	common->Printf( "baking the sound waves of %s in the background, with %d walls and fixed things. You can play on; bakeSoundWaves stop gives up\n",
		rw->mapName.c_str(), numEntities );
}

/*
====================
idSoundWaves::StopBake
====================
*/
void idSoundWaves::StopBake( void ) {
	delete bake;		// waits for its threads, which look at quit after every step
	bake = NULL;
}

/*
====================
idSoundWaves::FinishBake
====================
*/
idAcousticWaves *idSoundWaves::FinishBake( void ) {
	if ( !bake ) {
		return NULL;
	}
	if ( !bake->IsDone() ) {
		const int percent = bake->Percent() / 10 * 10;
		if ( percent > bake->printedPercent ) {
			bake->printedPercent = percent;
			common->Printf( "baking the sound waves: %d%%\n", percent );
		}
		return NULL;
	}
	idAcousticWaves *result = NULL;
	if ( bake->Failed() ) {
		common->Warning( "couldn't bake the sound waves: %s", bake->baker.error );
	} else {
		result = bake->waves;
		bake->waves = NULL;
		result->bakeSeconds = ( Sys_Milliseconds() - bake->startTime ) * 0.001f;
		common->Printf( "baked the sound waves in %.0f seconds: %d listening points, %d simulated points, %.1f MB\n", result->bakeSeconds,
			result->probes.Num(), bake->baker.NumFine(), result->Memory() / 1048576.0f );
		Save( *result, bake->fileName, bake->levelHash );
	}
	delete bake;
	bake = NULL;
	return result;
}

/*
====================
idSoundWaves::Use
====================
*/
void idSoundWaves::Use( idAcousticWaves *newWaves ) {
	delete waves;
	waves = newWaves;
	memset( (void *)fronts, 0, sizeof( fronts ) );
}

/*
====================
idSoundWaves::PrintInfo
====================
*/
void idSoundWaves::PrintInfo( void ) const {
	if ( bake ) {
		common->Printf( "baking the sound waves: %d%%\n", bake->Percent() );
	}
	if ( waves ) {
		common->Printf( "baked sound waves: %d listening points, %d cells, %.1f MB, baked in %.0f seconds\n", waves->probes.Num(), waves->NumCells(),
			waves->Memory() / 1048576.0f, waves->bakeSeconds );
	} else {
		common->Printf( "no baked sound waves for this level (bakeSoundWaves makes them)\n" );
	}
}

/*
===============================================================================

	The debug view

===============================================================================
*/

/*
====================
LoudnessColor

	Red, yellow, green and blue, 10 dB apart
====================
*/
static idVec3 LoudnessColor( float energy ) {
	static const idVec3 colors[4] = { idVec3( 1.0f, 0.12f, 0.05f ), idVec3( 1.0f, 0.75f, 0.05f ), idVec3( 0.1f, 1.0f, 0.25f ), idVec3( 0.1f, 0.3f, 1.0f ) };
	const float steps = idMath::ClampFloat( 0.0f, 2.999f, -log10f( Max( 1e-6f, energy ) ) );
	const int step = (int)steps;
	return colors[step] + ( colors[step + 1] - colors[step] ) * ( steps - step );
}

/*
====================
AddVert
====================
*/
static void AddVert( srfTriangles_t *tri, const idVec3 &point, const idVec3 &color, float brightness ) {
	idDrawVert &v = tri->verts[tri->numVerts++];
	v.Clear();
	v.xyz = point;
	v.normal.Set( 0.0f, 0.0f, 1.0f );
	v.tangents[0].Set( 1.0f, 0.0f, 0.0f );
	v.tangents[1].Set( 0.0f, 1.0f, 0.0f );
	for ( int i = 0; i < 3; i++ ) {
		v.color[i] = (byte)idMath::ClampInt( 0, 255, (int)( color[i] * brightness * 255.0f ) );
	}
	v.color[3] = 255;
}

/*
====================
AddDot

	Six triangles that face the viewer and fade out to their edge
====================
*/
static void AddDot( srfTriangles_t *tri, const idVec3 &point, const idMat3 &axis, float radius, const idVec3 &color, float brightness ) {
	const int first = tri->numVerts;
	AddVert( tri, point, color, brightness );
	for ( int i = 0; i < 6; i++ ) {
		const float a = i * idMath::TWO_PI / 6.0f;
		AddVert( tri, point + axis[1] * ( cosf( a ) * radius ) + axis[2] * ( sinf( a ) * radius ), color, 0.0f );
		tri->indexes[tri->numIndexes++] = first;
		tri->indexes[tri->numIndexes++] = first + 1 + i;
		tri->indexes[tri->numIndexes++] = first + 1 + ( i + 1 ) % 6;
	}
}

/*
====================
AddLine
====================
*/
static void AddLine( srfTriangles_t *tri, const idVec3 &start, const idVec3 &end, const idVec3 &viewOrigin, const idVec3 &color ) {
	idVec3 side = ( end - start ).Cross( start - viewOrigin );
	if ( side.Normalize() < 0.001f ) {
		return;
	}
	const int first = tri->numVerts;
	AddVert( tri, start - side, color, 0.6f );
	AddVert( tri, start + side, color, 0.6f );
	AddVert( tri, end + side, color, 0.6f );
	AddVert( tri, end - side, color, 0.6f );
	static const int corners[6] = { 0, 1, 2, 0, 2, 3 };
	for ( int i = 0; i < 6; i++ ) {
		tri->indexes[tri->numIndexes++] = first + corners[i];
	}
}

/*
====================
idSoundWaves::Hide
====================
*/
void idSoundWaves::Hide( void ) {
	if ( viewDef != -1 && viewWorld ) {
		viewWorld->FreeEntityDef( viewDef );
	}
	viewDef = -1;
	viewWorld = NULL;
	viewTime = -1;
	memset( (void *)fronts, 0, sizeof( fronts ) );
}

/*
====================
idSoundWaves::ViewCallback

	Entities with a callback are drawn as they are right now, nothing keeps a copy of their model
====================
*/
bool idSoundWaves::ViewCallback( renderEntity_s *entity, const renderView_s *view ) {
	return true;
}

/*
====================
idSoundWaves::Show

	Sound takes the same way back, so what was baked for a listening point next to a source is also how the
	sound of that source spreads: a cell lights up when the front has come as far as its way is long.
====================
*/
void idSoundWaves::Show( idSoundWorldLocal *world, const idAcousticScene &scene ) {
	if ( !s_showWaves.GetInteger() ) {
		if ( viewDef != -1 ) {
			Hide();
		}
		return;
	}
	if ( viewTime == world->gameMsec ) {
		return;
	}
	if ( viewTime == -1 && !waves ) {
		common->Printf( "s_showWaves: this level has no baked sound waves yet, bakeSoundWaves makes them\n" );
	}
	viewTime = world->gameMsec;

	const idMaterial *material = declManager->FindMaterial( WAVE_VIEW_MATERIAL, false );
	if ( !material ) {
		idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, WAVE_VIEW_MATERIAL, "materials/_soundWaves.mtr" );
		decl->SetText( va( "%s\n{\n\ttranslucent\n\tnoShadows\n\tnoSelfShadow\n\ttwoSided\n\t{\n\t\tblend\tadd\n\t\tmap\t\t_white\n\t\tvertexColor\n\t}\n}", WAVE_VIEW_MATERIAL ) );
		decl->Invalidate();
		material = declManager->FindMaterial( WAVE_VIEW_MATERIAL );
	}

	// take up the sounds that aren't followed yet
	const float speed = s_showWavesSpeed.GetFloat() * METERS_TO_DOOM;
	const float reach = WAVE_REACH * METERS_TO_DOOM;
	for ( int i = 0; i < WAVE_MAX_FRONTS; i++ ) {
		waveFront_t &front = fronts[i];
		if ( !front.emitter ) {
			continue;
		}
		const idSoundEmitterLocal *def = front.emitter < world->emitters.Num() ? world->emitters[front.emitter] : NULL;
		const float radius = ( world->gameMsec - front.startTime ) * 0.001f * speed;
		if ( !def || def->acoustics.serial != front.serial || radius < 0.0f || radius > reach + speed * 0.5f ) {
			front.emitter = 0;		// a sound that still plays starts again
		}
	}
	for ( int i = 1; waves && i < world->emitters.Num(); i++ ) {
		const idSoundEmitterLocal *def = world->emitters[i];
		if ( !def->playing || !def->acoustics.valid || def->listenerId == world->listenerPrivateId ) {
			continue;
		}
		int slot = -1;
		bool followed = false;
		for ( int j = 0; j < WAVE_MAX_FRONTS; j++ ) {
			if ( !fronts[j].emitter ) {
				slot = j;
			} else if ( fronts[j].emitter == i ) {
				followed = true;
			}
		}
		if ( slot == -1 ) {
			break;
		}
		if ( followed ) {
			continue;
		}
		const int probe = waves->NearestProbe( scene, def->origin, 8.0f );
		if ( probe == -1 ) {
			continue;
		}
		waveFront_t &front = fronts[slot];
		front.emitter = i;
		front.serial = def->acoustics.serial;
		front.startTime = world->gameMsec;
		front.origin = def->origin;
		front.probe = probe;
		front.offset = ( def->origin - waves->probes[probe].origin ).Length();
	}

	if ( !viewModel ) {
		viewModel = renderModelManager->AllocModel();
	}
	viewModel->InitEmpty( "_soundWaves" );
	modelSurface_t surf;
	surf.id = 0;
	surf.shader = material;
	surf.geometry = viewModel->AllocSurfaceTriangles( WAVE_MAX_DOTS * 7, WAVE_MAX_DOTS * 18 );
	surf.geometry->numVerts = 0;
	surf.geometry->numIndexes = 0;

	int numDots = 0;
	const int maxDots = WAVE_MAX_DOTS - 256;		// the lines need some, too
	const float thick = 2.0f * METERS_TO_DOOM;
	for ( int i = 0; i < WAVE_MAX_FRONTS && waves; i++ ) {
		const waveFront_t &front = fronts[i];
		if ( !front.emitter ) {
			continue;
		}
		const idSoundEmitterLocal *def = world->emitters[front.emitter];
		const float radius = ( world->gameMsec - front.startTime ) * 0.001f * speed;
		const waveProbe_t &probe = waves->probes[front.probe];
		if ( radius < thick ) {
			AddDot( surf.geometry, front.origin, world->listenerAxis, 10.0f, LoudnessColor( 1.0f ), 1.0f - radius / thick );
			numDots++;
		}
		int run = 0;
		// the runs are in the order of the rows, so both are walked through together
		for ( int z = 0; z < waves->dims[2] && run < probe.runs->Num(); z++ ) {
			for ( int y = 0; y < waves->dims[1] && run < probe.runs->Num(); y++ ) {
				const int line = z * waves->dims[1] + y;
				for ( int r = waves->rowStart[line]; r < waves->rowStart[line + 1]; r++ ) {
					const waveRow_t &row = waves->rows[r];
					while ( run < probe.runs->Num() ) {
						const int firstCell = ( *probe.runs )[run].firstCell;
						const int firstResult = ( *probe.runs )[run].firstResult;
						const int endResult = run + 1 < probe.runs->Num() ? ( *probe.runs )[run + 1].firstResult : probe.results->Num();
						const int endCell = firstCell + endResult - firstResult;
						if ( firstCell >= row.firstCell + row.num ) {
							break;
						}
						for ( int cell = Max( firstCell, row.firstCell ); cell < Min( endCell, row.firstCell + row.num ) && numDots < maxDots; cell++ ) {
							const waveCell_t &result = ( *probe.results )[firstResult + cell - firstCell];
							const int x = row.x + cell - row.firstCell;
							const idVec3 spot = waves->SpotOrigin( cell, x, y, z );
							// close to the source its own distance is right, farther away the listening point's
							const float baked = result.dist * WAVE_DIST * METERS_TO_DOOM;
							const float dist = baked < front.offset * 3.0f ? ( spot - front.origin ).Length() : baked;
							const float behind = radius - dist;
							if ( behind < 0.0f || behind > thick ) {
								continue;
							}
							const float meters = Max( 1.0f, dist * DOOM_TO_METERS );
							const float heard = WaveLevelToEnergy( result.level ) * Square( Max( 0.0f, 1.0f - meters / Max( 1.0f, def->maxDistance ) ) );
							if ( heard < 0.001f ) {
								continue;
							}
							const float fade = sinf( behind / thick * idMath::PI );
							AddDot( surf.geometry, spot, world->listenerAxis, 9.0f, LoudnessColor( heard ), fade );
							numDots++;
						}
						if ( endCell > row.firstCell + row.num ) {
							break;		// goes on in the next row
						}
						run++;
					}
				}
			}
		}
	}

	if ( s_showWaves.GetInteger() > 1 ) {
		const idVec3 ears = world->listenerQU - world->listenerAxis[2] * 12.0f;		// below the eyes, or a line is only a point
		int numLines = 0;
		for ( int i = 1; i < world->emitters.Num() && numLines < 400; i++ ) {
			const idSoundEmitterLocal *def = world->emitters[i];
			if ( !def->playing || !def->acoustics.valid || def->listenerId == world->listenerPrivateId || def->realDistance >= def->maxDistance ) {
				continue;
			}
			const acousticPath_t &path = def->acoustics.path;
			const float falloff = Square( Max( 0.0f, 1.0f - def->realDistance / Max( 1.0f, def->maxDistance ) ) );
			const bool inSight = path.direct[ACOUSTIC_HIGH] >= 0.999f;
			const float heard = falloff * ( inSight ? 1.0f : Min( 1.0f, path.direct[ACOUSTIC_MID] + path.indirect[ACOUSTIC_MID] * 0.18f ) );
			const idVec3 color = LoudnessColor( heard );
			idVec3 from = def->origin;
			for ( int j = 0; j < def->portalPoints.Num() && !inSight && def->distance != def->realDistance; j++ ) {
				AddLine( surf.geometry, from, def->portalPoints[j], world->listenerQU, color );
				from = def->portalPoints[j];
				numLines++;
			}
			AddLine( surf.geometry, from, ears, world->listenerQU, color );
			numLines++;
		}
	}

	if ( !surf.geometry->numIndexes ) {
		// a model without a surface is drawn as a missing one
		AddLine( surf.geometry, world->listenerQU, world->listenerQU + idVec3( 0.1f, 0.0f, 0.0f ), world->listenerQU + idVec3( 0.0f, 0.0f, 9.0f ), vec3_origin );
	}
	viewModel->AddSurface( surf );
	viewModel->FinishSurfaces();

	renderEntity_t view;
	memset( &view, 0, sizeof( view ) );
	view.hModel = viewModel;
	view.axis.Identity();
	view.bounds = viewModel->Bounds();
	view.noSelfShadow = true;
	view.noShadow = true;
	view.callback = ViewCallback;
	for ( int i = 0; i < 4; i++ ) {
		view.shaderParms[i] = 1.0f;
	}
	viewWorld = world->rw;
	if ( viewDef == -1 ) {
		viewDef = viewWorld->AddEntityDef( &view );
	} else {
		viewWorld->UpdateEntityDef( viewDef, &view );
	}
}
