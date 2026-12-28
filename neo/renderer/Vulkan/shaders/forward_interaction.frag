// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#version 460
// Code Modification - Vulkan Renderer Stage 6: forward interaction of a translucent surface with one light
// stage, added to the framebuffer. The math of the stock interaction program and of the deferred
// lighting pass (lighting.comp): light image * falloff * N.L * ( diffuse + specular map * 2 * specular
// table( N.H ) ), times the vertex color; ambient lights skip the normal and the specular. A ray traced
// shadow per pixel like the opaque surfaces get (the old renderer never shadowed translucent surfaces;
// r_vkTranslucentShadows 0 keeps that).
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#include "forward_common.glsl"

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

#include "rt_shadow.glsl"

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec2 inTexCoord;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inTangent;
layout( location = 4 ) in vec3 inBinormal;
layout( location = 5 ) in vec4 inColor;

layout( location = 0 ) out vec4 outColor;

vec4 Sample( uint code, vec2 uv ) {
	uint slot = code & 0xffffffu;
	uint samplerIndex = min( code >> 24u, uint( NUM_SAMPLERS - 1 ) );
	return texture( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), uv );
}

vec2 TransformST( const vec4 rows[2], vec2 st ) {
	return vec2( dot( rows[0].xy, st ) + rows[0].w, dot( rows[1].xy, st ) + rows[1].w );
}

vec3 SafeNormalize( vec3 v ) {
	float l = dot( v, v );
	return l > 1e-12 ? v * inversesqrt( l ) : v;
}

vec3 ObjectToWorldVector( vec3 v ) {
	return vec3( dot( fw.modelRows[0].xyz, v ), dot( fw.modelRows[1].xyz, v ), dot( fw.modelRows[2].xyz, v ) );
}

void main() {
	vec4 p = vec4( inPosition, 1.0 );
	float q = dot( fw.lightProject[2], p );
	if ( q <= 0.0 ) {
		discard;
	}
	vec2 lightST = vec2( dot( fw.lightProject[0], p ), dot( fw.lightProject[1], p ) ) / q;
	vec3 light = Sample( fw.textures0.x, lightST ).rgb * Sample( fw.textures0.y, vec2( dot( fw.lightProject[3], p ), 0.5 ) ).rgb;
	if ( max( light.r, max( light.g, light.b ) ) <= 0.0 ) {
		discard;
	}

	vec4 vertexScale = vec4( 1.0 );
	if ( fw.textures1.z == VERTEX_COLOR_MODULATE ) {
		vertexScale = inColor;
	} else if ( fw.textures1.z == VERTEX_COLOR_INVERSE ) {
		vertexScale = vec4( 1.0 - inColor.rgb, inColor.a );
	}
	vec3 diffuse = Sample( fw.textures0.w, TransformST( fw.diffuseMatrix, inTexCoord ) ).rgb * fw.diffuseColor.rgb;

	vec3 color;
	uint flags = fw.textures1.y;
	vec3 n = SafeNormalize( inNormal );
	if ( ( flags & FORWARD_AMBIENT ) != 0u ) {
		color = diffuse * light;
	} else {
		vec3 t = SafeNormalize( inTangent );
		vec3 b = SafeNormalize( inBinormal );
		vec3 local = DecodeNormalMapTexel( Sample( fw.textures0.z, TransformST( fw.bumpMatrix, inTexCoord ) ) );
		vec3 bumped = SafeNormalize( t * local.x + b * local.y + n * local.z );
		vec3 l = normalize( fw.localLightOrigin.xyz - inPosition );
		float nl = dot( bumped, l );
		if ( nl <= 0.0 ) {
			discard;
		}
		vec3 v = normalize( fw.localViewOrigin.xyz - inPosition );
		vec3 h = normalize( l + v );
		vec3 specular = vec3( 0.0 );
		if ( ( flags & FORWARD_SPECULAR ) != 0u ) {
			specular = Sample( fw.textures1.x, TransformST( fw.specularMatrix, inTexCoord ) ).rgb * fw.specularColor.rgb
				* ( 2.0 * SpecularTable( dot( bumped, h ) ) );
		}
		// Code Modification - Linear Light: this pass adds to the finished picture, in display values. The falloff around a
		// shape is the one its neighbors have, or a decal would stand out from its wall at shallow light.
		color = ( diffuse + specular ) * ( ( flags & FORWARD_LINEAR ) != 0u ? sqrt( nl ) : nl ) * light;
	}
	color *= vertexScale.rgb;

	if ( ( flags & FORWARD_SHADOWS ) != 0u ) {
		vec3 world = vec3( dot( fw.modelRows[0], p ), dot( fw.modelRows[1], p ), dot( fw.modelRows[2], p ) );
		vec3 wn = SafeNormalize( ObjectToWorldVector( n ) );
		float depth = 1.0 / gl_FragCoord.w;
		float bias = fw.shadow.x + fw.shadow.y * depth;
		vec3 target = fw.globalLightOrigin.xyz;
		vec3 ld = normalize( target - world );
		// off the surface towards the light (a translucent surface has no "inside" to step out of)
		vec3 origin = world + ld * bias + wn * ( dot( wn, ld ) >= 0.0 ? bias : -bias );
		if ( fw.shadow.z > 0.0 ) {
			float noise = fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );
			vec3 tt = normalize( abs( ld.z ) < 0.9 ? cross( ld, vec3( 0.0, 0.0, 1.0 ) ) : cross( ld, vec3( 1.0, 0.0, 0.0 ) ) );
			vec3 bb = cross( ld, tt );
			float a = noise * 6.28318531;
			float r = sqrt( fract( noise * 7.0 + 0.5 ) ) * min( fw.shadow.z, 0.25 * length( fw.globalLightOrigin.xyz - world ) );	// Code Modification - Lamp Sizes
			target += ( tt * cos( a ) + bb * sin( a ) ) * r;
		}
		// Code Modification - Quake 4 Vulkan: lights with renderLight_t::q4.noDynamicShadows
		color *= TraceShadowMask( origin, target, ( flags & FORWARD_WORLD_SHADOWS ) != 0u ? RT_MASK_WORLD_SHADOW : RT_MASK_SHADOW );
		// End of Code Modification - Quake 4 Vulkan
	}
	// additive: the alpha of the framebuffer stays
	outColor = vec4( max( color, vec3( 0.0 ) ), 0.0 );
}
// End of Code Modification - Vulkan Renderer Stage 6
