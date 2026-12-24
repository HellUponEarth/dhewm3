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

// Code Modification - Gore: "Brutal" gore layer on top of the stock blood effects.
//
// The stock game throws one blood splat per hit and lets a wound particle bleed once. With
// g_gore > 0 every hit on a bleeding surface additionally:
//  * sprays ballistic blood drops that fly, fall with gravity and splat where they land,
//  * leaves the wound dripping for a while (drops fall from the moving joint and pool below),
//  * lets splats on walls run down the wall as a streak that drips off ledges,
//  * lets splats on ceilings drip onto the floor a few times.
// Gibbing throws a much larger burst and a pool under the body.
//
// No new art is used: every decal and particle comes from the damaged entity's own entityDef
// keys (mtr_splat_<surface type>, smoke_wound_<surface type>), so the effect looks like the
// stock blood and only appears on things the game data already says bleed (no blood from bots).
//
// Everything here is a client side visual: it uses its own random generator (never
// gameLocal.random, which would change gameplay and network prediction), is not saved in
// savegames and is cleared on map change. g_gore 0 (default) never calls into this file.
class idAnimatedEntity;

class idGoreManager {
public:
						idGoreManager( void );

	// drops all running effects (map start / shutdown, savegame load)
	void				Clear( void );

	// once per game frame
	void				Think( void );

	// a damage effect on a bleeding surface ( idAnimatedEntity::AddLocalDamageEffect )
	void				WoundHit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin,
								const idVec3 &origin, const idVec3 &dir, const char *splatMaterial,
								const idDeclParticle *bleed );

	// an entity was gibbed ( idAFEntity_Gibbable::Gib )
	void				GibBurst( idEntity *ent, const idVec3 &dir, const idDict &damageDef );

	// Code Modification - Dismemberment: a limb came off at joint ( idDismember::Sever )
	void				LimbBurst( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir );
	// End of Code Modification - Dismemberment
	// Code Modification - Limb Damage: a severed limb trails blood while it flies and slides
	// ( idDismember::ThrowGib ), and a stomach wound spills its guts ( idDismember::SpillGuts )
	void				AddTrail( idEntity *ent, float seconds, const char *splatMaterial, float squirmSeconds = 0.0f );
	void				GutSpill( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &origin, const idVec3 &dir );
	void				RedMist( idEntity *ent, const idVec3 &dir, const idDict &damageDef );	// Code Modification - Explosive Gore
	// End of Code Modification - Limb Damage

	// Code Modification - Gore Debug: blood on the ceiling above origin that drips (goreCeilingTest)
	void				CeilingTest( const idVec3 &origin );
	// End of Code Modification - Gore Debug

	static bool			Enabled( void );
	// Code Modification - Liquid Blood Only: is this mtr_splat_* material red blood (not oil, sparks)?
	static bool			IsBlood( const char *splatName );
	// End of Code Modification - Liquid Blood Only

	// Code Modification - Blood Fluid: what the 3D blood leaves behind ( idBloodFluid )
	float				Amount( void ) const { return Level(); }
	void				FluidStain( const idVec3 &pos, const idVec3 &normal, float size );
	void				FluidBodyStain( idEntity *ent, const idVec3 &pos, const idVec3 &dir );
	// End of Code Modification - Blood Fluid

private:
	enum { MAX_WOUNDS_PER_ENTITY = 6 };

	// a blood drop in flight
	typedef struct {
		idVec3			pos;
		idVec3			vel;
		const idMaterial *splat;
		const idDeclParticle *particle;	// passed on to ceiling drips started where it lands
		float			size;		// size of the splat it makes on impact
		int				dieTime;
		bool			canRun;		// may start a wall run / ceiling drip where it lands
	} goreDrop_t;

	// a streak of blood running down a wall
	typedef struct {
		idVec3			pos;
		idVec3			normal;
		const idMaterial *splat;
		float			remaining;	// world units left to run
		float			size;
		int				nextTime;
	} goreRun_t;

	// a point that drips: a wound on an entity joint or a splat on a ceiling
	typedef struct {
		idEntityPtr<idAnimatedEntity> ent;	// set for wounds
		jointHandle_t	joint;
		idVec3			localOrigin;
		idVec3			pos;		// ceilings: fixed position
		idVec3			normal;
		const idMaterial *splat;
		const idDeclParticle *particle;
		int				dripsLeft;
		int				nextTime;
		int				endTime;
		int				nextBleedTime;	// wounds: when the bleed particle is restarted
	} goreDrip_t;

	// Code Modification - Limb Damage: a bleeding severed limb
	typedef struct {
		idEntityPtr<idEntity> ent;
		const idMaterial *splat;
		int				startTime;
		int				endTime;
		int				nextTime;
		int				squirmEnd;	// a ragdoll (the guts) gets small random pushes until then
	} goreTrail_t;
	// Code Modification - Blood Runs: a streak that grows down a wall (ent NULL) or down the side of a
	// body (an overlay on the entity's model) in a few steps, then lets the blood drip off its end
	typedef struct {
		idEntityPtr<idEntity> ent;
		bool			onBody;
		idVec3			pos;		// world: top of the streak; body: wound, in the entity's model space
		idVec3			normal;		// world: wall normal; body: shot direction, in model space
		float			width;
		float			length;
		int				step;
		int				steps;
		int				nextTime;
		const idMaterial *splat;
	} goreGrow_t;
	// End of Code Modification - Blood Runs
	// End of Code Modification - Limb Damage

	// a particle system that has to be emitted every frame until it finished
	typedef struct {
		const idDeclParticle *particle;
		int				startTime;
		float			diversity;
		idVec3			origin;
		idMat3			axis;
	} goreEmitter_t;

	idRandom			rnd;
	int					lastThinkTime;
	int					decalsThisFrame;

	idList<goreDrop_t>	drops;
	idList<goreRun_t>	runs;
	idList<goreDrip_t>	drips;
	idList<goreEmitter_t> emitters;
	idList<goreTrail_t>	trails;		// Code Modification - Limb Damage
	idList<goreGrow_t>	grows;		// Code Modification - Blood Runs

	float				Level( void ) const;
	idVec3				RandomCone( const idVec3 &dir, float spread );
	const idDeclParticle *DripParticle( const idDeclParticle *fallback ) const;
	const idMaterial *	SplatMaterial( const char *name ) const;

	void				SpawnDrop( const idVec3 &pos, const idVec3 &vel, const idMaterial *splat, const idDeclParticle *particle, float size, bool canRun );
	void				Spray( const idVec3 &origin, const idVec3 &dir, float spread, int count, float speed, const idMaterial *splat, const idDeclParticle *particle );
	void				Emit( const idDeclParticle *particle, const idVec3 &origin, const idMat3 &axis );
	bool				Splat( const idVec3 &pos, const idVec3 &intoSurface, float size, const idMaterial *splat );
	void				Landed( const goreDrop_t &drop, const trace_t &tr );
	// Code Modification - Gore Amount: blood that reaches the ceiling above a hit
	bool				AddCeilingDrip( const idVec3 &pos, const idVec3 &normal, const idMaterial *splat, const idDeclParticle *particle );
	float				CeilingReachSpeed( const idVec3 &origin, float minSpeed );
	void				CeilingSplash( const idVec3 &origin, const idMaterial *splat, const idDeclParticle *particle, int count, float size );
	// End of Code Modification - Gore Amount
	// Code Modification - Gore Textures: the mod's own blood decals and particles (g_goreTextures)
	bool				UseGoreTextures( const idMaterial *stock ) const;
	const idMaterial *	GoreTexture( const idVec3 &intoSurface, float size );
	bool				WallRunDecal( const idVec3 &pos, const idVec3 &normal, float length, float width = -1.0f );
	// Code Modification - Blood Runs
	void				AddWallRun( const idVec3 &pos, const idVec3 &normal, float length, const idMaterial *splat );
	void				AddBodyRun( idEntity *ent, const idVec3 &origin, const idVec3 &dir, const idMaterial *splat );
	bool				BodyRunOverlay( idEntity *ent, const idVec3 &localPos, const idVec3 &localDir, float width, float length );
	void				ThinkGrows( void );
	// End of Code Modification - Blood Runs
	const idDeclParticle *SpurtParticle( const idMaterial *splat, const idDeclParticle *fallback ) const;
	// End of Code Modification - Gore Textures

	void				ThinkDrops( float dt );
	void				ThinkRuns( void );
	void				ThinkDrips( void );
	void				ThinkEmitters( void );
	void				ThinkTrails( void );	// Code Modification - Limb Damage

	bool				WoundPosition( const goreDrip_t &drip, idVec3 &pos, idMat3 &axis ) const;
};

extern idGoreManager	goreManager;
// End of Code Modification - Gore

#endif /* !__GAME_GORE_H__ */
