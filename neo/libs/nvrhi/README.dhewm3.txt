NVRHI commit 648f745142a929a1a61c91799a3be1f6969bbcf8 (https://github.com/NVIDIA-RTX/NVRHI), MIT. Vulkan backend + validation only; D3D11/D3D12 not vendored.

Local changes (marked "Code Modification - dhewm3 Vulkan Renderer"):
- vulkan::DeviceDesc::pipelineCache: the engine passes its own VkPipelineCache (loaded from / saved to
  disk) and NVRHI does not destroy it (include/nvrhi/vulkan.h, src/vulkan/vulkan-device.cpp,
  src/vulkan/vulkan-backend.h).
- VulkanContext::concurrentQueueFamilies: with a compute queue in another queue family, buffers and
  images use VK_SHARING_MODE_CONCURRENT so the async compute passes can use them without ownership
  transfers (src/vulkan/vulkan-backend.h, vulkan-device.cpp, vulkan-buffer.cpp, vulkan-texture.cpp).
- Barrier stages (src/vulkan/vulkan-state-tracking.cpp, sanitizeBarrierStages): the ray tracing shader stage is
  dropped (the engine only uses ray queries; rayTracingPipeline isn't enabled), and barriers recorded on a
  compute / copy queue that name graphics stages wait on all commands instead (validation errors
  VUID-VkBufferMemoryBarrier2-srcStageMask-07946 and VUID-vkCmdPipelineBarrier2-srcStageMask-09675). On a copy
  queue the same goes for the compute and acceleration structure stages.

All files that differ from the original commit: include/nvrhi/nvrhi.h, include/nvrhi/vulkan.h, src/validation/validation-commandlist.cpp
and in src/vulkan: vulkan-allocator, -backend.h, -buffer, -constants, -device, -queries, -raytracing, -resource-bindings,
-state-tracking, -texture, -upload.
