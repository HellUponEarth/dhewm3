/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
StageBounds is adapted from id Software's framework/DeclParticle.cpp.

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

// Studio's FX editor: create particle effects and change existing ones. It edits the particle
// decl's stages in memory, the way id's particle editor did, so the live preview and every emitter
// in the map show each change at once; Save writes the decl into its .prt file (new effects go to
// studio_particleFile) and Revert reparses it from the last saved text.

#include "framework/Common.h"

#if !defined( IMGUI_DISABLE ) && !defined( ID_DEDICATED )

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/studio/StudioLocal.h"

#include "framework/CVarSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclParticle.h"
#include "renderer/tr_local.h"
#include "renderer/ModelManager.h"
#include "sys/sys_imgui.h"
#include "libs/imgui/imgui_internal.h"

static idCVar studio_particleFile( "studio_particleFile", "particles/studio.prt", CVAR_SYSTEM | CVAR_ARCHIVE,
	"Studio editor: the .prt file the FX editor writes new particle effects to" );

static const int FXED_UNDO_STEPS = 64;
static const int FXED_MAX_PARTICLES = 4096;

// names and parameter counts as idDeclParticle reads and writes them (DeclParticle.cpp)
static const char *fxDistributionNames[] = { "Box", "Cylinder", "Sphere" };
static const int fxDistributionParms[] = { 3, 4, 3 };
static const char *fxDirectionNames[] = { "Cone", "Outward" };
static const char *fxOrientationNames[] = { "Face the camera", "Aimed (streaks)", "Fixed X", "Fixed Y", "Fixed Z" };
static const char *fxCustomPathNames[] = { "Standard", "Helix", "Flies", "Orbit", "Drip" };
static const int fxCustomPathParms[] = { 0, 5, 3, 2, 2 };
static const char *fxCustomPathParmNames[][5] = {
	{ "", "", "", "", "" },
	{ "Size X", "Size Y", "Size Z", "Radial speed", "Climb speed" },
	{ "Radial speed", "Axial speed", "Size", "", "" },
	{ "Radius", "Speed", "", "", "" },
	{ "Parm 1", "Parm 2", "", "", "" },
};

struct fxEdSnapshot_t {
	idList<idParticleStage>	stages;
	float					depthHack;
};

enum fxEdPending_t {
	FXPENDING_NONE,
	FXPENDING_OPEN
};

/*
===============================================================================

	idStudioFxEditor

	The particle editor: changes a particle decl and shows it live.

===============================================================================
*/

class idStudioFxEditor {
public:
	bool					open;
	bool					focused;
	idStr					name;			// the particle decl being edited ("" = none)
	bool					modified;		// in memory edits that Save hasn't written yet
	int						stage;

	idStudioPreview			preview;

	// undo: copies of all stages, one step per finished edit
	fxEdSnapshot_t			snapshot;
	bool					editedSinceSnapshot;
	idList<fxEdSnapshot_t>	undo;
	idList<fxEdSnapshot_t>	redo;

	char					filter[128];
	idList<int>				list;
	int						listCount;
	idStr					listFilter;

	// popups
	bool					nameRequest;
	bool					nameIsCopy;		// "Save as" instead of "New"
	char					nameBuffer[256];
	bool					discardRequest;
	fxEdPending_t			pending;
	idStr					pendingName;
	bool					materialRequest;
	char					materialFilter[128];
	idList<int>				materialList;
	int						materialListCount;
	idStr					materialListFilter;

							idStudioFxEditor( void );
};

static idStudioFxEditor *fx = NULL;

/*
====================
idStudioFxEditor::idStudioFxEditor
====================
*/
idStudioFxEditor::idStudioFxEditor( void ) : preview( "_studioFxPreview" ) {
	open = focused = false;
	modified = false;
	stage = 0;
	snapshot.depthHack = 0.0f;
	editedSinceSnapshot = false;
	filter[0] = '\0';
	listCount = -1;
	nameRequest = nameIsCopy = false;
	nameBuffer[0] = '\0';
	discardRequest = false;
	pending = FXPENDING_NONE;
	materialRequest = false;
	idStr::Copynz( materialFilter, "particles", sizeof( materialFilter ) );
	materialListCount = -1;
}

/*
===============================================================================

	The edited decl

===============================================================================
*/

/*
====================
EditedDecl
====================
*/
static idDeclParticle *EditedDecl( void ) {
	if ( !fx->name.Length() ) {
		return NULL;
	}
	// looked up every time: a reload of the decls may replace what an old pointer saw
	const idDecl *decl = declManager->FindType( DECL_PARTICLE, fx->name, false );
	return decl ? const_cast<idDeclParticle *>( static_cast<const idDeclParticle *>( decl ) ) : NULL;
}

/*
====================
StageBounds

	idDeclParticle::GetStageBounds is private, so the same sampling is done here (with fewer
	samples, since it runs while a value is dragged) to keep culling and framing right.
====================
*/
static void StageBounds( idParticleStage *stage ) {
	stage->bounds.Clear();
	renderEntity_t renderEntity;
	memset( &renderEntity, 0, sizeof( renderEntity ) );
	renderEntity.axis = mat3_identity;
	renderView_t renderView;
	memset( &renderView, 0, sizeof( renderView ) );
	renderView.viewaxis = mat3_identity;

	particleGen_t g;
	g.renderEnt = &renderEntity;
	g.renderView = &renderView;
	g.origin.Zero();
	g.axis = mat3_identity;

	idRandom steppingRandom;
	steppingRandom.SetSeed( 0 );
	const int maxMsec = (int)( stage->particleLife * 1000 );
	for ( int i = 0; i < 160 && maxMsec > 0; i++ ) {
		g.random = g.originalRandom = steppingRandom;
		for ( int inCycleTime = 0; inCycleTime < maxMsec; inCycleTime += 33 ) {
			if ( inCycleTime + 33 > maxMsec ) {
				inCycleTime = maxMsec - 1;
			}
			g.frac = (float)inCycleTime / ( stage->particleLife * 1000 );
			g.age = inCycleTime * 0.001f;
			idVec3 origin;
			stage->ParticleOrigin( &g, origin );
			stage->bounds.AddPoint( origin );
		}
		steppingRandom.RandomInt();	// a different particle each time
	}
	if ( stage->bounds.IsCleared() ) {
		stage->bounds.AddPoint( stage->offset );
	}

	float maxSize = 0.0f;
	for ( float f = 0.0f; f <= 1.0f; f += 1.0f / 64 ) {
		float size = stage->size.Eval( f, steppingRandom );
		const float aspect = stage->aspect.Eval( f, steppingRandom );
		if ( aspect > 1.0f ) {
			size *= aspect;
		}
		maxSize = Max( maxSize, size );
	}
	stage->bounds.ExpandSelf( maxSize + 8.0f + stage->boundsExpansion );
}

/*
====================
DeclChanged

	After any change to the decl's stages: derived values, the preview and the map's emitters
====================
*/
static void DeclChanged( idDeclParticle *decl, bool reframe ) {
	decl->bounds.Clear();
	for ( int i = 0; i < decl->stages.Num(); i++ ) {
		idParticleStage *s = decl->stages[i];
		s->cycleMsec = (int)( ( s->particleLife + s->deadTime ) * 1000 );
		StageBounds( s );
		decl->bounds.AddBounds( s->bounds );
	}
	if ( decl->bounds.IsCleared() || decl->bounds.GetVolume() <= 0.1f ) {
		decl->bounds = idBounds( vec3_origin ).Expand( 8.0f );
	}
	// particle models cache one surface per stage sized for its count, so every user is rebuilt
	fx->preview.SetModel( renderModelManager->FindModel( va( "%s.prt", decl->GetName() ) ), NULL, reframe );
	Studio_ParticleChanged( decl->GetName() );
}

/*
====================
Capture
====================
*/
static void Capture( idDeclParticle *decl, fxEdSnapshot_t &out ) {
	out.stages.Clear();
	for ( int i = 0; i < decl->stages.Num(); i++ ) {
		out.stages.Append( *decl->stages[i] );
	}
	out.depthHack = decl->depthHack;
}

/*
====================
Restore
====================
*/
static void Restore( idDeclParticle *decl, const fxEdSnapshot_t &in ) {
	decl->stages.DeleteContents( true );
	for ( int i = 0; i < in.stages.Num(); i++ ) {
		idParticleStage *s = new idParticleStage;
		*s = in.stages[i];
		decl->stages.Append( s );
	}
	decl->depthHack = in.depthHack;
	fx->stage = idMath::ClampInt( 0, Max( decl->stages.Num() - 1, 0 ), fx->stage );
	DeclChanged( decl, false );
}

/*
====================
Edited
====================
*/
static void Edited( idDeclParticle *decl ) {
	fx->modified = true;
	fx->editedSinceSnapshot = true;
	DeclChanged( decl, false );
}

/*
====================
CommitUndo
====================
*/
static void CommitUndo( bool force ) {
	if ( !fx->editedSinceSnapshot || ( !force && ImGui::IsAnyItemActive() ) ) {
		return;
	}
	idDeclParticle *decl = EditedDecl();
	if ( !decl ) {
		return;
	}
	fx->undo.Append( fx->snapshot );
	if ( fx->undo.Num() > FXED_UNDO_STEPS ) {
		fx->undo.RemoveIndex( 0 );
	}
	fx->redo.Clear();
	Capture( decl, fx->snapshot );
	fx->editedSinceSnapshot = false;
}

/*
====================
UndoRedo
====================
*/
static void UndoRedo( bool isRedo ) {
	idDeclParticle *decl = EditedDecl();
	if ( !decl ) {
		return;
	}
	CommitUndo( true );
	idList<fxEdSnapshot_t> &from = isRedo ? fx->redo : fx->undo;
	idList<fxEdSnapshot_t> &to = isRedo ? fx->undo : fx->redo;
	if ( !from.Num() ) {
		return;
	}
	fxEdSnapshot_t current;
	Capture( decl, current );
	to.Append( current );
	Restore( decl, from[ from.Num() - 1 ] );
	from.RemoveIndex( from.Num() - 1 );
	Capture( decl, fx->snapshot );
	fx->modified = true;
	ImGui::ClearActiveID();
}

/*
====================
ResetUndo
====================
*/
static void ResetUndo( idDeclParticle *decl ) {
	fx->undo.Clear();
	fx->redo.Clear();
	fx->editedSinceSnapshot = false;
	if ( decl ) {
		Capture( decl, fx->snapshot );
	}
}

/*
====================
OpenParticle
====================
*/
static bool OpenParticle( const char *name ) {
	const idDecl *decl = declManager->FindType( DECL_PARTICLE, name, false );
	if ( !decl ) {
		Studio_Message( true, "there is no particle effect %s", name );
		return false;
	}
	fx->name = decl->GetName();
	fx->modified = false;
	fx->stage = 0;
	idDeclParticle *prt = EditedDecl();
	ResetUndo( prt );
	fx->preview.Restart();
	DeclChanged( prt, true );
	ImGui::ClearActiveID();
	return true;
}

/*
====================
RevertParticle

	Throws away the in-memory edits: the decl is parsed again from its saved text
====================
*/
static void RevertParticle( void ) {
	idDeclParticle *decl = EditedDecl();
	if ( !decl ) {
		return;
	}
	decl->Invalidate();
	decl = EditedDecl();
	fx->modified = false;
	if ( decl ) {
		fx->stage = idMath::ClampInt( 0, Max( decl->stages.Num() - 1, 0 ), fx->stage );
		ResetUndo( decl );
		DeclChanged( decl, false );
	}
	ImGui::ClearActiveID();
}

/*
====================
SaveParticle
====================
*/
static bool SaveParticle( void ) {
	idDeclParticle *decl = EditedDecl();
	if ( !decl ) {
		return false;
	}
	for ( int i = 0; i < decl->stages.Num(); i++ ) {
		if ( !decl->stages[i]->material ) {
			decl->stages[i]->material = declManager->FindMaterial( "_default" );	// the writer needs one
		}
	}
	decl->Save();	// rebuilds the text from the stages and writes it into the decl's own file
	fx->modified = false;
	Studio_Message( false, "saved %s to %s", decl->GetName(), decl->GetFileName() );
	return true;
}

/*
====================
CleanParticleName
====================
*/
static idStr CleanParticleName( const char *in ) {
	idStr n = in;
	n.StripLeading( ' ' );
	n.StripTrailing( ' ' );
	n.Replace( " ", "_" );
	n.BackSlashesToSlashes();
	n.StripFileExtension();
	return n;
}

/*
====================
CreateParticle

	"New" makes a one stage effect, "Save as" copies the edited one under the new name
====================
*/
static bool CreateParticle( const char *rawName, bool copyCurrent ) {
	const idStr name = CleanParticleName( rawName );
	if ( !name.Length() || name.Find( '"' ) >= 0 || name.Find( '{' ) >= 0 ) {
		Studio_Message( true, "give the effect a name without spaces, like mylevel_sparks" );
		return false;
	}
	if ( declManager->FindType( DECL_PARTICLE, name, false ) ) {
		Studio_Message( true, "there already is a particle effect %s", name.c_str() );
		return false;
	}
	idDeclParticle *source = copyCurrent ? EditedDecl() : NULL;
	fxEdSnapshot_t copy;
	if ( source ) {
		Capture( source, copy );
	}

	declManager->CreateNewDecl( DECL_PARTICLE, name, studio_particleFile.GetString() );
	const idDecl *created = declManager->FindType( DECL_PARTICLE, name, false );	// parses the default definition
	if ( !created ) {
		Studio_Message( true, "couldn't create %s", name.c_str() );
		return false;
	}
	idDeclParticle *decl = const_cast<idDeclParticle *>( static_cast<const idDeclParticle *>( created ) );
	if ( source ) {
		decl->stages.DeleteContents( true );
		for ( int i = 0; i < copy.stages.Num(); i++ ) {
			idParticleStage *s = new idParticleStage;
			*s = copy.stages[i];
			decl->stages.Append( s );
		}
		decl->depthHack = copy.depthHack;
		// the original keeps what it had on disk; its edits went into the copy
		if ( fx->modified ) {
			source->Invalidate();
			Studio_ParticleChanged( source->GetName() );
		}
	} else if ( decl->stages.Num() ) {
		// a visible start: a soft upward puff instead of the default definition's single point
		idParticleStage *s = decl->stages[0];
		s->Default();
		s->material = declManager->FindMaterial( "_default" );
		s->totalParticles = 30;
		s->particleLife = 2.0f;
		s->speed.from = s->speed.to = 40.0f;
		s->size.from = 4.0f;
		s->size.to = 12.0f;
		s->gravity = -10.0f;
		s->fadeOutFraction = 0.5f;
		s->fadeInFraction = 0.1f;
	}
	fx->name = decl->GetName();
	fx->stage = 0;
	DeclChanged( decl, true );
	SaveParticle();
	ResetUndo( decl );
	fx->listCount = -1;
	return true;
}

/*
===============================================================================

	UI

===============================================================================
*/

/*
====================
ParticleParm
====================
*/
static bool ParticleParm( const char *label, idParticleParm &parm, float speed, float minValue, float maxValue, const char *help ) {
	bool changed = false;
	ImGui::PushID( label );
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( label );
	if ( help && ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "%s", help );
	}
	ImGui::SameLine( 130.0f );
	if ( parm.table ) {
		// a table from a .tbl decl: kept unless replaced by plain numbers
		ImGui::TextDisabled( "table %s", parm.table->GetName() );
		ImGui::SameLine();
		if ( ImGui::SmallButton( "Use numbers" ) ) {
			parm.table = NULL;
			changed = true;
		}
	} else {
		float v[2] = { parm.from, parm.to };
		ImGui::SetNextItemWidth( 220.0f );
		if ( ImGui::DragFloat2( "##ft", v, speed, minValue, maxValue, "%.2f" ) ) {
			parm.from = v[0];
			parm.to = v[1];
			changed = true;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "At the start and at the end of each particle's life" );
		}
	}
	ImGui::PopID();
	return changed;
}

/*
====================
Labeled
====================
*/
static bool Labeled( const char *label, const char *help ) {
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted( label );
	if ( help && ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "%s", help );
	}
	ImGui::SameLine( 130.0f );
	ImGui::SetNextItemWidth( 220.0f );
	return true;
}

/*
====================
DrawStage
====================
*/
static bool DrawStage( idDeclParticle *decl, idParticleStage *s ) {
	bool changed = false;

	if ( ImGui::CollapsingHeader( "Emission", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		Labeled( "Material", "What each particle is drawn with" );
		idStr mat = s->material ? s->material->GetName() : "";
		ImGui::SetNextItemWidth( Max( ImGui::GetContentRegionAvail().x - 150.0f, 120.0f ) );
		if ( Studio_InputString( "##material", mat, false, 0.0f, ImGuiInputTextFlags_EnterReturnsTrue ) ) {
			mat.StripLeading( ' ' );
			mat.StripTrailing( ' ' );
			s->material = declManager->FindMaterial( mat );
			changed = true;
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Browse" ) ) {
			fx->materialRequest = true;
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Use picked" ) ) {
			s->material = declManager->FindMaterial( Studio_PickedMaterial() );
			changed = true;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "The material picked in the Materials tab: %s", Studio_PickedMaterial() );
		}
		Labeled( "Count", "How many particles are alive in one cycle" );
		changed |= ImGui::DragInt( "##count", &s->totalParticles, 1.0f, 1, FXED_MAX_PARTICLES, "%d", ImGuiSliderFlags_AlwaysClamp );
		Labeled( "Life", "Seconds each particle lives" );
		changed |= ImGui::DragFloat( "##life", &s->particleLife, 0.01f, 0.01f, 60.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp );
		Labeled( "Cycles", "How many times the stage repeats: 0 = forever" );
		changed |= ImGui::DragFloat( "##cycles", &s->cycles, 0.05f, 0.0f, 1000.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp );
		Labeled( "Bunching", "0 = all particles come out at once, 1 = spread evenly over the cycle" );
		changed |= ImGui::SliderFloat( "##bunching", &s->spawnBunching, 0.0f, 1.0f, "%.2f" );
		Labeled( "Start delay", "Seconds after the effect starts before this stage begins" );
		changed |= ImGui::DragFloat( "##timeoffset", &s->timeOffset, 0.01f, 0.0f, 60.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp );
		Labeled( "Dead time", "Seconds a particle waits after its life before it comes back" );
		changed |= ImGui::DragFloat( "##deadtime", &s->deadTime, 0.01f, 0.0f, 60.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp );
	}

	if ( ImGui::CollapsingHeader( "Spawn area and motion", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		int dist = idMath::ClampInt( 0, 2, (int)s->distributionType );
		Labeled( "Spawn area", "Where particles appear" );
		if ( ImGui::Combo( "##dist", &dist, fxDistributionNames, 3 ) ) {
			s->distributionType = (prtDistribution_t)dist;
			changed = true;
		}
		Labeled( dist == 1 ? "Size, ring" : "Size", dist == 1 ? "Size on X, Y, Z; ring 0 fills the cylinder, 0.9 uses only its outer tenth" : "Size on X, Y and Z" );
		if ( fxDistributionParms[ dist ] == 4 ) {
			changed |= ImGui::DragFloat4( "##distparms", s->distributionParms, 0.25f, 0.0f, 4096.0f, "%.1f" );
		} else {
			changed |= ImGui::DragFloat3( "##distparms", s->distributionParms, 0.25f, 0.0f, 4096.0f, "%.1f" );
		}
		Labeled( "Random spread", "Spread particles randomly over the area instead of in order" );
		changed |= ImGui::Checkbox( "##randomdist", &s->randomDistribution );
		Labeled( "Offset", "Moves the spawn area away from the emitter" );
		changed |= ImGui::DragFloat3( "##offset", s->offset.ToFloatPtr(), 0.25f, -4096.0f, 4096.0f, "%.1f" );

		int dir = idMath::ClampInt( 0, 1, (int)s->directionType );
		Labeled( "Direction", "Cone: within an angle of straight up; Outward: away from the emitter" );
		if ( ImGui::Combo( "##dir", &dir, fxDirectionNames, 2 ) ) {
			s->directionType = (prtDirection_t)dir;
			changed = true;
		}
		Labeled( dir == 0 ? "Cone angle" : "Upward bias", dir == 0 ? "Degrees from straight up: 0 = a line, 180 = every direction" : "Pushes outward particles up" );
		changed |= ImGui::DragFloat( "##dirparm", &s->directionParms[0], 0.5f, dir == 0 ? 0.0f : -1000.0f, dir == 0 ? 180.0f : 1000.0f, "%.1f" );
		changed |= ParticleParm( "Speed", s->speed, 0.5f, -10000.0f, 10000.0f, "Units per second" );
		Labeled( "Gravity", "Units per second squared; negative floats up" );
		changed |= ImGui::DragFloat( "##gravity", &s->gravity, 0.5f, -10000.0f, 10000.0f, "%.1f" );
		ImGui::SameLine();
		changed |= ImGui::Checkbox( "World", &s->worldGravity );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Gravity pulls down in the world, not along the emitter's own axis" );
		}

		int path = idMath::ClampInt( 0, 4, (int)s->customPathType );
		Labeled( "Path", "Special motion that replaces the spawn area and direction" );
		if ( ImGui::Combo( "##path", &path, fxCustomPathNames, 5 ) ) {
			s->customPathType = (prtCustomPth_t)path;
			changed = true;
		}
		for ( int i = 0; i < fxCustomPathParms[ path ]; i++ ) {
			ImGui::PushID( i );
			Labeled( fxCustomPathParmNames[ path ][ i ], NULL );
			changed |= ImGui::DragFloat( "##pathparm", &s->customPathParms[i], 0.1f, -10000.0f, 10000.0f, "%.2f" );
			ImGui::PopID();
		}
	}

	if ( ImGui::CollapsingHeader( "Look", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		int orient = idMath::ClampInt( 0, 4, (int)s->orientation );
		Labeled( "Orientation", "Which way each particle's quad faces" );
		if ( ImGui::Combo( "##orient", &orient, fxOrientationNames, 5 ) ) {
			s->orientation = (prtOrientation_t)orient;
			changed = true;
		}
		if ( orient == POR_AIMED ) {
			Labeled( "Trails", "Extra quads behind each particle (more = smoother streaks)" );
			float trails = s->orientationParms[0];
			if ( ImGui::DragFloat( "##trails", &trails, 0.1f, 0.0f, 32.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp ) ) {
				s->orientationParms[0] = idMath::Floor( trails );
				changed = true;
			}
			Labeled( "Trail time", "Seconds the streak reaches back" );
			changed |= ImGui::DragFloat( "##trailtime", &s->orientationParms[1], 0.005f, 0.0f, 10.0f, "%.3f s", ImGuiSliderFlags_AlwaysClamp );
		}
		changed |= ParticleParm( "Size", s->size, 0.1f, 0.0f, 4096.0f, "Width in units" );
		changed |= ParticleParm( "Aspect", s->aspect, 0.01f, 0.01f, 64.0f, "Height divided by width" );
		changed |= ParticleParm( "Spin", s->rotationSpeed, 0.5f, -3600.0f, 3600.0f, "Degrees per second; half the particles turn the other way" );
		Labeled( "Start angle", "Degrees; 0 = a random angle for each particle" );
		changed |= ImGui::DragFloat( "##angle", &s->initialAngle, 0.5f, 0.0f, 360.0f, "%.1f" );
		Labeled( "Frames", "Animation frames side by side in the image; 0 = no animation" );
		changed |= ImGui::DragInt( "##frames", &s->animationFrames, 0.1f, 0, 64, "%d", ImGuiSliderFlags_AlwaysClamp );
		if ( s->animationFrames > 1 ) {
			Labeled( "Frame rate", "Frames per second; 0 = once over each particle's life" );
			changed |= ImGui::DragFloat( "##framerate", &s->animationRate, 0.1f, 0.0f, 120.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp );
		}
	}

	if ( ImGui::CollapsingHeader( "Colour and fading", ImGuiTreeNodeFlags_DefaultOpen ) ) {
		Labeled( "Colour", NULL );
		changed |= ImGui::ColorEdit4( "##color", s->color.ToFloatPtr(), ImGuiColorEditFlags_Float );
		Labeled( "Fade to", "The colour particles fade to: 0 0 0 0 for additive materials, 1 1 1 0 for blended ones" );
		changed |= ImGui::ColorEdit4( "##fadecolor", s->fadeColor.ToFloatPtr(), ImGuiColorEditFlags_Float );
		Labeled( "Fade in", "Part of the life spent fading in" );
		changed |= ImGui::SliderFloat( "##fadein", &s->fadeInFraction, 0.0f, 1.0f, "%.2f" );
		Labeled( "Fade out", "Part of the life spent fading out" );
		changed |= ImGui::SliderFloat( "##fadeout", &s->fadeOutFraction, 0.0f, 1.0f, "%.2f" );
		Labeled( "Fade by index", "Later particles of a cycle fade more" );
		changed |= ImGui::SliderFloat( "##fadeindex", &s->fadeIndexFraction, 0.0f, 1.0f, "%.2f" );
		Labeled( "Entity colour", "Use the emitter's colour (its _color key) instead" );
		changed |= ImGui::Checkbox( "##entitycolor", &s->entityColor );
	}

	if ( ImGui::CollapsingHeader( "Advanced" ) ) {
		Labeled( "Bounds expansion", "Extra culling size, for effects that vanish at the screen edge" );
		changed |= ImGui::DragFloat( "##boundsexp", &s->boundsExpansion, 0.5f, 0.0f, 4096.0f, "%.1f" );
		Labeled( "Depth hack", "Whole effect: pulls it towards the camera so it shows through nearby walls (weapons)" );
		changed |= ImGui::DragFloat( "##depthhack", &decl->depthHack, 0.001f, 0.0f, 1.0f, "%.3f" );
	}
	return changed;
}

/*
====================
RefreshList
====================
*/
static void RefreshList( void ) {
	const int count = declManager->GetNumDecls( DECL_PARTICLE );
	if ( count == fx->listCount && fx->listFilter == fx->filter ) {
		return;
	}
	fx->listCount = count;
	fx->listFilter = fx->filter;
	fx->list.Clear();
	for ( int i = 0; i < count; i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_PARTICLE, i, false );
		if ( decl && ( !fx->filter[0] || idStr::FindText( decl->GetName(), fx->filter, false ) >= 0 ) ) {
			fx->list.Append( i );
		}
	}
}

/*
====================
Request
====================
*/
static void Request( fxEdPending_t what, const char *name ) {
	fx->pending = what;
	fx->pendingName = name;
	if ( fx->modified ) {
		fx->discardRequest = true;
		return;
	}
	if ( what == FXPENDING_OPEN ) {
		OpenParticle( name );
	}
	fx->pending = FXPENDING_NONE;
}

/*
====================
RunPending
====================
*/
static void RunPending( void ) {
	if ( fx->pending == FXPENDING_OPEN ) {
		OpenParticle( fx->pendingName );
	}
	fx->pending = FXPENDING_NONE;
}

/*
====================
DrawParticleList
====================
*/
static void DrawParticleList( void ) {
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##fxfilter", "Filter effects", fx->filter, sizeof( fx->filter ) );
	RefreshList();
	ImGui::BeginChild( "##fxlist", ImVec2( 0, 0 ), ImGuiChildFlags_Borders );
	ImGuiListClipper clipper;
	clipper.Begin( fx->list.Num() );
	while ( clipper.Step() ) {
		for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
			const idDecl *decl = declManager->DeclByIndex( DECL_PARTICLE, fx->list[ row ], false );
			if ( !decl ) {
				continue;
			}
			ImGui::PushID( row );
			const bool current = !fx->name.Icmp( decl->GetName() );
			if ( ImGui::Selectable( decl->GetName(), current ) && !current ) {
				Request( FXPENDING_OPEN, decl->GetName() );
			}
			ImGui::PopID();
		}
	}
	clipper.End();
	ImGui::EndChild();
}

/*
====================
DrawStageList
====================
*/
static void DrawStageList( idDeclParticle *decl ) {
	bool changed = false;
	ImGui::BeginChild( "##stages", ImVec2( 0, ImGui::GetFrameHeightWithSpacing() * Min( Max( decl->stages.Num(), 2 ), 5 ) + 8.0f ), ImGuiChildFlags_Borders );
	for ( int i = 0; i < decl->stages.Num(); i++ ) {
		idParticleStage *s = decl->stages[i];
		ImGui::PushID( i );
		bool visible = !s->hidden;
		if ( ImGui::Checkbox( "##visible", &visible ) ) {
			s->hidden = !visible;
			changed = true;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Show this stage in the preview and the map (not saved)" );
		}
		ImGui::SameLine();
		const char *matName = s->material ? s->material->GetName() : "(no material)";
		if ( ImGui::Selectable( va( "Stage %d   %d x %s", i + 1, s->totalParticles, matName ), fx->stage == i ) ) {
			fx->stage = i;
		}
		ImGui::PopID();
	}
	ImGui::EndChild();
	if ( ImGui::Button( "Add stage" ) ) {
		idParticleStage *s = new idParticleStage;
		s->Default();
		decl->stages.Append( s );
		fx->stage = decl->stages.Num() - 1;
		changed = true;
	}
	const bool valid = fx->stage >= 0 && fx->stage < decl->stages.Num();
	ImGui::BeginDisabled( !valid );
	ImGui::SameLine();
	if ( ImGui::Button( "Duplicate" ) && valid ) {
		idParticleStage *s = new idParticleStage;
		*s = *decl->stages[ fx->stage ];
		decl->stages.Insert( s, fx->stage + 1 );
		fx->stage++;
		changed = true;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( decl->stages.Num() <= 1 );
	if ( ImGui::Button( "Remove" ) && valid ) {
		delete decl->stages[ fx->stage ];
		decl->stages.RemoveIndex( fx->stage );
		fx->stage = Max( 0, Min( fx->stage, decl->stages.Num() - 1 ) );
		changed = true;
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if ( ImGui::ArrowButton( "##up", ImGuiDir_Up ) && valid && fx->stage > 0 ) {
		idSwap( decl->stages[ fx->stage ], decl->stages[ fx->stage - 1 ] );
		fx->stage--;
		changed = true;
	}
	ImGui::SameLine();
	if ( ImGui::ArrowButton( "##down", ImGuiDir_Down ) && valid && fx->stage < decl->stages.Num() - 1 ) {
		idSwap( decl->stages[ fx->stage ], decl->stages[ fx->stage + 1 ] );
		fx->stage++;
		changed = true;
	}
	ImGui::EndDisabled();
	if ( changed ) {
		Edited( decl );
	}
}

/*
====================
RefreshMaterialList
====================
*/
static void RefreshMaterialList( void ) {
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	if ( count == fx->materialListCount && fx->materialListFilter == fx->materialFilter ) {
		return;
	}
	fx->materialListCount = count;
	fx->materialListFilter = fx->materialFilter;
	fx->materialList.Clear();
	for ( int i = 0; i < count; i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if ( decl && decl->GetName()[0] != '_' && ( !fx->materialFilter[0] || idStr::FindText( decl->GetName(), fx->materialFilter, false ) >= 0 ) ) {
			fx->materialList.Append( i );
		}
	}
}

/*
====================
DrawPopups
====================
*/
static void DrawPopups( idDeclParticle *decl ) {
	if ( fx->nameRequest ) {
		fx->nameRequest = false;
		ImGui::OpenPopup( "Effect name##fxed" );
	}
	if ( ImGui::BeginPopupModal( "Effect name##fxed", NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::TextUnformatted( fx->nameIsCopy ? "Save a copy of this effect as:" : "Name of the new effect:" );
		if ( ImGui::IsWindowAppearing() ) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth( 360.0f );
		const bool enter = ImGui::InputText( "##fxname", fx->nameBuffer, sizeof( fx->nameBuffer ), ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::TextDisabled( "Saved to %s", studio_particleFile.GetString() );
		if ( ImGui::Button( fx->nameIsCopy ? "Save copy" : "Create" ) || enter ) {
			if ( CreateParticle( fx->nameBuffer, fx->nameIsCopy ) ) {
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if ( fx->discardRequest ) {
		fx->discardRequest = false;
		ImGui::OpenPopup( "Unsaved effect##fxed" );
	}
	if ( ImGui::BeginPopupModal( "Unsaved effect##fxed", NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::Text( "%s has changes that aren't saved.", fx->name.c_str() );
		if ( ImGui::Button( "Save" ) ) {
			SaveParticle();
			RunPending();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Discard" ) ) {
			RevertParticle();
			RunPending();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			fx->pending = FXPENDING_NONE;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	if ( fx->materialRequest ) {
		fx->materialRequest = false;
		ImGui::OpenPopup( "Particle material##fxed" );
	}
	ImGui::SetNextWindowSize( ImVec2( 520.0f, 440.0f ), ImGuiCond_Appearing );
	if ( ImGui::BeginPopupModal( "Particle material##fxed", NULL ) ) {
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##matfilter", "Filter materials", fx->materialFilter, sizeof( fx->materialFilter ) );
		RefreshMaterialList();
		ImGui::BeginChild( "##matlist", ImVec2( 0, -ImGui::GetFrameHeightWithSpacing() ), ImGuiChildFlags_Borders );
		ImGuiListClipper clipper;
		clipper.Begin( fx->materialList.Num() );
		while ( clipper.Step() ) {
			for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
				const idDecl *mat = declManager->DeclByIndex( DECL_MATERIAL, fx->materialList[ row ], false );
				if ( !mat ) {
					continue;
				}
				ImGui::PushID( row );
				if ( ImGui::Selectable( mat->GetName(), false, ImGuiSelectableFlags_AllowDoubleClick ) && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					if ( decl && fx->stage >= 0 && fx->stage < decl->stages.Num() ) {
						decl->stages[ fx->stage ]->material = declManager->FindMaterial( mat->GetName() );
						Edited( decl );
					}
					ImGui::CloseCurrentPopup();
				}
				ImGui::PopID();
			}
		}
		clipper.End();
		ImGui::EndChild();
		ImGui::TextDisabled( "Double-click a material to use it" );
		ImGui::SameLine( ImGui::GetContentRegionAvail().x - 60.0f );
		if ( ImGui::Button( "Cancel" ) || ImGui::IsKeyPressed( ImGuiKey_Escape ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

/*
====================
StartNameRequest
====================
*/
static void StartNameRequest( bool copy ) {
	fx->nameIsCopy = copy;
	fx->nameRequest = true;
	const char *base = copy && fx->name.Length() ? fx->name.c_str() : "studio_fx";
	for ( int i = 1; ; i++ ) {
		const char *n = va( "%s_%d", base, i );
		if ( !declManager->FindType( DECL_PARTICLE, n, false ) ) {
			idStr::Copynz( fx->nameBuffer, n, sizeof( fx->nameBuffer ) );
			break;
		}
	}
}

/*
====================
DrawToolbarRow
====================
*/
static void DrawToolbarRow( idDeclParticle *decl ) {
	if ( ImGui::Button( "New..." ) ) {
		StartNameRequest( false );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !decl );
	if ( ImGui::Button( "Save" ) ) {
		SaveParticle();
	}
	if ( decl && ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Writes it to %s\n(Ctrl+S while this window is focused)", decl->GetFileName() );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Save as..." ) ) {
		StartNameRequest( true );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !fx->modified );
	if ( ImGui::Button( "Revert" ) ) {
		RevertParticle();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !fx->undo.Num() && !fx->editedSinceSnapshot );
	if ( ImGui::Button( "Undo" ) ) {
		UndoRedo( false );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( !fx->redo.Num() );
	if ( ImGui::Button( "Redo" ) ) {
		UndoRedo( true );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if ( ImGui::Button( "Place in map" ) && decl ) {
		Studio_PlaceParticle( decl->GetName() );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Adds a func_emitter with this effect where the camera looks" );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if ( decl ) {
		ImGui::TextUnformatted( decl->GetName() );
		ImGui::SameLine();
		if ( fx->modified ) {
			ImGui::TextColored( ImVec4( 1.0f, 0.7f, 0.3f, 1.0f ), "not saved" );
		} else {
			ImGui::TextDisabled( "saved" );
		}
	}
}

/*
===============================================================================

	Entry points

===============================================================================
*/

/*
====================
EnsureEditor
====================
*/
static void EnsureEditor( void ) {
	if ( !fx ) {
		fx = new idStudioFxEditor;
	}
}

/*
====================
StudioFxEditor_Open
====================
*/
void StudioFxEditor_Open( const char *particleName ) {
	EnsureEditor();
	fx->open = true;
	if ( particleName && particleName[0] && fx->name.Icmp( particleName ) ) {
		Request( FXPENDING_OPEN, particleName );
	}
	ImGui::SetWindowFocus( "FX Editor##studio" );
}

/*
====================
StudioFxEditor_IsOpen
====================
*/
bool StudioFxEditor_IsOpen( void ) {
	return fx && fx->open;
}

/*
====================
StudioFxEditor_HasFocus
====================
*/
bool StudioFxEditor_HasFocus( void ) {
	return fx && fx->open && fx->focused;
}

/*
====================
StudioFxEditor_Draw
====================
*/
void StudioFxEditor_Draw( void ) {
	if ( !fx || !fx->open ) {
		if ( fx ) {
			fx->focused = false;
		}
		return;
	}
	CommitUndo( false );
	idDeclParticle *decl = EditedDecl();
	ImGui::SetNextWindowSize( ImVec2( 1000.0f, 660.0f ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowPos( ImGui::GetMainViewport()->GetCenter() + ImVec2( 30.0f, 30.0f ), ImGuiCond_FirstUseEver, ImVec2( 0.5f, 0.5f ) );
	if ( !ImGui::Begin( "FX Editor##studio", &fx->open, ImGuiWindowFlags_NoCollapse ) ) {
		fx->focused = false;
		ImGui::End();
		return;
	}
	fx->focused = ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows );
	if ( fx->focused && !ImGui::IsPopupOpen( "", ImGuiPopupFlags_AnyPopupId ) && ImGui::GetIO().KeyCtrl ) {
		if ( ImGui::IsKeyPressed( ImGuiKey_Z, false ) ) {
			UndoRedo( ImGui::GetIO().KeyShift );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_Y, false ) ) {
			UndoRedo( true );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_S, false ) && decl ) {
			SaveParticle();
		}
	}

	// the Vulkan renderer's embers and sparks get their own page
	bool gpuPage = false;
	if ( ImGui::BeginTabBar( "##fxpages" ) ) {
		if ( ImGui::BeginTabItem( "Particles" ) ) {
			ImGui::EndTabItem();
		}
		if ( ImGui::BeginTabItem( "GPU Embers & Sparks" ) ) {
			gpuPage = true;
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	if ( gpuPage ) {
		StudioGpuFx_DrawPage();
		DrawPopups( decl );
		ImGui::End();
		return;
	}

	DrawToolbarRow( decl );
	ImGui::Separator();

	const float listW = 230.0f;
	const float previewW = 280.0f;
	ImGui::BeginChild( "##fxleft", ImVec2( listW, 0 ) );
	DrawParticleList();
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild( "##fxstages", ImVec2( Max( ImGui::GetContentRegionAvail().x - previewW - 12.0f, 200.0f ), 0 ) );
	if ( decl ) {
		DrawStageList( decl );
		decl = EditedDecl();
		if ( decl && fx->stage >= 0 && fx->stage < decl->stages.Num() ) {
			ImGui::Separator();
			ImGui::BeginChild( "##stageprops" );
			ImGui::PushID( fx->stage );
			if ( DrawStage( decl, decl->stages[ fx->stage ] ) ) {
				Edited( decl );
			}
			ImGui::PopID();
			ImGui::EndChild();
		}
	} else {
		ImGui::TextDisabled( "Pick an effect on the left, or make one with New." );
	}
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginGroup();
	fx->preview.DrawWidget( previewW - 16.0f, "pick an effect" );
	if ( ImGui::Button( "Restart" ) ) {
		fx->preview.Restart();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 120.0f );
	ImGui::ColorEdit3( "Light", fx->preview.lightColor.ToFloatPtr(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR );
	if ( decl ) {
		const idVec3 size = decl->bounds[1] - decl->bounds[0];
		ImGui::TextDisabled( "Size %.0f x %.0f x %.0f", size.x, size.y, size.z );
	}
	ImGui::EndGroup();

	DrawPopups( decl );
	ImGui::End();
}

/*
====================
StudioFxEditor_RenderPreview
====================
*/
void StudioFxEditor_RenderPreview( void ) {
	if ( fx && fx->open ) {
		fx->preview.Render();
	}
}

/*
====================
StudioFxEditor_ReleasePreview
====================
*/
void StudioFxEditor_ReleasePreview( void ) {
	if ( fx ) {
		fx->preview.Free();
		fx->focused = false;
	}
}

/*
====================
StudioFxEditor_Shutdown
====================
*/
void StudioFxEditor_Shutdown( void ) {
	if ( !fx ) {
		return;
	}
	fx->preview.Free();
	fx->preview.DropModel();
	delete fx;
	fx = NULL;
}

#endif // ImGui available
