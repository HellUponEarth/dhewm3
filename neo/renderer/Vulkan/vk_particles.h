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

// Code Modification - Vulkan Renderer Stage 7b ///////////////////////////////////////////////////////
//
// Particle collisions with the ray tracing world (r_vkParticleCollisions), the hooks the particle model
// (Model_prt.cpp) calls while it generates a stage's quads on the CPU. Kept apart from vk_public.h
// because it needs the particle declarations. See vk_particles.cpp.
#ifndef __VK_PARTICLES_H__
#define __VK_PARTICLES_H__

#include "framework/DeclParticle.h"

struct srfTriangles_s;
struct renderEntity_s;
struct renderView_s;
struct viewDef_s;	// Code Modification - Volumetric Gas

// Code Modification - Volumetric Gas: answers of VK_Gas_Stage() and VK_Gas_TakeSmoke(); 0 and up: the gas moves the quads
const int VK_GAS_STAGE_SPRITES = -1;	// nothing happens to them
const int VK_GAS_STAGE_HIDDEN = -2;		// left out, the gas shows it instead

#ifdef D3_VULKAN

// starts the surface of a stage whose particles collide this frame: returns its handle, or -1 when the
// stage doesn't collide (no Vulkan, collisions off, not translucent, trails, speed tables, no motion)
int		VK_Particles_BeginSurface( const struct srfTriangles_s *tri, const idParticleStage *stage, const struct renderEntity_s *ent );
// a particle that CreateParticle() just wrote: numVerts vertexes from firstVert of the surface
void	VK_Particles_AddParticle( int surface, const idParticleStage *stage, const particleGen_t *g, int firstVert, int numVerts );
// Code Modification - Vulkan Renderer Particles: true when the GPU sparks take over this stage (a continuous
// spark emitter of the world): the particle model then skips its quads
bool	VK_Sparks_ReplaceStage( const idParticleStage *stage, int stageNum, const struct renderEntity_s *ent, const struct renderView_s *view );
// End of Code Modification - Vulkan Renderer Particles
// Code Modification - Volumetric Gas (vk_gas_effects.cpp): the main view before its models are made;
// what becomes of a stage of a particle model in this view, and its finished quads; the same for a particle of the game's
// smoke; a level is loaded
void	VK_Gas_FrontEnd( const struct viewDef_s *view );
int		VK_Gas_Stage( int stageNum, const struct renderEntity_s *ent, const struct viewDef_s *view );
void	VK_Gas_MoveStageSprite( int gasStage, int index, int cycle, idDrawVert *verts, int numVerts );
int		VK_Gas_TakeSmoke( const idParticleStage *stage, const particleGen_t *g );
void	VK_Gas_MoveSmokeSprite( const idParticleStage *stage, const particleGen_t *g, idDrawVert *verts, int numVerts );
void	VK_Gas_LevelChanged( void );
void	VK_Fluid_FrontEnd( void );	// Code Modification - GPU Blood Fluid: which blood surface this frame shows
// End of Code Modification - Volumetric Gas

#else // !D3_VULKAN

inline int VK_Particles_BeginSurface( const struct srfTriangles_s *, const idParticleStage *, const struct renderEntity_s * ) { return -1; }
inline void VK_Particles_AddParticle( int, const idParticleStage *, const particleGen_t *, int, int ) {}
inline bool VK_Sparks_ReplaceStage( const idParticleStage *, int, const struct renderEntity_s *, const struct renderView_s * ) { return false; }	// Code Modification - Vulkan Renderer Particles
// Code Modification - Volumetric Gas
inline void VK_Gas_FrontEnd( const struct viewDef_s * ) {}
inline int VK_Gas_Stage( int, const struct renderEntity_s *, const struct viewDef_s * ) { return VK_GAS_STAGE_SPRITES; }
inline void VK_Gas_MoveStageSprite( int, int, int, idDrawVert *, int ) {}
inline int VK_Gas_TakeSmoke( const idParticleStage *, const particleGen_t * ) { return VK_GAS_STAGE_SPRITES; }
inline void VK_Gas_MoveSmokeSprite( const idParticleStage *, const particleGen_t *, idDrawVert *, int ) {}
inline void VK_Gas_LevelChanged( void ) {}
// End of Code Modification - Volumetric Gas
inline void VK_Fluid_FrontEnd( void ) {}	// Code Modification - GPU Blood Fluid

#endif // D3_VULKAN

#endif // !__VK_PARTICLES_H__
// End of Code Modification - Vulkan Renderer Stage 7b ////////////////////////////////////////////////
