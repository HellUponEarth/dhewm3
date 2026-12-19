# GPU compute passes: light culling, deforms, ray tracing refit

Three pieces of per-frame geometry work that Doom 3 does on the CPU can run as OpenGL 4.3 compute
passes instead. Each one has its own CVar, and each defaults to `0`, which keeps the original code
path and allocates nothing.

| CVar | Replaces | Code |
|------|----------|------|
| `r_gpuLightCulling` | `R_CreateLightTris` per-triangle facing and light volume culling | `neo/renderer/tr_gpulightcull.cpp` |
| `r_gpuDeforms` | `deform sprite / tube / flare / turbulent / expand / move` vertex generation | `neo/renderer/tr_gpudeform.cpp` |
| `r_rtGpuRefit` | BVH refit of animated models for ray tracing (`r_rayTracing 1`) | `neo/renderer/tr_raytrace.cpp` |

The three passes share entry point loading and helpers in `neo/renderer/tr_gpucompute.h/.cpp`. All
three read vertexes straight from the vertex cache VBOs. A vertex cache block starts at an arbitrary
4-byte offset, so it is bound from the next lower `GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT` boundary
and the shader is told how many words to skip. Nothing is copied.

## Light triangle culling (`r_gpuLightCulling`)

The original renderer builds a "light surface" for every surface and light pair. It is a copy of the
surface's index list that keeps only the triangles that face the light and touch the light volume.
Animated models redo this every frame, for every light that touches them.

With `r_gpuLightCulling 1`, surfaces with at least `r_gpuLightCullMinTris` triangles skip that step.
Their light surface references all ambient indexes and is flagged. At the start of
`RB_ARB2_DrawInteractions`, a compute dispatch per flagged light surface runs the same tests per
triangle:

* back face: `cross(v3 - v1, v2 - v1) · (light - v1) < 0`. Degenerate triangles are culled, as on the CPU.
* outside: all three vertexes lie behind one of the six light planes (with `LIGHT_CLIP_EPSILON`).

The surviving triangles are appended to a per-frame index buffer, and the count goes into a
`DrawElementsIndirect` command. `RB_DrawElementsWithCounters` draws flagged surfaces with that
command, so every pass that draws light surfaces uses the culled list with no change of its own.

Notes:

* Surfaces that lie fully inside the light and also light their back faces need no culling. They stay
  on the CPU path, which already just references the ambient indexes.
* Triangle order inside one light surface is not kept. Interactions add with `GL_EQUAL` depth, so the
  image is the same.
* `r_usePreciseTriangleInteractions 1` (exact clipping, off by default) keeps the CPU path.
* Light surface bounds are the ambient surface bounds. The scissor and view culling can be a little
  looser than on the CPU path.
* Flagged surfaces get an index buffer even with `r_useIndexBuffers 0`.
* Changing the CVar frees all interactions. They are recreated on their next use.
* This complements clustered forward shading (`r_clusteredForward`). Clustered lights draw whole
  ambient surfaces and cull per pixel. This pass covers the lights that stay multipass.
* Cost: one small dispatch per flagged light surface and view, up to 4 bytes per source index per
  frame for the output, and 20 bytes per surface for the indirect commands.

## Deforms (`r_gpuDeforms`)

With `r_gpuDeforms 1`, the front end reserves the deformed vertexes in the frame temp vertex cache
(`AllocFrameTemp` with `NULL` data). It computes only the per-surface values that depend on the view
and queues a job:

* sprite: local left and up vectors
* tube: local view origin and the source indexes
* flare: plane, viewer distance, spread and winding
* turbulent: table values and registers
* expand / move: distance

`RB_GpuDeform_ExecuteJobs` runs at the start of the back end, after the GPU skinning jobs. It does one
dispatch per job and writes the `idDrawVert` array into the reserved block, so every pass reads it
unchanged. Index lists don't depend on the view and are still built on the CPU.

Notes:

* Only materials without light interactions use it, because `R_FinishDeform` derives tangents on the
  CPU for lit materials.
* Eyeball and particle deforms stay on the CPU.
* Tubes and flares run in a single invocation, which keeps the original write order. That includes the
  original's index addressing, which reads the indexes of a quad at "vertex number + edge".
* The original leaves sprite colors and sprite or flare normals and tangents uninitialized. The
  compute version copies them from the source vertex (sprites) or writes zero (flares).
* GUI quads are not moved. Recursive GUIs and deforms read their vertexes in CPU memory, and their
  transform already runs on the GPU.

## Ray tracing BVH refit (`r_rtGpuRefit`)

Each full rebuild of a dynamic entity's BVH also stores two lists:

* for every BVH-ordered triangle, its three vertex indexes, grouped by surface
* the node indexes, sorted by depth

On frames where the model was regenerated and every surface has its ambient vertex cache, the CPU
refit is skipped. The back end then runs these passes, right after `RT_UploadScene`:

1. one dispatch per surface writes the new positions into the triangle pool (`.w` keeps material and flags)
2. one dispatch per tree depth, deepest first and over all entities at once, recomputes node bounds
   with the same 0.001 padding as `RT_NodeSetBounds`

The top-level BVH needs bounds on the CPU. It uses the union of the surface bounds, which are computed
together with the vertexes.

Notes:

* Full rebuilds (topology changes, and every `r_rtRefitFrames` frames) and the top-level build stay on
  the CPU.
* The dynamic pools are uploaded from the CPU copy every frame. After a GPU refit, the CPU copy is
  refitted once on the next frame where the model did not change, so an entity that stops animating
  keeps its last pose.
* Entities that are only shadow casters in a frame may have no ambient cache. They use the CPU refit.
* `r_rtDebug 1` prints the refitted triangle and node counts.

## Verification so far

* All touched C++ files pass `g++ -fsyntax-only -Wall`.
* The four compute shaders validate with `glslangValidator` (GLSL 430).
* The shaders were run on Mesa llvmpipe (GL 4.5) against Python ports of the original CPU code:
  * light culling: identical triangle sets, facing and volume-only modes, unaligned buffer offsets
  * deforms: sprite, expand, move, turbulent (all four clamp / snap table modes), tube (1 and 3 quads)
    and flare, within float rounding
  * refit: two entities with two surfaces each, matching node bounds, and material words kept
* Not yet built in full or run in game. That waits for the combined build.
