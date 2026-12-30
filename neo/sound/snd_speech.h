/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SND_SPEECH_H__
#define __SND_SPEECH_H__

#include <vector>

/*
===============================================================================

	What the mouth does during a recorded voice, worked out from the sound alone, so it fits every language and
	every voice, also those of mods.

	A voice is analysed once, on a thread of its own, when it is played for the first time. That takes a few
	hundredths of a second, during which the mouth stays shut. The game asks for the result with
	idSoundEmitter::SpeechShape and moves the faces (game_shared/FaceAnim.cpp).

===============================================================================
*/

const int SPEECH_FRAMES_PER_SECOND = 100;

typedef struct {
	byte					jaw;		// 0 shut to 255 wide open
	signed char				lips;		// -127 rounded as in "oo" to 127 drawn wide as in "ee"
	byte					closed;		// 255 = the lips touch, as in m, b and p
	byte					teeth;		// 255 = the teeth meet and show, as in s
	byte					talking;	// 0 in pauses
	byte					stress;		// this word is louder than those around it
} speechFrame_t;

// The analysis itself, without the engine around it: samples of one channel at any scale
void	Speech_Analyse( const float *samples, int numSamples, int rate, std::vector<speechFrame_t> &frames );

class idSoundSample;

// Main thread only. False while the voice is still being analysed, or if the time (in samples at 44.1 kHz) is outside it
bool	Speech_ShapeAt( const idSoundSample *sample, int time44kHz, speechShape_t &shape );
void	Speech_Shutdown( void );

#endif /* !__SND_SPEECH_H__ */
