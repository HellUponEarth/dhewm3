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


// Code Modification - Benchmark: this whole file is new.
#ifndef __BENCHMARK_H__
#define __BENCHMARK_H__

/*
===============================================================================

	Measures how long each drawing step takes in the heavy places of a level.
	See docs/Benchmark.md

	benchmark <map> [monsters]	runs the views of a level
	benchmarkAdd [name]			adds the current view to the level's list
	benchmarkStop				ends a run early

===============================================================================
*/

void		Benchmark_Init( void );		// adds the console commands
void		Benchmark_Frame( void );	// call once per frame, outside of the game frame
bool		Benchmark_Active( void );

#endif /* !__BENCHMARK_H__ */
// End of Code Modification - Benchmark
