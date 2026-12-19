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

// Code Modification - Mesh Decals: geometry decals blended into the material before lighting.
//
// Why this exists
// ---------------
// Doom 3 places detail decals (cracks, grime, stains, panel markings) as extra coplanar geometry
// with a polygonOffset material, either authored into the model or as patches in the map. Lit decals
// go through the full multipass interaction path: every light re-draws the decal geometry, and the
// decal can only hide the surface below it completely (opaque or alpha tested in the depth fill) or
// add its own light on top of it (translucent), never blend its diffuse / normal / specular into the
// surface below and then light the result.
//
// idTech 7 (Doom Eternal) solved the same problem with "geometry decals" (Geffroy, Gneiting, Wang,
// "Rendering the Hellscape of Doom Eternal", SIGGRAPH 2020 Advances): the decals stay part of the
// authored mesh, a cheap pass after the depth pass rasterizes them with a depth bias / coplanar test
// into a screen buffer, and the shader of the surface below reads that buffer and blends the decal
// into its material inputs before lighting. The decal geometry never goes through the light passes.
//
// How this implementation maps that technique onto this engine
// ------------------------------------------------------------
// idTech 7 writes one 8 bit decal index per pixel and evaluates the decal projection in the surface
// shader, which needs bindless textures to reach every decal texture. The OpenGL 2 renderer of this
// engine has no bindless textures, so the decal pass resolves the decal layers itself instead: after
// the depth fill it draws every mesh decal once, with its own textures, texture matrices and vertex
// colors, into three screen sized RGBA8 targets (the "decal buffer"):
//   0: diffuse albedo (premultiplied by coverage), coverage
//   1: world space normal * 0.5 + 0.5 (premultiplied), normal coverage
//   2: specular color (premultiplied), coverage
// The pass tests each decal pixel against the scene depth of the depth fill (copied to a texture) and
// keeps it only when it is coplanar with the visible surface within r_meshDecalDepthTolerance; this is
// the coplanar depth test of idTech 7. Overlapping decals blend with "over" compositing.
// The interaction shader of every surface below a decal ("receiver") samples the decal buffer at its
// pixel, blends the decal albedo / normal / specular over its own and lights the result, once per light
// like the original. The decal geometry itself is removed from the depth fill and from every light pass.
//
// Receivers
// ---------
// A coarse 32x32 screen tile mask of the decal scissor rectangles marks which surfaces may be under a
// decal. Only those opaque / perforated surfaces use the GLSL receiver shader of this file in the
// original light loop (draw_arb2.cpp); all other surfaces keep the stock ARB interaction program.
// The clustered forward pass (tr_clustered.cpp) samples the same decal buffer in its own shader.
//
// Which materials are mesh decals
// -------------------------------
// With r_meshDecals 1: lit materials (with diffuse / bump / specular stages) that have polygonOffset and
// sort decal, e.g. everything using DECAL_MACRO. The material keywords "meshDecal" and "noMeshDecal"
// force a material in or out. Not mesh decals: deformed, GUI, subview, post process and virtual
// textured materials, and surfaces with weapon / model depth hacks (view weapons).
// Unlit decals (blend filter / modulate stages, e.g. blood splats and most impact decals) are not
// affected: they don't receive light passes in the first place.
// Ambient stages of a mesh decal material are still drawn by the normal shader passes.
//
// Visual differences to the original path
// ---------------------------------------
// * Opaque decals still replace the surface below completely, alpha tested decals still use their
//   alpha test (same silhouette). Translucent lit decals blend by their diffuse alpha instead of adding
//   their own light on top; this is the intended improvement.
// * Decals are only lit through receivers. Decals over virtual textured surfaces (r_virtualTexture)
//   are not shown: give those decals "noMeshDecal".
// * Receivers use the GLSL shader of this file, not a mod's interaction.vfp.
//
// Costs (only when r_meshDecals is 1 and the view contains mesh decals)
// --------------------------------------------------------------------
// * GPU memory: three RGBA8 targets of the view size (about 24 MB at 1920x1080).
// * GPU: one depth copy per view (shared with soft particles when they already copied it this view),
//   one pass over the decal geometry, and three extra texture fetches per pixel in the light passes of
//   receivers. Decal geometry no longer costs a depth fill draw or any light pass draws.
// * CPU: one scan of the view's surface list, a tile mask test per interaction surface.
// With r_meshDecals 0 (the default) nothing is allocated, scanned or drawn differently.
//
// Provenance: original GPLv3 code written for this project, following the public SIGGRAPH 2020
// description cited above. No code was taken from it.

#include "sys/platform.h"

#include "renderer/VertexCache.h"
#include "renderer/Image.h"
#include "renderer/tr_local.h"
#include "renderer/tr_postprocess.h"

/*
=================================================================================

GL constants and entry points that may be missing from older system headers

=================================================================================
*/

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

#define MD_GL_FRAMEBUFFER					0x8D40
#define MD_GL_FRAMEBUFFER_BINDING			0x8CA6
#define MD_GL_COLOR_ATTACHMENT0				0x8CE0
#define MD_GL_FRAMEBUFFER_COMPLETE			0x8CD5
#define MD_GL_MAX_DRAW_BUFFERS				0x8824
#define MD_GL_FRAGMENT_SHADER				0x8B30
#define MD_GL_VERTEX_SHADER					0x8B31
#define MD_GL_COMPILE_STATUS				0x8B81
#define MD_GL_LINK_STATUS					0x8B82
#define MD_GL_CLAMP_TO_EDGE					0x812F
#define MD_GL_SAMPLE_BUFFERS				0x80A8

typedef void	( APIENTRYP mdGenFramebuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP mdDeleteFramebuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP mdBindFramebuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP mdFramebufferTexture2D_t )( GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level );
typedef GLenum	( APIENTRYP mdCheckFramebufferStatus_t )( GLenum target );
typedef void	( APIENTRYP mdDrawBuffers_t )( GLsizei n, const GLenum *bufs );
typedef void	( APIENTRYP mdBlendFuncSeparate_t )( GLenum srcRGB, GLenum dstRGB, GLenum srcAlpha, GLenum dstAlpha );

typedef GLuint	( APIENTRYP mdCreateShader_t )( GLenum type );
typedef void	( APIENTRYP mdDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP mdShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP mdCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP mdGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP mdGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP mdCreateProgram_t )( void );
typedef void	( APIENTRYP mdDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP mdAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP mdBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP mdLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP mdGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP mdGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP mdUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP mdGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP mdUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP mdUniform2f_t )( GLint location, GLfloat v0, GLfloat v1 );
typedef void	( APIENTRYP mdUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP mdUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP mdUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP mdUniformMatrix4fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );

// own entry points (md prefix), so this file does not depend on the qgl tables or on the other GLSL
// users (post processing, shadow maps, clustered forward) and can be enabled / disabled on its own
static struct mdGL_t {
	mdGenFramebuffers_t				GenFramebuffers;
	mdDeleteFramebuffers_t			DeleteFramebuffers;
	mdBindFramebuffer_t				BindFramebuffer;
	mdFramebufferTexture2D_t		FramebufferTexture2D;
	mdCheckFramebufferStatus_t		CheckFramebufferStatus;
	mdDrawBuffers_t					DrawBuffers;
	mdBlendFuncSeparate_t			BlendFuncSeparate;

	mdCreateShader_t				CreateShader;
	mdDeleteShader_t				DeleteShader;
	mdShaderSource_t				ShaderSource;
	mdCompileShader_t				CompileShader;
	mdGetShaderiv_t					GetShaderiv;
	mdGetShaderInfoLog_t			GetShaderInfoLog;
	mdCreateProgram_t				CreateProgram;
	mdDeleteProgram_t				DeleteProgram;
	mdAttachShader_t				AttachShader;
	mdBindAttribLocation_t			BindAttribLocation;
	mdLinkProgram_t					LinkProgram;
	mdGetProgramiv_t				GetProgramiv;
	mdGetProgramInfoLog_t			GetProgramInfoLog;
	mdUseProgram_t					UseProgram;
	mdGetUniformLocation_t			GetUniformLocation;
	mdUniform1i_t					Uniform1i;
	mdUniform2f_t					Uniform2f;
	mdUniform3f_t					Uniform3f;
	mdUniform4f_t					Uniform4f;
	mdUniform4fv_t					Uniform4fv;
	mdUniformMatrix4fv_t			UniformMatrix4fv;
} mdgl;

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_meshDecals( "r_meshDecals", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Doom Eternal style mesh decals: lit decal geometry (polygonOffset + sort decal materials) is blended into the diffuse, normal and specular of the surface below before lighting, instead of being drawn in every light pass. 0 = original decal rendering" );
idCVar r_meshDecalDepthTolerance( "r_meshDecalDepthTolerance", "0.5", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Mesh decals: how far (in world units) a decal pixel may be from the visible surface and still be applied to it" );
idCVar r_meshDecalDepthScale( "r_meshDecalDepthScale", "0.002", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Mesh decals: additional depth tolerance as a fraction of the view distance (depth buffer precision drops with distance)" );
idCVar r_showMeshDecals( "r_showMeshDecals", "0", CVAR_RENDERER | CVAR_INTEGER, "Mesh decals debug: 1 = print per view statistics, 2 = tint the decal coverage of receivers green", 0, 2 );

/*
=================================================================================

GLSL sources

=================================================================================
*/

// Decal pass: rasterizes one mesh decal into the three decal buffer targets.
static const char *mdDecalVertexShader =
	"#version 110\n"
	"attribute vec4 a_st;\n"			// bound to attribute 8, like the ARB interaction programs
	"attribute vec3 a_tangent0;\n"		// 9
	"attribute vec3 a_tangent1;\n"		// 10
	"attribute vec3 a_normal;\n"		// 11
	"uniform mat4 u_modelMatrix;\n"		// local -> world
	"uniform vec4 u_bumpMatrix[2];\n"
	"uniform vec4 u_diffuseMatrix[2];\n"
	"uniform vec4 u_specularMatrix[2];\n"
	"uniform vec4 u_maskMatrix[2];\n"
	"uniform vec4 u_colorModulate;\n"
	"uniform vec4 u_colorAdd;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec4 v_specularMaskUV;\n"
	"varying vec4 v_color;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	"void main() {\n"
	// same transform as the fixed function depth fill, so the coplanar test compares like with like
	"	gl_Position = ftransform();\n"
	"	vec4 st = vec4( a_st.xy, 0.0, 1.0 );\n"
	"	v_bumpDiffuseUV = vec4( dot( st, u_bumpMatrix[0] ), dot( st, u_bumpMatrix[1] ),\n"
	"		dot( st, u_diffuseMatrix[0] ), dot( st, u_diffuseMatrix[1] ) );\n"
	"	v_specularMaskUV = vec4( dot( st, u_specularMatrix[0] ), dot( st, u_specularMatrix[1] ),\n"
	"		dot( st, u_maskMatrix[0] ), dot( st, u_maskMatrix[1] ) );\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"	mat3 m = mat3( u_modelMatrix[0].xyz, u_modelMatrix[1].xyz, u_modelMatrix[2].xyz );\n"
	"	v_tangent0 = m * a_tangent0;\n"
	"	v_tangent1 = m * a_tangent1;\n"
	"	v_normal = m * a_normal;\n"
	"}\n";

static const char *mdDecalFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_bumpMap;\n"
	"uniform sampler2D u_diffuseMap;\n"
	"uniform sampler2D u_specularMap;\n"
	"uniform sampler2D u_maskMap;\n"
	"uniform sampler2D u_sceneDepth;\n"
	"uniform vec2 u_depthScale;\n"		// 1 / size of the scene depth texture
	"uniform vec2 u_depthParms;\n"		// projection matrix [10] and [14]
	"uniform vec2 u_tolerance;\n"		// world units, fraction of the view distance
	"uniform vec4 u_diffuseColor;\n"	// stage colors, clamped like R_SetDrawInteraction()
	"uniform vec3 u_specularColor;\n"
	"uniform vec3 u_coverage;\n"		// x = 0 solid, 1 alpha tested, 2 blended; y = alpha test reference; z = alpha of the alpha tested stage
	"uniform vec3 u_layers;\n"			// x = has bump stage, y = has diffuse stage, z = has specular stage
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec4 v_specularMaskUV;\n"
	"varying vec4 v_color;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	// window depth -> view distance, for the infinite far plane projection of the engine
	"float ViewDistance( float depth ) {\n"
	"	float d = depth * 2.0 - 1.0 + u_depthParms.x;\n"
	"	return d < -1.0e-6 ? u_depthParms.y / d : 1.0e30;\n"
	"}\n"
	"void main() {\n"
	// the decal must lie on the visible surface (idTech 7: depth bias, decals need to be coplanar);
	// this also rejects decal pixels hidden behind other geometry
	"	float sceneDist = ViewDistance( texture2D( u_sceneDepth, gl_FragCoord.xy * u_depthScale ).r );\n"
	"	float decalDist = ViewDistance( gl_FragCoord.z );\n"
	"	if ( abs( decalDist - sceneDist ) > u_tolerance.x + u_tolerance.y * sceneDist ) {\n"
	"		discard;\n"
	"	}\n"
	"	vec4 albedo = texture2D( u_diffuseMap, v_bumpDiffuseUV.zw ) * u_diffuseColor * v_color;\n"
	"	float coverage = 1.0;\n"
	"	if ( u_coverage.x > 1.5 ) {\n"
	"		coverage = clamp( albedo.a, 0.0, 1.0 );\n"
	"	} else if ( u_coverage.x > 0.5 ) {\n"
	// same test as the alpha tested depth fill: GL_GREATER against the stage's alpha test register
	"		coverage = texture2D( u_maskMap, v_specularMaskUV.zw ).a * u_coverage.z > u_coverage.y ? 1.0 : 0.0;\n"
	"	}\n"
	"	if ( coverage <= 0.0 ) {\n"
	"		discard;\n"
	"	}\n"
	"	vec4 bump = texture2D( u_bumpMap, v_bumpDiffuseUV.xy );\n"
	"	vec3 n = vec3( bump.a, bump.g, bump.b ) * 2.0 - 1.0;\n"	// x is stored in alpha
	"	vec3 worldNormal = normalize( normalize( v_tangent0 ) * n.x + normalize( v_tangent1 ) * n.y + normalize( v_normal ) * n.z );\n"
	"	vec3 specular = texture2D( u_specularMap, v_specularMaskUV.xy ).rgb * u_specularColor * u_layers.z;\n"
	"	gl_FragData[0] = vec4( albedo.rgb * u_layers.y, coverage * u_layers.y );\n"
	"	gl_FragData[1] = vec4( worldNormal * 0.5 + 0.5, coverage * u_layers.x );\n"
	"	gl_FragData[2] = vec4( specular, coverage );\n"
	"}\n";

// Receiver: the stock interaction (interaction.vfp) math, with the decal buffer blended into the
// surface's diffuse, normal and specular before lighting.
static const char *mdReceiverVertexShader =
	"#version 110\n"
	"attribute vec4 a_st;\n"
	"attribute vec3 a_tangent0;\n"
	"attribute vec3 a_tangent1;\n"
	"attribute vec3 a_normal;\n"
	"uniform vec4 u_lightOrigin;\n"		// local space
	"uniform vec4 u_viewOrigin;\n"		// local space
	"uniform vec4 u_lightProject[4];\n"	// S, T, Q, falloff S (local space, light texture matrix baked in)
	"uniform vec4 u_bumpMatrix[2];\n"
	"uniform vec4 u_diffuseMatrix[2];\n"
	"uniform vec4 u_specularMatrix[2];\n"
	"uniform vec4 u_colorModulate;\n"
	"uniform vec4 u_colorAdd;\n"
	"uniform mat4 u_modelMatrix;\n"		// local -> world, for the world space decal normals
	"varying vec3 v_lightVec;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec3 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec4 v_color;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	"void main() {\n"
	// position invariant with the depth fill pass, which the GL_EQUAL depth test relies on
	"	gl_Position = ftransform();\n"
	"	vec4 pos = gl_Vertex;\n"
	"	vec4 st = vec4( a_st.xy, 0.0, 1.0 );\n"
	"	vec3 L = u_lightOrigin.xyz - pos.xyz;\n"
	"	v_lightVec = vec3( dot( a_tangent0, L ), dot( a_tangent1, L ), dot( a_normal, L ) );\n"
	"	vec3 V = u_viewOrigin.xyz - pos.xyz;\n"
	"	vec3 H = L * inversesqrt( max( dot( L, L ), 1.0e-12 ) ) + V * inversesqrt( max( dot( V, V ), 1.0e-12 ) );\n"
	"	v_halfAngle = vec3( dot( a_tangent0, H ), dot( a_tangent1, H ), dot( a_normal, H ) );\n"
	"	v_lightProj = vec3( dot( pos, u_lightProject[0] ), dot( pos, u_lightProject[1] ), dot( pos, u_lightProject[2] ) );\n"
	"	v_falloff = dot( pos, u_lightProject[3] );\n"
	"	v_bumpDiffuseUV = vec4( dot( st, u_bumpMatrix[0] ), dot( st, u_bumpMatrix[1] ),\n"
	"		dot( st, u_diffuseMatrix[0] ), dot( st, u_diffuseMatrix[1] ) );\n"
	"	v_specularUV = vec2( dot( st, u_specularMatrix[0] ), dot( st, u_specularMatrix[1] ) );\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"	mat3 m = mat3( u_modelMatrix[0].xyz, u_modelMatrix[1].xyz, u_modelMatrix[2].xyz );\n"
	"	v_tangent0 = m * a_tangent0;\n"
	"	v_tangent1 = m * a_tangent1;\n"
	"	v_normal = m * a_normal;\n"
	"}\n";

static const char *mdReceiverFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_bumpMap;\n"
	"uniform sampler2D u_diffuseMap;\n"
	"uniform sampler2D u_specularMap;\n"
	"uniform sampler2D u_specularTable;\n"
	"uniform sampler2D u_lightImage;\n"
	"uniform sampler2D u_lightFalloff;\n"
	"uniform sampler2D u_decalAlbedo;\n"
	"uniform sampler2D u_decalNormal;\n"
	"uniform sampler2D u_decalSpecular;\n"
	"uniform vec4 u_diffuseColor;\n"	// surface stage colors (the light color is separate)
	"uniform vec4 u_specularColor;\n"
	"uniform vec4 u_lightColor;\n"
	"uniform vec4 u_bufferScale;\n"		// xy = window position of the view, zw = 1 / decal buffer size
	"uniform vec4 u_gammaBrightness;\n"	// xyz = brightness, w = 1 / gamma
	"uniform vec4 u_options;\n"			// x = gamma in shader, y = clamp the pass, z = ambient light, w = debug tint
	"uniform vec3 u_ambientVector;\n"	// tangent space light vector of ambient lights (_ambient cube map)
	"varying vec3 v_lightVec;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec3 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec4 v_color;\n"
	"varying vec3 v_tangent0;\n"
	"varying vec3 v_tangent1;\n"
	"varying vec3 v_normal;\n"
	"void main() {\n"
	"	vec4 bump = texture2D( u_bumpMap, v_bumpDiffuseUV.xy );\n"
	"	vec3 localNormal = vec3( bump.a, bump.g, bump.b ) * 2.0 - 1.0;\n"	// x is stored in alpha
	"	vec4 surfDiffuse = texture2D( u_diffuseMap, v_bumpDiffuseUV.zw ) * u_diffuseColor;\n"
	"	vec4 surfSpecular = texture2D( u_specularMap, v_specularUV ) * u_specularColor;\n"
	// blend the decal layers over the material inputs (the targets hold premultiplied colors)
	"	vec2 duv = ( gl_FragCoord.xy - u_bufferScale.xy ) * u_bufferScale.zw;\n"
	"	vec4 decalAlbedo = texture2D( u_decalAlbedo, duv );\n"
	"	vec4 decalNormal = texture2D( u_decalNormal, duv );\n"
	"	vec4 decalSpecular = texture2D( u_decalSpecular, duv );\n"
	"	surfDiffuse.rgb = surfDiffuse.rgb * ( 1.0 - decalAlbedo.a ) + decalAlbedo.rgb;\n"
	"	surfSpecular.rgb = surfSpecular.rgb * ( 1.0 - decalSpecular.a ) + decalSpecular.rgb;\n"
	"	if ( decalNormal.a > 0.002 ) {\n"
	"		vec3 n = decalNormal.rgb / decalNormal.a * 2.0 - 1.0;\n"
	"		vec3 decalTS = normalize( vec3( dot( n, normalize( v_tangent0 ) ), dot( n, normalize( v_tangent1 ) ), dot( n, normalize( v_normal ) ) ) );\n"
	"		localNormal = mix( localNormal, decalTS, decalNormal.a );\n"
	"	}\n"
	// the stock program: N.L through the normalization (or _ambient) cube map, light projection x falloff
	"	vec3 L = u_options.z > 0.5 ? u_ambientVector : normalize( v_lightVec );\n"
	"	vec4 attenuation = dot( L, localNormal ) * texture2DProj( u_lightImage, v_lightProj )\n"
	"		* texture2D( u_lightFalloff, vec2( v_falloff, 0.5 ) );\n"
	"	float NdotH = dot( normalize( v_halfAngle ), localNormal );\n"
	"	vec4 specular = texture2D( u_specularTable, vec2( NdotH, 0.5 ) ) * surfSpecular * 2.0;\n"
	"	vec4 c = ( surfDiffuse + specular ) * u_lightColor * attenuation * v_color;\n"
	// each light is its own pass in the original: clamp (8 bit / MUL_SAT) and gamma per pass
	"	c = max( c, 0.0 );\n"
	"	if ( u_options.y > 0.5 ) {\n"
	"		c = min( c, 1.0 );\n"
	"	}\n"
	"	if ( u_options.x > 0.5 ) {\n"
	"		vec3 g = c.rgb * u_gammaBrightness.xyz;\n"
	"		if ( u_options.y > 0.5 ) {\n"
	"			g = min( g, 1.0 );\n"
	"		}\n"
	"		c.rgb = pow( g, vec3( u_gammaBrightness.w ) );\n"
	"	}\n"
	"	if ( u_options.w > 0.5 ) {\n"
	"		c.g += 0.25 * max( max( decalAlbedo.a, decalNormal.a ), decalSpecular.a );\n"
	"	}\n"
	"	gl_FragColor = c;\n"
	"}\n";

/*
=================================================================================

State

=================================================================================
*/

static const int MD_TILES = 32;				// tile mask resolution in each direction (one bit per tile)
static const int MD_NUM_TARGETS = 3;

// texture units of the decal pass
enum {
	MD_DUNIT_BUMP = 0,
	MD_DUNIT_DIFFUSE,
	MD_DUNIT_SPECULAR,
	MD_DUNIT_MASK,
	MD_DUNIT_DEPTH,
	MD_DNUM_UNITS
};

// texture units of the receiver program
enum {
	MD_RUNIT_BUMP = 0,
	MD_RUNIT_DIFFUSE,
	MD_RUNIT_SPECULAR,
	MD_RUNIT_SPECULAR_TABLE,
	MD_RUNIT_LIGHT,
	MD_RUNIT_FALLOFF,
	MD_RUNIT_DECALS,			// 3 units: albedo, normal, specular
	MD_RNUM_UNITS = MD_RUNIT_DECALS + MD_NUM_TARGETS
};

// one interaction pass of a receiver: the stage walk of RB_CreateSingleDrawInteractions() with the
// light color factored out (it is applied per light stage in the shader)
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
} mdCombo_t;

typedef struct {
	bool		loaded;
	bool		supported;
	bool		programsTried;
	bool		programsOk;

	GLuint		decalProgram;
	GLuint		receiverProgram;

	// decal program uniforms
	GLint		dModelMatrix, dBumpMatrix, dDiffuseMatrix, dSpecularMatrix, dMaskMatrix, dColorModulate, dColorAdd;
	GLint		dDepthScale, dDepthParms, dTolerance, dDiffuseColor, dSpecularColor, dCoverage, dLayers;

	// receiver program uniforms
	GLint		rLightOrigin, rViewOrigin, rLightProject, rBumpMatrix, rDiffuseMatrix, rSpecularMatrix;
	GLint		rColorModulate, rColorAdd, rModelMatrix;
	GLint		rDiffuseColor, rSpecularColor, rLightColor, rBufferScale, rGammaBrightness, rOptions, rAmbientVector;

	// decal buffer
	GLuint		fbo;
	GLuint		targets[MD_NUM_TARGETS];
	int			targetWidth, targetHeight;
	bool		targetsFailed;

	// current view
	bool		viewActive;			// decal surfaces are taken out of the original passes
	bool		viewHasDecals;		// the decal buffer holds at least one decal
	int			viewWidth, viewHeight;
	unsigned int tileRows[MD_TILES];
	int			numDecals;
	int			numReceivers;
} mdState_t;

static mdState_t md;

/*
=================================================================================

Helpers

=================================================================================
*/

static void *MD_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define MD_LOAD( member, name, alt ) \
	mdgl.member = ( md##member##_t )MD_GetProc( name, alt ); \
	if ( !mdgl.member ) { missing = name; }

static void MD_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &mdgl, 0, sizeof( mdgl ) );

	MD_LOAD( GenFramebuffers, "glGenFramebuffers", "glGenFramebuffersEXT" );
	MD_LOAD( DeleteFramebuffers, "glDeleteFramebuffers", "glDeleteFramebuffersEXT" );
	MD_LOAD( BindFramebuffer, "glBindFramebuffer", "glBindFramebufferEXT" );
	MD_LOAD( FramebufferTexture2D, "glFramebufferTexture2D", "glFramebufferTexture2DEXT" );
	MD_LOAD( CheckFramebufferStatus, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT" );
	MD_LOAD( DrawBuffers, "glDrawBuffers", "glDrawBuffersARB" );
	MD_LOAD( BlendFuncSeparate, "glBlendFuncSeparate", "glBlendFuncSeparateEXT" );

	MD_LOAD( CreateShader, "glCreateShader", NULL );
	MD_LOAD( DeleteShader, "glDeleteShader", NULL );
	MD_LOAD( ShaderSource, "glShaderSource", NULL );
	MD_LOAD( CompileShader, "glCompileShader", NULL );
	MD_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	MD_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	MD_LOAD( CreateProgram, "glCreateProgram", NULL );
	MD_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	MD_LOAD( AttachShader, "glAttachShader", NULL );
	MD_LOAD( BindAttribLocation, "glBindAttribLocation", NULL );
	MD_LOAD( LinkProgram, "glLinkProgram", NULL );
	MD_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	MD_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	MD_LOAD( UseProgram, "glUseProgram", NULL );
	MD_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	MD_LOAD( Uniform1i, "glUniform1i", NULL );
	MD_LOAD( Uniform2f, "glUniform2f", NULL );
	MD_LOAD( Uniform3f, "glUniform3f", NULL );
	MD_LOAD( Uniform4f, "glUniform4f", NULL );
	MD_LOAD( Uniform4fv, "glUniform4fv", NULL );
	MD_LOAD( UniformMatrix4fv, "glUniformMatrix4fv", NULL );

	GLint maxDrawBuffers = 0;
	if ( !missing ) {
		qglGetIntegerv( MD_GL_MAX_DRAW_BUFFERS, &maxDrawBuffers );
	}

	md.loaded = true;
	md.supported = ( missing == NULL ) && glConfig.glVersion >= 2.0f
		&& glConfig.ARBVertexProgramAvailable && glConfig.ARBFragmentProgramAvailable
		&& glConfig.maxTextureImageUnits >= MD_RNUM_UNITS
		&& maxDrawBuffers >= MD_NUM_TARGETS;

	if ( missing ) {
		common->Printf( "Mesh decals unavailable: missing %s\n", missing );
	} else if ( !md.supported ) {
		common->Printf( "Mesh decals unavailable: needs OpenGL 2.0, %d draw buffers and %d texture image units\n",
			MD_NUM_TARGETS, MD_RNUM_UNITS );
	} else {
		common->Printf( "Mesh decals available (r_meshDecals)\n" );
	}
}

// binds a raw GL texture and invalidates the engine's texture cache for that unit,
// so the next idImage::Bind() on it really rebinds
static void MD_BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
	backEnd.glState.currenttmu = unit;
}

// selects a unit below MAX_MULTITEXTURE_UNITS for idImage::Bind()
static void MD_SelectUnit( int unit ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	backEnd.glState.currenttmu = unit;
}

static GLuint MD_CompileShader( GLenum type, const char *source, const char *name ) {
	GLuint shader = mdgl.CreateShader( type );
	mdgl.ShaderSource( shader, 1, &source, NULL );
	mdgl.CompileShader( shader );
	GLint ok = 0;
	mdgl.GetShaderiv( shader, MD_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		mdgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_meshDecals: %s failed to compile:\n%s", name, log );
		mdgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static GLuint MD_LinkProgram( const char *vsSource, const char *fsSource, const char *name ) {
	GLuint vs = MD_CompileShader( MD_GL_VERTEX_SHADER, vsSource, name );
	GLuint fs = MD_CompileShader( MD_GL_FRAGMENT_SHADER, fsSource, name );
	if ( !vs || !fs ) {
		if ( vs ) {
			mdgl.DeleteShader( vs );
		}
		if ( fs ) {
			mdgl.DeleteShader( fs );
		}
		return 0;
	}
	GLuint prog = mdgl.CreateProgram();
	mdgl.AttachShader( prog, vs );
	mdgl.AttachShader( prog, fs );
	// same generic attribute slots as the ARB interaction path, so the vertex setup is shared
	mdgl.BindAttribLocation( prog, 8, "a_st" );
	mdgl.BindAttribLocation( prog, 9, "a_tangent0" );
	mdgl.BindAttribLocation( prog, 10, "a_tangent1" );
	mdgl.BindAttribLocation( prog, 11, "a_normal" );
	mdgl.LinkProgram( prog );
	// the program keeps the shaders alive
	mdgl.DeleteShader( vs );
	mdgl.DeleteShader( fs );
	GLint ok = 0;
	mdgl.GetProgramiv( prog, MD_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		mdgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_meshDecals: %s failed to link:\n%s", name, log );
		mdgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}

static bool MD_CreatePrograms( void ) {
	if ( md.programsTried ) {
		return md.programsOk;
	}
	md.programsTried = true;

	md.decalProgram = MD_LinkProgram( mdDecalVertexShader, mdDecalFragmentShader, "mesh decal pass shader" );
	md.receiverProgram = MD_LinkProgram( mdReceiverVertexShader, mdReceiverFragmentShader, "mesh decal receiver shader" );
	if ( !md.decalProgram || !md.receiverProgram ) {
		if ( md.decalProgram ) {
			mdgl.DeleteProgram( md.decalProgram );
		}
		if ( md.receiverProgram ) {
			mdgl.DeleteProgram( md.receiverProgram );
		}
		md.decalProgram = md.receiverProgram = 0;
		common->Warning( "r_meshDecals: using the original decal rendering" );
		return false;
	}

	GLuint p = md.decalProgram;
	mdgl.UseProgram( p );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_bumpMap" ), MD_DUNIT_BUMP );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_diffuseMap" ), MD_DUNIT_DIFFUSE );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_specularMap" ), MD_DUNIT_SPECULAR );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_maskMap" ), MD_DUNIT_MASK );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_sceneDepth" ), MD_DUNIT_DEPTH );
	md.dModelMatrix = mdgl.GetUniformLocation( p, "u_modelMatrix" );
	md.dBumpMatrix = mdgl.GetUniformLocation( p, "u_bumpMatrix" );
	md.dDiffuseMatrix = mdgl.GetUniformLocation( p, "u_diffuseMatrix" );
	md.dSpecularMatrix = mdgl.GetUniformLocation( p, "u_specularMatrix" );
	md.dMaskMatrix = mdgl.GetUniformLocation( p, "u_maskMatrix" );
	md.dColorModulate = mdgl.GetUniformLocation( p, "u_colorModulate" );
	md.dColorAdd = mdgl.GetUniformLocation( p, "u_colorAdd" );
	md.dDepthScale = mdgl.GetUniformLocation( p, "u_depthScale" );
	md.dDepthParms = mdgl.GetUniformLocation( p, "u_depthParms" );
	md.dTolerance = mdgl.GetUniformLocation( p, "u_tolerance" );
	md.dDiffuseColor = mdgl.GetUniformLocation( p, "u_diffuseColor" );
	md.dSpecularColor = mdgl.GetUniformLocation( p, "u_specularColor" );
	md.dCoverage = mdgl.GetUniformLocation( p, "u_coverage" );
	md.dLayers = mdgl.GetUniformLocation( p, "u_layers" );

	p = md.receiverProgram;
	mdgl.UseProgram( p );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_bumpMap" ), MD_RUNIT_BUMP );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_diffuseMap" ), MD_RUNIT_DIFFUSE );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_specularMap" ), MD_RUNIT_SPECULAR );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_specularTable" ), MD_RUNIT_SPECULAR_TABLE );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_lightImage" ), MD_RUNIT_LIGHT );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_lightFalloff" ), MD_RUNIT_FALLOFF );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_decalAlbedo" ), MD_RUNIT_DECALS + 0 );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_decalNormal" ), MD_RUNIT_DECALS + 1 );
	mdgl.Uniform1i( mdgl.GetUniformLocation( p, "u_decalSpecular" ), MD_RUNIT_DECALS + 2 );
	md.rLightOrigin = mdgl.GetUniformLocation( p, "u_lightOrigin" );
	md.rViewOrigin = mdgl.GetUniformLocation( p, "u_viewOrigin" );
	md.rLightProject = mdgl.GetUniformLocation( p, "u_lightProject" );
	md.rBumpMatrix = mdgl.GetUniformLocation( p, "u_bumpMatrix" );
	md.rDiffuseMatrix = mdgl.GetUniformLocation( p, "u_diffuseMatrix" );
	md.rSpecularMatrix = mdgl.GetUniformLocation( p, "u_specularMatrix" );
	md.rColorModulate = mdgl.GetUniformLocation( p, "u_colorModulate" );
	md.rColorAdd = mdgl.GetUniformLocation( p, "u_colorAdd" );
	md.rModelMatrix = mdgl.GetUniformLocation( p, "u_modelMatrix" );
	md.rDiffuseColor = mdgl.GetUniformLocation( p, "u_diffuseColor" );
	md.rSpecularColor = mdgl.GetUniformLocation( p, "u_specularColor" );
	md.rLightColor = mdgl.GetUniformLocation( p, "u_lightColor" );
	md.rBufferScale = mdgl.GetUniformLocation( p, "u_bufferScale" );
	md.rGammaBrightness = mdgl.GetUniformLocation( p, "u_gammaBrightness" );
	md.rOptions = mdgl.GetUniformLocation( p, "u_options" );
	md.rAmbientVector = mdgl.GetUniformLocation( p, "u_ambientVector" );

	mdgl.UseProgram( 0 );

	md.programsOk = true;
	return true;
}

static void MD_FreeTargets( void ) {
	for ( int i = 0; i < MD_NUM_TARGETS; i++ ) {
		if ( md.targets[i] ) {
			qglDeleteTextures( 1, &md.targets[i] );
			md.targets[i] = 0;
		}
	}
	if ( md.fbo ) {
		mdgl.DeleteFramebuffers( 1, &md.fbo );
		md.fbo = 0;
	}
	md.targetWidth = md.targetHeight = 0;
}

// the decal buffer grows to the largest view seen, so subviews of different sizes don't reallocate it
static bool MD_EnsureTargets( int width, int height ) {
	if ( md.fbo && width <= md.targetWidth && height <= md.targetHeight ) {
		return true;
	}
	if ( md.targetsFailed ) {
		return false;
	}
	const int newWidth = Max( width, md.targetWidth );
	const int newHeight = Max( height, md.targetHeight );
	MD_FreeTargets();

	GLint prevFbo = 0;
	qglGetIntegerv( MD_GL_FRAMEBUFFER_BINDING, &prevFbo );

	qglActiveTextureARB( GL_TEXTURE0_ARB );
	for ( int i = 0; i < MD_NUM_TARGETS; i++ ) {
		qglGenTextures( 1, &md.targets[i] );
		qglBindTexture( GL_TEXTURE_2D, md.targets[i] );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, MD_GL_CLAMP_TO_EDGE );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, MD_GL_CLAMP_TO_EDGE );
		qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, newWidth, newHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	}
	backEnd.glState.tmu[0].current2DMap = -1;

	mdgl.GenFramebuffers( 1, &md.fbo );
	mdgl.BindFramebuffer( MD_GL_FRAMEBUFFER, md.fbo );
	for ( int i = 0; i < MD_NUM_TARGETS; i++ ) {
		mdgl.FramebufferTexture2D( MD_GL_FRAMEBUFFER, MD_GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, md.targets[i], 0 );
	}
	const GLenum buffers[MD_NUM_TARGETS] = { MD_GL_COLOR_ATTACHMENT0, MD_GL_COLOR_ATTACHMENT0 + 1, MD_GL_COLOR_ATTACHMENT0 + 2 };
	mdgl.DrawBuffers( MD_NUM_TARGETS, buffers );
	const bool complete = mdgl.CheckFramebufferStatus( MD_GL_FRAMEBUFFER ) == MD_GL_FRAMEBUFFER_COMPLETE;
	mdgl.BindFramebuffer( MD_GL_FRAMEBUFFER, (GLuint)prevFbo );

	if ( !complete ) {
		common->Warning( "r_meshDecals: the decal buffer framebuffer is incomplete, using the original decal rendering" );
		MD_FreeTargets();
		md.targetsFailed = true;
		return false;
	}
	md.targetWidth = newWidth;
	md.targetHeight = newHeight;
	return true;
}

static bool MD_Ready( void ) {
	if ( !md.loaded ) {
		MD_LoadEntryPoints();
	}
	return md.supported && MD_CreatePrograms();
}

// rectangles are relative to the view's viewport, like drawSurf_t::scissorRect
static void MD_TileRange( const idScreenRect &rect, int &x0, int &y0, int &x1, int &y1 ) {
	const int w = Max( 1, md.viewWidth );
	const int h = Max( 1, md.viewHeight );
	x0 = idMath::ClampInt( 0, MD_TILES - 1, rect.x1 * MD_TILES / w );
	x1 = idMath::ClampInt( 0, MD_TILES - 1, rect.x2 * MD_TILES / w );
	y0 = idMath::ClampInt( 0, MD_TILES - 1, rect.y1 * MD_TILES / h );
	y1 = idMath::ClampInt( 0, MD_TILES - 1, rect.y2 * MD_TILES / h );
}

static void MD_MarkTiles( const idScreenRect &rect ) {
	if ( rect.IsEmpty() ) {
		return;
	}
	int x0, y0, x1, y1;
	MD_TileRange( rect, x0, y0, x1, y1 );
	const unsigned int bits = ( x1 - x0 == 31 ) ? 0xffffffffu : ( ( ( 1u << ( x1 - x0 + 1 ) ) - 1u ) << x0 );
	for ( int y = y0; y <= y1; y++ ) {
		md.tileRows[y] |= bits;
	}
}

/*
=================================================================================

Classification

=================================================================================
*/

/*
==================
R_MeshDecals_IsDecalMaterial

True for lit decal materials that the mesh decal pass replaces.
==================
*/
bool R_MeshDecals_IsDecalMaterial( const idMaterial *material ) {
	if ( !material ) {
		return false;
	}
	const int mode = material->GetMeshDecalMode();
	if ( mode < 0 ) {
		return false;
	}
	// only materials that receive light passes in the original renderer
	if ( !material->IsDrawn() || !material->ReceivesLighting() ) {
		return false;
	}
	// geometry the decal pass can't represent (or that has its own interaction shader)
	if ( material->Deform() != DFRM_NONE || material->HasGui() || material->GetSort() == SS_SUBVIEW
		|| material->GetSort() >= SS_POST_PROCESS || material->GetVirtualTexture() ) {
		return false;
	}
	if ( mode > 0 ) {
		return true;
	}
	return material->TestMaterialFlag( MF_POLYGONOFFSET ) && material->GetSort() == SS_DECAL;
}

static bool MD_IsDecalSurface( const drawSurf_t *surf ) {
	if ( !surf || !surf->space ) {
		return false;
	}
	// the decal pass compares against the normal depth range: leave depth hacked spaces (view weapons) alone
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	return R_MeshDecals_IsDecalMaterial( surf->material );
}

/*
==================
RB_MeshDecals_SkipSurface

True for decal surfaces of this view: they are drawn by the decal pass and must not be drawn by the
depth fill or any light pass.
==================
*/
bool RB_MeshDecals_SkipSurface( const drawSurf_t *surf ) {
	return md.viewActive && MD_IsDecalSurface( surf );
}

/*
==================
RB_MeshDecals_RectHasDecals

True if the (viewport relative) rectangle overlaps a tile the decal pass drew into.
==================
*/
bool RB_MeshDecals_RectHasDecals( const idScreenRect &rect ) {
	if ( !md.viewHasDecals || rect.IsEmpty() ) {
		return false;
	}
	int x0, y0, x1, y1;
	MD_TileRange( rect, x0, y0, x1, y1 );
	const unsigned int bits = ( x1 - x0 == 31 ) ? 0xffffffffu : ( ( ( 1u << ( x1 - x0 + 1 ) ) - 1u ) << x0 );
	for ( int y = y0; y <= y1; y++ ) {
		if ( md.tileRows[y] & bits ) {
			return true;
		}
	}
	return false;
}

/*
==================
RB_MeshDecals_IsReceiver

True for opaque / perforated lit surfaces of this view that may be under a mesh decal. Their light
interactions are drawn by RB_MeshDecals_CreateDrawInteractions() instead of the ARB program.
==================
*/
bool RB_MeshDecals_IsReceiver( const drawSurf_t *surf ) {
	if ( !md.viewHasDecals || !surf || !surf->material || !surf->space ) {
		return false;
	}
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	const idMaterial *material = surf->material;
	if ( material->Coverage() == MC_TRANSLUCENT || !material->ReceivesLighting() || material->GetVirtualTexture() ) {
		return false;
	}
	if ( MD_IsDecalSurface( surf ) ) {
		return false;
	}
	return RB_MeshDecals_RectHasDecals( surf->scissorRect );
}

/*
=================================================================================

Decal pass

=================================================================================
*/

// defined in tr_render.cpp, used there by RB_CreateSingleDrawInteractions()
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

static void MD_SetVertexColor( GLint modulateLoc, GLint addLoc, stageVertexColor_t vertexColor ) {
	static const float zero[4] = { 0, 0, 0, 0 };
	static const float one[4] = { 1, 1, 1, 1 };
	static const float negOne[4] = { -1, -1, -1, -1 };

	switch ( vertexColor ) {
		case SVC_MODULATE:
			mdgl.Uniform4fv( modulateLoc, 1, one );
			mdgl.Uniform4fv( addLoc, 1, zero );
			break;
		case SVC_INVERSE_MODULATE:
			mdgl.Uniform4fv( modulateLoc, 1, negOne );
			mdgl.Uniform4fv( addLoc, 1, one );
			break;
		default:
			mdgl.Uniform4fv( modulateLoc, 1, zero );
			mdgl.Uniform4fv( addLoc, 1, one );
			break;
	}
}

static void MD_SetVertexPointers( const srfTriangles_t *tri ) {
	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
	qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
	qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
	qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
	qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
}

static void MD_EnableInteractionArrays( bool enable ) {
	for ( int i = 8; i <= 11; i++ ) {
		if ( enable ) {
			qglEnableVertexAttribArrayARB( i );
		} else {
			qglDisableVertexAttribArrayARB( i );
		}
	}
	if ( enable ) {
		qglEnableClientState( GL_COLOR_ARRAY );
	} else {
		qglDisableClientState( GL_COLOR_ARRAY );
	}
}

/*
==================
MD_DrawDecal

Draws one decal surface into the decal buffer. The first active bump, diffuse and specular stages
are the decal layers; the coverage follows how the original depth fill treated the material.
Returns false if the surface had nothing to draw.
==================
*/
static bool MD_DrawDecal( const drawSurf_t *surf ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	const srfTriangles_t *tri = surf->geo;

	if ( !tri || !tri->numIndexes || !tri->ambientCache || !regs ) {
		return false;
	}

	idImage *bump = NULL, *diffuse = NULL, *specular = NULL, *mask = NULL;
	idVec4 bumpMatrix[2], diffuseMatrix[2], specularMatrix[2], maskMatrix[2];
	idVec4 diffuseColor( 1, 1, 1, 1 ), specularColor( 0, 0, 0, 0 );
	stageVertexColor_t vertexColor = SVC_IGNORE;
	float maskAlpha = 1.0f, maskRef = 0.0f;

	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( !regs[ stage->conditionRegister ] ) {
			continue;
		}
		switch ( stage->lighting ) {
			case SL_BUMP:
				if ( !bump ) {
					R_SetDrawInteraction( stage, regs, &bump, bumpMatrix, NULL );
				}
				break;
			case SL_DIFFUSE:
				if ( !diffuse ) {
					R_SetDrawInteraction( stage, regs, &diffuse, diffuseMatrix, diffuseColor.ToFloatPtr() );
					vertexColor = stage->vertexColor;
				}
				break;
			case SL_SPECULAR:
				if ( !specular ) {
					R_SetDrawInteraction( stage, regs, &specular, specularMatrix, specularColor.ToFloatPtr() );
				}
				break;
			default:
				break;
		}
		// the first alpha tested stage gives perforated decals their shape, like in the depth fill
		if ( stage->hasAlphaTest && !mask && stage->texture.image ) {
			R_SetDrawInteraction( stage, regs, &mask, maskMatrix, NULL );
			maskAlpha = regs[ stage->color.registers[3] ];
			maskRef = regs[ stage->alphaTestRegister ];
		}
	}

	if ( !bump && !diffuse && !specular ) {
		return false;
	}

	// coverage: 0 solid, 1 alpha tested, 2 blended by the diffuse alpha
	float coverage = 0.0f;
	if ( material->Coverage() == MC_TRANSLUCENT ) {
		coverage = 2.0f;
	} else if ( material->Coverage() == MC_PERFORATED && mask ) {
		if ( maskAlpha <= 0.0f ) {
			return false;
		}
		coverage = 1.0f;
	}
	if ( !mask ) {
		mask = globalImages->whiteImage;
		maskMatrix[0].Set( 1, 0, 0, 0 );
		maskMatrix[1].Set( 0, 1, 0, 0 );
	}
	if ( !bump || r_skipBump.GetBool() ) {
		bump = globalImages->flatNormalMap;
		bumpMatrix[0].Set( 1, 0, 0, 0 );
		bumpMatrix[1].Set( 0, 1, 0, 0 );
	}
	const bool hasBump = bump != globalImages->flatNormalMap;
	const bool hasDiffuse = diffuse != NULL && !r_skipDiffuse.GetBool();
	const bool hasSpecular = specular != NULL && !r_skipSpecular.GetBool();
	if ( !diffuse ) {
		diffuse = globalImages->whiteImage;
		diffuseMatrix[0].Set( 1, 0, 0, 0 );
		diffuseMatrix[1].Set( 0, 1, 0, 0 );
	}
	if ( !specular ) {
		specular = globalImages->blackImage;
		specularMatrix[0].Set( 1, 0, 0, 0 );
		specularMatrix[1].Set( 0, 1, 0, 0 );
	}

	const viewEntity_t *space = surf->space;
	if ( space != backEnd.currentSpace ) {
		backEnd.currentSpace = space;
		qglLoadMatrixf( space->modelViewMatrix );
	}
	// the decal buffer starts at the view's viewport origin, so the rectangle needs no offset
	if ( r_useScissor.GetBool() ) {
		qglScissor( surf->scissorRect.x1, surf->scissorRect.y1,
			surf->scissorRect.x2 + 1 - surf->scissorRect.x1, surf->scissorRect.y2 + 1 - surf->scissorRect.y1 );
	}
	GL_Cull( material->GetCullType() );

	mdgl.UniformMatrix4fv( md.dModelMatrix, 1, GL_FALSE, space->modelMatrix );
	mdgl.Uniform4fv( md.dBumpMatrix, 2, bumpMatrix[0].ToFloatPtr() );
	mdgl.Uniform4fv( md.dDiffuseMatrix, 2, diffuseMatrix[0].ToFloatPtr() );
	mdgl.Uniform4fv( md.dSpecularMatrix, 2, specularMatrix[0].ToFloatPtr() );
	mdgl.Uniform4fv( md.dMaskMatrix, 2, maskMatrix[0].ToFloatPtr() );
	MD_SetVertexColor( md.dColorModulate, md.dColorAdd, vertexColor );
	mdgl.Uniform4fv( md.dDiffuseColor, 1, diffuseColor.ToFloatPtr() );
	mdgl.Uniform3f( md.dSpecularColor, specularColor[0], specularColor[1], specularColor[2] );
	mdgl.Uniform3f( md.dCoverage, coverage, maskRef, maskAlpha );
	mdgl.Uniform3f( md.dLayers, hasBump ? 1.0f : 0.0f, hasDiffuse ? 1.0f : 0.0f, hasSpecular ? 1.0f : 0.0f );

	MD_SelectUnit( MD_DUNIT_BUMP );
	bump->Bind();
	MD_SelectUnit( MD_DUNIT_DIFFUSE );
	diffuse->Bind();
	MD_SelectUnit( MD_DUNIT_SPECULAR );
	specular->Bind();
	MD_SelectUnit( MD_DUNIT_MASK );
	mask->Bind();

	MD_SetVertexPointers( tri );
	RB_DrawElementsWithCounters( tri );
	return true;
}

/*
==================
RB_MeshDecals_BeginView

Called before the depth fill. Decides if this view uses mesh decals, which takes the decal surfaces
out of the depth fill and the light passes.
==================
*/
void RB_MeshDecals_BeginView( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	md.viewActive = false;
	md.viewHasDecals = false;
	md.numDecals = md.numReceivers = 0;

	if ( !r_meshDecals.GetBool() || !backEnd.viewDef || !backEnd.viewDef->viewEntitys ) {
		return;
	}

	int i;
	for ( i = 0; i < numDrawSurfs; i++ ) {
		if ( MD_IsDecalSurface( drawSurfs[i] ) ) {
			break;
		}
	}
	if ( i == numDrawSurfs ) {
		return;
	}

	if ( !MD_Ready() ) {
		return;
	}

	// glCopyTexSubImage2D can't read the depth of a multisampled window framebuffer; the post
	// processing target resolves itself for the copy (RB_PostProcess_BeginFramebufferCopy)
	GLint fbo = 0;
	qglGetIntegerv( MD_GL_FRAMEBUFFER_BINDING, &fbo );
	if ( fbo == 0 ) {
		GLint sampleBuffers = 0;
		qglGetIntegerv( MD_GL_SAMPLE_BUFFERS, &sampleBuffers );
		if ( sampleBuffers > 0 ) {
			static bool warned = false;
			if ( !warned ) {
				common->Warning( "r_meshDecals: needs r_postProcess 1 or no multisampling to read the scene depth, using the original decal rendering" );
				warned = true;
			}
			return;
		}
	}

	const idScreenRect &viewport = backEnd.viewDef->viewport;
	md.viewWidth = viewport.x2 + 1 - viewport.x1;
	md.viewHeight = viewport.y2 + 1 - viewport.y1;
	if ( md.viewWidth <= 0 || md.viewHeight <= 0 || !MD_EnsureTargets( md.viewWidth, md.viewHeight ) ) {
		return;
	}

	md.viewActive = true;
}

/*
==================
RB_MeshDecals_RenderView

Called right after the depth fill: copies the scene depth and draws all mesh decals of the view into
the decal buffer.
==================
*/
void RB_MeshDecals_RenderView( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	if ( !md.viewActive ) {
		return;
	}
	const viewDef_t *viewDef = backEnd.viewDef;

	memset( md.tileRows, 0, sizeof( md.tileRows ) );

	// the scene depth of the depth fill. RB_STD_FillDepthBuffer() already copied it for soft particles
	// in the same way when depth capture is on.
	const bool depthCaptured = ( r_enableDepthCapture.GetInteger() == 1
		|| ( r_enableDepthCapture.GetInteger() == -1 && r_useSoftParticles.GetBool() ) )
		&& viewDef->renderView.viewID >= 0;
	if ( !depthCaptured ) {
		globalImages->currentDepthImage->CopyDepthbuffer( viewDef->viewport.x1, viewDef->viewport.y1,
			md.viewWidth, md.viewHeight, true );
	}
	idImage *depthImage = globalImages->currentDepthImage;

	// save the state this pass changes
	GLint prevFbo = 0, prevViewport[4], prevScissor[4];
	GLfloat prevClear[4];
	qglGetIntegerv( MD_GL_FRAMEBUFFER_BINDING, &prevFbo );
	qglGetIntegerv( GL_VIEWPORT, prevViewport );
	qglGetIntegerv( GL_SCISSOR_BOX, prevScissor );
	qglGetFloatv( GL_COLOR_CLEAR_VALUE, prevClear );

	mdgl.BindFramebuffer( MD_GL_FRAMEBUFFER, md.fbo );
	qglViewport( 0, 0, md.viewWidth, md.viewHeight );
	qglScissor( 0, 0, md.viewWidth, md.viewHeight );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglDisable( GL_POLYGON_OFFSET_FILL );
	// the decal buffer has no depth attachment: the coplanar test in the shader replaces depth testing.
	// "over" compositing: rgb = src * a + dst * ( 1 - a ), alpha = a + dst alpha * ( 1 - a )
	GL_State( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK | GLS_DEPTHFUNC_ALWAYS );
	mdgl.BlendFuncSeparate( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA );

	// stale texture coordinate pointers of the depth fill must not be read by the draws below
	GL_SelectTexture( 0 );
	qglDisableClientState( GL_TEXTURE_COORD_ARRAY );

	mdgl.UseProgram( md.decalProgram );
	mdgl.Uniform2f( md.dDepthScale, 1.0f / Max( 1, depthImage->uploadWidth ), 1.0f / Max( 1, depthImage->uploadHeight ) );
	mdgl.Uniform2f( md.dDepthParms, viewDef->projectionMatrix[10], viewDef->projectionMatrix[14] );
	mdgl.Uniform2f( md.dTolerance, Max( 0.0f, r_meshDecalDepthTolerance.GetFloat() ), Max( 0.0f, r_meshDecalDepthScale.GetFloat() ) );
	MD_SelectUnit( MD_DUNIT_DEPTH );
	depthImage->Bind();

	MD_EnableInteractionArrays( true );

	const viewEntity_t *prevSpace = backEnd.currentSpace;
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( !MD_IsDecalSurface( surf ) ) {
			continue;
		}
		if ( MD_DrawDecal( surf ) ) {
			MD_MarkTiles( surf->scissorRect );
			md.numDecals++;
		}
	}
	// the main loops reload the matrix only when the space changes, so keep their tracking valid
	if ( backEnd.currentSpace != prevSpace ) {
		backEnd.currentSpace = NULL;
	}

	MD_EnableInteractionArrays( false );
	mdgl.UseProgram( 0 );
	for ( int unit = MD_DNUM_UNITS - 1; unit >= 0; unit-- ) {
		MD_BindTexture( unit, 0 );
	}
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );

	// put the real blend function back in line with the GL_State() cache
	qglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
	backEnd.glState.forceGlState = true;

	mdgl.BindFramebuffer( MD_GL_FRAMEBUFFER, (GLuint)prevFbo );
	qglViewport( prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3] );
	qglScissor( prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3] );
	qglClearColor( prevClear[0], prevClear[1], prevClear[2], prevClear[3] );

	md.viewHasDecals = md.numDecals > 0;
}

/*
=================================================================================

Receivers

=================================================================================
*/

/*
==================
MD_BuildCombos

Mirrors the stage walk of RB_CreateSingleDrawInteractions() for one surface, with the light color
factored out. allowSpecular is false for lights with the nospecular parm, which changes how the
original groups the stages.
==================
*/
static int MD_BuildCombos( const drawSurf_t *surf, bool allowSpecular, mdCombo_t *combos, int maxCombos ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	int numCombos = 0;

	mdCombo_t inter;
	memset( &inter, 0, sizeof( inter ) );
	inter.vertexColor = SVC_IGNORE;

	// RB_SubmittInteraction() without the "would it draw anything" test, which depends on the light
	#define MD_SUBMIT() \
		if ( inter.bump && numCombos < maxCombos ) { \
			mdCombo_t &c = combos[numCombos++]; \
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
				MD_SUBMIT();
				inter.diffuse = NULL;
				inter.specular = NULL;
				R_SetDrawInteraction( stage, regs, &inter.bump, inter.bumpMatrix, NULL );
				break;
			case SL_DIFFUSE:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.diffuse ) {
					MD_SUBMIT();
				}
				R_SetDrawInteraction( stage, regs, &inter.diffuse, inter.diffuseMatrix, inter.diffuseColor.ToFloatPtr() );
				inter.vertexColor = stage->vertexColor;
				break;
			case SL_SPECULAR:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.specular ) {
					MD_SUBMIT();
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
	MD_SUBMIT();
	#undef MD_SUBMIT

	return numCombos;
}

static bool MD_AnyPositive( const idVec4 &a, const float *b ) {
	return a[0] * b[0] > 0.0f || a[1] * b[1] > 0.0f || a[2] * b[2] > 0.0f;
}

/*
==================
MD_DrawReceiver

RB_CreateSingleDrawInteractions() for a receiver surface and the current light, with the receiver
program bound.
==================
*/
static void MD_DrawReceiver( const drawSurf_t *surf ) {
	const viewLight_t *vLight = backEnd.vLight;
	const idMaterial *lightShader = vLight->lightShader;
	const float *lightRegs = vLight->shaderRegisters;

	if ( r_skipInteractions.GetBool() || !surf->geo || !surf->geo->ambientCache ) {
		return;
	}

	// DG: lights nospecular parm, same rules as RB_CreateSingleDrawInteractions()
	const int noSpecVar = r_supportNoSpecular.GetInteger();
	bool allowNoSpecular = ( noSpecVar == 1 );
	if ( noSpecVar == -1 ) {
		allowNoSpecular = tr.allowNoSpecular;
	}
	const bool allowSpecular = !( allowNoSpecular && vLight->lightDef->parms.noSpecular );
	const bool ambient = lightShader->IsAmbientLight();

	mdCombo_t combos[16];
	const int numCombos = MD_BuildCombos( surf, allowSpecular, combos, 16 );
	if ( !numCombos ) {
		return;
	}

	if ( surf->space != backEnd.currentSpace ) {
		backEnd.currentSpace = surf->space;
		qglLoadMatrixf( surf->space->modelViewMatrix );
	}
	if ( r_useScissor.GetBool() && !backEnd.currentScissor.Equals( surf->scissorRect ) ) {
		backEnd.currentScissor = surf->scissorRect;
		qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
			backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
			backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
			backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	}

	idVec4 localLightOrigin, localViewOrigin;
	R_GlobalPointToLocal( surf->space->modelMatrix, vLight->globalLightOrigin, localLightOrigin.ToVec3() );
	R_GlobalPointToLocal( surf->space->modelMatrix, backEnd.viewDef->renderView.vieworg, localViewOrigin.ToVec3() );
	localLightOrigin[3] = 0.0f;
	localViewOrigin[3] = 1.0f;
	mdgl.Uniform4fv( md.rLightOrigin, 1, localLightOrigin.ToFloatPtr() );
	mdgl.Uniform4fv( md.rViewOrigin, 1, localViewOrigin.ToFloatPtr() );
	mdgl.UniformMatrix4fv( md.rModelMatrix, 1, GL_FALSE, surf->space->modelMatrix );

	idPlane baseProject[4];
	for ( int i = 0; i < 4; i++ ) {
		R_GlobalPlaneToLocal( surf->space->modelMatrix, vLight->lightProject[i], baseProject[i] );
	}

	MD_SetVertexPointers( surf->geo );

	for ( int lightStageNum = 0; lightStageNum < lightShader->GetNumStages(); lightStageNum++ ) {
		const shaderStage_t *lightStage = lightShader->GetStage( lightStageNum );
		if ( !lightRegs[ lightStage->conditionRegister ] ) {
			continue;
		}

		idPlane lightProject[4];
		memcpy( lightProject, baseProject, sizeof( lightProject ) );
		if ( lightStage->texture.hasMatrix ) {
			RB_GetShaderTextureMatrix( lightRegs, &lightStage->texture, backEnd.lightTextureMatrix );
			RB_BakeTextureMatrixIntoTexgen( lightProject, backEnd.lightTextureMatrix );
		}

		float lightColor[4];
		lightColor[0] = backEnd.lightScale * lightRegs[ lightStage->color.registers[0] ];
		lightColor[1] = backEnd.lightScale * lightRegs[ lightStage->color.registers[1] ];
		lightColor[2] = backEnd.lightScale * lightRegs[ lightStage->color.registers[2] ];
		lightColor[3] = lightRegs[ lightStage->color.registers[3] ];

		mdgl.Uniform4fv( md.rLightProject, 4, lightProject[0].ToFloatPtr() );
		mdgl.Uniform4fv( md.rLightColor, 1, lightColor );

		MD_SelectUnit( MD_RUNIT_LIGHT );
		lightStage->texture.image->Bind();
		MD_SelectUnit( MD_RUNIT_FALLOFF );
		vLight->falloffImage->Bind();

		for ( int c = 0; c < numCombos; c++ ) {
			const mdCombo_t &combo = combos[c];
			// ambient lights have no specular (RB_SubmittInteraction)
			idImage *specularImage = ambient ? globalImages->blackImage : combo.specular;

			// RB_SubmittInteraction(): skip passes that can't add anything
			const bool diffuseVisible = combo.diffuse != globalImages->blackImage && MD_AnyPositive( combo.diffuseColor, lightColor );
			const bool specularVisible = specularImage != globalImages->blackImage && MD_AnyPositive( combo.specularColor, lightColor );
			if ( !diffuseVisible && !specularVisible ) {
				continue;
			}

			MD_SetVertexColor( md.rColorModulate, md.rColorAdd, combo.vertexColor );
			mdgl.Uniform4fv( md.rBumpMatrix, 2, combo.bumpMatrix[0].ToFloatPtr() );
			mdgl.Uniform4fv( md.rDiffuseMatrix, 2, combo.diffuseMatrix[0].ToFloatPtr() );
			mdgl.Uniform4fv( md.rSpecularMatrix, 2, combo.specularMatrix[0].ToFloatPtr() );
			mdgl.Uniform4fv( md.rDiffuseColor, 1, combo.diffuseColor.ToFloatPtr() );
			mdgl.Uniform4fv( md.rSpecularColor, 1, combo.specularColor.ToFloatPtr() );

			MD_SelectUnit( MD_RUNIT_BUMP );
			combo.bump->Bind();
			MD_SelectUnit( MD_RUNIT_DIFFUSE );
			combo.diffuse->Bind();
			MD_SelectUnit( MD_RUNIT_SPECULAR );
			specularImage->Bind();

			RB_DrawElementsWithCounters( surf->geo );
		}
	}
}

/*
==================
RB_MeshDecals_CreateDrawInteractions

Called by RB_ARB2_CreateDrawInteractions() after its loop, with the same blend / depth state, for the
receivers it skipped. The ARB programs are already disabled.
==================
*/
void RB_MeshDecals_CreateDrawInteractions( const drawSurf_t *surf ) {
	if ( !md.viewHasDecals || !md.receiverProgram ) {
		return;
	}

	mdgl.UseProgram( md.receiverProgram );

	GLint viewport[4];
	qglGetIntegerv( GL_VIEWPORT, viewport );
	mdgl.Uniform4f( md.rBufferScale, (float)viewport[0], (float)viewport[1],
		1.0f / Max( 1, md.targetWidth ), 1.0f / Max( 1, md.targetHeight ) );

	float gammaParm[4];
	R_PostProcess_GetShaderGammaBrightness( gammaParm );
	mdgl.Uniform4fv( md.rGammaBrightness, 1, gammaParm );
	mdgl.Uniform4f( md.rOptions, r_gammaInShader.GetBool() ? 1.0f : 0.0f, R_PostProcess_WantsUnclampedShaders() ? 0.0f : 1.0f,
		backEnd.vLight->lightShader->IsAmbientLight() ? 1.0f : 0.0f, r_showMeshDecals.GetInteger() == 2 ? 1.0f : 0.0f );

	// the stock program reads the light vector of ambient lights from the _ambient cube map, whose
	// texels hold tr.ambientLightVector (x moves to alpha without normal map compression)
	const bool normalCompression = globalImages->image_useNormalCompression.GetInteger() == 1;
	idVec3 ambientVector;
	ambientVector[0] = normalCompression ? (byte)( 255 * tr.ambientLightVector[0] ) / 255.0f : 1.0f;
	ambientVector[1] = (byte)( 255 * tr.ambientLightVector[1] ) / 255.0f;
	ambientVector[2] = (byte)( 255 * tr.ambientLightVector[2] ) / 255.0f;
	ambientVector = ambientVector * 2.0f - idVec3( 1.0f, 1.0f, 1.0f );
	mdgl.Uniform3f( md.rAmbientVector, ambientVector[0], ambientVector[1], ambientVector[2] );

	MD_SelectUnit( MD_RUNIT_SPECULAR_TABLE );
	globalImages->specularTableImage->Bind();
	for ( int i = 0; i < MD_NUM_TARGETS; i++ ) {
		MD_BindTexture( MD_RUNIT_DECALS + i, md.targets[i] );
	}

	MD_EnableInteractionArrays( true );

	for ( ; surf; surf = surf->nextOnLight ) {
		if ( !RB_MeshDecals_IsReceiver( surf ) ) {
			continue;
		}
		const viewEntity_t *space = surf->space;
		if ( space->weaponDepthHack ) {
			RB_EnterWeaponDepthHack();
		}
		if ( space->modelDepthHack ) {
			RB_EnterModelDepthHack( space->modelDepthHack );
		}
		MD_DrawReceiver( surf );
		if ( space->weaponDepthHack || space->modelDepthHack != 0.0f ) {
			RB_LeaveDepthHack();
		}
		md.numReceivers++;
	}

	MD_EnableInteractionArrays( false );
	mdgl.UseProgram( 0 );
	for ( int unit = MD_RNUM_UNITS - 1; unit >= 0; unit-- ) {
		MD_BindTexture( unit, 0 );
	}
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );
}

/*
==================
RB_MeshDecals_BindBuffers

For other interaction shaders (clustered forward): binds the three decal buffer targets to
firstUnit .. firstUnit + 2 and returns 1 / target size, or returns false if the view has no decals.
==================
*/
bool RB_MeshDecals_BindBuffers( int firstUnit, float invSize[2] ) {
	if ( !md.viewHasDecals ) {
		return false;
	}
	for ( int i = 0; i < MD_NUM_TARGETS; i++ ) {
		MD_BindTexture( firstUnit + i, md.targets[i] );
	}
	invSize[0] = 1.0f / Max( 1, md.targetWidth );
	invSize[1] = 1.0f / Max( 1, md.targetHeight );
	return true;
}

/*
==================
RB_MeshDecals_EndView

Prints the statistics of the view and forgets its decal state.
==================
*/
void RB_MeshDecals_EndView( void ) {
	if ( md.viewActive && r_showMeshDecals.GetInteger() == 1 ) {
		common->Printf( "mesh decals: %d decals, %d receiver light passes\n", md.numDecals, md.numReceivers );
	}
	md.viewActive = false;
	md.viewHasDecals = false;
}

/*
==================
R_MeshDecals_InitGL / R_MeshDecals_ShutdownGL
==================
*/
void R_MeshDecals_InitGL( void ) {
	memset( &md, 0, sizeof( md ) );
}

void R_MeshDecals_ShutdownGL( void ) {
	if ( md.loaded && md.supported ) {
		MD_FreeTargets();
		if ( md.decalProgram ) {
			mdgl.DeleteProgram( md.decalProgram );
		}
		if ( md.receiverProgram ) {
			mdgl.DeleteProgram( md.receiverProgram );
		}
	}
	memset( &md, 0, sizeof( md ) );
}

// End of Code Modification - Mesh Decals
