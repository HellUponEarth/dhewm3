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

// Code Modification - Ray Tracing: ray traced shadows, global illumination and reflections.
//
// Why this exists
// ---------------
// idTech 7 (DOOM Eternal's RT update) and idTech 8 (DOOM The Dark Ages) replaced baked lighting with
// ray traced visibility: a world space irradiance probe volume that is re-traced every frame
// (cascades around the camera, a few rays per probe, temporal accumulation), plus ray traced
// reflections on smooth surfaces. This file brings the same structure to the OpenGL renderer.
//
// Backend choice
// --------------
// OpenGL has no ray tracing API, and this renderer has no Vulkan code, so rays are traced in GLSL
// (GL 4.3: compute shaders + shader storage buffers) against a software BVH. It runs on every GL 4.3
// GPU (NVIDIA, AMD, Intel, Mesa). A hardware backend (Vulkan ray queries through GL interop) could
// later replace RtTrace() behind the same cvars; nothing outside this file depends on how rays are
// traced.
//
// Scene
// -----
// Two level BVH, built on the CPU in the front end (R_RayTrace_GatherScene, primary view only):
// * one bottom level BVH (BLAS) per static model / skin combination, built once per map and
//   shared by all its instances (world area models are entities, so the whole map is covered);
// * one BLAS per dynamic entity (animated characters, ...), refitted every frame its model changes
//   and rebuilt every r_rtRefitFrames frames; only entities within r_rtSceneRadius of the view;
// * a top level BVH over the instances, rebuilt every frame.
// Triangles carry a material index and flags (casts shadows / visible / NOSELFSHADOW / two sided),
// so shadow rays see exactly the casters the stencil shadows would (noShadows materials and
// entities, suppressShadowInViewID) and GI / reflection rays see the drawn surfaces.
// Materials are reduced to an average albedo and emission (1x1 mip of the diffuse map, additive
// ambient stages); lights to their average color with an analytic falloff inside the light volume.
// Hit shading therefore has no textures; with a bindless texture path this could be upgraded.
//
// Features (all off by default; r_rayTracing 0 allocates nothing and changes no code path)
// ------------------------------------------------------------------------------------------
// * r_rtShadows: shadowed lights get their shadow term from rays towards the light (soft with
//   r_rtShadowSoftness / r_rtShadowSamples). The term is written into destination alpha exactly like
//   the shadow map mask (see tr_shadowmap.cpp), so the stock interaction shaders stay untouched, and
//   stencil shadow volumes are no longer created or drawn.
// * r_rtGI: DDGI style irradiance probes (octahedral irradiance + visibility per probe) in
//   r_rtgiCascades camera centered cascades that scroll toroidally with the view. One cascade is
//   re-traced per frame; every ray hit is shaded with the direct lights (one shadow ray each), the
//   previous frame's probes (multiple bounces) and its emission. The opaque surfaces of the view are
//   then drawn once more (depth EQUAL, additive) with diffuse map * probe irradiance, using the
//   normal map for direction.
// * r_rtReflections: in the same pass, surfaces whose specular map is above a threshold trace one
//   reflection ray per pixel; the hit is shaded like a probe ray (probe irradiance + direct lights).
//
// Costs (when enabled)
// --------------------
// * CPU: static BLAS builds once per map (binned SAH, roughly 1 s per million triangles), dynamic
//   entity refits every frame (linear in their triangle count), top level rebuild per frame.
// * Memory: 48 bytes per triangle + 32 per node on the GPU (a 300k triangle map is about 25 MB),
//   probe atlases for 3 cascades of 16x16x8 probes about 5 MB, ray buffer 64 rays x 2048 probes x 16 B.
// * GPU: shadows trace r_rtShadowSamples rays per lit pixel and light; GI traces
//   rays x probes of one cascade per frame (64 x 2048 = 131k rays with the defaults) plus one
//   extra geometry pass; reflections one ray per glossy pixel. Software traversal is several times
//   slower than RT cores, so keep the sample counts low on weak GPUs.

#include "sys/platform.h"
#include "idlib/containers/HashIndex.h"

#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer
#include "renderer/RenderWorld_local.h"
#include "renderer/tr_postprocess.h"
// Code Modification - RT GPU Refit: shared compute entry points for the BVH refit pass.
#include "renderer/tr_gpucompute.h"
// End of Code Modification - RT GPU Refit
#include "renderer/VirtualTexture.h"	// Code Modification - Virtual Texturing PBR

// GL 4.3 enums, in case the GL headers are older
#ifndef GL_COMPUTE_SHADER
#define GL_COMPUTE_SHADER					0x91B9
#endif
#ifndef GL_SHADER_STORAGE_BUFFER
#define GL_SHADER_STORAGE_BUFFER			0x90D2
#endif
#ifndef GL_SHADER_STORAGE_BARRIER_BIT
#define GL_SHADER_STORAGE_BARRIER_BIT		0x00002000
#endif
#ifndef GL_SHADER_IMAGE_ACCESS_BARRIER_BIT
#define GL_SHADER_IMAGE_ACCESS_BARRIER_BIT	0x00000020
#endif
#ifndef GL_TEXTURE_FETCH_BARRIER_BIT
#define GL_TEXTURE_FETCH_BARRIER_BIT		0x00000008
#endif
#ifndef GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS
#define GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS	0x90DA
#endif
#ifndef GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS
#define GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS	0x90DB
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F							0x881A
#endif
#ifndef GL_RG16F
#define GL_RG16F							0x822F
#endif
#ifndef GL_RG
#define GL_RG								0x8227
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT						0x140B
#endif
#ifndef GL_READ_WRITE
#define GL_READ_WRITE						0x88BA
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW						0x88E8
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS					0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS						0x8B82
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER					0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER					0x8B30
#endif
#ifndef GL_MAJOR_VERSION
#define GL_MAJOR_VERSION					0x821B
#endif
#ifndef GL_MINOR_VERSION
#define GL_MINOR_VERSION					0x821C
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL				0x813D
#endif

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_rayTracing( "r_rayTracing", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Master switch for ray traced shadows / GI / reflections (needs OpenGL 4.3). 0 = original renderer, nothing is allocated" );
idCVar r_rtShadows( "r_rtShadows", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray traced shadows for shadowed lights instead of stencil shadow volumes / shadow maps (needs r_rayTracing 1)" );
idCVar r_rtShadowSamples( "r_rtShadowSamples", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced shadows: rays per pixel and light (more = smoother soft shadows, linear cost)", 1, 16 );
idCVar r_rtShadowSoftness( "r_rtShadowSoftness", "4", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced shadows: radius of the light source in world units (0 = hard shadows)" );
idCVar r_rtShadowBias( "r_rtShadowBias", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced shadows / hits: offset of ray origins along the surface normal, in world units" );
idCVar r_rtGI( "r_rtGI", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray traced global illumination from irradiance probe cascades around the camera (needs r_rayTracing 1)" );
idCVar r_rtgiScale( "r_rtgiScale", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: strength of the indirect light added to surfaces" );
idCVar r_rtgiRays( "r_rtgiRays", "64", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced GI: rays per probe update (rounded up to a multiple of 64 work items)", 16, 256 );
idCVar r_rtgiCascades( "r_rtgiCascades", "3", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced GI: number of probe cascades, each twice as coarse as the previous one", 1, 4 );
idCVar r_rtgiProbeSpacing( "r_rtgiProbeSpacing", "48", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: distance between the probes of the finest cascade, in world units" );
idCVar r_rtgiGridX( "r_rtgiGridX", "16", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced GI: probes per cascade along x", 4, 32 );
idCVar r_rtgiGridY( "r_rtgiGridY", "16", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced GI: probes per cascade along y", 4, 32 );
idCVar r_rtgiGridZ( "r_rtgiGridZ", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray traced GI: probes per cascade along z (up)", 4, 32 );
idCVar r_rtgiHysteresis( "r_rtgiHysteresis", "0.95", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: how much of the previous probe value is kept per update (higher = smoother, slower to react)", 0.0f, 0.999f );
idCVar r_rtgiBounce( "r_rtgiBounce", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: scale of the previous probe light at ray hits (0 = one bounce only)" );
idCVar r_rtgiEmissive( "r_rtgiEmissive", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI / reflections: scale of the light emitted by self lit (additive) material stages" );
idCVar r_rtgiAmbientLights( "r_rtgiAmbientLights", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray traced GI: 0 = skip the map's ambient lights (the GI replaces their flat fill light), 1 = keep them" );
idCVar r_rtgiNormalBias( "r_rtgiNormalBias", "0.2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: probe lookup offset along the normal, in units of the probe spacing" );
idCVar r_rtgiViewBias( "r_rtgiViewBias", "0.1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced GI: probe lookup offset towards the viewer, in units of the probe spacing" );
idCVar r_rtgiSkyColor( "r_rtgiSkyColor", "0 0 0", CVAR_RENDERER | CVAR_ARCHIVE, "Ray traced GI / reflections: radiance of rays that leave the map (r g b)" );
idCVar r_rtgiUpdateAll( "r_rtgiUpdateAll", "0", CVAR_RENDERER | CVAR_BOOL, "Ray traced GI: re-trace every cascade every frame instead of one cascade per frame" );
idCVar r_rtReflections( "r_rtReflections", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray traced reflections on surfaces with a bright specular map (needs r_rayTracing 1)" );
idCVar r_rtReflectionScale( "r_rtReflectionScale", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced reflections: strength" );
idCVar r_rtReflectionThreshold( "r_rtReflectionThreshold", "0.15", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced reflections: minimum specular map luminance that traces a reflection ray" );
idCVar r_rtReflectionDistance( "r_rtReflectionDistance", "2048", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced reflections: maximum ray length in world units" );
idCVar r_rtReflectionRoughness( "r_rtReflectionRoughness", "0.3", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray traced reflections: spread of the reflection lobe for dull specular maps (0 = mirror)" );
idCVar r_rtReflectionLights( "r_rtReflectionLights", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray traced reflections / GI: light ray hits with the direct lights (one shadow ray each); 0 = probes only (faster)" );
idCVar r_rtSceneRadius( "r_rtSceneRadius", "4096", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Ray tracing: entities and lights within this distance of the view are put into the scene (the map itself always is)" );
idCVar r_rtMaxLights( "r_rtMaxLights", "64", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray tracing: nearest lights used to shade ray hits", 0, 512 );
idCVar r_rtRefitFrames( "r_rtRefitFrames", "30", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Ray tracing: dynamic models refit their BVH and rebuild it every N frames (1 = rebuild every frame)", 1, 1000 );
// Code Modification - RT GPU Refit: refit the BVHs of animated models in compute passes, reading the
// vertexes the renderer already put into the vertex cache (also GPU skinned ones).
idCVar r_rtGpuRefit( "r_rtGpuRefit", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Ray tracing: refit the BVHs of animated models in a compute pass instead of on the CPU (full rebuilds stay on the CPU); 0 = original CPU refit" );
// End of Code Modification - RT GPU Refit
idCVar r_rtDebug( "r_rtDebug", "0", CVAR_RENDERER | CVAR_INTEGER, "Ray tracing debug: 1 = print scene statistics every second, 2 = GI with white albedo", 0, 2 );

/*
=================================================================================

GL entry points (own rt prefix, like the other GLSL users in this renderer, so this file can be
enabled and disabled on its own)

=================================================================================
*/

typedef GLuint	( APIENTRYP rtCreateShader_t )( GLenum type );
typedef void	( APIENTRYP rtDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP rtShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP rtCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP rtGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP rtGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP rtCreateProgram_t )( void );
typedef void	( APIENTRYP rtDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP rtAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP rtBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP rtLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP rtGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP rtGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP rtUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP rtGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP rtUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP rtUniform1ui_t )( GLint location, GLuint v0 );
typedef void	( APIENTRYP rtUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP rtUniform2f_t )( GLint location, GLfloat v0, GLfloat v1 );
typedef void	( APIENTRYP rtUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP rtUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP rtUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP rtUniform4iv_t )( GLint location, GLsizei count, const GLint *value );
typedef void	( APIENTRYP rtUniformMatrix3fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );
typedef void	( APIENTRYP rtGenBuffers_t )( GLsizei n, GLuint *buffers );
typedef void	( APIENTRYP rtDeleteBuffers_t )( GLsizei n, const GLuint *buffers );
typedef void	( APIENTRYP rtBindBuffer_t )( GLenum target, GLuint buffer );
typedef void	( APIENTRYP rtBufferData_t )( GLenum target, ptrdiff_t size, const void *data, GLenum usage );
typedef void	( APIENTRYP rtBufferSubData_t )( GLenum target, ptrdiff_t offset, ptrdiff_t size, const void *data );
typedef void	( APIENTRYP rtBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void	( APIENTRYP rtDispatchCompute_t )( GLuint x, GLuint y, GLuint z );
typedef void	( APIENTRYP rtMemoryBarrier_t )( GLbitfield barriers );
typedef void	( APIENTRYP rtBindImageTexture_t )( GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format );

static struct rtGL_t {
	rtCreateShader_t		CreateShader;
	rtDeleteShader_t		DeleteShader;
	rtShaderSource_t		ShaderSource;
	rtCompileShader_t		CompileShader;
	rtGetShaderiv_t			GetShaderiv;
	rtGetShaderInfoLog_t	GetShaderInfoLog;
	rtCreateProgram_t		CreateProgram;
	rtDeleteProgram_t		DeleteProgram;
	rtAttachShader_t		AttachShader;
	rtBindAttribLocation_t	BindAttribLocation;
	rtLinkProgram_t			LinkProgram;
	rtGetProgramiv_t		GetProgramiv;
	rtGetProgramInfoLog_t	GetProgramInfoLog;
	rtUseProgram_t			UseProgram;
	rtGetUniformLocation_t	GetUniformLocation;
	rtUniform1i_t			Uniform1i;
	rtUniform1ui_t			Uniform1ui;
	rtUniform1f_t			Uniform1f;
	rtUniform2f_t			Uniform2f;
	rtUniform3f_t			Uniform3f;
	rtUniform4f_t			Uniform4f;
	rtUniform4fv_t			Uniform4fv;
	rtUniform4iv_t			Uniform4iv;
	rtUniformMatrix3fv_t	UniformMatrix3fv;
	rtGenBuffers_t			GenBuffers;
	rtDeleteBuffers_t		DeleteBuffers;
	rtBindBuffer_t			BindBuffer;
	rtBufferData_t			BufferData;
	rtBufferSubData_t		BufferSubData;
	rtBindBufferBase_t		BindBufferBase;
	rtDispatchCompute_t		DispatchCompute;
	rtMemoryBarrier_t		MemoryBarrier;
	rtBindImageTexture_t	BindImageTexture;
} rtgl;

/*
=================================================================================

GLSL

=================================================================================
*/

// GLSL 4.30 (compatibility profile, for ftransform() and the fixed function matrices).
static const char *rtGlslHeader = "#version 430 compatibility\n";

// shared by every ray tracing shader: scene buffers, BVH traversal, light and probe lookups
static const char *rtGlslCommon =
	"// scene buffers, filled by tr_raytrace.cpp; the std430 struct layouts match rtNode_t, rtTri_t and\n"
	"// rtInstanceGPU_t there (integers are declared as integers, never reinterpreted float bits)\n"
	"struct RtNode {\n"
	"\tvec3\tbmin;\n"
	"\tint\t\tleftFirst;\t// interior: first of two children, leaf: first primitive\n"
	"\tvec3\tbmax;\n"
	"\tint\t\tcount;\t\t// 0 = interior node\n"
	"};\n"
	"struct RtTri {\n"
	"\tvec3\tv0;\n"
	"\tint\t\tmaterial;\n"
	"\tvec3\tv1;\n"
	"\tuint\tflags;\n"
	"\tvec3\tv2;\n"
	"\tuint\tpad;\n"
	"};\n"
	"struct RtInstance {\n"
	"\tvec4\trow0;\t\t// world to object rows\n"
	"\tvec4\trow1;\n"
	"\tvec4\trow2;\n"
	"\tuvec4\tinfo;\t\t// node base, triangle base, and mask, or mask\n"
	"};\n"
	"layout( std430, binding = 0 ) readonly buffer RtBlasNodes { RtNode rtBlasNodes[]; };\n"
	"layout( std430, binding = 1 ) readonly buffer RtTris { RtTri rtTris[]; };\n"
	"layout( std430, binding = 2 ) readonly buffer RtInstances { RtInstance rtInstances[]; };\n"
	"layout( std430, binding = 3 ) readonly buffer RtTlasNodes { RtNode rtTlasNodes[]; };\t// leaves index instances\n"
	"layout( std430, binding = 4 ) readonly buffer RtMaterials { vec4 rtMaterials[]; };\t// 2 per material: albedo, emissive\n"
	"layout( std430, binding = 5 ) readonly buffer RtLights { vec4 rtLights[]; };\t\t\t// 8 per light\n"
	"\n"
	"uniform int u_numLights;\n"
	"uniform int u_numInstances;\n"
	"\n"
	"const uint RT_CASTS_SHADOW = 1u;\n"
	"const uint RT_VISIBLE = 2u;\n"
	"const uint RT_NOSELFSHADOW = 4u;\n"
	"const uint RT_TWOSIDED = 8u;\n"
	"\n"
	"const float RT_INF = 1e30;\n"
	"\n"
	"struct RtHit {\n"
	"\tfloat\tt;\n"
	"\tint\t\ttri;\t\t// absolute triangle index, -1 = no hit\n"
	"\tint\t\tinst;\n"
	"\tvec2\tbary;\n"
	"};\n"
	"\n"
	"vec3 RtSafeInverse( vec3 d ) {\n"
	"\tvec3 a = max( abs( d ), vec3( 1e-9 ) );\n"
	"\treturn vec3( d.x < 0.0 ? -1.0 : 1.0, d.y < 0.0 ? -1.0 : 1.0, d.z < 0.0 ? -1.0 : 1.0 ) / a;\n"
	"}\n"
	"\n"
	"float RtBox( vec3 o, vec3 invD, vec3 bmin, vec3 bmax, float tmax ) {\n"
	"\tvec3 t0 = ( bmin - o ) * invD;\n"
	"\tvec3 t1 = ( bmax - o ) * invD;\n"
	"\tvec3 tn = min( t0, t1 );\n"
	"\tvec3 tf = max( t0, t1 );\n"
	"\tfloat a = max( max( tn.x, tn.y ), max( tn.z, 0.0 ) );\n"
	"\tfloat b = min( min( tf.x, tf.y ), min( tf.z, tmax ) );\n"
	"\treturn a <= b ? a : RT_INF;\n"
	"}\n"
	"\n"
	"// mask = flags a triangle needs, reject = flags that make a triangle invisible to this ray\n"
	"bool RtTraceBlas( vec3 o, vec3 d, int nodeBase, int triBase, uint andMask, uint orMask, uint mask, uint reject,\n"
	"\t\t\t\t  bool anyHit, int inst, inout RtHit hit ) {\n"
	"\tvec3 invD = RtSafeInverse( d );\n"
	"\tint stack[32];\n"
	"\tint sp = 0;\n"
	"\tint node = 0;\n"
	"\tfor ( int iter = 0; iter < 4096; iter++ ) {\n"
	"\t\tint leftFirst = rtBlasNodes[nodeBase + node].leftFirst;\n"
	"\t\tint count = rtBlasNodes[nodeBase + node].count;\n"
	"\t\tif ( count > 0 ) {\n"
	"\t\t\tfor ( int i = 0; i < count; i++ ) {\n"
	"\t\t\t\tint tri = triBase + leftFirst + i;\n"
	"\t\t\t\tvec3 v0 = rtTris[tri].v0;\n"
	"\t\t\t\tvec3 v1 = rtTris[tri].v1;\n"
	"\t\t\t\tvec3 v2 = rtTris[tri].v2;\n"
	"\t\t\t\tuint flags = ( rtTris[tri].flags & andMask ) | orMask;\n"
	"\t\t\t\tif ( ( flags & mask ) != mask || ( flags & reject ) != 0u ) {\n"
	"\t\t\t\t\tcontinue;\n"
	"\t\t\t\t}\n"
	"\t\t\t\t// Moller-Trumbore, both sides\n"
	"\t\t\t\tvec3 e1 = v1 - v0;\n"
	"\t\t\t\tvec3 e2 = v2 - v0;\n"
	"\t\t\t\tvec3 p = cross( d, e2 );\n"
	"\t\t\t\tfloat det = dot( e1, p );\n"
	"\t\t\t\tif ( abs( det ) < 1e-12 ) {\n"
	"\t\t\t\t\tcontinue;\n"
	"\t\t\t\t}\n"
	"\t\t\t\tfloat inv = 1.0 / det;\n"
	"\t\t\t\tvec3 s = o - v0;\n"
	"\t\t\t\tfloat u = dot( s, p ) * inv;\n"
	"\t\t\t\tif ( u < 0.0 || u > 1.0 ) {\n"
	"\t\t\t\t\tcontinue;\n"
	"\t\t\t\t}\n"
	"\t\t\t\tvec3 q = cross( s, e1 );\n"
	"\t\t\t\tfloat v = dot( d, q ) * inv;\n"
	"\t\t\t\tif ( v < 0.0 || u + v > 1.0 ) {\n"
	"\t\t\t\t\tcontinue;\n"
	"\t\t\t\t}\n"
	"\t\t\t\tfloat t = dot( e2, q ) * inv;\n"
	"\t\t\t\tif ( t > 0.0 && t < hit.t ) {\n"
	"\t\t\t\t\thit.t = t;\n"
	"\t\t\t\t\thit.tri = tri;\n"
	"\t\t\t\t\thit.inst = inst;\n"
	"\t\t\t\t\thit.bary = vec2( u, v );\n"
	"\t\t\t\t\tif ( anyHit ) {\n"
	"\t\t\t\t\t\treturn true;\n"
	"\t\t\t\t\t}\n"
	"\t\t\t\t}\n"
	"\t\t\t}\n"
	"\t\t} else {\n"
	"\t\t\tint c0 = leftFirst;\n"
	"\t\t\tint c1 = leftFirst + 1;\n"
	"\t\t\tfloat d0 = RtBox( o, invD, rtBlasNodes[nodeBase + c0].bmin, rtBlasNodes[nodeBase + c0].bmax, hit.t );\n"
	"\t\t\tfloat d1 = RtBox( o, invD, rtBlasNodes[nodeBase + c1].bmin, rtBlasNodes[nodeBase + c1].bmax, hit.t );\n"
	"\t\t\tif ( d1 < d0 ) {\n"
	"\t\t\t\tint tc = c0; c0 = c1; c1 = tc;\n"
	"\t\t\t\tfloat td = d0; d0 = d1; d1 = td;\n"
	"\t\t\t}\n"
	"\t\t\tif ( d0 < RT_INF ) {\n"
	"\t\t\t\tif ( d1 < RT_INF && sp < 32 ) {\n"
	"\t\t\t\t\tstack[sp++] = c1;\n"
	"\t\t\t\t}\n"
	"\t\t\t\tnode = c0;\n"
	"\t\t\t\tcontinue;\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t\tif ( sp == 0 ) {\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t\tnode = stack[--sp];\n"
	"\t}\n"
	"\treturn false;\n"
	"}\n"
	"\n"
	"// two level traversal; the instance leaves transform the ray into object space without normalizing\n"
	"// the direction, so t stays a world space distance\n"
	"bool RtTrace( vec3 o, vec3 d, float tmax, uint mask, uint reject, bool anyHit, out RtHit hit ) {\n"
	"\thit.t = tmax;\n"
	"\thit.tri = -1;\n"
	"\thit.inst = -1;\n"
	"\thit.bary = vec2( 0.0 );\n"
	"\tif ( u_numInstances <= 0 ) {\n"
	"\t\treturn false;\n"
	"\t}\n"
	"\tvec3 invD = RtSafeInverse( d );\n"
	"\tint stack[32];\n"
	"\tint sp = 0;\n"
	"\tint node = 0;\n"
	"\tif ( RtBox( o, invD, rtTlasNodes[0].bmin, rtTlasNodes[0].bmax, tmax ) >= RT_INF ) {\n"
	"\t\treturn false;\n"
	"\t}\n"
	"\tfor ( int iter = 0; iter < 2048; iter++ ) {\n"
	"\t\tint leftFirst = rtTlasNodes[node].leftFirst;\n"
	"\t\tint count = rtTlasNodes[node].count;\n"
	"\t\tif ( count > 0 ) {\n"
	"\t\t\tfor ( int i = 0; i < count; i++ ) {\n"
	"\t\t\t\tint inst = leftFirst + i;\n"
	"\t\t\t\tvec4 r0 = rtInstances[inst].row0;\n"
	"\t\t\t\tvec4 r1 = rtInstances[inst].row1;\n"
	"\t\t\t\tvec4 r2 = rtInstances[inst].row2;\n"
	"\t\t\t\tuvec4 info = rtInstances[inst].info;\n"
	"\t\t\t\tvec3 lo = vec3( dot( r0, vec4( o, 1.0 ) ), dot( r1, vec4( o, 1.0 ) ), dot( r2, vec4( o, 1.0 ) ) );\n"
	"\t\t\t\tvec3 ld = vec3( dot( r0.xyz, d ), dot( r1.xyz, d ), dot( r2.xyz, d ) );\n"
	"\t\t\t\tif ( RtTraceBlas( lo, ld, int( info.x ), int( info.y ), info.z, info.w, mask, reject, anyHit, inst, hit ) ) {\n"
	"\t\t\t\t\treturn true;\n"
	"\t\t\t\t}\n"
	"\t\t\t}\n"
	"\t\t} else {\n"
	"\t\t\tint c0 = leftFirst;\n"
	"\t\t\tint c1 = leftFirst + 1;\n"
	"\t\t\tfloat d0 = RtBox( o, invD, rtTlasNodes[c0].bmin, rtTlasNodes[c0].bmax, hit.t );\n"
	"\t\t\tfloat d1 = RtBox( o, invD, rtTlasNodes[c1].bmin, rtTlasNodes[c1].bmax, hit.t );\n"
	"\t\t\tif ( d1 < d0 ) {\n"
	"\t\t\t\tint tc = c0; c0 = c1; c1 = tc;\n"
	"\t\t\t\tfloat td = d0; d0 = d1; d1 = td;\n"
	"\t\t\t}\n"
	"\t\t\tif ( d0 < RT_INF ) {\n"
	"\t\t\t\tif ( d1 < RT_INF && sp < 32 ) {\n"
	"\t\t\t\t\tstack[sp++] = c1;\n"
	"\t\t\t\t}\n"
	"\t\t\t\tnode = c0;\n"
	"\t\t\t\tcontinue;\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t\tif ( sp == 0 ) {\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t\tnode = stack[--sp];\n"
	"\t}\n"
	"\treturn hit.tri >= 0;\n"
	"}\n"
	"\n"
	"bool RtOccluded( vec3 o, vec3 d, float tmax, uint reject ) {\n"
	"\tRtHit h;\n"
	"\treturn RtTrace( o, d, tmax, RT_CASTS_SHADOW, reject, true, h );\n"
	"}\n"
	"\n"
	"// world space normal of the hit triangle, facing the ray\n"
	"vec3 RtHitNormal( RtHit hit, vec3 d, out bool backFace ) {\n"
	"\tvec3 v0 = rtTris[hit.tri].v0;\n"
	"\tvec3 v1 = rtTris[hit.tri].v1;\n"
	"\tvec3 v2 = rtTris[hit.tri].v2;\n"
	"\tvec3 n = cross( v1 - v0, v2 - v0 );\n"
	"\t// object to world for normals is the transpose of the world to object rows\n"
	"\tvec3 r0 = rtInstances[hit.inst].row0.xyz;\n"
	"\tvec3 r1 = rtInstances[hit.inst].row1.xyz;\n"
	"\tvec3 r2 = rtInstances[hit.inst].row2.xyz;\n"
	"\tvec3 wn = normalize( n.x * r0 + n.y * r1 + n.z * r2 );\n"
	"\t// the engine's face planes use ( v2 - v0 ) x ( v1 - v0 ) (R_DeriveFacePlanes), so the front side\n"
	"\t// normal is -wn: the ray sees the front when it travels along wn\n"
	"\tbackFace = dot( wn, d ) < 0.0;\n"
	"\treturn dot( wn, d ) > 0.0 ? -wn : wn;\n"
	"}\n"
	"\n"
	"int RtHitMaterial( RtHit hit ) {\n"
	"\treturn rtTris[hit.tri].material;\n"
	"}\n"
	"\n"
	"uint RtHitFlags( RtHit hit ) {\n"
	"\treturn rtTris[hit.tri].flags;\n"
	"}\n"
	"\n"
	"// direct light of the gathered lights, same terms as the interaction shader without the light\n"
	"// images: lights are approximated by their average image color and an analytic falloff\n"
	"vec3 RtDirectLight( vec3 P, vec3 N, bool shadows, float bias ) {\n"
	"\tvec3 sum = vec3( 0.0 );\n"
	"\tvec4 Pw = vec4( P, 1.0 );\n"
	"\tfor ( int l = 0; l < u_numLights; l++ ) {\n"
	"\t\tint base = l * 8;\n"
	"\t\tvec4 bmin = rtLights[base + 6];\n"
	"\t\tvec4 bmax = rtLights[base + 7];\n"
	"\t\tif ( any( lessThan( P, bmin.xyz ) ) || any( greaterThan( P, bmax.xyz ) ) ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tvec4 origin = rtLights[base];\n"
	"\t\tvec4 color = rtLights[base + 1];\n"
	"\t\tfloat s = dot( Pw, rtLights[base + 2] );\n"
	"\t\tfloat t = dot( Pw, rtLights[base + 3] );\n"
	"\t\tfloat q = dot( Pw, rtLights[base + 4] );\n"
	"\t\tfloat f = dot( Pw, rtLights[base + 5] );\n"
	"\t\tif ( q <= 0.0 || f < 0.0 || f > 1.0 ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tvec2 st = vec2( s, t ) / q;\n"
	"\t\tif ( st.x < 0.0 || st.x > 1.0 || st.y < 0.0 || st.y > 1.0 ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tfloat atten;\n"
	"\t\tif ( bmin.w > 0.5 ) {\n"
	"\t\t\t// point light: spherical falloff inside the light box\n"
	"\t\t\tatten = clamp( 1.0 - length( vec3( st, f ) * 2.0 - 1.0 ), 0.0, 1.0 );\n"
	"\t\t} else {\n"
	"\t\t\t// projected light: radial falloff across the projection, fading towards the far end\n"
	"\t\t\tatten = clamp( 1.0 - length( st * 2.0 - 1.0 ), 0.0, 1.0 ) * sqrt( clamp( 1.0 - f, 0.0, 1.0 ) );\n"
	"\t\t}\n"
	"\t\tif ( atten <= 0.0 ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tif ( origin.w > 0.5 ) {\n"
	"\t\t\t// ambient light: no direction, no shadows\n"
	"\t\t\tsum += color.rgb * atten;\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tvec3 L = origin.xyz - P;\n"
	"\t\tfloat dist = length( L );\n"
	"\t\tL /= max( dist, 1e-4 );\n"
	"\t\tfloat NdotL = dot( N, L );\n"
	"\t\tif ( NdotL <= 0.0 ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tif ( shadows && color.w > 0.5 && RtOccluded( P + N * bias, L, dist - bias, 0u ) ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tsum += color.rgb * ( atten * NdotL );\n"
	"\t}\n"
	"\treturn sum;\n"
	"}\n"
	"\n"
	"// ---------------------------------------------------------------------------------------------\n"
	"// irradiance probe cascades (DDGI style octahedral irradiance + visibility per probe)\n"
	"\n"
	"uniform ivec4 u_probeGrid;\t\t\t// probes per cascade x, y, z, number of cascades\n"
	"uniform vec4 u_probeSpacing;\t\t// spacing of cascade 0..3\n"
	"uniform ivec4 u_probeBase[4];\t\t// world probe coordinate of the grid corner of each cascade\n"
	"uniform vec4 u_probeAtlas;\t\t\t// 1 / irradiance atlas width, height, 1 / depth atlas width, height\n"
	"uniform vec4 u_probeParms;\t\t\t// x = normal bias, y = view bias, z = enabled, w = chebyshev exponent\n"
	"uniform sampler2D u_probeIrradiance;\n"
	"uniform sampler2D u_probeDepth;\n"
	"\n"
	"layout( std430, binding = 7 ) buffer RtProbeState { ivec4 rtProbeState[]; };\t// world coordinate, update count\n"
	"\n"
	"vec2 RtOctEncode( vec3 n ) {\n"
	"\tn /= ( abs( n.x ) + abs( n.y ) + abs( n.z ) );\n"
	"\tvec2 e = n.xy;\n"
	"\tif ( n.z < 0.0 ) {\n"
	"\t\te = ( 1.0 - abs( n.yx ) ) * vec2( n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0 );\n"
	"\t}\n"
	"\treturn e;\n"
	"}\n"
	"\n"
	"vec3 RtOctDecode( vec2 e ) {\n"
	"\tvec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );\n"
	"\tif ( n.z < 0.0 ) {\n"
	"\t\tn.xy = ( 1.0 - abs( n.yx ) ) * vec2( n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0 );\n"
	"\t}\n"
	"\treturn normalize( n );\n"
	"}\n"
	"\n"
	"ivec3 RtPositiveMod( ivec3 a, ivec3 b ) {\n"
	"\treturn ( ( a % b ) + b ) % b;\n"
	"}\n"
	"\n"
	"// storage slot of a world probe coordinate (the grids scroll toroidally with the camera)\n"
	"int RtProbeIndex( int cascade, ivec3 worldCoord ) {\n"
	"\tivec3 s = RtPositiveMod( worldCoord, u_probeGrid.xyz );\n"
	"\treturn ( ( cascade * u_probeGrid.z + s.z ) * u_probeGrid.y + s.y ) * u_probeGrid.x + s.x;\n"
	"}\n"
	"\n"
	"ivec2 RtProbeTile( int cascade, ivec3 worldCoord ) {\n"
	"\tivec3 s = RtPositiveMod( worldCoord, u_probeGrid.xyz );\n"
	"\treturn ivec2( s.x + s.y * u_probeGrid.x, s.z + cascade * u_probeGrid.z );\n"
	"}\n"
	"\n"
	"vec3 RtProbeIrradianceTexel( ivec2 tile, vec3 dir ) {\n"
	"\tvec2 uv = ( vec2( tile * 8 ) + 1.0 + ( RtOctEncode( dir ) * 0.5 + 0.5 ) * 6.0 ) * u_probeAtlas.xy;\n"
	"\treturn textureLod( u_probeIrradiance, uv, 0.0 ).rgb;\n"
	"}\n"
	"\n"
	"vec2 RtProbeDepthTexel( ivec2 tile, vec3 dir ) {\n"
	"\tvec2 uv = ( vec2( tile * 16 ) + 1.0 + ( RtOctEncode( dir ) * 0.5 + 0.5 ) * 14.0 ) * u_probeAtlas.zw;\n"
	"\treturn textureLod( u_probeDepth, uv, 0.0 ).rg;\n"
	"}\n"
	"\n"
	"// diffuse irradiance (cosine weighted average radiance) at P for normal N, V = towards the viewer\n"
	"vec3 RtSampleIrradiance( vec3 P, vec3 N, vec3 V ) {\n"
	"\tif ( u_probeParms.z < 0.5 ) {\n"
	"\t\treturn vec3( 0.0 );\n"
	"\t}\n"
	"\t// finest cascade that has a full cell of probes around P\n"
	"\tint cascade = -1;\n"
	"\tvec3 local = vec3( 0.0 );\n"
	"\tfor ( int c = 0; c < 4; c++ ) {\n"
	"\t\tif ( c >= u_probeGrid.w ) {\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t\tlocal = P / u_probeSpacing[c] - vec3( u_probeBase[c].xyz );\n"
	"\t\tif ( all( greaterThanEqual( local, vec3( 0.5 ) ) ) && all( lessThan( local, vec3( u_probeGrid.xyz ) - 1.5 ) ) ) {\n"
	"\t\t\tcascade = c;\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t}\n"
	"\tif ( cascade < 0 ) {\n"
	"\t\treturn vec3( 0.0 );\n"
	"\t}\n"
	"\tfloat spacing = u_probeSpacing[cascade];\n"
	"\tvec3 biased = P + ( N * u_probeParms.x + V * u_probeParms.y ) * spacing;\n"
	"\tvec3 biasedLocal = biased / spacing - vec3( u_probeBase[cascade].xyz );\n"
	"\tivec3 baseLocal = ivec3( floor( biasedLocal ) );\n"
	"\tvec3 alpha = clamp( biasedLocal - vec3( baseLocal ), 0.0, 1.0 );\n"
	"\n"
	"\tvec3 sum = vec3( 0.0 );\n"
	"\tfloat weightSum = 0.0;\n"
	"\tfor ( int i = 0; i < 8; i++ ) {\n"
	"\t\tivec3 offset = ivec3( i & 1, ( i >> 1 ) & 1, ( i >> 2 ) & 1 );\n"
	"\t\tivec3 lc = clamp( baseLocal + offset, ivec3( 0 ), u_probeGrid.xyz - 1 );\n"
	"\t\tivec3 wc = lc + u_probeBase[cascade].xyz;\n"
	"\t\tivec4 state = rtProbeState[RtProbeIndex( cascade, wc )];\n"
	"\t\tif ( state.w <= 0 || state.xyz != wc ) {\n"
	"\t\t\tcontinue;\t// not traced yet since the grid scrolled over it\n"
	"\t\t}\n"
	"\t\tvec3 probePos = vec3( wc ) * spacing;\n"
	"\t\tvec3 dirToProbe = normalize( probePos - P );\n"
	"\t\tvec3 tri = mix( 1.0 - alpha, alpha, vec3( offset ) );\n"
	"\t\tfloat w = tri.x * tri.y * tri.z;\n"
	"\t\t// smooth backface test\n"
	"\t\tfloat wrap = ( dot( dirToProbe, N ) + 1.0 ) * 0.5;\n"
	"\t\tw *= wrap * wrap + 0.2;\n"
	"\t\t// chebyshev visibility\n"
	"\t\tvec3 probeToBiased = biased - probePos;\n"
	"\t\tfloat dist = length( probeToBiased );\n"
	"\t\tivec2 tile = RtProbeTile( cascade, wc );\n"
	"\t\tvec2 moments = RtProbeDepthTexel( tile, probeToBiased / max( dist, 1e-4 ) );\n"
	"\t\tfloat mean = moments.x;\n"
	"\t\tfloat variance = abs( moments.y - mean * mean );\n"
	"\t\tfloat cheb = 1.0;\n"
	"\t\tif ( dist > mean ) {\n"
	"\t\t\tfloat d = dist - mean;\n"
	"\t\t\tcheb = variance / ( variance + d * d );\n"
	"\t\t\tcheb = pow( max( cheb, 0.0 ), u_probeParms.w );\n"
	"\t\t}\n"
	"\t\tw *= max( 0.05, cheb );\n"
	"\t\tw = max( w, 1e-6 );\n"
	"\t\t// crush tiny weights to reduce light leaking\n"
	"\t\tif ( w < 0.2 ) {\n"
	"\t\t\tw *= w * w / ( 0.2 * 0.2 );\n"
	"\t\t}\n"
	"\t\tsum += w * RtProbeIrradianceTexel( tile, N );\n"
	"\t\tweightSum += w;\n"
	"\t}\n"
	"\treturn weightSum > 0.0 ? sum / weightSum : vec3( 0.0 );\n"
	"}\n"
	"\n"
	"// outgoing radiance of a ray hit: albedo times (direct + indirect from the probes) plus emission\n"
	"uniform vec4 u_hitParms;\t// x = bounce scale, y = emissive scale, z = shadow bias, w = 1 to evaluate direct light with shadow rays\n"
	"uniform vec3 u_skyColor;\n"
	"\n"
	"vec3 RtShadeHit( RtHit hit, vec3 o, vec3 d ) {\n"
	"\tif ( hit.tri < 0 ) {\n"
	"\t\treturn u_skyColor;\n"
	"\t}\n"
	"\tbool backFace;\n"
	"\tvec3 N = RtHitNormal( hit, d, backFace );\n"
	"\tvec3 P = o + d * hit.t;\n"
	"\tint m = RtHitMaterial( hit );\n"
	"\tvec3 albedo = rtMaterials[m * 2].rgb;\n"
	"\tvec3 emissive = rtMaterials[m * 2 + 1].rgb;\n"
	"\tvec3 light = vec3( 0.0 );\n"
	"\tif ( u_hitParms.w > 0.5 ) {\n"
	"\t\tlight += RtDirectLight( P, N, true, u_hitParms.z );\n"
	"\t}\n"
	"\tlight += RtSampleIrradiance( P, N, -d ) * u_hitParms.x;\n"
	"\treturn albedo * light + emissive * u_hitParms.y;\n"
	"}\n";

// vertex shader of the geometry passes (shadow mask, indirect light)
static const char *rtGlslSurfaceVS =
	"// geometry passes over the view's surfaces (ray traced shadow mask, indirect light apply).\n"
	"// ftransform() gives the exact depth of the depth fill pass, so the passes can test with EQUAL.\n"
	"uniform vec4 u_modelRows[3];\t\t// local to world, rows\n"
	"uniform vec4 u_diffuseMatrix[2];\t// texture matrix rows of the diffuse stage (R_SetDrawInteraction)\n"
	"uniform vec4 u_bumpMatrix[2];\n"
	"uniform vec4 u_specularMatrix[2];\n"
	"uniform vec2 u_vertexColor;\t\t// modulate, add (SVC_IGNORE = 0, 1)\n"
	"in vec2 a_st;\n"
	"in vec3 a_tangent0;\n"
	"in vec3 a_tangent1;\n"
	"in vec3 a_normal;\n"
	"out vec3 v_worldPos;\n"
	"out vec3 v_normal;\n"
	"out vec3 v_tangent0;\n"
	"out vec3 v_tangent1;\n"
	"out vec2 v_diffuseUV;\n"
	"out vec2 v_bumpUV;\n"
	"out vec2 v_specularUV;\n"
	"out vec4 v_color;\n"
	"\n"
	"void main() {\n"
	"\tgl_Position = ftransform();\n"
	"\tvec4 pos = vec4( gl_Vertex.xyz, 1.0 );\n"
	"\tv_worldPos = vec3( dot( u_modelRows[0], pos ), dot( u_modelRows[1], pos ), dot( u_modelRows[2], pos ) );\n"
	"\tv_normal = vec3( dot( u_modelRows[0].xyz, a_normal ), dot( u_modelRows[1].xyz, a_normal ), dot( u_modelRows[2].xyz, a_normal ) );\n"
	"\tv_tangent0 = vec3( dot( u_modelRows[0].xyz, a_tangent0 ), dot( u_modelRows[1].xyz, a_tangent0 ), dot( u_modelRows[2].xyz, a_tangent0 ) );\n"
	"\tv_tangent1 = vec3( dot( u_modelRows[0].xyz, a_tangent1 ), dot( u_modelRows[1].xyz, a_tangent1 ), dot( u_modelRows[2].xyz, a_tangent1 ) );\n"
	"\tvec4 st = vec4( a_st, 0.0, 1.0 );\n"
	"\tv_diffuseUV = vec2( dot( st, u_diffuseMatrix[0] ), dot( st, u_diffuseMatrix[1] ) );\n"
	"\tv_bumpUV = vec2( dot( st, u_bumpMatrix[0] ), dot( st, u_bumpMatrix[1] ) );\n"
	"\tv_specularUV = vec2( dot( st, u_specularMatrix[0] ), dot( st, u_specularMatrix[1] ) );\n"
	"\tv_color = gl_Color * u_vertexColor.x + u_vertexColor.y;\n"
	"}\n";

// ray traced shadow mask of one light
static const char *rtGlslShadowFS =
	"// ray traced shadow term of one light, written into destination alpha like the shadow map mask\n"
	"uniform vec3 u_lightOrigin;\n"
	"uniform vec4 u_shadowParms;\t\t// x = samples, y = light radius (softness), z = bias, w = frame number\n"
	"uniform uint u_reject;\t\t\t// RT_NOSELFSHADOW while drawing the light's NOSELFSHADOW receivers\n"
	"in vec3 v_worldPos;\n"
	"in vec3 v_normal;\n"
	"layout( location = 0 ) out vec4 o_color;\n"
	"\n"
	"float InterleavedGradientNoise( vec2 p ) {\n"
	"\treturn fract( 52.9829189 * fract( dot( p, vec2( 0.06711056, 0.00583715 ) ) ) );\n"
	"}\n"
	"\n"
	"void main() {\n"
	"\tvec3 P = v_worldPos;\n"
	"\tvec3 toLight = u_lightOrigin - P;\n"
	"\tvec3 N = normalize( v_normal );\n"
	"\t// push the origin off the surface, towards the side that faces the light\n"
	"\tfloat side = dot( N, toLight ) >= 0.0 ? 1.0 : -1.0;\n"
	"\tvec3 origin = P + N * ( u_shadowParms.z * side );\n"
	"\n"
	"\tvec3 L = normalize( toLight );\n"
	"\tvec3 up = abs( L.z ) < 0.999 ? vec3( 0.0, 0.0, 1.0 ) : vec3( 1.0, 0.0, 0.0 );\n"
	"\tvec3 bx = normalize( cross( up, L ) );\n"
	"\tvec3 by = cross( L, bx );\n"
	"\n"
	"\tint samples = int( u_shadowParms.x );\n"
	"\tfloat angle = InterleavedGradientNoise( gl_FragCoord.xy + u_shadowParms.w * 5.588238 ) * 6.2831853;\n"
	"\tfloat lit = 0.0;\n"
	"\tfor ( int i = 0; i < 16; i++ ) {\n"
	"\t\tif ( i >= samples ) {\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t\t// Vogel disk over the light's area, rotated per pixel\n"
	"\t\tfloat r = sqrt( ( float( i ) + 0.5 ) / float( samples ) ) * u_shadowParms.y;\n"
	"\t\tfloat a = float( i ) * 2.3999632 + angle;\n"
	"\t\tvec3 target = u_lightOrigin + ( bx * cos( a ) + by * sin( a ) ) * ( samples > 1 || u_shadowParms.y > 0.0 ? r : 0.0 );\n"
	"\t\tvec3 dir = target - origin;\n"
	"\t\tfloat dist = length( dir );\n"
	"\t\tdir /= max( dist, 1e-4 );\n"
	"\t\tif ( !RtOccluded( origin, dir, dist - u_shadowParms.z, u_reject ) ) {\n"
	"\t\t\tlit += 1.0;\n"
	"\t\t}\n"
	"\t}\n"
	"\to_color = vec4( 0.0, 0.0, 0.0, lit / float( max( samples, 1 ) ) );\n"
	"}\n";

// probe GI + ray traced reflections, added to the opaque surfaces
static const char *rtGlslIndirectFS =
	"// adds probe GI and ray traced reflections to the opaque surfaces of the view (blend ONE, ONE)\n"
	"uniform sampler2D u_diffuseMap;\n"
	"uniform sampler2D u_bumpMap;\n"
	"uniform sampler2D u_specularMap;\n"
	"uniform sampler2D u_pbrMap;\t\t// Code Modification - PBR Materials: ORM map, diffuse texture space\n"
	"uniform vec4 u_pbr;\t\t\t\t// Code Modification - PBR Materials: x = PBR surface, y / z = roughness / metalness overrides (< 0 = map), w = max roughness\n"
	"uniform vec4 u_diffuseColor;\n"
	"uniform vec4 u_specularColor;\n"
	"uniform vec3 u_viewOrigin;\n"
	"uniform vec4 u_gammaBrightness;\t// xyz = brightness, w = 1 / gamma\n"
	"uniform vec4 u_options;\t\t\t// x = has bump map, y = GI scale (0 = off), z = reflection scale (0 = off), w = debug mode\n"
	"uniform vec4 u_reflectParms;\t// x = specular threshold, y = max distance, z = roughness, w = frame number\n"
	"uniform float u_gammaInShader;\n"
	"in vec3 v_worldPos;\n"
	"in vec3 v_normal;\n"
	"in vec3 v_tangent0;\n"
	"in vec3 v_tangent1;\n"
	"in vec2 v_diffuseUV;\n"
	"in vec2 v_bumpUV;\n"
	"in vec2 v_specularUV;\n"
	"in vec4 v_color;\n"
	"layout( location = 0 ) out vec4 o_color;\n"
	"\n"
	"float Noise( vec2 p ) {\n"
	"\treturn fract( 52.9829189 * fract( dot( p, vec2( 0.06711056, 0.00583715 ) ) ) );\n"
	"}\n"
	"\n"
	"void main() {\n"
	// Code Modification - Virtual Texturing PBR: virtual textured surfaces read their diffuse / normal /
	// specular / ORM layers (u_vtLayers, all 0 for other surfaces); the address is computed once
	"\tvec2 vtP0 = vec2( 0.0 ), vtP1 = vec2( 0.0 );\n"
	"\tfloat vtBlend = 0.0;\n"
	"\tif ( dot( u_vtLayers, vec4( 1.0 ) ) > 0.0 ) {\n"
	"\t\tvtAddress( v_diffuseUV, vtP0, vtP1, vtBlend );\n"
	"\t}\n"
	"\tvec3 diffuseTex = u_vtLayers.x > 0.5 ? vtFetch( u_vtDiffuse, vtP0, vtP1, vtBlend ).rgb : texture( u_diffuseMap, v_diffuseUV ).rgb;\n"
	"\tvec3 specularTex = u_vtLayers.z > 0.5 ? vtFetch( u_vtSpecular, vtP0, vtP1, vtBlend ).rgb : texture( u_specularMap, v_specularUV ).rgb;\n"
	"\tvec3 ormTex = u_vtLayers.w > 0.5 ? vtFetch( u_vtOrm, vtP0, vtP1, vtBlend ).rgb : texture( u_pbrMap, v_diffuseUV ).rgb;\n"
	// End of Code Modification - Virtual Texturing PBR
	"\tvec3 P = v_worldPos;\n"
	"\tvec3 Ng = normalize( v_normal );\n"
	"\tvec3 N = Ng;\n"
	// Code Modification - Virtual Texturing PBR: the virtual texture's normal layer is plain RGB
	"\tif ( u_vtLayers.y > 0.5 ) {\n"
	"\t\tvec3 localNormal = normalize( vtFetch( u_vtNormal, vtP0, vtP1, vtBlend ).xyz * 2.0 - 1.0 );\n"
	"\t\tN = normalize( v_tangent0 * localNormal.x + v_tangent1 * localNormal.y + Ng * localNormal.z );\n"
	"\t} else\n"
	// End of Code Modification - Virtual Texturing PBR
	"\tif ( u_options.x > 0.5 ) {\n"
	"\t\tvec4 bump = texture( u_bumpMap, v_bumpUV );\n"
	"\t\tvec3 localNormal = normalize( vec3( bump.a, bump.g, bump.b ) * 2.0 - 1.0 );\t// x is stored in alpha\n"
	"\t\tN = normalize( v_tangent0 * localNormal.x + v_tangent1 * localNormal.y + Ng * localNormal.z );\n"
	"\t}\n"
	"\tvec3 V = normalize( u_viewOrigin - P );\n"
	"\tvec3 color = vec3( 0.0 );\n"
	"\n"
	"\tif ( u_options.y > 0.0 ) {\n"
	"\t\tvec3 irradiance = RtSampleIrradiance( P, N, V );\n"
	"\t\tif ( u_options.w > 0.5 ) {\n"
	"\t\t\tcolor += irradiance * u_options.y;\t// debug: white albedo\n"
	"\t\t} else {\n"
	"\t\t\tvec3 diffuse = diffuseTex * u_diffuseColor.rgb * v_color.rgb;\n"	// Code Modification - Virtual Texturing PBR: diffuseTex
	"\t\t\tcolor += diffuse * irradiance * u_options.y;\n"
	"\t\t}\n"
	"\t}\n"
	"\n"
	"\tif ( u_options.z > 0.0 && u_options.w < 0.5 ) {\n"
	// Code Modification - PBR Materials: PBR surfaces take F0 from albedo / metalness, the lobe
	// width from roughness (GGX alpha) and trace when glossy enough; others keep the specular map
	"\t\tvec3 spec;\n"
	"\t\tfloat rough;\n"
	"\t\tbool trace;\n"
	"\t\tbool pbr = u_pbr.x > 0.5;\n"
	"\t\tif ( pbr ) {\n"
	"\t\t\tvec3 orm = ormTex;\n"	// Code Modification - Virtual Texturing PBR: ORM layer or pbrMap
	"\t\t\tfloat r = u_pbr.y >= 0.0 ? u_pbr.y : orm.g;\n"
	"\t\t\tfloat metal = u_pbr.z >= 0.0 ? u_pbr.z : orm.b;\n"
	"\t\t\tvec3 albedo = diffuseTex * u_diffuseColor.rgb * v_color.rgb;\n"	// Code Modification - Virtual Texturing PBR: diffuseTex
	"\t\t\tspec = mix( vec3( 0.04 ), albedo, metal ) * orm.r;\t// ambient occlusion as specular occlusion\n"
	"\t\t\trough = r * r;\n"
	"\t\t\ttrace = r < u_pbr.w;\n"
	"\t\t} else {\n"
	"\t\t\tspec = specularTex * u_specularColor.rgb * v_color.rgb;\n"	// Code Modification - Virtual Texturing PBR: specularTex
	"\t\t\tfloat gloss = dot( spec, vec3( 0.2126, 0.7152, 0.0722 ) );\n"
	"\t\t\t// Doom 3 has no roughness: dull specular maps get a wider, noisier lobe\n"
	"\t\t\trough = u_reflectParms.z * clamp( 1.0 - gloss, 0.0, 1.0 );\n"
	"\t\t\ttrace = gloss > u_reflectParms.x;\n"
	"\t\t}\n"
	// End of Code Modification - PBR Materials
	"\t\tif ( trace ) {\n"
	"\t\t\tvec3 R = reflect( -V, N );\n"
	"\t\t\tif ( rough > 0.0 ) {\n"
	"\t\t\t\tfloat n1 = Noise( gl_FragCoord.xy + u_reflectParms.w * 5.588238 );\n"
	"\t\t\t\tfloat n2 = Noise( gl_FragCoord.yx * 1.37 + u_reflectParms.w * 3.1 );\n"
	"\t\t\t\tvec3 up = abs( R.z ) < 0.999 ? vec3( 0.0, 0.0, 1.0 ) : vec3( 1.0, 0.0, 0.0 );\n"
	"\t\t\t\tvec3 bx = normalize( cross( up, R ) );\n"
	"\t\t\t\tvec3 by = cross( R, bx );\n"
	"\t\t\t\tfloat a = n1 * 6.2831853;\n"
	"\t\t\t\tR = normalize( R + ( bx * cos( a ) + by * sin( a ) ) * ( rough * sqrt( n2 ) ) );\n"
	"\t\t\t}\n"
	"\t\t\tif ( dot( R, Ng ) < 0.0 ) {\n"
	"\t\t\t\tR = reflect( R, Ng );\t// keep the ray above the surface\n"
	"\t\t\t}\n"
	"\t\t\tvec3 origin = P + Ng * u_hitParms.z;\n"
	"\t\t\tRtHit hit;\n"
	"\t\t\tRtTrace( origin, R, u_reflectParms.y, RT_VISIBLE, 0u, false, hit );\n"
	"\t\t\tvec3 radiance = RtShadeHit( hit, origin, R );\n"
	"\t\t\tfloat fv = pow( 1.0 - clamp( dot( N, V ), 0.0, 1.0 ), 5.0 );\n"
	"\t\t\tif ( pbr ) {\n"
	// Code Modification - PBR Materials: Schlick fresnel with roughness damped grazing boost
	"\t\t\t\tvec3 F = spec + ( max( vec3( 1.0 - rough ), spec ) - spec ) * fv;\n"
	"\t\t\t\tcolor += F * radiance * u_options.z;\n"
	"\t\t\t} else {\n"
	"\t\t\t\tfloat fresnel = 0.25 + 0.75 * fv;\n"
	"\t\t\t\tcolor += spec * radiance * ( fresnel * u_options.z );\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t}\n"
	"\n"
	"\tif ( u_gammaInShader > 0.5 ) {\n"
	"\t\tcolor = pow( max( color, vec3( 0.0 ) ), vec3( u_gammaBrightness.w ) ) * u_gammaBrightness.xyz;\n"
	"\t}\n"
	"\to_color = vec4( color, 0.0 );\n"
	"}\n";

// probe rays of one cascade
static const char *rtGlslProbeTraceCS =
	"// traces the rays of every probe of one cascade and shades the hits (one work group = 64 rays of a probe)\n"
	"layout( local_size_x = 64 ) in;\n"
	"layout( std430, binding = 6 ) writeonly buffer RtProbeRays { vec4 rtProbeRays[]; };\t// radiance, hit distance (< 0 = back face)\n"
	"uniform int u_cascade;\n"
	"uniform int u_raysPerProbe;\n"
	"uniform mat3 u_rayRotation;\n"
	"uniform float u_maxRayDistance;\n"
	"\n"
	"vec3 RtSphericalFibonacci( float i, float n ) {\n"
	"\tfloat phi = 6.2831853 * fract( i * 0.6180339887 );\n"
	"\tfloat cosTheta = 1.0 - ( 2.0 * i + 1.0 ) / n;\n"
	"\tfloat sinTheta = sqrt( clamp( 1.0 - cosTheta * cosTheta, 0.0, 1.0 ) );\n"
	"\treturn vec3( cos( phi ) * sinTheta, sin( phi ) * sinTheta, cosTheta );\n"
	"}\n"
	"\n"
	"ivec3 RtSlotToWorld( int slot ) {\n"
	"\tivec3 s = ivec3( slot % u_probeGrid.x, ( slot / u_probeGrid.x ) % u_probeGrid.y, slot / ( u_probeGrid.x * u_probeGrid.y ) );\n"
	"\tivec3 base = u_probeBase[u_cascade].xyz;\n"
	"\treturn base + RtPositiveMod( s - base, u_probeGrid.xyz );\n"
	"}\n"
	"\n"
	"void main() {\n"
	"\tint slot = int( gl_WorkGroupID.x );\n"
	"\tint ray = int( gl_WorkGroupID.y ) * 64 + int( gl_LocalInvocationID.x );\n"
	"\tif ( ray >= u_raysPerProbe ) {\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tivec3 wc = RtSlotToWorld( slot );\n"
	"\tvec3 origin = vec3( wc ) * u_probeSpacing[u_cascade];\n"
	"\tvec3 dir = normalize( u_rayRotation * RtSphericalFibonacci( float( ray ), float( u_raysPerProbe ) ) );\n"
	"\n"
	"\tRtHit hit;\n"
	"\tRtTrace( origin, dir, u_maxRayDistance, RT_VISIBLE, 0u, false, hit );\n"
	"\tvec4 result;\n"
	"\tif ( hit.tri < 0 ) {\n"
	"\t\tresult = vec4( u_skyColor, u_maxRayDistance );\n"
	"\t} else {\n"
	"\t\tbool backFace;\n"
	"\t\tRtHitNormal( hit, dir, backFace );\n"
	"\t\tif ( backFace && ( RtHitFlags( hit ) & RT_TWOSIDED ) == 0u ) {\n"
	"\t\t\t// probe sees the inside of a solid: no light, mark it for the visibility update\n"
	"\t\t\tresult = vec4( 0.0, 0.0, 0.0, -hit.t );\n"
	"\t\t} else {\n"
	"\t\t\tresult = vec4( RtShadeHit( hit, origin, dir ), hit.t );\n"
	"\t\t}\n"
	"\t}\n"
	"\trtProbeRays[slot * u_raysPerProbe + ray] = result;\n"
	"}\n";

// probe irradiance / visibility blend (RT_PROBE_DEPTH selects the visibility version)
static const char *rtGlslProbeUpdateCS =
	"// blends the traced rays into the probe atlases. Compiled twice: with RT_PROBE_DEPTH defined it updates\n"
	"// the 16x16 visibility tiles (mean distance, mean squared distance), otherwise the 8x8 irradiance tiles.\n"
	"// One work group per probe; borders are copied from the opposite interior texels so bilinear\n"
	"// filtering works across the octahedral seams.\n"
	"#ifdef RT_PROBE_DEPTH\n"
	"#define TILE 16\n"
	"layout( local_size_x = 16, local_size_y = 16 ) in;\n"
	"layout( rg16f, binding = 0 ) uniform image2D u_atlas;\n"
	"#else\n"
	"#define TILE 8\n"
	"layout( local_size_x = 8, local_size_y = 8 ) in;\n"
	"layout( rgba16f, binding = 0 ) uniform image2D u_atlas;\n"
	"#endif\n"
	"layout( std430, binding = 6 ) readonly buffer RtProbeRays { vec4 rtProbeRays[]; };\n"
	"uniform int u_cascade;\n"
	"uniform int u_raysPerProbe;\n"
	"uniform mat3 u_rayRotation;\n"
	"uniform float u_hysteresis;\n"
	"uniform float u_maxProbeDistance;\n"
	"uniform float u_depthSharpness;\n"
	"\n"
	"shared vec4 s_texels[TILE * TILE];\n"
	"shared bool s_reset;\n"
	"\n"
	"vec3 RtSphericalFibonacci( float i, float n ) {\n"
	"\tfloat phi = 6.2831853 * fract( i * 0.6180339887 );\n"
	"\tfloat cosTheta = 1.0 - ( 2.0 * i + 1.0 ) / n;\n"
	"\tfloat sinTheta = sqrt( clamp( 1.0 - cosTheta * cosTheta, 0.0, 1.0 ) );\n"
	"\treturn vec3( cos( phi ) * sinTheta, sin( phi ) * sinTheta, cosTheta );\n"
	"}\n"
	"\n"
	"ivec2 RtBorderSource( ivec2 t ) {\n"
	"\tint last = TILE - 1;\n"
	"\tbool bx = t.x == 0 || t.x == last;\n"
	"\tbool by = t.y == 0 || t.y == last;\n"
	"\tif ( bx && by ) {\n"
	"\t\treturn ivec2( t.x == 0 ? last - 1 : 1, t.y == 0 ? last - 1 : 1 );\n"
	"\t}\n"
	"\tif ( by ) {\n"
	"\t\treturn ivec2( last - t.x, t.y == 0 ? 1 : last - 1 );\n"
	"\t}\n"
	"\tif ( bx ) {\n"
	"\t\treturn ivec2( t.x == 0 ? 1 : last - 1, last - t.y );\n"
	"\t}\n"
	"\treturn t;\n"
	"}\n"
	"\n"
	"void main() {\n"
	"\tint slot = int( gl_WorkGroupID.x );\n"
	"\tivec2 t = ivec2( gl_LocalInvocationID.xy );\n"
	"\tivec3 s = ivec3( slot % u_probeGrid.x, ( slot / u_probeGrid.x ) % u_probeGrid.y, slot / ( u_probeGrid.x * u_probeGrid.y ) );\n"
	"\tivec3 base = u_probeBase[u_cascade].xyz;\n"
	"\tivec3 wc = base + RtPositiveMod( s - base, u_probeGrid.xyz );\n"
	"\tint stateIndex = RtProbeIndex( u_cascade, wc );\n"
	"\tivec2 tileOrigin = RtProbeTile( u_cascade, wc ) * TILE;\n"
	"\n"
	"\tif ( gl_LocalInvocationIndex == 0u ) {\n"
	"\t\tivec4 state = rtProbeState[stateIndex];\n"
	"\t\ts_reset = state.w <= 0 || state.xyz != wc;\n"
	"\t}\n"
	"\tbarrier();\n"
	"\n"
	"\tbool interior = t.x > 0 && t.y > 0 && t.x < TILE - 1 && t.y < TILE - 1;\n"
	"\tif ( interior ) {\n"
	"\t\tvec2 oct = ( ( vec2( t - 1 ) + 0.5 ) / float( TILE - 2 ) ) * 2.0 - 1.0;\n"
	"\t\tvec3 texelDir = RtOctDecode( oct );\n"
	"\t\tvec4 sum = vec4( 0.0 );\n"
	"\t\tfor ( int r = 0; r < u_raysPerProbe; r++ ) {\n"
	"\t\t\tvec3 rayDir = normalize( u_rayRotation * RtSphericalFibonacci( float( r ), float( u_raysPerProbe ) ) );\n"
	"\t\t\tvec4 ray = rtProbeRays[slot * u_raysPerProbe + r];\n"
	"\t\t\tfloat cosine = max( 0.0, dot( texelDir, rayDir ) );\n"
	"#ifdef RT_PROBE_DEPTH\n"
	"\t\t\tfloat w = pow( cosine, u_depthSharpness );\n"
	"\t\t\t// back face hits count as very close, so probes inside walls stop leaking light\n"
	"\t\t\tfloat d = ray.w < 0.0 ? abs( ray.w ) * 0.2 : ray.w;\n"
	"\t\t\td = min( d, u_maxProbeDistance );\n"
	"\t\t\tsum += vec4( d * w, d * d * w, 0.0, w );\n"
	"#else\n"
	"\t\t\tif ( ray.w < 0.0 ) {\n"
	"\t\t\t\tcontinue;\n"
	"\t\t\t}\n"
	"\t\t\tsum += vec4( ray.rgb * cosine, cosine );\n"
	"#endif\n"
	"\t\t}\n"
	"\t\tvec4 result = sum.w > 1e-5 ? vec4( sum.xyz / sum.w, 1.0 ) : vec4( 0.0, 0.0, 0.0, 1.0 );\n"
	"\t\tif ( !s_reset ) {\n"
	"\t\t\tvec4 old = imageLoad( u_atlas, tileOrigin + t );\n"
	"#ifdef RT_PROBE_DEPTH\n"
	"\t\t\tresult.xy = mix( result.xy, old.xy, u_hysteresis );\n"
	"#else\n"
	"\t\t\tresult.rgb = mix( result.rgb, old.rgb, u_hysteresis );\n"
	"#endif\n"
	"\t\t}\n"
	"\t\ts_texels[t.y * TILE + t.x] = result;\n"
	"\t}\n"
	"\tbarrier();\n"
	"\n"
	"\tivec2 src = RtBorderSource( t );\n"
	"\timageStore( u_atlas, tileOrigin + t, s_texels[src.y * TILE + src.x] );\n"
	"\n"
	"#ifdef RT_PROBE_DEPTH\n"
	"\t// the depth pass runs last, it marks the probe as valid for this world position\n"
	"\tif ( gl_LocalInvocationIndex == 0u ) {\n"
	"\t\tivec4 state = rtProbeState[stateIndex];\n"
	"\t\trtProbeState[stateIndex] = ivec4( wc, s_reset ? 1 : min( state.w + 1, 1000000 ) );\n"
	"\t}\n"
	"#endif\n"
	"}\n";

/*
=================================================================================

CPU side data

=================================================================================
*/

// BVH node, same layout as the GLSL RtNode struct (std430, 32 bytes): interior nodes have count 0 and their two children
// at leftFirst and leftFirst + 1; leaves have count > 0 primitives starting at leftFirst.
// Children are always stored after their parent, so a reverse walk refits bottom up.
typedef struct {
	float	bmin[3];
	int		leftFirst;
	float	bmax[3];
	int		count;
} rtNode_t;

// triangle, same layout as the GLSL RtTri struct (48 bytes): v0 + material index, v1 + flags, v2 + unused
typedef struct {
	float	v[3][4];
} rtTri_t;

// instance, same layout as the GLSL RtInstance struct: world to object rows, then node base, triangle base, and / or flag masks
typedef struct {
	float			rows[3][4];
	unsigned int	nodeBase;
	unsigned int	triBase;
	unsigned int	andMask;
	unsigned int	orMask;
} rtInstanceGPU_t;

static const unsigned int RT_CASTS_SHADOW	= 1;
static const unsigned int RT_VISIBLE		= 2;
static const unsigned int RT_NOSELFSHADOW	= 4;
static const unsigned int RT_TWOSIDED		= 8;
static const unsigned int RT_ALL_FLAGS		= 15;

static const int RT_MAX_LEAF		= 4;
static const int RT_MAX_DEPTH		= 30;	// the GLSL traversal stacks hold 32 entries
static const int RT_SAH_BINS		= 12;
static const int RT_LIGHT_VEC4S		= 8;
static const int RT_MAX_CASCADES	= 4;

typedef struct {
	idVec3	bmin;
	idVec3	bmax;
	idVec3	center;
} rtPrim_t;

// a bottom level BVH in one of the node / triangle pools
typedef struct {
	int		nodeOffset;
	int		numNodes;
	int		triOffset;
	int		numTris;
	idBounds bounds;		// object space
} rtBlas_t;

typedef struct {
	const idRenderModel *	model;
	const idDeclSkin *		skin;
	const idMaterial *		customShader;
	rtBlas_t				blas;
} rtStaticEntry_t;

// per entity BVH of a dynamic model, kept across frames so it can be refitted
typedef struct {
	const idRenderEntityLocal *	def;
	const idRenderModel *		model;
	int							sourceFrame;	// dynamicModelFrameCount the data was taken from
	int							builtFrame;		// frame of the last full rebuild
	int							lastUsedFrame;
	int							numIndexes;
	idList<rtNode_t>			nodes;
	idList<rtTri_t>				tris;
	idList<int>					triSource;		// for each BVH ordered triangle: surface * 2^20 + first index
	idBounds					bounds;
	int							gpuNodeOffset;	// in the dynamic pools of the current frame
	int							gpuTriOffset;
	// Code Modification - RT GPU Refit: data of the compute refit, built with every full rebuild
	idList<int>					refitJobs;		// 4 per triangle: BVH order index, 3 vertex indexes; grouped by surface
	idList<int>					refitSurfs;		// 3 per surface run of refitJobs: surface, first job, job count
	idList<int>					nodeLevels;		// node indexes sorted by depth, deepest first
	idList<int>					levelCounts;	// nodes per depth (index = depth)
	int							gpuRefitFrame;	// tr.frameCount of the last compute refit
	bool						cpuStale;		// nodes / tris on the CPU are older than the GPU copy
	// End of Code Modification - RT GPU Refit
} rtDynamicEntry_t;

// Code Modification - RT GPU Refit: one dispatch of the triangle update pass (a surface run of one entity)
typedef struct {
	GLuint		vbo;			// ambient vertex cache of the surface
	intptr_t	offset;
	int			numVerts;
	int			firstJob;		// in rtScene_t::gpuRefitJobs (units of 4 ints)
	int			numJobs;
	int			triBase;		// first triangle of the entity in the triangle pool
} rtRefitDispatch_t;
// End of Code Modification - RT GPU Refit

typedef struct {
	rtInstanceGPU_t	gpu;
	idBounds		worldBounds;
} rtInstance_t;

typedef struct {
	float			data[RT_LIGHT_VEC4S][4];
	idImage *		image;			// average color is applied in the back end
	float			distance;
} rtLight_t;

static struct rtScene_t {
	// static pools, built once per map
	idList<rtNode_t>		staticNodes;
	idList<rtTri_t>			staticTris;
	idList<rtStaticEntry_t>	staticEntries;
	idHashIndex				staticHash;
	bool					staticDirty;			// pools changed since the last upload

	// dynamic entities
	idList<rtDynamicEntry_t *> dynamicEntries;
	idList<rtNode_t>		dynamicNodes;			// pools of this frame (all used entries concatenated)
	idList<rtTri_t>			dynamicTris;

	// per frame
	idList<rtInstance_t>	instances;
	idList<rtNode_t>		tlasNodes;
	idList<rtInstanceGPU_t>	gpuInstances;			// in TLAS order
	idList<rtLight_t>		lights;
	int						frameCount;				// tr.frameCount of the gather, -1 = none
	const idRenderWorldLocal *world;
	idVec3					viewOrigin;
	int						viewID;

	// materials, resolved to average colors in the back end
	idList<const idMaterial *> materials;
	idHashIndex				materialHash;
	bool					materialsReset;			// the table was cleared, the back end must resolve all again

	// build statistics
	int						statBuiltTris;
	int						statRefitTris;

	// Code Modification - RT GPU Refit: work of the compute refit for this frame, built by the front end
	idList<int>				gpuRefitJobs;			// refitJobs of all refitted entities
	idList<rtRefitDispatch_t> gpuRefitDispatches;
	idList<int>				gpuRefitNodes;			// 4 per node: pool node index, node base, triangle base, 0
	idList<int>				gpuRefitLevels;			// 2 per depth, deepest first: first entry, count
	int						gpuRefitFrame;			// tr.frameCount the lists belong to
	bool					gpuRefitFailed;			// the compute programs did not build, use the CPU refit
	int						statGpuRefitTris;
	// End of Code Modification - RT GPU Refit
} rts;

/*
=================================================================================

BVH builder (binned SAH)

=================================================================================
*/

static void RT_NodeSetBounds( rtNode_t &node, const idVec3 &bmin, const idVec3 &bmax ) {
	// tiny padding so flat nodes (axial walls) still have a volume for the slab test
	for ( int i = 0; i < 3; i++ ) {
		node.bmin[i] = bmin[i] - 0.001f;
		node.bmax[i] = bmax[i] + 0.001f;
	}
}

static float RT_HalfArea( const idVec3 &bmin, const idVec3 &bmax ) {
	idVec3 d = bmax - bmin;
	if ( d.x < 0.0f || d.y < 0.0f || d.z < 0.0f ) {
		return 0.0f;
	}
	return d.x * d.y + d.y * d.z + d.z * d.x;
}

typedef struct {
	int	node;
	int	first;
	int	count;
	int	depth;
} rtBuildTask_t;

/*
==================
RT_BuildBVH

Builds nodes over prims; order receives the primitive index for every leaf slot.
==================
*/
static void RT_BuildBVH( const idList<rtPrim_t> &prims, idList<rtNode_t> &nodes, idList<int> &order ) {
	const int numPrims = prims.Num();
	nodes.SetNum( 0, false );
	order.SetNum( numPrims, false );
	for ( int i = 0; i < numPrims; i++ ) {
		order[i] = i;
	}
	if ( numPrims == 0 ) {
		return;
	}
	nodes.Resize( numPrims * 2 );

	idList<rtBuildTask_t> stack;
	rtNode_t root;
	memset( &root, 0, sizeof( root ) );
	nodes.Append( root );
	rtBuildTask_t task = { 0, 0, numPrims, 0 };
	stack.Append( task );

	while ( stack.Num() ) {
		task = stack[stack.Num() - 1];
		stack.RemoveIndex( stack.Num() - 1 );

		idVec3 bmin( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY );
		idVec3 bmax = -bmin;
		idVec3 cmin = bmin;
		idVec3 cmax = bmax;
		for ( int i = 0; i < task.count; i++ ) {
			const rtPrim_t &p = prims[order[task.first + i]];
			for ( int k = 0; k < 3; k++ ) {
				bmin[k] = Min( bmin[k], p.bmin[k] );
				bmax[k] = Max( bmax[k], p.bmax[k] );
				cmin[k] = Min( cmin[k], p.center[k] );
				cmax[k] = Max( cmax[k], p.center[k] );
			}
		}
		RT_NodeSetBounds( nodes[task.node], bmin, bmax );

		bool makeLeaf = task.count <= RT_MAX_LEAF || task.depth >= RT_MAX_DEPTH;
		int axis = 0;
		idVec3 cext = cmax - cmin;
		if ( cext.y > cext[axis] ) {
			axis = 1;
		}
		if ( cext.z > cext[axis] ) {
			axis = 2;
		}

		int mid = -1;
		if ( !makeLeaf && cext[axis] > 1e-6f ) {
			// bin the centroids along the longest axis and pick the cheapest split
			int binCount[RT_SAH_BINS];
			idVec3 binMin[RT_SAH_BINS], binMax[RT_SAH_BINS];
			for ( int b = 0; b < RT_SAH_BINS; b++ ) {
				binCount[b] = 0;
				binMin[b].Set( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY );
				binMax[b] = -binMin[b];
			}
			const float scale = RT_SAH_BINS / cext[axis];
			for ( int i = 0; i < task.count; i++ ) {
				const rtPrim_t &p = prims[order[task.first + i]];
				int b = Min( RT_SAH_BINS - 1, (int)( ( p.center[axis] - cmin[axis] ) * scale ) );
				binCount[b]++;
				for ( int k = 0; k < 3; k++ ) {
					binMin[b][k] = Min( binMin[b][k], p.bmin[k] );
					binMax[b][k] = Max( binMax[b][k], p.bmax[k] );
				}
			}
			float rightArea[RT_SAH_BINS];
			int rightCount[RT_SAH_BINS];
			idVec3 rmin( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY ), rmax = -rmin;
			int rc = 0;
			for ( int b = RT_SAH_BINS - 1; b > 0; b-- ) {
				rc += binCount[b];
				for ( int k = 0; k < 3; k++ ) {
					rmin[k] = Min( rmin[k], binMin[b][k] );
					rmax[k] = Max( rmax[k], binMax[b][k] );
				}
				rightArea[b] = RT_HalfArea( rmin, rmax );
				rightCount[b] = rc;
			}
			idVec3 lmin( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY ), lmax = -lmin;
			int lc = 0;
			float bestCost = idMath::INFINITY;
			int bestBin = -1;
			for ( int b = 0; b < RT_SAH_BINS - 1; b++ ) {
				lc += binCount[b];
				for ( int k = 0; k < 3; k++ ) {
					lmin[k] = Min( lmin[k], binMin[b][k] );
					lmax[k] = Max( lmax[k], binMax[b][k] );
				}
				if ( lc == 0 || rightCount[b + 1] == 0 ) {
					continue;
				}
				float cost = RT_HalfArea( lmin, lmax ) * lc + rightArea[b + 1] * rightCount[b + 1];
				if ( cost < bestCost ) {
					bestCost = cost;
					bestBin = b;
				}
			}
			const float leafCost = RT_HalfArea( bmin, bmax ) * task.count;
			if ( bestBin >= 0 && ( bestCost < leafCost || task.count > 16 ) ) {
				// partition in place
				int i = task.first;
				int j = task.first + task.count - 1;
				while ( i <= j ) {
					const rtPrim_t &p = prims[order[i]];
					int b = Min( RT_SAH_BINS - 1, (int)( ( p.center[axis] - cmin[axis] ) * scale ) );
					if ( b <= bestBin ) {
						i++;
					} else {
						int t = order[i];
						order[i] = order[j];
						order[j] = t;
						j--;
					}
				}
				mid = i;
			} else if ( task.count <= 16 ) {
				makeLeaf = true;
			}
		} else if ( !makeLeaf && task.count <= 16 ) {
			makeLeaf = true;	// all centroids in one point, nothing to split
		}

		if ( makeLeaf ) {
			nodes[task.node].leftFirst = task.first;
			nodes[task.node].count = task.count;
			continue;
		}
		if ( mid <= task.first || mid >= task.first + task.count ) {
			mid = task.first + task.count / 2;	// degenerate split: halve by index
		}

		rtNode_t child;
		memset( &child, 0, sizeof( child ) );
		const int left = nodes.Append( child );
		nodes.Append( child );
		nodes[task.node].leftFirst = left;
		nodes[task.node].count = 0;

		rtBuildTask_t l = { left, task.first, mid - task.first, task.depth + 1 };
		rtBuildTask_t r = { left + 1, mid, task.first + task.count - mid, task.depth + 1 };
		stack.Append( r );
		stack.Append( l );
	}
}

/*
==================
RT_RefitBVH

Recomputes the bounds of every node for moved triangles (same topology).
==================
*/
static void RT_RefitBVH( idList<rtNode_t> &nodes, const idList<rtTri_t> &tris ) {
	for ( int n = nodes.Num() - 1; n >= 0; n-- ) {
		rtNode_t &node = nodes[n];
		idVec3 bmin( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY ), bmax = -bmin;
		if ( node.count > 0 ) {
			for ( int t = 0; t < node.count; t++ ) {
				const rtTri_t &tri = tris[node.leftFirst + t];
				for ( int v = 0; v < 3; v++ ) {
					for ( int k = 0; k < 3; k++ ) {
						bmin[k] = Min( bmin[k], tri.v[v][k] );
						bmax[k] = Max( bmax[k], tri.v[v][k] );
					}
				}
			}
		} else {
			const rtNode_t &a = nodes[node.leftFirst];
			const rtNode_t &b = nodes[node.leftFirst + 1];
			for ( int k = 0; k < 3; k++ ) {
				bmin[k] = Min( a.bmin[k], b.bmin[k] );
				bmax[k] = Max( a.bmax[k], b.bmax[k] );
			}
		}
		RT_NodeSetBounds( node, bmin, bmax );
	}
}

static void RT_NodeBounds( const rtNode_t &node, idBounds &b ) {
	b[0].Set( node.bmin[0], node.bmin[1], node.bmin[2] );
	b[1].Set( node.bmax[0], node.bmax[1], node.bmax[2] );
}

/*
=================================================================================

Scene gathering (front end)

=================================================================================
*/

static float RT_BoundsDistance( const idBounds &b, const idVec3 &p ) {
	float d2 = 0.0f;
	for ( int k = 0; k < 3; k++ ) {
		float d = 0.0f;
		if ( p[k] < b[0][k] ) {
			d = b[0][k] - p[k];
		} else if ( p[k] > b[1][k] ) {
			d = p[k] - b[1][k];
		}
		d2 += d * d;
	}
	return idMath::Sqrt( d2 );
}

static int RT_PointerHash( const void *p ) {
	uintptr_t v = (uintptr_t)p;
	return (int)( ( v >> 4 ) ^ ( v >> 16 ) );
}

static int RT_MaterialIndex( const idMaterial *m ) {
	const int hash = RT_PointerHash( m );
	for ( int i = rts.materialHash.First( hash ); i != -1; i = rts.materialHash.Next( i ) ) {
		if ( rts.materials[i] == m ) {
			return i;
		}
	}
	const int index = rts.materials.Append( m );
	rts.materialHash.Add( hash, index );
	return index;
}

// flags of the triangles of a surface; 0 = not part of the ray traced scene
static unsigned int RT_SurfaceFlags( const idMaterial *shader ) {
	if ( !shader || shader->Deform() != DFRM_NONE ) {
		return 0;
	}
	unsigned int flags = 0;
	if ( shader->SurfaceCastsShadow() ) {
		flags |= RT_CASTS_SHADOW;
	}
	if ( shader->IsDrawn() && shader->Coverage() != MC_TRANSLUCENT ) {
		flags |= RT_VISIBLE;
	}
	if ( !flags ) {
		return 0;
	}
	if ( shader->TestMaterialFlag( MF_NOSELFSHADOW ) ) {
		flags |= RT_NOSELFSHADOW;
	}
	if ( shader->GetCullType() == CT_TWO_SIDED ) {
		flags |= RT_TWOSIDED;
	}
	return flags;
}

static void RT_StoreTri( rtTri_t &out, const idDrawVert *verts, const glIndex_t *idx, int material, unsigned int flags ) {
	for ( int v = 0; v < 3; v++ ) {
		const idVec3 &xyz = verts[idx[v]].xyz;
		out.v[v][0] = xyz.x;
		out.v[v][1] = xyz.y;
		out.v[v][2] = xyz.z;
		out.v[v][3] = 0.0f;
	}
	int m = material;
	memcpy( &out.v[0][3], &m, 4 );
	memcpy( &out.v[1][3], &flags, 4 );
}

/*
==================
RT_CollectModelTris

Triangles of all ray traced surfaces of a model, in model order. source gets surface << 20 | index
of the first vertex index, so a refit can find the triangle again.
==================
*/
static void RT_CollectModelTris( const idRenderModel *model, const renderEntity_t &parms,
								 idList<rtTri_t> &tris, idList<int> *source ) {
	tris.SetNum( 0, false );
	if ( source ) {
		source->SetNum( 0, false );
	}
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		const modelSurface_t *surf = model->Surface( s );
		const srfTriangles_t *tri = surf->geometry;
		if ( !tri || !tri->verts || !tri->indexes || tri->numIndexes < 3 ) {
			continue;
		}
		const idMaterial *shader = R_RemapShaderBySkin( surf->shader, parms.customSkin, parms.customShader );
		const unsigned int flags = RT_SurfaceFlags( shader );
		if ( !flags ) {
			continue;
		}
		const int material = RT_MaterialIndex( shader );
		for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
			rtTri_t t;
			RT_StoreTri( t, tri->verts, tri->indexes + i, material, flags );
			tris.Append( t );
			if ( source ) {
				source->Append( ( s << 20 ) | i );
			}
		}
	}
}

/*
==================
RT_BuildBlas

Sorts tris into BVH order and builds the nodes. order is the permutation that was applied.
==================
*/
static void RT_BuildBlas( idList<rtTri_t> &tris, idList<rtNode_t> &nodes, idList<int> &order ) {
	idList<rtPrim_t> prims;
	prims.SetNum( tris.Num() );
	for ( int i = 0; i < tris.Num(); i++ ) {
		rtPrim_t &p = prims[i];
		p.bmin.Set( idMath::INFINITY, idMath::INFINITY, idMath::INFINITY );
		p.bmax = -p.bmin;
		for ( int v = 0; v < 3; v++ ) {
			for ( int k = 0; k < 3; k++ ) {
				p.bmin[k] = Min( p.bmin[k], tris[i].v[v][k] );
				p.bmax[k] = Max( p.bmax[k], tris[i].v[v][k] );
			}
		}
		p.center = ( p.bmin + p.bmax ) * 0.5f;
	}
	RT_BuildBVH( prims, nodes, order );
	idList<rtTri_t> sorted;
	sorted.SetNum( tris.Num() );
	for ( int i = 0; i < order.Num(); i++ ) {
		sorted[i] = tris[order[i]];
	}
	tris = sorted;
	rts.statBuiltTris += tris.Num();
}

static const rtBlas_t *RT_StaticBlas( const idRenderModel *model, const renderEntity_t &parms ) {
	const int hash = RT_PointerHash( model ) ^ RT_PointerHash( parms.customSkin ) ^ RT_PointerHash( parms.customShader );
	for ( int i = rts.staticHash.First( hash ); i != -1; i = rts.staticHash.Next( i ) ) {
		const rtStaticEntry_t &e = rts.staticEntries[i];
		if ( e.model == model && e.skin == parms.customSkin && e.customShader == parms.customShader ) {
			return e.blas.numTris ? &e.blas : NULL;
		}
	}

	rtStaticEntry_t entry;
	entry.model = model;
	entry.skin = parms.customSkin;
	entry.customShader = parms.customShader;
	memset( &entry.blas, 0, sizeof( entry.blas ) );
	entry.blas.bounds.Clear();

	idList<rtTri_t> tris;
	idList<rtNode_t> nodes;
	idList<int> order;
	RT_CollectModelTris( model, parms, tris, NULL );
	if ( tris.Num() ) {
		RT_BuildBlas( tris, nodes, order );
		entry.blas.nodeOffset = rts.staticNodes.Num();
		entry.blas.numNodes = nodes.Num();
		entry.blas.triOffset = rts.staticTris.Num();
		entry.blas.numTris = tris.Num();
		RT_NodeBounds( nodes[0], entry.blas.bounds );
		rts.staticNodes.Append( nodes );
		rts.staticTris.Append( tris );
		rts.staticDirty = true;
	}
	const int index = rts.staticEntries.Append( entry );
	rts.staticHash.Add( hash, index );
	return entry.blas.numTris ? &rts.staticEntries[index].blas : NULL;
}

static rtDynamicEntry_t *RT_DynamicEntry( const idRenderEntityLocal *def, const idRenderModel *model ) {
	for ( int i = 0; i < rts.dynamicEntries.Num(); i++ ) {
		if ( rts.dynamicEntries[i]->def == def ) {
			return rts.dynamicEntries[i];
		}
	}
	rtDynamicEntry_t *e = new rtDynamicEntry_t;
	e->def = def;
	e->model = model;
	e->sourceFrame = -1;
	e->builtFrame = -1;
	e->lastUsedFrame = -1;
	e->numIndexes = -1;
	e->bounds.Clear();
	e->gpuNodeOffset = 0;
	e->gpuTriOffset = 0;
	// Code Modification - RT GPU Refit
	e->gpuRefitFrame = -1;
	e->cpuStale = false;
	// End of Code Modification - RT GPU Refit
	rts.dynamicEntries.Append( e );
	return e;
}

static int RT_ModelIndexCount( const idRenderModel *model ) {
	int n = 0;
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		const srfTriangles_t *tri = model->Surface( s )->geometry;
		if ( tri ) {
			n += tri->numIndexes;
		}
	}
	return n;
}

// Code Modification - RT GPU Refit
/*
==================
RT_BuildRefitData

After a full rebuild: the vertex indexes of every BVH ordered triangle, grouped by surface so the
compute pass can read each surface from its own vertex cache block, and the nodes sorted by depth
so one dispatch per depth refits the tree bottom up.
==================
*/
static void RT_BuildRefitData( rtDynamicEntry_t *e, const idRenderModel *model ) {
	e->refitJobs.SetNum( 0, false );
	e->refitSurfs.SetNum( 0, false );
	e->nodeLevels.SetNum( 0, false );
	e->levelCounts.SetNum( 0, false );
	if ( !e->tris.Num() || !e->nodes.Num() ) {
		return;
	}

	// triangles, counting sort by surface
	const int numSurfs = model->NumSurfaces();
	idList<int> perSurf;
	perSurf.SetNum( numSurfs + 1 );
	memset( perSurf.Ptr(), 0, perSurf.Num() * sizeof( int ) );
	for ( int i = 0; i < e->triSource.Num(); i++ ) {
		perSurf[( e->triSource[i] >> 20 ) + 1]++;
	}
	for ( int s = 0; s < numSurfs; s++ ) {
		if ( perSurf[s + 1] ) {
			e->refitSurfs.Append( s );
			e->refitSurfs.Append( perSurf[s] );
			e->refitSurfs.Append( perSurf[s + 1] );
		}
		perSurf[s + 1] += perSurf[s];
	}
	e->refitJobs.SetNum( e->triSource.Num() * 4 );
	for ( int i = 0; i < e->triSource.Num(); i++ ) {
		const int src = e->triSource[i];
		const glIndex_t *idx = model->Surface( src >> 20 )->geometry->indexes + ( src & 0xfffff );
		int *job = &e->refitJobs[perSurf[src >> 20]++ * 4];
		job[0] = i;
		job[1] = idx[0];
		job[2] = idx[1];
		job[3] = idx[2];
	}

	// nodes, children are always stored after their parent
	idList<int> depth;
	depth.SetNum( e->nodes.Num() );
	depth[0] = 0;
	int maxDepth = 0;
	for ( int n = 0; n < e->nodes.Num(); n++ ) {
		if ( e->nodes[n].count == 0 ) {
			depth[e->nodes[n].leftFirst] = depth[n] + 1;
			depth[e->nodes[n].leftFirst + 1] = depth[n] + 1;
			maxDepth = Max( maxDepth, depth[n] + 1 );
		}
	}
	e->levelCounts.SetNum( maxDepth + 1 );
	memset( e->levelCounts.Ptr(), 0, e->levelCounts.Num() * sizeof( int ) );
	for ( int n = 0; n < e->nodes.Num(); n++ ) {
		e->levelCounts[depth[n]]++;
	}
	idList<int> start;
	start.SetNum( maxDepth + 1 );
	int sum = 0;
	for ( int d = maxDepth; d >= 0; d-- ) {
		start[d] = sum;
		sum += e->levelCounts[d];
	}
	e->nodeLevels.SetNum( e->nodes.Num() );
	for ( int n = 0; n < e->nodes.Num(); n++ ) {
		e->nodeLevels[start[depth[n]]++] = n;
	}
}

/*
==================
RT_CpuRefit

The original refit (see RT_UpdateDynamic), also used to bring the CPU copy up to date after compute refits.
==================
*/
static void RT_CpuRefit( rtDynamicEntry_t *e, const idRenderModel *model ) {
	// positions of r_gpuSkinningFull surfaces may only exist on the GPU until asked for
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		R_GpuSkin_EnsureCpuPositions( model->Surface( s )->geometry );
	}
	for ( int i = 0; i < e->tris.Num(); i++ ) {
		const int src = e->triSource[i];
		const srfTriangles_t *tri = model->Surface( src >> 20 )->geometry;
		const glIndex_t *idx = tri->indexes + ( src & 0xfffff );
		for ( int v = 0; v < 3; v++ ) {
			const idVec3 &xyz = tri->verts[idx[v]].xyz;
			e->tris[i].v[v][0] = xyz.x;
			e->tris[i].v[v][1] = xyz.y;
			e->tris[i].v[v][2] = xyz.z;
		}
	}
	RT_RefitBVH( e->nodes, e->tris );
	rts.statRefitTris += e->tris.Num();
	if ( e->nodes.Num() ) {
		RT_NodeBounds( e->nodes[0], e->bounds );
	}
	e->cpuStale = false;
}

/*
==================
RT_TryGpuRefit

A refit on the GPU needs this frame's vertexes in the vertex cache: the model was regenerated this
frame and every surface with ray traced triangles has its ambient cache (entities that are only
shadow casters this frame may not, they use the CPU refit). The top level BVH needs the bounds now,
so they come from the surface bounds (computed with the vertexes) instead of the refitted root.
==================
*/
static bool RT_TryGpuRefit( rtDynamicEntry_t *e, const idRenderEntityLocal *def, const idRenderModel *model ) {
	if ( !r_rtGpuRefit.GetBool() || rts.gpuRefitFailed || !e->refitSurfs.Num() ) {
		return false;
	}
	if ( def->dynamicModelFrameCount != tr.frameCount || !vertexCache.IsFast() || !R_GpuCompute_Available() ) {
		return false;
	}
	idBounds bounds;
	bounds.Clear();
	for ( int r = 0; r < e->refitSurfs.Num(); r += 3 ) {
		const srfTriangles_t *tri = model->Surface( e->refitSurfs[r] )->geometry;
		if ( !tri || !tri->ambientCache || !tri->ambientCache->vbo || ( tri->ambientCache->offset & 3 ) != 0 ) {
			return false;
		}
		if ( tri->bounds.IsCleared() ) {
			return false;
		}
		bounds.AddBounds( tri->bounds );
	}
	bounds.ExpandSelf( 0.01f );	// the node padding of RT_NodeSetBounds
	e->bounds = bounds;
	e->gpuRefitFrame = tr.frameCount;
	e->cpuStale = true;
	rts.statGpuRefitTris += e->tris.Num();
	return true;
}
// End of Code Modification - RT GPU Refit

// Code Modification - RT GPU Refit
/*
==================
RT_GatherGpuRefit

Front end: collects the triangle update dispatches and the per depth node lists of all entities
that were refitted on the GPU this frame. The vertex cache blocks are captured now; they stay valid
until the back end of this frame has run.
==================
*/
static void RT_GatherGpuRefit( const idList<rtDynamicEntry_t *> &used ) {
	rts.gpuRefitJobs.SetNum( 0, false );
	rts.gpuRefitDispatches.SetNum( 0, false );
	rts.gpuRefitNodes.SetNum( 0, false );
	rts.gpuRefitLevels.SetNum( 0, false );
	rts.gpuRefitFrame = tr.frameCount;

	int maxDepth = -1;
	for ( int i = 0; i < used.Num(); i++ ) {
		const rtDynamicEntry_t *e = used[i];
		if ( e->gpuRefitFrame != tr.frameCount ) {
			continue;
		}
		const int jobBase = rts.gpuRefitJobs.Num() / 4;
		for ( int r = 0; r < e->refitSurfs.Num(); r += 3 ) {
			const srfTriangles_t *tri = e->model->Surface( e->refitSurfs[r] )->geometry;
			rtRefitDispatch_t d;
			d.vbo = tri->ambientCache->vbo;
			d.offset = tri->ambientCache->offset;
			d.numVerts = tri->numVerts;
			d.firstJob = jobBase + e->refitSurfs[r + 1];
			d.numJobs = e->refitSurfs[r + 2];
			d.triBase = e->gpuTriOffset;
			rts.gpuRefitDispatches.Append( d );
		}
		rts.gpuRefitJobs.Append( e->refitJobs );
		maxDepth = Max( maxDepth, e->levelCounts.Num() - 1 );
	}

	// one list per depth over all entities, deepest first: a node is refitted after its children
	for ( int d = maxDepth; d >= 0; d-- ) {
		const int first = rts.gpuRefitNodes.Num() / 4;
		for ( int i = 0; i < used.Num(); i++ ) {
			const rtDynamicEntry_t *e = used[i];
			if ( e->gpuRefitFrame != tr.frameCount || d >= e->levelCounts.Num() ) {
				continue;
			}
			int start = 0;
			for ( int k = e->levelCounts.Num() - 1; k > d; k-- ) {
				start += e->levelCounts[k];
			}
			for ( int k = 0; k < e->levelCounts[d]; k++ ) {
				rts.gpuRefitNodes.Append( e->gpuNodeOffset + e->nodeLevels[start + k] );
				rts.gpuRefitNodes.Append( e->gpuNodeOffset );
				rts.gpuRefitNodes.Append( e->gpuTriOffset );
				rts.gpuRefitNodes.Append( 0 );
			}
		}
		rts.gpuRefitLevels.Append( first );
		rts.gpuRefitLevels.Append( rts.gpuRefitNodes.Num() / 4 - first );
	}
}
// End of Code Modification - RT GPU Refit

/*
==================
RT_UpdateDynamic

Brings the BVH of a dynamic entity up to date: refit when only vertex positions changed,
full rebuild when the topology changed or every r_rtRefitFrames frames.
==================
*/
static bool RT_UpdateDynamic( rtDynamicEntry_t *e, const idRenderEntityLocal *def, const idRenderModel *model ) {
	e->lastUsedFrame = tr.frameCount;
	const int sourceFrame = def->dynamicModelFrameCount;
	const int numIndexes = RT_ModelIndexCount( model );
	if ( e->model == model && e->sourceFrame == sourceFrame && e->numIndexes == numIndexes ) {
		// Code Modification - RT GPU Refit: the dynamic pools are uploaded from the CPU copy every frame,
		// so after a compute refit the CPU copy is brought up to date once (the pose did not change since).
		if ( e->cpuStale ) {
			RT_CpuRefit( e, model );
		}
		// End of Code Modification - RT GPU Refit
		return e->tris.Num() > 0;	// model not regenerated since the last update
	}

	const bool rebuild = e->model != model || e->numIndexes != numIndexes || !e->tris.Num()
		|| tr.frameCount - e->builtFrame >= r_rtRefitFrames.GetInteger();

	// Code Modification - RT GPU Refit: decided before the CPU positions are forced below, because the
	// compute refit reads the skinned vertex cache and needs no CPU positions.
	const bool gpuRefit = !rebuild && RT_TryGpuRefit( e, def, model );
	// End of Code Modification - RT GPU Refit

	// Code Modification - Full GPU Skinning: the BVH is built from CPU positions (r_gpuSkinningFull leaves
	// them pending until asked). The GPU refit (r_rtGpuRefit) reads the skinned vertex cache instead.
	if ( !gpuRefit ) {
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			R_GpuSkin_EnsureCpuPositions( model->Surface( s )->geometry );
		}
	}
	// End of Code Modification - Full GPU Skinning
	e->model = model;
	e->sourceFrame = sourceFrame;
	e->numIndexes = numIndexes;

	if ( rebuild ) {
		idList<int> source;
		idList<int> order;
		RT_CollectModelTris( model, def->parms, e->tris, &source );
		e->nodes.SetNum( 0, false );
		e->triSource.SetNum( 0, false );
		if ( e->tris.Num() ) {
			RT_BuildBlas( e->tris, e->nodes, order );
			e->triSource.SetNum( order.Num() );
			for ( int i = 0; i < order.Num(); i++ ) {
				e->triSource[i] = source[order[i]];
			}
		}
		e->builtFrame = tr.frameCount;
		// Code Modification - RT GPU Refit
		RT_BuildRefitData( e, model );
		e->cpuStale = false;
		// End of Code Modification - RT GPU Refit
	} else {
		// Code Modification - RT GPU Refit: refit in the compute pass of the back end when possible.
		if ( gpuRefit ) {
			return e->tris.Num() > 0;
		}
		e->cpuStale = false;
		// End of Code Modification - RT GPU Refit
		// same topology: copy the new vertex positions and refit the bounds
		for ( int i = 0; i < e->tris.Num(); i++ ) {
			const int src = e->triSource[i];
			const srfTriangles_t *tri = model->Surface( src >> 20 )->geometry;
			const glIndex_t *idx = tri->indexes + ( src & 0xfffff );
			for ( int v = 0; v < 3; v++ ) {
				const idVec3 &xyz = tri->verts[idx[v]].xyz;
				e->tris[i].v[v][0] = xyz.x;
				e->tris[i].v[v][1] = xyz.y;
				e->tris[i].v[v][2] = xyz.z;
			}
		}
		RT_RefitBVH( e->nodes, e->tris );
		rts.statRefitTris += e->tris.Num();
	}
	if ( e->nodes.Num() ) {
		RT_NodeBounds( e->nodes[0], e->bounds );
	} else {
		e->bounds.Clear();
	}
	return e->tris.Num() > 0;
}

static void RT_SetInstanceTransform( rtInstance_t &inst, const renderEntity_t &parms, const idBounds &localBounds ) {
	// world = local.x * axis[0] + local.y * axis[1] + local.z * axis[2] + origin (R_AxisToModelMatrix),
	// i.e. world = A^T * local with the axis vectors as the rows of A. World to object is therefore
	// ( A^T )^-1 * ( world - origin ); its rows go to the GPU. (idMat3 * idVec3 multiplies by the
	// transpose, so the translation is written out as row dot products.)
	idMat3 inv = parms.axis.Transpose();
	if ( !inv.InverseSelf() ) {
		inv.Identity();
	}
	for ( int r = 0; r < 3; r++ ) {
		inst.gpu.rows[r][0] = inv[r][0];
		inst.gpu.rows[r][1] = inv[r][1];
		inst.gpu.rows[r][2] = inv[r][2];
		inst.gpu.rows[r][3] = -( inv[r] * parms.origin );
	}
	inst.worldBounds.FromTransformedBounds( localBounds, parms.origin, parms.axis );
}

// entity level flag overrides, following the stencil shadow rules of Interaction.cpp
static void RT_EntityMasks( const renderEntity_t &parms, int viewID, unsigned int &andMask, unsigned int &orMask ) {
	andMask = RT_ALL_FLAGS;
	orMask = 0;
	if ( parms.noShadow || ( parms.suppressShadowInViewID && parms.suppressShadowInViewID == viewID ) ) {
		andMask &= ~RT_CASTS_SHADOW;
	}
	if ( parms.suppressSurfaceInViewID && parms.suppressSurfaceInViewID == viewID ) {
		andMask &= ~RT_VISIBLE;		// e.g. the player body in first person: still casts its shadow
	}
	if ( parms.noSelfShadow ) {
		orMask |= RT_NOSELFSHADOW;
	}
}

static void RT_GatherLights( const idRenderWorldLocal *world, const viewDef_t *viewDef ) {
	rts.lights.SetNum( 0, false );
	const int maxLights = r_rtMaxLights.GetInteger();
	if ( maxLights <= 0 ) {
		return;
	}
	const float radius = r_rtSceneRadius.GetFloat();
	const idVec3 &org = viewDef->renderView.vieworg;
	idList<float> regs;

	for ( int i = 0; i < world->lightDefs.Num(); i++ ) {
		const idRenderLightLocal *light = world->lightDefs[i];
		if ( !light || !light->frustumTris ) {
			continue;
		}
		const idMaterial *shader = light->lightShader;
		if ( !shader || shader->IsFogLight() || shader->IsBlendLight() ) {
			continue;
		}
		if ( shader->IsAmbientLight() && !r_rtgiAmbientLights.GetBool() ) {
			continue;
		}
		const idBounds &b = light->frustumTris->bounds;
		const float dist = RT_BoundsDistance( b, org );
		if ( dist > radius ) {
			continue;
		}

		const float *lightRegs = shader->ConstantRegisters();
		if ( !lightRegs ) {
			regs.SetNum( Max( shader->GetNumRegisters(), 1 ), false );
			shader->EvaluateRegisters( regs.Ptr(), light->parms.shaderParms, viewDef, light->parms.referenceSound );
			lightRegs = regs.Ptr();
		}
		const shaderStage_t *stage = NULL;
		for ( int s = 0; s < shader->GetNumStages(); s++ ) {
			if ( lightRegs[shader->GetStage( s )->conditionRegister] ) {
				stage = shader->GetStage( s );
				break;
			}
		}
		if ( !stage ) {
			continue;
		}
		const float scale = r_lightScale.GetFloat();
		idVec3 color( lightRegs[stage->color.registers[0]], lightRegs[stage->color.registers[1]], lightRegs[stage->color.registers[2]] );
		color *= scale;
		if ( color.x <= 0.0f && color.y <= 0.0f && color.z <= 0.0f ) {
			continue;
		}

		rtLight_t l;
		memset( &l, 0, sizeof( l ) );
		l.distance = dist;
		l.image = stage->texture.image;
		l.data[0][0] = light->globalLightOrigin.x;
		l.data[0][1] = light->globalLightOrigin.y;
		l.data[0][2] = light->globalLightOrigin.z;
		l.data[0][3] = shader->IsAmbientLight() ? 1.0f : 0.0f;
		l.data[1][0] = color.x;
		l.data[1][1] = color.y;
		l.data[1][2] = color.z;
		l.data[1][3] = ( !light->parms.noShadows && shader->LightCastsShadows() ) ? 1.0f : 0.0f;
		for ( int p = 0; p < 4; p++ ) {
			const idPlane &plane = light->lightProject[p];
			l.data[2 + p][0] = plane[0];
			l.data[2 + p][1] = plane[1];
			l.data[2 + p][2] = plane[2];
			l.data[2 + p][3] = plane[3];
		}
		l.data[6][0] = b[0].x;
		l.data[6][1] = b[0].y;
		l.data[6][2] = b[0].z;
		l.data[6][3] = light->parms.pointLight ? 1.0f : 0.0f;
		l.data[7][0] = b[1].x;
		l.data[7][1] = b[1].y;
		l.data[7][2] = b[1].z;
		rts.lights.Append( l );
	}

	// nearest first, then cut to the limit
	if ( rts.lights.Num() > maxLights ) {
		for ( int i = 1; i < rts.lights.Num(); i++ ) {
			rtLight_t tmp = rts.lights[i];
			int j = i - 1;
			while ( j >= 0 && rts.lights[j].distance > tmp.distance ) {
				rts.lights[j + 1] = rts.lights[j];
				j--;
			}
			rts.lights[j + 1] = tmp;
		}
		rts.lights.SetNum( maxLights, false );
	}
}

static bool RT_CheckSupport( void );

// tr_render.cpp: texture, texture matrix rows and color of an interaction stage
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

/*
==================
R_RayTrace_GatherScene

Front end, primary view of the frame: collects the instances, builds / refits the bottom level
BVHs, builds the top level BVH and the light list. The back end uploads it in RB_RayTrace_BeginView.
==================
*/
void R_RayTrace_GatherScene( viewDef_t *viewDef ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_rayTracing.GetBool() || !( r_rtShadows.GetBool() || r_rtGI.GetBool() || r_rtReflections.GetBool() ) ) {
		return;
	}
	if ( !viewDef || viewDef->isSubview || !viewDef->renderWorld ) {
		return;
	}
	// only worlds loaded from a map: gui model views (PDA, menus) have their own small worlds and
	// must not replace the game world's cached scene
	if ( static_cast<const idRenderWorldLocal *>( viewDef->renderWorld )->mapName.Length() == 0 ) {
		return;
	}
	if ( rts.frameCount == tr.frameCount ) {
		return;	// one scene per frame, from the first full view (the player's)
	}
	if ( !RT_CheckSupport() ) {
		return;
	}
	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( viewDef->renderWorld );
	if ( rts.world != world ) {
		R_RayTrace_FreeWorld( rts.world );
		rts.world = world;
	}

	rts.frameCount = tr.frameCount;
	rts.viewOrigin = viewDef->renderView.vieworg;
	rts.viewID = viewDef->renderView.viewID;
	rts.instances.SetNum( 0, false );
	rts.statBuiltTris = 0;
	rts.statRefitTris = 0;
	// Code Modification - RT GPU Refit
	rts.statGpuRefitTris = 0;
	// End of Code Modification - RT GPU Refit

	const float radius = r_rtSceneRadius.GetFloat();
	idList<rtDynamicEntry_t *> usedDynamic;

	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel ) {
			continue;
		}
		const renderEntity_t &parms = def->parms;
		// view weapons and other view only models are not part of the world
		if ( parms.weaponDepthHack || parms.allowSurfaceInViewID || parms.modelDepthHack != 0.0f ) {
			continue;
		}
		const idRenderModel *model = parms.hModel;
		const bool worldModel = model->IsStaticWorldModel();
		if ( !worldModel ) {
			idBounds wb;
			wb.FromTransformedBounds( def->referenceBounds, parms.origin, parms.axis );
			if ( RT_BoundsDistance( wb, rts.viewOrigin ) > radius ) {
				continue;
			}
		}

		rtInstance_t inst;
		memset( &inst, 0, sizeof( inst ) );
		RT_EntityMasks( parms, rts.viewID, inst.gpu.andMask, inst.gpu.orMask );

		if ( model->IsDynamicModel() == DM_STATIC ) {
			const rtBlas_t *blas = RT_StaticBlas( model, parms );
			if ( !blas ) {
				continue;
			}
			inst.gpu.nodeBase = blas->nodeOffset;
			inst.gpu.triBase = blas->triOffset;
			RT_SetInstanceTransform( inst, parms, blas->bounds );
		} else {
			// only models the engine already generated (visible or shadow casting entities, or a
			// previous frame's version), so no game callbacks run for the ray traced scene
			const idRenderModel *dyn = def->dynamicModel;
			if ( !dyn ) {
				continue;
			}
			rtDynamicEntry_t *e = RT_DynamicEntry( def, dyn );
			if ( !RT_UpdateDynamic( e, def, dyn ) ) {
				continue;
			}
			usedDynamic.Append( e );
			RT_SetInstanceTransform( inst, parms, e->bounds );
			inst.gpu.nodeBase = ( usedDynamic.Num() - 1 );	// resolved below
			inst.gpu.triBase = 0xffffffffu;					// marks a dynamic instance
		}
		rts.instances.Append( inst );
	}

	// concatenate the dynamic BVHs of this frame behind the static pools
	rts.dynamicNodes.SetNum( 0, false );
	rts.dynamicTris.SetNum( 0, false );
	for ( int i = 0; i < usedDynamic.Num(); i++ ) {
		rtDynamicEntry_t *e = usedDynamic[i];
		e->gpuNodeOffset = rts.staticNodes.Num() + rts.dynamicNodes.Num();
		e->gpuTriOffset = rts.staticTris.Num() + rts.dynamicTris.Num();
		rts.dynamicNodes.Append( e->nodes );
		rts.dynamicTris.Append( e->tris );
	}
	for ( int i = 0; i < rts.instances.Num(); i++ ) {
		rtInstanceGPU_t &g = rts.instances[i].gpu;
		if ( g.triBase == 0xffffffffu ) {
			const rtDynamicEntry_t *e = usedDynamic[g.nodeBase];
			g.nodeBase = e->gpuNodeOffset;
			g.triBase = e->gpuTriOffset;
		}
	}

	// Code Modification - RT GPU Refit: the work of the compute refit, now that the pool offsets are known
	RT_GatherGpuRefit( usedDynamic );
	// End of Code Modification - RT GPU Refit

	// forget dynamic entries that were not used for a while (entity removed or far away)
	for ( int i = rts.dynamicEntries.Num() - 1; i >= 0; i-- ) {
		if ( tr.frameCount - rts.dynamicEntries[i]->lastUsedFrame > 120 ) {
			delete rts.dynamicEntries[i];
			rts.dynamicEntries.RemoveIndex( i );
		}
	}

	// top level BVH
	idList<rtPrim_t> prims;
	prims.SetNum( rts.instances.Num() );
	for ( int i = 0; i < rts.instances.Num(); i++ ) {
		prims[i].bmin = rts.instances[i].worldBounds[0];
		prims[i].bmax = rts.instances[i].worldBounds[1];
		prims[i].center = rts.instances[i].worldBounds.GetCenter();
	}
	idList<int> order;
	RT_BuildBVH( prims, rts.tlasNodes, order );
	rts.gpuInstances.SetNum( order.Num() );
	for ( int i = 0; i < order.Num(); i++ ) {
		rts.gpuInstances[i] = rts.instances[order[i]].gpu;
	}

	RT_GatherLights( world, viewDef );
}

/*
==================
R_RayTrace_FreeWorld

Called when a map is unloaded: the cached model pointers may be reused by the next map.
==================
*/
void R_RayTrace_FreeWorld( const idRenderWorldLocal *world ) {
	if ( world && rts.world && world != rts.world ) {
		return;	// another world (e.g. a gui's model view) went away
	}
	rts.staticNodes.Clear();
	rts.staticTris.Clear();
	rts.staticEntries.Clear();
	rts.staticHash.Clear();
	rts.staticDirty = true;
	for ( int i = 0; i < rts.dynamicEntries.Num(); i++ ) {
		delete rts.dynamicEntries[i];
	}
	rts.dynamicEntries.Clear();
	rts.dynamicNodes.Clear();
	rts.dynamicTris.Clear();
	rts.instances.Clear();
	rts.tlasNodes.Clear();
	rts.gpuInstances.Clear();
	rts.lights.Clear();
	rts.materials.Clear();
	rts.materialHash.Clear();
	rts.materialsReset = true;
	rts.frameCount = -1;
	rts.world = NULL;
	// Code Modification - RT GPU Refit
	rts.gpuRefitJobs.Clear();
	rts.gpuRefitDispatches.Clear();
	rts.gpuRefitNodes.Clear();
	rts.gpuRefitLevels.Clear();
	rts.gpuRefitFrame = -1;
	// End of Code Modification - RT GPU Refit
}

/*
=================================================================================

Back end state

=================================================================================
*/

enum {
	RTP_SHADOW,
	RTP_INDIRECT,
	RTP_PROBE_TRACE,
	RTP_PROBE_IRRADIANCE,
	RTP_PROBE_DEPTH,
	RTP_NUM
};

// buffers, by SSBO binding
enum {
	RTB_BLAS_NODES,
	RTB_TRIS,
	RTB_INSTANCES,
	RTB_TLAS_NODES,
	RTB_MATERIALS,
	RTB_LIGHTS,
	RTB_PROBE_RAYS,
	RTB_PROBE_STATE,
	RTB_NUM
};

static const int RT_UNIT_PROBE_IRRADIANCE	= 6;	// texture units of the probe atlases in every program
static const int RT_UNIT_PROBE_DEPTH		= 7;
// Code Modification - Virtual Texturing PBR: page table, diffuse, normal, specular and ORM of the indirect pass
static const int rtVtUnits[VT_BIND_UNITS] = { 4, 5, 8, 9, 10 };
// End of Code Modification - Virtual Texturing PBR

static struct rtBackEnd_t {
	bool		checked;
	bool		supported;
	bool		warned;
	bool		programsFailed;

	GLuint		programs[RTP_NUM];
	GLuint		buffers[RTB_NUM];
	int			bufferSize[RTB_NUM];		// bytes allocated

	// geometry pools on the GPU
	int			gpuStaticNodes;				// uploaded static counts (the dynamic part follows)
	int			gpuStaticTris;

	// materials: average albedo / emission, resolved once per material
	idList<idVec4>	materialColors;			// 2 per material
	int			resolvedMaterials;
	idList<const idImage *> averagedImages;	// with imageAverages, looked up through imageHash
	idList<idVec4>	imageAverages;
	idHashIndex		imageHash;

	// probes
	GLuint		irradianceTex;
	GLuint		depthTex;
	int			gridX, gridY, gridZ, cascades, rays;
	int			irrWidth, irrHeight, depthWidth, depthHeight;
	float		spacing[RT_MAX_CASCADES];
	int			base[RT_MAX_CASCADES][4];
	bool		probesValid;
	int			updateCounter;

	// per frame
	int			uploadedFrame;				// tr.frameCount of the scene on the GPU
	int			numInstances;
	int			numLights;
	idMat3		rayRotation;
	idRandom	random;
	int			lastStatTime;
} rtb;

static void *RT_GetProc( const char *name ) {
	return (void *)GLimp_ExtensionPointer( name );
}

#define RT_LOAD( member, name ) \
	rtgl.member = ( rt##member##_t )RT_GetProc( name ); \
	if ( !rtgl.member ) { missing = name; }

/*
==================
RT_CheckSupport

Loads the entry points the first time ray tracing is enabled. Needs GL 4.3 (compute shaders,
storage buffers in fragment shaders, image load / store).
==================
*/
static bool RT_CheckSupport( void ) {
	if ( rtb.checked ) {
		return rtb.supported;
	}
	rtb.checked = true;
	rtb.supported = false;

	const char *missing = NULL;
	memset( &rtgl, 0, sizeof( rtgl ) );
	RT_LOAD( CreateShader, "glCreateShader" );
	RT_LOAD( DeleteShader, "glDeleteShader" );
	RT_LOAD( ShaderSource, "glShaderSource" );
	RT_LOAD( CompileShader, "glCompileShader" );
	RT_LOAD( GetShaderiv, "glGetShaderiv" );
	RT_LOAD( GetShaderInfoLog, "glGetShaderInfoLog" );
	RT_LOAD( CreateProgram, "glCreateProgram" );
	RT_LOAD( DeleteProgram, "glDeleteProgram" );
	RT_LOAD( AttachShader, "glAttachShader" );
	RT_LOAD( BindAttribLocation, "glBindAttribLocation" );
	RT_LOAD( LinkProgram, "glLinkProgram" );
	RT_LOAD( GetProgramiv, "glGetProgramiv" );
	RT_LOAD( GetProgramInfoLog, "glGetProgramInfoLog" );
	RT_LOAD( UseProgram, "glUseProgram" );
	RT_LOAD( GetUniformLocation, "glGetUniformLocation" );
	RT_LOAD( Uniform1i, "glUniform1i" );
	RT_LOAD( Uniform1ui, "glUniform1ui" );
	RT_LOAD( Uniform1f, "glUniform1f" );
	RT_LOAD( Uniform2f, "glUniform2f" );
	RT_LOAD( Uniform3f, "glUniform3f" );
	RT_LOAD( Uniform4f, "glUniform4f" );
	RT_LOAD( Uniform4fv, "glUniform4fv" );
	RT_LOAD( Uniform4iv, "glUniform4iv" );
	RT_LOAD( UniformMatrix3fv, "glUniformMatrix3fv" );
	RT_LOAD( GenBuffers, "glGenBuffers" );
	RT_LOAD( DeleteBuffers, "glDeleteBuffers" );
	RT_LOAD( BindBuffer, "glBindBuffer" );
	RT_LOAD( BufferData, "glBufferData" );
	RT_LOAD( BufferSubData, "glBufferSubData" );
	RT_LOAD( BindBufferBase, "glBindBufferBase" );
	RT_LOAD( DispatchCompute, "glDispatchCompute" );
	RT_LOAD( MemoryBarrier, "glMemoryBarrier" );
	RT_LOAD( BindImageTexture, "glBindImageTexture" );

	GLint major = 0, minor = 0;
	qglGetIntegerv( GL_MAJOR_VERSION, &major );
	qglGetIntegerv( GL_MINOR_VERSION, &minor );
	qglGetError();
	const bool version = major > 4 || ( major == 4 && minor >= 3 );
	GLint fragmentBlocks = 0;
	if ( version ) {
		qglGetIntegerv( GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, &fragmentBlocks );
	}

	if ( missing ) {
		common->Warning( "r_rayTracing: missing GL function %s, ray tracing disabled", missing );
	} else if ( !version ) {
		common->Warning( "r_rayTracing: needs OpenGL 4.3, the context is %d.%d; ray tracing disabled", major, minor );
	} else if ( fragmentBlocks < RTB_NUM ) {
		common->Warning( "r_rayTracing: only %d storage buffers per fragment shader (need %d); ray tracing disabled", fragmentBlocks, (int)RTB_NUM );
	} else if ( glConfig.maxTextureImageUnits < 8 ) {
		common->Warning( "r_rayTracing: needs 8 texture image units; ray tracing disabled" );
	} else {
		rtb.supported = true;
		common->Printf( "r_rayTracing: GL %d.%d, GLSL ray tracing available\n", major, minor );
	}
	return rtb.supported;
}

/*
==================
RT_CompileProgram
==================
*/
static GLuint RT_CompileShader( GLenum type, const char *name, const char **parts, int numParts ) {
	GLuint shader = rtgl.CreateShader( type );
	rtgl.ShaderSource( shader, numParts, parts, NULL );
	rtgl.CompileShader( shader );
	GLint ok = 0;
	rtgl.GetShaderiv( shader, GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		rtgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_rayTracing: %s failed to compile:\n%s", name, log );
		rtgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static GLuint RT_LinkProgram( const char *name, GLuint vs, GLuint fs, GLuint cs ) {
	if ( ( !vs || !fs ) && !cs ) {
		if ( vs ) { rtgl.DeleteShader( vs ); }
		if ( fs ) { rtgl.DeleteShader( fs ); }
		return 0;
	}
	GLuint prog = rtgl.CreateProgram();
	if ( cs ) {
		rtgl.AttachShader( prog, cs );
	} else {
		rtgl.AttachShader( prog, vs );
		rtgl.AttachShader( prog, fs );
		// same generic attributes as the ARB interaction programs
		rtgl.BindAttribLocation( prog, 8, "a_st" );
		rtgl.BindAttribLocation( prog, 9, "a_tangent0" );
		rtgl.BindAttribLocation( prog, 10, "a_tangent1" );
		rtgl.BindAttribLocation( prog, 11, "a_normal" );
	}
	rtgl.LinkProgram( prog );
	if ( vs ) { rtgl.DeleteShader( vs ); }
	if ( fs ) { rtgl.DeleteShader( fs ); }
	if ( cs ) { rtgl.DeleteShader( cs ); }
	GLint ok = 0;
	rtgl.GetProgramiv( prog, GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		rtgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_rayTracing: %s failed to link:\n%s", name, log );
		rtgl.DeleteProgram( prog );
		return 0;
	}
	// samplers of the probe atlases are on fixed units in every program
	rtgl.UseProgram( prog );
	GLint loc = rtgl.GetUniformLocation( prog, "u_probeIrradiance" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, RT_UNIT_PROBE_IRRADIANCE );
	}
	loc = rtgl.GetUniformLocation( prog, "u_probeDepth" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, RT_UNIT_PROBE_DEPTH );
	}
	loc = rtgl.GetUniformLocation( prog, "u_diffuseMap" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, 0 );
	}
	loc = rtgl.GetUniformLocation( prog, "u_bumpMap" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, 1 );
	}
	loc = rtgl.GetUniformLocation( prog, "u_specularMap" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, 2 );
	}
	// Code Modification - PBR Materials
	loc = rtgl.GetUniformLocation( prog, "u_pbrMap" );
	if ( loc >= 0 ) {
		rtgl.Uniform1i( loc, 3 );
	}
	// End of Code Modification - PBR Materials
	// Code Modification - Virtual Texturing PBR: virtual texture samplers start on their own units, so a
	// surface without a virtual texture never has two sampler uniforms on one unit
	static const char *vtSamplers[VT_BIND_UNITS] = { "u_vtPageTable", "u_vtDiffuse", "u_vtNormal", "u_vtSpecular", "u_vtOrm" };
	for ( int i = 0; i < VT_BIND_UNITS; i++ ) {
		loc = rtgl.GetUniformLocation( prog, vtSamplers[i] );
		if ( loc >= 0 ) {
			rtgl.Uniform1i( loc, rtVtUnits[i] );
		}
	}
	// End of Code Modification - Virtual Texturing PBR
	rtgl.UseProgram( 0 );
	return prog;
}

static void RT_FindSurfaceLocations( void );

static bool RT_CreatePrograms( void ) {
	if ( rtb.programs[RTP_SHADOW] ) {
		return true;
	}
	if ( rtb.programsFailed ) {
		return false;
	}
	const char *vsParts[2] = { rtGlslHeader, rtGlslSurfaceVS };
	const char *shadowParts[3] = { rtGlslHeader, rtGlslCommon, rtGlslShadowFS };
	// Code Modification - Virtual Texturing PBR: virtual texture lookup helpers for the indirect pass
	const char *indirectParts[4] = { rtGlslHeader, rtGlslCommon, R_VirtualTexture_GlslHelpers( true ), rtGlslIndirectFS };
	// End of Code Modification - Virtual Texturing PBR
	const char *traceParts[3] = { rtGlslHeader, rtGlslCommon, rtGlslProbeTraceCS };
	const char *irrParts[3] = { rtGlslHeader, rtGlslCommon, rtGlslProbeUpdateCS };
	const char *depthParts[4] = { rtGlslHeader, "#define RT_PROBE_DEPTH\n", rtGlslCommon, rtGlslProbeUpdateCS };

	rtb.programs[RTP_SHADOW] = RT_LinkProgram( "shadow", RT_CompileShader( GL_VERTEX_SHADER, "surface VS", vsParts, 2 ),
		RT_CompileShader( GL_FRAGMENT_SHADER, "shadow FS", shadowParts, 3 ), 0 );
	rtb.programs[RTP_INDIRECT] = RT_LinkProgram( "indirect", RT_CompileShader( GL_VERTEX_SHADER, "surface VS", vsParts, 2 ),
		RT_CompileShader( GL_FRAGMENT_SHADER, "indirect FS", indirectParts, 4 ), 0 );
	rtb.programs[RTP_PROBE_TRACE] = RT_LinkProgram( "probe trace", 0, 0, RT_CompileShader( GL_COMPUTE_SHADER, "probe trace CS", traceParts, 3 ) );
	rtb.programs[RTP_PROBE_IRRADIANCE] = RT_LinkProgram( "probe irradiance", 0, 0, RT_CompileShader( GL_COMPUTE_SHADER, "probe irradiance CS", irrParts, 3 ) );
	rtb.programs[RTP_PROBE_DEPTH] = RT_LinkProgram( "probe depth", 0, 0, RT_CompileShader( GL_COMPUTE_SHADER, "probe depth CS", depthParts, 4 ) );

	for ( int i = 0; i < RTP_NUM; i++ ) {
		if ( !rtb.programs[i] ) {
			rtb.programsFailed = true;
			for ( int j = 0; j < RTP_NUM; j++ ) {
				if ( rtb.programs[j] ) {
					rtgl.DeleteProgram( rtb.programs[j] );
					rtb.programs[j] = 0;
				}
			}
			common->Warning( "r_rayTracing: shaders failed, ray tracing disabled" );
			return false;
		}
	}
	RT_FindSurfaceLocations();
	return true;
}

static GLint RT_Loc( GLuint prog, const char *name ) {
	return rtgl.GetUniformLocation( prog, name );
}

// per surface uniforms, looked up once after linking (the passes set them for every surface)
static struct rtSurfaceLocs_t {
	GLint	shadowModelRows;
	GLint	modelRows;
	GLint	diffuseMatrix;
	GLint	bumpMatrix;
	GLint	specularMatrix;
	GLint	diffuseColor;
	GLint	specularColor;
	GLint	vertexColor;
	GLint	options;
	GLint	pbr;		// Code Modification - PBR Materials
	GLint	vtLayers;	// Code Modification - Virtual Texturing PBR
} rtLocs;

static void RT_FindSurfaceLocations( void ) {
	const GLuint shadow = rtb.programs[RTP_SHADOW];
	const GLuint indirect = rtb.programs[RTP_INDIRECT];
	rtLocs.shadowModelRows = RT_Loc( shadow, "u_modelRows" );
	rtLocs.modelRows = RT_Loc( indirect, "u_modelRows" );
	rtLocs.diffuseMatrix = RT_Loc( indirect, "u_diffuseMatrix" );
	rtLocs.bumpMatrix = RT_Loc( indirect, "u_bumpMatrix" );
	rtLocs.specularMatrix = RT_Loc( indirect, "u_specularMatrix" );
	rtLocs.diffuseColor = RT_Loc( indirect, "u_diffuseColor" );
	rtLocs.specularColor = RT_Loc( indirect, "u_specularColor" );
	rtLocs.vertexColor = RT_Loc( indirect, "u_vertexColor" );
	rtLocs.options = RT_Loc( indirect, "u_options" );
	rtLocs.pbr = RT_Loc( indirect, "u_pbr" );	// Code Modification - PBR Materials
	rtLocs.vtLayers = RT_Loc( indirect, "u_vtLayers" );	// Code Modification - Virtual Texturing PBR
}

/*
==================
RT_UploadBuffer

Grows the buffer when needed; offset / size in bytes. Growth re-specifies the whole buffer,
the caller then uploads everything again (returns true).
==================
*/
static bool RT_EnsureBuffer( int binding, int bytes ) {
	bytes = Max( bytes, 16 );
	if ( !rtb.buffers[binding] ) {
		rtgl.GenBuffers( 1, &rtb.buffers[binding] );
	}
	rtgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, rtb.buffers[binding] );
	if ( rtb.bufferSize[binding] >= bytes ) {
		return false;
	}
	const int size = bytes + bytes / 2;
	rtgl.BufferData( GL_SHADER_STORAGE_BUFFER, size, NULL, GL_DYNAMIC_DRAW );
	rtb.bufferSize[binding] = size;
	return true;
}

static void RT_UploadSmall( int binding, const void *data, int bytes ) {
	RT_EnsureBuffer( binding, bytes );
	if ( bytes > 0 ) {
		rtgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, bytes, data );
	}
}

/*
==================
RT_ImageAverage

Average color of a 2D image from its smallest mip level (or the whole image for small images
without mips). Cached per image (images live as long as the renderer).
==================
*/
static idVec4 RT_ImageAverage( idImage *image ) {
	idVec4 result( 0.5f, 0.5f, 0.5f, 1.0f );
	if ( !image ) {
		return idVec4( 1.0f, 1.0f, 1.0f, 1.0f );
	}
	const int hash = RT_PointerHash( image );
	for ( int i = rtb.imageHash.First( hash ); i != -1; i = rtb.imageHash.Next( i ) ) {
		if ( rtb.averagedImages[i] == image ) {
			return rtb.imageAverages[i];
		}
	}
	if ( image->type == TT_2D ) {
		GL_SelectTexture( 0 );
		image->Bind();
		GLint w = 0, h = 0, maxLevel = 1000;
		qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w );
		qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h );
		qglGetTexParameteriv( GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, &maxLevel );
		if ( w > 0 && h > 0 ) {
			int level = 0;
			while ( ( w >> level ) > 1 || ( h >> level ) > 1 ) {
				level++;
			}
			GLint lw = 0;
			if ( level <= maxLevel ) {
				qglGetTexLevelParameteriv( GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &lw );
			}
			if ( lw == 1 ) {
				float texel[16];	// 1 x 1, RGBA
				qglGetTexImage( GL_TEXTURE_2D, level, GL_RGBA, GL_FLOAT, texel );
				result.Set( texel[0], texel[1], texel[2], texel[3] );
			} else if ( w * h <= 512 * 512 ) {
				idList<float> texels;
				texels.SetNum( w * h * 4 );
				qglGetTexImage( GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, texels.Ptr() );
				double sum[4] = { 0, 0, 0, 0 };
				for ( int i = 0; i < w * h; i++ ) {
					for ( int k = 0; k < 4; k++ ) {
						sum[k] += texels[i * 4 + k];
					}
				}
				result.Set( (float)( sum[0] / ( w * h ) ), (float)( sum[1] / ( w * h ) ), (float)( sum[2] / ( w * h ) ), (float)( sum[3] / ( w * h ) ) );
			}
		}
		qglGetError();
		globalImages->BindNull();
	}
	rtb.imageHash.Add( hash, rtb.averagedImages.Append( image ) );
	rtb.imageAverages.Append( result );
	return result;
}

static idVec3 RT_StageColor( const idMaterial *m, const shaderStage_t *stage ) {
	const float *regs = m->ConstantRegisters();
	if ( !regs ) {
		return idVec3( 1.0f, 1.0f, 1.0f );	// time / entity dependent colors: assume white
	}
	return idVec3( regs[stage->color.registers[0]], regs[stage->color.registers[1]], regs[stage->color.registers[2]] );
}

/*
==================
RT_ResolveMaterials

Albedo = first diffuse stage (average image color times stage color).
Emission = additive ambient stages, and the opaque base stage of unlit materials.
==================
*/
static void RT_ResolveMaterials( void ) {
	const int num = rts.materials.Num();
	if ( rts.materialsReset || rtb.resolvedMaterials > num ) {
		rtb.resolvedMaterials = 0;	// the material table was reset (map change)
		rts.materialsReset = false;
	}
	rtb.materialColors.SetNum( num * 2 );
	for ( int i = rtb.resolvedMaterials; i < num; i++ ) {
		const idMaterial *m = rts.materials[i];
		idVec3 albedo( 0.0f, 0.0f, 0.0f );
		idVec3 emissive( 0.0f, 0.0f, 0.0f );
		bool haveDiffuse = false;
		const bool lit = m->ReceivesLighting();
		for ( int s = 0; s < m->GetNumStages(); s++ ) {
			const shaderStage_t *stage = m->GetStage( s );
			if ( stage->lighting == SL_DIFFUSE && !haveDiffuse ) {
				const idVec4 avg = RT_ImageAverage( stage->texture.image );
				const idVec3 c = RT_StageColor( m, stage );
				albedo.Set( avg.x * c.x, avg.y * c.y, avg.z * c.z );
				haveDiffuse = true;
			} else if ( stage->lighting == SL_AMBIENT && stage->texture.image && !stage->texture.cinematic ) {
				const int src = stage->drawStateBits & GLS_SRCBLEND_BITS;
				const int dst = stage->drawStateBits & GLS_DSTBLEND_BITS;
				const bool additive = ( src == GLS_SRCBLEND_ONE && dst == GLS_DSTBLEND_ONE );
				const bool unlitBase = !lit && s == 0 && dst == GLS_DSTBLEND_ZERO;
				if ( additive || unlitBase ) {
					const idVec4 avg = RT_ImageAverage( stage->texture.image );
					const idVec3 c = RT_StageColor( m, stage );
					emissive += idVec3( avg.x * c.x, avg.y * c.y, avg.z * c.z );
				}
			}
		}
		// keep a little energy out of the system: no surface reflects all light
		for ( int k = 0; k < 3; k++ ) {
			albedo[k] = idMath::ClampFloat( 0.0f, 0.95f, albedo[k] );
		}
		rtb.materialColors[i * 2].Set( albedo.x, albedo.y, albedo.z, 1.0f );
		rtb.materialColors[i * 2 + 1].Set( emissive.x, emissive.y, emissive.z, 0.0f );
	}
	rtb.resolvedMaterials = num;
}

/*
==================
RT_UploadScene
==================
*/
static void RT_UploadScene( void ) {
	// geometry pools: static part only when it changed (or the buffer grew)
	const int numNodes = rts.staticNodes.Num() + rts.dynamicNodes.Num();
	const int numTris = rts.staticTris.Num() + rts.dynamicTris.Num();
	bool grewNodes = RT_EnsureBuffer( RTB_BLAS_NODES, numNodes * (int)sizeof( rtNode_t ) );
	if ( grewNodes || rts.staticDirty || rtb.gpuStaticNodes != rts.staticNodes.Num() ) {
		if ( rts.staticNodes.Num() ) {
			rtgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, rts.staticNodes.Num() * sizeof( rtNode_t ), rts.staticNodes.Ptr() );
		}
		rtb.gpuStaticNodes = rts.staticNodes.Num();
	}
	if ( rts.dynamicNodes.Num() ) {
		rtgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, rts.staticNodes.Num() * sizeof( rtNode_t ),
			rts.dynamicNodes.Num() * sizeof( rtNode_t ), rts.dynamicNodes.Ptr() );
	}
	bool grewTris = RT_EnsureBuffer( RTB_TRIS, numTris * (int)sizeof( rtTri_t ) );
	if ( grewTris || rts.staticDirty || rtb.gpuStaticTris != rts.staticTris.Num() ) {
		if ( rts.staticTris.Num() ) {
			rtgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, rts.staticTris.Num() * sizeof( rtTri_t ), rts.staticTris.Ptr() );
		}
		rtb.gpuStaticTris = rts.staticTris.Num();
	}
	if ( rts.dynamicTris.Num() ) {
		rtgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, rts.staticTris.Num() * sizeof( rtTri_t ),
			rts.dynamicTris.Num() * sizeof( rtTri_t ), rts.dynamicTris.Ptr() );
	}
	rts.staticDirty = false;

	RT_UploadSmall( RTB_INSTANCES, rts.gpuInstances.Ptr(), rts.gpuInstances.Num() * (int)sizeof( rtInstanceGPU_t ) );
	RT_UploadSmall( RTB_TLAS_NODES, rts.tlasNodes.Ptr(), rts.tlasNodes.Num() * (int)sizeof( rtNode_t ) );

	RT_ResolveMaterials();
	RT_UploadSmall( RTB_MATERIALS, rtb.materialColors.Ptr(), rtb.materialColors.Num() * (int)sizeof( idVec4 ) );

	// lights: color times the chroma of the light image (its falloff shape is analytic)
	idList<float> lightData;
	lightData.SetNum( rts.lights.Num() * RT_LIGHT_VEC4S * 4 );
	for ( int i = 0; i < rts.lights.Num(); i++ ) {
		rtLight_t l = rts.lights[i];
		const idVec4 avg = RT_ImageAverage( l.image );
		const float peak = Max( Max( avg.x, avg.y ), Max( avg.z, 1e-4f ) );
		l.data[1][0] *= avg.x / peak;
		l.data[1][1] *= avg.y / peak;
		l.data[1][2] *= avg.z / peak;
		memcpy( &lightData[i * RT_LIGHT_VEC4S * 4], l.data, sizeof( l.data ) );
	}
	RT_UploadSmall( RTB_LIGHTS, lightData.Ptr(), lightData.Num() * (int)sizeof( float ) );

	rtb.numInstances = rts.tlasNodes.Num() ? rts.gpuInstances.Num() : 0;
	rtb.numLights = rts.lights.Num();
	rtb.uploadedFrame = rts.frameCount;
	rtgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );
}

static void RT_BindBuffers( void ) {
	for ( int i = 0; i < RTB_NUM; i++ ) {
		if ( rtb.buffers[i] ) {
			rtgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, i, rtb.buffers[i] );
		}
	}
}

// Code Modification - RT GPU Refit
/*
=================================================================================

Compute BVH refit (r_rtGpuRefit)

The CPU refit of RT_UpdateDynamic copies three vertexes per triangle out of the skinned surfaces and
walks the whole tree every frame for every animated model in range. With r_rtGpuRefit the front end
only collects which triangles come from which vertexes (built once per full rebuild) and the nodes
per depth; here one dispatch per surface writes the new vertex positions into the triangle pool,
straight from the vertex cache (GPU skinned meshes never touch the CPU for this), and one dispatch
per tree depth recomputes the node bounds bottom up, both in place in the pools the traversal reads.
Full rebuilds (topology change, every r_rtRefitFrames frames) and the top level BVH stay on the CPU.
Cost: about 16 bytes of job data per refitted triangle and node uploaded per frame, two small programs,
dispatches = surfaces + tree depth (about 20 to 30).

=================================================================================
*/

static const char *rtRefitTrisSource =
	"layout( local_size_x = 64 ) in;\n"
	"layout( std430, binding = 0 ) readonly buffer Verts { float verts[]; };\n"
	"layout( std430, binding = 1 ) buffer Tris { vec4 tris[]; };\n"	// RtTri: 3 x ( position, material / flags / pad )
	"layout( std430, binding = 2 ) readonly buffer Jobs { ivec4 jobs[]; };\n"
	"uniform int u_vertexShift;\n"
	"uniform int u_firstJob;\n"
	"uniform int u_numJobs;\n"
	"uniform int u_triBase;\n"
	"uniform int u_numVerts;\n"
	"void main() {\n"
	"\tint t = int( gl_GlobalInvocationID.x );\n"
	"\tif ( t >= u_numJobs ) {\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tivec4 job = jobs[u_firstJob + t];\n"	// BVH order triangle, vertex indexes
	"\tint base = ( u_triBase + job.x ) * 3;\n"
	"\tfor ( int k = 0; k < 3; k++ ) {\n"
	"\t\tint v = job[k + 1];\n"
	"\t\tif ( v < 0 || v >= u_numVerts ) {\n"
	"\t\t\tcontinue;\n"
	"\t\t}\n"
	"\t\tint b = u_vertexShift + v * 15;\n"	// idDrawVert is 15 words, xyz first
	"\t\ttris[base + k].xyz = vec3( verts[b], verts[b + 1], verts[b + 2] );\n"	// w keeps material / flags
	"\t}\n"
	"}\n";

static const char *rtRefitNodesSource =
	"layout( local_size_x = 64 ) in;\n"
	"struct RtNode {\n"
	"\tvec3\tbmin;\n"
	"\tint\t\tleftFirst;\n"
	"\tvec3\tbmax;\n"
	"\tint\t\tcount;\n"
	"};\n"
	"layout( std430, binding = 0 ) buffer Nodes { RtNode nodes[]; };\n"
	"layout( std430, binding = 1 ) readonly buffer Tris { vec4 tris[]; };\n"
	"layout( std430, binding = 2 ) readonly buffer NodeList { ivec4 nodeList[]; };\n"	// node, node base, triangle base
	"uniform int u_first;\n"
	"uniform int u_count;\n"
	"void main() {\n"
	"\tint t = int( gl_GlobalInvocationID.x );\n"
	"\tif ( t >= u_count ) {\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tivec4 e = nodeList[u_first + t];\n"
	"\tint leftFirst = nodes[e.x].leftFirst;\n"
	"\tint count = nodes[e.x].count;\n"
	"\tvec3 bmin = vec3( 1e30 );\n"
	"\tvec3 bmax = vec3( -1e30 );\n"
	"\tif ( count > 0 ) {\n"
	"\t\tfor ( int i = 0; i < count; i++ ) {\n"
	"\t\t\tint tri = ( e.z + leftFirst + i ) * 3;\n"
	"\t\t\tfor ( int v = 0; v < 3; v++ ) {\n"
	"\t\t\t\tvec3 p = tris[tri + v].xyz;\n"
	"\t\t\t\tbmin = min( bmin, p );\n"
	"\t\t\t\tbmax = max( bmax, p );\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t} else {\n"
	"\t\tint a = e.y + leftFirst;\n"
	"\t\tbmin = min( nodes[a].bmin, nodes[a + 1].bmin );\n"
	"\t\tbmax = max( nodes[a].bmax, nodes[a + 1].bmax );\n"
	"\t}\n"
	// RT_NodeSetBounds: tiny padding so flat nodes still have a volume for the slab test
	"\tnodes[e.x].bmin = bmin - vec3( 0.001 );\n"
	"\tnodes[e.x].bmax = bmax + vec3( 0.001 );\n"
	"}\n";

static struct {
	GLuint				trisProgram;
	GLuint				nodesProgram;
	GLint				locVertexShift, locFirstJob, locNumJobs, locTriBase, locNumVerts, locFirst, locCount;
	gpuComputeBuffer_t	jobs;
	gpuComputeBuffer_t	nodeList;
} rtRefit;

static void RT_FreeGpuRefit( void ) {
	R_GpuCompute_DeleteProgram( rtRefit.trisProgram );
	R_GpuCompute_DeleteProgram( rtRefit.nodesProgram );
	R_GpuCompute_FreeBuffer( rtRefit.jobs );
	R_GpuCompute_FreeBuffer( rtRefit.nodeList );
}

static bool RT_CreateGpuRefitPrograms( void ) {
	if ( rtRefit.trisProgram && rtRefit.nodesProgram ) {
		return true;
	}
	rtRefit.trisProgram = R_GpuCompute_CreateProgram( "rt refit triangles", NULL, rtRefitTrisSource );
	rtRefit.nodesProgram = R_GpuCompute_CreateProgram( "rt refit nodes", NULL, rtRefitNodesSource );
	if ( !rtRefit.trisProgram || !rtRefit.nodesProgram ) {
		RT_FreeGpuRefit();
		rts.gpuRefitFailed = true;	// the front end refits on the CPU again from the next frame on
		return false;
	}
	rtRefit.locVertexShift = gcgl.GetUniformLocation( rtRefit.trisProgram, "u_vertexShift" );
	rtRefit.locFirstJob = gcgl.GetUniformLocation( rtRefit.trisProgram, "u_firstJob" );
	rtRefit.locNumJobs = gcgl.GetUniformLocation( rtRefit.trisProgram, "u_numJobs" );
	rtRefit.locTriBase = gcgl.GetUniformLocation( rtRefit.trisProgram, "u_triBase" );
	rtRefit.locNumVerts = gcgl.GetUniformLocation( rtRefit.trisProgram, "u_numVerts" );
	rtRefit.locFirst = gcgl.GetUniformLocation( rtRefit.nodesProgram, "u_first" );
	rtRefit.locCount = gcgl.GetUniformLocation( rtRefit.nodesProgram, "u_count" );
	return true;
}

/*
==================
RT_RunGpuRefit

Back end, right after RT_UploadScene wrote the (stale) CPU copies of the refitted entities.
==================
*/
static void RT_RunGpuRefit( void ) {
	if ( rts.gpuRefitFrame != tr.frameCount || !rts.gpuRefitDispatches.Num() ) {
		return;
	}
	if ( !rtb.buffers[RTB_BLAS_NODES] || !rtb.buffers[RTB_TRIS] || !RT_CreateGpuRefitPrograms() ) {
		return;
	}
	const GLint oldProgram = R_GpuCompute_CurrentProgram();

	// new vertex positions into the triangle pool
	R_GpuCompute_EnsureBuffer( rtRefit.jobs, GL_SHADER_STORAGE_BUFFER, rts.gpuRefitJobs.Num() * 4 );
	gcgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, rts.gpuRefitJobs.Num() * 4, rts.gpuRefitJobs.Ptr() );
	gcgl.UseProgram( rtRefit.trisProgram );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 1, rtb.buffers[RTB_TRIS] );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 2, rtRefit.jobs.buffer );
	for ( int i = 0; i < rts.gpuRefitDispatches.Num(); i++ ) {
		const rtRefitDispatch_t &d = rts.gpuRefitDispatches[i];
		int shift;
		if ( !R_GpuCompute_BindWords( 0, d.vbo, d.offset, d.numVerts * (int)sizeof( idDrawVert ), shift ) ) {
			continue;
		}
		gcgl.Uniform1i( rtRefit.locVertexShift, shift );
		gcgl.Uniform1i( rtRefit.locFirstJob, d.firstJob );
		gcgl.Uniform1i( rtRefit.locNumJobs, d.numJobs );
		gcgl.Uniform1i( rtRefit.locTriBase, d.triBase );
		gcgl.Uniform1i( rtRefit.locNumVerts, d.numVerts );
		gcgl.DispatchCompute( ( d.numJobs + 63 ) / 64, 1, 1 );
	}
	gcgl.MemoryBarrier( GL_SHADER_STORAGE_BARRIER_BIT );

	// node bounds, deepest level first
	R_GpuCompute_EnsureBuffer( rtRefit.nodeList, GL_SHADER_STORAGE_BUFFER, rts.gpuRefitNodes.Num() * 4 );
	gcgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, rts.gpuRefitNodes.Num() * 4, rts.gpuRefitNodes.Ptr() );
	gcgl.UseProgram( rtRefit.nodesProgram );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 0, rtb.buffers[RTB_BLAS_NODES] );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 1, rtb.buffers[RTB_TRIS] );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 2, rtRefit.nodeList.buffer );
	for ( int l = 0; l < rts.gpuRefitLevels.Num(); l += 2 ) {
		const int count = rts.gpuRefitLevels[l + 1];
		if ( !count ) {
			continue;
		}
		gcgl.Uniform1i( rtRefit.locFirst, rts.gpuRefitLevels[l] );
		gcgl.Uniform1i( rtRefit.locCount, count );
		gcgl.DispatchCompute( ( count + 63 ) / 64, 1, 1 );
		gcgl.MemoryBarrier( GL_SHADER_STORAGE_BARRIER_BIT );
	}

	gcgl.UseProgram( oldProgram );
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );
	// the ray tracing passes rebind their buffers (RT_BindBuffers) before they read the pools
}
// End of Code Modification - RT GPU Refit

/*
=================================================================================

Probes

=================================================================================
*/

static void RT_FreeProbes( void ) {
	if ( rtb.irradianceTex ) {
		qglDeleteTextures( 1, &rtb.irradianceTex );
		rtb.irradianceTex = 0;
	}
	if ( rtb.depthTex ) {
		qglDeleteTextures( 1, &rtb.depthTex );
		rtb.depthTex = 0;
	}
	rtb.probesValid = false;
}

static GLuint RT_CreateAtlas( int w, int h, GLenum internalFormat, GLenum format ) {
	GLuint tex = 0;
	qglGenTextures( 1, &tex );
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0 );
	qglTexImage2D( GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, GL_FLOAT, NULL );
	backEnd.glState.tmu[0].current2DMap = tex;
	globalImages->BindNull();
	return tex;
}

/*
==================
RT_EnsureProbes

(Re)allocates the atlases, ray buffer and probe state when the probe settings change.
New probes start invalid (state w = 0) and are skipped by lookups until traced once.
==================
*/
static bool RT_EnsureProbes( void ) {
	const int gx = r_rtgiGridX.GetInteger();
	const int gy = r_rtgiGridY.GetInteger();
	const int gz = r_rtgiGridZ.GetInteger();
	const int cascades = r_rtgiCascades.GetInteger();
	const int rays = ( ( r_rtgiRays.GetInteger() + 63 ) / 64 ) * 64;
	if ( rtb.probesValid && gx == rtb.gridX && gy == rtb.gridY && gz == rtb.gridZ && cascades == rtb.cascades && rays == rtb.rays ) {
		return true;
	}
	RT_FreeProbes();
	rtb.gridX = gx;
	rtb.gridY = gy;
	rtb.gridZ = gz;
	rtb.cascades = cascades;
	rtb.rays = rays;
	rtb.irrWidth = gx * gy * 8;
	rtb.irrHeight = gz * cascades * 8;
	rtb.depthWidth = gx * gy * 16;
	rtb.depthHeight = gz * cascades * 16;
	if ( rtb.depthWidth > glConfig.maxTextureSize || rtb.depthHeight > glConfig.maxTextureSize ) {
		common->Warning( "r_rtGI: probe atlas %dx%d is too large, reduce r_rtgiGridX/Y", rtb.depthWidth, rtb.depthHeight );
		return false;
	}
	rtb.irradianceTex = RT_CreateAtlas( rtb.irrWidth, rtb.irrHeight, GL_RGBA16F, GL_RGBA );
	rtb.depthTex = RT_CreateAtlas( rtb.depthWidth, rtb.depthHeight, GL_RG16F, GL_RG );

	const int probes = gx * gy * gz * cascades;
	idList<int> zeros;
	zeros.SetNum( probes * 4 );
	memset( zeros.Ptr(), 0, zeros.Num() * sizeof( int ) );
	rtb.bufferSize[RTB_PROBE_STATE] = 0;
	RT_UploadSmall( RTB_PROBE_STATE, zeros.Ptr(), zeros.Num() * (int)sizeof( int ) );
	RT_EnsureBuffer( RTB_PROBE_RAYS, gx * gy * gz * rays * 16 );
	rtgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );
	qglGetError();
	rtb.probesValid = true;
	return true;
}

static void RT_BindProbeTextures( void ) {
	GL_SelectTexture( RT_UNIT_PROBE_IRRADIANCE );
	qglBindTexture( GL_TEXTURE_2D, rtb.irradianceTex );
	backEnd.glState.tmu[RT_UNIT_PROBE_IRRADIANCE].current2DMap = rtb.irradianceTex;
	GL_SelectTexture( RT_UNIT_PROBE_DEPTH );
	qglBindTexture( GL_TEXTURE_2D, rtb.depthTex );
	backEnd.glState.tmu[RT_UNIT_PROBE_DEPTH].current2DMap = rtb.depthTex;
	GL_SelectTexture( 0 );
}

static void RT_UnbindProbeTextures( void ) {
	GL_SelectTexture( RT_UNIT_PROBE_IRRADIANCE );
	globalImages->BindNull();
	GL_SelectTexture( RT_UNIT_PROBE_DEPTH );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
}

// uniforms of common.glsl used by every program
static void RT_SetCommonUniforms( GLuint prog ) {
	rtgl.Uniform1i( RT_Loc( prog, "u_numLights" ), rtb.numLights );
	rtgl.Uniform1i( RT_Loc( prog, "u_numInstances" ), rtb.numInstances );

	const bool probes = r_rtGI.GetBool() && rtb.probesValid;
	GLint grid[4] = { rtb.gridX, rtb.gridY, rtb.gridZ, rtb.cascades };
	rtgl.Uniform4iv( RT_Loc( prog, "u_probeGrid" ), 1, grid );
	rtgl.Uniform4f( RT_Loc( prog, "u_probeSpacing" ), rtb.spacing[0], rtb.spacing[1], rtb.spacing[2], rtb.spacing[3] );
	rtgl.Uniform4iv( RT_Loc( prog, "u_probeBase" ), RT_MAX_CASCADES, &rtb.base[0][0] );
	if ( probes ) {
		rtgl.Uniform4f( RT_Loc( prog, "u_probeAtlas" ), 1.0f / rtb.irrWidth, 1.0f / rtb.irrHeight, 1.0f / rtb.depthWidth, 1.0f / rtb.depthHeight );
	}
	rtgl.Uniform4f( RT_Loc( prog, "u_probeParms" ), r_rtgiNormalBias.GetFloat(), r_rtgiViewBias.GetFloat(), probes ? 1.0f : 0.0f, 3.0f );
	rtgl.Uniform4f( RT_Loc( prog, "u_hitParms" ), r_rtgiBounce.GetFloat(), r_rtgiEmissive.GetFloat(),
		Max( r_rtShadowBias.GetFloat(), 0.01f ), r_rtReflectionLights.GetBool() ? 1.0f : 0.0f );
	idVec3 sky( 0.0f, 0.0f, 0.0f );
	sscanf( r_rtgiSkyColor.GetString(), "%f %f %f", &sky.x, &sky.y, &sky.z );
	rtgl.Uniform3f( RT_Loc( prog, "u_skyColor" ), sky.x, sky.y, sky.z );
}

/*
==================
RT_UpdateProbes

Scrolls the cascades with the camera and re-traces one of them (all with r_rtgiUpdateAll).
==================
*/
static void RT_UpdateProbes( void ) {
	if ( !RT_EnsureProbes() ) {
		return;
	}
	for ( int c = 0; c < RT_MAX_CASCADES; c++ ) {
		rtb.spacing[c] = Max( r_rtgiProbeSpacing.GetFloat(), 1.0f ) * (float)( 1 << c );
		const int dims[3] = { rtb.gridX, rtb.gridY, rtb.gridZ };
		for ( int k = 0; k < 3; k++ ) {
			rtb.base[c][k] = (int)idMath::Floor( rts.viewOrigin[k] / rtb.spacing[c] ) - dims[k] / 2;
		}
		rtb.base[c][3] = 0;
	}

	// a new random rotation of the ray set every update, so probes converge to the full sphere
	idVec3 axis( rtb.random.CRandomFloat(), rtb.random.CRandomFloat(), rtb.random.CRandomFloat() );
	if ( !axis.Normalize() ) {
		axis.Set( 0.0f, 0.0f, 1.0f );
	}
	idRotation rot( vec3_origin, axis, rtb.random.RandomFloat() * 360.0f );
	rtb.rayRotation = rot.ToMat3();
	float rotation[9];
	for ( int r = 0; r < 3; r++ ) {
		for ( int k = 0; k < 3; k++ ) {
			rotation[k * 3 + r] = rtb.rayRotation[r][k];	// column major for GLSL, transpose = false
		}
	}

	const int slots = rtb.gridX * rtb.gridY * rtb.gridZ;
	const float maxProbeDistance = 1.5f;	// in units of the cascade spacing

	RT_BindBuffers();
	RT_BindProbeTextures();

	const int first = r_rtgiUpdateAll.GetBool() ? 0 : rtb.updateCounter % rtb.cascades;
	const int last = r_rtgiUpdateAll.GetBool() ? rtb.cascades - 1 : first;
	rtb.updateCounter++;
	for ( int c = first; c <= last; c++ ) {
		// trace
		GLuint prog = rtb.programs[RTP_PROBE_TRACE];
		rtgl.UseProgram( prog );
		RT_SetCommonUniforms( prog );
		rtgl.Uniform1i( RT_Loc( prog, "u_cascade" ), c );
		rtgl.Uniform1i( RT_Loc( prog, "u_raysPerProbe" ), rtb.rays );
		rtgl.UniformMatrix3fv( RT_Loc( prog, "u_rayRotation" ), 1, GL_FALSE, rotation );
		rtgl.Uniform1f( RT_Loc( prog, "u_maxRayDistance" ), rtb.spacing[c] * (float)Max( rtb.gridX, Max( rtb.gridY, rtb.gridZ ) ) );
		rtgl.DispatchCompute( slots, rtb.rays / 64, 1 );
		rtgl.MemoryBarrier( GL_SHADER_STORAGE_BARRIER_BIT );

		// blend irradiance, then visibility (the visibility pass also marks the probes valid)
		for ( int pass = 0; pass < 2; pass++ ) {
			prog = rtb.programs[pass == 0 ? RTP_PROBE_IRRADIANCE : RTP_PROBE_DEPTH];
			rtgl.UseProgram( prog );
			RT_SetCommonUniforms( prog );
			rtgl.Uniform1i( RT_Loc( prog, "u_cascade" ), c );
			rtgl.Uniform1i( RT_Loc( prog, "u_raysPerProbe" ), rtb.rays );
			rtgl.UniformMatrix3fv( RT_Loc( prog, "u_rayRotation" ), 1, GL_FALSE, rotation );
			rtgl.Uniform1f( RT_Loc( prog, "u_hysteresis" ), r_rtgiHysteresis.GetFloat() );
			rtgl.Uniform1f( RT_Loc( prog, "u_maxProbeDistance" ), rtb.spacing[c] * maxProbeDistance );
			rtgl.Uniform1f( RT_Loc( prog, "u_depthSharpness" ), 50.0f );
			if ( pass == 0 ) {
				rtgl.BindImageTexture( 0, rtb.irradianceTex, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA16F );
			} else {
				rtgl.BindImageTexture( 0, rtb.depthTex, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RG16F );
			}
			rtgl.DispatchCompute( slots, 1, 1 );
			rtgl.MemoryBarrier( GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT );
		}
	}
	rtgl.BindImageTexture( 0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA16F );
	rtgl.UseProgram( 0 );
	RT_UnbindProbeTextures();
}

/*
=================================================================================

Back end entry points

=================================================================================
*/

static bool RT_ViewUsesScene( void ) {
	return backEnd.viewDef && rtb.supported && rtb.uploadedFrame == tr.frameCount && rts.frameCount == tr.frameCount
		&& backEnd.viewDef->renderWorld == rts.world && !rtb.programsFailed;
}

/*
==================
RB_RayTrace_BeginView

Start of RB_ARB2_DrawInteractions: the first view of the frame that shows the gathered world
uploads the scene and updates the probes; later views (subviews) reuse them.
==================
*/
void RB_RayTrace_BeginView( void ) {
	if ( !r_rayTracing.GetBool() || !rtb.supported || rts.frameCount != tr.frameCount ) {
		return;
	}
	if ( !backEnd.viewDef || backEnd.viewDef->renderWorld != rts.world ) {
		return;
	}
	if ( rtb.uploadedFrame == tr.frameCount ) {
		return;
	}
	if ( !RT_CreatePrograms() ) {
		return;
	}
	RT_UploadScene();
	// Code Modification - RT GPU Refit: refit the BVHs of the animated models on the GPU (r_rtGpuRefit).
	RT_RunGpuRefit();
	// End of Code Modification - RT GPU Refit
	if ( r_rtGI.GetBool() ) {
		RT_UpdateProbes();
	} else if ( rtb.probesValid ) {
		RT_FreeProbes();	// GI switched off: release the atlases, nothing samples them
	}

	if ( r_rtDebug.GetInteger() == 1 && Sys_Milliseconds() - rtb.lastStatTime > 1000 ) {
		rtb.lastStatTime = Sys_Milliseconds();
		common->Printf( "rt: %d instances, %d static + %d dynamic tris, %d tlas nodes, %d lights, %d materials, built %d / refit %d tris\n",
			rts.gpuInstances.Num(), rts.staticTris.Num(), rts.dynamicTris.Num(), rts.tlasNodes.Num(), rts.lights.Num(),
			rts.materials.Num(), rts.statBuiltTris, rts.statRefitTris );
		// Code Modification - RT GPU Refit
		if ( r_rtGpuRefit.GetBool() ) {
			common->Printf( "rt: GPU refit %d tris, %d nodes, %d dispatches\n", rts.statGpuRefitTris, rts.gpuRefitNodes.Num() / 4, rts.gpuRefitDispatches.Num() );
		}
		// End of Code Modification - RT GPU Refit
	}
	backEnd.glState.forceGlState = true;
}

bool R_RayTrace_ReplacesStencilShadows( void ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	return r_rayTracing.GetBool() && r_rtShadows.GetBool() && RT_CheckSupport() && !rtb.programsFailed;
}

bool R_RayTrace_ShadowsLight( const viewLight_t *vLight ) {
	if ( !R_RayTrace_ReplacesStencilShadows() || !vLight || !vLight->lightDef ) {
		return false;
	}
	return !vLight->lightDef->parms.noShadows && vLight->lightShader && vLight->lightShader->LightCastsShadows();
}

bool R_RayTrace_SkipAmbientLight( const viewLight_t *vLight ) {
	return r_rayTracing.GetBool() && r_rtGI.GetBool() && !r_rtgiAmbientLights.GetBool()
		&& vLight && vLight->lightShader && vLight->lightShader->IsAmbientLight() && rtb.supported && !rtb.programsFailed;
}

static void RT_SetModelRows( GLint loc, const float m[16] ) {
	const float rows[12] = {
		m[0], m[4], m[8], m[12],
		m[1], m[5], m[9], m[13],
		m[2], m[6], m[10], m[14]
	};
	rtgl.Uniform4fv( loc, 3, rows );
}

static void RT_SetSurfaceSpace( const drawSurf_t *surf ) {
	if ( surf->space != backEnd.currentSpace ) {
		backEnd.currentSpace = surf->space;
		qglLoadMatrixf( surf->space->modelViewMatrix );
	}
	if ( r_useScissor.GetBool() && !backEnd.currentScissor.Equals( surf->scissorRect ) ) {
		backEnd.currentScissor = surf->scissorRect;
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}
}

static void RT_BindSurfaceVertices( const srfTriangles_t *tri ) {
	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
	qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
	qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
	qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
	qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
}

static void RT_EnableSurfaceArrays( bool enable ) {
	if ( enable ) {
		qglEnableVertexAttribArrayARB( 8 );
		qglEnableVertexAttribArrayARB( 9 );
		qglEnableVertexAttribArrayARB( 10 );
		qglEnableVertexAttribArrayARB( 11 );
		qglEnableClientState( GL_COLOR_ARRAY );
	} else {
		qglDisableVertexAttribArrayARB( 8 );
		qglDisableVertexAttribArrayARB( 9 );
		qglDisableVertexAttribArrayARB( 10 );
		qglDisableVertexAttribArrayARB( 11 );
		qglDisableClientState( GL_COLOR_ARRAY );
	}
}

static void RT_DrawShadowSurfaces( const drawSurf_t *surf, GLuint prog, unsigned int reject ) {
	const GLint locRows = rtLocs.shadowModelRows;
	rtgl.Uniform1ui( RT_Loc( prog, "u_reject" ), reject );
	for ( ; surf; surf = surf->nextOnLight ) {
		const srfTriangles_t *tri = surf->geo;
		if ( !tri || !tri->ambientCache ) {
			continue;
		}
		RT_SetSurfaceSpace( surf );
		if ( surf->space->weaponDepthHack ) {
			RB_EnterWeaponDepthHack();
		}
		if ( surf->space->modelDepthHack ) {
			RB_EnterModelDepthHack( surf->space->modelDepthHack );
		}
		RT_SetModelRows( locRows, surf->space->modelMatrix );
		RT_BindSurfaceVertices( tri );
		RB_DrawElementsWithCounters( tri );
		if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
			RB_LeaveDepthHack();
		}
	}
}

/*
==================
RB_RayTrace_PrepareLight

Called for every light of the multipass loop before the shadow map path. Writes the ray traced
shadow term into destination alpha for the light's opaque receivers (same contract as
RB_ShadowMap_PrepareLight).
==================
*/
shadowMapLightResult_t RB_RayTrace_PrepareLight( const viewLight_t *vLight ) {
	if ( !r_rayTracing.GetBool() || !r_rtShadows.GetBool() || !RT_ViewUsesScene() ) {
		return SM_LIGHT_NOT_USED;
	}
	if ( vLight->lightShader->IsAmbientLight() ) {
		return SM_LIGHT_UNSHADOWED;
	}
	if ( !R_RayTrace_ShadowsLight( vLight ) ) {
		return SM_LIGHT_UNSHADOWED;
	}
	if ( !vLight->localInteractions && !vLight->globalInteractions ) {
		return SM_LIGHT_UNSHADOWED;
	}

	const GLuint prog = rtb.programs[RTP_SHADOW];
	GL_State( GLS_COLORMASK | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );
	qglStencilFunc( GL_ALWAYS, 128, 255 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	rtgl.UseProgram( prog );
	RT_BindBuffers();
	RT_SetCommonUniforms( prog );
	rtgl.Uniform3f( RT_Loc( prog, "u_lightOrigin" ), vLight->globalLightOrigin.x, vLight->globalLightOrigin.y, vLight->globalLightOrigin.z );
	// parallel lights sit 100000 units away (R_DeriveLightData), scale the softness with them
	float softness = r_rtShadowSoftness.GetFloat();
	if ( vLight->lightDef->parms.parallel ) {
		softness *= 100.0f;
	}
	rtgl.Uniform4f( RT_Loc( prog, "u_shadowParms" ), (float)r_rtShadowSamples.GetInteger(), Max( softness, 0.0f ),
		Max( r_rtShadowBias.GetFloat(), 0.01f ), (float)( tr.frameCount & 1023 ) );

	RT_EnableSurfaceArrays( true );
	// NOSELFSHADOW receivers don't see the shadows of NOSELFSHADOW casters (the "local" shadows)
	RT_DrawShadowSurfaces( vLight->localInteractions, prog, RT_NOSELFSHADOW );
	RT_DrawShadowSurfaces( vLight->globalInteractions, prog, 0 );
	RT_EnableSurfaceArrays( false );
	rtgl.UseProgram( 0 );

	// the interaction code changes the scissor per surface, start it from the light's again
	backEnd.currentScissor = vLight->scissorRect;
	if ( r_useScissor.GetBool() ) {
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}
	return SM_LIGHT_MASKED;
}

/*
==================
RT_DrawIndirectSurface
==================
*/
static void RT_DrawIndirectSurface( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const srfTriangles_t *tri = surf->geo;
	if ( !shader || !tri || !tri->ambientCache || !tri->numIndexes ) {
		return;
	}
	if ( !shader->ReceivesLighting() || shader->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float *regs = surf->shaderRegisters;

	idImage *diffuse = NULL, *bump = NULL, *specular = NULL;
	idVec4 diffuseMatrix[2], bumpMatrix[2], specularMatrix[2];
	float diffuseColor[4] = { 0, 0, 0, 0 }, specularColor[4] = { 0, 0, 0, 0 };
	stageVertexColor_t vertexColor = SVC_IGNORE;
	for ( int i = 0; i < 2; i++ ) {
		diffuseMatrix[i].Zero();
		bumpMatrix[i].Zero();
		specularMatrix[i].Zero();
	}
	for ( int s = 0; s < shader->GetNumStages(); s++ ) {
		const shaderStage_t *stage = shader->GetStage( s );
		if ( !regs[stage->conditionRegister] ) {
			continue;
		}
		if ( stage->lighting == SL_BUMP && !bump ) {
			R_SetDrawInteraction( stage, regs, &bump, bumpMatrix, NULL );
		} else if ( stage->lighting == SL_DIFFUSE && !diffuse ) {
			R_SetDrawInteraction( stage, regs, &diffuse, diffuseMatrix, diffuseColor );
			vertexColor = stage->vertexColor;
		} else if ( stage->lighting == SL_SPECULAR && !specular ) {
			R_SetDrawInteraction( stage, regs, &specular, specularMatrix, specularColor );
		}
	}
	const bool gi = r_rtGI.GetBool() && diffuse != NULL;
	// Code Modification - Virtual Texturing PBR: virtual textured surfaces read their layers here; one
	// with an ORM layer is PBR like a pbrMap material (the program is current, so the uniforms can be set)
	const int vtLayers = RB_VirtualTexture_BindSurface( surf, rtb.programs[RTP_INDIRECT], rtVtUnits );
	if ( vtLayers == 0 ) {
		rtgl.Uniform4f( rtLocs.vtLayers, 0.0f, 0.0f, 0.0f, 0.0f );
	}
	const bool vtOrm = ( vtLayers & VT_LAYER_BIT_ORM ) != 0;
	// End of Code Modification - Virtual Texturing PBR
	// Code Modification - PBR Materials: a PBR surface reflects without a specular map
	const bool pbr = r_pbr.GetBool() && ( shader->HasPBR() || vtOrm ) && diffuse != NULL;	// Code Modification - Virtual Texturing PBR: || vtOrm
	const bool reflections = r_rtReflections.GetBool() && ( specular != NULL || pbr );
	// End of Code Modification - PBR Materials
	if ( !gi && !reflections ) {
		return;
	}

	RT_SetSurfaceSpace( surf );
	if ( surf->space->weaponDepthHack ) {
		RB_EnterWeaponDepthHack();
	}
	if ( surf->space->modelDepthHack ) {
		RB_EnterModelDepthHack( surf->space->modelDepthHack );
	}

	GL_SelectTexture( 0 );
	if ( diffuse ) {
		diffuse->Bind();
	} else {
		globalImages->blackImage->Bind();
	}
	GL_SelectTexture( 1 );
	if ( bump ) {
		bump->Bind();
	} else {
		globalImages->flatNormalMap->Bind();
	}
	GL_SelectTexture( 2 );
	if ( specular ) {
		specular->Bind();
	} else {
		globalImages->blackImage->Bind();
	}
	// Code Modification - PBR Materials
	GL_SelectTexture( 3 );
	if ( pbr ) {
		shader->GetPBRImage()->Bind();
	} else {
		globalImages->whiteImage->Bind();
	}
	rtgl.Uniform4f( rtLocs.pbr, pbr ? 1.0f : 0.0f, shader->GetPBRRoughness(), shader->GetPBRMetalness(),
		idMath::ClampFloat( 0.01f, 1.0f, r_pbrMaxRoughness.GetFloat() ) );
	// End of Code Modification - PBR Materials
	GL_SelectTexture( 0 );

	RT_SetModelRows( rtLocs.modelRows, surf->space->modelMatrix );
	rtgl.Uniform4fv( rtLocs.diffuseMatrix, 2, diffuseMatrix[0].ToFloatPtr() );
	rtgl.Uniform4fv( rtLocs.bumpMatrix, 2, bumpMatrix[0].ToFloatPtr() );
	rtgl.Uniform4fv( rtLocs.specularMatrix, 2, specularMatrix[0].ToFloatPtr() );
	rtgl.Uniform4fv( rtLocs.diffuseColor, 1, diffuseColor );
	rtgl.Uniform4fv( rtLocs.specularColor, 1, specularColor );
	switch ( vertexColor ) {
	case SVC_MODULATE:
		rtgl.Uniform2f( rtLocs.vertexColor, 1.0f, 0.0f );
		break;
	case SVC_INVERSE_MODULATE:
		rtgl.Uniform2f( rtLocs.vertexColor, -1.0f, 1.0f );
		break;
	default:
		rtgl.Uniform2f( rtLocs.vertexColor, 0.0f, 1.0f );
		break;
	}
	rtgl.Uniform4f( rtLocs.options, bump ? 1.0f : 0.0f, gi ? r_rtgiScale.GetFloat() : 0.0f,
		reflections ? r_rtReflectionScale.GetFloat() : 0.0f, r_rtDebug.GetInteger() == 2 ? 1.0f : 0.0f );

	RT_BindSurfaceVertices( tri );
	RB_DrawElementsWithCounters( tri );

	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		RB_LeaveDepthHack();
	}
}

/*
==================
RB_RayTrace_DrawIndirect

After the light loop of RB_ARB2_DrawInteractions: adds probe GI and ray traced reflections to the
opaque surfaces of the view (additive, depth EQUAL, like a light pass).
==================
*/
void RB_RayTrace_DrawIndirect( void ) {
	if ( !r_rayTracing.GetBool() || !( r_rtGI.GetBool() || r_rtReflections.GetBool() ) || !RT_ViewUsesScene() ) {
		return;
	}
	if ( r_rtGI.GetBool() && !rtb.probesValid ) {
		return;
	}
	const viewDef_t *viewDef = backEnd.viewDef;
	if ( !viewDef->numDrawSurfs ) {
		return;
	}

	const GLuint prog = rtb.programs[RTP_INDIRECT];
	GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );
	qglStencilFunc( GL_ALWAYS, 128, 255 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	rtgl.UseProgram( prog );
	RT_BindBuffers();
	if ( rtb.probesValid ) {
		RT_BindProbeTextures();
	}
	RT_SetCommonUniforms( prog );
	rtgl.Uniform3f( RT_Loc( prog, "u_viewOrigin" ), viewDef->renderView.vieworg.x, viewDef->renderView.vieworg.y, viewDef->renderView.vieworg.z );
	rtgl.Uniform4f( RT_Loc( prog, "u_reflectParms" ), r_rtReflectionThreshold.GetFloat(), r_rtReflectionDistance.GetFloat(),
		r_rtReflectionRoughness.GetFloat(), (float)( tr.frameCount & 1023 ) );
	float gamma[4];
	R_PostProcess_GetShaderGammaBrightness( gamma );
	rtgl.Uniform4fv( RT_Loc( prog, "u_gammaBrightness" ), 1, gamma );
	rtgl.Uniform1f( RT_Loc( prog, "u_gammaInShader" ), r_gammaInShader.GetBool() ? 1.0f : 0.0f );

	RT_EnableSurfaceArrays( true );
	for ( int i = 0; i < viewDef->numDrawSurfs; i++ ) {
		RT_DrawIndirectSurface( viewDef->drawSurfs[i] );
	}
	RT_EnableSurfaceArrays( false );

	rtgl.UseProgram( 0 );
	// Code Modification - Virtual Texturing PBR: page tables and caches of virtual textured surfaces
	RB_VirtualTexture_UnbindUnits( rtVtUnits );
	// End of Code Modification - Virtual Texturing PBR
	// Code Modification - PBR Materials: unit 3 held the ORM maps
	GL_SelectTexture( 3 );
	globalImages->BindNull();
	// End of Code Modification - PBR Materials
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	if ( rtb.probesValid ) {
		RT_UnbindProbeTextures();
	}
	GL_SelectTexture( 0 );
	globalImages->BindNull();
	backEnd.glState.forceGlState = true;
}

/*
=================================================================================

Init / shutdown

=================================================================================
*/

static void R_RayTraceInfo_f( const idCmdArgs &args ) {
	if ( !rtb.checked ) {
		common->Printf( "Ray tracing has not been enabled yet (r_rayTracing 0)\n" );
		return;
	}
	common->Printf( "Ray tracing: %s\n", rtb.supported ? ( rtb.programsFailed ? "shaders failed" : "available" ) : "not supported" );
	common->Printf( "  static: %d models, %d nodes, %d tris (%.1f MB)\n", rts.staticEntries.Num(), rts.staticNodes.Num(), rts.staticTris.Num(),
		( rts.staticNodes.Num() * sizeof( rtNode_t ) + rts.staticTris.Num() * sizeof( rtTri_t ) ) / ( 1024.0f * 1024.0f ) );
	common->Printf( "  dynamic: %d entities, %d nodes, %d tris\n", rts.dynamicEntries.Num(), rts.dynamicNodes.Num(), rts.dynamicTris.Num() );
	common->Printf( "  frame: %d instances, %d tlas nodes, %d lights, %d materials\n", rts.gpuInstances.Num(), rts.tlasNodes.Num(), rts.lights.Num(), rts.materials.Num() );
	if ( rtb.probesValid ) {
		common->Printf( "  probes: %d x %d x %d x %d cascades, %d rays, spacing %.0f\n", rtb.gridX, rtb.gridY, rtb.gridZ, rtb.cascades, rtb.rays, rtb.spacing[0] );
	}
}

static void R_RayTraceReload_f( const idCmdArgs &args ) {
	R_RayTrace_ShutdownGL();
	R_RayTrace_FreeWorld( NULL );
}

void R_RayTrace_InitGL( void ) {
	static bool commandsAdded = false;
	if ( !commandsAdded ) {
		cmdSystem->AddCommand( "rtInfo", R_RayTraceInfo_f, CMD_FL_RENDERER, "prints ray tracing scene and probe statistics" );
		cmdSystem->AddCommand( "rtReload", R_RayTraceReload_f, CMD_FL_RENDERER, "rebuilds the ray tracing scene and shaders" );
		commandsAdded = true;
	}
	rts.frameCount = -1;
	rtb.uploadedFrame = -1;
	// nothing else: entry points, shaders and buffers are created the first time r_rayTracing is used
}

void R_RayTrace_ShutdownGL( void ) {
	if ( rtb.supported ) {
		for ( int i = 0; i < RTP_NUM; i++ ) {
			if ( rtb.programs[i] ) {
				rtgl.DeleteProgram( rtb.programs[i] );
				rtb.programs[i] = 0;
			}
		}
		for ( int i = 0; i < RTB_NUM; i++ ) {
			if ( rtb.buffers[i] ) {
				rtgl.DeleteBuffers( 1, &rtb.buffers[i] );
				rtb.buffers[i] = 0;
			}
			rtb.bufferSize[i] = 0;
		}
		RT_FreeProbes();
	}
	// Code Modification - RT GPU Refit
	RT_FreeGpuRefit();
	rts.gpuRefitFailed = false;
	// End of Code Modification - RT GPU Refit
	rtb.checked = false;
	rtb.supported = false;
	rtb.programsFailed = false;
	rtb.gpuStaticNodes = -1;
	rtb.gpuStaticTris = -1;
	rtb.resolvedMaterials = 0;
	rtb.materialColors.Clear();
	rtb.averagedImages.Clear();
	rtb.imageAverages.Clear();
	rtb.imageHash.Clear();
	rtb.uploadedFrame = -1;
	rts.staticDirty = true;
	rts.frameCount = -1;
}

// End of Code Modification - Ray Tracing
