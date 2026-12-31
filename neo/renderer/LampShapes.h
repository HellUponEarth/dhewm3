/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __LAMPSHAPES_H__
#define __LAMPSHAPES_H__

// A light of a level is a point. The lamp it stands for is a tube, a panel or a bulb, and it shines more in some directions
// than in others. Both are worked out here, once for every light that stays where it is:
//
//	the shape		from the glowing part of the lamp's model, if the light sits in one, else from the name of its material.
//					Shadows soften along a tube and stay sharp across it, and a shiny surface shows a highlight of that shape.
//	the profile		how much light leaves in which direction, around the direction the lamp is mounted in. Read from the
//					photometric files that lamp makers publish (IES LM-63, type C), or one of the built-in ones.
//
// Only the lighting changes. The lights of a level stay where they are, with the colour, size and pictures they have.
//
// lamps/*.txt in the game folder or a mod names lamps by hand. A block is for the model of a lamp or for a light material:
//
//	models/mapobjects/lights/cagelight/cagelight.lwo {
//		shape	tube 48 3				// tube <length> <thickness>, panel <length> <width> or bulb <diameter>, in units
//		along	x						// optional: the axis of the model (of the light, for a material) the length runs
//										// along, and "across" for a panel's width. Default: the longest ones.
//		profile	lamps/vapor_tight.ies	// a file, or bulkhead, tube, panel, downlight, none
//	}
//
// The console command listLamps prints what became of every light seen so far.
//
// Where to start a change:
//	another built-in profile		builtinProfiles[] in LampShapes.cpp
//	how a shape is found			R_Lamps_Resolve
//	what a shape does to a shadow	LampPoint in shaders/lamp_shape.glsl, to a highlight: LampHighlight

class idCmdArgs;
class idImage;
class idRenderLightLocal;

typedef enum {
	LAMP_BULB,
	LAMP_TUBE,
	LAMP_PANEL
} lampShape_t;

typedef struct lamp_s {
	lampShape_t		shape;
	bool			relative;		// halfU, halfV count in lamp radii (R_LampRadius): nothing was there to measure
	float			radius;			// of a bulb, half the thickness of a tube; < 0: R_LampRadius decides
	idVec3			u, v;			// unit length: along the tube, the two sides of a panel
	float			halfU, halfV;
	float			maxU, maxV;		// in units, what fits between the walls around the lamp
	idVec3			aim;			// the direction the lamp is mounted in, zero: not known
	idVec3			side;			// horizontal zero of the profile, at right angles to aim
	idImage *		profile;		// NULL: the same in all directions
	float			profileScale;	// what the brightest texel of the image stands for
} lamp_t;

// size of a profile image: horizontal angle 0..360 by vertical angle 0..180, both ends included
const int LAMP_PROFILE_WIDTH = 64;
const int LAMP_PROFILE_HEIGHT = 128;

void	R_Lamps_BeginMap( void );
void	R_Lamps_Clear( lamp_t &lamp );
void	R_Lamps_Resolve( idRenderLightLocal *light );
void	R_ListLamps_f( const idCmdArgs &args );		// "listLamps"

#endif /* !__LAMPSHAPES_H__ */
