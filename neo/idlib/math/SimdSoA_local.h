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

// Code Modification - SIMD SoA Math: Whole file is new. Declarations shared by the SimdSoA*.cpp files only.

#ifndef __MATH_SIMDSOA_LOCAL_H__
#define __MATH_SIMDSOA_LOCAL_H__

// true when the file was compiled with the instruction set (false on other architectures / compilers)
bool	SoA_HaveSSE41Kernels( void );
bool	SoA_HaveAVX2Kernels( void );

#define SOA_DECLARE_LEVEL( suffix ) \
	int		CullBoxes_##suffix( const float *planes, int numPlanes, const idBoundsSoA &b, unsigned char *visible, int begin, int end ); \
	int		CullSpheres_##suffix( const float *planes, int numPlanes, const idSpheresSoA &s, unsigned char *visible, int begin, int end ); \
	int		OBBOverlapsBoxes_##suffix( const float *obb, const idBoundsSoA &b, unsigned char *overlap, int begin, int end ); \
	void	TransformPoints_##suffix( const float *m, const float *x, const float *y, const float *z, float *ox, float *oy, float *oz, int begin, int end ); \
	void	Lerp_##suffix( const float *a, const float *b, float t, float *out, int begin, int end );

SOA_DECLARE_LEVEL( SSE41 )
SOA_DECLARE_LEVEL( AVX2 )

// End of Code Modification - SIMD SoA Math

#endif /* !__MATH_SIMDSOA_LOCAL_H__ */
