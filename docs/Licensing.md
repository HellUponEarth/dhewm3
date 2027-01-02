<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Licensing

Dhewm3Enhanced and the d3remaster mod are covered by **two separate licenses**. They are
written down separately because they cover different work, and neither one includes the
game itself.

This is the same split that GZDoom, UZDoom and RBDoom3-BFG use. The engine is open source
and is distributed with its source code. Players supply their own copy of the game's data, and
nothing made by id Software is shipped with the engine.

## 1. Engine, game DLL and tools: GPL v3

| What | Where | License |
|------|-------|---------|
| Engine (dhewm3 based, idTech 4 GPL release) | `neo/` minus `neo/game` and `neo/d3xp` | GPL v3 with the id Software additional terms, see [COPYING.txt](../COPYING.txt) |
| Game DLLs (base game and Resurrection of Evil) | `neo/game`, `neo/d3xp` | GPL v3 with the same additional terms |
| Our scripts and shaders | `tools/remaster`, `tools/d3r`, `tools/gore`, `tools/models`, `tools/blender`, `neo/renderer/Vulkan/shaders` | GPL v3, see [COPYING.txt](../COPYING.txt). Models and textures that the scripts compute from nothing are mod content, see part 2 |

* Binaries of the engine and the game DLLs are distributed on their own, and the matching
  source code is always available from this repository.
* Third-party libraries keep their own licenses. Examples are SDL2, OpenAL Soft, Dear ImGui and
  Vulkan headers, and the Real-ESRGAN weights (BSD-3-Clause), which the tool downloads.
* The MPEG-1 decoder in `neo/libs/pl_mpeg` is Dominic Szablewski's, under the MIT license (stated in the file).
* The FSR 3.1 shader headers in `neo/libs/fsr3upscaler` are AMD's, under the MIT license (`LICENSE.txt` there).
* AMD's FidelityFX Denoiser in `neo/libs/fsr3upscaler/denoiser` is under the MIT license too (stated in each file). Its clipping
  function is Playdead's, also MIT, with its notice in `ffx_denoiser_reflections_common.h`.
* The path reuse shaders `neo/renderer/Vulkan/shaders/pt_reuse_*` are adapted from yuphin's Lumen, under the MIT license (stated in
  `pt_reuse_common.glsl` and the README).
* Zstandard in `neo/libs/zstd` is Meta Platforms', under the BSD-3-Clause license (`LICENSE` there).
* Vosk, its speech model and the libraries beside it are not in this repository. They are separate files in the folder `voice`
  next to the engine, loaded when voice control is on: Vosk, Kaldi, OpenFst and the English model under the Apache License 2.0,
  OpenBLAS under the BSD-3-Clause license, GCC's runtime libraries under the GPL v3 with the runtime library exception, winpthreads
  under the MIT license. All of them may be used with a GPL v3 program. Give their texts (`voice/licenses`) along with that folder.
* miniupnpc in `neo/libs/miniupnpc` is Thomas Bernard's, under the BSD-3-Clause license (`LICENSE` there).
* Every file we added names its license and who wrote it at the top. "Dhewm3Enhanced contributors" is the copyright holder of
  our own work. Files that hold code of id Software keep id's notice and say which part it is.
* Published code we copied or followed is credited where it stands and in the README. Give the README and COPYING.txt along with
  every binary, the MIT license asks for its notices.
* The README's LICENSE section lists the id Software additional terms, the code excluded from
  the GPL and the bundled third-party code.
* The engine contains no id Software game data and runs nothing until a player points it at
  their own copy of the game.

## 2. The d3remaster mod: our content plus the player's own game

The mod has three kinds of files, and each one is handled differently.

| Kind | Examples | How it reaches players |
|------|----------|------------------------|
| **Our own content** | everything in `mods/d3remaster` (new materials, guis, the showcase level, scripts, configs) | Shared under **CC BY-NC-SA 4.0**, see [mods/d3remaster/LICENSE.txt](../mods/d3remaster/LICENSE.txt) |
| **Remastered textures** | 4x upscaled colour maps, ORM, normal and height maps made from Doom 3's art | Shared as a Doom 3 mod under id Software's Doom 3 terms: non-commercial, only for owners of the game, and only usable with the game installed |
| **Copies of game files** | material files with remaster stages, `default.cfg`, `pda.gui`, `mainmenu.gui`, map reworks, subtitle transcripts | **Never shared.** The tool builds them on each player's PC from their own copy (`--install`) |

Two packs hold pictures made from Megascans scans, which are licensed to the person who got them from Fab and not covered by the
license of the mod: `zz_glass_dirt.pk4` (dirt on windows) and `zz_d3r_blood_stains.pk4` (stains on floors). Without them the game
computes the dirt and shows our own stains. Check Fab's license before a release includes either one, never put the raw scans or these packs in Git.

### Rules for the repository

* Never commit any id Software file or anything generated from one: textures, materials, maps,
  sounds, guis, cfgs, transcripts or tool output. `mods/d3remaster` holds only our own work.
* New mod content we write ourselves goes in `mods/d3remaster` and falls under CC BY-NC-SA 4.0.
* AI tool scratch files and test output stay outside the repository.

### Making and installing a release

1. On the maker's PC, after a normal tool run:
   `py -3 d3remaster.py --game "<DOOM 3>\base" --mod-source mods\d3remaster --release d3remaster_release.zip`
   The zip holds only:
   * `d3remaster/`: the generated images (textures, models, particles, guis) and
     `d3remaster_scale.txt`.
   * `d3remaster_tool/`: the tool, `COPYING.txt` and our own mod source.
   * `README.txt`, which states both licenses.
2. The player extracts the zip into their own Doom 3 folder and double-clicks
   `d3remaster_tool\install_d3remaster.bat`. A release carries `d3remaster_tool\release.txt`, so the
   installer runs the tool with `--install`, which keeps
   the shipped textures, skips the AI upscaler, and builds the remaining files from the player's
   own game data.

## What this is not

This is a description of how the project is set up, not legal advice. The Doom 3 terms that
apply to mods are id Software's, and anyone shipping the remastered textures should read the
license that came with their copy of Doom 3.
