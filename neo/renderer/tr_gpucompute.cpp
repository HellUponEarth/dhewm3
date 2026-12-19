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

// Code Modification - GPU Compute: whole file. Shared entry points and helpers of the compute passes
// that move per frame geometry work off the CPU (see tr_gpucompute.h).

#include "sys/platform.h"
#include "framework/Common.h"

#include "renderer/tr_local.h"
#include "renderer/tr_gpucompute.h"

gpuComputeGL_t gcgl;

static struct {
	bool	checked;
	bool	supported;
	int		ssboAlignment;		// GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT
} gc;

/*
==================
R_GpuCompute_InitGL

A new context: entry points and limits are looked up again on the next use.
==================
*/
void R_GpuCompute_InitGL( void ) {
	memset( &gc, 0, sizeof( gc ) );
	memset( &gcgl, 0, sizeof( gcgl ) );
}

#define GC_LOAD( member, name ) \
	gcgl.member = ( gc##member##_t )GLimp_ExtensionPointer( name ); \
	if ( !gcgl.member ) { missing = name; }

/*
==================
R_GpuCompute_Available
==================
*/
bool R_GpuCompute_Available( void ) {
	if ( gc.checked ) {
		return gc.supported;
	}
	if ( !glConfig.isInitialized ) {
		return false;
	}
	gc.checked = true;
	gc.supported = false;

	const char *missing = NULL;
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
	GC_LOAD( Uniform1ui, "glUniform1ui" );
	GC_LOAD( Uniform1f, "glUniform1f" );
	GC_LOAD( Uniform4fv, "glUniform4fv" );
	GC_LOAD( Uniform4iv, "glUniform4iv" );
	GC_LOAD( GenBuffers, "glGenBuffers" );
	GC_LOAD( DeleteBuffers, "glDeleteBuffers" );
	GC_LOAD( BindBuffer, "glBindBuffer" );
	GC_LOAD( BufferData, "glBufferData" );
	GC_LOAD( BufferSubData, "glBufferSubData" );
	GC_LOAD( BindBufferBase, "glBindBufferBase" );
	GC_LOAD( BindBufferRange, "glBindBufferRange" );
	GC_LOAD( DispatchCompute, "glDispatchCompute" );
	GC_LOAD( MemoryBarrier, "glMemoryBarrier" );
	GC_LOAD( DrawElementsIndirect, "glDrawElementsIndirect" );

	GLint major = 0, minor = 0;
	qglGetIntegerv( GL_MAJOR_VERSION, &major );
	qglGetIntegerv( GL_MINOR_VERSION, &minor );
	qglGetError();
	const bool version = major > 4 || ( major == 4 && minor >= 3 );

	GLint computeBlocks = 0;
	GLint alignment = 0;
	if ( version ) {
		qglGetIntegerv( GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, &computeBlocks );
		qglGetIntegerv( GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &alignment );
		qglGetError();
	}

	if ( missing ) {
		common->Printf( "GPU compute: missing GL function %s, compute passes disabled\n", missing );
	} else if ( !version ) {
		common->Printf( "GPU compute: needs OpenGL 4.3, the context is %d.%d; compute passes disabled\n", major, minor );
	} else if ( computeBlocks < 4 ) {
		common->Printf( "GPU compute: only %d storage buffers per compute shader; compute passes disabled\n", computeBlocks );
	} else {
		gc.ssboAlignment = alignment > 0 ? alignment : 256;
		gc.supported = true;
	}
	return gc.supported;
}

/*
==================
R_GpuCompute_CreateProgram
==================
*/
GLuint R_GpuCompute_CreateProgram( const char *name, const char *defines, const char *source ) {
	if ( !R_GpuCompute_Available() ) {
		return 0;
	}
	const char *parts[3] = { "#version 430\n", defines ? defines : "", source };
	GLuint shader = gcgl.CreateShader( GL_COMPUTE_SHADER );
	gcgl.ShaderSource( shader, 3, parts, NULL );
	gcgl.CompileShader( shader );
	GLint ok = 0;
	gcgl.GetShaderiv( shader, GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gcgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "GPU compute: %s failed to compile:\n%s", name, log );
		gcgl.DeleteShader( shader );
		return 0;
	}
	GLuint program = gcgl.CreateProgram();
	gcgl.AttachShader( program, shader );
	gcgl.LinkProgram( program );
	gcgl.DeleteShader( shader );
	gcgl.GetProgramiv( program, GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		gcgl.GetProgramInfoLog( program, sizeof( log ), NULL, log );
		common->Warning( "GPU compute: %s failed to link:\n%s", name, log );
		gcgl.DeleteProgram( program );
		return 0;
	}
	return program;
}

void R_GpuCompute_DeleteProgram( GLuint &program ) {
	if ( program && gcgl.DeleteProgram ) {
		gcgl.DeleteProgram( program );
	}
	program = 0;
}

/*
==================
R_GpuCompute_EnsureBuffer
==================
*/
bool R_GpuCompute_EnsureBuffer( gpuComputeBuffer_t &buf, GLenum target, int bytes ) {
	if ( !R_GpuCompute_Available() ) {
		return false;
	}
	if ( bytes < 16 ) {
		bytes = 16;
	}
	if ( !buf.buffer ) {
		gcgl.GenBuffers( 1, &buf.buffer );
		buf.size = 0;
	}
	gcgl.BindBuffer( target, buf.buffer );
	if ( buf.size < bytes ) {
		const int size = Max( bytes, buf.size + buf.size / 2 );
		gcgl.BufferData( target, size, NULL, GL_DYNAMIC_DRAW );
		buf.size = size;
	}
	return true;
}

void R_GpuCompute_FreeBuffer( gpuComputeBuffer_t &buf ) {
	if ( buf.buffer && gcgl.DeleteBuffers ) {
		gcgl.DeleteBuffers( 1, &buf.buffer );
	}
	buf.buffer = 0;
	buf.size = 0;
}

/*
==================
R_GpuCompute_BindWords

Vertex cache blocks start at arbitrary 4 byte aligned offsets inside their VBO, while storage
buffer bindings must start on GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT. Binding from the
aligned start and passing the remainder in words to the shader avoids copying the data.
==================
*/
bool R_GpuCompute_BindWords( GLuint binding, GLuint buffer, intptr_t byteOffset, int bytes, int &wordShift ) {
	wordShift = 0;
	if ( !buffer || bytes <= 0 || ( byteOffset & 3 ) != 0 || !R_GpuCompute_Available() ) {
		return false;
	}
	const intptr_t start = byteOffset - ( byteOffset % gc.ssboAlignment );
	wordShift = (int)( ( byteOffset - start ) >> 2 );
	gcgl.BindBufferRange( GL_SHADER_STORAGE_BUFFER, binding, buffer, start, (ptrdiff_t)( byteOffset - start ) + bytes );
	return true;
}

GLint R_GpuCompute_CurrentProgram( void ) {
	GLint program = 0;
	qglGetIntegerv( GL_CURRENT_PROGRAM, &program );
	return program;
}

// End of Code Modification - GPU Compute
