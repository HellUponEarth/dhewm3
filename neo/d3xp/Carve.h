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

#ifndef __GAME_CARVE_H__
#define __GAME_CARVE_H__

#include "renderer/ModelCarve.h"
#include "AFEntity.h"
#include "BloodFluid.h"

// Code Modification - Carving: hits blow real holes into monsters, and a hole through a bone tears the body in two.
//
// Every hit on something that bleeds becomes a shape placed at the impact and pointed along the shot: a sphere
// for a bullet, a box for a shotgun blast (all pellets of one shot together), a thin slab for a blade, a big
// sphere for an explosion. Its size grows with the damage. The engine (renderer/ModelCarve.h) cuts it out of the
// monster's mesh and lines the hole with flesh; the monster then uses its own carved copy of the model. The
// mesh work runs on a thread of its own ( g_carveThread ), so the hole follows the hit by a frame or two, and costs
// nothing per frame afterwards except the extra triangles.
//
// When the shape passes through a bone, both the mesh and the articulated figure are cut there: everything
// below the cut becomes an idCarvedPiece, a ragdoll of its own that can be shot and cut again. Living enemies
// lose arms this way; anything else only comes off with the shot that kills them.
//
// All of it is remembered in the entity's spawnArgs ( carve_* ), which savegames store already.
class idAnimatedEntity;
class idAFEntity_Base;
class idActor;

class idCarveManager {
public:
						idCarveManager( void );

	void				Clear( void );
	static void			Precache( void );
	// once per game frame: works off the hits
	void				Think( void );

	// a hit on a bleeding surface ( idAnimatedEntity::AddLocalDamageEffect ), everything in joint space
	void				Hit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin, const idVec3 &localDir, const idDict &damageDef );
	// a hit on a separate head model ( idAFAttachment::AddDamageEffect )
	void				HitAttachment( idAnimatedEntity *ent, idEntity *body, const trace_t &collision, const idVec3 &velocity, const char *damageDefName );
	// an explosion hurt ent ( idGameLocal::RadiusDamage )
	void				Blast( idEntity *ent, const idVec3 &origin, const idDict &damageDef, float damageScale );
	// cuts a limb off at its first joint ( idDismember::Sever ); false = not possible on this model
	// It happens a few frames later; when it turns out not to work, idDismember::CollapseLimb is called instead.
	bool				SeverLimb( idActor *actor, jointHandle_t root, const idVec3 &dir, const char *group );
	bool				IsSevered( idAnimatedEntity *ent, jointHandle_t root ) const;
	// joint went with a part that came off
	bool				IsCutOff( idAnimatedEntity *ent, jointHandle_t joint ) const;

	// carveTest: a hole where the player looks, or anywhere on target
	void				Test( idEntity *target, float radius, const char *shape );

	// a savegame was loaded ( idAnimatedEntity::Restore )
	void				Restore( idAnimatedEntity *ent );
	void				FreeModel( idAnimatedEntity *ent );
	// the entity gets another model: its holes don't fit any more
	void				Forget( idAnimatedEntity *ent );

	// a hit on a separate head model is passed on to the body, which must not get a second hole
	bool				ignoreHits;

private:
	typedef struct carveHit_s {
		idEntityPtr<idEntity> ent;
		jointHandle_t	joint;
		idVec3			localOrigin;
		idVec3			localDir;
		idVec3			origin;		// world space when it was added, to join pellets
		int				time;
		int				hits;
		float			volume;		// radius^3
		int				shape;
		bool			slab;
		jointHandle_t	limb;		// not a hit, this limb comes off ( SeverLimb ); localDir is in world space then
		idStr			group;		// its damage zone
	} carveHit_t;

	// Code Modification - Carving Thread: work in progress, see Think
	enum {
		STEP_HOLE,
		STEP_LIMB,
		STEP_SPLIT
	};
	typedef struct carveTask_s {
		int				job;		// of idModelCarver
		int				step;
		carveHit_t		hit;
		const idRenderModel *model;	// the job is void when the body has another one by now
		carveOp_t		op;			// STEP_HOLE
		float			radius;
		carveCut_t		cut;		// STEP_SPLIT
		idVec3			dir;		// where the part flies to
		float			push;
	} carveTask_t;

	typedef struct splitPlan_s {
		byte			farJoint[MAX_CARVE_JOINTS];		// comes off
		byte			cutBodyJoint[MAX_CARVE_JOINTS];	// moves with the ragdoll body that is cut
		int				cutBodyMod;
		idStr			cutName;
		idStrList		nearBodies;
		idStrList		farBodies;
		idStr			farBase;
		bool			farKeepsCutBody;
		carveOp_t		nearOp;
		carveOp_t		farOp;
	} splitPlan_t;

	idList<carveTask_t>	tasks;

	int					FindTask( const idEntity *ent ) const;
	void				CancelTasks( const idEntity *ent );
	bool				StartTask( idAnimatedEntity *ent, carveTask_t &task, const carveJob_t &job );
	bool				FinishTask( int index );
	void				ProcessLimb( const carveHit_t &hit );
	bool				MayCutLimb( idActor *actor, byte *canCut );
	static bool			PlanSplit( idAFEntity_Base *ent, const carveCut_t &cut, splitPlan_t &plan );
	bool				StartSplit( idAFEntity_Base *ent, carveTask_t &task, const carveCut_t &cut );
	// End of Code Modification - Carving Thread

	typedef struct carveStain_s {
		idEntityPtr<idEntity> ent;
		jointHandle_t	joint;
		idVec3			origin;		// space of the joint
		idVec3			dir;
		float			size;
		const idMaterial *material;
	} carveStain_t;

	idList<carveHit_t>	hits;
	idList<carveStain_t> stains;
	bool				warned;

	void				AddStain( idAnimatedEntity *ent, const bloodWound_t &wound, float size, const idMaterial *material );
	void				DrawStain( const carveStain_t &stain );

	static bool			CanCarve( idAnimatedEntity *ent );
	static bool			TraceHit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &end, carveHit_t &hit );
	bool				Materials( idAnimatedEntity *ent, carveMaterials_t &materials );
	static void			Ribs( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &center, idVec3 &ribs );	// Code Modification - Wound Detail
	void				Add( idAnimatedEntity *ent, const carveHit_t &hit );
	void				Process( const carveHit_t &hit );
	void				SetModel( idAnimatedEntity *ent, idRenderModel *model );
	void				Bleed( idAnimatedEntity *ent, const carveOpening_t *openings, int numOpenings, float flowScale );
	bool				MayCut( idAnimatedEntity *ent, byte *canCut );
	bool				Split( idAFEntity_Base *ent, const carveCut_t &cut, const idVec3 &dir, float push, const carveResult_t &result );

	static void			AddOp( idDict &args, const carveOp_t &op );
	static bool			ReadOp( const char *text, carveOp_t &op );
};

extern idCarveManager	carveManager;

/*
===============================================================================

	The part of a body that came off.

===============================================================================
*/
class idCarvedPiece : public idAFEntity_Gibbable {
public:
	CLASS_PROTOTYPE( idCarvedPiece );

	void				Spawn( void );
	void				Save( idSaveGame *savefile ) const;
	void				Restore( idRestoreGame *savefile );

	virtual void		Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location );
};
// End of Code Modification - Carving

#endif /* !__GAME_CARVE_H__ */
