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

#ifndef __VIRTUALTEXTURE_H__
#define __VIRTUALTEXTURE_H__

// Code Modification - Virtual Texturing: sparse virtual texturing ("MegaTexture") for lit surfaces.
//
// A material that names a virtual texture with the "virtualTexture <name>" keyword keeps its
// normal diffuse / bump / specular stages as low resolution fallbacks. With r_virtualTexture 0
// (the default) those stages are all that is used and nothing in this module allocates anything.
//
// With r_virtualTexture 1 the light interactions of such surfaces sample a huge, page streamed
// texture instead:
//   - "<name>.vt" holds a square mip pyramid cut into fixed size pages (with borders), each page
//     zlib compressed, with up to three layers (diffuse, normal, specular). vt_build makes one
//     from ordinary images, vt_buildTest makes a procedural test texture.
//   - A physical page cache (one texture per layer) holds the pages that are resident.
//   - A mip mapped page table per virtual texture maps every virtual page to the resident page
//     that currently covers it (itself or its nearest resident ancestor), so a surface is never
//     drawn without texture while pages stream in.
//   - A small feedback pass renders the page IDs the view needs into an offscreen target, which is
//     read back asynchronously (pixel buffer objects) and drives page loading two frames later.
// The texture coordinates of the virtual texture are the surface texture coordinates transformed
// by the first diffusemap stage's texture matrix, so "scale" / "translate" in that stage work.

struct drawSurf_s;

// GL lifetime (called from the renderer init / shutdown code)
void	R_VirtualTexture_InitGL( void );
void	R_VirtualTexture_ShutdownGL( void );
void	R_VirtualTexture_RegisterCommands( void );

// true while r_virtualTexture is on and the GL resources could be created
bool	RB_VirtualTexture_Active( void );

// true if this surface will be drawn by RB_VirtualTexture_CreateDrawInteractions() instead of the
// ARB2 interaction path (only ever true while RB_VirtualTexture_Active())
bool	RB_VirtualTexture_IsVirtualSurface( const struct drawSurf_s *surf );

// draws the interactions of the virtual textured surfaces in a light's surface chain
// (the others are skipped, they were drawn by the ARB2 path); blend state must already be set
void	RB_VirtualTexture_CreateDrawInteractions( const struct drawSurf_s *surfList );

// once per frame for the main view, after the depth fill: streams in the pages requested by the
// previous feedback and renders the feedback for this view
void	RB_VirtualTexture_Feedback( struct drawSurf_s **drawSurfs, int numDrawSurfs );

// vt_showCache overlay
void	RB_VirtualTexture_DebugOverlay( void );

// Code Modification - Virtual Texturing PBR: the layers of a virtual textured surface for other passes.
// A virtual texture can have a fourth, packed ORM layer (R = ambient occlusion, G = roughness,
// B = metalness, as the pbrMap material keyword), used by the reflection passes with r_pbr 1.
//
// GLSL source that declares u_vtPageTable / u_vtDiffuse / u_vtNormal / u_vtSpecular / u_vtOrm,
// u_vtPages / u_vtCache / u_vtLayers and the functions
//   void vtAddress( vec2 uv, out vec2 p0, out vec2 p1, out float blend );	// fragment shaders only
//   vec4 vtFetch( sampler2D layer, vec2 p0, vec2 p1, float blend );
// to insert after the #version line (coreProfile: texture() instead of texture2D()).
const char *	R_VirtualTexture_GlslHelpers( bool coreProfile );

// texture units: page table, diffuse, normal, specular, orm
static const int VT_BIND_UNITS = 5;

// for a virtual textured surface (and r_virtualTexture 1): sets the helper uniforms of the current
// GLSL program and binds the page table and caches to units. Returns the layers present as bits
// (VT_LAYER_BIT_*); 0 = not virtual textured, nothing set (the caller then sets u_vtLayers to 0).
// The virtual texture coordinates are the diffuse stage's.
static const int VT_LAYER_BIT_DIFFUSE = 1;
static const int VT_LAYER_BIT_NORMAL = 2;
static const int VT_LAYER_BIT_SPECULAR = 4;
static const int VT_LAYER_BIT_ORM = 8;
int		RB_VirtualTexture_BindSurface( const struct drawSurf_s *surf, unsigned int program, const int units[VT_BIND_UNITS] );
void	RB_VirtualTexture_UnbindUnits( const int units[VT_BIND_UNITS] );

// draws a virtual textured surface into the post-processing reflectivity mask (SSR and reflection
// probes) from its diffuse / specular / ORM layers; false = not virtual textured, draw it as usual
bool	RB_VirtualTexture_DrawReflectivityMask( const struct drawSurf_s *surf );
// End of Code Modification - Virtual Texturing PBR

// Code Modification - Vulkan Renderer Stage 12: virtual texturing on the Vulkan renderer. The streaming,
// residency and page table code is shared; the Vulkan renderer keeps the page tables in one storage
// buffer (vk_vt.cpp), samples the cache in the material pass and writes the feedback from there.
typedef struct {
	int		index;			// texture index (feedback and page table region)
	int		pagesWide;		// pages per side at mip 0
	int		numLevels;
	int		layerMask;		// VT_LAYER_BIT_*
} vtVkSurface_t;

// the virtual texture of a material, loading it on first use; false = none (or r_virtualTexture 0)
bool	R_VirtualTexture_VkSurface( const class idMaterial *material, vtVkSurface_t *out );
// cache addressing ( padded / size, border / size, page / size, trilinear ), the GL texture names of
// the cache layers (0 = not created) and the sampling bias
void	R_VirtualTexture_VkParms( float cache[4], unsigned int cacheTextures[4], float *lodBias, bool *showLevels );
// GPU feedback of an earlier frame (VT_AnalyzeFeedback encoding, w * h texels): streams the pages in
// and writes the changed page table entries
void	R_VirtualTexture_VkFeedback( const unsigned char *pixels, int w, int h );
// feedback buffer size divisor
int		R_VirtualTexture_VkFeedbackScale( void );

// implemented by the Vulkan renderer (vk_vt.cpp): page table entries ( 4 x uint16, vtEntry_t );
// the dedicated server has no renderer and gets these stubs (virtual texturing never activates there)
#ifdef D3_VULKAN
bool	VK_VT_CreateTable( int index, int numEntries );
void	VK_VT_WriteTable( int index, int firstEntry, int numEntries, const void *entries );
void	VK_VT_FreeTable( int index );
#else
inline bool	VK_VT_CreateTable( int, int ) { return false; }
inline void	VK_VT_WriteTable( int, int, int, const void * ) {}
inline void	VK_VT_FreeTable( int ) {}
#endif
// End of Code Modification - Vulkan Renderer Stage 12
// End of Code Modification - Virtual Texturing

#endif /* !__VIRTUALTEXTURE_H__ */
