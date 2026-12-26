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

// Code Modification - Benchmark ///////////////////////////////////////////////////////////////////////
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

// called by the renderer
bool	R_Stats_Collecting( void );
void	R_Stats_AddFrontEnd( double ms );
void	R_Stats_AddBackEnd( double ms );
// video memory: used by this process, allowed by the system, size of the card. False = unknown.
bool	R_Stats_VideoMemory( int *usedMB, int *budgetMB, int *cardMB );

#endif /* !__RENDERSTATS_H__ */
// End of Code Modification - Benchmark ////////////////////////////////////////////////////////////////
