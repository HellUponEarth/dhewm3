/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#ifndef __GAME_HORROR_H__
#define __GAME_HORROR_H__

/*
===============================================================================

	idHorrorDirector

	Keeps the player uneasy, with nothing but what is already in the level:

	- lamps buzz, dip and die for a few seconds just before a monster that the
	  player hasn't met yet, when nothing has happened for too long, and more
	  readily in dead ends. Never more than two at a time, never the last lamp
	  around, never one that a script or trigger controls
	- r_vkFear follows how badly the player is hurt and how close the nearest
	  attacker is; the renderer drains the colours and closes the edges with it
	- scares (Scares.h), minutes apart. tension follows the fights; only when it
	  has gone for a while may a scare start. The director picks one that the
	  player hasn't had for long, waits a few minutes for a place where it works,
	  and picks another if there is none

	Single player only. Nothing is saved: the lamps burn normally after loading,
	so savegames keep their format. When the scares were is kept in a cvar
	(g_scareClock), counted in minutes of play, so that loading a savegame can't
	bring back one that has been.

===============================================================================
*/

#include "Scares.h"

class idLight;

class idHorrorDirector {
public:
							idHorrorDirector( void );

	void					Clear( void );				// new map, loaded game
	void					RunFrame( idPlayer *player );
	void					TestLamp( void ) { testLamp = true; }	// "testLampFailure": with the next frame
	void					TestScare( const char *name, const char *how );	// "scare": as soon as it can happen here
	void					PrintState( void ) const;

	void					PlayerStepped( idPlayer *player, const idSoundShader *sound );
	// the light of the lamps that reaches a point, about 0..1 per lamp; without the player's flashlight
	static float			LightAt( const idVec3 &point );

private:
	enum					{ MAX_LAMPS = 2 };
	struct failingLamp_t {
		idEntityPtr<idLight>	light;
		int						start, dieTime, wakeTime, end;	// buzz | dark | stutter | over
		int						nextChange;
		float					level;
	};
	failingLamp_t			lamps[ MAX_LAMPS ];
	int						nextCheck;
	int						nextFailure;				// not before
	int						lastDanger;					// last time an attacker or damage was around
	int						lastHealth;
	float					threat;						// 0..1, wanted
	float					fear;						// 0..1, shown
	float					sentFear;
	bool					sentCutscene;
	bool					testLamp;

	void					UpdateLamps( void );
	bool					StartFailure( idPlayer *player );
	bool					IsDeadEnd( idPlayer *player ) const;
	void					UpdateFear( idPlayer *player );

	// scares
	enum					{ NOT_ALONE = 1, BOSS = 2 };
	bool					begun;						// the first frame of the level is over
	bool					allowed;					// on this level
	bool					peace;						// nothing has gone wrong on the base yet
	int						peaceEnd;					// when that was seen to happen, 0 = not in this session
	float					sentPeace;
	int						company;					// NOT_ALONE, BOSS
	bool					fighting;					// an attacker is near
	float					tension;					// 0..2, rises in a fight, falls afterwards
	int						levelStart;
	int						nextScareCheck;
	int						nextPeaceCheck;
	int						running;					// index into scares, -1 = none
	bool					switchedOn;					// it was when the running one began ( the test command starts any )
	int						wanted;						// the one that waits for its moment, -1 = none
	float					giveUp;						// minute in which another one is tried
	int						test;						// index, -1 = none

	// g_scareClock, minutes of play
	double					now;
	float					due;
	float					last[ NUM_SCARES ];
	float					written;

	void					Begin( idPlayer *player );
	bool					IsPeace( void ) const;
	void					WatchPeace( void );
	void					UpdatePeaceLight( void );
	void					ReadClock( void );
	void					WriteClock( void );
	void					UpdateTension( idPlayer *player );
	bool					IsQuiet( idPlayer *player ) const;
	float					Readiness( int scare ) const;
	int						PickScare( void ) const;
	void					Started( int scare );
	static bool				IsOn( int scare );
	void					Plan( bool missed );
	void					Direct( idPlayer *player );
};

extern idHorrorDirector		horrorDirector;

#endif /* !__GAME_HORROR_H__ */
