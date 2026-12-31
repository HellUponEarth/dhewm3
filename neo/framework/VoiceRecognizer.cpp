// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Microphone and speech recognition, see VoiceRecognizer.h

	The thread:			Run. Loads the model, then sleeps until Listen( true ) opens the microphone
	Sound to words:		Feed, AddResult

	The engine's own headers are left out on purpose: this file needs windows.h, whose macros break them, and
	the thread may not call into the engine anyway.

===============================================================================
*/

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
#else
	#include <dlfcn.h>
#endif

#include <AL/al.h>
#include <AL/alc.h>

#include "framework/VoiceRecognizer.h"

#ifndef ALC_CONNECTED
	#define ALC_CONNECTED	0x313		// ALC_EXT_disconnect
#endif

static const int	SAMPLE_RATE = 16000;				// what the model was trained with
static const int	CHUNK_SAMPLES = SAMPLE_RATE / 10;	// short enough to react at once, long enough to be cheap
static const int	CAPTURE_SAMPLES = SAMPLE_RATE * 2;	// how much OpenAL keeps while the thread is busy
static const int	END_SILENCE_SAMPLES = SAMPLE_RATE * 8 / 10;
// Vosk waits up to two seconds for more words. A phrase that is complete doesn't need that, only long enough for the
// "two" of "mars city two"
static const int	ACCEPT_SAMPLES = SAMPLE_RATE * 6 / 10;
static const float	SILENT_SECONDS = 4.0f;

// the part of vosk_api.h that is used here
static struct {
	void *			( *model_new )( const char *path );
	void			( *model_free )( void *model );
	int				( *model_find_word )( void *model, const char *word );
	void *			( *recognizer_new_grm )( void *model, float sampleRate, const char *grammar );
	void			( *recognizer_free )( void *recognizer );
	void			( *recognizer_set_words )( void *recognizer, int words );
	int				( *recognizer_accept_waveform_s )( void *recognizer, const short *data, int length );
	const char *	( *recognizer_result )( void *recognizer );
	const char *	( *recognizer_partial_result )( void *recognizer );
	const char *	( *recognizer_final_result )( void *recognizer );
	void			( *set_log_level )( int level );
	bool			loaded;
} vosk;

/*
================
LoadVosk

Sys_DLL_Load can't be used: it prints through common, and it doesn't find the libraries next to libvosk.dll that
libvosk.dll needs itself. The library stays loaded, it doesn't expect to be thrown out.
================
*/
static bool LoadVosk( const std::string &folder ) {
	if ( vosk.loaded ) {
		return true;
	}

#ifdef _WIN32
	std::string path = folder + "\\libvosk.dll";
	std::replace( path.begin(), path.end(), '/', '\\' );
	HMODULE library = LoadLibraryExA( path.c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH );
	#define VOSK_FIND( name )	*(void **)&vosk.name = (void *)GetProcAddress( library, "vosk_" #name )
#else
	#ifdef __APPLE__
	void *library = dlopen( ( folder + "/libvosk.dylib" ).c_str(), RTLD_NOW );
	#else
	void *library = dlopen( ( folder + "/libvosk.so" ).c_str(), RTLD_NOW );
	#endif
	#define VOSK_FIND( name )	*(void **)&vosk.name = dlsym( library, "vosk_" #name )
#endif
	if ( library == NULL ) {
		return false;
	}

	VOSK_FIND( model_new );
	VOSK_FIND( model_free );
	VOSK_FIND( model_find_word );
	VOSK_FIND( recognizer_new_grm );
	VOSK_FIND( recognizer_free );
	VOSK_FIND( recognizer_set_words );
	VOSK_FIND( recognizer_accept_waveform_s );
	VOSK_FIND( recognizer_result );
	VOSK_FIND( recognizer_partial_result );
	VOSK_FIND( recognizer_final_result );
	VOSK_FIND( set_log_level );
	#undef VOSK_FIND

	vosk.loaded = vosk.model_new != NULL && vosk.model_free != NULL && vosk.model_find_word != NULL
		&& vosk.recognizer_new_grm != NULL && vosk.recognizer_free != NULL && vosk.recognizer_set_words != NULL
		&& vosk.recognizer_accept_waveform_s != NULL && vosk.recognizer_result != NULL
		&& vosk.recognizer_partial_result != NULL && vosk.recognizer_final_result != NULL && vosk.set_log_level != NULL;
	return vosk.loaded;
}

/*
================
JsonString

The value of a key in Vosk's answers. They hold only plain words, so there is nothing to unescape.
================
*/
static std::string JsonString( const char *json, const char *key ) {
	const std::string quoted = std::string( "\"" ) + key + "\"";
	const char *at = strstr( json, quoted.c_str() );
	if ( at == NULL ) {
		return "";
	}
	at = strchr( at + quoted.length(), '"' );
	if ( at == NULL ) {
		return "";
	}
	const char *end = strchr( at + 1, '"' );
	return end != NULL ? std::string( at + 1, end ) : "";
}

/*
================
idVoiceRecognizer::idVoiceRecognizer
================
*/
idVoiceRecognizer::idVoiceRecognizer( void ) :
	phrasesChanged( false ),
	state( VOICE_STOPPED ),
	quit( false ),
	listen( false ),
	hearing( false ),
	silent( false ),
	level( 0.0f ),
	model( NULL ),
	recognizer( NULL ),
	speaking( false ),
	unchangedSamples( 0 ) {
}

/*
================
idVoiceRecognizer::~idVoiceRecognizer
================
*/
idVoiceRecognizer::~idVoiceRecognizer( void ) {
	Stop();
}

/*
================
idVoiceRecognizer::Start
================
*/
void idVoiceRecognizer::Start( const std::string &folder_, const std::string &microphone_ ) {
	Stop();
	folder = folder_;
	microphone = microphone_;
	error.clear();
	results.clear();
	partial.clear();
	phrasesChanged = !phrases.empty();
	quit = false;
	state = VOICE_LOADING;
	thread = std::thread( &idVoiceRecognizer::Run, this );
}

/*
================
idVoiceRecognizer::Stop
================
*/
void idVoiceRecognizer::Stop( void ) {
	if ( thread.joinable() ) {
		{
			std::lock_guard<std::mutex> guard( lock );
			quit = true;
			listen = false;
		}
		wake.notify_all();
		thread.join();
	}
	state = VOICE_STOPPED;
}

/*
================
idVoiceRecognizer::Error
================
*/
std::string idVoiceRecognizer::Error( void ) {
	std::lock_guard<std::mutex> guard( lock );
	return error;
}

/*
================
idVoiceRecognizer::Listen
================
*/
void idVoiceRecognizer::Listen( bool on ) {
	if ( listen == on ) {
		return;
	}
	{
		std::lock_guard<std::mutex> guard( lock );
		listen = on;
		if ( on ) {
			partial.clear();
			error.clear();
		}
	}
	wake.notify_all();
}

/*
================
idVoiceRecognizer::SetPhrases
================
*/
void idVoiceRecognizer::SetPhrases( const std::vector<std::string> &newPhrases ) {
	{
		std::lock_guard<std::mutex> guard( lock );
		if ( newPhrases == phrases ) {
			return;
		}
		phrases = newPhrases;
		phrasesChanged = true;
	}
	wake.notify_all();
}

/*
================
idVoiceRecognizer::KnowsWord

Looks into a table of the model that never changes, so this is safe while the thread works.
================
*/
bool idVoiceRecognizer::KnowsWord( const char *word ) {
	return state == VOICE_READY && vosk.model_find_word( model, word ) >= 0;
}

/*
================
idVoiceRecognizer::NextHeard
================
*/
bool idVoiceRecognizer::NextHeard( voiceHeard_t &heard ) {
	std::lock_guard<std::mutex> guard( lock );
	if ( results.empty() ) {
		return false;
	}
	heard = results.front();
	results.erase( results.begin() );
	return true;
}

/*
================
idVoiceRecognizer::Partial
================
*/
std::string idVoiceRecognizer::Partial( void ) {
	std::lock_guard<std::mutex> guard( lock );
	return partial;
}

/*
================
idVoiceRecognizer::PlaySamples
================
*/
void idVoiceRecognizer::PlaySamples( const std::vector<short> &samples ) {
	{
		std::lock_guard<std::mutex> guard( lock );
		played.insert( played.end(), samples.begin(), samples.end() );
		// a phrase ends with silence
		played.insert( played.end(), END_SILENCE_SAMPLES, 0 );
	}
	wake.notify_all();
}

/*
================
idVoiceRecognizer::Microphones
================
*/
std::vector<std::string> idVoiceRecognizer::Microphones( void ) {
	std::vector<std::string> names;
	const char *name = alcGetString( NULL, ALC_CAPTURE_DEVICE_SPECIFIER );
	while ( name != NULL && *name != '\0' ) {
		names.push_back( name );
		name += strlen( name ) + 1;
	}
	return names;
}

/*
================
idVoiceRecognizer::Fail
================
*/
void idVoiceRecognizer::Fail( const std::string &why ) {
	std::lock_guard<std::mutex> guard( lock );
	error = why;
}

/*
================
idVoiceRecognizer::Load
================
*/
bool idVoiceRecognizer::Load( void ) {
	if ( !LoadVosk( folder ) ) {
		Fail( "The speech files are missing. Put the folder \"voice\" next to the game's program." );
		return false;
	}
	vosk.set_log_level( -1 );
	model = vosk.model_new( ( folder + "/model" ).c_str() );
	if ( model == NULL ) {
		Fail( "The speech model is missing or damaged. It belongs into the folder \"voice\", in \"model\"." );
		return false;
	}
	return true;
}

/*
================
idVoiceRecognizer::NewGrammar

Vosk can't change the phrases of a recogniser that has already heard something. A new one costs about a millisecond.
================
*/
void idVoiceRecognizer::NewGrammar( void ) {
	std::string grammar = "[";
	{
		std::lock_guard<std::mutex> guard( lock );
		for ( size_t i = 0; i < phrases.size(); i++ ) {
			grammar += "\"" + phrases[i] + "\", ";
		}
		phrasesChanged = false;
	}
	// without this, everything said would be bent into the phrase that sounds most like it
	grammar += "\"[unk]\"]";

	if ( recognizer != NULL ) {
		vosk.recognizer_free( recognizer );
	}
	recognizer = vosk.recognizer_new_grm( model, (float)SAMPLE_RATE, grammar.c_str() );
	if ( recognizer != NULL ) {
		vosk.recognizer_set_words( recognizer, 1 );
	}
	speaking = false;
}

/*
================
idVoiceRecognizer::AddResult
================
*/
void idVoiceRecognizer::AddResult( const char *json ) {
	voiceHeard_t heard;

	speaking = false;
	heard.text = JsonString( json, "text" );
	heard.confidence = 1.0f;
	for ( const char *at = strstr( json, "\"conf\"" ); at != NULL; at = strstr( at + 1, "\"conf\"" ) ) {
		const char *number = strchr( at, ':' );
		if ( number != NULL ) {
			heard.confidence = std::min( heard.confidence, (float)atof( number + 1 ) );
		}
	}

	std::lock_guard<std::mutex> guard( lock );
	partial.clear();
	if ( !heard.text.empty() ) {
		results.push_back( heard );
	}
}

/*
================
idVoiceRecognizer::Feed
================
*/
void idVoiceRecognizer::Feed( const short *samples, int count ) {
	bool changed;
	{
		std::lock_guard<std::mutex> guard( lock );
		changed = phrasesChanged;
	}
	if ( recognizer == NULL || ( changed && !speaking ) ) {
		NewGrammar();
		if ( recognizer == NULL ) {
			return;
		}
	}

	int loudest = 0;
	for ( int i = 0; i < count; i++ ) {
		loudest = std::max( loudest, std::abs( (int)samples[i] ) );
	}
	// a square root shows a normal voice in the middle of the meter
	level = std::max( std::sqrt( loudest / 32768.0f ), level * 0.7f );

	if ( vosk.recognizer_accept_waveform_s( recognizer, samples, count ) != 0 ) {
		AddResult( vosk.recognizer_result( recognizer ) );
	} else {
		const std::string now = JsonString( vosk.recognizer_partial_result( recognizer ), "partial" );
		speaking = !now.empty();
		bool complete = false;
		{
			std::lock_guard<std::mutex> guard( lock );
			if ( now != partial ) {
				unchangedSamples = 0;
				partial = now;
			}
			unchangedSamples += count;
			complete = speaking && unchangedSamples >= ACCEPT_SAMPLES && std::find( phrases.begin(), phrases.end(), now ) != phrases.end();
		}
		if ( complete ) {
			AddResult( vosk.recognizer_final_result( recognizer ) );
			NewGrammar();
		}
	}
}

/*
================
idVoiceRecognizer::Run
================
*/
void idVoiceRecognizer::Run( void ) {
#ifdef _WIN32
	// the game goes first
	SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL );
#endif

	if ( !Load() ) {
		state = VOICE_FAILED;
		return;
	}
	state = VOICE_READY;

	ALCdevice *device = NULL;
	bool canDisconnect = false;
	bool heardNoise = false;
	float quietSeconds = 0.0f;
	std::vector<short> samples( CHUNK_SAMPLES );

	while ( !quit ) {
		// sound from a test goes first, the microphone isn't needed for it
		std::vector<short> file;
		{
			std::unique_lock<std::mutex> guard( lock );
			if ( device == NULL && !listen && played.empty() && !quit ) {
				wake.wait( guard );
			}
			file.swap( played );
		}
		for ( size_t i = 0; i < file.size() && !quit; i += CHUNK_SAMPLES ) {
			Feed( &file[i], (int)std::min( file.size() - i, (size_t)CHUNK_SAMPLES ) );
		}
		if ( !file.empty() && recognizer != NULL ) {
			AddResult( vosk.recognizer_final_result( recognizer ) );
			NewGrammar();
		}

		if ( listen && device == NULL ) {
			device = alcCaptureOpenDevice( microphone.empty() ? NULL : microphone.c_str(), SAMPLE_RATE, AL_FORMAT_MONO16, CAPTURE_SAMPLES );
			if ( device == NULL ) {
				Fail( microphone.empty() ? "No microphone found." : "The chosen microphone can't be opened." );
				listen = false;
				continue;
			}
			canDisconnect = alcIsExtensionPresent( device, "ALC_EXT_disconnect" ) == ALC_TRUE;
			heardNoise = false;
			quietSeconds = 0.0f;
			// first, so that what is said while the rest gets ready isn't lost
			alcCaptureStart( device );
			hearing = true;
			NewGrammar();
		}
		if ( device == NULL ) {
			continue;
		}

		ALCint waiting = 0;
		alcGetIntegerv( device, ALC_CAPTURE_SAMPLES, 1, &waiting );
		if ( waiting >= CHUNK_SAMPLES || ( !listen && waiting > 0 ) ) {
			const int count = std::min( (int)waiting, CHUNK_SAMPLES );
			alcCaptureSamples( device, &samples[0], count );
			hearing = true;
			Feed( &samples[0], count );
			bool noise = false;
			for ( int i = 0; i < count && !noise; i++ ) {
				noise = std::abs( (int)samples[i] ) > 1;
			}
			// only until the first noise: headsets that suppress noise send nothing at all between two sentences
			heardNoise = heardNoise || noise;
			quietSeconds += (float)count / SAMPLE_RATE;
			silent = !heardNoise && quietSeconds > SILENT_SECONDS;
			continue;
		}

		ALCint connected = ALC_TRUE;
		if ( canDisconnect ) {
			alcGetIntegerv( device, ALC_CONNECTED, 1, &connected );
		}
		if ( connected != ALC_TRUE ) {
			Fail( "The microphone was disconnected." );
			listen = false;
		}

		if ( !listen ) {
			// closed at once, so that the system's own "microphone in use" sign is honest too
			alcCaptureStop( device );
			alcCaptureCloseDevice( device );
			device = NULL;
			hearing = false;
			silent = false;
			level = 0.0f;
			if ( recognizer != NULL ) {
				AddResult( vosk.recognizer_final_result( recognizer ) );
			}
			continue;
		}

		std::this_thread::sleep_for( std::chrono::milliseconds( 15 ) );
	}

	if ( device != NULL ) {
		alcCaptureStop( device );
		alcCaptureCloseDevice( device );
	}
	hearing = false;
	silent = false;
	level = 0.0f;
	if ( recognizer != NULL ) {
		vosk.recognizer_free( recognizer );
		recognizer = NULL;
	}
	vosk.model_free( model );
	model = NULL;
}
