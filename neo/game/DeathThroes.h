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

#ifndef __GAME_DEATHTHROES_H__
#define __GAME_DEATHTHROES_H__

// Slow deaths, and bodies that are not as dead as they look.
//
// - An enemy that is killed can take a few seconds to die on the floor: hands and feet twitch, the chest still heaves,
//   and some reach for the player who stands close by. g_slowDeath, g_slowDeathTime
// - Rarely a body has one spasm as the player walks past, and lies as it did before. g_corpseTwitch
// - About once per hour of play a body near the player jerks up at them with a scream, does no harm, and drops dead
//   again. g_corpseScare
//
// All of it pushes the bodies of the ragdoll, on top of its normal physics, so it needs no animations. Nothing of it is
// saved: a loaded game has bodies that lie still. The time to the next scare is in a cvar, not in the savegame, so that
// loading again doesn't bring the same scare back. Single player only.
//
// Everything runs from idGameLocal::RunFrame. The file is the same in game and d3xp.
class idDeathThroes {
public:
						idDeathThroes( void ) : nextLook( 0 ), playedMsec( 0 ), directed( false ) {}

	void				Clear( void );
	// the ragdoll of this monster has just started
	void				Killed( idAI *body, int location );
	void				Think( void );
	// For whoever decides when to frighten the player: this body does it now, or it is not able to and the answer is
	// false. A scare needs a body at rest, still in one piece, 75 to 135 units away on the same floor, with room above.
	// It does not ask whether there is a fight or whether the player looks.
	bool				ScareNow( idAI *body );
	bool				TwitchNow( idAI *body );
	// the same for whichever body near the player can do it and is in view. False and cheap if there is none.
	bool				Lurch( idPlayer *player );
	// average hours of play between two scares, 0 = the player wants none
	float				LurchHours( void ) const;
	// it is in its throes right now
	bool				IsMoving( const idEntity *ent ) const;
	// true: the calls above decide when a body jerks up at the player (idHorrorDirector). The small spasms go on
	void				SetDirected( bool on ) { directed = on; }
	// for tests: "die", "twitch" or "scare", on the closest body that can do it. False if there is none.
	bool				Test( const char *what );

private:
	enum { LEFT, RIGHT, SIDES };
	enum kind_t { DYING, TWITCH, SCARE };

	// numbers of the ragdoll bodies, -1 = gone, or this monster has none
	struct limbs_t {
		int				hips, chest, head;
		int				upperArm[SIDES], hand[SIDES], foot[SIDES];
	};
	// a body of the ragdoll that is pulled at this speed until endTime
	struct jerk_t {
		int				num;
		int				endTime;
		idVec3			velocity;
	};
	enum { MAX_JERKS = 8 };
	struct throes_t {
		idEntityPtr<idAI>	body;
		kind_t			kind;
		int				startTime, endTime;
		int				nextTwitch;
		int				reachSide;		// this hand reaches for the player, -1 = none does
		bool			gasped;
		idVec3			base;			// hips when it began
		idVec3			way;			// level, towards the player
		float			reach;			// how far it may come
		jerk_t			jerks[MAX_JERKS];
	};

	idList<throes_t>	throes;
	int					nextLook;
	int					playedMsec;		// not yet in the cvar
	bool				directed;		// stays when a level is cleared

	bool				FindLimbs( idAI *body, limbs_t &limbs ) const;
	bool				Resting( idAI *body ) const;
	bool				Seen( idPlayer *player, idAI *body, float minDot ) const;
	throes_t &			Start( idAI *body, kind_t kind, int msec );
	void				Jerk( throes_t &t, idAI *body, int num, float speed );
	void				Pull( throes_t &t, idAI *body );
	void				Look( idPlayer *player );
	bool				Dying( throes_t &t, idAI *body, idPlayer *player );
	void				Twitch( throes_t &t, idAI *body );
	void				Scare( throes_t &t, idAI *body );
	static void			Eyes( idAI *body, bool lit );
	// the voices
	static void			Gasp( idAI *body );
	static void			Scream( idAI *body );
};

extern idDeathThroes	deathThroes;

#endif /* !__GAME_DEATHTHROES_H__ */
