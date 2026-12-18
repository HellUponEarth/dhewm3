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

#ifndef __LIQUIDINTERACTION_H__
#define __LIQUIDINTERACTION_H__

// Code Modification - Shallow Water Simulation: Shared game <-> renderer encoding for liquid disturbers.
//
// The game code can only reach a liquid render model through the generic idRenderModel
// interface, and that interface must stay binary compatible with existing game DLLs (mods).
// So, like _beam, _sprite and md3 models already do, the liquid model reads its per-entity
// input from the model specific shader parms 8 - 11 of the renderEntity_t:
//
//   parm  8 / 10 : packed (u, v) position of disturber 0 / 1 in the model's [0, 1] grid space
//   parm  9 / 11 : packed (radius, depth) of disturber 0 / 1, radius relative to the model's size along x
//                  (10 bits), depth below the rest plane in world units (12 bits)
//
// A value of 0 in the position parm means "no disturber". All packed values stay below 2^24
// so they are represented exactly by a float. Only the shallow water solver (r_liquidSim 1)
// reads these parms; the original id solver ignores them.

const int SHADERPARM_LIQUID_POS0	= 8;
const int SHADERPARM_LIQUID_SHAPE0	= 9;
const int SHADERPARM_LIQUID_POS1	= 10;
const int SHADERPARM_LIQUID_SHAPE1	= 11;
const int LIQUID_MAX_DISTURBERS		= 2;

const int LIQUID_PACK_POS_STEPS		= 2047;	// 11 bits per axis
const int LIQUID_PACK_RADIUS_STEPS	= 1023;	// radius in [0, 1] grid space, 10 bits
const float LIQUID_PACK_MAX_DEPTH	= 4095.0f;	// depth in world units, 12 bits

ID_INLINE float Liquid_PackPosition( float u, float v ) {
	int qu = (int)( idMath::ClampFloat( 0.0f, 1.0f, u ) * LIQUID_PACK_POS_STEPS + 0.5f );
	int qv = (int)( idMath::ClampFloat( 0.0f, 1.0f, v ) * LIQUID_PACK_POS_STEPS + 0.5f );
	return (float)( qu * ( LIQUID_PACK_POS_STEPS + 1 ) + qv + 1 );
}

ID_INLINE bool Liquid_UnpackPosition( float packed, float &u, float &v ) {
	int p = (int)packed - 1;
	if ( p < 0 || p >= ( LIQUID_PACK_POS_STEPS + 1 ) * ( LIQUID_PACK_POS_STEPS + 1 ) ) {
		return false;
	}
	u = (float)( p / ( LIQUID_PACK_POS_STEPS + 1 ) ) / LIQUID_PACK_POS_STEPS;
	v = (float)( p % ( LIQUID_PACK_POS_STEPS + 1 ) ) / LIQUID_PACK_POS_STEPS;
	return true;
}

ID_INLINE float Liquid_PackShape( float radius, float depth ) {
	int qr = (int)( idMath::ClampFloat( 0.0f, 1.0f, radius ) * LIQUID_PACK_RADIUS_STEPS + 0.5f );
	int qd = (int)( idMath::ClampFloat( 0.0f, LIQUID_PACK_MAX_DEPTH, depth ) + 0.5f );
	return (float)( qd * ( LIQUID_PACK_RADIUS_STEPS + 1 ) + qr );
}

ID_INLINE void Liquid_UnpackShape( float packed, float &radius, float &depth ) {
	int p = (int)packed;
	if ( p < 0 ) {
		p = 0;
	}
	radius = (float)( p % ( LIQUID_PACK_RADIUS_STEPS + 1 ) ) / LIQUID_PACK_RADIUS_STEPS;
	depth = (float)( p / ( LIQUID_PACK_RADIUS_STEPS + 1 ) );
}
// End of Code Modification - Shallow Water Simulation

#endif /* !__LIQUIDINTERACTION_H__ */
