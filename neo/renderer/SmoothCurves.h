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

#ifndef __SMOOTHCURVES_H__
#define __SMOOTHCURVES_H__

/*
	Code Modification - Smooth Curves: round pipes and railings

	The level compiler turned the curves of the maps into very few flat facets: most pipes have eight sides. Their
	vertexes still have the normals of the true curve, so the missing points in between can be worked out when a level
	loads. Every edge is split by a rule that only looks at the two ends of that edge, so triangles that share an edge
	still fit together. Drawing only: collision keeps the original facets.

	r_smoothCurves 0 = the level's own facets (takes effect when a level loads).
*/

class idMaterial;
struct srfTriangles_s;

// replaces the triangles by finer ones if they are part of a curve
void	R_SmoothCurves( const idMaterial *material, srfTriangles_s *tri );
// End of Code Modification - Smooth Curves

#endif /* !__SMOOTHCURVES_H__ */
