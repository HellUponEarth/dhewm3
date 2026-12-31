/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// windows.h comes in further down, and its min and max macros break std::min and std::max
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <math.h>
#include <string.h>

#if D3_IS_BIG_ENDIAN
  #define STB_VORBIS_BIG_ENDIAN
#endif
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.h"

#include "sys/platform.h"
#include "renderer/Vulkan/vk_workerthread.h"
#include "sound/snd_local.h"

#include "sound/snd_speech.h"

/*
===============================================================================

	From sound to mouth

	The voice goes through 16 band filters. How loud each band is, compared with the average of this voice, tells
	the vowels and hissing sounds apart, whoever speaks and however the microphone or the radio colours it. The
	shape of the mouth is a weighted sum of these bands now, 50 ms ago and 50 ms from now.

	The weights are a least squares fit: 102 spoken lines, 9 minutes, went through a speech recogniser
	(PocketSphinx), and each sound it heard was given the mouth shape that people make for it. On lines left out
	of the fit the result agrees with the recogniser by 0.69 (jaw), 0.52 (lips), 0.29 (closed) and 0.81 (teeth),
	where 1 is perfect. A small neural network was at most 0.04 better. Closed lips are the hardest to hear: n and
	d sound almost like m and b, so the lips come close to each other there as well.

===============================================================================
*/

static const int	SPEECH_BANDS		= 16;
static const int	SPEECH_INPUTS		= SPEECH_BANDS + 1;		// the last one is the loudness of all of them
static const int	SPEECH_OUTPUTS		= 4;					// jaw, lips, closed, teeth
static const int	SPEECH_TIMES		= 3;
static const int	SPEECH_TIME_STEP	= 5;					// frames between them
static const int	SPEECH_VOICE_BANDS	= 12;					// up to here for the loudness, above is mostly noise

static const float	speechBandHz[SPEECH_BANDS] = {
	150, 250, 360, 480, 620, 790, 1000, 1260, 1580, 1980, 2480, 3100, 3900, 4900, 6100, 7600
};

static const float	speechBias[SPEECH_OUTPUTS] = { 0.299f, -0.182f, 0.045f, 0.236f };

static const float	speechWeights[SPEECH_OUTPUTS][SPEECH_TIMES][SPEECH_INPUTS] = {
	{	// jaw
		{ 0.005f, -0.024f, 0.016f, 0.013f, -0.006f, -0.026f, 0.002f, -0.016f, -0.004f,
		  -0.014f, 0.017f, -0.013f, -0.007f, 0.009f, -0.000f, 0.014f, 0.033f },
		{ 0.036f, -0.028f, -0.061f, -0.037f, 0.178f, 0.105f, -0.066f, 0.005f, 0.057f,
		  -0.046f, 0.032f, 0.066f, -0.046f, -0.034f, -0.001f, -0.020f, -0.083f },
		{ 0.014f, 0.009f, -0.023f, -0.059f, 0.055f, 0.071f, -0.039f, -0.016f, 0.016f,
		  -0.014f, 0.014f, -0.005f, -0.005f, -0.009f, 0.011f, -0.001f, 0.010f },
	},
	{	// lips
		{ 0.014f, -0.014f, 0.002f, -0.023f, 0.050f, 0.043f, -0.076f, 0.067f, 0.014f,
		  -0.071f, 0.029f, -0.020f, -0.002f, 0.081f, -0.027f, -0.017f, -0.057f },
		{ 0.041f, 0.052f, -0.012f, -0.110f, 0.185f, 0.016f, -0.231f, -0.087f, -0.011f,
		  0.070f, 0.194f, -0.044f, 0.067f, 0.035f, -0.025f, -0.020f, -0.097f },
		{ 0.032f, 0.020f, 0.001f, -0.075f, 0.107f, 0.019f, -0.120f, -0.021f, 0.006f,
		  0.033f, 0.067f, -0.070f, 0.021f, 0.081f, 0.007f, -0.041f, -0.069f },
	},
	{	// closed
		{ -0.013f, 0.046f, -0.030f, -0.035f, 0.051f, -0.011f, 0.002f, 0.044f, -0.006f,
		  -0.006f, -0.037f, 0.035f, -0.032f, 0.030f, -0.018f, 0.005f, -0.016f },
		{ -0.006f, 0.075f, -0.017f, -0.056f, -0.035f, -0.082f, 0.077f, 0.047f, -0.077f,
		  0.051f, 0.017f, -0.032f, -0.062f, 0.029f, 0.009f, -0.009f, 0.026f },
		{ 0.019f, 0.007f, -0.012f, -0.011f, -0.004f, -0.020f, 0.095f, 0.015f, -0.043f,
		  0.017f, 0.024f, 0.005f, -0.018f, -0.031f, 0.013f, 0.008f, -0.049f },
	},
	{	// teeth
		{ 0.003f, -0.001f, 0.022f, -0.004f, 0.018f, 0.014f, -0.030f, 0.019f, 0.042f,
		  -0.049f, 0.026f, -0.030f, 0.013f, 0.022f, 0.007f, -0.003f, -0.050f },
		{ -0.011f, -0.019f, 0.006f, -0.022f, -0.021f, -0.020f, -0.057f, -0.035f, 0.015f,
		  -0.074f, -0.045f, -0.041f, 0.117f, 0.074f, 0.025f, 0.037f, 0.107f },
		{ -0.022f, -0.007f, -0.012f, 0.006f, 0.005f, -0.018f, -0.032f, 0.012f, 0.016f,
		  -0.059f, -0.008f, 0.002f, 0.034f, 0.021f, 0.009f, 0.007f, 0.037f },
	},
};

/*
====================
ToByte
====================
*/
static byte ToByte( float f ) {
	return (byte)( std::min( std::max( f, 0.0f ), 1.0f ) * 255.0f + 0.5f );
}

/*
====================
Smooth

Averages every value with its neighbours up to "radius" frames away, nearer ones count more
====================
*/
static void Smooth( std::vector<float> &values, int radius ) {
	const std::vector<float> in = values;
	const int num = (int)in.size();

	for ( int i = 0; i < num; i++ ) {
		float sum = 0.0f;
		float weights = 0.0f;
		for ( int j = -radius; j <= radius; j++ ) {
			const float weight = (float)( radius + 1 - abs( j ) );
			sum += weight * in[ std::min( std::max( i + j, 0 ), num - 1 ) ];
			weights += weight;
		}
		values[i] = sum / weights;
	}
}

/*
====================
BandLevels

Loudness of one band in dB for every frame
====================
*/
static void BandLevels( const float *samples, int rate, float hz, int numFrames, std::vector<float> &levels ) {
	const float omega = 2.0f * 3.14159265f * hz / rate;
	const float alpha = sinf( omega ) / 8.0f;		// a band is a quarter of its frequency wide
	const float scale = 1.0f / ( 1.0f + alpha );
	const float gain = alpha * scale;
	const float a1 = -2.0f * cosf( omega ) * scale;
	const float a2 = ( 1.0f - alpha ) * scale;
	float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
	int sample = 0;

	levels.resize( numFrames );
	for ( int i = 0; i < numFrames; i++ ) {
		const int end = (int)( (long long)( i + 1 ) * rate / SPEECH_FRAMES_PER_SECOND );
		const int num = end - sample;
		float energy = 0.0f;
		for ( ; sample < end; sample++ ) {
			const float x = samples[sample];
			// the tiny constant keeps silence out of the slow range of the FPU
			const float y = gain * ( x - x2 ) - a1 * y1 - a2 * y2 + 1e-12f;
			x2 = x1;
			x1 = x;
			y2 = y1;
			y1 = y;
			energy += y * y;
		}
		levels[i] = energy / num;
	}
	Smooth( levels, 1 );
	for ( int i = 0; i < numFrames; i++ ) {
		levels[i] = 10.0f * log10f( levels[i] + 1e-9f );
	}
}

/*
====================
Speech_Analyse
====================
*/
void Speech_Analyse( const float *samples, int numSamples, int rate, std::vector<speechFrame_t> &frames ) {
	const int numFrames = (int)( (long long)numSamples * SPEECH_FRAMES_PER_SECOND / rate );

	frames.clear();
	if ( numFrames < 1 ) {
		return;
	}

	std::vector<float> bands[SPEECH_BANDS];
	std::vector<float> level( numFrames, 0.0f );
	for ( int b = 0; b < SPEECH_BANDS; b++ ) {
		if ( speechBandHz[b] > rate * 0.42f ) {
			continue;		// the recording has nothing up there
		}
		BandLevels( samples, rate, speechBandHz[b], numFrames, bands[b] );
		for ( int i = 0; i < numFrames && b < SPEECH_VOICE_BANDS; i++ ) {
			level[i] += powf( 10.0f, bands[b][i] * 0.1f );
		}
	}
	for ( int i = 0; i < numFrames; i++ ) {
		level[i] = 10.0f * log10f( level[i] + 1e-9f );
	}

	// loud is what this voice reaches in its loudest moments, one bang must not decide it
	std::vector<float> sorted = level;
	std::sort( sorted.begin(), sorted.end() );
	const float loud = sorted[ ( numFrames - 1 ) * 95 / 100 ];
	if ( loud < -75.0f ) {
		frames.resize( numFrames );
		memset( &frames[0], 0, numFrames * sizeof( frames[0] ) );
		return;				// silence
	}

	// compare every band with its average while the voice is there
	std::vector<float> inputs( numFrames * SPEECH_INPUTS, 0.0f );
	for ( int b = 0; b < SPEECH_BANDS; b++ ) {
		if ( bands[b].empty() ) {
			continue;
		}
		float sum = 0.0f;
		int num = 0;
		for ( int i = 0; i < numFrames; i++ ) {
			if ( level[i] > loud - 25.0f ) {
				sum += bands[b][i];
				num++;
			}
		}
		for ( int i = 0; i < numFrames; i++ ) {
			inputs[ i * SPEECH_INPUTS + b ] = std::max( ( bands[b][i] - sum / num ) * 0.1f, -4.0f );
		}
	}
	for ( int i = 0; i < numFrames; i++ ) {
		inputs[ i * SPEECH_INPUTS + SPEECH_BANDS ] = std::max( ( level[i] - loud ) * 0.1f, -5.0f );
	}

	std::vector<float> shape[SPEECH_OUTPUTS];
	for ( int o = 0; o < SPEECH_OUTPUTS; o++ ) {
		shape[o].resize( numFrames );
		for ( int i = 0; i < numFrames; i++ ) {
			float sum = speechBias[o];
			for ( int t = 0; t < SPEECH_TIMES; t++ ) {
				const int at = std::min( std::max( i + ( t - 1 ) * SPEECH_TIME_STEP, 0 ), numFrames - 1 );
				for ( int b = 0; b < SPEECH_INPUTS; b++ ) {
					sum += speechWeights[o][t][b] * inputs[ at * SPEECH_INPUTS + b ];
				}
			}
			shape[o][i] = sum;
		}
		Smooth( shape[o], 2 );
	}

	// a word stands out if it is louder than the sentence around it
	std::vector<float> word = level;
	std::vector<float> sentence = level;
	for ( int i = 0; i < numFrames; i++ ) {
		word[i] = sentence[i] = std::max( level[i] - loud, -30.0f );
	}
	Smooth( word, 12 );
	Smooth( sentence, 90 );

	std::vector<float> talking( numFrames );
	for ( int i = 0; i < numFrames; i++ ) {
		talking[i] = std::min( std::max( ( level[i] - loud + 30.0f ) / 14.0f, 0.0f ), 1.0f );
	}
	Smooth( talking, 3 );

	// a least squares fit is always too timid, so spread its results over the whole range again
	frames.resize( numFrames );
	for ( int i = 0; i < numFrames; i++ ) {
		speechFrame_t &frame = frames[i];
		const float effort = std::min( std::max( ( level[i] - loud + 14.0f ) / 14.0f, 0.0f ), 1.0f );
		const float lips = std::min( std::max( ( shape[1][i] + 0.03f ) * 2.2f, -1.0f ), 1.0f ) * talking[i];

		frame.jaw = ToByte( ( ( shape[0][i] - 0.3f ) * 1.6f + 0.36f ) * talking[i] * ( 0.6f + 0.4f * effort ) );
		frame.lips = (signed char)( lips * 127.0f );
		frame.closed = ToByte( ( shape[2][i] - 0.12f ) * 11.0f * talking[i] );
		frame.teeth = ToByte( ( shape[3][i] - 0.1f ) * 1.3f * talking[i] );
		frame.talking = ToByte( talking[i] );
		frame.stress = ToByte( ( word[i] - sentence[i] - 2.0f ) / 12.0f );
	}
}

/*
===============================================================================

	The voices played so far

	They are kept by name until the sound system shuts down, a minute of voice needs 36 KB. Samples come and go
	with the levels, so nothing here points at one.

===============================================================================
*/

struct speechVoice_t {
	idStr						name;
	ID_TIME_T					timestamp;	// of the file, so that reloadSounds works
	bool						ready;
	std::vector<speechFrame_t>	frames;
};

struct speechJob_t {
	speechVoice_t *				voice;		// only the main thread looks inside
	bool						ogg;
	int							rate;
	int							channels;
	std::vector<byte>			data;		// the file as it is in memory
	std::vector<speechFrame_t>	frames;
};

static idList<speechVoice_t *>	speechVoices;
static idHashIndex				speechHash;

/*
====================
Speech_Work

Runs on the thread
====================
*/
static void Speech_Work( speechJob_t &job ) {
	std::vector<float> samples;

	if ( job.ogg ) {
		stb_vorbis *ov = stb_vorbis_open_memory( &job.data[0], (int)job.data.size(), NULL, NULL );
		if ( !ov ) {
			return;
		}
		const stb_vorbis_info info = stb_vorbis_get_info( ov );
		job.rate = info.sample_rate;
		samples.resize( stb_vorbis_stream_length_in_samples( ov ) );
		int read = 0;
		while ( read < (int)samples.size() ) {
			float *mono = &samples[read];
			const int num = stb_vorbis_get_samples_float( ov, 1, &mono, (int)samples.size() - read );	// mixes stereo
			if ( num <= 0 ) {
				break;
			}
			read += num;
		}
		samples.resize( read );
		stb_vorbis_close( ov );
	} else {
		const short *in = (const short *)&job.data[0];
		samples.resize( job.data.size() / ( sizeof( short ) * job.channels ) );
		for ( size_t i = 0; i < samples.size(); i++ ) {
			samples[i] = in[ i * job.channels ] * ( 1.0f / 32768.0f );
		}
	}
	if ( !samples.empty() && job.rate > 0 ) {
		Speech_Analyse( &samples[0], (int)samples.size(), job.rate, job.frames );
	}
}

static idVkWorkerThread<speechJob_t> speechThread( Speech_Work );

/*
====================
Speech_ShapeAt
====================
*/
bool Speech_ShapeAt( const idSoundSample *sample, int time44kHz, speechShape_t &shape ) {
	while ( speechJob_t *job = speechThread.Finished() ) {
		job->voice->frames.swap( job->frames );
		job->voice->ready = true;
		delete job;
	}

	const int key = speechHash.GenerateKey( sample->name.c_str(), false );
	speechVoice_t *voice = NULL;
	for ( int i = speechHash.First( key ); i != -1; i = speechHash.Next( i ) ) {
		if ( speechVoices[i]->name.Icmp( sample->name ) == 0 && speechVoices[i]->timestamp == sample->timestamp ) {
			voice = speechVoices[i];
			break;
		}
	}

	if ( !voice ) {
		if ( sample->defaultSound || !sample->nonCacheData || sample->objectMemSize <= 0 ) {
			return false;
		}
		voice = new speechVoice_t;
		voice->name = sample->name;
		voice->timestamp = sample->timestamp;
		voice->ready = false;
		speechHash.Add( key, speechVoices.Append( voice ) );

		speechJob_t *job = new speechJob_t;
		job->voice = voice;
		job->ogg = sample->objectInfo.wFormatTag == WAVE_FORMAT_TAG_OGG;
		job->rate = sample->objectInfo.nSamplesPerSec;
		job->channels = sample->objectInfo.nChannels;
		job->data.assign( sample->nonCacheData, sample->nonCacheData + sample->objectMemSize );
		speechThread.Add( job );
	}

	const float position = time44kHz * ( (float)SPEECH_FRAMES_PER_SECOND / 44100.0f );
	const int first = idMath::Ftoi( position );
	if ( !voice->ready || position < 0.0f || first + 1 >= (int)voice->frames.size() ) {
		return false;
	}

	const speechFrame_t &a = voice->frames[first];
	const speechFrame_t &b = voice->frames[first + 1];
	const float frac = position - first;
	shape.jaw = ( a.jaw + ( b.jaw - a.jaw ) * frac ) / 255.0f;
	shape.lips = ( a.lips + ( b.lips - a.lips ) * frac ) / 127.0f;
	shape.closed = ( a.closed + ( b.closed - a.closed ) * frac ) / 255.0f;
	shape.teeth = ( a.teeth + ( b.teeth - a.teeth ) * frac ) / 255.0f;
	shape.talking = ( a.talking + ( b.talking - a.talking ) * frac ) / 255.0f;
	shape.stress = ( a.stress + ( b.stress - a.stress ) * frac ) / 255.0f;
	return true;
}

/*
====================
Speech_Shutdown
====================
*/
void Speech_Shutdown( void ) {
	speechThread.Stop();
	speechVoices.DeleteContents( true );
	speechHash.Free();
}
