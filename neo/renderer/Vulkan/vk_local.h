/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Internal header of the new renderer (renderer/Vulkan/*.cpp only). All GPU work goes through NVRHI,
// which tracks resource states and barriers; only vk_device.cpp talks to Vulkan directly (instance,
// device, swapchain).
//
// Frame model: one NVRHI command list per frame ("frame list"), opened by the first back end command
// and executed at RC_SWAP_BUFFERS. Texture data that the engine hands over while no frame is being
// recorded (level loading) goes into a separate upload list that is executed in front of the next
// frame, or earlier when it grew large. New meshes and textures go into a third list that the card's copy
// queue runs beside the drawing (VK_CopyList). At most VK_MAX_FRAMES frames are in flight.
//
// Image orientation: all render targets are stored top-down (row 0 is the top row, as NVRHI's
// viewport convention expects). OpenGL rectangles (viewport, scissor, glCopyTexSubImage2D,
// glReadPixels) have a bottom-left origin and are converted with VK_GLRectToTopDown(). Textures
// copied from the screen are flipped while copying, so they keep OpenGL's layout (row 0 = bottom)
// that screen texgen and the old materials expect.
#ifndef __VK_LOCAL_H__
#define __VK_LOCAL_H__

#include <nvrhi/nvrhi.h>
#include <vector>	// particle light lists

#include "renderer/Vulkan/vk_public.h"

const int VK_MAX_FRAMES					= 2;
const int VK_MAX_SWAPCHAIN_IMAGES		= 8;
const int VK_INITIAL_BINDLESS_CAPACITY	= 8192;
// sampled image slots left for the textures a pass binds next to the bindless table
const int VK_BINDLESS_RESERVE			= 1024;
// the driver's compiled pipelines, kept between runs (written to fs_savepath)
#define VK_PIPELINE_CACHE_FILE			"vulkan/pipelines.bin"
// NVRHI's validation layer counts push constants as a
// constant buffer register ("b" slot), so a layout with ConstantBuffer( 0 ) and PushConstants( 0 ) is
// rejected as a duplicate b0 (and the engine then crashes on the null layout). The Vulkan backend ignores
// the push constant slot, so every push constant block uses this otherwise unused slot.
const uint32_t VK_PUSH_CONSTANT_SLOT	= 13;

// a range of a pool, in elements
typedef struct {
	uint32_t	first;
	uint32_t	count;
} vkRange_t;

/*
===============================================================================

	idVkRangeAllocator

	First fit allocator of element ranges (vertexes or indexes) of a pool

===============================================================================
*/

class idVkRangeAllocator {
public:
	void				Init( uint32_t capacity );
	bool				Alloc( uint32_t count, vkRange_t &out );
	void				Free( const vkRange_t &range );
	bool				HasRoom( uint32_t count ) const;
	void				Grow( const vkRange_t &added );	// room right after the old capacity
	uint32_t			Used() const { return used; }
	uint32_t			Capacity() const { return capacity; }

private:
	idList<vkRange_t>	freeRanges;	// sorted by first, never adjacent
	uint32_t			capacity;
	uint32_t			used;
};

/*
====================
idVkRangeAllocator::Init
====================
*/
inline void idVkRangeAllocator::Init( uint32_t cap ) {
	capacity = cap;
	used = 0;
	freeRanges.Clear();
	const vkRange_t all = { 0, cap };
	freeRanges.Append( all );
}

/*
====================
idVkRangeAllocator::Alloc
====================
*/
inline bool idVkRangeAllocator::Alloc( uint32_t count, vkRange_t &out ) {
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

/*
====================
idVkRangeAllocator::HasRoom
====================
*/
inline bool idVkRangeAllocator::HasRoom( uint32_t count ) const {
	for ( int i = 0; i < freeRanges.Num(); i++ ) {
		if ( freeRanges[i].count >= count ) {
			return true;
		}
	}
	return false;
}

/*
====================
idVkRangeAllocator::Grow
====================
*/
inline void idVkRangeAllocator::Grow( const vkRange_t &added ) {
	capacity += added.count;
	used += added.count;	// Free() takes it off again
	Free( added );
}

/*
====================
idVkRangeAllocator::Free
====================
*/
inline void idVkRangeAllocator::Free( const vkRange_t &range ) {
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

/*
===============================================================================

	idVkStreamBuffer

	Per frame linear allocator of vertex and index data (reset when the frame is known to be finished)

===============================================================================
*/

class idVkStreamBuffer {
public:
	void						Init( uint64_t chunkSize );
	void						Shutdown();
	void						Reset();
	// copies data and returns the buffer / offset to bind, NULL on failure
	nvrhi::IBuffer *			Alloc( const void *data, uint64_t size, uint64_t align, uint64_t *offset );
	uint64_t					BytesUsed() const;

private:
	idList<vkStreamChunk_t *>	chunks;
	int							current;
	uint64_t					chunkSize;
};

typedef struct {
	nvrhi::EventQueryHandle	done;	// signaled when the GPU finished the frame
	bool					submitted;
	double					mouseRead;	// see MouseDelay_Read
	idVkStreamBuffer		stream;
} vkFrame_t;

typedef struct {
	bool						active;
	void *						window;			// SDL_Window

	nvrhi::DeviceHandle			device;			// validation wrapped when r_vkValidation is set
	nvrhi::CommandListHandle	frameList;		// see the top of this file
	nvrhi::CommandListHandle	uploadList;
	bool						frameOpen;
	bool						uploadOpen;
	uint64_t					uploadBytes;	// bytes recorded into the upload and copy lists since they were last executed
	nvrhi::CommandListHandle	copyList;		// for the copy queue, NULL without one
	bool						copyOpen;
	uint64_t					copyAhead;		// submission of the copy queue that no view needs yet, 0 = none

	// swapchain images wrapped as NVRHI textures (owned by vk_device.cpp's native swapchain)
	int							numSwapImages;
	nvrhi::TextureHandle		swapTextures[VK_MAX_SWAPCHAIN_IMAGES];
	nvrhi::FramebufferHandle	swapFramebuffers[VK_MAX_SWAPCHAIN_IMAGES];
	nvrhi::Format				swapFormat;
	int							hdrOutput;		// 0 = normal monitor, 1 = HDR10, 2 = scRGB
	int							swapWidth, swapHeight;
	int							swapIndex;		// acquired image, -1 = none

	// the "window framebuffer" that the old renderer's commands draw into (vidWidth x vidHeight)
	int							width, height;
	nvrhi::TextureHandle		backColor;		// RGBA8
	nvrhi::TextureHandle		backDepth;		// D24S8 or D32S8
	nvrhi::FramebufferHandle	backFramebuffer;
	nvrhi::Format				depthFormat;
	bool						levelReady;		// a level's pipelines are made (VK_EndLevelLoad)

	// frames
	vkFrame_t					frames[VK_MAX_FRAMES];
	int							frameIndex;
	uint64_t					frameSerial;	// serial of the frame being recorded (starts at 1)
	uint64_t					historySerial;	// counts the views that keep a history, with a gap after a frame without one: what the
												// last view left behind is usable if its number was one lower
	uint64_t					completedSerial;// last frame known to be finished on the GPU

	// GPU time of whole frames (the sum of the
	// frame's timed spans, vk_graph.cpp), for the dynamic resolution scaler; read when the frame slot is
	// reused, so it lags VK_MAX_FRAMES frames behind
	int							frameListSpan;	// timed span of the open frame list, -1 = none
	uint32_t					maxMicromapLevel;	// 0 = the device was made without them
	bool						quadOperations;	// pixels of a 2x2 block can talk to each other
	bool						halfFloats;		// shaders with 16-bit maths, see VK_UseHalfFloats()
	float						gpuFrameMs;		// last measured frame, 0 = none yet
	float						renderScale;	// dynamic resolution: fraction of the output size rendered (0..1]

	// capabilities (all required by the minimum spec, kept for reporting)
	bool						asyncCompute;	// a compute-only queue exists (r_vkAsyncCompute)
	bool						copyQueue;		// a copy-only queue exists (r_vkCopyQueue)
	bool						rayQuery;
	bool						rayPipelines;	// ray generation shaders can be used (VK_KHR_ray_tracing_pipeline, optional)
	int							raySorting;		// shader execution reordering: 0 = not there, 1 = accepted but the card doesn't sort, 2 = sorts
	bool						meshShader;
	float						maxAnisotropy;
	// size of the bindless texture array, below the device's sampled image limits
	int							maxBindlessTextures;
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
double					VK_TakeGpuWaitMs( void );
// where texture uploads go right now: the frame list while a frame is recorded, else the upload list
nvrhi::ICommandList *	VK_UploadList( void );
// the copy queue's list, the frame list without such a queue
nvrhi::ICommandList *	VK_CopyList( void );
void					VK_ExecuteCopies( void );
void					VK_ExecuteCopiesAhead( void );
void					VK_WaitForCopiesAhead( void );
// counts staged upload bytes and executes the upload list early when it grew large (not during a frame)
void					VK_NoteUpload( uint64_t bytes );
void					VK_WaitIdleChecked( const char *where );	// quits with an error on a lost device
// marks where the GPU is in a command list; the name must stay valid. Only a lost device reads the marks
void					VK_Checkpoint( nvrhi::ICommandList *cmd, const char *name );
// notes everything the driver tells about a lost device for the crash report, then quits with an error
void					VK_DeviceLost( const char *where );
bool					VK_PollEventQuery( nvrhi::IEventQuery *query, bool *lost );	// false + *lost = true when the device is gone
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
// for text from threads that may not print; prefix and text are copied
void					VK_QueueMessage( bool warning, const char *prefix, const char *text );
// prints the queued messages (main thread only)
void					VK_FlushMessages( void );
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
// linear filtering, clamped (filter * 9 + wrap s * 3 + wrap t)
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
// loads an image, for the shaders' SampleTexture() and SampleLod(): table slot | sampler << 24. fallback also stands in for cube maps
uint32_t				VK_TextureCode( idImage *image, idImage *fallback );
vkTextureRef_t			VK_WhiteTexture( bool cube );
// a renderer owned texture (scene depth copy, particle light)
// in the bindless table; key 0..VK_GLEMU_EXTERNAL_KEYS-1 names the user, a new texture takes a new slot
const int				VK_GLEMU_EXTERNAL_KEYS = 7;
int						VK_GLEmu_ExternalSlot( int key, nvrhi::ITexture *texture );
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
// + packedInput, the variant of a vertex shader for vertexes from the scene pools
const vkShaderBinary_t *VK_FindGeneratedShader( const char *name );
const vkShaderBinary_t *VK_FindShaderBinary( const char *name, bool packedInput = false );
void					VK_LatchVertexFormat( void );	// when the device starts, before any shader is made
uint32_t				VK_SceneVertexBytes( void );	// one vertex in the scene's pools

/*
================================================================================================

	What every pass uses (vk_common.cpp, which also tells how to add one)

================================================================================================
*/

// NULL (with a warning) when the shader isn't in vk_shaders.cpp; packedInput as in VK_FindShaderBinary
nvrhi::ShaderHandle		VK_LoadShader( const char *name, nvrhi::ShaderType type = nvrhi::ShaderType::Compute, bool packedInput = false );
// an empty layout with the binding numbers our shaders use
nvrhi::BindingLayoutDesc VK_LayoutDesc( nvrhi::ShaderType visibility = nvrhi::ShaderType::Compute );
// the layout a set fits into: only its slots and types count, the resources may still be NULL
nvrhi::BindingLayoutHandle VK_LayoutFromSet( const nvrhi::BindingSetDesc &set, nvrhi::ShaderType visibility = nvrhi::ShaderType::Compute );
// makes the set again only when desc differs from what it was made from; NULL while a resource is missing
nvrhi::IBindingSet *	VK_KeepSet( nvrhi::BindingSetHandle &set, nvrhi::BindingSetDesc &madeFrom,
									const nvrhi::BindingSetDesc &desc, nvrhi::IBindingLayout *layout );
// NULL without shader or layout; bindless = the shader also reads the texture table (set 1)
nvrhi::ComputePipelineHandle VK_CreateComputePipeline( nvrhi::IShader *shader, nvrhi::IBindingLayout *layout, bool bindless = false );

// Pipelines take long to make, so nothing calls vkr.device for them: these tell the log about one that is made in play
nvrhi::ComputePipelineHandle VK_CreateComputePipeline( const nvrhi::ComputePipelineDesc &desc );
nvrhi::GraphicsPipelineHandle VK_CreateGraphicsPipeline( const nvrhi::GraphicsPipelineDesc &desc, const nvrhi::FramebufferInfo &target );
nvrhi::MeshletPipelineHandle VK_CreateMeshletPipeline( const nvrhi::MeshletPipelineDesc &desc, const nvrhi::FramebufferInfo &target );
// one triangle over the whole target: no depth, no blending
nvrhi::GraphicsPipelineDesc VK_FullscreenDesc( nvrhi::IShader *vs, nvrhi::IShader *ps, nvrhi::IBindingLayout *layout );
// the formats of vkr.backFramebuffer. They never change, so pipelines for it can be made before there is a window
const nvrhi::Format		VK_BACK_COLOR_FORMAT = nvrhi::Format::RGBA16_FLOAT;
nvrhi::FramebufferInfo	VK_BackTarget( void );
// what VK_OrderPipeline gets between Begin and End is made at the End, on all cores; pipeline has to stay where it is
// until then. Outside of them it is made at once. End returns how many there were
void					VK_BeginPipelines( void );
void					VK_OrderPipeline( nvrhi::GraphicsPipelineHandle &pipeline, const nvrhi::GraphicsPipelineDesc &desc, const nvrhi::FramebufferInfo &target );
int						VK_EndPipelines( void );

// written = shaders write it
nvrhi::BufferHandle		VK_CreateBuffer( const char *name, uint64_t bytes, uint32_t stride, bool written,
										 nvrhi::ResourceStates state = nvrhi::ResourceStates::ShaderResource );
nvrhi::BufferHandle		VK_CreateIndirectArgs( const char *name, uint64_t bytes, nvrhi::ResourceStates state );
nvrhi::BufferHandle		VK_CreateConstants( const char *name, uint64_t bytes );
nvrhi::BufferHandle		VK_CreateReadback( const char *name, uint64_t bytes );
// an image that shaders write; depth 0 = 2D
nvrhi::TextureHandle	VK_CreateImage( const char *name, int width, int height, nvrhi::Format format, int mips = 1, int depth = 0 );

// the tables a ray tracing shader finds the scene in
const int				VK_NUM_SCENE_BUFFERS = 6;
void					VK_SceneBuffers( nvrhi::IBuffer *buffers[VK_NUM_SCENE_BUFFERS] );
void					VK_AddSceneItems( nvrhi::BindingSetDesc &set, nvrhi::rt::IAccelStruct *tlas );
void					VK_AddSceneLayout( nvrhi::BindingLayoutDesc &layout );
void					VK_AddSamplers( nvrhi::BindingSetDesc &set );

/*
================================================================================================

	Drawing a surface (vk_backend.cpp)

================================================================================================
*/

// makes every pipeline that the loaded materials can need, returns how many were new
int						VK_PrepareMaterials( void );
// what the forward interaction pass shares with the stage draws
// OpenGL clip space transform of a surface with the depth hacks (the stage and forward vertex shaders)
void					VK_Backend_SurfaceMVP( const drawSurf_t *surf, float mvp[16] );
// draws a surface of the current view with a pipeline whose set 0 holds one volatile constant buffer
// (written with the uniforms) and set 1 the bindless table; false when nothing was drawn
bool					VK_Backend_DrawSurfaceWith( const drawSurf_t *surf, nvrhi::IGraphicsPipeline *pipeline,
													nvrhi::IBindingSet *set0, nvrhi::IBuffer *volatileCB,
													const void *uniforms, size_t uniformBytes, bool needSkyCoords );
// depth bias of a material's polygon offset: an index for pipeline keys, and its values
int						VK_Backend_DepthBiasIndex( float polygonOffset );
// a material cull type in the current view (mirrors swap the culled side)
nvrhi::RasterCullMode	VK_Backend_CullMode( int cullType );
// idDrawVert input layout: position, st, normal, color, sky coordinates (stream 1), tangents (5, 6)
// does the surface draw from the scene pools, with packed vertexes? Then the pipeline must, too
nvrhi::IInputLayout *	VK_Backend_StageInput( bool packed );
void					VK_Backend_OrderSurfacePipeline( nvrhi::GraphicsPipelineHandle &pipeline, nvrhi::IShader *vs, nvrhi::IShader *ps,
							nvrhi::IBindingLayout *layout, bool packed, nvrhi::RasterCullMode cull, int biasIndex, nvrhi::ComparisonFunc depthFunc,
							nvrhi::BlendFactor src, nvrhi::BlendFactor dst );
bool					VK_Backend_PackedSurface( const drawSurf_t *surf, bool needSkyCoords );
const viewDef_t *		VK_Backend_View( void );
// top left corner of the scene in the framebuffer; the pixels a surface may touch
void					VK_Backend_SceneViewport( float *minX, float *minY );
bool					VK_Backend_SurfaceRect( const drawSurf_t *surf, nvrhi::Rect &rect );
// true while the view whose results the next frame reuses is drawn (the first main 3D view of the frame);
// subviews and GUI 3D views go through the same passes but keep the frame history untouched
bool					VK_Backend_IsHistoryView( void );
bool					VK_Backend_IsSecondEye( void );		// what follows the world and not the view was done for the first one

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
void					VK_HalfRes_Init( void );
void					VK_HalfRes_Shutdown( void );
nvrhi::FramebufferInfo	VK_HalfRes_Target( void );		// the formats of the layer, for pipelines that draw into it
bool					VK_HalfRes_BeginView( nvrhi::ICommandList *cmd, nvrhi::ITexture *sceneDepth, const nvrhi::Rect &view );
void					VK_HalfRes_Clear( nvrhi::ICommandList *cmd );
nvrhi::IFramebuffer *	VK_HalfRes_Framebuffer( void );
nvrhi::ITexture *		VK_HalfRes_Depth( void );
void					VK_HalfRes_Composite( nvrhi::ICommandList *cmd, const nvrhi::Rect &rect, const float *projection );
// starts collecting the passes of one graph execution (one per rendered view)
void					VK_Graph_Begin( void );
// adds a pass and returns its handle
int						VK_Graph_AddPass( const char *name, vkQueue_t queue, vkPassFunc_t func, void *data );
// pass may only start once mustFinish (an earlier pass on the other queue) finished
void					VK_Graph_DependsOn( int pass, int mustFinish );
// the last pass of that name added so far, -1 = none
int						VK_Graph_FindPass( const char *name );
// records all passes and submits them after the commands the frame list recorded so far
void					VK_Graph_Execute( void );
// frame timing for the dynamic resolution scaler (called by vk_device.cpp)
// timed spans of the frame's GPU work
int						VK_Graph_TakeSpan( const char *name = "frame list (forward, post, 2D)" );	// named for r_vkPassTimes
int						VK_Graph_TakeDetailSpan( const char *name );	// outside the frame's sum, -1 unless somebody measures
void					VK_Graph_BeginSpan( nvrhi::ICommandList *cmd, int span );
void					VK_Graph_EndSpan( nvrhi::ICommandList *cmd, int span );
void					VK_Graph_FrameSlotReused( int frameIndex );
// the clusters and instances that survived the culling of a finished frame
void					VK_Graph_AddSceneStats( int clusters, int instances );
void					VK_Graph_AddCopiedBytes( uint64_t bytes );

/*
===============================================================================

	idVkDetailTimer

	Times a part of the frame list while pass times are being measured (nothing happens otherwise)

===============================================================================
*/

class idVkDetailTimer {
public:
	explicit	idVkDetailTimer( const char *name ) {
		span = VK_Graph_TakeDetailSpan( name );
		if ( span >= 0 ) {
			VK_Graph_BeginSpan( VK_FrameList(), span );
		}
	}
				~idVkDetailTimer() {
		if ( span >= 0 ) {
			VK_Graph_EndSpan( VK_FrameList(), span );
		}
	}
private:
	int			span;
};

/*
===============================================================================

	idVkSpanTimer

	Times a step inside a pass of the frame graph with a span the main thread took for it (VK_Graph_TakeDetailSpan,
	-1 = nobody measures)

===============================================================================
*/

class idVkSpanTimer {
public:
							idVkSpanTimer( nvrhi::ICommandList *cmd, int span ) : list( cmd ), span( span ) {
		VK_Graph_BeginSpan( list, span );
	}
							~idVkSpanTimer() {
		VK_Graph_EndSpan( list, span );
	}
private:
	nvrhi::ICommandList *	list;
	int						span;
};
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
	uint32_t	numFullMeshlets;
	uint32_t	firstBounds;	// VK_GEOMETRY_POSED_CLUSTERS
	uint32_t	restVertex;		// VK_Decals_RestVertex()
	uint32_t	prevVertex;		// VK_Motion_EndView(): last frame's positions + 1, 0 = none
	uint32_t	pad[3];
} vkGpuGeometry_t;

const uint32_t VK_GEOMETRY_DYNAMIC		= 1;	// in this frame's dynamic pool, not the static pool
const uint32_t VK_GEOMETRY_LINEAR		= 2;	// no meshlets (dynamic geometry, full meshlet pool)
const uint32_t VK_GEOMETRY_POSED_CLUSTERS	= 8;	// the clusters' bounds follow the pose, vk_poseclusters.cpp
const uint32_t VK_GEOMETRY_CLUSTER_LOD	= 4;	// holds coarser versions of its pieces too
const uint32_t VK_GEOMETRY_WRINKLES		= 32;	// posed by skin.comp: the vertex color word says how far the skin is pressed together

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
	// the piece this cluster is a version of, and the coarser one that replaces it
	float		lodSphere[4];
	float		parentSphere[4];
	float		lodError;		// object space units; negative = full detail
	float		parentError;	// huge = nothing coarser exists
	uint32_t	lodPad[2];
} vkGpuMeshlet_t;

typedef struct {
	uint32_t	instance;
	uint32_t	meshlet;		// cluster index within the instance's geometry
} vkGpuCluster_t;

float VK_WeaponFovScale( const viewDef_t *view );

// per view constants of the GPU-driven passes (std140); mirrors ViewConstants in shaders/scene.glsl
typedef struct {
	float		viewProj[16];		// column major, world to Vulkan clip space
	float		prevViewProj[16];
	float		viewOrigin[4];
	float		frustum[5][4];
	float		renderSize[4];		// width, height, 1 / width, 1 / height
	float		hzbSize[4];			// mip 0 width, height, mips, weapon FOV clip scale
	uint32_t	counts[4];			// instances, cluster capacity per list, frame number, VIS_FLAG_* bits
	float		clipPlane[4];		// world space mirror plane, (0,0,0,1) when unused
	float		lodParms[4];		// pixels per unit at distance 1 / allowed pixels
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
	uint32_t	area;			// the area of the level this is the geometry of + 1, 0 = anything else
	// perforated: the alpha tested stage's texture matrix (s and t rows)
	float		alphaMatrix[2][4];
} vkGpuInstance_t;

const uint32_t VK_INSTANCE_OPAQUE		= 1;
const uint32_t VK_INSTANCE_PERFORATED	= 2;	// alpha tested
const uint32_t VK_INSTANCE_TRANSLUCENT	= 4;
const uint32_t VK_INSTANCE_WEAPON		= 8;	// weapon depth hack (own field of view / depth range)
const uint32_t VK_INSTANCE_MODEL_HACK	= 16;	// model depth hack
const uint32_t VK_INSTANCE_NO_SHADOWS	= 32;
const uint32_t VK_INSTANCE_TWO_SIDED	= 64;
const uint32_t VK_INSTANCE_BACK_SIDED	= 128;
// which pass draws the instance.
const uint32_t VK_INSTANCE_VISBUFFER	= 256;	// opaque / alpha tested: visibility buffer and material passes
const uint32_t VK_INSTANCE_DECAL		= 512;	// lit decal: blended into the G-buffer by the decal pass
// a shadow caster outside the view, only in the ray tracing world
const uint32_t VK_INSTANCE_RT_ONLY		= 1024;
const uint32_t VK_INSTANCE_CASTS_SHADOWS	= 2048;	// in a light's caster list this frame
// material with polygonOffset (overlay meshes, coplanar detail), pulled towards
// the eye in the visibility buffer like glPolygonOffset did in the old renderer
const uint32_t VK_INSTANCE_POLYGON_OFFSET	= 4096;
// a later pass draws it with an equal depth test (glow stages, fog), or its depth isn't
// the visibility buffer's (weapon, polygon offset): VK_FillDepth still rasterizes it into the view's depth buffer
const uint32_t VK_INSTANCE_OWN_DEPTH	= 8192;
// collected for the glass rays only (viewDef_t::reflectionSurfs), always with
// VK_INSTANCE_RT_ONLY; the second one shadows the reflected room
const uint32_t VK_INSTANCE_GLASS_ONLY	= 262144;
const uint32_t VK_INSTANCE_NOT_MIRRORED	= 131072;	// glass rays pass through it
const uint32_t VK_INSTANCE_GLASS_SHADOW	= 524288;
// seen by the bounce light's rays although it is off screen; shadows the bounce light's lights
const uint32_t VK_INSTANCE_GI_WORLD		= 1048576;
const uint32_t VK_INSTANCE_GI_SHADOW	= 2097152;
// a lit two sided material: a second instance draws the other side in the same plane
// (idMaterial::ShouldCreateBackSides), rays skip the one that faces away
const uint32_t VK_INSTANCE_BACK_TWIN	= 32768;
// an animated mesh; only decals of its own entity (blood overlays) may paint
// it, not the level's (decal.frag).
const uint32_t VK_INSTANCE_ANIMATED		= 65536;
// what the decal volumes need to know about the surface (vk_decals.cpp)
const uint32_t VK_INSTANCE_NO_DECALS	= 4194304;	// noOverlays
const uint32_t VK_INSTANCE_LEVEL		= 8388608;	// geometry of the level itself, not of an entity
const uint32_t VK_INSTANCE_HAIR			= 16777216;	// strands: alpha test without dots (shaders/alpha_test.glsl)
const uint32_t VIS_FLAG_NO_OCCLUSION	= 1;	// ViewConstants counts[3]: r_vkOcclusionCulling 0
// subviews and GUI 3D views (shaders/scene.glsl)
const uint32_t VIS_FLAG_MIRROR			= 2;	// the view matrix mirrors: screen winding flips
const uint32_t VIS_FLAG_NO_HISTORY		= 4;	// do not write the visibility the next frame reads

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
	// blend layers (BlendLayers.h), VK_SURFACE_BLEND only
	float		layerScale[4];		// st scale of layer 1-3, w = number of layers
	uint32_t	layerTextures[9];	// bump, diffuse, specular of layer 1, 2, 3
	float		blendContrast;
	// skin subsurface scattering (vk_sss.cpp), VK_SURFACE_SSS only
	uint32_t	sssTexture;			// subsurfaceMap, diffuse texture space
	uint32_t	sssParms;			// unorm16 strength | unorm16 width / 4 << 16
	// virtual texturing: page table region and texture index | max level << 4 | layers << 8 | log2( pages ) << 12
	uint32_t	vtBase;
	uint32_t	vtInfo;
	uint32_t	wetness;			// unorm16 water on floors | unorm16 on walls << 16
	uint32_t	sheen;				// unorm16 wet film on flesh and eyes
	// the fine texture that shows up close (DetailTextures.h, shaders/detail_surface.glsl)
	uint32_t	detailTexture;		// bindless slot | sampler << 24
	uint32_t	detailParms;		// VK_DETAIL_* bit fields, 0 = no detail
	uint32_t	weather;			// dust | grime << 10 | rust << 20 the material takes at most, 10 bits each (vk_weather.cpp)
	uint32_t	shine;				// brushed metal, lacquer, cloth (R_Shine_Pack), 0 = none
	// skin wrinkles (shaders/skin_wrinkles.glsl), 0 = none: depth / 4 in 15 bits | 32768 to show the pressure |
	// unorm16 distance between two folds / 4 units << 16
	uint32_t	wrinkle;
	uint32_t	unused[3];			// the record is a multiple of 16 bytes
} vkGpuSurface_t;
typedef char vkGpuSurfaceSizeCheck_t[sizeof( vkGpuSurface_t ) == 320 ? 1 : -1];	// std430 size of Surface

// vkGpuSurface_t::detailParms. Strengths are 6 bits each (63 = 2.0); the scale is what the base texture's coordinates are
// multiplied by, as 8 * log2 + 128; the bias moves the distance at which the detail fades in, in eighths of a MIP level + 32.
const int VK_DETAIL_NORMAL_SHIFT		= 0;
const int VK_DETAIL_SHADE_SHIFT		= 6;
const int VK_DETAIL_ROUGHNESS_SHIFT	= 12;
const int VK_DETAIL_BIAS_SHIFT		= 18;
const int VK_DETAIL_SCALE_SHIFT		= 24;

const uint32_t VK_SURFACE_LIT				= 1;	// has interaction stages
const uint32_t VK_SURFACE_PBR				= 2;	// pbrMap / pbrParms
const uint32_t VK_SURFACE_EMISSIVE			= 4;	// emissiveTexture is used
const uint32_t VK_SURFACE_VERTEX_COLOR		= 8;	// diffuse / specular modulated by the vertex color
const uint32_t VK_SURFACE_INVERSE_VERTEX_COLOR = 16;	// ... by one minus the vertex color
const uint32_t VK_SURFACE_EMISSIVE_VERTEX_COLOR = 32;	// emissive modulated by the vertex color
const uint32_t VK_SURFACE_BLEND				= 64;	// painted blend layers
// skin subsurface scattering (vk_sss.cpp)
const uint32_t VK_SURFACE_SSS				= 128;	// writes the scattering mask (G-buffer params.ba)
const uint32_t VK_SURFACE_SSS_TONE			= 256;	// only skin colored diffuse texels scatter
const uint32_t VK_SURFACE_VT				= 512;	// virtual textured (vtBase / vtInfo)
// a filled record of an off screen instance; GI still takes it as a neutral grey
const uint32_t VK_SURFACE_RT_ONLY			= 2048;
const uint32_t VK_SURFACE_SCREEN			= 4096;
const uint32_t VK_SURFACE_ADDS				= 8192;	// a decal that lightens what is below and never covers it (R_DecalAdds)
const uint32_t VK_SURFACE_ADDS_LINEAR		= 16384;	// ... in amounts of light (r_vkLinearLight)
const uint32_t VK_SURFACE_SKY				= 32768;	// the sky of Mars: rays see its map (emissiveTexture) in their direction
const uint32_t VK_SURFACE_WET				= 1024;	// a clear liquid (decalTransmittance)
const uint32_t VK_SURFACE_HAIR				= 131072;	// strands (idMaterial::IsHair)
const uint32_t VK_SURFACE_EYE				= 65536;	// an eyeball worked out from the vertexes of its patch (Eyes.h)

typedef struct {
	int			numInstances;
	int			numGeometries;
	int			numPersistentIds;
	int			numMeshlets;		// in the static pool
	int			visibleInstances;	// read back from the culling pass, VK_MAX_FRAMES frames late
	int			numDecals;			// lit decal instances
	int			numScreens;
	int			numShadowOnly;		// casters outside the view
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
// material inputs (one vkGpuSurface_t per instance) and the lit decal instances, in draw order
nvrhi::IBuffer *		VK_Scene_Surfaces( void );
// the surface of a decal volume. filter: its only stage is an unlit one that multiplies; true = by one minus the texture
bool					VK_Scene_DecalSurface( const idMaterial *material, const float *registers, bool filter, vkGpuSurface_t &out );
const std::vector<uint32_t> &	VK_Scene_DecalInstances( void );
const std::vector<const srfTriangles_t *> &	VK_Scene_DecalMeshes( void );	// of the same
// this many at the end of the list are wet decals that merge (R_DecalJoins)
int								VK_Scene_NumJoinedDecals( void );
int								VK_Scene_NumTransmittingDecals( void );	// the last ones of those
const std::vector<vkGpuGeometry_t> &	VK_Scene_GeometryTable( void );
const std::vector<int> &	VK_Scene_AheadGeometry( void );		// indexes into it: not in the view, but soon (MeshesAhead.cpp)
const std::vector<vkGpuInstance_t> &	VK_Scene_InstanceTable( void );
const std::vector<vkGpuSurface_t> &	VK_Scene_SurfaceTable( void );	// one per instance
bool					VK_Scene_HasScreens( void );
const viewEntity_t *	VK_Scene_InstanceSpace( int instance );
vkSceneStats_t &			VK_Scene_MutableStats( void );	// the visibility buffer fills in the visible count
// the ambient stage of a surface that the material pass took
// as its emissive (-1: none); the forward ambient passes skip it so it isn't added twice
int						VK_Scene_EmissiveStage( const drawSurf_t *surf );
// true when the surface is drawn by the visibility buffer and material passes
bool					VK_Scene_IsVisBufferSurface( const drawSurf_t *surf );
// static geometry slot of a geometry table entry (-1: dynamic), for the BLAS cache
int						VK_Scene_GeometrySlot( int geometry );
uint64_t				VK_Scene_GeometryRefitKey( int geometry );
uint64_t				VK_Scene_GeometryRefitVersion( int geometry );
// a simplified level's geometry gives slot | level << VK_SLOT_LOD_SHIFT (its
// BLAS is a separate static one); levels go up to VK_SLOT_MAX_LODS
const int VK_SLOT_LOD_SHIFT = 24;
const int VK_SLOT_MAX_LODS = 6;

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
// copies the visibility buffer's depth into the view's depth buffer; false = not possible, the
// caller rasterizes every surface as before
bool					VK_VisBuffer_DepthToView( nvrhi::ICommandList *cmd );
// true: the copy holds the depth of view->drawSurfs[index], which needs no drawing for it
bool					VK_Scene_DepthInVisBuffer( int index );
bool					VK_Lighting_CanComposite( void );	// VK_Lighting_Composite will draw this view
nvrhi::ITexture *		VK_VisBuffer_IDs( void );
nvrhi::ITexture *		VK_VisBuffer_Depth( void );
nvrhi::ITexture *		VK_VisBuffer_HZB( void );		// of the history view only
void					VK_VisBuffer_HzbSize( int size[3] );	// used part of the first level, levels
nvrhi::IBuffer *		VK_VisBuffer_Clusters( void );
nvrhi::IBuffer *		VK_VisBuffer_ViewConstants( void );
bool					VK_VisBuffer_HasView( void );	// this frame's passes were added
void					VK_VisBuffer_RenderSize( int *width, int *height );
void					VK_VisBuffer_ViewportRect( int rect[4] );	// top down, in the window framebuffer
// the view's world to Vulkan clip space matrix (column major)
void					VK_ViewProjection( const viewDef_t *view, float out[16] );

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
// the floor below blood, blood_floor.glsl
float					VK_Material_LiquidBend( void );		// r_vkLiquidBend, 0 = the copies aren't needed
nvrhi::ITexture *		VK_Material_Floor( int index );		// copies of the colors and the normals
void					VK_Material_KeepFloor( nvrhi::ICommandList *cmd );
// per pixel view distance (clip w, R32F), unaffected by depth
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

// Weathering: dust, grime and rust the engine adds (vk_weather.cpp)
void					VK_Weather_Init( void );
void					VK_Weather_Shutdown( void );
void					VK_Weather_MaterialAmounts( const idMaterial *material, const char *mapName, float amounts[3] );
uint32_t				VK_Weather_Pack( const float amounts[3] );
void					VK_Weather_AddPass( const viewDef_t *view );

enum {
	VK_GBUFFER_ALBEDO,
	VK_GBUFFER_NORMAL,
	VK_GBUFFER_SPECULAR,
	VK_GBUFFER_PARAMS,
	VK_GBUFFER_EMISSIVE,
	VK_GBUFFER_MOTION,
	VK_GBUFFER_COUNT
};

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
// solid surfaces (opaque and alpha tested, not the view
// weapon or depth hacked models) for particle collisions; translucent surfaces, particles included, are
// only VK_RT_MASK_VISIBLE.
const uint32_t VK_RT_MASK_SOLID			= 4;
// shadow casters that are world geometry; lights with
// renderLight_t::q4.noDynamicShadows (VK_LIGHT_WORLD_SHADOWS) trace only these
const uint32_t VK_RT_MASK_WORLD_SHADOW	= 8;
// what glass mirrors (everything solid but the view weapon), and what only shadows
// the lights inside the mirror image
const uint32_t VK_RT_MASK_GLASS			= 16;
const uint32_t VK_RT_MASK_GLASS_SHADOW	= 32;
// r_vkGIMode 1: what the bounce light is made of (solid surfaces on screen and the
// collected surroundings; not the view weapon, not translucent surfaces and particles, which VK_RT_MASK_VISIBLE has),
// and what shadows the lights around the view
const uint32_t VK_RT_MASK_GI_WORLD		= 64;
const uint32_t VK_RT_MASK_GI_SHADOW		= 128;

void					VK_RT_Init( void );
void					VK_RT_Shutdown( void );
// the vertex cache freed a static geometry slot: its BLAS goes once the GPU can't use it anymore
void					VK_RT_FreeSlot( int slot );
// adds the BLAS and TLAS build passes of this view; returns the TLAS pass (-1: no TLAS this frame)
int						VK_RT_AddPasses( int scenePass );
// vk_blascompact.cpp shrinks the static BLASes after they are built
bool					VK_RT_ReplaceStaticBlas( int key, nvrhi::rt::IAccelStruct *from, nvrhi::rt::IAccelStruct *to );	// to NULL: only ask if from is still in use
bool					VK_BlasCompact_Enabled( void );
void					VK_BlasCompact_Add( int key, nvrhi::rt::IAccelStruct *as );
void					VK_BlasCompact_Free( int key );
void					VK_BlasCompact_Keep( nvrhi::rt::IAccelStruct *as );
void					VK_BlasCompact_BeginView( void );
bool					VK_BlasCompact_EndView( void );
void					VK_BlasCompact_Record( nvrhi::ICommandList *cmd );
void					VK_BlasCompact_Print( void );
void					VK_BlasCompact_Shutdown( void );
// vk_micromap.cpp, slot is what VK_Scene_GeometrySlot() returns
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
	float		origin[4];			// xyz: globalLightOrigin, w: radius of the lamp
	float		color[4];			// rgb: stage color * light scale, w: shafts (Turning Fans, viewLight_t::shafts)
	uint32_t	projectionTexture;	// bindless slot | sampler << 24
	uint32_t	falloffTexture;
	uint32_t	flags;				// VK_LIGHT_*
	uint32_t	pad;				// which light and stage this is, the same every frame (0: sparks and embers)
	int32_t		rect[4];			// render pixels: x1, y1, x2, y2 (inclusive, top down)
	float		depthRange[2];		// min, max view distance of the light volume
	uint32_t	areas[2];			// viewLight_t::reachAreas
	// the projection planes before the stage's texture matrix (LightContains)
	float		volumeS[4];
	float		volumeT[4];
	// the lamp (lamp_t, LampShapes.h)
	float		shapeU[4];			// xyz: half of a tube's or panel's length, in the world
	float		shapeV[4];			// xyz: half of a panel's width
	float		aim[4];				// xyz: the direction the lamp is mounted in, w: what 1 in the profile image stands for
	float		side[4];			// xyz: horizontal zero of the profile, w: r_vkLampProfiles
	uint32_t	lamp[4];			// VK_LAMP_* shape, profile image (bindless slot | sampler << 24), 1 = it has a profile
} vkGpuLight_t;

const uint32_t VK_LAMP_BULB				= 0;	// lampShape_t
const uint32_t VK_LAMP_TUBE				= 1;
const uint32_t VK_LAMP_PANEL			= 2;

const uint32_t VK_LIGHT_AMBIENT			= 1;	// ambient light shader: no normal, no specular, no shadow
const uint32_t VK_LIGHT_NO_SHADOWS		= 2;
const uint32_t VK_LIGHT_NO_SPECULAR		= 4;
const uint32_t VK_LIGHT_PARALLEL		= 8;
const uint32_t VK_LIGHT_WORLD_SHADOWS	= 32;	// only world geometry casts shadows
// bits 25 to 31 are the light's bit in the shadow masks of a tile
const uint32_t VK_LIGHT_HAS_SLOT		= 1u << 24;
const uint32_t VK_LIGHT_SLOT_SHIFT		= 25;

// only the direct light on surfaces looks at it, for all others it is a light without shadows
const uint32_t VK_LIGHT_FILL_SHADOWS	= 256;
const uint32_t VK_LIGHT_HELD			= 128;	// carried by the player
const uint32_t VK_LIGHT_SUN				= 512;	// outdoors: shadow rays end at the border of the light's volume
const uint32_t VK_LIGHT_FLASHLIGHT		= 64;	// the player's, for whoever has to pick lights
// bits 16 to 23: frames since the light came on or got much brighter, 255 = long ago (VK_Lighting_YoungestLight).
// Who keeps a memory of which lights reach a surface must not trust what is older than that.
const uint32_t VK_LIGHT_AGE_SHIFT		= 16;
const uint32_t VK_LIGHT_AGE_SETTLED		= 255;

// the radius that soft shadows of this light use (r_vkLampSizes, r_vkShadowSoftness)
float					VK_LampRadius( const viewLight_t *vLight );
// how far the lamp reaches from its middle: that radius, or half the length of a tube or panel (r_vkLampShapes)
float					VK_LampExtent( const viewLight_t *vLight );
// the picture a light stage throws (r_vkFlashlightBeam)
idImage *				VK_LightStageImage( const viewLight_t *vLight, idImage *image );
// r_vkLinearLight
bool					VK_LinearLight( void );

void					VK_Lighting_Init( void );
void					VK_Lighting_Shutdown( void );
// adds the upload of the lights, in front of all that reads them (before VK_Scene_BuildView)
void					VK_Lighting_AddUploadPass( void );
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
/*
================================================================================================

	Light ripples from water and glass (vk_caustics.cpp, renderer/Caustics.h)

	The liquid surfaces and window panes near the viewer, as the lighting shaders read them at the end of
	the lighting constants (shaders/caustics.glsl). No pass and no buffer of their own.

================================================================================================
*/
const int VK_CAUSTIC_SURFACES = 12;		// CAUSTICS_MAX_SURFACES
const int VK_CAUSTIC_LIGHTS = 4;		// lamps whose light a surface mirrors
const uint32_t VK_CAUSTIC_NO_LIGHT = 0xffffffff;

// mirrors CausticSurface in shaders/caustics_common.glsl (std140)
typedef struct {
	float		center[4];		// w: share of the light it mirrors when seen straight on, 0 = it mirrors none
	float		axisU[4];		// w: half size
	float		axisV[4];		// w: half size
	float		normal[4];		// w: how far light that went through moves sideways, per unit of slope and of way behind it
	float		boundsMin[4];	// the box that its ripples reach; w: slope of its waves
	float		boundsMax[4];	// w: wave number of its longest waves
	float		wave[4];		// x: 1 = the waves move, y: weight of the ripple field (LiquidRipples.cpp), z: the same sideways move for mirrored light, w: strength of the ripples in light that went through
	uint32_t	lights[4];		// in the light list, VK_CAUSTIC_NO_LIGHT = none
} vkCausticSurface_t;

// mirrors CausticConstants (std140)
typedef struct {
	uint32_t	counts[4];		// surfaces, ripple field texture code, shadow rays (r_vkCausticsShadows)
	float		ripple[4];		// world xy to ripple field uv: scale x, y, offset x, y; scale 0 = the field is flat
	float		params[4];		// brightest a ripple gets (times the light without it), size of a ripple field cell in world units
	float		phases[2][4];	// of the moving waves
	vkCausticSurface_t	surfaces[VK_CAUSTIC_SURFACES];
} vkCausticConstants_t;

// fills out for the view; lights is the light list the lighting passes of this view use
void					VK_Caustics_Fill( const viewDef_t *view, const vkGpuLight_t *lights, int numLights, vkCausticConstants_t &out );

// draws the lit image into the view's area of the window framebuffer; false when there was none
bool					VK_Lighting_Composite( nvrhi::ICommandList *cmd );
// the TLAS of this view's shadow rays (an empty one when the
// view has none: *real is false then); NULL when the lighting passes didn't run
nvrhi::rt::IAccelStruct *	VK_Lighting_FrameTlas( bool *real );
nvrhi::IBuffer *		VK_Lighting_Constants( void );
nvrhi::ITexture *		VK_Lighting_LitImage( void );
void					VK_Lighting_RenderSize( int *width, int *height );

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
void					VK_Forward_PrepareMaterial( const idMaterial *material, nvrhi::RasterCullMode cull, int biasIndex, bool packed );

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
	nvrhi::IBuffer *			lightingConstants;	// LightingConstants (binding 256), uploaded before readyPass
	nvrhi::IBuffer *			lights;				// vkGpuLight_t list
	const vkLightBounds_t *		bounds;
	int							numLights;
	int							numWorldLights;		// lights after numLights that don't reach into the view
	const vkGpuLight_t *		lightList;			// the CPU's copy of lights, numLights + numWorldLights
	nvrhi::ITexture *			litImage;			// r_vkShowGI draws over it
	nvrhi::rt::IAccelStruct *	tlas;				// the frame's TLAS or an empty one
	bool						tlasReal;
	bool						shadows;			// r_vkShadows
	int							tlasPass;
	int							readyPass;			// the lights, the HZB and the decals for rays are there when it is done
	int							renderWidth, renderHeight;
} vkGIInputs_t;

void					VK_GI_Init( void );
void					VK_GI_Shutdown( void );
// the targets the lighting module binds (GI result at gather resolution, fog volume)
void					VK_GI_EnsureTargets( void );
// adds the GI world, fog and gather passes; returns the pass the deferred lighting waits for, -1 for none
int						VK_GI_AddPasses( const viewDef_t *view, const vkGIInputs_t &in );
bool					VK_GI_Active( void );				// this view has a GI result
void					VK_GI_AddDebugPass( void );			// r_vkShowGI, after the lit image is complete
int						VK_GI_Load( void );					// r_vkGIAuto: 0 full, 1 fewer rays, 2 fewest
bool					VK_Graph_ResolutionHeld( void );	// a benchmark wants equal work every frame
bool					VK_GI_BounceOpen( void );			// this view's bounce light gets no ambient occlusion on top (r_vkGIContact)
int						VK_GI_Mode( void );					// r_vkGIMode of this view
nvrhi::ITexture *		VK_GI_Irradiance( int channel );	// 0..2: SH of red, green, blue; 3: gather guide
int						VK_GI_GatherScale( void );
// fog of this view: params = near, far, slices, enabled
bool					VK_GI_Fog( float params[4] );
nvrhi::ITexture *		VK_GI_FogVolume( void );
// what the reflections share with the GI world
void					VK_GI_WorldItems( nvrhi::BindingSetDesc &desc );	// GI constants, surfaces, volumes, radiance cache
void					VK_GI_SurfaceItems( nvrhi::BindingSetDesc &desc );	// depth, ids and normals of the pixels (slots 1 to 3)
void					VK_Refl_GBufferItems( nvrhi::BindingSetDesc &desc );	// these and albedo, specular, parameters (slots 5 to 7)
int						VK_GI_WorldPassHandle( void );		// the pass that shades the radiance cache, -1 for none
bool					VK_GI_LostLights( float mins[4], float maxs[4] );	// where lights went out in this frame
bool					VK_GI_VolumesValid( void );			// the irradiance volumes hold light
// the light table entries of a lit particle surface of the current view (bindless slot of the table, first entry,
// vertexes per entry as a shift or -1 for one entry); false when the surface isn't lit
bool					VK_GI_ParticleLight( const drawSurf_t *surf, int &slot, int &index, int &shift );
float					VK_GI_ParticleLightMin( void );

/*
================================================================================================

	Particle collisions (vk_particles.cpp)

================================================================================================
*/

void					VK_Particles_Init( void );
void					VK_Particles_Shutdown( void );
// once per frame, in the first 3D view with a TLAS: the collision pass of the particles the front end
// registered this frame (vk_particles.h). Before VK_Lighting_AddPasses: the particles' light reads its vertexes
void					VK_Particles_AddPasses( int tlasPass );
// the collided vertexes of a registered particle surface this frame; false: draw tri's own vertexes
bool					VK_Particles_Geometry( const srfTriangles_t *tri, nvrhi::IBuffer **buffer, uint64_t *offset );

/*
====================
VK_Hash

	lowbias32 (Chris Wellons), the same as Hash in glow_quad.glsl
====================
*/
inline uint32_t VK_Hash( uint32_t x ) {
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

/*
====================
VK_RandomFloat

	From 0 to 1. Not idRandom2: sparks and embers are worked out again every frame, on the graphics card too, and
	have to come out the same from the same seed.
====================
*/
inline float VK_RandomFloat( uint32_t &state ) {
	state = VK_Hash( state + 0x9e3779b9U );
	return (float)( state >> 8 ) * ( 1.0f / 16777216.0f );
}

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
// the first surface of the level, a door or another solid thing between two points
class idRenderWorldLocal;
bool					VK_SparkLights_Trace( const idRenderWorldLocal *world, const idVec3 &start, const idVec3 &end, idVec3 &point, idVec3 &normal );

/*
================================================================================================

	Electric arcs (vk_arcs.cpp)

================================================================================================
*/

// a discharge of this frame: a few forked arcs from one place, striking for a moment
typedef struct {
	uint64_t				key;		// the same in every frame of the discharge
	idVec3					origin;
	idVec3					dir;		// the side the arcs leave to; of arcs that crawl, away from their surface
	idVec3					end;		// of a fixed one
	idVec3					color;
	float					reach;		// how far the arcs jump (units)
	float					width;		// of the cores, times r_vkArcWidth
	float					light;		// of the flash, times r_vkArcFlash
	float					age;		// seconds
	float					duration;
	int						numArcs;
	uint32_t				seed;
	bool					fixed;		// between origin and end, instead of to the surfaces within reach
	bool					crawl;		// over the surface around origin
	bool					steady;		// never over
} vkArcSource_t;
void					VK_Arcs_Init( void );
void					VK_Arcs_Shutdown( void );
idVec3					VK_Arcs_Color( void );
void					VK_Arcs_AddSource( const vkArcSource_t &source );
// the main view: this frame's arcs go to the graphics card; the draw after the view's shader passes
void					VK_Arcs_AddPasses( const viewDef_t *view );
void					VK_Arcs_Draw( void );
void					VK_Arcs_Lights( std::vector<vkParticleLight_t> &out );
// vk_sparks.cpp: the bursts of the level's sparking panels that begin with an arc; a single burst of sparks from the
// view's time start on (seconds), electric ones are cold
void					VK_Sparks_AddArcs( float chance, float reach );
void					VK_Sparks_AddOneShot( const idVec3 &origin, const idVec3 &dir, const idVec3 &color, int count, float speed, float cone, bool cold, float start );

/*
================================================================================================

	Smoke, steam, dust and fire as live gas (vk_gas.cpp, vk_gas_effects.cpp)

================================================================================================
*/

// room temperature (vk_temperature.cpp): frost on the surfaces of freezing rooms, shimmer in the air of hot ones
void					VK_Temperature_Init( void );
void					VK_Temperature_Shutdown( void );
nvrhi::ITexture *		VK_Temperature_Volume( void );
nvrhi::IBuffer *		VK_Temperature_Constants( void );
bool					VK_Temperature_BeginView( const viewDef_t *view );	// true: frost in this view (MATERIAL_FROST)
void					VK_Temperature_Shimmer( nvrhi::ICommandList *cmd );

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
int						VK_Lighting_YoungestLight( void );	// least age of this view's lights in frames, VK_LIGHT_AGE_SETTLED = none came on lately

/*
================================================================================================

	3D blood on the graphics card (vk_fluid.cpp). framework/fluid/FluidGpu.h has what the fluid's thread calls.

================================================================================================
*/

namespace fluid { struct gpuRegion_t; }

void					VK_Fluid_Init( void );
void					VK_Fluid_Shutdown( void );
// the main view, once per frame: simulates and makes the surface a later frame shows
void					VK_Fluid_AddPasses( void );
// the scene, per view: size of the surface this frame shows, its pieces, and the copy into the scene's buffers
bool					VK_Fluid_BeginView( uint32_t *numVerts, uint32_t *numIndexes );
const struct fluid::gpuRegion_t *VK_Fluid_FindRegion( uint32_t key );
void					VK_Fluid_CopySet( nvrhi::ICommandList *cmd, nvrhi::IBuffer *verts, uint32_t firstVert,
							nvrhi::IBuffer *indexes, uint32_t firstIndex );
float					VK_Graph_FluidMs( void );	// GPU time of the "blood" passes of the last finished frame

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

/*
================================================================================================

	Motion vectors of vertexes that move inside their model (vk_motion.cpp)

================================================================================================
*/

void					VK_Motion_Init( void );
void					VK_Motion_Shutdown( void );
// the GPU scene, per view, like the wind deformation above. Track: the geometry (an index in the view's table)
// has vertexes that move; key names the mesh in every frame, version its positions (0 = new in every frame)
void					VK_Motion_BeginView( bool historyView );
void					VK_Motion_Track( int geometry, uint64_t key, uint64_t version );
void					VK_Motion_EndView( std::vector<vkGpuGeometry_t> &geometries );
void					VK_Motion_PrepareView( nvrhi::IBuffer *dynamicVertices );
void					VK_Motion_Record( nvrhi::ICommandList *cmd );
// last frame's positions, 3 floats each, for MotionVector() in material_eval.glsl; never NULL after Init
nvrhi::IBuffer *		VK_Motion_History( void );

void					VK_Skin_Init( void );
void					VK_Skin_Shutdown( void );
// the GPU scene, per view, like the wind deformation above
void					VK_Skin_BeginView( void );
bool					VK_Skin_Accept( const srfTriangles_t *tri );
void					VK_Skin_AddJob( const srfTriangles_t *tri, uint32_t dynamicFirst );
bool					VK_Skin_Wrinkles( const srfTriangles_t *tri );
void					VK_Skin_PrepareView( nvrhi::IBuffer *dynamicVertices );
void					VK_Skin_Record( nvrhi::ICommandList *cmd );
int						VK_Skin_ViewSurfaces( void );
uint64_t				VK_Skin_PoolBytes( void );
uint64_t				VK_Skin_UsedBytes( void );
// vk_scene.cpp: where this view has the posed vertexes and the drawn indexes of a surface, false = it has none
bool					VK_Scene_PosedMesh( const drawSurf_t *surf, uint32_t &firstVertex, uint32_t &firstIndex, uint32_t &numIndexes );
// the vertexes of a surface for the CPU, posed now when the graphics card was going to do it
const void *			VK_SurfaceVertexes( const srfTriangles_t *tri );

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
// the same for an animated mesh that has no static slot because its vertexes
// are streamed every frame: list points at the level's indexes in CPU memory (valid until the next view)
bool					VK_Lod_SelectStreamed( const drawSurf_t *surf, const idBounds &localBounds, const void *verts, int numVerts,
							const void *indexes, int numIndexes, int &lod, const uint32_t *&list, uint32_t &count );
int						VK_Lod_Surfaces( void );
// the static index pool of the GPU scene (vk_scene.cpp), for the simplified levels
bool					VK_Scene_AllocIndexes( const uint32_t *indexes, uint32_t count, vkRange_t &range );
void					VK_Scene_FreeIndexes( const vkRange_t &range );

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
// a mesh of its own in the static pools, not tied to a vertex cache block; -1 = no room
int						VK_Scene_AddStaticMesh( const void *drawVerts, uint32_t numVerts, const uint32_t *indexes, uint32_t numIndexes,
							const vkMeshletData_t &meshlets, const idBounds &bounds );
void					VK_Scene_FreeStaticMesh( int slot );
bool					VK_Scene_StaticMeshRanges( int slot, vkRange_t &vertexes, vkRange_t &indexes );
bool					VK_Scene_StaticSurface( const drawSurf_t *surf, const void *indexes, vkRange_t &vertexes, vkRange_t &indexRange );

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
	uint32_t					frame;				// this and the next two are in the lighting constants, 3 x 4 and 4 values
	const float *				invRows;
	const float *				viewOrigin;
} vkReflectionInputs_t;

void					VK_Reflections_Init( void );		// after VK_GI_Init
void					VK_Reflections_Shutdown( void );
// adds the probe capture and reflection passes after the deferred lighting; returns the reflection pass, -1 for none
int						VK_Reflections_AddPasses( const viewDef_t *view, const vkReflectionInputs_t &in );
// constants (258), probe cubes (26) and infos (27); true when the reflections of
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
// adds the bounce light and the mirror image of a see-through surface that lamps light (r_vkTranslucentBounce); does
// nothing for other surfaces
void					VK_Glass_DrawLitSurface( const drawSurf_t *surf );
void					VK_Glass_PrepareMaterial( const idMaterial *material, nvrhi::RasterCullMode cull, bool packed );
bool					VK_Glass_WindowReady( const drawSurf_t *surf );

// the sky of Mars (vk_sky.cpp, MarsSky.h)
typedef struct {				// slot in the bindless table, sampler
	int			noise[2];
	int			land[2];
	int			landDepth[2];
	int			fog[2];				// slot -1: none
} vkSkyTextures_t;
typedef struct {				// dust* of GIConstants in shaders/gi_common.glsl
	float		origin[4];			// w: extinction per unit, 0 = no dust
	float		size[4];			// 1 / size of the box
	float		wind[4];			// how far it has come, z: storm
	float		color[4];
	uint32_t	noise[4];
} vkSkyDust_t;
void					VK_Sky_Init( void );				// before VK_GI_Init
void					VK_Sky_Shutdown( void );
void					VK_Sky_BeginView( const viewDef_t *view );	// before VK_Scene_BuildView
const struct marsSkyView_s *	VK_Sky_View( void );		// NULL: this view shows no such sky
void					VK_Sky_Textures( vkSkyTextures_t &out );
uint32_t				VK_Sky_MapCode( void );				// the sky for rays, as VK_TextureCode
nvrhi::ITexture *		VK_Sky_Air( void );					// which places are outdoors; never NULL
void					VK_Sky_Dust( vkSkyDust_t &out );

// skin subsurface scattering (vk_sss.cpp)
void					VK_SSS_Init( void );
void					VK_SSS_Shutdown( void );
// blurs the skin pixels of the main view's lit image; returns the last pass, -1 when off
int						VK_SSS_AddPasses( const viewDef_t *view, nvrhi::ITexture *litImage, int renderWidth, int renderHeight );
// light through thin skin (r_sssTransmit): constants of the lighting pass, which sends the rays
void					VK_SSS_PrepareTransmission( bool shadowRays );
void					VK_SSS_WriteTransmission( nvrhi::ICommandList *cmd );
nvrhi::IBuffer *		VK_SSS_TransmissionConstants( void );

// virtual texturing (vk_vt.cpp, VirtualTexture.cpp)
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

// MIP feedback of the material passes (vk_stream.cpp)
void					VK_Stream_Init( void );
void					VK_Stream_Shutdown( void );
nvrhi::IBuffer *		VK_Stream_FeedbackBuffer( void );
// push constant flags of the material passes for this view (0 = no feedback); polls finished readbacks
uint32_t				VK_Stream_BeginView( bool historyView );
void					VK_Stream_ClearFeedback( nvrhi::ICommandList *cmd );	// before the material passes
void					VK_Stream_CopyFeedback( nvrhi::ICommandList *cmd );	// after them

/*
================================================================================================

	Resolve and post-processing (vk_post.cpp)

================================================================================================
*/

void					VK_Post_Init( void );
void					VK_Post_Shutdown( void );
// before the view's passes: true when the view goes through the post chain. Then the view is drawn at render
// resolution into VK_Post_SceneRect() and its projection matrix carries this frame's jitter.
bool					VK_Post_BeginView( const viewDef_t *view, bool historyView );
// a dark look cvar as this view's level shows it. former = its value before the dark look
float					VK_Look_Value( const viewDef_t *view, float value, float former );
// contrast and exposure that the view will get, and r_vkDarkShine: for KeepShine() in reflect_common.glsl
void					VK_Look_Shine( const viewDef_t *view, float shine[4] );
bool					VK_Post_Active( void );
nvrhi::ITexture *		VK_Post_TonedView( int rect[4] );	// this frame's tone mapped 3D view, NULL = none
void					VK_Post_SceneRect( int rect[4] );	// top down, in the window framebuffer
// after all of the view's surfaces: temporal upscale and the post chain into the view's area
void					VK_Post_Resolve( nvrhi::ICommandList *cmd, const viewDef_t *view, bool lit );
// water, blood, frost and fogging on the glass in front of the player's eyes (vk_visor.cpp, r_vkVisor)
void					VK_Visor_Init( void );
void					VK_Visor_Shutdown( void );
void					VK_Visor_BeginView( const viewDef_t *view, const int outRect[4] );
// the image the final pass should read: the view through the visor, or source while the visor is clean
nvrhi::ITexture *		VK_Visor_Resolve( nvrhi::ICommandList *cmd, nvrhi::ITexture *source );
// AMD FSR 3.1's upscaler in place of our own (vk_fsr.cpp, r_vkFSR)
void					VK_Fsr_Shutdown( void );
float					VK_Fsr_Scale( void );		// largest render resolution per axis, 0 when off
float					VK_Fsr_TextureDetail( void );	// size of an output pixel in render pixels, for the current view
bool					VK_Fsr_BeginView( int renderWidth, int renderHeight, int outWidth );
void					VK_Fsr_KeepSolidScene( nvrhi::ICommandList *cmd );
void					VK_Fsr_MaskTranslucent( nvrhi::ICommandList *cmd );
bool					VK_Fsr_Upscale( nvrhi::ICommandList *cmd, const viewDef_t *view, nvrhi::ITexture *output, int outWidth, int outHeight,
							const float jitter[2], const float previousJitter[2], float frameTime, bool reset );

/*
================================================================================================

	AMD's denoiser for ray traced light (vk_denoiser.cpp, r_vkDenoiser)

================================================================================================
*/

typedef enum {
	DENOISE_PT_DIFFUSE,
	DENOISE_PT_SPECULAR,
	DENOISE_REFLECTIONS,
	DENOISE_COUNT
} denoiseSignal_t;

typedef struct {
	nvrhi::ITexture *			signal;				// rgb: light, a: how far away the mirrored thing is, 0 = as in the neighbors, less = unknown
	nvrhi::ITexture *			guide;				// octahedral normal, view distance (0: no surface), roughness
	nvrhi::ITexture *			prevGuide;			// last frame's
	int							width, height;		// of the view in these images
	int							scale, cell;		// a texel stands for pixel cell of the scale x scale pixels it covers
	bool						history;			// last frame showed the same view
	const float *				invRows;			// 3 x 4 and 4 values of the lighting constants
	const float *				viewOrigin;
} vkDenoiserInputs_t;

void					VK_Denoiser_Init( void );
void					VK_Denoiser_Shutdown( void );
bool					VK_Denoiser_Active( denoiseSignal_t signal );
nvrhi::ITexture *		VK_Denoiser_Prepare( denoiseSignal_t signal, const vkDenoiserInputs_t &in );
void					VK_Denoiser_Dispatch( nvrhi::ICommandList *cmd, denoiseSignal_t signal );
void					VK_Denoiser_Free( denoiseSignal_t signal );

/*
================================================================================================

	Path tracer (vk_pathtracer.cpp)

================================================================================================
*/

typedef struct {
	nvrhi::IBuffer *			lightingConstants;	// LightingConstants (binding 256)
	nvrhi::IBuffer *			lights;				// this view's light list (the world light grid indexes it)
	nvrhi::ITexture *			litImage;			// written instead of the deferred lighting pass
	nvrhi::rt::IAccelStruct *	tlas;
	bool						tlasReal;
	int							tlasPass;
	int							giPass;				// the GI world pass (light grid, volumes, radiance cache)
	int							renderWidth, renderHeight;
	const float *				invRows;			// 3 x 4, 4 and 4 values of the lighting constants
	const float *				w0;
	const float *				viewOrigin;
} vkPathTracerInputs_t;

void					VK_PT_Init( void );		// after VK_GI_Init
void					VK_PT_Shutdown( void );
// after the GI passes: true when the path tracer lights this view (the deferred lighting and the
// reflection passes are then left out)
bool					VK_PT_AddPasses( const viewDef_t *view, const vkPathTracerInputs_t &in );
bool					VK_PT_Wanted( void );	// before the GI passes: does it look like this view will be path traced?

/*
================================================================================================

	Glowing surfaces as lights of the path traced picture (vk_glow.cpp). The GI world pass runs its compute passes.

================================================================================================
*/

void					VK_Glow_Init( void );	// before VK_GI_Init
void					VK_Glow_Shutdown( void );
bool					VK_Glow_Prepare( const viewDef_t *view );	// true: this view has glow lights
bool					VK_Glow_Active( void );
const void *			VK_Glow_Key( void );
void					VK_Glow_Items( nvrhi::BindingSetDesc &desc );		// what glow_lights.glsl reads
void					VK_Glow_BuildItems( nvrhi::BindingSetDesc &desc );
void					VK_Glow_CellItems( nvrhi::BindingSetDesc &desc );
void					VK_Glow_Upload( nvrhi::ICommandList *cmd, uint32_t &places, uint32_t &draws );

void					VK_GI_LightGridItems( nvrhi::BindingSetDesc &desc );	// the world light grid (slot 21)

/*
================================================================================================

	Dear ImGui renderer (vk_imgui.cpp)

================================================================================================
*/

void					VK_ImGui_Draw( nvrhi::ICommandList *cmd, nvrhi::IFramebuffer *fb, int width, int height );

extern idCVar r_vkVertexMotion;	// vk_motion.cpp
extern idCVar r_vkHDROutput;
extern idCVar r_vkHDRPaperWhite;
extern idCVar r_vkHDRPeak;
extern idCVar r_vkHDRTest;

// what is left of a surface's light when it is burnt, see idRenderWorld::SetCharred(). Less than this and a heap
// of burnt pieces is a black hole without any shape, as the contrast of the picture takes the rest
ID_INLINE float VK_CharredDiffuse( float charred ) {
	return 1.0f - 0.66f * charred;
}

ID_INLINE float VK_CharredSpecular( float charred ) {
	return 1.0f - 0.50f * charred;
}

#endif // __VK_LOCAL_H__
