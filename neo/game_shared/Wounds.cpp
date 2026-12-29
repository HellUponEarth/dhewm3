/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "ai/AI.h"
#include "BloodFluid.h"
#include "Flesh.h"
#include "Gore.h"
#include "Tear.h"

// Wounds that match the weapon, jaws out of their joint and flesh that dangles. All of it belongs to idTearManager
// ( Tear.h ), which decides what tears; this file only decides what that looks like.
//
// A kind of weapon ( woundKind_t ) becomes a look: the shape of the hole, what its inside is made of, and a decal on the
// skin around it ( carveLook_t in renderer/CarveMesh.h ). To add a look, give it a row in woundLooks and its materials
// in the gore pack ( tools/gore/make_wounds.py ).

idCVar g_tearWounds( "g_tearWounds", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"wounds match the weapon: plasma chars, the shotgun shreds, explosions scorch, the chainsaw sprays blood along its blade (0 = all the same). A few hundred more triangles per wound" );
idCVar g_tearJaw( "g_tearJaw", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how often a hit in the face leaves the jaw hanging loose (0 = never)", 0.0f, 4.0f );
idCVar g_tearDangle( "g_tearDangle", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how much torn flesh stays dangling from the body by a strand (0 = all of it falls off)", 0.0f, 2.0f );

extern idCVar		g_tearDebug;

typedef struct woundLook_s {
	const char *	inside;
	const char *	rim;
	float			rimSize;		// 1 = the edge of the hole
	float			flow;			// blood, compared with an ordinary hole
} woundLook_t;

// Savegames have the numbers of these: add new ones at the end.
enum { LOOK_FLESH, LOOK_CHARRED, LOOK_PEPPERED, LOOK_SCORCHED, LOOK_BRUISED, NUM_LOOKS };

static const woundLook_t woundLooks[NUM_LOOKS] = {
	{ NULL,								NULL,								0.0f,	1.0f },
	{ "d3remaster/gore/wound_char",		"d3remaster/gore/rim_char",			2.0f,	0.25f },
	{ NULL,								"d3remaster/gore/rim_shot",			1.9f,	1.0f },
	{ NULL,								"d3remaster/gore/rim_scorch",		2.0f,	0.8f },
	{ NULL,								"d3remaster/gore/rim_bruise",		1.8f,	1.0f }
};

static const char *	JAW_KEY			= "jaw_loose";	// how crooked it hangs, in radians
static const float	JAW_MIN			= 0.2f;			// radians
static const float	JAW_MAX			= 1.0f;
static const int	JAW_STILL		= 30;			// frames

/*
====================
JawJoint
====================
*/
static jointHandle_t JawJoint( idAnimatedEntity *ent ) {
	static const char *names[] = { "Jaw", "Lojaw", "HEAD_Jaw" };
	jointHandle_t jaw = INVALID_JOINT;
	for ( int i = 0; i < 3 && jaw == INVALID_JOINT; i++ ) {
		jaw = ent->GetAnimator()->GetJointHandle( names[i] );
	}
	return jaw;
}

/*
===============================================================================

	Weapons

===============================================================================
*/

/*
====================
idTearManager::KindOf
====================
*/
int idTearManager::KindOf( const idDict &damageDef, int other ) {
	static const struct { const char *text; int kind; } names[] = {
		{ "chainsaw", WOUND_BLADE }, { "shotgun", WOUND_SHOTGUN },
		{ "plasma", WOUND_PLASMA }, { "bfg", WOUND_PLASMA }, { "burn", WOUND_PLASMA }, { "fire", WOUND_PLASMA },
		{ "rocket", WOUND_EXPLOSION }, { "grenade", WOUND_EXPLOSION }, { "explo", WOUND_EXPLOSION }, { "barrel", WOUND_EXPLOSION },
		{ "fists", WOUND_BLUNT }, { "flashlight", WOUND_BLUNT }, { "punch", WOUND_BLUNT }
	};
	static const char *kinds[WOUND_KINDS] = { "bullet", "shotgun", "plasma", "explosion", "blade", "blunt" };
	const char *key = damageDef.GetString( "wound" );
	for ( int i = 0; key[0] && i < WOUND_KINDS; i++ ) {
		if ( idStr::Icmp( key, kinds[i] ) == 0 ) {
			return i;
		}
	}
	const char *name = damageDef.GetString( "classname" );
	for ( size_t i = 0; i < sizeof( names ) / sizeof( names[0] ); i++ ) {
		if ( idStr::FindText( name, names[i].text, false ) >= 0 ) {
			return names[i].kind;
		}
	}
	return other;
}

/*
====================
idTearManager::TestKind
====================
*/
bool idTearManager::TestKind( const char *name ) {
	idDict def;
	def.Set( "wound", name );
	testKind = KindOf( def, WOUND_KINDS );
	if ( testKind == WOUND_KINDS ) {
		testKind = WOUND_BULLET;
		return false;
	}
	return true;
}

/*
====================
idTearManager::LookOf
====================
*/
int idTearManager::LookOf( const idEntity *ent, int kind ) {
	if ( !g_tearWounds.GetBool() ) {
		return LOOK_FLESH;
	}
	switch ( kind ) {
		case WOUND_PLASMA:		return idGoreManager::BloodOf( ent ) == BLOOD_RED ? LOOK_CHARRED : LOOK_SCORCHED;	// raw flesh is red
		case WOUND_SHOTGUN:		return LOOK_PEPPERED;
		case WOUND_EXPLOSION:	return LOOK_SCORCHED;
		case WOUND_BLUNT:		return LOOK_BRUISED;
		default:				return LOOK_FLESH;
	}
}

/*
====================
idTearManager::FlowOf
====================
*/
float idTearManager::FlowOf( int look ) {
	return look > 0 && look < NUM_LOOKS ? woundLooks[look].flow : 1.0f;
}

/*
====================
idTearManager::SetLooks

	Without the gore pack's materials a look is an ordinary hole.
====================
*/
void idTearManager::SetLooks( idModelCarver *carver ) {
	carveLook_t looks[NUM_LOOKS];
	for ( int i = 0; i < NUM_LOOKS; i++ ) {
		const woundLook_t &from = woundLooks[i];
		looks[i].inside = from.inside ? static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, from.inside, false ) ) : NULL;
		looks[i].rim = from.rim ? static_cast<const idMaterial *>( declManager->FindType( DECL_MATERIAL, from.rim, false ) ) : NULL;
		looks[i].rimSize = from.rimSize;
	}
	carver->SetLooks( looks, NUM_LOOKS );
}

/*
====================
idTearManager::ShapeWound

	hole is as deep, wide and torn as that of any weapon before
====================
*/
void idTearManager::ShapeWound( const idEntity *ent, carveHole_t &hole, int kind ) {
	hole.look = LookOf( ent, kind );
	if ( !g_tearWounds.GetBool() ) {
		return;
	}
	switch ( kind ) {
		case WOUND_PLASMA:			// a shallow crater, molten smooth
			hole.extents.x *= 0.75f;
			hole.noise = 0.1f;
			break;
		case WOUND_SHOTGUN:
			hole.noise = 0.36f;
			break;
		case WOUND_EXPLOSION:
			hole.extents.y *= 1.15f;
			hole.noise = 0.38f;
			break;
		case WOUND_BLUNT:
			hole.extents.x *= 0.7f;
			break;
		case WOUND_BULLET:			// deep and narrow
			hole.extents.x *= 1.15f;
			hole.extents.y *= 0.85f;
			hole.extents.z *= 0.85f;
			break;
		default:
			break;
	}
}

/*
====================
idTearManager::SprayBlade

	The chain runs out along the top of the blade and back along the bottom, and takes blood along: a flat fan in the plane
	of the blade, most of it back at whoever holds the saw.
====================
*/
void idTearManager::SprayBlade( idAnimatedEntity *ent, const idVec3 &origin, const idVec3 &through, const idVec3 &way ) {
	if ( !g_tearWounds.GetBool() ) {
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		// -1 = along the way of the blade, 1 = where it came from
		const float side = i ? 1.0f : -0.6f;
		const float turn = 0.25f + 0.9f * gameLocal.random.RandomFloat();
		idVec3 dir = -through * idMath::Cos( turn ) - way * ( side * idMath::Sin( turn ) );
		dir.Normalize();
		bloodFluid.Burst( ent, origin + dir * 2.0f, dir, 0.12f, 180.0f + 160.0f * gameLocal.random.RandomFloat(), i ? 2.0f : 1.0f );
	}
}

/*
===============================================================================

	Dangling flesh

===============================================================================
*/

/*
====================
idTearManager::HasJoint
====================
*/
bool idTearManager::HasJoint( const idAnimatedEntity *ent, jointHandle_t joint ) {
	joint = BaseJoint( ent, joint );
	const int num = ent->spawnArgs.GetInt( "carve_num" );
	for ( int i = 0; i < num; i++ ) {
		const char *text = ent->spawnArgs.GetString( va( "carve_op_%d", i ) );
		carveOp_t op;
		if ( idStr::Icmpn( text, "hole", 4 ) != 0 && ReadOp( text, op ) && op.split && !op.KeepsJoint( joint ) ) {
			return false;
		}
	}
	return joint >= 0;
}

/*
====================
idTearManager::StillHasJoint
====================
*/
bool idTearManager::StillHasJoint( const idAnimatedEntity *ent, jointHandle_t joint, int &ops ) {
	const int num = ent->spawnArgs.GetInt( "carve_num" );
	if ( num == ops ) {
		return true;
	}
	ops = num;
	return HasJoint( ent, joint );
}

/*
====================
idTearManager::NumDangling
====================
*/
int idTearManager::NumDangling( const idEntity *ent ) const {
	int num = 0;
	for ( int i = 0; i < flesh.Num(); i++ ) {
		const idTornFlesh *piece = flesh[i].GetEntity();
		num += piece && piece->Dangles( ent );
	}
	return num;
}

/*
====================
idTearManager::Dangle

	A piece was torn off. Maybe one strand of it holds on at the edge of the hole.
====================
*/
void idTearManager::Dangle( idAnimatedEntity *ent, idTornFlesh *piece, const tearTask_t &task, const carveResult_t &result ) {
	static const float chances[WOUND_KINDS] = { 0.35f, 0.7f, 0.2f, 0.7f, 0.4f, 0.3f };
	const bool burst = task.hit.limb != INVALID_JOINT;
	const float chance = ( chances[task.hit.kind] + ( burst ? 0.2f : 0.0f ) ) * g_tearDangle.GetFloat();
	if ( gameLocal.random.RandomFloat() >= chance || NumDangling( ent ) >= MAX_DANGLING ) {
		return;
	}
	const carveHalf_t &half = result.halves[0];
	int best = -1;
	for ( int i = 0; i < half.numOpenings; i++ ) {
		const carveOpening_t &o = half.openings[i];
		// not on the part that comes off
		if ( burst && ( o.center - result.cut.point ) * result.cut.normal > 0.0f ) {
			continue;
		}
		if ( o.radius > 1.0f && ( best < 0 || o.radius > half.openings[best].radius ) ) {
			best = i;
		}
	}
	if ( best < 0 ) {
		return;
	}
	const carveOpening_t &o = half.openings[best];
	const jointHandle_t joint = burst ? (jointHandle_t)result.cut.joint : (jointHandle_t)o.joint;
	idVec3 origin, bindOrigin;
	idMat3 axis, bindAxis;
	if ( !JointFrame( ent, joint, origin, axis ) || !HasJoint( ent, joint ) ) {
		return;
	}
	Carver()->BindPose( ent->GetRenderEntity()->hModel, joint, bindOrigin, bindAxis );
	const idMat3 toWorld = bindAxis.Transpose() * axis;
	idVec3 out = o.normal * toWorld;
	out.Normalize();
	// on the lower edge more often than not: there it hangs free and leaves the hole open
	idVec3 side = gameLocal.GetGravity();
	side.Normalize();
	side += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() ) * 0.9f;
	side -= out * ( side * out );
	side.Normalize();
	const idVec3 at = origin + ( o.center - bindOrigin ) * toWorld + side * ( o.radius * 0.8f );
	piece->Dangle( ent, joint, at, out, !burst );
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: flesh dangles from '%s' at %s\n", ent->name.c_str(), ent->animator.GetJointName( BaseJoint( ent, joint ) ) );
	}
}

/*
====================
idTearManager::Behead

	Most zombies wear their head as a model of its own, and that includes the neck. A blade that goes right through it below
	the mouth would only leave a slit there, because it is the body that comes apart: at the bone the head hangs on.
====================
*/
void idTearManager::Behead( idAnimatedEntity *head, const tearTask_t &from, int slit ) {
	const idAFAttachment *attached = static_cast<const idAFAttachment *>( head );
	const idRenderModel *model = head->animator.ModelHandle();
	const jointHandle_t jaw = JawJoint( head );
	idVec3 mouth;
	if ( !attached->GetBody() || !attached->GetBody()->IsType( idAFEntity_Base::Type ) || !model ||
		( jaw != INVALID_JOINT && Carver()->SkinCenter( model, jaw, mouth ) > 0 && from.op.hole.center.z > mouth.z + 1.0f ) ) {
		return;
	}
	idAFEntity_Base *body = static_cast<idAFEntity_Base *>( attached->GetBody() );
	const jointHandle_t neck = LimbAbove( body, attached->attachJoint );
	if ( neck == INVALID_JOINT || Zone( body, neck ) != ZONE_HEAD || FindTask( body ) >= 0 ) {
		return;
	}
	carveCut_t cut;
	memset( &cut, 0, sizeof( cut ) );
	cut.child = neck;
	cut.joint = body->animator.ModelDef()->JointParents()[neck];
	idVec3 top;
	idMat3 unused;
	const idRenderModel *bodyModel = body->GetRenderEntity()->hModel;
	Carver()->BindPose( bodyModel, neck, top, unused );
	Carver()->BindPose( bodyModel, (jointHandle_t)cut.joint, cut.point, unused );
	cut.normal = top - cut.point;
	if ( cut.normal.Normalize() < 0.5f ) {
		return;
	}
	cut.point = top - cut.normal * 0.5f;		// through what the shoulders have of a neck
	cut.seed = from.op.hole.seed;
	tearTask_t task = from;
	task.hit.Init( body, (jointHandle_t)cut.joint );
	task.hit.kind = from.hit.kind;
	task.slit = -1;
	if ( StartSplit( body, task, cut ) ) {
		CloseFlaps( head, head->spawnArgs, slit );
	}
}

/*
====================
idTearManager::TrimNeck

	The model of a head ends in points that are meant to be inside the collar, and it is hollow. Once it is off, it is cut
	straight there, which also closes it with flesh.
====================
*/
void idTearManager::TrimNeck( idAnimatedEntity *head ) {
	const idRenderModel *model = head->animator.ModelHandle();
	const jointHandle_t neck = head->animator.GetJointHandle( "neckcontrol" );
	const jointHandle_t jaw = JawJoint( head );
	const int numJoints = head->animator.NumJoints();
	if ( neck == INVALID_JOINT || !model || !CanTear( head ) || numJoints > MAX_CARVE_JOINTS ) {
		return;
	}
	idVec3 origin;
	idMat3 unused;
	Carver()->BindPose( model, neck, origin, unused );
	carveOp_t op;
	memset( &op, 0, sizeof( op ) );
	op.hole.axis.Identity();
	op.split = true;
	op.keepFar = true;
	op.fallback = neck;
	op.flaps.prev = -1;
	op.cut.joint = op.cut.child = neck;
	op.cut.seed = head->entityNumber;
	op.cut.point = origin + idVec3( 0.0f, 0.0f, 0.9f );
	op.cut.normal.Set( 0.0f, 0.0f, 1.0f );
	op.cut.through.Set( 1.0f, 0.0f, 0.0f );
	op.cut.numLine = 2;
	op.cut.line[0] = op.cut.point - idVec3( 0.0f, 20.0f, 0.0f );
	op.cut.line[1] = op.cut.point + idVec3( 0.0f, 20.0f, 0.0f );
	const int *parents = head->animator.ModelDef()->JointParents();
	for ( int j = 0; j < numJoints; j++ ) {
		op.SetKeepJoint( j );
		op.cut.side[j] = jaw != INVALID_JOINT && ( j == jaw || ( parents[j] >= 0 && op.cut.side[ parents[j] ] ) );		// the chin stays whole
	}
	tearHit_t hit;
	hit.Init( head, neck );
	links.Append( hit );
	linkOps.Append( op );
}

/*
===============================================================================

	Loose jaws

	The jaw joint swings like a pendulum on what is left of its muscles. It works on top of the animation or the ragdoll, so
	the living scream with it and severed heads have it too.

===============================================================================
*/

/*
====================
Turn

	right handed: v * matrix
====================
*/
static idMat3 Turn( const idVec3 &axis, float angle ) {
	const float s = idMath::Sin( angle ), c = idMath::Cos( angle );
	idMat3 mat;
	for ( int i = 0; i < 3; i++ ) {
		mat[i] = mat3_identity[i] * c + axis.Cross( mat3_identity[i] ) * s + axis * ( axis[i] * ( 1.0f - c ) );
	}
	return mat;
}

/*
====================
idTearManager::HurtJaw
====================
*/
void idTearManager::HurtJaw( idAnimatedEntity *ent, const tearHit_t &hit, float level ) {
	static const float chances[WOUND_KINDS] = { 0.3f, 0.75f, 0.1f, 0.6f, 0.0f, 0.5f };
	if ( g_tearJaw.GetFloat() <= 0.0f || level < 0.2f || Zone( ent, hit.joint ) != ZONE_HEAD || ent->spawnArgs.FindKey( JAW_KEY ) ) {
		return;
	}
	float chance = chances[hit.kind] * g_tearJaw.GetFloat();
	// right on it
	const char *name = ent->animator.GetJointName( BaseJoint( ent, hit.joint ) );
	if ( idStr::FindText( name, "jaw", false ) >= 0 || idStr::FindText( name, "lip", false ) >= 0 || idStr::FindText( name, "tongue", false ) >= 0 ) {
		chance *= 2.0f;
	}
	if ( gameLocal.random.RandomFloat() < chance ) {
		LooseJaw( ent, ( gameLocal.random.RandomFloat() < 0.5f ? -1.0f : 1.0f ) * ( 0.12f + 0.25f * gameLocal.random.RandomFloat() ) );
	}
}

/*
====================
idTearManager::LooseJaw

	tilt 0 = only when it was loose before: after a savegame, or on a part of a body that has one.
====================
*/
bool idTearManager::LooseJaw( idAnimatedEntity *ent, float tilt ) {
	if ( tilt == 0.0f ) {
		tilt = ent->spawnArgs.GetFloat( JAW_KEY );
	}
	if ( tilt == 0.0f || !Carver() || !ent->animator.ModelHandle() ) {
		return false;
	}
	looseJaw_t jaw;
	jaw.joint = JawJoint( ent );
	idVec3 center, origin, above;
	idMat3 axis, aboveAxis;
	const idRenderModel *model = ent->animator.ModelHandle();
	if ( jaw.joint == INVALID_JOINT || !HasJoint( ent, jaw.joint ) || Carver()->SkinCenter( model, jaw.joint, center ) < 8 ) {
		return false;
	}
	for ( int i = 0; i < jaws.Num(); i++ ) {
		if ( jaws[i].ent.GetEntity() == ent ) {
			return true;
		}
	}
	Carver()->BindPose( model, jaw.joint, origin, axis );
	const idVec3 chin = center - origin;
	const float length = chin.Length();
	jaw.parent = (jointHandle_t)ent->animator.ModelDef()->JointParents()[jaw.joint];
	if ( jaw.parent < 0 ) {
		return false;
	}
	Carver()->BindPose( model, jaw.parent, above, aboveAxis );
	jaw.toParent = axis * aboveAxis.Transpose();
	jaw.ops = -1;
	idVec3 front( chin.x, chin.y, 0.0f );
	if ( front.Normalize() < 0.3f * length ) {
		// a mouth that is wide open in the model: the head behind it tells where the front is
		front.Set( origin.x - above.x, origin.y - above.y, 0.0f );
		if ( front.Normalize() < 0.1f ) {
			return false;
		}
	}
	const idMat3 toJoint = axis.Transpose();
	jaw.ent = ent;
	jaw.chin = chin * toJoint;
	jaw.front = front * toJoint;
	jaw.hinge = front.Cross( idVec3( 0.0f, 0.0f, -1.0f ) ) * toJoint;
	jaw.tilt = tilt;
	jaw.angle = JAW_MIN;
	jaw.speed = 0.0f;
	jaw.lastPos.Zero();
	jaw.lastVel.Zero();
	jaw.still = 0;
	jaws.Append( jaw );
	ent->spawnArgs.SetFloat( JAW_KEY, tilt );
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: the jaw of '%s' hangs loose\n", ent->name.c_str() );
	}
	return true;
}

/*
====================
idTearManager::MoveJaws
====================
*/
void idTearManager::MoveJaws( void ) {
	const float dt = MS2SEC( idMath::ClampInt( 1, 34, gameLocal.time - gameLocal.previousTime ) );
	for ( int i = jaws.Num() - 1; i >= 0; i-- ) {
		looseJaw_t &jaw = jaws[i];
		idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( jaw.ent.GetEntity() );
		if ( !ent || ent->IsHidden() || ent->fl.isDormant ) {
			if ( !ent ) {
				jaws.RemoveIndex( i );
			}
			continue;
		}
		idVec3 origin, unused;
		idMat3 posed, head;
		if ( !StillHasJoint( ent, jaw.joint, jaw.ops ) || !JointFrame( ent, jaw.joint, origin, posed ) || !JointFrame( ent, jaw.parent, unused, head ) ) {
			ent->animator.ClearJoint( jaw.joint );
			jaws.RemoveIndex( i );
			continue;
		}
		const bool first = jaw.lastPos == vec3_origin;
		const idMat3 frame = jaw.toParent * head;
		const idVec3 velocity = ( origin - jaw.lastPos ) * ( 1.0f / dt );
		idVec3 push = ( jaw.lastVel - velocity ) * ( 0.4f / dt );
		if ( first || velocity.LengthSqr() > Square( 1500.0f ) ) {
			push.Zero();
		}
		const bool moved = ( origin - jaw.lastPos ).LengthSqr() > Square( 0.02f );
		jaw.lastPos = origin;
		jaw.lastVel = velocity;
		if ( !moved && jaw.still >= JAW_STILL ) {
			continue;
		}
		push.Truncate( 2500.0f );
		const idVec3 hinge = jaw.hinge * frame;
		const idVec3 arm = jaw.chin * Turn( jaw.hinge, jaw.angle ) * frame;
		const float length = Max( arm.Length(), 3.0f );
		const float weight = gameLocal.GetGravity().Length() / length;
		// what is left of the muscles holds the jaw at about 50 degrees when the head is upright
		const float spring = weight * 0.8f;
		const float accel = ( hinge.Cross( arm ) * ( gameLocal.GetGravity() + push ) ) / ( length * length ) - spring * ( jaw.angle - JAW_MIN ) - 0.7f * idMath::Sqrt( spring ) * jaw.speed;
		const float old = jaw.angle;
		jaw.speed = idMath::ClampFloat( -14.0f, 14.0f, jaw.speed + accel * dt );
		jaw.angle += jaw.speed * dt;
		if ( jaw.angle < JAW_MIN || jaw.angle > JAW_MAX ) {
			jaw.angle = idMath::ClampFloat( JAW_MIN, JAW_MAX, jaw.angle );
			jaw.speed *= -0.25f;
		}
		jaw.still = !moved && idMath::Fabs( jaw.angle - old ) < 0.001f ? jaw.still + 1 : 0;
		if ( first || jaw.angle != old ) {
			ent->animator.SetJointAxis( jaw.joint, JOINTMOD_LOCAL, Turn( jaw.hinge, jaw.angle ) * Turn( jaw.front, jaw.tilt * ( 0.4f + 0.6f * jaw.angle / JAW_MAX ) ) );
			ent->UpdateVisuals();
		}
	}
}

/*
====================
idTearManager::JawTest
====================
*/
void idTearManager::JawTest( idEntity *target ) {
	if ( target && target->IsType( idActor::Type ) && static_cast<idActor *>( target )->head.GetEntity() ) {
		target = static_cast<idActor *>( target )->head.GetEntity();
	}
	if ( !target || !target->IsType( idAnimatedEntity::Type ) || !LooseJaw( static_cast<idAnimatedEntity *>( target ), 0.25f ) ) {
		gameLocal.Printf( "jawTest: no jaw there\n" );
	}
}
