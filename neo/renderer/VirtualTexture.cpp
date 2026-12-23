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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Virtual Texturing: whole file is new.
//
// Sparse virtual texturing for lit surfaces, see VirtualTexture.h for the overview.
// Written for this engine from the general technique as described in public talks and papers
// (sparse virtual textures with a page table, physical page cache and a feedback pass); no code
// from other engines was used.

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/JobSystem.h"
#include "framework/miniz/miniz.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"

#include "renderer/VirtualTexture.h"
#include "renderer/Vulkan/vk_public.h"	// Code Modification - Vulkan Renderer Stage 12: VK_IsActive()

/*
=================================================================================

Constants and file format

=================================================================================
*/

static const int	VT_PAGE_SIZE = 128;		// texels of real content per page side
static const int	VT_BORDER = 4;			// texels of neighbour content around each page (bilinear + headroom)
static const int	VT_PADDED = VT_PAGE_SIZE + 2 * VT_BORDER;
static const int	VT_PAGE_BYTES = VT_PADDED * VT_PADDED * 4;
static const int	VT_MAX_PAGES = 1024;	// pages per side at mip 0 (128k x 128k texels)
static const int	VT_MAX_LEVELS = 11;		// log2( VT_MAX_PAGES ) + 1
static const int	VT_MAX_TEXTURES = 15;	// feedback encodes the texture index in 4 bits, 15 = nothing
// Code Modification - Virtual Texturing PBR: fourth layer, a packed ORM map (one texture, glTF channel order)
static const int	VT_NUM_LAYERS = 4;
static const int	VT_LEVEL_NONE = 15;		// page table level for "nothing resident" (never sampled once pinned)
static const int	VT_PIN_MAX_PAGES = 16;	// levels with at most this many pages stay resident
static const int	VT_HASH_SIZE = 16384;	// feedback dedupe table (power of two)

enum {
	VT_LAYER_DIFFUSE,
	VT_LAYER_NORMAL,
	VT_LAYER_SPECULAR,
	VT_LAYER_ORM		// Code Modification - Virtual Texturing PBR: R = ambient occlusion, G = roughness, B = metalness
};
static const char *vtLayerNames[VT_NUM_LAYERS] = { "diffuse", "normal", "specular", "orm" };

// .vt file: header, page directory, zlib compressed RGBA8 pages of VT_PADDED x VT_PADDED texels.
// The directory has, for every page of every level (level 0 first, rows top to bottom),
// an (offset, size) pair per present layer. All integers are little endian.
// Code Modification - Virtual Texturing PBR: version 2 files may have the ORM layer (bit 3 of layerMask);
// files without it are still written as version 1, so older builds keep reading them.
static const int	VT_FILE_VERSION = 1;
static const int	VT_FILE_VERSION_ORM = 2;
typedef struct {
	char	magic[4];		// "DVT1"
	int		version;
	int		pageSize;
	int		border;
	int		pagesWide;		// pages per side at mip 0, power of two
	int		numLevels;		// log2( pagesWide ) + 1
	int		layerMask;		// 1 << VT_LAYER_*
	int		reserved[9];
} vtFileHeader_t;

// one page table texel (GL_RGBA16): physical slot x / y, page x at its level, page y + level * 4096.
// The page coordinates are stored rather than recomputed in the shader, so a page table lookup that
// lands one sub texel across a page edge still addresses its own page (and reads into the border).
typedef struct {
	unsigned short	slotX;
	unsigned short	slotY;
	unsigned short	pageX;
	unsigned short	pageYLevel;
} vtEntry_t;

static ID_INLINE int VT_EntryLevel( const vtEntry_t &e ) {
	return e.pageYLevel >> 12;
}

/*
=================================================================================

Cvars

=================================================================================
*/

idCVar r_virtualTexture( "r_virtualTexture", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Sparse virtual texturing (MegaTexture) for materials with a 'virtualTexture' keyword. 0 keeps the original renderer path and uses the materials' fallback stages" );
idCVar vt_cachePages( "vt_cachePages", "24", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Physical page cache size in pages per side (24 = 576 pages of 128x128, about 42 MB per layer)", 4, 128 );
idCVar vt_maxPagesPerFrame( "vt_maxPagesPerFrame", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Pages streamed in per frame (each page is read, decompressed and uploaded for every layer)", 1, 256 );
idCVar vt_feedbackScale( "vt_feedbackScale", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Feedback buffer size divisor relative to the view (bigger = cheaper, but small surfaces can be missed)", 1, 32 );
idCVar vt_lodBias( "vt_lodBias", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Mip level bias of virtual texture sampling and page requests (negative = sharper, needs more pages)" );
idCVar vt_trilinear( "vt_trilinear", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Blend between two virtual texture mip levels (two page table lookups per sample)" );
idCVar vt_freeze( "vt_freeze", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_CHEAT, "Stop processing the feedback (pages neither load nor get evicted)" );
idCVar vt_showCache( "vt_showCache", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_CHEAT, "Draw a physical cache layer on screen: 1 = diffuse, 2 = normal, 3 = specular, 4 = ORM (occlusion / roughness / metalness)", 0, 4 );
idCVar vt_showLevels( "vt_showLevels", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_CHEAT, "Tint virtual textured surfaces by the mip level of the page they sample" );

/*
=================================================================================

State

=================================================================================
*/

class idVTFile {
public:
	idStr			name;
	idFile *		file;
	int				index;					// in vt.textures, written into the feedback
	vtFileHeader_t	header;
	int				layerIndex[VT_NUM_LAYERS];	// position in the directory record, -1 = absent
	int				numLayers;
	unsigned int *	dir;					// totalPages * numLayers * ( offset, size )
	int				levelPages[VT_MAX_LEVELS];	// pages per side
	int				levelFirst[VT_MAX_LEVELS];	// first page of the level in the flat arrays
	int				totalPages;
	vtEntry_t *		table;					// CPU copy of the page table, all levels
	short *			slotOf;					// resident slot per page, -1 = not resident
	int				dirty[VT_MAX_LEVELS][4];	// x1, y1, x2, y2 of the changed texels, x1 > x2 = clean

	idVTFile() : file( NULL ), index( -1 ), numLayers( 0 ), dir( NULL ), totalPages( 0 ),
		table( NULL ), slotOf( NULL ) {}
	~idVTFile() {
		if ( file ) {
			fileSystem->CloseFile( file );
		}
		Mem_Free( dir );
		Mem_Free( table );
		Mem_Free( slotOf );
	}
	int		PageIndex( int level, int x, int y ) const { return levelFirst[level] + y * levelPages[level] + x; }
};

typedef struct {
	int		vt;			// -1 = free
	int		level;
	int		x, y;
	int		lastUsed;
	bool	pinned;
} vtSlot_t;

typedef struct {
	unsigned int	key;
	int				count;
} vtRequest_t;

// page being streamed in: read on the main thread, decompressed by the job system
typedef struct {
	idVTFile *		vtf;
	int				level, x, y;
	int				slot;
	byte *			compressed[VT_NUM_LAYERS];
	int				compressedSize[VT_NUM_LAYERS];
	byte *			pixels[VT_NUM_LAYERS];
	bool			ok;
} vtLoad_t;

// Code Modification - Vulkan Renderer Stage 12: the GL programs, feedback target and readback buffers
// are gone; the Vulkan renderer samples the cache and writes the feedback in its material pass
static struct vtState_t {
	bool		entryPointsLoaded;		// initialised since the last vid_restart
	bool		supported;
	bool		failed;					// resources could not be created; retried after vid_restart
	bool		allocated;
// End of Code Modification - Vulkan Renderer Stage 12

	// physical cache
	GLuint		cacheTex[VT_NUM_LAYERS];
	int			cachePagesPerSide;
	int			cacheSize;				// texels per side
	vtSlot_t *	slots;
	int			numSlots;
	idList<int>	freeSlots;

	idVTFile *	textures[VT_MAX_TEXTURES];
	idStrList	failedNames;			// not retried every frame

	int			frame;					// increments per processed feedback
	int			lastFeedbackFrame;		// backEnd.frameCount of the last feedback pass

	// feedback analysis scratch
	unsigned int *	hashKeys;
	int *			hashStamp;
	int				hashGeneration;
	idList<vtRequest_t>	missing;

	// streaming scratch
	vtLoad_t		loads[256];
	byte *			loadBuffer;			// decompressed pixels for all loads of a frame
	int				loadBufferSize;

	// stats (vt_info)
	int			statLoaded;
	int			statEvicted;
	int			statCacheFull;
	int			statRequested;
} vt;


// Code Modification - Vulkan Renderer Stage 12: the cache layers still go through the GL texture emulation
#define VT_GL_TEXTURE_MAX_LEVEL			0x813D
#define VT_GL_UNPACK_ALIGNMENT			0x0CF5
// End of Code Modification - Vulkan Renderer Stage 12

// binds a raw GL texture and invalidates the engine's binding cache for that unit
static void VT_BindTexture( int unit, GLuint tex ) {
	backEnd.glState.currenttmu = unit;
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
}

/*
=================================================================================

Page cache

=================================================================================
*/

static void VT_FreeTexture( int i );

// frees every GL object and all loaded virtual textures; the next active frame reallocates
static void VT_FreeAll( void ) {
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		VT_FreeTexture( i );
	}
	vt.failedNames.Clear();

	if ( !vt.entryPointsLoaded || !vt.supported ) {
		return;
	}

	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		if ( vt.cacheTex[i] ) {
			qglDeleteTextures( 1, &vt.cacheTex[i] );
			vt.cacheTex[i] = 0;
		}
	}

	Mem_Free( vt.slots );
	vt.slots = NULL;
	vt.numSlots = 0;
	vt.freeSlots.Clear();
	vt.missing.Clear();
	Mem_Free( vt.hashKeys );
	vt.hashKeys = NULL;
	Mem_Free( vt.hashStamp );
	vt.hashStamp = NULL;
	Mem_Free( vt.loadBuffer );
	vt.loadBuffer = NULL;
	vt.loadBufferSize = 0;
	vt.allocated = false;
}

static bool VT_Allocate( void ) {
	// Code Modification - Vulkan Renderer Stage 12: the Vulkan renderer samples the cache in its material
	// pass; every GPU it runs on supports 16384 texels per side
	const int maxTextureSize = 16384;
	// End of Code Modification - Vulkan Renderer Stage 12

	// the cache size is limited by the maximum texture size and the 8 bit slot coordinates
	int pagesPerSide = vt_cachePages.GetInteger();
	pagesPerSide = Min( pagesPerSide, maxTextureSize / VT_PADDED );	// Code Modification - Vulkan Renderer Stage 12
	pagesPerSide = Min( pagesPerSide, 255 );
	pagesPerSide = Max( pagesPerSide, 2 );
	vt.cachePagesPerSide = pagesPerSide;
	vt.cacheSize = pagesPerSide * VT_PADDED;
	vt.numSlots = pagesPerSide * pagesPerSide;
	vt.slots = (vtSlot_t *)Mem_Alloc( vt.numSlots * sizeof( vtSlot_t ) );
	vt.freeSlots.SetNum( 0, false );
	vt.freeSlots.Resize( vt.numSlots );
	for ( int i = vt.numSlots - 1; i >= 0; i-- ) {
		vt.slots[i].vt = -1;
		vt.slots[i].lastUsed = -1;
		vt.slots[i].pinned = false;
		vt.freeSlots.Append( i );
	}
	// the layer textures are created when the first virtual texture that has the layer loads
	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		vt.cacheTex[i] = 0;
	}

	vt.hashKeys = (unsigned int *)Mem_Alloc( VT_HASH_SIZE * sizeof( unsigned int ) );
	vt.hashStamp = (int *)Mem_ClearedAlloc( VT_HASH_SIZE * sizeof( int ) );
	vt.hashGeneration = 0;

	vt.loadBufferSize = 0;
	vt.loadBuffer = NULL;
	vt.frame = 1;
	vt.lastFeedbackFrame = -1;
	vt.allocated = true;

	vt_cachePages.ClearModified();
	common->Printf( "Virtual texturing: %dx%d page cache (%d pages, %d x %d texels per layer)\n",
		pagesPerSide, pagesPerSide, vt.numSlots, vt.cacheSize, vt.cacheSize );
	return true;
}

static bool VT_EnsureLayerTexture( int layer ) {
	if ( vt.cacheTex[layer] ) {
		return true;
	}
	qglGetError();
	GLuint tex;
	qglGenTextures( 1, &tex );
	VT_BindTexture( 0, tex );
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, vt.cacheSize, vt.cacheSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, VT_GL_TEXTURE_MAX_LEVEL, 0 );
	VT_BindTexture( 0, 0 );
	if ( qglGetError() != GL_NO_ERROR ) {
		qglDeleteTextures( 1, &tex );
		common->Warning( "Virtual texturing: could not allocate the %s page cache (%d x %d), lower vt_cachePages", vtLayerNames[layer], vt.cacheSize, vt.cacheSize );
		return false;
	}
	vt.cacheTex[layer] = tex;
	return true;
}

/*
=================================================================================

Page table maintenance

=================================================================================
*/

static void VT_MarkDirty( idVTFile *vtf, int level, int x1, int y1, int x2, int y2 ) {
	int *d = vtf->dirty[level];
	if ( d[0] > d[2] ) {
		d[0] = x1; d[1] = y1; d[2] = x2; d[3] = y2;
	} else {
		d[0] = Min( d[0], x1 ); d[1] = Min( d[1], y1 );
		d[2] = Max( d[2], x2 ); d[3] = Max( d[3], y2 );
	}
}

// page (level, x, y) became resident in slot: every texel in its footprint that currently points to
// a coarser page (or nothing) now points to it
static void VT_TableInsert( idVTFile *vtf, int level, int x, int y, int slot ) {
	vtEntry_t e;
	e.slotX = (unsigned short)( slot % vt.cachePagesPerSide );
	e.slotY = (unsigned short)( slot / vt.cachePagesPerSide );
	e.pageX = (unsigned short)x;
	e.pageYLevel = (unsigned short)( y | ( level << 12 ) );

	for ( int l = level; l >= 0; l-- ) {
		const int s = level - l;
		const int x1 = x << s, y1 = y << s;
		const int x2 = ( ( x + 1 ) << s ) - 1, y2 = ( ( y + 1 ) << s ) - 1;
		const int w = vtf->levelPages[l];
		vtEntry_t *row = vtf->table + vtf->levelFirst[l];
		for ( int yy = y1; yy <= y2; yy++ ) {
			for ( int xx = x1; xx <= x2; xx++ ) {
				vtEntry_t &t = row[yy * w + xx];
				if ( VT_EntryLevel( t ) > level ) {
					t = e;
				}
			}
		}
		VT_MarkDirty( vtf, l, x1, y1, x2, y2 );
	}
}

// page (level, x, y) left the cache: texels that pointed to it fall back to whatever covers the parent
static void VT_TableRemove( idVTFile *vtf, int level, int x, int y ) {
	vtEntry_t fallback;
	if ( level + 1 < vtf->header.numLevels ) {
		fallback = vtf->table[vtf->PageIndex( level + 1, x >> 1, y >> 1 )];
	} else {
		fallback.slotX = fallback.slotY = fallback.pageX = 0;
		fallback.pageYLevel = (unsigned short)( VT_LEVEL_NONE << 12 );
	}

	for ( int l = level; l >= 0; l-- ) {
		const int s = level - l;
		const int x1 = x << s, y1 = y << s;
		const int x2 = ( ( x + 1 ) << s ) - 1, y2 = ( ( y + 1 ) << s ) - 1;
		const int w = vtf->levelPages[l];
		vtEntry_t *row = vtf->table + vtf->levelFirst[l];
		for ( int yy = y1; yy <= y2; yy++ ) {
			for ( int xx = x1; xx <= x2; xx++ ) {
				vtEntry_t &t = row[yy * w + xx];
				if ( VT_EntryLevel( t ) == level ) {
					t = fallback;
				}
			}
		}
		VT_MarkDirty( vtf, l, x1, y1, x2, y2 );
	}
}

static void VT_UploadTable( idVTFile *vtf, bool all ) {
	// Code Modification - Vulkan Renderer Stage 12: the changed rows go into the Vulkan page table buffer
	for ( int l = 0; l < vtf->header.numLevels; l++ ) {
		int *d = vtf->dirty[l];
		const int w = vtf->levelPages[l];
		if ( all ) {
			d[0] = 0; d[1] = 0; d[2] = w - 1; d[3] = w - 1;
		}
		if ( d[0] > d[2] ) {
			continue;
		}
		const int first = vtf->levelFirst[l] + d[1] * w;
		VK_VT_WriteTable( vtf->index, first, ( d[3] - d[1] + 1 ) * w, vtf->table + first );
		d[0] = 1; d[2] = 0;	// clean
	}
	// End of Code Modification - Vulkan Renderer Stage 12
}

/*
=================================================================================

Streaming

=================================================================================
*/

static void VT_EvictSlot( int slot ) {
	vtSlot_t &s = vt.slots[slot];
	if ( s.vt < 0 ) {
		return;
	}
	idVTFile *vtf = vt.textures[s.vt];
	if ( vtf ) {
		vtf->slotOf[vtf->PageIndex( s.level, s.x, s.y )] = -1;
		VT_TableRemove( vtf, s.level, s.x, s.y );
	}
	s.vt = -1;
	s.pinned = false;
	vt.statEvicted++;
}

// a free slot, or the least recently used one that wasn't needed by the latest feedback
static int VT_AllocSlot( void ) {
	if ( vt.freeSlots.Num() ) {
		int slot = vt.freeSlots[vt.freeSlots.Num() - 1];
		vt.freeSlots.RemoveIndex( vt.freeSlots.Num() - 1 );
		return slot;
	}
	int best = -1;
	int bestUsed = vt.frame;
	for ( int i = 0; i < vt.numSlots; i++ ) {
		const vtSlot_t &s = vt.slots[i];
		if ( s.pinned || s.lastUsed >= bestUsed ) {
			continue;
		}
		best = i;
		bestUsed = s.lastUsed;
	}
	if ( best >= 0 ) {
		VT_EvictSlot( best );
	}
	return best;
}

// reads the compressed layers of a page (main thread, the file system isn't thread safe)
static bool VT_ReadPage( vtLoad_t &ld ) {
	idVTFile *vtf = ld.vtf;
	const int page = vtf->PageIndex( ld.level, ld.x, ld.y );
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		ld.compressed[l] = NULL;
		ld.compressedSize[l] = 0;
		if ( vtf->layerIndex[l] < 0 ) {
			continue;
		}
		const unsigned int *rec = vtf->dir + ( page * vtf->numLayers + vtf->layerIndex[l] ) * 2;
		const int offset = (int)rec[0];
		const int size = (int)rec[1];
		if ( size <= 0 || size > VT_PAGE_BYTES * 2 ) {
			return false;
		}
		ld.compressed[l] = (byte *)Mem_Alloc( size );
		ld.compressedSize[l] = size;
		if ( vtf->file->Seek( offset, FS_SEEK_SET ) != 0 || vtf->file->Read( ld.compressed[l], size ) != size ) {
			return false;
		}
	}
	return true;
}

// job: decompress the pages (no allocation, no engine calls)
static void VT_DecompressJob( void *data, int begin, int end ) {
	vtLoad_t *loads = (vtLoad_t *)data;
	for ( int i = begin; i < end; i++ ) {
		vtLoad_t &ld = loads[i];
		if ( !ld.ok ) {
			continue;
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			if ( !ld.compressed[l] ) {
				continue;
			}
			mz_ulong len = VT_PAGE_BYTES;
			if ( mz_uncompress( ld.pixels[l], &len, ld.compressed[l], (mz_ulong)ld.compressedSize[l] ) != MZ_OK || len != (mz_ulong)VT_PAGE_BYTES ) {
				ld.ok = false;
				break;
			}
		}
	}
}

static void VT_UploadPage( const vtLoad_t &ld ) {
	const int sx = ( ld.slot % vt.cachePagesPerSide ) * VT_PADDED;
	const int sy = ( ld.slot / vt.cachePagesPerSide ) * VT_PADDED;
	qglPixelStorei( VT_GL_UNPACK_ALIGNMENT, 4 );
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( !ld.compressed[l] || !vt.cacheTex[l] ) {
			continue;
		}
		VT_BindTexture( 0, vt.cacheTex[l] );
		qglTexSubImage2D( GL_TEXTURE_2D, 0, sx, sy, VT_PADDED, VT_PADDED, GL_RGBA, GL_UNSIGNED_BYTE, ld.pixels[l] );
	}
	VT_BindTexture( 0, 0 );
}

// streams in a batch of pages: read (main thread), decompress (jobs), upload + page table (main thread)
static int VT_LoadPages( idVTFile **vtfs, const int *levels, const int *xs, const int *ys, int count, bool pin ) {
	count = Min( count, (int)( sizeof( vt.loads ) / sizeof( vt.loads[0] ) ) );
	if ( count <= 0 ) {
		return 0;
	}

	const int needed = count * VT_NUM_LAYERS * VT_PAGE_BYTES;
	if ( vt.loadBufferSize < needed ) {
		Mem_Free( vt.loadBuffer );
		vt.loadBuffer = (byte *)Mem_Alloc( needed );
		vt.loadBufferSize = needed;
	}

	int numLoads = 0;
	for ( int i = 0; i < count; i++ ) {
		vtLoad_t &ld = vt.loads[numLoads];
		ld.vtf = vtfs[i];
		ld.level = levels[i];
		ld.x = xs[i];
		ld.y = ys[i];
		ld.slot = VT_AllocSlot();
		if ( ld.slot < 0 ) {
			vt.statCacheFull++;
			break;	// everything in the cache is needed right now
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			ld.pixels[l] = vt.loadBuffer + ( numLoads * VT_NUM_LAYERS + l ) * VT_PAGE_BYTES;
		}
		ld.ok = VT_ReadPage( ld );
		numLoads++;
	}

	jobSystem->ParallelFor( "vtDecompress", VT_DecompressJob, vt.loads, numLoads, 1 );

	int loaded = 0;
	for ( int i = 0; i < numLoads; i++ ) {
		vtLoad_t &ld = vt.loads[i];
		if ( ld.ok ) {
			VT_UploadPage( ld );
			vtSlot_t &s = vt.slots[ld.slot];
			s.vt = ld.vtf->index;
			s.level = ld.level;
			s.x = ld.x;
			s.y = ld.y;
			s.lastUsed = vt.frame;
			s.pinned = pin;
			ld.vtf->slotOf[ld.vtf->PageIndex( ld.level, ld.x, ld.y )] = (short)ld.slot;
			VT_TableInsert( ld.vtf, ld.level, ld.x, ld.y, ld.slot );
			loaded++;
			vt.statLoaded++;
		} else {
			common->Warning( "Virtual texturing: bad page %d/%d/%d in '%s'", ld.level, ld.x, ld.y, ld.vtf->name.c_str() );
			vt.freeSlots.Append( ld.slot );
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			Mem_Free( ld.compressed[l] );
			ld.compressed[l] = NULL;
		}
	}
	return loaded;
}

/*
=================================================================================

Virtual texture files

=================================================================================
*/

static void VT_FreeTexture( int i ) {
	idVTFile *vtf = vt.textures[i];
	if ( !vtf ) {
		return;
	}
	if ( vt.slots ) {
		for ( int s = 0; s < vt.numSlots; s++ ) {
			if ( vt.slots[s].vt == i ) {
				vt.slots[s].vt = -1;
				vt.slots[s].pinned = false;
				vt.freeSlots.Append( s );
			}
		}
	}
	VK_VT_FreeTable( i );	// Code Modification - Vulkan Renderer Stage 12
	delete vtf;
	vt.textures[i] = NULL;
}

static idStr VT_FileName( const char *name ) {
	idStr fileName = name;
	fileName.BackSlashesToSlashes();
	fileName.SetFileExtension( "vt" );
	return fileName;
}

static bool VT_ReadHeader( idFile *f, vtFileHeader_t &h, const char *fileName ) {
	if ( f->Read( &h, sizeof( h ) ) != sizeof( h ) || memcmp( h.magic, "DVT1", 4 ) != 0 ) {
		common->Warning( "Virtual texturing: '%s' is not a virtual texture", fileName );
		return false;
	}
	h.version = LittleInt( h.version );
	h.pageSize = LittleInt( h.pageSize );
	h.border = LittleInt( h.border );
	h.pagesWide = LittleInt( h.pagesWide );
	h.numLevels = LittleInt( h.numLevels );
	h.layerMask = LittleInt( h.layerMask );
	// Code Modification - Virtual Texturing PBR: version 1 (no ORM layer) and version 2
	if ( ( h.version != VT_FILE_VERSION && h.version != VT_FILE_VERSION_ORM ) || h.pageSize != VT_PAGE_SIZE || h.border != VT_BORDER
		|| ( h.version == VT_FILE_VERSION && ( h.layerMask & ( 1 << VT_LAYER_ORM ) ) ) ) {
		common->Warning( "Virtual texturing: '%s' has an unsupported version / page layout", fileName );
		return false;
	}
	if ( h.pagesWide < 1 || h.pagesWide > VT_MAX_PAGES || ( h.pagesWide & ( h.pagesWide - 1 ) ) != 0
		|| h.numLevels != idMath::ILog2( h.pagesWide ) + 1 || ( h.layerMask & 15 ) == 0 || ( h.layerMask & ~15 ) != 0 ) {
		common->Warning( "Virtual texturing: '%s' has a corrupt header", fileName );
		return false;
	}
	return true;
}

static idVTFile *VT_LoadTexture( const char *name ) {
	int index = -1;
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		if ( !vt.textures[i] ) {
			index = i;
			break;
		}
	}
	if ( index < 0 ) {
		common->Warning( "Virtual texturing: more than %d virtual textures in use, '%s' not loaded (vt_purge frees them)", VT_MAX_TEXTURES, name );
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	idStr fileName = VT_FileName( name );
	idFile *f = fileSystem->OpenFileRead( fileName.c_str() );
	if ( !f ) {
		common->Warning( "Virtual texturing: couldn't open '%s'", fileName.c_str() );
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	idVTFile *vtf = new idVTFile;
	vtf->name = name;
	vtf->file = f;
	vtf->index = index;
	if ( !VT_ReadHeader( f, vtf->header, fileName.c_str() ) ) {
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	vtf->numLayers = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		vtf->layerIndex[l] = ( vtf->header.layerMask & ( 1 << l ) ) ? vtf->numLayers++ : -1;
	}
	vtf->totalPages = 0;
	for ( int l = 0; l < vtf->header.numLevels; l++ ) {
		vtf->levelPages[l] = vtf->header.pagesWide >> l;
		vtf->levelFirst[l] = vtf->totalPages;
		vtf->totalPages += vtf->levelPages[l] * vtf->levelPages[l];
		vtf->dirty[l][0] = 1;
		vtf->dirty[l][2] = 0;
	}

	const int dirInts = vtf->totalPages * vtf->numLayers * 2;
	vtf->dir = (unsigned int *)Mem_Alloc( dirInts * sizeof( unsigned int ) );
	if ( f->Read( vtf->dir, dirInts * sizeof( unsigned int ) ) != (int)( dirInts * sizeof( unsigned int ) ) ) {
		common->Warning( "Virtual texturing: '%s' is truncated", fileName.c_str() );
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}
	for ( int i = 0; i < dirInts; i++ ) {
		vtf->dir[i] = (unsigned int)LittleInt( (int)vtf->dir[i] );
	}

	vtf->table = (vtEntry_t *)Mem_Alloc( vtf->totalPages * sizeof( vtEntry_t ) );
	vtf->slotOf = (short *)Mem_Alloc( vtf->totalPages * sizeof( short ) );
	for ( int i = 0; i < vtf->totalPages; i++ ) {
		vtf->table[i].slotX = vtf->table[i].slotY = vtf->table[i].pageX = 0;
		vtf->table[i].pageYLevel = (unsigned short)( VT_LEVEL_NONE << 12 );
		vtf->slotOf[i] = -1;
	}

	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( vtf->layerIndex[l] >= 0 && !VT_EnsureLayerTexture( l ) ) {
			delete vtf;
			vt.failedNames.AddUnique( name );
			return NULL;
		}
	}

	// Code Modification - Vulkan Renderer Stage 12: a region of the Vulkan page table buffer
	if ( !VK_VT_CreateTable( index, vtf->totalPages ) ) {
		common->Warning( "Virtual texturing: could not create the page table of '%s'", fileName.c_str() );
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}
	// End of Code Modification - Vulkan Renderer Stage 12

	vt.textures[index] = vtf;

	// the coarse levels stay resident, so there is always something to fall back to
	idList<idVTFile *> pv;
	idList<int> pl, px, py;
	for ( int l = vtf->header.numLevels - 1; l >= 0; l-- ) {
		const int n = vtf->levelPages[l];
		if ( n * n > VT_PIN_MAX_PAGES ) {
			break;
		}
		for ( int y = 0; y < n; y++ ) {
			for ( int x = 0; x < n; x++ ) {
				pv.Append( vtf ); pl.Append( l ); px.Append( x ); py.Append( y );
			}
		}
	}
	const int pinned = VT_LoadPages( pv.Ptr(), pl.Ptr(), px.Ptr(), py.Ptr(), pv.Num(), true );
	VT_UploadTable( vtf, true );

	common->Printf( "Virtual texturing: loaded '%s' (%d x %d texels, %d levels, layers:%s%s%s, %d pages pinned)\n",
		fileName.c_str(), vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.numLevels,
		vtf->layerIndex[0] >= 0 ? " diffuse" : "", vtf->layerIndex[1] >= 0 ? " normal" : "", vtf->layerIndex[2] >= 0 ? " specular" : "",
		pinned );
	return vtf;
}

// the loaded virtual texture of a material, loading it on first use
static idVTFile *VT_ForMaterial( const idMaterial *material ) {
	const char *name = material->GetVirtualTexture();
	if ( !name ) {
		return NULL;
	}
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		if ( vt.textures[i] && !vt.textures[i]->name.Icmp( name ) ) {
			return vt.textures[i];
		}
	}
	if ( vt.failedNames.FindIndex( name ) >= 0 ) {
		return NULL;
	}
	return VT_LoadTexture( name );
}

/*
=================================================================================

Activation

=================================================================================
*/

/*
==================
RB_VirtualTexture_Active
==================
*/
bool RB_VirtualTexture_Active( void ) {
	if ( !r_virtualTexture.GetBool() ) {
		if ( vt.allocated ) {
			// switching off releases everything, the original path costs nothing again
			VT_FreeAll();
		}
		return false;
	}
	if ( !vt.entryPointsLoaded ) {
		// Code Modification - Vulkan Renderer Stage 12: no entry points to load (the cache layers go
		// through the GL texture emulation, the page tables and feedback are the Vulkan renderer's own)
		vt.entryPointsLoaded = true;
		vt.supported = VK_IsActive();
		// End of Code Modification - Vulkan Renderer Stage 12
	}
	if ( !vt.supported || vt.failed ) {
		return false;
	}
	if ( vt.allocated && vt_cachePages.IsModified() ) {
		VT_FreeAll();
	}
	if ( !vt.allocated ) {
		if ( !VT_Allocate() ) {
			VT_FreeAll();
			vt.failed = true;
			common->Warning( "Virtual texturing disabled until vid_restart" );
			return false;
		}
	}
	return true;
}

/*
=================================================================================

Vulkan renderer interface

=================================================================================
*/

static void VT_AnalyzeFeedback( const byte *pixels, int w, int h );	// Code Modification - Vulkan Renderer Stage 12

// Code Modification - Vulkan Renderer Stage 12: virtual texturing for the Vulkan renderer (see VirtualTexture.h)
bool R_VirtualTexture_VkSurface( const idMaterial *material, vtVkSurface_t *out ) {
	if ( !material || !material->GetVirtualTexture() || !RB_VirtualTexture_Active() ) {
		return false;
	}
	const idVTFile *vtf = VT_ForMaterial( material );
	if ( !vtf ) {
		return false;
	}
	out->index = vtf->index;
	out->pagesWide = vtf->header.pagesWide;
	out->numLevels = vtf->header.numLevels;
	out->layerMask = 0;
	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		if ( vtf->layerIndex[i] >= 0 ) {
			out->layerMask |= 1 << i;
		}
	}
	return true;
}

void R_VirtualTexture_VkParms( float cache[4], unsigned int cacheTextures[4], float *lodBias, bool *showLevels ) {
	const float size = (float)Max( vt.cacheSize, 1 );
	cache[0] = (float)VT_PADDED / size;
	cache[1] = (float)VT_BORDER / size;
	cache[2] = (float)VT_PAGE_SIZE / size;
	cache[3] = vt_trilinear.GetBool() ? 1.0f : 0.0f;
	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		cacheTextures[i] = vt.allocated ? vt.cacheTex[i] : 0;
	}
	*lodBias = vt_lodBias.GetFloat();
	*showLevels = vt_showLevels.GetBool();
}

int R_VirtualTexture_VkFeedbackScale( void ) {
	return vt_feedbackScale.GetInteger();
}

void R_VirtualTexture_VkFeedback( const unsigned char *pixels, int w, int h ) {
	if ( !vt.allocated || vt_freeze.GetBool() ) {
		return;
	}
	VT_AnalyzeFeedback( pixels, w, h );
	for ( int t = 0; t < VT_MAX_TEXTURES; t++ ) {
		if ( vt.textures[t] ) {
			VT_UploadTable( vt.textures[t], false );
		}
	}
}
// End of Code Modification - Vulkan Renderer Stage 12

static void VT_Touch( int slot ) {
	if ( slot >= 0 && slot < vt.numSlots ) {
		vt.slots[slot].lastUsed = vt.frame;
	}
}

// one page request out of the feedback (deduplicated); returns false if it was seen this frame
static bool VT_HashInsert( unsigned int key ) {
	unsigned int h = ( key * 2654435761u ) & ( VT_HASH_SIZE - 1 );
	for ( int probe = 0; probe < 64; probe++ ) {
		const int i = ( h + probe ) & ( VT_HASH_SIZE - 1 );
		if ( vt.hashStamp[i] != vt.hashGeneration ) {
			vt.hashStamp[i] = vt.hashGeneration;
			vt.hashKeys[i] = key;
			return true;
		}
		if ( vt.hashKeys[i] == key ) {
			return false;
		}
	}
	return false;	// table overloaded this frame, drop the request (it comes again next frame)
}

static ID_INLINE unsigned int VT_Key( int index, int level, int x, int y ) {
	return ( (unsigned int)index << 28 ) | ( (unsigned int)level << 24 ) | ( (unsigned int)y << 12 ) | (unsigned int)x;
}

static void VT_Request( int index, int level, int x, int y ) {
	idVTFile *vtf = vt.textures[index];
	if ( !vtf || level >= vtf->header.numLevels ) {
		return;
	}
	const int n = vtf->levelPages[level];
	if ( x >= n || y >= n ) {
		return;
	}
	if ( !VT_HashInsert( VT_Key( index, level, x, y ) ) ) {
		return;
	}
	vt.statRequested++;

	const int page = vtf->PageIndex( level, x, y );
	if ( vtf->slotOf[page] >= 0 ) {
		VT_Touch( vtf->slotOf[page] );
	} else {
		// keep the page that is drawn instead alive until this one arrives
		const vtEntry_t &e = vtf->table[page];
		if ( VT_EntryLevel( e ) != VT_LEVEL_NONE ) {
			VT_Touch( e.slotY * vt.cachePagesPerSide + e.slotX );
		}
		vtRequest_t r;
		r.key = VT_Key( index, level, x, y );
		r.count = level;	// coarse pages first: they improve the most pixels
		vt.missing.Append( r );
	}

	// the trilinear blend also samples the next coarser level
	if ( level + 1 < vtf->header.numLevels ) {
		VT_Request( index, level + 1, x >> 1, y >> 1 );
	}
}

static int VT_SortMissing( const void *a, const void *b ) {
	return ( (const vtRequest_t *)b )->count - ( (const vtRequest_t *)a )->count;
}

static void VT_AnalyzeFeedback( const byte *pixels, int w, int h ) {
	vt.frame++;
	vt.hashGeneration++;
	vt.missing.SetNum( 0, false );

	const int count = w * h;
	unsigned int lastPixel = 0xffffffff;
	for ( int i = 0; i < count; i++ ) {
		const byte *p = pixels + i * 4;
		if ( p[3] == 255 ) {
			continue;
		}
		// neighbouring pixels usually want the same page
		const unsigned int packed = p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (unsigned int)p[3] << 24 );
		if ( packed == lastPixel ) {
			continue;
		}
		lastPixel = packed;
		const int index = p[3] >> 4;
		const int level = p[3] & 15;
		const int x = p[0] | ( ( p[2] & 15 ) << 8 );
		const int y = p[1] | ( ( p[2] >> 4 ) << 8 );
		if ( index < VT_MAX_TEXTURES ) {
			VT_Request( index, level, x, y );
		}
	}

	if ( !vt.missing.Num() ) {
		return;
	}
	qsort( vt.missing.Ptr(), vt.missing.Num(), sizeof( vtRequest_t ), VT_SortMissing );

	idVTFile *vtfs[256];
	int levels[256], xs[256], ys[256];
	const int count2 = Min( Min( vt.missing.Num(), vt_maxPagesPerFrame.GetInteger() ), 256 );
	for ( int i = 0; i < count2; i++ ) {
		const unsigned int key = vt.missing[i].key;
		vtfs[i] = vt.textures[key >> 28];
		levels[i] = ( key >> 24 ) & 15;
		ys[i] = ( key >> 12 ) & 4095;
		xs[i] = key & 4095;
	}
	VT_LoadPages( vtfs, levels, xs, ys, count2, false );
}

/*
=================================================================================

Lifetime

=================================================================================
*/

/*
==================
R_VirtualTexture_InitGL
==================
*/
void R_VirtualTexture_InitGL( void ) {
	// entry points are looked up on first use, so r_virtualTexture 0 never touches GL here
	vt.entryPointsLoaded = false;
	vt.supported = false;
	vt.failed = false;
}

/*
==================
R_VirtualTexture_ShutdownGL
==================
*/
void R_VirtualTexture_ShutdownGL( void ) {
	if ( vt.allocated || vt.entryPointsLoaded ) {
		VT_FreeAll();
	}
	vt.entryPointsLoaded = false;
	vt.supported = false;
	vt.failed = false;
}

/*
=================================================================================

Building virtual textures

=================================================================================
*/

typedef struct {
	idFile *		file;
	unsigned int *	dir;
	int				numLayers;
	int				pagesWide;
	int				numLevels;
	int				levelFirst[VT_MAX_LEVELS];
	byte *			page;
	byte *			compressed;
	mz_ulong		compressedMax;
	bool			ok;
} vtBuilder_t;

// compresses and appends one page, records it in the directory
static void VT_BuildWritePage( vtBuilder_t &b, int layerSlot, int level, int px, int py ) {
	if ( !b.ok ) {
		return;
	}
	mz_ulong len = b.compressedMax;
	if ( mz_compress2( b.compressed, &len, b.page, VT_PAGE_BYTES, 5 ) != MZ_OK ) {
		common->Warning( "vt_build: compression failed" );
		b.ok = false;
		return;
	}
	const int offset = b.file->Tell();
	if ( offset < 0 || (unsigned int)offset + (unsigned int)len > 0x7fffffffu ) {
		common->Warning( "vt_build: the virtual texture exceeds 2 GB, use fewer layers or a smaller size" );
		b.ok = false;
		return;
	}
	b.file->Write( b.compressed, (int)len );
	const int page = b.levelFirst[level] + py * ( b.pagesWide >> level ) + px;
	unsigned int *rec = b.dir + ( page * b.numLayers + layerSlot ) * 2;
	rec[0] = (unsigned int)offset;
	rec[1] = (unsigned int)len;
}

// cuts a padded page out of a mip image (wrapping at the edges, like the sampling does)
static void VT_BuildExtractPage( vtBuilder_t &b, const byte *image, int size, int px, int py ) {
	for ( int y = 0; y < VT_PADDED; y++ ) {
		int sy = py * VT_PAGE_SIZE + y - VT_BORDER;
		sy = ( sy % size + size ) % size;
		const byte *src = image + (size_t)sy * size * 4;
		byte *dst = b.page + y * VT_PADDED * 4;
		for ( int x = 0; x < VT_PADDED; x++ ) {
			int sx = px * VT_PAGE_SIZE + x - VT_BORDER;
			sx = ( sx % size + size ) % size;
			memcpy( dst + x * 4, src + sx * 4, 4 );
		}
	}
}

// 2x2 box filter; normals are averaged as vectors and renormalized
static byte *VT_BuildDownsample( const byte *src, int size, bool normals ) {
	const int half = size / 2;
	byte *dst = (byte *)R_StaticAlloc( half * half * 4 );
	for ( int y = 0; y < half; y++ ) {
		const byte *r0 = src + (size_t)( y * 2 ) * size * 4;
		const byte *r1 = r0 + size * 4;
		byte *out = dst + (size_t)y * half * 4;
		for ( int x = 0; x < half; x++ ) {
			const byte *a = r0 + x * 8, *bb = a + 4, *c = r1 + x * 8, *d = c + 4;
			if ( normals ) {
				idVec3 n( 0, 0, 0 );
				const byte *s[4] = { a, bb, c, d };
				for ( int k = 0; k < 4; k++ ) {
					n.x += s[k][0] / 127.5f - 1.0f;
					n.y += s[k][1] / 127.5f - 1.0f;
					n.z += s[k][2] / 127.5f - 1.0f;
				}
				if ( n.Normalize() == 0.0f ) {
					n.Set( 0, 0, 1 );
				}
				out[x * 4 + 0] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.x + 1.0f ) * 127.5f ) );
				out[x * 4 + 1] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.y + 1.0f ) * 127.5f ) );
				out[x * 4 + 2] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.z + 1.0f ) * 127.5f ) );
				out[x * 4 + 3] = (byte)( ( a[3] + bb[3] + c[3] + d[3] + 2 ) >> 2 );
			} else {
				for ( int k = 0; k < 4; k++ ) {
					out[x * 4 + k] = (byte)( ( a[k] + bb[k] + c[k] + d[k] + 2 ) >> 2 );
				}
			}
		}
	}
	return dst;
}

static bool VT_BuildBegin( vtBuilder_t &b, const char *name, int pagesWide, int layerMask ) {
	memset( &b, 0, sizeof( b ) );
	b.pagesWide = pagesWide;
	b.numLevels = idMath::ILog2( pagesWide ) + 1;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( layerMask & ( 1 << l ) ) {
			b.numLayers++;
		}
	}
	int total = 0;
	for ( int l = 0; l < b.numLevels; l++ ) {
		b.levelFirst[l] = total;
		total += ( pagesWide >> l ) * ( pagesWide >> l );
	}

	idStr fileName = VT_FileName( name );
	b.file = fileSystem->OpenFileWrite( fileName.c_str() );
	if ( !b.file ) {
		common->Warning( "vt_build: couldn't write '%s'", fileName.c_str() );
		return false;
	}

	vtFileHeader_t h;
	memset( &h, 0, sizeof( h ) );
	memcpy( h.magic, "DVT1", 4 );
	h.version = LittleInt( ( layerMask & ( 1 << VT_LAYER_ORM ) ) ? VT_FILE_VERSION_ORM : VT_FILE_VERSION );	// Code Modification - Virtual Texturing PBR
	h.pageSize = LittleInt( VT_PAGE_SIZE );
	h.border = LittleInt( VT_BORDER );
	h.pagesWide = LittleInt( pagesWide );
	h.numLevels = LittleInt( b.numLevels );
	h.layerMask = LittleInt( layerMask );
	b.file->Write( &h, sizeof( h ) );

	// directory placeholder, rewritten at the end
	const int dirInts = total * b.numLayers * 2;
	b.dir = (unsigned int *)Mem_ClearedAlloc( dirInts * sizeof( unsigned int ) );
	b.file->Write( b.dir, dirInts * sizeof( unsigned int ) );

	b.page = (byte *)Mem_Alloc( VT_PAGE_BYTES );
	b.compressedMax = mz_compressBound( VT_PAGE_BYTES );
	b.compressed = (byte *)Mem_Alloc( (int)b.compressedMax );
	b.ok = true;

	common->Printf( "vt_build: writing '%s' (%d x %d texels, %d levels, %d layers)\n", fileName.c_str(),
		pagesWide * VT_PAGE_SIZE, pagesWide * VT_PAGE_SIZE, b.numLevels, b.numLayers );
	return true;
}

static void VT_BuildEnd( vtBuilder_t &b ) {
	if ( b.file ) {
		int total = 0;
		for ( int l = 0; l < b.numLevels; l++ ) {
			total += ( b.pagesWide >> l ) * ( b.pagesWide >> l );
		}
		const int dirInts = total * b.numLayers * 2;
		for ( int i = 0; i < dirInts; i++ ) {
			b.dir[i] = (unsigned int)LittleInt( (int)b.dir[i] );
		}
		const int length = b.file->Tell();
		b.file->Seek( sizeof( vtFileHeader_t ), FS_SEEK_SET );
		b.file->Write( b.dir, dirInts * sizeof( unsigned int ) );
		fileSystem->CloseFile( b.file );
		b.file = NULL;
		if ( b.ok ) {
			common->Printf( "vt_build: done, %d MB\n", length >> 20 );
		} else {
			common->Warning( "vt_build: failed, the file is incomplete" );
		}
	}
	Mem_Free( b.dir );
	Mem_Free( b.page );
	Mem_Free( b.compressed );
	b.dir = NULL;
	b.page = b.compressed = NULL;
}

/*
==================
VT_Build_f

vt_build <name> <diffuse image> [normal image|-] [specular image|-]
==================
*/
static void VT_Build_f( const idCmdArgs &args ) {
	if ( args.Argc() < 3 ) {
		common->Printf( "usage: vt_build <name> <diffuse image|-> [normal image|-] [specular image|-] [orm image|-]\n"
			"  builds <name>.vt (in fs_savepath) from square power of two images of at least %d texels\n"
			"  (image programs like heightmap() work for the normal layer). The orm image is one packed\n"
			"  PBR map: R = ambient occlusion, G = roughness, B = metalness. Use it in a material:\n"
			"  virtualTexture <name>\n", VT_PAGE_SIZE );
		return;
	}

	const char *sources[VT_NUM_LAYERS] = { NULL, NULL, NULL, NULL };
	int layerMask = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( args.Argc() > 2 + l && idStr::Cmp( args.Argv( 2 + l ), "-" ) != 0 ) {
			sources[l] = args.Argv( 2 + l );
			layerMask |= 1 << l;
		}
	}
	if ( !layerMask ) {
		common->Printf( "vt_build: no layers\n" );
		return;
	}

	vtBuilder_t b;
	memset( &b, 0, sizeof( b ) );
	int size = 0;
	int layerSlot = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( !sources[l] ) {
			continue;
		}
		byte *pic = NULL;
		int w = 0, h = 0;
		R_LoadImageProgram( sources[l], &pic, &w, &h, NULL );
		if ( !pic ) {
			common->Warning( "vt_build: couldn't load '%s'", sources[l] );
			break;
		}
		if ( w != h || w < VT_PAGE_SIZE || ( w & ( w - 1 ) ) != 0 || w / VT_PAGE_SIZE > VT_MAX_PAGES ) {
			common->Warning( "vt_build: '%s' is %d x %d, it must be square, a power of two and %d - %d texels", sources[l], w, h,
				VT_PAGE_SIZE, VT_PAGE_SIZE * VT_MAX_PAGES );
			R_StaticFree( pic );
			break;
		}
		if ( !size ) {
			size = w;
			if ( !VT_BuildBegin( b, args.Argv( 1 ), size / VT_PAGE_SIZE, layerMask ) ) {
				R_StaticFree( pic );
				break;
			}
		} else if ( w != size ) {
			common->Warning( "vt_build: '%s' is %d x %d, the other layers are %d x %d", sources[l], w, h, size, size );
			R_StaticFree( pic );
			b.ok = false;
			break;
		}

		common->Printf( "  %s layer from '%s'\n", vtLayerNames[l], sources[l] );
		byte *image = pic;
		for ( int level = 0; level < b.numLevels && b.ok; level++ ) {
			const int levelSize = size >> level;
			const int pages = levelSize / VT_PAGE_SIZE;
			for ( int py = 0; py < pages && b.ok; py++ ) {
				for ( int px = 0; px < pages && b.ok; px++ ) {
					VT_BuildExtractPage( b, image, levelSize, px, py );
					VT_BuildWritePage( b, layerSlot, level, px, py );
				}
			}
			if ( level + 1 < b.numLevels ) {
				byte *next = VT_BuildDownsample( image, levelSize, l == VT_LAYER_NORMAL );
				R_StaticFree( image );
				image = next;
			}
		}
		R_StaticFree( image );
		layerSlot++;
		if ( !b.ok ) {
			break;
		}
	}
	VT_BuildEnd( b );
}

/*
==================
VT_BuildTest_f

vt_buildTest <name> [pages per side]: a procedural virtual texture to check streaming and filtering
==================
*/
static void VT_BuildTest_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: vt_buildTest <name> [pages per side, power of two, default 32]\n" );
		return;
	}
	int pagesWide = args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : 32;
	if ( pagesWide < 1 || pagesWide > VT_MAX_PAGES || ( pagesWide & ( pagesWide - 1 ) ) != 0 ) {
		common->Printf( "vt_buildTest: pages per side must be a power of two from 1 to %d\n", VT_MAX_PAGES );
		return;
	}

	vtBuilder_t b;
	if ( !VT_BuildBegin( b, args.Argv( 1 ), pagesWide, 15 ) ) {	// Code Modification - Virtual Texturing PBR: all four layers
		VT_BuildEnd( b );
		return;
	}

	// one color per mip level, so streaming and the level selection are visible
	static const byte levelColors[VT_MAX_LEVELS][3] = {
		{ 230, 230, 230 }, { 230, 120, 100 }, { 120, 220, 110 }, { 110, 140, 230 }, { 230, 210, 100 }, { 200, 110, 220 },
		{ 100, 210, 220 }, { 240, 160, 80 }, { 160, 160, 160 }, { 150, 230, 180 }, { 230, 150, 190 }
	};
	const int size0 = pagesWide * VT_PAGE_SIZE;
	for ( int layer = 0; layer < VT_NUM_LAYERS && b.ok; layer++ ) {
		for ( int level = 0; level < b.numLevels && b.ok; level++ ) {
			const int levelSize = size0 >> level;
			const int pages = levelSize / VT_PAGE_SIZE;
			const float toMip0 = (float)( 1 << level );
			for ( int py = 0; py < pages && b.ok; py++ ) {
				for ( int px = 0; px < pages && b.ok; px++ ) {
					for ( int y = 0; y < VT_PADDED; y++ ) {
						int gy = py * VT_PAGE_SIZE + y - VT_BORDER;
						gy = ( gy % levelSize + levelSize ) % levelSize;
						for ( int x = 0; x < VT_PADDED; x++ ) {
							int gx = px * VT_PAGE_SIZE + x - VT_BORDER;
							gx = ( gx % levelSize + levelSize ) % levelSize;
							// position in mip 0 texels, so the pattern is the same at every level
							const float tx = ( gx + 0.5f ) * toMip0;
							const float ty = ( gy + 0.5f ) * toMip0;
							byte *out = b.page + ( y * VT_PADDED + x ) * 4;
							const bool pageEdge = ( gx % VT_PAGE_SIZE ) < 2 || ( gy % VT_PAGE_SIZE ) < 2;
							const bool checker = ( ( (int)( tx / 64.0f ) + (int)( ty / 64.0f ) ) & 1 ) != 0;
							if ( layer == VT_LAYER_DIFFUSE ) {
								const float shade = pageEdge ? 0.25f : ( checker ? 0.7f : 1.0f );
								for ( int k = 0; k < 3; k++ ) {
									out[k] = (byte)( levelColors[level][k] * shade );
								}
								out[3] = 255;
							} else if ( layer == VT_LAYER_NORMAL ) {
								// round bumps, one per 64 texel cell
								const float fx = idMath::Sin( tx * idMath::TWO_PI / 64.0f );
								const float fy = idMath::Sin( ty * idMath::TWO_PI / 64.0f );
								idVec3 n( -0.5f * idMath::Cos( tx * idMath::TWO_PI / 64.0f ) * fy, -0.5f * fx * idMath::Cos( ty * idMath::TWO_PI / 64.0f ), 1.0f );
								n.Normalize();
								out[0] = (byte)( ( n.x + 1.0f ) * 127.5f );
								out[1] = (byte)( ( n.y + 1.0f ) * 127.5f );
								out[2] = (byte)( ( n.z + 1.0f ) * 127.5f );
								out[3] = 255;
							} else if ( layer == VT_LAYER_SPECULAR ) {
								const byte s = checker ? 200 : 40;
								out[0] = out[1] = out[2] = s;
								out[3] = 255;
							} else {
								// Code Modification - Virtual Texturing PBR: glossy metal on the darker checker
								// squares, rough dielectric on the others, occlusion in the page edge lines
								out[0] = pageEdge ? 96 : 255;
								out[1] = checker ? 40 : 200;
								out[2] = checker ? 255 : 0;
								out[3] = 255;
							}
						}
					}
					VT_BuildWritePage( b, layer, level, px, py );
				}
			}
		}
	}
	VT_BuildEnd( b );
}

/*
==================
VT_Info_f
==================
*/
static void VT_Info_f( const idCmdArgs &args ) {
	if ( !vt.allocated ) {
		common->Printf( "Virtual texturing is not active (r_virtualTexture %d)\n", r_virtualTexture.GetInteger() );
		return;
	}
	int used = 0, pinned = 0;
	for ( int i = 0; i < vt.numSlots; i++ ) {
		if ( vt.slots[i].vt >= 0 ) {
			used++;
			if ( vt.slots[i].pinned ) {
				pinned++;
			}
		}
	}
	common->Printf( "page cache: %d / %d pages used (%d pinned), %d x %d texels per layer\n", used, vt.numSlots, pinned, vt.cacheSize, vt.cacheSize );
	common->Printf( "feedback: 1/%d of the view, written by the material pass\n", vt_feedbackScale.GetInteger() );	// Code Modification - Vulkan Renderer Stage 12
	common->Printf( "totals: %d pages requested, %d loaded, %d evicted, %d times the cache was full\n",
		vt.statRequested, vt.statLoaded, vt.statEvicted, vt.statCacheFull );
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		const idVTFile *vtf = vt.textures[i];
		if ( !vtf ) {
			continue;
		}
		int resident = 0;
		for ( int p = 0; p < vtf->totalPages; p++ ) {
			if ( vtf->slotOf[p] >= 0 ) {
				resident++;
			}
		}
		common->Printf( "%2d: %s, %d x %d texels, %d / %d pages resident\n", i, vtf->name.c_str(),
			vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.pagesWide * VT_PAGE_SIZE, resident, vtf->totalPages );
	}
}

/*
==================
VT_Purge_f
==================
*/
static void VT_Purge_f( const idCmdArgs &args ) {
	if ( vt.allocated ) {
		VT_FreeAll();
	} else {
		vt.failedNames.Clear();
	}
	common->Printf( "Virtual textures purged, they reload on next use\n" );
}

/*
==================
R_VirtualTexture_RegisterCommands
==================
*/
void R_VirtualTexture_RegisterCommands( void ) {
	cmdSystem->AddCommand( "vt_build", VT_Build_f, CMD_FL_RENDERER, "builds a virtual texture (.vt) from images: vt_build <name> <diffuse> [normal] [specular] [orm]" );
	cmdSystem->AddCommand( "vt_buildTest", VT_BuildTest_f, CMD_FL_RENDERER, "builds a procedural test virtual texture: vt_buildTest <name> [pages per side]" );
	cmdSystem->AddCommand( "vt_info", VT_Info_f, CMD_FL_RENDERER, "prints virtual texture cache statistics" );
	cmdSystem->AddCommand( "vt_purge", VT_Purge_f, CMD_FL_RENDERER, "unloads all virtual textures and frees the page cache" );
}
// End of Code Modification - Virtual Texturing
