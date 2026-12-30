/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"

#include "Game_local.h"
#include "Gore.h"
#include "GoreLevel.h"

static const int			NUM_GORE_LEVELS = 5;

// 16X has to stay all ones ( and the full counts ): it is the gore as it was before there were levels
static const goreLevel_t	goreLevels[NUM_GORE_LEVELS] = {
	//	tough	through	boost	bullet	exit	hole	parts	speed	rip		stretch	dangle	guts	strands	organs	at once	dent
	{	2.5f,	1.7f,	0.0f,	0.6f,	0.65f,	0.6f,	0.35f,	0.5f,	0.4f,	0.6f,	0.25f,	0.0f,	1,		0.25f,	1,		0.5f	},	// Standard
	{	2.0f,	1.4f,	0.25f,	0.7f,	0.75f,	0.7f,	0.5f,	0.6f,	0.55f,	0.7f,	0.4f,	0.25f,	2,		0.45f,	1,		0.62f	},	// 2X
	{	1.6f,	1.2f,	0.5f,	0.8f,	0.85f,	0.8f,	0.65f,	0.7f,	0.7f,	0.8f,	0.6f,	0.5f,	2,		0.65f,	2,		0.75f	},	// 4X
	{	1.25f,	1.1f,	0.75f,	0.9f,	0.9f,	0.9f,	0.8f,	0.85f,	0.85f,	0.9f,	0.8f,	0.75f,	3,		0.8f,	2,		0.87f	},	// 8X
	{	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	1.0f,	99,		1.0f,	99,		1.0f	}	// 16X
};

/*
====================
GoreLevel
====================
*/
const goreLevel_t &GoreLevel( void ) {
	return goreLevels[idMath::ClampInt( 1, NUM_GORE_LEVELS, goreManager.Level() ) - 1];
}
