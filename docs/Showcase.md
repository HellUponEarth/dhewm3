<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Renderer showcase level (`d3r_showcase`)

A demo level in the `d3remaster` mod that shows the engine's new rendering and simulation features
side by side, with floor pads to switch each one on and off while you look at it. It is built for the
new Vulkan renderer first; the OpenGL path works too, with its own config.

Everything in it is our own content: the geometry comes from a generator script, the surfaces use our
own materials (`materials/zz_d3remaster_showcase*.mtr`), which point at images of the player's own Doom 3
copy or at generated images like `_white`. No game file is copied into the repository.

## Running it

1. Generate the mod as usual (`tools/remaster/d3remaster.py`, or `run_d3remaster.bat`). It copies the
   showcase files from `mods/d3remaster` into `<game dir>/d3remaster`.
2. Compile the map once, from the console of the game with the mod loaded:

   ```
   dmap d3r_showcase
   ```

   dmap also builds the AAS file for the creatures in the lab.
3. Start it with every effect of one renderer on:

   ```
   dhewm3 +set fs_game d3remaster +set r_backend vulkan +exec d3r_showcase_vulkan.cfg +map d3r_showcase
   dhewm3 +set fs_game d3remaster +set r_backend opengl +exec d3r_showcase_gl.cfg +map d3r_showcase
   ```

   `r_backend` only takes effect at start up or after `vid_restart`, so set it on the command line.

The configs and the pads change settings of the `d3remaster` mod (the base game keeps its own config).

## What is where

You start in the hub, facing north. Every bay has a sign on the wall and yellow hazard pads on the
floor: step on a pad to switch its feature, step off and on again to switch it back. The lamp over a
pad is green while the feature is on and red while it is off (the change is also printed to the
console). Pads marked "(OpenGL)" switch features of the OpenGL path; on Vulkan they do nothing.

| Bay | Shows | Pads |
| --- | --- | --- |
| Hub (start) | Ray traced shadows of four pillars from two orbiting coloured lights (`func_rotating`), pulsing, flickering and strobing lights, a projected stained glass light, volumetric fog light shafts, emissive strip lights feeding GI, lit decals on the north wall | `r_vkShadowSoftness`, `r_vkVolumetricFog`, `r_vkSSDO`, `r_vkShadows` |
| North: PBR gallery | 15 spheres on pedestals: rows of red plastic, gold and chrome, columns of roughness 0.05 to 0.9 (`pbrParms`); a polished floor for SSR / ray traced reflections | `r_pbr`, `r_ssr`, `r_rtReflections` |
| North of that: GI room | A Cornell box: red and green walls bleed colour onto white boxes, lit by one lamp and an emissive ceiling panel | `r_vkGI`, `r_vkGIBounce` |
| East: glass and mirrors | Clear, tinted and frosted panes (refraction, lit translucency, ray traced shadows on glass), the remastered stock glass, a full height mirror | `r_vkTranslucentLighting`, `r_vkTranslucentShadows` |
| South: water and cloth | A wading pool with the shallow water height field (`func_liquid`): walk in it or push the barrels in; a slime channel with the remaster liquid overlay; four banners in a breeze and a curtain in the doorway (`idCloth`) | `r_liquidSim`, `g_cloth` |
| West: particles | An 8192 spark fountain, smoke lit by red, green and blue lamps, embers and flames over a lava trough, steam, dust in a spot light beam, ground fog, burning barrels | `r_gpuParticles`, `r_particleLighting` |
| Behind west: creature lab | Three zombies behind a railing: shoot them to see the procedural hit flinch, breathing and leaning; skin subsurface scattering and GPU skinning | `g_livingMonsters`, `r_sss`, `r_gpuSkinning` |

There is a shotgun, a machine gun, ammo and a medkit at the start, and another shotgun in the lab.

## Files

| File | |
| --- | --- |
| `tools/remaster/showcase/make_showcase.py` | generator: writes the map, its script, the GUI signs, the sphere model and the sphere materials and skins |
| `mods/d3remaster/maps/d3r_showcase.map` / `.script` | the level and its pad logic (generated) |
| `mods/d3remaster/materials/zz_d3remaster_showcase.mtr` | world, glass, mirror, water, fog, cloth and particle materials |
| `mods/d3remaster/materials/zz_d3remaster_showcase_balls.mtr`, `skins/zz_d3remaster_showcase.skin` | sphere materials and skins (generated) |
| `mods/d3remaster/models/d3remaster/showcase/sphere.ase`, `pool.liquid` | sphere model (generated), pool water |
| `mods/d3remaster/particles/zz_d3remaster_showcase.prt` | particle systems |
| `mods/d3remaster/def/zz_d3remaster_showcase.def` | `func_d3r_cloth` (spawn class `idCloth`) |
| `mods/d3remaster/guis/d3remaster/showcase/*.gui` | signs (generated) |
| `mods/d3remaster/d3r_showcase_vulkan.cfg`, `d3r_showcase_gl.cfg` | "everything on" settings per renderer |

To change the level, edit the generator and run it again (`python tools/remaster/showcase/make_showcase.py`),
then `dmap d3r_showcase` in game. The generator builds the level from boxes of air: every room, doorway
and pool gets a shell, and every box of air is carved out of every shell, so the map stays sealed and
every brush stays convex.

## Limits

- Not run in game yet: written against the engine sources and checked with a leak test of the
  generated brushes. It waits for the combined build; the first `dmap` will tell if a brush or a
  name is off.
- The glass and water refraction use id's `heatHaze` program, which both renderers run. The pane
  with the stock `textures/glass/glass1` uses the remaster tool's glass program on OpenGL; the Vulkan
  renderer skips custom ARB programs other than heat haze, so that pane is only drawn by its lit stages.
- GPU particles and particle lighting are OpenGL features for now; on Vulkan the particles still draw
  (forward stages) until the Vulkan GPU particle stage lands.
- The pads change archived cvars of the `d3remaster` mod; set them back in the launcher or the console.
