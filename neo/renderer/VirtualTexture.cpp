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

// Code Modification - Virtual Texturing: whole file is new.
//
// Sparse virtual texturing for lit surfaces, see VirtualTexture.h for the overview.
// Written for this engine from the general technique as described in public talks and papers
// (sparse virtual textures with a page table, physical page cache and a feedback pass); no code
// from other engines was used.

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/JobSystem.h"
#include "framework/miniz/miniz.h"
#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
#include "renderer/tr_postprocess.h"

#include "renderer/VirtualTexture.h"
// Code Modification - PBR Direct Lighting: shared GGX model
#include "renderer/PBRShading.h"
// End of Code Modification - PBR Direct Lighting

/*
=================================================================================

Constants and file format

=================================================================================
*/

static const int	VT_PAGE_SIZE = 128;		// texels of real content per page side
static const int	VT_BORDER = 4;			// texels of neighbour content around each page (bilinear + headroom)
static const int	VT_PADDED = VT_PAGE_SIZE + 2 * VT_BORDER;
static const int	VT_PAGE_BYTES = VT_PADDED * VT_PADDED * 4;
static const int	VT_MAX_PAGES = 1024;	// pages per side at mip 0 (128k x 128k texels)
static const int	VT_MAX_LEVELS = 11;		// log2( VT_MAX_PAGES ) + 1
static const int	VT_MAX_TEXTURES = 15;	// feedback encodes the texture index in 4 bits, 15 = nothing
// Code Modification - Virtual Texturing PBR: fourth layer, a packed ORM map (one texture, glTF channel order)
static const int	VT_NUM_LAYERS = 4;
static const int	VT_LEVEL_NONE = 15;		// page table level for "nothing resident" (never sampled once pinned)
static const int	VT_PIN_MAX_PAGES = 16;	// levels with at most this many pages stay resident
static const int	VT_HASH_SIZE = 16384;	// feedback dedupe table (power of two)

enum {
	VT_LAYER_DIFFUSE,
	VT_LAYER_NORMAL,
	VT_LAYER_SPECULAR,
	VT_LAYER_ORM		// Code Modification - Virtual Texturing PBR: R = ambient occlusion, G = roughness, B = metalness
};
static const char *vtLayerNames[VT_NUM_LAYERS] = { "diffuse", "normal", "specular", "orm" };

// .vt file: header, page directory, zlib compressed RGBA8 pages of VT_PADDED x VT_PADDED texels.
// The directory has, for every page of every level (level 0 first, rows top to bottom),
// an (offset, size) pair per present layer. All integers are little endian.
// Code Modification - Virtual Texturing PBR: version 2 files may have the ORM layer (bit 3 of layerMask);
// files without it are still written as version 1, so older builds keep reading them.
static const int	VT_FILE_VERSION = 1;
static const int	VT_FILE_VERSION_ORM = 2;
typedef struct {
	char	magic[4];		// "DVT1"
	int		version;
	int		pageSize;
	int		border;
	int		pagesWide;		// pages per side at mip 0, power of two
	int		numLevels;		// log2( pagesWide ) + 1
	int		layerMask;		// 1 << VT_LAYER_*
	int		reserved[9];
} vtFileHeader_t;

// one page table texel (GL_RGBA16): physical slot x / y, page x at its level, page y + level * 4096.
// The page coordinates are stored rather than recomputed in the shader, so a page table lookup that
// lands one sub texel across a page edge still addresses its own page (and reads into the border).
typedef struct {
	unsigned short	slotX;
	unsigned short	slotY;
	unsigned short	pageX;
	unsigned short	pageYLevel;
} vtEntry_t;

static ID_INLINE int VT_EntryLevel( const vtEntry_t &e ) {
	return e.pageYLevel >> 12;
}

/*
=================================================================================

GL entry points (own names, so nothing collides with qgl or the other modules)

=================================================================================
*/

#define VT_GL_FRAMEBUFFER				0x8D40
#define VT_GL_RENDERBUFFER				0x8D41
#define VT_GL_COLOR_ATTACHMENT0			0x8CE0
#define VT_GL_DEPTH_ATTACHMENT			0x8D00
#define VT_GL_FRAMEBUFFER_COMPLETE		0x8CD5
#define VT_GL_FRAMEBUFFER_BINDING		0x8CA6
#define VT_GL_DEPTH_COMPONENT24			0x81A6
#define VT_GL_PIXEL_PACK_BUFFER			0x88EB
#define VT_GL_STREAM_READ				0x88E1
#define VT_GL_READ_ONLY					0x88B8
#define VT_GL_FRAGMENT_SHADER			0x8B30
#define VT_GL_VERTEX_SHADER				0x8B31
#define VT_GL_COMPILE_STATUS			0x8B81
#define VT_GL_LINK_STATUS				0x8B82
#define VT_GL_TEXTURE_MAX_LEVEL			0x813D
#define VT_GL_RGBA16					0x805B
#define VT_GL_UNPACK_ROW_LENGTH			0x0CF2
#define VT_GL_UNPACK_SKIP_ROWS			0x0CF3
#define VT_GL_UNPACK_SKIP_PIXELS		0x0CF4
#define VT_GL_UNPACK_ALIGNMENT			0x0CF5
#define VT_GL_CURRENT_PROGRAM			0x8B8D	// Code Modification - Virtual Texturing PBR

typedef void	( APIENTRYP vtGenFramebuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP vtDeleteFramebuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP vtBindFramebuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP vtFramebufferRenderbuffer_t )( GLenum target, GLenum attachment, GLenum rbtarget, GLuint rb );
typedef GLenum	( APIENTRYP vtCheckFramebufferStatus_t )( GLenum target );
typedef void	( APIENTRYP vtGenRenderbuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP vtDeleteRenderbuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP vtBindRenderbuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP vtRenderbufferStorage_t )( GLenum target, GLenum internalformat, GLsizei width, GLsizei height );

typedef void	( APIENTRYP vtGenBuffers_t )( GLsizei n, GLuint *ids );
typedef void	( APIENTRYP vtDeleteBuffers_t )( GLsizei n, const GLuint *ids );
typedef void	( APIENTRYP vtBindBuffer_t )( GLenum target, GLuint id );
typedef void	( APIENTRYP vtBufferData_t )( GLenum target, ptrdiff_t size, const void *data, GLenum usage );
typedef void *	( APIENTRYP vtMapBuffer_t )( GLenum target, GLenum access );
typedef GLboolean ( APIENTRYP vtUnmapBuffer_t )( GLenum target );

typedef GLuint	( APIENTRYP vtCreateShader_t )( GLenum type );
typedef void	( APIENTRYP vtDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP vtShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP vtCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP vtGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP vtGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP vtCreateProgram_t )( void );
typedef void	( APIENTRYP vtDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP vtAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP vtBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP vtLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP vtGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP vtGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP vtUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP vtGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP vtUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP vtUniform1f_t )( GLint location, GLfloat v0 );
typedef void	( APIENTRYP vtUniform2f_t )( GLint location, GLfloat v0, GLfloat v1 );	// Code Modification - PBR Direct Lighting
typedef void	( APIENTRYP vtUniform3f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2 );
typedef void	( APIENTRYP vtUniform4f_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void	( APIENTRYP vtUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );

static struct {
	vtGenFramebuffers_t			GenFramebuffers;
	vtDeleteFramebuffers_t		DeleteFramebuffers;
	vtBindFramebuffer_t			BindFramebuffer;
	vtFramebufferRenderbuffer_t	FramebufferRenderbuffer;
	vtCheckFramebufferStatus_t	CheckFramebufferStatus;
	vtGenRenderbuffers_t		GenRenderbuffers;
	vtDeleteRenderbuffers_t		DeleteRenderbuffers;
	vtBindRenderbuffer_t		BindRenderbuffer;
	vtRenderbufferStorage_t		RenderbufferStorage;

	vtGenBuffers_t				GenBuffers;
	vtDeleteBuffers_t			DeleteBuffers;
	vtBindBuffer_t				BindBuffer;
	vtBufferData_t				BufferData;
	vtMapBuffer_t				MapBuffer;
	vtUnmapBuffer_t				UnmapBuffer;

	vtCreateShader_t			CreateShader;
	vtDeleteShader_t			DeleteShader;
	vtShaderSource_t			ShaderSource;
	vtCompileShader_t			CompileShader;
	vtGetShaderiv_t				GetShaderiv;
	vtGetShaderInfoLog_t		GetShaderInfoLog;
	vtCreateProgram_t			CreateProgram;
	vtDeleteProgram_t			DeleteProgram;
	vtAttachShader_t			AttachShader;
	vtBindAttribLocation_t		BindAttribLocation;
	vtLinkProgram_t				LinkProgram;
	vtGetProgramiv_t			GetProgramiv;
	vtGetProgramInfoLog_t		GetProgramInfoLog;
	vtUseProgram_t				UseProgram;
	vtGetUniformLocation_t		GetUniformLocation;
	vtUniform1i_t				Uniform1i;
	vtUniform1f_t				Uniform1f;
	vtUniform2f_t				Uniform2f;	// Code Modification - PBR Direct Lighting
	vtUniform3f_t				Uniform3f;
	vtUniform4f_t				Uniform4f;
	vtUniform4fv_t				Uniform4fv;
} vtgl;

/*
=================================================================================

Cvars

=================================================================================
*/

idCVar r_virtualTexture( "r_virtualTexture", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Sparse virtual texturing (MegaTexture) for materials with a 'virtualTexture' keyword. 0 keeps the original renderer path and uses the materials' fallback stages" );
idCVar vt_cachePages( "vt_cachePages", "24", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Physical page cache size in pages per side (24 = 576 pages of 128x128, about 42 MB per layer)", 4, 128 );
idCVar vt_maxPagesPerFrame( "vt_maxPagesPerFrame", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Pages streamed in per frame (each page is read, decompressed and uploaded for every layer)", 1, 256 );
idCVar vt_feedbackScale( "vt_feedbackScale", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Feedback buffer size divisor relative to the view (bigger = cheaper, but small surfaces can be missed)", 1, 32 );
idCVar vt_lodBias( "vt_lodBias", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Mip level bias of virtual texture sampling and page requests (negative = sharper, needs more pages)" );
idCVar vt_trilinear( "vt_trilinear", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Blend between two virtual texture mip levels (two page table lookups per sample)" );
idCVar vt_freeze( "vt_freeze", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_CHEAT, "Stop processing the feedback (pages neither load nor get evicted)" );
idCVar vt_showCache( "vt_showCache", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_CHEAT, "Draw a physical cache layer on screen: 1 = diffuse, 2 = normal, 3 = specular, 4 = ORM (occlusion / roughness / metalness)", 0, 4 );
idCVar vt_showLevels( "vt_showLevels", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_CHEAT, "Tint virtual textured surfaces by the mip level of the page they sample" );

/*
=================================================================================

Shaders (GLSL 1.10)

=================================================================================
*/

// The virtual texture lookup shared by the interaction shader.
// u_vtPages: x = pages per side at mip 0, y = highest mip level, z = log2( page size ), w = lod bias
// u_vtCache: x = padded page size / cache size, y = border / cache size, z = page size / cache size
//
// The page table has the same mip chain as the virtual texture (one texel per page), so with a
// texture bias of ( level - rawLod + log2( pageSize ) ) the hardware picks exactly page table level
// "level" with nearest filtering, and the derivatives stay continuous across wrapped coordinates.
static const char *vtShaderLookup =
	"uniform sampler2D u_pageTable;\n"
	"uniform vec4 u_vtPages;\n"
	"uniform vec4 u_vtCache;\n"
	"float vtRawLod( vec2 uv ) {\n"
	"	vec2 t = uv * ( u_vtPages.x * exp2( u_vtPages.z ) );\n"
	"	vec2 dx = dFdx( t );\n"
	"	vec2 dy = dFdy( t );\n"
	"	return 0.5 * log2( max( max( dot( dx, dx ), dot( dy, dy ) ), 1.0e-8 ) );\n"
	"}\n"
	// returns the physical cache coordinate in xy and the resident level in z
	"vec3 vtPhysical( vec2 uv, float level, float rawLod ) {\n"
	"	vec4 e = floor( texture2D( u_pageTable, uv, level - rawLod + u_vtPages.z ) * 65535.0 + 0.5 );\n"
	"	float lvl = floor( e.a / 4096.0 );\n"
	"	vec2 page = vec2( e.b, e.a - lvl * 4096.0 );\n"
	"	float pagesAt = u_vtPages.x / exp2( lvl );\n"
	"	vec2 d = fract( uv ) * pagesAt - page;\n"
	// a lookup across the wrap seam of a tiling texture
	"	d -= pagesAt * step( 1.5, d );\n"
	"	d += pagesAt * step( d, vec2( -0.5 ) );\n"
	"	return vec3( e.rg * u_vtCache.x + u_vtCache.y + d * u_vtCache.z, lvl );\n"
	"}\n";

// GLSL port of the stock interaction.vfp (same texture units, same math), with the bump,
// diffuse and specular inputs coming either from the virtual texture or from the material images.
static const char *vtInteractionVS =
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
	"uniform vec4 u_specularS;\n"
	"uniform vec4 u_specularT;\n"
	"uniform vec4 u_vtS;\n"
	"uniform vec4 u_vtT;\n"
	"uniform vec4 u_colorModulate;\n"
	"uniform vec4 u_colorAdd;\n"
	"varying vec3 v_light;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec4 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_diffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec2 v_vtUV;\n"
	"varying vec4 v_color;\n"
	"varying vec3 v_view;\n"			// Code Modification - PBR Direct Lighting: tangent space view vector
	"void main() {\n"
	"	gl_Position = ftransform();\n"	// invariant with the depth fill pass
	"	vec4 pos = gl_Vertex;\n"
	"	vec4 st = vec4( a_st, 0.0, 1.0 );\n"
	"	vec3 L = u_lightOrigin.xyz - pos.xyz;\n"
	"	v_light = vec3( dot( a_tangent0, L ), dot( a_tangent1, L ), dot( a_normal, L ) );\n"
	"	vec3 V = u_viewOrigin.xyz - pos.xyz;\n"
	"	vec3 H = L * inversesqrt( max( dot( L, L ), 1.0e-12 ) ) + V * inversesqrt( max( dot( V, V ), 1.0e-12 ) );\n"
	"	v_halfAngle = vec3( dot( a_tangent0, H ), dot( a_tangent1, H ), dot( a_normal, H ) );\n"
	"	v_view = vec3( dot( a_tangent0, V ), dot( a_tangent1, V ), dot( a_normal, V ) );\n"	// Code Modification - PBR Direct Lighting
	"	v_lightProj = vec4( dot( pos, u_lightProjS ), dot( pos, u_lightProjT ), 0.0, dot( pos, u_lightProjQ ) );\n"
	"	v_falloff = dot( pos, u_lightFalloffS );\n"
	"	v_bumpUV = vec2( dot( st, u_bumpS ), dot( st, u_bumpT ) );\n"
	"	v_diffuseUV = vec2( dot( st, u_diffuseS ), dot( st, u_diffuseT ) );\n"
	"	v_specularUV = vec2( dot( st, u_specularS ), dot( st, u_specularT ) );\n"
	"	v_vtUV = vec2( dot( st, u_vtS ), dot( st, u_vtT ) );\n"
	"	v_color = gl_Color * u_colorModulate + u_colorAdd;\n"
	"}\n";

static const char *vtInteractionFS =
	// Code Modification - PBR Direct Lighting: shared GGX model (PBRShading.h) and the ORM inputs
	PBR_GLSL_BRDF
	"uniform sampler2D u_orm;\n"			// 8: ORM cache layer or the material's pbrMap (virtual texture space)
	"uniform vec4 u_pbrParms;\n"			// x / y = roughness / metalness overrides (< 0 = map), z = specular scale, w = 1 ambient light
	"uniform vec2 u_pbrMode;\n"			// x = 1 GGX model, y = 1 ORM from the virtual texture layer
	"varying vec3 v_view;\n"
	// End of Code Modification - PBR Direct Lighting
	"uniform samplerCube u_lightCube;\n"	// 0
	"uniform sampler2D u_falloff;\n"		// 2
	"uniform sampler2D u_lightImage;\n"		// 3
	"uniform sampler2D u_diffuse;\n"		// 4
	"uniform sampler2D u_specular;\n"		// 5
	"uniform sampler2D u_specularTable;\n"	// 6
	"uniform sampler2D u_bump;\n"			// 7
	"uniform vec4 u_diffuseColor;\n"
	"uniform vec4 u_specularColor;\n"
	"uniform vec3 u_layerMode;\n"			// 1 = from the virtual texture, 0 = material image
	"uniform vec4 u_gammaBrightness;\n"		// xyz = brightness, w = 1 / gamma
	"uniform float u_gammaMode;\n"			// 0 = none, 1 = clamped, 2 = unclamped (HDR target)
	"uniform float u_trilinear;\n"
	"uniform float u_showLevels;\n"
	"varying vec3 v_light;\n"
	"varying vec3 v_halfAngle;\n"
	"varying vec4 v_lightProj;\n"
	"varying float v_falloff;\n"
	"varying vec2 v_bumpUV;\n"
	"varying vec2 v_diffuseUV;\n"
	"varying vec2 v_specularUV;\n"
	"varying vec2 v_vtUV;\n"
	"varying vec4 v_color;\n"
	"void main() {\n"
	// virtual texture addressing, both lookups are unconditional so the derivatives stay defined
	"	float rawLod = vtRawLod( v_vtUV );\n"
	"	float lod = clamp( rawLod + u_vtPages.w, 0.0, u_vtPages.y );\n"
	"	float level0 = floor( lod );\n"
	"	vec3 p0 = vtPhysical( v_vtUV, level0, rawLod );\n"
	"	vec3 p1 = vtPhysical( v_vtUV, min( level0 + 1.0, u_vtPages.y ), rawLod );\n"
	"	float blend = ( lod - level0 ) * u_trilinear;\n"

	"	vec4 bumpVT = mix( texture2D( u_bump, p0.xy ), texture2D( u_bump, p1.xy ), blend );\n"
	"	vec4 bumpImg = texture2D( u_bump, v_bumpUV );\n"
	// the material bump images keep x in alpha (as the stock interaction program expects)
	"	vec3 localNormal = u_layerMode.y > 0.5 ? bumpVT.xyz : bumpImg.wyz;\n"
	"	localNormal = localNormal * 2.0 - 1.0;\n"

	"	vec4 diffuseVT = mix( texture2D( u_diffuse, p0.xy ), texture2D( u_diffuse, p1.xy ), blend );\n"
	"	vec4 diffuse = u_layerMode.x > 0.5 ? diffuseVT : texture2D( u_diffuse, v_diffuseUV );\n"
	"	vec4 specVT = mix( texture2D( u_specular, p0.xy ), texture2D( u_specular, p1.xy ), blend );\n"
	"	vec4 specMap = u_layerMode.z > 0.5 ? specVT : texture2D( u_specular, v_specularUV );\n"

	"	if ( u_showLevels > 0.5 ) {\n"
	"		float l = p0.z;\n"
	"		vec3 tint = vec3( mod( l, 2.0 ), mod( floor( l / 2.0 ), 2.0 ), mod( floor( l / 4.0 ), 2.0 ) );\n"
	"		diffuse.rgb *= mix( vec3( 1.0 ), tint * 0.75 + 0.25, 0.6 );\n"
	"	}\n"

	"	vec3 lightVec = textureCube( u_lightCube, v_light ).xyz * 2.0 - 1.0;\n"
	"	vec4 light = vec4( dot( lightVec, localNormal ) );\n"
	"	light *= texture2DProj( u_lightImage, v_lightProj.xyw );\n"
	"	light *= texture2D( u_falloff, vec2( v_falloff, 0.5 ) );\n"

	// Code Modification - PBR Direct Lighting: GGX model for PBR materials (r_pbr 1), see tr_pbr.cpp for the
	// mapping of the Doom 3 inputs. u_pbrMode is uniform, so the derivatives stay defined in the branch
	// and non PBR surfaces skip the ORM fetches.
	"	vec4 color;\n"
	"	if ( u_pbrMode.x > 0.5 ) {\n"
	"		vec4 ormVT = mix( texture2D( u_orm, p0.xy ), texture2D( u_orm, p1.xy ), blend );\n"
	"		vec4 ormImg = texture2D( u_orm, v_vtUV );\n"
	"		vec3 surf = PBR_SurfaceParms( u_pbrMode.y > 0.5 ? ormVT.rgb : ormImg.rgb, u_pbrParms.xy );\n"
	"		if ( u_pbrParms.w > 0.5 ) {\n"
	// ambient light: the original diffuse response, darkened by the ambient occlusion
	"			color = light * diffuse * u_diffuseColor;\n"
	"			color.rgb *= surf.x;\n"
	"		} else {\n"
	"			vec4 radiance = u_diffuseColor * texture2DProj( u_lightImage, v_lightProj.xyw ) * texture2D( u_falloff, vec2( v_falloff, 0.5 ) );\n"
	"			color.rgb = PBR_DirectLight( localNormal, v_light, v_view, diffuse.rgb, surf.y, surf.z, u_pbrParms.z ) * radiance.rgb;\n"
	"			color.a = diffuse.a * radiance.a * dot( normalize( v_light ), normalize( localNormal ) );\n"
	"		}\n"
	"		color *= v_color;\n"
	"	} else {\n"
	"	color = diffuse * u_diffuseColor;\n"
	"	vec3 H = v_halfAngle * inversesqrt( max( dot( v_halfAngle, v_halfAngle ), 1.0e-12 ) );\n"
	"	float NdotH = dot( H, localNormal );\n"
	"	vec4 specular = texture2D( u_specularTable, vec2( NdotH, NdotH ) ) * u_specularColor;\n"
	"	color += specular * ( specMap * 2.0 );\n"
	"	color = light * color * v_color;\n"
	"	}\n"
	// End of Code Modification - PBR Direct Lighting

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

// Feedback: writes the page each pixel wants at the resolution it is drawn with.
// RGBA8: r/g = low 8 bits of page x/y, b = high bits of x | high bits of y << 4,
// a = level | texture index << 4, 255 = no request.
static const char *vtFeedbackVS =
	"#version 110\n"
	"uniform vec4 u_vtS;\n"
	"uniform vec4 u_vtT;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	gl_Position = ftransform();\n"
	"	vec4 st = vec4( gl_MultiTexCoord0.xy, 0.0, 1.0 );\n"
	"	v_uv = vec2( dot( st, u_vtS ), dot( st, u_vtT ) );\n"
	"}\n";

static const char *vtFeedbackFS =
	"#version 110\n"
	"uniform vec4 u_vtPages;\n"		// as above, w = lod bias - log2( feedback downscale )
	"uniform float u_vtIndex;\n"	// < 0: occluder only
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	if ( u_vtIndex < 0.0 ) {\n"
	"		gl_FragColor = vec4( 1.0 );\n"
	"		return;\n"
	"	}\n"
	"	vec2 t = v_uv * ( u_vtPages.x * exp2( u_vtPages.z ) );\n"
	"	vec2 dx = dFdx( t );\n"
	"	vec2 dy = dFdy( t );\n"
	"	float rawLod = 0.5 * log2( max( max( dot( dx, dx ), dot( dy, dy ) ), 1.0e-8 ) );\n"
	"	float level = floor( clamp( rawLod + u_vtPages.w, 0.0, u_vtPages.y ) );\n"
	"	float pagesAt = u_vtPages.x / exp2( level );\n"
	"	vec2 page = min( floor( fract( v_uv ) * pagesAt ), vec2( pagesAt - 1.0 ) );\n"
	"	vec2 hi = floor( page / 256.0 );\n"
	"	vec2 lo = page - hi * 256.0;\n"
	"	gl_FragColor = vec4( lo.x, lo.y, hi.x + hi.y * 16.0, level + u_vtIndex * 16.0 ) / 255.0;\n"
	"}\n";

// Code Modification - Virtual Texturing PBR: lookup helpers shared with other modules' shaders
// (reflectivity mask here, ray traced indirect light in tr_raytrace.cpp). Written once with macros
// for the texture calls, so the same code compiles as GLSL 1.10 and as core GLSL 1.30+.
// u_vtLayers: 1 per layer the bound virtual texture has (diffuse, normal, specular, orm), all 0 = none.
// u_vtCache.w: 1 = trilinear between two levels.
#define VT_GLSL_HELPERS_BODY \
	"uniform sampler2D u_vtPageTable;\n" \
	"uniform sampler2D u_vtDiffuse;\n" \
	"uniform sampler2D u_vtNormal;\n" \
	"uniform sampler2D u_vtSpecular;\n" \
	"uniform sampler2D u_vtOrm;\n" \
	"uniform vec4 u_vtPages;\n" \
	"uniform vec4 u_vtCache;\n" \
	"uniform vec4 u_vtLayers;\n" \
	"vec2 vtPhys( vec2 uv, float level, float rawLod ) {\n" \
	"	vec4 e = floor( VT_TEX_BIAS( u_vtPageTable, uv, level - rawLod + u_vtPages.z ) * 65535.0 + 0.5 );\n" \
	"	float lvl = floor( e.a / 4096.0 );\n" \
	"	vec2 page = vec2( e.b, e.a - lvl * 4096.0 );\n" \
	"	float pagesAt = u_vtPages.x / exp2( lvl );\n" \
	"	vec2 d = fract( uv ) * pagesAt - page;\n" \
	"	d -= pagesAt * step( 1.5, d );\n" \
	"	d += pagesAt * step( d, vec2( -0.5 ) );\n" \
	"	return e.rg * u_vtCache.x + u_vtCache.y + d * u_vtCache.z;\n" \
	"}\n" \
	"void vtAddress( vec2 uv, out vec2 p0, out vec2 p1, out float blend ) {\n" \
	"	vec2 t = uv * ( u_vtPages.x * exp2( u_vtPages.z ) );\n" \
	"	vec2 dx = dFdx( t );\n" \
	"	vec2 dy = dFdy( t );\n" \
	"	float rawLod = 0.5 * log2( max( max( dot( dx, dx ), dot( dy, dy ) ), 1.0e-8 ) );\n" \
	"	float lod = clamp( rawLod + u_vtPages.w, 0.0, u_vtPages.y );\n" \
	"	float level0 = floor( lod );\n" \
	"	p0 = vtPhys( uv, level0, rawLod );\n" \
	"	p1 = vtPhys( uv, min( level0 + 1.0, u_vtPages.y ), rawLod );\n" \
	"	blend = ( lod - level0 ) * u_vtCache.w;\n" \
	"}\n" \
	"vec4 vtFetch( sampler2D s, vec2 p0, vec2 p1, float blend ) {\n" \
	"	return mix( VT_TEX( s, p0 ), VT_TEX( s, p1 ), blend );\n" \
	"}\n"

static const char *vtGlslHelpers110 =
	"#define VT_TEX( s, c ) texture2D( s, c )\n"
	"#define VT_TEX_BIAS( s, c, b ) texture2D( s, c, b )\n"
	VT_GLSL_HELPERS_BODY;

static const char *vtGlslHelpersCore =
	"#define VT_TEX( s, c ) texture( s, c )\n"
	"#define VT_TEX_BIAS( s, c, b ) texture( s, c, b )\n"
	VT_GLSL_HELPERS_BODY;

// reflectivity mask of a virtual textured surface, same layout as the post-processing specular mask:
// PBR: R = F0, G = roughness, B = 1; otherwise R = specular intensity, G = B = 0.
// Drawn with vtFeedbackVS (u_vtS / u_vtT give v_uv).
static const char *vtMaskFS =
	"uniform sampler2D u_pbrMap;\n"		// the material's ORM map when the virtual texture has no ORM layer
	"uniform vec4 u_mode;\n"				// x = PBR, y / z = roughness / metalness overrides (< 0 = map)
	"uniform vec3 u_diffuseColor;\n"
	"uniform vec3 u_specularColor;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	vec2 p0, p1;\n"
	"	float blend;\n"
	"	vtAddress( v_uv, p0, p1, blend );\n"
	"	if ( u_mode.x > 0.5 ) {\n"
	"		vec3 orm = u_vtLayers.w > 0.5 ? vtFetch( u_vtOrm, p0, p1, blend ).rgb : texture2D( u_pbrMap, v_uv ).rgb;\n"
	"		float rough = u_mode.y >= 0.0 ? u_mode.y : orm.g;\n"
	"		float metal = u_mode.z >= 0.0 ? u_mode.z : orm.b;\n"
	"		vec3 albedo = vtFetch( u_vtDiffuse, p0, p1, blend ).rgb * u_diffuseColor;\n"
	"		float f0 = mix( 0.04, dot( albedo, vec3( 0.2126, 0.7152, 0.0722 ) ), metal ) * orm.r;\n"
	"		gl_FragColor = vec4( f0, rough, 1.0, 1.0 );\n"
	"	} else {\n"
	"		vec3 spec = vtFetch( u_vtSpecular, p0, p1, blend ).rgb * u_specularColor;\n"
	"		gl_FragColor = vec4( dot( spec, vec3( 0.2126, 0.7152, 0.0722 ) ), 0.0, 0.0, 1.0 );\n"
	"	}\n"
	"}\n";
// End of Code Modification - Virtual Texturing PBR

static const char *vtShowVS =
	"#version 110\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	gl_Position = gl_Vertex;\n"
	"	v_uv = gl_MultiTexCoord0.xy;\n"
	"}\n";

static const char *vtShowFS =
	"#version 110\n"
	"uniform sampler2D u_tex;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	gl_FragColor = vec4( texture2D( u_tex, v_uv ).rgb, 1.0 );\n"
	"}\n";

/*
=================================================================================

State

=================================================================================
*/

class idVTFile {
public:
	idStr			name;
	idFile *		file;
	int				index;					// in vt.textures, written into the feedback
	vtFileHeader_t	header;
	int				layerIndex[VT_NUM_LAYERS];	// position in the directory record, -1 = absent
	int				numLayers;
	unsigned int *	dir;					// totalPages * numLayers * ( offset, size )
	int				levelPages[VT_MAX_LEVELS];	// pages per side
	int				levelFirst[VT_MAX_LEVELS];	// first page of the level in the flat arrays
	int				totalPages;
	vtEntry_t *		table;					// CPU copy of the page table, all levels
	short *			slotOf;					// resident slot per page, -1 = not resident
	GLuint			tableTex;
	int				dirty[VT_MAX_LEVELS][4];	// x1, y1, x2, y2 of the changed texels, x1 > x2 = clean

	idVTFile() : file( NULL ), index( -1 ), numLayers( 0 ), dir( NULL ), totalPages( 0 ),
		table( NULL ), slotOf( NULL ), tableTex( 0 ) {}
	~idVTFile() {
		if ( file ) {
			fileSystem->CloseFile( file );
		}
		Mem_Free( dir );
		Mem_Free( table );
		Mem_Free( slotOf );
	}
	int		PageIndex( int level, int x, int y ) const { return levelFirst[level] + y * levelPages[level] + x; }
};

typedef struct {
	int		vt;			// -1 = free
	int		level;
	int		x, y;
	int		lastUsed;
	bool	pinned;
} vtSlot_t;

typedef struct {
	unsigned int	key;
	int				count;
} vtRequest_t;

// page being streamed in: read on the main thread, decompressed by the job system
typedef struct {
	idVTFile *		vtf;
	int				level, x, y;
	int				slot;
	byte *			compressed[VT_NUM_LAYERS];
	int				compressedSize[VT_NUM_LAYERS];
	byte *			pixels[VT_NUM_LAYERS];
	bool			ok;
} vtLoad_t;

static struct vtState_t {
	bool		entryPointsLoaded;
	bool		supported;
	bool		pboSupported;
	bool		failed;					// GL resources could not be created; retried after vid_restart
	bool		allocated;

	GLuint		progInteraction;
	GLuint		progFeedback;
	GLuint		progShow;
	GLuint		progMask;		// Code Modification - Virtual Texturing PBR: reflectivity mask (SSR / probes)

	// interaction uniform locations
	GLint		uLightOrigin, uViewOrigin, uLightProjS, uLightProjT, uLightProjQ, uLightFalloffS;
	GLint		uBumpS, uBumpT, uDiffuseS, uDiffuseT, uSpecularS, uSpecularT, uVtS, uVtT;
	GLint		uColorModulate, uColorAdd, uDiffuseColor, uSpecularColor, uLayerMode;
	GLint		uGammaBrightness, uGammaMode, uTrilinear, uShowLevels, uVtPages, uVtCache;
	// Code Modification - PBR Direct Lighting
	GLint		uPbrParms, uPbrMode;
	bool		pbrUnits;			// a ninth texture image unit for the ORM input
	bool		pbrSurface;			// the surface being drawn uses the GGX model
	bool		pbrBound;			// unit 8 was bound during this chain
	// End of Code Modification - PBR Direct Lighting
	// feedback uniform locations
	GLint		fVtS, fVtT, fVtPages, fVtIndex;

	// physical cache
	GLuint		cacheTex[VT_NUM_LAYERS];
	int			cachePagesPerSide;
	int			cacheSize;				// texels per side
	vtSlot_t *	slots;
	int			numSlots;
	idList<int>	freeSlots;

	idVTFile *	textures[VT_MAX_TEXTURES];
	idStrList	failedNames;			// not retried every frame

	// feedback target
	GLuint		fbo, fbColor, fbDepth;
	int			fbWidth, fbHeight;
	GLuint		pbo[2];
	int			pboWidth[2], pboHeight[2];
	bool		pboPending[2];
	int			pboNext;
	byte *		syncPixels;				// readback without pixel buffer objects
	int			syncWidth, syncHeight;
	bool		syncPending;

	int			frame;					// increments per processed feedback
	int			lastFeedbackFrame;		// backEnd.frameCount of the last feedback pass

	// feedback analysis scratch
	unsigned int *	hashKeys;
	int *			hashStamp;
	int				hashGeneration;
	idList<vtRequest_t>	missing;

	// streaming scratch
	vtLoad_t		loads[256];
	byte *			loadBuffer;			// decompressed pixels for all loads of a frame
	int				loadBufferSize;

	// stats (vt_info)
	int			statLoaded;
	int			statEvicted;
	int			statCacheFull;
	int			statRequested;
} vt;

/*
=================================================================================

Helpers

=================================================================================
*/

static void *VT_GetProc( const char *name, const char *alt ) {
	void *p = (void *)GLimp_ExtensionPointer( name );
	if ( !p && alt ) {
		p = (void *)GLimp_ExtensionPointer( alt );
	}
	return p;
}

#define VT_LOAD( member, name, alt ) \
	vtgl.member = ( vt##member##_t )VT_GetProc( name, alt ); \
	if ( !vtgl.member ) { missing = name; }

static void VT_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &vtgl, 0, sizeof( vtgl ) );

	VT_LOAD( GenFramebuffers, "glGenFramebuffers", "glGenFramebuffersEXT" );
	VT_LOAD( DeleteFramebuffers, "glDeleteFramebuffers", "glDeleteFramebuffersEXT" );
	VT_LOAD( BindFramebuffer, "glBindFramebuffer", "glBindFramebufferEXT" );
	VT_LOAD( FramebufferRenderbuffer, "glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT" );
	VT_LOAD( CheckFramebufferStatus, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT" );
	VT_LOAD( GenRenderbuffers, "glGenRenderbuffers", "glGenRenderbuffersEXT" );
	VT_LOAD( DeleteRenderbuffers, "glDeleteRenderbuffers", "glDeleteRenderbuffersEXT" );
	VT_LOAD( BindRenderbuffer, "glBindRenderbuffer", "glBindRenderbufferEXT" );
	VT_LOAD( RenderbufferStorage, "glRenderbufferStorage", "glRenderbufferStorageEXT" );

	VT_LOAD( CreateShader, "glCreateShader", NULL );
	VT_LOAD( DeleteShader, "glDeleteShader", NULL );
	VT_LOAD( ShaderSource, "glShaderSource", NULL );
	VT_LOAD( CompileShader, "glCompileShader", NULL );
	VT_LOAD( GetShaderiv, "glGetShaderiv", NULL );
	VT_LOAD( GetShaderInfoLog, "glGetShaderInfoLog", NULL );
	VT_LOAD( CreateProgram, "glCreateProgram", NULL );
	VT_LOAD( DeleteProgram, "glDeleteProgram", NULL );
	VT_LOAD( AttachShader, "glAttachShader", NULL );
	VT_LOAD( BindAttribLocation, "glBindAttribLocation", NULL );
	VT_LOAD( LinkProgram, "glLinkProgram", NULL );
	VT_LOAD( GetProgramiv, "glGetProgramiv", NULL );
	VT_LOAD( GetProgramInfoLog, "glGetProgramInfoLog", NULL );
	VT_LOAD( UseProgram, "glUseProgram", NULL );
	VT_LOAD( GetUniformLocation, "glGetUniformLocation", NULL );
	VT_LOAD( Uniform1i, "glUniform1i", NULL );
	VT_LOAD( Uniform1f, "glUniform1f", NULL );
	VT_LOAD( Uniform2f, "glUniform2f", NULL );	// Code Modification - PBR Direct Lighting
	VT_LOAD( Uniform3f, "glUniform3f", NULL );
	VT_LOAD( Uniform4f, "glUniform4f", NULL );
	VT_LOAD( Uniform4fv, "glUniform4fv", NULL );

	const char *missingCore = missing;

	// pixel buffer objects are optional (the readback is synchronous without them)
	missing = NULL;
	VT_LOAD( GenBuffers, "glGenBuffers", "glGenBuffersARB" );
	VT_LOAD( DeleteBuffers, "glDeleteBuffers", "glDeleteBuffersARB" );
	VT_LOAD( BindBuffer, "glBindBuffer", "glBindBufferARB" );
	VT_LOAD( BufferData, "glBufferData", "glBufferDataARB" );
	VT_LOAD( MapBuffer, "glMapBuffer", "glMapBufferARB" );
	VT_LOAD( UnmapBuffer, "glUnmapBuffer", "glUnmapBufferARB" );
	vt.pboSupported = ( missing == NULL ) && ( glConfig.glVersion >= 2.1f || R_CheckExtension( "GL_ARB_pixel_buffer_object" ) );

	vt.entryPointsLoaded = true;
	// eight texture image units: the interaction shader uses units 0 - 7
	vt.supported = ( missingCore == NULL ) && glConfig.glVersion >= 2.0f && glConfig.maxTextureImageUnits >= 8
		&& glConfig.maxTextureSize >= 2048;

	if ( missingCore ) {
		common->Printf( "Virtual texturing unavailable: missing %s\n", missingCore );
	} else if ( !vt.supported ) {
		common->Printf( "Virtual texturing unavailable: needs OpenGL 2.0 with 8 texture image units\n" );
	} else {
		common->Printf( "Virtual texturing available (r_virtualTexture)%s\n", vt.pboSupported ? "" : ", synchronous feedback readback" );
	}
}

// binds a raw GL texture and invalidates the engine's binding cache for that unit
static void VT_BindTexture( int unit, GLuint tex ) {
	backEnd.glState.currenttmu = unit;
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	if ( unit < MAX_MULTITEXTURE_UNITS ) {
		backEnd.glState.tmu[unit].current2DMap = -1;
	}
}

// selects a unit for idImage::Bind() without touching the client state (as the ARB2 path does)
static void VT_SelectUnit( int unit ) {
	backEnd.glState.currenttmu = unit;
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
}

static GLuint VT_CompileShader( GLenum type, const char *source, const char *source2, const char *name ) {
	GLuint shader = vtgl.CreateShader( type );
	const char *sources[3];
	int count = 0;
	if ( source2 ) {
		// the lookup helpers are inserted after the #version line of the main source
		sources[count++] = "#version 110\n";
		sources[count++] = source2;
	}
	sources[count++] = source;
	vtgl.ShaderSource( shader, count, sources, NULL );
	vtgl.CompileShader( shader );
	GLint status = 0;
	vtgl.GetShaderiv( shader, VT_GL_COMPILE_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		vtgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Warning( "Virtual texturing: %s shader '%s' failed to compile:\n%s", type == VT_GL_VERTEX_SHADER ? "vertex" : "fragment", name, log );
		vtgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static GLuint VT_LinkProgram( const char *vs, const char *fs, const char *fsPrefix, const char *name, bool interactionAttribs ) {
	GLuint v = VT_CompileShader( VT_GL_VERTEX_SHADER, vs, NULL, name );
	GLuint f = VT_CompileShader( VT_GL_FRAGMENT_SHADER, fs, fsPrefix, name );
	if ( !v || !f ) {
		if ( v ) {
			vtgl.DeleteShader( v );
		}
		if ( f ) {
			vtgl.DeleteShader( f );
		}
		return 0;
	}
	GLuint prog = vtgl.CreateProgram();
	vtgl.AttachShader( prog, v );
	vtgl.AttachShader( prog, f );
	if ( interactionAttribs ) {
		// the same generic attribute indexes the ARB2 interaction path feeds
		vtgl.BindAttribLocation( prog, 8, "a_st" );
		vtgl.BindAttribLocation( prog, 9, "a_tangent0" );
		vtgl.BindAttribLocation( prog, 10, "a_tangent1" );
		vtgl.BindAttribLocation( prog, 11, "a_normal" );
	}
	vtgl.LinkProgram( prog );
	vtgl.DeleteShader( v );
	vtgl.DeleteShader( f );
	GLint status = 0;
	vtgl.GetProgramiv( prog, VT_GL_LINK_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		vtgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Warning( "Virtual texturing: program '%s' failed to link:\n%s", name, log );
		vtgl.DeleteProgram( prog );
		return 0;
	}
	return prog;
}

static void VT_SetSampler( GLuint prog, const char *name, int unit ) {
	GLint loc = vtgl.GetUniformLocation( prog, name );
	if ( loc >= 0 ) {
		vtgl.Uniform1i( loc, unit );
	}
}

static bool VT_CreatePrograms( void ) {
	vt.progInteraction = VT_LinkProgram( vtInteractionVS, vtInteractionFS, vtShaderLookup, "interaction", true );
	vt.progFeedback = VT_LinkProgram( vtFeedbackVS, vtFeedbackFS, NULL, "feedback", false );
	vt.progShow = VT_LinkProgram( vtShowVS, vtShowFS, NULL, "show cache", false );
	// Code Modification - Virtual Texturing PBR
	vt.progMask = VT_LinkProgram( vtFeedbackVS, vtMaskFS, vtGlslHelpers110, "reflectivity mask", false );
	// End of Code Modification - Virtual Texturing PBR
	if ( !vt.progInteraction || !vt.progFeedback || !vt.progShow || !vt.progMask ) {
		return false;
	}

	GLuint p = vt.progInteraction;
	vtgl.UseProgram( p );
	VT_SetSampler( p, "u_lightCube", 0 );
	VT_SetSampler( p, "u_pageTable", 1 );
	VT_SetSampler( p, "u_falloff", 2 );
	VT_SetSampler( p, "u_lightImage", 3 );
	VT_SetSampler( p, "u_diffuse", 4 );
	VT_SetSampler( p, "u_specular", 5 );
	VT_SetSampler( p, "u_specularTable", 6 );
	VT_SetSampler( p, "u_bump", 7 );
	vt.uLightOrigin = vtgl.GetUniformLocation( p, "u_lightOrigin" );
	vt.uViewOrigin = vtgl.GetUniformLocation( p, "u_viewOrigin" );
	vt.uLightProjS = vtgl.GetUniformLocation( p, "u_lightProjS" );
	vt.uLightProjT = vtgl.GetUniformLocation( p, "u_lightProjT" );
	vt.uLightProjQ = vtgl.GetUniformLocation( p, "u_lightProjQ" );
	vt.uLightFalloffS = vtgl.GetUniformLocation( p, "u_lightFalloffS" );
	vt.uBumpS = vtgl.GetUniformLocation( p, "u_bumpS" );
	vt.uBumpT = vtgl.GetUniformLocation( p, "u_bumpT" );
	vt.uDiffuseS = vtgl.GetUniformLocation( p, "u_diffuseS" );
	vt.uDiffuseT = vtgl.GetUniformLocation( p, "u_diffuseT" );
	vt.uSpecularS = vtgl.GetUniformLocation( p, "u_specularS" );
	vt.uSpecularT = vtgl.GetUniformLocation( p, "u_specularT" );
	vt.uVtS = vtgl.GetUniformLocation( p, "u_vtS" );
	vt.uVtT = vtgl.GetUniformLocation( p, "u_vtT" );
	vt.uColorModulate = vtgl.GetUniformLocation( p, "u_colorModulate" );
	vt.uColorAdd = vtgl.GetUniformLocation( p, "u_colorAdd" );
	vt.uDiffuseColor = vtgl.GetUniformLocation( p, "u_diffuseColor" );
	vt.uSpecularColor = vtgl.GetUniformLocation( p, "u_specularColor" );
	vt.uLayerMode = vtgl.GetUniformLocation( p, "u_layerMode" );
	vt.uGammaBrightness = vtgl.GetUniformLocation( p, "u_gammaBrightness" );
	vt.uGammaMode = vtgl.GetUniformLocation( p, "u_gammaMode" );
	vt.uTrilinear = vtgl.GetUniformLocation( p, "u_trilinear" );
	vt.uShowLevels = vtgl.GetUniformLocation( p, "u_showLevels" );
	vt.uVtPages = vtgl.GetUniformLocation( p, "u_vtPages" );
	vt.uVtCache = vtgl.GetUniformLocation( p, "u_vtCache" );
	// Code Modification - PBR Direct Lighting: the ORM input needs unit 8; without it the sampler shares the
	// diffuse unit (same sampler type, never read because u_pbrMode stays 0)
	vt.pbrUnits = glConfig.maxTextureImageUnits >= 9;
	VT_SetSampler( p, "u_orm", vt.pbrUnits ? 8 : 4 );
	vt.uPbrParms = vtgl.GetUniformLocation( p, "u_pbrParms" );
	vt.uPbrMode = vtgl.GetUniformLocation( p, "u_pbrMode" );
	// End of Code Modification - PBR Direct Lighting

	p = vt.progFeedback;
	vtgl.UseProgram( p );
	vt.fVtS = vtgl.GetUniformLocation( p, "u_vtS" );
	vt.fVtT = vtgl.GetUniformLocation( p, "u_vtT" );
	vt.fVtPages = vtgl.GetUniformLocation( p, "u_vtPages" );
	vt.fVtIndex = vtgl.GetUniformLocation( p, "u_vtIndex" );

	vtgl.UseProgram( vt.progShow );
	VT_SetSampler( vt.progShow, "u_tex", 0 );

	vtgl.UseProgram( 0 );
	return true;
}

/*
=================================================================================

Page cache

=================================================================================
*/

static void VT_FreeTexture( int i );

static void VT_FreeFeedbackTarget( void ) {
	if ( vt.fbo ) {
		vtgl.DeleteFramebuffers( 1, &vt.fbo );
	}
	if ( vt.fbColor ) {
		vtgl.DeleteRenderbuffers( 1, &vt.fbColor );
	}
	if ( vt.fbDepth ) {
		vtgl.DeleteRenderbuffers( 1, &vt.fbDepth );
	}
	vt.fbo = vt.fbColor = vt.fbDepth = 0;
	vt.fbWidth = vt.fbHeight = 0;
}

// frees every GL object and all loaded virtual textures; the next active frame reallocates
static void VT_FreeAll( void ) {
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		VT_FreeTexture( i );
	}
	vt.failedNames.Clear();

	if ( !vt.entryPointsLoaded || !vt.supported ) {
		return;
	}

	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		if ( vt.cacheTex[i] ) {
			qglDeleteTextures( 1, &vt.cacheTex[i] );
			vt.cacheTex[i] = 0;
		}
	}
	VT_FreeFeedbackTarget();
	if ( vt.pboSupported ) {
		for ( int i = 0; i < 2; i++ ) {
			if ( vt.pbo[i] ) {
				vtgl.DeleteBuffers( 1, &vt.pbo[i] );
				vt.pbo[i] = 0;
			}
			vt.pboPending[i] = false;
		}
	}
	if ( vt.progInteraction ) {
		vtgl.DeleteProgram( vt.progInteraction );
	}
	if ( vt.progFeedback ) {
		vtgl.DeleteProgram( vt.progFeedback );
	}
	if ( vt.progShow ) {
		vtgl.DeleteProgram( vt.progShow );
	}
	// Code Modification - Virtual Texturing PBR
	if ( vt.progMask ) {
		vtgl.DeleteProgram( vt.progMask );
	}
	vt.progMask = 0;
	// End of Code Modification - Virtual Texturing PBR
	vt.progInteraction = vt.progFeedback = vt.progShow = 0;

	Mem_Free( vt.slots );
	vt.slots = NULL;
	vt.numSlots = 0;
	vt.freeSlots.Clear();
	vt.missing.Clear();
	Mem_Free( vt.syncPixels );
	vt.syncPixels = NULL;
	vt.syncPending = false;
	Mem_Free( vt.hashKeys );
	vt.hashKeys = NULL;
	Mem_Free( vt.hashStamp );
	vt.hashStamp = NULL;
	Mem_Free( vt.loadBuffer );
	vt.loadBuffer = NULL;
	vt.loadBufferSize = 0;
	vt.allocated = false;
}

static bool VT_Allocate( void ) {
	if ( !VT_CreatePrograms() ) {
		return false;
	}

	// the cache size is limited by the maximum texture size and the 8 bit slot coordinates
	int pagesPerSide = vt_cachePages.GetInteger();
	pagesPerSide = Min( pagesPerSide, glConfig.maxTextureSize / VT_PADDED );
	pagesPerSide = Min( pagesPerSide, 255 );
	pagesPerSide = Max( pagesPerSide, 2 );
	vt.cachePagesPerSide = pagesPerSide;
	vt.cacheSize = pagesPerSide * VT_PADDED;
	vt.numSlots = pagesPerSide * pagesPerSide;
	vt.slots = (vtSlot_t *)Mem_Alloc( vt.numSlots * sizeof( vtSlot_t ) );
	vt.freeSlots.SetNum( 0, false );
	vt.freeSlots.Resize( vt.numSlots );
	for ( int i = vt.numSlots - 1; i >= 0; i-- ) {
		vt.slots[i].vt = -1;
		vt.slots[i].lastUsed = -1;
		vt.slots[i].pinned = false;
		vt.freeSlots.Append( i );
	}
	// the layer textures are created when the first virtual texture that has the layer loads
	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		vt.cacheTex[i] = 0;
	}

	vt.hashKeys = (unsigned int *)Mem_Alloc( VT_HASH_SIZE * sizeof( unsigned int ) );
	vt.hashStamp = (int *)Mem_ClearedAlloc( VT_HASH_SIZE * sizeof( int ) );
	vt.hashGeneration = 0;

	vt.loadBufferSize = 0;
	vt.loadBuffer = NULL;
	vt.frame = 1;
	vt.lastFeedbackFrame = -1;
	vt.pboNext = 0;
	vt.allocated = true;

	vt_cachePages.ClearModified();
	common->Printf( "Virtual texturing: %dx%d page cache (%d pages, %d x %d texels per layer)\n",
		pagesPerSide, pagesPerSide, vt.numSlots, vt.cacheSize, vt.cacheSize );
	return true;
}

static bool VT_EnsureLayerTexture( int layer ) {
	if ( vt.cacheTex[layer] ) {
		return true;
	}
	qglGetError();
	GLuint tex;
	qglGenTextures( 1, &tex );
	VT_BindTexture( 0, tex );
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, vt.cacheSize, vt.cacheSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, VT_GL_TEXTURE_MAX_LEVEL, 0 );
	VT_BindTexture( 0, 0 );
	if ( qglGetError() != GL_NO_ERROR ) {
		qglDeleteTextures( 1, &tex );
		common->Warning( "Virtual texturing: could not allocate the %s page cache (%d x %d), lower vt_cachePages", vtLayerNames[layer], vt.cacheSize, vt.cacheSize );
		return false;
	}
	vt.cacheTex[layer] = tex;
	return true;
}

/*
=================================================================================

Page table maintenance

=================================================================================
*/

static void VT_MarkDirty( idVTFile *vtf, int level, int x1, int y1, int x2, int y2 ) {
	int *d = vtf->dirty[level];
	if ( d[0] > d[2] ) {
		d[0] = x1; d[1] = y1; d[2] = x2; d[3] = y2;
	} else {
		d[0] = Min( d[0], x1 ); d[1] = Min( d[1], y1 );
		d[2] = Max( d[2], x2 ); d[3] = Max( d[3], y2 );
	}
}

// page (level, x, y) became resident in slot: every texel in its footprint that currently points to
// a coarser page (or nothing) now points to it
static void VT_TableInsert( idVTFile *vtf, int level, int x, int y, int slot ) {
	vtEntry_t e;
	e.slotX = (unsigned short)( slot % vt.cachePagesPerSide );
	e.slotY = (unsigned short)( slot / vt.cachePagesPerSide );
	e.pageX = (unsigned short)x;
	e.pageYLevel = (unsigned short)( y | ( level << 12 ) );

	for ( int l = level; l >= 0; l-- ) {
		const int s = level - l;
		const int x1 = x << s, y1 = y << s;
		const int x2 = ( ( x + 1 ) << s ) - 1, y2 = ( ( y + 1 ) << s ) - 1;
		const int w = vtf->levelPages[l];
		vtEntry_t *row = vtf->table + vtf->levelFirst[l];
		for ( int yy = y1; yy <= y2; yy++ ) {
			for ( int xx = x1; xx <= x2; xx++ ) {
				vtEntry_t &t = row[yy * w + xx];
				if ( VT_EntryLevel( t ) > level ) {
					t = e;
				}
			}
		}
		VT_MarkDirty( vtf, l, x1, y1, x2, y2 );
	}
}

// page (level, x, y) left the cache: texels that pointed to it fall back to whatever covers the parent
static void VT_TableRemove( idVTFile *vtf, int level, int x, int y ) {
	vtEntry_t fallback;
	if ( level + 1 < vtf->header.numLevels ) {
		fallback = vtf->table[vtf->PageIndex( level + 1, x >> 1, y >> 1 )];
	} else {
		fallback.slotX = fallback.slotY = fallback.pageX = 0;
		fallback.pageYLevel = (unsigned short)( VT_LEVEL_NONE << 12 );
	}

	for ( int l = level; l >= 0; l-- ) {
		const int s = level - l;
		const int x1 = x << s, y1 = y << s;
		const int x2 = ( ( x + 1 ) << s ) - 1, y2 = ( ( y + 1 ) << s ) - 1;
		const int w = vtf->levelPages[l];
		vtEntry_t *row = vtf->table + vtf->levelFirst[l];
		for ( int yy = y1; yy <= y2; yy++ ) {
			for ( int xx = x1; xx <= x2; xx++ ) {
				vtEntry_t &t = row[yy * w + xx];
				if ( VT_EntryLevel( t ) == level ) {
					t = fallback;
				}
			}
		}
		VT_MarkDirty( vtf, l, x1, y1, x2, y2 );
	}
}

static void VT_UploadTable( idVTFile *vtf, bool all ) {
	VT_BindTexture( 0, vtf->tableTex );
	qglPixelStorei( VT_GL_UNPACK_ALIGNMENT, 1 );
	for ( int l = 0; l < vtf->header.numLevels; l++ ) {
		int *d = vtf->dirty[l];
		const int w = vtf->levelPages[l];
		if ( all ) {
			d[0] = 0; d[1] = 0; d[2] = w - 1; d[3] = w - 1;
		}
		if ( d[0] > d[2] ) {
			continue;
		}
		qglPixelStorei( VT_GL_UNPACK_ROW_LENGTH, w );
		qglPixelStorei( VT_GL_UNPACK_SKIP_PIXELS, d[0] );
		qglPixelStorei( VT_GL_UNPACK_SKIP_ROWS, d[1] );
		qglTexSubImage2D( GL_TEXTURE_2D, l, d[0], d[1], d[2] - d[0] + 1, d[3] - d[1] + 1,
			GL_RGBA, GL_UNSIGNED_SHORT, vtf->table + vtf->levelFirst[l] );
		d[0] = 1; d[2] = 0;	// clean
	}
	qglPixelStorei( VT_GL_UNPACK_ROW_LENGTH, 0 );
	qglPixelStorei( VT_GL_UNPACK_SKIP_PIXELS, 0 );
	qglPixelStorei( VT_GL_UNPACK_SKIP_ROWS, 0 );
	qglPixelStorei( VT_GL_UNPACK_ALIGNMENT, 4 );
	VT_BindTexture( 0, 0 );
}

/*
=================================================================================

Streaming

=================================================================================
*/

static void VT_EvictSlot( int slot ) {
	vtSlot_t &s = vt.slots[slot];
	if ( s.vt < 0 ) {
		return;
	}
	idVTFile *vtf = vt.textures[s.vt];
	if ( vtf ) {
		vtf->slotOf[vtf->PageIndex( s.level, s.x, s.y )] = -1;
		VT_TableRemove( vtf, s.level, s.x, s.y );
	}
	s.vt = -1;
	s.pinned = false;
	vt.statEvicted++;
}

// a free slot, or the least recently used one that wasn't needed by the latest feedback
static int VT_AllocSlot( void ) {
	if ( vt.freeSlots.Num() ) {
		int slot = vt.freeSlots[vt.freeSlots.Num() - 1];
		vt.freeSlots.RemoveIndex( vt.freeSlots.Num() - 1 );
		return slot;
	}
	int best = -1;
	int bestUsed = vt.frame;
	for ( int i = 0; i < vt.numSlots; i++ ) {
		const vtSlot_t &s = vt.slots[i];
		if ( s.pinned || s.lastUsed >= bestUsed ) {
			continue;
		}
		best = i;
		bestUsed = s.lastUsed;
	}
	if ( best >= 0 ) {
		VT_EvictSlot( best );
	}
	return best;
}

// reads the compressed layers of a page (main thread, the file system isn't thread safe)
static bool VT_ReadPage( vtLoad_t &ld ) {
	idVTFile *vtf = ld.vtf;
	const int page = vtf->PageIndex( ld.level, ld.x, ld.y );
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		ld.compressed[l] = NULL;
		ld.compressedSize[l] = 0;
		if ( vtf->layerIndex[l] < 0 ) {
			continue;
		}
		const unsigned int *rec = vtf->dir + ( page * vtf->numLayers + vtf->layerIndex[l] ) * 2;
		const int offset = (int)rec[0];
		const int size = (int)rec[1];
		if ( size <= 0 || size > VT_PAGE_BYTES * 2 ) {
			return false;
		}
		ld.compressed[l] = (byte *)Mem_Alloc( size );
		ld.compressedSize[l] = size;
		if ( vtf->file->Seek( offset, FS_SEEK_SET ) != 0 || vtf->file->Read( ld.compressed[l], size ) != size ) {
			return false;
		}
	}
	return true;
}

// job: decompress the pages (no allocation, no engine calls)
static void VT_DecompressJob( void *data, int begin, int end ) {
	vtLoad_t *loads = (vtLoad_t *)data;
	for ( int i = begin; i < end; i++ ) {
		vtLoad_t &ld = loads[i];
		if ( !ld.ok ) {
			continue;
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			if ( !ld.compressed[l] ) {
				continue;
			}
			mz_ulong len = VT_PAGE_BYTES;
			if ( mz_uncompress( ld.pixels[l], &len, ld.compressed[l], (mz_ulong)ld.compressedSize[l] ) != MZ_OK || len != (mz_ulong)VT_PAGE_BYTES ) {
				ld.ok = false;
				break;
			}
		}
	}
}

static void VT_UploadPage( const vtLoad_t &ld ) {
	const int sx = ( ld.slot % vt.cachePagesPerSide ) * VT_PADDED;
	const int sy = ( ld.slot / vt.cachePagesPerSide ) * VT_PADDED;
	qglPixelStorei( VT_GL_UNPACK_ALIGNMENT, 4 );
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( !ld.compressed[l] || !vt.cacheTex[l] ) {
			continue;
		}
		VT_BindTexture( 0, vt.cacheTex[l] );
		qglTexSubImage2D( GL_TEXTURE_2D, 0, sx, sy, VT_PADDED, VT_PADDED, GL_RGBA, GL_UNSIGNED_BYTE, ld.pixels[l] );
	}
	VT_BindTexture( 0, 0 );
}

// streams in a batch of pages: read (main thread), decompress (jobs), upload + page table (main thread)
static int VT_LoadPages( idVTFile **vtfs, const int *levels, const int *xs, const int *ys, int count, bool pin ) {
	count = Min( count, (int)( sizeof( vt.loads ) / sizeof( vt.loads[0] ) ) );
	if ( count <= 0 ) {
		return 0;
	}

	const int needed = count * VT_NUM_LAYERS * VT_PAGE_BYTES;
	if ( vt.loadBufferSize < needed ) {
		Mem_Free( vt.loadBuffer );
		vt.loadBuffer = (byte *)Mem_Alloc( needed );
		vt.loadBufferSize = needed;
	}

	int numLoads = 0;
	for ( int i = 0; i < count; i++ ) {
		vtLoad_t &ld = vt.loads[numLoads];
		ld.vtf = vtfs[i];
		ld.level = levels[i];
		ld.x = xs[i];
		ld.y = ys[i];
		ld.slot = VT_AllocSlot();
		if ( ld.slot < 0 ) {
			vt.statCacheFull++;
			break;	// everything in the cache is needed right now
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			ld.pixels[l] = vt.loadBuffer + ( numLoads * VT_NUM_LAYERS + l ) * VT_PAGE_BYTES;
		}
		ld.ok = VT_ReadPage( ld );
		numLoads++;
	}

	jobSystem->ParallelFor( "vtDecompress", VT_DecompressJob, vt.loads, numLoads, 1 );

	int loaded = 0;
	for ( int i = 0; i < numLoads; i++ ) {
		vtLoad_t &ld = vt.loads[i];
		if ( ld.ok ) {
			VT_UploadPage( ld );
			vtSlot_t &s = vt.slots[ld.slot];
			s.vt = ld.vtf->index;
			s.level = ld.level;
			s.x = ld.x;
			s.y = ld.y;
			s.lastUsed = vt.frame;
			s.pinned = pin;
			ld.vtf->slotOf[ld.vtf->PageIndex( ld.level, ld.x, ld.y )] = (short)ld.slot;
			VT_TableInsert( ld.vtf, ld.level, ld.x, ld.y, ld.slot );
			loaded++;
			vt.statLoaded++;
		} else {
			common->Warning( "Virtual texturing: bad page %d/%d/%d in '%s'", ld.level, ld.x, ld.y, ld.vtf->name.c_str() );
			vt.freeSlots.Append( ld.slot );
		}
		for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
			Mem_Free( ld.compressed[l] );
			ld.compressed[l] = NULL;
		}
	}
	return loaded;
}

/*
=================================================================================

Virtual texture files

=================================================================================
*/

static void VT_FreeTexture( int i ) {
	idVTFile *vtf = vt.textures[i];
	if ( !vtf ) {
		return;
	}
	if ( vt.slots ) {
		for ( int s = 0; s < vt.numSlots; s++ ) {
			if ( vt.slots[s].vt == i ) {
				vt.slots[s].vt = -1;
				vt.slots[s].pinned = false;
				vt.freeSlots.Append( s );
			}
		}
	}
	if ( vtf->tableTex && vt.entryPointsLoaded ) {
		qglDeleteTextures( 1, &vtf->tableTex );
	}
	delete vtf;
	vt.textures[i] = NULL;
}

static idStr VT_FileName( const char *name ) {
	idStr fileName = name;
	fileName.BackSlashesToSlashes();
	fileName.SetFileExtension( "vt" );
	return fileName;
}

static bool VT_ReadHeader( idFile *f, vtFileHeader_t &h, const char *fileName ) {
	if ( f->Read( &h, sizeof( h ) ) != sizeof( h ) || memcmp( h.magic, "DVT1", 4 ) != 0 ) {
		common->Warning( "Virtual texturing: '%s' is not a virtual texture", fileName );
		return false;
	}
	h.version = LittleInt( h.version );
	h.pageSize = LittleInt( h.pageSize );
	h.border = LittleInt( h.border );
	h.pagesWide = LittleInt( h.pagesWide );
	h.numLevels = LittleInt( h.numLevels );
	h.layerMask = LittleInt( h.layerMask );
	// Code Modification - Virtual Texturing PBR: version 1 (no ORM layer) and version 2
	if ( ( h.version != VT_FILE_VERSION && h.version != VT_FILE_VERSION_ORM ) || h.pageSize != VT_PAGE_SIZE || h.border != VT_BORDER
		|| ( h.version == VT_FILE_VERSION && ( h.layerMask & ( 1 << VT_LAYER_ORM ) ) ) ) {
		common->Warning( "Virtual texturing: '%s' has an unsupported version / page layout", fileName );
		return false;
	}
	if ( h.pagesWide < 1 || h.pagesWide > VT_MAX_PAGES || ( h.pagesWide & ( h.pagesWide - 1 ) ) != 0
		|| h.numLevels != idMath::ILog2( h.pagesWide ) + 1 || ( h.layerMask & 15 ) == 0 || ( h.layerMask & ~15 ) != 0 ) {
		common->Warning( "Virtual texturing: '%s' has a corrupt header", fileName );
		return false;
	}
	return true;
}

static idVTFile *VT_LoadTexture( const char *name ) {
	int index = -1;
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		if ( !vt.textures[i] ) {
			index = i;
			break;
		}
	}
	if ( index < 0 ) {
		common->Warning( "Virtual texturing: more than %d virtual textures in use, '%s' not loaded (vt_purge frees them)", VT_MAX_TEXTURES, name );
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	idStr fileName = VT_FileName( name );
	idFile *f = fileSystem->OpenFileRead( fileName.c_str() );
	if ( !f ) {
		common->Warning( "Virtual texturing: couldn't open '%s'", fileName.c_str() );
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	idVTFile *vtf = new idVTFile;
	vtf->name = name;
	vtf->file = f;
	vtf->index = index;
	if ( !VT_ReadHeader( f, vtf->header, fileName.c_str() ) ) {
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	vtf->numLayers = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		vtf->layerIndex[l] = ( vtf->header.layerMask & ( 1 << l ) ) ? vtf->numLayers++ : -1;
	}
	vtf->totalPages = 0;
	for ( int l = 0; l < vtf->header.numLevels; l++ ) {
		vtf->levelPages[l] = vtf->header.pagesWide >> l;
		vtf->levelFirst[l] = vtf->totalPages;
		vtf->totalPages += vtf->levelPages[l] * vtf->levelPages[l];
		vtf->dirty[l][0] = 1;
		vtf->dirty[l][2] = 0;
	}

	const int dirInts = vtf->totalPages * vtf->numLayers * 2;
	vtf->dir = (unsigned int *)Mem_Alloc( dirInts * sizeof( unsigned int ) );
	if ( f->Read( vtf->dir, dirInts * sizeof( unsigned int ) ) != (int)( dirInts * sizeof( unsigned int ) ) ) {
		common->Warning( "Virtual texturing: '%s' is truncated", fileName.c_str() );
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}
	for ( int i = 0; i < dirInts; i++ ) {
		vtf->dir[i] = (unsigned int)LittleInt( (int)vtf->dir[i] );
	}

	vtf->table = (vtEntry_t *)Mem_Alloc( vtf->totalPages * sizeof( vtEntry_t ) );
	vtf->slotOf = (short *)Mem_Alloc( vtf->totalPages * sizeof( short ) );
	for ( int i = 0; i < vtf->totalPages; i++ ) {
		vtf->table[i].slotX = vtf->table[i].slotY = vtf->table[i].pageX = 0;
		vtf->table[i].pageYLevel = (unsigned short)( VT_LEVEL_NONE << 12 );
		vtf->slotOf[i] = -1;
	}

	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( vtf->layerIndex[l] >= 0 && !VT_EnsureLayerTexture( l ) ) {
			delete vtf;
			vt.failedNames.AddUnique( name );
			return NULL;
		}
	}

	// page table: one texel per page, same mip chain as the virtual texture
	qglGetError();
	qglGenTextures( 1, &vtf->tableTex );
	VT_BindTexture( 0, vtf->tableTex );
	for ( int l = 0; l < vtf->header.numLevels; l++ ) {
		qglTexImage2D( GL_TEXTURE_2D, l, VT_GL_RGBA16, vtf->levelPages[l], vtf->levelPages[l], 0, GL_RGBA, GL_UNSIGNED_SHORT, NULL );
	}
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );
	qglTexParameteri( GL_TEXTURE_2D, VT_GL_TEXTURE_MAX_LEVEL, vtf->header.numLevels - 1 );
	VT_BindTexture( 0, 0 );
	if ( qglGetError() != GL_NO_ERROR ) {
		common->Warning( "Virtual texturing: could not create the page table of '%s'", fileName.c_str() );
		qglDeleteTextures( 1, &vtf->tableTex );
		vtf->tableTex = 0;
		delete vtf;
		vt.failedNames.AddUnique( name );
		return NULL;
	}

	vt.textures[index] = vtf;

	// the coarse levels stay resident, so there is always something to fall back to
	idList<idVTFile *> pv;
	idList<int> pl, px, py;
	for ( int l = vtf->header.numLevels - 1; l >= 0; l-- ) {
		const int n = vtf->levelPages[l];
		if ( n * n > VT_PIN_MAX_PAGES ) {
			break;
		}
		for ( int y = 0; y < n; y++ ) {
			for ( int x = 0; x < n; x++ ) {
				pv.Append( vtf ); pl.Append( l ); px.Append( x ); py.Append( y );
			}
		}
	}
	const int pinned = VT_LoadPages( pv.Ptr(), pl.Ptr(), px.Ptr(), py.Ptr(), pv.Num(), true );
	VT_UploadTable( vtf, true );

	common->Printf( "Virtual texturing: loaded '%s' (%d x %d texels, %d levels, layers:%s%s%s, %d pages pinned)\n",
		fileName.c_str(), vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.numLevels,
		vtf->layerIndex[0] >= 0 ? " diffuse" : "", vtf->layerIndex[1] >= 0 ? " normal" : "", vtf->layerIndex[2] >= 0 ? " specular" : "",
		pinned );
	return vtf;
}

// the loaded virtual texture of a material, loading it on first use
static idVTFile *VT_ForMaterial( const idMaterial *material ) {
	const char *name = material->GetVirtualTexture();
	if ( !name ) {
		return NULL;
	}
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		if ( vt.textures[i] && !vt.textures[i]->name.Icmp( name ) ) {
			return vt.textures[i];
		}
	}
	if ( vt.failedNames.FindIndex( name ) >= 0 ) {
		return NULL;
	}
	return VT_LoadTexture( name );
}

/*
=================================================================================

Activation

=================================================================================
*/

/*
==================
RB_VirtualTexture_Active
==================
*/
bool RB_VirtualTexture_Active( void ) {
	if ( !r_virtualTexture.GetBool() ) {
		if ( vt.allocated ) {
			// switching off releases everything, the original path costs nothing again
			VT_FreeAll();
		}
		return false;
	}
	if ( !vt.entryPointsLoaded ) {
		VT_LoadEntryPoints();
	}
	if ( !vt.supported || vt.failed ) {
		return false;
	}
	if ( vt.allocated && vt_cachePages.IsModified() ) {
		VT_FreeAll();
	}
	if ( !vt.allocated ) {
		if ( !VT_Allocate() ) {
			VT_FreeAll();
			vt.failed = true;
			common->Warning( "Virtual texturing disabled until vid_restart" );
			return false;
		}
	}
	return true;
}

/*
==================
RB_VirtualTexture_IsVirtualSurface
==================
*/
bool RB_VirtualTexture_IsVirtualSurface( const drawSurf_t *surf ) {
	if ( !surf->material->GetVirtualTexture() || !RB_VirtualTexture_Active() ) {
		return false;
	}
	return VT_ForMaterial( surf->material ) != NULL;
}

/*
=================================================================================

Interaction drawing

=================================================================================
*/

// virtual texture coordinates = surface st through the first enabled diffusemap stage's matrix
static void VT_TextureMatrix( const drawSurf_t *surf, idVec4 matrix[2] ) {
	const idMaterial *shader = surf->material;
	const float *regs = surf->shaderRegisters;

	matrix[0].Set( 1, 0, 0, 0 );
	matrix[1].Set( 0, 1, 0, 0 );
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = shader->GetStage( i );
		if ( stage->lighting != SL_DIFFUSE || !regs[stage->conditionRegister] ) {
			continue;
		}
		if ( stage->texture.hasMatrix ) {
			matrix[0].Set( regs[stage->texture.matrix[0][0]], regs[stage->texture.matrix[0][1]], 0, regs[stage->texture.matrix[0][2]] );
			matrix[1].Set( regs[stage->texture.matrix[1][0]], regs[stage->texture.matrix[1][1]], 0, regs[stage->texture.matrix[1][2]] );
		}
		return;
	}
}

static void VT_SetTextureUniforms( const idVTFile *vtf, GLint locPages, float lodOffset ) {
	vtgl.Uniform4f( locPages, (float)vtf->header.pagesWide, (float)( vtf->header.numLevels - 1 ),
		(float)idMath::ILog2( VT_PAGE_SIZE ), vt_lodBias.GetFloat() + lodOffset );
}

static const idVTFile *vtCurrent;	// texture of the surface being drawn

static void RB_VT_DrawInteraction( const drawInteraction_t *din ) {
	// Code Modification - PBR Direct Lighting: the diffuse pass of a PBR surface adds the specular lobe,
	// a specular only pass adds nothing (like RB_PBR_DrawInteraction)
	if ( vt.pbrSurface ) {
		if ( din->diffuseImage == globalImages->blackImage && !( vtCurrent->layerIndex[VT_LAYER_DIFFUSE] >= 0 && !r_skipDiffuse.GetBool() ) ) {
			return;
		}
		vtgl.Uniform4f( vt.uPbrParms, din->surf->material->GetPBRRoughness(), din->surf->material->GetPBRMetalness(),
			R_PBR_LightSpecularScale( backEnd.vLight ), din->ambientLight ? 1.0f : 0.0f );
	}
	// End of Code Modification - PBR Direct Lighting
	vtgl.Uniform4fv( vt.uLightOrigin, 1, din->localLightOrigin.ToFloatPtr() );
	vtgl.Uniform4fv( vt.uViewOrigin, 1, din->localViewOrigin.ToFloatPtr() );
	vtgl.Uniform4fv( vt.uLightProjS, 1, din->lightProjection[0].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uLightProjT, 1, din->lightProjection[1].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uLightProjQ, 1, din->lightProjection[2].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uLightFalloffS, 1, din->lightProjection[3].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uBumpS, 1, din->bumpMatrix[0].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uBumpT, 1, din->bumpMatrix[1].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uDiffuseS, 1, din->diffuseMatrix[0].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uDiffuseT, 1, din->diffuseMatrix[1].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uSpecularS, 1, din->specularMatrix[0].ToFloatPtr() );
	vtgl.Uniform4fv( vt.uSpecularT, 1, din->specularMatrix[1].ToFloatPtr() );

	switch ( din->vertexColor ) {
	case SVC_IGNORE:
		vtgl.Uniform4f( vt.uColorModulate, 0, 0, 0, 0 );
		vtgl.Uniform4f( vt.uColorAdd, 1, 1, 1, 1 );
		break;
	case SVC_MODULATE:
		vtgl.Uniform4f( vt.uColorModulate, 1, 1, 1, 1 );
		vtgl.Uniform4f( vt.uColorAdd, 0, 0, 0, 0 );
		break;
	case SVC_INVERSE_MODULATE:
		vtgl.Uniform4f( vt.uColorModulate, -1, -1, -1, -1 );
		vtgl.Uniform4f( vt.uColorAdd, 1, 1, 1, 1 );
		break;
	}

	vtgl.Uniform4fv( vt.uDiffuseColor, 1, din->diffuseColor.ToFloatPtr() );
	vtgl.Uniform4fv( vt.uSpecularColor, 1, din->specularColor.ToFloatPtr() );

	// the same rules RB_SubmittInteraction() applies to the material images
	const bool vtDiffuse = vtCurrent->layerIndex[VT_LAYER_DIFFUSE] >= 0 && !r_skipDiffuse.GetBool();
	const bool vtNormal = vtCurrent->layerIndex[VT_LAYER_NORMAL] >= 0 && !r_skipBump.GetBool();
	const bool vtSpecular = vtCurrent->layerIndex[VT_LAYER_SPECULAR] >= 0 && !r_skipSpecular.GetBool() && !din->ambientLight;
	vtgl.Uniform3f( vt.uLayerMode, vtDiffuse ? 1.0f : 0.0f, vtNormal ? 1.0f : 0.0f, vtSpecular ? 1.0f : 0.0f );

	// brightness and gamma like the injected ARB code (r_gammaInShader)
	if ( r_gammaInShader.GetBool() ) {
		float parm[4];
		R_PostProcess_GetShaderGammaBrightness( parm );
		vtgl.Uniform4fv( vt.uGammaBrightness, 1, parm );
		vtgl.Uniform1f( vt.uGammaMode, R_PostProcess_WantsUnclampedShaders() ? 2.0f : 1.0f );
	} else {
		vtgl.Uniform1f( vt.uGammaMode, 0.0f );
	}

	VT_SelectUnit( 2 );
	din->lightFalloffImage->Bind();
	VT_SelectUnit( 3 );
	din->lightImage->Bind();

	if ( vtDiffuse ) {
		VT_BindTexture( 4, vt.cacheTex[VT_LAYER_DIFFUSE] );
	} else {
		VT_SelectUnit( 4 );
		din->diffuseImage->Bind();
	}
	if ( vtSpecular ) {
		VT_BindTexture( 5, vt.cacheTex[VT_LAYER_SPECULAR] );
	} else {
		VT_SelectUnit( 5 );
		din->specularImage->Bind();
	}
	if ( vtNormal ) {
		VT_BindTexture( 7, vt.cacheTex[VT_LAYER_NORMAL] );
	} else {
		VT_SelectUnit( 7 );
		din->bumpImage->Bind();
	}

	RB_DrawElementsWithCounters( din->surf->geo );
}

/*
==================
RB_VirtualTexture_CreateDrawInteractions
==================
*/
void RB_VirtualTexture_CreateDrawInteractions( const drawSurf_t *surfList ) {
	if ( !surfList || !RB_VirtualTexture_Active() ) {
		return;
	}

	vtgl.UseProgram( vt.progInteraction );

	qglEnableVertexAttribArrayARB( 8 );
	qglEnableVertexAttribArrayARB( 9 );
	qglEnableVertexAttribArrayARB( 10 );
	qglEnableVertexAttribArrayARB( 11 );
	qglEnableClientState( GL_COLOR_ARRAY );

	// texture 0 is the normalization cube map for the vector towards the light
	VT_SelectUnit( 0 );
	if ( backEnd.vLight->lightShader->IsAmbientLight() ) {
		globalImages->ambientNormalMap->Bind();
	} else {
		globalImages->normalCubeMapImage->Bind();
	}
	// texture 6 is the specular lookup table
	VT_SelectUnit( 6 );
	globalImages->specularTableImage->Bind();

	vtgl.Uniform4f( vt.uVtCache, (float)VT_PADDED / vt.cacheSize, (float)VT_BORDER / vt.cacheSize, (float)VT_PAGE_SIZE / vt.cacheSize, 0.0f );
	vtgl.Uniform1f( vt.uTrilinear, vt_trilinear.GetBool() ? 1.0f : 0.0f );
	vtgl.Uniform1f( vt.uShowLevels, vt_showLevels.GetBool() ? 1.0f : 0.0f );

	for ( const drawSurf_t *surf = surfList; surf; surf = surf->nextOnLight ) {
		if ( !surf->material->GetVirtualTexture() ) {
			continue;
		}
		const idVTFile *vtf = VT_ForMaterial( surf->material );
		if ( !vtf ) {
			continue;	// was drawn by the ARB2 path
		}
		vtCurrent = vtf;

		idVec4 m[2];
		VT_TextureMatrix( surf, m );
		vtgl.Uniform4fv( vt.uVtS, 1, m[0].ToFloatPtr() );
		vtgl.Uniform4fv( vt.uVtT, 1, m[1].ToFloatPtr() );
		VT_SetTextureUniforms( vtf, vt.uVtPages, 0.0f );
		VT_BindTexture( 1, vtf->tableTex );
		// Code Modification - PBR Direct Lighting: GGX model when the texture has an ORM layer or the
		// material has pbrMap / pbrParms (r_pbr 1); the ORM layer wins over the material's map
		const bool vtOrm = vtf->layerIndex[VT_LAYER_ORM] >= 0;
		vt.pbrSurface = vt.pbrUnits && r_pbr.GetBool() && ( vtOrm || surf->material->HasPBR() );
		if ( vt.pbrSurface ) {
			if ( vtOrm ) {
				VT_BindTexture( 8, vt.cacheTex[VT_LAYER_ORM] );
			} else {
				RB_PBR_BindImage( surf->material->GetPBRImage(), 8 );
			}
			vt.pbrBound = true;
		}
		vtgl.Uniform2f( vt.uPbrMode, vt.pbrSurface ? 1.0f : 0.0f, vtOrm ? 1.0f : 0.0f );
		// End of Code Modification - PBR Direct Lighting

		idDrawVert *ac = (idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
		qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), ac->color );
		qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
		qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
		qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
		qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
		qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );

		RB_CreateSingleDrawInteractions( surf, RB_VT_DrawInteraction );
	}
	vtCurrent = NULL;
	vt.pbrSurface = false;	// Code Modification - PBR Direct Lighting

	qglDisableVertexAttribArrayARB( 8 );
	qglDisableVertexAttribArrayARB( 9 );
	qglDisableVertexAttribArrayARB( 10 );
	qglDisableVertexAttribArrayARB( 11 );
	qglDisableClientState( GL_COLOR_ARRAY );

	vtgl.UseProgram( 0 );

	// Code Modification - PBR Direct Lighting: unit 8 is above the units idImage::Bind() tracks
	if ( vt.pbrBound ) {
		VT_BindTexture( 8, 0 );
		vt.pbrBound = false;
	}
	// End of Code Modification - PBR Direct Lighting
	for ( int unit = 7; unit >= 1; unit-- ) {
		VT_SelectUnit( unit );
		globalImages->BindNull();
	}
	backEnd.glState.currenttmu = -1;
	GL_SelectTexture( 0 );
}

// Code Modification - Virtual Texturing PBR
/*
=================================================================================

Virtual texture layers for other passes (reflectivity mask, ray traced indirect light)

=================================================================================
*/

/*
==================
R_VirtualTexture_GlslHelpers
==================
*/
const char *R_VirtualTexture_GlslHelpers( bool coreProfile ) {
	return coreProfile ? vtGlslHelpersCore : vtGlslHelpers110;
}

static void VT_Uniform1i( GLuint prog, const char *name, int v ) {
	const GLint loc = vtgl.GetUniformLocation( prog, name );
	if ( loc >= 0 ) {
		vtgl.Uniform1i( loc, v );
	}
}

static void VT_Uniform4f( GLuint prog, const char *name, float x, float y, float z, float w ) {
	const GLint loc = vtgl.GetUniformLocation( prog, name );
	if ( loc >= 0 ) {
		vtgl.Uniform4f( loc, x, y, z, w );
	}
}

// sets the helper uniforms of the current program 'prog' and binds the page table and caches
static void VT_BindLayers( const idVTFile *vtf, GLuint prog, const int units[VT_BIND_UNITS] ) {
	static const char *samplers[VT_BIND_UNITS] = { "u_vtPageTable", "u_vtDiffuse", "u_vtNormal", "u_vtSpecular", "u_vtOrm" };
	for ( int i = 0; i < VT_BIND_UNITS; i++ ) {
		VT_Uniform1i( prog, samplers[i], units[i] );
	}
	VT_Uniform4f( prog, "u_vtPages", (float)vtf->header.pagesWide, (float)( vtf->header.numLevels - 1 ),
		(float)idMath::ILog2( VT_PAGE_SIZE ), vt_lodBias.GetFloat() );
	VT_Uniform4f( prog, "u_vtCache", (float)VT_PADDED / vt.cacheSize, (float)VT_BORDER / vt.cacheSize,
		(float)VT_PAGE_SIZE / vt.cacheSize, vt_trilinear.GetBool() ? 1.0f : 0.0f );
	VT_Uniform4f( prog, "u_vtLayers",
		vtf->layerIndex[VT_LAYER_DIFFUSE] >= 0 ? 1.0f : 0.0f, vtf->layerIndex[VT_LAYER_NORMAL] >= 0 ? 1.0f : 0.0f,
		vtf->layerIndex[VT_LAYER_SPECULAR] >= 0 ? 1.0f : 0.0f, vtf->layerIndex[VT_LAYER_ORM] >= 0 ? 1.0f : 0.0f );

	VT_BindTexture( units[0], vtf->tableTex );
	VT_BindTexture( units[1], vtf->layerIndex[VT_LAYER_DIFFUSE] >= 0 ? vt.cacheTex[VT_LAYER_DIFFUSE] : 0 );
	VT_BindTexture( units[2], vtf->layerIndex[VT_LAYER_NORMAL] >= 0 ? vt.cacheTex[VT_LAYER_NORMAL] : 0 );
	VT_BindTexture( units[3], vtf->layerIndex[VT_LAYER_SPECULAR] >= 0 ? vt.cacheTex[VT_LAYER_SPECULAR] : 0 );
	VT_BindTexture( units[4], vtf->layerIndex[VT_LAYER_ORM] >= 0 ? vt.cacheTex[VT_LAYER_ORM] : 0 );
}

/*
==================
RB_VirtualTexture_BindSurface
==================
*/
int RB_VirtualTexture_BindSurface( const drawSurf_t *surf, unsigned int program, const int units[VT_BIND_UNITS] ) {
	if ( !surf->material->GetVirtualTexture() || !RB_VirtualTexture_Active() ) {
		return 0;
	}
	const idVTFile *vtf = VT_ForMaterial( surf->material );
	if ( !vtf ) {
		return 0;
	}
	VT_BindLayers( vtf, (GLuint)program, units );
	int layers = 0;
	for ( int i = 0; i < VT_NUM_LAYERS; i++ ) {
		if ( vtf->layerIndex[i] >= 0 ) {
			layers |= 1 << i;
		}
	}
	return layers;
}

/*
==================
RB_VirtualTexture_UnbindUnits
==================
*/
void RB_VirtualTexture_UnbindUnits( const int units[VT_BIND_UNITS] ) {
	if ( !vt.allocated ) {
		return;
	}
	for ( int i = VT_BIND_UNITS - 1; i >= 0; i-- ) {
		VT_BindTexture( units[i], 0 );
	}
	GL_SelectTexture( 0 );
}

// first enabled stage of a lighting type, for its color registers
static const shaderStage_t *VT_FindStage( const drawSurf_t *surf, stageLighting_t lighting ) {
	const idMaterial *shader = surf->material;
	const float *regs = surf->shaderRegisters;
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = shader->GetStage( i );
		if ( stage->lighting == lighting && regs[stage->conditionRegister] ) {
			return stage;
		}
	}
	return NULL;
}

/*
==================
RB_VirtualTexture_DrawReflectivityMask
==================
*/
bool RB_VirtualTexture_DrawReflectivityMask( const drawSurf_t *surf ) {
	if ( !surf->material->GetVirtualTexture() || !r_virtualTexture.GetBool() || !RB_VirtualTexture_Active() ) {
		return false;
	}
	const idMaterial *shader = surf->material;
	if ( shader->Coverage() != MC_OPAQUE ) {
		return false;	// perforated surfaces need the alpha tested stages of the original mask pass
	}
	const idVTFile *vtf = VT_ForMaterial( shader );
	if ( !vtf ) {
		return false;
	}

	// PBR from the ORM layer, or from the material's pbrMap / pbrParms in the same texture space
	const bool vtOrm = vtf->layerIndex[VT_LAYER_ORM] >= 0;
	const bool pbr = r_pbr.GetBool() && ( vtOrm || shader->HasPBR() ) && vtf->layerIndex[VT_LAYER_DIFFUSE] >= 0;
	if ( !pbr && vtf->layerIndex[VT_LAYER_SPECULAR] < 0 ) {
		return false;	// nothing better than the material's own specular stages
	}

	const float *regs = surf->shaderRegisters;
	const shaderStage_t *diffuseStage = VT_FindStage( surf, SL_DIFFUSE );
	const shaderStage_t *specularStage = VT_FindStage( surf, SL_SPECULAR );
	if ( !pbr && !specularStage ) {
		return false;
	}

	GLint prevProgram = 0;
	qglGetIntegerv( VT_GL_CURRENT_PROGRAM, &prevProgram );
	const GLuint prog = vt.progMask;
	vtgl.UseProgram( prog );

	static const int units[VT_BIND_UNITS] = { 3, 4, 5, 6, 7 };
	VT_BindLayers( vtf, prog, units );
	VT_Uniform1i( prog, "u_pbrMap", 1 );
	if ( pbr && !vtOrm ) {
		VT_SelectUnit( 1 );
		shader->GetPBRImage()->Bind();
	}

	idVec4 m[2];
	VT_TextureMatrix( surf, m );
	vtgl.Uniform4fv( vtgl.GetUniformLocation( prog, "u_vtS" ), 1, m[0].ToFloatPtr() );
	vtgl.Uniform4fv( vtgl.GetUniformLocation( prog, "u_vtT" ), 1, m[1].ToFloatPtr() );
	// pbrParms constants override the ORM channels, as for ordinary PBR materials
	VT_Uniform4f( prog, "u_mode", pbr ? 1.0f : 0.0f, shader->GetPBRRoughness(), shader->GetPBRMetalness(), 0.0f );
	const GLint locDiffuse = vtgl.GetUniformLocation( prog, "u_diffuseColor" );
	if ( diffuseStage ) {
		vtgl.Uniform3f( locDiffuse, regs[diffuseStage->color.registers[0]], regs[diffuseStage->color.registers[1]], regs[diffuseStage->color.registers[2]] );
	} else {
		vtgl.Uniform3f( locDiffuse, 1.0f, 1.0f, 1.0f );
	}
	const GLint locSpecular = vtgl.GetUniformLocation( prog, "u_specularColor" );
	if ( specularStage ) {
		vtgl.Uniform3f( locSpecular, regs[specularStage->color.registers[0]], regs[specularStage->color.registers[1]], regs[specularStage->color.registers[2]] );
	} else {
		vtgl.Uniform3f( locSpecular, 0.0f, 0.0f, 0.0f );
	}

	const srfTriangles_t *tri = surf->geo;
	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), reinterpret_cast<void *>( &ac->st ) );
	RB_DrawElementsWithCounters( tri );

	RB_VirtualTexture_UnbindUnits( units );	// leaves unit 0 selected, as the caller expects
	vtgl.UseProgram( (GLuint)prevProgram );
	return true;
}
// End of Code Modification - Virtual Texturing PBR

/*
=================================================================================

Feedback

=================================================================================
*/

static bool VT_EnsureFeedbackTarget( int w, int h ) {
	if ( vt.fbo && vt.fbWidth == w && vt.fbHeight == h ) {
		return true;
	}
	VT_FreeFeedbackTarget();
	vtgl.GenRenderbuffers( 1, &vt.fbColor );
	vtgl.BindRenderbuffer( VT_GL_RENDERBUFFER, vt.fbColor );
	vtgl.RenderbufferStorage( VT_GL_RENDERBUFFER, GL_RGBA8, w, h );
	vtgl.GenRenderbuffers( 1, &vt.fbDepth );
	vtgl.BindRenderbuffer( VT_GL_RENDERBUFFER, vt.fbDepth );
	vtgl.RenderbufferStorage( VT_GL_RENDERBUFFER, VT_GL_DEPTH_COMPONENT24, w, h );
	vtgl.BindRenderbuffer( VT_GL_RENDERBUFFER, 0 );
	vtgl.GenFramebuffers( 1, &vt.fbo );
	vtgl.BindFramebuffer( VT_GL_FRAMEBUFFER, vt.fbo );
	vtgl.FramebufferRenderbuffer( VT_GL_FRAMEBUFFER, VT_GL_COLOR_ATTACHMENT0, VT_GL_RENDERBUFFER, vt.fbColor );
	vtgl.FramebufferRenderbuffer( VT_GL_FRAMEBUFFER, VT_GL_DEPTH_ATTACHMENT, VT_GL_RENDERBUFFER, vt.fbDepth );
	const GLenum status = vtgl.CheckFramebufferStatus( VT_GL_FRAMEBUFFER );
	if ( status != VT_GL_FRAMEBUFFER_COMPLETE ) {
		common->Warning( "Virtual texturing: feedback framebuffer incomplete (0x%x)", status );
		VT_FreeFeedbackTarget();
		return false;
	}
	vt.fbWidth = w;
	vt.fbHeight = h;
	return true;
}

static float vtFeedbackLodOffset;

static void RB_VT_T_Feedback( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	const srfTriangles_t *tri = surf->geo;

	if ( !shader->IsDrawn() || !tri || !tri->numIndexes || !tri->ambientCache ) {
		return;
	}
	if ( shader->GetSort() >= SS_POST_PROCESS ) {
		return;
	}

	const idVTFile *vtf = shader->GetVirtualTexture() ? VT_ForMaterial( shader ) : NULL;
	if ( vtf ) {
		idVec4 m[2];
		VT_TextureMatrix( surf, m );
		vtgl.Uniform4fv( vt.fVtS, 1, m[0].ToFloatPtr() );
		vtgl.Uniform4fv( vt.fVtT, 1, m[1].ToFloatPtr() );
		VT_SetTextureUniforms( vtf, vt.fVtPages, vtFeedbackLodOffset );
		vtgl.Uniform1f( vt.fVtIndex, (float)vtf->index );
	} else {
		// only solid surfaces hide virtual textured ones behind them
		if ( shader->Coverage() != MC_OPAQUE ) {
			return;
		}
		vtgl.Uniform1f( vt.fVtIndex, -1.0f );
	}

	GL_Cull( shader->GetCullType() );

	idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), reinterpret_cast<void *>( &ac->st ) );
	RB_DrawElementsWithCounters( tri );
}

static void VT_Touch( int slot ) {
	if ( slot >= 0 && slot < vt.numSlots ) {
		vt.slots[slot].lastUsed = vt.frame;
	}
}

// one page request out of the feedback (deduplicated); returns false if it was seen this frame
static bool VT_HashInsert( unsigned int key ) {
	unsigned int h = ( key * 2654435761u ) & ( VT_HASH_SIZE - 1 );
	for ( int probe = 0; probe < 64; probe++ ) {
		const int i = ( h + probe ) & ( VT_HASH_SIZE - 1 );
		if ( vt.hashStamp[i] != vt.hashGeneration ) {
			vt.hashStamp[i] = vt.hashGeneration;
			vt.hashKeys[i] = key;
			return true;
		}
		if ( vt.hashKeys[i] == key ) {
			return false;
		}
	}
	return false;	// table overloaded this frame, drop the request (it comes again next frame)
}

static ID_INLINE unsigned int VT_Key( int index, int level, int x, int y ) {
	return ( (unsigned int)index << 28 ) | ( (unsigned int)level << 24 ) | ( (unsigned int)y << 12 ) | (unsigned int)x;
}

static void VT_Request( int index, int level, int x, int y ) {
	idVTFile *vtf = vt.textures[index];
	if ( !vtf || level >= vtf->header.numLevels ) {
		return;
	}
	const int n = vtf->levelPages[level];
	if ( x >= n || y >= n ) {
		return;
	}
	if ( !VT_HashInsert( VT_Key( index, level, x, y ) ) ) {
		return;
	}
	vt.statRequested++;

	const int page = vtf->PageIndex( level, x, y );
	if ( vtf->slotOf[page] >= 0 ) {
		VT_Touch( vtf->slotOf[page] );
	} else {
		// keep the page that is drawn instead alive until this one arrives
		const vtEntry_t &e = vtf->table[page];
		if ( VT_EntryLevel( e ) != VT_LEVEL_NONE ) {
			VT_Touch( e.slotY * vt.cachePagesPerSide + e.slotX );
		}
		vtRequest_t r;
		r.key = VT_Key( index, level, x, y );
		r.count = level;	// coarse pages first: they improve the most pixels
		vt.missing.Append( r );
	}

	// the trilinear blend also samples the next coarser level
	if ( level + 1 < vtf->header.numLevels ) {
		VT_Request( index, level + 1, x >> 1, y >> 1 );
	}
}

static int VT_SortMissing( const void *a, const void *b ) {
	return ( (const vtRequest_t *)b )->count - ( (const vtRequest_t *)a )->count;
}

static void VT_AnalyzeFeedback( const byte *pixels, int w, int h ) {
	vt.frame++;
	vt.hashGeneration++;
	vt.missing.SetNum( 0, false );

	const int count = w * h;
	unsigned int lastPixel = 0xffffffff;
	for ( int i = 0; i < count; i++ ) {
		const byte *p = pixels + i * 4;
		if ( p[3] == 255 ) {
			continue;
		}
		// neighbouring pixels usually want the same page
		const unsigned int packed = p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (unsigned int)p[3] << 24 );
		if ( packed == lastPixel ) {
			continue;
		}
		lastPixel = packed;
		const int index = p[3] >> 4;
		const int level = p[3] & 15;
		const int x = p[0] | ( ( p[2] & 15 ) << 8 );
		const int y = p[1] | ( ( p[2] >> 4 ) << 8 );
		if ( index < VT_MAX_TEXTURES ) {
			VT_Request( index, level, x, y );
		}
	}

	if ( !vt.missing.Num() ) {
		return;
	}
	qsort( vt.missing.Ptr(), vt.missing.Num(), sizeof( vtRequest_t ), VT_SortMissing );

	idVTFile *vtfs[256];
	int levels[256], xs[256], ys[256];
	const int count2 = Min( Min( vt.missing.Num(), vt_maxPagesPerFrame.GetInteger() ), 256 );
	for ( int i = 0; i < count2; i++ ) {
		const unsigned int key = vt.missing[i].key;
		vtfs[i] = vt.textures[key >> 28];
		levels[i] = ( key >> 24 ) & 15;
		ys[i] = ( key >> 12 ) & 4095;
		xs[i] = key & 4095;
	}
	VT_LoadPages( vtfs, levels, xs, ys, count2, false );
}

static void VT_ProcessReadback( void ) {
	if ( vt_freeze.GetBool() ) {
		return;
	}
	if ( vt.pboSupported ) {
		// the buffer written two feedback passes ago: by now the GPU has finished it, so mapping
		// it doesn't stall even with a few frames queued in the driver
		const int i = vt.pboNext;
		if ( !vt.pboPending[i] ) {
			return;
		}
		vt.pboPending[i] = false;
		vtgl.BindBuffer( VT_GL_PIXEL_PACK_BUFFER, vt.pbo[i] );
		const byte *pixels = (const byte *)vtgl.MapBuffer( VT_GL_PIXEL_PACK_BUFFER, VT_GL_READ_ONLY );
		if ( pixels ) {
			VT_AnalyzeFeedback( pixels, vt.pboWidth[i], vt.pboHeight[i] );
			vtgl.BindBuffer( VT_GL_PIXEL_PACK_BUFFER, vt.pbo[i] );	// VT_AnalyzeFeedback doesn't touch it, but be safe
			vtgl.UnmapBuffer( VT_GL_PIXEL_PACK_BUFFER );
		}
		vtgl.BindBuffer( VT_GL_PIXEL_PACK_BUFFER, 0 );
	} else if ( vt.syncPending ) {
		vt.syncPending = false;
		VT_AnalyzeFeedback( vt.syncPixels, vt.syncWidth, vt.syncHeight );
	}

	// page tables of every texture that changed
	for ( int t = 0; t < VT_MAX_TEXTURES; t++ ) {
		if ( vt.textures[t] ) {
			VT_UploadTable( vt.textures[t], false );
		}
	}
}

static void VT_ReadFeedback( int w, int h ) {
	if ( vt.pboSupported ) {
		const int i = vt.pboNext;
		if ( !vt.pbo[i] ) {
			vtgl.GenBuffers( 1, &vt.pbo[i] );
		}
		vtgl.BindBuffer( VT_GL_PIXEL_PACK_BUFFER, vt.pbo[i] );
		if ( vt.pboWidth[i] != w || vt.pboHeight[i] != h ) {
			vtgl.BufferData( VT_GL_PIXEL_PACK_BUFFER, w * h * 4, NULL, VT_GL_STREAM_READ );
			vt.pboWidth[i] = w;
			vt.pboHeight[i] = h;
		}
		qglReadPixels( 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
		vtgl.BindBuffer( VT_GL_PIXEL_PACK_BUFFER, 0 );
		vt.pboPending[i] = true;
		vt.pboNext ^= 1;
	} else {
		if ( vt.syncWidth * vt.syncHeight < w * h || !vt.syncPixels ) {
			Mem_Free( vt.syncPixels );
			vt.syncPixels = (byte *)Mem_Alloc( w * h * 4 );
		}
		vt.syncWidth = w;
		vt.syncHeight = h;
		qglReadPixels( 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, vt.syncPixels );
		vt.syncPending = true;
	}
}

/*
==================
RB_VirtualTexture_Feedback
==================
*/
void RB_VirtualTexture_Feedback( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	if ( !r_virtualTexture.GetBool() && !vt.allocated ) {
		return;	// original path: not even a cvar lookup more than this
	}
	if ( !RB_VirtualTexture_Active() ) {
		return;
	}
	if ( backEnd.viewDef->isSubview || backEnd.viewDef->isEditor ) {
		return;	// subviews use whatever the main view streamed in
	}
	if ( backEnd.frameCount == vt.lastFeedbackFrame ) {
		return;
	}

	// is there anything virtual textured in view?
	bool any = false;
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		if ( drawSurfs[i]->material->GetVirtualTexture() && VT_ForMaterial( drawSurfs[i]->material ) ) {
			any = true;
			break;
		}
	}

	vt.lastFeedbackFrame = backEnd.frameCount;

	// stream in what the previous frame asked for, before this frame samples the textures
	VT_ProcessReadback();

	if ( !any || vt_freeze.GetBool() ) {
		return;
	}

	const int viewW = backEnd.viewDef->viewport.x2 - backEnd.viewDef->viewport.x1 + 1;
	const int viewH = backEnd.viewDef->viewport.y2 - backEnd.viewDef->viewport.y1 + 1;
	const int scale = vt_feedbackScale.GetInteger();
	const int fw = Max( 1, viewW / scale );
	const int fh = Max( 1, viewH / scale );
	if ( !VT_EnsureFeedbackTarget( fw, fh ) ) {
		return;
	}
	// the feedback derivatives are 'scale' times bigger than on screen
	vtFeedbackLodOffset = -idMath::Log( (float)viewW / fw ) / idMath::Log( 2.0f );

	GLint prevFBO = 0;
	GLint prevViewport[4];
	GLfloat prevClear[4];
	qglGetIntegerv( VT_GL_FRAMEBUFFER_BINDING, &prevFBO );
	qglGetIntegerv( GL_VIEWPORT, prevViewport );
	qglGetFloatv( GL_COLOR_CLEAR_VALUE, prevClear );
	const GLboolean scissor = qglIsEnabled( GL_SCISSOR_TEST );
	const GLboolean stencil = qglIsEnabled( GL_STENCIL_TEST );

	vtgl.BindFramebuffer( VT_GL_FRAMEBUFFER, vt.fbo );
	qglViewport( 0, 0, fw, fh );
	qglDisable( GL_SCISSOR_TEST );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_State( GLS_DEPTHFUNC_LESS );
	qglDisable( GL_STENCIL_TEST );
	qglClearColor( 1.0f, 1.0f, 1.0f, 1.0f );
	qglClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );

	vtgl.UseProgram( vt.progFeedback );
	GL_SelectTexture( 0 );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );

	RB_RenderDrawSurfListWithFunction( drawSurfs, numDrawSurfs, RB_VT_T_Feedback );

	vtgl.UseProgram( 0 );
	VT_ReadFeedback( fw, fh );

	// back to the view
	vtgl.BindFramebuffer( VT_GL_FRAMEBUFFER, (GLuint)prevFBO );
	qglViewport( prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3] );
	qglClearColor( prevClear[0], prevClear[1], prevClear[2], prevClear[3] );
	if ( stencil ) {
		qglEnable( GL_STENCIL_TEST );
	}
	if ( scissor ) {
		qglEnable( GL_SCISSOR_TEST );
	}
	backEnd.currentScissor = backEnd.viewDef->scissor;
	qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
		backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
		backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
		backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	backEnd.glState.forceGlState = true;
	backEnd.currentSpace = NULL;
}

/*
==================
RB_VirtualTexture_DebugOverlay
==================
*/
void RB_VirtualTexture_DebugOverlay( void ) {
	const int layer = vt_showCache.GetInteger() - 1;
	if ( layer < 0 || !vt.allocated || backEnd.viewDef->isSubview || !vt.cacheTex[layer] ) {
		return;
	}
	GL_State( GLS_DEPTHFUNC_ALWAYS );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	vtgl.UseProgram( vt.progShow );
	VT_BindTexture( 0, vt.cacheTex[layer] );
	// bottom left half of the screen height, in clip space
	qglBegin( GL_QUADS );
	qglTexCoord2f( 0, 0 ); qglVertex2f( -1.0f, -1.0f );
	qglTexCoord2f( 1, 0 ); qglVertex2f( 0.0f, -1.0f );
	qglTexCoord2f( 1, 1 ); qglVertex2f( 0.0f, 0.0f );
	qglTexCoord2f( 0, 1 ); qglVertex2f( -1.0f, 0.0f );
	qglEnd();
	vtgl.UseProgram( 0 );
	VT_BindTexture( 0, 0 );
	backEnd.glState.forceGlState = true;
}

/*
=================================================================================

Lifetime

=================================================================================
*/

/*
==================
R_VirtualTexture_InitGL
==================
*/
void R_VirtualTexture_InitGL( void ) {
	// entry points are looked up on first use, so r_virtualTexture 0 never touches GL here
	vt.entryPointsLoaded = false;
	vt.supported = false;
	vt.failed = false;
}

/*
==================
R_VirtualTexture_ShutdownGL
==================
*/
void R_VirtualTexture_ShutdownGL( void ) {
	if ( vt.allocated || vt.entryPointsLoaded ) {
		VT_FreeAll();
	}
	vt.entryPointsLoaded = false;
	vt.supported = false;
	vt.failed = false;
}

/*
=================================================================================

Building virtual textures

=================================================================================
*/

typedef struct {
	idFile *		file;
	unsigned int *	dir;
	int				numLayers;
	int				pagesWide;
	int				numLevels;
	int				levelFirst[VT_MAX_LEVELS];
	byte *			page;
	byte *			compressed;
	mz_ulong		compressedMax;
	bool			ok;
} vtBuilder_t;

// compresses and appends one page, records it in the directory
static void VT_BuildWritePage( vtBuilder_t &b, int layerSlot, int level, int px, int py ) {
	if ( !b.ok ) {
		return;
	}
	mz_ulong len = b.compressedMax;
	if ( mz_compress2( b.compressed, &len, b.page, VT_PAGE_BYTES, 5 ) != MZ_OK ) {
		common->Warning( "vt_build: compression failed" );
		b.ok = false;
		return;
	}
	const int offset = b.file->Tell();
	if ( offset < 0 || (unsigned int)offset + (unsigned int)len > 0x7fffffffu ) {
		common->Warning( "vt_build: the virtual texture exceeds 2 GB, use fewer layers or a smaller size" );
		b.ok = false;
		return;
	}
	b.file->Write( b.compressed, (int)len );
	const int page = b.levelFirst[level] + py * ( b.pagesWide >> level ) + px;
	unsigned int *rec = b.dir + ( page * b.numLayers + layerSlot ) * 2;
	rec[0] = (unsigned int)offset;
	rec[1] = (unsigned int)len;
}

// cuts a padded page out of a mip image (wrapping at the edges, like the sampling does)
static void VT_BuildExtractPage( vtBuilder_t &b, const byte *image, int size, int px, int py ) {
	for ( int y = 0; y < VT_PADDED; y++ ) {
		int sy = py * VT_PAGE_SIZE + y - VT_BORDER;
		sy = ( sy % size + size ) % size;
		const byte *src = image + (size_t)sy * size * 4;
		byte *dst = b.page + y * VT_PADDED * 4;
		for ( int x = 0; x < VT_PADDED; x++ ) {
			int sx = px * VT_PAGE_SIZE + x - VT_BORDER;
			sx = ( sx % size + size ) % size;
			memcpy( dst + x * 4, src + sx * 4, 4 );
		}
	}
}

// 2x2 box filter; normals are averaged as vectors and renormalized
static byte *VT_BuildDownsample( const byte *src, int size, bool normals ) {
	const int half = size / 2;
	byte *dst = (byte *)R_StaticAlloc( half * half * 4 );
	for ( int y = 0; y < half; y++ ) {
		const byte *r0 = src + (size_t)( y * 2 ) * size * 4;
		const byte *r1 = r0 + size * 4;
		byte *out = dst + (size_t)y * half * 4;
		for ( int x = 0; x < half; x++ ) {
			const byte *a = r0 + x * 8, *bb = a + 4, *c = r1 + x * 8, *d = c + 4;
			if ( normals ) {
				idVec3 n( 0, 0, 0 );
				const byte *s[4] = { a, bb, c, d };
				for ( int k = 0; k < 4; k++ ) {
					n.x += s[k][0] / 127.5f - 1.0f;
					n.y += s[k][1] / 127.5f - 1.0f;
					n.z += s[k][2] / 127.5f - 1.0f;
				}
				if ( n.Normalize() == 0.0f ) {
					n.Set( 0, 0, 1 );
				}
				out[x * 4 + 0] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.x + 1.0f ) * 127.5f ) );
				out[x * 4 + 1] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.y + 1.0f ) * 127.5f ) );
				out[x * 4 + 2] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( ( n.z + 1.0f ) * 127.5f ) );
				out[x * 4 + 3] = (byte)( ( a[3] + bb[3] + c[3] + d[3] + 2 ) >> 2 );
			} else {
				for ( int k = 0; k < 4; k++ ) {
					out[x * 4 + k] = (byte)( ( a[k] + bb[k] + c[k] + d[k] + 2 ) >> 2 );
				}
			}
		}
	}
	return dst;
}

static bool VT_BuildBegin( vtBuilder_t &b, const char *name, int pagesWide, int layerMask ) {
	memset( &b, 0, sizeof( b ) );
	b.pagesWide = pagesWide;
	b.numLevels = idMath::ILog2( pagesWide ) + 1;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( layerMask & ( 1 << l ) ) {
			b.numLayers++;
		}
	}
	int total = 0;
	for ( int l = 0; l < b.numLevels; l++ ) {
		b.levelFirst[l] = total;
		total += ( pagesWide >> l ) * ( pagesWide >> l );
	}

	idStr fileName = VT_FileName( name );
	b.file = fileSystem->OpenFileWrite( fileName.c_str() );
	if ( !b.file ) {
		common->Warning( "vt_build: couldn't write '%s'", fileName.c_str() );
		return false;
	}

	vtFileHeader_t h;
	memset( &h, 0, sizeof( h ) );
	memcpy( h.magic, "DVT1", 4 );
	h.version = LittleInt( ( layerMask & ( 1 << VT_LAYER_ORM ) ) ? VT_FILE_VERSION_ORM : VT_FILE_VERSION );	// Code Modification - Virtual Texturing PBR
	h.pageSize = LittleInt( VT_PAGE_SIZE );
	h.border = LittleInt( VT_BORDER );
	h.pagesWide = LittleInt( pagesWide );
	h.numLevels = LittleInt( b.numLevels );
	h.layerMask = LittleInt( layerMask );
	b.file->Write( &h, sizeof( h ) );

	// directory placeholder, rewritten at the end
	const int dirInts = total * b.numLayers * 2;
	b.dir = (unsigned int *)Mem_ClearedAlloc( dirInts * sizeof( unsigned int ) );
	b.file->Write( b.dir, dirInts * sizeof( unsigned int ) );

	b.page = (byte *)Mem_Alloc( VT_PAGE_BYTES );
	b.compressedMax = mz_compressBound( VT_PAGE_BYTES );
	b.compressed = (byte *)Mem_Alloc( (int)b.compressedMax );
	b.ok = true;

	common->Printf( "vt_build: writing '%s' (%d x %d texels, %d levels, %d layers)\n", fileName.c_str(),
		pagesWide * VT_PAGE_SIZE, pagesWide * VT_PAGE_SIZE, b.numLevels, b.numLayers );
	return true;
}

static void VT_BuildEnd( vtBuilder_t &b ) {
	if ( b.file ) {
		int total = 0;
		for ( int l = 0; l < b.numLevels; l++ ) {
			total += ( b.pagesWide >> l ) * ( b.pagesWide >> l );
		}
		const int dirInts = total * b.numLayers * 2;
		for ( int i = 0; i < dirInts; i++ ) {
			b.dir[i] = (unsigned int)LittleInt( (int)b.dir[i] );
		}
		const int length = b.file->Tell();
		b.file->Seek( sizeof( vtFileHeader_t ), FS_SEEK_SET );
		b.file->Write( b.dir, dirInts * sizeof( unsigned int ) );
		fileSystem->CloseFile( b.file );
		b.file = NULL;
		if ( b.ok ) {
			common->Printf( "vt_build: done, %d MB\n", length >> 20 );
		} else {
			common->Warning( "vt_build: failed, the file is incomplete" );
		}
	}
	Mem_Free( b.dir );
	Mem_Free( b.page );
	Mem_Free( b.compressed );
	b.dir = NULL;
	b.page = b.compressed = NULL;
}

/*
==================
VT_Build_f

vt_build <name> <diffuse image> [normal image|-] [specular image|-]
==================
*/
static void VT_Build_f( const idCmdArgs &args ) {
	if ( args.Argc() < 3 ) {
		common->Printf( "usage: vt_build <name> <diffuse image|-> [normal image|-] [specular image|-] [orm image|-]\n"
			"  builds <name>.vt (in fs_savepath) from square power of two images of at least %d texels\n"
			"  (image programs like heightmap() work for the normal layer). The orm image is one packed\n"
			"  PBR map: R = ambient occlusion, G = roughness, B = metalness. Use it in a material:\n"
			"  virtualTexture <name>\n", VT_PAGE_SIZE );
		return;
	}

	const char *sources[VT_NUM_LAYERS] = { NULL, NULL, NULL, NULL };
	int layerMask = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( args.Argc() > 2 + l && idStr::Cmp( args.Argv( 2 + l ), "-" ) != 0 ) {
			sources[l] = args.Argv( 2 + l );
			layerMask |= 1 << l;
		}
	}
	if ( !layerMask ) {
		common->Printf( "vt_build: no layers\n" );
		return;
	}

	vtBuilder_t b;
	memset( &b, 0, sizeof( b ) );
	int size = 0;
	int layerSlot = 0;
	for ( int l = 0; l < VT_NUM_LAYERS; l++ ) {
		if ( !sources[l] ) {
			continue;
		}
		byte *pic = NULL;
		int w = 0, h = 0;
		R_LoadImageProgram( sources[l], &pic, &w, &h, NULL );
		if ( !pic ) {
			common->Warning( "vt_build: couldn't load '%s'", sources[l] );
			break;
		}
		if ( w != h || w < VT_PAGE_SIZE || ( w & ( w - 1 ) ) != 0 || w / VT_PAGE_SIZE > VT_MAX_PAGES ) {
			common->Warning( "vt_build: '%s' is %d x %d, it must be square, a power of two and %d - %d texels", sources[l], w, h,
				VT_PAGE_SIZE, VT_PAGE_SIZE * VT_MAX_PAGES );
			R_StaticFree( pic );
			break;
		}
		if ( !size ) {
			size = w;
			if ( !VT_BuildBegin( b, args.Argv( 1 ), size / VT_PAGE_SIZE, layerMask ) ) {
				R_StaticFree( pic );
				break;
			}
		} else if ( w != size ) {
			common->Warning( "vt_build: '%s' is %d x %d, the other layers are %d x %d", sources[l], w, h, size, size );
			R_StaticFree( pic );
			b.ok = false;
			break;
		}

		common->Printf( "  %s layer from '%s'\n", vtLayerNames[l], sources[l] );
		byte *image = pic;
		for ( int level = 0; level < b.numLevels && b.ok; level++ ) {
			const int levelSize = size >> level;
			const int pages = levelSize / VT_PAGE_SIZE;
			for ( int py = 0; py < pages && b.ok; py++ ) {
				for ( int px = 0; px < pages && b.ok; px++ ) {
					VT_BuildExtractPage( b, image, levelSize, px, py );
					VT_BuildWritePage( b, layerSlot, level, px, py );
				}
			}
			if ( level + 1 < b.numLevels ) {
				byte *next = VT_BuildDownsample( image, levelSize, l == VT_LAYER_NORMAL );
				R_StaticFree( image );
				image = next;
			}
		}
		R_StaticFree( image );
		layerSlot++;
		if ( !b.ok ) {
			break;
		}
	}
	VT_BuildEnd( b );
}

/*
==================
VT_BuildTest_f

vt_buildTest <name> [pages per side]: a procedural virtual texture to check streaming and filtering
==================
*/
static void VT_BuildTest_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: vt_buildTest <name> [pages per side, power of two, default 32]\n" );
		return;
	}
	int pagesWide = args.Argc() > 2 ? atoi( args.Argv( 2 ) ) : 32;
	if ( pagesWide < 1 || pagesWide > VT_MAX_PAGES || ( pagesWide & ( pagesWide - 1 ) ) != 0 ) {
		common->Printf( "vt_buildTest: pages per side must be a power of two from 1 to %d\n", VT_MAX_PAGES );
		return;
	}

	vtBuilder_t b;
	if ( !VT_BuildBegin( b, args.Argv( 1 ), pagesWide, 15 ) ) {	// Code Modification - Virtual Texturing PBR: all four layers
		VT_BuildEnd( b );
		return;
	}

	// one color per mip level, so streaming and the level selection are visible
	static const byte levelColors[VT_MAX_LEVELS][3] = {
		{ 230, 230, 230 }, { 230, 120, 100 }, { 120, 220, 110 }, { 110, 140, 230 }, { 230, 210, 100 }, { 200, 110, 220 },
		{ 100, 210, 220 }, { 240, 160, 80 }, { 160, 160, 160 }, { 150, 230, 180 }, { 230, 150, 190 }
	};
	const int size0 = pagesWide * VT_PAGE_SIZE;
	for ( int layer = 0; layer < VT_NUM_LAYERS && b.ok; layer++ ) {
		for ( int level = 0; level < b.numLevels && b.ok; level++ ) {
			const int levelSize = size0 >> level;
			const int pages = levelSize / VT_PAGE_SIZE;
			const float toMip0 = (float)( 1 << level );
			for ( int py = 0; py < pages && b.ok; py++ ) {
				for ( int px = 0; px < pages && b.ok; px++ ) {
					for ( int y = 0; y < VT_PADDED; y++ ) {
						int gy = py * VT_PAGE_SIZE + y - VT_BORDER;
						gy = ( gy % levelSize + levelSize ) % levelSize;
						for ( int x = 0; x < VT_PADDED; x++ ) {
							int gx = px * VT_PAGE_SIZE + x - VT_BORDER;
							gx = ( gx % levelSize + levelSize ) % levelSize;
							// position in mip 0 texels, so the pattern is the same at every level
							const float tx = ( gx + 0.5f ) * toMip0;
							const float ty = ( gy + 0.5f ) * toMip0;
							byte *out = b.page + ( y * VT_PADDED + x ) * 4;
							const bool pageEdge = ( gx % VT_PAGE_SIZE ) < 2 || ( gy % VT_PAGE_SIZE ) < 2;
							const bool checker = ( ( (int)( tx / 64.0f ) + (int)( ty / 64.0f ) ) & 1 ) != 0;
							if ( layer == VT_LAYER_DIFFUSE ) {
								const float shade = pageEdge ? 0.25f : ( checker ? 0.7f : 1.0f );
								for ( int k = 0; k < 3; k++ ) {
									out[k] = (byte)( levelColors[level][k] * shade );
								}
								out[3] = 255;
							} else if ( layer == VT_LAYER_NORMAL ) {
								// round bumps, one per 64 texel cell
								const float fx = idMath::Sin( tx * idMath::TWO_PI / 64.0f );
								const float fy = idMath::Sin( ty * idMath::TWO_PI / 64.0f );
								idVec3 n( -0.5f * idMath::Cos( tx * idMath::TWO_PI / 64.0f ) * fy, -0.5f * fx * idMath::Cos( ty * idMath::TWO_PI / 64.0f ), 1.0f );
								n.Normalize();
								out[0] = (byte)( ( n.x + 1.0f ) * 127.5f );
								out[1] = (byte)( ( n.y + 1.0f ) * 127.5f );
								out[2] = (byte)( ( n.z + 1.0f ) * 127.5f );
								out[3] = 255;
							} else if ( layer == VT_LAYER_SPECULAR ) {
								const byte s = checker ? 200 : 40;
								out[0] = out[1] = out[2] = s;
								out[3] = 255;
							} else {
								// Code Modification - Virtual Texturing PBR: glossy metal on the darker checker
								// squares, rough dielectric on the others, occlusion in the page edge lines
								out[0] = pageEdge ? 96 : 255;
								out[1] = checker ? 40 : 200;
								out[2] = checker ? 255 : 0;
								out[3] = 255;
							}
						}
					}
					VT_BuildWritePage( b, layer, level, px, py );
				}
			}
		}
	}
	VT_BuildEnd( b );
}

/*
==================
VT_Info_f
==================
*/
static void VT_Info_f( const idCmdArgs &args ) {
	if ( !vt.allocated ) {
		common->Printf( "Virtual texturing is not active (r_virtualTexture %d)\n", r_virtualTexture.GetInteger() );
		return;
	}
	int used = 0, pinned = 0;
	for ( int i = 0; i < vt.numSlots; i++ ) {
		if ( vt.slots[i].vt >= 0 ) {
			used++;
			if ( vt.slots[i].pinned ) {
				pinned++;
			}
		}
	}
	common->Printf( "page cache: %d / %d pages used (%d pinned), %d x %d texels per layer\n", used, vt.numSlots, pinned, vt.cacheSize, vt.cacheSize );
	common->Printf( "feedback: %d x %d, %s readback\n", vt.fbWidth, vt.fbHeight, vt.pboSupported ? "asynchronous" : "synchronous" );
	common->Printf( "totals: %d pages requested, %d loaded, %d evicted, %d times the cache was full\n",
		vt.statRequested, vt.statLoaded, vt.statEvicted, vt.statCacheFull );
	for ( int i = 0; i < VT_MAX_TEXTURES; i++ ) {
		const idVTFile *vtf = vt.textures[i];
		if ( !vtf ) {
			continue;
		}
		int resident = 0;
		for ( int p = 0; p < vtf->totalPages; p++ ) {
			if ( vtf->slotOf[p] >= 0 ) {
				resident++;
			}
		}
		common->Printf( "%2d: %s, %d x %d texels, %d / %d pages resident\n", i, vtf->name.c_str(),
			vtf->header.pagesWide * VT_PAGE_SIZE, vtf->header.pagesWide * VT_PAGE_SIZE, resident, vtf->totalPages );
	}
}

/*
==================
VT_Purge_f
==================
*/
static void VT_Purge_f( const idCmdArgs &args ) {
	if ( vt.allocated ) {
		VT_FreeAll();
	} else {
		vt.failedNames.Clear();
	}
	common->Printf( "Virtual textures purged, they reload on next use\n" );
}

/*
==================
R_VirtualTexture_RegisterCommands
==================
*/
void R_VirtualTexture_RegisterCommands( void ) {
	cmdSystem->AddCommand( "vt_build", VT_Build_f, CMD_FL_RENDERER, "builds a virtual texture (.vt) from images: vt_build <name> <diffuse> [normal] [specular] [orm]" );
	cmdSystem->AddCommand( "vt_buildTest", VT_BuildTest_f, CMD_FL_RENDERER, "builds a procedural test virtual texture: vt_buildTest <name> [pages per side]" );
	cmdSystem->AddCommand( "vt_info", VT_Info_f, CMD_FL_RENDERER, "prints virtual texture cache statistics" );
	cmdSystem->AddCommand( "vt_purge", VT_Purge_f, CMD_FL_RENDERER, "unloads all virtual textures and frees the page cache" );
}
// End of Code Modification - Virtual Texturing
