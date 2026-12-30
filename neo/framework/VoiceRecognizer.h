// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __VOICERECOGNIZER_H__
#define __VOICERECOGNIZER_H__

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/*
===============================================================================

	Turns what the microphone hears into words, on this computer. No sound leaves it and none is saved.

	The recogniser is Vosk (Apache 2.0). It is loaded from the folder "voice" when voice control is turned on, so the
	game neither needs it to be built nor to run. It hears only the phrases it was given, which is what makes a small
	model good enough.

	Everything slow happens on a thread of its own. That thread must not touch idStr, common or the cvars, so this
	class speaks std::string to both sides.

===============================================================================
*/

typedef enum {
	VOICE_STOPPED,
	VOICE_LOADING,
	VOICE_READY,
	VOICE_FAILED			// see Error()
} voiceState_t;

typedef struct {
	std::string		text;		// lower case words, "[unk]" where something else was said
	float			confidence;	// of the least certain word, 0 - 1
} voiceHeard_t;

class idVoiceRecognizer {
public:
							idVoiceRecognizer( void );
							~idVoiceRecognizer( void );

							// folder holds the library and the folder "model"
	void					Start( const std::string &folder, const std::string &microphone );
							// closes the microphone, frees the model and waits for the thread
	void					Stop( void );

	voiceState_t			State( void ) const { return state; }
	std::string				Error( void );

							// The microphone is open only while this is on
	void					Listen( bool on );
							// true once sound really arrives, opening a microphone takes a moment
	bool					Hearing( void ) const { return hearing; }
	float					Level( void ) const { return level; }		// 0 - 1
	bool					Silent( void ) const { return silent; }	// open for a while, but no sound came in yet

							// what can be said now. Takes effect between two phrases, never inside one
	void					SetPhrases( const std::vector<std::string> &phrases );
	bool					KnowsWord( const char *word );				// only when VOICE_READY

	bool					NextHeard( voiceHeard_t &heard );
	std::string				Partial( void );							// what it has understood so far

							// recognises 16 kHz mono sound as if it had been spoken, for tests
	void					PlaySamples( const std::vector<short> &samples );

	static std::vector<std::string>	Microphones( void );

private:
	void					Run( void );
	bool					Load( void );
	void					Fail( const std::string &why );
	void					NewGrammar( void );
	void					Feed( const short *samples, int count );
	void					AddResult( const char *json );

	std::thread				thread;
	std::mutex				lock;			// guards everything down to "partial"
	std::condition_variable	wake;
	std::string				folder;
	std::string				microphone;
	std::string				error;
	std::vector<std::string> phrases;
	bool					phrasesChanged;
	std::vector<short>		played;
	std::vector<voiceHeard_t> results;
	std::string				partial;

	std::atomic<voiceState_t> state;
	std::atomic<bool>		quit;
	std::atomic<bool>		listen;
	std::atomic<bool>		hearing;
	std::atomic<bool>		silent;
	std::atomic<float>		level;

	void *					model;			// VoskModel, read by both threads once VOICE_READY
	void *					recognizer;		// VoskRecognizer, of the thread
	bool					speaking;		// of the thread: inside a phrase
	int						unchangedSamples;	// of the thread: since the last new word
};

#endif /* !__VOICERECOGNIZER_H__ */
