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
#include "idlib/geometry/JointTransform.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Actor.h"
#include "AFEntity.h"
#include "Game_local.h"
#include "BloodFluid.h"
#include "Bleeding.h"
#include "Player.h"
#include "ai/AI.h"
#include "Guts.h"
#include "Flesh.h"
#include "Tear.h"
#include "Sinew.h"
#include "GoreSounds.h"

// the chainsaw cuts a body open along the way it is moved, and the halves bend apart, sag
// and hang by their flesh until it gives way. It is a part of idTearManager.
//
// Every hit of the blade adds its damage to what the blade has left ( tearBlade_t ). As soon as that is enough for the next
// slit, a job of the engine's carving thread cuts it: it goes on from the end of the last one towards the blade, all the
// way through the body. See carveSlash_t for how a slit opens. Here each flap is a hinge with one angle, a spring for the
// flesh that still holds it, and gravity: a few multiplications per frame, and nothing once it is at rest.
//
// When the blade comes out on the far side, or is through a bone, all the slits become one cut and the body falls apart along
// it, wherever that is ( idCarveModel::CutAtLine, idTearManager::PlanLineSplit ). The skeleton has no say in that: each half
// is a body of its own afterwards, with the joints and the bits of joints that are on its side.
extern idCVar		g_tearDamage;
extern idCVar		g_tearBone;
extern idCVar		g_tearSize;
extern idCVar		g_tearSag;
extern idCVar		g_tearRip;
extern idCVar		g_tearCut;
extern idCVar		g_tearDebug;

static const int	MAX_SLITS		= 24;		// per body, each one adds up to two flaps
static const int	MAX_CUT_TASKS	= 6;
static const int	MAX_CUT_HOLES	= 40;
static const int	BLADE_TIME		= 700;		// ms without a hit until the next one is a new cut
static const float	SLIT_LENGTH		= 5.5f;
static const float	SLIT_MAX		= 9.0f;
static const float	DEADLY			= 0.45f;	// share of the head or the torso that is cut
static const float	FLESH_SAG		= 0.32f;	// radians a flap hangs down by its weight

/*
===============================================================================

	Flaps

===============================================================================
*/

/*
====================
TurnMatrix

	Turns a point to the right around the axis: p * mat
====================
*/
static idMat3 TurnMatrix( const idVec3 &axis, float angle ) {
	const float c = idMath::Cos( angle ), s = idMath::Sin( angle );
	idMat3 mat;
	for ( int i = 0; i < 3; i++ ) {
		idVec3 unit( 0.0f, 0.0f, 0.0f );
		unit[i] = 1.0f;
		mat[i] = unit * c + axis.Cross( unit ) * s + axis * ( axis[i] * ( 1.0f - c ) );
	}
	return mat;
}

/*
====================
idTearManager::FindBody
====================
*/
idTearManager::tearBody_t *idTearManager::FindBody( const idEntity *ent ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( bodies[i].ent.GetEntity() == ent ) {
			return &bodies[i];
		}
	}
	return NULL;
}

/*
====================
idTearManager::BaseJoint
====================
*/
jointHandle_t idTearManager::BaseJoint( const idAnimatedEntity *ent, jointHandle_t joint ) {
	idAnimator *animator = const_cast<idAnimatedEntity *>( ent )->GetAnimator();
	const int extra = joint - animator->NumJoints();
	if ( extra < 0 || animator->NumExtraJoints() == 0 || !Carver() ) {
		return joint;
	}
	const carveExtra_t *extras;
	const int num = Carver()->Extras( const_cast<idAnimatedEntity *>( ent )->GetRenderEntity()->hModel, &extras );
	return extra < num ? (jointHandle_t)extras[extra].base : (jointHandle_t)0;
}

/*
====================
idTearManager::SetFlaps

	The body has a new model: gives it as many joints as that has, and each new flap a place.
====================
*/
void idTearManager::SetFlaps( idAnimatedEntity *ent ) {
	renderEntity_t *re = ent->GetRenderEntity();
	const carveExtra_t *extras;
	const carveFlap_t *list;
	const int numExtras = Carver()->Extras( re->hModel, &extras );
	const int numFlaps = Carver()->Flaps( re->hModel, &list );
	ent->animator.SetExtraJoints( numExtras );
	ent->animator.GetJoints( &re->numJoints, &re->joints );
	if ( numFlaps == 0 ) {
		return;
	}
	tearBody_t &body = Body( ent );
	const char *saved = body.flaps.Num() == 0 ? ent->spawnArgs.GetString( "carve_flaps" ) : "";
	for ( int i = body.flaps.Num(); i < numFlaps; i++ ) {
		const carveFlap_t &from = list[i];
		flapState_t flap;
		memset( &flap, 0, sizeof( flap ) );
		idVec3 origin;
		idMat3 axis;
		Carver()->BindPose( re->hModel, from.joint, origin, axis );
		axis.TransposeSelf();
		flap.used = from.used;
		flap.joint = from.joint;
		flap.tip = ( from.tip - origin ) * axis;
		flap.axis = from.axis * axis;
		flap.center = ( from.center - origin ) * axis;
		flap.probe = ( from.probe - origin ) * axis;
		flap.limit = from.limit;
		flap.link = from.link;
		flap.speed = 1.0f;
		if ( saved[0] ) {
			flap.angle = (float)atof( saved );
			flap.locked = flap.angle < 0.0f;
			flap.angle = Max( flap.angle, 0.0f );
			flap.speed = 0.0f;
			saved = strchr( saved, ' ' );
			saved = saved ? saved + 1 : "";
		}
		body.flaps.Append( flap );
	}
	for ( int i = 0; i < body.flaps.Num(); i++ ) {
		body.flaps[i].outer = -1;
		int most = -1;
		for ( int e = 0; e < numExtras; e++ ) {
			for ( int f = 0; f < extras[e].num; f++ ) {
				// how many carry it: the more, the newer the joint
				if ( extras[e].flap[f] == i && f > most ) {
					most = f;
					body.flaps[i].outer = e;
				}
			}
		}
	}
	if ( numExtras > 0 && re->joints ) {
		PoseFlaps( ent, re->joints, ent->animator.NumJoints() );
	}
}

/*
====================
idTearManager::SaveFlaps

	The angles are only worth a line in the spawnArgs when nothing moves any more
====================
*/
void idTearManager::SaveFlaps( idAnimatedEntity *ent ) {
	const tearBody_t *body = FindBody( ent );
	idStr text;
	for ( int i = 0; body && i < body->flaps.Num(); i++ ) {
		text += va( "%.3f ", body->flaps[i].locked || body->flaps[i].closing ? -1.0f : body->flaps[i].angle );
	}
	ent->spawnArgs.Set( "carve_flaps", text );
}

/*
====================
idTearManager::PoseFlaps

	The animation or the ragdoll has moved the skeleton: puts the extra joints where the flaps are.
====================
*/
void idTearManager::PoseFlaps( idEntity *target, idJointMat *joints, int numJoints ) {
	const tearBody_t *body = FindBody( target );
	if ( !target || !target->IsType( idAnimatedEntity::Type ) || !Carver() ) {
		return;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( target );
	const renderEntity_t *re = ent->GetRenderEntity();
	const carveExtra_t *extras;
	const int numExtras = Min( Carver()->Extras( re->hModel, &extras ), ent->animator.NumExtraJoints() );
	const int numFlaps = body ? Min( body->flaps.Num(), MAX_SLITS * 2 ) : 0;

	idAnimatedEntity *owner = NULL;
	const tearBody_t *ownerBody = NULL;
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( ent )->GetBody() && static_cast<idAFAttachment *>( ent )->GetBody()->IsType( idAnimatedEntity::Type ) ) {
		owner = static_cast<idAnimatedEntity *>( static_cast<idAFAttachment *>( ent )->GetBody() );
		ownerBody = FindBody( owner );
	}
	idMat3 turn[MAX_SLITS * 2];
	idVec3 move[MAX_SLITS * 2];
	const idMat3 toModel = re->axis.Transpose();
	for ( int i = 0; i < numFlaps; i++ ) {
		const flapState_t *flap = &body->flaps[i];
		idVec3 tip, axis;
		turn[i].Identity();
		move[i].Zero();
		if ( flap->locked || flap->joint >= numJoints ) {
			continue;
		}
		if ( flap->link >= 0 ) {
			// turns with the flesh of the body it sits on
			idVec3 origin;
			idMat3 frame;
			if ( !ownerBody || flap->link >= ownerBody->flaps.Num() ) {
				continue;
			}
			flap = &ownerBody->flaps[flap->link];
			if ( flap->locked || !JointFrame( owner, flap->joint, origin, frame ) ) {
				continue;
			}
			tip = ( origin + flap->tip * frame - re->origin ) * toModel;
			axis = flap->axis * frame * toModel;
		} else {
			const idMat3 frame = joints[flap->joint].ToMat3();
			tip = joints[flap->joint].ToVec3() + flap->tip * frame;
			axis = flap->axis * frame;
		}
		if ( flap->angle == 0.0f ) {
			continue;
		}
		turn[i] = TurnMatrix( axis, flap->angle );
		move[i] = tip - tip * turn[i];
	}
	for ( int e = 0; e < numExtras; e++ ) {
		const carveExtra_t &extra = extras[e];
		idMat3 axis = joints[extra.base].ToMat3();
		idVec3 origin = joints[extra.base].ToVec3();
		for ( int f = extra.num - 1; f >= 0; f-- ) {
			if ( extra.flap[f] < numFlaps ) {
				axis *= turn[ extra.flap[f] ];
				origin = origin * turn[ extra.flap[f] ] + move[ extra.flap[f] ];
			}
		}
		joints[numJoints + e].SetRotation( axis );
		joints[numJoints + e].SetTranslation( origin );
	}
}

/*
====================
idTearManager::MoveFlaps
====================
*/
void idTearManager::MoveFlaps( void ) {
	const float dt = MS2SEC( USERCMD_MSEC );
	const idVec3 gravity = gameLocal.GetGravity();
	for ( int b = 0; b < bodies.Num(); b++ ) {
		tearBody_t &body = bodies[b];
		if ( body.flaps.Num() == 0 || !body.ent.GetEntity() ) {
			continue;
		}
		idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( body.ent.GetEntity() );
		const renderEntity_t *re = ent->GetRenderEntity();
		if ( ent->IsHidden() || !re->joints || ent->animator.NumExtraJoints() == 0 ) {
			continue;
		}
		const carveExtra_t *extras;
		const int numExtras = Carver()->Extras( re->hModel, &extras );
		bool moved = false, settled = false;
		for ( int i = 0; i < body.flaps.Num(); i++ ) {
			flapState_t &flap = body.flaps[i];
			if ( flap.link >= 0 ) {
				const idEntity *owner = ent->IsType( idAFAttachment::Type ) ? static_cast<idAFAttachment *>( ent )->GetBody() : NULL;
				const tearBody_t *ownerBody = owner ? FindBody( owner ) : NULL;
				const float angle = ownerBody && flap.link < ownerBody->flaps.Num() ? ownerBody->flaps[flap.link].angle : 0.0f;
				moved |= angle != flap.angle;
				flap.angle = angle;
				continue;
			}
			if ( flap.closing && !flap.locked ) {
				flap.angle *= 0.88f;
				flap.locked = flap.angle < 0.01f;
				flap.angle = flap.locked ? 0.0f : flap.angle;
				moved = true;
				continue;
			}
			idVec3 origin;
			idMat3 frame;
			if ( !flap.used || flap.locked || flap.outer < 0 || flap.outer >= numExtras || !JointFrame( ent, flap.joint, origin, frame ) ) {
				continue;
			}
			idVec3 tip = origin + flap.tip * frame, axis = flap.axis * frame;
			idVec3 center = origin + flap.center * frame, probe = origin + flap.probe * frame;
			// carried along by the ones it hangs on
			const carveExtra_t &extra = extras[flap.outer];
			int at = 0;
			while ( at < extra.num && extra.flap[at] != i ) {
				at++;
			}
			for ( int f = at - 1; f >= 0; f-- ) {
				const flapState_t &carrier = body.flaps[ extra.flap[f] ];
				if ( carrier.locked || carrier.angle == 0.0f || !JointFrame( ent, carrier.joint, origin, frame ) ) {
					continue;
				}
				const idVec3 hinge = origin + carrier.tip * frame;
				const idMat3 turn = TurnMatrix( carrier.axis * frame, carrier.angle );
				tip = hinge + ( tip - hinge ) * turn;
				center = hinge + ( center - hinge ) * turn;
				probe = hinge + ( probe - hinge ) * turn;
				axis *= turn;
			}
			// what a step or a fall does to it
			const idVec3 velocity = ( tip - flap.lastPos ) * ( 1.0f / dt );
			idVec3 push = ( flap.lastVel - velocity ) * ( 0.5f / dt );
			if ( flap.lastPos == vec3_origin || velocity.LengthSqr() > Square( 1500.0f ) ) {
				push.Zero();
			}
			const bool still = ( tip - flap.lastPos ).LengthSqr() < Square( 0.02f );
			flap.lastPos = tip;
			flap.lastVel = velocity;
			if ( still && flap.still >= 30 && flap.pull == 0.0f ) {
				continue;
			}
			push.Truncate( 1800.0f );
			const idVec3 arm = ( center - tip ) * TurnMatrix( axis, flap.angle );
			const float length = Max( ( arm - axis * ( arm * axis ) ).Length(), 2.0f );
			const float weight = gravity.Length() / length;
			// strong enough to hold the flap at the sag when all of its weight pulls it open, and a bit open by itself
			const float sag = FLESH_SAG * g_tearSag.GetFloat() * ( flap.limit > 1.0f ? 2.0f : 1.0f );
			const float spring = weight / sag;
			const float limit = Min( flap.limit * Max( g_tearSag.GetFloat(), 0.5f ), 1.6f ) * ( flap.pull != 0.0f ? 1.5f : 1.0f );
			float accel = ( axis.Cross( arm ) * ( gravity + push ) ) / ( length * length );
			accel += flap.pull - spring * ( flap.angle - 0.2f * sag ) - 0.8f * idMath::Sqrt( spring ) * flap.speed;
			const float before = flap.angle;
			flap.speed = idMath::ClampFloat( -12.0f, 12.0f, flap.speed + accel * dt );
			flap.angle += flap.speed * dt;
			if ( flap.angle < 0.0f || flap.angle > limit ) {
				flap.angle = idMath::ClampFloat( 0.0f, limit, flap.angle );
				flap.speed *= -0.2f;
			}
			if ( flap.angle > before + 0.0005f ) {
				trace_t tr;
				gameLocal.clip.TracePoint( tr, tip, tip + ( probe - tip ) * TurnMatrix( axis, flap.angle ), CONTENTS_SOLID, ent );
				if ( tr.fraction < 1.0f ) {
					flap.angle = before;		// lies on the floor
					flap.speed = Min( flap.speed, 0.0f );
				}
			}
			moved |= flap.angle != before;
			flap.still = still && idMath::Fabs( flap.angle - before ) < 0.0008f ? flap.still + 1 : 0;
			settled |= flap.still == 30;
			flap.pull = 0.0f;
		}
		if ( moved ) {
			PoseFlaps( ent, re->joints, ent->animator.NumJoints() );
			ent->UpdateVisuals();
		}
		if ( settled ) {
			SaveFlaps( ent );
		}
	}
}

/*
====================
idTearManager::SplitFlaps

	The part that comes off may have hung on a flap. Its skeleton doesn't know: the new body starts where the flap was, and is
	straight again there.
====================
*/
void idTearManager::SplitFlaps( idAFEntity_Base *ent, idAFEntity_Base *piece, const carveOp_t &farOp, int child, idList<afJointFrame_t> &frames ) {
	const tearBody_t *from = FindBody( ent );
	tearBody_t *to = FindBody( piece );
	if ( !from || !to || to->flaps.Num() == 0 ) {
		return;
	}
	bool carried = false;
	for ( int i = 0; i < to->flaps.Num() && i < from->flaps.Num(); i++ ) {
		to->flaps[i].angle = from->flaps[i].angle;
		to->flaps[i].speed = from->flaps[i].speed;
		to->flaps[i].lastPos.Zero();
		if ( !farOp.KeepsJoint( to->flaps[i].joint ) ) {
			carried |= to->flaps[i].angle > 0.0f;
			to->flaps[i].locked = true;
			to->flaps[i].angle = 0.0f;
		}
	}
	const renderEntity_t *re = ent->GetRenderEntity();
	const carveExtra_t *extras;
	const int numExtras = Carver()->Extras( re->hModel, &extras );
	int best = -1;
	for ( int e = 0; e < numExtras && carried; e++ ) {
		if ( extras[e].base == child && ( best < 0 || extras[e].num > extras[best].num ) ) {
			best = e;
		}
	}
	idVec3 origin, newOrigin;
	idMat3 axis, newAxis;
	if ( best >= 0 && JointFrame( ent, child, origin, axis ) && JointFrame( ent, ent->animator.NumJoints() + best, newOrigin, newAxis ) ) {
		const idMat3 turn = axis.Transpose() * newAxis;
		for ( int i = 0; i < frames.Num(); i++ ) {
			frames[i].origin = newOrigin + ( frames[i].origin - origin ) * turn;
			frames[i].axis *= turn;
		}
	}
	SaveFlaps( piece );
}

/*
====================
idTearManager::CloseFlaps

	The body came apart along the cut that ended with this slit. The halves hang on nothing any more, so they straighten up.
====================
*/
void idTearManager::CloseFlaps( idAnimatedEntity *ent, const idDict &args, int slit ) {
	tearBody_t *body = slit >= 0 ? FindBody( ent ) : NULL;
	if ( !body ) {
		return;
	}
	idList<carveOp_t> ops;
	ReadOps( args, ops );
	idList<int> prev;
	for ( int i = 0; i < ops.Num(); i++ ) {
		if ( !ops[i].split && ops[i].slash ) {
			prev.Append( ops[i].flaps.prev );
		}
	}
	for ( int s = slit; s >= 0 && s < prev.Num(); s = prev[s] < s ? prev[s] : -1 ) {
		for ( int f = s * 2; f < s * 2 + 2 && f < body->flaps.Num(); f++ ) {
			body->flaps[f].closing = true;
		}
	}
	SaveFlaps( ent );
}

/*
===============================================================================

	The blade

===============================================================================
*/

/*
====================
idTearManager::KillBy

	Nobody lives without a head, a leg or half of the body. False when the monster is another model now, or gone.
====================
*/
bool idTearManager::KillBy( idAFEntity_Base *ent, const idVec3 &dir, jointHandle_t joint ) {
	if ( !ent->IsType( idActor::Type ) || ent->health <= 0 || Zone( ent, joint ) == ZONE_ARM ) {
		return true;
	}
	// on the ground without a leg it can still crawl
	if ( ent->IsType( idAI::Type ) && static_cast<idAI *>( ent )->WoundReact().SurvivesLoss( BaseJoint( ent, joint ) ) ) {
		return true;
	}
	idActor *actor = static_cast<idActor *>( ent );
	const idRenderModel *model = ent->GetRenderEntity()->hModel;
	idEntity *attacker = Body( ent ).attacker.GetEntity();
	if ( !attacker ) {
		attacker = gameLocal.GetLocalPlayer();
	}
	const int damage = actor->health;
	actor->health = 0;
	actor->Killed( attacker, attacker, damage, dir, BaseJoint( ent, joint ) );
	return !ent->IsHidden() && ent->GetRenderEntity()->hModel == model;
}

/*
====================
idTearManager::KillOpened

	The same for a head model of its own, and wherever the blade ended up: an arm in the way saves nobody
====================
*/
void idTearManager::KillOpened( idAnimatedEntity *ent, const idVec3 &dir, jointHandle_t joint ) {
	idEntity *owner = ent;
	if ( ent->IsType( idAFAttachment::Type ) ) {
		owner = static_cast<idAFAttachment *>( ent )->GetBody();
		joint = static_cast<idAFAttachment *>( ent )->attachJoint;
	}
	if ( !owner || !owner->IsType( idAFEntity_Base::Type ) ) {
		return;
	}
	idAFEntity_Base *body = static_cast<idAFEntity_Base *>( owner );
	const int *parents = body->animator.ModelDef()->JointParents();
	joint = BaseJoint( body, joint );
	while ( Zone( body, joint ) == ZONE_ARM && parents[joint] >= 0 ) {
		joint = (jointHandle_t)parents[joint];
	}
	KillBy( body, dir, joint );
}

/*
====================
idTearManager::Saw

	The blade is in the body here. through: where it points, world space. way: where it came from, when that is known.
	False when this body can't be cut open.
====================
*/
bool idTearManager::Saw( idAnimatedEntity *ent, const tearHit_t &hit, const idVec3 &through, float energy, bool mouse, const idVec3 *way ) {
	idVec3 origin, bindOrigin;
	idMat3 axis, bindAxis;
	if ( ent->IsType( idActor::Type ) && static_cast<idActor *>( ent )->finalBoss ) {
		return false;
	}
	if ( IsCutOff( ent, hit.joint ) || !JointFrame( ent, hit.joint, origin, axis ) || ent->spawnArgs.GetInt( "carve_num" ) >= MAX_CUT_HOLES ) {
		return false;
	}
	Carver()->BindPose( ent->GetRenderEntity()->hModel, hit.joint, bindOrigin, bindAxis );
	const idMat3 toBind = axis.Transpose() * bindAxis;
	const idVec3 contact = bindOrigin + hit.localOrigin * bindAxis;

	// a separate head that was being cut a moment ago: the cut goes on into the neck
	bool fromHead = false;
	idVec3 headDir( 0.0f, 0.0f, -1.0f );
	if ( ent->IsType( idActor::Type ) && static_cast<idActor *>( ent )->head.GetEntity() ) {
		const tearBody_t *head = FindBody( static_cast<idActor *>( ent )->head.GetEntity() );
		if ( head && head->blade.started && gameLocal.time - head->blade.time < BLADE_TIME ) {
			fromHead = head->blade.last.sides != 0;
			headDir = head->blade.worldDir;
		}
	}
	tearBlade_t &blade = Body( ent ).blade;
	// The way of the blade is kept in the bind pose. In a crouched body the same line points elsewhere for the chest than for
	// the hips, and a cut that keeps the direction of the chest runs out of the belly instead of down into the legs.
	const jointHandle_t before = blade.active ? BaseJoint( ent, blade.joint ) : INVALID_JOINT, now = BaseJoint( ent, hit.joint );
	if ( blade.active && before != now ) {
		idVec3 unused;
		idMat3 oldAxis, newAxis, oldBind, newBind;
		if ( JointFrame( ent, before, unused, oldAxis ) && JointFrame( ent, now, unused, newAxis ) ) {
			Carver()->BindPose( ent->GetRenderEntity()->hModel, before, unused, oldBind );
			Carver()->BindPose( ent->GetRenderEntity()->hModel, now, unused, newBind );
			const idMat3 turn = oldBind.Transpose() * oldAxis * newAxis.Transpose() * newBind;
			blade.through *= turn;
			blade.dir *= turn;
			blade.through.Normalize();
			blade.dir -= blade.through * ( blade.dir * blade.through );
			blade.dir.Normalize();
		}
	}
	idVec3 step = contact - blade.contact;
	step -= blade.through * ( step * blade.through );
	if ( !blade.active || blade.mouse != mouse || gameLocal.time - blade.time > BLADE_TIME || step.LengthSqr() > Square( mouse ? 30.0f : 16.0f ) ) {
		memset( &blade, 0, sizeof( blade ) );
		blade.active = true;
		blade.mouse = mouse;
		blade.prev = -1;
		blade.from = contact;
		blade.through = through * toBind;
		blade.through.Normalize();
		blade.open = blade.head = fromHead && headDir.z < -0.4f;
		idVec3 dir = blade.open ? headDir : way ? *way : gameLocal.GetGravity();
		const int zone = Zone( ent, hit.joint );
		if ( !way && ( zone == ZONE_ARM || zone == ZONE_LEGS ) ) {
			// nobody moves it: across the bone, downwards
			const int joint = BaseJoint( ent, hit.joint ), parent = ent->animator.ModelDef()->JointParents()[joint];
			idVec3 a, b;
			idMat3 unused;
			if ( parent >= 0 && JointFrame( ent, joint, a, unused ) && JointFrame( ent, parent, b, unused ) && ( a - b ).LengthSqr() > 1.0f ) {
				const idVec3 across = ( a - b ).Cross( through );
				dir = across * gameLocal.GetGravity() < 0.0f ? -across : across;
			}
		}
		dir -= through * ( dir * through );
		if ( dir.Normalize() < 0.05f ) {
			idVec3 unused;
			through.NormalVectors( dir, unused );
		}
		blade.dir = dir * toBind;
		blade.dir -= blade.through * ( blade.dir * blade.through );
		blade.dir.Normalize();
		// where an older cut ends, that one goes on
		idList<carveOp_t> ops;
		ReadOps( ent->spawnArgs, ops );
		int ordinal = 0;
		float nearest = Square( 7.0f );
		for ( int i = 0; i < ops.Num(); i++ ) {
			if ( ops[i].split || !ops[i].slash ) {
				continue;
			}
			const carveSlash_t &old = ops[i].flaps;
			idVec3 gap = old.tip - contact;
			gap -= blade.through * ( gap * blade.through );
			if ( old.sides == 3 && old.link < 0 && !old.all && gap.LengthSqr() < nearest && ( !way || old.dir * blade.dir > 0.3f ) ) {
				nearest = gap.LengthSqr();
				blade.started = true;
				blade.prev = ordinal;
				blade.last = old;
				blade.rag = ops[i].hole.rag;
				blade.dir = old.dir;
			}
			ordinal++;
		}
	}
	if ( mouse && way ) {
		// where the skin was hit jumps from one part of a bent body to the next, the way of the mouse doesn't
		idVec3 dir = *way * toBind;
		dir -= blade.through * ( dir * blade.through );
		if ( dir.Normalize() > 1e-5f && ( !blade.started || dir * blade.dir > -0.3f ) ) {
			blade.dir = dir;
		}
	}
	blade.contact = contact;
	blade.joint = hit.joint;
	blade.time = gameLocal.time;
	blade.energy += energy;
	blade.spent += energy;
	blade.worldDir = blade.dir * toBind.Transpose();
	SprayBlade( ent, origin + hit.localOrigin * axis, through, blade.worldDir );
	return true;
}

/*
====================
idTearManager::Limbs

	Where arms, legs and the neck begin.
====================
*/
int idTearManager::Limbs( idAnimatedEntity *ent, int *limb, int *mode, int &head ) {
	const int numJoints = Min( ent->animator.NumJoints(), MAX_CARVE_JOINTS );
	const int *parents = ent->animator.ModelDef()->JointParents();
	int num = 0;
	head = -1;
	for ( int j = 1; j < numJoints && num < MAX_SLASH_LIMBS && ent->IsType( idActor::Type ); j++ ) {
		const int z = Zone( ent, (jointHandle_t)j );
		if ( z == ZONE_BODY || parents[j] < 0 || Zone( ent, (jointHandle_t)parents[j] ) == z ) {
			continue;
		}
		// the hips of some monsters count as legs, and everything hangs on them
		bool torso = false;
		byte below[MAX_CARVE_JOINTS];
		for ( int k = 0; k < numJoints; k++ ) {
			below[k] = k == j || ( parents[k] >= 0 && below[ parents[k] ] );
			torso |= below[k] && Zone( ent, (jointHandle_t)k ) == ZONE_BODY;
		}
		if ( !torso ) {
			head = z == ZONE_HEAD && head < 0 ? num : head;
			limb[num] = j;
			mode[num++] = z == ZONE_LEGS ? SLASH_LIMB_FIXED : SLASH_LIMB_RIGID;
		}
	}
	if ( ent->IsType( idActor::Type ) || !ent->IsType( idAFEntity_Base::Type ) || !static_cast<idAFEntity_Base *>( ent )->af.IsLoaded() ) {
		return num;
	}
	// A part of a body has no zones. There, every row of ragdoll bodies that doesn't branch is a limb.
	const idAF &af = static_cast<idAFEntity_Base *>( ent )->af;
	if ( af.jointBody.Num() < numJoints ) {
		return 0;
	}
	int start[64], parent[64], children[64];
	const int numBodies = Min( af.physicsObj.GetNumBodies(), 64 );
	for ( int b = 0; b < numBodies; b++ ) {
		start[b] = -1;
		parent[b] = children[b] = 0;
	}
	for ( int m = 0; m < af.jointMods.Num(); m++ ) {
		const int b = af.jointMods[m].bodyId;
		if ( b <= 0 || b >= numBodies ) {
			continue;
		}
		int p = start[b] = af.jointMods[m].jointHandle;
		while ( p >= 0 && ( af.jointBody[p] < 0 || af.jointBody[p] == b ) ) {
			p = parents[p];
		}
		parent[b] = p >= 0 ? Min( af.jointBody[p], numBodies - 1 ) : 0;
		children[ parent[b] ]++;
	}
	for ( int b = 1; b < numBodies && num < MAX_SLASH_LIMBS; b++ ) {
		bool row = start[b] >= 0 && children[b] < 2;
		for ( int c = 1; c < numBodies && row; c++ ) {
			int p = c;
			for ( int i = 0; i < numBodies && p > 0 && p != b; i++ ) {
				p = parent[p];
			}
			row = p != b || children[c] < 2;
		}
		const int p = parent[b];
		if ( row && ( p == 0 || children[p] > 1 ) ) {
			limb[num] = start[b];
			mode[num++] = SLASH_LIMB_RIGID;
		}
	}
	return num;
}

/*
====================
idTearManager::StartSlash
====================
*/
bool idTearManager::StartSlash( idAnimatedEntity *ent ) {
	tearBody_t *body = FindBody( ent );
	if ( !body || !CanTear( ent ) || IsCutOff( ent, body->blade.joint ) || body->flaps.Num() >= MAX_SLITS * 2 || ent->spawnArgs.GetInt( "carve_num" ) >= MAX_CUT_HOLES ) {
		return false;
	}
	tearBlade_t &blade = body->blade;
	const int zone = Zone( ent, blade.joint );
	const bool vital = IsLiving( ent ) && zone != ZONE_ARM;
	const float cost = blade.mouse ? 0.0f : vital ? FullHealth( ent ) * g_tearDamage.GetFloat() * 0.5f : Strength( ent ) * 0.35f;
	if ( blade.energy < cost ) {
		return true;
	}
	if ( vital && !blade.mouse && blade.coverage > DEADLY * 0.7f && blade.spent < FullHealth( ent ) * 0.6f ) {
		return true;		// the next one kills, and it has not taken enough for that yet
	}
	carveJob_t job;
	memset( &job, 0, sizeof( job ) );
	if ( ( job.flesh = FleshMaterial( ent->spawnArgs ) ) == NULL ) {
		return false;
	}
	carveSlice_t &in = job.blade;
	in.through = blade.through;
	in.dir = blade.dir;
	in.length = SLIT_LENGTH;
	// The first point in sight can be far from the edge: a lowered head hides the chest that the blade goes through as well.
	in.maxEntry = blade.enters ? 100.0f : 15.0f;
	in.prev = -1;
	in.headLimb = -1;
	in.point = blade.contact;
	if ( blade.started ) {
		idVec3 way = blade.contact - blade.last.tip;
		way -= blade.through * ( way * blade.through );
		const float dist = way.Normalize();
		// a swing that is over goes all the way to where it ended
		const float enough = blade.mouse && gameLocal.time - blade.time > 50 ? 1.0f : 4.0f;
		const bool ahead = dist > enough && way * blade.dir > 0.1f;
		if ( ahead ) {
			// it turns, but not on the spot
			in.dir = blade.dir * 0.6f + way;
			in.dir.Normalize();
			in.length = idMath::ClampFloat( enough, SLIT_MAX, dist );
			blade.steps = 0;
		} else if ( blade.mouse || ++blade.steps > 6 ) {
			blade.steps = Min( blade.steps, 7 );
			return true;		// waits for the blade to move on
		}
		in.prev = blade.prev;
		in.last = blade.last;
	} else {
		idVec3 way = blade.contact - blade.from;
		way -= blade.through * ( way * blade.through );
		const float dist = way.Normalize();
		if ( dist > 2.5f && ( !blade.mouse || way * blade.dir > 0.1f ) ) {
			in.dir = blade.mouse ? blade.dir * 0.6f + way : way;
			in.dir.Normalize();
			in.point = blade.from;
			in.length = Min( dist + 1.0f, SLIT_MAX );
		} else if ( blade.mouse ) {
			return true;
		} else {
			in.anyDir = ( zone == ZONE_BODY || zone == ZONE_HEAD ) && !blade.open;
			in.length = 4.0f;
		}
		in.open = blade.open;
	}
	in.rag = g_tearRip.GetFloat();
	if ( in.prev >= 0 ) {
		in.rag = blade.rag;
	}
	job.numTies = g_tearRip.GetFloat() > 0.0f ? 4 : 0;
	in.canSever = g_tearBone.GetFloat() > 0.0f && MaySplit( ent );
	if ( in.canSever ) {
		MayCut( ent, job.canCut );
		in.hold = vital && !blade.mouse && blade.spent < FullHealth( ent ) * 0.6f;
		if ( in.hold ) {
			memset( job.canCut, 0, sizeof( job.canCut ) );		// a leg or the spine is not cut in one go
		}
		const idAF &af = static_cast<idAFEntity_Base *>( ent )->af;
		for ( int j = 0; j < ent->animator.NumJoints(); j++ ) {
			in.body[j] = (byte)idMath::ClampInt( 0, 63, af.jointBody[j] );
		}
		// the way it came
		idList<carveOp_t> ops;
		ReadOps( ent->spawnArgs, ops );
		idList<int> slits;
		for ( int i = 0; i < ops.Num(); i++ ) {
			if ( !ops[i].split && ops[i].slash ) {
				slits.Append( i );
			}
		}
		idList<idVec3> way;
		in.lineThrough = in.through * in.length;
		for ( int s = in.prev; s >= 0 && s < slits.Num() && way.Num() < MAX_CUT_LINE - 2; ) {
			const carveOp_t &op = ops[ slits[s] ];
			in.lineThrough += op.hole.axis[0] * op.hole.extents[1];
			way.Append( op.flaps.tip );
			if ( op.flaps.prev < 0 || op.flaps.prev >= s ) {
				way.Append( op.hole.center * 2.0f - op.flaps.tip );
				break;
			}
			s = op.flaps.prev;
		}
		for ( int i = way.Num() - 1; i >= 0; i-- ) {
			in.line[in.numLine++] = way[i];
		}
	}

	in.numLimbs = Limbs( ent, in.limb, in.limbMode, in.headLimb );
	tearTask_t task;
	memset( &task.op, 0, sizeof( task.op ) );
	task.step = STEP_SLASH;
	task.hit.Init( ent, blade.joint );
	task.radius = 0.0f;
	task.off = true;
	task.force = 1.0f;
	task.dir = blade.worldDir;
	task.push = 90.0f;
	job.slice = true;
	job.numOps = 1;
	job.boneScale = 0.0f;
	blade.energy = Max( blade.energy - cost, 0.0f );
	blade.dir = in.dir;
	return StartTask( ent, task, job );
}

/*
====================
idTearManager::FinishSlash
====================
*/
void idTearManager::FinishSlash( idAnimatedEntity *ent, tearTask_t &task, carveResult_t &result ) {
	const carveHalf_t &half = result.halves[0];
	if ( task.step == STEP_LINK ) {
		if ( half.model ) {
			AddOp( ent->spawnArgs, task.op );
			SetModel( ent, half.model );
		}
		return;
	}
	const sliceResult_t &cut = result.sliced;
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: cut in '%s' at %s: %s, %.0f%% through%s%s, %d joints; %.1f ms on the thread\n", ent->name.c_str(), ent->animator.GetJointName( BaseJoint( ent, task.hit.joint ) ),
			!cut.cut || !half.model ? "nothing" : cut.opens ? "open" : "gash", cut.coverage * 100.0f, result.flaps.child > 0 ? va( ", bone of %s", ent->animator.GetJointName( (jointHandle_t)result.flaps.child ) ) : "",
			cut.sever ? ", comes off" : cut.through ? ", out on the far side" : "", ent->GetRenderEntity()->numJoints, result.msec );
	}
	if ( !cut.cut || !half.model ) {
		if ( half.model ) {
			Carver()->Free( half.model );
		}
		tearBlade_t &blade = Body( ent ).blade;
		if ( blade.mouse && !blade.started && blade.active ) {
			blade.from = blade.contact;		// a bad place to start, the next one can be better
		} else {
			blade.active = false;
		}
		return;
	}
	task.op.split = false;
	task.op.slash = true;
	task.op.hole = result.slit;
	task.op.flaps = result.flaps;
	AddOp( ent->spawnArgs, task.op );
	SetModel( ent, half.model );
	Bleed( ent, half.openings, half.numOpenings );
	idVec3 origin;
	idMat3 axis;
	if ( JointFrame( ent, task.hit.joint, origin, axis ) ) {
		goreSounds.Play( GORE_CUT, origin );
	}
	int ordinal;
	bool head, mouse;
	{
		tearBody_t &body = Body( ent );
		ordinal = body.flaps.Num() / 2 - 1;
		body.blade.started = true;
		body.blade.prev = ordinal;
		body.blade.last = result.flaps;
		body.blade.rag = result.slit.rag;
		body.blade.coverage = cut.opens ? cut.coverage : 0.0f;
		if ( body.blade.mouse ) {
			body.blade.time = gameLocal.time;	// a slow machine still finishes the cut of a swing that is over
		}
		body.blade.dir = result.flaps.dir;
		head = body.blade.head;
		mouse = body.blade.mouse;
		if ( cut.through ) {
			body.blade.active = false;
		}
		if ( mouse && ( cut.through || result.haveCut ) ) {
			// one part is cut through, the next one of a crouched body is behind it: the blade is in that already
			for ( int i = 0; i < body.path.Num(); i++ ) {
				body.path[i].enters = true;
			}
			mouseEnters |= mouseEnt.GetEntity() == ent;
		}
	}
	idSinews::Create( ent, ent, result.ties, result.numTies, 0.8f );
	if ( result.flaps.sides != 0 ) {
		LinkHead( ent, result.flaps, ordinal, head );
	}
	const jointHandle_t joint = BaseJoint( ent, task.hit.joint );
	if ( cut.opens && cut.coverage > 0.35f ) {
		Guts( ent, joint, task.dir );
	}
	if ( result.haveCut ) {
		// It takes another job to part it, which kills whoever loses more than an arm.
		Body( ent ).blade.active = false;
		task.slit = ordinal;
		if ( StartSplit( static_cast<idAFEntity_Base *>( ent ), task, result.cut ) ) {
			return;
		}
	}
	if ( ent->IsType( idAFAttachment::Type ) && cut.opens && ( cut.through || result.flaps.child > 0 ) ) {
		Behead( ent, task, ordinal );
	}
	// Who has the head or the chest in two halves is dead. In the test mode that waits until the cut is finished ( ThinkBlades ),
	// so that the body holds still for it.
	bool vital = cut.torso || ent->IsType( idAFAttachment::Type );
	for ( int i = 0; i < result.flaps.numLimbs; i++ ) {
		vital |= result.flaps.limbMode[i] == SLASH_LIMB_OWN && Zone( ent, (jointHandle_t)result.flaps.limb[i] ) != ZONE_ARM;
	}
	vital &= ( cut.opens && cut.coverage >= DEADLY ) || result.flaps.child > 0;
	if ( vital && IsLiving( ent ) ) {
		tearBody_t &body = Body( ent );
		body.opened = true;
		body.openDir = task.dir;
		body.openJoint = result.flaps.child > 0 ? (jointHandle_t)result.flaps.child : joint;
		if ( !mouse ) {
			body.blade.active = false;
		}
	}
}

/*
====================
idTearManager::LinkHead

	Many monsters have their head as a model of its own. It has to go along with the half of the neck it sits on, or come
	apart with it when the cut started up there.
====================
*/
void idTearManager::LinkHead( idAnimatedEntity *ent, const carveSlash_t &slash, int ordinal, bool cutToo ) {
	idEntity *target = ent->IsType( idActor::Type ) ? static_cast<idActor *>( ent )->head.GetEntity() : NULL;
	if ( !target || !target->IsType( idAFAttachment::Type ) || !CanTear( static_cast<idAnimatedEntity *>( target ) ) ) {
		return;
	}
	idAFAttachment *head = static_cast<idAFAttachment *>( target );
	const int neck = head->attachJoint;
	const int *parents = ent->animator.ModelDef()->JointParents();
	bool below = false;
	for ( int j = neck; j > 0 && slash.child > 0; j = parents[j] ) {
		below |= j == slash.child;
	}
	idVec3 bindOrigin, origin, headBindOrigin, headOrigin;
	idMat3 bindAxis, axis, headBindAxis, headAxis;
	if ( !JointFrame( ent, neck, origin, axis ) || !JointFrame( head, 0, headOrigin, headAxis ) ) {
		return;
	}
	Carver()->BindPose( ent->GetRenderEntity()->hModel, neck, bindOrigin, bindAxis );
	if ( ( slash.child > 0 && !below ) || ( slash.child == 0 && ( bindOrigin - slash.tip ) * slash.dir > -0.5f ) ) {
		return;			// stays where it is
	}
	Carver()->BindPose( head->GetRenderEntity()->hModel, 0, headBindOrigin, headBindAxis );
	const idMat3 toWorld = bindAxis.Transpose() * axis, toHead = headAxis.Transpose() * headBindAxis;
	const idMat3 turn = toWorld * toHead;
	const idVec3 tip = origin + ( slash.tip - bindOrigin ) * toWorld;

	carveOp_t op;
	memset( &op, 0, sizeof( op ) );
	op.slash = true;
	op.hole.axis.Identity();
	op.flaps = slash;
	op.flaps.tip = headBindOrigin + ( tip - headOrigin ) * toHead;
	op.flaps.dir = slash.dir * turn;
	op.flaps.normal = slash.normal * turn;
	op.flaps.child = 0;
	op.flaps.all = below;
	op.flaps.sides = below ? 1 : 3;
	op.flaps.link = ordinal;
	op.flaps.numLimbs = 1;
	op.flaps.limb[0] = 0;
	op.flaps.limbMode[0] = cutToo ? SLASH_LIMB_OWN : SLASH_LIMB_RIGID;
	const tearBody_t *headBody = FindBody( head );
	op.flaps.prev = cutToo && headBody ? headBody->flaps.Num() / 2 - 1 : -1;
	tearHit_t link;
	link.Init( head, (jointHandle_t)0 );
	links.Append( link );
	linkOps.Append( op );
}

/*
====================
idTearManager::StartLinks
====================
*/
void idTearManager::StartLinks( void ) {
	for ( int i = 0; i < links.Num() && tasks.Num() < MAX_CUT_TASKS; ) {
		idAnimatedEntity *head = static_cast<idAnimatedEntity *>( links[i].ent.GetEntity() );
		if ( head && FindTask( head ) >= 0 ) {
			i++;
			continue;
		}
		tearTask_t task;
		task.step = STEP_LINK;
		task.hit = links[i];
		task.op = linkOps[i];
		task.radius = 0.0f;
		task.off = false;
		task.force = 0.0f;
		task.dir.Zero();
		task.push = 0.0f;
		links.RemoveIndex( i );
		linkOps.RemoveIndex( i );
		carveJob_t job;
		memset( &job, 0, sizeof( job ) );
		if ( !head || !CanTear( head ) || ( job.flesh = FleshMaterial( head->spawnArgs ) ) == NULL ) {
			continue;
		}
		if ( task.op.flaps.prev >= 0 ) {
			// slits that were still being cut when this one was made come first
			const tearBody_t *body = FindBody( head );
			task.op.flaps.prev = body ? body->flaps.Num() / 2 - 1 : -1;
		}
		job.numOps = 1;
		job.ops[0] = task.op;
		StartTask( head, task, job );
	}
}

/*
====================
idTearManager::ThinkBlades
====================
*/
void idTearManager::ThinkBlades( void ) {
	if ( strokeFrame < strokeFrames && gameLocal.GetLocalPlayer() ) {
		idVec3 eye;
		idMat3 view;
		gameLocal.GetLocalPlayer()->GetViewPos( eye, view );
		const float t = (float)strokeFrame / Max( strokeFrames - 1, 1 );
		const float x = DEG2RAD( stroke.x + ( stroke.z - stroke.x ) * t ), y = DEG2RAD( stroke.y + ( stroke.w - stroke.y ) * t );
		idVec3 dir = view[0] - view[1] * idMath::Tan( x ) - view[2] * idMath::Tan( y );
		dir.Normalize();
		strokeFrame++;
		MouseStep( eye, dir.ToMat3(), !strokePull, strokePull );
		if ( strokeFrame == strokeFrames ) {
			strokeFrames = 0;
			MouseStep( eye, dir.ToMat3(), false, false );
		}
	}
	MoveFlaps();
	for ( int i = 0; i < bodies.Num() && tasks.Num() < MAX_CUT_TASKS; i++ ) {
		if ( bodies[i].path.Num() && bodies[i].ent.GetEntity() ) {
			FollowPath( static_cast<idAnimatedEntity *>( bodies[i].ent.GetEntity() ) );
		}
	}
	// a job that is done at once ( g_tearThread 0 ) can add bodies to the list
	idAnimatedEntity *cut[16];
	int num = 0;
	for ( int i = 0; i < bodies.Num() && num < 16; i++ ) {
		idEntity *ent = bodies[i].ent.GetEntity();
		if ( !ent || !bodies[i].blade.active || FindTask( ent ) >= 0 ) {
			continue;
		}
		if ( gameLocal.time - bodies[i].blade.time > BLADE_TIME ) {
			bodies[i].blade.active = false;
			continue;
		}
		cut[num++] = static_cast<idAnimatedEntity *>( ent );
	}
	for ( int i = 0; i < bodies.Num(); i++ ) {
		idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( bodies[i].ent.GetEntity() );
		if ( !bodies[i].opened || bodies[i].blade.active || bodies[i].path.Num() || !ent || FindTask( ent ) >= 0 ) {
			continue;
		}
		bodies[i].opened = false;
		if ( IsLiving( ent ) ) {
			KillOpened( ent, bodies[i].openDir, bodies[i].openJoint );
			break;				// the list can be another one now
		}
	}
	for ( int i = 0; i < num && tasks.Num() < MAX_CUT_TASKS; i++ ) {
		if ( !StartSlash( cut[i] ) ) {
			tearBody_t *body = FindBody( cut[i] );
			if ( body ) {
				body->blade.active = false;
			}
		}
	}
}

/*
===============================================================================

	Test mode: cutting and pulling with the mouse

===============================================================================
*/

/*
====================
idTearManager::Mouse
====================
*/
void idTearManager::Mouse( idPlayer *player ) {
	idVec3 eye;
	idMat3 view;
	player->GetViewPos( eye, view );
	if ( strokeFrames == 0 ) {
		MouseStep( eye, view, ( player->usercmd.buttons & BUTTON_5 ) != 0, ( player->usercmd.buttons & BUTTON_6 ) != 0 );
	}
}

/*
====================
idTearManager::Stroke
====================
*/
void idTearManager::Stroke( const idVec4 &line, int frames, bool pull ) {
	stroke = line;
	strokeFrame = 0;
	strokeFrames = Max( frames, 2 );
	strokePull = pull;
}

/*
====================
idTearManager::MouseStep
====================
*/
void idTearManager::MouseStep( const idVec3 &eye, const idMat3 &view, bool cuts, bool pulls ) {
	Pull( eye, view, pulls );
	if ( !cuts ) {
		mouseCuts = false;
		return;
	}
	if ( !mouseCuts ) {
		mouseCuts = true;
		mouseEnters = false;
		mouseDir = view[0];
		mouseEnt = NULL;
	}
	// a fast swing goes over the whole body in a few frames
	const float turned = idMath::ACos( idMath::ClampFloat( -1.0f, 1.0f, mouseDir * view[0] ) );
	const int steps = idMath::ClampInt( 1, 12, (int)( turned * 64.0f / 2.0f ) + 1 );
	const idVec3 before = mouseDir;
	for ( int i = 1; i <= steps; i++ ) {
		idVec3 dir = before + ( view[0] - before ) * ( (float)i / steps );
		dir.Normalize();
		const idVec3 way = dir - mouseDir;
		mouseDir = dir;
		trace_t tr;
		gameLocal.clip.TracePoint( tr, eye, eye + dir * 1024.0f, MASK_SHOT_RENDERMODEL, gameLocal.GetLocalPlayer() );
		idEntity *target = tr.fraction < 1.0f ? gameLocal.entities[tr.c.entityNum] : NULL;
		tearHit_t hit;
		if ( target && target->IsType( idAnimatedEntity::Type ) && CanTear( static_cast<idAnimatedEntity *>( target ) ) &&
			TraceHit( static_cast<idAnimatedEntity *>( target ), eye, eye + dir * 1024.0f, hit ) ) {
			mouseEnt = target;
			mouseJoint = hit.joint;
			mouseDist = tr.fraction * 1024.0f;
			MouseSaw( static_cast<idAnimatedEntity *>( target ), hit, dir, way.LengthSqr() > 1e-8f ? &way : NULL );
			continue;
		}
		// out of the body: the last bit of skin has to be cut as well
		mouseEnters = true;
		target = mouseEnt.GetEntity();
		const tearBody_t *body = target ? FindBody( target ) : NULL;
		idVec3 origin;
		idMat3 axis;
		if ( body && ( body->blade.active || body->path.Num() ) && JointFrame( static_cast<idAnimatedEntity *>( target ), mouseJoint, origin, axis ) ) {
			// on the part it left: the blade can still be busy with the one before
			hit.Init( target, mouseJoint );
			hit.localOrigin = ( eye + dir * mouseDist - origin ) * axis.Transpose();
			hit.localDir = dir * axis.Transpose();
			MouseSaw( static_cast<idAnimatedEntity *>( target ), hit, dir, NULL );
		}
	}
}

/*
====================
idTearManager::MouseSaw

	A fast swing is over before its first slit is cut. All of it counts: it can go through one leg and on into the other.
====================
*/
void idTearManager::MouseSaw( idAnimatedEntity *ent, const tearHit_t &hit, const idVec3 &through, const idVec3 *way ) {
	tearBody_t *body = FindBody( ent );
	if ( !body || ( FindTask( ent ) < 0 && body->path.Num() == 0 ) ) {
		if ( Saw( ent, hit, through, 1.0f, true, way ) ) {
			Body( ent ).blade.enters |= mouseEnters;
		}
		return;
	}
	if ( body->path.Num() >= 64 ) {
		return;
	}
	bladeStep_t step;
	step.hit = hit;
	step.through = through;
	step.way = way ? *way : vec3_origin;
	step.moved = way != NULL;
	step.outside = way == NULL;
	step.enters = mouseEnters;
	body->path.Append( step );
}

/*
====================
idTearManager::FollowPath
====================
*/
void idTearManager::FollowPath( idAnimatedEntity *ent ) {
	for ( ;; ) {
		tearBody_t *body = FindBody( ent );
		if ( !body || body->path.Num() == 0 || FindTask( ent ) >= 0 ) {
			return;
		}
		int num = 1;
		if ( body->blade.active && body->blade.started ) {
			// as far as one slit reaches
			for ( ; num < body->path.Num(); num++ ) {
				idVec3 bindOrigin;
				idMat3 bindAxis;
				Carver()->BindPose( ent->GetRenderEntity()->hModel, body->path[num].hit.joint, bindOrigin, bindAxis );
				if ( ( bindOrigin + body->path[num].hit.localOrigin * bindAxis - body->blade.last.tip ).LengthSqr() > Square( SLIT_MAX + 1.0f ) ) {
					break;
				}
			}
		}
		const bladeStep_t step = body->path[num - 1];
		for ( int i = 0; i < num; i++ ) {
			body->path.RemoveIndex( 0 );
		}
		if ( step.outside && !body->blade.active ) {
			continue;
		}
		if ( !Saw( ent, step.hit, step.through, 1.0f, true, step.moved ? &step.way : NULL ) ) {
			continue;
		}
		Body( ent ).blade.enters |= step.enters;
		if ( !StartSlash( ent ) ) {
			body = FindBody( ent );
			if ( body ) {
				body->blade.active = false;
			}
		}
	}
}

/*
====================
idTearManager::Pull

	What is grabbed follows the crosshair. Flesh that is pulled farther than it stretches rips off.
====================
*/
void idTearManager::Pull( const idVec3 &eye, const idMat3 &view, bool pulls ) {
	if ( !pulls ) {
		pulled = NULL;
		return;
	}
	idVec3 origin;
	idMat3 axis;
	tearHit_t hit;
	if ( !pulled.GetEntity() ) {
		if ( pullTime < 0 ) {
			// something came off: let go of the button first
			if ( gameLocal.time + pullTime < 500 ) {
				return;
			}
			pullTime = 0;
		}
		trace_t tr;
		gameLocal.clip.TracePoint( tr, eye, eye + view[0] * 1024.0f, MASK_SHOT_RENDERMODEL, gameLocal.GetLocalPlayer() );
		idEntity *target = tr.fraction < 1.0f ? gameLocal.entities[tr.c.entityNum] : NULL;
		if ( !target || !target->IsType( idAnimatedEntity::Type ) || !CanTear( static_cast<idAnimatedEntity *>( target ) ) ||
			!TraceHit( static_cast<idAnimatedEntity *>( target ), eye, eye + view[0] * 1024.0f, hit ) ) {
			return;
		}
		pulled = target;
		pullJoint = hit.joint;
		pullLocal = hit.localOrigin;
		pullDist = tr.fraction * 1024.0f;
		pullTime = 0;
	}
	idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( pulled.GetEntity() );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( ent->IsHidden() || IsCutOff( ent, pullJoint ) || !JointFrame( ent, pullJoint, origin, axis ) ) {
		pulled = NULL;
		return;
	}
	const idVec3 at = origin + pullLocal * axis;
	const idVec3 way = eye + view[0] * pullDist - at;
	const float stretch = way.Length();

	// the flaps it is on open
	tearBody_t *body = FindBody( ent );
	const carveExtra_t *extras;
	const int numExtras = Carver()->Extras( re->hModel, &extras );
	const int extra = pullJoint - ent->animator.NumJoints();
	int child = 0;
	float longest = 0.0f;
	const bool flapped = extra >= 0 && extra < numExtras && body;
	for ( int f = 0; flapped && f < extras[extra].num; f++ ) {
		flapState_t *flap = &body->flaps[ extras[extra].flap[f] ];
		idAnimatedEntity *flapEnt = ent;
		if ( flap->link >= 0 && ent->IsType( idAFAttachment::Type ) ) {
			idEntity *owner = static_cast<idAFAttachment *>( ent )->GetBody();
			tearBody_t *ownerBody = owner ? FindBody( owner ) : NULL;
			if ( !ownerBody || flap->link >= ownerBody->flaps.Num() ) {
				continue;
			}
			flap = &ownerBody->flaps[flap->link];
			flapEnt = static_cast<idAnimatedEntity *>( owner );
		}
		if ( flap->locked || !JointFrame( flapEnt, flap->joint, origin, axis ) ) {
			continue;
		}
		idVec3 arm = at - ( origin + flap->tip * axis );
		const idVec3 hinge = flap->axis * axis;
		arm -= hinge * ( arm * hinge );
		const float length = Max( arm.Length(), 2.0f );
		flap->pull = idMath::ClampFloat( -900.0f, 900.0f, ( hinge.Cross( arm ) * way ) * 500.0f / ( length * length ) );
		flap->still = 0;
		if ( length > longest ) {
			longest = length;
		}
	}
	// a ragdoll comes along
	idAFEntity_Base *figure = ent->IsType( idAFEntity_Base::Type ) ? static_cast<idAFEntity_Base *>( ent ) : NULL;
	jointHandle_t joint = BaseJoint( ent, pullJoint );
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( ent )->GetBody() && static_cast<idAFAttachment *>( ent )->GetBody()->IsType( idAFEntity_Base::Type ) ) {
		figure = static_cast<idAFEntity_Base *>( static_cast<idAFAttachment *>( ent )->GetBody() );
		joint = static_cast<idAFAttachment *>( ent )->attachJoint;
	}
	const bool ragdoll = figure && figure->IsActiveAF();
	if ( ragdoll && ( !flapped || stretch > 14.0f ) ) {
		idPhysics_AF *physics = figure->GetAFPhysics();
		const int id = figure->BodyForClipModelId( JOINT_HANDLE_TO_CLIPMODEL_ID( joint ) );
		idVec3 speed = way * 9.0f;
		speed.Truncate( 420.0f );
		physics->Activate();
		physics->SetLinearVelocity( physics->GetLinearVelocity( id ) * 0.4f + speed * 0.6f, id );
	}

	// rips
	const float most = flapped ? 16.0f : ragdoll ? 48.0f : 22.0f;
	if ( stretch < most ) {
		pullTime = 0;
		return;
	}
	if ( pullTime <= 0 ) {
		pullTime = gameLocal.time;
	}
	if ( gameLocal.time - pullTime < 250 ) {
		return;
	}
	if ( flapped ) {
		// a limb on a cut bone goes first
		idList<carveOp_t> ops;
		ReadOps( ent->spawnArgs, ops );
		int ordinal = 0;
		for ( int i = 0; i < ops.Num(); i++ ) {
			if ( ops[i].split || !ops[i].slash ) {
				continue;
			}
			for ( int f = 0; f < extras[extra].num; f++ ) {
				if ( extras[extra].flap[f] / 2 == ordinal && ops[i].flaps.child > 0 ) {
					child = ops[i].flaps.child;
				}
			}
			ordinal++;
		}
	}
	const int zone = Zone( ent, pullJoint );
	jointHandle_t limb = child > 0 ? (jointHandle_t)child : INVALID_JOINT;
	if ( limb == INVALID_JOINT && zone != ZONE_BODY && figure && g_tearBone.GetFloat() > 0.0f ) {
		limb = LimbAbove( figure, joint );
	}
	idVec3 dir = way;
	dir.Normalize();
	if ( limb != INVALID_JOINT ) {
		// where it is held, or at the cut it hangs on
		tearHit_t at;
		at.Init( ent, child > 0 || figure != ent ? limb : pullJoint );
		if ( at.joint == pullJoint ) {
			at.localOrigin = pullLocal;
		}
		Burst( figure ? static_cast<idAnimatedEntity *>( figure ) : ent, limb, dir, 10.0f, 4.0f * g_tearSize.GetFloat(), &at, 0 );
	} else {
		hit.Init( ent, pullJoint );
		JointFrame( ent, pullJoint, origin, axis );
		hit.localOrigin = pullLocal;
		hit.localDir = view[0] * axis.Transpose();
		hit.damage = hit.raw = Strength( ent ) * 1.5f;
		hit.forced = true;
		Add( ent, hit );
	}
	pulled = NULL;
	pullTime = -Max( gameLocal.time, 1 );
}
