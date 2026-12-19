#version 460
// Code Modification - Vulkan Renderer: see stage.vert.
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout( location = 0 ) in vec4 inTexCoord;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec3 inNormal;
layout( location = 3 ) in vec3 inToEye;

layout( location = 0 ) out vec4 outColor;

void main() {
	int slot = parms.texInfo.x;
	int samp = parms.texInfo.y;
	int type = parms.texInfo.z;
	int texgen = parms.texInfo.w;

	vec4 texel;
	if ( texgen == TG_REFLECT_CUBE ) {
		// per pixel reflection in object space, turned into a world space direction (environment.vfp)
		vec3 N = normalize( inNormal );
		vec3 toEye = normalize( inToEye );
		vec3 R = 2.0 * dot( N, toEye ) * N - toEye;
		vec3 W = vec3( dot( parms.modelMatrixX.xyz, R ), dot( parms.modelMatrixY.xyz, R ), dot( parms.modelMatrixZ.xyz, R ) );
		texel = texture( samplerCube( texturesCube[slot], samplers[samp] ), W );
	} else if ( type == TT_CUBE ) {
		texel = texture( samplerCube( texturesCube[slot], samplers[samp] ), inTexCoord.xyz );
	} else if ( type == TT_3D ) {
		texel = texture( sampler3D( textures3D[slot], samplers[samp] ), inTexCoord.xyz / inTexCoord.w );
	} else {
		texel = texture( sampler2D( textures2D[slot], samplers[samp] ), inTexCoord.xy / inTexCoord.w );
	}

	vec4 color = texel * inColor;

	// bumpInfo.z: preview lighting of the diffuse stage until the lighting passes exist (headlight)
	if ( parms.bumpInfo.z != 0 ) {
		float NdotE = abs( dot( normalize( inNormal ), normalize( inToEye ) ) );
		color.rgb *= 0.25 + 0.75 * NdotE;
	}

	int func = int( parms.alphaTest.x );
	if ( func == ATEST_GREATER && !( color.a > parms.alphaTest.y ) ) {
		discard;
	} else if ( func == ATEST_EQ_255 && color.a < 1.0 ) {
		discard;
	} else if ( func == ATEST_LT_128 && !( color.a < 0.5 ) ) {
		discard;
	} else if ( func == ATEST_GE_128 && !( color.a >= 0.5 ) ) {
		discard;
	}
	outColor = color;
}
// End of Code Modification - Vulkan Renderer
