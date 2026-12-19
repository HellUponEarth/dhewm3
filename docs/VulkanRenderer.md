# The new Vulkan renderer

dhewm3's renderer is being rewritten as a GPU-driven Vulkan pipeline. The new renderer is built next to
the old OpenGL renderer and replaces it once it renders everything Doom 3 needs; then the old one is
deleted. The full plan (11 passes, 10 stages) is in the project's "New renderer: staged plan".

## Requirements

* A GPU with hardware ray tracing and mesh shaders: NVIDIA RTX 20 series, AMD RX 6000 series, Intel Arc
  or newer, with a Vulkan 1.3 driver.
* Nothing extra at build time: the Vulkan headers (`neo/libs/vulkan`, Apache-2.0) and NVRHI
  (`neo/libs/nvrhi`, MIT) are in the source tree, and SDL loads the Vulkan loader at runtime.
* CMake option `VULKAN` (default `ON`, needs SDL2 or SDL3). The engine executable and NVRHI are compiled
  as C++17; the game DLLs are unchanged.

## Using it

| Cvar | Default | Meaning |
| --- | --- | --- |
| `r_backend` | `opengl` | `vulkan` selects the new renderer (`vid_restart`). Falls back to OpenGL with a warning if the GPU or driver can't run it. |
| `r_vkValidation` | `0` | Khronos validation layer plus NVRHI's validation (slow, for development). |
| `r_vkDevice` | `-1` | Index of the Vulkan device to use, `-1` picks the best one. |

## Stage 1 (foundation): what works

* Device, swapchain and frame loop through NVRHI; `r_swapInterval` picks the present mode.
* All textures the engine loads (`idImage`, cinematics, ImGui) become NVRHI textures in one bindless
  table, through a small emulation of the GL texture calls, so image loading is unchanged.
* Menus, HUD, console, GUIs and in-world screens are drawn like before: every material stage with its
  blend mode, alpha test, texgen and texture matrix.
* 3D views show a preview until the lighting stages land: a depth pass, the diffuse maps of lit
  materials with a headlight, then the ambient stages (light textures, glows, skies, decals,
  translucent surfaces and `_currentRender` effects). Mirrors and portals are clipped.
* `r_brightness` and `r_gamma` are applied when presenting; ImGui (settings menu, Forge editor) draws
  on top at full window resolution.

Not drawn yet: light interactions, shadows, fog and blend lights, ARB program stages (heat haze, glass).
The old renderer's GL features (shadow maps, post processing, GPU skinning and so on) stay off while
the Vulkan renderer runs; their replacements are the passes of the new pipeline.

## Source layout

* `neo/renderer/Vulkan/vk_public.h`: everything the rest of the engine calls.
* `vk_device.cpp`: instance, device, swapchain, frames, stream buffers.
* `vk_glemu.cpp`: GL texture emulation and the bindless texture table.
* `vk_backend.cpp`: executes the render command list (views, copies, present).
* `vk_imgui.cpp`: Dear ImGui drawing.
* `shaders/*.vert|frag`: GLSL sources. `shaders/compile_shaders.py` regenerates `vk_shaders.cpp` with
  `glslangValidator` (only needed after changing a shader).
