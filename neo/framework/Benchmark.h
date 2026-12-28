/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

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
