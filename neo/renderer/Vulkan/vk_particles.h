/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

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
// the light that flying sparks cast (vk_spark_lights.cpp): how many particles of a stage share one light, 0 when it has no
// sparks; a live particle of such a stage; a particle of the game's smoke; the main view after its models are made
int		VK_SparkLights_BeginStage( const idParticleStage *stage, const struct renderEntity_s *ent );
void	VK_SparkLights_AddParticle( int stride, const idParticleStage *stage, int stageNum, const particleGen_t *g, int cycle );
void	VK_SparkLights_AddSmoke( const idParticleStage *stage, const particleGen_t *g );
void	VK_SparkLights_FrontEnd( const struct viewDef_s *view );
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
inline int VK_SparkLights_BeginStage( const idParticleStage *, const struct renderEntity_s * ) { return 0; }
inline void VK_SparkLights_AddParticle( int, const idParticleStage *, int, const particleGen_t *, int ) {}
inline void VK_SparkLights_AddSmoke( const idParticleStage *, const particleGen_t * ) {}
inline void VK_SparkLights_FrontEnd( const struct viewDef_s * ) {}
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
