/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


// See ReliefMesh.h. Everything here is a pure function of its arguments and safe on any thread.

#include <math.h>
#include <float.h>
#include <string.h>
#include <algorithm>
#include <complex>
#include <unordered_map>

#include "renderer/ReliefMesh.h"

/*
================================================================================================

	Height fields

================================================================================================
*/

/*
====================
Relief_FieldSize
====================
*/
static int Relief_FieldSize( int width, int height, int size ) {
	const int source = std::max( width, height );
	int n = 8;
	while ( n < size && n < source ) {
		n *= 2;
	}
	return n;
}

/*
====================
Relief_Resample

	Box filtered (or, for smaller sources, bilinear) resampling of a wrapping image with 1 float per texel
====================
*/
static void Relief_Resample( const std::vector<float> &src, int width, int height, int n, std::vector<float> &out ) {
	out.resize( (size_t)n * n );
	const double sx = (double)width / n, sy = (double)height / n;
	const int nx = std::max( 1, (int)( sx + 0.5 ) ), ny = std::max( 1, (int)( sy + 0.5 ) );
	for ( int y = 0; y < n; y++ ) {
		for ( int x = 0; x < n; x++ ) {
			double sum = 0.0;
			for ( int j = 0; j < ny; j++ ) {
				for ( int i = 0; i < nx; i++ ) {
					// texel centres are at + 0.5; the field's vertex x is at the texture coordinate x / n
					const double fx = ( x + ( i + 0.5 ) / nx - 0.5 ) * sx - 0.5;
					const double fy = ( y + ( j + 0.5 ) / ny - 0.5 ) * sy - 0.5;
					const double ix = floor( fx ), iy = floor( fy );
					const double tx = fx - ix, ty = fy - iy;
					const int x0 = ( (int)ix % width + width ) % width, y0 = ( (int)iy % height + height ) % height;
					const int x1 = ( x0 + 1 ) % width, y1 = ( y0 + 1 ) % height;
					const double a = src[(size_t)y0 * width + x0] * ( 1.0 - tx ) + src[(size_t)y0 * width + x1] * tx;
					const double b = src[(size_t)y1 * width + x0] * ( 1.0 - tx ) + src[(size_t)y1 * width + x1] * tx;
					sum += a * ( 1.0 - ty ) + b * ty;
				}
			}
			out[(size_t)y * n + x] = (float)( sum / ( nx * ny ) );
		}
	}
}

/*
====================
Relief_ResampleGrid

	Catmull-Rom upsampling of a wrapping square grid by a power of 2; vertex x of the grid is at x / m for both sizes
====================
*/
static void Relief_ResampleGrid( const std::vector<float> &src, int m, int n, std::vector<float> &out ) {
	std::vector<float> in( src );
	while ( m < n ) {
		std::vector<float> next( (size_t)m * m * 4 );
		const int mask = m - 1;
		for ( int y = 0; y < m; y++ ) {
			for ( int x = 0; x < m; x++ ) {
				const float *r = &in[(size_t)y * m];
				next[(size_t)y * 4 * m + x * 2] = r[x];
				next[(size_t)y * 4 * m + x * 2 + 1] = ( 9.0f * ( r[x] + r[( x + 1 ) & mask] ) - r[( x - 1 ) & mask] - r[( x + 2 ) & mask] ) / 16.0f;
			}
		}
		const int w = 2 * m;
		for ( int y = 0; y < m; y++ ) {
			const float *a = &next[(size_t)( ( y - 1 ) & mask ) * 2 * w], *b = &next[(size_t)y * 2 * w];
			const float *c = &next[(size_t)( ( y + 1 ) & mask ) * 2 * w], *d = &next[(size_t)( ( y + 2 ) & mask ) * 2 * w];
			float *o = &next[(size_t)( y * 2 + 1 ) * w];
			for ( int x = 0; x < w; x++ ) {
				o[x] = ( 9.0f * ( b[x] + c[x] ) - a[x] - d[x] ) / 16.0f;
			}
		}
		in.swap( next );
		m = w;
	}
	out.swap( in );
}

/*
====================
Relief_Quantize

	16 bit heights between the lowest and highest value, leaving out the given share of outliers at both ends (a
	few stray texels would push the whole surface away from its original plane)
====================
*/
static bool Relief_Quantize( const std::vector<float> &h, float outliers, reliefField_t &field ) {
	std::vector<float> sorted( h );
	size_t cut = (size_t)( sorted.size() * outliers );
	std::nth_element( sorted.begin(), sorted.begin() + cut, sorted.end() );
	field.lo = sorted[cut];
	std::nth_element( sorted.begin(), sorted.end() - 1 - cut, sorted.end() );
	field.hi = sorted[sorted.size() - 1 - cut];
	if ( !( field.hi - field.lo > 1e-6f ) ) {
		return false;
	}
	field.heights.resize( h.size() );
	const float k = 65535.0f / ( field.hi - field.lo );
	for ( size_t i = 0; i < h.size(); i++ ) {
		const float v = ( h[i] - field.lo ) * k;
		field.heights[i] = (uint16_t)( std::min( std::max( v, 0.0f ), 65535.0f ) + 0.5f );
	}
	return true;
}

/*
====================
Relief_FieldFromHeights
====================
*/
bool Relief_FieldFromHeights( const uint8_t *rgba, int width, int height, int size, reliefField_t &field ) {
	if ( !rgba || width < 1 || height < 1 ) {
		return false;
	}
	std::vector<float> src( (size_t)width * height ), h;
	for ( size_t i = 0; i < src.size(); i++ ) {
		src[i] = ( rgba[i * 4] + rgba[i * 4 + 1] + rgba[i * 4 + 2] ) / ( 3.0f * 255.0f );
	}
	field.size = Relief_FieldSize( width, height, size );
	field.sourceWidth = width;
	field.sourceHeight = height;
	field.inTexels = false;
	Relief_Resample( src, width, height, field.size, h );
	if ( !Relief_Quantize( h, 0.0002f, field ) ) {
		return false;
	}
	Relief_BuildErrors( field );
	return true;
}

/*
====================
Relief_FFTGroups

	Transform whole rows at a time, the robust solver needs dozens of transforms.
	In place radix 2 FFT of n groups of "count" complex values, where neighbours of a group are transformed side by side.
====================
*/
static void Relief_FFTGroups( float *data, int n, int count, bool inverse ) {
	const size_t stride = (size_t)count * 2;
	for ( int i = 1, j = 0; i < n; i++ ) {
		int bit = n >> 1;
		for ( ; j & bit; bit >>= 1 ) {
			j ^= bit;
		}
		j |= bit;
		if ( i < j ) {
			std::swap_ranges( data + i * stride, data + ( i + 1 ) * stride, data + j * stride );
		}
	}
	for ( int len = 2; len <= n; len *= 2 ) {
		const double angle = ( inverse ? 2.0 : -2.0 ) * 3.14159265358979323846 / len;
		for ( int k = 0; k < len / 2; k++ ) {
			const float wr = (float)cos( angle * k ), wi = (float)sin( angle * k );
			for ( int i = k; i < n; i += len ) {
				float *a = data + i * stride, *b = data + ( i + len / 2 ) * stride;
				for ( size_t c = 0; c < stride; c += 2 ) {
					const float br = b[c] * wr - b[c + 1] * wi, bi = b[c] * wi + b[c + 1] * wr;
					b[c] = a[c] - br;
					b[c + 1] = a[c + 1] - bi;
					a[c] += br;
					a[c + 1] += bi;
				}
			}
		}
	}
}

typedef std::complex<float> reliefComplex_t;

/*
====================
Relief_FFT2D

	The result of the forward transform is transposed, the inverse one takes such a spectrum and turns it back
====================
*/
static void Relief_FFT2D( std::vector<reliefComplex_t> &data, int n, bool inverse ) {
	Relief_FFTGroups( reinterpret_cast<float *>( data.data() ), n, n, inverse );
	const int BLOCK = 16;
	for ( int by = 0; by < n; by += BLOCK ) {
		for ( int bx = by; bx < n; bx += BLOCK ) {
			for ( int y = by; y < by + BLOCK && y < n; y++ ) {
				for ( int x = std::max( bx, y + 1 ); x < bx + BLOCK && x < n; x++ ) {
					std::swap( data[(size_t)y * n + x], data[(size_t)x * n + y] );
				}
			}
		}
	}
	Relief_FFTGroups( reinterpret_cast<float *>( data.data() ), n, n, inverse );
}

/*
====================
Relief_Wave

	Keep flat areas flat and outlines smooth.
====================
*/
static double Relief_Wave( int i, int n ) {
	return i == n / 2 ? 0.0 : ( i > n / 2 ? i - n : i );
}

/*
====================
Relief_Integrate

	Heights whose slopes fit gx, gy (height per cell) best in the least squares sense, by a Fourier transform
	staggered: the slopes are the differences to the next cell, which is what a solver that measures them again needs
====================
*/
static void Relief_Integrate( const std::vector<float> &gx, const std::vector<float> &gy, int n, bool atlas, bool staggered, std::vector<float> &out ) {
	// both real slope fields in one complex transform
	std::vector<reliefComplex_t> f( (size_t)n * n ), h( f.size() );
	for ( size_t i = 0; i < f.size(); i++ ) {
		f[i] = reliefComplex_t( gx[i], gy[i] );
	}
	Relief_FFT2D( f, n, false );
	const double w = 2.0 * 3.14159265358979323846 / n;
	// what a slope along an axis multiplies a wave with
	std::vector<double> waves( n );
	std::vector<reliefComplex_t> symbol( n );
	for ( int i = 0; i < n; i++ ) {
		waves[i] = Relief_Wave( i, n );
		symbol[i] = staggered ? reliefComplex_t( (float)( cos( w * i ) - 1.0 ), (float)sin( w * i ) ) : reliefComplex_t( 0.0f, (float)( waves[i] * w ) );
	}
	const float norm = (float)( 1.0 / ( (double)n * n ) );
	// the spectrum is transposed: x is the row
	for ( int x = 0; x < n; x++ ) {
		for ( int y = 0; y < n; y++ ) {
			const reliefComplex_t a = f[(size_t)x * n + y];
			const reliefComplex_t b = f[(size_t)( ( n - x ) & ( n - 1 ) ) * n + ( ( n - y ) & ( n - 1 ) )];
			// the transforms of gx and gy
			const float xr = ( a.real() + b.real() ) * 0.5f, xi = ( a.imag() - b.imag() ) * 0.5f;
			const float yr = ( a.imag() + b.imag() ) * 0.5f, yi = ( b.real() - a.real() ) * 0.5f;
			const reliefComplex_t dx = symbol[x], dy = symbol[y];
			const float square = dx.real() * dx.real() + dx.imag() * dx.imag() + dy.real() * dy.real() + dy.imag() * dy.imag();
			if ( !( square > 0.0f ) ) {
				h[(size_t)x * n + y] = 0.0f;
				continue;
			}
			// 8 bit normals drift: tiny errors add up over the whole tile, so the slowest waves count less
			const double cycles = waves[x] * waves[x] + waves[y] * waves[y];
			double keep = staggered ? 1.0 : cycles / ( cycles + 0.5 );
			if ( atlas && cycles < 200.0 ) {
				keep *= 1.0 - exp( -cycles / 9.0 );
			}
			const float k = (float)keep * norm / square;
			h[(size_t)x * n + y] = reliefComplex_t( ( xr * dx.real() + xi * dx.imag() + yr * dy.real() + yi * dy.imag() ) * k,
				( xi * dx.real() - xr * dx.imag() + yi * dy.real() - yr * dy.imag() ) * k );
		}
	}
	Relief_FFT2D( h, n, true );
	out.resize( h.size() );
	for ( size_t i = 0; i < h.size(); i++ ) {
		out[i] = h[i].real();
	}
}

/*
====================
Relief_IntegrateRobust

	Painted normal maps are not the slopes of any surface: a bevel is often missing on one side of a panel. Least
	squares spreads such an error over everything around it, which bends straight ribs and flat plates like melted
	wax. The sum of absolute errors instead of squared ones leaves the whole error at the few texels that cause it
	(split Bregman iterations, each one the same Fourier solve).
====================
*/
static void Relief_IntegrateRobust( const std::vector<float> &gx, const std::vector<float> &gy, int n, bool atlas, std::vector<float> &h ) {
	const int ITERATIONS = 20;
	const float SHRINK = 0.1f;
	const int mask = n - 1;
	std::vector<float> sx( gx.size() ), sy( gx.size() ), bx( gx.size(), 0.0f ), by( gx.size(), 0.0f ), tx, ty;
	for ( int y = 0; y < n; y++ ) {
		for ( int x = 0; x < n; x++ ) {
			const size_t i = (size_t)y * n + x;
			sx[i] = 0.5f * ( gx[i] + gx[(size_t)y * n + ( ( x + 1 ) & mask )] );
			sy[i] = 0.5f * ( gy[i] + gy[(size_t)( ( y + 1 ) & mask ) * n + x] );
		}
	}
	tx = sx;
	ty = sy;
	Relief_Integrate( tx, ty, n, atlas, true, h );
	for ( int k = 0; k < ITERATIONS; k++ ) {
		for ( int y = 0; y < n; y++ ) {
			for ( int x = 0; x < n; x++ ) {
				const size_t i = (size_t)y * n + x;
				const float ex = h[(size_t)y * n + ( ( x + 1 ) & mask )] - h[i] - sx[i] + bx[i];
				const float ey = h[(size_t)( ( y + 1 ) & mask ) * n + x] - h[i] - sy[i] + by[i];
				const float length = sqrtf( ex * ex + ey * ey );
				const float keep = length > SHRINK ? 1.0f - SHRINK / length : 0.0f;
				bx[i] = ex - ex * keep;
				by[i] = ey - ey * keep;
				tx[i] = sx[i] + ex * keep - bx[i];
				ty[i] = sy[i] + ey * keep - by[i];
			}
		}
		Relief_Integrate( tx, ty, n, atlas, true, h );
	}
}

/*
====================
Relief_SmoothContours

	Moves the height contours by their curvature, which takes the stairs that a coarse picture makes of a slanted or
	round edge out of it and leaves straight edges and the height of plateaus alone.
====================
*/
static void Relief_SmoothContours( std::vector<float> &h, int n, int iterations ) {
	const int mask = n - 1;
	std::vector<float> next( h.size() );
	for ( int k = 0; k < iterations; k++ ) {
		for ( int y = 0; y < n; y++ ) {
			const float *r0 = &h[(size_t)( ( y - 1 ) & mask ) * n], *r1 = &h[(size_t)y * n], *r2 = &h[(size_t)( ( y + 1 ) & mask ) * n];
			for ( int x = 0; x < n; x++ ) {
				const int l = ( x - 1 ) & mask, r = ( x + 1 ) & mask;
				const float hx = ( r1[r] - r1[l] ) * 0.5f, hy = ( r2[x] - r0[x] ) * 0.5f;
				const float hxx = r1[r] - 2.0f * r1[x] + r1[l], hyy = r2[x] - 2.0f * r1[x] + r0[x];
				const float hxy = ( r2[r] - r2[l] - r0[r] + r0[l] ) * 0.25f;
				const float g = hx * hx + hy * hy;
				next[(size_t)y * n + x] = r1[x] + 0.2f * ( hxx * hy * hy - 2.0f * hx * hy * hxy + hyy * hx * hx ) / ( g + 1e-4f );
			}
		}
		h.swap( next );
	}
}

/*
====================
Relief_FieldFromNormals

	A normal map stores the slopes of the surface it was made from; the heights that fit them are the solution of a
	Poisson equation, which a wrapping texture lets us solve with a Fourier transform (Frankot and Chellappa 1988).
	This gives stock materials without a height map their depth.
====================
*/
bool Relief_FieldFromNormals( const uint8_t *rgba, int width, int height, int size, reliefField_t &field, bool atlas ) {
	if ( !rgba || width < 1 || height < 1 ) {
		return false;
	}
	std::vector<float> sx( (size_t)width * height ), sy( sx.size() ), rx, ry;
	for ( size_t i = 0; i < sx.size(); i++ ) {
		const float nx = ( rgba[i * 4 + 0] - 128 ) / 127.0f;
		const float ny = ( rgba[i * 4 + 1] - 128 ) / 127.0f;
		// steeper than about 75 degrees is noise more often than shape
		const float nz = std::max( ( rgba[i * 4 + 2] - 128 ) / 127.0f, 0.25f );
		// R_HeightmapToNormalMap: normal = ( -dh/dx, -dh/dy, 1 ), y down the image like t
		sx[i] = -nx / nz;
		sy[i] = -ny / nz;
	}
	// the solver's grid; its cost doesn't allow more than 256 for hundreds of textures at a level load
	const int m = Relief_FieldSize( width, height, std::min( size, 256 ) );
	// two cells per texel leave room for smooth outlines
	const int n = Relief_FieldSize( width * 2, height * 2, size );
	field.size = n;
	field.sourceWidth = width;
	field.sourceHeight = height;
	field.inTexels = true;

	std::vector<float> gx( (size_t)m * m ), gy( gx.size() ), coarse, heights;
	// slopes are texel per texel of the source; per cell of the grid here
	Relief_Resample( sx, width, height, m, rx );
	Relief_Resample( sy, width, height, m, ry );
	for ( size_t i = 0; i < gx.size(); i++ ) {
		gx[i] = rx[i] * (float)width / m;
		gy[i] = ry[i] * (float)height / m;
	}
	Relief_IntegrateRobust( gx, gy, m, atlas, coarse );

	const int source = Relief_FieldSize( width, height, size );
	if ( source > m ) {
		// the details that the solver's grid is too coarse for come from the plain solution
		std::vector<float> plain;
		Relief_Integrate( gx, gy, m, atlas, false, plain );
		for ( size_t i = 0; i < coarse.size(); i++ ) {
			coarse[i] -= plain[i];
		}
		Relief_Resample( sx, width, height, source, rx );
		Relief_Resample( sy, width, height, source, ry );
		gx.resize( rx.size() );
		gy.resize( rx.size() );
		for ( size_t i = 0; i < gx.size(); i++ ) {
			gx[i] = rx[i] * (float)width / source;
			gy[i] = ry[i] * (float)height / source;
		}
		Relief_Integrate( gx, gy, source, atlas, false, plain );
		std::vector<float> correction;
		Relief_ResampleGrid( coarse, m, source, correction );
		for ( size_t i = 0; i < plain.size(); i++ ) {
			correction[i] += plain[i];
		}
		coarse.swap( correction );
	}
	Relief_ResampleGrid( coarse, source, n, heights );
	Relief_SmoothContours( heights, n, n > source ? 12 : 4 );
	if ( !Relief_Quantize( heights, 0.001f, field ) ) {
		return false;
	}
	Relief_BuildErrors( field );
	return true;
}

/*
====================
Relief_BuildErrors

	The network's vertexes are the middles of the longest edges ("hypotenuses") of its triangles. With step s = 1, 2, 4...
	size / 2 there are two kinds per step:
	  edge vertex:   one coordinate an odd multiple of s, the other a multiple of 2 s; its hypotenuse runs along the axis
	  center vertex: both coordinates odd multiples of s; its hypotenuse is a diagonal
	Splitting a triangle at an edge vertex of step s makes triangles split at center vertexes of step s / 2, splitting at a
	center vertex of step s makes triangles split at edge vertexes of step s. An error includes the errors of everything
	below, so whoever needs a vertex also gets every vertex above it and no gaps can open.
====================
*/
void Relief_BuildErrors( reliefField_t &field ) {
	const int n = field.size, mask = n - 1;
	field.errors.assign( field.heights.size(), 0 );
	const uint16_t *h = field.heights.data();
	uint16_t *e = field.errors.data();
#define AT( x, y ) ( (size_t)( ( y ) & mask ) * n + ( ( x ) & mask ) )
	for ( int s = 1; s < n; s *= 2 ) {
		const int half = s / 2;
		for ( int y = 0; y < n; y += s ) {
			// edge vertexes
			const bool oddRow = ( ( y / s ) & 1 ) != 0;
			for ( int x = oddRow ? 0 : s; x < n; x += 2 * s ) {
				const int dx = oddRow ? 0 : s, dy = oddRow ? s : 0;
				int err = abs( 2 * (int)h[AT( x, y )] - (int)h[AT( x - dx, y - dy )] - (int)h[AT( x + dx, y + dy )] ) / 2;
				if ( half ) {
					err = std::max( err, (int)std::max( std::max( e[AT( x - half, y - half )], e[AT( x + half, y - half )] ),
						std::max( e[AT( x - half, y + half )], e[AT( x + half, y + half )] ) ) );
				}
				e[AT( x, y )] = (uint16_t)err;
			}
		}
		for ( int y = s; y < n; y += 2 * s ) {
			for ( int x = s; x < n; x += 2 * s ) {
				// the diagonal goes from a corner of the enclosing 4 s cell to its center
				const int px = ( ( ( x - s ) / s ) & 2 ) ? x - s : x + s;
				const int py = ( ( ( y - s ) / s ) & 2 ) ? y - s : y + s;
				int qx = px, qy = py;
				if ( 2 * s == n ) {
					qx = 0;
					qy = 0;		// the tile's own diagonal ( 0 0 ) - ( n n )
				}
				int err = abs( 2 * (int)h[AT( x, y )] - (int)h[AT( qx, qy )] - (int)h[AT( 2 * x - qx, 2 * y - qy )] ) / 2;
				err = std::max( err, (int)std::max( std::max( e[AT( x - s, y )], e[AT( x + s, y )] ),
					std::max( e[AT( x, y - s )], e[AT( x, y + s )] ) ) );
				e[AT( x, y )] = (uint16_t)err;
			}
		}
	}
#undef AT
}

/*
================================================================================================

	Meshing

================================================================================================
*/

struct rvec_t {
	double		x, y, z;
				rvec_t() : x( 0 ), y( 0 ), z( 0 ) {}
				rvec_t( double a, double b, double c ) : x( a ), y( b ), z( c ) {}
	explicit	rvec_t( const float *f ) : x( f[0] ), y( f[1] ), z( f[2] ) {}
	rvec_t		operator+( const rvec_t &o ) const { return rvec_t( x + o.x, y + o.y, z + o.z ); }
	rvec_t		operator-( const rvec_t &o ) const { return rvec_t( x - o.x, y - o.y, z - o.z ); }
	rvec_t		operator*( double k ) const { return rvec_t( x * k, y * k, z * k ); }
	double		Dot( const rvec_t &o ) const { return x * o.x + y * o.y + z * o.z; }
	rvec_t		Cross( const rvec_t &o ) const { return rvec_t( y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x ); }
	double		Length() const { return sqrt( Dot( *this ) ); }
	rvec_t		Normalized() const { const double l = Length(); return l > 1e-12 ? *this * ( 1.0 / l ) : *this; }
};

/*
====================
Lerp
====================
*/
static rvec_t Lerp( const rvec_t &a, const rvec_t &b, double t ) {
	return a + ( b - a ) * t;
}

typedef enum {
	EDGE_BORDER,		// can't move
	EDGE_FLAT,			// between two triangles of one chart
	EDGE_SMOOTH			// between two triangles of a curved surface
} reliefEdgeKind_t;

typedef struct {
	int					v[2];		// welded vertexes, v[0] < v[1]
	int					count;
	int					tri[2];
	reliefEdgeKind_t	kind;
} reliefEdge_t;

typedef struct {
	int			v[3];			// source vertexes
	int			w[3];			// welded
	int			e[3];			// edge c: corner c to corner c + 1
	double		uv[3][2];		// in cells of the field
	double		det;			// twice the area in cells, signed
	bool		valid;
	rvec_t		origin, uAxis, vAxis;		// position = origin + uAxis * u + vAxis * v
	rvec_t		normal;			// Doom's front
	double		area;			// world units squared
	int			component;
	int			chart;
} reliefTri_t;

typedef struct {
	rvec_t	a, b;
} reliefSegment_t;

typedef struct {
	std::vector<int>				tris;
	std::vector<reliefSegment_t>	borders;
	std::vector<reliefSegment_t>	cellBorders;	// the same in texture space, z = 0
	double							area, cells, borderLength;
	double							curveRadius;	// tightest bend
	double							stretch;		// most world units per cell
	bool							curved;
	rvec_t							mins, maxs;
	double							scale;			// world units per 16 bit height step
	double							offset;			// world units, of height value 0
	double							lowest, highest;	// props: limits of the depth
	bool							flat;
} reliefComponent_t;

/*
===============================================================================

	idReliefTable

	Open addressing hash of two 64 bit keys

===============================================================================
*/

template< class T >
class idReliefTable {
public:
						idReliefTable() : used( 0 ) { slots.resize( 1024 ); }
	// returns the entry, isNew when the caller has to fill it in
	T *					Find( uint64_t a, uint64_t b, bool &isNew ) {
		if ( used * 2 >= slots.size() ) {
			std::vector<slot_t> old;
			old.swap( slots );
			slots.resize( old.size() * 2 );
			for ( size_t i = 0; i < old.size(); i++ ) {
				if ( old[i].inUse ) {
					slots[Probe( old[i].a, old[i].b )] = old[i];
				}
			}
		}
		slot_t &s = slots[Probe( a, b )];
		isNew = !s.inUse;
		if ( isNew ) {
			s.inUse = true;
			s.a = a;
			s.b = b;
			used++;
		}
		return &s.value;
	}
private:
	struct slot_t {
		uint64_t	a, b;
		T			value;
		bool		inUse;
					slot_t() : a( 0 ), b( 0 ), value(), inUse( false ) {}
	};
	std::vector<slot_t>	slots;
	size_t				used;

	size_t				Probe( uint64_t a, uint64_t b ) const {
		uint64_t h = ( a ^ ( b * 0x9e3779b97f4a7c15ull ) ) * 0xff51afd7ed558ccdull;
		h ^= h >> 32;
		size_t i = (size_t)h & ( slots.size() - 1 );
		while ( slots[i].inUse && ( slots[i].a != a || slots[i].b != b ) ) {
			i = ( i + 1 ) & ( slots.size() - 1 );
		}
		return i;
	}
};

// a corner of a network triangle, in cells; not wrapped
typedef struct {
	int		u, v;
} reliefPoint_t;

// a vertex of a clipped network triangle
typedef enum {
	PV_POINT,			// corner a of the network triangle
	PV_CROSS,			// edge a of the network triangle meets edge b of the surface triangle
	PV_CORNER			// corner a of the surface triangle
} reliefPolyType_t;

typedef struct {
	double				u, v;
	reliefPolyType_t	type;
	int					a, b;
	int					line;		// of the edge to the next vertex: 0..2 network triangle, 3..5 surface triangle
} reliefPolyVert_t;

const int MAX_POLY = 12;
const double CELL_EPSILON = 1e-3;		// texture coordinates are floats: this many cells are the same place

/*
===============================================================================

	idReliefMesher

	Turns one height field into triangles, as few as the wanted accuracy allows.

===============================================================================
*/

class idReliefMesher {
public:
							idReliefMesher( const reliefField_t &f, const reliefVert_t *v, int nv, const int *ix, int ni, const reliefParms_t &p, reliefMesh_t &o )
							: field( f ), src( v ), numSrc( nv ), srcIndexes( ix ), numSrcIndexes( ni ), parms( p ), out( o ) {}
	reliefResult_t			Build();

private:
	const reliefField_t &	field;
	const reliefVert_t *	src;
	int						numSrc;
	const int *				srcIndexes;
	int						numSrcIndexes;
	const reliefParms_t &	parms;
	reliefMesh_t &			out;

	int						n, mask;
	rvec_t					camera;
	std::vector<int>		weld;		// source vertex -> welded
	std::vector<rvec_t>		weldNormal;	// of curved surfaces
	std::vector<reliefEdge_t>	edges;
	std::vector<reliefTri_t>	tris;
	std::vector<reliefComponent_t>	comps;
	std::vector<double>		levelReach;	// per level: how far, in cells, the vertexes below one can be from it
	std::vector<double>		levelLength;	// per level: length of the hypotenuse in cells
	idReliefTable<uint32_t>	vertTable;
	idReliefTable<float>	depthTable;
	std::vector<int>		arena;		// candidate lists of the recursion
	bool					tooBig;

	// of the chart being meshed
	const reliefComponent_t *	comp;
	const reliefTri_t *		chartTri;	// gives the chart its mapping
	int						chartId;
	double					curvedError;	// curved surfaces: one allowed error and size for all of it
	double					curvedLength;
	double					shift[2];	// whole tiles taken off the texture coordinates, in cells

	void					Weld();
	void					Connect();
	void					Measure();
	void					HeightRange( const reliefComponent_t &c, int &lowest, int &highest ) const;
	double					Thickness( const reliefComponent_t &c ) const;
	double					GapBehind( const reliefComponent_t &c ) const;
	void					AddContacts( reliefComponent_t &c ) const;
	void					EmitFlat( const reliefComponent_t &c );
	void					MeshChart( const std::vector<int> &chart );
	void					Recurse_r( const reliefPoint_t &a, const reliefPoint_t &b, const reliefPoint_t &c, int level,
							int firstTri, int numTris, int firstSeg, int numSegs );
	void					Leaf( const reliefPoint_t p[3], int firstTri, int numTris );
	int						Clip( const reliefPoint_t p[3], const reliefTri_t &t, reliefPolyVert_t *poly ) const;
	uint32_t				PolyVertex( const reliefPoint_t p[3], const reliefTri_t &t, const reliefPolyVert_t &pv );
	uint32_t				PointVertex( const reliefPoint_t &p );
	uint32_t				SourceVertex( int component, int v );
	void					Triangle( uint32_t a, uint32_t b, uint32_t c, bool flip );
	bool					Split( const reliefPoint_t &mid, int level, int firstSeg, int numSegs ) const;

	double					RawDepth( const reliefPoint_t &p ) const {
		const double depth = comp->offset + field.heights[(size_t)( p.v & mask ) * n + ( p.u & mask )] * comp->scale;
		return std::min( std::max( depth, comp->lowest ), comp->highest );
	}
	rvec_t					ChartPosition( double u, double v ) const { return chartTri->origin + chartTri->uAxis * u + chartTri->vAxis * v; }
	double					Fade( const rvec_t &p ) const;
	double					PointDepth( const reliefPoint_t &p );
	double					AllowedError( double distance ) const {
		if ( parms.prop ) {
			return std::max( (double)parms.minError, (double)parms.errorPerUnit * parms.uniformDistance );
		}
		return std::max( (double)parms.minError, parms.errorPerUnit * std::max( distance - parms.reuseRadius, 1.0 ) );
	}
	uint32_t				AddVertex( const rvec_t &pos, const rvec_t &dir, double depth, double u, double v,
							const reliefVert_t &a, const reliefVert_t &b, const reliefVert_t &c, const double w[3] );
};

/*
====================
SegmentDistance
====================
*/
static double SegmentDistance( const rvec_t &p, const reliefSegment_t &s ) {
	const rvec_t d = s.b - s.a;
	const double len2 = d.Dot( d );
	const double t = len2 > 0.0 ? std::min( std::max( ( p - s.a ).Dot( d ) / len2, 0.0 ), 1.0 ) : 0.0;
	return ( s.a + d * t - p ).Length();
}

/*
====================
Cross2
====================
*/
static double Cross2( double ax, double ay, double bx, double by ) {
	return ax * by - ay * bx;
}

/*
====================
idReliefMesher::Weld

	Vertexes at the same place (dmap writes positions that are equal or a tiny rounding apart)
====================
*/
void idReliefMesher::Weld() {
	std::unordered_map<uint64_t, std::vector<int> > cells;
	cells.reserve( numSrc );
	weld.resize( numSrc );
	const double cellSize = 1.0, epsilon = 1.0 / 64.0;
	for ( int i = 0; i < numSrc; i++ ) {
		const float *p = src[i].xyz;
		int found = -1;
		int lo[3], hi[3];
		for ( int k = 0; k < 3; k++ ) {
			lo[k] = (int)floor( ( p[k] - epsilon ) / cellSize );
			hi[k] = (int)floor( ( p[k] + epsilon ) / cellSize );
		}
#define CELL_KEY( x, y, z ) ( ( (uint64_t)(uint32_t)( x ) & 0x1fffff ) | ( ( (uint64_t)(uint32_t)( y ) & 0x1fffff ) << 21 ) | ( ( (uint64_t)(uint32_t)( z ) & 0x1fffff ) << 42 ) )
		for ( int x = lo[0]; x <= hi[0] && found < 0; x++ ) {
			for ( int y = lo[1]; y <= hi[1] && found < 0; y++ ) {
				for ( int z = lo[2]; z <= hi[2] && found < 0; z++ ) {
					std::unordered_map<uint64_t, std::vector<int> >::const_iterator it = cells.find( CELL_KEY( x, y, z ) );
					if ( it == cells.end() ) {
						continue;
					}
					for ( size_t j = 0; j < it->second.size(); j++ ) {
						const float *q = src[it->second[j]].xyz;
						if ( fabs( p[0] - q[0] ) <= epsilon && fabs( p[1] - q[1] ) <= epsilon && fabs( p[2] - q[2] ) <= epsilon ) {
							found = it->second[j];
							break;
						}
					}
				}
			}
		}
		if ( found < 0 ) {
			found = i;
			cells[CELL_KEY( (int)floor( p[0] / cellSize ), (int)floor( p[1] / cellSize ), (int)floor( p[2] / cellSize ) )].push_back( i );
		}
#undef CELL_KEY
		weld[i] = found;
	}
}

/*
====================
UnionFind
====================
*/
static int UnionFind( std::vector<int> &parent, int i ) {
	while ( parent[i] != i ) {
		parent[i] = parent[parent[i]];
		i = parent[i];
	}
	return i;
}

/*
====================
idReliefMesher::Connect

	Triangles, their mapping from texture space to space, the edges between them, and what belongs together
====================
*/
void idReliefMesher::Connect() {
	// whole tiles off, so that far away texture coordinates keep their precision
	double lowest[2] = { DBL_MAX, DBL_MAX };
	for ( int i = 0; i < numSrcIndexes; i++ ) {
		for ( int k = 0; k < 2; k++ ) {
			lowest[k] = std::min( lowest[k], (double)src[srcIndexes[i]].st[k] );
		}
	}
	shift[0] = floor( lowest[0] ) * n;
	shift[1] = floor( lowest[1] ) * n;

	std::unordered_map<uint64_t, int> edgeIds;
	tris.resize( numSrcIndexes / 3 );
	for ( size_t t = 0; t < tris.size(); t++ ) {
		reliefTri_t &tri = tris[t];
		for ( int c = 0; c < 3; c++ ) {
			tri.v[c] = srcIndexes[t * 3 + c];
			tri.w[c] = weld[tri.v[c]];
			for ( int k = 0; k < 2; k++ ) {
				tri.uv[c][k] = (double)src[tri.v[c]].st[k] * n - shift[k];
			}
		}
		const rvec_t p0( src[tri.w[0]].xyz ), p1( src[tri.w[1]].xyz ), p2( src[tri.w[2]].xyz );
		const rvec_t cross = ( p2 - p0 ).Cross( p1 - p0 );
		tri.area = cross.Length() * 0.5;
		tri.normal = cross.Normalized();
		const double u1 = tri.uv[1][0] - tri.uv[0][0], v1 = tri.uv[1][1] - tri.uv[0][1];
		const double u2 = tri.uv[2][0] - tri.uv[0][0], v2 = tri.uv[2][1] - tri.uv[0][1];
		tri.det = Cross2( u1, v1, u2, v2 );
		tri.valid = tri.area > 1e-4 && fabs( tri.det ) > 1e-3 && fabs( tri.uv[0][0] ) < 1e8 && fabs( tri.uv[0][1] ) < 1e8;
		tri.component = (int)t;
		tri.chart = (int)t;
		if ( tri.valid ) {
			tri.uAxis = ( ( p1 - p0 ) * v2 - ( p2 - p0 ) * v1 ) * ( 1.0 / tri.det );
			tri.vAxis = ( ( p2 - p0 ) * u1 - ( p1 - p0 ) * u2 ) * ( 1.0 / tri.det );
			tri.origin = p0 - tri.uAxis * tri.uv[0][0] - tri.vAxis * tri.uv[0][1];
		}
		for ( int c = 0; c < 3; c++ ) {
			const int a = tri.w[c], b = tri.w[( c + 1 ) % 3];
			const uint64_t key = ( (uint64_t)std::min( a, b ) << 32 ) | (uint32_t)std::max( a, b );
			std::pair<std::unordered_map<uint64_t, int>::iterator, bool> r = edgeIds.insert( std::make_pair( key, (int)edges.size() ) );
			if ( r.second ) {
				reliefEdge_t e;
				e.v[0] = std::min( a, b );
				e.v[1] = std::max( a, b );
				e.count = 0;
				e.tri[0] = e.tri[1] = -1;
				e.kind = EDGE_BORDER;
				edges.push_back( e );
			}
			reliefEdge_t &e = edges[r.first->second];
			if ( e.count < 2 ) {
				e.tri[e.count] = (int)t;
			}
			e.count++;
			tri.e[c] = r.first->second;
		}
	}

	std::vector<int> chartOf( tris.size() ), compOf( tris.size() );
	for ( size_t t = 0; t < tris.size(); t++ ) {
		chartOf[t] = compOf[t] = (int)t;
	}
	for ( size_t i = 0; i < edges.size(); i++ ) {
		reliefEdge_t &e = edges[i];
		if ( e.count != 2 || e.tri[0] == e.tri[1] ) {
			continue;
		}
		const reliefTri_t &a = tris[e.tri[0]], &b = tris[e.tri[1]];
		if ( !a.valid || !b.valid || ( a.det > 0.0 ) != ( b.det > 0.0 ) ) {
			continue;
		}
		// the texture must continue across the edge
		bool same = true, smooth = true;
		for ( int end = 0; end < 2; end++ ) {
			int ca = 0, cb = 0;
			for ( int c = 0; c < 3; c++ ) {
				if ( a.w[c] == e.v[end] ) {
					ca = c;
				}
				if ( b.w[c] == e.v[end] ) {
					cb = c;
				}
			}
			if ( fabs( a.uv[ca][0] - b.uv[cb][0] ) > 0.05 || fabs( a.uv[ca][1] - b.uv[cb][1] ) > 0.05 ) {
				same = false;
			}
			if ( rvec_t( src[a.v[ca]].normal ).Dot( rvec_t( src[b.v[cb]].normal ) ) < 0.7 ) {
				smooth = false;
			}
		}
		if ( !same || !smooth ) {
			continue;
		}
		bool flat = a.normal.Dot( b.normal ) > 0.9999;
		for ( int c = 0; c < 3 && flat; c++ ) {
			const rvec_t p( src[b.w[c]].xyz ), q( src[a.w[c]].xyz );
			if ( ( a.origin + a.uAxis * b.uv[c][0] + a.vAxis * b.uv[c][1] - p ).Length() > 0.05 || ( b.origin + b.uAxis * a.uv[c][0] + b.vAxis * a.uv[c][1] - q ).Length() > 0.05 ) {
				flat = false;
			}
		}
		e.kind = flat ? EDGE_FLAT : EDGE_SMOOTH;
		compOf[UnionFind( compOf, e.tri[0] )] = UnionFind( compOf, e.tri[1] );
		if ( flat ) {
			chartOf[UnionFind( chartOf, e.tri[0] )] = UnionFind( chartOf, e.tri[1] );
		}
	}

	std::vector<int> compIndex( tris.size(), -1 );
	for ( size_t t = 0; t < tris.size(); t++ ) {
		const int root = UnionFind( compOf, (int)t );
		if ( compIndex[root] < 0 ) {
			compIndex[root] = (int)comps.size();
			comps.push_back( reliefComponent_t() );
		}
		tris[t].component = compIndex[root];
		tris[t].chart = UnionFind( chartOf, (int)t );
		comps[compIndex[root]].tris.push_back( (int)t );
	}

	// vertexes that were written twice can have texture coordinates a rounding apart: one place, one coordinate,
	// or hairline gaps would show between the triangles in texture space
	std::unordered_map<uint64_t, std::vector<std::pair<double, double> > > places;
	for ( size_t t = 0; t < tris.size(); t++ ) {
		reliefTri_t &tri = tris[t];
		for ( int c = 0; c < 3; c++ ) {
			std::vector<std::pair<double, double> > &list = places[( (uint64_t)(uint32_t)tri.component << 32 ) | (uint32_t)tri.w[c]];
			size_t i = 0;
			while ( i < list.size() && ( fabs( list[i].first - tri.uv[c][0] ) > 0.05 || fabs( list[i].second - tri.uv[c][1] ) > 0.05 ) ) {
				i++;
			}
			if ( i == list.size() ) {
				list.push_back( std::make_pair( tri.uv[c][0], tri.uv[c][1] ) );
			}
			tri.uv[c][0] = list[i].first;
			tri.uv[c][1] = list[i].second;
		}
		// the coordinates may have moved a little
		if ( tri.valid ) {
			const rvec_t p0( src[tri.w[0]].xyz ), p1( src[tri.w[1]].xyz ), p2( src[tri.w[2]].xyz );
			const double u1 = tri.uv[1][0] - tri.uv[0][0], v1 = tri.uv[1][1] - tri.uv[0][1];
			const double u2 = tri.uv[2][0] - tri.uv[0][0], v2 = tri.uv[2][1] - tri.uv[0][1];
			const double det = Cross2( u1, v1, u2, v2 );
			if ( det * tri.det > 0.0 && fabs( det ) > 1e-6 ) {
				tri.det = det;
				tri.uAxis = ( ( p1 - p0 ) * v2 - ( p2 - p0 ) * v1 ) * ( 1.0 / det );
				tri.vAxis = ( ( p2 - p0 ) * u1 - ( p1 - p0 ) * u2 ) * ( 1.0 / det );
				tri.origin = p0 - tri.uAxis * tri.uv[0][0] - tri.vAxis * tri.uv[0][1];
			}
		}
	}
}

/*
====================
idReliefMesher::HeightRange

	How deep each connected part may go, and what is seen of it from the camera
	the heights that a part of a prop really uses out of its atlas
====================
*/
void idReliefMesher::HeightRange( const reliefComponent_t &c, int &lowest, int &highest ) const {
	lowest = 65535;
	highest = 0;
	const int step = std::max( 1, (int)sqrt( c.cells / 16384.0 ) );
	for ( size_t i = 0; i < c.tris.size(); i++ ) {
		const reliefTri_t &t = tris[c.tris[i]];
		if ( !t.valid ) {
			continue;
		}
		double lo[2], hi[2];
		for ( int k = 0; k < 2; k++ ) {
			lo[k] = floor( std::min( t.uv[0][k], std::min( t.uv[1][k], t.uv[2][k] ) ) );
			hi[k] = ceil( std::max( t.uv[0][k], std::max( t.uv[1][k], t.uv[2][k] ) ) );
			// a tiled texture repeats: one tile says it all
			hi[k] = std::min( hi[k], lo[k] + 2.0 * n );
		}
		for ( int v = (int)lo[1]; v <= (int)hi[1]; v += step ) {
			for ( int u = (int)lo[0]; u <= (int)hi[0]; u += step ) {
				bool in = true;
				for ( int k = 0; k < 3 && in; k++ ) {
					const double *e0 = t.uv[k], *e1 = t.uv[( k + 1 ) % 3];
					in = ( t.det > 0.0 ? 1.0 : -1.0 ) * Cross2( e1[0] - e0[0], e1[1] - e0[1], u - e0[0], v - e0[1] ) >= 0.0;
				}
				if ( in ) {
					const int h = field.heights[(size_t)( v & mask ) * n + ( u & mask )];
					lowest = std::min( lowest, h );
					highest = std::max( highest, h );
				}
			}
		}
	}
}

/*
====================
idReliefMesher::Thickness

	How far it is from a part of a prop through the model to its other side, where it is thinnest
====================
*/
double idReliefMesher::Thickness( const reliefComponent_t &c ) const {
	double thinnest = DBL_MAX;
	// some 3 million ray triangle tests at most, a few ten milliseconds
	const size_t rays = std::min( (size_t)96, (size_t)( 3000000.0 / ( (double)std::max( parms.numSolidTris, 1 ) * comps.size() ) ) + 4 );
	const size_t points = c.tris.size() * 4;
	size_t step = std::max( (size_t)1, points / rays );
	step += step > 1 ? 1 - ( step & 1 ) : 0;		// odd, so that it goes through all four places
	for ( size_t ray = 0; ray < points; ray += step ) {
		const reliefTri_t &t = tris[c.tris[ray / 4]];
		if ( t.area <= 1e-4 ) {
			continue;
		}
		// the middle and next to the corners: what is close behind a big panel often is so only at its rim
		const int corner = (int)( ray & 3 );
		double w[3] = { 1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0 };
		if ( corner < 3 ) {
			w[0] = w[1] = w[2] = 0.05;
			w[corner] = 0.9;
		}
		const rvec_t from = rvec_t( src[t.v[0]].xyz ) * w[0] + rvec_t( src[t.v[1]].xyz ) * w[1] + rvec_t( src[t.v[2]].xyz ) * w[2];
		const rvec_t dir = t.normal * -1.0;
		for ( int s = 0; s < parms.numSolidTris; s++ ) {
			const float *q = parms.solid + (size_t)s * 9;
			const rvec_t a( q ), e1 = rvec_t( q + 3 ) - a, e2 = rvec_t( q + 6 ) - a;
			const rvec_t h = dir.Cross( e2 );
			const double det = e1.Dot( h );
			if ( fabs( det ) < 1e-9 ) {
				continue;
			}
			const rvec_t o = from - a;
			const double u = o.Dot( h ) / det;
			if ( u < 0.0 || u > 1.0 ) {
				continue;
			}
			const rvec_t r = o.Cross( e1 );
			const double v = dir.Dot( r ) / det;
			if ( v < 0.0 || u + v > 1.0 ) {
				continue;
			}
			const double d = e2.Dot( r ) / det;
			if ( d > 0.02 ) {
				thinnest = std::min( thinnest, d );
			} else if ( d > -0.02 && t.normal.Dot( e2.Cross( e1 ).Normalized() ) < -0.9 ) {
				return 0.0;		// a sheet modelled with two sides
			}
		}
	}
	return thinnest;
}

/*
====================
TrianglesOverlap

	Do two triangles cover a common area when seen along the first one's normal? Shared edges don't count.
====================
*/
static bool TrianglesOverlap( const rvec_t a[3], const rvec_t &normal, const rvec_t b[3] ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		const rvec_t *e = pass ? b : a;
		const rvec_t *q = pass ? a : b;
		for ( int k = 0; k < 3; k++ ) {
			const rvec_t d = e[( k + 1 ) % 3] - e[k];
			rvec_t side = normal.Cross( d );
			const double length = side.Length();
			if ( length < 1e-6 ) {
				return false;
			}
			side = side * ( 1.0 / length );
			const double inside = side.Dot( e[( k + 2 ) % 3] - e[k] );
			double nearest = -DBL_MAX;
			for ( int c = 0; c < 3; c++ ) {
				nearest = std::max( nearest, side.Dot( q[c] - e[k] ) * ( inside < 0.0 ? -1.0 : 1.0 ) );
			}
			if ( nearest < 0.02 ) {
				return false;
			}
		}
	}
	return true;
}

/*
====================
idReliefMesher::GapBehind

	The distance to the nearest surface that lies behind a part and faces the same way: the wall behind a poster, a
	notice board or a light strip. Relief deeper than that would come out behind the wall.
====================
*/
double idReliefMesher::GapBehind( const reliefComponent_t &c ) const {
	double gap = DBL_MAX;
	for ( int s = 0; s < parms.numOthers; s++ ) {
		const float *q = parms.others + (size_t)s * 9;
		const rvec_t b[3] = { rvec_t( q ), rvec_t( q + 3 ), rvec_t( q + 6 ) };
		const double reach = std::min( gap, (double)parms.maxDepth );
		if ( std::min( b[0].x, std::min( b[1].x, b[2].x ) ) > c.maxs.x + reach || std::max( b[0].x, std::max( b[1].x, b[2].x ) ) < c.mins.x - reach
			|| std::min( b[0].y, std::min( b[1].y, b[2].y ) ) > c.maxs.y + reach || std::max( b[0].y, std::max( b[1].y, b[2].y ) ) < c.mins.y - reach
			|| std::min( b[0].z, std::min( b[1].z, b[2].z ) ) > c.maxs.z + reach || std::max( b[0].z, std::max( b[1].z, b[2].z ) ) < c.mins.z - reach ) {
			continue;
		}
		rvec_t normal = ( b[2] - b[0] ).Cross( b[1] - b[0] );
		const double length = normal.Length();
		if ( length < 1e-6 ) {
			continue;
		}
		normal = normal * ( 1.0 / length );
		for ( size_t i = 0; i < c.tris.size(); i++ ) {
			const reliefTri_t &t = tris[c.tris[i]];
			if ( t.area <= 1e-4 || t.normal.Dot( normal ) < 0.999 ) {
				continue;
			}
			const rvec_t a[3] = { rvec_t( src[t.v[0]].xyz ), rvec_t( src[t.v[1]].xyz ), rvec_t( src[t.v[2]].xyz ) };
			const double d = normal.Dot( ( a[0] + a[1] + a[2] ) * ( 1.0 / 3.0 ) - b[0] );
			// closer than 0.02 is the same plane: the surface itself and its neighbours
			if ( d > 0.02 && d < reach && TrianglesOverlap( a, t.normal, b ) ) {
				gap = std::min( gap, d );
				break;
			}
		}
	}
	return gap;
}

/*
====================
idReliefMesher::AddContacts

	Where other brushes stand on a flat part, the relief must fade out like next to its outline: they end at the
	original plane, and with the wall sunk away one could look under a picture frame.
====================
*/
void idReliefMesher::AddContacts( reliefComponent_t &c ) const {
	const size_t outline = c.borders.size();
	for ( int s = 0; s < parms.numOthers; s++ ) {
		const float *q = parms.others + (size_t)s * 9;
		const rvec_t b[3] = { rvec_t( q ), rvec_t( q + 3 ), rvec_t( q + 6 ) };
		// flat: one plane for all of the part
		const reliefTri_t &t = tris[c.tris[0]];
		const rvec_t origin( src[t.v[0]].xyz );
		double d[3], lowest = DBL_MAX, highest = -DBL_MAX;
		for ( int k = 0; k < 3; k++ ) {
			d[k] = t.normal.Dot( b[k] - origin );
			d[k] = fabs( d[k] ) < 0.05 ? 0.0 : d[k];
			lowest = std::min( lowest, d[k] );
			highest = std::max( highest, d[k] );
		}
		// not in front of it, not reaching it, or so deep in it that the relief doesn't come to its end
		if ( highest <= 0.0 || lowest > 0.0 || lowest < -parms.maxDepth ) {
			continue;
		}
		rvec_t p[3];
		int num = 0;
		for ( int k = 0; k < 3; k++ ) {
			const int next = ( k + 1 ) % 3;
			if ( d[k] == 0.0 ) {
				p[num++] = b[k];
			} else if ( d[k] * d[next] < 0.0 ) {
				p[num++] = b[k] + ( b[next] - b[k] ) * ( d[k] / ( d[k] - d[next] ) );
			}
		}
		if ( num != 2 || ( p[0] - p[1] ).Length() < 0.05 ) {
			continue;
		}
		reliefSegment_t line;
		line.a = p[0];
		line.b = p[1];
		if ( std::min( line.a.x, line.b.x ) > c.maxs.x + parms.fade || std::max( line.a.x, line.b.x ) < c.mins.x - parms.fade
			|| std::min( line.a.y, line.b.y ) > c.maxs.y + parms.fade || std::max( line.a.y, line.b.y ) < c.mins.y - parms.fade
			|| std::min( line.a.z, line.b.z ) > c.maxs.z + parms.fade || std::max( line.a.z, line.b.z ) < c.mins.z - parms.fade ) {
			continue;
		}
		// room corners: the outline is there already
		bool known = false;
		for ( size_t i = 0; i < outline && !known; i++ ) {
			known = SegmentDistance( line.a, c.borders[i] ) < 0.05 && SegmentDistance( line.b, c.borders[i] ) < 0.05;
		}
		if ( !known ) {
			c.borders.push_back( line );
		}
	}
}

/*
====================
idReliefMesher::Measure
====================
*/
void idReliefMesher::Measure() {
	weldNormal.assign( numSrc, rvec_t() );
	for ( size_t i = 0; i < comps.size(); i++ ) {
		reliefComponent_t &c = comps[i];
		c.area = c.cells = c.borderLength = 0.0;
		c.curveRadius = DBL_MAX;
		c.stretch = 0.0;
		c.curved = false;
		c.flat = !tris[c.tris[0]].valid;
		c.mins = rvec_t( DBL_MAX, DBL_MAX, DBL_MAX );
		c.maxs = rvec_t( -DBL_MAX, -DBL_MAX, -DBL_MAX );
	}
	for ( size_t t = 0; t < tris.size(); t++ ) {
		const reliefTri_t &tri = tris[t];
		reliefComponent_t &c = comps[tri.component];
		c.area += tri.area;
		c.cells += fabs( tri.det ) * 0.5;
		if ( tri.valid ) {
			c.stretch = std::max( c.stretch, sqrt( tri.uAxis.Dot( tri.uAxis ) + tri.vAxis.Dot( tri.vAxis ) ) );
		}
		for ( int k = 0; k < 3; k++ ) {
			const rvec_t p( src[tri.w[k]].xyz );
			c.mins = rvec_t( std::min( c.mins.x, p.x ), std::min( c.mins.y, p.y ), std::min( c.mins.z, p.z ) );
			c.maxs = rvec_t( std::max( c.maxs.x, p.x ), std::max( c.maxs.y, p.y ), std::max( c.maxs.z, p.z ) );
			const reliefEdge_t &e = edges[tri.e[k]];
			const double length = ( rvec_t( src[e.v[0]].xyz ) - rvec_t( src[e.v[1]].xyz ) ).Length();
			if ( e.kind == EDGE_BORDER ) {
				reliefSegment_t s;
				s.a = rvec_t( src[e.v[0]].xyz );
				s.b = rvec_t( src[e.v[1]].xyz );
				c.borders.push_back( s );
				s.a = rvec_t( tri.uv[k][0], tri.uv[k][1], 0.0 );
				s.b = rvec_t( tri.uv[( k + 1 ) % 3][0], tri.uv[( k + 1 ) % 3][1], 0.0 );
				c.cellBorders.push_back( s );
				c.borderLength += length;
			} else if ( e.kind == EDGE_SMOOTH ) {
				c.curved = true;
				const reliefTri_t &a = tris[e.tri[0]], &b = tris[e.tri[1]];
				const double angle = acos( std::min( std::max( a.normal.Dot( b.normal ), -1.0 ), 1.0 ) );
				if ( angle > 0.01 && length > 1e-3 ) {
					// distance between the middles of the two triangles over the angle between them
					c.curveRadius = std::min( c.curveRadius, ( a.area + b.area ) / length / angle );
				}
			}
		}
	}
	for ( size_t t = 0; t < tris.size(); t++ ) {
		if ( comps[tris[t].component].curved ) {
			for ( int k = 0; k < 3; k++ ) {
				weldNormal[tris[t].w[k]] = weldNormal[tris[t].w[k]] + rvec_t( src[tris[t].v[k]].normal );
			}
		}
	}

	for ( size_t i = 0; i < comps.size(); i++ ) {
		reliefComponent_t &c = comps[i];
		if ( c.flat || c.cells <= 0.0 ) {
			c.flat = true;
			continue;
		}
		double perHeight = parms.scale;		// world units per unit of height
		if ( field.inTexels ) {
			const double texels = c.cells * ( (double)field.sourceWidth / n ) * ( (double)field.sourceHeight / n );
			perHeight *= sqrt( c.area / texels );
		}
		int lowest = 0, highest = 65535;
		if ( parms.prop ) {
			HeightRange( c, lowest, highest );
			if ( lowest >= highest ) {
				c.flat = true;
				continue;
			}
		}
		const double perStep = ( field.hi - field.lo ) / 65535.0;
		double depth = perHeight * perStep * ( highest - lowest );
		// narrow trims and thin pipes keep their shape: area / border is about half the width of a strip
		double limit = parms.maxDepth;
		// A prop's normal map is mostly the difference between a detailed model and
		// this mesh. Its wide shapes are the roundness that the mesh has already: at full depth they dent a barrel.
		const bool baked = parms.prop && field.inTexels;
		if ( c.borderLength > 0.0 ) {
			limit = std::min( limit, ( baked ? 0.12 : 0.25 ) * c.area / c.borderLength );
		}
		limit = std::min( limit, ( baked ? 0.05 : 0.15 ) * c.curveRadius );
		if ( parms.prop && depth > AllowedError( 0.0 ) ) {
			// both sides of a plate go in: they must not meet
			limit = std::min( limit, 0.3 * Thickness( c ) );
		}
		// half of the gap stays free. What is left of a paper on a notice board isn't worth a mesh.
		if ( parms.numOthers && depth > AllowedError( 0.0 ) ) {
			const double free = 0.5 * GapBehind( c );
			if ( free < 0.1 ) {
				c.flat = true;
				continue;
			}
			limit = std::min( limit, free );
			if ( !c.curved ) {
				AddContacts( c );
			}
		}
		if ( depth > limit ) {
			perHeight *= limit / depth;
			depth = limit;
		}
		c.scale = perHeight * perStep;
		c.lowest = -DBL_MAX;
		c.highest = DBL_MAX;
		if ( parms.prop && !parms.outward ) {
			// the highest point that this part uses stays on its surface, whatever the rest of the atlas holds
			c.offset = -c.scale * highest;
			c.lowest = -depth;
			c.highest = 0.0;
		} else {
			c.offset = parms.outward ? perHeight * ( field.lo - ( field.inTexels ? 0.0f : parms.bias ) ) : -depth;
		}
		// nothing to see from the nearest point: keep the original triangles
		const rvec_t nearest( std::min( std::max( camera.x, c.mins.x ), c.maxs.x ), std::min( std::max( camera.y, c.mins.y ), c.maxs.y ),
			std::min( std::max( camera.z, c.mins.z ), c.maxs.z ) );
		c.flat = !( depth > AllowedError( ( nearest - camera ).Length() ) );
	}
}

/*
====================
idReliefMesher::Fade
====================
*/
double idReliefMesher::Fade( const rvec_t &p ) const {
	double nearest = parms.fade;
	for ( size_t i = 0; i < comp->borders.size(); i++ ) {
		const reliefSegment_t &s = comp->borders[i];
		// cheap rejection: most borders are far away
		if ( std::min( s.a.x, s.b.x ) - p.x > nearest || p.x - std::max( s.a.x, s.b.x ) > nearest
			|| std::min( s.a.y, s.b.y ) - p.y > nearest || p.y - std::max( s.a.y, s.b.y ) > nearest
			|| std::min( s.a.z, s.b.z ) - p.z > nearest || p.z - std::max( s.a.z, s.b.z ) > nearest ) {
			continue;
		}
		nearest = std::min( nearest, SegmentDistance( p, s ) );
	}
	return parms.fade > 0.0f ? nearest / parms.fade : 1.0;
}

/*
====================
PointKey
====================
*/
static uint64_t PointKey( const reliefPoint_t &p ) {
	return ( (uint64_t)(uint32_t)p.u << 32 ) | (uint32_t)p.v;
}

/*
====================
idReliefMesher::PointDepth

	Distance from the original surface at a network vertex of a flat chart
====================
*/
double idReliefMesher::PointDepth( const reliefPoint_t &p ) {
	bool isNew;
	float *d = depthTable.Find( PointKey( p ), (uint64_t)chartId, isNew );
	if ( isNew ) {
		*d = (float)( RawDepth( p ) * Fade( ChartPosition( p.u, p.v ) ) );
	}
	return *d;
}

/*
====================
idReliefMesher::AddVertex
====================
*/
uint32_t idReliefMesher::AddVertex( const rvec_t &pos, const rvec_t &dir, double depth, double u, double v,
		const reliefVert_t &a, const reliefVert_t &b, const reliefVert_t &c, const double w[3] ) {
	reliefVert_t o;
	const rvec_t p = pos + dir * depth;
	o.xyz[0] = (float)p.x;
	o.xyz[1] = (float)p.y;
	o.xyz[2] = (float)p.z;
	o.st[0] = (float)( ( u + shift[0] ) / n );
	o.st[1] = (float)( ( v + shift[1] ) / n );
	// the shading frame stays the original surface's: the normal map already holds the slopes of the relief
	const float *an = a.normal, *bn = b.normal, *cn = c.normal;
	float *on = o.normal;
	for ( int k = 0; k < 9; k++ ) {		// normal and both tangents follow each other
		on[k] = (float)( an[k] * w[0] + bn[k] * w[1] + cn[k] * w[2] );
	}
	for ( int f = 0; f < 3; f++ ) {
		float *d = on + f * 3;
		const float len = sqrtf( d[0] * d[0] + d[1] * d[1] + d[2] * d[2] );
		if ( len > 1e-6f ) {
			d[0] /= len;
			d[1] /= len;
			d[2] /= len;
		}
	}
	for ( int k = 0; k < 4; k++ ) {
		o.color[k] = (uint8_t)std::min( std::max( a.color[k] * w[0] + b.color[k] * w[1] + c.color[k] * w[2] + 0.5, 0.0 ), 255.0 );
	}
	out.depth = std::max( out.depth, (float)fabs( depth ) );
	out.verts.push_back( o );
	return (uint32_t)out.verts.size() - 1;
}

// keys of the vertex table: what a vertex is, not where it is, so neighbours share it exactly
enum { KEY_POINT = 1, KEY_CROSS, KEY_CORNER, KEY_SOURCE, KEY_ON_EDGE };

/*
====================
VertexKey
====================
*/
static uint64_t VertexKey( int kind, int owner, uint64_t extra = 0 ) {
	return (uint64_t)kind | ( (uint64_t)(uint32_t)owner << 3 ) | ( extra << 32 );
}

/*
====================
idReliefMesher::SourceVertex
====================
*/
uint32_t idReliefMesher::SourceVertex( int component, int v ) {
	(void)component;
	bool isNew;
	uint32_t *index = vertTable.Find( (uint64_t)v, VertexKey( KEY_SOURCE, 0 ), isNew );
	if ( isNew ) {
		uint32_t made = (uint32_t)out.verts.size();
		out.verts.push_back( src[v] );
		*index = made;
	}
	return *index;
}

/*
====================
idReliefMesher::EmitFlat
====================
*/
void idReliefMesher::EmitFlat( const reliefComponent_t &c ) {
	for ( size_t i = 0; i < c.tris.size(); i++ ) {
		const reliefTri_t &t = tris[c.tris[i]];
		Triangle( SourceVertex( t.component, t.v[0] ), SourceVertex( t.component, t.v[1] ), SourceVertex( t.component, t.v[2] ), false );
	}
}

/*
====================
idReliefMesher::Triangle
====================
*/
void idReliefMesher::Triangle( uint32_t a, uint32_t b, uint32_t c, bool flip ) {
	if ( a == b || b == c || a == c ) {
		return;
	}
	out.indexes.push_back( a );
	out.indexes.push_back( flip ? c : b );
	out.indexes.push_back( flip ? b : c );
	if ( out.indexes.size() / 3 > parms.maxTriangles ) {
		tooBig = true;
	}
}

/*
====================
Barycentric
====================
*/
static void Barycentric( const reliefTri_t &t, double u, double v, double w[3] ) {
	w[1] = Cross2( u - t.uv[0][0], v - t.uv[0][1], t.uv[2][0] - t.uv[0][0], t.uv[2][1] - t.uv[0][1] ) / t.det;
	w[2] = Cross2( t.uv[1][0] - t.uv[0][0], t.uv[1][1] - t.uv[0][1], u - t.uv[0][0], v - t.uv[0][1] ) / t.det;
	w[0] = 1.0 - w[1] - w[2];
}

/*
====================
idReliefMesher::PointVertex

	A network vertex inside a flat chart
====================
*/
uint32_t idReliefMesher::PointVertex( const reliefPoint_t &p ) {
	bool isNew;
	uint32_t *index = vertTable.Find( PointKey( p ), VertexKey( KEY_POINT, chartId ), isNew );
	if ( isNew ) {
		const reliefVert_t &v = src[chartTri->v[0]];
		const double w[3] = { 1.0, 0.0, 0.0 };
		*index = AddVertex( ChartPosition( p.u, p.v ), chartTri->normal, PointDepth( p ), p.u, p.v, v, v, v, w );
	}
	return *index;
}

/*
====================
idReliefMesher::PolyVertex

	The output vertex of a corner of a clipped network triangle. A corner on an edge that two surface triangles share is
	worked out from the edge and the network alone, never from one of the two triangles, so both get the same vertex.
====================
*/
uint32_t idReliefMesher::PolyVertex( const reliefPoint_t p[3], const reliefTri_t &t, const reliefPolyVert_t &clipped ) {
	const bool curved = comp->curved;
	bool isNew;

	// where the network runs through a corner or along an edge of the surface, the same place can come out of the
	// clipping as any of the three types: settle on one
	reliefPolyVert_t pv = clipped;
	const double same = 2.5 * CELL_EPSILON;
	bool settled = false;
	for ( int c = 0; c < 3 && curved && !settled; c++ ) {
		if ( fabs( pv.u - t.uv[c][0] ) < same && fabs( pv.v - t.uv[c][1] ) < same ) {
			pv.type = PV_CORNER;
			pv.a = c;
			settled = true;
		}
	}
	for ( int c = 0; c < 3 && !settled; c++ ) {
		if ( fabs( pv.u - p[c].u ) < same && fabs( pv.v - p[c].v ) < same ) {
			pv.type = PV_POINT;
			pv.a = c;
			settled = true;
		}
	}

	if ( pv.type == PV_POINT ) {
		const reliefPoint_t &q = p[pv.a];
		if ( !curved ) {
			return PointVertex( q );
		}
		double w[3];
		Barycentric( t, q.u, q.v, w );
		// on an edge: shared with the triangle on the other side
		for ( int k = 0; k < 3; k++ ) {
			const int c0 = k, c1 = ( k + 1 ) % 3;
			const double length = sqrt( ( t.uv[c1][0] - t.uv[c0][0] ) * ( t.uv[c1][0] - t.uv[c0][0] ) + ( t.uv[c1][1] - t.uv[c0][1] ) * ( t.uv[c1][1] - t.uv[c0][1] ) );
			if ( fabs( w[( k + 2 ) % 3] * t.det ) > same * length ) {
				continue;
			}
			const reliefEdge_t &e = edges[t.e[k]];
			const bool forward = t.w[c0] == e.v[0];
			double f = std::min( std::max( w[c1], 0.0 ), 1.0 );
			f = forward ? f : 1.0 - f;
			uint32_t *index = vertTable.Find( PointKey( q ), VertexKey( KEY_ON_EDGE, t.e[k], (uint64_t)( e.kind == EDGE_BORDER ? t.component + 1 : 0 ) ), isNew );
			if ( isNew ) {
				const rvec_t pos = Lerp( rvec_t( src[e.v[0]].xyz ), rvec_t( src[e.v[1]].xyz ), f );
				const rvec_t dir = Lerp( weldNormal[e.v[0]].Normalized(), weldNormal[e.v[1]].Normalized(), f ).Normalized();
				const double depth = e.kind == EDGE_BORDER ? 0.0 : RawDepth( q ) * Fade( pos );
				*index = AddVertex( pos, dir, depth, q.u, q.v, src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
			}
			return *index;
		}
		uint32_t *index = vertTable.Find( PointKey( q ), VertexKey( KEY_POINT, chartId ), isNew );
		if ( isNew ) {
			const rvec_t pos = ChartPosition( q.u, q.v );
			const rvec_t dir = ( weldNormal[t.w[0]].Normalized() * w[0] + weldNormal[t.w[1]].Normalized() * w[1] + weldNormal[t.w[2]].Normalized() * w[2] ).Normalized();
			*index = AddVertex( pos, dir, RawDepth( q ) * Fade( pos ), q.u, q.v, src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
		}
		return *index;
	}

	// height of the network triangle at a point inside it
	double nw[3];
	{
		const double det = Cross2( p[1].u - p[0].u, p[1].v - p[0].v, p[2].u - p[0].u, p[2].v - p[0].v );
		nw[1] = Cross2( pv.u - p[0].u, pv.v - p[0].v, p[2].u - p[0].u, p[2].v - p[0].v ) / det;
		nw[2] = Cross2( p[1].u - p[0].u, p[1].v - p[0].v, pv.u - p[0].u, pv.v - p[0].v ) / det;
		nw[0] = 1.0 - nw[1] - nw[2];
	}
	double w[3];
	Barycentric( t, pv.u, pv.v, w );
	const int smoothOwner = curved ? t.component : chartId;

	if ( pv.type == PV_CORNER ) {
		const int v = t.w[pv.a];
		uint32_t *index = vertTable.Find( (uint64_t)v, VertexKey( KEY_CORNER, smoothOwner, curved ? 1 : 0 ), isNew );
		if ( isNew ) {
			const rvec_t pos( src[v].xyz );
			double depth;
			if ( curved ) {
				depth = ( RawDepth( p[0] ) * nw[0] + RawDepth( p[1] ) * nw[1] + RawDepth( p[2] ) * nw[2] ) * Fade( pos );
			} else {
				// exactly on the network triangle, except on the border
				depth = Fade( pos ) <= 1e-6 ? 0.0 : PointDepth( p[0] ) * nw[0] + PointDepth( p[1] ) * nw[1] + PointDepth( p[2] ) * nw[2];
			}
			*index = AddVertex( pos, curved ? weldNormal[v].Normalized() : chartTri->normal, depth, t.uv[pv.a][0], t.uv[pv.a][1],
				src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
		}
		return *index;
	}

	// PV_CROSS: both directions in a fixed order, whoever asks
	const reliefEdge_t &e = edges[t.e[pv.b]];
	int c0 = pv.b, c1 = ( pv.b + 1 ) % 3;
	if ( t.w[c0] != e.v[0] ) {
		std::swap( c0, c1 );
	}
	reliefPoint_t a = p[pv.a], b = p[( pv.a + 1 ) % 3];
	if ( b.u < a.u || ( b.u == a.u && b.v < a.v ) ) {
		std::swap( a, b );
	}
	const int du = b.u - a.u, dv = b.v - a.v;
	int log = 0;
	while ( ( 1 << log ) < std::max( abs( du ), abs( dv ) ) ) {
		log++;
	}
	const uint64_t dir = (uint64_t)( dv == 0 ? 0 : ( du == 0 ? 1 : ( dv > 0 ? 2 : 3 ) ) );
	// a border's vertexes belong to one side; an inner edge has one chart or curved surface on both
	uint32_t *index = vertTable.Find( PointKey( a ), VertexKey( KEY_CROSS, t.e[pv.b], ( dir | ( (uint64_t)log << 2 ) )
		| ( (uint64_t)( e.kind == EDGE_BORDER ? t.component + 1 : 0 ) << 7 ) ), isNew );
	if ( isNew ) {
		const double eu = t.uv[c1][0] - t.uv[c0][0], ev = t.uv[c1][1] - t.uv[c0][1];
		const double det = Cross2( eu, ev, du, dv );
		double f = fabs( det ) > 1e-12 ? Cross2( a.u - t.uv[c0][0], a.v - t.uv[c0][1], du, dv ) / det : 0.0;
		double g = fabs( det ) > 1e-12 ? Cross2( a.u - t.uv[c0][0], a.v - t.uv[c0][1], eu, ev ) / det : 0.0;
		f = std::min( std::max( f, 0.0 ), 1.0 );
		g = std::min( std::max( g, 0.0 ), 1.0 );
		const rvec_t onEdge = Lerp( rvec_t( src[e.v[0]].xyz ), rvec_t( src[e.v[1]].xyz ), f );
		const double u = a.u + du * g, v = a.v + dv * g;
		if ( e.kind == EDGE_BORDER ) {
			*index = AddVertex( onEdge, rvec_t(), 0.0, u, v, src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
		} else if ( curved ) {
			const rvec_t normal = Lerp( weldNormal[e.v[0]].Normalized(), weldNormal[e.v[1]].Normalized(), f ).Normalized();
			const double depth = ( RawDepth( a ) * ( 1.0 - g ) + RawDepth( b ) * g ) * Fade( onEdge );
			*index = AddVertex( onEdge, normal, depth, u, v, src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
		} else {
			// on the straight line between two network vertexes: a neighbour that wasn't cut here still fits
			const rvec_t pos = Lerp( ChartPosition( a.u, a.v ), ChartPosition( b.u, b.v ), g );
			const double depth = PointDepth( a ) * ( 1.0 - g ) + PointDepth( b ) * g;
			*index = AddVertex( pos, chartTri->normal, depth, u, v, src[t.v[0]], src[t.v[1]], src[t.v[2]], w );
		}
	}
	return *index;
}

/*
====================
idReliefMesher::Clip

	The part of a network triangle inside a surface triangle, counter clockwise in texture space
====================
*/
int idReliefMesher::Clip( const reliefPoint_t p[3], const reliefTri_t &t, reliefPolyVert_t *poly ) const {
	reliefPolyVert_t work[2][MAX_POLY];
	int count = 3, cur = 0;
	for ( int i = 0; i < 3; i++ ) {
		reliefPolyVert_t &v = work[0][i];
		v.u = p[i].u;
		v.v = p[i].v;
		v.type = PV_POINT;
		v.a = i;
		v.b = 0;
		v.line = i;
	}
	const double sign = t.det > 0.0 ? 1.0 : -1.0;
	for ( int k = 0; k < 3; k++ ) {
		const double *e0 = t.uv[k], *e1 = t.uv[( k + 1 ) % 3];
		const double du = e1[0] - e0[0], dv = e1[1] - e0[1];
		const double length = sqrt( du * du + dv * dv );
		double dist[MAX_POLY];
		bool allIn = true, anyIn = false;
		for ( int i = 0; i < count; i++ ) {
			dist[i] = sign * Cross2( du, dv, work[cur][i].u - e0[0], work[cur][i].v - e0[1] ) / length;
			const bool in = dist[i] >= -CELL_EPSILON;
			allIn &= in;
			anyIn |= in;
		}
		if ( !anyIn ) {
			return 0;
		}
		if ( allIn ) {
			continue;
		}
		int made = 0;
		for ( int i = 0; i < count; i++ ) {
			const int j = ( i + 1 ) % count;
			const reliefPolyVert_t &a = work[cur][i], &b = work[cur][j];
			const bool aIn = dist[i] >= -CELL_EPSILON, bIn = dist[j] >= -CELL_EPSILON;
			if ( aIn ) {
				work[cur ^ 1][made++] = a;
			}
			if ( aIn != bIn ) {
				reliefPolyVert_t x;
				const double f = std::min( std::max( dist[i] / ( dist[i] - dist[j] ), 0.0 ), 1.0 );
				x.u = a.u + ( b.u - a.u ) * f;
				x.v = a.v + ( b.v - a.v ) * f;
				if ( a.line < 3 ) {
					x.type = PV_CROSS;
					x.a = a.line;
					x.b = k;
				} else {
					x.type = PV_CORNER;
					x.a = a.line - 3 == ( k + 2 ) % 3 ? k : ( k + 1 ) % 3;
					x.b = 0;
				}
				x.line = aIn ? 3 + k : a.line;
				work[cur ^ 1][made++] = x;
			}
		}
		count = made;
		cur ^= 1;
		if ( count < 3 ) {
			return 0;
		}
	}
	memcpy( poly, work[cur], count * sizeof( reliefPolyVert_t ) );
	return count;
}

/*
====================
EdgeDistance

	In cells, positive on the triangle's side
====================
*/
static double EdgeDistance( const reliefTri_t &t, int k, double u, double v ) {
	const double *e0 = t.uv[k], *e1 = t.uv[( k + 1 ) % 3];
	const double du = e1[0] - e0[0], dv = e1[1] - e0[1];
	return ( t.det > 0.0 ? 1.0 : -1.0 ) * Cross2( du, dv, u - e0[0], v - e0[1] ) / sqrt( du * du + dv * dv );
}

/*
====================
PolyArea
====================
*/
static double PolyArea( const reliefPolyVert_t *poly, int count ) {
	double area = 0.0;
	for ( int i = 2; i < count; i++ ) {
		area += Cross2( poly[i - 1].u - poly[0].u, poly[i - 1].v - poly[0].v, poly[i].u - poly[0].u, poly[i].v - poly[0].v );
	}
	return area * 0.5;
}

/*
====================
idReliefMesher::Leaf
====================
*/
void idReliefMesher::Leaf( const reliefPoint_t p[3], int firstTri, int numTris ) {
	const double area = 0.5 * Cross2( p[1].u - p[0].u, p[1].v - p[0].v, p[2].u - p[0].u, p[2].v - p[0].v );
	reliefPolyVert_t poly[MAX_POLY];
	const bool flip = chartTri->det < 0.0;
	if ( !comp->curved ) {
		// inside the chart, whichever of its triangles it lies on: no cuts at the triangles' edges
		// Whether a corner is inside is the same for all triangles around it, so neighbours agree on their edge.
		double covered = 0.0;
		bool inside[3] = { false, false, false };
		for ( int i = 0; i < numTris; i++ ) {
			const reliefTri_t &t = tris[arena[firstTri + i]];
			const int count = Clip( p, t, poly );
			if ( count >= 3 ) {
				covered += PolyArea( poly, count );
			}
			for ( int c = 0; c < 3; c++ ) {
				bool in = true;
				for ( int k = 0; k < 3 && in; k++ ) {
					in = EdgeDistance( t, k, p[c].u, p[c].v ) >= -CELL_EPSILON;
				}
				inside[c] |= in;
			}
		}
		if ( covered <= 1e-6 ) {
			return;
		}
		if ( inside[0] && inside[1] && inside[2] && covered >= area - 1e-3 - area * 1e-6 ) {
			Triangle( PointVertex( p[0] ), PointVertex( p[1] ), PointVertex( p[2] ), flip );
			return;
		}
	}
	for ( int i = 0; i < numTris; i++ ) {
		const reliefTri_t &t = tris[arena[firstTri + i]];
		const int count = Clip( p, t, poly );
		if ( count < 3 || PolyArea( poly, count ) <= 1e-6 ) {
			continue;
		}
		uint32_t index[MAX_POLY];
		int made = 0;
		for ( int k = 0; k < count; k++ ) {
			const uint32_t v = PolyVertex( p, t, poly[k] );
			if ( !made || ( v != index[made - 1] && v != index[0] ) ) {
				index[made++] = v;
			}
		}
		for ( int k = 2; k < made; k++ ) {
			Triangle( index[0], index[k - 1], index[k], flip );
		}
	}
}

/*
====================
idReliefMesher::Split

	Everything here may only depend on the vertex, its level and the surface, not on which of the two triangles that
	share it asks, and must hold for the levels above whenever it holds below (see levelReach); then no gap can open.
====================
*/
bool idReliefMesher::Split( const reliefPoint_t &mid, int level, int firstSeg, int numSegs ) const {
	if ( level >= (int)levelReach.size() ) {
		return false;
	}
	const double error = field.errors[(size_t)( mid.v & mask ) * n + ( mid.u & mask )] * comp->scale;
	if ( comp->curved ) {
		// each triangle of a curved surface walks the network by itself, so only texture space may decide here
		if ( error > curvedError ) {
			return true;
		}
		const double perCell = sqrt( comp->area / comp->cells );
		if ( comp->scale * 65535.0 <= curvedError || levelLength[level] * perCell <= curvedLength ) {
			return false;
		}
		const rvec_t cell( mid.u, mid.v, 0.0 );
		for ( int i = 0; i < numSegs; i++ ) {
			if ( ( SegmentDistance( cell, comp->cellBorders[arena[firstSeg + i]] ) - levelReach[level] ) * perCell < parms.fade ) {
				return true;
			}
		}
		return false;
	}
	const rvec_t p = ChartPosition( mid.u, mid.v );
	const double reach = levelReach[level] * comp->stretch;
	const double allowed = AllowedError( ( p - camera ).Length() - reach );
	if ( error > allowed ) {
		return true;
	}
	// next to the border the relief fades out over parms.fade: that slope needs vertexes too
	if ( comp->scale * 65535.0 <= allowed || levelLength[level] * comp->stretch <= std::max( parms.fade * 0.75, 4.0 * allowed ) ) {
		return false;
	}
	for ( int i = 0; i < numSegs; i++ ) {
		if ( SegmentDistance( p, comp->borders[arena[firstSeg + i]] ) - reach < parms.fade ) {
			return true;
		}
	}
	return false;
}

/*
====================
Overlap
====================
*/
static bool Overlap( const double a[3][2], double signA, const double b[3][2], double signB ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		const double ( *e )[2] = pass ? b : a;
		const double ( *q )[2] = pass ? a : b;
		const double sign = pass ? signB : signA;
		for ( int k = 0; k < 3; k++ ) {
			const double du = e[( k + 1 ) % 3][0] - e[k][0], dv = e[( k + 1 ) % 3][1] - e[k][1];
			bool outside = true;
			for ( int c = 0; c < 3 && outside; c++ ) {
				outside = sign * Cross2( du, dv, q[c][0] - e[k][0], q[c][1] - e[k][1] ) <= 0.0;
			}
			if ( outside ) {
				return false;
			}
		}
	}
	return true;
}

/*
====================
idReliefMesher::Recurse_r

	The network triangle with the hypotenuse a b and the right angle at c, counter clockwise
====================
*/
void idReliefMesher::Recurse_r( const reliefPoint_t &a, const reliefPoint_t &b, const reliefPoint_t &c, int level,
		int firstTri, int numTris, int firstSeg, int numSegs ) {
	if ( tooBig ) {
		return;
	}
	const size_t mark = arena.size();
	// the surface triangles and borders that matter below here
	const double box[3][2] = { { (double)a.u, (double)a.v }, { (double)b.u, (double)b.v }, { (double)c.u, (double)c.v } };
	const int newFirstTri = (int)arena.size();
	for ( int i = 0; i < numTris; i++ ) {
		const int t = arena[firstTri + i];
		if ( Overlap( box, 1.0, tris[t].uv, tris[t].det > 0.0 ? 1.0 : -1.0 ) ) {
			arena.push_back( t );
		}
	}
	const int newNumTris = (int)arena.size() - newFirstTri;
	if ( !newNumTris ) {
		arena.resize( mark );
		return;
	}
	const reliefPoint_t mid = { ( a.u + b.u ) / 2, ( a.v + b.v ) / 2 };
	const bool canSplit = level < (int)levelReach.size();
	if ( canSplit && numSegs > 4 ) {
		// every vertex below is within levelReach of mid, and looks no further than fade + its own reach
		const bool curved = comp->curved;
		const double perCell = curved ? sqrt( comp->area / comp->cells ) : comp->stretch;
		const double range = parms.fade / ( curved ? perCell : 1.0 ) + 2.0 * ( levelReach[level] + 1.0 ) * ( curved ? 1.0 : perCell );
		const rvec_t p = curved ? rvec_t( mid.u, mid.v, 0.0 ) : ChartPosition( mid.u, mid.v );
		const std::vector<reliefSegment_t> &borders = curved ? comp->cellBorders : comp->borders;
		const int newFirstSeg = (int)arena.size();
		for ( int i = 0; i < numSegs; i++ ) {
			const int s = arena[firstSeg + i];
			if ( SegmentDistance( p, borders[s] ) <= range ) {
				arena.push_back( s );
			}
		}
		firstSeg = newFirstSeg;
		numSegs = (int)arena.size() - newFirstSeg;
	}
	if ( canSplit && Split( mid, level, firstSeg, numSegs ) ) {
		Recurse_r( c, a, mid, level + 1, newFirstTri, newNumTris, firstSeg, numSegs );
		Recurse_r( b, c, mid, level + 1, newFirstTri, newNumTris, firstSeg, numSegs );
	} else {
		const reliefPoint_t p[3] = { a, b, c };
		Leaf( p, newFirstTri, newNumTris );
	}
	arena.resize( mark );
}

/*
====================
idReliefMesher::MeshChart
====================
*/
void idReliefMesher::MeshChart( const std::vector<int> &chart ) {
	// the largest triangle has the most precise mapping
	chartTri = &tris[chart[0]];
	double lo[2] = { DBL_MAX, DBL_MAX }, hi[2] = { -DBL_MAX, -DBL_MAX };
	arena.clear();
	for ( size_t i = 0; i < chart.size(); i++ ) {
		const reliefTri_t &t = tris[chart[i]];
		if ( t.area > chartTri->area ) {
			chartTri = &t;
		}
		for ( int c = 0; c < 3; c++ ) {
			for ( int k = 0; k < 2; k++ ) {
				lo[k] = std::min( lo[k], t.uv[c][k] );
				hi[k] = std::max( hi[k], t.uv[c][k] );
			}
		}
		arena.push_back( chart[i] );
	}
	chartId = chart[0];
	const int numTris = (int)chart.size();
	for ( size_t i = 0; i < comp->borders.size(); i++ ) {
		arena.push_back( (int)i );
	}
	const int numSegs = (int)comp->borders.size();
	for ( int y = (int)floor( lo[1] / n ); y <= (int)floor( hi[1] / n ) && !tooBig; y++ ) {
		for ( int x = (int)floor( lo[0] / n ); x <= (int)floor( hi[0] / n ) && !tooBig; x++ ) {
			const reliefPoint_t p00 = { x * n, y * n }, p10 = { x * n + n, y * n }, p01 = { x * n, y * n + n }, p11 = { x * n + n, y * n + n };
			Recurse_r( p11, p00, p10, 0, 0, numTris, numTris, numSegs );
			Recurse_r( p00, p11, p01, 0, 0, numTris, numTris, numSegs );
		}
	}
}

/*
====================
idReliefMesher::Build
====================
*/
reliefResult_t idReliefMesher::Build() {
	n = field.size;
	mask = n - 1;
	camera = rvec_t( parms.camera );
	tooBig = false;
	out.verts.clear();
	out.indexes.clear();
	out.depth = 0.0f;
	numSrcIndexes -= numSrcIndexes % 3;
	if ( numSrcIndexes < 3 ) {
		return RELIEF_FLAT;
	}
	for ( int i = 0; i < numSrcIndexes; i++ ) {
		if ( srcIndexes[i] < 0 || srcIndexes[i] >= numSrc ) {
			return RELIEF_FLAT;
		}
	}

	// levels from the finest up: edge vertexes of step 1, center vertexes of step 1, edge vertexes of step 2...
	double reach = 0.0;
	for ( int s = 1; s < n; s *= 2 ) {
		if ( s > 1 ) {
			reach += s * 0.70710678118654752;	// to a center vertex of step s / 2
		}
		levelReach.push_back( reach );
		levelLength.push_back( 2.0 * s );
		reach += s;								// to an edge vertex of step s
		levelReach.push_back( reach );
		levelLength.push_back( 2.0 * s * 1.41421356237309505 );
	}
	std::reverse( levelReach.begin(), levelReach.end() );
	std::reverse( levelLength.begin(), levelLength.end() );

	Weld();
	Connect();
	Measure();
	bool any = false;
	for ( size_t i = 0; i < comps.size(); i++ ) {
		any |= !comps[i].flat;
	}
	if ( !any ) {
		return RELIEF_FLAT;
	}
	std::vector<int> chart;
	for ( size_t i = 0; i < comps.size() && !tooBig; i++ ) {
		comp = &comps[i];
		if ( comp->flat ) {
			EmitFlat( *comp );
			continue;
		}
		if ( comp->curved ) {
			const rvec_t nearest( std::min( std::max( camera.x, comp->mins.x ), comp->maxs.x ), std::min( std::max( camera.y, comp->mins.y ), comp->maxs.y ),
				std::min( std::max( camera.z, comp->mins.z ), comp->maxs.z ) );
			curvedError = AllowedError( ( nearest - camera ).Length() );
			curvedLength = std::max( parms.fade * 0.75, 4.0 * curvedError );
			chart.resize( 1 );
			for ( size_t t = 0; t < comp->tris.size() && !tooBig; t++ ) {
				chart[0] = comp->tris[t];
				MeshChart( chart );
			}
		} else {
			// without smooth edges a component is one chart
			MeshChart( comp->tris );
		}
	}
	if ( tooBig ) {
		return RELIEF_TOO_BIG;
	}
	if ( out.indexes.empty() ) {
		return RELIEF_FLAT;
	}
	for ( int k = 0; k < 3; k++ ) {
		out.mins[k] = FLT_MAX;
		out.maxs[k] = -FLT_MAX;
	}
	for ( size_t i = 0; i < out.verts.size(); i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			out.mins[k] = std::min( out.mins[k], out.verts[i].xyz[k] );
			out.maxs[k] = std::max( out.maxs[k], out.verts[i].xyz[k] );
		}
	}
	return RELIEF_OK;
}

/*
====================
Relief_BuildMesh
====================
*/
reliefResult_t Relief_BuildMesh( const reliefField_t &field, const reliefVert_t *verts, int numVerts, const int *indexes, int numIndexes,
		const reliefParms_t &parms, reliefMesh_t &out ) {
	idReliefMesher mesher( field, verts, numVerts, indexes, numIndexes, parms, out );
	return mesher.Build();
}
