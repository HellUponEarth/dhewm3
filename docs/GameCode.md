<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Game code and mods

This repository is the engine. `neo/game` (Doom 3) and `neo/d3xp` (Resurrection of Evil) are the unchanged game code of
dhewm3 commit `505c5c85`. Please keep them that way: check with
`git diff 505c5c85 -- neo/game neo/d3xp`, which has to print nothing.

The engine also runs game libraries that were built for dhewm3 1.5.5, so an installed `base.dll` or a mod's own library
can stay as it is. To keep that true, whatever the engine shares with game code only grows at its end:

- new virtual functions come after all others of their class, and existing ones keep their arguments;
- new members come after all others of their struct or class (`renderEntity_t`, `idMaterial`, `srfTriangles_t` and so on);
- a struct that game code walks through as an array, such as `aasArea_t`, doesn't grow at all.

## A mod's own game library

The engine looks for a library named after `fs_game`, next to the executable, and falls back to `base`. A mod in the
folder `mymod` therefore ships `mymod.dll` (`mymod.so` on Linux) and starts with `+set fs_game mymod`, or from the
launcher. Nothing of the original game is overwritten, and starting without the mod is Doom 3 as before. Its `.pk4` files
belong in the `mymod` folder for the same reason, never in `base`.

A mod that needs Resurrection of Evil also sets `+set fs_game_base d3xp`.

## What the engine offers game code

| Service | Interface |
|---|---|
| Worker threads | `gameImport_t::jobSystem`, `framework/JobSystem.h` |
| Rays on the graphics card | `idCommon::FT_GpuRayQuery`, `FT_GpuRayQueryResult` |
| Rigid bodies (Jolt Physics) | `idCommon::FT_PhysicsService`, `framework/PhysicsService.h` |
| 3D fluid | `idCommon::FT_FluidService`, `FT_SecondFluidService`, `framework/FluidService.h` |
| Cutting skinned models | `idCommon::FT_ModelCarver`, `renderer/ModelCarve.h` |

## What waits for a game library

These parts of the engine do nothing with the original game code, because only a game library can tell the engine what
happens in the game. The settings menu leaves out settings that the loaded library doesn't have.

| Setting | What the game has to do |
|---|---|
| `r_vkPeaceLight` in Mars City Underground | Set `r_vkPeace` to 1 before the invasion and to 0 when it begins. Without it that level is dark from the start; Mars City itself needs nothing |
| `r_vkFearEffects` | Set `r_vkFear` between 0 and 1 |
| `r_vkCinematicDOF` | Set `g_inCutscene` during cutscenes |
| `r_vkProjectileLightShadows` | Set `SHADERPARM_LIGHT_PROJECTILE` to 1 on lights of projectiles |
| The player's own shadow | Have `g_ownShadow` |
| Wakes in shallow water (`r_liquidSim 1`) | Fill the shader parms of `renderer/LiquidInteraction.h` |

## Multiplayer

The engine checks what arrives from the network before it uses it. The original game code has its own weak spots behind
that, so the warning at the top of the README still stands: don't play on public servers.
