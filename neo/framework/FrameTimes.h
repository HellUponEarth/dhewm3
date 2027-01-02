/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Where the time of a frame goes, on the processor and on the graphics card. While the game runs slower than
// com_slowLogFps it writes that to the log by itself, so nobody has to type a command in the middle of a fight.
// The benchmark reads the same sums.

#ifndef __FRAMETIMES_H__
#define __FRAMETIMES_H__

typedef enum {
	FRAMETIME_GAME,			// game logic, all tics of the frame
	FRAMETIME_FRONTEND,		// building the views
	FRAMETIME_BACKEND,		// recording and submitting them, waits not included; runs beside the game logic
	FRAMETIME_GPUWAIT,		// the back end waited until the graphics card had finished an older frame
	FRAMETIME_DISPLAY,		// the back end waited for the display (vsync)
	FRAMETIME_SYNC,			// the main thread waited for the render thread
	FRAMETIME_LIMIT,		// waited on purpose: frame limit, or no tic due
	FRAMETIME_DELAY,		// waited before the frame so that it needn't wait for the graphics card, see Com_DelayFrame()
	FRAMETIME_COUNT
} frameTime_t;

// from any thread; a few atomic additions per frame
void		FrameTimes_Add( frameTime_t what, double ms );
void		FrameTimes_AddTic( void );
double		FrameTimes_Ms( frameTime_t what );		// since the program started: take the difference
int			FrameTimes_Tics( void );

// How old the mouse position is that a picture shows, when the graphics card has finished it. The main thread says when the
// mouse was read for the view it builds, the back end takes that along with the frame.
void		MouseDelay_Read( double time );
void		MouseDelay_HandOver( void );		// the view goes to the back end, which has finished the frame before
double		MouseDelay_TakeRead( void );		// 0 = the frame shows no view of the player
void		MouseDelay_Finished( double time );	// a frame with this mouse position is done

// what FRAMETIME_BACKEND is made of. Its sum alone left open which part of the
// renderer was slow on a player's machine, where nobody can attach a profiler.
typedef enum {
	RENDERSTEP_RELIEF,		// 3D wall meshes: taking finished ones over, asking for new ones
	RENDERSTEP_SCENE,		// the view's list of meshes, instances and materials, new meshes included
	RENDERSTEP_RAYTRACING,	// choosing and making acceleration structures
	RENDERSTEP_LIGHTING,	// setting up the lighting, reflection and bounce light passes
	RENDERSTEP_EFFECTS,		// setting up smoke, blood, particles
	RENDERSTEP_RECORD,		// recording the passes, on several threads
	RENDERSTEP_SUBMIT,		// handing them to the driver
	RENDERSTEP_SURFACES,	// what is drawn one by one: glass, particles, decals, HUD
	RENDERSTEP_POST,		// post processing
	RENDERSTEP_FINISH,		// end of the frame: last submit, cleaning up
	// what FRAMETIME_FRONTEND is made of, on the main thread, for the main view
	VIEWSTEP_FIND,			// which rooms, lights and models are in sight
	VIEWSTEP_LIGHTS,		// the lights
	VIEWSTEP_SMOKE,			// what becomes volumetric smoke, and what it hits
	VIEWSTEP_BODIES,		// posing monsters and other animated models, on several threads
	VIEWSTEP_MODELS,		// all other models: particles, screens, liquids, and the list of surfaces
	VIEWSTEP_DECALS,		// blood stains and bullet holes
	VIEWSTEP_GLASS,			// what windows mirror
	VIEWSTEP_SUBVIEWS,		// mirrors and camera screens: whole views of their own
	RENDERSTEP_COUNT,
	RENDERSTEP_FIRST_VIEW = VIEWSTEP_FIND
} renderStep_t;

void		RenderStep_Add( renderStep_t step, double ms );
double		RenderStep_Ms( renderStep_t step );			// since the program started
const char *RenderStep_Name( renderStep_t step );

// A single model can cost more than all others together, so the slowest one is remembered by name. Main thread only.
void		ViewStep_Model( const char *name, double ms );

// The same for the render thread's scene step: what a model took there, and how much of it was copied for this frame alone
// because its mesh isn't on the graphics card. Only counted while SlowLog_Measuring().
bool		SlowLog_Measuring( void );
void		SceneStep_Model( const char *name, double ms, size_t copiedBytes );

/*
===============================================================================

	idStepWatch

	Adds the time since the last call (or since it was made) to a step

===============================================================================
*/

class idStepWatch {
public:
				idStepWatch( void );
	void		Step( renderStep_t step );
private:
	double		last;
};

/*
===============================================================================

	idViewStepWatch

	The same for the steps of a view; does nothing when it is off

===============================================================================
*/

class idViewStepWatch {
public:
	explicit	idViewStepWatch( bool on );
	void		Step( renderStep_t step );
	void		Restart( void );
private:
	bool		on;
	double		last;
};

// memory the renderer asked the driver for; every request goes to the operating system, which can take long
#ifdef D3_VULKAN
void		VK_MemoryRequests( int &requests, double &ms, int &live );
// shaders that were prepared for the graphics card in play, which should have happened while loading (vk_common.cpp)
void		VK_LatePipelines( int &made, double &ms );
#else
inline void	VK_LatePipelines( int &made, double &ms ) { made = 0; ms = 0.0; }
inline void	VK_MemoryRequests( int &requests, double &ms, int &live ) { requests = live = 0; ms = 0.0; }
#endif

void		SlowLog_Frame( void );					// once per frame, on the main thread
void		SlowLog_File( const char *name );		// a file was opened; from any thread
void		SlowLog_LevelStarts( void );			// a level is loaded, its first frame comes next

#endif /* !__FRAMETIMES_H__ */
