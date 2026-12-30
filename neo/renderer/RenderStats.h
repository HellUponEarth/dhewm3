/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// What the renderer measured over a number of frames, for the benchmark command (framework/Benchmark.cpp).
// Nothing is collected outside a capture, so normal play pays nothing for it.

#ifndef __RENDERSTATS_H__
#define __RENDERSTATS_H__

typedef struct {
	char		name[64];
	float		avgMs;
	float		worstMs;
	bool		counted;		// part of the frame's GPU total; false = overlaps it (async compute) or is a detail of another line
} renderPassTime_t;

typedef struct {
	char		gpuName[256];
	char		driver[64];
	int			frames;			// frames the GPU times come from
	float		gpuMs;			// average GPU time of a frame
	float		gpuWholeMs;		// average time from the start of its first pass to the end of its last one
	float		gpuWorstMs;
	float		frontEndMs;		// average CPU time per frame of building the views
	float		backEndMs;		// average CPU time per frame of recording and submitting them, waits for the GPU not included
	int			renderWidth;
	int			renderHeight;
	int			outputWidth;
	int			outputHeight;
	int			clusters;		// average clusters (up to 124 triangles each) that survived culling
	int			visibleInstances;
	float		copiedMB;		// vertexes and indexes copied to the graphics card per frame, for draws outside the visibility buffer
	int			memoryUsedMB;	// video memory of this process, 0 = the driver doesn't tell
	int			memoryBudgetMB;	// what the system lets it use right now
	int			memoryCardMB;	// what the card has
} renderStats_t;

// starts collecting; frames that are already on the GPU are left out
void	R_Stats_Begin( void );
// frames collected so far
int		R_Stats_Frames( void );
void	R_Stats_End( renderStats_t &stats, idList<renderPassTime_t> &passes );

// the 3D view is drawn at the largest resolution the settings allow, whatever it costs
void	R_Stats_HoldResolution( bool hold );
// the camera of the last main view, false = there was none
bool	R_Stats_View( idVec3 &origin, idMat3 &axis );

// What a headset would have to show, drawn into the window: one or both eyes side by side, at the size of a Quest 3's
// screens. For the benchmark's vrTest only, there is no headset support behind it. 0 eyes = the normal picture.
// The scale is what the 3D view is drawn at, per axis. The settings stay as they are.
static const int	EYE_WIDTH = 2064;
static const int	EYE_HEIGHT = 2208;
static const float	EYE_FOV_Y = 96.0f;
static const float	EYE_DISTANCE = 2.5f;	// between the eyes, 63 mm
void	R_Stats_SetEyes( int eyes, float scale );	// from the next frame on
int		R_Stats_Eyes( void );

// called by the renderer
void	R_Stats_BeginEyes( void );		// at the start of a frame, while the render thread rests: it reads them too
bool	R_Stats_Collecting( void );
void	R_Stats_AddFrontEnd( double ms );
void	R_Stats_AddBackEnd( double ms );
// video memory: used by this process, allowed by the system, size of the card. False = unknown.
bool	R_Stats_VideoMemory( int *usedMB, int *budgetMB, int *cardMB );

#endif /* !__RENDERSTATS_H__ */
