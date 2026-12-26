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

#ifndef __GAME_GORE_H__
#define __GAME_GORE_H__

// Code Modification - Gore: where 3D blood ( BloodFluid.h ) comes from, and the stains it leaves behind.
//
// A hit on a bleeding surface pours and sprays out of the wound, some of it up to the ceiling; bodies that come apart
// burst, and their pieces trail blood. Wherever the liquid flows it leaves decals, and streaks run down the bodies it
// touches. There used to be drops, streaks and drips drawn as sprites and decals next to it; the liquid does all of
// that by itself now.
//
// Only what the game data already says bleeds ( mtr_splat_<surface type> with red blood ) takes part, so bots stay
// clean. With g_gore 0, or without the gore pack, the stock blood effects show instead.
//
// Everything here is a client side visual: it uses its own random generator (never gameLocal.random, which would
// change gameplay and network prediction), is not saved in savegames and is cleared on map change.
class idAnimatedEntity;

typedef enum {
	BLOOD_RED,
	BLOOD_GREEN,		// spiders: trites, ticks and the vagary
	BLOOD_NONE			// flying heads: they only explode, without blood, wounds or pieces
} bloodKind_t;

class idGoreManager {
public:
						idGoreManager( void );

	// drops all running effects (map start / shutdown, savegame load)
	void				Clear( void );

	// while a level loads: every picture a fight leaves behind
	void				Precache( void ) const;

	// once per game frame
	void				Think( void );

	// a damage effect on a surface with red blood ( idAnimatedEntity::AddLocalDamageEffect )
	void				WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir );
	// a body burst, or came apart in an explosion ( idAFEntity_Gibbable::Gib, idTearManager::TearApart )
	void				GibBurst( idEntity *ent, const idVec3 &dir, const idDict &damageDef );
	// a piece of a body bleeds while it flies, bounces and slides
	void				AddTrail( idEntity *ent, float seconds );
	// guts came out of a wound ( idGutStrand::Spill )
	void				GutSpill( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir );

	static bool			Enabled( void );
	// is this mtr_splat_* material red blood (not oil, sparks)?
	static bool			IsBlood( const char *splatName );
	// What an entity bleeds. A def can say it with "blood_kind" "red", "green" or "none"; torn off pieces and guts carry
	// the key of their monster. Everything that comes out of a body has to ask here.
	static bloodKind_t	BloodOf( const idEntity *ent );
	static bloodKind_t	BloodOf( const idDict &args );
	// hands the kind on to something that came off a body
	static void			SetBlood( idDict &args, bloodKind_t kind );
	// 1, 2, 4, 8 or 16 times the standard amount of blood
	float				Amount( void ) const;

	// what the 3D blood leaves behind ( idBloodFluid )
	void				FluidStain( const idVec3 &pos, const idVec3 &normal, float size, bloodKind_t kind );
	void				FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir, bloodKind_t kind );

private:
	// a streak that grows down the side of a body in a few steps, as an overlay on its model
	typedef struct {
		idEntityPtr<idEntity> ent;
		idVec3			pos;		// top of the streak and the way into the body, in the space of the model
		idVec3			dir;
		float			width;
		float			length;
		bloodKind_t		kind;
		int				step;
		int				nextTime;
	} goreRun_t;

	idRandom			rnd;
	int					decalsThisFrame;
	idList<goreRun_t>	runs;

	float				CeilingReachSpeed( const idVec3 &origin, float minSpeed );
	bool				BodyRunOverlay( idEntity *ent, const idVec3 &localPos, const idVec3 &localDir, float width, float length, bloodKind_t kind );
	void				ThinkRuns( void );
};

extern idGoreManager	goreManager;
// End of Code Modification - Gore

#endif /* !__GAME_GORE_H__ */
