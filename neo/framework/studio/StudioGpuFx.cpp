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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Studio GPU Effects //////////////////////////////////////////////////////////////////
//
// The "GPU Embers & Sparks" page of Studio's FX editor. The Vulkan renderer's embers (burning bodies) and
// sparks (continuous spark emitters) aren't particle decls: they are tuned with r_vkEmber* / r_vkSpark* cvars
// that the renderer reads every frame. This page edits those cvars, so every change shows at once, and
// places test effects in Studio's 3D view to watch them on: a looping burning monster for the embers and a
// spark emitter for the sparks. They live only in the editor's render world and are never saved with the map.
//
// The cvars are looked up by name: a control is hidden when its cvar doesn't exist (a build or renderer
// without them), and the page then says so instead of showing controls that do nothing. Revert goes back to
// the values the page had when it was opened (or last kept), Defaults to the renderer's defaults, Export
// writes the values as "seta" lines to a .cfg file, for example for a mod's default.cfg.
//
// Code Modification - Studio GPU Effects Keep: the cvars are archived, so the game writes every change to
// its config at once. Edits on this page are therefore a trial: leaving Studio, or quitting the program,
// puts back the values from when the page was opened unless the user chose "Keep in game settings" and
// confirmed it. Opening the page or placing a test effect never changes a value.
// End of Code Modification - Studio GPU Effects Keep
//
// Cost: nothing while the page is closed and no test effect is placed. A burning test monster costs what a
// burning monster in the game costs (its embers and its light); it is re-lit every few seconds.

#include "framework/Common.h"

#if !defined( IMGUI_DISABLE ) && !defined( ID_DEDICATED )

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/studio/StudioLocal.h"

#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclParticle.h"
#include "framework/FileSystem.h"
#include "framework/Game.h"
#include "framework/Licensee.h"	// CONFIG_FILE
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/ModelManager.h"
#include "sys/sys_imgui.h"
#include "libs/imgui/imgui_internal.h"

static idCVar studio_gpuFxFile( "studio_gpuFxFile", "studio_gpufx.cfg", CVAR_SYSTEM | CVAR_ARCHIVE,
	"Studio editor: the .cfg file the FX editor's Export writes the GPU ember and spark settings to" );

enum gpuFxKind_t {
	GPUFX_BOOL,
	GPUFX_INT,
	GPUFX_FLOAT
};

struct gpuFxCvar_t {
	const char *	name;
	const char *	label;
	gpuFxKind_t		kind;
	float			minValue, maxValue;	// slider range, when the cvar has none of its own
	float			speed;				// drag speed
};

// the names the renderer registers (vk_embers.cpp, vk_sparks.cpp, vk_particles.cpp)
static const gpuFxCvar_t gpuFxEmbers[] = {
	{ "r_vkEmbers",					"Embers",					GPUFX_BOOL,		0.0f, 1.0f,		0.0f },
	{ "r_vkEmberParticles",			"Embers per body",			GPUFX_INT,		0.0f, 16384.0f,	10.0f },
	{ "r_vkEmberBurnTime",			"Burn time (s)",			GPUFX_FLOAT,	0.1f, 20.0f,	0.05f },
	{ "r_vkEmberLifetime",			"Ember life (s)",			GPUFX_FLOAT,	0.1f, 20.0f,	0.02f },
	{ "r_vkEmberRise",				"Rise speed",				GPUFX_FLOAT,	0.0f, 400.0f,	0.5f },
	{ "r_vkEmberScatter",			"Scatter speed",				GPUFX_FLOAT,	0.0f, 200.0f,	0.25f },
	{ "r_vkEmberSwirl",				"Swirl",					GPUFX_FLOAT,	0.0f, 4.0f,		0.01f },	// Code Modification - Studio GPU Effects: renderer PR 90
	{ "r_vkEmberSmoulder",			"Smoulder on kept corpses",	GPUFX_BOOL,		0.0f, 1.0f,		0.0f },	// Code Modification - Studio GPU Effects: renderer PR 90 (shaderParm 9)
	{ "r_vkEmberWidth",				"Core half width",			GPUFX_FLOAT,	0.01f, 4.0f,	0.005f },
	{ "r_vkEmberTrail",				"Trail (s of travel)",		GPUFX_FLOAT,	0.0f, 0.5f,		0.001f },
	{ "r_vkEmberIntensity",			"Brightness",				GPUFX_FLOAT,	0.0f, 50.0f,	0.05f },
	{ "r_vkEmberLightLevel",		"Light brightness",			GPUFX_FLOAT,	0.0f, 20.0f,	0.02f },
	{ "r_vkEmberLightRadius",		"Light radius",				GPUFX_FLOAT,	0.0f, 2048.0f,	1.0f },
	{ "r_vkEmberMax",				"Most embers per frame",	GPUFX_INT,		0.0f, 262144.0f, 64.0f },
};

static const gpuFxCvar_t gpuFxSparks[] = {
	{ "r_vkSparks",					"Sparks",					GPUFX_BOOL,		0.0f, 1.0f,		0.0f },
	{ "r_vkSparkInterval",			"Seconds between bursts",	GPUFX_FLOAT,	0.05f, 30.0f,	0.02f },
	{ "r_vkSparkCount",				"Sparks per burst",			GPUFX_INT,		1.0f, 512.0f,	0.5f },
	{ "r_vkSparkCone",				"Cone half angle",			GPUFX_FLOAT,	0.0f, 90.0f,	0.25f },
	{ "r_vkSparkSpeed",				"Speed scale",				GPUFX_FLOAT,	0.0f, 10.0f,	0.01f },
	{ "r_vkSparkLife",				"Longest life (s)",			GPUFX_FLOAT,	0.05f, 10.0f,	0.01f },
	{ "r_vkSparkSize",				"Half width",				GPUFX_FLOAT,	0.01f, 4.0f,	0.005f },
	{ "r_vkSparkStreak",			"Streak (s of flight)",		GPUFX_FLOAT,	0.0f, 0.5f,		0.001f },
	{ "r_vkSparkIntensity",			"Brightness",				GPUFX_FLOAT,	0.0f, 50.0f,	0.05f },
	{ "r_vkSparkParticleIntensity",	"Game spark particles brightness",	GPUFX_FLOAT,	0.0f, 50.0f,	0.05f },
	{ "r_vkSparkSteps",				"Ray segments",				GPUFX_INT,		2.0f, 32.0f,	0.1f },
	{ "r_vkSparkFlash",				"Flash brightness",			GPUFX_FLOAT,	0.0f, 20.0f,	0.01f },
	{ "r_vkSparkFlashRadius",		"Flash radius",				GPUFX_FLOAT,	0.0f, 2048.0f,	1.0f },
	{ "r_vkSparkLightTime",			"Flash fade (s)",			GPUFX_FLOAT,	0.01f, 5.0f,	0.005f },
	{ "r_vkParticleBounce",			"Bounce (all GPU particles)",	GPUFX_FLOAT, 0.0f, 1.0f,	0.005f },
	{ "r_vkParticleFriction",		"Friction (all GPU particles)",	GPUFX_FLOAT, 0.0f, 1.0f,	0.005f },
	{ "r_vkParticleMaxBounces",		"Bounces (all GPU particles)",	GPUFX_INT,	0.0f, 16.0f,	0.1f },
};

static const int GPUFX_NUM_EMBERS = sizeof( gpuFxEmbers ) / sizeof( gpuFxEmbers[0] );
static const int GPUFX_NUM_SPARKS = sizeof( gpuFxSparks ) / sizeof( gpuFxSparks[0] );

// a test effect placed in the editor's render world
struct gpuFxTest_t {
	qhandle_t		handle;
	renderEntity_t	rent;
	idJointMat *	joints;			// the burning monster's posed skeleton (owned)
	int				burnStart;		// com_frameTime the burn was lit
};

class studioGpuFx {
public:
					studioGpuFx( void );

	bool			snapshotTaken;
	idStrList		snapshotNames;
	idStrList		snapshotValues;

	idStrList		monsterClasses;	// entityDefs whose name starts with monster_
	int				monsterSelected;
	idStrList		sparkEffects;	// particle decls with a continuous spark stage
	int				sparkSelected;
	bool			listsBuilt;

	idRenderWorld *	world;			// the world the tests were added to (Studio's scene)
	gpuFxTest_t		burn;
	gpuFxTest_t		spark;
	bool			loopBurn;
};

static studioGpuFx *gfx = NULL;

studioGpuFx::studioGpuFx( void ) {
	snapshotTaken = false;
	monsterSelected = 0;
	sparkSelected = 0;
	listsBuilt = false;
	world = NULL;
	memset( &burn, 0, sizeof( burn ) );
	memset( &spark, 0, sizeof( spark ) );
	burn.handle = spark.handle = -1;
	loopBurn = true;
}

static void EnsureGpuFx( void ) {
	if ( !gfx ) {
		gfx = new studioGpuFx;
	}
}

/*
===============================================================================

	The settings

===============================================================================
*/

static void TakeSnapshot( void ) {
	gfx->snapshotNames.Clear();
	gfx->snapshotValues.Clear();
	for ( int i = 0; i < GPUFX_NUM_EMBERS + GPUFX_NUM_SPARKS; i++ ) {
		const gpuFxCvar_t &c = i < GPUFX_NUM_EMBERS ? gpuFxEmbers[i] : gpuFxSparks[ i - GPUFX_NUM_EMBERS ];
		idCVar *cv = cvarSystem->Find( c.name );
		if ( cv ) {
			gfx->snapshotNames.Append( c.name );
			gfx->snapshotValues.Append( cv->GetString() );
		}
	}
	gfx->snapshotTaken = true;
}

// Code Modification - Studio GPU Effects Keep: only cvars that differ are set, so a revert with nothing to
// undo doesn't mark the config as modified
static int RevertToSnapshot( bool report ) {
	int changed = 0;
	for ( int i = 0; i < gfx->snapshotNames.Num(); i++ ) {
		idCVar *cv = cvarSystem->Find( gfx->snapshotNames[i] );
		if ( cv && idStr::Cmp( cv->GetString(), gfx->snapshotValues[i] ) ) {
			cvarSystem->SetCVarString( gfx->snapshotNames[i], gfx->snapshotValues[i] );
			changed++;
		}
	}
	if ( report ) {
		Studio_Message( false, "GPU embers and sparks: reverted" );
	}
	return changed;
}

static int UnkeptChanges( void ) {
	int changed = 0;
	for ( int i = 0; gfx && gfx->snapshotTaken && i < gfx->snapshotNames.Num(); i++ ) {
		idCVar *cv = cvarSystem->Find( gfx->snapshotNames[i] );
		if ( cv && idStr::Cmp( cv->GetString(), gfx->snapshotValues[i] ) ) {
			changed++;
		}
	}
	return changed;
}

// leaving Studio: trial values go back to the kept ones, and the next visit to the page starts afresh
static int DiscardUnkept( void ) {
	if ( !gfx || !gfx->snapshotTaken ) {
		return 0;
	}
	const int changed = RevertToSnapshot( false );
	gfx->snapshotTaken = false;
	if ( changed ) {
		common->Printf( "Studio: GPU embers and sparks: %d unkept change(s) undone\n", changed );
	}
	return changed;
}
// End of Code Modification - Studio GPU Effects Keep

static void ResetToDefaults( void ) {
	// "reset" is the cvar system's own command: it knows each cvar's default
	for ( int i = 0; i < GPUFX_NUM_EMBERS + GPUFX_NUM_SPARKS; i++ ) {
		const gpuFxCvar_t &c = i < GPUFX_NUM_EMBERS ? gpuFxEmbers[i] : gpuFxSparks[ i - GPUFX_NUM_EMBERS ];
		if ( cvarSystem->Find( c.name ) ) {
			cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "reset %s\n", c.name ) );
		}
	}
	Studio_Message( false, "GPU embers and sparks: renderer defaults" );
}

static void ExportCfg( void ) {
	const char *fileName = studio_gpuFxFile.GetString();
	idFile *f = fileSystem->OpenFileWrite( fileName );
	if ( !f ) {
		Studio_Message( true, "couldn't write %s", fileName );
		return;
	}
	f->Printf( "// GPU ember and spark settings, written by Studio's FX editor\n" );
	for ( int i = 0; i < GPUFX_NUM_EMBERS + GPUFX_NUM_SPARKS; i++ ) {
		const gpuFxCvar_t &c = i < GPUFX_NUM_EMBERS ? gpuFxEmbers[i] : gpuFxSparks[ i - GPUFX_NUM_EMBERS ];
		idCVar *cv = cvarSystem->Find( c.name );
		if ( cv ) {
			f->Printf( "seta %s \"%s\"\n", c.name, cv->GetString() );
		}
	}
	fileSystem->CloseFile( f );
	Studio_Message( false, "wrote %s", fileName );
}

// one control; returns false when the cvar doesn't exist (the control is then hidden)
static bool DrawCvar( const gpuFxCvar_t &c ) {
	idCVar *cv = cvarSystem->Find( c.name );
	if ( !cv ) {
		return false;
	}
	ImGui::PushID( c.name );
	// a cvar's own range wins over the slider's (it would clamp the value anyway)
	float lo = c.minValue, hi = c.maxValue;
	if ( cv->GetMinValue() < cv->GetMaxValue() ) {
		lo = cv->GetMinValue();
		hi = cv->GetMaxValue();
	}
	ImGui::SetNextItemWidth( 180.0f );
	switch ( c.kind ) {
		case GPUFX_BOOL: {
			bool v = cv->GetBool();
			if ( ImGui::Checkbox( c.label, &v ) ) {
				cv->SetBool( v );
			}
			break;
		}
		case GPUFX_INT: {
			int v = cv->GetInteger();
			if ( ImGui::DragInt( c.label, &v, c.speed, (int)lo, (int)hi, "%d", ImGuiSliderFlags_AlwaysClamp ) ) {
				cv->SetInteger( v );
			}
			break;
		}
		default: {
			float v = cv->GetFloat();
			if ( ImGui::DragFloat( c.label, &v, c.speed, lo, hi, "%.3f", ImGuiSliderFlags_AlwaysClamp ) ) {
				cv->SetFloat( v );
			}
			break;
		}
	}
	if ( ImGui::IsItemHovered( ImGuiHoveredFlags_DelayShort ) ) {
		ImGui::SetTooltip( "%s\n%s", c.name, cv->GetDescription() );
	}
	ImGui::PopID();
	return true;
}

static int DrawCvarGroup( const gpuFxCvar_t *list, int count ) {
	int shown = 0;
	for ( int i = 0; i < count; i++ ) {
		if ( DrawCvar( list[i] ) ) {
			shown++;
		}
	}
	return shown;
}

/*
===============================================================================

	Test effects in the 3D view

===============================================================================
*/

static void FreeTest( gpuFxTest_t &t ) {
	if ( t.handle >= 0 && gfx->world ) {
		gfx->world->FreeEntityDef( t.handle );
	}
	t.handle = -1;
	if ( t.joints ) {
		Mem_Free16( t.joints );
		t.joints = NULL;
	}
	memset( &t.rent, 0, sizeof( t.rent ) );
}

static void FreeTests( void ) {
	if ( !gfx ) {
		return;
	}
	FreeTest( gfx->burn );
	FreeTest( gfx->spark );
	gfx->world = NULL;
}

// names only for the monsters (parsing every entityDef would precache their media); the particle decls
// are parsed to find the stages the renderer turns into GPU sparks (cycles 0, standard path, a spark material)
static void BuildLists( void ) {
	gfx->listsBuilt = true;
	gfx->monsterClasses.Clear();
	const int numDefs = declManager->GetNumDecls( DECL_ENTITYDEF );
	for ( int i = 0; i < numDefs; i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_ENTITYDEF, i, false );
		if ( decl && !idStr::Icmpn( decl->GetName(), "monster_", 8 ) ) {
			gfx->monsterClasses.Append( decl->GetName() );
		}
	}
	gfx->monsterClasses.Sort();
	gfx->sparkEffects.Clear();
	const int numParticles = declManager->GetNumDecls( DECL_PARTICLE );
	for ( int i = 0; i < numParticles; i++ ) {
		const idDeclParticle *prt = NULL;
		try {
			prt = static_cast<const idDeclParticle *>( declManager->DeclByIndex( DECL_PARTICLE, i, true ) );
		} catch ( idException & ) {
			prt = NULL;
		}
		if ( !prt ) {
			continue;
		}
		for ( int s = 0; s < prt->stages.Num(); s++ ) {
			const idParticleStage *stage = prt->stages[s];
			if ( stage->cycles == 0.0f && stage->customPathType == PPATH_STANDARD && stage->material
				&& idStr::FindText( stage->material->GetName(), "spark", false ) >= 0 ) {
				gfx->sparkEffects.Append( prt->GetName() );
				break;
			}
		}
	}
	gfx->sparkEffects.Sort();
	gfx->monsterSelected = Max( 0, gfx->monsterClasses.FindIndex( "monster_zombie_fat" ) );
	gfx->sparkSelected = 0;
}

static bool SameWorld( void ) {
	idRenderWorld *world = Studio_SceneWorld();
	if ( !world ) {
		return false;
	}
	if ( gfx->world && gfx->world != world ) {
		FreeTests();
	}
	gfx->world = world;
	return true;
}

static void PlaceBurningMonster( const char *classname ) {
	if ( !gameEdit || !SameWorld() ) {
		return;
	}
	FreeTest( gfx->burn );
	idRenderModel *model = gameEdit->ANIM_GetModelFromEntityDef( classname );
	if ( !model || model->IsDefaultModel() || !dynamic_cast<idRenderModelMD5 *>( model ) ) {
		Studio_Message( true, "%s has no md5 model to burn", classname );
		return;
	}
	const idMD5Anim *anim = gameEdit->ANIM_GetAnimFromEntityDef( classname, "idle" );
	if ( !anim ) {
		anim = gameEdit->ANIM_GetAnimFromEntityDef( classname, "af_pose" );
	}
	if ( !anim ) {
		Studio_Message( true, "%s has no idle or af_pose anim", classname );
		return;
	}
	gpuFxTest_t &t = gfx->burn;
	memset( &t.rent, 0, sizeof( t.rent ) );
	t.rent.numJoints = model->NumJoints();
	t.joints = (idJointMat *)Mem_Alloc16( t.rent.numJoints * sizeof( t.joints[0] ) );
	gameEdit->ANIM_CreateAnimFrame( model, anim, t.rent.numJoints, t.joints, 0, gameEdit->ANIM_GetModelOffsetFromEntityDef( classname ), false );
	t.rent.joints = t.joints;
	t.rent.hModel = model;
	t.rent.origin = Studio_TestEffectPoint( true );
	// face the camera
	idVec3 toCamera = Studio_CameraOrigin() - t.rent.origin;
	toCamera.z = 0.0f;
	const float yaw = toCamera.LengthSqr() > 1.0f ? toCamera.ToYaw() : 0.0f;
	t.rent.axis = idAngles( 0.0f, yaw, 0.0f ).ToMat3();
	t.rent.shaderParms[ SHADERPARM_RED ] = t.rent.shaderParms[ SHADERPARM_GREEN ] = t.rent.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	t.rent.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	t.rent.bounds = model->Bounds( &t.rent );
	t.burnStart = com_frameTime;
	// the renderer's embers read the burn's start time, in seconds, from this parm (idAI::Event_Burn)
	t.rent.shaderParms[ SHADERPARM_TIME_OF_DEATH ] = MS2SEC( t.burnStart );
	t.handle = gfx->world->AddEntityDef( &t.rent );
	Studio_Message( false, "burning %s in front of the camera", classname );
}

static void PlaceSparkEmitter( const char *particle ) {
	if ( !SameWorld() ) {
		return;
	}
	FreeTest( gfx->spark );
	idRenderModel *model = renderModelManager->FindModel( va( "%s.prt", particle ) );
	if ( !model || model->IsDefaultModel() ) {
		Studio_Message( true, "couldn't load the particle effect %s", particle );
		return;
	}
	gpuFxTest_t &t = gfx->spark;
	memset( &t.rent, 0, sizeof( t.rent ) );
	t.rent.hModel = model;
	t.rent.origin = Studio_TestEffectPoint( false );
	// the sparks fly along the emitter's +Z: up and towards the camera, so the burst is easy to see
	idVec3 up = Studio_CameraOrigin() - t.rent.origin;
	up.z = 0.0f;
	up.NormalizeFast();
	up = up * 0.5f + idVec3( 0.0f, 0.0f, 1.0f );
	up.Normalize();
	idVec3 side, unused;
	up.NormalVectors( side, unused );
	t.rent.axis[0] = side;
	t.rent.axis[1] = up.Cross( side );	// right handed: [0] x [1] = [2]
	t.rent.axis[2] = up;
	t.rent.shaderParms[ SHADERPARM_RED ] = t.rent.shaderParms[ SHADERPARM_GREEN ] = t.rent.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	t.rent.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	t.rent.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( com_frameTime );
	t.rent.bounds = model->Bounds( &t.rent );
	t.handle = gfx->world->AddEntityDef( &t.rent );
	Studio_Message( false, "spark emitter %s in front of the camera", particle );
}

// keeps the test monster burning: it is lit again once its embers have died out
static void UpdateTests( void ) {
	if ( !gfx || !gfx->world ) {
		return;
	}
	if ( gfx->world != Studio_SceneWorld() ) {
		// the scene's world went away: its handles with it
		gfx->burn.handle = gfx->spark.handle = -1;
		FreeTests();
		return;
	}
	gpuFxTest_t &t = gfx->burn;
	if ( t.handle >= 0 && gfx->loopBurn ) {
		idCVar *burnTime = cvarSystem->Find( "r_vkEmberBurnTime" );
		idCVar *life = cvarSystem->Find( "r_vkEmberLifetime" );
		const float cycle = ( burnTime ? burnTime->GetFloat() : 3.0f ) + ( life ? life->GetFloat() : 2.0f ) + 1.0f;
		if ( com_frameTime - t.burnStart > SEC2MS( cycle ) ) {
			t.burnStart = com_frameTime;
			t.rent.shaderParms[ SHADERPARM_TIME_OF_DEATH ] = MS2SEC( t.burnStart );
			gfx->world->UpdateEntityDef( t.handle, &t.rent );
		}
	}
}

/*
===============================================================================

	The page

===============================================================================
*/

static void DrawTests( void ) {
	if ( !gfx->listsBuilt ) {
		if ( ImGui::Button( "Find test monsters and spark effects" ) ) {
			BuildLists();
		}
		ImGui::SameLine();
		ImGui::TextDisabled( "(reads the particle effects once)" );
		return;
	}
	const bool hasWorld = Studio_SceneWorld() != NULL;

	// burning monster
	if ( gfx->monsterClasses.Num() ) {
		gfx->monsterSelected = idMath::ClampInt( 0, gfx->monsterClasses.Num() - 1, gfx->monsterSelected );
		ImGui::SetNextItemWidth( 220.0f );
		if ( ImGui::BeginCombo( "##burnclass", gfx->monsterClasses[ gfx->monsterSelected ].c_str() ) ) {
			for ( int i = 0; i < gfx->monsterClasses.Num(); i++ ) {
				if ( ImGui::Selectable( gfx->monsterClasses[i].c_str(), i == gfx->monsterSelected ) ) {
					gfx->monsterSelected = i;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		ImGui::BeginDisabled( !hasWorld );
		if ( ImGui::Button( "Burn in view" ) ) {
			PlaceBurningMonster( gfx->monsterClasses[ gfx->monsterSelected ] );
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::Checkbox( "Loop", &gfx->loopBurn );
		if ( gfx->burn.handle >= 0 ) {
			ImGui::SameLine();
			if ( ImGui::Button( "Relight" ) ) {
				gfx->burn.burnStart = com_frameTime;
				gfx->burn.rent.shaderParms[ SHADERPARM_TIME_OF_DEATH ] = MS2SEC( com_frameTime );
				gfx->world->UpdateEntityDef( gfx->burn.handle, &gfx->burn.rent );
			}
		}
	} else {
		ImGui::TextDisabled( "No monster_* entity classes to burn." );
	}

	// spark emitter
	if ( gfx->sparkEffects.Num() ) {
		gfx->sparkSelected = idMath::ClampInt( 0, gfx->sparkEffects.Num() - 1, gfx->sparkSelected );
		ImGui::SetNextItemWidth( 220.0f );
		if ( ImGui::BeginCombo( "##sparkprt", gfx->sparkEffects[ gfx->sparkSelected ].c_str() ) ) {
			for ( int i = 0; i < gfx->sparkEffects.Num(); i++ ) {
				if ( ImGui::Selectable( gfx->sparkEffects[i].c_str(), i == gfx->sparkSelected ) ) {
					gfx->sparkSelected = i;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		ImGui::BeginDisabled( !hasWorld );
		if ( ImGui::Button( "Sparks in view" ) ) {
			PlaceSparkEmitter( gfx->sparkEffects[ gfx->sparkSelected ] );
		}
		ImGui::EndDisabled();
	} else {
		ImGui::TextDisabled( "No continuous spark effects found." );
	}

	if ( gfx->burn.handle >= 0 || gfx->spark.handle >= 0 ) {
		if ( ImGui::Button( "Remove test effects" ) ) {
			FreeTests();
		}
	}
	ImGui::TextDisabled( "Test effects show in the 3D view (Vulkan with ray tracing) and aren't saved with the map." );
}

void StudioGpuFx_DrawPage( void ) {
	EnsureGpuFx();
	if ( !gfx->snapshotTaken ) {
		TakeSnapshot();
	}
	if ( ImGui::Button( "Revert" ) ) {
		RevertToSnapshot( true );
	}
	ImGui::SetItemTooltip( "Back to the values from when this page was opened, or last kept" );
	ImGui::SameLine();
	// Code Modification - Studio GPU Effects Keep: keeping is an explicit, confirmed choice
	const int unkept = UnkeptChanges();
	ImGui::BeginDisabled( unkept == 0 );
	if ( ImGui::Button( "Keep in game settings..." ) ) {
		ImGui::OpenPopup( "Keep GPU effect settings?" );
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip( "Keeps the changed values in the game's config (dhewm.cfg).\nChanges that aren't kept are undone when you leave Studio." );
	if ( ImGui::BeginPopupModal( "Keep GPU effect settings?", NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::Text( "Keep %d changed value(s) as the game's settings?", unkept );
		ImGui::TextDisabled( "They apply in the game too, until you change them again or press Defaults." );
		if ( ImGui::Button( "Keep" ) ) {
			TakeSnapshot();
			Studio_Message( false, "GPU embers and sparks: kept in the game's settings" );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	// End of Code Modification - Studio GPU Effects Keep
	ImGui::SameLine();
	if ( ImGui::Button( "Defaults" ) ) {
		ResetToDefaults();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Export .cfg" ) ) {
		ExportCfg();
	}
	ImGui::SetItemTooltip( "Writes the values as seta lines to %s", studio_gpuFxFile.GetString() );
	// Code Modification - Studio GPU Effects Keep
	if ( unkept ) {
		ImGui::TextColored( ImVec4( 1.0f, 0.75f, 0.35f, 1.0f ), "%d trial change(s): undone when you leave Studio unless kept.", unkept );
	}
	// End of Code Modification - Studio GPU Effects Keep
	ImGui::Separator();

	DrawTests();
	ImGui::Separator();

	ImGui::BeginChild( "##gpufxsettings" );
	int shown = 0;
	if ( ImGui::CollapsingHeader( "Embers (burning bodies)", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		shown += DrawCvarGroup( gpuFxEmbers, GPUFX_NUM_EMBERS );
	}
	if ( ImGui::CollapsingHeader( "Sparks (continuous spark emitters)", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		shown += DrawCvarGroup( gpuFxSparks, GPUFX_NUM_SPARKS );
	}
	if ( !gfx->snapshotNames.Num() ) {
		ImGui::TextDisabled( "This build's renderer has no GPU embers or sparks." );
	}
	(void)shown;
	ImGui::EndChild();
}

void StudioGpuFx_Frame( void ) {
	UpdateTests();
}

void StudioGpuFx_Release( void ) {
	FreeTests();
	DiscardUnkept();	// Code Modification - Studio GPU Effects Keep: the next frame writes the config back
}

void StudioGpuFx_Shutdown( void ) {
	FreeTests();
	// Code Modification - Studio GPU Effects Keep: when the program quits, the last frame has already written
	// the config with the trial values, so it is written once more after putting the kept ones back
	if ( DiscardUnkept() ) {
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "writeConfig " CONFIG_FILE "\n" );
	}
	// End of Code Modification - Studio GPU Effects Keep
	delete gfx;
	gfx = NULL;
}

#endif // ImGui available

// End of Code Modification - Studio GPU Effects ///////////////////////////////////////////////////////////
