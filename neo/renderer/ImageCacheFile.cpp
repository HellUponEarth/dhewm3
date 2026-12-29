/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

// Reads and writes the files of the image cache, see ImageCacheFile.h. The .ktx2 side follows the KTX 2.0 specification
// (https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html), so other programs can open the files.

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "renderer/tr_local.h"
#include "renderer/Image.h"
#include "renderer/ImageCacheFile.h"
#include "libs/zstd/zstd.h"

#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM		0x8E8C
#endif

static const unsigned int DDS_CACHE_MAGIC = DDS_MAKEFOURCC( 'D', '3', 'I', 'C' );
static const unsigned int DDS_CACHE_TOOL = DDS_MAKEFOURCC( 'T', 'O', 'O', 'L' );
static const int DDS_HEADER_BYTES = 4 + (int)sizeof( ddsFileHeader_t );

static const byte KTX2_IDENTIFIER[12] = { 0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n' };
static const int KTX2_HEADER_BYTES = 80;
static const int KTX2_LEVEL_BYTES = 24;
static const int KTX2_MAX_VALUES = 64 * 1024;			// more metadata than this is not a texture for us
static const unsigned int KTX2_PACK_NONE = 0, KTX2_PACK_ZSTD = 2;

// Our own metadata: "1 key depth hash glformat", numbers in decimal. Tools write "1 tool depth 0 0".
static const char *KTX2_CACHE_KEY = "D3Rcache";
// How to show a normal map that keeps x in alpha: red from alpha, green, blue, opaque.
static const char *KTX2_SWIZZLE_KEY = "KTXswizzle";
static const char *KTX2_NORMAL_SWIZZLE = "agb1";

// VkFormat, the same with sRGB, GL name, bytes of a block, and the color model of the data format descriptor.
// The engine converts colors itself, so both variants of a format are the same to it.
typedef struct {
	int		vkFormat, vkFormatSrgb;
	int		internalFormat;
	int		blockBytes;
	int		colorModel;
} ktx2Format_t;

static const ktx2Format_t ktx2Formats[] = {
	{ 131, 132, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 8, 128 },		// BC1, opaque
	{ 133, 134, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 8, 128 },		// BC1 with holes
	{ 137, 138, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 16, 130 },	// BC3
	{ 145, 146, GL_COMPRESSED_RGBA_BPTC_UNORM, 16, 134 },		// BC7
	{ 37, 43, GL_RGBA8, 64, 1 },								// RGBA8
};
static const int NUM_KTX2_FORMATS = sizeof( ktx2Formats ) / sizeof( ktx2Formats[0] );

/*
====================
Get32

	the files are little endian, like every platform the Vulkan renderer runs on
====================
*/
static unsigned int Get32( const byte *p ) {
	unsigned int v;
	memcpy( &v, p, 4 );
	return LittleInt( v );
}

/*
====================
Put32
====================
*/
static void Put32( byte *p, unsigned int v ) {
	v = LittleInt( v );
	memcpy( p, &v, 4 );
}

/*
====================
Get64

	64 bit in the file. Nothing we read is that large: too large values come back as -1.
====================
*/
static int Get64( const byte *p ) {
	const unsigned int low = Get32( p ), high = Get32( p + 4 );
	return high || low > 0x7fffffffu ? -1 : (int)low;
}

/*
================================================================================================

	Level sizes

================================================================================================
*/

/*
====================
R_ImageCacheFile_LevelBytes
====================
*/
int R_ImageCacheFile_LevelBytes( const imageCacheFile_t &info, int level ) {
	const int w = Max( info.width >> level, 1 ), h = Max( info.height >> level, 1 );
	if ( info.blockBytes == 64 ) {
		return w * h * 4;
	}
	return ( ( w + 3 ) / 4 ) * ( ( h + 3 ) / 4 ) * info.blockBytes;
}

/*
====================
R_ImageCacheFile_BytesFrom
====================
*/
int R_ImageCacheFile_BytesFrom( const imageCacheFile_t &info, int first ) {
	int bytes = 0;
	for ( int level = first; level < info.levels; level++ ) {
		bytes += R_ImageCacheFile_LevelBytes( info, level );
	}
	return bytes;
}

/*
====================
R_ImageCacheFile_CountLevels
====================
*/
int R_ImageCacheFile_CountLevels( int width, int height ) {
	int levels = 1;
	while ( ( width >> levels ) > 0 || ( height >> levels ) > 0 ) {
		levels++;
	}
	return levels;
}

/*
================================================================================================

	Reading

================================================================================================
*/

/*
====================
R_ImageCacheFile_Open
====================
*/
idFile *R_ImageCacheFile_Open( idStr &name ) {
	const idStr ktx2 = name + ".ktx2", dds = name + ".dds";
	bool second;
	idFile *f = FileSystem_OpenNearest( ktx2, dds, second );
	name = second ? dds : ktx2;
	return f;
}

/*
====================
SkipTo

	Forward where possible: going back inside a .pk4 opens the file again, which only the main thread may do.
====================
*/
static bool SkipTo( idFile *f, int offset ) {
	const int ahead = offset - f->Tell();
	return ahead == 0 || ( ahead > 0 ? f->Seek( ahead, FS_SEEK_CUR ) : f->Seek( offset, FS_SEEK_SET ) ) == 0;
}

/*
====================
ReadDDSHeader
====================
*/
static bool ReadDDSHeader( idFile *f, const byte *start, imageCacheFile_t &info ) {
	byte data[4 + sizeof( ddsFileHeader_t )];
	memcpy( data, start, KTX2_HEADER_BYTES );
	const int rest = DDS_HEADER_BYTES - KTX2_HEADER_BYTES;
	if ( f->Read( data + KTX2_HEADER_BYTES, rest ) != rest ) {
		return false;
	}
	ddsFileHeader_t header;
	memcpy( &header, data + 4, sizeof( header ) );
	if ( Get32( data ) != DDS_MAKEFOURCC( 'D', 'D', 'S', ' ' ) || (unsigned int)LittleInt( header.dwReserved1[0] ) != DDS_CACHE_MAGIC ) {
		return false;
	}
	info.width = LittleInt( header.dwWidth );
	info.height = LittleInt( header.dwHeight );
	info.key = LittleInt( header.dwReserved1[1] );
	info.depth = LittleInt( header.dwReserved1[2] );
	info.hash = LittleInt( header.dwReserved1[3] );
	info.madeByTool = (unsigned int)LittleInt( header.dwReserved1[6] ) == DDS_CACHE_TOOL;

	const unsigned int fourCC = LittleInt( header.ddspf.dwFourCC );
	if ( fourCC == DDS_MAKEFOURCC( 'D', 'X', 'T', '1' ) ) {
		info.internalFormat = GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
		info.blockBytes = 8;
	} else if ( fourCC == DDS_MAKEFOURCC( 'D', 'X', 'T', '5' ) ) {
		info.internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
		info.blockBytes = 16;
	} else if ( fourCC == 0 && ( LittleInt( header.ddspf.dwFlags ) & DDSF_RGBA ) == DDSF_RGBA
				&& LittleInt( header.ddspf.dwRGBBitCount ) == 32 && header.dwReserved1[5] != 0 ) {
		info.internalFormat = LittleInt( header.dwReserved1[5] );
		info.blockBytes = 64;
	} else {
		return false;
	}
	if ( info.width <= 0 || info.height <= 0 || info.width > 16384 || info.height > 16384 ) {
		return false;
	}
	info.levels = R_ImageCacheFile_CountLevels( info.width, info.height );
	int offset = DDS_HEADER_BYTES;
	for ( int level = 0; level < info.levels; level++ ) {
		info.offset[level] = offset;
		info.bytes[level] = R_ImageCacheFile_LevelBytes( info, level );
		offset += info.bytes[level];
	}
	return offset <= f->Length();
}

/*
====================
FindValue

	finds a value in the key/value block; values are strings that end with a 0
====================
*/
static const char *FindValue( const byte *data, int size, const char *key ) {
	int at = 0;
	while ( at + 4 <= size ) {
		const unsigned int length = Get32( data + at );
		at += 4;
		if ( length == 0 || length > (unsigned int)( size - at ) || data[at + length - 1] != 0 ) {
			return NULL;
		}
		const char *entry = (const char *)data + at;
		const int keyLength = idStr::Length( entry );
		if ( keyLength + 1 < (int)length && idStr::Cmp( entry, key ) == 0 ) {
			return entry + keyLength + 1;
		}
		at += ( length + 3 ) & ~3;
	}
	return NULL;
}

/*
====================
ReadKTX2Header
====================
*/
static bool ReadKTX2Header( idFile *f, const byte *start, const char *name, imageCacheFile_t &info ) {
	info.ktx2 = true;
	const int vkFormat = Get32( start + 12 );
	info.width = Get32( start + 20 );
	info.height = Get32( start + 24 );
	const unsigned int depth = Get32( start + 28 ), layers = Get32( start + 32 ), faces = Get32( start + 36 );
	info.levels = Get32( start + 40 );
	const unsigned int packing = Get32( start + 44 );

	const ktx2Format_t *format = NULL;
	for ( int i = 0; i < NUM_KTX2_FORMATS; i++ ) {
		if ( vkFormat == ktx2Formats[i].vkFormat || vkFormat == ktx2Formats[i].vkFormatSrgb ) {
			format = &ktx2Formats[i];
		}
	}
	if ( !format || ( packing != KTX2_PACK_NONE && packing != KTX2_PACK_ZSTD ) ) {
		common->Warning( "%s: format %d with packing %u is not supported, use BC1, BC3, BC7 or RGBA8 with Zstandard or none", name, vkFormat, packing );
		return false;
	}
	if ( info.width <= 0 || info.height <= 0 || info.width > 16384 || info.height > 16384 || depth || layers > 1 || faces != 1 ) {
		common->Warning( "%s: not a flat texture of up to 16384 pixels", name );
		return false;
	}
	if ( info.levels != R_ImageCacheFile_CountLevels( info.width, info.height ) ) {
		common->Warning( "%s: needs all mip levels down to 1x1", name );
		return false;
	}
	info.internalFormat = format->internalFormat;
	info.blockBytes = format->blockBytes;
	info.packed = packing == KTX2_PACK_ZSTD;

	byte index[IMAGECACHE_MAX_LEVELS * KTX2_LEVEL_BYTES];
	if ( f->Read( index, info.levels * KTX2_LEVEL_BYTES ) != info.levels * KTX2_LEVEL_BYTES ) {
		return false;
	}
	// The specification puts the smallest level first. PieceOf() depends on it: the levels from any one down are one read.
	int end = KTX2_HEADER_BYTES + info.levels * KTX2_LEVEL_BYTES;
	for ( int level = info.levels - 1; level >= 0; level-- ) {
		const byte *entry = index + level * KTX2_LEVEL_BYTES;
		info.offset[level] = Get64( entry );
		info.bytes[level] = Get64( entry + 8 );
		const int plain = R_ImageCacheFile_LevelBytes( info, level );
		if ( info.offset[level] < end || info.bytes[level] <= 0 || info.offset[level] > f->Length() - info.bytes[level]
			 || Get64( entry + 16 ) != plain || ( !info.packed && info.bytes[level] != plain ) ) {
			common->Warning( "%s: damaged", name );
			return false;
		}
		end = info.offset[level] + info.bytes[level];
	}

	const int valuesAt = Get32( start + 56 ), valuesBytes = Get32( start + 60 );
	idList<byte> values;
	if ( valuesBytes > 0 && valuesBytes <= KTX2_MAX_VALUES && valuesAt > 0 ) {
		values.SetNum( valuesBytes );
		if ( !SkipTo( f, valuesAt ) || f->Read( values.Ptr(), valuesBytes ) != valuesBytes ) {
			return false;
		}
	}
	info.madeByTool = true;
	const char *cache = FindValue( values.Ptr(), values.Num(), KTX2_CACHE_KEY );
	int glFormat = 0;
	if ( cache && sscanf( cache, "1 tool %d", &info.depth ) == 1 ) {
		return true;
	}
	if ( cache && sscanf( cache, "1 %u %d %u %d", &info.key, &info.depth, &info.hash, &glFormat ) == 4 ) {
		info.madeByTool = false;
		if ( info.blockBytes == 64 && glFormat ) {
			info.internalFormat = glFormat;			// says which channels an uncompressed picture has
		}
		return true;
	}
	// from another program
	const char *swizzle = FindValue( values.Ptr(), values.Num(), KTX2_SWIZZLE_KEY );
	info.depth = swizzle && !idStr::Cmp( swizzle, KTX2_NORMAL_SWIZZLE ) ? TD_BUMP : TD_DEFAULT;
	return true;
}

/*
====================
R_ImageCacheFile_ReadHeader
====================
*/
bool R_ImageCacheFile_ReadHeader( idFile *f, const char *name, imageCacheFile_t &info ) {
	memset( &info, 0, sizeof( info ) );
	byte start[KTX2_HEADER_BYTES];		// shorter than the .dds header
	if ( f->Read( start, sizeof( start ) ) != (int)sizeof( start ) ) {
		return false;
	}
	if ( !memcmp( start, KTX2_IDENTIFIER, sizeof( KTX2_IDENTIFIER ) ) ) {
		return ReadKTX2Header( f, start, name, info );
	}
	return ReadDDSHeader( f, start, info );
}

/*
====================
PieceOf

	the one piece of the file that holds the levels from first down to 1x1
====================
*/
static void PieceOf( const imageCacheFile_t &info, int first, int &offset, int &bytes ) {
	// a .ktx2 starts with the smallest level, a .dds with the largest
	const int start = info.ktx2 ? info.levels - 1 : first;
	const int last = info.ktx2 ? first : info.levels - 1;
	offset = info.offset[start];
	bytes = info.offset[last] + info.bytes[last] - offset;
}

/*
====================
R_ImageCacheFile_BufferBytes
====================
*/
int R_ImageCacheFile_BufferBytes( const imageCacheFile_t &info, int first ) {
	const int plain = R_ImageCacheFile_BytesFrom( info, first );
	if ( !info.ktx2 ) {
		return plain;			// the file has the levels as they are uploaded
	}
	int offset, bytes;
	PieceOf( info, first, offset, bytes );
	return plain + bytes;
}

/*
====================
R_ImageCacheFile_ReadLevels
====================
*/
bool R_ImageCacheFile_ReadLevels( idFile *f, const imageCacheFile_t &info, int first, byte *buffer ) {
	int offset, bytes;
	PieceOf( info, first, offset, bytes );
	byte *piece = info.ktx2 ? buffer + R_ImageCacheFile_BytesFrom( info, first ) : buffer;
	if ( !SkipTo( f, offset ) || f->Read( piece, bytes ) != bytes ) {
		return false;
	}
	if ( !info.ktx2 ) {
		return true;
	}
	byte *out = buffer;
	for ( int level = first; level < info.levels; level++ ) {
		const byte *in = piece + ( info.offset[level] - offset );
		const int size = R_ImageCacheFile_LevelBytes( info, level );
		if ( !info.packed ) {
			memcpy( out, in, size );
		} else if ( ZSTD_decompress( out, size, in, info.bytes[level] ) != (size_t)size ) {
			return false;
		}
		out += size;
	}
	return true;
}

/*
================================================================================================

	Writing

================================================================================================
*/

/*
====================
AppendBytes
====================
*/
static void AppendBytes( idList<byte> &list, const void *data, int size ) {
	const int at = list.Num();
	list.SetNum( at + size, false );
	memcpy( list.Ptr() + at, data, size );
}

/*
====================
Append32
====================
*/
static void Append32( idList<byte> &list, unsigned int v ) {
	byte b[4];
	Put32( b, v );
	AppendBytes( list, b, 4 );
}

/*
====================
AppendPadding
====================
*/
static void AppendPadding( idList<byte> &list, int alignment ) {
	while ( list.Num() % alignment ) {
		list.Append( 0 );
	}
}

/*
====================
AppendValue
====================
*/
static void AppendValue( idList<byte> &list, const char *key, const char *value ) {
	const int keyBytes = idStr::Length( key ) + 1, valueBytes = idStr::Length( value ) + 1;
	Append32( list, keyBytes + valueBytes );
	AppendBytes( list, key, keyBytes );
	AppendBytes( list, value, valueBytes );
	AppendPadding( list, 4 );
}

/*
====================
AppendFormatDescriptor

	Khronos' basic data format descriptor: which bits of a block hold which channel. Required by the specification, not read by us.
====================
*/
static void AppendFormatDescriptor( idList<byte> &list, const ktx2Format_t &format ) {
	typedef struct { int bit, length, channel; unsigned int upper; } sample_t;
	static const sample_t color64[] = { { 0, 63, 0, 0xffffffffu } };
	static const sample_t color128[] = { { 0, 127, 0, 0xffffffffu } };
	static const sample_t alphaColor[] = { { 0, 63, 15, 0xffffffffu }, { 64, 63, 0, 0xffffffffu } };
	static const sample_t rgba[] = { { 0, 7, 0, 255 }, { 8, 7, 1, 255 }, { 16, 7, 2, 255 }, { 24, 7, 15, 255 } };
	const sample_t *samples = color64;
	int count = 1, planeBytes = format.blockBytes, blockSize = 3;
	switch ( format.internalFormat ) {
		case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:	samples = alphaColor; count = 2; break;
		case GL_COMPRESSED_RGBA_BPTC_UNORM:		samples = color128; break;
		case GL_RGBA8:							samples = rgba; count = 4; planeBytes = 4; blockSize = 0; break;
	}
	const int blockBytes = 24 + 16 * count;
	Append32( list, 4 + blockBytes );
	Append32( list, 0 );									// Khronos, basic format
	Append32( list, 2 | ( blockBytes << 16 ) );				// version 1.3
	Append32( list, format.colorModel | ( 1 << 8 ) | ( 1 << 16 ) );	// BT.709, linear
	Append32( list, blockSize | ( blockSize << 8 ) );		// size - 1
	Append32( list, planeBytes );
	Append32( list, 0 );
	for ( int i = 0; i < count; i++ ) {
		Append32( list, samples[i].bit | ( samples[i].length << 16 ) | ( samples[i].channel << 24 ) );
		Append32( list, 0 );
		Append32( list, 0 );
		Append32( list, samples[i].upper );
	}
}

/*
====================
BuildKTX2
====================
*/
static bool BuildKTX2( idList<byte> &file, imageCacheFile_t &info, const byte *levels ) {
	const ktx2Format_t *format = &ktx2Formats[NUM_KTX2_FORMATS - 1];	// every uncompressed kind is stored as RGBA8
	for ( int i = 0; i < NUM_KTX2_FORMATS; i++ ) {
		if ( info.blockBytes != 64 && info.internalFormat == ktx2Formats[i].internalFormat ) {
			format = &ktx2Formats[i];
		}
	}
	file.SetGranularity( 1 << 16 );
	file.SetNum( KTX2_HEADER_BYTES + info.levels * KTX2_LEVEL_BYTES );
	memset( file.Ptr(), 0, file.Num() );

	const int descriptorAt = file.Num();
	AppendFormatDescriptor( file, *format );
	const int valuesAt = file.Num();
	AppendValue( file, KTX2_CACHE_KEY, va( "1 %u %d %u %d", info.key, info.depth, info.hash, info.internalFormat ) );	// sorted by key
	if ( info.depth == TD_BUMP ) {
		AppendValue( file, KTX2_SWIZZLE_KEY, KTX2_NORMAL_SWIZZLE );
	}
	AppendValue( file, "KTXwriter", "Dhewm3Enhanced" );
	const int valuesBytes = file.Num() - valuesAt;

	// smallest level first
	info.ktx2 = true;
	info.packed = true;
	int at = R_ImageCacheFile_BytesFrom( info, 0 );
	for ( int level = info.levels - 1; level >= 0; level-- ) {
		const int size = R_ImageCacheFile_LevelBytes( info, level );
		at -= size;
		const int start = file.Num();
		const int room = (int)ZSTD_compressBound( size );
		file.SetNum( start + room );
		// level 3: about 300 MB a second, and within a tenth of the size of the slowest setting
		const size_t packed = ZSTD_compress( file.Ptr() + start, room, levels + at, size, 3 );
		if ( ZSTD_isError( packed ) ) {
			return false;
		}
		file.SetNum( start + (int)packed, false );
		info.offset[level] = start;
		info.bytes[level] = (int)packed;
	}

	byte *header = file.Ptr();
	memcpy( header, KTX2_IDENTIFIER, sizeof( KTX2_IDENTIFIER ) );
	Put32( header + 12, format->vkFormat );
	Put32( header + 16, 1 );							// typeSize
	Put32( header + 20, info.width );
	Put32( header + 24, info.height );
	Put32( header + 36, 1 );							// faceCount
	Put32( header + 40, info.levels );
	Put32( header + 44, KTX2_PACK_ZSTD );
	Put32( header + 48, descriptorAt );
	Put32( header + 52, valuesAt - descriptorAt );
	Put32( header + 56, valuesAt );
	Put32( header + 60, valuesBytes );
	for ( int level = 0; level < info.levels; level++ ) {
		byte *entry = header + KTX2_HEADER_BYTES + level * KTX2_LEVEL_BYTES;
		Put32( entry, info.offset[level] );
		Put32( entry + 8, info.bytes[level] );
		Put32( entry + 16, R_ImageCacheFile_LevelBytes( info, level ) );
	}
	return true;
}

/*
====================
BuildDDS
====================
*/
static void BuildDDS( idList<byte> &file, imageCacheFile_t &info, const byte *levels ) {
	const bool compressed = info.blockBytes != 64;
	ddsFileHeader_t header;
	memset( &header, 0, sizeof( header ) );
	header.dwSize = sizeof( ddsFileHeader_t );
	header.dwFlags = DDSF_CAPS | DDSF_PIXELFORMAT | DDSF_WIDTH | DDSF_HEIGHT | DDSF_MIPMAPCOUNT
		| ( compressed ? DDSF_LINEARSIZE : DDSF_PITCH );
	header.dwWidth = info.width;
	header.dwHeight = info.height;
	header.dwPitchOrLinearSize = compressed ? R_ImageCacheFile_LevelBytes( info, 0 ) : info.width * 4;
	header.dwMipMapCount = info.levels;
	header.dwReserved1[0] = DDS_CACHE_MAGIC;
	header.dwReserved1[1] = info.key;
	header.dwReserved1[2] = (unsigned int)info.depth;
	header.dwReserved1[3] = info.hash;
	header.dwReserved1[4] = 1;							// version
	header.dwReserved1[5] = (unsigned int)info.internalFormat;
	header.ddspf.dwSize = sizeof( ddsFilePixelFormat_t );
	if ( compressed ) {
		header.ddspf.dwFlags = DDSF_FOURCC;
		header.ddspf.dwFourCC = info.blockBytes == 16 ? DDS_MAKEFOURCC( 'D', 'X', 'T', '5' ) : DDS_MAKEFOURCC( 'D', 'X', 'T', '1' );
	} else {
		// bytes in R, G, B, A order, as the engine uploads them
		header.ddspf.dwFlags = DDSF_RGBA;
		header.ddspf.dwRGBBitCount = 32;
		header.ddspf.dwRBitMask = 0x000000ff;
		header.ddspf.dwGBitMask = 0x0000ff00;
		header.ddspf.dwBBitMask = 0x00ff0000;
		header.ddspf.dwABitMask = 0xff000000;
	}
	header.dwCaps1 = DDSF_TEXTURE | DDSF_MIPMAP | DDSF_COMPLEX;

	info.ktx2 = info.packed = false;
	file.SetGranularity( 1 << 16 );
	Append32( file, DDS_MAKEFOURCC( 'D', 'D', 'S', ' ' ) );
	AppendBytes( file, &header, sizeof( header ) );
	AppendBytes( file, levels, R_ImageCacheFile_BytesFrom( info, 0 ) );
	int offset = DDS_HEADER_BYTES;
	for ( int level = 0; level < info.levels; level++ ) {
		info.offset[level] = offset;
		info.bytes[level] = R_ImageCacheFile_LevelBytes( info, level );
		offset += info.bytes[level];
	}
}

/*
====================
R_ImageCacheFile_Write
====================
*/
bool R_ImageCacheFile_Write( idStr &name, imageCacheFile_t &info, const byte *levels, bool ktx2 ) {
	idList<byte> file;
	if ( ktx2 ) {
		if ( !BuildKTX2( file, info, levels ) ) {
			return false;
		}
	} else {
		BuildDDS( file, info, levels );
	}
	// one file for each image: a copy in the other format is out of date now
	fileSystem->RemoveFile( name + ( ktx2 ? ".dds" : ".ktx2" ) );
	name += ktx2 ? ".ktx2" : ".dds";
	return fileSystem->WriteFile( name, file.Ptr(), file.Num() ) == file.Num();
}
