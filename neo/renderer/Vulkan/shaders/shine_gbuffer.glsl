// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Brushed metal, lacquer and cloth in the G-buffer. All three are PBR surfaces (ShadingIsPBR in scene.glsl) whose highlight
// has a shape of its own; shine_surface.glsl lights them. What a material asks for (Surface.shine, R_Shine_Pack in
// renderer/SurfaceShine.cpp) is weighed here against every texel's roughness and metalness, so one texture can hold
// brushed steel next to paint, or a uniform with its buckles, without a mask painted for it:
//		brushing shows on metal only and fades where rust or dirt has roughened it
//		the lacquer lies on what is not metal: where it has chipped off to the bare metal there is none
//		cloth is the rough, non-metallic part
// A texel that is left with nothing stays SHADING_PBR. A pass that covers a surface (dust, rust) only has to scale the
// number marked "strength" below: at 0 brushed metal and lacquer shade exactly like SHADING_PBR, cloth like a matte surface.
//
// The specular color of the G-buffer is free on PBR surfaces and holds the numbers:
//		SHADING_BRUSHED		rg = direction of the brushing in the world (EncodeNormal), b = strength: how stretched the highlight is
//		SHADING_LACQUER		r = strength of the coat, g = its roughness
//		SHADING_CLOTH		r = how much of the texel is cloth, g = tint of the sheen (0 white, 1 the cloth's color), b = strength
// Needs scene.glsl and math.glsl.
const uint SHINE_BRUSHED	= 1u;	// the kinds of Surface.shine, in its lowest two bits
const uint SHINE_LACQUER	= 2u;
const uint SHINE_CLOTH		= 3u;
const float SHINE_LEAST		= 0.02;	// less than this is not worth a model of its own

/*
====================
SHINE_Write

	t, bt: the surface's tangents in the world; skin: its scattering mask, cloth never scatters like skin
====================
*/
void SHINE_Write( uint shine, vec3 t, vec3 bt, float roughness, float metalness, float skin, inout uint model, inout vec3 specular ) {
	uint kind = shine & 3u;
	float first = float( ( shine >> 2u ) & 127u ) * ( 1.0 / 127.0 );
	float second = float( ( shine >> 9u ) & 127u ) * ( 1.0 / 127.0 );
	float metal = smoothstep( 0.3, 0.7, metalness );
	if ( kind == SHINE_BRUSHED ) {
		float stretch = first * metal * ( 1.0 - smoothstep( 0.75, 0.95, roughness ) );
		float angle = second * 3.14159265;		// from the texture's s axis towards t
		vec3 along = t * cos( angle ) + bt * sin( angle );
		if ( stretch >= SHINE_LEAST && dot( along, along ) > 1e-6 ) {
			model = SHADING_BRUSHED;
			specular = vec3( EncodeNormal( normalize( along ) ), stretch );
		}
	} else if ( kind == SHINE_LACQUER ) {
		float coat = first * ( 1.0 - metal ) * ( 1.0 - smoothstep( 0.75, 0.95, roughness ) );
		if ( coat >= SHINE_LEAST ) {
			model = SHADING_LACQUER;
			specular = vec3( coat, second, 0.0 );
		}
	} else if ( kind == SHINE_CLOTH ) {
		// leather straps and plastic buttons are smoother than the weave
		float cloth = ( 1.0 - metal ) * smoothstep( 0.35, 0.6, roughness ) * ( skin > 0.0 ? 0.0 : 1.0 );
		if ( cloth * first >= SHINE_LEAST ) {
			model = SHADING_CLOTH;
			specular = vec3( cloth, second, first );
		}
	}
}

/*
====================
SHINE_ReflectionRoughness

	Of what mirrors the room. Under lacquer that is the smooth coat, not the paint below it; f0 stays, both
	are a clear dielectric. Brushed metal and cloth mirror like any PBR surface of their roughness.
====================
*/
float SHINE_ReflectionRoughness( uint model, vec3 specular, float roughness ) {
	return model == SHADING_LACQUER ? mix( roughness, min( roughness, specular.g ), specular.r ) : roughness;
}
