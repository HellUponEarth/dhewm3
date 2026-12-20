# Engine core: jobs, memory, SIMD math, frame pipelining, streaming

This document covers the engine services under the renderer and the game: the job system, the memory
system, the structure-of-arrays (SoA) math kernels and, in later steps, frame pipelining and streaming.
They follow the model of idTech since Doom 2016. The frame is split into small jobs that keep every core
busy, the frame loop does no general purpose allocation, hot loops work on 4 to 8 items per instruction,
the game runs one frame ahead of the renderer, and data streams in and out under fixed budgets.

## Status

| Step | What | State |
| --- | --- | --- |
| 1 | Job graph, memory system, SoA math | This change |
| 2 | Frame pipelining: render thread, double-buffered render snapshot | Next |
| 3 | Streaming service (async I/O, budgets) and texture mip streaming from MIP feedback | After step 2 |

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
| `com_jobs` | `0` | `1` runs jobs on worker threads (the Vulkan renderer's parallel recording needs it). |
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

Doom 3's own heap (`Mem_Alloc`) is unchanged and stays main-thread only.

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

## Next: frame pipelining (step 2)

The game runs frame n+1 on the main thread while a render thread records and submits frame n. At the end
of each frame the front end copies everything the renderer needs (view definitions, entity and light
parameters, transforms, bone matrices, decals, particle and spark emitters) into a snapshot in the frame
arena. The back end only reads that snapshot, never live game or render world objects. The main thread
waits for the render thread once per frame, before the arena of two frames ago is reused.
