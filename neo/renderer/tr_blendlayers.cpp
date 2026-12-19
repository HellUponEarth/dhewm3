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

// Code Modification - Blend Layers (whole file)
//
// Painted material layers, Doom Eternal style
// --------------------------------------------
// Doom Eternal's levels blend several materials on one surface (clean metal, rust, dirt, puddles)
// by weights the artists paint in the editor, with a height map sharpening the transition so rust
// eats into the cracks first. idTech 7 keeps those weights in the mesh's vertex colors.
//
// Doom 3 maps can't carry that: brush faces have four corners, the .map / .proc formats have no
// vertex colors for brushes and dmap re-tessellates everything. So the painted weights live in a
// world space volume instead, one RGBA8 cell every few units over the painted part of the map,
// saved next to the map as maps/<map>.blendpaint:
//   R, G, B = weight of blend layer 1, 2, 3 (each one is painted over the layers before it)
//   A       = wetness (darker diffuse, brighter and smoother specular, flatter normal)
// The level editor (Studio) paints it; this file loads it with the map and keeps the CPU copy.
// Code Modification - Vulkan Renderer Stage 12: the Vulkan material pass uploads the volume as a 3D
// texture (R_BlendLayers_ActiveVolume) and mixes the layers' bump / diffuse / specular maps there;
// the GL drawing that used to live here is gone with the GL renderer.
//
// A blend material is an ordinary material with extra keywords:
//   textures/mymap/floor_blend {
//       blendLayer textures/base_floor/rust1 1.0    // up to 3 layers, optional st scale
//       blendLayer textures/base_floor/dirt2 0.5
//       blendContrast 2                               // height sharpening, 0 = plain cross fade
//       bumpmap ... diffusemap ... specularmap ...    // the base layer, as usual
//   }
//
// r_blendLayers 0 (default): blend materials draw with their own stages only. With 1, surfaces
// inside the volume mix their layers in the material pass.
// Cost with it on: one 3D texture of at most 128^3 cells (8 MB) per map, and for blend surfaces only
// up to 9 more texture reads per pixel. Other surfaces are untouched.

#include "renderer/Image.h"
#include "renderer/tr_local.h"
#include "renderer/VertexCache.h"
#include "renderer/BlendLayers.h"
#include "framework/miniz/miniz.h"

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_blendLayers( "r_blendLayers", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"Doom Eternal style painted material layers: materials with blendLayer keywords mix their layers by the "
	"weights painted in the level editor (maps/<map>.blendpaint). 0 = original rendering, base layer only" );
idCVar r_showBlendLayers( "r_showBlendLayers", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Blend layers debug: 1 = print per view statistics, 2 = tint painted weights (red / green / blue = layer 1-3, "
	"cyan = wetness)", 0, 2 );

/*
=================================================================================

State

=================================================================================
*/

static const int BL_FILE_VERSION = 1;
static const char BL_FILE_ID[4] = { 'B', 'L', 'P', 'V' };

typedef struct {
	// paint volume (CPU copy, so the editor can update parts of it and the texture can be rebuilt)
	blendPaintVolume_t	volume;
	bool		hasVolume;
	idStr		volumeMap;			// map the volume was loaded for (empty when the editor set it)

	int			dirtyMins[3], dirtyMaxs[3];	// cells changed since the last BL_MarkAll (editor strokes)
	bool		dirty;
	bool		uploadAll;

	int			generation;		// Code Modification - Vulkan Renderer Stage 12: bumped on every volume change
} blState_t;

static blState_t bl;

/*
=================================================================================

Paint volume files

=================================================================================
*/

/*
==================
R_BlendLayers_FileForMap

maps/foo.map, maps/foo or maps/foo.proc -> maps/foo.blendpaint
==================
*/
idStr R_BlendLayers_FileForMap( const char *mapName ) {
	idStr name = mapName;
	name.BackSlashesToSlashes();
	name.StripFileExtension();
	name += BLEND_PAINT_FILE_EXT;
	return name;
}

bool R_BlendLayers_VolumeIsValid( const blendPaintVolume_t &vol ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( vol.size[i] < 1 || vol.size[i] > BLEND_PAINT_MAX_CELLS ) {
			return false;
		}
		if ( !( vol.bounds[1][i] > vol.bounds[0][i] ) ) {
			return false;
		}
	}
	return vol.texels.Num() == vol.size[0] * vol.size[1] * vol.size[2] * 4;
}

/*
==================
R_BlendLayers_ReadFile

"BLPV", version, bounds (6 floats), size (3 ints), compressed length, zlib (miniz) data of the
RGBA8 cells, x fastest. All little endian.
==================
*/
bool R_BlendLayers_ReadFile( const char *fileName, blendPaintVolume_t &vol ) {
	vol.texels.Clear();
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	bool ok = false;
	char id[4];
	int version = 0, compressedLen = 0;
	if ( f->Read( id, 4 ) == 4 && !memcmp( id, BL_FILE_ID, 4 ) && f->ReadInt( version ) && version == BL_FILE_VERSION ) {
		bool header = true;
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadFloat( vol.bounds[0][i] ) > 0;
		}
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadFloat( vol.bounds[1][i] ) > 0;
		}
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadInt( vol.size[i] ) > 0;
		}
		header = header && f->ReadInt( compressedLen ) > 0;
		const bool sizeOk = header && vol.size[0] >= 1 && vol.size[0] <= BLEND_PAINT_MAX_CELLS
			&& vol.size[1] >= 1 && vol.size[1] <= BLEND_PAINT_MAX_CELLS
			&& vol.size[2] >= 1 && vol.size[2] <= BLEND_PAINT_MAX_CELLS;
		if ( sizeOk && compressedLen > 0 && compressedLen <= f->Length() ) {
			const int numBytes = vol.size[0] * vol.size[1] * vol.size[2] * 4;
			idList<byte> compressed;
			compressed.SetNum( compressedLen );
			vol.texels.SetNum( numBytes );
			mz_ulong len = (mz_ulong)numBytes;
			if ( f->Read( compressed.Ptr(), compressedLen ) == compressedLen
				&& mz_uncompress( vol.texels.Ptr(), &len, compressed.Ptr(), (mz_ulong)compressedLen ) == MZ_OK
				&& len == (mz_ulong)numBytes ) {
				ok = R_BlendLayers_VolumeIsValid( vol );
			}
		}
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		vol.texels.Clear();
		common->Warning( "%s is not a valid blend paint file", fileName );
	}
	return ok;
}

bool R_BlendLayers_WriteFile( const char *fileName, const blendPaintVolume_t &vol, const char *basePath ) {
	if ( !R_BlendLayers_VolumeIsValid( vol ) ) {
		return false;
	}
	mz_ulong len = mz_compressBound( (mz_ulong)vol.texels.Num() );
	idList<byte> compressed;
	compressed.SetNum( (int)len );
	if ( mz_compress2( compressed.Ptr(), &len, vol.texels.Ptr(), (mz_ulong)vol.texels.Num(), 6 ) != MZ_OK ) {
		return false;
	}
	idFile *f = fileSystem->OpenFileWrite( fileName, basePath );
	if ( !f ) {
		return false;
	}
	f->Write( BL_FILE_ID, 4 );
	f->WriteInt( BL_FILE_VERSION );
	for ( int i = 0; i < 3; i++ ) {
		f->WriteFloat( vol.bounds[0][i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		f->WriteFloat( vol.bounds[1][i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		f->WriteInt( vol.size[i] );
	}
	f->WriteInt( (int)len );
	f->Write( compressed.Ptr(), (int)len );
	fileSystem->CloseFile( f );
	return true;
}

/*
=================================================================================

The volume the renderer draws with

=================================================================================
*/

static void BL_MarkAll( void ) {
	bl.uploadAll = true;
	bl.dirty = true;
}

/*
==================
R_BlendLayers_SetVolume

Copies a whole volume (NULL or an empty / invalid one = no painting). Called by the editor; map
loads go through R_BlendLayers_LoadMapVolume().
==================
*/
void R_BlendLayers_SetVolume( const blendPaintVolume_t *vol ) {
	bl.volumeMap.Clear();
	if ( !vol || !R_BlendLayers_VolumeIsValid( *vol ) ) {
		bl.hasVolume = false;
		bl.volume.texels.Clear();
		return;
	}
	bl.volume = *vol;
	bl.hasVolume = true;
	BL_MarkAll();
	bl.generation++;	// Code Modification - Vulkan Renderer Stage 12
}

/*
==================
R_BlendLayers_UpdateVolume

Copies the cells mins .. maxs (inclusive) of a volume with the same bounds and size as the current
one, for painting strokes. A different volume is copied whole.
==================
*/
void R_BlendLayers_UpdateVolume( const blendPaintVolume_t &vol, const int mins[3], const int maxs[3] ) {
	if ( !bl.hasVolume || vol.size[0] != bl.volume.size[0] || vol.size[1] != bl.volume.size[1]
		|| vol.size[2] != bl.volume.size[2] || vol.bounds != bl.volume.bounds || vol.texels.Num() != bl.volume.texels.Num() ) {
		R_BlendLayers_SetVolume( &vol );
		return;
	}
	int lo[3], hi[3];
	for ( int i = 0; i < 3; i++ ) {
		lo[i] = idMath::ClampInt( 0, vol.size[i] - 1, mins[i] );
		hi[i] = idMath::ClampInt( 0, vol.size[i] - 1, maxs[i] );
		if ( hi[i] < lo[i] ) {
			return;
		}
	}
	const int rowBytes = ( hi[0] - lo[0] + 1 ) * 4;
	for ( int z = lo[2]; z <= hi[2]; z++ ) {
		for ( int y = lo[1]; y <= hi[1]; y++ ) {
			const int offset = ( ( z * vol.size[1] + y ) * vol.size[0] + lo[0] ) * 4;
			memcpy( bl.volume.texels.Ptr() + offset, vol.texels.Ptr() + offset, rowBytes );
		}
	}
	bl.generation++;	// Code Modification - Vulkan Renderer Stage 12
	if ( !bl.dirty ) {
		for ( int i = 0; i < 3; i++ ) {
			bl.dirtyMins[i] = lo[i];
			bl.dirtyMaxs[i] = hi[i];
		}
		bl.dirty = true;
	} else {
		for ( int i = 0; i < 3; i++ ) {
			bl.dirtyMins[i] = Min( bl.dirtyMins[i], lo[i] );
			bl.dirtyMaxs[i] = Max( bl.dirtyMaxs[i], hi[i] );
		}
	}
}

/*
==================
R_BlendLayers_LoadMapVolume

Called by idRenderWorldLocal::InitFromMap() for every map load, also when the map itself is
retained, so a volume saved by the editor since is picked up.
==================
*/
void R_BlendLayers_LoadMapVolume( const char *mapName ) {
	bl.generation++;	// Code Modification - Vulkan Renderer Stage 12
	bl.hasVolume = false;
	bl.volume.texels.Clear();
	bl.volumeMap.Clear();
	if ( !mapName || !mapName[0] ) {
		return;
	}
	const idStr fileName = R_BlendLayers_FileForMap( mapName );
	if ( fileSystem->ReadFile( fileName, NULL, NULL ) <= 0 ) {
		return;	// most maps have no painting
	}
	if ( R_BlendLayers_ReadFile( fileName, bl.volume ) ) {
		bl.hasVolume = true;
		bl.volumeMap = mapName;
		BL_MarkAll();
		common->Printf( "blend layers: %s (%d x %d x %d cells)\n", fileName.c_str(),
			bl.volume.size[0], bl.volume.size[1], bl.volume.size[2] );
	}
}

// Code Modification - Vulkan Renderer Stage 12: what the Vulkan material pass needs, without GL
/*
==================
R_BlendLayers_ActiveVolume

The painted volume when r_blendLayers is on and the map has one, else NULL. generation changes with
every edit, so the renderer knows when to upload it again.
==================
*/
const blendPaintVolume_t *R_BlendLayers_ActiveVolume( int *generation ) {
	if ( generation ) {
		*generation = bl.generation;
	}
	if ( !r_blendLayers.GetBool() || !bl.hasVolume ) {
		return NULL;
	}
	return &bl.volume;
}

/*
==================
R_BlendLayers_SurfaceInVolume

The checks of RB_BlendLayers_IsBlendSurface() that don't depend on the GL program: a lit, opaque or
perforated surface of a blend material, not depth hacked, whose world bounds reach into the volume.
==================
*/
bool R_BlendLayers_SurfaceInVolume( const drawSurf_t *surf ) {
	if ( !bl.hasVolume || !r_blendLayers.GetBool() || !surf || !surf->material || !surf->space || !surf->geo ) {
		return false;
	}
	const idMaterial *material = surf->material;
	if ( material->GetNumBlendLayers() == 0 || material->Coverage() == MC_TRANSLUCENT || !material->ReceivesLighting() ) {
		return false;
	}
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	const float *m = surf->space->modelMatrix;
	idMat3 axis( m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10] );
	idBounds world;
	world.FromTransformedBounds( surf->geo->bounds, idVec3( m[12], m[13], m[14] ), axis );
	return world.IntersectsBounds( bl.volume.bounds );
}
// End of Code Modification - Vulkan Renderer Stage 12

/*
==================
R_BlendLayers_InitGL / R_BlendLayers_ShutdownGL

Code Modification - Vulkan Renderer Stage 12: the volume (CPU side) survives vid_restart and
there are no GL objects any more; the Vulkan renderer uploads the volume again when it restarts.
==================
*/
void R_BlendLayers_InitGL( void ) {
	BL_MarkAll();
	bl.generation++;
}

void R_BlendLayers_ShutdownGL( void ) {
	R_BlendLayers_InitGL();
}
// End of Code Modification - Blend Layers
