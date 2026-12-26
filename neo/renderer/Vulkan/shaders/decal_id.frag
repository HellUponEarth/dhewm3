#version 460
// The level's own decals as numbers, one byte per pixel (../vk_level_decals.cpp). Reads no textures: where the decal is
// transparent decals_level.comp finds out, and no other decal is there (LevelDecals.cpp takes care of that).
#extension GL_GOOGLE_include_directive : require
#include "material_common.glsl"
#include "decal.glsl"
#include "decal_surface.glsl"

layout( location = 2 ) in vec3 inNormal;
layout( location = 5 ) in vec3 inWorld;

layout( location = 0 ) out uint outNumber;

void main() {
	if ( !DecalOnSurface( gl_FragCoord, inWorld, inNormal ) ) {
		discard;
	}
	outNumber = parms.join;
}
