// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __LEVELMOOD_H__
#define __LEVELMOOD_H__

/*
================================================================================================

	The colour mood of a level: a tint for its shadows, its middle tones and its highlights, and how
	strong its colours are. Mars City is cold, the recycling plant sickly, hell red.

	The moods the engine knows are in LevelMood.cpp. A file levelmoods.txt in the game or mod folder
	changes them or adds levels, in the same words (the command writeLevelMoods writes one to start from):

		"delta" {
			"shadows"		"0.88 0.99 1.16"
			"mids"			"0.95 1.00 1.06"
			"highlights"	"1.00 1.00 1.00"
			"saturation"	"0.9"
		}

	A name stands for every level that starts with it, the longest name that fits wins. The tints are red,
	green and blue around 1; only their hue counts, the engine brings each to the brightness of white, so a
	mood never makes a level brighter or darker. The grade itself is ApplyColourMood in the tone map
	(Vulkan/shaders/post_mood.glsl).

================================================================================================
*/

typedef struct {
	idVec3		shadows;
	idVec3		mids;
	idVec3		highlights;
	float		saturation;
} levelMood_t;

// the mood of a level (the name of its map, with or without folder), amount 0 = none, 1 = as written
levelMood_t		R_LevelMood( const char *mapName, float amount );

// the commands reloadLevelMoods, writeLevelMoods and levelMood
void			R_LevelMood_Init( void );

#endif /* !__LEVELMOOD_H__ */
