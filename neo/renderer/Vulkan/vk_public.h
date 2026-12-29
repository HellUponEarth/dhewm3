/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// The parts of the new Vulkan renderer that the rest of the engine calls. Nothing in here exposes Vulkan
// or NVRHI types, so glimp.cpp, sys_imgui.cpp and the old renderer files only need this header.
//
// The Vulkan renderer is the engine's only renderer (the OpenGL renderer was removed in stage 12):
//  - glimp creates the window with SDL_WINDOW_VULKAN and calls VK_Init(); there is no GL context
//  - the qgl function pointers point at a small emulation (vk_glemu.cpp): GL texture objects become
//    NVRHI textures in the bindless table so idImage keeps loading images unchanged, every other GL
//    entry point does nothing. The vertex cache runs from system memory (no GL buffer objects).
//  - RB_ExecuteBackEndCommands() hands the command list to RB_VK_ExecuteBackEndCommands()
// If Vulkan can't be initialized (or the GPU lacks hardware ray tracing / mesh shaders) the engine
// stops with an error. The dedicated server is built without D3_VULKAN and gets the stubs below.
#ifndef __VK_PUBLIC_H__
#define __VK_PUBLIC_H__

struct ImDrawData;

#ifdef D3_VULKAN

// true between a successful VK_Init() and VK_Shutdown()
bool	VK_IsActive( void );
// SDL window flag the window must be created with (SDL_WINDOW_VULKAN)
unsigned int VK_SDLWindowFlag( void );
// creates instance, device and swapchain for an SDL window; false = the system can't run the renderer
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
// Code Modification - Texture Streaming: the material pass's MIP feedback (vk_stream.cpp), per bindless texture
// slot 1 + log2 of the texture size the samples wanted (0 = not sampled); the newest finished readback.
// sequence changes with each new readback. Main thread while the back end is idle.
const uint32_t *VK_Stream_Feedback( int *count, uint64_t *sequence );
// bindless slot of a GL texture name, -1 = none (vk_glemu.cpp); no side effects
int		VK_GLEmu_TextureSlot( unsigned int texnum );
// Code Modification - Glowing Screens: mean colour of a GL texture, grey while unknown
void	VK_GLEmu_AverageColor( unsigned int texnum, float color[4] );
// the material passes write the feedback only while something is streamed
void	VK_Stream_Enable( bool enable );
// End of Code Modification - Texture Streaming
// Code Modification - Texture Relief: the map models of a render world were loaded / are about to be freed
void	VK_Relief_LoadWorld( const idList<idRenderModel *> &models );
void	VK_Relief_FreeWorld( const idList<idRenderModel *> &models );
void	VK_Relief_FreeSurface( const srfTriangles_t *tri );	// a surface of a static model (propGeometry) goes away
// Code Modification - Wall Holes: to is from with a hole in it, and shows from's mesh until its own is made
void	VK_Relief_MoveSurface( const srfTriangles_t *from, srfTriangles_t *to );
void	VK_Relief_CopySurface( const srfTriangles_t *from, srfTriangles_t *to );	// to is another surface with the same shape
// End of Code Modification - Wall Holes
// End of Code Modification - Texture Relief
bool	VK_Decals_Available( void );	// the decal volumes can be drawn (vk_decals.cpp)

#else // !D3_VULKAN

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
// Code Modification - Texture Streaming
inline const uint32_t *VK_Stream_Feedback( int *count, uint64_t *sequence ) { *count = 0; *sequence = 0; return NULL; }
inline int VK_GLEmu_TextureSlot( unsigned int ) { return -1; }
inline void VK_Stream_Enable( bool ) {}
inline void VK_GLEmu_AverageColor( unsigned int, float color[4] ) { color[0] = color[1] = color[2] = 0.5f; color[3] = 1.0f; }	// Code Modification - Glowing Screens
inline void VK_Relief_LoadWorld( const idList<idRenderModel *> & ) {}	// Code Modification - Texture Relief
inline void VK_Relief_FreeWorld( const idList<idRenderModel *> & ) {}	// Code Modification - Texture Relief
inline bool VK_Decals_Available( void ) { return false; }
inline void VK_Relief_MoveSurface( const srfTriangles_t *, srfTriangles_t * ) {}	// Code Modification - Wall Holes
inline void VK_Relief_CopySurface( const srfTriangles_t *, srfTriangles_t * ) {}	// Code Modification - Wall Holes
inline void VK_Relief_FreeSurface( const srfTriangles_t * ) {}			// Code Modification - Texture Relief
// End of Code Modification - Texture Streaming

#endif // D3_VULKAN

#endif // __VK_PUBLIC_H__
// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
