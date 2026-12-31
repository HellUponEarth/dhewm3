// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// The lamp a light stands for is a tube, a panel or a bulb (renderer/LampShapes.h). Here is what the shape does: where a
// shadow ray ends on it, and where a shiny surface sees its highlight. Included by lighting_common.glsl, after Light.

const uint LAMP_BULB	= 0u;
const uint LAMP_TUBE	= 1u;
const uint LAMP_PANEL	= 2u;

/*
====================
LampFit

	How much of the lamp's length a surface at p takes into account. Like LampRadius: next to the lamp, its far end
	would lie behind the ceiling it hangs on as this surface sees it.
====================
*/
float LampFit( Light l, vec3 p ) {
	float size = max( length( l.shapeU.xyz ), length( l.shapeV.xyz ) );
	return min( 1.0, 0.5 * length( l.origin.xyz - p ) / max( size, 1e-3 ) );
}

/*
====================
LampPoint

	A point of the lamp for a shadow ray from p, from three random numbers: the angle and the distance on the disc of a
	bulb or of a tube's thickness, and the place along a tube. A panel takes the last two for its sides.
	A bulb gets the point it always had.
====================
*/
vec3 LampPoint( Light l, vec3 p, float angle, float distance, float along ) {
	vec3 target = l.origin.xyz;
	if ( l.lamp.x == LAMP_PANEL ) {
		return target + ( l.shapeU.xyz * ( along * 2.0 - 1.0 ) + l.shapeV.xyz * ( distance * 2.0 - 1.0 ) ) * LampFit( l, p );
	}
	if ( l.lamp.x == LAMP_TUBE ) {
		target += l.shapeU.xyz * ( ( along * 2.0 - 1.0 ) * LampFit( l, p ) );
	}
	float radius = LampRadius( l, p );
	if ( radius > 0.0 ) {
		// a light sized disc facing the surface
		vec3 ld = normalize( l.origin.xyz - p );
		vec3 t, b;
		Basis( ld, t, b );
		float a = angle * 6.28318531;
		float r = sqrt( distance ) * radius;
		target += ( t * cos( a ) + b * sin( a ) ) * r;
	}
	return target;
}

/*
====================
LampHighlight

	The direction in which a surface at p, seen from direction v, finds the highlight of the lamp: towards the point of
	the lamp that lies nearest to the mirrored line of sight, instead of its middle. A larger highlight would add light,
	so energy says how much weaker it has to be, by how much wider the lamp makes it than the surface's roughness alone.
	The "representative point" of Brian Karis, Real Shading in Unreal Engine 4 (SIGGRAPH 2013 course notes), for balls and
	tubes; a panel is done the same way here, with the size of a ball of its area.
====================
*/
vec3 LampHighlight( Light l, vec3 p, vec3 n, vec3 v, float roughness, out float energy ) {
	vec3 toLamp = l.origin.xyz - p;
	float perUnit = inversesqrt( max( dot( toLamp, toLamp ), 1e-6 ) );
	vec3 r = reflect( -v, n );
	float alpha = max( roughness, 0.045 );
	alpha *= alpha;
	energy = 1.0;
	if ( l.lamp.x == LAMP_TUBE ) {
		vec3 halfLength = l.shapeU.xyz * LampFit( l, p );
		vec3 start = toLamp - halfLength, whole = 2.0 * halfLength;
		float along = dot( r, whole );
		float across = dot( whole, whole ) - along * along;
		float t = across > 1e-6 ? ( dot( r, start ) * along - dot( start, whole ) ) / across : 0.5;
		toLamp = start + whole * clamp( t, 0.0, 1.0 );
		// half of what the course notes take: with all of it, the highlights of a tube summed over a floor lost up to
		// half of the point's light, with this they stay within a fifth of it (tools/lamps/energy.py)
		energy *= alpha / clamp( alpha + 0.5 * length( halfLength ) * perUnit, 0.0, 1.0 );
	} else if ( l.lamp.x == LAMP_PANEL ) {
		float fit = LampFit( l, p );
		vec3 halfU = l.shapeU.xyz * fit, halfV = l.shapeV.xyz * fit;
		vec3 facing = cross( halfU, halfV );
		float towards = dot( r, facing );
		// where the mirrored line of sight goes through the panel's plane, or where it passes its middle when it runs away
		float t = abs( towards ) > 1e-6 ? dot( toLamp, facing ) / towards : -1.0;
		vec3 at = ( t > 0.0 ? r * t : r * dot( toLamp, r ) ) - toLamp;
		toLamp += halfU * clamp( dot( at, halfU ) / dot( halfU, halfU ), -1.0, 1.0 ) + halfV * clamp( dot( at, halfV ) / dot( halfV, halfV ), -1.0, 1.0 );
		float wider = alpha / clamp( alpha + 0.564 * sqrt( length( halfU ) * length( halfV ) ) * perUnit, 0.0, 1.0 );
		energy *= wider * wider;
	}
	float radius = LampRadius( l, p );
	if ( radius > 0.0 ) {
		vec3 toLine = r * dot( toLamp, r ) - toLamp;
		toLamp += toLine * clamp( radius * inversesqrt( max( dot( toLine, toLine ), 1e-8 ) ), 0.0, 1.0 );
		float wider = alpha / clamp( alpha + 0.5 * radius * perUnit, 0.0, 1.0 );
		energy *= wider * wider;
	}
	return normalize( toLamp );
}
