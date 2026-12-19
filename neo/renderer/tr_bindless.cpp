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

// Code Modification - Bindless Resources: global bindless texture table (whole file is new).
//
// Why this exists
// ---------------
// idTech 7 renders with a completely bindless pipeline: every texture that is streamed in gets an
// entry in one global descriptor list, and a draw only carries the index of its textures. That is
// what allows many meshes with different materials to be merged into one draw call (see
// tr_drawmerge.cpp), and what a ray tracing or GPU driven path needs to fetch any material texture
// from a shader.
//
// The OpenGL equivalent is GL_ARB_bindless_texture: glGetTextureHandleARB() returns a 64 bit handle
// for a texture object, glMakeTextureHandleResidentARB() makes it usable from shaders, and GLSL can
// turn a handle into a sampler with sampler2D( uvec2 ). This file keeps:
//   * a slot per idImage that has a handle (idImage::bindlessSlot), with a serial number so a stale
//     slot of a purged / reloaded image is never trusted,
//   * a CPU copy of the handle table and a shader storage buffer with the same contents, uploaded
//     lazily (only the slots that changed) before a shader reads it.
//
// Rules that keep the original renderer working
// ---------------------------------------------
// * Creating a handle makes the texture's state immutable (glTexParameter on it is an error). Only
//   file images get a handle (generatorFunction == NULL): the engine re-uploads generated images
//   (cinematics, framebuffer copies, ...) into the same texture object every frame. File images are
//   always uploaded into a new texture object (PurgeImage() + glGenTextures()).
// * idImage::PurgeImage() releases the handle before the texture is deleted.
// * idImageManager::ChangeTextureFilter() purges the images that have a handle instead of changing
//   their parameters, so they reload with the new filter the next time they are bound.
// * r_bindlessTextures 0 (the default) never loads the entry points, never creates the buffer and
//   never makes a handle, so the texture objects stay mutable and the renderer is unchanged.
//   Turning it off at runtime releases every handle (the textures stay immutable until reloaded,
//   which the original code never notices because it doesn't change file image state after upload).

#include "sys/platform.h"
#include "framework/Common.h"

#include "renderer/tr_local.h"

idCVar r_bindlessTextures( "r_bindlessTextures", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"1 = keep a global table of bindless texture handles (GL_ARB_bindless_texture) that merged draws "
	"and other GPU driven paths index instead of binding textures, 0 = original texture binding only" );
idCVar r_bindlessMaxTextures( "r_bindlessMaxTextures", "8192", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"size of the bindless texture table (8 bytes per slot); images that don't fit use the original path",
	256, 65536 );

// GL constants that old headers may not have
#define BL_GL_SHADER_STORAGE_BUFFER		0x90D2
#define BL_GL_STREAM_DRAW				0x88E0
#define BL_GL_DYNAMIC_DRAW				0x88E8

typedef unsigned long long blHandle_t;	// GLuint64

typedef blHandle_t	( APIENTRYP blGetTextureHandle_t )( GLuint texture );
typedef void		( APIENTRYP blMakeTextureHandleResident_t )( blHandle_t handle );
typedef void		( APIENTRYP blMakeTextureHandleNonResident_t )( blHandle_t handle );
typedef void		( APIENTRYP blBindBuffer_t )( GLenum target, GLuint buffer );
typedef void		( APIENTRYP blBindBufferBase_t )( GLenum target, GLuint index, GLuint buffer );
typedef void		( APIENTRYP blGenBuffers_t )( GLsizei n, GLuint *buffers );
typedef void		( APIENTRYP blDeleteBuffers_t )( GLsizei n, const GLuint *buffers );
typedef void		( APIENTRYP blBufferData_t )( GLenum target, GLsizeiptrARB size, const void *data, GLenum usage );
typedef void		( APIENTRYP blBufferSubData_t )( GLenum target, GLintptrARB offset, GLsizeiptrARB size, const void *data );

static struct {
	blGetTextureHandle_t				GetTextureHandle;
	blMakeTextureHandleResident_t		MakeTextureHandleResident;
	blMakeTextureHandleNonResident_t	MakeTextureHandleNonResident;
	blBindBuffer_t						BindBuffer;
	blBindBufferBase_t					BindBufferBase;
	blGenBuffers_t						GenBuffers;
	blDeleteBuffers_t					DeleteBuffers;
	blBufferData_t						BufferData;
	blBufferSubData_t					BufferSubData;
} blgl;

typedef struct {
	blHandle_t		handle;		// 0 = free slot
	GLuint			texnum;		// texture object the handle belongs to
	int				serial;		// matches idImage::bindlessSerial while the image owns the slot
} blSlot_t;

static struct {
	bool				loaded;			// entry points looked up for this context
	bool				supported;
	GLuint				tableBuffer;	// SSBO with one uvec2 per slot
	int					tableSize;		// slots in tableBuffer
	idList<blSlot_t>	slots;
	idList<blHandle_t>	handles;		// CPU copy of tableBuffer
	idList<int>			freeSlots;
	int					dirtyMin, dirtyMax;	// slot range that has to be uploaded, dirtyMin > dirtyMax = clean
	int					nextSerial;
	int					numResident;
	int					numFailed;
} bl;

/*
=================================================================================

Entry points

=================================================================================
*/

static bool BL_HasExtension( const char *name ) {
	// quiet version of R_CheckExtension(), this is asked lazily and shouldn't spam the console
	const char *ext = glConfig.extensions_string;
	if ( !ext ) {
		return false;
	}
	const int len = strlen( name );
	for ( const char *p = strstr( ext, name ); p; p = strstr( p + len, name ) ) {
		// match whole words only, GL_ARB_foo must not match GL_ARB_foo_bar
		if ( ( p == ext || p[-1] == ' ' ) && ( p[len] == ' ' || p[len] == '\0' ) ) {
			return true;
		}
	}
	return false;
}

static void *BL_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define BL_LOAD( member, name, alt ) \
	blgl.member = ( bl##member##_t )BL_GetProc( name, alt ); \
	if ( !blgl.member ) { missing = name; }

static void BL_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &blgl, 0, sizeof( blgl ) );
	bl.loaded = true;
	bl.supported = false;

	if ( !BL_HasExtension( "GL_ARB_bindless_texture" ) ) {
		common->Printf( "Bindless textures unavailable: GL_ARB_bindless_texture is missing\n" );
		return;
	}
	if ( glConfig.glVersion < 4.3f && !BL_HasExtension( "GL_ARB_shader_storage_buffer_object" ) ) {
		common->Printf( "Bindless textures unavailable: shader storage buffers are missing\n" );
		return;
	}

	BL_LOAD( GetTextureHandle, "glGetTextureHandleARB", NULL );
	BL_LOAD( MakeTextureHandleResident, "glMakeTextureHandleResidentARB", NULL );
	BL_LOAD( MakeTextureHandleNonResident, "glMakeTextureHandleNonResidentARB", NULL );
	BL_LOAD( BindBuffer, "glBindBuffer", "glBindBufferARB" );
	BL_LOAD( BindBufferBase, "glBindBufferBase", "glBindBufferBaseEXT" );
	BL_LOAD( GenBuffers, "glGenBuffers", "glGenBuffersARB" );
	BL_LOAD( DeleteBuffers, "glDeleteBuffers", "glDeleteBuffersARB" );
	BL_LOAD( BufferData, "glBufferData", "glBufferDataARB" );
	BL_LOAD( BufferSubData, "glBufferSubData", "glBufferSubDataARB" );

	if ( missing ) {
		common->Printf( "Bindless textures unavailable: missing %s\n", missing );
		return;
	}
	bl.supported = true;
	common->Printf( "Bindless textures available (r_bindlessTextures)\n" );
}

/*
=================================================================================

Table

=================================================================================
*/

static void BL_MarkDirty( int slot ) {
	if ( bl.dirtyMin > bl.dirtyMax ) {
		bl.dirtyMin = bl.dirtyMax = slot;
		return;
	}
	if ( slot < bl.dirtyMin ) {
		bl.dirtyMin = slot;
	}
	if ( slot > bl.dirtyMax ) {
		bl.dirtyMax = slot;
	}
}

static bool BL_CreateTable( void ) {
	if ( bl.tableBuffer ) {
		return true;
	}
	const int size = r_bindlessMaxTextures.GetInteger();

	bl.slots.SetNum( size );
	bl.handles.SetNum( size );
	bl.freeSlots.SetNum( 0 );
	bl.freeSlots.Resize( size );
	for ( int i = 0; i < size; i++ ) {
		bl.slots[i].handle = 0;
		bl.slots[i].texnum = 0;
		bl.slots[i].serial = 0;
		bl.handles[i] = 0;
	}
	// hand out low slots first, the upload range stays small
	for ( int i = size - 1; i >= 0; i-- ) {
		bl.freeSlots.Append( i );
	}

	blgl.GenBuffers( 1, &bl.tableBuffer );
	blgl.BindBuffer( BL_GL_SHADER_STORAGE_BUFFER, bl.tableBuffer );
	// free slots hold zero handles: a shader never reads garbage from the table
	blgl.BufferData( BL_GL_SHADER_STORAGE_BUFFER, size * sizeof( blHandle_t ), bl.handles.Ptr(), BL_GL_DYNAMIC_DRAW );
	blgl.BindBuffer( BL_GL_SHADER_STORAGE_BUFFER, 0 );
	bl.tableSize = size;
	bl.dirtyMin = 1;
	bl.dirtyMax = 0;
	bl.numResident = 0;
	bl.numFailed = 0;
	return true;
}

static void BL_ReleaseSlot( int slot ) {
	blSlot_t &s = bl.slots[slot];
	if ( s.handle ) {
		blgl.MakeTextureHandleNonResident( s.handle );
		bl.numResident--;
	}
	s.handle = 0;
	s.texnum = 0;
	s.serial = 0;
	bl.handles[slot] = 0;
	BL_MarkDirty( slot );
	bl.freeSlots.Append( slot );
}

// releases every handle and the table, images notice through their serial numbers
static void BL_DestroyTable( void ) {
	if ( !bl.tableBuffer ) {
		return;
	}
	for ( int i = 0; i < bl.slots.Num(); i++ ) {
		if ( bl.slots[i].handle ) {
			blgl.MakeTextureHandleNonResident( bl.slots[i].handle );
		}
	}
	blgl.DeleteBuffers( 1, &bl.tableBuffer );
	bl.tableBuffer = 0;
	bl.tableSize = 0;
	bl.slots.Clear();
	bl.handles.Clear();
	bl.freeSlots.Clear();
	bl.numResident = 0;
}

static bool BL_ImageOwnsSlot( const idImage *image ) {
	const int slot = image->bindlessSlot;
	return slot >= 0 && slot < bl.slots.Num() && bl.slots[slot].serial == image->bindlessSerial
		&& bl.slots[slot].handle != 0;
}

/*
=================================================================================

Public interface (see tr_local.h)

=================================================================================
*/

/*
==================
R_Bindless_InitGL

A new GL context: everything of the old one is gone, objects are created on first use.
==================
*/
void R_Bindless_InitGL( void ) {
	bl.loaded = false;
	bl.supported = false;
	bl.tableBuffer = 0;
	bl.tableSize = 0;
	bl.slots.Clear();
	bl.handles.Clear();
	bl.freeSlots.Clear();
	bl.dirtyMin = 1;
	bl.dirtyMax = 0;
	bl.numResident = 0;
	bl.numFailed = 0;
	// keep counting serials across contexts, so an image slot of the old context never matches
	if ( bl.nextSerial <= 0 ) {
		bl.nextSerial = 1;
	}
}

/*
==================
R_Bindless_ShutdownGL
==================
*/
void R_Bindless_ShutdownGL( void ) {
	if ( bl.loaded && bl.supported ) {
		BL_DestroyTable();
	}
	bl.loaded = false;
	bl.supported = false;
}

/*
==================
RB_Bindless_Active

True when r_bindlessTextures is on and the driver supports it. Releases everything when the cvar
was turned off.
==================
*/
bool RB_Bindless_Active( void ) {
	if ( !r_bindlessTextures.GetBool() ) {
		if ( bl.tableBuffer ) {
			BL_DestroyTable();
		}
		return false;
	}
	if ( !bl.loaded ) {
		BL_LoadEntryPoints();
	}
	if ( !bl.supported ) {
		return false;
	}
	if ( r_bindlessMaxTextures.IsModified() ) {
		r_bindlessMaxTextures.ClearModified();
		BL_DestroyTable();
	}
	return BL_CreateTable();
}

/*
==================
RB_Bindless_TextureSlot

Returns the table slot of a loaded 2D file image, creating and making resident its handle the first
time, or -1 when the image can't be used bindless (then the caller uses the original path).
The caller has to make sure the image is loaded (idImage::Bind() does that).
==================
*/
int RB_Bindless_TextureSlot( idImage *image ) {
	if ( !image || !bl.tableBuffer ) {
		return -1;
	}
	if ( image->texnum == idImage::TEXTURE_NOT_LOADED || image->type != TT_2D ) {
		return -1;
	}
	// generated images are re-uploaded into the same texture object, which an immutable
	// (bindless) texture doesn't allow
	if ( image->generatorFunction != NULL ) {
		return -1;
	}
	if ( BL_ImageOwnsSlot( image ) ) {
		if ( bl.slots[image->bindlessSlot].texnum == image->texnum ) {
			return image->bindlessSlot;
		}
		// reloaded into a new texture object without a purge, drop the old handle
		BL_ReleaseSlot( image->bindlessSlot );
	}
	// a stale slot (table recreated) is dropped, the serial is kept until a new one is assigned:
	// the texture object may already be immutable
	image->bindlessSlot = -1;

	// a texture the driver refused once is not asked for again until it is reloaded
	if ( image->bindlessFailedTexnum == image->texnum ) {
		return -1;
	}
	if ( bl.freeSlots.Num() == 0 ) {
		return -1;
	}

	blHandle_t handle = blgl.GetTextureHandle( image->texnum );
	if ( !handle ) {
		image->bindlessFailedTexnum = image->texnum;
		bl.numFailed++;
		return -1;
	}
	blgl.MakeTextureHandleResident( handle );

	const int slot = bl.freeSlots[ bl.freeSlots.Num() - 1 ];
	bl.freeSlots.SetNum( bl.freeSlots.Num() - 1, false );

	blSlot_t &s = bl.slots[slot];
	s.handle = handle;
	s.texnum = image->texnum;
	s.serial = bl.nextSerial++;
	if ( bl.nextSerial <= 0 ) {
		bl.nextSerial = 1;
	}
	bl.handles[slot] = handle;
	BL_MarkDirty( slot );
	bl.numResident++;

	image->bindlessSlot = slot;
	image->bindlessSerial = s.serial;
	return slot;
}

/*
==================
RB_Bindless_ReleaseImage

Called by idImage::PurgeImage() before the texture object is deleted.
==================
*/
void RB_Bindless_ReleaseImage( idImage *image ) {
	if ( bl.tableBuffer && BL_ImageOwnsSlot( image ) ) {
		BL_ReleaseSlot( image->bindlessSlot );
	}
	image->bindlessSlot = -1;
	image->bindlessSerial = 0;
	image->bindlessFailedTexnum = 0;
}

/*
==================
RB_Bindless_ImageIsImmutable

For idImageManager::ChangeTextureFilter(): a texture object stays immutable after it had a handle,
even when the handle was released because r_bindlessTextures was turned off. The serial is only
cleared when the texture object is deleted.
==================
*/
bool RB_Bindless_ImageIsImmutable( const idImage *image ) {
	return image->bindlessSerial != 0;
}

/*
==================
RB_Bindless_BindTable

Uploads the changed slots and binds the table as shader storage buffer `bindingPoint`.
GLSL: layout( std430, binding = N ) readonly buffer BindlessTextures { uvec2 handles[]; };
==================
*/
bool RB_Bindless_BindTable( int bindingPoint ) {
	if ( !bl.tableBuffer ) {
		return false;
	}
	if ( bl.dirtyMin <= bl.dirtyMax ) {
		blgl.BindBuffer( BL_GL_SHADER_STORAGE_BUFFER, bl.tableBuffer );
		blgl.BufferSubData( BL_GL_SHADER_STORAGE_BUFFER, bl.dirtyMin * sizeof( blHandle_t ),
			( bl.dirtyMax - bl.dirtyMin + 1 ) * sizeof( blHandle_t ), bl.handles.Ptr() + bl.dirtyMin );
		blgl.BindBuffer( BL_GL_SHADER_STORAGE_BUFFER, 0 );
		bl.dirtyMin = 1;
		bl.dirtyMax = 0;
	}
	blgl.BindBufferBase( BL_GL_SHADER_STORAGE_BUFFER, bindingPoint, bl.tableBuffer );
	return true;
}

/*
==================
RB_Bindless_NumResident
==================
*/
int RB_Bindless_NumResident( void ) {
	return bl.numResident;
}

// End of Code Modification - Bindless Resources
