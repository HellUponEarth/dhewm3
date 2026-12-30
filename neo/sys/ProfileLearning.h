// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __PROFILELEARNING_H__
#define __PROFILELEARNING_H__

/*
====================
ProfileLearning_Save

	Writes what a learning build (PGO=LEARN, docs/ProfileGuidedOptimization.md) has counted so far to
	<program>-level!<number>.pgc beside the program, and counts on from zero. Called at the end of every level:
	quitting writes the rest by itself, but a crash would lose the whole session. The exe and each game DLL count for
	themselves, so each has to call it. Does nothing in any other build.
====================
*/
#ifdef D3_PGO_LEARN

#include <pgobootrun.h>

ID_INLINE void ProfileLearning_Save( void ) {
	PogoAutoSweepA( "level" );
}

#else

ID_INLINE void ProfileLearning_Save( void ) {
}

#endif

#endif /* !__PROFILELEARNING_H__ */
