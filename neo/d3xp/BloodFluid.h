/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_BLOODFLUID_H__
#define __GAME_BLOODFLUID_H__

#include "framework/FluidService.h"
#include "Gore.h"

// Code Modification - Blood Fluid: 3D blood that pours out of wounds.
//
// Wounds bleed particles of a real fluid simulation: the blood flies, falls, spreads into pools, runs down
// walls and stairs, hangs from ceilings and drips off them. Wherever it touches the level it leaves the gore
// layer's blood decals (idGoreManager::FluidStain), so the blood stays after the fluid has dried up.
//
// The split: the engine simulates and builds the surface meshes on its own threads (framework/FluidService.h);
// this class decides where blood comes out (wounds that follow a joint through the animation or the ragdoll),
// tells the engine about doors, lifts and bodies the blood can hit, puts the meshes into the render world and
// turns contacts into decals.
//
// Purely visual, like the rest of the gore: own random numbers, not saved, cleared on map change. It needs
// g_gore > 0 and g_bloodFluid 1; otherwise every call returns at once.
//
// Green blood is a second fluid of its own, so the two colors never mix. bloodFluid is the one to call: it hands on what
// belongs to the other one by the entity that bleeds, and drops the blood of those that have none ( idGoreManager::BloodOf ).
class idEntity;

typedef struct bloodWound_s {
	idEntity *		ent;		// bleeds for as long as it exists; NULL = a fixed place in the world
	jointHandle_t	joint;		// the wound follows this joint; INVALID_JOINT = follows the entity itself (gibs)
	idVec3			origin;		// world space, now
	idVec3			dir;		// world space, now: out of the body, the way the blood leaves
	float			radius;		// size of the opening in units (box carves: half the smaller side)
	float			flow;		// 1 = a bullet hole, about 4 = a big carved hole, about 10 = a body cut in two
	float			seconds;	// how long it bleeds; the flow thins out towards the end
	bool			through;	// a shot came out here, which had gone in at entry
	idVec3			entry;

					bloodWound_s( void ) { through = false; }
} bloodWound_t;

class idBloodFluid {
public:
						idBloodFluid( bloodKind_t kind );

	// map start / shutdown and savegame load: drops everything
	void				Clear( void );
	// once per game frame, from idGoreManager::Think
	void				Think( void );

	// a wound starts bleeding. Wounds closer than one radius on the same joint are merged into one.
	void				AddWound( const bloodWound_t &wound );
	// blood thrown out of ent at once; spread 0 = a jet along dir, 1 = a half sphere; amount on the scale of flow
	void				Burst( const idEntity *ent, const idVec3 &origin, const idVec3 &dir, float spread, float speed, float amount, bool blast = false );
	// how far blood leaves a body, in units; 0 = as far as its pressure takes it. A blast ( Burst ) has no limit.
	static float		Reach( void );
	// units per second at which blood wells out of a wound that isn't an artery; 0 = every wound spurts
	static float		WoundSpeed( void );
	// a body was split: wounds of from on these joints go on bleeding on to, which has the same skeleton
	void				MoveWounds( idEntity *from, idEntity *to, const idList<jointHandle_t> &joints );
	void				RemoveWounds( idEntity *ent, jointHandle_t joint );

	static bool			Enabled( void );
	// Code Modification - Liquid Blood Only: true = the fluid works and is the only blood; false = the stock
	// blood effects show
	bool				Replaces( void );
	// End of Code Modification - Liquid Blood Only

	// bloodFluidTest: puts a bleeding wound where the player looks
	void				Test( const idVec3 &origin, const idVec3 &dir, float flow, float seconds );

private:
	enum {
		MAX_WOUNDS				= 64,
		MAX_WOUNDS_PER_ENTITY	= 10,
		MAX_JETS				= 12,	// Code Modification - Arterial Spray
		MAX_JETS_PER_ENTITY		= 4,
		MAX_EMITS				= 256,
		MAX_BURSTS				= 96,
		MAX_STAINS				= 1536
	};

	typedef struct fluidWound_s {
		idEntityPtr<idEntity> ent;
		bool			attached;		// has an entity: ends when that is gone
		jointHandle_t	joint;
		idVec3			localOrigin;	// in the space of the joint, the entity or the world
		idVec3			localDir;
		idVec3			lastOrigin;		// world, to give the blood the motion of the body
		float			radius;
		float			flow;
		float			total;			// seconds
		float			left;
		float			phase;			// of the pulse
		int				beats;			// so far
		float			fraction;		// of a particle not emitted yet
		// Code Modification - Arterial Spray
		bool			jet;			// sprays in pulses, besides pouring
		idVec3			localJetDir;
		float			jetFraction;
		float			strayFraction;
		bool			artery;			// an artery: sprays when other wounds only well
		// End of Code Modification - Arterial Spray
	} fluidWound_t;

	// blood thrown out at once, on its way out
	typedef struct fluidBurst_s {
		idVec3			origin;
		idVec3			dir;
		float			radius;
		float			spread;
		float			speed;
		int				count;
	} fluidBurst_t;

	// a door or lift model, kept until the map ends
	typedef struct fluidMesh_s {
		cmHandle_t		handle;
		int				mesh;
	} fluidMesh_t;

	const bloodKind_t	kind;
	bool				levelChecked;	// for something that bleeds this color
	idFluidService *	service;
	bool				serviceChecked;
	bool				running;		// the level is loaded into the service
	float				dropSize;		// that it was loaded for
	const idMaterial *	material;
	idRandom			rnd;
	int					lastTime;
	float				pendingTime;	// not simulated yet
	int					nextBodyRun;
	int					nextReport;
	// Code Modification - Dense Mesh Decals: see ThinkStains()
	double				stainClock;				// real time of the last call, in milliseconds
	float				stainMsec;				// time that may be spent on stains now
	// End of Code Modification - Dense Mesh Decals

	idList<fluidWound_t> wounds;
	idList<fluidBurst_t> bursts;
	idList<fluidEmit_t>	emits;			// not handed over yet
	idList<fluidStain_t> stains;		// waiting for their decal
	idList<fluidMesh_t>	meshes;
	idList<qhandle_t>	surfaceDefs;	// by surface index, -1 = none
	idList<idBounds>	surfaceBounds;
	idList<fluidCollider_t> colliders;

	bool				Start( void );
	int					MaxDrops( void ) const;
	idBloodFluid *		FluidOf( const idEntity *ent );
	bool				WoundTransform( idEntity *ent, jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const;
	void				AddEmit( const idVec3 &origin, const idVec3 &dir, const idVec3 &velocity, float radius, float spread, float speed, int count );
	bool				HitsArtery( const bloodWound_t &wound, const idVec3 &out ) const;
	void				ThinkWounds( float dt );
	void				ThinkBursts( float dt );
	void				UpdateSurfaces( const fluidSurface_t *surfaces, int numSurfaces );
	void				ThinkStains( void );
	void				FindColliders( const idVec3 &viewOrigin );
	int					MeshForModel( cmHandle_t handle );
};

extern idBloodFluid		bloodFluid;
// End of Code Modification - Blood Fluid

#endif /* !__GAME_BLOODFLUID_H__ */
