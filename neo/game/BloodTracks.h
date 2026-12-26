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

#ifndef __GAME_BLOODTRACKS_H__
#define __GAME_BLOODTRACKS_H__

#include "Gore.h"

// Blood that is carried around: foot prints, smears, and splashes on the player's gun.
//
// - The floor. Every stain the 3D blood leaves on a floor is noted here ( AddBlood ), so BloodAt() can tell how bloody
//   a spot is without asking the renderer. The blood the mappers put into the levels isn't known here.
// - Prints. Feet that step into blood get wet, and leave prints that get weaker with every step until they are dry.
//   The player steps by the distance covered, monsters when one of their feet comes down ( the ik_foot joints ).
// - Smears. Whatever drags itself along the floor says where it touches it: Drag(). It draws a new piece when it has
//   moved far enough, and pieces overlap so that they look like one.
// - The gun. Blood that bursts out of a body close to the player splashes onto the gun and the hands. Each splash hangs
//   on a joint of its gun, so it is still there when that gun is taken out again, until it has dried.
//
// Prints and smears are ordinary decals: one record each for the graphics card, limited together with all others by
// r_decalVolumesMax. The pictures and materials come from tools/d3r/tracks.py ( zz_d3remaster_tracks.pk4 ); without that
// pack nothing here does anything.
//
// Purely visual: it has random numbers of its own, isn't saved, and is cleared on map change, like the rest of the gore.
class idActor;
class idWeapon;

class idBloodTracks {
public:
						idBloodTracks( void );

	void				Clear( void );
	// while a level loads ( idGoreManager::Precache )
	void				Precache( bloodKind_t kind ) const;
	// once per game frame, after everything has moved ( idGoreManager::Think )
	void				Think( void );

	// there is blood on the floor now ( idGoreManager::FluidStain )
	void				AddBlood( const idVec3 &pos, float radius, float strength, bloodKind_t kind );
	// how much of it a foot of this radius would step into, 0..1
	float				BloodAt( const idVec3 &pos, float radius, bloodKind_t &kind ) const;

	// Something drags along the floor. Call it whenever the thing moves, for every spot that touches the floor: part tells
	// them apart. point may be 10 units above the floor. bleeds: it leaves blood of its own; otherwise it only spreads
	// what it was dragged through. Works at any speed, also for a whole way at once; after a jump of more than 60 units a
	// new smear begins.
	void				Drag( const idEntity *ent, int part, const idVec3 &point, float width, bool bleeds );

	// blood bursts out of a body here ( idBloodFluid::Burst ); amount on the scale of that call
	void				Splash( const idVec3 &origin, float amount, bloodKind_t kind );

private:
	enum {
		MAX_BLOOD		= 4096,			// stains on floors that are remembered, the oldest go first
		MAX_FEET		= 6,
		MAX_DRAGS		= 128,
		MAX_SPLASHES	= 20			// on one gun: two decals each, and a block of the view takes 64 ( r_decalVolumesPerBlock )
	};
	enum { PRINT_BOOT, PRINT_CLAW, PRINT_POINT };

	typedef struct {
		idVec3			pos;
		float			radius;
		float			strength;
		bloodKind_t		kind;
	} blood_t;

	typedef struct {
		jointHandle_t	joint;			// INVALID_JOINT = steps by distance
		float			wet;			// 1 = just stepped into a pool
		bloodKind_t		kind;
		float			lowest;			// height above the monster's origin when it stands
		bool			lifted;
	} foot_t;

	// somebody with wet feet, or close to blood
	typedef struct {
		idEntityPtr<idActor> actor;
		foot_t			feet[MAX_FEET];
		int				numFeet;
		int				nextFoot;
		int				print;			// PRINT_*
		float			length;			// of a print
		idVec3			lastPos;
		float			travelled;		// since the last step
	} walker_t;

	typedef struct {
		int				spawnId;
		int				part;
		idVec3			last;
		float			wet;
		bloodKind_t		kind;
		int				time;
	} drag_t;

	typedef struct {
		const idRenderModel * gun;
		jointHandle_t	joint;
		idVec3			pos;			// in the space of the joint
		idVec3			dir;
		float			size;
		float			angle;
		int				picture;
		bloodKind_t		kind;
		int				time;
	} splash_t;

	bool				checked;		// for the pack
	bool				available;
	idRandom			rnd;

	idList<blood_t>		blood;
	idHashIndex			bloodHash;		// by square of the floor
	int					nextBlood;

	idList<walker_t>	walkers;
	idList<drag_t>		drags;

	idList<splash_t>	splashes;
	int					newSplashes;	// waiting for a place on the gun
	bloodKind_t			newKind;
	int					newTime;
	qhandle_t			gunHandle;		// that has the splashes now
	const idRenderModel * gun;

	bool				Enabled( void );
	const idMaterial *	Material( const char *name, bloodKind_t kind ) const;
	bool				FindFloor( const idVec3 &pos, const idEntity *ignore, trace_t &tr ) const;
	void				Project( const idMaterial *material, const idVec3 &pos, const idVec3 &normal, const idVec3 &ahead, float length, float width, bool mirrored );

	void				FindWalkers( void );
	void				InitWalker( walker_t &walker, idActor *actor );
	bool				Walk( walker_t &walker );
	void				Step( walker_t &walker, int foot, const idVec3 &pos );
	bool				IsDragging( const idEntity *ent ) const;

	void				ThinkGun( void );
	bool				PlaceSplash( idWeapon *weapon );
	void				DrawSplash( const splash_t &splash, const renderEntity_t *re ) const;
};

extern idBloodTracks	bloodTracks;

#endif /* !__GAME_BLOODTRACKS_H__ */
