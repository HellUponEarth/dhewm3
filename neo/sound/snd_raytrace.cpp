/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See snd_raytrace.h.

#include "sys/platform.h"

#include "sys/sdl_threads.h"
#include "sys/sys_public.h"
#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "sound/snd_local.h"
#include "sound/snd_raytrace.h"

// On by default (user's choice). With 0 the original sound plays, no thread runs and no level data is copied.
// Costs when on, on its own thread: a few ms of one CPU core s_rtUpdateHz times a second. Main thread: copying
// the level's triangles in the first moments of a level (RT_COPY_TRIS per frame), then well under 0.1 ms.
// Memory: about 60 bytes per triangle of the level.
static idCVar s_rayTracing( "s_rayTracing", "1", CVAR_SOUND | CVAR_BOOL | CVAR_ARCHIVE,
	"trace sound through the level: walls and doors muffle it, it bends around corners, rooms echo by their size and materials; 0 = original sound" );
// Configs archive every cvar, so the new default would never reach an existing config: this moves older ones once.
// Turning it off afterwards sticks.
static idCVar s_rtVersion( "s_rtVersion", "0", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"internal: version of the ray traced sound defaults this config was moved to" );
static idCVar s_rtOcclusion( "s_rtOcclusion", "1", CVAR_SOUND | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced sound: walls and doors muffle the sounds behind them" );
static idCVar s_rtReverb( "s_rtReverb", "1", CVAR_SOUND | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced sound: echo of the room around the listener instead of the level's reverb presets (needs s_useEAXReverb)" );
static idCVar s_rtReverbTime( "s_rtReverbTime", "1", CVAR_SOUND | CVAR_FLOAT | CVAR_ARCHIVE,
	"ray traced sound: scales how long echoes last", 0.1f, 4.0f );
static idCVar s_rtRays( "s_rtRays", "256", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE,
	"ray traced sound: rays sent out from the listener per update", 16, ACOUSTIC_MAX_RAYS );
static idCVar s_rtBounces( "s_rtBounces", "8", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE,
	"ray traced sound: walls each of these rays is reflected from", 1, ACOUSTIC_MAX_BOUNCES );
static idCVar s_rtMaxSources( "s_rtMaxSources", "24", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE,
	"ray traced sound: sounds traced per update, the others take turns", 1, 256 );
static idCVar s_rtUpdateHz( "s_rtUpdateHz", "20", CVAR_SOUND | CVAR_INTEGER | CVAR_ARCHIVE,
	"ray traced sound: updates per second", 1, 120 );
// Only does something in levels that have baked waves. Costs well under a tenth of a millisecond per update on
// the tracer thread, and one equalizer in OpenAL while something is heard through them.
static idCVar s_waves( "s_waves", "1", CVAR_SOUND | CVAR_BOOL | CVAR_ARCHIVE,
	"ray traced sound: low sounds bend around corners as waves, in levels baked with bakeSoundWaves; 0 = only rays" );

// Costs one more reverb in OpenAL as soon as the first far sound plays, and the voices of sounds that used to be
// silent at that distance. With 0 neither of them exists.
static idCVar s_distanceBlur( "s_distanceBlur", "1", CVAR_SOUND | CVAR_FLOAT | CVAR_ARCHIVE,
	"ray traced sound: the farther a sound travels, the less distinct it is, until only a low rumble is left; 2 = at half the distance, 0 = off", 0.0f, 4.0f );

static const float	BLUR_CLEAR			= 6.0f;		// meters that a sound travels without any loss
static const float	BLUR_CLEAR_VOICE	= 10.0f;	// what people say has to be understood across a room
static const float	BLUR_RUMBLE			= 40.0f;	// meters until nothing but a rumble is left
static const float	BLUR_REACH			= 2.0f;		// shots, screams and explosions carry this much farther than the original
static const float	BLUR_LATE_GAIN		= 1.7f;		// makes the smeared part as loud as the clear one
static const float	BLUR_FAR_VOLUME		= 0.3f;		// and this loud, falling to nothing at the end

static const int	RT_COPY_TRIS		= 40000;	// copied from the renderer's models per update
static const float	RT_ENTITY_RADIUS	= 3000.0f;	// Doom units; doors, machines etc. farther away are left out
static const int	RT_MAX_CHANGES		= 16;		// a model that changes more often (falling glass, cloth) stops blocking sound
static const int	RT_KEEP_UPDATES		= 1200;		// copies nobody needed for a minute are freed
static const float	RT_MIN_SIZE			= 24.0f;	// Doom units; smaller things don't block sound

#if !defined( ID_DEDICATED ) && ID_SDL_THREADS
	#define RT_HAVE_THREADS 1
#else
	#define RT_HAVE_THREADS 0
#endif

#if RT_HAVE_THREADS
#define RT_LOCK()		SDL_LockMutex( (sdlMutex_t *)lock )
#define RT_UNLOCK()		SDL_UnlockMutex( (sdlMutex_t *)lock )
#endif

/*
================================================================================================

	Thread

================================================================================================
*/

/*
====================
idSoundTracer::idSoundTracer
====================
*/
idSoundTracer::idSoundTracer( void ) {
	front = 0;
	halves[0].ready = halves[1].ready = false;
	halves[0].hasWaves = halves[1].hasWaves = false;
	jobWaves = false;
	waveSlot = waveEffect = waveCenterSlot = waveCenterEffect = 0;
	waveFailed = false;
	blurSlot = blurEffect = 0;
	blurFailed = false;
	halves[0].listener.numRays = halves[1].listener.numRays = 0;
	jobReady = false;
	jobRays = jobBounces = jobSeed = 0;
	jobAbsorption = 1.0f;
	jobMsec = averageMsec = 0.0;
	thread = lock = wake = done = NULL;
	busy = quit = noThread = false;
	firstModel = NULL;
	lastUpdateTime = lastFrameTime = 0;
	frameBlend = 1.0f;
	updateCount = nextSerial = 0;
	memset( (void *)&room, 0, sizeof( room ) );
	roomValid = false;
	filter = effect = 0;
	alFailed = effectSet = false;
	lastEffectTime = 0;
	memset( lastEffect, 0, sizeof( lastEffect ) );
}

/*
====================
idSoundTracer::~idSoundTracer
====================
*/
idSoundTracer::~idSoundTracer( void ) {
	StopThread();
	FreeMeshes();
}

/*
====================
idSoundTracer::StartThread
====================
*/
void idSoundTracer::StartThread( void ) {
	if ( thread || noThread ) {
		return;
	}
	quit = busy = false;
#if RT_HAVE_THREADS
	lock = SDL_CreateMutex();
	wake = SDL_COND_CREATE();
	done = SDL_COND_CREATE();
	if ( lock && wake && done ) {
		thread = SDL_CreateThread( ThreadMain, "soundTracer", this );
	}
	if ( !thread ) {
		common->Warning( "Ray traced sound: couldn't start the tracer thread, the main thread does its work" );
		StopThread();
		noThread = true;
	}
#else
	noThread = true;
#endif
}

/*
====================
idSoundTracer::StopThread
====================
*/
void idSoundTracer::StopThread( void ) {
#if RT_HAVE_THREADS
	if ( thread ) {
		RT_LOCK();
		quit = true;
		SDL_COND_BROADCAST( (sdlCond_t *)wake );
		RT_UNLOCK();
		SDL_WaitThread( (SDL_Thread *)thread, NULL );
		thread = NULL;
	}
	if ( wake ) {
		SDL_COND_DESTROY( (sdlCond_t *)wake );
	}
	if ( done ) {
		SDL_COND_DESTROY( (sdlCond_t *)done );
	}
	if ( lock ) {
		SDL_DestroyMutex( (sdlMutex_t *)lock );
	}
	lock = wake = done = NULL;
	busy = false;
#endif
}

/*
====================
idSoundTracer::ThreadMain
====================
*/
int idSoundTracer::ThreadMain( void *data ) {
#if RT_HAVE_THREADS
	idSoundTracer *self = (idSoundTracer *)data;
	SDL_LockMutex( (sdlMutex_t *)self->lock );
	while ( 1 ) {
		while ( !self->busy && !self->quit ) {
			SDL_COND_WAIT( (sdlCond_t *)self->wake, (sdlMutex_t *)self->lock );
		}
		if ( self->quit ) {
			break;
		}
		SDL_UnlockMutex( (sdlMutex_t *)self->lock );
		self->RunUpdate();
		SDL_LockMutex( (sdlMutex_t *)self->lock );
		self->busy = false;
		SDL_COND_BROADCAST( (sdlCond_t *)self->done );
	}
	SDL_UnlockMutex( (sdlMutex_t *)self->lock );
#endif
	return 0;
}

/*
====================
idSoundTracer::IsBusy
====================
*/
bool idSoundTracer::IsBusy( void ) {
#if RT_HAVE_THREADS
	if ( thread ) {
		RT_LOCK();
		const bool b = busy;
		RT_UNLOCK();
		return b;
	}
#endif
	return false;
}

/*
====================
idSoundTracer::WaitUntilIdle
====================
*/
void idSoundTracer::WaitUntilIdle( void ) {
#if RT_HAVE_THREADS
	if ( thread ) {
		RT_LOCK();
		while ( busy ) {
			SDL_COND_WAIT( (sdlCond_t *)done, (sdlMutex_t *)lock );
		}
		RT_UNLOCK();
	}
#endif
}

/*
====================
idSoundTracer::WindowOnTheWay

	Follows the portals like the original sound system does. Only glass counts: the corners and crates that the
	straight lines between the portals cut through don't close an opening, and doors block their portal themselves.
====================
*/
bool idSoundTracer::WindowOnTheWay( const idAcousticScene &scene, const idVec3 &source, const idVec3 *points, int numPoints, const idVec3 &listener ) {
	for ( int i = 0; i <= numPoints && numPoints > 0; i++ ) {
		if ( scene.GlassBetween( i ? points[i-1] : source, i < numPoints ? points[i] : listener ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
idSoundTracer::RunUpdate

	The tracer thread's work. The back half and the job belong to it until busy is false again.
====================
*/
void idSoundTracer::RunUpdate( void ) {
	const double start = Sys_MillisecondsPrecise();
	half_t &half = halves[front ^ 1];

	for ( int i = 0; i < jobMeshes.Num(); i++ ) {
		jobMeshes[i]->Build();
	}
	half.scene.Clear();
	for ( int i = 0; i < jobInstances.Num(); i++ ) {
		half.scene.AddInstance( jobInstances[i].mesh, jobInstances[i].origin, jobInstances[i].axis );
	}
	half.scene.Build();
	half.ready = jobReady;
	if ( half.ready ) {
		half.listener.Trace( half.scene, jobListener, jobRays, jobBounces, jobAbsorption, jobSeed );
		half.hasWaves = jobWaves && waves.waves && waves.waves->FindListener( half.scene, jobListener, half.waveListener );
		for ( int i = 0; i < half.sources.Num(); i++ ) {
			source_t &source = half.sources[i];
			half.listener.TracePath( half.scene, source.origin, false, source.echoInSight, jobSeed * 31 + i, source.path );
			source.window = WindowOnTheWay( half.scene, source.origin, source.portalPoints, source.numPortalPoints, jobListener );
			source.wave.weight = 0.0f;
			if ( half.hasWaves ) {
				waves.waves->FindPath( half.scene, half.waveListener, source.origin, source.wave );
			}
		}
	}
	jobMsec = Max( 0.0001, Sys_MillisecondsPrecise() - start );
}

/*
================================================================================================

	The level

================================================================================================
*/

/*
====================
ModelKey
====================
*/
static int ModelKey( const idRenderModel *model ) {
	return (int)( ( (uintptr_t)model >> 4 ) & 0x7fffffff );
}

/*
====================
idSoundTracer::FreeMeshes
====================
*/
void idSoundTracer::FreeMeshes( void ) {
	for ( int i = 0; i < meshes.Num(); i++ ) {
		delete meshes[i].mesh;
	}
	meshes.Clear();
	meshHash.Clear();
	oldMeshes.DeleteContents( true );
	jobMeshes.Clear();
	jobInstances.Clear();
}

/*
====================
idSoundTracer::FreeUnusedMeshes

	Only while the thread is idle and its last result was collected: the front scene was built after the old meshes
	had been replaced, and the back one is emptied here.
====================
*/
void idSoundTracer::FreeUnusedMeshes( void ) {
	halves[front ^ 1].scene.Clear();
	oldMeshes.DeleteContents( true );
	for ( int i = meshes.Num() - 1; i >= 0; i-- ) {
		if ( updateCount - meshes[i].lastUsed > RT_KEEP_UPDATES ) {
			delete meshes[i].mesh;
			meshHash.RemoveIndex( ModelKey( meshes[i].model ), i );
			meshes.RemoveIndex( i );
		}
	}
}

/*
====================
idSoundTracer::Reset
====================
*/
void idSoundTracer::Reset( void ) {
	WaitUntilIdle();
	// the mixer reads this on the async thread
	Sys_EnterCriticalSection();
	roomValid = false;
	Sys_LeaveCriticalSection();
	for ( int i = 0; i < 2; i++ ) {
		halves[i].scene.Clear();
		halves[i].sources.Clear();
		halves[i].listener.bounces.Clear();
		halves[i].ready = false;
		halves[i].hasWaves = false;
	}
	FreeMeshes();
	waves.Free();
	mapName.Clear();
	firstModel = NULL;
}

/*
====================
AcousticMaterial

	-1: sound passes through
====================
*/
static int AcousticMaterial( const idMaterial *shader ) {
	if ( !shader || !shader->IsDrawn() || shader->Deform() != DFRM_NONE ) {
		return -1;
	}
	if ( shader->Texgen() == TG_SKYBOX_CUBE || shader->Texgen() == TG_WOBBLESKY_CUBE || shader->GetSort() == SS_PORTAL_SKY ) {
		return ACOUSTIC_MAT_SKY | ACOUSTIC_TWOSIDED;
	}
	if ( shader->Coverage() == MC_TRANSLUCENT ) {
		// Windows; every other translucent surface is a glow, a decal, a liquid, smoke ... Some of id's window
		// materials don't have the surface type (textures/sfx/mc_medglass, vpalphaglass), only the name.
		const bool pane = shader->GetSurfaceType() == SURFTYPE_GLASS
			|| ( idStr::FindText( shader->GetName(), "glass", false ) >= 0 && ( shader->GetContentFlags() & CONTENTS_SOLID ) );
		return pane && shader->GetSort() != SS_DECAL && !shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? ACOUSTIC_MAT_GLASS | ACOUSTIC_TWOSIDED : -1;
	}
	if ( shader->Coverage() != MC_OPAQUE || shader->GetSort() == SS_DECAL ) {
		return -1;		// grates and fences
	}
	int material = ACOUSTIC_MAT_DEFAULT;
	switch ( shader->GetSurfaceType() ) {
		case SURFTYPE_METAL:
		case SURFTYPE_RICOCHET:		material = ACOUSTIC_MAT_METAL; break;
		case SURFTYPE_STONE:		material = ACOUSTIC_MAT_STONE; break;
		case SURFTYPE_FLESH:		material = ACOUSTIC_MAT_FLESH; break;
		case SURFTYPE_WOOD:			material = ACOUSTIC_MAT_WOOD; break;
		case SURFTYPE_CARDBOARD:	material = ACOUSTIC_MAT_CARDBOARD; break;
		case SURFTYPE_LIQUID:		material = ACOUSTIC_MAT_LIQUID; break;
		case SURFTYPE_GLASS:		material = ACOUSTIC_MAT_GLASS; break;
		case SURFTYPE_PLASTIC:		material = ACOUSTIC_MAT_PLASTIC; break;
		default:					break;
	}
	return shader->GetCullType() == CT_TWO_SIDED ? material | ACOUSTIC_TWOSIDED : material;
}

/*
====================
idSoundTracer::CopyModel

	The tracer thread works on copies, because the renderer frees and reloads its models whenever it wants.
====================
*/
bool idSoundTracer::CopyModel( const idRenderModel *model, idAcousticMesh *mesh ) {
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surf = model->Surface( i );
		const srfTriangles_t *tri = surf->geometry;
		if ( !tri || !tri->verts || !tri->indexes ) {
			continue;
		}
		const int material = AcousticMaterial( surf->shader );
		if ( material < 0 ) {
			continue;
		}
		const float side = surf->shader->GetCullType() == CT_BACK_SIDED ? -1.0f : 1.0f;
		mesh->tris.Reserve( mesh->tris.Num() + tri->numIndexes / 3 );
		for ( int j = 0; j + 2 < tri->numIndexes; j += 3 ) {
			const idVec3 &a = tri->verts[ tri->indexes[j+0] ].xyz;
			const idVec3 &b = tri->verts[ tri->indexes[j+1] ].xyz;
			const idVec3 &c = tri->verts[ tri->indexes[j+2] ].xyz;
			// the winding decides what is drawn (see R_DeriveFacePlanes), the vertex normals may be smoothed
			mesh->AddTriangle( a, b, c, ( c - a ).Cross( b - a ) * side, material );
		}
	}
	return mesh->tris.Num() > 0;
}

/*
====================
idSoundTracer::FindMesh

	NULL when it isn't copied yet and the budget is used up
====================
*/
idAcousticMesh *idSoundTracer::FindMesh( const idRenderModel *model, int &triBudget ) {
	const void *signature = NULL;
	int numIndexes = 0;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const srfTriangles_t *tri = model->Surface( i )->geometry;
		if ( tri ) {
			numIndexes += tri->numIndexes;
			if ( !signature ) {
				signature = tri->verts;
			}
		}
	}

	const int key = ModelKey( model );
	int i;
	for ( i = meshHash.First( key ); i != -1; i = meshHash.Next( i ) ) {
		if ( meshes[i].model == model ) {
			break;
		}
	}
	if ( i != -1 ) {
		meshes[i].lastUsed = updateCount;
		if ( ( meshes[i].signature == signature && meshes[i].numIndexes == numIndexes ) || meshes[i].changes > RT_MAX_CHANGES ) {
			return meshes[i].mesh;
		}
	}
	if ( triBudget <= 0 ) {
		return NULL;
	}
	if ( i == -1 ) {
		meshEntry_t entry;
		entry.model = model;
		entry.mesh = NULL;
		entry.changes = 0;
		entry.lastUsed = updateCount;
		i = meshes.Append( entry );
		meshHash.Add( key, i );
	} else {
		oldMeshes.Append( meshes[i].mesh );
		meshes[i].changes++;
	}
	meshes[i].signature = signature;
	meshes[i].numIndexes = numIndexes;
	meshes[i].mesh = new idAcousticMesh;
	if ( meshes[i].changes <= RT_MAX_CHANGES && CopyModel( model, meshes[i].mesh ) ) {
		jobMeshes.Append( meshes[i].mesh );
	}
	triBudget -= numIndexes / 3 + 1;
	return meshes[i].mesh;
}

/*
================================================================================================

	Main thread

================================================================================================
*/

/*
====================
idSoundTracer::UpdateConfig

	When the sound system starts: the configs and the command line have been read, OpenAL's reverb isn't set up yet
====================
*/
void idSoundTracer::UpdateConfig( void ) {
	if ( s_rtVersion.GetInteger() < 1 ) {
		s_rtVersion.SetInteger( 1 );
		s_rayTracing.SetBool( true );
		// the rooms' echoes play through it, many older configs have it off
		idSoundSystemLocal::s_useEAXReverb.SetBool( true );
	}
}

/*
====================
idSoundTracer::IsEnabled
====================
*/
bool idSoundTracer::IsEnabled( void ) {
	return s_rayTracing.GetBool();
}

/*
====================
idSoundTracer::OcclusionEnabled
====================
*/
bool idSoundTracer::OcclusionEnabled( void ) {
	return s_rayTracing.GetBool() && s_rtOcclusion.GetBool();
}

/*
====================
idSoundTracer::ReverbEnabled
====================
*/
bool idSoundTracer::ReverbEnabled( void ) {
	return s_rayTracing.GetBool() && s_rtReverb.GetBool();
}

/*
====================
idSoundTracer::WavesEnabled
====================
*/
bool idSoundTracer::WavesEnabled( void ) {
	return s_rayTracing.GetBool() && s_rtOcclusion.GetBool() && s_waves.GetBool();
}

/*
====================
idSoundTracer::BlurEnabled
====================
*/
bool idSoundTracer::BlurEnabled( void ) {
	return s_rayTracing.GetBool() && s_rtOcclusion.GetBool() && s_distanceBlur.GetFloat() > 0.0f && idSoundSystemLocal::EFXAvailable > 0;
}

/*
====================
idSoundTracer::Reach

	The original silences a sound at its maximum distance, often before it has lost much. Single sounds go on as a
	rumble. Loops don't: a level holds hundreds of humming machines, and all of them at once would be a carpet of noise.
====================
*/
float idSoundTracer::Reach( const idSoundChannel *chan ) {
	const int clear = SSF_LOOPING | SSF_GLOBAL | SSF_NO_OCCLUSION | SSF_PRIVATE_SOUND | SSF_OMNIDIRECTIONAL;
	if ( !BlurEnabled() || ( chan->parms.soundShaderFlags & clear ) || chan->IsSpeech() ) {
		return chan->parms.maxDistance;
	}
	return chan->parms.maxDistance * BLUR_REACH;
}

/*
====================
FollowWave
====================
*/
static void FollowWave( wavePath_t &wave, const wavePath_t &target, float blend ) {
	if ( target.weight > 0.0f ) {
		const float f = wave.weight > 0.0f ? blend : 1.0f;		// nothing to follow yet
		wave.gain += ( target.gain - wave.gain ) * f;
		wave.dist += ( target.dist - wave.dist ) * f;
		wave.dir += ( target.dir - wave.dir ) * f;
	}
	wave.weight += ( target.weight - wave.weight ) * blend;
	if ( wave.weight < 0.001f ) {
		wave.weight = 0.0f;
	}
}

/*
====================
idSoundTracer::Collect
====================
*/
void idSoundTracer::Collect( idSoundWorldLocal *world ) {
	const int now = Sys_Milliseconds();
	const float seconds = idMath::ClampFloat( 0.0f, 1.0f, ( now - lastFrameTime ) * 0.001f );
	lastFrameTime = now;
	frameBlend = 1.0f - expf( -seconds / 0.08f );

	if ( IsBusy() || jobMsec <= 0.0 ) {
		return;
	}
	averageMsec += ( jobMsec - averageMsec ) * ( averageMsec > 0.0 ? 0.05 : 1.0 );
	jobMsec = 0.0;		// taken
	jobMeshes.Clear();
	front ^= 1;

	const half_t &half = halves[front];
	if ( !half.ready ) {
		roomValid = false;
		return;
	}
	for ( int i = 0; i < half.sources.Num(); i++ ) {
		const source_t &source = half.sources[i];
		if ( source.emitter >= world->emitters.Num() ) {
			continue;
		}
		emitterAcoustics_t &a = world->emitters[source.emitter]->acoustics;
		if ( a.serial != source.serial ) {
			continue;
		}
		a.target = source.path;
		a.window = source.window;
		a.waveTarget = source.wave;
		if ( !a.valid ) {
			a.path = a.target;
			a.wave = a.waveTarget;
		}
		a.valid = a.traced = true;
	}

	// single updates are noisy, their average isn't
	const acousticRoom_t &r = half.listener.room;
	if ( !roomValid ) {
		room = r;
		roomValid = true;
	} else {
		const float f = 1.0f - expf( -1.0f / ( 0.25f * idMath::ClampInt( 1, 120, s_rtUpdateHz.GetInteger() ) ) );
		for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
			room.decayTime[b] += ( r.decayTime[b] - room.decayTime[b] ) * f;
		}
		room.criticalDistance += ( r.criticalDistance - room.criticalDistance ) * f;
		room.openness += ( r.openness - room.openness ) * f;
		room.firstEcho += ( r.firstEcho - room.firstEcho ) * f;
		room.meanFreePath += ( r.meanFreePath - room.meanFreePath ) * f;
		room.nearWalls += ( r.nearWalls - room.nearWalls ) * f;
	}
}

/*
====================
idSoundTracer::EmitterUpdate

	After idSoundEmitterLocal::Spatialize. A sound that just started can't wait for the tracer thread, a shot
	behind a wall would be heard clearly for a moment, so it gets a quick estimate right here.
====================
*/
void idSoundTracer::EmitterUpdate( idSoundEmitterLocal *emitter ) {
	emitterAcoustics_t &a = emitter->acoustics;
	if ( !a.valid ) {
		const half_t &half = halves[front];
		if ( !half.ready || emitter->realDistance >= emitter->maxDistance ) {
			return;
		}
		half.listener.TracePath( half.scene, emitter->origin, true, false, nextSerial, a.target );
		a.window = WindowOnTheWay( half.scene, emitter->origin, emitter->portalPoints.Ptr(), emitter->portalPoints.Num(), half.listener.origin );
		a.waveTarget.weight = 0.0f;
		if ( half.hasWaves && waves.waves ) {
			waves.waves->FindPath( half.scene, half.waveListener, emitter->origin, a.waveTarget );
		}
		a.wave = a.waveTarget;
		a.serial = ++nextSerial;
		a.path = a.target;
		a.valid = true;
		a.traced = false;
		a.lastUpdate = 0;
		return;
	}
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		a.path.direct[b] += ( a.target.direct[b] - a.path.direct[b] ) * frameBlend;
		a.path.indirect[b] += ( a.target.indirect[b] - a.path.indirect[b] ) * frameBlend;
	}
	a.path.directDir += ( a.target.directDir - a.path.directDir ) * frameBlend;
	a.path.indirectDir += ( a.target.indirectDir - a.path.indirectDir ) * frameBlend;
	a.path.directLeave += ( a.target.directLeave - a.path.directLeave ) * frameBlend;
	a.path.indirectLeave += ( a.target.indirectLeave - a.path.indirectLeave ) * frameBlend;
	FollowWave( a.wave, a.waveTarget, frameBlend );
}

/*
====================
idSoundTracer::StartUpdate
====================
*/
void idSoundTracer::StartUpdate( idSoundWorldLocal *world ) {
	const int now = Sys_Milliseconds();
	if ( now >= lastUpdateTime && now - lastUpdateTime < 1000 / idMath::ClampInt( 1, 120, s_rtUpdateHz.GetInteger() ) ) {
		return;
	}
	StartThread();
	if ( IsBusy() || jobMsec > 0.0 ) {
		return;		// still tracing, or finished after Collect()
	}

	const idRenderWorldLocal *rw = static_cast< const idRenderWorldLocal * >( world->rw );
	const idRenderModel *first = rw->localModels.Num() ? rw->localModels[0] : NULL;
	if ( mapName != rw->mapName || firstModel != first ) {
		Reset();
		mapName = rw->mapName;
		firstModel = first;
		if ( first ) {
			waves.Load( rw );
		}
	}
	if ( !first || !rw->numPortalAreas ) {
		return;
	}
	waves.FinishLoad();
	idAcousticWaves *newWaves = waves.FinishBake();
	if ( newWaves ) {
		waves.Use( newWaves );
	}
	lastUpdateTime = now;
	FreeUnusedMeshes();

	// the level first, then whatever stands or moves in it
	const idVec3 &listener = world->listenerQU;
	int budget = RT_COPY_TRIS;
	jobReady = true;
	jobInstances.Clear();
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < rw->entityDefs.Num(); i++ ) {
			const idRenderEntityLocal *def = rw->entityDefs[i];
			if ( !def || !def->parms.hModel ) {
				continue;
			}
			const idRenderModel *model = def->parms.hModel;
			if ( model->IsDynamicModel() != DM_STATIC || model->IsStaticWorldModel() != ( pass == 0 ) ) {
				continue;		// creatures don't block sound
			}
			if ( waves.IsViewModel( model ) ) {
				continue;
			}
			if ( pass == 1 ) {
				const renderEntity_t &e = def->parms;
				if ( e.weaponDepthHack || e.modelDepthHack != 0.0f || e.allowSurfaceInViewID || model->IsDefaultModel()
						|| ( e.customShader && AcousticMaterial( e.customShader ) < 0 ) ) {
					continue;
				}
				const idBounds bounds = model->Bounds( &e );
				const idVec3 size = bounds[1] - bounds[0];
				if ( Max( size.x, Max( size.y, size.z ) ) < RT_MIN_SIZE ) {
					continue;
				}
				const float reach = RT_ENTITY_RADIUS + size.LengthFast();
				if ( ( e.origin - listener ).LengthSqr() > reach * reach ) {
					continue;
				}
			}
			const idAcousticMesh *mesh = FindMesh( model, budget );
			if ( !mesh ) {
				jobReady = jobReady && pass == 1;
				continue;
			}
			if ( mesh->tris.Num() ) {
				jobInstance_t &inst = jobInstances.Alloc();
				inst.mesh = mesh;
				inst.origin = def->parms.origin;
				inst.axis = def->parms.axis;
			}
		}
	}

	// the sources that wait longest go first
	half_t &half = halves[front ^ 1];
	half.sources.Clear();
	updateCount++;
	const int maxSources = Max( 1, s_rtMaxSources.GetInteger() );
	if ( OcclusionEnabled() ) {
		for ( int i = 1; i < world->emitters.Num(); i++ ) {
			idSoundEmitterLocal *def = world->emitters[i];
			if ( !def || !def->playing || def->removeStatus >= REMOVE_STATUS_SAMPLEFINISHED
					|| def->listenerId == world->listenerPrivateId || def->realDistance >= def->maxDistance ) {
				continue;
			}
			if ( !def->acoustics.serial ) {
				def->acoustics.serial = ++nextSerial;
			}
			int slot;
			if ( half.sources.Num() < maxSources ) {
				slot = half.sources.Num();
				half.sources.Alloc();
			} else {
				slot = 0;
				for ( int j = 1; j < maxSources; j++ ) {
					if ( world->emitters[ half.sources[j].emitter ]->acoustics.lastUpdate
							> world->emitters[ half.sources[slot].emitter ]->acoustics.lastUpdate ) {
						slot = j;
					}
				}
				if ( world->emitters[ half.sources[slot].emitter ]->acoustics.lastUpdate <= def->acoustics.lastUpdate ) {
					continue;
				}
			}
			half.sources[slot].emitter = i;
			half.sources[slot].serial = def->acoustics.serial;
			half.sources[slot].origin = def->origin;
			half.sources[slot].echoInSight = Doppler_Enabled() && def->motion.velocity.LengthSqr() > Square( DOPPLER_ECHO_SPEED );
			half.sources[slot].numPortalPoints = Min( def->portalPoints.Num(), RT_MAX_PORTALS );
			for ( int j = 0; j < half.sources[slot].numPortalPoints; j++ ) {
				half.sources[slot].portalPoints[j] = def->portalPoints[j];
			}
		}
		for ( int i = 0; i < half.sources.Num(); i++ ) {
			world->emitters[ half.sources[i].emitter ]->acoustics.lastUpdate = updateCount;
		}
	}

	jobListener = listener;
	jobRays = s_rtRays.GetInteger();
	jobBounces = s_rtBounces.GetInteger();
	jobAbsorption = 1.0f / idMath::ClampFloat( 0.1f, 4.0f, s_rtReverbTime.GetFloat() );
	jobSeed = updateCount;
	jobWaves = WavesEnabled();

#if RT_HAVE_THREADS
	if ( thread ) {
		RT_LOCK();
		busy = true;
		SDL_COND_BROADCAST( (sdlCond_t *)wake );
		RT_UNLOCK();
		return;
	}
#endif
	RunUpdate();
}

/*
====================
idSoundTracer::PrintInfo
====================
*/
void idSoundTracer::PrintInfo( const idSoundWorldLocal *world ) {
	WaitUntilIdle();		// new meshes may still be building
	const half_t &half = halves[front];
	int tris = 0;
	size_t memory = 0;
	for ( int i = 0; i < meshes.Num(); i++ ) {
		tris += meshes[i].mesh->tris.Num();
		memory += meshes[i].mesh->tris.Memory() + meshes[i].mesh->nodes.Memory();
	}
	common->Printf( "%d models, %d triangles, %.1f MB, %d models around the listener%s\n", meshes.Num(), tris, memory / 1048576.0,
		half.scene.instances.Num(), half.ready ? "" : ", level not complete yet" );
	common->Printf( "%.2f ms per update on %s, %d updates\n", averageMsec, thread ? "its own thread" : "the main thread", updateCount );
	waves.PrintInfo();
	if ( !roomValid ) {
		return;
	}
	common->Printf( "room: echo lasts %.2f / %.2f / %.2f s (low / mid / high), first echo %.0f ms, %.1f m between walls, critical distance %.2f m, %.0f%% open\n",
		room.decayTime[0], room.decayTime[1], room.decayTime[2], room.firstEcho * 1000.0f, room.meanFreePath, room.criticalDistance, room.openness * 100.0f );
	for ( int i = 1; i < world->emitters.Num(); i++ ) {
		const idSoundEmitterLocal *e = world->emitters[i];
		if ( !e || !e->playing || !e->acoustics.valid || e->realDistance >= e->maxDistance ) {
			continue;
		}
		const acousticPath_t &p = e->acoustics.path;
		const char *name = "";
		const char *note = "";
		channelAcoustics_t heard;
		heard.gain = heard.gainHF = heard.pitch = heard.echoPitch = 1.0f;
		heard.waveGain = heard.blur = 0.0f;
		for ( int j = 0; j < SOUND_MAX_CHANNELS; j++ ) {
			const idSoundChannel &chan = e->channels[j];
			if ( chan.triggerState && chan.soundShader ) {
				name = chan.soundShader->GetName();
				if ( chan.parms.soundShaderFlags & ( SSF_GLOBAL | SSF_NO_OCCLUSION ) ) {
					note = ", plays through walls by its sound shader";
				} else {
					ChannelAcoustics( e, &chan, chan.parms.maxDistance, heard );
				}
				break;
			}
		}
		common->Printf( "%4d: %5.1f m, straight %.4f %.4f %.4f, reflected %.4f %.4f %.4f, heard at %.1f dB, treble %.1f dB, waves %.1f dB over %.1f m, pitch %.3f, echo %.3f, blur %.0f%%%s%s  %s\n", i, e->realDistance,
			p.direct[0], p.direct[1], p.direct[2], p.indirect[0], p.indirect[1], p.indirect[2],
			20.0f * log10f( Max( 1e-4f, heard.gain ) ), 20.0f * log10f( Max( 1e-4f, heard.gain * heard.gainHF ) ),
			20.0f * log10f( Max( 1e-4f, heard.waveGain ) ), e->acoustics.wave.weight > 0.0f ? e->acoustics.wave.dist : 0.0f, heard.pitch, heard.echoPitch, heard.blur * 100.0f,
			e->portalBlocked ? ", door closed" : e->acoustics.window ? ", window" : "", note, name );
	}
}

/*
================================================================================================

	Mixer

================================================================================================
*/

/*
====================
DistanceFalloff
====================
*/
static float DistanceFalloff( float distance, float minDistance, float maxDistance ) {
	if ( distance >= maxDistance ) {
		return 0.0f;
	}
	if ( distance <= minDistance ) {
		return 1.0f;
	}
	const float frac = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( distance - minDistance ) / ( maxDistance - minDistance ) );
	return idSoundSystemLocal::s_quadraticFalloff.GetBool() ? frac * frac : frac;
}

/*
====================
FarFalloff

	The original volume, and behind it the quiet rest that reaches on
====================
*/
static float FarFalloff( float distance, float minDistance, float maxDistance, float reach ) {
	const float original = DistanceFalloff( distance, minDistance, maxDistance );
	if ( reach <= maxDistance || distance <= BLUR_CLEAR || distance >= reach ) {
		return original;
	}
	const float rest = BLUR_FAR_VOLUME * idMath::Sqrt( 1.0f - distance / reach ) * Min( 1.0f, ( distance - BLUR_CLEAR ) / BLUR_CLEAR );
	return Max( original, rest );
}

/*
====================
BlurOverDistance

	What a sound loses on its way, by the meters it really travelled: first the crisp highs, then the sharp attacks
	and the words, because more and more of it arrives over many ways at different times. The mixer plays that part
	through a thick, dark reverb (SendBlur) instead of straight.
====================
*/
static void BlurOverDistance( const idSoundChannel *chan, float way, channelAcoustics_t &out ) {
	way *= s_distanceBlur.GetFloat();
	if ( way <= BLUR_CLEAR || !idSoundTracer::BlurEnabled() ) {
		return;
	}
	const float clear = chan->IsSpeech() ? BLUR_CLEAR_VOICE : BLUR_CLEAR;
	const float t = idMath::ClampFloat( 0.0f, 1.0f, ( way - clear ) / ( BLUR_RUMBLE - clear ) );
	out.gainHF *= powf( 10.0f, -2.0f * t );
	out.blur = 0.99f * powf( t, 0.75f );
}

/*
====================
idSoundTracer::ChannelAcoustics

	Two ways to the listener, each with the original falloff over its own distance: the straight one with what the
	walls let through or what bends around them, and the one through the rooms (the portals the original sound
	system follows) with what the rooms reflect. In the open this is the original volume, up to the distance where
	FarFalloff takes over.
====================
*/
void idSoundTracer::ChannelAcoustics( const idSoundEmitterLocal *emitter, const idSoundChannel *chan, float maxDistance, channelAcoustics_t &out ) const {
	// An open doorway passes on this much even when no ray of the listener finds the way. The level's portals
	// also lead through windows, whose glass must not count as open.
	static const float doorway[ACOUSTIC_BANDS] = { 0.10f, 0.05f, 0.015f };
	// Most of the reflected sound arrives late and is heard as the room's reverb, which gets its share through
	// the effect slot. This is the most that the early part adds to the sound itself, so something behind a
	// pillar is still duller and quieter than in sight, also in a room that reflects nearly everything
	static const float earlyPart[ACOUSTIC_BANDS] = { 0.35f, 0.18f, 0.07f };

	const acousticPath_t &p = emitter->acoustics.path;
	const float minDistance = chan->parms.minDistance;
	const float reach = Reach( chan ) * ( maxDistance / Max( 0.01f, chan->parms.maxDistance ) );		// slow motion shortens it
	const float straight = FarFalloff( emitter->realDistance, minDistance, maxDistance, reach );
	const float around = FarFalloff( emitter->distance, minDistance, maxDistance, reach );
	const bool otherRoom = emitter->distance != emitter->realDistance;

	out.volume = Max( straight, around );
	out.gain = out.gainHF = 1.0f;
	out.useDir = false;
	out.waveGain = out.blur = 0.0f;
	out.pitch = out.echoPitch = 1.0f;

	const idSoundWorldLocal *world = emitter->soundWorld;
	const bool doppler = Doppler_Enabled();
	if ( doppler ) {
		idVec3 toSource = emitter->origin - world->listenerQU;
		toSource.Normalize();
		out.pitch = Doppler_Pitch( world->listenerMotion, toSource, emitter->motion, -toSource );
		out.echoPitch = Doppler_Pitch( world->listenerMotion, p.indirectDir, emitter->motion, p.indirectLeave );
	}
	if ( out.volume <= 0.0f ) {
		return;
	}
	if ( p.direct[ACOUSTIC_HIGH] >= 0.999f ) {
		BlurOverDistance( chan, emitter->realDistance, out );
		return;
	}
	const float scale = 1.0f / ( out.volume * out.volume );
	const float straightEnergy = straight * straight * scale;
	const float aroundEnergy = around * around * scale;

	// The waves were baked with every door open. A closed one stands on the way when the portals find no way at
	// all or one that is a lot longer.
	const wavePath_t &wave = emitter->acoustics.wave;
	bool useWaves = wave.weight > 0.0f && !emitter->portalBlocked && !( otherRoom && emitter->distance > wave.dist * 1.5f + 4.0f );
	if ( wave.dist < emitter->realDistance * 1.05f + 0.1f && p.direct[ACOUSTIC_MID] < 0.02f ) {
		useWaves = false;		// next to nothing comes through where it was in sight, so something stands there now
	}
	if ( wave.gain > 0.5f && p.direct[ACOUSTIC_MID] < 0.002f && p.indirect[ACOUSTIC_MID] < 0.005f ) {
		useWaves = false;		// something this loud would reach some of the listener's walls
	}
	float waveEnergy = 0.0f;
	if ( useWaves ) {
		waveEnergy = Square( Min( wave.gain, 1.41f ) * FarFalloff( wave.dist, minDistance, maxDistance, reach ) / out.volume );
	}

	float energy[ACOUSTIC_BANDS];
	float reflectedMid = 0.0f, doorwayMid = 0.0f;
	for ( int b = 0; b < ACOUSTIC_BANDS; b++ ) {
		const float reflected = earlyPart[b] * p.indirect[b] / ( 1.0f + p.indirect[b] );
		float opening = 0.0f;
		if ( otherRoom && !emitter->portalBlocked && !emitter->acoustics.window ) {
			opening = doorway[b] * aroundEnergy;
			if ( useWaves ) {
				// The waves know how much a low sound loses on this way, and higher ones lose at least as much more as
				// above. They say nothing about how much of those gets through, so this can only take away
				opening += ( Min( opening, waveEnergy * doorway[b] / doorway[ACOUSTIC_LOW] ) - opening ) * wave.weight;
			}
			opening = Max( 0.0f, opening - reflected * aroundEnergy );
		}
		energy[b] = idMath::ClampFloat( 0.0f, 1.0f, p.direct[b] * straightEnergy + reflected * aroundEnergy + opening );
		if ( b == ACOUSTIC_MID ) {
			reflectedMid = reflected * aroundEnergy;
			doorwayMid = opening;
		}
	}
	// OpenAL's low pass filter knows two gains; the lower one takes the mean of low and mid
	const float low = sqrtf( energy[ACOUSTIC_LOW] * energy[ACOUSTIC_MID] );
	out.gain = sqrtf( low );
	out.gainHF = low > 1e-8f ? idMath::ClampFloat( 0.0f, 1.0f, sqrtf( energy[ACOUSTIC_HIGH] / low ) ) : 0.0f;

	const float directMid = p.direct[ACOUSTIC_MID] * straightEnergy;
	out.dir = p.directDir * directMid + p.indirectDir * reflectedMid;
	idVec3 toDoor( 0.0f, 0.0f, 0.0f );
	if ( doorwayMid > 0.0f ) {
		toDoor = emitter->spatializedOrigin - world->listenerQU;
		toDoor.Normalize();
		out.dir += toDoor * doorwayMid;
	}

	if ( doppler && directMid + reflectedMid + doorwayMid > 1e-6f ) {
		// one voice can't have the pitch of every way, so it gets their mean, the loudest counts most
		float sum = directMid * Doppler_Pitch( world->listenerMotion, p.directDir, emitter->motion, p.directLeave ) + reflectedMid * out.echoPitch;
		if ( doorwayMid > 0.0f ) {
			idVec3 leave = emitter->portalPoints.Num() ? emitter->portalPoints[0] - emitter->origin : -toDoor;
			leave.Normalize();
			sum += doorwayMid * Doppler_Pitch( world->listenerMotion, toDoor, emitter->motion, leave );
		}
		out.pitch = sum / ( directMid + reflectedMid + doorwayMid );
	}

	// what the filter can't give to the low part alone
	const float more = waveEnergy - out.gain * out.gain;
	if ( more > 0.0f ) {
		out.waveGain = Min( 1.0f, sqrtf( more ) * wave.weight );
		if ( directMid + reflectedMid + doorwayMid <= 1e-6f ) {
			out.dir = wave.dir;		// low sounds tell little about the direction, so only when nothing else does
		}
	}
	out.useDir = out.dir.Normalize() > 1e-6f;

	// every way counts by how much of the sound it brings
	const float bent = reflectedMid + doorwayMid;
	const float wavesMid = more > 0.0f ? more * wave.weight : 0.0f;
	const float sum = directMid + bent + wavesMid;
	float way = emitter->realDistance;
	if ( sum > 1e-8f ) {
		way = directMid * emitter->realDistance + bent * emitter->distance;
		if ( wavesMid > 0.0f ) {
			way += wavesMid * wave.dist;		// holds nothing without waves
		}
		way /= sum;
	}
	BlurOverDistance( chan, way, out );
}

/*
====================
idSoundTracer::ReverbSend

	Close to a source it drowns its own echo, beyond the critical distance the echo is louder.
====================
*/
float idSoundTracer::ReverbSend( float distance ) const {
	const float ratio = distance / Max( 0.05f, room.criticalDistance );
	return sqrtf( ratio * ratio / ( 1.0f + ratio * ratio ) );
}

/*
====================
idSoundTracer::SetFilter

	One filter object is enough: a source copies its settings when it is attached
====================
*/
void idSoundTracer::SetFilter( float gain, float gainHF ) {
	if ( !filter && !alFailed ) {
		alGetError();
		soundSystemLocal.alGenFilters( 1, &filter );
		if ( alGetError() != AL_NO_ERROR ) {
			filter = 0;
			alFailed = true;
			return;
		}
		soundSystemLocal.alFilteri( filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS );
	}
	if ( filter ) {
		soundSystemLocal.alFilterf( filter, AL_LOWPASS_GAIN, idMath::ClampFloat( 0.0f, 1.0f, gain ) );
		soundSystemLocal.alFilterf( filter, AL_LOWPASS_GAINHF, idMath::ClampFloat( 0.0f, 1.0f, gainHF ) );
	}
}

/*
====================
idSoundTracer::UpdateReverb

	Describes the traced room to OpenAL's reverb
====================
*/
void idSoundTracer::UpdateReverb( ALuint slot, const idMat3 &listenerAxis ) {
	if ( !effect && !alFailed ) {
		alGetError();
		soundSystemLocal.alGenEffects( 1, &effect );
		if ( alGetError() == AL_NO_ERROR ) {
			soundSystemLocal.alEffecti( effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB );
		}
		if ( alGetError() != AL_NO_ERROR ) {
			effect = 0;
			alFailed = true;
		}
		effectSet = false;
	}
	if ( !effect ) {
		return;
	}
	const int now = Sys_Milliseconds();
	if ( effectSet && now >= lastEffectTime && now - lastEffectTime < 100 ) {
		return;
	}

	static const ALenum names[] = {
		AL_EAXREVERB_DECAY_TIME, AL_EAXREVERB_DECAY_HFRATIO, AL_EAXREVERB_DECAY_LFRATIO, AL_EAXREVERB_GAIN,
		AL_EAXREVERB_REFLECTIONS_GAIN, AL_EAXREVERB_REFLECTIONS_DELAY, AL_EAXREVERB_LATE_REVERB_GAIN, AL_EAXREVERB_LATE_REVERB_DELAY,
		AL_EAXREVERB_ECHO_TIME, AL_EAXREVERB_ECHO_DEPTH, AL_EAXREVERB_GAINHF, AL_EAXREVERB_DENSITY, AL_EAXREVERB_DIFFUSION
	};
	const int NUM_NAMES = sizeof( names ) / sizeof( names[0] );
	float v[16];
	const float decay = Max( 0.1f, room.decayTime[ACOUSTIC_MID] );
	const float closed = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - room.openness );
	v[0] = idMath::ClampFloat( 0.1f, 20.0f, decay );
	v[1] = idMath::ClampFloat( 0.1f, 2.0f, room.decayTime[ACOUSTIC_HIGH] / decay );
	v[2] = idMath::ClampFloat( 0.1f, 2.0f, room.decayTime[ACOUSTIC_LOW] / decay );
	v[3] = 0.7f * sqrtf( closed );	// about 14 dB below a sound 5 m away in a metal room, at the default s_alReverbGain
	v[4] = 0.6f;
	v[5] = idMath::ClampFloat( 0.0f, 0.3f, room.firstEcho );
	v[6] = 1.0f;
	v[7] = idMath::ClampFloat( 0.0f, 0.1f, room.meanFreePath / 343.0f );
	// in halls single echoes can be told apart
	v[8] = idMath::ClampFloat( 0.075f, 0.25f, 2.0f * room.meanFreePath / 343.0f );
	v[9] = idMath::ClampFloat( 0.0f, 0.4f, ( room.meanFreePath - 6.0f ) * 0.03f );
	v[10] = 0.8f;
	v[11] = 1.0f;
	v[12] = 1.0f;
	// OpenAL wants the direction as right, up, front
	const idVec3 walls = room.nearWalls * 0.8f;
	v[13] = -( walls * listenerAxis[1] );
	v[14] = walls * listenerAxis[2];
	v[15] = walls * listenerAxis[0];

	bool changed = !effectSet;
	for ( int i = 0; i < 16 && !changed; i++ ) {
		const float tolerance = i >= 13 ? 0.05f : i == 5 || i == 7 ? 0.002f : 0.01f + 0.04f * idMath::Fabs( lastEffect[i] );
		changed = idMath::Fabs( v[i] - lastEffect[i] ) > tolerance;
	}
	if ( !changed ) {
		return;
	}
	alGetError();
	for ( int i = 0; i < NUM_NAMES; i++ ) {
		soundSystemLocal.alEffectf( effect, names[i], v[i] );
	}
	soundSystemLocal.alEffectfv( effect, AL_EAXREVERB_REFLECTIONS_PAN, &v[13] );
	soundSystemLocal.alAuxiliaryEffectSloti( slot, AL_EFFECTSLOT_EFFECT, effect );
	const ALenum e = alGetError();
	if ( e != AL_NO_ERROR ) {
		common->Warning( "Ray traced sound: OpenAL refused the reverb: 0x%x", e );
		alFailed = true;
		soundSystemLocal.alDeleteEffects( 1, &effect );
		effect = 0;
		return;
	}
	memcpy( lastEffect, v, sizeof( lastEffect ) );
	lastEffectTime = now;
	effectSet = true;
}

/*
====================
idSoundTracer::SendWaves

	The low part of a source, around its own filter. OpenAL's filters can't let only low sounds through that steeply,
	so they go over an equalizer that turns everything else down and a slot that turns all of it down once more.

	Waves this long reach both ears equally loud. OpenAL would pan them like any other sound, on headphones nearly
	all to one ear, so a second slot plays them from the middle. The rest of the sound tells where it comes from.
	Surround speakers don't need that: every ear hears each of them, and the middle would be the center speaker alone.
====================
*/
bool idSoundTracer::SendWaves( ALuint source, float gain ) {
	if ( !waveSlot && !waveFailed && gain > 0.0f ) {
		ALCint sends = 0;
		alcGetIntegerv( soundSystemLocal.openalDevice, ALC_MAX_AUXILIARY_SENDS, 1, &sends );
		alGetError();
		if ( sends >= 2 ) {
			soundSystemLocal.alGenEffects( 1, &waveEffect );
			soundSystemLocal.alGenAuxiliaryEffectSlots( 1, &waveSlot );
			// steeper than this and the equalizer's phase shift would take a hole out of the sum around 200 Hz
			soundSystemLocal.alEffecti( waveEffect, AL_EFFECT_TYPE, AL_EFFECT_EQUALIZER );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_LOW_GAIN, 7.943f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_LOW_CUTOFF, 200.0f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID1_GAIN, 0.35f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID1_CENTER, 700.0f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID1_WIDTH, 1.0f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID2_GAIN, 0.35f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID2_CENTER, 1600.0f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_MID2_WIDTH, 1.0f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_HIGH_GAIN, 0.126f );
			soundSystemLocal.alEffectf( waveEffect, AL_EQUALIZER_HIGH_CUTOFF, 4000.0f );
			soundSystemLocal.alAuxiliaryEffectSloti( waveSlot, AL_EFFECTSLOT_EFFECT, waveEffect );
			soundSystemLocal.alAuxiliaryEffectSlotf( waveSlot, AL_EFFECTSLOT_GAIN, 0.126f );
			ALCint mode = 0;
			if ( idSoundSystemLocal::alOutputModeAvailable ) {
				alcGetIntegerv( soundSystemLocal.openalDevice, ALC_OUTPUT_MODE_SOFT, 1, &mode );
			}
			const bool surround = mode >= 0x1503 && mode <= ALC_SURROUND_7_1_SOFT;		// from four speakers on
			if ( !surround && alcIsExtensionPresent( soundSystemLocal.openalDevice, "ALC_EXT_DEDICATED" ) && alIsExtensionPresent( "AL_SOFT_effect_target" )
					&& alGetError() == AL_NO_ERROR ) {
				soundSystemLocal.alGenEffects( 1, &waveCenterEffect );
				soundSystemLocal.alGenAuxiliaryEffectSlots( 1, &waveCenterSlot );
				soundSystemLocal.alEffecti( waveCenterEffect, AL_EFFECT_TYPE, AL_EFFECT_DEDICATED_DIALOGUE );
				soundSystemLocal.alEffectf( waveCenterEffect, AL_DEDICATED_GAIN, 1.0f );
				soundSystemLocal.alAuxiliaryEffectSloti( waveCenterSlot, AL_EFFECTSLOT_EFFECT, waveCenterEffect );
				soundSystemLocal.alAuxiliaryEffectSloti( waveSlot, AL_EFFECTSLOT_TARGET_SOFT, waveCenterSlot );
			}
		}
		if ( sends < 2 || alGetError() != AL_NO_ERROR ) {
			common->Warning( "Baked sound waves: this OpenAL has no second effect for them" );
			FreeWaveEffect();
			waveFailed = true;
		}
	}
	if ( !waveSlot || gain <= 0.0f ) {
		alSource3i( source, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, 1, AL_FILTER_NULL );
		return false;
	}
	SetFilter( gain, 0.3f );		// much less would shift the phase of the low part, too
	alSource3i( source, AL_AUXILIARY_SEND_FILTER, waveSlot, 1, filter );
	return true;
}

/*
====================
idSoundTracer::SendBlur

	The smeared part of a far sound. A reverb without single echoes: it only pulls the sound apart in time, so beats
	and words run into each other. All far sounds share it.
====================
*/
bool idSoundTracer::SendBlur( ALuint source, float gain, float gainHF ) {
	if ( !blurSlot && !blurFailed && gain > 0.0f ) {
		ALCint sends = 0;
		alcGetIntegerv( soundSystemLocal.openalDevice, ALC_MAX_AUXILIARY_SENDS, 1, &sends );
		alGetError();
		if ( sends >= 3 ) {
			static const struct { ALenum name; float value; } settings[] = {
				{ AL_EAXREVERB_DENSITY, 1.0f }, { AL_EAXREVERB_DIFFUSION, 1.0f }, { AL_EAXREVERB_GAIN, 1.0f },
				{ AL_EAXREVERB_GAINHF, 0.25f }, { AL_EAXREVERB_HFREFERENCE, 2500.0f },
				{ AL_EAXREVERB_DECAY_TIME, 1.4f }, { AL_EAXREVERB_DECAY_HFRATIO, 0.5f }, { AL_EAXREVERB_DECAY_LFRATIO, 1.0f },
				{ AL_EAXREVERB_REFLECTIONS_GAIN, 0.0f }, { AL_EAXREVERB_REFLECTIONS_DELAY, 0.0f },
				{ AL_EAXREVERB_LATE_REVERB_GAIN, BLUR_LATE_GAIN }, { AL_EAXREVERB_LATE_REVERB_DELAY, 0.0f }
			};
			soundSystemLocal.alGenEffects( 1, &blurEffect );
			soundSystemLocal.alGenAuxiliaryEffectSlots( 1, &blurSlot );
			soundSystemLocal.alEffecti( blurEffect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB );
			for ( int i = 0; i < (int)( sizeof( settings ) / sizeof( settings[0] ) ); i++ ) {
				soundSystemLocal.alEffectf( blurEffect, settings[i].name, settings[i].value );
			}
			soundSystemLocal.alAuxiliaryEffectSloti( blurSlot, AL_EFFECTSLOT_EFFECT, blurEffect );
		}
		if ( sends < 3 || alGetError() != AL_NO_ERROR ) {
			common->Warning( "Blur over distance: this OpenAL has no third effect for it, far sounds only lose their highs" );
			FreeBlurEffect();
			blurFailed = true;
		}
	}
	if ( !blurSlot || gain <= 0.0f ) {
		alSource3i( source, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, 2, AL_FILTER_NULL );
		return false;
	}
	SetFilter( gain, gainHF );
	alSource3i( source, AL_AUXILIARY_SEND_FILTER, blurSlot, 2, filter );
	return true;
}

/*
====================
idSoundTracer::FreeBlurEffect
====================
*/
void idSoundTracer::FreeBlurEffect( void ) {
	if ( blurSlot ) {
		soundSystemLocal.alAuxiliaryEffectSloti( blurSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
		soundSystemLocal.alDeleteAuxiliaryEffectSlots( 1, &blurSlot );
		blurSlot = 0;
	}
	if ( blurEffect ) {
		soundSystemLocal.alDeleteEffects( 1, &blurEffect );
		blurEffect = 0;
	}
}

/*
====================
idSoundTracer::FreeWaveEffect
====================
*/
void idSoundTracer::FreeWaveEffect( void ) {
	if ( waveSlot ) {
		soundSystemLocal.alAuxiliaryEffectSloti( waveSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
		soundSystemLocal.alDeleteAuxiliaryEffectSlots( 1, &waveSlot );
		waveSlot = 0;
	}
	if ( waveEffect ) {
		soundSystemLocal.alDeleteEffects( 1, &waveEffect );
		waveEffect = 0;
	}
	// only after the slot that plays into it
	if ( waveCenterSlot ) {
		soundSystemLocal.alAuxiliaryEffectSloti( waveCenterSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
		soundSystemLocal.alDeleteAuxiliaryEffectSlots( 1, &waveCenterSlot );
		waveCenterSlot = 0;
	}
	if ( waveCenterEffect ) {
		soundSystemLocal.alDeleteEffects( 1, &waveCenterEffect );
		waveCenterEffect = 0;
	}
}

/*
====================
idSoundTracer::ShowWaves
====================
*/
void idSoundTracer::ShowWaves( idSoundWorldLocal *world ) {
	if ( halves[front].ready ) {
		waves.Show( world, halves[front].scene );
	}
}

/*
====================
idSoundTracer::BakeWaves
====================
*/
void idSoundTracer::BakeWaves( const idSoundWorldLocal *world, bool stop ) {
	if ( stop ) {
		waves.StopBake();
	} else {
		waves.StartBake( world );
	}
}

/*
====================
idSoundTracer::FreeAL
====================
*/
void idSoundTracer::FreeAL( void ) {
	FreeBlurEffect();
	FreeWaveEffect();
	if ( filter ) {
		soundSystemLocal.alDeleteFilters( 1, &filter );
		filter = 0;
	}
	if ( effect ) {
		soundSystemLocal.alDeleteEffects( 1, &effect );
		effect = 0;
	}
	effectSet = false;
}

