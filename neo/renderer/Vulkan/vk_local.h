/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// Internal header of the new renderer (renderer/Vulkan/*.cpp only). All GPU work goes through NVRHI,
// which tracks resource states and barriers; only vk_device.cpp talks to Vulkan directly (instance,
// device, swapchain).
//
// Frame model: one NVRHI command list per frame ("frame list"), opened by the first back end command
// and executed at RC_SWAP_BUFFERS. Texture data that the engine hands over while no frame is being
// recorded (level loading) goes into a separate upload list that is executed in front of the next
// frame, or earlier when it grew large. At most VK_MAX_FRAMES frames are in flight.
//
// Image orientation: all render targets are stored top-down (row 0 is the top row, as NVRHI's
// viewport convention expects). OpenGL rectangles (viewport, scissor, glCopyTexSubImage2D,
// glReadPixels) have a bottom-left origin and are converted with VK_GLRectToTopDown(). Textures
// copied from the screen are flipped while copying, so they keep OpenGL's layout (row 0 = bottom)
// that screen texgen and the old materials expect.
#ifndef __VK_LOCAL_H__
#define __VK_LOCAL_H__

#include <nvrhi/nvrhi.h>
#include <vector>	// Code Modification - Vulkan Renderer Particles: particle light lists

#include "renderer/Vulkan/vk_public.h"

const int VK_MAX_FRAMES					= 2;
const int VK_MAX_SWAPCHAIN_IMAGES		= 8;
const int VK_INITIAL_BINDLESS_CAPACITY	= 8192;
// Code Modification - Vulkan Renderer Validation Fix: sampled image slots left for the textures a pass binds next to the bindless table
const int VK_BINDLESS_RESERVE			= 1024;
// End of Code Modification - Vulkan Renderer Validation Fix
// the driver's compiled pipelines, kept between runs (written to fs_savepath)
#define VK_PIPELINE_CACHE_FILE			"vulkan/pipelines.bin"
// Code Modification - Vulkan Renderer Stage 12 Fix: NVRHI's validation layer counts push constants as a
// constant buffer register ("b" slot), so a layout with ConstantBuffer( 0 ) and PushConstants( 0 ) is
// rejected as a duplicate b0 (and the engine then crashes on the null layout). The Vulkan backend ignores
// the push constant slot, so every push constant block uses this otherwise unused slot.
const uint32_t VK_PUSH_CONSTANT_SLOT	= 13;
// End of Code Modification - Vulkan Renderer Stage 12 Fix

// first fit range allocator of the static pools (vk_scene.cpp)
// a range of a pool, in elements
typedef struct {
	uint32_t	first;
	uint32_t	count;
} vkRange_t;

// first fit allocator of element ranges (vertexes or indexes) of a pool
class vkRangeAllocator {
public:
	void		Init( uint32_t capacity );
	bool		Alloc( uint32_t count, vkRange_t &out );
	void		Free( const vkRange_t &range );
	bool		HasRoom( uint32_t count ) const;	// Code Modification - Growing Model Memory
	void		Grow( const vkRange_t &added );	// Code Modification - GPU Skinning: room right after the old capacity
	uint32_t	Used() const { return used; }
	uint32_t	Capacity() const { return capacity; }

private:
	idList<vkRange_t> freeRanges;	// sorted by first, never adjacent
	uint32_t	capacity;
	uint32_t	used;
};

inline void vkRangeAllocator::Init( uint32_t cap ) {
	capacity = cap;
	used = 0;
	freeRanges.Clear();
	vkRange_t all = { 0, cap };
	freeRanges.Append( all );
}

inline bool vkRangeAllocator::Alloc( uint32_t count, vkRange_t &out ) {
	if ( count == 0 ) {
		return false;
	}
	for ( int i = 0; i < freeRanges.Num(); i++ ) {
		vkRange_t &r = freeRanges[i];
		if ( r.count >= count ) {
			out.first = r.first;
			out.count = count;
			r.first += count;
			r.count -= count;
			if ( r.count == 0 ) {
				freeRanges.RemoveIndex( i );
			}
			used += count;
			return true;
		}
	}
	return false;
}

// Code Modification - Growing Model Memory
inline bool vkRangeAllocator::HasRoom( uint32_t count ) const {
	for ( int i = 0; i < freeRanges.Num(); i++ ) {
		if ( freeRanges[i].count >= count ) {
			return true;
		}
	}
	return false;
}
// End of Code Modification - Growing Model Memory

// Code Modification - GPU Skinning
inline void vkRangeAllocator::Grow( const vkRange_t &added ) {
	capacity += added.count;
	used += added.count;	// Free() takes it off again
	Free( added );
}
// End of Code Modification - GPU Skinning

inline void vkRangeAllocator::Free( const vkRange_t &range ) {
	if ( range.count == 0 ) {
		return;
	}
	used -= range.count;
	int i = 0;
	while ( i < freeRanges.Num() && freeRanges[i].first < range.first ) {
		i++;
	}
	freeRanges.Insert( range, i );
	// merge with the next and the previous range
	if ( i + 1 < freeRanges.Num() && freeRanges[i].first + freeRanges[i].count == freeRanges[i + 1].first ) {
		freeRanges[i].count += freeRanges[i + 1].count;
		freeRanges.RemoveIndex( i + 1 );
	}
	if ( i > 0 && freeRanges[i - 1].first + freeRanges[i - 1].count == freeRanges[i].first ) {
		freeRanges[i - 1].count += freeRanges[i].count;
		freeRanges.RemoveIndex( i );
	}
}

/*
================================================================================================

	Device (vk_device.cpp)

================================================================================================
*/

// host visible, persistently mapped buffer chunk for per frame vertices / indexes
typedef struct {
	nvrhi::BufferHandle	buffer;
	byte *				mapped;
	uint64_t			size;
	uint64_t			used;
} vkStreamChunk_t;

// per frame linear allocator of vertex and index data (reset when the frame is known to be finished)
class vkStreamBuffer {
public:
	void				Init( uint64_t chunkSize );
	void				Shutdown();
	void				Reset();
	// copies data and returns the buffer / offset to bind, NULL on failure
	nvrhi::IBuffer *	Alloc( const void *data, uint64_t size, uint64_t align, uint64_t *offset );
	uint64_t			BytesUsed() const;

private:
	idList<vkStreamChunk_t *> chunks;
	int					current;
	uint64_t			chunkSize;
};

typedef struct {
	nvrhi::EventQueryHandle	done;		// signaled when the GPU finished the frame
	bool					submitted;
	vkStreamBuffer			stream;
} vkFrame_t;

typedef struct {
	bool						active;
	void *						window;			// SDL_Window

	nvrhi::DeviceHandle			device;			// validation wrapped when r_vkValidation is set
	nvrhi::CommandListHandle	frameList;		// see the top of this file
	nvrhi::CommandListHandle	uploadList;
	bool						frameOpen;
	bool						uploadOpen;
	uint64_t					uploadBytes;	// bytes recorded into the upload list since it was opened

	// swapchain images wrapped as NVRHI textures (owned by vk_device.cpp's native swapchain)
	int							numSwapImages;
	nvrhi::TextureHandle		swapTextures[VK_MAX_SWAPCHAIN_IMAGES];
	nvrhi::FramebufferHandle	swapFramebuffers[VK_MAX_SWAPCHAIN_IMAGES];
	nvrhi::Format				swapFormat;
	int							hdrOutput;		// Code Modification - HDR Output: 0 = normal monitor, 1 = HDR10, 2 = scRGB
	int							swapWidth, swapHeight;
	int							swapIndex;		// acquired image, -1 = none

	// the "window framebuffer" that the old renderer's commands draw into (vidWidth x vidHeight)
	int							width, height;
	nvrhi::TextureHandle		backColor;		// RGBA8
	nvrhi::TextureHandle		backDepth;		// D24S8 or D32S8
	nvrhi::FramebufferHandle	backFramebuffer;
	nvrhi::Format				depthFormat;

	// frames
	vkFrame_t					frames[VK_MAX_FRAMES];
	int							frameIndex;
	uint64_t					frameSerial;	// serial of the frame being recorded (starts at 1)
	uint64_t					completedSerial;// last frame known to be finished on the GPU

	// GPU time of whole frames (Code Modification - Vulkan Renderer Dynamic Resolution Fix: the sum of the
	// frame's timed spans, vk_graph.cpp), for the dynamic resolution scaler; read when the frame slot is
	// reused, so it lags VK_MAX_FRAMES frames behind
	int							frameListSpan;	// timed span of the open frame list, -1 = none
	uint32_t					maxMicromapLevel;	// Code Modification - Opacity Micromaps: 0 = the device was made without them
	bool						quadOperations;	// Code Modification - Shared Glass Rays: pixels of a 2x2 block can talk to each other
	float						gpuFrameMs;		// last measured frame, 0 = none yet
	float						renderScale;	// dynamic resolution: fraction of the output size rendered (0..1]

	// capabilities (all required by the minimum spec, kept for reporting)
	bool						asyncCompute;	// a compute-only queue exists (r_vkAsyncCompute)
	bool						rayQuery;
	bool						meshShader;
	float						maxAnisotropy;
	// Code Modification - Vulkan Renderer Validation Fix: size of the bindless texture array, below the device's sampled image limits
	int							maxBindlessTextures;
	// End of Code Modification - Vulkan Renderer Validation Fix
	char						deviceName[256];
	char						driverVersion[64];
	char						apiVersion[32];
} vkState_t;

extern vkState_t vkr;

extern idCVar r_vkValidation;
extern idCVar r_vkDevice;
extern idCVar r_vkAsyncCompute;

vkFrame_t &				VK_CurrentFrame( void );
// the frame list, opened on first use in a frame
nvrhi::ICommandList *	VK_FrameList( void );
double					VK_GpuWaitMs( void );		// so far, since it was taken
double					VK_TakeGpuWaitMs( void );	// Code Modification - Benchmark
// where texture uploads go right now: the frame list while a frame is recorded, else the upload list
nvrhi::ICommandList *	VK_UploadList( void );
// counts staged upload bytes and executes the upload list early when it grew large (not during a frame)
void					VK_NoteUpload( uint64_t bytes );
void					VK_WaitIdleChecked( const char *where );	// Code Modification - Vulkan Device Lost: quits with an error on a lost device
// Code Modification - Crash Reports
// marks where the GPU is in a command list; the name must stay valid. Only a lost device reads the marks
void					VK_Checkpoint( nvrhi::ICommandList *cmd, const char *name );
// notes everything the driver tells about a lost device for the crash report, then quits with an error
void					VK_DeviceLost( const char *where );
bool					VK_PollEventQuery( nvrhi::IEventQuery *query, bool *lost );	// false + *lost = true when the device is gone
// End of Code Modification - Crash Reports
// executes everything recorded so far and waits for the GPU (glReadPixels, glFinish, shutdown);
// a frame that was being recorded continues in a fresh frame list
void					VK_SubmitAndWait( void );
// executes what the frame list recorded so far without waiting; the next VK_FrameList() opens a
// fresh one. Used in front of the frame graph so its command lists run after the earlier commands.
void					VK_FlushFrameList( void );
// executes the frame, presents it and advances to the next frame
void					VK_EndFrame( void );
// writes the driver's pipeline cache to VK_PIPELINE_CACHE_FILE
void					VK_SavePipelineCache( void );
// Code Modification - Vulkan Renderer Validation Fix: prints the queued NVRHI / validation layer messages (main thread only)
void					VK_FlushMessages( void );
// End of Code Modification - Vulkan Renderer Validation Fix
// (re)creates the window framebuffer textures for glConfig.vidWidth / vidHeight
void					VK_EnsureBackBuffer( void );
// converts a rectangle with OpenGL's bottom-left origin in a target of the given height
nvrhi::Rect				VK_GLRectToTopDown( int x, int y, int w, int h, int targetHeight );

/*
================================================================================================

	OpenGL texture emulation and the bindless texture table (vk_glemu.cpp)

================================================================================================
*/

// sampler indexes of the shared sampler array (set 0, binding 128): filter * 9 + wrapS * 3 + wrapT
enum {
	VKR_FILTER_NEAREST,
	VKR_FILTER_LINEAR,			// no mipmaps
	VKR_FILTER_TRILINEAR,
	VKR_FILTER_ANISOTROPIC,
	VKR_NUM_FILTERS
};
enum {
	VKR_WRAP_REPEAT,
	VKR_WRAP_CLAMP,				// clamp to edge
	VKR_WRAP_BORDER,				// clamp to transparent black
	VKR_NUM_WRAPS
};
const int VK_NUM_SAMPLERS = VKR_NUM_FILTERS * VKR_NUM_WRAPS * VKR_NUM_WRAPS;
// Code Modification - Vulkan Renderer Stage 12: linear filtering, clamped (filter * 9 + wrap s * 3 + wrap t)
const int VK_SAMPLER_LINEAR_CLAMP = VKR_FILTER_LINEAR * VKR_NUM_WRAPS * VKR_NUM_WRAPS + VKR_WRAP_CLAMP * VKR_NUM_WRAPS + VKR_WRAP_CLAMP;

typedef struct {
	int		slot;				// index into the bindless texture table
	int		sampler;			// index into the sampler array
	bool	cube;
	bool	is3D;
} vkTextureRef_t;

void					VK_GLEmu_Init( void );
void					VK_GLEmu_Shutdown( void );
// installs the emulated / no-op qgl entry points
void					VK_GLEmu_InstallProcs( void );
// texture of a GL texture name; unknown names give the white texture
vkTextureRef_t			VK_GetTexture( unsigned int texnum );
vkTextureRef_t			VK_WhiteTexture( bool cube );
// Code Modification - Vulkan Renderer Particles: a renderer owned texture (scene depth copy, particle light)
// in the bindless table; key 0..VK_GLEMU_EXTERNAL_KEYS-1 names the user, a new texture takes a new slot
const int				VK_GLEMU_EXTERNAL_KEYS = 4;
int						VK_GLEmu_ExternalSlot( int key, nvrhi::ITexture *texture );
// End of Code Modification - Vulkan Renderer Particles
// the bindless table and the sampler array (bound as set 1 and as part of set 0)
nvrhi::IBindingLayout *	VK_BindlessLayout( void );
nvrhi::IDescriptorTable * VK_BindlessTable( void );
nvrhi::ISampler *		VK_Sampler( int index );
// bindless slots freed by redefined textures are reused once the frames that used them finished
void					VK_GLEmu_FrameFinished( uint64_t completedSerial );

/*
================================================================================================

	Back end (vk_backend.cpp)

================================================================================================
*/

void					VK_Backend_Init( void );
void					VK_Backend_Shutdown( void );
// draws src (top-down render target) into a texture region keeping OpenGL's row order (see above)
void					VK_Backend_CopyToTexture( nvrhi::ITexture *dst, int dstLevel, int dstFace, int dstX, int dstY,
												  nvrhi::ITexture *src, int srcX, int srcY, int w, int h );
// presents backColor into the acquired swapchain image (gamma applied), then ImGui draws on top
void					VK_Backend_Present( nvrhi::ICommandList *cmd, int swapIndex );

// shader byte code (vk_shaders.cpp, generated SPIR-V from renderer/Vulkan/shaders)
typedef struct {
	const char *			name;
	const unsigned int *	code;
	size_t					size;
} vkShaderBinary_t;
// Code Modification - Packed Vertexes: + packedInput, the variant of a vertex shader for vertexes from the scene pools
const vkShaderBinary_t *VK_FindGeneratedShader( const char *name );
const vkShaderBinary_t *VK_FindShaderBinary( const char *name, bool packedInput = false );
void					VK_LatchVertexFormat( void );	// when the device starts, before any shader is made
uint32_t				VK_SceneVertexBytes( void );	// one vertex in the scene's pools
// End of Code Modification - Packed Vertexes

// creates the stage pipelines the given material can need, so they don't compile mid game
void					VK_Backend_PrecompileMaterial( const idMaterial *material );
// Code Modification - Vulkan Renderer Stage 6: what the forward interaction pass shares with the stage draws
// OpenGL clip space transform of a surface with the depth hacks (the stage and forward vertex shaders)
void					VK_Backend_SurfaceMVP( const drawSurf_t *surf, float mvp[16] );
// draws a surface of the current view with a pipeline whose set 0 holds one volatile constant buffer
// (written with the uniforms) and set 1 the bindless table; false when nothing was drawn
bool					VK_Backend_DrawSurfaceWith( const drawSurf_t *surf, nvrhi::IGraphicsPipeline *pipeline,
													nvrhi::IBindingSet *set0, nvrhi::IBuffer *volatileCB,
													const void *uniforms, size_t uniformBytes, bool needSkyCoords );
// depth bias of a material's polygon offset: an index for pipeline keys, and its values
int						VK_Backend_DepthBiasIndex( float polygonOffset );
void					VK_Backend_GetDepthBias( int index, float *factor, float *units );
// a material cull type in the current view (mirrors swap the culled side)
nvrhi::RasterCullMode	VK_Backend_CullMode( int cullType );
// idDrawVert input layout: position, st, normal, color, sky coordinates (stream 1), tangents (5, 6)
// Code Modification - Packed Vertexes: does the surface draw from the scene pools, with packed vertexes? Then the pipeline must, too
nvrhi::IInputLayout *	VK_Backend_StageInput( bool packed );
bool					VK_Backend_PackedSurface( const drawSurf_t *surf, bool needSkyCoords );
// End of Code Modification - Packed Vertexes
const viewDef_t *		VK_Backend_View( void );
// Code Modification - Glass Reflections: top left corner of the scene in the framebuffer; the pixels a surface may touch
void					VK_Backend_SceneViewport( float *minX, float *minY );
bool					VK_Backend_SurfaceRect( const drawSurf_t *surf, nvrhi::Rect &rect );
// End of Code Modification - Glass Reflections
// true while the view whose results the next frame reuses is drawn (the first main 3D view of the frame);
// subviews and GUI 3D views go through the same passes but keep the frame history untouched
bool					VK_Backend_IsHistoryView( void );
// End of Code Modification - Vulkan Renderer Stage 6

/*
================================================================================================

	Frame graph (vk_graph.cpp)

	A frame is a list of passes. Each pass records its own command list; the lists are recorded in
	parallel on the job system (r_vkParallelRecording) and then submitted in the order the passes were
	added. Passes go to one of two queues:

	  VKQ_GRAPHICS  the main chain (culling, visibility buffer, materials, lighting, post, UI)
	  VKQ_ASYNC     work that can overlap it (TLAS build, light grid, GI, particle simulation). It runs on
	                a compute-only queue when the GPU has one (r_vkAsyncCompute), else on the graphics
	                queue in submission order, which gives the same results.

	Order on one queue is the submission order. Across queues a pass must name what it waits for with
	DependsOn(); the graph inserts the semaphore wait. NVRHI places all barriers inside a list.

	Rules for pass record functions (they may run on worker threads, see framework/JobSystem.h):
	- only record into the given command list; no Printf, Mem_Alloc, cvar writes, file system, or engine
	  state changes. Prepare everything on the main thread before VK_Graph_Execute().
	- a volatile constant buffer belongs to one pass (NVRHI versions it per command list).
	- textures and buffers shared between passes are created with keepInitialState = true and an
	  initialState, so every list starts and ends with them in a known state.

================================================================================================
*/

typedef enum {
	VKQ_GRAPHICS,
	VKQ_ASYNC
} vkQueue_t;

typedef void ( *vkPassFunc_t )( nvrhi::ICommandList *cmd, void *data );

void					VK_Graph_Init( void );
void					VK_Graph_Shutdown( void );
// Code Modification - Half Resolution Particles (vk_halfres.cpp)
void					VK_HalfRes_Shutdown( void );
bool					VK_HalfRes_BeginView( nvrhi::ICommandList *cmd, nvrhi::ITexture *sceneDepth, const nvrhi::Rect &view );
void					VK_HalfRes_Clear( nvrhi::ICommandList *cmd );
nvrhi::IFramebuffer *	VK_HalfRes_Framebuffer( void );
nvrhi::ITexture *		VK_HalfRes_Depth( void );
void					VK_HalfRes_Composite( nvrhi::ICommandList *cmd, const nvrhi::Rect &rect, const float *projection );
// End of Code Modification - Half Resolution Particles
// starts collecting the passes of one graph execution (one per rendered view)
void					VK_Graph_Begin( void );
// adds a pass and returns its handle
int						VK_Graph_AddPass( const char *name, vkQueue_t queue, vkPassFunc_t func, void *data );
// pass may only start once mustFinish (an earlier pass on the other queue) finished
void					VK_Graph_DependsOn( int pass, int mustFinish );
// Code Modification - Async BLAS Builds: an async pass whose time the frame has to wait for as far as the graphics passes beside it are
// shorter; the dynamic resolution counts that part
void					VK_Graph_CountAsync( int pass );
// End of Code Modification - Async BLAS Builds
// records all passes and submits them after the commands the frame list recorded so far
void					VK_Graph_Execute( void );
// frame timing for the dynamic resolution scaler (called by vk_device.cpp)
// Code Modification - Vulkan Renderer Dynamic Resolution Fix: timed spans of the frame's GPU work
int						VK_Graph_TakeSpan( const char *name = "frame list (forward, post, 2D)" );	// Code Modification - Vulkan Renderer Pass Times: named for r_vkPassTimes
int						VK_Graph_TakeDetailSpan( const char *name );	// Code Modification - Benchmark: outside the frame's sum, -1 unless somebody measures
void					VK_Graph_BeginSpan( nvrhi::ICommandList *cmd, int span );
void					VK_Graph_EndSpan( nvrhi::ICommandList *cmd, int span );
// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
void					VK_Graph_FrameSlotReused( int frameIndex );
// Code Modification - Benchmark: the clusters and instances that survived the culling of a finished frame
void					VK_Graph_AddSceneStats( int clusters, int instances );
void					VK_Graph_AddCopiedBytes( uint64_t bytes );
// times a part of the frame list while pass times are being measured (nothing happens otherwise)
class vkDetailTimer {
public:
	explicit vkDetailTimer( const char *name ) {
		span = VK_Graph_TakeDetailSpan( name );
		if ( span >= 0 ) {
			VK_Graph_BeginSpan( VK_FrameList(), span );
		}
	}
	~vkDetailTimer() {
		if ( span >= 0 ) {
			VK_Graph_EndSpan( VK_FrameList(), span );
		}
	}
private:
	int		span;
};
// End of Code Modification - Benchmark
// resolution of a view of the given output size this frame (dynamic resolution applied)
void					VK_Graph_RenderSize( int outputWidth, int outputHeight, int *width, int *height );

/*
================================================================================================

	GPU scene (vk_scene.cpp)

	Everything the GPU-driven passes read about the world: geometry pools, one instance per drawn
	surface with its current and previous transform, and the visible instance list of the culling
	pass. Static geometry (vertex cache blocks that live longer than a frame) is copied once into
	device local pools and stays there until the engine frees the block; frame temporary geometry
	(CPU deforms) goes into a per frame dynamic pool.

================================================================================================
*/

// mirrors of the shader structures in shaders/scene.glsl (std430)
typedef struct {
	uint32_t	firstVertex;	// in the pool selected by flags
	uint32_t	numVerts;
	uint32_t	firstIndex;
	uint32_t	numIndexes;
	float		boundsMin[3];
	uint32_t	flags;			// VK_GEOMETRY_*
	float		boundsMax[3];
	uint32_t	firstMeshlet;	// in the meshlet pool (VK_GEOMETRY_LINEAR: unused)
	uint32_t	numMeshlets;	// clusters: meshlets, or linear runs of VK_LINEAR_TRIS triangles
	uint32_t	numFullMeshlets;	// Code Modification - Cluster LOD
	uint32_t	firstBounds;	// Code Modification - Posed Clusters: VK_GEOMETRY_POSED_CLUSTERS
	uint32_t	restVertex;		// VK_Decals_RestVertex()
} vkGpuGeometry_t;

const uint32_t VK_GEOMETRY_DYNAMIC		= 1;	// in this frame's dynamic pool, not the static pool
const uint32_t VK_GEOMETRY_LINEAR		= 2;	// no meshlets (dynamic geometry, full meshlet pool)
const uint32_t VK_GEOMETRY_POSED_CLUSTERS	= 8;	// Code Modification - Posed Clusters: the clusters' bounds follow the pose, vk_poseclusters.cpp
const uint32_t VK_GEOMETRY_CLUSTER_LOD	= 4;	// Code Modification - Cluster LOD: holds coarser versions of its pieces too

const int VK_MESHLET_MAX_VERTS			= 64;
const int VK_MESHLET_MAX_TRIS			= 124;
const int VK_LINEAR_TRIS				= 64;

typedef struct {
	uint32_t	vertexOffset;	// into the meshlet vertex pool
	uint32_t	triangleOffset;	// into the meshlet triangle pool (one uint per triangle)
	uint32_t	vertexCount;
	uint32_t	triangleCount;
	float		sphere[4];		// object space center, radius
	float		coneApex[4];
	float		coneAxisCutoff[4];
	// Code Modification - Cluster LOD: the piece this cluster is a version of, and the coarser one that replaces it
	float		lodSphere[4];
	float		parentSphere[4];
	float		lodError;		// object space units; negative = full detail
	float		parentError;	// huge = nothing coarser exists
	uint32_t	lodPad[2];
	// End of Code Modification - Cluster LOD
} vkGpuMeshlet_t;

typedef struct {
	uint32_t	instance;
	uint32_t	meshlet;		// cluster index within the instance's geometry
} vkGpuCluster_t;

float VK_WeaponFovScale( const viewDef_t *view );	// Code Modification - Weapon FOV (vk_backend.cpp)

// per view constants of the GPU-driven passes (std140); mirrors ViewConstants in shaders/scene.glsl
typedef struct {
	float		viewProj[16];		// column major, world to Vulkan clip space
	float		prevViewProj[16];
	float		viewOrigin[4];
	float		frustum[5][4];
	float		renderSize[4];		// width, height, 1 / width, 1 / height
	float		hzbSize[4];			// mip 0 width, height, mips, weapon FOV clip scale (Code Modification - Weapon FOV)
	uint32_t	counts[4];			// instances, cluster capacity per list, frame number, VIS_FLAG_* bits
	float		clipPlane[4];		// Code Modification - Vulkan Renderer Stage 6: world space mirror plane, (0,0,0,1) when unused
	float		lodParms[4];		// Code Modification - Cluster LOD: pixels per unit at distance 1 / allowed pixels
} vkViewConstants_t;

typedef struct {
	float		model[12];		// rows 0..2 of the object to world matrix
	float		prevModel[12];	// last frame's, for velocity (equals model for new instances)
	uint32_t	geometry;		// index into the geometry table of this frame
	uint32_t	material;		// material decl index
	uint32_t	flags;			// VK_INSTANCE_*
	uint32_t	entity;			// render entity index + 1, 0 = world / none
	uint32_t	persistentId;	// stable across frames, indexes the last frame visibility bits
	uint32_t	alphaTexture;	// perforated: bindless slot | sampler << 24
	float		alphaRef;		// perforated: alpha test reference
	uint32_t	area;			// Code Modification - Light Reach: the area of the level this is the geometry of + 1, 0 = anything else
	// Code Modification - Alpha Textures: perforated: the alpha tested stage's texture matrix (s and t rows)
	float		alphaMatrix[2][4];
	// End of Code Modification - Alpha Textures
} vkGpuInstance_t;

const uint32_t VK_INSTANCE_OPAQUE		= 1;
const uint32_t VK_INSTANCE_PERFORATED	= 2;	// alpha tested
const uint32_t VK_INSTANCE_TRANSLUCENT	= 4;
const uint32_t VK_INSTANCE_WEAPON		= 8;	// weapon depth hack (own field of view / depth range)
const uint32_t VK_INSTANCE_MODEL_HACK	= 16;	// model depth hack
const uint32_t VK_INSTANCE_NO_SHADOWS	= 32;
const uint32_t VK_INSTANCE_TWO_SIDED	= 64;
const uint32_t VK_INSTANCE_BACK_SIDED	= 128;
// Code Modification - Vulkan Renderer Stage 4: which pass draws the instance.
const uint32_t VK_INSTANCE_VISBUFFER	= 256;	// opaque / alpha tested: visibility buffer and material passes
const uint32_t VK_INSTANCE_DECAL		= 512;	// lit decal: blended into the G-buffer by the decal pass
// End of Code Modification - Vulkan Renderer Stage 4
// Code Modification - Vulkan Renderer Stage 5: a shadow caster outside the view, only in the ray tracing world
const uint32_t VK_INSTANCE_RT_ONLY		= 1024;
const uint32_t VK_INSTANCE_CASTS_SHADOWS	= 2048;	// in a light's caster list this frame
// End of Code Modification - Vulkan Renderer Stage 5
// Code Modification - Vulkan Renderer Polygon Offset Fix: material with polygonOffset (overlay meshes, coplanar detail), pulled towards
// the eye in the visibility buffer like glPolygonOffset did in the old renderer
const uint32_t VK_INSTANCE_POLYGON_OFFSET	= 4096;
// Code Modification - Depth Reuse: a later pass draws it with an equal depth test (glow stages, fog), or its depth isn't
// the visibility buffer's (weapon, polygon offset): VK_FillDepth still rasterizes it into the view's depth buffer
const uint32_t VK_INSTANCE_OWN_DEPTH	= 8192;
// End of Code Modification - Depth Reuse
// End of Code Modification - Vulkan Renderer Polygon Offset Fix
// Code Modification - Glass Reflections: collected for the glass rays only (viewDef_t::reflectionSurfs), always with
// VK_INSTANCE_RT_ONLY; the second one shadows the reflected room
const uint32_t VK_INSTANCE_GLASS_ONLY	= 262144;
const uint32_t VK_INSTANCE_NOT_MIRRORED	= 131072;	// glass rays pass through it
const uint32_t VK_INSTANCE_GLASS_SHADOW	= 524288;
// Code Modification - Lumen GI: seen by the bounce light's rays although it is off screen; shadows the bounce light's lights
const uint32_t VK_INSTANCE_GI_WORLD		= 1048576;
const uint32_t VK_INSTANCE_GI_SHADOW	= 2097152;
// End of Code Modification - Lumen GI
// End of Code Modification - Glass Reflections
// Code Modification - Alpha Textures: a lit two sided material: a second instance draws the other side in the same plane
// (idMaterial::ShouldCreateBackSides), rays skip the one that faces away
const uint32_t VK_INSTANCE_BACK_TWIN	= 32768;
// End of Code Modification - Alpha Textures
// Code Modification - Decals On Characters: an animated mesh; only decals of its own entity (blood overlays) may paint
// it, not the level's (decal.frag).
const uint32_t VK_INSTANCE_ANIMATED		= 65536;
// End of Code Modification - Decals On Characters
// what the decal volumes need to know about the surface (vk_decals.cpp)
const uint32_t VK_INSTANCE_NO_DECALS	= 4194304;	// noOverlays
const uint32_t VK_INSTANCE_LEVEL		= 8388608;	// geometry of the level itself, not of an entity
const uint32_t VIS_FLAG_NO_OCCLUSION	= 1;	// ViewConstants counts[3]: r_vkOcclusionCulling 0
// Code Modification - Vulkan Renderer Stage 6: subviews and GUI 3D views (shaders/scene.glsl)
const uint32_t VIS_FLAG_MIRROR			= 2;	// the view matrix mirrors: screen winding flips
const uint32_t VIS_FLAG_NO_HISTORY		= 4;	// do not write the visibility the next frame reads
// End of Code Modification - Vulkan Renderer Stage 6

// Code Modification - Vulkan Renderer Stage 4 ////////////////////////////////////////////////////////
// The material inputs of one instance (std430, 16 byte aligned): the textures, colors and texture
// matrices of its first bump / diffuse / specular interaction, its PBR data and one emissive stage, with
// the shader registers of this frame already evaluated. Mirrors Surface in shaders/scene.glsl.
typedef struct {
	uint32_t	flags;				// VK_SURFACE_*
	uint32_t	diffuseTexture;		// bindless slot | sampler << 24 (black when missing)
	uint32_t	bumpTexture;		// flat normal map when missing
	uint32_t	specularTexture;	// black when missing
	uint32_t	emissiveTexture;
	uint32_t	pbrTexture;			// ORM: occlusion, roughness, metalness (white when missing)
	float		roughness;			// < 0: from the ORM map
	float		metalness;			// < 0: from the ORM map
	float		diffuseColor[4];
	float		specularColor[4];
	float		emissiveColor[4];
	float		diffuseMatrix[2][4];	// s, t rows: dot( row.xy, st ) + row.w
	float		bumpMatrix[2][4];
	float		specularMatrix[2][4];
	float		emissiveMatrix[2][4];
	// Code Modification - Vulkan Renderer Stage 12: blend layers (BlendLayers.h), VK_SURFACE_BLEND only
	float		layerScale[4];		// st scale of layer 1-3, w = number of layers
	uint32_t	layerTextures[9];	// bump, diffuse, specular of layer 1, 2, 3
	float		blendContrast;
	// End of Code Modification - Vulkan Renderer Stage 12
	// Code Modification - Vulkan Renderer Stage 12: skin subsurface scattering (vk_sss.cpp), VK_SURFACE_SSS only
	uint32_t	sssTexture;			// subsurfaceMap, diffuse texture space
	uint32_t	sssParms;			// unorm16 strength | unorm16 width / 4 << 16
	// virtual texturing: page table region and texture index | max level << 4 | layers << 8 | log2( pages ) << 12
	uint32_t	vtBase;
	uint32_t	vtInfo;
	uint32_t	wetness;			// Code Modification - Wet Rooms: unorm16 water on floors | unorm16 on walls << 16
	uint32_t	sheen;				// Code Modification - Living Flesh: unorm16 wet film on flesh and eyes
	// End of Code Modification - Vulkan Renderer Stage 12
} vkGpuSurface_t;
typedef char vkGpuSurfaceSizeCheck_t[sizeof( vkGpuSurface_t ) == 288 ? 1 : -1];	// Code Modification - Vulkan Renderer Stage 12: std430 size of Surface

const uint32_t VK_SURFACE_LIT				= 1;	// has interaction stages
const uint32_t VK_SURFACE_PBR				= 2;	// pbrMap / pbrParms
const uint32_t VK_SURFACE_EMISSIVE			= 4;	// emissiveTexture is used
const uint32_t VK_SURFACE_VERTEX_COLOR		= 8;	// diffuse / specular modulated by the vertex color
const uint32_t VK_SURFACE_INVERSE_VERTEX_COLOR = 16;	// ... by one minus the vertex color
const uint32_t VK_SURFACE_EMISSIVE_VERTEX_COLOR = 32;	// emissive modulated by the vertex color
const uint32_t VK_SURFACE_BLEND				= 64;	// Code Modification - Vulkan Renderer Stage 12: painted blend layers
// Code Modification - Vulkan Renderer Stage 12: skin subsurface scattering (vk_sss.cpp)
const uint32_t VK_SURFACE_SSS				= 128;	// writes the scattering mask (G-buffer params.ba)
const uint32_t VK_SURFACE_SSS_TONE			= 256;	// only skin colored diffuse texels scatter
const uint32_t VK_SURFACE_VT				= 512;	// virtual textured (vtBase / vtInfo)
// Code Modification - Glass Reflections: a filled record of an off screen instance; GI still takes it as a neutral grey
const uint32_t VK_SURFACE_RT_ONLY			= 2048;
// End of Code Modification - Glass Reflections
const uint32_t VK_SURFACE_SCREEN			= 4096;	// Code Modification - Glowing Screens
const uint32_t VK_SURFACE_ADDS				= 8192;	// a decal that lightens what is below and never covers it (R_DecalAdds)
const uint32_t VK_SURFACE_ADDS_LINEAR		= 16384;	// ... in amounts of light (r_vkLinearLight)
const uint32_t VK_SURFACE_WET				= 1024;	// Code Modification - Wet Surfaces: a clear liquid (decalTransmittance)
// End of Code Modification - Vulkan Renderer Stage 12
// End of Code Modification - Vulkan Renderer Stage 4 /////////////////////////////////////////////////

typedef struct {
	int			numInstances;
	int			numGeometries;
	int			numPersistentIds;
	int			numMeshlets;		// in the static pool
	int			visibleInstances;	// read back from the culling pass, VK_MAX_FRAMES frames late
	int			numDecals;			// Code Modification - Vulkan Renderer Stage 4: lit decal instances
	int			numScreens;			// Code Modification - Glowing Screens
	int			numShadowOnly;		// Code Modification - Vulkan Renderer Stage 5: casters outside the view
	uint64_t	staticPoolBytes;
	uint64_t	dynamicPoolBytes;
} vkSceneStats_t;

void					VK_Scene_Init( void );
void					VK_Scene_Shutdown( void );
// builds the instances of a view and adds the scene upload pass to the graph; returns that pass, -1 when
// the view has nothing to draw
int						VK_Scene_BuildView( const viewDef_t *view );
int						VK_Scene_NumInstances( void );
int						VK_Scene_PersistentIdCapacity( void );
// buffers of the current view, for the passes that follow the culling pass
nvrhi::IBuffer *		VK_Scene_Instances( void );
nvrhi::IBuffer *		VK_Scene_Geometries( void );
nvrhi::IBuffer *		VK_Scene_Meshlets( void );
nvrhi::IBuffer *		VK_Scene_MeshletVertices( void );
nvrhi::IBuffer *		VK_Scene_MeshletTriangles( void );
nvrhi::IBuffer *		VK_Scene_StaticVertices( void );
nvrhi::IBuffer *		VK_Scene_StaticIndexes( void );
nvrhi::IBuffer *		VK_Scene_DynamicVertices( void );
nvrhi::IBuffer *		VK_Scene_DynamicIndexes( void );
// Code Modification - Vulkan Renderer Stage 4: material inputs (one vkGpuSurface_t per instance) and
// the push constants of decal.glsl
typedef struct {
	uint32_t	instance;
	float		depthAlpha;
	float		depthBeta;
	float		depthTolerance;
	float		depthScale;
	uint32_t	join;		// decal_id.frag: the decal's number
	float		pad[2];
} vkDecalParms_t;
typedef struct {
	uint32_t	instance;
	uint32_t	firstIndex;	// within the geometry
	uint32_t	numIndexes;
} vkDecalDraw_t;
// the lit decal instances, in draw order
nvrhi::IBuffer *		VK_Scene_Surfaces( void );
// the surface of a decal volume. filter: its only stage is an unlit one that multiplies; true = by one minus the texture
bool					VK_Scene_DecalSurface( const idMaterial *material, const float *registers, bool filter, vkGpuSurface_t &out );
const std::vector<uint32_t> &	VK_Scene_DecalInstances( void );
const std::vector<const srfTriangles_t *> &	VK_Scene_DecalMeshes( void );	// of the same
// Code Modification - Joined Decals: this many at the end of the list are wet decals that merge (R_DecalJoins)
int								VK_Scene_NumJoinedDecals( void );
int								VK_Scene_NumTransmittingDecals( void );	// Code Modification - Decal Transmittance: the last ones of those
// End of Code Modification - Joined Decals
const std::vector<vkGpuGeometry_t> &	VK_Scene_GeometryTable( void );
const std::vector<vkGpuInstance_t> &	VK_Scene_InstanceTable( void );
bool					VK_Scene_HasScreens( void );	// Code Modification - Glowing Screens
const viewEntity_t *	VK_Scene_InstanceSpace( int instance );	// Code Modification - Quake 4 Vulkan
// End of Code Modification - Vulkan Renderer Stage 4
const vkSceneStats_t &	VK_Scene_Stats( void );
vkSceneStats_t &			VK_Scene_MutableStats( void );	// the visibility buffer fills in the visible count
// Code Modification - Vulkan Renderer Stage 5: the ambient stage of a surface that the material pass took
// as its emissive (-1: none); the forward ambient passes skip it so it isn't added twice
int						VK_Scene_EmissiveStage( const drawSurf_t *surf );
// true when the surface is drawn by the visibility buffer and material passes
bool					VK_Scene_IsVisBufferSurface( const drawSurf_t *surf );
// static geometry slot of a geometry table entry (-1: dynamic), for the BLAS cache
int						VK_Scene_GeometrySlot( int geometry );
uint64_t				VK_Scene_GeometryRefitKey( int geometry );	// Code Modification - Animated Geometry
uint64_t				VK_Scene_GeometryRefitVersion( int geometry );	// Code Modification - Kept Pose Streaming
// Code Modification - Mesh LOD: a simplified level's geometry gives slot | level << VK_SLOT_LOD_SHIFT (its
// BLAS is a separate static one); levels go up to VK_SLOT_MAX_LODS
const int VK_SLOT_LOD_SHIFT = 24;
const int VK_SLOT_MAX_LODS = 6;
// End of Code Modification - Mesh LOD
// End of Code Modification - Vulkan Renderer Stage 5	// the visibility buffer fills in the visible count

/*
================================================================================================

	Visibility buffer (vk_visbuffer.cpp)

	Two phase GPU-driven occlusion culling and the visibility buffer raster:
	  1. cull: instances visible last frame -> frustum / cone culled clusters
	  2. raster those clusters (mesh shaders): depth + 32 bit ID per pixel
	  3. HZB from that depth
	  4. cull: every instance against the HZB (its visibility for the next frame); the ones not drawn in 1
	     -> clusters, each tested against the HZB too
	  5. raster those
	The ID is cluster entry << 7 | triangle; the material pass reconstructs everything from it.

================================================================================================
*/

void					VK_VisBuffer_Init( void );
void					VK_VisBuffer_Shutdown( void );
// adds the culling, raster and HZB passes of a view to the graph (after VK_Scene_BuildView)
void					VK_VisBuffer_AddPasses( const viewDef_t *view, int scenePass );
// r_vkShowVisBuffer: draws the IDs as colors into the window framebuffer
void					VK_VisBuffer_DrawDebug( nvrhi::ICommandList *cmd );
// Code Modification - Depth Reuse: copies the visibility buffer's depth into the view's depth buffer; false = not possible, the
// caller rasterizes every surface as before
bool					VK_VisBuffer_DepthToView( nvrhi::ICommandList *cmd );
// true: the copy holds the depth of view->drawSurfs[index], which needs no drawing for it
bool					VK_Scene_DepthInVisBuffer( int index );
bool					VK_Lighting_CanComposite( void );	// VK_Lighting_Composite will draw this view
// End of Code Modification - Depth Reuse
nvrhi::ITexture *		VK_VisBuffer_IDs( void );
nvrhi::ITexture *		VK_VisBuffer_Depth( void );
nvrhi::ITexture *		VK_VisBuffer_HZB( void );		// of the history view only
void					VK_VisBuffer_HzbSize( int size[3] );	// used part of the first level, levels
nvrhi::IBuffer *		VK_VisBuffer_Clusters( void );
nvrhi::IBuffer *		VK_VisBuffer_ViewConstants( void );
// Code Modification - Vulkan Renderer Stage 4
bool					VK_VisBuffer_HasView( void );	// this frame's passes were added
void					VK_VisBuffer_RenderSize( int *width, int *height );
void					VK_VisBuffer_ViewportRect( int rect[4] );	// top down, in the window framebuffer
// End of Code Modification - Vulkan Renderer Stage 4
// Code Modification - Vulkan Renderer Stage 5: the view's world to Vulkan clip space matrix (column major)
void					VK_ViewProjection( const viewDef_t *view, float out[16] );
// End of Code Modification - Vulkan Renderer Stage 5
// Code Modification - Vulkan Renderer Stage 4

/*
================================================================================================

	Materials (vk_material.cpp)

	Compute material evaluation from the visibility buffer into the G-buffer:
	  1. classify: 8x8 tiles -> per material type tile lists, VRCS shading rate per tile
	  2. one indirect dispatch per material type: reconstruct the pixel's triangle, interpolate its
	     attributes with analytic gradients, evaluate the material (once per VRCS group), write the
	     G-buffer and per pixel motion vectors
	  3. decals: lit decal geometry into premultiplied accumulation targets
	  4. G-buffer update: blends the decals into the G-buffer
	G-buffer (window sized, rendered in the top left area like the visibility buffer):
	  albedo RGBA8 (rgb, occlusion), normal RG16 (octahedral, world), specular RGBA8 (rgb, roughness),
	  params RGBA8 (metalness, shading model), emissive R11G11B10F, motion RG16F (uv now - uv last frame)

================================================================================================
*/

void					VK_Material_Init( void );
void					VK_Material_Shutdown( void );
// adds the material, decal and G-buffer update passes (after VK_VisBuffer_AddPasses)
void					VK_Material_AddPasses( const viewDef_t *view );
// after the lighting passes: measures the view for the next frame's VRCS rates
void					VK_Material_AddDetailPass( nvrhi::ITexture *litImage );
// r_vkShowGBuffer
void					VK_Material_DrawDebug( nvrhi::ICommandList *cmd );
nvrhi::ITexture *		VK_Material_GBuffer( int index );	// VK_GBUFFER_*
// Code Modification - Vulkan Renderer Stage 5: per pixel view distance (clip w, R32F), unaffected by depth
// hacks: the lighting passes reconstruct world positions from it
nvrhi::ITexture *		VK_Material_ViewDepth( void );
bool					VK_Material_HasView( void );
nvrhi::ITexture *		VK_Material_TileRates( void );
// set 0 of the material passes, for others that change the G-buffer. Its whole push constant block has to be set
nvrhi::IBindingLayout *	VK_Material_Layout( void );
nvrhi::IBindingSet *	VK_Material_Set( void );
size_t					VK_Material_PushBytes( void );

// Decal volumes (vk_decals.cpp)
void					VK_Decals_Init( void );
void					VK_Decals_Shutdown( void );
void					VK_Decals_BeginView( const viewDef_t *view );
uint32_t				VK_Decals_RestVertex( const srfTriangles_t *tri );
void					VK_Decals_AddPasses( const viewDef_t *view );
uint64_t				VK_Decals_RayAddress( void );
void					VK_DecalUnproject( const float viewProj[16], float rows[3][4] );	// DecalPosition() in decals_common.glsl

// The level's own decals by number (vk_level_decals.cpp)
void					VK_LevelDecals_Init( void );
void					VK_LevelDecals_Shutdown( void );
void					VK_LevelDecals_AddPass( const viewDef_t *view, const vkDecalParms_t &parms, std::vector<vkDecalDraw_t> &draws, size_t numStacked );
// End of Code Modification - Vulkan Renderer Stage 5

enum {
	VK_GBUFFER_ALBEDO,
	VK_GBUFFER_NORMAL,
	VK_GBUFFER_SPECULAR,
	VK_GBUFFER_PARAMS,
	VK_GBUFFER_EMISSIVE,
	VK_GBUFFER_MOTION,
	VK_GBUFFER_COUNT
};
// End of Code Modification - Vulkan Renderer Stage 4

// Code Modification - Vulkan Renderer Stage 5 ////////////////////////////////////////////////////////
/*
================================================================================================

	Ray tracing world (vk_raytrace.cpp)

	Hardware ray tracing (ray queries) for shadows now, GI and reflections later.
	  * BLAS: one per static geometry slot, built the first time the slot is seen and kept until the
	    vertex cache frees it; per frame geometry (CPU skinning, deforms) gets a fast build every frame.
	  * TLAS: rebuilt every frame from the view's instances plus the shadow casters outside the view, on
	    the async compute queue when there is one. Instance custom index = scene instance index.
	Masks: VK_RT_MASK_SHADOW for shadow casters, VK_RT_MASK_VISIBLE for everything (GI, reflections).

================================================================================================
*/

const uint32_t VK_RT_MASK_SHADOW		= 1;
const uint32_t VK_RT_MASK_VISIBLE		= 2;
// Code Modification - Vulkan Renderer Stage 7b: solid surfaces (opaque and alpha tested, not the view
// weapon or depth hacked models) for particle collisions; translucent surfaces, particles included, are
// only VK_RT_MASK_VISIBLE.
const uint32_t VK_RT_MASK_SOLID			= 4;
// Code Modification - Quake 4 Vulkan: shadow casters that are world geometry; lights with
// renderLight_t::q4.noDynamicShadows (VK_LIGHT_WORLD_SHADOWS) trace only these
const uint32_t VK_RT_MASK_WORLD_SHADOW	= 8;
// End of Code Modification - Quake 4 Vulkan
// Code Modification - Glass Reflections: what glass mirrors (everything solid but the view weapon), and what only shadows
// the lights inside the mirror image
const uint32_t VK_RT_MASK_GLASS			= 16;
const uint32_t VK_RT_MASK_GLASS_SHADOW	= 32;
// Code Modification - Lumen GI: r_vkGIMode 1: what the bounce light is made of (solid surfaces on screen and the
// collected surroundings; not the view weapon, not translucent surfaces and particles, which VK_RT_MASK_VISIBLE has),
// and what shadows the lights around the view
const uint32_t VK_RT_MASK_GI_WORLD		= 64;
const uint32_t VK_RT_MASK_GI_SHADOW		= 128;
// End of Code Modification - Lumen GI
// End of Code Modification - Glass Reflections

void					VK_RT_Init( void );
void					VK_RT_Shutdown( void );
// the vertex cache freed a static geometry slot: its BLAS goes once the GPU can't use it anymore
void					VK_RT_FreeSlot( int slot );
// adds the BLAS and TLAS build passes of this view; returns the TLAS pass (-1: no TLAS this frame)
int						VK_RT_AddPasses( int scenePass );
// Code Modification - Ray Tracing Memory: vk_blascompact.cpp shrinks the static BLASes after they are built
bool					VK_RT_ReplaceStaticBlas( int key, nvrhi::rt::IAccelStruct *from, nvrhi::rt::IAccelStruct *to );	// to NULL: only ask if from is still in use
bool					VK_BlasCompact_Enabled( void );
void					VK_BlasCompact_Add( int key, nvrhi::rt::IAccelStruct *as );
void					VK_BlasCompact_Free( int key );
void					VK_BlasCompact_Keep( nvrhi::rt::IAccelStruct *as );	// Code Modification - Opacity Micromaps
void					VK_BlasCompact_BeginView( void );
bool					VK_BlasCompact_EndView( void );
void					VK_BlasCompact_Record( nvrhi::ICommandList *cmd );
void					VK_BlasCompact_Print( void );
void					VK_BlasCompact_Shutdown( void );
// End of Code Modification - Ray Tracing Memory
// Code Modification - Opacity Micromaps: vk_micromap.cpp, slot is what VK_Scene_GeometrySlot() returns
void					VK_Micromap_Init( void );
void					VK_Micromap_Shutdown( void );
void					VK_Micromap_Free( int slot );
void					VK_Micromap_BeginView( void );
enum vkMicromapUse_t { VK_MICROMAP_NONE, VK_MICROMAP_USE, VK_MICROMAP_IGNORE };	// IGNORE: the BLAS holds one for another picture
vkMicromapUse_t			VK_Micromap_Instance( int slot, const vkGpuInstance_t &inst, const vkGpuGeometry_t &geo, bool &rebuild );
bool					VK_Micromap_Attach( int slot, nvrhi::rt::GeometryDesc &geometry );
bool					VK_Micromap_HasWork( void );
void					VK_Micromap_Record( nvrhi::ICommandList *cmd );
void					VK_Micromap_Print( void );
float					VK_Scene_SlotTexCoordArea( int slot );		// mean of the slot's triangles, 1 = the whole picture
nvrhi::ITexture *		VK_GLEmu_SlotTexture( int slot );			// what a bindless slot shows
// End of Code Modification - Opacity Micromaps
nvrhi::rt::IAccelStruct *	VK_RT_TLAS( void );		// null until the first build

/*
================================================================================================

	Lighting (vk_lighting.cpp)

	Direct lighting of the G-buffer:
	  1. light list: every stage of every view light (Doom 3 light shaders: projection and falloff
	     images, texture matrices, shader parms), built on the CPU
	  2. light tiles: 16x16 pixel tiles collect the lights whose screen rectangle and depth range touch them
	  3. SSDO: screen space directional occlusion at half resolution (bent normal + visibility), blurred
	  4. deferred lighting (compute): per pixel, the tile's lights with ray traced shadows, Doom 3's
	     interaction model or GGX for PBR materials, SSDO contact shadows, plus emissive -> HDR image
	  5. composite of the lit image into the view (frame list, after the graph)

================================================================================================
*/

// one light stage (std430); mirrors Light in shaders/lighting_common.glsl
typedef struct {
	float		projectS[4];		// world space planes: s, t, q of the projection image
	float		projectT[4];
	float		projectQ[4];
	float		falloff[4];			// r of the falloff image
	float		origin[4];			// xyz: globalLightOrigin, w: radius of the lamp (Code Modification - Lamp Sizes)
	float		color[4];			// rgb: stage color * light scale, w: shafts (Turning Fans, viewLight_t::shafts)
	uint32_t	projectionTexture;	// bindless slot | sampler << 24
	uint32_t	falloffTexture;
	uint32_t	flags;				// VK_LIGHT_*
	uint32_t	pad;				// Code Modification - Lumen GI: which light and stage this is, the same every frame (CPU only)
	int32_t		rect[4];			// render pixels: x1, y1, x2, y2 (inclusive, top down)
	float		depthRange[2];		// min, max view distance of the light volume
	uint32_t	areas[2];			// Code Modification - Light Reach: viewLight_t::reachAreas
	// Code Modification - Light Volume Bounds: the projection planes before the stage's texture matrix (LightContains)
	float		volumeS[4];
	float		volumeT[4];
	// End of Code Modification - Light Volume Bounds
} vkGpuLight_t;

const uint32_t VK_LIGHT_AMBIENT			= 1;	// ambient light shader: no normal, no specular, no shadow
const uint32_t VK_LIGHT_NO_SHADOWS		= 2;
const uint32_t VK_LIGHT_NO_SPECULAR		= 4;
const uint32_t VK_LIGHT_PARALLEL		= 8;
const uint32_t VK_LIGHT_WORLD_SHADOWS	= 32;	// Code Modification - Quake 4 Vulkan: only world geometry casts shadows
// Code Modification - Shadow Memory: bits 27 to 31 are the light's bit in the shadow masks of a tile
const uint32_t VK_LIGHT_HAS_SLOT		= 1u << 26;
const uint32_t VK_LIGHT_SLOT_SHIFT		= 27;
// End of Code Modification - Shadow Memory

// Code Modification - Fill Light Shadows: only the direct light on surfaces looks at it, for all others it is a light without shadows
const uint32_t VK_LIGHT_FILL_SHADOWS	= 256;
const uint32_t VK_LIGHT_HELD			= 128;	// Code Modification - Own Shadow: carried by the player
const uint32_t VK_LIGHT_FLASHLIGHT		= 64;	// Code Modification - Flashlight Beam: the player's, for whoever has to pick lights

// Code Modification - Lamp Sizes: the radius that soft shadows of this light use (r_vkLampSizes, r_vkShadowSoftness)
float					VK_LampRadius( const viewLight_t *vLight );
// Code Modification - Flashlight Beam: the picture a light stage throws (r_vkFlashlightBeam)
idImage *				VK_LightStageImage( const viewLight_t *vLight, idImage *image );
// Code Modification - Linear Light: r_vkLinearLight
bool					VK_LinearLight( void );

void					VK_Lighting_Init( void );
void					VK_Lighting_Shutdown( void );
// adds the light tile, SSDO and lighting passes (after VK_Material_AddPasses)
void					VK_Lighting_AddPasses( const viewDef_t *view, int tlasPass );
// Ambient occlusion with rays (vk_rtao.cpp, r_vkRTAO), into the image the screen space version fills otherwise.
// False: it is off or can't run
typedef struct {
	nvrhi::IBuffer *			lightingConstants;
	nvrhi::rt::IAccelStruct *	tlas;			// NULL when there is no ray tracing world
	int							tlasPass;
	nvrhi::ITexture *			output;			// R8, half the render resolution
	int							renderWidth, renderHeight;
} vkRTAOInputs_t;

void					VK_RTAO_Init( void );
void					VK_RTAO_Shutdown( void );
bool					VK_RTAO_AddPass( const viewDef_t *view, const vkRTAOInputs_t &in );
// draws the lit image into the view's area of the window framebuffer; false when there was none
bool					VK_Lighting_Composite( nvrhi::ICommandList *cmd );
// Code Modification - Vulkan Renderer Stage 6: the TLAS of this view's shadow rays (an empty one when the
// view has none: *real is false then); NULL when the lighting passes didn't run
nvrhi::rt::IAccelStruct *	VK_Lighting_FrameTlas( bool *real );
// End of Code Modification - Vulkan Renderer Stage 6
// Code Modification - Glass Reflections
nvrhi::IBuffer *		VK_Lighting_Constants( void );
nvrhi::ITexture *		VK_Lighting_LitImage( void );
void					VK_Lighting_RenderSize( int *width, int *height );
// End of Code Modification - Glass Reflections
// End of Code Modification - Vulkan Renderer Stage 5 /////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Stage 6 ////////////////////////////////////////////////////////
/*
================================================================================================

	Forward lighting of translucent surfaces (vk_forward.cpp)
	The light interactions of the view lights' translucent surfaces, drawn additively on the frame list
	after the lit image (the old renderer's translucent interaction passes, with ray traced shadows).

================================================================================================
*/
void					VK_Forward_Init( void );
void					VK_Forward_Shutdown( void );
void					VK_Forward_DrawTranslucentInteractions( const viewDef_t *view );
// End of Code Modification - Vulkan Renderer Stage 6 /////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Stage 7 ////////////////////////////////////////////////////////
/*
================================================================================================

	Global illumination and volumetric fog (vk_gi.cpp)

	World light grid, irradiance volumes (DDGI), world radiance cache, final gather to 2 band SH with
	denoise and temporal accumulation, froxel volumetric fog. The lighting module adds the passes after
	its light tile pass, reads the GI in the deferred lighting pass and applies the fog in its composite.

================================================================================================
*/

// world bounds of a light (std430); mirrors LightBounds in shaders/light_grid.comp, one per vkGpuLight_t
typedef struct {
	float		mins[4];
	float		maxs[4];
} vkLightBounds_t;

typedef struct {
	nvrhi::IBuffer *			lightingConstants;	// LightingConstants (binding 256), uploaded by the light tile pass
	nvrhi::IBuffer *			lights;				// vkGpuLight_t list
	const vkLightBounds_t *		bounds;
	int							numLights;
	// Code Modification - Lumen GI
	int							numWorldLights;		// lights after numLights that don't reach into the view
	const vkGpuLight_t *		lightList;			// the CPU's copy of lights, numLights + numWorldLights
	nvrhi::ITexture *			litImage;			// r_vkShowGI draws over it
	// End of Code Modification - Lumen GI
	nvrhi::rt::IAccelStruct *	tlas;				// the frame's TLAS or an empty one
	bool						tlasReal;
	bool						shadows;			// r_vkShadows
	int							tlasPass;
	int							lightTilePass;
	int							renderWidth, renderHeight;
} vkGIInputs_t;

void					VK_GI_Init( void );
void					VK_GI_Shutdown( void );
// the targets the lighting module binds (GI result at gather resolution, fog volume)
void					VK_GI_EnsureTargets( void );
// adds the GI world, fog and gather passes; returns the pass the deferred lighting waits for, -1 for none
int						VK_GI_AddPasses( const viewDef_t *view, const vkGIInputs_t &in );
bool					VK_GI_Active( void );				// this view has a GI result
void					VK_GI_AddDebugPass( void );			// Code Modification - Lumen GI: r_vkShowGI, after the lit image is complete
int						VK_GI_Load( void );					// Code Modification - Lumen GI: r_vkGIAuto: 0 full, 1 fewer rays, 2 fewest
bool					VK_Graph_ResolutionHeld( void );	// Code Modification - Lumen GI: a benchmark wants equal work every frame
bool					VK_GI_BounceOpen( void );			// this view's bounce light gets no ambient occlusion on top (r_vkGIContact)
int						VK_GI_Mode( void );					// Code Modification - Lumen GI: r_vkGIMode of this view
nvrhi::ITexture *		VK_GI_Irradiance( int channel );	// 0..2: SH of red, green, blue; 3: gather guide
int						VK_GI_GatherScale( void );
// fog of this view: params = near, far, slices, enabled
bool					VK_GI_Fog( float params[4] );
nvrhi::ITexture *		VK_GI_FogVolume( void );
// Code Modification - Vulkan Renderer Stage 8: what the reflections share with the GI world
void					VK_GI_WorldItems( nvrhi::BindingSetDesc &desc );	// GI constants, surfaces, volumes, radiance cache
int						VK_GI_WorldPassHandle( void );		// the pass that shades the radiance cache, -1 for none
bool					VK_GI_VolumesValid( void );			// the irradiance volumes hold light
// End of Code Modification - Vulkan Renderer Stage 8
// Code Modification - Vulkan Renderer Particles: the light table entry of a lit particle surface of the
// current view (bindless slot of the table, entry index); false when the surface isn't lit
bool					VK_GI_ParticleLight( const drawSurf_t *surf, int &slot, int &index );
float					VK_GI_ParticleLightMin( void );
// End of Code Modification - Vulkan Renderer Particles
// End of Code Modification - Vulkan Renderer Stage 7 /////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Stage 7b ///////////////////////////////////////////////////////
/*
================================================================================================

	Particle collisions (vk_particles.cpp)

================================================================================================
*/

void					VK_Particles_Init( void );
void					VK_Particles_Shutdown( void );
// once per frame, in the first 3D view with a TLAS: the collision pass of the particles the front end
// registered this frame (vk_particles.h)
void					VK_Particles_AddPasses( int tlasPass );
// the collided vertexes of a registered particle surface this frame; false: draw tri's own vertexes
bool					VK_Particles_Geometry( const srfTriangles_t *tri, nvrhi::IBuffer **buffer, uint64_t *offset );
// End of Code Modification - Vulkan Renderer Stage 7b ////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////////////
/*
================================================================================================

	Embers of burning bodies (vk_embers.cpp)

================================================================================================
*/

void					VK_Embers_Init( void );
void					VK_Embers_Shutdown( void );
// the main view: births on the CPU, the GPU simulation pass; the draw after the view's shader passes
void					VK_Embers_AddPasses( const viewDef_t *view );
void					VK_Embers_Draw( void );
// vk_backend.cpp: additive world space quads with the stage program, color scaled by brightness
void					VK_Backend_DrawGlowQuads( nvrhi::IBuffer *vertexes, nvrhi::IBuffer *indexes, uint32_t numIndexes,
											   idImage *image, float brightness );
// the capsule shaped glow texture of the embers and sparks
idImage *				VK_GlowCapsule( void );
// buffers for count glow quads: simulation records, the vertexes the simulation writes, the fixed indexes
bool					VK_GlowQuadBuffers( uint32_t count, uint32_t recordStride, const char *name,
											nvrhi::BufferHandle &records, nvrhi::BufferHandle &vertexes, nvrhi::BufferHandle &indexes );

// a point light that a particle effect gives off this frame (embers, spark bursts); VK_BuildLightList adds
// them to the view's light list after the level's lights
typedef struct {
	idVec3					origin;
	idVec3					color;
	float					radius;
	bool					shadows;
} vkParticleLight_t;
void					VK_Embers_Lights( const viewDef_t *view, std::vector<vkParticleLight_t> &out );

/*
================================================================================================

	GPU sparks (vk_sparks.cpp)

================================================================================================
*/

void					VK_Sparks_Init( void );
void					VK_Sparks_Shutdown( void );
// the main view: the live sparks of this frame's emitters, their flight pass after the TLAS build
void					VK_Sparks_AddPasses( const viewDef_t *view, int tlasPass );
void					VK_Sparks_Draw( void );
void					VK_Sparks_Lights( const viewDef_t *view, std::vector<vkParticleLight_t> &out );

// Lights of flying sparks (vk_spark_lights.cpp). A leader is a spark that carries a light for itself and its
// neighbors: a particle of a stage, or a spark of vk_sparks.cpp (no stage) launched from origin with velocity.
typedef struct {
	uint64_t				key;		// the same in every frame of its flight
	const idParticleStage *	stage;
	particleGen_t			gen;
	idVec3					origin;		// launch, or the entity of the stage
	idMat3					axis;
	idVec3					velocity;
	idVec3					accel;
	float					age;		// seconds
	float					life;
	int						sparks;		// that it stands for
} vkSparkLeader_t;
bool					VK_SparkLights_Wanted( void );
void					VK_SparkLights_AddLeader( const vkSparkLeader_t &leader );
void					VK_SparkLights_Lights( std::vector<vkParticleLight_t> &out );
void					VK_Sparks_AddLeaders( void );
// End of Code Modification - Vulkan Renderer Particles ///////////////////////////////////////////////

// Code Modification - Volumetric Gas /////////////////////////////////////////////////////////////////
/*
================================================================================================

	Smoke, steam, dust and fire as live gas (vk_gas.cpp, vk_gas_effects.cpp)

================================================================================================
*/

void					VK_Gas_Init( void );
void					VK_Gas_InitCommands( void );
void					VK_Gas_Shutdown( void );
// the main view, after the lighting passes: the simulation step, the ray march and the smoke's shadows
void					VK_Gas_AddPasses( const viewDef_t *view );
// lays the gas over the lit scene (frame list, before the translucent surfaces)
void					VK_Gas_Composite( nvrhi::ICommandList *cmd );
bool					VK_Gas_SpriteParms( float parms[4] );	// dims what is behind the smoke (stage.frag)
void					VK_Gas_DrawEmbers( void );
void					VK_Gas_FogItems( nvrhi::BindingSetDesc &desc );	// what fog_inject.comp reads of it
const void *			VK_Gas_FogKey( void );		// changes when those do
float					VK_Graph_GasMs( void );		// GPU time of the "gas" passes of the last finished frame
nvrhi::IBuffer *		VK_Lighting_Lights( void );	// this view's vkGpuLight_t list
// End of Code Modification - Volumetric Gas //////////////////////////////////////////////////////////

// Code Modification - GPU Blood Fluid ////////////////////////////////////////////////////////////////
/*
================================================================================================

	3D blood on the graphics card (vk_fluid.cpp). framework/fluid/FluidGpu.h has what the fluid's thread calls.

================================================================================================
*/

namespace fluid { struct GpuRegion; }

void					VK_Fluid_Init( void );
void					VK_Fluid_Shutdown( void );
// the main view, once per frame: simulates and makes the surface a later frame shows
void					VK_Fluid_AddPasses( void );
// the scene, per view: size of the surface this frame shows, its pieces, and the copy into the scene's buffers
bool					VK_Fluid_BeginView( uint32_t *numVerts, uint32_t *numIndexes );
const struct fluid::GpuRegion *VK_Fluid_FindRegion( uint32_t key );
void					VK_Fluid_CopySet( nvrhi::ICommandList *cmd, nvrhi::IBuffer *verts, uint32_t firstVert,
							nvrhi::IBuffer *indexes, uint32_t firstIndex );
float					VK_Graph_FluidMs( void );	// GPU time of the "blood" passes of the last finished frame
// End of Code Modification - GPU Blood Fluid /////////////////////////////////////////////////////////

// Code Modification - GPU Deformation ////////////////////////////////////////////////////////////////
/*
================================================================================================

	Wind deformation of sway / flutter materials (vk_deform.cpp)

================================================================================================
*/

void					VK_Deform_Init( void );
void					VK_Deform_Shutdown( void );
bool					VK_Deform_Wanted( const idMaterial *material );
float					VK_Deform_MaxOffset( const idMaterial *material );
// the GPU scene, per view: start, a job per deformed copy, buffers on the main thread, the dispatch in
// the scene upload pass
void					VK_Deform_BeginView( void );
void					VK_Deform_AddJob( const idMaterial *material, const float modelMatrix[16], const idBounds &bounds,
							uint32_t staticFirst, uint32_t dynamicFirst, uint32_t count );
void					VK_Deform_PrepareView( const viewDef_t *view, nvrhi::IBuffer *staticVertices, nvrhi::IBuffer *dynamicVertices );
void					VK_Deform_Record( nvrhi::ICommandList *cmd );
// End of Code Modification - GPU Deformation /////////////////////////////////////////////////////////

// Code Modification - GPU Skinning (vk_skin.cpp) ////////////////////////////////////////////////////
void					VK_Skin_Init( void );
void					VK_Skin_Shutdown( void );
// the GPU scene, per view, like the wind deformation above
void					VK_Skin_BeginView( void );
bool					VK_Skin_Accept( const srfTriangles_t *tri );
void					VK_Skin_AddJob( const srfTriangles_t *tri, uint32_t dynamicFirst );
void					VK_Skin_PrepareView( nvrhi::IBuffer *dynamicVertices );
void					VK_Skin_Record( nvrhi::ICommandList *cmd );
int						VK_Skin_ViewSurfaces( void );
uint64_t				VK_Skin_PoolBytes( void );
uint64_t				VK_Skin_UsedBytes( void );
// vk_scene.cpp: where this view has the posed vertexes and the drawn indexes of a surface, false = it has none
bool					VK_Scene_PosedMesh( const drawSurf_t *surf, uint32_t &firstVertex, uint32_t &firstIndex, uint32_t &numIndexes );
// the vertexes of a surface for the CPU, posed now when the graphics card was going to do it
const void *			VK_SurfaceVertexes( const srfTriangles_t *tri );
// End of Code Modification - GPU Skinning ///////////////////////////////////////////////////////////

// Code Modification - Mesh LOD //////////////////////////////////////////////////////////////////////
/*
================================================================================================

	Simplified levels of far away meshes (vk_meshlod.cpp)

================================================================================================
*/

void					VK_Lod_Init( void );
void					VK_Lod_Shutdown( void );
void					VK_Lod_FreeSlot( int slot );
void					VK_Lod_BeginView( const viewDef_t *view );
// a simplified index list (in the static index pool, relative to the slot's first vertex) whose error stays under
// r_vkLodPixels at the surface's distance; false = draw the original. lod is 1 for the first simplified level.
bool					VK_Lod_Select( const drawSurf_t *surf, int slot, const idBounds &localBounds, const void *verts, int numVerts,
							const void *indexes, int numIndexes, int &lod, uint32_t &firstIndex, uint32_t &count );
// Code Modification - Cheaper Monsters: the same for an animated mesh that has no static slot because its vertexes
// are streamed every frame: list points at the level's indexes in CPU memory (valid until the next view)
bool					VK_Lod_SelectStreamed( const drawSurf_t *surf, const idBounds &localBounds, const void *verts, int numVerts,
							const void *indexes, int numIndexes, int &lod, const uint32_t *&list, uint32_t &count );
// End of Code Modification - Cheaper Monsters
int						VK_Lod_Surfaces( void );
// the static index pool of the GPU scene (vk_scene.cpp), for the simplified levels
bool					VK_Scene_AllocIndexes( const uint32_t *indexes, uint32_t count, vkRange_t &range );
void					VK_Scene_FreeIndexes( const vkRange_t &range );
// End of Code Modification - Mesh LOD ///////////////////////////////////////////////////////////////

// Code Modification - Texture Relief ////////////////////////////////////////////////////////////////
/*
================================================================================================

	Real geometry from textures (vk_relief.cpp, renderer/ReliefMesh.cpp)

================================================================================================
*/

// meshlets of a mesh, offsets relative to its own lists (vk_scene.cpp); any thread
typedef struct {
	std::vector<vkGpuMeshlet_t>	meshlets;
	std::vector<uint32_t>		verts;
	std::vector<uint32_t>		tris;		// 3 packed 8 bit local indexes
} vkMeshletData_t;
void					VK_ComputeMeshlets( const void *drawVerts, size_t numVerts, const uint32_t *indexes, size_t numIndexes, vkMeshletData_t &out, size_t stride = sizeof( idDrawVert ) );
// one cluster of a mesh with all it needs for culling, appended to out; any thread
void					VK_AppendMeshlet( const void *drawVerts, size_t stride, size_t numVerts, const unsigned int *clusterVerts, unsigned int numClusterVerts,
							const unsigned char *clusterTris, unsigned int numTris, vkMeshletData_t &out );

// Code Modification - Cluster LOD (vk_clusterlod.cpp)
// Code Modification - Posed Clusters
typedef struct {
	vkRange_t	meshlets, verts, tris;
} vkMeshletRanges_t;
bool					VK_Scene_AddMeshlets( const vkMeshletData_t &data, vkMeshletRanges_t &ranges );	// false = the pools are full
void					VK_Scene_FreeMeshlets( const vkMeshletRanges_t &ranges );	// at once: no frame in flight may use them
void					VK_PoseClusters_Init( void );
void					VK_PoseClusters_Shutdown( void );
void					VK_PoseClusters_Clear( void );
void					VK_PoseClusters_BeginView( void );
bool					VK_PoseClusters_Use( const srfTriangles_t *tri, int lod, const uint32_t *indexes, uint32_t numIndexes, uint64_t poseKey, uint64_t version,
							uint32_t firstVertex, vkGpuGeometry_t &g );
void					VK_PoseClusters_PrepareView( nvrhi::IBuffer *dynamicVertices );
void					VK_PoseClusters_Record( nvrhi::ICommandList *cmd );
nvrhi::IBuffer *		VK_PoseClusters_Bounds( void );
int						VK_PoseClusters_ViewJobs( void );
// End of Code Modification - Posed Clusters
void					VK_ClusterLod_Init( void );
void					VK_ClusterLod_Shutdown( void );
bool					VK_ClusterLod_Wanted( const drawSurf_t *surf, int numIndexes );
// queues the plain meshlets, then the levels if wanted; ticket names the slot's current mesh (slots are reused)
void					VK_ClusterLod_Request( int slot, uint32_t ticket, const idDrawVert *verts, int numVerts, const uint32_t *indexes, int numIndexes, bool levels );
void					VK_ClusterLod_Cancel( uint32_t ticket );
// render thread, once per frame: hands finished ones to VK_Scene_SetMeshlets
void					VK_ClusterLod_Collect( void );
float					VK_ClusterLod_ViewScale( const viewDef_t *view, int renderWidth );
bool					VK_ClusterLod_Enabled( void );
void					VK_Scene_SetMeshlets( int slot, uint32_t ticket, const vkMeshletData_t &data, uint32_t numFullMeshlets );
// End of Code Modification - Cluster LOD
// a mesh of its own in the static pools, not tied to a vertex cache block; -1 = no room
int						VK_Scene_AddStaticMesh( const void *drawVerts, uint32_t numVerts, const uint32_t *indexes, uint32_t numIndexes,
							const vkMeshletData_t &meshlets, const idBounds &bounds );
void					VK_Scene_FreeStaticMesh( int slot );
bool					VK_Scene_StaticMeshRanges( int slot, vkRange_t &vertexes, vkRange_t &indexes );
bool					VK_Scene_StaticSurface( const drawSurf_t *surf, const void *indexes, vkRange_t &vertexes, vkRange_t &indexRange );	// Code Modification - Static Surface Reuse

void					VK_Relief_Init( void );
void					VK_Relief_Shutdown( void );
uint32_t				VK_Relief_PoolTriangles( void );	// room the scene's static pools need for it
// first view of a frame: finished meshes replace the ones they were made for
void					VK_Relief_BeginFrame( void );
void					VK_Relief_BeginView( const viewDef_t *view, bool historyView );
// the static slot of the surface's relief mesh, -1 = draw the original
int						VK_Relief_Slot( const drawSurf_t *surf, const idBounds &localBounds, const void *verts, const void *indexes );
void					VK_Relief_EndView( void );			// hands new work to the background threads
// the slot VK_Relief_Slot gave this view for the vertexes of a surface (also of its light interactions), -1 = none
int						VK_Relief_DrawnSlot( const drawSurf_t *surf );
float					VK_Relief_DecalTolerance( void );	// deepest relief of the view
void					VK_Relief_EndLevelLoad( void );	// waits for the height fields and caches them
// End of Code Modification - Texture Relief /////////////////////////////////////////////////////////

// Code Modification - GPU Ray Queries ////////////////////////////////////////////////////////////////
/*
================================================================================================

	Batched gameplay ray queries (vk_rayqueries.cpp)

================================================================================================
*/

void					VK_RayQueries_Init( void );
void					VK_RayQueries_Shutdown( void );
// once per frame, in the first 3D view with a TLAS: the batch of queued rays
void					VK_RayQueries_AddPasses( int tlasPass );
// after the graph of that view was submitted
void					VK_RayQueries_AfterExecute( void );
// End of Code Modification - GPU Ray Queries /////////////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Stage 8 ////////////////////////////////////////////////////////
/*
================================================================================================

	Reflections (vk_reflections.cpp)

================================================================================================
*/

typedef struct {
	nvrhi::IBuffer *			lightingConstants;	// LightingConstants (binding 256)
	nvrhi::ITexture *			litImage;			// read by the screen space reflections, the result is added to it
	nvrhi::ITexture *			ssdo;				// blurred SSDO (specular occlusion)
	nvrhi::rt::IAccelStruct *	tlas;
	bool						tlasReal;
	int							tlasPass;
	int							renderWidth, renderHeight;
} vkReflectionInputs_t;

void					VK_Reflections_Init( void );		// after VK_GI_Init
void					VK_Reflections_Shutdown( void );
// adds the probe capture and reflection passes after the deferred lighting; returns the reflection pass, -1 for none
int						VK_Reflections_AddPasses( const viewDef_t *view, const vkReflectionInputs_t &in );
// Code Modification - Glass Reflections: constants (258), probe cubes (26) and infos (27); true when the reflections of
// the current view filled them in with valid probes. The items are there either way, once the probes exist.
bool					VK_Reflections_ProbeItems( nvrhi::BindingSetDesc &desc );

/*
================================================================================================

	Real-time reflections on glass (vk_glass.cpp, the front end's part is GlassReflections.cpp)

================================================================================================
*/

void					VK_Glass_Init( void );				// after VK_Reflections_Init
void					VK_Glass_Shutdown( void );
// before the translucent surfaces of a view that was lit
void					VK_Glass_BeginView( const viewDef_t *view, bool lit );
// draws the traced reflection of a glass surface with a stage's blend bits, tint and vertex color mode; false: nothing
// drawn, the caller draws the original stage. stage NULL: glass without a reflection stage.
// window: the surface is drawn whole, with the refracted picture behind it, dirt and frosted edges
// (after VK_Glass_WindowReady() agreed)
bool					VK_Glass_Draw( const drawSurf_t *surf, const shaderStage_t *stage, float polygonOffset, bool window );
bool					VK_Glass_WindowReady( const drawSurf_t *surf );
// End of Code Modification - Glass Reflections
// End of Code Modification - Vulkan Renderer Stage 8 /////////////////////////////////////////////////

// Code Modification - Vulkan Renderer Stage 12: skin subsurface scattering (vk_sss.cpp)
void					VK_SSS_Init( void );
void					VK_SSS_Shutdown( void );
// blurs the skin pixels of the main view's lit image; returns the last pass, -1 when off
int						VK_SSS_AddPasses( const viewDef_t *view, nvrhi::ITexture *litImage, int renderWidth, int renderHeight );
// End of Code Modification - Vulkan Renderer Stage 12

// Code Modification - Vulkan Renderer Stage 12: virtual texturing (vk_vt.cpp, VirtualTexture.cpp)
const uint32_t VK_VT_FEEDBACK		= 1;	// write the page requests of this view
const uint32_t VK_VT_SHOW_LEVELS	= 2;	// vt_showLevels tint
typedef struct {
	float		cache[4];			// padded / size, border / size, page / size, trilinear
	uint32_t	cacheTextures[4];	// texture codes of the diffuse, normal, specular, ORM cache layers
	uint32_t	feedbackWidth;
	uint32_t	feedbackScale;
	float		lodBias;
	uint32_t	flags;				// VK_VT_*
} vkVTViewParms_t;
void					VK_VT_Init( void );
void					VK_VT_Shutdown( void );
uint32_t				VK_VT_TableBase( int index );
nvrhi::IBuffer *		VK_VT_TableBuffer( void );
nvrhi::IBuffer *		VK_VT_FeedbackBuffer( void );
// a virtual textured surface is in this frame's scene (feedback is only written then)
void					VK_VT_NoteSurface( void );
// streams in what earlier feedback asked for, uploads the page tables and fills the view's parameters
void					VK_VT_BeginView( bool historyView, int renderWidth, int renderHeight, vkVTViewParms_t &out );
int						VK_VT_RecordSlot( void );
void					VK_VT_ClearFeedback( nvrhi::ICommandList *cmd );
void					VK_VT_CopyFeedback( nvrhi::ICommandList *cmd, int slot );

// Code Modification - Texture Streaming: MIP feedback of the material passes (vk_stream.cpp)
void					VK_Stream_Init( void );
void					VK_Stream_Shutdown( void );
nvrhi::IBuffer *		VK_Stream_FeedbackBuffer( void );
// push constant flags of the material passes for this view (0 = no feedback); polls finished readbacks
uint32_t				VK_Stream_BeginView( bool historyView );
void					VK_Stream_ClearFeedback( nvrhi::ICommandList *cmd );	// before the material passes
void					VK_Stream_CopyFeedback( nvrhi::ICommandList *cmd );	// after them
// End of Code Modification - Texture Streaming
// End of Code Modification - Vulkan Renderer Stage 12

/*
================================================================================================

	Resolve and post-processing (vk_post.cpp)

================================================================================================
*/

// Code Modification - Vulkan Renderer Stage 9 ////////////////////////////////////////////////////////
void					VK_Post_Init( void );
void					VK_Post_Shutdown( void );
// before the view's passes: true when the view goes through the post chain. Then the view is drawn at render
// resolution into VK_Post_SceneRect() and its projection matrix carries this frame's jitter.
bool					VK_Post_BeginView( const viewDef_t *view, bool historyView );
// Code Modification - Peace Light: a dark look cvar as this view's level shows it. former = its value before the dark look
float					VK_Look_Value( const viewDef_t *view, float value, float former );
// contrast and exposure that the view will get, and r_vkDarkShine: for KeepShine() in reflect_common.glsl
void					VK_Look_Shine( const viewDef_t *view, float shine[4] );
bool					VK_Post_Active( void );
nvrhi::ITexture *		VK_Post_TonedView( int rect[4] );	// Code Modification - HDR Output: this frame's tone mapped 3D view, NULL = none
void					VK_Post_SceneRect( int rect[4] );	// top down, in the window framebuffer
// after all of the view's surfaces: temporal upscale and the post chain into the view's area
void					VK_Post_Resolve( nvrhi::ICommandList *cmd, const viewDef_t *view, bool lit );
// Code Modification - FSR Upscaling: AMD FSR 3.1's upscaler in place of our own (vk_fsr.cpp, r_vkFSR)
void					VK_Fsr_Shutdown( void );
float					VK_Fsr_Scale( void );		// largest render resolution per axis, 0 when off
float					VK_Fsr_TextureDetail( void );	// size of an output pixel in render pixels, for the current view
bool					VK_Fsr_BeginView( int renderWidth, int renderHeight, int outWidth );
void					VK_Fsr_KeepSolidScene( nvrhi::ICommandList *cmd );
void					VK_Fsr_MaskTranslucent( nvrhi::ICommandList *cmd );
bool					VK_Fsr_Upscale( nvrhi::ICommandList *cmd, const viewDef_t *view, nvrhi::ITexture *output, int outWidth, int outHeight,
							const float jitter[2], const float previousJitter[2], float frameTime, bool reset );
// End of Code Modification - FSR Upscaling
// End of Code Modification - Vulkan Renderer Stage 9 /////////////////////////////////////////////////

/*
================================================================================================

	Path tracer (vk_pathtracer.cpp)

================================================================================================
*/

// Code Modification - Vulkan Renderer Stage 10 ///////////////////////////////////////////////////////
typedef struct {
	nvrhi::IBuffer *			lightingConstants;	// LightingConstants (binding 256)
	nvrhi::IBuffer *			lights;				// this view's light list (the world light grid indexes it)
	nvrhi::ITexture *			litImage;			// written instead of the deferred lighting pass
	nvrhi::rt::IAccelStruct *	tlas;
	bool						tlasReal;
	int							tlasPass;
	int							giPass;				// the GI world pass (light grid, volumes, radiance cache)
	int							renderWidth, renderHeight;
	const float *				invRows;			// Code Modification - Path Reuse: 3 x 4, 4 and 4 values of the lighting constants
	const float *				w0;
	const float *				viewOrigin;
} vkPathTracerInputs_t;

void					VK_PT_Init( void );		// after VK_GI_Init
void					VK_PT_Shutdown( void );
// after the GI passes: true when the path tracer lights this view (the deferred lighting and the
// reflection passes are then left out)
bool					VK_PT_AddPasses( const viewDef_t *view, const vkPathTracerInputs_t &in );
void					VK_GI_LightGridItems( nvrhi::BindingSetDesc &desc );	// the world light grid (slot 21)
// End of Code Modification - Vulkan Renderer Stage 10 ////////////////////////////////////////////////

/*
================================================================================================

	Dear ImGui renderer (vk_imgui.cpp)

================================================================================================
*/

void					VK_ImGui_Draw( nvrhi::ICommandList *cmd, nvrhi::IFramebuffer *fb, int width, int height );

// Code Modification - HDR Output
extern idCVar r_vkHDROutput;
extern idCVar r_vkHDRPaperWhite;
extern idCVar r_vkHDRPeak;
// End of Code Modification - HDR Output

#endif // __VK_LOCAL_H__
// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
