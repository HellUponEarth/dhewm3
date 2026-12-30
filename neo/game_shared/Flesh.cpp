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

	idTornFlesh: a soft piece of flesh, see Flesh.h.

	A frame:				Think: Simulate, Collide, Pose
	Coming off:				Holding, Snap, Rip
	Softness:				g_tearStretch, g_tearWobble

===============================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "BloodFluid.h"
#include "GoreSounds.h"
#include "Tear.h"
#include "Flesh.h"
#include "TetFlesh.h"
#include "GoreLevel.h"

// see Flesh.h

idCVar g_tearStretch( "g_tearStretch", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far flesh stretches before it splits: lower = small lumps, higher = long strips and big flaps", 0.1f, 5.0f );
extern idCVar g_tearDangle;

idCVar g_tearWobble( "g_tearWobble", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"how soft torn flesh is: 0.2 = like rubber, 1 = flesh, 3 = jelly", 0.2f, 4.0f );

static const float	FLESH_RADIUS = 0.5f;		// of a corner against the level
static const int	FLESH_ITERATIONS = 4;
static const float	FLESH_PULL = 700.0f;		// of a strand while the piece is torn off, 1/s^2
static const int	FLESH_STILL_FRAMES = 40;
static const float	SPLAT_SPEED = 90.0f;		// units/s that the level has to take off a piece for it to be heard
static const int	MAX_SPLATS = 2;				// per piece: the landing, and where it slaps down after that
static const int	STRAND_SHRINK = 250;		// ms
static const int	LOOSE_TIME = 7000;			// ms until loose flesh falls off by its own weight
static const float	SETTLED_MOVE = 4.0f;		// units: flesh whose middle stays within this for SETTLED_TIME lies there, even if it creeps
static const int	SETTLED_TIME = 1200;		// ms
static const int	SWING_TIME = 5000;			// ms that dangling flesh swings at most after what it hangs on has moved

CLASS_DECLARATION( idEntity, idTornFlesh )
END_CLASS

/*
====================
idTornFlesh::idTornFlesh
====================
*/
idTornFlesh::idTornFlesh( void ) {
	memset( &soft, 0, sizeof( soft ) );
	memset( faces, 0, sizeof( faces ) );
	mirror = 1.0f;
	numFaces = 0;
	for ( int i = 0; i < MAX_PARTICLES; i++ ) {
		points[i].Zero();
		velocities[i].Zero();
		cluster[i] = i;
	}
	for ( int i = 0; i < MAX_SOFT_CORNERS; i++ ) {
		homes[i].Zero();
	}
	for ( int i = 0; i < MAX_SOFT_CELLS; i++ ) {
		cells[i].Identity();
	}
	for ( int i = 0; i < MAX_STRANDS; i++ ) {
		strands[i].holds = 0;
		strands[i].reach = 0.0f;
		strands[i].snapTime = 0;
		strands[i].local.Zero();
	}
	state = FLESH_FREE;
	startTime = 0;
	stillFrames = 0;
	settledAt.Zero();
	settledTime = 0;
	splats = 0;
	nextSplat = 0;
	body = NULL;
	joint = INVALID_JOINT;
	localOut.Zero();
	localHinge.Zero();
	ground = NULL;
	groundOrigin.Zero();
	hangCell = 0;
	hangJoint = INVALID_JOINT;
	hangAt.Zero();
	hangOut.Zero();
	hangSkin = false;
	hangOps = -1;
	hook.Zero();
	hookTime = 0;
	joints = NULL;
}

/*
====================
idTornFlesh::~idTornFlesh
====================
*/
idTornFlesh::~idTornFlesh( void ) {
	// the renderer lets go of the model first; without joints it is not ours but the monster's
	FreeModelDef();
	if ( joints ) {
		idTearManager::Carver()->Free( renderEntity.hModel );
		Mem_Free16( joints );
	}
	renderEntity.hModel = NULL;
	renderEntity.joints = NULL;
	renderEntity.numJoints = 0;
}

/*
====================
idTornFlesh::Save
====================
*/
void idTornFlesh::Save( idSaveGame *savefile ) const {
	savefile->Write( &soft, sizeof( soft ) );
	savefile->Write( points, sizeof( points ) );
	savefile->Write( velocities, sizeof( velocities ) );
	savefile->Write( cells, sizeof( cells ) );
	savefile->Write( faces, sizeof( faces ) );
	savefile->WriteInt( numFaces );
	savefile->Write( strands, MAX_SOFT_CELLS * sizeof( strands[0] ) );
	savefile->WriteInt( state );
	savefile->WriteInt( startTime );
	savefile->WriteInt( stillFrames );
	body.Save( savefile );
	savefile->WriteJoint( joint );
	savefile->WriteVec3( localOut );
	savefile->WriteVec3( localHinge );
	ground.Save( savefile );
	savefile->WriteVec3( groundOrigin );
}

/*
====================
idTornFlesh::Restore
====================
*/
void idTornFlesh::Restore( idRestoreGame *savefile ) {
	savefile->Read( &soft, sizeof( soft ) );
	savefile->Read( points, sizeof( points ) );
	savefile->Read( velocities, sizeof( velocities ) );
	savefile->Read( cells, sizeof( cells ) );
	savefile->Read( faces, sizeof( faces ) );
	savefile->ReadInt( numFaces );
	savefile->Read( strands, MAX_SOFT_CELLS * sizeof( strands[0] ) );
	savefile->ReadInt( state );
	savefile->ReadInt( startTime );
	savefile->ReadInt( stillFrames );
	body.Restore( savefile );
	savefile->ReadJoint( joint );
	savefile->ReadVec3( localOut );
	savefile->ReadVec3( localHinge );
	ground.Restore( savefile );
	savefile->ReadVec3( groundOrigin );
	if ( state == FLESH_DANGLING ) {
		hangCell = idMath::ClampInt( 0, NumStrands() - 1, spawnArgs.GetInt( "hang_cell" ) );
		hangJoint = (jointHandle_t)spawnArgs.GetInt( "hang_joint", "-1" );
		hangAt = spawnArgs.GetVector( "hang_at" );
		hangOut = spawnArgs.GetVector( "hang_out" );
		hangSkin = spawnArgs.GetBool( "hang_skin" );
		hook = spawnArgs.GetVector( "hang_hook" );
	}
	if ( IsType( idTetFlesh::Type ) ) {
		return;			// does the rest itself
	}

	// the savegame has the name of the monster's model: cut the piece out of it again
	softBody_t same;
	idRenderModel *model = tearManager.TearAgain( renderEntity.hModel, spawnArgs, same );
	if ( !model || same.NumJoints() != soft.NumJoints() || memcmp( same.used, soft.used, sizeof( same.used ) ) != 0 ) {
		if ( model ) {
			idTearManager::Carver()->Free( model );
		}
		FreeModelDef();
		renderEntity.hModel = NULL;
		PostEventMS( &EV_Remove, 0 );
		return;
	}
	SetPiece( model, soft.NumJoints() );
	mirror = soft.axis[0].Cross( soft.axis[1] ) * soft.axis[2] < 0.0f ? -1.0f : 1.0f;
	Clusters();
	Pose( vec3_origin );
	if ( modelDefHandle != -1 ) {
		gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
	}
	// what it lies on is not known to be there yet
	stillFrames = 0;
	tearManager.AddFlesh( this );
	BecomeActive( TH_THINK );
}

/*
====================
idTornFlesh::SetPiece
====================
*/
void idTornFlesh::SetPiece( idRenderModel *model, int numJoints ) {
	joints = (idJointMat *)Mem_Alloc16( numJoints * sizeof( joints[0] ) );
	renderEntity.hModel = model;
	renderEntity.joints = joints;
	renderEntity.numJoints = numJoints;
}

/*
idTornFlesh::Create
=====================
=======
=====================
idTornFlesh::SpawnPiece

Everything that doesn't depend on what the flesh is made of. Owns the model, also when it fails.
=====================
*/
idTornFlesh *idTornFlesh::SpawnPiece( const idTypeInfo &type, idAnimatedEntity *body, idRenderModel *model, const carveHole_t &hole,
		const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir ) {
	const renderEntity_t *re = body->GetRenderEntity();
	idDict args;
	for ( const idKeyValue *kv = body->spawnArgs.MatchPrefix( "mtr_carve" ); kv; kv = body->spawnArgs.MatchPrefix( "mtr_carve", kv ) ) {
		args.Set( kv->GetKey(), kv->GetValue() );
	}
	idGoreManager::SetBlood( args, idGoreManager::BloodOf( body ) );
	args.SetVector( "origin", re->origin );
	idTearManager::WriteTear( args, hole, ops, body->GetAnimator()->ModelHandle()->Name() );
	idEntity *ent = gameLocal.SpawnEntityType( type, &args );
	if ( !ent || !ent->IsType( type ) ) {
		idTearManager::Carver()->Free( model );
		return NULL;
	}
	idTornFlesh *flesh = static_cast<idTornFlesh *>( ent );
	flesh->renderEntity.customSkin = re->customSkin;
	memcpy( flesh->renderEntity.shaderParms, re->shaderParms, sizeof( re->shaderParms ) );
	flesh->renderEntity.noShadow = re->noShadow;
	flesh->body = body;
	flesh->joint = joint;
	const idMat3 toJoint = ( re->joints[joint].ToMat3() * re->axis ).Transpose();
	flesh->localOut = -dir * toJoint;
	flesh->state = FLESH_LOOSE;
	flesh->startTime = gameLocal.time;
	flesh->renderEntity.hModel = model;
	return flesh;
}

/*
====================
idTornFlesh::Hinge

	The side it hangs on while it is loose. false = nothing to hang on.
====================
*/
bool idTornFlesh::Hinge( void ) {
	idVec3 out;
	const renderEntity_t *re = BodyPose();
	if ( !re || !Homes( out ) ) {
		return false;
	}
	// held at the bottom more often than not: the flap folds down and out, and shows the hole
	idVec3 hinge = gameLocal.GetGravity();
	hinge.Normalize();
	hinge += idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() );
	hinge -= out * ( hinge * out );
	hinge.Normalize();
	localHinge = hinge * ( re->joints[joint].ToMat3() * re->axis ).Transpose();
	return true;
}

/*
====================
idTornFlesh::Create
====================
*/
idTornFlesh *idTornFlesh::Create( idAnimatedEntity *body, idRenderModel *model, const softBody_t &soft, const carveHole_t &hole,
		const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir, bool off, float force, bool burst, int kind ) {
	idTornFlesh *flesh = SpawnPiece( idTornFlesh::Type, body, model, hole, ops, joint, dir );
	if ( !flesh ) {
		return NULL;
	}
	flesh->soft = soft;
	flesh->SetPiece( model, soft.NumJoints() );
	flesh->mirror = soft.axis[0].Cross( soft.axis[1] ) * soft.axis[2] < 0.0f ? -1.0f : 1.0f;
	if ( !flesh->Hinge() ) {
		flesh->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}
	idVec3 out = -dir;

	const int numCells = soft.NumCells();
	for ( int c = 0; c < numCells; c++ ) {
		for ( int i = 0; i < SOFT_CELL_JOINTS; i++ ) {
			flesh->points[ c * SOFT_CELL_JOINTS + i ] = flesh->homes[ soft.Corner( c, i ) ];
		}
		flesh->strands[c].holds = soft.used[c];
		flesh->strands[c].snapTime = gameLocal.time + 100000000;
		flesh->strands[c].reach = soft.size * 4.0f;
		for ( int d = 0; d < 2; d++ ) {
			const int next = d == 0 ? c + 1 : c + soft.num[0];
			if ( ( d == 0 && ( c % soft.num[0] ) + 1 >= soft.num[0] ) || next >= numCells || !soft.used[c] || !soft.used[next] ) {
				continue;
			}
			face_t &face = flesh->faces[ flesh->numFaces++ ];
			face.cell[0] = c;
			face.cell[1] = next;
			face.bit = d == 0 ? 2 : 4;
			// flesh tears along its grain: strong in one direction and weak across it, and nowhere the same
			face.limit = ( d == 0 ? 0.9f : 0.45f ) * ( 0.5f + gameLocal.random.RandomFloat() );
			if ( kind == WOUND_SHOTGUN ) {
				face.limit *= d == 0 ? 1.2f : 0.35f;		// the pellets cut it into strips
			}
			face.holds = 1;
		}
	}
	flesh->Clusters();
	flesh->Pose( out );
	flesh->BecomeActive( TH_THINK );
	tearManager.AddFlesh( flesh );
	if ( off ) {
		flesh->Rip( dir, force, burst );
	}
	return flesh;
}

/*
====================
idTornFlesh::Homes

	False when the piece has nothing to hang on any more.
====================
*/
bool idTornFlesh::Homes( idVec3 &out ) {
	const renderEntity_t *re = BodyPose();
	if ( !re ) {
		return false;
	}
	const idVec3 before = homes[0];
	const int numCorners = 2 * ( soft.num[0] + 1 ) * ( soft.num[1] + 1 );
	for ( int i = 0; i < numCorners; i++ ) {
		if ( !SkinCorner( soft.corners[i], re, homes[i] ) ) {
			return false;
		}
	}
	const idMat3 axis = re->joints[joint].ToMat3() * re->axis;
	out = localOut * axis;
	// false after the body was teleported
	return before == vec3_origin || ( homes[0] - before ).LengthSqr() < Square( 80.0f );
}

/*
====================
idTornFlesh::BodyPose

	what it hangs on as it is now, NULL when that is gone
====================
*/
const renderEntity_t *idTornFlesh::BodyPose( void ) const {
	idEntity *ent = body.GetEntity();
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) ) {
		return NULL;
	}
	idAnimatedEntity *animated = static_cast<idAnimatedEntity *>( ent );
	animated->GetAnimator()->CreateFrame( gameLocal.time, false );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !re->joints || joint < 0 || joint >= re->numJoints || tearManager.IsCutOff( animated, joint ) ) {
		return NULL;
	}
	return re;
}

/*
====================
idTornFlesh::SkinCorner
====================
*/
bool idTornFlesh::SkinCorner( const softCorner_t &corner, const renderEntity_t *re, idVec3 &world ) const {
	idVec3 p( 0.0f, 0.0f, 0.0f );
	for ( int j = 0; j < corner.numJoints; j++ ) {
		if ( corner.joint[j] < 0 || corner.joint[j] >= re->numJoints ) {
			return false;
		}
		p += re->joints[ corner.joint[j] ] * corner.sw[j];
	}
	world = re->origin + p * re->axis;
	return true;
}

/*
====================
idTornFlesh::SkinHome

	the middle of the skin of the piece, where it was on the body
====================
*/
idVec3 idTornFlesh::SkinHome( void ) const {
	idVec3 at( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < 2 * ( soft.num[0] + 1 ) * ( soft.num[1] + 1 ); i += 2 ) {
		at += homes[i] * ( 1.0f / ( ( soft.num[0] + 1 ) * ( soft.num[1] + 1 ) ) );
	}
	return at;
}

/*
====================
idTornFlesh::Shift
====================
*/
void idTornFlesh::Shift( const idVec3 &move ) {
	for ( int i = 0; i < soft.NumCells() * SOFT_CELL_JOINTS; i++ ) {
		points[i] += move;
	}
}

/*
====================
idTornFlesh::Push
====================
*/
void idTornFlesh::Push( const idVec3 &speed ) {
	for ( int i = 0; i < soft.NumCells() * SOFT_CELL_JOINTS; i++ ) {
		velocities[i] += speed;
	}
}

/*
====================
idTornFlesh::Kick

	every cell in a direction of its own
====================
*/
void idTornFlesh::Kick( const idVec3 &speed, float stray ) {
	for ( int c = 0; c < soft.NumCells(); c++ ) {
		const idVec3 kick( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() );
		for ( int i = 0; i < SOFT_CELL_JOINTS; i++ ) {
			velocities[ c * SOFT_CELL_JOINTS + i ] += kick * stray + speed;
		}
	}
}

/*
====================
idTornFlesh::Throw

	one side comes off first
====================
*/
void idTornFlesh::Throw( const idVec3 &push, const idVec3 &lead, float stray ) {
	const idVec3 center = Center();
	for ( int i = 0; i < soft.NumCells() * SOFT_CELL_JOINTS; i++ ) {
		velocities[i] += push * ( 1.0f + 0.7f * idMath::ClampFloat( -1.0f, 1.0f, ( points[i] - center ) * lead / Max( soft.size, 1.0f ) ) );
	}
	Kick( vec3_origin, stray );
}

/*
====================
idTornFlesh::Shatter

	only this share of it still holds together
====================
*/
void idTornFlesh::Shatter( float share ) {
	for ( int f = 0; f < numFaces; f++ ) {
		faces[f].holds &= gameLocal.random.RandomFloat() < share;
	}
	Clusters();
}

/*
====================
idTornFlesh::CellCenter
====================
*/
idVec3 idTornFlesh::CellCenter( int cell ) const {
	idVec3 center( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < SOFT_CELL_JOINTS; i++ ) {
		center += points[ cell * SOFT_CELL_JOINTS + i ];
	}
	return center * ( 1.0f / SOFT_CELL_JOINTS );
}

/*
====================
idTornFlesh::Center
====================
*/
idVec3 idTornFlesh::Center( void ) const {
	idVec3 center( 0.0f, 0.0f, 0.0f );
	int num = 0;
	for ( int c = 0; c < soft.NumCells(); c++ ) {
		if ( soft.used[c] ) {
			center += CellCenter( c );
			num++;
		}
	}
	return center * ( 1.0f / Max( num, 1 ) );
}

/*
====================
idTornFlesh::StrandEnd
====================
*/
idVec3 idTornFlesh::StrandEnd( int cell, bool home ) const {
	idVec3 end( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < SOFT_CELL_JOINTS; i++ ) {
		end += ( home ? homes[ soft.Corner( cell, i ) ] : points[ cell * SOFT_CELL_JOINTS + i ] ) * softBody_t::CornerWeight( i, soft.strandAt[cell] );
	}
	return end;
}

/*
====================
idTornFlesh::Holding
====================
*/
int idTornFlesh::Holding( void ) const {
	int num = 0;
	for ( int c = 0; c < NumStrands(); c++ ) {
		num += strands[c].holds;
	}
	return num;
}

/*
====================
idTornFlesh::Clusters

	Which corners are still one: those that a chain of whole faces holds together.
====================
*/
void idTornFlesh::Clusters( void ) {
	for ( int i = 0; i < MAX_PARTICLES; i++ ) {
		cluster[i] = i;
	}
	bool changed = true;
	while ( changed ) {
		changed = false;
		for ( int f = 0; f < numFaces; f++ ) {
			for ( int i = 0; i < SOFT_CELL_JOINTS && faces[f].holds; i++ ) {
				if ( !( i & faces[f].bit ) ) {
					continue;
				}
				int &a = cluster[ faces[f].cell[0] * SOFT_CELL_JOINTS + i ];
				int &b = cluster[ faces[f].cell[1] * SOFT_CELL_JOINTS + ( i & ~faces[f].bit ) ];
				if ( a != b ) {
					a = b = Min( a, b );
					changed = true;
				}
			}
		}
	}
}

/*
====================
idTornFlesh::Weld

	Corners that are one share the average
====================
*/
void idTornFlesh::Weld( idVec3 *values ) const {
	idVec3 sum[MAX_PARTICLES];
	int count[MAX_PARTICLES];
	const int num = soft.NumCells() * SOFT_CELL_JOINTS;
	for ( int i = 0; i < num; i++ ) {
		sum[i].Zero();
		count[i] = 0;
	}
	for ( int i = 0; i < num; i++ ) {
		sum[ cluster[i] ] += values[i];
		count[ cluster[i] ]++;
	}
	for ( int i = 0; i < num; i++ ) {
		if ( count[ cluster[i] ] > 1 ) {
			values[i] = sum[ cluster[i] ] * ( 1.0f / count[ cluster[i] ] );
		}
	}
}

/*
====================
idTornFlesh::Snap
====================
*/
void idTornFlesh::Snap( int s ) {
	strand_t &strand = strands[s];
	if ( !strand.holds ) {
		return;
	}
	idVec3 back = StrandEnd( s, true ) - StrandEnd( s, false );
	if ( back.Normalize() < 0.01f ) {
		back = StrandTurn( s )[0];
	}
	strand.holds = 0;
	strand.snapTime = gameLocal.time;
	strand.local = back * StrandTurn( s ).Transpose();
}

/*
====================
HangLength
====================
*/
float idTornFlesh::HangLength( void ) const {
	return idMath::ClampFloat( 1.0f, 3.5f, soft.size * 0.45f );
}

/*
====================
idTornFlesh::Dangle
====================
*/
void idTornFlesh::Dangle( idAnimatedEntity *from, jointHandle_t onJoint, const idVec3 &at, const idVec3 &out, bool skin ) {
	const renderEntity_t *re = from->GetRenderEntity();
	if ( !re->joints || onJoint < 0 || onJoint >= re->numJoints ) {
		return;
	}
	hangCell = -1;
	for ( int c = 0; c < NumStrands(); c++ ) {
		if ( HasStrand( c ) && ( hangCell < 0 || ( StrandCenter( c ) - at ).LengthSqr() < ( StrandCenter( hangCell ) - at ).LengthSqr() ) ) {
			hangCell = c;
		}
	}
	if ( hangCell < 0 ) {
		hangCell = 0;
		return;
	}
	for ( int c = 0; c < NumStrands(); c++ ) {
		if ( c != hangCell ) {
			Snap( c );
		}
	}
	strands[hangCell].holds = 1;
	const idMat3 frame = re->joints[onJoint].ToMat3() * re->axis;
	body = from;
	hangJoint = onJoint;
	hangAt = ( at - re->origin - re->joints[onJoint].ToVec3() * re->axis ) * frame.Transpose();
	hangOut = out * frame.Transpose();
	hangSkin = skin;
	hangOps = -1;
	hook = at;
	hookTime = startTime = gameLocal.time;
	state = FLESH_DANGLING;
	stillFrames = 0;
	spawnArgs.SetInt( "hang_cell", hangCell );
	spawnArgs.SetInt( "hang_joint", hangJoint );
	spawnArgs.SetVector( "hang_at", hangAt );
	spawnArgs.SetVector( "hang_out", hangOut );
	spawnArgs.SetBool( "hang_skin", hangSkin );
	spawnArgs.SetVector( "hang_hook", hook );
	BecomeActive( TH_THINK );
}

/*
====================
idTornFlesh::Hook

	Where the strand holds on now. False when there is nothing left to hang on.
====================
*/
bool idTornFlesh::Hook( idVec3 &out ) {
	idEntity *ent = body.GetEntity();
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) ) {
		return false;
	}
	idAnimatedEntity *animated = static_cast<idAnimatedEntity *>( ent );
	const renderEntity_t *re = ent->GetRenderEntity();
	if ( !re->joints || hangJoint < 0 || hangJoint >= re->numJoints || !idTearManager::StillHasJoint( animated, hangJoint, hangOps ) || tearManager.IsCutOff( animated, hangJoint ) ) {
		return false;
	}
	animated->GetAnimator()->CreateFrame( gameLocal.time, false );
	const idMat3 frame = re->joints[hangJoint].ToMat3() * re->axis;
	const idVec3 at = re->origin + re->joints[hangJoint].ToVec3() * re->axis + hangAt * frame;
	if ( ( at - hook ).LengthSqr() > Square( 80.0f ) ) {
		// teleported: come along, or it would be pulled across the level
		Shift( at - hook );
	}
	hook = at;
	out = hangOut * frame;
	return true;
}

/*
====================
idTornFlesh::LetGo
====================
*/
void idTornFlesh::LetGo( void ) {
	Snap( hangCell );
	body = NULL;
	state = FLESH_FREE;
	startTime = gameLocal.time;
	stillFrames = 0;
	ground = NULL;
}

/*
====================
idTornFlesh::IsNear
====================
*/
bool idTornFlesh::IsNear( const idVec3 &point ) const {
	return ( point - Center() ).LengthSqr() < Square( soft.size * 1.8f );
}

/*
====================
idTornFlesh::Shake

	A hit on flesh that hangs loose
====================
*/
void idTornFlesh::Shake( const idVec3 &dir ) {
	stillFrames = 0;
	Kick( dir * -60.0f, 60.0f );
}

/*
====================
idTornFlesh::Rip
====================
*/
void idTornFlesh::Rip( const idVec3 &dir, float force, bool burst ) {
	idVec3 out;
	if ( state == FLESH_DANGLING ) {
		LetGo();
		Push( dir * ( 160.0f * force ) );
		return;
	}
	if ( state != FLESH_LOOSE || !Homes( out ) ) {
		return;			// Think lets it go
	}
	state = FLESH_RIPPING;
	startTime = gameLocal.time;
	stillFrames = 0;
	// out of the wound, to the side it was hit from: along with the shot would be into the body
	const idVec3 side = out.Cross( idVec3( 0.0f, 0.0f, 1.0f ) ) * gameLocal.random.CRandomFloat();
	idVec3 push = ( out + side * 0.6f + idVec3( 0.0f, 0.0f, 0.45f ) ) * ( 150.0f * idMath::ClampFloat( 0.8f, 1.8f, force ) );
	if ( burst ) {
		// Nothing is behind it any more: it goes with the shot, and most of it is in pieces already.
		push = ( dir + side * 0.4f + idVec3( 0.0f, 0.0f, 0.5f ) ) * ( 110.0f * force );
		Shatter( 0.3f );
	}
	const idVec3 center = Center();
	// one side comes off first, and every cell is thrown a bit differently: that is what splits them
	const idVec3 lead = out.Cross( idVec3( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() ) );
	Throw( push, lead, ( burst ? 130.0f : 70.0f ) * force );
	for ( int c = 0; c < NumStrands(); c++ ) {
		strands[c].reach = soft.size * ( 0.8f + 2.2f * gameLocal.random.RandomFloat() ) * ( g_tearStretch.GetFloat() * GoreLevel().stretch );
		if ( strands[c].holds ) {
			strands[c].snapTime = gameLocal.time + ( burst ? gameLocal.random.RandomInt( 150 ) : 120 + gameLocal.random.RandomInt( 700 ) );
		}
	}

	bloodFluid.Burst( this, center, out, 0.6f, 160.0f, 4.0f + soft.size * 0.5f );
	bloodWound_t wound;
	wound.ent = this;
	wound.joint = INVALID_JOINT;
	wound.origin = center;
	wound.dir = -out;
	wound.radius = Min( soft.size * 0.4f, 2.0f );
	wound.flow = 2.5f;
	wound.seconds = 5.0f;
	bloodFluid.AddWound( wound );
	const char *sound = body.GetEntity()->spawnArgs.GetString( "snd_gibbed" );
	if ( !goreSounds.Play( burst ? GORE_BURST : GORE_TEAR, center ) && sound[0] ) {
		StartSoundShader( declManager->FindSound( sound ), SND_CHANNEL_ANY, 0, false, NULL );
	}
}

/*
====================
idTornFlesh::Collide

	Wet flesh sticks more than it slides.
====================
*/
void idTornFlesh::Collide( const idVec3 &from, idVec3 &to ) {
	trace_t hit;
	if ( !idTearManager::SlidePoint( this, from, to, FLESH_RADIUS, 0.5f, hit ) ) {
		return;
	}
	idEntity *other = gameLocal.entities[ hit.c.entityNum ];
	if ( hit.c.entityNum != ENTITYNUM_WORLD && other ) {
		ground = other;
		groundOrigin = other->GetPhysics()->GetOrigin();
	}
}

/*
====================
idTornFlesh::CellAxes

	From the middle of one side of the cell to the middle of the other, as it is now
====================
*/
void idTornFlesh::CellAxes( int cell, idVec3 axes[3] ) const {
	for ( int d = 0; d < 3; d++ ) {
		axes[d].Zero();
		for ( int i = 0; i < SOFT_CELL_JOINTS; i++ ) {
			const idVec3 &p = points[ cell * SOFT_CELL_JOINTS + i ];
			axes[d] += ( i & ( 1 << d ) ) ? p : -p;
		}
		axes[d] *= 0.25f;
	}
}

/*
====================
SquareAxes

	Makes three axes square to each other, each giving way as much as the others, and one unit long. Flat or inverted
	cells get a valid turn too, so that they unfold again.
====================
*/

/*
====================
idTornFlesh::SquareAxes

	Makes three axes square to each other, each giving way as much as the others, and one unit long. Flat or inverted
	cells get a valid turn too, so that they unfold again.
====================
*/
void idTornFlesh::SquareAxes( idVec3 axes[3], float mirror ) {
	for ( int d = 0; d < 3; d++ ) {
		if ( axes[d].Normalize() < 1e-4f ) {
			axes[d] = axes[( d + 1 ) % 3].Cross( axes[( d + 2 ) % 3] ) * mirror;
			if ( axes[d].Normalize() < 1e-4f ) {
				axes[d].Zero();
				axes[d][d] = 1.0f;
			}
		}
	}
	if ( axes[0].Cross( axes[1] ) * axes[2] * mirror < 0.0f ) {
		axes[0] = -axes[0];		// inside out: the thin direction flips back
	}
	for ( int n = 0; n < 2; n++ ) {
		const float a = axes[0] * axes[1] * 0.5f, b = axes[1] * axes[2] * 0.5f, c = axes[2] * axes[0] * 0.5f;
		const idVec3 u = axes[0] - axes[1] * a - axes[2] * c;
		const idVec3 v = axes[1] - axes[0] * a - axes[2] * b;
		const idVec3 w = axes[2] - axes[0] * c - axes[1] * b;
		axes[0] = u;
		axes[1] = v;
		axes[2] = w;
		for ( int d = 0; d < 3; d++ ) {
			axes[d].Normalize();
		}
	}
	// what is left of the error goes to the last ones
	axes[1] -= axes[0] * ( axes[0] * axes[1] );
	if ( axes[1].Normalize() < 1e-3f ) {
		idVec3 other;
		axes[0].NormalVectors( axes[1], other );
	}
	axes[2] = axes[0].Cross( axes[1] ) * mirror;
}

/*
====================
idTornFlesh::Simulate

	Position based dynamics: move everything, then put it right again as well as flesh of this softness does.
====================
*/
void idTornFlesh::Simulate( const idVec3 &out ) {
	const float dt = idMath::ClampFloat( 0.004f, 0.034f, gameLocal.Tic60Seconds() );
	const int age = gameLocal.time - startTime;
	const int numCells = soft.NumCells();
	const int num = numCells * SOFT_CELL_JOINTS;
	idVec3 old[MAX_PARTICLES];
	int c, d, i, n;

	if ( state == FLESH_RIPPING ) {
		for ( c = 0; c < numCells; c++ ) {
			if ( !strands[c].holds ) {
				continue;
			}
			const idVec3 pull = StrandEnd( c, true ) - StrandEnd( c, false );
			if ( gameLocal.time >= strands[c].snapTime || pull.LengthSqr() > Square( strands[c].reach ) ) {
				Snap( c );
				continue;
			}
			for ( i = 0; i < SOFT_CELL_JOINTS; i++ ) {
				velocities[ c * SOFT_CELL_JOINTS + i ] += pull * ( FLESH_PULL * dt * 2.0f * softBody_t::CornerWeight( i, soft.strandAt[c] ) );
			}
		}
		if ( !Holding() ) {
			state = FLESH_FREE;
			startTime = gameLocal.time;
		}
	}
	for ( i = 0; i < num; i++ ) {
		old[i] = points[i];
		velocities[i] += gameLocal.GetGravity() * dt;
		velocities[i] *= 1.0f - ( state == FLESH_DANGLING ? 2.5f : 1.2f ) * dt;
		points[i] += velocities[i] * dt;
	}

	idVec3 homeCenter( 0.0f, 0.0f, 0.0f ), hinge( 0.0f, 0.0f, 0.0f );
	if ( state == FLESH_LOOSE ) {
		const int numCorners = 2 * ( soft.num[0] + 1 ) * ( soft.num[1] + 1 );
		for ( i = 0; i < numCorners; i++ ) {
			homeCenter += homes[i];
		}
		homeCenter *= 1.0f / numCorners;
		const renderEntity_t *re = body.GetEntity()->GetRenderEntity();
		hinge = localHinge * re->joints[joint].ToMat3() * re->axis;
	}

	const float stiff = idMath::ClampFloat( 0.03f, 0.9f, 0.3f / g_tearWobble.GetFloat() );
	for ( n = 0; n < FLESH_ITERATIONS; n++ ) {
		// every cell wants to be the box it was
		for ( c = 0; c < numCells; c++ ) {
			if ( !soft.used[c] ) {
				continue;
			}
			idVec3 axes[3];
			CellAxes( c, axes );
			float length[3], volume = 1.0f;
			for ( d = 0; d < 3; d++ ) {
				length[d] = axes[d].Length() / soft.cell[d];
				volume *= Max( length[d], 0.1f );
			}
			SquareAxes( axes, mirror );
			// stretched one way it gets thinner the other two, like something full of water
			const float swell = idMath::ClampFloat( 0.7f, 1.4f, idMath::Pow( 1.0f / volume, 1.0f / 3.0f ) );
			for ( d = 0; d < 3; d++ ) {
				axes[d] *= 0.5f * soft.cell[d] * ( 0.5f + 0.5f * idMath::ClampFloat( 0.3f, 2.5f, length[d] * swell ) );
			}
			const idVec3 center = CellCenter( c );
			for ( i = 0; i < SOFT_CELL_JOINTS; i++ ) {
				idVec3 &p = points[ c * SOFT_CELL_JOINTS + i ];
				const idVec3 goal = center + axes[0] * ( i & 1 ? 1.0f : -1.0f ) + axes[1] * ( i & 2 ? 1.0f : -1.0f ) + axes[2] * ( i & 4 ? 1.0f : -1.0f );
				p += ( goal - p ) * stiff;
			}
		}
		Weld( points );
			if ( state == FLESH_DANGLING ) {
				// a sinew that can bend but not stretch
				const idVec3 gap = StrandEnd( hangCell, false ) - hook;
				const float dist = gap.Length(), reach = HangLength();
				if ( dist > reach ) {
					float sum = 0.0f;
					for ( i = 0; i < SOFT_CELL_JOINTS; i++ ) {
						sum += Square( softBody_t::CornerWeight( i, soft.strandAt[hangCell] ) );
					}
					const idVec3 back = gap * ( ( reach / dist - 1.0f ) / sum );
					for ( i = 0; i < SOFT_CELL_JOINTS; i++ ) {
						points[ hangCell * SOFT_CELL_JOINTS + i ] += back * softBody_t::CornerWeight( i, soft.strandAt[hangCell] );
					}
				}
				for ( i = 0; i < num && hangSkin; i++ ) {
					const float depth = ( points[i] - hook ) * out;
					if ( depth < 0.0f ) {
						points[i] -= out * depth;
					}
				}
			}
		if ( state == FLESH_LOOSE ) {
			// held at the hinge, further out of the wound the longer it hangs there on the other side
			const float open = idMath::ClampFloat( 0.0f, 1.0f, age * 0.0006f );
			for ( i = 0; i < num; i++ ) {
				const idVec3 &home = homes[ soft.Corner( i / SOFT_CELL_JOINTS, i % SOFT_CELL_JOINTS ) ];
				const float away = 0.5f - 0.5f * idMath::ClampFloat( -1.0f, 1.0f, ( home - homeCenter ) * hinge / Max( soft.size, 0.5f ) );
				const float hold = 0.5f * Square( 1.0f - away ) * ( 1.0f - away * 0.5f );
				points[i] += ( home + out * ( soft.size * ( 0.1f + away * ( 0.3f + open ) ) ) - points[i] ) * Max( hold, 0.03f * ( 1.0f - open ) );
				// not back into the body
				const float depth = ( points[i] - home ) * out;
				if ( depth < 0.0f ) {
					points[i] -= out * depth;
				}
			}
		}
	}

	// neighbours that were pulled too far apart come off each other
	bool split = false;
	for ( i = 0; i < numFaces; i++ ) {
		face_t &face = faces[i];
		if ( !face.holds || ( state == FLESH_LOOSE && age < 200 ) ) {
			continue;
		}
		const float rest = soft.cell[ face.bit == 2 ? 1 : 2 ];
		const float now = ( CellCenter( face.cell[0] ) - CellCenter( face.cell[1] ) ).Length();
		if ( now > rest * ( 1.0f + face.limit * ( g_tearStretch.GetFloat() * GoreLevel().stretch ) ) ) {
			face.holds = 0;
			split = true;
		}
	}
	if ( split ) {
		Clusters();
	}

	float fastest = 0.0f;
	bool landed = false;
	for ( i = 0; i < num; i++ ) {
		if ( !Used( i ) ) {
			continue;
		}
		if ( cluster[i] != i ) {			// one trace for corners that are one
			points[i] = points[ cluster[i] ];
			velocities[i] = velocities[ cluster[i] ];
			continue;
		}
		if ( state != FLESH_LOOSE ) {
			// a corner that got caught behind something goes back to the others
			const idVec3 center = CellCenter( i / SOFT_CELL_JOINTS );
			if ( ( points[i] - center ).LengthSqr() > Square( ( soft.cell.x + soft.cell.y + soft.cell.z ) * 1.5f ) ) {
				old[i] = points[i] = center;
			} else {
				const idVec3 wanted = points[i];
				Collide( old[i], points[i] );
				landed |= ( points[i] - wanted ).LengthSqr() > Square( SPLAT_SPEED * dt );
			}
		}
		const idVec3 move = points[i] - old[i];
		fastest = Max( fastest, move.LengthSqr() );
		velocities[i] = move / dt;
		velocities[i].Truncate( 700.0f );
	}
	if ( landed ) {
		Splat();
	}
	CountStill( fastest, age );
}

/*
====================
idTornFlesh::Splat
====================
*/
void idTornFlesh::Splat( void ) {
	if ( splats < MAX_SPLATS && gameLocal.time >= nextSplat ) {
		goreSounds.Play( GORE_SPLAT, Center() );
		splats++;
		nextSplat = gameLocal.time + 350;
	}
}

/*
====================
idTornFlesh::CountStill

	fastest = the longest way a point went in this frame, squared
====================
*/
void idTornFlesh::CountStill( float fastest, int age ) {
	if ( state == FLESH_DANGLING && gameLocal.time - hookTime > SWING_TIME ) {
		fastest = 0.0f;		// soft flesh never comes to rest completely
	}
	if ( state == FLESH_FREE ) {
		// Between the floor and its own weight a piece of tetrahedra trembles for as long as it exists. Watching only the
		// fastest point kept every piece of a level awake, and 128 of them took 15 ms of each game step.
		const idVec3 center = Center();
		if ( ( center - settledAt ).LengthSqr() > Square( SETTLED_MOVE ) ) {
			settledAt = center;
			settledTime = gameLocal.time;
		} else if ( gameLocal.time - settledTime > SETTLED_TIME ) {
			fastest = 0.0f;
		}
	}
	stillFrames = ( state == FLESH_FREE || state == FLESH_DANGLING ) && age > 500 && fastest < Square( 0.1f ) ? stillFrames + 1 : 0;
}

/*
=======
=====================
idTornFlesh::PoseStrand
=====================
*/
void idTornFlesh::PoseStrand( int c, const idVec3 &out, const idVec3 &center, idJointMat *mats, idBounds &bounds ) const {
	const strand_t &strand = strands[c];
	const idMat3 turn = StrandTurn( c );
	idVec3 pos[SOFT_STRAND_JOINTS];
	float scale[SOFT_STRAND_JOINTS];
	idVec3 along;
	if ( !HasStrand( c ) ) {
		for ( int j = 0; j < SOFT_STRAND_JOINTS; j++ ) {
			mats[j].SetRotation( mat3_identity );
			mats[j].SetTranslation( vec3_origin );
		}
		return;
	}
	pos[3] = StrandEnd( c, false );
	if ( strand.holds ) {
		const bool sinew = state == FLESH_DANGLING;
		pos[0] = sinew ? hook - out * 0.7f : StrandEnd( c, true ) - out * 0.5f;
		along = pos[3] - pos[0];
		const float length = along.Normalize();
		pos[1] = pos[2] = ( pos[0] + pos[3] ) * 0.5f;
		// it gets thinner while it stretches
		scale[0] = scale[3] = 1.0f;
		scale[1] = scale[2] = sinew ? 1.6f : 1.0f / ( 1.0f + length / Max( soft.size, 1.0f ) );
	} else {
		// both ends snap back; the one in the wound disappears in its flesh
		const float t = idMath::ClampFloat( 0.0f, 1.0f, (float)( gameLocal.time - strand.snapTime ) / STRAND_SHRINK );
		const idVec3 back = strand.local * turn;
		const bool wound = t < 1.0f && body.GetEntity() != NULL && state != FLESH_DANGLING;
		const float stub = 0.35f * soft.size;
		pos[2] = pos[3] + back * ( stub * ( 1.0f + 1.5f * ( 1.0f - t ) ) );
		scale[3] = 1.0f;
		scale[2] = 0.15f;
		pos[0] = wound ? StrandEnd( c, true ) - out * 0.5f : pos[3];
		pos[1] = pos[0] + ( wound ? -back * ( stub * 2.5f * ( 1.0f - t ) ) : vec3_origin );
		scale[0] = wound ? 1.0f - t : 0.0f;
		scale[1] = 0.1f * scale[0];
		along = -back;
	}
	if ( along.LengthSqr() < 0.5f ) {
		along = turn[0];
	}
	idVec3 across, down;
	along.NormalVectors( across, down );
	down = along.Cross( across );
	for ( int d = 0; d < SOFT_STRAND_JOINTS; d++ ) {
		mats[d].SetRotation( idMat3( along, across * scale[d], down * scale[d] ) );
		mats[d].SetTranslation( pos[d] - center );
		bounds.AddPoint( pos[d] - center );
	}
}

/*
====================
idTornFlesh::Pose
====================
*/
void idTornFlesh::Pose( const idVec3 &out ) {
	const int numCells = soft.NumCells();
	const idVec3 center = Center();
	idMat3 turns[MAX_PARTICLES];
	idBounds bounds;
	int c, i;
	bounds.Clear();
	bounds.AddPoint( vec3_origin );
	for ( i = 0; i < numCells * SOFT_CELL_JOINTS; i++ ) {
		turns[i].Zero();
	}
	for ( c = 0; c < numCells; c++ ) {
		idVec3 axes[3];
		CellAxes( c, axes );
		SquareAxes( axes, mirror );
		if ( soft.used[c] ) {
			cells[c] = soft.axis.Transpose() * idMat3( axes[0], axes[1], axes[2] );
		}
		for ( i = 0; i < SOFT_CELL_JOINTS && soft.used[c]; i++ ) {
			turns[ cluster[ c * SOFT_CELL_JOINTS + i ] ] += cells[c];
		}
	}
	for ( i = 0; i < numCells * SOFT_CELL_JOINTS; i++ ) {
		// skin that sticks out of its cell follows the turn of all the cells that meet there, without a seam
		c = i / SOFT_CELL_JOINTS;
		if ( !soft.used[c] ) {
			joints[i].SetRotation( mat3_identity );
			joints[i].SetTranslation( vec3_origin );
			continue;
		}
		idMat3 turn = turns[ cluster[i] ];
		if ( turn[0].Normalize() < 0.1f || turn[1].Normalize() < 0.1f || turn[2].Normalize() < 0.1f ) {
			turn = cells[c];
		} else {
			turn.OrthoNormalizeSelf();
		}
		joints[i].SetRotation( turn );
		joints[i].SetTranslation( points[i] - center );
		bounds.AddPoint( points[i] - center );
	}
	for ( c = 0; c < numCells; c++ ) {
		PoseStrand( c, out, center, joints + numCells * SOFT_CELL_JOINTS + c * SOFT_STRAND_JOINTS, bounds );
	}
	renderEntity.bounds = bounds.Expand( Max( soft.size * 0.6f, 1.0f ) );
	GetPhysics()->SetOrigin( center );
	GetPhysics()->SetAxis( mat3_identity );
	UpdateVisuals();
}

/*
====================
idTornFlesh::Think
====================
*/
void idTornFlesh::Think( void ) {
	if ( !gameLocal.newTic60 ) {
		return;		// 60 times a second at any step rate: more would only make it stiffer and cost twice as much
	}
	if ( ( thinkFlags & TH_THINK ) && joints ) {
		idVec3 out( 0.0f, 0.0f, 1.0f );
		idEntity *ent = body.GetEntity();
		if ( state == FLESH_DANGLING ) {
			const idVec3 before = hook;
			if ( ent && ent->fl.isDormant ) {
				Present();
				return;
			}
			if ( !Hook( out ) ) {
				LetGo();
			} else if ( ( hook - before ).LengthSqr() > Square( 0.05f ) ) {
				hookTime = gameLocal.time;
				stillFrames = 0;
			}
		} else if ( state != FLESH_FREE ) {
			if ( ent && ent->fl.isDormant ) {
				Present();
				return;
			}
			if ( !Homes( out ) ) {
				for ( int c = 0; c < NumStrands(); c++ ) {
					Snap( c );
				}
				body = NULL;
				state = FLESH_FREE;
				startTime = gameLocal.time;
			} else if ( state == FLESH_LOOSE && gameLocal.time - startTime > LOOSE_TIME ) {
				idAnimatedEntity *from = static_cast<idAnimatedEntity *>( ent );
				if ( gameLocal.random.RandomFloat() < 0.6f * g_tearDangle.GetFloat() * GoreLevel().dangle && tearManager.NumDangling( from ) < MAX_DANGLING ) {
					// it slides out of the wound but one side holds on
					const renderEntity_t *re = from->GetRenderEntity();
					const idVec3 side = localHinge * re->joints[joint].ToMat3() * re->axis;
					Dangle( from, joint, SkinHome() + side * ( soft.size * 0.8f ), out, true );
				} else {
					Rip( -out, 0.5f );		// its own weight
				}
			}
		} else if ( ent && ( gameLocal.time - startTime > STRAND_SHRINK || !Homes( out ) ) ) {
			body = NULL;				// the ends of the strands in the wound are gone
		}
		if ( stillFrames < FLESH_STILL_FRAMES ) {
			Simulate( out );
			Pose( out );
		} else {
			// what it hangs on wakes it up above, a lift or a door that takes the floor away wakes it up
			idEntity *floor = ground.GetEntity();
			if ( state == FLESH_DANGLING ) {
				// keeps looking whether the body moves
			} else if ( !floor ) {
				BecomeInactive( TH_THINK );
			} else if ( ( floor->GetPhysics()->GetOrigin() - groundOrigin ).LengthSqr() > 0.01f ) {
				stillFrames = 0;
				ground = NULL;
			}
		}
	}
	Present();
}
