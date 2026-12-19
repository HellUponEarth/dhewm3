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

// Code Modification - GPU Deforms: whole file.
//
// Compute deforms (r_gpuDeforms)
// ------------------------------
// The material deforms of tr_deform.cpp build new vertexes on the CPU for every view a surface is in:
// view facing sprites (deform sprite), view aligned tubes (deform tube), lens flare fans
// (deform flare), turbulent texture coordinates (deform turbulent) and the expand / move deforms.
// Every vertex is written into a stack buffer and then copied into the frame temp vertex cache.
//
// With r_gpuDeforms 1 the front end only reserves the frame temp vertex cache space
// (vertexCache.AllocFrameTemp with NULL data), computes the few per surface values that depend on the
// view (local view vectors, the flare plane, turbulence registers) and queues a job. At the start of
// the back end (next to the GPU skinning jobs, before any view is drawn) one compute dispatch per job
// reads the source vertexes from the surface's ambient vertex cache and writes the deformed idDrawVert
// array into the reserved block, so every pass reads it unchanged. Index lists (which do not depend
// on the view) are still built on the CPU, as the original code does.
//
// Only surfaces of materials without light interactions take this path: R_FinishDeform derives
// tangents for lit materials on the CPU, so those (rare) surfaces keep the original code. Eyeball and
// particle deforms stay on the CPU too (eyeballs need per island analysis, particles are handled by
// the GPU particle system of tr_particlefx.cpp).
//
// Differences to the original:
// * The original leaves the vertex colors of sprites, and the normals / tangents of sprites and
//   flares, uninitialized (stack memory). The compute version copies them from the source vertex
//   (sprites) or writes zeros (flares), so stages using vertex colors on sprites get defined values.
// * Float rounding differs in the last bits (the CPU code mixes double constants in).
//
// Cost: a dispatch per deformed surface and view, a few hundred bytes of job data (tube indexes,
// turbulence table values). The CPU side saves the per vertex work and the vertex upload.
// GUI quads are not handled: their vertexes must stay in CPU memory (recursive guis and deforms read
// them) and their transform already runs on the GPU. Needs GL 4.3.

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/DeclTable.h"

#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer
#include "renderer/tr_gpucompute.h"

idCVar r_gpuDeforms( "r_gpuDeforms", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "compute sprite, tube, flare, turbulent, expand and move deforms of unlit materials in a compute pass instead of on the CPU (needs OpenGL 4.3); 0 = original CPU path" );
idCVar r_showGpuDeforms( "r_showGpuDeforms", "0", CVAR_RENDERER | CVAR_BOOL, "print GPU deform statistics once a second" );

enum {
	GD_SPRITE = 1,
	GD_TUBE,
	GD_FLARE,
	GD_EXPAND,
	GD_MOVE,
	GD_TURB
};

static const char *gdComputeSource =
	"layout( local_size_x = 64 ) in;\n"
	"layout( std430, binding = 0 ) readonly buffer Src { uint src[]; };\n"
	"layout( std430, binding = 1 ) buffer Dst { uint dst[]; };\n"
	"layout( std430, binding = 2 ) readonly buffer JobData { uint jobData[]; };\n"
	"uniform int u_type;\n"
	"uniform int u_srcShift;\n"		// words from the bound start to the first source idDrawVert
	"uniform int u_dstShift;\n"
	"uniform int u_numVerts;\n"		// source vertexes (output vertexes for sprite and per vertex types)
	"uniform int u_dataOffset;\n"	// tube indexes / turbulence table values in jobData
	"uniform int u_dataCount;\n"
	"uniform int u_flags;\n"		// turbulence table: 1 = clamp, 2 = snap
	"uniform ivec4 u_winding;\n"	// flare: the quad's vertexes in winding order
	"uniform vec4 u_vec[4];\n"		// per type parameters, see the C++ side
	"\n"
	// idDrawVert: xyz 0..2, st 3..4, normal 5..7, tangents 8..13, color 14
	"const uint VERT_WORDS = 15u;\n"
	"\n"
	"vec3 SrcXyz( uint v ) {\n"
	"\tuint b = uint( u_srcShift ) + v * VERT_WORDS;\n"
	"\treturn vec3( uintBitsToFloat( src[b] ), uintBitsToFloat( src[b + 1u] ), uintBitsToFloat( src[b + 2u] ) );\n"
	"}\n"
	"vec3 SrcNormal( uint v ) {\n"
	"\tuint b = uint( u_srcShift ) + v * VERT_WORDS + 5u;\n"
	"\treturn vec3( uintBitsToFloat( src[b] ), uintBitsToFloat( src[b + 1u] ), uintBitsToFloat( src[b + 2u] ) );\n"
	"}\n"
	"vec2 SrcSt( uint v ) {\n"
	"\tuint b = uint( u_srcShift ) + v * VERT_WORDS + 3u;\n"
	"\treturn vec2( uintBitsToFloat( src[b] ), uintBitsToFloat( src[b + 1u] ) );\n"
	"}\n"
	"void CopyVert( uint d, uint s ) {\n"
	"\tuint db = uint( u_dstShift ) + d * VERT_WORDS;\n"
	"\tuint sb = uint( u_srcShift ) + s * VERT_WORDS;\n"
	"\tfor ( uint k = 0u; k < VERT_WORDS; k++ ) {\n"
	"\t\tdst[db + k] = src[sb + k];\n"
	"\t}\n"
	"}\n"
	"void ZeroVert( uint d ) {\n"
	"\tuint db = uint( u_dstShift ) + d * VERT_WORDS;\n"
	"\tfor ( uint k = 0u; k < VERT_WORDS; k++ ) {\n"
	"\t\tdst[db + k] = 0u;\n"
	"\t}\n"
	"}\n"
	"void SetXyz( uint d, vec3 p ) {\n"
	"\tuint db = uint( u_dstShift ) + d * VERT_WORDS;\n"
	"\tdst[db] = floatBitsToUint( p.x );\n"
	"\tdst[db + 1u] = floatBitsToUint( p.y );\n"
	"\tdst[db + 2u] = floatBitsToUint( p.z );\n"
	"}\n"
	"vec3 DstXyz( uint d ) {\n"
	"\tuint db = uint( u_dstShift ) + d * VERT_WORDS;\n"
	"\treturn vec3( uintBitsToFloat( dst[db] ), uintBitsToFloat( dst[db + 1u] ), uintBitsToFloat( dst[db + 2u] ) );\n"
	"}\n"
	"void SetSt( uint d, vec2 st ) {\n"
	"\tuint db = uint( u_dstShift ) + d * VERT_WORDS + 3u;\n"
	"\tdst[db] = floatBitsToUint( st.x );\n"
	"\tdst[db + 1u] = floatBitsToUint( st.y );\n"
	"}\n"
	"void SetColor( uint d, uint c ) {\n"
	"\tdst[uint( u_dstShift ) + d * VERT_WORDS + 14u] = c;\n"
	"}\n"
	"uint DataIndex( int i ) {\n"
	"\treturn jobData[uint( u_dataOffset + i )];\n"
	"}\n"
	"float DataValue( int i ) {\n"
	"\treturn uintBitsToFloat( jobData[uint( u_dataOffset + i )] );\n"
	"}\n"
	// idVec3::Normalize keeps the length for the caller
	"vec3 Normalized( vec3 v ) {\n"
	"\treturn v * inversesqrt( dot( v, v ) );\n"
	"}\n"
	"\n"
	// idDeclTable::TableLookup
	"float TableLookup( float index ) {\n"
	"\tint domain = u_dataCount - 1;\n"
	"\tif ( domain <= 1 ) {\n"
	"\t\treturn 1.0;\n"
	"\t}\n"
	"\tint iIndex;\n"
	"\tfloat iFrac;\n"
	"\tif ( ( u_flags & 1 ) != 0 ) {\n"
	"\t\tindex *= float( domain - 1 );\n"
	"\t\tif ( index >= float( domain - 1 ) ) {\n"
	"\t\t\treturn DataValue( domain - 1 );\n"
	"\t\t} else if ( index <= 0.0 ) {\n"
	"\t\t\treturn DataValue( 0 );\n"
	"\t\t}\n"
	"\t\tiIndex = int( index );\n"
	"\t\tiFrac = index - float( iIndex );\n"
	"\t} else {\n"
	"\t\tindex *= float( domain );\n"
	"\t\tif ( index < 0.0 ) {\n"
	"\t\t\tindex += float( domain ) * ceil( -index / float( domain ) );\n"
	"\t\t}\n"
	"\t\tiIndex = int( floor( index ) );\n"
	"\t\tiFrac = index - float( iIndex );\n"
	"\t\tiIndex = iIndex % domain;\n"
	"\t}\n"
	"\tif ( ( u_flags & 2 ) == 0 ) {\n"
	"\t\treturn DataValue( iIndex ) * ( 1.0 - iFrac ) + DataValue( iIndex + 1 ) * iFrac;\n"
	"\t}\n"
	"\treturn DataValue( iIndex );\n"
	"}\n"
	"\n"
	// R_AutospriteDeform, one invocation per output vertex. u_vec[0] = left, u_vec[1] = up (model space)
	"void Sprite( uint v ) {\n"
	"\tuint q = v & ~3u;\n"
	"\tvec3 mid = 0.25 * ( SrcXyz( q ) + SrcXyz( q + 1u ) + SrcXyz( q + 2u ) + SrcXyz( q + 3u ) );\n"
	"\tfloat radius = length( SrcXyz( q ) - mid ) * 0.707;\n"
	"\tvec3 left = u_vec[0].xyz * radius;\n"
	"\tvec3 up = u_vec[1].xyz * radius;\n"
	"\tuint corner = v & 3u;\n"
	"\tvec3 p;\n"
	"\tvec2 st;\n"
	"\tif ( corner == 0u ) {\n"
	"\t\tp = mid + left + up; st = vec2( 0.0, 0.0 );\n"
	"\t} else if ( corner == 1u ) {\n"
	"\t\tp = mid - left + up; st = vec2( 1.0, 0.0 );\n"
	"\t} else if ( corner == 2u ) {\n"
	"\t\tp = mid - left - up; st = vec2( 1.0, 1.0 );\n"
	"\t} else {\n"
	"\t\tp = mid + left - up; st = vec2( 0.0, 1.0 );\n"
	"\t}\n"
	"\tCopyVert( v, v );\n"
	"\tSetXyz( v, p );\n"
	"\tSetSt( v, st );\n"
	"}\n"
	"\n"
	// R_TubeDeform, one invocation for the whole surface so overlapping writes keep the CPU order.
	// u_vec[0] = view origin (model space); the source indexes are in jobData. Like the original it
	// reads the indexes of a quad at vertex number + edge, not at 6 * quad + edge.
	"void Tube() {\n"
	"\tconst int edgeVerts[12] = int[12]( 0, 1, 1, 2, 2, 0, 3, 4, 4, 5, 5, 3 );\n"
	"\tfor ( int v = 0; v < u_numVerts; v++ ) {\n"
	"\t\tZeroVert( uint( v ) );\n"
	"\t}\n"
	"\tfor ( int i = 0; i < u_numVerts; i += 4 ) {\n"
	"\t\tfloat lengths[2] = float[2]( 999999.0, 999999.0 );\n"
	"\t\tint nums[2] = int[2]( 0, 0 );\n"
	"\t\tfor ( int j = 0; j < 6; j++ ) {\n"
	"\t\t\tvec3 a = SrcXyz( DataIndex( i + edgeVerts[j * 2] ) );\n"
	"\t\t\tvec3 b = SrcXyz( DataIndex( i + edgeVerts[j * 2 + 1] ) );\n"
	"\t\t\tfloat l = length( a - b );\n"
	"\t\t\tif ( l < lengths[0] ) {\n"
	"\t\t\t\tnums[1] = nums[0];\n"
	"\t\t\t\tlengths[1] = lengths[0];\n"
	"\t\t\t\tnums[0] = j;\n"
	"\t\t\t\tlengths[0] = l;\n"
	"\t\t\t} else if ( l < lengths[1] ) {\n"
	"\t\t\t\tnums[1] = j;\n"
	"\t\t\t\tlengths[1] = l;\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t\tvec3 mid[2];\n"
	"\t\tfor ( int j = 0; j < 2; j++ ) {\n"
	"\t\t\tvec3 a = SrcXyz( DataIndex( i + edgeVerts[nums[j] * 2] ) );\n"
	"\t\t\tvec3 b = SrcXyz( DataIndex( i + edgeVerts[nums[j] * 2 + 1] ) );\n"
	"\t\t\tmid[j] = 0.5 * ( a + b );\n"
	"\t\t}\n"
	"\t\tvec3 major = mid[1] - mid[0];\n"
	"\t\tfor ( int j = 0; j < 2; j++ ) {\n"
	"\t\t\tuint i1 = DataIndex( i + edgeVerts[nums[j] * 2] );\n"
	"\t\t\tuint i2 = DataIndex( i + edgeVerts[nums[j] * 2 + 1] );\n"
	"\t\t\tCopyVert( i1, i1 );\n"
	"\t\t\tCopyVert( i2, i2 );\n"
	"\t\t\tfloat l = 0.5 * lengths[j];\n"
	"\t\t\tvec3 minor = Normalized( cross( major, mid[j] - u_vec[0].xyz ) );\n"
	"\t\t\tif ( j != 0 ) {\n"
	"\t\t\t\tSetXyz( i1, mid[j] - l * minor );\n"
	"\t\t\t\tSetXyz( i2, mid[j] + l * minor );\n"
	"\t\t\t} else {\n"
	"\t\t\t\tSetXyz( i1, mid[j] + l * minor );\n"
	"\t\t\t\tSetXyz( i2, mid[j] - l * minor );\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t}\n"
	"}\n"
	"\n"
	// R_FlareDeform, one invocation for the 16 output vertexes. u_vec[0] = viewer (model space),
	// u_vec[1] = plane (normal, dist), u_vec[2].x = spread, .y = viewer distance from the plane
	"void Flare() {\n"
	"\tvec3 viewer = u_vec[0].xyz;\n"
	"\tvec3 normal = u_vec[1].xyz;\n"
	"\tfloat spread = u_vec[2].x;\n"
	"\tfloat distFromPlane = u_vec[2].y;\n"
	"\n"
	"\tvec3 center = ( SrcXyz( 0u ) + SrcXyz( 1u ) + SrcXyz( 2u ) + SrcXyz( 3u ) ) * 0.25;\n"
	"\tfloat dotView = dot( Normalized( viewer - center ), normal );\n"
	"\tint color = int( dotView * 8.0 * 256.0 );\n"
	"\tif ( color > 255 ) {\n"
	"\t\tcolor = 255;\n"
	"\t}\n"
	"\tuint c = uint( color ) & 255u;\n"	// the original stores the int into a byte
	"\tuint packedColor = c | ( c << 8u ) | ( c << 16u ) | ( 255u << 24u );\n"
	"\n"
	"\tvec3 corner[4];\n"
	"\tvec3 edgeDir[4][3];\n"
	"\tfor ( int i = 0; i < 4; i++ ) {\n"
	"\t\tcorner[i] = SrcXyz( uint( u_winding[i] ) );\n"
	"\t}\n"
	"\tfor ( int i = 0; i < 4; i++ ) {\n"
	"\t\tvec3 toEye = Normalized( corner[i] - viewer );\n"
	"\t\tvec3 d1 = Normalized( corner[( i + 1 ) % 4] - viewer );\n"
	"\t\tedgeDir[i][1] = -Normalized( cross( toEye, d1 ) );\n"
	"\t\tvec3 d2 = Normalized( corner[( i + 3 ) % 4] - viewer );\n"
	"\t\tedgeDir[i][0] = Normalized( cross( toEye, d2 ) );\n"
	"\t\tedgeDir[i][2] = Normalized( edgeDir[i][0] + edgeDir[i][1] );\n"
	"\t}\n"
	"\n"
	"\tvec3 pos[16];\n"
	"\tvec2 st[16];\n"
	"\tfor ( int i = 0; i < 4; i++ ) {\n"
	"\t\tpos[i] = corner[i];\n"
	"\t\tst[i] = vec2( 0.5 );\n"
	"\t}\n"
	"\tpos[4] = corner[0] + spread * edgeDir[0][0];\n"
	"\tpos[5] = corner[0] + spread * edgeDir[0][2];\n"
	"\tpos[6] = corner[0] + spread * edgeDir[0][1];\n"
	"\tpos[7] = corner[1] + spread * edgeDir[1][0];\n"
	"\tpos[8] = corner[1] + spread * edgeDir[1][2];\n"
	"\tpos[9] = corner[1] + spread * edgeDir[1][1];\n"
	"\tpos[10] = corner[2] + spread * edgeDir[2][0];\n"
	"\tpos[11] = corner[2] + spread * edgeDir[2][2];\n"
	"\tpos[12] = corner[2] + spread * edgeDir[2][1];\n"
	"\tpos[13] = corner[3] + spread * edgeDir[3][0];\n"
	"\tpos[14] = corner[3] + spread * edgeDir[3][2];\n"
	"\tpos[15] = corner[3] + spread * edgeDir[3][1];\n"
	"\tfor ( int i = 4; i < 16; i++ ) {\n"
	"\t\tvec3 dir = pos[i] - viewer;\n"
	"\t\tfloat len = length( dir );\n"
	"\t\tdir *= inversesqrt( len * len );\n"
	"\t\tfloat ang = dot( dir, normal );\n"
	"\t\tfloat newLen = -( distFromPlane / ang );\n"
	"\t\tif ( newLen > 0.0 && newLen < len ) {\n"
	"\t\t\tpos[i] = viewer + dir * newLen;\n"
	"\t\t}\n"
	"\t\tst[i] = vec2( 0.0, 0.5 );\n"
	"\t}\n"
	"\tfor ( int i = 0; i < 16; i++ ) {\n"
	"\t\tZeroVert( uint( i ) );\n"
	"\t\tSetXyz( uint( i ), pos[i] );\n"
	"\t\tSetSt( uint( i ), st[i] );\n"
	"\t\tSetColor( uint( i ), packedColor );\n"
	"\t}\n"
	"}\n"
	"\n"
	"void main() {\n"
	"\tuint v = gl_GlobalInvocationID.x;\n"
	"\tif ( u_type == 2 || u_type == 3 ) {\n"	// whole surface in one invocation
	"\t\tif ( v == 0u ) {\n"
	"\t\t\tif ( u_type == 2 ) {\n"
	"\t\t\t\tTube();\n"
	"\t\t\t} else {\n"
	"\t\t\t\tFlare();\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tif ( v >= uint( u_numVerts ) ) {\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tif ( u_type == 1 ) {\n"
	"\t\tSprite( v );\n"
	"\t} else if ( u_type == 4 ) {\n"	// R_ExpandDeform: u_vec[0].x = distance
	"\t\tCopyVert( v, v );\n"
	"\t\tSetXyz( v, SrcXyz( v ) + SrcNormal( v ) * u_vec[0].x );\n"
	"\t} else if ( u_type == 5 ) {\n"	// R_MoveDeform: u_vec[0].x = distance along X
	"\t\tCopyVert( v, v );\n"
	"\t\tSetXyz( v, SrcXyz( v ) + vec3( u_vec[0].x, 0.0, 0.0 ) );\n"
	"\t} else if ( u_type == 6 ) {\n"	// R_TurbulentDeform: u_vec[0] = range, timeOfs, domain
	"\t\tvec3 p = SrcXyz( v );\n"
	"\t\tfloat f = p.x * 0.003 + p.y * 0.007 + p.z * 0.011;\n"
	"\t\tf = u_vec[0].y + u_vec[0].z * f;\n"
	"\t\tf += u_vec[0].y;\n"
	"\t\tCopyVert( v, v );\n"
	"\t\tSetSt( v, SrcSt( v ) + u_vec[0].x * vec2( TableLookup( f ), TableLookup( f + 0.5 ) ) );\n"
	"\t}\n"
	"}\n";

typedef struct {
	int		type;
	int		frame;			// tr.frameCount of the front end that queued it
	GLuint	srcVbo;
	intptr_t srcOffset;
	int		srcVerts;
	GLuint	dstVbo;
	intptr_t dstOffset;
	int		dstVerts;
	int		dataOffset;
	int		dataCount;
	int		flags;
	int		winding[4];
	float	vec[4][4];
} gdJob_t;

static struct {
	GLuint				program;
	bool				programFailed;
	GLint				locType, locSrcShift, locDstShift, locNumVerts, locDataOffset, locDataCount, locFlags, locWinding, locVec;
	gpuComputeBuffer_t	dataBuffer;

	idList<gdJob_t>		jobs;
	idList<unsigned int> jobData;
	idList<glIndex_t>	spriteIndexes;	// the fixed sprite index pattern, grown as needed

	int					statJobs;
	int					statVerts;
	int					lastStatTime;
} gd;

/*
==================
R_GpuDeform_InitGL / ShutdownGL
==================
*/
void R_GpuDeform_InitGL( void ) {
	gd.program = 0;
	gd.programFailed = false;
	gd.dataBuffer.buffer = 0;
	gd.dataBuffer.size = 0;
	gd.jobs.SetNum( 0, false );
	gd.jobData.SetNum( 0, false );
}

void R_GpuDeform_ShutdownGL( void ) {
	R_GpuCompute_DeleteProgram( gd.program );
	R_GpuCompute_FreeBuffer( gd.dataBuffer );
	gd.jobs.Clear();
	gd.jobData.Clear();
	R_GpuDeform_InitGL();
}

static bool GD_CreateProgram( void ) {
	if ( gd.program ) {
		return true;
	}
	if ( gd.programFailed ) {
		return false;
	}
	gd.program = R_GpuCompute_CreateProgram( "deforms", NULL, gdComputeSource );
	if ( !gd.program ) {
		gd.programFailed = true;	// back to the CPU deforms
		return false;
	}
	gd.locType = gcgl.GetUniformLocation( gd.program, "u_type" );
	gd.locSrcShift = gcgl.GetUniformLocation( gd.program, "u_srcShift" );
	gd.locDstShift = gcgl.GetUniformLocation( gd.program, "u_dstShift" );
	gd.locNumVerts = gcgl.GetUniformLocation( gd.program, "u_numVerts" );
	gd.locDataOffset = gcgl.GetUniformLocation( gd.program, "u_dataOffset" );
	gd.locDataCount = gcgl.GetUniformLocation( gd.program, "u_dataCount" );
	gd.locFlags = gcgl.GetUniformLocation( gd.program, "u_flags" );
	gd.locWinding = gcgl.GetUniformLocation( gd.program, "u_winding" );
	gd.locVec = gcgl.GetUniformLocation( gd.program, "u_vec" );
	return true;
}

static void GD_SetVec( gdJob_t &job, int i, const idVec3 &v, float w = 0.0f ) {
	job.vec[i][0] = v.x;
	job.vec[i][1] = v.y;
	job.vec[i][2] = v.z;
	job.vec[i][3] = w;
}

/*
==================
GD_QueueJob

Reserves the deformed vertexes in the frame temp vertex cache and makes newTri the drawn geometry.
==================
*/
static bool GD_QueueJob( drawSurf_t *surf, srfTriangles_t *newTri, gdJob_t &job ) {
	const srfTriangles_t *tri = surf->geo;
	newTri->ambientCache = vertexCache.AllocFrameTemp( NULL, newTri->numVerts * sizeof( idDrawVert ) );
	if ( !newTri->ambientCache || !newTri->ambientCache->vbo ) {
		return false;
	}
	job.frame = tr.frameCount;
	job.srcVbo = tri->ambientCache->vbo;
	job.srcOffset = tri->ambientCache->offset;
	job.srcVerts = tri->numVerts;
	job.dstVbo = newTri->ambientCache->vbo;
	job.dstOffset = newTri->ambientCache->offset;
	job.dstVerts = newTri->numVerts;
	gd.jobs.Append( job );
	surf->geo = newTri;
	return true;
}

static srfTriangles_t *GD_NewTri( const srfTriangles_t *tri, int numVerts, int numIndexes ) {
	// this srfTriangles_t and all its indexes and caches are in frame memory, like the original
	srfTriangles_t *newTri = (srfTriangles_t *)R_ClearedFrameAlloc( sizeof( *newTri ) );
	newTri->numVerts = numVerts;
	newTri->numIndexes = numIndexes;
	return newTri;
}

static bool GD_Sprite( drawSurf_t *surf, gdJob_t &job ) {
	const srfTriangles_t *tri = surf->geo;
	if ( ( tri->numVerts & 3 ) || tri->numIndexes != ( tri->numVerts >> 2 ) * 6 ) {
		return false;	// the original prints its warning
	}
	idVec3 leftDir, upDir;
	R_GlobalVectorToLocal( surf->space->modelMatrix, tr.viewDef->renderView.viewaxis[1], leftDir );
	R_GlobalVectorToLocal( surf->space->modelMatrix, tr.viewDef->renderView.viewaxis[2], upDir );
	if ( tr.viewDef->isMirror ) {
		leftDir = vec3_origin - leftDir;
	}

	// the index pattern only depends on the vertex count
	if ( gd.spriteIndexes.Num() < tri->numIndexes ) {
		const int quads = tri->numVerts >> 2;
		gd.spriteIndexes.SetNum( quads * 6 );
		for ( int q = 0; q < quads; q++ ) {
			const int i = q * 4;
			glIndex_t *idx = &gd.spriteIndexes[q * 6];
			idx[0] = i; idx[1] = i + 1; idx[2] = i + 2;
			idx[3] = i; idx[4] = i + 2; idx[5] = i + 3;
		}
	}
	srfTriangles_t *newTri = GD_NewTri( tri, tri->numVerts, tri->numIndexes );
	newTri->indexes = (glIndex_t *)R_FrameAlloc( newTri->numIndexes * sizeof( newTri->indexes[0] ) );
	memcpy( newTri->indexes, gd.spriteIndexes.Ptr(), newTri->numIndexes * sizeof( newTri->indexes[0] ) );

	job.type = GD_SPRITE;
	GD_SetVec( job, 0, leftDir );
	GD_SetVec( job, 1, upDir );
	return GD_QueueJob( surf, newTri, job );
}

static bool GD_Tube( drawSurf_t *surf, gdJob_t &job ) {
	const srfTriangles_t *tri = surf->geo;
	if ( ( tri->numVerts & 3 ) || tri->numIndexes != ( tri->numVerts >> 2 ) * 6 || !tri->indexes ) {
		return false;	// the original reports the error
	}
	idVec3 localView;
	R_GlobalPointToLocal( surf->space->modelMatrix, tr.viewDef->renderView.vieworg, localView );

	srfTriangles_t *newTri = GD_NewTri( tri, tri->numVerts, tri->numIndexes );
	newTri->indexes = (glIndex_t *)R_FrameAlloc( newTri->numIndexes * sizeof( newTri->indexes[0] ) );
	memcpy( newTri->indexes, tri->indexes, newTri->numIndexes * sizeof( newTri->indexes[0] ) );

	job.type = GD_TUBE;
	job.dataOffset = gd.jobData.Num();
	job.dataCount = tri->numIndexes;
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		gd.jobData.Append( (unsigned int)tri->indexes[i] );
	}
	GD_SetVec( job, 0, localView );
	return GD_QueueJob( surf, newTri, job );
}

static bool GD_Flare( drawSurf_t *surf, gdJob_t &job ) {
	const srfTriangles_t *tri = surf->geo;
	if ( tri->numVerts != 4 || tri->numIndexes != 6 || !tri->verts || !tri->indexes ) {
		return false;
	}
	R_GpuSkin_EnsureCpuPositions( tri );	// the plane below reads positions (no-op for all but pending MD5 surfaces)
	// the cheap per surface decisions stay on the CPU; early outs go to the original code
	idPlane plane;
	if ( !plane.FromPoints( tri->verts[tri->indexes[0]].xyz, tri->verts[tri->indexes[1]].xyz, tri->verts[tri->indexes[2]].xyz ) ) {
		return false;
	}
	idVec3 localViewer;
	R_GlobalPointToLocal( surf->space->modelMatrix, tr.viewDef->renderView.vieworg, localViewer );
	const float distFromPlane = localViewer * plane.Normal() + plane[3];
	if ( distFromPlane <= 0 ) {
		return false;
	}
	glIndex_t winding[16];
	if ( R_WindingFromTriangles( tri, winding ) != 4 ) {
		return false;
	}
	const float spread = surf->shaderRegisters[ surf->material->GetDeformRegister( 0 ) ] * r_flareSize.GetFloat();

	static const glIndex_t triIndexes[18 * 3] = {
		0,4,5,  0,5,6, 0,6,7, 0,7,1, 1,7,8, 1,8,9,
		15,4,0, 15,0,3, 3,0,1, 3,1,2, 2,1,9, 2,9,10,
		14,15,3, 14,3,13, 13,3,2, 13,2,12, 12,2,11, 11,2,10
	};
	srfTriangles_t *newTri = GD_NewTri( tri, 16, 18 * 3 );
	newTri->indexes = (glIndex_t *)R_FrameAlloc( newTri->numIndexes * sizeof( newTri->indexes[0] ) );
	memcpy( newTri->indexes, triIndexes, sizeof( triIndexes ) );

	job.type = GD_FLARE;
	for ( int i = 0; i < 4; i++ ) {
		job.winding[i] = winding[i];
	}
	GD_SetVec( job, 0, localViewer );
	GD_SetVec( job, 1, plane.Normal(), plane[3] );
	job.vec[2][0] = spread;
	job.vec[2][1] = distFromPlane;
	return GD_QueueJob( surf, newTri, job );
}

static bool GD_PerVertex( drawSurf_t *surf, gdJob_t &job, int type ) {
	const srfTriangles_t *tri = surf->geo;
	const float *regs = surf->shaderRegisters;
	const idMaterial *material = surf->material;

	job.type = type;
	if ( type == GD_TURB ) {
		const idDeclTable *table = static_cast<const idDeclTable *>( material->GetDeformDecl() );
		if ( !table ) {
			return false;
		}
		const idList<float> &values = table->GetValues();
		job.vec[0][0] = regs[ material->GetDeformRegister( 0 ) ];	// range
		job.vec[0][1] = regs[ material->GetDeformRegister( 1 ) ];	// time offset
		job.vec[0][2] = regs[ material->GetDeformRegister( 2 ) ];	// domain
		job.flags = ( table->IsClamped() ? 1 : 0 ) | ( table->IsSnapped() ? 2 : 0 );
		job.dataOffset = gd.jobData.Num();
		job.dataCount = values.Num();
		for ( int i = 0; i < values.Num(); i++ ) {
			unsigned int bits;
			memcpy( &bits, &values[i], 4 );
			gd.jobData.Append( bits );
		}
	} else {
		job.vec[0][0] = regs[ material->GetDeformRegister( 0 ) ];	// expand / move distance
	}

	srfTriangles_t *newTri = GD_NewTri( tri, tri->numVerts, tri->numIndexes );
	newTri->indexes = tri->indexes;
	return GD_QueueJob( surf, newTri, job );
}

/*
==================
R_GpuDeform_DeformDrawSurf

Front end, called by R_DeformDrawSurf. Returns true when the deform was queued for the compute pass
(drawSurf->geo is then the new surface); false runs the original CPU deform.
==================
*/
bool R_GpuDeform_DeformDrawSurf( drawSurf_t *drawSurf ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_gpuDeforms.GetBool() || gd.programFailed ) {
		return false;
	}
	const idMaterial *material = drawSurf->material;
	const srfTriangles_t *tri = drawSurf->geo;
	if ( !material || !tri || tri->numVerts <= 0 || !tri->ambientCache || !tri->ambientCache->vbo ) {
		return false;
	}
	// R_FinishDeform derives tangents on the CPU for lit materials, those keep the original path
	if ( material->ReceivesLighting() ) {
		return false;
	}
	const deform_t deform = material->Deform();
	if ( deform != DFRM_SPRITE && deform != DFRM_TUBE && deform != DFRM_FLARE
		&& deform != DFRM_EXPAND && deform != DFRM_MOVE && deform != DFRM_TURB ) {
		return false;
	}
	if ( !vertexCache.IsFast() || !R_GpuCompute_Available() ) {
		return false;
	}

	gdJob_t job;
	memset( &job, 0, sizeof( job ) );
	switch ( deform ) {
	case DFRM_SPRITE:
		return GD_Sprite( drawSurf, job );
	case DFRM_TUBE:
		return GD_Tube( drawSurf, job );
	case DFRM_FLARE:
		return GD_Flare( drawSurf, job );
	case DFRM_EXPAND:
		return GD_PerVertex( drawSurf, job, GD_EXPAND );
	case DFRM_MOVE:
		return GD_PerVertex( drawSurf, job, GD_MOVE );
	case DFRM_TURB:
		return GD_PerVertex( drawSurf, job, GD_TURB );
	default:
		return false;
	}
}

/*
==================
RB_GpuDeform_ExecuteJobs

Back end, before the first view of the frame is drawn: fills the reserved vertex cache blocks.
==================
*/
void RB_GpuDeform_ExecuteJobs( void ) {
	if ( !gd.jobs.Num() ) {
		return;
	}
	if ( !R_GpuCompute_Available() || !GD_CreateProgram() ) {
		// nothing can fill the blocks this frame; the surfaces draw undefined data once, later
		// frames use the CPU path because programFailed is set
		gd.jobs.SetNum( 0, false );
		gd.jobData.SetNum( 0, false );
		return;
	}

	const GLint oldProgram = R_GpuCompute_CurrentProgram();
	gcgl.UseProgram( gd.program );
	R_GpuCompute_EnsureBuffer( gd.dataBuffer, GL_SHADER_STORAGE_BUFFER, Max( gd.jobData.Num(), 4 ) * 4 );
	if ( gd.jobData.Num() ) {
		gcgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, 0, gd.jobData.Num() * 4, gd.jobData.Ptr() );
	}
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 2, gd.dataBuffer.buffer );

	for ( int i = 0; i < gd.jobs.Num(); i++ ) {
		const gdJob_t &job = gd.jobs[i];
		if ( job.frame != tr.frameCount ) {
			continue;	// a front end frame whose back end never ran: its temp blocks are gone
		}
		int srcShift, dstShift;
		if ( !R_GpuCompute_BindWords( 0, job.srcVbo, job.srcOffset, job.srcVerts * (int)sizeof( idDrawVert ), srcShift )
			|| !R_GpuCompute_BindWords( 1, job.dstVbo, job.dstOffset, job.dstVerts * (int)sizeof( idDrawVert ), dstShift ) ) {
			continue;
		}
		gcgl.Uniform1i( gd.locType, job.type );
		gcgl.Uniform1i( gd.locSrcShift, srcShift );
		gcgl.Uniform1i( gd.locDstShift, dstShift );
		gcgl.Uniform1i( gd.locNumVerts, job.type == GD_FLARE ? job.srcVerts : job.dstVerts );
		gcgl.Uniform1i( gd.locDataOffset, job.dataOffset );
		gcgl.Uniform1i( gd.locDataCount, job.dataCount );
		gcgl.Uniform1i( gd.locFlags, job.flags );
		gcgl.Uniform4iv( gd.locWinding, 1, job.winding );
		gcgl.Uniform4fv( gd.locVec, 4, &job.vec[0][0] );
		const int threads = ( job.type == GD_TUBE || job.type == GD_FLARE ) ? 1 : job.dstVerts;
		gcgl.DispatchCompute( ( threads + 63 ) / 64, 1, 1 );
		gd.statJobs++;
		gd.statVerts += job.dstVerts;
	}

	// the blocks are read as vertex arrays by every pass of the frame
	gcgl.MemoryBarrier( GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT );
	gcgl.UseProgram( oldProgram );
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );

	gd.jobs.SetNum( 0, false );
	gd.jobData.SetNum( 0, false );

	if ( r_showGpuDeforms.GetBool() && Sys_Milliseconds() - gd.lastStatTime > 1000 ) {
		gd.lastStatTime = Sys_Milliseconds();
		common->Printf( "gpuDeforms: %d jobs, %d vertexes in the last second\n", gd.statJobs, gd.statVerts );
		gd.statJobs = gd.statVerts = 0;
	}
}

// End of Code Modification - GPU Deforms
