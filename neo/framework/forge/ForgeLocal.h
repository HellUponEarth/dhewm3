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

#ifndef __FORGE_LOCAL_H__
#define __FORGE_LOCAL_H__

// Code Modification - Forge Editor
// Internal types shared by the Forge editor's source files (document, scene and UI).
// Nothing outside framework/forge/ includes this; the engine only uses Forge.h.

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
#include "renderer/BlendLayers.h"	// Code Modification - Forge Editor: paint volume (stage 4)

class idRenderModel;

/*
===============================================================================

	Document data. Everything in forgeEntityData_t is plain value data so a whole
	entity can be copied for undo/redo. Brush planes and patch vertices are kept
	in the same space the .map file uses: relative to the entity's "origin" key
	(worldspawn has no origin, so its brushes are in world space). The entity's
	"rotation"/"angle" is applied on top when rendering, exactly as the game does
	with the models dmap builds from them.

===============================================================================
*/

struct forgeBrushSide_t {
	idPlane					plane;			// entity-local; the normal points out of the brush
	idVec3					texMat[2];		// Doom 3 brush primitive texture matrix
	idStr					material;
};

class forgeBrush {
public:
	idList<forgeBrushSide_t> sides;
	idDict					epairs;			// primitive key/values, kept for a lossless round trip

	// derived from the sides by BuildWindings(), not saved
	idList<idWinding>		windings;		// one per side (may be empty for a redundant side), entity-local
	idBounds				bounds;			// entity-local

	void					BuildWindings( void );
	bool					IsValid( void ) const { return !bounds.IsCleared(); }
							// ray in entity-local space; returns the distance along dir (dir is unit length)
	bool					RayIntersection( const idVec3 &start, const idVec3 &dir, float &dist ) const;
							// moveGeometry = false only shifts the textures (used when the owning entity's origin moves)
	void					Translate( const idVec3 &delta, bool moveGeometry, bool textureLock );
	void					Transform( const idVec3 &pivot, const idMat3 &linear );	// any invertible linear map around pivot
};

struct forgePatch_t {
	idStr					material;
	int						width;
	int						height;
	idList<idDrawVert>		verts;			// width * height control points, entity-local
	bool					explicitSubdivisions;
	int						horzSubdivisions;
	int						vertSubdivisions;
	idDict					epairs;			// primitive key/values (rarely used, kept for a lossless round trip)
};

struct forgeEntityData_t {
	int						uid;			// stable id inside this editing session (not saved)
	idDict					args;
	idList<forgeBrush>		brushes;
	idList<forgePatch_t>	patches;
};

/*
===============================================================================

	Brush tools (ForgeBrush.cpp, stage 2). All of them work in the brush's own
	entity space.

===============================================================================
*/

struct forgeTexParams_t {
	float					sizeS, sizeT;	// world units per texture repeat (negative = mirrored)
	float					rotation;		// degrees
	float					offsetS, offsetT;	// in repeats
};

enum forgeShape_t {
	SHAPE_BOX,
	SHAPE_CYLINDER,
	SHAPE_CONE,
	SHAPE_PYRAMID,
	SHAPE_WEDGE,
	SHAPE_SPHERE,
	SHAPE_COUNT
};

bool	Forge_BrushIsValid( const forgeBrush &b );
void	Forge_CleanBrush( forgeBrush &b );
void	Forge_BrushPoints( const forgeBrush &b, idList<idVec3> &pts );
void	Forge_DefaultTexMat( idVec3 texMat[2], float size );
void	Forge_TexMatToParams( const idVec3 texMat[2], forgeTexParams_t &p );
void	Forge_ParamsToTexMat( const forgeTexParams_t &p, idVec3 texMat[2] );
void	Forge_FitTexture( forgeBrush &b, int side, float repeatS, float repeatT, const idVec3 &origin );
bool	Forge_BrushFromPoints( const idList<idVec3> &pts, const forgeBrush *texSource, const char *material, forgeBrush &out );
bool	Forge_ClipBrush( const forgeBrush &in, const idPlane &plane, bool keepFront, const char *capMaterial, forgeBrush &out );
bool	Forge_BrushCrossesPlane( const forgeBrush &b, const idPlane &plane );
bool	Forge_SubtractBrush( const forgeBrush &target, const forgeBrush &cutter, idList<forgeBrush> &fragments );
void	Forge_HollowBrush( const forgeBrush &b, float thickness, idList<forgeBrush> &walls );
bool	Forge_MakeShape( forgeShape_t shape, const idBounds &bounds, int upAxis, int numSides, const char *material, forgeBrush &out );
bool	Forge_MoveBrushPoints( const forgeBrush &in, const idList<idVec3> &points, const idVec3 &delta, forgeBrush &out );

/*
===============================================================================

	Patch tools (ForgePatch.cpp, stage 3). Control points in the patch's own space.

===============================================================================
*/

enum forgePatchShape_t {
	PATCH_PLANE,
	PATCH_CYLINDER,
	PATCH_CONE,
	PATCH_BEVEL,		// quarter pipe rounding the +a0/+a1 corner of the bounds
	PATCH_ENDCAP,		// half pipe (arch) over the bounds
	PATCH_SHAPE_COUNT
};

bool	Forge_MakePatch( forgePatchShape_t shape, const idBounds &bounds, int upAxis, int planeSize, const char *material, forgePatch_t &out );
void	Forge_PatchNaturalTexture( forgePatch_t &p, float unitsPerRepeat );
void	Forge_PatchFitTexture( forgePatch_t &p, float repeatS, float repeatT );
void	Forge_PatchInvert( forgePatch_t &p );
void	Forge_PatchCaps( const forgePatch_t &p, idList<forgePatch_t> &caps );
void	Forge_PatchThicken( const forgePatch_t &p, float thickness, bool seams, idList<forgePatch_t> &out );
bool	Forge_PatchInsert( forgePatch_t &p, bool columns );
bool	Forge_PatchRemove( forgePatch_t &p, bool columns );

// map file conversion shared by maps and prefabs (ForgeDoc.cpp)
void	Forge_ReadMapEntity( idMapEntity *me, forgeEntityData_t &d );
idMapEntity *Forge_BuildMapEntity( const forgeEntityData_t &d );

/*
===============================================================================

	Runtime entity: document data plus the render handles that show it.

===============================================================================
*/

class forgeEntity {
public:
							forgeEntity( void );
							~forgeEntity( void );

	forgeEntityData_t		data;

	// render state, owned by forgeScene
	qhandle_t				renderEntity;
	qhandle_t				lightDef;
	idRenderModel *			ownModel;		// brush/patch model or posed md5 mesh built for this entity
	renderEntity_t			rent;
	renderLight_t			rlight;
	bool					geometryDirty;	// brushes/patches changed: rebuild the model
	bool					renderDirty;	// keys changed: update the render entity / light
	bool					shown;			// false while its layer is hidden

	// editor display, refreshed with the render state
	idBounds				localBounds;	// selection box in entity space
	idVec4					editorColor;
	bool					isLight;
	bool					hasModel;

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

struct forgeUndoEntry_t {
	int						uid;
	bool					existedBefore;
	bool					existsAfter;
	int						indexBefore;
	int						indexAfter;
	forgeEntityData_t		before;
	forgeEntityData_t		after;
};

struct forgeUndoStep_t {
	idStr					name;
	int						time;			// Sys_Milliseconds() when it ended
	bool					mergeable;		// consecutive edits of the same field fold into one step
	idList<forgeUndoEntry_t> entries;
};

/*
===============================================================================

	Document.

===============================================================================
*/

class forgeDoc {
public:
							forgeDoc( void );
							~forgeDoc( void );

	idList<forgeEntity *>	entities;		// [0] is always worldspawn
	idStr					mapName;		// "forge/untitled" style: relative to maps/, no extension; empty = never saved
	bool					modified;
	idStrList				layers;			// "Default" is always first

	void					Clear( void );
	void					New( void );
	bool					Load( const char *name );	// name relative to maps/, extension optional
	bool					Save( const char *name );

	forgeEntity *			World( void ) const { return entities.Num() ? entities[0] : NULL; }
	forgeEntity *			FindByUid( int uid ) const;
	int						IndexOfUid( int uid ) const;
	forgeEntity *			FindByName( const char *name ) const;
	idStr					UniqueName( const char *classname ) const;
	forgeEntity *			CreateEntity( const idDict &args, int index = -1 );	// assigns a uid
	void					DeleteEntity( int uid );
	void					CollectLayers( void );
	int						NewUid( void ) { return nextUid++; }

	// undo
								// mergeable: an inspector field edit; repeated edits of the same entities within a second
							// become one undo step, so dragging a value or a colour doesn't flood the history
	void					BeginChange( const char *name, bool mergeable = false );
	void					Touch( forgeEntity *ent );		// call before changing or deleting an entity
	void					NoteCreated( forgeEntity *ent );	// call after creating an entity
	void					EndChange( void );
	bool					CanUndo( void ) const { return undoSteps.Num() > 0; }
	bool					CanRedo( void ) const { return redoSteps.Num() > 0; }
	const char *			UndoName( void ) const { return undoSteps.Num() ? undoSteps[ undoSteps.Num() - 1 ]->name.c_str() : ""; }
	const char *			RedoName( void ) const { return redoSteps.Num() ? redoSteps[ redoSteps.Num() - 1 ]->name.c_str() : ""; }
	void					Undo( void );
	void					Redo( void );
	void					ClearUndo( void );

	// called whenever an entity was created, removed or replaced by undo/redo, so the scene can follow
	void					( *onEntityRemoved )( forgeEntity *ent );

private:
	int						nextUid;
	idList<forgeUndoStep_t *> undoSteps;
	idList<forgeUndoStep_t *> redoSteps;
	forgeUndoStep_t *		current;
	int						changeDepth;

	void					ApplyStep( forgeUndoStep_t *step, bool undo );
	forgeUndoEntry_t *		FindEntry( int uid );
};

/*
===============================================================================

	Scene: the editor's own render world, kept in sync with the document.

===============================================================================
*/

class forgeScene {
public:
							forgeScene( void );

	idRenderWorld *			world;

	void					Init( void );
	void					Shutdown( void );
	void					Sync( forgeDoc &doc, const idStrList &hiddenLayers );	// creates/updates dirty entities
	void					FreeEntity( forgeEntity *ent );
	void					FreeAll( forgeDoc &doc );
	void					UpdateEntityDisplay( forgeEntity *ent );	// bounds/color/light flags without rendering
	forgeEntity *			TraceModels( forgeDoc &doc, const idVec3 &start, const idVec3 &end, float &fraction ) const;

private:
	void					BuildEntity( forgeEntity *ent, bool visible );
	idRenderModel *			BuildBrushModel( forgeEntity *ent );
};

/*
===============================================================================

	Paint: the blend layer weights of the map (stage 4, ForgePaint.cpp).

	Brush faces keep no vertex colors through dmap, so the painted weights live in a world space
	volume saved next to the map (maps/<map>.blendpaint, see renderer/BlendLayers.h). It has its own
	undo, separate from the document's: paint strokes don't touch any entity.

===============================================================================
*/

enum forgePaintChannel_t {
	PAINT_LAYER1,
	PAINT_LAYER2,
	PAINT_LAYER3,
	PAINT_WETNESS,
	PAINT_BASE,			// takes the painted layers away again
	PAINT_CHANNEL_COUNT
};

class forgePaint {
public:
							forgePaint( void );

	blendPaintVolume_t		vol;
	bool					modified;

	bool					HasVolume( void ) const { return vol.texels.Num() > 0; }
	float					CellSize( void ) const;
	void					Clear( void );
	// area of cellSize cells over the bounds (grown when it would need more than BLEND_PAINT_MAX_CELLS)
	void					Create( const idBounds &area, float cellSize );
	// moves the painting into a new area / cell size, keeping what was painted
	void					Fit( const idBounds &area, float cellSize );
	bool					Load( const char *mapName );	// clears when the map has no painting
	bool					Save( const char *mapName );	// removes an old file when nothing is painted

	// one dab of the brush; returns false when it missed the area, else the changed cell box
	bool					Dab( const idVec3 &center, float radius, float strength, float hardness,
								forgePaintChannel_t channel, bool erase, int mins[3], int maxs[3] );
	void					Fill( forgePaintChannel_t channel, bool erase );	// the whole area at once

	void					PushUndo( void );	// call before a stroke
	bool					Undo( void );
	bool					Redo( void );
	bool					CanUndo( void ) const { return undo.Num() > 0; }
	bool					CanRedo( void ) const { return redo.Num() > 0; }
	void					ClearUndo( void );

private:
	idList<blendPaintVolume_t> undo;
	idList<blendPaintVolume_t> redo;

	void					ApplyCell( byte *cell, float amount, forgePaintChannel_t channel, bool erase ) const;
};

// End of Code Modification - Forge Editor

#endif /* !__FORGE_LOCAL_H__ */
