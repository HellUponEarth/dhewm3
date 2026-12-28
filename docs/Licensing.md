<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Licensing

This repository holds the engine and dhewm3's unchanged game code. Players supply their own copy of the game's data, and
nothing made by id Software except its GPL source code is in here. GZDoom, UZDoom and RBDoom3-BFG work the same way.

| What | Where | License |
|------|-------|---------|
| Engine (dhewm3 based, idTech 4 GPL release) | `neo/` minus `neo/game` and `neo/d3xp` | GPL v3 with the id Software additional terms, see [COPYING.txt](../COPYING.txt) |
| Game libraries (Doom 3 and Resurrection of Evil) | `neo/game`, `neo/d3xp` | GPL v3 with the same additional terms |
| Our shaders | `neo/renderer/Vulkan/shaders` | GPL v3, see [COPYING.txt](../COPYING.txt) |

* Binaries of the engine and the game DLLs are distributed on their own, and the matching
  source code is always available from this repository.
* Third-party libraries keep their own licenses. Examples are SDL2, OpenAL Soft, Dear ImGui and
  the Vulkan headers.
* The MPEG-1 decoder in `neo/libs/pl_mpeg` is Dominic Szablewski's, under the MIT license (stated in the file).
* The FSR 3.1 shader headers in `neo/libs/fsr3upscaler` are AMD's, under the MIT license (`LICENSE.txt` there).
* Every file we added names its license and who wrote it at the top. "Dhewm3Enhanced contributors" is the copyright holder of
  our own work. Files that hold code of id Software keep id's notice and say which part it is.
* Published code we copied or followed is credited where it stands and in the README. Give the README and COPYING.txt along with
  every binary, the MIT license asks for its notices.
* The README's LICENSE section lists the id Software additional terms, the code excluded from
  the GPL and the bundled third-party code.
* The engine contains no id Software game data and runs nothing until a player points it at
  their own copy of the game.

## Rules for this repository

* Never commit any id Software file or anything made from one: textures, materials, maps, sounds, guis, configs,
  transcripts or tool output.
* Mods, their content and the tools that make it are kept apart from the engine and have licenses of their own.

This is a description of how the project is set up, not legal advice.
