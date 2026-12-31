/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __GAME_TEAR_H__
#define __GAME_TEAR_H__

#include "renderer/ModelCarve.h"
#include "AFEntity.h"
#include "BloodFluid.h"

// the gore of every monster and body comes from this one system.
//
// Damage is added up for each area of a body, about as big as the piece that comes off there. An area that took
// about half of what it can stand comes loose, one that took all of it is torn off as a soft body ( Flesh.h ) and
// leaves a hole with flesh inside. When the area goes on taking damage it bursts: the whole thickness of the arm, leg,
// neck or body is blown out there as soft chunks, bone and all. Nothing ever comes off at a joint, and there is no
// clean cut. The articulated figure is parted at the gap, and what is left on the far side becomes an idCarvedPiece, a
// ragdoll that can be shot to pieces the same way; a strong hit goes on into it, so that it doesn't land whole either.
// That goes for the living as well; without a head, a leg or half of the body they die. A single hit much stronger than the flesh, like a close shotgun blast, goes right
// through the body and out of its back. Explosions shred the dead and whoever they kill, away from their center.
// 3D blood ( BloodFluid.h ) comes out of all of it.
//
// How much an area can stand is a share of the monster's full health ( g_tearDamage ), so nothing is set up for
// single monsters.
//
// The engine ( renderer/ModelCarve.h ) does the mesh work on a thread of its own; the flesh comes off a frame or two
// after the hit. What a body lost is kept in its spawnArgs ( carve_* ), which savegames store already.
class idAnimatedEntity;
class idAFEntity_Base;
class idActor;
class idTornFlesh;
class idCarvedPiece;

// What a wound looks like, how it bleeds and what hangs from it depends on the weapon ( Wounds.cpp ).
typedef enum {
	WOUND_BULLET,			// and everything else that has no kind of its own: small and deep
	WOUND_SHOTGUN,			// peppered and shredded, hangs in strips
	WOUND_PLASMA,			// charred and blistered; the heat closes it, so it hardly bleeds
	WOUND_EXPLOSION,		// scorched and ragged
	WOUND_BLADE,			// the chainsaw throws blood out along its blade
	WOUND_BLUNT,			// bruised, and breaks the jaw
	WOUND_KINDS
} woundKind_t;

const int MAX_BLAST_POINTS = 16;

/*
===============================================================================

	idTearManager

	Adds up the damage of every body and decides what comes loose, comes off or falls in two.

===============================================================================
*/

class idTearManager {
public:
	// a hit on a separate head model is passed on to the body, which must not get a second hole
	bool				ignoreHits;

						idTearManager( void );

	void				Clear( void );
	static void			Precache( void );
	// once per game frame: works off the hits
	void				Think( void );

	// a hit on a bleeding surface ( idAnimatedEntity::AddLocalDamageEffect ), everything in joint space
	void				Hit( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &localOrigin, const idVec3 &localDir, const idDict &damageDef );
	// a hit on a separate head model ( idAFAttachment::AddDamageEffect )
	void				HitAttachment( idAnimatedEntity *ent, idEntity *body, const trace_t &collision, const idVec3 &velocity, const char *damageDefName );
	// an explosion hurt ent ( idGameLocal::RadiusDamage ): shreds the dead and the ones it killed
	void				Blast( idEntity *ent, const idVec3 &origin, const idDict &damageDef, float damageScale );
	// a body that would have burst into gibs, or was killed by an explosion, comes apart instead
	void				TearApart( idAFEntity_Base *ent, const idVec3 &dir, const idDict *damageDef );
	// after idActor::Damage: who gets the kill when a head comes off, and the guts of a shot that kills
	void				Damaged( idActor *actor, idEntity *attacker, const idVec3 &dir, int damage, int location );
	// joint went with a part that came off
	bool				IsCutOff( idAnimatedEntity *ent, jointHandle_t joint ) const;
	// where a point in the space of a joint is now, for what hangs from it. False when the body or that part of it is gone.
	bool				WoundOrigin( idEntity *ent, jointHandle_t joint, const idVec3 &local, idVec3 &origin ) const;
	// moves a point of something soft through the level, with one slide along what it hits. True when hit is what it touched.
	static bool			SlidePoint( const idEntity *self, const idVec3 &from, idVec3 &to, float radius, float slide, trace_t &hit );
	// the right handed turn around an axis, in radians: point * matrix
	static idMat3		TurnMatrix( const idVec3 &axis, float angle );

	// tearTest: damage where the player looks, or anywhere on target. amount 1 = tears flesh off, 2 = breaks the bone, -1 = shotgun blast
	void				Test( idEntity *target, float amount, const char *jointName, const char *damageDefName );

	// a savegame was loaded ( idAnimatedEntity::Restore )
	void				Restore( idAnimatedEntity *ent );
	void				FreeModel( idAnimatedEntity *ent );
	// the entity gets another model: its holes don't fit any more
	void				Forget( idAnimatedEntity *ent );

	// for idTornFlesh
	static idModelCarver *	Carver( void );
	const idMaterial *	FleshMaterial( const idDict &args );
	static void			WriteTear( idDict &args, const carveHole_t &hole, const idList<carveOp_t> &ops, const char *modelName );
	// the joints of a body whose model has extra ones ( carveExtra_t ), see Slash.cpp
	static jointHandle_t	BaseJoint( const idAnimatedEntity *ent, jointHandle_t joint );
	void				PoseFlaps( idEntity *ent, idJointMat *joints, int numJoints );
	// g_tearMouse: the left button cuts, the right one pulls
	void				Mouse( idPlayer *player );
	// tearCut, tearPull: the same for a line on the screen, in degrees from the middle, over some frames
	void				Stroke( const idVec4 &line, int frames, bool pull );
	idRenderModel *		TearAgain( const idRenderModel *model, const idDict &args, softBody_t &soft, tetraFlesh_t *tetra = NULL );
	void				AddFlesh( idTornFlesh *piece );

	// weapon wounds, all in Wounds.cpp. A key "wound" in a damage def names the kind.
	static int			KindOf( const idDict &damageDef, int other = WOUND_BULLET );
	// only a rocket and the super shotgun are strong enough to leave nothing but pieces of a body
	static bool			BlowsApart( const idDict *damageDef );
	static bool			IsShotgun( const idDict &damageDef );
	// where a shot into the skin at start leaves the body again, world space. The hole
	// ( ProcessBullets, GoThrough ) and the blood both ask here, so they are in the same place.
	// Only bullets and pellets do, the others stop in the body: ask GoesThrough first.
	static bool			GoesThrough( const idDict &damageDef );
	bool				FindExit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &dir, jointHandle_t &exitJoint, idVec3 &exitPoint );
	static bool			WillBurst( const idEntity *ent, const idDict *damageDef );
	// tearWeapon: the kind for the tests that follow
	bool				TestKind( const char *name );
	// jawTest: the jaw of target comes loose
	void				JawTest( idEntity *target );
	// false when the skin of this joint went with another part of the body
	static bool			HasJoint( const idAnimatedEntity *ent, jointHandle_t joint );
	// the same for every frame: only looks again when the body was carved since. ops starts as -1.
	static bool			StillHasJoint( const idAnimatedEntity *ent, jointHandle_t joint, int &ops );
	int					NumDangling( const idEntity *ent ) const;

private:
	typedef struct tearHit_s {
		idEntityPtr<idEntity>	ent;
		jointHandle_t	joint;
		idVec3			localOrigin;
		idVec3			localDir;
		idVec3			origin;		// world space when it was added, to join pellets
		int				time;
		float			damage;		// for the flesh and the arms, with the shotgun's extra strength
		float			raw;		// what the weapon did: for whatever kills when it comes off, and for the throw
		int				pellets;	// of one shotgun blast in this part of the body; 0 = another weapon
		float			spread;		// how far they are apart
		bool			burst;		// the far side of a hole that goes through: the flesh bursts out
		jointHandle_t	exitJoint;	// a hole right through, from localOrigin to here
		idVec3			exitOrigin;
		bool			forced;		// this area is torn whatever it took before ( TearApart )
		jointHandle_t	limb;		// not a hit, the limb from this joint on bursts; localDir is in world space then
		bool			anywhere;	// at a random place of it, not at localOrigin
		int				more;		// bursts in the part that comes off
		int				kind;		// woundKind_t
		// where the pellets hit, world space from origin on: the wound gets its shape from them
		int				numPoints;
		idVec3			points[MAX_BLAST_POINTS];
		bool			aside;		// a limb breaks where it was hit, not through its middle
		bool			rend;		// the body is torn in half at the height of the hit
		bool			apart;		// of a weapon that blows whole bodies apart
		bool			fleshOnly;	// breaks no bones and doesn't go through
		bool			bullet;		// a bullet: leaves a small hole and tears nothing off
		float			outlet;		// where one comes out again: how wide that hole is, 0 = it goes in here

		void			Init( idEntity *owner, jointHandle_t hitJoint );
	} tearHit_t;

	// how much each part of a body took. Not saved: a loaded game starts to count again.
	typedef struct tearArea_s {
		jointHandle_t	joint;
		idVec3			localOrigin;
		float			damage;
		int				tears;
		float			raw;
		bool			bone;		// broken
		bool			through;	// has a hole that goes through
	} tearArea_t;
	typedef struct flapState_s {
		bool			used;
		bool			locked;		// went with the other half of the body
		int				joint;		// the hinge and the rest are in its space
		idVec3			tip;
		idVec3			axis;
		idVec3			center;
		idVec3			probe;
		float			limit;
		int				link;
		int				outer;		// an extra joint with this flap, to know what carries it; -1 = none
		float			angle;
		float			speed;
		float			pull;		// of the mouse, 1/s^2
		idVec3			lastPos;	// world space
		idVec3			lastVel;
		int				still;		// frames
		bool			closing;	// the body came apart there, it straightens up
	} flapState_t;
	typedef struct tearBlade_s {
		bool			active;
		bool			mouse;
		bool			open;		// comes out of the head
		bool			head;		// the head is cut in two as well
		bool			started;	// has a first slit
		bool			enters;		// from the edge of the body, however far that is from the first contact
		int				time;		// of the last contact
		int				steps;		// without moving
		float			energy;		// damage that has not cut anything yet
		float			spent;
		float			coverage;
		idVec3			through;	// all in the bind pose
		idVec3			dir;
		idVec3			from;
		idVec3			contact;
		idVec3			worldDir;
		jointHandle_t	joint;		// of the contact
		int				prev;
		carveSlash_t	last;
		float			rag;		// of its slits
	} tearBlade_t;
	// where the mouse went while the last slit was still being cut
	typedef struct bladeStep_s {
		tearHit_t		hit;
		idVec3			through;	// world space
		idVec3			way;
		bool			moved;
		bool			outside;	// beyond the skin
		bool			enters;		// see mouseEnters
	} bladeStep_t;
	typedef struct tearBody_s {
		idEntityPtr<idEntity>	ent;
		idEntityPtr<idEntity>	attacker;
		idList<tearArea_t>		areas;
		int						shredTime;	// the last explosion
		int						bulletTime;	// when bullet holes were made last
		idList<flapState_t>		flaps;
		tearBlade_t				blade;
		bool					opened;		// too far to live, dies when the blade is done
		idVec3					openDir;
		jointHandle_t			openJoint;
		idList<bladeStep_t>		path;
	} tearBody_t;

	enum {
		ZONE_BODY,					// chest, belly, and everything without a damage zone
		ZONE_ARM,
		ZONE_HEAD,
		ZONE_LEGS
	};
	enum {
		STEP_TEAR,					// a piece of flesh
		STEP_SPLIT,
		STEP_SLASH,
		STEP_LINK					// a separate head follows
	};
	typedef struct tearTask_s {
		int				job;		// of idModelCarver
		int				step;
		tearHit_t		hit;
		const idRenderModel *	model;	// the job is void when the body has another one by now
		carveOp_t		op;			// STEP_TEAR
		float			radius;
		bool			off;		// torn off, not only loose
		float			force;
		carveCut_t		cut;		// STEP_SPLIT
		idVec3			dir;		// where the part flies to
		float			push;
		int				slit;		// STEP_SPLIT: the last one of the cut, -1 = a bone broke
		int				numPits;	// STEP_TEAR: the single pellets around it
		carveHole_t		pits[MAX_CARVE_PITS];
		bool			onlyPits;	// op is one of them

						tearTask_s( void ) { slit = -1; numPits = 0; onlyPits = false; }
	} tearTask_t;

	typedef struct splitPlan_s {
		byte			farJoint[MAX_CARVE_JOINTS];		// comes off
		idStrList		nearDrop;		// ragdoll bodies the near half loses
		idStrList		farDrop;
		idStr			nearBase;		// empty = the one it has
		idStr			farBase;
		// A body that is cut stays with both halves, each with a box around what is left of it.
		int				numBoxes;
		byte			boxOf[MAX_CARVE_JOINTS];	// see carveJob_t
		int				boxJoint[MAX_CARVE_BOXES];
		idStr			boxName[MAX_CARVE_BOXES];
		int				vital;			// joint of the far half nobody lives without, -1 = none
		bool			torso;
		carveOp_t		nearOp;
		carveOp_t		farOp;
	} splitPlan_t;

	// a jaw that is out of its joint. That it is loose is saved in the spawnArgs, how it swings is not.
	typedef struct looseJaw_s {
		idEntityPtr<idEntity>	ent;
		jointHandle_t	joint;
		idVec3			chin;	// from the joint to the middle of the jaw, all in the space of the joint
		idVec3			hinge;	// turning around it to the right opens the mouth
		idVec3			front;
		jointHandle_t	parent;	// the head, and the jaw in it when the mouth is closed
		idMat3			toParent;
		int				ops;
		float			tilt;	// one side hangs lower
		float			angle;
		float			speed;
		idVec3			lastPos;	// world space
		idVec3			lastVel;
		int				still;	// frames
	} looseJaw_t;

	// the last answer of FindExit, the blood and the hole ask for the same shot
	struct {
		int				entityNum;
		int				time;
		idVec3			start;
		idVec3			dir;
		bool			found;
		jointHandle_t	joint;
		idVec3			point;
	} lastExit;

	idList<tearHit_t>	hits;
	idList<tearTask_t>	tasks;
	idList<tearBody_t>	bodies;
	idList< idEntityPtr<idTornFlesh> >	flesh;	// oldest first
	int					kind;			// of the weapon at work now: every new hit gets it
	int					testKind;
	idList<looseJaw_t>	jaws;
	bool				warned;
	idList<tearHit_t>	links;			// heads that have to follow a cut of their body; ent = the head
	idList<carveOp_t>	linkOps;
	bool				mouseCuts;		// last frame
	bool				mouseEnters;	// this swing was off the body before: it comes in from the edge
	idVec3				mouseDir;
	float				mouseDist;
	jointHandle_t		mouseJoint;		// where it touched mouseEnt last
	idEntityPtr<idEntity>	mouseEnt;
	idEntityPtr<idEntity>	pulled;
	jointHandle_t		pullJoint;
	idVec3				pullLocal;
	float				pullDist;
	int					pullTime;		// since when it is stretched too far
	idVec4				stroke;
	int					strokeFrame, strokeFrames;
	bool				strokePull;

	static bool			CanTear( idAnimatedEntity *ent );
	static float		FullHealth( idAnimatedEntity *ent );
	static float		Strength( idAnimatedEntity *ent );
	static float		BoneStrength( idAnimatedEntity *ent );
	static bool			TraceHit( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &end, tearHit_t &hit );
	static bool			JointFrame( idAnimatedEntity *ent, int joint, idVec3 &origin, idMat3 &axis );
	float				FitPellets( idAnimatedEntity *ent, tearHit_t &hit, idList<idVec3> &strays );
	int					PelletHoles( idAnimatedEntity *ent, const tearHit_t &hit, const idList<idVec3> &strays, carveHole_t *pits );
	static bool			RendPlan( idAFEntity_Base *ent, carveSlice_t &in, idVec3 &up );
	tearBody_t &		Body( idEntity *ent );
	tearArea_t &		Area( idAnimatedEntity *ent, const tearHit_t &hit, float radius );
	void				Add( idAnimatedEntity *ent, const tearHit_t &hit );
	void				Process( const tearHit_t &hit );
	void				ProcessBullets( const tearHit_t &hit );
	void				AddOutlet( idAnimatedEntity *ent, const idVec3 &start, const idVec3 &dir, float size );
	bool				MustWait( const tearHit_t &hit );
	void				Guts( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &dir );
	static int			OrganPlace( idAnimatedEntity *ent, jointHandle_t joint );	// idOrgan::place_t
	void				Organs( idAnimatedEntity *ent, jointHandle_t joint, const idVec3 &point, const idVec3 &dir, float radius );

	int					FindTask( const idEntity *ent ) const;
	void				CancelTasks( const idEntity *ent );
	tearBody_t *		FindBody( const idEntity *ent );
	bool				Saw( idAnimatedEntity *ent, const tearHit_t &hit, const idVec3 &through, float energy, bool mouse, const idVec3 *way );
	void				ThinkBlades( void );
	void				MouseSaw( idAnimatedEntity *ent, const tearHit_t &hit, const idVec3 &through, const idVec3 *way );
	void				FollowPath( idAnimatedEntity *ent );
	bool				StartSlash( idAnimatedEntity *ent );
	void				FinishSlash( idAnimatedEntity *ent, tearTask_t &task, carveResult_t &result );
	void				LinkHead( idAnimatedEntity *ent, const carveSlash_t &slash, int ordinal, bool cutToo );
	void				StartLinks( void );
	void				SetFlaps( idAnimatedEntity *ent );
	void				SaveFlaps( idAnimatedEntity *ent );
	void				SplitFlaps( idAFEntity_Base *ent, idAFEntity_Base *piece, const carveOp_t &farOp, int child, idList<afJointFrame_t> &frames );
	void				CloseFlaps( idAnimatedEntity *ent, const idDict &args, int slit );
	static int			Limbs( idAnimatedEntity *ent, int *limb, int *mode, int &head );
	void				KillOpened( idAnimatedEntity *ent, const idVec3 &dir, jointHandle_t joint );
	void				MoveFlaps( void );
	bool				KillBy( idAFEntity_Base *ent, const idVec3 &dir, jointHandle_t joint );
	void				MouseStep( const idVec3 &eye, const idMat3 &view, bool cuts, bool pulls );
	void				Pull( const idVec3 &eye, const idMat3 &view, bool pulls );
	static void			InitTearTask( tearTask_t &task, const tearHit_t &hit, float radius, bool off, float force );
	static void			SetLooks( idModelCarver *carver );
	static int			LookOf( const idEntity *ent, int kind );
	static float		FlowOf( int look );
	static void			ShapeWound( const idEntity *ent, carveHole_t &hole, int kind );
	void				SprayBlade( idAnimatedEntity *ent, const idVec3 &origin, const idVec3 &through, const idVec3 &way );
	void				Dangle( idAnimatedEntity *ent, idTornFlesh *piece, const tearTask_t &task, const carveResult_t &result );
	void				HurtJaw( idAnimatedEntity *ent, const tearHit_t &hit, float level );
	bool				LooseJaw( idAnimatedEntity *ent, float tilt );
	void				MoveJaws( void );
	void				Behead( idAnimatedEntity *head, const tearTask_t &from, int slit );
	void				TrimNeck( idAnimatedEntity *head );
	bool				StartTask( idAnimatedEntity *ent, tearTask_t &task, const carveJob_t &job );
	bool				FinishTask( int index );
	void				FinishTear( idAnimatedEntity *ent, tearTask_t &task, carveResult_t &result );
	void				SetModel( idAnimatedEntity *ent, idRenderModel *model );
	void				Bleed( idAnimatedEntity *ent, const carveOpening_t *openings, int numOpenings, float flow = 1.0f );

	static bool			MaySplit( idAnimatedEntity *ent );
	static bool			MayCut( idAnimatedEntity *ent, byte *canCut );
	static bool			SpineOnly( idAnimatedEntity *ent, byte *canCut );
	static jointHandle_t	LimbAbove( idAnimatedEntity *ent, jointHandle_t joint );
	void				Burst( idAnimatedEntity *ent, jointHandle_t limb, const idVec3 &dir, float raw, float radius, const tearHit_t *at, int more );
	void				BlowApart( idAnimatedEntity *ent, const idVec3 &dir, float damage, const idDict &damageDef );
	void				BurstLimbs( idAnimatedEntity *ent, const idVec3 &origin, int num, float damage, float radius );
	void				TearFlesh( idAnimatedEntity *ent, const idVec3 &origin, int num, float amount );
	static float		ThrowSpeed( float raw );
	static bool			IsLiving( const idAnimatedEntity *ent );
	static int			Zone( idAnimatedEntity *ent, jointHandle_t joint );
	void				Shred( idAnimatedEntity *ent, const idVec3 &origin, float damage );
	bool				GoThrough( idAnimatedEntity *ent, const tearHit_t &hit, float radius, float share );
	void				ProcessThrough( const tearHit_t &hit );
	void				ProcessBurst( const tearHit_t &hit );
	void				LimbGone( idAFEntity_Base *ent, int child, const idVec3 &dir );
	void				PartLost( idAFEntity_Base *ent, jointHandle_t joint, const idVec3 &dir );
	static bool			PlanSplit( idAFEntity_Base *ent, const carveCut_t &cut, splitPlan_t &plan );
	static bool			PlanLineSplit( idAFEntity_Base *ent, const carveCut_t &cut, splitPlan_t &plan );
	bool				StartSplit( idAFEntity_Base *ent, tearTask_t &task, const carveCut_t &cut );
	idCarvedPiece *		Split( idAFEntity_Base *ent, const carveCut_t &cut, const idVec3 &dir, float push, int slit, const carveResult_t &result );

	static void			AddOp( idDict &args, const carveOp_t &op );
	static bool			ReadOp( const char *text, carveOp_t &op );
	static void			ReadOps( const idDict &args, idList<carveOp_t> &ops );
};

extern idTearManager	tearManager;

/*
===============================================================================

	The part of a body that came off. The class has its older name, because savegames know it by that.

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

#endif /* !__GAME_TEAR_H__ */
