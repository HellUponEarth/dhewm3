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

// Code Modification - Draw Call Merging: dynamic draw call merging of the depth prepass (whole file is new).
//
// Why this exists
// ---------------
// The original depth prepass (RB_STD_FillDepthBuffer) issues one glDrawElements per surface, and
// per alpha tested stage, with its own vertex buffer, matrix and texture. Maps are built from many
// small surfaces, so this pass is mostly driver and command overhead. idTech 7 ("GPU geometry
// merging", Rendering Doom Eternal, SIGGRAPH 2020) merges the triangles of all meshes that share a
// pipeline state into one index buffer and draws them with one call, fetching per instance data
// (material constants and texture indices) through a draw / instance id and a bindless pipeline.
//
// What this does
// --------------
// * Geometry pool: the positions and texture coordinates (20 bytes per vertex) of static vertex
//   cache blocks are copied once into one big vertex buffer, so different surfaces can be drawn by
//   one call. A block is only copied once it is drawn on a second frame; blocks that are rebuilt
//   every frame (animated / deformed models) are streamed into a per view buffer instead
//   (r_drawMergeDynamic). vertCache_t remembers where its copy is, freeing the block releases it.
// * The surfaces of a view are grouped by the state the original pass sets per surface: model
//   view matrix (space, incl. depth hacks), scissor rectangle, polygon offset, and solid versus
//   alpha tested. The depth prepass result doesn't depend on draw order (depth test LESS, color
//   black), so a group can be drawn in any order.
// * Solid groups: the indexes of all surfaces are rebased into one index buffer and drawn with ONE
//   glDrawElements through the fixed function pipeline, the very same transform as the original,
//   so later GL_EQUAL depth tested passes still match exactly.
// * Alpha tested groups (needs r_bindlessTextures 1): one glMultiDrawElements. A GLSL program uses
//   ftransform() (invariant with fixed function) and gl_DrawIDARB to fetch the texture matrix,
//   alpha reference, stage alpha and bindless texture slot of each draw from a storage buffer
//   (tr_bindless.cpp). With GL_ARB_shader_ballot the texture fetch is scalarized, so the sampler
//   handle is always uniform even when a GPU packs pixels of several draws into one wave.
//
// What stays on the original path
// -------------------------------
// Views with mirror clip planes, subview (mirror / remote camera) surfaces, alpha tested stages
// with texgen, cinematics or generated images, surfaces without CPU side vertexes or indexes, and
// groups smaller than r_drawMergeMinSurfs. Those go through RB_T_FillDepthBuffer() unchanged.
//
// Cost
// ----
// r_drawMerge 0 (the default) allocates nothing and costs one cvar check per depth prepass, plus
// clearing three ints when a vertex cache block is allocated.
// r_drawMerge 1: GPU memory r_drawMergePoolMegs (default 32) for the pool, plus per view streaming
// buffers. CPU: the indexes of merged surfaces are copied each view (the original path with
// r_useIndexBuffers 0 already sends them from client memory each draw), the vertexes of animated
// surfaces are copied again, and a static block costs one upload when it enters the pool. When
// the pool fills up it is reset (at most every r_drawMergePoolResetFrames frames) and refilled.

#include "sys/platform.h"
#include "framework/Common.h"

#include "renderer/tr_local.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_postprocess.h"

idCVar r_drawMerge( "r_drawMerge", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = merge the depth prepass draws of surfaces that share render state into one draw call each "
	"(dynamic draw call merging), 0 = original one draw per surface" );
idCVar r_drawMergeMinSurfs( "r_drawMergeMinSurfs", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"smallest group of surfaces that is merged, smaller groups use the original path", 1, 1024 );
idCVar r_drawMergeDynamic( "r_drawMergeDynamic", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = also merge surfaces whose vertexes change every frame (animated / deformed) by streaming them, "
	"0 = only geometry from the static pool" );
idCVar r_drawMergePerforated( "r_drawMergePerforated", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = also merge alpha tested surfaces with different textures (needs r_bindlessTextures 1 and OpenGL 4 "
	"with GL_ARB_shader_draw_parameters), 0 = alpha tested surfaces use the original path" );
idCVar r_drawMergePoolMegs( "r_drawMergePoolMegs", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"size of the merged static geometry pool in megabytes (20 bytes per vertex)", 4, 512 );
idCVar r_drawMergePoolResetFrames( "r_drawMergePoolResetFrames", "60", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"a full geometry pool is emptied and refilled at most once per this many frames", 1, 10000 );
idCVar r_showDrawMerge( "r_showDrawMerge", "0", CVAR_RENDERER | CVAR_BOOL,
	"print the draw call merging statistics of every depth prepass" );

// GL constants that old headers may not have
#define DM_GL_SHADER_STORAGE_BUFFER		0x90D2
#define DM_GL_STREAM_DRAW				0x88E0
#define DM_GL_STATIC_DRAW				0x88E4
#define DM_GL_VERTEX_SHADER				0x8B31
#define DM_GL_FRAGMENT_SHADER			0x8B30
#define DM_GL_COMPILE_STATUS			0x8B81
#define DM_GL_LINK_STATUS				0x8B82
#define DM_GL_SAMPLE_ALPHA_TO_COVERAGE	0x809E

// storage buffer binding points of the alpha tested program
#define DM_BINDING_DRAWS				6
#define DM_BINDING_TEXTURES				7

typedef GLuint	( APIENTRYP dmCreateShader_t )( GLenum type );
typedef void	( APIENTRYP dmDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP dmShaderSource_t )( GLuint shader, GLsizei count, const char **string, const GLint *length );
typedef void	( APIENTRYP dmCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP dmGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP dmGetShaderInfoLog_t )( GLuint shader, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef GLuint	( APIENTRYP dmCreateProgram_t )( void );
typedef void	( APIENTRYP dmDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP dmAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP dmLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP dmGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP dmGetProgramInfoLog_t )( GLuint program, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef void	( APIENTRYP dmUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP dmGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP dmUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP dmMultiDrawElements_t )( GLenum mode, const GLsizei *count, GLenum type, const void *const *indices, GLsizei drawcount );
typedef void	( APIENTRYP dmBindBuffer_t )( GLenum target, GLuint buffer );
typedef void	( APIENTRYP dmBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void	( APIENTRYP dmBufferData_t )( GLenum target, GLsizeiptrARB size, const void *data, GLenum usage );

static struct {
	dmCreateShader_t		CreateShader;
	dmDeleteShader_t		DeleteShader;
	dmShaderSource_t		ShaderSource;
	dmCompileShader_t		CompileShader;
	dmGetShaderiv_t			GetShaderiv;
	dmGetShaderInfoLog_t	GetShaderInfoLog;
	dmCreateProgram_t		CreateProgram;
	dmDeleteProgram_t		DeleteProgram;
	dmAttachShader_t		AttachShader;
	dmLinkProgram_t			LinkProgram;
	dmGetProgramiv_t		GetProgramiv;
	dmGetProgramInfoLog_t	GetProgramInfoLog;
	dmUseProgram_t			UseProgram;
	dmGetUniformLocation_t	GetUniformLocation;
	dmUniform1i_t			Uniform1i;
	dmMultiDrawElements_t	MultiDrawElements;
	dmBindBuffer_t			BindBuffer;
	dmBindBufferBase_t		BindBufferBase;
	dmBufferData_t			BufferData;
} dmgl;

// pool / stream vertex, the first 20 bytes of idDrawVert
typedef struct {
	float		xyz[3];
	float		st[2];
} dmVert_t;

// per draw data of the alpha tested program, std430 layout
typedef struct {
	float		texS[4];		// s = dot( texS.xyz, vec3( st, 1 ) ), texS.w = alpha reference
	float		texT[4];		// t = dot( texT.xyz, vec3( st, 1 ) ), texT.w = stage color alpha
	unsigned int misc[4];		// x = bindless texture slot
} dmDraw_t;

typedef enum {
	DM_SOURCE_POOL,
	DM_SOURCE_STREAM
} dmSource_t;

typedef struct {
	const drawSurf_t *	surf;
	int					source;			// dmSource_t
	int					firstVertex;	// in the source buffer
	bool				polygonOffsetOn;
	float				polygonOffset;	// units multiplier, like idMaterial::GetPolygonOffset()
	int					drawIndex;		// alpha tested stage: index in dmDraws, -1 = solid
	// Code Modification - GPU Culling: where the rebased indexes of this draw are, for its indirect command.
	int					firstIndex;		// in the per view index buffer
	// End of Code Modification - GPU Culling
} dmRecord_t;

typedef struct {
	int					firstRecord;	// in the sorted record list
	int					numRecords;
	int					firstIndex;		// in the per view index buffer
	int					numIndexes;
	int					firstSubDraw;	// alpha tested groups: in dmSubCounts / dmSubOffsets
	// Code Modification - GPU Culling: first indirect command of the group (one per record, record order).
	int					firstCommand;
	// End of Code Modification - GPU Culling
} dmGroup_t;

static struct {
	bool		loaded;
	bool		supported;			// VBOs and the buffer entry points
	bool		perforatedSupported;
	bool		scalarize;			// GL_ARB_shader_ballot
	bool		programTried;
	GLuint		program;			// alpha tested program, 0 = unavailable
	GLint		uDrawBase;

	GLuint		poolBuffer;
	int			poolVerts;			// capacity
	int			poolUsed;			// bump allocator
	bool		poolFull;
	int			poolResetFrame;
	idList<vertCache_t *> poolBlocks;	// blocks with a copy in the pool, see vertCache_t::drawMergeHolder

	GLuint		streamBuffer;
	GLuint		indexBuffer;
	GLuint		drawBuffer;

	bool		warnedFull;
} dm;

// per view working memory, reused between views
static idList<dmRecord_t>			dmRecords;
static idList<dmGroup_t>			dmGroups;
static idList<dmDraw_t>				dmDraws;
static idList<dmVert_t>				dmStreamVerts;
static idList<dmVert_t>				dmUploadVerts;
static idList<int>					dmIndexes;
static idList<GLsizei>				dmSubCounts;
static idList<const void *>			dmSubOffsets;
static idList<drawSurf_t *>			dmRemaining;
static idList<dmDraw_t>				dmPackedDraws;
static idHashIndex					dmStreamHash;
static idList<const srfTriangles_t *> dmStreamTris;
static idList<int>					dmStreamFirst;
// Code Modification - GPU Culling: the groups of the current view are drawn with culled indirect commands
// (r_gpuCulling 1), phase 2 still has to be drawn by RB_DrawMerge_DrawCulledPhase2().
static bool							dmCulled;
// End of Code Modification - GPU Culling

/*
=================================================================================

GL setup

=================================================================================
*/

static bool DM_HasExtension( const char *name ) {
	const char *ext = glConfig.extensions_string;
	if ( !ext ) {
		return false;
	}
	const int len = strlen( name );
	for ( const char *p = strstr( ext, name ); p; p = strstr( p + len, name ) ) {
		if ( ( p == ext || p[-1] == ' ' ) && ( p[len] == ' ' || p[len] == '\0' ) ) {
			return true;
		}
	}
	return false;
}

static void *DM_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define DM_LOAD( member, name, alt ) \
	dmgl.member = ( dm##member##_t )DM_GetProc( name, alt ); \
	if ( !dmgl.member ) { missing = name; }

static void DM_LoadEntryPoints( void ) {
	memset( &dmgl, 0, sizeof( dmgl ) );
	dm.loaded = true;
	dm.supported = false;
	dm.perforatedSupported = false;

	if ( !glConfig.ARBVertexBufferObjectAvailable ) {
		common->Printf( "Draw call merging unavailable: needs vertex buffer objects\n" );
		return;
	}
	dm.supported = true;

	// everything below is only needed by the alpha tested program
	const char *missing = NULL;
	DM_LOAD( CreateShader, "glCreateShader", NULL );
	DM_LOAD( DeleteShader, "glDeleteShader", NULL );
	DM_LOAD( ShaderSource, "glShaderSource", NULL );
	DM_LOAD( CompileShader, "glCompileShader", NULL );
	DM_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	DM_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	DM_LOAD( CreateProgram, "glCreateProgram", NULL );
	DM_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	DM_LOAD( AttachShader, "glAttachShader", NULL );
	DM_LOAD( LinkProgram, "glLinkProgram", NULL );
	DM_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	DM_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	DM_LOAD( UseProgram, "glUseProgram", NULL );
	DM_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	DM_LOAD( Uniform1i, "glUniform1i", NULL );
	DM_LOAD( MultiDrawElements, "glMultiDrawElements", "glMultiDrawElementsEXT" );
	DM_LOAD( BindBuffer, "glBindBuffer", "glBindBufferARB" );
	DM_LOAD( BindBufferBase, "glBindBufferBase", "glBindBufferBaseEXT" );
	DM_LOAD( BufferData, "glBufferData", "glBufferDataARB" );

	dm.scalarize = DM_HasExtension( "GL_ARB_shader_ballot" );
	const bool uniformHandlesNotNeeded = DM_HasExtension( "GL_NV_gpu_shader5" );

	dm.perforatedSupported = ( missing == NULL ) && glConfig.glVersion >= 4.0f
		&& DM_HasExtension( "GL_ARB_shader_draw_parameters" )
		&& ( glConfig.glVersion >= 4.3f || ( DM_HasExtension( "GL_ARB_shader_storage_buffer_object" )
			&& ( glConfig.glVersion >= 4.2f || DM_HasExtension( "GL_ARB_shading_language_420pack" ) ) ) )
		&& DM_HasExtension( "GL_ARB_bindless_texture" )
		&& ( dm.scalarize || uniformHandlesNotNeeded );

	if ( dm.perforatedSupported ) {
		common->Printf( "Draw call merging available (r_drawMerge), incl. alpha tested surfaces%s\n",
			dm.scalarize ? " (scalarized texture fetch)" : "" );
	} else {
		common->Printf( "Draw call merging available (r_drawMerge), alpha tested surfaces use the original path: "
			"needs OpenGL 4, GL_ARB_shader_draw_parameters, shader storage buffers, GL_ARB_bindless_texture and "
			"GL_ARB_shader_ballot or GL_NV_gpu_shader5\n" );
	}
}

// the #version and #extension lines are added by DM_CompileShader()
static const char *dmVertexShader =
	"struct dmDraw { vec4 texS; vec4 texT; uvec4 misc; };\n"
	"layout( std430, binding = 6 ) readonly buffer DrawMergeDraws { dmDraw u_draws[]; };\n"
	"uniform int u_drawBase;\n"
	"flat out int v_draw;\n"
	"out vec2 v_st;\n"
	"void main() {\n"
	// invariant with the fixed function transform of the other passes (GL_EQUAL depth test)
	"	gl_Position = ftransform();\n"
	"	int d = u_drawBase + gl_DrawIDARB;\n"
	"	vec3 st = vec3( gl_MultiTexCoord0.xy, 1.0 );\n"
	"	v_st = vec2( dot( u_draws[d].texS.xyz, st ), dot( u_draws[d].texT.xyz, st ) );\n"
	"	v_draw = d;\n"
	"}\n";

static const char *dmFragmentShader =
	"struct dmDraw { vec4 texS; vec4 texT; uvec4 misc; };\n"
	"layout( std430, binding = 6 ) readonly buffer DrawMergeDraws { dmDraw u_draws[]; };\n"
	"layout( std430, binding = 7 ) readonly buffer BindlessTextures { uvec2 u_handles[]; };\n"
	"flat in int v_draw;\n"
	"in vec2 v_st;\n"
	"float DM_Alpha( int d, vec2 dx, vec2 dy ) {\n"
	"	return textureGrad( sampler2D( u_handles[ u_draws[d].misc.x ] ), v_st, dx, dy ).a * u_draws[d].texT.w;\n"
	"}\n"
	"void main() {\n"
	// explicit gradients: the scalarization loop below is non-uniform control flow
	"	vec2 dx = dFdx( v_st );\n"
	"	vec2 dy = dFdy( v_st );\n"
	"	float alpha;\n"
	"#ifdef DM_SCALARIZE\n"
	// a wave may hold pixels of several merged draws: handle one draw at a time, so the sampler
	// handle is always dynamically uniform (scalarized iteration)
	"	for ( ;; ) {\n"
	"		int first = readFirstInvocationARB( v_draw );\n"
	"		if ( first == v_draw ) {\n"
	"			alpha = DM_Alpha( first, dx, dy );\n"
	"			break;\n"
	"		}\n"
	"	}\n"
	"#else\n"
	"	alpha = DM_Alpha( v_draw, dx, dy );\n"
	"#endif\n"
	// same test as the fixed function GL_GREATER alpha test of the original pass
	"	if ( !( alpha > u_draws[v_draw].texS.w ) ) {\n"
	"		discard;\n"
	"	}\n"
	// color black, alpha like texture alpha * stage alpha of the original (alpha to coverage)
	"	gl_FragColor = vec4( 0.0, 0.0, 0.0, alpha );\n"
	"}\n";

static GLuint DM_CompileShader( GLenum type, const char *body, const char *name ) {
	// GLSL 4.30 has storage buffers and binding layouts in core, 4.00 needs them as extensions
	const bool glsl430 = glConfig.glVersion >= 4.3f;
	idStr source = glsl430 ? "#version 430 compatibility\n" : "#version 400 compatibility\n";
	if ( !glsl430 ) {
		source += "#extension GL_ARB_shader_storage_buffer_object : require\n";
		source += "#extension GL_ARB_shading_language_420pack : require\n";
	}
	source += "#extension GL_ARB_shader_draw_parameters : require\n";
	source += "#extension GL_ARB_bindless_texture : require\n";
	if ( dm.scalarize ) {
		source += "#extension GL_ARB_shader_ballot : require\n";
		source += "#define DM_SCALARIZE\n";
	}
	source += body;
	const char *text = source.c_str();

	GLuint shader = dmgl.CreateShader( type );
	dmgl.ShaderSource( shader, 1, &text, NULL );
	dmgl.CompileShader( shader );
	GLint ok = 0;
	dmgl.GetShaderiv( shader, DM_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		dmgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_drawMerge: %s failed to compile:\n%s", name, log );
		dmgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static bool DM_CreateProgram( void ) {
	if ( dm.programTried ) {
		return dm.program != 0;
	}
	dm.programTried = true;

	GLuint vs = DM_CompileShader( DM_GL_VERTEX_SHADER, dmVertexShader, "merged alpha test vertex shader" );
	GLuint fs = DM_CompileShader( DM_GL_FRAGMENT_SHADER, dmFragmentShader, "merged alpha test fragment shader" );
	if ( !vs || !fs ) {
		if ( vs ) {
			dmgl.DeleteShader( vs );
		}
		if ( fs ) {
			dmgl.DeleteShader( fs );
		}
		common->Warning( "r_drawMerge: alpha tested surfaces use the original path" );
		return false;
	}
	GLuint prog = dmgl.CreateProgram();
	dmgl.AttachShader( prog, vs );
	dmgl.AttachShader( prog, fs );
	dmgl.LinkProgram( prog );
	dmgl.DeleteShader( vs );
	dmgl.DeleteShader( fs );
	GLint ok = 0;
	dmgl.GetProgramiv( prog, DM_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		dmgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_drawMerge: merged alpha test program failed to link:\n%s", log );
		dmgl.DeleteProgram( prog );
		common->Warning( "r_drawMerge: alpha tested surfaces use the original path" );
		return false;
	}
	dm.program = prog;
	dm.uDrawBase = dmgl.GetUniformLocation( prog, "u_drawBase" );
	return true;
}

/*
=================================================================================

Geometry pool

=================================================================================
*/

// forgets every pool copy; blocks notice because their holder index no longer points at them
static void DM_ResetPool( void ) {
	dm.poolBlocks.SetNum( 0, false );
	dm.poolUsed = 0;
	dm.poolFull = false;
	dm.poolResetFrame = backEnd.frameCount;
}

static void DM_DestroyBuffers( void ) {
	GLuint buffers[4] = { dm.poolBuffer, dm.streamBuffer, dm.indexBuffer, dm.drawBuffer };
	for ( int i = 0; i < 4; i++ ) {
		if ( buffers[i] ) {
			qglDeleteBuffersARB( 1, &buffers[i] );
		}
	}
	dm.poolBuffer = dm.streamBuffer = dm.indexBuffer = dm.drawBuffer = 0;
	dm.poolVerts = 0;
	DM_ResetPool();
	dm.poolBlocks.Clear();
}

static bool DM_CreateBuffers( void ) {
	if ( r_drawMergePoolMegs.IsModified() ) {
		r_drawMergePoolMegs.ClearModified();
		DM_DestroyBuffers();
	}
	if ( dm.poolBuffer ) {
		return true;
	}
	dm.poolVerts = ( r_drawMergePoolMegs.GetInteger() * 1024 * 1024 ) / sizeof( dmVert_t );
	qglGenBuffersARB( 1, &dm.poolBuffer );
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, dm.poolBuffer );
	qglBufferDataARB( GL_ARRAY_BUFFER_ARB, (GLsizeiptrARB)dm.poolVerts * sizeof( dmVert_t ), NULL, GL_STATIC_DRAW_ARB );
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
	qglGenBuffersARB( 1, &dm.streamBuffer );
	qglGenBuffersARB( 1, &dm.indexBuffer );
	qglGenBuffersARB( 1, &dm.drawBuffer );
	DM_ResetPool();
	return true;
}

static bool DM_BlockInPool( const vertCache_t *block ) {
	const int holder = block->drawMergeHolder;
	return holder >= 0 && holder < dm.poolBlocks.Num() && dm.poolBlocks[holder] == block;
}

static void DM_CompactVerts( const idDrawVert *verts, int numVerts, dmVert_t *out ) {
	for ( int i = 0; i < numVerts; i++ ) {
		out[i].xyz[0] = verts[i].xyz[0];
		out[i].xyz[1] = verts[i].xyz[1];
		out[i].xyz[2] = verts[i].xyz[2];
		out[i].st[0] = verts[i].st[0];
		out[i].st[1] = verts[i].st[1];
	}
}

// copies the vertexes of a static block into the pool, false when it is full
static bool DM_PoolUpload( vertCache_t *block, const srfTriangles_t *tri ) {
	if ( dm.poolUsed + tri->numVerts > dm.poolVerts ) {
		dm.poolFull = true;
		return false;
	}
	dmUploadVerts.SetNum( tri->numVerts, false );
	DM_CompactVerts( tri->verts, tri->numVerts, dmUploadVerts.Ptr() );
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, dm.poolBuffer );
	qglBufferSubDataARB( GL_ARRAY_BUFFER_ARB, (GLintptrARB)dm.poolUsed * sizeof( dmVert_t ),
		(GLsizeiptrARB)tri->numVerts * sizeof( dmVert_t ), dmUploadVerts.Ptr() );

	block->drawMergeVertex = dm.poolUsed;
	block->drawMergeHolder = dm.poolBlocks.Append( block );
	dm.poolUsed += tri->numVerts;
	return true;
}

// appends the vertexes to the per view stream once per surface geometry
static int DM_StreamVerts( const srfTriangles_t *tri ) {
	const int ptrBits = (int)( (intptr_t)tri >> 4 );
	const int key = dmStreamHash.GenerateKey( ptrBits, ptrBits >> 12 );
	for ( int i = dmStreamHash.First( key ); i != -1; i = dmStreamHash.Next( i ) ) {
		if ( dmStreamTris[i] == tri ) {
			return dmStreamFirst[i];
		}
	}
	const int first = dmStreamVerts.Num();
	dmStreamVerts.SetNum( first + tri->numVerts, false );
	DM_CompactVerts( tri->verts, tri->numVerts, dmStreamVerts.Ptr() + first );
	const int index = dmStreamTris.Append( tri );
	dmStreamFirst.Append( first );
	dmStreamHash.Add( key, index );
	return first;
}

// finds where the vertexes of the surface can be drawn from, false = original path
static bool DM_ResolveGeometry( const srfTriangles_t *tri, int *source, int *firstVertex ) {
	vertCache_t *block = tri->ambientCache;

	if ( block->tag == TAG_USED ) {
		if ( DM_BlockInPool( block ) ) {
			*source = DM_SOURCE_POOL;
			*firstVertex = block->drawMergeVertex;
			return true;
		}
		// a static block that survived from an earlier frame is static geometry: keep a copy
		if ( block->drawMergeSeenFrame >= 0 && block->drawMergeSeenFrame != backEnd.frameCount ) {
			if ( DM_PoolUpload( block, tri ) ) {
				*source = DM_SOURCE_POOL;
				*firstVertex = block->drawMergeVertex;
				return true;
			}
		} else if ( block->drawMergeSeenFrame < 0 ) {
			block->drawMergeSeenFrame = backEnd.frameCount;
		}
	}

	// first sighting, per frame data (animated / deformed) or a full pool
	if ( !r_drawMergeDynamic.GetBool() ) {
		return false;
	}
	*source = DM_SOURCE_STREAM;
	*firstVertex = DM_StreamVerts( tri );
	return true;
}

/*
=================================================================================

Classification

=================================================================================
*/

typedef enum {
	DM_SKIP,			// the original pass wouldn't draw anything either
	DM_ORIGINAL,		// draw it with RB_T_FillDepthBuffer
	DM_MERGED			// records were added
} dmClass_t;

static bool DM_StageCanMerge( const shaderStage_t *pStage ) {
	const textureStage_t *tex = &pStage->texture;
	if ( tex->texgen != TG_EXPLICIT || tex->cinematic || tex->dynamic ) {
		return false;
	}
	if ( !tex->image || tex->image->type != TT_2D || tex->image->generatorFunction != NULL ) {
		return false;
	}
	return true;
}

static void DM_AddRecord( const drawSurf_t *surf, int source, int firstVertex, bool polygonOffsetOn, float polygonOffset, int drawIndex ) {
	dmRecord_t &r = dmRecords.Alloc();
	r.surf = surf;
	r.source = source;
	r.firstVertex = firstVertex;
	r.polygonOffsetOn = polygonOffsetOn;
	r.polygonOffset = polygonOffsetOn ? polygonOffset : 0.0f;
	r.drawIndex = drawIndex;
	// Code Modification - GPU Culling: set when the record is grouped.
	r.firstIndex = 0;
	// End of Code Modification - GPU Culling
}

// mirrors the decisions of RB_T_FillDepthBuffer()
static dmClass_t DM_ClassifySurface( const drawSurf_t *surf, bool perforatedOk ) {
	const srfTriangles_t *tri = surf->geo;
	const idMaterial *shader = surf->material;
	const float *regs = surf->shaderRegisters;

	if ( !shader->IsDrawn() || !tri->numIndexes || shader->Coverage() == MC_TRANSLUCENT ) {
		return DM_SKIP;
	}
	// Code Modification - Mesh Decals: mesh decals stay out of the depth buffer (r_meshDecals 1); hand them
	// back to RB_T_FillDepthBuffer(), which skips them, so the merged path can never write their depth.
	if ( RB_MeshDecals_SkipSurface( surf ) ) {
		return DM_ORIGINAL;
	}
	// End of Code Modification - Mesh Decals
	if ( !tri->ambientCache ) {
		return DM_ORIGINAL;		// keeps the original warning
	}
	// Code Modification - Full GPU Skinning: the merge copies CPU positions; a surface whose positions only
	// exist in its GPU skinned vertex cache block is drawn by the original depth pass from that block.
	if ( R_GpuSkin_CpuPositionsPending( tri ) ) {
		return DM_ORIGINAL;
	}
	// End of Code Modification - Full GPU Skinning

	int stage;
	for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
		if ( regs[ shader->GetStage( stage )->conditionRegister ] != 0 ) {
			break;
		}
	}
	if ( stage == shader->GetNumStages() ) {
		return DM_SKIP;
	}

	// subviews blend into the color buffer
	if ( shader->GetSort() == SS_SUBVIEW ) {
		return DM_ORIGINAL;
	}
	if ( !tri->verts || !tri->indexes || tri->numVerts <= 0 ) {
		return DM_ORIGINAL;
	}

	const bool materialOffsetOn = shader->TestMaterialFlag( MF_POLYGONOFFSET );
	const float materialOffset = shader->GetPolygonOffset();
	bool drawSolid = ( shader->Coverage() == MC_OPAQUE );

	if ( shader->Coverage() == MC_PERFORATED ) {
		// first pass: are all the active alpha tested stages mergeable?
		bool anyActive = false;
		for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
			const shaderStage_t *pStage = shader->GetStage( stage );
			if ( !pStage->hasAlphaTest || regs[ pStage->conditionRegister ] == 0 ) {
				continue;
			}
			anyActive = true;
			if ( regs[ pStage->color.registers[3] ] <= 0 ) {
				continue;	// not drawn by the original either
			}
			if ( !perforatedOk || !DM_StageCanMerge( pStage ) ) {
				return DM_ORIGINAL;
			}
		}
		if ( !anyActive ) {
			drawSolid = true;
		} else {
			// second pass: make the textures resident and add one record per stage
			int source = 0, firstVertex = 0;
			bool geometryResolved = false;
			const int firstRecord = dmRecords.Num();
			const int firstDraw = dmDraws.Num();

			for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
				const shaderStage_t *pStage = shader->GetStage( stage );
				if ( !pStage->hasAlphaTest || regs[ pStage->conditionRegister ] == 0 ) {
					continue;
				}
				const float alpha = regs[ pStage->color.registers[3] ];
				if ( alpha <= 0 ) {
					continue;
				}

				// Bind() loads the image on demand and starts background loads, like the original pass
				idImage *image = pStage->texture.image;
				image->Bind();
				if ( image->texnum == idImage::TEXTURE_NOT_LOADED ) {
					image = image->partialImage;	// the original draws the partial image meanwhile
				}
				const int slot = RB_Bindless_TextureSlot( image );
				if ( slot < 0 ) {
					dmRecords.SetNum( firstRecord, false );
					dmDraws.SetNum( firstDraw, false );
					return DM_ORIGINAL;
				}

				if ( !geometryResolved ) {
					if ( !DM_ResolveGeometry( tri, &source, &firstVertex ) ) {
						return DM_ORIGINAL;
					}
					geometryResolved = true;
				}

				float matrix[16];
				if ( pStage->texture.hasMatrix ) {
					RB_GetShaderTextureMatrix( regs, &pStage->texture, matrix );
				} else {
					memset( matrix, 0, sizeof( matrix ) );
					matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
				}

				dmDraw_t &d = dmDraws.Alloc();
				d.texS[0] = matrix[0];
				d.texS[1] = matrix[4];
				d.texS[2] = matrix[12];
				d.texS[3] = regs[ pStage->alphaTestRegister ];
				d.texT[0] = matrix[1];
				d.texT[1] = matrix[5];
				d.texT[2] = matrix[13];
				d.texT[3] = alpha;
				d.misc[0] = slot;
				d.misc[1] = d.misc[2] = d.misc[3] = 0;

				// a private stage offset replaces the material's for that stage (RB_PrepareStageTexturing)
				if ( pStage->privatePolygonOffset ) {
					DM_AddRecord( surf, source, firstVertex, true, pStage->privatePolygonOffset, dmDraws.Num() - 1 );
				} else {
					DM_AddRecord( surf, source, firstVertex, materialOffsetOn, materialOffset, dmDraws.Num() - 1 );
				}
			}
			return ( dmRecords.Num() > firstRecord ) ? DM_MERGED : DM_SKIP;
		}
	}

	if ( !drawSolid ) {
		return DM_SKIP;
	}

	int source, firstVertex;
	if ( !DM_ResolveGeometry( tri, &source, &firstVertex ) ) {
		return DM_ORIGINAL;
	}
	DM_AddRecord( surf, source, firstVertex, materialOffsetOn, materialOffset, -1 );
	return DM_MERGED;
}

/*
=================================================================================

Grouping

=================================================================================
*/

static bool dmSortScissor;

static int DM_CompareRecords( const void *a, const void *b ) {
	const dmRecord_t *ra = (const dmRecord_t *)a;
	const dmRecord_t *rb = (const dmRecord_t *)b;

	if ( ra->surf->space != rb->surf->space ) {
		return ( ra->surf->space < rb->surf->space ) ? -1 : 1;
	}
	if ( ra->source != rb->source ) {
		return ra->source - rb->source;
	}
	const int pa = ( ra->drawIndex >= 0 ), pb = ( rb->drawIndex >= 0 );
	if ( pa != pb ) {
		return pa - pb;
	}
	if ( ra->polygonOffsetOn != rb->polygonOffsetOn ) {
		return (int)ra->polygonOffsetOn - (int)rb->polygonOffsetOn;
	}
	if ( ra->polygonOffset != rb->polygonOffset ) {
		return ( ra->polygonOffset < rb->polygonOffset ) ? -1 : 1;
	}
	if ( dmSortScissor ) {
		const idScreenRect &sa = ra->surf->scissorRect;
		const idScreenRect &sb = rb->surf->scissorRect;
		if ( sa.x1 != sb.x1 ) return sa.x1 - sb.x1;
		if ( sa.y1 != sb.y1 ) return sa.y1 - sb.y1;
		if ( sa.x2 != sb.x2 ) return sa.x2 - sb.x2;
		if ( sa.y2 != sb.y2 ) return sa.y2 - sb.y2;
	}
	// keep the stages of a surface together, and the order stable
	if ( ra->surf != rb->surf ) {
		return ( ra->surf < rb->surf ) ? -1 : 1;
	}
	return ra->drawIndex - rb->drawIndex;
}

static bool DM_SameGroup( const dmRecord_t &a, const dmRecord_t &b ) {
	return a.surf->space == b.surf->space && a.source == b.source
		&& ( a.drawIndex >= 0 ) == ( b.drawIndex >= 0 )
		&& a.polygonOffsetOn == b.polygonOffsetOn && a.polygonOffset == b.polygonOffset
		&& ( !dmSortScissor || a.surf->scissorRect.Equals( b.surf->scissorRect ) );
}

static void DM_AddRemaining( const drawSurf_t *surf ) {
	// stages of one surface are adjacent after sorting, add the surface once
	const int num = dmRemaining.Num();
	if ( num > 0 && dmRemaining[num - 1] == surf ) {
		return;
	}
	dmRemaining.Append( const_cast<drawSurf_t *>( surf ) );
}

/*
=================================================================================

Drawing

=================================================================================
*/

// Code Modification - GPU Culling: cullPhase 0 = original merged draw, 1 / 2 = the indirect commands of
// that culling phase (one per record, so a culled surface becomes a command with zero instances).
static void DM_DrawGroup( const dmGroup_t &group, int cullPhase ) {
// End of Code Modification - GPU Culling
	const dmRecord_t &first = dmRecords[group.firstRecord];
	const drawSurf_t *surf = first.surf;
	const viewEntity_t *space = surf->space;
	const bool perforated = ( first.drawIndex >= 0 );

	// the state RB_RenderDrawSurfListWithFunction() and RB_T_FillDepthBuffer() set per surface
	qglLoadMatrixf( space->modelViewMatrix );
	backEnd.currentSpace = space;
	if ( space->weaponDepthHack ) {
		RB_EnterWeaponDepthHack();
	}
	if ( space->modelDepthHack != 0.0f ) {
		RB_EnterModelDepthHack( space->modelDepthHack );
	}
	if ( r_useScissor.GetBool() && !backEnd.currentScissor.Equals( surf->scissorRect ) ) {
		backEnd.currentScissor = surf->scissorRect;
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}
	if ( first.polygonOffsetOn ) {
		qglEnable( GL_POLYGON_OFFSET_FILL );
		qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * first.polygonOffset );
	}

	// vertex source
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, first.source == DM_SOURCE_POOL ? dm.poolBuffer : dm.streamBuffer );
	qglVertexPointer( 3, GL_FLOAT, sizeof( dmVert_t ), (void *)0 );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( dmVert_t ), (void *)( 3 * sizeof( float ) ) );

	if ( !perforated ) {
		qglColor4f( 0, 0, 0, 1 );
		globalImages->whiteImage->Bind();
		// Code Modification - GPU Culling: one command per surface instead of the whole group range.
		if ( cullPhase ) {
			RB_GpuCull_MultiDrawPrepass( cullPhase, group.firstCommand, group.numRecords );
		} else {
			qglDrawElements( GL_TRIANGLES, group.numIndexes, GL_UNSIGNED_INT,
				(void *)( (intptr_t)group.firstIndex * sizeof( int ) ) );
		}
		// End of Code Modification - GPU Culling
	} else {
		const bool alphaToCoverage = r_alphaToCoverage.GetBool() && RB_PostProcess_CurrentTargetIsMultisampled();
		if ( alphaToCoverage ) {
			qglEnable( DM_GL_SAMPLE_ALPHA_TO_COVERAGE );
		}
		dmgl.UseProgram( dm.program );
		dmgl.Uniform1i( dm.uDrawBase, dmRecords[group.firstRecord].drawIndex );
		// Code Modification - GPU Culling: gl_DrawIDARB counts commands with zero instances too, so the
		// per draw data still matches the record order.
		if ( cullPhase ) {
			RB_GpuCull_MultiDrawPrepass( cullPhase, group.firstCommand, group.numRecords );
		} else {
			dmgl.MultiDrawElements( GL_TRIANGLES, dmSubCounts.Ptr() + group.firstSubDraw, GL_UNSIGNED_INT,
				dmSubOffsets.Ptr() + group.firstSubDraw, group.numRecords );
		}
		// End of Code Modification - GPU Culling
		dmgl.UseProgram( 0 );
		if ( alphaToCoverage ) {
			qglDisable( DM_GL_SAMPLE_ALPHA_TO_COVERAGE );
		}
	}

	if ( first.polygonOffsetOn ) {
		qglDisable( GL_POLYGON_OFFSET_FILL );
	}
	if ( space->weaponDepthHack || space->modelDepthHack != 0.0f ) {
		RB_LeaveDepthHack();
	}

	backEnd.pc.c_drawElements++;
	backEnd.pc.c_drawIndexes += group.numIndexes;
}

/*
=================================================================================

Public interface (see tr_local.h)

=================================================================================
*/

/*
==================
R_DrawMerge_InitGL
==================
*/
void R_DrawMerge_InitGL( void ) {
	dm.loaded = false;
	dm.supported = false;
	dm.perforatedSupported = false;
	dm.programTried = false;
	dm.program = 0;
	dm.poolBuffer = dm.streamBuffer = dm.indexBuffer = dm.drawBuffer = 0;
	dm.poolVerts = 0;
	dm.warnedFull = false;
	DM_ResetPool();
}

/*
==================
R_DrawMerge_ShutdownGL
==================
*/
void R_DrawMerge_ShutdownGL( void ) {
	if ( dm.loaded && dm.supported ) {
		DM_DestroyBuffers();
		if ( dm.program ) {
			dmgl.DeleteProgram( dm.program );
		}
	}
	dm.program = 0;
	dm.programTried = false;
	dm.loaded = false;
}

/*
==================
RB_DrawMerge_ReleaseCacheBlock

Called by idVertexCache when a block is freed. Its pool space is reclaimed by the next reset.
==================
*/
void RB_DrawMerge_ReleaseCacheBlock( vertCache_t *block ) {
	if ( DM_BlockInPool( block ) ) {
		const int holder = block->drawMergeHolder;
		const int last = dm.poolBlocks.Num() - 1;
		if ( holder != last ) {
			dm.poolBlocks[holder] = dm.poolBlocks[last];
			dm.poolBlocks[holder]->drawMergeHolder = holder;
		}
		dm.poolBlocks.SetNum( last, false );
	}
	block->drawMergeVertex = -1;
	block->drawMergeHolder = -1;
}

/*
==================
RB_DrawMerge_FillDepthBuffer

Called by RB_STD_FillDepthBuffer() after it set up the depth pass state. Draws the mergeable
surfaces and returns the ones that still have to go through RB_T_FillDepthBuffer().
Returns false (and draws nothing) when merging can't be used for this view.
==================
*/
bool RB_DrawMerge_FillDepthBuffer( drawSurf_t **drawSurfs, int numDrawSurfs, drawSurf_t ***remainingSurfs, int *numRemainingSurfs ) {
	if ( !r_drawMerge.GetBool() ) {
		return false;
	}
	if ( !dm.loaded ) {
		DM_LoadEntryPoints();
	}
	if ( !dm.supported ) {
		return false;
	}
	// the mirror clip plane needs the per space texgen of the original pass,
	// and r_singleTriangle is a debugging view of single draws
	if ( backEnd.viewDef->numClipPlanes || r_singleTriangle.GetBool() ) {
		return false;
	}
	if ( !DM_CreateBuffers() ) {
		return false;
	}

	// a full pool is emptied and refilled, but not every frame
	if ( dm.poolFull ) {
		if ( backEnd.frameCount - dm.poolResetFrame >= r_drawMergePoolResetFrames.GetInteger()
			|| backEnd.frameCount < dm.poolResetFrame ) {
			DM_ResetPool();
		} else if ( !dm.warnedFull ) {
			dm.warnedFull = true;
			common->Printf( "r_drawMerge: the geometry pool is too small for this map, consider raising r_drawMergePoolMegs\n" );
		}
	}

	const bool perforatedOk = r_drawMergePerforated.GetBool() && dm.perforatedSupported
		&& RB_Bindless_Active() && DM_CreateProgram();

	dmRecords.SetNum( 0, false );
	dmGroups.SetNum( 0, false );
	dmDraws.SetNum( 0, false );
	dmStreamVerts.SetNum( 0, false );
	dmIndexes.SetNum( 0, false );
	dmSubCounts.SetNum( 0, false );
	dmSubOffsets.SetNum( 0, false );
	dmRemaining.SetNum( 0, false );
	dmStreamTris.SetNum( 0, false );
	dmStreamFirst.SetNum( 0, false );
	dmStreamHash.Clear();

	// classify
	GL_SelectTexture( 0 );
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		if ( DM_ClassifySurface( drawSurfs[i], perforatedOk ) == DM_ORIGINAL ) {
			dmRemaining.Append( drawSurfs[i] );
		}
	}
	const int numOriginal = dmRemaining.Num();

	// group
	dmSortScissor = r_useScissor.GetBool();
	if ( dmRecords.Num() > 1 ) {
		qsort( dmRecords.Ptr(), dmRecords.Num(), sizeof( dmRecord_t ), DM_CompareRecords );
	}
	const int minSurfs = r_drawMergeMinSurfs.GetInteger();
	for ( int start = 0; start < dmRecords.Num(); ) {
		int end = start + 1;
		while ( end < dmRecords.Num() && DM_SameGroup( dmRecords[start], dmRecords[end] ) ) {
			end++;
		}
		const int count = end - start;
		if ( count < minSurfs ) {
			for ( int j = start; j < end; j++ ) {
				DM_AddRemaining( dmRecords[j].surf );
			}
			start = end;
			continue;
		}

		dmGroup_t &group = dmGroups.Alloc();
		group.firstRecord = start;
		group.numRecords = count;
		group.firstIndex = dmIndexes.Num();
		group.firstSubDraw = dmSubCounts.Num();
		// Code Modification - GPU Culling: assigned below when the view is culled.
		group.firstCommand = 0;
		// End of Code Modification - GPU Culling

		const bool perforated = ( dmRecords[start].drawIndex >= 0 );
		for ( int j = start; j < end; j++ ) {
			// Code Modification - GPU Culling: the record remembers its index range (was const).
			dmRecord_t &r = dmRecords[j];
			const srfTriangles_t *tri = r.surf->geo;
			const int base = dmIndexes.Num();
			r.firstIndex = base;
			// End of Code Modification - GPU Culling
			if ( perforated ) {
				// the draw id of glMultiDrawElements must match the order of the draw data,
				// which is the record order because the program adds it to the first record's index
				dmSubCounts.Append( tri->numIndexes );
				dmSubOffsets.Append( (const void *)( (intptr_t)base * sizeof( int ) ) );
			}
			dmIndexes.SetNum( base + tri->numIndexes, false );
			int *out = dmIndexes.Ptr() + base;
			const glIndex_t *in = tri->indexes;
			const int offset = r.firstVertex;
			for ( int k = 0; k < tri->numIndexes; k++ ) {
				out[k] = in[k] + offset;
			}
			backEnd.pc.c_drawVertexes += tri->numVerts;
		}
		group.numIndexes = dmIndexes.Num() - group.firstIndex;
		start = end;
	}

	// the per draw data has to be in record order inside each alpha tested group, because the
	// shader finds it at u_drawBase + gl_DrawIDARB: re-pack it
	if ( dmDraws.Num() ) {
		idList<dmDraw_t> &packed = dmPackedDraws;
		packed.SetNum( 0, false );
		if ( packed.NumAllocated() < dmDraws.Num() ) {
			packed.Resize( dmDraws.Num() );
		}
		for ( int g = 0; g < dmGroups.Num(); g++ ) {
			const dmGroup_t &group = dmGroups[g];
			if ( dmRecords[group.firstRecord].drawIndex < 0 ) {
				continue;
			}
			for ( int j = 0; j < group.numRecords; j++ ) {
				dmRecord_t &r = dmRecords[group.firstRecord + j];
				const int newIndex = packed.Append( dmDraws[r.drawIndex] );
				r.drawIndex = newIndex;	// the first record of the group now holds the group base
			}
		}
		dmDraws.Swap( packed );
	}

	// Code Modification - GPU Culling: register every merged surface draw (group and record order, so the
	// commands of a group are contiguous) and cull them against the frustum and last frame's Hi-Z.
	dmCulled = false;
	if ( dmGroups.Num() && RB_GpuCull_BeginPrepass() ) {
		dmCulled = true;
		for ( int g = 0; g < dmGroups.Num(); g++ ) {
			dmGroup_t &group = dmGroups[g];
			for ( int j = 0; j < group.numRecords; j++ ) {
				const dmRecord_t &r = dmRecords[group.firstRecord + j];
				const int command = RB_GpuCull_AddPrepassObject( r.surf, r.firstIndex, r.surf->geo->numIndexes );
				if ( j == 0 ) {
					group.firstCommand = command;
				}
			}
		}
		RB_GpuCull_CullPrepassPhase1();
	}
	// End of Code Modification - GPU Culling

	if ( dmGroups.Num() ) {
		// upload the per view data, orphaning the old storage
		qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, dm.indexBuffer );
		qglBufferDataARB( GL_ELEMENT_ARRAY_BUFFER_ARB, (GLsizeiptrARB)dmIndexes.Num() * sizeof( int ), dmIndexes.Ptr(), GL_STREAM_DRAW_ARB );
		if ( dmStreamVerts.Num() ) {
			qglBindBufferARB( GL_ARRAY_BUFFER_ARB, dm.streamBuffer );
			qglBufferDataARB( GL_ARRAY_BUFFER_ARB, (GLsizeiptrARB)dmStreamVerts.Num() * sizeof( dmVert_t ), dmStreamVerts.Ptr(), GL_STREAM_DRAW_ARB );
		}
		if ( dmDraws.Num() ) {
			dmgl.BindBuffer( DM_GL_SHADER_STORAGE_BUFFER, dm.drawBuffer );
			dmgl.BufferData( DM_GL_SHADER_STORAGE_BUFFER, dmDraws.Num() * sizeof( dmDraw_t ), dmDraws.Ptr(), DM_GL_STREAM_DRAW );
			dmgl.BindBuffer( DM_GL_SHADER_STORAGE_BUFFER, 0 );
			dmgl.BindBufferBase( DM_GL_SHADER_STORAGE_BUFFER, DM_BINDING_DRAWS, dm.drawBuffer );
			RB_Bindless_BindTable( DM_BINDING_TEXTURES );
		}

		for ( int g = 0; g < dmGroups.Num(); g++ ) {
			// Code Modification - GPU Culling: phase 1 commands when culled.
			DM_DrawGroup( dmGroups[g], dmCulled ? 1 : 0 );
			// End of Code Modification - GPU Culling
		}

		// back to the state the original pass expects: no merge buffers bound, so vertex cache
		// pointers (and client side indexes with r_useIndexBuffers 0) work again
		qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
		qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
		qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() );
		backEnd.currentSpace = NULL;
	}

	if ( r_showDrawMerge.GetBool() ) {
		int numMerged = 0;
		for ( int g = 0; g < dmGroups.Num(); g++ ) {
			numMerged += dmGroups[g].numRecords;
		}
		common->Printf( "r_drawMerge: %i surfaces, %i surface draws merged into %i draw calls, %i surfaces on the original path "
			"(%i not mergeable), pool %i/%i verts in %i blocks, %i streamed verts, %i bindless textures\n",
			numDrawSurfs, numMerged, dmGroups.Num(), dmRemaining.Num(), numOriginal,
			dm.poolUsed, dm.poolVerts, dm.poolBlocks.Num(), dmStreamVerts.Num(), RB_Bindless_NumResident() );
	}

	*remainingSurfs = dmRemaining.Ptr();
	*numRemainingSurfs = dmRemaining.Num();
	return true;
}

// Code Modification - GPU Culling: second culling phase of the merged prepass.
/*
==================
RB_DrawMerge_DrawCulledPhase2

Called by RB_GpuCull_EndDepthPrepass() once the Hi-Z of this view is built and phase 2 is culled:
draws the merged surfaces that phase 1 hid by last frame's depth but that are visible in this
frame's. The per view buffers of RB_DrawMerge_FillDepthBuffer() are still valid.
==================
*/
void RB_DrawMerge_DrawCulledPhase2( void ) {
	if ( !dmCulled || !dmGroups.Num() ) {
		dmCulled = false;
		return;
	}
	dmCulled = false;

	// the state of the depth prepass, RB_T_FillDepthBuffer() may have changed it per surface
	GL_SelectTexture( 0 );
	GL_State( GLS_DEPTHFUNC_LESS );

	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, dm.indexBuffer );
	if ( dmDraws.Num() ) {
		dmgl.BindBufferBase( DM_GL_SHADER_STORAGE_BUFFER, DM_BINDING_DRAWS, dm.drawBuffer );
		RB_Bindless_BindTable( DM_BINDING_TEXTURES );
	}
	for ( int g = 0; g < dmGroups.Num(); g++ ) {
		DM_DrawGroup( dmGroups[g], 2 );
	}

	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
	qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() );
	backEnd.currentSpace = NULL;
}
// End of Code Modification - GPU Culling

// End of Code Modification - Draw Call Merging
