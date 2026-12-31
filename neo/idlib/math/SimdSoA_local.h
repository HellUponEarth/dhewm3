/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Declarations shared by the SimdSoA*.cpp files only.

#ifndef __MATH_SIMDSOA_LOCAL_H__
#define __MATH_SIMDSOA_LOCAL_H__

// true when the file was compiled with the instruction set (false on other architectures / compilers)
bool	SoA_HaveSSE41Kernels( void );
bool	SoA_HaveAVX2Kernels( void );

#define SOA_DECLARE_LEVEL( suffix ) \
	int		CullBoxes_##suffix( const float *planes, int numPlanes, const boundsSoA_t &b, unsigned char *visible, int begin, int end ); \
	int		CullSpheres_##suffix( const float *planes, int numPlanes, const spheresSoA_t &s, unsigned char *visible, int begin, int end ); \
	int		OBBOverlapsBoxes_##suffix( const float *obb, const boundsSoA_t &b, unsigned char *overlap, int begin, int end ); \
	void	TransformPoints_##suffix( const float *m, const float *x, const float *y, const float *z, float *ox, float *oy, float *oz, int begin, int end ); \
	void	Lerp_##suffix( const float *a, const float *b, float t, float *out, int begin, int end ); \
	void	CullBoxGroups_##suffix( const boxGroupQuery_t &q, const boxGroupSoA_t *groups, int numGroups, unsigned char *passed ); \
	void	LineSides_##suffix( const float *pl, int numPl, const linesSoA_t &lines, unsigned int *sides ); \
	unsigned int	SplitPairs_##suffix( unsigned int sides, const unsigned int *pairMasks, int num );

SOA_DECLARE_LEVEL( SSE41 )
SOA_DECLARE_LEVEL( AVX2 )


#endif /* !__MATH_SIMDSOA_LOCAL_H__ */
