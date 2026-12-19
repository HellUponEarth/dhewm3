# GPU driven culling and indirect draws

Modeled on idTech 7 ("Rendering the Hellscape of Doom Eternal", SIGGRAPH 2020) and the two phase
occlusion culling of "GPU-Driven Rendering Pipelines" (Haar & Aaltonen, SIGGRAPH 2015). Off by
default: with `r_gpuCulling 0` nothing is allocated and the renderer is unchanged.

## What it does

The original renderer only culls whole surfaces against the frustum and the portal areas on the CPU,
so a surface behind a wall in the same area is still drawn in the depth prepass, once per light that
touches it, and in the ambient / blend passes. With `r_gpuCulling 1`:

1. **Hi-Z.** After the depth prepass the depth buffer of the view is copied and reduced by compute
   shaders into an R32F mip chain that keeps the farthest depth of every block. A surface whose
   bounding box is completely behind that depth is hidden.
2. **Merged depth prepass** (`r_gpuCullPrepass`, needs `r_drawMerge 1`). Every surface of a merged group
   gets its own indirect command and a group is drawn with one `glMultiDrawElementsIndirect`.
   - Phase 1: a compute shader tests each surface against the frustum and last frame's Hi-Z (with last
     frame's view projection) and draws what passes.
   - The Hi-Z of this frame is built from that depth.
   - Phase 2: surfaces phase 1 rejected are tested against this frame's Hi-Z and drawn if visible.
   The final depth buffer is the same as the original pass, also after camera cuts and teleports.
3. **Light and shader passes** (`r_gpuCullPasses`, needs `r_useIndexBuffers 1`). Every view surface and
   every light interaction surface is tested against this view's Hi-Z, and `RB_ARB2_DrawInteraction` and
   the standard stage path of `RB_STD_T_RenderShaderPasses` draw it with `glDrawElementsIndirect`. A
   hidden surface becomes a draw with zero instances: no vertex shading, no rasterization, no fill in
   any light. This is exact, because those passes only draw where the surface passes a LEQUAL / EQUAL
   depth test against the prepass depth.

The CPU never reads the culling results back (except for `r_showGpuCull 1`).

## What is never culled

Stencil shadow volumes and shadow map casters (visible from the light, not the camera), stages with
`depthFunc always`, new style (vertex / fragment program) stages, deformed surfaces (sprites, tubes,
flares, particles: their bounds are not computed), GUI surfaces (all zero bounds), weapon / model
depth hack spaces, `r_singleTriangle` views, and surfaces whose vertexes or indexes are not in
vertex buffer objects. They draw exactly like the original renderer.

## CVars

| cvar | default | meaning |
|---|---|---|
| `r_gpuCulling` | 0 | 1 = GPU culling with indirect draws, 0 = original path |
| `r_gpuCullPrepass` | 1 | cull the merged depth prepass in two phases (needs `r_drawMerge 1`) |
| `r_gpuCullPasses` | 1 | cull light interactions and shader passes (needs `r_useIndexBuffers 1`) |
| `r_gpuCullOcclusion` | 1 | 0 = frustum culling only (debugging) |
| `r_gpuCullDepthBias` | 0.00001 | depth margin of the occlusion test (window depth units) |
| `r_showGpuCull` | 0 | print per view statistics (reads results back, slow) |

Requirements: OpenGL 4.3 (compute shaders, shader storage buffers, image load / store, multi draw
indirect) and vertex buffer objects. Without them the cvar prints a message once and the original
path is used.

## Cost

GPU memory: one depth texture and two R32F Hi-Z mip chains of the view size (about 15 bytes per pixel
in total), plus 20 bytes of command and 48 bytes of bounds per surface per view. GPU time per culled
view: a depth copy (a resolve too with multisampling), about log2(view size) small reduction
dispatches and one culling dispatch per phase (one thread per surface). CPU: collecting the surface
bounds and a hash lookup per interaction / stage draw. The win is the vertex, raster and per light
fill work of hidden surfaces; in open scenes with little occlusion the extra passes can cost more than
they save.

## Testing

```
r_drawMerge 1
r_useIndexBuffers 1
r_gpuCulling 1
r_showGpuCull 1     // prints surfaces drawn in phase 1 / 2 and culled, per view
```

Screenshots with `r_gpuCulling 0` and `1` should match exactly. `r_gpuCullOcclusion 0` must also match
and shows how much of the win comes from frustum versus occlusion culling.

## Possible follow-ups

- Triangle cluster culling (split big surfaces into chunks with their own bounds), as idTech 7 does.
- Compaction with `GL_ARB_indirect_parameters` (`glMultiDrawElementsIndirectCount`) instead of zero
  instance commands.
- Culling the shadow mapped interaction paths and the clustered forward path the same way.
