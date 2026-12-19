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

// Code Modification - GPU Particles: This whole file is new.
//
// GPU particle simulation and particle lighting.
//
// GPU particles (r_gpuParticles)
// ------------------------------
// The original renderer evaluates every particle of every .prt stage on the CPU each frame
// (idParticleStage::CreateParticle) and uploads the resulting quads into the vertex cache.
// With r_gpuParticles 1, eligible stages instead get a static "seed" mesh that is built once per
// render entity: four vertices per quad that only carry the particle index, the corner / quad
// number and a few uniform random numbers. The vertex shader below re-implements the
// idParticleStage math (spawn timing, distributions, directions, custom paths, gravity, size,
// aspect, rotation, orientation, aimed trails, strip animation and fades) from per-draw uniforms,
// so the CPU only computes a handful of constants per surface and the seed mesh stays resident.
//
// Differences to the CPU path, all deliberate:
// * idRandom sequences cannot be reproduced cheaply in a shader. Every particle gets its own
//   uniform random numbers (generated once into the seed mesh) that are shifted with a different
//   irrational step per cycle and per entity diversity. The distributions are the same, the exact
//   positions of individual particles are not.
// * The sphere distribution samples the unit ball directly instead of using rejection sampling
//   (same uniform distribution, no loop).
// * View aligned particles face the view that renders them, the CPU path uses the first view of
//   the frame (mirrors and remote cameras now see correctly oriented particles).
// Stages the shader cannot reproduce keep the CPU path: idDeclTable driven parameters, materials
// with vertex/fragment programs, texgen, deforms, lit (diffuse/bump/specular) stages, opaque or
// shadow casting materials, or more than 16384 quads.
//
// Particle lighting (r_particleLighting)
// --------------------------------------
// Doom 3 draws particles fully bright, smoke in a dark corridor glows as much as smoke next to
// a lamp. With r_particleLighting 1, alpha blended particle stages (blend src SRC_ALPHA, dst
// ONE_MINUS_SRC_ALPHA, i.e. smoke, dust, steam) of .prt models, game smoke particles and
// "deform particle" surfaces are multiplied by the light arriving at the particle: an ambient
// floor plus the sum of up to 8 of the strongest scene lights that touch the surface bounds.
// Additive particles (fire, sparks, glows) are emissive and stay unlit. The light is evaluated per
// vertex (per particle center on the GPU path) in the light's projection space with an analytic
// falloff: radial for point / parallel / ambient lights, a cone times distance fade for projected
// lights. Light projection textures and shadows are not sampled (that would need per pixel work
// for every overlapping particle, which is exactly what makes particles expensive).
// It works with both the CPU and the GPU particle path; CPU generated particles are drawn with
// the same shader in "pass-through" mode.
//
// Costs (only when enabled)
// -------------------------
// * r_gpuParticles: CPU time for particle generation and vertex upload drops to a few uniforms
//   per surface. GPU vertex work grows: every quad of a stage is processed every frame, also
//   the ones that are not alive (they are moved outside the clip volume), and the aimed trail
//   mode evaluates the particle path up to three times per vertex. Memory: one static seed mesh
//   per particle entity (60 bytes per vertex, 4 vertices per quad) instead of the per-frame
//   vertex cache upload. Fragment cost is unchanged.
// * r_particleLighting: CPU work per lit surface is a loop over the visible lights. GPU work is
//   up to 8 light evaluations per vertex (no extra per pixel work).
// * With both cvars at 0 (the default) nothing is compiled, allocated or bound, and the original
//   CPU particle path and fixed function / soft particle rendering run unchanged.
//
// Provenance: written for this project (GPLv3, like the rest of the engine). The simulation
// follows the semantics of the GPL idParticleStage code in framework/DeclParticle.cpp; the soft
// particle fade reproduces the math of the existing soft particle program in draw_arb2.cpp
// (from The Dark Mod, GPL). The idea of simulating particles on the GPU and lighting them per
// vertex follows the publicly described id Tech 6 approach (Siggraph 2016 "The Devil is in the
// Details"); no code was taken from it.

#include "sys/platform.h"
#include "framework/DeclParticle.h"

#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer
#include "renderer/Model_local.h"

/*
=================================================================================

CVars

=================================================================================
*/

idCVar r_gpuParticles( "r_gpuParticles", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Simulate .prt particle systems in a vertex shader instead of generating every particle on the CPU each frame. 0 keeps the original CPU particle path" );
idCVar r_particleLighting( "r_particleLighting", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "Light alpha blended particles (smoke, dust, steam) with the scene lights instead of drawing them fully bright. 0 keeps the original unlit particles" );
idCVar r_particleLightingAmbient( "r_particleLightingAmbient", "0.15", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Minimum brightness of lit particles where no light reaches them (0 = black, 1 = original brightness)" );
idCVar r_particleLightingScale( "r_particleLightingScale", "1.0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "Multiplier for the light that reaches lit particles" );
idCVar r_particleLightingMaxLights( "r_particleLightingMaxLights", "8", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "Maximum number of lights per particle surface (the strongest ones are used)", 1, 8 );

/*
=================================================================================

GL entry points (GL 2.0 GLSL), loaded separately from qgl like the other new render modules,
so a driver without GLSL simply reports the feature as unsupported.

=================================================================================
*/

#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

#define PFX_GL_FRAGMENT_SHADER		0x8B30
#define PFX_GL_VERTEX_SHADER		0x8B31
#define PFX_GL_COMPILE_STATUS		0x8B81
#define PFX_GL_LINK_STATUS			0x8B82
#define PFX_GL_INFO_LOG_LENGTH		0x8B84

typedef GLuint	( APIENTRYP pfxCreateShader_t )( GLenum type );
typedef void	( APIENTRYP pfxDeleteShader_t )( GLuint shader );
typedef void	( APIENTRYP pfxShaderSource_t )( GLuint shader, GLsizei count, const char * const *strings, const GLint *lengths );
typedef void	( APIENTRYP pfxCompileShader_t )( GLuint shader );
typedef void	( APIENTRYP pfxGetShaderiv_t )( GLuint shader, GLenum pname, GLint *params );
typedef void	( APIENTRYP pfxGetShaderInfoLog_t )( GLuint shader, GLsizei maxLength, GLsizei *length, char *log );
typedef GLuint	( APIENTRYP pfxCreateProgram_t )( void );
typedef void	( APIENTRYP pfxDeleteProgram_t )( GLuint program );
typedef void	( APIENTRYP pfxAttachShader_t )( GLuint program, GLuint shader );
typedef void	( APIENTRYP pfxBindAttribLocation_t )( GLuint program, GLuint index, const char *name );
typedef void	( APIENTRYP pfxLinkProgram_t )( GLuint program );
typedef void	( APIENTRYP pfxGetProgramiv_t )( GLuint program, GLenum pname, GLint *params );
typedef void	( APIENTRYP pfxGetProgramInfoLog_t )( GLuint program, GLsizei maxLength, GLsizei *length, char *log );
typedef void	( APIENTRYP pfxUseProgram_t )( GLuint program );
typedef GLint	( APIENTRYP pfxGetUniformLocation_t )( GLuint program, const char *name );
typedef void	( APIENTRYP pfxUniform1i_t )( GLint location, GLint v0 );
typedef void	( APIENTRYP pfxUniform3fv_t )( GLint location, GLsizei count, const GLfloat *value );
typedef void	( APIENTRYP pfxUniform4fv_t )( GLint location, GLsizei count, const GLfloat *value );

static struct pfxGL_t {
	pfxCreateShader_t			CreateShader;
	pfxDeleteShader_t			DeleteShader;
	pfxShaderSource_t			ShaderSource;
	pfxCompileShader_t			CompileShader;
	pfxGetShaderiv_t			GetShaderiv;
	pfxGetShaderInfoLog_t		GetShaderInfoLog;
	pfxCreateProgram_t			CreateProgram;
	pfxDeleteProgram_t			DeleteProgram;
	pfxAttachShader_t			AttachShader;
	pfxBindAttribLocation_t		BindAttribLocation;
	pfxLinkProgram_t			LinkProgram;
	pfxGetProgramiv_t			GetProgramiv;
	pfxGetProgramInfoLog_t		GetProgramInfoLog;
	pfxUseProgram_t				UseProgram;
	pfxGetUniformLocation_t		GetUniformLocation;
	pfxUniform1i_t				Uniform1i;
	pfxUniform3fv_t				Uniform3fv;
	pfxUniform4fv_t				Uniform4fv;
} pfxgl;

/*
=================================================================================

Shared definitions

=================================================================================
*/

// Vertex attribute slots of the seed mesh. 9 and 10 are the same generic attributes the
// original renderer uses for the tangents, so the client state handling stays familiar.
static const int PFX_ATTRIB_RAND_B = 9;		// idDrawVert::tangents[0]
static const int PFX_ATTRIB_RAND_C = 10;	// idDrawVert::tangents[1]

static const int PFX_MAX_LIGHTS = 8;
static const int PFX_MAX_SEED_QUADS = 16384;
static const int PFX_MAX_TRAILS = 16;

// Per drawSurf data, allocated from frame memory by the front end and read by the back end.
typedef struct particleFxSurf_s {
	bool					gpu;			// tri is a seed mesh, simulate in the vertex shader
	bool					lit;			// lights[] are valid

	// GPU simulation constants
	const idParticleStage *	stage;
	float					time[4];		// stageCycle, ms into the stage cycle, cycleMsec, particleLife in ms
	float					spawn[4];		// totalParticles, spawnBunching, cycles (0 = endless), relative stop time
	float					seed[4];		// diversity, quads per animation half, unused, unused
	idVec4					color;			// resolved entity / stage color
	idVec3					viewLeft;		// view axes in entity space
	idVec3					viewUp;
	idVec3					viewForward;
	idVec3					gravity;		// gravity acceleration vector in entity space (already negated)

	// lighting
	int						numLights;
	idVec4					lightProject[PFX_MAX_LIGHTS][4];	// entity local light projection planes
	idVec4					lightColor[PFX_MAX_LIGHTS];			// rgb, w = 1 for box (point / parallel) lights, 0 for projected
} particleFxSurf_t;

/*
=================================================================================

GLSL sources

=================================================================================
*/

static const char *pfxVertexShader =
"#version 110\n"
"// Seed mesh layout (GPU mode):\n"
"//   gl_MultiTexCoord0.x = particle index, .y = quad * 4 + corner\n"
"//   gl_Normal, attrRandB, attrRandC = 9 uniform random numbers in [0,1) per particle\n"
"// Pass-through mode (CPU generated particles that are only lit) uses the regular vertex data.\n"
"attribute vec3 attrRandB;\n"
"attribute vec3 attrRandC;\n"
"\n"
"uniform vec4 u_mode;        // x = GPU simulation, y = lit\n"
"uniform vec4 u_texS;        // texture matrix row for s (s, t, 1)\n"
"uniform vec4 u_texT;        // texture matrix row for t\n"
"uniform vec4 u_time;        // stageCycle, ms into the stage cycle, cycleMsec, particleLife ms\n"
"uniform vec4 u_spawn;       // totalParticles, spawnBunching, cycles, relative stop time\n"
"uniform vec4 u_seed;        // diversity, quads per animation half\n"
"uniform vec4 u_types;       // distributionType, directionType, customPathType, orientation\n"
"uniform vec4 u_flags;       // randomDistribution, initialAngle, animationFrames, animationRate\n"
"uniform vec4 u_distParms;   // distributionParms\n"
"uniform vec4 u_dirParms;    // directionParms[0], speed from, speed to, particleLife (s)\n"
"uniform vec4 u_pathParms0;  // customPathParms[0..3]\n"
"uniform vec4 u_pathParms1;  // customPathParms[4..7]\n"
"uniform vec4 u_offset;      // offset.xyz\n"
"uniform vec4 u_gravity;     // gravity vector xyz\n"
"uniform vec4 u_size;        // size from, size to, aspect from, aspect to\n"
"uniform vec4 u_rot;         // rotationSpeed from, rotationSpeed to, numTrails, trailTime\n"
"uniform vec4 u_color;       // particle color\n"
"uniform vec4 u_fadeColor;   // fade color\n"
"uniform vec4 u_fade;        // fadeInFraction, fadeOutFraction, fadeIndexFraction\n"
"uniform vec3 u_viewLeft;\n"
"uniform vec3 u_viewUp;\n"
"uniform vec3 u_viewForward;\n"
"uniform vec4 u_lightProject[32];  // 8 lights x 4 planes (s, t, q, falloff)\n"
"uniform vec4 u_lightColor[8];     // rgb, w = 1 box light, 0 projected light\n"
"uniform vec4 u_lightParms;        // ambient, scale\n"
"\n"
"varying vec4 v_color;\n"
"varying vec2 v_texCoord;\n"
"varying vec3 v_light;\n"
"\n"
"const float PI = 3.14159265;\n"
"const float TWO_PI = 6.2831853;\n"
"\n"
"vec3 g_randA;\n"
"vec3 g_randB;\n"
"vec3 g_randC;\n"
"\n"
"float CRand( float r ) { return r * 2.0 - 1.0; }\n"
"\n"
"// idParticleStage::ParticleOrigin\n"
"vec3 ParticleOrigin( float age, float frac ) {\n"
"	vec3 origin;\n"
"	if ( u_types.z < 0.5 ) {\n"
"		// standard path: initial distribution\n"
"		float randomDist = u_flags.x;\n"
"		if ( u_types.x < 0.5 ) {\n"
"			// PDIST_RECT\n"
"			origin = ( randomDist > 0.5 ) ? vec3( CRand( g_randA.x ), CRand( g_randA.y ), CRand( g_randA.z ) ) : vec3( 1.0 );\n"
"			origin *= u_distParms.xyz;\n"
"		} else if ( u_types.x < 1.5 ) {\n"
"			// PDIST_CYLINDER\n"
"			float angle = ( ( randomDist > 0.5 ) ? CRand( g_randA.x ) : 1.0 ) * TWO_PI;\n"
"			origin = vec3( sin( angle ), cos( angle ), ( randomDist > 0.5 ) ? CRand( g_randA.y ) : 1.0 );\n"
"			float ring = u_distParms.w;\n"
"			float radiusSqr = dot( origin.xy, origin.xy );\n"
"			if ( ring > 0.0 && radiusSqr < ring * ring ) {\n"
"				float f = sqrt( radiusSqr ) / ring;\n"
"				origin.xy *= ( ring + f * ( 1.0 - ring ) ) / max( f, 0.0001 );\n"
"			}\n"
"			origin *= u_distParms.xyz;\n"
"		} else {\n"
"			// PDIST_SPHERE: uniform point in the unit ball\n"
"			float radiusSqr;\n"
"			if ( randomDist > 0.5 ) {\n"
"				float z = CRand( g_randA.x );\n"
"				float phi = g_randA.y * TWO_PI;\n"
"				float r = pow( max( g_randA.z, 0.000001 ), 1.0 / 3.0 );\n"
"				float xy = sqrt( max( 1.0 - z * z, 0.0 ) );\n"
"				origin = r * vec3( xy * cos( phi ), xy * sin( phi ), z );\n"
"				radiusSqr = r * r;\n"
"			} else {\n"
"				origin = vec3( 1.0 );\n"
"				radiusSqr = 3.0;\n"
"			}\n"
"			float ring = u_distParms.w;\n"
"			if ( ring > 0.0 && radiusSqr < ring * ring ) {\n"
"				float f = sqrt( radiusSqr ) / ring;\n"
"				origin *= ( ring + f * ( 1.0 - ring ) ) / max( f, 0.0001 );\n"
"			}\n"
"			origin *= u_distParms.xyz;\n"
"		}\n"
"\n"
"		origin += u_offset.xyz;\n"
"\n"
"		// direction\n"
"		vec3 dir;\n"
"		if ( u_types.y < 0.5 ) {\n"
"			// PDIR_CONE\n"
"			float angle1 = CRand( g_randB.x ) * u_dirParms.x * ( PI / 180.0 );\n"
"			float angle2 = CRand( g_randB.y ) * PI;\n"
"			dir = vec3( sin( angle1 ) * cos( angle2 ), sin( angle1 ) * sin( angle2 ), cos( angle1 ) );\n"
"		} else {\n"
"			// PDIR_OUTWARD\n"
"			float len = length( origin );\n"
"			dir = ( len > 0.0 ) ? origin / len : vec3( 0.0 );\n"
"			dir.z += u_dirParms.x;\n"
"		}\n"
"\n"
"		// idParticleParm::Integrate of the speed\n"
"		float iSpeed = ( u_dirParms.y + frac * ( u_dirParms.z - u_dirParms.y ) * 0.5 ) * frac;\n"
"		origin += dir * iSpeed * u_dirParms.w;\n"
"	} else {\n"
"		// custom paths replace the distribution and the velocity\n"
"		if ( u_types.z < 1.5 ) {\n"
"			// PPATH_HELIX ( sizeX sizeY sizeZ radialSpeed axialSpeed )\n"
"			float speed1 = CRand( g_randA.x );\n"
"			float speed2 = CRand( g_randA.y );\n"
"			float angle1 = g_randA.z * TWO_PI + u_pathParms0.w * speed1 * age;\n"
"			origin.x = cos( angle1 ) * u_pathParms0.x;\n"
"			origin.y = sin( angle1 ) * u_pathParms0.y;\n"
"			origin.z = g_randB.x * u_pathParms0.z + u_pathParms1.x * speed2 * age;\n"
"		} else if ( u_types.z < 2.5 ) {\n"
"			// PPATH_FLIES ( radialSpeed axialSpeed size )\n"
"			float speed1 = clamp( CRand( g_randA.x ), 0.4, 1.0 );\n"
"			float angle1 = g_randA.z * TWO_PI + u_pathParms0.x * speed1 * age;\n"
"			float angle2 = g_randB.x * TWO_PI + u_pathParms0.y * speed1 * age;\n"
"			origin = vec3( cos( angle1 ) * cos( angle2 ), sin( angle1 ) * cos( angle2 ), -sin( angle2 ) ) * u_pathParms0.z;\n"
"		} else if ( u_types.z < 3.5 ) {\n"
"			// PPATH_ORBIT ( radius speed axis ), z follows idVec3::ProjectSelfOntoSphere\n"
"			float radius = u_pathParms0.x;\n"
"			float angle1 = g_randA.x * TWO_PI + u_pathParms0.y * age;\n"
"			origin = vec3( cos( angle1 ) * radius, sin( angle1 ) * radius, 0.0 );\n"
"			float rsqr = radius * radius;\n"
"			float len = length( origin );\n"
"			origin.z = ( len < rsqr * 0.5 ) ? sqrt( max( rsqr - len, 0.0 ) ) : rsqr / max( 2.0 * sqrt( len ), 0.0001 );\n"
"		} else {\n"
"			// PPATH_DRIP ( speed )\n"
"			origin = vec3( 0.0, 0.0, -( age * u_pathParms0.x ) );\n"
"		}\n"
"		origin += u_offset.xyz;\n"
"	}\n"
"\n"
"	// gravity, the vector already accounts for worldGravity\n"
"	origin += u_gravity.xyz * ( age * age );\n"
"	return origin;\n"
"}\n"
"\n"
"// left vector of an aimed (trail) segment\n"
"vec3 AimedLeft( vec3 newer, vec3 older, float psize ) {\n"
"	vec3 up = newer - older;\n"
"	up -= dot( up, u_viewForward ) * u_viewForward;\n"
"	float len = length( up );\n"
"	up = ( len > 0.0 ) ? up / len : vec3( 0.0 );\n"
"	return cross( up, u_viewForward ) * psize;\n"
"}\n"
"\n"
"vec3 EvaluateLight( vec3 pos ) {\n"
"	vec3 light = vec3( 0.0 );\n"
"	vec4 p = vec4( pos, 1.0 );\n"
"	for ( int i = 0; i < 8; i++ ) {\n"
"		float s = dot( p, u_lightProject[i * 4 + 0] );\n"
"		float t = dot( p, u_lightProject[i * 4 + 1] );\n"
"		float q = dot( p, u_lightProject[i * 4 + 2] );\n"
"		float f = dot( p, u_lightProject[i * 4 + 3] );\n"
"		float inFront = step( 0.0001, q );\n"
"		vec2 st = vec2( s, t ) / max( q, 0.0001 );\n"
"		float att;\n"
"		if ( u_lightColor[i].w > 0.5 ) {\n"
"			// point, parallel and ambient lights: radial falloff inside the light box\n"
"			att = clamp( 1.0 - length( vec3( st, f ) * 2.0 - 1.0 ), 0.0, 1.0 );\n"
"		} else {\n"
"			// projected lights: cone falloff times a fade towards the end of the frustum\n"
"			float cone = clamp( 1.0 - length( st * 2.0 - 1.0 ), 0.0, 1.0 );\n"
"			float inRange = step( 0.0, f ) * step( f, 1.0 );\n"
"			att = cone * inRange * clamp( 1.0 - f, 0.0, 1.0 );\n"
"		}\n"
"		light += u_lightColor[i].rgb * ( att * inFront );\n"
"	}\n"
"	return vec3( u_lightParms.x ) + light * u_lightParms.y;\n"
"}\n"
"\n"
"void main() {\n"
"	vec3 position;\n"
"	vec3 lightPoint;\n"
"	vec4 color;\n"
"	vec2 st;\n"
"\n"
"	if ( u_mode.x < 0.5 ) {\n"
"		// pass-through: CPU generated particle\n"
"		position = gl_Vertex.xyz;\n"
"		lightPoint = position;\n"
"		color = gl_Color;\n"
"		st = gl_MultiTexCoord0.xy;\n"
"	} else {\n"
"		float index = gl_MultiTexCoord0.x;\n"
"		float code = gl_MultiTexCoord0.y;\n"
"		float quad = floor( code * 0.25 + 0.01 );\n"
"		float corner = code - quad * 4.0;\n"
"\n"
"		float totalParticles = u_spawn.x;\n"
"		float cycleMsec = u_time.z;\n"
"		float lifeMsec = u_time.w;\n"
"\n"
"		// spawn timing, see idRenderModelPrt::InstantiateDynamicModel\n"
"		float bunchOffset = floor( lifeMsec * u_spawn.y * index / totalParticles );\n"
"		float t = u_time.y - bunchOffset;\n"
"		float k = floor( t / cycleMsec );\n"
"		float particleCycle = u_time.x + k;\n"
"		float inCycleTime = t - k * cycleMsec;\n"
"		float frac = inCycleTime / lifeMsec;\n"
"\n"
"		bool alive = particleCycle >= 0.0;\n"
"		alive = alive && !( u_spawn.z > 0.0 && particleCycle >= u_spawn.z );\n"
"		alive = alive && !( inCycleTime <= -u_spawn.w );	// stop time\n"
"		alive = alive && frac >= 0.0 && frac <= 1.0;\n"
"\n"
"		// per particle random numbers, shifted per cycle and per entity diversity\n"
"		float cyc = mod( particleCycle, 4096.0 );\n"
"		g_randA = fract( gl_Normal + fract( cyc * vec3( 0.6180340, 0.7548777, 0.5698403 ) + u_seed.x * vec3( 0.4142136, 0.7320508, 0.2360680 ) ) );\n"
"		g_randB = fract( attrRandB + fract( cyc * vec3( 0.3247180, 0.4655712, 0.8392868 ) + u_seed.x * vec3( 0.6457513, 0.1622777, 0.3166248 ) ) );\n"
"		g_randC = fract( attrRandC + fract( cyc * vec3( 0.2055694, 0.9128710, 0.4494897 ) + u_seed.x * vec3( 0.8284271, 0.5825757, 0.3851648 ) ) );\n"
"\n"
"		float age = frac * u_dirParms.w;\n"
"\n"
"		// idParticleStage::ParticleColors\n"
"		float fadeFraction = 1.0;\n"
"		if ( frac < u_fade.x ) {\n"
"			fadeFraction *= frac / u_fade.x;\n"
"		}\n"
"		if ( 1.0 - frac < u_fade.y ) {\n"
"			fadeFraction *= ( 1.0 - frac ) / u_fade.y;\n"
"		}\n"
"		if ( u_fade.z > 0.0 ) {\n"
"			float indexFrac = ( totalParticles - index ) / totalParticles;\n"
"			if ( indexFrac < u_fade.z ) {\n"
"				fadeFraction *= indexFrac / u_fade.z;\n"
"			}\n"
"		}\n"
"		color = clamp( u_color * fadeFraction + u_fadeColor * ( 1.0 - fadeFraction ), 0.0, 1.0 );\n"
"		// completely faded out particles are killed, like the byte color test of the CPU path\n"
"		alive = alive && any( greaterThanEqual( color * 255.0, vec4( 0.5 ) ) );\n"
"\n"
"		// strip animation (idParticleStage::ParticleTexCoords and the cross fade in CreateParticle)\n"
"		float quadsPerHalf = u_seed.y;\n"
"		float animHalf = ( quad >= quadsPerHalf ) ? 1.0 : 0.0;\n"
"		float segment = quad - animHalf * quadsPerHalf;\n"
"		float sBase = 0.0;\n"
"		float sWidth = 1.0;\n"
"		if ( u_flags.z > 1.5 ) {\n"
"			sWidth = 1.0 / u_flags.z;\n"
"			float floatFrame = ( u_flags.w != 0.0 ) ? age * u_flags.w : frac * u_flags.z;\n"
"			float intFrame = floor( floatFrame );\n"
"			float animFrac = floatFrame - intFrame;\n"
"			sBase = sWidth * ( intFrame + animHalf );\n"
"			color *= ( animHalf > 0.5 ) ? animFrac : 1.0 - animFrac;\n"
"		}\n"
"		float right = ( corner == 1.0 || corner == 3.0 ) ? 1.0 : 0.0;\n"
"		float bottom = ( corner >= 2.0 ) ? 1.0 : 0.0;\n"
"\n"
"		// idParticleStage::ParticleVerts\n"
"		float psize = u_size.x + frac * ( u_size.y - u_size.x );\n"
"		float paspect = u_size.z + frac * ( u_size.w - u_size.z );\n"
"		vec3 origin = ParticleOrigin( age, frac );\n"
"		lightPoint = origin;\n"
"\n"
"		if ( u_types.w > 0.5 && u_types.w < 1.5 ) {\n"
"			// POR_AIMED: a strip of trail segments along the recent path\n"
"			float numTrails = u_rot.z;\n"
"			float trailTime = ( u_rot.w == 0.0 ) ? 0.5 : u_rot.w;\n"
"			float dt = trailTime / ( numTrails + 1.0 );\n"
"			float i = segment;\n"
"			float ageNew = age - i * dt;\n"
"			float ageOld = age - ( i + 1.0 ) * dt;\n"
"			vec3 newer = ( i < 0.5 ) ? origin : ParticleOrigin( ageNew, ageNew / u_dirParms.w );\n"
"			vec3 older = ParticleOrigin( ageOld, ageOld / u_dirParms.w );\n"
"			vec3 left = AimedLeft( newer, older, psize );\n"
"			vec3 leftTop = left;\n"
"			if ( i > 0.5 ) {\n"
"				float agePrev = age - ( i - 1.0 ) * dt;\n"
"				vec3 previous = ( i < 1.5 ) ? origin : ParticleOrigin( agePrev, agePrev / u_dirParms.w );\n"
"				leftTop = AimedLeft( previous, newer, psize );\n"
"			}\n"
"			float side = right * 2.0 - 1.0;\n"
"			position = ( bottom > 0.5 ) ? older + left * side : newer + leftTop * side;\n"
"			float h = 1.0 / ( 1.0 + numTrails );\n"
"			st = vec2( sBase + right * sWidth, ( i + bottom ) * h );\n"
"		} else {\n"
"			float angle = ( u_flags.y != 0.0 ) ? u_flags.y : 360.0 * g_randB.z;\n"
"			float angleMove = ( u_rot.x + frac * ( u_rot.y - u_rot.x ) * 0.5 ) * frac * u_dirParms.w;\n"
"			// half of the particles rotate each way\n"
"			angle += ( mod( index, 2.0 ) > 0.5 ) ? angleMove : -angleMove;\n"
"			angle *= PI / 180.0;\n"
"			float c = cos( angle );\n"
"			float s = sin( angle );\n"
"			vec3 left;\n"
"			vec3 up;\n"
"			if ( u_types.w > 3.5 ) {\n"
"				// POR_Z\n"
"				left = vec3( s, c, 0.0 );\n"
"				up = vec3( c, -s, 0.0 );\n"
"			} else if ( u_types.w > 2.5 ) {\n"
"				// POR_Y\n"
"				left = vec3( c, 0.0, s );\n"
"				up = vec3( -s, 0.0, c );\n"
"			} else if ( u_types.w > 1.5 ) {\n"
"				// POR_X\n"
"				left = vec3( 0.0, c, s );\n"
"				up = vec3( 0.0, -s, c );\n"
"			} else {\n"
"				// POR_VIEW\n"
"				left = u_viewLeft * c + u_viewUp * s;\n"
"				up = u_viewUp * c - u_viewLeft * s;\n"
"			}\n"
"			left *= psize;\n"
"			up *= psize * paspect;\n"
"			position = origin + left * ( right * 2.0 - 1.0 ) + up * ( 1.0 - bottom * 2.0 );\n"
"			st = vec2( sBase + right * sWidth, bottom );\n"
"		}\n"
"\n"
"		if ( !alive ) {\n"
"			// outside the clip volume, the whole quad is discarded by clipping\n"
"			gl_Position = vec4( 0.0, 0.0, -2.0, 1.0 );\n"
"			v_color = vec4( 0.0 );\n"
"			v_texCoord = vec2( 0.0 );\n"
"			v_light = vec3( 0.0 );\n"
"			return;\n"
"		}\n"
"	}\n"
"\n"
"	gl_Position = gl_ModelViewProjectionMatrix * vec4( position, 1.0 );\n"
"	v_color = color;\n"
"	vec3 stq = vec3( st, 1.0 );\n"
"	v_texCoord = vec2( dot( stq, u_texS.xyz ), dot( stq, u_texT.xyz ) );\n"
"	v_light = ( u_mode.y > 0.5 ) ? EvaluateLight( lightPoint ) : vec3( 1.0 );\n"
"}\n";

static const char *pfxFragmentShader =
"#version 110\n"
"uniform sampler2D u_image;\n"
"uniform sampler2D u_depth;\n"
"uniform vec4 u_stageColor;\n"
"uniform vec4 u_fragMode;    // x: 0 = ignore vertex color, 1 = modulate, 2 = inverse modulate; y: soft particle\n"
"uniform vec4 u_softParms;   // radius, 1 / fade range, 1 / radius\n"
"uniform vec4 u_softMask;    // channels that are not faded\n"
"uniform vec4 u_depthScale;  // 1 / depth image size\n"
"\n"
"varying vec4 v_color;\n"
"varying vec2 v_texCoord;\n"
"varying vec3 v_light;\n"
"\n"
"void main() {\n"
"	vec4 color;\n"
"	if ( u_fragMode.x < 0.5 ) {\n"
"		color = u_stageColor;\n"
"	} else if ( u_fragMode.x < 1.5 ) {\n"
"		color = v_color * u_stageColor;\n"
"	} else {\n"
"		color = vec4( 1.0 - v_color.rgb, v_color.a ) * u_stageColor;\n"
"	}\n"
"	vec4 result = texture2D( u_image, v_texCoord ) * color;\n"
"\n"
"	if ( u_fragMode.y > 0.5 ) {\n"
"		// soft particles: same math as the soft particle ARB program (Doom 3 projection constants)\n"
"		float sceneZ = min( texture2D( u_depth, gl_FragCoord.xy * u_depthScale.xy ).r, 0.9994 );\n"
"		float sceneDepth = 1.0 / ( sceneZ * 0.33333333 - 0.33316667 );\n"
"		float particleDepth = 1.0 / ( gl_FragCoord.z * 0.33333333 - 0.33316667 );\n"
"		float fade = clamp( ( particleDepth - sceneDepth + u_softParms.x ) * u_softParms.y, 0.0, 1.0 );\n"
"		float nearFade = clamp( particleDepth * -u_softParms.z, 0.0, 1.0 );\n"
"		result *= clamp( vec4( fade * nearFade ) + u_softMask, 0.0, 1.0 );\n"
"	}\n"
"\n"
"	result.rgb *= v_light;\n"
"	gl_FragColor = result;\n"
"}\n";

/*
=================================================================================

Program management

=================================================================================
*/

enum {
	PFXU_MODE,
	PFXU_TEXS,
	PFXU_TEXT,
	PFXU_TIME,
	PFXU_SPAWN,
	PFXU_SEED,
	PFXU_TYPES,
	PFXU_FLAGS,
	PFXU_DISTPARMS,
	PFXU_DIRPARMS,
	PFXU_PATHPARMS0,
	PFXU_PATHPARMS1,
	PFXU_OFFSET,
	PFXU_GRAVITY,
	PFXU_SIZE,
	PFXU_ROT,
	PFXU_COLOR,
	PFXU_FADECOLOR,
	PFXU_FADE,
	PFXU_VIEWLEFT,
	PFXU_VIEWUP,
	PFXU_VIEWFORWARD,
	PFXU_LIGHTPROJECT,
	PFXU_LIGHTCOLOR,
	PFXU_LIGHTPARMS,
	PFXU_STAGECOLOR,
	PFXU_FRAGMODE,
	PFXU_SOFTPARMS,
	PFXU_SOFTMASK,
	PFXU_DEPTHSCALE,
	PFXU_IMAGE,
	PFXU_DEPTH,
	PFXU_COUNT
};

static const char *pfxUniformNames[PFXU_COUNT] = {
	"u_mode", "u_texS", "u_texT", "u_time", "u_spawn", "u_seed", "u_types", "u_flags",
	"u_distParms", "u_dirParms", "u_pathParms0", "u_pathParms1", "u_offset", "u_gravity",
	"u_size", "u_rot", "u_color", "u_fadeColor", "u_fade", "u_viewLeft", "u_viewUp",
	"u_viewForward", "u_lightProject", "u_lightColor", "u_lightParms", "u_stageColor",
	"u_fragMode", "u_softParms", "u_softMask", "u_depthScale", "u_image", "u_depth"
};

static struct pfxState_t {
	bool		initAttempted;	// entry points looked up and program compiled (or failed)
	bool		ready;			// program usable
	bool		warned;
	GLuint		program;
	GLint		uniforms[PFXU_COUNT];
} pfx;

static void *PFX_GetProc( const char *name ) {
	return (void *)GLimp_ExtensionPointer( name );
}

#define PFX_LOAD( member, name ) \
	pfxgl.member = ( pfx##member##_t )PFX_GetProc( name ); \
	if ( !pfxgl.member ) { missing = name; }

static bool PFX_LoadEntryPoints( void ) {
	const char *missing = NULL;

	memset( &pfxgl, 0, sizeof( pfxgl ) );

	PFX_LOAD( CreateShader, "glCreateShader" );
	PFX_LOAD( DeleteShader, "glDeleteShader" );
	PFX_LOAD( ShaderSource, "glShaderSource" );
	PFX_LOAD( CompileShader, "glCompileShader" );
	PFX_LOAD( GetShaderiv, "glGetShaderiv" );
	PFX_LOAD( GetShaderInfoLog, "glGetShaderInfoLog" );
	PFX_LOAD( CreateProgram, "glCreateProgram" );
	PFX_LOAD( DeleteProgram, "glDeleteProgram" );
	PFX_LOAD( AttachShader, "glAttachShader" );
	PFX_LOAD( BindAttribLocation, "glBindAttribLocation" );
	PFX_LOAD( LinkProgram, "glLinkProgram" );
	PFX_LOAD( GetProgramiv, "glGetProgramiv" );
	PFX_LOAD( GetProgramInfoLog, "glGetProgramInfoLog" );
	PFX_LOAD( UseProgram, "glUseProgram" );
	PFX_LOAD( GetUniformLocation, "glGetUniformLocation" );
	PFX_LOAD( Uniform1i, "glUniform1i" );
	PFX_LOAD( Uniform3fv, "glUniform3fv" );
	PFX_LOAD( Uniform4fv, "glUniform4fv" );

	if ( missing ) {
		common->Printf( "GPU particles / particle lighting: missing GL entry point %s, feature disabled\n", missing );
		return false;
	}
	return true;
}

static GLuint PFX_CompileShader( GLenum type, const char *source ) {
	GLuint shader = pfxgl.CreateShader( type );
	pfxgl.ShaderSource( shader, 1, &source, NULL );
	pfxgl.CompileShader( shader );

	GLint status = 0;
	pfxgl.GetShaderiv( shader, PFX_GL_COMPILE_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		pfxgl.GetShaderInfoLog( shader, sizeof( log ), NULL, log );
		common->Printf( "GPU particles: %s shader compile failed:\n%s\n", type == PFX_GL_VERTEX_SHADER ? "vertex" : "fragment", log );
		pfxgl.DeleteShader( shader );
		return 0;
	}
	return shader;
}

static bool PFX_CreateProgram( void ) {
	GLuint vs = PFX_CompileShader( PFX_GL_VERTEX_SHADER, pfxVertexShader );
	GLuint fs = PFX_CompileShader( PFX_GL_FRAGMENT_SHADER, pfxFragmentShader );
	if ( !vs || !fs ) {
		if ( vs ) {
			pfxgl.DeleteShader( vs );
		}
		if ( fs ) {
			pfxgl.DeleteShader( fs );
		}
		return false;
	}

	GLuint prog = pfxgl.CreateProgram();
	pfxgl.AttachShader( prog, vs );
	pfxgl.AttachShader( prog, fs );
	// bind the random number attributes to the tangent slots of idDrawVert
	pfxgl.BindAttribLocation( prog, PFX_ATTRIB_RAND_B, "attrRandB" );
	pfxgl.BindAttribLocation( prog, PFX_ATTRIB_RAND_C, "attrRandC" );
	pfxgl.LinkProgram( prog );
	// the program keeps the shaders alive while they are attached
	pfxgl.DeleteShader( vs );
	pfxgl.DeleteShader( fs );

	GLint status = 0;
	pfxgl.GetProgramiv( prog, PFX_GL_LINK_STATUS, &status );
	if ( !status ) {
		char log[4096];
		log[0] = '\0';
		pfxgl.GetProgramInfoLog( prog, sizeof( log ), NULL, log );
		common->Printf( "GPU particles: program link failed:\n%s\n", log );
		pfxgl.DeleteProgram( prog );
		return false;
	}

	pfx.program = prog;
	for ( int i = 0; i < PFXU_COUNT; i++ ) {
		pfx.uniforms[i] = pfxgl.GetUniformLocation( prog, pfxUniformNames[i] );
	}
	// arrays may be reported under their first element
	if ( pfx.uniforms[PFXU_LIGHTPROJECT] < 0 ) {
		pfx.uniforms[PFXU_LIGHTPROJECT] = pfxgl.GetUniformLocation( prog, "u_lightProject[0]" );
	}
	if ( pfx.uniforms[PFXU_LIGHTCOLOR] < 0 ) {
		pfx.uniforms[PFXU_LIGHTCOLOR] = pfxgl.GetUniformLocation( prog, "u_lightColor[0]" );
	}

	pfxgl.UseProgram( prog );
	if ( pfx.uniforms[PFXU_IMAGE] >= 0 ) {
		pfxgl.Uniform1i( pfx.uniforms[PFXU_IMAGE], 0 );
	}
	if ( pfx.uniforms[PFXU_DEPTH] >= 0 ) {
		pfxgl.Uniform1i( pfx.uniforms[PFXU_DEPTH], 1 );
	}
	pfxgl.UseProgram( 0 );
	return true;
}

/*
==================
R_ParticleFX_InitGL

Called for every new GL context. Nothing is compiled here, the program is created on first use
so that the default (disabled) configuration costs nothing.
==================
*/
void R_ParticleFX_InitGL( void ) {
	memset( &pfx, 0, sizeof( pfx ) );
}

/*
==================
R_ParticleFX_ShutdownGL

Called while the context still exists, before it is destroyed.
==================
*/
void R_ParticleFX_ShutdownGL( void ) {
	if ( pfx.program && pfxgl.DeleteProgram ) {
		pfxgl.DeleteProgram( pfx.program );
	}
	memset( &pfx, 0, sizeof( pfx ) );
}

/*
==================
PFX_EnsureProgram

The renderer runs the front end and the back end on the thread that owns the GL context,
so the program can be created lazily from either side.
==================
*/
static bool PFX_EnsureProgram( void ) {
	if ( pfx.initAttempted ) {
		return pfx.ready;
	}
	pfx.initAttempted = true;

	if ( !glConfig.isInitialized || tr.backEndRenderer != BE_ARB2 ) {
		// retry later, the renderer may not be fully set up yet
		pfx.initAttempted = false;
		return false;
	}
	if ( !PFX_LoadEntryPoints() ) {
		return false;
	}
	if ( !PFX_CreateProgram() ) {
		common->Printf( "GPU particles / particle lighting: shader setup failed, feature disabled\n" );
		return false;
	}
	pfx.ready = true;
	common->Printf( "GPU particles / particle lighting: GLSL program ready\n" );
	return true;
}

/*
=================================================================================

Eligibility

=================================================================================
*/

/*
==================
PFX_StageDrawable

Can the shader below reproduce this material stage? Only plain textured stages qualify:
programs, texgens (screen, reflect, sky, glass warp) and cube maps keep their original path.
==================
*/
static bool PFX_StageDrawable( const shaderStage_t *pStage ) {
	if ( pStage->newStage ) {
		return false;
	}
	if ( pStage->texture.texgen != TG_EXPLICIT ) {
		return false;
	}
	if ( pStage->texture.image && pStage->texture.image->type == TT_CUBIC ) {
		return false;
	}
	return true;
}

/*
==================
PFX_StageWantsLight

Alpha blended stages are lit, additive / modulating ones are emissive or filters and stay unlit.
==================
*/
static bool PFX_StageWantsLight( const shaderStage_t *pStage ) {
	return ( pStage->drawStateBits & GLS_DSTBLEND_BITS ) == GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
}

/*
==================
R_ParticleFX_MaterialGpuEligible

Materials drawn from a GPU seed mesh must never be used by a pass that reads the vertex
positions: no depth fill (translucent), no light interactions, no shadows, no deforms.
==================
*/
bool R_ParticleFX_MaterialGpuEligible( const idMaterial *shader ) {
	if ( shader == NULL ) {
		return false;
	}
	if ( shader->Coverage() != MC_TRANSLUCENT || shader->ReceivesLighting() || shader->SurfaceCastsShadow() ) {
		return false;
	}
	if ( shader->Deform() != DFRM_NONE || shader->IsPortalSky() || shader->GetSort() >= SS_POST_PROCESS ) {
		return false;
	}
	if ( shader->Texgen() != TG_EXPLICIT ) {
		return false;
	}
	for ( int i = 0; i < shader->GetNumStages(); i++ ) {
		const shaderStage_t *pStage = shader->GetStage( i );
		if ( pStage->lighting != SL_AMBIENT ) {
			return false;
		}
		if ( !PFX_StageDrawable( pStage ) ) {
			return false;
		}
	}
	return true;
}

/*
==================
R_ParticleFX_GpuParticlesActive
==================
*/
bool R_ParticleFX_GpuParticlesActive( void ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_gpuParticles.GetBool() ) {
		return false;
	}
	if ( !PFX_EnsureProgram() ) {
		if ( !pfx.warned && pfx.initAttempted ) {
			pfx.warned = true;
			common->Printf( "r_gpuParticles: not supported by this renderer / driver, using CPU particles\n" );
		}
		return false;
	}
	return true;
}

/*
==================
R_ParticleFX_StageUsesGpu
==================
*/
bool R_ParticleFX_StageUsesGpu( const idParticleStage *stage ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( stage == NULL || stage->material == NULL ) {
		return false;
	}
	if ( stage->totalParticles <= 0 || stage->cycleMsec <= 0 || stage->particleLife <= 0.0f ) {
		return false;
	}
	// tables are evaluated by idDeclTable on the CPU, and the CPU path can not integrate them either
	if ( stage->size.table || stage->aspect.table || stage->speed.table || stage->rotationSpeed.table ) {
		return false;
	}
	if ( stage->distributionType < PDIST_RECT || stage->distributionType > PDIST_SPHERE ) {
		return false;
	}
	if ( stage->directionType < PDIR_CONE || stage->directionType > PDIR_OUTWARD ) {
		return false;
	}
	if ( stage->customPathType < PPATH_STANDARD || stage->customPathType > PPATH_DRIP ) {
		return false;
	}
	if ( stage->orientation < POR_VIEW || stage->orientation > POR_Z ) {
		return false;
	}
	if ( stage->orientation == POR_AIMED && idMath::Ftoi( stage->orientationParms[0] ) > PFX_MAX_TRAILS ) {
		return false;
	}
	if ( stage->totalParticles * stage->NumQuadsPerParticle() > PFX_MAX_SEED_QUADS ) {
		return false;
	}
	return R_ParticleFX_MaterialGpuEligible( stage->material );
}

/*
==================
R_ParticleFX_CreateSeedGeometry

Builds the static mesh of a GPU particle stage. Vertex layout:
  xyz         = 0 (all triangles are degenerate for anything that reads positions, e.g. traces)
  st          = particle index, quad * 4 + corner
  normal      = random numbers 0..2
  tangents[0] = random numbers 3..5
  tangents[1] = random numbers 6..8
Corner order and index order match the CPU path (0 1 / 2 3).
==================
*/
srfTriangles_t *R_ParticleFX_CreateSeedGeometry( const idParticleStage *stage, int stageNum ) {
	const int quadsPerParticle = stage->NumQuadsPerParticle();
	const int numQuads = stage->totalParticles * quadsPerParticle;

	srfTriangles_t *tri = R_AllocStaticTriSurf();
	R_AllocStaticTriSurfVerts( tri, 4 * numQuads );
	R_AllocStaticTriSurfIndexes( tri, 6 * numQuads );

	// a fixed seed per stage, so different stages of one system do not move in lockstep
	idRandom random( 0x5EED + stageNum * 7919 );

	idDrawVert *v = tri->verts;
	for ( int index = 0; index < stage->totalParticles; index++ ) {
		float r[9];
		for ( int i = 0; i < 9; i++ ) {
			r[i] = random.RandomFloat();
			if ( r[i] >= 1.0f ) {
				r[i] = 0.0f;
			}
		}
		for ( int quad = 0; quad < quadsPerParticle; quad++ ) {
			for ( int corner = 0; corner < 4; corner++, v++ ) {
				v->Clear();
				v->st[0] = (float)index;
				v->st[1] = (float)( quad * 4 + corner );
				v->normal.Set( r[0], r[1], r[2] );
				v->tangents[0].Set( r[3], r[4], r[5] );
				v->tangents[1].Set( r[6], r[7], r[8] );
			}
		}
	}

	glIndex_t *indexes = tri->indexes;
	for ( int i = 0; i < 4 * numQuads; i += 4 ) {
		*indexes++ = i;
		*indexes++ = i + 2;
		*indexes++ = i + 3;
		*indexes++ = i;
		*indexes++ = i + 3;
		*indexes++ = i + 1;
	}

	tri->numVerts = 4 * numQuads;
	tri->numIndexes = 6 * numQuads;
	tri->bounds = stage->bounds;
	// normals and tangents carry random numbers, they must never be derived
	tri->tangentsCalculated = true;
	tri->facePlanesCalculated = false;
	return tri;
}

/*
=================================================================================

Front end

=================================================================================
*/

/*
==================
PFX_LightColor

Sum of the enabled stage colors of a light shader, as used by the interaction passes.
==================
*/
static idVec3 PFX_LightColor( const viewLight_t *vLight ) {
	idVec3 color( 0.0f, 0.0f, 0.0f );
	const idMaterial *lightShader = vLight->lightShader;
	const float *regs = vLight->shaderRegisters;
	if ( lightShader == NULL || regs == NULL ) {
		return color;
	}
	for ( int i = 0; i < lightShader->GetNumStages(); i++ ) {
		const shaderStage_t *stage = lightShader->GetStage( i );
		if ( !regs[ stage->conditionRegister ] ) {
			continue;
		}
		color[0] += regs[ stage->color.registers[0] ];
		color[1] += regs[ stage->color.registers[1] ];
		color[2] += regs[ stage->color.registers[2] ];
	}
	return color;
}

/*
==================
PFX_GatherLights

Picks the strongest lights touching the surface bounds (strength = brightness times the falloff
at the bounds center) and stores their projection planes in entity space.
==================
*/
static void PFX_GatherLights( particleFxSurf_t *pfxSurf, const viewEntity_t *vEntity, const idBounds &localBounds, const idMaterial *shader ) {
	const renderEntity_t *ent = &vEntity->entityDef->parms;
	idBounds worldBounds;
	worldBounds.FromTransformedBounds( localBounds, ent->origin, ent->axis );
	const idVec3 center = worldBounds.GetCenter();

	const int maxLights = idMath::ClampInt( 1, PFX_MAX_LIGHTS, r_particleLightingMaxLights.GetInteger() );
	float scores[PFX_MAX_LIGHTS];
	const viewLight_t *chosen[PFX_MAX_LIGHTS];
	idVec3 colors[PFX_MAX_LIGHTS];
	int count = 0;

	for ( const viewLight_t *vLight = tr.viewDef->viewLights; vLight; vLight = vLight->next ) {
		const idMaterial *lightShader = vLight->lightShader;
		if ( lightShader == NULL || lightShader->IsFogLight() || lightShader->IsBlendLight() ) {
			continue;
		}
		// "invisible ink" lights only light matching materials
		if ( lightShader->Spectrum() != shader->Spectrum() ) {
			continue;
		}
		if ( vLight->frustumTris && !vLight->frustumTris->bounds.IntersectsBounds( worldBounds ) ) {
			continue;
		}
		idVec3 color = PFX_LightColor( vLight );
		float brightness = Max( color[0], Max( color[1], color[2] ) );
		if ( brightness <= 0.001f ) {
			continue;
		}

		// rough falloff at the surface center for the ranking
		float s = vLight->lightProject[0].Distance( center );
		float t = vLight->lightProject[1].Distance( center );
		float q = vLight->lightProject[2].Distance( center );
		float f = vLight->lightProject[3].Distance( center );
		float att = 0.25f;	// center outside the light: still a candidate (the bounds intersect)
		if ( q > 0.0001f ) {
			idVec3 p( s / q * 2.0f - 1.0f, t / q * 2.0f - 1.0f, f * 2.0f - 1.0f );
			att = Max( att, 1.0f - p.Length() );
		}
		float score = brightness * att;

		// insertion into the sorted top list
		int slot = count;
		if ( count == maxLights ) {
			if ( score <= scores[count - 1] ) {
				continue;
			}
			slot = count - 1;
		} else {
			count++;
		}
		while ( slot > 0 && scores[slot - 1] < score ) {
			scores[slot] = scores[slot - 1];
			chosen[slot] = chosen[slot - 1];
			colors[slot] = colors[slot - 1];
			slot--;
		}
		scores[slot] = score;
		chosen[slot] = vLight;
		colors[slot] = color;
	}

	pfxSurf->numLights = count;
	for ( int i = 0; i < count; i++ ) {
		const viewLight_t *vLight = chosen[i];
		for ( int j = 0; j < 4; j++ ) {
			idPlane local;
			R_GlobalPlaneToLocal( vEntity->modelMatrix, vLight->lightProject[j], local );
			pfxSurf->lightProject[i][j].Set( local[0], local[1], local[2], local[3] );
		}
		const renderLight_t &lp = vLight->lightDef->parms;
		const float boxLight = ( lp.pointLight || lp.parallel ) ? 1.0f : 0.0f;
		pfxSurf->lightColor[i].Set( colors[i][0], colors[i][1], colors[i][2], boxLight );
	}
	// unused slots stay zero (black, no contribution), R_ClearedFrameAlloc cleared them
}

/*
==================
PFX_SetupGpuParms

Per draw constants of a GPU particle stage, mirroring the start of the per particle loop in
idRenderModelPrt::InstantiateDynamicModel.
==================
*/
static void PFX_SetupGpuParms( particleFxSurf_t *pfxSurf, const idParticleStage *stage, const renderEntity_t *ent ) {
	const renderView_t &view = tr.viewDef->renderView;

	int stageAge = view.time + ent->shaderParms[SHADERPARM_TIMEOFFSET] * 1000 - stage->timeOffset * 1000;
	int stageCycle = stageAge / stage->cycleMsec;

	pfxSurf->stage = stage;
	pfxSurf->time[0] = (float)stageCycle;
	pfxSurf->time[1] = (float)( stageAge - stageCycle * stage->cycleMsec );
	pfxSurf->time[2] = (float)stage->cycleMsec;
	pfxSurf->time[3] = stage->particleLife * 1000.0f;

	pfxSurf->spawn[0] = (float)stage->totalParticles;
	pfxSurf->spawn[1] = stage->spawnBunching;
	pfxSurf->spawn[2] = stage->cycles;
	if ( ent->shaderParms[SHADERPARM_PARTICLE_STOPTIME] ) {
		// particles spawned at or after the stop time are not drawn
		pfxSurf->spawn[3] = ent->shaderParms[SHADERPARM_PARTICLE_STOPTIME] * 1000.0f - view.time;
	} else {
		pfxSurf->spawn[3] = 1e30f;
	}

	pfxSurf->seed[0] = ent->shaderParms[SHADERPARM_DIVERSITY];
	pfxSurf->seed[1] = ( stage->orientation == POR_AIMED ) ? (float)( 1 + idMath::Ftoi( stage->orientationParms[0] ) ) : 1.0f;
	pfxSurf->seed[2] = 0.0f;
	pfxSurf->seed[3] = 0.0f;

	if ( stage->entityColor ) {
		pfxSurf->color.Set( ent->shaderParms[0], ent->shaderParms[1], ent->shaderParms[2], ent->shaderParms[3] );
	} else {
		pfxSurf->color = stage->color;
	}

	ent->axis.ProjectVector( view.viewaxis[1], pfxSurf->viewLeft );
	ent->axis.ProjectVector( view.viewaxis[2], pfxSurf->viewUp );
	ent->axis.ProjectVector( view.viewaxis[0], pfxSurf->viewForward );

	if ( stage->worldGravity ) {
		idVec3 gra( 0.0f, 0.0f, -stage->gravity );
		pfxSurf->gravity = gra * ent->axis.Transpose();
	} else {
		pfxSurf->gravity.Set( 0.0f, 0.0f, -stage->gravity );
	}
}

/*
==================
R_ParticleFX_SurfaceDrawable

Called before a surface of a particle snapshot is added. A GPU seed mesh can only be drawn
with an eligible material, so a skin or r_materialOverride remap to anything else hides it.
==================
*/
bool R_ParticleFX_SurfaceDrawable( const idParticleStage *gpuStage, const idMaterial *shader ) {
	if ( gpuStage == NULL ) {
		return true;
	}
	return R_ParticleFX_MaterialGpuEligible( shader );
}

/*
==================
R_ParticleFX_SetupDrawSurf

Attaches the GPU simulation constants and / or the light list to a drawSurf that was just
added for a particle surface.
==================
*/
void R_ParticleFX_SetupDrawSurf( drawSurf_t *drawSurf, const viewEntity_t *vEntity, const idParticleStage *gpuStage, bool isParticle ) {
	drawSurf->particleFx = NULL;
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return;
	}
	// End of Code Modification - Vulkan Renderer

	const idMaterial *shader = drawSurf->material;
	const srfTriangles_t *tri = drawSurf->geo;
	if ( shader == NULL || tri == NULL || vEntity->entityDef == NULL ) {
		return;
	}

	bool lit = false;
	if ( isParticle && r_particleLighting.GetBool() && shader->Coverage() == MC_TRANSLUCENT && PFX_EnsureProgram() ) {
		for ( int i = 0; i < shader->GetNumStages(); i++ ) {
			const shaderStage_t *pStage = shader->GetStage( i );
			if ( pStage->lighting == SL_AMBIENT && PFX_StageWantsLight( pStage ) && PFX_StageDrawable( pStage ) ) {
				lit = true;
				break;
			}
		}
	}

	if ( gpuStage == NULL && !lit ) {
		return;
	}

	particleFxSurf_t *pfxSurf = (particleFxSurf_t *)R_ClearedFrameAlloc( sizeof( *pfxSurf ) );
	pfxSurf->gpu = ( gpuStage != NULL );
	pfxSurf->lit = lit;

	if ( gpuStage ) {
		PFX_SetupGpuParms( pfxSurf, gpuStage, &vEntity->entityDef->parms );
	}
	if ( lit ) {
		PFX_GatherLights( pfxSurf, vEntity, tri->bounds, shader );
	}

	drawSurf->particleFx = pfxSurf;
}

/*
=================================================================================

Back end

=================================================================================
*/

static void PFX_Uniform4( int which, float x, float y, float z, float w ) {
	if ( pfx.uniforms[which] >= 0 ) {
		const float v[4] = { x, y, z, w };
		pfxgl.Uniform4fv( pfx.uniforms[which], 1, v );
	}
}

static void PFX_Uniform4v( int which, const float *v ) {
	if ( pfx.uniforms[which] >= 0 ) {
		pfxgl.Uniform4fv( pfx.uniforms[which], 1, v );
	}
}

static void PFX_Uniform3v( int which, const float *v ) {
	if ( pfx.uniforms[which] >= 0 ) {
		pfxgl.Uniform3fv( pfx.uniforms[which], 1, v );
	}
}

/*
==================
PFX_SetGpuUniforms
==================
*/
static void PFX_SetGpuUniforms( const particleFxSurf_t *pfxSurf ) {
	const idParticleStage *stage = pfxSurf->stage;

	PFX_Uniform4v( PFXU_TIME, pfxSurf->time );
	PFX_Uniform4v( PFXU_SPAWN, pfxSurf->spawn );
	PFX_Uniform4v( PFXU_SEED, pfxSurf->seed );
	PFX_Uniform4( PFXU_TYPES, (float)stage->distributionType, (float)stage->directionType, (float)stage->customPathType, (float)stage->orientation );
	PFX_Uniform4( PFXU_FLAGS, stage->randomDistribution ? 1.0f : 0.0f, stage->initialAngle, (float)stage->animationFrames, stage->animationRate );
	PFX_Uniform4v( PFXU_DISTPARMS, stage->distributionParms );
	PFX_Uniform4( PFXU_DIRPARMS, stage->directionParms[0], stage->speed.from, stage->speed.to, stage->particleLife );
	PFX_Uniform4v( PFXU_PATHPARMS0, &stage->customPathParms[0] );
	PFX_Uniform4v( PFXU_PATHPARMS1, &stage->customPathParms[4] );
	PFX_Uniform4( PFXU_OFFSET, stage->offset[0], stage->offset[1], stage->offset[2], 0.0f );
	PFX_Uniform4( PFXU_GRAVITY, pfxSurf->gravity[0], pfxSurf->gravity[1], pfxSurf->gravity[2], 0.0f );
	PFX_Uniform4( PFXU_SIZE, stage->size.from, stage->size.to, stage->aspect.from, stage->aspect.to );
	PFX_Uniform4( PFXU_ROT, stage->rotationSpeed.from, stage->rotationSpeed.to, (float)idMath::Ftoi( stage->orientationParms[0] ), stage->orientationParms[1] );
	PFX_Uniform4v( PFXU_COLOR, pfxSurf->color.ToFloatPtr() );
	PFX_Uniform4v( PFXU_FADECOLOR, stage->fadeColor.ToFloatPtr() );
	PFX_Uniform4( PFXU_FADE, stage->fadeInFraction, stage->fadeOutFraction, stage->fadeIndexFraction, 0.0f );
	PFX_Uniform3v( PFXU_VIEWLEFT, pfxSurf->viewLeft.ToFloatPtr() );
	PFX_Uniform3v( PFXU_VIEWUP, pfxSurf->viewUp.ToFloatPtr() );
	PFX_Uniform3v( PFXU_VIEWFORWARD, pfxSurf->viewForward.ToFloatPtr() );
}

/*
==================
PFX_SetLightUniforms
==================
*/
static void PFX_SetLightUniforms( const particleFxSurf_t *pfxSurf ) {
	if ( pfx.uniforms[PFXU_LIGHTPROJECT] >= 0 ) {
		pfxgl.Uniform4fv( pfx.uniforms[PFXU_LIGHTPROJECT], PFX_MAX_LIGHTS * 4, pfxSurf->lightProject[0][0].ToFloatPtr() );
	}
	if ( pfx.uniforms[PFXU_LIGHTCOLOR] >= 0 ) {
		pfxgl.Uniform4fv( pfx.uniforms[PFXU_LIGHTCOLOR], PFX_MAX_LIGHTS, pfxSurf->lightColor[0].ToFloatPtr() );
	}
	PFX_Uniform4( PFXU_LIGHTPARMS, Max( 0.0f, r_particleLightingAmbient.GetFloat() ), Max( 0.0f, r_particleLightingScale.GetFloat() ), 0.0f, 0.0f );
}

/*
==================
RB_ParticleFX_DrawStage

Called from RB_STD_T_RenderShaderPasses for every enabled ambient stage of a surface that has
particleFx data. Returns false to let the original code draw the stage.
Mirrors the state handling of the original old style and soft particle stage paths.
==================
*/
bool RB_ParticleFX_DrawStage( const drawSurf_t *surf, const shaderStage_t *pStage, const float *regs, idDrawVert *ac ) {
	const particleFxSurf_t *pfxSurf = surf->particleFx;
	if ( pfxSurf == NULL || !pfx.ready || tr.backEndRenderer != BE_ARB2 ) {
		if ( pfxSurf && pfxSurf->gpu ) {
			// a seed mesh can not be drawn by the original path
			return true;
		}
		return false;
	}

	const bool lit = pfxSurf->lit && r_particleLighting.GetBool() && PFX_StageWantsLight( pStage );
	if ( !pfxSurf->gpu ) {
		if ( !lit || !PFX_StageDrawable( pStage ) ) {
			return false;
		}
	}

	const int srcBlend = pStage->drawStateBits & GLS_SRCBLEND_BITS;
	const bool softParticle = ( surf->dsFlags & DSF_SOFT_PARTICLE ) != 0
							&& surf->particle_radius > 0.0f
							&& ( srcBlend == GLS_SRCBLEND_ONE || srcBlend == GLS_SRCBLEND_SRC_ALPHA )
							&& !r_skipNewAmbient.GetBool();

	float stageColor[4];
	stageColor[0] = regs[ pStage->color.registers[0] ];
	stageColor[1] = regs[ pStage->color.registers[1] ];
	stageColor[2] = regs[ pStage->color.registers[2] ];
	stageColor[3] = regs[ pStage->color.registers[3] ];

	float vertexColorMode;
	if ( softParticle ) {
		// the soft particle program uses either the vertex color or the stage color, never both
		if ( pStage->vertexColor == SVC_IGNORE ) {
			vertexColorMode = 0.0f;
		} else {
			vertexColorMode = 1.0f;
			stageColor[0] = stageColor[1] = stageColor[2] = stageColor[3] = 1.0f;
		}
	} else {
		// the same early outs as the old style stages
		if ( ( pStage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS ) ) == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE )
			&& stageColor[0] <= 0 && stageColor[1] <= 0 && stageColor[2] <= 0 ) {
			return true;
		}
		if ( ( pStage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS ) ) == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA )
			&& stageColor[3] <= 0 ) {
			return true;
		}
		if ( pStage->vertexColor == SVC_IGNORE ) {
			vertexColorMode = 0.0f;
		} else if ( pStage->vertexColor == SVC_INVERSE_MODULATE ) {
			vertexColorMode = 2.0f;
		} else {
			vertexColorMode = 1.0f;
		}
	}

	pfxgl.UseProgram( pfx.program );

	// vertex stage
	PFX_Uniform4( PFXU_MODE, pfxSurf->gpu ? 1.0f : 0.0f, lit ? 1.0f : 0.0f, 0.0f, 0.0f );
	if ( pfxSurf->gpu ) {
		PFX_SetGpuUniforms( pfxSurf );
	}
	if ( lit ) {
		PFX_SetLightUniforms( pfxSurf );
	}

	float texMatrix[16];
	if ( pStage->texture.hasMatrix ) {
		RB_GetShaderTextureMatrix( regs, &pStage->texture, texMatrix );
		// keep scrolls from generating huge texture coordinates, like the soft particle path
		if ( texMatrix[12] < -40.0f || texMatrix[12] > 40.0f ) {
			texMatrix[12] -= (int)texMatrix[12];
		}
		if ( texMatrix[13] < -40.0f || texMatrix[13] > 40.0f ) {
			texMatrix[13] -= (int)texMatrix[13];
		}
		PFX_Uniform4( PFXU_TEXS, texMatrix[0], texMatrix[4], texMatrix[12], 0.0f );
		PFX_Uniform4( PFXU_TEXT, texMatrix[1], texMatrix[5], texMatrix[13], 0.0f );
	} else {
		PFX_Uniform4( PFXU_TEXS, 1.0f, 0.0f, 0.0f, 0.0f );
		PFX_Uniform4( PFXU_TEXT, 0.0f, 1.0f, 0.0f, 0.0f );
	}

	// fragment stage
	PFX_Uniform4v( PFXU_STAGECOLOR, stageColor );
	PFX_Uniform4( PFXU_FRAGMODE, vertexColorMode, softParticle ? 1.0f : 0.0f, 0.0f, 0.0f );
	if ( softParticle ) {
		// see the soft particle path in RB_STD_T_RenderShaderPasses for the meaning of these
		float fadeRange = 1.0f;
		float mask[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		if ( srcBlend == GLS_SRCBLEND_SRC_ALPHA ) {
			fadeRange = surf->particle_radius * 2.0f;
			mask[0] = mask[1] = mask[2] = 1.0f;
		} else {
			fadeRange = surf->particle_radius;
			mask[3] = 1.0f;
		}
		PFX_Uniform4( PFXU_SOFTPARMS, surf->particle_radius, 1.0f / fadeRange, 1.0f / surf->particle_radius, 0.0f );
		PFX_Uniform4v( PFXU_SOFTMASK, mask );
		PFX_Uniform4( PFXU_DEPTHSCALE, 1.0f / globalImages->currentDepthImage->uploadWidth, 1.0f / globalImages->currentDepthImage->uploadHeight, 0.0f, 0.0f );
	}

	// textures
	if ( softParticle ) {
		GL_SelectTexture( 1 );
		globalImages->currentDepthImage->Bind();
	}
	GL_SelectTexture( 0 );
	RB_BindVariableStageImage( &pStage->texture, regs );

	// state, soft particles do their own depth test in the shader to allow overdraw
	GL_State( softParticle ? ( pStage->drawStateBits | GLS_DEPTHFUNC_ALWAYS ) : pStage->drawStateBits );

	if ( pStage->privatePolygonOffset ) {
		qglEnable( GL_POLYGON_OFFSET_FILL );
		qglPolygonOffset( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * pStage->privatePolygonOffset );
	}

	// vertex arrays (position and texcoord are already set up by the caller)
	if ( pfxSurf->gpu ) {
		qglNormalPointer( GL_FLOAT, sizeof( idDrawVert ), ac->normal.ToFloatPtr() );
		qglVertexAttribPointerARB( PFX_ATTRIB_RAND_B, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[0].ToFloatPtr() );
		qglVertexAttribPointerARB( PFX_ATTRIB_RAND_C, 3, GL_FLOAT, false, sizeof( idDrawVert ), ac->tangents[1].ToFloatPtr() );
		qglEnableClientState( GL_NORMAL_ARRAY );
		qglEnableVertexAttribArrayARB( PFX_ATTRIB_RAND_B );
		qglEnableVertexAttribArrayARB( PFX_ATTRIB_RAND_C );
	} else {
		qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( idDrawVert ), (void *)&ac->color );
		qglEnableClientState( GL_COLOR_ARRAY );
	}

	RB_DrawElementsWithCounters( surf->geo );

	// restore
	if ( pfxSurf->gpu ) {
		qglDisableClientState( GL_NORMAL_ARRAY );
		qglDisableVertexAttribArrayARB( PFX_ATTRIB_RAND_B );
		qglDisableVertexAttribArrayARB( PFX_ATTRIB_RAND_C );
	} else {
		qglDisableClientState( GL_COLOR_ARRAY );
	}

	if ( pStage->privatePolygonOffset && !surf->material->TestMaterialFlag( MF_POLYGONOFFSET ) ) {
		qglDisable( GL_POLYGON_OFFSET_FILL );
	}

	pfxgl.UseProgram( 0 );

	if ( softParticle ) {
		GL_SelectTexture( 1 );
		globalImages->BindNull();
		GL_SelectTexture( 0 );
	}
	return true;
}

// End of Code Modification - GPU Particles
