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

// Code Modification - GPU Compute: whole file.
//
// Small shared layer for the GL 4.3 compute passes that replace per frame CPU geometry work
// (compute light-triangle culling in tr_gpulightcull.cpp, compute deforms in tr_gpudeform.cpp and
// the compute BVH refit of tr_raytrace.cpp). The engine only links GL 1.x, so the entry points are
// loaded here once per context; every user checks R_GpuCompute_Available() before it touches gcgl.

#ifndef __TR_GPUCOMPUTE_H__
#define __TR_GPUCOMPUTE_H__

#include "renderer/qgl.h"

// GL 4.3 enums, in case the GL headers are older
#ifndef GL_COMPUTE_SHADER
#define GL_COMPUTE_SHADER						0x91B9
#endif
#ifndef GL_SHADER_STORAGE_BUFFER
#define GL_SHADER_STORAGE_BUFFER				0x90D2
#endif
#ifndef GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT
#define GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT	0x90DF
#endif
#ifndef GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS
#define GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS	0x90DD
#endif
#ifndef GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS
#define GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS	0x90DB
#endif
#ifndef GL_DRAW_INDIRECT_BUFFER
#define GL_DRAW_INDIRECT_BUFFER					0x8F3F
#endif
#ifndef GL_DRAW_INDIRECT_BUFFER_BINDING
#define GL_DRAW_INDIRECT_BUFFER_BINDING			0x8F43
#endif
#ifndef GL_SHADER_STORAGE_BARRIER_BIT
#define GL_SHADER_STORAGE_BARRIER_BIT			0x00002000
#endif
#ifndef GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT
#define GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT		0x00000001
#endif
#ifndef GL_ELEMENT_ARRAY_BARRIER_BIT
#define GL_ELEMENT_ARRAY_BARRIER_BIT			0x00000002
#endif
#ifndef GL_COMMAND_BARRIER_BIT
#define GL_COMMAND_BARRIER_BIT					0x00000040
#endif
#ifndef GL_BUFFER_UPDATE_BARRIER_BIT
#define GL_BUFFER_UPDATE_BARRIER_BIT			0x00000200
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS						0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS							0x8B82
#endif
#ifndef GL_MAJOR_VERSION
#define GL_MAJOR_VERSION						0x821B
#endif
#ifndef GL_MINOR_VERSION
#define GL_MINOR_VERSION						0x821C
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW							0x88E8
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW							0x88E0
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM						0x8B8D
#endif
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER							0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER					0x8893
#endif

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

typedef GLuint	( APIENTRYP gcCreateShader_t )( GLenum type );
typedef void	( APIENTRYP gcDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP gcShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP gcCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP gcGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP gcGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP gcCreateProgram_t )( void );
typedef void	( APIENTRYP gcDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP gcAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP gcLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP gcGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP gcGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP gcUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP gcGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP gcUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP gcUniform1ui_t )( GLint location, GLuint v0 );
typedef void	( APIENTRYP gcUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP gcUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP gcUniform4iv_t )( GLint location, GLsizei count, const GLint *value );
typedef void	( APIENTRYP gcGenBuffers_t )( GLsizei n, GLuint *buffers );
typedef void	( APIENTRYP gcDeleteBuffers_t )( GLsizei n, const GLuint *buffers );
typedef void	( APIENTRYP gcBindBuffer_t )( GLenum target, GLuint buffer );
typedef void	( APIENTRYP gcBufferData_t )( GLenum target, ptrdiff_t size, const void *data, GLenum usage );
typedef void	( APIENTRYP gcBufferSubData_t )( GLenum target, ptrdiff_t offset, ptrdiff_t size, const void *data );
typedef void	( APIENTRYP gcBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void	( APIENTRYP gcBindBufferRange_t )( GLenum target, GLuint index, GLuint buffer, ptrdiff_t offset, ptrdiff_t size );
typedef void	( APIENTRYP gcDispatchCompute_t )( GLuint x, GLuint y, GLuint z );
typedef void	( APIENTRYP gcMemoryBarrier_t )( GLbitfield barriers );
typedef void	( APIENTRYP gcDrawElementsIndirect_t )( GLenum mode, GLenum type, const void *indirect );

typedef struct gpuComputeGL_s {
	gcCreateShader_t		CreateShader;
	gcDeleteShader_t		DeleteShader;
	gcShaderSource_t		ShaderSource;
	gcCompileShader_t		CompileShader;
	gcGetShaderiv_t			GetShaderiv;
	gcGetShaderInfoLog_t	GetShaderInfoLog;
	gcCreateProgram_t		CreateProgram;
	gcDeleteProgram_t		DeleteProgram;
	gcAttachShader_t		AttachShader;
	gcLinkProgram_t			LinkProgram;
	gcGetProgramiv_t		GetProgramiv;
	gcGetProgramInfoLog_t	GetProgramInfoLog;
	gcUseProgram_t			UseProgram;
	gcGetUniformLocation_t	GetUniformLocation;
	gcUniform1i_t			Uniform1i;
	gcUniform1ui_t			Uniform1ui;
	gcUniform1f_t			Uniform1f;
	gcUniform4fv_t			Uniform4fv;
	gcUniform4iv_t			Uniform4iv;
	gcGenBuffers_t			GenBuffers;
	gcDeleteBuffers_t		DeleteBuffers;
	gcBindBuffer_t			BindBuffer;
	gcBufferData_t			BufferData;
	gcBufferSubData_t		BufferSubData;
	gcBindBufferBase_t		BindBufferBase;
	gcBindBufferRange_t		BindBufferRange;
	gcDispatchCompute_t		DispatchCompute;
	gcMemoryBarrier_t		MemoryBarrier;
	gcDrawElementsIndirect_t DrawElementsIndirect;
} gpuComputeGL_t;

extern gpuComputeGL_t gcgl;

// a growable GPU buffer (contents are lost when it grows)
typedef struct {
	GLuint	buffer;
	int		size;		// bytes allocated
} gpuComputeBuffer_t;

// true when the context has GL 4.3 compute shaders and the entry points are loaded (checked once per context)
bool	R_GpuCompute_Available( void );
// forgets the entry points of an old context (called from R_InitOpenGL)
void	R_GpuCompute_InitGL( void );
// compiles and links a compute program; "defines" is inserted after the #version line (may be NULL)
GLuint	R_GpuCompute_CreateProgram( const char *name, const char *defines, const char *source );
void	R_GpuCompute_DeleteProgram( GLuint &program );
// makes sure the buffer holds at least "bytes" (grows by 50 %, contents are lost on growth); binds it to target
bool	R_GpuCompute_EnsureBuffer( gpuComputeBuffer_t &buf, GLenum target, int bytes );
void	R_GpuCompute_FreeBuffer( gpuComputeBuffer_t &buf );
// binds [byteOffset, byteOffset + bytes) of a buffer (e.g. a vertex cache block) to an SSBO binding point.
// The start is moved down to the storage buffer offset alignment; wordShift receives the number of
// 32 bit words the data starts after the bound start. Fails for offsets that are not 4 byte aligned.
bool	R_GpuCompute_BindWords( GLuint binding, GLuint buffer, intptr_t byteOffset, int bytes, int &wordShift );
// the program bound before a compute pass, restored afterwards (ARB programs are untouched by glUseProgram)
GLint	R_GpuCompute_CurrentProgram( void );

#endif /* !__TR_GPUCOMPUTE_H__ */
// End of Code Modification - GPU Compute
