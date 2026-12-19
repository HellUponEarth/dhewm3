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

#ifndef __TR_POSTPROCESS_H__
#define __TR_POSTPROCESS_H__

// Code Modification - Post Processing: Public interface of the HDR / post-processing framework.
//
// The framework renders eligible 3D views (the fullscreen main view and its subviews) into an
// offscreen framebuffer object (optionally HDR RGBA16F, optionally multisampled) and then runs
// a chain of GLSL passes (SSR, crepuscular rays, bloom, depth of field, motion blur, tonemapping,
// color grading and other pixel shader effects) that writes the final image to the window.
//
// Everything is controlled by cvars. With r_postProcess 0 (the default) no FBO is bound, no GLSL
// program is compiled and no extra work is done per frame, so the original rendering path is
// used unchanged.

class idCVar;

extern idCVar r_postProcess;		// master switch for the framework
extern idCVar r_hdr;				// render the scene into a floating point target
extern idCVar r_alphaToCoverage;	// use GL_SAMPLE_ALPHA_TO_COVERAGE for alpha tested surfaces

// called once the GL context exists / before it goes away
void	R_PostProcess_Init( void );
void	R_PostProcess_Shutdown( void );

// front end: watches the cvars that require the ARB programs to be reloaded
void	R_PostProcess_CheckCvars( void );

// true if the ARB fragment programs must be built without clamping their output,
// so light accumulation can exceed 1.0 in the floating point scene target
bool	R_PostProcess_WantsUnclampedShaders( void );

// fills program.env[21] (brightness, 1/gamma) for the dhewm3 gamma-in-shader hack.
// While the post-processing framebuffer is bound, gamma is applied by the final post pass,
// so the scene shaders must output linear color (brightness 1, gamma 1).
void	R_PostProcess_GetShaderGammaBrightness( float parm[4] );

// back end hooks around RB_STD_DrawView()
void	RB_PostProcess_BeginView( void );
void	RB_PostProcess_EndView( void );

// Code Modification - SSR Specular Reflectivity: back end, after the depth fill pass of the main view:
// writes the specular map intensity of the visible surfaces into the mask the SSR pass reads.
struct drawSurf_s;
void	RB_PostProcess_DrawSpecularMask( struct drawSurf_s **drawSurfs, int numDrawSurfs );
// End of Code Modification - SSR Specular Reflectivity

// Code Modification - Subsurface Scattering: back end, after the depth fill pass of the main view:
// writes the scattering strength and width of the visible skin surfaces (r_sss 1 only).
void	RB_PostProcess_DrawSubsurfaceMask( struct drawSurf_s **drawSurfs, int numDrawSurfs );
// End of Code Modification - Subsurface Scattering

// Code Modification - idTech6 Effects
// front end, end of R_SetupProjection(): adds the sub pixel temporal anti-aliasing jitter to the
// projection of the main view (only while r_postProcess and r_taa are enabled).
struct viewDef_s;
void	R_PostProcess_JitterProjection( struct viewDef_s *viewDef );

// back end, RB_STD_T_RenderShaderPasses(): offers a new style stage to the distortion buffer.
// Returns true when the stage was drawn as a distortion (screen space offset) and must be skipped.
bool	RB_PostProcess_DrawDistortion( const struct drawSurf_s *surf, int stageIndex );

// draw_arb2.cpp: file name of a loaded ARB program, NULL if unknown
const char *R_ARBProgramName( unsigned int target, int ident );
// End of Code Modification - idTech6 Effects

// Code Modification - Dynamic Resolution
// front end, idRenderWorldLocal::RenderScene(): shrinks the viewport of the fullscreen main view
// while r_dynamicResolution is on and the GPU is over budget (sets viewDef->dynamicResolution)
void	R_PostProcess_ScaleViewport( struct viewDef_s *viewDef );

// back end: bracket the frame with GPU timestamp queries (RB_SetBuffer / RB_SwapBuffers)
void	RB_PostProcess_FrameBegin( void );
void	RB_PostProcess_FrameEnd( void );
// End of Code Modification - Dynamic Resolution

// back end: make sure the window framebuffer is bound again (swap buffers, set buffer, copy render)
void	RB_PostProcess_BindDefaultFramebuffer( void );

// back end: true if the framebuffer that is currently rendered to has multisampling
bool	RB_PostProcess_CurrentTargetIsMultisampled( void );

// back end: wrap glCopyTexImage / glCopyTexSubImage reads of the current scene.
// Resolves the multisampled framebuffer when needed and returns the read buffer to use.
unsigned int	RB_PostProcess_BeginFramebufferCopy( void );
void			RB_PostProcess_EndFramebufferCopy( void );

// End of Code Modification - Post Processing

#endif /* !__TR_POSTPROCESS_H__ */
