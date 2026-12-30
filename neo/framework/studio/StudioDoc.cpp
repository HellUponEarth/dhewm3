/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Studio's map document: brush geometry helpers, .map load/save and undo/redo.

#include "framework/studio/StudioLocal.h"

#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "sys/sys_public.h"

/*
===============================================================================

	idStudioBrush

===============================================================================
*/

/*
====================
idStudioBrush::BuildWindings

	Same construction dmap uses (CreateBrushWindings): start with a huge polygon on
	each side's plane and clip it by every other side, keeping what is behind it.
====================
*/
void idStudioBrush::BuildWindings( void ) {
	windings.SetNum( sides.Num() );
	bounds.Clear();

	for ( int i = 0; i < sides.Num(); i++ ) {
		idWinding &w = windings[i];
		w.BaseForPlane( sides[i].plane );
		for ( int j = 0; j < sides.Num() && w.GetNumPoints(); j++ ) {
			if ( i == j ) {
				continue;
			}
			// a side that is exactly the back of this one clips everything away
			if ( sides[i].plane.Normal() * sides[j].plane.Normal() < -0.9999f
					&& idMath::Fabs( sides[i].plane.Dist() + sides[j].plane.Dist() ) < 0.01f ) {
				continue;
			}
			if ( !w.ClipInPlace( -sides[j].plane, 0.0f ) ) {
				w.Clear();
			}
		}
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			bounds.AddPoint( w[k].ToVec3() );
		}
	}
}

/*
====================
idStudioBrush::RayIntersection

	Ray against the convex volume: the latest entering plane and earliest leaving
	plane bound the inside interval (standard slab test on the brush planes).
====================
*/
bool idStudioBrush::RayIntersection( const idVec3 &start, const idVec3 &dir, float &dist ) const {
	float enter = -idMath::INFINITY;
	float leave = idMath::INFINITY;

	if ( !IsValid() ) {
		return false;
	}
	for ( int i = 0; i < sides.Num(); i++ ) {
		const idPlane &p = sides[i].plane;
		const float d = p.Distance( start );
		const float denom = p.Normal() * dir;
		if ( idMath::Fabs( denom ) < 1e-6f ) {
			if ( d > 0.0f ) {
				return false;	// parallel and outside
			}
			continue;
		}
		const float t = -d / denom;
		if ( denom < 0.0f ) {
			if ( t > enter ) {
				enter = t;
			}
		} else {
			if ( t < leave ) {
				leave = t;
			}
		}
		if ( enter > leave ) {
			return false;
		}
	}
	if ( leave < 0.0f ) {
		return false;
	}
	dist = enter > 0.0f ? enter : 0.0f;
	return true;
}

/*
====================
idStudioBrush::Translate

	Texture coordinates of brush faces come from world-space texture vectors
	(st = worldPos . v + offset, see idMapBrushSide::GetTextureVectors), so moving
	a face shifts its texture unless the offsets are compensated: texture lock.
====================
*/
void idStudioBrush::Translate( const idVec3 &delta, bool moveGeometry, bool textureLock ) {
	for ( int i = 0; i < sides.Num(); i++ ) {
		studioBrushSide_t &s = sides[i];
		if ( textureLock ) {
			idMapBrushSide tmp;
			idVec4 v[2];
			tmp.SetPlane( s.plane );
			tmp.SetTextureMatrix( s.texMat );
			tmp.GetTextureVectors( v );
			s.texMat[0][2] -= delta * v[0].ToVec3();
			s.texMat[1][2] -= delta * v[1].ToVec3();
		}
		if ( moveGeometry ) {
			s.plane.TranslateSelf( delta );
		}
	}
	if ( moveGeometry ) {
		BuildWindings();
	}
}

/*
====================
idStudioBrush::Transform

	Applies p' = pivot + ( p - pivot ) * linear to the volume. Planes transform with
	the inverse of the map (normals) so non-uniform scales and mirrors stay exact.
	Textures are re-projected (no texture lock for rotation/scale yet).
====================
*/
void idStudioBrush::Transform( const idVec3 &pivot, const idMat3 &linear ) {
	idMat3 inv = linear;
	if ( !inv.InverseFastSelf() ) {
		return;
	}
	for ( int i = 0; i < sides.Num(); i++ ) {
		idPlane &p = sides[i].plane;
		const idVec3 n = p.Normal();
		// p' . n' + d' = 0 with p = pivot + ( p' - pivot ) * inv  =>  n' = inv * n
		idVec3 nn = inv * n;
		const float len = nn.Normalize();
		if ( len < 1e-8f ) {
			continue;
		}
		const float d = ( n * pivot + p[3] ) / len - nn * pivot;
		p.SetNormal( nn );
		p[3] = d;
	}
	BuildWindings();
}

/*
===============================================================================

	idStudioEntity

===============================================================================
*/

/*
====================
idStudioEntity::idStudioEntity
====================
*/
idStudioEntity::idStudioEntity( void ) {
	data.uid = 0;
	renderEntity = -1;
	lightDef = -1;
	ownModel = NULL;
	memset( &rent, 0, sizeof( rent ) );
	memset( &rlight, 0, sizeof( rlight ) );
	lightWanted = false;
	lightCulled = false;
	lightShadowsCut = false;
	lightSpawnNoShadows = false;
	geometryDirty = true;
	renderDirty = true;
	shown = true;
	localBounds = idBounds( idVec3( -8, -8, -8 ), idVec3( 8, 8, 8 ) );
	editorColor = idVec4( 0.4f, 0.8f, 1.0f, 1.0f );
	isLight = false;
	hasModel = false;
}

/*
====================
idStudioEntity::~idStudioEntity
====================
*/
idStudioEntity::~idStudioEntity( void ) {
	// render handles are freed by idStudioScene::FreeEntity before deletion
}

/*
====================
idStudioEntity::Axis
====================
*/
idMat3 idStudioEntity::Axis( void ) const {
	idMat3 axis;
	if ( data.args.GetMatrix( "rotation", "1 0 0 0 1 0 0 0 1", axis ) ) {
		return axis;
	}
	const float angle = data.args.GetFloat( "angle" );
	if ( angle != 0.0f ) {
		return idAngles( 0.0f, angle, 0.0f ).ToMat3();
	}
	return mat3_identity;
}

/*
====================
idStudioEntity::SetOrigin
====================
*/
void idStudioEntity::SetOrigin( const idVec3 &org ) {
	data.args.SetVector( "origin", org );
}

/*
====================
idStudioEntity::SetAxis

	Writes "angle" when the rotation is a pure yaw (what the game and mappers
	expect for most point entities), "rotation" otherwise, never both.
====================
*/
void idStudioEntity::SetAxis( const idMat3 &axis ) {
	if ( idMath::Fabs( axis[2][2] - 1.0f ) < 1e-4f ) {
		float yaw = RAD2DEG( idMath::ATan16( axis[0][1], axis[0][0] ) );
		yaw = idMath::AngleNormalize360( yaw );
		if ( idMath::Fabs( yaw ) < 0.01f || idMath::Fabs( yaw - 360.0f ) < 0.01f ) {
			data.args.Delete( "angle" );
		} else {
			data.args.SetFloat( "angle", yaw );
		}
		data.args.Delete( "rotation" );
	} else {
		data.args.Delete( "angle" );
		data.args.Set( "rotation", va( "%f %f %f %f %f %f %f %f %f",
			axis[0][0], axis[0][1], axis[0][2],
			axis[1][0], axis[1][1], axis[1][2],
			axis[2][0], axis[2][1], axis[2][2] ) );
	}
}

/*
====================
idStudioEntity::Layer
====================
*/
const char *idStudioEntity::Layer( void ) const {
	return data.args.GetString( "studio_layer", "Default" );
}

/*
====================
idStudioEntity::WorldBounds
====================
*/
idBounds idStudioEntity::WorldBounds( void ) const {
	idBounds b;
	if ( IsWorld() ) {
		b.Clear();
		for ( int i = 0; i < data.brushes.Num(); i++ ) {
			if ( data.brushes[i].IsValid() ) {
				b.AddBounds( data.brushes[i].bounds );
			}
		}
		return b;
	}
	b.FromTransformedBounds( localBounds, Origin(), Axis() );
	return b;
}

/*
===============================================================================

	idStudioDoc

===============================================================================
*/

/*
====================
idStudioDoc::idStudioDoc
====================
*/
idStudioDoc::idStudioDoc( void ) {
	modified = false;
	nextUid = 1;
	current = NULL;
	changeDepth = 0;
	onEntityRemoved = NULL;
}

/*
====================
idStudioDoc::~idStudioDoc
====================
*/
idStudioDoc::~idStudioDoc( void ) {
	Clear();
}

/*
====================
idStudioDoc::Clear
====================
*/
void idStudioDoc::Clear( void ) {
	for ( int i = 0; i < entities.Num(); i++ ) {
		if ( onEntityRemoved ) {
			onEntityRemoved( entities[i] );
		}
		delete entities[i];
	}
	entities.Clear();
	ClearUndo();
	layers.Clear();
	mapName.Clear();
	modified = false;
}

/*
====================
idStudioDoc::New
====================
*/
void idStudioDoc::New( void ) {
	Clear();
	idDict args;
	args.Set( "classname", "worldspawn" );
	CreateEntity( args );
	CollectLayers();
}

/*
====================
ConvertBrush
====================
*/
static void ConvertBrush( idMapBrush *mb, idStudioBrush &b ) {
	b.epairs = mb->epairs;
	b.sides.SetNum( mb->GetNumSides() );
	for ( int i = 0; i < mb->GetNumSides(); i++ ) {
		idMapBrushSide *ms = mb->GetSide( i );
		b.sides[i].plane = ms->GetPlane();
		ms->GetTextureMatrix( b.sides[i].texMat[0], b.sides[i].texMat[1] );
		b.sides[i].material = ms->GetMaterial();
	}
	b.BuildWindings();
}

/*
====================
ConvertPatch
====================
*/
static void ConvertPatch( idMapPatch *mp, studioPatch_t &p ) {
	p.epairs = mp->epairs;
	p.material = mp->GetMaterial();
	p.width = mp->GetWidth();
	p.height = mp->GetHeight();
	p.explicitSubdivisions = mp->GetExplicitlySubdivided();
	p.horzSubdivisions = mp->GetHorzSubdivisions();
	p.vertSubdivisions = mp->GetVertSubdivisions();
	p.verts.SetNum( p.width * p.height );
	for ( int i = 0; i < p.verts.Num(); i++ ) {
		p.verts[i] = ( *mp )[i];
	}
}

/*
====================
RenameLegacyKeys

	The editor was called Forge before; maps and prefabs saved
	then carry its layer and group keys under the old names
====================
*/
static void RenameLegacyKeys( idDict &dict ) {
	static const char *keys[2][2] = { { "forge_layer", "studio_layer" }, { "forge_group", "studio_group" } };
	for ( int i = 0; i < 2; i++ ) {
		const idKeyValue *kv = dict.FindKey( keys[i][0] );
		if ( kv ) {
			if ( !dict.FindKey( keys[i][1] ) ) {
				dict.Set( keys[i][1], kv->GetValue() );
			}
			dict.Delete( keys[i][0] );
		}
	}
}

/*
====================
Studio_ReadMapEntity

	One map entity (key/values, brushes, patches) into document data; the uid is left alone
====================
*/
void Studio_ReadMapEntity( idMapEntity *me, studioEntityData_t &d ) {
	d.args = me->epairs;
	RenameLegacyKeys( d.args );
	d.brushes.Clear();
	d.patches.Clear();
	for ( int j = 0; j < me->GetNumPrimitives(); j++ ) {
		idMapPrimitive *prim = me->GetPrimitive( j );
		if ( prim->GetType() == idMapPrimitive::TYPE_BRUSH ) {
			ConvertBrush( static_cast<idMapBrush *>( prim ), d.brushes.Alloc() );
			RenameLegacyKeys( d.brushes[ d.brushes.Num() - 1 ].epairs );
		} else if ( prim->GetType() == idMapPrimitive::TYPE_PATCH ) {
			ConvertPatch( static_cast<idMapPatch *>( prim ), d.patches.Alloc() );
		}
	}
}

/*
====================
Studio_BuildMapEntity

	Document data back to a map entity, for saving maps and prefabs
====================
*/
idMapEntity *Studio_BuildMapEntity( const studioEntityData_t &d ) {
	idMapEntity *me = new idMapEntity();
	me->epairs = d.args;
	for ( int j = 0; j < d.brushes.Num(); j++ ) {
		const idStudioBrush &b = d.brushes[j];
		idMapBrush *mb = new idMapBrush();
		mb->epairs = b.epairs;
		for ( int k = 0; k < b.sides.Num(); k++ ) {
			idMapBrushSide *ms = new idMapBrushSide();
			ms->SetPlane( b.sides[k].plane );
			ms->SetTextureMatrix( b.sides[k].texMat );
			ms->SetMaterial( b.sides[k].material );
			mb->AddSide( ms );
		}
		me->AddPrimitive( mb );
	}
	for ( int j = 0; j < d.patches.Num(); j++ ) {
		const studioPatch_t &p = d.patches[j];
		idMapPatch *mp = new idMapPatch( p.width, p.height );
		mp->SetSize( p.width, p.height );
		mp->epairs = p.epairs;
		mp->SetMaterial( p.material );
		mp->SetExplicitlySubdivided( p.explicitSubdivisions );
		mp->SetHorzSubdivisions( p.horzSubdivisions );
		mp->SetVertSubdivisions( p.vertSubdivisions );
		for ( int k = 0; k < p.verts.Num(); k++ ) {
			( *mp )[k] = p.verts[k];
		}
		me->AddPrimitive( mp );
	}
	return me;
}

/*
====================
idStudioDoc::Load

	Uses idMapFile so Studio reads exactly what dmap and the game read
	(brushDef2/3, Quake 3 brushes, patchDef2/3, primitive epairs).
====================
*/
bool idStudioDoc::Load( const char *name ) {
	idStr path = name;
	path.BackSlashesToSlashes();
	path.StripFileExtension();
	if ( path.Icmpn( "maps/", 5 ) == 0 ) {
		path = path.Right( path.Length() - 5 );
	}

	idMapFile mapFile;
	if ( !mapFile.Parse( idStr( "maps/" ) + path, true, false ) ) {
		common->Warning( "Studio: couldn't load maps/%s.map", path.c_str() );
		return false;
	}

	Clear();
	for ( int i = 0; i < mapFile.GetNumEntities(); i++ ) {
		idMapEntity *me = mapFile.GetEntity( i );
		idStudioEntity *ent = CreateEntity( me->epairs );
		Studio_ReadMapEntity( me, ent->data );
	}

	// a map without worldspawn (or with it not first) still gets one in slot 0
	if ( !entities.Num() || !entities[0]->IsWorld() ) {
		int worldIndex = -1;
		for ( int i = 0; i < entities.Num(); i++ ) {
			if ( entities[i]->IsWorld() ) {
				worldIndex = i;
				break;
			}
		}
		if ( worldIndex > 0 ) {
			idStudioEntity *w = entities[worldIndex];
			entities.RemoveIndex( worldIndex );
			entities.Insert( w, 0 );
		} else if ( worldIndex < 0 ) {
			idDict args;
			args.Set( "classname", "worldspawn" );
			CreateEntity( args, 0 );
		}
	}

	mapName = path;
	modified = false;
	CollectLayers();
	common->Printf( "Studio: loaded maps/%s.map (%d entities)\n", path.c_str(), entities.Num() );
	return true;
}

/*
====================
idStudioDoc::Save

	Keeps one backup of the file as it was before this editor session first
	overwrote it (<name>.map.studiobak), so a bad save never loses a map.
====================
*/
bool idStudioDoc::Save( const char *name ) {
	static idStrList backedUp;

	idStr path = name;
	path.BackSlashesToSlashes();
	path.StripFileExtension();
	if ( path.Icmpn( "maps/", 5 ) == 0 ) {
		path = path.Right( path.Length() - 5 );
	}
	if ( !path.Length() ) {
		return false;
	}
	idStr qpath = idStr( "maps/" ) + path + ".map";

	if ( backedUp.FindIndex( qpath ) < 0 ) {
		void *buffer = NULL;
		const int len = fileSystem->ReadFile( qpath, &buffer );
		if ( len > 0 && buffer ) {
			fileSystem->WriteFile( qpath + ".studiobak", buffer, len, "fs_devpath" );
			common->Printf( "Studio: backed up the previous %s as %s.studiobak\n", qpath.c_str(), qpath.c_str() );
		}
		if ( buffer ) {
			fileSystem->FreeFile( buffer );
		}
		backedUp.Append( qpath );
	}

	idMapFile mapFile;
	for ( int i = 0; i < entities.Num(); i++ ) {
		mapFile.AddEntity( Studio_BuildMapEntity( entities[i]->data ) );
	}

	if ( !mapFile.Write( idStr( "maps/" ) + path, ".map", true ) ) {
		return false;
	}
	mapName = path;
	modified = false;
	return true;
}

/*
====================
idStudioDoc::FindByUid
====================
*/
idStudioEntity *idStudioDoc::FindByUid( int uid ) const {
	for ( int i = 0; i < entities.Num(); i++ ) {
		if ( entities[i]->data.uid == uid ) {
			return entities[i];
		}
	}
	return NULL;
}

/*
====================
idStudioDoc::IndexOfUid
====================
*/
int idStudioDoc::IndexOfUid( int uid ) const {
	for ( int i = 0; i < entities.Num(); i++ ) {
		if ( entities[i]->data.uid == uid ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idStudioDoc::FindByName
====================
*/
idStudioEntity *idStudioDoc::FindByName( const char *name ) const {
	for ( int i = 0; i < entities.Num(); i++ ) {
		if ( idStr::Icmp( entities[i]->Name(), name ) == 0 ) {
			return entities[i];
		}
	}
	return NULL;
}

/*
====================
idStudioDoc::UniqueName
====================
*/
idStr idStudioDoc::UniqueName( const char *classname ) const {
	const idStr base = classname;
	// "info_player_start" -> "info_player_start_1", like the game's GetUniqueEntityName
	for ( int n = 1; ; n++ ) {
		idStr name = va( "%s_%d", base.c_str(), n );
		if ( !FindByName( name ) ) {
			return name;
		}
	}
}

/*
====================
idStudioDoc::CreateEntity
====================
*/
idStudioEntity *idStudioDoc::CreateEntity( const idDict &args, int index ) {
	idStudioEntity *ent = new idStudioEntity();
	ent->data.uid = NewUid();
	ent->data.args = args;
	if ( index < 0 || index > entities.Num() ) {
		entities.Append( ent );
	} else {
		entities.Insert( ent, index );
	}
	return ent;
}

/*
====================
idStudioDoc::DeleteEntity
====================
*/
void idStudioDoc::DeleteEntity( int uid ) {
	const int index = IndexOfUid( uid );
	if ( index <= 0 ) {
		return;	// never delete worldspawn
	}
	idStudioEntity *ent = entities[index];
	if ( onEntityRemoved ) {
		onEntityRemoved( ent );
	}
	entities.RemoveIndex( index );
	delete ent;
}

/*
====================
idStudioDoc::CollectLayers
====================
*/
void idStudioDoc::CollectLayers( void ) {
	if ( layers.FindIndex( "Default" ) < 0 ) {
		layers.Insert( "Default", 0 );
	}
	for ( int i = 0; i < entities.Num(); i++ ) {
		const idStr layer = entities[i]->Layer();
		if ( layers.FindIndex( layer ) < 0 ) {
			layers.Append( layer );
		}
	}
}

/*
===============================================================================

	Undo / redo

===============================================================================
*/

/*
====================
idStudioDoc::ClearUndo
====================
*/
void idStudioDoc::ClearUndo( void ) {
	undoSteps.DeleteContents( true );
	redoSteps.DeleteContents( true );
	delete current;
	current = NULL;
	changeDepth = 0;
}

/*
====================
idStudioDoc::BeginChange
====================
*/
void idStudioDoc::BeginChange( const char *name, bool mergeable ) {
	if ( changeDepth++ > 0 ) {
		return;	// nested: everything goes into the outermost step
	}
	current = new studioUndoStep_t;
	current->name = name;
	current->mergeable = mergeable;
	current->time = 0;
}

/*
====================
idStudioDoc::FindEntry
====================
*/
studioUndoEntry_t *idStudioDoc::FindEntry( int uid ) {
	if ( !current ) {
		return NULL;
	}
	for ( int i = 0; i < current->entries.Num(); i++ ) {
		if ( current->entries[i].uid == uid ) {
			return &current->entries[i];
		}
	}
	return NULL;
}

/*
====================
idStudioDoc::Touch
====================
*/
void idStudioDoc::Touch( idStudioEntity *ent ) {
	if ( !current || !ent || FindEntry( ent->data.uid ) ) {
		return;
	}
	studioUndoEntry_t &e = current->entries.Alloc();
	e.uid = ent->data.uid;
	e.existedBefore = true;
	e.existsAfter = true;
	e.indexBefore = IndexOfUid( ent->data.uid );
	e.indexAfter = e.indexBefore;
	e.before = ent->data;
	modified = true;
}

/*
====================
idStudioDoc::NoteCreated
====================
*/
void idStudioDoc::NoteCreated( idStudioEntity *ent ) {
	if ( !current || !ent || FindEntry( ent->data.uid ) ) {
		return;
	}
	studioUndoEntry_t &e = current->entries.Alloc();
	e.uid = ent->data.uid;
	e.existedBefore = false;
	e.existsAfter = true;
	e.indexBefore = -1;
	e.indexAfter = -1;
	modified = true;
}

/*
====================
idStudioDoc::EndChange
====================
*/
void idStudioDoc::EndChange( void ) {
	if ( changeDepth <= 0 || --changeDepth > 0 ) {
		return;
	}
	if ( !current ) {
		return;
	}
	// capture the after state of everything the step touched
	for ( int i = 0; i < current->entries.Num(); i++ ) {
		studioUndoEntry_t &e = current->entries[i];
		idStudioEntity *ent = FindByUid( e.uid );
		e.existsAfter = ( ent != NULL );
		e.indexAfter = IndexOfUid( e.uid );
		if ( ent ) {
			e.after = ent->data;
		}
	}
	current->time = Sys_Milliseconds();

	// fold a repeated field edit into the previous step (same name, same entities, within a second)
	if ( current->mergeable && current->entries.Num() && undoSteps.Num() ) {
		studioUndoStep_t *last = undoSteps[ undoSteps.Num() - 1 ];
		bool same = last->mergeable && last->name == current->name && last->entries.Num() == current->entries.Num()
			&& current->time - last->time < 1000 && !redoSteps.Num();
		for ( int i = 0; same && i < current->entries.Num(); i++ ) {
			same = last->entries[i].uid == current->entries[i].uid && last->entries[i].existsAfter && current->entries[i].existedBefore;
		}
		if ( same ) {
			for ( int i = 0; i < current->entries.Num(); i++ ) {
				last->entries[i].after = current->entries[i].after;
				last->entries[i].existsAfter = current->entries[i].existsAfter;
				last->entries[i].indexAfter = current->entries[i].indexAfter;
			}
			last->time = current->time;
			delete current;
			current = NULL;
			return;
		}
	}

	if ( current->entries.Num() ) {
		undoSteps.Append( current );
		redoSteps.DeleteContents( true );
		// keep memory bounded on long sessions
		while ( undoSteps.Num() > 256 ) {
			delete undoSteps[0];
			undoSteps.RemoveIndex( 0 );
		}
	} else {
		delete current;
	}
	current = NULL;
}

/*
====================
idStudioDoc::ApplyStep
====================
*/
void idStudioDoc::ApplyStep( studioUndoStep_t *step, bool undo ) {
	// undo walks the entries backwards so creation/deletion order is reversed too
	for ( int n = 0; n < step->entries.Num(); n++ ) {
		const int i = undo ? step->entries.Num() - 1 - n : n;
		const studioUndoEntry_t &e = step->entries[i];
		const bool exists = undo ? e.existedBefore : e.existsAfter;
		const studioEntityData_t &state = undo ? e.before : e.after;
		const int index = undo ? e.indexBefore : e.indexAfter;

		idStudioEntity *ent = FindByUid( e.uid );
		if ( !exists ) {
			if ( ent ) {
				DeleteEntity( e.uid );
			}
			continue;
		}
		if ( !ent ) {
			ent = new idStudioEntity();
			if ( index < 0 || index > entities.Num() ) {
				entities.Append( ent );
			} else {
				entities.Insert( ent, index );
			}
		}
		ent->data = state;
		ent->MarkDirty( true );
	}
	modified = true;
	CollectLayers();
}

/*
====================
idStudioDoc::Undo
====================
*/
void idStudioDoc::Undo( void ) {
	if ( !undoSteps.Num() ) {
		return;
	}
	studioUndoStep_t *step = undoSteps[ undoSteps.Num() - 1 ];
	undoSteps.RemoveIndex( undoSteps.Num() - 1 );
	ApplyStep( step, true );
	redoSteps.Append( step );
}

/*
====================
idStudioDoc::Redo
====================
*/
void idStudioDoc::Redo( void ) {
	if ( !redoSteps.Num() ) {
		return;
	}
	studioUndoStep_t *step = redoSteps[ redoSteps.Num() - 1 ];
	redoSteps.RemoveIndex( redoSteps.Num() - 1 );
	ApplyStep( step, false );
	undoSteps.Append( step );
}

