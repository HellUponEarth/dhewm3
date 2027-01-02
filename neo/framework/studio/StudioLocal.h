/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __STUDIO_LOCAL_H__
#define __STUDIO_LOCAL_H__

// Internal types shared by the Studio editor's source files (document, scene and UI).
// Nothing outside framework/studio/ includes this; the engine only uses Studio.h.

#include "sys/platform.h"
#include "idlib/Str.h"
#include "idlib/containers/StrList.h"
#include "idlib/Dict.h"
#include "idlib/MapFile.h"
#include "idlib/geometry/Winding.h"
#include "idlib/geometry/DrawVert.h"
#include "idlib/bv/Bounds.h"
#include "idlib/math/Plane.h"
#include "idlib/math/Matrix.h"
#include "renderer/RenderWorld.h"
#include "renderer/BlendLayers.h"	// paint volume (stage 4)

class idRenderModel;

/*
===============================================================================

	Document data. Everything in studioEntityData_t is plain value data so a whole
	entity can be copied for undo/redo. Brush planes and patch vertices are kept
	in the same space the .map file uses: relative to the entity's "origin" key
	(worldspawn has no origin, so its brushes are in world space). The entity's
	"rotation"/"angle" is applied on top when rendering, exactly as the game does
	with the models dmap builds from them.

===============================================================================
*/

struct studioBrushSide_t {
	idPlane					plane;			// entity-local; the normal points out of the brush
	idVec3					texMat[2];		// Doom 3 brush primitive texture matrix
	idStr					material;
};

/*
===============================================================================

	idStudioBrush

	One brush as the editor keeps it: planes and texture vectors, with the windings made from
	them.

===============================================================================
*/

class idStudioBrush {
public:
	idList<studioBrushSide_t>	sides;
	idDict						epairs;		// primitive key/values, kept for a lossless round trip

	// derived from the sides by BuildWindings(), not saved
	idList<idWinding>			windings;	// one per side (may be empty for a redundant side), entity-local
	idBounds					bounds;		// entity-local

	void						BuildWindings( void );
	bool						IsValid( void ) const { return !bounds.IsCleared(); }
							// ray in entity-local space; returns the distance along dir (dir is unit length)
	bool						RayIntersection( const idVec3 &start, const idVec3 &dir, float &dist ) const;
							// moveGeometry = false only shifts the textures (used when the owning entity's origin moves)
	void						Translate( const idVec3 &delta, bool moveGeometry, bool textureLock );
	void						Transform( const idVec3 &pivot, const idMat3 &linear );	// any invertible linear map around pivot
};

struct studioPatch_t {
	idStr					material;
	int						width;
	int						height;
	idList<idDrawVert>		verts;			// width * height control points, entity-local
	bool					explicitSubdivisions;
	int						horzSubdivisions;
	int						vertSubdivisions;
	idDict					epairs;			// primitive key/values (rarely used, kept for a lossless round trip)
};

struct studioEntityData_t {
	int						uid;	// stable id inside this editing session (not saved)
	idDict					args;
	idList<idStudioBrush>	brushes;
	idList<studioPatch_t>	patches;
};

/*
===============================================================================

	Brush tools (StudioBrush.cpp, stage 2). All of them work in the brush's own
	entity space.

===============================================================================
*/

struct studioTexParams_t {
	float					sizeS, sizeT;	// world units per texture repeat (negative = mirrored)
	float					rotation;		// degrees
	float					offsetS, offsetT;	// in repeats
};

enum studioShape_t {
	SHAPE_BOX,
	SHAPE_CYLINDER,
	SHAPE_CONE,
	SHAPE_PYRAMID,
	SHAPE_WEDGE,
	SHAPE_SPHERE,
	SHAPE_COUNT
};

bool	Studio_BrushIsValid( const idStudioBrush &b );
void	Studio_CleanBrush( idStudioBrush &b );
void	Studio_BrushPoints( const idStudioBrush &b, idList<idVec3> &pts );
void	Studio_DefaultTexMat( idVec3 texMat[2], float size );
void	Studio_TexMatToParams( const idVec3 texMat[2], studioTexParams_t &p );
void	Studio_ParamsToTexMat( const studioTexParams_t &p, idVec3 texMat[2] );
void	Studio_FitTexture( idStudioBrush &b, int side, float repeatS, float repeatT, const idVec3 &origin );
bool	Studio_BrushFromPoints( const idList<idVec3> &pts, const idStudioBrush *texSource, const char *material, idStudioBrush &out );
bool	Studio_ClipBrush( const idStudioBrush &in, const idPlane &plane, bool keepFront, const char *capMaterial, idStudioBrush &out );
bool	Studio_BrushCrossesPlane( const idStudioBrush &b, const idPlane &plane );
bool	Studio_SubtractBrush( const idStudioBrush &target, const idStudioBrush &cutter, idList<idStudioBrush> &fragments );
void	Studio_HollowBrush( const idStudioBrush &b, float thickness, idList<idStudioBrush> &walls );
bool	Studio_MakeShape( studioShape_t shape, const idBounds &bounds, int upAxis, int numSides, const char *material, idStudioBrush &out );
bool	Studio_MoveBrushPoints( const idStudioBrush &in, const idList<idVec3> &points, const idVec3 &delta, idStudioBrush &out );

/*
===============================================================================

	Patch tools (StudioPatch.cpp, stage 3). Control points in the patch's own space.

===============================================================================
*/

enum studioPatchShape_t {
	PATCH_PLANE,
	PATCH_CYLINDER,
	PATCH_CONE,
	PATCH_BEVEL,		// quarter pipe rounding the +a0/+a1 corner of the bounds
	PATCH_ENDCAP,		// half pipe (arch) over the bounds
	PATCH_SHAPE_COUNT
};

bool	Studio_MakePatch( studioPatchShape_t shape, const idBounds &bounds, int upAxis, int planeSize, const char *material, studioPatch_t &out );
void	Studio_PatchNaturalTexture( studioPatch_t &p, float unitsPerRepeat );
void	Studio_PatchFitTexture( studioPatch_t &p, float repeatS, float repeatT );
void	Studio_PatchInvert( studioPatch_t &p );
void	Studio_PatchCaps( const studioPatch_t &p, idList<studioPatch_t> &caps );
void	Studio_PatchThicken( const studioPatch_t &p, float thickness, bool seams, idList<studioPatch_t> &out );
bool	Studio_PatchInsert_r( studioPatch_t &p, bool columns );
bool	Studio_PatchRemove_r( studioPatch_t &p, bool columns );

// map file conversion shared by maps and prefabs (StudioDoc.cpp)
void	Studio_ReadMapEntity( idMapEntity *me, studioEntityData_t &d );
idMapEntity *Studio_BuildMapEntity( const studioEntityData_t &d );

/*
===============================================================================

	Runtime entity: document data plus the render handles that show it.

===============================================================================
*/

class idStudioEntity {
public:
	studioEntityData_t		data;

	// render state, owned by idStudioScene
	qhandle_t				renderEntity;
	qhandle_t				lightDef;
	idRenderModel *			ownModel;		// brush/patch model or posed md5 mesh built for this entity
	renderEntity_t			rent;
	renderLight_t			rlight;
	// only the lights nearest the camera are in the render world
	bool					lightWanted;	// a visible light entity whose rlight is valid
	bool					lightCulled;	// beyond studio_maxLights: its lightDef is freed
	bool					lightShadowsCut;	// beyond studio_maxShadowLights: drawn without shadows
	bool					lightSpawnNoShadows;	// the light's own noShadows
	bool					geometryDirty;	// brushes/patches changed: rebuild the model
	bool					renderDirty;	// keys changed: update the render entity / light
	bool					shown;			// false while its layer is hidden

	// editor display, refreshed with the render state
	idBounds				localBounds;	// selection box in entity space
	idVec4					editorColor;
	bool					isLight;
	bool					hasModel;

							idStudioEntity( void );
							~idStudioEntity( void );

	const char *			Name( void ) const { return data.args.GetString( "name" ); }
	const char *			ClassName( void ) const { return data.args.GetString( "classname" ); }
	bool					IsWorld( void ) const { return idStr::Icmp( ClassName(), "worldspawn" ) == 0; }
	idVec3					Origin( void ) const { return data.args.GetVector( "origin" ); }
	idMat3					Axis( void ) const;
	void					SetOrigin( const idVec3 &org );
	void					SetAxis( const idMat3 &axis );
	const char *			Layer( void ) const;
	idBounds				WorldBounds( void ) const;
	void					MarkDirty( bool geometry ) { renderDirty = true; if ( geometry ) { geometryDirty = true; } }
};

/*
===============================================================================

	Undo/redo: each step stores whole-entity snapshots of everything it touched,
	before and after. Simple and robust; entities are small next to the cost of
	the operations that change them.

===============================================================================
*/

struct studioUndoEntry_t {
	int						uid;
	bool					existedBefore;
	bool					existsAfter;
	int						indexBefore;
	int						indexAfter;
	studioEntityData_t		before;
	studioEntityData_t		after;
};

struct studioUndoStep_t {
	idStr						name;
	int							time;	// Sys_Milliseconds() when it ended
	bool						mergeable;	// consecutive edits of the same field fold into one step
	idList<studioUndoEntry_t>	entries;
};

/*
===============================================================================

	Document.

===============================================================================
*/

class idStudioDoc {
public:
	idList<idStudioEntity *>	entities;						// [0] is always worldspawn
	idStr					mapName;							// "studio/untitled" style: relative to maps/, no extension; empty = never saved
	bool					modified;
	idStrList				layers;								// "Default" is always first

	// called whenever an entity was created, removed or replaced by undo/redo, so the scene can follow
	void					( *onEntityRemoved )( idStudioEntity *ent );

							idStudioDoc( void );
							~idStudioDoc( void );

	void					Clear( void );
	void					New( void );
	bool					Load( const char *name );			// name relative to maps/, extension optional
	bool					Save( const char *name );

	idStudioEntity *		World( void ) const { return entities.Num() ? entities[0] : NULL; }
	idStudioEntity *		FindByUid( int uid ) const;
	int						IndexOfUid( int uid ) const;
	idStudioEntity *		FindByName( const char *name ) const;
	idStr					UniqueName( const char *classname ) const;
	idStudioEntity *		CreateEntity( const idDict &args, int index = -1 );	// assigns a uid
	void					DeleteEntity( int uid );
	void					CollectLayers( void );
	int						NewUid( void ) { return nextUid++; }

	// undo
								// mergeable: an inspector field edit; repeated edits of the same entities within a second
							// become one undo step, so dragging a value or a colour doesn't flood the history
	void					BeginChange( const char *name, bool mergeable = false );
	void					Touch( idStudioEntity *ent );		// call before changing or deleting an entity
	void					NoteCreated( idStudioEntity *ent );	// call after creating an entity
	void					EndChange( void );
	bool					CanUndo( void ) const { return undoSteps.Num() > 0; }
	bool					CanRedo( void ) const { return redoSteps.Num() > 0; }
	const char *			UndoName( void ) const { return undoSteps.Num() ? undoSteps[ undoSteps.Num() - 1 ]->name.c_str() : ""; }
	const char *			RedoName( void ) const { return redoSteps.Num() ? redoSteps[ redoSteps.Num() - 1 ]->name.c_str() : ""; }
	void					Undo( void );
	void					Redo( void );
	void					ClearUndo( void );

private:
	int						nextUid;
	idList<studioUndoStep_t *>	undoSteps;
	idList<studioUndoStep_t *>	redoSteps;
	studioUndoStep_t *		current;
	int						changeDepth;

	void					ApplyStep( studioUndoStep_t *step, bool undo );
	studioUndoEntry_t *		FindEntry( int uid );
};

/*
===============================================================================

	Scene: the editor's own render world, kept in sync with the document.

===============================================================================
*/

class idStudioScene {
public:
	idRenderWorld *			world;

	// models whose loading raised an error (the game's
	// "different # of joints" checks, broken decls) are shown as editor boxes instead of stopping
	// the editor; errors collects the messages for the editor's Messages tab
	idStrList				failedModels;
	idStrList				errors;

							idStudioScene( void );

	void					Init( void );
	void					Shutdown( void );
	// a time limit spreads a map's first build over frames
	// creates/updates dirty entities until deadlineMs (Sys_Milliseconds, 0 = no limit); returns how many are left
	int						Sync( idStudioDoc &doc, const idStrList &hiddenLayers, int deadlineMs = 0 );
	// keeps the maxLights lights nearest viewOrg in the render
	// world, the nearest maxShadowLights of them with shadows (0 = no limit)
	// lights whose volume is outside the view (viewAxis, fovX/fovY in degrees) or farther than maxRange (0 = any)
	// are left out as well: the editor world's single area makes every light cost a test against every entity
	void					ApplyLightBudget( idStudioDoc &doc, const idVec3 &viewOrg, const idMat3 &viewAxis, float fovX, float fovY,
								float maxRange, int maxLights, int maxShadowLights );
	void					FreeEntity( idStudioEntity *ent );
	void					FreeAll( idStudioDoc &doc );
	void					UpdateEntityDisplay( idStudioEntity *ent );	// bounds/color/light flags without rendering
	idStudioEntity *		TraceModels( idStudioDoc &doc, const idVec3 &start, const idVec3 &end, float &fraction ) const;

private:
	void					BuildEntity( idStudioEntity *ent, bool visible, bool allowModel = true );	// allowModel
	idRenderModel *			BuildBrushModel( idStudioEntity *ent );
};

/*
===============================================================================

	Paint: the blend layer weights of the map (stage 4, StudioPaint.cpp).

	Brush faces keep no vertex colors through dmap, so the painted weights live in a world space
	volume saved next to the map (maps/<map>.blendpaint, see renderer/BlendLayers.h). It has its own
	undo, separate from the document's: paint strokes don't touch any entity.

===============================================================================
*/

enum studioPaintChannel_t {
	PAINT_LAYER1,
	PAINT_LAYER2,
	PAINT_LAYER3,
	PAINT_WETNESS,
	PAINT_BASE,			// takes the painted layers away again
	PAINT_CHANNEL_COUNT
};

/*
===============================================================================

	idStudioPaint

	The painted layers of a level: the volume that is being painted and whether it has to be
	saved.

===============================================================================
*/

class idStudioPaint {
public:
	blendPaintVolume_t			vol;
	bool						modified;

								idStudioPaint( void );

	bool						HasVolume( void ) const { return vol.texels.Num() > 0; }
	float						CellSize( void ) const;
	void						Clear( void );
	// area of cellSize cells over the bounds (grown when it would need more than BLEND_PAINT_MAX_CELLS)
	void						Create( const idBounds &area, float cellSize );
	// moves the painting into a new area / cell size, keeping what was painted
	void						Fit( const idBounds &area, float cellSize );
	bool						Load( const char *mapName );	// clears when the map has no painting
	bool						Save( const char *mapName );	// removes an old file when nothing is painted

	// one dab of the brush; returns false when it missed the area, else the changed cell box
	bool						Dab( const idVec3 &center, float radius, float strength, float hardness,
								studioPaintChannel_t channel, bool erase, int mins[3], int maxs[3] );
	void						Fill( studioPaintChannel_t channel, bool erase );	// the whole area at once

	void						PushUndo( void );				// call before a stroke
	bool						Undo( void );
	bool						Redo( void );
	bool						CanUndo( void ) const { return undo.Num() > 0; }
	bool						CanRedo( void ) const { return redo.Num() > 0; }
	void						ClearUndo( void );

private:
	idList<blendPaintVolume_t>	undo;
	idList<blendPaintVolume_t>	redo;

	void						ApplyCell( byte *cell, float amount, studioPaintChannel_t channel, bool erase ) const;
};

/*
===============================================================================

	Material and FX editors (StudioMaterialEditor.cpp, StudioFxEditor.cpp).

	Both are floating windows of the Studio UI. Each renders its live preview into its own small
	render world with idStudioPreview (StudioPreview.cpp), which Studio_DrawScene() captures into an
	image before the editor's frame is drawn, the same way the asset browser previews models.

===============================================================================
*/

class idMaterial;

/*
===============================================================================

	idStudioPreview

	A small render world that shows one model or material in a window of the editor.

===============================================================================
*/

class idStudioPreview {
public:
	float					yaw, pitch, zoom;
	idVec3					lightColor;
	int						startTime;		// com_frameTime the shown model's time starts from

							idStudioPreview( const char *imageName );

	// model NULL clears the preview; the entity is rebuilt on the next Render(), so call this again
	// whenever the model's decl changed (particle counts and materials are cached per entity)
	void					SetModel( idRenderModel *model, const idMaterial *customShader, bool reframe );
	void					DropModel( void );		// now, not at the next Render(): before the model is freed
	void					Restart( void );
	void					Free( void );
	void					Render( void );	// from Studio_DrawScene(), only when the widget asked for it
	void					DrawWidget( float size, const char *emptyText );	// ImGui image, drag to turn, wheel to zoom

private:
	idStr					imageName;
	idRenderWorld *			world;
	qhandle_t				entity;
	qhandle_t				light;
	idRenderModel *			model;
	const idMaterial *		customShader;
	bool					modelDirty;
	idBounds				frame;			// what the camera frames: the model's bounds when it was set
	bool					wanted;
	bool					ready;
};

void		StudioMaterialEditor_Open( const char *materialName );	// NULL or "" = keep what is being edited
bool		StudioMaterialEditor_IsOpen( void );
bool		StudioMaterialEditor_HasFocus( void );	// keeps Studio's shortcuts off the map while typing here
void		StudioMaterialEditor_Draw( void );
void		StudioMaterialEditor_RenderPreview( void );
void		StudioMaterialEditor_ReleasePreview( void );	// leaving Studio: frees the render world, keeps the edits
void		StudioMaterialEditor_Shutdown( void );

void		StudioFxEditor_Open( const char *particleName );		// NULL or "" = keep the current one
bool		StudioFxEditor_IsOpen( void );
bool		StudioFxEditor_HasFocus( void );
void		StudioFxEditor_Draw( void );
void		StudioFxEditor_RenderPreview( void );
void		StudioFxEditor_ReleasePreview( void );
void		StudioFxEditor_Shutdown( void );

// what the editors use from the main editor (Studio.cpp)
void		Studio_Message( bool error, const char *fmt, ... ) id_attribute((format(printf,2,3)));
const char *Studio_PickedMaterial( void );
void		Studio_SetPickedMaterial( const char *material );
void		Studio_ApplyMaterialToSelection( const char *material );
void		Studio_MaterialsChanged( void );		// the material browser lists a new material
void		Studio_PlaceParticle( const char *name );
void		Studio_ParticleChanged( const char *name );	// rebuilds the map's emitters that show it
// the FX editor's ember and spark tests go into the 3D view's world
idRenderWorld *Studio_SceneWorld( void );			// NULL while Studio isn't editing
idVec3		Studio_CameraOrigin( void );
idVec3		Studio_TestEffectPoint( bool onFloor );	// in front of the camera, dropped to the floor below if asked

// the "GPU Embers & Sparks" page of the FX editor (StudioGpuFx.cpp)
void		StudioGpuFx_DrawPage( void );
void		StudioGpuFx_Frame( void );		// every editor frame: keeps the test monster burning
void		StudioGpuFx_Release( void );		// leaving Studio: the test effects go
void		StudioGpuFx_Shutdown( void );

// an ImGui text field, or a text box when multiline, that edits an idStr of any length (StudioPreview.cpp)
bool		Studio_InputString( const char *label, idStr &value, bool multiline = false, float height = 0.0f, int imguiInputTextFlags = 0 );


#endif /* !__STUDIO_LOCAL_H__ */
