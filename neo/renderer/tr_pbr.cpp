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

// Code Modification - PBR Direct Lighting: whole file is new.
//
// Direct lighting of PBR materials (pbrMap / pbrParms keywords) in the stock multipass
// interaction path.
//
// Why a separate GLSL program
// ---------------------------
// The original interaction program is ARB assembly (and mods may replace it with their own
// interaction.vfp), with specular from a fixed lookup ramp that ignores roughness and metalness.
// With r_pbr 1, RB_ARB2_CreateDrawInteractions() skips the surfaces of PBR materials in its ARB loop
// and hands them to RB_PBR_CreateDrawInteractions(), which draws them with the same blend state, the
// same light / stage decomposition (RB_CreateSingleDrawInteractions) and the same vertex inputs,
// but shades them with the GGX model of PBRShading.h. Everything else stays on the ARB program, so
// mods that ship interaction.vfp keep it for all non-PBR materials.
//
// Light model mapping
// -------------------
// * albedo = the diffuse map; the diffuse stage color times the light color is the light's
//   radiance (Doom 3 bakes both into one color, the original shading multiplies them the same way).
// * The specular stage of a PBR material is replaced by the microfacet lobe: its image and color
//   are not used. An interaction pass that only carries a specular stage (no diffuse image) draws
//   nothing, because the diffuse pass of the same surface already added the specular lobe.
// * Ambient lights (no direction) keep the original diffuse response through the ambient normal
//   cube map, darkened by the ORM ambient occlusion.
// * nospecular lights (r_supportNoSpecular), r_skipSpecular and ambient lights drop the specular lobe.
// * Shadows are untouched: the pass is blended exactly like the ARB passes, so the shadow map /
//   ray traced / normal map self shadow term in destination alpha (GL_DST_ALPHA, GL_ONE) still
//   applies, and stencil shadows still clip it.
// * r_gammaInShader and the unclamped HDR output behave like the injected ARB code.
//
// Costs (only with r_pbr 1, and only for surfaces whose material has pbrMap / pbrParms)
// ---------------------------------------------------------------------------------------
// * one extra texture fetch (the ORM map) and roughly 40 more ALU instructions per pixel and light
//   than the ARB program; a GLSL program switch per light that has PBR surfaces.
// * no extra GPU memory besides the ORM images themselves (loaded by the material on first use).
// With r_pbr 0 (the default) nothing here runs and no GL object is created.

#include "sys/platform.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/tr_postprocess.h"
#include "renderer/VirtualTexture.h"
#include "renderer/PBRShading.h"

/*
=================================================================================

GL entry points (own table, like the other GLSL modules, so nothing collides with qgl)

=================================================================================
*/

#define PBR_GL_FRAGMENT_SHADER		0x8B30
#define PBR_GL_VERTEX_SHADER		0x8B31
#define PBR_GL_COMPILE_STATUS		0x8B81
#define PBR_GL_LINK_STATUS			0x8B82

typedef GLuint	( APIENTRYP pbrCreateShader_t )( GLenum type );
typedef void	( APIENTRYP pbrDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP pbrShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP pbrCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP pbrGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP pbrGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP pbrCreateProgram_t )( void );
typedef void	( APIENTRYP pbrDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP pbrAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP pbrBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP pbrLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP pbrGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP pbrGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP pbrUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP pbrGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP pbrUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP pbrUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP pbrUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP pbrUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );

static struct {
	pbrCreateShader_t			CreateShader;
	pbrDeleteShader_t			DeleteShader;
	pbrShaderSource_t			ShaderSource;
	pbrCompileShader_t			CompileShader;
	pbrGetShaderiv_t			GetShaderiv;
	pbrGetShaderInfoLog_t		GetShaderInfoLog;
	pbrCreateProgram_t			CreateProgram;
	pbrDeleteProgram_t			DeleteProgram;
	pbrAttachShader_t			AttachShader;
	pbrBindAttribLocation_t		BindAttribLocation;
	pbrLinkProgram_t			LinkProgram;
	pbrGetProgramiv_t			GetProgramiv;
	pbrGetProgramInfoLog_t		GetProgramInfoLog;
	pbrUseProgram_t				UseProgram;
	pbrGetUniformLocation_t		GetUniformLocation;
	pbrUniform1i_t				Uniform1i;
	pbrUniform1f_t				Uniform1f;
	pbrUniform4f_t				Uniform4f;
	pbrUniform4fv_t				Uniform4fv;
} pbrgl;

/*
=================================================================================

Shaders (GLSL 1.10, same attribute slots and texture units as the ARB interaction program)

=================================================================================
*/

static const char *pbrInteractionVS =
	"#version 110\n"
	"attribute vec2 a_st;\n"			// 8
	"attribute vec3 a_tangent0;\n"		// 9
	"attribute vec3 a_tangent1;\n"		// 10
	"attribute vec3 a_normal;\n"		// 11
	"uniform vec4 u_lightOrigin;\n"
	"uniform vec4 u_viewOrigin;\n"
	"uniform vec4 u_lightProjS;\n"
	"uniform vec4 u_lightProjT;\n"
	"uniform vec4 u_lightProjQ;\n"
	"uniform vec4 u_lightFalloffS;\n"
	"uniform vec4 u_bumpS;\n"
	"uniform vec4 u_bumpT;\n"
	"uniform vec4 u_diffuseS;\n"
	"uniform vec4 u_diffuseT;\n"
	"uniform vec4 u_colorModulate;\n"
	"uniform vec4 u_colorAdd;\n"
	"varying vec3 v_light;\n"			// tangent space, unnormalized (normalized per pixel)
	"varying vec3 v_view;\n"
	"varying vec4 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_diffuseUV;\n"
	"varying vec4 v_color;\n"
	"void main() {\n"
	"	gl_Position = ftransform();\n"	// position invariant with the depth fill pass (GL_EQUAL depth test)
	"	vec4 pos = gl_Vertex;\n"
	"	vec4 st = vec4( a_st, 0.0, 1.0 );\n"
	"	vec3 L = u_lightOrigin.xyz - pos.xyz;\n"
	"	v_light = vec3( dot( a_tangent0, L ), dot( a_tangent1, L ), dot( a_normal, L ) );\n"
	"	vec3 V = u_viewOrigin.xyz - pos.xyz;\n"
	"	v_view = vec3( dot( a_tangent0, V ), dot( a_tangent1, V ), dot( a_normal, V ) );\n"
	"	v_lightProj = vec4( dot( pos, u_lightProjS ), dot( pos, u_lightProjT ), 0.0, dot( pos, u_lightProjQ ) );\n"
	"	v_falloff = dot( pos, u_lightFalloffS );\n"
	"	v_bumpUV = vec2( dot( st, u_bumpS ), dot( st, u_bumpT ) );\n"
	"	v_diffuseUV = vec2( dot( st, u_diffuseS ), dot( st, u_diffuseT ) );\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"}\n";

static const char *pbrInteractionFS =
	"uniform samplerCube u_lightCube;\n"	// 0: ambient normal cube map of ambient lights
	"uniform sampler2D u_bump;\n"			// 1
	"uniform sampler2D u_falloff;\n"		// 2
	"uniform sampler2D u_lightImage;\n"		// 3
	"uniform sampler2D u_diffuse;\n"		// 4
	"uniform sampler2D u_orm;\n"			// 5: pbrMap, diffuse texture space (white for pbrParms only)
	"uniform vec4 u_diffuseColor;\n"		// diffuse stage color * light color
	"uniform vec4 u_pbrParms;\n"			// x / y = roughness / metalness overrides (< 0 = map), z = specular scale, w = 1 ambient light
	"uniform vec4 u_gammaBrightness;\n"		// xyz = brightness, w = 1 / gamma
	"uniform float u_gammaMode;\n"			// 0 = none, 1 = clamped, 2 = unclamped (HDR target)
	"varying vec3 v_light;\n"
	"varying vec3 v_view;\n"
	"varying vec4 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_diffuseUV;\n"
	"varying vec4 v_color;\n"
	"void main() {\n"
	// the bump images keep x in alpha, as the stock interaction program expects
	"	vec3 N = texture2D( u_bump, v_bumpUV ).wyz * 2.0 - 1.0;\n"
	"	vec4 albedo = texture2D( u_diffuse, v_diffuseUV );\n"
	"	vec3 surf = PBR_SurfaceParms( texture2D( u_orm, v_diffuseUV ).rgb, u_pbrParms.xy );\n"
	"	vec4 radiance = u_diffuseColor * texture2DProj( u_lightImage, v_lightProj.xyw ) * texture2D( u_falloff, vec2( v_falloff, 0.5 ) );\n"
	"	vec3 ambientDir = textureCube( u_lightCube, v_light ).xyz * 2.0 - 1.0;\n"
	"	vec4 color;\n"
	"	if ( u_pbrParms.w > 0.5 ) {\n"
	// ambient light: the original diffuse response, darkened by the ambient occlusion
	"		color = albedo * radiance * dot( ambientDir, N );\n"
	"		color.rgb *= surf.x;\n"
	"	} else {\n"
	"		color.rgb = PBR_DirectLight( N, v_light, v_view, albedo.rgb, surf.y, surf.z, u_pbrParms.z ) * radiance.rgb;\n"
	// alpha like the diffuse part of the original pass (it lands in destination alpha)
	"		color.a = albedo.a * radiance.a * dot( normalize( v_light ), normalize( N ) );\n"
	"	}\n"
	"	color *= v_color;\n"
	"	if ( u_gammaMode > 1.5 ) {\n"
	"		vec3 c = max( color.rgb, 0.0 ) * u_gammaBrightness.xyz;\n"
	"		color.rgb = pow( c, vec3( u_gammaBrightness.w ) );\n"
	"	} else if ( u_gammaMode > 0.5 ) {\n"
	"		vec3 c = clamp( color.rgb * u_gammaBrightness.xyz, 0.0, 1.0 );\n"
	"		color.rgb = pow( c, vec3( u_gammaBrightness.w ) );\n"
	"	} else {\n"
	"		color.rgb = max( color.rgb, 0.0 );\n"
	"	}\n"
	"	gl_FragColor = color;\n"
	"}\n";

/*
=================================================================================

State

=================================================================================
*/

static struct {
	bool		entryPointsLoaded;
	bool		supported;
	bool		programTried;
	GLuint		program;

	GLint		uLightOrigin, uViewOrigin, uLightProjS, uLightProjT, uLightProjQ, uLightFalloffS;
	GLint		uBumpS, uBumpT, uDiffuseS, uDiffuseT, uColorModulate, uColorAdd;
	GLint		uDiffuseColor, uPbrParms, uGammaBrightness, uGammaMode;

	// per surface while drawing
	const idMaterial *	material;
	float		specularScale;		// per light
} pbr;

static void *PBR_GetProc( const char *name ) {
	return (void *)GLimp_ExtensionPointer( name );
}

#define PBR_LOAD( member, name ) \
	pbrgl.member = ( pbr##member##_t )PBR_GetProc( name ); \
	if ( !pbrgl.member ) { missing = name; }

static void PBR_LoadEntryPoints( void ) {
	const char *missing = NULL;
	memset( &pbrgl, 0, sizeof( pbrgl ) );

	PBR_LOAD( CreateShader, "glCreateShader" );
	PBR_LOAD( DeleteShader, "glDeleteShader" );
	PBR_LOAD( ShaderSource, "glShaderSource" );
	PBR_LOAD( CompileShader, "glCompileShader" );
	PBR_LOAD( GetShaderiv, "glGetShaderiv" );
	PBR_LOAD( GetShaderInfoLog, "glGetShaderInfoLog" );
	PBR_LOAD( CreateProgram, "glCreateProgram" );
	PBR_LOAD( DeleteProgram, "glDeleteProgram" );
	PBR_LOAD( AttachShader, "glAttachShader" );
	PBR_LOAD( BindAttribLocation, "glBindAttribLocation" );
	PBR_LOAD( LinkProgram, "glLinkProgram" );
	PBR_LOAD( GetProgramiv, "glGetProgramiv" );
	PBR_LOAD( GetProgramInfoLog, "glGetProgramInfoLog" );
	PBR_LOAD( UseProgram, "glUseProgram" );
	PBR_LOAD( GetUniformLocation, "glGetUniformLocation" );
	PBR_LOAD( Uniform1i, "glUniform1i" );
	PBR_LOAD( Uniform1f, "glUniform1f" );
	PBR_LOAD( Uniform4f, "glUniform4f" );
	PBR_LOAD( Uniform4fv, "glUniform4fv" );

	pbr.entryPointsLoaded = true;
	// six texture image units, like the ARB interaction program
	pbr.supported = ( missing == NULL ) && glConfig.glVersion >= 2.0f && glConfig.maxTextureImageUnits >= 6;
	if ( missing ) {
		common->Printf( "PBR direct lighting unavailable: missing %s\n", missing );
	} else if ( !pbr.supported ) {
		common->Printf( "PBR direct lighting unavailable: needs OpenGL 2.0 with 6 texture image units\n" );
	}
}

static GLuint PBR_CompileShader( GLenum type, const char *const *sources, int count ) {
	GLuint shader = pbrgl.CreateShader( type );
	pbrgl.ShaderSource( shader, count, sources, NULL );
	pbrgl.CompileShader( shader );
	GLint status = 0;
	pbrgl.GetShaderiv( shader, PBR_GL_COMPILE_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		pbrgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_pbr: %s shader failed to compile:\n%s", type == PBR_GL_VERTEX_SHADER ? "vertex" : "fragment", log );
		pbrgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static void PBR_SetSampler( GLuint prog, const char *name, int unit ) {
	const GLint loc = pbrgl.GetUniformLocation( prog, name );
	if ( loc >= 0 ) {
		pbrgl.Uniform1i( loc, unit );
	}
}

// compiles the program on first use; a failure falls back to the ARB program for good (until vid_restart)
static bool PBR_EnsureProgram( void ) {
	if ( pbr.programTried ) {
		return pbr.program != 0;
	}
	pbr.programTried = true;

	if ( !pbr.entryPointsLoaded ) {
		PBR_LoadEntryPoints();
	}
	if ( !pbr.supported ) {
		return false;
	}

	const char *vsSources[1] = { pbrInteractionVS };
	const char *fsSources[3] = { "#version 110\n", PBR_GLSL_BRDF, pbrInteractionFS };
	GLuint vs = PBR_CompileShader( PBR_GL_VERTEX_SHADER, vsSources, 1 );
	GLuint fs = PBR_CompileShader( PBR_GL_FRAGMENT_SHADER, fsSources, 3 );
	if ( !vs || !fs ) {
		if ( vs ) {
			pbrgl.DeleteShader( vs );
		}
		if ( fs ) {
			pbrgl.DeleteShader( fs );
		}
		common->Warning( "r_pbr: PBR materials keep the original interaction shading" );
		return false;
	}

	GLuint prog = pbrgl.CreateProgram();
	pbrgl.AttachShader( prog, vs );
	pbrgl.AttachShader( prog, fs );
	// the generic attribute slots the ARB2 interaction path feeds
	pbrgl.BindAttribLocation( prog, 8, "a_st" );
	pbrgl.BindAttribLocation( prog, 9, "a_tangent0" );
	pbrgl.BindAttribLocation( prog, 10, "a_tangent1" );
	pbrgl.BindAttribLocation( prog, 11, "a_normal" );
	pbrgl.LinkProgram( prog );
	pbrgl.DeleteShader( vs );
	pbrgl.DeleteShader( fs );
	GLint status = 0;
	pbrgl.GetProgramiv( prog, PBR_GL_LINK_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		pbrgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "r_pbr: interaction program failed to link:\n%s", log );
		pbrgl.DeleteProgram( prog );
		common->Warning( "r_pbr: PBR materials keep the original interaction shading" );
		return false;
	}

	pbrgl.UseProgram( prog );
	PBR_SetSampler( prog, "u_lightCube", 0 );
	PBR_SetSampler( prog, "u_bump", 1 );
	PBR_SetSampler( prog, "u_falloff", 2 );
	PBR_SetSampler( prog, "u_lightImage", 3 );
	PBR_SetSampler( prog, "u_diffuse", 4 );
	PBR_SetSampler( prog, "u_orm", 5 );
	pbr.uLightOrigin = pbrgl.GetUniformLocation( prog, "u_lightOrigin" );
	pbr.uViewOrigin = pbrgl.GetUniformLocation( prog, "u_viewOrigin" );
	pbr.uLightProjS = pbrgl.GetUniformLocation( prog, "u_lightProjS" );
	pbr.uLightProjT = pbrgl.GetUniformLocation( prog, "u_lightProjT" );
	pbr.uLightProjQ = pbrgl.GetUniformLocation( prog, "u_lightProjQ" );
	pbr.uLightFalloffS = pbrgl.GetUniformLocation( prog, "u_lightFalloffS" );
	pbr.uBumpS = pbrgl.GetUniformLocation( prog, "u_bumpS" );
	pbr.uBumpT = pbrgl.GetUniformLocation( prog, "u_bumpT" );
	pbr.uDiffuseS = pbrgl.GetUniformLocation( prog, "u_diffuseS" );
	pbr.uDiffuseT = pbrgl.GetUniformLocation( prog, "u_diffuseT" );
	pbr.uColorModulate = pbrgl.GetUniformLocation( prog, "u_colorModulate" );
	pbr.uColorAdd = pbrgl.GetUniformLocation( prog, "u_colorAdd" );
	pbr.uDiffuseColor = pbrgl.GetUniformLocation( prog, "u_diffuseColor" );
	pbr.uPbrParms = pbrgl.GetUniformLocation( prog, "u_pbrParms" );
	pbr.uGammaBrightness = pbrgl.GetUniformLocation( prog, "u_gammaBrightness" );
	pbr.uGammaMode = pbrgl.GetUniformLocation( prog, "u_gammaMode" );
	pbrgl.UseProgram( 0 );

	pbr.program = prog;
	common->Printf( "r_pbr: PBR direct lighting program ready\n" );
	return true;
}

static void PBR_SelectUnit( int unit ) {
	backEnd.glState.currenttmu = unit;
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
}

/*
=================================================================================

Public

=================================================================================
*/

/*
==================
R_PBR_LightSpecularScale

1 when the light may add a specular lobe, 0 for nospecular lights (same rule as
RB_CreateSingleDrawInteractions), ambient lights and r_skipSpecular.
==================
*/
float R_PBR_LightSpecularScale( const viewLight_t *vLight ) {
	if ( r_skipSpecular.GetBool() || vLight->lightShader->IsAmbientLight() ) {
		return 0.0f;
	}
	const int noSpecVar = r_supportNoSpecular.GetInteger();
	bool allowNoSpecular = ( noSpecVar == 1 );
	if ( noSpecVar == -1 ) {
		allowNoSpecular = tr.allowNoSpecular;
	}
	if ( allowNoSpecular && vLight->lightDef && vLight->lightDef->parms.noSpecular ) {
		return 0.0f;
	}
	return 1.0f;
}

/*
==================
RB_PBR_BindImage

Binds a material image (normally the ORM map) to any texture image unit. idImage::Bind() only
tracks the first MAX_MULTITEXTURE_UNITS units, while the clustered and virtual texturing shaders
keep their ORM map above those, so higher units get a raw bind (the image is loaded first, like
idImage::Bind() would).
==================
*/
void RB_PBR_BindImage( idImage *image, int unit ) {
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		PBR_SelectUnit( unit );
		image->Bind();
		return;
	}
	if ( image->texnum == idImage::TEXTURE_NOT_LOADED ) {
		image->ActuallyLoadImage( true, true );
	}
	image->frameUsed = backEnd.frameCount;
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, image->texnum );
	// keep the active unit in step with backEnd.glState.currenttmu for the next idImage::Bind()
	if ( backEnd.glState.currenttmu >= 0 ) {
		qglActiveTextureARB( GL_TEXTURE0_ARB + backEnd.glState.currenttmu );
	}
}

/*
==================
RB_PBR_IsPBRSurface

True when the stock interaction path should hand this surface to RB_PBR_CreateDrawInteractions().
==================
*/
bool RB_PBR_IsPBRSurface( const drawSurf_t *surf ) {
	if ( !r_pbr.GetBool() || !surf->material->HasPBR() ) {
		return false;
	}
	return PBR_EnsureProgram();
}

/*
==================
RB_PBR_DrawInteraction
==================
*/
static void RB_PBR_DrawInteraction( const drawInteraction_t *din ) {
	// the diffuse pass of this surface adds the specular lobe; a specular only pass adds nothing
	if ( din->diffuseImage == globalImages->blackImage ) {
		return;
	}

	pbrgl.Uniform4fv( pbr.uLightOrigin, 1, din->localLightOrigin.ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uViewOrigin, 1, din->localViewOrigin.ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uLightProjS, 1, din->lightProjection[0].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uLightProjT, 1, din->lightProjection[1].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uLightProjQ, 1, din->lightProjection[2].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uLightFalloffS, 1, din->lightProjection[3].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uBumpS, 1, din->bumpMatrix[0].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uBumpT, 1, din->bumpMatrix[1].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uDiffuseS, 1, din->diffuseMatrix[0].ToFloatPtr() );
	pbrgl.Uniform4fv( pbr.uDiffuseT, 1, din->diffuseMatrix[1].ToFloatPtr() );

	switch ( din->vertexColor ) {
	case SVC_IGNORE:
		pbrgl.Uniform4f( pbr.uColorModulate, 0, 0, 0, 0 );
		pbrgl.Uniform4f( pbr.uColorAdd, 1, 1, 1, 1 );
		break;
	case SVC_MODULATE:
		pbrgl.Uniform4f( pbr.uColorModulate, 1, 1, 1, 1 );
		pbrgl.Uniform4f( pbr.uColorAdd, 0, 0, 0, 0 );
		break;
	case SVC_INVERSE_MODULATE:
		pbrgl.Uniform4f( pbr.uColorModulate, -1, -1, -1, -1 );
		pbrgl.Uniform4f( pbr.uColorAdd, 1, 1, 1, 1 );
		break;
	}

	pbrgl.Uniform4fv( pbr.uDiffuseColor, 1, din->diffuseColor.ToFloatPtr() );
	pbrgl.Uniform4f( pbr.uPbrParms, pbr.material->GetPBRRoughness(), pbr.material->GetPBRMetalness(),
		pbr.specularScale, din->ambientLight ? 1.0f : 0.0f );

	// brightness and gamma like the injected ARB code (r_gammaInShader)
	if ( r_gammaInShader.GetBool() ) {
		float parm[4];
		R_PostProcess_GetShaderGammaBrightness( parm );
		pbrgl.Uniform4fv( pbr.uGammaBrightness, 1, parm );
		pbrgl.Uniform1f( pbr.uGammaMode, R_PostProcess_WantsUnclampedShaders() ? 2.0f : 1.0f );
	} else {
		pbrgl.Uniform1f( pbr.uGammaMode, 0.0f );
	}

	PBR_SelectUnit( 1 );
	din->bumpImage->Bind();
	PBR_SelectUnit( 2 );
	din->lightFalloffImage->Bind();
	PBR_SelectUnit( 3 );
	din->lightImage->Bind();
	PBR_SelectUnit( 4 );
	din->diffuseImage->Bind();

	// the same draw as the ARB path, including the GPU culling hook
	if ( !RB_GpuCull_DrawElements( din->surf ) ) {
		RB_DrawElementsWithCounters( din->surf->geo );
	}
}

/*
==================
RB_PBR_CreateDrawInteractions

Draws the PBR surfaces of a light's interaction chain that RB_ARB2_CreateDrawInteractions()
skipped. The caller has set the blend state; the ARB programs are disabled.
==================
*/
void RB_PBR_CreateDrawInteractions( const drawSurf_t *surfList ) {
	if ( !surfList || !PBR_EnsureProgram() ) {
		return;
	}

	pbrgl.UseProgram( pbr.program );

	qglEnableVertexAttribArrayARB( 8 );
	qglEnableVertexAttribArrayARB( 9 );
	qglEnableVertexAttribArrayARB( 10 );
	qglEnableVertexAttribArrayARB( 11 );
	qglEnableClientState( GL_COLOR_ARRAY );

	// texture 0: the ambient normal cube map, only read for ambient lights
	PBR_SelectUnit( 0 );
	if ( backEnd.vLight->lightShader->IsAmbientLight() ) {
		globalImages->ambientNormalMap->Bind();
	} else {
		globalImages->normalCubeMapImage->Bind();
	}

	pbr.specularScale = R_PBR_LightSpecularScale( backEnd.vLight );

	for ( const drawSurf_t *surf = surfList; surf; surf = surf->nextOnLight ) {
		// the same filters as the ARB loop, in the same order: only the surfaces it skipped for us
		if ( RB_MeshDecals_SkipSurface( surf ) ) {
			continue;
		}
		if ( surf->material->GetVirtualTexture() && RB_VirtualTexture_IsVirtualSurface( surf ) ) {
			continue;
		}
		if ( RB_MeshDecals_IsReceiver( surf ) ) {
			continue;
		}
		// painted blend layer surfaces have their own layered shader (r_blendLayers)
		if ( RB_BlendLayers_IsBlendSurface( surf ) ) {
			continue;
		}
		if ( !RB_PBR_IsPBRSurface( surf ) ) {
			continue;
		}

		pbr.material = surf->material;
		RB_PBR_BindImage( surf->material->GetPBRImage(), 5 );

		idDrawVert *ac = (idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
		qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
		qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
		qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
		qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
		qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
		qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );

		RB_CreateSingleDrawInteractions( surf, RB_PBR_DrawInteraction );
	}
	pbr.material = NULL;

	qglDisableVertexAttribArrayARB( 8 );
	qglDisableVertexAttribArrayARB( 9 );
	qglDisableVertexAttribArrayARB( 10 );
	qglDisableVertexAttribArrayARB( 11 );
	qglDisableClientState( GL_COLOR_ARRAY );

	pbrgl.UseProgram( 0 );

	for ( int unit = 5; unit >= 1; unit-- ) {
		PBR_SelectUnit( unit );
		globalImages->BindNull();
	}
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );
}

/*
==================
R_PBR_InitGL / R_PBR_ShutdownGL

The program is created on first use with r_pbr 1; a new context starts from scratch.
==================
*/
void R_PBR_InitGL( void ) {
	memset( &pbr, 0, sizeof( pbr ) );
}

void R_PBR_ShutdownGL( void ) {
	if ( pbr.program && pbrgl.DeleteProgram ) {
		pbrgl.DeleteProgram( pbr.program );
	}
	memset( &pbr, 0, sizeof( pbr ) );
}

// End of Code Modification - PBR Direct Lighting
