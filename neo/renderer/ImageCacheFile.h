/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __IMAGECACHEFILE_H__
#define __IMAGECACHEFILE_H__

class idFile;

/*
===============================================================================

	The files of the image cache: block compressed textures with all their mip levels, ready for the graphics card.

	.ktx2	Khronos' texture container. Each level is packed with Zstandard on its own, so the file is about a third
			smaller than the .dds and texture streaming still reads only the levels it needs.
	.dds	the former format, not packed. Still read.

	To add a pixel format: the table in ImageCacheFile.cpp, and VK_FormatForInternal in vk_glemu.cpp.

===============================================================================
*/

const int IMAGECACHE_MAX_LEVELS = 15;		// 16384 pixels

typedef struct imageCacheFile_s {
	bool			ktx2;
	bool			packed;					// the levels are Zstandard frames
	int				width, height;
	int				levels;					// always down to 1x1
	int				blockBytes;				// of 4x4 pixels: 8, 16, or 64 = RGBA8, whose levels aren't padded to whole blocks
	int				internalFormat;			// GL name of the format

	// what the engine needs to know to trust the file
	bool			madeByTool;				// good for any settings, and always full size
	unsigned int	key;					// settings the engine made the file with
	int				depth;					// textureDepth_t. TD_BUMP: a normal map with x in alpha
	unsigned int	hash;					// of the source picture

	int				offset[IMAGECACHE_MAX_LEVELS];	// in the file, level 0 = the largest
	int				bytes[IMAGECACHE_MAX_LEVELS];	// in the file
} imageCacheFile_t;

// size of one level, and of the levels from first down to 1x1, when they are not packed
int			R_ImageCacheFile_LevelBytes( const imageCacheFile_t &info, int level );
int			R_ImageCacheFile_BytesFrom( const imageCacheFile_t &info, int first );
int			R_ImageCacheFile_CountLevels( int width, int height );

// main thread: opens the .ktx2 or the .dds of an image, whichever the search path finds first. name comes without extension
// and leaves with the one of the file.
idFile *	R_ImageCacheFile_Open( idStr &name );
// reads the header. name is for the warnings.
bool		R_ImageCacheFile_ReadHeader( idFile *file, const char *name, imageCacheFile_t &info );

// any thread: reads the levels from first down to 1x1 and unpacks them to the start of buffer, largest first. The buffer
// takes R_ImageCacheFile_BufferBytes() bytes. False = damaged.
int			R_ImageCacheFile_BufferBytes( const imageCacheFile_t &info, int first );
bool		R_ImageCacheFile_ReadLevels( idFile *file, const imageCacheFile_t &info, int first, byte *buffer );

// writes name + ".ktx2" or ".dds" from all levels, largest first. Takes width, height, levels, blockBytes, internalFormat, key,
// depth and hash from info and fills in the rest. Returns false when the file could not be written.
bool		R_ImageCacheFile_Write( idStr &name, imageCacheFile_t &info, const byte *levels, bool ktx2 );

#endif /* !__IMAGECACHEFILE_H__ */
