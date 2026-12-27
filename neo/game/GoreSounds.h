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
#ifndef __GAME_GORESOUNDS_H__
#define __GAME_GORESOUNDS_H__

// What gore sounds like: flesh that tears, bones that break, guts that slip out, blood that drips, a body that drags
// itself along, and the last breaths of a dying one, through a throat full of blood.
//
// Whatever does something to a body calls Play() with the place where it happens. The sounds themselves are the sound
// shaders d3r_gore_* of the gore sound pack ( tools/d3r/goresounds.py ); to change what is heard, or how loud and how
// far, change those. Without the pack, with g_goreSounds 0 or in multiplayer nothing plays, and Play() returns false,
// so that a caller can fall back to the stock sound.
//
// A burst body does twenty things in the same tic. Each kind of sound therefore has a shortest pause and a limit on how
// many can be heard at once, see kinds[] in GoreSounds.cpp.
//
// Nothing is saved: a loaded game is quiet until the next thing happens. The file is the same in game and d3xp.
class idAI;

typedef enum {
	GORE_CUT,			// a blade goes in, a small piece comes off
	GORE_TEAR,			// flesh is ripped out
	GORE_BONE,			// a bone breaks
	GORE_BURST,			// a body, or a part of it, is blown to pieces
	GORE_GUTS,			// something long and wet slips out
	GORE_SPLAT,			// a piece lands
	GORE_DRAG,			// a crawling body pulls itself along
	GORE_DRIP,			// blood lands on something hard
	GORE_DRIP_METAL,
	GORE_NUM_SOUNDS
} goreSound_t;

class idGoreSounds {
public:
						idGoreSounds( void );

	// map start / shutdown
	void				Clear( void );
	// once per game frame
	void				Think( void );

	// false if there is no such sound to play; true also if it was left out because there are enough of them
	bool				Play( goreSound_t kind, const idVec3 &origin );
	// blood landed here: what it sounds like depends on the surface
	void				Drip( const idVec3 &origin, const idVec3 &normal );
	// a monster has just died; it may take a while until the body knows. deathSound is the length of its death cry.
	void				Dying( idAI *body, int deathSound );
	// from the mouth of a body, and moving with it. False if there is no such sound.
	bool				Scream( idEntity *body );
	bool				Gasp( idEntity *body );

private:
	struct gurgle_t {
		idEntityPtr<idEntity> body;
		int				startTime;
		int				endTime;		// 0 = waits for the death cry to end
	};

	idRandom			rnd;			// never gameLocal.random, that would change the game
	int					nextTime[GORE_NUM_SOUNDS];
	idList<int>			playing[GORE_NUM_SOUNDS];	// when each one ends
	idList<gurgle_t>	gurgles;
	int					nextGurgle;		// msec, not before

	static bool			Enabled( void );
	static bool			CanBreathe( idEntity *body );
	static int			Voice( idEntity *body, const char *shaderName, int channel );
};

extern idGoreSounds		goreSounds;

#endif /* !__GAME_GORESOUNDS_H__ */
