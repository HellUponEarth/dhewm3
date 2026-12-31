// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/DetailTextures.h"

/*
===============================================================================

	The built-in detail pictures (see DetailTextures.h). Each kind is a height field made from noise that repeats
	without a seam; its slopes become the normal tilt, its hollows the shade and the roughness.

	Start here:		Detail_Height (what a kind looks like), detailKinds[] (how large and how strong)

===============================================================================
*/

const int DETAIL_IMAGE_SIZE = 512;

// size: the player's eye comes no nearer to a wall than 16 units, where a pixel of a 1080p picture covers a sixtieth of
// a unit. A texel of these 512 pictures is a hundredth to a twentieth: four times finer than the remade base textures,
// fifteen times finer than id's, and still something the screen can show.
// strengths: it is the grain of the material, not a second painting over the texture. Tuned on a test wall by eye.
static const detailKindInfo_t detailKinds[DETAIL_NUM_KINDS] = {
	{ "none",		1.0f,	0.0f,	0.0f,	0.0f },
	{ "metal",		16.0f,	0.50f,	0.15f,	0.30f },
	{ "stone",		20.0f,	0.70f,	0.28f,	0.30f },
	{ "rock",		24.0f,	0.80f,	0.30f,	0.30f },
	{ "skin",		8.0f,	0.60f,	0.25f,	0.30f },
	{ "cloth",		5.0f,	0.70f,	0.30f,	0.20f },
	{ "plastic",	16.0f,	0.25f,	0.10f,	0.25f },
	{ "wood",		24.0f,	0.30f,	0.10f,	0.20f }
};

static idImage *	detailImages[DETAIL_NUM_KINDS];

/*
====================
Detail_Hash

	0 to 1 for a lattice point
====================
*/
static ID_INLINE float Detail_Hash( int x, int y, int seed ) {
	unsigned int h = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u + (unsigned int)seed * 2246822519u;
	h = ( h ^ ( h >> 13 ) ) * 1274126177u;
	h ^= h >> 16;
	return ( h & 0xffffff ) * ( 1.0f / 16777216.0f );
}

/*
====================
Detail_Wrap
====================
*/
static ID_INLINE int Detail_Wrap( int i, int period ) {
	i %= period;
	return i < 0 ? i + period : i;
}

/*
====================
Detail_Noise

	Smooth noise, 0 to 1, that repeats after periodX / periodY cells
====================
*/
static float Detail_Noise( float u, float v, int periodX, int periodY, int seed ) {
	const float fu = idMath::Floor( u ), fv = idMath::Floor( v );
	const int x0 = Detail_Wrap( (int)fu, periodX ), y0 = Detail_Wrap( (int)fv, periodY );
	const int x1 = Detail_Wrap( x0 + 1, periodX ), y1 = Detail_Wrap( y0 + 1, periodY );
	float tx = u - fu, ty = v - fv;
	tx = tx * tx * ( 3.0f - 2.0f * tx );
	ty = ty * ty * ( 3.0f - 2.0f * ty );
	const float a = Detail_Hash( x0, y0, seed ), b = Detail_Hash( x1, y0, seed );
	const float c = Detail_Hash( x0, y1, seed ), d = Detail_Hash( x1, y1, seed );
	return ( a + ( b - a ) * tx ) + ( ( c + ( d - c ) * tx ) - ( a + ( b - a ) * tx ) ) * ty;
}

/*
====================
Detail_Fbm

	Octaves of Detail_Noise, 0 to 1; s, t are 0 to 1 across the picture
====================
*/
static float Detail_Fbm( float s, float t, int periodX, int periodY, int octaves, float gain, int seed ) {
	float sum = 0.0f, weight = 1.0f, total = 0.0f;
	for ( int i = 0; i < octaves; i++ ) {
		sum += weight * Detail_Noise( s * periodX, t * periodY, periodX, periodY, seed + i * 17 );
		total += weight;
		weight *= gain;
		periodX *= 2;
		periodY *= 2;
	}
	return sum / total;
}

/*
====================
Detail_Cells

	Scattered points, one per cell of a period x period grid: the distance (in cells) to the nearest and the second
	nearest one, and a random number (0 to 1) that belongs to the nearest
====================
*/
static void Detail_Cells( float s, float t, int period, int seed, float &nearest, float &second, float &random ) {
	const float u = s * period, v = t * period;
	const int cx = (int)idMath::Floor( u ), cy = (int)idMath::Floor( v );
	nearest = second = 8.0f;
	random = 0.0f;
	for ( int j = -1; j <= 1; j++ ) {
		for ( int i = -1; i <= 1; i++ ) {
			const int wx = Detail_Wrap( cx + i, period ), wy = Detail_Wrap( cy + j, period );
			const float px = cx + i + Detail_Hash( wx, wy, seed ), py = cy + j + Detail_Hash( wx, wy, seed + 101 );
			const float d = idMath::Sqrt( ( px - u ) * ( px - u ) + ( py - v ) * ( py - v ) );
			if ( d < nearest ) {
				second = nearest;
				nearest = d;
				random = Detail_Hash( wx, wy, seed + 211 );
			} else if ( d < second ) {
				second = d;
			}
		}
	}
}

/*
====================
Detail_Smoothstep
====================
*/
static ID_INLINE float Detail_Smoothstep( float a, float b, float x ) {
	x = idMath::ClampFloat( 0.0f, 1.0f, ( x - a ) / ( b - a ) );
	return x * x * ( 3.0f - 2.0f * x );
}

/*
====================
Detail_Scratches

	Thin straight grooves into a height field, most of them along one direction as on worn sheet metal
====================
*/
static void Detail_Scratches( float *height, int size, int count, int seed ) {
	idRandom rnd( seed );
	for ( int n = 0; n < count; n++ ) {
		float x = rnd.RandomFloat() * size, y = rnd.RandomFloat() * size;
		// two in three follow the wear direction within a few degrees
		const float angle = rnd.RandomFloat() < 0.66f ? 0.35f + rnd.CRandomFloat() * 0.12f : rnd.RandomFloat() * idMath::PI;
		const float dx = idMath::Cos( angle ), dy = idMath::Sin( angle );
		const int length = 12 + (int)( rnd.RandomFloat() * rnd.RandomFloat() * size * 0.6f );
		// most are hairlines, a few are gouges
		float depth = rnd.RandomFloat();
		depth = 0.08f + 0.92f * depth * depth * depth * depth;
		for ( int i = 0; i < length; i++ ) {
			// deepest in the middle; bilinear splat so a slanted groove has no steps
			const float along = (float)i / length;
			const float d = depth * 4.0f * along * ( 1.0f - along );
			const int ix = (int)idMath::Floor( x ), iy = (int)idMath::Floor( y );
			const float fx = x - ix, fy = y - iy;
			const int x0 = Detail_Wrap( ix, size ), x1 = Detail_Wrap( ix + 1, size );
			const int y0 = Detail_Wrap( iy, size ), y1 = Detail_Wrap( iy + 1, size );
			height[y0 * size + x0] -= d * ( 1.0f - fx ) * ( 1.0f - fy );
			height[y0 * size + x1] -= d * fx * ( 1.0f - fy );
			height[y1 * size + x0] -= d * ( 1.0f - fx ) * fy;
			height[y1 * size + x1] -= d * fx * fy;
			x += dx;
			y += dy;
		}
	}
}

/*
====================
Detail_Height

	The height of a kind at s, t (0 to 1 across the picture), any range: R_GenerateDetailPicture brings it to a common
	one. rough gets what the spot adds to the roughness, -1 to 1.
====================
*/
static float Detail_Height( detailKind_t kind, float s, float t, float &rough ) {
	float nearest, second, random;

	rough = 0.0f;
	switch ( kind ) {
		case DETAIL_METAL: {
			// the grooves are added afterwards; under them a faint grain and, here and there, a pit where the metal has corroded
			Detail_Cells( s, t, 20, 7, nearest, second, random );
			const float radius = 0.03f + 0.09f * random;
			const float pit = random > 0.7f ? 1.0f - Detail_Smoothstep( radius * 0.4f, radius, nearest ) : 0.0f;
			const float grain = Detail_Fbm( s, t, 128, 128, 2, 0.6f, 11 ) - 0.5f;
			rough = pit + grain * 0.5f;
			return grain * 0.6f - pit * 0.9f;
		}
		case DETAIL_STONE: {
			// sand grains on a gently uneven face, with the air holes of poured concrete: few, and no two the same size
			Detail_Cells( s, t, 28, 23, nearest, second, random );
			const float radius = 0.04f + 0.22f * random * random;
			const float pore = random > 0.45f ? 1.0f - Detail_Smoothstep( radius * 0.5f, radius, nearest ) : 0.0f;
			const float wide = Detail_Fbm( s, t, 12, 12, 3, 0.6f, 31 ) - 0.5f;
			const float grain = Detail_Fbm( s, t, 96, 96, 3, 0.7f, 37 ) - 0.5f;
			rough = pore * 0.8f + grain;
			return wide * 0.8f + grain * 1.0f - pore * 0.8f;
		}
		case DETAIL_ROCK: {
			// ridges: folded noise has sharp crests. Cracks run along the borders between cells of two sizes, on
			// coordinates bent by noise, or they would be the straight edges of a honeycomb.
			float ridge = 0.0f, weight = 1.0f;
			int period = 6;
			for ( int i = 0; i < 6; i++ ) {
				const float n = Detail_Noise( s * period, t * period, period, period, 53 + i * 13 );
				ridge += weight * ( 1.0f - idMath::Fabs( 2.0f * n - 1.0f ) );
				weight *= 0.6f;
				period *= 2;
			}
			const float bendS = s + ( Detail_Fbm( s, t, 8, 8, 3, 0.5f, 59 ) - 0.5f ) * 0.09f;
			const float bendT = t + ( Detail_Fbm( s, t, 8, 8, 3, 0.5f, 67 ) - 0.5f ) * 0.09f;
			float n2, s2, r2;
			Detail_Cells( bendS, bendT, 9, 61, nearest, second, random );
			Detail_Cells( bendS, bendT, 24, 73, n2, s2, r2 );
			// a crack belongs to the cell on one side of it, and not every cell has one: they start and stop
			const float crack = Max( random > 0.45f ? 1.0f - Detail_Smoothstep( 0.0f, 0.04f, second - nearest ) : 0.0f,
				r2 > 0.6f ? 0.6f * ( 1.0f - Detail_Smoothstep( 0.0f, 0.06f, s2 - n2 ) ) : 0.0f );
			rough = crack;
			return ridge * 1.6f - crack * 0.8f;
		}
		case DETAIL_SKIN: {
			// skin is a net of fine creases around small raised cells, with a pore in some of them
			float n2, s2, r2;
			const float bendS = s + ( Detail_Fbm( s, t, 16, 16, 2, 0.5f, 85 ) - 0.5f ) * 0.02f;
			const float bendT = t + ( Detail_Fbm( s, t, 16, 16, 2, 0.5f, 87 ) - 0.5f ) * 0.02f;
			Detail_Cells( bendS, bendT, 56, 71, nearest, second, random );
			Detail_Cells( bendS, bendT, 20, 79, n2, s2, r2 );
			const float crease = 1.0f - Detail_Smoothstep( 0.0f, 0.3f, second - nearest );
			const float fold = 1.0f - Detail_Smoothstep( 0.0f, 0.12f, s2 - n2 );
			const float pore = random > 0.6f ? 1.0f - Detail_Smoothstep( 0.04f, 0.18f, nearest ) : 0.0f;
			rough = crease * 0.6f + pore;
			// a cell bulges between its creases
			return -crease * 0.7f - fold * 0.5f - pore * 0.9f + Detail_Smoothstep( 0.0f, 0.5f, second - nearest ) * 0.3f
				+ ( Detail_Fbm( s, t, 10, 10, 2, 0.5f, 89 ) - 0.5f ) * 0.4f;
		}
		case DETAIL_CLOTH: {
			// plain weave: a thread goes over one crossing thread and under the next
			const int threads = 64;
			const float u = s * threads, v = t * threads;
			const int iu = (int)idMath::Floor( u ), iv = (int)idMath::Floor( v );
			const float fu = u - iu, fv = v - iv;
			const bool warpOver = ( ( iu + iv ) & 1 ) == 0;
			// a round thread: highest along its middle, and it dips where it dives under the other one
			const float warp = idMath::Sin( fu * idMath::PI ) * ( 0.55f + 0.45f * idMath::Sin( fv * idMath::PI ) * ( warpOver ? 1.0f : -1.0f ) );
			const float weft = idMath::Sin( fv * idMath::PI ) * ( 0.55f + 0.45f * idMath::Sin( fu * idMath::PI ) * ( warpOver ? -1.0f : 1.0f ) );
			// no two threads are equally thick, and each is spun of fibres
			const float uneven = 0.75f + 0.5f * Detail_Hash( warpOver ? iu : iv, warpOver ? 0 : 1, 97 );
			const float fibre = Detail_Noise( s * 256.0f, t * 256.0f, 256, 256, 103 ) - 0.5f;
			rough = fibre;
			return Max( warp, weft ) * uneven + fibre * 0.25f;
		}
		case DETAIL_PLASTIC: {
			// sprayed paint and moulded plastic: soft dimples (orange peel) and almost nothing finer
			const float peel = Detail_Fbm( s, t, 40, 40, 3, 0.45f, 107 ) - 0.5f;
			const float grain = Detail_Noise( s * 200.0f, t * 200.0f, 200, 200, 109 ) - 0.5f;
			rough = grain;
			return peel + grain * 0.1f;
		}
		case DETAIL_WOOD: {
			// fibres run along s: noise stretched sixty times, and the open pores of the grain as short dark dashes
			const float grain = Detail_Fbm( s, t, 2, 120, 4, 0.65f, 113 ) - 0.5f;
			const float dash = Detail_Noise( s * 20.0f, t * 400.0f, 20, 400, 127 );
			const float pore = Detail_Smoothstep( 0.8f, 0.95f, dash );
			rough = pore;
			return grain * 1.6f - pore * 0.5f;
		}
		default:
			return 0.0f;
	}
}

/*
====================
R_GenerateDetailPicture
====================
*/
void R_GenerateDetailPicture( detailKind_t kind, byte *pic, int size ) {
	const int count = size * size;
	float *height = (float *)Mem_Alloc( count * sizeof( float ) );
	float *rough = (float *)Mem_Alloc( count * sizeof( float ) );

	for ( int y = 0; y < size; y++ ) {
		for ( int x = 0; x < size; x++ ) {
			height[y * size + x] = Detail_Height( kind, ( x + 0.5f ) / size, ( y + 0.5f ) / size, rough[y * size + x] );
		}
	}
	if ( kind == DETAIL_METAL ) {
		Detail_Scratches( height, size, size * 4, 131 );
	}

	// every kind to the same spread, so the strengths in detailKinds[] mean the same for all of them
	double mean = 0.0, variance = 0.0, roughMean = 0.0;
	for ( int i = 0; i < count; i++ ) {
		mean += height[i];
		roughMean += rough[i];
	}
	mean /= count;
	roughMean /= count;
	for ( int i = 0; i < count; i++ ) {
		variance += ( height[i] - mean ) * ( height[i] - mean );
	}
	const float scale = variance > 0.0 ? 1.0f / idMath::Sqrt( (float)( variance / count ) ) : 0.0f;

	// ... and the same steepness: a third of full tilt in the mean, which leaves the few steepest texels to clip
	double steep = 0.0;
	for ( int y = 0; y < size; y++ ) {
		for ( int x = 0; x < size; x++ ) {
			const float dx = height[y * size + Detail_Wrap( x + 1, size )] - height[y * size + Detail_Wrap( x - 1, size )];
			const float dy = height[Detail_Wrap( y + 1, size ) * size + x] - height[Detail_Wrap( y - 1, size ) * size + x];
			steep += dx * dx + dy * dy;
		}
	}
	const float relief = steep > 0.0 ? 0.33f / idMath::Sqrt( (float)( steep / count ) ) : 0.0f;
	for ( int y = 0; y < size; y++ ) {
		const int up = Detail_Wrap( y - 1, size ) * size, down = Detail_Wrap( y + 1, size ) * size;
		for ( int x = 0; x < size; x++ ) {
			const int left = Detail_Wrap( x - 1, size ), right = Detail_Wrap( x + 1, size );
			const float h = ( height[y * size + x] - (float)mean ) * scale;
			// the normal leans away from the rising side. t grows down the picture, as the engine reads its normal maps.
			const float dx = ( height[y * size + right] - height[y * size + left] ) * relief;
			const float dy = ( height[down + x] - height[up + x] ) * relief;
			byte *out = pic + ( y * size + x ) * 4;
			out[0] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 127.5f - dx * 127.0f + 0.5f ) );
			out[1] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 127.5f - dy * 127.0f + 0.5f ) );
			// hollows are darker (dirt and shadow gather there), crests a little lighter; 128 in the mean, so a surface
			// seen from afar is as bright as without the detail
			out[2] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 127.5f + idMath::ClampFloat( -2.5f, 2.5f, h ) * 50.0f + 0.5f ) );
			out[3] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 127.5f + idMath::ClampFloat( -1.0f, 1.0f, rough[y * size + x] - (float)roughMean ) * 127.0f + 0.5f ) );
		}
	}
	Mem_Free( rough );
	Mem_Free( height );
}

/*
====================
R_DetailImageFunction

	One generator per kind, because idImageManager::ImageFromFunction's callback gets nothing but the image
====================
*/
static void R_DetailImageFunction( idImage *image, detailKind_t kind ) {
	byte *pic = (byte *)R_StaticAlloc( DETAIL_IMAGE_SIZE * DETAIL_IMAGE_SIZE * 4 );
	R_GenerateDetailPicture( kind, pic, DETAIL_IMAGE_SIZE );
	// never downsized or compressed: its whole use is what it shows in the last few texels
	image->GenerateImage( pic, DETAIL_IMAGE_SIZE, DETAIL_IMAGE_SIZE, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
	R_StaticFree( pic );
}

static void R_DetailMetalImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_METAL ); }
static void R_DetailStoneImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_STONE ); }
static void R_DetailRockImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_ROCK ); }
static void R_DetailSkinImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_SKIN ); }
static void R_DetailClothImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_CLOTH ); }
static void R_DetailPlasticImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_PLASTIC ); }
static void R_DetailWoodImage( idImage *image ) { R_DetailImageFunction( image, DETAIL_WOOD ); }

/*
====================
R_InitDetailImages
====================
*/
void R_InitDetailImages( void ) {
	detailImages[DETAIL_NONE] = NULL;
	detailImages[DETAIL_METAL] = globalImages->ImageFromFunction( "_detailMetal", R_DetailMetalImage );
	detailImages[DETAIL_STONE] = globalImages->ImageFromFunction( "_detailStone", R_DetailStoneImage );
	detailImages[DETAIL_ROCK] = globalImages->ImageFromFunction( "_detailRock", R_DetailRockImage );
	detailImages[DETAIL_SKIN] = globalImages->ImageFromFunction( "_detailSkin", R_DetailSkinImage );
	detailImages[DETAIL_CLOTH] = globalImages->ImageFromFunction( "_detailCloth", R_DetailClothImage );
	detailImages[DETAIL_PLASTIC] = globalImages->ImageFromFunction( "_detailPlastic", R_DetailPlasticImage );
	detailImages[DETAIL_WOOD] = globalImages->ImageFromFunction( "_detailWood", R_DetailWoodImage );
}

/*
====================
R_DetailImage
====================
*/
idImage *R_DetailImage( detailKind_t kind ) {
	return kind > DETAIL_NONE && kind < DETAIL_NUM_KINDS ? detailImages[kind] : NULL;
}

/*
====================
R_DetailKindInfo
====================
*/
const detailKindInfo_t &R_DetailKindInfo( detailKind_t kind ) {
	return detailKinds[kind >= DETAIL_NONE && kind < DETAIL_NUM_KINDS ? kind : DETAIL_NONE];
}

/*
====================
R_DetailKindForName
====================
*/
int R_DetailKindForName( const char *name ) {
	for ( int i = 0; i < DETAIL_NUM_KINDS; i++ ) {
		if ( !idStr::Icmp( name, detailKinds[i].name ) ) {
			return i;
		}
	}
	return DETAIL_AUTOMATIC;
}
