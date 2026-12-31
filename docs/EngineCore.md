<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Engine core: jobs, memory, SIMD math, frame pipelining, streaming

This document covers the engine services under the renderer and the game: the job system, the memory
system, the structure-of-arrays (SoA) math kernels and, in later steps, frame pipelining and streaming.
They follow the model of idTech since Doom 2016. The frame is split into small jobs that keep every core
busy, the frame loop does no general purpose allocation, hot loops work on 4 to 8 items per instruction,
the game runs one frame ahead of the renderer, and data streams in and out under fixed budgets.

## Status

| Step | What | State |
| --- | --- | --- |
| 1 | Job graph, memory system, SoA math | Done (PR 83) |
| 2 | Frame pipelining: render thread, render snapshot, job domains | PR 87 (`r_renderThread`, on by default) |
| 3 | Streaming I/O thread and texture streaming from MIP feedback under a VRAM budget | This change (`image_streamMode`) |
| 4 | Geometry and BLAS streaming | Later: Doom 3 levels fit in memory, so it only pays off for large mod levels |

Renderer internals of the same spec (frame graph resource declarations with automatic barriers, transient
memory aliasing, per-pass GPU timings for dynamic resolution, reverse-Z, camera-relative rendering, one
C++/GLSL struct header, BLAS compaction) belong to the Vulkan renderer; see `VulkanRenderer.md`.

## Job system (`framework/JobSystem.h`)

Jobs are plain function pointers over an index range, grouped in job lists (see the header for the API and
the thread-safety rules jobs must follow).

* **Lock-free taking.** Submitted lists sit in a table of slots. A thread reserves the next job of a list
  with one atomic increment, so many tiny jobs no longer queue on a mutex. The mutex is only used to
  publish or retire a list, for the job graph and to sleep or wake threads.
* **Job graph.** `list->DependsOn( other )` holds a list back until `other` finished. The thread that
  finishes the last job of a list releases the lists that waited for it, so a chain like
  animation → skinning → culling runs without the submitting thread waiting between the steps. Lists
  without jobs are join nodes. With `com_jobs 0` the graph runs in the same order on the calling thread.
* **Waiting helps.** A thread that waits for a list runs that list's jobs, and when the list is blocked
  it runs any other published job.
* **Thread slots.** `jobSystem->GetThreadIndex()` gives 0 for the main thread, 1 to 32 for workers and
  higher numbers for engine threads that call `RegisterThread()`. Per-thread memory uses it. Other
  threads get -1.
* **Profiling.** `jobs_info` prints each job list name's job count and CPU time for the last frame. Tracy
  builds get one profiler zone per job, named after its list.

| Cvar | Default | Meaning |
| --- | --- | --- |
| `com_jobs` | `1` | `1` runs jobs on worker threads (the Vulkan renderer's parallel recording needs it). |
| `r_jobsMonsters` | `1` | With `com_jobs 1`: skins every animated model in view, tangents included, in one parallel batch. `0` skins them one after the other. |
| `r_jobsView` | `1` | With `com_jobs 1`: looks up on the worker threads which entity each light touches and what of it is lit or casts a shadow. Whatever has to be made first (a new interaction, a cut-out light list, a vertex cache) is still made on the main thread. `0` does all of it there. |
| `com_uncapFPS` | `1` | Single player draws frames between the 60 game tics a second, see below. `0` is one frame per tic. |
| `in_lateLook` | `1` | Reads the mouse once more right before each picture, see below. `0`: the view comes from the last tic. |
| `com_lowDelay` | `1` | Starts a frame only when the graphics card is nearly ready for it, see below. `0`: at once. |
| `com_maxFPS` | `0` | With `com_uncapFPS`: most frames per second, `0` = no limit (vsync still applies). |
| `com_jobThreads` | `0` | Worker threads; `0` = logical cores - 1. |
| `com_jobSpin` | `2000` | Pause loops an idle worker polls for new work before it sleeps. Waking a thread costs several microseconds, more than many small jobs take. `0` sleeps at once. |

`jobs_test` checks `ParallelFor` against a serial run and a four-list graph submitted in reverse order.

## Memory system (`framework/MemorySystem.h`)

| Part | Use |
| --- | --- |
| Tags and budgets | Every allocation of this system belongs to a tag (`frame`, `pool`, `renderSnapshot`, `gpuTextures`, `streaming`, `physics`, ...). Each tag has a size, a peak, a budget and an overrun count. Systems that allocate elsewhere (GPU heaps) report with `Mem_TagAdd()`. |
| Frame memory | `Mem_FrameAlloc()`: two arenas, each thread bumps a pointer in its own 64 KB chunk, nothing is freed one by one, the older arena is reset at the start of each frame. Memory stays valid for one full frame after the one that allocated it, which is what frame pipelining needs. Jobs may use it (no locks). |
| Small object pools | `Mem_PoolAlloc()` / `Mem_PoolFree()`: size classes from 16 to 1024 bytes in 64 KB pages owned by one thread. Freeing from another thread hands the block back through a lock-free list. |
| Fixed lists | `idFixedList<T>`: capacity set once (startup or level load), never grows; a full list refuses the element and counts an overrun for its tag, like the renderer's hard limits on lights, decals and IDs per grid cell. |
| Tagged blocks | `Mem_AllocTagged()` / `Mem_FreeTagged()`: thread-safe aligned allocation for big blocks that a system divides itself. |

Doom 3's own heap (`Mem_Alloc`) keeps its allocator but now takes a spin lock, because with `r_renderThread` the back end can allocate (texture uploads) while the game tics allocate on the main thread.

| Cvar / command | Default | Meaning |
| --- | --- | --- |
| `com_frameMemoryMB` | `32` | Size of each frame arena (read at the first frame). Requests beyond it still succeed through a slower fallback and count as `frame` overruns. |
| `com_memBudgetWarnings` | `1` | Warn (once per second per tag) about overruns. |
| `memBudgets` | | Prints every tag: size, peak, budget, overruns. Tags over their budget are red. |
| `memBudget <tag> <MB>` | | Sets a budget (`0` = none). |

## SoA math (`idlib/math/SimdSoA.h`)

Kernels that take each field in its own array (all `minX`, then all `minY`, ...) and process 4 (SSE4.1)
or 8 (AVX2 + FMA) items per instruction:

* `CullBoxes` / `CullSpheres`: against up to 32 planes that face out of the volume (Doom 3's frustum convention).
* `OBBOverlapsBoxes`: an oriented box (light volume, decal projector) against many AABBs (grid cells), for
  light and decal binning. The separating axis test on the 6 face axes never misses an overlap. It can
  report a few extra overlaps that only an edge axis would separate.
* `TransformPoints` (3x4 matrix) and `Lerp` (pose blending on SoA float streams).
* `CullBoxGroups`, `LineSides` and `SplitPairs`: the collision detection, see below.

Only `SimdSoA_SSE41.cpp` and `SimdSoA_AVX2.cpp` are compiled for those instruction sets. The level is
chosen at runtime from CPUID and OS support, so the engine and game DLLs still run on CPUs without AVX2,
and on other architectures, where the scalar kernels are used.

| Cvar / command | Default | Meaning |
| --- | --- | --- |
| `com_simdSoA` | `-1` | Highest level: `-1` best supported, `0` scalar, `1` SSE4.1, `2` AVX2 + FMA. |
| `soaTest` | | Compares every level with the scalar reference on 100k random items and times them. |

Measured in the development container (a 4-core x86-64 CPU with AVX2), the speedup over scalar was 7 to 11
times for box culling, 9 to 16 times for sphere culling, 3 to 6 times for the OBB test, and no item differed
from the reference. The OBB test was also compared with an exact separating axis test (`idBox`) on
1 million pairs and missed no overlap.

### Collision detection (`cm/`)

A trace looks at every polygon of the BSP nodes it passes, and on Doom 3's levels about 97% of them are thrown out by
their contents, bounds or plane. Two steps are done eight at a time:

* **Throwing out polygons and brushes.** Each node with 3 or more keeps a second copy of what decides that, eight
  polygons side by side (`cm_refGroups_t`, built by `GroupReferences` when a model is loaded). `CullBoxGroups` throws
  out a group without touching the polygons. Its tests have some slack for rounding, and what passes goes through id's
  tests as before, so the outcome of a trace doesn't depend on it.
* **Which corner passes which edge at which side.** `LineSides` finds the signs `CM_SetEdgeSidedness` and
  `CM_SetVertexSidedness` calculate one by one, for all corners or edges of the moving body. Same order of additions, no
  fused multiply-add: the signs are the same to the last bit. `SplitPairs` then picks the few edges that can hit.

`com_simdSoA 0` is id's former path. Whoever changes a rejection test in `TranslateTrmThroughPolygon`,
`RotateTrmThroughPolygon`, `TestTrmInPolygon` or `TestTrmVertsInBrush` has to look at `SetupWideTrace` too: it may only
throw out what those would. Polygons, brushes and nodes must not change after `GroupReferences`.
The second copy takes 4 to 8 MB in the levels measured; loading takes as long as before.

Compared with the former code on 8 levels, all results were the same bit for bit. Checks near each other, as in play,
took between the same time and 40% of it: most gain for bullets and sight lines in detailed rooms, least for rotations.

## Frame pipelining (`renderer/RenderThread.cpp`)

With `r_renderThread 1` the back end of frame n (Vulkan command recording and submission) runs on a render
thread while the game logic of frame n+1 runs on the main thread:

```
main:    ... front end n | EndFrame: hand off n | events | game tics n+1 .......... | ImGui, front end n+1 ...
render:                                                  | back end n (overlap) |
```

Only the game tics overlap the back end. The front end, the image and model managers, the vertex cache,
the GL texture emulation and ImGui were written for one thread, so everything except the game tics stays
ordered with the back end. The game tics (physics, AI, scripts, animation) are the part of the frame that
never touches GPU resources, and in busy scenes a large part of the CPU frame. How the overlap stays safe:

| What the game tics change | How the back end is protected |
| --- | --- |
| entityDefs and lightDefs (moved, freed) | The back end reads the render snapshot copied into `viewEntity_t` / `viewLight_t` when the view was built (model, entity index, shader parms, origin, axis, bounds, xray index, noShadow, noSpecular, parallel). `entityDef` / `lightDef` are only compared, never read. |
| Freed triangle surfaces and vertex cache blocks | They are deferred as before. The frame memory reset and `vertexCache.EndFrame()` run after the back end has finished (the after-back-end step at the next sync), not inside `EndFrame()`. |
| An entity's dynamic model rebuilt in place (model traces on an animated entity) | `R_EntityDefDynamicModel()` waits for the back end first. |
| Image, model and level loads, renderer / system / tool commands, screenshots, `vid_restart` | These entry points call `R_RenderThread_Sync()`, which waits for the back end (or runs a back end that hasn't started yet). |
| Ray query answers | The back end keeps the material's decl index; `VK_RayQuery_Result()` looks the material up on the game's thread. |

The render thread never reads files. Images it meets unloaded are drawn white for that frame and loaded by
the main thread at the next sync; images of the frame's materials and cinematic frames are loaded or decoded
on the main thread before the hand-off. Prints from the render thread and from job workers go to a queue the
main thread prints. An error on the render thread ends that back end and is raised again on the main thread.

Job domains: a job list belongs to the thread that started the work (lists submitted from a job inherit its
domain). Workers run jobs of every domain, but the main thread and the render thread only help with their
own lists while they wait. Otherwise the main thread could run a render thread job in the middle of the
game logic, and that job could wait for the main thread.

When nothing opens the overlap window (menus, loading screens, multiplayer, demos), the main thread runs
the waiting back end itself at the next sync, in the original order. The ImGui frame starts after the game
tics when the render thread is on, because the previous frame's ImGui draw data is rendered by that back end.

| Cvar | Default | Meaning |
| --- | --- | --- |
| `r_renderThread` | `1` | `1` runs the back end on the render thread while the next frame's game logic runs. `0` is the original order. |
| `r_showRenderThread` | `0` | Prints once a second how many back ends ran on the render thread, how many on the main thread, and how long the main thread waited. |

Cost: one thread (8 MB stack) once enabled, a few microseconds per frame for the hand-off and the image /
cinematic prepass, and about 150 bytes more per `viewEntity_t`. The main thread waits only when the back
end takes longer than the game tics. Known limits: the back end still reads triangle data of the frame it
draws on the CPU in two places (particle collision vertexes, ember birth triangles); if the game frees a
decal of a burning body in the same frame, the embers can read freed decal vertexes for that frame (wrong
ember positions for one frame at worst). A `common->Error` on a job worker during the back end is not
handed to the main thread (as before this change).

## Streaming I/O (`framework/StreamingIO.h`)

Threads that read files for the streaming systems and for level loads. Any thread may open and read files (each
opened file has its own handle, also inside a `.pk4`); writing them stays with the main thread. A request reads a byte
range of an opened file, or runs a function that opens its files itself. Requests sit in a fixed table of 512, are
taken by priority and then in order, and are polled (`StreamIO_Status`) or waited for (`StreamIO_Wait`, which reads a
request itself that no thread has begun); the destination memory stays the caller's. Without threads (dedicated server)
a read happens when its status is asked for.

In play one thread works, so that streaming takes no time from the frame. While a level loads (`StreamIO_BeginLevelLoad`
to `StreamIO_EndLevelLoad`) there are more:

* **Textures and relief.** Finding a cache file, comparing its age with the source image, reading and unpacking it is one
  request per image. The main thread only uploads. Before this it found and opened all files itself, one after the other.
* **Read ahead.** `StreamIO_ReadAhead` reads a file and throws it away, so the operating system has it in memory when it is
  opened for real. Whoever opens it goes the same way as always, so mods, old savegames and the search order are not
  affected, and a wrong guess only costs a read. Guessed are the level's own files, the models of its entities, the models
  and animations of the monsters and things in it (from the text of the declarations), and each image as soon as a material
  names it. At most 1.5 GB per level.
* **Hard disks.** `fs_readThreads 0` asks the system whether the drives of the game's folders have a moving head. If so, two
  threads read, otherwise 4 to 12, by the number of processor cores. (Virtual machines often claim to have a hard disk.)
* **The search path** may only change while no thread looks for files: `StreamIO_Hold`, used by `idFileSystemLocal`.

| Cvar | Default | |
|---|---|---|
| `fs_readThreads` | `0` | Threads that read while a level loads. 0 = by the drive and the processor, 1 = the game reads each file itself when it needs it, one after the other |

The log says how many threads read, how many files were read ahead and how long the main thread waited for the others.

## Texture streaming (`renderer/ImageStreaming.cpp`, `renderer/Vulkan/vk_stream.cpp`)

Built on the image cache (`imagecache/*.ktx2` and `*.dds`, see `VulkanRenderer.md`): its files hold every mip
level in order of size, so any set of the smaller levels is one contiguous read. The I/O thread also unpacks them.

```
level load:  header + levels <= image_streamMinSize  ->  texture with those levels (fast, small)
GPU frame n: material pass, 1 pixel in 64 (rotating) -> atomicMax( feedback[bindless slot], wanted size )
CPU n+2..3:  readback -> wanted level per image (held 120 frames) -> reads, largest gap first, within budget
I/O thread:  reads the missing levels    main thread (BeginFrame): uploads them as a new, larger texture
```

* **Wanted size.** Each sample in the material pass knows its UV gradients; the size at which one texel
  covers one pixel (minor axis, capped at 16:1 like anisotropic filtering) is the level it needs. The
  feedback is per bindless slot, in normalized texture coordinates, so it doesn't depend on what is resident.
* **Residency.** A streamed image's GPU texture holds the levels from its resident level down; shaders
  sample normalized coordinates, so a texture with fewer levels is the same image at a lower resolution.
  `uploadWidth`/`uploadHeight` keep the full size (GUIs and materials take sizes from them). An upgrade
  creates a new texture with a new bindless slot; the old one lives until the frames that used it finished.
* **Budget.** `image_streamLimitMB` covers all streamed images; 0 takes what the graphics card has left after everything else, less `image_streamReserveMB`, asked from the driver twice a second. Upgrades go in order of the largest gap;
  when they don't fit, images not drawn for `image_streamKeepFrames` frames go back to their small levels
  first. If the total is over budget (the budget was lowered), the least needed images give levels back.
* **Missing data.** An image draws with what it has until its levels arrive. Images drawn but never in the
  feedback (forward pass, GUIs, translucent surfaces) stream to full size with the lowest priority. Images of
  materials that must stay sharp (`allowDownSize` off: GUIs, `nopicmip`, `highquality`) are never streamed.
* **Not streamed:** uncompressed images, cube maps, image programs that aren't in the cache, virtual textures.

| Cvar | Default | |
| --- | --- | --- |
| `image_streamMode` | `2` | `0` loads every level (original). `1` streams cached images. `2` does so on cards with less than `image_streamSmallCardMB` (9000); other cards load everything and give levels back only when video memory runs out. |
| `image_streamMinSize` | `256` | Levels at or below this size are always resident. |
| `image_streamLimitMB` | `0` | Video memory for streamed images; 0 = what is free. |
| `image_streamReserveMB` | `512` | Kept free when the limit is 0. |
| `image_streamUploadMB` | `48` | Read and upload limit per frame (reads in flight: twice this). |
| `image_streamBias` | `0` | Levels sharper (+) or blurrier (-) than the feedback asks for. |
| `image_streamHoldFrames` / `image_streamKeepFrames` | `120` / `600` | How long a request is held; frames unused before an image may shrink. |
| `image_showStreaming` | `0` | Prints images, resident MB, reads and uploads once a second. |

`imageStreamingInfo` prints the state (`imageStreamingInfo all` lists every image).

**Cost.** GPU: clearing and copying the feedback buffer (4 bytes per bindless slot, at most 1 MB) and one
atomic per texture sample in 1 of 64 pixels, well under 0.1 ms at 1080p. CPU: one pass over the streamed
images per frame, plus the uploads of the levels that arrive (at most `image_streamUploadMB` per frame). With
`image_streamMode 0` and no streamed images, the material pass writes no feedback (a flag in its push
constants) and the update returns at once.

**Known limits.** Levels are re-read from the file for an upgrade or a downgrade (no GPU copy between the
old and new texture yet). `listImages` shows the full size of streamed images.

## Multi-core defaults

`com_jobs` and `r_renderThread` are on by default. Configs archive every cvar, so `com_coresVersion` moves an older config
to them once; turning them off after that sticks. The launcher's Multithreading switch sets both.

## Frames between the game tics (`com_uncapFPS`)

The game logic stays at 60 tics a second. Every frame shows the camera, the moving entities and lights and the joints of
animated models part of the way from the previous tic to the current one (`renderer/FrameInterpolation.cpp`). The game never
sees these values: they are in place only while `RenderScene` runs.

- The picture is up to one tic (16.7 ms) behind the original pacing.
- Every extra frame skins the visible monsters again, on the job threads.
- Teleports and camera cuts are not blended (128 units or 60 degrees in one tic).
- Models the game rebuilds itself (cloth, breaking glass, liquids) still move 60 times a second.
- Off in menus, multiplayer, demos, AVI captures and editors, and on a 60 Hz display with vsync, where it could show nothing more.
- After several tics in one frame the weapon and its lights are placed by the last tic, relative to the camera. Interpolated on
  their own they drifted against it in fast turns.

## Mouse delay (`in_lateLook`, `com_lowDelay`)

Between a mouse movement and the picture that shows it lie the wait for the next tic, the interpolation above, the front end
and the frames that queue for the graphics card. Two parts, single player only, which the game code never sees, so any game
library works with them:

- **Late look.** Right before `RenderScene` the mouse movement no tic has got yet is read, without taking it away, and the
  camera turns by it, with the weapon and the lights the player holds (`R_Interp_TurnView`, `R_Interp_ApplyLook`). The next tic
  gets the same movement, so aiming and firing are unchanged. The engine compares the view with the mouse and leaves it alone
  while the game doesn't follow the mouse: cutscenes, the PDA, turrets. Off with `m_smooth` above 1.
- **Low delay.** `Com_DelayFrame` moves the wait for the graphics card from the end of a frame to its start, before the input is
  read. It keeps 2 ms in reserve so that the card doesn't run dry, and takes back a delay that didn't shorten the wait (some
  drivers wait for the frame they were just given). It does nothing while the processor limits the frame rate.

The log has a line per level, `mouse: a picture is finished ... ms after the mouse was read for it`. It ends when the graphics
card is done, the display's own delay comes on top.
