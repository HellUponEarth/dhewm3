/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

//
// Glowing surfaces as lights (r_vkGlowLights), for the path traced picture only: signs, light panels and stair lights light the
// room with their own shape, color and shadows, and go dark when the game switches their glow stage off.
//
// Without it a glowing surface lights a wall when a random bounce ray happens to hit it, as bright as it looks. That is right
// for what it shows, but a lamp of Doom 3 is far brighter than its picture, so a sign never tinted the wall beside it.
//
//   here              lists the glowing surfaces of the view and its surroundings. Each has places for its triangles in one
//                     big list, and keeps them while it is around: the path tracer finds a triangle of last frame by its place
//   glow_build.comp   the triangles and how bright each is, glow_sum.comp their running sums
//   glow_cells.comp   some triangles for every cell of the world around the eye
//   pt_glow.comp      their light on the picture (a step of vk_pathtracer.cpp)
//   glow_lights.glsl  their light elsewhere: the radiance cache (gi_cache_shade.comp) and the hits of paths (pt_path.glsl)
//
// The diffuse rays don't add the glow any more then (GIF_GLOW_LIGHTS), the mirror images still show it. Monitors
// are among them, with the mean color of their picture and the strength of r_vkScreenGlow (R_NoteScreenGlow in
// GlassReflections.cpp).
//
// Nothing is lit twice: most fixtures of a level have a light entity next to them that stands for their light. The front end
// gives us those (R_AddGlowLamps in GlassReflections.cpp), and a surface beside a lamp of its color shines only as bright as it
// looks, which is what it did before.
//
// The lamps that the relit levels put at every sign, panel and screen only stand in for it, so here they go out and the
// surface gives all of the light (r_vkGlowReplacesLamps, VK_Glow_TakeLamps). Normal lighting still needs them: the maps keep them.
//

#include <nvrhi/nvrhi.h>
#include <algorithm>
#include <unordered_map>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkGlowLights( "r_vkGlowLights", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"path tracing: glowing surfaces (signs, light panels, stair lights) are lights with their own shape, color and shadows. 0 = only the rays that happen to hit one bring its light, as before" );
idCVar r_vkGlowStrength( "r_vkGlowStrength", "70", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkGlowLights: how much more light a glowing surface gives than it shows, where no lamp stands beside it", 1.0f, 200.0f );
idCVar r_vkGlowLampDistance( "r_vkGlowLampDistance", "96", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkGlowLights: a glowing surface with a lamp of its color nearer than half of this gives no more light than it shows, because the lamp is its light; 0 = always all of it", 0.0f, 512.0f );
idCVar r_vkGlowReplacesLamps( "r_vkGlowReplacesLamps", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"r_vkGlowLights: the small lamps that only stand in for a sign, panel or screen go out, the surface gives all of its light itself; 0 = the lamp stays on and the surface only gives what it shows" );
idCVar r_vkGlowScreens( "r_vkGlowScreens", "16", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"r_vkGlowReplacesLamps: a screen or sign whose lamp is out lights the room this many times as strongly as other screens (r_vkScreenGlow)", 0.0f, 64.0f );
idCVar r_vkGlowSamples( "r_vkGlowSamples", "8", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "r_vkGlowLights: glowing triangles a pixel looks at each frame", 1, 32 );
idCVar r_vkGlowNeighbors( "r_vkGlowNeighbors", "2", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "r_vkGlowLights: pixels around it that a pixel asks for the glow they found", 0, 8 );
static idCVar r_vkShowGlowLights( "r_vkShowGlowLights", "0", CVAR_RENDERER | CVAR_INTEGER, "print how many glowing surfaces, triangles and lamps r_vkGlowLights has; 2 = and the nearest ones", 0, 2 );

extern idCVar r_vkGlowLight;	// 0: only light entities light the levels

static const uint32_t VK_GLOW_MAX_TRIANGLES	= 65536;	// GLOW_MAX_BLOCKS * GLOW_BLOCK in glow_lights.glsl
static const int VK_GLOW_MAX_SURFACES		= 4096;
static const int VK_GLOW_CELLS[3]			= { 16, 16, 8 };
static const int VK_GLOW_DRAWS				= 16;		// triangles kept for a cell
static const float VK_GLOW_CELL_SIZE		= 160.0f;
static const float VK_GLOW_HISTORY			= 20.0f;	// frames
static const float VK_GLOW_LAMP_NEAR		= 40.0f;	// a stand-in lamp hangs this close in front of its surface
static const float VK_GLOW_LAMP_FADE		= 1.0f / 20.0f;	// per frame, when a lamp goes out or comes back
static const int VK_GLOW_OWN_SHIFT			= 16;		// vkGlowSurface_t::age, GLOW_OWN_SHIFT in glow_build.comp
static const float VK_GLOW_SCREEN_LIGHT		= 800.0f;	// of a screen in square units times linear luminance: a door sign of Mars City
static const float VK_GLOW_MOST_LIGHT		= 8.0f;		// of one sample: fireflies

// std140, mirrors GlowConstants in glow_lights.glsl
typedef struct {
	float		cells[4];
	uint32_t	cellCount[4];
	uint32_t	counts[4];
	float		light[4];
	uint32_t	samples[4];
	float		own[4];
} vkGlowConstants_t;

// mirrors GlowSurface in glow_build.comp
typedef struct {
	uint32_t	first;
	uint32_t	count;
	uint32_t	instance;
	uint32_t	age;
} vkGlowSurface_t;

// a surface's places in the list, by vkGlowFound_t::key
typedef struct {
	uint32_t	first, count;
	uint64_t	seen;			// frame
	uint64_t	cameOn;			// frame it appeared or got much brighter
	float		brightness;
} vkGlowPlaces_t;

typedef struct {
	uint64_t	key;
	uint32_t	instance;
	uint32_t	count;
	float		distance;
	float		brightness;
	idBounds	bounds;			// in the world
	float		size;			// square units, as if it were flat
	float		ownLight;		// 0: a lamp gives its light. Above: the lamp is out, and a screen gives this part of r_vkGlowScreens
} vkGlowFound_t;

// mirrors GlowLamp in glow_build.comp
typedef struct {
	idVec4		origin;
	idVec4		color;
} vkGlowLamp_t;

typedef struct {
	float		left;			// of its light
	uint64_t	seen;			// frame
	uint64_t	taken;			// last frame its surface gave the light
} vkGlowTaken_t;

static struct vkGlowState_t {
	bool									active;
	nvrhi::BufferHandle						constants, surfaces, lamps, triangles, sums, slots;
	vkGlowConstants_t						frameConstants;
	std::vector<vkGlowSurface_t>			list;
	std::vector<vkGlowLamp_t>				lampList;
	std::unordered_map<const void *, vkGlowTaken_t>	takenLamps;
	std::unordered_map<uint32_t, idVec4>	pictureColors;	// by slot, w 0: not known
	std::vector<vkGlowFound_t>				found;
	std::unordered_map<uint64_t, vkGlowPlaces_t>	places;
	std::vector<std::pair<uint32_t, uint32_t> >	taken;	// first, end: sorted
	uint64_t								lastFrame;	// the last one that was active
} vkgl;

/*
====================
VK_Glow_Init
====================
*/
void VK_Glow_Init( void ) {
	vkgl.active = false;
	vkgl.lastFrame = 0;
	vkgl.places.clear();
	vkgl.takenLamps.clear();
	vkgl.pictureColors.clear();
	// the shaders that can use the list have slots for it: something small is there from the start
	vkgl.constants = VK_CreateConstants( "glow light constants", sizeof( vkGlowConstants_t ) );
	vkgl.triangles = VK_CreateBuffer( "glow triangles", 64, 64, true );
	vkgl.sums = VK_CreateBuffer( "glow sums", 16, 4, true );
	vkgl.slots = VK_CreateBuffer( "glow cells", 16, 8, true );
	vkgl.surfaces = VK_CreateBuffer( "glow surfaces", sizeof( vkGlowSurface_t ), sizeof( vkGlowSurface_t ), false );
	vkgl.lamps = VK_CreateBuffer( "glow lamps", sizeof( vkGlowLamp_t ), sizeof( vkGlowLamp_t ), false );
}

/*
====================
VK_Glow_Shutdown
====================
*/
void VK_Glow_Shutdown( void ) {
	vkgl.active = false;
	vkgl.constants = vkgl.surfaces = vkgl.lamps = vkgl.triangles = vkgl.sums = vkgl.slots = nullptr;
	vkgl.places.clear();
}

/*
====================
VK_Glow_EnsureBuffers

	5 MB, from the first time the lights are on
====================
*/
static void VK_Glow_EnsureBuffers( void ) {
	const uint64_t bytes = (uint64_t)VK_GLOW_MAX_TRIANGLES * 64;
	if ( vkgl.triangles->getDesc().byteSize >= bytes ) {
		return;
	}
	vkgl.triangles = VK_CreateBuffer( "glow triangles", bytes, 64, true );
	vkgl.sums = VK_CreateBuffer( "glow sums", ( VK_GLOW_MAX_TRIANGLES + VK_GLOW_MAX_TRIANGLES / 64 ) * 4, 4, true );
	vkgl.slots = VK_CreateBuffer( "glow cells", VK_GLOW_CELLS[0] * VK_GLOW_CELLS[1] * VK_GLOW_CELLS[2] * VK_GLOW_DRAWS * 8, 8, true );
	vkgl.surfaces = VK_CreateBuffer( "glow surfaces", VK_GLOW_MAX_SURFACES * sizeof( vkGlowSurface_t ), sizeof( vkGlowSurface_t ), false );
	vkgl.lamps = VK_CreateBuffer( "glow lamps", MAX_GLOW_LAMPS * sizeof( vkGlowLamp_t ), sizeof( vkGlowLamp_t ), false );
}

/*
====================
VK_Glow_Key

	Binding sets with the glow lights have to be made again when this changes
====================
*/
const void *VK_Glow_Key( void ) {
	return vkgl.triangles.Get();
}

/*
====================
VK_Glow_Items

	What glow_lights.glsl reads
====================
*/
void VK_Glow_Items( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 4, vkgl.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 42, vkgl.triangles ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 43, vkgl.slots ) );
}

/*
====================
VK_Glow_BuildItems

	glow_build.comp and glow_sum.comp
====================
*/
void VK_Glow_BuildItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 4, vkgl.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 44, vkgl.surfaces ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 45, vkgl.lamps ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 26, vkgl.triangles ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 27, vkgl.sums ) );
}

/*
====================
VK_Glow_CellItems
====================
*/
void VK_Glow_CellItems( nvrhi::BindingSetDesc &d ) {
	d.addItem( nvrhi::BindingSetItem::ConstantBuffer( 4, vkgl.constants ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_SRV( 42, vkgl.triangles ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 27, vkgl.sums ) );
	d.addItem( nvrhi::BindingSetItem::StructuredBuffer_UAV( 28, vkgl.slots ) );
}

/*
====================
VK_Glow_Collect

	The glowing surfaces that the rays can see, the nearest first when there are too many triangles
====================
*/
static void VK_Glow_Collect( const viewDef_t *view ) {
	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuSurface_t> &surfaces = VK_Scene_SurfaceTable();
	const std::vector<vkGpuGeometry_t> &geometries = VK_Scene_GeometryTable();
	const idVec3 &eye = view->renderView.vieworg;
	vkgl.found.clear();
	uint32_t total = 0;
	for ( size_t i = 0; i < instances.size(); i++ ) {
		const vkGpuSurface_t &surface = surfaces[i];
		if ( !( surface.flags & VK_SURFACE_EMISSIVE ) || ( surface.flags & VK_SURFACE_SKY )
			|| !( instances[i].flags & VK_INSTANCE_GI_WORLD ) ) {
			continue;
		}
		const vkGpuGeometry_t &geo = geometries[instances[i].geometry];
		vkGlowFound_t f;
		f.instance = (uint32_t)i;
		f.count = geo.numIndexes / 3;
		f.brightness = Max( surface.emissiveColor[0], Max( surface.emissiveColor[1], surface.emissiveColor[2] ) );
		if ( f.count == 0 || f.count > VK_GLOW_MAX_TRIANGLES || f.brightness <= 0.0f ) {
			continue;
		}
		const float *m = instances[i].model;
		idVec3 middle, place;
		for ( int a = 0; a < 3; a++ ) {
			middle[a] = ( geo.boundsMin[a] + geo.boundsMax[a] ) * 0.5f;
		}
		// Not vkGpuInstance_t::persistentId: that is another one while the surface is off screen. Where it is in its model
		// tells the surfaces of an entity apart; those of a pose are never in the same place twice.
		f.key = ( (uint64_t)instances[i].entity << 32 ) | instances[i].material;
		if ( !( geo.flags & VK_GEOMETRY_DYNAMIC ) ) {
			for ( int a = 0; a < 3; a++ ) {
				f.key = ( f.key ^ (uint32_t)idMath::Ftoi( idMath::Floor( middle[a] * 0.25f + 0.5f ) ) ) * 0x100000001b3ull;
			}
		}
		for ( int a = 0; a < 3; a++ ) {
			place[a] = m[a * 4] * middle[0] + m[a * 4 + 1] * middle[1] + m[a * 4 + 2] * middle[2] + m[a * 4 + 3];
		}
		f.distance = ( place - eye ).LengthSqr();
		float side[3];
		for ( int a = 0; a < 3; a++ ) {
			side[a] = ( geo.boundsMax[a] - geo.boundsMin[a] ) * idVec3( m[a], m[a + 4], m[a + 8] ).Length();
		}
		f.size = Max( side[0] * side[1], Max( side[1] * side[2], side[0] * side[2] ) );
		f.ownLight = 0.0f;
		f.bounds.Clear();
		for ( int k = 0; k < 8; k++ ) {
			idVec3 corner;
			for ( int a = 0; a < 3; a++ ) {
				corner[a] = m[a * 4] * ( k & 1 ? geo.boundsMax : geo.boundsMin )[0] + m[a * 4 + 1] * ( k & 2 ? geo.boundsMax : geo.boundsMin )[1]
					+ m[a * 4 + 2] * ( k & 4 ? geo.boundsMax : geo.boundsMin )[2] + m[a * 4 + 3];
			}
			f.bounds.AddPoint( corner );
		}
		total += f.count;
		vkgl.found.push_back( f );
	}
	// room for the holes that surfaces leave in the list
	const uint32_t most = VK_GLOW_MAX_TRIANGLES / 4 * 3;
	if ( total <= most && vkgl.found.size() <= (size_t)VK_GLOW_MAX_SURFACES ) {
		return;
	}
	std::sort( vkgl.found.begin(), vkgl.found.end(), []( const vkGlowFound_t &a, const vkGlowFound_t &b ) { return a.distance < b.distance; } );
	size_t kept = 0;
	total = 0;
	for ( size_t i = 0; i < vkgl.found.size() && kept < (size_t)VK_GLOW_MAX_SURFACES; i++ ) {
		if ( total + vkgl.found[i].count <= most ) {
			total += vkgl.found[i].count;
			vkgl.found[kept++] = vkgl.found[i];
		}
	}
	vkgl.found.resize( kept );
}

/*
====================
VK_Glow_TakePlaces

	The first hole that is big enough; ~0: none
====================
*/
static uint32_t VK_Glow_TakePlaces( uint32_t count ) {
	uint32_t at = 0;
	size_t i;
	for ( i = 0; i < vkgl.taken.size(); i++ ) {
		if ( vkgl.taken[i].first >= at + count ) {
			break;
		}
		at = Max( at, vkgl.taken[i].second );
	}
	if ( at + count > VK_GLOW_MAX_TRIANGLES ) {
		return ~0u;
	}
	vkgl.taken.insert( vkgl.taken.begin() + i, std::make_pair( at, at + count ) );
	return at;
}

/*
====================
VK_Glow_PlaceSurfaces

	false: there was no room, everybody has to move
====================
*/
static bool VK_Glow_PlaceSurfaces( void ) {
	const uint64_t frame = vkr.frameSerial;
	vkgl.list.clear();
	vkgl.taken.clear();
	// places of a surface that is gone stay empty for a moment: last frame's choices still name them
	for ( std::unordered_map<uint64_t, vkGlowPlaces_t>::iterator it = vkgl.places.begin(); it != vkgl.places.end(); ) {
		if ( it->second.seen + 2 < frame ) {
			it = vkgl.places.erase( it );
		} else {
			vkgl.taken.push_back( std::make_pair( it->second.first, it->second.first + it->second.count ) );
			++it;
		}
	}
	std::sort( vkgl.taken.begin(), vkgl.taken.end() );
	for ( size_t i = 0; i < vkgl.found.size(); i++ ) {
		const vkGlowFound_t &f = vkgl.found[i];
		// two sides of one sheet, or two surfaces of a pose
		uint64_t key = f.key;
		for ( std::unordered_map<uint64_t, vkGlowPlaces_t>::iterator same = vkgl.places.find( key );
			same != vkgl.places.end() && same->second.seen == frame; same = vkgl.places.find( key ) ) {
			key++;
		}
		std::unordered_map<uint64_t, vkGlowPlaces_t>::iterator it = vkgl.places.find( key );
		if ( it == vkgl.places.end() || it->second.count != f.count ) {
			vkGlowPlaces_t p;
			p.first = VK_Glow_TakePlaces( f.count );
			if ( p.first == ~0u ) {
				return false;
			}
			p.count = f.count;
			p.cameOn = frame;
			p.brightness = f.brightness;
			// a coarser or finer version of the same surface takes new places
			if ( it != vkgl.places.end() ) {
				it->second = p;
			} else {
				it = vkgl.places.insert( std::make_pair( key, p ) ).first;
			}
		} else if ( it->second.seen + 1 < frame || f.brightness > it->second.brightness * 2.0f ) {
			it->second.cameOn = frame;
		}
		it->second.seen = frame;
		it->second.brightness = f.brightness;
		vkGlowSurface_t s;
		s.first = it->second.first;
		s.count = f.count;
		s.instance = f.instance;
		s.age = (uint32_t)Min( frame - it->second.cameOn, (uint64_t)1000 ) | (uint32_t)idMath::Ceil( f.ownLight * 255.0f ) << VK_GLOW_OWN_SHIFT;
		vkgl.list.push_back( s );
	}
	std::sort( vkgl.list.begin(), vkgl.list.end(), []( const vkGlowSurface_t &a, const vkGlowSurface_t &b ) { return a.first < b.first; } );
	return true;
}

/*
====================
VK_Glow_Color

	The mean color of what a surface shows, of length 1. false: not known
====================
*/
static bool VK_Glow_Color( const vkGpuSurface_t &surface, idVec3 &color ) {
	const uint32_t slot = surface.emissiveTexture & 0xffffff;
	std::unordered_map<uint32_t, idVec4>::iterator it = vkgl.pictureColors.find( slot );
	if ( it == vkgl.pictureColors.end() ) {
		float c[3] = { 0.0f, 0.0f, 0.0f };
		const bool known = VK_GLEmu_SlotAverageColor( (int)slot, c );
		it = vkgl.pictureColors.insert( std::make_pair( slot, idVec4( c[0], c[1], c[2], known ? 1.0f : 0.0f ) ) ).first;
	}
	// linear, like the shader's mean
	for ( int a = 0; a < 3; a++ ) {
		color[a] = Square( it->second[a] * surface.emissiveColor[a] );
	}
	return it->second[3] > 0.0f && color.Normalize() > 1e-6f;
}

/*
====================
VK_Glow_TakeLamps

	Puts out the lamps that only stand in for a glowing surface, and lets those surfaces give all of their light. A lamp goes
	out only while its surface is there, glows in its color and reaches everything that the lamp does, so no spot turns black:
	in the distance, where the cells of the glow end, the lamps burn as ever.
====================
*/
static void VK_Glow_TakeLamps( const viewDef_t *view ) {
	const uint64_t frame = vkr.frameSerial;
	const std::vector<vkGpuInstance_t> &instances = VK_Scene_InstanceTable();
	const std::vector<vkGpuSurface_t> &surfaces = VK_Scene_SurfaceTable();
	const idVec3 &eye = view->renderView.vieworg;
	if ( ( frame & 255 ) == 0 ) {
		vkgl.pictureColors.clear();		// slots get other pictures now and then
	}
	int standIns = 0, out = 0;
	vkgl.lampList.clear();
	for ( int i = 0; i < view->numGlowLamps; i++ ) {
		const glowLamp_t &lamp = view->glowLamps[i];
		const idVec3 origin = lamp.origin.ToVec3();
		bool take = false;
		if ( lamp.standIn && r_vkGlowReplacesLamps.GetBool() ) {
			standIns++;
			bool inside = true;
			for ( int a = 0; a < 3; a++ ) {
				// half a cell for the place of the cells, half for GlowCell()'s jitter, and the reach of the lamp
				inside = inside && idMath::Fabs( origin[a] - eye[a] ) < ( VK_GLOW_CELLS[a] / 2 - 1 ) * VK_GLOW_CELL_SIZE - 112.0f;
			}
			for ( size_t k = 0; k < vkgl.found.size() && inside; k++ ) {
				vkGlowFound_t &f = vkgl.found[k];
				if ( !f.bounds.Expand( VK_GLOW_LAMP_NEAR ).ContainsPoint( origin ) ) {
					continue;
				}
				const vkGpuSurface_t &surface = surfaces[f.instance];
				// a screen's lamp follows its picture with a delay, so there the place is enough
				idVec3 color;
				if ( !( surface.flags & VK_SURFACE_SCREEN ) && ( !VK_Glow_Color( surface, color ) || color * lamp.color.ToVec3() < 0.85f ) ) {
					continue;
				}
				take = true;
				// Every stand-in lamp is equally strong, a wall of monitors would light its room like day
				const float *c = surface.emissiveColor;
				const float light = f.size * ( 0.2126f * Square( c[0] ) + 0.7152f * Square( c[1] ) + 0.0722f * Square( c[2] ) );
				f.ownLight = light > VK_GLOW_SCREEN_LIGHT ? VK_GLOW_SCREEN_LIGHT / light : 1.0f;
			}
		}
		std::unordered_map<const void *, vkGlowTaken_t>::iterator it = vkgl.takenLamps.find( lamp.light );
		if ( take && it == vkgl.takenLamps.end() ) {
			vkGlowTaken_t t;
			t.left = 1.0f;
			t.seen = t.taken = frame;
			it = vkgl.takenLamps.insert( std::make_pair( lamp.light, t ) ).first;
		}
		if ( it != vkgl.takenLamps.end() ) {
			vkGlowTaken_t &t = it->second;
			t.seen = frame;
			t.taken = take ? frame : t.taken;
			// a sign that flickers must not make its lamp flicker the other way round
			t.left = idMath::ClampFloat( 0.0f, 1.0f, t.left + ( frame - t.taken > 60 ? VK_GLOW_LAMP_FADE : -VK_GLOW_LAMP_FADE ) );
			out += t.left < 1.0f ? 1 : 0;
		}
		if ( !take ) {
			vkGlowLamp_t l;
			l.origin = lamp.origin;
			l.color = lamp.color;
			vkgl.lampList.push_back( l );
		}
	}
	for ( std::unordered_map<const void *, vkGlowTaken_t>::iterator it = vkgl.takenLamps.begin(); it != vkgl.takenLamps.end(); ) {
		if ( it->second.seen != frame || it->second.left >= 1.0f ) {
			it = vkgl.takenLamps.erase( it );
		} else {
			++it;
		}
	}
	if ( r_vkShowGlowLights.GetInteger() > 0 ) {
		common->Printf( "glow lights: %d of %d stand-in lamps are out\n", out, standIns );
	}
}

/*
====================
VK_Glow_LampLight

	By last frame's surfaces: the lights are listed before the glowing surfaces are
====================
*/
float VK_Glow_LampLight( const void *light ) {
	if ( vkgl.takenLamps.empty() || vkgl.lastFrame + 1 < vkr.frameSerial || !VK_PT_Wanted() ) {
		return 1.0f;
	}
	std::unordered_map<const void *, vkGlowTaken_t>::const_iterator it = vkgl.takenLamps.find( light );
	return it != vkgl.takenLamps.end() ? it->second.left : 1.0f;
}

/*
====================
VK_Glow_Prepare

	Main thread, before the passes of the view are added. False: nothing glows, or the view isn't path traced
====================
*/
bool VK_Glow_Prepare( const viewDef_t *view ) {
	vkgl.active = false;
	if ( !r_vkGlowLights.GetBool() || !r_vkGlowLight.GetBool() || !view->giSurroundings || !VK_PT_Wanted() ) {
		return false;
	}
	VK_Glow_Collect( view );
	if ( vkgl.found.empty() ) {
		return false;
	}
	VK_Glow_EnsureBuffers();
	VK_Glow_TakeLamps( view );
	bool history = vkgl.lastFrame + 1 == vkr.frameSerial;
	if ( !VK_Glow_PlaceSurfaces() ) {
		vkgl.places.clear();
		history = false;
		if ( !VK_Glow_PlaceSurfaces() ) {
			return false;
		}
	}
	vkgl.lastFrame = vkr.frameSerial;

	vkGlowConstants_t &c = vkgl.frameConstants;
	memset( &c, 0, sizeof( c ) );
	const idVec3 &eye = view->renderView.vieworg;
	for ( int a = 0; a < 3; a++ ) {
		c.cells[a] = ( idMath::Floor( eye[a] / VK_GLOW_CELL_SIZE + 0.5f ) - VK_GLOW_CELLS[a] / 2 ) * VK_GLOW_CELL_SIZE;
		c.cellCount[a] = VK_GLOW_CELLS[a];
	}
	c.cells[3] = VK_GLOW_CELL_SIZE;
	c.cellCount[3] = VK_GLOW_DRAWS;
	c.counts[0] = vkgl.list.back().first + vkgl.list.back().count;
	c.counts[1] = (uint32_t)vkgl.list.size();
	c.counts[2] = (uint32_t)vkgl.lampList.size();
	c.counts[3] = (uint32_t)vkr.frameSerial;
	c.light[0] = r_vkGlowStrength.GetFloat();
	c.own[0] = r_vkGlowScreens.GetFloat();
	c.light[1] = r_vkGlowLampDistance.GetFloat();
	c.light[2] = VK_GLOW_MOST_LIGHT;
	c.light[3] = VK_GLOW_HISTORY;
	c.samples[0] = (uint32_t)r_vkGlowSamples.GetInteger();
	c.samples[1] = (uint32_t)r_vkGlowNeighbors.GetInteger();
	c.samples[2] = history ? 1 : 0;	// GLOW_HISTORY
	if ( r_vkShowGlowLights.GetInteger() > 0 ) {
		uint32_t triangles = 0;
		for ( size_t i = 0; i < vkgl.list.size(); i++ ) {
			triangles += vkgl.list[i].count;
		}
		common->Printf( "glow lights: %d surfaces, %u triangles in %u places, %d lamps\n", (int)vkgl.list.size(), triangles, c.counts[0], (int)vkgl.lampList.size() );
		if ( r_vkShowGlowLights.GetInteger() > 1 ) {
			std::sort( vkgl.found.begin(), vkgl.found.end(), []( const vkGlowFound_t &a, const vkGlowFound_t &b ) { return a.distance < b.distance; } );
			for ( size_t i = 0; i < vkgl.found.size() && i < 64; i++ ) {
				const vkGlowFound_t &f = vkgl.found[i];
				const vkGpuInstance_t &inst = VK_Scene_InstanceTable()[f.instance];
				const vkGpuGeometry_t &geo = VK_Scene_GeometryTable()[inst.geometry];
				idBounds box;
				box.Clear();
				for ( int k = 0; k < 8; k++ ) {
					const idVec3 corner( k & 1 ? geo.boundsMax[0] : geo.boundsMin[0], k & 2 ? geo.boundsMax[1] : geo.boundsMin[1], k & 4 ? geo.boundsMax[2] : geo.boundsMin[2] );
					idVec3 at;
					for ( int a = 0; a < 3; a++ ) {
						const float *m = inst.model + a * 4;
						at[a] = m[0] * corner[0] + m[1] * corner[1] + m[2] * corner[2] + m[3];
					}
					box.AddPoint( at );
				}
				float lamp = 1e6f;
				for ( size_t k = 0; k < vkgl.lampList.size(); k++ ) {
					const idVec3 at( vkgl.lampList[k].origin[0], vkgl.lampList[k].origin[1], vkgl.lampList[k].origin[2] );
					idVec3 away;
					for ( int a = 0; a < 3; a++ ) {
						away[a] = at[a] - idMath::ClampFloat( box[0][a], box[1][a], at[a] );
					}
					lamp = Min( lamp, away.Length() );
				}
				const idVec3 middle = box.GetCenter();
				common->Printf( "  %5.0f units away at %.0f %.0f %.0f: %4u triangles, brightness %.2f, size %.0f, own light %.2f, nearest lamp %.0f, %s\n", idMath::Sqrt( f.distance ),
					middle[0], middle[1], middle[2], f.count, f.brightness, f.size, f.ownLight, lamp, declManager->DeclByIndex( DECL_MATERIAL, (int)inst.material )->GetName() );
			}
		}
	}
	vkgl.active = true;
	return true;
}

/*
====================
VK_Glow_Active
====================
*/
bool VK_Glow_Active( void ) {
	return vkgl.active;
}

/*
====================
VK_Glow_Upload

	Recorded at the start of the GI world pass. Returns the places in the list, and the draws of all cells
====================
*/
void VK_Glow_Upload( nvrhi::ICommandList *cmd, uint32_t &places, uint32_t &draws ) {
	cmd->writeBuffer( vkgl.constants, &vkgl.frameConstants, sizeof( vkgl.frameConstants ) );
	cmd->writeBuffer( vkgl.surfaces, vkgl.list.data(), vkgl.list.size() * sizeof( vkGlowSurface_t ) );
	if ( !vkgl.lampList.empty() ) {
		cmd->writeBuffer( vkgl.lamps, vkgl.lampList.data(), vkgl.lampList.size() * sizeof( vkGlowLamp_t ) );
	}
	places = vkgl.frameConstants.counts[0];
	draws = VK_GLOW_CELLS[0] * VK_GLOW_CELLS[1] * VK_GLOW_CELLS[2] * VK_GLOW_DRAWS;
}
