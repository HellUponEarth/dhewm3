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

#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "Carve.h"
#include "Guts.h"

// Code Modification - Guts: rope physics for the intestines, see Guts.h

static const float	GUT_LINK = 3.2f;			// distance of two joints in the model
static const float	GUT_THICK = 1.4f;			// the model is thin next to a monster: fatter reads better from afar
static const float	GUT_RADIUS = 2.2f;
static const int	GUT_PAYOUT = 700;			// ms until a strand has slid out of the wound
static const int	GUT_WRIGGLE = 4000;			// ms it twitches
static const int	GUT_ITERATIONS = 12;
static const int	GUT_STILL_FRAMES = 40;

CLASS_DECLARATION( idAnimatedEntity, idGutStrand )
END_CLASS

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
=====================
idGutStrand::Precache

While a level loads: keeps the model and its textures in memory, so that the first spill does not stutter.
=====================
*/
void idGutStrand::Precache( const char *defName ) {
	const idDict *def = gameLocal.FindEntityDefDict( defName, false );
	if ( !def || !def->GetString( "model" )[0] ) {
		return;
	}
	const idDeclModelDef *modelDef = static_cast<const idDeclModelDef *>( declManager->FindType( DECL_MODELDEF, def->GetString( "model" ), false ) );
	if ( modelDef ) {
		modelDef->Touch();
	}
}

/*
=====================
idGutStrand::Throw
=====================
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
	args.Set( "skin", def->GetString( "skin" ) );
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
=====================
idGutStrand::Wound

Where the wound is now, or false when nothing holds the strand any more.
=====================
*/
bool idGutStrand::Wound( idVec3 &wound ) {
	idEntity *ent = body.GetEntity();
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) ||
		carveManager.IsCutOff( static_cast<idAnimatedEntity *>( ent ), joint ) ) {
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
=====================
idGutStrand::Collide

Moves a point through the level with one slide along what it hits. It lies still sooner than it slides: wet
guts stick.
=====================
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
=====================
idGutStrand::Simulate
=====================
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
		idVec3 middle = ent->GetPhysics()->GetOrigin();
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
=====================
idGutStrand::Pose

Every joint points at the next one, like in the model's bind pose.
=====================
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
=====================
idGutStrand::Think
=====================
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
		} else if ( !pinned ) {
			BecomeInactive( TH_THINK );
		}
	}
	Present();
}
// End of Code Modification - Guts
