// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// eyes (SHADING_EYE, renderer/Eyes.h). Doom 3 paints the white of an eye on the head and multiplies a flat picture of
// the iris over it. Here the patch that carried the picture stands for the eyeball itself: a white sphere, a clear
// dome on it that is rounder than the sphere, and the iris a little way behind the dome. The view ray is bent where
// it enters the dome and meets the iris further in, so the iris sits behind the front and shifts when the eye is seen
// from the side. Two normals leave EYE_Evaluate(): the wet front, which mirrors lamps and the room, and the surface
// below it, which takes the diffuse light. The G-buffer's normal holds the first and its specular color the second.
//
// Everything is in the eye's own frame: x across, y up, z along the gaze, the origin on the axis of the gaze, lengths
// in units of the model. EYE_DirectLight() needs pbr_brdf.glsl; define EYE_NO_LIGHT to leave it out.
const float EYE_IOR = 1.376;				// the cornea
const float EYE_CORNEA_RADIUS = 1.3;		// of the dome, in radii of the iris: 7.8 mm on a 6 mm iris
const float EYE_CHAMBER = 0.08;				// water between the rim of the dome and the iris, in radii of the iris
const float EYE_SCLERA_ROUGHNESS = 0.16;
const float EYE_CORNEA_ROUGHNESS = 0.06;
const float EYE_LAMP_ROUGHNESS = 0.11;		// lamps have a size: a point would mirror smaller than a pixel
const float EYE_MAX_HIGHLIGHT = 3.0;		// more would only feed the bloom
const float EYE_BEHIND = -0.3;				// the front bulges: its normal can face away from a lamp that the eye faces
const vec3 EYE_WHITE = vec3( 0.50, 0.47, 0.44 );		// no eye is paper white, and these levels are dark
const vec3 EYE_CORNER = vec3( 0.40, 0.30, 0.27 );	// the blood vessels gather towards the corners

struct EyeTexel {
	vec2	shift;		// add to the texture coordinates of the iris picture: where the bent ray meets the iris
	vec3	front;		// normal of the wet front
	vec3	below;		// normal of what lies below it: the white, or the bowl of the iris
	float	iris;		// 1 on the iris, 0 on the white
	float	roughness;
	vec3	tint;		// multiplies the picture
	float	fibres;		// brighter and darker streaks of a colored iris, around 0
};

/*
====================
EYE_Hash
====================
*/
float EYE_Hash( float x ) {
	return fract( sin( x * 127.1 ) * 43758.5453 );
}

/*
====================
EYE_Evaluate

	e: place on the patch from the axis of the gaze, view: towards the viewer, ball and iris: radii,
	lid: 0 at the lower lid .. 1 at the upper one, corner: 0 .. 1 from corner to corner, footprint: of a pixel
====================
*/
EyeTexel EYE_Evaluate( vec2 e, vec3 view, float ball, float iris, float lid, float corner, float footprint ) {
	EyeTexel t;
	float r = length( e );
	ball = max( ball, iris * 1.5 );
	vec3 white = normalize( vec3( e, sqrt( max( ball * ball - r * r, ball * ball * 0.05 ) ) ) );
	float dome = iris * EYE_CORNEA_RADIUS;
	float height = sqrt( max( dome * dome - r * r, 0.0 ) );
	vec3 clear = normalize( vec3( e, max( height, dome * 0.2 ) ) );
	// the dome runs into the white over a narrow ring, not at an edge
	float onDome = 1.0 - smoothstep( iris * 0.9, iris * 1.12, r );
	t.front = normalize( mix( white, clear, onDome ) );

	// the way to the iris: down from the dome to the plane of its rim, and the water below that
	float depth = ( height - sqrt( max( dome * dome - iris * iris, 0.0 ) ) + EYE_CHAMBER * iris ) * onDome;
	vec3 inward = refract( -view, t.front, 1.0 / EYE_IOR );
	// a ray that grazes the dome would run across the whole eye
	t.shift = view.z > 0.0 ? inward.xy / max( -inward.z, 0.35 ) * max( depth, 0.0 ) : vec2( 0.0 );
	vec2 at = e + t.shift;
	float ra = length( at );
	t.iris = 1.0 - smoothstep( iris * 0.93, iris * 1.05, ra );
	// the iris is a shallow bowl that faces the pupil
	// The white takes its light like the skin that it was painted on, mostly along the gaze. As a ball it would
	// catch lamps from the side that leave the socket around it dark, and eyes would shine out of dark faces.
	vec3 flatter = normalize( white + vec3( 0.0, 0.0, 3.0 ) );
	t.below = normalize( mix( flatter, normalize( vec3( -at * ( 0.3 / max( iris, 1e-4 ) ), 1.0 ) ), t.iris ) );
	t.roughness = mix( EYE_SCLERA_ROUGHNESS, EYE_CORNEA_ROUGHNESS, onDome );

	// the white: off white, redder towards the corners and darker under the lids, most under the upper one
	float side = abs( corner * 2.0 - 1.0 );
	vec3 tint = mix( EYE_WHITE, EYE_CORNER, smoothstep( 0.35, 1.0, side ) );
	// the fibres of the iris, which a picture of 128 texels across cannot hold; gone before they would shimmer
	float fine = 1.0 - smoothstep( 0.02, 0.08, footprint / max( iris, 1e-4 ) );
	float angle = atan( at.y, at.x ) * ( 48.0 / 6.2831853 );
	float lane = floor( angle ), part = fract( angle );
	part = part * part * ( 3.0 - 2.0 * part );
	float fibre = mix( EYE_Hash( lane ), EYE_Hash( mod( lane + 1.0, 48.0 ) ), part );
	float ring = ra / max( iris, 1e-4 );
	t.fibres = fine * ( fibre - 0.5 ) * 0.4 * smoothstep( 0.3, 0.55, ring ) * t.iris;
	// the rim of the iris is darker: the white overlaps it there
	float rim = 1.0 - 0.45 * smoothstep( 0.72, 1.0, ring ) * ( 1.0 - smoothstep( 1.0, 1.15, ring ) );
	tint = mix( tint, vec3( 0.62 ), t.iris ) * rim;
	// The lids shade the eye, the upper one most. The patch has no edge to measure from, but its outline is close
	// to a diamond between the corners and the middle of the lids, so the two distances added up are 1 near it.
	float up = lid * 2.0 - 1.0;
	float edge = abs( up ) + side;
	float lids = mix( 1.0, 0.45, smoothstep( 0.7, 1.25, edge ) ) * mix( 1.0, 0.7, smoothstep( 0.1, 1.0, up ) );
	t.tint = tint * lids;
	return t;
}

#ifndef EYE_NO_LIGHT		// the material pass evaluates eyes, it does not light them
/*
====================
EYE_DirectLight

	front and below are the two normals of EYE_Evaluate(), iris its mask
====================
*/
vec3 EYE_DirectLight( vec3 front, vec3 below, vec3 l, vec3 v, vec3 albedo, float iris, float roughness, float specularScale ) {
	// An eye lies in its socket: a lamp behind the face must not light the side of the ball that the bulging normals
	// turn towards it, or eyes would glow in faces that are dark.
	float facing = dot( below, l );
	float socket = smoothstep( 0.0, 0.25, facing );
	float white = clamp( facing, 0.0, 1.0 );
	// the dome bends the light onto the iris, and gathers light from the side on the far half of it
	vec3 bent = -refract( -l, front, 1.0 / EYE_IOR );
	float lit = clamp( dot( below, bent ), 0.0, 1.0 );
	float colored = lit * ( 1.0 + 0.3 * pow( 1.0 - clamp( dot( front, l ), 0.0, 1.0 ), 3.0 ) ) * socket;
	vec3 diffuse = albedo * mix( white, colored, iris );

	float nl = clamp( dot( front, l ), 0.0, 1.0 );
	float nv = max( abs( dot( front, v ) ), 1.0e-4 );
	vec3 h = normalize( l + v );
	float alpha = max( roughness, EYE_LAMP_ROUGHNESS );
	alpha *= alpha;
	float a2 = alpha * alpha;
	float f = PBR_F_Schlick( vec3( EYE_F0 ), clamp( dot( v, h ), 0.0, 1.0 ) ).r * specularScale;
	float lobe = PBR_D_GGX( clamp( dot( front, h ), 0.0, 1.0 ), a2 ) * PBR_V_SmithGGXCorrelated( nv, nl, a2 ) * PBR_PI;
	return diffuse * ( 1.0 - f ) + vec3( min( f * lobe, EYE_MAX_HIGHLIGHT ) * nl * socket );
}
#endif
