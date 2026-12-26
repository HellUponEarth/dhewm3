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

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// OpenGL texture objects on top of NVRHI, so the image loading code (idImage, fonts, cinematics, ImGui)
// works unchanged while the new renderer is built beside the old one. Every texture gets a slot in the
// bindless texture table that all shaders index.
//
// Only what the engine outside the old back end needs is emulated: texture names, glTexImage*,
// glCompressedTexImage2D, glTexSubImage2D, glCopyTex(Sub)Image2D, glTexParameter, glReadPixels and the
// glGet* queries the engine makes. Every other GL entry point is a no-op that returns 0. Features of the
// old renderer that need real GL objects are switched off on the Vulkan renderer, see VK_SetupGLConfig().
//
// Uncompressed images are stored as RGBA8 in the layout glTexImage2D produces (luminance replicated,
// alpha only images with black color); the GL internal format only decides the component swizzle of
// the view (GL_LUMINANCE8 reads (R, R, R, 1), GL_ALPHA8 reads (0, 0, 0, A) and so on). Compressed
// images map to BC1 / BC2 / BC3 / BC7.

// NVRHI pulls in C++ standard headers, which must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_bcencode.h"	// Code Modification - Vulkan Texture Compression

#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT							0x80E1
#endif
#ifndef GL_BGR_EXT
#define GL_BGR_EXT							0x80E0
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT		0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT	0x84FF
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM		0x8E8C
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT						0x140B
#endif
#ifndef GL_MAX_TEXTURE_UNITS_ARB
#define GL_MAX_TEXTURE_UNITS_ARB			0x84E2
#endif
#ifndef GL_MAX_TEXTURE_COORDS_ARB
#define GL_MAX_TEXTURE_COORDS_ARB			0x8871
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS_ARB
#define GL_MAX_TEXTURE_IMAGE_UNITS_ARB		0x8872
#endif

/*
================================================================================================

	No-op entry points

================================================================================================
*/

// one function per GL signature that does nothing and returns 0
template<typename F> struct vkNullProc;
template<typename R, typename... A> struct vkNullProc<R ( APIENTRY * )( A... )> {
	static R APIENTRY Call( A... ) { return R(); }
};
#define VK_NULLPROC( ptr ) ptr = vkNullProc<decltype( ptr )>::Call

/*
================================================================================================

	Texture objects

================================================================================================
*/

typedef struct {
	bool					allocated;		// the name was generated
	GLenum					target;			// GL_TEXTURE_2D, GL_TEXTURE_CUBE_MAP_EXT, GL_TEXTURE_3D, 0 = undefined

	nvrhi::TextureHandle	tex;
	nvrhi::Format			format;
	nvrhi::ComponentMapping	mapping;
	int						width, height, depth;
	int						levels;			// mip levels the texture was created with
	uint32_t				definedLevels;	// bit per level that received data
	bool					renderTarget;	// created as render target (copies from the screen)
	bool					wantRenderTarget;// sticky: a copy from the screen went into it once

	int						slot;			// bindless slot, -1 = none
	bool					descDirty;		// the slot's descriptor must be (re)written before use
	uint64_t				slotUsedSerial;	// last frame that used the slot, 0 = never

	GLint					minFilter, magFilter, wrapS, wrapT;
	float					anisotropy;
	float	average[4];		// Code Modification - Glowing Screens: mean colour of the picture, all 0 = not known
} vkTexObj_t;

typedef struct {
	int						slot;
	uint64_t				serial;			// free once this frame finished
} vkPendingSlot_t;

static idList<vkTexObj_t *>	vkTextures;		// indexed by GL name, 0 is unused
static idList<int>			vkFreeNames;
static idList<int>			vkFreeSlots;
static idList<vkPendingSlot_t> vkPendingSlots;
// Code Modification - Texture Lifetime: textures that were replaced or deleted, until no frame reads them
typedef struct {
	nvrhi::TextureHandle	tex;
	uint64_t				serial;			// let go once this frame finished
} vkPendingTexture_t;
static std::vector<vkPendingTexture_t>	vkPendingTextures;
// End of Code Modification - Texture Lifetime
static std::vector<nvrhi::ITexture *> vkSlotTextures;	// Code Modification - Opacity Micromaps: bindless slot -> what it shows
static int					vkNextSlot;
static int					vkTableCapacity;

static nvrhi::BindingLayoutHandle	vkBindlessLayout;
static nvrhi::DescriptorTableHandle	vkBindlessTable;
static nvrhi::SamplerHandle			vkSamplers[VK_NUM_SAMPLERS];

static GLuint				vkWhite2D, vkWhiteCube;

// the GL state that matters for textures
static int					vkActiveUnit;
static GLuint				vkBound[32][3];	// per unit: 2D, cube, 3D
static int					vkUnpackAlignment = 4;
static int					vkUnpackRowLength = 0;		// GL_UNPACK_ROW_LENGTH (ImGui's atlas updates)
static int					vkPackAlignment = 4;

static int VK_TargetKind( GLenum target ) {
	if ( target == GL_TEXTURE_CUBE_MAP_EXT || ( target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X_EXT && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_EXT ) ) {
		return 1;
	}
	if ( target == GL_TEXTURE_3D ) {
		return 2;
	}
	return 0;
}

static int VK_CubeFace( GLenum target ) {
	if ( target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X_EXT && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_EXT ) {
		return target - GL_TEXTURE_CUBE_MAP_POSITIVE_X_EXT;
	}
	return 0;
}

static vkTexObj_t *VK_BoundTexture( GLenum target ) {
	GLuint name = vkBound[vkActiveUnit][VK_TargetKind( target )];
	if ( name == 0 || name >= (GLuint)vkTextures.Num() || !vkTextures[name] ) {
		return NULL;
	}
	return vkTextures[name];
}

static int VK_AllocSlot( void ) {
	if ( vkFreeSlots.Num() ) {
		int slot = vkFreeSlots[vkFreeSlots.Num() - 1];
		vkFreeSlots.RemoveIndex( vkFreeSlots.Num() - 1 );
		return slot;
	}
	int slot = vkNextSlot++;
	if ( slot >= vkTableCapacity ) {
		// Code Modification - Vulkan Renderer Validation Fix: the table can't grow past the layout's capacity
		if ( vkTableCapacity >= vkr.maxBindlessTextures ) {
			common->FatalError( "Vulkan renderer: more than %i textures loaded", vkr.maxBindlessTextures );
		}
		vkTableCapacity = Min( vkTableCapacity * 2, vkr.maxBindlessTextures );
		// End of Code Modification - Vulkan Renderer Validation Fix
		vkr.device->resizeDescriptorTable( vkBindlessTable, vkTableCapacity, true );
	}
	return slot;
}

// the descriptor may still be read by frames in flight
static void VK_ReleaseSlot( int slot, uint64_t usedSerial ) {
	if ( slot < 0 ) {
		return;
	}
	if ( usedSerial == 0 || usedSerial <= vkr.completedSerial ) {
		vkFreeSlots.Append( slot );
		return;
	}
	vkPendingSlot_t p;
	p.slot = slot;
	p.serial = usedSerial;
	vkPendingSlots.Append( p );
}

// Code Modification - Texture Lifetime: shaders reach these textures through the bindless table, and NVRHI does not know
// which entries of a table a command list reads. It freed the memory of a replaced texture at once, although frames in
// flight still sampled it, or even the frame being recorded: a security camera that sees its own monitor draws it with
// the placeholder of "textures/dynamic/camera1", then the capture of that view gives the image its real size. The graphics
// card then read unmapped memory and the device was lost. Costs the memory of a replaced texture for up to
// VK_MAX_FRAMES frames more.
static void VK_ReleaseTexture( nvrhi::TextureHandle &tex, uint64_t usedSerial ) {
	if ( tex && usedSerial > vkr.completedSerial ) {
		vkPendingTexture_t p;
		p.tex = tex;
		p.serial = usedSerial;
		vkPendingTextures.push_back( p );
	}
	tex = nullptr;
}
// End of Code Modification - Texture Lifetime

void VK_GLEmu_FrameFinished( uint64_t completedSerial ) {
	// Code Modification - Texture Lifetime
	size_t kept = 0;
	for ( size_t i = 0; i < vkPendingTextures.size(); i++ ) {
		if ( vkPendingTextures[i].serial > completedSerial ) {
			if ( kept != i ) {
				vkPendingTextures[kept] = vkPendingTextures[i];
			}
			kept++;
		}
	}
	vkPendingTextures.resize( kept );
	// End of Code Modification - Texture Lifetime
	for ( int i = 0; i < vkPendingSlots.Num(); i++ ) {
		if ( vkPendingSlots[i].serial <= completedSerial ) {
			vkFreeSlots.Append( vkPendingSlots[i].slot );
			vkPendingSlots.RemoveIndex( i );
			i--;
		}
	}
}

static int VK_MipCount( int w, int h, int d ) {
	int m = Max( w, Max( h, d ) );
	int levels = 1;
	while ( m > 1 ) {
		m >>= 1;
		levels++;
	}
	return levels;
}

typedef struct {
	nvrhi::Format			format;
	nvrhi::ComponentMapping	mapping;
	int						blockBytes;		// 0 = uncompressed RGBA8
} vkFormatInfo_t;

static vkFormatInfo_t VK_FormatForInternal( GLint internalFormat ) {
	using nvrhi::ComponentSwizzle;
	vkFormatInfo_t f;
	f.format = nvrhi::Format::RGBA8_UNORM;
	f.blockBytes = 0;
	f.mapping = nvrhi::ComponentMapping();
	ComponentSwizzle R = ComponentSwizzle::R, G = ComponentSwizzle::G, B = ComponentSwizzle::B, A = ComponentSwizzle::A;
	ComponentSwizzle ONE = ComponentSwizzle::One, ZERO = ComponentSwizzle::Zero;

	switch ( internalFormat ) {
	case GL_LUMINANCE: case GL_LUMINANCE8: case GL_LUMINANCE4: case GL_LUMINANCE16:
		f.mapping = nvrhi::ComponentMapping().setR( R ).setG( R ).setB( R ).setA( ONE );
		break;
	case GL_LUMINANCE_ALPHA: case GL_LUMINANCE8_ALPHA8: case GL_LUMINANCE4_ALPHA4:
		f.mapping = nvrhi::ComponentMapping().setR( R ).setG( R ).setB( R ).setA( A );
		break;
	case GL_ALPHA: case GL_ALPHA8: case GL_ALPHA4: case GL_ALPHA16:
		f.mapping = nvrhi::ComponentMapping().setR( ZERO ).setG( ZERO ).setB( ZERO ).setA( A );
		break;
	case GL_INTENSITY: case GL_INTENSITY8: case GL_INTENSITY4: case GL_INTENSITY16:
		f.mapping = nvrhi::ComponentMapping().setR( R ).setG( R ).setB( R ).setA( R );
		break;
	case GL_RGB: case GL_RGB8: case GL_RGB5: case GL_RGB4: case GL_R3_G3_B2: case GL_RGB10: case GL_RGB12: case GL_RGB16:
		f.mapping = nvrhi::ComponentMapping().setR( R ).setG( G ).setB( B ).setA( ONE );
		break;
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
		// OpenGL's RGB DXT1 decodes the transparent block mode as opaque black
		f.format = nvrhi::Format::BC1_UNORM;
		f.blockBytes = 8;
		f.mapping = nvrhi::ComponentMapping().setR( R ).setG( G ).setB( B ).setA( ONE );
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
		f.format = nvrhi::Format::BC1_UNORM;
		f.blockBytes = 8;
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
		f.format = nvrhi::Format::BC2_UNORM;
		f.blockBytes = 16;
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
		f.format = nvrhi::Format::BC3_UNORM;
		f.blockBytes = 16;
		break;
	case GL_COMPRESSED_RGBA_BPTC_UNORM:
		f.format = nvrhi::Format::BC7_UNORM;
		f.blockBytes = 16;
		break;
	default:
		break;		// RGBA8 for everything else
	}
	return f;
}

static int VK_TargetToDimension( GLenum target ) {
	return VK_TargetKind( target );
}

// (re)creates the texture of a texture object; data written before is lost
static bool VK_DefineTexture( vkTexObj_t *obj, GLenum target, const vkFormatInfo_t &fmt, int w, int h, int d, int level ) {
	int kind = VK_TargetToDimension( target );
	// size of level 0 from the level that is specified
	int w0 = Max( w << level, 1 ), h0 = Max( h << level, 1 ), d0 = ( kind == 2 ) ? Max( d << level, 1 ) : 1;
	GLenum objTarget = kind == 1 ? GL_TEXTURE_CUBE_MAP_EXT : ( kind == 2 ? GL_TEXTURE_3D : GL_TEXTURE_2D );

	if ( obj->tex && obj->target == objTarget && obj->format == fmt.format && obj->mapping == fmt.mapping
		&& Max( obj->width >> level, 1 ) == w && Max( obj->height >> level, 1 ) == h
		&& ( kind != 2 || Max( obj->depth >> level, 1 ) == d )
		&& ( level > 0 || ( obj->width == w && obj->height == h ) )
		&& obj->renderTarget == obj->wantRenderTarget ) {
		return true;	// compatible, keep it
	}
	if ( level > 0 && obj->tex && obj->target == objTarget ) {
		// a mip level that doesn't fit the existing chain: OpenGL would make the texture incomplete,
		// ignore the level instead of throwing away level 0
		return false;
	}

	nvrhi::TextureDesc desc;
	desc.width = w0;
	desc.height = h0;
	desc.depth = d0;
	desc.arraySize = ( kind == 1 ) ? 6 : 1;
	desc.dimension = ( kind == 1 ) ? nvrhi::TextureDimension::TextureCube :
		( kind == 2 ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D );
	desc.mipLevels = obj->wantRenderTarget ? 1 : VK_MipCount( w0, h0, d0 );
	desc.format = fmt.format;
	desc.defaultComponentMapping = fmt.mapping;
	desc.isRenderTarget = obj->wantRenderTarget && fmt.blockBytes == 0 && kind == 0;
	desc.debugName = "glTexture";
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;

	nvrhi::TextureHandle tex = vkr.device->createTexture( desc );
	if ( !tex ) {
		common->Warning( "Vulkan: couldn't create a %d x %d texture", w0, h0 );
		return false;
	}
	VK_ReleaseTexture( obj->tex, obj->slotUsedSerial );	// Code Modification - Texture Lifetime
	obj->tex = tex;
	obj->target = objTarget;
	obj->format = fmt.format;
	obj->mapping = fmt.mapping;
	obj->width = w0;
	obj->height = h0;
	obj->depth = d0;
	obj->levels = desc.mipLevels;
	obj->definedLevels = 0;
	obj->renderTarget = desc.isRenderTarget;
	obj->descDirty = true;
	return true;
}

// Code Modification - Texture Streaming: the slot the material pass's MIP feedback is indexed by
// (ImageStreaming.cpp). Unlike VK_GetTexture() it doesn't write the descriptor or mark the slot used.
int VK_GLEmu_TextureSlot( unsigned int texnum ) {
	if ( texnum == 0 || texnum >= (unsigned int)vkTextures.Num() || !vkTextures[texnum] ) {
		return -1;
	}
	return vkTextures[texnum]->slot;
}

// Code Modification - Glowing Screens
void VK_GLEmu_AverageColor( unsigned int texnum, float color[4] ) {
	const vkTexObj_t *obj = texnum > 0 && texnum < (unsigned int)vkTextures.Num() ? vkTextures[texnum] : NULL;
	const bool known = obj && ( obj->average[0] != 0.0f || obj->average[1] != 0.0f || obj->average[2] != 0.0f || obj->average[3] != 0.0f );
	for ( int c = 0; c < 4; c++ ) {
		color[c] = known ? obj->average[c] : ( c == 3 ? 1.0f : 0.5f );
	}
}
// End of Code Modification - Glowing Screens
// End of Code Modification - Texture Streaming

static float VK_HalfToFloat( unsigned short h ) {
	int sign = ( h >> 15 ) & 1, exponent = ( h >> 10 ) & 31, mantissa = h & 1023;
	float v;
	if ( exponent == 0 ) {
		v = mantissa / 16777216.0f;							// subnormal: mantissa * 2^-24
	} else if ( exponent == 31 ) {
		v = mantissa ? 0.0f : idMath::INFINITY;				// NaN reads as 0
	} else {
		v = ( 1.0f + mantissa / 1024.0f ) * ldexpf( 1.0f, exponent - 15 );
	}
	return sign ? -v : v;
}

static int VK_AlignUp( int v, int a ) {
	return ( v + a - 1 ) & ~( a - 1 );
}

// converts client pixels of glTexImage / glTexSubImage to tightly packed RGBA8
static void VK_ConvertPixels( byte *out, const void *pixels, int w, int h, int d, GLenum format, GLenum type ) {
	int count = w * h * d;
	if ( !pixels ) {
		memset( out, 0, count * 4 );
		return;
	}

	int comps;
	switch ( format ) {
	case GL_RGBA: case GL_BGRA_EXT: comps = 4; break;
	case GL_RGB: case GL_BGR_EXT: comps = 3; break;
	case GL_LUMINANCE_ALPHA: comps = 2; break;
	default: comps = 1; break;
	}

	int compBytes = 1;
	if ( type == GL_FLOAT ) {
		compBytes = 4;
	} else if ( type == GL_HALF_FLOAT || type == GL_UNSIGNED_SHORT ) {
		compBytes = 2;
	}
	int rowPixels = vkUnpackRowLength > 0 ? vkUnpackRowLength : w;
	int rowBytes = VK_AlignUp( rowPixels * comps * compBytes, vkUnpackAlignment );

	const byte *src = (const byte *)pixels;
	if ( format == GL_RGBA && compBytes == 1 ) {
		// most pictures, and every frame of a video, are in the right order already
		for ( int y = 0; y < h * d; y++ ) {
			memcpy( out + (size_t)y * w * 4, src + (size_t)y * rowBytes, (size_t)w * 4 );
		}
		return;
	}
	for ( int z = 0; z < d; z++ ) {
		for ( int y = 0; y < h; y++ ) {
			const byte *row = src + ( z * h + y ) * rowBytes;
			byte *dst = out + ( ( z * h + y ) * w ) * 4;
			for ( int x = 0; x < w; x++, dst += 4 ) {
				float c[4] = { 0, 0, 0, 1 };
				for ( int i = 0; i < comps; i++ ) {
					const byte *p = row + ( x * comps + i ) * compBytes;
					if ( type == GL_FLOAT ) {
						float f;
						memcpy( &f, p, 4 );
						c[i] = f;
					} else if ( type == GL_HALF_FLOAT ) {
						unsigned short hv;
						memcpy( &hv, p, 2 );
						c[i] = VK_HalfToFloat( hv );
					} else if ( type == GL_UNSIGNED_SHORT ) {
						unsigned short sv;
						memcpy( &sv, p, 2 );
						c[i] = sv / 65535.0f;
					} else {
						c[i] = p[0] / 255.0f;
					}
				}
				float rgba[4];
				switch ( format ) {
				case GL_RGBA: rgba[0] = c[0]; rgba[1] = c[1]; rgba[2] = c[2]; rgba[3] = c[3]; break;
				case GL_BGRA_EXT: rgba[0] = c[2]; rgba[1] = c[1]; rgba[2] = c[0]; rgba[3] = c[3]; break;
				case GL_RGB: rgba[0] = c[0]; rgba[1] = c[1]; rgba[2] = c[2]; rgba[3] = 1; break;
				case GL_BGR_EXT: rgba[0] = c[2]; rgba[1] = c[1]; rgba[2] = c[0]; rgba[3] = 1; break;
				case GL_LUMINANCE_ALPHA: rgba[0] = rgba[1] = rgba[2] = c[0]; rgba[3] = c[1]; break;
				case GL_ALPHA: rgba[0] = rgba[1] = rgba[2] = 0; rgba[3] = c[0]; break;
				case GL_RED: rgba[0] = c[0]; rgba[1] = rgba[2] = 0; rgba[3] = 1; break;
				case GL_GREEN: rgba[1] = c[0]; rgba[0] = rgba[2] = 0; rgba[3] = 1; break;
				case GL_BLUE: rgba[2] = c[0]; rgba[0] = rgba[1] = 0; rgba[3] = 1; break;
				default: rgba[0] = rgba[1] = rgba[2] = c[0]; rgba[3] = 1; break;	// GL_LUMINANCE, GL_INTENSITY
				}
				for ( int i = 0; i < 4; i++ ) {
					dst[i] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( rgba[i] * 255.0f + 0.5f ) );
				}
			}
		}
	}
}

// writes tightly packed data (RGBA8 or BC blocks) into a region of one subresource
static void VK_WriteRegion( vkTexObj_t *obj, int face, int level, int x, int y, int z, int w, int h, int d,
							const byte *data, int blockBytes ) {
	nvrhi::ICommandList *cmd = VK_UploadList();
	int lw = Max( obj->width >> level, 1 );
	int lh = Max( obj->height >> level, 1 );
	int ld = Max( obj->depth >> level, 1 );
	size_t rowPitch, depthPitch;
	if ( blockBytes ) {
		rowPitch = ( ( w + 3 ) / 4 ) * blockBytes;
		depthPitch = rowPitch * ( ( h + 3 ) / 4 );
	} else {
		rowPitch = w * 4;
		depthPitch = rowPitch * h;
	}

	if ( x == 0 && y == 0 && z == 0 && w == lw && h == lh && d == ld ) {
		cmd->writeTexture( obj->tex, face, level, data, rowPitch, depthPitch );
	} else {
		// NVRHI writes whole subresources: stage the region in a temporary texture and copy it over
		nvrhi::TextureDesc desc;
		desc.width = w;
		desc.height = h;
		desc.depth = d;
		desc.dimension = d > 1 ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D;
		desc.format = obj->format;
		desc.debugName = "glTexSubImage";
		desc.initialState = nvrhi::ResourceStates::CopySource;
		desc.keepInitialState = true;
		nvrhi::TextureHandle temp = vkr.device->createTexture( desc );
		if ( !temp ) {
			return;
		}
		cmd->writeTexture( temp, 0, 0, data, rowPitch, depthPitch );
		nvrhi::TextureSlice dst;
		dst.x = x; dst.y = y; dst.z = z;
		dst.width = w; dst.height = h; dst.depth = d;
		dst.mipLevel = level;
		dst.arraySlice = face;
		nvrhi::TextureSlice src;
		src.width = w; src.height = h; src.depth = d;
		cmd->copyTexture( obj->tex, dst, temp, src );
	}
	VK_NoteUpload( depthPitch * d );
}

static void VK_UpdateDescriptor( vkTexObj_t *obj ) {
	if ( !obj->descDirty || !obj->tex ) {
		return;
	}
	// a slot that a recorded or submitted frame read must not change under it: take a new one
	if ( obj->slot < 0 || obj->slotUsedSerial != 0 ) {
		VK_ReleaseSlot( obj->slot, obj->slotUsedSerial );
		obj->slot = VK_AllocSlot();
		obj->slotUsedSerial = 0;
	}
	// only the levels that received data, starting at 0 (images without mipmaps upload level 0 only)
	int levels = 0;
	while ( levels < obj->levels && ( obj->definedLevels & ( 1u << levels ) ) ) {
		levels++;
	}
	levels = Max( levels, 1 );
	nvrhi::TextureSubresourceSet subs( 0, levels, 0, nvrhi::TextureSubresourceSet::AllArraySlices );
	vkr.device->writeDescriptorTable( vkBindlessTable, nvrhi::BindingSetItem::Texture_SRV( obj->slot, obj->tex,
		nvrhi::Format::UNKNOWN, subs ) );
	obj->descDirty = false;
	// Code Modification - Opacity Micromaps
	if ( obj->slot >= (int)vkSlotTextures.size() ) {
		vkSlotTextures.resize( obj->slot + 1, NULL );
	}
	vkSlotTextures[obj->slot] = obj->tex;
}

// valid for a slot VK_GetTexture() returned in this frame
nvrhi::ITexture *VK_GLEmu_SlotTexture( int slot ) {
	return slot >= 0 && slot < (int)vkSlotTextures.size() ? vkSlotTextures[slot] : NULL;
}
// End of Code Modification - Opacity Micromaps

static int VK_SamplerIndex( const vkTexObj_t *obj ) {
	int filter;
	switch ( obj->minFilter ) {
	case GL_NEAREST:
	case GL_NEAREST_MIPMAP_NEAREST:
		filter = VKR_FILTER_NEAREST;
		break;
	case GL_LINEAR:
		filter = VKR_FILTER_LINEAR;
		break;
	default:
		filter = obj->anisotropy > 1.0f ? VKR_FILTER_ANISOTROPIC : VKR_FILTER_TRILINEAR;
		break;
	}
	if ( obj->magFilter == GL_NEAREST && filter != VKR_FILTER_NEAREST ) {
		filter = VKR_FILTER_NEAREST;	// e.g. fonts and console images that want sharp texels
	}
	int wrap[2];
	GLint modes[2] = { obj->wrapS, obj->wrapT };
	for ( int i = 0; i < 2; i++ ) {
		if ( modes[i] == GL_CLAMP_TO_EDGE || modes[i] == GL_CLAMP ) {
			wrap[i] = VKR_WRAP_CLAMP;
		} else if ( modes[i] == GL_CLAMP_TO_BORDER ) {
			wrap[i] = VKR_WRAP_BORDER;
		} else {
			wrap[i] = VKR_WRAP_REPEAT;
		}
	}
	if ( obj->target == GL_TEXTURE_CUBE_MAP_EXT ) {
		wrap[0] = wrap[1] = VKR_WRAP_CLAMP;
	}
	return filter * VKR_NUM_WRAPS * VKR_NUM_WRAPS + wrap[0] * VKR_NUM_WRAPS + wrap[1];
}

vkTextureRef_t VK_GetTexture( unsigned int texnum ) {
	vkTexObj_t *obj = NULL;
	if ( texnum > 0 && texnum < (unsigned int)vkTextures.Num() ) {
		obj = vkTextures[texnum];
	}
	if ( !obj || !obj->tex || !obj->definedLevels ) {
		bool cube = obj && obj->target == GL_TEXTURE_CUBE_MAP_EXT;
		return VK_WhiteTexture( cube );
	}
	VK_UpdateDescriptor( obj );
	obj->slotUsedSerial = vkr.frameSerial;

	vkTextureRef_t ref;
	ref.slot = obj->slot;
	ref.sampler = VK_SamplerIndex( obj );
	ref.cube = obj->target == GL_TEXTURE_CUBE_MAP_EXT;
	ref.is3D = obj->target == GL_TEXTURE_3D;
	return ref;
}

vkTextureRef_t VK_WhiteTexture( bool cube ) {
	vkTexObj_t *obj = vkTextures[cube ? vkWhiteCube : vkWhite2D];
	VK_UpdateDescriptor( obj );
	obj->slotUsedSerial = vkr.frameSerial;
	vkTextureRef_t ref;
	ref.slot = obj->slot;
	ref.sampler = VKR_FILTER_LINEAR * VKR_NUM_WRAPS * VKR_NUM_WRAPS;
	ref.cube = cube;
	ref.is3D = false;
	return ref;
}

// Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////////////
// the handle keeps the texture alive, so a new texture can never reuse its address while the slot names it
static struct {
	nvrhi::TextureHandle	texture;
	int						slot;
} vkExternal[VK_GLEMU_EXTERNAL_KEYS];

static void VK_GLEmu_ResetExternal( void ) {
	for ( int i = 0; i < VK_GLEMU_EXTERNAL_KEYS; i++ ) {
		vkExternal[i].texture = nullptr;
		vkExternal[i].slot = -1;
	}
}

int VK_GLEmu_ExternalSlot( int key, nvrhi::ITexture *texture ) {
	if ( key < 0 || key >= VK_GLEMU_EXTERNAL_KEYS || !texture || !vkBindlessTable ) {
		return -1;
	}
	if ( vkExternal[key].texture != texture || vkExternal[key].slot < 0 ) {
		// frames in flight may still read the old descriptor: it goes back to the pool when they finish
		if ( vkExternal[key].slot >= 0 ) {
			VK_ReleaseSlot( vkExternal[key].slot, vkr.frameSerial );
			VK_ReleaseTexture( vkExternal[key].texture, vkr.frameSerial );	// Code Modification - Texture Lifetime
		}
		vkExternal[key].slot = VK_AllocSlot();
		vkExternal[key].texture = texture;
		vkr.device->writeDescriptorTable( vkBindlessTable, nvrhi::BindingSetItem::Texture_SRV( vkExternal[key].slot, texture ) );
	}
	return vkExternal[key].slot;
}
// End of Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////

nvrhi::IBindingLayout *VK_BindlessLayout( void ) {
	return vkBindlessLayout;
}

nvrhi::IDescriptorTable *VK_BindlessTable( void ) {
	return vkBindlessTable;
}

nvrhi::ISampler *VK_Sampler( int index ) {
	return vkSamplers[index];
}

/*
================================================================================================

	Emulated entry points

================================================================================================
*/

static void APIENTRY vkGL_GenTextures( GLsizei n, GLuint *textures ) {
	for ( int i = 0; i < n; i++ ) {
		int name;
		if ( vkFreeNames.Num() ) {
			name = vkFreeNames[vkFreeNames.Num() - 1];
			vkFreeNames.RemoveIndex( vkFreeNames.Num() - 1 );
		} else {
			if ( vkTextures.Num() == 0 ) {
				vkTextures.Append( NULL );	// name 0 is "no texture"
			}
			name = vkTextures.Append( NULL );
		}
		vkTexObj_t *obj = new vkTexObj_t;
		obj->allocated = true;
		obj->target = 0;
		obj->format = nvrhi::Format::UNKNOWN;
		obj->width = obj->height = obj->depth = 0;
		obj->levels = 0;
		obj->definedLevels = 0;
		obj->renderTarget = obj->wantRenderTarget = false;
		obj->slot = -1;
		obj->descDirty = true;
		obj->slotUsedSerial = 0;
		obj->minFilter = GL_NEAREST_MIPMAP_LINEAR;	// OpenGL's defaults
		obj->magFilter = GL_LINEAR;
		obj->wrapS = obj->wrapT = GL_REPEAT;
		obj->anisotropy = 1.0f;
		// Code Modification - Glowing Screens: "not known" until the pixels arrive. BC7 and copied pictures never set it: what
		// was in the memory (even NaN) became the light of a monitor, and whole rooms turned green, blue or white
		memset( obj->average, 0, sizeof( obj->average ) );
		// End of Code Modification - Glowing Screens
		vkTextures[name] = obj;
		textures[i] = name;
	}
}

static void APIENTRY vkGL_DeleteTextures( GLsizei n, const GLuint *textures ) {
	for ( int i = 0; i < n; i++ ) {
		GLuint name = textures[i];
		if ( name == 0 || name >= (GLuint)vkTextures.Num() || !vkTextures[name] ) {
			continue;
		}
		vkTexObj_t *obj = vkTextures[name];
		VK_ReleaseSlot( obj->slot, obj->slotUsedSerial );
		VK_ReleaseTexture( obj->tex, obj->slotUsedSerial );	// Code Modification - Texture Lifetime
		delete obj;
		vkTextures[name] = NULL;
		vkFreeNames.Append( name );
		for ( int u = 0; u < 32; u++ ) {
			for ( int k = 0; k < 3; k++ ) {
				if ( vkBound[u][k] == name ) {
					vkBound[u][k] = 0;
				}
			}
		}
	}
}

static GLboolean APIENTRY vkGL_IsTexture( GLuint texture ) {
	return ( texture > 0 && texture < (GLuint)vkTextures.Num() && vkTextures[texture] ) ? GL_TRUE : GL_FALSE;
}

static void APIENTRY vkGL_BindTexture( GLenum target, GLuint texture ) {
	vkBound[vkActiveUnit][VK_TargetKind( target )] = texture;
}

static void APIENTRY vkGL_ActiveTexture( GLenum texture ) {
	vkActiveUnit = idMath::ClampInt( 0, 31, (int)( texture - GL_TEXTURE0_ARB ) );
}

static void APIENTRY vkGL_PixelStorei( GLenum pname, GLint param ) {
	if ( pname == GL_UNPACK_ALIGNMENT ) {
		vkUnpackAlignment = Max( param, 1 );
	} else if ( pname == GL_PACK_ALIGNMENT ) {
		vkPackAlignment = Max( param, 1 );
	} else if ( pname == GL_UNPACK_ROW_LENGTH ) {
		vkUnpackRowLength = Max( param, 0 );
	}
}

// Code Modification - Vulkan Texture Compression /////////////////////////////////////////////////////////
// OpenGL drivers block compressed an uncompressed glTexImage2D when the engine asked for a DXT internal
// format (image_useCompression 1, the default); this emulation used to store those images as RGBA8, four to
// eight times their size: with the remaster's upscaled textures that filled 11.5 GB of video memory. Now
// bc_compress.comp encodes them on the GPU: DXT1 RGB requests as BC1, every other compressed request (DXT1
// with alpha, DXT3, DXT5 and the RXGB normal maps, BPTC) as BC3, which keeps any alpha. Images the engine
// keeps uncompressed (image_useCompression 0, TD_HIGH_QUALITY, render targets, 3D) are not touched.
// Cost: one dispatch and two small temporary textures per uploaded level, at load time; sampling BC is
// cheaper than RGBA8. Quality: a fast encoder (bounding box endpoints), a little below the old drivers'.
idCVar r_vkCompressTextures( "r_vkCompressTextures", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan: block compress (BC1 / BC3) the images the engine asks to have compressed (image_useCompression); "
	"0 = keep them uncompressed; takes effect for images loaded afterwards (vid_restart or reloadImages)" );

typedef struct {
	int32_t		size[4];	// width, height, mode (1 = BC1, 3 = BC3), unused
} vkCompressPush_t;

static struct {
	bool							ready;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::ComputePipelineHandle	pipeline;
	nvrhi::TextureHandle			dummyBC1, dummyBC3;	// the output that a dispatch doesn't write
} vkCompress;

static void VK_Compress_Init( void ) {
	vkCompress.ready = false;
	const vkShaderBinary_t *bin = VK_FindShaderBinary( "bc_compress.comp" );
	if ( !bin ) {
		common->Warning( "Vulkan: shader bc_compress.comp is missing, textures stay uncompressed" );
		return;
	}
	nvrhi::ShaderHandle cs = vkr.device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Compute ), bin->code, bin->size );
	nvrhi::BindingLayoutDesc layout;
	layout.visibility = nvrhi::ShaderType::Compute;
	layout.bindingOffsets.setShaderResourceOffset( 0 ).setSamplerOffset( 128 ).setConstantBufferOffset( 256 ).setUnorderedAccessViewOffset( 384 );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 0 ) );
	layout.addItem( nvrhi::BindingLayoutItem::Texture_UAV( 1 ) );
	layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkCompressPush_t ) ) );
	vkCompress.layout = vkr.device->createBindingLayout( layout );
	nvrhi::ComputePipelineDesc desc;
	desc.setComputeShader( cs ).addBindingLayout( vkCompress.layout );
	vkCompress.pipeline = cs && vkCompress.layout ? vkr.device->createComputePipeline( desc ) : nullptr;
	nvrhi::TextureDesc d;
	d.width = d.height = 1;
	d.isUAV = true;
	d.initialState = nvrhi::ResourceStates::UnorderedAccess;
	d.keepInitialState = true;
	d.format = nvrhi::Format::RG32_UINT;
	d.debugName = "BC1 dummy";
	vkCompress.dummyBC1 = vkr.device->createTexture( d );
	d.format = nvrhi::Format::RGBA32_UINT;
	d.debugName = "BC3 dummy";
	vkCompress.dummyBC3 = vkr.device->createTexture( d );
	vkCompress.ready = vkCompress.pipeline && vkCompress.dummyBC1 && vkCompress.dummyBC3;
	if ( !vkCompress.ready ) {
		common->Warning( "Vulkan: the texture compression pipeline failed, textures stay uncompressed" );
	}
}

static void VK_Compress_Shutdown( void ) {
	vkCompress.ready = false;
	vkCompress.pipeline = nullptr;
	vkCompress.layout = nullptr;
	vkCompress.dummyBC1 = vkCompress.dummyBC3 = nullptr;
}

// the format an uncompressed upload with this compressed internal format is encoded to
static bool VK_Compress_Format( GLint internalFormat, vkFormatInfo_t &fmt ) {
	if ( !vkCompress.ready || !r_vkCompressTextures.GetBool() ) {
		return false;
	}
	if ( internalFormat == GL_COMPRESSED_RGB_S3TC_DXT1_EXT ) {
		fmt = VK_FormatForInternal( GL_COMPRESSED_RGB_S3TC_DXT1_EXT );	// BC1, alpha reads 1
		return true;
	}
	fmt = VK_FormatForInternal( GL_COMPRESSED_RGBA_S3TC_DXT5_EXT );	// BC3: keeps any alpha the request had
	return true;
}

// encodes one level of RGBA8 pixels into the compressed texture (face of a cube, or 0)
static bool VK_Compress_Write( vkTexObj_t *obj, int face, int level, int w, int h, const byte *rgba ) {
	nvrhi::ICommandList *cmd = VK_UploadList();
	const bool bc3 = obj->format == nvrhi::Format::BC3_UNORM;
	const int bw = ( w + 3 ) / 4, bh = ( h + 3 ) / 4;
	// a level that ends in partial blocks (small mipmaps, odd sizes) can't take the GPU encoder's block copy:
	// encode it on the CPU (few blocks)
	if ( ( w & 3 ) || ( h & 3 ) ) {
		const int blockBytes = bc3 ? 16 : 8;
		byte *data = (byte *)Mem_Alloc( bw * bh * blockBytes );
		vkbc::EncodeLevel( rgba, w, h, bc3, data );
		VK_WriteRegion( obj, face, level, 0, 0, 0, w, h, 1, data, blockBytes );
		Mem_Free( data );
		return true;
	}

	nvrhi::TextureDesc sd;
	sd.width = w;
	sd.height = h;
	sd.format = nvrhi::Format::RGBA8_UNORM;
	sd.debugName = "BC source";
	sd.initialState = nvrhi::ResourceStates::ShaderResource;
	sd.keepInitialState = true;
	nvrhi::TextureHandle source = vkr.device->createTexture( sd );

	nvrhi::TextureDesc bd;
	bd.width = bw;
	bd.height = bh;
	bd.format = bc3 ? nvrhi::Format::RGBA32_UINT : nvrhi::Format::RG32_UINT;
	bd.isUAV = true;
	bd.debugName = "BC blocks";
	bd.initialState = nvrhi::ResourceStates::UnorderedAccess;
	bd.keepInitialState = true;
	nvrhi::TextureHandle blocks = vkr.device->createTexture( bd );
	if ( !source || !blocks ) {
		return false;
	}
	nvrhi::BindingSetDesc set;
	set.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, source ) );
	set.addItem( nvrhi::BindingSetItem::Texture_UAV( 0, bc3 ? vkCompress.dummyBC1.Get() : blocks.Get() ) );
	set.addItem( nvrhi::BindingSetItem::Texture_UAV( 1, bc3 ? blocks.Get() : vkCompress.dummyBC3.Get() ) );
	set.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, sizeof( vkCompressPush_t ) ) );
	nvrhi::BindingSetHandle bindings = vkr.device->createBindingSet( set, vkCompress.layout );
	if ( !bindings ) {
		return false;
	}

	cmd->writeTexture( source, 0, 0, rgba, (size_t)w * 4, (size_t)w * 4 * h );
	nvrhi::ComputeState state;
	state.pipeline = vkCompress.pipeline;
	state.bindings = { bindings };
	cmd->setComputeState( state );
	vkCompressPush_t push = { { w, h, bc3 ? 3 : 1, 0 } };
	cmd->setPushConstants( &push, sizeof( push ) );
	cmd->dispatch( ( bw + 7 ) / 8, ( bh + 7 ) / 8, 1 );
	// an integer texel per block copies into the compressed level (Vulkan's size compatible copy)
	nvrhi::TextureSlice dst;
	dst.mipLevel = level;
	dst.arraySlice = face;
	nvrhi::TextureSlice src;
	src.width = bw;
	src.height = bh;
	cmd->copyTexture( obj->tex, dst, blocks, src );
	VK_NoteUpload( (size_t)w * h * 4 );
	return true;
}
// End of Code Modification - Vulkan Texture Compression /////////////////////////////////////////////////

// Code Modification - Glowing Screens: what a picture looks like from afar, for the light a screen gives (GlassReflections.cpp). A few
// hundred samples of the largest level, so it costs nothing worth measuring.
static void VK_AverageOfPixels( vkTexObj_t *obj, const byte *rgba, int width, int height ) {
	const int stepX = Max( 1, width / 16 ), stepY = Max( 1, height / 16 );
	float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	int count = 0;
	for ( int y = stepY / 2; y < height; y += stepY ) {
		for ( int x = stepX / 2; x < width; x += stepX, count++ ) {
			const byte *p = rgba + ( y * width + x ) * 4;
			for ( int c = 0; c < 4; c++ ) {
				sum[c] += p[c];
			}
		}
	}
	for ( int c = 0; c < 4 && count > 0; c++ ) {
		obj->average[c] = sum[c] / ( 255.0f * count );
	}
}

// BC1, BC2 and BC3: the middle of each block's end colours. BC7 stays "not known". BC2 (half of id's precompressed files) counts
// its alpha as solid: its 16 values per block aren't worth reading for this.
static void VK_AverageOfBlocks( vkTexObj_t *obj, const byte *data, int width, int height, int blockBytes, bool endAlpha ) {
	const int bw = ( width + 3 ) / 4, bh = ( height + 3 ) / 4;
	const int stepX = Max( 1, bw / 16 ), stepY = Max( 1, bh / 16 );
	float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	int count = 0;
	for ( int y = stepY / 2; y < bh; y += stepY ) {
		for ( int x = stepX / 2; x < bw; x += stepX, count++ ) {
			const byte *block = data + ( y * bw + x ) * blockBytes;
			const byte *colors = blockBytes == 16 ? block + 8 : block;
			for ( int e = 0; e < 2; e++ ) {
				const int c = colors[e * 2] | ( colors[e * 2 + 1] << 8 );
				sum[0] += ( c >> 11 ) * ( 0.5f / 31.0f );
				sum[1] += ( ( c >> 5 ) & 63 ) * ( 0.5f / 63.0f );
				sum[2] += ( c & 31 ) * ( 0.5f / 31.0f );
			}
			sum[3] += endAlpha ? ( block[0] + block[1] ) * ( 0.5f / 255.0f ) : 1.0f;
		}
	}
	for ( int c = 0; c < 4 && count > 0; c++ ) {
		obj->average[c] = sum[c] / count;
	}
}
// End of Code Modification - Glowing Screens

// Code Modification - Image Load Profiling: times every upload for imageLoadStats
static void VK_TexImageTimed( GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth,
							  GLenum format, GLenum type, const GLvoid *pixels );
static void VK_TexImage( GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth,
						 GLenum format, GLenum type, const GLvoid *pixels ) {
	double start = Sys_MillisecondsPrecise();
	VK_TexImageTimed( target, level, internalformat, width, height, depth, format, type, pixels );
	imageLoadStats.uploadMs += Sys_MillisecondsPrecise() - start;
}
// End of Code Modification - Image Load Profiling

static void VK_TexImageTimed( GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth,
							  GLenum format, GLenum type, const GLvoid *pixels ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj || width <= 0 || height <= 0 || depth <= 0 || level < 0 || level > 15 ) {
		return;
	}
	vkFormatInfo_t fmt = VK_FormatForInternal( internalformat );
	// Code Modification - Vulkan Texture Compression: uncompressed data for a compressed format is encoded on
	// the GPU (2D and cube images that aren't render targets), else stored as RGBA8 as before
	bool encode = false;
	if ( fmt.blockBytes ) {
		encode = depth == 1 && VK_TargetKind( target ) != 2 && !obj->wantRenderTarget && VK_Compress_Format( internalformat, fmt );
		if ( !encode ) {
			fmt = VK_FormatForInternal( GL_RGBA8 );	// uncompressed data for a compressed format: let it be RGBA8
		}
	}
	// End of Code Modification - Vulkan Texture Compression
	if ( !VK_DefineTexture( obj, target, fmt, width, height, depth, level ) || level >= obj->levels ) {
		return;
	}
	if ( pixels ) {
		byte *rgba = (byte *)Mem_Alloc( width * height * depth * 4 );
		VK_ConvertPixels( rgba, pixels, width, height, depth, format, type );
		// Code Modification - Glowing Screens
		if ( level == 0 ) {
			VK_AverageOfPixels( obj, rgba, width, height );
		}
		// End of Code Modification - Glowing Screens
		// Code Modification - Vulkan Texture Compression
		if ( encode ) {
			if ( !VK_Compress_Write( obj, VK_CubeFace( target ), level, width, height, rgba ) ) {
				common->Warning( "Vulkan: couldn't compress a %d x %d texture level", width, height );
			}
		} else
		// End of Code Modification - Vulkan Texture Compression
		VK_WriteRegion( obj, VK_CubeFace( target ), level, 0, 0, 0, width, height, depth, rgba, 0 );
		Mem_Free( rgba );
	}
	if ( !( obj->definedLevels & ( 1u << level ) ) ) {
		obj->definedLevels |= 1u << level;
		obj->descDirty = true;
	}
}

static void APIENTRY vkGL_TexImage2D( GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
									  GLint border, GLenum format, GLenum type, const GLvoid *pixels ) {
	VK_TexImage( target, level, internalformat, width, height, 1, format, type, pixels );
}

static void APIENTRY vkGL_TexImage3D( GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
									  GLsizei depth, GLint border, GLenum format, GLenum type, const GLvoid *pixels ) {
	VK_TexImage( target, level, internalformat, width, height, depth, format, type, pixels );
}

static void APIENTRY vkGL_CompressedTexImage2D( GLenum target, GLint level, GLenum internalformat, GLsizei width,
												GLsizei height, GLint border, GLsizei imageSize, const GLvoid *data ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj || width <= 0 || height <= 0 || level < 0 || level > 15 ) {
		return;
	}
	vkFormatInfo_t fmt = VK_FormatForInternal( internalformat );
	if ( !fmt.blockBytes ) {
		return;
	}
	if ( !VK_DefineTexture( obj, target, fmt, width, height, 1, level ) || level >= obj->levels ) {
		return;
	}
	int needed = ( ( width + 3 ) / 4 ) * ( ( height + 3 ) / 4 ) * fmt.blockBytes;
	if ( data && imageSize >= needed ) {
		// Code Modification - Glowing Screens
		if ( level == 0 && ( fmt.format == nvrhi::Format::BC1_UNORM || fmt.format == nvrhi::Format::BC2_UNORM || fmt.format == nvrhi::Format::BC3_UNORM ) ) {
			VK_AverageOfBlocks( obj, (const byte *)data, width, height, fmt.blockBytes, fmt.format == nvrhi::Format::BC3_UNORM );
		}
		// End of Code Modification - Glowing Screens
		VK_WriteRegion( obj, VK_CubeFace( target ), level, 0, 0, 0, width, height, 1, (const byte *)data, fmt.blockBytes );
	}
	if ( !( obj->definedLevels & ( 1u << level ) ) ) {
		obj->definedLevels |= 1u << level;
		obj->descDirty = true;
	}
}

static void APIENTRY vkGL_TexSubImage2D( GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
										 GLsizei height, GLenum format, GLenum type, const GLvoid *pixels ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj || !obj->tex || !pixels || width <= 0 || height <= 0 || level < 0 || level >= obj->levels ) {
		return;
	}
	int lw = Max( obj->width >> level, 1 ), lh = Max( obj->height >> level, 1 );
	if ( xoffset < 0 || yoffset < 0 || xoffset + width > lw || yoffset + height > lh ) {
		return;
	}
	if ( obj->format != nvrhi::Format::RGBA8_UNORM ) {
		return;		// sub uploads into compressed textures don't happen in the engine
	}
	byte *rgba = (byte *)Mem_Alloc( width * height * 4 );
	VK_ConvertPixels( rgba, pixels, width, height, 1, format, type );
	VK_WriteRegion( obj, VK_CubeFace( target ), level, xoffset, yoffset, 0, width, height, 1, rgba, 0 );
	Mem_Free( rgba );
	if ( !( obj->definedLevels & ( 1u << level ) ) ) {
		obj->definedLevels |= 1u << level;
		obj->descDirty = true;
	}
}

// copies from the window framebuffer (the engine never reads other framebuffers through GL)
static void VK_CopyFromScreen( vkTexObj_t *obj, int face, int level, int xoffset, int yoffset, int x, int y, int w, int h ) {
	if ( !vkr.backColor || w <= 0 || h <= 0 ) {
		return;
	}
	VK_Backend_CopyToTexture( obj->tex, level, face, xoffset, yoffset, vkr.backColor, x, y, w, h );
	if ( !( obj->definedLevels & ( 1u << level ) ) ) {
		obj->definedLevels |= 1u << level;
		obj->descDirty = true;
	}
}

static bool VK_IsDepthFormat( GLint internalformat ) {
	return internalformat == GL_DEPTH_COMPONENT || internalformat == GL_DEPTH_COMPONENT16
		|| internalformat == GL_DEPTH_COMPONENT24 || internalformat == GL_DEPTH_COMPONENT32
		|| internalformat == 0x84F9 /* GL_DEPTH_STENCIL */ || internalformat == 0x88F0 /* GL_DEPTH24_STENCIL8 */;
}

static void APIENTRY vkGL_CopyTexImage2D( GLenum target, GLint level, GLenum internalformat, GLint x, GLint y,
										  GLsizei width, GLsizei height, GLint border ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj || width <= 0 || height <= 0 || level != 0 || VK_TargetKind( target ) != 0 ) {
		return;
	}
	if ( VK_IsDepthFormat( internalformat ) ) {
		// _currentDepth (soft particles of the old renderer): the new renderer reads its own depth buffer
		return;
	}
	obj->wantRenderTarget = true;
	if ( !VK_DefineTexture( obj, target, VK_FormatForInternal( internalformat ), width, height, 1, 0 ) ) {
		return;
	}
	VK_CopyFromScreen( obj, 0, 0, 0, 0, x, y, width, height );
}

static void APIENTRY vkGL_CopyTexSubImage2D( GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y,
											 GLsizei width, GLsizei height ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj || !obj->tex || level != 0 || VK_TargetKind( target ) != 0 ) {
		return;
	}
	if ( !obj->renderTarget ) {
		// first copy into a texture made with glTexImage2D: recreate it as render target
		obj->wantRenderTarget = true;
		vkFormatInfo_t fmt;
		fmt.format = nvrhi::Format::RGBA8_UNORM;
		fmt.mapping = obj->mapping;
		fmt.blockBytes = 0;
		int w = obj->width, h = obj->height;
		VK_ReleaseTexture( obj->tex, obj->slotUsedSerial );	// Code Modification - Texture Lifetime
		if ( !VK_DefineTexture( obj, GL_TEXTURE_2D, fmt, w, h, 1, 0 ) ) {
			return;
		}
	}
	if ( xoffset < 0 || yoffset < 0 || xoffset + width > obj->width || yoffset + height > obj->height ) {
		return;
	}
	VK_CopyFromScreen( obj, 0, 0, xoffset, yoffset, x, y, width, height );
}

static void APIENTRY vkGL_TexParameteri( GLenum target, GLenum pname, GLint param ) {
	vkTexObj_t *obj = VK_BoundTexture( target );
	if ( !obj ) {
		return;
	}
	switch ( pname ) {
	case GL_TEXTURE_MIN_FILTER: obj->minFilter = param; break;
	case GL_TEXTURE_MAG_FILTER: obj->magFilter = param; break;
	case GL_TEXTURE_WRAP_S: obj->wrapS = param; break;
	case GL_TEXTURE_WRAP_T: obj->wrapT = param; break;
	case GL_TEXTURE_MAX_ANISOTROPY_EXT: obj->anisotropy = (float)param; break;
	default: break;
	}
}

static void APIENTRY vkGL_TexParameterf( GLenum target, GLenum pname, GLfloat param ) {
	if ( pname == GL_TEXTURE_MAX_ANISOTROPY_EXT ) {
		vkTexObj_t *obj = VK_BoundTexture( target );
		if ( obj ) {
			obj->anisotropy = param;
		}
		return;
	}
	vkGL_TexParameteri( target, pname, (GLint)param );
}

static void APIENTRY vkGL_TexParameteriv( GLenum target, GLenum pname, const GLint *params ) {
	if ( params ) {
		vkGL_TexParameteri( target, pname, params[0] );
	}
}

static void APIENTRY vkGL_TexParameterfv( GLenum target, GLenum pname, const GLfloat *params ) {
	if ( params && pname != GL_TEXTURE_BORDER_COLOR ) {
		vkGL_TexParameterf( target, pname, params[0] );
	}
}

static void APIENTRY vkGL_ReadPixels( GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLvoid *pixels ) {
	if ( !pixels || width <= 0 || height <= 0 ) {
		return;
	}
	int comps = ( format == GL_RGBA || format == GL_BGRA_EXT ) ? 4 : ( format == GL_RGB || format == GL_BGR_EXT ? 3 : 1 );
	int rowBytes = VK_AlignUp( width * comps, vkPackAlignment );
	memset( pixels, 0, rowBytes * height );
	if ( !vkr.backColor || type != GL_UNSIGNED_BYTE || ( comps == 1 && format != GL_ALPHA && format != GL_RED
		&& format != GL_GREEN && format != GL_BLUE && format != GL_LUMINANCE ) ) {
		return;		// depth / stencil reads (debug tools) give zeros
	}

	// clip to the framebuffer
	int x0 = Max( x, 0 ), y0 = Max( y, 0 );
	int x1 = Min( x + width, vkr.width ), y1 = Min( y + height, vkr.height );
	if ( x0 >= x1 || y0 >= y1 ) {
		return;
	}
	int cw = x1 - x0, ch = y1 - y0;

	nvrhi::TextureDesc desc;
	desc.width = cw;
	desc.height = ch;
	// Code Modification - Vulkan Renderer Stage 9: the window framebuffer is RGBA16F (HDR post chain), a copy
	// needs a staging texture of the same format; the halves become clamped bytes below
	desc.format = nvrhi::Format::RGBA16_FLOAT;
	// End of Code Modification - Vulkan Renderer Stage 9
	desc.debugName = "glReadPixels";
	nvrhi::StagingTextureHandle staging = vkr.device->createStagingTexture( desc, nvrhi::CpuAccessMode::Read );
	if ( !staging ) {
		return;
	}
	nvrhi::Rect r = VK_GLRectToTopDown( x0, y0, cw, ch, vkr.height );
	nvrhi::TextureSlice src;
	src.x = r.minX;
	src.y = r.minY;
	src.width = cw;
	src.height = ch;
	nvrhi::TextureSlice dst;
	dst.width = cw;
	dst.height = ch;
	VK_FrameList()->copyTexture( staging, dst, vkr.backColor, src );
	VK_SubmitAndWait();

	size_t pitch = 0;
	const byte *mapped = (const byte *)vkr.device->mapStagingTexture( staging, dst, nvrhi::CpuAccessMode::Read, &pitch );
	if ( !mapped ) {
		return;
	}
	for ( int j = 0; j < ch; j++ ) {
		// OpenGL rows go bottom up
		const byte *srow = mapped + ( ch - 1 - j ) * pitch;
		byte *drow = (byte *)pixels + ( y0 - y + j ) * rowBytes + ( x0 - x ) * comps;
		for ( int i = 0; i < cw; i++ ) {
			// Code Modification - Vulkan Renderer Stage 9: four halves per pixel to four bytes
			const unsigned short *h = (const unsigned short *)( srow + i * 8 );
			byte s[4];
			for ( int c = 0; c < 4; c++ ) {
				float f = VK_HalfToFloat( h[c] );
				f = f > 0.0f ? ( f < 1.0f ? f : 1.0f ) : 0.0f;
				s[c] = (byte)( f * 255.0f + 0.5f );
			}
			// End of Code Modification - Vulkan Renderer Stage 9
			byte *d = drow + i * comps;
			switch ( format ) {
			case GL_RGBA: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; break;
			case GL_BGRA_EXT: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3]; break;
			case GL_RGB: d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; break;
			case GL_BGR_EXT: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; break;
			case GL_ALPHA: d[0] = s[3]; break;
			case GL_GREEN: d[0] = s[1]; break;
			case GL_BLUE: d[0] = s[2]; break;
			default: d[0] = s[0]; break;
			}
		}
	}
	vkr.device->unmapStagingTexture( staging );
}

static const GLubyte * APIENTRY vkGL_GetString( GLenum name ) {
	static char renderer[300];
	switch ( name ) {
	case GL_VENDOR:
		return (const GLubyte *)"Vulkan";
	case GL_RENDERER:
		idStr::snPrintf( renderer, sizeof( renderer ), "%s (Vulkan renderer)", vkr.deviceName );
		return (const GLubyte *)renderer;
	case GL_VERSION:
		return (const GLubyte *)vkr.apiVersion;
	default:
		return (const GLubyte *)"";
	}
}

static void APIENTRY vkGL_GetIntegerv( GLenum pname, GLint *params ) {
	if ( !params ) {
		return;
	}
	switch ( pname ) {
	case GL_MAX_TEXTURE_SIZE: params[0] = 16384; break;
	case GL_MAX_TEXTURE_UNITS_ARB: params[0] = 8; break;
	case GL_MAX_TEXTURE_COORDS_ARB: params[0] = 8; break;
	case GL_MAX_TEXTURE_IMAGE_UNITS_ARB: params[0] = 16; break;
	case GL_VIEWPORT:
		params[0] = 0; params[1] = 0; params[2] = glConfig.vidWidth; params[3] = glConfig.vidHeight;
		break;
	case GL_UNPACK_ALIGNMENT: params[0] = vkUnpackAlignment; break;
	case GL_PACK_ALIGNMENT: params[0] = vkPackAlignment; break;
	case GL_TEXTURE_BINDING_2D: params[0] = vkBound[vkActiveUnit][0]; break;
	// ARB program loading (draw_arb2.cpp) treats -1 as "no error"
	case GL_PROGRAM_ERROR_POSITION_ARB: params[0] = -1; break;
	default: params[0] = 0; break;
	}
}

static void APIENTRY vkGL_GetFloatv( GLenum pname, GLfloat *params ) {
	if ( !params ) {
		return;
	}
	if ( pname == GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT ) {
		params[0] = vkr.maxAnisotropy;
		return;
	}
	GLint i = 0;
	vkGL_GetIntegerv( pname, &i );
	params[0] = (float)i;
}

static void APIENTRY vkGL_Finish( void ) {
	// glFinish is only used for timing (r_finish), waiting here would only slow things down
}

void VK_GLEmu_InstallProcs( void ) {
	// everything does nothing first...
#define QGLPROC( name, rettype, args ) VK_NULLPROC( q##name );
#include "renderer/qgl_proc.h"
#undef QGLPROC
	VK_NULLPROC( qglMultiTexCoord2fARB );
	VK_NULLPROC( qglMultiTexCoord2fvARB );
	VK_NULLPROC( qglClientActiveTextureARB );
	VK_NULLPROC( qglBindBufferARB );
	VK_NULLPROC( qglDeleteBuffersARB );
	VK_NULLPROC( qglGenBuffersARB );
	VK_NULLPROC( qglIsBufferARB );
	VK_NULLPROC( qglBufferDataARB );
	VK_NULLPROC( qglBufferSubDataARB );
	VK_NULLPROC( qglGetBufferSubDataARB );
	VK_NULLPROC( qglMapBufferARB );
	VK_NULLPROC( qglUnmapBufferARB );
	VK_NULLPROC( qglGetBufferParameterivARB );
	VK_NULLPROC( qglGetBufferPointervARB );
	VK_NULLPROC( qglColorTableEXT );
	VK_NULLPROC( qglActiveStencilFaceEXT );
	VK_NULLPROC( qglStencilOpSeparate );
	VK_NULLPROC( qglGetCompressedTexImageARB );
	VK_NULLPROC( qglVertexAttribPointerARB );
	VK_NULLPROC( qglEnableVertexAttribArrayARB );
	VK_NULLPROC( qglDisableVertexAttribArrayARB );
	VK_NULLPROC( qglProgramStringARB );
	VK_NULLPROC( qglBindProgramARB );
	VK_NULLPROC( qglGenProgramsARB );
	VK_NULLPROC( qglProgramEnvParameter4fvARB );
	VK_NULLPROC( qglProgramLocalParameter4fvARB );
	VK_NULLPROC( qglDepthBoundsEXT );
	VK_NULLPROC( qglDebugMessageCallbackARB );

	// ...then the texture object emulation
	qglGenTextures = vkGL_GenTextures;
	qglDeleteTextures = vkGL_DeleteTextures;
	qglIsTexture = vkGL_IsTexture;
	qglBindTexture = vkGL_BindTexture;
	qglActiveTextureARB = vkGL_ActiveTexture;
	qglPixelStorei = vkGL_PixelStorei;
	qglTexImage2D = vkGL_TexImage2D;
	qglTexImage3D = vkGL_TexImage3D;
	qglCompressedTexImage2DARB = vkGL_CompressedTexImage2D;
	qglTexSubImage2D = vkGL_TexSubImage2D;
	qglCopyTexImage2D = vkGL_CopyTexImage2D;
	qglCopyTexSubImage2D = vkGL_CopyTexSubImage2D;
	qglTexParameteri = vkGL_TexParameteri;
	qglTexParameterf = vkGL_TexParameterf;
	qglTexParameteriv = vkGL_TexParameteriv;
	qglTexParameterfv = vkGL_TexParameterfv;
	qglReadPixels = vkGL_ReadPixels;
	qglGetString = vkGL_GetString;
	qglGetIntegerv = vkGL_GetIntegerv;
	qglGetFloatv = vkGL_GetFloatv;
	qglFinish = vkGL_Finish;
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static GLuint VK_MakeWhite( GLenum target ) {
	GLuint name;
	vkGL_GenTextures( 1, &name );
	int unit = vkActiveUnit;
	GLuint old = vkBound[unit][VK_TargetKind( target )];
	vkGL_BindTexture( target, name );
	byte white[4 * 4 * 4];
	memset( white, 255, sizeof( white ) );
	if ( target == GL_TEXTURE_CUBE_MAP_EXT ) {
		for ( int i = 0; i < 6; i++ ) {
			vkGL_TexImage2D( GL_TEXTURE_CUBE_MAP_POSITIVE_X_EXT + i, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, white );
		}
	} else {
		vkGL_TexImage2D( target, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, white );
	}
	vkGL_TexParameteri( target, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	vkBound[unit][VK_TargetKind( target )] = old;
	return name;
}

void VK_GLEmu_Init( void ) {
	VK_GLEmu_ResetExternal();	// Code Modification - Vulkan Renderer Particles
	vkTextures.Clear();
	vkFreeNames.Clear();
	vkFreeSlots.Clear();
	vkPendingSlots.Clear();
	vkPendingTextures.clear();	// Code Modification - Texture Lifetime
	vkNextSlot = 0;
	vkTableCapacity = VK_INITIAL_BINDLESS_CAPACITY;
	vkActiveUnit = 0;
	memset( vkBound, 0, sizeof( vkBound ) );
	vkUnpackAlignment = vkPackAlignment = 4;
	vkUnpackRowLength = 0;

	nvrhi::BindlessLayoutDesc bdesc;
	bdesc.visibility = nvrhi::ShaderType::All;
	bdesc.firstSlot = 0;
	// Code Modification - Vulkan Renderer Validation Fix: upper bound of the variable size array (below the device limits), the
	// table grows on demand
	bdesc.maxCapacity = (uint32_t)vkr.maxBindlessTextures;
	// End of Code Modification - Vulkan Renderer Validation Fix
	bdesc.registerSpaces.push_back( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	vkBindlessLayout = vkr.device->createBindlessLayout( bdesc );
	vkBindlessTable = vkr.device->createDescriptorTable( vkBindlessLayout );
	vkr.device->resizeDescriptorTable( vkBindlessTable, vkTableCapacity, false );

	for ( int f = 0; f < VKR_NUM_FILTERS; f++ ) {
		for ( int s = 0; s < VKR_NUM_WRAPS; s++ ) {
			for ( int t = 0; t < VKR_NUM_WRAPS; t++ ) {
				nvrhi::SamplerDesc sd;
				sd.setAllFilters( f != VKR_FILTER_NEAREST );
				sd.mipFilter = f >= VKR_FILTER_TRILINEAR;
				if ( f == VKR_FILTER_ANISOTROPIC ) {
					sd.maxAnisotropy = Min( vkr.maxAnisotropy, Max( 1.0f, idImageManager::image_anisotropy.GetFloat() ) );
				}
				// images without mipmaps only upload level 0 and their view only covers that level
				// (VK_UpdateDescriptor), so the non mipmapped filters need no LOD clamp
				if ( f >= VKR_FILTER_TRILINEAR ) {
					sd.mipBias = idImageManager::image_lodbias.GetFloat();
				}
				nvrhi::SamplerAddressMode modes[3] = { nvrhi::SamplerAddressMode::Wrap, nvrhi::SamplerAddressMode::Clamp,
					nvrhi::SamplerAddressMode::Border };
				sd.addressU = modes[s];
				sd.addressV = modes[t];
				sd.addressW = modes[s];
				sd.borderColor = nvrhi::Color( 0.0f, 0.0f, 0.0f, 0.0f );
				vkSamplers[f * VKR_NUM_WRAPS * VKR_NUM_WRAPS + s * VKR_NUM_WRAPS + t] = vkr.device->createSampler( sd );
			}
		}
	}

	vkWhite2D = VK_MakeWhite( GL_TEXTURE_2D );
	vkWhiteCube = VK_MakeWhite( GL_TEXTURE_CUBE_MAP_EXT );
	VK_Compress_Init();	// Code Modification - Vulkan Texture Compression
}

void VK_GLEmu_Shutdown( void ) {
	VK_GLEmu_ResetExternal();	// Code Modification - Vulkan Renderer Particles
	VK_Compress_Shutdown();	// Code Modification - Vulkan Texture Compression
	for ( int i = 0; i < vkTextures.Num(); i++ ) {
		delete vkTextures[i];
	}
	vkTextures.Clear();
	vkFreeNames.Clear();
	vkFreeSlots.Clear();
	vkPendingSlots.Clear();
	vkPendingTextures.clear();	// Code Modification - Texture Lifetime
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		vkSamplers[i] = nullptr;
	}
	vkBindlessTable = nullptr;
	vkBindlessLayout = nullptr;
}

// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
