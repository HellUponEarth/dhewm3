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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Code Modification - Blend Layers (whole file)
//
// Painted material layers, Doom Eternal style
// --------------------------------------------
// Doom Eternal's levels blend several materials on one surface (clean metal, rust, dirt, puddles)
// by weights the artists paint in the editor, with a height map sharpening the transition so rust
// eats into the cracks first. idTech 7 keeps those weights in the mesh's vertex colors.
//
// Doom 3 maps can't carry that: brush faces have four corners, the .map / .proc formats have no
// vertex colors for brushes and dmap re-tessellates everything. So the painted weights live in a
// world space volume instead, one RGBA8 cell every few units over the painted part of the map,
// saved next to the map as maps/<map>.blendpaint:
//   R, G, B = weight of blend layer 1, 2, 3 (each one is painted over the layers before it)
//   A       = wetness (darker diffuse, brighter and smoother specular, flatter normal)
// The level editor (Forge) paints it; this file loads it with the map, uploads it as a 3D texture
// and draws the light interactions of blend materials with a GLSL port of the stock interaction
// program that mixes the layers' bump / diffuse / specular maps before lighting.
//
// A blend material is an ordinary material with extra keywords:
//   textures/mymap/floor_blend {
//       blendLayer textures/base_floor/rust1 1.0    // up to 3 layers, optional st scale
//       blendLayer textures/base_floor/dirt2 0.5
//       blendContrast 2                               // height sharpening, 0 = plain cross fade
//       bumpmap ... diffusemap ... specularmap ...    // the base layer, as usual
//   }
//
// r_blendLayers 0 (default) is the original path: nothing is allocated and blend materials draw
// with their own stages only. With 1, blend surfaces inside the volume are taken out of the ARB
// interaction loop and drawn here, after it, with the same blend / depth state.
// Cost with it on: one 3D texture of at most 128^3 cells (8 MB) per map, and for blend surfaces only
// up to 9 more texture reads per pixel and light. Other surfaces are untouched.
//
// Limits: the clustered forward path, the SSR mask and the ray traced passes still see the base
// layer; a surface under a mesh decal keeps the mesh decal receiver shader (no layers).

#include "renderer/Image.h"
#include "renderer/tr_local.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_postprocess.h"
#include "renderer/BlendLayers.h"
#include "framework/miniz/miniz.h"

/*
=================================================================================

GL constants and entry points

=================================================================================
*/

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

#define BL_GL_FRAGMENT_SHADER				0x8B30
#define BL_GL_VERTEX_SHADER					0x8B31
#define BL_GL_COMPILE_STATUS				0x8B81
#define BL_GL_LINK_STATUS					0x8B82
#define BL_GL_CLAMP_TO_EDGE					0x812F
#define BL_GL_TEXTURE_3D					0x806F
#define BL_GL_TEXTURE_WRAP_R				0x8072
#define BL_GL_UNPACK_SKIP_IMAGES			0x806D
#define BL_GL_UNPACK_IMAGE_HEIGHT			0x806E

typedef GLuint	( APIENTRYP blCreateShader_t )( GLenum type );
typedef void	( APIENTRYP blDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP blShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP blCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP blGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP blGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP blCreateProgram_t )( void );
typedef void	( APIENTRYP blDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP blAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP blBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP blLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP blGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP blGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP blUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP blGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP blUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP blUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP blUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP blUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP blUniformMatrix4fv_t )( GLint location, GLsizei count, GLboolean transpose, const GLfloat *value );
typedef void	( APIENTRYP blTexSubImage3D_t )( GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
											GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const GLvoid *pixels );

static struct blGL_t {
	blCreateShader_t				CreateShader;
	blDeleteShader_t				DeleteShader;
	blShaderSource_t				ShaderSource;
	blCompileShader_t				CompileShader;
	blGetShaderiv_t					GetShaderiv;
	blGetShaderInfoLog_t			GetShaderInfoLog;
	blCreateProgram_t				CreateProgram;
	blDeleteProgram_t				DeleteProgram;
	blAttachShader_t				AttachShader;
	blBindAttribLocation_t			BindAttribLocation;
	blLinkProgram_t					LinkProgram;
	blGetProgramiv_t				GetProgramiv;
	blGetProgramInfoLog_t			GetProgramInfoLog;
	blUseProgram_t					UseProgram;
	blGetUniformLocation_t			GetUniformLocation;
	blUniform1i_t					Uniform1i;
	blUniform3f_t					Uniform3f;
	blUniform4f_t					Uniform4f;
	blUniform4fv_t					Uniform4fv;
	blUniformMatrix4fv_t			UniformMatrix4fv;
	blTexSubImage3D_t				TexSubImage3D;
} blgl;

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_blendLayers( "r_blendLayers", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"Doom Eternal style painted material layers: materials with blendLayer keywords mix their layers by the "
	"weights painted in the level editor (maps/<map>.blendpaint). 0 = original rendering, base layer only" );
idCVar r_showBlendLayers( "r_showBlendLayers", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Blend layers debug: 1 = print per view statistics, 2 = tint painted weights (red / green / blue = layer 1-3, "
	"cyan = wetness)", 0, 2 );

/*
=================================================================================

Shaders

=================================================================================
*/

// the stock interaction (interaction.vfp) math, plus the world position in the paint volume
static const char *blVertexShader =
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
	"uniform mat4 u_modelMatrix;\n"		// local -> world
	"uniform vec4 u_volumeScale;\n"		// world -> paint volume texture coordinates
	"uniform vec4 u_volumeBias;\n"
	"varying vec3 v_lightVec;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec3 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec2 v_st;\n"
	"varying vec3 v_volume;\n"
	"varying vec4 v_color;\n"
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
	"	v_st = a_st.xy;\n"
	"	v_volume = ( u_modelMatrix * pos ).xyz * u_volumeScale.xyz + u_volumeBias.xyz;\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"}\n";

static const char *blFragmentShader =
	"#version 110\n"
	"uniform sampler2D u_bumpMap;\n"
	"uniform sampler2D u_diffuseMap;\n"
	"uniform sampler2D u_specularMap;\n"
	"uniform sampler2D u_specularTable;\n"
	"uniform sampler2D u_lightImage;\n"
	"uniform sampler2D u_lightFalloff;\n"
	"uniform sampler3D u_paint;\n"
	"uniform sampler2D u_layerBump0;\n"
	"uniform sampler2D u_layerDiffuse0;\n"
	"uniform sampler2D u_layerSpecular0;\n"
	"uniform sampler2D u_layerBump1;\n"
	"uniform sampler2D u_layerDiffuse1;\n"
	"uniform sampler2D u_layerSpecular1;\n"
	"uniform sampler2D u_layerBump2;\n"
	"uniform sampler2D u_layerDiffuse2;\n"
	"uniform sampler2D u_layerSpecular2;\n"
	"uniform vec4 u_layerScale;\n"		// xyz = st scale of layer 1-3, w = number of layers
	"uniform vec4 u_blendParms;\n"		// x = height contrast, y = debug tint
	"uniform vec4 u_diffuseColor;\n"	// surface stage colors (the light color is separate)
	"uniform vec4 u_specularColor;\n"
	"uniform vec4 u_lightColor;\n"
	"uniform vec4 u_gammaBrightness;\n"	// xyz = brightness, w = 1 / gamma
	"uniform vec4 u_options;\n"			// x = gamma in shader, y = clamp the pass, z = ambient light
	"uniform vec3 u_ambientVector;\n"	// tangent space light vector of ambient lights (_ambient cube map)
	"varying vec3 v_lightVec;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec3 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec4 v_bumpDiffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec2 v_st;\n"
	"varying vec3 v_volume;\n"
	"varying vec4 v_color;\n"
	"float Height( vec3 c ) {\n"
	"	return dot( c, vec3( 0.299, 0.587, 0.114 ) );\n"
	"}\n"
	// painted weight -> coverage: the layer's bright (high) texels appear first and the edge gets
	// sharper with the contrast; weight 0 is always 0 and weight 1 always 1
	"float Coverage( float w, float hLayer, float hBase ) {\n"
	"	float c = u_blendParms.x;\n"
	"	float h = clamp( hLayer - hBase + 0.5, 0.0, 1.0 );\n"
	"	return smoothstep( 0.0, 1.0, w * ( 1.0 + c ) - ( 1.0 - h ) * c );\n"
	"}\n"
	"void Layer( sampler2D bumpMap, sampler2D diffuseMap, sampler2D specularMap, vec2 uv, float w,\n"
	"		inout vec3 n, inout vec4 diffuse, inout vec4 specular ) {\n"
	"	vec4 d = texture2D( diffuseMap, uv );\n"
	"	float a = Coverage( w, Height( d.rgb ), Height( diffuse.rgb ) );\n"
	"	vec4 b = texture2D( bumpMap, uv );\n"
	"	n = mix( n, vec3( b.a, b.g, b.b ) * 2.0 - 1.0, a );\n"
	"	diffuse = mix( diffuse, d, a );\n"
	"	specular = mix( specular, texture2D( specularMap, uv ), a );\n"
	"}\n"
	"void main() {\n"
	"	vec4 bump = texture2D( u_bumpMap, v_bumpDiffuseUV.xy );\n"
	"	vec3 localNormal = vec3( bump.a, bump.g, bump.b ) * 2.0 - 1.0;\n"	// x is stored in alpha
	"	vec4 surfDiffuse = texture2D( u_diffuseMap, v_bumpDiffuseUV.zw ) * u_diffuseColor;\n"
	"	vec4 surfSpecular = texture2D( u_specularMap, v_specularUV ) * u_specularColor;\n"
	// outside the painted volume everything is the base layer
	"	vec4 paint = vec4( 0.0 );\n"
	"	if ( !any( lessThan( v_volume, vec3( 0.0 ) ) ) && !any( greaterThan( v_volume, vec3( 1.0 ) ) ) ) {\n"
	"		paint = texture3D( u_paint, v_volume );\n"
	"	}\n"
	"	if ( u_layerScale.w > 0.5 && paint.r > 0.003 ) {\n"
	"		Layer( u_layerBump0, u_layerDiffuse0, u_layerSpecular0, v_st * u_layerScale.x, paint.r, localNormal, surfDiffuse, surfSpecular );\n"
	"	}\n"
	"	if ( u_layerScale.w > 1.5 && paint.g > 0.003 ) {\n"
	"		Layer( u_layerBump1, u_layerDiffuse1, u_layerSpecular1, v_st * u_layerScale.y, paint.g, localNormal, surfDiffuse, surfSpecular );\n"
	"	}\n"
	"	if ( u_layerScale.w > 2.5 && paint.b > 0.003 ) {\n"
	"		Layer( u_layerBump2, u_layerDiffuse2, u_layerSpecular2, v_st * u_layerScale.z, paint.b, localNormal, surfDiffuse, surfSpecular );\n"
	"	}\n"
	// wetness: water darkens what it soaks, adds a smooth specular film and hides the small bumps
	"	if ( paint.a > 0.003 ) {\n"
	"		float wet = paint.a;\n"
	"		surfDiffuse.rgb *= 1.0 - 0.45 * wet;\n"
	"		surfSpecular.rgb = mix( surfSpecular.rgb, vec3( 0.6 ), 0.85 * wet );\n"
	"		localNormal = mix( localNormal, vec3( 0.0, 0.0, 1.0 ), 0.75 * wet );\n"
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
	"	if ( u_blendParms.y > 0.5 ) {\n"
	"		c.rgb += 0.3 * vec3( paint.r, paint.g + 0.5 * paint.a, paint.b + paint.a );\n"
	"	}\n"
	"	gl_FragColor = c;\n"
	"}\n";

/*
=================================================================================

State

=================================================================================
*/

// texture units of the program
enum {
	BL_UNIT_BUMP = 0,
	BL_UNIT_DIFFUSE,
	BL_UNIT_SPECULAR,
	BL_UNIT_SPECULAR_TABLE,
	BL_UNIT_LIGHT,
	BL_UNIT_FALLOFF,
	BL_UNIT_PAINT,
	BL_UNIT_LAYERS,				// 3 units per layer: bump, diffuse, specular
	BL_NUM_UNITS = BL_UNIT_LAYERS + 3 * idMaterial::MAX_BLEND_LAYERS
};

static const int BL_FILE_VERSION = 1;
static const char BL_FILE_ID[4] = { 'B', 'L', 'P', 'V' };

// one interaction pass: the stage walk of RB_CreateSingleDrawInteractions() with the light color
// factored out (it is applied per light stage in the shader), as in tr_meshdecals.cpp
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
} blCombo_t;

typedef struct {
	bool		loaded;
	bool		supported;
	bool		programTried;
	bool		programOk;
	GLuint		program;

	GLint		uLightOrigin, uViewOrigin, uLightProject, uBumpMatrix, uDiffuseMatrix, uSpecularMatrix;
	GLint		uColorModulate, uColorAdd, uModelMatrix, uVolumeScale, uVolumeBias;
	GLint		uLayerScale, uBlendParms, uDiffuseColor, uSpecularColor, uLightColor;
	GLint		uGammaBrightness, uOptions, uAmbientVector;

	// paint volume (CPU copy, so the editor can update parts of it and the texture can be rebuilt)
	blendPaintVolume_t	volume;
	bool		hasVolume;
	idStr		volumeMap;			// map the volume was loaded for (empty when the editor set it)

	// its texture
	GLuint		texture;
	int			texSize[3];
	bool		uploadAll;
	bool		dirty;
	int			dirtyMins[3], dirtyMaxs[3];

	int			numSurfaces;
} blState_t;

static blState_t bl;

/*
=================================================================================

Paint volume files

=================================================================================
*/

/*
==================
R_BlendLayers_FileForMap

maps/foo.map, maps/foo or maps/foo.proc -> maps/foo.blendpaint
==================
*/
idStr R_BlendLayers_FileForMap( const char *mapName ) {
	idStr name = mapName;
	name.BackSlashesToSlashes();
	name.StripFileExtension();
	name += BLEND_PAINT_FILE_EXT;
	return name;
}

bool R_BlendLayers_VolumeIsValid( const blendPaintVolume_t &vol ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( vol.size[i] < 1 || vol.size[i] > BLEND_PAINT_MAX_CELLS ) {
			return false;
		}
		if ( !( vol.bounds[1][i] > vol.bounds[0][i] ) ) {
			return false;
		}
	}
	return vol.texels.Num() == vol.size[0] * vol.size[1] * vol.size[2] * 4;
}

/*
==================
R_BlendLayers_ReadFile

"BLPV", version, bounds (6 floats), size (3 ints), compressed length, zlib (miniz) data of the
RGBA8 cells, x fastest. All little endian.
==================
*/
bool R_BlendLayers_ReadFile( const char *fileName, blendPaintVolume_t &vol ) {
	vol.texels.Clear();
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	bool ok = false;
	char id[4];
	int version = 0, compressedLen = 0;
	if ( f->Read( id, 4 ) == 4 && !memcmp( id, BL_FILE_ID, 4 ) && f->ReadInt( version ) && version == BL_FILE_VERSION ) {
		bool header = true;
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadFloat( vol.bounds[0][i] ) > 0;
		}
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadFloat( vol.bounds[1][i] ) > 0;
		}
		for ( int i = 0; i < 3; i++ ) {
			header = header && f->ReadInt( vol.size[i] ) > 0;
		}
		header = header && f->ReadInt( compressedLen ) > 0;
		const bool sizeOk = header && vol.size[0] >= 1 && vol.size[0] <= BLEND_PAINT_MAX_CELLS
			&& vol.size[1] >= 1 && vol.size[1] <= BLEND_PAINT_MAX_CELLS
			&& vol.size[2] >= 1 && vol.size[2] <= BLEND_PAINT_MAX_CELLS;
		if ( sizeOk && compressedLen > 0 && compressedLen <= f->Length() ) {
			const int numBytes = vol.size[0] * vol.size[1] * vol.size[2] * 4;
			idList<byte> compressed;
			compressed.SetNum( compressedLen );
			vol.texels.SetNum( numBytes );
			mz_ulong len = (mz_ulong)numBytes;
			if ( f->Read( compressed.Ptr(), compressedLen ) == compressedLen
				&& mz_uncompress( vol.texels.Ptr(), &len, compressed.Ptr(), (mz_ulong)compressedLen ) == MZ_OK
				&& len == (mz_ulong)numBytes ) {
				ok = R_BlendLayers_VolumeIsValid( vol );
			}
		}
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		vol.texels.Clear();
		common->Warning( "%s is not a valid blend paint file", fileName );
	}
	return ok;
}

bool R_BlendLayers_WriteFile( const char *fileName, const blendPaintVolume_t &vol, const char *basePath ) {
	if ( !R_BlendLayers_VolumeIsValid( vol ) ) {
		return false;
	}
	mz_ulong len = mz_compressBound( (mz_ulong)vol.texels.Num() );
	idList<byte> compressed;
	compressed.SetNum( (int)len );
	if ( mz_compress2( compressed.Ptr(), &len, vol.texels.Ptr(), (mz_ulong)vol.texels.Num(), 6 ) != MZ_OK ) {
		return false;
	}
	idFile *f = fileSystem->OpenFileWrite( fileName, basePath );
	if ( !f ) {
		return false;
	}
	f->Write( BL_FILE_ID, 4 );
	f->WriteInt( BL_FILE_VERSION );
	for ( int i = 0; i < 3; i++ ) {
		f->WriteFloat( vol.bounds[0][i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		f->WriteFloat( vol.bounds[1][i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		f->WriteInt( vol.size[i] );
	}
	f->WriteInt( (int)len );
	f->Write( compressed.Ptr(), (int)len );
	fileSystem->CloseFile( f );
	return true;
}

/*
=================================================================================

The volume the renderer draws with

=================================================================================
*/

static void BL_MarkAll( void ) {
	bl.uploadAll = true;
	bl.dirty = true;
}

/*
==================
R_BlendLayers_SetVolume

Copies a whole volume (NULL or an empty / invalid one = no painting). Called by the editor; map
loads go through R_BlendLayers_LoadMapVolume().
==================
*/
void R_BlendLayers_SetVolume( const blendPaintVolume_t *vol ) {
	bl.volumeMap.Clear();
	if ( !vol || !R_BlendLayers_VolumeIsValid( *vol ) ) {
		bl.hasVolume = false;
		bl.volume.texels.Clear();
		return;
	}
	bl.volume = *vol;
	bl.hasVolume = true;
	BL_MarkAll();
}

/*
==================
R_BlendLayers_UpdateVolume

Copies the cells mins .. maxs (inclusive) of a volume with the same bounds and size as the current
one, for painting strokes. A different volume is copied whole.
==================
*/
void R_BlendLayers_UpdateVolume( const blendPaintVolume_t &vol, const int mins[3], const int maxs[3] ) {
	if ( !bl.hasVolume || vol.size[0] != bl.volume.size[0] || vol.size[1] != bl.volume.size[1]
		|| vol.size[2] != bl.volume.size[2] || vol.bounds != bl.volume.bounds || vol.texels.Num() != bl.volume.texels.Num() ) {
		R_BlendLayers_SetVolume( &vol );
		return;
	}
	int lo[3], hi[3];
	for ( int i = 0; i < 3; i++ ) {
		lo[i] = idMath::ClampInt( 0, vol.size[i] - 1, mins[i] );
		hi[i] = idMath::ClampInt( 0, vol.size[i] - 1, maxs[i] );
		if ( hi[i] < lo[i] ) {
			return;
		}
	}
	const int rowBytes = ( hi[0] - lo[0] + 1 ) * 4;
	for ( int z = lo[2]; z <= hi[2]; z++ ) {
		for ( int y = lo[1]; y <= hi[1]; y++ ) {
			const int offset = ( ( z * vol.size[1] + y ) * vol.size[0] + lo[0] ) * 4;
			memcpy( bl.volume.texels.Ptr() + offset, vol.texels.Ptr() + offset, rowBytes );
		}
	}
	if ( !bl.dirty ) {
		for ( int i = 0; i < 3; i++ ) {
			bl.dirtyMins[i] = lo[i];
			bl.dirtyMaxs[i] = hi[i];
		}
		bl.dirty = true;
	} else {
		for ( int i = 0; i < 3; i++ ) {
			bl.dirtyMins[i] = Min( bl.dirtyMins[i], lo[i] );
			bl.dirtyMaxs[i] = Max( bl.dirtyMaxs[i], hi[i] );
		}
	}
}

/*
==================
R_BlendLayers_LoadMapVolume

Called by idRenderWorldLocal::InitFromMap() for every map load, also when the map itself is
retained, so a volume saved by the editor since is picked up.
==================
*/
void R_BlendLayers_LoadMapVolume( const char *mapName ) {
	bl.hasVolume = false;
	bl.volume.texels.Clear();
	bl.volumeMap.Clear();
	if ( !mapName || !mapName[0] ) {
		return;
	}
	const idStr fileName = R_BlendLayers_FileForMap( mapName );
	if ( fileSystem->ReadFile( fileName, NULL, NULL ) <= 0 ) {
		return;	// most maps have no painting
	}
	if ( R_BlendLayers_ReadFile( fileName, bl.volume ) ) {
		bl.hasVolume = true;
		bl.volumeMap = mapName;
		BL_MarkAll();
		common->Printf( "blend layers: %s (%d x %d x %d cells)\n", fileName.c_str(),
			bl.volume.size[0], bl.volume.size[1], bl.volume.size[2] );
	}
}

/*
=================================================================================

GL setup

=================================================================================
*/

static void *BL_GetProc( const char *name ) {
	return (void *)GLimp_ExtensionPointer( name );
}

#define BL_LOAD( member, name ) \
	blgl.member = ( bl##member##_t )BL_GetProc( name ); \
	if ( !blgl.member ) { missing = name; }

static void BL_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &blgl, 0, sizeof( blgl ) );
	BL_LOAD( CreateShader, "glCreateShader" );
	BL_LOAD( DeleteShader, "glDeleteShader" );
	BL_LOAD( ShaderSource, "glShaderSource" );
	BL_LOAD( CompileShader, "glCompileShader" );
	BL_LOAD( GetShaderiv, "glGetShaderiv" );
	BL_LOAD( GetShaderInfoLog, "glGetShaderInfoLog" );
	BL_LOAD( CreateProgram, "glCreateProgram" );
	BL_LOAD( DeleteProgram, "glDeleteProgram" );
	BL_LOAD( AttachShader, "glAttachShader" );
	BL_LOAD( BindAttribLocation, "glBindAttribLocation" );
	BL_LOAD( LinkProgram, "glLinkProgram" );
	BL_LOAD( GetProgramiv, "glGetProgramiv" );
	BL_LOAD( GetProgramInfoLog, "glGetProgramInfoLog" );
	BL_LOAD( UseProgram, "glUseProgram" );
	BL_LOAD( GetUniformLocation, "glGetUniformLocation" );
	BL_LOAD( Uniform1i, "glUniform1i" );
	BL_LOAD( Uniform3f, "glUniform3f" );
	BL_LOAD( Uniform4f, "glUniform4f" );
	BL_LOAD( Uniform4fv, "glUniform4fv" );
	BL_LOAD( UniformMatrix4fv, "glUniformMatrix4fv" );
	BL_LOAD( TexSubImage3D, "glTexSubImage3D" );
	if ( !qglTexImage3D ) {
		missing = "glTexImage3D";
	}

	bl.loaded = true;
	bl.supported = ( missing == NULL ) && glConfig.glVersion >= 2.0f
		&& glConfig.maxTextureImageUnits >= BL_NUM_UNITS;

	if ( missing ) {
		common->Printf( "Blend layers unavailable: missing %s\n", missing );
	} else if ( !bl.supported ) {
		common->Printf( "Blend layers unavailable: needs OpenGL 2.0 and %d texture image units\n", BL_NUM_UNITS );
	}
}

static GLuint BL_CompileShader( GLenum type, const char *source ) {
	GLuint shader = blgl.CreateShader( type );
	blgl.ShaderSource( shader, 1, &source, NULL );
	blgl.CompileShader( shader );
	GLint ok = 0;
	blgl.GetShaderiv( shader, BL_GL_COMPILE_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		blgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "r_blendLayers: shader failed to compile:\n%s", log );
		blgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static bool BL_CreateProgram( void ) {
	if ( bl.programTried ) {
		return bl.programOk;
	}
	bl.programTried = true;

	GLuint vs = BL_CompileShader( BL_GL_VERTEX_SHADER, blVertexShader );
	GLuint fs = BL_CompileShader( BL_GL_FRAGMENT_SHADER, blFragmentShader );
	if ( !vs || !fs ) {
		if ( vs ) {
			blgl.DeleteShader( vs );
		}
		if ( fs ) {
			blgl.DeleteShader( fs );
		}
		common->Warning( "r_blendLayers: drawing blend materials with their base layer only" );
		return false;
	}
	GLuint p = blgl.CreateProgram();
	blgl.AttachShader( p, vs );
	blgl.AttachShader( p, fs );
	// same generic attribute slots as the ARB interaction path, so the vertex setup is shared
	blgl.BindAttribLocation( p, 8, "a_st" );
	blgl.BindAttribLocation( p, 9, "a_tangent0" );
	blgl.BindAttribLocation( p, 10, "a_tangent1" );
	blgl.BindAttribLocation( p, 11, "a_normal" );
	blgl.LinkProgram( p );
	blgl.DeleteShader( vs );
	blgl.DeleteShader( fs );
	GLint ok = 0;
	blgl.GetProgramiv( p, BL_GL_LINK_STATUS, &ok );
	if ( !ok ) {
		char log[4096];
		log[0] = 0;
		blgl.GetProgramInfoLog( p, sizeof( log ), NULL, log );
		common->Warning( "r_blendLayers: program failed to link:\n%s", log );
		blgl.DeleteProgram( p );
		return false;
	}
	bl.program = p;

	blgl.UseProgram( p );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_bumpMap" ), BL_UNIT_BUMP );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_diffuseMap" ), BL_UNIT_DIFFUSE );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_specularMap" ), BL_UNIT_SPECULAR );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_specularTable" ), BL_UNIT_SPECULAR_TABLE );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_lightImage" ), BL_UNIT_LIGHT );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_lightFalloff" ), BL_UNIT_FALLOFF );
	blgl.Uniform1i( blgl.GetUniformLocation( p, "u_paint" ), BL_UNIT_PAINT );
	for ( int i = 0; i < idMaterial::MAX_BLEND_LAYERS; i++ ) {
		blgl.Uniform1i( blgl.GetUniformLocation( p, va( "u_layerBump%d", i ) ), BL_UNIT_LAYERS + i * 3 + 0 );
		blgl.Uniform1i( blgl.GetUniformLocation( p, va( "u_layerDiffuse%d", i ) ), BL_UNIT_LAYERS + i * 3 + 1 );
		blgl.Uniform1i( blgl.GetUniformLocation( p, va( "u_layerSpecular%d", i ) ), BL_UNIT_LAYERS + i * 3 + 2 );
	}
	bl.uLightOrigin = blgl.GetUniformLocation( p, "u_lightOrigin" );
	bl.uViewOrigin = blgl.GetUniformLocation( p, "u_viewOrigin" );
	bl.uLightProject = blgl.GetUniformLocation( p, "u_lightProject" );
	bl.uBumpMatrix = blgl.GetUniformLocation( p, "u_bumpMatrix" );
	bl.uDiffuseMatrix = blgl.GetUniformLocation( p, "u_diffuseMatrix" );
	bl.uSpecularMatrix = blgl.GetUniformLocation( p, "u_specularMatrix" );
	bl.uColorModulate = blgl.GetUniformLocation( p, "u_colorModulate" );
	bl.uColorAdd = blgl.GetUniformLocation( p, "u_colorAdd" );
	bl.uModelMatrix = blgl.GetUniformLocation( p, "u_modelMatrix" );
	bl.uVolumeScale = blgl.GetUniformLocation( p, "u_volumeScale" );
	bl.uVolumeBias = blgl.GetUniformLocation( p, "u_volumeBias" );
	bl.uLayerScale = blgl.GetUniformLocation( p, "u_layerScale" );
	bl.uBlendParms = blgl.GetUniformLocation( p, "u_blendParms" );
	bl.uDiffuseColor = blgl.GetUniformLocation( p, "u_diffuseColor" );
	bl.uSpecularColor = blgl.GetUniformLocation( p, "u_specularColor" );
	bl.uLightColor = blgl.GetUniformLocation( p, "u_lightColor" );
	bl.uGammaBrightness = blgl.GetUniformLocation( p, "u_gammaBrightness" );
	bl.uOptions = blgl.GetUniformLocation( p, "u_options" );
	bl.uAmbientVector = blgl.GetUniformLocation( p, "u_ambientVector" );
	blgl.UseProgram( 0 );

	bl.programOk = true;
	return true;
}

// binds a raw GL texture and invalidates the engine's texture cache for that unit
static void BL_BindRaw( int unit, GLenum target, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( target, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		if ( target == BL_GL_TEXTURE_3D ) {
			backEnd.glState.tmu[unit].current3DMap = -1;
		} else {
			backEnd.glState.tmu[unit].current2DMap = -1;
		}
	}
	backEnd.glState.currenttmu = unit;
}

// selects a unit below MAX_MULTITEXTURE_UNITS for idImage::Bind()
static void BL_SelectUnit( int unit ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	backEnd.glState.currenttmu = unit;
}

// idImage::Bind() only knows the first MAX_MULTITEXTURE_UNITS units: the layer textures above them
// are loaded through unit 0 (the bump unit, rebound for every pass anyway) and bound raw
static void BL_BindImage( int unit, idImage *image ) {
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		BL_SelectUnit( unit );
		image->Bind();
		return;
	}
	if ( image->texnum == idImage::TEXTURE_NOT_LOADED ) {
		BL_SelectUnit( 0 );
		image->Bind();
	}
	BL_BindRaw( unit, GL_TEXTURE_2D, image->texnum );
}

/*
==================
BL_UploadVolume

Back end: (re)creates the 3D texture or updates the painted box of it.
==================
*/
static bool BL_UploadVolume( void ) {
	if ( !bl.hasVolume ) {
		return false;
	}
	const blendPaintVolume_t &v = bl.volume;
	if ( !bl.texture ) {
		qglGenTextures( 1, &bl.texture );
		bl.uploadAll = true;
	}
	if ( v.size[0] != bl.texSize[0] || v.size[1] != bl.texSize[1] || v.size[2] != bl.texSize[2] ) {
		bl.uploadAll = true;
	}
	if ( !bl.dirty && !bl.uploadAll ) {
		return true;
	}
	BL_BindRaw( BL_UNIT_PAINT, BL_GL_TEXTURE_3D, bl.texture );
	qglPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
	if ( bl.uploadAll ) {
		qglTexParameteri( BL_GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		qglTexParameteri( BL_GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
		qglTexParameteri( BL_GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, BL_GL_CLAMP_TO_EDGE );
		qglTexParameteri( BL_GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, BL_GL_CLAMP_TO_EDGE );
		qglTexParameteri( BL_GL_TEXTURE_3D, BL_GL_TEXTURE_WRAP_R, BL_GL_CLAMP_TO_EDGE );
		qglTexImage3D( BL_GL_TEXTURE_3D, 0, GL_RGBA8, v.size[0], v.size[1], v.size[2], 0, GL_RGBA, GL_UNSIGNED_BYTE, v.texels.Ptr() );
		bl.texSize[0] = v.size[0];
		bl.texSize[1] = v.size[1];
		bl.texSize[2] = v.size[2];
	} else {
		// the painted box out of the whole volume
		qglPixelStorei( GL_UNPACK_ROW_LENGTH, v.size[0] );
		qglPixelStorei( BL_GL_UNPACK_IMAGE_HEIGHT, v.size[1] );
		qglPixelStorei( GL_UNPACK_SKIP_PIXELS, bl.dirtyMins[0] );
		qglPixelStorei( GL_UNPACK_SKIP_ROWS, bl.dirtyMins[1] );
		qglPixelStorei( BL_GL_UNPACK_SKIP_IMAGES, bl.dirtyMins[2] );
		blgl.TexSubImage3D( BL_GL_TEXTURE_3D, 0, bl.dirtyMins[0], bl.dirtyMins[1], bl.dirtyMins[2],
			bl.dirtyMaxs[0] - bl.dirtyMins[0] + 1, bl.dirtyMaxs[1] - bl.dirtyMins[1] + 1, bl.dirtyMaxs[2] - bl.dirtyMins[2] + 1,
			GL_RGBA, GL_UNSIGNED_BYTE, v.texels.Ptr() );
		qglPixelStorei( GL_UNPACK_ROW_LENGTH, 0 );
		qglPixelStorei( BL_GL_UNPACK_IMAGE_HEIGHT, 0 );
		qglPixelStorei( GL_UNPACK_SKIP_PIXELS, 0 );
		qglPixelStorei( GL_UNPACK_SKIP_ROWS, 0 );
		qglPixelStorei( BL_GL_UNPACK_SKIP_IMAGES, 0 );
	}
	qglPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
	BL_BindRaw( BL_UNIT_PAINT, BL_GL_TEXTURE_3D, 0 );
	bl.uploadAll = false;
	bl.dirty = false;
	return true;
}

static bool BL_Ready( void ) {
	if ( !r_blendLayers.GetBool() || !bl.hasVolume ) {
		return false;
	}
	if ( !bl.loaded ) {
		BL_LoadEntryPoints();
	}
	return bl.supported && BL_CreateProgram();
}

/*
=================================================================================

Drawing

=================================================================================
*/

/*
==================
RB_BlendLayers_IsBlendSurface

True for lit, opaque / perforated surfaces of a blend material that reach into the paint volume.
Their light interactions are drawn by RB_BlendLayers_CreateDrawInteractions() instead of the ARB
program. Cheap when r_blendLayers is off or the map has no painting.
==================
*/
bool RB_BlendLayers_IsBlendSurface( const drawSurf_t *surf ) {
	if ( !bl.hasVolume || !r_blendLayers.GetBool() || !surf || !surf->material || !surf->space || !surf->geo ) {
		return false;
	}
	const idMaterial *material = surf->material;
	if ( material->GetNumBlendLayers() == 0 || material->Coverage() == MC_TRANSLUCENT || !material->ReceivesLighting()
		|| material->GetVirtualTexture() ) {
		return false;
	}
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
		return false;
	}
	if ( !BL_Ready() ) {
		return false;
	}
	// world bounds of the surface against the volume
	const float *m = surf->space->modelMatrix;
	idMat3 axis( m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10] );
	idBounds world;
	world.FromTransformedBounds( surf->geo->bounds, idVec3( m[12], m[13], m[14] ), axis );
	return world.IntersectsBounds( bl.volume.bounds );
}

/*
==================
BL_BuildCombos

Mirrors the stage walk of RB_CreateSingleDrawInteractions() for one surface, with the light color
factored out (same as MD_BuildCombos in tr_meshdecals.cpp).
==================
*/
void R_SetDrawInteraction( const shaderStage_t *surfaceStage, const float *surfaceRegs,
						  idImage **image, idVec4 matrix[2], float color[4] );

static int BL_BuildCombos( const drawSurf_t *surf, bool allowSpecular, blCombo_t *combos, int maxCombos ) {
	const idMaterial *material = surf->material;
	const float *regs = surf->shaderRegisters;
	int numCombos = 0;

	blCombo_t inter;
	memset( &inter, 0, sizeof( inter ) );
	inter.vertexColor = SVC_IGNORE;

	#define BL_SUBMIT() \
		if ( inter.bump && numCombos < maxCombos ) { \
			blCombo_t &c = combos[numCombos++]; \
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
				BL_SUBMIT();
				inter.diffuse = NULL;
				inter.specular = NULL;
				R_SetDrawInteraction( stage, regs, &inter.bump, inter.bumpMatrix, NULL );
				break;
			case SL_DIFFUSE:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.diffuse ) {
					BL_SUBMIT();
				}
				R_SetDrawInteraction( stage, regs, &inter.diffuse, inter.diffuseMatrix, inter.diffuseColor.ToFloatPtr() );
				inter.vertexColor = stage->vertexColor;
				break;
			case SL_SPECULAR:
				if ( !regs[ stage->conditionRegister ] ) {
					break;
				}
				if ( inter.specular ) {
					BL_SUBMIT();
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
	BL_SUBMIT();
	#undef BL_SUBMIT

	return numCombos;
}

static void BL_SetVertexColor( stageVertexColor_t vertexColor ) {
	switch ( vertexColor ) {
		case SVC_MODULATE:
			blgl.Uniform4f( bl.uColorModulate, 1, 1, 1, 1 );
			blgl.Uniform4f( bl.uColorAdd, 0, 0, 0, 0 );
			break;
		case SVC_INVERSE_MODULATE:
			blgl.Uniform4f( bl.uColorModulate, -1, -1, -1, -1 );
			blgl.Uniform4f( bl.uColorAdd, 1, 1, 1, 1 );
			break;
		default:
			blgl.Uniform4f( bl.uColorModulate, 0, 0, 0, 0 );
			blgl.Uniform4f( bl.uColorAdd, 1, 1, 1, 1 );
			break;
	}
}

/*
==================
BL_BindLayers

The first bump / diffuse / specular map of each layer material; returns the number of layers.
==================
*/
static int BL_BindLayers( const idMaterial *material ) {
	idVec4 scale( 1.0f, 1.0f, 1.0f, 0.0f );
	int numLayers = 0;
	for ( int i = 0; i < material->GetNumBlendLayers() && numLayers < idMaterial::MAX_BLEND_LAYERS; i++ ) {
		const idMaterial *layer = material->GetBlendLayer( i );
		if ( !layer ) {
			break;	// layers are painted by index, so a missing one ends the list
		}
		idImage *bump = NULL, *diffuse = NULL, *specular = NULL;
		for ( int s = 0; s < layer->GetNumStages(); s++ ) {
			const shaderStage_t *stage = layer->GetStage( s );
			if ( stage->lighting == SL_BUMP && !bump ) {
				bump = stage->texture.image;
			} else if ( stage->lighting == SL_DIFFUSE && !diffuse ) {
				diffuse = stage->texture.image;
			} else if ( stage->lighting == SL_SPECULAR && !specular ) {
				specular = stage->texture.image;
			}
		}
		const int unit = BL_UNIT_LAYERS + numLayers * 3;
		BL_BindImage( unit + 0, bump ? bump : globalImages->flatNormalMap );
		BL_BindImage( unit + 1, diffuse ? diffuse : globalImages->whiteImage );
		BL_BindImage( unit + 2, specular ? specular : globalImages->blackImage );
		scale[numLayers] = material->GetBlendLayerScale( i );
		numLayers++;
	}
	scale[3] = (float)numLayers;
	blgl.Uniform4fv( bl.uLayerScale, 1, scale.ToFloatPtr() );
	return numLayers;
}

/*
==================
BL_DrawSurface

RB_CreateSingleDrawInteractions() for a blend surface and the current light, with the program bound.
==================
*/
static void BL_DrawSurface( const drawSurf_t *surf ) {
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

	blCombo_t combos[16];
	const int numCombos = BL_BuildCombos( surf, allowSpecular, combos, 16 );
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

	BL_BindLayers( surf->material );
	blgl.Uniform4f( bl.uBlendParms, surf->material->GetBlendContrast(), r_showBlendLayers.GetInteger() == 2 ? 1.0f : 0.0f, 0, 0 );

	idVec4 localLightOrigin, localViewOrigin;
	R_GlobalPointToLocal( surf->space->modelMatrix, vLight->globalLightOrigin, localLightOrigin.ToVec3() );
	R_GlobalPointToLocal( surf->space->modelMatrix, backEnd.viewDef->renderView.vieworg, localViewOrigin.ToVec3() );
	localLightOrigin[3] = 0.0f;
	localViewOrigin[3] = 1.0f;
	blgl.Uniform4fv( bl.uLightOrigin, 1, localLightOrigin.ToFloatPtr() );
	blgl.Uniform4fv( bl.uViewOrigin, 1, localViewOrigin.ToFloatPtr() );
	blgl.UniformMatrix4fv( bl.uModelMatrix, 1, GL_FALSE, surf->space->modelMatrix );

	idPlane baseProject[4];
	for ( int i = 0; i < 4; i++ ) {
		R_GlobalPlaneToLocal( surf->space->modelMatrix, vLight->lightProject[i], baseProject[i] );
	}

	idDrawVert *ac = (idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
	qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
	qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
	qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
	qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
	qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );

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

		// RB_SubmittInteraction() skips passes that can't add anything; with layers the base diffuse
		// may be black where a painted layer is not, so only a black light stage is skipped
		if ( lightColor[0] <= 0.0f && lightColor[1] <= 0.0f && lightColor[2] <= 0.0f ) {
			continue;
		}

		blgl.Uniform4fv( bl.uLightProject, 4, lightProject[0].ToFloatPtr() );
		blgl.Uniform4fv( bl.uLightColor, 1, lightColor );

		BL_SelectUnit( BL_UNIT_LIGHT );
		lightStage->texture.image->Bind();
		BL_SelectUnit( BL_UNIT_FALLOFF );
		vLight->falloffImage->Bind();

		for ( int c = 0; c < numCombos; c++ ) {
			const blCombo_t &combo = combos[c];
			// ambient lights have no specular (RB_SubmittInteraction)
			idImage *specularImage = ambient ? globalImages->blackImage : combo.specular;

			BL_SetVertexColor( combo.vertexColor );
			blgl.Uniform4fv( bl.uBumpMatrix, 2, combo.bumpMatrix[0].ToFloatPtr() );
			blgl.Uniform4fv( bl.uDiffuseMatrix, 2, combo.diffuseMatrix[0].ToFloatPtr() );
			blgl.Uniform4fv( bl.uSpecularMatrix, 2, combo.specularMatrix[0].ToFloatPtr() );
			blgl.Uniform4fv( bl.uDiffuseColor, 1, combo.diffuseColor.ToFloatPtr() );
			blgl.Uniform4fv( bl.uSpecularColor, 1, combo.specularColor.ToFloatPtr() );

			BL_SelectUnit( BL_UNIT_BUMP );
			combo.bump->Bind();
			BL_SelectUnit( BL_UNIT_DIFFUSE );
			combo.diffuse->Bind();
			BL_SelectUnit( BL_UNIT_SPECULAR );
			specularImage->Bind();

			RB_DrawElementsWithCounters( surf->geo );
		}
	}
}

/*
==================
RB_BlendLayers_CreateDrawInteractions

Called by RB_ARB2_CreateDrawInteractions() after its loop, with the same blend / depth state, for
the blend surfaces it skipped. The ARB programs are already disabled.
==================
*/
void RB_BlendLayers_CreateDrawInteractions( const drawSurf_t *surf ) {
	if ( !BL_Ready() || !BL_UploadVolume() ) {
		return;
	}

	blgl.UseProgram( bl.program );

	// world -> volume texture coordinates
	const idBounds &b = bl.volume.bounds;
	const idVec3 size = b[1] - b[0];
	blgl.Uniform4f( bl.uVolumeScale, 1.0f / size.x, 1.0f / size.y, 1.0f / size.z, 0.0f );
	blgl.Uniform4f( bl.uVolumeBias, -b[0].x / size.x, -b[0].y / size.y, -b[0].z / size.z, 0.0f );

	float gammaParm[4];
	R_PostProcess_GetShaderGammaBrightness( gammaParm );
	blgl.Uniform4fv( bl.uGammaBrightness, 1, gammaParm );
	blgl.Uniform4f( bl.uOptions, r_gammaInShader.GetBool() ? 1.0f : 0.0f, R_PostProcess_WantsUnclampedShaders() ? 0.0f : 1.0f,
		backEnd.vLight->lightShader->IsAmbientLight() ? 1.0f : 0.0f, 0.0f );

	// the stock program reads the light vector of ambient lights from the _ambient cube map, whose
	// texels hold tr.ambientLightVector (x moves to alpha without normal map compression)
	const bool normalCompression = globalImages->image_useNormalCompression.GetInteger() == 1;
	idVec3 ambientVector;
	ambientVector[0] = normalCompression ? (byte)( 255 * tr.ambientLightVector[0] ) / 255.0f : 1.0f;
	ambientVector[1] = (byte)( 255 * tr.ambientLightVector[1] ) / 255.0f;
	ambientVector[2] = (byte)( 255 * tr.ambientLightVector[2] ) / 255.0f;
	ambientVector = ambientVector * 2.0f - idVec3( 1.0f, 1.0f, 1.0f );
	blgl.Uniform3f( bl.uAmbientVector, ambientVector[0], ambientVector[1], ambientVector[2] );

	BL_SelectUnit( BL_UNIT_SPECULAR_TABLE );
	globalImages->specularTableImage->Bind();
	BL_BindRaw( BL_UNIT_PAINT, BL_GL_TEXTURE_3D, bl.texture );

	for ( int i = 8; i <= 11; i++ ) {
		qglEnableVertexAttribArrayARB( i );
	}
	qglEnableClientState( GL_COLOR_ARRAY );

	for ( ; surf; surf = surf->nextOnLight ) {
		if ( RB_MeshDecals_IsReceiver( surf ) || !RB_BlendLayers_IsBlendSurface( surf ) ) {
			continue;	// mesh decal receivers were drawn by their own shader
		}
		BL_DrawSurface( surf );
		bl.numSurfaces++;
	}

	for ( int i = 8; i <= 11; i++ ) {
		qglDisableVertexAttribArrayARB( i );
	}
	qglDisableClientState( GL_COLOR_ARRAY );
	blgl.UseProgram( 0 );
	BL_BindRaw( BL_UNIT_PAINT, BL_GL_TEXTURE_3D, 0 );
	for ( int unit = BL_NUM_UNITS - 1; unit >= 0; unit-- ) {
		if ( unit != BL_UNIT_PAINT ) {
			BL_BindRaw( unit, GL_TEXTURE_2D, 0 );
		}
	}
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );
}

/*
==================
RB_BlendLayers_EndView
==================
*/
void RB_BlendLayers_EndView( void ) {
	if ( bl.numSurfaces && r_showBlendLayers.GetInteger() == 1 ) {
		common->Printf( "blend layers: %d surface light passes\n", bl.numSurfaces );
	}
	bl.numSurfaces = 0;
}

/*
==================
R_BlendLayers_InitGL / R_BlendLayers_ShutdownGL

The volume (CPU side) survives vid_restart; the GL objects are recreated on first use.
==================
*/
void R_BlendLayers_InitGL( void ) {
	bl.loaded = false;
	bl.supported = false;
	bl.programTried = false;
	bl.programOk = false;
	bl.program = 0;
	bl.texture = 0;
	bl.texSize[0] = bl.texSize[1] = bl.texSize[2] = 0;
	BL_MarkAll();
}

void R_BlendLayers_ShutdownGL( void ) {
	if ( bl.loaded && bl.supported ) {
		if ( bl.program ) {
			blgl.DeleteProgram( bl.program );
		}
		if ( bl.texture ) {
			qglDeleteTextures( 1, &bl.texture );
		}
	}
	R_BlendLayers_InitGL();
}
// End of Code Modification - Blend Layers
