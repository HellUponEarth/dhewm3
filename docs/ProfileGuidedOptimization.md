<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Letting the compiler learn from a play session

Visual C++ can watch the game being played and then arrange the code for what really runs often (profile guided
optimization). It takes two builds with one play session in between, both Release and both from **the same source**.
The CMake option `PGO` chooses the step. With `PGO=OFF`, the default, the build files are the same as without this feature.

## 1. The learning build

In a build folder of its own, so that the normal one stays as it is, with the usual options and

    cmake <usual options> -DPGO=LEARN <repository>/neo

It counts how often each piece of code runs, and is slower for it. Keep `<build folder>/pgo`: the `.pgd` files in it
belong to exactly this build. `pgort140.dll` is put beside the exe and has to stay there, or the game doesn't start.

## 2. Playing

Just play and quit from the menu. The counts are written beside `dhewm3.exe` by themselves:

| File | When |
| --- | --- |
| `dhewm3-level!1.pgc`, `base-level!1.pgc`, ... | at the end of every level |
| `dhewm3!1.pgc`, `base!1.pgc`, ... | when quitting |

After a crash only the level it happened in is lost. Several sessions add up.

**What is never played is made small instead of fast.** So play a bit of everything: big fights, several weapons, two or
three different levels, saving and loading, the settings you normally use. For Resurrection of Evil (`d3xp.dll`) play some of that
too, otherwise it is built without counts and the step below says so.

## 3. The final build

Copy all `.pgc` files into `<build folder>/pgo` and use the same build folder:

    cmake -DPGO=USE .

After more sessions, copy their files there too and run the same line again before building. The linker lists the
files it merged and how much of the code was "optimized using profile data"; "0.0% of the counts were dropped" is
what it should say. The final build needs neither `pgort140.dll` nor the `.pgc` files.

If the source has changed since step 1, the changed functions are built without counts. After a larger change start
again at step 1.

## Details

- Both steps cover the exe, `base.dll`, `d3xp.dll`, idlib and NVRHI. Left out are Jolt, whose results must not depend
  on the build, the other libraries and the Quake 4 library.
- `PGO_LEARN_ARGS` holds the arguments of the linker's `/GENPROFILE`. `PATH` instead of `NOPATH` counts more exactly and
  slows the learning build down further.
- Where it is: `neo/sys/cmake/ProfileGuided.cmake`, `neo/sys/ProfileLearning.h`.
