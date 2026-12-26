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
#ifndef __GAME_WOUNDREACT_H__
#define __GAME_WOUNDREACT_H__

// Monsters react to what happens to their body, while they are alive.
//
// - A hard hit, a lost arm or an open belly makes the monster press a free hand on that spot. The arm is posed with
//   two bone inverse kinematics on top of whatever animation plays, and lets go for attacks.
// - A leg that was hurt gives way when weight comes on it: idIK_Walk drops the hips, the monster gets slower.
// - A monster that loses a leg falls over and goes on crawling, as long as it has an arm to pull itself along with.
//   The scripts don't know: they play their walk and attack animations, and the pose is bent to the ground here. The
//   hands stay where they were planted while the body moves past them.
//
// The scripts, animations and savegames of the game are untouched. What a savegame needs is there already: the parts
// that came off are in the monster's spawnArgs ( idTearManager::IsCutOff, CRAWL_KEY ), so Init() finds out that a
// loaded monster has to crawl. A monster nobody hurt only costs one test per tic.
//
// A def opts out with "wound_react" "0" or "crawl" "0". The file is the same in game and d3xp.
class idAI;

class idWoundReact {
public:
						idWoundReact( void );

	// after spawning, and after loading a game
	void				Init( idAI *owner );

	// the monster survived damage; location is the joint that was hit
	void				Hit( const idVec3 &dir, int damage, int location );
	// where exactly, in the space of the joint; follows Hit() in the same tic
	void				WoundAt( jointHandle_t joint, const idVec3 &localOrigin );
	// joint and everything beyond it came off
	void				PartLost( jointHandle_t joint, const idVec3 &dir );
	void				GutsOut( jointHandle_t joint );
	// the cut or the lost leg it survived; atOnce = it lies on the ground already
	void				StartCrawl( bool atOnce );

	// true if losing this joint and what is beyond it leaves the monster crawling instead of killing it
	bool				SurvivesLoss( jointHandle_t joint );
	// the same for any cut: lost[joint] is set for every joint of the skeleton that would go. The half with the head
	// and an arm can live on, for as long as its blood lasts. Asked again it says the same.
	bool				SurvivesCut( const byte *lost );
	// where the guts hang out of the half that lives on, INVALID_JOINT if it keeps a leg
	jointHandle_t		Belly( const byte *lost ) const;
	bool				IsCrawling( void ) const { return crawling; }
	// names: "uparm shoulder", the first one the skeleton has; side "L", "R" or ""
	static jointHandle_t	FindJoint( const idAnimator &animator, const char *side, const char *names );
	// the joint an attack animation throws its missile from is gone
	bool				CantThrow( const idAnim *anim ) const;

	// slows down the movement of this tic
	void				Move( idVec3 &delta );
	// poses the joints, after everything else that turns joints has done so
	void				Update( void );
	// the ragdoll takes over
	void				Clear( void );

private:
	enum { LEFT, RIGHT, SIDES };
	enum { HOLD_NOTHING, HOLD_WOUND, HOLD_STUMP, HOLD_GUTS };

	// upper arm, forearm and hand, or thigh, shin and foot
	struct limb_t {
		jointHandle_t	upper, lower, end;
		bool			Found( void ) const { return upper != INVALID_JOINT && lower != INVALID_JOINT && end != INVALID_JOINT; }
	};
	struct hand_t {
		int				holds;			// the higher the more urgent
		jointHandle_t	joint;			// the hand is held to this spot of the body
		idVec3			localOrigin;
		int				endTime;
		float			weight;			// 0 = as animated, 1 = on the wound
		idVec3			target;			// model space, follows the wound a little late
		bool			posed;
	};

	idAI *				owner;
	bool				enabled;
	limb_t				arms[SIDES];
	limb_t				legs[SIDES];
	jointHandle_t		root, spine, head;
	hand_t				hands[SIDES];

	float				hurt;			// damage of the last moments
	int					hurtTime;
	int					nextHoldTime;
	float				toughness;		// 0..1, the luck of this monster when it is cut in two
	int					hitTime;		// tic in which a hit was hard enough to hold the wound
	float				legDamage[SIDES];	// share of the full health

	bool				crawling;
	float				fall;			// 0 = still up, 1 = on the ground
	float				raise;			// 1 = chest lifted for an attack
	float				phase;			// of the arms, 0..1
	float				floorFront, floorBack;	// height of the floor, model space
	float				stroke;			// how far one hand pulls the body along
	float				turned;			// yaw of the last tic

	struct { jointHandle_t joint; idMat3 axis; } turns[SIDES * 5];
	int					numTurns;

	bool				Below( jointHandle_t joint, jointHandle_t ancestor ) const;
	bool				HasArm( int side ) const;
	bool				Busy( int side ) const;
	bool				Attacking( void ) const;
	float				FullHealth( void ) const;
	void				Joint( jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const;
	void				Hold( jointHandle_t joint, const idVec3 &localOrigin, int what, int msec, int notSide = SIDES );
	void				PoseHands( float dt );
	void				PoseCrawl( float dt );
	void				PoseLeg( int side, float weight );
	void				Reach( const limb_t &limb, const idVec3 &target, const idVec3 &pole, float weight );
	idMat3				LookRotation( jointHandle_t joint ) const;
	void				Turn( jointHandle_t joint, const idMat3 &axis );
	void				SetTurns( void );
};

#endif /* !__GAME_WOUNDREACT_H__ */
