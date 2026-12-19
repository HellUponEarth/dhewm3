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

// Code Modification - GPU Light Culling: whole file.
//
// Compute light-triangle culling (r_gpuLightCulling)
// --------------------------------------------------
// The original R_CreateLightTris() (Interaction.cpp) decides on the CPU which triangles of a surface
// a light touches: it derives a face plane per triangle (R_DeriveFacePlanes), back face culls them
// against the light origin (R_CalcInteractionFacing), classifies every vertex against the six light
// frustum planes (R_CalcInteractionCullBits) and copies the surviving indexes into a new list.
// Static interactions do this once, but every animated model (and every interaction of a moving
// light) pays it again each frame it is in view, which is a large part of the front end cost of
// scenes with many skinned characters.
//
// With r_gpuLightCulling 1 R_CreateLightTris() skips that work for surfaces with at least
// r_gpuLightCullMinTris triangles: the light surface references all indexes of the ambient surface
// and is flagged (srfTriangles_t::gpuLightCull). At the start of RB_ARB2_DrawInteractions() one compute
// dispatch per flagged light surface runs the same facing and cull bit tests per triangle, reading
// the positions straight from the vertex cache (so GPU skinned meshes are culled with their GPU
// positions) and appending the surviving triangles to a per frame index buffer. The count lands in a
// DrawElementsIndirect command, and RB_DrawElementsWithCounters() draws flagged surfaces from it, so
// every pass that draws light surfaces (interactions, translucent interactions, RSM indirect light,
// debug tools that go through it) sees the culled list without changes of its own.
//
// It fits the clustered forward path (tr_clustered.cpp): clustered lights draw the whole ambient
// surface and replicate this culling per pixel; this pass covers the lights that stay multipass.
//
// Differences to the original:
// * Triangle order inside one light surface is not kept (workgroups append in completion order).
//   Interaction passes add with GL_EQUAL depth, so the image is the same.
// * r_usePreciseTriangleInteractions 1 (exact clipping, off by default) keeps the CPU path.
// * The light surface bounds are the ambient surface bounds (the CPU path shrinks them to the lit
//   triangles), so the view culling of the light surface and its scissor can be slightly looser.
// * Surfaces that are completely inside the light volume and light their back faces reference the
//   ambient indexes on the CPU as before; no compute pass is needed for them.
//
// Cost: one small dispatch per flagged light surface and view, an index buffer of up to the sum of
// the flagged surfaces' index counts per frame (4 bytes per index) and 20 bytes per surface for the
// indirect commands. With r_gpuLightCulling 0 nothing is allocated and the original path runs.
// Needs GL 4.3 (compute shaders, storage buffers, indirect draws).

#include "sys/platform.h"
#include "framework/Common.h"

#include "renderer/VertexCache.h"
#include "renderer/tr_local.h"
// Code Modification - Vulkan Renderer
#include "renderer/Vulkan/vk_public.h"
// End of Code Modification - Vulkan Renderer
#include "renderer/tr_gpucompute.h"

idCVar r_gpuLightCulling( "r_gpuLightCulling", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "cull the triangles of light surfaces (back faces, outside the light volume) in a compute pass instead of on the CPU (needs OpenGL 4.3); 0 = original CPU path" );
idCVar r_gpuLightCullMinTris( "r_gpuLightCullMinTris", "64", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "surfaces with fewer triangles keep the CPU light triangle culling (a dispatch costs more than culling them)", 1, 1000000 );
idCVar r_showGpuLightCulling( "r_showGpuLightCulling", "0", CVAR_RENDERER | CVAR_BOOL, "print GPU light culling statistics once a second" );

static const char *glcComputeSource =
	"layout( local_size_x = 64 ) in;\n"
	"layout( std430, binding = 0 ) readonly buffer Verts { float verts[]; };\n"
	"layout( std430, binding = 1 ) readonly buffer SrcIndexes { uint srcIndexes[]; };\n"
	"layout( std430, binding = 2 ) writeonly buffer DstIndexes { uint dstIndexes[]; };\n"
	"layout( std430, binding = 3 ) buffer Commands { uint commands[]; };\n"
	"uniform int u_vertexShift;\n"		// words from the bound start to the first idDrawVert
	"uniform int u_indexShift;\n"
	"uniform int u_numTris;\n"
	"uniform int u_numVerts;\n"		// Code Modification - GPU Light Culling Crash Fix: bound of the vertex range
	"uniform int u_outOffset;\n"		// first index of this surface in the output buffer
	"uniform int u_slot;\n"
	"uniform int u_cullFacing;\n"
	"uniform vec4 u_lightOrigin;\n"		// in model space
	"uniform vec4 u_planes[6];\n"		// model space light planes facing into the light volume
	"shared uint s_count;\n"
	"shared uint s_base;\n"
	"\n"
	"const float LIGHT_CLIP_EPSILON = 0.1;\n"	// Interaction.h
	"\n"
	"vec3 Position( uint v ) {\n"
	"\tuint b = uint( u_vertexShift ) + v * 15u;\n"	// idDrawVert is 15 words, xyz first
	"\treturn vec3( verts[b], verts[b + 1u], verts[b + 2u] );\n"
	"}\n"
	"\n"
	"uint CullBits( vec3 p ) {\n"	// R_CalcInteractionCullBits: one bit per plane the point is behind
	"\tuint bits = 0u;\n"
	"\tfor ( int i = 0; i < 6; i++ ) {\n"
	"\t\tif ( dot( u_planes[i].xyz, p ) + u_planes[i].w < LIGHT_CLIP_EPSILON ) {\n"
	"\t\t\tbits |= 1u << uint( i );\n"
	"\t\t}\n"
	"\t}\n"
	"\treturn bits;\n"
	"}\n"
	"\n"
	"void main() {\n"
	"\tif ( gl_LocalInvocationIndex == 0u ) {\n"
	"\t\ts_count = 0u;\n"
	"\t}\n"
	"\tbarrier();\n"
	"\n"
	"\tuint t = gl_GlobalInvocationID.x;\n"
	"\tbool keep = false;\n"
	"\tuint i0 = 0u, i1 = 0u, i2 = 0u;\n"
	"\tif ( t < uint( u_numTris ) ) {\n"
	"\t\tuint ib = uint( u_indexShift ) + t * 3u;\n"
	"\t\ti0 = srcIndexes[ib];\n"
	"\t\ti1 = srcIndexes[ib + 1u];\n"
	"\t\ti2 = srcIndexes[ib + 2u];\n"
	"\t}\n"
	// Code Modification - GPU Light Culling Crash Fix: never read outside the bound vertex range, even
	// for a corrupt index; such a triangle is dropped
	"\tif ( t < uint( u_numTris ) && max( i0, max( i1, i2 ) ) < uint( u_numVerts ) ) {\n"
	// End of Code Modification - GPU Light Culling Crash Fix
	"\t\tvec3 p0 = Position( i0 );\n"
	"\t\tvec3 p1 = Position( i1 );\n"
	"\t\tvec3 p2 = Position( i2 );\n"
	"\t\tkeep = true;\n"
	"\t\tif ( u_cullFacing != 0 ) {\n"
	// R_DeriveFacePlanes: normal = ( v3 - v1 ) x ( v2 - v1 ); degenerate triangles never face the light
	"\t\t\tvec3 n = cross( p2 - p0, p1 - p0 );\n"
	"\t\t\tif ( !( dot( n, n ) > 0.0 ) || dot( n, u_lightOrigin.xyz - p0 ) < 0.0 ) {\n"
	"\t\t\t\tkeep = false;\n"
	"\t\t\t}\n"
	"\t\t}\n"
	// all three points off one plane side: outside the light volume
	"\t\tif ( keep && ( CullBits( p0 ) & CullBits( p1 ) & CullBits( p2 ) ) != 0u ) {\n"
	"\t\t\tkeep = false;\n"
	"\t\t}\n"
	"\t}\n"
	"\n"
	"\tuint local = 0u;\n"
	"\tif ( keep ) {\n"
	"\t\tlocal = atomicAdd( s_count, 3u );\n"
	"\t}\n"
	"\tbarrier();\n"
	"\tif ( gl_LocalInvocationIndex == 0u ) {\n"
	"\t\ts_base = s_count > 0u ? atomicAdd( commands[uint( u_slot ) * 5u], s_count ) : 0u;\n"
	"\t}\n"
	"\tbarrier();\n"
	"\tif ( keep ) {\n"
	"\t\tuint o = uint( u_outOffset ) + s_base + local;\n"
	"\t\tdstIndexes[o] = i0;\n"
	"\t\tdstIndexes[o + 1u] = i1;\n"
	"\t\tdstIndexes[o + 2u] = i2;\n"
	"\t}\n"
	"}\n";

typedef struct {
	const drawSurf_t *		surf;
	const viewLight_t *		vLight;
} glcPending_t;

static struct {
	GLuint				program;
	bool				programFailed;
	GLint				locVertexShift, locIndexShift, locNumTris, locNumVerts, locOutOffset, locSlot, locCullFacing, locLightOrigin, locPlanes;

	gpuComputeBuffer_t	outIndexes;		// culled indexes of all flagged light surfaces of the frame
	gpuComputeBuffer_t	commands;		// one DrawElementsIndirectCommand (5 uints) per surface

	int					frameId;		// stamped into srfTriangles_t::gpuLightCullFrame, never 0
	int					trFrame;		// tr.frameCount of frameId
	bool				buffersReady;	// Code Modification - GPU Light Culling Crash Fix: buffers sized for trFrame
	int					outCapacity;	// indexes
	int					slotCapacity;
	int					outUsed;
	int					slotsUsed;
	int					demand;			// indexes asked for this frame (also those that did not fit)
	int					lastDemand;

	idList<glcPending_t>	pending;
	idList<unsigned int>	commandInit;

	// statistics
	int					statSurfaces;
	int					statIndexes;
	int					statFallbacks;
	int					lastStatTime;
} glc;

/*
==================
R_GpuLightCull_InitGL / ShutdownGL
==================
*/
void R_GpuLightCull_InitGL( void ) {
	// GL objects of an old context are gone with it
	glc.program = 0;
	glc.programFailed = false;
	glc.outIndexes.buffer = 0;
	glc.outIndexes.size = 0;
	glc.commands.buffer = 0;
	glc.commands.size = 0;
	glc.trFrame = -1;
	glc.buffersReady = false;
	glc.outCapacity = 0;
	glc.slotCapacity = 0;
}

void R_GpuLightCull_ShutdownGL( void ) {
	R_GpuCompute_DeleteProgram( glc.program );
	R_GpuCompute_FreeBuffer( glc.outIndexes );
	R_GpuCompute_FreeBuffer( glc.commands );
	glc.pending.Clear();
	glc.commandInit.Clear();
	R_GpuLightCull_InitGL();
}

/*
==================
R_GpuLightCull_UseForSurface

Front end: true when the light triangles of this ambient surface are culled on the GPU.
==================
*/
bool R_GpuLightCull_UseForSurface( const srfTriangles_t *tri ) {
	// Code Modification - Vulkan Renderer: this OpenGL feature is off while the new renderer is active.
	if ( VK_IsActive() ) {
		return false;
	}
	// End of Code Modification - Vulkan Renderer
	if ( !r_gpuLightCulling.GetBool() || glc.programFailed ) {
		return false;
	}
	if ( sizeof( glIndex_t ) != 4 || !tri || tri->numIndexes < r_gpuLightCullMinTris.GetInteger() * 3 ) {
		return false;
	}
	// the compute pass reads positions and indexes from VBOs (flagged surfaces get an index buffer
	// even with r_useIndexBuffers 0), and the exact clipped cull of r_usePreciseTriangleInteractions
	// is only done by the CPU path
	if ( !vertexCache.IsFast() || r_usePreciseTriangleInteractions.GetBool() ) {
		return false;
	}
	return R_GpuCompute_Available();
}

/*
==================
R_GpuLightCull_SurfaceInsideLight

The bounds test at the start of R_CalcInteractionCullBits: true when the whole surface is in front
of all six light planes, so no triangle can be outside the light volume.
==================
*/
bool R_GpuLightCull_SurfaceInsideLight( const idRenderEntityLocal *ent, const srfTriangles_t *tri, const idRenderLightLocal *light ) {
	for ( int i = 0; i < 6; i++ ) {
		idPlane local;
		R_GlobalPlaneToLocal( ent->modelMatrix, -light->frustum[i], local );
		if ( tri->bounds.PlaneDistance( local ) < LIGHT_CLIP_EPSILON ) {
			return false;
		}
	}
	return true;
}

/*
==================
R_GpuLightCull_CvarChanged

Light surfaces of static interactions are kept until the interaction is freed, so switching the
path frees all interactions; they are recreated with the new setting on their next use.
==================
*/
bool R_GpuLightCull_CvarChanged( void ) {
	if ( !r_gpuLightCulling.IsModified() && !r_gpuLightCullMinTris.IsModified() ) {
		return false;
	}
	r_gpuLightCulling.ClearModified();
	r_gpuLightCullMinTris.ClearModified();
	return true;
}

static bool GLC_CreateProgram( void ) {
	if ( glc.program ) {
		return true;
	}
	if ( glc.programFailed ) {
		return false;
	}
	glc.program = R_GpuCompute_CreateProgram( "light triangle culling", NULL, glcComputeSource );
	if ( !glc.program ) {
		glc.programFailed = true;	// light surfaces created from now on use the CPU path again
		return false;
	}
	glc.locVertexShift = gcgl.GetUniformLocation( glc.program, "u_vertexShift" );
	glc.locIndexShift = gcgl.GetUniformLocation( glc.program, "u_indexShift" );
	glc.locNumTris = gcgl.GetUniformLocation( glc.program, "u_numTris" );
	glc.locNumVerts = gcgl.GetUniformLocation( glc.program, "u_numVerts" );
	glc.locOutOffset = gcgl.GetUniformLocation( glc.program, "u_outOffset" );
	glc.locSlot = gcgl.GetUniformLocation( glc.program, "u_slot" );
	glc.locCullFacing = gcgl.GetUniformLocation( glc.program, "u_cullFacing" );
	glc.locLightOrigin = gcgl.GetUniformLocation( glc.program, "u_lightOrigin" );
	glc.locPlanes = gcgl.GetUniformLocation( glc.program, "u_planes" );
	return true;
}

static void GLC_CollectChain( const drawSurf_t *chain, const viewLight_t *vLight ) {
	for ( const drawSurf_t *surf = chain; surf; surf = surf->nextOnLight ) {
		const srfTriangles_t *tri = surf->geo;
		if ( !tri || !tri->gpuLightCull || tri->gpuLightCullFrame == glc.frameId ) {
			continue;	// CPU culled, or already culled for an earlier view of this frame
		}
		if ( !tri->ambientCache || !tri->ambientCache->vbo || !tri->indexCache || !tri->indexCache->vbo ) {
			continue;
		}
		// Code Modification - GPU Light Culling Crash Fix: the storage buffer ranges bound for the dispatch
		// must lie inside the cache blocks; a freed or too small block falls back to drawing all indexes
		if ( tri->ambientCache->tag == TAG_FREE || tri->indexCache->tag == TAG_FREE
			|| tri->numVerts <= 0 || tri->numIndexes < 3 || tri->numIndexes % 3 != 0
			|| tri->ambientCache->size < tri->numVerts * (int)sizeof( idDrawVert )
			|| tri->indexCache->size < tri->numIndexes * (int)sizeof( glIndex_t ) ) {
			glc.statFallbacks++;
			continue;
		}
		// End of Code Modification - GPU Light Culling Crash Fix
		glcPending_t p;
		p.surf = surf;
		p.vLight = vLight;
		glc.pending.Append( p );
	}
}

/*
==================
GLC_BeginFrame

The output buffers are per frame: orphaned and sized on the first view of a frame, so every view of
the frame (subviews, mirrors) can append, and a light surface culled once is reused by later views.
==================
*/
// Code Modification - GPU Light Culling Crash Fix: the frame id is advanced before the light surfaces
// are collected. It used to be advanced afterwards, so the first view of a frame compared against the
// previous frame's id and skipped surfaces culled last frame as already culled.
static void GLC_AdvanceFrame( void ) {
	if ( glc.trFrame == tr.frameCount ) {
		return;
	}
	glc.trFrame = tr.frameCount;
	glc.frameId++;
	if ( glc.frameId == 0 ) {
		glc.frameId = 1;
	}
	glc.lastDemand = glc.demand;
	glc.demand = 0;
	glc.outUsed = 0;
	glc.slotsUsed = 0;
	glc.buffersReady = false;
	glc.outCapacity = 0;
	glc.slotCapacity = 0;
}
// End of Code Modification - GPU Light Culling Crash Fix

static bool GLC_BeginFrame( int viewDemand ) {
	if ( glc.buffersReady ) {
		return glc.outCapacity > 0;
	}
	glc.buffersReady = true;	// Code Modification - GPU Light Culling Crash Fix: sized once per frame

	// room for this view twice (subviews) or what the last frame needed, plus some slack
	const int wantIndexes = Max( viewDemand * 2, glc.lastDemand + glc.lastDemand / 4 ) + 65536;
	const int wantSlots = Max( glc.pending.Num() * 2, 1024 );
	if ( !R_GpuCompute_EnsureBuffer( glc.outIndexes, GL_SHADER_STORAGE_BUFFER, wantIndexes * 4 ) ) {
		glc.outCapacity = 0;
		return false;
	}
	gcgl.BufferData( GL_SHADER_STORAGE_BUFFER, glc.outIndexes.size, NULL, GL_STREAM_DRAW );	// orphan last frame's data
	// Code Modification - GPU Light Culling Crash Fix: a failed command buffer leaves no slots at all
	if ( !R_GpuCompute_EnsureBuffer( glc.commands, GL_SHADER_STORAGE_BUFFER, wantSlots * 20 ) ) {
		gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );
		glc.outCapacity = 0;
		return false;
	}
	// End of Code Modification - GPU Light Culling Crash Fix
	gcgl.BufferData( GL_SHADER_STORAGE_BUFFER, glc.commands.size, NULL, GL_STREAM_DRAW );
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );
	glc.outCapacity = glc.outIndexes.size / 4;
	glc.slotCapacity = glc.commands.size / 20;
	return true;
}

/*
==================
RB_GpuLightCull_CullView

Back end, start of RB_ARB2_DrawInteractions: culls the flagged light surfaces of all lights of the view.
==================
*/
void RB_GpuLightCull_CullView( void ) {
	if ( !r_gpuLightCulling.GetBool() || !backEnd.viewDef ) {
		return;
	}
	glc.pending.SetNum( 0, false );
	GLC_AdvanceFrame();	// Code Modification - GPU Light Culling Crash Fix: before the frame stamps are compared
	for ( const viewLight_t *vLight = backEnd.viewDef->viewLights; vLight; vLight = vLight->next ) {
		GLC_CollectChain( vLight->localInteractions, vLight );
		GLC_CollectChain( vLight->globalInteractions, vLight );
		GLC_CollectChain( vLight->translucentInteractions, vLight );
	}
	if ( !glc.pending.Num() ) {
		return;
	}
	if ( !R_GpuCompute_Available() || !GLC_CreateProgram() ) {
		glc.statFallbacks += glc.pending.Num();
		return;
	}

	int viewDemand = 0;
	for ( int i = 0; i < glc.pending.Num(); i++ ) {
		viewDemand += glc.pending[i].surf->geo->numIndexes;
	}
	if ( !GLC_BeginFrame( viewDemand ) ) {
		glc.statFallbacks += glc.pending.Num();
		return;
	}
	glc.demand += viewDemand;

	// reserve output ranges and write the initial indirect commands of this view in one upload
	const int firstSlot = glc.slotsUsed;
	glc.commandInit.SetNum( 0, false );
	int numDispatch = 0;
	for ( int i = 0; i < glc.pending.Num(); i++ ) {
		const srfTriangles_t *tri = glc.pending[i].surf->geo;
		if ( glc.outUsed + tri->numIndexes > glc.outCapacity || glc.slotsUsed >= glc.slotCapacity ) {
			glc.statFallbacks++;			// drawn with all indexes; next frame's buffers are larger
			glc.pending[i].surf = NULL;
			continue;
		}
		const unsigned int cmd[5] = { 0u, 1u, (unsigned int)glc.outUsed, 0u, 0u };	// count, instances, first index, base vertex, base instance
		for ( int k = 0; k < 5; k++ ) {
			glc.commandInit.Append( cmd[k] );
		}
		glc.outUsed += tri->numIndexes;
		glc.slotsUsed++;
		numDispatch++;
	}
	if ( !numDispatch ) {
		return;
	}
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, glc.commands.buffer );
	gcgl.BufferSubData( GL_SHADER_STORAGE_BUFFER, firstSlot * 20, glc.commandInit.Num() * 4, glc.commandInit.Ptr() );
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );

	const GLint oldProgram = R_GpuCompute_CurrentProgram();
	gcgl.UseProgram( glc.program );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 2, glc.outIndexes.buffer );
	gcgl.BindBufferBase( GL_SHADER_STORAGE_BUFFER, 3, glc.commands.buffer );

	int slot = firstSlot;
	for ( int i = 0; i < glc.pending.Num(); i++ ) {
		const drawSurf_t *surf = glc.pending[i].surf;
		if ( !surf ) {
			continue;
		}
		srfTriangles_t *tri = const_cast<srfTriangles_t *>( surf->geo );
		const idRenderLightLocal *light = glc.pending[i].vLight->lightDef;
		const int mySlot = slot++;
		const int outOffset = (int)glc.commandInit[( mySlot - firstSlot ) * 5 + 2];

		int vertexShift, indexShift;
		if ( !R_GpuCompute_BindWords( 0, tri->ambientCache->vbo, tri->ambientCache->offset, tri->numVerts * (int)sizeof( idDrawVert ), vertexShift )
			|| !R_GpuCompute_BindWords( 1, tri->indexCache->vbo, tri->indexCache->offset, tri->numIndexes * (int)sizeof( glIndex_t ), indexShift ) ) {
			glc.statFallbacks++;	// its command keeps count 0 and is never used
			continue;
		}

		// the same model space values as R_CalcInteractionFacing / R_CalcInteractionCullBits
		idVec3 localLightOrigin;
		R_GlobalPointToLocal( surf->space->modelMatrix, light->globalLightOrigin, localLightOrigin );
		float planes[6][4];
		for ( int p = 0; p < 6; p++ ) {
			idPlane local;
			R_GlobalPlaneToLocal( surf->space->modelMatrix, -light->frustum[p], local );
			planes[p][0] = local[0];
			planes[p][1] = local[1];
			planes[p][2] = local[2];
			planes[p][3] = local[3];
		}
		const float origin[4] = { localLightOrigin.x, localLightOrigin.y, localLightOrigin.z, 1.0f };
		const int numTris = tri->numIndexes / 3;

		gcgl.Uniform1i( glc.locVertexShift, vertexShift );
		gcgl.Uniform1i( glc.locIndexShift, indexShift );
		gcgl.Uniform1i( glc.locNumTris, numTris );
		gcgl.Uniform1i( glc.locNumVerts, tri->numVerts );
		gcgl.Uniform1i( glc.locOutOffset, outOffset );
		gcgl.Uniform1i( glc.locSlot, mySlot );
		gcgl.Uniform1i( glc.locCullFacing, tri->gpuLightCull == GPU_LIGHT_CULL_FACING ? 1 : 0 );
		gcgl.Uniform4fv( glc.locLightOrigin, 1, origin );
		gcgl.Uniform4fv( glc.locPlanes, 6, &planes[0][0] );
		gcgl.DispatchCompute( ( numTris + 63 ) / 64, 1, 1 );

		tri->gpuLightCullFrame = glc.frameId;
		tri->gpuLightCullSlot = mySlot;
		glc.statSurfaces++;
		glc.statIndexes += tri->numIndexes;
	}

	// the indexes and counts are read as index buffer and indirect command by the draws
	gcgl.MemoryBarrier( GL_ELEMENT_ARRAY_BARRIER_BIT | GL_COMMAND_BARRIER_BIT );
	gcgl.UseProgram( oldProgram );
	gcgl.BindBuffer( GL_SHADER_STORAGE_BUFFER, 0 );

	if ( r_showGpuLightCulling.GetBool() && Sys_Milliseconds() - glc.lastStatTime > 1000 ) {
		glc.lastStatTime = Sys_Milliseconds();
		common->Printf( "gpuLightCull: %d surfaces, %d source indexes, %d fallbacks, buffer %d / %d indexes\n",
			glc.statSurfaces, glc.statIndexes, glc.statFallbacks, glc.outUsed, glc.outCapacity );
		glc.statSurfaces = glc.statIndexes = glc.statFallbacks = 0;
	}
}

/*
==================
RB_GpuLightCull_Draw

Draws a flagged light surface from its culled index list. Returns false when it was not culled
this frame; the caller then draws all indexes of the ambient surface (always correct, only slower,
and back faces of the surface may receive some bump mapped light).
==================
*/
bool RB_GpuLightCull_Draw( const srfTriangles_t *tri ) {
	if ( tri->gpuLightCullFrame != glc.frameId || glc.trFrame != tr.frameCount || !glc.commands.buffer ) {
		return false;
	}
	// GPU culling (tr_gpucull.cpp) keeps its command buffer bound between its draws, so the previous
	// indirect binding is restored instead of cleared
	GLint oldIndirect = 0;
	qglGetIntegerv( GL_DRAW_INDIRECT_BUFFER_BINDING, &oldIndirect );
	gcgl.BindBuffer( GL_DRAW_INDIRECT_BUFFER, glc.commands.buffer );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, glc.outIndexes.buffer );
	gcgl.DrawElementsIndirect( GL_TRIANGLES, GL_UNSIGNED_INT, (const void *)( (intptr_t)tri->gpuLightCullSlot * 20 ) );
	gcgl.BindBuffer( GL_DRAW_INDIRECT_BUFFER, (GLuint)oldIndirect );
	// with r_useIndexBuffers 0 the other draws pass client memory indexes and never unbind, so the
	// element array binding must not stay on the culled index buffer
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
	return true;
}

// End of Code Modification - GPU Light Culling
