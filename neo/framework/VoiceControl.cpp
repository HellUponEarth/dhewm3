// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Menus and console commands by voice.

	Once per frame:				idVoiceControl::Frame. Decides whether to listen, takes what was heard
	What can be said now:		BuildPhrases. A new command only needs a line in voiceCommands or voiceSteps
	What a phrase does:			Execute
	What must be confirmed:		NeedsAsking
	Microphone and speech:		VoiceRecognizer.cpp
	Names of menu buttons:		ui/GuiTargets.cpp for .gui files, "F10 MENU" below for ImGui

	Rules that everything here follows:
	- The microphone is only open while "Listening" stands on the screen.
	- A misheard word must not cost the player anything. What was understood is always shown, whatever loses progress
	  or settings asks first, and so does everything that was understood badly.
	- While nobody talks during play, this costs nothing.

===============================================================================
*/

#include <algorithm>		// before the engine's headers, which redefine what it needs
#include <string>
#include <vector>
#include "framework/VoiceRecognizer.h"

#include "sys/platform.h"
#include "sys/sys_sdl.h"
#include "idlib/LangDict.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Console.h"
#include "framework/DeclEntityDef.h"
#include "framework/FileSystem.h"
#include "framework/GameProfile.h"
#include "framework/KeyInput.h"
#include "framework/Session_local.h"
#include "framework/studio/Studio.h"
#include "renderer/RenderSystem.h"
#include "sys/sys_imgui.h"
#include "ui/GuiTargets.h"
#include "framework/VoiceControl.h"

#ifndef IMGUI_DISABLE
	#include "../libs/imgui/imgui_internal.h"
#endif

static idCVar voice_mode( "voice_mode", "0", CVAR_SYSTEM | CVAR_INTEGER | CVAR_ARCHIVE,
	"voice control: 0 = off, 1 = listens while the talk key (voiceTalk) is held or after a tap on it, "
	"2 = also listens by itself while a menu or the console is open", 0, 2 );
static idCVar voice_device( "voice_device", "", CVAR_SYSTEM | CVAR_ARCHIVE, "microphone for the voice control, empty = the system's default" );
static idCVar voice_minConfidence( "voice_minConfidence", "0.7", CVAR_SYSTEM | CVAR_FLOAT | CVAR_ARCHIVE,
	"voice control: ask before doing something that was understood with less certainty than this", 0.0f, 1.0f );

static const char *	TALK_COMMAND = "voiceTalk";
static const char *	PHRASES_FILE = "voicephrases.cfg";

static const int	TAP_MSEC = 350;				// a shorter press is a tap: listen until something was said
static const int	TAP_LISTEN_MSEC = 6000;
static const int	ASK_MSEC = 8000;
static const int	MESSAGE_MSEC = 3500;
static const int	PHRASES_MSEC = 200;			// how often the menus are read again
static const int	RETRY_MSEC = 5000;			// after a microphone could not be opened
static const int	STALL_MSEC = 1500;			// words from before a loading screen are outdated
static const int	MAX_SPOKEN_WORDS = 4;		// a long label can be shortened to its first words
static const float	STEP_SHARE = 0.1f;			// "up" and "down" move a slider by a tenth of its range

typedef enum {
	DO_NOTHING,				// several things have this name
	DO_COMMAND,				// console command
	DO_KEY,					// key press for the menu or console
	DO_CONSOLE,				// open or close
	DO_CVAR,				// step
	DO_UNDO,
	DO_GUI,					// click, or step for a value
	DO_IMGUI,
	DO_IMGUI_SCROLL,
	DO_NUMBERS,				// show or hide
	DO_HELP,
	DO_SLEEP,				// stop listening by itself
	DO_YES,
	DO_NO
} voiceDo_t;

typedef struct {
	idStr			say;		// the words to say, as the recogniser spells them
	idStr			shown;		// what the player reads about it
	voiceDo_t		what;
	idStr			command;	// console command or cvar
	int				value;		// key, index of the target, on / off
	float			step;		// direction
	bool			ask;
} voicePhrase_t;

typedef struct {
	idStr			say;
	idStr			command;
} ownPhrase_t;

enum {
	IN_GAME = 1,				// needs a level
	IN_CONSOLE = 2,				// only while the console is open
	NOT_IN_CONSOLE = 4
};

typedef struct {
	const char *	say;
	const char *	shown;
	voiceDo_t		what;
	const char *	command;
	int				value;
	int				when;
} voiceCommand_t;

// The built-in phrases. Commands that lose something are recognised by NeedsAsking, so they need no mark here.
static const voiceCommand_t voiceCommands[] = {
	{ "quick save",			"Quick save",				DO_COMMAND,	"savegame quick",		0,			IN_GAME },
	{ "quick load",			"Load the last quick save",	DO_COMMAND,	"loadgame quick",		0,			0 },
	{ "open menu",			"Open the menu",			DO_KEY,		"",						K_ESCAPE,	IN_GAME },
	{ "go back",			"Back",						DO_KEY,		"",						K_ESCAPE,	NOT_IN_CONSOLE },
	{ "open settings",		"Open the settings",		DO_COMMAND,	"voiceSettings 1",		0,			0 },
	{ "close settings",		"Close the settings",		DO_COMMAND,	"voiceSettings 0",		0,			0 },
	{ "open console",		"Open the console",			DO_CONSOLE,	"",						1,			NOT_IN_CONSOLE },
	{ "close console",		"Close the console",		DO_CONSOLE,	"",						0,			IN_CONSOLE },
	{ "clear console",		"Clear the console",		DO_COMMAND,	"clear",				0,			0 },
	{ "page up",			"Page up",					DO_KEY,		"",						K_PGUP,		IN_CONSOLE },
	{ "page down",			"Page down",				DO_KEY,		"",						K_PGDN,		IN_CONSOLE },
	{ "take screenshot",	"Screenshot",				DO_COMMAND,	"screenshot",			0,			0 },
	{ "show frame rate",	"Show the frame rate",		DO_COMMAND,	"com_showFPS 1",		0,			0 },
	{ "hide frame rate",	"Hide the frame rate",		DO_COMMAND,	"com_showFPS 0",		0,			0 },
	{ "god mode",			"God mode on / off",		DO_COMMAND,	"god",					0,			IN_GAME },
	{ "no clip",			"Fly through walls on / off", DO_COMMAND, "noclip",				0,			IN_GAME },
	{ "no target",			"Invisible to monsters on / off", DO_COMMAND, "notarget",		0,			IN_GAME },
	{ "give all",			"Give everything",			DO_COMMAND,	"give all",				0,			IN_GAME },
	{ "give weapons",		"Give all weapons",			DO_COMMAND,	"give weapons",			0,			IN_GAME },
	{ "give ammunition",	"Give ammunition",			DO_COMMAND,	"give ammo",			0,			IN_GAME },
	{ "give health",		"Give health",				DO_COMMAND,	"give health",			0,			IN_GAME },
	{ "give armor",			"Give armor",				DO_COMMAND,	"give armor",			0,			IN_GAME },
	{ "kill monsters",		"Remove all monsters",		DO_COMMAND,	"killMonsters",			0,			IN_GAME },
	{ "quit game",			"Quit the game",			DO_COMMAND,	"quit",					0,			0 },
	{ "show numbers",		"Show numbers",				DO_NUMBERS,	"",						1,			NOT_IN_CONSOLE },
	{ "hide numbers",		"Hide numbers",				DO_NUMBERS,	"",						0,			NOT_IN_CONSOLE },
	{ "undo",				"Undo",						DO_UNDO,	"",						0,			0 },
	{ "what can i say",		"What can I say",			DO_HELP,	"",						0,			0 },
	{ "stop listening",		"Stop listening",			DO_SLEEP,	"",						0,			0 },
};

typedef struct {
	const char *	say;		// followed by "up" or "down"
	const char *	cvar;
	float			step;
	float			min, max;
} voiceStep_t;

static const voiceStep_t voiceSteps[] = {
	{ "volume",				"s_volume_dB",		3.0f,	-40.0f,	10.0f },
	{ "brightness",			"r_brightness",		0.1f,	0.5f,	2.0f },
	{ "contrast",			"r_vkContrast",		0.05f,	0.5f,	2.0f },
	{ "exposure",			"r_vkExposure",		0.1f,	0.1f,	4.0f },
	{ "mouse speed",		"sensitivity",		1.0f,	1.0f,	30.0f },
};

// words of commands that lose progress or settings
static const char *	loseProgress[] = { "startgame", "loadgame", "disconnect", "startmultiplayer", "loadmod", "map ", "devmap" };
static const char *	loseMore[] = { "quit", "exit", "delete", "reset ", "restart", "video ultra", "video high", "video medium",
	"video low", "video recommended", "kill", "exec ", "unbind", "reloadengine", "setmachinespec" };
// the same for the labels of the F10 menu, where only the name is known
static const char *	loseLabels[] = { "reset", "default", "delete", "remove", "clear", "restore", "unbind", "preset" };

// the model spells some words of games differently or doesn't know them
static const char *	otherSpellings[][2] = {
	{ "noclip", "no clip" }, { "notarget", "no target" }, { "ammo", "ammunition" }, { "vsync", "v sync" }, { "antialiasing", "anti aliasing" },
	{ "multiplayer", "multi player" }, { "fullscreen", "full screen" }, { "singleplayer", "single player" }, { "gamepad", "game pad" },
	{ "framerate", "frame rate" }, { "savegame", "save game" }, { "crosshair", "cross hair" }, { "motionblur", "motion blur" },
	{ "subtitles", "sub titles" }, { "dhewm3", "doom three" }, { "quicksave", "quick save" }, { "quickload", "quick load" },
};

static const idVec4	colorPanel( 0.0f, 0.0f, 0.0f, 0.75f );
static const idVec4	colorListening( 1.0f, 0.25f, 0.2f, 1.0f );
static const idVec4	colorSpoken( 0.7f, 0.9f, 1.0f, 1.0f );
static const idVec4	colorAsk( 1.0f, 0.85f, 0.3f, 1.0f );
static const idVec4	colorNumber( 0.05f, 0.25f, 0.35f, 0.9f );

// something to click in an ImGui window
typedef struct {
	unsigned int	id;
	idStr			label;
	float			left, y;	// screen, 640 x 480
	bool			slider;
	bool			popup;
} imguiTarget_t;

// Draws in 640 x 480: through the renderer normally, through ImGui while the F10 menu would cover that.
class idVoiceCanvas {
public:
	virtual			~idVoiceCanvas( void ) {}
	virtual void	Box( float x, float y, float w, float h, const idVec4 &color ) = 0;
	virtual void	Text( float x, float y, const char *text, const idVec4 &color ) = 0;
};

class idVoiceControl {
public:
	void			Frame( void );
	void			Shutdown( void );
	void			DrawTo( idVoiceCanvas &canvas );
	bool			KeyEvent( const sysEvent_t *event );
	void			TalkKeyDown( void );
	void			PlayFile( const char *name );
	void			OwnPhrase( const idCmdArgs &args );
	void			ListPhrases( void );

#ifndef IMGUI_DISABLE
	void			DrawSettings( void );
	void			NewImGuiFrame( void );
	void			AddImGuiItem( unsigned int id, const char *label, const struct ImRect &rect, struct ImGuiWindow *window, bool slider );
	float			TakeSliderStep( unsigned int id );
#endif

private:
	void			Restart( void );
	bool			WantsToListen( int now );
	bool			MenuOpen( void ) const;
	bool			SettingsOpen( void ) const;
	void			BuildPhrases( void );
	void			AddPhrase( const char *say, const char *shown, voiceDo_t what, const char *command, int value, float step, bool ask );
	void			AddTarget( const char *label, voiceDo_t what, int index, bool value, bool ask );
	void			AddLevels( void );
	const voicePhrase_t *FindPhrase( const char *heard, bool talkKey ) const;
	idStr			Speakable( const char *label );
	bool			NeedsAsking( const char *command, bool menu ) const;
	void			Heard( const voiceHeard_t &heard );
	void			Ask( const voicePhrase_t &phrase, bool sure );
	void			Answer( bool yes );
	void			Execute( const voicePhrase_t &phrase );
	void			ExecuteGui( const voicePhrase_t &phrase );
	void			SendKey( int key );
	void			StepCVar( const char *name, float step );
	void			Message( const idVec4 &color, const char *fmt, ... ) id_attribute( ( format( printf, 3, 4 ) ) );
	void			DrawNumbers( idVoiceCanvas &canvas );
	void			DrawHelp( idVoiceCanvas &canvas );
	void			LoadOwnPhrases( void );
	void			SaveOwnPhrases( void ) const;
	void			BindTalkKey( void );

	idVoiceRecognizer		recognizer;
	idList<voicePhrase_t>	phrases;			// what can be said now
	idList<voicePhrase_t>	levels;				// "load level ...", does not change
	bool					levelsKnown;
	idList<guiTarget_t>		guiTargets;
	idList<imguiTarget_t>	imguiTargets;		// of the last finished ImGui frame
	idList<ownPhrase_t>		ownPhrases;
	bool					ownPhrasesLoaded;

	bool					running;			// voice_mode as it was applied
	int						lastFrame;
	int						nextPhrases;
	int						retryTime;
	bool					asleep;				// "stop listening"

	int						talkKey;			// held, 0 = none
	int						talkStart;
	int						talkEnd;			// after a tap
	int						talkResultEnd;		// a phrase that ends with the key arrives a little later
	bool					talkHeard;			// anything since the talk key was pressed

	voicePhrase_t			asked;				// waits for yes or no
	int						askEnd;
	bool					askSure;

	bool					numbers;
	bool					help;
	bool					tryOut;				// settings page: show, but don't do anything
	int						tryOutFrame;
	idStr					message;
	idVec4					messageColor;
	int						messageEnd;

	idStr					undoCVar;
	idStr					undoValue;

#ifndef IMGUI_DISABLE
	idList<imguiTarget_t>	imguiItems;			// being collected
	unsigned int			sliderId;
	float					sliderStep;
	struct ImGuiWindow *	scrollWindow;
	idStrList				microphones;
	bool					microphonesListed;
	char					newSay[128];
	char					newCommand[256];
#endif
};

static idVoiceControl	voiceControl;		// zero before anything runs, like every static

/*
===============================================================================

	WORDS

===============================================================================
*/

/*
================
SayNumber

0 - 99 in words, larger ones in pairs of digits, as in "nineteen twenty by ten eighty".
================
*/
static idStr SayNumber( int number ) {
	static const char *ones[] = { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven",
		"twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen" };
	static const char *tens[] = { "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety" };

	if ( number < 20 ) {
		return ones[Max( number, 0 )];
	}
	if ( number < 100 ) {
		idStr text = tens[number / 10];
		if ( number % 10 != 0 ) {
			text += va( " %s", ones[number % 10] );
		}
		return text;
	}
	if ( number % 1000 == 0 && number < 100000 ) {
		return SayNumber( number / 1000 ) + " thousand";
	}
	if ( number < 1000 && number % 100 == 0 ) {
		return SayNumber( number / 100 ) + " hundred";
	}
	if ( number < 10000 ) {
		const int low = number % 100;
		return SayNumber( number / 100 ) + ( low < 10 ? " oh " : " " ) + SayNumber( low );
	}
	return "";
}

/*
================
idVoiceControl::Speakable

The words of a label as the recogniser knows them. Empty if there are none, which happens with names and with
languages other than English; the numbers are there for those.
================
*/
idStr idVoiceControl::Speakable( const char *label ) {
	idStr plain = label;
	plain.RemoveColors();

	idStr result;
	int i = 0;
	while ( i < plain.Length() ) {
		const unsigned char c = plain[i];
		if ( c == '#' && plain[i + 1] == '#' ) {
			break;		// ImGui: the rest is not shown
		}
		if ( c == '(' ) {
			while ( i < plain.Length() && plain[i] != ')' ) {
				i++;
			}
			i++;
			continue;
		}

		idStr word;
		if ( c >= '0' && c <= '9' ) {
			int number = 0;
			int digits = 0;
			for ( ; plain[i] >= '0' && plain[i] <= '9' && digits < 6; i++, digits++ ) {
				number = number * 10 + plain[i] - '0';
			}
			word = SayNumber( number );
			if ( ( plain[i] == 'x' || plain[i] == 'X' ) && plain[i + 1] >= '0' && plain[i + 1] <= '9' ) {
				word += " by";
				i++;
			}
		} else if ( idStr::CharIsAlpha( c ) ) {
			bool capitals = true;
			for ( ; idStr::CharIsAlpha( plain[i] ) || ( plain[i] == '\'' && idStr::CharIsAlpha( plain[i + 1] ) ); i++ ) {
				capitals = capitals && idStr::CharIsUpper( plain[i] );
				word += idStr::ToLower( plain[i] );
			}
			for ( int j = 0; j < (int)( sizeof( otherSpellings ) / sizeof( otherSpellings[0] ) ); j++ ) {
				if ( word == otherSpellings[j][0] ) {
					word = otherSpellings[j][1];
				}
			}
			if ( word.Find( ' ' ) < 0 && !recognizer.KnowsWord( word ) ) {
				// FPS is said letter by letter
				idStr letters;
				for ( int j = 0; capitals && j < word.Length() && word.Length() <= 5; j++ ) {
					letters += va( j > 0 ? " %c" : "%c", word[j] );
				}
				word = letters;
			}
		} else {
			if ( c == '&' ) {
				word = "and";
			} else if ( c == '+' ) {
				word = "plus";
			} else if ( c == '%' ) {
				word = "percent";
			}
			i++;
		}

		if ( word.Length() > 0 ) {
			if ( result.Length() > 0 ) {
				result += " ";
			}
			result += word;
		}
	}
	return result;
}

/*
================
FirstWords
================
*/
static idStr FirstWords( const idStr &text, int count ) {
	for ( int i = 0; i < text.Length(); i++ ) {
		if ( text[i] == ' ' && --count == 0 ) {
			return text.Left( i );
		}
	}
	return text;
}

/*
================
ContainsAny
================
*/
static bool ContainsAny( const char *text, const char *const *words, int count ) {
	for ( int i = 0; i < count; i++ ) {
		if ( idStr::FindText( text, words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

#define CONTAINS_ANY( text, words )		ContainsAny( text, words, sizeof( words ) / sizeof( words[0] ) )

/*
===============================================================================

	WHAT CAN BE SAID

===============================================================================
*/

/*
================
idVoiceControl::MenuOpen
================
*/
bool idVoiceControl::MenuOpen( void ) const {
	return sessLocal.GetActiveMenu() != NULL && sessLocal.guiActive != NULL;
}

/*
================
idVoiceControl::SettingsOpen
================
*/
bool idVoiceControl::SettingsOpen( void ) const {
	return ( D3::ImGuiHooks::GetOpenWindowsMask() & D3::ImGuiHooks::D3_ImGuiWin_Settings ) != 0;
}

/*
================
idVoiceControl::NeedsAsking

menu: the command is everything that a button can lead to. Those in the main menu can only lose progress if there is a game.
================
*/
bool idVoiceControl::NeedsAsking( const char *command, bool menu ) const {
	if ( CONTAINS_ANY( command, loseMore ) ) {
		return true;
	}
	return ( !menu || sessLocal.mapSpawned ) && CONTAINS_ANY( command, loseProgress );
}

/*
================
idVoiceControl::AddPhrase

The first one with a name keeps it. That is why menus come before the commands.
================
*/
void idVoiceControl::AddPhrase( const char *say, const char *shown, voiceDo_t what, const char *command, int value, float step, bool ask ) {
	if ( say[0] == '\0' ) {
		return;
	}
	for ( int i = 0; i < phrases.Num(); i++ ) {
		if ( phrases[i].say == say ) {
			return;
		}
	}
	voicePhrase_t &phrase = phrases.Alloc();
	phrase.say = say;
	phrase.shown = shown;
	phrase.what = what;
	phrase.command = command;
	phrase.value = value;
	phrase.step = step;
	phrase.ask = ask;
}

/*
================
idVoiceControl::AddTarget

index is also its number on the screen. value: has a "up" and "down".
================
*/
void idVoiceControl::AddTarget( const char *label, voiceDo_t what, int index, bool value, bool ask ) {
	const idStr say = Speakable( label );
	idStr shown = label;
	shown.RemoveColors();
	const int hidden = shown.Find( "##" );
	if ( hidden >= 0 ) {
		shown = shown.Left( hidden );
	}
	if ( shown.Length() == 0 ) {
		shown = va( "Number %d", index + 1 );
	}

	for ( int i = 0; i < 2 && say.Length() > 0; i++ ) {
		// a long label can also be called by its first words
		const idStr name = i == 0 ? say : FirstWords( say, MAX_SPOKEN_WORDS );
		if ( i == 1 && name == say ) {
			break;
		}
		bool taken = false;
		for ( int j = 0; j < phrases.Num(); j++ ) {
			if ( phrases[j].say == name && ( phrases[j].what == DO_GUI || phrases[j].what == DO_IMGUI || phrases[j].what == DO_NOTHING ) ) {
				phrases[j].what = DO_NOTHING;
				taken = true;
			}
		}
		if ( taken ) {
			continue;
		}
		AddPhrase( name, shown, what, "", index, 0.0f, ask );
		if ( value ) {
			AddPhrase( name + " up", shown + " up", what, "", index, 1.0f, ask );
			AddPhrase( name + " down", shown + " down", what, "", index, -1.0f, ask );
		}
	}

	if ( numbers ) {
		const idStr number = SayNumber( index + 1 );
		for ( int i = 0; i < 2; i++ ) {
			const idStr name = i == 0 ? number : idStr( "number " ) + number;
			AddPhrase( name, shown, what, "", index, 0.0f, ask );
			if ( value ) {
				AddPhrase( name + " up", shown + " up", what, "", index, 1.0f, ask );
				AddPhrase( name + " down", shown + " down", what, "", index, -1.0f, ask );
			}
		}
	}
}

/*
================
idVoiceControl::AddLevels

"load level" and the name the level has in the loading screen, or in the level list where several share one.
================
*/
void idVoiceControl::AddLevels( void ) {
	if ( levelsKnown ) {
		return;
	}
	levelsKnown = true;
	levels.Clear();
	for ( int i = 0; i < declManager->GetNumDecls( DECL_MAPDEF ); i++ ) {
		const idDeclEntityDef *map = static_cast<const idDeclEntityDef *>( declManager->DeclByIndex( DECL_MAPDEF, i ) );
		if ( map == NULL || !map->dict.GetBool( "singleplayer" ) ) {
			continue;
		}
		idStr devname = map->dict.GetString( "devname" );
		while ( devname.Length() > 0 && ( idStr::CharIsNumeric( devname[0] ) || devname[0] == '-' ) ) {
			devname = devname.Right( devname.Length() - 1 );
		}
		const idStr names[2] = { common->GetLanguageDict()->GetString( map->dict.GetString( "name" ) ), devname };
		for ( int j = 0; j < 4; j++ ) {
			// "alpha labs sector one" is also what "alpha labs one" means
			idStr say = Speakable( names[j / 2] );
			if ( j % 2 == 1 ) {
				say.Replace( " sector ", " " );
				say.Replace( " area ", " " );
			}
			bool taken = say.Length() == 0;
			for ( int k = 0; k < levels.Num(); k++ ) {
				taken = taken || levels[k].say == idStr( "load level " ) + say;
			}
			if ( taken ) {
				continue;
			}
			voicePhrase_t &phrase = levels.Alloc();
			phrase.say = idStr( "load level " ) + say;
			phrase.shown = idStr( "Load level " ) + names[j / 2];
			phrase.what = DO_COMMAND;
			phrase.command = idStr( "map " ) + map->GetName();
			phrase.value = 0;
			phrase.step = 0.0f;
			phrase.ask = true;
		}
	}
}

/*
================
idVoiceControl::BuildPhrases
================
*/
void idVoiceControl::BuildPhrases( void ) {
	phrases.SetNum( 0, false );
	guiTargets.SetNum( 0, false );

	if ( askEnd != 0 ) {
		AddPhrase( "yes", "Yes", DO_YES, "", 0, 0.0f, false );
		AddPhrase( "no", "No", DO_NO, "", 0, 0.0f, false );
		AddPhrase( "cancel", "No", DO_NO, "", 0, 0.0f, false );
	} else {
		const bool inConsole = console->Active();
		if ( !inConsole && SettingsOpen() ) {
			for ( int i = 0; i < imguiTargets.Num(); i++ ) {
				const imguiTarget_t &target = imguiTargets[i];
				AddTarget( target.label, DO_IMGUI, i, target.slider, CONTAINS_ANY( target.label, loseLabels ) );
			}
			AddPhrase( "scroll down", "Scroll down", DO_IMGUI_SCROLL, "", 0, 1.0f, false );
			AddPhrase( "scroll up", "Scroll up", DO_IMGUI_SCROLL, "", 0, -1.0f, false );
		} else if ( !inConsole && MenuOpen() ) {
			idGuiTargets::Collect( sessLocal.guiActive, guiTargets );
			for ( int i = 0; i < guiTargets.Num(); i++ ) {
				idStr commands;
				idGuiTargets::GetCommands( sessLocal.guiActive, guiTargets[i], commands );
				// "Yes" and "Cancel" answer the menu's own question, asking about them again would be silly
				const bool answer = guiTargets[i].label.Icmp( "yes" ) == 0 || guiTargets[i].label.Icmp( "ok" ) == 0
					|| guiTargets[i].label.Icmp( "no" ) == 0 || guiTargets[i].label.Icmp( "cancel" ) == 0;
				AddTarget( guiTargets[i].label, DO_GUI, i, guiTargets[i].type == GUI_TARGET_VALUE, !answer && NeedsAsking( commands, true ) );
				if ( guiTargets[i].label.Icmp( "cancel" ) == 0 ) {
					AddPhrase( "no", "Cancel", DO_GUI, "", i, 0.0f, false );
				}
				if ( guiTargets[i].type == GUI_TARGET_LIST ) {
					AddPhrase( "next line", "Next line", DO_GUI, "", i, -1.0f, false );
					AddPhrase( "previous line", "Previous line", DO_GUI, "", i, 1.0f, false );
				}
			}
		}

		for ( int i = 0; i < ownPhrases.Num(); i++ ) {
			AddPhrase( ownPhrases[i].say, ownPhrases[i].command, DO_COMMAND, ownPhrases[i].command, 0, 0.0f, NeedsAsking( ownPhrases[i].command, false ) );
		}
		for ( int i = 0; i < (int)( sizeof( voiceCommands ) / sizeof( voiceCommands[0] ) ); i++ ) {
			const voiceCommand_t &command = voiceCommands[i];
			if ( ( ( command.when & IN_GAME ) && !sessLocal.mapSpawned ) || ( ( command.when & IN_CONSOLE ) && !inConsole )
				|| ( ( command.when & NOT_IN_CONSOLE ) && inConsole ) ) {
				continue;
			}
			AddPhrase( command.say, command.shown, command.what, command.command, command.value, 0.0f, NeedsAsking( command.command, false ) );
		}
		for ( int i = 0; i < (int)( sizeof( voiceSteps ) / sizeof( voiceSteps[0] ) ); i++ ) {
			const idStr say = voiceSteps[i].say;
			AddPhrase( say + " up", say + " up", DO_CVAR, voiceSteps[i].cvar, 0, 1.0f, false );
			AddPhrase( say + " down", say + " down", DO_CVAR, voiceSteps[i].cvar, 0, -1.0f, false );
		}
		AddLevels();
		phrases.Append( levels );
	}

	std::vector<std::string> spoken;
	for ( int i = 0; i < phrases.Num(); i++ ) {
		spoken.push_back( phrases[i].say.c_str() );
	}
	recognizer.SetPhrases( spoken );
}

/*
================
idVoiceControl::FindPhrase

With the talk key the player means the game, so a command with an "um" around it counts. Without it only the exact
words do, somebody may just be talking.
================
*/
const voicePhrase_t *idVoiceControl::FindPhrase( const char *heard, bool talkKeyUsed ) const {
	const idStr spoken = idStr( " " ) + heard + " ";
	const voicePhrase_t *best = NULL;
	for ( int i = 0; i < phrases.Num(); i++ ) {
		if ( phrases[i].say == heard ) {
			return &phrases[i];
		}
		if ( talkKeyUsed && spoken.Find( va( " %s ", phrases[i].say.c_str() ) ) >= 0 && ( best == NULL || phrases[i].say.Length() > best->say.Length() ) ) {
			best = &phrases[i];
		}
	}
	return best;
}

/*
===============================================================================

	WHAT IT DOES

===============================================================================
*/

/*
================
idVoiceControl::Message
================
*/
void idVoiceControl::Message( const idVec4 &color, const char *fmt, ... ) {
	char text[256];
	va_list argptr;
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	message = text;
	messageColor = color;
	messageEnd = Sys_Milliseconds() + MESSAGE_MSEC;
	common->DPrintf( "voice: %s\n", text );
}

/*
================
idVoiceControl::Heard
================
*/
void idVoiceControl::Heard( const voiceHeard_t &heard ) {
	const int now = Sys_Milliseconds();
	const bool talkKeyUsed = talkKey != 0 || talkEnd > now || talkResultEnd > now;
	talkHeard = true;

	// the menu may have changed since the words were spoken
	BuildPhrases();
	const voicePhrase_t *found = FindPhrase( heard.text.c_str(), talkKeyUsed );

	common->DPrintf( "voice: heard \"%s\" (%.2f)\n", heard.text.c_str(), heard.confidence );
	if ( found == NULL ) {
		// people talk to each other, too. Only say something if the game was meant
		if ( talkKeyUsed || tryOut ) {
			Message( colorSpoken, "That was none of the commands" );
			talkEnd = talkEnd != 0 ? now + TAP_LISTEN_MSEC : 0;
		}
		return;
	}

	const voicePhrase_t phrase = *found;	// a copy, doing it changes the list
	talkEnd = 0;
	// the phrase that turned the try-out on also ends it, or a player without a hand free would be stuck
	if ( tryOut && phrase.what != DO_YES && phrase.what != DO_NO && phrase.say != "try it out" ) {
		Message( colorSpoken, "Heard \"%s\"%s", phrase.say.c_str(), phrase.ask ? ", would ask first" : "" );
		return;
	}

	const bool sure = heard.confidence >= voice_minConfidence.GetFloat();
	if ( phrase.what == DO_YES || phrase.what == DO_NO ) {
		if ( sure || phrase.what == DO_NO ) {
			Answer( phrase.what == DO_YES );
		}
		return;
	}
	if ( phrase.ask || !sure ) {
		Ask( phrase, sure );
		return;
	}
	Message( colorSpoken, "%s", phrase.shown.c_str() );
	Execute( phrase );
}

/*
================
idVoiceControl::Ask
================
*/
void idVoiceControl::Ask( const voicePhrase_t &phrase, bool sure ) {
	asked = phrase;
	askSure = sure;
	askEnd = Sys_Milliseconds() + ASK_MSEC;
	message.Clear();
	BuildPhrases();
}

/*
================
idVoiceControl::Answer
================
*/
void idVoiceControl::Answer( bool yes ) {
	askEnd = 0;
	if ( !yes ) {
		Message( colorSpoken, "Cancelled" );
		return;
	}
	if ( asked.what == DO_GUI || asked.what == DO_IMGUI ) {
		// the menu went on while the question stood there: what has this name now?
		const idStr say = asked.say;
		const bool ask = asked.ask;
		BuildPhrases();
		const voicePhrase_t *phrase = FindPhrase( say, false );
		if ( phrase == NULL || ( phrase->ask && !ask ) ) {
			Message( colorSpoken, "That is no longer there" );
			return;
		}
		asked = *phrase;
	}
	const voicePhrase_t phrase = asked;
	Message( colorSpoken, "%s", phrase.shown.c_str() );
	Execute( phrase );
}

/*
================
idVoiceControl::SendKey
================
*/
void idVoiceControl::SendKey( int key ) {
	sysEvent_t event;
	memset( &event, 0, sizeof( event ) );
	event.evType = SE_KEY;
	event.evValue = key;
	event.evValue2 = 1;
	sessLocal.ProcessEvent( &event );
	event.evValue2 = 0;
	sessLocal.ProcessEvent( &event );
}

/*
================
idVoiceControl::StepCVar
================
*/
void idVoiceControl::StepCVar( const char *name, float direction ) {
	idCVar *cvar = cvarSystem->Find( name );
	for ( int i = 0; i < (int)( sizeof( voiceSteps ) / sizeof( voiceSteps[0] ) ) && cvar != NULL; i++ ) {
		if ( idStr::Icmp( voiceSteps[i].cvar, name ) != 0 ) {
			continue;
		}
		undoCVar = name;
		undoValue = cvar->GetString();
		cvar->SetFloat( idMath::ClampFloat( voiceSteps[i].min, voiceSteps[i].max, cvar->GetFloat() + direction * voiceSteps[i].step ) );
		Message( colorSpoken, "%s %.2f", voiceSteps[i].say, cvar->GetFloat() );
		return;
	}
	Message( colorSpoken, "This game has no such setting" );
}

/*
================
idVoiceControl::ExecuteGui

Moves the menu's own cursor there and clicks, so the menu's scripts, sounds and effects run as they do with a mouse.
================
*/
void idVoiceControl::ExecuteGui( const voicePhrase_t &phrase ) {
	idUserInterface *gui = sessLocal.guiActive;
	if ( gui == NULL || phrase.value >= guiTargets.Num() ) {
		return;
	}
	const guiTarget_t target = guiTargets[phrase.value];
	const float slider = idGuiTargets::SliderPosition( target );

	sysEvent_t event;
	memset( &event, 0, sizeof( event ) );
	if ( phrase.step != 0.0f || slider >= 0.0f ) {
		if ( phrase.step == 0.0f ) {
			Message( colorAsk, "Say \"%s up\" or \"%s down\"", phrase.say.c_str(), phrase.say.c_str() );
			return;
		}
		idGuiTargets::Focus( gui, target );
		event.evType = SE_KEY;
		if ( target.type == GUI_TARGET_LIST ) {
			event.evValue = phrase.step > 0.0f ? K_UPARROW : K_DOWNARROW;
		} else {
			event.evValue = phrase.step > 0.0f ? K_RIGHTARROW : K_LEFTARROW;
		}
		// a slider's own steps may be tiny
		for ( int i = 0; i < 50 && sessLocal.guiActive == gui; i++ ) {
			event.evValue2 = 1;
			sessLocal.MenuEvent( &event );
			event.evValue2 = 0;
			sessLocal.MenuEvent( &event );
			if ( slider < 0.0f || idMath::Fabs( idGuiTargets::SliderPosition( target ) - slider ) >= STEP_SHARE - 0.001f ) {
				break;
			}
		}
		return;
	}

	gui->SetCursor( target.x, target.y );
	// one window learns per event that the cursor is over it, from the outermost to the button
	event.evType = SE_MOUSE;
	for ( int i = 0; i < 6 && sessLocal.guiActive == gui; i++ ) {
		sessLocal.MenuEvent( &event );
	}
	event.evType = SE_KEY;
	event.evValue = K_MOUSE1;
	for ( int down = 1; down >= 0 && sessLocal.guiActive == gui; down-- ) {
		event.evValue2 = down;
		sessLocal.MenuEvent( &event );
	}
}

/*
================
idVoiceControl::Execute
================
*/
void idVoiceControl::Execute( const voicePhrase_t &phrase ) {
	switch ( phrase.what ) {
		case DO_NOTHING:
			numbers = true;
			Message( colorAsk, "Several are called that, say a number" );
			break;
		case DO_COMMAND:
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "%s\n", phrase.command.c_str() ) );
			break;
		case DO_KEY:
			if ( phrase.value == K_ESCAPE && SettingsOpen() ) {
				D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
			} else if ( phrase.value != K_ESCAPE || phrase.say != "open menu" || !MenuOpen() ) {
				SendKey( phrase.value );
			}
			break;
		case DO_CONSOLE:
			if ( console->Active() != ( phrase.value != 0 ) ) {
				SendKey( K_CONSOLE );
				if ( console->Active() != ( phrase.value != 0 ) ) {
					Message( colorAsk, "The console is locked (com_allowConsole 0)" );
				}
			}
			break;
		case DO_CVAR:
			StepCVar( phrase.command, phrase.step );
			break;
		case DO_UNDO:
			if ( undoCVar.Length() > 0 ) {
				const idStr now = cvarSystem->GetCVarString( undoCVar );
				cvarSystem->SetCVarString( undoCVar, undoValue );
				Message( colorSpoken, "%s is %s again", undoCVar.c_str(), undoValue.c_str() );
				undoValue = now;
			} else {
				Message( colorSpoken, "Nothing to undo" );
			}
			break;
		case DO_GUI:
			ExecuteGui( phrase );
			break;
#ifndef IMGUI_DISABLE
		case DO_IMGUI:
			if ( phrase.value < imguiTargets.Num() ) {
				const imguiTarget_t &target = imguiTargets[phrase.value];
				if ( !target.slider ) {
					ImGui::ActivateItemByID( target.id );
				} else if ( phrase.step == 0.0f ) {
					Message( colorAsk, "Say \"%s up\" or \"%s down\"", phrase.say.c_str(), phrase.say.c_str() );
				} else {
					sliderId = target.id;
					sliderStep = phrase.step * STEP_SHARE;
				}
			}
			break;
		case DO_IMGUI_SCROLL:
			if ( scrollWindow != NULL ) {
				const float page = scrollWindow->InnerRect.GetHeight() * 0.8f;
				ImGui::SetScrollY( scrollWindow, idMath::ClampFloat( 0.0f, scrollWindow->ScrollMax.y, scrollWindow->Scroll.y + phrase.step * page ) );
			}
			break;
#endif
		case DO_NUMBERS:
			numbers = phrase.value != 0;
			break;
		case DO_HELP:
			help = !help;
			break;
		case DO_SLEEP:
			asleep = true;
			Message( colorSpoken, "Not listening until the talk key is pressed" );
			break;
		default:
			break;
	}
	if ( phrase.what != DO_HELP ) {
		help = false;
	}
	nextPhrases = 0;
}

/*
===============================================================================

	WHEN IT LISTENS

===============================================================================
*/

/*
================
idVoiceControl::BindTalkKey

Finds a free key, so that turning the voice control on is all there is to do. Function keys also work in the menus.
================
*/
void idVoiceControl::BindTalkKey( void ) {
	if ( idKeyInput::NumBinds( TALK_COMMAND ) > 0 ) {
		return;
	}
	static const int keys[] = { K_F11, K_F7, K_F6, K_F4, K_F3, K_F2 };
	for ( int i = 0; i < (int)( sizeof( keys ) / sizeof( keys[0] ) ); i++ ) {
		if ( idKeyInput::GetBinding( keys[i] )[0] == '\0' ) {
			idKeyInput::SetBinding( keys[i], TALK_COMMAND );
			return;
		}
	}
}

/*
================
idVoiceControl::TalkKeyDown
================
*/
void idVoiceControl::TalkKeyDown( void ) {
	if ( voice_mode.GetInteger() == 0 ) {
		common->Printf( "Voice control is off. Turn it on in the F10 menu, page Voice, or with voice_mode 1.\n" );
		return;
	}
	if ( talkKey != 0 && idKeyInput::IsDown( talkKey ) ) {
		return;				// the key repeats while it is held
	}
	const int now = Sys_Milliseconds();
	asleep = false;
	retryTime = 0;
	if ( talkEnd > now ) {
		talkEnd = 0;		// a second tap ends it
		return;
	}
	talkStart = now;
	talkHeard = false;
	talkEnd = now + TAP_LISTEN_MSEC;
	talkKey = 0;
	for ( int i = 1; i < K_LAST_KEY; i++ ) {
		if ( idKeyInput::IsDown( i ) && idStr::Icmp( idKeyInput::GetBinding( i ), TALK_COMMAND ) == 0 ) {
			talkKey = i;
			talkEnd = 0;
		}
	}
}

/*
================
idVoiceControl::KeyEvent

Menus and the console swallow all keys, but this one has to work there too.
================
*/
bool idVoiceControl::KeyEvent( const sysEvent_t *event ) {
	if ( !running || event->evType != SE_KEY || event->evValue2 == 0 ) {
		return false;
	}
	if ( askEnd != 0 && ( event->evValue == K_ENTER || event->evValue == K_KP_ENTER || event->evValue == K_ESCAPE ) ) {
		Answer( event->evValue != K_ESCAPE );
		return true;
	}
	if ( idStr::Icmp( idKeyInput::GetBinding( event->evValue ), TALK_COMMAND ) != 0 ) {
		return false;
	}
	// a letter has to stay a letter where one can type
	if ( ( console->Active() || MenuOpen() ) && idStr::CharIsPrintable( event->evValue ) && event->evValue < 128 ) {
		return false;
	}
	TalkKeyDown();
	return true;
}

/*
================
idVoiceControl::WantsToListen
================
*/
bool idVoiceControl::WantsToListen( int now ) {
	if ( talkKey != 0 && !idKeyInput::IsDown( talkKey ) ) {
		if ( now - talkStart < TAP_MSEC ) {
			talkEnd = now + TAP_LISTEN_MSEC;
		} else {
			talkResultEnd = now + 1000;
		}
		talkKey = 0;
	}
	if ( talkEnd != 0 && talkEnd < now ) {
		talkEnd = 0;
		if ( recognizer.Partial().empty() ) {
			Message( colorSpoken, "Nothing heard" );
		}
	}

	if ( talkResultEnd != 0 && talkResultEnd < now ) {
		talkResultEnd = 0;
		if ( !talkHeard ) {
			Message( colorSpoken, "Nothing heard" );
		}
	}

	// not while the player does something else with the computer
	if ( SDL_GetKeyboardFocus() == NULL ) {
		return false;
	}
	if ( talkKey != 0 || talkEnd != 0 || askEnd != 0 || tryOut ) {
		return true;
	}
	return voice_mode.GetInteger() == 2 && !asleep && !Studio_IsEditing() && ( console->Active() || MenuOpen() || SettingsOpen() );
}

/*
================
idVoiceControl::Restart
================
*/
void idVoiceControl::Restart( void ) {
	idStr folder;
	Sys_GetPath( PATH_EXE, folder );
	folder.StripFilename();
	folder += "/voice";
	recognizer.Start( folder.c_str(), voice_device.GetString() );
	running = true;
	asleep = false;
	levelsKnown = false;
	retryTime = 0;
	voice_mode.ClearModified();
	voice_device.ClearModified();
	LoadOwnPhrases();
	BindTalkKey();
}

/*
================
idVoiceControl::Shutdown
================
*/
void idVoiceControl::Shutdown( void ) {
	recognizer.Stop();
	running = false;
	askEnd = 0;
	talkEnd = 0;
	talkKey = 0;
	numbers = false;
	help = false;
	tryOut = false;
	messageEnd = 0;
	phrases.Clear();
	levels.Clear();
	guiTargets.Clear();
	levelsKnown = false;
}

/*
================
idVoiceControl::Frame
================
*/
void idVoiceControl::Frame( void ) {
	if ( voice_mode.GetInteger() == 0 ) {
		if ( running ) {
			Shutdown();
		}
		return;
	}
	if ( !running || voice_device.IsModified() ) {
		Restart();
	}

	const int now = Sys_Milliseconds();
	const bool stalled = now - lastFrame > STALL_MSEC;
	lastFrame = now;

	if ( tryOut && idLib::frameNumber - tryOutFrame > 2 ) {
		tryOut = false;		// the page is no longer shown
	}
	if ( !console->Active() && !MenuOpen() && !SettingsOpen() ) {
		numbers = false;
	}
	if ( askEnd != 0 && askEnd < now ) {
		askEnd = 0;
		Message( colorSpoken, "No answer, cancelled" );
	}

	bool listen = WantsToListen( now );
	if ( recognizer.State() != VOICE_READY ) {
		return;
	}
	const std::string error = recognizer.Error();
	if ( !error.empty() && retryTime == 0 ) {
		Message( colorAsk, "%s", error.c_str() );
		retryTime = now + RETRY_MSEC;
		talkEnd = 0;
	}
	if ( retryTime > now ) {
		listen = false;
	} else {
		retryTime = 0;
	}

	if ( listen && now >= nextPhrases ) {
		BuildPhrases();
		nextPhrases = now + PHRASES_MSEC;
	}
	recognizer.Listen( listen );

	voiceHeard_t heard;
	while ( recognizer.NextHeard( heard ) ) {
		if ( !stalled ) {
			Heard( heard );
		}
	}
}

/*
===============================================================================

	SCREEN

===============================================================================
*/

/*
================
idVoiceControl::DrawNumbers
================
*/
void idVoiceControl::DrawNumbers( idVoiceCanvas &canvas ) {
	const bool settings = SettingsOpen();
	const int count = settings ? imguiTargets.Num() : guiTargets.Num();
	for ( int i = 0; i < count; i++ ) {
		float x, y;
		if ( settings ) {
			x = imguiTargets[i].left;
			y = imguiTargets[i].y;
		} else {
			x = guiTargets[i].left;
			y = guiTargets[i].y;
			if ( !MenuOpen() ) {
				return;
			}
			idGuiTargets::ToScreen( sessLocal.guiActive, x, y );
		}
		const char *number = va( "%d", i + 1 );
		const float w = strlen( number ) * SMALLCHAR_WIDTH + 4.0f;
		x = Max( x - w, 0.0f );		// beside the text, which has to stay readable
		canvas.Box( x, y - 8.0f, w, SMALLCHAR_HEIGHT, colorNumber );
		canvas.Text( x + 2.0f, y - 8.0f, number, colorWhite );
	}
}

/*
================
idVoiceControl::DrawHelp
================
*/
void idVoiceControl::DrawHelp( idVoiceCanvas &canvas ) {
	const float left = 40.0f, top = 60.0f, width = 560.0f;
	const int rows = 22;
	int count = 0;
	canvas.Box( left, top, width, ( rows + 1 ) * SMALLCHAR_HEIGHT + 8.0f, colorPanel );
	canvas.Text( left + 8.0f, top + 4.0f, MenuOpen() || SettingsOpen() ? "Say the text of a button, or:" : "You can say:", colorAsk );
	for ( int i = 0; i < phrases.Num() && count < rows * 2; i++ ) {
		const voicePhrase_t &phrase = phrases[i];
		if ( phrase.what == DO_GUI || phrase.what == DO_IMGUI || phrase.what == DO_NOTHING || phrase.step < 0.0f ) {
			continue;
		}
		if ( levels.Num() > 0 && phrase.say == levels[0].say ) {
			i = phrases.Num();		// one level stands for the others, which follow it at the end of the list
		}
		const idStr line = phrase.step > 0.0f ? phrase.say + " / down" : phrase.say;
		canvas.Text( left + 8.0f + ( count / rows ) * width * 0.5f, top + 4.0f + ( count % rows + 1 ) * SMALLCHAR_HEIGHT, line.Left( 33 ), colorWhite );
		count++;
	}
}

/*
================
idVoiceControl::DrawTo
================
*/
void idVoiceControl::DrawTo( idVoiceCanvas &canvas ) {
	if ( !running ) {
		return;
	}
	const int now = Sys_Milliseconds();
	const bool listening = recognizer.Hearing();

	if ( listening && numbers && askEnd == 0 ) {
		DrawNumbers( canvas );
	}
	if ( help ) {
		DrawHelp( canvas );
	}

	idStr status;
	if ( listening ) {
		status = recognizer.Silent() ? "Listening, no sound yet" : "Listening";
	} else if ( recognizer.State() == VOICE_LOADING && ( talkEnd != 0 || talkKey != 0 || tryOut ) ) {
		status = "Voice control is loading";
	} else if ( recognizer.State() == VOICE_FAILED && ( talkEnd != 0 || talkKey != 0 || tryOut ) ) {
		status = recognizer.Error().c_str();
	}

	idStr text;
	idVec4 color = colorSpoken;
	if ( askEnd != 0 ) {
		text = va( askSure ? "%s? Say yes or no" : "Did you say \"%s\"? Yes or no", askSure ? asked.shown.c_str() : asked.say.c_str() );
		color = colorAsk;
	} else if ( messageEnd > now ) {
		text = message;
		color = messageColor;
	} else if ( listening ) {
		text = recognizer.Partial().c_str();
		text.Replace( "[unk]", "..." );
	}
	if ( status.Length() == 0 && text.Length() == 0 ) {
		return;
	}

	const int maxChars = SCREEN_WIDTH / SMALLCHAR_WIDTH - 4;
	status = status.Left( maxChars );
	text = text.Left( maxChars );
	const int lines = ( status.Length() > 0 ? 1 : 0 ) + ( text.Length() > 0 ? 1 : 0 );
	const float width = Max( status.Length() + ( listening ? 9 : 0 ), text.Length() ) * SMALLCHAR_WIDTH + 16.0f;
	const float left = ( SCREEN_WIDTH - width ) * 0.5f;
	float y = 4.0f;
	canvas.Box( left, y, width, lines * SMALLCHAR_HEIGHT + 4.0f, colorPanel );
	y += 2.0f;
	if ( status.Length() > 0 ) {
		float x = left + 8.0f;
		if ( listening ) {
			canvas.Box( x, y + 5.0f, 6.0f, 6.0f, colorListening );
			x += 2 * SMALLCHAR_WIDTH;
		}
		canvas.Text( x, y, status, colorWhite );
		if ( listening ) {
			x += ( status.Length() + 1 ) * SMALLCHAR_WIDTH;
			canvas.Box( x, y + 6.0f, 48.0f, 4.0f, colorNumber );
			canvas.Box( x, y + 6.0f, 48.0f * recognizer.Level(), 4.0f, colorSpoken );
		}
		y += SMALLCHAR_HEIGHT;
	}
	if ( text.Length() > 0 ) {
		canvas.Text( left + ( width - text.Length() * SMALLCHAR_WIDTH ) * 0.5f, y, text, color );
	}
}

class idVoiceScreen : public idVoiceCanvas {
public:
	virtual void	Box( float x, float y, float w, float h, const idVec4 &color ) {
		renderSystem->SetColor( color );
		renderSystem->DrawStretchPic( x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, declManager->FindMaterial( "guis/assets/white.tga" ) );
	}
	virtual void	Text( float x, float y, const char *text, const idVec4 &color ) {
		renderSystem->DrawSmallStringExt( idMath::FtoiFast( x ), idMath::FtoiFast( y ), text, color, true,
			declManager->FindMaterial( Com_IsQuake4() ? "fonts/english/bigchars" : "textures/bigchars" ) );
		renderSystem->SetColor( colorWhite );
	}
};

/*
===============================================================================

	THE PLAYER'S OWN PHRASES

===============================================================================
*/

/*
================
idVoiceControl::LoadOwnPhrases
================
*/
void idVoiceControl::LoadOwnPhrases( void ) {
	if ( ownPhrasesLoaded ) {
		return;
	}
	ownPhrasesLoaded = true;
	idLexer lexer( LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
	if ( !lexer.LoadFile( PHRASES_FILE ) ) {
		return;
	}
	idToken token, say, command;
	while ( lexer.ReadToken( &token ) ) {
		if ( token.Icmp( "voicePhrase" ) == 0 && lexer.ReadTokenOnLine( &say ) && lexer.ReadTokenOnLine( &command ) ) {
			ownPhrase_t &phrase = ownPhrases.Alloc();
			phrase.say = say;
			phrase.command = command;
		}
	}
}

/*
================
idVoiceControl::SaveOwnPhrases
================
*/
void idVoiceControl::SaveOwnPhrases( void ) const {
	idFile *file = fileSystem->OpenFileWrite( PHRASES_FILE, "fs_configpath" );
	if ( file == NULL ) {
		common->Warning( "Couldn't write %s", PHRASES_FILE );
		return;
	}
	for ( int i = 0; i < ownPhrases.Num(); i++ ) {
		file->Printf( "voicePhrase \"%s\" \"%s\"\n", ownPhrases[i].say.c_str(), ownPhrases[i].command.c_str() );
	}
	fileSystem->CloseFile( file );
}

/*
================
idVoiceControl::OwnPhrase
================
*/
void idVoiceControl::OwnPhrase( const idCmdArgs &args ) {
	LoadOwnPhrases();
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: voicePhrase \"<words to say>\" \"<console command>\", without a command it is forgotten\n" );
		for ( int i = 0; i < ownPhrases.Num(); i++ ) {
			common->Printf( "\"%s\" = %s\n", ownPhrases[i].say.c_str(), ownPhrases[i].command.c_str() );
		}
		return;
	}

	idStr say = args.Argv( 1 );
	say.ToLower();
	idStr command = args.Argv( 2 );
	command.Replace( "\"", "" );		// would end the string in the file
	for ( int i = ownPhrases.Num() - 1; i >= 0; i-- ) {
		if ( ownPhrases[i].say == say ) {
			ownPhrases.RemoveIndex( i );
		}
	}

	if ( command.Length() > 0 ) {
		// a phrase with a word the model doesn't know would never be heard
		if ( recognizer.State() == VOICE_READY ) {
			const idStr known = Speakable( say );
			if ( known.Length() == 0 ) {
				Message( colorAsk, "These words are not known, try others" );
				common->Printf( "voicePhrase: none of these words is known, try others\n" );
				return;
			}
			if ( known != say ) {
				Message( colorAsk, "Listens for \"%s\"", known.c_str() );
				common->Printf( "voicePhrase: listens for \"%s\"\n", known.c_str() );
				say = known;
			}
		}
		ownPhrase_t &phrase = ownPhrases.Alloc();
		phrase.say = say;
		phrase.command = command;
	}
	SaveOwnPhrases();
}

/*
===============================================================================

	CONSOLE COMMANDS

===============================================================================
*/

/*
================
idVoiceControl::PlayFile

Recognises a sound file as if it had been spoken with the talk key.
================
*/
void idVoiceControl::PlayFile( const char *name ) {
	if ( !running || recognizer.State() != VOICE_READY ) {
		common->Printf( "Voice control is off or not ready.\n" );
		return;
	}
	void *buffer = NULL;
	const int length = fileSystem->ReadFile( name, &buffer );
	const int header = 44;
	if ( buffer == NULL ) {
		common->Printf( "Can't open %s\n", name );
		return;
	}
	const byte *data = (const byte *)buffer;
	if ( length <= header || memcmp( data, "RIFF", 4 ) != 0 || LittleShort( *(const short *)( data + 22 ) ) != 1
		|| LittleInt( *(const int *)( data + 24 ) ) != 16000 || LittleShort( *(const short *)( data + 34 ) ) != 16 ) {
		common->Printf( "%s is no wav file with 16 kHz, 16 bits, one channel\n", name );
	} else {
		std::vector<short> samples( ( length - header ) / 2 );
		memcpy( &samples[0], data + header, samples.size() * 2 );
		BuildPhrases();
		talkResultEnd = Sys_Milliseconds() + 5000;
		recognizer.PlaySamples( samples );
	}
	fileSystem->FreeFile( buffer );
}

/*
================
idVoiceControl::ListPhrases
================
*/
void idVoiceControl::ListPhrases( void ) {
	if ( !running || recognizer.State() != VOICE_READY ) {
		common->Printf( "Voice control is off or not ready. %s\n", recognizer.Error().c_str() );
		return;
	}
	BuildPhrases();
	for ( int i = 0; i < phrases.Num(); i++ ) {
		common->Printf( "%-36s %s%s\n", phrases[i].say.c_str(), phrases[i].shown.c_str(), phrases[i].ask ? " (asks first)" : "" );
	}
	common->Printf( "%d phrases\n", phrases.Num() );
}

static void VoiceTalk_f( const idCmdArgs &args ) {
	voiceControl.TalkKeyDown();
}

static void VoicePhrase_f( const idCmdArgs &args ) {
	voiceControl.OwnPhrase( args );
}

static void VoicePhrases_f( const idCmdArgs &args ) {
	voiceControl.ListPhrases();
}

static void VoiceFile_f( const idCmdArgs &args ) {
	if ( args.Argc() != 2 ) {
		common->Printf( "usage: voiceFile <file.wav>\n" );
		return;
	}
	voiceControl.PlayFile( args.Argv( 1 ) );
}

static void VoiceSettings_f( const idCmdArgs &args ) {
	if ( atoi( args.Argv( 1 ) ) != 0 ) {
		D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
	} else {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Settings );
	}
}

/*
===============================================================================

	F10 MENU

	ImGui has hooks for programs that test a user interface. They report every widget with its name and place, which
	is just what is needed here. They are compiled in by libs/imgui/imconfig.h and asleep while nobody listens.

===============================================================================
*/

#ifndef IMGUI_DISABLE

static ImGuiID	namedId;			// see Voice_NameCombo
static idStr	namedLabel;
static bool		namedSlider;
static ImGuiID	lastItemId;
static ImRect	lastItemRect;
static bool		lastItemUsable;
// tabs are the only ones that give their label before their place
static ImGuiID		tabId;
static const char *	tabLabel;

/*
================
idVoiceControl::AddImGuiItem
================
*/
void idVoiceControl::AddImGuiItem( unsigned int id, const char *label, const ImRect &rect, ImGuiWindow *window, bool slider ) {
	const ImVec2 center = rect.GetCenter();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	if ( id == window->ID || ( window->Flags & ImGuiWindowFlags_Tooltip ) || !window->ClipRect.Contains( center ) || screen.x <= 0.0f || screen.y <= 0.0f ) {
		return;
	}
	if ( window->ScrollMax.y > 0.0f ) {
		scrollWindow = window;
	}
	for ( int i = 0; i < imguiItems.Num(); i++ ) {
		if ( imguiItems[i].id == id ) {
			return;
		}
	}
	imguiTarget_t &target = imguiItems.Alloc();
	target.id = id;
	target.label = label;
	target.left = Max( rect.Min.x, window->ClipRect.Min.x ) * SCREEN_WIDTH / screen.x;
	target.y = center.y * SCREEN_HEIGHT / screen.y;
	target.slider = slider;
	target.popup = ( window->RootWindow->Flags & ImGuiWindowFlags_Popup ) != 0;
}

void ImGuiTestEngineHook_ItemAdd( ImGuiContext *ctx, ImGuiID id, const ImRect &bb, const ImGuiLastItemData *item_data ) {
	lastItemId = id;
	lastItemRect = bb;
	lastItemUsable = id != 0 && ( item_data == NULL || ( item_data->ItemFlags & ImGuiItemFlags_Disabled ) == 0 );
	if ( lastItemUsable && id == namedId ) {
		voiceControl.AddImGuiItem( id, namedLabel, bb, ctx->CurrentWindow, namedSlider );
	}
	if ( lastItemUsable && id == tabId && bb.GetWidth() > 0.0f ) {
		voiceControl.AddImGuiItem( id, tabLabel, bb, ctx->CurrentWindow, false );
	}
	tabId = 0;
}

void ImGuiTestEngineHook_ItemInfo( ImGuiContext *ctx, ImGuiID id, const char *label, ImGuiItemStatusFlags flags ) {
	if ( id == lastItemId && lastItemUsable && label != NULL ) {
		voiceControl.AddImGuiItem( id, label, lastItemRect, ctx->CurrentWindow, false );
	} else if ( label != NULL ) {
		tabId = id;
		tabLabel = label;
	}
}

void ImGuiTestEngineHook_Log( ImGuiContext *ctx, const char *fmt, ... ) {
}

const char *ImGuiTestEngine_FindItemDebugLabel( ImGuiContext *ctx, ImGuiID id ) {
	return NULL;
}

void Voice_NameCombo( const char *label ) {
	namedId = ImGui::GetID( label );
	namedLabel = label;
	namedSlider = false;
}

void Voice_NameSlider( const char *label ) {
	Voice_NameCombo( label );
	namedSlider = true;
}

/*
================
idVoiceControl::TakeSliderStep
================
*/
float idVoiceControl::TakeSliderStep( unsigned int id ) {
	if ( sliderStep == 0.0f || id != sliderId ) {
		return 0.0f;
	}
	const float step = sliderStep;
	sliderStep = 0.0f;
	return step;
}

float Voice_SliderStep( const char *label ) {
	return voiceControl.TakeSliderStep( ImGui::GetID( label ) );
}

class idVoiceImGui : public idVoiceCanvas {
public:
	idVoiceImGui( void ) : list( ImGui::GetForegroundDrawList() ), size( ImGui::GetIO().DisplaySize ) {}
	virtual void	Box( float x, float y, float w, float h, const idVec4 &color ) {
		list->AddRectFilled( ImVec2( x * size.x / SCREEN_WIDTH, y * size.y / SCREEN_HEIGHT ),
			ImVec2( ( x + w ) * size.x / SCREEN_WIDTH, ( y + h ) * size.y / SCREEN_HEIGHT ), ImColor( color.x, color.y, color.z, color.w ) );
	}
	virtual void	Text( float x, float y, const char *text, const idVec4 &color ) {
		list->AddText( ImVec2( x * size.x / SCREEN_WIDTH, y * size.y / SCREEN_HEIGHT ), ImColor( color.x, color.y, color.z, color.w ), text );
	}
private:
	ImDrawList *	list;
	ImVec2			size;
};

/*
================
idVoiceControl::NewImGuiFrame
================
*/
void idVoiceControl::NewImGuiFrame( void ) {
	// an open list or question of ImGui lies over the rest
	bool popup = false;
	for ( int i = 0; i < imguiItems.Num(); i++ ) {
		popup = popup || imguiItems[i].popup;
	}
	imguiTargets.SetNum( 0, false );
	for ( int i = 0; i < imguiItems.Num(); i++ ) {
		if ( imguiItems[i].popup == popup ) {
			imguiTargets.Append( imguiItems[i] );
		}
	}
	imguiItems.SetNum( 0, false );
	scrollWindow = NULL;
	namedId = 0;
	ImGui::GetCurrentContext()->TestEngineHookItems = running && recognizer.Hearing() && SettingsOpen();

	if ( SettingsOpen() ) {
		idVoiceImGui canvas;
		DrawTo( canvas );
	}
}

/*
================
idVoiceControl::DrawSettings
================
*/
void idVoiceControl::DrawSettings( void ) {
	LoadOwnPhrases();

	ImGui::TextWrapped( "Say the text of a menu button, or a command such as \"quick save\". Your voice is understood on this computer: nothing is sent and nothing is saved." );
	ImGui::Spacing();

	int mode = voice_mode.GetInteger();
	Voice_NameCombo( "Voice Control" );
	if ( ImGui::Combo( "Voice Control", &mode, "Off\0With the talk key\0Talk key, and by itself in menus\0" ) ) {
		voice_mode.SetInteger( mode );
	}
	if ( mode == 0 ) {
		return;
	}

	if ( recognizer.State() == VOICE_FAILED ) {
		ImGui::TextColored( ImVec4( 1.0f, 0.6f, 0.3f, 1.0f ), "%s", recognizer.Error().c_str() );
		if ( ImGui::Button( "Try again" ) ) {
			running = false;
		}
		return;
	}

	const char *keys = idKeyInput::KeysFromBinding( TALK_COMMAND );
	ImGui::Text( "Talk key: %s", keys[0] != '\0' ? keys : "none" );
	ImGui::TextDisabled( "Hold it while you speak, or tap it and speak. Change it under Control Bindings, Other." );
	ImGui::SeparatorText( "Microphone" );

	if ( !microphonesListed ) {
		microphonesListed = true;
		microphones.Clear();
		const std::vector<std::string> names = idVoiceRecognizer::Microphones();
		for ( size_t i = 0; i < names.size(); i++ ) {
			microphones.Append( names[i].c_str() );
		}
	}
	const char *device = voice_device.GetString();
	const char *systemDefault = "(System's default microphone)";
	Voice_NameCombo( "Microphone" );
	if ( ImGui::BeginCombo( "Microphone", device[0] != '\0' ? device : systemDefault ) ) {
		if ( ImGui::Selectable( systemDefault, device[0] == '\0' ) ) {
			voice_device.SetString( "" );
		}
		for ( int i = 0; i < microphones.Num(); i++ ) {
			ImGui::PushID( i );
			if ( ImGui::Selectable( microphones[i], idStr::Cmp( microphones[i], device ) == 0 ) ) {
				voice_device.SetString( microphones[i] );
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	if ( ImGui::Button( "Look for microphones again" ) ) {
		microphonesListed = false;
	}

	const bool wasTrying = tryOut;
	ImGui::Checkbox( "Try it out", &tryOut );
	ImGui::SameLine();
	ImGui::TextDisabled( "Shows what it hears, without doing it. Say \"try it out\" again to end it" );
	if ( tryOut ) {
		if ( !wasTrying ) {
			retryTime = 0;
		}
		tryOutFrame = idLib::frameNumber;
		ImGui::ProgressBar( recognizer.Level(), ImVec2( ImGui::GetFontSize() * 20.0f, 0.0f ), "" );
		if ( recognizer.Silent() ) {
			ImGui::TextWrapped( "The microphone sends no sound at all. Is it muted? Windows can also forbid it: Settings, Privacy, Microphone, allow desktop apps." );
		} else if ( messageEnd > Sys_Milliseconds() ) {
			ImGui::TextUnformatted( message );
		} else {
			ImGui::TextUnformatted( recognizer.State() == VOICE_LOADING ? "Loading..." : "Say \"quick save\", for example" );
		}
	}

	ImGui::SeparatorText( "What You Can Say" );
	ImGui::TextWrapped( "The text of anything you can click in a menu. For sliders and choices add \"up\" or \"down\". \"Show numbers\" gives everything a number to say. "
		"What loses progress or settings asks first." );
	if ( ImGui::BeginTable( "voicecommands", 2, ImGuiTableFlags_RowBg ) ) {
		for ( int i = 0; i < (int)( sizeof( voiceCommands ) / sizeof( voiceCommands[0] ) ); i++ ) {
			ImGui::TableNextColumn();
			ImGui::TextUnformatted( voiceCommands[i].say );
			ImGui::TableNextColumn();
			ImGui::TextUnformatted( voiceCommands[i].shown );
		}
		for ( int i = 0; i < (int)( sizeof( voiceSteps ) / sizeof( voiceSteps[0] ) ); i++ ) {
			ImGui::TableNextColumn();
			ImGui::Text( "%s up, %s down", voiceSteps[i].say, voiceSteps[i].say );
			ImGui::TableNextColumn();
			ImGui::TextUnformatted( voiceSteps[i].cvar );
		}
		ImGui::TableNextColumn();
		ImGui::TextUnformatted( "load level mars city" );
		ImGui::TableNextColumn();
		ImGui::TextUnformatted( "Load a level by its name" );
		ImGui::EndTable();
	}

	ImGui::SeparatorText( "Your Own Phrases" );
	for ( int i = 0; i < ownPhrases.Num(); i++ ) {
		ImGui::PushID( i );
		const bool remove = ImGui::Button( "Remove" );
		ImGui::SameLine();
		ImGui::Text( "%s = %s", ownPhrases[i].say.c_str(), ownPhrases[i].command.c_str() );
		ImGui::PopID();
		if ( remove ) {
			ownPhrases.RemoveIndex( i );
			SaveOwnPhrases();
			break;
		}
	}
	ImGui::InputText( "Words to say", newSay, sizeof( newSay ) );
	ImGui::InputText( "Console command", newCommand, sizeof( newCommand ) );
	if ( ImGui::Button( "Add phrase" ) && newSay[0] != '\0' && newCommand[0] != '\0' ) {
		idCmdArgs args;
		args.AppendArg( "voicePhrase" );
		args.AppendArg( newSay );
		args.AppendArg( newCommand );
		OwnPhrase( args );
		newSay[0] = newCommand[0] = '\0';
	}
}

void Voice_ImGuiFrame( void ) {
	voiceControl.NewImGuiFrame();
}

void Voice_DrawSettings( void ) {
	voiceControl.DrawSettings();
}

#endif

/*
===============================================================================

	FOR THE REST OF THE ENGINE

===============================================================================
*/

void Voice_Init( void ) {
	cmdSystem->AddCommand( TALK_COMMAND, VoiceTalk_f, CMD_FL_SYSTEM, "listens for a spoken command, for a key binding" );
	cmdSystem->AddCommand( "voicePhrase", VoicePhrase_f, CMD_FL_SYSTEM, "makes the voice control run a console command at your own words" );
	cmdSystem->AddCommand( "voicePhrases", VoicePhrases_f, CMD_FL_SYSTEM, "lists what the voice control understands at the moment" );
	cmdSystem->AddCommand( "voiceFile", VoiceFile_f, CMD_FL_SYSTEM, "recognises a wav file as if it had been spoken" );
	cmdSystem->AddCommand( "voiceSettings", VoiceSettings_f, CMD_FL_SYSTEM, "1 opens the settings menu, 0 closes it" );
}

void Voice_Shutdown( void ) {
	voiceControl.Shutdown();
}

void Voice_Frame( void ) {
	voiceControl.Frame();
}

void Voice_Draw( void ) {
	// the F10 menu covers the screen, see Voice_ImGuiFrame
	if ( voice_mode.GetInteger() == 0 || ( D3::ImGuiHooks::GetOpenWindowsMask() & D3::ImGuiHooks::D3_ImGuiWin_Settings ) != 0 ) {
		return;
	}
	idVoiceScreen canvas;
	voiceControl.DrawTo( canvas );
}

bool Voice_KeyEvent( const sysEvent_t *event ) {
	return voiceControl.KeyEvent( event );
}
