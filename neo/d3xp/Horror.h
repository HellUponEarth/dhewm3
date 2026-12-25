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

// Code Modification - Horror Director: Whole file is new.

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

	Single player only. Nothing is saved: the lamps burn normally after loading,
	so savegames keep their format.

===============================================================================
*/

class idLight;

class idHorrorDirector {
public:
							idHorrorDirector( void );

	void					Clear( void );				// new map, loaded game
	void					RunFrame( idPlayer *player );
	void					TestLamp( void ) { testLamp = true; }	// "testLampFailure": with the next frame

private:
	enum					{ MAX_LAMPS = 2, MAX_BEATS = 24 };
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
};

extern idHorrorDirector		horrorDirector;

// End of Code Modification - Horror Director

#endif /* !__GAME_HORROR_H__ */
