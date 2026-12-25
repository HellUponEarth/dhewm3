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

#ifndef __FLUIDGPU_H__
#define __FLUIDGPU_H__

// Code Modification - GPU Blood Fluid: what the fluid's thread (framework/FluidService.cpp) and the renderer
// (renderer/Vulkan/vk_fluid.cpp) hand to each other when the blood is simulated on the graphics card.
//
// Why there still is a thread: throwing new drops, choosing the places of stains and telling the game which meshes changed
// need the processor, but take microseconds. What grew with the amount of blood - neighbours, collisions, the surface - is
// done by renderer/Vulkan/shaders/fluid_*.comp.
//
// Everything is handed over whole through queues, so no side waits for the other. The blood is some frames behind the game:
//   game -> Step() -> packet -> the next frame's "blood" pass -> result once the card is done -> Collect() -> game.
// Plain C++ like FluidSim.h, and in the fluid's own units.
#include <stdint.h>
#include <memory>
#include <vector>

namespace fluid {

const int GPU_MAX_REGIONS	= 256;		// fluid_common.glsl MAX_REGIONS
const int GPU_HISTOGRAM		= 128;		// HISTOGRAM
const int GPU_MAX_TOUCHES	= 4096;

// ---- the same in fluid_common.glsl ----
struct GpuDrop {
	float		pos[4], vel[4], normal[4], shownPos[4], shape[4], old[4];
	uint32_t	bits[4];
};
struct GpuTri { float a[4], b[4], c[4], d[4]; };
struct GpuCollider {
	float		halfExtents[4], origin[4], axis[3][4], prevOrigin[4], prevAxis[3][4], mins[4], maxs[4];
	uint32_t	mesh[4];
};
struct GpuTouch { float pos[4], place[4], normal[4], velocity[4]; };
struct GpuRegion {
	uint32_t	key, hash, drops, unused;
	int32_t		mins[3], maxs[3];		// game units * 16
	uint32_t	first[2], count[2];		// vertexes, indexes
	uint32_t	unused2[2];
};
// ---- end of what is the same ----

// one TriMesh with its place in the renderer's buffers. They only grow, until a packet has another epoch.
struct GpuMesh {
	uint32_t				firstTri, firstCell, firstRef;
	uint32_t				mask;		// cells - 1
	std::vector<GpuTri>		tris;
	std::vector<uint32_t>	cells;		// 4 each
	std::vector<uint32_t>	refs;
};

struct GpuPacket {
	uint32_t	epoch;			// another one: all blood and all meshes are gone
	uint32_t	number;			// 1, 2, 3..
	float		seconds, dt;
	int			steps;
	float		gravity[3], view[3];
	float		viewDistance, drySeconds, cellSize, scale;
	int			maxDrops;		// never more than that
	int			bound;			// no more can exist after this packet
	bool		dryTick;
	float		recycleBucket, recycleShare;
	uint32_t	worldCell, worldMask;	// first, number - 1; 0 = no level
	int			numColliders;
	std::vector<GpuDrop>		drops;			// new ones
	std::vector<GpuCollider>	colliders;		// numColliders for every sub step
	std::vector<std::shared_ptr<const GpuMesh> > meshes;	// new ones
};

struct GpuResult {
	uint32_t	epoch;
	uint32_t	number;			// the last packet in it
	uint64_t	set;			// for VK_Fluid_Collected()
	int			drops, awake, recycled, regionsFull;
	int			verts, indexes;
	float		msec;			// of the graphics card
	uint32_t	histogram[GPU_HISTOGRAM];
	std::vector<GpuRegion>	regions;	// the ones with a mesh
	std::vector<GpuTouch>	touches;
};

}

#ifdef D3_VULKAN
// any thread
bool		VK_Fluid_Wanted( void );		// r_vkBloodFluid, and the graphics card can do it
int			VK_Fluid_Backlog( void );		// packets no frame has taken yet
float		VK_Fluid_BudgetMs( void );
void		VK_Fluid_Submit( std::unique_ptr<fluid::GpuPacket> packet );
bool		VK_Fluid_TakeResult( std::unique_ptr<fluid::GpuResult> &result );
void		VK_Fluid_DropQueues( void );	// packets and results
// called from the renderer's back end when there is a result; NULL = nobody listens. It returns after a running call ended.
void		VK_Fluid_SetListener( void (*listener)( void ) );
// main thread: the game has shown the meshes of this result to the renderer
void		VK_Fluid_Collected( uint64_t set );
#else
inline bool		VK_Fluid_Wanted( void ) { return false; }
inline int		VK_Fluid_Backlog( void ) { return 0; }
inline float	VK_Fluid_BudgetMs( void ) { return 0.0f; }
inline void		VK_Fluid_Submit( std::unique_ptr<fluid::GpuPacket> ) {}
inline bool		VK_Fluid_TakeResult( std::unique_ptr<fluid::GpuResult> & ) { return false; }
inline void		VK_Fluid_DropQueues( void ) {}
inline void		VK_Fluid_SetListener( void (*)( void ) ) {}
inline void		VK_Fluid_Collected( uint64_t ) {}
#endif
// End of Code Modification - GPU Blood Fluid

#endif /* !__FLUIDGPU_H__ */
