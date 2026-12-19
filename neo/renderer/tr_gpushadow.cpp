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

// Code Modification - GPU Shadow Volumes: whole file.
//
// GPU extruded stencil shadow volumes (r_gpuShadowVolumes)
// --------------------------------------------------------
// For every moving light / animated model pair the original renderer rebuilds a "turbo" shadow volume
// on the CPU each frame (R_CreateVertexProgramTurboShadowVolume()): face planes of the deformed mesh,
// a facing test per triangle against the light, a silhouette quad for every edge between a facing and
// a non facing triangle, front and rear caps from the non facing triangles, and an upload of the
// position doubled vertex array (w = 1 on the model, w = 0 projected to infinity by shadow.vp).
//
// The Doom 3 BFG edition (GPLv3, id Software) moved the extrusion and the skinning of the shadow
// vertexes to vertex shaders, but still finds the silhouette on the CPU (in jobs). Here the silhouette
// is found on the GPU as well, so nothing about a shadow volume is computed on the CPU per frame:
//
// * Per MD5 mesh, built once from its shared deformInfo_t: an index buffer with six vertex indexes per
//   silhouette edge (the two triangles sharing the edge, the first rotated so that it starts with the
//   edge's v1, v2), and the triangle index buffer for the caps.
// * Per frame the volume is drawn straight from the surface's ambient vertex cache block, the one the
//   lighting passes use. With r_gpuSkinning it holds the GPU skinned positions (tr_gpuskin.cpp), so
//   with r_gpuSkinningFull the CPU never sees the positions of a shadow casting character at all.
// * Two geometry shader programs replace the CPU loops line by line:
//   edges (GL_TRIANGLES_ADJACENCY): facing of both triangles exactly as R_CalcInteractionFacing() does
//     it (plane from R_DeriveFacePlanes(), light on the positive side, dangling edges count as facing),
//     the r_useShadowProjectedCull rule (triangles completely outside one light frustum plane do not
//     cast), then the two triangles with the winding the turbo code picks from the two facing bits;
//   caps (GL_TRIANGLES): for a non facing triangle the near cap in reversed order on the model and the
//     far cap in original order at infinity.
//   Positions at infinity are ( xyz - light, 0 ), the formula of shadow.vp.
// * Everything else stays the original code: the drawSurf goes into vLight->globalShadows /
//   localShadows, RB_T_Shadow() keeps all of its stencil / z-fail / external shadow logic, and only
//   the actual draw calls of a GPU volume come from here (RB_DrawShadowElementsWithCounters()).
//
// Like the turbo volumes these extend to infinity (SHADOW_CAP_INFINITE), so they are only used where
// the original would use the turbo path: SG_DYNAMIC with r_useTurboShadow 1.
//
// Cost: r_gpuShadowVolumes 0 (default) creates nothing and takes the original path. With 1 the GPU runs
// the geometry shader once per silhouette edge and once per triangle for every drawn volume, which is
// more GPU work than drawing the CPU built volume (every edge is tested, not only the silhouette); the
// CPU work per light and animated surface drops to building one small srfTriangles_t. A surface that
// is not visible itself but casts a shadow into the view needs its vertexes in the vertex cache: a GPU
// skinned surface gets them from transform feedback, a CPU skinned one uploads its positions into a
// per frame block (60 instead of the 32 bytes per vertex of the original shadow cache).

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer

idCVar r_gpuShadowVolumes( "r_gpuShadowVolumes", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"build the stencil shadow volumes of animated (MD5) models on the GPU with geometry shaders (needs OpenGL 3.2). 0 = original CPU turbo shadow volumes" );

/*
=================================================================================

GL entry points and constants (own copies, so nothing depends on the qgl header version)

=================================================================================
*/

#define GV_GL_FRAGMENT_SHADER				0x8B30
#define GV_GL_VERTEX_SHADER					0x8B31
#define GV_GL_GEOMETRY_SHADER				0x8DD9
#define GV_GL_COMPILE_STATUS				0x8B81
#define GV_GL_LINK_STATUS					0x8B82
#define GV_GL_TRIANGLES_ADJACENCY			0x000C
#define GV_GL_ELEMENT_ARRAY_BUFFER			0x8893
#define GV_GL_STATIC_DRAW					0x88E4

typedef intptr_t		gvSizeiptr;

typedef GLuint			( APIENTRY *gvCreateShader_t )( GLenum type );
typedef void			( APIENTRY *gvDeleteShader_t )( GLuint shader );
typedef void			( APIENTRY *gvShaderSource_t )( GLuint shader, GLsizei count, const char **string, const GLint *length );
typedef void			( APIENTRY *gvCompileShader_t )( GLuint shader );
typedef void			( APIENTRY *gvGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void			( APIENTRY *gvGetShaderInfoLog_t )( GLuint shader, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef GLuint			( APIENTRY *gvCreateProgram_t )( void );
typedef void			( APIENTRY *gvDeleteProgram_t )( GLuint program );
typedef void			( APIENTRY *gvAttachShader_t )( GLuint program, GLuint shader );
typedef void			( APIENTRY *gvLinkProgram_t )( GLuint program );
typedef void			( APIENTRY *gvGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void			( APIENTRY *gvGetProgramInfoLog_t )( GLuint program, GLsizei bufSize, GLsizei *length, char *infoLog );
typedef void			( APIENTRY *gvUseProgram_t )( GLuint program );
typedef GLint			( APIENTRY *gvGetUniformLocation_t )( GLuint program, const char *name );
typedef void			( APIENTRY *gvUniform1i_t )( GLint location, GLint v0 );
typedef void			( APIENTRY *gvUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void			( APIENTRY *gvGenBuffers_t )( GLsizei n, GLuint *buffers );
typedef void			( APIENTRY *gvDeleteBuffers_t )( GLsizei n, const GLuint *buffers );
typedef void			( APIENTRY *gvBindBuffer_t )( GLenum target, GLuint buffer );
typedef void			( APIENTRY *gvBufferData_t )( GLenum target, gvSizeiptr size, const void *data, GLenum usage );

typedef struct {
	gvCreateShader_t				CreateShader;
	gvDeleteShader_t				DeleteShader;
	gvShaderSource_t				ShaderSource;
	gvCompileShader_t				CompileShader;
	gvGetShaderiv_t					GetShaderiv;
	gvGetShaderInfoLog_t			GetShaderInfoLog;
	gvCreateProgram_t				CreateProgram;
	gvDeleteProgram_t				DeleteProgram;
	gvAttachShader_t				AttachShader;
	gvLinkProgram_t					LinkProgram;
	gvGetProgramiv_t				GetProgramiv;
	gvGetProgramInfoLog_t			GetProgramInfoLog;
	gvUseProgram_t					UseProgram;
	gvGetUniformLocation_t			GetUniformLocation;
	gvUniform1i_t					Uniform1i;
	gvUniform4fv_t					Uniform4fv;
	gvGenBuffers_t					GenBuffers;
	gvDeleteBuffers_t				DeleteBuffers;
	gvBindBuffer_t					BindBuffer;
	gvBufferData_t					BufferData;
} gvGL_t;

static gvGL_t gvgl;

/*
=================================================================================

Data

=================================================================================
*/

// index buffers of one MD5 mesh topology (deformInfo_t::gpuShadowMesh)
struct gpuShadowMesh_s {
	const deformInfo_t *	deform;
	int						numEdgeIndexes;		// 6 per silhouette edge
	int						numCapIndexes;		// 3 per triangle
	GLuint					edgeBuffer;			// recreated from the deformInfo after a vid_restart
	GLuint					capBuffer;
};

// one geometry shader program and its uniforms
typedef struct {
	GLuint			program;
	GLint			lightOrigin;
	GLint			cullPlanes;
	GLint			projectedCull;
} gvProgram_t;

typedef struct {
	bool			loaded;				// entry points looked up for the current context
	bool			supported;
	bool			programTried;
	bool			programOk;
	gvProgram_t		edges;
	gvProgram_t		caps;

	const gpuShadowMesh_t *	drawMesh;	// set by RB_GpuShadow_Begin()
} gpuShadowState_t;

static gpuShadowState_t gv;

// every mesh with GL objects, so they can be dropped with the context
static idList<gpuShadowMesh_t *> gvMeshes;

/*
=================================================================================

Shaders

=================================================================================
*/

// object space positions from the ambient vertex cache (gl_Vertex = idDrawVert::xyz), and the current
// color for the r_showShadows visualisation
static const char *gvVertexShader =
	"#version 150 compatibility\n"
	"out vec4 v_color;\n"
	"void main() {\n"
	"	gl_Position = gl_Vertex;\n"
	"	v_color = gl_Color;\n"
	"}\n";

// helpers shared by both geometry shaders
#define GV_GS_COMMON \
	"uniform vec4 u_lightOrigin;\n"		/* object space light origin */ \
	"uniform vec4 u_cullPlanes[6];\n"		/* object space -light->frustum[i], like srfCullInfo_t::localClipPlanes */ \
	"uniform int u_projectedCull;\n"		/* r_useShadowProjectedCull */ \
	"in vec4 v_color[];\n" \
	"out vec4 g_color;\n" \
	/* R_DeriveFacePlanes(): normal = ( c - a ) x ( b - a ); R_CalcInteractionFacing(): facing when the */ \
	/* light is on the positive side (>= 0) */ \
	"bool Faces( vec3 a, vec3 b, vec3 c ) {\n" \
	"	return dot( cross( c - a, b - a ), u_lightOrigin.xyz - a ) >= 0.0;\n" \
	"}\n" \
	/* R_CalcInteractionCullBits() with LIGHT_CLIP_EPSILON: a triangle with all three vertexes behind */ \
	/* the same light plane doesn't cast with r_useShadowProjectedCull 1 */ \
	"bool Culled( vec3 a, vec3 b, vec3 c ) {\n" \
	"	if ( u_projectedCull == 0 ) {\n" \
	"		return false;\n" \
	"	}\n" \
	"	for ( int i = 0; i < 6; i++ ) {\n" \
	"		vec4 p = u_cullPlanes[i];\n" \
	"		if ( dot( p.xyz, a ) + p.w < 0.1 && dot( p.xyz, b ) + p.w < 0.1 && dot( p.xyz, c ) + p.w < 0.1 ) {\n" \
	"			return true;\n" \
	"		}\n" \
	"	}\n" \
	"	return false;\n" \
	"}\n" \
	/* shadow.vp: w = 1 stays on the model, w = 0 becomes ( xyz - light, 0 ) at infinity */ \
	"vec4 Near( vec3 p ) {\n" \
	"	return gl_ModelViewProjectionMatrix * vec4( p, 1.0 );\n" \
	"}\n" \
	"vec4 Far( vec3 p ) {\n" \
	"	return gl_ModelViewProjectionMatrix * vec4( p - u_lightOrigin.xyz, 0.0 );\n" \
	"}\n" \
	"void Emit( vec4 p ) {\n" \
	"	gl_Position = p;\n" \
	"	g_color = v_color[0];\n" \
	"	EmitVertex();\n" \
	"}\n"

// one silhouette edge: vertexes 0-2 are the triangle p1 starting with the edge v1, v2; 3-5 the triangle
// p2 (all three the same vertex for a dangling edge, which makes it count as facing, like
// facing[ numFaces ] = 1). R_CreateVertexProgramTurboShadowVolume() emits the indexes
// v1, v2^f1, v2^f2, v1^f2, v1^f1, v2^1 (^1 = the projected copy) when f1 != f2.
static const char *gvEdgeGeometryShader =
	"#version 150 compatibility\n"
	"layout( triangles_adjacency ) in;\n"
	"layout( triangle_strip, max_vertices = 6 ) out;\n"
	GV_GS_COMMON
	"void main() {\n"
	"	vec3 a0 = gl_in[0].gl_Position.xyz;\n"
	"	vec3 a1 = gl_in[1].gl_Position.xyz;\n"
	"	vec3 a2 = gl_in[2].gl_Position.xyz;\n"
	"	vec3 b0 = gl_in[3].gl_Position.xyz;\n"
	"	vec3 b1 = gl_in[4].gl_Position.xyz;\n"
	"	vec3 b2 = gl_in[5].gl_Position.xyz;\n"
	"	bool f1 = Faces( a0, a1, a2 ) || Culled( a0, a1, a2 );\n"
	"	bool f2 = Faces( b0, b1, b2 ) || Culled( b0, b1, b2 );\n"
	"	if ( f1 == f2 ) {\n"
	"		return;\n"
	"	}\n"
	"	vec4 v1n = Near( a0 );\n"
	"	vec4 v1f = Far( a0 );\n"
	"	vec4 v2n = Near( a1 );\n"
	"	vec4 v2f = Far( a1 );\n"
	"	if ( f1 ) {\n"
	"		Emit( v1n ); Emit( v2f ); Emit( v2n ); EndPrimitive();\n"
	"		Emit( v1n ); Emit( v1f ); Emit( v2f ); EndPrimitive();\n"
	"	} else {\n"
	"		Emit( v1n ); Emit( v2n ); Emit( v2f ); EndPrimitive();\n"
	"		Emit( v1f ); Emit( v1n ); Emit( v2f ); EndPrimitive();\n"
	"	}\n"
	"}\n";

// one triangle: the turbo code puts the caps on the non facing triangles, i2 i1 i0 on the model and
// i0 i1 i2 projected
static const char *gvCapGeometryShader =
	"#version 150 compatibility\n"
	"layout( triangles ) in;\n"
	"layout( triangle_strip, max_vertices = 6 ) out;\n"
	GV_GS_COMMON
	"void main() {\n"
	"	vec3 a = gl_in[0].gl_Position.xyz;\n"
	"	vec3 b = gl_in[1].gl_Position.xyz;\n"
	"	vec3 c = gl_in[2].gl_Position.xyz;\n"
	"	if ( Faces( a, b, c ) || Culled( a, b, c ) ) {\n"
	"		return;\n"
	"	}\n"
	"	Emit( Near( c ) ); Emit( Near( b ) ); Emit( Near( a ) ); EndPrimitive();\n"
	"	Emit( Far( a ) ); Emit( Far( b ) ); Emit( Far( c ) ); EndPrimitive();\n"
	"}\n";

// color only matters for r_showShadows, the stencil pass masks color writes
static const char *gvFragmentShader =
	"#version 150 compatibility\n"
	"in vec4 g_color;\n"
	"void main() {\n"
	"	gl_FragColor = g_color;\n"
	"}\n";

/*
=================================================================================

Helpers

=================================================================================
*/

static void *GV_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define GV_LOAD( member, name, alt ) \
	gvgl.member = ( gv##member##_t )GV_GetProc( name, alt ); \
	if ( !gvgl.member ) { missing = name; }

/*
==================
GV_LoadEntryPoints

Once per context; programs and buffers are created by the first frame that wants them.
==================
*/
static void GV_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &gvgl, 0, sizeof( gvgl ) );

	GV_LOAD( CreateShader, "glCreateShader", NULL );
	GV_LOAD( DeleteShader, "glDeleteShader", NULL );
	GV_LOAD( ShaderSource, "glShaderSource", NULL );
	GV_LOAD( CompileShader, "glCompileShader", NULL );
	GV_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	GV_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	GV_LOAD( CreateProgram, "glCreateProgram", NULL );
	GV_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	GV_LOAD( AttachShader, "glAttachShader", NULL );
	GV_LOAD( LinkProgram, "glLinkProgram", NULL );
	GV_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	GV_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	GV_LOAD( UseProgram, "glUseProgram", NULL );
	GV_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	GV_LOAD( Uniform1i, "glUniform1i", NULL );
	GV_LOAD( Uniform4fv, "glUniform4fv", NULL );
	GV_LOAD( GenBuffers, "glGenBuffers", "glGenBuffersARB" );
	GV_LOAD( DeleteBuffers, "glDeleteBuffers", "glDeleteBuffersARB" );
	GV_LOAD( BindBuffer, "glBindBuffer", "glBindBufferARB" );
	GV_LOAD( BufferData, "glBufferData", "glBufferDataARB" );

	gv.loaded = true;
	// geometry shaders and GLSL 1.50 with the compatibility built-ins are OpenGL 3.2
	gv.supported = ( missing == NULL ) && glConfig.glVersion >= 3.2f;

	if ( missing ) {
		common->Printf( "GPU shadow volumes unavailable: missing %s\n", missing );
	} else if ( !gv.supported ) {
		common->Printf( "GPU shadow volumes unavailable: needs OpenGL 3.2\n" );
	} else {
		common->Printf( "GPU shadow volumes available (r_gpuShadowVolumes)\n" );
	}
}

static GLuint GV_CompileShader( GLenum type, const char *source, const char *what ) {
	GLuint shader = gvgl.CreateShader( type );
	gvgl.ShaderSource( shader, 1, &source, NULL );
	gvgl.CompileShader( shader );
	GLint ok = 0;
	gvgl.GetShaderiv( shader, GV_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gvgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_gpuShadowVolumes: %s shader failed to compile:\n%s", what, log );
		gvgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static bool GV_CreateProgram( gvProgram_t &prog, const char *geometrySource, const char *what ) {
	memset( &prog, 0, sizeof( prog ) );

	GLuint vs = GV_CompileShader( GV_GL_VERTEX_SHADER, gvVertexShader, "vertex" );
	GLuint gs = GV_CompileShader( GV_GL_GEOMETRY_SHADER, geometrySource, what );
	GLuint fs = GV_CompileShader( GV_GL_FRAGMENT_SHADER, gvFragmentShader, "fragment" );
	if ( !vs || !gs || !fs ) {
		if ( vs ) {
			gvgl.DeleteShader( vs );
		}
		if ( gs ) {
			gvgl.DeleteShader( gs );
		}
		if ( fs ) {
			gvgl.DeleteShader( fs );
		}
		return false;
	}

	GLuint p = gvgl.CreateProgram();
	gvgl.AttachShader( p, vs );
	gvgl.AttachShader( p, gs );
	gvgl.AttachShader( p, fs );
	gvgl.LinkProgram( p );
	// the program keeps them alive
	gvgl.DeleteShader( vs );
	gvgl.DeleteShader( gs );
	gvgl.DeleteShader( fs );

	GLint ok = 0;
	gvgl.GetProgramiv( p, GV_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gvgl.GetProgramInfoLog( p, sizeof( log ), NULL, log );
		common->Warning( "r_gpuShadowVolumes: %s program failed to link:\n%s", what, log );
		gvgl.DeleteProgram( p );
		return false;
	}

	prog.program = p;
	prog.lightOrigin = gvgl.GetUniformLocation( p, "u_lightOrigin" );
	prog.cullPlanes = gvgl.GetUniformLocation( p, "u_cullPlanes" );
	prog.projectedCull = gvgl.GetUniformLocation( p, "u_projectedCull" );
	return true;
}

/*
==================
GV_Enabled

True when r_gpuShadowVolumes is on and works on this context. Programs are created by the front end the
first time, so a failure falls back to the CPU volumes before any GPU volume has been queued.
==================
*/
static bool GV_Enabled( void ) {
	if ( !r_gpuShadowVolumes.GetBool() || !glConfig.isInitialized ) {
		return false;
	}
	if ( !gv.loaded ) {
		GV_LoadEntryPoints();
	}
	if ( !gv.supported ) {
		return false;
	}
	if ( !gv.programTried ) {
		gv.programTried = true;
		gv.programOk = GV_CreateProgram( gv.edges, gvEdgeGeometryShader, "silhouette edge geometry" )
			&& GV_CreateProgram( gv.caps, gvCapGeometryShader, "cap geometry" );
		if ( !gv.programOk ) {
			if ( gv.edges.program ) {
				gvgl.DeleteProgram( gv.edges.program );
			}
			if ( gv.caps.program ) {
				gvgl.DeleteProgram( gv.caps.program );
			}
			memset( &gv.edges, 0, sizeof( gv.edges ) );
			memset( &gv.caps, 0, sizeof( gv.caps ) );
			common->Warning( "r_gpuShadowVolumes: using the original CPU shadow volumes" );
		}
	}
	return gv.programOk;
}

/*
==================
GV_BuildEdgeIndexes

Six vertex indexes per silhouette edge: triangle p1 rotated so that it starts with the edge (its
first two vertexes are where sil->v1 and sil->v2 sit; silIndexes only merges vertexes with the same
position), then triangle p2, or three times the first vertex for a dangling edge.
==================
*/
static void GV_BuildEdgeIndexes( const deformInfo_t *d, glIndex_t *out ) {
	const int numFaces = d->numIndexes / 3;
	for ( int e = 0; e < d->numSilEdges; e++, out += 6 ) {
		const silEdge_t &sil = d->silEdges[e];
		const int p1 = sil.p1;
		const int p2 = sil.p2;

		// R_DefineEdge() records v1 -> v2 in the winding of p1
		int k = -1;
		for ( int c = 0; c < 3 && k < 0; c++ ) {
			if ( d->silIndexes[p1 * 3 + c] == sil.v1 && d->silIndexes[p1 * 3 + ( c + 1 ) % 3] == sil.v2 ) {
				k = c;
			}
		}
		for ( int c = 0; c < 3 && k < 0; c++ ) {
			if ( d->silIndexes[p1 * 3 + c] == sil.v1 ) {
				k = c;
			}
		}
		if ( k < 0 ) {
			k = 0;
		}
		out[0] = d->indexes[p1 * 3 + k];
		out[1] = d->indexes[p1 * 3 + ( k + 1 ) % 3];
		out[2] = d->indexes[p1 * 3 + ( k + 2 ) % 3];

		if ( p2 < 0 || p2 >= numFaces ) {
			out[3] = out[4] = out[5] = out[0];
		} else {
			out[3] = d->indexes[p2 * 3 + 0];
			out[4] = d->indexes[p2 * 3 + 1];
			out[5] = d->indexes[p2 * 3 + 2];
		}
	}
}

static void GV_FreeMeshGL( gpuShadowMesh_t *mesh ) {
	if ( mesh->edgeBuffer ) {
		gvgl.DeleteBuffers( 1, &mesh->edgeBuffer );
		mesh->edgeBuffer = 0;
	}
	if ( mesh->capBuffer ) {
		gvgl.DeleteBuffers( 1, &mesh->capBuffer );
		mesh->capBuffer = 0;
	}
}

/*
==================
GV_EnsureMesh

Index buffers of the topology, built once per mesh (and again after a vid_restart).
==================
*/
static gpuShadowMesh_t *GV_EnsureMesh( deformInfo_t *d ) {
	if ( d->numSilEdges <= 0 || d->numIndexes < 3 ) {
		return NULL;
	}
	gpuShadowMesh_t *mesh = d->gpuShadowMesh;
	if ( mesh == NULL ) {
		mesh = (gpuShadowMesh_t *)Mem_ClearedAlloc( sizeof( gpuShadowMesh_t ) );
		mesh->deform = d;
		d->gpuShadowMesh = mesh;
		gvMeshes.Append( mesh );
	}
	if ( mesh->edgeBuffer && mesh->capBuffer ) {
		return mesh;
	}
	GV_FreeMeshGL( mesh );

	mesh->numEdgeIndexes = d->numSilEdges * 6;
	mesh->numCapIndexes = d->numIndexes;

	glIndex_t *edgeIndexes = (glIndex_t *)Mem_Alloc( mesh->numEdgeIndexes * sizeof( glIndex_t ) );
	GV_BuildEdgeIndexes( d, edgeIndexes );

	gvgl.GenBuffers( 1, &mesh->edgeBuffer );
	gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->edgeBuffer );
	gvgl.BufferData( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->numEdgeIndexes * sizeof( glIndex_t ), edgeIndexes, GV_GL_STATIC_DRAW );
	gvgl.GenBuffers( 1, &mesh->capBuffer );
	gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->capBuffer );
	gvgl.BufferData( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->numCapIndexes * sizeof( glIndex_t ), d->indexes, GV_GL_STATIC_DRAW );
	// nothing tracks the element array binding; the engine binds what it needs before every draw
	gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, 0 );

	Mem_Free( edgeIndexes );

	if ( !mesh->edgeBuffer || !mesh->capBuffer ) {
		GV_FreeMeshGL( mesh );
		return NULL;
	}
	return mesh;
}

/*
=================================================================================

Front end

=================================================================================
*/

/*
==================
R_GpuShadow_UseForSurface

From idInteraction::CreateInteraction(): true if the shadow volume of this surface should be built
on the GPU. Only MD5 surfaces (shared deformInfo_t topology) on the turbo path qualify.
==================
*/
bool R_GpuShadow_UseForSurface( const srfTriangles_t *tri, int shadowGen ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_gpuShadowVolumes.GetBool() || !r_shadows.GetBool() ) {
		return false;
	}
	// the turbo volumes are the ones that extend to infinity, like these
	if ( shadowGen != SG_DYNAMIC || !r_useTurboShadow.GetBool() ) {
		return false;
	}
	const deformInfo_t *d = tri->gpuShadowDeform;
	if ( d == NULL || tri->numSilEdges <= 0 || tri->silEdges != d->silEdges || tri->indexes != d->indexes
		|| tri->numIndexes != d->numIndexes ) {
		return false;
	}
	return GV_Enabled();
}

/*
==================
R_GpuShadow_CreateVolume

The interaction's shadow surface: no vertexes or indexes of its own, only the counts the original
code reads (numIndexes with caps, numShadowIndexesNoCaps without) and a reference to the surface.
==================
*/
srfTriangles_t *R_GpuShadow_CreateVolume( srfTriangles_t *tri ) {
	tr.pc.c_createShadowVolumes++;

	srfTriangles_t *newTri = R_AllocStaticTriSurf();
	newTri->gpuShadowVolume = true;
	newTri->ambientSurface = tri;			// R_FreeStaticTriSurfVertexCaches() won't free its ambientCache
	newTri->gpuShadowDeform = tri->gpuShadowDeform;
	newTri->numVerts = tri->numVerts * 2;	// statistics only, there is no vertex array
	newTri->numShadowIndexesNoCaps = tri->numSilEdges * 6;
	newTri->numIndexes = newTri->numShadowIndexesNoCaps + tri->numIndexes * 2;
	newTri->numShadowIndexesNoFrontCaps = newTri->numIndexes;
	newTri->shadowCapPlaneBits = SHADOW_CAP_INFINITE;
	newTri->bounds.Clear();				// extends to infinity, like the turbo volumes
	return newTri;
}

/*
==================
R_GpuShadow_PrepareVolume

From idInteraction::AddActiveInteraction(), every time the volume is linked for drawing: makes sure the
positions are in a vertex cache block. A visible surface already has its ambient cache; a GPU skinned
one that isn't visible gets one through transform feedback; a CPU skinned one that isn't visible
uploads its positions into a per frame block (not into tri->ambientCache, which would leave a later
lighting pass without tangents). Returns false to skip the shadow, like an out of memory shadow cache.
==================
*/
bool R_GpuShadow_PrepareVolume( srfTriangles_t *shadowTri ) {
	srfTriangles_t *tri = shadowTri->ambientSurface;
	deformInfo_t *d = shadowTri->gpuShadowDeform;
	if ( tri == NULL || d == NULL || !GV_Enabled() ) {
		return false;
	}
	if ( GV_EnsureMesh( d ) == NULL ) {
		return false;
	}

	if ( !tri->ambientCache && tri->gpuSkin ) {
		R_GpuSkin_CreateAmbientCache( tri );	// queues a transform feedback job, no CPU work
	}
	if ( tri->ambientCache ) {
		shadowTri->ambientCache = tri->ambientCache;
		vertexCache.Touch( tri->ambientCache );
		return true;
	}

	R_GpuSkin_EnsureCpuPositions( tri );
	shadowTri->ambientCache = vertexCache.AllocFrameTemp( tri->verts, tri->numVerts * sizeof( idDrawVert ) );
	return shadowTri->ambientCache != NULL;
}

/*
==================
R_GpuShadow_FreeMesh

From R_FreeDeformInfo().
==================
*/
void R_GpuShadow_FreeMesh( gpuShadowMesh_t *mesh ) {
	if ( mesh == NULL ) {
		return;
	}
	gvMeshes.Remove( mesh );
	if ( glConfig.isInitialized && gv.loaded && gv.supported ) {
		GV_FreeMeshGL( mesh );
	}
	Mem_Free( mesh );
}

/*
=================================================================================

Back end

=================================================================================
*/

static void GV_SetUniforms( const gvProgram_t &prog, const idVec4 &lightOrigin, const idPlane *planes, int projectedCull ) {
	gvgl.UseProgram( prog.program );
	gvgl.Uniform4fv( prog.lightOrigin, 1, lightOrigin.ToFloatPtr() );
	gvgl.Uniform4fv( prog.cullPlanes, 6, planes[0].ToFloatPtr() );
	gvgl.Uniform1i( prog.projectedCull, projectedCull );
}

/*
==================
RB_GpuShadow_Begin

From RB_T_Shadow() for a GPU volume, in place of binding the shadow cache. Leaves the edge program
bound; RB_GpuShadow_End() unbinds it.
==================
*/
bool RB_GpuShadow_Begin( const drawSurf_t *surf ) {
	const srfTriangles_t *tri = surf->geo;
	const deformInfo_t *d = tri->gpuShadowDeform;
	gv.drawMesh = NULL;
	if ( !gv.programOk || d == NULL || d->gpuShadowMesh == NULL || !tri->ambientCache ) {
		return false;
	}
	const gpuShadowMesh_t *mesh = d->gpuShadowMesh;
	if ( !mesh->edgeBuffer || !mesh->capBuffer ) {
		return false;
	}

	const viewLight_t *vLight = backEnd.vLight;
	idVec4 localLight;
	R_GlobalPointToLocal( surf->space->modelMatrix, vLight->globalLightOrigin, localLight.ToVec3() );
	localLight.w = 0.0f;

	// srfCullInfo_t::localClipPlanes of R_CalcInteractionCullBits()
	idPlane planes[6];
	for ( int i = 0; i < 6; i++ ) {
		R_GlobalPlaneToLocal( surf->space->modelMatrix, -vLight->lightDef->frustum[i], planes[i] );
	}
	const int projectedCull = r_useShadowProjectedCull.GetBool() ? 1 : 0;

	GV_SetUniforms( gv.caps, localLight, planes, projectedCull );
	GV_SetUniforms( gv.edges, localLight, planes, projectedCull );

	// positions from the ambient cache; binds its buffer object
	const idDrawVert *ac = (const idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );

	gv.drawMesh = mesh;
	return true;
}

/*
==================
RB_GpuShadow_DrawElements

From RB_DrawShadowElementsWithCounters(). numIndexes is what RB_T_Shadow() picked: tri->numIndexes means
with caps, anything less (numShadowIndexesNoCaps) without.
==================
*/
void RB_GpuShadow_DrawElements( const srfTriangles_t *tri, int numIndexes ) {
	const gpuShadowMesh_t *mesh = gv.drawMesh;
	if ( mesh == NULL ) {
		return;
	}
	const bool caps = ( numIndexes == tri->numIndexes );

	backEnd.pc.c_shadowElements++;
	backEnd.pc.c_shadowIndexes += numIndexes;
	backEnd.pc.c_shadowVertexes += tri->numVerts;

	gvgl.UseProgram( gv.edges.program );
	gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->edgeBuffer );
	qglDrawElements( GV_GL_TRIANGLES_ADJACENCY, mesh->numEdgeIndexes, GL_INDEX_TYPE, NULL );

	if ( caps ) {
		gvgl.UseProgram( gv.caps.program );
		gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, mesh->capBuffer );
		qglDrawElements( GL_TRIANGLES, mesh->numCapIndexes, GL_INDEX_TYPE, NULL );
	}

	// the original draws bind their own index buffer or none
	gvgl.BindBuffer( GV_GL_ELEMENT_ARRAY_BUFFER, 0 );
}

/*
==================
RB_GpuShadow_End

Back to the ARB shadow vertex program (or fixed function) of RB_StencilShadowPass().
==================
*/
void RB_GpuShadow_End( void ) {
	if ( gv.programOk ) {
		gvgl.UseProgram( 0 );
	}
	gv.drawMesh = NULL;
}

/*
=================================================================================

GL lifetime

=================================================================================
*/

/*
==================
R_GpuShadow_InitGL

Entry points are looked up lazily by GV_Enabled(); this only forgets the old context.
==================
*/
void R_GpuShadow_InitGL( void ) {
	gv.loaded = false;
	gv.supported = false;
	gv.programTried = false;
	gv.programOk = false;
	memset( &gv.edges, 0, sizeof( gv.edges ) );
	memset( &gv.caps, 0, sizeof( gv.caps ) );
	gv.drawMesh = NULL;
}

/*
==================
R_GpuShadow_ShutdownGL

Frees the GL objects while the context still exists; meshes rebuild their buffers on first use in the
new context. Interactions keep their volumes: they only reference the meshes.
==================
*/
void R_GpuShadow_ShutdownGL( void ) {
	if ( gv.loaded && gv.supported ) {
		for ( int i = 0; i < gvMeshes.Num(); i++ ) {
			GV_FreeMeshGL( gvMeshes[i] );
		}
		if ( gv.edges.program ) {
			gvgl.DeleteProgram( gv.edges.program );
		}
		if ( gv.caps.program ) {
			gvgl.DeleteProgram( gv.caps.program );
		}
	} else {
		for ( int i = 0; i < gvMeshes.Num(); i++ ) {
			gvMeshes[i]->edgeBuffer = 0;
			gvMeshes[i]->capBuffer = 0;
		}
	}
	R_GpuShadow_InitGL();
}

// End of Code Modification - GPU Shadow Volumes
