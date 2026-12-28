// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer: shared declarations of the stage 1 shaders.
// Binding numbers follow NVRHI's Vulkan binding offsets: textures (SRV) 0+, samplers 128+,
// constant buffers 256+. Set 0 is the per draw layout, set 1 the bindless texture table.

#extension GL_EXT_nonuniform_qualifier : require

#define NUM_SAMPLERS 36

layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];

// the bindless table: one descriptor array, read as 2D, cube or 3D textures
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];
layout( set = 1, binding = 0 ) uniform textureCube texturesCube[];
layout( set = 1, binding = 0 ) uniform texture3D textures3D[];

// must match vkStageUniforms_t in vk_backend.cpp (std140)
layout( set = 0, binding = 256, std140 ) uniform StageParms {
	mat4	mvp;				// OpenGL clip space
	vec4	texMatrixS;			// texture matrix rows applied to (s, t, r, q)
	vec4	texMatrixT;
	vec4	texGenS;			// screen texgen planes (object space)
	vec4	texGenT;
	vec4	texGenQ;
	vec4	modelMatrixX;		// rows of the model matrix (reflection cube maps)
	vec4	modelMatrixY;
	vec4	modelMatrixZ;
	vec4	localViewOrigin;
	vec4	color;				// stage color
	vec4	vertexColorScale;	// vertex color * scale + add, then * color
	vec4	vertexColorAdd;
	vec4	clipPlane;			// object space, (0,0,0,1) when unused
	ivec4	texInfo;			// x = table slot, y = sampler, z = texture type, w = texgen
	ivec4	bumpInfo;			// x = bump map slot (-1 none), y = sampler
	vec4	alphaTest;			// x = function, y = reference
	// Code Modification - Vulkan Renderer Stage 6: lightvolume.frag and heathaze.frag
	ivec4	tex1Info;			// second texture: slot (-1 none), sampler, type
	ivec4	tex2Info;			// third texture
	vec4	extra[4];			// program specific
	// End of Code Modification - Vulkan Renderer Stage 6
	// Code Modification - Remaster Glass (Vulkan): remaster_glass.frag / remaster_liquid.frag
	ivec4	tex3Info;			// fourth texture
	ivec4	tex4Info;			// fifth texture
	vec4	prog[4];			// the material stage's vertexParms
	// End of Code Modification - Remaster Glass (Vulkan)
} parms;

// texgen modes (texInfo.w)
#define TG_EXPLICIT			0
#define TG_DIFFUSE_CUBE		1
#define TG_SKYBOX_CUBE		2
#define TG_SCREEN			3
#define TG_REFLECT_CUBE		4

// texture types (texInfo.z)
#define TT_2D				0
#define TT_CUBE				1
#define TT_3D				2

// alpha test functions (alphaTest.x)
#define ATEST_NONE			0
#define ATEST_GREATER		1
#define ATEST_EQ_255		2
#define ATEST_LT_128		3
#define ATEST_GE_128		4
// End of Code Modification - Vulkan Renderer
