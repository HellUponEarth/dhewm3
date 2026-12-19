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

// Code Modification - Clustered Forward: clustered forward shading of opaque surfaces.
//
// Why this exists
// ---------------
// The original ARB2 backend draws every light / surface interaction in its own additive pass:
// a surface hit by N lights is rasterized, textured and blended N times. idTech 6 replaced this
// with clustered forward shading: the view frustum is cut into a 3D grid of cells ("clusters",
// screen tiles x exponential depth slices), the CPU writes the list of lights touching each
// cluster, and every opaque surface is drawn ONCE with a shader that loops over the lights of
// the cluster its pixel falls into.
//
// What is clustered, and what stays on the original path
// ------------------------------------------------------
// The per light work of this engine cannot all be folded into one pass. A light is only handled
// here when its opaque interactions need no per light screen state:
// * no stencil shadow volumes (noShadows lights, r_shadows 0, no caster in range, or shadow maps on).
//   Stencil shadows need a stencil clear per light.
// * shadow mapped lights only when their shadows are in the shadow map atlas (r_shadowMapping 1 +
//   r_shadowMapAtlas 1): the shader then samples the atlas itself with the same projection, tile,
//   bias and PCF taps as the atlas mask pass of tr_shadowmap.cpp. A shadow mapped light that didn't
//   fit into the atlas uses the per light shadow map, which keeps its term in destination alpha.
// * no normal map self shadows (r_normalMapShadows), which also live in destination alpha.
// * not an ambient, fog or blend light, every active light stage has a 2D image, and there is
//   room for it in the light data / image atlases.
// Everything else (shadowed lights, translucent interactions of all lights, indirect lighting)
// keeps using the original multipass code unchanged and is simply added on top, because light
// accumulation is additive and order independent.
//
// Matching the original look
// --------------------------
// * The fragment shader reproduces the math of the stock interaction program (bump N.L, light
//   projection * falloff, specular through the engine's _specularTable ramp, specular map x 2,
//   vertex color modes, the same stage / color / texture matrix rules as
//   RB_CreateSingleDrawInteractions), including dhewm3's per pass clamp and gamma-in-shader.
//   Mod interaction.vfp replacements are NOT used by this path; leave r_clusteredForward at 0 for
//   mods that ship their own interaction shader.
// * Each light only lights the surfaces it has an interaction with in the original renderer
//   (area portals, suppressed views, ...): every drawn surface group gets a light mask row.
// * Back facing triangles are rejected per light like R_CreateLightTris() does, using the
//   screen space derivative face normal.
// * The light vector and half angle are normalized per pixel instead of per vertex, which is
//   slightly more accurate on large triangles close to a light.
//
// Costs (only when r_clusteredForward is 1)
// -----------------------------------------
// * GPU memory: 2048x2048 RGBA8 light image atlas (16 MB), 256x64 falloff atlas, a 16x256 RGBA32F
//   light table, the cluster grid, a light index list (<= 8 MB worst case) and a light mask texture.
// * CPU: one light / cluster assignment per view, spread over the job system (com_jobs 1);
//   one hash lookup per interaction to group surfaces.
// * GPU: one extra full screen worth of opaque surfaces is shaded once, with a loop over the
//   cluster's lights, instead of one blended pass per light. The win grows with the number of
//   unshadowed lights per pixel; a view with only shadowed lights costs nothing but the light scan.
// With r_clusteredForward 0 (the default) none of this is allocated or run.
//
// Provenance: original GPLv3 code written for this project. The technique follows the public
// descriptions of clustered shading (Olsson, Billeter, Assarsson, "Clustered Deferred and Forward
// Shading", HPG 2012) and of idTech 6 (Sousa / Geffroy, "The devil is in the details",
// SIGGRAPH 2016 Advances). No code was taken from those sources.

#include "sys/platform.h"
#include "idlib/containers/HashIndex.h"
#include "framework/JobSystem.h"

#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/tr_postprocess.h"
// Code Modification - PBR Direct Lighting: shared GGX model
#include "renderer/PBRShading.h"
// End of Code Modification - PBR Direct Lighting

/*
=================================================================================

GL constants and entry points that may be missing from older system headers

=================================================================================
*/

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

#define CF_GL_FRAMEBUFFER					0x8D40
#define CF_GL_FRAMEBUFFER_BINDING			0x8CA6
#define CF_GL_COLOR_ATTACHMENT0				0x8CE0
#define CF_GL_FRAMEBUFFER_COMPLETE			0x8CD5
#define CF_GL_RGBA32F						0x8814
#define CF_GL_LUMINANCE32F					0x8818
#define CF_GL_LUMINANCE_ALPHA32F			0x8819
#define CF_GL_FRAGMENT_SHADER				0x8B30
#define CF_GL_VERTEX_SHADER					0x8B31
#define CF_GL_COMPILE_STATUS				0x8B81
#define CF_GL_LINK_STATUS					0x8B82
#define CF_GL_INFO_LOG_LENGTH				0x8B84
#define CF_GL_CLAMP_TO_EDGE					0x812F

typedef void	( APIENTRYP cfGenFramebuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP cfDeleteFramebuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP cfBindFramebuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP cfFramebufferTexture2D_t )( GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level );
typedef GLenum	( APIENTRYP cfCheckFramebufferStatus_t )( GLenum target );

typedef GLuint	( APIENTRYP cfCreateShader_t )( GLenum type );
typedef void	( APIENTRYP cfDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP cfShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP cfCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP cfGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP cfGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP cfCreateProgram_t )( void );
typedef void	( APIENTRYP cfDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP cfAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP cfBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP cfLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP cfGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP cfGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP cfUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP cfGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP cfUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP cfUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP cfUniform2f_t )( GLint location, GLfloat v0, GLfloat v1 );
typedef void	( APIENTRYP cfUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP cfUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP cfUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP cfUniformMatrix4fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );

// own entry points (cf prefix), so this file does not depend on the qgl tables or the other
// GLSL users (post processing, shadow maps) and can be enabled / disabled on its own
static struct cfGL_t {
	cfGenFramebuffers_t				GenFramebuffers;
	cfDeleteFramebuffers_t			DeleteFramebuffers;
	cfBindFramebuffer_t				BindFramebuffer;
	cfFramebufferTexture2D_t		FramebufferTexture2D;
	cfCheckFramebufferStatus_t		CheckFramebufferStatus;

	cfCreateShader_t				CreateShader;
	cfDeleteShader_t				DeleteShader;
	cfShaderSource_t				ShaderSource;
	cfCompileShader_t				CompileShader;
	cfGetShaderiv_t					GetShaderiv;
	cfGetShaderInfoLog_t			GetShaderInfoLog;
	cfCreateProgram_t				CreateProgram;
	cfDeleteProgram_t				DeleteProgram;
	cfAttachShader_t				AttachShader;
	cfBindAttribLocation_t			BindAttribLocation;
	cfLinkProgram_t					LinkProgram;
	cfGetProgramiv_t				GetProgramiv;
	cfGetProgramInfoLog_t			GetProgramInfoLog;
	cfUseProgram_t					UseProgram;
	cfGetUniformLocation_t			GetUniformLocation;
	cfUniform1i_t					Uniform1i;
	cfUniform1f_t					Uniform1f;
	cfUniform2f_t					Uniform2f;
	cfUniform3f_t					Uniform3f;
	cfUniform4f_t					Uniform4f;
	cfUniform4fv_t					Uniform4fv;
	cfUniformMatrix4fv_t			UniformMatrix4fv;
} cfgl;

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_clusteredForward( "r_clusteredForward", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Shade opaque surfaces once with all their unshadowed lights (clustered forward rendering). Shadowed lights and translucent surfaces keep the original multipass path. 0 = original multipass renderer" );
idCVar r_clusteredGridX( "r_clusteredGridX", "16", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Clustered forward: number of screen tiles horizontally", 1, 64 );
idCVar r_clusteredGridY( "r_clusteredGridY", "9", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Clustered forward: number of screen tiles vertically", 1, 64 );
idCVar r_clusteredGridZ( "r_clusteredGridZ", "24", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Clustered forward: number of exponential depth slices", 1, 64 );
idCVar r_clusteredFarZ( "r_clusteredFarZ", "4096", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Clustered forward: distance covered by the depth slices (everything further is in the last slice)" );
idCVar r_clusteredMinLights( "r_clusteredMinLights", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Clustered forward: only use the clustered pass when at least this many lights of the view qualify", 1, 256 );
idCVar r_showClusters( "r_showClusters", "0", CVAR_RENDERER | CVAR_INTEGER, "Clustered forward debug: 1 = color opaque surfaces by the number of lights in their cluster, 2 = print per view statistics", 0, 2 );

/*
=================================================================================

Limits and layout of the GPU data

=================================================================================
*/

// light entries are light stages: a light with two active stages takes two entries
static const int CF_MAX_LIGHTS			= 256;
static const int CF_MAX_CLUSTERS		= 8192;		// cap of gridX * gridY * gridZ

// light table: one row per entry, CF_LIGHT_TEXELS RGBA32F texels per row.
// Texels 0..15 describe the light, the rest the shadow atlas faces (see CF_LT_SHADOW_FACES).
static const int CF_SHADOW_FACE_TEXELS	= 6;	// worldToClip rows 0..3, tileScaleBias, tileClamp
static const int CF_LT_SHADOW_FACES		= 16;	// 6 faces with all casters, then 6 without NOSELFSHADOW casters
static const int CF_LIGHT_TEXELS		= CF_LT_SHADOW_FACES + 2 * 6 * CF_SHADOW_FACE_TEXELS;
enum {
	CF_LT_S = 0,			// base projection planes (light volume test)
	CF_LT_T,
	CF_LT_Q,
	CF_LT_FALLOFF,
	CF_LT_S_TEX,			// projection planes with the light stage texture matrix baked in
	CF_LT_T_TEX,
	CF_LT_ORIGIN,			// xyz = global light origin, w = 1 if the light may add specular
	CF_LT_COLOR,			// light stage color * backEnd.lightScale (alpha unscaled)
	CF_LT_ATLAS,			// xy = atlas offset of the projection image, zw = scale
	CF_LT_MISC,				// x = wrap mode, y = falloff atlas row v, z = 1 if the light lights back faces
	CF_LT_SHADOW			// x = number of shadow atlas faces (0 = unshadowed)
};

// projection image atlas: CF_ATLAS_TILES x CF_ATLAS_TILES tiles of CF_ATLAS_TILE texels
static const int CF_ATLAS_TILE			= 256;
static const int CF_ATLAS_TILES			= 8;
static const int CF_ATLAS_SIZE			= CF_ATLAS_TILE * CF_ATLAS_TILES;
static const int CF_MAX_ATLAS_IMAGES	= CF_ATLAS_TILES * CF_ATLAS_TILES;
// falloff atlas: one row per falloff image (the interaction shader only samples t = 0.5).
// The fragment shader hardcodes this width (255.0 / 256.0).
static const int CF_FALLOFF_WIDTH		= 256;
static const int CF_MAX_FALLOFF_IMAGES	= 64;

// light index list: one float per index
static const int CF_INDEX_WIDTH			= 2048;
// light mask: one row per drawn surface group, one texel per light entry
static const int CF_MASK_WIDTH			= CF_MAX_LIGHTS;

// texture units used by the clustered program
enum {
	CF_UNIT_BUMP = 0,
	CF_UNIT_DIFFUSE,
	CF_UNIT_SPECULAR,
	CF_UNIT_SPECULAR_TABLE,
	CF_UNIT_LIGHT_ATLAS,
	CF_UNIT_FALLOFF_ATLAS,
	CF_UNIT_LIGHT_TABLE,
	CF_UNIT_GRID,
	CF_UNIT_INDEX,
	CF_UNIT_MASK,
	CF_NUM_UNITS,
	// Code Modification - Clustered Forward Shadows: only bound when a clustered light has atlas shadows
	CF_UNIT_SHADOW_ATLAS = CF_NUM_UNITS,
	CF_NUM_UNITS_SHADOWED,
	// End of Code Modification - Clustered Forward Shadows
	// Code Modification - Mesh Decals: the decal buffer targets (tr_meshdecals.cpp), only bound when the
	// view has mesh decals and the GPU has enough texture image units
	CF_UNIT_DECAL_ALBEDO = CF_NUM_UNITS_SHADOWED,
	CF_UNIT_DECAL_NORMAL,
	CF_UNIT_DECAL_SPECULAR,
	CF_NUM_UNITS_DECALS,
	// End of Code Modification - Mesh Decals
	// Code Modification - PBR Direct Lighting: the ORM map of PBR materials (r_pbr 1), only used when the
	// GPU has enough texture image units (otherwise PBR materials keep the original shading in this path)
	CF_UNIT_PBR = CF_NUM_UNITS_DECALS,
	CF_NUM_UNITS_PBR
	// End of Code Modification - PBR Direct Lighting
};

// wrap modes of the light projection images, see CF_LT_MISC
enum {
	CF_WRAP_REPEAT = 0,
	CF_WRAP_CLAMP = 1,		// TR_CLAMP, TR_CLAMP_TO_ZERO(_ALPHA): edge clamp, zero borders are in the image
	CF_WRAP_BORDER = 2		// TR_CLAMP_TO_BORDER: black outside
};

/*
=================================================================================

GLSL sources

=================================================================================
*/

static const char *cfVertexShader =
	"#version 120\n"
	"attribute vec4 a_st;\n"			// bound to attribute 8, like the ARB interaction programs
	"attribute vec3 a_tangent0;\n"		// 9
	"attribute vec3 a_tangent1;\n"		// 10
	"attribute vec3 a_normal;\n"		// 11
	"uniform mat4 u_modelMatrix;\n"		// local -> world
	"uniform vec4 u_bumpMatrix[2];\n"
	"uniform vec4 u_diffuseMatrix[2];\n"
	"uniform vec4 u_specularMatrix[2];\n"
	"uniform vec4 u_colorModulate;\n"
	"uniform vec4 u_colorAdd;\n"
	"varying vec3 v_worldPos;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec4 v_color;\n"
	"varying float v_viewDist;\n"
	"void main() {\n"
	// ftransform() is position invariant with the fixed function depth fill pass, which the
	// GL_EQUAL depth test of the interaction pass relies on
	"	gl_Position = ftransform();\n"
	"	vec4 st = vec4( a_st.xy, 0.0, 1.0 );\n"
	"	v_bumpDiffuseUV = vec4( dot( st, u_bumpMatrix[0] ), dot( st, u_bumpMatrix[1] ),\n"
	"		dot( st, u_diffuseMatrix[0] ), dot( st, u_diffuseMatrix[1] ) );\n"
	"	v_specularUV = vec2( dot( st, u_specularMatrix[0] ), dot( st, u_specularMatrix[1] ) );\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"	v_worldPos = ( u_modelMatrix * gl_Vertex ).xyz;\n"
	"	mat3 m = mat3( u_modelMatrix[0].xyz, u_modelMatrix[1].xyz, u_modelMatrix[2].xyz );\n"
	"	v_tangent0 = m * a_tangent0;\n"
	"	v_tangent1 = m * a_tangent1;\n"
	"	v_normal = m * a_normal;\n"
	"	v_viewDist = -( gl_ModelViewMatrix * gl_Vertex ).z;\n"
	"}\n";

static const char *cfFragmentShader =
	"#version 120\n"
	// Code Modification - PBR Direct Lighting: shared GGX model (PBRShading.h)
	PBR_GLSL_BRDF
	"uniform sampler2D u_pbrMap;\n"		// ORM, diffuse texture space
	"uniform vec4 u_pbrParms;\n"		// x / y = roughness / metalness overrides (< 0 = map), z = specular scale (r_skipSpecular)
	"uniform float u_pbrMode;\n"		// 1 = this surface uses the GGX model
	// End of Code Modification - PBR Direct Lighting
	"uniform sampler2D u_bumpMap;\n"
	"uniform sampler2D u_diffuseMap;\n"
	"uniform sampler2D u_specularMap;\n"
	"uniform sampler2D u_specularTable;\n"
	"uniform sampler2D u_lightAtlas;\n"
	"uniform sampler2D u_falloffAtlas;\n"
	"uniform sampler2D u_lightTable;\n"
	"uniform sampler2D u_clusterGrid;\n"
	"uniform sampler2D u_lightIndex;\n"
	"uniform sampler2D u_lightMask;\n"
	"uniform sampler2DShadow u_shadowAtlas;\n"
	"uniform vec4 u_shadowFilter;\n"	// x = filter radius in atlas uv, y = depth bias, z = PCF taps (1, 4, 8, 16), w = 1 if NOSELFSHADOW receiver
	"uniform vec4 u_viewport;\n"		// window x, y, 1/width, 1/height
	"uniform vec4 u_grid;\n"			// gridX, gridY, gridZ, gridX * gridY
	"uniform vec2 u_slices;\n"			// near distance, gridZ / log( far / near )
	"uniform vec4 u_tableScale;\n"		// 1 / light table width, 1 / light table height, 1 / index width, 1 / index height
	"uniform float u_maskRow;\n"		// v of this surface group's light mask row
	"uniform vec4 u_diffuseColor;\n"	// surface stage colors, clamped like R_SetDrawInteraction()
	"uniform vec4 u_specularColor;\n"
	"uniform vec3 u_viewOrigin;\n"
	"uniform vec4 u_gammaBrightness;\n"	// xyz = brightness, w = 1 / gamma
	"uniform vec4 u_options;\n"			// x = has diffuse image, y = has specular image, z = light filter, w = clamp each light
	"uniform vec4 u_options2;\n"		// x = gamma in shader, y = surface lights back faces, z = debug view, w = mesh decal receiver
	// Code Modification - Mesh Decals: decal buffer of tr_meshdecals.cpp (premultiplied layers)
	"uniform sampler2D u_decalAlbedo;\n"
	"uniform sampler2D u_decalNormal;\n"
	"uniform sampler2D u_decalSpecular;\n"
	"uniform vec2 u_decalScale;\n"		// 1 / decal buffer size
	// End of Code Modification - Mesh Decals
	"varying vec3 v_worldPos;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec4 v_color;\n"
	"varying float v_viewDist;\n"
	"\n"
	"vec4 LightTexel( float light, float texel ) {\n"
	"	return texture2D( u_lightTable, vec2( ( texel + 0.5 ) * u_tableScale.x, ( light + 0.5 ) * u_tableScale.y ) );\n"
	"}\n"
	"bool AnyPositive( vec3 c ) { return c.r > 0.0 || c.g > 0.0 || c.b > 0.0; }\n"
	// Code Modification - Clustered Forward Shadows: the same tap patterns as the shadow mask programs
	// of tr_shadowmap.cpp (rotated grid, two rings of four, Poisson disk)
	"const vec2 kGrid4[4] = vec2[4]( vec2( -0.25, -0.75 ), vec2( 0.75, -0.25 ), vec2( 0.25, 0.75 ), vec2( -0.75, 0.25 ) );\n"
	"const vec2 kRing8[8] = vec2[8]( vec2( 1.0, 0.0 ), vec2( 0.0, 1.0 ), vec2( -1.0, 0.0 ), vec2( 0.0, -1.0 ),\n"
	"	vec2( 0.35355339, 0.35355339 ), vec2( -0.35355339, 0.35355339 ), vec2( -0.35355339, -0.35355339 ), vec2( 0.35355339, -0.35355339 ) );\n"
	"const vec2 kPoisson16[16] = vec2[16]( vec2( -0.94201624, -0.39906216 ), vec2( 0.94558609, -0.76890725 ),\n"
	"	vec2( -0.09418410, -0.92938870 ), vec2( 0.34495938, 0.29387760 ), vec2( -0.91588581, 0.45771432 ), vec2( -0.81544232, -0.87912464 ),\n"
	"	vec2( -0.38277543, 0.27676845 ), vec2( 0.97484398, 0.75648379 ), vec2( 0.44323325, -0.97511554 ), vec2( 0.53742981, -0.47373420 ),\n"
	"	vec2( -0.26496911, -0.41893023 ), vec2( 0.79197514, 0.19090188 ), vec2( -0.24188840, 0.99706507 ), vec2( -0.81409955, 0.91437590 ),\n"
	"	vec2( 0.19984126, 0.78641367 ), vec2( 0.14383161, -0.14100790 ) );\n"
	"float ShadowTap( vec3 coord, vec2 offset, vec4 tileClamp ) {\n"
	"	vec2 tc = clamp( coord.xy + offset * u_shadowFilter.x, tileClamp.xy, tileClamp.zw );\n"
	"	return shadow2D( u_shadowAtlas, vec3( tc, coord.z ) ).r;\n"
	"}\n"
	// shadow term of a light: like the atlas mask pass, the last face whose frustum contains the
	// point decides, points outside every face (or behind the light) are lit
	"float AtlasShadow( float light, float numFaces, vec4 world ) {\n"
	"	float result = 1.0;\n"
	"	float base = 16.0 + u_shadowFilter.w * 36.0;\n"
	"	for ( int f = 0; f < 6; f++ ) {\n"
	"		if ( float( f ) >= numFaces ) {\n"
	"			break;\n"
	"		}\n"
	"		float t = base + float( f ) * 6.0;\n"
	"		vec4 clip = vec4( dot( world, LightTexel( light, t ) ), dot( world, LightTexel( light, t + 1.0 ) ),\n"
	"			dot( world, LightTexel( light, t + 2.0 ) ), dot( world, LightTexel( light, t + 3.0 ) ) );\n"
	"		if ( clip.w < 0.0 ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec3 ndc = clip.xyz / clip.w;\n"
	"		if ( abs( ndc.x ) > 1.0 || abs( ndc.y ) > 1.0 ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec4 tile = LightTexel( light, t + 4.0 );\n"
	"		vec4 tileClamp = LightTexel( light, t + 5.0 );\n"
	"		vec3 coord = ndc * 0.5 + 0.5;\n"
	"		coord.xy = coord.xy * tile.xy + tile.zw;\n"
	"		coord.z -= u_shadowFilter.y;\n"
	"		float sum = 0.0;\n"
	"		if ( u_shadowFilter.z >= 16.0 ) {\n"
	"			for ( int k = 0; k < 16; k++ ) { sum += ShadowTap( coord, kPoisson16[k], tileClamp ); }\n"
	"			sum *= 0.0625;\n"
	"		} else if ( u_shadowFilter.z >= 8.0 ) {\n"
	"			for ( int k = 0; k < 8; k++ ) { sum += ShadowTap( coord, kRing8[k], tileClamp ); }\n"
	"			sum *= 0.125;\n"
	"		} else if ( u_shadowFilter.z >= 4.0 ) {\n"
	"			for ( int k = 0; k < 4; k++ ) { sum += ShadowTap( coord, kGrid4[k], tileClamp ); }\n"
	"			sum *= 0.25;\n"
	"		} else {\n"
	"			sum = ShadowTap( coord, vec2( 0.0 ), tileClamp );\n"
	"		}\n"
	"		result = sum;\n"
	"	}\n"
	"	return result;\n"
	"}\n"
	// End of Code Modification - Clustered Forward Shadows
	"\n"
	"void main() {\n"
	// find the cluster of this pixel
	"	vec2 tile = floor( ( gl_FragCoord.xy - u_viewport.xy ) * u_viewport.zw * u_grid.xy );\n"
	"	tile = clamp( tile, vec2( 0.0 ), u_grid.xy - 1.0 );\n"
	"	float slice = floor( log( max( v_viewDist, u_slices.x ) / u_slices.x ) * u_slices.y );\n"
	"	slice = clamp( slice, 0.0, u_grid.z - 1.0 );\n"
	"	vec4 cell = texture2D( u_clusterGrid, vec2( ( tile.x + tile.y * u_grid.x + 0.5 ) / u_grid.w, ( slice + 0.5 ) / u_grid.z ) );\n"
	"	float first = cell.r;\n"
	"	float count = cell.a;\n"
	"	if ( u_options2.z > 0.5 ) {\n"
	"		float h = count / 8.0;\n"
	"		gl_FragColor = vec4( clamp( h - 1.0, 0.0, 1.0 ), clamp( h, 0.0, 1.0 ) * ( 1.0 - clamp( h - 1.0, 0.0, 1.0 ) ), clamp( 1.0 - h, 0.0, 1.0 ) * step( 0.5, count ), 0.0 ) * 0.25;\n"
	"		return;\n"
	"	}\n"
	"	if ( count < 0.5 ) {\n"
	"		discard;\n"
	"	}\n"
	"\n"
	// surface attributes shared by all lights
	"	vec4 bump = texture2D( u_bumpMap, v_bumpDiffuseUV.xy );\n"
	"	vec3 localNormal = vec3( bump.a, bump.g, bump.b ) * 2.0 - 1.0;\n"	// x is stored in alpha
	"	vec4 diffuse = texture2D( u_diffuseMap, v_bumpDiffuseUV.zw );\n"
	"	vec4 specularMap = texture2D( u_specularMap, v_specularUV ) * 2.0;\n"
	// Code Modification - Mesh Decals: blend the decal layers over the material inputs before lighting.
	// The decal colors already include their stage colors, so the surface stage colors move from the
	// light loop into the surface values here.
	"	vec4 surfDiffuseColor = u_diffuseColor;\n"
	"	vec4 surfSpecularColor = u_specularColor;\n"
	"	if ( u_options2.w > 0.5 ) {\n"
	"		vec2 duv = ( gl_FragCoord.xy - u_viewport.xy ) * u_decalScale;\n"
	"		vec4 decalAlbedo = texture2D( u_decalAlbedo, duv );\n"
	"		vec4 decalNormal = texture2D( u_decalNormal, duv );\n"
	"		vec4 decalSpecular = texture2D( u_decalSpecular, duv );\n"
	"		diffuse *= u_diffuseColor;\n"
	"		diffuse.rgb = diffuse.rgb * ( 1.0 - decalAlbedo.a ) + decalAlbedo.rgb;\n"
	"		specularMap *= u_specularColor;\n"
	"		specularMap.rgb = specularMap.rgb * ( 1.0 - decalSpecular.a ) + decalSpecular.rgb * 2.0;\n"
	"		surfDiffuseColor = vec4( 1.0 );\n"
	"		surfSpecularColor = vec4( 1.0 );\n"
	"		if ( decalNormal.a > 0.002 ) {\n"
	"			vec3 n = decalNormal.rgb / decalNormal.a * 2.0 - 1.0;\n"
	"			vec3 decalTS = normalize( vec3( dot( n, normalize( v_tangent0 ) ), dot( n, normalize( v_tangent1 ) ), dot( n, normalize( v_normal ) ) ) );\n"
	"			localNormal = mix( localNormal, decalTS, decalNormal.a );\n"
	"		}\n"
	"	}\n"
	// End of Code Modification - Mesh Decals
	"	vec3 toView = normalize( u_viewOrigin - v_worldPos );\n"
	// Code Modification - PBR Direct Lighting: surface parameters and the tangent space view vector, shared by
	// all lights; the branch is uniform, so non PBR surfaces skip the ORM fetch
	"	vec3 pbrSurf = vec3( 1.0, 1.0, 0.0 );\n"
	"	vec3 viewTS = vec3( 0.0, 0.0, 1.0 );\n"
	"	if ( u_pbrMode > 0.5 ) {\n"
	"		pbrSurf = PBR_SurfaceParms( texture2D( u_pbrMap, v_bumpDiffuseUV.zw ).rgb, u_pbrParms.xy );\n"
	"		viewTS = vec3( dot( toView, v_tangent0 ), dot( toView, v_tangent1 ), dot( toView, v_normal ) );\n"
	"	}\n"
	// End of Code Modification - PBR Direct Lighting
	"	vec3 faceNormal = cross( dFdx( v_worldPos ), dFdy( v_worldPos ) );\n"
	"	faceNormal *= sign( dot( faceNormal, v_normal ) + 1e-20 );\n"	// orient like the vertex normal
	"	vec4 world = vec4( v_worldPos, 1.0 );\n"
	"	vec4 total = vec4( 0.0 );\n"
	"\n"
	"	for ( int i = 0; i < 256; i++ ) {\n"
	"		if ( float( i ) >= count ) {\n"
	"			break;\n"
	"		}\n"
	"		float index = first + float( i );\n"
	"		float row = floor( index * u_tableScale.z );\n"
	"		float light = texture2D( u_lightIndex, vec2( ( index - row * ( 1.0 / u_tableScale.z ) + 0.5 ) * u_tableScale.z, ( row + 0.5 ) * u_tableScale.w ) ).r;\n"
	// only the lights that have an interaction with this surface in the original renderer
	"		if ( texture2D( u_lightMask, vec2( ( light + 0.5 ) / 256.0, u_maskRow ) ).r < 0.5 ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec4 origin = LightTexel( light, 6.0 );\n"
	"		if ( u_options.z > -0.5 && abs( origin.w - u_options.z ) > 0.5 ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec4 lightColor = LightTexel( light, 7.0 );\n"
	"		vec4 diffuseColor = u_diffuseColor * lightColor;\n"
	"		vec4 specularColor = u_specularColor * lightColor * origin.w;\n"
	// RB_SubmittInteraction() skips interactions that can't add anything (this also keeps their alpha out)
	"		if ( !( ( u_options.x > 0.5 && AnyPositive( diffuseColor.rgb ) ) || ( u_options.y > 0.5 && AnyPositive( specularColor.rgb ) ) ) ) {\n"
	"			continue;\n"
	"		}\n"
	// light volume: the unit cube of the light projection
	"		float q = dot( world, LightTexel( light, 2.0 ) );\n"
	"		if ( q <= 0.0 ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec3 lv = vec3( dot( world, LightTexel( light, 0.0 ) ) / q, dot( world, LightTexel( light, 1.0 ) ) / q, dot( world, LightTexel( light, 3.0 ) ) );\n"
	"		if ( any( lessThan( lv, vec3( -0.001 ) ) ) || any( greaterThan( lv, vec3( 1.001 ) ) ) ) {\n"
	"			continue;\n"
	"		}\n"
	"		vec3 toLight = origin.xyz - v_worldPos;\n"
	"		vec4 misc = LightTexel( light, 9.0 );\n"
	// R_CreateLightTris() drops triangles that face away from the light
	"		if ( u_options2.y < 0.5 && misc.z < 0.5 && dot( faceNormal, toLight ) < 0.0 ) {\n"
	"			continue;\n"
	"		}\n"
	// light projection image (texture matrix baked into the planes) and falloff
	"		vec2 uv = vec2( dot( world, LightTexel( light, 4.0 ) ), dot( world, LightTexel( light, 5.0 ) ) ) / q;\n"
	"		float inside = 1.0;\n"
	"		if ( misc.x < 0.5 ) {\n"
	"			uv = fract( uv );\n"
	"		} else {\n"
	"			if ( misc.x > 1.5 && ( any( lessThan( uv, vec2( 0.0 ) ) ) || any( greaterThan( uv, vec2( 1.0 ) ) ) ) ) {\n"
	"				inside = 0.0;\n"
	"			}\n"
	"			uv = clamp( uv, 0.0, 1.0 );\n"
	"		}\n"
	"		vec4 atlas = LightTexel( light, 8.0 );\n"
	"		vec4 projection = texture2D( u_lightAtlas, atlas.xy + uv * atlas.zw ) * inside;\n"
	"		vec4 falloff = texture2D( u_falloffAtlas, vec2( ( clamp( lv.z, 0.0, 1.0 ) * 255.0 + 0.5 ) / 256.0, misc.y ) );\n"
	// tangent space light vector and half angle, like the interaction vertex program sets them up
	"		vec3 lightTS = vec3( dot( toLight, v_tangent0 ), dot( toLight, v_tangent1 ), dot( toLight, v_normal ) );\n"
	"		vec3 halfWS = normalize( toLight ) + toView;\n"
	"		vec3 halfTS = vec3( dot( halfWS, v_tangent0 ), dot( halfWS, v_tangent1 ), dot( halfWS, v_normal ) );\n"
	"		float NdotL = dot( normalize( lightTS ), localNormal );\n"
	"		float NdotH = dot( normalize( halfTS ), localNormal );\n"
	"		vec4 attenuation = NdotL * projection * falloff;\n"
	// Code Modification - PBR Direct Lighting: GGX model for PBR materials; the diffuse stage color times the
	// light color is the radiance (as in the stock path, where Doom 3 bakes both into one color), the
	// specular stage is replaced by the microfacet lobe, origin.w drops it for nospecular lights
	"		vec4 c;\n"
	"		if ( u_pbrMode > 0.5 ) {\n"
	"			vec4 radiance = surfDiffuseColor * lightColor * projection * falloff;\n"
	"			c.rgb = PBR_DirectLight( localNormal, lightTS, viewTS, diffuse.rgb, pbrSurf.y, pbrSurf.z, origin.w * u_pbrParms.z ) * radiance.rgb;\n"
	"			c.a = NdotL * diffuse.a * radiance.a;\n"
	"			c *= v_color;\n"
	"		} else {\n"
	// Code Modification - Mesh Decals: same terms with the surface stage colors taken from above
	"		vec4 specular = texture2D( u_specularTable, vec2( NdotH, 0.5 ) ) * ( surfSpecularColor * lightColor * origin.w ) * specularMap;\n"
	"		c = ( diffuse * ( surfDiffuseColor * lightColor ) + specular ) * attenuation * v_color;\n"
	// End of Code Modification - Mesh Decals
	"		}\n"
	// End of Code Modification - PBR Direct Lighting
	// the original writes each light with its own pass: clamp (8 bit / MUL_SAT) and gamma per light
	"		c = max( c, 0.0 );\n"
	"		if ( u_options.w > 0.5 ) {\n"
	"			c = min( c, 1.0 );\n"
	"		}\n"
	"		if ( u_options2.x > 0.5 ) {\n"
	"			vec3 g = c.rgb * u_gammaBrightness.xyz;\n"
	"			if ( u_options.w > 0.5 ) {\n"
	"				g = min( g, 1.0 );\n"
	"			}\n"
	"			c.rgb = pow( g, vec3( u_gammaBrightness.w ) );\n"
	"		}\n"
	// Code Modification - Clustered Forward Shadows: the original blends each shadowed light pass with
	// the shadow term in destination alpha (GL_DST_ALPHA, GL_ONE), i.e. after the clamp and gamma
	"		float numFaces = LightTexel( light, 10.0 ).x;\n"
	"		if ( numFaces > 0.5 ) {\n"
	"			c *= AtlasShadow( light, numFaces, world );\n"
	"		}\n"
	// End of Code Modification - Clustered Forward Shadows
	"		total += c;\n"
	"	}\n"
	"	gl_FragColor = total;\n"
	"}\n";

// copies a light image into an atlas tile / falloff row
static const char *cfBlitVertexShader =
	"#version 110\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	v_uv = gl_MultiTexCoord0.xy;\n"
	"	gl_Position = gl_Vertex;\n"
	"}\n";

static const char *cfBlitFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_src;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	gl_FragColor = texture2D( u_src, v_uv );\n"
	"}\n";

/*
=================================================================================

State

=================================================================================
*/

typedef struct {
	const viewLight_t *	vLight;
	idImage *			image;
	int					atlasSlot;
	int					falloffSlot;
	idPlane				planes[6];		// S, T, Q, falloff, S and T with the texture matrix
	idVec4				color;
	bool				specular;
	bool				backFaces;
	const shadowAtlasLight_t *shadow;	// Code Modification - Clustered Forward Shadows: NULL = unshadowed
	// cluster assignment
	idPlane				volume[6];		// world planes of the light volume, positive inside
	float				minDist, maxDist;	// view distance range
	int					tile[4];		// x0, y0, x1, y1 tile range (inclusive)
} cfLight_t;

typedef struct {
	const drawSurf_t *	surf;			// first interaction: material, registers, space
	const srfTriangles_t *tri;			// the full (ambient) surface that is drawn
	idScreenRect		scissor;		// union of the interaction scissors
	bool				noSelfShadow;	// Code Modification - Clustered Forward Shadows: from a localInteractions list (NOSELFSHADOW receiver)
} cfGroup_t;

typedef struct {
	idImage *			bump;
	idImage *			diffuse;
	idImage *			specular;
	idVec4				bumpMatrix[2];
	idVec4				diffuseMatrix[2];
	idVec4				specularMatrix[2];
	idVec4				diffuseColor;
	idVec4				specularColor;
	stageVertexColor_t	vertexColor;
} cfCombo_t;

typedef struct {
	bool		loaded;
	bool		supported;
	bool		programsTried;
	bool		programsOk;
	bool		resourcesOk;
	bool		resourcesTried;

	GLuint		program;
	GLuint		blitProgram;

	// uniform locations of the main program
	GLint		uModelMatrix, uBumpMatrix, uDiffuseMatrix, uSpecularMatrix, uColorModulate, uColorAdd;
	GLint		uViewport, uGrid, uSlices, uTableScale, uMaskRow, uDiffuseColor, uSpecularColor;
	GLint		uViewOrigin, uGammaBrightness, uOptions, uOptions2;
	GLint		uShadowFilter;		// Code Modification - Clustered Forward Shadows
	GLint		uDecalScale;		// Code Modification - Mesh Decals
	bool		decalUnits;			// Code Modification - Mesh Decals: enough texture image units for the decal buffer
	bool		decalsBound;		// Code Modification - Mesh Decals: the decal buffer is bound for the current view
	// Code Modification - PBR Direct Lighting
	GLint		uPbrParms, uPbrMode;
	bool		pbrUnits;			// enough texture image units for the ORM map
	bool		pbrUsed;			// an ORM map was bound during the current view
	bool		groupIsPBR;			// the group being drawn is shaded with the GGX model
	// End of Code Modification - PBR Direct Lighting
	float		shadowFilter[3];	// Code Modification - Clustered Forward Shadows: radius, bias, taps of the current view
	GLint		uBlitSrc;

	GLuint		atlasTex, falloffTex, atlasFBO, falloffFBO;
	GLuint		lightTableTex, gridTex, indexTex, maskTex;
	int			gridTexW, gridTexH;
	int			indexRows;
	int			maskRows;

	// atlas contents of the current frame
	int			atlasFrame;
	idImage *	atlasImages[CF_MAX_ATLAS_IMAGES];
	int			numAtlasImages;
	idImage *	falloffImages[CF_MAX_FALLOFF_IMAGES];
	int			numFalloffImages;
	bool		atlasDirty[CF_MAX_ATLAS_IMAGES];
	bool		falloffDirty[CF_MAX_FALLOFF_IMAGES];
} cfState_t;

static cfState_t cf;

// per view working memory, reused between views
static idList<cfLight_t>			cfLights;
static idList<cfGroup_t>			cfGroups;
static idList<byte>					cfMask;
static idHashIndex					cfGroupHash;
static idList<unsigned short>		cfClusterLights;	// numClusters * numLights
static idList<int>					cfClusterCounts;
static idList<float>				cfGridData;			// luminance alpha: first, count
static idList<float>				cfIndexData;
static idList<float>				cfLightTable;

// the cluster job input, filled before the job list is submitted and only read by the jobs
typedef struct {
	int				gridX, gridY, gridZ;
	float			nearDist, farDist;
	float			proj[4];			// projectionMatrix[0], [5], [8], [9]
	float			viewToWorld[16];	// column major rigid transform
	const cfLight_t	*lights;
	int				numLights;
	unsigned short	*clusterLights;
	int				*clusterCounts;
} cfClusterJob_t;

/*
=================================================================================

Helpers

=================================================================================
*/

static void *CF_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define CF_LOAD( member, name, alt ) \
	cfgl.member = ( cf##member##_t )CF_GetProc( name, alt ); \
	if ( !cfgl.member ) { missing = name; }

static void CF_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &cfgl, 0, sizeof( cfgl ) );

	CF_LOAD( GenFramebuffers, "glGenFramebuffers", "glGenFramebuffersEXT" );
	CF_LOAD( DeleteFramebuffers, "glDeleteFramebuffers", "glDeleteFramebuffersEXT" );
	CF_LOAD( BindFramebuffer, "glBindFramebuffer", "glBindFramebufferEXT" );
	CF_LOAD( FramebufferTexture2D, "glFramebufferTexture2D", "glFramebufferTexture2DEXT" );
	CF_LOAD( CheckFramebufferStatus, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT" );

	CF_LOAD( CreateShader, "glCreateShader", NULL );
	CF_LOAD( DeleteShader, "glDeleteShader", NULL );
	CF_LOAD( ShaderSource, "glShaderSource", NULL );
	CF_LOAD( CompileShader, "glCompileShader", NULL );
	CF_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	CF_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	CF_LOAD( CreateProgram, "glCreateProgram", NULL );
	CF_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	CF_LOAD( AttachShader, "glAttachShader", NULL );
	CF_LOAD( BindAttribLocation, "glBindAttribLocation", NULL );
	CF_LOAD( LinkProgram, "glLinkProgram", NULL );
	CF_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	CF_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	CF_LOAD( UseProgram, "glUseProgram", NULL );
	CF_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	CF_LOAD( Uniform1i, "glUniform1i", NULL );
	CF_LOAD( Uniform1f, "glUniform1f", NULL );
	CF_LOAD( Uniform2f, "glUniform2f", NULL );
	CF_LOAD( Uniform3f, "glUniform3f", NULL );
	CF_LOAD( Uniform4f, "glUniform4f", NULL );
	CF_LOAD( Uniform4fv, "glUniform4fv", NULL );
	CF_LOAD( UniformMatrix4fv, "glUniformMatrix4fv", NULL );

	cf.loaded = true;
	cf.supported = ( missing == NULL ) && glConfig.glVersion >= 2.0f
		&& glConfig.ARBVertexProgramAvailable && glConfig.ARBFragmentProgramAvailable
		&& ( glConfig.glVersion >= 3.0f || R_CheckExtension( "GL_ARB_texture_float" ) )
		&& glConfig.maxTextureImageUnits >= CF_NUM_UNITS_SHADOWED	// the shadow sampler always needs a unit of its own
		&& glConfig.maxTextureSize >= CF_ATLAS_SIZE;

	if ( missing ) {
		common->Printf( "Clustered forward rendering unavailable: missing %s\n", missing );
	} else if ( !cf.supported ) {
		common->Printf( "Clustered forward rendering unavailable: needs OpenGL 2.0, float textures, %d texture image units and %d texture size\n",
			CF_NUM_UNITS_SHADOWED, CF_ATLAS_SIZE );
	} else {
		common->Printf( "Clustered forward rendering available (r_clusteredForward)\n" );
	}
}

// binds a raw GL texture and invalidates the engine's texture cache for that unit,
// so the next idImage::Bind() on it really rebinds
static void CF_BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
	backEnd.glState.currenttmu = unit;
}

static void CF_SelectUnit( int unit ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	backEnd.glState.currenttmu = unit;
}

static GLuint CF_CompileShader( GLenum type, const char *source, const char *name ) {
	GLuint shader = cfgl.CreateShader( type );
	cfgl.ShaderSource( shader, 1, &source, NULL );
	cfgl.CompileShader( shader );
	GLint ok = 0;
	cfgl.GetShaderiv( shader, CF_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		cfgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_clusteredForward: %s failed to compile:\n%s", name, log );
		cfgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static GLuint CF_LinkProgram( const char *vsSource, const char *fsSource, const char *name, bool interactionAttribs ) {
	GLuint vs = CF_CompileShader( CF_GL_VERTEX_SHADER, vsSource, name );
	GLuint fs = CF_CompileShader( CF_GL_FRAGMENT_SHADER, fsSource, name );
	if ( !vs || !fs ) {
		if ( vs ) {
			cfgl.DeleteShader( vs );
		}
		if ( fs ) {
			cfgl.DeleteShader( fs );
		}
		return 0;
	}
	GLuint prog = cfgl.CreateProgram();
	cfgl.AttachShader( prog, vs );
	cfgl.AttachShader( prog, fs );
	if ( interactionAttribs ) {
		// same generic attribute slots as the ARB interaction path, so the vertex setup is shared
		cfgl.BindAttribLocation( prog, 8, "a_st" );
		cfgl.BindAttribLocation( prog, 9, "a_tangent0" );
		cfgl.BindAttribLocation( prog, 10, "a_tangent1" );
		cfgl.BindAttribLocation( prog, 11, "a_normal" );
	}
	cfgl.LinkProgram( prog );
	// the program keeps the shaders alive
	cfgl.DeleteShader( vs );
	cfgl.DeleteShader( fs );
	GLint ok = 0;
	cfgl.GetProgramiv( prog, CF_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		cfgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_clusteredForward: %s failed to link:\n%s", name, log );
		cfgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}

static bool CF_CreatePrograms( void ) {
	if ( cf.programsTried ) {
		return cf.programsOk;
	}
	cf.programsTried = true;

	cf.program = CF_LinkProgram( cfVertexShader, cfFragmentShader, "clustered interaction shader", true );
	cf.blitProgram = CF_LinkProgram( cfBlitVertexShader, cfBlitFragmentShader, "clustered atlas copy shader", false );
	if ( !cf.program || !cf.blitProgram ) {
		common->Warning( "r_clusteredForward: using the original multipass renderer" );
		return false;
	}

	GLuint p = cf.program;
	cfgl.UseProgram( p );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_bumpMap" ), CF_UNIT_BUMP );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_diffuseMap" ), CF_UNIT_DIFFUSE );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_specularMap" ), CF_UNIT_SPECULAR );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_specularTable" ), CF_UNIT_SPECULAR_TABLE );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_lightAtlas" ), CF_UNIT_LIGHT_ATLAS );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_falloffAtlas" ), CF_UNIT_FALLOFF_ATLAS );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_lightTable" ), CF_UNIT_LIGHT_TABLE );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_clusterGrid" ), CF_UNIT_GRID );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_lightIndex" ), CF_UNIT_INDEX );
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_lightMask" ), CF_UNIT_MASK );
	cf.uModelMatrix = cfgl.GetUniformLocation( p, "u_modelMatrix" );
	cf.uBumpMatrix = cfgl.GetUniformLocation( p, "u_bumpMatrix" );
	cf.uDiffuseMatrix = cfgl.GetUniformLocation( p, "u_diffuseMatrix" );
	cf.uSpecularMatrix = cfgl.GetUniformLocation( p, "u_specularMatrix" );
	cf.uColorModulate = cfgl.GetUniformLocation( p, "u_colorModulate" );
	cf.uColorAdd = cfgl.GetUniformLocation( p, "u_colorAdd" );
	cf.uViewport = cfgl.GetUniformLocation( p, "u_viewport" );
	cf.uGrid = cfgl.GetUniformLocation( p, "u_grid" );
	cf.uSlices = cfgl.GetUniformLocation( p, "u_slices" );
	cf.uTableScale = cfgl.GetUniformLocation( p, "u_tableScale" );
	cf.uMaskRow = cfgl.GetUniformLocation( p, "u_maskRow" );
	cf.uDiffuseColor = cfgl.GetUniformLocation( p, "u_diffuseColor" );
	cf.uSpecularColor = cfgl.GetUniformLocation( p, "u_specularColor" );
	cf.uViewOrigin = cfgl.GetUniformLocation( p, "u_viewOrigin" );
	cf.uGammaBrightness = cfgl.GetUniformLocation( p, "u_gammaBrightness" );
	cf.uOptions = cfgl.GetUniformLocation( p, "u_options" );
	cf.uOptions2 = cfgl.GetUniformLocation( p, "u_options2" );
	// Code Modification - Clustered Forward Shadows
	cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_shadowAtlas" ), CF_UNIT_SHADOW_ATLAS );
	cf.uShadowFilter = cfgl.GetUniformLocation( p, "u_shadowFilter" );
	// End of Code Modification - Clustered Forward Shadows
	// Code Modification - Mesh Decals: without enough units the samplers stay on unit 0 and are never read
	cf.uDecalScale = cfgl.GetUniformLocation( p, "u_decalScale" );
	cf.decalUnits = glConfig.maxTextureImageUnits >= CF_NUM_UNITS_DECALS;
	if ( cf.decalUnits ) {
		cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_decalAlbedo" ), CF_UNIT_DECAL_ALBEDO );
		cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_decalNormal" ), CF_UNIT_DECAL_NORMAL );
		cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_decalSpecular" ), CF_UNIT_DECAL_SPECULAR );
	}
	// End of Code Modification - Mesh Decals
	// Code Modification - PBR Direct Lighting: without enough units the sampler stays on unit 0 and u_pbrMode stays 0
	cf.uPbrParms = cfgl.GetUniformLocation( p, "u_pbrParms" );
	cf.uPbrMode = cfgl.GetUniformLocation( p, "u_pbrMode" );
	cf.pbrUnits = glConfig.maxTextureImageUnits >= CF_NUM_UNITS_PBR;
	if ( cf.pbrUnits ) {
		cfgl.Uniform1i( cfgl.GetUniformLocation( p, "u_pbrMap" ), CF_UNIT_PBR );
	}
	cfgl.Uniform1f( cf.uPbrMode, 0.0f );
	// End of Code Modification - PBR Direct Lighting

	cfgl.UseProgram( cf.blitProgram );
	cf.uBlitSrc = cfgl.GetUniformLocation( cf.blitProgram, "u_src" );
	cfgl.Uniform1i( cf.uBlitSrc, 0 );
	cfgl.UseProgram( 0 );

	cf.programsOk = true;
	return true;
}

static GLuint CF_CreateTexture( GLint internalFormat, int width, int height, GLenum format, GLenum type, bool linear ) {
	GLuint tex = 0;
	qglGenTextures( 1, &tex );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, CF_GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, CF_GL_CLAMP_TO_EDGE );
	qglTexImage2D( GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, type, NULL );
	return tex;
}

static GLuint CF_CreateColorFBO( GLuint tex ) {
	GLuint fbo = 0;
	cfgl.GenFramebuffers( 1, &fbo );
	cfgl.BindFramebuffer( CF_GL_FRAMEBUFFER, fbo );
	cfgl.FramebufferTexture2D( CF_GL_FRAMEBUFFER, CF_GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0 );
	if ( cfgl.CheckFramebufferStatus( CF_GL_FRAMEBUFFER ) != CF_GL_FRAMEBUFFER_COMPLETE ) {
		cfgl.DeleteFramebuffers( 1, &fbo );
		return 0;
	}
	return fbo;
}

static void CF_FreeResources( void ) {
	GLuint texs[6] = { cf.atlasTex, cf.falloffTex, cf.lightTableTex, cf.gridTex, cf.indexTex, cf.maskTex };
	for ( int i = 0; i < 6; i++ ) {
		if ( texs[i] ) {
			qglDeleteTextures( 1, &texs[i] );
		}
	}
	if ( cf.atlasFBO ) {
		cfgl.DeleteFramebuffers( 1, &cf.atlasFBO );
	}
	if ( cf.falloffFBO ) {
		cfgl.DeleteFramebuffers( 1, &cf.falloffFBO );
	}
	cf.atlasTex = cf.falloffTex = cf.lightTableTex = cf.gridTex = cf.indexTex = cf.maskTex = 0;
	cf.atlasFBO = cf.falloffFBO = 0;
	cf.gridTexW = cf.gridTexH = cf.indexRows = cf.maskRows = 0;
	cf.resourcesTried = cf.resourcesOk = false;
	cf.atlasFrame = -1;
	cf.numAtlasImages = cf.numFalloffImages = 0;
}

// creates the fixed size textures, the grid / index / mask textures are sized per view
static bool CF_CreateResources( void ) {
	if ( cf.resourcesTried ) {
		return cf.resourcesOk;
	}
	cf.resourcesTried = true;

	GLint prevFbo = 0;
	qglGetIntegerv( CF_GL_FRAMEBUFFER_BINDING, &prevFbo );

	qglActiveTextureARB( GL_TEXTURE0_ARB );
	cf.atlasTex = CF_CreateTexture( GL_RGBA8, CF_ATLAS_SIZE, CF_ATLAS_SIZE, GL_RGBA, GL_UNSIGNED_BYTE, true );
	cf.falloffTex = CF_CreateTexture( GL_RGBA8, CF_FALLOFF_WIDTH, CF_MAX_FALLOFF_IMAGES, GL_RGBA, GL_UNSIGNED_BYTE, true );
	cf.lightTableTex = CF_CreateTexture( CF_GL_RGBA32F, CF_LIGHT_TEXELS, CF_MAX_LIGHTS, GL_RGBA, GL_FLOAT, false );
	backEnd.glState.tmu[0].current2DMap = -1;

	cf.atlasFBO = CF_CreateColorFBO( cf.atlasTex );
	cf.falloffFBO = cf.atlasFBO ? CF_CreateColorFBO( cf.falloffTex ) : 0;
	cfgl.BindFramebuffer( CF_GL_FRAMEBUFFER, prevFbo );

	if ( !cf.atlasFBO || !cf.falloffFBO ) {
		common->Warning( "r_clusteredForward: could not create the light image atlas, using the original multipass renderer" );
		CF_FreeResources();
		cf.resourcesTried = true;
		return false;
	}
	cf.resourcesOk = true;
	return true;
}

// (re)creates a per view texture when it is too small
static void CF_EnsureTexture( GLuint &tex, int &curW, int &curH, int w, int h, GLint internalFormat, GLenum format, GLenum type ) {
	if ( tex && curW == w && curH >= h ) {
		return;
	}
	if ( tex ) {
		qglDeleteTextures( 1, &tex );
	}
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	backEnd.glState.currenttmu = 0;
	tex = CF_CreateTexture( internalFormat, w, h, format, type, false );
	backEnd.glState.tmu[0].current2DMap = -1;
	curW = w;
	curH = h;
}

/*
=================================================================================

Image atlases

=================================================================================
*/

static int CF_FindOrAddImage( idImage **images, bool *dirty, int &count, int max, idImage *image ) {
	for ( int i = 0; i < count; i++ ) {
		if ( images[i] == image ) {
			return i;
		}
	}
	if ( count >= max ) {
		return -1;
	}
	images[count] = image;
	dirty[count] = true;
	return count++;
}

// draws a textured quad covering the given window rectangle of the bound framebuffer
static void CF_BlitImage( idImage *image, int x, int y, int w, int h, float t0, float t1 ) {
	qglViewport( x, y, w, h );
	qglScissor( x, y, w, h );
	CF_SelectUnit( 0 );
	image->Bind();
	qglBegin( GL_QUADS );
	qglTexCoord2f( 0.0f, t0 ); qglVertex2f( -1.0f, -1.0f );
	qglTexCoord2f( 1.0f, t0 ); qglVertex2f(  1.0f, -1.0f );
	qglTexCoord2f( 1.0f, t1 ); qglVertex2f(  1.0f,  1.0f );
	qglTexCoord2f( 0.0f, t1 ); qglVertex2f( -1.0f,  1.0f );
	qglEnd();
}

// copies the images that were added since the last update into their atlas slots.
// Copied once per frame, so animated (cinematic) light images stay current.
static void CF_UpdateAtlases( void ) {
	bool anyDirty = false;
	for ( int i = 0; i < cf.numAtlasImages && !anyDirty; i++ ) {
		anyDirty = cf.atlasDirty[i];
	}
	for ( int i = 0; i < cf.numFalloffImages && !anyDirty; i++ ) {
		anyDirty = cf.falloffDirty[i];
	}
	if ( !anyDirty ) {
		return;
	}

	GLint prevFbo = 0, prevViewport[4], prevScissor[4];
	qglGetIntegerv( CF_GL_FRAMEBUFFER_BINDING, &prevFbo );
	qglGetIntegerv( GL_VIEWPORT, prevViewport );
	qglGetIntegerv( GL_SCISSOR_BOX, prevScissor );

	// the atlas FBOs have no depth / stencil attachment, so those tests always pass
	const int prevCull = backEnd.glState.faceCulling;
	GL_State( GLS_DEPTHFUNC_ALWAYS | GLS_DEPTHMASK );
	GL_Cull( CT_TWO_SIDED );
	cfgl.UseProgram( cf.blitProgram );

	cfgl.BindFramebuffer( CF_GL_FRAMEBUFFER, cf.atlasFBO );
	for ( int i = 0; i < cf.numAtlasImages; i++ ) {
		if ( !cf.atlasDirty[i] ) {
			continue;
		}
		cf.atlasDirty[i] = false;
		int tx = i % CF_ATLAS_TILES;
		int ty = i / CF_ATLAS_TILES;
		CF_BlitImage( cf.atlasImages[i], tx * CF_ATLAS_TILE, ty * CF_ATLAS_TILE, CF_ATLAS_TILE, CF_ATLAS_TILE, 0.0f, 1.0f );
	}

	cfgl.BindFramebuffer( CF_GL_FRAMEBUFFER, cf.falloffFBO );
	for ( int i = 0; i < cf.numFalloffImages; i++ ) {
		if ( !cf.falloffDirty[i] ) {
			continue;
		}
		cf.falloffDirty[i] = false;
		// the interaction programs sample the falloff image at t = 0.5 only
		CF_BlitImage( cf.falloffImages[i], 0, i, CF_FALLOFF_WIDTH, 1, 0.5f, 0.5f );
	}

	cfgl.UseProgram( 0 );
	cfgl.BindFramebuffer( CF_GL_FRAMEBUFFER, prevFbo );
	qglViewport( prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3] );
	qglScissor( prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3] );
	// the interactions are drawn with whatever culling the depth fill left, keep it that way
	if ( prevCull >= 0 ) {
		GL_Cull( prevCull );
	}
}

/*
=================================================================================

Light selection

=================================================================================
*/

extern idCVar r_normalMapShadows;
extern idCVar r_normalMapShadowStrength;
// Code Modification - Clustered Forward Shadows: the atlas mask pass settings, so both paths filter alike
extern idCVar r_shadowMapSamples;
extern idCVar r_shadowMapSoftness;
extern idCVar r_shadowMapBias;
// End of Code Modification - Clustered Forward Shadows

// true if the opaque interactions of this light need per light screen state (stencil shadows,
// a per light shadow map or normal map self shadows in destination alpha), see the comment at the top.
// *shadow is set to the light's atlas shadows when the clustered shader can sample them instead.
static bool CF_LightNeedsOwnPass( const viewLight_t *vLight, const shadowAtlasLight_t **shadow ) {
	*shadow = NULL;
	// Code Modification - Ray Tracing: ray traced shadows live in destination alpha, so the light keeps its own pass.
	if ( R_RayTrace_ShadowsLight( vLight ) ) {
		return true;
	}
	// End of Code Modification - Ray Tracing
	if ( R_ShadowMap_ReplacesStencilShadows() ) {
		if ( vLight->shadowMapCasters || vLight->shadowMapLocalCasters ) {
			// Code Modification - Clustered Forward Shadows: lights in the shadow map atlas are sampled by
			// the clustered shader, the others keep their per light shadow map pass
			int atlasSize = 0;
			if ( !RB_ShadowAtlas_Texture( &atlasSize ) || atlasSize <= 0 ) {
				return true;
			}
			*shadow = RB_ShadowAtlas_FindLight( vLight );
			if ( !*shadow || ( *shadow )->numFaces <= 0 || ( *shadow )->numFaces > 6 ) {
				*shadow = NULL;
				return true;
			}
			// End of Code Modification - Clustered Forward Shadows
		}
	} else if ( vLight->globalShadows || vLight->localShadows ) {
		return true;
	}
	if ( r_normalMapShadows.GetBool() && r_normalMapShadowStrength.GetFloat() > 0.0f && vLight->globalInteractions ) {
		*shadow = NULL;
		return true;
	}
	return false;
}

// Code Modification - Clustered Forward Shadows: same choice as SM_MaskProgram() in tr_shadowmap.cpp
static int CF_ShadowTaps( void ) {
	static const int taps[4] = { 1, 4, 8, 16 };
	int wanted = r_shadowMapSamples.GetInteger();
	int best = taps[0];
	for ( int i = 0; i < 4; i++ ) {
		if ( taps[i] <= wanted ) {
			best = taps[i];
		}
	}
	return best;
}
// End of Code Modification - Clustered Forward Shadows

static int CF_WrapMode( const idImage *image ) {
	switch ( image->repeat ) {
		case TR_REPEAT:
			return CF_WRAP_REPEAT;
		case TR_CLAMP_TO_BORDER:
			return CF_WRAP_BORDER;
		default:
			return CF_WRAP_CLAMP;
	}
}

// the 6 world planes of the light volume (0 <= S/Q, T/Q, falloff <= 1), positive inside
static void CF_LightVolumePlanes( const viewLight_t *vLight, idPlane volume[6] ) {
	const idPlane *p = vLight->lightProject;
	volume[0] = p[0];				// S >= 0
	volume[1] = p[2] - p[0];		// Q - S >= 0
	volume[2] = p[1];				// T >= 0
	volume[3] = p[2] - p[1];		// Q - T >= 0
	volume[4] = p[3];				// falloff >= 0
	volume[5] = -p[3];				// 1 - falloff >= 0
	volume[5][3] += 1.0f;
}

// view distance range and screen tiles of a light
static bool CF_LightBounds( cfLight_t &light, const viewDef_t *viewDef, int gridX, int gridY, float nearDist ) {
	const viewLight_t *vLight = light.vLight;
	const float *mv = viewDef->worldSpace.modelViewMatrix;

	float minDist = idMath::INFINITY;
	float maxDist = -idMath::INFINITY;
	const srfTriangles_t *frustum = vLight->frustumTris;
	if ( frustum && frustum->verts && frustum->numVerts > 0 ) {
		for ( int i = 0; i < frustum->numVerts; i++ ) {
			const idVec3 &v = frustum->verts[i].xyz;
			float d = -( mv[2] * v[0] + mv[6] * v[1] + mv[10] * v[2] + mv[14] );
			minDist = Min( minDist, d );
			maxDist = Max( maxDist, d );
		}
	} else {
		minDist = nearDist;
		maxDist = idMath::INFINITY;
	}
	if ( maxDist < nearDist * 0.5f ) {
		return false;	// completely behind the viewer
	}
	if ( vLight->viewInsideLight ) {
		minDist = 0.0f;
	}
	light.minDist = minDist;
	light.maxDist = maxDist;

	// the scissor rect is relative to the viewport, which is what the shader's tile lookup uses
	const idScreenRect &r = vLight->scissorRect;
	if ( r.IsEmpty() ) {
		return false;
	}
	const int w = viewDef->viewport.x2 + 1 - viewDef->viewport.x1;
	const int h = viewDef->viewport.y2 + 1 - viewDef->viewport.y1;
	if ( w <= 0 || h <= 0 ) {
		return false;
	}
	// tile of a pixel's center, exactly like the shader computes it from gl_FragCoord
	light.tile[0] = idMath::ClampInt( 0, gridX - 1, ( ( 2 * r.x1 + 1 ) * gridX ) / ( 2 * w ) );
	light.tile[1] = idMath::ClampInt( 0, gridY - 1, ( ( 2 * r.y1 + 1 ) * gridY ) / ( 2 * h ) );
	light.tile[2] = idMath::ClampInt( 0, gridX - 1, ( ( 2 * r.x2 + 1 ) * gridX ) / ( 2 * w ) );
	light.tile[3] = idMath::ClampInt( 0, gridY - 1, ( ( 2 * r.y2 + 1 ) * gridY ) / ( 2 * h ) );
	return true;
}

/*
=================================================================================

Cluster assignment (runs on the job system)

=================================================================================
*/

static float CF_SliceDist( const cfClusterJob_t *job, int slice ) {
	if ( slice <= 0 ) {
		return 0.0f;
	}
	if ( slice >= job->gridZ ) {
		return idMath::INFINITY;
	}
	return job->nearDist * idMath::Pow( job->farDist / job->nearDist, (float)slice / (float)job->gridZ );
}

// one job per depth slice: each job only writes the clusters of its own slices
static void CF_ClusterJob( void *data, int begin, int end ) {
	const cfClusterJob_t *job = (const cfClusterJob_t *)data;
	const int gx = job->gridX;
	const int gy = job->gridY;
	const int stride = job->numLights;

	for ( int slice = begin; slice < end; slice++ ) {
		float d0 = CF_SliceDist( job, slice );
		float d1 = CF_SliceDist( job, slice + 1 );
		// the last slice is open ended: bound it by the furthest light that reaches it
		float d1Corners = d1;
		if ( slice == job->gridZ - 1 ) {
			d1Corners = d0;
			for ( int l = 0; l < job->numLights; l++ ) {
				if ( job->lights[l].maxDist > d1Corners ) {
					d1Corners = job->lights[l].maxDist;
				}
			}
		}
		// the first slice starts at the eye, the near plane cuts it anyway
		float d0Corners = Max( d0, 0.01f );

		for ( int ty = 0; ty < gy; ty++ ) {
			for ( int tx = 0; tx < gx; tx++ ) {
				const int c = tx + ty * gx + slice * gx * gy;
				int count = 0;
				unsigned short *list = job->clusterLights + c * stride;

				// world space corners of this cluster
				idVec3 corners[8];
				bool cornersValid = false;

				for ( int l = 0; l < job->numLights; l++ ) {
					const cfLight_t &light = job->lights[l];
					if ( light.maxDist < d0 || light.minDist > d1 ) {
						continue;
					}
					if ( tx < light.tile[0] || tx > light.tile[2] || ty < light.tile[1] || ty > light.tile[3] ) {
						continue;
					}
					if ( !cornersValid ) {
						cornersValid = true;
						int n = 0;
						for ( int iz = 0; iz < 2; iz++ ) {
							float dist = iz ? d1Corners : d0Corners;
							for ( int iy = 0; iy < 2; iy++ ) {
								float ndcY = -1.0f + 2.0f * (float)( ty + iy ) / (float)gy;
								for ( int ix = 0; ix < 2; ix++ ) {
									float ndcX = -1.0f + 2.0f * (float)( tx + ix ) / (float)gx;
									// view space position at this distance (camera looks down -z)
									float vx = ( ndcX + job->proj[2] ) * dist / job->proj[0];
									float vy = ( ndcY + job->proj[3] ) * dist / job->proj[1];
									float vz = -dist;
									const float *m = job->viewToWorld;
									corners[n][0] = m[0] * vx + m[4] * vy + m[8] * vz + m[12];
									corners[n][1] = m[1] * vx + m[5] * vy + m[9] * vz + m[13];
									corners[n][2] = m[2] * vx + m[6] * vy + m[10] * vz + m[14];
									n++;
								}
							}
						}
					}
					// reject the light if all corners are outside one of its volume planes
					bool outside = false;
					for ( int p = 0; p < 6 && !outside; p++ ) {
						const idPlane &plane = light.volume[p];
						outside = true;
						for ( int k = 0; k < 8; k++ ) {
							if ( plane.Distance( corners[k] ) >= 0.0f ) {
								outside = false;
								break;
							}
						}
					}
					if ( outside ) {
						continue;
					}
					list[count++] = (unsigned short)l;
				}
				job->clusterCounts[c] = count;
			}
		}
	}
}

/*
=================================================================================

Surface stage combinations

=================================================================================
*/

// defined in tr_render.cpp, used there by RB_CreateSingleDrawInteractions()
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

/*
==================
CF_BuildCombos

Mirrors the stage walk of RB_CreateSingleDrawInteractions() for one surface, with the light
color factored out (it is applied per light in the shader). allowSpecular is false for lights
with the nospecular parm, which changes how the original groups the stages.
==================
*/
static int CF_BuildCombos( const drawSurf_t *surf, bool allowSpecular, cfCombo_t *combos, int maxCombos ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	int numCombos = 0;

	cfCombo_t inter;
	memset( &inter, 0, sizeof( inter ) );
	inter.vertexColor = SVC_IGNORE;

	// RB_SubmittInteraction() without the "would it draw anything" test, which depends on the light
	#define CF_SUBMIT() \
		if ( inter.bump && numCombos < maxCombos ) { \
			cfCombo_t &c = combos[numCombos++]; \
			c = inter; \
			if ( !c.diffuse || r_skipDiffuse.GetBool() ) { c.diffuse = globalImages->blackImage; } \
			if ( !c.specular || r_skipSpecular.GetBool() ) { c.specular = globalImages->blackImage; } \
			if ( r_skipBump.GetBool() ) { c.bump = globalImages->flatNormalMap; } \
		}

	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		switch ( stage->lighting ) {
			case SL_BUMP:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				CF_SUBMIT();
				inter.diffuse = NULL;
				inter.specular = NULL;
				R_SetDrawInteraction( stage, regs, &inter.bump, inter.bumpMatrix, NULL );
				break;
			case SL_DIFFUSE:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.diffuse ) {
					CF_SUBMIT();
				}
				R_SetDrawInteraction( stage, regs, &inter.diffuse, inter.diffuseMatrix, inter.diffuseColor.ToFloatPtr() );
				inter.vertexColor = stage->vertexColor;
				break;
			case SL_SPECULAR:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.specular ) {
					CF_SUBMIT();
				}
				if ( allowSpecular ) {
					R_SetDrawInteraction( stage, regs, &inter.specular, inter.specularMatrix, inter.specularColor.ToFloatPtr() );
					inter.vertexColor = stage->vertexColor;
				}
				break;
			default:
				break;
		}
	}
	CF_SUBMIT();
	#undef CF_SUBMIT

	return numCombos;
}

// true if the nospecular variant of the combos equals the normal one minus the specular part,
// so one pass with the specular term switched off per light gives the same result
static bool CF_CombosShareDiffuse( const cfCombo_t *a, int numA, const cfCombo_t *b, int numB ) {
	if ( numA != numB ) {
		return false;
	}
	for ( int i = 0; i < numA; i++ ) {
		if ( a[i].bump != b[i].bump || a[i].diffuse != b[i].diffuse || a[i].vertexColor != b[i].vertexColor
			|| a[i].diffuseColor != b[i].diffuseColor || b[i].specular != globalImages->blackImage
			|| memcmp( a[i].bumpMatrix, b[i].bumpMatrix, sizeof( a[i].bumpMatrix ) )
			|| memcmp( a[i].diffuseMatrix, b[i].diffuseMatrix, sizeof( a[i].diffuseMatrix ) ) ) {
			return false;
		}
	}
	return true;
}

/*
=================================================================================

Drawing

=================================================================================
*/

static void CF_SetScissor( const idScreenRect &rect ) {
	if ( r_useScissor.GetBool() && !backEnd.currentScissor.Equals( rect ) ) {
		backEnd.currentScissor = rect;
		qglScissor( backEnd.viewDef->viewport.x1 + rect.x1,
			backEnd.viewDef->viewport.y1 + rect.y1,
			rect.x2 + 1 - rect.x1,
			rect.y2 + 1 - rect.y1 );
	}
}

static void CF_DrawCombo( const cfGroup_t &group, const cfCombo_t &combo, float lightFilter ) {
	static const float zero[4] = { 0, 0, 0, 0 };
	static const float one[4] = { 1, 1, 1, 1 };
	static const float negOne[4] = { -1, -1, -1, -1 };

	switch ( combo.vertexColor ) {
		case SVC_MODULATE:
			cfgl.Uniform4fv( cf.uColorModulate, 1, one );
			cfgl.Uniform4fv( cf.uColorAdd, 1, zero );
			break;
		case SVC_INVERSE_MODULATE:
			cfgl.Uniform4fv( cf.uColorModulate, 1, negOne );
			cfgl.Uniform4fv( cf.uColorAdd, 1, one );
			break;
		default:
			cfgl.Uniform4fv( cf.uColorModulate, 1, zero );
			cfgl.Uniform4fv( cf.uColorAdd, 1, one );
			break;
	}
	cfgl.Uniform4fv( cf.uBumpMatrix, 2, combo.bumpMatrix[0].ToFloatPtr() );
	cfgl.Uniform4fv( cf.uDiffuseMatrix, 2, combo.diffuseMatrix[0].ToFloatPtr() );
	cfgl.Uniform4fv( cf.uSpecularMatrix, 2, combo.specularMatrix[0].ToFloatPtr() );
	cfgl.Uniform4fv( cf.uDiffuseColor, 1, combo.diffuseColor.ToFloatPtr() );
	cfgl.Uniform4fv( cf.uSpecularColor, 1, combo.specularColor.ToFloatPtr() );

	const bool hasDiffuse = combo.diffuse != globalImages->blackImage;
	const bool hasSpecular = combo.specular != globalImages->blackImage;
	// Code Modification - PBR Direct Lighting: the diffuse combo of a PBR surface adds the specular lobe,
	// a specular only combo adds nothing (like RB_PBR_DrawInteraction)
	if ( cf.groupIsPBR && !hasDiffuse ) {
		return;
	}
	// End of Code Modification - PBR Direct Lighting
	cfgl.Uniform4f( cf.uOptions, hasDiffuse ? 1.0f : 0.0f, hasSpecular ? 1.0f : 0.0f, lightFilter,
		R_PostProcess_WantsUnclampedShaders() ? 0.0f : 1.0f );

	CF_SelectUnit( CF_UNIT_BUMP );
	combo.bump->Bind();
	CF_SelectUnit( CF_UNIT_DIFFUSE );
	combo.diffuse->Bind();
	CF_SelectUnit( CF_UNIT_SPECULAR );
	combo.specular->Bind();

	RB_DrawElementsWithCounters( group.tri );
}

static void CF_DrawGroup( const cfGroup_t &group, int groupIndex, int maskRows, bool debug ) {
	const drawSurf_t *surf = group.surf;
	const viewEntity_t *space = surf->space;

	if ( space != backEnd.currentSpace ) {
		backEnd.currentSpace = space;
		qglLoadMatrixf( space->modelViewMatrix );
	}
	CF_SetScissor( group.scissor );

	if ( space->weaponDepthHack ) {
		RB_EnterWeaponDepthHack();
	}
	if ( space->modelDepthHack ) {
		RB_EnterModelDepthHack( space->modelDepthHack );
	}

	idDrawVert *ac = (idDrawVert *)vertexCache.Position( group.tri->ambientCache );
	qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
	qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
	qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
	qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
	qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );

	cfgl.UniformMatrix4fv( cf.uModelMatrix, 1, GL_FALSE, space->modelMatrix );
	cfgl.Uniform1f( cf.uMaskRow, ( (float)groupIndex + 0.5f ) / (float)maskRows );

	// R_CreateLightTris() keeps back facing triangles for these (the light dependent part is per light)
	const idMaterial *material = surf->material;
	bool backFaces = r_lightAllBackFaces.GetBool() || material->ReceivesLightingOnBackSides();
	if ( space->entityDef && ( space->entityDef->parms.noSelfShadow || space->entityDef->parms.noShadow ) ) {
		backFaces = true;
	}
	// Code Modification - Mesh Decals: w = 1 for groups that may be under a mesh decal
	const bool decalReceiver = cf.decalsBound && !debug && RB_MeshDecals_RectHasDecals( group.scissor );
	cfgl.Uniform4f( cf.uOptions2, r_gammaInShader.GetBool() ? 1.0f : 0.0f, backFaces ? 1.0f : 0.0f, debug ? 1.0f : 0.0f, decalReceiver ? 1.0f : 0.0f );
	// End of Code Modification - Mesh Decals
	// Code Modification - Clustered Forward Shadows: NOSELFSHADOW receivers use the tiles without their casters
	cfgl.Uniform4f( cf.uShadowFilter, cf.shadowFilter[0], cf.shadowFilter[1], cf.shadowFilter[2], group.noSelfShadow ? 1.0f : 0.0f );
	// End of Code Modification - Clustered Forward Shadows

	// Code Modification - PBR Direct Lighting: GGX shading and the ORM map for PBR materials (r_pbr 1)
	cf.groupIsPBR = !debug && cf.pbrUnits && r_pbr.GetBool() && material->HasPBR();
	if ( cf.groupIsPBR ) {
		RB_PBR_BindImage( material->GetPBRImage(), CF_UNIT_PBR );	// above the units idImage::Bind() tracks
		cf.pbrUsed = true;
		cfgl.Uniform4f( cf.uPbrParms, material->GetPBRRoughness(), material->GetPBRMetalness(), r_skipSpecular.GetBool() ? 0.0f : 1.0f, 0.0f );
	}
	cfgl.Uniform1f( cf.uPbrMode, cf.groupIsPBR ? 1.0f : 0.0f );
	// End of Code Modification - PBR Direct Lighting

	if ( debug ) {
		cfCombo_t flat;
		memset( &flat, 0, sizeof( flat ) );
		flat.bump = flat.diffuse = flat.specular = globalImages->blackImage;
		flat.vertexColor = SVC_IGNORE;
		CF_DrawCombo( group, flat, -1.0f );
	} else {
		cfCombo_t combos[16], combosNoSpec[16];
		int numCombos = CF_BuildCombos( surf, true, combos, 16 );
		int numNoSpec = CF_BuildCombos( surf, false, combosNoSpec, 16 );

		if ( CF_CombosShareDiffuse( combos, numCombos, combosNoSpec, numNoSpec ) ) {
			// common case: nospecular lights just switch the specular term off
			for ( int i = 0; i < numCombos; i++ ) {
				CF_DrawCombo( group, combos[i], -1.0f );
			}
		} else {
			// the stages group differently with and without specular: draw both variants,
			// each only with the lights it applies to
			for ( int i = 0; i < numCombos; i++ ) {
				CF_DrawCombo( group, combos[i], 1.0f );
			}
			for ( int i = 0; i < numNoSpec; i++ ) {
				CF_DrawCombo( group, combosNoSpec[i], 0.0f );
			}
		}
	}

	if ( space->weaponDepthHack || space->modelDepthHack != 0.0f ) {
		RB_LeaveDepthHack();
	}
}

/*
==================
RB_Clustered_DrawInteractions

Called at the start of RB_ARB2_DrawInteractions(). Draws the opaque interactions of every light
that qualifies in one clustered pass and sets viewLight_t::clusteredForward on them, so the
original per light loop skips their opaque interactions (it still draws their translucent ones).
==================
*/
void RB_Clustered_DrawInteractions( void ) {
	const viewDef_t *viewDef = backEnd.viewDef;
	viewLight_t *vLight;

	for ( vLight = viewDef->viewLights; vLight; vLight = vLight->next ) {
		vLight->clusteredForward = false;
	}

	if ( !r_clusteredForward.GetBool() || r_skipInteractions.GetBool() || !viewDef->viewEntitys ) {
		return;
	}
	if ( !cf.loaded ) {
		CF_LoadEntryPoints();
	}
	if ( !cf.supported || !CF_CreatePrograms() || !CF_CreateResources() ) {
		return;
	}

	// cluster grid of this view
	int gridX = r_clusteredGridX.GetInteger();
	int gridY = r_clusteredGridY.GetInteger();
	int gridZ = r_clusteredGridZ.GetInteger();
	while ( gridX * gridY * gridZ > CF_MAX_CLUSTERS ) {
		gridZ = Max( 1, gridZ / 2 );
		if ( gridX * gridY * gridZ > CF_MAX_CLUSTERS ) {
			gridX = Max( 1, gridX / 2 );
			gridY = Max( 1, gridY / 2 );
		}
	}
	const int numClusters = gridX * gridY * gridZ;
	const float nearDist = Max( 1.0f, r_znear.GetFloat() );
	const float farDist = Max( nearDist * 2.0f, r_clusteredFarZ.GetFloat() );

	// the atlases are refilled once per frame, so animated light images stay current
	if ( cf.atlasFrame != tr.frameCount ) {
		cf.atlasFrame = tr.frameCount;
		cf.numAtlasImages = 0;
		cf.numFalloffImages = 0;
	}

	// support lights nospecular parm, like RB_CreateSingleDrawInteractions()
	int noSpecVar = r_supportNoSpecular.GetInteger();
	bool allowNoSpecular = ( noSpecVar == 1 ) || ( noSpecVar == -1 && tr.allowNoSpecular );

	//
	// pick the lights
	//
	cfLights.SetNum( 0, false );
	for ( vLight = viewDef->viewLights; vLight; vLight = vLight->next ) {
		const idMaterial *lightShader = vLight->lightShader;
		if ( lightShader->IsFogLight() || lightShader->IsBlendLight() || lightShader->IsAmbientLight() ) {
			continue;
		}
		if ( !vLight->localInteractions && !vLight->globalInteractions ) {
			continue;
		}
		const shadowAtlasLight_t *atlasShadow = NULL;
		if ( CF_LightNeedsOwnPass( vLight, &atlasShadow ) ) {
			continue;
		}
		if ( !vLight->falloffImage || vLight->falloffImage->type != TT_2D ) {
			continue;
		}

		const float *lightRegs = vLight->shaderRegisters;
		const int firstEntry = cfLights.Num();
		bool ok = true;
		bool any = false;
		cfLight_t base;
		memset( &base, 0, sizeof( base ) );
		base.vLight = vLight;
		base.specular = !( allowNoSpecular && vLight->lightDef->parms.noSpecular );
		base.backFaces = lightShader->LightEffectsBackSides();
		base.shadow = atlasShadow;	// Code Modification - Clustered Forward Shadows
		CF_LightVolumePlanes( vLight, base.volume );
		if ( !CF_LightBounds( base, viewDef, gridX, gridY, nearDist ) ) {
			continue;
		}
		base.falloffSlot = CF_FindOrAddImage( cf.falloffImages, cf.falloffDirty, cf.numFalloffImages, CF_MAX_FALLOFF_IMAGES, vLight->falloffImage );
		if ( base.falloffSlot < 0 ) {
			continue;
		}

		for ( int s = 0; s < lightShader->GetNumStages() && ok; s++ ) {
			const shaderStage_t *stage = lightShader->GetStage( s );
			if ( !lightRegs[ stage->conditionRegister ] ) {
				continue;
			}
			idImage *image = stage->texture.image;
			if ( !image || image->type != TT_2D || cfLights.Num() >= CF_MAX_LIGHTS ) {
				ok = false;
				break;
			}
			cfLight_t light = base;
			light.image = image;
			light.atlasSlot = CF_FindOrAddImage( cf.atlasImages, cf.atlasDirty, cf.numAtlasImages, CF_MAX_ATLAS_IMAGES, image );
			if ( light.atlasSlot < 0 ) {
				ok = false;
				break;
			}
			for ( int p = 0; p < 4; p++ ) {
				light.planes[p] = vLight->lightProject[p];
			}
			light.planes[4] = vLight->lightProject[0];
			light.planes[5] = vLight->lightProject[1];
			if ( stage->texture.hasMatrix ) {
				// same as RB_CreateSingleDrawInteractions(), but on the world space planes
				idPlane texgen[3] = { vLight->lightProject[0], vLight->lightProject[1], vLight->lightProject[2] };
				RB_GetShaderTextureMatrix( lightRegs, &stage->texture, backEnd.lightTextureMatrix );
				RB_BakeTextureMatrixIntoTexgen( texgen, backEnd.lightTextureMatrix );
				light.planes[4] = texgen[0];
				light.planes[5] = texgen[1];
			}
			light.color[0] = backEnd.lightScale * lightRegs[ stage->color.registers[0] ];
			light.color[1] = backEnd.lightScale * lightRegs[ stage->color.registers[1] ];
			light.color[2] = backEnd.lightScale * lightRegs[ stage->color.registers[2] ];
			light.color[3] = lightRegs[ stage->color.registers[3] ];
			cfLights.Append( light );
			any = true;
		}
		if ( !ok || !any ) {
			// keep the whole light on the original path
			cfLights.SetNum( firstEntry, false );
			continue;
		}
	}

	if ( cfLights.Num() < r_clusteredMinLights.GetInteger() || cfLights.Num() == 0 ) {
		return;
	}
	const int numLights = cfLights.Num();

	//
	// group the opaque interactions of the picked lights by the surface they light
	//
	cfGroups.SetNum( 0, false );
	cfMask.SetNum( 0, false );
	if ( cfGroupHash.GetHashSize() != 4096 ) {
		cfGroupHash.Clear( 4096, 4096 );
	} else {
		cfGroupHash.Clear();
	}
	for ( int l = 0; l < numLights; ) {
		const viewLight_t *light = cfLights[l].vLight;
		int lastEntry = l;
		while ( lastEntry + 1 < numLights && cfLights[lastEntry + 1].vLight == light ) {
			lastEntry++;
		}
		for ( int list = 0; list < 2; list++ ) {
			const drawSurf_t *surf = list ? light->globalInteractions : light->localInteractions;
			for ( ; surf; surf = surf->nextOnLight ) {
				if ( !surf->material || !surf->geo || !surf->geo->ambientCache ) {
					continue;
				}
				// Code Modification - Mesh Decals: mesh decals are blended into the surface below instead
				if ( RB_MeshDecals_SkipSurface( surf ) ) {
					continue;
				}
				// End of Code Modification - Mesh Decals
				// draw the whole original surface: the light tris are only its lit subset,
				// the shader's light volume and facing tests do the same culling per pixel
				const srfTriangles_t *tri = surf->geo->ambientSurface ? surf->geo->ambientSurface : surf->geo;
				if ( !tri->ambientCache ) {
					continue;
				}
				const int key = cfGroupHash.GenerateKey( (int)( (intptr_t)tri >> 4 ), (int)( (intptr_t)surf->space >> 4 ) );
				int g;
				for ( g = cfGroupHash.First( key ); g != -1; g = cfGroupHash.Next( g ) ) {
					if ( cfGroups[g].tri == tri && cfGroups[g].surf->space == surf->space && cfGroups[g].surf->material == surf->material ) {
						break;
					}
				}
				if ( g == -1 ) {
					cfGroup_t group;
					group.surf = surf;
					group.tri = tri;
					group.scissor = surf->scissorRect;
					group.noSelfShadow = ( list == 0 );	// Code Modification - Clustered Forward Shadows
					g = cfGroups.Append( group );
					cfGroupHash.Add( key, g );
					if ( cfGroups.Num() * CF_MASK_WIDTH > cfMask.NumAllocated() ) {
						cfMask.Resize( Max( 64, cfGroups.Num() * 2 ) * CF_MASK_WIDTH );
					}
					cfMask.SetNum( cfGroups.Num() * CF_MASK_WIDTH, false );
					memset( cfMask.Ptr() + g * CF_MASK_WIDTH, 0, CF_MASK_WIDTH );
				} else {
					cfGroups[g].scissor.Union( surf->scissorRect );
					// Code Modification - Clustered Forward Shadows: only shadowed lights fill localInteractions
					if ( list == 0 ) {
						cfGroups[g].noSelfShadow = true;
					}
					// End of Code Modification - Clustered Forward Shadows
				}
				for ( int e = l; e <= lastEntry; e++ ) {
					cfMask[g * CF_MASK_WIDTH + e] = 255;
				}
			}
		}
		l = lastEntry + 1;
	}
	const int numGroups = cfGroups.Num();
	if ( numGroups == 0 || numGroups > glConfig.maxTextureSize ) {
		return;
	}

	//
	// assign the lights to the clusters
	//
	cfClusterLights.SetNum( numClusters * numLights, false );
	cfClusterCounts.SetNum( numClusters, false );

	cfClusterJob_t job;
	job.gridX = gridX;
	job.gridY = gridY;
	job.gridZ = gridZ;
	job.nearDist = nearDist;
	job.farDist = farDist;
	job.proj[0] = viewDef->projectionMatrix[0];
	job.proj[1] = viewDef->projectionMatrix[5];
	job.proj[2] = viewDef->projectionMatrix[8];
	job.proj[3] = viewDef->projectionMatrix[9];
	{
		// the view matrix is rigid (possibly mirrored), its inverse is the transposed rotation
		const float *m = viewDef->worldSpace.modelViewMatrix;
		float *inv = job.viewToWorld;
		for ( int r = 0; r < 3; r++ ) {
			for ( int c = 0; c < 3; c++ ) {
				inv[c * 4 + r] = m[r * 4 + c];
			}
			inv[r * 4 + 3] = 0.0f;
		}
		for ( int r = 0; r < 3; r++ ) {
			inv[12 + r] = -( inv[r] * m[12] + inv[4 + r] * m[13] + inv[8 + r] * m[14] );
		}
		inv[15] = 1.0f;
	}
	job.lights = cfLights.Ptr();
	job.numLights = numLights;
	job.clusterLights = cfClusterLights.Ptr();
	job.clusterCounts = cfClusterCounts.Ptr();
	jobSystem->ParallelFor( "clusteredLights", CF_ClusterJob, &job, gridZ, 1 );

	// compact the per cluster lists into one index list
	cfGridData.SetNum( numClusters * 2, false );
	int total = 0;
	for ( int c = 0; c < numClusters; c++ ) {
		cfGridData[c * 2 + 0] = (float)total;
		cfGridData[c * 2 + 1] = (float)cfClusterCounts[c];
		total += cfClusterCounts[c];
	}
	const int indexRows = Max( 1, ( total + CF_INDEX_WIDTH - 1 ) / CF_INDEX_WIDTH );
	if ( indexRows > glConfig.maxTextureSize ) {
		return;
	}
	cfIndexData.SetNum( indexRows * CF_INDEX_WIDTH, false );
	{
		float *out = cfIndexData.Ptr();
		for ( int c = 0; c < numClusters; c++ ) {
			const unsigned short *list = cfClusterLights.Ptr() + c * numLights;
			for ( int i = 0; i < cfClusterCounts[c]; i++ ) {
				*out++ = (float)list[i];
			}
		}
		for ( int i = total; i < indexRows * CF_INDEX_WIDTH; i++ ) {
			*out++ = 0.0f;
		}
	}

	// light table
	cfLightTable.SetNum( numLights * CF_LIGHT_TEXELS * 4, false );
	memset( cfLightTable.Ptr(), 0, cfLightTable.Num() * sizeof( float ) );
	const float atlasTexel = 1.0f / (float)CF_ATLAS_SIZE;
	bool anyShadowed = false;	// Code Modification - Clustered Forward Shadows
	for ( int l = 0; l < numLights; l++ ) {
		const cfLight_t &light = cfLights[l];
		float *t = cfLightTable.Ptr() + l * CF_LIGHT_TEXELS * 4;
		memcpy( t + CF_LT_S * 4, light.planes[0].ToFloatPtr(), 4 * sizeof( float ) );
		memcpy( t + CF_LT_T * 4, light.planes[1].ToFloatPtr(), 4 * sizeof( float ) );
		memcpy( t + CF_LT_Q * 4, light.planes[2].ToFloatPtr(), 4 * sizeof( float ) );
		memcpy( t + CF_LT_FALLOFF * 4, light.planes[3].ToFloatPtr(), 4 * sizeof( float ) );
		memcpy( t + CF_LT_S_TEX * 4, light.planes[4].ToFloatPtr(), 4 * sizeof( float ) );
		memcpy( t + CF_LT_T_TEX * 4, light.planes[5].ToFloatPtr(), 4 * sizeof( float ) );
		t[CF_LT_ORIGIN * 4 + 0] = light.vLight->globalLightOrigin[0];
		t[CF_LT_ORIGIN * 4 + 1] = light.vLight->globalLightOrigin[1];
		t[CF_LT_ORIGIN * 4 + 2] = light.vLight->globalLightOrigin[2];
		t[CF_LT_ORIGIN * 4 + 3] = light.specular ? 1.0f : 0.0f;
		memcpy( t + CF_LT_COLOR * 4, light.color.ToFloatPtr(), 4 * sizeof( float ) );
		// inset by half a texel, so bilinear filtering never reaches the neighbouring tile
		int tx = light.atlasSlot % CF_ATLAS_TILES;
		int ty = light.atlasSlot / CF_ATLAS_TILES;
		t[CF_LT_ATLAS * 4 + 0] = ( tx * CF_ATLAS_TILE + 0.5f ) * atlasTexel;
		t[CF_LT_ATLAS * 4 + 1] = ( ty * CF_ATLAS_TILE + 0.5f ) * atlasTexel;
		t[CF_LT_ATLAS * 4 + 2] = ( CF_ATLAS_TILE - 1.0f ) * atlasTexel;
		t[CF_LT_ATLAS * 4 + 3] = ( CF_ATLAS_TILE - 1.0f ) * atlasTexel;
		t[CF_LT_MISC * 4 + 0] = (float)CF_WrapMode( light.image );
		t[CF_LT_MISC * 4 + 1] = ( light.falloffSlot + 0.5f ) / (float)CF_MAX_FALLOFF_IMAGES;
		t[CF_LT_MISC * 4 + 2] = light.backFaces ? 1.0f : 0.0f;
		// Code Modification - Clustered Forward Shadows: the atlas faces, laid out as AtlasShadow() reads them
		if ( light.shadow ) {
			anyShadowed = true;
			t[CF_LT_SHADOW * 4 + 0] = (float)light.shadow->numFaces;
			for ( int set = 0; set < 2; set++ ) {
				const shadowAtlasFace_t *faces = set ? light.shadow->noSelfShadowFaces : light.shadow->faces;
				for ( int f = 0; f < light.shadow->numFaces; f++ ) {
					float *ft = t + ( CF_LT_SHADOW_FACES + ( set * 6 + f ) * CF_SHADOW_FACE_TEXELS ) * 4;
					for ( int r = 0; r < 4; r++ ) {
						memcpy( ft + r * 4, faces[f].worldToClip[r].ToFloatPtr(), 4 * sizeof( float ) );
					}
					memcpy( ft + 16, faces[f].tileScaleBias.ToFloatPtr(), 4 * sizeof( float ) );
					memcpy( ft + 20, faces[f].tileClamp.ToFloatPtr(), 4 * sizeof( float ) );
				}
			}
		}
		// End of Code Modification - Clustered Forward Shadows
	}

	if ( r_showClusters.GetInteger() == 2 ) {
		int maxCount = 0;
		for ( int c = 0; c < numClusters; c++ ) {
			maxCount = Max( maxCount, cfClusterCounts[c] );
		}
		common->Printf( "clustered: %d light stages, %d surface groups, %d clusters, %d indexes, max %d lights per cluster\n",
			numLights, numGroups, numClusters, total, maxCount );
	}

	//
	// upload
	//
	CF_UpdateAtlases();

	// the shader addresses the grid by gridZ, so its height must match exactly
	if ( cf.gridTexH != gridZ ) {
		cf.gridTexW = 0;
	}
	CF_EnsureTexture( cf.gridTex, cf.gridTexW, cf.gridTexH, gridX * gridY, gridZ, CF_GL_LUMINANCE_ALPHA32F, GL_LUMINANCE_ALPHA, GL_FLOAT );
	CF_BindTexture( CF_UNIT_GRID, cf.gridTex );
	qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, gridX * gridY, gridZ, GL_LUMINANCE_ALPHA, GL_FLOAT, cfGridData.Ptr() );

	int indexW = CF_INDEX_WIDTH;
	CF_EnsureTexture( cf.indexTex, indexW, cf.indexRows, CF_INDEX_WIDTH, indexRows, CF_GL_LUMINANCE32F, GL_LUMINANCE, GL_FLOAT );
	CF_BindTexture( CF_UNIT_INDEX, cf.indexTex );
	qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, CF_INDEX_WIDTH, indexRows, GL_LUMINANCE, GL_FLOAT, cfIndexData.Ptr() );

	int maskW = CF_MASK_WIDTH;
	CF_EnsureTexture( cf.maskTex, maskW, cf.maskRows, CF_MASK_WIDTH, numGroups, GL_LUMINANCE8, GL_LUMINANCE, GL_UNSIGNED_BYTE );
	CF_BindTexture( CF_UNIT_MASK, cf.maskTex );
	qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, CF_MASK_WIDTH, numGroups, GL_LUMINANCE, GL_UNSIGNED_BYTE, cfMask.Ptr() );

	CF_BindTexture( CF_UNIT_LIGHT_TABLE, cf.lightTableTex );
	qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, CF_LIGHT_TEXELS, numLights, GL_RGBA, GL_FLOAT, cfLightTable.Ptr() );

	CF_BindTexture( CF_UNIT_LIGHT_ATLAS, cf.atlasTex );
	CF_BindTexture( CF_UNIT_FALLOFF_ATLAS, cf.falloffTex );
	CF_SelectUnit( CF_UNIT_SPECULAR_TABLE );
	globalImages->specularTableImage->Bind();
	// Code Modification - Clustered Forward Shadows: the atlas already has compare mode set for shadow2D
	int shadowAtlasSize = 1;
	if ( anyShadowed ) {
		CF_BindTexture( CF_UNIT_SHADOW_ATLAS, RB_ShadowAtlas_Texture( &shadowAtlasSize ) );
	}
	// End of Code Modification - Clustered Forward Shadows
	// Code Modification - Mesh Decals: the decal buffer of this view, if it has mesh decals
	float decalScale[2] = { 0.0f, 0.0f };
	cf.decalsBound = cf.decalUnits && RB_MeshDecals_BindBuffers( CF_UNIT_DECAL_ALBEDO, decalScale );
	// End of Code Modification - Mesh Decals

	//
	// draw
	//
	cfgl.UseProgram( cf.program );
	// Code Modification - Mesh Decals
	cfgl.Uniform2f( cf.uDecalScale, decalScale[0], decalScale[1] );
	// End of Code Modification - Mesh Decals

	GLint viewport[4];
	qglGetIntegerv( GL_VIEWPORT, viewport );
	cfgl.Uniform4f( cf.uViewport, (float)viewport[0], (float)viewport[1], 1.0f / Max( 1, viewport[2] ), 1.0f / Max( 1, viewport[3] ) );
	cfgl.Uniform4f( cf.uGrid, (float)gridX, (float)gridY, (float)gridZ, (float)( gridX * gridY ) );
	cfgl.Uniform2f( cf.uSlices, nearDist, (float)gridZ / idMath::Log( farDist / nearDist ) );
	cfgl.Uniform4f( cf.uTableScale, 1.0f / CF_LIGHT_TEXELS, 1.0f / CF_MAX_LIGHTS, 1.0f / CF_INDEX_WIDTH, 1.0f / cf.indexRows );
	cfgl.Uniform3f( cf.uViewOrigin, viewDef->renderView.vieworg[0], viewDef->renderView.vieworg[1], viewDef->renderView.vieworg[2] );
	float gammaParm[4];
	R_PostProcess_GetShaderGammaBrightness( gammaParm );
	cfgl.Uniform4fv( cf.uGammaBrightness, 1, gammaParm );
	// Code Modification - Clustered Forward Shadows: same filter radius and bias as the atlas mask pass
	cf.shadowFilter[0] = r_shadowMapSoftness.GetFloat() / (float)Max( 1, shadowAtlasSize );
	cf.shadowFilter[1] = r_shadowMapBias.GetFloat();
	cf.shadowFilter[2] = (float)CF_ShadowTaps();
	// End of Code Modification - Clustered Forward Shadows

	// same blend / depth state as the original opaque interactions, no shadow mask
	qglStencilFunc( GL_ALWAYS, 128, 255 );
	GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );

	qglEnableVertexAttribArrayARB( 8 );
	qglEnableVertexAttribArrayARB( 9 );
	qglEnableVertexAttribArrayARB( 10 );
	qglEnableVertexAttribArrayARB( 11 );
	qglEnableClientState( GL_COLOR_ARRAY );

	const bool debug = r_showClusters.GetInteger() == 1;
	cf.pbrUsed = false;	// Code Modification - PBR Direct Lighting
	for ( int g = 0; g < numGroups; g++ ) {
		CF_DrawGroup( cfGroups[g], g, cf.maskRows, debug );
	}
	cf.groupIsPBR = false;	// Code Modification - PBR Direct Lighting

	qglDisableVertexAttribArrayARB( 8 );
	qglDisableVertexAttribArrayARB( 9 );
	qglDisableVertexAttribArrayARB( 10 );
	qglDisableVertexAttribArrayARB( 11 );
	qglDisableClientState( GL_COLOR_ARRAY );

	cfgl.UseProgram( 0 );
	// Code Modification - Clustered Forward Shadows: also unbinds the shadow atlas unit when it was used
	for ( int unit = ( anyShadowed ? CF_NUM_UNITS_SHADOWED : CF_NUM_UNITS ) - 1; unit >= 0; unit-- ) {
	// End of Code Modification - Clustered Forward Shadows
		CF_BindTexture( unit, 0 );
	}
	// Code Modification - Mesh Decals: unbind the decal buffer targets
	if ( cf.decalsBound ) {
		for ( int unit = CF_UNIT_DECAL_ALBEDO; unit < CF_NUM_UNITS_DECALS; unit++ ) {
			CF_BindTexture( unit, 0 );
		}
		cf.decalsBound = false;
	}
	// End of Code Modification - Mesh Decals
	// Code Modification - PBR Direct Lighting: unbind the ORM map unit
	if ( cf.pbrUsed ) {
		CF_BindTexture( CF_UNIT_PBR, 0 );
		cf.pbrUsed = false;
	}
	// End of Code Modification - PBR Direct Lighting
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );

	// the original loop skips the opaque interactions of these lights
	for ( int l = 0; l < numLights; l++ ) {
		const_cast<viewLight_t *>( cfLights[l].vLight )->clusteredForward = true;
	}
}

/*
==================
R_Clustered_InitGL / R_Clustered_ShutdownGL
==================
*/
void R_Clustered_InitGL( void ) {
	memset( &cf, 0, sizeof( cf ) );
	cf.atlasFrame = -1;
}

void R_Clustered_ShutdownGL( void ) {
	if ( !cf.loaded ) {
		return;
	}
	if ( cf.supported ) {
		CF_FreeResources();
		if ( cf.program ) {
			cfgl.DeleteProgram( cf.program );
		}
		if ( cf.blitProgram ) {
			cfgl.DeleteProgram( cf.blitProgram );
		}
	}
	memset( &cf, 0, sizeof( cf ) );
	cf.atlasFrame = -1;
	cfLights.Clear();
	cfGroups.Clear();
	cfMask.Clear();
	cfClusterLights.Clear();
	cfClusterCounts.Clear();
	cfGridData.Clear();
	cfIndexData.Clear();
	cfLightTable.Clear();
	cfGroupHash.Free();
}

// End of Code Modification - Clustered Forward
