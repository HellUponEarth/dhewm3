/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_GORE_H__
#define __GAME_GORE_H__

// where 3D blood ( BloodFluid.h ) comes from, and the stains it leaves behind.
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

/*
===============================================================================

	idGoreManager

	What a hit does in blood: pours, sprays, stains and streaks.

===============================================================================
*/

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
	// damageDef: of the weapon, to know whether the shot comes out on the other side; NULL = it doesn't
	void				WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir, const idDict *damageDef = NULL );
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
	static bloodKind_t	BloodOfArgs( const idDict &args );
	// hands the kind on to something that came off a body
	static void			SetBlood( idDict &args, bloodKind_t kind );
	// g_gore: 0 = off, 1 = Standard to 5 = 16X. What it means for wounds is in GoreLevel.cpp
	int					Level( void ) const;
	// 1, 2, 4, 8 or 16 times the standard amount of blood
	float				Amount( void ) const;
	float				Spread( void ) const;

	// what the 3D blood leaves behind ( idBloodFluid )
	void				FluidStain( const idVec3 &pos, const idVec3 &normal, float size, bloodKind_t kind );
	// a wound soaks what is around it, and its blood runs down the skin and the clothes. out: away from the body
	// seconds: how long it bleeds
	void				BodyBlood( idEntity *ent, const idVec3 &origin, const idVec3 &out, float flow, bloodKind_t kind, float seconds = 14.0f );
	void				FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir, bloodKind_t kind );

private:
	// a streak that grows down the side of a body in a few steps, as an overlay on its model
	typedef struct {
		idEntityPtr<idEntity>	ent;
		idVec3					pos;	// top of the streak and the way into the body, in the space of the model
		idVec3					dir;
		float					width;
		float					length;
		bloodKind_t				kind;
		int						step;
		int						nextTime;
	} goreRun_t;

	// A drop that runs down a body. It follows the skin in short steps and leaves a thin soaked trail, made of a few straight
	// pieces: the last one grows until the way bends. All is kept in the space of the joint that moves the skin there, so
	// it goes on while the body walks or falls.
	typedef struct {
		idEntityPtr<idEntity>	ent;
		jointHandle_t	joint;
		idVec3			pos;
		idVec3			normal;	// out of the body
		idVec3			start;	// of the last piece
		int				piece;	// ids of the last piece and the drop, see idRenderWorld::ProjectSkinOverlay()
		int				bead;
		float			width;
		float			left;	// units still to go
		float			total;
		float			speed;	// units per second at first
		bloodKind_t		kind;
		int				nextTime;
	} goreTrail_t;

	// The patch of blood around a wound. It grows for as long as the wound bleeds, lets drops run down from it and feeds
	// the pool on the floor below. Kept in the space of the joint like a trail.
	typedef struct {
		idEntityPtr<idEntity> ent;
		jointHandle_t	joint;
		idVec3			pos;
		idVec3			normal;
		idVec3			down;		// when it began: a body that falls doesn't turn its stains
		int				id;
		float			width;		// now, as drawn, and in the end
		float			drawn;
		float			most;
		float			tall;		// length / width
		int				startTime;
		int				endTime;
		int				trails;		// still to come
		int				nextTrail;
		int				nextTime;
		float			owed;		// blood for the floor that is still too little for a drop
		bloodKind_t		kind;
	} goreSoak_t;

	typedef struct {
		idVec3			pos;
		idVec3			normal;
		int				id;
		float			blood;		// square of the radius that all of it takes up
		float			radius;		// now; it follows slowly
		float			drawn;
		float			checked;	// up to where there is floor on all sides
		float			limit;
		bloodKind_t		kind;
	} gorePool_t;

	idRandom			rnd;
	int					decalsThisFrame;
	idList<goreRun_t>	runs;		// g_bodyBlood 0
	idList<goreTrail_t>	trails;
	idList<goreSoak_t>	soaks;
	idList<gorePool_t>	pools;
	int					lastThinkTime;
	int					lastSkinId;
	int					lastEntryTime;	// of the last shot that went through a body

	float				CeilingReachSpeed( const idVec3 &origin, float minSpeed );
	bool				BodyRunOverlay( idEntity *ent, const idVec3 &localPos, const idVec3 &localDir, float width, float length, bloodKind_t kind );
	void				ThinkRuns( void );
	bool				AddBodyTrail( idEntity *ent, const idVec3 &from, const idVec3 &to, float width, float length, int delay, bloodKind_t kind );
	bool				StepTrail( goreTrail_t &trail );
	void				ThinkTrails( void );
	void				AddSoak( idEntity *ent, const modelTrace_t &tr, float flow, float seconds, int numTrails, bloodKind_t kind );
	bool				ThinkSoak( goreSoak_t &soak );
	void				ThinkSoaks( void );
	bool				FeedPool( const idVec3 &above, float &blood, bloodKind_t kind );
	void				ThinkPools( float dt );
};

extern idGoreManager	goreManager;

#endif /* !__GAME_GORE_H__ */
