/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
ProjectSplat is adapted from id Software's game/Game_local.cpp.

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

/*
===============================================================================

	Studio, the level editor in the engine: its state, tools, views and panels. The map itself, undo and .map files are
	in StudioDoc.cpp.

	Everything on screen:	Studio_DrawUI. The 3D view: Studio_DrawScene
	Mouse in a brush tool:	BrushToolUpdate, PaintToolUpdate, FxToolPress
	Moving and turning:		StartGizmoDrag, UpdateGizmoDrag, EndDrag
	Making things:			CreateEntityAt, CreateBoxBrush, InsertPrefab
	Playing the map:		StudioPlayBuilt_f, Studio_PlaytestKey

===============================================================================
*/

// Studio editor: editor mode state, ImGui panels, 3D and grid views, gizmos and play-testing.

#include "framework/studio/Studio.h"

#include "framework/Common.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"

#if defined( IMGUI_DISABLE ) || defined( ID_DEDICATED )

/*
===============================================================================

	Builds without Dear ImGui: Studio needs ImGui for all of its UI.

===============================================================================
*/

/*
====================
Studio_f
====================
*/
static void Studio_f( const idCmdArgs &args ) {
	common->Printf( "Studio needs a build with Dear ImGui (IMGUI=ON).\n" );
}

/*
====================
Studio_RegisterCommands
====================
*/
void Studio_RegisterCommands( void ) {
	cmdSystem->AddCommand( "studio", Studio_f, CMD_FL_TOOL, "opens the Studio level editor" );
}
void Studio_Shutdown( void ) {}
bool Studio_IsEditing( void ) { return false; }
bool Studio_IsPlaytesting( void ) { return false; }
void Studio_DrawUI( void ) {}
void Studio_DrawScene( void ) {}
bool Studio_PlaytestKey( bool isF8 ) { return false; }

#else // ImGui available

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/studio/StudioLocal.h"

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

static idCVar studio_fov( "studio_fov", "90", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT, "Studio editor: horizontal field of view of the 3D view", 40.0f, 140.0f );
static idCVar studio_cameraSpeed( "studio_cameraSpeed", "400", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT, "Studio editor: fly speed of the 3D camera in units per second", 10.0f, 10000.0f );
static idCVar studio_unlitMaterial( "studio_unlitMaterial", "lights/ambientLight", CVAR_SYSTEM | CVAR_ARCHIVE, "Studio editor: light material used to light the scene evenly in Unlit mode" );
// building a big map in one frame blocked the window for as long as
// its textures took to load (about a minute with the remaster's upscaled textures), so Windows showed it as not
// responding and nothing told the user what was happening. 0 = the original single-frame build.
static idCVar studio_loadFrameTime( "studio_loadFrameTime", "100", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"Studio editor: an opened map loads its textures as one batch, then builds its entities this many milliseconds "
	"per frame, with a progress window; 0 = the original build of the whole map in one frame", 0, 1000 );
// the editor's world has no portals, so without a limit every light
// of a level (hundreds) was drawn with its shadows every frame, which stalled the GPU for seconds per frame
static idCVar studio_lightRange( "studio_lightRange", "4096", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT,
	"Studio editor: lights whose volume is farther from the camera than this aren't drawn; 0 = no limit. "
	"Lights outside the view are never drawn (the editor's world has no portals to cull them)", 0.0f, 65536.0f );
static idCVar studio_maxLights( "studio_maxLights", "24", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"Studio editor: how many lights nearest the camera the 3D view draws; 0 = all of them (the original behavior)", 0, 4096 );
static idCVar studio_maxShadowLights( "studio_maxShadowLights", "8", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"Studio editor: how many of the drawn lights nearest the camera cast shadows; 0 = all of them (the original behavior)", 0, 4096 );
// the user wants Exit to close the program, not to fall back to the game's menu
static idCVar studio_exitQuits( "studio_exitQuits", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL,
	"Studio editor: Exit quits the program (1) or goes back to the game's main menu (0, the original behavior)" );
static idCVar studio_textureLock( "studio_textureLock", "1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_BOOL, "Studio editor: keep brush textures in place when brushes or brush entities move" );
static idCVar studio_maxGridLines( "studio_maxGridLines", "12000", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"Studio editor: most outline lines one grid view draws per frame (ImGui's OpenGL 2 backend needs each view below 64k vertices)", 1000, 15000 );

/*
===============================================================================

	Editor state

===============================================================================
*/

enum studioState_t {
	FS_CLOSED,
	FS_EDITING,
	FS_PLAYTEST
};

enum studioTool_t {
	TOOL_SELECT,
	TOOL_MOVE,
	TOOL_ROTATE,
	TOOL_SCALE,
	TOOL_DRAW,		// stage 2: drag out new brushes
	TOOL_CLIP,		// stage 2: cut brushes along a plane
	TOOL_PAINT,		// stage 4: paint blend material layers and wetness
	TOOL_FX,		// stage 4: preview blood splats and liquid splashes
	TOOL_COUNT
};

// what clicks and the move gizmo work on: whole objects, or parts of the selected brushes
enum studioEditMode_t {
	MODE_OBJECT,
	MODE_FACE,
	MODE_EDGE,
	MODE_VERTEX
};

enum studioViewType_t {
	VIEW_3D,
	VIEW_TOP,		// X right, Y up
	VIEW_FRONT,		// X right, Z up
	VIEW_SIDE		// Y right, Z up
};

enum studioHandle_t {
	HANDLE_NONE = -1,
	HANDLE_X, HANDLE_Y, HANDLE_Z,			// axis
	HANDLE_YZ, HANDLE_XZ, HANDLE_XY,		// plane (named by the plane, index = its normal axis + 3)
	HANDLE_SCREEN							// centre: screen plane move / uniform scale
};

struct studioSel_t {
	int					uid;
	int					brush;		// -1 = the whole entity, else a worldspawn brush index
};

// a brush face picked in face mode (brush indexes the owning entity's brushes, any entity)
struct studioFaceSel_t {
	int					uid;
	int					brush;
	int					side;
};

// a vertex (b == a) or an edge picked in vertex/edge mode, in the owning entity's space;
// patch >= 0 makes it control point cp of that patch (brush is then -1)
struct studioCompSel_t {
	int					uid;
	int					brush;
	idVec3				a, b;
	bool				edge;
	int					patch;
	int					cp;
};

// the points of one brush (or control points of one patch) that a face/edge/vertex drag moves, in entity space
struct studioCompMove_t {
	int					uid;
	int					brush;
	idList<idVec3>		points;
	int					patch;
	idList<int>			cps;
};

struct studioBrushRef_t {
	int					uid;
	int					brush;
};

// one side of a pending clip, for the preview
struct studioClipPreview_t {
	idStudioBrush		brush;
	idVec3				org;
	idMat3				axis;
	bool				kept;
};

struct studioRect_t {
	ImVec2				min, max;
	float				Width( void ) const { return max.x - min.x; }
	float				Height( void ) const { return max.y - min.y; }
	ImVec2				Center( void ) const { return ImVec2( ( min.x + max.x ) * 0.5f, ( min.y + max.y ) * 0.5f ); }
	bool				Contains( const ImVec2 &p ) const { return p.x >= min.x && p.y >= min.y && p.x < max.x && p.y < max.y; }
};

struct studioOrtho_t {
	studioViewType_t	type;
	idVec2				center;	// world units on the view's two axes
	float				zoom;	// pixels per unit
};

// camera of the 3D view, as of the last UI frame (the scene is rendered with exactly this)
struct studioCamera_t {
	idVec3				origin;
	float				yaw, pitch;
	idMat3				axis;
	float				fovX, fovY;
	studioRect_t		rect;
};

// state of a gizmo or grid-view drag, applied from the start state every frame so nothing accumulates
struct studioDrag_t {
	bool						active;
	studioHandle_t				handle;
	studioTool_t				tool;
	int							view;		// -1 = 3D view, else the grid view index
	idVec3						pivot;
	idVec3						axisDir;	// axis or plane normal of the handle
	idVec3						startHit;	// where the drag started on the axis/plane
	float						startParam;
	ImVec2						startMouse;
	idList<studioSel_t>			items;
	idList<studioEntityData_t>	startData;	// one per entity touched (see entityUids)
	idList<int>					entityUids;
	idMat3						gizmoAxis;
	// face/edge/vertex drags move brush points instead of objects
	bool						compMode;
	bool						compFailed;
	idList<studioCompMove_t>	compItems;
	idList<idVec3>				faceNormals;	// entity-space normal of each selected face at the start
	idVec3						lastDelta;
	idVec3						startSize;	// selection size along the gizmo axes, for grid-snapped scaling
};

struct studioMessage_t {
	idStr				text;
	bool				error;
};

/*
===============================================================================

	idStudioEditor

	The editor's window: panels, tools, selection and undo. Everything the menus and keys do
	starts here.

===============================================================================
*/

class idStudioEditor {
public:
	studioState_t		state;
	idStudioDoc			doc;
	idStudioScene		scene;
	idList<studioSel_t>	selection;

	studioCamera_t		cam;
	studioTool_t		tool;
	bool				localSpace;
	int					gridPower;		// grid size = 1 << gridPower
	bool				snap;
	float				rotateSnap;
	bool				lit;
	bool				fourViews;
	float				leftWidth, rightWidth, bottomHeight;
	bool				showOutliner, showInspector, showBottom;
	studioOrtho_t		ortho[3];
	bool				flying;
	bool				orbiting;
	bool				panning3D;
	studioDrag_t		drag;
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
	idList<studioMessage_t>	messages;
	int					pendingAction;	// what to do after "discard changes?" is answered
	idStr				pendingMap;
	bool				openPopupRequest[5];	// POPUP_COUNT
	bool				playFromCamera;
	int					playBuildTime;
	idStr				playMap;

	// brush modeling (stage 2)
	studioEditMode_t	editMode;
	idList<studioFaceSel_t>	faces;
	idList<studioCompSel_t>	comps;
	int					drawShape;		// studioShape_t
	int					drawSides;
	float				drawLo[3], drawHi[3];	// extent of the last drawn brush per axis: the depth of the next one
	bool				drawing;
	int					drawView;
	int					drawAxis;		// the axis the new brush stands along
	float				drawSign;
	ImVec2				drawPressMouse;
	idVec3				drawStart, drawEnd;
	idList<idVec3>		clipPoints;
	int					clipView;		// -1: points on surfaces in the 3D view, else the grid view they were placed in
	bool				clipFlip;
	int					clipDragPoint;
	int					clipPreviewFrame;
	idList<studioClipPreview_t>	clipPreview;
	char				materialFilter[128];
	bool				texturesOnly;
	float				thumbSize;
	idList<int>			materialList;	// decl indexes matching the filter
	idStr				materialListFilter;
	int					materialListCount;
	bool				materialListTexturesOnly;
	float				fitRepeat[2];

	// patches, groups, prefabs, assets (stage 3)
	int					patchSubdivisions;
	bool				pickGroups;
	bool				prefabAsGroup;
	char				prefabName[128];
	idStrList			prefabList;
	idStrList			assetModels;
	int					assetKind;
	char				assetFilter[128];
	idStr				assetSelected;
	idList<int>			assetList;
	int					assetListKind;
	int					assetListCount;
	idStr				assetListFilter;
	idRenderWorld *		previewWorld;
	qhandle_t			previewEntity;
	qhandle_t			previewLight;
	idStr				previewModel;
	renderEntity_t		previewRent;
	int					previewStart;
	float				previewYaw, previewPitch, previewZoom;
	bool				previewWanted;
	bool				previewReady;

	// painting and previews (stage 4)
	idStudioPaint		paint;
	int					paintChannel;	// studioPaintChannel_t
	float				paintRadius, paintStrength, paintHardness;
	bool				paintErase;
	bool				painting;
	bool				paintMissWarned;
	idVec3				paintLastDab;
	bool				paintHoverValid;
	idVec3				paintHover, paintHoverNormal;
	idStr				blendSlots[4];	// base, layer 1-3
	float				blendScales[4];
	float				blendContrast;
	char				blendName[128];
	int					fxMode;			// studioFxMode_t
	idStrList			goreMaterials;
	idStr				goreMaterial;
	float				goreSize;
	float				splashRadius, splashStrength;
	bool				liquidPreview;
	idRandom			fxRandom;

	// an opened map is built over several frames
	bool				loading;
	int					loadStartTime;
	idStrList			loadMaterials;	// the materials the map's brushes and patches use
	int					loadMaterialIndex;
	bool				loadImagesShown;
	int					loadEntitiesLeft;

						idStudioEditor( void );

	int					GridSize( void ) const { return 1 << gridPower; }
	void				Message( bool error, const char *fmt, ... ) id_attribute((format(printf,3,4)));
};

static idStudioEditor *fe = NULL;

// brush modeling (stage 2), defined after the views they hook into
static bool ComponentMode( void );
static bool ComponentPivot( idVec3 &pivot );
static int ComponentCount( void );
static void BeginComponentDrag( void );
static void ApplyComponentMove( const idVec3 &delta );
static void FinishComponentDrag( void );
static bool IsEditBrush( int uid, int brush );
static void ClearClip( void );
static void DrawBrushToolOverlay( int view, const studioRect_t &r, ImDrawList *dl );
// patches, groups, prefabs, assets (stage 3)
static void RegroupSelection( void );
static void SelectItemGrouped( int uid, int brush, bool add, bool toggle );
static void FreeAssetPreview( void );
// painting and previews (stage 4)
static void PushPaintAll( void );
static void DrawPaintOverlay( int view, ImDrawList *dl );
static void PaintUndo( bool redo );

enum {
	POPUP_OPEN,
	POPUP_SAVEAS,
	POPUP_DISCARD,
	POPUP_HELP,
	POPUP_PREFAB,
	POPUP_COUNT
};

enum {
	ACTION_NONE,
	ACTION_NEW,
	ACTION_OPEN,
	ACTION_EXIT
};

/*
====================
idStudioEditor::idStudioEditor
====================
*/
idStudioEditor::idStudioEditor( void ) {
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
	rotateSnap = 0.0f;	// 0 = the grid size in degrees
	loading = false;
	loadStartTime = 0;
	loadMaterialIndex = 0;
	loadImagesShown = false;
	loadEntitiesLeft = 0;
	lit = true;
	fourViews = false;
	leftWidth = 260.0f;
	rightWidth = 320.0f;
	bottomHeight = 190.0f;
	showOutliner = showInspector = showBottom = true;
	for ( int i = 0; i < 3; i++ ) {
		ortho[i].type = (studioViewType_t)( VIEW_TOP + i );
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
	editMode = MODE_OBJECT;
	drawShape = SHAPE_BOX;
	drawSides = 8;
	for ( int i = 0; i < 3; i++ ) {
		drawLo[i] = 0.0f;
		drawHi[i] = 128.0f;
	}
	drawing = false;
	drawView = -1;
	drawAxis = 2;
	drawSign = 1.0f;
	drawPressMouse = ImVec2( 0, 0 );
	drawStart.Zero();
	drawEnd.Zero();
	clipView = -1;
	clipFlip = false;
	clipDragPoint = -1;
	clipPreviewFrame = -1;
	materialFilter[0] = '\0';
	texturesOnly = true;
	thumbSize = 96.0f;
	materialListCount = -1;
	materialListTexturesOnly = false;
	fitRepeat[0] = fitRepeat[1] = 1.0f;
	drag.compMode = drag.compFailed = false;
	patchSubdivisions = 4;
	pickGroups = true;
	prefabAsGroup = true;
	idStr::Copynz( prefabName, "myprefab", sizeof( prefabName ) );
	assetKind = 0;
	assetFilter[0] = '\0';
	assetListKind = -1;
	assetListCount = -1;
	previewWorld = NULL;
	previewEntity = previewLight = -1;
	memset( &previewRent, 0, sizeof( previewRent ) );
	previewStart = 0;
	previewYaw = 45.0f;
	previewPitch = 20.0f;
	previewZoom = 1.0f;
	previewWanted = previewReady = false;
	paintChannel = PAINT_LAYER1;
	paintRadius = 48.0f;
	paintStrength = 0.35f;
	paintHardness = 0.3f;
	paintErase = painting = paintMissWarned = paintHoverValid = false;
	paintLastDab.Zero();
	paintHover.Zero();
	paintHoverNormal.Set( 0.0f, 0.0f, 1.0f );
	for ( int i = 0; i < 4; i++ ) {
		blendScales[i] = 1.0f;
	}
	blendContrast = 2.0f;
	idStr::Copynz( blendName, "myblend", sizeof( blendName ) );
	fxMode = 0;
	goreSize = 48.0f;
	splashRadius = 24.0f;
	splashStrength = 60.0f;
	liquidPreview = false;
	fxRandom.SetSeed( 1234 );
}

/*
====================
idStudioEditor::Message
====================
*/
void idStudioEditor::Message( bool error, const char *fmt, ... ) {
	va_list argptr;
	char text[1024];
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	studioMessage_t &m = messages.Alloc();
	m.text = text;
	m.error = error;
	if ( messages.Num() > 200 ) {
		messages.RemoveIndex( 0 );
	}
	if ( error ) {
		common->Warning( "Studio: %s", text );
	} else {
		common->Printf( "Studio: %s\n", text );
	}
}

// what the editors use from the main editor
static void ApplyMaterial( const char *material );
static void PlaceAsset( int kind, const char *name );

/*
====================
Studio_Message
====================
*/
void Studio_Message( bool error, const char *fmt, ... ) {
	va_list argptr;
	char text[1024];
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	if ( fe ) {
		fe->Message( error, "%s", text );
	} else {
		common->Printf( "Studio: %s\n", text );
	}
}

/*
===============================================================================

	Small helpers

===============================================================================
*/

/*
====================
SnapValue
====================
*/
static float SnapValue( float v, float grid ) {
	return idMath::Floor( v / grid + 0.5f ) * grid;
}

/*
====================
SnapVec
====================
*/
static idVec3 SnapVec( const idVec3 &v, float grid ) {
	return idVec3( SnapValue( v.x, grid ), SnapValue( v.y, grid ), SnapValue( v.z, grid ) );
}

/*
====================
ColorU32
====================
*/
static ImU32 ColorU32( const idVec4 &c ) {
	return ImGui::ColorConvertFloat4ToU32( ImVec4( c.x, c.y, c.z, c.w ) );
}

static const ImU32 COLOR_SELECTED	= IM_COL32( 255, 150, 40, 255 );
static const ImU32 COLOR_HOVER		= IM_COL32( 255, 230, 60, 255 );
static const ImU32 COLOR_BRUSH		= IM_COL32( 170, 178, 190, 255 );
static const ImU32 COLOR_BRUSH_ENT	= IM_COL32( 90, 170, 255, 255 );
static const ImU32 COLOR_AXIS[3]	= { IM_COL32( 235, 70, 70, 255 ), IM_COL32( 90, 210, 90, 255 ), IM_COL32( 80, 140, 255, 255 ) };

/*
====================
IsLayerHidden
====================
*/
static bool IsLayerHidden( const char *layer ) {
	return fe->hiddenLayers.FindIndex( layer ) >= 0;
}

/*
====================
IsLayerLocked
====================
*/
static bool IsLayerLocked( const char *layer ) {
	return fe->lockedLayers.FindIndex( layer ) >= 0;
}

/*
====================
Selectable
====================
*/
static bool Selectable( const idStudioEntity *ent ) {
	return ent->shown && !IsLayerLocked( ent->Layer() );
}

/*
====================
IsSelected
====================
*/
static bool IsSelected( int uid, int brush ) {
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].uid == uid && fe->selection[i].brush == brush ) {
			return true;
		}
	}
	return false;
}

/*
====================
IsEntitySelected
====================
*/
static bool IsEntitySelected( int uid ) {
	return IsSelected( uid, -1 );
}

/*
====================
ClearSelection
====================
*/
static void ClearSelection( void ) {
	fe->selection.Clear();
}

/*
====================
SelectItem
====================
*/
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
	studioSel_t s;
	s.uid = uid;
	s.brush = brush;
	fe->selection.Append( s );
}

/*
====================
ValidateSelection

	Drops selection entries whose entity or brush no longer exists (after undo, delete, load)
====================
*/
static void ValidateSelection( void ) {
	for ( int i = fe->selection.Num() - 1; i >= 0; i-- ) {
		const studioSel_t &s = fe->selection[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent || ( s.brush >= 0 && s.brush >= ent->data.brushes.Num() ) || ( s.brush < 0 && ent->IsWorld() ) ) {
			fe->selection.RemoveIndex( i );
		}
	}
	// faces live on any brush; edge/vertex picks only on brushes still being edited
	for ( int i = fe->faces.Num() - 1; i >= 0; i-- ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->faces[i].uid );
		if ( !ent || fe->faces[i].brush >= ent->data.brushes.Num() || fe->faces[i].side >= ent->data.brushes[ fe->faces[i].brush ].sides.Num() ) {
			fe->faces.RemoveIndex( i );
		}
	}
	for ( int i = fe->comps.Num() - 1; i >= 0; i-- ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->comps[i].uid );
		if ( !ent || fe->comps[i].brush >= ent->data.brushes.Num() || fe->comps[i].patch >= ent->data.patches.Num() || !IsEditBrush( fe->comps[i].uid, fe->comps[i].brush ) ) {
			fe->comps.RemoveIndex( i );
		}
	}
}

/*
====================
SingleSelectedEntity
====================
*/
static idStudioEntity *SingleSelectedEntity( void ) {
	if ( fe->selection.Num() != 1 || fe->selection[0].brush >= 0 ) {
		return NULL;
	}
	return fe->doc.FindByUid( fe->selection[0].uid );
}

/*
====================
ItemBounds

	world-space bounds of one selection item
====================
*/
static idBounds ItemBounds( const studioSel_t &s ) {
	idStudioEntity *ent = fe->doc.FindByUid( s.uid );
	idBounds b;
	b.Clear();
	if ( !ent ) {
		return b;
	}
	if ( s.brush >= 0 ) {
		const idStudioBrush &brush = ent->data.brushes[ s.brush ];
		if ( brush.IsValid() ) {
			b = brush.bounds;	// worldspawn brushes are in world space
		}
		return b;
	}
	return ent->WorldBounds();
}

/*
====================
SelectionBounds
====================
*/
static idBounds SelectionBounds( void ) {
	idBounds b;
	b.Clear();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const idBounds ib = ItemBounds( fe->selection[i] );
		if ( !ib.IsCleared() ) {
			b.AddBounds( ib );
		}
	}
	return b;
}

/*
====================
SelectionPivot

	Gizmo pivot: entity origin for a single entity, else the centre of the selection bounds
====================
*/
static idVec3 SelectionPivot( void ) {
	idVec3 compPivot;
	if ( ComponentMode() && ComponentPivot( compPivot ) ) {
		return compPivot;
	}
	idStudioEntity *single = SingleSelectedEntity();
	if ( single ) {
		return single->Origin();
	}
	const idBounds b = SelectionBounds();
	return b.IsCleared() ? vec3_origin : b.GetCenter();
}

/*
====================
MarkEntityChanged
====================
*/
static void MarkEntityChanged( idStudioEntity *ent, bool geometry ) {
	ent->MarkDirty( geometry );
	fe->doc.modified = true;
}

/*
===============================================================================

	Transforms of the selection

===============================================================================
*/

enum studioXformType_t {
	XFORM_TRANSLATE,
	XFORM_ROTATE,
	XFORM_SCALE
};

struct studioXform_t {
	studioXformType_t	type;
	idVec3				delta;		// translate
	idVec3				pivot;		// rotate / scale
	idMat3				rotation;	// rotate: p' = pivot + ( p - pivot ) * rotation
	idVec3				scale;		// scale along the world axes (or the gizmo axes for a single entity)
	idMat3				scaleAxis;
};

/*
====================
TransformEntity
====================
*/
static void TransformEntity( idStudioEntity *ent, const studioXform_t &x ) {
	const bool texLock = studio_textureLock.GetBool();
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
			} else if ( ent->data.brushes.Num() || ent->data.patches.Num() ) {
				// scale the brushes (and patch control points) around the pivot expressed in entity space
				const idMat3 axis = ent->Axis();
				const idVec3 localPivot = ( x.pivot - ent->Origin() ) * axis.Transpose();
				const idMat3 s( x.scale.x, 0, 0, 0, x.scale.y, 0, 0, 0, x.scale.z );
				const idMat3 linear = axis * x.scaleAxis.Transpose() * s * x.scaleAxis * axis.Transpose();
				for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
					ent->data.brushes[i].Transform( localPivot, linear );
				}
				for ( int i = 0; i < ent->data.patches.Num(); i++ ) {
					for ( int k = 0; k < ent->data.patches[i].verts.Num(); k++ ) {
						idVec3 &xyz = ent->data.patches[i].verts[k].xyz;
						xyz = localPivot + linear * ( xyz - localPivot );
					}
				}
				MarkEntityChanged( ent, true );
			}
			break;
		}
	}
}

/*
====================
TransformWorldBrush
====================
*/
static void TransformWorldBrush( idStudioEntity *world, int b, const studioXform_t &x ) {
	idStudioBrush &brush = world->data.brushes[b];
	switch ( x.type ) {
		case XFORM_TRANSLATE:
			brush.Translate( x.delta, true, studio_textureLock.GetBool() );
			break;
		case XFORM_ROTATE:
			brush.Transform( x.pivot, x.rotation );
			break;
		case XFORM_SCALE: {
			const idMat3 s( x.scale.x, 0, 0, 0, x.scale.y, 0, 0, 0, x.scale.z );
			brush.Transform( x.pivot, x.scaleAxis.Transpose() * s * x.scaleAxis );
			break;
		}
	}
	MarkEntityChanged( world, true );
}

/*
====================
ApplyDragTransform

	Restores the drag's start state, then applies the whole transform once
====================
*/
static void ApplyDragTransform( const studioXform_t &x ) {
	for ( int i = 0; i < fe->drag.entityUids.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->drag.entityUids[i] );
		if ( ent ) {
			ent->data = fe->drag.startData[i];
		}
	}
	if ( fe->drag.compMode ) {
		// faces, edges and vertices only move (the gizmo offers nothing else in those modes)
		if ( x.type == XFORM_TRANSLATE ) {
			ApplyComponentMove( x.delta );
		}
		return;
	}
	for ( int i = 0; i < fe->drag.items.Num(); i++ ) {
		const studioSel_t &s = fe->drag.items[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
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

/*
====================
BeginDrag
====================
*/
static void BeginDrag( studioHandle_t handle, int view, const char *undoName ) {
	studioDrag_t &d = fe->drag;
	d.active = true;
	d.handle = handle;
	d.tool = fe->tool;
	d.view = view;
	d.items = fe->selection;
	d.compMode = ComponentMode() && ComponentCount() > 0;
	if ( d.compMode ) {
		BeginComponentDrag();
	}
	d.entityUids.Clear();
	d.startData.Clear();
	fe->doc.BeginChange( undoName );
	for ( int i = 0; i < d.items.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( d.items[i].uid );
		if ( !ent || d.entityUids.FindIndex( ent->data.uid ) >= 0 ) {
			continue;
		}
		fe->doc.Touch( ent );
		d.entityUids.Append( ent->data.uid );
		d.startData.Append( ent->data );
	}
}

/*
====================
EndDrag
====================
*/
static void EndDrag( void ) {
	if ( !fe->drag.active ) {
		return;
	}
	fe->drag.active = false;
	fe->doc.EndChange();
	if ( fe->drag.compMode ) {
		FinishComponentDrag();
	}
}

/*
===============================================================================

	Document operations (all undoable)

===============================================================================
*/

/*
====================
DeleteSelection
====================
*/
static void DeleteSelection( void ) {
	if ( !fe->selection.Num() ) {
		return;
	}
	// brush indexes shift: face and vertex picks would point at the wrong brushes
	fe->faces.Clear();
	fe->comps.Clear();
	fe->doc.BeginChange( "Delete" );
	// world brushes: remove highest index first so the others stay valid
	idStudioEntity *world = fe->doc.World();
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
			idStudioEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
			if ( ent && !ent->IsWorld() ) {
				fe->doc.Touch( ent );
				fe->doc.DeleteEntity( ent->data.uid );
			}
		}
	}
	fe->doc.EndChange();
	ClearSelection();
}

/*
====================
DuplicateSelection
====================
*/
static void DuplicateSelection( void ) {
	if ( !fe->selection.Num() ) {
		return;
	}
	const idVec3 offset( (float)fe->GridSize(), (float)fe->GridSize(), 0.0f );
	idList<studioSel_t> newSel;
	fe->doc.BeginChange( "Duplicate" );
	idStudioEntity *world = fe->doc.World();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		if ( s.brush >= 0 ) {
			fe->doc.Touch( world );
			idStudioBrush copy = world->data.brushes[ s.brush ];
			copy.Translate( offset, true, studio_textureLock.GetBool() );
			studioSel_t ns;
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
			idStudioEntity *copy = fe->doc.CreateEntity( args );
			copy->data.brushes = ent->data.brushes;
			copy->data.patches = ent->data.patches;
			studioXform_t x;
			x.type = XFORM_TRANSLATE;
			x.delta = offset;
			TransformEntity( copy, x );
			fe->doc.NoteCreated( copy );
			studioSel_t ns;
			ns.uid = copy->data.uid;
			ns.brush = -1;
			newSel.Append( ns );
		}
	}
	fe->selection = newSel;
	RegroupSelection();	// the copies form groups of their own
	fe->doc.EndChange();
	fe->Message( false, "duplicated %d item(s)", newSel.Num() );
}

/*
====================
BrushesToEntity

	Turns the selected world brushes into a new func_static with its origin at their centre
====================
*/
static void BrushesToEntity( const char *classname ) {
	idStudioEntity *world = fe->doc.World();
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
	idStudioEntity *ent = fe->doc.CreateEntity( args );
	for ( int i = 0; i < brushes.Num(); i++ ) {
		idStudioBrush copy = world->data.brushes[ brushes[i] ];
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

/*
====================
EntityToWorld

	Moves the brushes of the selected brush entities back into worldspawn and removes the entities
====================
*/
static void EntityToWorld( idStudioEntity *ent ) {
	idStudioEntity *world = fe->doc.World();
	if ( !ent || ent->IsWorld() || !ent->data.brushes.Num() ) {
		return;
	}
	fe->doc.BeginChange( "Move to world" );
	fe->doc.Touch( world );
	fe->doc.Touch( ent );
	const idVec3 origin = ent->Origin();
	const idMat3 axis = ent->Axis();
	for ( int i = 0; i < ent->data.brushes.Num(); i++ ) {
		idStudioBrush copy = ent->data.brushes[i];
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

/*
====================
SetSelectionLayer
====================
*/
static void SetSelectionLayer( const char *layer ) {
	fe->doc.BeginChange( "Move to layer" );
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].brush >= 0 ) {
			continue;	// world brushes live in worldspawn's layer
		}
		idStudioEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
		if ( ent && !ent->IsWorld() ) {
			fe->doc.Touch( ent );
			if ( !idStr::Icmp( layer, "Default" ) ) {
				ent->data.args.Delete( "studio_layer" );
			} else {
				ent->data.args.Set( "studio_layer", layer );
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

/*
====================
UpdateCameraAxis
====================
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

/*
====================
UpdateCameraFov
====================
*/
static void UpdateCameraFov( void ) {
	const studioRect_t &r = fe->cam.rect;
	fe->cam.fovX = studio_fov.GetFloat();
	if ( r.Width() > 1.0f && r.Height() > 1.0f ) {
		const float x = r.Width() / idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) );
		fe->cam.fovY = RAD2DEG( idMath::ATan( r.Height(), x ) ) * 2.0f;
	} else {
		fe->cam.fovY = fe->cam.fovX;
	}
}

/*
====================
Project

	World point -> screen pixel of the 3D view; false if behind the camera
====================
*/
static bool Project( const idVec3 &p, ImVec2 &out ) {
	const idVec3 d = p - fe->cam.origin;
	const float x = d * fe->cam.axis[0];
	if ( x < 1.0f ) {
		return false;
	}
	const studioRect_t &r = fe->cam.rect;
	const ImVec2 c = r.Center();
	const float sx = ( r.Width() * 0.5f ) / idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) );
	const float sy = ( r.Height() * 0.5f ) / idMath::Tan( DEG2RAD( fe->cam.fovY * 0.5f ) );
	out.x = c.x - ( d * fe->cam.axis[1] ) / x * sx;
	out.y = c.y - ( d * fe->cam.axis[2] ) / x * sy;
	return true;
}

/*
====================
ProjectSegment

	Segment clipped against the near plane, then projected
====================
*/
static bool ProjectSegment( idVec3 a, idVec3 b, ImVec2 &sa, ImVec2 &sb ) {
	const float nearDist = 1.5f;
	const float da = ( a - fe->cam.origin ) * fe->cam.axis[0] - nearDist;
	const float db = ( b - fe->cam.origin ) * fe->cam.axis[0] - nearDist;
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

/*
====================
MouseRay
====================
*/
static void MouseRay( const ImVec2 &mouse, idVec3 &start, idVec3 &dir ) {
	const studioRect_t &r = fe->cam.rect;
	const ImVec2 c = r.Center();
	const float nx = ( mouse.x - c.x ) / ( r.Width() * 0.5f );
	const float ny = ( mouse.y - c.y ) / ( r.Height() * 0.5f );
	start = fe->cam.origin;
	dir = fe->cam.axis[0]
		- fe->cam.axis[1] * ( nx * idMath::Tan( DEG2RAD( fe->cam.fovX * 0.5f ) ) )
		- fe->cam.axis[2] * ( ny * idMath::Tan( DEG2RAD( fe->cam.fovY * 0.5f ) ) );
	dir.Normalize();
}

/*
====================
DistToSegment2D
====================
*/
static float DistToSegment2D( const ImVec2 &p, const ImVec2 &a, const ImVec2 &b ) {
	const ImVec2 ab = b - a;
	const float len2 = ab.x * ab.x + ab.y * ab.y;
	float t = len2 > 0.0f ? ( ( p.x - a.x ) * ab.x + ( p.y - a.y ) * ab.y ) / len2 : 0.0f;
	t = idMath::ClampFloat( 0.0f, 1.0f, t );
	const ImVec2 q = a + ab * t;
	return idMath::Sqrt( ( p.x - q.x ) * ( p.x - q.x ) + ( p.y - q.y ) * ( p.y - q.y ) );
}

/*
====================
PickRay

	Nearest selectable thing along a world ray: brushes exactly (convex test in entity space),
	models through the render world's precise trace, point entities and lights by their box.
====================
*/
static bool PickRay( const idVec3 &start, const idVec3 &dir, studioSel_t &hit, float &hitDist ) {
	hitDist = idMath::INFINITY;
	bool found = false;

	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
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
	idStudioEntity *m = fe->scene.TraceModels( fe->doc, start, start + dir * maxDist, fraction );
	if ( m && !m->IsWorld() && !m->data.brushes.Num() && Selectable( m ) && fraction * maxDist < hitDist ) {
		hitDist = fraction * maxDist;
		hit.uid = m->data.uid;
		hit.brush = -1;
		found = true;
	}
	return found;
}

/*
====================
PlacementPoint

	Where a newly placed entity goes: what the view centre looks at, else in front of the camera
====================
*/
static idVec3 PlacementPoint( void ) {
	const idVec3 start = fe->cam.origin;
	const idVec3 dir = fe->cam.axis[0];
	studioSel_t hit;
	float dist;
	idVec3 p;
	if ( PickRay( start, dir, hit, dist ) && dist < 4096.0f ) {
		p = start + dir * ( dist - 16.0f );
	} else {
		p = start + dir * 256.0f;
	}
	return fe->snap ? SnapVec( p, (float)fe->GridSize() ) : p;
}

/*
====================
FocusSelection
====================
*/
static void FocusSelection( void ) {
	const idBounds b = SelectionBounds();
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

/*
====================
Line3D
====================
*/
static void Line3D( ImDrawList *dl, const idVec3 &a, const idVec3 &b, ImU32 color, float thickness = 1.0f ) {
	ImVec2 sa, sb;
	if ( ProjectSegment( a, b, sa, sb ) ) {
		dl->AddLine( sa, sb, color, thickness );
	}
}

/*
====================
Box3D
====================
*/
static void Box3D( ImDrawList *dl, const idBounds &b, const idVec3 &org, const idMat3 &axis, ImU32 color, float thickness = 1.0f ) {
	idVec3 p[8];
	for ( int i = 0; i < 8; i++ ) {
		const idVec3 local( b[ ( i ^ ( i >> 1 ) ) & 1 ].x, b[ ( i >> 1 ) & 1 ].y, b[ ( i >> 2 ) & 1 ].z );
		p[i] = org + local * axis;
	}
	for ( int i = 0; i < 4; i++ ) {
		Line3D( dl, p[i], p[ ( i + 1 ) & 3 ], color, thickness );
		Line3D( dl, p[4 + i], p[4 + ( ( i + 1 ) & 3 )], color, thickness );
		Line3D( dl, p[i], p[4 + i], color, thickness );
	}
}

/*
====================
BrushOutline3D
====================
*/
static void BrushOutline3D( ImDrawList *dl, const idStudioBrush &brush, const idVec3 &org, const idMat3 &axis, ImU32 color ) {
	for ( int s = 0; s < brush.windings.Num(); s++ ) {
		const idWinding &w = brush.windings[s];
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const idVec3 a = org + w[k].ToVec3() * axis;
			const idVec3 b = org + w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3() * axis;
			Line3D( dl, a, b, color, 2.0f );
		}
	}
}

/*
====================
DrawSceneOverlay
====================
*/
static void DrawSceneOverlay( ImDrawList *dl ) {
	for ( int i = 1; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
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
	idStudioEntity *world = fe->doc.World();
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

/*
====================
GizmoAxis
====================
*/
static idMat3 GizmoAxis( void ) {
	idStudioEntity *single = SingleSelectedEntity();
	if ( fe->localSpace && single && !ComponentMode() ) {
		return single->Axis();
	}
	return mat3_identity;
}

/*
====================
GizmoLength
====================
*/
static float GizmoLength( const idVec3 &pivot ) {
	// constant size on screen: proportional to the distance from the camera
	const float d = ( pivot - fe->cam.origin ) * fe->cam.axis[0];
	return Max( d, 8.0f ) * 0.18f;
}

/*
====================
CirclePoints
====================
*/
static void CirclePoints( const idVec3 &pivot, const idVec3 &axis, float radius, idVec3 *pts, int num ) {
	idVec3 u, v;
	axis.NormalVectors( u, v );
	for ( int i = 0; i < num; i++ ) {
		const float a = idMath::TWO_PI * i / num;
		pts[i] = pivot + ( u * idMath::Cos( a ) + v * idMath::Sin( a ) ) * radius;
	}
}

/*
====================
GizmoVisible

	Returns the handle under the mouse (screen-space distance tests)
	whether the gizmo shows: transform tools only; faces/edges/vertices only move
====================
*/
static bool GizmoVisible( void ) {
	if ( fe->tool != TOOL_MOVE && fe->tool != TOOL_ROTATE && fe->tool != TOOL_SCALE ) {
		return false;
	}
	if ( ComponentMode() ) {
		return fe->tool == TOOL_MOVE && ComponentCount() > 0;
	}
	return fe->selection.Num() > 0;
}

/*
====================
GizmoHitTest
====================
*/
static studioHandle_t GizmoHitTest( const ImVec2 &mouse ) {
	if ( !GizmoVisible() ) {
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
	studioHandle_t best = HANDLE_NONE;
	float bestDist = tolerance;

	if ( fe->tool == TOOL_ROTATE ) {
		const int num = 48;
		idVec3 pts[num];
		for ( int a = 0; a < 3; a++ ) {
			CirclePoints( pivot, axis[a], len, pts, num );
			for ( int i = 0; i < num; i++ ) {
				ImVec2 s0, s1;
				if ( ProjectSegment( pts[i], pts[ ( i + 1 ) % num ], s0, s1 ) ) {
					const float d = DistToSegment2D( mouse, s0, s1 );
					if ( d < bestDist ) {
						bestDist = d;
						best = (studioHandle_t)( HANDLE_X + a );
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
					return (studioHandle_t)( HANDLE_YZ + n );
				}
			}
		}
	}
	for ( int a = 0; a < 3; a++ ) {
		ImVec2 s0, s1;
		if ( ProjectSegment( pivot, pivot + axis[a] * len, s0, s1 ) ) {
			const float d = DistToSegment2D( mouse, s0, s1 );
			if ( d < bestDist ) {
				bestDist = d;
				best = (studioHandle_t)( HANDLE_X + a );
			}
		}
	}
	return best;
}

/*
====================
DrawGizmo
====================
*/
static void DrawGizmo( ImDrawList *dl, studioHandle_t hover ) {
	if ( !GizmoVisible() && !fe->drag.active ) {
		return;
	}
	const idVec3 pivot = fe->drag.active ? fe->drag.pivot : SelectionPivot();
	const idMat3 axis = fe->drag.active ? fe->drag.gizmoAxis : GizmoAxis();
	const float len = GizmoLength( pivot );
	const studioHandle_t active = fe->drag.active ? fe->drag.handle : hover;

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

/*
====================
AxisParam

	Closest point parameter along the line pivot + t * axis to the mouse ray
====================
*/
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

/*
====================
RayPlane
====================
*/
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

/*
====================
StartGizmoDrag
====================
*/
static void StartGizmoDrag( studioHandle_t handle, const ImVec2 &mouse ) {
	static const char *names[] = { "Select", "Move", "Rotate", "Scale", "Draw", "Clip" };
	idVec3 rs, rd;
	MouseRay( mouse, rs, rd );
	const idVec3 pivot = SelectionPivot();
	const idMat3 axis = GizmoAxis();
	BeginDrag( handle, -1, names[ fe->tool ] );
	studioDrag_t &d = fe->drag;
	d.pivot = pivot;
	d.gizmoAxis = axis;
	d.startMouse = mouse;
	// the selection's size along each gizmo axis (its world box
	// measured along the axis), so scaling can snap the new size to whole grid steps
	{
		const idBounds sb = SelectionBounds();
		d.startSize.Zero();
		if ( !sb.IsCleared() ) {
			const idVec3 size = sb[1] - sb[0];
			for ( int i = 0; i < 3; i++ ) {
				d.startSize[i] = idMath::Fabs( axis[i].x ) * size.x + idMath::Fabs( axis[i].y ) * size.y + idMath::Fabs( axis[i].z ) * size.z;
			}
		}
	}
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

/*
====================
UpdateGizmoDrag
====================
*/
static void UpdateGizmoDrag( const ImVec2 &mouse ) {
	studioDrag_t &d = fe->drag;
	idVec3 rs, rd;
	MouseRay( mouse, rs, rd );
	const float grid = (float)fe->GridSize();
	studioXform_t x;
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
				const idVec3 local = d.gizmoAxis * x.delta;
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
		// rotateSnap 0 = snap to the grid size in degrees, like moves
		if ( fe->snap ) {
			const float step = ( fe->rotateSnap > 0.0f ) ? fe->rotateSnap : grid;
			angle = SnapValue( angle, step );
		}
		x.rotation = idRotation( vec3_origin, d.axisDir, angle ).ToMat3();
	} else if ( d.tool == TOOL_SCALE ) {
		x.type = XFORM_SCALE;
		if ( d.handle >= HANDLE_X && d.handle <= HANDLE_Z ) {
			const float len = GizmoLength( d.pivot );
			const float t = AxisParam( d.pivot, d.axisDir, rs, rd );
			float factor = ( len + ( t - d.startParam ) ) / len;
			if ( factor < 0.01f ) {
				factor = 0.01f;
			}
			// with snap on, the size along the axis changes in
			// whole grid steps (never below one step)
			const float size = d.startSize[ d.handle - HANDLE_X ];
			if ( fe->snap && size > 0.5f ) {
				factor = Max( SnapValue( size * factor, grid ), grid ) / size;
			}
			x.scale[ d.handle - HANDLE_X ] = factor;
		} else {
			float factor = 1.0f + ( d.startMouse.y - mouse.y ) * 0.01f;
			if ( factor < 0.01f ) {
				factor = 0.01f;
			}
			// uniform scaling snaps the largest side to grid steps
			const float size = Max( d.startSize.x, Max( d.startSize.y, d.startSize.z ) );
			if ( fe->snap && size > 0.5f ) {
				factor = Max( SnapValue( size * factor, grid ), grid ) / size;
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

/*
====================
OrthoAxes
====================
*/
static void OrthoAxes( studioViewType_t type, int &ax, int &ay, int &depth ) {
	switch ( type ) {
		case VIEW_TOP:		ax = 0; ay = 1; depth = 2; break;
		case VIEW_FRONT:	ax = 0; ay = 2; depth = 1; break;
		default:			ax = 1; ay = 2; depth = 0; break;
	}
}

/*
====================
OrthoToScreen
====================
*/
static ImVec2 OrthoToScreen( const studioOrtho_t &v, const studioRect_t &r, const idVec3 &p ) {
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );
	const ImVec2 c = r.Center();
	return ImVec2( c.x + ( p[ax] - v.center.x ) * v.zoom, c.y - ( p[ay] - v.center.y ) * v.zoom );
}

/*
====================
ScreenToOrtho
====================
*/
static idVec2 ScreenToOrtho( const studioOrtho_t &v, const studioRect_t &r, const ImVec2 &s ) {
	const ImVec2 c = r.Center();
	return idVec2( v.center.x + ( s.x - c.x ) / v.zoom, v.center.y - ( s.y - c.y ) / v.zoom );
}

/*
====================
OrthoVisible

	A 2D rectangle in view units for the visible area, to cull outlines that can't be seen
====================
*/
static void OrthoVisible( const studioOrtho_t &v, const studioRect_t &r, idVec2 &mins, idVec2 &maxs ) {
	const idVec2 a = ScreenToOrtho( v, r, r.min );
	const idVec2 b = ScreenToOrtho( v, r, r.max );
	mins.Set( Min( a.x, b.x ), Min( a.y, b.y ) );
	maxs.Set( Max( a.x, b.x ), Max( a.y, b.y ) );
}

/*
====================
BoundsVisible2D
====================
*/
static bool BoundsVisible2D( const idBounds &b, int ax, int ay, const idVec2 &mins, const idVec2 &maxs ) {
	return !( b[1][ax] < mins.x || b[0][ax] > maxs.x || b[1][ay] < mins.y || b[0][ay] > maxs.y );
}

/*
====================
DrawOrthoView
====================
*/
static void DrawOrthoView( int index, const studioRect_t &r, ImDrawList *dl ) {
	const studioOrtho_t &v = fe->ortho[index];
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
			const float sx = OrthoToScreen( v, r, idVec3( ax == 0 ? x : 0, ax == 1 ? x : 0, 0 ) ).x;
			dl->AddLine( ImVec2( sx, r.min.y ), ImVec2( sx, r.max.y ), c );
		}
		for ( float y = idMath::Floor( vmin.y / s ) * s; y <= vmax.y; y += s ) {
			idVec3 p( 0, 0, 0 );
			p[ay] = y;
			const float sy = OrthoToScreen( v, r, p ).y;
			dl->AddLine( ImVec2( r.min.x, sy ), ImVec2( r.max.x, sy ), c );
		}
	}
	// world axes through the origin
	{
		const ImVec2 o = OrthoToScreen( v, r, vec3_origin );
		dl->AddLine( ImVec2( o.x, r.min.y ), ImVec2( o.x, r.max.y ), ( COLOR_AXIS[ay] & 0x00FFFFFF ) | 0x80000000 );
		dl->AddLine( ImVec2( r.min.x, o.y ), ImVec2( r.max.x, o.y ), ( COLOR_AXIS[ax] & 0x00FFFFFF ) | 0x80000000 );
	}

	int budget = studio_maxGridLines.GetInteger();
	bool truncated = false;
	idStudioEntity *world = fe->doc.World();

	// brushes (and patch control nets) of every visible entity
	for ( int i = 0; i < fe->doc.entities.Num() && !truncated; i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !ent->shown || ( !ent->data.brushes.Num() && !ent->data.patches.Num() ) ) {
			continue;
		}
		const bool isWorld = ent->IsWorld();
		const idVec3 org = isWorld ? vec3_origin : ent->Origin();
		const idMat3 axis = isWorld ? mat3_identity : ent->Axis();
		const bool entSelected = !isWorld && IsEntitySelected( ent->data.uid );
		for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
			const idStudioBrush &brush = ent->data.brushes[b];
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
			const studioPatch_t &patch = ent->data.patches[p];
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
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !ent->shown || ent->data.brushes.Num() ) {
			continue;
		}
		idBounds wb = ent->isLight ? idBounds( ent->Origin() ).Expand( 8.0f ) : ent->WorldBounds();
		if ( !BoundsVisible2D( wb, ax, ay, vmin, vmax ) && !IsEntitySelected( ent->data.uid ) ) {
			continue;
		}
		const bool sel = IsEntitySelected( ent->data.uid );
		const ImU32 c = sel ? COLOR_SELECTED : ColorU32( ent->editorColor );
		const ImVec2 a = OrthoToScreen( v, r, wb[0] );
		const ImVec2 b = OrthoToScreen( v, r, wb[1] );
		dl->AddRect( ImVec2( Min( a.x, b.x ), Min( a.y, b.y ) ), ImVec2( Max( a.x, b.x ), Max( a.y, b.y ) ), c, 0.0f, 0, sel ? 2.0f : 1.0f );
		if ( ent->isLight && sel && !ent->data.args.GetString( "light_target", NULL ) ) {
			const idVec3 radius = ent->data.args.GetVector( "light_radius", "320 320 320" );
			const idVec3 center = ent->Origin() + ent->data.args.GetVector( "light_center" );
			const ImVec2 ra = OrthoToScreen( v, r, center - radius );
			const ImVec2 rb = OrthoToScreen( v, r, center + radius );
			dl->AddRect( ImVec2( Min( ra.x, rb.x ), Min( ra.y, rb.y ) ), ImVec2( Max( ra.x, rb.x ), Max( ra.y, rb.y ) ), IM_COL32( 255, 220, 120, 140 ) );
		}
		if ( !ent->isLight ) {
			// facing direction
			const idVec3 c3 = wb.GetCenter();
			const idVec3 dir = ent->Axis()[0];
			const ImVec2 s0 = OrthoToScreen( v, r, c3 );
			const ImVec2 s1 = OrthoToScreen( v, r, c3 + dir * ( wb.GetRadius() + 8.0f ) );
			dl->AddLine( s0, s1, c );
		}
	}

	// the 3D camera
	{
		const ImVec2 cp = OrthoToScreen( v, r, fe->cam.origin );
		const ImVec2 fwd = OrthoToScreen( v, r, fe->cam.origin + fe->cam.axis[0] * ( 24.0f / v.zoom ) );
		dl->AddCircle( cp, 5.0f, IM_COL32( 120, 220, 255, 255 ), 12, 2.0f );
		dl->AddLine( cp, fwd, IM_COL32( 120, 220, 255, 255 ), 2.0f );
	}

	static const char *names[] = { "3D", "Top (X/Y)", "Front (X/Z)", "Side (Y/Z)" };
	dl->AddText( r.min + ImVec2( 6, 4 ), IM_COL32( 220, 220, 220, 255 ), names[ v.type ] );
	if ( truncated ) {
		dl->AddText( r.min + ImVec2( 6, 20 ), IM_COL32( 255, 170, 80, 255 ), "Zoom in to see every outline" );
	}
	DrawBrushToolOverlay( index, r, dl );
	(void)world;
}

/*
====================
PickOrtho

	What is under a point of a grid view: entity boxes first (they are small), then the smallest brush
====================
*/
static bool PickOrtho( int index, const studioRect_t &r, const ImVec2 &mouse, studioSel_t &hit ) {
	const studioOrtho_t &v = fe->ortho[index];
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );
	const idVec2 p = ScreenToOrtho( v, r, mouse );
	const float tol = 4.0f / v.zoom;
	float bestArea = idMath::INFINITY;
	bool found = false;

	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !Selectable( ent ) ) {
			continue;
		}
		const bool isWorld = ent->IsWorld();
		if ( ent->data.brushes.Num() ) {
			const idVec3 org = isWorld ? vec3_origin : ent->Origin();
			const idMat3 axis = isWorld ? mat3_identity : ent->Axis();
			for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
				const idStudioBrush &brush = ent->data.brushes[b];
				if ( !brush.IsValid() ) {
					continue;
				}
				idBounds wb;
				wb.FromTransformedBounds( brush.bounds, org, axis );
				if ( p.x < wb[0][ax] - tol || p.x > wb[1][ax] + tol || p.y < wb[0][ay] - tol || p.y > wb[1][ay] + tol ) {
					continue;
				}
				const float area = ( wb[1][ax] - wb[0][ax] ) * ( wb[1][ay] - wb[0][ay] );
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
		const float area = ( wb[1][ax] - wb[0][ax] ) * ( wb[1][ay] - wb[0][ay] ) * 0.01f;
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

/*
====================
MakeBoxBrush
====================
*/
static idStudioBrush MakeBoxBrush( const idBounds &b, const char *material ) {
	idStudioBrush brush;
	for ( int axis = 0; axis < 3; axis++ ) {
		for ( int side = 0; side < 2; side++ ) {
			studioBrushSide_t &s = brush.sides.Alloc();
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

static idCVar studio_defaultMaterial( "studio_defaultMaterial", "_default", CVAR_SYSTEM | CVAR_ARCHIVE, "Studio editor: material given to new brushes" );

/*
====================
CreateEntityAt
====================
*/
static idStudioEntity *CreateEntityAt( const char *classname, const idVec3 &origin, bool select ) {
	idDict args;
	args.Set( "classname", classname );
	args.Set( "name", fe->doc.UniqueName( classname ) );
	args.SetVector( "origin", origin );
	if ( !idStr::Icmp( classname, "light" ) ) {
		args.Set( "light_radius", "320 320 320" );
	}
	idStudioEntity *ent = fe->doc.CreateEntity( args );
	fe->doc.NoteCreated( ent );
	if ( select ) {
		SelectItem( ent->data.uid, -1, false, false );
	}
	return ent;
}

/*
====================
PlaceEntity
====================
*/
static void PlaceEntity( const char *classname ) {
	fe->doc.BeginChange( va( "Create %s", classname ) );
	CreateEntityAt( classname, PlacementPoint(), true );
	fe->doc.EndChange();
}

/*
====================
CreateBoxBrush
====================
*/
static void CreateBoxBrush( void ) {
	const float size = Max( 64.0f, (float)fe->GridSize() * 4.0f );
	const idVec3 c = PlacementPoint();
	idStudioEntity *world = fe->doc.World();
	fe->doc.BeginChange( "Create box brush" );
	fe->doc.Touch( world );
	const int index = world->data.brushes.Append( MakeBoxBrush( idBounds( c - idVec3( size, size, size ) * 0.5f, c + idVec3( size, size, size ) * 0.5f ), studio_defaultMaterial.GetString() ) );
	MarkEntityChanged( world, true );
	fe->doc.EndChange();
	SelectItem( world->data.uid, index, false, false );
}

/*
====================
CreateRoom

	A sealed hollow box with a light and a player start: the smallest map dmap compiles and the game plays
====================
*/
static void CreateRoom( void ) {
	const idVec3 c = PlacementPoint();
	const float wall = Max( 8.0f, (float)fe->GridSize() );
	const idVec3 half( 256.0f, 256.0f, 128.0f );
	const idBounds inner( c - half, c + half );
	const idBounds outer = inner.Expand( wall );
	idStudioEntity *world = fe->doc.World();
	const char *mat = studio_defaultMaterial.GetString();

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
			const int index = world->data.brushes.Append( MakeBoxBrush( b, mat ) );
			SelectItem( world->data.uid, index, true, false );
		}
	}
	MarkEntityChanged( world, true );
	idStudioEntity *light = CreateEntityAt( "light", c + idVec3( 0, 0, half.z * 0.5f ), false );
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

/*
====================
OnEntityRemoved
====================
*/
static void OnEntityRemoved( idStudioEntity *ent ) {
	if ( fe ) {
		fe->scene.FreeEntity( ent );
	}
}

/*
====================
ResetViewsToStart
====================
*/
static void ResetViewsToStart( void ) {
	// start where the player would: the first info_player_start, at eye height
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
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

/*
====================
BeginMapLoading

	Lists the materials of the map's brushes and patches, which
	the loading frames then load (with their images) a few at a time before the scene is built
====================
*/
static void BeginMapLoading( void ) {
	fe->loadMaterials.Clear();
	fe->loadMaterialIndex = 0;
	fe->loadImagesShown = false;
	fe->loadEntitiesLeft = 0;
	fe->loading = studio_loadFrameTime.GetInteger() > 0;
	if ( !fe->loading ) {
		return;
	}
	fe->loadStartTime = Sys_Milliseconds();
	idHashIndex hash;
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		const studioEntityData_t &data = fe->doc.entities[i]->data;
		for ( int b = 0; b < data.brushes.Num(); b++ ) {
			const idStudioBrush &brush = data.brushes[b];
			for ( int k = 0; k < brush.sides.Num(); k++ ) {
				const idStr &name = brush.sides[k].material;
				const int key = hash.GenerateKey( name.c_str(), false );
				int found = hash.First( key );
				while ( found >= 0 && fe->loadMaterials[found].Icmp( name ) ) {
					found = hash.Next( found );
				}
				if ( found < 0 && name.Length() ) {
					hash.Add( key, fe->loadMaterials.Append( name ) );
				}
			}
		}
		for ( int p = 0; p < data.patches.Num(); p++ ) {
			const idStr &name = data.patches[p].material;
			const int key = hash.GenerateKey( name.c_str(), false );
			int found = hash.First( key );
			while ( found >= 0 && fe->loadMaterials[found].Icmp( name ) ) {
				found = hash.Next( found );
			}
			if ( found < 0 && name.Length() ) {
				hash.Add( key, fe->loadMaterials.Append( name ) );
			}
		}
	}
}

/*
====================
KeepMaterialImage

	A material parsed before the level load bracket doesn't look its images up again, so they are marked
	as used here; otherwise EndLevelLoad would purge them and the first draw would load them one by one
====================
*/
static void KeepMaterialImage( idImage *image ) {
	if ( image && !image->generatorFunction ) {
		image->levelLoadReferenced = true;
	}
}

/*
====================
KeepMaterialImages
====================
*/
static void KeepMaterialImages( const idMaterial *mat ) {
	for ( int i = 0; i < mat->GetNumStages(); i++ ) {
		const shaderStage_t *stage = mat->GetStage( i );
		KeepMaterialImage( stage->texture.image );
		if ( stage->newStage ) {
			for ( int j = 0; j < stage->newStage->numFragmentProgramImages; j++ ) {
				KeepMaterialImage( stage->newStage->fragmentProgramImages[j] );
			}
		}
	}
	KeepMaterialImage( mat->GetPBRImage() );
	KeepMaterialImage( mat->GetSubsurfaceImage() );
}

/*
====================
StepMapLoading

	One frame of loading. The first frame only shows the progress window. The second loads the materials
	inside an image level load bracket, as a level load does: their images are then loaded together by
	idImageManager::EndLevelLoad (which can use several cores), and images of a previous level that this
	map doesn't use are freed. The frames after that build the entities within studio_loadFrameTime.
====================
*/
static void StepMapLoading( void ) {
	if ( fe->loadMaterialIndex < fe->loadMaterials.Num() ) {
		if ( !fe->loadImagesShown ) {
			fe->loadImagesShown = true;	// the progress window is on screen before the long step
			return;
		}
		globalImages->BeginLevelLoad();
		try {
			while ( fe->loadMaterialIndex < fe->loadMaterials.Num() ) {
				// advance first: a material that raises an error is not tried again
				const idMaterial *mat = declManager->FindMaterial( fe->loadMaterials[ fe->loadMaterialIndex++ ].c_str() );
				if ( mat ) {
					KeepMaterialImages( mat );
				}
			}
		} catch ( idException & ) {
			globalImages->EndLevelLoad();	// never leave the image manager inside a level load
			throw;
		}
		globalImages->EndLevelLoad();
		return;
	}
	const int deadline = Sys_Milliseconds() + studio_loadFrameTime.GetInteger();
	fe->loadEntitiesLeft = fe->scene.Sync( fe->doc, fe->hiddenLayers, deadline );
	// a line every two seconds shows in the log that the loading frames keep coming, and how far they are
	static int lastReport = 0;
	const int now = Sys_Milliseconds();
	if ( now - lastReport >= 2000 ) {
		lastReport = now;
		common->Printf( "Studio: loading, %d of %d entities left (%.0f s)\n", fe->loadEntitiesLeft, fe->doc.entities.Num(), ( now - fe->loadStartTime ) * 0.001f );
	}
	if ( fe->loadEntitiesLeft == 0 ) {
		fe->loading = false;
		const int ms = Sys_Milliseconds() - fe->loadStartTime;
		fe->Message( false, "loaded in %.1f s (%d materials, %d entities)", ms * 0.001f, fe->loadMaterials.Num(), fe->doc.entities.Num() );
		fe->loadMaterials.Clear();
	}
}

/*
====================
DrawMapLoading

	A progress window over the editor while a map loads
====================
*/
static void DrawMapLoading( void ) {
	const int materials = fe->loadMaterials.Num();
	const int entities = fe->doc.entities.Num();
	float done;
	idStr text;
	if ( fe->loadMaterialIndex < materials ) {
		done = 0.0f;
		text = va( "Loading %d materials and their textures...", materials );
	} else {
		const int built = entities - fe->loadEntitiesLeft;
		done = 0.7f + 0.3f * built / Max( entities, 1 );
		text = va( "Building entities and models: %d / %d", built, entities );
	}
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos( ImVec2( vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f ), ImGuiCond_Always, ImVec2( 0.5f, 0.5f ) );
	ImGui::SetNextWindowSize( ImVec2( 460.0f, 0.0f ) );
	ImGui::Begin( "Opening map##studioloading", NULL, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
		| ImGuiWindowFlags_NoSavedSettings );
	ImGui::Text( "maps/%s", fe->doc.mapName.c_str() );
	ImGui::ProgressBar( done, ImVec2( -1.0f, 0.0f ) );
	ImGui::TextUnformatted( text.c_str() );
	ImGui::TextDisabled( "%.0f s", ( Sys_Milliseconds() - fe->loadStartTime ) * 0.001f );
	ImGui::End();
}

/*
====================
AfterDocumentReplaced
====================
*/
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
	BeginMapLoading();
}

/*
====================
LoadMap
====================
*/
static bool LoadMap( const char *name ) {
	if ( !fe->doc.Load( name ) ) {
		fe->Message( true, "couldn't open maps/%s.map", name );
		return false;
	}
	// the map's painting (stage 4)
	if ( !fe->paint.Load( fe->doc.mapName ) ) {
		fe->Message( true, "couldn't read the painting of maps/%s (maps/%s.blendpaint)", fe->doc.mapName.c_str(), fe->doc.mapName.c_str() );
	}
	PushPaintAll();
	AfterDocumentReplaced();
	fe->Message( false, "opened maps/%s.map", fe->doc.mapName.c_str() );
	return true;
}

/*
====================
NewMap
====================
*/
static void NewMap( void ) {
	fe->doc.New();
	// a new map starts unpainted (stage 4)
	fe->paint.Clear();
	fe->paint.ClearUndo();
	fe->paint.modified = false;
	PushPaintAll();
	AfterDocumentReplaced();
	fe->Message( false, "new map" );
}

/*
====================
SaveMap
====================
*/
static bool SaveMap( const char *name ) {
	if ( !fe->doc.Save( name ) ) {
		fe->Message( true, "couldn't save maps/%s.map", name );
		return false;
	}
	// the painting goes next to the map (stage 4)
	if ( !fe->paint.Save( fe->doc.mapName ) ) {
		fe->Message( true, "couldn't save the painting as maps/%s.blendpaint", fe->doc.mapName.c_str() );
		return false;
	}
	fe->Message( false, "saved maps/%s.map", fe->doc.mapName.c_str() );
	return true;
}

/*
====================
EnterEditor
====================
*/
static void EnterEditor( const char *mapToOpen ) {
	if ( !fe ) {
		fe = new idStudioEditor();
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
	// while editing, entityDefs are parsed without
	// precaching their media (as for Radiant and the AAS compiler): loading a map's 2800 entities
	// otherwise precached every model, anim and sound they name, and raised errors from that data
	com_editors |= EDITOR_AAS;
	fe->scene.Init();
	FreeAssetPreview();	// a level load may have purged its model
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
	// a level load replaced the renderer's painting; splats were
	// on render entities that are gone now
	PushPaintAll();
	// back from a play-test the whole map is rebuilt (the level load
	// purged its models and images), which goes through the loading frames like an opened map
	BeginMapLoading();
	D3::ImGuiHooks::OpenWindow( D3::ImGuiHooks::D3_ImGuiWin_Studio );
}

/*
====================
ExitEditor
====================
*/
static void ExitEditor( void ) {
	if ( !fe || fe->state == FS_CLOSED ) {
		return;
	}
	EndDrag();
	fe->state = FS_CLOSED;
	com_editors &= ~EDITOR_AAS;
	D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Studio );
	fe->scene.FreeAll( fe->doc );
	if ( fe->unlitLight >= 0 && fe->scene.world ) {
		fe->scene.world->FreeLightDef( fe->unlitLight );
	}
	fe->unlitLight = -1;
	FreeAssetPreview();
	// their render worlds go, their edits stay
	StudioMaterialEditor_ReleasePreview();
	StudioFxEditor_ReleasePreview();
	StudioGpuFx_Release();
	// the game draws without the editor's painting and ripples
	R_LiquidRipples_SetPreviewWorld( NULL );
	R_BlendLayers_SetVolume( NULL );
	fe->painting = false;
	fe->scene.Shutdown();
	sessLocal.StartMenu();
}

/*
====================
ProcFileTime
====================
*/
static ID_TIME_T ProcFileTime( const char *mapName ) {
	ID_TIME_T stamp = 0;
	if ( fileSystem->ReadFile( va( "maps/%s.proc", mapName ), NULL, &stamp ) < 0 ) {
		return 0;
	}
	return stamp;
}

static ID_TIME_T playOldProcTime = 0;

/*
====================
StartPlaytest

	Saves, then queues dmap (which also builds the AAS files) and the check that starts the map
====================
*/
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
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "studio_playBuilt\n" );
}

/*
====================
StudioPlayBuilt_f
====================
*/
static void StudioPlayBuilt_f( const idCmdArgs &args ) {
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
	com_editors &= ~EDITOR_AAS;	// the game precaches as usual
	D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Studio );
	fe->scene.FreeAll( fe->doc );
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "map \"%s\"\n", map.c_str() ) );
	if ( fromCamera ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "setviewpos %f %f %f %f\n", org.x, org.y, org.z, yaw ) );
	}
	common->Printf( "Studio: play-testing maps/%s, press F8 to return to the editor\n", map.c_str() );
}

/*
====================
RequestAction
====================
*/
static void RequestAction( int action, const char *map = NULL ) {
	fe->pendingMap = map ? map : "";
	if ( fe->doc.modified || fe->paint.modified ) {	// unsaved painting counts too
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
		// the user's Exit (after the unsaved-changes question) runs from the
		// command buffer, outside the editor's ImGui frame, and quits the game unless studio_exitQuits is 0
		case ACTION_EXIT:	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "studio_leave\n" ); break;
	}
}

/*
====================
DoUndo
====================
*/
static void DoUndo( bool redo ) {
	EndDrag();
	if ( redo ) {
		fe->doc.Redo();
	} else {
		fe->doc.Undo();
	}
	fe->comps.Clear();	// vertex positions may no longer exist
	ValidateSelection();
}

static bool InputTextCommit( const char *label, const char *value, idStr &result, float width = -FLT_MIN );

/*
===============================================================================

	Brush modeling (stage 2): face / edge / vertex modes, drawing brushes,
	clipping and CSG. The geometry itself lives in StudioBrush.cpp.

===============================================================================
*/

/*
====================
ComponentMode
====================
*/
static bool ComponentMode( void ) {
	return fe->editMode != MODE_OBJECT;
}

/*
====================
OwnerOrigin

	Brushes of worldspawn are stored in world space, those of other entities in entity space
====================
*/
static idVec3 OwnerOrigin( const idStudioEntity *ent ) {
	return ent->IsWorld() ? vec3_origin : ent->Origin();
}

/*
====================
OwnerAxis
====================
*/
static idMat3 OwnerAxis( const idStudioEntity *ent ) {
	return ent->IsWorld() ? mat3_identity : ent->Axis();
}

/*
====================
WorldPlaneToLocal

	A world plane in an entity's brush space (p_local = ( p_world - org ) * axis^T)
====================
*/
static idPlane WorldPlaneToLocal( const idPlane &p, const idVec3 &org, const idMat3 &axis ) {
	const idVec3 n = axis * p.Normal();
	return idPlane( n, p.Dist() - p.Normal() * org );
}

/*
====================
FindBrush
====================
*/
static idStudioBrush *FindBrush( int uid, int brush, idStudioEntity **owner ) {
	idStudioEntity *ent = fe->doc.FindByUid( uid );
	if ( owner ) {
		*owner = ent;
	}
	if ( !ent || brush < 0 || brush >= ent->data.brushes.Num() ) {
		return NULL;
	}
	return &ent->data.brushes[ brush ];
}

/*
====================
CollectEditBrushes

	The brushes the face/edge/vertex tools and the clip tool work on: selected world
	brushes and every brush of selected brush entities
====================
*/
static void CollectEditBrushes( idList<studioBrushRef_t> &out ) {
	out.Clear();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
			if ( s.brush >= 0 && s.brush != b ) {
				continue;
			}
			studioBrushRef_t r;
			r.uid = s.uid;
			r.brush = b;
			out.Append( r );
		}
	}
}

/*
====================
IsEditBrush
====================
*/
static bool IsEditBrush( int uid, int brush ) {
	return IsSelected( uid, brush ) || IsSelected( uid, -1 );
}

/*
====================
OrthoRay

	A ray straight into a grid view at a screen point, from in front of everything
====================
*/
static void OrthoRay( int view, const studioRect_t &r, const ImVec2 &mouse, idVec3 &start, idVec3 &dir ) {
	const studioOrtho_t &v = fe->ortho[ view ];
	int ax, ay, dz;
	OrthoAxes( v.type, ax, ay, dz );
	// towards the viewer: screen right x screen up
	idVec3 toward( 0, 0, 0 );
	toward[dz] = ( v.type == VIEW_FRONT ) ? -1.0f : 1.0f;
	const idVec2 p = ScreenToOrtho( v, r, mouse );
	start.Zero();
	start[ax] = p.x;
	start[ay] = p.y;
	start[dz] = toward[dz] * 131072.0f;
	dir = -toward;
}

/*
====================
ViewRay
====================
*/
static void ViewRay( int view, const studioRect_t &r, const ImVec2 &mouse, idVec3 &start, idVec3 &dir ) {
	if ( view < 0 ) {
		MouseRay( mouse, start, dir );
	} else {
		OrthoRay( view, r, mouse, start, dir );
	}
}

/*
====================
ViewProject
====================
*/
static bool ViewProject( int view, const studioRect_t &r, const idVec3 &p, ImVec2 &out ) {
	if ( view < 0 ) {
		return Project( p, out );
	}
	out = OrthoToScreen( fe->ortho[ view ], r, p );
	return true;
}

/*
====================
ViewLine
====================
*/
static void ViewLine( int view, const studioRect_t &r, ImDrawList *dl, const idVec3 &a, const idVec3 &b, ImU32 color, float thickness ) {
	if ( view < 0 ) {
		Line3D( dl, a, b, color, thickness );
	} else {
		dl->AddLine( OrthoToScreen( fe->ortho[ view ], r, a ), OrthoToScreen( fe->ortho[ view ], r, b ), color, thickness );
	}
}

/*
====================
ViewBrushOutline
====================
*/
static void ViewBrushOutline( int view, const studioRect_t &r, ImDrawList *dl, const idStudioBrush &brush, const idVec3 &org, const idMat3 &axis, ImU32 color, float thickness ) {
	for ( int s = 0; s < brush.windings.Num(); s++ ) {
		const idWinding &w = brush.windings[s];
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			ViewLine( view, r, dl, org + w[k].ToVec3() * axis, org + w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3() * axis, color, thickness );
		}
	}
}

/*
====================
PickFace

	Nearest brush face along a world ray, on any visible, unlocked entity. The face is the
	plane the ray enters through (the one the hit point lies on).
====================
*/
static bool PickFace( const idVec3 &start, const idVec3 &dir, studioFaceSel_t &hit, idVec3 &point, idVec3 &normal ) {
	float best = idMath::INFINITY;
	bool found = false;
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !ent->data.brushes.Num() || !Selectable( ent ) ) {
			continue;
		}
		const idVec3 org = OwnerOrigin( ent );
		const idMat3 axis = OwnerAxis( ent );
		const idVec3 ls = ( start - org ) * axis.Transpose();
		const idVec3 ld = dir * axis.Transpose();
		for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
			const idStudioBrush &brush = ent->data.brushes[b];
			float d;
			if ( !brush.RayIntersection( ls, ld, d ) || d >= best ) {
				continue;
			}
			const idVec3 lp = ls + ld * d;
			int side = -1;
			float sideDist = idMath::INFINITY;
			for ( int s = 0; s < brush.sides.Num(); s++ ) {
				if ( brush.windings[s].GetNumPoints() < 3 ) {
					continue;
				}
				const float pd = idMath::Fabs( brush.sides[s].plane.Distance( lp ) );
				if ( pd < sideDist ) {
					sideDist = pd;
					side = s;
				}
			}
			if ( side < 0 ) {
				continue;
			}
			best = d;
			hit.uid = ent->data.uid;
			hit.brush = b;
			hit.side = side;
			point = start + dir * d;
			normal = brush.sides[ side ].plane.Normal() * axis;
			found = true;
		}
	}
	return found;
}

/*
====================
IsFaceSelected
====================
*/
static bool IsFaceSelected( const studioFaceSel_t &f ) {
	for ( int i = 0; i < fe->faces.Num(); i++ ) {
		if ( fe->faces[i].uid == f.uid && fe->faces[i].brush == f.brush && fe->faces[i].side == f.side ) {
			return true;
		}
	}
	return false;
}

/*
====================
SelectFace
====================
*/
static void SelectFace( const studioFaceSel_t &f, bool add, bool toggle ) {
	if ( !add && !toggle ) {
		fe->faces.Clear();
	}
	for ( int i = 0; i < fe->faces.Num(); i++ ) {
		if ( fe->faces[i].uid == f.uid && fe->faces[i].brush == f.brush && fe->faces[i].side == f.side ) {
			if ( toggle ) {
				fe->faces.RemoveIndex( i );
			}
			return;
		}
	}
	fe->faces.Append( f );
}

/*
====================
CollectHandles

	The vertex or edge handles of the brushes being edited, in world space for drawing and
	picking, and in entity space for the edit itself.
====================
*/
static void CollectHandles( bool edges, idList<studioCompSel_t> &out, idList<idVec3> &worldPts ) {
	out.Clear();
	worldPts.Clear();
	idList<studioBrushRef_t> refs;
	CollectEditBrushes( refs );
	idList<idVec3> pts;
	for ( int i = 0; i < refs.Num() && out.Num() < 8192; i++ ) {
		idStudioEntity *ent;
		idStudioBrush *brush = FindBrush( refs[i].uid, refs[i].brush, &ent );
		if ( !brush || !brush->IsValid() ) {
			continue;
		}
		const idVec3 org = OwnerOrigin( ent );
		const idMat3 axis = OwnerAxis( ent );
		const int first = out.Num();
		if ( !edges ) {
			Studio_BrushPoints( *brush, pts );
			for ( int k = 0; k < pts.Num(); k++ ) {
				studioCompSel_t &c = out.Alloc();
				c.uid = refs[i].uid;
				c.brush = refs[i].brush;
				c.a = c.b = pts[k];
				c.edge = false;
				c.patch = c.cp = -1;
				worldPts.Append( org + pts[k] * axis );
				worldPts.Append( org + pts[k] * axis );
			}
			continue;
		}
		for ( int s = 0; s < brush->windings.Num(); s++ ) {
			const idWinding &w = brush->windings[s];
			for ( int k = 0; k < w.GetNumPoints(); k++ ) {
				const idVec3 a = w[k].ToVec3();
				const idVec3 b = w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3();
				bool dup = false;
				for ( int j = first; j < out.Num() && !dup; j++ ) {
					dup = ( out[j].a.Compare( a, 0.05f ) && out[j].b.Compare( b, 0.05f ) ) || ( out[j].a.Compare( b, 0.05f ) && out[j].b.Compare( a, 0.05f ) );
				}
				if ( dup ) {
					continue;
				}
				studioCompSel_t &c = out.Alloc();
				c.uid = refs[i].uid;
				c.brush = refs[i].brush;
				c.a = a;
				c.b = b;
				c.edge = true;
				c.patch = c.cp = -1;
				worldPts.Append( org + a * axis );
				worldPts.Append( org + b * axis );
			}
		}
	}
	// patch control points of selected entities (vertex mode)
	if ( edges ) {
		return;
	}
	for ( int i = 0; i < fe->selection.Num() && out.Num() < 8192; i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
		if ( !ent || fe->selection[i].brush >= 0 || !ent->data.patches.Num() ) {
			continue;
		}
		const idVec3 org = OwnerOrigin( ent );
		const idMat3 axis = OwnerAxis( ent );
		for ( int p = 0; p < ent->data.patches.Num(); p++ ) {
			const studioPatch_t &patch = ent->data.patches[p];
			for ( int k = 0; k < patch.verts.Num(); k++ ) {
				studioCompSel_t &c = out.Alloc();
				c.uid = ent->data.uid;
				c.brush = -1;
				c.a = c.b = patch.verts[k].xyz;
				c.edge = false;
				c.patch = p;
				c.cp = k;
				worldPts.Append( org + c.a * axis );
				worldPts.Append( org + c.a * axis );
			}
		}
	}
}

/*
====================
CompMatches
====================
*/
static bool CompMatches( const studioCompSel_t &x, const studioCompSel_t &y ) {
	if ( x.uid != y.uid || x.brush != y.brush || x.edge != y.edge || x.patch != y.patch ) {
		return false;
	}
	if ( x.patch >= 0 ) {
		return x.cp == y.cp;
	}
	if ( !x.edge ) {
		return x.a.Compare( y.a, 0.05f );
	}
	return ( x.a.Compare( y.a, 0.05f ) && x.b.Compare( y.b, 0.05f ) ) || ( x.a.Compare( y.b, 0.05f ) && x.b.Compare( y.a, 0.05f ) );
}

/*
====================
IsCompSelected
====================
*/
static bool IsCompSelected( const studioCompSel_t &c ) {
	for ( int i = 0; i < fe->comps.Num(); i++ ) {
		if ( CompMatches( fe->comps[i], c ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
SelectComp
====================
*/
static void SelectComp( const studioCompSel_t &c, bool add, bool toggle ) {
	if ( !add && !toggle ) {
		fe->comps.Clear();
	}
	for ( int i = 0; i < fe->comps.Num(); i++ ) {
		if ( CompMatches( fe->comps[i], c ) ) {
			if ( toggle ) {
				fe->comps.RemoveIndex( i );
			}
			return;
		}
	}
	fe->comps.Append( c );
}

/*
====================
PickHandle

	The vertex or edge handle under a screen point, or -1
====================
*/
static int PickHandle( int view, const studioRect_t &r, const ImVec2 &mouse, const idList<studioCompSel_t> &handles, const idList<idVec3> &worldPts ) {
	int best = -1;
	float bestDist = 8.0f;
	for ( int i = 0; i < handles.Num(); i++ ) {
		float d;
		if ( !handles[i].edge ) {
			ImVec2 s;
			if ( !ViewProject( view, r, worldPts[ i * 2 ], s ) ) {
				continue;
			}
			d = idMath::Sqrt( ( s.x - mouse.x ) * ( s.x - mouse.x ) + ( s.y - mouse.y ) * ( s.y - mouse.y ) );
		} else {
			ImVec2 s0, s1;
			if ( view < 0 ) {
				if ( !ProjectSegment( worldPts[ i * 2 ], worldPts[ i * 2 + 1 ], s0, s1 ) ) {
					continue;
				}
			} else {
				s0 = OrthoToScreen( fe->ortho[ view ], r, worldPts[ i * 2 ] );
				s1 = OrthoToScreen( fe->ortho[ view ], r, worldPts[ i * 2 + 1 ] );
			}
			d = DistToSegment2D( mouse, s0, s1 ) + 2.0f;	// vertices win over the edges ending in them
		}
		if ( d < bestDist ) {
			bestDist = d;
			best = i;
		}
	}
	return best;
}

/*
====================
PickComponent

	What a press or click in face/edge/vertex mode hits; returns 1 for a face or handle
====================
*/
static bool PickComponent( int view, const studioRect_t &r, const ImVec2 &mouse, studioFaceSel_t &face, studioCompSel_t &comp ) {
	if ( fe->editMode == MODE_FACE ) {
		idVec3 rs, rd, p, n;
		ViewRay( view, r, mouse, rs, rd );
		return PickFace( rs, rd, face, p, n );
	}
	idList<studioCompSel_t> handles;
	idList<idVec3> worldPts;
	CollectHandles( fe->editMode == MODE_EDGE, handles, worldPts );
	const int h = PickHandle( view, r, mouse, handles, worldPts );
	if ( h < 0 ) {
		return false;
	}
	comp = handles[h];
	return true;
}

/*
====================
ComponentIsSelected
====================
*/
static bool ComponentIsSelected( const studioFaceSel_t &face, const studioCompSel_t &comp ) {
	return fe->editMode == MODE_FACE ? IsFaceSelected( face ) : IsCompSelected( comp );
}

/*
====================
SelectComponent
====================
*/
static void SelectComponent( const studioFaceSel_t &face, const studioCompSel_t &comp, bool add, bool toggle ) {
	if ( fe->editMode == MODE_FACE ) {
		SelectFace( face, add, toggle );
	} else {
		SelectComp( comp, add, toggle );
	}
}

/*
====================
ComponentClick

	A click in face/edge/vertex mode; false when it hit no face or handle (the caller then selects objects)
====================
*/
static bool ComponentClick( int view, const studioRect_t &r, const ImVec2 &mouse, bool shift, bool ctrl ) {
	studioFaceSel_t face;
	studioCompSel_t comp;
	if ( PickComponent( view, r, mouse, face, comp ) ) {
		SelectComponent( face, comp, shift, ctrl );
		return true;
	}
	if ( !shift && !ctrl ) {
		fe->faces.Clear();
		fe->comps.Clear();
	}
	return false;
}

/*
====================
ComponentCount
====================
*/
static int ComponentCount( void ) {
	return fe->editMode == MODE_FACE ? fe->faces.Num() : ( fe->editMode == MODE_OBJECT ? 0 : fe->comps.Num() );
}

/*
====================
ComponentPivot

	Centre of the selected faces / edges / vertices, for the gizmo
====================
*/
static bool ComponentPivot( idVec3 &pivot ) {
	idVec3 sum( 0, 0, 0 );
	int count = 0;
	if ( fe->editMode == MODE_FACE ) {
		for ( int i = 0; i < fe->faces.Num(); i++ ) {
			idStudioEntity *ent;
			idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, &ent );
			if ( !brush || fe->faces[i].side >= brush->windings.Num() || brush->windings[ fe->faces[i].side ].GetNumPoints() < 3 ) {
				continue;
			}
			sum += OwnerOrigin( ent ) + brush->windings[ fe->faces[i].side ].GetCenter() * OwnerAxis( ent );
			count++;
		}
	} else if ( fe->editMode != MODE_OBJECT ) {
		for ( int i = 0; i < fe->comps.Num(); i++ ) {
			idStudioEntity *ent = fe->doc.FindByUid( fe->comps[i].uid );
			if ( !ent ) {
				continue;
			}
			sum += OwnerOrigin( ent ) + ( fe->comps[i].a + fe->comps[i].b ) * 0.5f * OwnerAxis( ent );
			count++;
		}
	}
	if ( !count ) {
		return false;
	}
	pivot = sum / (float)count;
	return true;
}

/*
====================
CompMoveIndex
====================
*/
static int CompMoveIndex( idList<studioCompMove_t> &list, int uid, int brush, int patch = -1 ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[i].uid == uid && list[i].brush == brush && list[i].patch == patch ) {
			return i;
		}
	}
	studioCompMove_t &m = list.Alloc();
	m.uid = uid;
	m.brush = brush;
	m.patch = patch;
	return list.Num() - 1;
}

/*
====================
CollectCompMoves

	The brush points a face/edge/vertex drag moves, grouped by brush, in entity space
====================
*/
static void CollectCompMoves( idList<studioCompMove_t> &out ) {
	out.Clear();
	if ( fe->editMode == MODE_FACE ) {
		for ( int i = 0; i < fe->faces.Num(); i++ ) {
			const studioFaceSel_t &f = fe->faces[i];
			idStudioBrush *brush = FindBrush( f.uid, f.brush, NULL );
			if ( !brush || f.side >= brush->windings.Num() ) {
				continue;
			}
			const int m = CompMoveIndex( out, f.uid, f.brush );
			const idWinding &w = brush->windings[ f.side ];
			for ( int k = 0; k < w.GetNumPoints(); k++ ) {
				out[m].points.Append( w[k].ToVec3() );
			}
		}
		return;
	}
	for ( int i = 0; i < fe->comps.Num(); i++ ) {
		const studioCompSel_t &c = fe->comps[i];
		if ( c.patch >= 0 ) {
			const int m = CompMoveIndex( out, c.uid, -1, c.patch );
			out[m].cps.Append( c.cp );
			continue;
		}
		if ( !FindBrush( c.uid, c.brush, NULL ) ) {
			continue;
		}
		const int m = CompMoveIndex( out, c.uid, c.brush );
		out[m].points.Append( c.a );
		if ( c.edge ) {
			out[m].points.Append( c.b );
		}
	}
}

/*
====================
ApplyComponentMove

	Moves the dragged points by a world delta (the drag has restored the start state already)
====================
*/
static void ApplyComponentMove( const idVec3 &delta ) {
	bool failed = false;
	for ( int i = 0; i < fe->drag.compItems.Num(); i++ ) {
		const studioCompMove_t &m = fe->drag.compItems[i];
		if ( m.patch >= 0 ) {
			// patch control points simply move
			idStudioEntity *pent = fe->doc.FindByUid( m.uid );
			if ( !pent || m.patch >= pent->data.patches.Num() ) {
				continue;
			}
			studioPatch_t &patch = pent->data.patches[ m.patch ];
			const idVec3 ld = delta * OwnerAxis( pent ).Transpose();
			for ( int k = 0; k < m.cps.Num(); k++ ) {
				if ( m.cps[k] < patch.verts.Num() ) {
					patch.verts[ m.cps[k] ].xyz += ld;
				}
			}
			MarkEntityChanged( pent, true );
			continue;
		}
		idStudioEntity *ent;
		idStudioBrush *brush = FindBrush( m.uid, m.brush, &ent );
		if ( !brush ) {
			continue;
		}
		const idVec3 localDelta = delta * OwnerAxis( ent ).Transpose();
		idStudioBrush moved;
		if ( Studio_MoveBrushPoints( *brush, m.points, localDelta, moved ) ) {
			*brush = moved;
		} else {
			failed = true;	// it would collapse: this brush stays as it was
		}
		MarkEntityChanged( ent, true );
	}
	fe->drag.lastDelta = delta;
	fe->drag.compFailed = failed;
}

/*
====================
FinishComponentDrag

	After a face/edge/vertex drag: the selection follows the moved points
====================
*/
static void FinishComponentDrag( void ) {
	const idVec3 delta = fe->drag.lastDelta;
	for ( int i = 0; i < fe->comps.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->comps[i].uid );
		if ( ent ) {
			const idVec3 ld = delta * OwnerAxis( ent ).Transpose();
			fe->comps[i].a += ld;
			fe->comps[i].b += ld;
		}
	}
	// a moved face keeps its normal; its index can change when the hull is rebuilt
	for ( int i = fe->faces.Num() - 1; i >= 0; i-- ) {
		idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, NULL );
		int found = -1;
		if ( brush && i < fe->drag.faceNormals.Num() ) {
			for ( int s = 0; s < brush->sides.Num() && found < 0; s++ ) {
				if ( brush->windings[s].GetNumPoints() >= 3 && brush->sides[s].plane.Normal() * fe->drag.faceNormals[i] > 0.999f ) {
					found = s;
				}
			}
		}
		if ( found < 0 ) {
			fe->faces.RemoveIndex( i );
		} else {
			fe->faces[i].side = found;
		}
	}
	if ( fe->drag.compFailed ) {
		fe->Message( true, "some brushes would have lost their volume and were left as they were" );
	}
}

/*
====================
BeginComponentDrag
====================
*/
static void BeginComponentDrag( void ) {
	studioDrag_t &d = fe->drag;
	CollectCompMoves( d.compItems );
	d.faceNormals.Clear();
	for ( int i = 0; i < fe->faces.Num(); i++ ) {
		idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, NULL );
		d.faceNormals.Append( brush && fe->faces[i].side < brush->sides.Num() ? brush->sides[ fe->faces[i].side ].plane.Normal() : vec3_origin );
	}
	d.lastDelta.Zero();
	d.compFailed = false;
	// the drag touches the owners of the moved brushes, not the selected objects
	d.items.Clear();
	for ( int i = 0; i < d.compItems.Num(); i++ ) {
		studioSel_t s;
		s.uid = d.compItems[i].uid;
		s.brush = d.compItems[i].brush;
		d.items.Append( s );
	}
}

/*
===============================================================================

	Draw tool: drag out a new brush in a grid view (its depth is the depth of the
	last brush drawn there) or on a surface in the 3D view.

===============================================================================
*/

static const char *shapeNames[ SHAPE_COUNT ] = { "Box", "Cylinder", "Cone", "Pyramid", "Wedge", "Sphere" };

/*
====================
DrawBounds
====================
*/
static bool DrawBounds( idBounds &b ) {
	const int ua = fe->drawAxis;
	const int a0 = ( ua + 1 ) % 3;
	const int a1 = ( ua + 2 ) % 3;
	b[0][a0] = Min( fe->drawStart[a0], fe->drawEnd[a0] );
	b[1][a0] = Max( fe->drawStart[a0], fe->drawEnd[a0] );
	b[0][a1] = Min( fe->drawStart[a1], fe->drawEnd[a1] );
	b[1][a1] = Max( fe->drawStart[a1], fe->drawEnd[a1] );
	const float height = Max( fe->drawHi[ua] - fe->drawLo[ua], 1.0f );
	if ( fe->drawView >= 0 ) {
		b[0][ua] = fe->drawLo[ua];
		b[1][ua] = fe->drawLo[ua] + height;
	} else if ( fe->drawSign > 0.0f ) {
		b[0][ua] = fe->drawStart[ua];
		b[1][ua] = fe->drawStart[ua] + height;
	} else {
		b[0][ua] = fe->drawStart[ua] - height;
		b[1][ua] = fe->drawStart[ua];
	}
	return b[1][a0] - b[0][a0] > 0.1f && b[1][a1] - b[0][a1] > 0.1f;
}

/*
====================
SnapPoint
====================
*/
static idVec3 SnapPoint( const idVec3 &p ) {
	return fe->snap ? SnapVec( p, (float)fe->GridSize() ) : p;
}

/*
====================
DrawToolPress
====================
*/
static void DrawToolPress( int view, const studioRect_t &r, const ImVec2 &mouse ) {
	fe->drawing = true;
	fe->drawView = view;
	fe->drawPressMouse = mouse;
	if ( view >= 0 ) {
		int ax, ay, dz;
		OrthoAxes( fe->ortho[ view ].type, ax, ay, dz );
		const idVec2 p = ScreenToOrtho( fe->ortho[ view ], r, mouse );
		fe->drawStart.Zero();
		fe->drawStart[ax] = p.x;
		fe->drawStart[ay] = p.y;
		fe->drawStart = SnapPoint( fe->drawStart );
		fe->drawStart[dz] = fe->drawLo[dz];
		fe->drawAxis = dz;
		fe->drawSign = 1.0f;
	} else {
		idVec3 rs, rd, p, n;
		studioFaceSel_t f;
		fe->drawAxis = 2;
		fe->drawSign = 1.0f;
		MouseRay( mouse, rs, rd );
		if ( PickFace( rs, rd, f, p, n ) ) {
			// stand on the face along its main axis
			int ua = 0;
			for ( int k = 1; k < 3; k++ ) {
				if ( idMath::Fabs( n[k] ) > idMath::Fabs( n[ua] ) ) {
					ua = k;
				}
			}
			fe->drawAxis = ua;
			fe->drawSign = n[ua] >= 0.0f ? 1.0f : -1.0f;
		} else if ( !RayPlane( rs, rd, vec3_origin, idVec3( 0, 0, 1 ), p ) ) {
			p = rs + rd * 256.0f;
		}
		const int ua = fe->drawAxis;
		const float base = fe->snap ? SnapValue( p[ua], (float)fe->GridSize() ) : p[ua];
		fe->drawStart = SnapPoint( p );
		fe->drawStart[ua] = base;
	}
	fe->drawEnd = fe->drawStart;
}

/*
====================
DrawToolUpdate
====================
*/
static void DrawToolUpdate( const studioRect_t &r, const ImVec2 &mouse ) {
	const int ua = fe->drawAxis;
	if ( fe->drawView >= 0 ) {
		int ax, ay, dz;
		OrthoAxes( fe->ortho[ fe->drawView ].type, ax, ay, dz );
		const idVec2 p = ScreenToOrtho( fe->ortho[ fe->drawView ], r, mouse );
		idVec3 e = fe->drawStart;
		e[ax] = p.x;
		e[ay] = p.y;
		e = SnapPoint( e );
		e[ua] = fe->drawStart[ua];
		fe->drawEnd = e;
	} else {
		idVec3 rs, rd, hit;
		MouseRay( mouse, rs, rd );
		idVec3 n( 0, 0, 0 );
		n[ua] = 1.0f;
		if ( RayPlane( rs, rd, fe->drawStart, n, hit ) || RayPlane( rs, rd, fe->drawStart, -n, hit ) ) {
			hit = SnapPoint( hit );
			hit[ua] = fe->drawStart[ua];
			fe->drawEnd = hit;
		}
	}
}

/*
====================
DrawToolFinish

	Returns false when the press was a click (nothing drawn), so the caller can select instead
====================
*/
static bool DrawToolFinish( void ) {
	fe->drawing = false;
	idBounds b;
	if ( !DrawBounds( b ) ) {
		return false;
	}
	idStudioBrush brush;
	const char *material = studio_defaultMaterial.GetString();
	if ( !Studio_MakeShape( (studioShape_t)fe->drawShape, b, fe->drawAxis, fe->drawSides, material, brush ) ) {
		fe->Message( true, "that %s is too thin to make a brush", shapeNames[ fe->drawShape ] );
		return true;
	}
	idStudioEntity *world = fe->doc.World();
	fe->doc.BeginChange( va( "Draw %s", shapeNames[ fe->drawShape ] ) );
	fe->doc.Touch( world );
	const int index = world->data.brushes.Append( brush );
	MarkEntityChanged( world, true );
	fe->doc.EndChange();
	SelectItem( world->data.uid, index, false, false );
	// the next brush drawn in another view gets the same extent on these axes
	for ( int k = 0; k < 3; k++ ) {
		fe->drawLo[k] = b[0][k];
		fe->drawHi[k] = b[1][k];
	}
	return true;
}

/*
===============================================================================

	Clip tool: two points in a grid view (the plane also runs along the view's
	depth) or three points on surfaces in the 3D view.

===============================================================================
*/

/*
====================
ClipPlane
====================
*/
static bool ClipPlane( idPlane &plane ) {
	const idList<idVec3> &p = fe->clipPoints;
	idVec3 n;
	if ( fe->clipView >= 0 && p.Num() == 2 ) {
		int ax, ay, dz;
		OrthoAxes( fe->ortho[ fe->clipView ].type, ax, ay, dz );
		idVec3 depth( 0, 0, 0 );
		depth[dz] = 1.0f;
		n = ( p[1] - p[0] ).Cross( depth );
	} else if ( fe->clipView < 0 && p.Num() == 3 ) {
		n = ( p[1] - p[0] ).Cross( p[2] - p[0] );
	} else {
		return false;
	}
	if ( n.Normalize() < 1e-4f ) {
		return false;
	}
	plane = idPlane( n, n * p[0] );
	if ( fe->clipFlip ) {
		plane = -plane;
	}
	return true;
}

/*
====================
ClipDepth
====================
*/
static float ClipDepth( int dz ) {
	const idBounds b = SelectionBounds();
	return b.IsCleared() ? 0.0f : b.GetCenter()[dz];
}

/*
====================
ClipToolPress
====================
*/
static void ClipToolPress( int view, const studioRect_t &r, const ImVec2 &mouse ) {
	fe->clipDragPoint = -1;
	if ( view >= 0 ) {
		// grab a point that is already there
		if ( fe->clipView == view ) {
			for ( int i = 0; i < fe->clipPoints.Num(); i++ ) {
				const ImVec2 s = OrthoToScreen( fe->ortho[ view ], r, fe->clipPoints[i] );
				if ( idMath::Fabs( s.x - mouse.x ) < 7.0f && idMath::Fabs( s.y - mouse.y ) < 7.0f ) {
					fe->clipDragPoint = i;
					return;
				}
			}
		}
		if ( fe->clipView != view || fe->clipPoints.Num() >= 2 ) {
			fe->clipPoints.Clear();
			fe->clipView = view;
		}
		int ax, ay, dz;
		OrthoAxes( fe->ortho[ view ].type, ax, ay, dz );
		const idVec2 p = ScreenToOrtho( fe->ortho[ view ], r, mouse );
		idVec3 q( 0, 0, 0 );
		q[ax] = p.x;
		q[ay] = p.y;
		q = SnapPoint( q );
		q[dz] = ClipDepth( dz );
		fe->clipDragPoint = fe->clipPoints.Append( q );
		return;
	}
	idVec3 rs, rd, p, n;
	studioFaceSel_t f;
	MouseRay( mouse, rs, rd );
	if ( !PickFace( rs, rd, f, p, n ) ) {
		return;
	}
	if ( fe->clipView >= 0 || fe->clipPoints.Num() >= 3 ) {
		fe->clipPoints.Clear();
		fe->clipView = -1;
	}
	fe->clipPoints.Append( SnapPoint( p ) );
}

/*
====================
ClipToolDrag
====================
*/
static void ClipToolDrag( const studioRect_t &r, const ImVec2 &mouse ) {
	const int i = fe->clipDragPoint;
	if ( i < 0 || i >= fe->clipPoints.Num() || fe->clipView < 0 ) {
		return;
	}
	int ax, ay, dz;
	OrthoAxes( fe->ortho[ fe->clipView ].type, ax, ay, dz );
	const idVec2 p = ScreenToOrtho( fe->ortho[ fe->clipView ], r, mouse );
	idVec3 q = fe->clipPoints[i];
	q[ax] = p.x;
	q[ay] = p.y;
	q = SnapPoint( q );
	q[dz] = fe->clipPoints[i][dz];
	fe->clipPoints[i] = q;
}

/*
====================
ClearClip
====================
*/
static void ClearClip( void ) {
	fe->clipPoints.Clear();
	fe->clipView = -1;
	fe->clipDragPoint = -1;
}

/*
====================
UpdateClipPreview

	The clip result for every brush being edited, worked out once per UI frame for the previews
====================
*/
static void UpdateClipPreview( void ) {
	const int frame = ImGui::GetFrameCount();
	if ( fe->clipPreviewFrame == frame ) {
		return;
	}
	fe->clipPreviewFrame = frame;
	fe->clipPreview.Clear();
	idPlane plane;
	if ( fe->tool != TOOL_CLIP || !ClipPlane( plane ) ) {
		return;
	}
	idList<studioBrushRef_t> refs;
	CollectEditBrushes( refs );
	for ( int i = 0; i < refs.Num() && i < 64; i++ ) {
		idStudioEntity *ent;
		idStudioBrush *brush = FindBrush( refs[i].uid, refs[i].brush, &ent );
		if ( !brush || !brush->IsValid() ) {
			continue;
		}
		const idVec3 org = OwnerOrigin( ent );
		const idMat3 axis = OwnerAxis( ent );
		const idPlane lp = WorldPlaneToLocal( plane, org, axis );
		if ( !Studio_BrushCrossesPlane( *brush, lp ) ) {
			continue;
		}
		for ( int side = 0; side < 2; side++ ) {
			studioClipPreview_t &cp = fe->clipPreview.Alloc();
			cp.org = org;
			cp.axis = axis;
			cp.kept = ( side == 0 );
			if ( !Studio_ClipBrush( *brush, lp, side != 0, NULL, cp.brush ) ) {
				fe->clipPreview.RemoveIndex( fe->clipPreview.Num() - 1 );
			}
		}
	}
}

/*
====================
ApplyClip

	Keeps the side behind the plane (Tab flips it); split keeps both parts as separate brushes
====================
*/
static void ApplyClip( bool split ) {
	idPlane plane;
	if ( !ClipPlane( plane ) ) {
		fe->Message( true, "place %s clip points first", fe->clipView >= 0 ? "two" : "three" );
		return;
	}
	idList<studioBrushRef_t> refs;
	CollectEditBrushes( refs );
	if ( !refs.Num() ) {
		fe->Message( true, "select the brushes to clip first" );
		return;
	}
	fe->doc.BeginChange( split ? "Split brushes" : "Clip brushes" );
	int changed = 0;
	idList<studioSel_t> newSel;
	for ( int i = 0; i < refs.Num(); i++ ) {
		idStudioEntity *ent;
		idStudioBrush *brush = FindBrush( refs[i].uid, refs[i].brush, &ent );
		if ( !brush ) {
			continue;
		}
		const idPlane lp = WorldPlaneToLocal( plane, OwnerOrigin( ent ), OwnerAxis( ent ) );
		if ( !Studio_BrushCrossesPlane( *brush, lp ) ) {
			continue;
		}
		idStudioBrush back, front;
		const bool haveBack = Studio_ClipBrush( *brush, lp, false, NULL, back );
		const bool haveFront = Studio_ClipBrush( *brush, lp, true, NULL, front );
		if ( !haveBack || !haveFront ) {
			continue;
		}
		fe->doc.Touch( ent );
		ent->data.brushes[ refs[i].brush ] = back;
		if ( split ) {
			const int index = ent->data.brushes.Append( front );
			if ( ent->IsWorld() ) {
				studioSel_t s;
				s.uid = ent->data.uid;
				s.brush = index;
				newSel.Append( s );
			}
		}
		MarkEntityChanged( ent, true );
		changed++;
	}
	fe->doc.EndChange();
	for ( int i = 0; i < newSel.Num(); i++ ) {
		SelectItem( newSel[i].uid, newSel[i].brush, true, false );
	}
	fe->Message( false, "%s %d brush%s", split ? "split" : "clipped", changed, changed == 1 ? "" : "es" );
	ClearClip();
}

/*
===============================================================================

	CSG on world brushes

===============================================================================
*/

/*
====================
SelectedWorldBrushes
====================
*/
static void SelectedWorldBrushes( idList<int> &out ) {
	out.Clear();
	idStudioEntity *world = fe->doc.World();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		if ( world && s.uid == world->data.uid && s.brush >= 0 && s.brush < world->data.brushes.Num() && out.FindIndex( s.brush ) < 0 ) {
			out.Append( s.brush );
		}
	}
}

/*
====================
ReplaceWorldBrushes

	Replaces the world's brush list and selects the given new indices
====================
*/
static void ReplaceWorldBrushes( idStudioEntity *world, const idList<idStudioBrush> &brushes, const idList<int> &select ) {
	world->data.brushes = brushes;
	MarkEntityChanged( world, true );
	fe->faces.Clear();
	fe->comps.Clear();
	ClearSelection();
	for ( int i = 0; i < select.Num(); i++ ) {
		SelectItem( world->data.uid, select[i], true, false );
	}
}

/*
====================
CsgSubtract

	The selected world brushes carve every other world brush they overlap
====================
*/
static void CsgSubtract( void ) {
	idList<int> cutters;
	SelectedWorldBrushes( cutters );
	if ( !cutters.Num() ) {
		fe->Message( true, "select the world brushes to subtract with first" );
		return;
	}
	idStudioEntity *world = fe->doc.World();
	idList<idStudioBrush> result;
	idList<int> select;
	int carved = 0;
	for ( int i = 0; i < world->data.brushes.Num(); i++ ) {
		const idStudioBrush &b = world->data.brushes[i];
		if ( cutters.FindIndex( i ) >= 0 ) {
			select.Append( result.Append( b ) );
			continue;
		}
		idList<idStudioBrush> pieces;
		pieces.Append( b );
		bool touched = false;
		for ( int c = 0; c < cutters.Num(); c++ ) {
			const idStudioBrush &cutter = world->data.brushes[ cutters[c] ];
			idList<idStudioBrush> next;
			for ( int p = 0; p < pieces.Num(); p++ ) {
				idList<idStudioBrush> frags;
				if ( Studio_SubtractBrush( pieces[p], cutter, frags ) ) {
					next.Append( frags );
					touched = true;
				} else {
					next.Append( pieces[p] );
				}
			}
			pieces = next;
		}
		if ( touched ) {
			carved++;
		}
		result.Append( pieces );
	}
	if ( !carved ) {
		fe->Message( false, "the selected brushes don't overlap any other world brush" );
		return;
	}
	fe->doc.BeginChange( "Subtract" );
	fe->doc.Touch( world );
	ReplaceWorldBrushes( world, result, select );
	fe->doc.EndChange();
	fe->Message( false, "carved %d brush%s", carved, carved == 1 ? "" : "es" );
}

/*
====================
CsgHollow

	Each selected world brush becomes walls of grid-size thickness around its old volume
====================
*/
static void CsgHollow( void ) {
	idList<int> sel;
	SelectedWorldBrushes( sel );
	if ( !sel.Num() ) {
		fe->Message( true, "select the world brushes to hollow first" );
		return;
	}
	const float thickness = (float)fe->GridSize();
	idStudioEntity *world = fe->doc.World();
	idList<idStudioBrush> result;
	idList<int> select;
	for ( int i = 0; i < world->data.brushes.Num(); i++ ) {
		if ( sel.FindIndex( i ) < 0 ) {
			result.Append( world->data.brushes[i] );
			continue;
		}
		idList<idStudioBrush> walls;
		Studio_HollowBrush( world->data.brushes[i], thickness, walls );
		if ( !walls.Num() ) {
			select.Append( result.Append( world->data.brushes[i] ) );	// too thin to hollow
			continue;
		}
		for ( int w = 0; w < walls.Num(); w++ ) {
			select.Append( result.Append( walls[w] ) );
		}
	}
	fe->doc.BeginChange( "Hollow" );
	fe->doc.Touch( world );
	ReplaceWorldBrushes( world, result, select );
	fe->doc.EndChange();
}

/*
====================
CsgMerge

	The convex hull of the selected world brushes replaces them
====================
*/
static void CsgMerge( void ) {
	idList<int> sel;
	SelectedWorldBrushes( sel );
	if ( sel.Num() < 2 ) {
		fe->Message( true, "select two or more world brushes to merge" );
		return;
	}
	idStudioEntity *world = fe->doc.World();
	idList<idVec3> pts, all;
	for ( int i = 0; i < sel.Num(); i++ ) {
		Studio_BrushPoints( world->data.brushes[ sel[i] ], pts );
		all.Append( pts );
	}
	idStudioBrush merged;
	if ( !Studio_BrushFromPoints( all, &world->data.brushes[ sel[0] ], NULL, merged ) ) {
		fe->Message( true, "those brushes can't be merged (too many corners or no volume)" );
		return;
	}
	idList<idStudioBrush> result;
	idList<int> select;
	for ( int i = 0; i < world->data.brushes.Num(); i++ ) {
		if ( sel.FindIndex( i ) < 0 ) {
			result.Append( world->data.brushes[i] );
		}
	}
	select.Append( result.Append( merged ) );
	fe->doc.BeginChange( "Merge" );
	fe->doc.Touch( world );
	ReplaceWorldBrushes( world, result, select );
	fe->doc.EndChange();
}

/*
===============================================================================

	Materials on faces and brushes

===============================================================================
*/

/*
====================
ApplyMaterial

	Face mode: the selected faces; otherwise every face of the selected brushes, and patches
====================
*/
static void ApplyMaterial( const char *material ) {
	if ( !material || !material[0] ) {
		return;
	}
	int count = 0;
	fe->doc.BeginChange( "Apply material" );
	if ( fe->editMode == MODE_FACE && fe->faces.Num() ) {
		for ( int i = 0; i < fe->faces.Num(); i++ ) {
			idStudioEntity *ent;
			idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, &ent );
			if ( !brush || fe->faces[i].side >= brush->sides.Num() ) {
				continue;
			}
			fe->doc.Touch( ent );
			brush->sides[ fe->faces[i].side ].material = material;
			MarkEntityChanged( ent, true );
			count++;
		}
	} else {
		idList<studioBrushRef_t> refs;
		CollectEditBrushes( refs );
		for ( int i = 0; i < refs.Num(); i++ ) {
			idStudioEntity *ent;
			idStudioBrush *brush = FindBrush( refs[i].uid, refs[i].brush, &ent );
			if ( !brush ) {
				continue;
			}
			fe->doc.Touch( ent );
			for ( int s = 0; s < brush->sides.Num(); s++ ) {
				brush->sides[s].material = material;
			}
			MarkEntityChanged( ent, true );
			count++;
		}
		for ( int i = 0; i < fe->selection.Num(); i++ ) {
			idStudioEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
			if ( ent && fe->selection[i].brush < 0 && ent->data.patches.Num() ) {
				fe->doc.Touch( ent );
				for ( int p = 0; p < ent->data.patches.Num(); p++ ) {
					ent->data.patches[p].material = material;
				}
				MarkEntityChanged( ent, true );
				count++;
			}
		}
	}
	fe->doc.EndChange();
	if ( !count ) {
		fe->Message( true, "select faces or brushes to apply %s to", material );
	}
}

enum studioFaceOp_t {
	FACEOP_PARAMS,		// set the given texture parameters (only the fields in mask)
	FACEOP_FIT,
	FACEOP_RESET,
	FACEOP_FLIP_S,
	FACEOP_FLIP_T,
	FACEOP_ROTATE,		// by value degrees
	FACEOP_SHIFT_S,		// by value repeats
	FACEOP_SHIFT_T,
	FACEOP_COPY_FIRST	// the first selected face's alignment on the others
};

/*
====================
FaceTextureOp
====================
*/
static void FaceTextureOp( studioFaceOp_t op, const studioTexParams_t &params, int mask, float value, bool mergeable ) {
	if ( !fe->faces.Num() ) {
		return;
	}
	idVec3 firstMat[2];
	{
		idStudioBrush *first = FindBrush( fe->faces[0].uid, fe->faces[0].brush, NULL );
		if ( !first || fe->faces[0].side >= first->sides.Num() ) {
			return;
		}
		firstMat[0] = first->sides[ fe->faces[0].side ].texMat[0];
		firstMat[1] = first->sides[ fe->faces[0].side ].texMat[1];
	}
	static const char *names[] = { "Texture", "Fit texture", "Reset texture", "Flip texture", "Flip texture", "Rotate texture", "Shift texture", "Shift texture", "Copy alignment" };
	fe->doc.BeginChange( names[ op ], mergeable );
	for ( int i = 0; i < fe->faces.Num(); i++ ) {
		idStudioEntity *ent;
		idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, &ent );
		if ( !brush || fe->faces[i].side >= brush->sides.Num() ) {
			continue;
		}
		fe->doc.Touch( ent );
		studioBrushSide_t &side = brush->sides[ fe->faces[i].side ];
		studioTexParams_t p;
		Studio_TexMatToParams( side.texMat, p );
		switch ( op ) {
			case FACEOP_PARAMS:
				if ( mask & 1 ) { p.sizeS = params.sizeS; }
				if ( mask & 2 ) { p.sizeT = params.sizeT; }
				if ( mask & 4 ) { p.rotation = params.rotation; }
				if ( mask & 8 ) { p.offsetS = params.offsetS; }
				if ( mask & 16 ) { p.offsetT = params.offsetT; }
				Studio_ParamsToTexMat( p, side.texMat );
				break;
			case FACEOP_FIT:
				Studio_FitTexture( *brush, fe->faces[i].side, fe->fitRepeat[0], fe->fitRepeat[1], OwnerOrigin( ent ) );
				break;
			case FACEOP_RESET:
				Studio_DefaultTexMat( side.texMat, 128.0f );
				break;
			case FACEOP_FLIP_S:
				side.texMat[0] = -side.texMat[0];
				break;
			case FACEOP_FLIP_T:
				side.texMat[1] = -side.texMat[1];
				break;
			case FACEOP_ROTATE:
				p.rotation += value;
				Studio_ParamsToTexMat( p, side.texMat );
				break;
			case FACEOP_SHIFT_S:
				side.texMat[0].z += value;
				break;
			case FACEOP_SHIFT_T:
				side.texMat[1].z += value;
				break;
			case FACEOP_COPY_FIRST:
				side.texMat[0] = firstMat[0];
				side.texMat[1] = firstMat[1];
				break;
		}
		MarkEntityChanged( ent, true );
	}
	fe->doc.EndChange();
}

/*
====================
DrawFaceInspector
====================
*/
static void DrawFaceInspector( void ) {
	idStudioEntity *ent;
	idStudioBrush *brush = FindBrush( fe->faces[0].uid, fe->faces[0].brush, &ent );
	if ( !brush || fe->faces[0].side >= brush->sides.Num() ) {
		return;
	}
	studioBrushSide_t &side = brush->sides[ fe->faces[0].side ];
	ImGui::Text( "%d face%s selected", fe->faces.Num(), fe->faces.Num() == 1 ? "" : "s" );
	ImGui::TextDisabled( "Values shown are the first face's" );
	ImGui::Separator();

	idStr mat;
	if ( InputTextCommit( "Material##face", side.material, mat ) && mat.Length() ) {
		ApplyMaterial( mat );
	}
	if ( ImGui::Button( "Use browser material" ) ) {
		ApplyMaterial( studio_defaultMaterial.GetString() );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Apply %s (picked in the Materials tab)", studio_defaultMaterial.GetString() );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Pick" ) ) {
		studio_defaultMaterial.SetString( side.material );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Make this face's material the one new brushes and Apply use" );
	}

	ImGui::SeparatorText( "Alignment" );
	studioTexParams_t p;
	Studio_TexMatToParams( side.texMat, p );
	studioTexParams_t edit = p;
	int mask = 0;
	ImGui::PushItemWidth( -90.0f );
	if ( ImGui::DragFloat( "Size S", &edit.sizeS, 1.0f, -4096.0f, 4096.0f, "%.2f" ) ) { mask |= 1; }
	if ( ImGui::DragFloat( "Size T", &edit.sizeT, 1.0f, -4096.0f, 4096.0f, "%.2f" ) ) { mask |= 2; }
	if ( ImGui::DragFloat( "Rotation", &edit.rotation, 0.5f, -360.0f, 360.0f, "%.1f" ) ) { mask |= 4; }
	if ( ImGui::DragFloat( "Offset S", &edit.offsetS, 0.005f, -16.0f, 16.0f, "%.3f" ) ) { mask |= 8; }
	if ( ImGui::DragFloat( "Offset T", &edit.offsetT, 0.005f, -16.0f, 16.0f, "%.3f" ) ) { mask |= 16; }
	ImGui::PopItemWidth();
	if ( mask ) {
		FaceTextureOp( FACEOP_PARAMS, edit, mask, 0.0f, true );
	}
	ImGui::TextDisabled( "Size is world units per repeat; offsets are in repeats" );

	const studioTexParams_t none = p;
	const float shift = 1.0f / 16.0f;
	if ( ImGui::Button( "S -" ) ) { FaceTextureOp( FACEOP_SHIFT_S, none, 0, -shift, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "S +" ) ) { FaceTextureOp( FACEOP_SHIFT_S, none, 0, shift, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "T -" ) ) { FaceTextureOp( FACEOP_SHIFT_T, none, 0, -shift, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "T +" ) ) { FaceTextureOp( FACEOP_SHIFT_T, none, 0, shift, false ); }
	if ( ImGui::Button( "Rotate -90" ) ) { FaceTextureOp( FACEOP_ROTATE, none, 0, -90.0f, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "Rotate +90" ) ) { FaceTextureOp( FACEOP_ROTATE, none, 0, 90.0f, false ); }
	if ( ImGui::Button( "Flip S" ) ) { FaceTextureOp( FACEOP_FLIP_S, none, 0, 0.0f, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "Flip T" ) ) { FaceTextureOp( FACEOP_FLIP_T, none, 0, 0.0f, false ); }
	ImGui::SameLine();
	if ( ImGui::Button( "Reset" ) ) { FaceTextureOp( FACEOP_RESET, none, 0, 0.0f, false ); }

	ImGui::SetNextItemWidth( 110.0f );
	ImGui::InputFloat2( "##fitrepeat", fe->fitRepeat, "%.2f" );
	ImGui::SameLine();
	if ( ImGui::Button( "Fit" ) ) { FaceTextureOp( FACEOP_FIT, none, 0, 0.0f, false ); }
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Stretch the texture to repeat exactly this many times across each face" );
	}
	if ( fe->faces.Num() > 1 && ImGui::Button( "Copy alignment from first face" ) ) {
		FaceTextureOp( FACEOP_COPY_FIRST, none, 0, 0.0f, false );
	}
	if ( fe->faces.Num() > 1 && ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Brush textures are anchored to the world, so faces on one plane (or parallel ones) then line up seamlessly" );
	}
}

/*
===============================================================================

	Material browser

===============================================================================
*/

/*
====================
RefreshMaterialList
====================
*/
static void RefreshMaterialList( void ) {
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	if ( count == fe->materialListCount && fe->materialListFilter == fe->materialFilter && fe->materialListTexturesOnly == fe->texturesOnly ) {
		return;
	}
	fe->materialListCount = count;
	fe->materialListFilter = fe->materialFilter;
	fe->materialListTexturesOnly = fe->texturesOnly;
	fe->materialList.Clear();
	for ( int i = 0; i < count; i++ ) {
		// names only: parsing every material up front would load every image
		const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if ( !decl ) {
			continue;
		}
		const char *name = decl->GetName();
		if ( fe->texturesOnly && idStr::Icmpn( name, "textures/", 9 ) ) {
			continue;
		}
		if ( fe->materialFilter[0] && idStr::FindText( name, fe->materialFilter, false ) < 0 ) {
			continue;
		}
		fe->materialList.Append( i );
	}
}

/*
====================
MaterialThumbnail

	The material's editor image, loaded on demand (only for thumbnails that are on screen)
====================
*/
static idImage *MaterialThumbnail( int declIndex ) {
	const idMaterial *mat = static_cast<const idMaterial *>( declManager->DeclByIndex( DECL_MATERIAL, declIndex, true ) );
	if ( !mat ) {
		return NULL;
	}
	idImage *img = mat->GetEditorImage();
	if ( !img || img->type != TT_2D ) {
		return NULL;
	}
	if ( img->texnum == idImage::TEXTURE_NOT_LOADED ) {
		img->Bind();
	}
	return img->texnum == idImage::TEXTURE_NOT_LOADED ? NULL : img;
}

/*
====================
DrawMaterials
====================
*/
static void DrawMaterials( void ) {
	ImGui::SetNextItemWidth( 260.0f );
	ImGui::InputTextWithHint( "##matfilter", "Filter materials", fe->materialFilter, sizeof( fe->materialFilter ) );
	ImGui::SameLine();
	ImGui::Checkbox( "textures/ only", &fe->texturesOnly );
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 120.0f );
	ImGui::SliderFloat( "##thumb", &fe->thumbSize, 32.0f, 192.0f, "size %.0f" );
	ImGui::SameLine();
	if ( ImGui::Button( "Apply to selection" ) ) {
		ApplyMaterial( studio_defaultMaterial.GetString() );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Edit" ) ) {
		StudioMaterialEditor_Open( studio_defaultMaterial.GetString() );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Opens the picked material in the Material Editor (or right-click a material)" );
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Material Editor" ) ) {
		StudioMaterialEditor_Open( NULL );
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "%s", studio_defaultMaterial.GetString() );

	RefreshMaterialList();
	ImGui::BeginChild( "##matgrid", ImVec2( 0, 0 ), ImGuiChildFlags_None );
	const float cell = fe->thumbSize + 8.0f;
	const int cols = Max( 1, (int)( ImGui::GetContentRegionAvail().x / cell ) );
	const int rows = ( fe->materialList.Num() + cols - 1 ) / cols;
	const char *current = studio_defaultMaterial.GetString();
	ImGuiListClipper clipper;
	clipper.Begin( rows, cell );
	while ( clipper.Step() ) {
		for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
			for ( int c = 0; c < cols; c++ ) {
				const int item = row * cols + c;
				if ( item >= fe->materialList.Num() ) {
					break;
				}
				if ( c ) {
					ImGui::SameLine();
				}
				const int declIndex = fe->materialList[ item ];
				const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, declIndex, false );
				const char *name = decl ? decl->GetName() : "";
				ImGui::PushID( item );
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				ImGui::InvisibleButton( "##mat", ImVec2( fe->thumbSize, fe->thumbSize ) );
				const bool hovered = ImGui::IsItemHovered();
				if ( ImGui::IsItemClicked() ) {
					studio_defaultMaterial.SetString( name );
				}
				if ( hovered && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					ApplyMaterial( name );
				}
				if ( hovered ) {
					ImGui::SetTooltip( "%s\nClick to pick, double-click to apply to the selection", name );
				}
				// right-click opens the material in the editor
				if ( ImGui::BeginPopupContextItem( "##matmenu" ) ) {
					if ( ImGui::MenuItem( "Edit in Material Editor" ) ) {
						StudioMaterialEditor_Open( name );
					}
					if ( ImGui::MenuItem( "Apply to selection" ) ) {
						ApplyMaterial( name );
					}
					ImGui::EndPopup();
				}
				ImDrawList *dl = ImGui::GetWindowDrawList();
				const ImVec2 end = pos + ImVec2( fe->thumbSize, fe->thumbSize );
				if ( ImGui::IsItemVisible() ) {
					idImage *img = MaterialThumbnail( declIndex );
					if ( img ) {
						dl->AddImage( ImTextureRef( (ImTextureID)img->texnum ), pos, end );
					} else {
						dl->AddRectFilled( pos, end, IM_COL32( 60, 60, 66, 255 ) );
					}
					// the last part of the name, so similar materials can be told apart
					const char *shortName = name;
					for ( const char *s = name; *s; s++ ) {
						if ( *s == '/' && s[1] ) {
							shortName = s + 1;
						}
					}
					dl->AddRectFilled( ImVec2( pos.x, end.y - 16.0f ), end, IM_COL32( 0, 0, 0, 170 ) );
					dl->PushClipRect( pos, end, true );
					dl->AddText( ImVec2( pos.x + 3.0f, end.y - 15.0f ), IM_COL32( 230, 230, 230, 255 ), shortName );
					dl->PopClipRect();
				}
				if ( !idStr::Icmp( name, current ) ) {
					dl->AddRect( pos, end, COLOR_SELECTED, 0.0f, 0, 3.0f );
				} else if ( hovered ) {
					dl->AddRect( pos, end, COLOR_HOVER, 0.0f, 0, 1.0f );
				}
				ImGui::PopID();
			}
		}
	}
	clipper.End();
	if ( !fe->materialList.Num() ) {
		ImGui::TextDisabled( "No materials match" );
	}
	ImGui::EndChild();
}

/*
===============================================================================

	Brush tool overlays, the same for the 3D view (view -1) and the grid views

===============================================================================
*/

/*
====================
DrawBrushToolOverlay
====================
*/
static void DrawBrushToolOverlay( int view, const studioRect_t &r, ImDrawList *dl ) {
	DrawPaintOverlay( view, dl );	// stage 4 brush circle
	// selected faces: tinted and outlined
	if ( fe->editMode == MODE_FACE ) {
		const ImDrawListFlags oldFlags = dl->Flags;
		dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;	// the fill is convex but its winding depends on the view
		for ( int i = 0; i < fe->faces.Num(); i++ ) {
			idStudioEntity *ent;
			idStudioBrush *brush = FindBrush( fe->faces[i].uid, fe->faces[i].brush, &ent );
			if ( !brush || fe->faces[i].side >= brush->windings.Num() ) {
				continue;
			}
			const idWinding &w = brush->windings[ fe->faces[i].side ];
			const idVec3 org = OwnerOrigin( ent );
			const idMat3 axis = OwnerAxis( ent );
			ImVec2 pts[64];
			int n = 0;
			bool ok = w.GetNumPoints() <= 64;
			for ( int k = 0; k < w.GetNumPoints() && ok; k++ ) {
				ok = ViewProject( view, r, org + w[k].ToVec3() * axis, pts[n++] );
			}
			if ( ok && n >= 3 ) {
				dl->AddConvexPolyFilled( pts, n, IM_COL32( 255, 150, 40, 70 ) );
			}
			for ( int k = 0; k < w.GetNumPoints(); k++ ) {
				ViewLine( view, r, dl, org + w[k].ToVec3() * axis, org + w[ ( k + 1 ) % w.GetNumPoints() ].ToVec3() * axis, COLOR_SELECTED, 2.0f );
			}
		}
		dl->Flags = oldFlags;
	}

	// vertex / edge handles of the brushes being edited
	if ( fe->editMode == MODE_VERTEX || fe->editMode == MODE_EDGE ) {
		idList<studioCompSel_t> handles;
		idList<idVec3> worldPts;
		CollectHandles( fe->editMode == MODE_EDGE, handles, worldPts );
		for ( int i = 0; i < handles.Num(); i++ ) {
			const bool sel = IsCompSelected( handles[i] );
			if ( handles[i].edge ) {
				ViewLine( view, r, dl, worldPts[ i * 2 ], worldPts[ i * 2 + 1 ], sel ? COLOR_SELECTED : IM_COL32( 120, 200, 255, 200 ), sel ? 3.0f : 1.5f );
				ImVec2 m;
				if ( ViewProject( view, r, ( worldPts[ i * 2 ] + worldPts[ i * 2 + 1 ] ) * 0.5f, m ) ) {
					dl->AddCircleFilled( m, sel ? 4.0f : 3.0f, sel ? COLOR_SELECTED : IM_COL32( 120, 200, 255, 255 ), 8 );
				}
			} else {
				ImVec2 s;
				if ( ViewProject( view, r, worldPts[ i * 2 ], s ) ) {
					const float h = sel ? 4.5f : 3.5f;
					dl->AddRectFilled( s - ImVec2( h, h ), s + ImVec2( h, h ), sel ? COLOR_SELECTED : IM_COL32( 120, 200, 255, 255 ) );
					dl->AddRect( s - ImVec2( h, h ), s + ImVec2( h, h ), IM_COL32( 0, 0, 0, 255 ) );
				}
			}
		}
	}

	// the brush being drawn
	if ( fe->drawing ) {
		idBounds b;
		if ( DrawBounds( b ) ) {
			if ( view < 0 ) {
				Box3D( dl, b, vec3_origin, mat3_identity, IM_COL32( 120, 255, 140, 255 ), 2.0f );
			} else {
				int ax, ay, dz;
				OrthoAxes( fe->ortho[ view ].type, ax, ay, dz );
				const ImVec2 a = OrthoToScreen( fe->ortho[ view ], r, b[0] );
				const ImVec2 c = OrthoToScreen( fe->ortho[ view ], r, b[1] );
				dl->AddRect( ImVec2( Min( a.x, c.x ), Min( a.y, c.y ) ), ImVec2( Max( a.x, c.x ), Max( a.y, c.y ) ), IM_COL32( 120, 255, 140, 255 ), 0.0f, 0, 2.0f );
				const idVec3 size = b[1] - b[0];
				dl->AddText( ImVec2( Max( a.x, c.x ) + 4.0f, Min( a.y, c.y ) ), IM_COL32( 120, 255, 140, 255 ), va( "%.0f x %.0f", size[ax], size[ay] ) );
			}
		}
	}

	// clip points, the plane and what each side keeps
	if ( fe->tool == TOOL_CLIP ) {
		UpdateClipPreview();
		for ( int i = 0; i < fe->clipPreview.Num(); i++ ) {
			const studioClipPreview_t &cp = fe->clipPreview[i];
			ViewBrushOutline( view, r, dl, cp.brush, cp.org, cp.axis, cp.kept ? IM_COL32( 120, 255, 140, 255 ) : IM_COL32( 255, 90, 90, 140 ), cp.kept ? 2.0f : 1.0f );
		}
		for ( int i = 0; i < fe->clipPoints.Num(); i++ ) {
			ImVec2 s;
			if ( ( view < 0 || fe->clipView < 0 || view == fe->clipView ) && ViewProject( view, r, fe->clipPoints[i], s ) ) {
				dl->AddCircleFilled( s, 5.0f, IM_COL32( 255, 255, 255, 255 ), 12 );
				dl->AddText( s + ImVec2( 7, -7 ), IM_COL32( 255, 255, 255, 255 ), va( "%d", i + 1 ) );
			}
		}
		if ( view >= 0 && view == fe->clipView && fe->clipPoints.Num() == 2 ) {
			// the plane seen edge-on: a line through both points across the view
			const ImVec2 a = OrthoToScreen( fe->ortho[ view ], r, fe->clipPoints[0] );
			const ImVec2 b = OrthoToScreen( fe->ortho[ view ], r, fe->clipPoints[1] );
			ImVec2 d = b - a;
			const float len = idMath::Sqrt( d.x * d.x + d.y * d.y );
			if ( len > 0.5f ) {
				d = d * ( 4096.0f / len );
				dl->AddLine( a - d, a + d, IM_COL32( 255, 255, 255, 120 ) );
			}
		}
	}
}

/*
===============================================================================

	Stage 4: blend layer painting, gore splats and liquid ripples

	Painting writes the weights of blend materials (materials with blendLayer keywords) into the
	map's paint volume (idStudioPaint, StudioPaint.cpp); the renderer draws them with r_blendLayers 1.
	The FX tool previews what the game adds at run time: blood splats projected like the game's
	decals, and splashes in the liquid ripple field of the remaster liquids.

===============================================================================
*/

static idCVar studio_paintCell( "studio_paintCell", "16", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_FLOAT,
	"Studio editor: size of a paint cell in world units (smaller = finer painting and more memory; it grows for big maps)", 4.0f, 128.0f );

static const char *paintChannelNames[ PAINT_CHANNEL_COUNT ] = { "Layer 1", "Layer 2", "Layer 3", "Wetness", "Base (remove layers)" };

enum studioFxMode_t {
	FX_GORE,
	FX_LIQUID,
	FX_COUNT
};

static const char *fxModeNames[ FX_COUNT ] = { "Blood splat", "Liquid splash" };

/*
====================
PushPaintAll

	The renderer's copy of the painting follows the document's
====================
*/
static void PushPaintAll( void ) {
	R_BlendLayers_SetVolume( fe->paint.HasVolume() ? &fe->paint.vol : NULL );
}

/*
====================
PushPaintBox
====================
*/
static void PushPaintBox( const int mins[3], const int maxs[3] ) {
	R_BlendLayers_UpdateVolume( fe->paint.vol, mins, maxs );
}

/*
====================
PaintableBounds

	World bounds of everything with geometry: the area a new paint volume covers
====================
*/
static idBounds PaintableBounds( void ) {
	idBounds b;
	b.Clear();
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		const idStudioEntity *ent = fe->doc.entities[i];
		if ( !ent->data.brushes.Num() && !ent->data.patches.Num() ) {
			continue;
		}
		const idBounds eb = ent->WorldBounds();
		if ( !eb.IsCleared() ) {
			b.AddBounds( eb );
		}
	}
	if ( !b.IsCleared() ) {
		b.ExpandSelf( 32.0f );
	}
	return b;
}

/*
====================
SurfaceHit

	Nearest surface under a world ray: brush faces with their normal, models and patches (through the
	renderer's trace) facing the ray.
====================
*/
static bool SurfaceHit( const idVec3 &start, const idVec3 &dir, idVec3 &point, idVec3 &normal, idStudioEntity **entity ) {
	bool found = false;
	float best = idMath::INFINITY;
	studioFaceSel_t face;
	idVec3 fp, fn;
	if ( PickFace( start, dir, face, fp, fn ) ) {
		best = ( fp - start ) * dir;
		point = fp;
		normal = fn;
		*entity = fe->doc.FindByUid( face.uid );
		found = true;
	}
	float fraction;
	const float maxDist = 65536.0f;
	idStudioEntity *m = fe->scene.TraceModels( fe->doc, start, start + dir * maxDist, fraction );
	// the face wins ties: it has a real normal
	if ( m && fraction * maxDist < best - 0.5f ) {
		point = start + dir * ( fraction * maxDist );
		normal = -dir;
		*entity = m;
		found = true;
	}
	return found;
}

/*
====================
PaintChannelErases
====================
*/
static bool PaintChannelErases( void ) {
	return fe->paintErase != ImGui::GetIO().KeyCtrl;
}

/*
====================
PaintDab
====================
*/
static void PaintDab( const idVec3 &p ) {
	int mins[3], maxs[3];
	if ( fe->paint.Dab( p, fe->paintRadius, fe->paintStrength, fe->paintHardness, (studioPaintChannel_t)fe->paintChannel,
			PaintChannelErases(), mins, maxs ) ) {
		PushPaintBox( mins, maxs );
	} else if ( !fe->paintMissWarned ) {
		fe->paintMissWarned = true;
		fe->Message( true, "the brush is outside the paint area: use Paint > Fit paint area to the map" );
	}
}

/*
====================
EnsurePaintVolume

	Makes the paint area on the first stroke, so painting just works on a new map
====================
*/
static bool EnsurePaintVolume( void ) {
	if ( fe->paint.HasVolume() ) {
		return true;
	}
	fe->paint.Create( PaintableBounds(), studio_paintCell.GetFloat() );
	if ( !fe->paint.HasVolume() ) {
		fe->Message( true, "nothing to paint: the map has no brushes or patches yet" );
		return false;
	}
	PushPaintAll();
	fe->Message( false, "paint area created: %d x %d x %d cells of %.0f units", fe->paint.vol.size[0],
		fe->paint.vol.size[1], fe->paint.vol.size[2], fe->paint.CellSize() );
	return true;
}

/*
====================
FitPaintArea
====================
*/
static void FitPaintArea( void ) {
	const idBounds area = PaintableBounds();
	if ( area.IsCleared() ) {
		fe->Message( true, "nothing to paint: the map has no brushes or patches yet" );
		return;
	}
	if ( fe->paint.HasVolume() ) {
		fe->paint.PushUndo();
	}
	fe->paint.Fit( area, studio_paintCell.GetFloat() );
	PushPaintAll();
	fe->Message( false, "paint area: %d x %d x %d cells of %.0f units", fe->paint.vol.size[0],
		fe->paint.vol.size[1], fe->paint.vol.size[2], fe->paint.CellSize() );
}

/*
====================
ClearPainting
====================
*/
static void ClearPainting( void ) {
	if ( !fe->paint.HasVolume() ) {
		return;
	}
	fe->paint.PushUndo();
	fe->paint.Clear();
	fe->paint.modified = true;
	PushPaintAll();
	fe->Message( false, "painting cleared (saving the map removes its .blendpaint file)" );
}

/*
====================
PaintUndo
====================
*/
static void PaintUndo( bool redo ) {
	if ( redo ? fe->paint.Redo() : fe->paint.Undo() ) {
		PushPaintAll();
	}
}

/*
====================
PaintToolPress
====================
*/
static bool PaintToolPress( int view, const ImVec2 &mouse ) {
	if ( view != -1 ) {
		return false;	// paints on surfaces in the 3D view; the grid views keep selecting
	}
	idVec3 rs, rd, p, n;
	idStudioEntity *ent = NULL;
	MouseRay( mouse, rs, rd );
	if ( !SurfaceHit( rs, rd, p, n, &ent ) || !EnsurePaintVolume() ) {
		return true;
	}
	fe->paint.PushUndo();
	fe->painting = true;
	fe->paintMissWarned = false;
	fe->paintLastDab = p;
	PaintDab( p );
	return true;
}

/*
====================
PaintToolUpdate

	Keeps the brush circle on the surface under the mouse and lays dabs along a stroke
====================
*/
static void PaintToolUpdate( int view, const studioRect_t &r, const ImVec2 &mouse ) {
	if ( view != -1 ) {
		return;
	}
	fe->paintHoverValid = false;
	if ( r.Contains( mouse ) && !fe->flying && !fe->orbiting ) {
		idVec3 rs, rd;
		idStudioEntity *ent = NULL;
		MouseRay( mouse, rs, rd );
		fe->paintHoverValid = SurfaceHit( rs, rd, fe->paintHover, fe->paintHoverNormal, &ent );
	}
	if ( !fe->painting ) {
		return;
	}
	if ( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
		fe->painting = false;
		return;
	}
	// dabs a quarter of the brush apart: even coverage at any mouse speed
	if ( fe->paintHoverValid && ( fe->paintHover - fe->paintLastDab ).LengthFast() >= Max( fe->paintRadius * 0.25f, 1.0f ) ) {
		PaintDab( fe->paintHover );
		fe->paintLastDab = fe->paintHover;
	}
}

/*
====================
DrawSurfaceCircle
====================
*/
static void DrawSurfaceCircle( ImDrawList *dl, const idVec3 &center, const idVec3 &normal, float radius, ImU32 color, float thickness ) {
	idVec3 a, b;
	normal.NormalVectors( a, b );
	ImVec2 pts[48];
	int n = 0;
	for ( int i = 0; i < 48; i++ ) {
		float s, c;
		idMath::SinCos( i * idMath::TWO_PI / 48.0f, s, c );
		if ( !Project( center + ( a * c + b * s ) * radius + normal * 0.5f, pts[n] ) ) {
			return;
		}
		n++;
	}
	dl->AddPolyline( pts, n, color, ImDrawFlags_Closed, thickness );
}

/*
====================
DrawPaintOverlay
====================
*/
static void DrawPaintOverlay( int view, ImDrawList *dl ) {
	if ( view != -1 || !fe->paintHoverValid ) {
		return;
	}
	if ( fe->tool == TOOL_PAINT ) {
		static const ImU32 colors[ PAINT_CHANNEL_COUNT ] = {
			IM_COL32( 255, 90, 90, 255 ), IM_COL32( 90, 255, 90, 255 ), IM_COL32( 110, 140, 255, 255 ),
			IM_COL32( 90, 230, 255, 255 ), IM_COL32( 230, 230, 230, 255 ) };
		const ImU32 color = PaintChannelErases() ? IM_COL32( 255, 200, 60, 255 ) : colors[ fe->paintChannel ];
		DrawSurfaceCircle( dl, fe->paintHover, fe->paintHoverNormal, fe->paintRadius, color, 2.0f );
		if ( fe->paintHardness > 0.02f ) {
			DrawSurfaceCircle( dl, fe->paintHover, fe->paintHoverNormal, fe->paintRadius * fe->paintHardness, color & 0x80FFFFFF, 1.0f );
		}
	} else if ( fe->tool == TOOL_FX ) {
		const float radius = ( fe->fxMode == FX_GORE ) ? fe->goreSize * 0.5f : fe->splashRadius;
		DrawSurfaceCircle( dl, fe->paintHover, fe->paintHoverNormal, radius,
			fe->fxMode == FX_GORE ? IM_COL32( 200, 30, 30, 255 ) : IM_COL32( 80, 180, 255, 255 ), 2.0f );
	}
}

/*
====================
RefreshGoreMaterials

	Blood decal materials of the game (the gore system picks from the same ones)
====================
*/
static void RefreshGoreMaterials( void ) {
	if ( fe->goreMaterials.Num() ) {
		return;
	}
	const int count = declManager->GetNumDecls( DECL_MATERIAL );
	for ( int i = 0; i < count; i++ ) {
		const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if ( !decl ) {
			continue;
		}
		idStr name = decl->GetName();
		name.ToLower();
		if ( name.Find( "decal" ) >= 0 && ( name.Find( "blood" ) >= 0 || name.Find( "splat" ) >= 0 || name.Find( "gore" ) >= 0 ) ) {
			fe->goreMaterials.Append( decl->GetName() );
		}
	}
	fe->goreMaterials.Sort();
	if ( fe->goreMaterials.Num() && fe->goreMaterials.FindIndex( fe->goreMaterial ) < 0 ) {
		fe->goreMaterial = fe->goreMaterials[0];
	}
}

/*
====================
ProjectSplat

	idGameLocal::ProjectDecal() on one render entity of the editor's world: a randomly turned square
	projected along dir (into the surface).
====================
*/
static void ProjectSplat( idStudioEntity *ent, const idVec3 &origin, const idVec3 &dir, float size, const idMaterial *material ) {
	static const idVec3 corners[4] = {
		idVec3( 1.0f, 1.0f, 0.0f ), idVec3( -1.0f, 1.0f, 0.0f ), idVec3( -1.0f, -1.0f, 0.0f ), idVec3( 1.0f, -1.0f, 0.0f ) };
	static const idVec2 st[4] = { idVec2( 1, 1 ), idVec2( 0, 1 ), idVec2( 0, 0 ), idVec2( 1, 0 ) };
	idMat3 axis, tmp;
	float s, c;
	idMath::SinCos16( fe->fxRandom.RandomFloat() * idMath::TWO_PI, s, c );
	axis[2] = dir;
	axis[2].Normalize();
	axis[2].NormalVectors( tmp[0], tmp[1] );
	axis[0] = tmp[0] * c + tmp[1] * -s;
	axis[1] = tmp[0] * -s + tmp[1] * -c;
	const float depth = size;
	const idVec3 windingOrigin = origin + depth * axis[2];
	const idVec3 projectionOrigin = origin - depth * axis[2];
	idFixedWinding winding;
	for ( int i = 0; i < 4; i++ ) {
		winding += idVec5( windingOrigin + ( axis * corners[i] ) * ( size * 0.5f ), st[i] );
	}
	fe->scene.world->ProjectDecal( ent->renderEntity, winding, projectionOrigin, true, depth * 0.5f, material, com_frameTime );
}

/*
====================
FxToolPress
====================
*/
static bool FxToolPress( int view, const ImVec2 &mouse ) {
	if ( view != -1 ) {
		return false;
	}
	idVec3 rs, rd, p, n;
	idStudioEntity *ent = NULL;
	MouseRay( mouse, rs, rd );
	if ( !SurfaceHit( rs, rd, p, n, &ent ) ) {
		return true;
	}
	if ( fe->fxMode == FX_GORE ) {
		const idMaterial *material = fe->goreMaterial.Length() ? declManager->FindMaterial( fe->goreMaterial, false ) : NULL;
		if ( !material ) {
			fe->Message( true, "pick a blood decal material first" );
			return true;
		}
		if ( ent && ent->renderEntity >= 0 ) {
			ProjectSplat( ent, p, -n, fe->goreSize * ( 0.75f + 0.5f * fe->fxRandom.RandomFloat() ), material );
		}
	} else {
		if ( !fe->liquidPreview ) {
			fe->liquidPreview = true;
			fe->Message( false, "liquid preview on: liquids with the remaster's ripple overlay react to clicks" );
		}
		R_LiquidRipples_Splash( p, fe->splashRadius, fe->splashStrength );
	}
	return true;
}

/*
====================
ClearSplats
====================
*/
static void ClearSplats( void ) {
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		if ( fe->doc.entities[i]->renderEntity >= 0 ) {
			fe->scene.world->RemoveDecals( fe->doc.entities[i]->renderEntity );
		}
	}
}

/*
====================
CreateBlendMaterial

	Writes textures/studio/<name> to materials/studio_blend.mtr: the base material's own definition with
	the picked layers added, so it renders exactly like the base until something is painted.
====================
*/
static bool CreateBlendMaterial( void ) {
	idStr shortName = fe->blendName;
	shortName.StripLeading( ' ' );
	shortName.StripTrailing( ' ' );
	shortName.ToLower();
	shortName.Replace( " ", "_" );
	shortName.BackSlashesToSlashes();
	if ( !shortName.Length() ) {
		fe->Message( true, "give the blend material a name" );
		return false;
	}
	const idStr name = idStr( "textures/studio/" ) + shortName;
	const idMaterial *base = fe->blendSlots[0].Length() ? declManager->FindMaterial( fe->blendSlots[0], false ) : NULL;
	if ( !base || base->GetState() == DS_DEFAULTED ) {
		fe->Message( true, "pick the base material first (Materials tab, then \"Use picked\")" );
		return false;
	}
	if ( base->GetNumBlendLayers() ) {
		fe->Message( true, "%s already is a blend material: pick a plain one as the base", base->GetName() );
		return false;
	}
	const idMaterial *existing = declManager->FindMaterial( name, false );
	if ( existing && existing->GetState() != DS_DEFAULTED && idStr::Icmp( existing->GetFileName(), "materials/studio_blend.mtr" ) != 0 ) {
		fe->Message( true, "%s is already defined in %s", name.c_str(), existing->GetFileName() );
		return false;
	}

	idStr layers;
	int numLayers = 0;
	for ( int i = 1; i <= idMaterial::MAX_BLEND_LAYERS; i++ ) {
		if ( !fe->blendSlots[i].Length() ) {
			continue;
		}
		const idMaterial *layer = declManager->FindMaterial( fe->blendSlots[i], false );
		if ( !layer || layer->GetState() == DS_DEFAULTED || layer == base || layer->GetNumBlendLayers() ) {
			fe->Message( true, "layer %d (%s) is missing, the base itself or a blend material", i, fe->blendSlots[i].c_str() );
			return false;
		}
		layers += va( "\tblendLayer %s %g\n", layer->GetName(), fe->blendScales[i] );
		numLayers++;
	}
	if ( !numLayers ) {
		fe->Message( true, "pick at least one layer" );
		return false;
	}

	// the body of the base material's definition, between its outer braces
	const int length = base->GetTextLength();
	char *text = (char *)Mem_Alloc( length + 1 );
	base->GetText( text );
	const idStr source = text;
	Mem_Free( text );
	const int open = source.Find( '{' );
	const int close = source.Last( '}' );
	if ( open < 0 || close <= open ) {
		fe->Message( true, "couldn't read the definition of %s", base->GetName() );
		return false;
	}
	const idStr body = source.Mid( open + 1, close - open - 1 );

	idStr def = name;
	def += "\n{\n";
	def += va( "\t// made in the Studio editor: %s with painted layers (r_blendLayers 1 shows them)\n", base->GetName() );
	def += layers;
	def += va( "\tblendContrast %g\n", fe->blendContrast );
	def += body;
	def += "\n}\n";

	idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, name, "materials/studio_blend.mtr" );
	decl->SetText( def );
	if ( !decl->ReplaceSourceFileText() ) {
		fe->Message( true, "couldn't write materials/studio_blend.mtr" );
		return false;
	}
	decl->Invalidate();	// parse the new text on its next use
	declManager->FindMaterial( name );
	fe->materialListCount = -1;	// the material browser picks the new one up
	studio_defaultMaterial.SetString( name );
	fe->Message( false, "created %s with %d layers in materials/studio_blend.mtr", name.c_str(), numLayers );
	return true;
}

/*
====================
BlendSlot
====================
*/
static void BlendSlot( int index, const char *label ) {
	ImGui::PushID( index );
	if ( ImGui::Button( "Use picked" ) ) {
		fe->blendSlots[index] = studio_defaultMaterial.GetString();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "The material picked in the Materials tab (%s)", studio_defaultMaterial.GetString() );
	}
	ImGui::SameLine();
	if ( index > 0 ) {
		if ( ImGui::SmallButton( "x" ) ) {
			fe->blendSlots[index].Clear();
		}
		ImGui::SameLine();
	}
	ImGui::Text( "%s:", label );
	ImGui::SameLine();
	if ( fe->blendSlots[index].Length() ) {
		ImGui::TextUnformatted( fe->blendSlots[index].c_str() );
	} else {
		ImGui::TextDisabled( "(none)" );
	}
	if ( index > 0 && fe->blendSlots[index].Length() ) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 70.0f );
		ImGui::DragFloat( "##scale", &fe->blendScales[index], 0.01f, 0.05f, 16.0f, "x%.2f" );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Texture scale of the layer (2 = repeats twice as often)" );
		}
	}
	ImGui::PopID();
}

/*
====================
DrawPaintPanel

	The bottom panel's Paint tab: the paint area, what the picked material blends, and new blend materials
====================
*/
static void DrawPaintPanel( void ) {
	if ( ImGui::BeginTable( "##paint", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable ) ) {
		ImGui::TableNextColumn();
		ImGui::SeparatorText( "Paint area" );
		bool show = r_blendLayers.GetBool();
		if ( ImGui::Checkbox( "Show painted layers (r_blendLayers)", &show ) ) {
			r_blendLayers.SetBool( show );
		}
		if ( fe->paint.HasVolume() ) {
			ImGui::Text( "%d x %d x %d cells of %.0f units", fe->paint.vol.size[0], fe->paint.vol.size[1],
				fe->paint.vol.size[2], fe->paint.CellSize() );
		} else {
			ImGui::TextDisabled( "nothing painted yet (the first stroke creates it)" );
		}
		float cell = studio_paintCell.GetFloat();
		ImGui::SetNextItemWidth( 120.0f );
		if ( ImGui::SliderFloat( "cell size", &cell, 4.0f, 128.0f, "%.0f units" ) ) {
			studio_paintCell.SetFloat( cell );
		}
		if ( ImGui::Button( "Fit area to the map" ) ) {
			FitPaintArea();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Clear painting" ) ) {
			ClearPainting();
		}
		ImGui::BeginDisabled( !fe->paint.HasVolume() );
		if ( ImGui::Button( va( "Fill with %s", paintChannelNames[ fe->paintChannel ] ) ) ) {
			fe->paint.PushUndo();
			fe->paint.Fill( (studioPaintChannel_t)fe->paintChannel, fe->paintErase );
			PushPaintAll();
		}
		ImGui::EndDisabled();
		ImGui::BeginDisabled( !fe->paint.CanUndo() );
		if ( ImGui::Button( "Undo stroke" ) ) {
			PaintUndo( false );
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled( !fe->paint.CanRedo() );
		if ( ImGui::Button( "Redo stroke" ) ) {
			PaintUndo( true );
		}
		ImGui::EndDisabled();

		ImGui::TableNextColumn();
		ImGui::SeparatorText( "Picked material" );
		const idMaterial *picked = declManager->FindMaterial( studio_defaultMaterial.GetString(), false );
		ImGui::TextUnformatted( studio_defaultMaterial.GetString() );
		if ( picked && picked->GetNumBlendLayers() ) {
			ImGui::Text( "blend material, contrast %.2f:", picked->GetBlendContrast() );
			for ( int i = 0; i < picked->GetNumBlendLayers(); i++ ) {
				const bool ok = picked->GetBlendLayer( i ) != NULL;
				ImGui::TextColored( ok ? ImVec4( 1, 1, 1, 1 ) : ImVec4( 1, 0.4f, 0.4f, 1 ), "  %s %s x%.2f%s", paintChannelNames[i],
					picked->GetBlendLayerName( i ), picked->GetBlendLayerScale( i ), ok ? "" : "  (missing)" );
			}
		} else {
			ImGui::TextDisabled( "not a blend material: painting doesn't show on it" );
		}
		ImGui::TextWrapped( "Paint shows only on faces with a blend material. Wetness shows on every blend material." );

		ImGui::TableNextColumn();
		ImGui::SeparatorText( "New blend material" );
		BlendSlot( 0, "Base" );
		BlendSlot( 1, "Layer 1" );
		BlendSlot( 2, "Layer 2" );
		BlendSlot( 3, "Layer 3" );
		ImGui::SetNextItemWidth( 160.0f );
		ImGui::InputTextWithHint( "##blendname", "name", fe->blendName, sizeof( fe->blendName ) );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 100.0f );
		ImGui::SliderFloat( "contrast", &fe->blendContrast, 0.0f, 8.0f, "%.1f" );
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "How much the layers' bright parts lead the blend (0 = plain cross fade)" );
		}
		if ( ImGui::Button( "Create" ) ) {
			CreateBlendMaterial();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Create and apply to selection" ) && CreateBlendMaterial() ) {
			ApplyMaterial( studio_defaultMaterial.GetString() );
		}
		ImGui::EndTable();
	}
}

/*
====================
DrawPaintToolbar
====================
*/
static void DrawPaintToolbar( void ) {
	if ( fe->tool == TOOL_PAINT ) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 150 );
		if ( ImGui::BeginCombo( "##channel", paintChannelNames[ fe->paintChannel ] ) ) {
			for ( int i = 0; i < PAINT_CHANNEL_COUNT; i++ ) {
				if ( ImGui::Selectable( paintChannelNames[i], i == fe->paintChannel ) ) {
					fe->paintChannel = i;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 90 );
		ImGui::SliderFloat( "##radius", &fe->paintRadius, 4.0f, 512.0f, "radius %.0f", ImGuiSliderFlags_Logarithmic );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 90 );
		ImGui::SliderFloat( "##strength", &fe->paintStrength, 0.01f, 1.0f, "strength %.2f" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 90 );
		ImGui::SliderFloat( "##hardness", &fe->paintHardness, 0.0f, 0.95f, "hardness %.2f" );
		ImGui::SameLine();
		ImGui::Checkbox( "Erase (Ctrl)", &fe->paintErase );
		if ( !r_blendLayers.GetBool() ) {
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Show layers" ) ) {
				r_blendLayers.SetBool( true );
			}
			if ( ImGui::IsItemHovered() ) {
				ImGui::SetTooltip( "r_blendLayers is 0, so painted layers aren't drawn. Turn it on?" );
			}
		}
	} else if ( fe->tool == TOOL_FX ) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 120 );
		if ( ImGui::BeginCombo( "##fx", fxModeNames[ fe->fxMode ] ) ) {
			for ( int i = 0; i < FX_COUNT; i++ ) {
				if ( ImGui::Selectable( fxModeNames[i], i == fe->fxMode ) ) {
					fe->fxMode = i;
				}
			}
			ImGui::EndCombo();
		}
		if ( fe->fxMode == FX_GORE ) {
			RefreshGoreMaterials();
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 220 );
			if ( ImGui::BeginCombo( "##gore", fe->goreMaterial.Length() ? fe->goreMaterial.c_str() : "(no blood decals found)" ) ) {
				for ( int i = 0; i < fe->goreMaterials.Num(); i++ ) {
					if ( ImGui::Selectable( fe->goreMaterials[i], fe->goreMaterials[i] == fe->goreMaterial ) ) {
						fe->goreMaterial = fe->goreMaterials[i];
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 90 );
			ImGui::SliderFloat( "##goresize", &fe->goreSize, 8.0f, 256.0f, "size %.0f" );
			ImGui::SameLine();
			if ( ImGui::SmallButton( "Clear splats" ) ) {
				ClearSplats();
			}
		} else {
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 90 );
			ImGui::SliderFloat( "##splashr", &fe->splashRadius, 4.0f, 128.0f, "radius %.0f" );
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 90 );
			ImGui::SliderFloat( "##splashs", &fe->splashStrength, 1.0f, 200.0f, "strength %.0f" );
			ImGui::SameLine();
			ImGui::Checkbox( "Ripples", &fe->liquidPreview );
		}
	}
}

/*
===============================================================================

	Tool input shared by the views

===============================================================================
*/

/*
====================
BrushToolPress

	A left press with the draw or clip tool; returns true when the tool took it
====================
*/
static bool BrushToolPress( int view, const studioRect_t &r, const ImVec2 &mouse ) {
	// stage 4 tools work on surfaces in the 3D view
	if ( fe->tool == TOOL_PAINT ) {
		return PaintToolPress( view, mouse );
	}
	if ( fe->tool == TOOL_FX ) {
		return FxToolPress( view, mouse );
	}
	if ( fe->tool == TOOL_DRAW ) {
		DrawToolPress( view, r, mouse );
		return true;
	}
	if ( fe->tool == TOOL_CLIP ) {
		ClipToolPress( view, r, mouse );
		return true;
	}
	return false;
}

/*
====================
BrushToolUpdate

	Follows a draw or clip-point drag in its view; a press that didn't move selects like a click
====================
*/
static void BrushToolUpdate( int view, const studioRect_t &r, const ImVec2 &mouse ) {
	const ImGuiIO &io = ImGui::GetIO();
	// stage 4 brush circle and paint strokes
	if ( fe->tool == TOOL_PAINT || fe->tool == TOOL_FX ) {
		PaintToolUpdate( view, r, mouse );
		return;
	}
	fe->paintHoverValid = false;
	if ( fe->drawing && fe->drawView == view ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			DrawToolUpdate( r, mouse );
		} else {
			const ImVec2 d = mouse - fe->drawPressMouse;
			const bool moved = d.x * d.x + d.y * d.y >= 16.0f;
			if ( !moved || !DrawToolFinish() ) {
				fe->drawing = false;
				// a plain click picks what is under it, so the draw tool can stay on while working
				if ( ComponentMode() && ComponentClick( view, r, mouse, io.KeyShift, io.KeyCtrl ) ) {
					return;
				}
				studioSel_t hit;
				bool found;
				if ( view < 0 ) {
					idVec3 rs, rd;
					float dist;
					MouseRay( mouse, rs, rd );
					found = PickRay( rs, rd, hit, dist );
				} else {
					found = PickOrtho( view, r, mouse, hit );
				}
				if ( found ) {
					SelectItemGrouped( hit.uid, hit.brush, io.KeyShift, io.KeyCtrl );
				} else if ( !io.KeyShift && !io.KeyCtrl ) {
					ClearSelection();
				}
			}
		}
	}
	if ( fe->clipDragPoint >= 0 && fe->clipView == view && view >= 0 ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			ClipToolDrag( r, mouse );
		} else {
			fe->clipDragPoint = -1;
		}
	}
}

/*
===============================================================================

	Patches (stage 3). Studio keeps each new patch in its own func_static, so it can
	be picked, moved and grouped like any other object; dmap builds it the same way.

===============================================================================
*/

static const char *patchShapeNames[ PATCH_SHAPE_COUNT ] = { "Plane", "Cylinder", "Cone", "Bevel", "Arch" };

/*
====================
CreatePatchEntity

	A func_static holding one patch given in world space (stored relative to the entity origin)
====================
*/
static idStudioEntity *CreatePatchEntity( const studioPatch_t &worldPatch ) {
	idBounds b;
	b.Clear();
	for ( int i = 0; i < worldPatch.verts.Num(); i++ ) {
		b.AddPoint( worldPatch.verts[i].xyz );
	}
	const idVec3 origin = SnapVec( b.GetCenter(), 1.0f );
	idDict args;
	args.Set( "classname", "func_static" );
	const idStr name = fe->doc.UniqueName( "func_static" );
	args.Set( "name", name );
	args.Set( "model", name );
	args.SetVector( "origin", origin );
	idStudioEntity *ent = fe->doc.CreateEntity( args );
	studioPatch_t p = worldPatch;
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		p.verts[i].xyz -= origin;
	}
	ent->data.patches.Append( p );
	ent->MarkDirty( true );
	fe->doc.NoteCreated( ent );
	return ent;
}

/*
====================
CreatePatch

	One patch per selected world brush (replacing it, like the classic editor), else one at the view centre
====================
*/
static void CreatePatch( studioPatchShape_t shape, int planeSize ) {
	idList<int> brushes;
	SelectedWorldBrushes( brushes );
	idStudioEntity *world = fe->doc.World();
	idList<idBounds> boxes;
	for ( int i = 0; i < brushes.Num(); i++ ) {
		boxes.Append( world->data.brushes[ brushes[i] ].bounds );
	}
	if ( !boxes.Num() ) {
		const idVec3 c = PlacementPoint();
		const float half = Max( 64.0f, (float)fe->GridSize() * 2.0f );
		boxes.Append( idBounds( c - idVec3( half, half, half ), c + idVec3( half, half, half ) ) );
	}
	fe->doc.BeginChange( va( "Create %s patch", patchShapeNames[ shape ] ) );
	idList<int> uids;
	for ( int i = 0; i < boxes.Num(); i++ ) {
		studioPatch_t p;
		if ( Studio_MakePatch( shape, boxes[i], 2, planeSize, studio_defaultMaterial.GetString(), p ) ) {
			uids.Append( CreatePatchEntity( p )->data.uid );
		}
	}
	if ( brushes.Num() && uids.Num() ) {
		fe->doc.Touch( world );
		brushes.Sort();
		for ( int i = brushes.Num() - 1; i >= 0; i-- ) {
			world->data.brushes.RemoveIndex( brushes[i] );
		}
		MarkEntityChanged( world, true );
	}
	fe->doc.EndChange();
	if ( !uids.Num() ) {
		fe->Message( true, "the %s patch needs some size on every axis", patchShapeNames[ shape ] );
		return;
	}
	ClearSelection();
	fe->faces.Clear();
	fe->comps.Clear();
	for ( int i = 0; i < uids.Num(); i++ ) {
		SelectItem( uids[i], -1, true, false );
	}
}

enum studioPatchOp_t {
	PATCHOP_CAP,
	PATCHOP_THICKEN,
	PATCHOP_INVERT,
	PATCHOP_INSERT_COLUMNS,
	PATCHOP_INSERT_ROWS,
	PATCHOP_REMOVE_COLUMNS,
	PATCHOP_REMOVE_ROWS,
	PATCHOP_NATURAL,
	PATCHOP_FIT,
	PATCHOP_SUBDIV_AUTO,
	PATCHOP_SUBDIV_FIXED,
	PATCHOP_COUNT
};

/*
====================
SelectedPatchEntities
====================
*/
static void SelectedPatchEntities( idList<idStudioEntity *> &out ) {
	out.Clear();
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( fe->selection[i].uid );
		if ( ent && fe->selection[i].brush < 0 && ent->data.patches.Num() && out.FindIndex( ent ) < 0 ) {
			out.Append( ent );
		}
	}
}

/*
====================
PatchOp

	Applies to every patch of the selected entities; caps and thickening add patches next to them
====================
*/
static void PatchOp( studioPatchOp_t op ) {
	static const char *names[ PATCHOP_COUNT ] = { "Cap patch", "Thicken patch", "Invert patch", "Insert columns", "Insert rows",
		"Remove columns", "Remove rows", "Natural texture", "Fit texture", "Patch subdivision", "Patch subdivision" };
	idList<idStudioEntity *> ents;
	SelectedPatchEntities( ents );
	if ( !ents.Num() ) {
		fe->Message( true, "select an entity with patches first (Patch > Create)" );
		return;
	}
	int refused = 0;
	fe->doc.BeginChange( names[ op ] );
	for ( int e = 0; e < ents.Num(); e++ ) {
		idStudioEntity *ent = ents[e];
		fe->doc.Touch( ent );
		const int count = ent->data.patches.Num();	// patches added below are not processed again
		for ( int i = 0; i < count; i++ ) {
			studioPatch_t &patch = ent->data.patches[i];
			switch ( op ) {
				case PATCHOP_CAP: {
					idList<studioPatch_t> caps;
					Studio_PatchCaps( studioPatch_t( patch ), caps );
					ent->data.patches.Append( caps );
					break;
				}
				case PATCHOP_THICKEN: {
					idList<studioPatch_t> parts;
					Studio_PatchThicken( studioPatch_t( patch ), (float)fe->GridSize(), true, parts );
					ent->data.patches.Append( parts );
					break;
				}
				case PATCHOP_INVERT:			Studio_PatchInvert( patch ); break;
				case PATCHOP_INSERT_COLUMNS:	refused += !Studio_PatchInsert_r( patch, true ); break;
				case PATCHOP_INSERT_ROWS:		refused += !Studio_PatchInsert_r( patch, false ); break;
				case PATCHOP_REMOVE_COLUMNS:	refused += !Studio_PatchRemove_r( patch, true ); break;
				case PATCHOP_REMOVE_ROWS:		refused += !Studio_PatchRemove_r( patch, false ); break;
				case PATCHOP_NATURAL:			Studio_PatchNaturalTexture( patch, 128.0f ); break;
				case PATCHOP_FIT:				Studio_PatchFitTexture( patch, fe->fitRepeat[0], fe->fitRepeat[1] ); break;
				case PATCHOP_SUBDIV_AUTO:
					patch.explicitSubdivisions = false;
					break;
				case PATCHOP_SUBDIV_FIXED:
					patch.explicitSubdivisions = true;
					patch.horzSubdivisions = patch.vertSubdivisions = fe->patchSubdivisions;
					break;
				default:
					break;
			}
		}
		MarkEntityChanged( ent, true );
	}
	fe->doc.EndChange();
	fe->comps.Clear();	// control point indexes may have changed
	if ( refused ) {
		fe->Message( true, "%d patch%s already at the smallest or largest size", refused, refused == 1 ? " is" : "es are" );
	}
}

/*
====================
DrawPatchInspector
====================
*/
static void DrawPatchInspector( idStudioEntity *ent ) {
	const studioPatch_t &first = ent->data.patches[0];
	ImGui::SeparatorText( "Patches" );
	ImGui::Text( "%d patch%s, first is %d x %d", ent->data.patches.Num(), ent->data.patches.Num() == 1 ? "" : "es", first.width, first.height );
	idStr mat;
	if ( InputTextCommit( "Material##patch", first.material, mat ) && mat.Length() ) {
		ApplyMaterial( mat );
	}
	if ( ImGui::Button( "Use browser material##patch" ) ) {
		ApplyMaterial( studio_defaultMaterial.GetString() );
	}
	bool fixed = first.explicitSubdivisions;
	if ( ImGui::Checkbox( "Fixed subdivision", &fixed ) ) {
		PatchOp( fixed ? PATCHOP_SUBDIV_FIXED : PATCHOP_SUBDIV_AUTO );
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Off: dmap subdivides by curvature (the default). On: the same number of steps per section everywhere" );
	}
	if ( fixed ) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 100.0f );
		if ( ImGui::SliderInt( "##subdiv", &fe->patchSubdivisions, 1, 16 ) ) {
			PatchOp( PATCHOP_SUBDIV_FIXED );
		}
	}
	if ( ImGui::Button( "Cap" ) ) { PatchOp( PATCHOP_CAP ); }
	if ( ImGui::IsItemHovered() ) { ImGui::SetTooltip( "Close the first and last rows (the ends of a cylinder)" ); }
	ImGui::SameLine();
	if ( ImGui::Button( "Thicken" ) ) { PatchOp( PATCHOP_THICKEN ); }
	if ( ImGui::IsItemHovered() ) { ImGui::SetTooltip( "Add a back side one grid step behind, with seams" ); }
	ImGui::SameLine();
	if ( ImGui::Button( "Invert" ) ) { PatchOp( PATCHOP_INVERT ); }
	if ( ImGui::IsItemHovered() ) { ImGui::SetTooltip( "Show the other side" ); }
	if ( ImGui::Button( "+ Columns" ) ) { PatchOp( PATCHOP_INSERT_COLUMNS ); }
	ImGui::SameLine();
	if ( ImGui::Button( "- Columns" ) ) { PatchOp( PATCHOP_REMOVE_COLUMNS ); }
	ImGui::SameLine();
	if ( ImGui::Button( "+ Rows" ) ) { PatchOp( PATCHOP_INSERT_ROWS ); }
	ImGui::SameLine();
	if ( ImGui::Button( "- Rows" ) ) { PatchOp( PATCHOP_REMOVE_ROWS ); }
	if ( ImGui::Button( "Natural texture" ) ) { PatchOp( PATCHOP_NATURAL ); }
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 100.0f );
	ImGui::InputFloat2( "##patchfit", fe->fitRepeat, "%.1f" );
	ImGui::SameLine();
	if ( ImGui::Button( "Fit##patch" ) ) { PatchOp( PATCHOP_FIT ); }
	ImGui::TextDisabled( "Vertex mode (4) drags control points" );
	ImGui::Separator();
}

/*
===============================================================================

	Groups: a "studio_group" key on entities and in world brushes' editor key/values
	(dmap and the game ignore both). Clicking one member picks the whole group.

===============================================================================
*/

/*
====================
GroupOf
====================
*/
static const char *GroupOf( int uid, int brush ) {
	idStudioEntity *ent = fe->doc.FindByUid( uid );
	if ( !ent ) {
		return "";
	}
	if ( brush >= 0 ) {
		return brush < ent->data.brushes.Num() ? ent->data.brushes[ brush ].epairs.GetString( "studio_group" ) : "";
	}
	return ent->data.args.GetString( "studio_group" );
}

/*
====================
DeselectItem
====================
*/
static void DeselectItem( int uid, int brush ) {
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		if ( fe->selection[i].uid == uid && fe->selection[i].brush == brush ) {
			fe->selection.RemoveIndex( i );
			return;
		}
	}
}

/*
====================
SetGroupSelected

	Selects or deselects every member of a group
====================
*/
static void SetGroupSelected( const char *group, bool selected ) {
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !Selectable( ent ) ) {
			continue;
		}
		if ( ent->IsWorld() ) {
			for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
				if ( !idStr::Icmp( ent->data.brushes[b].epairs.GetString( "studio_group" ), group ) ) {
					if ( selected ) {
						SelectItem( ent->data.uid, b, true, false );
					} else {
						DeselectItem( ent->data.uid, b );
					}
				}
			}
		} else if ( !idStr::Icmp( ent->data.args.GetString( "studio_group" ), group ) ) {
			if ( selected ) {
				SelectItem( ent->data.uid, -1, true, false );
			} else {
				DeselectItem( ent->data.uid, -1 );
			}
		}
	}
}

/*
====================
SelectItemGrouped

	Picking in the views: like SelectItem, but takes the item's whole group with it
====================
*/
static void SelectItemGrouped( int uid, int brush, bool add, bool toggle ) {
	SelectItem( uid, brush, add, toggle );
	if ( !fe->pickGroups ) {
		return;
	}
	const idStr group = GroupOf( uid, brush );
	if ( group.Length() ) {
		SetGroupSelected( group, IsSelected( uid, brush ) );
	}
}

/*
====================
CollectGroups
====================
*/
static void CollectGroups( idStrList &groups ) {
	groups.Clear();
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		const char *g = ent->data.args.GetString( "studio_group" );
		if ( g[0] ) {
			groups.AddUnique( g );
		}
		if ( ent->IsWorld() ) {
			for ( int b = 0; b < ent->data.brushes.Num(); b++ ) {
				const char *bg = ent->data.brushes[b].epairs.GetString( "studio_group" );
				if ( bg[0] ) {
					groups.AddUnique( bg );
				}
			}
		}
	}
}

/*
====================
NewGroupName
====================
*/
static idStr NewGroupName( void ) {
	idStrList groups;
	CollectGroups( groups );
	for ( int n = 1; ; n++ ) {
		const idStr name = va( "group_%d", n );
		if ( groups.FindIndex( name ) < 0 ) {
			return name;
		}
	}
}

/*
====================
SetSelectionGroupKeys

	Sets (or with an empty name, removes) the group of every selected item, inside the caller's undo step
====================
*/
static void SetSelectionGroupKeys( const char *group ) {
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		fe->doc.Touch( ent );
		idDict &dict = ( s.brush >= 0 ) ? ent->data.brushes[ s.brush ].epairs : ent->data.args;
		if ( group && group[0] ) {
			dict.Set( "studio_group", group );
		} else {
			dict.Delete( "studio_group" );
		}
		fe->doc.modified = true;
	}
}

/*
====================
GroupSelection
====================
*/
static void GroupSelection( void ) {
	if ( fe->selection.Num() < 2 ) {
		fe->Message( true, "select two or more things to group" );
		return;
	}
	const idStr name = NewGroupName();
	fe->doc.BeginChange( "Group" );
	SetSelectionGroupKeys( name );
	fe->doc.EndChange();
	fe->Message( false, "grouped %d item(s) as %s", fe->selection.Num(), name.c_str() );
}

/*
====================
UngroupSelection
====================
*/
static void UngroupSelection( void ) {
	fe->doc.BeginChange( "Ungroup" );
	SetSelectionGroupKeys( "" );
	fe->doc.EndChange();
}

/*
====================
RegroupSelection

	Copies made by duplicate or prefab insertion get groups of their own
====================
*/
static void RegroupSelection( void ) {
	idStrList oldGroups, newGroups;
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const idStr g = GroupOf( fe->selection[i].uid, fe->selection[i].brush );
		if ( g.Length() && oldGroups.FindIndex( g ) < 0 ) {
			oldGroups.Append( g );
		}
	}
	idStrList taken;
	CollectGroups( taken );
	for ( int i = 0; i < oldGroups.Num(); i++ ) {
		for ( int n = 1; ; n++ ) {
			const idStr name = va( "group_%d", n );
			if ( taken.FindIndex( name ) < 0 ) {
				newGroups.Append( name );
				taken.Append( name );
				break;
			}
		}
	}
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		const int k = oldGroups.FindIndex( GroupOf( s.uid, s.brush ) );
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( k < 0 || !ent ) {
			continue;
		}
		fe->doc.Touch( ent );
		idDict &dict = ( s.brush >= 0 ) ? ent->data.brushes[ s.brush ].epairs : ent->data.args;
		dict.Set( "studio_group", newGroups[k] );
	}
}

/*
====================
DrawGroups
====================
*/
static void DrawGroups( void ) {
	ImGui::SeparatorText( "Groups" );
	ImGui::Checkbox( "Clicking picks the whole group", &fe->pickGroups );
	if ( ImGui::Button( "Group (Ctrl+G)" ) ) {
		GroupSelection();
	}
	ImGui::SameLine();
	if ( ImGui::Button( "Ungroup (Ctrl+Shift+G)" ) ) {
		UngroupSelection();
	}
	idStrList groups;
	CollectGroups( groups );
	for ( int i = 0; i < groups.Num(); i++ ) {
		ImGui::PushID( i );
		if ( ImGui::SmallButton( "Select" ) ) {
			if ( !ImGui::GetIO().KeyShift ) {
				ClearSelection();
			}
			SetGroupSelected( groups[i], true );
		}
		ImGui::SameLine();
		ImGui::TextUnformatted( groups[i] );
		ImGui::PopID();
	}
	if ( !groups.Num() ) {
		ImGui::TextDisabled( "No groups yet" );
	}
}

/*
===============================================================================

	Prefabs: pieces of maps saved as their own .map files under prefabs/,
	inserted at the view centre with fresh names (and the links between them kept).

===============================================================================
*/

/*
====================
SavePrefab
====================
*/
static bool SavePrefab( const char *name ) {
	idStr clean = name;
	clean.BackSlashesToSlashes();
	clean.StripFileExtension();
	if ( !clean.Length() || !fe->selection.Num() ) {
		fe->Message( true, "select what goes into the prefab and give it a name" );
		return false;
	}
	// the selection's bottom centre becomes the prefab's origin, so it sits on the floor where it is inserted
	const idBounds b = SelectionBounds();
	idVec3 pivot = b.GetCenter();
	pivot.z = b[0].z;
	pivot = SnapVec( pivot, (float)fe->GridSize() );

	studioEntityData_t worldData;
	worldData.uid = 0;
	worldData.args.Set( "classname", "worldspawn" );
	idList<studioEntityData_t> ents;
	for ( int i = 0; i < fe->selection.Num(); i++ ) {
		const studioSel_t &s = fe->selection[i];
		idStudioEntity *ent = fe->doc.FindByUid( s.uid );
		if ( !ent ) {
			continue;
		}
		if ( s.brush >= 0 ) {
			idStudioBrush copy = ent->data.brushes[ s.brush ];
			copy.Translate( -pivot, true, true );
			worldData.brushes.Append( copy );
		} else if ( !ent->IsWorld() ) {
			studioEntityData_t d = ent->data;
			d.args.SetVector( "origin", ent->Origin() - pivot );
			for ( int k = 0; k < d.brushes.Num(); k++ ) {
				d.brushes[k].Translate( -pivot, false, true );
			}
			ents.Append( d );
		}
	}
	idMapFile mapFile;
	mapFile.AddEntity( Studio_BuildMapEntity( worldData ) );
	for ( int i = 0; i < ents.Num(); i++ ) {
		mapFile.AddEntity( Studio_BuildMapEntity( ents[i] ) );
	}
	if ( !mapFile.Write( idStr( "prefabs/" ) + clean, ".map", true ) ) {
		fe->Message( true, "couldn't write prefabs/%s.map", clean.c_str() );
		return false;
	}
	fe->prefabList.Clear();	// rescan
	fe->Message( false, "saved prefabs/%s.map (%d brushes, %d entities)", clean.c_str(), worldData.brushes.Num(), ents.Num() );
	return true;
}

/*
====================
InsertPrefab
====================
*/
static void InsertPrefab( const char *name ) {
	idMapFile mapFile;
	if ( !mapFile.Parse( idStr( "prefabs/" ) + name, true, false ) ) {
		fe->Message( true, "couldn't load prefabs/%s.map", name );
		return;
	}
	const idVec3 at = SnapVec( PlacementPoint(), (float)fe->GridSize() );
	idStudioEntity *world = fe->doc.World();
	idList<int> newUids;
	idStrList oldNames, newNames;
	idList<int> newBrushes;

	fe->doc.BeginChange( va( "Insert prefab %s", name ) );
	for ( int i = 0; i < mapFile.GetNumEntities(); i++ ) {
		studioEntityData_t d;
		Studio_ReadMapEntity( mapFile.GetEntity( i ), d );
		if ( !idStr::Icmp( d.args.GetString( "classname" ), "worldspawn" ) ) {
			// its brushes join the world; its patches get an entity each, like new patches do
			if ( d.brushes.Num() ) {
				fe->doc.Touch( world );
				for ( int k = 0; k < d.brushes.Num(); k++ ) {
					d.brushes[k].Translate( at, true, true );
					newBrushes.Append( world->data.brushes.Append( d.brushes[k] ) );
				}
				MarkEntityChanged( world, true );
			}
			for ( int k = 0; k < d.patches.Num(); k++ ) {
				studioPatch_t p = d.patches[k];
				for ( int v = 0; v < p.verts.Num(); v++ ) {
					p.verts[v].xyz += at;
				}
				newUids.Append( CreatePatchEntity( p )->data.uid );
			}
			continue;
		}
		const idStr oldName = d.args.GetString( "name" );
		if ( oldName.Length() && fe->doc.FindByName( oldName ) ) {
			const idStr newName = fe->doc.UniqueName( d.args.GetString( "classname" ) );
			oldNames.Append( oldName );
			newNames.Append( newName );
			d.args.Set( "name", newName );
		}
		d.args.SetVector( "origin", d.args.GetVector( "origin" ) + at );
		for ( int k = 0; k < d.brushes.Num(); k++ ) {
			d.brushes[k].Translate( at, false, true );
		}
		idStudioEntity *ent = fe->doc.CreateEntity( d.args );
		ent->data.brushes = d.brushes;
		ent->data.patches = d.patches;
		ent->MarkDirty( true );
		fe->doc.NoteCreated( ent );
		newUids.Append( ent->data.uid );
	}
	// links between the inserted entities (targets, binds, brush models) follow the renames
	for ( int i = 0; i < newUids.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.FindByUid( newUids[i] );
		for ( int k = 0; ent && k < ent->data.args.GetNumKeyVals(); k++ ) {
			const idKeyValue *kv = ent->data.args.GetKeyVal( k );
			if ( !idStr::Icmp( kv->GetKey(), "name" ) ) {
				continue;
			}
			const int r = oldNames.FindIndex( kv->GetValue() );
			if ( r >= 0 ) {
				ent->data.args.Set( kv->GetKey(), newNames[r] );
			}
		}
	}
	ClearSelection();
	for ( int i = 0; i < newBrushes.Num(); i++ ) {
		SelectItem( world->data.uid, newBrushes[i], true, false );
	}
	for ( int i = 0; i < newUids.Num(); i++ ) {
		SelectItem( newUids[i], -1, true, false );
	}
	// the copy is its own group (and keeps its inner groups apart from other copies)
	RegroupSelection();
	if ( fe->prefabAsGroup && fe->selection.Num() > 1 ) {
		SetSelectionGroupKeys( NewGroupName() );
	}
	fe->doc.EndChange();
	fe->Message( false, "inserted prefab %s", name );
}

/*
====================
RefreshPrefabList
====================
*/
static void RefreshPrefabList( void ) {
	if ( fe->prefabList.Num() ) {
		return;
	}
	idFileList *files = fileSystem->ListFilesTree( "prefabs", ".map", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idStr f = files->GetFile( i );
		f.StripFileExtension();
		if ( f.Icmpn( "prefabs/", 8 ) == 0 ) {
			f = f.Right( f.Length() - 8 );
		}
		fe->prefabList.Append( f );
	}
	fileSystem->FreeFileList( files );
	if ( !fe->prefabList.Num() ) {
		fe->prefabList.Append( "" );	// scanned, nothing there (keeps the list from rescanning every frame)
	}
}

/*
===============================================================================

	Asset browser: models, particles and sounds, with a rendered preview

===============================================================================
*/

enum studioAssetKind_t {
	ASSET_MODEL,
	ASSET_PARTICLE,
	ASSET_SOUND,
	ASSET_PREFAB
};

/*
====================
RefreshAssetLists
====================
*/
static void RefreshAssetLists( void ) {
	if ( !fe->assetModels.Num() ) {
		// static model formats the renderer loads directly (md5 characters come through entity defs)
		static const char *exts[] = { ".lwo", ".ase", ".ma", ".flt" };
		for ( int e = 0; e < 4; e++ ) {
			idFileList *files = fileSystem->ListFilesTree( "models", exts[e], true );
			for ( int i = 0; i < files->GetNumFiles(); i++ ) {
				fe->assetModels.Append( files->GetFile( i ) );
			}
			fileSystem->FreeFileList( files );
		}
		fe->assetModels.Sort();
		if ( !fe->assetModels.Num() ) {
			fe->assetModels.Append( "" );
		}
	}
}

/*
====================
AssetCount
====================
*/
static int AssetCount( int kind ) {
	switch ( kind ) {
		case ASSET_MODEL:		return fe->assetModels.Num();
		case ASSET_PARTICLE:	return declManager->GetNumDecls( DECL_PARTICLE );
		case ASSET_SOUND:		return declManager->GetNumDecls( DECL_SOUND );
		default:				return fe->prefabList.Num();
	}
}

/*
====================
AssetName
====================
*/
static const char *AssetName( int kind, int index ) {
	switch ( kind ) {
		case ASSET_MODEL:		return fe->assetModels[ index ];
		case ASSET_PARTICLE:	return declManager->DeclByIndex( DECL_PARTICLE, index, false )->GetName();
		case ASSET_SOUND:		return declManager->DeclByIndex( DECL_SOUND, index, false )->GetName();
		default:				return fe->prefabList[ index ];
	}
}

/*
====================
PlaceAsset
====================
*/
static void PlaceAsset( int kind, const char *name ) {
	if ( !name || !name[0] ) {
		return;
	}
	if ( kind == ASSET_PREFAB ) {
		InsertPrefab( name );
		return;
	}
	static const char *classes[] = { "func_static", "func_emitter", "speaker" };
	fe->doc.BeginChange( va( "Place %s", name ) );
	idStudioEntity *ent = CreateEntityAt( classes[ kind ], PlacementPoint(), true );
	if ( kind == ASSET_MODEL ) {
		ent->data.args.Set( "model", name );
	} else if ( kind == ASSET_PARTICLE ) {
		ent->data.args.Set( "model", va( "%s.prt", name ) );
	} else {
		ent->data.args.Set( "s_shader", name );
	}
	ent->MarkDirty( true );
	fe->doc.EndChange();
}

/*
====================
Studio_PickedMaterial
====================
*/
const char *Studio_PickedMaterial( void ) {
	return studio_defaultMaterial.GetString();
}

/*
====================
Studio_SetPickedMaterial
====================
*/
void Studio_SetPickedMaterial( const char *material ) {
	studio_defaultMaterial.SetString( material );
}

/*
====================
Studio_ApplyMaterialToSelection
====================
*/
void Studio_ApplyMaterialToSelection( const char *material ) {
	if ( fe ) {
		ApplyMaterial( material );
	}
}

/*
====================
Studio_MaterialsChanged
====================
*/
void Studio_MaterialsChanged( void ) {
	if ( fe ) {
		fe->materialListCount = -1;	// the browser lists new materials and reloads changed thumbnails
	}
}

/*
====================
Studio_PlaceParticle
====================
*/
void Studio_PlaceParticle( const char *name ) {
	if ( fe && Studio_IsEditing() ) {
		PlaceAsset( ASSET_PARTICLE, name );
	}
}

/*
====================
Studio_SceneWorld
====================
*/
idRenderWorld *Studio_SceneWorld( void ) {
	return ( fe && Studio_IsEditing() ) ? fe->scene.world : NULL;
}

/*
====================
Studio_CameraOrigin
====================
*/
idVec3 Studio_CameraOrigin( void ) {
	return fe ? fe->cam.origin : vec3_origin;
}

/*
====================
Studio_TestEffectPoint
====================
*/
idVec3 Studio_TestEffectPoint( bool onFloor ) {
	if ( !fe ) {
		return vec3_origin;
	}
	idVec3 p = PlacementPoint();
	if ( onFloor ) {
		// stand it on what is below, if there is anything within reach
		studioSel_t hit;
		float dist;
		if ( PickRay( p + idVec3( 0.0f, 0.0f, 8.0f ), idVec3( 0.0f, 0.0f, -1.0f ), hit, dist ) && dist < 1024.0f ) {
			p.z += 8.0f - dist;
		}
	}
	return p;
}

/*
====================
Studio_ParticleChanged

	Particle models cache surfaces sized for each stage's count: emitters that show the effect are rebuilt
====================
*/
void Studio_ParticleChanged( const char *name ) {
	if ( !fe || !fe->scene.world ) {
		return;
	}
	const idStr model = va( "%s.prt", name );
	for ( int i = 0; i < fe->doc.entities.Num(); i++ ) {
		idStudioEntity *ent = fe->doc.entities[i];
		if ( !model.Icmp( ent->data.args.GetString( "model" ) ) ) {
			fe->scene.FreeEntity( ent );
		}
	}
	// the asset browser's preview may show it too
	if ( fe->assetKind == ASSET_PARTICLE && !fe->assetSelected.Icmp( name ) && fe->previewEntity >= 0 && fe->previewWorld ) {
		fe->previewWorld->FreeEntityDef( fe->previewEntity );
		fe->previewEntity = -1;
		fe->previewModel.Clear();
	}
}

/*
====================
PlayAssetSound
====================
*/
static void PlayAssetSound( const char *name ) {
	if ( !sessLocal.menuSoundWorld ) {
		return;
	}
	soundSystem->SetPlayingSoundWorld( sessLocal.menuSoundWorld );
	sessLocal.menuSoundWorld->StopAllSounds();
	if ( name && name[0] ) {
		sessLocal.menuSoundWorld->PlayShaderDirectly( name );
	}
}

/*
====================
DrawAssetPreview
====================
*/
static void DrawAssetPreview( void ) {
	const float size = 256.0f;
	ImGui::BeginGroup();
	const char *name = fe->assetSelected.c_str();
	const bool renderable = fe->assetSelected.Length() && ( fe->assetKind == ASSET_MODEL || fe->assetKind == ASSET_PARTICLE );
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton( "##preview", ImVec2( size, size ) );
	ImDrawList *dl = ImGui::GetWindowDrawList();
	idImage *img = renderable ? globalImages->GetImage( "_studioPreview" ) : NULL;
	if ( img && img->texnum != idImage::TEXTURE_NOT_LOADED && fe->previewReady ) {
		// captured from the GL framebuffer: row 0 is the bottom
		dl->AddImage( ImTextureRef( (ImTextureID)img->texnum ), pos, pos + ImVec2( size, size ), ImVec2( 0, 1 ), ImVec2( 1, 0 ) );
	} else {
		dl->AddRectFilled( pos, pos + ImVec2( size, size ), IM_COL32( 24, 26, 30, 255 ) );
		dl->AddText( pos + ImVec2( 8, 8 ), IM_COL32( 160, 160, 160, 255 ), renderable ? "loading..." : ( fe->assetKind == ASSET_SOUND ? "sound: use Play" : "no preview" ) );
	}
	if ( ImGui::IsItemActive() ) {
		fe->previewYaw -= ImGui::GetIO().MouseDelta.x * 0.5f;
		fe->previewPitch = idMath::ClampFloat( -89.0f, 89.0f, fe->previewPitch + ImGui::GetIO().MouseDelta.y * 0.5f );
	}
	if ( ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f ) {
		fe->previewZoom = idMath::ClampFloat( 0.2f, 5.0f, fe->previewZoom * idMath::Pow( 0.85f, ImGui::GetIO().MouseWheel ) );
	}
	if ( ImGui::IsItemHovered() && renderable ) {
		ImGui::SetTooltip( "Drag to turn, wheel to zoom" );
	}
	// the scene renders this before the next frame's UI
	fe->previewWanted = renderable;
	if ( fe->assetSelected.Length() ) {
		ImGui::PushTextWrapPos( ImGui::GetCursorPosX() + size );
		ImGui::TextUnformatted( name );
		ImGui::PopTextWrapPos();
		if ( fe->assetKind == ASSET_SOUND ) {
			if ( ImGui::Button( "Play" ) ) {
				PlayAssetSound( name );
			}
			ImGui::SameLine();
			if ( ImGui::Button( "Stop" ) ) {
				PlayAssetSound( NULL );
			}
			ImGui::SameLine();
		}
		if ( ImGui::Button( fe->assetKind == ASSET_PREFAB ? "Insert" : "Place" ) ) {
			PlaceAsset( fe->assetKind, name );
		}
		if ( fe->assetKind == ASSET_PARTICLE ) {
			ImGui::SameLine();
			if ( ImGui::Button( "Edit in FX Editor" ) ) {
				StudioFxEditor_Open( name );
			}
		}
	}
	ImGui::EndGroup();
}

/*
====================
DrawAssets
====================
*/
static void DrawAssets( void ) {
	static const char *kinds[] = { "Models", "Particles", "Sounds", "Prefabs" };
	for ( int i = 0; i < 4; i++ ) {
		if ( i ) {
			ImGui::SameLine();
		}
		if ( ImGui::RadioButton( kinds[i], fe->assetKind == i ) && fe->assetKind != i ) {
			fe->assetKind = i;
			fe->assetSelected.Clear();
		}
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 220.0f );
	ImGui::InputTextWithHint( "##assetfilter", "Filter", fe->assetFilter, sizeof( fe->assetFilter ) );
	if ( fe->assetKind == ASSET_PREFAB ) {
		ImGui::SameLine();
		ImGui::Checkbox( "Insert as a group", &fe->prefabAsGroup );
		ImGui::SameLine();
		if ( ImGui::Button( "Save selection as prefab..." ) ) {
			fe->openPopupRequest[ POPUP_PREFAB ] = true;
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Rescan" ) ) {
			fe->prefabList.Clear();
		}
		RefreshPrefabList();
	} else if ( fe->assetKind == ASSET_MODEL ) {
		RefreshAssetLists();
	}

	const float previewW = 270.0f;
	ImGui::BeginChild( "##assetlist", ImVec2( Max( ImGui::GetContentRegionAvail().x - previewW, 100.0f ), 0 ), ImGuiChildFlags_Borders );
	// filtered indexes, rebuilt when the filter or the list changes
	const int count = AssetCount( fe->assetKind );
	if ( fe->assetListKind != fe->assetKind || fe->assetListCount != count || fe->assetListFilter != fe->assetFilter ) {
		fe->assetListKind = fe->assetKind;
		fe->assetListCount = count;
		fe->assetListFilter = fe->assetFilter;
		fe->assetList.Clear();
		for ( int i = 0; i < count; i++ ) {
			const char *n = AssetName( fe->assetKind, i );
			if ( n[0] && ( !fe->assetFilter[0] || idStr::FindText( n, fe->assetFilter, false ) >= 0 ) ) {
				fe->assetList.Append( i );
			}
		}
	}
	ImGuiListClipper clipper;
	clipper.Begin( fe->assetList.Num() );
	while ( clipper.Step() ) {
		for ( int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++ ) {
			const char *n = AssetName( fe->assetKind, fe->assetList[ row ] );
			ImGui::PushID( row );
			if ( ImGui::Selectable( n, !fe->assetSelected.Icmp( n ), ImGuiSelectableFlags_AllowDoubleClick ) ) {
				fe->assetSelected = n;
				if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) ) {
					if ( fe->assetKind == ASSET_SOUND ) {
						PlayAssetSound( n );
					} else {
						PlaceAsset( fe->assetKind, n );
					}
				}
			}
			ImGui::PopID();
		}
	}
	clipper.End();
	if ( !fe->assetList.Num() ) {
		ImGui::TextDisabled( fe->assetKind == ASSET_PREFAB ? "No prefabs yet: select something and use \"Save selection as prefab\"" : "Nothing matches" );
	}
	ImGui::EndChild();
	ImGui::SameLine();
	DrawAssetPreview();
}

/*
====================
FreeAssetPreview
====================
*/
static void FreeAssetPreview( void ) {
	if ( fe->previewWorld ) {
		renderSystem->FreeRenderWorld( fe->previewWorld );
		fe->previewWorld = NULL;
	}
	fe->previewEntity = fe->previewLight = -1;
	fe->previewModel.Clear();
	fe->previewReady = false;
}

/*
====================
StudioPreviewImage

	The capture target exists from the start, so looking it up never tries to load a file of that name
====================
*/
static void StudioPreviewImage( idImage *image ) {
	byte data[8][8][4];
	memset( data, 0, sizeof( data ) );
	image->GenerateImage( (byte *)data, 8, 8, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

/*
====================
RenderAssetPreview

	Renders the selected model or particle system into a 256x256 corner of the frame and
	copies it into the "_studioPreview" image before the editor's main view is drawn over it.
====================
*/
static void RenderAssetPreview( void ) {
	if ( !fe->previewWanted ) {
		return;
	}
	globalImages->ImageFromFunction( "_studioPreview", StudioPreviewImage );
	fe->previewWanted = false;	// the UI asks again every frame the preview is on screen
	if ( !fe->previewWorld ) {
		fe->previewWorld = renderSystem->AllocRenderWorld();
		fe->previewWorld->InitFromMap( NULL );
		fe->previewEntity = fe->previewLight = -1;
	}
	const idStr modelName = ( fe->assetKind == ASSET_PARTICLE ) ? va( "%s.prt", fe->assetSelected.c_str() ) : fe->assetSelected.c_str();
	if ( modelName.Icmp( fe->previewModel ) ) {
		if ( fe->previewEntity >= 0 ) {
			fe->previewWorld->FreeEntityDef( fe->previewEntity );
			fe->previewEntity = -1;
		}
		fe->previewModel = modelName;
		fe->previewStart = com_frameTime;
		fe->previewYaw = 45.0f;
		fe->previewPitch = 20.0f;
		fe->previewZoom = 1.0f;
		idRenderModel *model = renderModelManager->FindModel( modelName );
		if ( model ) {
			memset( &fe->previewRent, 0, sizeof( fe->previewRent ) );
			fe->previewRent.hModel = model;
			fe->previewRent.axis.Identity();
			fe->previewRent.shaderParms[ SHADERPARM_RED ] = 1.0f;
			fe->previewRent.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
			fe->previewRent.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
			fe->previewRent.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
			fe->previewRent.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( fe->previewStart );
			fe->previewRent.bounds = model->Bounds( &fe->previewRent );
			fe->previewEntity = fe->previewWorld->AddEntityDef( &fe->previewRent );
		}
	}

	idBounds b = fe->previewRent.bounds;
	if ( fe->previewEntity < 0 || b.IsCleared() ) {
		b = idBounds( vec3_origin ).Expand( 32.0f );
	}
	const float radius = Max( b.GetRadius(), 16.0f );
	const idVec3 center = b.GetCenter();
	const idAngles angles( fe->previewPitch, fe->previewYaw, 0.0f );
	const idMat3 axis = angles.ToMat3();
	// 60 degree view: twice the radius fits the whole model
	const idVec3 eye = center - axis[0] * ( radius * 2.0f * fe->previewZoom );

	renderLight_t light;
	memset( &light, 0, sizeof( light ) );
	light.origin = eye + axis[2] * radius;
	light.axis.Identity();
	light.lightRadius.Set( radius * 8.0f, radius * 8.0f, radius * 8.0f );
	light.pointLight = true;
	light.noShadows = true;
	light.shaderParms[ SHADERPARM_RED ] = light.shaderParms[ SHADERPARM_GREEN ] = light.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	light.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	if ( fe->previewLight < 0 ) {
		fe->previewLight = fe->previewWorld->AddLightDef( &light );
	} else {
		fe->previewWorld->UpdateLightDef( fe->previewLight, &light );
	}

	renderSystem->CropRenderSize( 256, 256, true, true );
	renderSystem->SetColor4( 0.11f, 0.12f, 0.14f, 1.0f );
	renderSystem->DrawStretchPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 1, 1, declManager->FindMaterial( "_white" ) );
	renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );
	renderView_t rv;
	memset( &rv, 0, sizeof( rv ) );
	rv.x = 0;
	rv.y = 0;
	rv.width = SCREEN_WIDTH;
	rv.height = SCREEN_HEIGHT;
	rv.fov_x = rv.fov_y = 60.0f;	// the crop is square
	rv.vieworg = eye;
	rv.viewaxis = axis;
	rv.time = com_frameTime;
	fe->previewWorld->RenderScene( &rv );
	renderSystem->CaptureRenderToImage( "_studioPreview" );
	renderSystem->UnCrop();
	fe->previewReady = true;
}

/*
===============================================================================

	View interaction

===============================================================================
*/

/*
====================
HandleView3D
====================
*/
static void HandleView3D( const studioRect_t &r ) {
	const ImGuiIO &io = ImGui::GetIO();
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
			studio_cameraSpeed.SetFloat( idMath::ClampFloat( 10.0f, 10000.0f, studio_cameraSpeed.GetFloat() * idMath::Pow( 1.2f, io.MouseWheel ) ) );
		}
		if ( !typing ) {
			const float speed = studio_cameraSpeed.GetFloat() * ( io.KeyShift ? 3.0f : 1.0f ) * io.DeltaTime;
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
		const float scale = studio_cameraSpeed.GetFloat() * 0.0025f;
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
		const idVec3 pivot = fe->selection.Num() ? SelectionPivot() : fe->cam.origin + fe->cam.axis[0] * 256.0f;
		const float dist = ( pivot - fe->cam.origin ).Length();
		fe->cam.yaw -= io.MouseDelta.x * 0.25f;
		fe->cam.pitch += io.MouseDelta.y * 0.25f;
		UpdateCameraAxis();
		fe->cam.origin = pivot - fe->cam.axis[0] * dist;
	}

	// gizmo drag, else click to select
	studioHandle_t hover = HANDLE_NONE;
	if ( hovered && !fe->flying && !fe->orbiting && !fe->drag.active ) {
		hover = GizmoHitTest( mouse );
	}
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && !io.KeyAlt ) {
		if ( hover != HANDLE_NONE ) {
			StartGizmoDrag( hover, mouse );
		} else if ( !BrushToolPress( -1, r, mouse ) ) {
			fe->pressView = -1;
			fe->pressMouse = mouse;
		}
	}
	BrushToolUpdate( -1, r, mouse );
	if ( fe->drag.active && fe->drag.view == -1 ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			UpdateGizmoDrag( mouse );
		} else {
			EndDrag();
		}
	}
	if ( fe->pressView == -1 && ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
		const ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y < 16.0f && !( ComponentMode() && ComponentClick( -1, r, mouse, io.KeyShift, io.KeyCtrl ) ) ) {
			idVec3 rs, rd;
			MouseRay( mouse, rs, rd );
			studioSel_t hit;
			float dist;
			if ( PickRay( rs, rd, hit, dist ) ) {
				SelectItemGrouped( hit.uid, hit.brush, io.KeyShift, io.KeyCtrl );
			} else if ( !io.KeyShift && !io.KeyCtrl ) {
				ClearSelection();
			}
		}
		fe->pressView = -2;
	}

	DrawSceneOverlay( dl );
	DrawBrushToolOverlay( -1, r, dl );
	DrawGizmo( dl, hover );

	// view label and the camera speed while flying
	dl->AddText( r.min + ImVec2( 6, 4 ), IM_COL32( 230, 230, 230, 255 ), fe->lit ? "3D  (lit)" : "3D  (unlit)" );
	if ( fe->flying ) {
		dl->AddText( r.min + ImVec2( 6, 20 ), IM_COL32( 200, 200, 200, 255 ), va( "speed %.0f  (wheel changes it)", studio_cameraSpeed.GetFloat() ) );
	}
	dl->PopClipRect();
}

/*
====================
HandleOrthoView
====================
*/
static void HandleOrthoView( int index, const studioRect_t &r ) {
	const ImGuiIO &io = ImGui::GetIO();
	studioOrtho_t &v = fe->ortho[index];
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
		const idVec2 before = ScreenToOrtho( v, r, mouse );
		v.zoom = idMath::ClampFloat( 0.005f, 64.0f, v.zoom * idMath::Pow( 1.25f, io.MouseWheel ) );
		const idVec2 after = ScreenToOrtho( v, r, mouse );
		v.center += before - after;
	}
	// pan with the right or middle button
	if ( active && ( ImGui::IsMouseDown( ImGuiMouseButton_Right ) || ImGui::IsMouseDown( ImGuiMouseButton_Middle ) ) ) {
		v.center.x -= io.MouseDelta.x / v.zoom;
		v.center.y += io.MouseDelta.y / v.zoom;
	}

	// left button: select, and drag to move in the view plane (draw and clip tools take it over)
	if ( hovered && ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && !BrushToolPress( index, r, mouse ) ) {
		fe->pressView = index;
		fe->pressMouse = mouse;
		studioSel_t hit;
		studioFaceSel_t face;
		studioCompSel_t comp;
		fe->pressOnSelection = false;
		if ( ComponentMode() ) {
			// faces, edges and vertices: press on one to drag it (and what else is selected)
			if ( PickComponent( index, r, mouse, face, comp ) ) {
				if ( !ComponentIsSelected( face, comp ) && !io.KeyCtrl ) {
					SelectComponent( face, comp, io.KeyShift, false );
				}
				fe->pressOnSelection = ComponentIsSelected( face, comp );
			}
		} else if ( PickOrtho( index, r, mouse, hit ) ) {
			if ( !IsSelected( hit.uid, hit.brush ) && !io.KeyCtrl ) {
				SelectItemGrouped( hit.uid, hit.brush, io.KeyShift, false );
			}
			fe->pressOnSelection = IsSelected( hit.uid, hit.brush );
		}
	}
	if ( fe->pressView == index && ImGui::IsMouseDown( ImGuiMouseButton_Left ) && fe->pressOnSelection && !fe->drag.active ) {
		const ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y > 16.0f ) {
			BeginDrag( HANDLE_SCREEN, index, "Move" );
			const idVec2 p = ScreenToOrtho( v, r, fe->pressMouse );
			fe->drag.startHit.Zero();
			fe->drag.startHit[ax] = p.x;
			fe->drag.startHit[ay] = p.y;
		}
	}
	if ( fe->drag.active && fe->drag.view == index ) {
		if ( ImGui::IsMouseDown( ImGuiMouseButton_Left ) ) {
			const idVec2 p = ScreenToOrtho( v, r, mouse );
			studioXform_t x;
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
	BrushToolUpdate( index, r, mouse );
	if ( fe->pressView == index && ImGui::IsMouseReleased( ImGuiMouseButton_Left ) ) {
		const ImVec2 d = mouse - fe->pressMouse;
		if ( d.x * d.x + d.y * d.y < 16.0f && !( ComponentMode() && ComponentClick( index, r, mouse, io.KeyShift, io.KeyCtrl ) ) ) {
			studioSel_t hit;
			if ( PickOrtho( index, r, mouse, hit ) ) {
				if ( io.KeyCtrl ) {
					SelectItemGrouped( hit.uid, hit.brush, true, true );
				} else if ( !io.KeyShift ) {
					SelectItemGrouped( hit.uid, hit.brush, false, false );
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

/*
====================
InputTextCommit

	Edits a text value; returns true (with the text in result) when the edit is committed
====================
*/
static bool InputTextCommit( const char *label, const char *value, idStr &result, float width ) {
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

/*
====================
SetEntityKey
====================
*/
static void SetEntityKey( idStudioEntity *ent, const char *key, const char *value ) {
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

/*
====================
DrawToolbar
====================
*/
static void DrawToolbar( const ImVec2 &pos, const ImVec2 &size ) {
	ImGui::SetNextWindowPos( pos );
	ImGui::SetNextWindowSize( size );
	ImGui::Begin( "##forgetoolbar", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus );

	static const char *toolNames[ TOOL_COUNT ] = { "Select (Q)", "Move (W)", "Rotate (E)", "Scale (R)", "Draw (B)", "Clip (X)", "Paint (P)", "FX (G)" };
	for ( int i = 0; i < TOOL_COUNT; i++ ) {
		if ( i ) {
			ImGui::SameLine();
		}
		const bool on = ( fe->tool == i );
		if ( on ) {
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
		}
		if ( ImGui::Button( toolNames[i] ) ) {
			fe->tool = (studioTool_t)i;
		}
		if ( on ) {
			ImGui::PopStyleColor();
		}
	}
	ImGui::SameLine();
	ImGui::TextDisabled( "|" );
	// edit modes: what clicks pick and the move gizmo moves
	static const char *modeNames[] = { "Object (1)", "Face (2)", "Edge (3)", "Vertex (4)" };
	static const char *modeTips[] = {
		"Pick and transform whole brushes and entities",
		"Pick brush faces: texture them, or move them to reshape the brush",
		"Pick edges of the selected brushes and move them",
		"Pick corners of the selected brushes and move them" };
	for ( int i = 0; i < 4; i++ ) {
		ImGui::SameLine();
		const bool on = ( fe->editMode == i );
		if ( on ) {
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
		}
		if ( ImGui::Button( modeNames[i] ) ) {
			fe->editMode = (studioEditMode_t)i;
		}
		if ( on ) {
			ImGui::PopStyleColor();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "%s", modeTips[i] );
		}
	}
	DrawPaintToolbar();	// stage 4 tool options
	if ( fe->tool == TOOL_DRAW ) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 90 );
		if ( ImGui::BeginCombo( "##shape", shapeNames[ fe->drawShape ] ) ) {
			for ( int i = 0; i < SHAPE_COUNT; i++ ) {
				if ( ImGui::Selectable( shapeNames[i], i == fe->drawShape ) ) {
					fe->drawShape = i;
				}
			}
			ImGui::EndCombo();
		}
		if ( fe->drawShape == SHAPE_CYLINDER || fe->drawShape == SHAPE_CONE || fe->drawShape == SHAPE_SPHERE ) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 80 );
			ImGui::SliderInt( "##sides", &fe->drawSides, 3, fe->drawShape == SHAPE_SPHERE ? 24 : 64, "%d sides" );
		}
	} else if ( fe->tool == TOOL_CLIP ) {
		ImGui::SameLine();
		const bool ready = fe->clipPoints.Num() == ( fe->clipView >= 0 ? 2 : 3 );
		if ( ImGui::Button( "Clip" ) ) {
			ApplyClip( false );
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Keep the green side (Enter)" );
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Split" ) ) {
			ApplyClip( true );
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Keep both sides as separate brushes (Shift+Enter)" );
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Flip" ) ) {
			fe->clipFlip = !fe->clipFlip;
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Keep the other side (Tab)" );
		}
		if ( !ready ) {
			ImGui::SameLine();
			ImGui::TextDisabled( "2 points in a grid view or 3 on surfaces" );
		}
	}
	// the toolbar has two rows (tools and their options, then
	// snapping, view and play), so tool options never push other controls under the Play buttons.
	// the second row is placed directly. ImGui::NewLine() here
	// added an empty text line, because the last option already ended the first row, and pushed the
	// second row below the toolbar's height, under the panels.
	ImGui::GetCurrentWindow()->DC.IsSameLine = false;	// a dangling SameLine() would keep the row
	ImGui::SetCursorPosY( ImGui::GetStyle().WindowPadding.y + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y );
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
	// "Grid" (0) snaps rotations to the grid size in degrees
	if ( ImGui::BeginCombo( "Angle", fe->rotateSnap > 0.0f ? va( "%g", fe->rotateSnap ) : "Grid" ) ) {
		static const float angles[] = { 0, 1, 5, 15, 45, 90 };
		for ( int i = 0; i < 6; i++ ) {
			if ( ImGui::Selectable( angles[i] > 0.0f ? va( "%g", angles[i] ) : va( "Grid (%d)", fe->GridSize() ), angles[i] == fe->rotateSnap ) ) {
				fe->rotateSnap = angles[i];
			}
		}
		ImGui::EndCombo();
	}
	if ( ImGui::IsItemHovered() ) {
		ImGui::SetTooltip( "Rotation snap in degrees while Snap is on. Grid uses the grid size, like moves and scaling" );
	}
	ImGui::SameLine();
	bool texLock = studio_textureLock.GetBool();
	if ( ImGui::Checkbox( "Texture lock", &texLock ) ) {
		studio_textureLock.SetBool( texLock );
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
	// right aligned, but never over the last control of the row
	// (the cursor is already on the next line here, so measure from the last item instead)
	const float rowEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x;
	ImGui::SameLine( Max( rowEnd, ImGui::GetWindowWidth() - playWidth - ImGui::GetStyle().WindowPadding.x ) );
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

/*
====================
DrawOutliner
====================
*/
static void DrawOutliner( void ) {
	ImGui::SetNextItemWidth( -FLT_MIN );
	ImGui::InputTextWithHint( "##filter", "Filter by name or class", fe->outlinerFilter, sizeof( fe->outlinerFilter ) );
	ImGui::BeginChild( "##outlinerlist", ImVec2( 0, 0 ), ImGuiChildFlags_None );
	idStudioEntity *world = fe->doc.World();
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
			idStudioEntity *ent = fe->doc.entities[i];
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

/*
====================
DrawLayers
====================
*/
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
			idStudioEntity *ent = fe->doc.entities[i];
			if ( !idStr::Icmp( ent->Layer(), layer ) ) {
				fe->doc.Touch( ent );
				ent->data.args.Delete( "studio_layer" );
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
	ImGui::TextWrapped( "Layers are saved as the \"studio_layer\" key, which the game ignores. Hidden layers are still compiled and played." );
	DrawGroups();
}

/*
====================
DrawEntityInspector
====================
*/
static void DrawEntityInspector( idStudioEntity *ent ) {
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
			studioXform_t x;
			x.type = XFORM_TRANSLATE;
			x.delta = org - ent->Origin();
			TransformEntity( ent, x );
			fe->doc.EndChange();
		}
		const idAngles ang = ent->Axis().ToAngles();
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

/*
====================
DrawInspector
====================
*/
static void DrawInspector( void ) {
	ValidateSelection();
	if ( fe->editMode == MODE_FACE ) {
		if ( fe->faces.Num() ) {
			DrawFaceInspector();
			return;
		}
		ImGui::TextDisabled( "Face mode: click faces to texture them" );
		ImGui::Separator();
	}
	idStudioEntity *single = SingleSelectedEntity();
	if ( single ) {
		if ( single->data.patches.Num() ) {
			DrawPatchInspector( single );
		}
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
		const idVec3 size = b[1] - b[0];
		ImGui::TextDisabled( "Size %.0f x %.0f x %.0f", size.x, size.y, size.z );
	}
	ImGui::Separator();
	if ( brushes ) {
		idStudioEntity *world = fe->doc.World();
		const studioSel_t *first = NULL;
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
					idStudioBrush &br = world->data.brushes[ fe->selection[i].brush ];
					for ( int s = 0; s < br.sides.Num(); s++ ) {
						br.sides[s].material = mat;
					}
				}
			}
			MarkEntityChanged( world, true );
			fe->doc.EndChange();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Sets every face of the selected brushes (Face mode, key 2, edits single faces)" );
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

/*
====================
CollectEntityClasses
====================
*/
static void CollectEntityClasses( void ) {
	// collected once, even when some defs fail to parse
	// (an empty list used to start the whole parse again every frame)
	static int collectedCount = -1;
	const int num = declManager->GetNumDecls( DECL_ENTITYDEF );
	if ( fe->entityClasses.Num() || collectedCount == num ) {
		return;
	}
	collectedCount = num;
	for ( int i = 0; i < num; i++ ) {
		// a def that raises an error is left out of the palette
		const idDeclEntityDef *def = NULL;
		try {
			def = static_cast<const idDeclEntityDef *>( declManager->DeclByIndex( DECL_ENTITYDEF, i, true ) );
		} catch ( idException &ex ) {
			fe->Message( true, "entity class %d left out of the palette: %s", i, ex.error );
			def = NULL;
		}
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

/*
====================
DrawPalette
====================
*/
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

/*
====================
DrawMessages
====================
*/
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

/*
====================
DrawMenuBar
====================
*/
static void DrawMenuBar( void ) {
	if ( !ImGui::BeginMainMenuBar() ) {
		return;
	}
	ImGui::TextColored( ImVec4( 1.0f, 0.55f, 0.18f, 1.0f ), "STUDIO" );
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
		if ( ImGui::MenuItem( studio_exitQuits.GetBool() ? "Exit" : "Exit editor" ) ) {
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
		ImGui::Separator();
		if ( ImGui::MenuItem( "Group", "Ctrl+G", false, fe->selection.Num() > 1 ) ) {
			GroupSelection();
		}
		if ( ImGui::MenuItem( "Ungroup", "Ctrl+Shift+G", false, fe->selection.Num() > 0 ) ) {
			UngroupSelection();
		}
		ImGui::MenuItem( "Clicks pick whole groups", NULL, &fe->pickGroups );
		if ( ImGui::MenuItem( "Save selection as prefab...", NULL, false, fe->selection.Num() > 0 ) ) {
			fe->openPopupRequest[ POPUP_PREFAB ] = true;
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
		float fov = studio_fov.GetFloat();
		if ( ImGui::SliderFloat( "Field of view", &fov, 40.0f, 140.0f, "%.0f" ) ) {
			studio_fov.SetFloat( fov );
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
	if ( ImGui::BeginMenu( "Brush" ) ) {
		if ( ImGui::MenuItem( "Draw tool", "B", fe->tool == TOOL_DRAW ) ) {
			fe->tool = TOOL_DRAW;
		}
		if ( ImGui::MenuItem( "Clip tool", "X", fe->tool == TOOL_CLIP ) ) {
			fe->tool = TOOL_CLIP;
		}
		if ( ImGui::MenuItem( "Clip", "Enter", false, fe->tool == TOOL_CLIP ) ) {
			ApplyClip( false );
		}
		if ( ImGui::MenuItem( "Split", "Shift+Enter", false, fe->tool == TOOL_CLIP ) ) {
			ApplyClip( true );
		}
		if ( ImGui::MenuItem( "Flip clip side", "Tab", false, fe->tool == TOOL_CLIP ) ) {
			fe->clipFlip = !fe->clipFlip;
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "Subtract (carve)", NULL, false, fe->selection.Num() > 0 ) ) {
			CsgSubtract();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "The selected world brushes cut themselves out of every world brush they overlap" );
		}
		if ( ImGui::MenuItem( "Hollow", NULL, false, fe->selection.Num() > 0 ) ) {
			CsgHollow();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Turn each selected world brush into walls one grid step thick" );
		}
		if ( ImGui::MenuItem( "Merge", NULL, false, fe->selection.Num() > 1 ) ) {
			CsgMerge();
		}
		if ( ImGui::IsItemHovered() ) {
			ImGui::SetTooltip( "Replace the selected world brushes with one brush around all of them (always convex)" );
		}
		ImGui::Separator();
		static const char *modeNames[] = { "Object mode", "Face mode", "Edge mode", "Vertex mode" };
		static const char *modeKeys[] = { "1", "2", "3", "4" };
		for ( int i = 0; i < 4; i++ ) {
			if ( ImGui::MenuItem( modeNames[i], modeKeys[i], fe->editMode == i ) ) {
				fe->editMode = (studioEditMode_t)i;
			}
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( "Patch" ) ) {
		if ( ImGui::BeginMenu( "Create" ) ) {
			for ( int i = 0; i < PATCH_SHAPE_COUNT; i++ ) {
				if ( i == PATCH_PLANE ) {
					static const int sizes[] = { 3, 5, 7, 9 };
					for ( int k = 0; k < 4; k++ ) {
						if ( ImGui::MenuItem( va( "Plane %dx%d", sizes[k], sizes[k] ) ) ) {
							CreatePatch( PATCH_PLANE, sizes[k] );
						}
					}
					continue;
				}
				if ( ImGui::MenuItem( patchShapeNames[i] ) ) {
					CreatePatch( (studioPatchShape_t)i, 3 );
				}
			}
			ImGui::Separator();
			ImGui::TextDisabled( "Selected world brushes become patches of their size" );
			ImGui::EndMenu();
		}
		ImGui::Separator();
		static const char *opNames[] = { "Cap ends", "Thicken", "Invert", "Insert columns", "Insert rows", "Remove columns", "Remove rows", "Natural texture", "Fit texture" };
		for ( int i = 0; i <= PATCHOP_FIT; i++ ) {
			if ( ImGui::MenuItem( opNames[i] ) ) {
				PatchOp( (studioPatchOp_t)i );
			}
		}
		ImGui::EndMenu();
	}
	// stage 4
	if ( ImGui::BeginMenu( "Paint" ) ) {
		if ( ImGui::MenuItem( "Paint tool", "P", fe->tool == TOOL_PAINT ) ) {
			fe->tool = TOOL_PAINT;
		}
		if ( ImGui::MenuItem( "FX preview tool", "G", fe->tool == TOOL_FX ) ) {
			fe->tool = TOOL_FX;
		}
		ImGui::Separator();
		bool show = r_blendLayers.GetBool();
		if ( ImGui::MenuItem( "Show painted layers (r_blendLayers)", NULL, &show ) ) {
			r_blendLayers.SetBool( show );
		}
		ImGui::MenuItem( "Liquid ripples preview", NULL, &fe->liquidPreview );
		ImGui::Separator();
		if ( ImGui::MenuItem( "Undo paint stroke", "Ctrl+Z (paint tool)", false, fe->paint.CanUndo() ) ) {
			PaintUndo( false );
		}
		if ( ImGui::MenuItem( "Redo paint stroke", "Ctrl+Y (paint tool)", false, fe->paint.CanRedo() ) ) {
			PaintUndo( true );
		}
		if ( ImGui::MenuItem( "Fit paint area to the map" ) ) {
			FitPaintArea();
		}
		if ( ImGui::MenuItem( "Clear painting", NULL, false, fe->paint.HasVolume() ) ) {
			ClearPainting();
		}
		if ( ImGui::MenuItem( "Clear blood splats" ) ) {
			ClearSplats();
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
	if ( ImGui::BeginMenu( "Tools" ) ) {
		if ( ImGui::MenuItem( "Material Editor", NULL, StudioMaterialEditor_IsOpen() ) ) {
			StudioMaterialEditor_Open( NULL );
		}
		if ( ImGui::MenuItem( "Edit the picked material" ) ) {
			StudioMaterialEditor_Open( studio_defaultMaterial.GetString() );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( "FX Editor", NULL, StudioFxEditor_IsOpen() ) ) {
			StudioFxEditor_Open( NULL );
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
	const char *title = va( "%s%s", fe->doc.mapName.Length() ? fe->doc.mapName.c_str() : "(untitled)", ( fe->doc.modified || fe->paint.modified ) ? " *" : "" );
	ImGui::SameLine( ImGui::GetWindowWidth() - ImGui::CalcTextSize( title ).x - 16.0f );
	ImGui::TextDisabled( "%s", title );
	ImGui::EndMainMenuBar();
}

/*
====================
DrawPopups
====================
*/
static void DrawPopups( void ) {
	static const char *ids[ POPUP_COUNT ] = { "Open map##studio", "Save map as##studio", "Unsaved changes##studio", "Studio controls##studio", "Save prefab##studio" };
	for ( int i = 0; i < POPUP_COUNT; i++ ) {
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
				idStr::Copynz( fe->saveAsName, fe->doc.mapName.Length() ? fe->doc.mapName.c_str() : "studio/mymap", sizeof( fe->saveAsName ) );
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
	if ( ImGui::BeginPopupModal( ids[ POPUP_PREFAB ], NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::Text( "Saves the %d selected item(s); the bottom centre of the selection becomes the prefab's origin.", fe->selection.Num() );
		ImGui::TextUnformatted( "prefabs/" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 320 );
		const bool enter = ImGui::InputText( ".map##prefab", fe->prefabName, sizeof( fe->prefabName ), ImGuiInputTextFlags_EnterReturnsTrue );
		if ( ( ImGui::Button( "Save" ) || enter ) && fe->prefabName[0] ) {
			SavePrefab( fe->prefabName );
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( "Cancel" ) ) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos( center, ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	if ( ImGui::BeginPopupModal( ids[ POPUP_SAVEAS ], NULL, ImGuiWindowFlags_AlwaysAutoResize ) ) {
		ImGui::TextUnformatted( "maps/" );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 320 );
		const bool enter = ImGui::InputText( ".map", fe->saveAsName, sizeof( fe->saveAsName ), ImGuiInputTextFlags_EnterReturnsTrue );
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
		const int action = fe->pendingAction;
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
			fe->paint.modified = false;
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
			"  B / X                   draw brushes / clip brushes\n"
			"  1 / 2 / 3 / 4           object / face / edge / vertex mode\n"
			"  F                       focus the selection\n"
			"\n"
			"Grid views\n"
			"  Left drag               move the selection on the grid\n"
			"  Right or middle drag    pan,  wheel zooms\n"
			"  [ / ]                   smaller / bigger grid\n"
			"\n"
			"Brushes\n"
			"  Draw (B)                drag a box in a grid view, or on a surface in 3D\n"
			"  Clip (X)                2 points in a grid view or 3 on surfaces,\n"
			"                          Enter clips, Shift+Enter splits, Tab flips\n"
			"  Face mode (2)           click faces, texture them in the inspector,\n"
			"                          the move gizmo pushes and pulls them\n"
			"  Edge / vertex (3 / 4)   select brushes, then drag their edges/corners\n"
			"  Brush menu              subtract, hollow, merge\n"
			"  Materials tab           click picks, double-click applies\n"
			"\n"
			"Patches, groups, prefabs\n"
			"  Patch menu              create shapes (selected brushes become patches),\n"
			"                          cap, thicken, invert, add/remove rows and columns\n"
			"  Vertex mode (4)         drag patch control points\n"
			"  Ctrl+G / Ctrl+Shift+G   group / ungroup\n"
			"  Assets tab              models, particles, sounds and prefabs, with a preview\n"
			"\n"
			"Painting and previews\n"
			"  Paint (P)               paint layers of blend materials, or wetness, in 3D\n"
			"                          (Ctrl erases; Ctrl+Z / Ctrl+Y undo strokes)\n"
			"  Paint tab               paint area, and new blend materials from picked ones\n"
			"  FX (G)                  click surfaces: blood splats or liquid splashes\n"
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

/*
====================
HandleShortcuts
====================
*/
static void HandleShortcuts( void ) {
	const ImGuiIO &io = ImGui::GetIO();
	if ( io.WantTextInput || fe->flying || console->Active() || ImGui::IsPopupOpen( "", ImGuiPopupFlags_AnyPopupId ) ) {
		return;
	}
	// their own Ctrl+Z / Ctrl+S work on what they edit
	if ( StudioMaterialEditor_HasFocus() || StudioFxEditor_HasFocus() ) {
		return;
	}
	const bool ctrl = io.KeyCtrl;
	if ( ctrl ) {
		// with the paint tool, undo / redo take back paint strokes
		if ( fe->tool == TOOL_PAINT && ImGui::IsKeyPressed( ImGuiKey_Z, false ) ) {
			PaintUndo( io.KeyShift );
		} else if ( fe->tool == TOOL_PAINT && ImGui::IsKeyPressed( ImGuiKey_Y, false ) ) {
			PaintUndo( true );
		} else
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
		} else if ( ImGui::IsKeyPressed( ImGuiKey_G, false ) ) {
			if ( io.KeyShift ) {
				UngroupSelection();
			} else {
				GroupSelection();
			}
		}
		return;
	}
	if ( ImGui::IsKeyPressed( ImGuiKey_Delete, false ) || ImGui::IsKeyPressed( ImGuiKey_Backspace, false ) ) {
		DeleteSelection();
	} else if ( ImGui::IsKeyPressed( ImGuiKey_Escape, false ) ) {
		// one level at a time: clip points, then faces/edges/vertices, then the selection
		EndDrag();
		fe->drawing = false;
		if ( fe->clipPoints.Num() ) {
			ClearClip();
		} else if ( ComponentCount() ) {
			fe->faces.Clear();
			fe->comps.Clear();
		} else {
			ClearSelection();
		}
	} else if ( fe->tool == TOOL_CLIP && ( ImGui::IsKeyPressed( ImGuiKey_Enter, false ) || ImGui::IsKeyPressed( ImGuiKey_KeypadEnter, false ) ) ) {
		ApplyClip( io.KeyShift );
	} else if ( fe->tool == TOOL_CLIP && ImGui::IsKeyPressed( ImGuiKey_Tab, false ) ) {
		fe->clipFlip = !fe->clipFlip;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_B, false ) ) {
		fe->tool = TOOL_DRAW;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_X, false ) ) {
		fe->tool = TOOL_CLIP;
	// stage 4 tools
	} else if ( ImGui::IsKeyPressed( ImGuiKey_P, false ) ) {
		fe->tool = TOOL_PAINT;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_G, false ) ) {
		fe->tool = TOOL_FX;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_1, false ) ) {
		fe->editMode = MODE_OBJECT;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_2, false ) ) {
		fe->editMode = MODE_FACE;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_3, false ) ) {
		fe->editMode = MODE_EDGE;
	} else if ( ImGui::IsKeyPressed( ImGuiKey_4, false ) ) {
		fe->editMode = MODE_VERTEX;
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
PushStudioStyle

Studio's own look: graphite panels with a studio-ember accent. Pushed around the editor's
windows only, so the rest of the engine's ImGui (settings menu) keeps the user's style.
================
*/
static const int STUDIO_STYLE_COLORS = 19;
static const int STUDIO_STYLE_VARS = 4;

/*
====================
PushStudioStyle
====================
*/
static void PushStudioStyle( void ) {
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

/*
====================
PopStudioStyle
====================
*/
static void PopStudioStyle( void ) {
	ImGui::PopStyleVar( STUDIO_STYLE_VARS );
	ImGui::PopStyleColor( STUDIO_STYLE_COLORS );
}

/*
===============================================================================

	Engine entry points

===============================================================================
*/

/*
====================
Studio_IsEditing
====================
*/
bool Studio_IsEditing( void ) {
	return fe && fe->state == FS_EDITING;
}

/*
====================
Studio_IsPlaytesting
====================
*/
bool Studio_IsPlaytesting( void ) {
	return fe && fe->state == FS_PLAYTEST;
}

/*
====================
Studio_PlaytestKey
====================
*/
bool Studio_PlaytestKey( bool isF8 ) {
	if ( !Studio_IsPlaytesting() || !isF8 ) {
		return false;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "studio\n" );
	return true;
}

/*
====================
DrawUIFrame

	The frame's UI, wrapped by Studio_DrawUI
====================
*/
static void DrawUIFrame( void ) {
	PushStudioStyle();

	// bring the render world up to date first, so the overlays use fresh bounds
	// an opened map loads over several frames
	if ( fe->loading ) {
		StepMapLoading();
	} else {
		fe->scene.Sync( fe->doc, fe->hiddenLayers );
	}
	StudioGpuFx_Frame();
	fe->scene.ApplyLightBudget( fe->doc, fe->cam.origin, fe->cam.axis, fe->cam.fovX, fe->cam.fovY,
		studio_lightRange.GetFloat(), studio_maxLights.GetInteger(), studio_maxShadowLights.GetInteger() );
	for ( int i = 0; i < fe->scene.errors.Num(); i++ ) {
		fe->Message( true, "%s", fe->scene.errors[i].c_str() );
	}
	fe->scene.errors.Clear();
	// the ripple field runs in the editor's world only while previewed
	R_LiquidRipples_SetPreviewWorld( fe->liquidPreview ? fe->scene.world : NULL );

	DrawMenuBar();
	HandleShortcuts();

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImVec2 work = vp->WorkPos;
	const ImVec2 workSize = vp->WorkSize;
	// two toolbar rows
	const float toolbarH = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y + ImGui::GetStyle().WindowPadding.y * 2.0f;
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
		ImGui::Begin( "Scene##studioleft", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar );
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
		ImGui::Begin( "Inspector##studioright", NULL, panelFlags );
		DrawInspector();
		ImGui::End();
	}
	const float centerX = work.x + lw;
	const float centerW = workSize.x - lw - rw;
	if ( fe->showBottom ) {
		ImGui::SetNextWindowPos( ImVec2( centerX, bottom - bh ) );
		ImGui::SetNextWindowSize( ImVec2( centerW, bh ) );
		ImGui::Begin( "##studiobottom", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar );
		if ( ImGui::BeginTabBar( "##bottomtabs" ) ) {
			if ( ImGui::BeginTabItem( "Create" ) ) {
				DrawPalette();
				ImGui::EndTabItem();
			}
			if ( ImGui::BeginTabItem( "Materials" ) ) {
				DrawMaterials();
				ImGui::EndTabItem();
			}
			if ( ImGui::BeginTabItem( "Assets" ) ) {
				DrawAssets();
				ImGui::EndTabItem();
			}
			// stage 4
			if ( ImGui::BeginTabItem( "Paint" ) ) {
				DrawPaintPanel();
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
	studioRect_t area;
	area.min = ImVec2( centerX, top );
	area.max = ImVec2( centerX + centerW, bottom - bh );
	ImGui::SetNextWindowPos( area.min );
	ImGui::SetNextWindowSize( ImVec2( Max( area.Width(), 1.0f ), Max( area.Height(), 1.0f ) ) );
	ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 0, 0 ) );
	ImGui::Begin( "##studioviews", NULL, panelFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
		| ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
	ImGui::PopStyleVar();

	// splitters in a 4 pixel gutter on the inner edges, to resize the side and bottom panels
	const float gutter = 4.0f;
	studioRect_t inner = area;
	if ( fe->showOutliner ) {
		inner.min.x += gutter;
	}
	if ( fe->showInspector ) {
		inner.max.x -= gutter;
	}
	if ( fe->showBottom ) {
		inner.max.y -= gutter;
	}
	{
		struct splitter_t { bool on; ImVec2 pos, size; float *value; float sign; bool vertical; };
		const splitter_t splits[3] = {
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
	studioRect_t rects[4];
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
		const studioRect_t r = rects[i];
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

	// floating windows over the panels
	StudioMaterialEditor_Draw();
	StudioFxEditor_Draw();

	if ( fe->loading ) {
		DrawMapLoading();
	}
	DrawPopups();
	PopStudioStyle();
}

/*
====================
Studio_DrawUI

	An error raised while the editor builds its UI (decls, models, files) would otherwise unwind through
	ImGui with windows and style pushes still open, leaving ImGui broken and the editor stuck. Errors
	only throw here (EDITOR_GUI, as in id's GUI editor), ImGui's state is recovered to the start of the
	frame and the message goes to the Messages tab, so the editor keeps running.
====================
*/
void Studio_DrawUI( void ) {
	if ( !Studio_IsEditing() ) {
		return;
	}
	ImGuiErrorRecoveryState recovery;
	ImGui::ErrorRecoveryStoreState( &recovery );
	const int savedEditors = com_editors;
	// EDITOR_AAS as well, so entityDefs the editor parses
	// (the class palette parses all of them) don't precache every model, anim and sound they name
	// through game->CacheDictionaryMedia: that took minutes and raised errors from unrelated data
	com_editors |= EDITOR_GUI | EDITOR_AAS;
	static int failedFrames = 0;
	try {
		DrawUIFrame();
		failedFrames = 0;
	} catch ( idException &ex ) {
		// ends the open windows and pops styles and IDs; the recovery is expected here, so no assert
		ImGuiIO &io = ImGui::GetIO();
		const bool savedAssert = io.ConfigErrorRecoveryEnableAssert;
		io.ConfigErrorRecoveryEnableAssert = false;
		ImGui::ErrorRecoveryTryToRecoverState( &recovery );
		io.ConfigErrorRecoveryEnableAssert = savedAssert;
		if ( fe ) {
			fe->Message( true, "%s", ex.error );
		}
		// the same error every frame: leave the editor instead of spinning on it
		if ( ++failedFrames >= 30 ) {
			failedFrames = 0;
			common->Warning( "Studio: the editor failed 30 frames in a row and was closed: %s", ex.error );
			ExitEditor();
		}
	}
	com_editors = savedEditors;
	// leaving the editor in this frame cleared EDITOR_AAS, and restoring the
	// flags saved at the frame's start put it back. On Windows a com_editors flag outside the editor stops
	// idSessionLocal::UpdateScreen from drawing, so the game window froze after Exit.
	if ( !Studio_IsEditing() ) {
		com_editors &= ~EDITOR_AAS;
	}
}

/*
====================
Studio_DrawScene

	Called by idSessionLocal::Draw() instead of the menu or game. Renders the editor's
	render world into the 3D view's rectangle with the normal renderer; ImGui is drawn on top
	at the end of the frame.
====================
*/
void Studio_DrawScene( void ) {
	if ( !Studio_IsEditing() ) {
		return;
	}
	// the asset preview renders into a corner first; the editor's own frame then covers it
	RenderAssetPreview();
	// their previews are captured the same way
	StudioMaterialEditor_RenderPreview();
	StudioFxEditor_RenderPreview();
	renderSystem->SetColor4( 0.07f, 0.075f, 0.085f, 1.0f );
	renderSystem->DrawStretchPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 1, 1, declManager->FindMaterial( "_white" ) );
	renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );

	// a half built map isn't worth the time its frames would take
	if ( fe->loading ) {
		return;
	}
	const studioRect_t &r = fe->cam.rect;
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
		light.shader = declManager->FindMaterial( studio_unlitMaterial.GetString(), false );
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

/*
====================
Studio_Shutdown
====================
*/
void Studio_Shutdown( void ) {
	if ( !fe ) {
		return;
	}
	if ( fe->state == FS_EDITING ) {
		D3::ImGuiHooks::CloseWindow( D3::ImGuiHooks::D3_ImGuiWin_Studio );
	}
	fe->state = FS_CLOSED;
	FreeAssetPreview();
	StudioMaterialEditor_Shutdown();
	StudioFxEditor_Shutdown();
	StudioGpuFx_Shutdown();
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

/*
====================
Studio_f
====================
*/
static void Studio_f( const idCmdArgs &args ) {
	const char *map = args.Argc() > 1 ? args.Argv( 1 ) : NULL;
	if ( fe && fe->state == FS_EDITING ) {
		if ( map ) {
			RequestAction( ACTION_OPEN, map );
		}
		return;
	}
	EnterEditor( map );
}

/*
====================
StudioLeave_f
====================
*/
static void StudioLeave_f( const idCmdArgs &args ) {
	if ( !fe || fe->state != FS_EDITING ) {
		return;
	}
	if ( studio_exitQuits.GetBool() ) {
		// the normal shutdown frees the editor (Studio_Shutdown) while the renderer is still up
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
	} else {
		ExitEditor();
	}
}

/*
====================
StudioExit_f
====================
*/
static void StudioExit_f( const idCmdArgs &args ) {
	if ( fe && fe->state == FS_EDITING ) {
		RequestAction( ACTION_EXIT );
	} else if ( fe && fe->state == FS_PLAYTEST ) {
		fe->state = FS_CLOSED;
	}
}

/*
====================
Studio_RegisterCommands
====================
*/
void Studio_RegisterCommands( void ) {
	cmdSystem->AddCommand( "studio", Studio_f, CMD_FL_TOOL, "opens the Studio level editor (optionally with a map: studio <name>), or returns to it from a play-test", idCmdSystem::ArgCompletion_MapName );
	cmdSystem->AddCommand( "studio_exit", StudioExit_f, CMD_FL_TOOL, "leaves the Studio level editor" );
	cmdSystem->AddCommand( "studio_playBuilt", StudioPlayBuilt_f, CMD_FL_TOOL, "used by Studio's Play button after dmap: starts the compiled map" );
	cmdSystem->AddCommand( "studio_leave", StudioLeave_f, CMD_FL_TOOL, "used by Studio's Exit once unsaved changes are settled: quits, or leaves the editor (studio_exitQuits)" );
}

#endif // ImGui available

