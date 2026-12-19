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

// Code Modification - Shadow Maps: This whole file is new.
//
// Soft shadow maps (replacement for stencil shadow volumes) and one-bounce
// indirect lighting ("radiosity") based on reflective shadow maps.
//
// Design notes:
//  * Everything is opt-in through cvars. With r_shadowMapping 0 and
//    r_indirectLighting 0 (the defaults) none of this code issues GL calls,
//    and the original stencil shadow path runs unchanged.
//  * The interaction fragment programs (interaction.vfp from the game data or
//    a mod) are NOT modified. Instead the shadow term is rendered into the
//    destination alpha channel of the light's receiving surfaces ("shadow
//    mask"), and the interactions are blended with GL_DST_ALPHA, GL_ONE.
//    This keeps custom interaction shaders of mods and other games working.
//  * All light types share one code path: a light is rendered as one or more
//    "faces" (1 for projected and parallel lights, 6 for point lights). Each
//    face has its own depth map, and the mask pass for a face discards
//    fragments outside of that face's frustum, so the faces of a point light
//    partition space like a cube map would.
//  * Only ARB vertex/fragment programs are used (no GLSL), matching the rest
//    of the dhewm3 renderer, plus FBOs and depth textures.

#include "sys/platform.h"
#include "renderer/VertexCache.h"

#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer

/*
=========================================================================================

CVARS

=========================================================================================
*/

idCVar r_shadowMapping( "r_shadowMapping", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"0 = original stencil shadow volumes, 1 = soft-edged shadow maps (falls back to stencil shadows if unsupported)" );
idCVar r_shadowMapSize( "r_shadowMapSize", "1024", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"resolution of each shadow map face (point lights use 6 faces)", 128, 4096 );
idCVar r_shadowMapSamples( "r_shadowMapSamples", "16", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"number of filtered (PCF) shadow map taps: 1, 4, 8 or 16. More taps give smoother soft edges at higher GPU cost" );
idCVar r_shadowMapSoftness( "r_shadowMapSoftness", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"radius of the soft shadow edge filter, in shadow map texels", 0.0f, 16.0f );
idCVar r_shadowMapBias( "r_shadowMapBias", "0.0005", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"constant depth bias subtracted before the shadow comparison, to avoid shadow acne" );
idCVar r_shadowMapPolygonFactor( "r_shadowMapPolygonFactor", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"slope scaled polygon offset used when rendering shadow casters" );
idCVar r_shadowMapPolygonOffset( "r_shadowMapPolygonOffset", "4", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"constant polygon offset used when rendering shadow casters" );
// Code Modification - Shadow Map Atlas: all shadow maps of a view packed into one big depth texture.
idCVar r_shadowMapAtlas( "r_shadowMapAtlas", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"1 = render the shadow maps of all lights of a view into one atlas texture, with tile sizes picked by each light's screen size. "
	"0 = one full size shadow map per light face (needs r_shadowMapping 1)" );
idCVar r_shadowAtlasSize( "r_shadowAtlasSize", "4096", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"size of the shadow map atlas texture (4096 = 64 MB, 8192 = 256 MB of video memory)", 1024, 16384 );
idCVar r_shadowAtlasMinTile( "r_shadowAtlasMinTile", "128", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"smallest shadow map tile in the atlas, in texels (power of two)", 32, 1024 );
idCVar r_shadowAtlasMaxTile( "r_shadowAtlasMaxTile", "2048", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"largest shadow map tile in the atlas, in texels (power of two)", 128, 8192 );
idCVar r_shadowAtlasScale( "r_shadowAtlasScale", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"tile size per screen pixel covered by a light; higher = sharper shadows for the same light", 0.125f, 8.0f );
idCVar r_showShadowAtlas( "r_showShadowAtlas", "0", CVAR_RENDERER | CVAR_INTEGER,
	"print the shadow atlas tile allocation of each view to the console (debug)" );
// End of Code Modification - Shadow Map Atlas

idCVar r_shadowMapNear( "r_shadowMapNear", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"near clip distance of the shadow map projections, in world units", 0.01f, 64.0f );

// Code Modification - Normal Map Shadows: self shadowing of bump mapped surfaces, traced through the normal map.
idCVar r_normalMapShadows( "r_normalMapShadows", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"1 = normal maps cast small shadows on their own surface (bumps shadow the area behind them, as seen from the light)" );
idCVar r_normalMapShadowStrength( "r_normalMapShadowStrength", "0.8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"darkness of normal map self shadows, 0 = none, 1 = fully black", 0.0f, 1.0f );
idCVar r_normalMapShadowLength( "r_normalMapShadowLength", "24", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"how far a bump can cast its shadow, in normal map texels", 1.0f, 256.0f );
idCVar r_normalMapShadowHeight( "r_normalMapShadowHeight", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"height scale of the relief reconstructed from the normal map, higher = longer shadows", 0.0f, 16.0f );
idCVar r_normalMapShadowSoftness( "r_normalMapShadowSoftness", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"height difference in texels over which a normal map shadow fades in, higher = softer", 0.01f, 64.0f );
// End of Code Modification - Normal Map Shadows

idCVar r_indirectLighting( "r_indirectLighting", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"1 = add one bounce of indirect diffuse light (reflective shadow maps) for shadow casting lights" );
idCVar r_indirectScale( "r_indirectScale", "0.75", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"brightness of the indirect (bounced) light", 0.0f, 16.0f );
idCVar r_indirectRadius( "r_indirectRadius", "0.2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"radius of the area around each pixel that bounced light is gathered from, as a fraction of the light's view", 0.0f, 1.0f );
idCVar r_indirectFalloff( "r_indirectFalloff", "96", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"distance in world units at which bounced light has fallen off to half its strength", 1.0f, 4096.0f );
idCVar r_indirectMapSize( "r_indirectMapSize", "256", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"resolution of the reflective shadow maps used for indirect lighting", 64, 1024 );

/*
=========================================================================================

GL ENTRY POINTS AND CONSTANTS

Own prefixed pointers so this file neither depends on nor collides with FBO
support that other renderer features may add to qgl.

=========================================================================================
*/

#ifndef GL_FRAMEBUFFER_EXT
#define GL_FRAMEBUFFER_EXT					0x8D40
#endif
#ifndef GL_FRAMEBUFFER_BINDING_EXT
#define GL_FRAMEBUFFER_BINDING_EXT			0x8CA6
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE_EXT
#define GL_FRAMEBUFFER_COMPLETE_EXT			0x8CD5
#endif
#ifndef GL_COLOR_ATTACHMENT0_EXT
#define GL_COLOR_ATTACHMENT0_EXT			0x8CE0
#endif
#ifndef GL_COLOR_ATTACHMENT1_EXT
#define GL_COLOR_ATTACHMENT1_EXT			0x8CE1
#endif
#ifndef GL_DEPTH_ATTACHMENT_EXT
#define GL_DEPTH_ATTACHMENT_EXT				0x8D00
#endif
#ifndef GL_DEPTH_COMPONENT24_ARB
#define GL_DEPTH_COMPONENT24_ARB			0x81A6
#endif
#ifndef GL_TEXTURE_COMPARE_MODE_ARB
#define GL_TEXTURE_COMPARE_MODE_ARB			0x884C
#endif
#ifndef GL_TEXTURE_COMPARE_FUNC_ARB
#define GL_TEXTURE_COMPARE_FUNC_ARB			0x884D
#endif
#ifndef GL_COMPARE_R_TO_TEXTURE_ARB
#define GL_COMPARE_R_TO_TEXTURE_ARB			0x884E
#endif
#ifndef GL_DEPTH_TEXTURE_MODE_ARB
#define GL_DEPTH_TEXTURE_MODE_ARB			0x884B
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE					0x812F
#endif

typedef void	( APIENTRYP smGenFramebuffers_t )( GLsizei n, GLuint *framebuffers );
typedef void	( APIENTRYP smDeleteFramebuffers_t )( GLsizei n, const GLuint *framebuffers );
typedef void	( APIENTRYP smBindFramebuffer_t )( GLenum target, GLuint framebuffer );
typedef void	( APIENTRYP smFramebufferTexture2D_t )( GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level );
typedef GLenum	( APIENTRYP smCheckFramebufferStatus_t )( GLenum target );
typedef void	( APIENTRYP smDrawBuffers_t )( GLsizei n, const GLenum *bufs );
typedef void	( APIENTRYP smDeleteProgramsARB_t )( GLsizei n, const GLuint *programs );

static smGenFramebuffers_t			smGenFramebuffers = NULL;
static smDeleteFramebuffers_t		smDeleteFramebuffers = NULL;
static smBindFramebuffer_t			smBindFramebuffer = NULL;
static smFramebufferTexture2D_t		smFramebufferTexture2D = NULL;
static smCheckFramebufferStatus_t	smCheckFramebufferStatus = NULL;
static smDrawBuffers_t				smDrawBuffers = NULL;
static smDeleteProgramsARB_t		smDeletePrograms = NULL;

/*
=========================================================================================

STATE

=========================================================================================
*/

static const int SM_MAX_FACES = 6;

// one projection used to render (and look up) a shadow map
typedef struct {
	idVec4		rows[4];		// world space -> clip space, applied as clip[i] = rows[i] dot (xyz,1)
	idVec4		invRows[4];		// clip space -> world space (homogeneous), for indirect lighting
	bool		ortho;			// parallel light, w is always 1
} smFace_t;

static const int SM_NUM_MASK_VARIANTS = 4;
static const int smMaskTaps[SM_NUM_MASK_VARIANTS] = { 1, 4, 8, 16 };

typedef struct {
	bool		extensionsChecked;
	bool		supported;			// shadow maps can be used at all
	bool		indirectSupported;	// reflective shadow maps (needs ARB_draw_buffers as well)
	bool		resourcesFailed;	// creating GL objects failed, don't retry every frame
	bool		warnedUnsupported;

	// shadow map
	GLuint		depthFbo;
	GLuint		depthTex;
	int			depthSize;

	// reflective shadow map: depth + flux + normal
	GLuint		rsmFbo;
	GLuint		rsmDepthTex;
	GLuint		rsmFluxTex;
	GLuint		rsmNormalTex;
	int			rsmSize;

	// ARB programs, created with glGenProgramsARB so the ids can't collide with program_t
	GLuint		vpCaster;
	GLuint		vpMask;
	GLuint		fpMask[SM_NUM_MASK_VARIANTS];
	// Code Modification - Shadow Map Atlas: atlas texture and the mask programs that map into atlas tiles.
	GLuint		atlasFbo;
	GLuint		atlasTex;
	int			atlasSize;
	GLuint		fpMaskAtlas[SM_NUM_MASK_VARIANTS];
	// End of Code Modification - Shadow Map Atlas
	GLuint		vpRsm;
	GLuint		fpRsm;
	GLuint		vpIndirect;
	GLuint		fpIndirect;			// without gamma
	GLuint		fpIndirectGamma;	// with r_gammaInShader applied, like the interaction programs
	bool		programsCreated;
	bool		indirectProgramsOk;

	// Code Modification - Normal Map Shadows: only needs ARB programs and destination alpha (no FBO).
	bool		normalShadowsSupported;
	bool		normalShadowProgramsCreated;
	GLuint		vpNormalShadow;
	GLuint		fpNormalShadow;
	// End of Code Modification - Normal Map Shadows
} shadowMapState_t;

static shadowMapState_t sm;

// used to pass the current face to the RB_CreateSingleDrawInteractions callbacks
static const smFace_t *	smCurrentFace = NULL;

/*
=========================================================================================

ARB PROGRAMS

=========================================================================================
*/

// depth only caster rendering: position transformed straight into the light's clip space
static const char *smCasterVP =
	"!!ARBvp1.0\n"
	"# Code Modification - Shadow Maps: shadow caster depth pass\n"
	"# program.local[0..3] = model space -> light clip space rows\n"
	"DP4 result.position.x, vertex.position, program.local[0];\n"
	"DP4 result.position.y, vertex.position, program.local[1];\n"
	"DP4 result.position.z, vertex.position, program.local[2];\n"
	"DP4 result.position.w, vertex.position, program.local[3];\n"
	"END\n";

// shadow mask: position invariant so GL_EQUAL depth testing matches the depth prepass exactly
static const char *smMaskVP =
	"!!ARBvp1.0\n"
	"OPTION ARB_position_invariant;\n"
	"# Code Modification - Shadow Maps: shadow mask pass\n"
	"# program.local[0..3] = model space -> light clip space rows\n"
	"DP4 result.texcoord[0].x, vertex.position, program.local[0];\n"
	"DP4 result.texcoord[0].y, vertex.position, program.local[1];\n"
	"DP4 result.texcoord[0].z, vertex.position, program.local[2];\n"
	"DP4 result.texcoord[0].w, vertex.position, program.local[3];\n"
	"END\n";

// Poisson disk, two offsets per PARAM so 16 taps only need 8 constants
// (fragment programs are only guaranteed 24 parameters)
static const char *smPoisson16[8] = {
	"{ -0.94201624, -0.39906216, 0.94558609, -0.76890725 }",
	"{ -0.09418410, -0.92938870, 0.34495938, 0.29387760 }",
	"{ -0.91588581, 0.45771432, -0.81544232, -0.87912464 }",
	"{ -0.38277543, 0.27676845, 0.97484398, 0.75648379 }",
	"{ 0.44323325, -0.97511554, 0.53742981, -0.47373420 }",
	"{ -0.26496911, -0.41893023, 0.79197514, 0.19090188 }",
	"{ -0.24188840, 0.99706507, -0.81409955, 0.91437590 }",
	"{ 0.19984126, 0.78641367, 0.14383161, -0.14100790 }"
};
// rotated grid
static const char *smGrid4[2] = {
	"{ -0.25, -0.75, 0.75, -0.25 }",
	"{ 0.25, 0.75, -0.75, 0.25 }"
};
// two rings of four
static const char *smRing8[4] = {
	"{ 1.0, 0.0, 0.0, 1.0 }",
	"{ -1.0, 0.0, 0.0, -1.0 }",
	"{ 0.35355339, 0.35355339, -0.35355339, 0.35355339 }",
	"{ -0.35355339, -0.35355339, 0.35355339, -0.35355339 }"
};

/*
==================
SM_BuildMaskFP

Builds the soft shadow lookup with numTaps percentage closer filtered taps.
Every tap uses hardware depth comparison with bilinear filtering, so even
the single tap variant has slightly smoothed edges.
==================
*/
// Code Modification - Shadow Map Atlas: "atlas" adds the tile mapping and clamping, the non atlas program is unchanged.
static idStr SM_BuildMaskFP( int numTaps, bool atlas ) {
	idStr s;
	s += "!!ARBfp1.0\n";
	s += "OPTION ARB_fragment_program_shadow;\n";
	s += "# Code Modification - Shadow Maps: soft shadow mask, written to destination alpha\n";
	s += "# program.local[0] = { filter radius u, filter radius v, depth bias, 0 }\n";
	s += "PARAM filter = program.local[0];\n";
	if ( atlas ) {
		s += "# program.local[1] = { tile scale u, tile scale v, tile offset u, tile offset v }\n";
		s += "# program.local[2] = { tile min u, tile min v, tile max u, tile max v }, half a texel inside the tile\n";
		s += "PARAM tile = program.local[1];\n";
		s += "PARAM tileClamp = program.local[2];\n";
	}
	s += "PARAM one = { 1, 1, 1, 1 };\n";
	s += "PARAM half = { 0.5, 0.5, 0.5, 0.5 };\n";

	const char **offsets = NULL;
	int numPairs = 0;
	const char *scale = "1.0";
	if ( numTaps >= 16 ) {
		offsets = smPoisson16; numPairs = 8; scale = "0.0625";
	} else if ( numTaps >= 8 ) {
		offsets = smRing8; numPairs = 4; scale = "0.125";
	} else if ( numTaps >= 4 ) {
		offsets = smGrid4; numPairs = 2; scale = "0.25";
	}
	for ( int i = 0; i < numPairs; i++ ) {
		s += va( "PARAM o%d = %s;\n", i, offsets[i] );
	}
	s += va( "PARAM scale = { %s, %s, %s, %s };\n", scale, scale, scale, scale );

	s += "TEMP sc, edge, coord, tc, tap, sum;\n";
	// perspective divide
	s += "RCP sc.w, fragment.texcoord[0].w;\n";
	s += "MUL sc.xyz, fragment.texcoord[0], sc.w;\n";
	// discard fragments outside this face's frustum (or behind the light),
	// another face, or nobody at all (alpha stays cleared to "lit") handles them
	s += "ABS edge.xy, sc;\n";
	s += "SUB edge.xy, one, edge;\n";
	s += "MOV edge.z, fragment.texcoord[0].w;\n";
	s += "KIL edge.xyzz;\n";
	// clip space -> texture space, with the comparison depth in z
	s += "MAD coord.xyz, sc, half, half;\n";
	if ( atlas ) {
		s += "MAD coord.xy, coord, tile, tile.zwzw;\n";
	}
	s += "SUB coord.z, coord.z, filter.z;\n";
	s += "MOV coord.w, one.w;\n";
	s += "MOV tc, coord;\n";

	if ( numPairs == 0 ) {
		if ( atlas ) {
			s += "MAX tc.xy, tc, tileClamp;\n";
			s += "MIN tc.xy, tc, tileClamp.zwzw;\n";
		}
		s += "TEX sum, tc, texture[0], SHADOW2D;\n";
	} else {
		bool first = true;
		for ( int i = 0; i < numPairs; i++ ) {
			for ( int half = 0; half < 2; half++ ) {
				s += va( "MAD tc.xy, o%d.%s, filter, coord;\n", i, half ? "zwzw" : "xyxy" );
				if ( atlas ) {
					// keep the filter taps inside this light's tile
					s += "MAX tc.xy, tc, tileClamp;\n";
					s += "MIN tc.xy, tc, tileClamp.zwzw;\n";
				}
				if ( first ) {
					s += "TEX sum, tc, texture[0], SHADOW2D;\n";
					first = false;
				} else {
					s += "TEX tap, tc, texture[0], SHADOW2D;\n";
					s += "ADD sum, sum, tap;\n";
				}
			}
		}
	}
	s += "MUL result.color, sum.x, scale;\n";
	s += "END\n";
	return s;
}
// End of Code Modification - Shadow Map Atlas

// reflective shadow map: flux (light color * albedo) and world normal
static const char *smRsmVP =
	"!!ARBvp1.0\n"
	"# Code Modification - Shadow Maps: reflective shadow map for indirect lighting\n"
	"# local[0..3]   model -> light clip rows\n"
	"# local[4..5]   diffuse texture matrix\n"
	"# local[6..8]   light projection S, T, Q\n"
	"# local[9]      light falloff S\n"
	"# local[10..12] model -> world rotation rows (for the normal)\n"
	"PARAM defaultTC = { 0, 0.5, 0, 1 };\n"
	"DP4 result.position.x, vertex.position, program.local[0];\n"
	"DP4 result.position.y, vertex.position, program.local[1];\n"
	"DP4 result.position.z, vertex.position, program.local[2];\n"
	"DP4 result.position.w, vertex.position, program.local[3];\n"
	"MOV result.texcoord[0], defaultTC;\n"
	"DP4 result.texcoord[0].x, vertex.attrib[8], program.local[4];\n"
	"DP4 result.texcoord[0].y, vertex.attrib[8], program.local[5];\n"
	"MOV result.texcoord[1], defaultTC;\n"
	"DP4 result.texcoord[1].x, vertex.position, program.local[6];\n"
	"DP4 result.texcoord[1].y, vertex.position, program.local[7];\n"
	"DP4 result.texcoord[1].w, vertex.position, program.local[8];\n"
	"MOV result.texcoord[2], defaultTC;\n"
	"DP4 result.texcoord[2].x, vertex.position, program.local[9];\n"
	"DP3 result.texcoord[3].x, vertex.attrib[11], program.local[10];\n"
	"DP3 result.texcoord[3].y, vertex.attrib[11], program.local[11];\n"
	"DP3 result.texcoord[3].z, vertex.attrib[11], program.local[12];\n"
	"END\n";

static const char *smRsmFP =
	"!!ARBfp1.0\n"
	"OPTION ARB_draw_buffers;\n"
	"# Code Modification - Shadow Maps: reflective shadow map for indirect lighting\n"
	"# texture[0] diffuse, texture[1] light projection, texture[2] light falloff\n"
	"# local[0] diffuse color (already multiplied by the light color)\n"
	"PARAM half = { 0.5, 0.5, 0.5, 0.5 };\n"
	"TEMP diff, proj, fall, n;\n"
	"TEX diff, fragment.texcoord[0], texture[0], 2D;\n"
	"TXP proj, fragment.texcoord[1], texture[1], 2D;\n"
	"TEX fall, fragment.texcoord[2], texture[2], 2D;\n"
	"MUL diff, diff, program.local[0];\n"
	"MUL diff, diff, proj;\n"
	"MUL result.color[0], diff, fall;\n"
	"DP3 n.w, fragment.texcoord[3], fragment.texcoord[3];\n"
	"RSQ n.w, n.w;\n"
	"MUL n.xyz, fragment.texcoord[3], n.w;\n"
	"MAD result.color[1], n, half, half;\n"
	"END\n";

static const char *smIndirectVP =
	"!!ARBvp1.0\n"
	"OPTION ARB_position_invariant;\n"
	"# Code Modification - Shadow Maps: indirect light gather pass\n"
	"# local[0..3] model -> light clip rows\n"
	"# local[4..5] diffuse texture matrix\n"
	"# local[6..8] model -> world rows\n"
	"PARAM defaultTC = { 0, 0.5, 0, 1 };\n"
	"DP4 result.texcoord[0].x, vertex.position, program.local[0];\n"
	"DP4 result.texcoord[0].y, vertex.position, program.local[1];\n"
	"DP4 result.texcoord[0].z, vertex.position, program.local[2];\n"
	"DP4 result.texcoord[0].w, vertex.position, program.local[3];\n"
	"MOV result.texcoord[1], defaultTC;\n"
	"DP4 result.texcoord[1].x, vertex.attrib[8], program.local[4];\n"
	"DP4 result.texcoord[1].y, vertex.attrib[8], program.local[5];\n"
	"DP4 result.texcoord[2].x, vertex.position, program.local[6];\n"
	"DP4 result.texcoord[2].y, vertex.position, program.local[7];\n"
	"DP4 result.texcoord[2].z, vertex.position, program.local[8];\n"
	"DP3 result.texcoord[3].x, vertex.attrib[11], program.local[6];\n"
	"DP3 result.texcoord[3].y, vertex.attrib[11], program.local[7];\n"
	"DP3 result.texcoord[3].z, vertex.attrib[11], program.local[8];\n"
	"END\n";

static const int SM_INDIRECT_SAMPLES = 12;	// first 12 points of the Poisson disk

/*
==================
SM_BuildIndirectFP

Reflective shadow map gather: every RSM texel around the receiver's position in
the light's view is treated as a small secondary light (virtual point light).
==================
*/
static idStr SM_BuildIndirectFP( bool gammaInShader ) {
	idStr s;
	s += "!!ARBfp1.0\n";
	s += "# Code Modification - Shadow Maps: one bounce indirect diffuse light\n";
	s += "# texture[0] receiver diffuse, texture[1] RSM depth, texture[2] RSM flux, texture[3] RSM normal\n";
	s += "# local[0..3] light clip -> world rows\n";
	s += "# local[4] = { gather radius (uv), 1 / falloff^2, scale / samples, 0 }\n";
	s += "PARAM inv0 = program.local[0];\n";
	s += "PARAM inv1 = program.local[1];\n";
	s += "PARAM inv2 = program.local[2];\n";
	s += "PARAM inv3 = program.local[3];\n";
	s += "PARAM parms = program.local[4];\n";
	s += "PARAM one = { 1, 1, 1, 1 };\n";
	s += "PARAM two = { 2, 2, 2, 2 };\n";
	s += "PARAM half = { 0.5, 0.5, 0.5, 0.5 };\n";
	s += "PARAM zero = { 0, 0, 0, 0 };\n";
	for ( int i = 0; i < SM_INDIRECT_SAMPLES / 2; i++ ) {
		s += va( "PARAM o%d = %s;\n", i, smPoisson16[i] );
	}
	s += "TEMP sc, base, n, x, uv, d, flux, np, cp, xp, dir, w, acc, alb;\n";

	// receiver position in the light's view, discard outside this face
	s += "RCP sc.w, fragment.texcoord[0].w;\n";
	s += "MUL sc.xy, fragment.texcoord[0], sc.w;\n";
	s += "ABS w.xy, sc;\n";
	s += "SUB w.xy, one, w;\n";
	s += "MOV w.z, fragment.texcoord[0].w;\n";
	s += "KIL w.xyzz;\n";
	s += "MAD base.xy, sc, half, half;\n";
	s += "MOV x, fragment.texcoord[2];\n";
	s += "DP3 n.w, fragment.texcoord[3], fragment.texcoord[3];\n";
	s += "RSQ n.w, n.w;\n";
	s += "MUL n.xyz, fragment.texcoord[3], n.w;\n";
	s += "MOV acc, zero;\n";

	for ( int i = 0; i < SM_INDIRECT_SAMPLES; i++ ) {
		s += va( "MAD uv.xy, o%d.%s, parms.x, base;\n", i / 2, ( i & 1 ) ? "zwzw" : "xyxy" );
		s += "TEX d, uv, texture[1], 2D;\n";
		s += "TEX flux, uv, texture[2], 2D;\n";
		s += "TEX np, uv, texture[3], 2D;\n";
		s += "MAD np.xyz, np, two, -one;\n";
		// reconstruct the sender's world position from the RSM depth
		s += "MAD cp.xy, uv, two, -one;\n";
		s += "MAD cp.z, d.x, two, -one;\n";
		s += "MOV cp.w, one.w;\n";
		s += "DP4 xp.x, cp, inv0;\n";
		s += "DP4 xp.y, cp, inv1;\n";
		s += "DP4 xp.z, cp, inv2;\n";
		s += "DP4 xp.w, cp, inv3;\n";
		s += "RCP xp.w, xp.w;\n";
		s += "MUL xp.xyz, xp, xp.w;\n";
		// form factor: cos(receiver) * cos(sender) / (1 + d^2 / falloff^2)
		s += "SUB dir.xyz, xp, x;\n";
		s += "DP3 dir.w, dir, dir;\n";
		s += "RSQ w.x, dir.w;\n";
		s += "MUL dir.xyz, dir, w.x;\n";
		s += "DP3_SAT w.y, n, dir;\n";
		s += "DP3_SAT w.z, np, -dir;\n";
		s += "MUL w.y, w.y, w.z;\n";
		s += "MAD w.z, dir.w, parms.y, one.x;\n";
		s += "RCP w.z, w.z;\n";
		s += "MUL w.y, w.y, w.z;\n";
		s += "MAD acc.xyz, flux, w.y, acc;\n";
	}

	s += "TEX alb, fragment.texcoord[1], texture[0], 2D;\n";
	s += "MUL acc.xyz, acc, alb;\n";
	if ( gammaInShader ) {
		// same brightness / gamma handling that dhewm3 injects into the interaction programs,
		// so bounced light matches the direct light it is added to
		s += "MUL_SAT acc.xyz, acc, parms.z;\n";
		s += "MUL_SAT acc.xyz, program.env[21], acc;\n";
		s += "POW result.color.x, acc.x, program.env[21].w;\n";
		s += "POW result.color.y, acc.y, program.env[21].w;\n";
		s += "POW result.color.z, acc.z, program.env[21].w;\n";
	} else {
		s += "MUL result.color.xyz, acc, parms.z;\n";
	}
	s += "MOV result.color.w, one.w;\n";
	s += "END\n";
	return s;
}

/*
==================
SM_LoadProgram
==================
*/
static GLuint SM_LoadProgram( GLenum target, const char *name, const char *text ) {
	GLuint id = 0;
	qglGenProgramsARB( 1, &id );
	qglBindProgramARB( target, id );
	qglGetError();
	qglProgramStringARB( target, GL_PROGRAM_FORMAT_ASCII_ARB, strlen( text ), text );

	GLint errPos = -1;
	qglGetIntegerv( GL_PROGRAM_ERROR_POSITION_ARB, &errPos );
	GLenum err = qglGetError();
	if ( err != GL_NO_ERROR || errPos != -1 ) {
		const GLubyte *str = qglGetString( GL_PROGRAM_ERROR_STRING_ARB );
		common->Warning( "shadow maps: failed to load ARB program '%s' at %d: %s", name, (int)errPos, str ? (const char *)str : "" );
		if ( smDeletePrograms ) {
			smDeletePrograms( 1, &id );
		}
		return 0;
	}
	return id;
}

/*
=========================================================================================

INIT / SHUTDOWN

=========================================================================================
*/

/*
==================
R_ShadowMap_InitGL

Called from R_InitOpenGL whenever a new GL context was created.
Only checks capabilities, the GL objects are created on first use.
==================
*/
void R_ShadowMap_InitGL( void ) {
	memset( &sm, 0, sizeof( sm ) );
	sm.extensionsChecked = true;

	common->Printf( "Shadow maps: " );

	bool fboCore = glConfig.glVersion >= 3.0f || R_CheckExtension( "GL_ARB_framebuffer_object" );
	bool fboExt = R_CheckExtension( "GL_EXT_framebuffer_object" );
	if ( fboCore ) {
		smGenFramebuffers = (smGenFramebuffers_t)GLimp_ExtensionPointer( "glGenFramebuffers" );
		smDeleteFramebuffers = (smDeleteFramebuffers_t)GLimp_ExtensionPointer( "glDeleteFramebuffers" );
		smBindFramebuffer = (smBindFramebuffer_t)GLimp_ExtensionPointer( "glBindFramebuffer" );
		smFramebufferTexture2D = (smFramebufferTexture2D_t)GLimp_ExtensionPointer( "glFramebufferTexture2D" );
		smCheckFramebufferStatus = (smCheckFramebufferStatus_t)GLimp_ExtensionPointer( "glCheckFramebufferStatus" );
	}
	if ( !smGenFramebuffers && fboExt ) {
		smGenFramebuffers = (smGenFramebuffers_t)GLimp_ExtensionPointer( "glGenFramebuffersEXT" );
		smDeleteFramebuffers = (smDeleteFramebuffers_t)GLimp_ExtensionPointer( "glDeleteFramebuffersEXT" );
		smBindFramebuffer = (smBindFramebuffer_t)GLimp_ExtensionPointer( "glBindFramebufferEXT" );
		smFramebufferTexture2D = (smFramebufferTexture2D_t)GLimp_ExtensionPointer( "glFramebufferTexture2DEXT" );
		smCheckFramebufferStatus = (smCheckFramebufferStatus_t)GLimp_ExtensionPointer( "glCheckFramebufferStatusEXT" );
	}
	smDeletePrograms = (smDeleteProgramsARB_t)GLimp_ExtensionPointer( "glDeleteProgramsARB" );

	bool haveFbo = smGenFramebuffers && smDeleteFramebuffers && smBindFramebuffer
		&& smFramebufferTexture2D && smCheckFramebufferStatus;
	bool haveDepthTex = glConfig.glVersion >= 1.4f || ( R_CheckExtension( "GL_ARB_depth_texture" ) && R_CheckExtension( "GL_ARB_shadow" ) );
	bool haveFpShadow = R_CheckExtension( "GL_ARB_fragment_program_shadow" );
	// the shadow term is stored in destination alpha
	bool haveAlpha = glConfig.alphabits >= 8;

	sm.supported = glConfig.allowARB2Path && haveFbo && haveDepthTex && haveFpShadow && haveAlpha;

	if ( glConfig.glVersion >= 2.0f ) {
		smDrawBuffers = (smDrawBuffers_t)GLimp_ExtensionPointer( "glDrawBuffers" );
	}
	if ( !smDrawBuffers && R_CheckExtension( "GL_ARB_draw_buffers" ) ) {
		smDrawBuffers = (smDrawBuffers_t)GLimp_ExtensionPointer( "glDrawBuffersARB" );
	}
	// the RSM fragment program uses "OPTION ARB_draw_buffers"
	sm.indirectSupported = glConfig.allowARB2Path && haveFbo && haveDepthTex
		&& smDrawBuffers != NULL && R_CheckExtension( "GL_ARB_draw_buffers" );

	// Code Modification - Normal Map Shadows: the self shadow term is stored in destination alpha like the shadow maps.
	sm.normalShadowsSupported = glConfig.allowARB2Path && haveAlpha;
	// End of Code Modification - Normal Map Shadows

	if ( sm.supported ) {
		common->Printf( "available%s\n", sm.indirectSupported ? ", indirect lighting available" : "" );
	} else {
		common->Printf( "not available (%s%s%s%s)\n", haveFbo ? "" : "no FBO ", haveDepthTex ? "" : "no depth textures ",
			haveFpShadow ? "" : "no ARB_fragment_program_shadow ", haveAlpha ? "" : "no destination alpha" );
	}
}

/*
==================
SM_FreeResources
==================
*/
static void SM_FreeResources( void ) {
	if ( !glConfig.isInitialized ) {
		return;
	}
	if ( smDeleteFramebuffers ) {
		if ( sm.depthFbo ) {
			smDeleteFramebuffers( 1, &sm.depthFbo );
		}
		if ( sm.rsmFbo ) {
			smDeleteFramebuffers( 1, &sm.rsmFbo );
		}
	}
	GLuint texs[4] = { sm.depthTex, sm.rsmDepthTex, sm.rsmFluxTex, sm.rsmNormalTex };
	for ( int i = 0; i < 4; i++ ) {
		if ( texs[i] ) {
			qglDeleteTextures( 1, &texs[i] );
		}
	}
	if ( smDeletePrograms ) {
		GLuint progs[] = { sm.vpCaster, sm.vpMask, sm.fpMask[0], sm.fpMask[1], sm.fpMask[2], sm.fpMask[3],
			sm.vpRsm, sm.fpRsm, sm.vpIndirect, sm.fpIndirect, sm.fpIndirectGamma };
		for ( int i = 0; i < (int)( sizeof( progs ) / sizeof( progs[0] ) ); i++ ) {
			if ( progs[i] ) {
				smDeletePrograms( 1, &progs[i] );
			}
		}
	}
	sm.depthFbo = sm.depthTex = 0;
	sm.rsmFbo = sm.rsmDepthTex = sm.rsmFluxTex = sm.rsmNormalTex = 0;
	sm.depthSize = sm.rsmSize = 0;
	sm.vpCaster = sm.vpMask = sm.vpRsm = sm.fpRsm = sm.vpIndirect = sm.fpIndirect = sm.fpIndirectGamma = 0;
	memset( sm.fpMask, 0, sizeof( sm.fpMask ) );
	sm.programsCreated = false;
	sm.indirectProgramsOk = false;

	// Code Modification - Shadow Map Atlas: free the atlas and its programs.
	if ( sm.atlasFbo && smDeleteFramebuffers ) {
		smDeleteFramebuffers( 1, &sm.atlasFbo );
	}
	if ( sm.atlasTex ) {
		qglDeleteTextures( 1, &sm.atlasTex );
	}
	if ( smDeletePrograms ) {
		for ( int i = 0; i < SM_NUM_MASK_VARIANTS; i++ ) {
			if ( sm.fpMaskAtlas[i] ) {
				smDeletePrograms( 1, &sm.fpMaskAtlas[i] );
			}
		}
	}
	sm.atlasFbo = sm.atlasTex = 0;
	sm.atlasSize = 0;
	memset( sm.fpMaskAtlas, 0, sizeof( sm.fpMaskAtlas ) );
	// End of Code Modification - Shadow Map Atlas

	// Code Modification - Normal Map Shadows: free the self shadow programs with the others.
	if ( smDeletePrograms ) {
		if ( sm.vpNormalShadow ) {
			smDeletePrograms( 1, &sm.vpNormalShadow );
		}
		if ( sm.fpNormalShadow ) {
			smDeletePrograms( 1, &sm.fpNormalShadow );
		}
	}
	sm.vpNormalShadow = sm.fpNormalShadow = 0;
	sm.normalShadowProgramsCreated = false;
	// End of Code Modification - Normal Map Shadows
}

/*
==================
R_ShadowMap_ShutdownGL

Called before the GL context is destroyed.
==================
*/
void R_ShadowMap_ShutdownGL( void ) {
	SM_FreeResources();
	memset( &sm, 0, sizeof( sm ) );
}

/*
==================
SM_CreateTexture
==================
*/
static GLuint SM_CreateTexture( int size, GLenum internalFormat, GLenum format, GLenum type, bool depthCompare ) {
	GLuint tex = 0;
	qglGenTextures( 1, &tex );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglTexImage2D( GL_TEXTURE_2D, 0, internalFormat, size, size, 0, format, type, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	if ( depthCompare ) {
		// linear filtering + compare mode gives 2x2 hardware PCF per tap
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE_ARB, GL_COMPARE_R_TO_TEXTURE_ARB );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC_ARB, GL_LEQUAL );
		qglTexParameteri( GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE_ARB, GL_INTENSITY );
	} else {
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		if ( format == GL_DEPTH_COMPONENT ) {
			qglTexParameteri( GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE_ARB, GL_LUMINANCE );
		}
	}
	return tex;
}

/*
==================
SM_CreatePrograms
==================
*/
static void SM_CreatePrograms( void ) {
	if ( sm.programsCreated ) {
		return;
	}
	sm.programsCreated = true;

	if ( sm.supported ) {
		sm.vpCaster = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "shadowmap caster", smCasterVP );
		sm.vpMask = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "shadowmap mask", smMaskVP );
		for ( int i = 0; i < SM_NUM_MASK_VARIANTS; i++ ) {
			idStr fp = SM_BuildMaskFP( smMaskTaps[i], false );
			sm.fpMask[i] = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, va( "shadowmap mask %d taps", smMaskTaps[i] ), fp.c_str() );
			// Code Modification - Shadow Map Atlas: atlas variant of the mask program.
			fp = SM_BuildMaskFP( smMaskTaps[i], true );
			sm.fpMaskAtlas[i] = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, va( "shadow atlas mask %d taps", smMaskTaps[i] ), fp.c_str() );
			// End of Code Modification - Shadow Map Atlas
		}
		if ( !sm.vpCaster || !sm.vpMask || !sm.fpMask[0] ) {
			common->Warning( "shadow maps: programs failed to load, using stencil shadows" );
			sm.supported = false;
		}
	}

	if ( sm.indirectSupported ) {
		if ( !sm.vpCaster ) {
			sm.vpCaster = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "shadowmap caster", smCasterVP );
		}
		sm.vpRsm = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "rsm", smRsmVP );
		sm.fpRsm = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, "rsm", smRsmFP );
		sm.vpIndirect = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "indirect", smIndirectVP );
		idStr fp = SM_BuildIndirectFP( false );
		sm.fpIndirect = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, "indirect", fp.c_str() );
		fp = SM_BuildIndirectFP( true );
		sm.fpIndirectGamma = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, "indirect gamma", fp.c_str() );
		sm.indirectProgramsOk = sm.vpRsm && sm.fpRsm && sm.vpIndirect && sm.fpIndirect && sm.fpIndirectGamma;
		if ( !sm.indirectProgramsOk ) {
			common->Warning( "shadow maps: indirect lighting programs failed to load, r_indirectLighting is unavailable" );
		}
	}
}

/*
==================
SM_CheckFbo
==================
*/
static bool SM_CheckFbo( const char *name ) {
	GLenum status = smCheckFramebufferStatus( GL_FRAMEBUFFER_EXT );
	if ( status != GL_FRAMEBUFFER_COMPLETE_EXT ) {
		common->Warning( "shadow maps: %s framebuffer incomplete (0x%x)", name, (unsigned int)status );
		return false;
	}
	return true;
}

/*
==================
SM_EnsureDepthMap
==================
*/
static bool SM_EnsureDepthMap( GLint prevFbo ) {
	int size = idMath::ClampInt( 128, Min( 4096, glConfig.maxTextureSize ), r_shadowMapSize.GetInteger() );
	if ( sm.depthFbo && sm.depthSize == size ) {
		return true;
	}
	if ( sm.depthFbo ) {
		smDeleteFramebuffers( 1, &sm.depthFbo );
		qglDeleteTextures( 1, &sm.depthTex );
		sm.depthFbo = sm.depthTex = 0;
	}
	sm.depthSize = size;
	sm.depthTex = SM_CreateTexture( size, GL_DEPTH_COMPONENT24_ARB, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, true );
	smGenFramebuffers( 1, &sm.depthFbo );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.depthFbo );
	smFramebufferTexture2D( GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, sm.depthTex, 0 );
	qglDrawBuffer( GL_NONE );
	qglReadBuffer( GL_NONE );
	bool ok = SM_CheckFbo( "shadow map" );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, prevFbo );
	return ok;
}

/*
==================
SM_EnsureRsm
==================
*/
static bool SM_EnsureRsm( GLint prevFbo ) {
	int size = idMath::ClampInt( 64, Min( 1024, glConfig.maxTextureSize ), r_indirectMapSize.GetInteger() );
	if ( sm.rsmFbo && sm.rsmSize == size ) {
		return true;
	}
	if ( sm.rsmFbo ) {
		smDeleteFramebuffers( 1, &sm.rsmFbo );
		GLuint texs[3] = { sm.rsmDepthTex, sm.rsmFluxTex, sm.rsmNormalTex };
		qglDeleteTextures( 3, texs );
		sm.rsmFbo = sm.rsmDepthTex = sm.rsmFluxTex = sm.rsmNormalTex = 0;
	}
	sm.rsmSize = size;
	sm.rsmDepthTex = SM_CreateTexture( size, GL_DEPTH_COMPONENT24_ARB, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, false );
	sm.rsmFluxTex = SM_CreateTexture( size, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false );
	sm.rsmNormalTex = SM_CreateTexture( size, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false );
	smGenFramebuffers( 1, &sm.rsmFbo );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.rsmFbo );
	smFramebufferTexture2D( GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, sm.rsmDepthTex, 0 );
	smFramebufferTexture2D( GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, sm.rsmFluxTex, 0 );
	smFramebufferTexture2D( GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT1_EXT, GL_TEXTURE_2D, sm.rsmNormalTex, 0 );
	const GLenum bufs[2] = { GL_COLOR_ATTACHMENT0_EXT, GL_COLOR_ATTACHMENT1_EXT };
	smDrawBuffers( 2, bufs );
	bool ok = SM_CheckFbo( "reflective shadow map" );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, prevFbo );
	return ok;
}

/*
==================
SM_BindTexture

Binds a raw GL texture and keeps the backend's texture cache in sync, so later
idImage::Bind() calls on this unit rebind correctly.
==================
*/
static void SM_BindTexture( int unit, GLuint tex ) {
	GL_SelectTexture( unit );
	qglBindTexture( GL_TEXTURE_2D, tex );
	backEnd.glState.tmu[unit].current2DMap = tex;
}

/*
=========================================================================================

FRONT END

=========================================================================================
*/

/*
==================
R_ShadowMap_CollectCasters

True if the front end has to build the shadow caster lists of the view lights.
==================
*/
bool R_ShadowMap_CollectCasters( void ) {
	// Code Modification - Vulkan Renderer Stage 5: the new renderer traces shadow rays against the original
	// surfaces, including casters outside the view, so it needs the same caster lists.
	if ( VK_IsActive() ) {
		return true;
	}
	// End of Code Modification - Vulkan Renderer Stage 5
	return ( r_shadowMapping.GetBool() && sm.supported ) || ( r_indirectLighting.GetBool() && sm.indirectSupported );
}

/*
==================
R_ShadowMap_ReplacesStencilShadows

True if shadow volumes don't need to be uploaded / drawn because the backend uses shadow maps.
==================
*/
bool R_ShadowMap_ReplacesStencilShadows( void ) {
	// Code Modification - Vulkan Renderer Stage 5: the new renderer draws no shadow volumes (ray traced
	// shadows), so they aren't generated or uploaded while it is active.
	if ( VK_IsActive() ) {
		return true;
	}
	// End of Code Modification - Vulkan Renderer Stage 5
	return r_shadowMapping.GetBool() && sm.supported;
}

/*
==================
R_ShadowMap_AddCaster

Adds a shadow casting surface of an interaction to the light's caster list.
Mirrors the checks the stencil path does for its shadow volumes.
==================
*/
void R_ShadowMap_AddCaster( viewLight_t *vLight, viewEntity_t *vEntity, const idRenderLightLocal *lightDef,
							const idMaterial *shader, srfTriangles_t *tri, bool noSelfShadow, const idScreenRect &scissor ) {
	if ( !tri || !shader ) {
		return;
	}
	// view weapons are drawn with a depth hack and never cast shadows
	if ( vEntity->weaponDepthHack ) {
		return;
	}

	const idRenderEntityLocal *entityDef = vEntity->entityDef;

	// check for view specific shadow suppression (player shadows, etc)
	if ( !r_skipSuppress.GetBool() ) {
		if ( entityDef->parms.suppressShadowInViewID &&
			entityDef->parms.suppressShadowInViewID == tr.viewDef->renderView.viewID ) {
			return;
		}
		if ( entityDef->parms.suppressShadowInLightID &&
			entityDef->parms.suppressShadowInLightID == lightDef->parms.lightId ) {
			return;
		}
	}

	// the shadow map is rendered from the original surface vertexes
	if ( !tri->ambientCache ) {
		if ( !R_CreateAmbientCache( tri, shader->ReceivesLighting() ) ) {
			return;
		}
	}
	vertexCache.Touch( tri->ambientCache );

	if ( !tri->indexCache && r_useIndexBuffers.GetBool() ) {
		vertexCache.Alloc( tri->indexes, tri->numIndexes * sizeof( tri->indexes[0] ), &tri->indexCache, true );
	}
	if ( tri->indexCache ) {
		vertexCache.Touch( tri->indexCache );
	}

	const idMaterial *linkShader = shader;
	R_GlobalShaderOverride( &linkShader );

	// NOSELFSHADOW surfaces cast shadows on other surfaces only, like the stencil path's localShadows
	R_LinkLightSurf( noSelfShadow ? &vLight->shadowMapLocalCasters : &vLight->shadowMapCasters,
		tri, vEntity, lightDef, linkShader, scissor, false );
}

/*
=========================================================================================

BACK END HELPERS

=========================================================================================
*/

/*
==================
SM_LightBounds

Global bounds of the light volume.
==================
*/
static void SM_LightBounds( const viewLight_t *vLight, idBounds &bounds ) {
	bounds.Clear();
	const srfTriangles_t *tris = vLight->frustumTris;
	if ( tris ) {
		for ( int i = 0; i < tris->numVerts; i++ ) {
			bounds.AddPoint( tris->verts[i].xyz );
		}
	}
	if ( bounds.IsCleared() ) {
		bounds = idBounds( vLight->globalLightOrigin );
		bounds.ExpandSelf( 1.0f );
	}
}

/*
==================
SM_FinishFace

Computes the inverse projection, used to reconstruct world positions from the RSM.
==================
*/
static void SM_FinishFace( smFace_t &face ) {
	idMat4 m( face.rows[0], face.rows[1], face.rows[2], face.rows[3] );
	if ( !m.InverseSelf() ) {
		m.Identity();
	}
	for ( int i = 0; i < 4; i++ ) {
		face.invRows[i] = m[i];
	}
}

/*
==================
SM_PerspectiveDepthRow

z row of a perspective projection, so that z/w maps [near, far] of the w row to [-1, 1]
==================
*/
static idVec4 SM_PerspectiveDepthRow( const idVec4 &wRow, float zNear, float zFar ) {
	float a = ( zFar + zNear ) / ( zFar - zNear );
	float b = -2.0f * zFar * zNear / ( zFar - zNear );
	idVec4 row = wRow * a;
	row[3] += b;
	return row;
}

/*
==================
SM_SetupFaces

Builds the shadow projections for a light. Returns the number of faces.
==================
*/
static int SM_SetupFaces( const viewLight_t *vLight, smFace_t faces[SM_MAX_FACES] ) {
	const idRenderLightLocal *lightDef = vLight->lightDef;
	const idVec3 &origin = vLight->globalLightOrigin;
	float zNear = r_shadowMapNear.GetFloat();

	idBounds bounds;
	SM_LightBounds( vLight, bounds );
	idVec3 corners[8];
	bounds.ToPoints( corners );

	if ( lightDef->parms.parallel ) {
		// orthographic projection looking down the light direction, fitted to the light volume
		idVec3 toLight = origin - bounds.GetCenter();
		if ( toLight.Normalize() < idMath::FLT_EPSILON ) {
			toLight.Set( 0.0f, 0.0f, 1.0f );
		}
		idVec3 fwd = -toLight;
		idVec3 right, up;
		fwd.NormalVectors( right, up );

		idBounds lb;
		lb.Clear();
		for ( int i = 0; i < 8; i++ ) {
			lb.AddPoint( idVec3( corners[i] * right, corners[i] * up, corners[i] * fwd ) );
		}
		lb.ExpandSelf( 1.0f );
		idVec3 size = lb[1] - lb[0];
		idVec3 center = lb.GetCenter();

		smFace_t &f = faces[0];
		f.ortho = true;
		f.rows[0] = idVec4( right.x, right.y, right.z, -center.x ) * ( 2.0f / size.x );
		f.rows[1] = idVec4( up.x, up.y, up.z, -center.y ) * ( 2.0f / size.y );
		f.rows[2] = idVec4( fwd.x, fwd.y, fwd.z, -center.z ) * ( 2.0f / size.z );
		f.rows[3] = idVec4( 0.0f, 0.0f, 0.0f, 1.0f );
		SM_FinishFace( f );
		return 1;
	}

	if ( !lightDef->parms.pointLight ) {
		// projected light: reuse the light's own texture projection, s/q and t/q are in [0,1]
		const idVec4 &S = vLight->lightProject[0].ToVec4();
		const idVec4 &T = vLight->lightProject[1].ToVec4();
		const idVec4 &Q = vLight->lightProject[2].ToVec4();

		float zFar = zNear * 2.0f;
		for ( int i = 0; i < 8; i++ ) {
			float q = Q.ToVec3() * corners[i] + Q[3];
			zFar = Max( zFar, q );
		}

		smFace_t &f = faces[0];
		f.ortho = false;
		f.rows[0] = S * 2.0f - Q;
		f.rows[1] = T * 2.0f - Q;
		f.rows[2] = SM_PerspectiveDepthRow( Q, zNear, zFar * 1.01f );
		f.rows[3] = Q;
		SM_FinishFace( f );
		return 1;
	}

	// point light: six 90 degree frustums around the (possibly off center) light origin.
	// The faces are aligned to the world axes so that together they partition all directions.
	float zFar = zNear * 2.0f;
	for ( int i = 0; i < 8; i++ ) {
		zFar = Max( zFar, ( corners[i] - origin ).Length() );
	}
	zFar *= 1.01f;

	static const idVec3 axes[6][3] = {
		// forward, right, up
		{ idVec3( 1, 0, 0 ), idVec3( 0, 1, 0 ), idVec3( 0, 0, 1 ) },
		{ idVec3( -1, 0, 0 ), idVec3( 0, -1, 0 ), idVec3( 0, 0, 1 ) },
		{ idVec3( 0, 1, 0 ), idVec3( -1, 0, 0 ), idVec3( 0, 0, 1 ) },
		{ idVec3( 0, -1, 0 ), idVec3( 1, 0, 0 ), idVec3( 0, 0, 1 ) },
		{ idVec3( 0, 0, 1 ), idVec3( 0, 1, 0 ), idVec3( -1, 0, 0 ) },
		{ idVec3( 0, 0, -1 ), idVec3( 0, 1, 0 ), idVec3( 1, 0, 0 ) }
	};
	for ( int i = 0; i < 6; i++ ) {
		const idVec3 &fwd = axes[i][0];
		const idVec3 &right = axes[i][1];
		const idVec3 &up = axes[i][2];
		smFace_t &f = faces[i];
		f.ortho = false;
		f.rows[0] = idVec4( right.x, right.y, right.z, -( right * origin ) );
		f.rows[1] = idVec4( up.x, up.y, up.z, -( up * origin ) );
		f.rows[3] = idVec4( fwd.x, fwd.y, fwd.z, -( fwd * origin ) );
		f.rows[2] = SM_PerspectiveDepthRow( f.rows[3], zNear, zFar );
		SM_FinishFace( f );
	}
	return 6;
}

/*
==================
SM_LocalRows

Transforms world space projection rows into a surface's model space.
modelMatrix is in GL (column major) order, world = M * local.
==================
*/
static void SM_LocalRows( const float modelMatrix[16], const idVec4 worldRows[4], idVec4 localRows[4] ) {
	for ( int i = 0; i < 4; i++ ) {
		const idVec4 &r = worldRows[i];
		for ( int k = 0; k < 3; k++ ) {
			localRows[i][k] = r[0] * modelMatrix[k * 4 + 0] + r[1] * modelMatrix[k * 4 + 1] + r[2] * modelMatrix[k * 4 + 2];
		}
		localRows[i][3] = r[0] * modelMatrix[12] + r[1] * modelMatrix[13] + r[2] * modelMatrix[14] + r[3];
	}
}

/*
==================
SM_CullLocalBounds

True if the model space bounds are completely outside the face frustum.
==================
*/
static bool SM_CullLocalBounds( const idBounds &bounds, const idVec4 localRows[4], bool ortho ) {
	if ( bounds.IsCleared() ) {
		return false;
	}
	idVec3 corners[8];
	bounds.ToPoints( corners );
	int andBits = -1;
	for ( int i = 0; i < 8; i++ ) {
		idVec4 p( corners[i].x, corners[i].y, corners[i].z, 1.0f );
		float x = localRows[0] * p;
		float y = localRows[1] * p;
		float z = localRows[2] * p;
		float w = localRows[3] * p;
		int bits = 0;
		if ( x < -w ) bits |= 1;
		if ( x > w ) bits |= 2;
		if ( y < -w ) bits |= 4;
		if ( y > w ) bits |= 8;
		if ( ortho ) {
			if ( z < -w ) bits |= 16;
			if ( z > w ) bits |= 32;
		} else if ( w <= 0.0f ) {
			bits |= 16;
		}
		andBits &= bits;
		if ( !andBits ) {
			return false;
		}
	}
	return andBits != 0;
}

/*
==================
SM_SetLocalRows
==================
*/
static void SM_SetLocalRows( GLenum target, int first, const idVec4 rows[4] ) {
	for ( int i = 0; i < 4; i++ ) {
		qglProgramLocalParameter4fvARB( target, first + i, rows[i].ToFloatPtr() );
	}
}

/*
==================
SM_RestoreView

Restores the view's viewport and the given scissor after rendering into an FBO.
==================
*/
static void SM_RestoreView( GLint prevFbo ) {
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, prevFbo );
	qglViewport( tr.viewportOffset[0] + backEnd.viewDef->viewport.x1,
		tr.viewportOffset[1] + backEnd.viewDef->viewport.y1,
		backEnd.viewDef->viewport.x2 + 1 - backEnd.viewDef->viewport.x1,
		backEnd.viewDef->viewport.y2 + 1 - backEnd.viewDef->viewport.y1 );
	qglEnable( GL_SCISSOR_TEST );
	qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
		backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
		backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
		backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
}

/*
==================
SM_DrawCasters

Depth only rendering of a caster chain with the caster vertex program bound.
==================
*/
static void SM_DrawCasters( const drawSurf_t *surf, const smFace_t &face ) {
	idVec4 localRows[4];
	for ( ; surf; surf = surf->nextOnLight ) {
		const srfTriangles_t *tri = surf->geo;
		if ( !tri || !tri->ambientCache ) {
			continue;
		}
		SM_LocalRows( surf->space->modelMatrix, face.rows, localRows );
		if ( SM_CullLocalBounds( tri->bounds, localRows, face.ortho ) ) {
			continue;
		}
		SM_SetLocalRows( GL_VERTEX_PROGRAM_ARB, 0, localRows );
		idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
		qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
		RB_DrawElementsWithCounters( tri );
	}
}

/*
==================
SM_RenderDepthFace

Renders the casters of one face into the shadow map.
==================
*/
static void SM_RenderDepthFace( const drawSurf_t *casters, const smFace_t &face, bool clear ) {
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.depthFbo );
	qglViewport( 0, 0, sm.depthSize, sm.depthSize );
	qglDisable( GL_SCISSOR_TEST );

	// depth writes on, color writes off
	GL_State( GLS_COLORMASK | GLS_ALPHAMASK | GLS_DEPTHFUNC_LESS );
	if ( clear ) {
		qglClear( GL_DEPTH_BUFFER_BIT );
	}
	if ( casters ) {
		// Doom 3 meshes are not guaranteed to be closed, so render both sides
		// and rely on polygon offset + bias against acne
		GL_Cull( CT_TWO_SIDED );
		qglEnable( GL_POLYGON_OFFSET_FILL );
		qglPolygonOffset( r_shadowMapPolygonFactor.GetFloat(), r_shadowMapPolygonOffset.GetFloat() );

		qglEnable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_FRAGMENT_PROGRAM_ARB );
		qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpCaster );

		SM_DrawCasters( casters, face );

		qglDisable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_POLYGON_OFFSET_FILL );
	}
}

/*
==================
SM_DrawMask

Writes the filtered shadow term of a face into destination alpha of the receivers.
The view's framebuffer, viewport and scissor must be current.
==================
*/
// Code Modification - Shadow Map Atlas: the depth texture and tile are parameters, so the same pass serves
// the per light shadow map (tile == NULL) and atlas tiles.
static void SM_DrawMask( const drawSurf_t *surf, const smFace_t &face, GLuint fpMask,
						 GLuint depthTex, int depthTexSize, const float *tileScaleBias, const float *tileClamp ) {
	if ( !surf ) {
		return;
	}
// End of Code Modification - Shadow Map Atlas

	GL_State( GLS_COLORMASK | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );

	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpMask );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, fpMask );

	// Code Modification - Shadow Map Atlas: texture, texel size and tile come from the caller.
	SM_BindTexture( 0, depthTex );

	float radius = r_shadowMapSoftness.GetFloat() / (float)depthTexSize;
	float filter[4] = { radius, radius, r_shadowMapBias.GetFloat(), 0.0f };
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, filter );
	if ( tileScaleBias ) {
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, tileScaleBias );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 2, tileClamp );
	}
	// End of Code Modification - Shadow Map Atlas

	idVec4 localRows[4];
	for ( ; surf; surf = surf->nextOnLight ) {
		const srfTriangles_t *tri = surf->geo;
		if ( !tri || !tri->ambientCache ) {
			continue;
		}
		SM_LocalRows( surf->space->modelMatrix, face.rows, localRows );
		if ( SM_CullLocalBounds( tri->bounds, localRows, face.ortho ) ) {
			continue;
		}

		// same matrix / scissor / depth hack handling as RB_CreateSingleDrawInteractions,
		// so that the depth values match the interaction pass exactly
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
		if ( surf->space->weaponDepthHack ) {
			RB_EnterWeaponDepthHack();
		}
		if ( surf->space->modelDepthHack ) {
			RB_EnterModelDepthHack( surf->space->modelDepthHack );
		}

		SM_SetLocalRows( GL_VERTEX_PROGRAM_ARB, 0, localRows );
		idDrawVert *ac = (idDrawVert *)vertexCache.Position( tri->ambientCache );
		qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
		RB_DrawElementsWithCounters( tri );

		if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f ) {
			RB_LeaveDepthHack();
		}
	}

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
}

/*
==================
SM_MaskProgram
==================
*/
// Code Modification - Shadow Map Atlas: picks from the atlas or the per light program set.
static GLuint SM_MaskProgram( bool atlas ) {
	const GLuint *set = atlas ? sm.fpMaskAtlas : sm.fpMask;
	int wanted = r_shadowMapSamples.GetInteger();
	GLuint best = set[0];
	for ( int i = 0; i < SM_NUM_MASK_VARIANTS; i++ ) {
		if ( smMaskTaps[i] <= wanted && set[i] ) {
			best = set[i];
		}
	}
	return best;
}
// End of Code Modification - Shadow Map Atlas

// Code Modification - Shadow Map Atlas: everything in this section implements r_shadowMapAtlas.
/*
=========================================================================================

BACK END: SHADOW MAP ATLAS

All shadow maps of a view are rendered up front into one large depth texture. Every
light face gets a square power of two tile whose size follows the light's size on
screen (its scissor rectangle), so distant or small lights cost fewer texels.

Tiles are allocated by sorting them from largest to smallest and handing them out
in Morton (Z) order in units of the smallest tile. Because every size is a power of
two and the sizes never grow, each tile lands on an offset that is a multiple of its
own area, which in Z order is always an aligned square: no fragmentation, no search.
If the tiles don't fit, the largest allowed tile size is halved until they do; lights
that still don't fit use the per light shadow map path.

The result is kept per view and can be looked up with RB_ShadowAtlas_FindLight(), so
other renderers (e.g. clustered forward shading) can sample the same shadows.

=========================================================================================
*/

typedef struct {
	const viewLight_t *		vLight;
	int						numFaces;
	smFace_t				faces[SM_MAX_FACES];
	bool					separateNoSelfShadow;	// extra tiles without the NOSELFSHADOW casters
	int						tileSize;
	int						firstTile;				// index into smAtlasTiles
	shadowAtlasLight_t		pub;					// what RB_ShadowAtlas_FindLight returns
} smAtlasLight_t;

typedef struct {
	int		light;		// index into smAtlasLights
	int		face;
	bool	noSelfShadowSet;	// true: tile for localInteractions (without NOSELFSHADOW casters)
	int		size;
	int		x, y;
} smAtlasTile_t;

static void SM_ClearAlphaInLightScissor( const viewLight_t *vLight );

static idList<smAtlasLight_t>	smAtlasLights;
static idList<smAtlasTile_t>	smAtlasTiles;
static const viewDef_t *		smAtlasView = NULL;	// the view the atlas currently holds

/*
==================
SM_MortonDecode

Inverse of interleaving the bits of x (even bits) and y (odd bits).
==================
*/
static int SM_CompactBits( unsigned int v ) {
	v &= 0x55555555;
	v = ( v | ( v >> 1 ) ) & 0x33333333;
	v = ( v | ( v >> 2 ) ) & 0x0f0f0f0f;
	v = ( v | ( v >> 4 ) ) & 0x00ff00ff;
	v = ( v | ( v >> 8 ) ) & 0x0000ffff;
	return (int)v;
}

static int SM_PowerOfTwoBelow( int v ) {
	int p = 1;
	while ( p * 2 <= v ) {
		p *= 2;
	}
	return p;
}

static int SM_PowerOfTwoAbove( int v ) {
	int p = 1;
	while ( p < v ) {
		p *= 2;
	}
	return p;
}

/*
==================
SM_EnsureAtlas
==================
*/
static bool SM_EnsureAtlas( GLint prevFbo ) {
	int size = SM_PowerOfTwoBelow( idMath::ClampInt( 1024, Min( 16384, glConfig.maxTextureSize ), r_shadowAtlasSize.GetInteger() ) );
	if ( sm.atlasFbo && sm.atlasSize == size ) {
		return true;
	}
	if ( sm.atlasFbo ) {
		smDeleteFramebuffers( 1, &sm.atlasFbo );
		qglDeleteTextures( 1, &sm.atlasTex );
		sm.atlasFbo = sm.atlasTex = 0;
	}
	sm.atlasSize = size;
	sm.atlasTex = SM_CreateTexture( size, GL_DEPTH_COMPONENT24_ARB, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, true );
	smGenFramebuffers( 1, &sm.atlasFbo );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.atlasFbo );
	smFramebufferTexture2D( GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, sm.atlasTex, 0 );
	qglDrawBuffer( GL_NONE );
	qglReadBuffer( GL_NONE );
	bool ok = SM_CheckFbo( "shadow atlas" );
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, prevFbo );
	return ok;
}

/*
==================
SM_AtlasLightNeedsShadows

Same conditions under which RB_ShadowMap_PrepareLight renders shadows.
==================
*/
static bool SM_AtlasLightNeedsShadows( const viewLight_t *vLight ) {
	if ( vLight->lightShader->IsFogLight() || vLight->lightShader->IsBlendLight() ) {
		return false;
	}
	if ( !vLight->shadowMapCasters && !vLight->shadowMapLocalCasters ) {
		return false;
	}
	if ( !vLight->localInteractions && !vLight->globalInteractions ) {
		return false;
	}
	return true;
}

/*
==================
SM_SortTilesBySize
==================
*/
static int SM_SortTilesBySize( const smAtlasTile_t *a, const smAtlasTile_t *b ) {
	if ( a->size != b->size ) {
		return b->size - a->size;
	}
	// keep the faces of a light together, purely for nicer debugging output
	if ( a->light != b->light ) {
		return a->light - b->light;
	}
	return a->face - b->face;
}

/*
==================
SM_AllocateAtlas

Picks tile sizes and positions. Returns the number of tiles that fit.
==================
*/
static int SM_AllocateAtlas( void ) {
	int minTile = SM_PowerOfTwoAbove( idMath::ClampInt( 32, sm.atlasSize, r_shadowAtlasMinTile.GetInteger() ) );
	int maxTile = SM_PowerOfTwoBelow( idMath::ClampInt( minTile, sm.atlasSize, r_shadowAtlasMaxTile.GetInteger() ) );
	int unitsPerRow = sm.atlasSize / minTile;
	int capacity = unitsPerRow * unitsPerRow;

	// desired size per light from its size on screen
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		smAtlasLight_t &l = smAtlasLights[i];
		const idScreenRect &r = l.vLight->scissorRect;
		int pixels = Max( r.x2 - r.x1 + 1, r.y2 - r.y1 + 1 );
		int want = (int)( pixels * r_shadowAtlasScale.GetFloat() );
		l.tileSize = idMath::ClampInt( minTile, maxTile, SM_PowerOfTwoAbove( Max( 1, want ) ) );
	}

	// shrink the largest tiles until everything fits (or everything is at the minimum)
	int limit = maxTile;
	for ( ;; ) {
		int needed = 0;
		for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
			const smAtlasLight_t &l = smAtlasLights[i];
			int units = ( Min( l.tileSize, limit ) / minTile );
			needed += units * units * l.numFaces * ( l.separateNoSelfShadow ? 2 : 1 );
		}
		if ( needed <= capacity || limit == minTile ) {
			break;
		}
		limit /= 2;
	}

	smAtlasTiles.SetNum( 0, false );
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		smAtlasLight_t &l = smAtlasLights[i];
		l.tileSize = Min( l.tileSize, limit );
		for ( int set = 0; set < ( l.separateNoSelfShadow ? 2 : 1 ); set++ ) {
			for ( int f = 0; f < l.numFaces; f++ ) {
				smAtlasTile_t t;
				t.light = i;
				t.face = f;
				t.noSelfShadowSet = ( set == 1 );
				t.size = l.tileSize;
				t.x = t.y = -1;
				smAtlasTiles.Append( t );
			}
		}
	}
	smAtlasTiles.Sort( SM_SortTilesBySize );

	// hand out positions in Z order; a light only uses the atlas if all of its tiles fit
	int offset = 0;
	int placed = 0;
	for ( int i = 0; i < smAtlasTiles.Num(); i++ ) {
		smAtlasTile_t &t = smAtlasTiles[i];
		int units = t.size / minTile;
		int area = units * units;
		if ( offset + area > capacity ) {
			break;
		}
		t.x = SM_CompactBits( (unsigned int)offset ) * minTile;
		t.y = SM_CompactBits( (unsigned int)offset >> 1 ) * minTile;
		offset += area;
		placed++;
	}
	return placed;
}

/*
==================
SM_FillAtlasFace

Public description of a tile for RB_ShadowAtlas_FindLight users and the mask pass.
==================
*/
static void SM_FillAtlasFace( shadowAtlasFace_t &out, const smFace_t &face, const smAtlasTile_t &tile ) {
	float inv = 1.0f / (float)sm.atlasSize;
	for ( int i = 0; i < 4; i++ ) {
		out.worldToClip[i] = face.rows[i];
	}
	out.ortho = face.ortho;
	out.tileScaleBias.Set( tile.size * inv, tile.size * inv, tile.x * inv, tile.y * inv );
	// half a texel inside, so bilinear PCF never reads the neighbouring tile
	out.tileClamp.Set( ( tile.x + 0.5f ) * inv, ( tile.y + 0.5f ) * inv,
		( tile.x + tile.size - 0.5f ) * inv, ( tile.y + tile.size - 0.5f ) * inv );
	out.tileRect[0] = tile.x;
	out.tileRect[1] = tile.y;
	out.tileRect[2] = tile.size;
}

/*
==================
SM_RenderAtlasTile
==================
*/
static void SM_RenderAtlasTile( const smAtlasLight_t &l, const smAtlasTile_t &tile ) {
	const smFace_t &face = l.faces[tile.face];
	const viewLight_t *vLight = l.vLight;

	qglViewport( tile.x, tile.y, tile.size, tile.size );
	qglScissor( tile.x, tile.y, tile.size, tile.size );
	qglClear( GL_DEPTH_BUFFER_BIT );

	SM_DrawCasters( vLight->shadowMapCasters, face );
	// the NOSELFSHADOW casters are left out of the tiles used for the NOSELFSHADOW receivers
	if ( !tile.noSelfShadowSet ) {
		SM_DrawCasters( vLight->shadowMapLocalCasters, face );
	}
}

/*
==================
RB_ShadowAtlas_RenderView

Called once per view, before the light interactions are drawn.
==================
*/
void RB_ShadowAtlas_RenderView( void ) {
	smAtlasLights.SetNum( 0, false );
	smAtlasTiles.SetNum( 0, false );
	smAtlasView = NULL;

	if ( !r_shadowMapping.GetBool() || !r_shadowMapAtlas.GetBool() || !sm.supported || sm.resourcesFailed ) {
		return;
	}
	SM_CreatePrograms();
	if ( !sm.supported || !sm.fpMaskAtlas[0] ) {
		return;
	}

	for ( viewLight_t *vLight = backEnd.viewDef->viewLights; vLight; vLight = vLight->next ) {
		if ( !SM_AtlasLightNeedsShadows( vLight ) ) {
			continue;
		}
		smAtlasLight_t &l = smAtlasLights.Alloc();
		memset( &l, 0, sizeof( l ) );
		l.vLight = vLight;
		l.numFaces = SM_SetupFaces( vLight, l.faces );
		// a second set of tiles is only needed when NOSELFSHADOW receivers and casters are both present
		l.separateNoSelfShadow = ( vLight->localInteractions != NULL && vLight->shadowMapLocalCasters != NULL );
		l.firstTile = -1;
	}
	if ( !smAtlasLights.Num() ) {
		return;
	}

	GLint prevFbo = 0;
	qglGetIntegerv( GL_FRAMEBUFFER_BINDING_EXT, &prevFbo );
	if ( !SM_EnsureAtlas( prevFbo ) ) {
		sm.resourcesFailed = true;
		common->Warning( "r_shadowMapAtlas: could not create the shadow atlas, shadow maps disabled" );
		smAtlasLights.SetNum( 0, false );
		return;
	}

	int placed = SM_AllocateAtlas();

	// a light is only served from the atlas if every one of its tiles was placed
	idList<bool> complete;
	complete.SetNum( smAtlasLights.Num() );
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		complete[i] = true;
	}
	for ( int i = placed; i < smAtlasTiles.Num(); i++ ) {
		complete[smAtlasTiles[i].light] = false;
	}

	// fill in the public data
	for ( int i = 0; i < placed; i++ ) {
		const smAtlasTile_t &t = smAtlasTiles[i];
		smAtlasLight_t &l = smAtlasLights[t.light];
		if ( !complete[t.light] ) {
			continue;
		}
		l.pub.numFaces = l.numFaces;
		SM_FillAtlasFace( t.noSelfShadowSet ? l.pub.noSelfShadowFaces[t.face] : l.pub.faces[t.face], l.faces[t.face], t );
		if ( !l.separateNoSelfShadow ) {
			l.pub.noSelfShadowFaces[t.face] = l.pub.faces[t.face];
		}
	}
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		if ( !complete[i] ) {
			smAtlasLights[i].pub.numFaces = 0;
		}
	}

	// render every placed tile
	smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.atlasFbo );
	qglEnable( GL_SCISSOR_TEST );
	GL_State( GLS_COLORMASK | GLS_ALPHAMASK | GLS_DEPTHFUNC_LESS );
	GL_Cull( CT_TWO_SIDED );
	qglEnable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( r_shadowMapPolygonFactor.GetFloat(), r_shadowMapPolygonOffset.GetFloat() );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpCaster );

	for ( int i = 0; i < placed; i++ ) {
		const smAtlasTile_t &t = smAtlasTiles[i];
		if ( complete[t.light] ) {
			SM_RenderAtlasTile( smAtlasLights[t.light], t );
		}
	}

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_POLYGON_OFFSET_FILL );
	SM_RestoreView( prevFbo );

	smAtlasView = backEnd.viewDef;

	if ( r_showShadowAtlas.GetBool() ) {
		int used = 0;
		for ( int i = 0; i < placed; i++ ) {
			used += smAtlasTiles[i].size * smAtlasTiles[i].size;
		}
		common->Printf( "shadow atlas %d: %d lights, %d/%d tiles placed, %.1f%% used\n", sm.atlasSize,
			smAtlasLights.Num(), placed, smAtlasTiles.Num(), 100.0f * used / ( (float)sm.atlasSize * sm.atlasSize ) );
	}
}

/*
==================
RB_ShadowAtlas_FindLight

Shadow atlas data of a light of the view currently being drawn, NULL if the light
has no atlas shadows (no casters, atlas disabled, or it didn't fit).
==================
*/
const shadowAtlasLight_t *RB_ShadowAtlas_FindLight( const viewLight_t *vLight ) {
	if ( smAtlasView != backEnd.viewDef ) {
		return NULL;
	}
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		if ( smAtlasLights[i].vLight == vLight ) {
			return smAtlasLights[i].pub.numFaces ? &smAtlasLights[i].pub : NULL;
		}
	}
	return NULL;
}

/*
==================
RB_ShadowAtlas_Texture
==================
*/
unsigned int RB_ShadowAtlas_Texture( int *size ) {
	if ( size ) {
		*size = sm.atlasSize;
	}
	return smAtlasView == backEnd.viewDef ? sm.atlasTex : 0;
}

/*
==================
SM_DrawAtlasMasks

Mask passes of a light whose shadows are in the atlas. Returns false if the light isn't in the atlas.
==================
*/
static bool SM_DrawAtlasMasks( const viewLight_t *vLight ) {
	const shadowAtlasLight_t *al = RB_ShadowAtlas_FindLight( vLight );
	if ( !al ) {
		return false;
	}
	const smAtlasLight_t *l = NULL;
	for ( int i = 0; i < smAtlasLights.Num(); i++ ) {
		if ( smAtlasLights[i].vLight == vLight ) {
			l = &smAtlasLights[i];
			break;
		}
	}

	SM_ClearAlphaInLightScissor( vLight );
	GLuint fpMask = SM_MaskProgram( true );

	for ( int f = 0; f < al->numFaces; f++ ) {
		const smFace_t &face = l->faces[f];
		const shadowAtlasFace_t &nss = al->noSelfShadowFaces[f];
		const shadowAtlasFace_t &all = al->faces[f];
		SM_DrawMask( vLight->localInteractions, face, fpMask, sm.atlasTex, sm.atlasSize,
			nss.tileScaleBias.ToFloatPtr(), nss.tileClamp.ToFloatPtr() );
		SM_DrawMask( vLight->globalInteractions, face, fpMask, sm.atlasTex, sm.atlasSize,
			all.tileScaleBias.ToFloatPtr(), all.tileClamp.ToFloatPtr() );
	}

	GL_SelectTexture( 0 );
	globalImages->BindNull();
	return true;
}
// End of Code Modification - Shadow Map Atlas

/*
=========================================================================================

BACK END: SHADOWS

=========================================================================================
*/

// Code Modification - Normal Map Shadows: shared by the shadow map and normal map shadow passes.
/*
==================
SM_ClearAlphaInLightScissor

Sets destination alpha (the shadow term) to 1 = "fully lit" inside the light's scissor.
==================
*/
static void SM_ClearAlphaInLightScissor( const viewLight_t *vLight ) {
	backEnd.currentScissor = vLight->scissorRect;
	qglScissor( backEnd.viewDef->viewport.x1 + backEnd.currentScissor.x1,
		backEnd.viewDef->viewport.y1 + backEnd.currentScissor.y1,
		backEnd.currentScissor.x2 + 1 - backEnd.currentScissor.x1,
		backEnd.currentScissor.y2 + 1 - backEnd.currentScissor.y1 );
	GL_State( GLS_COLORMASK | GLS_DEPTHMASK | GLS_DEPTHFUNC_ALWAYS );
	GLfloat clearColor[4];
	qglGetFloatv( GL_COLOR_CLEAR_VALUE, clearColor );
	qglClearColor( 0.0f, 0.0f, 0.0f, 1.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	qglClearColor( clearColor[0], clearColor[1], clearColor[2], clearColor[3] );
}
// End of Code Modification - Normal Map Shadows

/*
==================
RB_ShadowMap_PrepareLight

Called by RB_ARB2_DrawInteractions for each light instead of the stencil shadow passes.
On SM_LIGHT_MASKED the shadow term of every pixel of the light's opaque receivers
is in destination alpha, and the interactions have to be blended with it.
==================
*/
shadowMapLightResult_t RB_ShadowMap_PrepareLight( const viewLight_t *vLight ) {
	if ( !r_shadowMapping.GetBool() || !sm.supported ) {
		if ( r_shadowMapping.GetBool() && sm.extensionsChecked && !sm.warnedUnsupported ) {
			sm.warnedUnsupported = true;
			common->Warning( "r_shadowMapping: shadow maps are not supported by this GL driver, using stencil shadows" );
		}
		return SM_LIGHT_NOT_USED;
	}
	if ( sm.resourcesFailed ) {
		return SM_LIGHT_NOT_USED;
	}

	SM_CreatePrograms();
	if ( !sm.supported ) {
		return SM_LIGHT_NOT_USED;
	}

	// lights without casters (noShadows lights, r_shadows 0, nothing in range) are simply unshadowed
	if ( !vLight->shadowMapCasters && !vLight->shadowMapLocalCasters ) {
		return SM_LIGHT_UNSHADOWED;
	}
	if ( !vLight->localInteractions && !vLight->globalInteractions ) {
		return SM_LIGHT_UNSHADOWED;
	}

	// Code Modification - Shadow Map Atlas: lights that got atlas tiles only need their mask passes here,
	// lights that didn't fit into the atlas fall through to the per light shadow map below.
	if ( SM_DrawAtlasMasks( vLight ) ) {
		return SM_LIGHT_MASKED;
	}
	// End of Code Modification - Shadow Map Atlas

	GLint prevFbo = 0;
	qglGetIntegerv( GL_FRAMEBUFFER_BINDING_EXT, &prevFbo );
	if ( !SM_EnsureDepthMap( prevFbo ) ) {
		sm.resourcesFailed = true;
		common->Warning( "r_shadowMapping: could not create the shadow map, using stencil shadows" );
		return SM_LIGHT_NOT_USED;
	}

	smFace_t faces[SM_MAX_FACES];
	int numFaces = SM_SetupFaces( vLight, faces );

	// reset the shadow term to "fully lit" inside the light's scissor, fragments
	// that no face covers (near plane, outside a projected light) stay lit
	SM_ClearAlphaInLightScissor( vLight );

	GLuint fpMask = SM_MaskProgram( false );

	for ( int i = 0; i < numFaces; i++ ) {
		const smFace_t &face = faces[i];

		// surfaces with NOSELFSHADOW only see the shadows of the other casters
		if ( vLight->localInteractions ) {
			SM_RenderDepthFace( vLight->shadowMapCasters, face, true );
			SM_RestoreView( prevFbo );
			SM_DrawMask( vLight->localInteractions, face, fpMask, sm.depthTex, sm.depthSize, NULL, NULL );
		}
		if ( vLight->globalInteractions ) {
			if ( vLight->localInteractions ) {
				// add the NOSELFSHADOW casters to the existing map
				SM_RenderDepthFace( vLight->shadowMapLocalCasters, face, false );
			} else {
				SM_RenderDepthFace( vLight->shadowMapCasters, face, true );
				SM_RenderDepthFace( vLight->shadowMapLocalCasters, face, false );
			}
			SM_RestoreView( prevFbo );
			SM_DrawMask( vLight->globalInteractions, face, fpMask, sm.depthTex, sm.depthSize, NULL, NULL );
		}
	}

	// leave texture unit 0 the way the interaction code expects it
	GL_SelectTexture( 0 );
	globalImages->BindNull();

	return SM_LIGHT_MASKED;
}

/*
=========================================================================================

BACK END: INDIRECT LIGHTING

=========================================================================================
*/

/*
==================
SM_SetSurfacePointers

Same vertex arrays as the interaction pass.
==================
*/
static void SM_SetSurfacePointers( const drawSurf_t *surf ) {
	idDrawVert *ac = (idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
	qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
	qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
	qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
}

/*
==================
SM_DrawRsmInteraction

RB_CreateSingleDrawInteractions callback: renders a caster into the reflective shadow map.
==================
*/
static void SM_DrawRsmInteraction( const drawInteraction_t *din ) {
	const float *m = din->surf->space->modelMatrix;
	idVec4 localRows[4];
	SM_LocalRows( m, smCurrentFace->rows, localRows );
	SM_SetLocalRows( GL_VERTEX_PROGRAM_ARB, 0, localRows );

	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 4, din->diffuseMatrix[0].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 5, din->diffuseMatrix[1].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 6, din->lightProjection[0].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 7, din->lightProjection[1].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 8, din->lightProjection[2].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 9, din->lightProjection[3].ToFloatPtr() );
	for ( int i = 0; i < 3; i++ ) {
		float rot[4] = { m[i], m[4 + i], m[8 + i], 0.0f };
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 10 + i, rot );
	}
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, din->diffuseColor.ToFloatPtr() );

	GL_SelectTexture( 0 );
	din->diffuseImage->Bind();
	GL_SelectTexture( 1 );
	din->lightImage->Bind();
	GL_SelectTexture( 2 );
	din->lightFalloffImage->Bind();

	RB_DrawElementsWithCounters( din->surf->geo );
}

/*
==================
SM_DrawIndirectInteraction

RB_CreateSingleDrawInteractions callback: gathers bounced light for a receiver.
==================
*/
static void SM_DrawIndirectInteraction( const drawInteraction_t *din ) {
	const float *m = din->surf->space->modelMatrix;
	idVec4 localRows[4];
	SM_LocalRows( m, smCurrentFace->rows, localRows );
	SM_SetLocalRows( GL_VERTEX_PROGRAM_ARB, 0, localRows );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 4, din->diffuseMatrix[0].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 5, din->diffuseMatrix[1].ToFloatPtr() );
	for ( int i = 0; i < 3; i++ ) {
		float row[4] = { m[i], m[4 + i], m[8 + i], m[12 + i] };
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 6 + i, row );
	}

	GL_SelectTexture( 0 );
	din->diffuseImage->Bind();

	RB_DrawElementsWithCounters( din->surf->geo );
}

/*
==================
SM_RenderRsmChain
==================
*/
static void SM_RenderRsmChain( const drawSurf_t *surf, const smFace_t &face ) {
	idVec4 localRows[4];
	for ( ; surf; surf = surf->nextOnLight ) {
		if ( !surf->geo || !surf->geo->ambientCache || !surf->material ) {
			continue;
		}
		SM_LocalRows( surf->space->modelMatrix, face.rows, localRows );
		if ( SM_CullLocalBounds( surf->geo->bounds, localRows, face.ortho ) ) {
			continue;
		}
		SM_SetSurfacePointers( surf );
		RB_CreateSingleDrawInteractions( surf, SM_DrawRsmInteraction );
	}
}

/*
==================
SM_GatherChain
==================
*/
static void SM_GatherChain( const drawSurf_t *surf, const smFace_t &face ) {
	idVec4 localRows[4];
	for ( ; surf; surf = surf->nextOnLight ) {
		if ( !surf->geo || !surf->geo->ambientCache ) {
			continue;
		}
		SM_LocalRows( surf->space->modelMatrix, face.rows, localRows );
		if ( SM_CullLocalBounds( surf->geo->bounds, localRows, face.ortho ) ) {
			continue;
		}
		SM_SetSurfacePointers( surf );
		RB_CreateSingleDrawInteractions( surf, SM_DrawIndirectInteraction );
	}
}

/*
==================
RB_IndirectLight_DrawLight

Adds one bounce of diffuse light for a light, after its direct interactions were drawn.
==================
*/
void RB_IndirectLight_DrawLight( viewLight_t *vLight ) {
	if ( !r_indirectLighting.GetBool() || !sm.indirectSupported || sm.resourcesFailed ) {
		return;
	}
	if ( r_indirectScale.GetFloat() <= 0.0f ) {
		return;
	}
	if ( vLight->lightShader->IsAmbientLight() ) {
		return;
	}
	if ( !vLight->shadowMapCasters && !vLight->shadowMapLocalCasters ) {
		return;
	}
	if ( !vLight->localInteractions && !vLight->globalInteractions ) {
		return;
	}

	SM_CreatePrograms();
	if ( !sm.indirectProgramsOk ) {
		return;
	}

	GLint prevFbo = 0;
	qglGetIntegerv( GL_FRAMEBUFFER_BINDING_EXT, &prevFbo );
	if ( !SM_EnsureRsm( prevFbo ) ) {
		sm.indirectSupported = false;
		common->Warning( "r_indirectLighting: could not create the reflective shadow map, disabled" );
		return;
	}

	backEnd.vLight = vLight;

	smFace_t faces[SM_MAX_FACES];
	int numFaces = SM_SetupFaces( vLight, faces );

	float falloff = r_indirectFalloff.GetFloat();
	float parms[4] = {
		r_indirectRadius.GetFloat(),
		1.0f / ( falloff * falloff ),
		r_indirectScale.GetFloat() / (float)SM_INDIRECT_SAMPLES,
		0.0f
	};
	GLuint fpGather = r_gammaInShader.GetBool() ? sm.fpIndirectGamma : sm.fpIndirect;

	qglEnableVertexAttribArrayARB( 8 );
	qglEnableVertexAttribArrayARB( 11 );

	for ( int f = 0; f < numFaces; f++ ) {
		const smFace_t &face = faces[f];
		smCurrentFace = &face;

		// --- reflective shadow map ---
		smBindFramebuffer( GL_FRAMEBUFFER_EXT, sm.rsmFbo );
		qglViewport( 0, 0, sm.rsmSize, sm.rsmSize );
		qglDisable( GL_SCISSOR_TEST );
		GL_State( GLS_DEPTHFUNC_LESS );
		GLfloat clearColor[4];
		qglGetFloatv( GL_COLOR_CLEAR_VALUE, clearColor );
		qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		qglClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );
		qglClearColor( clearColor[0], clearColor[1], clearColor[2], clearColor[3] );
		GL_Cull( CT_TWO_SIDED );

		qglEnable( GL_VERTEX_PROGRAM_ARB );
		qglEnable( GL_FRAGMENT_PROGRAM_ARB );
		qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpRsm );
		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, sm.fpRsm );

		SM_RenderRsmChain( vLight->shadowMapCasters, face );
		SM_RenderRsmChain( vLight->shadowMapLocalCasters, face );

		SM_RestoreView( prevFbo );

		// --- gather into the view ---
		qglStencilFunc( GL_ALWAYS, 128, 255 );
		GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );
		qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpIndirect );
		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, fpGather );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, face.invRows[0].ToFloatPtr() );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, face.invRows[1].ToFloatPtr() );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 2, face.invRows[2].ToFloatPtr() );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 3, face.invRows[3].ToFloatPtr() );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 4, parms );

		SM_BindTexture( 1, sm.rsmDepthTex );
		SM_BindTexture( 2, sm.rsmFluxTex );
		SM_BindTexture( 3, sm.rsmNormalTex );

		SM_GatherChain( vLight->localInteractions, face );
		SM_GatherChain( vLight->globalInteractions, face );
	}
	smCurrentFace = NULL;

	qglDisableVertexAttribArrayARB( 8 );
	qglDisableVertexAttribArrayARB( 11 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );

	for ( int i = 3; i >= 0; i-- ) {
		GL_SelectTexture( i );
		globalImages->BindNull();
	}
}

// Code Modification - Normal Map Shadows: everything below implements r_normalMapShadows.
/*
=========================================================================================

BACK END: NORMAL MAP SELF SHADOWS

The normal map is treated as the slope of a small height field. For each pixel the
fragment program walks from the pixel towards the light in texture space, integrates
the slopes along that line to get the relief height relative to the pixel, and compares
it with the height of the ray to the light. If the relief rises above the ray, the pixel
is in the shadow of a bump. The result is multiplied into destination alpha, the same
shadow term the shadow maps use, so the interaction programs stay unmodified.

=========================================================================================
*/

static const int SM_NORMAL_SHADOW_STEPS = 8;

// tangent space light vector and bump texture coordinates
static const char *smNormalShadowVP =
	"!!ARBvp1.0\n"
	"OPTION ARB_position_invariant;\n"
	"# Code Modification - Normal Map Shadows: self shadowing from the normal map\n"
	"# local[0] light origin in model space, local[1..2] bump texture matrix\n"
	"# attrib[8] texcoord, attrib[9] tangent (s), attrib[10] bitangent (t), attrib[11] normal\n"
	"PARAM defaultTC = { 0, 0.5, 0, 1 };\n"
	"TEMP toLight;\n"
	"SUB toLight, program.local[0], vertex.position;\n"
	"DP3 result.texcoord[0].x, vertex.attrib[9], toLight;\n"
	"DP3 result.texcoord[0].y, vertex.attrib[10], toLight;\n"
	"DP3 result.texcoord[0].z, vertex.attrib[11], toLight;\n"
	"MOV result.texcoord[1], defaultTC;\n"
	"DP4 result.texcoord[1].x, vertex.attrib[8], program.local[1];\n"
	"DP4 result.texcoord[1].y, vertex.attrib[8], program.local[2];\n"
	"END\n";

/*
==================
SM_BuildNormalShadowFP
==================
*/
static idStr SM_BuildNormalShadowFP( void ) {
	idStr s;
	s += "!!ARBfp1.0\n";
	s += "# Code Modification - Normal Map Shadows: height field march through the normal map\n";
	s += "# texture[0] = bump map (x stored in alpha, like the interaction programs expect)\n";
	s += "# local[0] = { uv step u, uv step v, step length in texels * height scale, step length in texels }\n";
	s += "# local[1] = { 1 / softness, strength, 0, 0 }\n";
	s += "PARAM step = program.local[0];\n";
	s += "PARAM parms = program.local[1];\n";
	s += "PARAM one = { 1, 1, 1, 1 };\n";
	s += "PARAM two = { 2, 2, 2, 2 };\n";
	s += "PARAM tiny = { 0.0001, 0.0001, 0.0001, 0.0001 };\n";
	s += "PARAM minZ = { 0.1, 0.1, 0.1, 0.1 };\n";
	s += "PARAM zero = { 0, 0, 0, 0 };\n";
	s += "TEMP L, dir, uv, n, t, h, occ;\n";
	// normalized tangent space light vector
	s += "DP3 L.w, fragment.texcoord[0], fragment.texcoord[0];\n";
	s += "RSQ L.w, L.w;\n";
	s += "MUL L.xyz, fragment.texcoord[0], L.w;\n";
	// direction in the texture plane and the ray's rise per texel: tan( elevation ) = Lz / |Lxy|
	s += "MUL t.xy, L, L;\n";
	s += "ADD t.x, t.x, t.y;\n";
	s += "ADD t.x, t.x, tiny.x;\n";
	s += "RSQ t.y, t.x;\n";
	s += "MUL dir.xy, L, t.y;\n";
	s += "MUL t.z, L.z, t.y;\n";
	// h.x = relief height, h.y = ray height, both relative to the start pixel, in texels
	s += "MUL h.w, t.z, step.w;\n";	// ray rise per step
	s += "MOV h.xy, zero;\n";
	s += "MOV occ, zero;\n";
	s += "MOV uv, fragment.texcoord[1];\n";
	for ( int i = 0; i < SM_NORMAL_SHADOW_STEPS; i++ ) {
		s += "MAD uv.xy, dir, step, uv;\n";
		s += "TEX n, uv, texture[0], 2D;\n";
		s += "MOV n.x, n.w;\n";
		s += "MAD n.xyz, n, two, -one;\n";
		// height change along dir = -( n.xy dot dir ) / n.z per texel
		s += "MUL t.xy, n, dir;\n";
		s += "ADD t.x, t.x, t.y;\n";
		s += "MAX t.z, n.z, minZ.x;\n";
		s += "RCP t.z, t.z;\n";
		s += "MUL t.x, t.x, t.z;\n";
		s += "MAD h.x, -t.x, step.z, h.x;\n";
		s += "ADD h.y, h.y, h.w;\n";
		// how far the relief pokes through the ray, faded in over the softness
		s += "SUB t.w, h.x, h.y;\n";
		s += "MUL_SAT t.w, t.w, parms.x;\n";
		s += "MAX occ.x, occ.x, t.w;\n";
	}
	// surfaces facing away from the light get no light anyway; don't add a terminator line there
	s += "CMP occ.x, L.z, zero.x, occ.x;\n";
	s += "MAD_SAT result.color, -occ.x, parms.y, one;\n";
	s += "END\n";
	return s;
}

/*
==================
SM_CreateNormalShadowPrograms
==================
*/
static bool SM_CreateNormalShadowPrograms( void ) {
	if ( !sm.normalShadowProgramsCreated ) {
		sm.normalShadowProgramsCreated = true;
		sm.vpNormalShadow = SM_LoadProgram( GL_VERTEX_PROGRAM_ARB, "normal map shadow", smNormalShadowVP );
		idStr fp = SM_BuildNormalShadowFP();
		sm.fpNormalShadow = SM_LoadProgram( GL_FRAGMENT_PROGRAM_ARB, "normal map shadow", fp.c_str() );
		if ( !sm.vpNormalShadow || !sm.fpNormalShadow ) {
			common->Warning( "r_normalMapShadows: programs failed to load, disabled" );
			sm.normalShadowsSupported = false;
		}
	}
	return sm.normalShadowsSupported;
}

/*
==================
SM_DrawNormalShadowInteraction

RB_CreateSingleDrawInteractions callback: multiplies the self shadow term of one bump stage into destination alpha.
==================
*/
static void SM_DrawNormalShadowInteraction( const drawInteraction_t *din ) {
	// a flat normal map can't shadow itself
	if ( din->bumpImage == globalImages->flatNormalMap ) {
		return;
	}

	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, din->localLightOrigin.ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, din->bumpMatrix[0].ToFloatPtr() );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 2, din->bumpMatrix[1].ToFloatPtr() );

	GL_SelectTexture( 0 );
	din->bumpImage->Bind();

	// march length is given in texels of this normal map, so the effect has the same
	// size on low and high resolution textures
	float texels = r_normalMapShadowLength.GetFloat() / (float)SM_NORMAL_SHADOW_STEPS;
	float w = (float)Max( 1, din->bumpImage->uploadWidth );
	float h = (float)Max( 1, din->bumpImage->uploadHeight );
	float step[4] = { texels / w, texels / h, texels * r_normalMapShadowHeight.GetFloat(), texels };
	float parms[4] = { 1.0f / r_normalMapShadowSoftness.GetFloat(), r_normalMapShadowStrength.GetFloat(), 0.0f, 0.0f };
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, step );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, parms );

	RB_DrawElementsWithCounters( din->surf->geo );
}

/*
==================
SM_NormalShadowChain
==================
*/
static void SM_NormalShadowChain( const drawSurf_t *surf ) {
	for ( ; surf; surf = surf->nextOnLight ) {
		if ( !surf->geo || !surf->geo->ambientCache ) {
			continue;
		}
		idDrawVert *ac = (idDrawVert *)vertexCache.Position( surf->geo->ambientCache );
		qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
		qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
		qglVertexAttribPointerARB( 9, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
		qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
		qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
		RB_CreateSingleDrawInteractions( surf, SM_DrawNormalShadowInteraction );
	}
}

/*
==================
RB_NormalMapShadows_DrawLight

Called for each light before its opaque interactions, after RB_ShadowMap_PrepareLight.
If alphaHoldsShadowMap is false, destination alpha is first reset to "lit".
Returns true if destination alpha now holds the shadow term and the interactions must be blended with it.
==================
*/
bool RB_NormalMapShadows_DrawLight( viewLight_t *vLight, bool alphaHoldsShadowMap ) {
	if ( !r_normalMapShadows.GetBool() || !sm.normalShadowsSupported ) {
		return alphaHoldsShadowMap;
	}
	if ( r_normalMapShadowStrength.GetFloat() <= 0.0f || vLight->lightShader->IsAmbientLight() ) {
		return alphaHoldsShadowMap;
	}
	// NOSELFSHADOW materials (localInteractions) opted out of self shadowing, so only global ones get it
	if ( !vLight->globalInteractions ) {
		return alphaHoldsShadowMap;
	}
	if ( !SM_CreateNormalShadowPrograms() ) {
		return alphaHoldsShadowMap;
	}

	backEnd.vLight = vLight;

	if ( !alphaHoldsShadowMap ) {
		SM_ClearAlphaInLightScissor( vLight );
	}

	// dst.a = dst.a * src.a, color untouched
	qglStencilFunc( GL_ALWAYS, 128, 255 );
	GL_State( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_SRC_ALPHA | GLS_COLORMASK | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL );

	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, sm.vpNormalShadow );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, sm.fpNormalShadow );
	qglEnableVertexAttribArrayARB( 8 );
	qglEnableVertexAttribArrayARB( 9 );
	qglEnableVertexAttribArrayARB( 10 );
	qglEnableVertexAttribArrayARB( 11 );

	SM_NormalShadowChain( vLight->globalInteractions );

	qglDisableVertexAttribArrayARB( 8 );
	qglDisableVertexAttribArrayARB( 9 );
	qglDisableVertexAttribArrayARB( 10 );
	qglDisableVertexAttribArrayARB( 11 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );

	GL_SelectTexture( 0 );
	globalImages->BindNull();

	return true;
}
// End of Code Modification - Normal Map Shadows

// End of Code Modification - Shadow Maps
