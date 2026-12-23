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

// Code Modification - Vulkan Texture Compression ///////////////////////////////////////////////////////
//
// The CPU version of bc_compress.comp's block encoder, the same algorithm. vk_glemu.cpp uses it for the
// texture levels whose size isn't a multiple of the 4x4 block (the 2x2 and 1x1 mipmaps, odd sized images):
// Vulkan's copy from the GPU encoder's integer image into a compressed level must cover whole blocks
// inside the level, which a partial block isn't. Plain C++, no engine headers, so tests can include it.

#ifndef __VK_BCENCODE_H__
#define __VK_BCENCODE_H__

#include <stdint.h>
#include <string.h>

namespace vkbc {

inline uint32_t Pack565( const float c[3] ) {
	float r = c[0] < 0.0f ? 0.0f : ( c[0] > 1.0f ? 1.0f : c[0] );
	float g = c[1] < 0.0f ? 0.0f : ( c[1] > 1.0f ? 1.0f : c[1] );
	float b = c[2] < 0.0f ? 0.0f : ( c[2] > 1.0f ? 1.0f : c[2] );
	return ( (uint32_t)( r * 31.0f + 0.5f ) << 11 ) | ( (uint32_t)( g * 63.0f + 0.5f ) << 5 ) | (uint32_t)( b * 31.0f + 0.5f );
}

inline void Unpack565( uint32_t v, float c[3] ) {
	c[0] = (float)( ( v >> 11 ) & 31u ) / 31.0f;
	c[1] = (float)( ( v >> 5 ) & 63u ) / 63.0f;
	c[2] = (float)( v & 31u ) / 31.0f;
}

// texels: 16 RGB in 0..1; out: endpoints word, indices
inline void EncodeColor( const float texels[16][3], uint32_t out[2] ) {
	float lo[3], hi[3], mean[3] = { 0.0f, 0.0f, 0.0f };
	for ( int c = 0; c < 3; c++ ) {
		lo[c] = hi[c] = texels[0][c];
	}
	for ( int i = 0; i < 16; i++ ) {
		for ( int c = 0; c < 3; c++ ) {
			lo[c] = texels[i][c] < lo[c] ? texels[i][c] : lo[c];
			hi[c] = texels[i][c] > hi[c] ? texels[i][c] : hi[c];
			mean[c] += texels[i][c] / 16.0f;
		}
	}
	float extent[3] = { hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] };
	int main = ( extent[1] >= extent[0] && extent[1] >= extent[2] ) ? 1 : ( extent[0] >= extent[2] ? 0 : 2 );
	float cov[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < 16; i++ ) {
		float dm = texels[i][main] - mean[main];
		for ( int c = 0; c < 3; c++ ) {
			cov[c] += ( texels[i][c] - mean[c] ) * dm;
		}
	}
	float a[3], b[3];
	for ( int c = 0; c < 3; c++ ) {
		a[c] = cov[c] < 0.0f ? hi[c] : lo[c];
		b[c] = cov[c] < 0.0f ? lo[c] : hi[c];
		float inset = ( b[c] - a[c] ) / 16.0f;
		a[c] += inset;
		b[c] -= inset;
	}
	uint32_t c0 = Pack565( b ), c1 = Pack565( a );
	if ( c0 < c1 ) {
		uint32_t t = c0;
		c0 = c1;
		c1 = t;
	}
	uint32_t indices = 0;
	if ( c0 != c1 ) {
		float e0[3], e1[3], palette[4][3];
		Unpack565( c0, e0 );
		Unpack565( c1, e1 );
		for ( int c = 0; c < 3; c++ ) {
			palette[0][c] = e0[c];
			palette[1][c] = e1[c];
			palette[2][c] = ( 2.0f * e0[c] + e1[c] ) / 3.0f;
			palette[3][c] = ( e0[c] + 2.0f * e1[c] ) / 3.0f;
		}
		for ( int i = 0; i < 16; i++ ) {
			uint32_t best = 0;
			float bestDist = 1e9f;
			for ( uint32_t k = 0; k < 4; k++ ) {
				float dist = 0.0f;
				for ( int c = 0; c < 3; c++ ) {
					float d = texels[i][c] - palette[k][c];
					dist += d * d;
				}
				if ( dist < bestDist ) {
					bestDist = dist;
					best = k;
				}
			}
			indices |= best << ( 2 * i );
		}
	}
	out[0] = c0 | ( c1 << 16 );
	out[1] = indices;
}

inline void EncodeAlpha( const float alphas[16], uint32_t out[2] ) {
	float lo = alphas[0], hi = alphas[0];
	for ( int i = 0; i < 16; i++ ) {
		lo = alphas[i] < lo ? alphas[i] : lo;
		hi = alphas[i] > hi ? alphas[i] : hi;
	}
	uint32_t a0 = (uint32_t)( hi * 255.0f + 0.5f ), a1 = (uint32_t)( lo * 255.0f + 0.5f );
	uint64_t bits = a0 | ( a1 << 8 );
	if ( a0 != a1 ) {
		float f0 = a0 / 255.0f, f1 = a1 / 255.0f;
		for ( int i = 0; i < 16; i++ ) {
			float t = ( alphas[i] - f1 ) / ( f0 - f1 );
			t = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
			uint32_t k = (uint32_t)( t * 7.0f + 0.5f );
			uint64_t code = k == 7 ? 0 : ( k == 0 ? 1 : 8 - k );
			bits |= code << ( 16 + 3 * i );
		}
	}
	out[0] = (uint32_t)bits;
	out[1] = (uint32_t)( bits >> 32 );
}

// a whole level: rgba (w * h * 4 bytes) into BC1 (8 bytes per block) or BC3 (16 bytes per block) blocks
inline void EncodeLevel( const uint8_t *rgba, int w, int h, bool bc3, uint8_t *blocks ) {
	const int bw = ( w + 3 ) / 4, bh = ( h + 3 ) / 4;
	for ( int by = 0; by < bh; by++ ) {
		for ( int bx = 0; bx < bw; bx++ ) {
			float texels[16][3], alphas[16];
			for ( int i = 0; i < 16; i++ ) {
				int x = bx * 4 + ( i & 3 ), y = by * 4 + ( i >> 2 );
				x = x < w ? x : w - 1;
				y = y < h ? y : h - 1;
				const uint8_t *p = rgba + ( (size_t)y * w + x ) * 4;
				for ( int c = 0; c < 3; c++ ) {
					texels[i][c] = p[c] / 255.0f;
				}
				alphas[i] = p[3] / 255.0f;
			}
			uint32_t color[2], alpha[2];
			EncodeColor( texels, color );
			uint8_t *out = blocks + ( (size_t)by * bw + bx ) * ( bc3 ? 16 : 8 );
			if ( bc3 ) {
				EncodeAlpha( alphas, alpha );
				memcpy( out, alpha, 8 );
				out += 8;
			}
			memcpy( out, color, 8 );
		}
	}
}

// Code Modification - Image Cache: a slower, better encoder for the image cache (Image_load.cpp), which encodes
// each image once and keeps the result on disk. It starts from EncodeColor's endpoints, then refines them twice
// by least squares over the chosen palette indices and keeps whichever endpoints give the smaller error.
// Endpoints of a block are fitted in the 0..1 range of each channel.

// palette indices (2 bits per texel) and the summed squared error for the endpoints c0 > c1 (565)
inline float ColorIndices( const float texels[16][3], uint32_t c0, uint32_t c1, uint32_t &indices ) {
	indices = 0;
	float e0[3], e1[3], palette[4][3];
	Unpack565( c0, e0 );
	Unpack565( c1, e1 );
	if ( c0 == c1 ) {
		float err = 0.0f;
		for ( int i = 0; i < 16; i++ ) {
			for ( int c = 0; c < 3; c++ ) {
				float d = texels[i][c] - e0[c];
				err += d * d;
			}
		}
		return err;
	}
	for ( int c = 0; c < 3; c++ ) {
		palette[0][c] = e0[c];
		palette[1][c] = e1[c];
		palette[2][c] = ( 2.0f * e0[c] + e1[c] ) / 3.0f;
		palette[3][c] = ( e0[c] + 2.0f * e1[c] ) / 3.0f;
	}
	float err = 0.0f;
	for ( int i = 0; i < 16; i++ ) {
		uint32_t best = 0;
		float bestDist = 1e9f;
		for ( uint32_t k = 0; k < 4; k++ ) {
			float dist = 0.0f;
			for ( int c = 0; c < 3; c++ ) {
				float d = texels[i][c] - palette[k][c];
				dist += d * d;
			}
			if ( dist < bestDist ) {
				bestDist = dist;
				best = k;
			}
		}
		indices |= best << ( 2 * i );
		err += bestDist;
	}
	return err;
}

inline void EncodeColorRefined( const float texels[16][3], uint32_t out[2] ) {
	uint32_t first[2];
	EncodeColor( texels, first );
	uint32_t c0 = first[0] & 0xffff, c1 = first[0] >> 16, indices;
	float bestErr = ColorIndices( texels, c0, c1, indices );
	out[0] = first[0];
	out[1] = indices;
	// weight of endpoint 0 for each palette index
	static const float weight[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
	for ( int iteration = 0; iteration < 2 && bestErr > 0.0f && c0 != c1; iteration++ ) {
		float aa = 0.0f, ab = 0.0f, bb = 0.0f, at[3] = { 0.0f, 0.0f, 0.0f }, bt[3] = { 0.0f, 0.0f, 0.0f };
		for ( int i = 0; i < 16; i++ ) {
			float w = weight[( indices >> ( 2 * i ) ) & 3], v = 1.0f - w;
			aa += w * w;
			ab += w * v;
			bb += v * v;
			for ( int c = 0; c < 3; c++ ) {
				at[c] += w * texels[i][c];
				bt[c] += v * texels[i][c];
			}
		}
		float det = aa * bb - ab * ab;
		if ( det < 1e-6f ) {
			break;
		}
		float e0[3], e1[3];
		for ( int c = 0; c < 3; c++ ) {
			e0[c] = ( at[c] * bb - bt[c] * ab ) / det;
			e1[c] = ( bt[c] * aa - at[c] * ab ) / det;
			e0[c] = e0[c] < 0.0f ? 0.0f : ( e0[c] > 1.0f ? 1.0f : e0[c] );
			e1[c] = e1[c] < 0.0f ? 0.0f : ( e1[c] > 1.0f ? 1.0f : e1[c] );
		}
		uint32_t n0 = Pack565( e0 ), n1 = Pack565( e1 );
		if ( n0 < n1 ) {
			uint32_t t = n0;
			n0 = n1;
			n1 = t;
		}
		uint32_t newIndices;
		float err = ColorIndices( texels, n0, n1, newIndices );
		if ( err >= bestErr ) {
			break;
		}
		bestErr = err;
		c0 = n0;
		c1 = n1;
		indices = newIndices;
		out[0] = c0 | ( c1 << 16 );
		out[1] = c0 == c1 ? 0 : indices;
	}
}

// block rows [rowBegin, rowEnd) of a level, with the refined color encoder (the image cache splits a level's
// rows over worker threads)
inline void EncodeRowsRefined( const uint8_t *rgba, int w, int h, bool bc3, uint8_t *blocks, int rowBegin, int rowEnd ) {
	const int bw = ( w + 3 ) / 4;
	for ( int by = rowBegin; by < rowEnd; by++ ) {
		for ( int bx = 0; bx < bw; bx++ ) {
			float texels[16][3], alphas[16];
			for ( int i = 0; i < 16; i++ ) {
				int x = bx * 4 + ( i & 3 ), y = by * 4 + ( i >> 2 );
				x = x < w ? x : w - 1;
				y = y < h ? y : h - 1;
				const uint8_t *p = rgba + ( (size_t)y * w + x ) * 4;
				for ( int c = 0; c < 3; c++ ) {
					texels[i][c] = p[c] / 255.0f;
				}
				alphas[i] = p[3] / 255.0f;
			}
			uint32_t color[2], alpha[2];
			EncodeColorRefined( texels, color );
			uint8_t *out = blocks + ( (size_t)by * bw + bx ) * ( bc3 ? 16 : 8 );
			if ( bc3 ) {
				EncodeAlpha( alphas, alpha );
				memcpy( out, alpha, 8 );
				out += 8;
			}
			memcpy( out, color, 8 );
		}
	}
}
// End of Code Modification - Image Cache

} // namespace vkbc

#endif // !__VK_BCENCODE_H__
// End of Code Modification - Vulkan Texture Compression /////////////////////////////////////////////////
