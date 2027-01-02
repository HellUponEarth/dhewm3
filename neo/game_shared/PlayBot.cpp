/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/FileSystem.h"
#include "renderer/Model.h"
#include "renderer/RenderWorld.h"
#include "ui/ScreenButtons.h"
#include "ui/UserInterface.h"

#include "gamesys/SysCvar.h"
#include "ai/AI.h"
#include "Camera.h"
#include "Item.h"
#include "Misc.h"
#include "Mover.h"
#include "Player.h"
#include "Target.h"
#include "Trigger.h"
#include "WorldSpawn.h"
#include "Game_local.h"
#include "PlayBot.h"
#include "PlayBotGrid.h"

idCVar g_playBot( "g_playBot", "0", CVAR_GAME | CVAR_BOOL, "a bot plays the level instead of you, to find crashes and dead ends, see docs/PlaytestBot.md" );
idCVar g_playBotPatience( "g_playBotPatience", "150", CVAR_GAME | CVAR_FLOAT, "seconds of game time without any progress until the bot calls it a dead end", 10.0f, 3600.0f );
idCVar g_playBotFight( "g_playBotFight", "1", CVAR_GAME | CVAR_BOOL, "the bot shoots at monsters, 0 = it runs past them" );
idCVar g_playBotSave( "g_playBotSave", "60", CVAR_GAME | CVAR_FLOAT, "the bot saves the game this often, in seconds of game time, 0 = only at a dead end" );
idCVar g_playBotDebug( "g_playBotDebug", "0", CVAR_GAME | CVAR_BOOL, "prints everything the bot decides" );

extern const screenButtonsService_t *screenButtons;		// NULL with an engine that doesn't have it

static const int	NODES_PER_TIC = 400;
static const int	MAX_BUTTONS = 64;
static const int	MAX_CINEMATIC = 300;		// seconds, the longest of id's takes about three minutes
static const float	USE_DIST = 72.0f;			// idPlayer::UpdateFocus reaches 80
static const float	TOUCH_PUSH = 8.0f;			// how far from its place it goes on to reach a trigger
static const int	MAX_SLIPS = 10;				// how often one step of a puzzle is tried again
static const float	FIGHT_DIST = 1200.0f;

typedef enum {
	BOTGOAL_NONE,
	BOTGOAL_TOUCH,				// a trigger or an item
	BOTGOAL_SCREEN,
	BOTGOAL_TALK,
	BOTGOAL_HUNT,				// a monster, some doors open when it dies
	BOTGOAL_PLACE				// the next place on the route
} botGoalType_t;

typedef enum {
	BOTSTATE_CHOOSE,
	BOTSTATE_GO,
	BOTSTATE_USE,				// at the goal
	BOTSTATE_REST				// nothing to do right now
} botState_t;

// what the bot remembers of something it has tried
typedef struct botMemory_s {
	int								fought;			// milliseconds of shooting at it
	int								tries;
	int								nextTime;
	std::map<std::string, int>		pressed;		// buttons of a screen

									botMemory_s( void ) { tries = 0; nextTime = 0; fought = 0; }
} botMemory_t;

typedef struct botGoal_s {
	botGoalType_t					type;
	int								key;			// spawnId of the entity, or minus the number of the place
	idEntityPtr<idEntity>			ent;
	int								screen;			// renderEntity_t::gui
	idVec3							look;
	int								node;
	int								cost;
} botGoal_t;

typedef struct botStage_s {
	idStr							on;				// entity that opens this part of the route, may be empty
	std::vector<idVec3>				points;
} botStage_t;

// a button that has to be pressed at the right moment, or instead of another one
typedef struct {
	std::string						ent;
	std::string						button;
	float							hold;			// seconds
	float							wait;			// seconds until the next one
	std::string						mover;			// held down until this entity is at the place, "" = just the time
	int								axis;
	float							at;
	int								slips;			// how often it was pressed without getting there
} botPress_t;

class idPlayBotLocal {
public:
	void							Think( idPlayer *player );
	void							SessionCommand( const char *command );

private:
	idPlayer *						player;
	usercmd_t						cmd;
	idAngles						view;
	idPlayBotGrid					grid;
	botState_t						state;
	int								stateTime;		// when it began
	botGoal_t						goal;
	std::map<int, botMemory_t>		memory;
	std::map<std::string, int>		seen;			// for idea of what counts as progress
	int								lastTime;
	int								lastFrame;
	int								startTime;
	int								progressTime;
	int								mostReached;
	int								lostTime;		// since when the bot is at no place it knows, see Choose
	int								lostLast;
	int								trapped;		// how many times in a row there was nothing to do in a small part of the level
	bool							dropped;		// and it got there by falling, an airlock is no trap
	idVec3							wideOrigin;		// where it was before it fell into something
	idVec3							hopDir;			// the way down from something the bot stands on
	int								hopTime;		// until then
	int								numNew;			// buttons of the screen that were never pressed
	int								wideReached;	// places it could reach from there
	int								nextLogTime;
	int								nextSaveTime;
	int								numSaves;
	int								numFindings;

	// the way
	std::vector<int>				path;
	int								pathIndex;
	int								pathTime;		// when the last place on it was reached
	int								numDetours;		// had to choose another way without getting anywhere
	idVec3							detourOrigin;
	int								doorTime;
	int								jumpTime;
	int								airTime;
	idVec3							airOrigin;
	int								rideTime;		// when the lift below the player last made way
	int								moverTime;		// when the player last stood on something that moved
	int								helpTime;		// when the bot helps itself after a finding, 0 = no need. The savegame has to be written first
	bool							helpWay;		// open the way, or only put the player at helpPlace
	idVec3							helpPlace;
	idVec3							rideOrigin;
	int								safeTime;
	idVec3							safeOrigin;		// the last place the bot stood at, see Think
	idVec3							lastOrigin;

	// the route
	std::vector<botStage_t>			stages;
	std::vector<botPress_t>			presses;		// in the order they are needed, gone once done
	std::vector<botPress_t>			pressed;		// the ones done, to repeat a part of a puzzle that failed
	int								pressRetries;
	const botPress_t *				NextPress( idEntity *ent ) const;
	bool							RepeatPresses( const botPress_t &missing );
	float							MoverDist( const botPress_t &press ) const;
	botPress_t						pressing;		// the one that is being done
	float							moverSide;		// where the mover came from
	int								climbNode;		// the end of the ladder it is on
	float							climbLeft;		// and how far that was when it last got on
	idVec3							fallOrigin;		// put back here after the last fall
	int								numFalls;
	float							holdTime;
	float							waitTime;
	int								stage;
	int								point;
	bool							routeDone;

	// using a screen
	std::string						button;
	idVec3							aim;
	int								pressTime;
	int								digit;
	int								numPresses;
	int								changes;		// grid.NumChanges when the bot came to the screen
	int								doorState;		// grid.DoorState before the button
	int								focusTime;

	// fighting
	int								targetKey;
	int								targetTime;
	int								targetHealth;
	int								weaponTime;
	int								weaponSlot;

	// waiting
	int								cinematicTime;
	bool							cinematicReported;
	int								pdaTime;

	void							Reset( void );
	void							LoadRoute( void );
	void							Outfit( void );
	void							Log( const char *kind, const char *fmt, ... ) id_attribute((format(printf,3,4)));
	void							Finding( const char *kind, const char *text );
	void							SaveGame( const char *name );
	void							Progress( const char *what );
	void							SetState( botState_t newState );
	bool							Waiting( void );
	int								CurrentNode( void );
	bool							IsOnMover( void ) const;
	bool							IsStanding( void ) const;		// on ground that holds, not sliding down a slope
	bool							IsRiding( void ) const;

	void							Choose( void );
	void							Consider( botGoal_t &best, const botGoal_t &option, int extraCost );
	bool							FindTouch( idEntity *ent, botGoal_t &option );
	bool							FindScreen( idEntity *ent, int screen, botGoal_t &option );
	bool							FindTalk( idEntity *ent, botGoal_t &option );
	bool							FindPlace( const idVec3 &origin, botGoal_t &option );
	bool							NextPlace( idVec3 &origin ) const;
	void							NextPoint( void );
	void							SkipHoles( void );
	bool							FloorAt( idVec3 &origin ) const;
	void							Done( bool worked );

	void							Go( void );
	void							Follow( void );
	void							GiveUpWay( const char *why );
	void							Use( void );
	void							UseScreen( void );
	bool							FindPrey( idEntity *ent, botGoal_t &option );
	bool							IsEnemy( idEntity *ent ) const;
	void							Fight( idAI *prey );
	void							DeadEnd( void );
	void							OpenWay( void );
	void							MoveTo( const idVec3 &dir, bool run );
	void							MoveSlowly( const idVec3 &to );
	bool							Touching( idEntity *ent ) const;
	void							Hold( void );
	void							LookAt( const idVec3 &point );
	void							PutPlayer( const idVec3 &origin );
	int								WeaponSlot( const char *name ) const;

	static bool						ScreenPoint( idEntity *ent, int screen, float x, float y, idVec3 &point, idVec3 &normal );
	static int						Digit( const screenButton_t &button );
};

static idPlayBotLocal	playBot;

/*
===============================================================================

	idPlayBot

===============================================================================
*/

/*
================
idPlayBot::Think
================
*/
void idPlayBot::Think( idPlayer *player ) {
	if ( g_playBot.GetBool() && !gameLocal.isMultiplayer && player == gameLocal.GetLocalPlayer() ) {
		playBot.Think( player );
	}
}

/*
================
idPlayBot::SessionCommand
================
*/
void idPlayBot::SessionCommand( const char *command ) {
	if ( g_playBot.GetBool() && !gameLocal.isMultiplayer ) {
		playBot.SessionCommand( command );
	}
}

/*
================
idPlayBot::FocusedScreen
================
*/
idUserInterface *idPlayBot::FocusedScreen( const idPlayer *player ) {
	return player->focusUI;
}

/*
================
idPlayBot::FocusedCharacter
================
*/
idAI *idPlayBot::FocusedCharacter( const idPlayer *player ) {
	return player->focusCharacter;
}

/*
================
idPlayBot::MayShoot
================
*/
bool idPlayBot::MayShoot( const idPlayer *player ) {
	return player->weaponEnabled && !gameLocal.world->spawnArgs.GetBool( "no_Weapons" );
}

/*
===============================================================================

	Memory, messages

===============================================================================
*/

/*
================
idPlayBotLocal::Reset

	A level has started or a savegame was loaded
================
*/
void idPlayBotLocal::Reset( void ) {
	grid.Init();
	memory.clear();
	seen.clear();
	path.clear();
	pathIndex = 0;
	pathTime = gameLocal.time;
	numDetours = 0;
	detourOrigin.Zero();
	doorTime = 0;
	jumpTime = 0;
	airTime = 0;
	airOrigin.Zero();
	rideTime = 0;
	moverTime = -SEC2MS( 60.0f );
	helpTime = 0;
	helpWay = false;
	helpPlace.Zero();
	rideOrigin.Zero();
	safeTime = 0;
	safeOrigin = lastOrigin = player->GetPhysics()->GetOrigin();
	goal.type = BOTGOAL_NONE;
	startTime = gameLocal.time;
	progressTime = gameLocal.time;
	mostReached = 0;
	lostTime = lostLast = gameLocal.time;
	trapped = 0;
	dropped = false;
	wideOrigin.Zero();
	fallOrigin.Zero();
	numFalls = 0;
	climbNode = -1;
	climbLeft = 0.0f;
	wideReached = 0;
	hopDir.Zero();
	hopTime = 0;
	numNew = 0;
	nextLogTime = 0;
	nextSaveTime = gameLocal.time + SEC2MS( 10.0f );
	numSaves = 0;
	numFindings = 0;
	targetKey = 0;
	targetTime = 0;
	targetHealth = 0;
	weaponTime = 0;
	weaponSlot = 0;
	cinematicTime = 0;
	cinematicReported = false;
	pdaTime = 0;
	view = player->viewAngles;
	LoadRoute();
	SetState( BOTSTATE_CHOOSE );
	Log( "start", "\"map\":\"%s\",\"places\":%d,\"presses\":%d", gameLocal.GetMapName(), (int)stages.size(), (int)presses.size() );
}

/*
================
idPlayBotLocal::LoadRoute

	playbot/<level>.route holds places on the way to the exit, the bot goes for them before it tries anything else.
	Lines "stage" or "stage <entity>", each followed by lines "x y z". Without the file the bot looks around by itself.
	"press <entity> <button> <hold> <wait>" is for puzzles: these buttons of a screen in this order, seconds held down
	and until the next one. All other buttons of that screen are left alone. With "until <mover> <x|y|z> <value>" at the
	end the button is held, and pressed again if need be, until something it moves, such as a crane, has got there.
================
*/
void idPlayBotLocal::LoadRoute( void ) {
	stages.clear();
	presses.clear();
	pressed.clear();
	pressRetries = 0;
	stage = 0;
	point = 0;
	routeDone = true;
	idStr name = gameLocal.GetMapName();
	name.StripPath();
	name.StripFileExtension();
	name = va( "playbot/%s.route", name.c_str() );
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGCONCAT );
	if ( fileSystem->ReadFile( name, NULL ) <= 0 || !src.LoadFile( name ) ) {
		return;
	}
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( "stage" ) == 0 ) {
			botStage_t next;
			if ( src.ReadTokenOnLine( &token ) ) {
				next.on = token;
			}
			stages.push_back( next );
		} else if ( token.Icmp( "press" ) == 0 ) {
			botPress_t next;
			src.ReadToken( &token );
			next.ent = token.c_str();
			src.ReadToken( &token );
			next.button = token.c_str();
			next.hold = src.ParseFloat();
			next.wait = src.ParseFloat();
			next.axis = 0;
			next.at = 0.0f;
			next.slips = 0;
			if ( src.CheckTokenString( "until" ) ) {
				src.ReadToken( &token );
				next.mover = token.c_str();
				src.ReadToken( &token );
				next.axis = idMath::ClampInt( 0, 2, token[ 0 ] - 'x' );
				next.at = src.ParseFloat();
			}
			presses.push_back( next );
		} else if ( !stages.empty() ) {
			idVec3 origin;
			src.UnreadToken( &token );
			origin.x = src.ParseFloat();
			origin.y = src.ParseFloat();
			origin.z = src.ParseFloat();
			stages.back().points.push_back( origin );
		}
	}
	routeDone = stages.empty();
}

/*
================
idPlayBotLocal::NextPress

	The button of this screen that the route asks for next, or NULL
================
*/
const botPress_t *idPlayBotLocal::NextPress( idEntity *ent ) const {
	for ( size_t i = 0; i < presses.size(); i++ ) {
		if ( presses[ i ].ent == ent->GetName() ) {
			return &presses[ i ];
		}
	}
	return NULL;
}

/*
================
idPlayBotLocal::MoverDist

	How far the thing that this button moves still has to go, the sign says in which direction
================
*/
float idPlayBotLocal::MoverDist( const botPress_t &press ) const {
	idEntity *mover = gameLocal.FindEntity( press.mover.c_str() );
	return mover ? press.at - mover->GetPhysics()->GetOrigin()[ press.axis ] : 0.0f;
}

/*
================
idPlayBotLocal::Log

	One line of JSON, fmt holds the fields that belong to this kind of message
================
*/
void idPlayBotLocal::Log( const char *kind, const char *fmt, ... ) {
	char	text[ 2048 ];
	va_list	args;

	va_start( args, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, args );
	va_end( args );

	const idVec3 &origin = player->GetPhysics()->GetOrigin();
	gameLocal.Printf( "PLAYBOT {\"kind\":\"%s\",\"time\":%.1f,\"pos\":[%.0f,%.0f,%.0f],\"view\":[%.0f,%.0f]%s%s}\n", kind, MS2SEC( gameLocal.time - startTime ),
		origin.x, origin.y, origin.z + pm_normalviewheight.GetFloat(), player->viewAngles.pitch, player->viewAngles.yaw, text[ 0 ] ? "," : "", text );
}

/*
================
idPlayBotLocal::SaveGame
================
*/
void idPlayBotLocal::SaveGame( const char *name ) {
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "savegame %s\n", name ) );
}

/*
================
idPlayBotLocal::Finding

	Something the person has to look at. text is a complete sentence without quotes.
================
*/
void idPlayBotLocal::Finding( const char *kind, const char *text ) {
	idStr save = va( "playbot_finding%d", ++numFindings );
	SaveGame( save );
	Log( "finding", "\"what\":\"%s\",\"text\":\"%s\",\"save\":\"%s\"", kind, text, save.c_str() );
}

/*
================
idPlayBotLocal::Progress
================
*/
void idPlayBotLocal::Progress( const char *what ) {
	progressTime = gameLocal.time;
	if ( g_playBotDebug.GetBool() ) {
		Log( "progress", "\"what\":\"%s\"", what );
	}
}

/*
================
idPlayBotLocal::SetState
================
*/
void idPlayBotLocal::SetState( botState_t newState ) {
	state = newState;
	stateTime = gameLocal.time;
}

/*
================
idPlayBotLocal::SessionCommand
================
*/
void idPlayBotLocal::SessionCommand( const char *command ) {
	if ( lastTime == 0 ) {
		return;
	}
	if ( idStr::Icmpn( command, "map ", 4 ) == 0 || idStr::Icmpn( command, "devmap ", 7 ) == 0 || idStr::Icmp( command, "disconnect" ) == 0 ) {
		Log( "finished", "\"findings\":%d,\"next\":\"%s\"", numFindings, command );
	} else {
		Log( "left", "\"command\":\"%s\"", command );
	}
}

/*
===============================================================================

	Goals

===============================================================================
*/

/*
================
idPlayBotLocal::ScreenPoint

	Where a point of a screen is in the level. The reverse of idRenderWorldLocal::GuiTrace.
================
*/
bool idPlayBotLocal::ScreenPoint( idEntity *ent, int screen, float x, float y, idVec3 &point, idVec3 &normal ) {
	const renderEntity_t *renderEntity = ent->GetRenderEntity();
	if ( !renderEntity->hModel || renderEntity->callback || renderEntity->hModel->IsDynamicModel() != DM_STATIC ) {
		return false;
	}
	for ( int i = 0; i < renderEntity->hModel->NumSurfaces(); i++ ) {
		const modelSurface_t *surf = renderEntity->hModel->Surface( i );
		const srfTriangles_t *tri = surf->geometry;
		if ( !tri || !surf->shader || surf->shader->GetEntityGui() != screen + 1 ) {
			continue;
		}
		for ( int j = 0; j + 2 < tri->numIndexes; j += 3 ) {
			const idDrawVert &a = tri->verts[ tri->indexes[ j ] ];
			const idDrawVert &b = tri->verts[ tri->indexes[ j + 1 ] ];
			const idDrawVert &c = tri->verts[ tri->indexes[ j + 2 ] ];
			idVec2 ab = b.st - a.st;
			idVec2 ac = c.st - a.st;
			float area = ab.x * ac.y - ab.y * ac.x;
			if ( idMath::Fabs( area ) < 1e-8f ) {
				continue;
			}
			// the picture may be shifted by whole screens
			idVec2 middle = ( a.st + b.st + c.st ) / 3.0f;
			idVec2 to = idVec2( x + idMath::Floor( middle.x ), y + idMath::Floor( middle.y ) ) - a.st;
			float u = ( to.x * ac.y - to.y * ac.x ) / area;
			float v = ( ab.x * to.y - ab.y * to.x ) / area;
			// a flat screen can be measured with any of its triangles
			point = a.xyz + ( b.xyz - a.xyz ) * u + ( c.xyz - a.xyz ) * v;
			point = renderEntity->origin + point * renderEntity->axis;
			normal = ( c.xyz - a.xyz ).Cross( b.xyz - a.xyz );
			normal.Normalize();
			normal = normal * renderEntity->axis;
			return true;
		}
	}
	return false;
}

/*
================
idPlayBotLocal::Digit

	The digit that a button of a door's keypad enters, -1 = none
================
*/
int idPlayBotLocal::Digit( const screenButton_t &button ) {
	static const char *names[ 10 ] = { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine" };
	if ( button.text[ 0 ] >= '0' && button.text[ 0 ] <= '9' && !button.text[ 1 ] ) {
		return button.text[ 0 ] - '0';
	}
	for ( int i = 0; i < 10; i++ ) {
		if ( idStr::Icmp( button.name, names[ i ] ) == 0 ) {
			return i;
		}
	}
	return -1;
}

/*
================
idPlayBotLocal::FindTouch
================
*/
bool idPlayBotLocal::FindTouch( idEntity *ent, botGoal_t &option ) {
	std::vector<int> inside;
	idClipModel *clip = ent->GetPhysics()->GetClipModel();

	option.node = -1;
	grid.Inside( ent->GetPhysics()->GetAbsBounds(), inside );
	for ( size_t i = 0; i < inside.size(); i++ ) {
		if ( !grid.IsReached( inside[ i ] ) || ( option.node != -1 && grid.Node( inside[ i ] ).cost >= option.cost ) ) {
			continue;
		}
		// the bounds of a slanted trigger are larger than the trigger
		const botNode_t &node = grid.Node( inside[ i ] );
		if ( clip && !clip->IsRenderModel() ) {
			idClipModel box( idTraceModel( idPlayBotGrid::PlayerBounds( node.crouch ) ) );
			if ( !gameLocal.clip.ContentsModel( node.pos, &box, mat3_identity, -1, clip->Handle(), clip->GetOrigin(), clip->GetAxis() ) ) {
				continue;
			}
		}
		option.node = inside[ i ];
		option.cost = node.cost;
	}
	option.look = ent->GetPhysics()->GetAbsBounds().GetCenter();
	return option.node != -1;
}

/*
================
idPlayBotLocal::FindScreen
================
*/
bool idPlayBotLocal::FindScreen( idEntity *ent, int screen, botGoal_t &option ) {
	std::vector<int>	near_;
	idVec3				normal;
	trace_t				trace;

	option.node = -1;
	option.screen = screen;
	if ( !ScreenPoint( ent, screen, 0.5f, 0.5f, option.look, normal ) ) {
		return false;
	}
	grid.Inside( idBounds( option.look ).Expand( USE_DIST - 16.0f ), near_ );
	for ( size_t i = 0; i < near_.size(); i++ ) {
		const botNode_t &node = grid.Node( near_[ i ] );
		if ( !grid.IsReached( near_[ i ] ) ) {
			continue;
		}
		idVec3 eye = node.pos + idVec3( 0.0f, 0.0f, node.crouch ? pm_crouchviewheight.GetFloat() : pm_normalviewheight.GetFloat() );
		idVec3 to = option.look - eye;
		float dist = to.Normalize();
		float facing = -( to * normal );
		if ( dist > USE_DIST || facing < 0.35f ) {
			continue;
		}
		int cost = node.cost + (int)( ( 1.0f - facing ) * 100.0f );
		if ( option.node != -1 && cost >= option.cost ) {
			continue;
		}
		gameLocal.clip.TracePoint( trace, eye, option.look, MASK_SOLID, player );
		if ( trace.fraction < 1.0f && trace.c.entityNum != ent->entityNumber && ( trace.endpos - option.look ).Length() > 8.0f ) {
			continue;
		}
		option.node = near_[ i ];
		option.cost = cost;
	}
	return option.node != -1;
}

/*
================
idPlayBotLocal::FindTalk
================
*/
bool idPlayBotLocal::FindTalk( idEntity *ent, botGoal_t &option ) {
	std::vector<int>	near_;
	trace_t				trace;

	option.node = -1;
	option.look = static_cast<idAI *>( ent )->GetEyePosition();
	grid.Inside( idBounds( ent->GetPhysics()->GetOrigin() ).Expand( 80.0f ), near_ );
	for ( size_t i = 0; i < near_.size(); i++ ) {
		const botNode_t &node = grid.Node( near_[ i ] );
		if ( !grid.IsReached( near_[ i ] ) || node.crouch || ( option.node != -1 && node.cost >= option.cost ) || ( node.pos - ent->GetPhysics()->GetOrigin() ).Length() < 36.0f ) {
			continue;
		}
		// the same test as in idPlayer::UpdateFocus: one can talk through a window
		idVec3 eye = node.pos + idVec3( 0.0f, 0.0f, pm_normalviewheight.GetFloat() );
		idVec3 dir = option.look - eye;
		dir.Normalize();
		gameLocal.clip.TracePoint( trace, eye, eye + dir * 76.0f, MASK_SHOT_RENDERMODEL, player );
		idEntity *hit = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
		if ( hit && hit->IsType( idAFAttachment::Type ) ) {
			hit = static_cast<idAFAttachment *>( hit )->GetBody();
		}
		if ( hit == ent ) {
			option.node = near_[ i ];
			option.cost = node.cost;
		}
	}
	return option.node != -1;
}

/*
================
idPlayBotLocal::FindPrey
================
*/
bool idPlayBotLocal::FindPrey( idEntity *ent, botGoal_t &option ) {
	std::vector<int>	near_;
	trace_t				trace;

	option.node = -1;
	option.look = ent->GetPhysics()->GetAbsBounds().GetCenter();
	grid.Inside( ent->GetPhysics()->GetAbsBounds().Expand( 120.0f ), near_ );
	for ( size_t i = 0; i < near_.size(); i++ ) {
		const botNode_t &node = grid.Node( near_[ i ] );
		if ( !grid.IsReached( near_[ i ] ) || node.crouch || node.edge || ( option.node != -1 && node.cost >= option.cost ) ) {
			continue;
		}
		gameLocal.clip.TracePoint( trace, node.pos + idVec3( 0.0f, 0.0f, pm_normalviewheight.GetFloat() ), option.look, MASK_SHOT_BOUNDINGBOX, player );
		if ( trace.fraction == 1.0f || trace.c.entityNum == ent->entityNumber ) {
			option.node = near_[ i ];
			option.cost = node.cost;
		}
	}
	return option.node != -1;
}

/*
================
idPlayBotLocal::FindPlace
================
*/
bool idPlayBotLocal::FindPlace( const idVec3 &origin, botGoal_t &option ) {
	std::vector<int> inside;
	option.node = -1;
	option.look = origin;
	grid.Inside( idBounds( origin - idVec3( 40.0f, 40.0f, 72.0f ), origin + idVec3( 40.0f, 40.0f, 72.0f ) ), inside );
	for ( size_t i = 0; i < inside.size(); i++ ) {
		if ( grid.IsReached( inside[ i ] ) ) {
			int cost = grid.Node( inside[ i ] ).cost + (int)( grid.Node( inside[ i ] ).pos - origin ).Length();
			if ( option.node == -1 || cost < option.cost ) {
				option.node = inside[ i ];
				option.cost = cost;
			}
		}
	}
	return option.node != -1;
}

/*
================
idPlayBotLocal::NextPlace
================
*/
bool idPlayBotLocal::NextPlace( idVec3 &origin ) const {
	if ( routeDone ) {
		return false;
	}
	origin = stages[ stage ].points[ point ];
	return true;
}

/*
================
idPlayBotLocal::SkipHoles

	The routes were written down roughly, some of their places lie outside of the level
================
*/
void idPlayBotLocal::SkipHoles( void ) {
	idVec3	place;
	while ( NextPlace( place ) && !FloorAt( place ) ) {
		NextPoint();
	}
}

/*
================
idPlayBotLocal::FloorAt

	Moves a place of the route to the floor. Some are written down a little too low, below the floor.
================
*/
bool idPlayBotLocal::FloorAt( idVec3 &origin ) const {
	static const float	heights[] = { 0.0f, 24.0f, 48.0f, 72.0f };
	const idBounds		bounds = idPlayBotGrid::PlayerBounds( true );
	trace_t				trace;

	for ( int i = 0; i < 4; i++ ) {
		idVec3 from = origin + idVec3( 0.0f, 0.0f, heights[ i ] );
		if ( gameLocal.clip.Contents( from, NULL, mat3_identity, MASK_SOLID, player ) ) {
			continue;
		}
		gameLocal.clip.TraceBounds( trace, from, from - idVec3( 0.0f, 0.0f, 2048.0f ), bounds, MASK_SOLID, player );
		if ( trace.fraction > 0.0f && trace.fraction < 1.0f ) {
			origin = trace.endpos;
			return true;
		}
	}
	return false;
}

/*
================
idPlayBotLocal::NextPoint
================
*/
void idPlayBotLocal::NextPoint( void ) {
	if ( ++point < (int)stages[ stage ].points.size() ) {
		return;
	}
	point = 0;
	do {
		stage++;
	} while ( stage < (int)stages.size() && stages[ stage ].points.empty() );
	routeDone = stage >= (int)stages.size();
}

/*
================
idPlayBotLocal::Consider

	What was tried already comes back later, after everything else
================
*/
void idPlayBotLocal::Consider( botGoal_t &best, const botGoal_t &option, int extraCost ) {
	std::map<int, botMemory_t>::const_iterator known = memory.find( option.key );
	int cost = option.cost + extraCost;
	if ( known != memory.end() ) {
		if ( gameLocal.time < known->second.nextTime ) {
			return;
		}
		cost += known->second.tries * 5000;
	}
	if ( best.type == BOTGOAL_NONE || cost < best.cost ) {
		best = option;
		best.cost = cost;
	}
}

/*
================
idPlayBotLocal::Choose
================
*/
void idPlayBotLocal::Choose( void ) {
	int from = CurrentNode();
	if ( from == -1 ) {
		if ( gameLocal.time - lostLast > SEC2MS( 0.5f ) ) {
			lostTime = gameLocal.time;		// only just now
		}
		lostLast = gameLocal.time;
		if ( player->OnLadder() ) {
			view.pitch = 0.0f;
			cmd.forwardmove = -127;		// lets go
		} else if ( gameLocal.time - lostTime > SEC2MS( 10.0f ) && wideReached > 0 && !IsRiding() ) {
			// wedged between two things, with nothing under its feet
			Log( "note", "\"text\":\"wedged in, the player went back to %.0f %.0f %.0f\"", wideOrigin.x, wideOrigin.y, wideOrigin.z );
			lostTime = gameLocal.time;
			PutPlayer( wideOrigin );
		}
		return;
	}
	int numReached = grid.Search( from, false );
	const bool wedged = numReached <= 16;		// between two crates, say. Or in a small lift, so it gets more time
	if ( wedged && gameLocal.time - moverTime < SEC2MS( 5.0f ) ) {
		return;		// a lift that has just arrived opens its doors first, its buttons would only send it back
	}
	if ( numReached > mostReached + 20 ) {
		mostReached = numReached;
		trapped = 0;
		Progress( "more of the level can be reached" );
	}

	botGoal_t	best;
	botGoal_t	option;
	idVec3		origin;

	best.type = BOTGOAL_NONE;
	best.cost = 0;
	option.screen = 0;

	SkipHoles();
	if ( NextPlace( origin ) ) {
		option.type = BOTGOAL_PLACE;
		option.key = -1 - stage * 1000 - point;
		option.ent = NULL;
		if ( FindPlace( origin, option ) ) {
			Consider( best, option, -20000 );
		}
	}

	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		option.key = gameLocal.GetSpawnId( ent );
		option.ent = ent;

		if ( ent->IsType( idTrigger_Multi::Type ) || ( ent->IsType( idItem::Type ) && !ent->IsHidden() ) ) {
			if ( !( ent->GetPhysics()->GetContents() & CONTENTS_TRIGGER ) ) {
				continue;
			}
			int extraCost = 0;
			if ( ent->IsType( idItem::Type ) ) {
				// ammunition and health aren't worth a walk
				if ( !ent->spawnArgs.GetBool( "inv_carry" ) && !ent->spawnArgs.GetBool( "inv_objective" ) && !ent->IsType( idPDAItem::Type ) && !ent->IsType( idObjective::Type )
					&& idStr::FindText( ent->GetEntityDefName(), "key", false ) == -1 && !ent->targets.Num() && !ent->spawnArgs.MatchPrefix( "call" ) ) {
					continue;
				}
			} else {
				const char *required = ent->spawnArgs.GetString( "requires" );
				if ( ent->spawnArgs.GetBool( "noTouch" ) || ent->spawnArgs.GetBool( "noClient" ) || ( required[ 0 ] && !player->FindInventoryItem( required ) ) ) {
					continue;
				}
				if ( !ent->targets.Num() && !ent->spawnArgs.MatchPrefix( "call" ) ) {
					continue;		// does nothing
				}
			}
			option.type = BOTGOAL_TOUCH;
			if ( FindTouch( ent, option ) ) {
				Consider( best, option, extraCost );
			}
			continue;
		}

		if ( ent->IsHidden() ) {
			continue;
		}
		if ( ent->IsType( idAI::Type ) ) {
			if ( ent->health > 0 && static_cast<idAI *>( ent )->GetTalkState() == TALK_OK ) {
				option.type = BOTGOAL_TALK;
				if ( FindTalk( ent, option ) ) {
					Consider( best, option, 100 );
				}
			} else if ( IsEnemy( ent ) && g_playBotFight.GetBool() && idPlayBot::MayShoot( player ) ) {
				option.type = BOTGOAL_HUNT;
				if ( FindPrey( ent, option ) ) {
					Consider( best, option, ent->targets.Num() ? 500 : 4000 );
				}
			}
			continue;
		}
		const renderEntity_t *renderEntity = ent->GetRenderEntity();
		if ( !renderEntity || ent->spawnArgs.GetBool( "inv_item" ) || ent->IsType( idActor::Type ) || ent->IsType( idWeapon::Type ) ) {
			continue;
		}
		for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
			if ( renderEntity->gui[ i ] && renderEntity->gui[ 0 ] && renderEntity->gui[ 0 ]->IsInteractive() && renderEntity->gui[ i ]->IsInteractive() ) {
				// a door frame has one on each side
				option.type = BOTGOAL_SCREEN;
				option.key = gameLocal.GetSpawnId( ent ) ^ ( i << 29 );
				if ( FindScreen( ent, i, option ) ) {
					Consider( best, option, 200 );
				}
			}
		}
	}

	if ( ( ( !dropped && !wedged ) || numReached > wideReached / 4 * 3 ) && ( IsStanding() || wideReached == 0 ) ) {
		wideOrigin = player->GetPhysics()->GetOrigin();
		wideReached = numReached;
		trapped = 0;
		dropped = false;
	}
	if ( best.type == BOTGOAL_NONE ) {
		// down in a pit with no way out, which the player may never get into alive
		if ( ( dropped || wedged ) && ++trapped >= ( dropped ? 8 : 30 ) ) {
			Log( "note", "\"text\":\"no way leads out of here, the player went back to %.0f %.0f %.0f\"", wideOrigin.x, wideOrigin.y, wideOrigin.z );
			if ( !path.empty() ) {
				grid.Ban( path.back(), gameLocal.time + SEC2MS( 120.0f ) );
			}
			trapped = 0;
			PutPlayer( wideOrigin );
			return;
		}
		SetState( BOTSTATE_REST );		// the goal stays, see Hold
		return;
	}
	goal = best;
	grid.Path( goal.node, path );
	pathIndex = 0;
	climbNode = -1;
	pathTime = gameLocal.time;
	SetState( BOTSTATE_GO );
	if ( g_playBotDebug.GetBool() ) {
		Log( "goal", "\"type\":%d,\"name\":\"%s\",\"cost\":%d,\"reached\":%d,\"steps\":%d", goal.type, goal.ent.GetEntity() ? goal.ent.GetEntity()->GetName() : "", goal.cost, numReached, (int)path.size() );
	}
}

/*
================
idPlayBotLocal::Done

	The goal was reached, or can't be
================
*/
void idPlayBotLocal::Done( bool worked ) {
	botMemory_t &known = memory[ goal.key ];
	if ( worked ) {
		if ( known.tries == 0 ) {
			Progress( "something new was tried" );
		}
		numDetours = 0;
	}
	if ( goal.type == BOTGOAL_PLACE && worked ) {
		Log( "place", "\"stage\":%d,\"point\":%d", stage, point );
		NextPoint();
	}
	if ( worked && goal.type == BOTGOAL_SCREEN && numNew > 0 ) {
		known.nextTime = gameLocal.time + SEC2MS( 3.0f );		// a look at what the button did, then the next one
	} else {
		known.tries++;
		known.nextTime = gameLocal.time + SEC2MS( worked ? 30.0f : 15.0f );
	}
	numNew = 0;
	SetState( BOTSTATE_CHOOSE );
}

/*
===============================================================================

	Moving

===============================================================================
*/

/*
================
idPlayBotLocal::CurrentNode
================
*/
int idPlayBotLocal::CurrentNode( void ) {
	const idVec3 &origin = player->GetPhysics()->GetOrigin();
	int node = grid.Nearest( origin, 20.0f, 20.0f );
	if ( node == -1 && player->GetPhysics()->HasGroundContacts() && !IsRiding() ) {
		node = grid.Seed( origin );
	}
	return node;
}

/*
================
idPlayBotLocal::IsStanding

	A slope too steep to walk on touches the player as well, but whoever is put back there only slides down again.
================
*/
bool idPlayBotLocal::IsStanding( void ) const {
	const idPhysics *physics = player->GetPhysics();
	for ( int i = 0; i < physics->GetNumContacts(); i++ ) {
		if ( physics->GetContact( i ).normal * -physics->GetGravityNormal() > 0.7f ) {		// MIN_WALK_NORMAL
			return true;
		}
	}
	return false;
}

/*
================
idPlayBotLocal::IsOnMover
================
*/
bool idPlayBotLocal::IsOnMover( void ) const {
	idEntity *ground = static_cast<idPhysics_Player *>( player->GetPhysics() )->GetGroundEntity();
	return ground && !ground->IsType( idWorldspawn::Type ) && !idPlayBotGrid::IsPassable( ground ) && ground->GetPhysics()->GetLinearVelocity().LengthSqr() > 1.0f;
}

/*
================
idPlayBotLocal::IsRiding

	Not if the lift has jammed, with the player between it and the ceiling for example
================
*/
bool idPlayBotLocal::IsRiding( void ) const {
	return IsOnMover() && gameLocal.time - rideTime < SEC2MS( 1.5f );
}

/*
================
idPlayBotLocal::MoveTo

	Moves without turning, so the bot can shoot at something else meanwhile
================
*/
void idPlayBotLocal::MoveTo( const idVec3 &dir, bool run ) {
	idVec3 flat( dir.x, dir.y, 0.0f );
	if ( flat.Normalize() < 0.01f ) {
		return;
	}
	idVec3 forward = idAngles( 0.0f, view.yaw, 0.0f ).ToForward();
	idVec3 right( forward.y, -forward.x, 0.0f );
	cmd.forwardmove = idMath::ClampChar( (int)( 127.0f * ( flat * forward ) ) );
	cmd.rightmove = idMath::ClampChar( (int)( 127.0f * ( flat * right ) ) );
	if ( run ) {
		cmd.buttons |= BUTTON_RUN;
	}
}

/*
================
idPlayBotLocal::MoveSlowly

	The nearer the slower, to stop right there
================
*/
void idPlayBotLocal::MoveSlowly( const idVec3 &to ) {
	float slow = idMath::ClampFloat( 0.15f, 1.0f, to.ToVec2().Length() / 16.0f );
	MoveTo( to, false );
	cmd.forwardmove = (signed char)( cmd.forwardmove * slow );
	cmd.rightmove = (signed char)( cmd.rightmove * slow );
}

/*
================
idPlayBotLocal::Touching

	The same test as in idEntity::TouchTriggers.
================
*/
bool idPlayBotLocal::Touching( idEntity *ent ) const {
	const idClipModel *clip = ent->GetPhysics()->GetClipModel();
	return clip != NULL && player->GetPhysics()->ClipContents( clip ) != 0;
}

/*
================
idPlayBotLocal::Hold

	Stays exactly at the goal. Some triggers are no larger than a footprint, and may only start to work later.
================
*/
void idPlayBotLocal::Hold( void ) {
	if ( goal.type == BOTGOAL_NONE || grid.Node( goal.node ).dead || !player->GetPhysics()->HasGroundContacts() ) {
		return;
	}
	idVec3 to = grid.Node( goal.node ).pos - player->GetPhysics()->GetOrigin();
	float dist = to.ToVec2().Length();
	if ( dist < 48.0f && idMath::Fabs( to.z ) < 24.0f ) {
		idEntity *ent = goal.type == BOTGOAL_TOUCH ? goal.ent.GetEntity() : NULL;
		if ( ent != NULL && dist <= TOUCH_PUSH && ( ent->GetPhysics()->GetContents() & CONTENTS_TRIGGER ) ) {
			// the place may touch the trigger by a hair only, then one unit beside it isn't enough
			if ( !Touching( ent ) ) {
				MoveSlowly( ent->GetPhysics()->GetAbsBounds().GetCenter() - player->GetPhysics()->GetOrigin() );
			}
		} else if ( dist > 1.0f ) {
			MoveSlowly( to );
		}
	}
	if ( grid.Node( goal.node ).crouch ) {
		cmd.upmove = -127;
	}
}

/*
================
idPlayBotLocal::LookAt
================
*/
void idPlayBotLocal::LookAt( const idVec3 &point ) {
	idVec3 dir = point - player->GetEyePosition();
	if ( dir.Normalize() > 0.01f ) {
		view = dir.ToAngles().Normalize180();
		view.roll = 0.0f;
	}
}

/*
================
idPlayBotLocal::GiveUpWay
================
*/
void idPlayBotLocal::GiveUpWay( const char *why ) {
	int next = path[ Min( pathIndex, (int)path.size() - 1 ) ];
	const idVec3 &origin = player->GetPhysics()->GetOrigin();

	if ( g_playBotDebug.GetBool() ) {
		const idVec3 &to = grid.Node( next ).pos;
		trace_t trace;
		idVec3 dir( to.x - origin.x, to.y - origin.y, 0.0f );
		dir.Normalize();
		gameLocal.clip.TraceBounds( trace, origin + idVec3( 0.0f, 0.0f, 1.0f ), origin + idVec3( 0.0f, 0.0f, 1.0f ) + dir * 16.0f, idPlayBotGrid::PlayerBounds( false ), MASK_PLAYERSOLID, player );
		idEntity *wall = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
		idEntity *ground = static_cast<idPhysics_Player *>( player->GetPhysics() )->GetGroundEntity();
		Log( "detour", "\"why\":\"%s\",\"to\":[%.0f,%.0f,%.0f],\"move\":%d,\"on\":\"%s\",\"at\":\"%s\"", why, to.x, to.y, to.z, grid.Node( next ).parentMove, ground ? ground->GetName() : "", wall ? wall->GetName() : "" );
	}
	grid.Ban( next, gameLocal.time + SEC2MS( 20.0f ) );
	if ( ( origin - detourOrigin ).LengthSqr() > Square( 40.0f ) ) {
		detourOrigin = origin;
		numDetours = 0;
	}
	if ( ++numDetours == 10 ) {
		// not the bot's fault if the player is inside something
		trace_t solid;
		gameLocal.clip.Translation( solid, origin, origin, player->GetPhysics()->GetClipModel(), player->GetPhysics()->GetClipModel()->GetAxis(), MASK_PLAYERSOLID, player );
		idEntity *inside = solid.fraction < 1.0f ? gameLocal.entities[ solid.c.entityNum ] : NULL;
		if ( inside ) {
			Finding( "stuck", va( "The player is wedged into %s and can't move any more.", inside->GetName() ) );
		} else {
			Finding( "stuck", "The player can hardly move here any more." );
		}
		numDetours = 0;
		// a place nearby that is free
		int free_ = grid.Nearest( origin + idVec3( gameLocal.random.CRandomFloat() * 48.0f, gameLocal.random.CRandomFloat() * 48.0f, 0.0f ), 96.0f, 40.0f );
		if ( free_ != -1 ) {
			helpTime = gameLocal.time + SEC2MS( 0.5f );
			helpWay = false;
			helpPlace = grid.Node( free_ ).pos;
		}
	}
	// standing on a chair or a corpse, whose place on the floor it can't get to: jump off
	idEntity *under = static_cast<idPhysics_Player *>( player->GetPhysics() )->GetGroundEntity();
	if ( under && !under->IsType( idWorldspawn::Type ) && idPlayBotGrid::IsPassable( under ) ) {
		hopTime = gameLocal.time + SEC2MS( 0.8f );
		hopDir = idAngles( 0.0f, gameLocal.random.RandomFloat() * 360.0f, 0.0f ).ToForward();
	}
	SetState( BOTSTATE_CHOOSE );
}

/*
================
idPlayBotLocal::Follow

	Walks along the path, one place after the other
================
*/
void idPlayBotLocal::Follow( void ) {
	const idVec3 &	origin = player->GetPhysics()->GetOrigin();
	bool			onGround = player->GetPhysics()->HasGroundContacts();

	if ( gameLocal.time < hopTime ) {
		MoveTo( hopDir, true );
		cmd.upmove = 127;
		pathTime = gameLocal.time;
		return;
	}

	// the nearest of the next places counts, so being pushed along doesn't make the bot turn round
	for ( int i = Min( pathIndex + 3, (int)path.size() - 1 ); i >= pathIndex; i-- ) {
		idVec3 to = grid.Node( path[ i ] ).pos - origin;
		if ( to.ToVec2().LengthSqr() < Square( grid.Node( path[ i ] ).edge ? 5.0f : 9.0f ) && idMath::Fabs( to.z ) < 20.0f ) {
			pathIndex = i + 1;
			pathTime = gameLocal.time;
			break;
		}
	}
	if ( pathIndex >= (int)path.size() ) {
		return;
	}

	const botNode_t &	node = grid.Node( path[ pathIndex ] );
	idVec3				to = node.pos - origin;
	botMove_t			move = pathIndex > 0 ? node.parentMove : BOTMOVE_WALK;
	int					waited = gameLocal.time - pathTime;

	if ( node.dead ) {
		SetState( BOTSTATE_CHOOSE );
		return;
	}

	// a closed door ahead opens when the player comes near
	for ( int i = Max( pathIndex, 1 ); i < Min( pathIndex + 3, (int)path.size() ); i++ ) {
		if ( grid.IsDoorShut( path[ i ] ) ) {
			if ( grid.IsDoorLocked( path[ i ] ) ) {
				SetState( BOTSTATE_CHOOSE );
				return;
			}
			if ( doorTime == 0 ) {
				doorTime = gameLocal.time;
			}
			if ( gameLocal.time - doorTime > SEC2MS( 8.0f ) ) {
				idEntity *door = grid.DoorAt( path[ i ] );
				doorTime = 0;
				std::string id = std::string( "door " ) + door->GetName();
				if ( ++seen[ id ] == 3 ) {
					Finding( "door", va( "The door %s isn't locked, but doesn't open.", door->GetName() ) );
				}
				GiveUpWay( "door" );
				return;
			}
			if ( waited > SEC2MS( 0.5f ) ) {
				pathTime = gameLocal.time - SEC2MS( 0.5f );		// waiting for a door isn't being stuck
			}
			break;
		}
		if ( i == pathIndex + 2 || i == (int)path.size() - 1 ) {
			doorTime = 0;
		}
	}

	// run where the way is straight and nothing needs care
	bool run = false;
	if ( pathIndex + 4 < (int)path.size() ) {
		idVec3 ahead = grid.Node( path[ pathIndex + 4 ] ).pos - origin;
		idVec3 flat( to.x, to.y, 0.0f );
		ahead.z = 0.0f;
		ahead.Normalize();
		flat.Normalize();
		run = ahead * flat > 0.9f;
		for ( int i = pathIndex; i < pathIndex + 4; i++ ) {
			run = run && !grid.Node( path[ i ] ).edge;
		}
	}

	view.pitch = 0.0f;
	if ( to.ToVec2().LengthSqr() > Square( 4.0f ) ) {
		view.yaw = to.ToYaw();
	}

	switch ( move ) {
		case BOTMOVE_LADDER: {
			// aside until it stands right in front of the ladder, the hole above may be no wider than the player
			const idVec3 &foot = grid.Node( path[ pathIndex - 1 ] ).foot;
			idVec3 up( node.pos.x - foot.x, node.pos.y - foot.y, 0.0f );
			idVec3 aside( foot.x - origin.x, foot.y - origin.y, 0.0f );
			up.Normalize();
			aside -= up * ( aside * up );
			view.pitch = -45.0f;
			view.yaw = up.ToYaw();
			if ( idMath::Fabs( to.z ) < climbLeft - 8.0f || climbNode != path[ pathIndex ] ) {
				climbNode = path[ pathIndex ];		// getting on, some ladders take 20 seconds
				climbLeft = idMath::Fabs( to.z );
				pathTime = gameLocal.time;
				waited = 0;
			}
			// hanging on the ladder it can't always get there exactly, so it is content with less after a while
			const float exact = waited < SEC2MS( 1.5f ) ? 0.25f : waited < SEC2MS( 3.0f ) ? 2.0f : 8.0f;
			waited -= SEC2MS( 4.0f );
			if ( to.z > 0.0f && aside.LengthSqr() > Square( exact ) ) {
				MoveSlowly( aside );
			} else {
				MoveTo( to.z > 0.0f ? up : to, false );
			}
			break;
		}
		case BOTMOVE_JUMP:
		case BOTMOVE_GAP: {
			if ( onGround && gameLocal.time - jumpTime > 300 ) {
				cmd.upmove = 127;
				jumpTime = gameLocal.time;
			} else if ( !onGround ) {
				cmd.upmove = 127;
			}
			waited -= SEC2MS( 1.5f );
			MoveTo( to, true );
			break;
		}
		case BOTMOVE_DROP: {
			waited -= SEC2MS( 2.0f );
			MoveTo( to, false );
			break;
		}
		default: {
			// pressed against the corner of a narrow opening
			if ( waited > SEC2MS( 0.4f ) && idMath::Fabs( to.x ) > 0.1f && idMath::Fabs( to.y ) > 0.1f && ( waited / 400 ) % 2 ) {
				if ( idMath::Fabs( to.x ) < idMath::Fabs( to.y ) ) {
					MoveSlowly( idVec3( to.x, 0.0f, 0.0f ) );
				} else {
					MoveSlowly( idVec3( 0.0f, to.y, 0.0f ) );
				}
				break;
			}
			MoveTo( to, run );
			if ( node.edge ) {
				cmd.forwardmove = (signed char)( cmd.forwardmove * 0.6f );
				cmd.rightmove = (signed char)( cmd.rightmove * 0.6f );
			}
			break;
		}
	}
	if ( node.crouch || ( pathIndex > 0 && grid.Node( path[ pathIndex - 1 ] ).crouch ) ) {
		// into a vent above the floor: up first, then crouch in the air
		if ( move != BOTMOVE_JUMP || !onGround ) {
			cmd.upmove = -127;
		}
	}

	if ( waited > SEC2MS( 3.0f ) ) {
		GiveUpWay( "stuck" );
	} else if ( waited > SEC2MS( 1.0f ) && onGround && move == BOTMOVE_WALK && !node.crouch && ( waited / 400 ) % 2 == 0 ) {
		cmd.upmove = 127;
	}
}

/*
================
idPlayBotLocal::Go
================
*/
void idPlayBotLocal::Go( void ) {
	idEntity *ent = goal.ent.GetEntity();
	if ( player->OnLadder() && pathIndex < (int)path.size() ) {
		Follow();		// up to the end first, there is nowhere to go from the middle of a ladder
		return;
	}
	if ( goal.type != BOTGOAL_PLACE && ( !ent || ( goal.type != BOTGOAL_TOUCH && ent->IsHidden() ) ) ) {
		Done( true );		// it is gone, a trigger that works once removes itself
		return;
	}
	if ( goal.type == BOTGOAL_TOUCH && !( ent->GetPhysics()->GetContents() & CONTENTS_TRIGGER ) ) {
		Done( true );
		return;
	}
	Follow();
	if ( state == BOTSTATE_GO && pathIndex >= (int)path.size() ) {
		button.clear();
		pressTime = 0;
		digit = 0;
		numPresses = 0;
		focusTime = gameLocal.time;
		changes = grid.NumChanges();
		SetState( BOTSTATE_USE );
	}
}

/*
================
idPlayBotLocal::Use
================
*/
void idPlayBotLocal::Use( void ) {
	int time = gameLocal.time - stateTime;
	idEntity *ent = goal.ent.GetEntity();

	if ( goal.type == BOTGOAL_PLACE ) {
		Done( true );
		return;
	}
	if ( !ent ) {
		Done( true );
		return;
	}
	// MoveTo follows the view, so the view has to be known first
	switch ( goal.type ) {
		case BOTGOAL_TOUCH: {
			// some triggers want the player to look in their direction
			view = idAngles( 0.0f, ent->GetPhysics()->GetAxis()[ 0 ].ToYaw(), 0.0f );
			if ( time > SEC2MS( Touching( ent ) ? 1.0f : 3.0f ) ) {
				Done( true );
			}
			break;
		}
		case BOTGOAL_TALK: {
			idAI *talker = static_cast<idAI *>( ent );
			LookAt( talker->GetEyePosition() - idVec3( 0.0f, 0.0f, ( time / 500 ) % 4 * 6.0f ) );
			if ( idPlayBot::FocusedCharacter( player ) == talker ) {
				if ( time % 400 < 100 ) {
					cmd.buttons |= BUTTON_ATTACK;
				}
			}
			if ( talker->GetTalkState() != TALK_OK && time > 200 ) {
				if ( memory[ goal.key ].tries == 0 && g_playBotDebug.GetBool() ) {
					Log( "talk", "\"name\":\"%s\"", talker->GetName() );
				}
				Done( true );
			} else if ( time > SEC2MS( 4.0f ) ) {
				Done( false );
			}
			break;
		}
		case BOTGOAL_HUNT: {
			if ( ent->health <= 0 || ent->IsHidden() ) {
				Done( true );
			} else if ( time > SEC2MS( 12.0f ) ) {
				Done( false );
			} else {
				Fight( static_cast<idAI *>( ent ) );
			}
			break;
		}
		case BOTGOAL_SCREEN: {
			UseScreen();
			break;
		}
		default: {
			Done( true );
			break;
		}
	}
}

/*
================
idPlayBotLocal::RepeatPresses

	The button that comes next isn't there, so a step before it failed: the crane missed the barrel. Does everything
	since the last time that button was pressed again.
================
*/
bool idPlayBotLocal::RepeatPresses( const botPress_t &missing ) {
	const botPress_t	wanted = missing;		// presses may move in memory
	size_t				first = pressed.size();

	while ( first > 0 && pressed[ first - 1 ].ent == wanted.ent && pressed[ first - 1 ].button != wanted.button ) {
		first--;
	}
	if ( first == pressed.size() || pressRetries >= 3 ) {
		return false;
	}
	pressRetries++;
	presses.insert( presses.begin(), pressed.begin() + first, pressed.end() );
	pressed.resize( first );
	return true;
}

/*
================
idPlayBotLocal::UseScreen

	Presses the buttons one after the other. When one of them sets something in motion the bot looks at the level
	again first, because the next button may undo it.
================
*/
void idPlayBotLocal::UseScreen( void ) {
	idEntity *			ent = goal.ent.GetEntity();
	idUserInterface *	screen = ent->GetRenderEntity()->gui[ goal.screen ];
	botMemory_t &		known = memory[ goal.key ];
	idVec3				normal;

	if ( pressTime == 0 ) {
		// not at a button yet
		LookAt( button.empty() ? goal.look : aim );
		if ( idPlayBot::FocusedScreen( player ) != screen ) {
			if ( gameLocal.time - focusTime > SEC2MS( 4.0f ) ) {
				if ( g_playBotDebug.GetBool() ) {
					Log( "unfocused", "\"name\":\"%s\"", ent->GetName() );
				}
				Done( numPresses > 0 );
			}
			return;
		}
		if ( gameLocal.time - focusTime < SEC2MS( 0.4f ) ) {
			return;
		}

		screenButton_t	buttons[ MAX_BUTTONS ];
		int				numButtons = screenButtons ? screenButtons->GetButtons( screen, buttons, MAX_BUTTONS ) : 0;
		const char *	code = digit < 3 ? ent->spawnArgs.GetString( va( "gui_parm%d", digit + 1 ) ) : "";
		bool			hasCode = code[ 0 ] >= '0' && code[ 0 ] <= '9' && !code[ 1 ];
		int				best = -1;
		int				bestCount = 0;

		numNew = 0;
		const botPress_t *next = NextPress( ent );
		holdTime = 0.1f;
		waitTime = 1.5f;
		for ( int i = 0; i < numButtons; i++ ) {
			if ( next ) {
				if ( idStr::Icmp( next->button.c_str(), buttons[ i ].name ) == 0 ) {
					best = i;
					holdTime = next->hold;
					waitTime = next->wait;
					break;
				}
				continue;
			}
			int value = Digit( buttons[ i ] );
			if ( value != -1 ) {
				if ( hasCode && value == code[ 0 ] - '0' ) {
					best = i;
					bestCount = -1;
					break;
				}
				continue;
			}
			int count = known.pressed.count( buttons[ i ].name ) ? known.pressed[ buttons[ i ].name ] : 0;
			numNew += count == 0;
			if ( count <= known.tries && ( best == -1 || count < bestCount ) ) {
				best = i;
				bestCount = count;
			}
		}
		if ( best == -1 && ( numPresses == 0 || next ) && gameLocal.time - focusTime < SEC2MS( 3.0f ) ) {
			return;		// many screens start with a short animation
		}
		if ( best == -1 && next && RepeatPresses( *next ) ) {
			focusTime = gameLocal.time;
			return;
		}
		if ( best == -1 || ( numPresses >= 14 && !next ) || !ScreenPoint( ent, goal.screen, buttons[ best ].x, buttons[ best ].y, aim, normal ) ) {
			Done( true );
			return;
		}
		button = buttons[ best ].name;
		if ( bestCount == -1 ) {
			digit++;
		} else {
			known.pressed[ button ]++;
			numNew -= bestCount == 0;
		}
		if ( next ) {
			numNew = 0;
			pressing = *next;
			moverSide = MoverDist( pressing );
			pressed.push_back( pressing );
			presses.erase( presses.begin() + ( next - &presses[ 0 ] ) );
			Progress( "a step of a puzzle" );
		}
		pressTime = gameLocal.time;
		doorState = grid.DoorState();
		if ( g_playBotDebug.GetBool() ) {
			Log( "press", "\"name\":\"%s\",\"button\":\"%s\",\"text\":\"%s\",\"of\":%d", ent->GetName(), buttons[ best ].name, buttons[ best ].text, numButtons );
		}
	}

	LookAt( aim );
	int time = gameLocal.time - pressTime;
	if ( time > 150 && time <= 150 + SEC2MS( holdTime ) ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	if ( NextPress( ent ) || waitTime > 1.5f ) {
		if ( !pressing.mover.empty() ) {
			float dist = MoverDist( pressing );
			if ( time > 150 && dist * moverSide <= 0.0f ) {
				cmd.buttons &= ~BUTTON_ATTACK;		// there
			} else if ( time > 150 + SEC2MS( holdTime + waitTime ) && idMath::Fabs( dist ) > 2.0f && pressing.slips < MAX_SLIPS ) {
				pressing.slips++;
				presses.insert( presses.begin(), pressing );		// slipped off the button
				pressed.pop_back();
			}
		}
		// a puzzle, the next button whatever this one did
		if ( time > 150 + SEC2MS( holdTime + waitTime ) ) {
			numPresses++;
			pressTime = 0;
			focusTime = gameLocal.time - SEC2MS( 0.4f );
			if ( !NextPress( ent ) ) {
				Done( true );
			}
		}
		return;
	}
	// a digit works at once, anything else gets time to show an effect
	bool isDigit = digit > 0 && digit < 3;
	// a lift shuts its doors first, whoever walks out now misses it
	if ( ent->IsType( idElevator::Type ) && ent->GetPhysics()->GetAbsBounds().ContainsPoint( player->GetPhysics()->GetOrigin() + idVec3( 0.0f, 0.0f, 8.0f ) ) && time > 600 ) {
		if ( time > SEC2MS( 5.0f ) ) {
			numPresses++;		// that button was for the floor it is on already, or for its doors
			pressTime = 0;
			focusTime = gameLocal.time - SEC2MS( 0.4f );
		}
		return;
	}
	// this button only brought up the keys for the code, a door that moves just now has nothing to do with it
	const char *code = digit < 3 ? ent->spawnArgs.GetString( va( "gui_parm%d", digit + 1 ) ) : "";
	bool needsCode = code[ 0 ] >= '0' && code[ 0 ] <= '9' && !code[ 1 ];
	if ( !isDigit && !needsCode && time > 600 && grid.DoorState() != doorState ) {
		Done( true );		// at once, some doors close again soon
		return;
	}
	if ( time > ( isDigit ? 400 : 1500 ) ) {
		numPresses++;
		pressTime = 0;
		focusTime = gameLocal.time - SEC2MS( 0.4f );
		if ( !isDigit && !needsCode && ( IsRiding() || changes != grid.NumChanges() || digit == 3 ) ) {
			Done( true );
		}
	}
}

/*
===============================================================================

	Fighting

===============================================================================
*/

/*
================
idPlayBotLocal::WeaponSlot
================
*/
int idPlayBotLocal::WeaponSlot( const char *name ) const {
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( idStr::Icmp( player->spawnArgs.GetString( va( "def_weapon%d", i ) ), name ) == 0 ) {
			return i;
		}
	}
	return -1;
}

/*
================
idPlayBotLocal::Outfit

	The bot can't be killed and doesn't run out of ammunition: it looks for faults in the level, not for a challenge.
	Weapons are handed out only where the level allows any.
================
*/
void idPlayBotLocal::Outfit( void ) {
	static const char *weapons[] = { "weapon_pistol", "weapon_shotgun", "weapon_machinegun", "weapon_chaingun", "weapon_plasmagun", "weapon_rocketlauncher", "weapon_flashlight" };
	player->godmode = true;
	if ( !g_playBotFight.GetBool() || !idPlayBot::MayShoot( player ) ) {
		return;
	}
	for ( size_t i = 0; i < sizeof( weapons ) / sizeof( weapons[ 0 ] ); i++ ) {
		int slot = WeaponSlot( weapons[ i ] );
		if ( slot != -1 ) {
			player->inventory.weapons |= 1 << slot;
		}
	}
	for ( int i = 0; i < AMMO_NUMTYPES; i++ ) {
		player->inventory.ammo[ i ] = player->inventory.MaxAmmoForAmmoClass( player, idWeapon::GetAmmoNameForNum( (ammo_t)i ) );
	}
}

/*
================
idPlayBotLocal::IsEnemy

	The people of scripted scenes don't count before they attack, even when they are possessed: a scene may wait for them
================
*/
bool idPlayBotLocal::IsEnemy( idEntity *ent ) const {
	if ( !ent->IsType( idAI::Type ) || ent->health <= 0 || ent->IsHidden() || !ent->fl.takedamage ) {
		return false;
	}
	const idAI *ai = static_cast<const idAI *>( ent );
	return ai->team != player->team && ai->GetTalkState() == TALK_NEVER && ( ai->GetEnemy() == player || idStr::Icmpn( ent->spawnArgs.GetString( "classname" ), "monster_", 8 ) == 0 );
}

/*
================
idPlayBotLocal::Fight

	Shoots at the prey, or at the nearest monster in sight if there is none
================
*/
void idPlayBotLocal::Fight( idAI *prey ) {
	static const char *turns[] = { "weapon_shotgun", "weapon_machinegun", "weapon_plasmagun", "weapon_pistol", "weapon_chaingun", "weapon_rocketlauncher" };
	const idVec3	eye = player->GetEyePosition();
	idAI *			target = NULL;
	idVec3			aimPoint;
	float			bestDist = FIGHT_DIST;
	trace_t			trace;

	if ( !g_playBotFight.GetBool() || !idPlayBot::MayShoot( player ) ) {
		return;
	}
	for ( idEntity *ent = prey ? prey : gameLocal.activeEntities.Next(); ent != NULL; ent = prey ? NULL : ent->activeNode.Next() ) {
		if ( !IsEnemy( ent ) ) {
			continue;
		}
		idAI *ai = static_cast<idAI *>( ent );
		std::map<int, botMemory_t>::const_iterator known = memory.find( gameLocal.GetSpawnId( ai ) );
		if ( known != memory.end() && gameLocal.time < known->second.nextTime ) {
			continue;		// shooting at it did nothing
		}
		idVec3 middle = ai->GetPhysics()->GetAbsBounds().GetCenter();
		float dist = ( middle - eye ).Length();
		if ( dist >= bestDist ) {
			continue;
		}
		gameLocal.clip.TracePoint( trace, eye, middle, MASK_SHOT_BOUNDINGBOX, player );
		if ( trace.fraction == 1.0f || trace.c.entityNum == ai->entityNumber ) {
			target = ai;
			aimPoint = middle;
			bestDist = dist;
		}
	}
	if ( !target ) {
		targetKey = 0;
		return;
	}

	int key = gameLocal.GetSpawnId( target );
	if ( key != targetKey || target->health != targetHealth ) {
		targetKey = key;
		targetTime = gameLocal.time;
		targetHealth = target->health;
	} else if ( gameLocal.time - targetTime > SEC2MS( 10.0f ) ) {
		memory[ key ].nextTime = gameLocal.time + SEC2MS( 30.0f );
	}

	// It looks for faults in the level and isn't a good shot, so no monster may hold it up for long. A monster that dies
	// this way still opens the door that waits for its death.
	botMemory_t &known = memory[ key ];
	int before = known.fought / 500;
	known.fought += gameLocal.time - gameLocal.previousTime;
	if ( known.fought > SEC2MS( 5.0f ) && known.fought / 500 != before ) {
		idVec3 dir = aimPoint - eye;
		dir.Normalize();
		target->Damage( player, player, dir, "damage_rocketDirect", 1.0f, INVALID_JOINT );
	}

	// every weapon gets its turn, a rocket only from a distance
	if ( gameLocal.time > weaponTime || ( bestDist < 200.0f && idStr::Icmp( turns[ weaponSlot ], "weapon_rocketlauncher" ) == 0 ) ) {
		weaponTime = gameLocal.time + SEC2MS( 8.0f );
		weaponSlot = ( weaponSlot + 1 ) % ( sizeof( turns ) / sizeof( turns[ 0 ] ) );
		player->SelectWeapon( WeaponSlot( turns[ weaponSlot ] ), false );
	}

	// the movement keys follow the view
	idVec3 forward = idAngles( 0.0f, view.yaw, 0.0f ).ToForward();
	idVec3 move = forward * cmd.forwardmove + idVec3( forward.y, -forward.x, 0.0f ) * cmd.rightmove;
	bool run = ( cmd.buttons & BUTTON_RUN ) != 0;
	cmd.forwardmove = cmd.rightmove = 0;
	LookAt( aimPoint );
	MoveTo( move, run );
	if ( gameLocal.time % 1200 < 1000 ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
}

/*
===============================================================================

	Dead ends

===============================================================================
*/

/*
================
idPlayBotLocal::PutPlayer
================
*/
void idPlayBotLocal::PutPlayer( const idVec3 &origin ) {
	player->Teleport( origin + idVec3( 0.0f, 0.0f, 2.0f ), idAngles( 0.0f, player->viewAngles.yaw, 0.0f ), NULL );
	view = player->viewAngles;
	safeOrigin = lastOrigin = origin;
	pathTime = gameLocal.time;
	airTime = gameLocal.time;
	goal.type = BOTGOAL_NONE;
	SetState( BOTSTATE_CHOOSE );
}

/*
================
idPlayBotLocal::DeadEnd
================
*/
void idPlayBotLocal::DeadEnd( void ) {
	idVec3	place;
	idStr	text = "The bot has tried everything in reach and can't get any further.";
	idStr	doors;
	int		from = CurrentNode();

	if ( from != -1 && NextPlace( place ) ) {
		botGoal_t option;
		text += va( " The next place on the way is %.0f %.0f %.0f.", place.x, place.y, place.z );
		grid.Search( from, true );
		if ( FindPlace( place, option ) ) {
			std::vector<int> way;
			grid.Path( option.node, way );
			for ( size_t i = 0; i < way.size(); i++ ) {
				if ( grid.Node( way[ i ] ).door != -1 && grid.IsDoorLocked( way[ i ] ) && doors.Find( grid.DoorAt( way[ i ] )->GetName() ) == -1 ) {
					doors += va( "%s%s", doors.Length() ? ", " : "", grid.DoorAt( way[ i ] )->GetName() );
				}
			}
			if ( doors.Length() ) {
				text += va( " These doors on the way there are still locked: %s.", doors.c_str() );
			}
		} else {
			int nearest = grid.NearestReached( place );
			const idVec3 &end = grid.Node( nearest ).pos;
			text += va( " No way leads there, not even through locked doors: a lift, a bridge or a gate may be missing. The bot got as near as %.0f %.0f %.0f.", end.x, end.y, end.z );
		}
	}
	Finding( "dead end", text );
	if ( g_playBotDebug.GetBool() && from != -1 ) {
		grid.Search( from, false );
		grid.Write( va( "playbot/finding%d.txt", numFindings ) );
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "listThreads\n" );
	helpTime = gameLocal.time + SEC2MS( 0.5f );
	helpWay = true;
}

/*
================
idPlayBotLocal::OpenWay

	Gets the bot past a dead end, so that it doesn't hide everything behind it
================
*/
void idPlayBotLocal::OpenWay( void ) {
	idVec3	place;
	int		from = CurrentNode();

	for ( std::map<int, botMemory_t>::iterator it = memory.begin(); it != memory.end(); ++it ) {
		it->second.nextTime = 0;
	}

	if ( NextPlace( place ) ) {
		if ( from != -1 ) {
			botGoal_t option;
			grid.Search( from, true );
			if ( FindPlace( place, option ) ) {
				std::vector<int> way;
				bool opened = false;
				grid.Path( option.node, way );
				for ( size_t i = 0; i < way.size() && !opened; i++ ) {
					if ( grid.Node( way[ i ] ).door != -1 && grid.IsDoorLocked( way[ i ] ) ) {
						idDoor *door = static_cast<idDoor *>( grid.DoorAt( way[ i ] ) );
						door->Lock( 0 );
						door->Open();
						Log( "help", "\"text\":\"opened the door %s\"", door->GetName() );
						opened = true;
					}
				}
				if ( opened ) {
					SetState( BOTSTATE_CHOOSE );
					return;
				}
			}
		}
		Log( "help", "\"text\":\"moved the player to %.0f %.0f %.0f\"", place.x, place.y, place.z );
		FloorAt( place );
		PutPlayer( place );
		NextPoint();
		return;
	}

	// no route, or it is done: the exit itself
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( idTarget_EndLevel::Type ) ) {
			Log( "help", "\"text\":\"used the exit %s from afar\"", ent->GetName() );
			ent->ProcessEvent( &EV_Activate, player );
			return;
		}
	}
	Log( "help", "\"text\":\"this level has no exit\"" );
}

/*
===============================================================================

	Every tic

===============================================================================
*/

/*
================
idPlayBotLocal::Waiting

	True while a player has to wait as well
================
*/
bool idPlayBotLocal::Waiting( void ) {
	if ( gameLocal.inCinematic || player->GetPrivateCameraView() || player->GetInfluenceLevel() == INFLUENCE_LEVEL2 ) {
		if ( cinematicTime == 0 ) {
			cinematicTime = gameLocal.time;
			cinematicReported = false;
		}
		if ( gameLocal.time - cinematicTime > SEC2MS( MAX_CINEMATIC ) && !cinematicReported ) {
			cinematicReported = true;
			Finding( "film", "A film scene keeps the player from moving and doesn't end." );
		}
		progressTime = gameLocal.time;
		pathTime = gameLocal.time;
		return true;
	}
	if ( cinematicTime != 0 ) {
		cinematicTime = 0;
		view = player->viewAngles;
		SetState( BOTSTATE_CHOOSE );
	}
	if ( player->objectiveSystemOpen ) {
		// a new PDA opens itself
		if ( pdaTime == 0 ) {
			pdaTime = gameLocal.time;
		} else if ( gameLocal.time - pdaTime > SEC2MS( 1.0f ) ) {
			player->TogglePDA();
		}
		pathTime = gameLocal.time;
		return true;
	}
	pdaTime = 0;
	return false;
}

/*
================
idPlayBotLocal::Think
================
*/
void idPlayBotLocal::Think( idPlayer *thePlayer ) {
	player = thePlayer;
	if ( gameLocal.GameState() != GAMESTATE_ACTIVE ) {
		return;
	}
	if ( lastTime == 0 || gameLocal.time < lastTime || gameLocal.framenum > lastFrame + 2 || gameLocal.framenum < lastFrame ) {
		Reset();
	}
	lastTime = gameLocal.time;
	lastFrame = gameLocal.framenum;

	cmd = player->usercmd;
	cmd.forwardmove = 0;
	cmd.rightmove = 0;
	cmd.upmove = 0;
	cmd.buttons = 0;

	grid.Update( player, NODES_PER_TIC );
	Outfit();

	if ( gameLocal.time >= nextLogTime ) {
		nextLogTime = gameLocal.time + SEC2MS( 1.0f );
		Log( "at", "\"state\":%d,\"goal\":\"%s\",\"places\":%d", state, goal.type != BOTGOAL_NONE && goal.ent.GetEntity() ? goal.ent.GetEntity()->GetName() : "", grid.Num() );
	}

	if ( helpTime != 0 && gameLocal.time >= helpTime ) {
		helpTime = 0;
		if ( helpWay ) {
			OpenWay();
			progressTime = gameLocal.time;
		} else {
			PutPlayer( helpPlace );
		}
	}

	bool waiting = helpTime != 0 || Waiting();
	if ( !waiting ) {
		if ( g_playBotSave.GetFloat() > 0.0f && gameLocal.time >= nextSaveTime ) {
			nextSaveTime = gameLocal.time + SEC2MS( g_playBotSave.GetFloat() );
			SaveGame( va( "playbot_auto%d", numSaves++ % 3 ) );
			Log( "save", "\"save\":\"playbot_auto%d\"", ( numSaves - 1 ) % 3 );
		}

		const idVec3 &origin = player->GetPhysics()->GetOrigin();
		if ( IsOnMover() ) {
			moverTime = gameLocal.time;
		}
		if ( !IsOnMover() || !origin.Compare( rideOrigin, 2.0f ) ) {
			rideOrigin = origin;
			rideTime = gameLocal.time;
		}

		// down a shaft that kills everybody else
		if ( player->GetPhysics()->HasGroundContacts() && !IsRiding() ) {
			if ( safeOrigin.z - origin.z > idPlayBotGrid::MAX_FALL + 16.0f ) {
				if ( g_playBotDebug.GetBool() ) {
					Log( "fell", "\"to\":[%.0f,%.0f,%.0f]", safeOrigin.x, safeOrigin.y, safeOrigin.z );
				}
				if ( !path.empty() ) {
					grid.Ban( path[ Min( pathIndex, (int)path.size() - 1 ) ], gameLocal.time + SEC2MS( 120.0f ) );
				}
				// where a bridge or a lift was before, there is no floor any more
				if ( fallOrigin.Compare( safeOrigin, 1.0f ) && ++numFalls >= 2 ) {
					int node = grid.Nearest( safeOrigin, 4096.0f, 128.0f );
					if ( node != -1 ) {
						safeOrigin = lastOrigin = grid.Node( node ).pos;
					}
				} else if ( !fallOrigin.Compare( safeOrigin, 1.0f ) ) {
					numFalls = 0;
				}
				fallOrigin = safeOrigin;
				if ( numFalls >= 4 ) {
					// nothing holds the player up there any more, down here is where the level goes on
					numFalls = 0;
					safeOrigin = lastOrigin = origin;
					safeTime = gameLocal.time;
					dropped = true;
				} else {
					PutPlayer( safeOrigin );
				}
			} else if ( gameLocal.time - safeTime > SEC2MS( 0.5f ) && IsStanding() ) {
				if ( lastOrigin.z - origin.z > 64.0f ) {
					dropped = true;
				}
				safeTime = gameLocal.time;		// where the bot stood a moment ago, not the very edge
				safeOrigin = lastOrigin;
				lastOrigin = origin;
			}
		} else if ( IsRiding() || player->OnLadder() ) {
			safeOrigin = lastOrigin = origin;
		}

		// fallen out of the level, not just stuck in the air
		if ( player->GetPhysics()->HasGroundContacts() || player->OnLadder() ) {
			airOrigin = origin;
		}
		if ( player->GetPhysics()->GetLinearVelocity().z > -400.0f || airOrigin.z - origin.z < 64.0f ) {
			airTime = gameLocal.time;
		} else if ( gameLocal.time - airTime > SEC2MS( 5.0f ) ) {
			Finding( "fall", "The player falls out of the level." );
			airTime = gameLocal.time;
			if ( !path.empty() ) {
				helpTime = gameLocal.time + SEC2MS( 0.5f );
				helpWay = false;
				helpPlace = grid.Node( path[ Max( 0, Min( pathIndex, (int)path.size() - 1 ) - 2 ) ] ).pos;
			}
		}

		if ( IsRiding() ) {
			pathTime = gameLocal.time;
			if ( state == BOTSTATE_GO ) {
				SetState( BOTSTATE_CHOOSE );
			} else if ( state == BOTSTATE_USE ) {
				Done( true );		// the lift the bot has just started
			}
		} else if ( !grid.IsBusy() || state != BOTSTATE_CHOOSE ) {
			switch ( state ) {
				case BOTSTATE_CHOOSE: {
					Choose();
					break;
				}
				case BOTSTATE_GO: {
					Go();
					break;
				}
				case BOTSTATE_USE: {
					Use();
					Hold();
					break;
				}
				case BOTSTATE_REST: {
					Hold();
					// something may be under way: a lift, a conversation, a fight
					if ( gameLocal.time - stateTime > SEC2MS( 1.0f ) ) {
						SetState( BOTSTATE_CHOOSE );
					}
					break;
				}
			}
		}
		if ( state != BOTSTATE_USE ) {
			Fight( NULL );
		}
		if ( !IsRiding() && gameLocal.time - progressTime > SEC2MS( g_playBotPatience.GetFloat() ) ) {
			DeadEnd();
		}
	}

	// some scenes wait for the player to press a button
	if ( helpTime == 0 && ( waiting || state == BOTSTATE_REST ) && gameLocal.time % 1000 < 100 ) {
		cmd.buttons |= BUTTON_ATTACK;
	}

	const idAngles &delta = player->GetDeltaViewAngles();
	for ( int i = 0; i < 3; i++ ) {
		cmd.angles[ i ] = ANGLE2SHORT( view[ i ] - delta[ i ] );
	}
	player->usercmd = cmd;
}
