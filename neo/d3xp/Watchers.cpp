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
#include "idlib/geometry/JointTransform.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "ai/AI.h"
#include "Tear.h"
#include "Watchers.h"

// see Watchers.h

idCVar g_severedEyes( "g_severedEyes", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"the eyes of severed heads follow the player (0 = they stare). Costs next to nothing" );

extern idCVar		g_tearDebug;

idWatchers			watchers;

static const int	SEARCH_TIME		= 400;		// ms
static const int	WAKE_TIME		= 1800;		// ms until a head that just came off looks up
static const float	WATCH_DIST		= 420.0f;
static const float	MAX_YAW			= 34.0f;
static const float	MAX_PITCH		= 24.0f;
static const int	SEVERED_BODIES	= 4;		// a figure with no more ragdoll bodies than this is little more than a head

void idWatchers::Clear( void ) {
	list.Clear();
	nextSearch = 0;
}

// the body this head belonged to has lost it, or most of what was below it
static bool IsSevered( const idAnimatedEntity *ent ) {
	const idEntity *owner = ent;
	if ( ent->IsType( idAFAttachment::Type ) ) {
		owner = static_cast<const idAFAttachment *>( ent )->GetBody();
	}
	if ( !owner || owner->health > 0 || !owner->IsType( idAFEntity_Base::Type ) || owner->spawnArgs.GetInt( "carve_num" ) == 0 ) {
		return false;
	}
	return owner->IsType( idCarvedPiece::Type ) || ( owner->spawnArgs.FindKey( "carve_drop" ) &&
		static_cast<idAFEntity_Base *>( const_cast<idEntity *>( owner ) )->GetAFPhysics()->GetNumBodies() <= SEVERED_BODIES );
}

void idWatchers::Search( void ) {
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent && list.Num() < MAX_WATCHERS; ent = ent->spawnNode.Next() ) {
		if ( ( !ent->IsType( idCarvedPiece::Type ) && !ent->IsType( idAFAttachment::Type ) && !ent->IsType( idAI::Type ) ) || ent->IsHidden() ||
			!IsSevered( static_cast<idAnimatedEntity *>( ent ) ) ) {
			continue;
		}
		bool known = false;
		for ( int i = 0; i < list.Num() && !known; i++ ) {
			known = list[i].ent.GetEntity() == ent;
		}
		if ( !known ) {
			Add( static_cast<idAnimatedEntity *>( ent ) );
		}
	}
}

void idWatchers::Add( idAnimatedEntity *ent ) {
	static const struct { const char *head, *aim[2], *lid[2]; } eyes[] = {
		{ "Head", { "Leyeaim", "Reyeaim" }, { "Luplid", "Ruplid" } },
		{ "HEAD_Head", { "HEAD_Leyeaim", "HEAD_Reyeaim" }, { "HEAD_Luplid", "HEAD_Ruplid" } },
		{ "Head", { "LFT_EYE_FOCUS", "RT_EYE_FOCUS" }, { "Luplid", "Ruplid" } }
	};
	idModelCarver *carver = idTearManager::Carver();
	const idRenderModel *model = ent->GetAnimator()->ModelHandle();
	if ( !carver || !model || !carver->CanCarve( model ) ) {
		return;
	}
	for ( size_t n = 0; n < sizeof( eyes ) / sizeof( eyes[0] ); n++ ) {
		watcher_t w;
		w.head = ent->GetAnimator()->GetJointHandle( eyes[n].head );
		if ( w.head == INVALID_JOINT || !idTearManager::HasJoint( ent, w.head ) ) {
			continue;
		}
		idVec3 headOrigin, origin, aim[2];
		idMat3 headAxis, unused;
		carver->BindPose( model, w.head, headOrigin, headAxis );
		bool all = true;
		for ( int i = 0; i < 2; i++ ) {
			const jointHandle_t lid = ent->GetAnimator()->GetJointHandle( eyes[n].lid[i] );
			w.aim[i] = ent->GetAnimator()->GetJointHandle( eyes[n].aim[i] );
			all &= w.aim[i] != INVALID_JOINT;
			carver->BindPose( model, w.aim[i], aim[i], unused );
			if ( lid != INVALID_JOINT ) {
				carver->BindPose( model, lid, w.eye[i], unused );
			} else {
				w.eye[i] = aim[i] - idVec3( 10.0f, 0.0f, 0.0f );		// where these heads have them
			}
		}
		if ( !all ) {
			continue;
		}
		idVec3 front = ( aim[0] + aim[1] - w.eye[0] - w.eye[1] ) * 0.5f;
		front.z = 0.0f;
		w.reach = front.Normalize();
		if ( w.reach < 1.0f ) {
			continue;
		}
		const idMat3 toJoint = headAxis.Transpose();
		w.front = front * toJoint;
		w.up = idVec3( 0.0f, 0.0f, 1.0f ) * toJoint;
		for ( int i = 0; i < 2; i++ ) {
			w.eye[i] = ( w.eye[i] - headOrigin ) * toJoint;
		}
		w.ent = ent;
		w.wakeTime = gameLocal.time + WAKE_TIME;
		w.nextLook = 0;
		w.sees = false;
		w.goal.Zero();
		w.look.Zero();
		w.last[0].Zero();
		w.last[1].Zero();
		w.ops = -1;
		list.Append( w );
		return;
	}
}

void idWatchers::Think( void ) {
	const idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !g_severedEyes.GetBool() || gameLocal.isMultiplayer || !player ) {
		return;
	}
	if ( gameLocal.time >= nextSearch || nextSearch > gameLocal.time + SEARCH_TIME ) {
		nextSearch = gameLocal.time + SEARCH_TIME;
		Search();
	}
	const idVec3 target = player->GetEyePosition();
	const float dt = MS2SEC( idMath::ClampInt( 1, 34, gameLocal.time - gameLocal.previousTime ) );
	for ( int i = list.Num() - 1; i >= 0; i-- ) {
		watcher_t &w = list[i];
		idAnimatedEntity *ent = static_cast<idAnimatedEntity *>( w.ent.GetEntity() );
		if ( !ent || ent->IsHidden() || !idTearManager::StillHasJoint( ent, w.head, w.ops ) ) {
			list.RemoveIndex( i );
			continue;
		}
		const renderEntity_t *re = ent->GetRenderEntity();
		if ( gameLocal.time < w.wakeTime || !re->joints || ent->fl.isDormant || ( target - re->origin ).LengthSqr() > Square( WATCH_DIST ) ) {
			continue;
		}
		const idJointMat &joint = re->joints[w.head];
		const idMat3 axis = joint.ToMat3() * re->axis;
		const idVec3 middle = re->origin + ( joint.ToVec3() + ( w.eye[0] + w.eye[1] ) * 0.5f * joint.ToMat3() ) * re->axis;
		if ( gameLocal.time >= w.nextLook ) {
			if ( w.nextLook == 0 && g_tearDebug.GetBool() ) {
				gameLocal.Printf( "tear: the eyes of '%s' at ( %s ) wake up, facing ( %s )\n", ent->name.c_str(), middle.ToString( 0 ), ( w.front * axis ).ToString( 2 ) );
			}
			// eyes hold still for a moment, then jump to where the player is by now, not always quite
			w.nextLook = gameLocal.time + 90 + gameLocal.random.RandomInt( 260 );
			trace_t trace;
			gameLocal.clip.TracePoint( trace, middle, target, CONTENTS_SOLID, ent );
			w.sees = trace.fraction >= 1.0f;
			if ( w.sees ) {
				const idVec3 left = w.up.Cross( w.front );
				idVec3 dir = ( target - middle ) * axis.Transpose();
				dir.Normalize();
				const idVec3 local( dir * w.front, dir * left, dir * w.up );
				// a player behind the head: as far to that side as they go
				const float yaw = RAD2DEG( idMath::ATan( local.y, local.x ) );
				const float pitch = RAD2DEG( idMath::ASin( idMath::ClampFloat( -1.0f, 1.0f, local.z ) ) );
				w.goal.yaw = idMath::ClampFloat( -MAX_YAW, MAX_YAW, yaw + gameLocal.random.CRandomFloat() * 1.5f );
				w.goal.pitch = idMath::ClampFloat( -MAX_PITCH, MAX_PITCH, pitch + gameLocal.random.CRandomFloat() );
			}
		}
		const idAngles gap = w.goal - w.look;
		w.look += gap * idMath::ClampFloat( 0.0f, 1.0f, dt * 14.0f );
		const float yaw = DEG2RAD( w.look.yaw ), pitch = DEG2RAD( w.look.pitch );
		const idVec3 dir = ( w.front * idMath::Cos( yaw ) + w.up.Cross( w.front ) * idMath::Sin( yaw ) ) * idMath::Cos( pitch ) + w.up * idMath::Sin( pitch );
		for ( int e = 0; e < 2; e++ ) {
			// in the space of the model, so it also has to move when the head does
			const idVec3 at = joint.ToVec3() + ( w.eye[e] + dir * w.reach ) * joint.ToMat3();
			if ( ( at - w.last[e] ).LengthSqr() > Square( 0.03f ) ) {
				w.last[e] = at;
				ent->GetAnimator()->SetJointPos( w.aim[e], JOINTMOD_WORLD_OVERRIDE, at );
				ent->UpdateVisuals();
			}
		}
	}
}
