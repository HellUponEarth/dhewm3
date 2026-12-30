/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/


// Studio stage 4: the paint volume of blend materials (Doom Eternal style layered materials).
// Brush faces have four corners and keep no vertex colors through dmap, so the weights are painted
// into world space cells instead (see renderer/BlendLayers.h and tr_blendlayers.cpp). Nothing here
// knows about the UI; Studio.cpp turns mouse strokes into dabs and pushes changes to the renderer.

#include "framework/studio/StudioLocal.h"

#include "framework/Common.h"
#include "framework/FileSystem.h"

static const int STUDIO_PAINT_UNDO_STEPS = 16;	// whole volume copies: at most 16 x 8 MB

/*
====================
idStudioPaint::idStudioPaint
====================
*/
idStudioPaint::idStudioPaint( void ) {
	modified = false;
	Clear();
}

/*
====================
idStudioPaint::CellSize
====================
*/
float idStudioPaint::CellSize( void ) const {
	if ( !HasVolume() ) {
		return 0.0f;
	}
	return ( vol.bounds[1].x - vol.bounds[0].x ) / vol.size[0];
}

/*
====================
idStudioPaint::Clear
====================
*/
void idStudioPaint::Clear( void ) {
	vol.bounds.Zero();
	vol.size[0] = vol.size[1] = vol.size[2] = 0;
	vol.texels.Clear();
}

/*
====================
idStudioPaint::Create

	Cubic cells snapped to the cell grid, so a refit with the same cell size lines up with the old one.
====================
*/
void idStudioPaint::Create( const idBounds &area, float cellSize ) {
	Clear();
	if ( area.IsCleared() ) {
		return;
	}
	float cell = Max( cellSize, 1.0f );
	const idVec3 extent = area[1] - area[0];
	const float largest = Max( extent.x, Max( extent.y, extent.z ) );
	// +1 cell for the snapping below
	while ( largest / cell + 1.0f > BLEND_PAINT_MAX_CELLS ) {
		cell *= 2.0f;
	}
	for ( int i = 0; i < 3; i++ ) {
		const float lo = idMath::Floor( area[0][i] / cell ) * cell;
		int n = idMath::FtoiFast( idMath::Ceil( ( area[1][i] - lo ) / cell ) );
		n = idMath::ClampInt( 1, BLEND_PAINT_MAX_CELLS, n );
		vol.bounds[0][i] = lo;
		vol.bounds[1][i] = lo + n * cell;
		vol.size[i] = n;
	}
	vol.texels.SetNum( vol.size[0] * vol.size[1] * vol.size[2] * 4 );
	memset( vol.texels.Ptr(), 0, vol.texels.Num() );
}

/*
====================
idStudioPaint::Fit

	Resamples the old cells (nearest) into a new area; cells outside the old one start unpainted.
====================
*/
void idStudioPaint::Fit( const idBounds &area, float cellSize ) {
	const blendPaintVolume_t old = vol;
	Create( area, cellSize );
	if ( !HasVolume() || old.texels.Num() == 0 ) {
		return;
	}
	const idVec3 newCell( ( vol.bounds[1].x - vol.bounds[0].x ) / vol.size[0],
		( vol.bounds[1].y - vol.bounds[0].y ) / vol.size[1], ( vol.bounds[1].z - vol.bounds[0].z ) / vol.size[2] );
	const idVec3 oldCell( ( old.bounds[1].x - old.bounds[0].x ) / old.size[0],
		( old.bounds[1].y - old.bounds[0].y ) / old.size[1], ( old.bounds[1].z - old.bounds[0].z ) / old.size[2] );
	for ( int z = 0; z < vol.size[2]; z++ ) {
		for ( int y = 0; y < vol.size[1]; y++ ) {
			for ( int x = 0; x < vol.size[0]; x++ ) {
				const idVec3 p = vol.bounds[0] + idVec3( ( x + 0.5f ) * newCell.x, ( y + 0.5f ) * newCell.y, ( z + 0.5f ) * newCell.z );
				const int ox = idMath::FtoiFast( idMath::Floor( ( p.x - old.bounds[0].x ) / oldCell.x ) );
				const int oy = idMath::FtoiFast( idMath::Floor( ( p.y - old.bounds[0].y ) / oldCell.y ) );
				const int oz = idMath::FtoiFast( idMath::Floor( ( p.z - old.bounds[0].z ) / oldCell.z ) );
				if ( ox < 0 || oy < 0 || oz < 0 || ox >= old.size[0] || oy >= old.size[1] || oz >= old.size[2] ) {
					continue;
				}
				memcpy( vol.texels.Ptr() + ( ( z * vol.size[1] + y ) * vol.size[0] + x ) * 4,
					old.texels.Ptr() + ( ( oz * old.size[1] + oy ) * old.size[0] + ox ) * 4, 4 );
			}
		}
	}
	modified = true;
}

/*
====================
idStudioPaint::Load
====================
*/
bool idStudioPaint::Load( const char *mapName ) {
	Clear();
	ClearUndo();
	modified = false;
	const idStr fileName = R_BlendLayers_FileForMap( idStr( "maps/" ) + mapName );
	if ( fileSystem->ReadFile( fileName, NULL, NULL ) <= 0 ) {
		return true;	// nothing painted yet
	}
	if ( !R_BlendLayers_ReadFile( fileName, vol ) ) {
		Clear();
		return false;
	}
	return true;
}

/*
====================
idStudioPaint::Save
====================
*/
bool idStudioPaint::Save( const char *mapName ) {
	const idStr fileName = R_BlendLayers_FileForMap( idStr( "maps/" ) + mapName );
	if ( !HasVolume() ) {
		// a cleared painting must not come back from an older file next to the map
		if ( fileSystem->ReadFile( fileName, NULL, NULL ) > 0 ) {
			fileSystem->RemoveFile( fileName );
		}
		modified = false;
		return true;
	}
	// next to the .map, which the document writes to fs_devpath
	if ( !R_BlendLayers_WriteFile( fileName, vol, "fs_devpath" ) ) {
		return false;
	}
	modified = false;
	return true;
}

/*
====================
idStudioPaint::ApplyCell

	Layers stack in order (layer 2 is drawn over layer 1, layer 3 over both), so painting a layer also
	takes the layers above it away where it lands; otherwise they would keep hiding it.
====================
*/
void idStudioPaint::ApplyCell( byte *cell, float amount, studioPaintChannel_t channel, bool erase ) const {
	bool touched[4] = { false, false, false, false };
	float target[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if ( channel == PAINT_BASE ) {
		touched[0] = touched[1] = touched[2] = true;
	} else if ( erase ) {
		touched[channel] = true;
	} else {
		touched[channel] = true;
		target[channel] = 1.0f;
		for ( int i = channel + 1; i < 3; i++ ) {
			touched[i] = true;
		}
	}
	for ( int i = 0; i < 4; i++ ) {
		if ( !touched[i] ) {
			continue;
		}
		const float old = cell[i] * ( 1.0f / 255.0f );
		int b = idMath::FtoiFast( ( old + ( target[i] - old ) * amount ) * 255.0f + 0.5f );
		// low strengths still reach 0 / 255 instead of stalling one step short of it
		const int goal = target[i] > 0.5f ? 255 : 0;
		if ( b == cell[i] && b != goal && amount > 0.01f ) {
			b += ( goal > b ) ? 1 : -1;
		}
		cell[i] = (byte)idMath::ClampInt( 0, 255, b );
	}
}

/*
====================
idStudioPaint::Dab
====================
*/
bool idStudioPaint::Dab( const idVec3 &center, float radius, float strength, float hardness,
						studioPaintChannel_t channel, bool erase, int mins[3], int maxs[3] ) {
	if ( !HasVolume() || radius <= 0.0f || strength <= 0.0f ) {
		return false;
	}
	const float cell = CellSize();
	int lo[3], hi[3];
	for ( int i = 0; i < 3; i++ ) {
		lo[i] = idMath::FtoiFast( idMath::Floor( ( center[i] - radius - vol.bounds[0][i] ) / cell ) );
		hi[i] = idMath::FtoiFast( idMath::Floor( ( center[i] + radius - vol.bounds[0][i] ) / cell ) );
		lo[i] = Max( lo[i], 0 );
		hi[i] = Min( hi[i], vol.size[i] - 1 );
		if ( hi[i] < lo[i] ) {
			return false;
		}
	}
	hardness = idMath::ClampFloat( 0.0f, 0.99f, hardness );
	strength = idMath::ClampFloat( 0.0f, 1.0f, strength );
	// cells smaller than the brush still get hit by small brushes: never less than one cell
	const float r = Max( radius, cell * 0.75f );
	bool any = false;
	for ( int z = lo[2]; z <= hi[2]; z++ ) {
		for ( int y = lo[1]; y <= hi[1]; y++ ) {
			for ( int x = lo[0]; x <= hi[0]; x++ ) {
				const idVec3 p = vol.bounds[0] + idVec3( x + 0.5f, y + 0.5f, z + 0.5f ) * cell;
				const float d = ( p - center ).Length() / r;
				if ( d >= 1.0f ) {
					continue;
				}
				float f = 1.0f;
				if ( d > hardness ) {
					const float t = ( d - hardness ) / ( 1.0f - hardness );
					f = 1.0f - t * t * ( 3.0f - 2.0f * t );
				}
				ApplyCell( vol.texels.Ptr() + ( ( z * vol.size[1] + y ) * vol.size[0] + x ) * 4, strength * f, channel, erase );
				any = true;
			}
		}
	}
	if ( any ) {
		for ( int i = 0; i < 3; i++ ) {
			mins[i] = lo[i];
			maxs[i] = hi[i];
		}
		modified = true;
	}
	return any;
}

/*
====================
idStudioPaint::Fill
====================
*/
void idStudioPaint::Fill( studioPaintChannel_t channel, bool erase ) {
	for ( int i = 0; i < vol.texels.Num(); i += 4 ) {
		ApplyCell( vol.texels.Ptr() + i, 1.0f, channel, erase );
	}
	modified = true;
}

/*
====================
idStudioPaint::PushUndo
====================
*/
void idStudioPaint::PushUndo( void ) {
	redo.Clear();
	if ( undo.Num() >= STUDIO_PAINT_UNDO_STEPS ) {
		undo.RemoveIndex( 0 );
	}
	undo.Append( vol );
}

/*
====================
idStudioPaint::Undo
====================
*/
bool idStudioPaint::Undo( void ) {
	if ( !undo.Num() ) {
		return false;
	}
	redo.Append( vol );
	vol = undo[ undo.Num() - 1 ];
	undo.RemoveIndex( undo.Num() - 1 );
	modified = true;
	return true;
}

/*
====================
idStudioPaint::Redo
====================
*/
bool idStudioPaint::Redo( void ) {
	if ( !redo.Num() ) {
		return false;
	}
	undo.Append( vol );
	vol = redo[ redo.Num() - 1 ];
	redo.RemoveIndex( redo.Num() - 1 );
	modified = true;
	return true;
}

/*
====================
idStudioPaint::ClearUndo
====================
*/
void idStudioPaint::ClearUndo( void ) {
	undo.Clear();
	redo.Clear();
}
