// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __GRAPHICSPRESETS_H__
#define __GRAPHICSPRESETS_H__

/*
===============================================================================

	Graphics settings that fit a card, for 60 frames a second at 1920x1080.

	There is one preset for each class of speed, named after a card in it.  A preset only sets what costs time on the
	graphics card, never what is a matter of taste, such as brightness, fog density or motion blur.  Dynamic resolution
	stays on in all of them and covers what a preset gets wrong.  docs/GraphicsPresets.md says where the numbers come from.

===============================================================================
*/

enum graphicsQuality_t {
	GRAPHICS_GI,
	GRAPHICS_FOG,
	GRAPHICS_REFLECTIONS,
	GRAPHICS_GAS,
	GRAPHICS_SHADOWRAYS
};

struct graphicsPreset_t {
	const char *	name;
	const char *	cards;					// the others it is meant for
	int				gi;						// these five are levels, 1 = low to 4 = ultra
	int				fog;
	int				reflections;
	int				gas;
	int				shadowRays;
	bool			rayTracedReflections;
	int				fsr;					// r_vkFSR
	bool			variableRate;			// r_vkVRCS
};

const int NUM_GRAPHICS_PRESETS = 6;

extern const graphicsPreset_t graphicsPresets[NUM_GRAPHICS_PRESETS];		// slowest card first

// The preset for a card, by the name its driver gives, or by its memory if the name isn't known.
// memoryMB: 0 = not known. Returns -1 if neither says anything.
int			GraphicsPreset_ForCard( const char *cardName, int memoryMB );

// The same for the card the renderer runs on.
int			GraphicsPreset_ForThisCard( void );

// Appends the cvars of a quality level, 1 = low to 4 = ultra. The launcher's sliders use it too.
void		GraphicsPreset_QualityCvars( graphicsQuality_t quality, int level, idStrList &names, idStrList &values );

// Sets the cvars. picked: by the player, so the launcher's saved rows change too, if it sets the graphics at every start.
void		GraphicsPreset_Apply( int preset, bool picked );

void		GraphicsPreset_f( const idCmdArgs &args );

#endif /* !__GRAPHICSPRESETS_H__ */
