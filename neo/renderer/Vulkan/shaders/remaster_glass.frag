#version 460
// Code Modification - Remaster Glass (Vulkan): GLSL version of mods/d3remaster/glprogs/d3remaster_glass.vfp,
// which the Vulkan renderer can't run (ARB programs are gone). Same look: refraction through the normal
// map, a blurred and lightened frosted border on each texture tile broken up by the frost pattern, the
// colour map as a tint, the additive map as grime, and a Schlick Fresnel reflection of the cube map.
// Differences from the ARB version: the frost blur is a disk of taps over _currentRender (the Vulkan
// renderer has no mipmapped _currentRenderBlur), the tangent frame comes from screen derivatives
// (stage.vert passes no tangents), and the smudge reflection mask is not used.
//   texInfo: normal map      tex1Info: _currentRender   tex2Info: tint (colour map)
//   tex3Info: frost pattern  tex4Info: environment cube bumpInfo: additive overlay (x slot, y sampler)
//   prog[0..3]: the material's vertexParm 0..3 (the .vfp's local[0..3])
//   extra[0]: projection[0][0], window height, 0, 0
//   extra[2]: viewport x, y (OpenGL), 1 / width, 1 / height    extra[3]: _currentRender's used area (s, t)
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

vec4 Tex2D( ivec4 info, vec2 uv ) {
	return texture( sampler2D( textures2D[info.x], samplers[info.y] ), uv );
}

vec3 SceneAt( vec2 uv ) {
	uv = clamp( uv, 0.0, 1.0 ) * parms.extra[3].xy;
	return textureLod( sampler2D( textures2D[parms.tex1Info.x], samplers[parms.tex1Info.y] ), uv, 0.0 ).rgb;
}

void main() {
	const vec4 l0 = parms.prog[0];	// tint scale, normal strength, frost width, frost strength
	const vec4 l1 = parms.prog[1];	// refraction, frost blur, F0, reflection strength
	const vec4 l2 = parms.prog[2];	// colour rgb, tint strength
	const vec4 l3 = parms.prog[3];	// tint gain, overlay strength, frost pattern scale, frost whitening
	vec2 st = inTexCoord.xy / inTexCoord.w;

	// frosted edge: distance to the nearest border of the texture tile, broken up by the frost pattern
	vec2 f = fract( st );
	float border = min( min( f.x, f.y ), min( 1.0 - f.x, 1.0 - f.y ) );
	float edge = clamp( 1.0 - border / max( l0.z, 1e-4 ), 0.0, 1.0 );
	vec2 frostUV = st * l3.z;
	float fp = parms.tex3Info.x >= 0 ? Tex2D( parms.tex3Info, frostUV ).r : 0.5;
	edge = clamp( edge * ( fp * 1.6 + 0.45 ), 0.0, 1.0 );
	edge = edge * edge * ( 3.0 - 2.0 * edge ) * l0.w;

	// tangent space normal: the normal map plus frost relief from the pattern's slope
	vec3 N = Tex2D( parms.texInfo, st ).rgb * 2.0 - 1.0;
	N = mix( vec3( 0.0, 0.0, 1.0 ), N, l0.y );
	vec2 Nf = vec2( 0.0 );
	if ( parms.tex3Info.x >= 0 ) {
		Nf.x = fp - Tex2D( parms.tex3Info, frostUV + vec2( 0.015625, 0.0 ) ).r;
		Nf.y = fp - Tex2D( parms.tex3Info, frostUV + vec2( 0.0, 0.015625 ) ).r;
		Nf *= 4.0;
	}
	N.xy += Nf * edge;
	N = normalize( N );

	// refraction, scaled down with distance like the stock heat haze programs
	float depth = 1.0 / gl_FragCoord.w;
	float k = min( parms.extra[0].x / max( depth, 1.0 ), 0.02 );
	vec2 pixel = vec2( gl_FragCoord.x - parms.extra[2].x, ( parms.extra[0].y - gl_FragCoord.y ) - parms.extra[2].y );
	vec2 screen = pixel * parms.extra[2].zw;
	// screen y runs down in the _currentRender copy, the normal map's t up the pane: flip t
	vec2 center = clamp( screen + vec2( N.x, -N.y ) * k * l1.x, 0.0, 1.0 );
	vec3 col = SceneAt( center );

	// frost blur: a rotated golden angle disk of taps, the radius shrinking with distance
	float radius = k * l1.y * edge;
	if ( radius * max( 1.0 / parms.extra[2].z, 1.0 / parms.extra[2].w ) > 0.75 ) {
		// interleaved gradient noise turns the pattern per pixel; temporal AA smooths what's left
		float rot = 6.2831853 * fract( 52.9829189 * fract( dot( gl_FragCoord.xy, vec2( 0.06711056, 0.00583715 ) ) ) );
		vec3 acc = vec3( 0.0 );
		const int TAPS = 16;
		for ( int i = 0; i < TAPS; i++ ) {
			float r = sqrt( ( float( i ) + 0.5 ) / float( TAPS ) ) * radius;
			float a = float( i ) * 2.39996323 + rot;
			// the frost relief skews the taps a little so the blur isn't a perfect disk
			vec2 o = vec2( cos( a ), sin( a ) ) * r + Nf * 0.2 * radius;
			acc += SceneAt( center + o * vec2( 1.0, parms.extra[2].w / parms.extra[2].z ) );
		}
		col = mix( col, acc / float( TAPS ), clamp( edge * 2.0, 0.0, 1.0 ) );
	}
	// frost scatters light: lighter and less saturated
	float lumi = dot( col, vec3( 0.299, 0.587, 0.114 ) );
	col = mix( col, vec3( lumi * 1.15 + 0.06 ), edge * l3.w );

	// tint and grime
	vec2 tintUV = st * l0.x;
	vec3 tint = Tex2D( parms.tex2Info, tintUV ).rgb * l3.x * l2.rgb;
	col *= mix( vec3( 1.0 ), tint, l2.w );
	if ( parms.bumpInfo.x >= 0 ) {
		col += texture( sampler2D( textures2D[parms.bumpInfo.x], samplers[parms.bumpInfo.y] ), tintUV ).rgb * l2.rgb * l3.y;
	}

	// tangent frame from screen derivatives of the object space position and texture coordinates
	vec3 P = parms.localViewOrigin.xyz - inToEye;
	vec3 dp1 = dFdx( P ), dp2 = dFdy( P );
	vec2 duv1 = dFdx( st ), duv2 = dFdy( st );
	vec3 Ng = normalize( inNormal );
	vec3 dp2perp = cross( dp2, Ng ), dp1perp = cross( Ng, dp1 );
	vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
	vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
	float invmax = inversesqrt( max( max( dot( T, T ), dot( B, B ) ), 1e-20 ) );
	vec3 No = normalize( T * invmax * N.x + B * invmax * N.y + Ng * N.z );

	// Schlick Fresnel, two sided panes
	vec3 E = normalize( inToEye );
	float ndv = dot( No, E );
	if ( ndv < 0.0 ) {
		No = -No;
		ndv = -ndv;
	}
	float F = mix( l1.z, 1.0, pow( max( 1.0 - ndv, 0.0 ), 5.0 ) );
	F *= 1.0 - edge * 0.6;	// frost scatters the mirror image too
	F *= l1.w;
	if ( parms.tex4Info.x >= 0 && F > 0.0 ) {
		vec3 R = 2.0 * ndv * No - E;
		vec3 W = vec3( dot( parms.modelMatrixX.xyz, R ), dot( parms.modelMatrixY.xyz, R ), dot( parms.modelMatrixZ.xyz, R ) );
		vec3 refl = texture( samplerCube( texturesCube[parms.tex4Info.x], samplers[parms.tex4Info.y] ), W ).rgb;
		col = mix( col, refl, clamp( F, 0.0, 1.0 ) );
	}
	outColor = vec4( col, 1.0 );
}
// End of Code Modification - Remaster Glass (Vulkan)
