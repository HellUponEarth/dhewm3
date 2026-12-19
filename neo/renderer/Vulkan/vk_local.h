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

#include "renderer/Vulkan/vk_public.h"

const int VK_MAX_FRAMES					= 2;
const int VK_MAX_SWAPCHAIN_IMAGES		= 8;
const int VK_INITIAL_BINDLESS_CAPACITY	= 8192;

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

	// capabilities (all required by the minimum spec, kept for reporting)
	bool						rayQuery;
	bool						meshShader;
	float						maxAnisotropy;
	char						deviceName[256];
	char						driverVersion[64];
	char						apiVersion[32];
} vkState_t;

extern vkState_t vkr;

extern idCVar r_vkValidation;
extern idCVar r_vkDevice;

vkFrame_t &				VK_CurrentFrame( void );
// the frame list, opened on first use in a frame
nvrhi::ICommandList *	VK_FrameList( void );
// where texture uploads go right now: the frame list while a frame is recorded, else the upload list
nvrhi::ICommandList *	VK_UploadList( void );
// counts staged upload bytes and executes the upload list early when it grew large (not during a frame)
void					VK_NoteUpload( uint64_t bytes );
// executes everything recorded so far and waits for the GPU (glReadPixels, glFinish, shutdown);
// a frame that was being recorded continues in a fresh frame list
void					VK_SubmitAndWait( void );
// executes the frame, presents it and advances to the next frame
void					VK_EndFrame( void );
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
const vkShaderBinary_t *VK_FindShaderBinary( const char *name );

/*
================================================================================================

	Dear ImGui renderer (vk_imgui.cpp)

================================================================================================
*/

void					VK_ImGui_Draw( nvrhi::ICommandList *cmd, nvrhi::IFramebuffer *fb, int width, int height );

#endif // __VK_LOCAL_H__
// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
