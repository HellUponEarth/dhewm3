/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SND_WAVEBAKE_H__
#define __SND_WAVEBAKE_H__

#include "sound/snd_waves.h"

/*
===============================================================================

	The engine's side of the baked sound waves (snd_waves.cpp): the files, the baking in the background and
	the debug view. idSoundTracer owns one of these and uses its waves on the tracer thread.

	bakeSoundWaves copies the level's walls and everything that never moves, then works on threads of its own
	while the game goes on. The result lies next to the map as maps/<map>.waves.

===============================================================================
*/

class idSoundWorldLocal;
class idRenderWorldLocal;
class idRenderModel;

class idSoundWaveBake;

const int WAVE_MAX_FRONTS = 8;			// sounds the debug view follows at once

/*
===============================================================================

	idSoundWaves

	The waves of the loaded level: loads them, bakes them in the background and draws them for the debug view.

===============================================================================
*/

class idSoundWaves {
public:
	idAcousticWaves *		waves;			// NULL: this level has none. Only changes while the tracer thread is idle

							idSoundWaves( void );
							~idSoundWaves( void );

	// main thread, all of them
	void					Load( const idRenderWorldLocal *rw );	// in the background
	void					FinishLoad( void );
	void					Free( void );
	void					StartBake( const idSoundWorldLocal *world );
	void					StopBake( void );
	idAcousticWaves *		FinishBake( void );		// the new waves once they are done, else NULL
	void					Use( idAcousticWaves *newWaves );
	void					PrintInfo( void ) const;

	// s_showWaves
	void					Show( idSoundWorldLocal *world, const idAcousticScene &scene );
	void					Hide( void );
	bool					IsViewModel( const idRenderModel *model ) const { return model == viewModel && viewModel; }

private:
	// a sound that spreads through the level in the debug view
	typedef struct {
		int					emitter;		// 0 = free
		int					serial;
		int					startTime;		// game time
		idVec3				origin;
		int					probe;
		float				offset;			// Doom units from the source to the listening point
	} waveFront_t;

	class idSoundWaveLoad *	load;
	idSoundWaveBake *		bake;
	waveFront_t				fronts[WAVE_MAX_FRONTS];
	idRenderModel *			viewModel;
	qhandle_t				viewDef;
	idRenderWorld *			viewWorld;
	int						viewTime;

	static bool				ViewCallback( struct renderEntity_s *entity, const struct renderView_s *view );
	static idStr			FileName( const idRenderWorldLocal *rw );
	static int				LevelHash( const idRenderWorldLocal *rw );
	void					Save( const idAcousticWaves &out, const char *fileName, int levelHash ) const;
};

#endif /* !__SND_WAVEBAKE_H__ */
