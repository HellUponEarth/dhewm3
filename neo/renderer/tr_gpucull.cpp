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

// Code Modification - GPU Culling: GPU driven frustum + Hi-Z occlusion culling with indirect draws (whole file is new).
//
// Why this exists
// ---------------
// The front end only culls whole surfaces against the view frustum and the portal areas, so every
// surface behind a wall in the same area is still drawn: once in the depth prepass, then once per
// light that touches it, then in the ambient / blend passes. idTech 7 ("Rendering the Hellscape of
// Doom Eternal", SIGGRAPH 2020) culls on the GPU instead: a compute shader tests the bounds of every
// draw against the view frustum and a hierarchical depth buffer (Hi-Z) and writes indirect draw
// commands, so occluded geometry costs no vertex or raster work and the CPU never waits for the
// result.
//
// What this does
// --------------
// * Hi-Z: after the depth prepass the depth buffer of the view is copied into a texture and reduced
//   by compute shaders into an R32F mip chain where every texel holds the FARTHEST depth of the
//   texels it covers. A box whose nearest depth is farther than that is hidden.
// * Merged depth prepass (r_gpuCullPrepass, needs r_drawMerge 1): every surface of a merged group
//   gets its own indirect command, and a group is drawn with one glMultiDrawElementsIndirect.
//   Two phase culling, as in idTech 7 / "GPU-Driven Rendering Pipelines" (Haar & Aaltonen, 2015):
//   phase 1 tests against the frustum and the PREVIOUS frame's Hi-Z (current bounds, previous view
//   projection) and draws what passes; then the Hi-Z of this frame is built and phase 2 draws the
//   surfaces phase 1 rejected that are visible after all. The final depth buffer is therefore
//   exactly the one of the original pass, even when the camera teleports.
// * Light and shader passes (r_gpuCullPasses, needs r_useIndexBuffers 1): every surface of the
//   view and every light interaction surface gets an indirect command culled against THIS view's
//   Hi-Z (exact, nothing is drawn later that could be hidden by depth that doesn't exist yet).
//   RB_ARB2_DrawInteraction() and the standard stage path of RB_STD_T_RenderShaderPasses() then
//   draw the surface with glDrawElementsIndirect instead of glDrawElements. A culled surface becomes
//   a draw with zero instances: no vertex shading, no rasterization, no per light fill. Culling is
//   exact because these passes only draw where the surface passes a LEQUAL / EQUAL depth test
//   against the prepass depth, and the depth buffer only gets nearer while the view is drawn.
//
// What is never culled
// --------------------
// Stencil shadow volumes and shadow map casters (they are visible from the light, not the camera),
// stages with depthFunc always, new style (vertex / fragment program) stages, deformed surfaces
// (their bounds are not computed), surfaces with empty or all zero bounds (GUI surfaces), weapon /
// model depth hack spaces, views with r_singleTriangle, and every surface whose vertexes or indexes
// are not in vertex buffer objects. Those draw exactly like the original renderer.
//
// Cost
// ----
// r_gpuCulling 0 (the default) allocates nothing and costs one cvar check per depth prepass, per
// interaction draw and per stage draw.
// r_gpuCulling 1: GPU memory of one depth texture and two R32F Hi-Z mip chains of the view size
// (about 4 + 2 x 5.3 bytes per pixel), a copy of the depth buffer plus about log2(size) small compute
// dispatches per culled view, one culling dispatch per phase (one thread per surface) and 20 bytes
// of indirect command + 48 bytes of bounds per surface per view. CPU: building the object list
// (bounds copy and a hash lookup per draw) instead of nothing. The prepass occlusion test of phase 1
// keeps last frame's Hi-Z, so the camera's main view is never culled from stale data alone.

#include "sys/platform.h"
#include "framework/Common.h"

#include "renderer/tr_local.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_postprocess.h"

idCVar r_gpuCulling( "r_gpuCulling", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = GPU driven culling: compute shader frustum + Hi-Z occlusion culling of surfaces with indirect draws "
	"(needs OpenGL 4.3), 0 = original CPU culling only" );
idCVar r_gpuCullPrepass( "r_gpuCullPrepass", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = cull the merged depth prepass (needs r_drawMerge 1) in two phases against last frame's and this "
	"frame's Hi-Z, drawn with glMultiDrawElementsIndirect" );
idCVar r_gpuCullPasses( "r_gpuCullPasses", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = cull light interactions and shader passes against this view's Hi-Z, drawn with glDrawElementsIndirect "
	"(needs r_useIndexBuffers 1)" );
idCVar r_gpuCullOcclusion( "r_gpuCullOcclusion", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = Hi-Z occlusion culling, 0 = frustum culling only (debugging)" );
idCVar r_gpuCullDepthBias( "r_gpuCullDepthBias", "0.00001", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"a box is hidden only when its nearest depth is farther than the Hi-Z depth plus this (window depth units)" );
idCVar r_showGpuCull( "r_showGpuCull", "0", CVAR_RENDERER | CVAR_BOOL,
	"print the GPU culling statistics of every view (reads the results back, slow)" );

// GL constants that old headers may not have
#define GC_GL_COMPUTE_SHADER				0x91B9
#define GC_GL_SHADER_STORAGE_BUFFER			0x90D2
#define GC_GL_DRAW_INDIRECT_BUFFER			0x8F3F
#define GC_GL_COMPILE_STATUS				0x8B81
#define GC_GL_LINK_STATUS					0x8B82
#define GC_GL_R32F							0x822E
#define GC_GL_RED							0x1903
#define GC_GL_READ_ONLY						0x88B8
#define GC_GL_WRITE_ONLY					0x88B9
#define GC_GL_DYNAMIC_COPY					0x88EA
#define GC_GL_STREAM_DRAW					0x88E0
#define GC_GL_DEPTH_COMPONENT24				0x81A6
#define GC_GL_TEXTURE_MAX_LEVEL				0x813D
#define GC_GL_TEXTURE_COMPARE_MODE			0x884C
#define GC_GL_MAJOR_VERSION					0x821B
#define GC_GL_MINOR_VERSION					0x821C
#define GC_GL_TEXTURE_FETCH_BARRIER_BIT		0x00000008
#define GC_GL_SHADER_IMAGE_ACCESS_BARRIER_BIT	0x00000020
#define GC_GL_COMMAND_BARRIER_BIT			0x00000040
#define GC_GL_BUFFER_UPDATE_BARRIER_BIT		0x00000200
#define GC_GL_SHADER_STORAGE_BARRIER_BIT	0x00002000

// storage buffer binding points (tr_drawmerge.cpp uses 6 and 7, tr_raytrace.cpp 0..7)
#define GC_BINDING_OBJECTS		8
#define GC_BINDING_SPACES		9
#define GC_BINDING_COMMANDS		10
#define GC_BINDING_COMMANDS2	11
#define GC_BINDING_VISIBLE		12

// texture units of the culling dispatches, above the units the ARB2 path tracks
#define GC_UNIT_DEPTH			15
#define GC_UNIT_HIZ				14
#define GC_UNIT_PREV_HIZ		13

// object flags, must match the shader
#define GC_FLAG_ALWAYS			1		// never culled
#define GC_FLAG_NO_OCCLUSION	2		// frustum only

// culling modes, must match the shader
#define GC_MODE_PREPASS1		0
#define GC_MODE_PREPASS2		1
#define GC_MODE_PASSES			2

// one DrawElementsIndirectCommand: count, instanceCount, firstIndex, baseVertex, baseInstance
#define GC_COMMAND_UINTS		5
#define GC_COMMAND_BYTES		( GC_COMMAND_UINTS * 4 )

typedef GLuint	( APIENTRYP gcCreateShader_t )( GLenum type );
typedef void	( APIENTRYP gcDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP gcShaderSource_t )( GLuint shader, GLsizei count, const char **string, const GLint *length );
typedef void	( APIENTRYP gcCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP gcGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP gcGetShaderInfoLog_t )( GLuint shader, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef GLuint	( APIENTRYP gcCreateProgram_t )( void );
typedef void	( APIENTRYP gcDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP gcAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP gcLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP gcGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP gcGetProgramInfoLog_t )( GLuint program, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef void	( APIENTRYP gcUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP gcGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP gcUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP gcUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP gcUniform2i_t )( GLint location, GLint v0, GLint v1 );
typedef void	( APIENTRYP gcUniformMatrix4fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );
typedef void	( APIENTRYP gcBindBuffer_t )( GLenum target, GLuint buffer );
typedef void	( APIENTRYP gcBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void	( APIENTRYP gcBufferData_t )( GLenum target, GLsizeiptrARB size, const void *data, GLenum usage );
typedef void	( APIENTRYP gcGetBufferSubData_t )( GLenum target, GLintptrARB offset, GLsizeiptrARB size, void *data );
typedef void	( APIENTRYP gcDispatchCompute_t )( GLuint x, GLuint y, GLuint z );
typedef void	( APIENTRYP gcMemoryBarrier_t )( GLbitfield barriers );
typedef void	( APIENTRYP gcBindImageTexture_t )( GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format );
typedef void	( APIENTRYP gcDrawElementsIndirect_t )( GLenum mode, GLenum type, const void *indirect );
typedef void	( APIENTRYP gcMultiDrawElementsIndirect_t )( GLenum mode, GLenum type, const void *indirect, GLsizei drawcount, GLsizei stride );

static struct {
	gcCreateShader_t				CreateShader;
	gcDeleteShader_t				DeleteShader;
	gcShaderSource_t				ShaderSource;
	gcCompileShader_t				CompileShader;
	gcGetShaderiv_t					GetShaderiv;
	gcGetShaderInfoLog_t			GetShaderInfoLog;
	gcCreateProgram_t				CreateProgram;
	gcDeleteProgram_t				DeleteProgram;
	gcAttachShader_t				AttachShader;
	gcLinkProgram_t					LinkProgram;
	gcGetProgramiv_t				GetProgramiv;
	gcGetProgramInfoLog_t			GetProgramInfoLog;
	gcUseProgram_t					UseProgram;
	gcGetUniformLocation_t			GetUniformLocation;
	gcUniform1i_t					Uniform1i;
	gcUniform1f_t					Uniform1f;
	gcUniform2i_t					Uniform2i;
	gcUniformMatrix4fv_t			UniformMatrix4fv;
	gcBindBuffer_t					BindBuffer;
	gcBindBufferBase_t				BindBufferBase;
	gcBufferData_t					BufferData;
	gcGetBufferSubData_t			GetBufferSubData;
	gcDispatchCompute_t				DispatchCompute;
	gcMemoryBarrier_t				MemoryBarrier;
	gcBindImageTexture_t			BindImageTexture;
	gcDrawElementsIndirect_t		DrawElementsIndirect;
	gcMultiDrawElementsIndirect_t	MultiDrawElementsIndirect;
} gcgl;

// culling object, std430 layout (3 x vec4)
typedef struct {
	float			bmin[4];		// local bounds
	float			bmax[4];
	unsigned int	info[4];		// x = space, y = flags, z = index count, w = first index
} gcObject_t;

// one batch of objects culled by one dispatch (per phase), with its own command buffers
typedef struct {
	idList<gcObject_t>	objects;
	GLuint				objectBuffer;
	GLuint				commandBuffer;	// phase 1 (prepass) or the only commands (passes)
	GLuint				commandBuffer2;	// phase 2 (prepass)
	GLuint				visibleBuffer;	// phase 1 result per object (prepass)
	int					capacity;		// objects the buffers can hold
} gcBatch_t;

typedef struct {
	GLuint		tex;
	int			width, height, levels;
} gcHiz_t;

static struct {
	bool		checked;
	bool		supported;
	bool		programsTried;
	bool		programsOk;

	GLuint		cullProgram;
	GLint		uMode, uNumObjects, uViewProj, uPrevViewProj, uOcclusion, uPrevOcclusion, uDepthBias;
	GLuint		depthProgram;
	GLint		uDepthSize;
	GLuint		downProgram;
	GLint		uSrcSize, uDstSize;

	GLuint		spaceBuffer;
	int			spaceCapacity;

	GLuint		depthTex;
	int			depthWidth, depthHeight;
	gcHiz_t		hiz[2];			// ping-pong: one holds the last main view, the other is scratch
	int			prevHiz;		// -1 = none
	int			prevFrame;
	float		prevViewProj[16];

	// per view state
	const viewDef_t *	prepassView;	// prepass objects were registered for this view
	const viewDef_t *	passesView;		// pass commands are valid for this view
	bool		hizBuilt;
	int			hizIndex;		// the Hi-Z of the current view
	float		viewProj[16];

	gcBatch_t	prepass;
	gcBatch_t	passes;
	bool		indirectBound;
} gc;

// per view working memory, reused between views
static idList<float>				gcSpaceMatrices;	// 16 per space
static idList<const viewEntity_t *>	gcSpaces;
static idHashIndex					gcSpaceHash;
static idList<const drawSurf_t *>	gcPassSurfs;
static idList<const vertCache_t *>	gcPassIndexCaches;
static idList<intptr_t>				gcPassIndexOffsets;
static idHashIndex					gcPassHash;

/*
=================================================================================

GL setup

=================================================================================
*/

#define GC_LOAD( member, name ) \
	gcgl.member = ( gc##member##_t )GLimp_ExtensionPointer( name ); \
	if ( !gcgl.member ) { missing = name; }

static bool GC_CheckSupport( void ) {
	if ( gc.checked ) {
		return gc.supported;
	}
	gc.checked = true;
	gc.supported = false;

	const char *missing = NULL;
	memset( &gcgl, 0, sizeof( gcgl ) );
	GC_LOAD( CreateShader, "glCreateShader" );
	GC_LOAD( DeleteShader, "glDeleteShader" );
	GC_LOAD( ShaderSource, "glShaderSource" );
	GC_LOAD( CompileShader, "glCompileShader" );
	GC_LOAD( GetShaderiv, "glGetShaderiv" );
	GC_LOAD( GetShaderInfoLog, "glGetShaderInfoLog" );
	GC_LOAD( CreateProgram, "glCreateProgram" );
	GC_LOAD( DeleteProgram, "glDeleteProgram" );
	GC_LOAD( AttachShader, "glAttachShader" );
	GC_LOAD( LinkProgram, "glLinkProgram" );
	GC_LOAD( GetProgramiv, "glGetProgramiv" );
	GC_LOAD( GetProgramInfoLog, "glGetProgramInfoLog" );
	GC_LOAD( UseProgram, "glUseProgram" );
	GC_LOAD( GetUniformLocation, "glGetUniformLocation" );
	GC_LOAD( Uniform1i, "glUniform1i" );
	GC_LOAD( Uniform1f, "glUniform1f" );
	GC_LOAD( Uniform2i, "glUniform2i" );
	GC_LOAD( UniformMatrix4fv, "glUniformMatrix4fv" );
	GC_LOAD( BindBuffer, "glBindBuffer" );
	GC_LOAD( BindBufferBase, "glBindBufferBase" );
	GC_LOAD( BufferData, "glBufferData" );
	GC_LOAD( GetBufferSubData, "glGetBufferSubData" );
	GC_LOAD( DispatchCompute, "glDispatchCompute" );
	GC_LOAD( MemoryBarrier, "glMemoryBarrier" );
	GC_LOAD( BindImageTexture, "glBindImageTexture" );
	GC_LOAD( DrawElementsIndirect, "glDrawElementsIndirect" );
	GC_LOAD( MultiDrawElementsIndirect, "glMultiDrawElementsIndirect" );

	// compute shaders, storage buffers, image load / store and multi draw indirect are all core in 4.3
	GLint major = 0, minor = 0;
	qglGetIntegerv( GC_GL_MAJOR_VERSION, &major );
	qglGetIntegerv( GC_GL_MINOR_VERSION, &minor );
	qglGetError();
	const bool version = major > 4 || ( major == 4 && minor >= 3 );

	if ( !version ) {
		common->Printf( "GPU culling unavailable (r_gpuCulling): needs OpenGL 4.3, the original culling is used\n" );
		return false;
	}
	if ( missing ) {
		common->Printf( "GPU culling unavailable (r_gpuCulling): missing GL function %s, the original culling is used\n", missing );
		return false;
	}
	if ( !glConfig.ARBVertexBufferObjectAvailable ) {
		common->Printf( "GPU culling unavailable (r_gpuCulling): needs vertex buffer objects\n" );
		return false;
	}
	gc.supported = true;
	common->Printf( "GPU culling available (r_gpuCulling)\n" );
	return true;
}

static const char *gcCullShader =
	"#version 430\n"
	"layout( local_size_x = 64 ) in;\n"
	"struct gcObject { vec4 bmin; vec4 bmax; uvec4 info; };\n"
	"layout( std430, binding = 8 ) readonly buffer GpuCullObjects { gcObject u_objects[]; };\n"
	"layout( std430, binding = 9 ) readonly buffer GpuCullSpaces { mat4 u_models[]; };\n"
	"layout( std430, binding = 10 ) buffer GpuCullCommands { uint u_commands[]; };\n"
	"layout( std430, binding = 11 ) buffer GpuCullCommands2 { uint u_commands2[]; };\n"
	"layout( std430, binding = 12 ) buffer GpuCullVisible { uint u_visible[]; };\n"
	"uniform int u_mode;\n"				// 0 = prepass phase 1, 1 = prepass phase 2, 2 = light / shader passes
	"uniform int u_numObjects;\n"
	"uniform mat4 u_viewProj;\n"
	"uniform mat4 u_prevViewProj;\n"
	"uniform int u_occlusion;\n"		// this view's Hi-Z is valid
	"uniform int u_prevOcclusion;\n"	// last frame's Hi-Z is valid
	"uniform float u_depthBias;\n"
	"uniform sampler2D u_hiz;\n"
	"uniform sampler2D u_prevHiz;\n"
	"const uint GC_FLAG_ALWAYS = 1u;\n"
	"const uint GC_FLAG_NO_OCCLUSION = 2u;\n"
	// 0 = outside the frustum, 1 = visible, 2 = hidden by the Hi-Z
	"int GC_Test( gcObject o, mat4 viewProj, bool occlusion, sampler2D hiz ) {\n"
	"	mat4 mvp = viewProj * u_models[ o.info.x ];\n"
	"	uint outside = 63u;\n"
	"	bool crossesNear = false;\n"
	"	vec3 ndcMin = vec3( 1e30 );\n"
	"	vec3 ndcMax = vec3( -1e30 );\n"
	"	for ( int i = 0; i < 8; i++ ) {\n"
	"		vec3 c = vec3( ( i & 1 ) != 0 ? o.bmax.x : o.bmin.x, ( i & 2 ) != 0 ? o.bmax.y : o.bmin.y, ( i & 4 ) != 0 ? o.bmax.z : o.bmin.z );\n"
	"		vec4 p = mvp * vec4( c, 1.0 );\n"
	// clip space plane tests are linear, so they are valid for corners behind the eye too
	"		uint m = 0u;\n"
	"		if ( p.x < -p.w ) m |= 1u;\n"
	"		if ( p.x > p.w ) m |= 2u;\n"
	"		if ( p.y < -p.w ) m |= 4u;\n"
	"		if ( p.y > p.w ) m |= 8u;\n"
	"		if ( p.z < -p.w ) m |= 16u;\n"
	"		if ( p.z > p.w ) m |= 32u;\n"
	"		outside &= m;\n"
	"		if ( p.w <= 1e-5 ) {\n"
	"			crossesNear = true;\n"
	"		} else {\n"
	"			vec3 n = p.xyz / p.w;\n"
	"			ndcMin = min( ndcMin, n );\n"
	"			ndcMax = max( ndcMax, n );\n"
	"		}\n"
	"	}\n"
	"	if ( outside != 0u ) {\n"
	"		return 0;\n"
	"	}\n"
	// a box that reaches behind the near plane can't be projected: treat it as visible
	"	if ( !occlusion || crossesNear || ( o.info.y & GC_FLAG_NO_OCCLUSION ) != 0u ) {\n"
	"		return 1;\n"
	"	}\n"
	"	ivec2 size = textureSize( hiz, 0 );\n"
	"	vec2 uvMin = clamp( ndcMin.xy * 0.5 + 0.5, 0.0, 1.0 );\n"
	"	vec2 uvMax = clamp( ndcMax.xy * 0.5 + 0.5, 0.0, 1.0 );\n"
	// one texel of margin for rounding and the sub pixel TAA jitter
	"	ivec2 lo = clamp( ivec2( floor( uvMin * vec2( size ) ) ) - 1, ivec2( 0 ), size - 1 );\n"
	"	ivec2 hi = clamp( ivec2( floor( uvMax * vec2( size ) ) ) + 1, ivec2( 0 ), size - 1 );\n"
	"	int extent = max( hi.x - lo.x, hi.y - lo.y ) + 1;\n"
	"	int levels = textureQueryLevels( hiz );\n"
	// at this level the rectangle covers at most 2 x 2 texels
	"	int level = clamp( int( ceil( log2( float( extent ) ) ) ), 0, levels - 1 );\n"
	"	ivec2 lsize = textureSize( hiz, level );\n"
	"	ivec2 a = min( lo >> level, lsize - 1 );\n"
	"	ivec2 b = min( hi >> level, lsize - 1 );\n"
	"	float farthest = 0.0;\n"
	"	for ( int y = a.y; y <= b.y; y++ ) {\n"
	"		for ( int x = a.x; x <= b.x; x++ ) {\n"
	"			farthest = max( farthest, texelFetch( hiz, ivec2( x, y ), level ).r );\n"
	"		}\n"
	"	}\n"
	"	float nearest = ndcMin.z * 0.5 + 0.5;\n"
	"	return ( nearest > farthest + u_depthBias ) ? 2 : 1;\n"
	"}\n"
	"void GC_Write( bool second, uint index, gcObject o, bool visible ) {\n"
	"	uint base = index * 5u;\n"
	"	uint instances = visible ? 1u : 0u;\n"
	"	if ( second ) {\n"
	"		u_commands2[ base + 0u ] = o.info.z;\n"
	"		u_commands2[ base + 1u ] = instances;\n"
	"		u_commands2[ base + 2u ] = o.info.w;\n"
	"		u_commands2[ base + 3u ] = 0u;\n"
	"		u_commands2[ base + 4u ] = 0u;\n"
	"	} else {\n"
	"		u_commands[ base + 0u ] = o.info.z;\n"
	"		u_commands[ base + 1u ] = instances;\n"
	"		u_commands[ base + 2u ] = o.info.w;\n"
	"		u_commands[ base + 3u ] = 0u;\n"
	"		u_commands[ base + 4u ] = 0u;\n"
	"	}\n"
	"}\n"
	"void main() {\n"
	"	uint index = gl_GlobalInvocationID.x;\n"
	"	if ( index >= uint( u_numObjects ) ) {\n"
	"		return;\n"
	"	}\n"
	"	gcObject o = u_objects[ index ];\n"
	"	bool always = ( o.info.y & GC_FLAG_ALWAYS ) != 0u;\n"
	"	if ( u_mode == 0 ) {\n"
	// phase 1: frustum, then last frame's Hi-Z with the last view projection (a box outside the
	// last frustum can't be judged and is drawn)
	"		int r = always ? 1 : GC_Test( o, u_viewProj, false, u_hiz );\n"
	"		bool visible = ( r != 0 );\n"
	"		if ( visible && !always && u_prevOcclusion != 0 ) {\n"
	"			visible = ( GC_Test( o, u_prevViewProj, true, u_prevHiz ) != 2 );\n"
	"		}\n"
	"		u_visible[ index ] = ( r == 0 ) ? 2u : ( visible ? 1u : 0u );\n"
	"		GC_Write( false, index, o, visible );\n"
	"	} else if ( u_mode == 1 ) {\n"
	// phase 2: what phase 1 hid by last frame's depth, tested against this frame's depth
	"		bool visible = false;\n"
	"		if ( u_visible[ index ] == 0u ) {\n"
	"			visible = ( u_occlusion == 0 ) || ( GC_Test( o, u_viewProj, true, u_hiz ) == 1 );\n"
	"		}\n"
	"		GC_Write( true, index, o, visible );\n"
	"	} else {\n"
	"		bool visible = always || ( GC_Test( o, u_viewProj, u_occlusion != 0, u_hiz ) == 1 );\n"
	"		GC_Write( false, index, o, visible );\n"
	"	}\n"
	"}\n";

// level 0 of the Hi-Z: the copied depth buffer
static const char *gcDepthShader =
	"#version 430\n"
	"layout( local_size_x = 8, local_size_y = 8 ) in;\n"
	"layout( r32f, binding = 1 ) writeonly uniform image2D u_dst;\n"
	"uniform sampler2D u_depth;\n"
	"uniform ivec2 u_size;\n"
	"void main() {\n"
	"	ivec2 p = ivec2( gl_GlobalInvocationID.xy );\n"
	"	if ( p.x >= u_size.x || p.y >= u_size.y ) {\n"
	"		return;\n"
	"	}\n"
	"	imageStore( u_dst, p, vec4( texelFetch( u_depth, p, 0 ).r ) );\n"
	"}\n";

// one Hi-Z level from the one above it: farthest depth. Mip sizes round down, so the last texel of
// an odd sized row / column also covers the third source texel; coordinates that land outside a
// level are clamped to its last texel by the culling shader, which that texel covers.
static const char *gcDownShader =
	"#version 430\n"
	"layout( local_size_x = 8, local_size_y = 8 ) in;\n"
	"layout( r32f, binding = 0 ) readonly uniform image2D u_src;\n"
	"layout( r32f, binding = 1 ) writeonly uniform image2D u_dst;\n"
	"uniform ivec2 u_srcSize;\n"
	"uniform ivec2 u_dstSize;\n"
	"void main() {\n"
	"	ivec2 p = ivec2( gl_GlobalInvocationID.xy );\n"
	"	if ( p.x >= u_dstSize.x || p.y >= u_dstSize.y ) {\n"
	"		return;\n"
	"	}\n"
	"	ivec2 base = p * 2;\n"
	"	int nx = ( p.x == u_dstSize.x - 1 && u_srcSize.x > base.x + 2 ) ? 3 : 2;\n"
	"	int ny = ( p.y == u_dstSize.y - 1 && u_srcSize.y > base.y + 2 ) ? 3 : 2;\n"
	"	float farthest = 0.0;\n"
	"	for ( int y = 0; y < ny; y++ ) {\n"
	"		for ( int x = 0; x < nx; x++ ) {\n"
	"			ivec2 q = min( base + ivec2( x, y ), u_srcSize - 1 );\n"
	"			farthest = max( farthest, imageLoad( u_src, q ).r );\n"
	"		}\n"
	"	}\n"
	"	imageStore( u_dst, p, vec4( farthest ) );\n"
	"}\n";

static GLuint GC_LinkCompute( const char *source, const char *name ) {
	GLuint shader = gcgl.CreateShader( GC_GL_COMPUTE_SHADER );
	gcgl.ShaderSource( shader, 1, &source, NULL );
	gcgl.CompileShader( shader );
	GLint ok = 0;
	gcgl.GetShaderiv( shader, GC_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gcgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_gpuCulling: %s failed to compile:\n%s", name, log );
		gcgl.DeleteShader( shader );
		return 0;
	}
	GLuint prog = gcgl.CreateProgram();
	gcgl.AttachShader( prog, shader );
	gcgl.LinkProgram( prog );
	gcgl.DeleteShader( shader );
	gcgl.GetProgramiv( prog, GC_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gcgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_gpuCulling: %s failed to link:\n%s", name, log );
		gcgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}

static bool GC_CreatePrograms( void ) {
	if ( gc.programsTried ) {
		return gc.programsOk;
	}
	gc.programsTried = true;
	gc.programsOk = false;

	gc.cullProgram = GC_LinkCompute( gcCullShader, "culling shader" );
	gc.depthProgram = GC_LinkCompute( gcDepthShader, "Hi-Z depth shader" );
	gc.downProgram = GC_LinkCompute( gcDownShader, "Hi-Z reduction shader" );
	if ( !gc.cullProgram || !gc.depthProgram || !gc.downProgram ) {
		common->Warning( "r_gpuCulling: the original culling is used" );
		return false;
	}

	gc.uMode = gcgl.GetUniformLocation( gc.cullProgram, "u_mode" );
	gc.uNumObjects = gcgl.GetUniformLocation( gc.cullProgram, "u_numObjects" );
	gc.uViewProj = gcgl.GetUniformLocation( gc.cullProgram, "u_viewProj" );
	gc.uPrevViewProj = gcgl.GetUniformLocation( gc.cullProgram, "u_prevViewProj" );
	gc.uOcclusion = gcgl.GetUniformLocation( gc.cullProgram, "u_occlusion" );
	gc.uPrevOcclusion = gcgl.GetUniformLocation( gc.cullProgram, "u_prevOcclusion" );
	gc.uDepthBias = gcgl.GetUniformLocation( gc.cullProgram, "u_depthBias" );
	gcgl.UseProgram( gc.cullProgram );
	gcgl.Uniform1i( gcgl.GetUniformLocation( gc.cullProgram, "u_hiz" ), GC_UNIT_HIZ );
	gcgl.Uniform1i( gcgl.GetUniformLocation( gc.cullProgram, "u_prevHiz" ), GC_UNIT_PREV_HIZ );

	gc.uDepthSize = gcgl.GetUniformLocation( gc.depthProgram, "u_size" );
	gcgl.UseProgram( gc.depthProgram );
	gcgl.Uniform1i( gcgl.GetUniformLocation( gc.depthProgram, "u_depth" ), GC_UNIT_DEPTH );

	gc.uSrcSize = gcgl.GetUniformLocation( gc.downProgram, "u_srcSize" );
	gc.uDstSize = gcgl.GetUniformLocation( gc.downProgram, "u_dstSize" );
	gcgl.UseProgram( 0 );

	gc.programsOk = true;
	return true;
}

static void GC_DestroyBatch( gcBatch_t &batch ) {
	GLuint buffers[4] = { batch.objectBuffer, batch.commandBuffer, batch.commandBuffer2, batch.visibleBuffer };
	for ( int i = 0; i < 4; i++ ) {
		if ( buffers[i] ) {
			qglDeleteBuffersARB( 1, &buffers[i] );
		}
	}
	batch.objectBuffer = batch.commandBuffer = batch.commandBuffer2 = batch.visibleBuffer = 0;
	batch.capacity = 0;
	batch.objects.Clear();
}

static void GC_DestroyHiz( gcHiz_t &hiz ) {
	if ( hiz.tex ) {
		qglDeleteTextures( 1, &hiz.tex );
	}
	hiz.tex = 0;
	hiz.width = hiz.height = hiz.levels = 0;
}

/*
=================================================================================

Helpers

=================================================================================
*/

// out = a * b with OpenGL column major matrices
static void GC_MultiplyMatrix( const float a[16], const float b[16], float out[16] ) {
	for ( int c = 0; c < 4; c++ ) {
		for ( int r = 0; r < 4; r++ ) {
			out[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0] + a[1 * 4 + r] * b[c * 4 + 1]
				+ a[2 * 4 + r] * b[c * 4 + 2] + a[3 * 4 + r] * b[c * 4 + 3];
		}
	}
}

// the views the culling may run for: 3D views with entities, not the light gem
static bool GC_ViewIsEligible( const viewDef_t *viewDef ) {
	if ( !viewDef || !viewDef->viewEntitys || viewDef->renderView.viewID < 0 ) {
		return false;
	}
	if ( r_singleTriangle.GetBool() ) {
		return false;
	}
	const int w = viewDef->viewport.x2 - viewDef->viewport.x1 + 1;
	const int h = viewDef->viewport.y2 - viewDef->viewport.y1 + 1;
	return w > 0 && h > 0;
}

static void GC_BeginSpaces( void ) {
	gcSpaces.SetNum( 0, false );
	gcSpaceMatrices.SetNum( 0, false );
	gcSpaceHash.Clear();
}

static int GC_SpaceIndex( const viewEntity_t *space ) {
	const int ptrBits = (int)( (intptr_t)space >> 4 );
	const int key = gcSpaceHash.GenerateKey( ptrBits, ptrBits >> 12 );
	for ( int i = gcSpaceHash.First( key ); i != -1; i = gcSpaceHash.Next( i ) ) {
		if ( gcSpaces[i] == space ) {
			return i;
		}
	}
	const int index = gcSpaces.Append( space );
	const int first = gcSpaceMatrices.Num();
	gcSpaceMatrices.SetNum( first + 16, false );
	memcpy( gcSpaceMatrices.Ptr() + first, space->modelMatrix, 16 * sizeof( float ) );
	gcSpaceHash.Add( key, index );
	return index;
}

// fills the bounds and flags of an object, false = the surface must use the original draw
static bool GC_FillObject( const drawSurf_t *surf, gcObject_t &o, bool allowAlways ) {
	const srfTriangles_t *tri = surf->geo;
	const viewEntity_t *space = surf->space;
	if ( !tri || !space ) {
		return false;
	}

	unsigned int flags = 0;
	const idBounds &b = tri->bounds;
	const bool emptyBounds = b[0][0] > b[1][0] || b[0][1] > b[1][1] || b[0][2] > b[1][2];
	// GUI surfaces come from cleared frame memory and keep all zero bounds
	const bool zeroBounds = b[0].x == 0.0f && b[0].y == 0.0f && b[0].z == 0.0f
		&& b[1].x == 0.0f && b[1].y == 0.0f && b[1].z == 0.0f;
	// deformed surfaces are rebuilt every view without bounds, depth hacks change the projection
	const bool deformed = surf->material && surf->material->Deform() != DFRM_NONE;
	if ( emptyBounds || zeroBounds || deformed || space->weaponDepthHack || space->modelDepthHack != 0.0f ) {
		if ( !allowAlways ) {
			return false;
		}
		flags |= GC_FLAG_ALWAYS;
	}
	if ( !r_gpuCullOcclusion.GetBool() ) {
		flags |= GC_FLAG_NO_OCCLUSION;
	}

	o.bmin[0] = b[0].x; o.bmin[1] = b[0].y; o.bmin[2] = b[0].z; o.bmin[3] = 0.0f;
	o.bmax[0] = b[1].x; o.bmax[1] = b[1].y; o.bmax[2] = b[1].z; o.bmax[3] = 0.0f;
	o.info[0] = GC_SpaceIndex( space );
	o.info[1] = flags;
	o.info[2] = 0;
	o.info[3] = 0;
	return true;
}

// makes the buffers of a batch big enough and uploads its objects
static void GC_UploadBatch( gcBatch_t &batch, bool twoPhase ) {
	const int num = batch.objects.Num();
	if ( !batch.objectBuffer ) {
		qglGenBuffersARB( 1, &batch.objectBuffer );
		qglGenBuffersARB( 1, &batch.commandBuffer );
		qglGenBuffersARB( 1, &batch.commandBuffer2 );
		qglGenBuffersARB( 1, &batch.visibleBuffer );
	}
	if ( batch.capacity < num ) {
		// grow with headroom, the command buffers keep their storage between views
		batch.capacity = num + num / 2 + 64;
		gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, batch.commandBuffer );
		gcgl.BufferData( GC_GL_DRAW_INDIRECT_BUFFER, (GLsizeiptrARB)batch.capacity * GC_COMMAND_BYTES, NULL, GC_GL_DYNAMIC_COPY );
		// a single phase batch only needs a minimal store: every storage block binding of the
		// culling shader must have one, even when the mode doesn't touch it
		const int phase2Objects = twoPhase ? batch.capacity : 1;
		gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, batch.commandBuffer2 );
		gcgl.BufferData( GC_GL_DRAW_INDIRECT_BUFFER, (GLsizeiptrARB)phase2Objects * GC_COMMAND_BYTES, NULL, GC_GL_DYNAMIC_COPY );
		gcgl.BindBuffer( GC_GL_SHADER_STORAGE_BUFFER, batch.visibleBuffer );
		gcgl.BufferData( GC_GL_SHADER_STORAGE_BUFFER, (GLsizeiptrARB)phase2Objects * sizeof( unsigned int ), NULL, GC_GL_DYNAMIC_COPY );
		gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, 0 );
		gc.indirectBound = false;
	}
	gcgl.BindBuffer( GC_GL_SHADER_STORAGE_BUFFER, batch.objectBuffer );
	gcgl.BufferData( GC_GL_SHADER_STORAGE_BUFFER, (GLsizeiptrARB)num * sizeof( gcObject_t ), batch.objects.Ptr(), GC_GL_STREAM_DRAW );

	if ( gc.spaceCapacity < gcSpaces.Num() || !gc.spaceBuffer ) {
		if ( !gc.spaceBuffer ) {
			qglGenBuffersARB( 1, &gc.spaceBuffer );
		}
		gc.spaceCapacity = gcSpaces.Num() + 64;
	}
	gcgl.BindBuffer( GC_GL_SHADER_STORAGE_BUFFER, gc.spaceBuffer );
	gcgl.BufferData( GC_GL_SHADER_STORAGE_BUFFER, (GLsizeiptrARB)gc.spaceCapacity * 16 * sizeof( float ), NULL, GC_GL_STREAM_DRAW );
	if ( gcSpaceMatrices.Num() ) {
		qglBufferSubDataARB( GC_GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptrARB)gcSpaceMatrices.Num() * sizeof( float ), gcSpaceMatrices.Ptr() );
	}
	gcgl.BindBuffer( GC_GL_SHADER_STORAGE_BUFFER, 0 );
}

static void GC_BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
}

// back to the texture unit the back end tracks
static void GC_RestoreTextureUnit( void ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + backEnd.glState.currenttmu );
}

// runs one culling dispatch over a batch
static void GC_Dispatch( gcBatch_t &batch, int mode, bool occlusion, bool prevOcclusion ) {
	const int num = batch.objects.Num();
	if ( num <= 0 ) {
		return;
	}
	gcgl.UseProgram( gc.cullProgram );
	gcgl.Uniform1i( gc.uMode, mode );
	gcgl.Uniform1i( gc.uNumObjects, num );
	gcgl.UniformMatrix4fv( gc.uViewProj, 1, GL_FALSE, gc.viewProj );
	gcgl.UniformMatrix4fv( gc.uPrevViewProj, 1, GL_FALSE, gc.prevViewProj );
	gcgl.Uniform1i( gc.uOcclusion, occlusion ? 1 : 0 );
	gcgl.Uniform1i( gc.uPrevOcclusion, prevOcclusion ? 1 : 0 );
	gcgl.Uniform1f( gc.uDepthBias, r_gpuCullDepthBias.GetFloat() );

	// every sampler needs a complete texture, unused ones get the current Hi-Z as well
	const GLuint current = gc.hiz[gc.hizIndex].tex;
	const GLuint previous = ( prevOcclusion && gc.prevHiz >= 0 ) ? gc.hiz[gc.prevHiz].tex : current;
	GC_BindTexture( GC_UNIT_HIZ, current );
	GC_BindTexture( GC_UNIT_PREV_HIZ, previous );

	gcgl.BindBufferBase( GC_GL_SHADER_STORAGE_BUFFER, GC_BINDING_OBJECTS, batch.objectBuffer );
	gcgl.BindBufferBase( GC_GL_SHADER_STORAGE_BUFFER, GC_BINDING_SPACES, gc.spaceBuffer );
	gcgl.BindBufferBase( GC_GL_SHADER_STORAGE_BUFFER, GC_BINDING_COMMANDS, batch.commandBuffer );
	gcgl.BindBufferBase( GC_GL_SHADER_STORAGE_BUFFER, GC_BINDING_COMMANDS2, batch.commandBuffer2 );
	gcgl.BindBufferBase( GC_GL_SHADER_STORAGE_BUFFER, GC_BINDING_VISIBLE, batch.visibleBuffer );

	gcgl.DispatchCompute( ( num + 63 ) / 64, 1, 1 );
	// the commands are read by the indirect draws, the phase 1 results by phase 2
	gcgl.MemoryBarrier( GC_GL_COMMAND_BARRIER_BIT | GC_GL_SHADER_STORAGE_BARRIER_BIT );

	gcgl.UseProgram( 0 );
	GC_BindTexture( GC_UNIT_HIZ, 0 );
	GC_BindTexture( GC_UNIT_PREV_HIZ, 0 );
	GC_RestoreTextureUnit();
}

// counts the commands with an instance, reading them back (r_showGpuCull only)
static int GC_CountVisible( GLuint buffer, int num ) {
	if ( num <= 0 ) {
		return 0;
	}
	idList<unsigned int> data;
	data.SetNum( num * GC_COMMAND_UINTS );
	gcgl.MemoryBarrier( GC_GL_BUFFER_UPDATE_BARRIER_BIT );
	gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, buffer );
	gcgl.GetBufferSubData( GC_GL_DRAW_INDIRECT_BUFFER, 0, (GLsizeiptrARB)num * GC_COMMAND_BYTES, data.Ptr() );
	gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, 0 );
	gc.indirectBound = false;
	int visible = 0;
	for ( int i = 0; i < num; i++ ) {
		if ( data[i * GC_COMMAND_UINTS + 1] ) {
			visible++;
		}
	}
	return visible;
}

/*
=================================================================================

Hi-Z

=================================================================================
*/

static void GC_AllocHiz( gcHiz_t &hiz, int width, int height ) {
	if ( hiz.tex && hiz.width == width && hiz.height == height ) {
		return;
	}
	if ( !hiz.tex ) {
		qglGenTextures( 1, &hiz.tex );
	}
	hiz.width = width;
	hiz.height = height;
	hiz.levels = 0;

	GC_BindTexture( GC_UNIT_HIZ, hiz.tex );
	int w = width, h = height;
	for ( ;; ) {
		qglTexImage2D( GL_TEXTURE_2D, hiz.levels, GC_GL_R32F, w, h, 0, GC_GL_RED, GL_FLOAT, NULL );
		hiz.levels++;
		if ( w == 1 && h == 1 ) {
			break;
		}
		w = Max( 1, w >> 1 );
		h = Max( 1, h >> 1 );
	}
	qglTexParameteri( GL_TEXTURE_2D, GC_GL_TEXTURE_MAX_LEVEL, hiz.levels - 1 );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	GC_BindTexture( GC_UNIT_HIZ, 0 );
	GC_RestoreTextureUnit();
}

// copies the depth buffer of the view and reduces it into the scratch Hi-Z
static void GC_BuildHiz( void ) {
	const viewDef_t *viewDef = backEnd.viewDef;
	const int x = viewDef->viewport.x1;
	const int y = viewDef->viewport.y1;
	const int width = viewDef->viewport.x2 - viewDef->viewport.x1 + 1;
	const int height = viewDef->viewport.y2 - viewDef->viewport.y1 + 1;

	gc.hizIndex = ( gc.prevHiz == 0 ) ? 1 : 0;
	gcHiz_t &hiz = gc.hiz[gc.hizIndex];
	GC_AllocHiz( hiz, width, height );

	// depth copy, the same way idImage::CopyDepthbuffer() reads it (resolves a multisampled target)
	if ( !gc.depthTex ) {
		qglGenTextures( 1, &gc.depthTex );
	}
	GC_BindTexture( GC_UNIT_DEPTH, gc.depthTex );
	if ( gc.depthWidth != width || gc.depthHeight != height ) {
		gc.depthWidth = width;
		gc.depthHeight = height;
		qglTexImage2D( GL_TEXTURE_2D, 0, GC_GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL );
		qglTexParameteri( GL_TEXTURE_2D, GC_GL_TEXTURE_MAX_LEVEL, 0 );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		qglTexParameteri( GL_TEXTURE_2D, GC_GL_TEXTURE_COMPARE_MODE, GL_NONE );
	}
	qglReadBuffer( RB_PostProcess_BeginFramebufferCopy() );
	qglCopyTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, x, y, width, height );
	RB_PostProcess_EndFramebufferCopy();

	// level 0
	gcgl.UseProgram( gc.depthProgram );
	gcgl.Uniform2i( gc.uDepthSize, width, height );
	gcgl.BindImageTexture( 1, hiz.tex, 0, GL_FALSE, 0, GC_GL_WRITE_ONLY, GC_GL_R32F );
	gcgl.DispatchCompute( ( width + 7 ) / 8, ( height + 7 ) / 8, 1 );
	gcgl.MemoryBarrier( GC_GL_SHADER_IMAGE_ACCESS_BARRIER_BIT );

	// the farthest depth of each 2 x 2 block, level by level
	gcgl.UseProgram( gc.downProgram );
	int srcW = width, srcH = height;
	for ( int level = 1; level < hiz.levels; level++ ) {
		const int dstW = Max( 1, srcW >> 1 );
		const int dstH = Max( 1, srcH >> 1 );
		gcgl.Uniform2i( gc.uSrcSize, srcW, srcH );
		gcgl.Uniform2i( gc.uDstSize, dstW, dstH );
		gcgl.BindImageTexture( 0, hiz.tex, level - 1, GL_FALSE, 0, GC_GL_READ_ONLY, GC_GL_R32F );
		gcgl.BindImageTexture( 1, hiz.tex, level, GL_FALSE, 0, GC_GL_WRITE_ONLY, GC_GL_R32F );
		gcgl.DispatchCompute( ( dstW + 7 ) / 8, ( dstH + 7 ) / 8, 1 );
		gcgl.MemoryBarrier( GC_GL_SHADER_IMAGE_ACCESS_BARRIER_BIT );
		srcW = dstW;
		srcH = dstH;
	}
	// the culling shader reads the levels with texelFetch
	gcgl.MemoryBarrier( GC_GL_TEXTURE_FETCH_BARRIER_BIT );

	gcgl.UseProgram( 0 );
	gcgl.BindImageTexture( 0, 0, 0, GL_FALSE, 0, GC_GL_READ_ONLY, GC_GL_R32F );
	gcgl.BindImageTexture( 1, 0, 0, GL_FALSE, 0, GC_GL_WRITE_ONLY, GC_GL_R32F );
	GC_BindTexture( GC_UNIT_DEPTH, 0 );
	GC_RestoreTextureUnit();

	gc.hizBuilt = true;
}

/*
=================================================================================

Light and shader passes

=================================================================================
*/

static void GC_AddPassSurface( const drawSurf_t *surf ) {
	const srfTriangles_t *tri = surf->geo;
	if ( !tri || tri->numIndexes <= 0 ) {
		return;
	}
	// indirect draws need the indexes and the vertexes in buffer objects
	const vertCache_t *indexCache = tri->indexCache;
	const vertCache_t *ambientCache = tri->ambientCache;
	if ( !indexCache || !indexCache->vbo || !ambientCache || !ambientCache->vbo ) {
		return;
	}
	if ( indexCache->offset % sizeof( glIndex_t ) != 0 ) {
		return;
	}

	// a surface pointer is in each list once, but may be in several (view and light lists)
	const int ptrBits = (int)( (intptr_t)surf >> 4 );
	const int key = gcPassHash.GenerateKey( ptrBits, ptrBits >> 12 );
	for ( int i = gcPassHash.First( key ); i != -1; i = gcPassHash.Next( i ) ) {
		if ( gcPassSurfs[i] == surf ) {
			return;
		}
	}

	gcObject_t o;
	if ( !GC_FillObject( surf, o, false ) ) {
		return;
	}
	o.info[2] = tri->numIndexes;
	o.info[3] = (unsigned int)( indexCache->offset / sizeof( glIndex_t ) );

	const int index = gc.passes.objects.Append( o );
	gcPassSurfs.Append( surf );
	gcPassIndexCaches.Append( indexCache );
	gcPassIndexOffsets.Append( indexCache->offset );
	gcPassHash.Add( key, index );
}

static void GC_AddPassList( const drawSurf_t *list ) {
	for ( const drawSurf_t *surf = list; surf; surf = surf->nextOnLight ) {
		GC_AddPassSurface( surf );
	}
}

static void GC_CullPasses( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	const viewDef_t *viewDef = backEnd.viewDef;

	gc.passes.objects.SetNum( 0, false );
	gcPassSurfs.SetNum( 0, false );
	gcPassIndexCaches.SetNum( 0, false );
	gcPassIndexOffsets.SetNum( 0, false );
	gcPassHash.Clear();

	for ( int i = 0; i < numDrawSurfs; i++ ) {
		GC_AddPassSurface( drawSurfs[i] );
	}
	// interaction surfaces (light tris); shadow volumes and shadow map casters are never culled
	for ( const viewLight_t *vLight = viewDef->viewLights; vLight; vLight = vLight->next ) {
		GC_AddPassList( vLight->localInteractions );
		GC_AddPassList( vLight->globalInteractions );
		GC_AddPassList( vLight->translucentInteractions );
	}
	if ( gc.passes.objects.Num() == 0 ) {
		return;
	}

	GC_UploadBatch( gc.passes, false );
	GC_Dispatch( gc.passes, GC_MODE_PASSES, gc.hizBuilt, false );
	gc.passesView = viewDef;

	if ( r_showGpuCull.GetBool() ) {
		const int num = gc.passes.objects.Num();
		const int visible = GC_CountVisible( gc.passes.commandBuffer, num );
		common->Printf( "r_gpuCulling passes: %i surfaces, %i culled\n", num, num - visible );
	}
}

/*
=================================================================================

Public interface (see tr_local.h)

=================================================================================
*/

/*
==================
R_GpuCull_InitGL
==================
*/
void R_GpuCull_InitGL( void ) {
	// the GL objects of an old context are gone with it
	memset( &gcgl, 0, sizeof( gcgl ) );
	gc.checked = false;
	gc.supported = false;
	gc.programsTried = false;
	gc.programsOk = false;
	gc.cullProgram = gc.depthProgram = gc.downProgram = 0;
	gc.spaceBuffer = 0;
	gc.spaceCapacity = 0;
	gc.depthTex = 0;
	gc.depthWidth = gc.depthHeight = 0;
	for ( int i = 0; i < 2; i++ ) {
		gc.hiz[i].tex = 0;
		gc.hiz[i].width = gc.hiz[i].height = gc.hiz[i].levels = 0;
	}
	gc.prevHiz = -1;
	gc.prevFrame = -100;
	gc.prepassView = gc.passesView = NULL;
	gc.hizBuilt = false;
	gc.hizIndex = 0;
	gcBatch_t *batches[2] = { &gc.prepass, &gc.passes };
	for ( int i = 0; i < 2; i++ ) {
		batches[i]->objectBuffer = batches[i]->commandBuffer = batches[i]->commandBuffer2 = batches[i]->visibleBuffer = 0;
		batches[i]->capacity = 0;
		batches[i]->objects.Clear();
	}
	gc.indirectBound = false;
}

/*
==================
R_GpuCull_ShutdownGL
==================
*/
void R_GpuCull_ShutdownGL( void ) {
	if ( gc.checked && gc.supported ) {
		GC_DestroyBatch( gc.prepass );
		GC_DestroyBatch( gc.passes );
		GC_DestroyHiz( gc.hiz[0] );
		GC_DestroyHiz( gc.hiz[1] );
		if ( gc.depthTex ) {
			qglDeleteTextures( 1, &gc.depthTex );
		}
		if ( gc.spaceBuffer ) {
			qglDeleteBuffersARB( 1, &gc.spaceBuffer );
		}
		if ( gc.cullProgram ) {
			gcgl.DeleteProgram( gc.cullProgram );
		}
		if ( gc.depthProgram ) {
			gcgl.DeleteProgram( gc.depthProgram );
		}
		if ( gc.downProgram ) {
			gcgl.DeleteProgram( gc.downProgram );
		}
	}
	R_GpuCull_InitGL();
}

/*
==================
RB_GpuCull_BeginPrepass

Called by the merged depth prepass. True when its groups have to be culled and drawn with
RB_GpuCull_MultiDrawPrepass(); the caller then registers every merged surface draw.
==================
*/
bool RB_GpuCull_BeginPrepass( void ) {
	gc.prepassView = NULL;
	if ( !r_gpuCulling.GetBool() || !r_gpuCullPrepass.GetBool() ) {
		return false;
	}
	if ( !GC_ViewIsEligible( backEnd.viewDef ) || !GC_CheckSupport() || !GC_CreatePrograms() ) {
		return false;
	}
	gc.prepass.objects.SetNum( 0, false );
	GC_BeginSpaces();
	gc.prepassView = backEnd.viewDef;
	return true;
}

/*
==================
RB_GpuCull_AddPrepassObject

Registers one merged surface draw: its indexes are numIndexes indexes starting at firstIndex of
the element buffer the merged groups are drawn from. Returns the command index.
==================
*/
int RB_GpuCull_AddPrepassObject( const drawSurf_t *surf, int firstIndex, int numIndexes ) {
	gcObject_t o;
	if ( !GC_FillObject( surf, o, true ) ) {
		// no geometry to test: draw it always
		memset( &o, 0, sizeof( o ) );
		o.info[0] = GC_SpaceIndex( surf->space );
		o.info[1] = GC_FLAG_ALWAYS;
	}
	o.info[2] = numIndexes;
	o.info[3] = firstIndex;
	return gc.prepass.objects.Append( o );
}

/*
==================
RB_GpuCull_CullPrepassPhase1

Culls the registered prepass draws against the frustum and last frame's Hi-Z.
==================
*/
void RB_GpuCull_CullPrepassPhase1( void ) {
	if ( gc.prepassView != backEnd.viewDef || gc.prepass.objects.Num() == 0 ) {
		return;
	}
	const viewDef_t *viewDef = backEnd.viewDef;
	GC_MultiplyMatrix( viewDef->projectionMatrix, viewDef->worldSpace.modelViewMatrix, gc.viewProj );

	// last frame's main view, the views of this frame are not drawn yet
	const bool prevOcclusion = r_gpuCullOcclusion.GetBool() && !viewDef->isSubview && gc.prevHiz >= 0
		&& backEnd.frameCount - gc.prevFrame >= 0 && backEnd.frameCount - gc.prevFrame <= 2;

	GC_UploadBatch( gc.prepass, true );
	// u_hiz is unused in phase 1 but needs a complete texture: the previous Hi-Z, or the scratch one
	// at the size GC_BuildHiz() gives it anyway (no reallocation)
	if ( !prevOcclusion ) {
		gc.hizIndex = ( gc.prevHiz == 0 ) ? 1 : 0;
		GC_AllocHiz( gc.hiz[gc.hizIndex], viewDef->viewport.x2 - viewDef->viewport.x1 + 1,
			viewDef->viewport.y2 - viewDef->viewport.y1 + 1 );
	} else {
		gc.hizIndex = gc.prevHiz;
	}
	GC_Dispatch( gc.prepass, GC_MODE_PREPASS1, false, prevOcclusion );
}

/*
==================
RB_GpuCull_MultiDrawPrepass

Draws numCommands prepass commands starting at firstCommand with one glMultiDrawElementsIndirect.
phase 1 or 2. The element buffer and the vertex arrays must be bound by the caller.
==================
*/
void RB_GpuCull_MultiDrawPrepass( int phase, int firstCommand, int numCommands ) {
	const GLuint buffer = ( phase == 2 ) ? gc.prepass.commandBuffer2 : gc.prepass.commandBuffer;
	gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, buffer );
	gcgl.MultiDrawElementsIndirect( GL_TRIANGLES, GL_UNSIGNED_INT,
		(const void *)( (intptr_t)firstCommand * GC_COMMAND_BYTES ), numCommands, 0 );
	gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, 0 );
	gc.indirectBound = false;
}

/*
==================
RB_GpuCull_EndDepthPrepass

Called at the end of RB_STD_FillDepthBuffer(): builds the Hi-Z of the view, runs phase 2 of the
merged prepass (draws through RB_DrawMerge_DrawCulledPhase2) and culls the light / shader passes.
==================
*/
void RB_GpuCull_EndDepthPrepass( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	gc.passesView = NULL;
	gc.hizBuilt = false;
	if ( !r_gpuCulling.GetBool() ) {
		gc.prepassView = NULL;
		return;
	}
	const viewDef_t *viewDef = backEnd.viewDef;
	if ( !GC_ViewIsEligible( viewDef ) || !GC_CheckSupport() || !GC_CreatePrograms() ) {
		gc.prepassView = NULL;
		return;
	}

	const bool phase2 = ( gc.prepassView == viewDef ) && gc.prepass.objects.Num() > 0;
	const bool passes = r_gpuCullPasses.GetBool() && r_useIndexBuffers.GetBool();
	// the main view keeps its Hi-Z for next frame's phase 1
	const bool keep = r_gpuCullPrepass.GetBool() && r_drawMerge.GetBool() && !viewDef->isSubview;
	if ( !phase2 && !passes && !keep ) {
		gc.prepassView = NULL;
		return;
	}

	if ( !phase2 ) {
		GC_BeginSpaces();
	}
	GC_MultiplyMatrix( viewDef->projectionMatrix, viewDef->worldSpace.modelViewMatrix, gc.viewProj );
	GC_BuildHiz();

	if ( phase2 ) {
		GC_Dispatch( gc.prepass, GC_MODE_PREPASS2, r_gpuCullOcclusion.GetBool(), false );
		if ( r_showGpuCull.GetBool() ) {
			const int num = gc.prepass.objects.Num();
			const int drawn1 = GC_CountVisible( gc.prepass.commandBuffer, num );
			const int drawn2 = GC_CountVisible( gc.prepass.commandBuffer2, num );
			common->Printf( "r_gpuCulling prepass: %i merged surfaces, %i drawn in phase 1, %i in phase 2, %i culled\n",
				num, drawn1, drawn2, num - drawn1 - drawn2 );
		}
		RB_DrawMerge_DrawCulledPhase2();
	}

	if ( passes ) {
		GC_CullPasses( drawSurfs, numDrawSurfs );
	}

	if ( keep ) {
		gc.prevHiz = gc.hizIndex;
		gc.prevFrame = backEnd.frameCount;
		memcpy( gc.prevViewProj, gc.viewProj, sizeof( gc.prevViewProj ) );
	}
	gc.prepassView = NULL;
}

/*
==================
RB_GpuCull_DrawElements

Draws the surface like RB_DrawElementsWithCounters(), with the indirect command the culling wrote
for it. Returns false, without drawing, when the surface has no command or the current state
doesn't allow culling (the caller then uses the original draw).
==================
*/
bool RB_GpuCull_DrawElements( const drawSurf_t *surf ) {
	if ( gc.passesView == NULL || gc.passesView != backEnd.viewDef || !r_gpuCulling.GetBool() ) {
		return false;
	}
	// a stage that ignores depth is visible through walls
	if ( backEnd.glState.glStateBits & GLS_DEPTHFUNC_ALWAYS ) {
		return false;
	}
	if ( r_singleTriangle.GetBool() || !r_useIndexBuffers.GetBool() ) {
		return false;
	}
	// Code Modification - GPU Light Culling: light surfaces culled per triangle on the GPU draw their own
	// culled index list (tr_gpulightcull.cpp); a command here would draw all of their indexes.
	if ( surf->geo && surf->geo->gpuLightCull ) {
		return false;
	}
	// End of Code Modification - GPU Light Culling

	const int ptrBits = (int)( (intptr_t)surf >> 4 );
	const int key = gcPassHash.GenerateKey( ptrBits, ptrBits >> 12 );
	int index = -1;
	for ( int i = gcPassHash.First( key ); i != -1; i = gcPassHash.Next( i ) ) {
		if ( gcPassSurfs[i] == surf ) {
			index = i;
			break;
		}
	}
	if ( index < 0 ) {
		return false;
	}
	// the command holds the index buffer offset seen when it was culled
	const srfTriangles_t *tri = surf->geo;
	if ( tri->indexCache != gcPassIndexCaches[index] || tri->indexCache->tag == TAG_FREE
		|| tri->indexCache->offset != gcPassIndexOffsets[index] ) {
		return false;
	}

	backEnd.pc.c_drawElements++;
	backEnd.pc.c_drawIndexes += tri->numIndexes;
	backEnd.pc.c_drawVertexes += tri->numVerts;
	backEnd.pc.c_vboIndexes += tri->numIndexes;

	vertexCache.Position( tri->indexCache );	// binds the element buffer
	if ( !gc.indirectBound ) {
		gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, gc.passes.commandBuffer );
		gc.indirectBound = true;
	}
	gcgl.DrawElementsIndirect( GL_TRIANGLES, GL_INDEX_TYPE, (const void *)( (intptr_t)index * GC_COMMAND_BYTES ) );
	return true;
}

/*
==================
RB_GpuCull_EndView

Called at the end of RB_STD_DrawView(): the commands of the view are not valid any more.
==================
*/
void RB_GpuCull_EndView( void ) {
	if ( gc.indirectBound ) {
		gcgl.BindBuffer( GC_GL_DRAW_INDIRECT_BUFFER, 0 );
		gc.indirectBound = false;
	}
	gc.passesView = NULL;
	gc.prepassView = NULL;
}

// End of Code Modification - GPU Culling
