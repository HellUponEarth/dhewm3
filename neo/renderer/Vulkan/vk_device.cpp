/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Vulkan instance, device and swapchain, the NVRHI device on top of them, and the frame loop.
//
// The engine requires hardware ray tracing (VK_KHR_ray_query + VK_KHR_acceleration_structure), mesh
// shaders (VK_EXT_mesh_shader) and bindless descriptors on Vulkan 1.3: NVIDIA RTX 20, AMD RX 6000,
// Intel Arc or newer. Devices without them are rejected with a message.
//
// Vulkan entry points come from Vulkan-Hpp's dynamic dispatcher (the one NVRHI uses too), loaded
// through SDL so both use the same Vulkan loader. Nothing links against the Vulkan SDK.

// Vulkan first: SDL_vulkan.h defines its own handle types (with VK_NULL_HANDLE 0) when vulkan.h isn't
// included yet, which breaks Vulkan-Hpp. Same configuration as NVRHI's sources (src/vulkan/vulkan-backend.h).
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
#include <nvrhi/vulkan.h>
#include <nvrhi/validation.h>
#include <mutex>
#include <string>
#include <vector>

#include "sys/sys_sdl.h"
#if SDL_VERSION_ATLEAST(3, 0, 0)
  #include <SDL3/SDL_vulkan.h>
#else
  #include <SDL_vulkan.h>
#endif

#include "sys/platform.h"
#include "framework/CrashReport.h"
#include "sys/crash_public.h"
#include "framework/Licensee.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"

#include "framework/FrameTimes.h"
#include "renderer/Vulkan/vk_local.h"

// the storage of Vulkan-Hpp's default dispatcher, shared with NVRHI (its static library doesn't define it)
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

vkState_t vkr;

idCVar r_vkHDROutput( "r_vkHDROutput", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"send HDR to the monitor when it is in HDR mode: lamps, fire and sparks shine brighter than white, the rest of the picture stays as dark as it is" );
idCVar r_vkHDRPaperWhite( "r_vkHDRPaperWhite", "200", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "r_vkHDROutput: brightness of plain white, the menus and the HUD, in nits", 80, 500 );
idCVar r_vkHDRPeak( "r_vkHDRPeak", "800", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE, "r_vkHDROutput: the brightest the monitor can show, in nits", 200, 4000 );
// for the setup window (framework/HDRSetup.cpp), which can't see the swapchain
idCVar r_vkHDRActive( "r_vkHDRActive", "0", CVAR_RENDERER | CVAR_INTEGER | CVAR_NOCHEAT, "internal: what the monitor gets right now: 0 = a normal picture, 1 = HDR10, 2 = scRGB", 0, 2 );
idCVar r_vkHDRTest( "r_vkHDRTest", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_NOCHEAT,
	"internal: the test picture of hdrSetup for r_vkHDRPeak: a square as bright as the signal goes with a cross of r_vkHDRPeak nits in it" );
idCVar r_vkMemoryBlocks( "r_vkMemoryBlocks", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_INIT,
	"Vulkan renderer: ray tracing structures share large blocks of video memory; 0 = each asks the driver for memory of its own, "
	"which can take milliseconds in a frame with many new ones" );
idCVar r_vkValidation( "r_vkValidation", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: enable the Khronos validation layer and NVRHI's validation (slow, needs vid_restart)" );
idCVar r_vkAsyncCompute( "r_vkAsyncCompute", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: run the async passes (TLAS, light grid, GI, particles) on a compute-only queue so they "
	"overlap the graphics passes; 0 runs them on the graphics queue (needs vid_restart)" );
idCVar r_vkCopyQueue( "r_vkCopyQueue", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: new meshes and textures are copied to the graphics card by its copy queue, while it goes on drawing; "
	"0, or a card without one: between two pieces of drawing (needs vid_restart)" );
idCVar r_vkDevice( "r_vkDevice", "-1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: index of the physical device to use, -1 picks the best one (needs vid_restart)" );

// the native objects NVRHI doesn't own
static struct {
	vk::Instance				instance;
	vk::DebugUtilsMessengerEXT	messenger;
	vk::SurfaceKHR				surface;
	vk::PhysicalDevice			physicalDevice;
	vk::Device					device;
	uint32_t					queueFamily;
	vk::Queue					queue;
	// a queue family that computes but doesn't draw (AMD, NVIDIA, Intel all have one): async compute
	int							computeFamily;	// -1 = none, async passes run on the graphics queue
	vk::Queue					computeQueue;
	int							copyFamily;		// one that only copies, -1 = none
	vk::Queue					copyQueue;
	vk::PipelineCache			pipelineCache;	// loaded from / saved to VK_PIPELINE_CACHE_FILE
	size_t						pipelineCacheBytes;	// of the file; the cache only ever grows
	nvrhi::vulkan::DeviceHandle	nvrhiDevice;	// unwrapped, for the semaphore functions

	vk::SwapchainKHR			swapchain;
	vk::Format					swapFormat;
	vk::Image					swapImages[VK_MAX_SWAPCHAIN_IMAGES];
	vk::Semaphore				acquireSemaphores[VK_MAX_SWAPCHAIN_IMAGES + 1];
	vk::Semaphore				presentSemaphores[VK_MAX_SWAPCHAIN_IMAGES];
	int							acquireIndex;
	bool						swapchainDirty;
	int							swapInterval;
	int							createdSwapInterval;

	idStrList					deviceExtensions;
	idStrList					instanceExtensions;

	// optional extensions
	bool						checkpoints;	// VK_NV_device_diagnostic_checkpoints
	bool						deviceFault;	// VK_EXT_device_fault
	bool						memoryBudget;	// VK_EXT_memory_budget
	bool						lost;
} native;

/*
================================================================================================

	Messages

================================================================================================
*/

// the validation layer and NVRHI call these while they hold their own locks,
// often on worker threads. Printing from there is unsafe: during a level load common->Printf updates the
// loading screen, which renders a whole frame and re-enters the layer (it threw std::system_error from its
// mutex). So the callbacks only queue the text, VK_FlushMessages() prints it from the main thread.
struct vkQueuedMessage_t {
	bool		warning;
	std::string	text;
};
static std::mutex						vkMessageLock;
static std::vector<vkQueuedMessage_t>	vkMessageQueue;
static int								vkMessagesDropped;
static const size_t						VK_MAX_QUEUED_MESSAGES = 256;

/*
====================
VK_QueueMessage
====================
*/
void VK_QueueMessage( bool warning, const char *prefix, const char *text ) {
	std::lock_guard<std::mutex> lock( vkMessageLock );
	if ( vkMessageQueue.size() >= VK_MAX_QUEUED_MESSAGES ) {
		vkMessagesDropped++;
		return;
	}
	vkQueuedMessage_t msg;
	msg.warning = warning;
	msg.text = prefix;
	msg.text += text ? text : "";
	vkMessageQueue.push_back( std::move( msg ) );
}

/*
====================
VK_FlushMessages
====================
*/
void VK_FlushMessages( void ) {
	static bool flushing = false;
	if ( flushing ) {
		return;		// a printed line updated the loading screen, which ends in another flush
	}
	std::vector<vkQueuedMessage_t> messages;
	int dropped;
	{
		std::lock_guard<std::mutex> lock( vkMessageLock );
		messages.swap( vkMessageQueue );
		dropped = vkMessagesDropped;
		vkMessagesDropped = 0;
	}
	if ( messages.empty() && !dropped ) {
		return;
	}
	flushing = true;
	for ( size_t i = 0; i < messages.size(); i++ ) {
		if ( messages[i].warning ) {
			common->Warning( "%s", messages[i].text.c_str() );
		} else {
			common->Printf( "%s\n", messages[i].text.c_str() );
		}
	}
	if ( dropped ) {
		common->Warning( "Vulkan: %d more renderer messages dropped", dropped );
	}
	flushing = false;
}

/*
===============================================================================

	idVkMessageCallback

	Passes the messages of the graphics library on to the console.

===============================================================================
*/

class idVkMessageCallback : public nvrhi::IMessageCallback {
public:
	void message( nvrhi::MessageSeverity severity, const char *messageText ) override {
		switch ( severity ) {
		case nvrhi::MessageSeverity::Info:
			if ( r_vkValidation.GetBool() ) {
				VK_QueueMessage( false, "NVRHI: ", messageText );
			}
			break;
		case nvrhi::MessageSeverity::Warning:
			VK_QueueMessage( true, "NVRHI: ", messageText );
			break;
		default:
			VK_QueueMessage( true, "NVRHI error: ", messageText );
			break;
		}
	}
};
static idVkMessageCallback vkMessages;

/*
====================
VK_DebugCallback
====================
*/
static VKAPI_ATTR VkBool32 VKAPI_CALL VK_DebugCallback( VkDebugUtilsMessageSeverityFlagBitsEXT severity,
		VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT *data, void * ) {
	if ( severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ) {
		VK_QueueMessage( true, "Vulkan validation: ", data->pMessage );
	} else if ( severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ) {
		VK_QueueMessage( false, "Vulkan validation: ", data->pMessage );
	}
	return VK_FALSE;
}

/*
================================================================================================

	Stream buffers

================================================================================================
*/

/*
====================
idVkStreamBuffer::Init
====================
*/
void idVkStreamBuffer::Init( uint64_t size ) {
	chunkSize = size;
	current = 0;
}

/*
====================
idVkStreamBuffer::Shutdown
====================
*/
void idVkStreamBuffer::Shutdown() {
	for ( int i = 0; i < chunks.Num(); i++ ) {
		if ( chunks[i]->mapped ) {
			vkr.device->unmapBuffer( chunks[i]->buffer );
		}
		delete chunks[i];
	}
	chunks.Clear();
	current = 0;
}

/*
====================
idVkStreamBuffer::Reset
====================
*/
void idVkStreamBuffer::Reset() {
	for ( int i = 0; i < chunks.Num(); i++ ) {
		chunks[i]->used = 0;
	}
	current = 0;
}

/*
====================
idVkStreamBuffer::BytesUsed
====================
*/
uint64_t idVkStreamBuffer::BytesUsed() const {
	uint64_t total = 0;
	for ( int i = 0; i < chunks.Num(); i++ ) {
		total += chunks[i]->used;
	}
	return total;
}

/*
====================
idVkStreamBuffer::Alloc
====================
*/
nvrhi::IBuffer *idVkStreamBuffer::Alloc( const void *data, uint64_t size, uint64_t align, uint64_t *offset ) {
	while ( 1 ) {
		if ( current < chunks.Num() ) {
			vkStreamChunk_t *c = chunks[current];
			uint64_t start = ( c->used + align - 1 ) & ~( align - 1 );
			if ( start + size <= c->size ) {
				memcpy( c->mapped + start, data, size );
				c->used = start + size;
				*offset = start;
				return c->buffer;
			}
			current++;
			continue;
		}

		// a new chunk; it stays mapped for its whole life (host visible memory, written by the CPU only
		// while no frame that uses it is in flight)
		vkStreamChunk_t *c = new vkStreamChunk_t;
		c->size = Max( chunkSize, size );
		c->used = 0;
		nvrhi::BufferDesc desc;
		desc.byteSize = c->size;
		desc.debugName = "idVkStreamBuffer";
		desc.isVertexBuffer = true;
		desc.isIndexBuffer = true;
		desc.cpuAccess = nvrhi::CpuAccessMode::Write;
		desc.initialState = nvrhi::ResourceStates::VertexBuffer | nvrhi::ResourceStates::IndexBuffer;
		desc.keepInitialState = true;
		c->buffer = vkr.device->createBuffer( desc );
		c->mapped = c->buffer ? (byte *)vkr.device->mapBuffer( c->buffer, nvrhi::CpuAccessMode::Write ) : NULL;
		if ( !c->mapped ) {
			common->Warning( "idVkStreamBuffer: couldn't create a %u KB buffer", (unsigned int)( c->size >> 10 ) );
			delete c;
			return NULL;
		}
		chunks.Append( c );
		current = chunks.Num() - 1;
	}
}

/*
================================================================================================

	Instance and device

================================================================================================
*/

/*
====================
VK_HasExtension
====================
*/
static bool VK_HasExtension( const std::vector<vk::ExtensionProperties> &list, const char *name ) {
	for ( size_t i = 0; i < list.size(); i++ ) {
		if ( !strcmp( list[i].extensionName, name ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
VK_CreateInstance
====================
*/
static bool VK_CreateInstance( void ) {
	PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
	if ( !gipa ) {
		common->Warning( "Vulkan: no Vulkan loader found (%s)", SDL_GetError() );
		return false;
	}
	VULKAN_HPP_DEFAULT_DISPATCHER.init( gipa );

	uint32_t loaderVersion = VK_API_VERSION_1_0;
	if ( VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceVersion ) {
		loaderVersion = vk::enumerateInstanceVersion();
	}
	if ( loaderVersion < VK_API_VERSION_1_3 ) {
		common->Warning( "Vulkan: the Vulkan loader only supports %u.%u, 1.3 is required",
			VK_API_VERSION_MAJOR( loaderVersion ), VK_API_VERSION_MINOR( loaderVersion ) );
		return false;
	}

	// extensions SDL needs for the window surface
	native.instanceExtensions.Clear();
#if SDL_VERSION_ATLEAST(3, 0, 0)
	Uint32 sdlCount = 0;
	const char * const *sdlNames = SDL_Vulkan_GetInstanceExtensions( &sdlCount );
	for ( Uint32 i = 0; sdlNames && i < sdlCount; i++ ) {
		native.instanceExtensions.Append( sdlNames[i] );
	}
#else
	unsigned int sdlCount = 0;
	if ( !SDL_Vulkan_GetInstanceExtensions( (SDL_Window *)vkr.window, &sdlCount, NULL ) ) {
		common->Warning( "Vulkan: SDL_Vulkan_GetInstanceExtensions() failed: %s", SDL_GetError() );
		return false;
	}
	idList<const char *> sdlNames;
	sdlNames.SetNum( sdlCount );
	SDL_Vulkan_GetInstanceExtensions( (SDL_Window *)vkr.window, &sdlCount, sdlNames.Ptr() );
	for ( unsigned int i = 0; i < sdlCount; i++ ) {
		native.instanceExtensions.Append( sdlNames[i] );
	}
#endif

	const std::vector<vk::ExtensionProperties> available = vk::enumerateInstanceExtensionProperties();
	const bool debugUtils = r_vkValidation.GetBool() && VK_HasExtension( available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME );
	if ( debugUtils ) {
		native.instanceExtensions.Append( VK_EXT_DEBUG_UTILS_EXTENSION_NAME );
	}

	// without it the driver doesn't list the HDR formats
	if ( VK_HasExtension( available, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME ) ) {
		native.instanceExtensions.Append( VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME );
	}

	idList<const char *> layers;
	if ( r_vkValidation.GetBool() ) {
		std::vector<vk::LayerProperties> availableLayers = vk::enumerateInstanceLayerProperties();
		bool found = false;
		for ( size_t i = 0; i < availableLayers.size(); i++ ) {
			if ( !strcmp( availableLayers[i].layerName, "VK_LAYER_KHRONOS_validation" ) ) {
				found = true;
			}
		}
		if ( found ) {
			layers.Append( "VK_LAYER_KHRONOS_validation" );
		} else {
			common->Warning( "Vulkan: r_vkValidation is set but VK_LAYER_KHRONOS_validation isn't installed" );
		}
	}

	idList<const char *> extNames;
	for ( int i = 0; i < native.instanceExtensions.Num(); i++ ) {
		extNames.Append( native.instanceExtensions[i].c_str() );
	}

	vk::ApplicationInfo appInfo;
	appInfo.pApplicationName = GAME_NAME;
	appInfo.pEngineName = ENGINE_VERSION;
	appInfo.apiVersion = VK_API_VERSION_1_3;

	vk::InstanceCreateInfo info;
	info.pApplicationInfo = &appInfo;
	info.enabledExtensionCount = extNames.Num();
	info.ppEnabledExtensionNames = extNames.Ptr();
	info.enabledLayerCount = layers.Num();
	info.ppEnabledLayerNames = layers.Ptr();

	const vk::Result res = vk::createInstance( &info, NULL, &native.instance );
	if ( res != vk::Result::eSuccess ) {
		common->Warning( "Vulkan: vkCreateInstance() failed: %s", vk::to_string( res ).c_str() );
		return false;
	}
	VULKAN_HPP_DEFAULT_DISPATCHER.init( native.instance );

	if ( debugUtils ) {
		vk::DebugUtilsMessengerCreateInfoEXT dinfo;
		dinfo.messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning | vk::DebugUtilsMessageSeverityFlagBitsEXT::eError;
		dinfo.messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral | vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation
			| vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance;
		dinfo.pfnUserCallback = (vk::PFN_DebugUtilsMessengerCallbackEXT)VK_DebugCallback;
		if ( native.instance.createDebugUtilsMessengerEXT( &dinfo, NULL, &native.messenger ) != vk::Result::eSuccess ) {
			native.messenger = nullptr;
		}
	}
	return true;
}

/*
====================
VK_CreateSurface
====================
*/
static bool VK_CreateSurface( void ) {
	VkSurfaceKHR surface = VK_NULL_HANDLE;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	if ( !SDL_Vulkan_CreateSurface( (SDL_Window *)vkr.window, (VkInstance)native.instance, NULL, &surface ) ) {
#else
	if ( !SDL_Vulkan_CreateSurface( (SDL_Window *)vkr.window, (VkInstance)native.instance, &surface ) ) {
#endif
		common->Warning( "Vulkan: SDL_Vulkan_CreateSurface() failed: %s", SDL_GetError() );
		return false;
	}
	native.surface = surface;
	return true;
}

// extensions every device must have (see the minimum spec at the top of this file)
static const char *vkRequiredDeviceExtensions[] = {
	VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
	VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
	VK_KHR_RAY_QUERY_EXTENSION_NAME,
	VK_EXT_MESH_SHADER_EXTENSION_NAME,
};
// extensions used when present
extern idCVar r_vkOpacityMicromaps;

static const char *vkOptionalDeviceExtensions[] = {
	VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,		// the path tracer's sorted rays (r_vkPTSortRays)
	VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME,
	VK_EXT_MEMORY_BUDGET_EXTENSION_NAME,
	VK_EXT_DEVICE_FAULT_EXTENSION_NAME,
	VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME,
};

// the feature structs the renderer enables (also used to query support)
typedef vk::StructureChain<vk::PhysicalDeviceFeatures2,
	vk::PhysicalDeviceVulkan11Features,
	vk::PhysicalDeviceVulkan12Features,
	vk::PhysicalDeviceVulkan13Features,
	vk::PhysicalDeviceAccelerationStructureFeaturesKHR,
	vk::PhysicalDeviceRayQueryFeaturesKHR,
	vk::PhysicalDeviceMeshShaderFeaturesEXT> vkFeatureChain_t;

/*
====================
VK_FindAsyncComputeFamily

	Returns NULL if the device qualifies, otherwise why not
	a family that has compute but not graphics: work submitted there overlaps the graphics queue
====================
*/
static int VK_FindAsyncComputeFamily( vk::PhysicalDevice pd ) {
	std::vector<vk::QueueFamilyProperties> families = pd.getQueueFamilyProperties();
	for ( uint32_t i = 0; i < families.size(); i++ ) {
		if ( ( families[i].queueFlags & vk::QueueFlagBits::eCompute ) && !( families[i].queueFlags & vk::QueueFlagBits::eGraphics )
			&& families[i].queueCount > 0 && families[i].timestampValidBits > 0 ) {
			return (int)i;
		}
	}
	return -1;
}

/*
====================
VK_FindCopyFamily

	The copy engine shows up as a family that can do nothing else. The video families can copy as well, but belong to the decoder.
====================
*/
static int VK_FindCopyFamily( vk::PhysicalDevice pd ) {
	const vk::QueueFlags allowed = vk::QueueFlagBits::eTransfer | vk::QueueFlagBits::eSparseBinding | vk::QueueFlagBits::eProtected;
	const std::vector<vk::QueueFamilyProperties> families = pd.getQueueFamilyProperties();
	for ( size_t i = 0; i < families.size(); i++ ) {
		const vk::QueueFlags flags = families[i].queueFlags;
		if ( ( flags & vk::QueueFlagBits::eTransfer ) && ( flags & allowed ) == flags && families[i].queueCount > 0 ) {
			return (int)i;
		}
	}
	return -1;
}

/*
====================
VK_CheckDevice
====================
*/
static const char *VK_CheckDevice( vk::PhysicalDevice pd, uint32_t *queueFamily ) {
	const vk::PhysicalDeviceProperties props = pd.getProperties();
	if ( props.apiVersion < VK_API_VERSION_1_3 ) {
		return "Vulkan 1.3 is not supported";
	}

	const std::vector<vk::ExtensionProperties> exts = pd.enumerateDeviceExtensionProperties();
	for ( size_t i = 0; i < sizeof( vkRequiredDeviceExtensions ) / sizeof( vkRequiredDeviceExtensions[0] ); i++ ) {
		if ( !VK_HasExtension( exts, vkRequiredDeviceExtensions[i] ) ) {
			if ( !strcmp( vkRequiredDeviceExtensions[i], VK_KHR_RAY_QUERY_EXTENSION_NAME )
				|| !strcmp( vkRequiredDeviceExtensions[i], VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME ) ) {
				return "no hardware ray tracing (VK_KHR_ray_query)";
			}
			if ( !strcmp( vkRequiredDeviceExtensions[i], VK_EXT_MESH_SHADER_EXTENSION_NAME ) ) {
				return "no mesh shaders (VK_EXT_mesh_shader)";
			}
			return "no swapchain support";
		}
	}

	vkFeatureChain_t chain = pd.getFeatures2<vk::PhysicalDeviceFeatures2,
		vk::PhysicalDeviceVulkan11Features, vk::PhysicalDeviceVulkan12Features, vk::PhysicalDeviceVulkan13Features,
		vk::PhysicalDeviceAccelerationStructureFeaturesKHR, vk::PhysicalDeviceRayQueryFeaturesKHR,
		vk::PhysicalDeviceMeshShaderFeaturesEXT>();
	const vk::PhysicalDeviceVulkan12Features &f12 = chain.get<vk::PhysicalDeviceVulkan12Features>();
	const vk::PhysicalDeviceVulkan13Features &f13 = chain.get<vk::PhysicalDeviceVulkan13Features>();
	if ( !chain.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery
		|| !chain.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure ) {
		return "no hardware ray tracing";
	}
	if ( !chain.get<vk::PhysicalDeviceMeshShaderFeaturesEXT>().meshShader ) {
		return "no mesh shaders";
	}
	if ( !f12.descriptorIndexing || !f12.runtimeDescriptorArray || !f12.descriptorBindingPartiallyBound
		|| !f12.descriptorBindingSampledImageUpdateAfterBind || !f12.bufferDeviceAddress || !f12.timelineSemaphore ) {
		return "no bindless descriptors / buffer device addresses / timeline semaphores";
	}
	if ( !f13.synchronization2 ) {
		return "no synchronization2";
	}
	// NVRHI records every graphics pass with vkCmdBeginRendering and creates
	// pipelines without a render pass, both need the dynamicRendering feature (core in Vulkan 1.3).
	if ( !f13.dynamicRendering ) {
		return "no dynamic rendering";
	}
	if ( !chain.get<vk::PhysicalDeviceFeatures2>().features.textureCompressionBC ) {
		return "no BC texture compression";
	}
	// the material pass writes RG16 / R11G11B10F / RG16F
	// G-buffer images (supported by every GPU of the minimum spec)
	if ( !chain.get<vk::PhysicalDeviceFeatures2>().features.shaderStorageImageExtendedFormats ) {
		return "no extended storage image formats";
	}
	// the stage shaders clip mirror and portal views with gl_ClipDistance
	if ( !chain.get<vk::PhysicalDeviceFeatures2>().features.shaderClipDistance ) {
		return "no shaderClipDistance";
	}

	std::vector<vk::QueueFamilyProperties> families = pd.getQueueFamilyProperties();
	for ( uint32_t i = 0; i < families.size(); i++ ) {
		if ( !( families[i].queueFlags & vk::QueueFlagBits::eGraphics ) || !( families[i].queueFlags & vk::QueueFlagBits::eCompute ) ) {
			continue;
		}
		if ( pd.getSurfaceSupportKHR( i, native.surface ) ) {
			*queueFamily = i;
			return NULL;
		}
	}
	return "no queue that can draw and present to the window";
}

/*
====================
VK_PickPhysicalDevice
====================
*/
static bool VK_PickPhysicalDevice( void ) {
	std::vector<vk::PhysicalDevice> devices = native.instance.enumeratePhysicalDevices();
	if ( devices.empty() ) {
		common->Warning( "Vulkan: no Vulkan devices found" );
		return false;
	}

	int best = -1, bestScore = -1;
	uint32_t bestFamily = 0;
	for ( size_t i = 0; i < devices.size(); i++ ) {
		vk::PhysicalDeviceProperties props = devices[i].getProperties();
		uint32_t family = 0;
		const char *why = VK_CheckDevice( devices[i], &family );
		if ( why ) {
			common->Printf( "Vulkan device %d: %s - not usable: %s\n", (int)i, props.deviceName.data(), why );
			continue;
		}
		common->Printf( "Vulkan device %d: %s\n", (int)i, props.deviceName.data() );

		int score = 1;
		if ( props.deviceType == vk::PhysicalDeviceType::eDiscreteGpu ) {
			score = 4;
		} else if ( props.deviceType == vk::PhysicalDeviceType::eIntegratedGpu ) {
			score = 3;
		} else if ( props.deviceType == vk::PhysicalDeviceType::eVirtualGpu ) {
			score = 2;
		}
		if ( r_vkDevice.GetInteger() == (int)i ) {
			score = 100;
		}
		if ( score > bestScore ) {
			best = (int)i;
			bestScore = score;
			bestFamily = family;
		}
	}

	if ( best < 0 ) {
		common->Warning( "Vulkan: no usable GPU. The renderer needs hardware ray tracing and mesh shaders "
			"(NVIDIA RTX 20, AMD RX 6000, Intel Arc or newer) with a current driver." );
		return false;
	}
	native.physicalDevice = devices[best];
	native.queueFamily = bestFamily;
	return true;
}

/*
================================================================================================

	Pipeline cache

	Creating a pipeline compiles its shaders for the GPU, which takes milliseconds per pipeline. Every
	pipeline a level needs is created while it loads (VK_PrecompilePipelines), and the driver's
	compiled code is kept on disk, so the next start skips most of that work. The driver checks the
	cache header (vendor, device, driver build) itself and ignores a cache made for another GPU or
	driver, so no own versioning is needed.

================================================================================================
*/

/*
====================
VK_LoadPipelineCache
====================
*/
static void VK_LoadPipelineCache( void ) {
	void *data = NULL;
	const int len = fileSystem->ReadFile( VK_PIPELINE_CACHE_FILE, &data );
	vk::PipelineCacheCreateInfo info;
	if ( len > 0 && data ) {
		info.initialDataSize = (size_t)len;
		info.pInitialData = data;
	}
	vk::Result res = native.device.createPipelineCache( &info, NULL, &native.pipelineCache );
	if ( res != vk::Result::eSuccess && len > 0 ) {
		// a damaged file; start empty
		info.initialDataSize = 0;
		info.pInitialData = NULL;
		res = native.device.createPipelineCache( &info, NULL, &native.pipelineCache );
	}
	if ( res != vk::Result::eSuccess ) {
		native.pipelineCache = nullptr;
	}
	native.pipelineCacheBytes = 0;
	if ( data ) {
		native.pipelineCacheBytes = (size_t)len;
		common->Printf( "Vulkan: pipeline cache %s, %d bytes\n", VK_PIPELINE_CACHE_FILE, len );
		fileSystem->FreeFile( data );
	}
}

/*
====================
VK_SavePipelineCache
====================
*/
void VK_SavePipelineCache( void ) {
	if ( !native.device || !native.pipelineCache ) {
		return;
	}
	size_t size = 0;
	if ( native.device.getPipelineCacheData( native.pipelineCache, &size, NULL ) != vk::Result::eSuccess || size == 0
		|| size == native.pipelineCacheBytes ) {
		return;		// nothing new: tens of megabytes that needn't be written at every level load
	}
	idList<byte> bytes;
	bytes.SetNum( (int)size );
	if ( native.device.getPipelineCacheData( native.pipelineCache, &size, bytes.Ptr() ) != vk::Result::eSuccess ) {
		return;
	}
	if ( fileSystem->WriteFile( VK_PIPELINE_CACHE_FILE, bytes.Ptr(), (int)size, "fs_savepath" ) > 0 ) {
		native.pipelineCacheBytes = size;
	}
}

idCVar r_vkHalfFloats( "r_vkHalfFloats", "1", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: 16-bit maths in the filters of shadows, reflections and bounce light. 0 = off, 1 = on RTX 2000 cards, 2 = on every card that can (needs vid_restart)", 0, 2 );

/*
====================
VK_UseHalfFloats

	The RTX 2000 cards issue 16-bit maths at twice the rate of 32-bit maths. The later ones don't, and the conversions cost extra.
	The shaders need small numbers kept, or dark places lose their light (shaders/half.glsl).
====================
*/
static bool VK_UseHalfFloats( const vk::PhysicalDeviceProperties &props, const vk::PhysicalDeviceVulkan12Properties &props12, bool shaderFloat16 ) {
	if ( !shaderFloat16 || !props12.shaderDenormPreserveFloat16 || props12.denormBehaviorIndependence == vk::ShaderFloatControlsIndependence::eNone ) {
		return false;
	}
	// the chips TU102, TU104 and TU106. The RTX 2050 is one of the next generation and has other numbers
	const bool rtx2000 = props.vendorID == 0x10DE && props.deviceID >= 0x1E00 && props.deviceID <= 0x1F7F;
	return r_vkHalfFloats.GetInteger() == 2 || ( r_vkHalfFloats.GetInteger() == 1 && rtx2000 );
}

/*
====================
VK_CreateDevice
====================
*/
static bool VK_CreateDevice( void ) {
	const vk::PhysicalDevice pd = native.physicalDevice;
	const std::vector<vk::ExtensionProperties> exts = pd.enumerateDeviceExtensionProperties();

	native.deviceExtensions.Clear();
	for ( size_t i = 0; i < sizeof( vkRequiredDeviceExtensions ) / sizeof( vkRequiredDeviceExtensions[0] ); i++ ) {
		native.deviceExtensions.Append( vkRequiredDeviceExtensions[i] );
	}
	for ( size_t i = 0; i < sizeof( vkOptionalDeviceExtensions ) / sizeof( vkOptionalDeviceExtensions[0] ); i++ ) {
		if ( VK_HasExtension( exts, vkOptionalDeviceExtensions[i] ) ) {
			native.deviceExtensions.Append( vkOptionalDeviceExtensions[i] );
		}
	}

	// enable what the renderer uses, as far as it is supported (the required ones were checked)
	vkFeatureChain_t supported = pd.getFeatures2<vk::PhysicalDeviceFeatures2,
		vk::PhysicalDeviceVulkan11Features, vk::PhysicalDeviceVulkan12Features, vk::PhysicalDeviceVulkan13Features,
		vk::PhysicalDeviceAccelerationStructureFeaturesKHR, vk::PhysicalDeviceRayQueryFeaturesKHR,
		vk::PhysicalDeviceMeshShaderFeaturesEXT>();
	const vk::PhysicalDeviceFeatures &sf = supported.get<vk::PhysicalDeviceFeatures2>().features;
	const vk::PhysicalDeviceVulkan11Features &s11 = supported.get<vk::PhysicalDeviceVulkan11Features>();
	const vk::PhysicalDeviceVulkan12Features &s12 = supported.get<vk::PhysicalDeviceVulkan12Features>();
	const vk::PhysicalDeviceVulkan13Features &s13 = supported.get<vk::PhysicalDeviceVulkan13Features>();
	const vk::PhysicalDeviceMeshShaderFeaturesEXT &smesh = supported.get<vk::PhysicalDeviceMeshShaderFeaturesEXT>();

	vkFeatureChain_t enable;
	vk::PhysicalDeviceFeatures &ef = enable.get<vk::PhysicalDeviceFeatures2>().features;
	ef.samplerAnisotropy = sf.samplerAnisotropy;
	ef.textureCompressionBC = VK_TRUE;
	ef.shaderInt64 = sf.shaderInt64;
	ef.shaderInt16 = sf.shaderInt16;
	ef.fillModeNonSolid = sf.fillModeNonSolid;
	ef.shaderClipDistance = VK_TRUE;
	ef.depthClamp = sf.depthClamp;
	ef.depthBiasClamp = sf.depthBiasClamp;
	ef.independentBlend = sf.independentBlend;
	ef.multiDrawIndirect = sf.multiDrawIndirect;
	ef.drawIndirectFirstInstance = sf.drawIndirectFirstInstance;
	ef.imageCubeArray = sf.imageCubeArray;
	ef.fragmentStoresAndAtomics = sf.fragmentStoresAndAtomics;
	ef.vertexPipelineStoresAndAtomics = sf.vertexPipelineStoresAndAtomics;
	ef.shaderStorageImageWriteWithoutFormat = sf.shaderStorageImageWriteWithoutFormat;
	ef.shaderStorageImageExtendedFormats = VK_TRUE;	// G-buffer formats
	ef.shaderStorageImageReadWithoutFormat = sf.shaderStorageImageReadWithoutFormat;
	ef.wideLines = sf.wideLines;

	vk::PhysicalDeviceVulkan11Features &e11 = enable.get<vk::PhysicalDeviceVulkan11Features>();
	e11.shaderDrawParameters = s11.shaderDrawParameters;
	e11.storageBuffer16BitAccess = s11.storageBuffer16BitAccess;

	vk::PhysicalDeviceVulkan12Features &e12 = enable.get<vk::PhysicalDeviceVulkan12Features>();
	e12.descriptorIndexing = VK_TRUE;
	e12.runtimeDescriptorArray = VK_TRUE;
	e12.descriptorBindingPartiallyBound = VK_TRUE;
	e12.descriptorBindingVariableDescriptorCount = s12.descriptorBindingVariableDescriptorCount;
	e12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
	e12.descriptorBindingStorageImageUpdateAfterBind = s12.descriptorBindingStorageImageUpdateAfterBind;
	e12.descriptorBindingStorageBufferUpdateAfterBind = s12.descriptorBindingStorageBufferUpdateAfterBind;
	e12.descriptorBindingUniformTexelBufferUpdateAfterBind = s12.descriptorBindingUniformTexelBufferUpdateAfterBind;
	e12.descriptorBindingStorageTexelBufferUpdateAfterBind = s12.descriptorBindingStorageTexelBufferUpdateAfterBind;
	e12.descriptorBindingUpdateUnusedWhilePending = s12.descriptorBindingUpdateUnusedWhilePending;
	e12.shaderSampledImageArrayNonUniformIndexing = s12.shaderSampledImageArrayNonUniformIndexing;
	e12.shaderStorageBufferArrayNonUniformIndexing = s12.shaderStorageBufferArrayNonUniformIndexing;
	e12.bufferDeviceAddress = VK_TRUE;
	e12.timelineSemaphore = VK_TRUE;
	e12.scalarBlockLayout = s12.scalarBlockLayout;
	e12.shaderFloat16 = s12.shaderFloat16;
	e12.shaderInt8 = s12.shaderInt8;
	e12.storageBuffer8BitAccess = s12.storageBuffer8BitAccess;
	e12.samplerFilterMinmax = s12.samplerFilterMinmax;
	e12.drawIndirectCount = s12.drawIndirectCount;
	e12.hostQueryReset = s12.hostQueryReset;

	vk::PhysicalDeviceVulkan13Features &e13 = enable.get<vk::PhysicalDeviceVulkan13Features>();
	e13.synchronization2 = VK_TRUE;
	// was never enabled although NVRHI depends on it (see VK_CheckDevice).
	e13.dynamicRendering = VK_TRUE;
	e13.maintenance4 = s13.maintenance4;
	e13.shaderDemoteToHelperInvocation = s13.shaderDemoteToHelperInvocation;
	e13.subgroupSizeControl = s13.subgroupSizeControl;
	e13.computeFullSubgroups = s13.computeFullSubgroups;

	enable.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure = VK_TRUE;
	enable.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery = VK_TRUE;
	vk::PhysicalDeviceMeshShaderFeaturesEXT &emesh = enable.get<vk::PhysicalDeviceMeshShaderFeaturesEXT>();
	emesh.meshShader = VK_TRUE;
	emesh.taskShader = smesh.taskShader;

	const float priority = 1.0f;
	vk::DeviceQueueCreateInfo qinfos[3];
	qinfos[0].queueFamilyIndex = native.queueFamily;
	qinfos[0].queueCount = 1;
	qinfos[0].pQueuePriorities = &priority;
	uint32_t numQueueInfos = 1;
	native.computeFamily = r_vkAsyncCompute.GetBool() ? VK_FindAsyncComputeFamily( pd ) : -1;
	if ( native.computeFamily >= 0 ) {
		qinfos[1].queueFamilyIndex = (uint32_t)native.computeFamily;
		qinfos[1].queueCount = 1;
		qinfos[1].pQueuePriorities = &priority;
		numQueueInfos = 2;
	}
	native.copyFamily = r_vkCopyQueue.GetBool() ? VK_FindCopyFamily( pd ) : -1;
	if ( native.copyFamily >= 0 ) {
		qinfos[numQueueInfos].queueFamilyIndex = (uint32_t)native.copyFamily;
		qinfos[numQueueInfos].queueCount = 1;
		qinfos[numQueueInfos].pQueuePriorities = &priority;
		numQueueInfos++;
	}

	idList<const char *> extNames;
	for ( int i = 0; i < native.deviceExtensions.Num(); i++ ) {
		extNames.Append( native.deviceExtensions[i].c_str() );
	}

	vk::DeviceCreateInfo dinfo;
	dinfo.pNext = &enable.get<vk::PhysicalDeviceFeatures2>();
	// the extensions that explain a lost device, where the driver has them
	native.lost = false;
	native.memoryBudget = VK_HasExtension( exts, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME );
	native.checkpoints = VK_HasExtension( exts, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME );
	native.deviceFault = false;
	vk::PhysicalDeviceFaultFeaturesEXT fault;
	if ( VK_HasExtension( exts, VK_EXT_DEVICE_FAULT_EXTENSION_NAME ) ) {
		vk::PhysicalDeviceFeatures2 query;
		query.pNext = &fault;
		pd.getFeatures2( &query );
		if ( fault.deviceFault ) {
			native.deviceFault = true;
			fault.deviceFaultVendorBinary = VK_FALSE;
			fault.pNext = const_cast<void *>( dinfo.pNext );
			dinfo.pNext = &fault;
		}
	}
	// only asked for when wanted, a driver that has trouble with it is then left alone
	vkr.maxMicromapLevel = 0;
	vk::PhysicalDeviceOpacityMicromapFeaturesEXT micromaps;
	if ( r_vkOpacityMicromaps.GetInteger() == 1 && VK_HasExtension( exts, VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME ) ) {
		vk::PhysicalDeviceFeatures2 query;
		query.pNext = &micromaps;
		pd.getFeatures2( &query );
		vk::PhysicalDeviceOpacityMicromapPropertiesEXT limits;
		vk::PhysicalDeviceProperties2 props2;
		props2.pNext = &limits;
		pd.getProperties2( &props2 );
		if ( micromaps.micromap && limits.maxOpacity4StateSubdivisionLevel ) {
			vkr.maxMicromapLevel = limits.maxOpacity4StateSubdivisionLevel;
			micromaps.micromapCaptureReplay = VK_FALSE;
			micromaps.micromapHostCommands = VK_FALSE;
			micromaps.pNext = const_cast<void *>( dinfo.pNext );
			dinfo.pNext = &micromaps;
			native.deviceExtensions.Append( VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME );
			extNames.Clear();		// the list may have moved the strings
			for ( int i = 0; i < native.deviceExtensions.Num(); i++ ) {
				extNames.Append( native.deviceExtensions[i].c_str() );
			}
		}
	}
	// Ray generation shaders, and the card sorting their rays before they are shaded (r_vkPTSortRays). Every RTX card takes the
	// sorting extension; only those from the RTX 40 series on really sort, which the hint tells.
	vkr.rayPipelines = false;
	vkr.raySorting = 0;
	vk::PhysicalDeviceRayTracingPipelineFeaturesKHR rayPipelines;
	vk::PhysicalDeviceRayTracingInvocationReorderFeaturesNV raySorting;
	// NVRHI hands every such pipeline a (empty) list of libraries, which takes VK_KHR_pipeline_library
	if ( VK_HasExtension( exts, VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME ) && VK_HasExtension( exts, VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME ) ) {
		vk::PhysicalDeviceFeatures2 query;
		query.pNext = &rayPipelines;
		pd.getFeatures2( &query );
		if ( rayPipelines.rayTracingPipeline ) {
			vkr.rayPipelines = true;
			rayPipelines = vk::PhysicalDeviceRayTracingPipelineFeaturesKHR();
			rayPipelines.rayTracingPipeline = VK_TRUE;
			rayPipelines.pNext = const_cast<void *>( dinfo.pNext );
			dinfo.pNext = &rayPipelines;
			native.deviceExtensions.Append( VK_KHR_PIPELINE_LIBRARY_EXTENSION_NAME );
			if ( VK_HasExtension( exts, VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME ) ) {
				query.pNext = &raySorting;
				pd.getFeatures2( &query );
				if ( raySorting.rayTracingInvocationReorder ) {
					vk::PhysicalDeviceRayTracingInvocationReorderPropertiesNV hint;
					vk::PhysicalDeviceProperties2 props2;
					props2.pNext = &hint;
					pd.getProperties2( &props2 );
					vkr.raySorting = hint.rayTracingInvocationReorderReorderingHint == vk::RayTracingInvocationReorderModeNV::eReorder ? 2 : 1;
					raySorting.pNext = const_cast<void *>( dinfo.pNext );
					dinfo.pNext = &raySorting;
					native.deviceExtensions.Append( VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME );
				}
			}
			extNames.Clear();		// the list may have moved the strings
			for ( int i = 0; i < native.deviceExtensions.Num(); i++ ) {
				extNames.Append( native.deviceExtensions[i].c_str() );
			}
		}
	}
	common->Printf( "Vulkan: ray generation shaders %s, sorted rays (r_vkPTSortRays) %s\n", vkr.rayPipelines ? "yes" : "no",
		vkr.raySorting == 2 ? "yes" : vkr.raySorting == 1 ? "accepted, but this card doesn't sort" : "no" );
	dinfo.queueCreateInfoCount = numQueueInfos;
	dinfo.pQueueCreateInfos = qinfos;
	dinfo.enabledExtensionCount = extNames.Num();
	dinfo.ppEnabledExtensionNames = extNames.Ptr();

	const vk::Result res = pd.createDevice( &dinfo, NULL, &native.device );
	if ( res != vk::Result::eSuccess ) {
		common->Warning( "Vulkan: vkCreateDevice() failed: %s", vk::to_string( res ).c_str() );
		return false;
	}
	VULKAN_HPP_DEFAULT_DISPATCHER.init( native.device );
	native.queue = native.device.getQueue( native.queueFamily, 0 );
	if ( native.computeFamily >= 0 ) {
		native.computeQueue = native.device.getQueue( (uint32_t)native.computeFamily, 0 );
	}
	vkr.asyncCompute = native.computeFamily >= 0;
	if ( native.copyFamily >= 0 ) {
		native.copyQueue = native.device.getQueue( (uint32_t)native.copyFamily, 0 );
	}
	vkr.copyQueue = native.copyFamily >= 0;
	VK_LoadPipelineCache();

	vk::PhysicalDeviceProperties props = pd.getProperties();
	idStr::Copynz( vkr.deviceName, props.deviceName.data(), sizeof( vkr.deviceName ) );
	{
		vk::PhysicalDeviceVulkan11Properties props11;
		vk::PhysicalDeviceProperties2 props2;
		props2.pNext = &props11;
		pd.getProperties2( &props2 );
		vkr.quadOperations = ( props11.subgroupSupportedStages & vk::ShaderStageFlagBits::eFragment )
			&& ( props11.subgroupSupportedOperations & vk::SubgroupFeatureFlagBits::eQuad );
	}
	idStr::snPrintf( vkr.apiVersion, sizeof( vkr.apiVersion ), "%u.%u.%u", VK_API_VERSION_MAJOR( props.apiVersion ),
		VK_API_VERSION_MINOR( props.apiVersion ), VK_API_VERSION_PATCH( props.apiVersion ) );
	idStr::snPrintf( vkr.driverVersion, sizeof( vkr.driverVersion ), "0x%08x", props.driverVersion );
	vkr.maxAnisotropy = ef.samplerAnisotropy ? props.limits.maxSamplerAnisotropy : 1.0f;
	// the bindless texture array shares the sampled image limits with the
	// other textures of a pipeline layout, so it may not use the whole limit (NVIDIA reports exactly 2^20,
	// which the old fixed size of 2^20 plus the pass textures exceeded). Keep room for VK_BINDLESS_RESERVE.
	{
		const vk::PhysicalDeviceLimits &lim = props.limits;
		uint32_t limit = Min( lim.maxDescriptorSetSampledImages, lim.maxPerStageDescriptorSampledImages );
		vk::PhysicalDeviceProperties2 props2;
		vk::PhysicalDeviceVulkan12Properties props12;
		props2.pNext = &props12;
		pd.getProperties2( &props2 );
		limit = Min( limit, Min( props12.maxDescriptorSetUpdateAfterBindSampledImages,
			props12.maxPerStageDescriptorUpdateAfterBindSampledImages ) );
		limit = limit > (uint32_t)VK_BINDLESS_RESERVE ? limit - (uint32_t)VK_BINDLESS_RESERVE : 0;
		vkr.maxBindlessTextures = (int)Min( limit, (uint32_t)( 1 << 20 ) );
		vkr.halfFloats = VK_UseHalfFloats( props, props12, s12.shaderFloat16 );
	}
	vkr.rayQuery = true;
	vkr.meshShader = true;

	// the NVRHI device
	idList<const char *> instExtNames;
	for ( int i = 0; i < native.instanceExtensions.Num(); i++ ) {
		instExtNames.Append( native.instanceExtensions[i].c_str() );
	}
	nvrhi::vulkan::DeviceDesc ndesc;
	ndesc.errorCB = &vkMessages;
	ndesc.instance = native.instance;
	ndesc.physicalDevice = native.physicalDevice;
	ndesc.device = native.device;
	ndesc.graphicsQueue = native.queue;
	ndesc.graphicsQueueIndex = (int)native.queueFamily;
	if ( native.computeFamily >= 0 ) {
		ndesc.computeQueue = native.computeQueue;
		ndesc.computeQueueIndex = native.computeFamily;
	}
	if ( native.copyFamily >= 0 ) {
		ndesc.transferQueue = native.copyQueue;
		ndesc.transferQueueIndex = native.copyFamily;
	}
	ndesc.pipelineCache = native.pipelineCache;
	ndesc.instanceExtensions = instExtNames.Ptr();
	ndesc.numInstanceExtensions = instExtNames.Num();
	ndesc.deviceExtensions = extNames.Ptr();
	ndesc.numDeviceExtensions = extNames.Num();
	ndesc.bufferDeviceAddressSupported = true;
	nvrhi::vulkan::setMemoryBlocksEnabled( r_vkMemoryBlocks.GetBool() );
	native.nvrhiDevice = nvrhi::vulkan::createDevice( ndesc );
	if ( !native.nvrhiDevice ) {
		common->Warning( "Vulkan: creating the NVRHI device failed" );
		return false;
	}
	vkr.device = native.nvrhiDevice;
	if ( r_vkValidation.GetBool() ) {
		vkr.device = nvrhi::validation::createValidationLayer( vkr.device );
	}

	if ( props.vendorID == 0x10DE ) {
		CrashReport_GpuDevice( vkr.deviceName, va( "%u.%02u", props.driverVersion >> 22, ( props.driverVersion >> 14 ) & 0xff ) );
	} else {
		CrashReport_GpuDevice( vkr.deviceName, vkr.driverVersion );
	}

	common->Printf( "Vulkan device: %s, Vulkan %s, driver %s, async compute %s, copy queue %s, 16-bit maths %s\n", vkr.deviceName, vkr.apiVersion,
		vkr.driverVersion, vkr.asyncCompute ? "on" : "off (no compute-only queue)",
		vkr.copyQueue ? "on" : r_vkCopyQueue.GetBool() ? "off (no copy-only queue)" : "off", vkr.halfFloats ? "on" : "off" );
	return true;
}

/*
================================================================================================

	Swapchain

================================================================================================
*/

/*
====================
VK_DestroySwapchain
====================
*/
static void VK_DestroySwapchain( void ) {
	if ( native.device ) {
		// a lost device throws here too (crash on exit with
		// 0xC0000409 after heavy frames, 2026-12-23); the swapchain is destroyed anyway, as in VK_Cleanup
		try {
			native.device.waitIdle();
		} catch ( ... ) {
		}
	}
	for ( int i = 0; i < VK_MAX_SWAPCHAIN_IMAGES; i++ ) {
		vkr.swapFramebuffers[i] = nullptr;
		vkr.swapTextures[i] = nullptr;
		native.swapImages[i] = nullptr;
	}
	vkr.numSwapImages = 0;
	if ( native.swapchain ) {
		native.device.destroySwapchainKHR( native.swapchain );
		native.swapchain = nullptr;
	}
}

/*
====================
VK_CreateSwapchain
====================
*/
static bool VK_CreateSwapchain( void ) {
	const vk::SurfaceCapabilitiesKHR caps = native.physicalDevice.getSurfaceCapabilitiesKHR( native.surface );

	int w = 0, h = 0;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_GetWindowSizeInPixels( (SDL_Window *)vkr.window, &w, &h );
#else
	SDL_Vulkan_GetDrawableSize( (SDL_Window *)vkr.window, &w, &h );
#endif
	vk::Extent2D extent = caps.currentExtent;
	if ( extent.width == 0xFFFFFFFF ) {
		extent.width = idMath::ClampInt( caps.minImageExtent.width, caps.maxImageExtent.width, w );
		extent.height = idMath::ClampInt( caps.minImageExtent.height, caps.maxImageExtent.height, h );
	}
	if ( extent.width == 0 || extent.height == 0 ) {
		return false;	// minimized, try again next frame
	}

	// plain UNORM: gamma is applied by the present shader like r_gammaInShader does
	std::vector<vk::SurfaceFormatKHR> formats = native.physicalDevice.getSurfaceFormatsKHR( native.surface );
	vk::SurfaceFormatKHR format = formats[0];
	for ( size_t i = 0; i < formats.size(); i++ ) {
		if ( ( formats[i].format == vk::Format::eB8G8R8A8Unorm || formats[i].format == vk::Format::eR8G8B8A8Unorm )
			&& formats[i].colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear ) {
			format = formats[i];
			break;
		}
	}

	// only offered while the monitor is in HDR mode (Windows display settings)
	vkr.hdrOutput = 0;
	if ( r_vkHDROutput.GetBool() ) {
		for ( size_t i = 0; i < formats.size(); i++ ) {
			if ( formats[i].format == vk::Format::eA2B10G10R10UnormPack32 && formats[i].colorSpace == vk::ColorSpaceKHR::eHdr10St2084EXT ) {
				format = formats[i];
				vkr.hdrOutput = 1;
				break;
			}
			if ( !vkr.hdrOutput && formats[i].format == vk::Format::eR16G16B16A16Sfloat && formats[i].colorSpace == vk::ColorSpaceKHR::eExtendedSrgbLinearEXT ) {
				format = formats[i];
				vkr.hdrOutput = 2;
			}
		}
		common->Printf( vkr.hdrOutput ? "HDR output: %s\n" : "HDR output: the monitor isn't in HDR mode%s\n", vkr.hdrOutput == 1 ? "HDR10" : ( vkr.hdrOutput ? "scRGB" : "" ) );
	}
	r_vkHDROutput.ClearModified();
	r_vkHDRActive.SetInteger( vkr.hdrOutput );

	std::vector<vk::PresentModeKHR> modes = native.physicalDevice.getSurfacePresentModesKHR( native.surface );
	vk::PresentModeKHR mode = vk::PresentModeKHR::eFifo;
	for ( size_t i = 0; i < modes.size(); i++ ) {
		if ( native.swapInterval == 0 && ( modes[i] == vk::PresentModeKHR::eMailbox || modes[i] == vk::PresentModeKHR::eImmediate ) ) {
			if ( mode != vk::PresentModeKHR::eMailbox ) {
				mode = modes[i];
			}
		} else if ( native.swapInterval < 0 && modes[i] == vk::PresentModeKHR::eFifoRelaxed ) {
			mode = modes[i];
		}
	}

	uint32_t imageCount = Max( caps.minImageCount, 3u );
	if ( caps.maxImageCount > 0 && imageCount > caps.maxImageCount ) {
		imageCount = caps.maxImageCount;
	}

	vk::SwapchainCreateInfoKHR info;
	info.surface = native.surface;
	info.minImageCount = imageCount;
	info.imageFormat = format.format;
	info.imageColorSpace = format.colorSpace;
	info.imageExtent = extent;
	info.imageArrayLayers = 1;
	info.imageUsage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferDst;
	info.imageSharingMode = vk::SharingMode::eExclusive;
	info.preTransform = caps.currentTransform;
	info.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
	if ( !( caps.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::eOpaque ) ) {
		info.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eInherit;
	}
	info.presentMode = mode;
	info.clipped = VK_TRUE;
	info.oldSwapchain = native.swapchain;

	vk::SwapchainKHR newSwapchain;
	const vk::Result res = native.device.createSwapchainKHR( &info, NULL, &newSwapchain );
	VK_DestroySwapchain();
	if ( res != vk::Result::eSuccess ) {
		common->Warning( "Vulkan: vkCreateSwapchainKHR() failed: %s", vk::to_string( res ).c_str() );
		return false;
	}
	native.swapchain = newSwapchain;
	native.swapFormat = format.format;
	native.createdSwapInterval = native.swapInterval;
	native.swapchainDirty = false;

	std::vector<vk::Image> images = native.device.getSwapchainImagesKHR( native.swapchain );
	vkr.numSwapImages = Min( (int)images.size(), VK_MAX_SWAPCHAIN_IMAGES );
	vkr.swapFormat = format.format == vk::Format::eB8G8R8A8Unorm ? nvrhi::Format::BGRA8_UNORM : nvrhi::Format::RGBA8_UNORM;
	if ( vkr.hdrOutput ) {
		vkr.swapFormat = vkr.hdrOutput == 1 ? nvrhi::Format::R10G10B10A2_UNORM : nvrhi::Format::RGBA16_FLOAT;
	}
	vkr.swapWidth = extent.width;
	vkr.swapHeight = extent.height;
	for ( int i = 0; i < vkr.numSwapImages; i++ ) {
		native.swapImages[i] = images[i];
		nvrhi::TextureDesc tdesc;
		tdesc.width = extent.width;
		tdesc.height = extent.height;
		tdesc.format = vkr.swapFormat;
		tdesc.debugName = "swapchain";
		tdesc.isShaderResource = false;
		tdesc.isRenderTarget = true;
		tdesc.initialState = nvrhi::ResourceStates::Present;
		tdesc.keepInitialState = true;
		vkr.swapTextures[i] = vkr.device->createHandleForNativeTexture( nvrhi::ObjectTypes::VK_Image,
			nvrhi::Object( (VkImage)images[i] ), tdesc );
		vkr.swapFramebuffers[i] = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkr.swapTextures[i] ) );
	}

	common->Printf( "Vulkan swapchain: %u x %u, %d images, %s\n", extent.width, extent.height, vkr.numSwapImages,
		vk::to_string( mode ).c_str() );
	return true;
}

/*
====================
VK_CreateSemaphores
====================
*/
static void VK_CreateSemaphores( void ) {
	const vk::SemaphoreCreateInfo info;
	for ( int i = 0; i < VK_MAX_SWAPCHAIN_IMAGES + 1; i++ ) {
		native.acquireSemaphores[i] = native.device.createSemaphore( info );
	}
	for ( int i = 0; i < VK_MAX_SWAPCHAIN_IMAGES; i++ ) {
		native.presentSemaphores[i] = native.device.createSemaphore( info );
	}
	native.acquireIndex = 0;
}

/*
====================
VK_DestroySemaphores
====================
*/
static void VK_DestroySemaphores( void ) {
	for ( int i = 0; i < VK_MAX_SWAPCHAIN_IMAGES + 1; i++ ) {
		if ( native.acquireSemaphores[i] ) {
			native.device.destroySemaphore( native.acquireSemaphores[i] );
			native.acquireSemaphores[i] = nullptr;
		}
	}
	for ( int i = 0; i < VK_MAX_SWAPCHAIN_IMAGES; i++ ) {
		if ( native.presentSemaphores[i] ) {
			native.device.destroySemaphore( native.presentSemaphores[i] );
			native.presentSemaphores[i] = nullptr;
		}
	}
}

/*
================================================================================================

	Window framebuffer

================================================================================================
*/

/*
====================
VK_EnsureBackBuffer
====================
*/
void VK_EnsureBackBuffer( void ) {
	// glConfig has the window's size again when the render thread gets here
	const bool eyes = R_Stats_Eyes() > 0;
	const int w = eyes ? EYE_WIDTH * 2 : Max( glConfig.vidWidth, 1 );
	const int h = eyes ? EYE_HEIGHT : Max( glConfig.vidHeight, 1 );
	if ( vkr.backColor && vkr.width == w && vkr.height == h ) {
		return;
	}
	vkr.width = w;
	vkr.height = h;

	nvrhi::TextureDesc cdesc;
	cdesc.width = w;
	cdesc.height = h;
	// half floats, so the lit image, additive surfaces and the
	// post chain keep values above 1 (tone mapped by the post chain, clamped by present without it)
	cdesc.format = VK_BACK_COLOR_FORMAT;
	cdesc.debugName = "backColor";
	cdesc.isRenderTarget = true;
	cdesc.setClearValue( nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f ) );
	cdesc.initialState = nvrhi::ResourceStates::RenderTarget;
	cdesc.keepInitialState = true;
	vkr.backColor = vkr.device->createTexture( cdesc );

	nvrhi::TextureDesc ddesc;
	ddesc.width = w;
	ddesc.height = h;
	ddesc.format = vkr.depthFormat;
	ddesc.debugName = "backDepth";
	ddesc.isRenderTarget = true;
	ddesc.setClearValue( nvrhi::Color( 1.0f, 128.0f, 0.0f, 0.0f ) );
	ddesc.initialState = nvrhi::ResourceStates::DepthWrite;
	ddesc.keepInitialState = true;
	vkr.backDepth = vkr.device->createTexture( ddesc );

	vkr.backFramebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc()
		.addColorAttachment( vkr.backColor ).setDepthAttachment( vkr.backDepth ) );

	nvrhi::ICommandList *cmd = VK_FrameList();
	cmd->clearTextureFloat( vkr.backColor, nvrhi::AllSubresources, nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f ) );
	cmd->clearDepthStencilTexture( vkr.backDepth, nvrhi::AllSubresources, true, 1.0f, true, 128 );
}

/*
====================
VK_GLRectToTopDown
====================
*/
nvrhi::Rect VK_GLRectToTopDown( int x, int y, int w, int h, int targetHeight ) {
	// nvrhi::Rect is minX, maxX, minY, maxY with exclusive maxima
	return nvrhi::Rect( x, x + w, targetHeight - ( y + h ), targetHeight - y );
}

/*
================================================================================================

	Frames

================================================================================================
*/

/*
====================
VK_CurrentFrame
====================
*/
vkFrame_t &VK_CurrentFrame( void ) {
	return vkr.frames[vkr.frameIndex];
}

/*
====================
VK_Checkpoint

	A lost device (GPU hang, driver timeout) used to leave the engine
	waiting on a frame's fence forever with nothing in the log. The frame wait now polls; after 10 s it waits for
	the device to go idle, which reports a lost device, and quits with an error that says so.
====================
*/
void VK_Checkpoint( nvrhi::ICommandList *cmd, const char *name ) {
	if ( native.checkpoints && VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdSetCheckpointNV ) {
		const VkCommandBuffer buffer = (VkCommandBuffer)cmd->getNativeObject( nvrhi::ObjectTypes::VK_CommandBuffer );
		VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdSetCheckpointNV( buffer, name );
	}
}

/*
====================
VK_NoteCheckpoints
====================
*/
static void VK_NoteCheckpoints( vk::Queue queue, const char *queueName ) {
	if ( !queue || !VULKAN_HPP_DEFAULT_DISPATCHER.vkGetQueueCheckpointDataNV ) {
		return;
	}
	uint32_t count = 0;
	VULKAN_HPP_DEFAULT_DISPATCHER.vkGetQueueCheckpointDataNV( (VkQueue)queue, &count, NULL );
	VkCheckpointDataNV data[16];
	count = Min( count, 16u );
	for ( uint32_t i = 0; i < count; i++ ) {
		data[i].sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
		data[i].pNext = NULL;
	}
	VULKAN_HPP_DEFAULT_DISPATCHER.vkGetQueueCheckpointDataNV( (VkQueue)queue, &count, data );
	for ( uint32_t i = 0; i < count; i++ ) {
		const char *what = data[i].stage == VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT ? "last step started"
			: data[i].stage == VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT ? "last step finished" : "step reached";
		CrashReport_GpuNote( va( "  %s queue, %s: %s\n", queueName, what,
			data[i].pCheckpointMarker ? (const char *)data[i].pCheckpointMarker : "none" ) );
	}
}

/*
====================
VK_NoteFault
====================
*/
static void VK_NoteFault( void ) {
	if ( !native.deviceFault || !VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT ) {
		return;
	}
	VkDeviceFaultCountsEXT counts = {};
	counts.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT;
	if ( VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT( (VkDevice)native.device, &counts, NULL ) != VK_SUCCESS ) {
		return;
	}
	VkDeviceFaultAddressInfoEXT addresses[8] = {};
	VkDeviceFaultVendorInfoEXT vendors[8] = {};
	counts.addressInfoCount = Min( counts.addressInfoCount, 8u );
	counts.vendorInfoCount = Min( counts.vendorInfoCount, 8u );
	counts.vendorBinarySize = 0;
	VkDeviceFaultInfoEXT info = {};
	info.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT;
	info.pAddressInfos = addresses;
	info.pVendorInfos = vendors;
	const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceFaultInfoEXT( (VkDevice)native.device, &counts, &info );
	if ( res != VK_SUCCESS && res != VK_INCOMPLETE ) {
		return;
	}
	CrashReport_GpuNote( va( "  driver: %s\n", info.description ) );
	static const char *types[] = { "none", "bad read at", "bad write at", "bad execute at", "instruction pointer unknown", "instruction pointer invalid", "instruction pointer fault at" };
	for ( uint32_t i = 0; i < counts.addressInfoCount; i++ ) {
		const int type = (int)addresses[i].addressType;
		CrashReport_GpuNote( va( "  %s 0x%llx\n", type >= 0 && type < 7 ? types[type] : "address", (unsigned long long)addresses[i].reportedAddress ) );
	}
	for ( uint32_t i = 0; i < counts.vendorInfoCount; i++ ) {
		CrashReport_GpuNote( va( "  %s (code 0x%llx, data 0x%llx)\n", vendors[i].description, (unsigned long long)vendors[i].vendorFaultCode,
			(unsigned long long)vendors[i].vendorFaultData ) );
	}
}

/*
====================
VK_DeviceLost
====================
*/
void VK_DeviceLost( const char *where ) {
	if ( !native.lost ) {		// shutting down after the first time comes here again
		native.lost = true;
		CrashReport_GpuNote( va( "  the graphics card stopped responding %s\n", where ) );
		if ( native.checkpoints ) {
			VK_NoteCheckpoints( native.queue, "graphics" );
			VK_NoteCheckpoints( native.computeQueue, "compute" );
		}
		VK_NoteFault();
	}
	common->FatalError( "Vulkan: the GPU stopped responding (device lost) %s. This is usually a GPU hang or a "
		"driver timeout; the GPU driver's own logs may say more.", where );
}

/*
====================
R_Stats_VideoMemory

	Also used to keep the textures inside the card's memory (ImageStreaming.cpp).
	The driver asks the operating system, which took almost half of the scene step when every view did it, so the
	answer is kept for a while.  Main and render thread.
====================
*/
bool R_Stats_VideoMemory( int *usedMB, int *budgetMB, int *cardMB ) {
	static const int KEEP_MS = 250;
	static std::mutex lock;
	static VkPhysicalDevice keptDevice;
	static int keptTime, kept[3];

	*usedMB = *budgetMB = *cardMB = 0;
	if ( !vkr.active || !native.physicalDevice ) {
		return false;
	}
	std::lock_guard<std::mutex> guard( lock );
	const int now = Sys_Milliseconds();
	if ( keptDevice == (VkPhysicalDevice)native.physicalDevice && now - keptTime < KEEP_MS ) {
		*usedMB = kept[0];
		*budgetMB = kept[1];
		*cardMB = kept[2];
		return native.memoryBudget;
	}
	vk::PhysicalDeviceMemoryBudgetPropertiesEXT budget;
	vk::PhysicalDeviceMemoryProperties2 props;
	if ( native.memoryBudget ) {
		props.pNext = &budget;
	}
	native.physicalDevice.getMemoryProperties2( &props );
	uint64_t used = 0, allowed = 0, card = 0;
	for ( uint32_t i = 0; i < props.memoryProperties.memoryHeapCount; i++ ) {
		// cards without resizable BAR have a second, small device local heap the CPU can write: not room for textures
		if ( ( props.memoryProperties.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal )
			&& props.memoryProperties.memoryHeaps[i].size > 512ull * 1024 * 1024 ) {
			used += budget.heapUsage[i];
			allowed += budget.heapBudget[i];
			card += props.memoryProperties.memoryHeaps[i].size;
		}
	}
	*usedMB = (int)( used >> 20 );
	*budgetMB = (int)( ( native.memoryBudget ? allowed : card ) >> 20 );
	*cardMB = (int)( card >> 20 );
	keptDevice = (VkPhysicalDevice)native.physicalDevice;
	keptTime = now;
	kept[0] = *usedMB;
	kept[1] = *budgetMB;
	kept[2] = *cardMB;
	return native.memoryBudget;
}

/*
====================
VK_NoteMemoryUse

	Once per second: how much graphics memory the game uses and how much Windows lets it use right now
====================
*/
static void VK_NoteMemoryUse( void ) {
	static int nextTime = 0;
	static int usedMB = 0, budgetMB = 0;
	const int now = Sys_Milliseconds();
	if ( native.memoryBudget && now >= nextTime ) {
		nextTime = now + 1000;
		vk::PhysicalDeviceMemoryBudgetPropertiesEXT budget;
		vk::PhysicalDeviceMemoryProperties2 props;
		props.pNext = &budget;
		native.physicalDevice.getMemoryProperties2( &props );
		uint64_t used = 0, allowed = 0;
		for ( uint32_t i = 0; i < props.memoryProperties.memoryHeapCount; i++ ) {
			if ( props.memoryProperties.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal ) {
				used += budget.heapUsage[i];
				allowed += budget.heapBudget[i];
			}
		}
		usedMB = (int)( used >> 20 );
		budgetMB = (int)( allowed >> 20 );
	}
	CrashReport_GpuState( vkr.gpuFrameMs, vkr.renderScale, usedMB, budgetMB, vkr.swapWidth, vkr.swapHeight, glConfig.isFullscreen );
}

/*
====================
VK_WaitIdleChecked
====================
*/
void VK_WaitIdleChecked( const char *where ) {
	if ( !vkr.device->waitForIdle() ) {
		VK_DeviceLost( where );	// was the FatalError that is in there now
	}
}

/*
====================
VK_PollEventQuery

	NVRHI asks the driver how far a queue is with a call that throws when the device is
	lost. Nothing caught that, so the game ended with "abort was called" and a report that didn't name the GPU step.
====================
*/
bool VK_PollEventQuery( nvrhi::IEventQuery *query, bool *lost ) {
	try {
		return vkr.device->pollEventQuery( query );
	} catch ( const vk::SystemError & ) {
		if ( lost ) {
			*lost = true;
		}
	}
	return false;
}

/*
====================
VK_CollectGarbageChecked
====================
*/
static void VK_CollectGarbageChecked( const char *where ) {
	try {
		vkr.device->runGarbageCollection();
		return;
	} catch ( const vk::SystemError & ) {
	}
	VK_DeviceLost( where );
}

/*
====================
VK_WaitEventQueryChecked
====================
*/
static void VK_WaitEventQueryChecked( nvrhi::IEventQuery *query ) {
	const int start = Sys_Milliseconds();
	bool lost = false;
	while ( !VK_PollEventQuery( query, &lost ) ) {
		if ( lost ) {
			VK_DeviceLost( "while waiting for a frame" );
			return;
		}
		if ( Sys_Milliseconds() - start > 10000 ) {
			common->Warning( "Vulkan: a frame has not finished after 10 seconds, checking the device" );
			VK_WaitIdleChecked( "while waiting for a frame" );
			return;
		}
		Sys_Sleep( 0 );
	}
}

// A few times per second the frame is also copied to a small picture that the CPU can read, fetched when the
// frame slot is reused, so nothing ever waits for it. The GPU scales the frame down (a blit with linear filter), so the CPU copies only 2 MB.
static struct vkCrashShot_t {
	nvrhi::TextureHandle		texture;
	nvrhi::StagingTextureHandle	staging[VK_MAX_FRAMES];
	bool						pending[VK_MAX_FRAMES];
} vkShot;

/*
====================
VK_CrashShot
====================
*/
static void VK_CrashShot( nvrhi::ICommandList *cmd ) {
	const int slot = vkr.frameIndex;
	if ( !vkr.backColor || vkShot.pending[slot] ) {
		return;
	}
	const float scale = Min( 1.0f, Min( (float)CRASH_SHOT_WIDTH / vkr.width, (float)CRASH_SHOT_HEIGHT / vkr.height ) );
	const uint32_t w = (uint32_t)Max( 1, idMath::Ftoi( vkr.width * scale ) );
	const uint32_t h = (uint32_t)Max( 1, idMath::Ftoi( vkr.height * scale ) );

	nvrhi::TextureDesc desc;
	desc.width = w;
	desc.height = h;
	desc.format = nvrhi::Format::RGBA8_UNORM;
	desc.debugName = "crash report picture";
	desc.initialState = nvrhi::ResourceStates::CopyDest;
	desc.keepInitialState = true;
	if ( !vkShot.texture || vkShot.texture->getDesc().width != w || vkShot.texture->getDesc().height != h ) {
		vkShot.texture = vkr.device->createTexture( desc );
	}
	nvrhi::StagingTextureHandle &staging = vkShot.staging[slot];
	if ( !staging || staging->getDesc().width != w || staging->getDesc().height != h ) {
		staging = vkr.device->createStagingTexture( desc, nvrhi::CpuAccessMode::Read );
	}
	if ( !vkShot.texture || !staging ) {
		return;
	}

	// NVRHI has no scaling copy: it does the barriers, the blit itself is recorded into its command buffer
	cmd->clearState();		// ends the render pass
	cmd->setTextureState( vkr.backColor, nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource );
	cmd->setTextureState( vkShot.texture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest );
	cmd->commitBarriers();
	vk::ImageBlit region;
	region.srcSubresource = vk::ImageSubresourceLayers( vk::ImageAspectFlagBits::eColor, 0, 0, 1 );
	region.dstSubresource = region.srcSubresource;
	region.srcOffsets[1] = vk::Offset3D( vkr.width, vkr.height, 1 );
	region.dstOffsets[1] = vk::Offset3D( (int32_t)w, (int32_t)h, 1 );
	const vk::CommandBuffer buffer( (VkCommandBuffer)cmd->getNativeObject( nvrhi::ObjectTypes::VK_CommandBuffer ) );
	buffer.blitImage( vk::Image( (VkImage)vkr.backColor->getNativeObject( nvrhi::ObjectTypes::VK_Image ) ), vk::ImageLayout::eTransferSrcOptimal,
		vk::Image( (VkImage)vkShot.texture->getNativeObject( nvrhi::ObjectTypes::VK_Image ) ), vk::ImageLayout::eTransferDstOptimal, 1, &region, vk::Filter::eLinear );
	cmd->copyTexture( staging, nvrhi::TextureSlice(), vkShot.texture, nvrhi::TextureSlice() );
	vkShot.pending[slot] = true;
}

/*
====================
VK_FetchCrashShot
====================
*/
static void VK_FetchCrashShot( int frameIndex ) {
	if ( !vkShot.pending[frameIndex] ) {
		return;
	}
	vkShot.pending[frameIndex] = false;
	nvrhi::IStagingTexture *staging = vkShot.staging[frameIndex];
	size_t pitch = 0;
	const byte *pixels = (const byte *)vkr.device->mapStagingTexture( staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch );
	if ( pixels ) {
		CrashReport_Shot( pixels, (int)pitch, (int)staging->getDesc().width, (int)staging->getDesc().height );
		vkr.device->unmapStagingTexture( staging );
	}
}

/*
====================
VK_MemoryRequests
====================
*/
void VK_MemoryRequests( int &requests, double &ms, int &live ) {
	const nvrhi::vulkan::MemoryStatistics s = nvrhi::vulkan::getMemoryStatistics();
	requests = (int)s.requests;
	ms = s.microseconds * 0.001;
	live = (int)( s.requests - s.releases );
}

// CPU time the back end spent waiting for the GPU since it was last asked
static double vkGpuWaitMs;

/*
====================
VK_GpuWaitMs
====================
*/
double VK_GpuWaitMs( void ) {
	return vkGpuWaitMs;
}

/*
====================
VK_TakeGpuWaitMs
====================
*/
double VK_TakeGpuWaitMs( void ) {
	const double ms = vkGpuWaitMs;
	vkGpuWaitMs = 0.0;
	return ms;
}

/*
====================
VK_WaitForFrame
====================
*/
static void VK_WaitForFrame( vkFrame_t &frame ) {
	if ( frame.submitted ) {
		const double waitStart = Sys_MillisecondsPrecise();
		VK_WaitEventQueryChecked( frame.done );
		vkGpuWaitMs += Sys_MillisecondsPrecise() - waitStart;
		frame.submitted = false;
		if ( frame.mouseRead > 0.0 ) {
			MouseDelay_Finished( frame.mouseRead );
		}
		VK_Graph_FrameSlotReused( (int)( &frame - vkr.frames ) );
		VK_FetchCrashShot( (int)( &frame - vkr.frames ) );
	}
	VK_Graph_AddCopiedBytes( frame.stream.BytesUsed() );
	frame.stream.Reset();
}

/*
====================
VK_FrameList
====================
*/
nvrhi::ICommandList *VK_FrameList( void ) {
	if ( !vkr.frameOpen ) {
		vkr.frameList->open();
		vkr.frameOpen = true;
		// each submission of the frame list is timed
		vkr.frameListSpan = VK_Graph_TakeSpan();
		VK_Graph_BeginSpan( vkr.frameList, vkr.frameListSpan );
		VK_Checkpoint( vkr.frameList, "2D, uploads and the end of the frame" );
	}
	return vkr.frameList;
}

/*
====================
VK_UploadList
====================
*/
nvrhi::ICommandList *VK_UploadList( void ) {
	if ( vkr.frameOpen ) {
		return vkr.frameList;
	}
	if ( !vkr.uploadOpen ) {
		vkr.uploadList->open();
		vkr.uploadOpen = true;
	}
	return vkr.uploadList;
}

/*
====================
VK_CopyList

	What is recorded here runs on the copy queue while the graphics card draws, before the frame and upload lists recorded so far.
	Only for new resources and for parts of buffers that no frame in flight reads, and everything that is written to such a buffer
	has to come this way: the two queues know nothing of each other's order.
====================
*/
nvrhi::ICommandList *VK_CopyList( void ) {
	if ( !vkr.copyQueue ) {
		return VK_FrameList();
	}
	if ( !vkr.copyOpen ) {
		vkr.copyList->open();
		vkr.copyOpen = true;
	}
	return vkr.copyList;
}

/*
====================
VK_SubmitCopies
====================
*/
static uint64_t VK_SubmitCopies( void ) {
	vkr.copyList->close();
	vkr.copyOpen = false;
	return vkr.device->executeCommandList( vkr.copyList, nvrhi::CommandQueue::Copy );
}

/*
====================
VK_ExecuteCopies

	The next work for the graphics queue waits until the copies are done. The compute queue waits for the graphics queue's
	scene upload in turn. Called as early as possible: the card is still busy with the frame before, so the wait is over
	by the time it matters.
====================
*/
void VK_ExecuteCopies( void ) {
	if ( vkr.copyOpen ) {
		vkr.device->queueWaitForCommandList( nvrhi::CommandQueue::Graphics, nvrhi::CommandQueue::Copy, VK_SubmitCopies() );
		vkr.copyAhead = 0;	// it was submitted earlier, so it is done as well
	}
}

/*
====================
VK_ExecuteCopiesAhead

	Nothing waits for these before VK_WaitForCopiesAhead()
====================
*/
void VK_ExecuteCopiesAhead( void ) {
	if ( vkr.copyOpen ) {
		vkr.copyAhead = VK_SubmitCopies();
	}
}

/*
====================
VK_WaitForCopiesAhead
====================
*/
void VK_WaitForCopiesAhead( void ) {
	if ( vkr.copyAhead ) {
		vkr.device->queueWaitForCommandList( nvrhi::CommandQueue::Graphics, nvrhi::CommandQueue::Copy, vkr.copyAhead );
		vkr.copyAhead = 0;
	}
}

/*
====================
VK_ExecuteUploads
====================
*/
static void VK_ExecuteUploads( void ) {
	VK_ExecuteCopies();
	if ( vkr.uploadOpen ) {
		vkr.uploadList->close();
		vkr.device->executeCommandList( vkr.uploadList );
		vkr.uploadOpen = false;
	}
	vkr.uploadBytes = 0;
}

/*
====================
VK_NoteUpload
====================
*/
void VK_NoteUpload( uint64_t bytes ) {
	if ( vkr.frameOpen ) {
		return;
	}
	vkr.uploadBytes += bytes;
	// level loads upload hundreds of MB; NVRHI keeps the staging memory until the list finished
	if ( vkr.uploadBytes > 128ull * 1024 * 1024 ) {
		VK_ExecuteUploads();
		VK_WaitIdleChecked( "during texture uploads" );
		// all earlier frames are done, so the last level's textures make room now
		VK_GLEmu_FrameFinished( vkr.frameSerial - 1 );
		vkr.device->runGarbageCollection();
	}
}

/*
====================
VK_SubmitAndWait
====================
*/
void VK_SubmitAndWait( void ) {
	if ( !vkr.active ) {
		return;
	}
	VK_ExecuteUploads();
	const bool reopen = vkr.frameOpen;
	if ( vkr.frameOpen ) {
		VK_Graph_EndSpan( vkr.frameList, vkr.frameListSpan );
		vkr.frameList->close();
		vkr.device->executeCommandList( vkr.frameList );
		vkr.frameOpen = false;
	}
	VK_WaitIdleChecked( "while waiting for submitted work" );
	vkr.device->runGarbageCollection();
	if ( reopen ) {
		VK_FrameList();
	}
}

/*
====================
VK_FlushFrameList
====================
*/
void VK_FlushFrameList( void ) {
	if ( !vkr.active ) {
		return;
	}
	VK_ExecuteUploads();
	if ( vkr.frameOpen ) {
		VK_Graph_EndSpan( vkr.frameList, vkr.frameListSpan );
		vkr.frameList->close();
		vkr.device->executeCommandList( vkr.frameList );
		vkr.frameOpen = false;
	}
}

/*
====================
VK_AcquireImage
====================
*/
static bool VK_AcquireImage( void ) {
	if ( native.swapInterval != native.createdSwapInterval || r_vkHDROutput.IsModified() ) {
		native.swapchainDirty = true;
	}
	int w = 0, h = 0;
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_GetWindowSizeInPixels( (SDL_Window *)vkr.window, &w, &h );
#else
	SDL_Vulkan_GetDrawableSize( (SDL_Window *)vkr.window, &w, &h );
#endif
	if ( w != vkr.swapWidth || h != vkr.swapHeight ) {
		native.swapchainDirty = true;
	}

	for ( int attempt = 0; attempt < 2; attempt++ ) {
		if ( native.swapchainDirty || !native.swapchain ) {
			if ( !VK_CreateSwapchain() ) {
				return false;
			}
		}
		const vk::Semaphore sem = native.acquireSemaphores[native.acquireIndex];
		uint32_t index = 0;
		const double acquireStart = Sys_MillisecondsPrecise();
		const vk::Result res = native.device.acquireNextImageKHR( native.swapchain, UINT64_MAX, sem, vk::Fence(), &index );
		FrameTimes_Add( FRAMETIME_DISPLAY, Sys_MillisecondsPrecise() - acquireStart );
		if ( res == vk::Result::eSuccess || res == vk::Result::eSuboptimalKHR ) {
			if ( res == vk::Result::eSuboptimalKHR ) {
				native.swapchainDirty = true;	// recreated next frame
			}
			native.acquireIndex = ( native.acquireIndex + 1 ) % ( VK_MAX_SWAPCHAIN_IMAGES + 1 );
			vkr.swapIndex = (int)index;
			native.nvrhiDevice->queueWaitForSemaphore( nvrhi::CommandQueue::Graphics, sem, 0 );
			return true;
		}
		// say so at once instead of after 10 seconds without a picture
		if ( res == vk::Result::eErrorDeviceLost ) {
			VK_DeviceLost( "while waiting for the screen" );
		}
		if ( res != vk::Result::eErrorOutOfDateKHR ) {
			common->Warning( "Vulkan: vkAcquireNextImageKHR() failed: %s", vk::to_string( res ).c_str() );
			return false;
		}
		native.swapchainDirty = true;
	}
	return false;
}

/*
====================
VK_EndFrame
====================
*/
void VK_EndFrame( void ) {
	if ( !vkr.active ) {
		return;
	}
	// the frame's work goes in a submission of its
	// own, before the swapchain image is acquired: the last submission waits on the acquire semaphore, and
	// that list's timed span starts only after the wait, but keeping the frame's work apart keeps it so
	VK_FlushFrameList();
	nvrhi::ICommandList *cmd = VK_FrameList();

	const bool present = VK_AcquireImage();	// its wait counts as FRAMETIME_DISPLAY
	if ( present ) {
		VK_Backend_Present( cmd, vkr.swapIndex );
	}
	if ( CrashReport_WantsShot() ) {
		VK_CrashShot( cmd );
	}
	VK_NoteMemoryUse();

	VK_Graph_EndSpan( cmd, vkr.frameListSpan );
	cmd->close();
	vkr.frameOpen = false;

	VK_ExecuteUploads();
	if ( present ) {
		native.nvrhiDevice->queueSignalSemaphore( nvrhi::CommandQueue::Graphics, native.presentSemaphores[vkr.swapIndex], 0 );
	}
	vkr.device->executeCommandList( vkr.frameList );

	vkFrame_t &frame = VK_CurrentFrame();
	vkr.device->resetEventQuery( frame.done );
	vkr.device->setEventQuery( frame.done, nvrhi::CommandQueue::Graphics );
	frame.submitted = true;
	frame.mouseRead = MouseDelay_TakeRead();

	if ( present ) {
		vk::PresentInfoKHR info;
		const vk::Semaphore wait = native.presentSemaphores[vkr.swapIndex];
		uint32_t index = (uint32_t)vkr.swapIndex;
		info.waitSemaphoreCount = 1;
		info.pWaitSemaphores = &wait;
		info.swapchainCount = 1;
		info.pSwapchains = &native.swapchain;
		info.pImageIndices = &index;
		const double presentStart = Sys_MillisecondsPrecise();
		const vk::Result res = native.queue.presentKHR( &info );
		FrameTimes_Add( FRAMETIME_DISPLAY, Sys_MillisecondsPrecise() - presentStart );
		if ( res == vk::Result::eErrorOutOfDateKHR || res == vk::Result::eSuboptimalKHR ) {
			native.swapchainDirty = true;
		} else if ( res == vk::Result::eErrorDeviceLost ) {
			VK_DeviceLost( "while showing a frame" );
		} else if ( res != vk::Result::eSuccess ) {
			common->Warning( "Vulkan: vkQueuePresentKHR() failed: %s", vk::to_string( res ).c_str() );
		}
		vkr.swapIndex = -1;
	}

	// advance; the next frame slot must be finished before its stream buffers are written again
	vkr.frameSerial++;
	vkr.frameIndex = ( vkr.frameIndex + 1 ) % VK_MAX_FRAMES;
	vkFrame_t &next = VK_CurrentFrame();
	VK_WaitForFrame( next );
	if ( vkr.frameSerial > VK_MAX_FRAMES ) {
		vkr.completedSerial = vkr.frameSerial - VK_MAX_FRAMES;
	}
	VK_GLEmu_FrameFinished( vkr.completedSerial );
	VK_CollectGarbageChecked( "at the end of a frame" );
}

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

/*
====================
VK_Cleanup
====================
*/
static void VK_Cleanup( void ) {
	if ( native.device ) {
		// a lost device throws here; shut down anyway
		try {
			native.device.waitIdle();
		} catch ( ... ) {
		}
	}
	if ( vkr.device ) {
		vkr.device->waitForIdle();
	}

	VK_SSS_Shutdown();
	VK_Sky_Shutdown();
	VK_VT_Shutdown();
	VK_Stream_Shutdown();
	VK_Post_Shutdown();
	VK_Fsr_Shutdown();
	VK_PT_Shutdown();
	VK_Denoiser_Shutdown();
	VK_Glass_Shutdown();
	VK_Forward_Shutdown();
	VK_Particles_Shutdown();
	VK_Embers_Shutdown();
	VK_Sparks_Shutdown();
	VK_Arcs_Shutdown();
	VK_Temperature_Shutdown();
	VK_Gas_Shutdown();
	VK_Fluid_Shutdown();
	VK_Deform_Shutdown();
	VK_Motion_Shutdown();
	VK_Skin_Shutdown();
	VK_Relief_Shutdown();
	VK_PoseClusters_Shutdown();
	VK_ClusterLod_Shutdown();
	VK_Lod_Shutdown();
	VK_RayQueries_Shutdown();
	VK_Reflections_Shutdown();
	VK_GI_Shutdown();
	VK_Glow_Shutdown();
	// lighting reads the G-buffer and the ray tracing world.
	VK_RTAO_Shutdown();
	VK_Lighting_Shutdown();
	VK_RT_Shutdown();
	// the decals use the material passes' sets, and those the visibility buffer's targets.
	VK_Decals_Shutdown();
	VK_LevelDecals_Shutdown();
	VK_Weather_Shutdown();
	VK_Material_Shutdown();
	// the visibility buffer uses the scene's buffers.
	VK_VisBuffer_Shutdown();
	VK_Scene_Shutdown();
	VK_Backend_Shutdown();
	VK_Graph_Shutdown();
	VK_GLEmu_Shutdown();

	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkr.frames[i].stream.Shutdown();
		vkr.frames[i].done = nullptr;
	}
	vkShot.texture = nullptr;
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkShot.staging[i] = nullptr;
		vkShot.pending[i] = false;
	}
	vkr.frameList = nullptr;
	vkr.uploadList = nullptr;
	vkr.copyList = nullptr;
	vkr.backFramebuffer = nullptr;
	vkr.backColor = nullptr;
	vkr.backDepth = nullptr;
	VK_DestroySwapchain();
	VK_DestroySemaphores();

	if ( vkr.device ) {
		// throws on a lost device, which would replace the error message with an abort
		try {
			vkr.device->runGarbageCollection();
		} catch ( ... ) {
		}
	}
	vkr.device = nullptr;
	native.nvrhiDevice = nullptr;

	if ( native.pipelineCache ) {
		VK_SavePipelineCache();
		native.device.destroyPipelineCache( native.pipelineCache );
		native.pipelineCache = nullptr;
	}
	native.computeQueue = nullptr;
	native.computeFamily = -1;
	vkr.asyncCompute = false;
	native.copyQueue = nullptr;
	native.copyFamily = -1;
	vkr.copyQueue = false;

	if ( native.device ) {
		native.device.destroy();
		native.device = nullptr;
	}
	if ( native.surface ) {
		native.instance.destroySurfaceKHR( native.surface );
		native.surface = nullptr;
	}
	if ( native.messenger ) {
		native.instance.destroyDebugUtilsMessengerEXT( native.messenger );
		native.messenger = nullptr;
	}
	if ( native.instance ) {
		native.instance.destroy();
		native.instance = nullptr;
	}
	native.deviceExtensions.Clear();
	native.instanceExtensions.Clear();

	vkr.active = false;
	vkr.window = nullptr;
	vkr.frameOpen = false;
	vkr.uploadOpen = false;
	vkr.uploadBytes = 0;
	vkr.copyOpen = false;
	vkr.copyAhead = 0;
}

/*
====================
VK_IsActive
====================
*/
bool VK_IsActive( void ) {
	return vkr.active;
}

/*
====================
VK_SDLWindowFlag
====================
*/
unsigned int VK_SDLWindowFlag( void ) {
	return (unsigned int)SDL_WINDOW_VULKAN;
}

/*
====================
VK_SetSwapInterval
====================
*/
void VK_SetSwapInterval( int interval ) {
	native.swapInterval = interval;
}

/*
====================
VK_Init
====================
*/
bool VK_Init( void *sdlWindow ) {
	common->Printf( "----- Initializing Vulkan renderer -----\n" );

	vkr.window = sdlWindow;
	native.swapInterval = r_swapInterval.GetInteger();
	native.createdSwapInterval = -2;
	native.swapchainDirty = true;
	vkr.swapIndex = -1;

	if ( !VK_CreateInstance() || !VK_CreateSurface() || !VK_PickPhysicalDevice() || !VK_CreateDevice() ) {
		VK_Cleanup();
		return false;
	}

	vkr.depthFormat = nvrhi::Format::D24S8;
	const nvrhi::FormatSupport need = nvrhi::FormatSupport::DepthStencil | nvrhi::FormatSupport::Texture;
	if ( ( vkr.device->queryFormatSupport( vkr.depthFormat ) & need ) != need ) {
		vkr.depthFormat = nvrhi::Format::D32S8;
	}

	VK_CreateSemaphores();
	vkr.frameList = vkr.device->createCommandList();
	vkr.uploadList = vkr.device->createCommandList();
	if ( vkr.copyQueue ) {
		vkr.copyList = vkr.device->createCommandList( nvrhi::CommandListParameters().setQueueType( nvrhi::CommandQueue::Copy ) );
	}
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkr.frames[i].done = vkr.device->createEventQuery();
		vkr.frames[i].submitted = false;
		vkr.frames[i].stream.Init( 16 * 1024 * 1024 );
	}
	vkr.frameIndex = 0;
	vkr.frameSerial = 1;
	vkr.completedSerial = 0;

	VK_CreateSwapchain();	// may fail while the window is minimized, retried every frame
	VK_LatchVertexFormat();
	VK_GLEmu_Init();
	VK_Graph_Init();
	VK_Backend_Init();
	VK_Scene_Init();
	// culling, mesh shader raster and HZB pipelines.
	VK_VisBuffer_Init();
	// material classification, evaluation, decals.
	VK_VT_Init();	// virtual texturing
	// MIP feedback buffer
	VK_Stream_Init();
	VK_Material_Init();
	VK_Decals_Init();
	VK_LevelDecals_Init();
	VK_Weather_Init();
	// acceleration structures, light tiles, SSDO, lighting.
	VK_RT_Init();
	VK_Sky_Init();		// the fog binds its air
	// GI before lighting, which binds its targets
	VK_Glow_Init();
	VK_GI_Init();
	// particle collisions (after the scene and ray tracing)
	VK_Particles_Init();
	VK_Embers_Init();	// embers of burning bodies
	VK_Sparks_Init();	// GPU sparks
	VK_Arcs_Init();
	VK_Gas_Init();
	VK_Temperature_Init();	// before the first view: the material passes bind its volume
	VK_Fluid_Init();
	VK_Deform_Init();
	VK_Motion_Init();
	VK_Skin_Init();
	VK_Micromap_Init();
	VK_Lod_Init();
	VK_PoseClusters_Init();
	VK_ClusterLod_Init();
	VK_Relief_Init();
	VK_RayQueries_Init();
	VK_Denoiser_Init();
	VK_Reflections_Init();	// reflections (after GI)
	VK_PT_Init();	// path tracer (after GI)
	VK_Lighting_Init();
	VK_RTAO_Init();
	VK_Forward_Init();	// translucent interactions
	VK_Glass_Init();
	VK_Post_Init();	// resolve and post-processing
	VK_SSS_Init();	// skin subsurface scattering
	VK_PrepareMaterials();	// after vid_restart the level is still there

	vkr.active = true;
	return true;
}

/*
====================
VK_Shutdown
====================
*/
void VK_Shutdown( void ) {
	if ( !vkr.window && !native.instance ) {
		return;
	}
	VK_ImGui_Shutdown();
	VK_Cleanup();
}

