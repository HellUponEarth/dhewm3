Vulkan-Headers v1.4.370 (https://github.com/KhronosGroup/Vulkan-Headers), Apache-2.0 / MIT, see include/LICENSE.md.

Only include/ is vendored, for the new renderer (neo/renderer/Vulkan) and NVRHI (neo/libs/nvrhi).
Nothing links against a Vulkan SDK: SDL loads the Vulkan loader at runtime.

Removed because nothing includes them: vulkan_raii.hpp, vulkan_shared.hpp, vulkan_hash.hpp,
vulkan_format_traits.hpp, vulkan_extension_inspection.hpp, vulkan_static_assertions.hpp,
vulkan_video.hpp (and the C++20 module files).
