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

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// The parts of the new Vulkan renderer that the rest of the engine calls. Nothing in here exposes Vulkan
// or NVRHI types, so glimp.cpp, sys_imgui.cpp and the old renderer files only need this header.
//
// The new renderer is built beside the old OpenGL renderer until it renders all of Doom 3, then the
// old one is deleted. Until then r_backend "vulkan" (vid_restart) selects it:
//  - glimp creates the window with SDL_WINDOW_VULKAN and calls VK_Init() instead of making a GL context
//  - the qgl function pointers point at a small emulation (vk_glemu.cpp): GL texture objects become
//    NVRHI textures in the bindless table so idImage keeps loading images unchanged, every other GL
//    entry point does nothing. The vertex cache runs from system memory (no GL buffer objects).
//  - RB_ExecuteBackEndCommands() hands the command list to RB_VK_ExecuteBackEndCommands()
// If Vulkan can't be initialized (or the GPU lacks hardware ray tracing / mesh shaders) the engine
// falls back to OpenGL with a warning.
#ifndef __VK_PUBLIC_H__
#define __VK_PUBLIC_H__

struct ImDrawData;

extern idCVar r_backend;

#ifdef D3_VULKAN

// r_backend asks for Vulkan (decided once per window creation)
bool	VK_BackendRequested( void );
// true between a successful VK_Init() and VK_Shutdown()
bool	VK_IsActive( void );
// SDL window flag the window must be created with (SDL_WINDOW_VULKAN)
unsigned int VK_SDLWindowFlag( void );
// creates instance, device and swapchain for an SDL window; false = use OpenGL
bool	VK_Init( void *sdlWindow );
void	VK_Shutdown( void );
// swap interval for the next swapchain (0 = immediate / mailbox, 1 = fifo)
void	VK_SetSwapInterval( int interval );

// called by R_InitOpenGL() instead of loading the GL entry points and checking extensions
void	VK_InitGLEmulation( void );
void	VK_SetupGLConfig( void );

// the back end
void	RB_VK_ExecuteBackEndCommands( const emptyCommand_t *cmds );

// Dear ImGui renderer (called by D3::ImGuiHooks::EndFrame() inside the frame's swap command)
void	VK_ImGui_RenderDrawData( ImDrawData *drawData );
void	VK_ImGui_Shutdown( void );

// the vertex cache released a block that the GPU scene copied into its static pool (slot >= 0)
void	VK_Scene_FreeCacheBlock( int geometrySlot );
// end of a level load: creates the pipelines the level needs and saves the pipeline cache
void	VK_EndLevelLoad( void );
// Code Modification - GPU Ray Queries: rays against the main view's ray tracing world, answered a frame or
// two later (vk_rayqueries.cpp, idCommon::FT_GpuRayQuery). Any thread.
int		VK_RayQuery_Submit( const float start[3], const float end[3], int flags );
int		VK_RayQuery_Result( int ticket, gpuRayResult_t *result );
// End of Code Modification - GPU Ray Queries

#else // !D3_VULKAN

inline bool VK_BackendRequested( void ) { return false; }
inline bool VK_IsActive( void ) { return false; }
inline unsigned int VK_SDLWindowFlag( void ) { return 0; }
inline bool VK_Init( void * ) { return false; }
inline void VK_Shutdown( void ) {}
inline void VK_SetSwapInterval( int ) {}
inline void VK_InitGLEmulation( void ) {}
inline void VK_SetupGLConfig( void ) {}
inline void RB_VK_ExecuteBackEndCommands( const emptyCommand_t * ) {}
inline void VK_ImGui_RenderDrawData( ImDrawData * ) {}
inline void VK_ImGui_Shutdown( void ) {}
inline void VK_Scene_FreeCacheBlock( int ) {}
inline void VK_EndLevelLoad( void ) {}
inline int VK_RayQuery_Submit( const float *, const float *, int ) { return -1; }	// Code Modification - GPU Ray Queries
inline int VK_RayQuery_Result( int, gpuRayResult_t * ) { return GPURAY_UNKNOWN; }	// Code Modification - GPU Ray Queries

#endif // D3_VULKAN

#endif // __VK_PUBLIC_H__
// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
