/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Light ripples from water and glass (r_vkCaustics), the part that feeds the shaders.
//
// The front end (renderer/Caustics.cpp) gives a view the rectangles of the liquid surfaces and window panes around the
// viewer. Here each one gets what kind of surface it is in numbers (how steep its waves are, how much light it mirrors)
// and the lamps that shine on it, and all of it goes to the end of the lighting constants. shaders/caustics.glsl does
// the rest, inside the deferred lighting and the path tracer: there is no pass, image or buffer for this.
//
// Cost on the graphics card: nothing in a view without such a surface. With some, every pixel is tested against the
// box of each (up to 12). A pixel in a box pays, per lamp whose light crossed the surface on its way, 8 sines and
// exponentials; per lamp that the surface mirrors onto it, the same plus two texture reads and one or two shadow rays
// (r_vkCausticsShadows). Water that something walks through adds four texture reads to each of those.
// It is not measured on a real card yet: r_vkPassTimes with r_vkCaustics 0 and 1 beside a pool tells.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Caustics.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkCausticsWater( "r_vkCausticsWater", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: how rough the water is, which makes its ripples of light stronger and closer to it. 0 = water makes none", 0.0f, 4.0f );
idCVar r_vkCausticsGlass( "r_vkCausticsGlass", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: how uneven glass is, which gathers the light that went through it into a net of bright lines on floors and walls. "
	"1 = old rolled glass, clearly seen; 0.3 = modern flat glass, faint bands; 0 = glass makes none", 0.0f, 4.0f );
idCVar r_vkCausticsGlassColor( "r_vkCausticsGlassColor", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: how far glass splits the colors of its bright lines, red on one side and blue on the other. "
	"1 = three times what window glass does, a pick for looks; 0 = white lines", 0.0f, 4.0f );
// Real water mirrors too little for the eye to find it beside the lamp's own light in most rooms. Games show more.
idCVar r_vkCausticsMirror( "r_vkCausticsMirror", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: scale of the light that water and glass mirror onto walls and ceilings. 1 = what real water and glass "
	"mirror (2 and 8 percent seen straight on, more at a flat angle), which is hard to see. 0 = none, which also saves its shadow rays", 0.0f, 16.0f );
idCVar r_vkCausticsWindowLight( "r_vkCausticsWindowLight", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: scale of the light that a lit window throws onto the floor and walls of its dark side, past the end of the "
	"lamp's own volume, with the ripples of its glass. 1 = what passes the glass, 0 = none, as before", 0.0f, 4.0f );
idCVar r_vkCausticsShadows( "r_vkCausticsShadows", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"light ripples: shadow rays of the mirrored light. 0 = none (it shines through walls), 1 = from the lit point to the water "
	"or pane, 2 = and from there to the lamp", 0, 2 );
idCVar r_vkCausticsBrightest( "r_vkCausticsBrightest", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"light ripples: how many times the light without ripples the brightest lines of a ripple may be", 1.0f, 16.0f );

idCVar r_vkCausticsGlassSharp( "r_vkCausticsGlassSharp", "4", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how sharp the lines of light behind glass are. The lamps are larger than their fixtures for soft shadows, which smears the lines: 1 = soft blotches under most lamps, higher = finer and brighter lines", 0.25f, 32.0f );
idCVar r_vkCausticsShow( "r_vkCausticsShow", "0", CVAR_RENDERER | CVAR_BOOL,
	"light ripples: paints red where the light of a lamp has crossed water or glass and green where it gathers it, "
	"for finding out why a window makes none" );

extern idCVar r_vkCaustics, r_vkCausticsReach;	// Caustics.cpp
extern idCVar r_liquidRippleCell;				// LiquidRipples.cpp

// Real numbers where there are some. Water mirrors 2 % of the light that falls straight onto it and glass 4 % at each
// of its two sides. Light that went into water (index 1.33) leaves a slope at 1 - 1 / 1.33 of its angle; through a pane
// (index 1.5) what matters is how its two sides differ, about half the slope.
static const float	VK_WATER_MIRROR = 0.02f;
static const float	VK_GLASS_MIRROR = 0.08f;
static const float	VK_WATER_BEND = 0.25f;
static const float	VK_GLASS_BEND = 0.5f;
static const float	VK_MIRROR_BEND = 2.0f;			// a mirror turns the light by twice its slope
// The waves are our pick, there is nothing in the levels to read them from: water indoors that something keeps moving,
// with waves from one and a half meters (60 units) down, and glass that is uneven from one and a half meters down by
// three degrees, which gathers light into lines one to five meters behind it: more than the rolled glass of old
// windows, and what it takes for the lines to outlast lamps of the size of Doom 3's. Modern panes are
// far flatter and show next to nothing, which is what this had at first; r_vkCausticsGlass 0.3 is that.
static const float	VK_WATER_WAVELENGTH = 60.0f;
static const float	VK_WATER_SLOPE = 0.08f;
static const float	VK_GLASS_WAVELENGTH = 64.0f;
static const float	VK_GLASS_SLOPE = 0.06f;
// the share of a lamp's size that blurs the lines behind glass at r_vkCausticsGlassSharp 1
static const float	VK_GLASS_LAMP = 0.08f;
// Crown glass bends blue 2 % more than red around the middle. Three times that is what the eye finds.
static const float	VK_GLASS_COLOR_SPLIT = 0.03f;
// A tube of glass with air in it hardly bends light, a rod or a tank full of liquid gathers it one to two radii behind
// itself. Doom 3's tubes and tanks hold liquid, plasma or machines: three radii, which puts the bright line on the
// floor or wall a step behind them. Its light shows up to VK_TUBE_REACH radii behind it.
static const float	VK_TUBE_FOCUS = 3.0f;
static const float	VK_TUBE_REACH = 14.0f;

/*
====================
VK_Caustics_LightReaches

	LightContains() of lighting_common.glsl
====================
*/
static bool VK_Caustics_LightReaches( const vkGpuLight_t &l, const idVec3 &p ) {
	const float q = l.projectQ[0] * p.x + l.projectQ[1] * p.y + l.projectQ[2] * p.z + l.projectQ[3];
	const float s = l.volumeS[0] * p.x + l.volumeS[1] * p.y + l.volumeS[2] * p.z + l.volumeS[3];
	const float t = l.volumeT[0] * p.x + l.volumeT[1] * p.y + l.volumeT[2] * p.z + l.volumeT[3];
	const float f = l.falloff[0] * p.x + l.falloff[1] * p.y + l.falloff[2] * p.z + l.falloff[3];
	return q > 0.0f && s >= 0.0f && s <= q && t >= 0.0f && t <= q && f >= 0.0f && f <= 1.0f;
}

/*
====================
VK_Caustics_PickLights

	The brightest lamps that shine on a surface: those it mirrors. A lamp counts by the share of the surface in its
	volume; what its pictures leave of it there, and what stands in its way, only the shader knows.
====================
*/
static void VK_Caustics_PickLights( const causticSurface_t &surface, const vkGpuLight_t *lights, int numLights, uint32_t picked[VK_CAUSTIC_LIGHTS] ) {
	float scores[VK_CAUSTIC_LIGHTS];
	int num = 0;
	for ( int i = 0; i < VK_CAUSTIC_LIGHTS; i++ ) {
		picked[i] = VK_CAUSTIC_NO_LIGHT;
	}
	for ( int i = 0; i < numLights; i++ ) {
		const vkGpuLight_t &l = lights[i];
		if ( l.flags & VK_LIGHT_AMBIENT ) {
			continue;	// light without a direction has nothing to mirror
		}
		const idVec3 origin( l.origin[0], l.origin[1], l.origin[2] );
		if ( idMath::Fabs( ( origin - surface.center ) * surface.axis[2] ) < 1.0f ) {
			continue;	// in the plane of the surface
		}
		int reached = 0;
		for ( int c = 0; c < 9; c++ ) {
			const idVec3 p = surface.center + surface.axis[0] * ( surface.extents[0] * 0.7f * ( c % 3 - 1 ) )
				+ surface.axis[1] * ( surface.extents[1] * 0.7f * ( c / 3 - 1 ) );
			reached += VK_Caustics_LightReaches( l, p ) ? 1 : 0;
		}
		if ( reached == 0 ) {
			continue;
		}
		const float score = Max( l.color[0], Max( l.color[1], l.color[2] ) ) * reached;
		int slot = num;
		if ( num == VK_CAUSTIC_LIGHTS ) {
			if ( score <= scores[num - 1] ) {
				continue;
			}
			slot = num - 1;
		} else {
			num++;
		}
		for ( ; slot > 0 && scores[slot - 1] < score; slot-- ) {
			scores[slot] = scores[slot - 1];
			picked[slot] = picked[slot - 1];
		}
		scores[slot] = score;
		picked[slot] = (uint32_t)i;
	}
}

/*
====================
VK_Caustics_Fill
====================
*/
void VK_Caustics_Fill( const viewDef_t *view, const vkGpuLight_t *lights, int numLights, vkCausticConstants_t &out ) {
	memset( &out, 0, sizeof( out ) );
	const causticsView_t *caustics = view->caustics;
	if ( !caustics || !r_vkCaustics.GetBool() ) {
		return;
	}
	const float water = r_vkCausticsWater.GetFloat();
	const float glass = r_vkCausticsGlass.GetFloat();
	const float mirror = r_vkCausticsMirror.GetFloat();
	const float reach = r_vkCausticsReach.GetFloat();

	int num = 0;
	for ( int i = 0; i < caustics->numSurfaces && num < VK_CAUSTIC_SURFACES; i++ ) {
		const causticSurface_t &surface = caustics->surfaces[i];
		const bool isWater = surface.type == CAUSTIC_WATER;
		const float rough = isWater ? water : glass;
		if ( rough <= 0.0f ) {
			continue;
		}
		vkCausticSurface_t &s = out.surfaces[num++];
		idBounds box;
		box.Clear();
		if ( surface.type == CAUSTIC_TUBE ) {
			const float radius = surface.extents[0];
			const float shows = Min( reach, VK_TUBE_REACH * radius );
			box.AddPoint( surface.center + surface.axis[2] * surface.extents[1] );
			box.AddPoint( surface.center - surface.axis[2] * surface.extents[1] );
			box.ExpandSelf( radius + shows );
			memset( &s, 0, sizeof( s ) );
			for ( int a = 0; a < 3; a++ ) {
				s.center[a] = surface.center[a];
				s.normal[a] = surface.axis[2][a];
				s.boundsMin[a] = box[0][a];
				s.boundsMax[a] = box[1][a];
			}
			s.axisU[3] = radius;
			s.axisV[3] = surface.extents[1];
			s.normal[3] = 1.0f / ( VK_TUBE_FOCUS * radius );
			s.wave[0] = 2.0f;	// CAUSTIC_KIND_TUBE
			s.wave[2] = shows;
			s.wave[3] = Min( glass, 1.0f ) * surface.whole;
			for ( int l = 0; l < VK_CAUSTIC_LIGHTS; l++ ) {
				s.lights[l] = VK_CAUSTIC_NO_LIGHT;
			}
			continue;
		}
		for ( int c = 0; c < 4; c++ ) {
			box.AddPoint( surface.center + surface.axis[0] * ( surface.extents[0] * ( ( c & 1 ) ? 1.0f : -1.0f ) )
				+ surface.axis[1] * ( surface.extents[1] * ( ( c & 2 ) ? 1.0f : -1.0f ) ) );
		}
		box.ExpandSelf( reach );
		for ( int a = 0; a < 3; a++ ) {
			s.center[a] = surface.center[a];
			s.axisU[a] = surface.axis[0][a];
			s.axisV[a] = surface.axis[1][a];
			s.normal[a] = surface.axis[2][a];
			s.boundsMin[a] = box[0][a];
			s.boundsMax[a] = box[1][a];
		}
		s.center[3] = ( isWater ? VK_WATER_MIRROR : VK_GLASS_MIRROR ) * mirror * surface.whole;
		s.axisU[3] = surface.extents[0];
		s.axisV[3] = surface.extents[1];
		s.normal[3] = isWater ? VK_WATER_BEND : VK_GLASS_BEND;
		s.boundsMin[3] = ( isWater ? VK_WATER_SLOPE : VK_GLASS_SLOPE ) * rough;
		s.boundsMax[3] = idMath::TWO_PI / ( isWater ? VK_WATER_WAVELENGTH : VK_GLASS_WAVELENGTH );
		s.wave[0] = isWater ? 1.0f : 0.0f;
		s.wave[1] = isWater ? water : 0.0f;
		s.wave[2] = VK_MIRROR_BEND;
		s.wave[3] = surface.whole;
		if ( mirror > 0.0f || ( !isWater && r_vkCausticsWindowLight.GetFloat() > 0.0f ) ) {
			VK_Caustics_PickLights( surface, lights, numLights, s.lights );
		} else {
			for ( int l = 0; l < VK_CAUSTIC_LIGHTS; l++ ) {
				s.lights[l] = VK_CAUSTIC_NO_LIGHT;
			}
		}
	}
	out.counts[0] = (uint32_t)num;
	if ( num == 0 ) {
		return;
	}
	out.counts[1] = VK_TextureCode( globalImages->liquidRipplesImage, globalImages->whiteImage );
	out.counts[2] = (uint32_t)r_vkCausticsShadows.GetInteger();
	const float window = r_vkCausticsWindowLight.GetFloat();
	memcpy( &out.counts[3], &window, sizeof( window ) );
	R_LiquidRipples_GetMapping( out.ripple );
	if ( out.ripple[0] == 0.0f ) {
		out.ripple[1] = 0.0f;	// the field is flat
	}
	out.params[0] = r_vkCausticsBrightest.GetFloat();
	out.params[1] = r_liquidRippleCell.GetFloat();
	out.params[2] = VK_GLASS_COLOR_SPLIT * r_vkCausticsGlassColor.GetFloat();
	out.params[3] = VK_GLASS_LAMP / Max( r_vkCausticsGlassSharp.GetFloat(), 0.25f ) * ( r_vkCausticsShow.GetBool() ? -1.0f : 1.0f );
	for ( int i = 0; i < CAUSTICS_WAVES; i++ ) {
		out.phases[i >> 2][i & 3] = caustics->phases[i];
	}
}
