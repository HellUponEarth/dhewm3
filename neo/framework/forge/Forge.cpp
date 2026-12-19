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

// Code Modification - Forge Editor
// Forge editor: editor mode state, ImGui panels, 3D and grid views, gizmos and play-testing.

#include "framework/forge/Forge.h"

#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"

#if defined( IMGUI_DISABLE ) || defined( ID_DEDICATED )

/*
===============================================================================

	Builds without Dear ImGui: Forge needs ImGui for all of its UI.

===============================================================================
*/

static void Forge_f( const idCmdArgs &args ) {
	common->Printf( "Forge needs a build with Dear ImGui (IMGUI=ON).\n" );
}

void Forge_RegisterCommands( void ) {
	cmdSystem->AddCommand( "forge", Forge_f, CMD_FL_TOOL, "opens the Forge level editor" );
}
void Forge_Shutdown( void ) {}
bool Forge_IsEditing( void ) { return false; }
bool Forge_IsPlaytesting( void ) { return false; }
void Forge_DrawUI( void ) {}
void Forge_DrawScene( void ) {}
bool Forge_PlaytestKey( bool isF8 ) { return false; }

#else // ImGui available

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/forge/ForgeLocal.h"

#include "idlib/math/Rotation.h"
#include "framework/DeclManager.h"
#include "framework/DeclEntityDef.h"
#include "framework/FileSystem.h"
#include "framework/Game.h"
#include "framework/Session_local.h"
#include "framework/Console.h"
#include "renderer/tr_local.h"
#include "renderer/ModelManager.h"
#include "sys/sys_imgui.h"
#include "libs/imgui/imgui_internal.h"

static idCVar forge_fov( "forge_fov", "90", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT, "Forge editor: horizontal field of view of the 3D view", 40.0f, 140.0f );
static idCVar forge_cameraSpeed( "forge_cameraSpeed", "400", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT, "Forge editor: fly speed of the 3D camera in units per second", 10.0f, 10000.0f );
static idCVar forge_unlitMaterial( "forge_unlitMaterial", "lights/ambientLight", CVAR_SYSTEM | CVAR_ARCHIVE, "Forge editor: light material used to light the scene evenly in Unlit mode" );
static idCVar forge_textureLock( "forge_textureLock", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL, "Forge editor: keep brush textures in place when brushes or brush entities move" );
static idCVar forge_maxGridLines( "forge_maxGridLines", "12000", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"Forge editor: most outline lines one grid view draws per frame (ImGui's OpenGL 2 backend needs each view below 64k vertices)", 1000, 15000 );

/*
===============================================================================

	Editor state

===============================================================================
*/

enum forgeState_t {
	FS_CLOSED,
	FS_EDITING,
	FS_PLAYTEST
};

enum forgeTool_t {
	TOOL_SELECT,
	TOOL_MOVE,
	TOOL_ROTATE,
	TOOL_SCALE
};

enum forgeViewType_t {
	VIEW_3D,
	VIEW_TOP,		// X right, Y up
	VIEW_FRONT,		// X right, Z up
	VIEW_SIDE		// Y right, Z up
};

enum forgeHandle_t {
	HANDLE_NONE = -1,
	HANDLE_X, HANDLE_Y, HANDLE_Z,			// axis
	HANDLE_YZ, HANDLE_XZ, HANDLE_XY,		// plane (named by the plane, index = its normal axis + 3)
	HANDLE_SCREEN							// centre: screen plane move / uniform scale
};

struct forgeSel_t {
	int					uid;
	int					brush;		// -1 = the whole entity, else a worldspawn brush index
};

struct forgeRect_t {
	ImVec2				min, max;
	float				Width( void ) const { return max.x - min.x; }
	float				Height( void ) const { return max.y - min.y; }
	ImVec2				Center( void ) const { return ImVec2( ( min.x + max.x ) * 0.5f, ( min.y + max.y ) * 0.5f ); }
	bool				Contains( const ImVec2 &p ) const { return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y; }
};

struct forgeOrtho_t {
	forgeViewType_t		type;
	idVec2				center;		// world units on the view's two axes
	float				zoom;		// pixels per unit
};

// camera of the 3D view, as of the last UI frame (the scene is rendered with exactly this)
struct forgeCamera_t {
	idVec3				origin;
	float				yaw, pitch;
	idMat3				axis;
	float				fovX, fovY;
	forgeRect_t			rect;
};

// state of a gizmo or grid-view drag, applied from the start state every frame so nothing accumulates
struct forgeDrag_t {
	bool				active;
	forgeHandle_t		handle;
	forgeTool_t			tool;
	int					view;			// -1 = 3D view, else the grid view index
	idVec3				pivot;
	idVec3				axisDir;		// axis or plane normal of the handle
	idVec3				startHit;		// where the drag started on the axis/plane
	float				startParam;
	ImVec2				startMouse;
	idList<forgeSel_t>	items;
	idList<forgeEntityData_t> startData;	// one per entity touched (see entityUids)
	idList<int>			entityUids;
	idMat3				gizmoAxis;
};

struct forgeMessage_t {
	idStr				text;
	bool				error;
};

class forgeEditor {
public:
	forgeState_t		state;
	forgeDoc			doc;
	forgeScene			scene;
	idList<forgeSel_t>	selection;

	forgeCamera_t		cam;
	forgeTool_t			tool;
	bool				localSpace;
	int					gridPower;		// grid size = 1 << gridPower
	bool				snap;
	float				rotateSnap;
	bool				lit;
	bool				fourViews;
	float				leftWidth, rightWidth, bottomHeight;
	bool				showOutliner, showInspector, showBottom;
	forgeOrtho_t		ortho[3];
	bool				flying;
	bool				orbiting;
	bool				panning3D;
	forgeDrag_t			drag;
	ImVec2				pressMouse;
	int					pressView;		// -2 none, -1 3D, 0..2 grid views
	bool				pressOnSelection;

	idStrList			hiddenLayers;
	idStrList			lockedLayers;
	qhandle_t			unlitLight;

	// UI scratch
	char				outlinerFilter[64];
	char				paletteFilter[64];
	char				newLayerName[64];
	char				saveAsName[256];
	char				openFilter[128];
	idStrList			mapList;
	idStrList			entityClasses;
	int					paletteSelected;
	idList<forgeMessage_t> messages;
	int					pendingAction;	// what to do after "discard changes?" is answered
	idStr				pendingMap;
	bool				openPopupRequest[4];
	bool				playFromCamera;
	int					playBuildTime;
	idStr				playMap;

						forgeEditor( void );

	int					GridSize( void ) const { return 1 << gridPower; }
	void				Message( bool error, const char *fmt, ... ) id_attribute((format(printf,3,4)));
};

static forgeEditor *fe = NULL;

enum {
	POPUP_OPEN,
	POPUP_SAVEAS,
	POPUP_DISCARD,
	POPUP_HELP
};

enum {
	ACTION_NONE,
	ACTION_NEW,
	ACTION_OPEN,
	ACTION_EXIT
};

forgeEditor::forgeEditor( void ) {
	state = FS_CLOSED;
	cam.origin.Set( -256.0f, 0.0f, 128.0f );
	cam.yaw = 0.0f;
	cam.pitch = 15.0f;
	cam.axis.Identity();
	cam.fovX = cam.fovY = 90.0f;
	cam.rect.min = cam.rect.max = ImVec2( 0, 0 );
	tool = TOOL_MOVE;
	localSpace = false;
	gridPower = 3;
	snap = true;
	rotateSnap = 15.0f;
	lit = true;
	fourViews = false;
	leftWidth = 260.0f;
	rightWidth = 320.0f;
	bottomHeight = 190.0f;
	showOutliner = showInspector = showBottom = true;
	for ( int i = 0; i < 3; i++ ) {
		ortho[i].type = (forgeViewType_t)( VIEW_TOP + i );
		ortho[i].center.Zero();
		ortho[i].zoom = 0.5f;
	}
	flying = orbiting = panning3D = false;
	drag.active = false;
	pressView = -2;
	pressOnSelection = false;
	unlitLight = -1;
	outlinerFilter[0] = paletteFilter[0] = newLayerName[0] = saveAsName[0] = openFilter[0] = '\0';
	paletteSelected = -1;
	pendingAction = ACTION_NONE;
	memset( openPopupRequest, 0, sizeof( openPopupRequest ) );
	playFromCamera = false;
	playBuildTime = 0;
}

void forgeEditor::Message( bool error, const char *fmt, ... ) {
	va_list argptr;
	char text[1024];
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	forgeMessage_t &m = messages.Alloc();
	m.text = text;
	m.error = error;
	if ( messages.Num() > 200 ) {
		messages.RemoveIndex( 0 );
	}
	if ( error ) {
		common->Warning( "Forge: %s", text );
	} else {
		common->Printf( "Forge: %s\n", text );
	}
}

/*
===============================================================================

	Small helpers

===============================================================================
*/

static float SnapValue( float v, float grid ) {
	return idMath::Floor( v / grid + 0.5f ) * grid;
}

static idVec3 SnapVec( const idVec3 &v, float grid ) {
	return idVec3( SnapValue( v.x, grid ), SnapValue( v.y, grid ), SnapValue( v.z, grid ) );
}

static ImU32 ColorU32( const idVec4 &c ) {
	return ImGui::ColorConvertFloat4ToU32( ImVec4( c.x, c.y, c.z, c.w ) );
}

static const ImU32 COLOR_SELECTED	= IM_COL32( 255, 150, 40, 255 );
static const ImU32 COLOR_HOVER		= IM_COL32( 255, 230, 60, 255 );
static const ImU32 COLOR_BRUSH		= IM_COL32( 170, 178, 190, 255 );
static const ImU32 COLOR_BRUSH_ENT	= IM_COL32( 90, 170, 255, 255 );
static const ImU32 COLOR_AXIS[3]	= { IM_COL32( 235, 70, 70, 255 ), IM_COL32( 90, 210, 90, 255 ), IM_COL32( 80, 140, 255, 255 ) };

static bool IsLayerHidden( const char *layer ) {
	return fe->hiddenLayers.FindIndex( layer ) >= 0;
}

static bool IsLayerLocked( const char *layer ) {
	return fe->lockedLayers.FindIndex( layer ) >= 0;
}

static bool Selectable( const forgeEntity *ent ) {
	return ent->shown && !IsLayerLocked( ent->Layer() );
}

static bool IsSelected( int uid, int brush ) {
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].uid == uid && fe->selection[i].brush == brush ) {
			return true;
		}
	}
	return false;
}

static bool IsEntitySelected( int uid ) {
	return IsSelected( uid, -1 );
}

static void ClearSelection( void ) {
	fe->selection.Clear();
}

static void SelectItem( int uid, int brush, bool add, bool toggle ) {
	if ( !add && !toggle ) {
		ClearSelection();
	}
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].uid == uid && fe->selection[i].brush == brush ) {
			if ( toggle ) {
				fe->selection.RemoveIndex( i );
			}
			return;
		}
	}
	forgeSel_t s;
	s.uid = uid;
	s.brush = brush;
	fe->selection.Append( s );
}

// drops selection entries whose entity or brush no longer exists (after undo, delete, load)
static void ValidateSelection( void ) {
	for ( int i = fe->selection.Num() - 1; i >= 0; i-- ) {
		const forgeSel_t &s = fe->selection[i];
		forgeEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent || ( s.brush >= 0 && s.brush >= ent->data.brushes.Num() ) || ( s.brush < 0 && ent->IsWorld() ) ) {
			fe->selection.RemoveIndex( i );
		}
	}
}

static forgeEntity *SingleSelectedEntity( void ) {
	if ( fe->selection.Num() != 1 || fe->selection[0].brush >= 0 ) {
		return NULL;
	}
	return fe->doc.FindByUid( fe->selection[0].uid );
}

// world-space bounds of one selection item
static idBounds ItemBounds( const forgeSel_t &s ) {
	forgeEntity *ent = fe->doc.FindByUid( s.uid );
	idBounds b;
	b.Clear();
	if ( !ent ) {
		return b;
	}
	if ( s.brush >= 0 ) {
		const forgeBrush &brush = ent->data.brushes[ s.brush ];
		if ( brush.IsValid() ) {
			b = brush.bounds;	// worldspawn brushes are in world space
		}
		return b;
	}
	return ent->WorldBounds();
}

static idBounds SelectionBounds( void ) {
	idBounds b;
	b.Clear();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		idBounds ib = ItemBounds( fe->selection[i] );
		if ( !ib.IsCleared() ) {
			b.AddBounds( ib );
		}
	}
	return b;
}

// gizmo pivot: entity origin for a single entity, else the centre of the selection bounds
static idVec3 SelectionPivot( void ) {
	forgeEntity *single = SingleSelectedEntity();
	if ( single ) {
		return single->Origin();
	}
	idBounds b = SelectionBounds();
	return b.IsCleared() ? vec3_origin : b.GetCenter();
}

static void MarkEntityChanged( forgeEntity *ent, bool geometry ) {
	ent->MarkDirty( geometry );
	fe->doc.modified = true;
}

/*
===============================================================================

	Transforms of the selection

===============================================================================
*/

enum forgeXformType_t {
	XFORM_TRANSLATE,
	XFORM_ROTATE,
	XFORM_SCALE
};

struct forgeXform_t {
	forgeXformType_t	type;
	idVec3				delta;		// translate
	idVec3				pivot;		// rotate / scale
	idMat3				rotation;	// rotate: p' = pivot + ( p - pivot ) * rotation
	idVec3				scale;		// scale along the world axes (or the gizmo axes for a single entity)
	idMat3				scaleAxis;
};

static void TransformEntity( forgeEntity *ent, const forgeXform_t &x ) {
	const bool texLock = forge_textureLock.GetBool();
	switch ( x.type ) {
		case XFORM_TRANSLATE: {
			ent->SetOrigin( ent->Origin() + x.delta );
			// the brushes stay where they are relative to the origin, only their texture offsets follow
			for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
				ent->data.brushes[i].Translate( x.delta, false, texLock );
			}
			MarkEntityChanged( ent, ent->data.brushes.Num() > 0 );
			break;
		}
		case XFORM_ROTATE: {
			idVec3 org = ent->Origin();
			org = x.pivot + ( org - x.pivot ) * x.rotation;
			ent->SetOrigin( org );
			idMat3 axis = ent->Axis() * x.rotation;
			axis.OrthoNormalizeSelf();
			ent->SetAxis( axis );
			MarkEntityChanged( ent, false );
			break;
		}
		case XFORM_SCALE: {
			if ( ent->isLight ) {
				// lights scale their radius in their own frame
				idVec3 radius = ent->data.args.GetVector( "light_radius", "320 320 320" );
				for ( int k = 0; k < 3; k++ ) {
					radius[k] = idMath::Fabs( radius[k] * x.scale[k] );
					if ( radius[k] < 1.0f ) {
						radius[k] = 1.0f;
					}
				}
				ent->data.args.SetVector( "light_radius", radius );
				MarkEntityChanged( ent, false );
			} else if ( ent->data.brushes.Num() ) {
				// scale the brushes around the pivot expressed in entity space
				const idMat3 axis = ent->Axis();
				const idVec3 localPivot = ( x.pivot - ent->Origin() ) * axis.Transpose();
				idMat3 s( x.scale.x, 0, 0, 0, x.scale.y, 0, 0, 0, x.scale.z );
				const idMat3 linear = axis * x.scaleAxis.Transpose() * s * x.scaleAxis * axis.Transpose();
				for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
					ent->data.brushes[i].Transform( localPivot, linear );
				}
				MarkEntityChanged( ent, true );
			}
			break;
		}
	}
}

static void TransformWorldBrush( forgeEntity *world, int b, const forgeXform_t &x ) {
	forgeBrush &brush = world->data.brushes[b];
	switch ( x.type ) {
		case XFORM_TRANSLATE:
			brush.Translate( x.delta, true, forge_textureLock.GetBool() );
			break;
		case XFORM_ROTATE:
			brush.Transform( x.pivot, x.rotation );
			break;
		case XFORM_SCALE: {
			idMat3 s( x.scale.x, 0, 0, 0, x.scale.y, 0, 0, 0, x.scale.z );
			brush.Transform( x.pivot, x.scaleAxis.Transpose() * s * x.scaleAxis );
			break;
		}
	}
	MarkEntityChanged( world, true );
}

// restores the drag's start state, then applies the whole transform once
static void ApplyDragTransform( const forgeXform_t &x ) {
	for ( int i = 0; i < fe->drag.entityUids.Num(); i++ ) {
		forgeEntity *ent = fe->doc.FindByUid( fe->drag.entityUids[i] );
		if ( ent ) {
			ent->data = fe->drag.startData[i];
		}
	}
	for ( int i = 0; i < fe->drag.items.Num(); i++ ) {
		const forgeSel_t &s = fe->drag.items[i];
		forgeEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		if ( s.brush >= 0 ) {
			if ( s.brush < ent->data.brushes.Num() ) {
				TransformWorldBrush( ent, s.brush, x );
			}
		} else {
			TransformEntity( ent, x );
		}
	}
}

static void BeginDrag( forgeHandle_t handle, int view, const char *undoName ) {
	forgeDrag_t &d = fe->drag;
	d.active = true;
	d.handle = handle;
	d.tool = fe->tool;
	d.view = view;
	d.items = fe->selection;
	d.entityUids.Clear();
	d.startData.Clear();
	fe->doc.BeginChange( undoName );
	for ( int i = 0; i < d.items.Num(); i++ ) {
		forgeEntity *ent = fe->doc.FindByUid( d.items[i].uid );
		if ( !ent || d.entityUids.FindIndex( ent->data.uid ) >= 0 ) {
			continue;
		}
		fe->doc.Touch( ent );
		d.entityUids.Append( ent->data.uid );
		d.startData.Append( ent->data );
	}
}

static void EndDrag( void ) {
	if ( !fe->drag.active ) {
		return;
	}
	fe->drag.active = false;
	fe->doc.EndChange();
}

/*
===============================================================================

	Document operations (all undoable)

===============================================================================
*/

static void DeleteSelection( void ) {
	if ( !fe->selection.Num() ) {
		return;
	}
	fe->doc.BeginChange( "Delete" );
	// world brushes: remove highest index first so the others stay valid
	forgeEntity *world = fe->doc.World();
	idList<int> brushes;
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 ) {
			brushes.Append( fe->selection[i].brush );
		}
	}
	if ( brushes.Num() && world ) {
		fe->doc.Touch( world );
		brushes.Sort();
		for ( int i = brushes.Num() - 1; i >= 0; i-- ) {
			if ( i < brushes.Num() - 1 && brushes[i] == brushes[i + 1] ) {
				continue;
			}
			world->data.brushes.RemoveIndex( brushes[i] );
		}
		MarkEntityChanged( world, true );
	}
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush < 0 ) {
			forgeEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
			if ( ent && !ent->IsWorld() ) {
				fe->doc.Touch( ent );
				fe->doc.DeleteEntity( ent->data.uid );
			}
		}
	}
	fe->doc.EndChange();
	ClearSelection();
}

static void DuplicateSelection( void ) {
	if ( !fe->selection.Num() ) {
		return;
	}
	const idVec3 offset( (float)fe->GridSize(), (float)fe->GridSize(), 0.0f );
	idList<forgeSel_t> newSel;
	fe->doc.BeginChange( "Duplicate" );
	forgeEntity *world = fe->doc.World();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const forgeSel_t &s = fe->selection[i];
		forgeEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		if ( s.brush >= 0 ) {
			fe->doc.Touch( world );
			forgeBrush copy = world->data.brushes[ s.brush ];
			copy.Translate( offset, true, forge_textureLock.GetBool() );
			forgeSel_t ns;
			ns.uid = world->data.uid;
			ns.brush = world->data.brushes.Append( copy );
			newSel.Append( ns );
			MarkEntityChanged( world, true );
		} else if ( !ent->IsWorld() ) {
			idDict args = ent->data.args;
			idStr name = fe->doc.UniqueName( ent->ClassName() );
			const idStr oldName = ent->Name();
			args.Set( "name", name );
			// brush entities name their model after themselves
			if ( !idStr::Icmp( args.GetString( "model" ), oldName ) ) {
				args.Set( "model", name );
			}
			forgeEntity *copy = fe->doc.CreateEntity( args );
			copy->data.brushes = ent->data.brushes;
			copy->data.patches = ent->data.patches;
			forgeXform_t x;
			x.type = XFORM_TRANSLATE;
			x.delta = offset;
			TransformEntity( copy, x );
			fe->doc.NoteCreated( copy );
			forgeSel_t ns;
			ns.uid = copy->data.uid;
			ns.brush = -1;
			newSel.Append( ns );
		}
	}
	fe->doc.EndChange();
	fe->selection = newSel;
	fe->Message( false, "duplicated %d item(s)", newSel.Num() );
}

// turns the selected world brushes into a new func_static with its origin at their centre
static void BrushesToEntity( const char *classname ) {
	forgeEntity *world = fe->doc.World();
	idList<int> brushes;
	idBounds b;
	b.Clear();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 && brushes.FindIndex( fe->selection[i].brush ) < 0 ) {
			brushes.Append( fe->selection[i].brush );
			b.AddBounds( world->data.brushes[ fe->selection[i].brush ].bounds );
		}
	}
	if ( !brushes.Num() ) {
		return;
	}
	brushes.Sort();
	const idVec3 origin = SnapVec( b.GetCenter(), 1.0f );

	fe->doc.BeginChange( "Make entity" );
	fe->doc.Touch( world );
	idDict args;
	args.Set( "classname", classname );
	idStr name = fe->doc.UniqueName( classname );
	args.Set( "name", name );
	args.Set( "model", name );
	args.SetVector( "origin", origin );
	forgeEntity *ent = fe->doc.CreateEntity( args );
	for ( int i = 0; i < brushes.Num(); i++ ) {
		forgeBrush copy = world->data.brushes[ brushes[i] ];
		// planes become relative to the new origin; textures are computed from world positions, so they don't move
		copy.Translate( -origin, true, false );
		ent->data.brushes.Append( copy );
	}
	for ( int i = brushes.Num() - 1; i >= 0; i-- ) {
		world->data.brushes.RemoveIndex( brushes[i] );
	}
	MarkEntityChanged( world, true );
	fe->doc.NoteCreated( ent );
	fe->doc.EndChange();
	ClearSelection();
	SelectItem( ent->data.uid, -1, false, false );
	fe->Message( false, "made %s from %d brush(es)", name.c_str(), brushes.Num() );
}

// moves the brushes of the selected brush entities back into worldspawn and removes the entities
static void EntityToWorld( forgeEntity *ent ) {
	forgeEntity *world = fe->doc.World();
	if ( !ent || ent->IsWorld() || !ent->data.brushes.Num() ) {
		return;
	}
	fe->doc.BeginChange( "Move to world" );
	fe->doc.Touch( world );
	fe->doc.Touch( ent );
	const idVec3 origin = ent->Origin();
	const idMat3 axis = ent->Axis();
	for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
		forgeBrush copy = ent->data.brushes[i];
		if ( !axis.IsIdentity() ) {
			copy.Transform( vec3_origin, axis );
		}
		copy.Translate( origin, true, false );
		world->data.brushes.Append( copy );
	}
	MarkEntityChanged( world, true );
	fe->doc.DeleteEntity( ent->data.uid );
	fe->doc.EndChange();
	ClearSelection();
}

static void SetSelectionLayer( const char *layer ) {
	fe->doc.BeginChange( "Move to layer" );
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 ) {
			continue;	// world brushes live in worldspawn's layer
		}
		forgeEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
		if ( ent && !ent->IsWorld() ) {
			fe->doc.Touch( ent );
			if ( !idStr::Icmp( layer, "Default" ) ) {
				ent->data.args.Delete( "forge_layer" );
			} else {
				ent->data.args.Set( "forge_layer", layer );
			}
			MarkEntityChanged( ent, false );
		}
	}
	fe->doc.EndChange();
}

/*
===============================================================================

	3D view camera, projection and picking

===============================================================================
*/

static void UpdateCameraAxis( void ) {
	if ( fe->cam.pitch > 89.0f ) {
		fe->cam.pitch = 89.0f;
	} else if ( fe->cam.pitch < -89.0f ) {
		fe->cam.pitch = -89.0f;
	}
	fe->cam.yaw = idMath::AngleNormalize360( fe->cam.yaw );
	fe->cam.axis = idAngles( fe->cam.pitch, fe->cam.yaw, 0.0f ).ToMat3();
}

static void UpdateCameraFov( void ) {
	const forgeRect_t &r = fe->cam.rect;
	fe->cam.fovX = forge_fov.GetFloat();
	if ( r.Width() > 1.0f && r.Height() > 1.0f ) {
		float x = r.Width() / idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) );
		fe->cam.fovY = RAD2DEG( idMath::ATan( r.Height(), x ) ) * 2.0f;
	} else {
		fe->cam.fovY = fe->cam.fovX;
	}
}

// world point -> screen pixel of the 3D view; false if behind the camera
static bool Project( const idVec3 &p, ImVec2 &out ) {
	const idVec3 d = p - fe->cam.origin;
	const float x = d * fe->cam.axis[0];
	if ( x < 1.0f ) {
		return false;
	}
	const forgeRect_t &r = fe->cam.rect;
	const ImVec2 c = r.Center();
	const float sx = ( r.Width() * 0.5f ) / idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) );
	const float sy = ( r.Height() * 0.5f ) / idMath::Tan( DEG2RAD( fe->cam.fovY * 0.5f ) );
	out.x = c.x - ( d * fe->cam.axis[1] ) / x * sx;
	out.y = c.y - ( d * fe->cam.axis[2] ) / x * sy;
	return true;
}

// segment clipped against the near plane, then projected
static bool ProjectSegment( idVec3 a, idVec3 b, ImVec2 &sa, ImVec2 &sb ) {
	const float nearDist = 1.5f;
	float da = ( a - fe->cam.origin ) * fe->cam.axis[0] - nearDist;
	float db = ( b - fe->cam.origin ) * fe->cam.axis[0] - nearDist;
	if ( da < 0.0f && db < 0.0f ) {
		return false;
	}
	if ( da < 0.0f ) {
		a = a + ( b - a ) * ( da / ( da - db ) );
	} else if ( db < 0.0f ) {
		b = b + ( a - b ) * ( db / ( db - da ) );
	}
	return Project( a, sa ) && Project( b, sb );
}

static void MouseRay( const ImVec2 &mouse, idVec3 &start, idVec3 &dir ) {
	const forgeRect_t &r = fe->cam.rect;
	const ImVec2 c = r.Center();
	const float nx = ( mouse.x - c.x ) / ( r.Width() * 0.5f );
	const float ny = ( mouse.y - c.y ) / ( r.Height() * 0.5f );
	start = fe->cam.origin;
	dir = fe->cam.axis[0]
		- fe->cam.axis[1] * ( nx * idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) ) )
		- fe->cam.axis[2] * ( ny * idMath::Tan( DEG2RAD( fe->cam.fovY * 0.5f ) ) );
	dir.Normalize();
}

static float DistToSegment2D( const ImVec2 &p, const ImVec2 &a, const ImVec2 &b ) {
	const ImVec2 ab = b - a;
	const float len2 = ab.x * ab.x + ab.y * ab.y;
	float t = len2 > 0.0f ? ( ( p.x - a.x ) * ab.x + ( p.y - a.y ) * ab.y ) / len2 : 0.0f;
	t = idMath::ClampFloat( 0.0f, 1.0f, t );
	const ImVec2 q = a + ab * t;
	return idMath::Sqrt( ( p.x - q.x ) * ( p.x - q.x ) + ( p.y - q.y ) * ( p.y - q.y ) );
}

/*
================
PickRay

Nearest selectable thing along a world ray: brushes exactly (convex test in entity space),
models through the render world's precise trace, point entities and lights by their box.
================
*/
static bool PickRay( const idVec3 &start, const idVec3 &dir, forgeSel_t &hit, float &hitDist ) {
	hitDist = idMath::INFINITY;
	bool found = false;

	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !Selectable( ent ) ) {
			continue;
		}
		if ( ent->data.brushes.Num() ) {
			const idVec3 org = ent->IsWorld() ? vec3_origin : ent->Origin();
			const idMat3 axisT = ent->IsWorld() ? mat3_identity : ent->Axis().Transpose();
			const idVec3 ls = ( start - org ) * axisT;
			const idVec3 ld = dir * axisT;
			for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
				float d;
				if ( ent->data.brushes[b].RayIntersection( ls, ld, d ) && d < hitDist ) {
					hitDist = d;
					hit.uid = ent->data.uid;
					hit.brush = ent->IsWorld() ? b : -1;
					found = true;
				}
			}
			continue;
		}
		if ( ent->IsWorld() ) {
			continue;
		}
		if ( !ent->hasModel || ent->isLight ) {
			// point entities and lights: their editor box
			float scale;
			idBounds wb = ent->WorldBounds();
			if ( ent->isLight ) {
				wb = idBounds( ent->Origin() ).Expand( 8.0f );
			}
			if ( wb.RayIntersection( start, dir, scale ) && scale < hitDist ) {
				hitDist = scale;
				hit.uid = ent->data.uid;
				hit.brush = -1;
				found = true;
			}
		}
	}

	// models (static meshes, posed characters) through the renderer's own trace
	float fraction;
	const float maxDist = 65536.0f;
	forgeEntity *m = fe->scene.TraceModels( fe->doc, start, start + dir * maxDist, fraction );
	if ( m && !m->IsWorld() && !m->data.brushes.Num() && Selectable( m ) && fraction * maxDist < hitDist ) {
		hitDist = fraction * maxDist;
		hit.uid = m->data.uid;
		hit.brush = -1;
		found = true;
	}
	return found;
}

// where a newly placed entity goes: what the view centre looks at, else in front of the camera
static idVec3 PlacementPoint( void ) {
	idVec3 start = fe->cam.origin;
	idVec3 dir = fe->cam.axis[0];
	forgeSel_t hit;
	float dist;
	idVec3 p;
	if ( PickRay( start, dir, hit, dist ) && dist < 4096.0f ) {
		p = start + dir * ( dist - 16.0f );
	} else {
		p = start + dir * 256.0f;
	}
	return fe->snap ? SnapVec( p, (float)fe->GridSize() ) : p;
}

static void FocusSelection( void ) {
	idBounds b = SelectionBounds();
	if ( b.IsCleared() ) {
		return;
	}
	const float radius = Max( b.GetRadius(), 32.0f );
	fe->cam.origin = b.GetCenter() - fe->cam.axis[0] * ( radius * 2.2f );
	for ( int i = 0; i < 3; i++ ) {
		fe->ortho[i].center.x = b.GetCenter()[ fe->ortho[i].type == VIEW_SIDE ? 1 : 0 ];
		fe->ortho[i].center.y = b.GetCenter()[ fe->ortho[i].type == VIEW_TOP ? 1 : 2 ];
	}
}

/*
===============================================================================

	Overlay drawing in the 3D view

===============================================================================
*/

static void Line3D( ImDrawList *dl, const idVec3 &a, const idVec3 &b, ImU32 color, float thickness = 1.0f ) {
	ImVec2 sa, sb;
	if ( ProjectSegment( a, b, sa, sb ) ) {
		dl->AddLine( sa, sb, color, thickness );
	}
}

static void Box3D( ImDrawList *dl, const idBounds &b, const idVec3 &org, const idMat3 &axis, ImU32 color, float thickness = 1.0f ) {
	idVec3 p[8];
	for ( int i = 0; i < 8; i++ ) {
		idVec3 local( b[ ( i ^ ( i >> 1 ) ) & 1 ].x, b[ ( i >> 1 ) & 1 ].y, b[ ( i >> 2 ) & 1 ].z );
		p[i] = org + local * axis;
	}
	for ( int i = 0; i < 4; i++ ) {
		Line3D( dl, p[i], p[ ( i + 1 ) & 3 ], color, thickness );
		Line3D( dl, p[4 + i], p[4 + ( ( i + 1 ) & 3 )], color, thickness );
		Line3D( dl, p[i], p[4 + i], color, thickness );
	}
}

static void BrushOutline3D( ImDrawList *dl, const forgeBrush &brush, const idVec3 &org, const idMat3 &axis, ImU32 color ) {
	for ( int s = 0; s < brush.windings.Num(); s++ ) {
		const idWinding &w = brush.windings[s];
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const idVec3 a = org + w[k].ToVec3() * axis;
			const idVec3 b = org + w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3() * axis;
			Line3D( dl, a, b, color, 2.0f );
		}
	}
}

static void DrawSceneOverlay( ImDrawList *dl ) {
	for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !ent->shown ) {
			continue;
		}
		const bool selected = IsEntitySelected( ent->data.uid );
		const ImU32 color = selected ? COLOR_SELECTED : ColorU32( ent->editorColor );
		if ( ent->data.brushes.Num() ) {
			if ( selected ) {
				for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
					BrushOutline3D( dl, ent->data.brushes[b], ent->Origin(), ent->Axis(), COLOR_SELECTED );
				}
			}
			continue;
		}
		if ( ent->isLight ) {
			const idVec3 org = ent->Origin();
			const idBounds small = idBounds( vec3_origin ).Expand( 8.0f );
			Box3D( dl, small, org, ent->Axis(), color, selected ? 2.0f : 1.0f );
			if ( selected ) {
				// the light volume: radius box for point lights (centre offset by light_center)
				if ( !ent->data.args.GetString( "light_target", NULL ) ) {
					const idVec3 radius = ent->data.args.GetVector( "light_radius", "320 320 320" );
					const idVec3 center = ent->data.args.GetVector( "light_center" );
					Box3D( dl, idBounds( center - radius, center + radius ), org, ent->Axis(), IM_COL32( 255, 220, 120, 160 ) );
				} else {
					const idVec3 target = ent->data.args.GetVector( "light_target" );
					const idVec3 right = ent->data.args.GetVector( "light_right" );
					const idVec3 up = ent->data.args.GetVector( "light_up" );
					const idMat3 axis = ent->Axis();
					const idVec3 corners[4] = { target + right + up, target - right + up, target - right - up, target + right - up };
					for ( int k = 0; k < 4; k++ ) {
						Line3D( dl, org, org + corners[k] * axis, IM_COL32( 255, 220, 120, 160 ) );
						Line3D( dl, org + corners[k] * axis, org + corners[ ( k + 1 ) & 3 ] * axis, IM_COL32( 255, 220, 120, 160 ) );
					}
				}
			}
			continue;
		}
		if ( !ent->hasModel || selected ) {
			Box3D( dl, ent->localBounds, ent->Origin(), ent->Axis(), color, selected ? 2.0f : 1.0f );
			if ( !ent->hasModel ) {
				// facing arrow, like the classic editor shows for point entities
				const idMat3 axis = ent->Axis();
				const idVec3 c = ent->Origin() + ent->localBounds.GetCenter() * axis;
				Line3D( dl, c, c + axis[0] * ( ent->localBounds.GetRadius() + 8.0f ), color );
			}
		}
	}

	// selected world brushes
	forgeEntity *world = fe->doc.World();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 && world && fe->selection[i].brush < world->data.brushes.Num() ) {
			BrushOutline3D( dl, world->data.brushes[ fe->selection[i].brush ], vec3_origin, mat3_identity, COLOR_SELECTED );
		}
	}
}

/*
===============================================================================

	Gizmo (move / rotate / scale) in the 3D view

===============================================================================
*/

static idMat3 GizmoAxis( void ) {
	forgeEntity *single = SingleSelectedEntity();
	if ( fe->localSpace && single ) {
		return single->Axis();
	}
	return mat3_identity;
}

static float GizmoLength( const idVec3 &pivot ) {
	// constant size on screen: proportional to the distance from the camera
	float d = ( pivot - fe->cam.origin ) * fe->cam.axis[0];
	return Max( d, 8.0f ) * 0.18f;
}

static void CirclePoints( const idVec3 &pivot, const idVec3 &axis, float radius, idVec3 *pts, int num ) {
	idVec3 u, v;
	axis.NormalVectors( u, v );
	for ( int i = 0; i < num; i++ ) {
		float a = idMath::TWO_PI * i / num;
		pts[i] = pivot + ( u * idMath::Cos( a ) + v * idMath::Sin( a ) ) * radius;
	}
}

// returns the handle under the mouse (screen-space distance tests)
static forgeHandle_t GizmoHitTest( const ImVec2 &mouse ) {
	if ( !fe->selection.Num() || fe->tool == TOOL_SELECT ) {
		return HANDLE_NONE;
	}
	const idVec3 pivot = SelectionPivot();
	const idMat3 axis = GizmoAxis();
	const float len = GizmoLength( pivot );
	ImVec2 sp;
	if ( !Project( pivot, sp ) ) {
		return HANDLE_NONE;
	}
	const float tolerance = 7.0f;
	forgeHandle_t best = HANDLE_NONE;
	float bestDist = tolerance;

	if ( fe->tool == TOOL_ROTATE ) {
		const int num = 48;
		idVec3 pts[num];
		for ( int a = 0; a < 3; a++ ) {
			CirclePoints( pivot, axis[a], len, pts, num );
			for ( int i = 0; i < num; i++ ) {
				ImVec2 s0, s1;
				if ( ProjectSegment( pts[i], pts[ ( i + 1 ) % num ], s0, s1 ) ) {
					float d = DistToSegment2D( mouse, s0, s1 );
					if ( d < bestDist ) {
						bestDist = d;
						best = (forgeHandle_t)( HANDLE_X + a );
					}
				}
			}
		}
		return best;
	}

	// centre handle
	if ( idMath::Fabs( mouse.x - sp.x ) < 8.0f && idMath::Fabs( mouse.y - sp.y ) < 8.0f ) {
		return HANDLE_SCREEN;
	}
	// plane handles (move only): small squares between two axes
	if ( fe->tool == TOOL_MOVE ) {
		for ( int n = 0; n < 3; n++ ) {
			const idVec3 a = axis[ ( n + 1 ) % 3 ] * ( len * 0.3f );
			const idVec3 b = axis[ ( n + 2 ) % 3 ] * ( len * 0.3f );
			ImVec2 q[4];
			if ( Project( pivot + a * 0.5f + b * 0.5f, q[0] ) && Project( pivot + a + b * 0.5f, q[1] )
					&& Project( pivot + a + b, q[2] ) && Project( pivot + a * 0.5f + b, q[3] ) ) {
				if ( ImTriangleContainsPoint( q[0], q[1], q[2], mouse ) || ImTriangleContainsPoint( q[0], q[2], q[3], mouse ) ) {
					return (forgeHandle_t)( HANDLE_YZ + n );
				}
			}
		}
	}
	for ( int a = 0; a < 3; a++ ) {
		ImVec2 s0, s1;
		if ( ProjectSegment( pivot, pivot + axis[a] * len, s0, s1 ) ) {
			float d = DistToSegment2D( mouse, s0, s1 );
			if ( d < bestDist ) {
				bestDist = d;
				best = (forgeHandle_t)( HANDLE_X + a );
			}
		}
	}
	return best;
}

static void DrawGizmo( ImDrawList *dl, forgeHandle_t hover ) {
	if ( !fe->selection.Num() || fe->tool == TOOL_SELECT ) {
		return;
	}
	const idVec3 pivot = fe->drag.active ? fe->drag.pivot : SelectionPivot();
	const idMat3 axis = fe->drag.active ? fe->drag.gizmoAxis : GizmoAxis();
	const float len = GizmoLength( pivot );
	const forgeHandle_t active = fe->drag.active ? fe->drag.handle : hover;

	if ( fe->tool == TOOL_ROTATE ) {
		const int num = 48;
		idVec3 pts[num];
		for ( int a = 0; a < 3; a++ ) {
			CirclePoints( pivot, axis[a], len, pts, num );
			const ImU32 c = ( active == HANDLE_X + a ) ? COLOR_HOVER : COLOR_AXIS[a];
			for ( int i = 0; i < num; i++ ) {
				Line3D( dl, pts[i], pts[ ( i + 1 ) % num ], c, 2.5f );
			}
		}
		return;
	}

	for ( int a = 0; a < 3; a++ ) {
		const ImU32 c = ( active == HANDLE_X + a ) ? COLOR_HOVER : COLOR_AXIS[a];
		const idVec3 tip = pivot + axis[a] * len;
		Line3D( dl, pivot, tip, c, 3.0f );
		ImVec2 st;
		if ( Project( tip, st ) ) {
			if ( fe->tool == TOOL_SCALE ) {
				dl->AddRectFilled( st - ImVec2( 5, 5 ), st + ImVec2( 5, 5 ), c );
			} else {
				dl->AddCircleFilled( st, 6.0f, c, 12 );
			}
		}
	}
	if ( fe->tool == TOOL_MOVE ) {
		for ( int n = 0; n < 3; n++ ) {
			const idVec3 a = axis[ ( n + 1 ) % 3 ] * ( len * 0.3f );
			const idVec3 b = axis[ ( n + 2 ) % 3 ] * ( len * 0.3f );
			ImVec2 q[4];
			if ( Project( pivot + a * 0.5f + b * 0.5f, q[0] ) && Project( pivot + a + b * 0.5f, q[1] )
					&& Project( pivot + a + b, q[2] ) && Project( pivot + a * 0.5f + b, q[3] ) ) {
				ImU32 c = ( active == HANDLE_YZ + n ) ? COLOR_HOVER : ( COLOR_AXIS[n] & 0x00FFFFFF ) | 0x90000000;
				dl->AddQuadFilled( q[0], q[1], q[2], q[3], c );
			}
		}
	}
	ImVec2 sp;
	if ( Project( pivot, sp ) ) {
		dl->AddRect( sp - ImVec2( 6, 6 ), sp + ImVec2( 6, 6 ), active == HANDLE_SCREEN ? COLOR_HOVER : IM_COL32( 240, 240, 240, 255 ), 0.0f, 0, 2.0f );
	}
}

// closest point parameter along the line pivot + t * axis to the mouse ray
static float AxisParam( const idVec3 &pivot, const idVec3 &axis, const idVec3 &rs, const idVec3 &rd ) {
	const idVec3 w = pivot - rs;
	const float b = axis * rd;
	const float d = axis * w;
	const float e = rd * w;
	const float denom = 1.0f - b * b;
	if ( denom < 1e-5f ) {
		return 0.0f;
	}
	return ( b * e - d ) / denom;
}

static bool RayPlane( const idVec3 &rs, const idVec3 &rd, const idVec3 &point, const idVec3 &normal, idVec3 &hit ) {
	const float denom = normal * rd;
	if ( idMath::Fabs( denom ) < 1e-5f ) {
		return false;
	}
	const float t = ( normal * ( point - rs ) ) / denom;
	if ( t < 0.0f ) {
		return false;
	}
	hit = rs + rd * t;
	return true;
}

static void StartGizmoDrag( forgeHandle_t handle, const ImVec2 &mouse ) {
	static const char *names[] = { "Select", "Move", "Rotate", "Scale" };
	idVec3 rs, rd;
	MouseRay( mouse, rs, rd );
	const idVec3 pivot = SelectionPivot();
	const idMat3 axis = GizmoAxis();
	BeginDrag( handle, -1, names[ fe->tool ] );
	forgeDrag_t &d = fe->drag;
	d.pivot = pivot;
	d.gizmoAxis = axis;
	d.startMouse = mouse;
	if ( handle >= HANDLE_X && handle <= HANDLE_Z ) {
		d.axisDir = axis[ handle - HANDLE_X ];
	} else if ( handle >= HANDLE_YZ && handle <= HANDLE_XY ) {
		d.axisDir = axis[ handle - HANDLE_YZ ];
	} else {
		d.axisDir = -fe->cam.axis[0];
	}
	if ( fe->tool == TOOL_ROTATE || ( handle >= HANDLE_YZ ) ) {
		if ( !RayPlane( rs, rd, pivot, d.axisDir, d.startHit ) ) {
			d.startHit = pivot;
		}
	} else {
		d.startParam = AxisParam( pivot, d.axisDir, rs, rd );
	}
}

static void UpdateGizmoDrag( const ImVec2 &mouse ) {
	forgeDrag_t &d = fe->drag;
	idVec3 rs, rd;
	MouseRay( mouse, rs, rd );
	const float grid = (float)fe->GridSize();
	forgeXform_t x;
	x.pivot = d.pivot;
	x.delta.Zero();
	x.rotation.Identity();
	x.scale.Set( 1, 1, 1 );
	x.scaleAxis = d.gizmoAxis;

	if ( d.tool == TOOL_MOVE ) {
		x.type = XFORM_TRANSLATE;
		if ( d.handle >= HANDLE_X && d.handle <= HANDLE_Z ) {
			float t = AxisParam( d.pivot, d.axisDir, rs, rd ) - d.startParam;
			if ( fe->snap ) {
				t = SnapValue( t, grid );
			}
			x.delta = d.axisDir * t;
		} else {
			idVec3 hit;
			if ( !RayPlane( rs, rd, d.pivot, d.axisDir, hit ) ) {
				return;
			}
			x.delta = hit - d.startHit;
			if ( fe->snap ) {
				// snap in the gizmo frame so local-space moves stay on its axes
				idVec3 local = d.gizmoAxis * x.delta;
				x.delta = SnapVec( local, grid ) * d.gizmoAxis;
			}
		}
	} else if ( d.tool == TOOL_ROTATE ) {
		x.type = XFORM_ROTATE;
		idVec3 hit;
		if ( !RayPlane( rs, rd, d.pivot, d.axisDir, hit ) ) {
			return;
		}
		idVec3 a = d.startHit - d.pivot;
		idVec3 b = hit - d.pivot;
		a -= d.axisDir * ( a * d.axisDir );
		b -= d.axisDir * ( b * d.axisDir );
		if ( a.LengthSqr() < 1e-4f || b.LengthSqr() < 1e-4f ) {
			return;
		}
		float angle = RAD2DEG( idMath::ATan( ( a.Cross( b ) ) * d.axisDir, a * b ) );
		if ( fe->snap && fe->rotateSnap > 0.0f ) {
			angle = SnapValue( angle, fe->rotateSnap );
		}
		x.rotation = idRotation( vec3_origin, d.axisDir, angle ).ToMat3();
	} else if ( d.tool == TOOL_SCALE ) {
		x.type = XFORM_SCALE;
		if ( d.handle >= HANDLE_X && d.handle <= HANDLE_Z ) {
			const float len = GizmoLength( d.pivot );
			float t = AxisParam( d.pivot, d.axisDir, rs, rd );
			float factor = ( len + ( t - d.startParam ) ) / len;
			if ( factor < 0.01f ) {
				factor = 0.01f;
			}
			x.scale[ d.handle - HANDLE_X ] = factor;
		} else {
			float factor = 1.0f + ( d.startMouse.y - mouse.y ) * 0.01f;
			if ( factor < 0.01f ) {
				factor = 0.01f;
			}
			x.scale.Set( factor, factor, factor );
		}
	} else {
		return;
	}
	ApplyDragTransform( x );
}

/*
===============================================================================

	Grid views (top / front / side)

===============================================================================
*/

static void OrthoAxes( forgeViewType_t type, int &ax, int &ay, int &depth ) {
	switch ( type ) {
		case VIEW_TOP:		ax = 0; ay = 1; depth = 2; break;
		case VIEW_FRONT:	ax = 0; ay = 2; depth = 1; break;
		default:			ax = 1; ay = 2; depth = 0; break;
	}
}

static ImVec2 OrthoToScreen( const forgeOrtho_t &v, const forgeRect_t &r, const idVec3 &p ) {
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );
	const ImVec2 c = r.Center();
	return ImVec2( c.x + ( p[ax] - v.center.x ) * v.zoom, c.y - ( p[ay] - v.center.y ) * v.zoom );
}

static idVec2 ScreenToOrtho( const forgeOrtho_t &v, const forgeRect_t &r, const ImVec2 &s ) {
	const ImVec2 c = r.Center();
	return idVec2( v.center.x + ( s.x - c.x ) / v.zoom, v.center.y - ( s.y - c.y ) / v.zoom );
}

// a 2D rectangle in view units for the visible area, to cull outlines that can't be seen
static void OrthoVisible( const forgeOrtho_t &v, const forgeRect_t &r, idVec2 &mins, idVec2 &maxs ) {
	idVec2 a = ScreenToOrtho( v, r, r.min );
	idVec2 b = ScreenToOrtho( v, r, r.max );
	mins.Set( Min( a.x, b.x ), Min( a.y, b.y ) );
	maxs.Set( Max( a.x, b.x ), Max( a.y, b.y ) );
}

static bool BoundsVisible2D( const idBounds &b, int ax, int ay, const idVec2 &mins, const idVec2 &maxs ) {
	return !( b[1][ax] < mins.x || b[0][ax] > maxs.x || b[1][ay] < mins.y || b[0][ay] > maxs.y );
}

static void DrawOrthoView( int index, const forgeRect_t &r, ImDrawList *dl ) {
	forgeOrtho_t &v = fe->ortho[index];
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );

	dl->AddRectFilled( r.min, r.max, IM_COL32( 28, 30, 34, 255 ) );

	// grid: the editing grid when it is dense enough to see, coarser powers of two otherwise
	idVec2 vmin, vmax;
	OrthoVisible( v, r, vmin, vmax );
	float step = (float)fe->GridSize();
	while ( step * v.zoom < 6.0f ) {
		step *= 2.0f;
	}
	const float major = step * 8.0f;
	for ( int pass = 0; pass < 2; pass++ ) {
		const float s = pass ? major : step;
		const ImU32 c = pass ? IM_COL32( 70, 74, 82, 255 ) : IM_COL32( 44, 47, 53, 255 );
		for ( float x = idMath::Floor( vmin.x / s ) * s; x <= vmax.x; x += s ) {
			float sx = OrthoToScreen( v, r, idVec3( ax == 0 ? x : 0, ax == 1 ? x : 0, 0 ) ).x;
			dl->AddLine( ImVec2( sx, r.min.y ), ImVec2( sx, r.max.y ), c );
		}
		for ( float y = idMath::Floor( vmin.y / s ) * s; y <= vmax.y; y += s ) {
			idVec3 p( 0, 0, 0 );
			p[ay] = y;
			float sy = OrthoToScreen( v, r, p ).y;
			dl->AddLine( ImVec2( r.min.x, sy ), ImVec2( r.max.x, sy ), c );
		}
	}
	// world axes through the origin
	{
		ImVec2 o = OrthoToScreen( v, r, vec3_origin );
		dl->AddLine( ImVec2( o.x, r.min.y ), ImVec2( o.x, r.max.y ), ( COLOR_AXIS[ay] & 0x00FFFFFF ) | 0x80000000 );
		dl->AddLine( ImVec2( r.min.x, o.y ), ImVec2( r.max.x, o.y ), ( COLOR_AXIS[ax] & 0x00FFFFFF ) | 0x80000000 );
	}

	int budget = forge_maxGridLines.GetInteger();
	bool truncated = false;
	forgeEntity *world = fe->doc.World();

	// brushes (and patch control nets) of every visible entity
	for ( int i = 0; i < fe->doc.entities.Num() && !truncated; i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !ent->shown || ( !ent->data.brushes.Num() && !ent->data.patches.Num() ) ) {
			continue;
		}
		const bool isWorld = ent->IsWorld();
		const idVec3 org = isWorld ? vec3_origin : ent->Origin();
		const idMat3 axis = isWorld ? mat3_identity : ent->Axis();
		const bool entSelected = !isWorld && IsEntitySelected( ent->data.uid );
		for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
			const forgeBrush &brush = ent->data.brushes[b];
			if ( !brush.IsValid() ) {
				continue;
			}
			idBounds wb;
			wb.FromTransformedBounds( brush.bounds, org, axis );
			if ( !BoundsVisible2D( wb, ax, ay, vmin, vmax ) ) {
				continue;
			}
			const bool sel = entSelected || ( isWorld && IsSelected( ent->data.uid, b ) );
			const ImU32 c = sel ? COLOR_SELECTED : ( isWorld ? COLOR_BRUSH : COLOR_BRUSH_ENT );
			for ( int s = 0; s < brush.windings.Num(); s++ ) {
				const idWinding &w = brush.windings[s];
				// faces seen edge-on add nothing but duplicate lines
				if ( idMath::Fabs( brush.sides[s].plane.Normal() * axis[dz] ) < 0.0001f && w.GetNumPoints() ) {
					continue;
				}
				for ( int k = 0; k < w.GetNumPoints(); k++ ) {
					if ( --budget < 0 ) {
						truncated = true;
						break;
					}
					const idVec3 p0 = org + w[k].ToVec3() * axis;
					const idVec3 p1 = org + w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3() * axis;
					dl->AddLine( OrthoToScreen( v, r, p0 ), OrthoToScreen( v, r, p1 ), c, sel ? 2.0f : 1.0f );
				}
			}
		}
		for ( int p = 0; p < ent->data.patches.Num() && !truncated; p++ ) {
			const forgePatch_t &patch = ent->data.patches[p];
			const ImU32 c = entSelected ? COLOR_SELECTED : IM_COL32( 160, 120, 200, 255 );
			for ( int y = 0; y < patch.height; y++ ) {
				for ( int x = 0; x < patch.width; x++ ) {
					const idVec3 p0 = org + patch.verts[ y * patch.width + x ].xyz * axis;
					if ( x + 1 < patch.width ) {
						dl->AddLine( OrthoToScreen( v, r, p0 ), OrthoToScreen( v, r, org + patch.verts[ y * patch.width + x + 1 ].xyz * axis ), c );
						budget--;
					}
					if ( y + 1 < patch.height ) {
						dl->AddLine( OrthoToScreen( v, r, p0 ), OrthoToScreen( v, r, org + patch.verts[ ( y + 1 ) * patch.width + x ].xyz * axis ), c );
						budget--;
					}
				}
			}
			if ( budget < 0 ) {
				truncated = true;
			}
		}
	}

	// point entities and lights
	for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !ent->shown || ent->data.brushes.Num() ) {
			continue;
		}
		idBounds wb = ent->isLight ? idBounds( ent->Origin() ).Expand( 8.0f ) : ent->WorldBounds();
		if ( !BoundsVisible2D( wb, ax, ay, vmin, vmax ) && !IsEntitySelected( ent->data.uid ) ) {
			continue;
		}
		const bool sel = IsEntitySelected( ent->data.uid );
		const ImU32 c = sel ? COLOR_SELECTED : ColorU32( ent->editorColor );
		ImVec2 a = OrthoToScreen( v, r, wb[0] );
		ImVec2 b = OrthoToScreen( v, r, wb[1] );
		dl->AddRect( ImVec2( Min( a.x, b.x ), Min( a.y, b.y ) ), ImVec2( Max( a.x, b.x ), Max( a.y, b.y ) ), c, 0.0f, 0, sel ? 2.0f : 1.0f );
		if ( ent->isLight && sel && !ent->data.args.GetString( "light_target", NULL ) ) {
			const idVec3 radius = ent->data.args.GetVector( "light_radius", "320 320 320" );
			const idVec3 center = ent->Origin() + ent->data.args.GetVector( "light_center" );
			ImVec2 ra = OrthoToScreen( v, r, center - radius );
			ImVec2 rb = OrthoToScreen( v, r, center + radius );
			dl->AddRect( ImVec2( Min( ra.x, rb.x ), Min( ra.y, rb.y ) ), ImVec2( Max( ra.x, rb.x ), Max( ra.y, rb.y ) ), IM_COL32( 255, 220, 120, 140 ) );
		}
		if ( !ent->isLight ) {
			// facing direction
			const idVec3 c3 = wb.GetCenter();
			const idVec3 dir = ent->Axis()[0];
			ImVec2 s0 = OrthoToScreen( v, r, c3 );
			ImVec2 s1 = OrthoToScreen( v, r, c3 + dir * ( wb.GetRadius() + 8.0f ) );
			dl->AddLine( s0, s1, c );
		}
	}

	// the 3D camera
	{
		ImVec2 cp = OrthoToScreen( v, r, fe->cam.origin );
		ImVec2 fwd = OrthoToScreen( v, r, fe->cam.origin + fe->cam.axis[0] * ( 24.0f / v.zoom ) );
		dl->AddCircle( cp, 5.0f, IM_COL32( 120, 220, 255, 255 ), 12, 2.0f );
		dl->AddLine( cp, fwd, IM_COL32( 120, 220, 255, 255 ), 2.0f );
	}

	static const char *names[] = { "3D", "Top (X/Y)", "Front (X/Z)", "Side (Y/Z)" };
	dl->AddText( r.min + ImVec2( 6, 4 ), IM_COL32( 220, 220, 220, 255 ), names[ v.type ] );
	if ( truncated ) {
		dl->AddText( r.min + ImVec2( 6, 20 ), IM_COL32( 255, 170, 80, 255 ), "Zoom in to see every outline" );
	}
	(void)world;
}

// what is under a point of a grid view: entity boxes first (they are small), then the smallest brush
static bool PickOrtho( int index, const forgeRect_t &r, const ImVec2 &mouse, forgeSel_t &hit ) {
	const forgeOrtho_t &v = fe->ortho[index];
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );
	const idVec2 p = ScreenToOrtho( v, r, mouse );
	const float tol = 4.0f / v.zoom;
	float bestArea = idMath::INFINITY;
	bool found = false;

	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !Selectable( ent ) ) {
			continue;
		}
		const bool isWorld = ent->IsWorld();
		if ( ent->data.brushes.Num() ) {
			const idVec3 org = isWorld ? vec3_origin : ent->Origin();
			const idMat3 axis = isWorld ? mat3_identity : ent->Axis();
			for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
				const forgeBrush &brush = ent->data.brushes[b];
				if ( !brush.IsValid() ) {
					continue;
				}
				idBounds wb;
				wb.FromTransformedBounds( brush.bounds, org, axis );
				if ( p.x < wb[0][ax] - tol || p.x > wb[1][ax] + tol || p.y < wb[0][ay] - tol || p.y > wb[1][ay] + tol ) {
					continue;
				}
				float area = ( wb[1][ax] - wb[0][ax] ) * ( wb[1][ay] - wb[0][ay] );
				if ( area < bestArea ) {
					bestArea = area;
					hit.uid = ent->data.uid;
					hit.brush = isWorld ? b : -1;
					found = true;
				}
			}
			continue;
		}
		if ( isWorld ) {
			continue;
		}
		idBounds wb = ent->isLight ? idBounds( ent->Origin() ).Expand( 8.0f ) : ent->WorldBounds();
		if ( p.x < wb[0][ax] - tol || p.x > wb[1][ax] + tol || p.y < wb[0][ay] - tol || p.y > wb[1][ay] + tol ) {
			continue;
		}
		// point entities win over the brushes around them
		float area = ( wb[1][ax] - wb[0][ax] ) * ( wb[1][ay] - wb[0][ay] ) * 0.01f;
		if ( area < bestArea ) {
			bestArea = area;
			hit.uid = ent->data.uid;
			hit.brush = -1;
			found = true;
		}
	}
	return found;
}

/*
===============================================================================

	Creating things

===============================================================================
*/

static forgeBrush MakeBoxBrush( const idBounds &b, const char *material ) {
	forgeBrush brush;
	for ( int axis = 0; axis < 3; axis++ ) {
		for ( int side = 0; side < 2; side++ ) {
			forgeBrushSide_t &s = brush.sides.Alloc();
			idVec3 n( 0, 0, 0 );
			n[axis] = side ? 1.0f : -1.0f;
			s.plane = idPlane( n, side ? b[1][axis] : -b[0][axis] );
			// 1/128: a texture repeats every 128 units, the classic editor's default scale
			s.texMat[0].Set( 1.0f / 128.0f, 0.0f, 0.0f );
			s.texMat[1].Set( 0.0f, 1.0f / 128.0f, 0.0f );
			s.material = material;
		}
	}
	brush.BuildWindings();
	return brush;
}

static idCVar forge_defaultMaterial( "forge_defaultMaterial", "_default", CVAR_SYSTEM | CVAR_ARCHIVE, "Forge editor: material given to new brushes" );

static forgeEntity *CreateEntityAt( const char *classname, const idVec3 &origin, bool select ) {
	idDict args;
	args.Set( "classname", classname );
	args.Set( "name", fe->doc.UniqueName( classname ) );
	args.SetVector( "origin", origin );
	if ( !idStr::Icmp( classname, "light" ) ) {
		args.Set( "light_radius", "320 320 320" );
	}
	forgeEntity *ent = fe->doc.CreateEntity( args );
	fe->doc.NoteCreated( ent );
	if ( select ) {
		SelectItem( ent->data.uid, -1, false, false );
	}
	return ent;
}

static void PlaceEntity( const char *classname ) {
	fe->doc.BeginChange( va( "Create %s", classname ) );
	CreateEntityAt( classname, PlacementPoint(), true );
	fe->doc.EndChange();
}

static void CreateBoxBrush( void ) {
	const float size = Max( 64.0f, (float)fe->GridSize() * 4.0f );
	const idVec3 c = PlacementPoint();
	forgeEntity *world = fe->doc.World();
	fe->doc.BeginChange( "Create box brush" );
	fe->doc.Touch( world );
	int index = world->data.brushes.Append( MakeBoxBrush( idBounds( c - idVec3( size, size, size ) * 0.5f, c + idVec3( size, size, size ) * 0.5f ), forge_defaultMaterial.GetString() ) );
	MarkEntityChanged( world, true );
	fe->doc.EndChange();
	SelectItem( world->data.uid, index, false, false );
}

// a sealed hollow box with a light and a player start: the smallest map dmap compiles and the game plays
static void CreateRoom( void ) {
	const idVec3 c = PlacementPoint();
	const float wall = Max( 8.0f, (float)fe->GridSize() );
	const idVec3 half( 256.0f, 256.0f, 128.0f );
	const idBounds inner( c - half, c + half );
	const idBounds outer = inner.Expand( wall );
	forgeEntity *world = fe->doc.World();
	const char *mat = forge_defaultMaterial.GetString();

	fe->doc.BeginChange( "Create room" );
	fe->doc.Touch( world );
	ClearSelection();
	for ( int axis = 0; axis < 3; axis++ ) {
		for ( int side = 0; side < 2; side++ ) {
			idBounds b = outer;
			if ( side ) {
				b[0][axis] = inner[1][axis];
			} else {
				b[1][axis] = inner[0][axis];
			}
			int index = world->data.brushes.Append( MakeBoxBrush( b, mat ) );
			SelectItem( world->data.uid, index, true, false );
		}
	}
	MarkEntityChanged( world, true );
	forgeEntity *light = CreateEntityAt( "light", c + idVec3( 0, 0, half.z * 0.5f ), false );
	light->data.args.Set( "light_radius", va( "%g %g %g", half.x * 1.5f, half.y * 1.5f, half.z * 1.5f ) );
	bool haveStart = false;
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		if ( !idStr::Icmp( fe->doc.entities[i]->ClassName(), "info_player_start" ) ) {
			haveStart = true;
		}
	}
	if ( !haveStart ) {
		CreateEntityAt( "info_player_start", idVec3( c.x, c.y, inner[0].z + 1.0f ), false );
	}
	fe->doc.EndChange();
	fe->Message( false, "created a room with a light%s", haveStart ? "" : " and a player start" );
}

/*
===============================================================================

	Map files, entering/leaving the editor, play-testing

===============================================================================
*/

static void OnEntityRemoved( forgeEntity *ent ) {
	if ( fe ) {
		fe->scene.FreeEntity( ent );
	}
}

static void ResetViewsToStart( void ) {
	// start where the player would: the first info_player_start, at eye height
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		forgeEntity *ent = fe->doc.entities[i];
		if ( !idStr::Icmp( ent->ClassName(), "info_player_start" ) ) {
			fe->cam.origin = ent->Origin() + idVec3( 0, 0, 68 );
			fe->cam.yaw = ent->data.args.GetFloat( "angle" );
			fe->cam.pitch = 0.0f;
			UpdateCameraAxis();
			for ( int k = 0; k < 3; k++ ) {
				fe->ortho[k].center.x = fe->cam.origin[ fe->ortho[k].type == VIEW_SIDE ? 1 : 0 ];
				fe->ortho[k].center.y = fe->cam.origin[ fe->ortho[k].type == VIEW_TOP ? 1 : 2 ];
			}
			return;
		}
	}
	fe->cam.origin.Set( -256.0f, 0.0f, 128.0f );
	fe->cam.yaw = 0.0f;
	fe->cam.pitch = 15.0f;
	UpdateCameraAxis();
}

static void AfterDocumentReplaced( void ) {
	ClearSelection();
	fe->hiddenLayers.Clear();
	fe->lockedLayers.Clear();
	// light the view if the map has lights, else show it evenly lit so a new map isn't black
	fe->lit = false;
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		fe->scene.UpdateEntityDisplay( fe->doc.entities[i] );
		if ( fe->doc.entities[i]->isLight ) {
			fe->lit = true;
		}
	}
	ResetViewsToStart();
}

static bool LoadMap( const char *name ) {
	if ( !fe->doc.Load( name ) ) {
		fe->Message( true, "couldn't open maps/%s.map", name );
		return false;
	}
	AfterDocumentReplaced();
	fe->Message( false, "opened maps/%s.map", fe->doc.mapName.c_str() );
	return true;
}

static void NewMap( void ) {
	fe->doc.New();
	AfterDocumentReplaced();
	fe->Message( false, "new map" );
}

static bool SaveMap( const char *name ) {
	if ( !fe->doc.Save( name ) ) {
		fe->Message( true, "couldn't save maps/%s.map", name );
		return false;
	}
	fe->Message( false, "saved maps/%s.map", fe->doc.mapName.c_str() );
	return true;
}

static void EnterEditor( const char *mapToOpen ) {
	if ( !fe ) {
		fe = new forgeEditor();
		fe->doc.onEntityRemoved = OnEntityRemoved;
	}
	const bool fromPlaytest = ( fe->state == FS_PLAYTEST );
	idStr runningMap;
	if ( sessLocal.mapSpawned ) {
		runningMap = sessLocal.currentMapName;
	}

	// the editor owns the screen: no game, no menu
	sessLocal.Stop();
	fe->state = FS_EDITING;
	fe->scene.Init();
	// level loads purge models and images the editor's render world pointed at: rebuild everything
	fe->scene.FreeAll( fe->doc );
	if ( fe->unlitLight >= 0 ) {
		fe->scene.world->FreeLightDef( fe->unlitLight );
		fe->unlitLight = -1;
	}
	UpdateCameraAxis();

	if ( mapToOpen && mapToOpen[0] ) {
		if ( !LoadMap( mapToOpen ) && !fe->doc.entities.Num() ) {
			NewMap();
		}
	} else if ( !fe->doc.entities.Num() ) {
		// opening the editor from a running level edits that level, when its .map source exists
		if ( !( runningMap.Length() && LoadMap( runningMap ) ) ) {
			NewMap();
		}
	} else if ( fromPlaytest ) {
		fe->Message( false, "back from the play-test" );
	}
	D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Forge );
}

static void ExitEditor( void ) {
	if ( !fe || fe->state == FS_CLOSED ) {
		return;
	}
	EndDrag();
	fe->state = FS_CLOSED;
	D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Forge );
	fe->scene.FreeAll( fe->doc );
	if ( fe->unlitLight >= 0 && fe->scene.world ) {
		fe->scene.world->FreeLightDef( fe->unlitLight );
	}
	fe->unlitLight = -1;
	fe->scene.Shutdown();
	sessLocal.StartMenu();
}

static ID_TIME_T ProcFileTime( const char *mapName ) {
	ID_TIME_T stamp = 0;
	if ( fileSystem->ReadFile( va( "maps/%s.proc", mapName ), NULL, &stamp ) < 0 ) {
		return 0;
	}
	return stamp;
}

static ID_TIME_T playOldProcTime = 0;

// saves, then queues dmap (which also builds the AAS files) and the check that starts the map
static void StartPlaytest( bool fromCamera ) {
	if ( !fe->doc.mapName.Length() ) {
		fe->openPopupRequest[ POPUP_SAVEAS ] = true;
		fe->Message( false, "save the map once before playing it" );
		return;
	}
	if ( !SaveMap( fe->doc.mapName ) ) {
		return;
	}
	EndDrag();
	fe->playMap = fe->doc.mapName;
	fe->playFromCamera = fromCamera;
	playOldProcTime = ProcFileTime( fe->playMap );
	fe->Message( false, "compiling maps/%s (dmap + AAS), see the console for progress...", fe->playMap.c_str() );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "dmap \"maps/%s\"\n", fe->playMap.c_str() ) );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "forge_playBuilt\n" );
}

static void ForgePlayBuilt_f( const idCmdArgs &args ) {
	if ( !fe || fe->state != FS_EDITING || !fe->playMap.Length() ) {
		return;
	}
	ID_TIME_T stamp = ProcFileTime( fe->playMap );
	if ( stamp == 0 || stamp == playOldProcTime ) {
		fe->Message( true, "dmap didn't produce maps/%s.proc: the map probably leaks or has no info_player_start (see the console)", fe->playMap.c_str() );
		fe->playMap.Clear();
		return;
	}
	const idVec3 org = fe->cam.origin - idVec3( 0, 0, 68 );
	const float yaw = fe->cam.yaw;
	const bool fromCamera = fe->playFromCamera;
	const idStr map = fe->playMap;
	fe->playMap.Clear();

	fe->state = FS_PLAYTEST;
	D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Forge );
	fe->scene.FreeAll( fe->doc );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map \"%s\"\n", map.c_str() ) );
	if ( fromCamera ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "setviewpos %f %f %f %f\n", org.x, org.y, org.z, yaw ) );
	}
	common->Printf( "Forge: play-testing maps/%s, press F8 to return to the editor\n", map.c_str() );
}

static void RequestAction( int action, const char *map = NULL ) {
	fe->pendingMap = map ? map : "";
	if ( fe->doc.modified ) {
		fe->pendingAction = action;
		fe->openPopupRequest[ POPUP_DISCARD ] = true;
		return;
	}
	fe->pendingAction = ACTION_NONE;
	switch ( action ) {
		case ACTION_NEW:	NewMap(); break;
		case ACTION_OPEN:
			if ( fe->pendingMap.Length() ) {
				LoadMap( fe->pendingMap );
			} else {
				fe->openPopupRequest[ POPUP_OPEN ] = true;
			}
			break;
		case ACTION_EXIT:	ExitEditor(); break;
	}
}

static void DoUndo( bool redo ) {
	EndDrag();
	if ( redo ) {
		fe->doc.Redo();
	} else {
		fe->doc.Undo();
	}
	ValidateSelection();
}

/*
===============================================================================

	View interaction

===============================================================================
*/

static void HandleView3D( const forgeRect_t &r ) {
	ImGuiIO &io = ImGui::GetIO();
	ImGui::SetCursorScreenPos( r.min );
	ImGui::InvisibleButton( "##view3d", ImVec2( Max( r.Width(), 1.0f ), Max( r.Height(), 1.0f ) ),
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle );
	const bool hovered = ImGui::IsItemHovered();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->PushClipRect( r.min, r.max, true );

	fe->cam.rect = r;
	UpdateCameraFov();
	const ImVec2 mouse = io.MousePos;
	const bool typing = io.WantTextInput;

	// fly: hold the right mouse button, look with the mouse, move with WASD, Q/E down/up
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Right ) ) {
		fe->flying = true;
	}
	if ( !ImGui::IsMouseDown( ImGuiMouseButton_Right ) ) {
		fe->flying = false;
	}
	if ( fe->flying ) {
		fe->cam.yaw -= io.MouseDelta.x * 0.15f;
		fe->cam.pitch += io.MouseDelta.y * 0.15f;
		UpdateCameraAxis();
		if ( io.MouseWheel != 0.0f ) {
			forge_cameraSpeed.SetFloat( idMath::ClampFloat( 10.0f, 10000.0f, forge_cameraSpeed.GetFloat() * idMath::Pow( 1.2f, io.MouseWheel ) ) );
		}
		if ( !typing ) {
			const float speed = forge_cameraSpeed.GetFloat() * ( io.KeyShift ? 3.0f : 1.0f ) * io.DeltaTime;
			idVec3 move( 0, 0, 0 );
			if ( ImGui::IsKeyDown( ImGuiKey_W ) ) { move += fe->cam.axis[0]; }
			if ( ImGui::IsKeyDown( ImGuiKey_S ) ) { move -= fe->cam.axis[0]; }
			if ( ImGui::IsKeyDown( ImGuiKey_A ) ) { move += fe->cam.axis[1]; }
			if ( ImGui::IsKeyDown( ImGuiKey_D ) ) { move -= fe->cam.axis[1]; }
			if ( ImGui::IsKeyDown( ImGuiKey_E ) ) { move.z += 1.0f; }
			if ( ImGui::IsKeyDown( ImGuiKey_Q ) ) { move.z -= 1.0f; }
			fe->cam.origin += move * speed;
		}
	} else if ( hovered && io.MouseWheel != 0.0f ) {
		fe->cam.origin += fe->cam.axis[0] * ( io.MouseWheel * 64.0f * ( io.KeyShift ? 4.0f : 1.0f ) );
	}

	// pan: middle mouse button
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Middle ) ) {
		fe->panning3D = true;
	}
	if ( !ImGui::IsMouseDown( ImGuiMouseButton_Middle ) ) {
		fe->panning3D = false;
	}
	if ( fe->panning3D ) {
		const float scale = forge_cameraSpeed.GetFloat() * 0.0025f;
		fe->cam.origin += fe->cam.axis[1] * ( io.MouseDelta.x * scale ) + fe->cam.axis[2] * ( io.MouseDelta.y * scale );
	}

	// orbit: Alt + left mouse button, around the selection (or a point ahead)
	if ( hovered && io.KeyAlt && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
		fe->orbiting = true;
	}
	if ( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
		fe->orbiting = false;
	}
	if ( fe->orbiting ) {
		idVec3 pivot = fe->selection.Num() ? SelectionPivot() : fe->cam.origin + fe->cam.axis[0] * 256.0f;
		float dist = ( pivot - fe->cam.origin ).Length();
		fe->cam.yaw -= io.MouseDelta.x * 0.25f;
		fe->cam.pitch += io.MouseDelta.y * 0.25f;
		UpdateCameraAxis();
		fe->cam.origin = pivot - fe->cam.axis[0] * dist;
	}

	// gizmo drag, else click to select
	forgeHandle_t hover = HANDLE_NONE;
	if ( hovered && !fe->flying && !fe->orbiting && !fe->drag.active ) {
		hover = GizmoHitTest( mouse );
	}
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && !io.KeyAlt ) {
		if ( hover != HANDLE_NONE ) {
			StartGizmoDrag( hover, mouse );
		} else {
			fe->pressView = -1;
			fe->pressMouse = mouse;
		}
	}
	if ( fe->drag.active && fe->drag.view == -1 ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			UpdateGizmoDrag( mouse );
		} else {
			EndDrag();
		}
	}
	if ( fe->pressView == -1 && ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
		ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y < 16.0f ) {
			idVec3 rs, rd;
			MouseRay( mouse, rs, rd );
			forgeSel_t hit;
			float dist;
			if ( PickRay( rs, rd, hit, dist ) ) {
				SelectItem( hit.uid, hit.brush, io.KeyShift, io.KeyCtrl );
			} else if ( !io.KeyShift && !io.KeyCtrl ) {
				ClearSelection();
			}
		}
		fe->pressView = -2;
	}

	DrawSceneOverlay( dl );
	DrawGizmo( dl, hover );

	// view label and the camera speed while flying
	dl->AddText( r.min + ImVec2( 6, 4 ), IM_COL32( 230, 230, 230, 255 ), fe->lit ? "3D  (lit)" : "3D  (unlit)" );
	if ( fe->flying ) {
		dl->AddText( r.min + ImVec2( 6, 20 ), IM_COL32( 200, 200, 200, 255 ), va( "speed %.0f  (wheel changes it)", forge_cameraSpeed.GetFloat() ) );
	}
	dl->PopClipRect();
}

static void HandleOrthoView( int index, const forgeRect_t &r ) {
	ImGuiIO &io = ImGui::GetIO();
	forgeOrtho_t &v = fe->ortho[index];
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );

	ImGui::SetCursorScreenPos( r.min );
	ImGui::InvisibleButton( va( "##ortho%d", index ), ImVec2( Max( r.Width(), 1.0f ), Max( r.Height(), 1.0f ) ),
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle );
	const bool hovered = ImGui::IsItemHovered();
	const bool active = ImGui::IsItemActive();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->PushClipRect( r.min, r.max, true );
	const ImVec2 mouse = io.MousePos;

	// zoom around the mouse
	if ( hovered && io.MouseWheel != 0.0f ) {
		idVec2 before = ScreenToOrtho( v, r, mouse );
		v.zoom = idMath::ClampFloat( 0.005f, 64.0f, v.zoom * idMath::Pow( 1.25f, io.MouseWheel ) );
		idVec2 after = ScreenToOrtho( v, r, mouse );
		v.center += before - after;
	}
	// pan with the right or middle button
	if ( active && ( ImGui::IsMouseDown( ImGuiMouseButton_Right ) || ImGui::IsMouseDown( ImGuiMouseButton_Middle ) ) ) {
		v.center.x -= io.MouseDelta.x / v.zoom;
		v.center.y += io.MouseDelta.y / v.zoom;
	}

	// left button: select, and drag to move in the view plane
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) ) {
		fe->pressView = index;
		fe->pressMouse = mouse;
		forgeSel_t hit;
		fe->pressOnSelection = false;
		if ( PickOrtho( index, r, mouse, hit ) ) {
			if ( !IsSelected( hit.uid, hit.brush ) && !io.KeyCtrl ) {
				SelectItem( hit.uid, hit.brush, io.KeyShift, false );
			}
			fe->pressOnSelection = IsSelected( hit.uid, hit.brush );
		}
	}
	if ( fe->pressView == index && ImGui::IsMouseDown( ImGuiMouseButton_Left ) && fe->pressOnSelection && !fe->drag.active ) {
		ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y > 16.0f ) {
			BeginDrag( HANDLE_SCREEN, index, "Move" );
			idVec2 p = ScreenToOrtho( v, r, fe->pressMouse );
			fe->drag.startHit.Zero();
			fe->drag.startHit[ax] = p.x;
			fe->drag.startHit[ay] = p.y;
		}
	}
	if ( fe->drag.active && fe->drag.view == index ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			idVec2 p = ScreenToOrtho( v, r, mouse );
			forgeXform_t x;
			x.type = XFORM_TRANSLATE;
			x.delta.Zero();
			x.delta[ax] = p.x - fe->drag.startHit[ax];
			x.delta[ay] = p.y - fe->drag.startHit[ay];
			if ( fe->snap ) {
				x.delta = SnapVec( x.delta, (float)fe->GridSize() );
			}
			ApplyDragTransform( x );
		} else {
			EndDrag();
		}
	}
	if ( fe->pressView == index && ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
		ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y < 16.0f ) {
			forgeSel_t hit;
			if ( PickOrtho( index, r, mouse, hit ) ) {
				if ( io.KeyCtrl ) {
					SelectItem( hit.uid, hit.brush, true, true );
				} else if ( !io.KeyShift ) {
					SelectItem( hit.uid, hit.brush, false, false );
				}
			} else if ( !io.KeyShift && !io.KeyCtrl ) {
				ClearSelection();
			}
		}
		fe->pressView = -2;
	}

	DrawOrthoView( index, r, dl );
	dl->PopClipRect();
}

/*
===============================================================================

	Panels

===============================================================================
*/

// edits a text value; returns true (with the text in result) when the edit is committed
static bool InputTextCommit( const char *label, const char *value, idStr &result, float width = -FLT_MIN ) {
	static ImGuiID activeId = 0;
	static char activeBuf[1024];
	char localBuf[1024];
	const ImGuiID id = ImGui::GetID( label );
	char *buf = ( id == activeId ) ? activeBuf : localBuf;
	if ( id != activeId ) {
		idStr::Copynz( localBuf, value, sizeof( localBuf ) );
	}
	ImGui::SetNextItemWidth( width );
	ImGui::InputText( label, buf, sizeof( localBuf ) );
	if ( ImGui::IsItemActivated() ) {
		activeId = id;
		idStr::Copynz( activeBuf, buf, sizeof( activeBuf ) );
	}
	bool commit = false;
	if ( ImGui::IsItemDeactivatedAfterEdit() ) {
		result = buf;
		commit = true;
	}
	if ( ImGui::IsItemDeactivated() && activeId == id ) {
		activeId = 0;
	}
	return commit;
}

static void SetEntityKey( forgeEntity *ent, const char *key, const char *value ) {
	fe->doc.BeginChange( va( "Set %s", key ), true );
	fe->doc.Touch( ent );
	// renaming a brush entity renames its model with it (dmap names the model after the entity)
	if ( !idStr::Icmp( key, "name" ) && !idStr::Icmp( ent->data.args.GetString( "model" ), ent->Name() ) ) {
		ent->data.args.Set( "model", value );
	}
	if ( value && value[0] ) {
		ent->data.args.Set( key, value );
	} else {
		ent->data.args.Delete( key );
	}
	MarkEntityChanged( ent, ent->data.brushes.Num() > 0 || ent->data.patches.Num() > 0 );
	fe->doc.EndChange();
}

static void DrawToolbar( const ImVec2 &pos, const ImVec2 &size ) {
	ImGui::SetNextWindowPos( pos );
	ImGui::SetNextWindowSize( size );
	ImGui::Begin( "##forgetoolbar", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus );

	static const char *toolNames[] = { "Select (Q)", "Move (W)", "Rotate (E)", "Scale (R)" };
	for ( int i = 0; i < 4; i++ ) {
		if ( i ) {
			ImGui::SameLine();
		}
		const bool on = ( fe->tool == i );
		if ( on ) {
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
		}
		if ( ImGui::Button( toolNames[i] ) ) {
			fe->tool = (forgeTool_t)i;
		}
		if ( on ) {
			ImGui::PopStyleColor();
		}
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	ImGui::SameLine();
	if ( ImGui::Button( fe->localSpace ? "Local" : "World" ) ) {
		fe->localSpace = !fe->localSpace;
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Gizmo axes: the world's or the selected entity's own" );
	}
	ImGui::SameLine();
	ImGui::Checkbox( "Snap", &fe->snap );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 70 );
	if ( ImGui::BeginCombo( "Grid", va( "%d", fe->GridSize() ) ) ) {
		for ( int p = 0; p <= 8; p++ ) {
			if ( ImGui::Selectable( va( "%d", 1 << p ), p == fe->gridPower ) ) {
				fe->gridPower = p;
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "[ and ] change the grid size" );
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 60 );
	if ( ImGui::BeginCombo( "Angle", va( "%g", fe->rotateSnap ) ) ) {
		static const float angles[] = { 1, 5, 15, 45, 90 };
		for ( int i = 0; i < 5; i++ ) {
			if ( ImGui::Selectable( va( "%g", angles[i] ), angles[i] == fe->rotateSnap ) ) {
				fe->rotateSnap = angles[i];
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	bool texLock = forge_textureLock.GetBool();
	if ( ImGui::Checkbox( "Texture lock", &texLock ) ) {
		forge_textureLock.SetBool( texLock );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	ImGui::SameLine();
	ImGui::Checkbox( "Lit", &fe->lit );
	ImGui::SameLine();
	if ( ImGui::Button( fe->fourViews ? "1 view" : "4 views" ) ) {
		fe->fourViews = !fe->fourViews;
	}

	// play buttons on the right
	const float playWidth = ImGui::CalcTextSize( "Play from camera" ).x + ImGui::CalcTextSize( "Play" ).x + ImGui::GetStyle().FramePadding.x * 4 + ImGui::GetStyle().ItemSpacing.x * 2;
	ImGui::SameLine( Max( ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - playWidth - ImGui::GetStyle().WindowPadding.x ) );
	ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.20f, 0.45f, 0.22f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImVec4( 0.26f, 0.58f, 0.28f, 1.0f ) );
	if ( ImGui::Button( "Play" ) ) {
		StartPlaytest( false );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Save, compile (dmap + AAS) and play from the player start (Ctrl+P). F8 comes back." );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Play from camera" ) ) {
		StartPlaytest( true );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Like Play, but start where the 3D camera is (Ctrl+Shift+P)" );
	}
	ImGui::PopStyleColor( 2 );
	ImGui::End();
}

static void DrawOutliner( void ) {
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##filter", "Filter by name or class", fe->outlinerFilter, sizeof( fe->outlinerFilter ) );
	ImGui::BeginChild( "##outlinerlist", ImVec2( 0, 0 ), ImGuiChildFlags_None );
	forgeEntity *world = fe->doc.World();
	if ( world ) {
		ImGui::TextDisabled( "World: %d brushes, %d patches", world->data.brushes.Num(), world->data.patches.Num() );
	}
	for ( int l = 0; l < fe->doc.layers.Num(); l++ ) {
		const char *layer = fe->doc.layers[l];
		ImGui::SetNextItemOpen( true, ImGuiCond_Once );
		const bool hidden = IsLayerHidden( layer );
		if ( hidden ) {
			ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
		}
		const bool open = ImGui::TreeNode( va( "%s%s##layer%d", layer, hidden ? " (hidden)" : "", l ) );
		if ( hidden ) {
			ImGui::PopStyleColor();
		}
		if ( !open ) {
			continue;
		}
		for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
			forgeEntity *ent = fe->doc.entities[i];
			if ( idStr::Icmp( ent->Layer(), layer ) ) {
				continue;
			}
			if ( fe->outlinerFilter[0] && idStr::FindText( ent->Name(), fe->outlinerFilter, false ) < 0
					&& idStr::FindText( ent->ClassName(), fe->outlinerFilter, false ) < 0 ) {
				continue;
			}
			ImGui::PushID( ent->data.uid );
			const bool sel = IsEntitySelected( ent->data.uid );
			if ( ImGui::Selectable( va( "%s", ent->Name() ), sel, ImGuiSelectableFlags_AllowDoubleClick ) ) {
				const ImGuiIO &io = ImGui::GetIO();
				SelectItem( ent->data.uid, -1, io.KeyShift, io.KeyCtrl );
				if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					FocusSelection();
				}
			}
			ImGui::SameLine();
			ImGui::TextDisabled( "%s", ent->ClassName() );
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
	ImGui::EndChild();
}

static void DrawLayers( void ) {
	int moveTo = -1, removeLayer = -1;
	if ( ImGui::BeginTable( "##layers", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit ) ) {
		ImGui::TableSetupColumn( "Show" );
		ImGui::TableSetupColumn( "Lock" );
		ImGui::TableSetupColumn( "Layer", ImGuiTableColumnFlags_WidthStretch );
		ImGui::TableSetupColumn( "" );
		ImGui::TableHeadersRow();
		for ( int l = 0; l < fe->doc.layers.Num(); l++ ) {
			const idStr layer = fe->doc.layers[l];
			ImGui::PushID( l );
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			bool shown = !IsLayerHidden( layer );
			if ( ImGui::Checkbox( "##show", &shown ) ) {
				if ( shown ) {
					fe->hiddenLayers.Remove( layer );
				} else {
					fe->hiddenLayers.AddUnique( layer );
				}
			}
			ImGui::TableSetColumnIndex( 1 );
			bool locked = IsLayerLocked( layer );
			if ( ImGui::Checkbox( "##lock", &locked ) ) {
				if ( locked ) {
					fe->lockedLayers.AddUnique( layer );
				} else {
					fe->lockedLayers.Remove( layer );
				}
			}
			ImGui::TableSetColumnIndex( 2 );
			ImGui::TextUnformatted( layer );
			ImGui::TableSetColumnIndex( 3 );
			if ( ImGui::SmallButton( "Move here" ) ) {
				moveTo = l;
			}
			if ( l > 0 ) {
				ImGui::SameLine();
				if ( ImGui::SmallButton( "X" ) ) {
					removeLayer = l;
				}
				if ( ImGui::IsItemHovered() ) {
					ImGui::SetTooltip( "Remove the layer, its entities go to Default" );
				}
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if ( moveTo >= 0 ) {
		SetSelectionLayer( fe->doc.layers[ moveTo ] );
	}
	if ( removeLayer > 0 ) {
		const idStr layer = fe->doc.layers[ removeLayer ];
		fe->doc.BeginChange( "Remove layer" );
		for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
			forgeEntity *ent = fe->doc.entities[i];
			if ( !idStr::Icmp( ent->Layer(), layer ) ) {
				fe->doc.Touch( ent );
				ent->data.args.Delete( "forge_layer" );
				MarkEntityChanged( ent, false );
			}
		}
		fe->doc.EndChange();
		fe->doc.layers.RemoveIndex( removeLayer );
		fe->hiddenLayers.Remove( layer );
		fe->lockedLayers.Remove( layer );
	}
	ImGui::Separator();
	ImGui::SetNextItemWidth( -80 );
	ImGui::InputTextWithHint( "##newlayer", "New layer name", fe->newLayerName, sizeof( fe->newLayerName ) );
	ImGui::SameLine();
	if ( ImGui::Button( "Add layer" ) && fe->newLayerName[0] ) {
		fe->doc.layers.AddUnique( fe->newLayerName );
		fe->newLayerName[0] = '\0';
	}
	ImGui::TextWrapped( "Layers are saved as the \"forge_layer\" key, which the game ignores. Hidden layers are still compiled and played." );
}

static void DrawEntityInspector( forgeEntity *ent ) {
	const char *cls = ent->ClassName();
	ImGui::Text( "%s", cls );
	ImGui::Separator();

	idStr text;
	if ( !ent->IsWorld() && InputTextCommit( "Name", ent->Name(), text ) && text.Length() && !fe->doc.FindByName( text ) ) {
		SetEntityKey( ent, "name", text );
	}

	if ( !ent->IsWorld() ) {
		// transform
		idVec3 org = ent->Origin();
		if ( ImGui::DragFloat3( "Origin", org.ToFloatPtr(), 1.0f, 0.0f, 0.0f, "%.2f" ) ) {
			fe->doc.BeginChange( "Move", true );
			fe->doc.Touch( ent );
			forgeXform_t x;
			x.type = XFORM_TRANSLATE;
			x.delta = org - ent->Origin();
			TransformEntity( ent, x );
			fe->doc.EndChange();
		}
		idAngles ang = ent->Axis().ToAngles();
		idVec3 pyr( ang.pitch, ang.yaw, ang.roll );
		if ( ImGui::DragFloat3( "Pitch/Yaw/Roll", pyr.ToFloatPtr(), 0.5f, 0.0f, 0.0f, "%.1f" ) ) {
			fe->doc.BeginChange( "Rotate", true );
			fe->doc.Touch( ent );
			ent->SetAxis( idAngles( pyr.x, pyr.y, pyr.z ).ToMat3() );
			MarkEntityChanged( ent, false );
			fe->doc.EndChange();
		}
	}

	// lights: the common keys as real controls
	if ( ent->isLight ) {
		ImGui::SeparatorText( "Light" );
		idVec3 color = ent->data.args.GetVector( "_color", "1 1 1" );
		if ( ImGui::ColorEdit3( "Color", color.ToFloatPtr(), ImGuiColorEditFlags_Float ) ) {
			SetEntityKey( ent, "_color", color.ToString( 3 ) );
		}
		if ( !ent->data.args.GetString( "light_target", NULL ) ) {
			idVec3 radius = ent->data.args.GetVector( "light_radius", "320 320 320" );
			if ( ImGui::DragFloat3( "Radius", radius.ToFloatPtr(), 1.0f, 1.0f, 65536.0f, "%.0f" ) ) {
				SetEntityKey( ent, "light_radius", radius.ToString( 0 ) );
			}
		}
		static const char *flags[] = { "noshadows", "nospecular", "nodiffuse", "falloff" };
		static const char *labels[] = { "No shadows", "No specular", "No diffuse", "Falloff" };
		for ( int i = 0; i < 3; i++ ) {
			bool on = ent->data.args.GetBool( flags[i] );
			if ( i ) {
				ImGui::SameLine();
			}
			if ( ImGui::Checkbox( labels[i], &on ) ) {
				SetEntityKey( ent, flags[i], on ? "1" : "" );
			}
		}
		(void)flags[3];
		(void)labels[3];
		if ( InputTextCommit( "Texture", ent->data.args.GetString( "texture" ), text ) ) {
			SetEntityKey( ent, "texture", text );
		}
	}

	if ( ent->data.brushes.Num() && !ent->IsWorld() ) {
		ImGui::Text( "%d brush(es), %d patch(es)", ent->data.brushes.Num(), ent->data.patches.Num() );
		if ( ImGui::Button( "Move brushes to world" ) ) {
			EntityToWorld( ent );
			return;
		}
	}

	// every key/value
	ImGui::SeparatorText( "Keys" );
	int deleteIndex = -1;
	if ( ImGui::BeginTable( "##keys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable ) ) {
		ImGui::TableSetupColumn( "Key", ImGuiTableColumnFlags_WidthStretch, 0.4f );
		ImGui::TableSetupColumn( "Value", ImGuiTableColumnFlags_WidthStretch, 0.6f );
		ImGui::TableSetupColumn( "", ImGuiTableColumnFlags_WidthFixed, 20.0f );
		for ( int i = 0; i < ent->data.args.GetNumKeyVals(); i++ ) {
			const idKeyValue *kv = ent->data.args.GetKeyVal( i );
			ImGui::PushID( i );
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex( 0 );
			ImGui::TextUnformatted( kv->GetKey() );
			ImGui::TableSetColumnIndex( 1 );
			const idStr key = kv->GetKey();
			if ( ent->IsWorld() && !key.Icmp( "classname" ) ) {
				ImGui::TextUnformatted( kv->GetValue() );	// worldspawn must stay worldspawn
			} else if ( InputTextCommit( "##v", kv->GetValue(), text ) ) {
				if ( key.Icmp( "name" ) || ( text.Length() && !fe->doc.FindByName( text ) ) ) {
					SetEntityKey( ent, key, text );
				}
			}
			ImGui::TableSetColumnIndex( 2 );
			if ( key.Icmp( "classname" ) && key.Icmp( "name" ) && ImGui::SmallButton( "x" ) ) {
				deleteIndex = i;
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if ( deleteIndex >= 0 ) {
		SetEntityKey( ent, ent->data.args.GetKeyVal( deleteIndex )->GetKey(), "" );
	}
	static char newKey[128], newValue[256];
	ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x * 0.4f );
	ImGui::InputTextWithHint( "##nk", "key", newKey, sizeof( newKey ) );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( ImGui::GetContentRegionAvail().x - 50 );
	ImGui::InputTextWithHint( "##nv", "value", newValue, sizeof( newValue ) );
	ImGui::SameLine();
	if ( ImGui::Button( "Add" ) && newKey[0] ) {
		SetEntityKey( ent, newKey, newValue );
		newKey[0] = newValue[0] = '\0';
	}

	// the entityDef's description, when it has one
	const idDict *def = gameEdit ? gameEdit->FindEntityDefDict( cls, false ) : NULL;
	if ( def && def->GetString( "editor_usage", NULL ) ) {
		ImGui::SeparatorText( "Usage" );
		ImGui::TextWrapped( "%s", def->GetString( "editor_usage" ) );
	}
}

static void DrawInspector( void ) {
	ValidateSelection();
	forgeEntity *single = SingleSelectedEntity();
	if ( single ) {
		DrawEntityInspector( single );
		return;
	}
	int brushes = 0, ents = 0;
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 ) {
			brushes++;
		} else {
			ents++;
		}
	}
	if ( !fe->selection.Num() ) {
		ImGui::TextDisabled( "Nothing selected: map settings" );
		ImGui::Separator();
		if ( fe->doc.World() ) {
			DrawEntityInspector( fe->doc.World() );
		}
		return;
	}
	ImGui::Text( "%d brush(es), %d entit%s selected", brushes, ents, ents == 1 ? "y" : "ies" );
	idBounds b = SelectionBounds();
	if ( !b.IsCleared() ) {
		idVec3 size = b[1] - b[0];
		ImGui::TextDisabled( "Size %.0f x %.0f x %.0f", size.x, size.y, size.z );
	}
	ImGui::Separator();
	if ( brushes ) {
		forgeEntity *world = fe->doc.World();
		const forgeSel_t *first = NULL;
		for ( int i = 0; i < fe->selection.Num() && !first; i++ ) {
			if ( fe->selection[i].brush >= 0 ) {
				first = &fe->selection[i];
			}
		}
		idStr mat;
		const char *current = ( first && world->data.brushes[ first->brush ].sides.Num() ) ? world->data.brushes[ first->brush ].sides[0].material.c_str() : "";
		if ( InputTextCommit( "Material", current, mat ) && mat.Length() ) {
			fe->doc.BeginChange( "Set material" );
			fe->doc.Touch( world );
			for ( int i = 0; i < fe->selection.Num(); i++ ) {
				if ( fe->selection[i].brush >= 0 ) {
					forgeBrush &br = world->data.brushes[ fe->selection[i].brush ];
					for ( int s = 0; s < br.sides.Num(); s++ ) {
						br.sides[s].material = mat;
					}
				}
			}
			MarkEntityChanged( world, true );
			fe->doc.EndChange();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Sets every face of the selected brushes (per-face editing comes with the brush tools)" );
		}
		if ( ImGui::Button( "Make func_static" ) ) {
			BrushesToEntity( "func_static" );
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Make func_door" ) ) {
			BrushesToEntity( "func_door" );
		}
	}
	if ( ImGui::Button( "Duplicate (Ctrl+D)" ) ) {
		DuplicateSelection();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Delete (Del)" ) ) {
		DeleteSelection();
	}
}

static void CollectEntityClasses( void ) {
	if ( fe->entityClasses.Num() ) {
		return;
	}
	const int num = declManager->GetNumDecls( DECL_ENTITYDEF );
	for ( int i = 0; i < num; i++ ) {
		const idDeclEntityDef *def = static_cast<const idDeclEntityDef *>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		if ( !def ) {
			continue;
		}
		// the same rule the classic editor uses: only defs meant for placing have editor_* keys
		if ( def->dict.GetString( "editor_color", NULL ) || def->dict.GetString( "editor_usage", NULL ) || def->dict.GetString( "editor_mins", NULL ) ) {
			fe->entityClasses.Append( def->GetName() );
		}
	}
	fe->entityClasses.Sort();
}

static void DrawPalette( void ) {
	CollectEntityClasses();
	if ( ImGui::Button( "Box brush" ) ) {
		CreateBoxBrush();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Room" ) ) {
		CreateRoom();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "A sealed hollow box with a light (and a player start if the map has none)" );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Light" ) ) {
		PlaceEntity( "light" );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Player start" ) ) {
		PlaceEntity( "info_player_start" );
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 220 );
	ImGui::InputTextWithHint( "##pfilter", "Find an entity class", fe->paletteFilter, sizeof( fe->paletteFilter ) );
	ImGui::SameLine();
	const bool canPlace = fe->paletteSelected >= 0 && fe->paletteSelected < fe->entityClasses.Num();
	if ( ImGui::Button( "Place" ) && canPlace ) {
		PlaceEntity( fe->entityClasses[ fe->paletteSelected ] );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "(double-click a class to place it where the 3D view looks)" );

	ImGui::BeginChild( "##classes", ImVec2( 0, 0 ), ImGuiChildFlags_Borders );
	const float colWidth = 230.0f;
	const int columns = Max( 1, (int)( ImGui::GetContentRegionAvail().x / colWidth ) );
	if ( ImGui::BeginTable( "##classgrid", columns ) ) {
		for ( int i = 0; i < fe->entityClasses.Num(); i++ ) {
			const char *name = fe->entityClasses[i];
			if ( fe->paletteFilter[0] && idStr::FindText( name, fe->paletteFilter, false ) < 0 ) {
				continue;
			}
			ImGui::TableNextColumn();
			if ( ImGui::Selectable( name, i == fe->paletteSelected, ImGuiSelectableFlags_AllowDoubleClick ) ) {
				fe->paletteSelected = i;
				if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					PlaceEntity( name );
				}
			}
		}
		ImGui::EndTable();
	}
	ImGui::EndChild();
}

static void DrawMessages( void ) {
	ImGui::BeginChild( "##messages", ImVec2( 0, 0 ) );
	for ( int i = 0; i < fe->messages.Num(); i++ ) {
		if ( fe->messages[i].error ) {
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.35f, 1.0f ), "%s", fe->messages[i].text.c_str() );
		} else {
			ImGui::TextUnformatted( fe->messages[i].text );
		}
	}
	if ( ImGui::GetScrollY() >= ImGui::GetScrollMaxY() ) {
		ImGui::SetScrollHereY( 1.0f );
	}
	ImGui::EndChild();
}

/*
===============================================================================

	Menus, popups and shortcuts

===============================================================================
*/

static void DrawMenuBar( void ) {
	if ( !ImGui::BeginMainMenuBar() ) {
		return;
	}
	ImGui::TextColored( ImVec4( 1.0f, 0.55f, 0.18f, 1.0f ), "FORGE" );
	if ( ImGui::BeginMenu( "File" ) ) {
		if ( ImGui::MenuItem( "New map", "Ctrl+N" ) ) {
			RequestAction( ACTION_NEW );
		}
		if ( ImGui::MenuItem( "Open...", "Ctrl+O" ) ) {
			RequestAction( ACTION_OPEN );
		}
		if ( ImGui::MenuItem( "Save", "Ctrl+S" ) ) {
			if ( fe->doc.mapName.Length() ) {
				SaveMap( fe->doc.mapName );
			} else {
				fe->openPopupRequest[ POPUP_SAVEAS ] = true;
			}
		}
		if ( ImGui::MenuItem( "Save as..." ) ) {
			fe->openPopupRequest[ POPUP_SAVEAS ] = true;
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Exit editor" ) ) {
			RequestAction( ACTION_EXIT );
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "Edit" ) ) {
		if ( ImGui::MenuItem( va( "Undo %s", fe->doc.UndoName() ), "Ctrl+Z", false, fe->doc.CanUndo() ) ) {
			DoUndo( false );
		}
		if ( ImGui::MenuItem( va( "Redo %s", fe->doc.RedoName() ), "Ctrl+Y", false, fe->doc.CanRedo() ) ) {
			DoUndo( true );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Duplicate", "Ctrl+D", false, fe->selection.Num() > 0 ) ) {
			DuplicateSelection();
		}
		if ( ImGui::MenuItem( "Delete", "Del", false, fe->selection.Num() > 0 ) ) {
			DeleteSelection();
		}
		if ( ImGui::MenuItem( "Select all entities" ) ) {
			ClearSelection();
			for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
				if ( Selectable( fe->doc.entities[i] ) ) {
					SelectItem( fe->doc.entities[i]->data.uid, -1, true, false );
				}
			}
		}
		if ( ImGui::MenuItem( "Deselect", "Esc" ) ) {
			ClearSelection();
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "View" ) ) {
		ImGui::MenuItem( "Four views", NULL, &fe->fourViews );
		ImGui::MenuItem( "Lit", NULL, &fe->lit );
		ImGui::Separator();
		ImGui::MenuItem( "Outliner and layers", NULL, &fe->showOutliner );
		ImGui::MenuItem( "Inspector", NULL, &fe->showInspector );
		ImGui::MenuItem( "Create and messages", NULL, &fe->showBottom );
		ImGui::Separator();
		if ( ImGui::MenuItem( "Focus selection", "F", false, fe->selection.Num() > 0 ) ) {
			FocusSelection();
		}
		if ( ImGui::MenuItem( "Camera to player start" ) ) {
			ResetViewsToStart();
		}
		float fov = forge_fov.GetFloat();
		if ( ImGui::SliderFloat( "Field of view", &fov, 40.0f, 140.0f, "%.0f" ) ) {
			forge_fov.SetFloat( fov );
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "Create" ) ) {
		if ( ImGui::MenuItem( "Box brush" ) ) {
			CreateBoxBrush();
		}
		if ( ImGui::MenuItem( "Room (hollow box with a light)" ) ) {
			CreateRoom();
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Light" ) ) {
			PlaceEntity( "light" );
		}
		if ( ImGui::MenuItem( "Player start" ) ) {
			PlaceEntity( "info_player_start" );
		}
		if ( ImGui::MenuItem( "Static model (func_static)" ) ) {
			PlaceEntity( "func_static" );
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "Build" ) ) {
		if ( ImGui::MenuItem( "Play", "Ctrl+P" ) ) {
			StartPlaytest( false );
		}
		if ( ImGui::MenuItem( "Play from camera", "Ctrl+Shift+P" ) ) {
			StartPlaytest( true );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Compile only (dmap + AAS)", NULL, false, fe->doc.mapName.Length() > 0 ) ) {
			if ( SaveMap( fe->doc.mapName ) ) {
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "dmap \"maps/%s\"\n", fe->doc.mapName.c_str() ) );
			}
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "Help" ) ) {
		if ( ImGui::MenuItem( "Controls" ) ) {
			fe->openPopupRequest[ POPUP_HELP ] = true;
		}
		ImGui::EndMenu();
	}
	// current map and its state on the right
	const char *title = va( "%s%s", fe->doc.mapName.Length() ? fe->doc.mapName.c_str() : "(untitled)", fe->doc.modified ? " *" : "" );
	ImGui::SameLine( ImGui::GetWindowWidth() - ImGui::CalcTextSize( title ).x - 16.0f );
	ImGui::TextDisabled( "%s", title );
	ImGui::EndMainMenuBar();
}

static void DrawPopups( void ) {
	static const char *ids[] = { "Open map##forge", "Save map as##forge", "Unsaved changes##forge", "Forge controls##forge" };
	for ( int i = 0; i < 4; i++ ) {
		if ( fe->openPopupRequest[i] ) {
			fe->openPopupRequest[i] = false;
			if ( i == POPUP_OPEN ) {
				fe->mapList.Clear();
				idFileList *files = fileSystem->ListFilesTree( "maps", ".map", true );
				for ( int f = 0; f < files->GetNumFiles(); f++ ) {
					idStr name = files->GetFile( f );
					name.StripLeadingOnce( "maps/" );
					name.StripFileExtension();
					fe->mapList.Append( name );
				}
				fileSystem->FreeFileList( files );
			} else if ( i == POPUP_SAVEAS ) {
				idStr::Copynz( fe->saveAsName, fe->doc.mapName.Length() ? fe->doc.mapName.c_str() : "forge/mymap", sizeof( fe->saveAsName ) );
			}
			ImGui::OpenPopup( ids[i] );
		}
	}

	const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	ImGui::SetNextWindowSize( ImVec2( 520, 460 ), ImGuiCond_Appearing );
	if ( ImGui::BeginPopupModal( ids[ POPUP_OPEN ] ) ) {
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##of", "Filter", fe->openFilter, sizeof( fe->openFilter ) );
		ImGui::BeginChild( "##maps", ImVec2( 0, -ImGui::GetFrameHeightWithSpacing() ), ImGuiChildFlags_Borders );
		idStr chosen;
		for ( int i = 0; i < fe->mapList.Num(); i++ ) {
			if ( fe->openFilter[0] && idStr::FindText( fe->mapList[i], fe->openFilter, false ) < 0 ) {
				continue;
			}
			if ( ImGui::Selectable( fe->mapList[i], false, ImGuiSelectableFlags_AllowDoubleClick ) && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
				chosen = fe->mapList[i];
			}
		}
		if ( !fe->mapList.Num() ) {
			ImGui::TextDisabled( "No .map files found (the original games ship only compiled maps)." );
		}
		ImGui::EndChild();
		if ( ImGui::Button( "Cancel" ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		ImGui::TextDisabled( "Double-click a map to open it" );
		if ( chosen.Length() ) {
			LoadMap( chosen );
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	if ( ImGui::BeginPopupModal( ids[ POPUP_SAVEAS ], NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::TextUnformatted( "maps/" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 320 );
		bool enter = ImGui::InputText( ".map", fe->saveAsName, sizeof( fe->saveAsName ), ImGuiInputTextFlags_EnterReturnsTrue );
		if ( ( ImGui::Button( "Save" ) || enter ) && fe->saveAsName[0] ) {
			SaveMap( fe->saveAsName );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	if ( ImGui::BeginPopupModal( ids[ POPUP_DISCARD ], NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::TextUnformatted( "The map has unsaved changes." );
		int action = fe->pendingAction;
		bool go = false;
		if ( ImGui::Button( "Save" ) ) {
			go = fe->doc.mapName.Length() ? SaveMap( fe->doc.mapName ) : false;
			if ( !fe->doc.mapName.Length() ) {
				fe->openPopupRequest[ POPUP_SAVEAS ] = true;
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Discard changes" ) ) {
			fe->doc.modified = false;
			go = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) ) {
			fe->pendingAction = ACTION_NONE;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
		if ( go && action != ACTION_NONE ) {
			RequestAction( action, fe->pendingMap.Length() ? fe->pendingMap.c_str() : NULL );
		}
	}

	ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	if ( ImGui::BeginPopupModal( ids[ POPUP_HELP ], NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::TextUnformatted(
			"3D view\n"
			"  Right mouse + mouse     look around\n"
			"  Right mouse + WASD      fly (Q/E down/up, Shift faster, wheel = speed)\n"
			"  Mouse wheel             move forward/back\n"
			"  Middle mouse            pan\n"
			"  Alt + left mouse        orbit around the selection\n"
			"  Left click              select (Shift adds, Ctrl toggles)\n"
			"  Q / W / E / R           select / move / rotate / scale gizmo\n"
			"  F                       focus the selection\n"
			"\n"
			"Grid views\n"
			"  Left drag               move the selection on the grid\n"
			"  Right or middle drag    pan,  wheel zooms\n"
			"  [ / ]                   smaller / bigger grid\n"
			"\n"
			"Everywhere\n"
			"  Ctrl+Z / Ctrl+Y         undo / redo\n"
			"  Ctrl+D, Del             duplicate, delete\n"
			"  Ctrl+S                  save\n"
			"  Ctrl+P                  play (compiles first); F8 in the game returns here\n" );
		if ( ImGui::Button( "Close" ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

static void HandleShortcuts( void ) {
	ImGuiIO &io = ImGui::GetIO();
	if ( io.WantTextInput || fe->flying || console->Active() || ImGui::IsPopupOpen( "", ImGuiPopupFlags_AnyPopupId ) ) {
		return;
	}
	const bool ctrl = io.KeyCtrl;
	if ( ctrl ) {
		if ( ImGui::IsKeyPressed( ImGuiKey_Z, false ) ) {
			DoUndo( io.KeyShift );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_Y, false ) ) {
			DoUndo( true );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_S, false ) ) {
			if ( fe->doc.mapName.Length() ) {
				SaveMap( fe->doc.mapName );
			} else {
				fe->openPopupRequest[ POPUP_SAVEAS ] = true;
			}
		} else if ( ImGui::IsKeyPressed( ImGuiKey_D, false ) ) {
			DuplicateSelection();
		} else if ( ImGui::IsKeyPressed( ImGuiKey_O, false ) ) {
			RequestAction( ACTION_OPEN );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_N, false ) ) {
			RequestAction( ACTION_NEW );
		} else if ( ImGui::IsKeyPressed( ImGuiKey_P, false ) ) {
			StartPlaytest( io.KeyShift );
		}
		return;
	}
	if ( ImGui::IsKeyPressed( ImGuiKey_Delete, false ) || ImGui::IsKeyPressed( ImGuiKey_Backspace, false ) ) {
		DeleteSelection();
	} else if ( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) ) {
		EndDrag();
		ClearSelection();
	} else if ( ImGui::IsKeyPressed( ImGuiKey_F, false ) ) {
		FocusSelection();
	} else if ( ImGui::IsKeyPressed( ImGuiKey_Q, false ) ) {
		fe->tool = TOOL_SELECT;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_W, false ) ) {
		fe->tool = TOOL_MOVE;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_E, false ) ) {
		fe->tool = TOOL_ROTATE;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_R, false ) ) {
		fe->tool = TOOL_SCALE;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_LeftBracket, false ) ) {
		fe->gridPower = Max( 0, fe->gridPower - 1 );
	} else if ( ImGui::IsKeyPressed( ImGuiKey_RightBracket, false ) ) {
		fe->gridPower = Min( 8, fe->gridPower + 1 );
	}
}

/*
================
PushForgeStyle

Forge's own look: graphite panels with a forge-ember accent. Pushed around the editor's
windows only, so the rest of the engine's ImGui (settings menu) keeps the user's style.
================
*/
static const int FORGE_STYLE_COLORS = 19;
static const int FORGE_STYLE_VARS = 4;

static void PushForgeStyle( void ) {
	const ImVec4 bg( 0.105f, 0.110f, 0.122f, 1.0f );
	const ImVec4 panel( 0.135f, 0.140f, 0.155f, 1.0f );
	const ImVec4 frame( 0.190f, 0.198f, 0.215f, 1.0f );
	const ImVec4 accent( 0.95f, 0.50f, 0.16f, 1.0f );
	const ImVec4 accentDim( 0.62f, 0.33f, 0.12f, 1.0f );
	ImGui::PushStyleColor( ImGuiCol_WindowBg, panel );
	ImGui::PushStyleColor( ImGuiCol_ChildBg, ImVec4( 0, 0, 0, 0 ) );
	ImGui::PushStyleColor( ImGuiCol_PopupBg, bg );
	ImGui::PushStyleColor( ImGuiCol_MenuBarBg, bg );
	ImGui::PushStyleColor( ImGuiCol_Border, ImVec4( 0.24f, 0.25f, 0.28f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_FrameBg, frame );
	ImGui::PushStyleColor( ImGuiCol_FrameBgHovered, ImVec4( 0.25f, 0.26f, 0.29f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_FrameBgActive, ImVec4( 0.30f, 0.31f, 0.35f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_Button, frame );
	ImGui::PushStyleColor( ImGuiCol_ButtonHovered, accentDim );
	ImGui::PushStyleColor( ImGuiCol_ButtonActive, accent );
	ImGui::PushStyleColor( ImGuiCol_Header, accentDim );
	ImGui::PushStyleColor( ImGuiCol_HeaderHovered, ImVec4( 0.75f, 0.40f, 0.14f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_HeaderActive, accent );
	ImGui::PushStyleColor( ImGuiCol_Tab, bg );
	ImGui::PushStyleColor( ImGuiCol_TabHovered, accentDim );
	ImGui::PushStyleColor( ImGuiCol_TabSelected, ImVec4( 0.30f, 0.20f, 0.12f, 1.0f ) );
	ImGui::PushStyleColor( ImGuiCol_CheckMark, accent );
	ImGui::PushStyleColor( ImGuiCol_SliderGrab, accent );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 0.0f );
	ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 3.0f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 1.0f );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 6.0f, 6.0f ) );
}

static void PopForgeStyle( void ) {
	ImGui::PopStyleVar( FORGE_STYLE_VARS );
	ImGui::PopStyleColor( FORGE_STYLE_COLORS );
}

/*
===============================================================================

	Engine entry points

===============================================================================
*/

bool Forge_IsEditing( void ) {
	return fe && fe->state == FS_EDITING;
}

bool Forge_IsPlaytesting( void ) {
	return fe && fe->state == FS_PLAYTEST;
}

bool Forge_PlaytestKey( bool isF8 ) {
	if ( !Forge_IsPlaytesting() || !isF8 ) {
		return false;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "forge\n" );
	return true;
}

void Forge_DrawUI( void ) {
	if ( !Forge_IsEditing() ) {
		return;
	}
	PushForgeStyle();

	// bring the render world up to date first, so the overlays use fresh bounds
	fe->scene.Sync( fe->doc, fe->hiddenLayers );

	DrawMenuBar();
	HandleShortcuts();

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 work = vp->WorkPos;
	const ImVec2 workSize = vp->WorkSize;
	const float toolbarH = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 2.0f;
	DrawToolbar( work, ImVec2( workSize.x, toolbarH ) );

	const float top = work.y + toolbarH;
	const float bottom = work.y + workSize.y;
	fe->leftWidth = idMath::ClampFloat( 150.0f, workSize.x * 0.4f, fe->leftWidth );
	fe->rightWidth = idMath::ClampFloat( 200.0f, workSize.x * 0.45f, fe->rightWidth );
	fe->bottomHeight = idMath::ClampFloat( 80.0f, ( bottom - top ) * 0.6f, fe->bottomHeight );
	const float lw = fe->showOutliner ? fe->leftWidth : 0.0f;
	const float rw = fe->showInspector ? fe->rightWidth : 0.0f;
	const float bh = fe->showBottom ? fe->bottomHeight : 0.0f;
	const ImGuiWindowFlags panelFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

	if ( fe->showOutliner ) {
		ImGui::SetNextWindowPos( ImVec2( work.x, top ) );
		ImGui::SetNextWindowSize( ImVec2( lw, bottom - top ) );
		ImGui::Begin( "Scene##forgeleft", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar );
		if ( ImGui::BeginTabBar( "##lefttabs" ) ) {
			if ( ImGui::BeginTabItem( "Outliner" ) ) {
				DrawOutliner();
				ImGui::EndTabItem();
			}
			if ( ImGui::BeginTabItem( "Layers" ) ) {
				DrawLayers();
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::End();
	}
	if ( fe->showInspector ) {
		ImGui::SetNextWindowPos( ImVec2( work.x + workSize.x - rw, top ) );
		ImGui::SetNextWindowSize( ImVec2( rw, bottom - top ) );
		ImGui::Begin( "Inspector##forgeright", NULL, panelFlags );
		DrawInspector();
		ImGui::End();
	}
	const float centerX = work.x + lw;
	const float centerW = workSize.x - lw - rw;
	if ( fe->showBottom ) {
		ImGui::SetNextWindowPos( ImVec2( centerX, bottom - bh ) );
		ImGui::SetNextWindowSize( ImVec2( centerW, bh ) );
		ImGui::Begin( "##forgebottom", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar );
		if ( ImGui::BeginTabBar( "##bottomtabs" ) ) {
			if ( ImGui::BeginTabItem( "Create" ) ) {
				DrawPalette();
				ImGui::EndTabItem();
			}
			if ( ImGui::BeginTabItem( "Messages" ) ) {
				DrawMessages();
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::End();
	}

	// the viewports: a transparent window so the engine's 3D render shows through
	forgeRect_t area;
	area.min = ImVec2( centerX, top );
	area.max = ImVec2( centerX + centerW, bottom - bh );
	ImGui::SetNextWindowPos( area.min );
	ImGui::SetNextWindowSize( ImVec2( Max( area.Width(), 1.0f ), Max( area.Height(), 1.0f ) ) );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 0, 0 ) );
	ImGui::Begin( "##forgeviews", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
		| ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	ImGui::PopStyleVar();

	// splitters in a 4 pixel gutter on the inner edges, to resize the side and bottom panels
	const float gutter = 4.0f;
	forgeRect_t inner = area;
	if ( fe->showOutliner ) inner.min.x += gutter;
	if ( fe->showInspector ) inner.max.x -= gutter;
	if ( fe->showBottom ) inner.max.y -= gutter;
	{
		struct splitter_t { bool on; ImVec2 pos, size; float *value; float sign; bool vertical; };
		splitter_t splits[3] = {
			{ fe->showOutliner, ImVec2( area.min.x, area.min.y ), ImVec2( gutter, area.Height() ), &fe->leftWidth, 1.0f, false },
			{ fe->showInspector, ImVec2( area.max.x - gutter, area.min.y ), ImVec2( gutter, area.Height() ), &fe->rightWidth, -1.0f, false },
			{ fe->showBottom, ImVec2( area.min.x, area.max.y - gutter ), ImVec2( area.Width(), gutter ), &fe->bottomHeight, -1.0f, true },
		};
		for ( int i = 0; i < 3; i++ ) {
			if ( !splits[i].on || splits[i].size.x < 1.0f || splits[i].size.y < 1.0f ) {
				continue;
			}
			ImGui::SetCursorScreenPos( splits[i].pos );
			ImGui::InvisibleButton( va( "##split%d", i ), splits[i].size );
			if ( ImGui::IsItemHovered() || ImGui::IsItemActive() ) {
				ImGui::SetMouseCursor( splits[i].vertical ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW );
			}
			if ( ImGui::IsItemActive() ) {
				*splits[i].value += ( splits[i].vertical ? ImGui::GetIO().MouseDelta.y : ImGui::GetIO().MouseDelta.x ) * splits[i].sign;
			}
		}
	}

	// one child window per view: each gets its own draw list, which keeps every list below
	// the 64k vertex limit of ImGui's OpenGL 2 renderer even with many brush outlines
	forgeRect_t rects[4];
	int numViews = 1;
	if ( fe->fourViews ) {
		const ImVec2 mid = inner.Center();
		const float g = 2.0f;
		rects[0].min = inner.min;							rects[0].max = ImVec2( mid.x - g, mid.y - g );
		rects[1].min = ImVec2( mid.x + g, inner.min.y );	rects[1].max = ImVec2( inner.max.x, mid.y - g );
		rects[2].min = ImVec2( inner.min.x, mid.y + g );	rects[2].max = ImVec2( mid.x - g, inner.max.y );
		rects[3].min = ImVec2( mid.x + g, mid.y + g );		rects[3].max = inner.max;
		numViews = 4;
	} else {
		rects[0] = inner;
	}
	for ( int i = 0; i < numViews; i++ ) {
		forgeRect_t r = rects[i];
		if ( r.Width() < 8.0f || r.Height() < 8.0f ) {
			if ( i == 0 ) {
				fe->cam.rect.min = fe->cam.rect.max = ImVec2( 0, 0 );
			}
			continue;
		}
		ImGui::SetCursorScreenPos( r.min );
		ImGui::BeginChild( va( "##view%d", i ), ImVec2( r.Width(), r.Height() ), ImGuiChildFlags_None,
			ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
		if ( i == 0 ) {
			HandleView3D( r );
		} else {
			HandleOrthoView( i - 1, r );
		}
		ImGui::EndChild();
	}
	ImGui::End();

	DrawPopups();
	PopForgeStyle();
}

/*
================
Forge_DrawScene

Called by idSessionLocal::Draw() instead of the menu or game. Renders the editor's
render world into the 3D view's rectangle with the normal renderer; ImGui is drawn on top
at the end of the frame.
================
*/
void Forge_DrawScene( void ) {
	if ( !Forge_IsEditing() ) {
		return;
	}
	renderSystem->SetColor4( 0.07f, 0.075f, 0.085f, 1.0f );
	renderSystem->DrawStretchPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 1, 1, declManager->FindMaterial( "_white" ) );
	renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );

	const forgeRect_t &r = fe->cam.rect;
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	if ( !fe->scene.world || r.Width() < 8.0f || r.Height() < 8.0f || display.x < 1.0f || display.y < 1.0f ) {
		return;
	}

	// Unlit: one huge shadowless ambient light at the camera, so unlit maps are still readable
	if ( !fe->lit ) {
		renderLight_t light;
		memset( &light, 0, sizeof( light ) );
		light.origin = fe->cam.origin;
		light.axis.Identity();
		light.lightRadius.Set( 65536.0f, 65536.0f, 65536.0f );
		light.pointLight = true;
		light.noShadows = true;
		light.shader = declManager->FindMaterial( forge_unlitMaterial.GetString(), false );
		light.shaderParms[ SHADERPARM_RED ] = 1.0f;
		light.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
		light.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
		light.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
		if ( fe->unlitLight < 0 ) {
			fe->unlitLight = fe->scene.world->AddLightDef( &light );
		} else {
			fe->scene.world->UpdateLightDef( fe->unlitLight, &light );
		}
	} else if ( fe->unlitLight >= 0 ) {
		fe->scene.world->FreeLightDef( fe->unlitLight );
		fe->unlitLight = -1;
	}

	renderView_t rv;
	memset( &rv, 0, sizeof( rv ) );
	// renderView rectangles are in 640x480 virtual units
	rv.x = idMath::Ftoi( r.min.x * SCREEN_WIDTH / display.x );
	rv.y = idMath::Ftoi( r.min.y * SCREEN_HEIGHT / display.y );
	rv.width = idMath::Ftoi( r.Width() * SCREEN_WIDTH / display.x );
	rv.height = idMath::Ftoi( r.Height() * SCREEN_HEIGHT / display.y );
	rv.fov_x = fe->cam.fovX;
	rv.fov_y = fe->cam.fovY;
	rv.vieworg = fe->cam.origin;
	rv.viewaxis = fe->cam.axis;
	rv.time = com_frameTime;
	rv.viewID = 0;
	fe->scene.world->RenderScene( &rv );
}

void Forge_Shutdown( void ) {
	if ( !fe ) {
		return;
	}
	if ( fe->state == FS_EDITING ) {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Forge );
	}
	fe->state = FS_CLOSED;
	fe->scene.FreeAll( fe->doc );
	fe->scene.Shutdown();
	fe->doc.onEntityRemoved = NULL;
	delete fe;
	fe = NULL;
}

/*
===============================================================================

	Commands

===============================================================================
*/

static void Forge_f( const idCmdArgs &args ) {
	const char *map = args.Argc() > 1 ? args.Argv( 1 ) : NULL;
	if ( fe && fe->state == FS_EDITING ) {
		if ( map ) {
			RequestAction( ACTION_OPEN, map );
		}
		return;
	}
	EnterEditor( map );
}

static void ForgeExit_f( const idCmdArgs &args ) {
	if ( fe && fe->state == FS_EDITING ) {
		RequestAction( ACTION_EXIT );
	} else if ( fe && fe->state == FS_PLAYTEST ) {
		fe->state = FS_CLOSED;
	}
}

void Forge_RegisterCommands( void ) {
	cmdSystem->AddCommand( "forge", Forge_f, CMD_FL_TOOL, "opens the Forge level editor (optionally with a map: forge <name>), or returns to it from a play-test", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "forge_exit", ForgeExit_f, CMD_FL_TOOL, "leaves the Forge level editor" );
	cmdSystem->AddCommand( "forge_playBuilt", ForgePlayBuilt_f, CMD_FL_TOOL, "used by Forge's Play button after dmap: starts the compiled map" );
}

#endif // ImGui available

// End of Code Modification - Forge Editor
