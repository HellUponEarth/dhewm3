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

// Code Modification - Post Processing: New file implementing the HDR / post-processing framework.
//
// Design notes
// ------------
// * The original renderer only knows ARB assembly programs and the window framebuffer. Writing
//   multi-tap effects (SSR ray marching, golden-angle DoF, radial blur) in ARB assembly is not
//   practical, so the post chain uses GLSL 1.10 through GL 2.0 entry points that are loaded here,
//   separately from qgl, so a driver without them simply reports the framework as unsupported.
// * Eligible 3D views render into an offscreen FBO. Its depth attachment is a sampleable
//   DEPTH24_STENCIL8 texture, so stencil shadows keep working and the post passes can read depth.
// * When r_hdr is enabled the color attachment is RGBA16F. The dhewm3 gamma-in-shader hack clamps
//   the output of every ARB fragment program (MUL_SAT), so draw_arb2.cpp asks this module whether
//   an unclamped variant has to be injected instead (see R_PostProcess_WantsUnclampedShaders()).
// * Gamma / brightness are applied once, at the end of the chain, while the FBO is bound the
//   scene shaders receive brightness 1 / gamma 1 (see R_PostProcess_GetShaderGammaBrightness()).
// * With r_postProcess 0 nothing in here allocates GPU memory, compiles shaders or binds an FBO.
//
// Costs (when enabled)
// --------------------
// * Memory: scene color + depth (+ multisampled copies), two full resolution ping-pong targets,
//   a half resolution bloom/god ray chain and a 256x256 luminance target.
//   At 1920x1080 with r_hdr 1 this is roughly 60 MB, plus 4x that for the scene with r_multiSamples 4.
// * GPU: every effect is a fullscreen pass. SSR (up to 64 steps) and DoF (32 taps) are the most
//   expensive; bloom and tonemapping are cheap. Each effect has its own cvar so its cost is only
//   paid when it is enabled.
// * Code Modification - idTech6 Effects: SSAO (half resolution, 12 samples by default), TAA (one
//   full resolution pass + two history targets), the downscale blur pyramid (1/2..1/8), the
//   distortion map (one RGBA16F target, only heat haze surfaces draw into it) and the cubemap probes
//   (one extra lookup in the SSR pass) add up to about 4 full resolution targets of memory. Each
//   target is only allocated while its effect is enabled, and with the cvars off no pass runs.

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/CmdSystem.h"

#include "renderer/VertexCache.h"
#include "renderer/ModelManager.h"	// Code Modification - Reflection Probes: area models for probe placement
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer
#include "renderer/RenderWorld_local.h"	// Code Modification - Reflection Probes: map name and areas
#include "renderer/tr_postprocess.h"
#include "renderer/VirtualTexture.h"	// Code Modification - Virtual Texturing PBR: reflectivity mask of virtual textured surfaces

/*
=================================================================================

GL constants and entry points that may be missing from older system headers

=================================================================================
*/

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

#define PP_GL_FRAMEBUFFER					0x8D40
#define PP_GL_READ_FRAMEBUFFER				0x8CA8
#define PP_GL_DRAW_FRAMEBUFFER				0x8CA9
#define PP_GL_RENDERBUFFER					0x8D41
#define PP_GL_COLOR_ATTACHMENT0				0x8CE0
#define PP_GL_DEPTH_ATTACHMENT				0x8D00
#define PP_GL_STENCIL_ATTACHMENT			0x8D20
#define PP_GL_FRAMEBUFFER_COMPLETE			0x8CD5
#define PP_GL_DEPTH24_STENCIL8				0x88F0
#define PP_GL_DEPTH_STENCIL					0x84F9
#define PP_GL_UNSIGNED_INT_24_8				0x84FA
#define PP_GL_RGBA16F						0x881A
#define PP_GL_MAX_SAMPLES					0x8D57
#define PP_GL_TEXTURE_COMPARE_MODE			0x884C
#define PP_GL_DEPTH_TEXTURE_MODE			0x884B
#define PP_GL_FRAGMENT_SHADER				0x8B30
#define PP_GL_VERTEX_SHADER					0x8B31
#define PP_GL_COMPILE_STATUS				0x8B81
#define PP_GL_LINK_STATUS					0x8B82
#define PP_GL_INFO_LOG_LENGTH				0x8B84
#define PP_GL_SAMPLES						0x80A9
#define PP_GL_SAMPLE_ALPHA_TO_COVERAGE		0x809E
#define PP_GL_TEXTURE_MAX_LEVEL				0x813D

// Code Modification - Dynamic Resolution: ARB_timer_query (core in OpenGL 3.3)
#define PP_GL_TIMESTAMP						0x8E28
#define PP_GL_QUERY_RESULT					0x8866
#define PP_GL_QUERY_RESULT_AVAILABLE		0x8867
typedef unsigned long long ppGLuint64;	// GLuint64 is missing from older headers
typedef void	( APIENTRYP ppGenQueries_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP ppDeleteQueries_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP ppQueryCounter_t )( GLuint id, GLenum target );
typedef void	( APIENTRYP ppGetQueryObjectiv_t )( GLuint id, GLenum pname, GLint *params );
typedef void	( APIENTRYP ppGetQueryObjectui64v_t )( GLuint id, GLenum pname, ppGLuint64 *params );
// End of Code Modification - Dynamic Resolution

typedef void	( APIENTRYP ppGenFramebuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP ppDeleteFramebuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP ppBindFramebuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP ppFramebufferTexture2D_t )( GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level );
typedef void	( APIENTRYP ppFramebufferRenderbuffer_t )( GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb );
typedef GLenum	( APIENTRYP ppCheckFramebufferStatus_t )( GLenum target );
typedef void	( APIENTRYP ppGenRenderbuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP ppDeleteRenderbuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP ppBindRenderbuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP ppRenderbufferStorageMultisample_t )( GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height );
typedef void	( APIENTRYP ppBlitFramebuffer_t )( GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter );
typedef void	( APIENTRYP ppGenerateMipmap_t )( GLenum target );

typedef GLuint	( APIENTRYP ppCreateShader_t )( GLenum type );
typedef void	( APIENTRYP ppDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP ppShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP ppCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP ppGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP ppGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP ppCreateProgram_t )( void );
typedef void	( APIENTRYP ppDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP ppAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP ppLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP ppGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP ppGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP ppUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP ppGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP ppUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP ppUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP ppUniform2f_t )( GLint location, GLfloat v0, GLfloat v1 );
typedef void	( APIENTRYP ppUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP ppUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP ppUniformMatrix3fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );
typedef void	( APIENTRYP ppUniformMatrix4fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );

static struct ppGL_t {
	ppGenFramebuffers_t					GenFramebuffers;
	ppDeleteFramebuffers_t				DeleteFramebuffers;
	ppBindFramebuffer_t					BindFramebuffer;
	ppFramebufferTexture2D_t			FramebufferTexture2D;
	ppFramebufferRenderbuffer_t			FramebufferRenderbuffer;
	ppCheckFramebufferStatus_t			CheckFramebufferStatus;
	ppGenRenderbuffers_t				GenRenderbuffers;
	ppDeleteRenderbuffers_t				DeleteRenderbuffers;
	ppBindRenderbuffer_t				BindRenderbuffer;
	ppRenderbufferStorageMultisample_t	RenderbufferStorageMultisample;
	ppBlitFramebuffer_t					BlitFramebuffer;
	ppGenerateMipmap_t					GenerateMipmap;

	ppCreateShader_t					CreateShader;
	ppDeleteShader_t					DeleteShader;
	ppShaderSource_t					ShaderSource;
	ppCompileShader_t					CompileShader;
	ppGetShaderiv_t						GetShaderiv;
	ppGetShaderInfoLog_t				GetShaderInfoLog;
	ppCreateProgram_t					CreateProgram;
	ppDeleteProgram_t					DeleteProgram;
	ppAttachShader_t					AttachShader;
	ppLinkProgram_t						LinkProgram;
	ppGetProgramiv_t					GetProgramiv;
	ppGetProgramInfoLog_t				GetProgramInfoLog;
	ppUseProgram_t						UseProgram;
	ppGetUniformLocation_t				GetUniformLocation;
	ppUniform1i_t						Uniform1i;
	ppUniform1f_t						Uniform1f;
	ppUniform2f_t						Uniform2f;
	ppUniform3f_t						Uniform3f;
	ppUniform4f_t						Uniform4f;
	ppUniformMatrix3fv_t				UniformMatrix3fv;
	ppUniformMatrix4fv_t				UniformMatrix4fv;
} ppgl;

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_postProcess( "r_postProcess", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Render the 3D view into an offscreen target and run the post-processing chain (HDR, bloom, god rays, SSR, DoF, motion blur, color effects). 0 keeps the original renderer path" );
idCVar r_hdr( "r_hdr", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Render the scene into a floating point (RGBA16F) target and tonemap it. Needs r_postProcess 1" );
idCVar r_hdrToneMap( "r_hdrToneMap", "3", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "HDR tonemapping operator: 0 = clamp, 1 = Reinhard (extended), 2 = filmic (Hable), 3 = ACES (fitted)", 0, 3 );
idCVar r_hdrExposure( "r_hdrExposure", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "HDR exposure multiplier applied before tonemapping" );
idCVar r_hdrWhitePoint( "r_hdrWhitePoint", "4.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "HDR white point for the Reinhard and filmic tonemappers" );
idCVar r_hdrAutoExposure( "r_hdrAutoExposure", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Adapt the HDR exposure to the average scene luminance (eye adaptation)" );
idCVar r_hdrAutoExposureKey( "r_hdrAutoExposureKey", "0.18", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Target middle grey for the automatic exposure" );
idCVar r_hdrAutoExposureMin( "r_hdrAutoExposureMin", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Minimum automatic exposure multiplier" );
idCVar r_hdrAutoExposureMax( "r_hdrAutoExposureMax", "3.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Maximum automatic exposure multiplier" );
idCVar r_hdrAutoExposureSpeed( "r_hdrAutoExposureSpeed", "1.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "How fast the eye adapts to luminance changes (per second)" );

idCVar r_bloom( "r_bloom", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable bloom. Needs r_postProcess 1" );
idCVar r_bloomThreshold( "r_bloomThreshold", "0.8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Luminance above which pixels contribute to bloom (use values > 1 with r_hdr 1)" );
idCVar r_bloomKnee( "r_bloomKnee", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Soft knee of the bloom threshold (0 = hard cut)" );
idCVar r_bloomIntensity( "r_bloomIntensity", "0.3", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Strength of the bloom added to the image" );
idCVar r_bloomRadius( "r_bloomRadius", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Scale of the bloom blur kernel" );

idCVar r_godRays( "r_godRays", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable screen space crepuscular rays (volumetric light shafts) from the dominant visible light. Needs r_postProcess 1" );
idCVar r_godRaysThreshold( "r_godRaysThreshold", "0.6", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Luminance above which pixels emit light shafts" );
idCVar r_godRaysDensity( "r_godRaysDensity", "0.9", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Length of the light shafts (fraction of the distance to the light)" );
idCVar r_godRaysWeight( "r_godRaysWeight", "0.06", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Weight of each light shaft sample" );
idCVar r_godRaysDecay( "r_godRaysDecay", "0.97", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Per sample falloff of the light shafts" );
idCVar r_godRaysIntensity( "r_godRaysIntensity", "0.6", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Overall strength of the light shafts" );

idCVar r_ssr( "r_ssr", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable screen space reflections. Needs r_postProcess 1" );
idCVar r_ssrStrength( "r_ssrStrength", "0.35", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Maximum blend factor of the reflections" );
idCVar r_ssrMaxDistance( "r_ssrMaxDistance", "768", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Maximum reflection ray length in world units" );
idCVar r_ssrThickness( "r_ssrThickness", "16", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Assumed thickness of the depth buffer surfaces in world units" );
idCVar r_ssrSteps( "r_ssrSteps", "32", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Number of ray march steps (cost scales linearly)", 4, 64 );
// Code Modification - SSR Specular Reflectivity: reflectivity comes from the materials' specular maps
// (replaces the r_ssrReflectivity / r_ssrFloorsOnly heuristic).
idCVar r_ssrSpecularScale( "r_ssrSpecularScale", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Multiplier from specular map intensity to reflectivity at normal incidence (fresnel F0)" );
idCVar r_ssrSpecularThreshold( "r_ssrSpecularThreshold", "0.1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Specular map intensity below which a surface does not reflect at all" );
// End of Code Modification - SSR Specular Reflectivity

idCVar r_dof( "r_dof", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable depth of field. Needs r_postProcess 1" );
idCVar r_dofFocusDistance( "r_dofFocusDistance", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Focus distance in world units, 0 = auto focus on the screen center" );
idCVar r_dofFocusRange( "r_dofFocusRange", "512", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Distance from the focus plane at which the blur reaches its maximum" );
idCVar r_dofMaxBlur( "r_dofMaxBlur", "6", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Maximum blur radius in pixels" );
idCVar r_dofNearBlur( "r_dofNearBlur", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Blur multiplier for objects in front of the focus plane (0 = only blur the background)" );

idCVar r_motionBlur( "r_motionBlur", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable camera motion blur. Needs r_postProcess 1" );
idCVar r_motionBlurScale( "r_motionBlurScale", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Shutter fraction: scale of the per frame camera motion used for the blur" );
idCVar r_motionBlurMaxLength( "r_motionBlurMaxLength", "0.04", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Maximum blur length as a fraction of the screen" );
idCVar r_motionBlurSamples( "r_motionBlurSamples", "12", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Samples along the motion vector", 2, 32 );
// Code Modification - Motion Blur Quality: Doom 3 BFG style sample count. BFG's r_motionBlur 1..5 is
// the log2 of the number of samples (5 = 32 samples); here it is a separate cvar so r_motionBlur stays
// an on/off switch and 0 keeps the original r_motionBlurSamples path unchanged.
idCVar r_motionBlurQuality( "r_motionBlurQuality", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Motion blur samples as in Doom 3 BFG: 0 = use r_motionBlurSamples (original), 1..5 = 2^n samples (1 = 2, 2 = 4, 3 = 8, 4 = 16, 5 = 32) with dithered sample positions. GPU cost grows linearly with the sample count", 0, 5 );
// End of Code Modification - Motion Blur Quality

idCVar r_postSharpen( "r_postSharpen", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: sharpen strength" );
idCVar r_postVignette( "r_postVignette", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: vignette strength" );
idCVar r_postFilmGrain( "r_postFilmGrain", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: film grain strength" );
idCVar r_postChromaticAberration( "r_postChromaticAberration", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: chromatic aberration strength" );
idCVar r_postSaturation( "r_postSaturation", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: color saturation (1 = unchanged)" );
idCVar r_postContrast( "r_postContrast", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Pixel shader effect: contrast (1 = unchanged)" );
idCVar r_postColorTint( "r_postColorTint", "1 1 1", CVAR_RENDERER | CVAR_ARCHIVE, "Pixel shader effect: RGB color multiplier" );
idCVar r_postCustomShader( "r_postCustomShader", "", CVAR_RENDERER | CVAR_ARCHIVE, "Pixel shader effect: GLSL fragment shader file (relative to the game directory, e.g. glprogs/mypost.glsl) applied last. See tr_postprocess.cpp for the available inputs" );

// Code Modification - idTech6 Effects: everything below is off by default (original look).
idCVar r_ssao( "r_ssao", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable screen space ambient occlusion. Needs r_postProcess 1" );
idCVar r_ssaoRadius( "r_ssaoRadius", "48", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "SSAO sampling radius in world units" );
idCVar r_ssaoIntensity( "r_ssaoIntensity", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Strength of the ambient occlusion darkening" );
idCVar r_ssaoSamples( "r_ssaoSamples", "12", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "SSAO samples per pixel (cost scales linearly)", 4, 32 );

idCVar r_envProbes( "r_envProbes", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Use static cubemap reflection probes (baked with bakeEnvProbes) on specular surfaces, as the fallback where screen space reflections find nothing. Needs r_postProcess 1" );
idCVar r_envProbeIntensity( "r_envProbeIntensity", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Brightness of the cubemap probe reflections" );

idCVar r_downscaleBlur( "r_downscaleBlur", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Build a downscaled and blurred copy of the scene that rough reflections and strong depth of field blur sample from. Needs r_postProcess 1" );
idCVar r_downscaleBlurStrength( "r_downscaleBlurStrength", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "How much the downscaled blur is used (0 = never, 1 = fully for dull surfaces and far out of focus areas)" );

idCVar r_distortion( "r_distortion", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Draw heat haze materials into a distortion map that is applied to the HDR scene in one pass, instead of sampling the 8 bit _currentRender copy. Needs r_postProcess 1" );
idCVar r_distortionScale( "r_distortionScale", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Multiplier for the strength of the distortion maps" );

idCVar r_taa( "r_taa", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Enable temporal anti-aliasing (jittered projection accumulated over frames). Needs r_postProcess 1" );
idCVar r_taaFeedback( "r_taaFeedback", "0.9", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Weight of the history in temporal anti-aliasing (higher = smoother but more ghosting)" );
idCVar r_taaJitter( "r_taaJitter", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Size of the sub pixel jitter in pixels" );

idCVar r_sceneLuminance( "r_sceneLuminance", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Meter the scene luminance for eye adaptation with center weighting and outlier clamping (light sources and black areas don't swing the exposure). Needs r_hdr 1 and r_hdrAutoExposure 1" );
idCVar r_sceneLuminanceDebug( "r_sceneLuminanceDebug", "0", CVAR_RENDERER | CVAR_BOOL, "Print the metered scene luminance and the resulting exposure about once per second" );
// End of Code Modification - idTech6 Effects

// Code Modification - Dynamic Resolution: based on idResolutionScale from Doom 3 BFG (GPLv3,
// id Software). The GPU time of each frame is measured with timer queries; when it is over the
// budget the fullscreen 3D view is rendered at a lower resolution and scaled back up before the
// post-processing chain, GUIs and the HUD stay at full resolution.
idCVar r_dynamicResolution( "r_dynamicResolution", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Lower the 3D rendering resolution when the GPU can't hold r_dynamicResolutionTargetFPS: 0 = off (original), 1 = both axes, 2 = horizontal only, 3 = horizontal first, then vertical (as Doom 3 BFG). Needs r_postProcess 1 and OpenGL timer queries", 0, 3 );
idCVar r_dynamicResolutionTargetFPS( "r_dynamicResolutionTargetFPS", "60", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Frame rate the dynamic resolution tries to keep. The resolution drops when the GPU needs more than 90% of the frame time and rises again below 78% (BFG: 15 / 13 ms at 60 fps)", 20, 360 );
idCVar r_dynamicResolutionMin( "r_dynamicResolutionMin", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Lowest resolution scale (fraction of the window size per axis)", 0.25f, 1.0f );
idCVar r_dynamicResolutionDropFraction( "r_dynamicResolutionDropFraction", "0.11", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Lower the resolution scale by this much when a frame is over budget", 0.01f, 0.5f );
idCVar r_dynamicResolutionRaiseFraction( "r_dynamicResolutionRaiseFraction", "0.06", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Raise the resolution scale by this much after r_dynamicResolutionRaiseFrames fast frames (keep it below the drop fraction to avoid ping-ponging)", 0.01f, 0.5f );
idCVar r_dynamicResolutionRaiseFrames( "r_dynamicResolutionRaiseFrames", "5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Fast frames in a row needed before the resolution is raised", 1, 120 );
idCVar r_dynamicResolutionForce( "r_dynamicResolutionForce", "0", CVAR_RENDERER | CVAR_FLOAT, "Testing: force this resolution scale (0.25 .. 1) instead of measuring, 0 = measure", 0.0f, 1.0f );
idCVar r_dynamicResolutionDebug( "r_dynamicResolutionDebug", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = print whenever the resolution scale changes, 2 = print the GPU time of every frame", 0, 2 );
// End of Code Modification - Dynamic Resolution

// Code Modification - Subsurface Scattering: screen space skin scattering, off by default (original look).
idCVar r_sss( "r_sss", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Screen space subsurface scattering for skin: light bleeds softly through skin materials (\"subsurface\" keyword or r_sssAutoMaterials), with the red reaching furthest. Needs r_postProcess 1. GPU cost: a mask pass of the skin surfaces + two blur passes that only do work on skin pixels" );
idCVar r_sssStrength( "r_sssStrength", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Overall amount of subsurface scattering (0 = none, 1 = the full skin profile)", 0.0f, 2.0f );
idCVar r_sssWidth( "r_sssWidth", "0.35", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Largest distance light travels under the skin, in world units (1 unit = about 1 inch); materials scale it with subsurfaceParms", 0.0f, 4.0f );
idCVar r_sssQuality( "r_sssQuality", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Samples of the scattering kernel per pass: 1 = 7, 2 = 11, 3 = 17, 4 = 25 (cost scales linearly)", 1, 4 );
idCVar r_sssDepthTolerance( "r_sssDepthTolerance", "2.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Depth difference, in multiples of the scatter width, at which a neighboring pixel stops contributing (keeps the light from bleeding over silhouettes)", 0.1f, 16.0f );
idCVar r_sssSkinTone( "r_sssSkinTone", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "For automatically detected materials (r_sssAutoMaterials), only texels whose diffuse color is a skin tone scatter, so clothes, hair and armor in the same texture stay sharp" );
idCVar r_sssDebug( "r_sssDebug", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = show the subsurface scattering mask (red = strength, green = width)", 0, 1 );
// End of Code Modification - Subsurface Scattering

idCVar r_alphaToCoverage( "r_alphaToCoverage", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Use alpha-to-coverage for alpha tested (perforated) surfaces when multisampling is active, which antialiases grates, fences and foliage" );

/*
=================================================================================

GLSL sources

=================================================================================
*/

static const char *ppVertexShader =
	"#version 110\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	v_uv = gl_MultiTexCoord0.xy;\n"
	"	gl_Position = gl_Vertex;\n"
	"}\n";

// shared helpers, prepended to every fragment shader (including r_postCustomShader)
static const char *ppFragmentCommon =
	"#version 110\n"
	"varying vec2 v_uv;\n"
	"uniform vec4 u_proj;        // projectionMatrix[0], [5], [8], [9]\n"
	"uniform vec2 u_depthParams; // projectionMatrix[10], [14]\n"
	"uniform vec2 u_texel;       // 1 / size of the target being rendered\n"
	"uniform float u_time;       // seconds\n"
	"float PP_Luma( vec3 c ) { return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) ); }\n"
	// The weapon / view model is drawn with glDepthRange( 0, 0.5 ), world geometry is always > 0.5
	// (unless it is closer than 2 * r_znear), so this cheaply identifies first person pixels.
	"bool PP_IsViewModel( float d ) { return d < 0.5; }\n"
	"bool PP_IsSky( float d ) { return d > 0.99999; }\n"
	// Doom 3 uses an infinite far plane: dist = P14 / ( zndc + P10 ), clamped to avoid the singularity
	"float PP_LinearDepth( float d ) {\n"
	"	float z = min( d * 2.0 - 1.0, -u_depthParams.x - 0.00001 );\n"
	"	return u_depthParams.y / ( z + u_depthParams.x );\n"
	"}\n"
	"vec3 PP_ViewPos( vec2 uv, float dist ) {\n"
	"	vec2 ndc = uv * 2.0 - 1.0;\n"
	"	return vec3( ( ndc.x + u_proj.z ) * dist / u_proj.x, ( ndc.y + u_proj.w ) * dist / u_proj.y, -dist );\n"
	"}\n"
	"vec2 PP_ProjectToUV( vec3 p ) {\n"
	"	vec2 ndc = vec2( u_proj.x * p.x + u_proj.z * p.z, u_proj.y * p.y + u_proj.w * p.z ) / -p.z;\n"
	"	return ndc * 0.5 + 0.5;\n"
	"}\n";

// 2x downsample with an optional soft threshold (bloom bright pass)
static const char *ppFragBright =
	"uniform sampler2D u_src;\n"
	"uniform vec2 u_srcTexel;\n"
	"uniform float u_threshold;\n"
	"uniform float u_knee;\n"
	"uniform float u_useThreshold;\n"
	"void main() {\n"
	"	vec3 c = texture2D( u_src, v_uv + u_srcTexel * vec2( -1.0, -1.0 ) ).rgb;\n"
	"	c += texture2D( u_src, v_uv + u_srcTexel * vec2(  1.0, -1.0 ) ).rgb;\n"
	"	c += texture2D( u_src, v_uv + u_srcTexel * vec2( -1.0,  1.0 ) ).rgb;\n"
	"	c += texture2D( u_src, v_uv + u_srcTexel * vec2(  1.0,  1.0 ) ).rgb;\n"
	"	c = clamp( c * 0.25, 0.0, 64000.0 );\n" // keep half float infinities out of the blur
	"	if ( u_useThreshold > 0.5 ) {\n"
	"		float l = PP_Luma( c );\n"
	"		float k = max( u_knee * u_threshold, 0.00001 );\n"
	"		float soft = clamp( l - u_threshold + k, 0.0, 2.0 * k );\n"
	"		soft = soft * soft / ( 4.0 * k );\n"
	"		c *= max( soft, l - u_threshold ) / max( l, 0.00001 );\n"
	"	}\n"
	"	gl_FragColor = vec4( c, 1.0 );\n"
	"}\n";

// separable 9 tap gaussian using linear filtering (5 fetches)
static const char *ppFragBlur =
	"uniform sampler2D u_src;\n"
	"uniform vec2 u_dir;\n"
	"void main() {\n"
	"	vec3 c = texture2D( u_src, v_uv ).rgb * 0.2270270270;\n"
	"	c += ( texture2D( u_src, v_uv + u_dir * 1.3846153846 ).rgb + texture2D( u_src, v_uv - u_dir * 1.3846153846 ).rgb ) * 0.3162162162;\n"
	"	c += ( texture2D( u_src, v_uv + u_dir * 3.2307692308 ).rgb + texture2D( u_src, v_uv - u_dir * 3.2307692308 ).rgb ) * 0.0702702703;\n"
	"	gl_FragColor = vec4( c, 1.0 );\n"
	"}\n";

// occlusion mask for the light shafts: bright pixels at or behind the light emit, everything in front occludes
static const char *ppFragGodMask =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform float u_threshold;\n"
	"uniform float u_lightDist;\n" // <= 0 for parallel (sun) lights: only the sky emits
	"uniform vec2 u_lightUV;\n"
	"uniform float u_aspect;\n"
	"void main() {\n"
	"	float d = texture2D( u_depth, v_uv ).r;\n"
	"	vec3 c = clamp( texture2D( u_src, v_uv ).rgb, 0.0, 64000.0 );\n"
	"	float emit = 0.0;\n"
	"	if ( !PP_IsViewModel( d ) ) {\n"
	"		if ( u_lightDist <= 0.0 ) {\n"
	"			emit = PP_IsSky( d ) || d > 0.9994 ? 1.0 : 0.0;\n"
	"		} else {\n"
	"			emit = smoothstep( u_lightDist * 0.6, u_lightDist * 0.95, PP_LinearDepth( d ) );\n"
	"		}\n"
	"	}\n"
	"	float l = PP_Luma( c );\n"
	"	float bright = max( l - u_threshold, 0.0 ) / max( l, 0.00001 );\n"
	"	float falloff = 1.0 - smoothstep( 0.0, 0.8, length( ( v_uv - u_lightUV ) * vec2( u_aspect, 1.0 ) ) );\n"
	"	gl_FragColor = vec4( c * bright * emit * falloff, 1.0 );\n"
	"}\n";

// radial blur towards the light (GPU Gems 3, chapter 13)
static const char *ppFragGodRays =
	"uniform sampler2D u_src;\n"
	"uniform vec2 u_lightUV;\n"
	"uniform float u_density;\n"
	"uniform float u_weight;\n"
	"uniform float u_decay;\n"
	"uniform float u_intensity;\n"
	"void main() {\n"
	"	const int NUM_SAMPLES = 64;\n"
	"	vec2 delta = ( v_uv - u_lightUV ) * ( u_density / float( NUM_SAMPLES ) );\n"
	"	vec2 uv = v_uv;\n"
	"	float illum = 1.0;\n"
	"	vec3 sum = vec3( 0.0 );\n"
	"	for ( int i = 0; i < NUM_SAMPLES; i++ ) {\n"
	"		uv -= delta;\n"
	"		sum += texture2D( u_src, uv ).rgb * ( illum * u_weight );\n"
	"		illum *= u_decay;\n"
	"	}\n"
	"	gl_FragColor = vec4( sum * u_intensity, 1.0 );\n"
	"}\n";

// screen space reflections: normals are reconstructed from depth since there is no G-buffer
// Code Modification - SSR Specular Reflectivity: how reflective a pixel is comes from the specular
// map of the surface drawn there (rendered into u_specMask by RB_PostProcess_DrawSpecularMask()),
// replacing the earlier "upward facing surfaces only" heuristic.
static const char *ppFragSSR =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform sampler2D u_specMask;\n"
	"uniform float u_strength;\n"
	"uniform float u_specScale;\n"
	"uniform float u_specThreshold;\n"
	"uniform float u_pbrMaxRough;\n"	// Code Modification - PBR Materials
	"uniform float u_maxDist;\n"
	"uniform float u_thickness;\n"
	"uniform int u_steps;\n"
	// Code Modification - Reflection Probes / Downscale Blur: static cubemap fallback where the ray
	// misses, and blurrier reflections on duller surfaces from the downscaled scene pyramid
	"uniform float u_useSSR;\n"
	"uniform float u_useProbe;\n"
	"uniform samplerCube u_probe;\n"
	"uniform float u_probeIntensity;\n"
	"uniform mat3 u_worldToView;\n"
	"uniform sampler2D u_blur0;\n"
	"uniform sampler2D u_blur1;\n"
	"uniform sampler2D u_blur2;\n"
	"uniform float u_glossBlur;\n"
	"vec3 GlossySample( vec2 uv, float rough ) {\n"
	"	vec3 c = texture2D( u_src, uv ).rgb;\n"
	"	float lod = rough * u_glossBlur * 3.0;\n"
	"	if ( lod <= 0.0 ) { return c; }\n"
	"	vec3 b0 = texture2D( u_blur0, uv ).rgb;\n"
	"	if ( lod <= 1.0 ) { return mix( c, b0, lod ); }\n"
	"	vec3 b1 = texture2D( u_blur1, uv ).rgb;\n"
	"	if ( lod <= 2.0 ) { return mix( b0, b1, lod - 1.0 ); }\n"
	"	return mix( b1, texture2D( u_blur2, uv ).rgb, lod - 2.0 );\n"
	"}\n"
	// End of Code Modification - Reflection Probes / Downscale Blur
	"vec3 PosAt( vec2 uv ) { return PP_ViewPos( uv, PP_LinearDepth( texture2D( u_depth, uv ).r ) ); }\n"
	"void main() {\n"
	"	vec3 base = texture2D( u_src, v_uv ).rgb;\n"
	"	float d = texture2D( u_depth, v_uv ).r;\n"
	"	if ( PP_IsViewModel( d ) || PP_IsSky( d ) ) { gl_FragColor = vec4( base, 1.0 ); return; }\n"
	// surfaces without a (bright enough) specular map don't reflect; skip the ray march for them
	// Code Modification - PBR Materials: PBR pixels (mask.b = 1) carry F0 and roughness directly;
	// how glossy they are decides whether a ray is marched, not how bright the specular map is
	"	vec4 specMask = texture2D( u_specMask, v_uv );\n"
	"	float mask, f0, rough;\n"
	"	if ( specMask.b > 0.5 ) {\n"
	"		rough = specMask.g;\n"
	"		mask = clamp( 1.0 - rough / max( u_pbrMaxRough, 0.001 ), 0.0, 1.0 );\n"
	"		f0 = specMask.r;\n"
	"	} else {\n"
	"		float spec = specMask.r;\n"
	"		mask = clamp( ( spec - u_specThreshold ) / max( 1.0 - u_specThreshold, 0.0001 ), 0.0, 1.0 );\n"
	"		f0 = clamp( mask * u_specScale, 0.0, 1.0 );\n"
	"		rough = 1.0 - mask;\n"
	"	}\n"
	"	if ( mask <= 0.0 ) { gl_FragColor = vec4( base, 1.0 ); return; }\n"
	// End of Code Modification - PBR Materials

	"	vec3 p = PP_ViewPos( v_uv, PP_LinearDepth( d ) );\n"
	// pick the neighbor on the same surface for each axis so depth discontinuities don't bend the normal
	"	vec3 pr = PosAt( v_uv + vec2( u_texel.x, 0.0 ) );\n"
	"	vec3 pl = PosAt( v_uv - vec2( u_texel.x, 0.0 ) );\n"
	"	vec3 pu = PosAt( v_uv + vec2( 0.0, u_texel.y ) );\n"
	"	vec3 pd = PosAt( v_uv - vec2( 0.0, u_texel.y ) );\n"
	"	vec3 dx = ( abs( pr.z - p.z ) < abs( p.z - pl.z ) ) ? pr - p : p - pl;\n"
	"	vec3 dy = ( abs( pu.z - p.z ) < abs( p.z - pd.z ) ) ? pu - p : p - pd;\n"
	"	vec3 n = normalize( cross( dx, dy ) );\n"
	"	if ( dot( n, p ) > 0.0 ) { n = -n; }\n"
	"	vec3 v = normalize( p );\n"
	"	vec3 r = normalize( reflect( v, n ) );\n"
	"	float stepLen = u_maxDist / max( float( u_steps ), 1.0 );\n"
	"	vec3 pos = p + n * 0.5;\n"
	"	vec3 prevPos = pos;\n"
	"	vec2 hitUV = vec2( 0.0 );\n"
	"	bool hit = false;\n"
	"	for ( int i = 0; i < 64; i++ ) {\n"
	"		if ( i >= u_steps || u_useSSR < 0.5 ) { break; }\n"
	"		prevPos = pos;\n"
	"		pos += r * stepLen;\n"
	"		if ( pos.z > -1.0 ) { break; }\n"
	"		vec2 uv = PP_ProjectToUV( pos );\n"
	"		if ( uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 ) { break; }\n"
	"		float sd = texture2D( u_depth, uv ).r;\n"
	"		if ( PP_IsViewModel( sd ) ) { continue; }\n"
	"		float diff = -pos.z - PP_LinearDepth( sd );\n"
	"		if ( diff > 0.0 && diff < u_thickness + stepLen ) {\n"
	"			vec3 a = prevPos;\n"
	"			vec3 b = pos;\n"
	"			for ( int j = 0; j < 6; j++ ) {\n"
	"				vec3 m = ( a + b ) * 0.5;\n"
	"				vec2 muv = PP_ProjectToUV( m );\n"
	"				if ( -m.z > PP_LinearDepth( texture2D( u_depth, muv ).r ) ) { b = m; } else { a = m; }\n"
	"			}\n"
	"			hitUV = PP_ProjectToUV( b );\n"
	"			pos = b;\n"
	"			hit = true;\n"
	"			break;\n"
	"		}\n"
	"	}\n"
	// Code Modification - Reflection Probes / Downscale Blur: the probe fills in where the screen has no data
	"	vec3 refl = vec3( 0.0 );\n"
	"	float fade = 0.0;\n"
	"	if ( hit ) {\n"
	"		vec2 edge = smoothstep( 0.0, 0.08, hitUV ) * ( 1.0 - smoothstep( 0.92, 1.0, hitUV ) );\n"
	"		fade = edge.x * edge.y * ( 1.0 - clamp( length( pos - p ) / u_maxDist, 0.0, 1.0 ) );\n"
	"		refl = GlossySample( hitUV, rough );\n"
	"	}\n"
	"	if ( u_useProbe > 0.5 ) {\n"
	"		vec3 rw = r * u_worldToView;\n" // row vector * matrix = transpose( worldToView ) * r: view -> world
	"		vec3 probe = textureCube( u_probe, rw, rough * u_glossBlur * 6.0 ).rgb * u_probeIntensity;\n"
	"		refl = mix( probe, refl, fade );\n"
	"		fade = 1.0;\n"
	"	}\n"
	"	if ( fade <= 0.0 ) { gl_FragColor = vec4( base, 1.0 ); return; }\n"
	// End of Code Modification - Reflection Probes / Downscale Blur
	// Schlick fresnel with the specular map as F0; grazing angles only boost surfaces that have a specular map
	"	float fresnel = f0 + ( 1.0 - f0 ) * pow( 1.0 - max( dot( -v, n ), 0.0 ), 5.0 ) * mask;\n"
	"	float k = clamp( u_strength * fresnel * fade, 0.0, 1.0 );\n"
	"	gl_FragColor = vec4( mix( base, refl, k ), 1.0 );\n"
	"}\n";
// End of Code Modification - SSR Specular Reflectivity

// depth of field: golden angle gather weighted by each sample's circle of confusion
static const char *ppFragDoF =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform float u_focusDist;\n"
	"uniform float u_focusRange;\n"
	"uniform float u_maxBlur;\n"
	"uniform float u_nearBlur;\n"
	"uniform sampler2D u_wide;\n"			// Code Modification - Downscale Blur
	"uniform float u_wideStrength;\n"		// Code Modification - Downscale Blur
	"float FocusDistance() {\n"
	"	if ( u_focusDist > 0.0 ) { return u_focusDist; }\n"
	"	float sum = 0.0;\n"
	"	float cnt = 0.0;\n"
	"	for ( int i = 0; i < 5; i++ ) {\n"
	"		vec2 o = vec2( 0.0 );\n"
	"		if ( i == 1 ) { o = vec2( 0.02, 0.0 ); } else if ( i == 2 ) { o = vec2( -0.02, 0.0 ); }\n"
	"		else if ( i == 3 ) { o = vec2( 0.0, 0.02 ); } else if ( i == 4 ) { o = vec2( 0.0, -0.02 ); }\n"
	"		float d = texture2D( u_depth, vec2( 0.5 ) + o ).r;\n"
	"		if ( !PP_IsViewModel( d ) ) { sum += min( PP_LinearDepth( d ), 8192.0 ); cnt += 1.0; }\n"
	"	}\n"
	"	return cnt > 0.0 ? sum / cnt : 8192.0;\n"
	"}\n"
	"float CoC( float dist, float focus ) {\n"
	"	float c = clamp( ( dist - focus ) / u_focusRange, -1.0, 1.0 );\n"
	"	if ( c < 0.0 ) { c *= u_nearBlur; }\n"
	"	return abs( c ) * u_maxBlur;\n"
	"}\n"
	"void main() {\n"
	"	vec3 center = texture2D( u_src, v_uv ).rgb;\n"
	"	float cd = texture2D( u_depth, v_uv ).r;\n"
	"	if ( PP_IsViewModel( cd ) ) { gl_FragColor = vec4( center, 1.0 ); return; }\n"
	"	float focus = FocusDistance();\n"
	"	float cdist = PP_LinearDepth( cd );\n"
	"	float cc = CoC( cdist, focus );\n"
	"	vec3 sum = center;\n"
	"	float wsum = 1.0;\n"
	"	const int TAPS = 32;\n"
	"	for ( int i = 0; i < TAPS; i++ ) {\n"
	"		float r = sqrt( ( float( i ) + 0.5 ) / float( TAPS ) ) * u_maxBlur;\n"
	"		float a = float( i ) * 2.39996323;\n"
	"		vec2 uv = v_uv + vec2( cos( a ), sin( a ) ) * r * u_texel;\n"
	"		float sd = texture2D( u_depth, uv ).r;\n"
	"		if ( PP_IsViewModel( sd ) ) { continue; }\n"
	"		float sdist = PP_LinearDepth( sd );\n"
	"		float sc = CoC( sdist, focus );\n"
	// samples in front may spread over this pixel; samples behind it are limited by this pixel's blur,
	// so sharp foreground objects are not smeared over a blurred background
	"		float reach = ( sdist < cdist ) ? sc : min( sc, cc );\n"
	"		float w = clamp( reach - r + 1.0, 0.0, 1.0 );\n"
	"		sum += texture2D( u_src, uv ).rgb * w;\n"
	"		wsum += w;\n"
	"	}\n"
	// Code Modification - Downscale Blur: fully defocused pixels fade towards the downscaled and
	// blurred scene, which gives a much wider and smoother blur than the 32 tap gather can
	"	vec3 gathered = sum / wsum;\n"
	"	float wide = u_wideStrength * smoothstep( 0.5, 1.0, cc / max( u_maxBlur, 0.0001 ) );\n"
	"	gl_FragColor = vec4( mix( gathered, texture2D( u_wide, v_uv ).rgb, wide ), 1.0 );\n"
	// End of Code Modification - Downscale Blur
	"}\n";

// camera motion blur by reprojecting the depth buffer with the previous frame's matrices
static const char *ppFragMotionBlur =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform mat4 u_reproject;\n" // previous projection * previous modelview * inverse( current modelview )
	"uniform float u_scale;\n"
	"uniform float u_maxLen;\n"
	"uniform int u_samples;\n"
	// Code Modification - Motion Blur Quality: 1 = shift the samples by a per pixel fraction of one
	// sample step, so the 2^n steps of r_motionBlurQuality turn into fine noise instead of bands.
	// 0 (r_motionBlurQuality 0) gives exactly the original sample positions.
	"uniform float u_dither;\n"
	// End of Code Modification - Motion Blur Quality
	"void main() {\n"
	"	vec3 c = texture2D( u_src, v_uv ).rgb;\n"
	"	float d = texture2D( u_depth, v_uv ).r;\n"
	"	if ( PP_IsViewModel( d ) ) { gl_FragColor = vec4( c, 1.0 ); return; }\n"
	"	vec4 prev = u_reproject * vec4( PP_ViewPos( v_uv, PP_LinearDepth( d ) ), 1.0 );\n"
	"	if ( prev.w <= 0.001 ) { gl_FragColor = vec4( c, 1.0 ); return; }\n"
	"	vec2 vel = ( v_uv - ( prev.xy / prev.w * 0.5 + 0.5 ) ) * u_scale;\n"
	"	float len = length( vel );\n"
	"	if ( len > u_maxLen ) { vel *= u_maxLen / len; }\n"
	"	if ( length( vel / u_texel ) < 0.5 ) { gl_FragColor = vec4( c, 1.0 ); return; }\n"
	"	vec3 sum = c;\n"
	"	float w = 1.0;\n"
	// Code Modification - Motion Blur Quality: interleaved gradient noise (Jimenez 2014), in -0.5..0.5 steps
	"	float jitter = ( fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) ) - 0.5 ) * u_dither;\n"
	// End of Code Modification - Motion Blur Quality
	"	for ( int i = 0; i < 32; i++ ) {\n"
	"		if ( i >= u_samples ) { break; }\n"
	"		vec2 uv = v_uv + vel * ( ( float( i ) + jitter ) / float( u_samples - 1 ) - 0.5 );\n"
	"		if ( PP_IsViewModel( texture2D( u_depth, uv ).r ) ) { continue; }\n" // don't smear the weapon
	"		sum += texture2D( u_src, uv ).rgb;\n"
	"		w += 1.0;\n"
	"	}\n"
	"	gl_FragColor = vec4( sum / w, 1.0 );\n"
	"}\n";

// log luminance for the automatic exposure, averaged with mipmaps
// Code Modification - Scene Luminance: weighted log luminance. R = weight * log( luminance ),
// G = weight, so the mip chain averages both and the adaptation pass divides them. With metering
// enabled the screen center counts more and very dark / very bright outliers (sky, light sources,
// black corners) are clamped so they can't swing the exposure.
static const char *ppFragLuminance =
	"uniform sampler2D u_src;\n"
	"uniform float u_metering;\n"
	"void main() {\n"
	"	float l = PP_Luma( clamp( texture2D( u_src, v_uv ).rgb, 0.0, 64000.0 ) );\n"
	"	float ll = log( max( l, 0.0001 ) );\n"
	"	float w = 1.0;\n"
	"	if ( u_metering > 0.5 ) {\n"
	"		ll = clamp( ll, -6.0, 3.0 );\n" // e^-6 .. e^3: ignore pitch black and light sources
	"		vec2 d = ( v_uv - 0.5 ) * vec2( 1.6, 2.0 );\n"
	"		w = mix( 0.25, 1.0, exp( -4.0 * dot( d, d ) ) );\n"
	"	}\n"
	"	gl_FragColor = vec4( ll * w, w, 0.0, 1.0 );\n"
	"}\n";
// End of Code Modification - Scene Luminance

static const char *ppFragAdapt =
	"uniform sampler2D u_lum;\n"
	"uniform sampler2D u_prev;\n"
	"uniform float u_rate;\n"
	"void main() {\n"
	"	vec2 lw = texture2D( u_lum, vec2( 0.5 ), 16.0 ).rg;\n" // bias reaches the 1x1 mip level
	"	float avg = exp( lw.x / max( lw.y, 0.0001 ) );\n" // Code Modification - Scene Luminance: weighted average
	"	float prev = texture2D( u_prev, vec2( 0.5 ) ).r;\n"
	"	gl_FragColor = vec4( prev + ( avg - prev ) * u_rate, 0.0, 0.0, 1.0 );\n"
	"}\n";

// Code Modification - SSAO: screen space ambient occlusion from the depth buffer (no G-buffer).
// Normals are reconstructed from depth like in the SSR pass, samples are taken on a rotated
// golden-angle disk whose radius is a fixed world size, and the obscurance estimator is modelled on
// the published Alchemy AO formulation (McGuire et al. 2011), normalized to be unit independent.
static const char *ppFragSSAO =
	"uniform sampler2D u_depth;\n"
	"uniform float u_radius;\n"		// world units
	"uniform float u_intensity;\n"
	"uniform int u_samples;\n"
	"vec3 PosAt( vec2 uv ) { return PP_ViewPos( uv, PP_LinearDepth( texture2D( u_depth, uv ).r ) ); }\n"
	"void main() {\n"
	"	float d = texture2D( u_depth, v_uv ).r;\n"
	"	if ( PP_IsViewModel( d ) || PP_IsSky( d ) ) { gl_FragColor = vec4( 1.0 ); return; }\n"
	"	vec3 p = PP_ViewPos( v_uv, PP_LinearDepth( d ) );\n"
	"	vec3 pr = PosAt( v_uv + vec2( u_texel.x, 0.0 ) );\n"
	"	vec3 pl = PosAt( v_uv - vec2( u_texel.x, 0.0 ) );\n"
	"	vec3 pu = PosAt( v_uv + vec2( 0.0, u_texel.y ) );\n"
	"	vec3 pd = PosAt( v_uv - vec2( 0.0, u_texel.y ) );\n"
	"	vec3 dx = ( abs( pr.z - p.z ) < abs( p.z - pl.z ) ) ? pr - p : p - pl;\n"
	"	vec3 dy = ( abs( pu.z - p.z ) < abs( p.z - pd.z ) ) ? pu - p : p - pd;\n"
	"	vec3 n = normalize( cross( dx, dy ) );\n"
	"	if ( dot( n, p ) > 0.0 ) { n = -n; }\n"
	// projected radius in uv units; per pixel rotation (interleaved gradient noise) hides banding, the blur removes the noise
	"	float uvRadius = u_radius * u_proj.x * 0.5 / -p.z;\n"
	"	if ( uvRadius < u_texel.x ) { gl_FragColor = vec4( 1.0 ); return; }\n"
	"	float rot = 6.2831853 * fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );\n"
	"	float aspect = u_proj.y / u_proj.x;\n"
	"	float sum = 0.0;\n"
	"	float count = 0.0;\n"
	"	for ( int i = 0; i < 32; i++ ) {\n"
	"		if ( i >= u_samples ) { break; }\n"
	"		float t = ( float( i ) + 0.5 ) / float( u_samples );\n"
	"		float a = float( i ) * 2.39996323 + rot;\n"
	"		vec2 uv = v_uv + vec2( cos( a ), sin( a ) * aspect ) * ( uvRadius * t );\n"
	"		float sd = texture2D( u_depth, uv ).r;\n"
	"		if ( PP_IsViewModel( sd ) ) { continue; }\n"
	"		vec3 v = PP_ViewPos( uv, PP_LinearDepth( sd ) ) - p;\n"
	"		float vv = dot( v, v );\n"
	// cosine weighted obscurance (normalized so it doesn't depend on the world unit scale); beta (bias)
	// avoids self occlusion on flat surfaces, the range check stops distant geometry from occluding
	"		float occl = max( dot( v, n ) + p.z * 0.002, 0.0 ) / ( sqrt( vv ) + 0.01 );\n"
	"		sum += occl * ( 1.0 - smoothstep( u_radius * 0.75, u_radius, sqrt( vv ) ) );\n"
	"		count += 1.0;\n"
	"	}\n"
	"	float ao = count > 0.0 ? max( 0.0, 1.0 - u_intensity * 1.5 * sum / count ) : 1.0;\n"
	"	gl_FragColor = vec4( ao, ao, ao, 1.0 );\n"
	"}\n";

// depth aware separable blur for the occlusion term, so it doesn't bleed over silhouettes
static const char *ppFragSSAOBlur =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform vec2 u_dir;\n"
	"void main() {\n"
	"	float cd = PP_LinearDepth( texture2D( u_depth, v_uv ).r );\n"
	"	float sum = 0.0;\n"
	"	float wsum = 0.0;\n"
	"	for ( int i = -4; i <= 4; i++ ) {\n"
	"		vec2 uv = v_uv + u_dir * float( i );\n"
	"		float sd = PP_LinearDepth( texture2D( u_depth, uv ).r );\n"
	"		float w = exp( -float( i * i ) / 8.0 ) * ( 1.0 - smoothstep( 0.0, 0.05, abs( sd - cd ) / max( cd, 1.0 ) ) );\n"
	"		sum += texture2D( u_src, uv ).r * w;\n"
	"		wsum += w;\n"
	"	}\n"
	"	float ao = wsum > 0.0 ? sum / wsum : 1.0;\n"
	"	gl_FragColor = vec4( ao, ao, ao, 1.0 );\n"
	"}\n";

static const char *ppFragSSAOApply =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_ao;\n"
	"void main() {\n"
	"	gl_FragColor = vec4( texture2D( u_src, v_uv ).rgb * texture2D( u_ao, v_uv ).r, 1.0 );\n"
	"}\n";
// End of Code Modification - SSAO

// Code Modification - Temporal Anti-Aliasing: accumulation buffer TAA. The projection is jittered
// with a Halton(2,3) sequence, the history is reprojected with the depth buffer and clamped to the
// current frame's 3x3 neighborhood (variance style rejection of stale history). Colors are blended
// in a luminance weighted space so bright HDR pixels don't dominate (fewer fireflies).
static const char *ppFragTAA =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform sampler2D u_history;\n"
	"uniform mat4 u_reproject;\n"	// previous (unjittered) projection * previous modelview * inverse( current modelview )
	"uniform float u_feedback;\n"
	"uniform float u_historyValid;\n"
	"vec3 Compress( vec3 c ) { return c / ( 1.0 + PP_Luma( c ) ); }\n"
	"vec3 Expand( vec3 c ) { return c / max( 1.0 - PP_Luma( c ), 0.0001 ); }\n"
	"vec3 Src( vec2 o ) { return Compress( clamp( texture2D( u_src, v_uv + o * u_texel ).rgb, 0.0, 64000.0 ) ); }\n"
	"void main() {\n"
	"	vec3 c = Src( vec2( 0.0 ) );\n"
	"	vec3 n0 = Src( vec2( -1.0, 0.0 ) ); vec3 n1 = Src( vec2( 1.0, 0.0 ) );\n"
	"	vec3 n2 = Src( vec2( 0.0, -1.0 ) ); vec3 n3 = Src( vec2( 0.0, 1.0 ) );\n"
	"	vec3 n4 = Src( vec2( -1.0, -1.0 ) ); vec3 n5 = Src( vec2( 1.0, -1.0 ) );\n"
	"	vec3 n6 = Src( vec2( -1.0, 1.0 ) ); vec3 n7 = Src( vec2( 1.0, 1.0 ) );\n"
	"	vec3 m1 = c + n0 + n1 + n2 + n3 + n4 + n5 + n6 + n7;\n"
	"	vec3 m2 = c*c + n0*n0 + n1*n1 + n2*n2 + n3*n3 + n4*n4 + n5*n5 + n6*n6 + n7*n7;\n"
	"	vec3 mean = m1 / 9.0;\n"
	"	vec3 sigma = sqrt( max( m2 / 9.0 - mean * mean, 0.0 ) );\n"
	"	vec3 mn = max( mean - sigma * 1.25, min( c, min( min( n0, n1 ), min( n2, n3 ) ) ) );\n"
	"	vec3 mx = min( mean + sigma * 1.25, max( c, max( max( n0, n1 ), max( n2, n3 ) ) ) );\n"
	"	if ( u_historyValid < 0.5 ) { gl_FragColor = vec4( Expand( c ), 1.0 ); return; }\n"
	"	float d = texture2D( u_depth, v_uv ).r;\n"
	"	vec2 prevUV = v_uv;\n" // the view model moves with the camera: its history is where it is now
	"	if ( !PP_IsViewModel( d ) ) {\n"
	"		vec4 prev = u_reproject * vec4( PP_ViewPos( v_uv, PP_LinearDepth( d ) ), 1.0 );\n"
	"		if ( prev.w <= 0.001 ) { gl_FragColor = vec4( Expand( c ), 1.0 ); return; }\n"
	"		prevUV = prev.xy / prev.w * 0.5 + 0.5;\n"
	"	}\n"
	"	if ( prevUV.x < 0.0 || prevUV.x > 1.0 || prevUV.y < 0.0 || prevUV.y > 1.0 ) { gl_FragColor = vec4( Expand( c ), 1.0 ); return; }\n"
	"	vec3 h = clamp( Compress( clamp( texture2D( u_history, prevUV ).rgb, 0.0, 64000.0 ) ), mn, mx );\n"
	// trust the history less where it moved a lot (sub pixel resampling of the history blurs)
	"	float motion = length( ( prevUV - v_uv ) / u_texel );\n"
	"	float fb = u_feedback * mix( 1.0, 0.85, clamp( motion / 8.0, 0.0, 1.0 ) );\n"
	"	gl_FragColor = vec4( Expand( mix( c, h, fb ) ), 1.0 );\n"
	"}\n";
// End of Code Modification - Temporal Anti-Aliasing

// Code Modification - Distortion Maps: heat haze / refraction surfaces are not drawn with
// _currentRender (an 8 bit copy of the scene), they write a screen space offset into a distortion
// buffer instead, and one fullscreen pass applies all of them to the HDR scene. The vertex math
// reproduces what the stock heatHaze programs compute (distance scaled deform magnitude).
static const char *ppDistortionVertexShader =
	"#version 110\n"
	"uniform vec4 u_scroll;\n"		// vertexParm 0
	"uniform vec4 u_magnitude;\n"	// vertexParm 1
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_maskUV;\n"
	"varying vec2 v_scale;\n"
	"varying vec4 v_color;\n"
	"void main() {\n"
	"	gl_Position = ftransform();\n"
	"	vec4 eye = gl_ModelViewMatrix * gl_Vertex;\n"
	"	v_bumpUV = gl_MultiTexCoord0.xy + u_scroll.xy;\n"
	"	v_maskUV = gl_MultiTexCoord0.xy;\n"
	// the deform shrinks with distance, and is clamped so it doesn't get extreme near the eye
	"	v_scale = min( gl_ProjectionMatrix[0][0] / max( -eye.z, 1.0 ), 0.02 ) * u_magnitude.xy;\n"
	"	v_color = gl_Color;\n"
	"}\n";

static const char *ppDistortionFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_bump;\n"
	"uniform sampler2D u_mask;\n"
	"uniform float u_useMask;\n"
	"uniform float u_useVertexColor;\n"
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_maskUV;\n"
	"varying vec2 v_scale;\n"
	"varying vec4 v_color;\n"
	"uniform float u_scale;\n"
	"void main() {\n"
	"	vec4 b = texture2D( u_bump, v_bumpUV );\n"
	"	vec2 n = vec2( b.a, b.g ) * 2.0 - 1.0;\n" // Doom 3 bump maps keep X in alpha
	"	vec2 k = v_scale * u_scale;\n"
	"	if ( u_useMask > 0.5 ) { k *= texture2D( u_mask, v_maskUV ).r; }\n"
	"	if ( u_useVertexColor > 0.5 ) { k *= v_color.r; }\n"
	"	gl_FragColor = vec4( n * k, 0.0, 1.0 );\n"
	"}\n";

static const char *ppFragDistortionApply =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_distortion;\n"
	"void main() {\n"
	"	vec2 o = texture2D( u_distortion, v_uv ).rg;\n"
	"	gl_FragColor = vec4( texture2D( u_src, clamp( v_uv + o, 0.0, 1.0 ) ).rgb, 1.0 );\n"
	"}\n";
// End of Code Modification - Distortion Maps

// composite, exposure, tonemapping, color grading, gamma and the per pixel effects
static const char *ppFragFinal =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_bloom0;\n"
	"uniform sampler2D u_bloom1;\n"
	"uniform sampler2D u_bloom2;\n"
	"uniform sampler2D u_bloom3;\n"
	"uniform sampler2D u_god;\n"
	"uniform sampler2D u_adapt;\n"
	"uniform float u_useBloom;\n"
	"uniform float u_bloomIntensity;\n"
	"uniform vec4 u_bloomWeights;\n"
	"uniform float u_useGod;\n"
	"uniform float u_godStrength;\n"
	"uniform float u_hdr;\n"
	"uniform float u_exposure;\n"
	"uniform float u_autoExposure;\n"
	"uniform vec3 u_autoExposureParms;\n" // key, min, max
	"uniform int u_toneMap;\n"
	"uniform float u_whitePoint;\n"
	"uniform float u_saturation;\n"
	"uniform float u_contrast;\n"
	"uniform vec3 u_tint;\n"
	"uniform float u_applyGamma;\n"
	"uniform vec2 u_gammaBrightness;\n" // brightness, 1 / gamma
	"uniform float u_sharpen;\n"
	"uniform float u_vignette;\n"
	"uniform float u_grain;\n"
	"uniform float u_chromatic;\n"
	"vec3 Fetch( vec2 uv ) {\n"
	"	if ( u_chromatic > 0.0 ) {\n"
	"		vec2 dir = ( uv - 0.5 ) * u_chromatic * 0.01;\n"
	"		return vec3( texture2D( u_src, uv + dir ).r, texture2D( u_src, uv ).g, texture2D( u_src, uv - dir ).b );\n"
	"	}\n"
	"	return texture2D( u_src, uv ).rgb;\n"
	"}\n"
	"vec3 Hable( vec3 x ) {\n"
	"	const float A = 0.15; const float B = 0.50; const float C = 0.10;\n"
	"	const float D = 0.20; const float E = 0.02; const float F = 0.30;\n"
	"	return ( ( x * ( A * x + C * B ) + D * E ) / ( x * ( A * x + B ) + D * F ) ) - E / F;\n"
	"}\n"
	"vec3 ToneMap( vec3 c ) {\n"
	"	if ( u_toneMap == 1 ) {\n"
	"		float w2 = u_whitePoint * u_whitePoint;\n"
	"		return c * ( 1.0 + c / w2 ) / ( 1.0 + c );\n"
	"	} else if ( u_toneMap == 2 ) {\n"
	"		return Hable( c * 2.0 ) / Hable( vec3( u_whitePoint ) );\n"
	"	} else if ( u_toneMap == 3 ) {\n"
	"		return clamp( ( c * ( 2.51 * c + 0.03 ) ) / ( c * ( 2.43 * c + 0.59 ) + 0.14 ), 0.0, 1.0 );\n"
	"	}\n"
	"	return clamp( c, 0.0, 1.0 );\n"
	"}\n"
	"void main() {\n"
	"	vec3 c = Fetch( v_uv );\n"
	"	if ( u_sharpen > 0.0 ) {\n"
	"		vec3 n = Fetch( v_uv + vec2( u_texel.x, 0.0 ) ) + Fetch( v_uv - vec2( u_texel.x, 0.0 ) )\n"
	"		       + Fetch( v_uv + vec2( 0.0, u_texel.y ) ) + Fetch( v_uv - vec2( 0.0, u_texel.y ) );\n"
	"		c = max( c + ( c * 4.0 - n ) * ( u_sharpen * 0.25 ), 0.0 );\n"
	"	}\n"
	"	if ( u_useBloom > 0.5 ) {\n"
	"		vec3 b = texture2D( u_bloom0, v_uv ).rgb * u_bloomWeights.x + texture2D( u_bloom1, v_uv ).rgb * u_bloomWeights.y\n"
	"		       + texture2D( u_bloom2, v_uv ).rgb * u_bloomWeights.z + texture2D( u_bloom3, v_uv ).rgb * u_bloomWeights.w;\n"
	"		c += b * u_bloomIntensity;\n"
	"	}\n"
	"	if ( u_useGod > 0.5 ) {\n"
	"		c += texture2D( u_god, v_uv ).rgb * u_godStrength;\n"
	"	}\n"
	"	if ( u_hdr > 0.5 ) {\n"
	"		float e = u_exposure;\n"
	"		if ( u_autoExposure > 0.5 ) {\n"
	"			float avg = max( texture2D( u_adapt, vec2( 0.5 ) ).r, 0.0001 );\n"
	"			e *= clamp( u_autoExposureParms.x / avg, u_autoExposureParms.y, u_autoExposureParms.z );\n"
	"		}\n"
	"		c = ToneMap( max( c * e, 0.0 ) );\n"
	"	}\n"
	"	float l = PP_Luma( c );\n"
	"	c = mix( vec3( l ), c, u_saturation );\n"
	"	c = ( c - 0.5 ) * u_contrast + 0.5;\n"
	"	c = max( c * u_tint, 0.0 );\n"
	"	if ( u_applyGamma > 0.5 ) {\n"
	"		c = pow( clamp( c * u_gammaBrightness.x, 0.0, 1.0 ), vec3( u_gammaBrightness.y ) );\n"
	"	}\n"
	"	if ( u_vignette > 0.0 ) {\n"
	"		vec2 d = v_uv - 0.5;\n"
	"		c *= clamp( 1.0 - dot( d, d ) * u_vignette * 2.0, 0.0, 1.0 );\n"
	"	}\n"
	"	if ( u_grain > 0.0 ) {\n"
	"		float n = fract( sin( dot( v_uv + fract( u_time * 0.37 ), vec2( 12.9898, 78.233 ) ) ) * 43758.5453 );\n"
	"		c += ( n - 0.5 ) * u_grain;\n"
	"	}\n"
	"	gl_FragColor = vec4( clamp( c, 0.0, 1.0 ), 1.0 );\n"
	"}\n";

// Code Modification - Subsurface Scattering: skin mask geometry pass. Same vertex shader as the
// specular mask (fixed function matrices, ftransform). R = strength, G = width / 4.
// Skin tone test for automatically detected materials: the chroma of the diffuse texel in YCbCr
// (the classic skin color detector range Cb 77..127, Cr 133..173 of 255) with soft edges, so
// clothes, hair and armor that share the texture with the face don't scatter.
static const char *ppSSSMaskFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_spec;\n"		// subsurfaceMap (white without one), diffuse texture space
	"uniform sampler2D u_alpha;\n"
	"uniform sampler2D u_diffuse;\n"
	"uniform vec3 u_color;\n"			// diffuse stage color
	"uniform vec3 u_sss;\n"			// strength, width / 4, 1 = apply the skin tone test
	"uniform float u_useAlphaTest;\n"
	"uniform float u_alphaScale;\n"
	"uniform float u_alphaRef;\n"
	"varying vec2 v_specUV;\n"
	"varying vec2 v_alphaUV;\n"
	"void main() {\n"
	"	if ( u_useAlphaTest > 0.5 && texture2D( u_alpha, v_alphaUV ).a * u_alphaScale <= u_alphaRef ) { discard; }\n"
	"	float s = u_sss.x * texture2D( u_spec, v_specUV ).r;\n"
	"	if ( u_sss.z > 0.5 ) {\n"
	"		vec3 c = texture2D( u_diffuse, v_specUV ).rgb * u_color;\n"
	"		float y = dot( c, vec3( 0.299, 0.587, 0.114 ) );\n"
	"		float cb = 0.5 + ( c.b - y ) * 0.564;\n"
	"		float cr = 0.5 + ( c.r - y ) * 0.713;\n"
	"		float tone = smoothstep( 0.27, 0.31, cb ) * ( 1.0 - smoothstep( 0.49, 0.53, cb ) )\n"
	"			* smoothstep( 0.50, 0.53, cr ) * ( 1.0 - smoothstep( 0.67, 0.71, cr ) )\n"
	"			* smoothstep( 0.03, 0.08, y );\n"
	"		s *= tone;\n"
	"	}\n"
	"	gl_FragColor = vec4( s, u_sss.y, 0.0, 1.0 );\n"
	"}\n";

// Separable screen space subsurface scattering (after Jimenez et al., "Separable Subsurface
// Scattering", 2015): one horizontal and one vertical pass of a 1D kernel derived from the sum of
// gaussians skin diffusion profile (d'Eon and Luebke, GPU Gems 3 chapter 14), built on the CPU in
// PP_SSS_BuildKernel(). The kernel is in world units and scaled to pixels by the depth of the
// center pixel, so the scattering looks the same at any distance. Samples that are not skin, or are
// on another surface (depth jump), are replaced by the center color, which keeps light from
// bleeding over silhouettes and onto the background. Non-skin pixels return right away.
static const char *ppFragSSS =
	"uniform sampler2D u_src;\n"
	"uniform sampler2D u_depth;\n"
	"uniform sampler2D u_mask;\n"
	"uniform vec4 u_kernel[25];\n"		// rgb = weight, a = offset in -1..1 of the width; [0] = center
	"uniform int u_samples;\n"
	"uniform vec2 u_dir;\n"				// (1, 0) or (0, 1)
	"uniform float u_strength;\n"
	"uniform float u_width;\n"			// r_sssWidth in world units
	"uniform float u_depthTolerance;\n"
	"uniform float u_maxUV;\n"			// limit of the kernel radius in texture coordinates
	"uniform float u_debug;\n"
	"float SSS_Dist( float d ) {\n"
	// the view model is drawn with glDepthRange( 0, 0.5 )
	"	return PP_LinearDepth( PP_IsViewModel( d ) ? d * 2.0 : d );\n"
	"}\n"
	"void main() {\n"
	"	vec4 c = texture2D( u_src, v_uv );\n"
	"	vec4 m = texture2D( u_mask, v_uv );\n"
	"	if ( u_debug > 0.5 ) { gl_FragColor = vec4( m.r, m.g, 0.0, 1.0 ); return; }\n"
	"	float s = clamp( m.r * u_strength, 0.0, 2.0 );\n"
	"	if ( s <= 0.001 ) { gl_FragColor = c; return; }\n"
	"	float dist = SSS_Dist( texture2D( u_depth, v_uv ).r );\n"
	"	float width = u_width * m.g * 4.0;\n"
	"	float proj = u_dir.x > 0.5 ? u_proj.x : u_proj.y;\n"
	"	vec2 stepUV = u_dir * min( 0.5 * proj * width / max( dist, 0.01 ), u_maxUV );\n"
	"	float tolerance = max( width * u_depthTolerance, 0.01 );\n"
	"	vec3 sum = c.rgb * u_kernel[0].rgb;\n"
	"	for ( int i = 1; i < 25; i++ ) {\n"
	"		if ( i >= u_samples ) { break; }\n"
	"		vec2 uv = v_uv + stepUV * u_kernel[i].a;\n"
	"		vec3 sc = texture2D( u_src, uv ).rgb;\n"
	"		float sd = SSS_Dist( texture2D( u_depth, uv ).r );\n"
	"		float sm = texture2D( u_mask, uv ).r;\n"
	"		float w = clamp( 1.0 - abs( sd - dist ) / tolerance, 0.0, 1.0 ) * step( 0.001, sm );\n"
	"		sum += mix( c.rgb, sc, w ) * u_kernel[i].rgb;\n"
	"	}\n"
	// strength > 1 overshoots the blur slightly, clamp so it can't go negative
	"	gl_FragColor = vec4( max( mix( c.rgb, sum, s ), vec3( 0.0 ) ), c.a );\n"
	"}\n";
// End of Code Modification - Subsurface Scattering

// Code Modification - SSR Specular Reflectivity: geometry pass that writes the specular map intensity
// of every opaque / perforated surface into a mask that the SSR pass uses as reflectivity.
// Standalone shaders (no fullscreen quad helpers), drawn with the fixed function matrices so
// ftransform() produces exactly the depth of the depth fill pass.
static const char *ppSpecMaskVertexShader =
	"#version 110\n"
	"uniform vec4 u_specS;\n"	// texture matrix rows, as from RB_GetShaderTextureMatrix()
	"uniform vec4 u_specT;\n"
	"uniform vec4 u_alphaS;\n"
	"uniform vec4 u_alphaT;\n"
	"varying vec2 v_specUV;\n"
	"varying vec2 v_alphaUV;\n"
	"void main() {\n"
	"	gl_Position = ftransform();\n"
	"	vec4 st = vec4( gl_MultiTexCoord0.xy, 0.0, 1.0 );\n"
	"	v_specUV = vec2( dot( st, u_specS ), dot( st, u_specT ) );\n"
	"	v_alphaUV = vec2( dot( st, u_alphaS ), dot( st, u_alphaT ) );\n"
	"}\n";

static const char *ppSpecMaskFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_spec;\n"
	"uniform sampler2D u_alpha;\n"
	"uniform vec3 u_color;\n"		// specular stage color (registers)
	// Code Modification - PBR Materials: with u_pbr.x > 0.5, u_spec is the ORM map, u_diffuse the
	// diffuse map (both in diffuse texture space) and u_color the diffuse color; u_pbr.yz are
	// constant roughness / metalness overrides (< 0 = from the map)
	"uniform sampler2D u_diffuse;\n"
	"uniform vec4 u_pbr;\n"
	// End of Code Modification - PBR Materials
	"uniform float u_useAlphaTest;\n"
	"uniform float u_alphaScale;\n"
	"uniform float u_alphaRef;\n"
	"varying vec2 v_specUV;\n"
	"varying vec2 v_alphaUV;\n"
	"void main() {\n"
	// perforated surfaces: same test as RB_T_FillDepthBuffer(), so holes don't get a reflectivity
	"	if ( u_useAlphaTest > 0.5 && texture2D( u_alpha, v_alphaUV ).a * u_alphaScale <= u_alphaRef ) { discard; }\n"
	// Code Modification - PBR Materials: mask layout R = reflectivity at normal incidence,
	// G = roughness, B = 1 for PBR pixels (0 = R is the specular map intensity, original)
	"	if ( u_pbr.x > 0.5 ) {\n"
	"		vec3 orm = texture2D( u_spec, v_specUV ).rgb;\n"
	"		float rough = u_pbr.y >= 0.0 ? u_pbr.y : orm.g;\n"
	"		float metal = u_pbr.z >= 0.0 ? u_pbr.z : orm.b;\n"
	"		vec3 albedo = texture2D( u_diffuse, v_specUV ).rgb * u_color;\n"
	"		float f0 = mix( 0.04, dot( albedo, vec3( 0.2126, 0.7152, 0.0722 ) ), metal ) * orm.r;\n"
	"		gl_FragColor = vec4( f0, rough, 1.0, 1.0 );\n"
	"		return;\n"
	"	}\n"
	// End of Code Modification - PBR Materials
	"	vec3 spec = texture2D( u_spec, v_specUV ).rgb * u_color;\n"
	"	gl_FragColor = vec4( dot( spec, vec3( 0.2126, 0.7152, 0.0722 ) ), 0.0, 0.0, 1.0 );\n"
	"}\n";
// End of Code Modification - SSR Specular Reflectivity

/*
=================================================================================

State

=================================================================================
*/

typedef struct {
	GLuint	fbo;
	GLuint	tex;
	int		width;
	int		height;
} ppTarget_t;

enum {
	PPP_BRIGHT,
	PPP_BLUR,
	PPP_GODMASK,
	PPP_GODRAYS,
	PPP_SSR,
	PPP_DOF,
	PPP_MOTIONBLUR,
	PPP_LUMINANCE,
	PPP_ADAPT,
	PPP_FINAL,
	PPP_CUSTOM,
	PPP_SPECMASK,	// Code Modification - SSR Specular Reflectivity
	// Code Modification - idTech6 Effects
	PPP_SSAO,
	PPP_SSAOBLUR,
	PPP_SSAOAPPLY,
	PPP_TAA,
	PPP_DISTORTION,
	PPP_DISTORTIONAPPLY,
	// End of Code Modification - idTech6 Effects
	// Code Modification - Subsurface Scattering
	PPP_SSSMASK,
	PPP_SSS,
	// End of Code Modification - Subsurface Scattering
	PPP_NUM
};

static const int PP_BLOOM_LEVELS = 4;
static const int PP_LUM_SIZE = 256;

static struct ppState_t {
	bool		loaded;				// entry points looked up
	bool		supported;			// FBO + GLSL available
	bool		hdrSupported;		// float textures available
	bool		programsTried;		// compiled once (successfully or not)
	bool		programsOk;
	bool		disabledByError;	// stop trying after a failure until vid_restart / reloadPostProcess

	int			defaultSamples;		// MSAA samples of the window framebuffer
	int			maxSamples;

	// allocated configuration
	int			width;
	int			height;
	int			samples;
	bool		hdr;
	int			extras;				// Code Modification - idTech6 Effects: PP_EXTRA_* targets that exist
	bool		allocated;

	GLuint		sceneFBO;			// rendered into (multisampled if samples > 1)
	GLuint		msColorRB;
	GLuint		msDepthRB;
	GLuint		resolveFBO;			// single sampled textures the post chain reads
	GLuint		sceneColor;
	GLuint		sceneDepth;

	ppTarget_t	ping[2];
	ppTarget_t	bloom[PP_BLOOM_LEVELS];
	ppTarget_t	bloomTmp[PP_BLOOM_LEVELS];
	ppTarget_t	godMask;
	ppTarget_t	godRays;
	ppTarget_t	lum;
	ppTarget_t	adapt[2];
	ppTarget_t	ldr;
	ppTarget_t	specMask;			// Code Modification - SSR Specular Reflectivity: reflectivity from specular maps
	// Code Modification - idTech6 Effects
	ppTarget_t	ssao[2];			// half resolution occlusion + blur temp
	ppTarget_t	blurPyramid[3];		// downscaled and blurred scene: 1/2, 1/4, 1/8 (Downscale Blur)
	ppTarget_t	taa[2];				// temporal anti-aliasing history ping-pong
	int			taaIndex;
	bool		taaValid;
	ppTarget_t	distortion;			// RG16F screen space offsets, depth tested against the scene
	int			distortionFrame;	// backEnd.frameCount of the last distortion draw
	idStr		probeMap;			// map the probe cache belongs to
	idList<idImage *> probeImages;	// per area, NULL = not baked
	idList<bool> probeChecked;
	double		lumDebugTime;
	// End of Code Modification - idTech6 Effects
	int			adaptIndex;
	bool		adaptValid;

	GLuint		programs[PPP_NUM];
	GLuint		vertexShader;
	idStr		customShaderName;

	// per view state
	bool		fboBound;			// the scene FBO is the current render target
	bool		copyRebind;			// a copy resolved the MSAA target and changed the read binding

	// motion blur history
	bool		havePrevView;
	float		prevModelView[16];
	float		prevProjection[16];
	idVec3		prevOrigin;
	double		prevTime;
	int			lastProcessedFrame;

	// god ray light tracking, to fade instead of popping when the dominant light changes
	const void *godLight;
	float		godFade;

	bool		lastUnclamped;		// state the ARB programs were built for

	int			specMaskFrame;		// Code Modification - SSR Specular Reflectivity: backEnd.frameCount of the last mask pass

	// Code Modification - Dynamic Resolution: full size copies of the inputs of the post chain. The
	// scaled view is drawn into the lower left corner of the scene target, then stretched into these.
	GLuint		upFBO;
	GLuint		upColor;
	GLuint		upDepth;
	ppTarget_t	upSpecMask;
	ppTarget_t	upDistortion;
	// End of Code Modification - Dynamic Resolution

	// Code Modification - Subsurface Scattering: skin mask (only allocated while r_sss is on)
	ppTarget_t	sssMask;
	ppTarget_t	upSssMask;			// full size copy for dynamic resolution
	int			sssMaskFrame;		// backEnd.frameCount of the last mask pass
	int			sssKernelSamples;	// kernel in sssKernel was built for this sample count
	float		sssKernel[25][4];
	// End of Code Modification - Subsurface Scattering
} pp;

/*
=================================================================================

Helpers

=================================================================================
*/

static void *PP_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define PP_LOAD( member, name, alt ) \
	ppgl.member = ( pp##member##_t )PP_GetProc( name, alt ); \
	if ( !ppgl.member ) { missing = name; }

static void PP_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &ppgl, 0, sizeof( ppgl ) );

	PP_LOAD( GenFramebuffers, "glGenFramebuffers", "glGenFramebuffersEXT" );
	PP_LOAD( DeleteFramebuffers, "glDeleteFramebuffers", "glDeleteFramebuffersEXT" );
	PP_LOAD( BindFramebuffer, "glBindFramebuffer", "glBindFramebufferEXT" );
	PP_LOAD( FramebufferTexture2D, "glFramebufferTexture2D", "glFramebufferTexture2DEXT" );
	PP_LOAD( FramebufferRenderbuffer, "glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT" );
	PP_LOAD( CheckFramebufferStatus, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT" );
	PP_LOAD( GenRenderbuffers, "glGenRenderbuffers", "glGenRenderbuffersEXT" );
	PP_LOAD( DeleteRenderbuffers, "glDeleteRenderbuffers", "glDeleteRenderbuffersEXT" );
	PP_LOAD( BindRenderbuffer, "glBindRenderbuffer", "glBindRenderbufferEXT" );
	PP_LOAD( RenderbufferStorageMultisample, "glRenderbufferStorageMultisample", "glRenderbufferStorageMultisampleEXT" );
	PP_LOAD( BlitFramebuffer, "glBlitFramebuffer", "glBlitFramebufferEXT" );
	PP_LOAD( GenerateMipmap, "glGenerateMipmap", "glGenerateMipmapEXT" );

	PP_LOAD( CreateShader, "glCreateShader", NULL );
	PP_LOAD( DeleteShader, "glDeleteShader", NULL );
	PP_LOAD( ShaderSource, "glShaderSource", NULL );
	PP_LOAD( CompileShader, "glCompileShader", NULL );
	PP_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	PP_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	PP_LOAD( CreateProgram, "glCreateProgram", NULL );
	PP_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	PP_LOAD( AttachShader, "glAttachShader", NULL );
	PP_LOAD( LinkProgram, "glLinkProgram", NULL );
	PP_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	PP_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	PP_LOAD( UseProgram, "glUseProgram", NULL );
	PP_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	PP_LOAD( Uniform1i, "glUniform1i", NULL );
	PP_LOAD( Uniform1f, "glUniform1f", NULL );
	PP_LOAD( Uniform2f, "glUniform2f", NULL );
	PP_LOAD( Uniform3f, "glUniform3f", NULL );
	PP_LOAD( Uniform4f, "glUniform4f", NULL );
	PP_LOAD( UniformMatrix3fv, "glUniformMatrix3fv", NULL );
	PP_LOAD( UniformMatrix4fv, "glUniformMatrix4fv", NULL );

	pp.loaded = true;
	pp.supported = ( missing == NULL ) && glConfig.glVersion >= 2.0f
		&& ( glConfig.glVersion >= 3.0f || R_CheckExtension( "GL_EXT_packed_depth_stencil" ) );
	pp.hdrSupported = pp.supported && ( glConfig.glVersion >= 3.0f || R_CheckExtension( "GL_ARB_texture_float" ) );

	if ( missing ) {
		common->Printf( "Post processing unavailable: missing %s\n", missing );
	} else if ( !pp.supported ) {
		common->Printf( "Post processing unavailable: needs OpenGL 2.0 and packed depth/stencil textures\n" );
	} else {
		common->Printf( "Post processing available%s (r_postProcess)\n", pp.hdrSupported ? " with HDR" : "" );
	}
}

// binds a raw GL texture and invalidates the engine's texture cache for that unit,
// so the next idImage::Bind() on it really rebinds
static void PP_BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
}

static void PP_RestoreTextureUnit0( void ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglClientActiveTextureARB( GL_TEXTURE0_ARB );
	backEnd.glState.currenttmu = 0;
}

static GLuint PP_CreateTexture( int w, int h, GLenum internalFormat, GLenum format, GLenum type, bool linear, bool mipmaps ) {
	GLuint tex;
	qglGenTextures( 1, &tex );
	PP_BindTexture( 0, tex );
	qglTexImage2D( GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, NULL );
	if ( mipmaps ) {
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR );
	} else {
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, PP_GL_TEXTURE_MAX_LEVEL, 0 );
	}
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	return tex;
}

static bool PP_CheckFBO( const char *name ) {
	GLenum status = ppgl.CheckFramebufferStatus( PP_GL_FRAMEBUFFER );
	if ( status != PP_GL_FRAMEBUFFER_COMPLETE ) {
		common->Warning( "Post processing: framebuffer '%s' incomplete (0x%x)", name, status );
		return false;
	}
	return true;
}

static bool PP_CreateTarget( ppTarget_t &t, int w, int h, bool hdr, bool mipmaps, const char *name ) {
	t.width = Max( w, 1 );
	t.height = Max( h, 1 );
	if ( hdr ) {
		t.tex = PP_CreateTexture( t.width, t.height, PP_GL_RGBA16F, GL_RGBA, GL_FLOAT, true, mipmaps );
	} else {
		t.tex = PP_CreateTexture( t.width, t.height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, true, mipmaps );
	}
	ppgl.GenFramebuffers( 1, &t.fbo );
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, t.fbo );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0 );
	return PP_CheckFBO( name );
}

static void PP_DestroyTarget( ppTarget_t &t ) {
	if ( t.fbo ) {
		ppgl.DeleteFramebuffers( 1, &t.fbo );
	}
	if ( t.tex ) {
		qglDeleteTextures( 1, &t.tex );
	}
	memset( &t, 0, sizeof( t ) );
}

static void PP_FreeTargets( void ) {
	if ( !pp.allocated && !pp.sceneFBO && !pp.resolveFBO ) {
		return;
	}
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
	pp.fboBound = false;

	if ( pp.sceneFBO && pp.sceneFBO != pp.resolveFBO ) {
		ppgl.DeleteFramebuffers( 1, &pp.sceneFBO );
	}
	if ( pp.resolveFBO ) {
		ppgl.DeleteFramebuffers( 1, &pp.resolveFBO );
	}
	if ( pp.msColorRB ) {
		ppgl.DeleteRenderbuffers( 1, &pp.msColorRB );
	}
	if ( pp.msDepthRB ) {
		ppgl.DeleteRenderbuffers( 1, &pp.msDepthRB );
	}
	if ( pp.sceneColor ) {
		qglDeleteTextures( 1, &pp.sceneColor );
	}
	if ( pp.sceneDepth ) {
		qglDeleteTextures( 1, &pp.sceneDepth );
	}
	pp.sceneFBO = pp.resolveFBO = pp.msColorRB = pp.msDepthRB = pp.sceneColor = pp.sceneDepth = 0;

	for ( int i = 0; i < 2; i++ ) {
		PP_DestroyTarget( pp.ping[i] );
		PP_DestroyTarget( pp.adapt[i] );
	}
	for ( int i = 0; i < PP_BLOOM_LEVELS; i++ ) {
		PP_DestroyTarget( pp.bloom[i] );
		PP_DestroyTarget( pp.bloomTmp[i] );
	}
	PP_DestroyTarget( pp.godMask );
	PP_DestroyTarget( pp.godRays );
	PP_DestroyTarget( pp.lum );
	PP_DestroyTarget( pp.ldr );
	PP_DestroyTarget( pp.specMask );	// Code Modification - SSR Specular Reflectivity
	// Code Modification - idTech6 Effects
	for ( int i = 0; i < 2; i++ ) {
		PP_DestroyTarget( pp.ssao[i] );
		PP_DestroyTarget( pp.taa[i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		PP_DestroyTarget( pp.blurPyramid[i] );
	}
	PP_DestroyTarget( pp.distortion );
	pp.taaValid = false;
	pp.distortionFrame = -1;
	// End of Code Modification - idTech6 Effects

	// Code Modification - Dynamic Resolution
	if ( pp.upFBO ) {
		ppgl.DeleteFramebuffers( 1, &pp.upFBO );
	}
	if ( pp.upColor ) {
		qglDeleteTextures( 1, &pp.upColor );
	}
	if ( pp.upDepth ) {
		qglDeleteTextures( 1, &pp.upDepth );
	}
	pp.upFBO = pp.upColor = pp.upDepth = 0;
	PP_DestroyTarget( pp.upSpecMask );
	PP_DestroyTarget( pp.upDistortion );
	// End of Code Modification - Dynamic Resolution

	// Code Modification - Subsurface Scattering
	PP_DestroyTarget( pp.sssMask );
	PP_DestroyTarget( pp.upSssMask );
	pp.sssMaskFrame = -1;
	// End of Code Modification - Subsurface Scattering

	pp.allocated = false;
	pp.adaptValid = false;
	pp.havePrevView = false;
}

static int PP_WantedSamples( void ) {
	int s = r_multiSamples.GetInteger();
	if ( s <= 1 ) {
		return 1;
	}
	return Min( s, Max( pp.maxSamples, 1 ) );
}

static bool PP_WantHDR( void ) {
	return r_hdr.GetBool() && pp.hdrSupported;
}

// Code Modification - idTech6 Effects: the optional targets only exist while their effect is on
enum {
	PP_EXTRA_SSAO		= 1,
	PP_EXTRA_TAA		= 2,
	PP_EXTRA_BLUR		= 4,
	PP_EXTRA_DISTORTION	= 8,
	PP_EXTRA_DYNRES		= 16,	// Code Modification - Dynamic Resolution
	PP_EXTRA_SSS		= 32	// Code Modification - Subsurface Scattering
};

static int PP_WantedExtras( void ) {
	int extras = 0;
	if ( r_ssao.GetBool() ) {
		extras |= PP_EXTRA_SSAO;
	}
	if ( r_taa.GetBool() ) {
		extras |= PP_EXTRA_TAA;
	}
	if ( r_downscaleBlur.GetBool() ) {
		extras |= PP_EXTRA_BLUR;
	}
	if ( r_distortion.GetBool() && pp.hdrSupported ) {
		extras |= PP_EXTRA_DISTORTION;
	}
	// Code Modification - Dynamic Resolution
	if ( r_dynamicResolution.GetInteger() > 0 ) {
		extras |= PP_EXTRA_DYNRES;
	}
	// End of Code Modification - Dynamic Resolution
	// Code Modification - Subsurface Scattering
	if ( r_sss.GetBool() ) {
		extras |= PP_EXTRA_SSS;
	}
	// End of Code Modification - Subsurface Scattering
	return extras;
}
// End of Code Modification - idTech6 Effects

// (re)creates all render targets when the window size, sample count or HDR mode changed
static bool PP_EnsureTargets( void ) {
	const int w = glConfig.vidWidth;
	const int h = glConfig.vidHeight;
	const int samples = PP_WantedSamples();
	const bool hdr = PP_WantHDR();
	const int extras = PP_WantedExtras();	// Code Modification - idTech6 Effects

	if ( pp.allocated && pp.width == w && pp.height == h && pp.samples == samples && pp.hdr == hdr && pp.extras == extras ) {
		return true;
	}

	PP_FreeTargets();

	pp.width = w;
	pp.height = h;
	pp.samples = samples;
	pp.hdr = hdr;
	pp.extras = extras;	// Code Modification - idTech6 Effects

	bool ok = true;

	// single sampled scene textures, read by the post chain
	if ( hdr ) {
		pp.sceneColor = PP_CreateTexture( w, h, PP_GL_RGBA16F, GL_RGBA, GL_FLOAT, true, false );
	} else {
		pp.sceneColor = PP_CreateTexture( w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, true, false );
	}
	pp.sceneDepth = PP_CreateTexture( w, h, PP_GL_DEPTH24_STENCIL8, PP_GL_DEPTH_STENCIL, PP_GL_UNSIGNED_INT_24_8, false, false );
	qglTexParameteri( GL_TEXTURE_2D, PP_GL_TEXTURE_COMPARE_MODE, GL_NONE );
	qglTexParameteri( GL_TEXTURE_2D, PP_GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE );

	ppgl.GenFramebuffers( 1, &pp.resolveFBO );
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.resolveFBO );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pp.sceneColor, 0 );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
	ok &= PP_CheckFBO( "scene resolve" );

	if ( samples > 1 ) {
		ppgl.GenRenderbuffers( 1, &pp.msColorRB );
		ppgl.BindRenderbuffer( PP_GL_RENDERBUFFER, pp.msColorRB );
		ppgl.RenderbufferStorageMultisample( PP_GL_RENDERBUFFER, samples, hdr ? PP_GL_RGBA16F : GL_RGBA8, w, h );
		ppgl.GenRenderbuffers( 1, &pp.msDepthRB );
		ppgl.BindRenderbuffer( PP_GL_RENDERBUFFER, pp.msDepthRB );
		ppgl.RenderbufferStorageMultisample( PP_GL_RENDERBUFFER, samples, PP_GL_DEPTH24_STENCIL8, w, h );
		ppgl.BindRenderbuffer( PP_GL_RENDERBUFFER, 0 );

		ppgl.GenFramebuffers( 1, &pp.sceneFBO );
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
		ppgl.FramebufferRenderbuffer( PP_GL_FRAMEBUFFER, PP_GL_COLOR_ATTACHMENT0, PP_GL_RENDERBUFFER, pp.msColorRB );
		ppgl.FramebufferRenderbuffer( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, PP_GL_RENDERBUFFER, pp.msDepthRB );
		ppgl.FramebufferRenderbuffer( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, PP_GL_RENDERBUFFER, pp.msDepthRB );
		ok &= PP_CheckFBO( "scene multisample" );
	} else {
		pp.sceneFBO = pp.resolveFBO;
	}

	for ( int i = 0; i < 2; i++ ) {
		ok &= PP_CreateTarget( pp.ping[i], w, h, hdr, false, "ping-pong" );
	}
	for ( int i = 0; i < PP_BLOOM_LEVELS; i++ ) {
		ok &= PP_CreateTarget( pp.bloom[i], w >> ( i + 1 ), h >> ( i + 1 ), hdr, false, "bloom" );
		ok &= PP_CreateTarget( pp.bloomTmp[i], w >> ( i + 1 ), h >> ( i + 1 ), hdr, false, "bloom blur" );
	}
	ok &= PP_CreateTarget( pp.godMask, w / 2, h / 2, hdr, false, "god ray mask" );
	ok &= PP_CreateTarget( pp.godRays, w / 2, h / 2, hdr, false, "god rays" );
	ok &= PP_CreateTarget( pp.ldr, w, h, false, false, "ldr" );

	// Code Modification - SSR Specular Reflectivity: the mask is depth tested against the (resolved)
	// scene depth, so only the visible surface writes its specular intensity.
	ok &= PP_CreateTarget( pp.specMask, w, h, false, false, "specular mask" );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
	ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
	ok &= PP_CheckFBO( "specular mask" );
	// End of Code Modification - SSR Specular Reflectivity

	// Code Modification - idTech6 Effects: SSAO at half resolution, the blur pyramid is
	// 1/2 + 1/4 + 1/8, two TAA history targets, one float distortion target
	for ( int i = 0; i < 2; i++ ) {
		if ( extras & PP_EXTRA_SSAO ) {
			ok &= PP_CreateTarget( pp.ssao[i], w / 2, h / 2, false, false, "ssao" );
		}
		if ( extras & PP_EXTRA_TAA ) {
			ok &= PP_CreateTarget( pp.taa[i], w, h, hdr, false, "taa history" );
		}
	}
	if ( extras & PP_EXTRA_BLUR ) {
		for ( int i = 0; i < 3; i++ ) {
			ok &= PP_CreateTarget( pp.blurPyramid[i], w >> ( i + 1 ), h >> ( i + 1 ), hdr, false, "downscale blur" );
		}
	}
	// the offsets are signed, so the distortion map needs a float format
	if ( extras & PP_EXTRA_DISTORTION ) {
		ok &= PP_CreateTarget( pp.distortion, w, h, true, false, "distortion" );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
		ok &= PP_CheckFBO( "distortion" );
	}
	pp.taaValid = false;
	pp.distortionFrame = -1;
	// End of Code Modification - idTech6 Effects

	// Code Modification - Dynamic Resolution: same formats as the scene textures, so the color and
	// depth/stencil blits are legal; the distortion copy stays float because its offsets are signed
	if ( extras & PP_EXTRA_DYNRES ) {
		if ( hdr ) {
			pp.upColor = PP_CreateTexture( w, h, PP_GL_RGBA16F, GL_RGBA, GL_FLOAT, true, false );
		} else {
			pp.upColor = PP_CreateTexture( w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, true, false );
		}
		pp.upDepth = PP_CreateTexture( w, h, PP_GL_DEPTH24_STENCIL8, PP_GL_DEPTH_STENCIL, PP_GL_UNSIGNED_INT_24_8, false, false );
		qglTexParameteri( GL_TEXTURE_2D, PP_GL_TEXTURE_COMPARE_MODE, GL_NONE );
		qglTexParameteri( GL_TEXTURE_2D, PP_GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE );
		ppgl.GenFramebuffers( 1, &pp.upFBO );
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.upFBO );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pp.upColor, 0 );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, pp.upDepth, 0 );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, pp.upDepth, 0 );
		ok &= PP_CheckFBO( "dynamic resolution" );
		ok &= PP_CreateTarget( pp.upSpecMask, w, h, false, false, "dynamic resolution specular mask" );
		if ( extras & PP_EXTRA_DISTORTION ) {
			ok &= PP_CreateTarget( pp.upDistortion, w, h, true, false, "dynamic resolution distortion" );
		}
	}
	// End of Code Modification - Dynamic Resolution

	// Code Modification - Subsurface Scattering: depth tested against the resolved scene depth like the
	// specular mask, so only the visible skin writes. 8 bit is enough for strength and width.
	pp.sssMaskFrame = -1;
	if ( extras & PP_EXTRA_SSS ) {
		ok &= PP_CreateTarget( pp.sssMask, w, h, false, false, "skin mask" );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
		ppgl.FramebufferTexture2D( PP_GL_FRAMEBUFFER, PP_GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, pp.sceneDepth, 0 );
		ok &= PP_CheckFBO( "skin mask" );
		if ( extras & PP_EXTRA_DYNRES ) {
			ok &= PP_CreateTarget( pp.upSssMask, w, h, false, false, "dynamic resolution skin mask" );
		}
	}
	// End of Code Modification - Subsurface Scattering
	if ( hdr ) {
		ok &= PP_CreateTarget( pp.lum, PP_LUM_SIZE, PP_LUM_SIZE, true, true, "luminance" );
		ok &= PP_CreateTarget( pp.adapt[0], 1, 1, true, false, "adaptation" );
		ok &= PP_CreateTarget( pp.adapt[1], 1, 1, true, false, "adaptation" );
	}

	// start from black: the window framebuffer had defined contents, a new FBO does not
	if ( ok ) {
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
		qglClearColor( 0.0f, 0.0f, 0.0f, 1.0f );
		qglDisable( GL_SCISSOR_TEST );
		qglClear( GL_COLOR_BUFFER_BIT );
		qglEnable( GL_SCISSOR_TEST );
	}

	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
	PP_RestoreTextureUnit0();
	globalImages->BindNull();

	pp.allocated = true;
	pp.adaptValid = false;
	pp.havePrevView = false;

	if ( !ok ) {
		common->Warning( "Post processing disabled: could not create the render targets" );
		PP_FreeTargets();
		pp.disabledByError = true;
		return false;
	}

	common->Printf( "Post processing targets: %dx%d, %s, %d sample(s)\n", w, h, hdr ? "RGBA16F" : "RGBA8", samples );
	return true;
}

static GLuint PP_CompileShader( GLenum type, const char *header, const char *src, const char *name ) {
	GLuint shader = ppgl.CreateShader( type );
	const char *strings[2] = { header ? header : "", src };
	ppgl.ShaderSource( shader, 2, strings, NULL );
	ppgl.CompileShader( shader );

	GLint status = 0;
	ppgl.GetShaderiv( shader, PP_GL_COMPILE_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		ppgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "Post processing: failed to compile '%s':\n%s", name, log );
		ppgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static GLuint PP_LinkProgram( const char *fragSrc, const char *name ) {
	GLuint fs = PP_CompileShader( PP_GL_FRAGMENT_SHADER, ppFragmentCommon, fragSrc, name );
	if ( !fs ) {
		return 0;
	}
	GLuint prog = ppgl.CreateProgram();
	ppgl.AttachShader( prog, pp.vertexShader );
	ppgl.AttachShader( prog, fs );
	ppgl.LinkProgram( prog );
	ppgl.DeleteShader( fs );	// flagged for deletion, freed with the program

	GLint status = 0;
	ppgl.GetProgramiv( prog, PP_GL_LINK_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		ppgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "Post processing: failed to link '%s':\n%s", name, log );
		ppgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}

// Code Modification - SSR Specular Reflectivity: link a program with its own vertex shader
// (the fullscreen vertex shader can't transform scene geometry).
static GLuint PP_LinkProgramWithVertexShader( const char *vertSrc, const char *fragSrc, const char *name ) {
	GLuint vs = PP_CompileShader( PP_GL_VERTEX_SHADER, NULL, vertSrc, name );
	if ( !vs ) {
		return 0;
	}
	GLuint fs = PP_CompileShader( PP_GL_FRAGMENT_SHADER, NULL, fragSrc, name );
	if ( !fs ) {
		ppgl.DeleteShader( vs );
		return 0;
	}
	GLuint prog = ppgl.CreateProgram();
	ppgl.AttachShader( prog, vs );
	ppgl.AttachShader( prog, fs );
	ppgl.LinkProgram( prog );
	ppgl.DeleteShader( vs );
	ppgl.DeleteShader( fs );

	GLint status = 0;
	ppgl.GetProgramiv( prog, PP_GL_LINK_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		ppgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "Post processing: failed to link '%s':\n%s", name, log );
		ppgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}
// End of Code Modification - SSR Specular Reflectivity

static void PP_FreePrograms( void ) {
	if ( !pp.loaded || !pp.supported ) {
		return;
	}
	ppgl.UseProgram( 0 );
	for ( int i = 0; i < PPP_NUM; i++ ) {
		if ( pp.programs[i] ) {
			ppgl.DeleteProgram( pp.programs[i] );
			pp.programs[i] = 0;
		}
	}
	if ( pp.vertexShader ) {
		ppgl.DeleteShader( pp.vertexShader );
		pp.vertexShader = 0;
	}
	pp.programsTried = false;
	pp.programsOk = false;
	pp.customShaderName.Clear();
}

static void PP_LoadCustomProgram( void ) {
	if ( pp.programs[PPP_CUSTOM] ) {
		ppgl.DeleteProgram( pp.programs[PPP_CUSTOM] );
		pp.programs[PPP_CUSTOM] = 0;
	}
	pp.customShaderName = r_postCustomShader.GetString();
	r_postCustomShader.ClearModified();

	if ( pp.customShaderName.Length() == 0 ) {
		return;
	}
	char *buffer = NULL;
	if ( fileSystem->ReadFile( pp.customShaderName.c_str(), (void **)&buffer, NULL ) < 0 || !buffer ) {
		common->Warning( "Post processing: custom shader '%s' not found", pp.customShaderName.c_str() );
		return;
	}
	pp.programs[PPP_CUSTOM] = PP_LinkProgram( buffer, pp.customShaderName.c_str() );
	fileSystem->FreeFile( buffer );
}

static bool PP_EnsurePrograms( void ) {
	if ( pp.programsTried ) {
		if ( pp.programsOk && r_postCustomShader.IsModified() ) {
			PP_LoadCustomProgram();
		}
		return pp.programsOk;
	}
	pp.programsTried = true;
	pp.programsOk = false;

	pp.vertexShader = PP_CompileShader( PP_GL_VERTEX_SHADER, NULL, ppVertexShader, "post vertex shader" );
	if ( !pp.vertexShader ) {
		return false;
	}

	static const struct { int index; const char *src; const char *name; } list[] = {
		{ PPP_BRIGHT, ppFragBright, "bright pass" },
		{ PPP_BLUR, ppFragBlur, "blur" },
		{ PPP_GODMASK, ppFragGodMask, "god ray mask" },
		{ PPP_GODRAYS, ppFragGodRays, "god rays" },
		{ PPP_SSR, ppFragSSR, "screen space reflections" },
		{ PPP_DOF, ppFragDoF, "depth of field" },
		{ PPP_MOTIONBLUR, ppFragMotionBlur, "motion blur" },
		{ PPP_LUMINANCE, ppFragLuminance, "luminance" },
		{ PPP_ADAPT, ppFragAdapt, "adaptation" },
		{ PPP_FINAL, ppFragFinal, "final composite" },
		// Code Modification - idTech6 Effects
		{ PPP_SSAO, ppFragSSAO, "ssao" },
		{ PPP_SSAOBLUR, ppFragSSAOBlur, "ssao blur" },
		{ PPP_SSAOAPPLY, ppFragSSAOApply, "ssao apply" },
		{ PPP_TAA, ppFragTAA, "temporal anti-aliasing" },
		{ PPP_DISTORTIONAPPLY, ppFragDistortionApply, "distortion apply" },
		// End of Code Modification - idTech6 Effects
		{ PPP_SSS, ppFragSSS, "subsurface scattering" },	// Code Modification - Subsurface Scattering
	};

	bool ok = true;
	for ( unsigned int i = 0; i < sizeof( list ) / sizeof( list[0] ); i++ ) {
		pp.programs[list[i].index] = PP_LinkProgram( list[i].src, list[i].name );
		if ( !pp.programs[list[i].index] ) {
			ok = false;
		}
	}
	// Code Modification - SSR Specular Reflectivity
	pp.programs[PPP_SPECMASK] = PP_LinkProgramWithVertexShader( ppSpecMaskVertexShader, ppSpecMaskFragmentShader, "specular mask" );
	if ( !pp.programs[PPP_SPECMASK] ) {
		ok = false;
	}
	// Code Modification - Distortion Maps
	pp.programs[PPP_DISTORTION] = PP_LinkProgramWithVertexShader( ppDistortionVertexShader, ppDistortionFragmentShader, "distortion" );
	if ( !pp.programs[PPP_DISTORTION] ) {
		ok = false;
	}
	// End of Code Modification - Distortion Maps
	// Code Modification - Subsurface Scattering
	pp.programs[PPP_SSSMASK] = PP_LinkProgramWithVertexShader( ppSpecMaskVertexShader, ppSSSMaskFragmentShader, "skin mask" );
	if ( !pp.programs[PPP_SSSMASK] ) {
		ok = false;
	}
	// End of Code Modification - Subsurface Scattering
	// End of Code Modification - SSR Specular Reflectivity

	if ( !ok ) {
		common->Warning( "Post processing disabled: shader compilation failed (see above)" );
		pp.disabledByError = true;
		return false;
	}

	PP_LoadCustomProgram();
	pp.programsOk = true;
	return true;
}

// sets the uniforms every program understands; unknown names return -1 and are ignored by GL
static GLuint PP_UseProgram( int index, int targetW, int targetH ) {
	GLuint prog = pp.programs[index];
	ppgl.UseProgram( prog );

	const float *proj = backEnd.viewDef->projectionMatrix;
	ppgl.Uniform4f( ppgl.GetUniformLocation( prog, "u_proj" ), proj[0], proj[5], proj[8], proj[9] );
	ppgl.Uniform2f( ppgl.GetUniformLocation( prog, "u_depthParams" ), proj[10], proj[14] );
	ppgl.Uniform2f( ppgl.GetUniformLocation( prog, "u_texel" ), 1.0f / targetW, 1.0f / targetH );
	ppgl.Uniform1f( ppgl.GetUniformLocation( prog, "u_time" ), (float)( Sys_MillisecondsPrecise() * 0.001 ) );
	return prog;
}

static void PP_Uniform1i( GLuint prog, const char *name, int v ) { ppgl.Uniform1i( ppgl.GetUniformLocation( prog, name ), v ); }
static void PP_Uniform1f( GLuint prog, const char *name, float v ) { ppgl.Uniform1f( ppgl.GetUniformLocation( prog, name ), v ); }
static void PP_Uniform2f( GLuint prog, const char *name, float a, float b ) { ppgl.Uniform2f( ppgl.GetUniformLocation( prog, name ), a, b ); }
static void PP_Uniform3f( GLuint prog, const char *name, float a, float b, float c ) { ppgl.Uniform3f( ppgl.GetUniformLocation( prog, name ), a, b, c ); }
static void PP_Uniform4f( GLuint prog, const char *name, float a, float b, float c, float d ) { ppgl.Uniform4f( ppgl.GetUniformLocation( prog, name ), a, b, c, d ); }

// binds a texture to a unit and points the named sampler at it
static void PP_Sampler( GLuint prog, const char *name, int unit, GLuint tex ) {
	PP_BindTexture( unit, tex );
	PP_Uniform1i( prog, name, unit );
}

static void PP_DrawQuad( void ) {
	qglBegin( GL_QUADS );
		qglTexCoord2f( 0.0f, 0.0f ); qglVertex2f( -1.0f, -1.0f );
		qglTexCoord2f( 1.0f, 0.0f ); qglVertex2f(  1.0f, -1.0f );
		qglTexCoord2f( 1.0f, 1.0f ); qglVertex2f(  1.0f,  1.0f );
		qglTexCoord2f( 0.0f, 1.0f ); qglVertex2f( -1.0f,  1.0f );
	qglEnd();
}

static void PP_BindTarget( const ppTarget_t *t ) {
	if ( t ) {
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, t->fbo );
		qglViewport( 0, 0, t->width, t->height );
	} else {
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
		qglViewport( 0, 0, pp.width, pp.height );
	}
}

// column major 4x4 helpers (OpenGL layout, like viewDef_t::projectionMatrix)
static void PP_MatMul( const double *a, const double *b, double *out ) {
	for ( int c = 0; c < 4; c++ ) {
		for ( int r = 0; r < 4; r++ ) {
			double s = 0.0;
			for ( int k = 0; k < 4; k++ ) {
				s += a[k * 4 + r] * b[c * 4 + k];
			}
			out[c * 4 + r] = s;
		}
	}
}

static bool PP_MatInverse( const double *m, double *out ) {
	double inv[16];
	inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
	inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
	inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
	inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
	inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
	inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
	inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
	inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
	inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
	inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
	inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
	inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
	inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
	inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
	inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
	inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];

	double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
	if ( det == 0.0 ) {
		return false;
	}
	det = 1.0 / det;
	for ( int i = 0; i < 16; i++ ) {
		out[i] = inv[i] * det;
	}
	return true;
}

static void PP_ToDouble( const float *in, double *out ) {
	for ( int i = 0; i < 16; i++ ) {
		out[i] = in[i];
	}
}

// transforms a world point to clip space with the current view
static void PP_WorldToClip( const viewDef_t *v, const idVec3 &p, float eye[4], float clip[4] ) {
	const float *mv = v->worldSpace.modelViewMatrix;
	const float *pr = v->projectionMatrix;
	for ( int r = 0; r < 4; r++ ) {
		eye[r] = mv[0 * 4 + r] * p.x + mv[1 * 4 + r] * p.y + mv[2 * 4 + r] * p.z + mv[3 * 4 + r];
	}
	for ( int r = 0; r < 4; r++ ) {
		clip[r] = pr[0 * 4 + r] * eye[0] + pr[1 * 4 + r] * eye[1] + pr[2 * 4 + r] * eye[2] + pr[3 * 4 + r] * eye[3];
	}
}

/*
=================================================================================

God ray light selection

=================================================================================
*/

// Doom 3 has no single sun, so the shafts are cast from the visible light that contributes most:
// bright, large and close lights near the screen win. Parallel lights are treated as a sun.
static bool PP_FindGodRayLight( float lightUV[2], float &lightDist, const void *&lightId ) {
	const viewDef_t *v = backEnd.viewDef;
	float bestScore = 0.0f;

	for ( const viewLight_t *vLight = v->viewLights; vLight; vLight = vLight->next ) {
		const idMaterial *shader = vLight->lightShader;
		if ( !shader || shader->IsFogLight() || shader->IsBlendLight() || shader->IsAmbientLight() ) {
			continue;
		}
		if ( shader->GetNumStages() < 1 || !vLight->shaderRegisters || !vLight->lightDef ) {
			continue;
		}
		const shaderStage_t *stage = shader->GetStage( 0 );
		const float *regs = vLight->shaderRegisters;
		if ( regs[stage->conditionRegister] == 0.0f ) {
			continue;
		}
		const float luma = 0.2126f * regs[stage->color.registers[0]] + 0.7152f * regs[stage->color.registers[1]]
			+ 0.0722f * regs[stage->color.registers[2]];
		if ( luma <= 0.05f ) {
			continue;
		}

		float eye[4], clip[4];
		PP_WorldToClip( v, vLight->globalLightOrigin, eye, clip );
		if ( clip[3] <= 1.0f ) {
			continue;	// behind the viewer
		}
		const float u = clip[0] / clip[3] * 0.5f + 0.5f;
		const float t = clip[1] / clip[3] * 0.5f + 0.5f;
		if ( u < -0.25f || u > 1.25f || t < -0.25f || t > 1.25f ) {
			continue;
		}
		// fade out lights that leave the screen
		const float outside = Max( Max( -u, u - 1.0f ), Max( -t, t - 1.0f ) );
		const float onScreen = outside > 0.0f ? 1.0f - outside / 0.25f : 1.0f;

		const bool parallel = vLight->lightDef->parms.parallel;
		const float dist = -eye[2];
		float score;
		if ( parallel ) {
			score = luma * 1.0e6f;
		} else {
			score = luma * vLight->lightDef->parms.lightRadius.Length() / Max( dist, 16.0f );
		}
		score *= onScreen;

		if ( score > bestScore ) {
			bestScore = score;
			lightUV[0] = u;
			lightUV[1] = t;
			lightDist = parallel ? -1.0f : dist;
			lightId = vLight->lightDef;
		}
	}
	return bestScore > 0.0f;
}

// Code Modification - idTech6 Effects

static void RB_PP_Resolve( bool depthToo );

/*
=================================================================================

Temporal anti-aliasing jitter

=================================================================================
*/

static float PP_Halton( int index, int base ) {
	float f = 1.0f;
	float r = 0.0f;
	while ( index > 0 ) {
		f /= base;
		r += f * ( index % base );
		index /= base;
	}
	return r;
}

/*
==================
R_PostProcess_JitterProjection

Shifts the main view's projection by a sub pixel amount that changes every frame (Halton 2,3
sequence, 8 positions). The TAA pass accumulates these samples. Applied in the front end so the
whole view (depth fill, lights, the post chain's depth reconstruction) uses the same matrix.
==================
*/
void R_PostProcess_JitterProjection( viewDef_t *viewDef ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_postProcess.GetBool() || !r_taa.GetBool() || !pp.loaded || !pp.supported || pp.disabledByError ) {
		return;
	}
	// same rule as RB_PP_ViewIsEligible() for the main view: only fullscreen, non subview 3D views
	if ( viewDef->isSubview || viewDef->isEditor || tr.viewportOffset[0] != 0 || tr.viewportOffset[1] != 0 ) {
		return;
	}
	const int w = viewDef->viewport.x2 - viewDef->viewport.x1 + 1;
	const int h = viewDef->viewport.y2 - viewDef->viewport.y1 + 1;
	// Code Modification - Dynamic Resolution: a scaled main view is still the fullscreen view; the
	// jitter is one pixel of the resolution it is rendered at
	const bool fullscreen = w == glConfig.vidWidth && h == glConfig.vidHeight;
	if ( viewDef->viewport.x1 != 0 || viewDef->viewport.y1 != 0 || !( fullscreen || viewDef->dynamicResolution ) ) {
		return;
	}
	// End of Code Modification - Dynamic Resolution
	const int index = ( tr.frameCount & 7 ) + 1;
	const float scale = idMath::ClampFloat( 0.0f, 2.0f, r_taaJitter.GetFloat() );
	// one pixel is 2 / size in normalized device coordinates
	const float jx = ( PP_Halton( index, 2 ) - 0.5f ) * 2.0f / w * scale;
	const float jy = ( PP_Halton( index, 3 ) - 0.5f ) * 2.0f / h * scale;
	viewDef->projectionMatrix[8] += jx;
	viewDef->projectionMatrix[9] += jy;
}

/*
=================================================================================

Distortion maps

=================================================================================
*/

/*
==================
RB_PostProcess_DrawDistortion

The stock heat haze programs (heatHaze, heatHazeWithMask, heatHazeWithMaskAndVertex) read
_currentRender, which is an 8 bit copy: in an HDR scene it clamps everything behind the haze
to 1.0. With r_distortion these stages write their screen offset into the distortion map instead,
and RB_PostProcess_EndView() shifts the HDR scene by it. Other new style stages are untouched.
==================
*/
bool RB_PostProcess_DrawDistortion( const drawSurf_t *surf, int stageIndex ) {
	if ( !pp.fboBound || backEnd.viewDef->isSubview || !r_distortion.GetBool() || !pp.distortion.fbo
		|| !pp.programs[PPP_DISTORTION] ) {
		return false;
	}
	const shaderStage_t *stage = surf->material->GetStage( stageIndex );
	const newShaderStage_t *newStage = stage->newStage;
	if ( !newStage || newStage->numFragmentProgramImages < 2 || !newStage->fragmentProgramImages[1] ) {
		return false;
	}
	const char *name = R_ARBProgramName( GL_FRAGMENT_PROGRAM_ARB, newStage->fragmentProgram );
	if ( !name || !idStr::FindText( name, "heathaze", false ) ) {
		return false;
	}
	const bool useMask = idStr::FindText( name, "mask", false ) >= 0 && newStage->numFragmentProgramImages > 2
		&& newStage->fragmentProgramImages[2];
	const bool useVertexColor = idStr::FindText( name, "vertex", false ) >= 0;

	const float *regs = surf->shaderRegisters;
	float scroll[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float magnitude[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	if ( newStage->numVertexParms > 0 ) {
		for ( int i = 0; i < 4; i++ ) {
			scroll[i] = regs[newStage->vertexParms[0][i]];
		}
	}
	if ( newStage->numVertexParms > 1 ) {
		for ( int i = 0; i < 4; i++ ) {
			magnitude[i] = regs[newStage->vertexParms[1][i]];
		}
	}

	// first distortion surface of this view: clear the map (and resolve the depth it tests against)
	if ( pp.distortionFrame != backEnd.frameCount ) {
		RB_PP_Resolve( true );
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.distortion.fbo );
		const GLboolean scissor = qglIsEnabled( GL_SCISSOR_TEST );
		qglDisable( GL_SCISSOR_TEST );
		qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		qglClear( GL_COLOR_BUFFER_BIT );
		if ( scissor ) {
			qglEnable( GL_SCISSOR_TEST );
		}
		pp.distortionFrame = backEnd.frameCount;
	} else {
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.distortion.fbo );
	}

	// additive, depth tested without writes, so overlapping hazes add up and walls hide them
	GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_LESS );

	const GLuint prog = pp.programs[PPP_DISTORTION];
	ppgl.UseProgram( prog );
	PP_Uniform4f( prog, "u_scroll", scroll[0], scroll[1], scroll[2], scroll[3] );
	PP_Uniform4f( prog, "u_magnitude", magnitude[0], magnitude[1], magnitude[2], magnitude[3] );
	PP_Uniform1f( prog, "u_scale", Max( r_distortionScale.GetFloat(), 0.0f ) );
	PP_Uniform1f( prog, "u_useMask", useMask ? 1.0f : 0.0f );
	PP_Uniform1f( prog, "u_useVertexColor", useVertexColor ? 1.0f : 0.0f );

	GL_SelectTexture( 1 );
	newStage->fragmentProgramImages[1]->Bind();
	PP_Uniform1i( prog, "u_bump", 1 );
	if ( useMask ) {
		GL_SelectTexture( 2 );
		newStage->fragmentProgramImages[2]->Bind();
	}
	PP_Uniform1i( prog, "u_mask", 2 );
	GL_SelectTexture( 0 );

	const idDrawVert *ac = (const idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
	qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), (const void *)&ac->color );
	qglEnableClientState( GL_COLOR_ARRAY );

	RB_DrawElementsWithCounters( surf->geo );

	qglDisableClientState( GL_COLOR_ARRAY );
	ppgl.UseProgram( 0 );
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );

	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
	return true;
}

/*
=================================================================================

Static cubemap reflection probes

=================================================================================
*/

static idStr PP_ProbeMapName( const idRenderWorldLocal *world ) {
	idStr name = world ? world->mapName : idStr( "" );
	name.StripPath();
	name.StripFileExtension();
	return name;
}

static idStr PP_ProbeBaseName( const idStr &mapName, int area ) {
	return va( "env/probes/%s/area%d", mapName.c_str(), area );
}

// a point inside the area, as close to the center of its bounds as possible: the center of an
// L shaped room can be in the void or in another area
static bool PP_ProbeOrigin( idRenderWorldLocal *world, int area, idVec3 &origin ) {
	idRenderModel *model = renderModelManager->CheckModel( va( "_area%d", area ) );
	if ( !model ) {
		return false;
	}
	const idBounds b = model->Bounds();
	if ( b.IsCleared() ) {
		return false;
	}
	const idVec3 center = b.GetCenter();
	float best = idMath::INFINITY;
	bool found = false;
	for ( int x = 0; x < 5; x++ ) {
		for ( int y = 0; y < 5; y++ ) {
			for ( int z = 0; z < 5; z++ ) {
				const idVec3 frac( ( x + 0.5f ) / 5.0f, ( y + 0.5f ) / 5.0f, ( z + 0.5f ) / 5.0f );
				const idVec3 p( b[0].x + ( b[1].x - b[0].x ) * frac.x, b[0].y + ( b[1].y - b[0].y ) * frac.y,
					b[0].z + ( b[1].z - b[0].z ) * frac.z );
				if ( world->PointInArea( p ) != area ) {
					continue;
				}
				const float d = ( p - center ).LengthSqr();
				if ( d < best ) {
					best = d;
					origin = p;
					found = true;
				}
			}
		}
	}
	return found;
}

/*
==================
R_PostProcess_BakeEnvProbes_f

Renders six 90 degree views (the same layout as envshot) from one point per area. The shots use
the normal renderer path (they are smaller than the window), so they hold the LDR image.
==================
*/
extern int g_screenshotFormat;

static void R_PostProcess_BakeEnvProbes_f( const idCmdArgs &args ) {
	if ( !tr.primaryView || !tr.primaryWorld ) {
		common->Printf( "bakeEnvProbes: load a map first\n" );
		return;
	}
	int size = args.Argc() > 1 ? atoi( args.Argv( 1 ) ) : 128;
	size = idMath::ClampInt( 16, Min( glConfig.vidWidth, glConfig.vidHeight ), size );

	static const char *sides[6] = { "_px.tga", "_nx.tga", "_py.tga", "_ny.tga", "_pz.tga", "_nz.tga" };
	idMat3 axis[6];
	memset( axis, 0, sizeof( axis ) );
	axis[0][0][0] = 1; axis[0][1][2] = 1; axis[0][2][1] = 1;
	axis[1][0][0] = -1; axis[1][1][2] = -1; axis[1][2][1] = 1;
	axis[2][0][1] = 1; axis[2][1][0] = -1; axis[2][2][2] = -1;
	axis[3][0][1] = -1; axis[3][1][0] = -1; axis[3][2][2] = 1;
	axis[4][0][2] = 1; axis[4][1][0] = -1; axis[4][2][1] = 1;
	axis[5][0][2] = -1; axis[5][1][0] = 1; axis[5][2][1] = 1;

	idRenderWorldLocal *world = tr.primaryWorld;
	const idStr mapName = PP_ProbeMapName( world );
	const renderView_t primary = tr.primaryRenderView;
	int baked = 0;
	for ( int area = 0; area < world->NumAreas(); area++ ) {
		idVec3 origin( 0.0f, 0.0f, 0.0f );
		if ( !PP_ProbeOrigin( world, area, origin ) ) {
			continue;
		}
		for ( int i = 0; i < 6; i++ ) {
			renderView_t ref = primary;
			ref.x = ref.y = 0;
			ref.fov_x = ref.fov_y = 90;
			ref.width = glConfig.vidWidth;
			ref.height = glConfig.vidHeight;
			ref.vieworg = origin;
			ref.viewaxis = axis[i];
			ref.viewID = 0;	// hides the first person weapon (it is only drawn in the player's view)
			g_screenshotFormat = 0;
			tr.TakeScreenshot( size, size, va( "%s%s", PP_ProbeBaseName( mapName, area ).c_str(), sides[i] ), 1, &ref );
		}
		baked++;
	}
	common->Printf( "bakeEnvProbes: wrote %d probes (%dx%d) to env/probes/%s/\n", baked, size, size, mapName.c_str() );

	// drop the cache, so the new files are loaded
	pp.probeMap.Clear();
	pp.probeImages.Clear();
	pp.probeChecked.Clear();
	for ( int area = 0; area < world->NumAreas(); area++ ) {
		idImage *image = globalImages->GetImage( PP_ProbeBaseName( mapName, area ) );
		if ( image ) {
			image->Reload( false, true );
		}
	}
}

// the probe of the area the camera is in, NULL if none was baked
static idImage *RB_PP_FindProbe( const viewDef_t *v ) {
	if ( !v->renderWorld || v->areaNum < 0 ) {
		return NULL;
	}
	const idStr mapName = PP_ProbeMapName( v->renderWorld );
	if ( mapName != pp.probeMap ) {
		pp.probeMap = mapName;
		pp.probeImages.Clear();
		pp.probeChecked.Clear();
	}
	const int numAreas = v->renderWorld->NumAreas();
	if ( pp.probeImages.Num() != numAreas ) {
		pp.probeImages.SetNum( numAreas );
		pp.probeChecked.SetNum( numAreas );
		for ( int i = 0; i < numAreas; i++ ) {
			pp.probeImages[i] = NULL;
			pp.probeChecked[i] = false;
		}
	}
	const int area = v->areaNum;
	if ( area >= numAreas ) {
		return NULL;
	}
	if ( !pp.probeChecked[area] ) {
		pp.probeChecked[area] = true;
		const idStr base = PP_ProbeBaseName( mapName, area );
		if ( fileSystem->ReadFile( va( "%s_px.tga", base.c_str() ), NULL, NULL ) > 0 ) {
			idImage *image = globalImages->ImageFromFile( base, TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY, CF_NATIVE );
			if ( image && !image->defaulted ) {
				pp.probeImages[area] = image;
			}
		}
	}
	return pp.probeImages[area];
}
// End of Code Modification - idTech6 Effects

// Code Modification - Dynamic Resolution
/*
=================================================================================

Dynamic resolution

The controller is idResolutionScale from Doom 3 BFG (GPLv3, id Software): one linear "resolution"
value between r_dynamicResolutionMin and 1 drops in big steps when a frame is over budget and rises
in small steps after several fast frames, so it settles instead of ping-ponging. BFG fed it the
GPU time of the frame from a timer query; here two GL_TIMESTAMP queries bracket the backend frame
(RB_SetBuffer .. RB_SwapBuffers). The results are read a few frames later without waiting, so the
measurement never stalls the pipeline.

Applying the scale is different from BFG, which had no post-processing framebuffer: the front end
shrinks the viewport of the fullscreen main view (R_PostProcess_ScaleViewport), so everything that
works relative to the viewport (scissors, light rectangles, _currentRender / _currentDepth copies,
clustered tiles, decals) stays consistent, exactly like the old r_screenFraction path. The view is
drawn into the lower left corner of the post-processing target and RB_PostProcess_EndView()
stretches it to the window size before the post chain, so the effects, the 2D GUIs and the HUD run
at full resolution.

=================================================================================
*/

static const int PP_DYNRES_FRAMES = 4;	// queries in flight; results are usually ready 1-2 frames later

static struct ppDynRes_t {
	ppGenQueries_t				GenQueries;
	ppDeleteQueries_t			DeleteQueries;
	ppQueryCounter_t			QueryCounter;
	ppGetQueryObjectiv_t		GetQueryObjectiv;
	ppGetQueryObjectui64v_t		GetQueryObjectui64v;
	bool		timerSupported;
	bool		queriesCreated;
	GLuint		queries[PP_DYNRES_FRAMES][2];	// frame start, frame end timestamps
	bool		pending[PP_DYNRES_FRAMES];
	int			writeIndex;
	bool		frameOpen;
	double		lastFrameBegin;					// Sys_MillisecondsPrecise() of the last measured frame
	float		resolution;						// BFG currentResolution: r_dynamicResolutionMin .. 1
	int			framesBelowRaise;
	bool		warned;
} dynRes;

static void PP_DynRes_Init( void ) {
	memset( &dynRes, 0, sizeof( dynRes ) );
	dynRes.resolution = 1.0f;
	if ( !pp.supported ) {
		return;
	}
	// glQueryCounter only exists with ARB_timer_query (core 3.3); EXT_timer_query has no timestamps
	if ( glConfig.glVersion >= 3.3f || R_CheckExtension( "GL_ARB_timer_query" ) ) {
		dynRes.GenQueries = (ppGenQueries_t)PP_GetProc( "glGenQueries", "glGenQueriesARB" );
		dynRes.DeleteQueries = (ppDeleteQueries_t)PP_GetProc( "glDeleteQueries", "glDeleteQueriesARB" );
		dynRes.QueryCounter = (ppQueryCounter_t)PP_GetProc( "glQueryCounter", NULL );
		dynRes.GetQueryObjectiv = (ppGetQueryObjectiv_t)PP_GetProc( "glGetQueryObjectiv", "glGetQueryObjectivARB" );
		dynRes.GetQueryObjectui64v = (ppGetQueryObjectui64v_t)PP_GetProc( "glGetQueryObjectui64v", "glGetQueryObjectui64vEXT" );
	}
	dynRes.timerSupported = dynRes.GenQueries && dynRes.DeleteQueries && dynRes.QueryCounter
		&& dynRes.GetQueryObjectiv && dynRes.GetQueryObjectui64v;
}

static void PP_DynRes_Shutdown( void ) {
	if ( dynRes.queriesCreated ) {
		dynRes.DeleteQueries( PP_DYNRES_FRAMES * 2, &dynRes.queries[0][0] );
	}
	dynRes.queriesCreated = false;
	dynRes.timerSupported = false;
}

static bool PP_DynRes_Active( void ) {
	return r_dynamicResolution.GetInteger() > 0 && r_postProcess.GetBool()
		&& pp.loaded && pp.supported && !pp.disabledByError;
}

// idResolutionScale::SetCurrentGPUFrameTime() with the thresholds derived from the target frame rate
static void PP_DynRes_Update( float milliseconds ) {
	const float budget = 1000.0f / (float)Max( r_dynamicResolutionTargetFPS.GetInteger(), 1 );
	const float dropMilliseconds = budget * 0.9f;		// BFG: 15 ms at 60 fps
	const float raiseMilliseconds = budget * 0.78f;		// BFG: 13 ms at 60 fps
	const float minimum = idMath::ClampFloat( 0.25f, 1.0f, r_dynamicResolutionMin.GetFloat() );
	const float old = dynRes.resolution;

	if ( milliseconds > dropMilliseconds ) {
		// over budget: drop right away (the thresholds are conservative, so this need not mean
		// that a vertical blank was missed)
		dynRes.resolution -= r_dynamicResolutionDropFraction.GetFloat();
		dynRes.framesBelowRaise = 0;
	} else if ( milliseconds < raiseMilliseconds ) {
		// time to spare: raise slowly, and only if it stays that way for a few frames
		if ( ++dynRes.framesBelowRaise >= r_dynamicResolutionRaiseFrames.GetInteger() ) {
			dynRes.framesBelowRaise = 0;
			dynRes.resolution += r_dynamicResolutionRaiseFraction.GetFloat();
		}
	} else {
		dynRes.framesBelowRaise = 0;
	}
	dynRes.resolution = idMath::ClampFloat( minimum, 1.0f, dynRes.resolution );

	const int debug = r_dynamicResolutionDebug.GetInteger();
	if ( debug > 1 || ( debug == 1 && dynRes.resolution != old ) ) {
		common->Printf( "GPU msec: %5.2f (budget %5.2f) resolution scale: %4.2f\n", milliseconds, budget, dynRes.resolution );
	}
}

// idResolutionScale::GetCurrentResolutionScale()
static void PP_DynRes_GetScale( float &x, float &y ) {
	x = y = 1.0f;
	const float force = r_dynamicResolutionForce.GetFloat();
	const float minimum = idMath::ClampFloat( 0.25f, 1.0f, r_dynamicResolutionMin.GetFloat() );
	const float r = force > 0.0f ? idMath::ClampFloat( 0.25f, 1.0f, force ) : dynRes.resolution;
	switch ( r_dynamicResolution.GetInteger() ) {
		case 1:
			// both axes together: the 3D view keeps the window's aspect ratio
			x = y = r;
			break;
		case 2:
			x = r;
			break;
		case 3: {
			// first scale horizontally from 1 to the minimum, then vertically
			const float middle = ( minimum + 1.0f ) * 0.5f;
			if ( r >= middle ) {
				x = minimum + ( r - middle ) * 2.0f;
			} else {
				x = minimum;
				y = minimum + ( r - minimum ) * 2.0f;
			}
			break;
		}
		default:
			break;
	}
	x = idMath::ClampFloat( 0.25f, 1.0f, x );
	y = idMath::ClampFloat( 0.25f, 1.0f, y );
}

/*
==================
RB_PostProcess_FrameBegin

Back end, start of a frame (RB_SetBuffer): collects the GPU times of earlier frames and starts
the measurement of this one.
==================
*/
void RB_PostProcess_FrameBegin( void ) {
	if ( !PP_DynRes_Active() ) {
		// start from full resolution when it is switched on again
		dynRes.resolution = 1.0f;
		dynRes.framesBelowRaise = 0;
		dynRes.frameOpen = false;
		return;
	}
	if ( !dynRes.timerSupported ) {
		if ( !dynRes.warned ) {
			common->Warning( "r_dynamicResolution: this OpenGL driver has no timer queries (GL_ARB_timer_query), only r_dynamicResolutionForce works" );
			dynRes.warned = true;
		}
		return;
	}
	if ( !dynRes.queriesCreated ) {
		dynRes.GenQueries( PP_DYNRES_FRAMES * 2, &dynRes.queries[0][0] );
		dynRes.queriesCreated = true;
		memset( dynRes.pending, 0, sizeof( dynRes.pending ) );
		dynRes.writeIndex = 0;
	}

	// A long gap (level load, menu, pause, alt-tab) makes the frames around it unrepresentative:
	// throw their results away instead of letting them drop the resolution.
	const double now = Sys_MillisecondsPrecise();
	const bool gap = dynRes.lastFrameBegin > 0.0 && now - dynRes.lastFrameBegin > 250.0;
	dynRes.lastFrameBegin = now;

	// read finished measurements, oldest first, without waiting for the GPU
	for ( int n = 1; n <= PP_DYNRES_FRAMES; n++ ) {
		const int i = ( dynRes.writeIndex + n ) % PP_DYNRES_FRAMES;
		if ( !dynRes.pending[i] ) {
			continue;
		}
		GLint available = 0;
		dynRes.GetQueryObjectiv( dynRes.queries[i][1], PP_GL_QUERY_RESULT_AVAILABLE, &available );
		if ( !available ) {
			if ( !gap ) {
				break;	// the later ones can't be ready either
			}
			continue;
		}
		dynRes.pending[i] = false;
		ppGLuint64 start = 0, end = 0;
		dynRes.GetQueryObjectui64v( dynRes.queries[i][0], PP_GL_QUERY_RESULT, &start );
		dynRes.GetQueryObjectui64v( dynRes.queries[i][1], PP_GL_QUERY_RESULT, &end );
		if ( !gap && end > start ) {
			PP_DynRes_Update( (float)( (double)( end - start ) * 1.0e-6 ) );
		}
	}

	// skip measuring this frame if the slot is still in flight (very slow GPU)
	if ( dynRes.pending[ dynRes.writeIndex ] ) {
		dynRes.frameOpen = false;
		return;
	}
	dynRes.QueryCounter( dynRes.queries[ dynRes.writeIndex ][0], PP_GL_TIMESTAMP );
	dynRes.frameOpen = true;
}

/*
==================
RB_PostProcess_FrameEnd

Back end, right before the buffers are swapped.
==================
*/
void RB_PostProcess_FrameEnd( void ) {
	if ( !dynRes.frameOpen ) {
		return;
	}
	dynRes.frameOpen = false;
	if ( !PP_DynRes_Active() ) {
		return;
	}
	dynRes.QueryCounter( dynRes.queries[ dynRes.writeIndex ][1], PP_GL_TIMESTAMP );
	dynRes.pending[ dynRes.writeIndex ] = true;
	dynRes.writeIndex = ( dynRes.writeIndex + 1 ) % PP_DYNRES_FRAMES;
}

/*
==================
R_PostProcess_ScaleViewport

Front end, idRenderWorldLocal::RenderScene(): shrinks the viewport of the fullscreen main view.
Only views that RB_PP_ViewIsEligible() would send through the post-processing target are scaled,
anything else (cropped views, GUI model views, screenshots, the editors) keeps its size.
==================
*/
void R_PostProcess_ScaleViewport( viewDef_t *parms ) {
	parms->dynamicResolution = false;
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !PP_DynRes_Active() ) {
		return;
	}
	if ( tr.takingScreenshot || parms->isEditor || tr.viewportOffset[0] != 0 || tr.viewportOffset[1] != 0 ) {
		return;
	}
	const int w = glConfig.vidWidth;
	const int h = glConfig.vidHeight;
	if ( w <= 0 || h <= 0 || parms->viewport.x1 != 0 || parms->viewport.y1 != 0
		|| parms->viewport.x2 != w - 1 || parms->viewport.y2 != h - 1 ) {
		return;
	}
	if ( !dynRes.timerSupported && r_dynamicResolutionForce.GetFloat() <= 0.0f ) {
		return;
	}

	float x, y;
	PP_DynRes_GetScale( x, y );
	const int sw = idMath::ClampInt( 1, w, idMath::Ftoi( w * x + 0.5f ) );
	const int sh = idMath::ClampInt( 1, h, idMath::Ftoi( h * y + 0.5f ) );
	if ( sw == w && sh == h ) {
		return;
	}
	parms->viewport.x2 = sw - 1;
	parms->viewport.y2 = sh - 1;
	parms->dynamicResolution = true;
}

/*
==================
RB_PP_UpscaleView

RB_PostProcess_EndView(): stretches the lower left corner the scaled view was drawn into (and the
specular mask and distortion map drawn with it) to the full size inputs of the post chain.
Returns false when the view isn't scaled and the original targets are used.
==================
*/
static bool RB_PP_UpscaleView( const viewDef_t *v, GLuint &sceneColor, GLuint &sceneDepth, GLuint &specMaskTex, GLuint &distortionTex, GLuint &sssMaskTex ) {
	if ( !v->dynamicResolution || !pp.upFBO ) {
		return false;
	}
	const int sw = v->viewport.x2 + 1;
	const int sh = v->viewport.y2 + 1;
	if ( sw >= pp.width && sh >= pp.height ) {
		return false;
	}

	ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.resolveFBO );
	ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.upFBO );
	ppgl.BlitFramebuffer( 0, 0, sw, sh, 0, 0, pp.width, pp.height, GL_COLOR_BUFFER_BIT, GL_LINEAR );
	// depth and stencil can only be copied with nearest filtering
	ppgl.BlitFramebuffer( 0, 0, sw, sh, 0, 0, pp.width, pp.height, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST );
	sceneColor = pp.upColor;
	sceneDepth = pp.upDepth;

	if ( pp.specMaskFrame == backEnd.frameCount && pp.specMask.fbo && pp.upSpecMask.fbo ) {
		ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.specMask.fbo );
		ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.upSpecMask.fbo );
		ppgl.BlitFramebuffer( 0, 0, sw, sh, 0, 0, pp.width, pp.height, GL_COLOR_BUFFER_BIT, GL_LINEAR );
		specMaskTex = pp.upSpecMask.tex;
	}
	// the offsets are in texture coordinates, so they stay valid when stretched
	if ( pp.distortionFrame == backEnd.frameCount && pp.distortion.fbo && pp.upDistortion.fbo ) {
		ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.distortion.fbo );
		ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.upDistortion.fbo );
		ppgl.BlitFramebuffer( 0, 0, sw, sh, 0, 0, pp.width, pp.height, GL_COLOR_BUFFER_BIT, GL_LINEAR );
		distortionTex = pp.upDistortion.tex;
	}
	// Code Modification - Subsurface Scattering: nearest, so the stretched mask keeps hard skin edges
	if ( pp.sssMaskFrame == backEnd.frameCount && pp.sssMask.fbo && pp.upSssMask.fbo ) {
		ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.sssMask.fbo );
		ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.upSssMask.fbo );
		ppgl.BlitFramebuffer( 0, 0, sw, sh, 0, 0, pp.width, pp.height, GL_COLOR_BUFFER_BIT, GL_NEAREST );
		sssMaskTex = pp.upSssMask.tex;
	}
	// End of Code Modification - Subsurface Scattering
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
	return true;
}
// End of Code Modification - Dynamic Resolution

/*
=================================================================================

Public interface

=================================================================================
*/

/*
==================
R_PostProcess_Init
==================
*/
void R_PostProcess_Init( void ) {
	memset( &pp.ping, 0, sizeof( pp.ping ) );
	pp.loaded = false;
	pp.supported = false;
	pp.hdrSupported = false;
	pp.programsTried = false;
	pp.programsOk = false;
	pp.disabledByError = false;
	pp.allocated = false;
	pp.fboBound = false;
	pp.copyRebind = false;
	pp.havePrevView = false;
	pp.adaptValid = false;
	pp.godLight = NULL;
	pp.godFade = 0.0f;
	pp.sceneFBO = pp.resolveFBO = pp.msColorRB = pp.msDepthRB = pp.sceneColor = pp.sceneDepth = 0;
	memset( pp.programs, 0, sizeof( pp.programs ) );
	pp.vertexShader = 0;
	pp.specMaskFrame = -1;	// Code Modification - SSR Specular Reflectivity
	// Code Modification - idTech6 Effects
	memset( pp.ssao, 0, sizeof( pp.ssao ) );
	memset( pp.taa, 0, sizeof( pp.taa ) );
	memset( pp.blurPyramid, 0, sizeof( pp.blurPyramid ) );
	memset( &pp.distortion, 0, sizeof( pp.distortion ) );
	pp.taaIndex = 0;
	pp.taaValid = false;
	pp.distortionFrame = -1;
	pp.probeMap.Clear();
	pp.probeImages.Clear();
	pp.probeChecked.Clear();
	pp.lumDebugTime = 0.0;
	// End of Code Modification - idTech6 Effects
	// Code Modification - Dynamic Resolution
	pp.upFBO = pp.upColor = pp.upDepth = 0;
	memset( &pp.upSpecMask, 0, sizeof( pp.upSpecMask ) );
	memset( &pp.upDistortion, 0, sizeof( pp.upDistortion ) );
	// End of Code Modification - Dynamic Resolution
	// Code Modification - Subsurface Scattering
	memset( &pp.sssMask, 0, sizeof( pp.sssMask ) );
	memset( &pp.upSssMask, 0, sizeof( pp.upSssMask ) );
	pp.sssMaskFrame = -1;
	pp.sssKernelSamples = 0;
	// End of Code Modification - Subsurface Scattering

	PP_LoadEntryPoints();
	PP_DynRes_Init();	// Code Modification - Dynamic Resolution

	GLint value = 0;
	qglGetIntegerv( PP_GL_SAMPLES, &value );
	pp.defaultSamples = value;
	value = 0;
	if ( pp.supported ) {
		qglGetIntegerv( PP_GL_MAX_SAMPLES, &value );
	}
	pp.maxSamples = value;

	pp.lastUnclamped = R_PostProcess_WantsUnclampedShaders();
	r_postCustomShader.ClearModified();
}

/*
==================
R_PostProcess_Shutdown
==================
*/
void R_PostProcess_Shutdown( void ) {
	if ( !pp.loaded ) {
		return;
	}
	if ( pp.supported ) {
		PP_FreeTargets();
		PP_FreePrograms();
	}
	PP_DynRes_Shutdown();	// Code Modification - Dynamic Resolution
	pp.loaded = false;
	pp.supported = false;
}

/*
==================
R_PostProcess_Reload_f
==================
*/
static void R_PostProcess_Reload_f( const idCmdArgs &args ) {
	if ( !pp.loaded || !pp.supported ) {
		common->Printf( "Post processing is not supported by this OpenGL driver\n" );
		return;
	}
	PP_FreeTargets();
	PP_FreePrograms();
	pp.disabledByError = false;
	// Code Modification - Reflection Probes: pick up newly baked probes
	pp.probeMap.Clear();
	pp.probeImages.Clear();
	pp.probeChecked.Clear();
	// End of Code Modification - Reflection Probes
	common->Printf( "Post processing shaders and targets will be rebuilt on the next frame\n" );
}

/*
==================
R_PostProcess_CheckCvars
==================
*/
void R_PostProcess_CheckCvars( void ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer
	static bool commandAdded = false;
	if ( !commandAdded ) {
		cmdSystem->AddCommand( "reloadPostProcess", R_PostProcess_Reload_f, CMD_FL_RENDERER, "recompiles the post-processing shaders (including r_postCustomShader) and recreates its render targets" );
		cmdSystem->AddCommand( "bakeEnvProbes", R_PostProcess_BakeEnvProbes_f, CMD_FL_RENDERER, "renders a static reflection cubemap at the center of every area of the current map into env/probes/<map>/ (used by r_envProbes)" );	// Code Modification - Reflection Probes
		commandAdded = true;
	}

	// the scene ARB programs must be rebuilt without clamping when HDR is switched on or off
	const bool unclamped = R_PostProcess_WantsUnclampedShaders();
	if ( unclamped != pp.lastUnclamped ) {
		pp.lastUnclamped = unclamped;
		R_ReloadARBPrograms_f( idCmdArgs() );
	}

	if ( r_postProcess.IsModified() || r_hdr.IsModified() || r_multiSamples.IsModified() ) {
		r_postProcess.ClearModified();
		r_hdr.ClearModified();
		// a configuration change is a good moment to retry after an earlier failure
		pp.disabledByError = false;
	}
}

/*
==================
R_PostProcess_WantsUnclampedShaders
==================
*/
bool R_PostProcess_WantsUnclampedShaders( void ) {
	return pp.loaded && pp.hdrSupported && r_postProcess.GetBool() && r_hdr.GetBool();
}

/*
==================
R_PostProcess_GetShaderGammaBrightness
==================
*/
void R_PostProcess_GetShaderGammaBrightness( float parm[4] ) {
	if ( pp.fboBound ) {
		// linear output, the final post pass applies brightness and gamma
		parm[0] = parm[1] = parm[2] = parm[3] = 1.0f;
		return;
	}
	parm[0] = parm[1] = parm[2] = r_brightness.GetFloat();
	parm[3] = 1.0f / r_gamma.GetFloat();
}

/*
==================
RB_PostProcess_BindDefaultFramebuffer
==================
*/
void RB_PostProcess_BindDefaultFramebuffer( void ) {
	if ( !pp.fboBound ) {
		return;
	}
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
	pp.fboBound = false;
	pp.copyRebind = false;
	// the scene shaders read program.env[21] again for this target
	if ( r_gammaInShader.GetBool() && glConfig.ARBFragmentProgramAvailable ) {
		float parm[4];
		R_PostProcess_GetShaderGammaBrightness( parm );
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_GAMMA_BRIGHTNESS, parm );
	}
}

/*
==================
RB_PP_ViewIsEligible

Only views that are drawn into a region of the window that the post chain can handle use the FBO:
the fullscreen main view, and subviews (mirrors, remote cameras) whose result is copied into a
texture that the main view samples, so they get the same linear color space as the main view.
Cropped views (d3xp fullscreen effects, r_screenFraction), tiled screenshots, 2D and editor
views keep the original path.
==================
*/
static bool RB_PP_ViewIsEligible( const viewDef_t *v ) {
	if ( !r_postProcess.GetBool() || !pp.loaded || !pp.supported || pp.disabledByError ) {
		return false;
	}
	if ( !v->viewEntitys || v->isEditor ) {
		return false;
	}
	if ( tr.viewportOffset[0] != 0 || tr.viewportOffset[1] != 0 ) {
		return false;
	}
	if ( glConfig.vidWidth <= 0 || glConfig.vidHeight <= 0 ) {
		return false;
	}
	if ( v->isSubview ) {
		return v->viewport.x1 >= 0 && v->viewport.y1 >= 0
			&& v->viewport.x2 < glConfig.vidWidth && v->viewport.y2 < glConfig.vidHeight;
	}
	// Code Modification - Dynamic Resolution: the front end shrank this fullscreen view, it is drawn
	// into the lower left corner and RB_PostProcess_EndView() scales it back up
	if ( v->dynamicResolution ) {
		return v->viewport.x1 == 0 && v->viewport.y1 == 0
			&& v->viewport.x2 < glConfig.vidWidth && v->viewport.y2 < glConfig.vidHeight;
	}
	// End of Code Modification - Dynamic Resolution
	return v->viewport.x1 == 0 && v->viewport.y1 == 0
		&& v->viewport.x2 == glConfig.vidWidth - 1 && v->viewport.y2 == glConfig.vidHeight - 1;
}

/*
==================
RB_PostProcess_BeginView
==================
*/
void RB_PostProcess_BeginView( void ) {
	if ( !RB_PP_ViewIsEligible( backEnd.viewDef ) ) {
		RB_PostProcess_BindDefaultFramebuffer();
		return;
	}
	if ( !PP_EnsurePrograms() || !PP_EnsureTargets() ) {
		RB_PostProcess_BindDefaultFramebuffer();
		return;
	}

	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
	pp.fboBound = true;
	pp.copyRebind = false;

	// the ARB interaction path sets env[21] per interaction, but the shader passes rely on
	// RB_SetProgramEnvironment(), so make sure the linear values are in place right away
	if ( r_gammaInShader.GetBool() && glConfig.ARBFragmentProgramAvailable ) {
		float parm[4];
		R_PostProcess_GetShaderGammaBrightness( parm );
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_GAMMA_BRIGHTNESS, parm );
	}
}

/*
==================
RB_PostProcess_CurrentTargetIsMultisampled
==================
*/
bool RB_PostProcess_CurrentTargetIsMultisampled( void ) {
	if ( pp.fboBound ) {
		return pp.samples > 1;
	}
	return pp.defaultSamples > 1;
}

/*
==================
RB_PP_Resolve

copies the multisampled scene into the single sampled textures
==================
*/
static void RB_PP_Resolve( bool depthToo ) {
	if ( pp.samples <= 1 ) {
		return;
	}
	ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.sceneFBO );
	ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.resolveFBO );
	ppgl.BlitFramebuffer( 0, 0, pp.width, pp.height, 0, 0, pp.width, pp.height, GL_COLOR_BUFFER_BIT, GL_NEAREST );
	if ( depthToo ) {
		ppgl.BlitFramebuffer( 0, 0, pp.width, pp.height, 0, 0, pp.width, pp.height, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST );
	}
}

/*
==================
RB_PostProcess_BeginFramebufferCopy
==================
*/
unsigned int RB_PostProcess_BeginFramebufferCopy( void ) {
	if ( !pp.fboBound ) {
		return GL_BACK;
	}
	if ( pp.samples > 1 ) {
		// glCopyTexImage2D can't read from a multisampled framebuffer
		RB_PP_Resolve( true );
		ppgl.BindFramebuffer( PP_GL_DRAW_FRAMEBUFFER, pp.sceneFBO );
		ppgl.BindFramebuffer( PP_GL_READ_FRAMEBUFFER, pp.resolveFBO );
		pp.copyRebind = true;
	}
	return PP_GL_COLOR_ATTACHMENT0;
}

/*
==================
RB_PostProcess_EndFramebufferCopy
==================
*/
void RB_PostProcess_EndFramebufferCopy( void ) {
	if ( pp.copyRebind ) {
		ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
		pp.copyRebind = false;
	}
}

// Code Modification - SSR Specular Reflectivity: specular mask pass.

/*
==================
RB_PP_ClearSpecularMask
==================
*/
static void RB_PP_ClearSpecularMask( void ) {
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.specMask.fbo );
	const GLboolean scissor = qglIsEnabled( GL_SCISSOR_TEST );
	qglDisable( GL_SCISSOR_TEST );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	if ( scissor ) {
		qglEnable( GL_SCISSOR_TEST );
	}
}

// Code Modification - PBR Materials
/*
==================
RB_PP_DrawPBRMask

F0 and roughness of a pbrMap / pbrParms material, see ppSpecMaskFragmentShader
==================
*/
static void RB_PP_DrawPBRMask( const drawSurf_t *surf, const shaderStage_t *diffuseStage, const shaderStage_t *alphaStage ) {
	const idMaterial *shader = surf->material;
	const srfTriangles_t *tri = surf->geo;
	const float *regs = surf->shaderRegisters;
	const GLuint prog = pp.programs[PPP_SPECMASK];

	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), reinterpret_cast<void *>( &ac->st ) );

	if ( alphaStage ) {
		float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
		if ( alphaStage->texture.hasMatrix ) {
			RB_GetShaderTextureMatrix( regs, &alphaStage->texture, m );
		}
		GL_SelectTexture( 1 );
		alphaStage->texture.image->Bind();
		PP_Uniform4f( prog, "u_alphaS", m[0], m[4], 0.0f, m[12] );
		PP_Uniform4f( prog, "u_alphaT", m[1], m[5], 0.0f, m[13] );
		PP_Uniform1f( prog, "u_useAlphaTest", 1.0f );
		PP_Uniform1f( prog, "u_alphaScale", regs[alphaStage->color.registers[3]] );
		PP_Uniform1f( prog, "u_alphaRef", regs[alphaStage->alphaTestRegister] );
	} else {
		PP_Uniform1f( prog, "u_useAlphaTest", 0.0f );
	}

	float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
	if ( diffuseStage->texture.hasMatrix ) {
		RB_GetShaderTextureMatrix( regs, &diffuseStage->texture, m );
	}
	GL_SelectTexture( 2 );
	diffuseStage->texture.image->Bind();
	GL_SelectTexture( 0 );
	shader->GetPBRImage()->Bind();
	PP_Uniform4f( prog, "u_specS", m[0], m[4], 0.0f, m[12] );
	PP_Uniform4f( prog, "u_specT", m[1], m[5], 0.0f, m[13] );
	PP_Uniform3f( prog, "u_color", regs[diffuseStage->color.registers[0]], regs[diffuseStage->color.registers[1]], regs[diffuseStage->color.registers[2]] );
	PP_Uniform4f( prog, "u_pbr", 1.0f, shader->GetPBRRoughness(), shader->GetPBRMetalness(), 0.0f );

	RB_DrawElementsWithCounters( tri );
}
// End of Code Modification - PBR Materials

/*
==================
RB_PP_T_DrawSpecularMask

Draws one surface with the maximum of its enabled specular stages. Surfaces without a specular
map leave the mask at 0 (the interaction code uses a black specular image for them, too).
==================
*/
static void RB_PP_T_DrawSpecularMask( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const srfTriangles_t *tri = surf->geo;

	if ( !shader->IsDrawn() || !tri->numIndexes || !tri->ambientCache ) {
		return;
	}
	if ( shader->Coverage() == MC_TRANSLUCENT ) {
		return;	// no depth was written for it, the reflection would show what is behind it
	}

	// Code Modification - Virtual Texturing PBR: virtual textured surfaces (r_virtualTexture 1) write their
	// reflectivity from the virtual texture's diffuse / specular / ORM layers instead of the fallback stages.
	if ( shader->GetVirtualTexture() && RB_VirtualTexture_DrawReflectivityMask( surf ) ) {
		return;
	}
	// End of Code Modification - Virtual Texturing PBR

	const float *regs = surf->shaderRegisters;
	const GLuint prog = pp.programs[PPP_SPECMASK];

	// perforated surfaces: reuse the first enabled alpha tested stage, like the depth fill pass
	const shaderStage_t *alphaStage = NULL;
	if ( shader->Coverage() == MC_PERFORATED ) {
		for ( int i = 0; i < shader->GetNumStages(); i++ ) {
			const shaderStage_t *stage = shader->GetStage( i );
			if ( stage->hasAlphaTest && regs[stage->conditionRegister] != 0 ) {
				alphaStage = stage;
				break;
			}
		}
	}

	// Code Modification - PBR Materials: one draw with the ORM map in the diffuse map's texture
	// space instead of the specular stages
	if ( r_pbr.GetBool() && shader->HasPBR() ) {
		const shaderStage_t *diffuseStage = NULL;
		for ( int i = 0; i < shader->GetNumStages(); i++ ) {
			const shaderStage_t *stage = shader->GetStage( i );
			if ( stage->lighting == SL_DIFFUSE && regs[stage->conditionRegister] != 0 && stage->texture.image ) {
				diffuseStage = stage;
				break;
			}
		}
		if ( diffuseStage ) {
			RB_PP_DrawPBRMask( surf, diffuseStage, alphaStage );
			return;
		}
		// no diffuse stage: nothing to put the map on, fall back to the specular stages
	}
	PP_Uniform4f( prog, "u_pbr", 0.0f, -1.0f, -1.0f, 0.0f );
	// End of Code Modification - PBR Materials

	bool bound = false;
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = shader->GetStage( i );
		if ( stage->lighting != SL_SPECULAR || regs[stage->conditionRegister] == 0 || !stage->texture.image ) {
			continue;
		}
		const float color[3] = { regs[stage->color.registers[0]], regs[stage->color.registers[1]], regs[stage->color.registers[2]] };
		if ( color[0] <= 0.0f && color[1] <= 0.0f && color[2] <= 0.0f ) {
			continue;
		}

		if ( !bound ) {
			idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
			qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
			qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), reinterpret_cast<void *>( &ac->st ) );

			if ( alphaStage ) {
				float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
				if ( alphaStage->texture.hasMatrix ) {
					RB_GetShaderTextureMatrix( regs, &alphaStage->texture, m );
				}
				GL_SelectTexture( 1 );
				alphaStage->texture.image->Bind();
				GL_SelectTexture( 0 );
				PP_Uniform4f( prog, "u_alphaS", m[0], m[4], 0.0f, m[12] );
				PP_Uniform4f( prog, "u_alphaT", m[1], m[5], 0.0f, m[13] );
				PP_Uniform1f( prog, "u_useAlphaTest", 1.0f );
				PP_Uniform1f( prog, "u_alphaScale", regs[alphaStage->color.registers[3]] );
				PP_Uniform1f( prog, "u_alphaRef", regs[alphaStage->alphaTestRegister] );
			} else {
				PP_Uniform1f( prog, "u_useAlphaTest", 0.0f );
			}
			bound = true;
		}

		float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
		if ( stage->texture.hasMatrix ) {
			RB_GetShaderTextureMatrix( regs, &stage->texture, m );
		}
		stage->texture.image->Bind();
		PP_Uniform4f( prog, "u_specS", m[0], m[4], 0.0f, m[12] );
		PP_Uniform4f( prog, "u_specT", m[1], m[5], 0.0f, m[13] );
		PP_Uniform3f( prog, "u_color", color[0], color[1], color[2] );

		RB_DrawElementsWithCounters( tri );
	}
}

/*
==================
RB_PostProcess_DrawSpecularMask

Called after the depth fill pass. Only the main view needs it, and only when SSR is enabled.
==================
*/
void RB_PostProcess_DrawSpecularMask( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	// Code Modification - Reflection Probes: the probes use the same per pixel reflectivity
	if ( !pp.fboBound || backEnd.viewDef->isSubview || !( r_ssr.GetBool() || r_envProbes.GetBool() ) || !pp.programs[PPP_SPECMASK] ) {
		return;
	}

	// the mask FBO tests against the single sampled depth texture
	RB_PP_Resolve( true );
	RB_PP_ClearSpecularMask();	// also binds the mask FBO

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	// LEQUAL without depth writes; the polygon offset absorbs the difference between the
	// multisampled depth and the resolved sample
	GL_State( GLS_DEPTHFUNC_LESS | GLS_DEPTHMASK );
	qglDisable( GL_BLEND );
	qglDisable( GL_STENCIL_TEST );
	qglDisable( GL_ALPHA_TEST );
	qglEnable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( -1.0f, -2.0f );

	const GLuint prog = pp.programs[PPP_SPECMASK];
	ppgl.UseProgram( prog );
	GL_SelectTexture( 1 );
	PP_Uniform1i( prog, "u_alpha", 1 );
	GL_SelectTexture( 0 );
	PP_Uniform1i( prog, "u_spec", 0 );
	PP_Uniform1i( prog, "u_diffuse", 2 );	// Code Modification - PBR Materials
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );

	RB_RenderDrawSurfListWithFunction( drawSurfs, numDrawSurfs, RB_PP_T_DrawSpecularMask );

	ppgl.UseProgram( 0 );
	qglDisable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() );
	qglEnable( GL_BLEND );
	// Code Modification - PBR Materials: unit 2 holds the diffuse map of PBR surfaces
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	// End of Code Modification - PBR Materials
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
	backEnd.glState.forceGlState = true;

	pp.specMaskFrame = backEnd.frameCount;

	// back to the scene for the light passes
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
	if ( r_useScissor.GetBool() ) {
		backEnd.currentScissor = backEnd.viewDef->scissor;
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}
}
// End of Code Modification - SSR Specular Reflectivity

// Code Modification - Subsurface Scattering

/*
==================
PP_SSS_SampleCount
==================
*/
static int PP_SSS_SampleCount( void ) {
	static const int counts[4] = { 7, 11, 17, 25 };
	return counts[ idMath::ClampInt( 1, 4, r_sssQuality.GetInteger() ) - 1 ];
}

/*
==================
PP_SSS_BuildKernel

1D kernel of the skin diffusion profile as a sum of six gaussians (variances in mm^2 and RGB
weights from d'Eon and Luebke, GPU Gems 3 chapter 14). The offsets cover three standard
deviations of the widest gaussian and are spaced quadratically, so most samples sit near the
center where the profile changes fastest. Each sample's weight is the profile times the
interval it stands for, normalized per channel so the kernel keeps the energy (no darkening).
Stored center first, offsets in -1..1 of r_sssWidth.
==================
*/
static void PP_SSS_BuildKernel( int samples ) {
	static const float variance[6] = { 0.0064f, 0.0484f, 0.187f, 0.567f, 1.99f, 7.41f };
	static const float weight[6][3] = {
		{ 0.233f, 0.455f, 0.649f },
		{ 0.100f, 0.336f, 0.344f },
		{ 0.118f, 0.198f, 0.0f },
		{ 0.113f, 0.007f, 0.007f },
		{ 0.358f, 0.004f, 0.0f },
		{ 0.078f, 0.0f, 0.0f }
	};
	const float range = 3.0f * idMath::Sqrt( variance[5] );	// mm

	samples = idMath::ClampInt( 3, 25, samples | 1 );
	float offset[25];
	for ( int i = 0; i < samples; i++ ) {
		const float t = -1.0f + 2.0f * i / ( samples - 1 );
		offset[i] = t * idMath::Fabs( t );
	}

	float kernel[25][4];
	float sum[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < samples; i++ ) {
		// width of the interval this sample represents
		const float lo = ( i > 0 ) ? 0.5f * ( offset[i - 1] + offset[i] ) : offset[i];
		const float hi = ( i < samples - 1 ) ? 0.5f * ( offset[i] + offset[i + 1] ) : offset[i];
		const float area = ( hi - lo ) * range;
		const float x = offset[i] * range;
		for ( int c = 0; c < 3; c++ ) {
			float p = 0.0f;
			for ( int g = 0; g < 6; g++ ) {
				p += weight[g][c] * idMath::Exp( -x * x / ( 2.0f * variance[g] ) ) / idMath::Sqrt( idMath::TWO_PI * variance[g] );
			}
			kernel[i][c] = p * area;
			sum[c] += kernel[i][c];
		}
		kernel[i][3] = offset[i];
	}
	// the end samples stand for half an interval; never let a channel divide by zero
	for ( int i = 0; i < samples; i++ ) {
		for ( int c = 0; c < 3; c++ ) {
			kernel[i][c] /= Max( sum[c], 1e-6f );
		}
	}

	// center sample first, then the rest in order
	const int center = samples / 2;
	memcpy( pp.sssKernel[0], kernel[center], sizeof( kernel[center] ) );
	int n = 1;
	for ( int i = 0; i < samples; i++ ) {
		if ( i != center ) {
			memcpy( pp.sssKernel[n++], kernel[i], sizeof( kernel[i] ) );
		}
	}
	pp.sssKernelSamples = samples;
}

/*
==================
RB_PP_T_DrawSubsurfaceMask

Writes strength and width of the skin surfaces. The texture coordinates are the diffuse stage's,
which the subsurfaceMap and the skin tone test use.
==================
*/
static void RB_PP_T_DrawSubsurfaceMask( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const srfTriangles_t *tri = surf->geo;

	if ( !shader->IsDrawn() || !tri->numIndexes || !tri->ambientCache ) {
		return;
	}
	if ( shader->Coverage() == MC_TRANSLUCENT ) {
		return;	// not in the depth buffer, the blur would pick up what is behind it
	}
	const float strength = shader->GetSubsurfaceStrength();
	if ( strength <= 0.0f || shader->GetSubsurfaceWidth() <= 0.0f ) {
		return;
	}

	const float *regs = surf->shaderRegisters;
	const GLuint prog = pp.programs[PPP_SSSMASK];

	const shaderStage_t *diffuseStage = NULL;
	const shaderStage_t *alphaStage = NULL;
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = shader->GetStage( i );
		if ( regs[stage->conditionRegister] == 0 ) {
			continue;
		}
		if ( !diffuseStage && stage->lighting == SL_DIFFUSE && stage->texture.image ) {
			diffuseStage = stage;
		}
		if ( !alphaStage && shader->Coverage() == MC_PERFORATED && stage->hasAlphaTest ) {
			alphaStage = stage;
		}
	}
	if ( !diffuseStage ) {
		return;	// nothing lit to scatter
	}

	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), reinterpret_cast<void *>( &ac->st ) );

	if ( alphaStage ) {
		float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
		if ( alphaStage->texture.hasMatrix ) {
			RB_GetShaderTextureMatrix( regs, &alphaStage->texture, m );
		}
		GL_SelectTexture( 1 );
		alphaStage->texture.image->Bind();
		PP_Uniform4f( prog, "u_alphaS", m[0], m[4], 0.0f, m[12] );
		PP_Uniform4f( prog, "u_alphaT", m[1], m[5], 0.0f, m[13] );
		PP_Uniform1f( prog, "u_useAlphaTest", 1.0f );
		PP_Uniform1f( prog, "u_alphaScale", regs[alphaStage->color.registers[3]] );
		PP_Uniform1f( prog, "u_alphaRef", regs[alphaStage->alphaTestRegister] );
	} else {
		PP_Uniform1f( prog, "u_useAlphaTest", 0.0f );
	}

	float m[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
	if ( diffuseStage->texture.hasMatrix ) {
		RB_GetShaderTextureMatrix( regs, &diffuseStage->texture, m );
	}
	GL_SelectTexture( 2 );
	diffuseStage->texture.image->Bind();
	GL_SelectTexture( 0 );
	shader->GetSubsurfaceImage()->Bind();
	PP_Uniform4f( prog, "u_specS", m[0], m[4], 0.0f, m[12] );
	PP_Uniform4f( prog, "u_specT", m[1], m[5], 0.0f, m[13] );
	PP_Uniform3f( prog, "u_color", regs[diffuseStage->color.registers[0]], regs[diffuseStage->color.registers[1]], regs[diffuseStage->color.registers[2]] );
	const bool toneTest = r_sssSkinTone.GetBool() && shader->IsSubsurfaceAuto();
	PP_Uniform3f( prog, "u_sss", idMath::ClampFloat( 0.0f, 1.0f, strength ), idMath::ClampFloat( 0.0f, 4.0f, shader->GetSubsurfaceWidth() ) * 0.25f, toneTest ? 1.0f : 0.0f );

	RB_DrawElementsWithCounters( tri );
}

/*
==================
RB_PostProcess_DrawSubsurfaceMask

Called after the depth fill pass, like the specular mask. Main view only, and only with r_sss.
Independent of the light passes, so it covers surfaces shaded by the clustered forward path, the
multipass interactions and PBR materials alike.
==================
*/
void RB_PostProcess_DrawSubsurfaceMask( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	if ( !pp.fboBound || backEnd.viewDef->isSubview || !r_sss.GetBool() || !pp.sssMask.fbo || !pp.programs[PPP_SSSMASK] ) {
		return;
	}

	RB_PP_Resolve( true );
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sssMask.fbo );
	qglDisable( GL_SCISSOR_TEST );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	qglEnable( GL_SCISSOR_TEST );

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_State( GLS_DEPTHFUNC_LESS | GLS_DEPTHMASK );
	qglDisable( GL_BLEND );
	qglDisable( GL_STENCIL_TEST );
	qglDisable( GL_ALPHA_TEST );
	qglEnable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( -1.0f, -2.0f );

	const GLuint prog = pp.programs[PPP_SSSMASK];
	ppgl.UseProgram( prog );
	PP_Uniform1i( prog, "u_spec", 0 );
	PP_Uniform1i( prog, "u_alpha", 1 );
	PP_Uniform1i( prog, "u_diffuse", 2 );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );

	RB_RenderDrawSurfListWithFunction( drawSurfs, numDrawSurfs, RB_PP_T_DrawSubsurfaceMask );

	ppgl.UseProgram( 0 );
	qglDisable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() );
	qglEnable( GL_BLEND );
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
	backEnd.glState.forceGlState = true;

	pp.sssMaskFrame = backEnd.frameCount;

	// back to the scene for the light passes
	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, pp.sceneFBO );
	if ( r_useScissor.GetBool() ) {
		backEnd.currentScissor = backEnd.viewDef->scissor;
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}
}
// End of Code Modification - Subsurface Scattering

/*
==================
RB_PostProcess_EndView

Runs the post chain for the main view. Subviews stay in the FBO, their result is copied by
RB_CopyRender() and the next view decides which framebuffer is bound.
==================
*/
void RB_PostProcess_EndView( void ) {
	if ( !pp.fboBound || backEnd.viewDef->isSubview ) {
		return;
	}

	const viewDef_t *v = backEnd.viewDef;
	const int w = pp.width;
	const int h = pp.height;
	GLuint prog;

	RB_PP_Resolve( true );

	// Code Modification - Dynamic Resolution: the inputs of the chain. For a scaled view these are
	// full size copies stretched from the corner it was drawn into.
	GLuint sceneColor = pp.sceneColor;
	GLuint sceneDepth = pp.sceneDepth;
	GLuint specMaskTex = pp.specMask.tex;
	GLuint distortionTex = pp.distortion.tex;
	GLuint sssMaskTex = pp.sssMask.tex;	// Code Modification - Subsurface Scattering
	RB_PP_UpscaleView( v, sceneColor, sceneDepth, specMaskTex, distortionTex, sssMaskTex );
	// End of Code Modification - Dynamic Resolution

	// fixed and ARB state that would interfere with fullscreen passes
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_State( GLS_DEPTHFUNC_ALWAYS | GLS_DEPTHMASK );
	qglDisable( GL_BLEND );
	qglDisable( GL_STENCIL_TEST );
	qglDisable( GL_SCISSOR_TEST );
	qglDisable( GL_ALPHA_TEST );
	qglDisable( GL_CULL_FACE );
	qglDisable( GL_POLYGON_OFFSET_FILL );
	qglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );

	GLuint current = sceneColor;	// Code Modification - Dynamic Resolution
	int pingIndex = 0;

	// Code Modification - idTech6 Effects: the camera history is shared by TAA and motion blur, so
	// it is evaluated before the chain. It is only valid for consecutive frames without camera cuts
	// or pauses.
	const double now = Sys_MillisecondsPrecise();
	const bool consecutive = pp.havePrevView && pp.lastProcessedFrame == backEnd.frameCount - 1
		&& ( now - pp.prevTime ) < 250.0
		&& ( v->renderView.vieworg - pp.prevOrigin ).LengthSqr() < 128.0f * 128.0f;
	bool haveReproject = false;
	float reprojectF[16];
	if ( consecutive && ( r_motionBlur.GetBool() || r_taa.GetBool() ) ) {
		double curMV[16], invMV[16], prevMV[16], prevP[16], tmp[16], reproject[16];
		PP_ToDouble( v->worldSpace.modelViewMatrix, curMV );
		PP_ToDouble( pp.prevModelView, prevMV );
		PP_ToDouble( pp.prevProjection, prevP );
		if ( PP_MatInverse( curMV, invMV ) ) {
			PP_MatMul( prevMV, invMV, tmp );
			PP_MatMul( prevP, tmp, reproject );
			for ( int i = 0; i < 16; i++ ) {
				reprojectF[i] = (float)reproject[i];
			}
			haveReproject = true;
		}
	}

	//------------------------------------------------
	// screen space ambient occlusion
	//------------------------------------------------
	if ( r_ssao.GetBool() && pp.ssao[0].fbo ) {
		ppTarget_t &ao = pp.ssao[0];
		ppTarget_t &aoTmp = pp.ssao[1];
		PP_BindTarget( &ao );
		prog = PP_UseProgram( PPP_SSAO, ao.width, ao.height );
		PP_Sampler( prog, "u_depth", 0, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_Uniform1f( prog, "u_radius", Max( r_ssaoRadius.GetFloat(), 1.0f ) );
		PP_Uniform1f( prog, "u_intensity", Max( r_ssaoIntensity.GetFloat(), 0.0f ) );
		PP_Uniform1i( prog, "u_samples", idMath::ClampInt( 4, 32, r_ssaoSamples.GetInteger() ) );
		PP_DrawQuad();

		PP_BindTarget( &aoTmp );
		prog = PP_UseProgram( PPP_SSAOBLUR, aoTmp.width, aoTmp.height );
		PP_Sampler( prog, "u_src", 0, ao.tex );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_Uniform2f( prog, "u_dir", 1.0f / ao.width, 0.0f );
		PP_DrawQuad();

		PP_BindTarget( &ao );
		prog = PP_UseProgram( PPP_SSAOBLUR, ao.width, ao.height );
		PP_Sampler( prog, "u_src", 0, aoTmp.tex );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_Uniform2f( prog, "u_dir", 0.0f, 1.0f / ao.height );
		PP_DrawQuad();

		ppTarget_t &dst = pp.ping[pingIndex];
		PP_BindTarget( &dst );
		prog = PP_UseProgram( PPP_SSAOAPPLY, w, h );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Sampler( prog, "u_ao", 1, ao.tex );
		PP_DrawQuad();
		current = dst.tex;
		pingIndex ^= 1;
	}

	// Code Modification - Subsurface Scattering: on the lit HDR scene, before everything that reads
	// or blurs it (reflections, TAA history, bloom), so those see the scattered skin
	if ( r_sss.GetBool() && pp.sssMaskFrame == backEnd.frameCount ) {
		const int samples = PP_SSS_SampleCount();
		if ( samples != pp.sssKernelSamples ) {
			PP_SSS_BuildKernel( samples );
		}
		for ( int pass = 0; pass < 2; pass++ ) {
			ppTarget_t &dst = pp.ping[pingIndex];
			PP_BindTarget( &dst );
			prog = PP_UseProgram( PPP_SSS, w, h );
			PP_Sampler( prog, "u_src", 0, current );
			PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
			PP_Sampler( prog, "u_mask", 2, sssMaskTex );
			for ( int i = 0; i < samples; i++ ) {
				PP_Uniform4f( prog, va( "u_kernel[%d]", i ), pp.sssKernel[i][0], pp.sssKernel[i][1], pp.sssKernel[i][2], pp.sssKernel[i][3] );
			}
			PP_Uniform1i( prog, "u_samples", samples );
			PP_Uniform2f( prog, "u_dir", pass == 0 ? 1.0f : 0.0f, pass == 0 ? 0.0f : 1.0f );
			PP_Uniform1f( prog, "u_strength", idMath::ClampFloat( 0.0f, 2.0f, r_sssStrength.GetFloat() ) );
			PP_Uniform1f( prog, "u_width", idMath::ClampFloat( 0.0f, 4.0f, r_sssWidth.GetFloat() ) );
			PP_Uniform1f( prog, "u_depthTolerance", idMath::ClampFloat( 0.1f, 16.0f, r_sssDepthTolerance.GetFloat() ) );
			// a face filling the screen would otherwise blur over a quarter of it: at most 48 pixels
			PP_Uniform1f( prog, "u_maxUV", 48.0f / ( pass == 0 ? w : h ) );
			PP_Uniform1f( prog, "u_debug", ( r_sssDebug.GetBool() && pass == 1 ) ? 1.0f : 0.0f );
			PP_DrawQuad();
			current = dst.tex;
			pingIndex ^= 1;
		}
	}
	// End of Code Modification - Subsurface Scattering

	//------------------------------------------------
	// downscale and blur: 1/2, 1/4 and 1/8 resolution blurred copies of the scene
	//------------------------------------------------
	idImage *probe = r_envProbes.GetBool() ? RB_PP_FindProbe( v ) : NULL;
	const bool useReflections = r_ssr.GetBool() || probe != NULL;
	const bool useDownscaleBlur = r_downscaleBlur.GetBool() && pp.blurPyramid[0].fbo && ( useReflections || r_dof.GetBool() );
	if ( useDownscaleBlur ) {
		for ( int i = 0; i < 3; i++ ) {
			ppTarget_t &lvl = pp.blurPyramid[i];
			ppTarget_t &tmp = pp.bloomTmp[i];	// same size, free until the bloom pass

			PP_BindTarget( &lvl );
			prog = PP_UseProgram( PPP_BRIGHT, lvl.width, lvl.height );
			if ( i == 0 ) {
				PP_Sampler( prog, "u_src", 0, current );
				PP_Uniform2f( prog, "u_srcTexel", 1.0f / w, 1.0f / h );
			} else {
				PP_Sampler( prog, "u_src", 0, pp.blurPyramid[i - 1].tex );
				PP_Uniform2f( prog, "u_srcTexel", 1.0f / pp.blurPyramid[i - 1].width, 1.0f / pp.blurPyramid[i - 1].height );
			}
			PP_Uniform1f( prog, "u_useThreshold", 0.0f );
			PP_DrawQuad();

			PP_BindTarget( &tmp );
			prog = PP_UseProgram( PPP_BLUR, tmp.width, tmp.height );
			PP_Sampler( prog, "u_src", 0, lvl.tex );
			PP_Uniform2f( prog, "u_dir", 1.0f / lvl.width, 0.0f );
			PP_DrawQuad();

			PP_BindTarget( &lvl );
			prog = PP_UseProgram( PPP_BLUR, lvl.width, lvl.height );
			PP_Sampler( prog, "u_src", 0, tmp.tex );
			PP_Uniform2f( prog, "u_dir", 0.0f, 1.0f / lvl.height );
			PP_DrawQuad();
		}
	}
	// End of Code Modification - idTech6 Effects

	//------------------------------------------------
	// screen space reflections (+ Code Modification - Reflection Probes: cubemap fallback)
	//------------------------------------------------
	if ( useReflections ) {
		ppTarget_t &dst = pp.ping[pingIndex];
		// Code Modification - Reflection Probes: bind the cube map through the engine first, it may
		// still have to be loaded; then put unit 0 back for the raw binds below
		PP_RestoreTextureUnit0();
		if ( probe ) {
			GL_SelectTexture( 7 );
			probe->Bind();
			GL_SelectTexture( 0 );
		}
		// End of Code Modification - Reflection Probes
		PP_BindTarget( &dst );
		prog = PP_UseProgram( PPP_SSR, w, h );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		// Code Modification - SSR Specular Reflectivity: per pixel reflectivity from the specular maps.
		if ( pp.specMaskFrame != backEnd.frameCount ) {
			// the mask pass didn't run for this view (e.g. r_ssr was just enabled): no reflections
			RB_PP_ClearSpecularMask();
			ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, dst.fbo );
		}
		PP_Sampler( prog, "u_specMask", 2, specMaskTex );	// Code Modification - Dynamic Resolution: full size input
		PP_Uniform1f( prog, "u_specScale", Max( r_ssrSpecularScale.GetFloat(), 0.0f ) );
		PP_Uniform1f( prog, "u_specThreshold", idMath::ClampFloat( 0.0f, 0.99f, r_ssrSpecularThreshold.GetFloat() ) );
		PP_Uniform1f( prog, "u_pbrMaxRough", idMath::ClampFloat( 0.01f, 1.0f, r_pbrMaxRoughness.GetFloat() ) );	// Code Modification - PBR Materials
		// End of Code Modification - SSR Specular Reflectivity
		PP_Uniform1f( prog, "u_strength", r_ssrStrength.GetFloat() );
		PP_Uniform1f( prog, "u_maxDist", Max( r_ssrMaxDistance.GetFloat(), 1.0f ) );
		PP_Uniform1f( prog, "u_thickness", r_ssrThickness.GetFloat() );
		PP_Uniform1i( prog, "u_steps", idMath::ClampInt( 4, 64, r_ssrSteps.GetInteger() ) );
		// Code Modification - Reflection Probes / Downscale Blur
		PP_Uniform1f( prog, "u_useSSR", r_ssr.GetBool() ? 1.0f : 0.0f );
		PP_Uniform1f( prog, "u_useProbe", probe ? 1.0f : 0.0f );
		PP_Uniform1i( prog, "u_probe", 7 );
		PP_Uniform1f( prog, "u_probeIntensity", Max( r_envProbeIntensity.GetFloat(), 0.0f ) );
		const float *mv = v->worldSpace.modelViewMatrix;
		const float worldToView[9] = { mv[0], mv[1], mv[2], mv[4], mv[5], mv[6], mv[8], mv[9], mv[10] };
		ppgl.UniformMatrix3fv( ppgl.GetUniformLocation( prog, "u_worldToView" ), 1, GL_FALSE, worldToView );
		for ( int i = 0; i < 3; i++ ) {
			PP_Sampler( prog, va( "u_blur%d", i ), 3 + i, useDownscaleBlur ? pp.blurPyramid[i].tex : current );
		}
		PP_Uniform1f( prog, "u_glossBlur", useDownscaleBlur ? idMath::ClampFloat( 0.0f, 1.0f, r_downscaleBlurStrength.GetFloat() ) : 0.0f );
		// End of Code Modification - Reflection Probes / Downscale Blur
		PP_DrawQuad();
		current = dst.tex;
		pingIndex ^= 1;
	}

	// Code Modification - Distortion Maps: shift the scene by the offsets the heat haze surfaces wrote
	if ( r_distortion.GetBool() && pp.distortionFrame == backEnd.frameCount ) {
		ppTarget_t &dst = pp.ping[pingIndex];
		PP_BindTarget( &dst );
		prog = PP_UseProgram( PPP_DISTORTIONAPPLY, w, h );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Sampler( prog, "u_distortion", 1, distortionTex );	// Code Modification - Dynamic Resolution: full size input
		PP_DrawQuad();
		current = dst.tex;
		pingIndex ^= 1;
	}
	// End of Code Modification - Distortion Maps

	// Code Modification - Temporal Anti-Aliasing: before bloom, DoF and motion blur, so those work
	// on the stable image and the history holds the scene without them
	if ( r_taa.GetBool() && pp.taa[0].fbo ) {
		const int src = pp.taaIndex;
		const int dstIndex = pp.taaIndex ^ 1;
		const bool historyValid = pp.taaValid && haveReproject;
		ppTarget_t &dst = pp.taa[dstIndex];
		PP_BindTarget( &dst );
		prog = PP_UseProgram( PPP_TAA, w, h );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_Sampler( prog, "u_history", 2, pp.taa[src].tex );
		if ( historyValid ) {
			ppgl.UniformMatrix4fv( ppgl.GetUniformLocation( prog, "u_reproject" ), 1, GL_FALSE, reprojectF );
		}
		PP_Uniform1f( prog, "u_historyValid", historyValid ? 1.0f : 0.0f );
		PP_Uniform1f( prog, "u_feedback", idMath::ClampFloat( 0.0f, 0.98f, r_taaFeedback.GetFloat() ) );
		PP_DrawQuad();
		current = dst.tex;
		pp.taaIndex = dstIndex;
		pp.taaValid = true;
	} else {
		pp.taaValid = false;
	}
	// End of Code Modification - Temporal Anti-Aliasing

	//------------------------------------------------
	// crepuscular rays
	//------------------------------------------------
	bool useGod = false;
	float godStrength = 0.0f;
	if ( r_godRays.GetBool() ) {
		float lightUV[2] = { 0.5f, 0.5f };
		float lightDist = -1.0f;
		const void *lightId = NULL;
		if ( PP_FindGodRayLight( lightUV, lightDist, lightId ) ) {
			// fade in when the dominant light changes instead of popping
			if ( lightId != pp.godLight ) {
				pp.godLight = lightId;
				pp.godFade = 0.0f;
			}
			pp.godFade = Min( pp.godFade + 0.1f, 1.0f );

			PP_BindTarget( &pp.godMask );
			prog = PP_UseProgram( PPP_GODMASK, pp.godMask.width, pp.godMask.height );
			PP_Sampler( prog, "u_src", 0, current );
			PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
			PP_Uniform1f( prog, "u_threshold", r_godRaysThreshold.GetFloat() );
			PP_Uniform1f( prog, "u_lightDist", lightDist );
			PP_Uniform2f( prog, "u_lightUV", lightUV[0], lightUV[1] );
			PP_Uniform1f( prog, "u_aspect", (float)w / (float)h );
			PP_DrawQuad();

			PP_BindTarget( &pp.godRays );
			prog = PP_UseProgram( PPP_GODRAYS, pp.godRays.width, pp.godRays.height );
			PP_Sampler( prog, "u_src", 0, pp.godMask.tex );
			PP_Uniform2f( prog, "u_lightUV", lightUV[0], lightUV[1] );
			PP_Uniform1f( prog, "u_density", r_godRaysDensity.GetFloat() );
			PP_Uniform1f( prog, "u_weight", r_godRaysWeight.GetFloat() );
			PP_Uniform1f( prog, "u_decay", idMath::ClampFloat( 0.0f, 1.0f, r_godRaysDecay.GetFloat() ) );
			PP_Uniform1f( prog, "u_intensity", 1.0f );
			PP_DrawQuad();

			useGod = true;
			godStrength = r_godRaysIntensity.GetFloat() * pp.godFade;
		} else {
			pp.godLight = NULL;
			pp.godFade = 0.0f;
		}
	}

	//------------------------------------------------
	// bloom
	//------------------------------------------------
	const bool useBloom = r_bloom.GetBool();
	if ( useBloom ) {
		const float radius = Max( r_bloomRadius.GetFloat(), 0.0f );
		for ( int i = 0; i < PP_BLOOM_LEVELS; i++ ) {
			ppTarget_t &lvl = pp.bloom[i];
			ppTarget_t &tmp = pp.bloomTmp[i];

			// downsample (with the threshold for the first level)
			PP_BindTarget( &lvl );
			prog = PP_UseProgram( PPP_BRIGHT, lvl.width, lvl.height );
			if ( i == 0 ) {
				PP_Sampler( prog, "u_src", 0, current );
				PP_Uniform2f( prog, "u_srcTexel", 1.0f / w, 1.0f / h );
			} else {
				PP_Sampler( prog, "u_src", 0, pp.bloom[i - 1].tex );
				PP_Uniform2f( prog, "u_srcTexel", 1.0f / pp.bloom[i - 1].width, 1.0f / pp.bloom[i - 1].height );
			}
			PP_Uniform1f( prog, "u_useThreshold", i == 0 ? 1.0f : 0.0f );
			PP_Uniform1f( prog, "u_threshold", r_bloomThreshold.GetFloat() );
			PP_Uniform1f( prog, "u_knee", r_bloomKnee.GetFloat() );
			PP_DrawQuad();

			// separable blur
			PP_BindTarget( &tmp );
			prog = PP_UseProgram( PPP_BLUR, tmp.width, tmp.height );
			PP_Sampler( prog, "u_src", 0, lvl.tex );
			PP_Uniform2f( prog, "u_dir", radius / lvl.width, 0.0f );
			PP_DrawQuad();

			PP_BindTarget( &lvl );
			prog = PP_UseProgram( PPP_BLUR, lvl.width, lvl.height );
			PP_Sampler( prog, "u_src", 0, tmp.tex );
			PP_Uniform2f( prog, "u_dir", 0.0f, radius / lvl.height );
			PP_DrawQuad();
		}
	}

	//------------------------------------------------
	// depth of field
	//------------------------------------------------
	if ( r_dof.GetBool() ) {
		ppTarget_t &dst = pp.ping[pingIndex];
		PP_BindTarget( &dst );
		prog = PP_UseProgram( PPP_DOF, w, h );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_Uniform1f( prog, "u_focusDist", r_dofFocusDistance.GetFloat() );
		PP_Uniform1f( prog, "u_focusRange", Max( r_dofFocusRange.GetFloat(), 1.0f ) );
		PP_Uniform1f( prog, "u_maxBlur", idMath::ClampFloat( 0.0f, 32.0f, r_dofMaxBlur.GetFloat() ) );
		PP_Uniform1f( prog, "u_nearBlur", r_dofNearBlur.GetFloat() );
		// Code Modification - Downscale Blur
		PP_Sampler( prog, "u_wide", 2, useDownscaleBlur ? pp.blurPyramid[1].tex : current );
		PP_Uniform1f( prog, "u_wideStrength", useDownscaleBlur ? idMath::ClampFloat( 0.0f, 1.0f, r_downscaleBlurStrength.GetFloat() ) : 0.0f );
		// End of Code Modification - Downscale Blur
		PP_DrawQuad();
		current = dst.tex;
		pingIndex ^= 1;
	}

	//------------------------------------------------
	// camera motion blur
	//------------------------------------------------
	{
		// Code Modification - idTech6 Effects: the reprojection is computed at the top of the chain
		if ( r_motionBlur.GetBool() && haveReproject ) {
			ppTarget_t &dst = pp.ping[pingIndex];
			PP_BindTarget( &dst );
			prog = PP_UseProgram( PPP_MOTIONBLUR, w, h );
			PP_Sampler( prog, "u_src", 0, current );
			PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
			ppgl.UniformMatrix4fv( ppgl.GetUniformLocation( prog, "u_reproject" ), 1, GL_FALSE, reprojectF );
			PP_Uniform1f( prog, "u_scale", r_motionBlurScale.GetFloat() );
			PP_Uniform1f( prog, "u_maxLen", Max( r_motionBlurMaxLength.GetFloat(), 0.0f ) );
			// Code Modification - Motion Blur Quality: r_motionBlurQuality 1..5 = 2^n samples (Doom 3 BFG),
			// 0 = the original r_motionBlurSamples count without dithering
			const int mbQuality = idMath::ClampInt( 0, 5, r_motionBlurQuality.GetInteger() );
			const int mbSamples = mbQuality > 0 ? ( 1 << mbQuality ) : idMath::ClampInt( 2, 32, r_motionBlurSamples.GetInteger() );
			PP_Uniform1i( prog, "u_samples", mbSamples );
			PP_Uniform1f( prog, "u_dither", mbQuality > 0 ? 1.0f : 0.0f );
			// End of Code Modification - Motion Blur Quality
			PP_DrawQuad();
			current = dst.tex;
			pingIndex ^= 1;
		}
		// End of Code Modification - idTech6 Effects

		memcpy( pp.prevModelView, v->worldSpace.modelViewMatrix, sizeof( pp.prevModelView ) );
		memcpy( pp.prevProjection, v->projectionMatrix, sizeof( pp.prevProjection ) );
		pp.prevOrigin = v->renderView.vieworg;
		pp.havePrevView = true;
		pp.lastProcessedFrame = backEnd.frameCount;
	}

	//------------------------------------------------
	// eye adaptation
	//------------------------------------------------
	const bool autoExposure = pp.hdr && r_hdrAutoExposure.GetBool();
	if ( autoExposure ) {
		PP_BindTarget( &pp.lum );
		prog = PP_UseProgram( PPP_LUMINANCE, pp.lum.width, pp.lum.height );
		PP_Sampler( prog, "u_src", 0, current );
		PP_Uniform1f( prog, "u_metering", r_sceneLuminance.GetBool() ? 1.0f : 0.0f );	// Code Modification - Scene Luminance
		PP_DrawQuad();
		PP_BindTexture( 0, pp.lum.tex );
		ppgl.GenerateMipmap( GL_TEXTURE_2D );

		const double dt = idMath::ClampFloat( 0.0f, 0.5f, (float)( ( now - pp.prevTime ) * 0.001 ) );
		const float rate = pp.adaptValid ? 1.0f - idMath::Exp( -(float)dt * Max( r_hdrAutoExposureSpeed.GetFloat(), 0.0f ) ) : 1.0f;
		const int src = pp.adaptIndex;
		const int dst = pp.adaptIndex ^ 1;
		PP_BindTarget( &pp.adapt[dst] );
		prog = PP_UseProgram( PPP_ADAPT, 1, 1 );
		PP_Sampler( prog, "u_lum", 0, pp.lum.tex );
		PP_Sampler( prog, "u_prev", 1, pp.adapt[src].tex );
		PP_Uniform1f( prog, "u_rate", rate );
		PP_DrawQuad();
		pp.adaptIndex = dst;
		pp.adaptValid = true;

		// Code Modification - Scene Luminance: occasional readback for tuning (stalls the GPU once a second)
		if ( r_sceneLuminanceDebug.GetBool() && now - pp.lumDebugTime > 1000.0 ) {
			pp.lumDebugTime = now;
			float px[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			qglReadPixels( 0, 0, 1, 1, GL_RGBA, GL_FLOAT, px );
			const float avg = Max( px[0], 0.0001f );
			const float exposure = idMath::ClampFloat( r_hdrAutoExposureMin.GetFloat(), r_hdrAutoExposureMax.GetFloat(), r_hdrAutoExposureKey.GetFloat() / avg );
			common->Printf( "scene luminance %.4f (%s metering), auto exposure %.2f\n", avg, r_sceneLuminance.GetBool() ? "center weighted" : "average", exposure );
		}
		// End of Code Modification - Scene Luminance
	} else {
		pp.adaptValid = false;
	}
	pp.prevTime = now;

	//------------------------------------------------
	// final composite
	//------------------------------------------------
	const bool useCustom = pp.programs[PPP_CUSTOM] != 0;
	PP_BindTarget( useCustom ? &pp.ldr : NULL );
	prog = PP_UseProgram( PPP_FINAL, w, h );
	PP_Sampler( prog, "u_src", 0, current );
	for ( int i = 0; i < PP_BLOOM_LEVELS; i++ ) {
		PP_Sampler( prog, va( "u_bloom%d", i ), 1 + i, pp.bloom[i].tex );
	}
	PP_Sampler( prog, "u_god", 5, pp.godRays.tex );
	PP_Sampler( prog, "u_adapt", 6, autoExposure ? pp.adapt[pp.adaptIndex].tex : 0 );
	PP_Uniform1f( prog, "u_useBloom", useBloom ? 1.0f : 0.0f );
	PP_Uniform1f( prog, "u_bloomIntensity", r_bloomIntensity.GetFloat() );
	PP_Uniform4f( prog, "u_bloomWeights", 1.0f, 0.8f, 0.6f, 0.4f );
	PP_Uniform1f( prog, "u_useGod", useGod ? 1.0f : 0.0f );
	PP_Uniform1f( prog, "u_godStrength", godStrength );
	PP_Uniform1f( prog, "u_hdr", pp.hdr ? 1.0f : 0.0f );
	PP_Uniform1f( prog, "u_exposure", r_hdrExposure.GetFloat() );
	PP_Uniform1f( prog, "u_autoExposure", autoExposure ? 1.0f : 0.0f );
	PP_Uniform3f( prog, "u_autoExposureParms", r_hdrAutoExposureKey.GetFloat(), r_hdrAutoExposureMin.GetFloat(), r_hdrAutoExposureMax.GetFloat() );
	PP_Uniform1i( prog, "u_toneMap", r_hdrToneMap.GetInteger() );
	PP_Uniform1f( prog, "u_whitePoint", Max( r_hdrWhitePoint.GetFloat(), 0.01f ) );
	PP_Uniform1f( prog, "u_saturation", r_postSaturation.GetFloat() );
	PP_Uniform1f( prog, "u_contrast", r_postContrast.GetFloat() );
	idVec3 tint( 1.0f, 1.0f, 1.0f );
	sscanf( r_postColorTint.GetString(), "%f %f %f", &tint.x, &tint.y, &tint.z );
	PP_Uniform3f( prog, "u_tint", tint.x, tint.y, tint.z );
	// with r_gammaInShader 0 the hardware gamma ramp already applies to the whole window
	PP_Uniform1f( prog, "u_applyGamma", r_gammaInShader.GetBool() ? 1.0f : 0.0f );
	PP_Uniform2f( prog, "u_gammaBrightness", r_brightness.GetFloat(), 1.0f / r_gamma.GetFloat() );
	PP_Uniform1f( prog, "u_sharpen", r_postSharpen.GetFloat() );
	PP_Uniform1f( prog, "u_vignette", r_postVignette.GetFloat() );
	PP_Uniform1f( prog, "u_grain", r_postFilmGrain.GetFloat() );
	PP_Uniform1f( prog, "u_chromatic", r_postChromaticAberration.GetFloat() );
	PP_DrawQuad();

	//------------------------------------------------
	// user supplied pixel shader
	//------------------------------------------------
	if ( useCustom ) {
		PP_BindTarget( NULL );
		prog = PP_UseProgram( PPP_CUSTOM, w, h );
		PP_Sampler( prog, "u_src", 0, pp.ldr.tex );
		PP_Sampler( prog, "u_depth", 1, sceneDepth );	// Code Modification - Dynamic Resolution: full size input
		PP_DrawQuad();
	}

	//------------------------------------------------
	// restore the state the rest of the frame expects
	//------------------------------------------------
	ppgl.UseProgram( 0 );
	for ( int i = 6; i >= 0; i-- ) {
		PP_BindTexture( i, 0 );
	}
	PP_RestoreTextureUnit0();
	// Code Modification - Reflection Probes
	if ( probe ) {
		GL_SelectTexture( 7 );
		globalImages->BindNull();
		GL_SelectTexture( 0 );
	}
	// End of Code Modification - Reflection Probes

	ppgl.BindFramebuffer( PP_GL_FRAMEBUFFER, 0 );
	pp.fboBound = false;
	pp.copyRebind = false;

	qglEnable( GL_BLEND );
	qglEnable( GL_SCISSOR_TEST );
	qglEnable( GL_CULL_FACE );
	backEnd.glState.faceCulling = -1;
	backEnd.glState.forceGlState = true;
	qglViewport( 0, 0, w, h );
	qglScissor( 0, 0, w, h );

	if ( r_gammaInShader.GetBool() && glConfig.ARBFragmentProgramAvailable ) {
		float parm[4];
		R_PostProcess_GetShaderGammaBrightness( parm );
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_GAMMA_BRIGHTNESS, parm );
	}
}

// End of Code Modification - Post Processing
