/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	idGutStrand: intestines as a rope, see Guts.h.

	When they come out:		Spill, IsBelly
	A frame:				Think: Simulate, Collide, Pose
	Switch:					g_guts

===============================================================================
*/

#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "ai/AI.h"
#include "Gore.h"
#include "Tear.h"
#include "Guts.h"
#include "GoreSounds.h"
#include "BloodTracks.h"

// rope physics for the intestines, see Guts.h

static const float	GUT_LINK = 3.2f;			// distance of two joints in the model
static const float	GUT_THICK = 1.4f;			// the model is thin next to a monster: fatter reads better from afar
static const float	GUT_RADIUS = 2.2f;
static const int	GUT_PAYOUT = 700;			// ms until a strand has slid out of the wound
static const int	GUT_WRIGGLE = 4000;			// ms it twitches
static const int	GUT_ITERATIONS = 12;
static const int	GUT_STILL_FRAMES = 40;

idCVar g_guts( "g_guts", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"guts pour out of bellies that are torn open, enemies killed by a hit to the body and bodies torn in half (0 = never)" );
extern idCVar		g_keepCorpses;

static const char *	GUTS_DEF = "d3remaster_gibs_intestines";	// comes with the gore pack; a monster's "def_guts" wins
static const char *	GUTS_GREEN_SKIN = "d3remaster/gore/green_guts";
static const char *	GUTS_KEY = "remaster_guts";	// how often the guts of this monster came out
static const int	MAX_GUT_SPILLS = 3;			// per monster
static const int	GUT_STRANDS = 3;			// that pour out at a time
static const int	MAX_GUTS = 24;				// strands that can lie around; the oldest one goes when there are more
static const float	GUT_STAY_TIME = 60.0f;		// seconds, when bodies don't stay either

CLASS_DECLARATION( idAnimatedEntity, idGutStrand )
END_CLASS

/*
====================
idGutStrand::idGutStrand
====================
*/
idGutStrand::idGutStrand() {
	for ( int i = 0; i < NUM_NODES; i++ ) {
		nodes[i].Zero();
		velocities[i].Zero();
		gutJoints[i] = INVALID_JOINT;
	}
	side.Set( 0.0f, 0.0f, 1.0f );
	body = NULL;
	joint = INVALID_JOINT;
	local.Zero();
	loop = false;
	startTime = 0;
	stillFrames = 0;
}

/*
====================
idGutStrand::Save
====================
*/
void idGutStrand::Save( idSaveGame *savefile ) const {
	for ( int i = 0; i < NUM_NODES; i++ ) {
		savefile->WriteVec3( nodes[i] );
		savefile->WriteVec3( velocities[i] );
	}
	savefile->WriteVec3( side );
	body.Save( savefile );
	savefile->WriteJoint( joint );
	savefile->WriteVec3( local );
	savefile->WriteBool( loop );
	savefile->WriteInt( startTime );
	savefile->WriteInt( stillFrames );
}

/*
====================
idGutStrand::Restore
====================
*/
void idGutStrand::Restore( idRestoreGame *savefile ) {
	for ( int i = 0; i < NUM_NODES; i++ ) {
		savefile->ReadVec3( nodes[i] );
		savefile->ReadVec3( velocities[i] );
	}
	savefile->ReadVec3( side );
	body.Restore( savefile );
	savefile->ReadJoint( joint );
	savefile->ReadVec3( local );
	savefile->ReadBool( loop );
	savefile->ReadInt( startTime );
	savefile->ReadInt( stillFrames );
	FindJoints();
	// the bounds in the savegame's model are those of the unposed coil
	stillFrames = 0;
	BecomeActive( TH_THINK );
}

/*
====================
idGutStrand::FindJoints
====================
*/
bool idGutStrand::FindJoints( void ) {
	for ( int i = 0; i < NUM_NODES; i++ ) {
		gutJoints[i] = animator.GetJointHandle( va( "gut%d", i ) );
		if ( gutJoints[i] == INVALID_JOINT ) {
			return false;
		}
	}
	return true;
}

/*
====================
idGutStrand::Precache

	While a level loads: keeps the model and its textures in memory, so that the first spill does not stutter.
====================
*/
void idGutStrand::Precache( void ) {
	if ( !g_guts.GetBool() || gameLocal.isMultiplayer ) {
		return;
	}
	const idDict *def = gameLocal.FindEntityDefDict( GUTS_DEF, false );
	if ( !def || !def->GetString( "model" )[0] ) {
		return;
	}
	const idDeclModelDef *modelDef = static_cast<const idDeclModelDef *>( declManager->FindType( DECL_MODELDEF, def->GetString( "model" ), false ) );
	if ( modelDef ) {
		modelDef->Touch();
	}
}

/*
====================
idGutStrand::IsBelly

	By the names of the joints, which all of the game's monsters share more or less
====================
*/
bool idGutStrand::IsBelly( idActor *actor, int joint ) {
	static const char *names[] = { "waist", "stomach", "belly", "abdomen", "hips", "pelvis", "spine1", "spine_1", "spine_2", "lowerback" };
	// the lower belly is skinned to the hips, which are in the legs zone; some monsters have no zones
	const char *zone = actor->GetDamageGroup( joint );
	if ( joint < 0 || ( zone[0] != '\0' && idStr::Icmp( zone, "chest" ) != 0 && idStr::Icmp( zone, "legs" ) != 0 ) ) {
		return false;
	}
	const char *name = actor->GetAnimator()->GetJointName( (jointHandle_t)joint );
	for ( int i = 0; name && i < (int)( sizeof( names ) / sizeof( names[0] ) ); i++ ) {
		if ( idStr::FindText( name, names[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
idGutStrand::Spill

	Three strands slump out of the wound. The first comes out towards the shooter, where it is seen, the second is a
	loop with both ends in the wound, the third goes where the shot left the body.
====================
*/
void idGutStrand::Spill( idActor *actor, jointHandle_t joint, const idVec3 &dir ) {
	const int spills = actor->spawnArgs.GetInt( GUTS_KEY );
	if ( !g_guts.GetBool() || gameLocal.isMultiplayer || spills >= MAX_GUT_SPILLS || idGoreManager::BloodOf( actor ) == BLOOD_NONE || !actor->spawnArgs.GetBool( "bleed" ) ||
		!actor->spawnArgs.GetBool( "dismember", "1" ) ) {
		return;
	}
	actor->spawnArgs.SetInt( GUTS_KEY, spills + 1 );
	idVec3 origin;
	idMat3 axis;
	if ( !actor->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		return;
	}
	idVec3 shot = dir;
	if ( shot.Normalize() < 0.001f ) {
		shot = -actor->GetPhysics()->GetAxis()[0];
	}
	const char *defName = actor->spawnArgs.GetString( "def_guts", GUTS_DEF );
	for ( int i = 0; i < GUT_STRANDS; i++ ) {
		idVec3 out = i < 2 ? -shot : ( i == 2 ? shot : vec3_origin );
		out += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), 0.0f ) * ( i < 3 ? 0.35f : 1.0f );
		out.z *= 0.3f;
		if ( out.Normalize() < 0.001f ) {
			out = -shot;
		}
		// not into the wall behind the monster
		trace_t trace;
		gameLocal.clip.TracePoint( trace, origin, origin + out * 28.0f, CONTENTS_SOLID, actor );
		if ( trace.fraction < 1.0f ) {
			out = -out;
		}
		// out of the skin, not out of the bone
		idVec3 wound = origin + out * 7.0f;
		// Only this body is asked: a trace through the world also tests every torn piece lying around, up to 8 ms.
		modelTrace_t skin;
		idVec3 from = origin + out * 48.0f;
		// An arm can hang in front of the belly. Guts that hang from its skin would float once the arm moves away.
		for ( int layer = 0; layer < 4 && actor->GetModelDefHandle() >= 0 && gameRenderWorld->ModelTrace( skin, actor->GetModelDefHandle(), from, origin, 0.0f ); layer++ ) {
			const idStr group = actor->GetDamageGroup( idTearManager::BaseJoint( actor, (jointHandle_t)skin.jointNumber ) );
			if ( group.Find( "arm", false ) < 0 && group.Find( "hand", false ) < 0 ) {
				wound = skin.point - out * 1.5f;
				break;
			}
			from = skin.point - out * 0.5f;
		}
		idGutStrand *gut = Throw( defName, actor, joint, wound, out * 65.0f - gameLocal.GetGravity() * 0.026f, i == 1 );
		if ( !gut ) {
			break;			// no gore pack: only blood
		}
		goreManager.AddTrail( gut, 8.0f );
		if ( !g_keepCorpses.GetBool() ) {
			gut->PostEventSec( &EV_Remove, GUT_STAY_TIME );
		}
	}
	// make room: the oldest ones go
	for ( ;; ) {
		int count = 0;
		idGutStrand *oldest = NULL;
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			if ( ent->IsType( idGutStrand::Type ) && !ent->IsHidden() ) {
				idGutStrand *gut = static_cast<idGutStrand *>( ent );
				count++;
				if ( !oldest || gut->startTime < oldest->startTime ) {
					oldest = gut;
				}
			}
		}
		if ( count <= MAX_GUTS ) {
			break;
		}
		oldest->Hide();
		oldest->PostEventMS( &EV_Remove, 0 );
	}
	goreManager.GutSpill( actor, joint, origin, dir );
	goreSounds.Play( GORE_GUTS, origin );
	if ( actor->IsType( idAI::Type ) ) {
		static_cast<idAI *>( actor )->WoundReact().GutsOut( joint );
	}
}

/*
====================
idGutStrand::Throw
====================
*/
idGutStrand *idGutStrand::Throw( const char *defName, idEntity *body, jointHandle_t joint, const idVec3 &wound, const idVec3 &velocity, bool loop ) {
	const idDict *def = gameLocal.FindEntityDefDict( defName, false );
	if ( !def || !def->GetString( "model" )[0] ) {
		return NULL;
	}
	// ask the model before spawning: "def_guts" of a monster can name any gib
	const idDeclModelDef *modelDef = static_cast<const idDeclModelDef *>( declManager->FindType( DECL_MODELDEF, def->GetString( "model" ), false ) );
	if ( !modelDef || !modelDef->ModelHandle() ) {
		return NULL;
	}
	// A level change empties the models it does not use but keeps their declarations: without loading the model
	// again, FindJoint read a joint list that was gone and crashed at the first spill of the next level.
	modelDef->Touch();
	if ( !modelDef->FindJoint( "gut18" ) ) {
		return NULL;
	}
	idDict args;
	args.Set( "model", def->GetString( "model" ) );
	args.SetBool( "noclipmodel", true );	// otherwise every spawn searches the disk for a collision model it does not have
	args.Set( "skin", def->GetString( "skin" ) );
	const bloodKind_t kind = idGoreManager::BloodOf( body );
	if ( kind == BLOOD_GREEN && !args.GetString( "skin" )[0] && declManager->FindType( DECL_SKIN, GUTS_GREEN_SKIN, false ) ) {
		args.Set( "skin", GUTS_GREEN_SKIN );
	}
	idGoreManager::SetBlood( args, kind );
	args.SetBool( "carve", false );			// holes in guts are not worth the time they take
	args.SetVector( "origin", wound );
	idEntity *ent = gameLocal.SpawnEntityType( idGutStrand::Type, &args );
	if ( !ent || !ent->IsType( idGutStrand::Type ) ) {
		return NULL;
	}
	idGutStrand *gut = static_cast<idGutStrand *>( ent );
	if ( !gut->FindJoints() ) {
		gut->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}
	idVec3 origin;
	idMat3 axis;
	if ( body && body->IsType( idAnimatedEntity::Type ) &&
		static_cast<idAnimatedEntity *>( body )->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		gut->body = body;
		gut->joint = joint;
		gut->local = ( wound - origin ) * axis.Transpose();
		gut->loop = loop;
	}
	// the free end (the middle of a loop) comes out first and fastest
	idVec3 out = velocity;
	out.Normalize();
	for ( int i = 0; i < NUM_NODES; i++ ) {
		const float t = ( float )i / ( NUM_NODES - 1 );
		const float lead = loop ? 1.0f - idMath::Fabs( 2.0f * t - 1.0f ) : t;
		const idVec3 jitter( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() );
		gut->nodes[i] = wound + out * lead + jitter * 0.3f;
		gut->velocities[i] = velocity * ( 0.3f + 0.7f * lead ) + jitter * ( velocity.Length() * 0.25f );
	}
	gut->startTime = gameLocal.time;
	gut->Pose();
	gut->BecomeActive( TH_THINK );
	return gut;
}

/*
====================
idGutStrand::Wound

	Where the wound is now, or false when nothing holds the strand any more.
====================
*/
bool idGutStrand::Wound( idVec3 &wound ) {
	idEntity *ent = body.GetEntity();
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) ||
		tearManager.IsCutOff( static_cast<idAnimatedEntity *>( ent ), joint ) ) {
		return false;
	}
	idVec3 origin;
	idMat3 axis;
	if ( !static_cast<idAnimatedEntity *>( ent )->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		return false;
	}
	wound = origin + local * axis;
	// teleported
	return ( wound - nodes[0] ).LengthSqr() < Square( 96.0f );
}

/*
====================
idGutStrand::Collide

	Moves a point through the level with one slide along what it hits. It lies still sooner than it slides: wet
	guts stick.
====================
*/
void idGutStrand::Collide( const idVec3 &from, idVec3 &to ) {
	idBounds box( vec3_origin );
	box.ExpandSelf( GUT_RADIUS );
	trace_t trace;
	gameLocal.clip.TraceBounds( trace, from, to, box, CONTENTS_SOLID, this );
	if ( trace.fraction >= 1.0f ) {
		return;
	}
	idVec3 rest = to - trace.endpos;
	rest -= trace.c.normal * ( rest * trace.c.normal );
	const idVec3 start = trace.endpos;
	to = start;
	rest *= 0.6f;
	if ( rest.LengthSqr() > Square( 0.02f ) ) {
		gameLocal.clip.TraceBounds( trace, start, start + rest, box, CONTENTS_SOLID, this );
		to = trace.endpos;
	}
}

/*
====================
idGutStrand::Simulate
====================
*/
void idGutStrand::Simulate( bool pinned, const idVec3 &wound ) {
	const float dt = MS2SEC( idMath::ClampInt( 4, 34, gameLocal.time - gameLocal.previousTime ) );
	const int age = gameLocal.time - startTime;
	idVec3 old[NUM_NODES];
	float weight[NUM_NODES];		// 0 = held by the wound
	int i, j, n;

	if ( age < GUT_WRIGGLE && gameLocal.random.RandomFloat() < 0.12f ) {
		const int at = gameLocal.random.RandomInt( NUM_NODES - 3 );
		const idVec3 kick( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.RandomFloat() );
		for ( i = 0; i < 3; i++ ) {
			velocities[at + i] += kick * 50.0f;
		}
	}
	for ( i = 0; i < NUM_NODES; i++ ) {
		old[i] = nodes[i];
		weight[i] = 1.0f;
		velocities[i] += gameLocal.GetGravity() * dt;
		velocities[i] *= 1.0f - 0.8f * dt;
		nodes[i] += velocities[i] * dt;
	}
	if ( pinned ) {
		nodes[0] = wound;
		weight[0] = 0.0f;
		if ( loop ) {
			nodes[NUM_NODES - 1] = wound;
			weight[NUM_NODES - 1] = 0.0f;
		}
	}

	const float link = GUT_LINK * idMath::ClampFloat( 0.15f, 1.0f, ( float )age / GUT_PAYOUT );
	for ( n = 0; n < GUT_ITERATIONS; n++ ) {
		// down the strand and up again, so that a pull reaches the other end within one step
		for ( j = 0; j < NUM_NODES - 1; j++ ) {
			i = ( n & 1 ) ? NUM_NODES - 2 - j : j;
			const float w = weight[i] + weight[i + 1];
			idVec3 d = nodes[i + 1] - nodes[i];
			const float len = d.Normalize();
			if ( w <= 0.0f || len < 0.001f ) {
				continue;
			}
			d *= ( len - link ) / w;
			nodes[i] += d * weight[i];
			nodes[i + 1] -= d * weight[i + 1];
		}
		// a gut bends in curves, it does not fold
		for ( i = 0; i < NUM_NODES - 2; i++ ) {
			const float w = weight[i] + weight[i + 2];
			idVec3 d = nodes[i + 2] - nodes[i];
			const float len = d.Normalize();
			if ( w <= 0.0f || len < 0.001f || len >= link * 1.4f ) {
				continue;
			}
			d *= 0.5f * ( len - link * 1.4f ) / w;
			nodes[i] += d * weight[i];
			nodes[i + 2] -= d * weight[i + 2];
		}
	}
	// coils lie on top of each other
	for ( i = 0; i < NUM_NODES - 3; i++ ) {
		for ( j = i + 3; j < NUM_NODES; j++ ) {
			idVec3 d = nodes[j] - nodes[i];
			const float sqr = d.LengthSqr();
			const float w = weight[i] + weight[j];
			const float apart = Min( link * 1.4f, 1.9f * GUT_RADIUS );
			if ( sqr >= apart * apart || sqr < 0.0001f || w <= 0.0f ) {
				continue;
			}
			const float len = d.Normalize();
			d *= 0.5f * ( apart - len ) / w;
			nodes[i] -= d * weight[i];
			nodes[j] += d * weight[j];
		}
	}

	// in front of the legs of a monster that stands, not inside them
	idEntity *ent = pinned ? body.GetEntity() : NULL;
	if ( ent && ent->health > 0 ) {
		const idVec3 middle = ent->GetPhysics()->GetOrigin();
		idVec3 d = wound - middle;
		d.z = 0.0f;
		const float radius = Min( d.Length(), 32.0f );
		for ( i = 1; i < NUM_NODES; i++ ) {
			d = nodes[i] - middle;
			d.z = 0.0f;
			const float len = d.Normalize();
			if ( weight[i] > 0.0f && len < radius && len > 0.01f && nodes[i].z < wound.z ) {
				nodes[i] += d * Min( radius - len, 1.5f );
			}
		}
	}

	float fastest = 0.0f;
	for ( i = 0; i < NUM_NODES; i++ ) {
		if ( weight[i] > 0.0f ) {
			// a point that got caught behind something goes back to its neighbour
			if ( i > 0 && ( nodes[i] - nodes[i - 1] ).LengthSqr() > Square( GUT_LINK * 4.0f ) ) {
				old[i] = nodes[i] = nodes[i - 1];
			} else {
				Collide( old[i], nodes[i] );
			}
		}
		const idVec3 move = nodes[i] - old[i];
		fastest = Max( fastest, move.LengthSqr() );
		velocities[i] = move / dt;
		velocities[i].Truncate( 600.0f );
	}
	stillFrames = ( age > GUT_WRIGGLE && fastest < Square( 0.12f ) ) ? stillFrames + 1 : 0;
}

/*
====================
idGutStrand::Pose

	Every joint points at the next one, like in the model's bind pose.
====================
*/
void idGutStrand::Pose( void ) {
	idBounds bounds;
	bounds.Clear();
	SetOrigin( nodes[0] );
	idVec3 along( 1.0f, 0.0f, 0.0f );
	idVec3 across = side;
	for ( int i = 0; i < NUM_NODES; i++ ) {
		if ( i < NUM_NODES - 1 ) {
			idVec3 d = nodes[i + 1] - nodes[i];
			if ( d.Normalize() > 0.01f ) {
				along = d;
			}
		}
		across -= along * ( across * along );
		if ( across.Normalize() < 0.01f ) {
			idVec3 down;
			along.NormalVectors( across, down );
		}
		if ( i == 0 ) {
			side = across;
		}
		idMat3 axis;
		axis[0] = along;
		axis[1] = across * GUT_THICK;
		axis[2] = along.Cross( across ) * GUT_THICK;
		animator.SetJointPos( gutJoints[i], JOINTMOD_WORLD_OVERRIDE, nodes[i] - nodes[0] );
		animator.SetJointAxis( gutJoints[i], JOINTMOD_WORLD_OVERRIDE, axis );
		bounds.AddPoint( nodes[i] - nodes[0] );
	}
	renderEntity.bounds = bounds.Expand( GUT_LINK );
	BecomeInactive( TH_ANIMATE );		// set by the joints; there is no animation to run
	UpdateVisuals();
}

/*
====================
idGutStrand::Think
====================
*/
void idGutStrand::Think( void ) {
	if ( thinkFlags & TH_THINK ) {
		idVec3 wound = nodes[0];
		bool pinned = false;
		if ( body.GetSpawnId() ) {
			idEntity *ent = body.GetEntity();
			if ( ent && ent->fl.isDormant ) {
				Present();
				return;
			}
			pinned = Wound( wound );
			if ( !pinned ) {
				body = NULL;
				stillFrames = 0;
			}
		}
		if ( pinned && ( wound - nodes[0] ).LengthSqr() > Square( 0.1f ) ) {
			stillFrames = 0;
		}
		if ( stillFrames < GUT_STILL_FRAMES ) {
			Simulate( pinned, wound );
			Pose();
			// a few spots of the strand leave smears where they drag over the floor
			for ( int i = 6; i < NUM_NODES; i += 6 ) {
				bloodTracks.Drag( this, i, nodes[i], 5.0f, true );
			}
		} else if ( !pinned ) {
			BecomeInactive( TH_THINK );
		}
	}
	Present();
}
