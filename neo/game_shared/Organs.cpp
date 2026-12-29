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
#include "framework/DeclEntityDef.h"
#include "framework/DeclSkin.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "Gore.h"
#include "BloodFluid.h"
#include "Tear.h"
#include "GoreSounds.h"
#include "Organs.h"

idCVar g_organs( "g_organs", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"organs slip out of monsters that are torn open: heart, lungs, stomach, liver, kidneys, spleen, brain (0 = never)" );
idCVar g_organsMax( "g_organsMax", "40", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"organs that can lie around in a level; the oldest one goes when there are more", 0, 200 );
extern idCVar		g_keepCorpses;
extern idCVar		g_tearDebug;

typedef struct organType_s {
	const char *		name;		// entityDef d3remaster_organ_<name>, model and shape are in there
	idOrgan::place_t	place;
	float				stiffness;	// 1 = wood, 0.05 = a wet cloth
	float				hold;		// how likely the vessel never rips
	bool				vital;		// only comes out of the dead
} organType_t;

// Their order is the order of the bits in organs_out, which is in savegames: add new ones at the end.
static const organType_t organTypes[] = {
	{ "heart",		idOrgan::CHEST,	0.55f,	0.6f,	true },
	{ "lung_left",	idOrgan::CHEST,	0.16f,	0.5f,	false },
	{ "lung_right",	idOrgan::CHEST,	0.16f,	0.5f,	false },
	{ "stomach",	idOrgan::BELLY,	0.13f,	0.7f,	false },
	{ "liver",		idOrgan::BELLY,	0.28f,	0.3f,	false },
	{ "kidney",		idOrgan::BELLY,	0.50f,	0.4f,	false },
	{ "kidney",		idOrgan::BELLY,	0.50f,	0.4f,	false },
	{ "spleen",		idOrgan::BELLY,	0.40f,	0.4f,	false },
	{ "brain",		idOrgan::HEAD,	0.30f,	0.2f,	true },
};
static const int	NUM_ORGANS = sizeof( organTypes ) / sizeof( organTypes[0] );
static const int	TYPE_HEART = 0;

static const char *	OUT_KEY = "organs_out";			// bits of organTypes
static const char *	SCALE_KEY = "organs_scale";

static const float	HUMAN_SIZE = 54.0f;				// cube root of the box of a zombie, whose organs have scale 1
static const float	HOLE_PER_ORGAN = 4.0f;			// units of radius a hole needs for each organ
static const int	MAX_AT_ONCE = 3;
static const int	SQUEEZE_TIME = 450;				// ms until an organ has come through the hole
static const float	SQUEEZED = 0.4f;				// its size before that
static const int	DEFLATE_TIME = 3500;			// ms a lung takes to lose its air
static const float	DEFLATED = 0.74f;
static const int	BEAT_TIME = 9000;				// ms a heart goes on
static const float	STRETCH = 1.25f;
static const float	STRETCH_RIP = 2.2f;				// the vessel rips when it is stretched to this
static const float	SLAP_SPEED = 120.0f;				// units per second into the floor or wall from which it is heard
static const int	ITERATIONS = 6;
static const int	STILL_FRAMES = 40;
static const float	LIE_AROUND = 60.0f;				// seconds, when bodies don't stay either

CLASS_DECLARATION( idAnimatedEntity, idOrgan )
END_CLASS

/*
====================
idOrgan::idOrgan
====================
*/
idOrgan::idOrgan( void ) {
	type = 0;
	numLump = numPoints = 0;
	for ( int i = 0; i < MAX_POINTS; i++ ) {
		points[i].Zero();
		velocities[i].Zero();
		joints[i] = INVALID_JOINT;
		rest[i].Zero();
		radius[i] = links[i] = 0.0f;
	}
	turned.Set( 0.0f, 0.0f, 0.0f, 1.0f );
	scale = 1.0f;
	body = NULL;
	joint = INVALID_JOINT;
	local.Zero();
	startTime = ripTime = nextBeat = 0;
	stillFrames = 0;
}

/*
====================
idOrgan::Save
====================
*/
void idOrgan::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( type );
	savefile->WriteInt( numPoints );
	for ( int i = 0; i < numPoints; i++ ) {
		savefile->WriteVec3( points[i] );
		savefile->WriteVec3( velocities[i] );
	}
	savefile->WriteFloat( turned.x );
	savefile->WriteFloat( turned.y );
	savefile->WriteFloat( turned.z );
	savefile->WriteFloat( turned.w );
	savefile->WriteFloat( scale );
	body.Save( savefile );
	savefile->WriteJoint( joint );
	savefile->WriteVec3( local );
	savefile->WriteInt( startTime );
	savefile->WriteInt( ripTime );
	savefile->WriteInt( nextBeat );
}

/*
====================
idOrgan::Restore
====================
*/
void idOrgan::Restore( idRestoreGame *savefile ) {
	int num;
	savefile->ReadInt( type );
	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		idVec3 point, velocity;
		savefile->ReadVec3( point );
		savefile->ReadVec3( velocity );
		if ( i < MAX_POINTS ) {
			points[i] = point;
			velocities[i] = velocity;
		}
	}
	savefile->ReadFloat( turned.x );
	savefile->ReadFloat( turned.y );
	savefile->ReadFloat( turned.z );
	savefile->ReadFloat( turned.w );
	savefile->ReadFloat( scale );
	body.Restore( savefile );
	savefile->ReadJoint( joint );
	savefile->ReadVec3( local );
	savefile->ReadInt( startTime );
	savefile->ReadInt( ripTime );
	savefile->ReadInt( nextBeat );
	// the pack can be another one by now
	if ( type < 0 || type >= NUM_ORGANS || !LoadShape() || numPoints != num ) {
		numPoints = numLump = 0;
		Hide();
		PostEventMS( &EV_Remove, 0 );
		return;
	}
	stillFrames = 0;
	BecomeActive( TH_THINK );
}

/*
====================
OrganDef
====================
*/
static const idDict *OrganDef( int type ) {
	const idDict *def = gameLocal.FindEntityDefDict( va( "d3remaster_organ_%s", organTypes[type].name ), false );
	return def && def->GetString( "model" )[0] ? def : NULL;
}

/*
====================
OrganModel
====================
*/
static const idDeclModelDef *OrganModel( const idDict *def ) {
	const idDeclModelDef *modelDef = static_cast<const idDeclModelDef *>( declManager->FindType( DECL_MODELDEF, def->GetString( "model" ), false ) );
	if ( !modelDef || !modelDef->ModelHandle() ) {
		return NULL;
	}
	modelDef->Touch();			// a level change empties the models it doesn't use
	return modelDef;
}

/*
====================
idOrgan::Test
====================
*/
void idOrgan::Test( const idVec3 &eye, const idMat3 &view, const char *name ) {
	int thrown = 0;
	for ( int i = 0; i < NUM_ORGANS; i++ ) {
		if ( name[0] ? idStr::Icmp( organTypes[i].name, name ) != 0 : i > 0 && idStr::Cmp( organTypes[i].name, organTypes[i - 1].name ) == 0 ) {
			continue;
		}
		const float side = name[0] ? 0.0f : ( thrown - 3.5f ) * 10.0f;		// next to each other, left to right
		if ( Throw( i, NULL, INVALID_JOINT, eye + view[0] * 50.0f - view[1] * side, view[0] * 20.0f, 1.0f ) ) {
			thrown++;
		}
		if ( name[0] ) {
			break;
		}
	}
	if ( !thrown ) {
		gameLocal.Printf( "nothing thrown: '%s' is no organ, or zz_d3remaster_organs.pk4 is missing\n", name );
	}
	MakeRoom();
}

/*
====================
idOrgan::Precache
====================
*/
void idOrgan::Precache( void ) {
	if ( !g_organs.GetBool() || gameLocal.isMultiplayer ) {
		return;
	}
	for ( int i = 0; i < NUM_ORGANS; i++ ) {
		const idDict *def = OrganDef( i );
		if ( def ) {
			OrganModel( def );
			declManager->FindType( DECL_SKIN, def->GetString( "skin_green" ), false );
		}
	}
}

/*
====================
idOrgan::LoadShape

	The rest pose comes from the model, "points" of the def is <lump> <vessel> <radius> ...
====================
*/
bool idOrgan::LoadShape( void ) {
	const idDict *def = OrganDef( type );
	const idDeclModelDef *modelDef = def ? OrganModel( def ) : NULL;
	if ( !modelDef ) {
		return false;
	}
	idLexer src( LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	const char *text = def->GetString( "points" );
	src.LoadMemory( text, idStr::Length( text ), "points" );
	numLump = src.ParseInt();
	numPoints = numLump + src.ParseInt();
	const idRenderModel *model = modelDef->ModelHandle();
	if ( numLump < 3 || numPoints < numLump + 2 || numPoints > MAX_POINTS || model->NumJoints() != numPoints + 1 ) {
		gameLocal.Warning( "'%s' doesn't fit its model", def->GetString( "model" ) );
		numLump = numPoints = 0;
		return false;
	}
	const idJointQuat *pose = model->GetDefaultPose();
	for ( int i = 0; i < numPoints; i++ ) {
		joints[i] = (jointHandle_t)( i + 1 );		// 0 = the origin, all others are its children
		rest[i] = pose[i + 1].t;
		radius[i] = src.ParseFloat();
	}
	for ( int i = numLump; i < numPoints - 1; i++ ) {
		links[i] = ( rest[i + 1] - rest[i] ).Length();
	}
	return true;
}

/*
====================
idOrgan::TornOpen
====================
*/
void idOrgan::TornOpen( idAnimatedEntity *body, jointHandle_t joint, place_t place, const idVec3 &point, const idVec3 &dir, float holeRadius ) {
	if ( !g_organs.GetBool() || gameLocal.isMultiplayer || !body || body->IsHidden() || !body->spawnArgs.GetBool( "organs", "1" ) ||
		idGoreManager::BloodOf( body ) == BLOOD_NONE ) {
		return;
	}
	// a separate head only has a brain, and lives as long as its body
	const idEntity *owner = body;
	if ( body->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( body )->GetBody() ) {
		owner = static_cast<idAFAttachment *>( body )->GetBody();
	}
	const bool living = owner->IsType( idActor::Type ) && owner->health > 0;
	int out = body->spawnArgs.GetInt( OUT_KEY );
	int inside[NUM_ORGANS];
	int num = 0;
	for ( int i = 0; i < NUM_ORGANS; i++ ) {
		if ( organTypes[i].place == place && !( out & BIT( i ) ) && !( living && organTypes[i].vital ) ) {
			inside[num++] = i;
		}
	}
	if ( num == 0 ) {
		return;
	}

	float size = body->spawnArgs.GetFloat( SCALE_KEY );
	if ( size <= 0.0f ) {
		idVec3 box = owner->spawnArgs.GetVector( "size" );
		if ( box.x <= 0.0f ) {
			box = owner->spawnArgs.GetVector( "maxs" ) - owner->spawnArgs.GetVector( "mins" );
		}
		size = idMath::ClampFloat( 0.45f, 1.8f, box.x > 0.0f ? idMath::Pow( box.x * box.y * box.z, 1.0f / 3.0f ) / HUMAN_SIZE : 1.0f );
		if ( idGoreManager::BloodOf( body ) == BLOOD_GREEN ) {
			size *= 0.6f;		// a spider's box is mostly legs
		}
		body->spawnArgs.SetFloat( SCALE_KEY, size );
	}

	idVec3 shot = dir;
	if ( shot.Normalize() < 0.001f ) {
		shot = -body->GetPhysics()->GetAxis()[0];
	}
	const int count = Min( num, idMath::ClampInt( 1, MAX_AT_ONCE, idMath::Ftoi( holeRadius / ( HOLE_PER_ORGAN * size ) ) ) );
	for ( int i = 0; i < count; i++ ) {
		const int pick = i + gameLocal.random.RandomInt( num - i );
		const int organ = inside[pick];
		inside[pick] = inside[i];
		idVec3 way( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), 0.5f * gameLocal.random.CRandomFloat() );
		way = way * 0.6f - shot;		// towards the shooter, where the hole is
		way.Normalize();
		trace_t trace;
		gameLocal.clip.TracePoint( trace, point, point + way * 20.0f, CONTENTS_SOLID, body );
		if ( trace.fraction < 1.0f ) {
			way = trace.c.normal;
		}
		if ( !Throw( organ, body, joint, point, way * ( 60.0f + 50.0f * gameLocal.random.RandomFloat() ), size ) ) {
			return;						// no gore pack, or an older one
		}
		out |= BIT( organ );
		body->spawnArgs.SetInt( OUT_KEY, out );
		if ( g_tearDebug.GetBool() ) {
			gameLocal.Printf( "organ: %s out of '%s' at %s, scale %.2f\n", organTypes[organ].name, body->name.c_str(), body->GetAnimator()->GetJointName( joint ), size );
		}
	}
	MakeRoom();
}

/*
====================
idOrgan::Divide
====================
*/
void idOrgan::Divide( idAnimatedEntity *body, idAnimatedEntity *part, place_t place ) {
	int bodyOut = body->spawnArgs.GetInt( OUT_KEY );
	int partOut = bodyOut;
	for ( int i = 0; i < NUM_ORGANS; i++ ) {
		// an arm has none, a head its brain, and the upper half of a body all but the belly, which is at the pelvis
		const bool goes = organTypes[i].place == HEAD ? place != NOWHERE : organTypes[i].place == CHEST && ( place == CHEST || place == BELLY );
		if ( goes ) {
			bodyOut |= BIT( i );
		} else {
			partOut |= BIT( i );
		}
	}
	body->spawnArgs.SetInt( OUT_KEY, bodyOut );
	part->spawnArgs.SetInt( OUT_KEY, partOut );
}

/*
====================
idOrgan::MakeRoom
====================
*/
void idOrgan::MakeRoom( void ) {
	for ( ;; ) {
		int count = 0;
		idOrgan *oldest = NULL;
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			if ( ent->IsType( idOrgan::Type ) && !ent->IsHidden() ) {
				idOrgan *organ = static_cast<idOrgan *>( ent );
				count++;
				if ( !oldest || organ->startTime < oldest->startTime ) {
					oldest = organ;
				}
			}
		}
		if ( count <= g_organsMax.GetInteger() ) {
			break;
		}
		oldest->Hide();
		oldest->PostEventMS( &EV_Remove, 0 );
	}
}

/*
====================
idOrgan::Throw
====================
*/
idOrgan *idOrgan::Throw( int type, idAnimatedEntity *body, jointHandle_t joint, const idVec3 &wound, const idVec3 &velocity, float scale ) {
	const idDict *def = OrganDef( type );
	if ( !def || !OrganModel( def ) ) {
		return NULL;
	}
	idDict args;
	args.Set( "model", def->GetString( "model" ) );
	args.SetBool( "noclipmodel", true );	// otherwise every spawn searches the disk for a collision model it does not have
	const bloodKind_t kind = idGoreManager::BloodOf( body );
	if ( kind == BLOOD_GREEN ) {
		args.Set( "skin", def->GetString( "skin_green" ) );
	}
	idGoreManager::SetBlood( args, kind );
	args.SetBool( "carve", false );
	args.SetVector( "origin", wound );
	idEntity *ent = gameLocal.SpawnEntityType( idOrgan::Type, &args );
	if ( !ent || !ent->IsType( idOrgan::Type ) ) {
		return NULL;
	}
	idOrgan *organ = static_cast<idOrgan *>( ent );
	organ->type = type;
	organ->scale = scale;
	if ( !organ->LoadShape() ) {
		organ->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}
	organ->startTime = gameLocal.time;
	organ->nextBeat = gameLocal.time + 300;
	idVec3 origin;
	idMat3 axis;
	if ( body && body->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		organ->body = body;
		organ->joint = joint;
		organ->local = ( wound - origin ) * axis.Transpose();
		if ( gameLocal.random.RandomFloat() >= organTypes[type].hold ) {
			organ->ripTime = gameLocal.time + 900 + gameLocal.random.RandomInt( 6000 );
		}
	}

	// it starts small and rolled up in the hole, its vessel behind it
	organ->turned = idAngles( gameLocal.random.CRandomFloat() * 180.0f, gameLocal.random.CRandomFloat() * 180.0f, gameLocal.random.CRandomFloat() * 180.0f ).ToQuat();
	const idMat3 turn = organ->turned.ToMat3();
	idVec3 middle = vec3_origin;
	for ( int i = 0; i < organ->numLump; i++ ) {
		middle += organ->rest[i];
	}
	middle /= organ->numLump;
	idVec3 out = velocity;
	out.Normalize();
	for ( int i = 0; i < organ->numPoints; i++ ) {
		if ( i < organ->numLump ) {
			organ->points[i] = wound + out * 1.5f * scale + ( organ->rest[i] - middle ) * turn * ( scale * SQUEEZED );
			organ->velocities[i] = velocity;
		} else {
			const float t = ( float )( organ->numPoints - 1 - i ) / ( organ->numPoints - organ->numLump );
			organ->points[i] = wound + out * t * scale;
			organ->velocities[i] = velocity * t;
		}
	}
	organ->Pose();
	organ->BecomeActive( TH_THINK );
	goreManager.AddTrail( organ, 5.0f );
	goreSounds.Play( GORE_GUTS, wound );
	if ( !g_keepCorpses.GetBool() ) {
		organ->PostEventSec( &EV_Remove, LIE_AROUND );
	}
	return organ;
}

/*
====================
idOrgan::Wound

	Where the wound is now; false when nothing holds the vessel any more.
====================
*/
bool idOrgan::Wound( idVec3 &wound ) {
	idEntity *ent = body.GetEntity();
	if ( !ent || ent->IsHidden() || !ent->IsType( idAnimatedEntity::Type ) || ( ripTime && gameLocal.time > ripTime ) ||
		tearManager.IsCutOff( static_cast<idAnimatedEntity *>( ent ), joint ) ) {
		return false;
	}
	idVec3 origin;
	idMat3 axis;
	if ( !static_cast<idAnimatedEntity *>( ent )->GetJointWorldTransform( joint, gameLocal.time, origin, axis ) ) {
		return false;
	}
	wound = origin + local * axis;
	float length = 0.0f;
	for ( int i = numLump; i < numPoints - 1; i++ ) {
		length += links[i] * scale;
	}
	// pulled too far, or teleported
	return ( wound - points[numLump] ).LengthSqr() < Square( length * STRETCH_RIP + 4.0f );
}

/*
====================
idOrgan::Collide

	with one slide along what it hits, and less of it than a dry thing: it sticks
====================
*/
void idOrgan::Collide( int point, const idVec3 &from ) {
	idVec3 &to = points[point];
	idBounds box( vec3_origin );
	box.ExpandSelf( Max( radius[point] * scale * Size() * 0.9f, 0.4f ) );
	trace_t trace;
	gameLocal.clip.TraceBounds( trace, from, to, box, CONTENTS_SOLID, this );
	if ( trace.fraction >= 1.0f ) {
		return;
	}
	if ( point < numLump && velocities[point] * trace.c.normal < -SLAP_SPEED ) {
		goreSounds.Play( GORE_SPLAT, trace.endpos );
	}
	idVec3 slide = to - trace.endpos;
	slide -= trace.c.normal * ( slide * trace.c.normal );
	const idVec3 start = trace.endpos;
	to = start;
	slide *= 0.7f;
	if ( slide.LengthSqr() > Square( 0.02f ) ) {
		gameLocal.clip.TraceBounds( trace, start, start + slide, box, CONTENTS_SOLID, this );
		to = trace.endpos;
	}
}

/*
====================
idOrgan::Size

	1 = as big as it was in the body
====================
*/
float idOrgan::Size( void ) const {
	const int age = gameLocal.time - startTime;
	float size = SQUEEZED + ( 1.0f - SQUEEZED ) * idMath::ClampFloat( 0.0f, 1.0f, ( float )age / SQUEEZE_TIME );
	if ( idStr::Icmpn( organTypes[type].name, "lung", 4 ) == 0 ) {
		size *= 1.0f + ( DEFLATED - 1.0f ) * idMath::ClampFloat( 0.0f, 1.0f, ( float )( age - SQUEEZE_TIME ) / DEFLATE_TIME );
	}
	return size;
}

/*
====================
Rotate
====================
*/
static void Rotate( idMat3 &axis, const idVec3 &around, float angle ) {
	const float c = idMath::Cos( angle );
	const float s = idMath::Sin( angle );
	for ( int k = 0; k < 3; k++ ) {
		axis[k] = axis[k] * c + around.Cross( axis[k] ) * s + around * ( ( around * axis[k] ) * ( 1.0f - c ) );
	}
}

/*
====================
idOrgan::KeepShape

	Finds the turn that fits the rest shape best onto where the points are now, and pulls them there. The turn of the
	last step is where the search starts, so one or two rounds are enough
	( M. Mueller et al., "A Robust Method to Extract the Rotational Part of Deformations", MIG 2016 ).
	The first point of the vessel belongs to the lump: that is how the two hold together.
====================
*/
void idOrgan::KeepShape( float size, float stiffness ) {
	const int num = numLump + 1;
	idVec3 center = vec3_origin, restCenter = vec3_origin;
	for ( int i = 0; i < num; i++ ) {
		center += points[i];
		restCenter += rest[i];
	}
	center /= num;
	restCenter /= num;
	// column k = where the model's axis k went
	idVec3 moved[3];
	moved[0].Zero();
	moved[1].Zero();
	moved[2].Zero();
	for ( int i = 0; i < num; i++ ) {
		const idVec3 p = points[i] - center;
		const idVec3 q = rest[i] - restCenter;
		for ( int k = 0; k < 3; k++ ) {
			moved[k] += p * q[k];
		}
	}
	idMat3 turn = turned.ToMat3();
	for ( int n = 0; n < 2; n++ ) {
		idVec3 way = turn[0].Cross( moved[0] ) + turn[1].Cross( moved[1] ) + turn[2].Cross( moved[2] );
		way /= idMath::Fabs( turn[0] * moved[0] + turn[1] * moved[1] + turn[2] * moved[2] ) + 1e-6f;
		const float angle = way.Normalize();
		if ( angle < 1e-5f ) {
			break;
		}
		Rotate( turn, way, angle );
	}
	turn.OrthoNormalizeSelf();
	turned = turn.ToQuat();
	for ( int i = 0; i < num; i++ ) {
		points[i] += ( center + ( rest[i] - restCenter ) * turn * size - points[i] ) * stiffness;
	}
}

/*
====================
idOrgan::Simulate
====================
*/
void idOrgan::Simulate( bool held, const idVec3 &wound ) {
	const float dt = MS2SEC( idMath::ClampInt( 4, 34, gameLocal.time - gameLocal.previousTime ) );
	const float size = scale * Size();
	idVec3 old[MAX_POINTS];
	for ( int i = 0; i < numPoints; i++ ) {
		old[i] = points[i];
		velocities[i] += gameLocal.GetGravity() * dt;
		velocities[i] *= 1.0f - 1.2f * dt;
		points[i] += velocities[i] * dt;
	}
	const int last = numPoints - 1;
	for ( int n = 0; n < ITERATIONS; n++ ) {
		KeepShape( size, organTypes[type].stiffness );
		if ( held ) {
			points[last] = wound;
		}
		// from the wound to the lump, which is much heavier than the vessel
		for ( int i = last - 1; i >= numLump; i-- ) {
			const float a = i == numLump ? 0.25f : 1.0f;
			const float b = held && i + 1 == last ? 0.0f : 1.0f;
			idVec3 d = points[i + 1] - points[i];
			const float len = d.Normalize();
			if ( len < 0.001f ) {
				continue;
			}
			d *= ( len - links[i] * size ) / ( a + b );
			points[i] += d * a;
			points[i + 1] -= d * b;
		}
	}
	// a heavy organ would pull the vessel out like rubber: the rest of the stretch lifts the whole lump
	for ( int i = last - 1; held && i >= numLump; i-- ) {
		idVec3 d = points[i + 1] - points[i];
		const float over = d.Normalize() - links[i] * size * STRETCH;
		if ( over > 0.0f ) {
			for ( int j = i == numLump ? 0 : i; j <= i; j++ ) {
				points[j] += d * over;
			}
		}
	}
	float fastest = 0.0f;
	for ( int i = 0; i < numPoints; i++ ) {
		if ( !held || i != last ) {
			Collide( i, old[i] );
		}
		const idVec3 move = points[i] - old[i];
		fastest = Max( fastest, move.LengthSqr() );
		velocities[i] = move / dt;
		velocities[i].Truncate( 600.0f );
	}
	const bool changes = gameLocal.time < startTime + SQUEEZE_TIME + DEFLATE_TIME || ( type == TYPE_HEART && gameLocal.time < startTime + BEAT_TIME );
	stillFrames = !changes && fastest < Square( 0.12f ) ? stillFrames + 1 : 0;
}

/*
====================
idOrgan::Beat

	slower and weaker each time
====================
*/
void idOrgan::Beat( void ) {
	const int age = gameLocal.time - startTime;
	if ( type != TYPE_HEART || age > BEAT_TIME || gameLocal.time < nextBeat ) {
		return;
	}
	const float left = 1.0f - ( float )age / BEAT_TIME;
	nextBeat = gameLocal.time + 480 + idMath::Ftoi( 700.0f * ( 1.0f - left ) );
	idVec3 out = points[numPoints - 1] - points[numPoints - 2];
	if ( !body.GetSpawnId() && out.Normalize() > 0.001f ) {		// in the wound its blood goes into the body
		bloodFluid.Burst( this, points[numPoints - 1], out, 0.15f, 80.0f + 140.0f * left, 1.5f * left );
	}
}

/*
====================
idOrgan::Pose

	The joints of the lump turn with it, those of the vessel point along it.
====================
*/
void idOrgan::Pose( void ) {
	idBounds bounds;
	bounds.Clear();
	const idVec3 origin = points[0];
	SetOrigin( origin );
	const float size = scale * Size();
	const idMat3 turn = turned.ToMat3();
	idMat3 axis = turn;
	for ( int i = 0; i < numPoints; i++ ) {
		float beat = 1.0f;
		if ( i > numLump ) {
			// the shortest turn from how this link lies in the model
			idVec3 from = ( rest[i] - rest[i - 1] ) * axis, to = points[i] - points[i - 1];
			if ( from.Normalize() > 0.001f && to.Normalize() > 0.001f ) {
				idVec3 around = from.Cross( to );
				const float s = around.Normalize();
				if ( s > 0.0001f ) {
					Rotate( axis, around, idMath::ATan( s, from * to ) );
				}
			}
		} else if ( type == TYPE_HEART && i < numLump && gameLocal.time < startTime + BEAT_TIME ) {
			const float phase = ( nextBeat - gameLocal.time ) * ( 1.0f / 300.0f );		// 1 -> 0 before each beat
			if ( phase > 0.0f && phase < 1.0f ) {
				beat = 1.0f - 0.13f * idMath::Sin( phase * idMath::PI ) * ( 1.0f - ( float )( gameLocal.time - startTime ) / BEAT_TIME );
			}
		}
		animator.SetJointPos( joints[i], JOINTMOD_WORLD_OVERRIDE, points[i] - origin );
		animator.SetJointAxis( joints[i], JOINTMOD_WORLD_OVERRIDE, axis * ( size * beat ) );
		bounds.AddPoint( points[i] - origin );
	}
	renderEntity.bounds = bounds.Expand( 3.0f * scale );
	BecomeInactive( TH_ANIMATE );		// set by the joints; there is no animation to run
	UpdateVisuals();
}

/*
====================
idOrgan::Think
====================
*/
void idOrgan::Think( void ) {
	if ( ( thinkFlags & TH_THINK ) && numPoints > 0 ) {
		idVec3 wound = points[numPoints - 1];
		bool held = false;
		if ( body.GetSpawnId() ) {
			idEntity *ent = body.GetEntity();
			if ( ent && ent->fl.isDormant ) {
				Present();
				return;
			}
			held = Wound( wound );
			if ( !held ) {
				body = NULL;
				stillFrames = 0;
			}
		}
		if ( held && ( wound - points[numPoints - 1] ).LengthSqr() > Square( 0.1f ) ) {
			stillFrames = 0;
		}
		if ( stillFrames < STILL_FRAMES ) {
			Beat();
			Simulate( held, wound );
			Pose();
		} else if ( !held && !body.GetSpawnId() ) {
			BecomeInactive( TH_THINK );
		}
	}
	Present();
}
