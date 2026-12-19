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

// Code Modification - GPU Skinning: whole file.
//
// GPU skinning of MD5 meshes (r_gpuSkinning)
// ------------------------------------------
// The original renderer skins every visible animated mesh on the CPU each frame:
// idMD5Mesh::UpdateSurface() transforms the positions, R_DeriveTangents() rebuilds normals and
// tangents from the deformed triangles, and R_CreateAmbientCache() uploads the 60 byte idDrawVert
// array into a fresh vertex buffer. Tangent derivation and the upload are the expensive parts.
//
// Modern id Tech skins on the GPU once per frame into a vertex stream that every later pass
// reads (depth, lighting, shadow maps, and later ray tracing). This file does the same with
// OpenGL 3.0 transform feedback, which works on the ARB2-era pipeline without touching any of its
// shaders:
//
// * Per mesh, built once on first use: a static vertex buffer with the bind pose normal and
//   tangents of every output vertex (derived with the stock R_DeriveTangents() on the bind pose, so
//   seams, mirrored vertexes and unsmoothed tangents follow the original rules), plus a float
//   texture with the MD5 weights exactly as the CPU skinning code uses them (joint, weight,
//   pre-scaled offset).
// * Per frame and entity: the joint matrices are appended to one float texture. For normals each
//   joint also gets the rotation "animated * inverse bind", computed on the CPU (a few hundred
//   multiplies per entity).
// * R_CreateAmbientCache() of a GPU skinned surface allocates the ambient vertex cache block
//   without data and queues a skinning job instead of deriving tangents and uploading the vertexes.
// * At the start of the back end, one transform feedback pass per surface writes complete
//   idDrawVert records straight into those blocks. Every consumer of the ambient cache (depth
//   fill, interactions, stages, fog, shadow maps, clustered forward, mod shaders) works unchanged.
//
// What still runs on the CPU, and why
// -----------------------------------
// Positions are still skinned on the CPU (the cheap SIMD part of the original code): stencil shadow
// volume silhouettes, light triangle culling, decal and overlay projection, traces and bounds all
// read tri->verts. The GPU positions use the same weights, joints and summation order, so the
// rendered surface and the CPU shadow volumes line up. Normals and tangents are NOT derived on the
// CPU anymore unless something else asks for them (tri->tangentsCalculated stays false, so any
// CPU consumer still gets them through the original R_DeriveTangents() path).
//
// Differences from the original look
// ----------------------------------
// Normals and tangents are the skinned bind pose tangent frames instead of being re-derived from
// the deformed triangles every frame. This is the standard approach of GPU skinning (and of the
// BFG edition renderer); shading on strongly bent joints can differ slightly.
//
// Surfaces that keep the original CPU path
// ----------------------------------------
// MD5 skin scale (SHADERPARM_MD5_SKINSCALE), materials with deforms (they read CPU normals),
// meshes whose data doesn't fit the texture limits, any frame where the ambient cache must be
// recreated after the entity's joints are no longer known (vertex cache purge on a cached model),
// and everything when the GL 3.0 entry points, GLSL 1.30 or vertex buffer objects are missing.
//
// Cost: r_gpuSkinning 0 (default) allocates nothing and takes the original code path. With 1 the
// GPU runs one vertex shader invocation per skinned vertex and frame (a loop over its weights) and
// the CPU uploads 96 bytes per joint instead of 60 bytes per vertex.
//
// Code Modification - Full GPU Skinning: r_gpuSkinningFull
// ---------------------------------------------------------
// With r_gpuSkinningFull 1 (needs r_gpuSkinning 1) the CPU no longer skins positions every frame
// either. idMD5Mesh::UpdateSurface() only copies the entity's joints (48 bytes per joint) and sets
// conservative surface bounds from the joint origins and the largest weight offset of every joint
// (every vertex is a convex combination of points inside those spheres, so the box always holds
// the real surface). The CPU positions become "pending": R_GpuSkin_EnsureCpuPositions() skins them
// on demand, at most once per instantiation, from the joint copy, so it is also safe in a later frame
// of a cached model. The CPU consumers ask for them where they read tri->verts: traces, overlays,
// decals, CPU shadow volumes, light triangle culling, tangent / face plane derivation, ray tracing.
// The ones that would otherwise force a CPU skin every frame get a GPU friendly alternative instead:
// * light triangles of a pending surface reference all of its indexes (no per triangle light culling;
//   this is what the BFG edition does for skinned meshes; the light pass is scissored and the light
//   projection / falloff textures are zero outside the light, so only fill rate changes);
// * stencil shadow volumes come from tr_gpushadow.cpp (r_gpuShadowVolumes 1), which reads the skinned
//   positions straight from the ambient vertex cache block;
// * depth prepass draw merging (r_drawMerge) hands pending surfaces back to the original depth pass,
//   which draws the GPU written vertex cache block.
// Materials that read CPU positions during the front end (subviews, GUI surfaces, skybox and wobble sky
// texgen) keep the r_gpuSkinningFull 0 behaviour. Overlays (blood splats on monsters) still need CPU
// positions every frame the entity is re-instantiated, because AddOverlaySurfacesToModel() copies
// them; such entities pay the original skinning cost, nothing more.
// Cost: 0 (default) takes the PR 16 path exactly. 1 adds a joint copy per surface and frame on the
// CPU and saves the SIMD skinning of every vertex unless a consumer asks for it.
// End of Code Modification - Full GPU Skinning

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer

idCVar r_gpuSkinning( "r_gpuSkinning", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"skin MD5 meshes on the GPU with transform feedback (needs OpenGL 3.0). 0 = original CPU skinning and tangent derivation" );
idCVar r_showGpuSkinning( "r_showGpuSkinning", "0", CVAR_RENDERER | CVAR_BOOL,
	"print the number of GPU skinned surfaces, vertexes and joints every frame" );
// Code Modification - Full GPU Skinning: separate switch, so r_gpuSkinning 1 alone keeps the PR 16 behaviour.
idCVar r_gpuSkinningFull( "r_gpuSkinningFull", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"with r_gpuSkinning 1: don't skin MD5 positions on the CPU every frame, only when a CPU consumer (traces, overlays, decals, CPU shadow volumes, ray tracing) asks for them. 0 = original per frame CPU positions" );
// End of Code Modification - Full GPU Skinning

/*
=================================================================================

GL entry points and constants (own copies, so nothing depends on the qgl header version)

=================================================================================
*/

#define GS_GL_VERTEX_SHADER					0x8B31
#define GS_GL_COMPILE_STATUS				0x8B81
#define GS_GL_LINK_STATUS					0x8B82
#define GS_GL_RGBA32F						0x8814
#define GS_GL_RASTERIZER_DISCARD			0x8C89
#define GS_GL_TRANSFORM_FEEDBACK_BUFFER		0x8C8E
#define GS_GL_INTERLEAVED_ATTRIBS			0x8C8C
#define GS_GL_ARRAY_BUFFER					0x8892
#define GS_GL_STATIC_DRAW					0x88E4

// pointer sized GL integer types, spelled out because older glext headers lack the GL 1.5 names
typedef intptr_t		gsIntptr;
typedef intptr_t		gsSizeiptr;

typedef GLuint			( APIENTRY *gsCreateShader_t )( GLenum type );
typedef void			( APIENTRY *gsDeleteShader_t )( GLuint shader );
typedef void			( APIENTRY *gsShaderSource_t )( GLuint shader, GLsizei count, const char **string, const GLint *length );
typedef void			( APIENTRY *gsCompileShader_t )( GLuint shader );
typedef void			( APIENTRY *gsGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void			( APIENTRY *gsGetShaderInfoLog_t )( GLuint shader, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef GLuint			( APIENTRY *gsCreateProgram_t )( void );
typedef void			( APIENTRY *gsDeleteProgram_t )( GLuint program );
typedef void			( APIENTRY *gsAttachShader_t )( GLuint program, GLuint shader );
typedef void			( APIENTRY *gsBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void			( APIENTRY *gsLinkProgram_t )( GLuint program );
typedef void			( APIENTRY *gsGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void			( APIENTRY *gsGetProgramInfoLog_t )( GLuint program, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef void			( APIENTRY *gsUseProgram_t )( GLuint program );
typedef GLint			( APIENTRY *gsGetUniformLocation_t )( GLuint program, const char *name );
typedef void			( APIENTRY *gsUniform1i_t )( GLint location, GLint v0 );
typedef void			( APIENTRY *gsTransformFeedbackVaryings_t )( GLuint program, GLsizei count, const char **varyings, GLenum bufferMode );
typedef void			( APIENTRY *gsBeginTransformFeedback_t )( GLenum primitiveMode );
typedef void			( APIENTRY *gsEndTransformFeedback_t )( void );
typedef void			( APIENTRY *gsBindBufferRange_t )( GLenum target, GLuint index, GLuint buffer, gsIntptr offset, gsSizeiptr size );
typedef void			( APIENTRY *gsBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void			( APIENTRY *gsGenVertexArrays_t )( GLsizei n, GLuint *arrays );
typedef void			( APIENTRY *gsDeleteVertexArrays_t )( GLsizei n, const GLuint *arrays );
typedef void			( APIENTRY *gsBindVertexArray_t )( GLuint array );
typedef void			( APIENTRY *gsVertexAttribPointer_t )( GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer );
typedef void			( APIENTRY *gsEnableVertexAttribArray_t )( GLuint index );
typedef void			( APIENTRY *gsGenBuffers_t )( GLsizei n, GLuint *buffers );
typedef void			( APIENTRY *gsDeleteBuffers_t )( GLsizei n, const GLuint *buffers );
typedef void			( APIENTRY *gsBindBuffer_t )( GLenum target, GLuint buffer );
typedef void			( APIENTRY *gsBufferData_t )( GLenum target, gsSizeiptr size, const void *data, GLenum usage );

typedef struct {
	gsCreateShader_t				CreateShader;
	gsDeleteShader_t				DeleteShader;
	gsShaderSource_t				ShaderSource;
	gsCompileShader_t				CompileShader;
	gsGetShaderiv_t					GetShaderiv;
	gsGetShaderInfoLog_t			GetShaderInfoLog;
	gsCreateProgram_t				CreateProgram;
	gsDeleteProgram_t				DeleteProgram;
	gsAttachShader_t				AttachShader;
	gsBindAttribLocation_t			BindAttribLocation;
	gsLinkProgram_t					LinkProgram;
	gsGetProgramiv_t				GetProgramiv;
	gsGetProgramInfoLog_t			GetProgramInfoLog;
	gsUseProgram_t					UseProgram;
	gsGetUniformLocation_t			GetUniformLocation;
	gsUniform1i_t					Uniform1i;
	gsTransformFeedbackVaryings_t	TransformFeedbackVaryings;
	gsBeginTransformFeedback_t		BeginTransformFeedback;
	gsEndTransformFeedback_t		EndTransformFeedback;
	gsBindBufferRange_t				BindBufferRange;
	gsBindBufferBase_t				BindBufferBase;
	gsGenVertexArrays_t				GenVertexArrays;
	gsDeleteVertexArrays_t			DeleteVertexArrays;
	gsBindVertexArray_t				BindVertexArray;
	gsVertexAttribPointer_t			VertexAttribPointer;
	gsEnableVertexAttribArray_t		EnableVertexAttribArray;
	gsGenBuffers_t					GenBuffers;
	gsDeleteBuffers_t				DeleteBuffers;
	gsBindBuffer_t					BindBuffer;
	gsBufferData_t					BufferData;
} gsGL_t;

static gsGL_t gsgl;

/*
=================================================================================

Data

=================================================================================
*/

// all float textures are this wide, texel i lives at ( i & 1023, i >> 10 )
static const int GS_TEX_WIDTH_SHIFT	= 10;
static const int GS_TEX_WIDTH		= 1 << GS_TEX_WIDTH_SHIFT;

// texels per joint in the joint texture: 3 rows of the animated joint matrix (rotation and
// translation, for positions) and 3 rows of animated * inverse bind rotation (for normals)
static const int GS_TEXELS_PER_JOINT = 6;

// texels per weight in the weight texture: ( offset * weight, weight ), ( joint, 0, 0, 0 )
static const int GS_TEXELS_PER_WEIGHT = 2;

// floats per output vertex in the static per mesh vertex buffer
// st[2], bind normal[3], bind tangent0[3], bind tangent1[3], first weight, weight count
static const int GS_VERTEX_FLOATS = 13;

// one MD5 mesh, built on first use and kept until the mesh is freed
struct gpuSkinMesh_s {
	int				numOutputVerts;
	int				numWeights;
	int				numJoints;
	const void *	bindKey;			// the model; meshes of one model share joints and bind pose
	float *			vertexData;			// [numOutputVerts * GS_VERTEX_FLOATS]
	idVec4 *		weightData;			// [weightTexHeight * GS_TEX_WIDTH]
	int				weightTexHeight;
	float *			bindRotation;		// [numJoints * 9] rows of the bind pose joint rotations

	// GL objects, recreated after a vid_restart from the arrays above
	GLuint			vbo;
	GLuint			weightTex;

	// Code Modification - Full GPU Skinning: what R_GpuSkin_EnsureCpuPositions() and the conservative
	// bounds need. The weight arrays belong to the idMD5Mesh, which outlives this struct.
	const idVec4 *	cpuWeights;			// idMD5Mesh::scaledWeights
	const int *		cpuWeightIndex;		// idMD5Mesh::weightIndex
	int				cpuNumWeights;
	int				numSourceVerts;		// vertexes before the mirrored seam copies
	int				numBoundJoints;		// joints with at least one weight
	int *			boundJoints;		// [numBoundJoints]
	float *			boundRadius;		// [numBoundJoints] largest weight offset of the joint
	float			weightSumError;		// largest | 1 - sum of a vertex's weights |
	// End of Code Modification - Full GPU Skinning
};

// one skinned surface (srfTriangles_t::gpuSkin)
struct gpuSkinSurface_s {
	gpuSkinMesh_t *		mesh;
	const idJointMat *	joints;			// renderEntity_t::joints, only valid during frameCount
	int					numJoints;
	int					frameCount;		// tr.frameCount of the instantiation, -1 = CPU path

	// Code Modification - Full GPU Skinning: tri->verts positions not skinned yet (r_gpuSkinningFull).
	// jointCopy holds the pose of the instantiation, so the positions can be skinned (CPU) or the
	// vertex cache refilled (GPU) after renderEntity_t::joints may have changed or been freed.
	bool				cpuPositionsPending;
	bool				jointCopyValid;	// jointCopy holds the pose of the current instantiation
	idJointMat *		jointCopy;
	int					jointCopyAlloc;
	// End of Code Modification - Full GPU Skinning
};

typedef struct {
	gpuSkinMesh_t *	mesh;				// NULL if the mesh was freed before the back end ran
	GLuint			vbo;				// the ambient cache block written by this job
	intptr_t		offset;
	int				size;
	int				numVerts;
	int				jointBase;			// first texel of the job's joints in the joint texture
} gpuSkinJob_t;

typedef struct {
	const idJointMat *	joints;
	const void *		bindKey;
	int					numJoints;
	int					base;
} gpuSkinJointSet_t;

typedef struct {
	bool			loaded;				// entry points looked up for the current context
	bool			supported;
	bool			programTried;
	bool			programOk;
	GLuint			program;
	GLint			jointBaseLocation;
	GLuint			vao;
	GLuint			jointTex;
	int				jointTexHeight;

	// per frame, filled by the front end and consumed by RB_GpuSkin_ExecuteJobs()
	int							jobFrame;
	idList<gpuSkinJob_t>		jobs;
	idList<idVec4>				jointData;
	idList<gpuSkinJointSet_t>	jointSets;
} gpuSkinState_t;

static gpuSkinState_t gs;

// every mesh with GPU data, so their GL objects can be dropped with the context
static idList<gpuSkinMesh_t *> gsMeshes;

/*
=================================================================================

Shader

=================================================================================
*/

// One invocation per output vertex. The position is the exact CPU formula of
// idSIMD::TransformVerts(): sum over the weights of joint * ( offset * weight, weight ).
// Normal and tangents are the bind pose frame rotated by the weighted "animated * inverse bind"
// rotations, renormalized to their bind pose length (R_DeriveTangents() output may not be unit).
// The outputs are captured interleaved in idDrawVert order: xyz, st, normal, tangents[2], color.
// MD5 vertexes have no colors (idDrawVert::Clear() zeroes them), and 0.0f is four zero bytes.
static const char *gsVertexShader =
	"#version 130\n"
	"in vec2 a_weights;\n"				// first weight, weight count
	"in vec2 a_st;\n"
	"in vec3 a_normal;\n"
	"in vec3 a_tangent0;\n"
	"in vec3 a_tangent1;\n"
	"uniform sampler2D u_weightTex;\n"
	"uniform sampler2D u_jointTex;\n"
	"uniform int u_jointBase;\n"
	"out vec3 o_xyz;\n"
	"out vec2 o_st;\n"
	"out vec3 o_normal;\n"
	"out vec3 o_tangent0;\n"
	"out vec3 o_tangent1;\n"
	"out float o_color;\n"
	"ivec2 TexelCoord( int i ) {\n"
	"	return ivec2( i & 1023, i >> 10 );\n"
	"}\n"
	"vec3 Renormalize( vec3 v, vec3 bind ) {\n"
	"	float len = length( v );\n"
	"	return ( len > 1e-20 ) ? v * ( length( bind ) / len ) : bind;\n"
	"}\n"
	"void main() {\n"
	"	int first = int( a_weights.x + 0.5 );\n"
	"	int count = int( a_weights.y + 0.5 );\n"
	"	vec3 pos = vec3( 0.0 );\n"
	"	vec3 n = vec3( 0.0 );\n"
	"	vec3 t0 = vec3( 0.0 );\n"
	"	vec3 t1 = vec3( 0.0 );\n"
	"	for ( int k = 0; k < count; k++ ) {\n"
	"		int w = ( first + k ) * 2;\n"
	"		vec4 sw = texelFetch( u_weightTex, TexelCoord( w ), 0 );\n"
	"		int joint = int( texelFetch( u_weightTex, TexelCoord( w + 1 ), 0 ).x + 0.5 );\n"
	"		int j = u_jointBase + joint * 6;\n"
	"		vec4 m0 = texelFetch( u_jointTex, TexelCoord( j + 0 ), 0 );\n"
	"		vec4 m1 = texelFetch( u_jointTex, TexelCoord( j + 1 ), 0 );\n"
	"		vec4 m2 = texelFetch( u_jointTex, TexelCoord( j + 2 ), 0 );\n"
	"		vec3 r0 = texelFetch( u_jointTex, TexelCoord( j + 3 ), 0 ).xyz;\n"
	"		vec3 r1 = texelFetch( u_jointTex, TexelCoord( j + 4 ), 0 ).xyz;\n"
	"		vec3 r2 = texelFetch( u_jointTex, TexelCoord( j + 5 ), 0 ).xyz;\n"
	"		pos += vec3( dot( m0, sw ), dot( m1, sw ), dot( m2, sw ) );\n"
	"		n += sw.w * vec3( dot( r0, a_normal ), dot( r1, a_normal ), dot( r2, a_normal ) );\n"
	"		t0 += sw.w * vec3( dot( r0, a_tangent0 ), dot( r1, a_tangent0 ), dot( r2, a_tangent0 ) );\n"
	"		t1 += sw.w * vec3( dot( r0, a_tangent1 ), dot( r1, a_tangent1 ), dot( r2, a_tangent1 ) );\n"
	"	}\n"
	"	o_xyz = pos;\n"
	"	o_st = a_st;\n"
	"	o_normal = Renormalize( n, a_normal );\n"
	"	o_tangent0 = Renormalize( t0, a_tangent0 );\n"
	"	o_tangent1 = Renormalize( t1, a_tangent1 );\n"
	"	o_color = 0.0;\n"
	"	gl_Position = vec4( 0.0, 0.0, 0.0, 1.0 );\n"
	"}\n";

// generic attribute slots of the inputs; a_weights takes slot 0 because compatibility contexts
// only draw when attribute 0 (or the conventional vertex array) is enabled
static const int GS_ATTRIB_WEIGHTS		= 0;
static const int GS_ATTRIB_ST			= 1;
static const int GS_ATTRIB_NORMAL		= 2;
static const int GS_ATTRIB_TANGENT0		= 3;
static const int GS_ATTRIB_TANGENT1		= 4;

/*
=================================================================================

Helpers

=================================================================================
*/

static void *GS_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define GS_LOAD( member, name, alt ) \
	gsgl.member = ( gs##member##_t )GS_GetProc( name, alt ); \
	if ( !gsgl.member ) { missing = name; }

/*
==================
GS_LoadEntryPoints

Looks up everything once per context. Only reports support; the program is created by the first
frame that wants GPU skinning, so r_gpuSkinning 0 creates no GL objects at all.
==================
*/
static void GS_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &gsgl, 0, sizeof( gsgl ) );

	GS_LOAD( CreateShader, "glCreateShader", NULL );
	GS_LOAD( DeleteShader, "glDeleteShader", NULL );
	GS_LOAD( ShaderSource, "glShaderSource", NULL );
	GS_LOAD( CompileShader, "glCompileShader", NULL );
	GS_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	GS_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	GS_LOAD( CreateProgram, "glCreateProgram", NULL );
	GS_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	GS_LOAD( AttachShader, "glAttachShader", NULL );
	GS_LOAD( BindAttribLocation, "glBindAttribLocation", NULL );
	GS_LOAD( LinkProgram, "glLinkProgram", NULL );
	GS_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	GS_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	GS_LOAD( UseProgram, "glUseProgram", NULL );
	GS_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	GS_LOAD( Uniform1i, "glUniform1i", NULL );
	GS_LOAD( TransformFeedbackVaryings, "glTransformFeedbackVaryings", "glTransformFeedbackVaryingsEXT" );
	GS_LOAD( BeginTransformFeedback, "glBeginTransformFeedback", "glBeginTransformFeedbackEXT" );
	GS_LOAD( EndTransformFeedback, "glEndTransformFeedback", "glEndTransformFeedbackEXT" );
	GS_LOAD( BindBufferRange, "glBindBufferRange", "glBindBufferRangeEXT" );
	GS_LOAD( BindBufferBase, "glBindBufferBase", "glBindBufferBaseEXT" );
	GS_LOAD( GenVertexArrays, "glGenVertexArrays", NULL );
	GS_LOAD( DeleteVertexArrays, "glDeleteVertexArrays", NULL );
	GS_LOAD( BindVertexArray, "glBindVertexArray", NULL );
	GS_LOAD( VertexAttribPointer, "glVertexAttribPointer", "glVertexAttribPointerARB" );
	GS_LOAD( EnableVertexAttribArray, "glEnableVertexAttribArray", "glEnableVertexAttribArrayARB" );
	GS_LOAD( GenBuffers, "glGenBuffers", "glGenBuffersARB" );
	GS_LOAD( DeleteBuffers, "glDeleteBuffers", "glDeleteBuffersARB" );
	GS_LOAD( BindBuffer, "glBindBuffer", "glBindBufferARB" );
	GS_LOAD( BufferData, "glBufferData", "glBufferDataARB" );

	// the transform feedback output must match idDrawVert byte for byte
	idDrawVert dv;
	const byte *base = (const byte *)&dv;
	const bool layoutOk = sizeof( idDrawVert ) == 60
		&& (const byte *)dv.xyz.ToFloatPtr() - base == 0
		&& (const byte *)dv.st.ToFloatPtr() - base == 12
		&& (const byte *)dv.normal.ToFloatPtr() - base == 20
		&& (const byte *)dv.tangents[0].ToFloatPtr() - base == 32
		&& (const byte *)dv.tangents[1].ToFloatPtr() - base == 44
		&& (const byte *)dv.color - base == 56;

	gs.loaded = true;
	// GLSL 1.30, texelFetch and transform feedback are OpenGL 3.0; the output lands in the
	// vertex cache, which therefore has to use buffer objects
	gs.supported = ( missing == NULL ) && glConfig.glVersion >= 3.0f && vertexCache.IsFast() && layoutOk
		&& glConfig.maxTextureSize >= GS_TEX_WIDTH;

	if ( missing ) {
		common->Printf( "GPU skinning unavailable: missing %s\n", missing );
	} else if ( !layoutOk ) {
		common->Printf( "GPU skinning unavailable: unexpected idDrawVert layout\n" );
	} else if ( !gs.supported ) {
		common->Printf( "GPU skinning unavailable: needs OpenGL 3.0 and vertex buffer objects\n" );
	} else {
		common->Printf( "GPU skinning available (r_gpuSkinning)\n" );
	}
}

static GLuint GS_CreateProgram( void ) {
	GLuint vs = gsgl.CreateShader( GS_GL_VERTEX_SHADER );
	gsgl.ShaderSource( vs, 1, &gsVertexShader, NULL );
	gsgl.CompileShader( vs );
	GLint ok = 0;
	gsgl.GetShaderiv( vs, GS_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gsgl.GetShaderInfoLog( vs, sizeof( log ), NULL, log );
		common->Warning( "r_gpuSkinning: skinning shader failed to compile:\n%s", log );
		gsgl.DeleteShader( vs );
		return 0;
	}

	GLuint prog = gsgl.CreateProgram();
	gsgl.AttachShader( prog, vs );
	gsgl.BindAttribLocation( prog, GS_ATTRIB_WEIGHTS, "a_weights" );
	gsgl.BindAttribLocation( prog, GS_ATTRIB_ST, "a_st" );
	gsgl.BindAttribLocation( prog, GS_ATTRIB_NORMAL, "a_normal" );
	gsgl.BindAttribLocation( prog, GS_ATTRIB_TANGENT0, "a_tangent0" );
	gsgl.BindAttribLocation( prog, GS_ATTRIB_TANGENT1, "a_tangent1" );

	// must be set before linking
	const char *varyings[] = { "o_xyz", "o_st", "o_normal", "o_tangent0", "o_tangent1", "o_color" };
	gsgl.TransformFeedbackVaryings( prog, 6, varyings, GS_GL_INTERLEAVED_ATTRIBS );

	gsgl.LinkProgram( prog );
	gsgl.DeleteShader( vs );	// the program keeps it alive
	ok = 0;
	gsgl.GetProgramiv( prog, GS_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gsgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_gpuSkinning: skinning shader failed to link:\n%s", log );
		gsgl.DeleteProgram( prog );
		return 0;
	}

	gsgl.UseProgram( prog );
	gsgl.Uniform1i( gsgl.GetUniformLocation( prog, "u_weightTex" ), 0 );
	gsgl.Uniform1i( gsgl.GetUniformLocation( prog, "u_jointTex" ), 1 );
	gs.jointBaseLocation = gsgl.GetUniformLocation( prog, "u_jointBase" );
	gsgl.UseProgram( 0 );
	return prog;
}

/*
==================
GS_EnsureProgram

Called from the front end the first time a frame wants GPU skinning. Creating the program here
instead of in the back end means a failure falls back to the CPU path before any ambient cache
block has been left waiting for a skinning job.
==================
*/
static bool GS_EnsureProgram( void ) {
	if ( gs.programTried ) {
		return gs.programOk;
	}
	gs.programTried = true;

	gs.program = GS_CreateProgram();
	if ( !gs.program ) {
		common->Warning( "r_gpuSkinning: using the original CPU skinning" );
		gs.programOk = false;
		return false;
	}

	// a vertex array object of our own keeps the engine's client array state untouched
	gsgl.GenVertexArrays( 1, &gs.vao );
	gsgl.BindVertexArray( gs.vao );
	gsgl.EnableVertexAttribArray( GS_ATTRIB_WEIGHTS );
	gsgl.EnableVertexAttribArray( GS_ATTRIB_ST );
	gsgl.EnableVertexAttribArray( GS_ATTRIB_NORMAL );
	gsgl.EnableVertexAttribArray( GS_ATTRIB_TANGENT0 );
	gsgl.EnableVertexAttribArray( GS_ATTRIB_TANGENT1 );
	gsgl.BindVertexArray( 0 );

	gs.programOk = true;
	return true;
}

static GLuint GS_CreateFloatTexture( int height, const void *data ) {
	GLuint tex = 0;
	qglGenTextures( 1, &tex );
	qglBindTexture( GL_TEXTURE_2D, tex );
	// texelFetch ignores filtering, but the texture must still be complete without mipmaps
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexImage2D( GL_TEXTURE_2D, 0, GS_GL_RGBA32F, GS_TEX_WIDTH, height, 0, GL_RGBA, GL_FLOAT, data );
	return tex;
}

// binds a raw GL texture and invalidates the engine's texture cache for that unit,
// so the next idImage::Bind() on it really rebinds
static void GS_BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
	backEnd.glState.currenttmu = unit;
}

static void GS_FreeMeshGL( gpuSkinMesh_t *mesh ) {
	if ( mesh->vbo ) {
		gsgl.DeleteBuffers( 1, &mesh->vbo );
		mesh->vbo = 0;
	}
	if ( mesh->weightTex ) {
		qglDeleteTextures( 1, &mesh->weightTex );
		mesh->weightTex = 0;
	}
}

static bool GS_CreateMeshGL( gpuSkinMesh_t *mesh ) {
	if ( mesh->vbo && mesh->weightTex ) {
		return true;
	}
	GS_FreeMeshGL( mesh );

	gsgl.GenBuffers( 1, &mesh->vbo );
	gsgl.BindBuffer( GS_GL_ARRAY_BUFFER, mesh->vbo );
	gsgl.BufferData( GS_GL_ARRAY_BUFFER, mesh->numOutputVerts * GS_VERTEX_FLOATS * sizeof( float ), mesh->vertexData, GS_GL_STATIC_DRAW );
	gsgl.BindBuffer( GS_GL_ARRAY_BUFFER, 0 );

	mesh->weightTex = GS_CreateFloatTexture( mesh->weightTexHeight, mesh->weightData );
	// the engine's texture cache for this unit no longer matches what is bound
	backEnd.glState.tmu[backEnd.glState.currenttmu].current2DMap = -1;

	return mesh->vbo != 0 && mesh->weightTex != 0;
}

/*
=================================================================================

Front end

=================================================================================
*/

/*
==================
R_GpuSkin_Enabled

True when r_gpuSkinning is on and works on this context.
==================
*/
bool R_GpuSkin_Enabled( void ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_gpuSkinning.GetBool() || !glConfig.isInitialized ) {
		return false;
	}
	if ( !gs.loaded ) {
		GS_LoadEntryPoints();
	}
	if ( !gs.supported ) {
		return false;
	}
	return GS_EnsureProgram();
}

/*
==================
R_GpuSkin_CreateMesh

Takes over the arrays built by idMD5Mesh::GetGpuSkinMesh(). Returns NULL (and frees them) when
the mesh can't be skinned on this GPU, so it stays on the CPU path.
==================
*/
gpuSkinMesh_t *R_GpuSkin_CreateMesh( int numOutputVerts, float *vertexData, int numWeights, idVec4 *weightData,
									 int numJoints, float *bindRotation, const void *bindKey ) {
	const int weightTexels = numWeights * GS_TEXELS_PER_WEIGHT;
	const int weightTexHeight = ( weightTexels + GS_TEX_WIDTH - 1 ) >> GS_TEX_WIDTH_SHIFT;

	if ( numOutputVerts <= 0 || numWeights <= 0 || weightTexHeight > glConfig.maxTextureSize
		|| numJoints * GS_TEXELS_PER_JOINT > ( glConfig.maxTextureSize << GS_TEX_WIDTH_SHIFT ) ) {
		Mem_Free( vertexData );
		Mem_Free( weightData );
		Mem_Free( bindRotation );
		return NULL;
	}

	gpuSkinMesh_t *mesh = (gpuSkinMesh_t *)Mem_ClearedAlloc( sizeof( gpuSkinMesh_t ) );
	mesh->numOutputVerts = numOutputVerts;
	mesh->numWeights = numWeights;
	mesh->numJoints = numJoints;
	mesh->bindKey = bindKey;
	mesh->vertexData = vertexData;
	mesh->weightData = weightData;
	mesh->weightTexHeight = weightTexHeight;
	mesh->bindRotation = bindRotation;

	if ( !GS_CreateMeshGL( mesh ) ) {
		GS_FreeMeshGL( mesh );
		Mem_Free( vertexData );
		Mem_Free( weightData );
		Mem_Free( bindRotation );
		Mem_Free( mesh );
		return NULL;
	}

	gsMeshes.Append( mesh );
	return mesh;
}

/*
==================
R_GpuSkin_FreeMesh
==================
*/
void R_GpuSkin_FreeMesh( gpuSkinMesh_t *mesh ) {
	if ( !mesh ) {
		return;
	}
	// a job of this frame that hasn't run yet must not touch the freed mesh
	for ( int i = 0; i < gs.jobs.Num(); i++ ) {
		if ( gs.jobs[i].mesh == mesh ) {
			gs.jobs[i].mesh = NULL;
		}
	}
	gsMeshes.Remove( mesh );
	if ( glConfig.isInitialized ) {
		GS_FreeMeshGL( mesh );
	}
	Mem_Free( mesh->vertexData );
	Mem_Free( mesh->weightData );
	Mem_Free( mesh->bindRotation );
	// Code Modification - Full GPU Skinning
	Mem_Free( mesh->boundJoints );
	Mem_Free( mesh->boundRadius );
	// End of Code Modification - Full GPU Skinning
	Mem_Free( mesh );
}

/*
==================
R_GpuSkin_AttachSurface

Called by the MD5 code for every surface it instantiates. A NULL mesh puts the surface back on
the CPU path (the srfTriangles_t may be reused from a frame where it was GPU skinned).
Returns true if the surface will be skinned on the GPU, in which case the caller skips
R_DeriveTangents().
==================
*/
bool R_GpuSkin_AttachSurface( srfTriangles_t *tri, gpuSkinMesh_t *mesh, const idJointMat *joints, int numJoints ) {
	if ( mesh == NULL || joints == NULL || numJoints != mesh->numJoints || tri->numVerts != mesh->numOutputVerts ) {
		if ( tri->gpuSkin ) {
			tri->gpuSkin->frameCount = -1;
			// Code Modification - Full GPU Skinning: the caller skinned tri->verts on the CPU.
			tri->gpuSkin->cpuPositionsPending = false;
			tri->gpuSkin->jointCopyValid = false;
			// End of Code Modification - Full GPU Skinning
		}
		return false;
	}
	if ( tri->gpuSkin == NULL ) {
		tri->gpuSkin = (gpuSkinSurface_t *)Mem_ClearedAlloc( sizeof( gpuSkinSurface_t ) );
	}
	// Code Modification - Full GPU Skinning: positions skinned by the caller until R_GpuSkin_DeferCpuPositions() says otherwise.
	tri->gpuSkin->cpuPositionsPending = false;
	tri->gpuSkin->jointCopyValid = false;
	// End of Code Modification - Full GPU Skinning
	tri->gpuSkin->mesh = mesh;
	tri->gpuSkin->joints = joints;
	tri->gpuSkin->numJoints = numJoints;
	tri->gpuSkin->frameCount = tr.frameCount;
	return true;
}

/*
==================
R_GpuSkin_FreeSurface

From R_ReallyFreeStaticTriSurf().
==================
*/
void R_GpuSkin_FreeSurface( srfTriangles_t *tri ) {
	if ( tri->gpuSkin ) {
		Mem_Free16( tri->gpuSkin->jointCopy );	// Code Modification - Full GPU Skinning
		Mem_Free( tri->gpuSkin );
		tri->gpuSkin = NULL;
	}
}

/*
==================
GS_AddJoints

Appends the joints of an entity to this frame's joint texture data, once per entity and model.
==================
*/
static int GS_AddJoints( const gpuSkinMesh_t *mesh, const idJointMat *joints, int numJoints ) {
	// the meshes of one entity are usually added right after each other
	for ( int i = gs.jointSets.Num() - 1; i >= 0 && i >= gs.jointSets.Num() - 16; i-- ) {
		const gpuSkinJointSet_t &set = gs.jointSets[i];
		if ( set.joints == joints && set.bindKey == mesh->bindKey && set.numJoints == numJoints ) {
			return set.base;
		}
	}

	const int base = gs.jointData.Num();
	if ( base + numJoints * GS_TEXELS_PER_JOINT > ( glConfig.maxTextureSize << GS_TEX_WIDTH_SHIFT ) ) {
		return -1;
	}

	gs.jointData.SetNum( base + numJoints * GS_TEXELS_PER_JOINT, false );
	idVec4 *out = &gs.jointData[base];
	for ( int j = 0; j < numJoints; j++, out += GS_TEXELS_PER_JOINT ) {
		const float *m = joints[j].ToFloatPtr();		// 3 rows of rotation | translation
		const float *b = &mesh->bindRotation[j * 9];	// 3 rows of the bind pose rotation
		out[0].Set( m[0], m[1], m[2], m[3] );
		out[1].Set( m[4], m[5], m[6], m[7] );
		out[2].Set( m[8], m[9], m[10], m[11] );
		// normal rotation = animated rotation * transpose( bind rotation )
		for ( int r = 0; r < 3; r++ ) {
			const float *mr = &m[r * 4];
			out[3 + r].Set( mr[0] * b[0] + mr[1] * b[1] + mr[2] * b[2],
							mr[0] * b[3] + mr[1] * b[4] + mr[2] * b[5],
							mr[0] * b[6] + mr[1] * b[7] + mr[2] * b[8],
							0.0f );
		}
	}

	gpuSkinJointSet_t &set = gs.jointSets.Alloc();
	set.joints = joints;
	set.bindKey = mesh->bindKey;
	set.numJoints = numJoints;
	set.base = base;
	return base;
}

/*
==================
R_GpuSkin_CreateAmbientCache

From R_CreateAmbientCache(). Returns false when the surface must take the original path:
derive tangents on the CPU and upload tri->verts.
==================
*/
bool R_GpuSkin_CreateAmbientCache( srfTriangles_t *tri ) {
	gpuSkinSurface_t *skin = tri->gpuSkin;

	// the joints pointer is only known to be valid during the frame the model was instantiated in;
	// a cache purged later (cached model of an entity that didn't change) is rebuilt on the CPU
	// Code Modification - Full GPU Skinning: ... unless the pose was copied (r_gpuSkinningFull), then
	// the GPU refills it from the copy and the positions can stay pending.
	if ( skin == NULL || skin->frameCount < 0 || !R_GpuSkin_Enabled() ) {
		return false;
	}
	const idJointMat *poseJoints = skin->joints;
	if ( skin->frameCount != tr.frameCount ) {
		if ( !skin->jointCopyValid ) {
			return false;
		}
		poseJoints = skin->jointCopy;
	}
	// End of Code Modification - Full GPU Skinning
	gpuSkinMesh_t *mesh = skin->mesh;
	if ( tri->numVerts != mesh->numOutputVerts || !GS_CreateMeshGL( mesh ) ) {
		return false;
	}

	if ( gs.jobFrame != tr.frameCount ) {
		// jobs of a frame whose back end never ran (r_skipBackEnd etc.) are dropped
		gs.jobFrame = tr.frameCount;
		gs.jobs.SetNum( 0, false );
		gs.jointData.SetNum( 0, false );
		gs.jointSets.SetNum( 0, false );
	}

	const int jointBase = GS_AddJoints( mesh, poseJoints, skin->numJoints ); // Code Modification - Full GPU Skinning: poseJoints
	if ( jointBase < 0 ) {
		return false;
	}

	// the vertex cache gives every static block a buffer object of its own; the transform
	// feedback pass of the back end fills it before anything draws from it
	const int bytes = tri->numVerts * sizeof( idDrawVert );
	vertexCache.Alloc( NULL, bytes, &tri->ambientCache );
	if ( !tri->ambientCache ) {
		return true;	// out of vertex memory, the caller skips the surface like the original
	}

	gpuSkinJob_t &job = gs.jobs.Alloc();
	job.mesh = mesh;
	job.vbo = tri->ambientCache->vbo;
	job.offset = tri->ambientCache->offset;
	job.size = bytes;
	job.numVerts = tri->numVerts;
	job.jointBase = jointBase;
	return true;
}

// Code Modification - Full GPU Skinning: deferred CPU positions (r_gpuSkinningFull)

/*
==================
R_GpuSkin_FullEnabled

True when MD5 positions may be left pending on the CPU (r_gpuSkinningFull 1 on top of a working
r_gpuSkinning 1).
==================
*/
bool R_GpuSkin_FullEnabled( void ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	return r_gpuSkinningFull.GetBool() && R_GpuSkin_Enabled();
}

/*
==================
R_GpuSkin_SetCpuSource

Called once per mesh by idMD5Mesh::GetGpuSkinMesh(). Records the CPU weights for on demand
skinning and finds, for every joint that has weights, the largest weight offset. A skinned vertex is
sum_k w_k * ( R_k * o_k + t_k ) with weights adding up to 1, a convex combination of points that lie
within |o_k| of their joint origin t_k, so the box around those spheres always holds the surface.
Exporters don't always make the weights add up to exactly 1; a vertex with weight sum S is S times
such a convex combination, so the box also grows by max |S - 1| times the farthest sphere point.
==================
*/
void R_GpuSkin_SetCpuSource( gpuSkinMesh_t *mesh, const idVec4 *scaledWeights, const int *weightIndex, int numWeights, int numSourceVerts ) {
	if ( mesh == NULL ) {
		return;
	}
	mesh->cpuWeights = scaledWeights;
	mesh->cpuWeightIndex = weightIndex;
	mesh->cpuNumWeights = numWeights;
	mesh->numSourceVerts = numSourceVerts;

	Mem_Free( mesh->boundJoints );
	Mem_Free( mesh->boundRadius );
	mesh->boundJoints = NULL;
	mesh->boundRadius = NULL;
	mesh->numBoundJoints = 0;

	idList<float> radius;
	radius.SetNum( mesh->numJoints );
	for ( int j = 0; j < mesh->numJoints; j++ ) {
		radius[j] = -1.0f;
	}
	mesh->weightSumError = 0.0f;
	float weightSum = 0.0f;
	for ( int i = 0; i < numWeights; i++ ) {
		weightSum += scaledWeights[i].w;
		if ( weightIndex[i * 2 + 1] != 0 ) {	// last weight of a vertex
			mesh->weightSumError = Max( mesh->weightSumError, idMath::Fabs( 1.0f - weightSum ) );
			weightSum = 0.0f;
		}
		const int joint = weightIndex[i * 2 + 0] / (int)sizeof( idJointMat );
		if ( joint < 0 || joint >= mesh->numJoints ) {
			continue;
		}
		const idVec4 &w = scaledWeights[i];
		// scaledWeights hold offset * weight; a zero weight contributes nothing
		const float len = ( w.w > 0.0f ) ? w.ToVec3().Length() / w.w : 0.0f;
		if ( len > radius[joint] ) {
			radius[joint] = len;
		}
	}
	for ( int j = 0; j < mesh->numJoints; j++ ) {
		if ( radius[j] >= 0.0f ) {
			mesh->numBoundJoints++;
		}
	}
	if ( mesh->numBoundJoints == 0 ) {
		return;
	}
	mesh->boundJoints = (int *)Mem_Alloc( mesh->numBoundJoints * sizeof( int ) );
	mesh->boundRadius = (float *)Mem_Alloc( mesh->numBoundJoints * sizeof( float ) );
	int n = 0;
	for ( int j = 0; j < mesh->numJoints; j++ ) {
		if ( radius[j] >= 0.0f ) {
			mesh->boundJoints[n] = j;
			// a little slack for the float rounding of the skinning sums
			mesh->boundRadius[n] = radius[j] * 1.001f + 0.01f;
			n++;
		}
	}
}

/*
==================
R_GpuSkin_MaterialAllowsDeferral

Materials whose front end processing reads CPU positions every frame (subview culling, GUI surface
axes, skybox / wobble sky texgen) gain nothing from pending positions, so they keep them up to date.
Deforms already keep the whole surface on the CPU path.
==================
*/
bool R_GpuSkin_MaterialAllowsDeferral( const idMaterial *shader ) {
	if ( shader == NULL || shader->Deform() != DFRM_NONE || shader->HasSubview() || shader->HasGui() ) {
		return false;
	}
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const texgen_t tg = shader->GetStage( i )->texture.texgen;
		if ( tg == TG_SKYBOX_CUBE || tg == TG_WOBBLESKY_CUBE ) {
			return false;
		}
	}
	return true;
}

/*
==================
R_GpuSkin_DeferCpuPositions

Called right after a successful R_GpuSkin_AttachSurface(), instead of skinning tri->verts. Copies
the pose, marks the positions pending and sets conservative bounds. Returns false (and changes
nothing) when the mesh lacks the data, in which case the caller skins on the CPU as before.
==================
*/
bool R_GpuSkin_DeferCpuPositions( srfTriangles_t *tri ) {
	gpuSkinSurface_t *skin = tri->gpuSkin;
	if ( skin == NULL || skin->frameCount != tr.frameCount || skin->mesh == NULL ) {
		return false;
	}
	const gpuSkinMesh_t *mesh = skin->mesh;
	if ( mesh->cpuWeights == NULL || mesh->numBoundJoints == 0 || tri->verts == NULL
		|| mesh->numSourceVerts + tri->numMirroredVerts != tri->numVerts ) {
		return false;
	}

	if ( skin->jointCopyAlloc < skin->numJoints ) {
		Mem_Free16( skin->jointCopy );
		skin->jointCopy = (idJointMat *)Mem_Alloc16( skin->numJoints * sizeof( idJointMat ) );
		skin->jointCopyAlloc = skin->numJoints;
	}
	SIMDProcessor->Memcpy( skin->jointCopy, skin->joints, skin->numJoints * sizeof( idJointMat ) );
	skin->jointCopyValid = true;
	skin->cpuPositionsPending = true;

	tri->bounds.Clear();
	float farthest = 0.0f;
	for ( int i = 0; i < mesh->numBoundJoints; i++ ) {
		const idVec3 origin = skin->jointCopy[ mesh->boundJoints[i] ].ToVec3();
		const float r = mesh->boundRadius[i];
		tri->bounds.AddPoint( origin - idVec3( r, r, r ) );
		tri->bounds.AddPoint( origin + idVec3( r, r, r ) );
		farthest = Max( farthest, origin.Length() + r );
	}
	if ( mesh->weightSumError > 0.0f ) {
		tri->bounds.ExpandSelf( mesh->weightSumError * farthest );
	}
	return true;
}

/*
==================
R_GpuSkin_CpuPositionsPending

True if tri->verts don't hold skinned positions yet. Callers that can use the GPU data instead (light
triangles, shadow volumes, draw merging) check this to avoid forcing a CPU skin.
==================
*/
bool R_GpuSkin_CpuPositionsPending( const srfTriangles_t *tri ) {
	return tri != NULL && tri->gpuSkin != NULL && tri->gpuSkin->cpuPositionsPending;
}

/*
==================
R_GpuSkin_EnsureCpuPositions

Skins tri->verts on the CPU if they are pending: exactly the original UpdateSurface() code, from the
copied pose. Cheap no-op for every other surface. Front end only: the job system never runs a CPU
consumer of an MD5 surface (skinning jobs only take surfaces whose positions are not deferred).
==================
*/
void R_GpuSkin_EnsureCpuPositions( const srfTriangles_t *constTri ) {
	if ( constTri == NULL || constTri->gpuSkin == NULL || !constTri->gpuSkin->cpuPositionsPending ) {
		return;
	}
	srfTriangles_t *tri = const_cast<srfTriangles_t *>( constTri );
	gpuSkinSurface_t *skin = tri->gpuSkin;
	const gpuSkinMesh_t *mesh = skin->mesh;
	skin->cpuPositionsPending = false;

	if ( !skin->jointCopyValid || mesh == NULL || mesh->cpuWeights == NULL ) {
		return;		// can't happen: deferral requires both
	}

	SIMDProcessor->TransformVerts( tri->verts, mesh->numSourceVerts, skin->jointCopy, mesh->cpuWeights, mesh->cpuWeightIndex, mesh->cpuNumWeights );

	// replicate the mirror seam vertexes
	const int base = tri->numVerts - tri->numMirroredVerts;
	for ( int i = 0; i < tri->numMirroredVerts; i++ ) {
		tri->verts[base + i] = tri->verts[tri->mirroredVerts[i]];
	}
}

// End of Code Modification - Full GPU Skinning

/*
=================================================================================

Back end

=================================================================================
*/

/*
==================
RB_GpuSkin_ExecuteJobs

Runs at the start of RB_ExecuteBackEndCommands(), before any view is drawn, so every queued
ambient cache block holds skinned vertexes when the first pass reads it.
==================
*/
void RB_GpuSkin_ExecuteJobs( void ) {
	if ( gs.jobs.Num() == 0 ) {
		return;
	}
	if ( !gs.programOk || gs.jobFrame != tr.frameCount ) {
		gs.jobs.SetNum( 0, false );
		return;
	}

	// upload this frame's joints, padded to whole rows
	const int jointRows = ( gs.jointData.Num() + GS_TEX_WIDTH - 1 ) >> GS_TEX_WIDTH_SHIFT;
	gs.jointData.SetNum( jointRows * GS_TEX_WIDTH, false );
	if ( !gs.jointTex || jointRows > gs.jointTexHeight ) {
		if ( gs.jointTex ) {
			qglDeleteTextures( 1, &gs.jointTex );
		}
		// grow in steps to avoid reallocating every frame while the scene fills up
		gs.jointTexHeight = Max( jointRows, Min( gs.jointTexHeight * 2, glConfig.maxTextureSize ) );
		gs.jointTexHeight = Max( gs.jointTexHeight, jointRows );
		qglActiveTextureARB( GL_TEXTURE0_ARB + 1 );
		gs.jointTex = GS_CreateFloatTexture( gs.jointTexHeight, NULL );
	}
	GS_BindTexture( 1, gs.jointTex );
	qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, GS_TEX_WIDTH, jointRows, GL_RGBA, GL_FLOAT, gs.jointData.Ptr() );

	gsgl.UseProgram( gs.program );
	gsgl.BindVertexArray( gs.vao );
	qglEnable( GS_GL_RASTERIZER_DISCARD );

	int numSurfaces = 0, numVerts = 0;
	const gpuSkinMesh_t *boundMesh = NULL;
	for ( int i = 0; i < gs.jobs.Num(); i++ ) {
		const gpuSkinJob_t &job = gs.jobs[i];
		if ( job.mesh == NULL ) {
			continue;
		}
		if ( job.mesh != boundMesh ) {
			boundMesh = job.mesh;
			GS_BindTexture( 0, boundMesh->weightTex );
			gsgl.BindBuffer( GS_GL_ARRAY_BUFFER, boundMesh->vbo );
			const GLsizei stride = GS_VERTEX_FLOATS * sizeof( float );
			gsgl.VertexAttribPointer( GS_ATTRIB_ST, 2, GL_FLOAT, GL_FALSE, stride, (const void *)( 0 * sizeof( float ) ) );
			gsgl.VertexAttribPointer( GS_ATTRIB_NORMAL, 3, GL_FLOAT, GL_FALSE, stride, (const void *)( 2 * sizeof( float ) ) );
			gsgl.VertexAttribPointer( GS_ATTRIB_TANGENT0, 3, GL_FLOAT, GL_FALSE, stride, (const void *)( 5 * sizeof( float ) ) );
			gsgl.VertexAttribPointer( GS_ATTRIB_TANGENT1, 3, GL_FLOAT, GL_FALSE, stride, (const void *)( 8 * sizeof( float ) ) );
			gsgl.VertexAttribPointer( GS_ATTRIB_WEIGHTS, 2, GL_FLOAT, GL_FALSE, stride, (const void *)( 11 * sizeof( float ) ) );
		}
		gsgl.Uniform1i( gs.jointBaseLocation, job.jointBase );
		gsgl.BindBufferRange( GS_GL_TRANSFORM_FEEDBACK_BUFFER, 0, job.vbo, (gsIntptr)job.offset, (gsSizeiptr)job.size );
		gsgl.BeginTransformFeedback( GL_POINTS );
		qglDrawArrays( GL_POINTS, 0, job.numVerts );
		gsgl.EndTransformFeedback();
		numSurfaces++;
		numVerts += job.numVerts;
	}

	gsgl.BindBufferBase( GS_GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0 );
	qglDisable( GS_GL_RASTERIZER_DISCARD );
	gsgl.BindVertexArray( 0 );
	gsgl.UseProgram( 0 );
	// vertexCache.Position() rebinds before every use, this only avoids leaving a stray binding
	gsgl.BindBuffer( GS_GL_ARRAY_BUFFER, 0 );
	GS_BindTexture( 1, 0 );
	GS_BindTexture( 0, 0 );

	if ( r_showGpuSkinning.GetBool() ) {
		common->Printf( "gpu skinning: %i surfaces, %i verts, %i joint sets, %i joint texels\n",
			numSurfaces, numVerts, gs.jointSets.Num(), jointRows * GS_TEX_WIDTH );
	}

	gs.jobs.SetNum( 0, false );
	gs.jointData.SetNum( 0, false );
	gs.jointSets.SetNum( 0, false );
}

/*
=================================================================================

GL lifetime

=================================================================================
*/

/*
==================
R_GpuSkin_InitGL

Entry points are looked up lazily by R_GpuSkin_Enabled(); this only forgets the old context.
==================
*/
void R_GpuSkin_InitGL( void ) {
	gs.loaded = false;
	gs.supported = false;
	gs.programTried = false;
	gs.programOk = false;
	gs.program = 0;
	gs.vao = 0;
	gs.jointTex = 0;
	gs.jointTexHeight = 0;
	gs.jobs.SetNum( 0, false );
	gs.jointData.SetNum( 0, false );
	gs.jointSets.SetNum( 0, false );
}

/*
==================
R_GpuSkin_ShutdownGL

Frees the GL objects while the context still exists. The CPU side of the meshes stays, their GL
objects are recreated on first use in the new context.
==================
*/
void R_GpuSkin_ShutdownGL( void ) {
	if ( gs.loaded && gs.supported ) {
		for ( int i = 0; i < gsMeshes.Num(); i++ ) {
			GS_FreeMeshGL( gsMeshes[i] );
		}
		if ( gs.program ) {
			gsgl.DeleteProgram( gs.program );
		}
		if ( gs.vao ) {
			gsgl.DeleteVertexArrays( 1, &gs.vao );
		}
		if ( gs.jointTex ) {
			qglDeleteTextures( 1, &gs.jointTex );
		}
	} else {
		for ( int i = 0; i < gsMeshes.Num(); i++ ) {
			gsMeshes[i]->vbo = 0;
			gsMeshes[i]->weightTex = 0;
		}
	}
	R_GpuSkin_InitGL();
	gs.jobs.Clear();
	gs.jointData.Clear();
	gs.jointSets.Clear();
}

// End of Code Modification - GPU Skinning
