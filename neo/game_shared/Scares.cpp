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
#include "renderer/RenderWorld.h"
#include "sound/sound.h"
#include "ai/AI.h"
#include "ai/AAS.h"
#include "Player.h"
#include "Weapon.h"
#include "Projectile.h"
#include "AFEntity.h"

#include "Game_local.h"
#include "Horror.h"
#include "BloodTracks.h"
#include "DeathThroes.h"

// See Scares.h for how a scare fits into the director, and the list at the end of the file for all of them.
// Cost: nothing between scares except a look at the dead bodies twice a second. A figure costs one more monster while it
// is there, the silence one walk over the entities every 0.1 s.

static idCVar g_scareBody( "g_scareBody", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"scare: a dead body that the player has seen is gone when they come back, with a smear to where it went" );
static idCVar g_scareSteps( "g_scareSteps", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"scare: footsteps half a second behind the player's own" );
static idCVar g_stepsVoice( "g_stepsVoice", "0.25", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"footsteps: chance of a voice behind the player who turns around", 0.0f, 1.0f );
static idCVar g_stepsEnemy( "g_stepsEnemy", "0.13", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"footsteps: chance of an enemy behind the player who turns around", 0.0f, 1.0f );
static idCVar g_stepsFace( "g_stepsFace", "0.07", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"footsteps: chance of nothing at first and a monster in the player's face when they turn back. "
	"What the three chances leave is nothing at all", 0.0f, 1.0f );
static idCVar g_scareMirror( "g_scareMirror", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"scare: somebody stands behind the player, in the reflection only" );
static idCVar g_scareFlashlight( "g_scareFlashlight", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"scare: the flashlight dies for two seconds, never in a fight" );
static idCVar g_scareSilence( "g_scareSilence", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"scare: the player's steps, the music, the guns and the monsters go silent one after the other. One monster can "
	"still be heard, killing it brings the sound back. Voices and videos stay" );
static idCVar g_silenceMinutes( "g_silenceMinutes", "5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"minutes after which the silence ends by itself", 1.0f, 15.0f );

/*
===============================================================================

	What several scares need

===============================================================================
*/

/*
====================
Flat

	Direction in the plane of the floor
====================
*/
static idVec3 Flat( const idVec3 &dir ) {
	idVec3 flat( dir.x, dir.y, 0.0f );
	flat.Normalize();
	return flat;
}

/*
====================
Facing

	1 = the player looks right at the point, seen from above, -1 = it is behind them
====================
*/
static float Facing( const idPlayer *player, const idVec3 &point ) {
	return Flat( point - player->GetEyePosition() ) * Flat( player->viewAngles.ToForward() );
}

static const float	ON_SCREEN	= 0.5f;		// Facing() above this may be on the screen, also on a wide one

/*
====================
CanSeePoint
====================
*/
static bool CanSeePoint( idPlayer *player, const idVec3 &point ) {
	const idVec3 eye = player->GetEyePosition();
	idVec3 dir = point - eye;
	dir.Normalize();
	if ( dir * player->viewAngles.ToForward() < ON_SCREEN ) {
		return false;
	}
	trace_t tr;
	gameLocal.clip.TracePoint( tr, eye, point, CONTENTS_SOLID | CONTENTS_OPAQUE, player );
	return tr.fraction == 1.0f;
}

/*
====================
ScareSound

	The first of two sounds that this installation has, the bought recordings come in a pack of their own.
====================
*/
static const idSoundShader *ScareSound( const char *name, const char *fallback ) {
	const char * const names[2] = { name, fallback };
	for ( int i = 0; i < 2; i++ ) {
		const idSoundShader *shader = names[i] ? declManager->FindSound( names[i], false ) : NULL;
		if ( shader && shader->GetState() != DS_DEFAULTED ) {
			return shader;
		}
	}
	return NULL;
}

/*
====================
PlayAt

	Returns the length in msec, 0 if there is no such sound. volume and distance 0 = as the sound itself says.
====================
*/
static int PlayAt( const idSoundShader *shader, const idVec3 &origin, float volume = 0.0f, float maxDistance = 0.0f ) {
	idSoundEmitter *emitter = shader && gameSoundWorld ? gameSoundWorld->AllocSoundEmitter() : NULL;
	if ( !emitter ) {
		return 0;
	}
	soundShaderParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	parms.volume = volume;
	parms.maxDistance = maxDistance;
	emitter->UpdateEmitter( origin, 0, &parms );
	const int length = emitter->StartSound( shader, SND_CHANNEL_ANY, gameLocal.random.RandomFloat() );
	emitter->Free( false );		// after the sound
	return length;
}

/*
===============================================================================

	idFigure

===============================================================================
*/

idStrList idFigure::kinds;

static const int NOWHERE = -2;		// as allowSurfaceInViewID: neither a view nor a mirror has it

/*
====================
idFigure::idFigure
====================
*/
idFigure::idFigure( void ) {
	how = GHOST;
	shown = false;
	lightHandle = -1;
}

/*
====================
idFigure::LevelStart
====================
*/
void idFigure::LevelStart( idPlayer *player ) {
	kinds.Clear();
	idEntity *next;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = next ) {
		next = ent->spawnNode.Next();
		if ( !ent->IsType( idAI::Type ) ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		if ( IsFigure( ai ) ) {
			// from a game saved in the middle of a scare
			if ( ai->spawnArgs.GetInt( "horror_figure" ) == MONSTER ) {
				Wake( ai, player );
			} else {
				ai->PostEventMS( &EV_Remove, 0 );
			}
			continue;
		}
		// somebody with a human shape and no gun. Zombies with a tool or a chainsaw are fine
		const char *name = ai->spawnArgs.GetString( "classname" );
		if ( idStr::Icmpn( name, "monster_zombie_", 15 ) && idStr::Icmp( name, "monster_demon_imp" ) ) {
			continue;
		}
		if ( idStr::FindText( name, "cgun", false ) >= 0 || idStr::FindText( name, "commando", false ) >= 0
			|| idStr::FindText( name, "zsec", false ) >= 0 || idStr::FindText( name, "sawyer", false ) >= 0
			|| idStr::FindText( name, "bernie", false ) >= 0 ) {
			continue;
		}
		// a map's own monster can have its own def, the plain one is what a figure is made from
		if ( gameLocal.FindEntityDef( name, false ) ) {
			kinds.AddUnique( name );
		}
	}
}

/*
====================
idFigure::Room
====================
*/
bool idFigure::Room( idVec3 &spot, const idEntity *ignore ) {
	const idBounds size( idVec3( -20.0f, -20.0f, 0.0f ), idVec3( 20.0f, 20.0f, 76.0f ) );
	trace_t tr;
	gameLocal.clip.TraceBounds( tr, spot + idVec3( 0.0f, 0.0f, 18.0f ), spot - idVec3( 0.0f, 0.0f, 40.0f ), size, MASK_MONSTERSOLID, ignore );
	if ( tr.fraction <= 0.0f || tr.fraction == 1.0f || tr.c.normal.z < 0.8f ) {
		return false;
	}
	spot = tr.endpos;
	return true;
}

/*
====================
idFigure::Appear
====================
*/
bool idFigure::Appear( const idVec3 &spot, float yaw, how_t howTo ) {
	Vanish();
	if ( !Available() ) {
		return false;
	}
	idPlayer *player = gameLocal.GetLocalPlayer();
	const char *kind = kinds[ gameLocal.random.RandomInt( kinds.Num() ) ];
	idDict args;
	args.Set( "classname", kind );
	args.SetVector( "origin", spot );
	args.SetFloat( "angle", yaw );
	args.SetInt( "team", player->team );
	args.SetInt( "horror_figure", howTo );
	if ( howTo != MONSTER ) {
		const idDict *def = gameLocal.FindEntityDefDict( kind, false );
		for ( const idKeyValue *kv = def ? def->MatchPrefix( "snd_" ) : NULL; kv; kv = def->MatchPrefix( "snd_", kv ) ) {
			args.Set( kv->GetKey(), "" );
		}
	}
	idEntity *ent = NULL;
	if ( !gameLocal.SpawnEntityDef( args, &ent ) || !ent ) {
		return false;
	}
	if ( !ent->IsType( idAI::Type ) ) {
		delete ent;
		return false;
	}
	body = static_cast<idAI *>( ent );
	how = howTo;
	shown = false;
	RunFrame();
	return true;
}

/*
====================
idFigure::Show
====================
*/
void idFigure::Show( bool on ) {
	if ( shown != on ) {
		shown = on;
		RunFrame();
	}
}

/*
====================
idFigure::Move
====================
*/
void idFigure::Move( const idVec3 &spot, float yaw ) {
	idAI *ai = Get();
	if ( !ai ) {
		return;
	}
	ai->GetPhysics()->SetOrigin( spot + idVec3( 0.0f, 0.0f, CM_CLIP_EPSILON ) );
	ai->GetPhysics()->SetLinearVelocity( vec3_origin );
	ai->current_yaw = ai->ideal_yaw = idMath::AngleNormalize180( yaw );
	ai->viewAxis = idAngles( 0.0f, ai->current_yaw, 0.0f ).ToMat3();
	ai->UpdateVisuals();
}

/*
====================
idFigure::RunFrame

	Every tic: its head and what it carries come later than the body, and its script may start a sound.
====================
*/
void idFigure::RunFrame( void ) {
	idAI *ai = Get();
	if ( !ai ) {
		return;
	}
	const int viewer = gameLocal.GetLocalPlayer()->entityNumber + 1;
	const int allow = !shown ? NOWHERE : how == MIRRORED ? ONLY_IN_MIRRORS : 0;
	for ( idEntity *part = ai; part != NULL; part = part == ai ? ai->GetNextTeamEntity() : part->GetNextTeamEntity() ) {
		renderEntity_t *render = part->GetRenderEntity();
		if ( render->allowSurfaceInViewID != allow || render->suppressShadowInViewID != ( allow ? viewer : 0 ) ) {
			render->allowSurfaceInViewID = allow;
			render->suppressShadowInViewID = allow ? viewer : 0;
			part->UpdateVisuals();
		}
		part->StopSound( SND_CHANNEL_ANY, false );
		if ( how != MONSTER ) {
			part->fl.takedamage = false;
			if ( part == ai ) {
				ai->SetCombatContents( false );
				ai->GetPhysics()->SetContents( 0 );
			} else if ( part->IsType( idAFAttachment::Type ) ) {
				idClipModel *model = static_cast<idAFAttachment *>( part )->GetCombatModel();
				if ( model ) {
					model->SetContents( 0 );
				}
			}
		}
	}

	if ( how != MIRRORED ) {
		return;
	}
	// it stands in a dark room; a little cold light, which isn't in the room either, makes out its shape
	renderLight_t light;
	memset( &light, 0, sizeof( light ) );
	light.axis = mat3_identity;
	light.origin = ai->GetPhysics()->GetOrigin() + idAngles( 0.0f, ai->current_yaw + 35.0f, 0.0f ).ToForward() * 48.0f + idVec3( 0.0f, 0.0f, 72.0f );
	light.pointLight = true;
	light.lightRadius.Set( 84.0f, 84.0f, 84.0f );		// not as far as the walls
	light.noShadows = true;
	light.allowLightInViewID = shown ? ONLY_IN_MIRRORS : NOWHERE;
	light.shader = declManager->FindMaterial( "lights/defaultpointlight" );
	light.shaderParms[ SHADERPARM_RED ] = 1.9f;
	light.shaderParms[ SHADERPARM_GREEN ] = 2.2f;
	light.shaderParms[ SHADERPARM_BLUE ] = 2.3f;
	light.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	light.shaderParms[ SHADERPARM_TIMESCALE ] = 1.0f;
	if ( lightHandle == -1 ) {
		lightHandle = gameRenderWorld->AddLightDef( &light );
	} else {
		gameRenderWorld->UpdateLightDef( lightHandle, &light );
	}
}

/*
====================
idFigure::Vanish
====================
*/
void idFigure::Vanish( void ) {
	idAI *ai = Get();
	if ( ai ) {
		ai->Hide();
		ai->PostEventMS( &EV_Remove, 0 );
	}
	body = NULL;
	if ( lightHandle != -1 && gameRenderWorld ) {
		gameRenderWorld->FreeLightDef( lightHandle );
	}
	lightHandle = -1;
	shown = false;
}

/*
====================
idFigure::Wake
====================
*/
void idFigure::Wake( idAI *ai, idPlayer *player ) {
	const idDict *def = gameLocal.FindEntityDefDict( ai->spawnArgs.GetString( "classname" ), false );
	ai->team = def ? def->GetInt( "team", "1" ) : 1;
	ai->spawnArgs.SetInt( "team", ai->team );
	ai->spawnArgs.Delete( "horror_figure" );
	for ( idEntity *part = ai; part != NULL; part = part == ai ? ai->GetNextTeamEntity() : part->GetNextTeamEntity() ) {
		part->GetRenderEntity()->allowSurfaceInViewID = 0;
		part->GetRenderEntity()->suppressShadowInViewID = 0;
		part->UpdateVisuals();
	}
	if ( ai->health > 0 ) {
		ai->Activate( player );
	}
}

/*
====================
idFigure::Release
====================
*/
void idFigure::Release( idPlayer *player ) {
	idAI *ai = Get();
	if ( ai ) {
		Wake( ai, player );
	}
	body = NULL;		// from now on the level's
	shown = false;
}

/*
===============================================================================

	The body that moved

	Only bodies that the player has looked at count, and only while nobody can see
	them. It is the one exception from the rule that the dead stay where they fell.

===============================================================================
*/

class idScareBody : public idScare {
public:
							idScareBody( void ) { Forget(); }

	virtual const char *	Name( void ) const { return "body"; }
	virtual float			Weight( void ) const { return g_scareBody.GetBool() ? 1.2f : 0.0f; }
	virtual float			Rest( void ) const { return 25.0f; }
	virtual void			LevelStart( void ) { Forget(); ScareSound( "horror_drag", "ambient_clicky" ); }
	virtual void			Watch( idPlayer *player );
	virtual bool			Start( idPlayer *player );
	virtual bool			Run( idPlayer *player );
	virtual void			Stop( void ) {}
	virtual bool			Missed( void ) const { return !seen; }

private:
	enum					{ MAX_BODIES = 16, MAX_STEPS = 18 };
	struct known_t {
		idEntityPtr<idAI>	body;
		int					looks;			// Watch() found it on the screen, close by
		int					lastSeen;
	};
	known_t					known[ MAX_BODIES ];
	idVec3					from;
	idVec3					to;
	int						end;
	bool					seen;

	void					Forget( void );
	bool					FindWay( const idAI *body, const idVec3 &start, idVec3 &goal, bool &vent ) const;
	static bool				Fits( idAI *body, const idVec3 &move );
	static bool				MakeRoom( idAI *body, const idVec3 &start, idVec3 &goal );
	static bool				IsVent( const idMaterial *material );
	static void				Smear( const idAI *body, const idVec3 &start, const idVec3 &goal );
};

static const int	BODY_LOOKS			= 3;		// half seconds
static const int	BODY_UNSEEN_MSEC	= 10000;
static const int	SMEAR_PART			= 100;		// none of the parts of a body that drag by themselves
static const float	BODY_STEP			= 24.0f;
static const idVec3	BODY_LIFT( 0.0f, 0.0f, 4.0f );	// a body that is moved falls the last bit, so it settles on the floor

/*
====================
idScareBody::Forget
====================
*/
void idScareBody::Forget( void ) {
	for ( int i = 0; i < MAX_BODIES; i++ ) {
		known[i].body = NULL;
		known[i].looks = known[i].lastSeen = 0;
	}
	from.Zero();
	to.Zero();
	end = 0;
	seen = false;
}

/*
====================
idScareBody::Watch
====================
*/
void idScareBody::Watch( idPlayer *player ) {
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->health > 0 || ent->IsHidden() || !ent->IsType( idAI::Type ) || !static_cast<idAI *>( ent )->IsActiveAF() ) {
			continue;
		}
		const idVec3 center = ent->GetPhysics()->GetAbsBounds().GetCenter();
		const float dist = ( center - player->GetEyePosition() ).LengthFast();
		if ( dist > 900.0f || !CanSeePoint( player, center ) ) {
			continue;
		}
		int slot = 0;
		for ( int i = 0; i < MAX_BODIES; i++ ) {
			if ( known[i].body.GetEntity() == ent ) {
				slot = i;
				break;
			}
			if ( known[i].lastSeen < known[slot].lastSeen ) {
				slot = i;
			}
		}
		if ( known[slot].body.GetEntity() != ent ) {
			known[slot].body = static_cast<idAI *>( ent );
			known[slot].looks = 0;
		}
		known[slot].looks += dist < 350.0f ? 1 : 0;
		known[slot].lastSeen = gameLocal.time;
	}
}

/*
====================
idScareBody::IsVent
====================
*/
bool idScareBody::IsVent( const idMaterial *material ) {
	static const char * const words[] = { "vent", "sflgrate", "grill_floor", "fgrate", "floorpgrate", "floorgrate", "hatch", "boltygrate" };
	const char *name = material ? material->GetName() : "";
	if ( idStr::FindText( name, "venttrim", false ) >= 0 || idStr::FindText( name, "pipevent", false ) >= 0 ) {
		return false;
	}
	for ( int i = 0; i < (int)( sizeof( words ) / sizeof( words[0] ) ); i++ ) {
		if ( idStr::FindText( name, words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
idScareBody::FindWay

	Along the floor to the nearest vent or floor grate, otherwise as far as it goes, into a corner.
====================
*/
bool idScareBody::FindWay( const idAI *body, const idVec3 &start, idVec3 &goal, bool &vent ) const {
	const idVec3 up( 0.0f, 0.0f, 12.0f );
	float bestVent = idMath::INFINITY;
	float bestCorner = 120.0f;
	vent = false;
	for ( int dir = 0; dir < 24; dir++ ) {
		const idVec3 step = idAngles( 0.0f, dir * 15.0f, 0.0f ).ToForward() * BODY_STEP;
		idVec3 at = start;
		for ( int i = 1; i <= MAX_STEPS; i++ ) {
			trace_t wall, floor;
			gameLocal.clip.TracePoint( wall, at + up, at + up + step, MASK_SOLID, body );
			const float way = ( at - start ).LengthFast();
			if ( wall.fraction < 1.0f ) {
				if ( way > 60.0f && way < bestVent && IsVent( wall.c.material ) ) {
					bestVent = way;
					goal = wall.endpos - up;
					vent = true;
				} else if ( !vent && way > bestCorner ) {
					bestCorner = way;
					goal = at;
				}
				break;
			}
			gameLocal.clip.TracePoint( floor, at + step + up, at + step - up * 2.0f, MASK_SOLID, body );
			// a hole, or something that isn't the floor and may move away
			if ( floor.fraction == 1.0f || floor.c.normal.z < 0.8f || floor.c.entityNum != ENTITYNUM_WORLD ) {
				break;
			}
			at = floor.endpos;
			if ( way > 60.0f && way < bestVent && IsVent( floor.c.material ) ) {
				bestVent = way;
				goal = at;
				vent = true;
				break;
			}
		}
	}
	return vent || bestCorner > 120.0f;
}

/*
====================
idScareBody::Fits

	True if no part of the body would be in a wall, or behind one, after the move.
====================
*/
bool idScareBody::Fits( idAI *body, const idVec3 &move ) {
	const idPhysics_AF *af = body->GetAFPhysics();
	const idVec3 middle = body->GetPhysics()->GetAbsBounds().GetCenter() + move;
	for ( int i = 0; i < af->GetNumBodies(); i++ ) {
		const idClipModel *part = af->GetBody( i )->GetClipModel();
		if ( gameLocal.clip.Contents( part->GetOrigin() + move, part, part->GetAxis(), MASK_SOLID, body ) & MASK_SOLID ) {
			return false;
		}
		trace_t wall;
		gameLocal.clip.TracePoint( wall, middle, part->GetAbsBounds().GetCenter() + move, MASK_SOLID, body );
		if ( wall.fraction < 1.0f ) {
			return false;
		}
	}
	return true;
}

/*
====================
idScareBody::MakeRoom

	The way is measured from the middle of the body, so the arms and legs may need it to stop earlier.
====================
*/
bool idScareBody::MakeRoom( idAI *body, const idVec3 &start, idVec3 &goal ) {
	const idVec3 way = goal - start;
	const float length = way.LengthFast();
	for ( float back = 0.0f; length - back > 60.0f; back += 8.0f ) {
		const idVec3 at = start + way * ( ( length - back ) / length );
		if ( Fits( body, at - start + BODY_LIFT ) ) {
			goal = at;
			return true;
		}
	}
	return false;
}

/*
====================
idScareBody::Smear

	The whole way at once: nobody is there to see it.
====================
*/
void idScareBody::Smear( const idAI *body, const idVec3 &start, const idVec3 &goal ) {
	const idVec3 way = goal - start;
	const int steps = Max( 1, (int)( way.Length() / 12.0f ) );
	for ( int i = 0; i <= steps; i++ ) {
		bloodTracks.Drag( body, SMEAR_PART, start + way * ( (float)i / steps ), 22.0f, true );
	}
}

/*
====================
idScareBody::Start
====================
*/
bool idScareBody::Start( idPlayer *player ) {
	for ( int i = 0; i < MAX_BODIES; i++ ) {
		idAI *body = known[i].body.GetEntity();
		if ( !body || known[i].looks < BODY_LOOKS || gameLocal.time - known[i].lastSeen < BODY_UNSEEN_MSEC ) {
			continue;
		}
		if ( body->health > 0 || deathThroes.IsMoving( body ) || body->IsHidden() || !body->IsActiveAF() || !body->GetAFPhysics()->IsAtRest() || gameLocal.InPlayerPVS( body ) ) {
			continue;
		}
		if ( body->targets.Num() || body->GetBindMaster() || !idStr::Icmpn( body->spawnArgs.GetString( "classname" ), "monster_boss", 12 )
			|| ( body->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthFast() > 1500.0f ) {
			continue;
		}
		trace_t floor;
		const idVec3 center = body->GetPhysics()->GetAbsBounds().GetCenter();
		gameLocal.clip.TracePoint( floor, center + idVec3( 0.0f, 0.0f, 8.0f ), center - idVec3( 0.0f, 0.0f, 64.0f ), MASK_SOLID, body );
		if ( floor.fraction == 1.0f || floor.c.entityNum != ENTITYNUM_WORLD ) {
			continue;
		}
		bool vent;
		if ( !FindWay( body, floor.endpos, to, vent ) ) {
			continue;
		}
		if ( !vent && !MakeRoom( body, floor.endpos, to ) ) {
			continue;
		}
		from = floor.endpos;
		Smear( body, from, to );
		if ( vent ) {
			static_cast<idEntity *>( body )->Hide();
			body->PostEventMS( &EV_Remove, 0 );
		} else {
			body->GetAFPhysics()->Translate( to - from + BODY_LIFT );
			body->GetAFPhysics()->Activate();
			body->UpdateVisuals();
		}
		known[i].body = NULL;
		PlayAt( ScareSound( "horror_drag", "ambient_clicky" ), from + idVec3( 0.0f, 0.0f, 16.0f ) );
		end = gameLocal.time + 120000;
		seen = false;
		gameLocal.DPrintf( "scare: body from %s to %s, %s\n", from.ToString( 0 ), to.ToString( 0 ), vent ? "a vent" : "a corner" );
		return true;
	}
	return false;
}

/*
====================
idScareBody::Run

	Nothing more happens; the next scare waits until this one has been noticed.
====================
*/
bool idScareBody::Run( idPlayer *player ) {
	const idVec3 up( 0.0f, 0.0f, 10.0f );
	if ( ( from - player->GetEyePosition() ).LengthFast() < 600.0f && ( CanSeePoint( player, from + up ) || CanSeePoint( player, to + up ) ) ) {
		seen = true;
	}
	return !seen && gameLocal.time < end;
}

/*
===============================================================================

	Footsteps

	The player's own steps come back half a second later, from where they were
	then. What is there when they turn around is decided at the start.

===============================================================================
*/

class idScareSteps : public idScare {
public:
							idScareSteps( void );

	virtual const char *	Name( void ) const { return "steps"; }
	virtual float			Weight( void ) const { return g_scareSteps.GetBool() ? 1.3f : 0.0f; }
	virtual float			Rest( void ) const { return 18.0f; }
	virtual void			LevelStart( void );
	virtual void			Watch( idPlayer *player );
	virtual bool			Start( idPlayer *player );
	virtual bool			Run( idPlayer *player );
	virtual void			Stop( void );
	virtual bool			Missed( void ) const { return heard < 3; }
	virtual void			PlayerStepped( idPlayer *player, const idSoundShader *sound );
	virtual void			Choose( const char *how );

private:
	enum					{ MAX_ECHOES = 4, MAX_TRAIL = 16 };
	enum ending_t			{ NOTHING, VOICE, ENEMY, FACE, NUM_ENDINGS };
	enum stage_t			{ FOLLOW, LOOKED, HOLD };
	struct echo_t {
		int						time;
		const idSoundShader *	sound;
	};
	idVec3					trail[ MAX_TRAIL ];		// newest first, 12 units apart
	int						trailLength;
	echo_t					echoes[ MAX_ECHOES ];
	ending_t				ending;
	int						chosen;					// by the test command, -1 = none
	stage_t					stage;
	int						stageStart;
	int						start;
	int						heard;					// echoes
	idVec3					spot;					// where the steps are
	idVec3					ahead;					// where the player looks when they turn back
	idVec3					was;					// and stood
	idFigure				figure;
	bool					said;

	void					Follow( idPlayer *player );
	void					SetStage( stage_t next ) { stage = next; stageStart = gameLocal.time; }
	int						InStage( void ) const { return gameLocal.time - stageStart; }
	bool					Say( idPlayer *player, const char *sound );
	bool					Place( idPlayer *player, const idVec3 &dir, float nearest, float farthest );
	bool					RunFace( idPlayer *player );
};

static const int	STEPS_DELAY_MSEC	= 500;
static const float	STEPS_BEHIND		= 75.0f;
static const float	STEPS_TRAIL			= 12.0f;
static const int	STEPS_LAST_MSEC		= 25000;	// a player who never turns around
static const int	STEPS_HOLD_MSEC		= 650;		// a monster that has been seen stands still this long

/*
====================
idScareSteps::idScareSteps
====================
*/
idScareSteps::idScareSteps( void ) {
	trailLength = 0;
	memset( echoes, 0, sizeof( echoes ) );
	ending = NOTHING;
	chosen = -1;
	stage = FOLLOW;
	stageStart = start = heard = 0;
	spot.Zero();
	ahead.Zero();
	was.Zero();
	said = false;
}

/*
====================
idScareSteps::LevelStart
====================
*/
void idScareSteps::LevelStart( void ) {
	trailLength = 0;
	ScareSound( "horror_voice_behind", NULL );
	ScareSound( "horror_voice_here", NULL );
	ScareSound( "horror_voice_hello", NULL );
}

/*
====================
idScareSteps::Choose
====================
*/
void idScareSteps::Choose( const char *how ) {
	static const char * const names[ NUM_ENDINGS ] = { "nothing", "voice", "enemy", "face" };
	chosen = -1;
	for ( int i = 0; i < NUM_ENDINGS; i++ ) {
		if ( !idStr::Icmp( how, names[i] ) ) {
			chosen = i;
		}
	}
}

/*
====================
idScareSteps::Follow
====================
*/
void idScareSteps::Follow( idPlayer *player ) {
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	if ( trailLength > 0 && ( origin - trail[0] ).LengthSqr() < Square( STEPS_TRAIL ) ) {
		return;
	}
	if ( trailLength > 0 && ( origin - trail[0] ).LengthSqr() > Square( 100.0f ) ) {
		trailLength = 0;		// a teleporter
	}
	for ( int i = Min( trailLength, MAX_TRAIL - 1 ); i > 0; i-- ) {
		trail[i] = trail[ i - 1 ];
	}
	trail[0] = origin;
	trailLength = Min( trailLength + 1, (int)MAX_TRAIL );
	// back along the way, but near enough to be heard
	float way = 0.0f;
	spot = origin;
	for ( int i = 1; i < trailLength && way < STEPS_BEHIND; i++ ) {
		way += ( trail[i] - trail[ i - 1 ] ).LengthFast();
		spot = trail[i];
	}
}

/*
====================
idScareSteps::Watch
====================
*/
void idScareSteps::Watch( idPlayer *player ) {
	Follow( player );
}

/*
====================
idScareSteps::PlayerStepped
====================
*/
void idScareSteps::PlayerStepped( idPlayer *player, const idSoundShader *sound ) {
	if ( stage != FOLLOW ) {
		return;
	}
	for ( int i = 0; i < MAX_ECHOES; i++ ) {
		if ( !echoes[i].time ) {
			echoes[i].time = gameLocal.time + STEPS_DELAY_MSEC;
			echoes[i].sound = sound;
			return;
		}
	}
}

/*
====================
idScareSteps::Start

	Somebody has to walk for it, and not backwards.
====================
*/
bool idScareSteps::Start( idPlayer *player ) {
	idVec3 move = player->GetPhysics()->GetLinearVelocity();
	const float speed = move.Normalize();
	if ( speed < 60.0f || Flat( move ) * Flat( player->viewAngles.ToForward() ) < 0.7f ) {
		return false;
	}
	if ( chosen >= 0 ) {
		ending = (ending_t)chosen;
	} else {
		const float pick = gameLocal.random.RandomFloat();
		const float face = g_stepsFace.GetFloat(), enemy = face + g_stepsEnemy.GetFloat(), voice = enemy + g_stepsVoice.GetFloat();
		ending = pick < face ? FACE : pick < enemy ? ENEMY : pick < voice ? VOICE : NOTHING;
		// a surprise for a player who can take it
		if ( ending >= ENEMY && player->health < 35 ) {
			ending = NOTHING;
		}
	}
	if ( ending >= ENEMY && !idFigure::Available() ) {
		ending = NOTHING;
	}
	if ( ending == VOICE && !ScareSound( "horror_voice_behind", NULL ) ) {
		ending = NOTHING;
	}
	chosen = -1;
	memset( echoes, 0, sizeof( echoes ) );
	trailLength = 0;
	heard = 0;
	said = false;
	start = gameLocal.time;
	Follow( player );
	SetStage( FOLLOW );
	return true;
}

/*
====================
idScareSteps::Stop
====================
*/
void idScareSteps::Stop( void ) {
	// a monster that is already there is a fair one
	if ( figure.Get() ) {
		idPlayer *player = gameLocal.GetLocalPlayer();
		if ( stage == HOLD && player && player->health > 0 ) {
			figure.Release( player );
		} else {
			figure.Vanish();
		}
	}
}

/*
====================
idScareSteps::Say

	Right behind the player's head, wherever they look.
====================
*/
bool idScareSteps::Say( idPlayer *player, const char *sound ) {
	const idVec3 at = player->GetEyePosition() - Flat( player->viewAngles.ToForward() ) * 40.0f;
	const int length = PlayAt( ScareSound( sound, NULL ), at );
	gameLocal.DPrintf( "scare: %s, %d msec\n", sound, length );
	return length > 0;
}

/*
====================
idScareSteps::Place

	Puts the monster in a direction from the player, if there is room and no wall in between.
====================
*/
bool idScareSteps::Place( idPlayer *player, const idVec3 &dir, float nearest, float farthest ) {
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	const float yaw = ( -dir ).ToYaw();
	for ( float dist = nearest; dist <= farthest; dist += 14.0f ) {
		idVec3 place = origin + dir * dist;
		idEntity *ignore = figure.Get() ? static_cast<idEntity *>( figure.Get() ) : player;
		if ( !idFigure::Room( place, ignore ) ) {
			continue;
		}
		trace_t tr;
		gameLocal.clip.TracePoint( tr, player->GetEyePosition(), place + idVec3( 0.0f, 0.0f, 50.0f ), MASK_SOLID, player );
		if ( tr.fraction < 1.0f ) {
			return false;
		}
		if ( !figure.Get() && !figure.Appear( place, yaw, idFigure::MONSTER ) ) {
			return false;
		}
		figure.Move( place, yaw );
		return true;
	}
	return false;
}

/*
====================
idScareSteps::RunFace

	The player has looked back and found nothing. It comes when they turn around again.
====================
*/
bool idScareSteps::RunFace( idPlayer *player ) {
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	const float facing = Flat( player->viewAngles.ToForward() ) * ahead;
	if ( stage == LOOKED ) {
		const bool unseen = facing < 0.35f;
		if ( unseen && InStage() > 500 ) {
			// close behind them all the time, as long as they look the other way
			if ( !Place( player, ahead, 58.0f, 86.0f ) ) {
				figure.Vanish();
			}
			if ( figure.Get() ) {
				figure.Show( true );
			}
		}
		if ( figure.Get() && facing > ON_SCREEN ) {
			SetStage( HOLD );
			return true;
		}
		if ( ( !figure.Get() && facing > ON_SCREEN ) || InStage() > 7000 || ( origin - was ).LengthSqr() > Square( 160.0f ) ) {
			figure.Vanish();
			return false;
		}
	}
	return true;
}

/*
====================
idScareSteps::Run
====================
*/
bool idScareSteps::Run( idPlayer *player ) {
	figure.RunFrame();
	if ( figure.Get() && figure.Get()->health < figure.Get()->spawnArgs.GetInt( "health" ) ) {
		figure.Release( player );		// shot before it moved
		return false;
	}
	if ( stage == HOLD ) {
		if ( !figure.Get() ) {
			return false;
		}
		if ( InStage() > STEPS_HOLD_MSEC ) {
			figure.Release( player );
			return false;
		}
		return true;
	}

	if ( stage == FOLLOW ) {
		Follow( player );
		for ( int i = 0; i < MAX_ECHOES; i++ ) {
			if ( echoes[i].time && gameLocal.time >= echoes[i].time ) {
				PlayAt( echoes[i].sound, spot + idVec3( 0.0f, 0.0f, 4.0f ), 2.0f );
				echoes[i].time = 0;
				heard++;
			}
		}
		const float facing = Facing( player, spot );
		if ( facing < -0.6f || heard < 3 ) {
			if ( gameLocal.time - start > STEPS_LAST_MSEC ) {
				if ( ending == VOICE ) {
					Say( player, "horror_voice_hello" );
				}
				return false;
			}
			return heard >= 3 || facing < ON_SCREEN;		// turned around before there was anything
		}
		// turning around
		if ( ending == ENEMY && !figure.Get() && facing < 0.35f ) {
			if ( !Place( player, Flat( spot - player->GetPhysics()->GetOrigin() ), 80.0f, 122.0f ) ) {
				ending = NOTHING;
			}
		}
		if ( figure.Get() ) {
			figure.Show( true );
		}
		if ( facing > ON_SCREEN ) {
			gameLocal.DPrintf( "scare: turned around after %d steps, ending %d\n", heard, ending );
			was = player->GetPhysics()->GetOrigin();
			SetStage( figure.Get() ? HOLD : LOOKED );
			return figure.Get() || ending != ENEMY;		// turned too fast for it: nothing is an ending, too
		}
		return true;
	}

	// LOOKED: they have seen that there is nothing
	if ( InStage() <= 500 ) {
		ahead = -Flat( player->viewAngles.ToForward() );		// where they will look when they turn back
	}
	switch ( ending ) {
		case VOICE:
			if ( !said && InStage() > 800 ) {
				said = Say( player, "horror_voice_behind" );
				return said;
			}
			if ( said && InStage() > 1500 && Flat( player->viewAngles.ToForward() ) * ahead > ON_SCREEN ) {
				Say( player, "horror_voice_here" );
				return false;
			}
			return InStage() < 7000;
		case FACE:
			return RunFace( player );
		default:
			return InStage() < 1500;
	}
}

/*
===============================================================================

	The wrong reflection

	The figure isn't in the room, only in mirrors and window glass
	(ONLY_IN_MIRRORS), with a light that isn't there either.

===============================================================================
*/

class idScareMirror : public idScare {
public:
							idScareMirror( void ) { start = shownAt = 0; pane.Zero(); stood.Zero(); }

	virtual const char *	Name( void ) const { return "mirror"; }
	virtual float			Weight( void ) const { return g_scareMirror.GetBool() && idFigure::Available() ? 1.5f : 0.0f; }
	virtual float			Rest( void ) const { return 20.0f; }
	virtual bool			Start( idPlayer *player );
	virtual bool			Run( idPlayer *player );
	virtual void			Stop( void ) { figure.Vanish(); }
	virtual bool			Missed( void ) const { return !shownAt || gameLocal.time - shownAt < 400; }

private:
	idFigure				figure;
	idVec3					pane;			// what the player looks at
	idVec3					stood;
	int						start;
	int						shownAt;

	static bool				FindPane( idPlayer *player, modelTrace_t &tr );
};

/*
====================
idScareMirror::FindPane

	A mirror or window that the player looks at rather straight and from close by.
====================
*/
bool idScareMirror::FindPane( idPlayer *player, modelTrace_t &tr ) {
	const idVec3 eye = player->GetEyePosition();
	const idVec3 forward = player->viewAngles.ToForward();
	if ( !gameRenderWorld->Trace( tr, eye, eye + forward * 220.0f, 0.0f, true, false ) || !tr.material ) {
		return false;
	}
	const idMaterial *material = tr.material;
	const bool mirror = material->GetSort() == SS_SUBVIEW;
	const bool glass = !material->HasGui() && ( material->GetSurfaceType() == SURFTYPE_GLASS || idStr::FindText( material->GetName(), "glass", false ) >= 0
		|| idStr::FindText( material->GetName(), "window", false ) >= 0 );
	return ( mirror || glass ) && idMath::Fabs( tr.normal.z ) < 0.4f && idMath::Fabs( forward * tr.normal ) > 0.65f && ( tr.point - eye ).LengthSqr() > Square( 40.0f );
}

/*
====================
idScareMirror::Start
====================
*/
bool idScareMirror::Start( idPlayer *player ) {
	modelTrace_t tr;
	if ( !FindPane( player, tr ) ) {
		return false;
	}
	// behind a shoulder, so that the player's own reflection doesn't hide it
	const idVec3 origin = player->GetPhysics()->GetOrigin();
	const idVec3 forward = Flat( player->viewAngles.ToForward() );
	const idVec3 right = forward.Cross( idVec3( 0.0f, 0.0f, 1.0f ) );
	const float first = gameLocal.random.RandomFloat() < 0.5f ? -1.0f : 1.0f;
	for ( int i = 0; i < 4; i++ ) {
		idVec3 spot = origin - forward * ( i < 2 ? 52.0f : 72.0f ) + right * ( ( i & 1 ? -first : first ) * 36.0f );
		if ( !idFigure::Room( spot, player ) ) {
			continue;
		}
		trace_t way;
		gameLocal.clip.TracePoint( way, player->GetEyePosition(), spot + idVec3( 0.0f, 0.0f, 56.0f ), MASK_SOLID, player );
		// in a bright room one would have seen it coming
		if ( way.fraction < 1.0f || idHorrorDirector::LightAt( spot + idVec3( 0.0f, 0.0f, 50.0f ) ) > 0.5f ) {
			continue;
		}
		if ( !figure.Appear( spot, ( tr.point - spot ).ToYaw(), idFigure::MIRRORED ) ) {
			return false;
		}
		pane = tr.point;
		stood = origin;
		start = gameLocal.time;
		shownAt = 0;
		return true;
	}
	return false;
}

/*
====================
idScareMirror::Run
====================
*/
bool idScareMirror::Run( idPlayer *player ) {
	figure.RunFrame();
	idVec3 to = pane - player->GetEyePosition();
	to.Normalize();
	const bool looking = to * player->viewAngles.ToForward() > 0.6f;
	if ( !shownAt && gameLocal.time - start > 300 ) {
		shownAt = gameLocal.time;
		figure.Show( true );
	}
	const bool moved = ( player->GetPhysics()->GetOrigin() - stood ).LengthSqr() > Square( 56.0f );
	if ( !figure.Get() || !looking || moved || gameLocal.time - start > 7000 ) {
		figure.Vanish();
		return false;
	}
	return true;
}

/*
===============================================================================

	Flashlight trouble

	It flickers, and in one flash somebody stands at the end of the beam. Dark. When
	the light comes back they are much closer, for a moment. Then nobody is there.

===============================================================================
*/

class idScareFlashlight : public idScare {
public:
							idScareFlashlight( void ) { start = nextFlicker = 0; level = 1.0f; nearSpot.Zero(); hasNear = false; }

	virtual const char *	Name( void ) const { return "flashlight"; }
	virtual float			Weight( void ) const { return g_scareFlashlight.GetBool() ? 1.0f : 0.0f; }
	virtual float			Rest( void ) const { return 16.0f; }
	virtual void			LevelStart( void ) { ScareSound( "horror_light_dies", "breakable_light_flicker_off" ); }
	virtual bool			Start( idPlayer *player );
	virtual bool			Run( idPlayer *player );
	virtual void			Stop( void );

private:
	idEntityPtr<idWeapon>	weapon;
	idFigure				figure;
	idVec3					nearSpot;
	bool					hasNear;
	int						start;
	int						nextFlicker;
	float					level;

	void					SetLevel( float to );
	static bool				Dark( idVec3 &spot, idPlayer *player );
};

// msec after the start
static const int	TROUBLE_FAR		= 550;		// a bright flash, somebody is there
static const int	TROUBLE_DEAD	= 900;
static const int	TROUBLE_NEAR	= 2900;		// back, somebody is close
static const int	TROUBLE_CUT		= 3250;
static const int	TROUBLE_BACK	= 3450;
static const int	TROUBLE_END		= 4000;

/*
====================
idScareFlashlight::Dark
====================
*/
bool idScareFlashlight::Dark( idVec3 &spot, idPlayer *player ) {
	if ( !idFigure::Room( spot, player ) ) {
		return false;
	}
	trace_t tr;
	gameLocal.clip.TracePoint( tr, player->GetEyePosition(), spot + idVec3( 0.0f, 0.0f, 50.0f ), MASK_SOLID, player );
	return tr.fraction == 1.0f && idHorrorDirector::LightAt( spot + idVec3( 0.0f, 0.0f, 40.0f ) ) < 0.12f;
}

/*
====================
idScareFlashlight::Start
====================
*/
bool idScareFlashlight::Start( idPlayer *player ) {
	idWeapon *held = player->weapon.GetEntity();
	if ( !held || !held->IsLightOn() || idMath::Fabs( player->viewAngles.pitch ) > 25.0f ) {
		return false;
	}
	// a flashlight that fails under a lamp frightens nobody
	const idVec3 eye = player->GetEyePosition();
	if ( idHorrorDirector::LightAt( eye ) > 0.25f ) {
		return false;
	}
	weapon = held;
	start = gameLocal.time;
	nextFlicker = 0;

	// now and then it is only the light
	hasNear = false;
	if ( idFigure::Available() && gameLocal.random.RandomFloat() < 0.7f ) {
		const idVec3 origin = player->GetPhysics()->GetOrigin();
		const idVec3 forward = Flat( player->viewAngles.ToForward() );
		nearSpot = origin + forward * 95.0f;
		hasNear = Dark( nearSpot, player );
		for ( float dist = 300.0f; hasNear && dist >= 200.0f; dist -= 50.0f ) {
			idVec3 spot = origin + forward * dist;
			if ( Dark( spot, player ) ) {
				figure.Appear( spot, ( -forward ).ToYaw(), idFigure::GHOST );
				break;
			}
		}
		if ( hasNear && !figure.Get() ) {
			figure.Appear( nearSpot, ( -forward ).ToYaw(), idFigure::GHOST );
		}
	}
	PlayAt( ScareSound( "horror_light_dies", "breakable_light_flicker_off" ), eye + player->viewAngles.ToForward() * 20.0f, 0.0f, 12.0f );
	return true;
}

/*
====================
idScareFlashlight::SetLevel
====================
*/
void idScareFlashlight::SetLevel( float to ) {
	level = to;
	if ( weapon.GetEntity() ) {
		weapon.GetEntity()->SetLightFailure( to );
	}
}

/*
====================
idScareFlashlight::Stop
====================
*/
void idScareFlashlight::Stop( void ) {
	SetLevel( 1.0f );
	figure.Vanish();
	weapon = NULL;
}

/*
====================
idScareFlashlight::Run
====================
*/
bool idScareFlashlight::Run( idPlayer *player ) {
	const int t = gameLocal.time - start;
	if ( !weapon.GetEntity() || player->weapon.GetEntity() != weapon.GetEntity() || !weapon.GetEntity()->IsLightOn() || t > TROUBLE_END ) {
		Stop();
		return false;
	}
	figure.RunFrame();

	if ( t < TROUBLE_DEAD ) {
		const bool flash = t > TROUBLE_FAR && t < TROUBLE_FAR + 130;
		if ( flash ) {
			SetLevel( 1.0f );
			nextFlicker = 0;
		} else if ( gameLocal.time >= nextFlicker ) {
			SetLevel( level > 0.5f ? 0.25f * gameLocal.random.RandomFloat() : 0.6f + 0.4f * gameLocal.random.RandomFloat() );
			nextFlicker = gameLocal.time + 30 + gameLocal.random.RandomInt( 90 );
		}
		figure.Show( flash );
		return true;
	}
	if ( t < TROUBLE_NEAR ) {
		SetLevel( 0.0f );
		figure.Show( false );
		if ( hasNear && figure.Get() && t > TROUBLE_NEAR - 300 ) {
			// where the player looks now
			idVec3 spot = player->GetPhysics()->GetOrigin() + Flat( player->viewAngles.ToForward() ) * 95.0f;
			if ( Dark( spot, player ) ) {
				figure.Move( spot, ( player->GetPhysics()->GetOrigin() - spot ).ToYaw() );
			} else {
				figure.Vanish();
			}
		}
		return true;
	}
	if ( t < TROUBLE_CUT && figure.Get() ) {
		SetLevel( 1.0f );
		figure.Show( true );
		return true;
	}
	figure.Vanish();
	if ( t < TROUBLE_BACK ) {
		SetLevel( 0.0f );
	} else if ( gameLocal.time >= nextFlicker ) {
		SetLevel( level > 0.8f ? 0.5f : 1.0f );
		nextFlicker = gameLocal.time + 40 + gameLocal.random.RandomInt( 80 );
	}
	return true;
}

/*
===============================================================================

	The silence

	First the player's own steps can't be heard any more, then the music and the
	machines, then the guns, then the monsters. Then there is one monster in the
	level that can be heard, louder the closer it is, and killing it brings
	everything back.

	The sound system turns the emitters down (idSoundEmitter::Hush) and leaves
	voices, radio messages and videos alone. This goes on in fights and after
	loading a game: the chosen monster carries a key that is saved with it.

===============================================================================
*/

class idScareSilence : public idScare {
public:
							idScareSilence( void ) { start = nextSweep = nextGrowl = lostSince = 0; speed = 1.0f; emitter = NULL; resumed = false; }

	virtual const char *	Name( void ) const { return "silence"; }
	virtual float			Weight( void ) const { return g_scareSilence.GetBool() ? 0.9f : 0.0f; }
	virtual float			Rest( void ) const { return 45.0f; }
	virtual bool			Start( idPlayer *player );
	virtual bool			Resume( idPlayer *player );
	virtual bool			Run( idPlayer *player );
	virtual void			Stop( void );
	virtual bool			EndsInFight( void ) const { return false; }
	virtual void			Choose( const char *how ) { speed = idStr::Icmp( how, "fast" ) ? 1.0f : 5.0f; }

private:
	enum part_t				{ STEPS, AMBIENCE, GUN, MONSTERS, NEVER };		// in the order in which they go
	int						start;
	int						nextSweep;
	int						nextGrowl;
	int						lostSince;			// the player can't get to it any more, 0 = they can
	float					speed;				// for tests
	bool					resumed;
	idEntityPtr<idAI>		chosen;
	idSoundEmitter *		emitter;			// its growls, heard from much further away than its other sounds

	idAI *					FindMonster( idPlayer *player ) const;
	static int				TravelTime( idPlayer *player, const idAI *ai );
	bool					Gone( part_t part ) const;
	void					Sweep( idPlayer *player );
	static part_t			PartOf( const idEntity *ent, const idPlayer *player );
	void					Growl( idPlayer *player );
	void					Take( idAI *ai );
};

static const char * const	SILENCE_KEY = "horror_heard";
static const float			SILENCE_DB = -60.0f;
// seconds after the start at which each part goes, and how long that takes
static const float			silenceTimes[4] = { 0.0f, 8.0f, 18.0f, 26.0f };
static const float			silenceFades[4] = { 1.5f, 3.0f, 2.0f, 2.5f };
static const float			SILENCE_CHOSEN = 30.0f;

/*
====================
idScareSilence::TravelTime

	0 = no way
====================
*/
int idScareSilence::TravelTime( idPlayer *player, const idAI *ai ) {
	idAAS *aas = gameLocal.GetAAS( ai->spawnArgs.GetString( "use_aas" ) );
	if ( !aas || !aas->GetSettings() ) {
		return 0;
	}
	idBounds size = aas->GetSettings()->boundingBoxes[0];
	size.ExpandSelf( 16.0f );
	const idVec3 from = player->GetPhysics()->GetOrigin(), to = ai->GetPhysics()->GetOrigin();
	const int start = aas->PointReachableAreaNum( from, size, AREA_REACHABLE_WALK );
	const int goal = aas->PointReachableAreaNum( to, size, AREA_REACHABLE_WALK );
	if ( !start || !goal ) {
		return 0;
	}
	return start == goal ? 1 : aas->TravelTimeToGoalArea( start, from, goal, TFL_WALK | TFL_AIR | TFL_CROUCH | TFL_WALKOFFLEDGE );
}

/*
====================
idScareSilence::FindMonster

	The nearest one that the player can walk to.
====================
*/
idAI *idScareSilence::FindMonster( idPlayer *player ) const {
	idAI *best = NULL;
	int bestTime = 0x7fffffff;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idAI::Type ) || ent->health <= 0 || ent->IsHidden() || !ent->fl.takedamage || idFigure::IsFigure( ent ) ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		if ( ai->team == player->team || !idStr::Icmpn( ai->spawnArgs.GetString( "classname" ), "monster_boss", 12 ) ) {
			continue;
		}
		const int time = TravelTime( player, ai );
		if ( time > 0 && time < bestTime ) {
			bestTime = time;
			best = ai;
		}
	}
	return best;
}

/*
====================
idScareSilence::Start
====================
*/
bool idScareSilence::Start( idPlayer *player ) {
	if ( !gameSoundWorld || !FindMonster( player ) ) {
		return false;
	}
	start = gameLocal.time;
	nextSweep = nextGrowl = lostSince = 0;
	resumed = false;
	chosen = NULL;
	return true;
}

/*
====================
idScareSilence::Resume
====================
*/
bool idScareSilence::Resume( idPlayer *player ) {
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idAI::Type ) && ent->spawnArgs.FindKey( SILENCE_KEY ) ) {
			if ( ent->health <= 0 || !gameSoundWorld ) {
				ent->spawnArgs.Delete( SILENCE_KEY );
				continue;
			}
			speed = 1.0f;
			start = gameLocal.time - (int)SEC2MS( SILENCE_CHOSEN );
			nextSweep = nextGrowl = lostSince = 0;
			resumed = true;		// everything is silent from the first moment
			Take( static_cast<idAI *>( ent ) );
			return true;
		}
	}
	return false;
}

/*
====================
idScareSilence::Take
====================
*/
void idScareSilence::Take( idAI *ai ) {
	chosen = ai;
	ai->spawnArgs.Set( SILENCE_KEY, "1" );
	emitter = gameSoundWorld->AllocSoundEmitter();
	if ( emitter ) {
		emitter->Hush( SND_CHANNEL_ANY, 0.0f, 0.0f );
	}
	gameLocal.DPrintf( "scare: only %s can be heard, at %s\n", ai->name.c_str(), ai->GetPhysics()->GetOrigin().ToString( 0 ) );
}

/*
====================
idScareSilence::Stop
====================
*/
void idScareSilence::Stop( void ) {
	if ( chosen.GetEntity() ) {
		chosen.GetEntity()->spawnArgs.Delete( SILENCE_KEY );
	}
	chosen = NULL;
	if ( emitter ) {
		emitter->Free( false );
		emitter = NULL;
	}
	if ( gameSoundWorld ) {
		gameSoundWorld->EndHush( 0.7f );
	}
	speed = 1.0f;
}

/*
====================
idScareSilence::Gone
====================
*/
bool idScareSilence::Gone( part_t part ) const {
	return part < NEVER && MS2SEC( gameLocal.time - start ) * speed >= silenceTimes[ part ];
}

/*
====================
idScareSilence::PartOf
====================
*/
idScareSilence::part_t idScareSilence::PartOf( const idEntity *ent, const idPlayer *player ) {
	if ( ent == player ) {
		return STEPS;
	}
	if ( ent->IsType( idWeapon::Type ) || ent->GetBindMaster() == player ) {
		return GUN;
	}
	if ( ent->IsType( idProjectile::Type ) ) {
		const idEntity *owner = static_cast<const idProjectile *>( ent )->GetOwner();
		return owner == player ? GUN : MONSTERS;
	}
	const idEntity *who = ent;
	if ( ent->IsType( idAFAttachment::Type ) && static_cast<const idAFAttachment *>( ent )->GetBody() ) {
		who = static_cast<const idAFAttachment *>( ent )->GetBody();
	}
	if ( who == player ) {
		return NEVER;
	}
	if ( who->IsType( idAI::Type ) ) {
		return static_cast<const idAI *>( who )->team == player->team ? NEVER : MONSTERS;
	}
	return AMBIENCE;
}

/*
====================
idScareSilence::Sweep
====================
*/
void idScareSilence::Sweep( idPlayer *player ) {
	const float scale = resumed ? 0.0f : 1.0f / speed;
	// what has no entity (explosions, debris, sounds without a place), and entities that make their first sound
	if ( Gone( AMBIENCE ) ) {
		gameSoundWorld->Hush( SILENCE_DB, silenceFades[ AMBIENCE ] * scale );
	}
	const idAI *heard = chosen.GetEntity();
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		idSoundEmitter *sound = ent->GetSoundEmitter();
		if ( !sound ) {
			continue;
		}
		const bool isHeard = heard && ( ent == heard || ent->GetBindMaster() == heard
			|| ( ent->IsType( idProjectile::Type ) && static_cast<idProjectile *>( ent )->GetOwner() == heard ) );
		const part_t part = isHeard ? NEVER : PartOf( ent, player );
		const bool gone = Gone( part );
		// of the player only the steps, not the voice
		sound->Hush( part == STEPS ? SND_CHANNEL_BODY : SND_CHANNEL_ANY, gone ? SILENCE_DB : 0.0f, gone ? silenceFades[ part ] * scale : 0.3f );
	}
	resumed = false;
}

/*
====================
idScareSilence::Growl
====================
*/
void idScareSilence::Growl( idPlayer *player ) {
	idAI *ai = chosen.GetEntity();
	if ( !emitter || !ai ) {
		return;
	}
	const idVec3 from = ai->GetEyePosition();
	const float dist = ( from - player->GetEyePosition() ).LengthFast();
	// Straight through walls and closed doors, so that the ears always lead there. As far as it takes to be heard faintly
	// from where the player is, so it gets louder with every step in its direction.
	soundShaderParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	parms.soundShaderFlags = SSF_NO_OCCLUSION;
	parms.minDistance = 2.0f;
	parms.maxDistance = Max( 45.0f, dist * DOOM_TO_METERS * 1.8f );
	parms.volume = 3.0f;
	emitter->UpdateEmitter( from, 0, &parms );
	if ( gameLocal.time < nextGrowl ) {
		return;
	}
	static const char * const names[] = { "snd_chatter", "snd_idle", "snd_sight", "snd_sight1", "snd_pain" };
	int length = 0;
	for ( int i = 0; i < (int)( sizeof( names ) / sizeof( names[0] ) ) && !length; i++ ) {
		const char *name = ai->spawnArgs.GetString( names[i] );
		const idSoundShader *shader = *name ? ScareSound( name, NULL ) : NULL;
		if ( shader ) {
			length = emitter->StartSound( shader, SND_CHANNEL_VOICE, gameLocal.random.RandomFloat(), 0 );
		}
	}
	nextGrowl = gameLocal.time + Min( length, 6000 ) + 1200 + gameLocal.random.RandomInt( 2200 );
}

/*
====================
idScareSilence::Run
====================
*/
bool idScareSilence::Run( idPlayer *player ) {
	const float seconds = MS2SEC( gameLocal.time - start ) * speed;
	idAI *ai = chosen.GetEntity();
	if ( seconds > SILENCE_CHOSEN - 1.0f && !emitter && !ai ) {
		ai = FindMonster( player );
		if ( !ai ) {
			Stop();
			return false;
		}
		Take( ai );
		nextGrowl = gameLocal.time + 1000;
		nextSweep = 0;
	}
	if ( emitter ) {
		// killed by the player, or gone some other way; or the player has been left alone with it for too long
		if ( !ai || ai->health <= 0 || ai->IsHidden() || gameLocal.time - start > SEC2MS( g_silenceMinutes.GetFloat() * 60.0f ) ) {
			Stop();
			return false;
		}
		Growl( player );
	}
	if ( gameLocal.time >= nextSweep ) {
		nextSweep = gameLocal.time + 100;
		Sweep( player );
		if ( ai ) {
			// a door that has locked behind the player. The search for the way is cheap, the areas are cached
			lostSince = TravelTime( player, ai ) ? 0 : lostSince ? lostSince : gameLocal.time;
			if ( lostSince && gameLocal.time - lostSince > 12000 ) {
				Stop();
				return false;
			}
		}
	}
	return true;
}

/*
===============================================================================

	The dead body that jerks up at the player with a scream

	DeathThroes.cpp moves it and has the setting: g_corpseScare, about every how many
	minutes. Here is only the moment.

===============================================================================
*/

class idScareCorpse : public idScare {
public:
							idScareCorpse( void ) { end = 0; }

	virtual const char *	Name( void ) const { return "corpse"; }
	virtual float			Weight( void ) const { return deathThroes.LurchHours() > 0.0f ? 1.0f : 0.0f; }
	// it takes a while until a body lies in the right place. The player has set the time, g_scares doesn't change it
	virtual float			Rest( void ) const { return deathThroes.LurchHours() * 60.0f * 0.85f * idMath::ClampFloat( 0.25f, 4.0f, cvarSystem->GetCVarFloat( "g_scares" ) ); }
	virtual bool			First( void ) const { return true; }
	virtual bool			Start( idPlayer *player ) {
		end = gameLocal.time + 4000;
		return deathThroes.Lurch( player );
	}
	virtual bool			Run( idPlayer *player ) { return gameLocal.time < end; }
	virtual void			Stop( void ) {}

private:
	int						end;
};

/*
===============================================================================

	All scares. The order is the one of the numbers in g_scareClock: add new ones
	at the end, and count them in NUM_SCARES (Scares.h).

===============================================================================
*/

static idScareBody			scareBody;
static idScareSteps			scareSteps;
static idScareMirror		scareMirror;
static idScareFlashlight	scareFlashlight;
static idScareSilence		scareSilence;
static idScareCorpse		scareCorpse;

idScare * const scares[ NUM_SCARES ] = {
	&scareBody,
	&scareSteps,
	&scareMirror,
	&scareFlashlight,
	&scareSilence,
	&scareCorpse
};
