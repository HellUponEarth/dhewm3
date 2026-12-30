// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __GAME_NETSMOOTH_H__
#define __GAME_NETSMOOTH_H__

/*
===============================================================================

	Smooth movement of what other computers control, and fair shots at it.

	A client is ahead of the newest it knows about the others, so id's code
	guesses where they are and corrects the guess with every snapshot. That shows
	as jerks. Here they are drawn a little in the past instead, between places
	that are known:

	idNetTrack		where one thing was, and where to draw it
	idNetView		how far in the past, just enough for this connection
	idNetRewind		the server tests a bullet against where the shooter saw the
					others, so nobody has to aim ahead because of the delay

	To smooth something else: give it an idNetTrack, Add its place in
	ReadFromSnapshot and after each predicted step, and draw it at Draw.
	si_rewind 0 on the server or net_clientInterpolate 0 = id's smoothing.

===============================================================================
*/

typedef struct netPlace_s {
	int						time;
	bool					known;			// false: only guessed by the prediction
	int						carrier;		// entity number of the lift it stands on, or ENTITYNUM_NONE
	idVec3					origin;			// relative to the lift if there is one
	idAngles				angles;
} netPlace_t;

class idNetTrack {
public:
							idNetTrack( void );

	void					Clear( void );
							// a place later than the ones after it replaces them: the prediction starts again at every snapshot
	void					Add( int time, bool known, const idVec3 &origin, const idAngles &angles, const idEntity *carrier );
							// where it was, false if nothing is known
	bool					Get( int time, idVec3 &origin, idAngles &angles ) const;
							// call for each new frame. Corrects guesses that were wrong without a jerk
	bool					Draw( int time );
	const idVec3 &			GetDrawOrigin( void ) const { return drawOrigin; }
	const idAngles &		GetDrawAngles( void ) const { return drawAngles; }
	int						GetKnownTime( void ) const { return knownTime; }

private:
	static const int		MAX_PLACES = 64;	// about a second

	netPlace_t				places[MAX_PLACES];	// oldest first
	int						numPlaces;
	int						knownTime;			// of the newest known place
	int						drawTime;			// -1 = not drawn yet
	idVec3					drawOrigin;
	idAngles				drawAngles;
	idVec3					originError;		// what is left of a wrong guess
	idAngles				anglesError;

	void					Resolve( const netPlace_t &place, idVec3 &origin ) const;
};

class idNetView {
public:
							idNetView( void );

	void					Clear( void );
							// false: id's smoothing is used
	bool					IsActive( void ) const;
							// how old the newest known place of something is that is drawn in this frame
	void					Observe( int age );
							// after each new frame of the client
	void					Think( void );
	int						GetDelay( void ) const { return delay; }

private:
	static const int		MAX_AGES = 128;		// frames, about two seconds

	int						ages[MAX_AGES];
	int						numAges;			// all frames so far
	int						frameAge;			// the oldest of this frame, -1 = none
	int						delay;				// msec
	int						sentDelay;			// what the server knows
	int						sentTime;
};

class idNetRewind {
public:
							// the server, after each frame
	static void				Record( void );
							// puts the bodies of the other players where the shooter saw them at that time. Always followed by End
	static void				Begin( const idEntity *shooter, int time );
	static void				End( void );
							// a client says how far in the past it draws the others
	static void				ReadViewDelay( int clientNum, const idBitMsg &msg );
};

extern idNetView			netView;

#endif /* !__GAME_NETSMOOTH_H__ */
