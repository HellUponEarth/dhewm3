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

#ifndef __SND_RAYTRACE_H__
#define __SND_RAYTRACE_H__

#include "sound/snd_acoustics.h"

// Code Modification - Ray Traced Sound ////////////////////////////////////////////////////////////////
/*
===============================================================================

	Ray traced sound (s_rayTracing): the connection between the sound world and snd_acoustics.cpp.

	Main thread, once per frame (idSoundWorldLocal::ForegroundUpdate): Collect() takes over what the tracer
	thread has finished, EmitterUpdate() moves every playing emitter smoothly to its newest result, and
	StartUpdate() hands the thread its next job: where the level's models, the listener and the sources are.
	No call ever waits for the thread, a slow update only makes the results a bit older.

	The mixer (idSoundWorldLocal::AddChannelContribution, async thread) turns the results into a volume, a
	low pass filter and a direction per channel, and the room into OpenAL's reverb.

===============================================================================
*/

class idSoundWorldLocal;
class idSoundEmitterLocal;
class idRenderModel;
struct renderEntity_s;

// what an emitter remembers
typedef struct {
	bool					valid;			// path holds something
	bool					traced;			// by the tracer thread, not only the quick estimate
	int						serial;			// tells a recycled emitter from the one a result was traced for
	int						lastUpdate;		// update that traced it last
	acousticPath_t			target;
	acousticPath_t			path;			// follows the target, used by the mixer
	bool					window;			// the way through the portals is closed by glass
} emitterAcoustics_t;

// what the mixer does with a channel
typedef struct {
	float					volume;			// falloff over the distance
	float					gain;			// low pass filter: everything
	float					gainHF;			// low pass filter: high frequencies, on top of gain
	idVec3					dir;			// unit, where the sound comes from
	bool					useDir;			// false: from its real origin
} channelAcoustics_t;

const int RT_MAX_PORTALS = 10;				// the most that idSoundWorldLocal::ResolveOrigin follows

class idSoundTracer {
public:
							idSoundTracer( void );
							~idSoundTracer( void );

	static void				UpdateConfig( void );
	static bool				IsEnabled( void );
	static bool				OcclusionEnabled( void );
	static bool				ReverbEnabled( void );

	// main thread
	void					Reset( void );		// a new level; waits for the thread
	void					Collect( idSoundWorldLocal *world );
	void					EmitterUpdate( idSoundEmitterLocal *emitter );
	void					StartUpdate( idSoundWorldLocal *world );
	void					PrintInfo( const idSoundWorldLocal *world );

	// mixer
	bool					HasRoom( void ) const { return roomValid; }
	void					ChannelAcoustics( const idSoundEmitterLocal *emitter, float minDistance, float maxDistance, channelAcoustics_t &out ) const;
	float					ReverbSend( float distance ) const;
	void					UpdateReverb( ALuint slot, const idMat3 &listenerAxis );
	void					SetFilter( float gain, float gainHF );
	ALuint					GetFilter( void ) const { return filter; }
	void					DetachReverb( void ) { effectSet = false; }
	void					FreeAL( void );

private:
	typedef struct {
		int					emitter;
		int					serial;
		idVec3				origin;
		idVec3				portalPoints[RT_MAX_PORTALS];
		int					numPortalPoints;
		acousticPath_t		path;
		bool				window;
	} source_t;

	// one half is read by the main thread while the tracer thread fills the other one
	typedef struct {
		idAcousticScene		scene;
		idAcousticListener	listener;
		idAcousticArray<source_t>	sources;
		bool				ready;				// the scene and the listener are complete
	} half_t;

	typedef struct {
		const idRenderModel *	model;
		const void *		signature;			// changes when the model is reloaded or its memory is reused
		int					numIndexes;
		int					changes;			// how often it was copied again
		int					lastUsed;			// update
		idAcousticMesh *	mesh;
	} meshEntry_t;

	static int				ThreadMain( void *data );
	void					RunUpdate( void );
	bool					IsBusy( void );
	void					WaitUntilIdle( void );
	void					StartThread( void );
	void					StopThread( void );
	void					FreeMeshes( void );
	void					FreeUnusedMeshes( void );

	idAcousticMesh *		FindMesh( const idRenderModel *model, int &triBudget );
	static bool				WindowOnTheWay( const idAcousticScene &scene, const idVec3 &source, const idVec3 *points, int numPoints, const idVec3 &listener );
	static bool				CopyModel( const idRenderModel *model, idAcousticMesh *mesh );

	half_t					halves[2];
	int						front;				// the main thread's half

	typedef struct {
		const idAcousticMesh *	mesh;
		idVec3				origin;
		idMat3				axis;
	} jobInstance_t;

	// the job of the tracer thread, written while it is idle
	bool					jobReady;			// every part of the level is in it
	idAcousticArray<jobInstance_t>	jobInstances;
	idVec3					jobListener;
	int						jobRays;
	int						jobBounces;
	float					jobAbsorption;
	int						jobSeed;
	idList<idAcousticMesh *>	jobMeshes;		// to build
	double					jobMsec;			// how long it took

	void *					thread;
	void *					lock;
	void *					wake;
	void *					done;
	bool					busy;
	bool					quit;
	bool					noThread;			// couldn't start one: updates run on the main thread

	// main thread
	idHashIndex				meshHash;
	idList<meshEntry_t>		meshes;
	idList<idAcousticMesh *>	oldMeshes;		// replaced ones, in use by a scene until the next update
	idStr					mapName;
	const idRenderModel *	firstModel;
	int						lastUpdateTime;
	int						lastFrameTime;
	float					frameBlend;			// how far results move to their target in this frame
	int						updateCount;
	int						nextSerial;
	double					averageMsec;

	// main thread writes, mixer reads, both under the sound system's critical section
	acousticRoom_t			room;
	bool					roomValid;

	// mixer
	ALuint					filter;
	ALuint					effect;
	bool					alFailed;
	bool					effectSet;
	int						lastEffectTime;
	float					lastEffect[16];
};

// End of Code Modification - Ray Traced Sound /////////////////////////////////////////////////////////

#endif /* !__SND_RAYTRACE_H__ */
