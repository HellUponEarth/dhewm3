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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Volumetric Gas /////////////////////////////////////////////////////////////////
//
// What the two halves of the volumetric gas share: vk_gas_effects.cpp (main thread) turns the game's smoke and
// fire effects into puffs of gas and collects what the gas collides with; vk_gas.cpp (back end, maybe on
// the render thread) simulates and draws it. A frame is handed over whole, so neither waits for the other.
#ifndef __VK_GAS_H__
#define __VK_GAS_H__

#include <atomic>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// blocks of 8x8x8 cells; level 0 has cells of 4 units, level 1 (fire, small puffs) of 2
const int	VK_GAS_BLOCK = 8;
const int	VK_GAS_WINDOW_XY = 128;		// blocks around the camera, gas_common.glsl GAS_WINDOW
const int	VK_GAS_WINDOW_Z = 32;
const int	VK_GAS_MAX_PUFFS = 4096;
const int	VK_GAS_MAX_BODIES = 32;
const int	VK_GAS_MAX_SPRITES = 4096;	// particles that drift with the gas
const float	VK_GAS_BODY_REACH = 3.0f;	// how far a moving body stirs the gas, in its own radii; gas_common.glsl
const int	VK_GAS_QUALITIES = 7;		// 0 = best
const int	VK_GAS_FILL_PER_FRAME = 256;	// blocks that effects coming into view may take in one frame

inline float VK_Gas_CellSize( int level ) {
	return level == 0 ? 4.0f : 2.0f;
}

// one puff of one step, mirrored in gas_common.glsl
typedef struct {
	float		place[4];		// center, radius
	float		velocity[4];	// how much of it the gas takes on
	float		density[4];		// albedo * extinction, extinction
	float		heat[4];		// heat, fade per second, lift, expansion per second
} vkGasPuff_t;

typedef struct {
	float		center[4];
	float		extents[4];
	float		velocity[4];
} vkGasBody_t;

// triangles that hold gas, in their model's space, sorted into 32 unit cells. Never changes once built.
class vkGasMesh {
public:
	static const int				CELL = 32;
	std::vector<idVec3>				verts;		// three per triangle, clockwise seen from the front
	std::vector<uint32_t>			lists;		// triangle numbers, grouped by cell
	std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> cells;	// first, count in lists
	idBounds						bounds;

	void							Finish( void );	// after verts are filled in
	bool	Blocks( const idVec3 &from, const idVec3 &to ) const;	// a triangle lies between the two
	static uint64_t					Key( int x, int y, int z ) {
		return ( (uint64_t)( x & 0x1fffff ) << 42 ) | ( (uint64_t)( y & 0x1fffff ) << 21 ) | (uint64_t)( z & 0x1fffff );
	}
};

// a door, lift or static model
typedef struct {
	int									id;		// render entity
	std::shared_ptr<const vkGasMesh>	mesh;
	idVec3								origin;
	idMat3								axis;
	idBounds							bounds;	// world
} vkGasMover_t;

typedef struct {
	float		place[4];		// position, age
	float		velocity[4];	// velocity, life
} vkGasEmber_t;

// one of the effect's own particles this frame, mirrored in gas_sprites.comp. The GPU works out how far the gas has carried it
// off its scripted path, and the front end moves its quad by that a few frames later
typedef struct {
	float		place[3];		// where the script has it now
	uint32_t	id;				// another particle in the same slot has another one, never 0
	float		velocity[3];	// of the script
	uint32_t	slot;
} vkGasSprite_t;

typedef struct {
	int									frameCount;	// tr.frameCount it was built in
	bool								active;
	int									level;		// changes with every level load
	float								time;		// seconds
	float								dt;			// 0 while the game is paused
	idVec3								viewOrigin;
	float								playerSpeed;	// of the body that pushes for the player, -1 = there is none
	std::shared_ptr<const vkGasMesh>	world;
	std::vector<vkGasPuff_t>			puffs;
	std::vector<uint8_t>				puffLevels;
	std::vector<vkGasMover_t>			movers;
	std::vector<vkGasBody_t>			bodies;
	std::vector<vkGasEmber_t>			embers;
	std::vector<vkGasSprite_t>			sprites;
} vkGasFrame_t;

// the front end's frame of that number, NULL when there is none
const vkGasFrame_t *	VK_Gas_Frame( int frameCount );
// what the back end tells the front end
extern std::atomic<int>	vkGasQuality;		// 0 .. VK_GAS_QUALITIES - 1
void					VK_Gas_SetSpriteOffsets( const float *offsets );	// VK_GAS_MAX_SPRITES times xyz, id
extern std::atomic<bool> vkGasReady;		// the pipelines exist
bool					VK_Gas_Wanted( void );
int						VK_Gas_MaxBlocks( void );

extern idCVar r_vkVolumetricParticles;
extern idCVar r_vkFireEmbers;
extern idCVar r_vkGasSprites;

#endif // !__VK_GAS_H__
// End of Code Modification - Volumetric Gas //////////////////////////////////////////////////////////
