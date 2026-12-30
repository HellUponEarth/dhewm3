/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#ifndef __PLAYBOT_H__
#define __PLAYBOT_H__

class idAI;
class idPlayer;
class idUserInterface;

/*
	Plays a level from start to exit instead of the player (g_playBot 1), to find crashes and dead ends.

	It only uses the controls a player has: it walks, looks, clicks and shoots. Where it can't go on, it writes down
	where and why, saves the game there, then opens the way by force so that the rest of the level is tested as well.
	Everything it has to say starts with PLAYBOT in the console; tools/playtest turns that into a report.
	docs/PlaytestBot.md explains the whole thing.

	The bot's memory isn't part of a savegame. After loading one it starts to look around afresh.
*/
class idPlayBot {
public:
	static void				Think( idPlayer *player );					// replaces the player's usercmd for this tic
	static void				SessionCommand( const char *command );		// the game is about to leave the level

private:
	friend class idPlayBotLocal;

	static idUserInterface *FocusedScreen( const idPlayer *player );
	static idAI *			FocusedCharacter( const idPlayer *player );
	static bool				MayShoot( const idPlayer *player );
};

#endif /* !__PLAYBOT_H__ */
