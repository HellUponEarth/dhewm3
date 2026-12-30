/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

/*
	A Vulkan layer that leaves out all drawing and compute work, for machines without a graphics card.

	The renderer still does everything up to the driver, so its crashes are still found, but no picture comes
	out and the software driver costs next to nothing. playtest.py compiles and loads it.
*/

#include <cstring>
#include <map>
#include <mutex>

#include <vulkan/vulkan.h>

// from vulkan/vk_layer.h, which the engine's own copy of the headers doesn't have: how the loader names the next layer
static const int VK_LAYER_LINK_INFO = 0;

typedef struct VkLayerInstanceLink_ {
	struct VkLayerInstanceLink_ *	pNext;
	PFN_vkGetInstanceProcAddr		pfnNextGetInstanceProcAddr;
	PFN_vkVoidFunction				pfnNextGetPhysicalDeviceProcAddr;
} VkLayerInstanceLink;

typedef struct VkLayerDeviceLink_ {
	struct VkLayerDeviceLink_ *		pNext;
	PFN_vkGetInstanceProcAddr		pfnNextGetInstanceProcAddr;
	PFN_vkGetDeviceProcAddr			pfnNextGetDeviceProcAddr;
} VkLayerDeviceLink;

typedef struct {
	VkStructureType					sType;
	const void *					pNext;
	int								function;
	union { VkLayerInstanceLink *	pLayerInfo; } u;
} VkLayerInstanceCreateInfo;

typedef struct {
	VkStructureType					sType;
	const void *					pNext;
	int								function;
	union { VkLayerDeviceLink *		pLayerInfo; } u;
} VkLayerDeviceCreateInfo;

static std::mutex											lock;
static std::map<void *, PFN_vkGetInstanceProcAddr>			instances;
static std::map<void *, PFN_vkGetDeviceProcAddr>			devices;
static VkInstance											lastInstance;

// everything created from one instance or device starts with the same pointer
static void *Key( const void *handle ) {
	return *(void * const *)handle;
}

static void VKAPI_CALL Nothing( void ) {
}

static bool IsWork( const char *name ) {
	// vkCmdDrawIndirect and the like take different arguments, which doesn't matter to a function that ignores them
	return !strncmp( name, "vkCmdDraw", 9 ) || !strncmp( name, "vkCmdDispatch", 13 ) || !strncmp( name, "vkCmdTraceRays", 14 );
}

static VKAPI_ATTR VkResult VKAPI_CALL CreateInstance( const VkInstanceCreateInfo *info, const VkAllocationCallbacks *allocator, VkInstance *instance ) {
	VkLayerInstanceCreateInfo *link = (VkLayerInstanceCreateInfo *)info->pNext;
	while ( link && !( link->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && link->function == VK_LAYER_LINK_INFO ) ) {
		link = (VkLayerInstanceCreateInfo *)link->pNext;
	}
	if ( !link ) {
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	PFN_vkGetInstanceProcAddr next = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	link->u.pLayerInfo = link->u.pLayerInfo->pNext;
	VkResult result = ( (PFN_vkCreateInstance)next( VK_NULL_HANDLE, "vkCreateInstance" ) )( info, allocator, instance );
	if ( result == VK_SUCCESS ) {
		std::lock_guard<std::mutex> guard( lock );
		instances[ Key( *instance ) ] = next;
		lastInstance = *instance;
	}
	return result;
}

static VKAPI_ATTR VkResult VKAPI_CALL CreateDevice( VkPhysicalDevice gpu, const VkDeviceCreateInfo *info, const VkAllocationCallbacks *allocator, VkDevice *device ) {
	VkLayerDeviceCreateInfo *link = (VkLayerDeviceCreateInfo *)info->pNext;
	while ( link && !( link->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && link->function == VK_LAYER_LINK_INFO ) ) {
		link = (VkLayerDeviceCreateInfo *)link->pNext;
	}
	if ( !link ) {
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	PFN_vkGetInstanceProcAddr nextInstance = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	PFN_vkGetDeviceProcAddr nextDevice = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
	link->u.pLayerInfo = link->u.pLayerInfo->pNext;
	VkResult result = ( (PFN_vkCreateDevice)nextInstance( lastInstance, "vkCreateDevice" ) )( gpu, info, allocator, device );
	if ( result == VK_SUCCESS ) {
		std::lock_guard<std::mutex> guard( lock );
		devices[ Key( *device ) ] = nextDevice;
	}
	return result;
}

extern "C" __attribute__(( visibility( "default" ) )) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL nogpu_GetDeviceProcAddr( VkDevice device, const char *name ) {
	if ( !strcmp( name, "vkGetDeviceProcAddr" ) ) {
		return (PFN_vkVoidFunction)nogpu_GetDeviceProcAddr;
	}
	PFN_vkGetDeviceProcAddr next;
	{
		std::lock_guard<std::mutex> guard( lock );
		next = devices[ Key( device ) ];
	}
	PFN_vkVoidFunction function = next ? next( device, name ) : NULL;
	return function && IsWork( name ) ? (PFN_vkVoidFunction)Nothing : function;
}

extern "C" __attribute__(( visibility( "default" ) )) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL nogpu_GetInstanceProcAddr( VkInstance instance, const char *name ) {
	if ( !strcmp( name, "vkGetInstanceProcAddr" ) ) {
		return (PFN_vkVoidFunction)nogpu_GetInstanceProcAddr;
	}
	if ( !strcmp( name, "vkGetDeviceProcAddr" ) ) {
		return (PFN_vkVoidFunction)nogpu_GetDeviceProcAddr;
	}
	if ( !strcmp( name, "vkCreateInstance" ) ) {
		return (PFN_vkVoidFunction)CreateInstance;
	}
	if ( !strcmp( name, "vkCreateDevice" ) ) {
		return (PFN_vkVoidFunction)CreateDevice;
	}
	if ( !instance ) {
		return NULL;
	}
	PFN_vkGetInstanceProcAddr next;
	{
		std::lock_guard<std::mutex> guard( lock );
		next = instances[ Key( instance ) ];
	}
	PFN_vkVoidFunction function = next ? next( instance, name ) : NULL;
	return function && IsWork( name ) ? (PFN_vkVoidFunction)Nothing : function;
}
