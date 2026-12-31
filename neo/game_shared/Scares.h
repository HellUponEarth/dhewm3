/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_SCARES_H__
#define __GAME_SCARES_H__

// The scares that idHorrorDirector (Horror.h) can choose from.
//
// The director decides when: never near a fight, rarely, not the same one twice. A scare only knows how: Start() says
// whether it fits right here and now, Run() plays it tic by tic.
//
// To add one: derive a class from idScare in Scares.cpp and put it into the list at the end of that file. It gets its
// place in the director's plan, its switch in the test command "scare" and its memory between games from there.
//
// A scare isn't saved. What a savegame made in the middle of one leaves behind, idFigure::LevelStart removes. Only one
// that lasts for minutes goes on after loading (Resume).
// The file is the same in game and d3xp.
class idAI;
class idPlayer;

/*
===============================================================================

	idScare

	One kind of scare. To add one, derive from this and list it in Scares.cpp.

===============================================================================
*/

class idScare {
public:
	virtual					~idScare( void ) {}

	virtual const char *	Name( void ) const = 0;
	// 0 = the player has switched it off, otherwise how readily the director takes it
	virtual float			Weight( void ) const = 0;
	// minutes of play before it may come again
	virtual float			Rest( void ) const = 0;

	// needs something that is there only now and then, so it goes first whenever its moment comes
	virtual bool			First( void ) const { return false; }
	virtual void			LevelStart( void ) {}		// load sounds here
	virtual void			Watch( idPlayer *player ) {}	// twice a second during quiet and loud moments alike
	// asked twice a second while the director wants this one; false = it can't happen here
	virtual bool			Start( idPlayer *player ) = 0;
	// a game was loaded that was saved in the middle of this one; true = it goes on
	virtual bool			Resume( idPlayer *player ) { return false; }
	// every tic; false = over
	virtual bool			Run( idPlayer *player ) = 0;
	virtual bool			EndsInFight( void ) const { return true; }
	// at once, because of a fight, a cutscene or the end of the level
	virtual void			Stop( void ) = 0;
	// true if the player never got to see it, so that the next one needn't wait long
	virtual bool			Missed( void ) const { return false; }
	virtual void			PlayerStepped( idPlayer *player, const idSoundShader *sound ) {}
	// for the test command, NULL or a word like the name of an ending
	virtual void			Choose( const char *how ) {}
};

const int					NUM_SCARES = 6;
extern idScare * const		scares[NUM_SCARES];

/*
===============================================================================

	idFigure

	Somebody who shouldn't be there: a monster of the kinds that the level has anyway, so nothing is loaded. Until
	Release() it is on the player's side, so it stands still and does nothing, and it makes no sound.

===============================================================================
*/

class idFigure {
public:
							idFigure( void );

	enum how_t {
		GHOST,				// nothing touches it and it touches nothing
		MIRRORED,			// a ghost that only shows in mirrors and windows
		MONSTER				// solid, and becomes a normal monster with Release()
	};
	// invisible until Show(), a new monster needs a few tics to find its pose
	bool					Appear( const idVec3 &spot, float yaw, how_t how );
	void					Show( bool on );
	void					Move( const idVec3 &spot, float yaw );
	void					RunFrame( void );
	void					Vanish( void );
	void					Release( idPlayer *player );	// it wakes up and attacks
	idAI *					Get( void ) const { return body.GetEntity(); }

	static bool				Available( void ) { return kinds.Num() > 0; }	// has the level a kind that can be one?
	static void				LevelStart( idPlayer *player );
	// puts spot on the floor; false if a monster doesn't fit there
	static bool				Room( idVec3 &spot, const idEntity *ignore );
	static bool				IsFigure( const idEntity *ent ) { return ent->spawnArgs.FindKey( "horror_figure" ) != NULL; }

private:
	idEntityPtr<idAI>		body;
	how_t					how;
	bool					shown;
	int						lightHandle;		// lights a mirrored figure, in the mirror only
	static idStrList		kinds;

	static void				Wake( idAI *ai, idPlayer *player );
};

#endif /* !__GAME_SCARES_H__ */
