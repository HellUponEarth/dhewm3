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
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "Tear.h"
#include "Sinew.h"
#include "GoreLevel.h"

// see Sinew.h

extern idCVar		g_tearStretch;
extern idCVar		g_tearDebug;

static const int	MAX_SINEWS			= 24;		// entities in a level, the oldest one goes
static const int	SINEW_ITERATIONS	= 4;
static const int	SINEW_SHRINK		= 220;		// ms
static const int	SINEW_STILL_FRAMES	= 30;
static const int	SINEW_SWING_TIME	= 4000;		// ms after the last move of a body

CLASS_DECLARATION( idEntity, idSinews )
END_CLASS

/*
====================
idSinews::idSinews
====================
*/
idSinews::idSinews( void ) {
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		owners[i] = NULL;
		ownerOps[i] = -1;
	}
	numSinews = 0;
	memset( sinews, 0, sizeof( sinews ) );
	stillFrames = 0;
	moveTime = 0;
	joints = NULL;
}

/*
====================
idSinews::~idSinews
====================
*/
idSinews::~idSinews( void ) {
	// the renderer lets go of the model first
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
idSinews::Save
====================
*/
void idSinews::Save( idSaveGame *savefile ) const {
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		owners[i].Save( savefile );
	}
	savefile->WriteInt( numSinews );
	savefile->Write( sinews, sizeof( sinews ) );
	savefile->WriteInt( moveTime );
}

/*
====================
idSinews::Restore
====================
*/
void idSinews::Restore( idRestoreGame *savefile ) {
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		owners[i].Restore( savefile );
	}
	savefile->ReadInt( numSinews );
	savefile->Read( sinews, sizeof( sinews ) );
	savefile->ReadInt( moveTime );
	numSinews = idMath::ClampInt( 0, MAX_CARVE_TIES, numSinews );
	if ( !SetPiece( spawnArgs.GetString( "tear_model" ) ) ) {
		FreeModelDef();
		renderEntity.hModel = NULL;
		PostEventMS( &EV_Remove, 0 );
		return;
	}
	Pose();
	if ( modelDefHandle != -1 ) {
		gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
	}
	BecomeActive( TH_THINK );
}

/*
====================
idSinews::SetPiece

	modelName: any MD5 mesh, the new one is a copy without its surfaces
====================
*/
bool idSinews::SetPiece( const char *modelName ) {
	const idMaterial *flesh = tearManager.FleshMaterial( spawnArgs );
	idRenderModel *model = NULL;
	if ( idTearManager::Carver() && modelName[0] && flesh && numSinews > 0 ) {
		model = idTearManager::Carver()->Sinews( renderModelManager->FindModel( modelName ), spawnArgs.GetInt( "sinew_seed" ), numSinews, spawnArgs.GetFloat( "sinew_size", "0.5" ), flesh );
	}
	if ( !model ) {
		return false;
	}
	joints = (idJointMat *)Mem_Alloc16( numSinews * SINEW_JOINTS * sizeof( joints[0] ) );
	renderEntity.hModel = model;
	renderEntity.joints = joints;
	renderEntity.numJoints = numSinews * SINEW_JOINTS;
	return true;
}

/*
====================
idSinews::Owner
====================
*/
int idSinews::Owner( idEntity *ent ) {
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		if ( owners[i].GetEntity() == ent ) {
			return i;
		}
	}
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		bool used = false;
		for ( int s = 0; s < numSinews; s++ ) {
			used |= sinews[s].owner[0] == i || sinews[s].owner[1] == i;
		}
		if ( !used ) {
			owners[i] = ent;
			ownerOps[i] = -1;
			return i;
		}
	}
	return -1;
}

/*
====================
idSinews::Create
====================
*/
void idSinews::Create( idAnimatedEntity *a, idAnimatedEntity *b, const carveTie_t *ties, int num, float stretch ) {
	if ( num <= 0 || !a->GetAnimator()->ModelHandle() ) {
		return;
	}
	idSinews *oldest = NULL;
	int count = 0;
	for ( idEntity *e = gameLocal.spawnedEntities.Next(); e != NULL; e = e->spawnNode.Next() ) {
		if ( e->IsType( idSinews::Type ) && !e->IsHidden() ) {
			count++;
			if ( !oldest || e->spawnArgs.GetInt( "sinew_time" ) < oldest->spawnArgs.GetInt( "sinew_time" ) ) {
				oldest = static_cast<idSinews *>( e );
			}
		}
	}
	if ( count >= MAX_SINEWS ) {
		oldest->Hide();
		oldest->PostEventMS( &EV_Remove, 0 );
	}
	idDict args;
	for ( const idKeyValue *kv = a->spawnArgs.MatchPrefix( "mtr_carve" ); kv; kv = a->spawnArgs.MatchPrefix( "mtr_carve", kv ) ) {
		args.Set( kv->GetKey(), kv->GetValue() );
	}
	idGoreManager::SetBlood( args, idGoreManager::BloodOf( a ) );
	args.SetVector( "origin", a->GetPhysics()->GetOrigin() );
	args.Set( "tear_model", a->GetAnimator()->ModelHandle()->Name() );
	args.SetInt( "sinew_seed", gameLocal.random.RandomInt( 30000 ) );
	args.SetInt( "sinew_time", gameLocal.time );
	args.SetFloat( "sinew_size", 0.75f );
	idEntity *ent = gameLocal.SpawnEntityType( idSinews::Type, &args );
	if ( !ent || !ent->IsType( idSinews::Type ) ) {
		return;
	}
	idSinews *self = static_cast<idSinews *>( ent );
	idAnimatedEntity *body[2] = { a, b };
	self->owners[0] = a;
	self->owners[1] = b;
	for ( int i = 0; i < num && i < MAX_CARVE_TIES; i++ ) {
		sinew_t &s = self->sinews[self->numSinews++];
		for ( int e = 0; e < 2; e++ ) {
			idVec3 origin;
			idMat3 axis;
			idTearManager::Carver()->BindPose( body[e]->GetRenderEntity()->hModel, ties[i].joint[e], origin, axis );
			s.owner[e] = a == b ? 0 : e;
			s.joint[e] = ties[i].joint[e];
			s.local[e] = ( ties[i].pos[e] - origin ) * axis.Transpose();
		}
		s.holds = 1;
		s.rest = 0.0f;			// not measured yet
		s.reach = ( 6.0f + 28.0f * Square( gameLocal.random.RandomFloat() ) ) * stretch * g_tearStretch.GetFloat() * GoreLevel().stretch;
	}
	const renderEntity_t *re = a->GetRenderEntity();
	self->renderEntity.customSkin = re->customSkin;
	memcpy( self->renderEntity.shaderParms, re->shaderParms, sizeof( re->shaderParms ) );
	self->renderEntity.noShadow = re->noShadow;
	self->moveTime = gameLocal.time;
	bool moved;
	if ( !self->SetPiece( args.GetString( "tear_model" ) ) || !self->Ends( moved ) ) {
		self->PostEventMS( &EV_Remove, 0 );
		return;
	}
	self->Pose();
	self->BecomeActive( TH_THINK );
	if ( g_tearDebug.GetBool() ) {
		gameLocal.Printf( "tear: %d strands between '%s' and '%s'\n", self->numSinews, a->GetName(), b->GetName() );
	}
}

/*
====================
idSinews::Divide
====================
*/
int idSinews::Divide( idAnimatedEntity *ent, idAnimatedEntity *piece, const carveOp_t &nearOp, const carveOp_t &farOp ) {
	const carveCut_t &cut = farOp.cut;
	int both = 0;
	for ( idEntity *e = gameLocal.spawnedEntities.Next(); e != NULL; e = e->spawnNode.Next() ) {
		if ( !e->IsType( idSinews::Type ) || e->IsHidden() ) {
			continue;
		}
		idSinews *self = static_cast<idSinews *>( e );
		int from = -1;
		for ( int i = 0; i < MAX_OWNERS; i++ ) {
			from = self->owners[i].GetEntity() == ent ? i : from;
		}
		for ( int i = 0; i < self->numSinews && from >= 0; i++ ) {
			sinew_t &s = self->sinews[i];
			idVec3 bind[2];
			float height[2] = { 0.0f, 0.0f };
			for ( int k = 0; k < 2; k++ ) {
				if ( s.owner[k] != from ) {
					continue;
				}
				const int base = idTearManager::BaseJoint( ent, (jointHandle_t)s.joint[k] );
				idVec3 origin;
				idMat3 axis;
				idTearManager::Carver()->BindPose( ent->GetRenderEntity()->hModel, s.joint[k], origin, axis );
				bind[k] = origin + s.local[k] * axis;
				if ( cut.numLine == 0 ) {
					height[k] = farOp.KeepsJoint( base ) && ( !nearOp.KeepsJoint( base ) || cut.Height( bind[k] ) > 0.0f ) ? 100.0f : -100.0f;
				} else {
					height[k] = base < MAX_CARVE_JOINTS && cut.side[base] ? cut.side[base] * 100.0f : cut.Height( bind[k] );
				}
			}
			if ( s.owner[0] == from && s.owner[1] == from && Max( idMath::Fabs( height[0] ), idMath::Fabs( height[1] ) ) < 2.5f ) {
				// right on the cut: the walls of a slit touch in the bind pose, but they are on different sides
				const float middle = ( height[0] + height[1] ) * 0.5f;
				height[0] -= middle;
				height[1] -= middle;
			}
			for ( int k = 0; k < 2; k++ ) {
				if ( s.owner[k] != from ) {
					continue;
				}
				const bool goes = height[k] > 0.0f;
				idAnimatedEntity *to = goes ? piece : ent;
				const carveOp_t &op = goes ? farOp : nearOp;
				if ( !op.KeepsJoint( idTearManager::BaseJoint( ent, (jointHandle_t)s.joint[k] ) ) ) {
					idVec3 origin;
					idMat3 axis;
					s.joint[k] = op.fallback;
					idTearManager::Carver()->BindPose( ent->GetRenderEntity()->hModel, s.joint[k], origin, axis );
					s.local[k] = ( bind[k] - origin ) * axis.Transpose();
				}
				if ( goes ) {
					s.owner[k] = self->Owner( to );
				}
			}
			both += s.holds && s.owner[0] >= 0 && s.owner[1] >= 0 && s.owner[0] != s.owner[1];
		}
		if ( from >= 0 ) {
			self->ownerOps[from] = -1;
			self->stillFrames = 0;
			self->moveTime = gameLocal.time;
			self->BecomeActive( TH_THINK );
		}
	}
	return both;
}

/*
====================
idSinews::Ends

	Puts both ends of every strand where their bodies are. False when nothing is left.
====================
*/
bool idSinews::Ends( bool &moved ) {
	idAnimatedEntity *body[MAX_OWNERS];
	bool check[MAX_OWNERS];
	moved = false;
	for ( int i = 0; i < MAX_OWNERS; i++ ) {
		idEntity *ent = owners[i].GetEntity();
		body[i] = ent && !ent->IsHidden() && ent->IsType( idAnimatedEntity::Type ) ? static_cast<idAnimatedEntity *>( ent ) : NULL;
		check[i] = false;
		if ( body[i] ) {
			body[i]->GetAnimator()->CreateFrame( gameLocal.time, false );
			const int ops = ent->spawnArgs.GetInt( "carve_num" );
			check[i] = ops != ownerOps[i];
			ownerOps[i] = ops;
		}
	}
	bool any = false;
	for ( int i = 0; i < numSinews; i++ ) {
		sinew_t &s = sinews[i];
		idVec3 end[2];
		for ( int k = 0; k < 2; k++ ) {
			if ( s.owner[k] < 0 ) {
				continue;
			}
			idAnimatedEntity *ent = body[ s.owner[k] ];
			const renderEntity_t *re = ent ? ent->GetRenderEntity() : NULL;
			if ( !re || !re->joints || s.joint[k] < 0 || s.joint[k] >= re->numJoints ||
				( check[ s.owner[k] ] && ( !idTearManager::HasJoint( ent, (jointHandle_t)s.joint[k] ) || tearManager.IsCutOff( ent, (jointHandle_t)s.joint[k] ) ) ) ) {
				s.owner[k] = -1;
				if ( s.holds ) {
					s.holds = 0;
					s.snapTime = gameLocal.time;
				}
				continue;
			}
			end[k] = re->origin + ( re->joints[ s.joint[k] ].ToVec3() + s.local[k] * re->joints[ s.joint[k] ].ToMat3() ) * re->axis;
			any = true;
		}
		if ( s.holds && s.rest <= 0.0f ) {
			s.rest = s.length = Max( ( end[1] - end[0] ).Length(), 0.8f );
			s.reach += s.rest;
			for ( int j = 0; j < SINEW_JOINTS; j++ ) {
				const float t = (float)( j < HALF ? j : j - 1 ) / ( SINEW_JOINTS - 2 );
				s.points[j] = s.last[j] = end[0] + ( end[1] - end[0] ) * t;
			}
			moved = true;
		}
		for ( int k = 0; k < 2; k++ ) {
			if ( s.owner[k] < 0 ) {
				continue;
			}
			idVec3 &at = s.points[ k ? SINEW_JOINTS - 1 : 0 ];
			const float dist = ( at - end[k] ).LengthSqr();
			moved |= dist > Square( 0.05f );
			if ( dist > Square( 80.0f ) ) {
				// teleported
				const idVec3 jump = end[k] - at;
				for ( int j = 0; j < HALF; j++ ) {
					s.points[ k * HALF + j ] += jump;
					s.last[ k * HALF + j ] += jump;
				}
			}
			at = end[k];
		}
	}
	return any;
}

/*
====================
idSinews::Simulate
====================
*/
void idSinews::Simulate( void ) {
	const float dt = idMath::ClampFloat( 0.004f, 0.034f, gameLocal.Tic60Seconds() );
	const idVec3 fall = gameLocal.GetGravity() * ( dt * dt );
	float fastest = 0.0f;
	for ( int i = 0; i < numSinews; i++ ) {
		sinew_t &s = sinews[i];
		if ( s.holds ) {
			const float dist = ( s.points[SINEW_JOINTS - 1] - s.points[0] ).Length();
			s.length = Max( s.length, dist * 0.98f );
			if ( dist > s.reach ) {
				if ( g_tearDebug.GetBool() ) {
					gameLocal.Printf( "tear: a strand of %.1f snaps at %.1f, %d ms\n", s.rest, dist, gameLocal.time );
				}
				s.holds = 0;
				s.snapTime = gameLocal.time;
			}
		}
		idVec3 before[SINEW_JOINTS];
		for ( int j = 1; j < SINEW_JOINTS - 1; j++ ) {
			before[j] = s.points[j];
			s.points[j] += ( s.points[j] - s.last[j] ) * 0.93f + fall;
		}
		// what is left of it shrinks back like rubber
		const float t = s.holds ? 0.0f : idMath::ClampFloat( 0.0f, 1.0f, (float)( gameLocal.time - s.snapTime ) / SINEW_SHRINK );
		const float full = s.length / ( SINEW_JOINTS - 2 );
		const float part = full + ( Min( full, 0.35f + full * 0.3f ) - full ) * t;
		for ( int n = 0; n < SINEW_ITERATIONS; n++ ) {
			for ( int j = 0; j < SINEW_JOINTS - 1; j++ ) {
				if ( j == HALF - 1 ) {
					if ( s.holds ) {
						s.points[j] = s.points[j + 1] = ( s.points[j] + s.points[j + 1] ) * 0.5f;
					}
					continue;
				}
				idVec3 way = s.points[j + 1] - s.points[j];
				const float length = way.Normalize();
				if ( length <= part ) {
					continue;		// it hangs through
				}
				way *= length - part;
				if ( j == 0 ) {
					s.points[j + 1] -= way;
				} else if ( j == SINEW_JOINTS - 2 ) {
					s.points[j] += way;
				} else {
					s.points[j] += way * 0.5f;
					s.points[j + 1] -= way * 0.5f;
				}
			}
		}
		for ( int j = 1; j < SINEW_JOINTS - 1; j++ ) {
			s.last[j] = before[j];
			if ( s.owner[ j / HALF ] >= 0 ) {
				fastest = Max( fastest, ( s.points[j] - before[j] ).LengthSqr() );
			}
		}
	}
	stillFrames = fastest < Square( 0.03f ) || gameLocal.time - moveTime > SINEW_SWING_TIME ? stillFrames + 1 : 0;
}

/*
====================
idSinews::Pose
====================
*/
void idSinews::Pose( void ) {
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < numSinews; i++ ) {
		for ( int k = 0; k < 2; k++ ) {
			for ( int j = 0; j < HALF && sinews[i].owner[k] >= 0; j++ ) {
				bounds.AddPoint( sinews[i].points[ k * HALF + j ] );
			}
		}
	}
	const idVec3 center = bounds.IsCleared() ? GetPhysics()->GetOrigin() : bounds.GetCenter();
	for ( int i = 0; i < numSinews; i++ ) {
		const sinew_t &s = sinews[i];
		// the longer it is the thinner, most of all in the middle
		const float thin = 1.0f / ( 1.0f + Max( s.length - s.rest, 0.0f ) * 0.16f );
		idVec3 across( 0.0f, 0.0f, 0.0f );
		for ( int j = 0; j < SINEW_JOINTS; j++ ) {
			idJointMat &mat = joints[ i * SINEW_JOINTS + j ];
			const int k = j / HALF, place = k ? SINEW_JOINTS - 1 - j : j;
			idVec3 along;
			if ( s.holds ) {
				along = s.points[ Min( j + 1 + ( j == HALF - 1 ), SINEW_JOINTS - 1 ) ] - s.points[ Max( j - 1 - ( j == HALF ), 0 ) ];
			} else {
				along = s.points[ Min( j + 1, k * HALF + HALF - 1 ) ] - s.points[ Max( j - 1, k * HALF ) ];
			}
			if ( along.Normalize() < 1e-4f ) {
				along.Set( 0.0f, 0.0f, 1.0f );
			}
			// it must not twist from one joint to the next
			across -= along * ( across * along );
			if ( across.Normalize() < 0.1f ) {
				idVec3 unused;
				along.NormalVectors( across, unused );
			}
			const float t = (float)place / ( HALF - 1 );
			const float scale = s.owner[k] < 0 ? 0.0f : 1.0f + ( thin - 1.0f ) * t;
			mat.SetRotation( idMat3( along * ( s.owner[k] < 0 ? 0.0f : 1.0f ), across * scale, along.Cross( across ) * scale ) );
			mat.SetTranslation( s.owner[k] < 0 ? vec3_origin : s.points[j] - center );
		}
	}
	if ( bounds.IsCleared() ) {
		bounds.AddPoint( center );
	}
	renderEntity.bounds = bounds.Translate( -center ).Expand( 1.5f );
	GetPhysics()->SetOrigin( center );
	GetPhysics()->SetAxis( mat3_identity );
	UpdateVisuals();
}

/*
====================
idSinews::Think
====================
*/
void idSinews::Think( void ) {
	if ( !gameLocal.newTic60 ) {
		return;		// 60 times a second at any step rate: more would only make it stiffer and cost twice as much
	}
	if ( ( thinkFlags & TH_THINK ) && joints ) {
		bool moved;
		if ( !Ends( moved ) ) {
			Hide();
			PostEventMS( &EV_Remove, 0 );
			return;
		}
		if ( moved ) {
			moveTime = gameLocal.time;
			stillFrames = 0;
		}
		if ( stillFrames < SINEW_STILL_FRAMES ) {
			Simulate();
			Pose();
		}
	}
	Present();
}
