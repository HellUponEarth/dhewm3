<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Ray Traced Sound

Sounds are traced through the real level instead of only following its portals. On by default;
`s_rayTracing 0` or the dhewm3 settings menu under *Audio Options* > *Ray traced sound* brings back the original
sound. It can be switched while playing. A config from before it was the default is switched on once, together with
`s_useEAXReverb` for the echoes (`s_rtVersion` remembers that); switching it off afterwards sticks.

## What it does

- **Walls and doors muffle.** What gets through depends on the material (glass, wood, metal, stone, ...), and
  high frequencies lose the most.
- **Sound bends around corners** and comes from the opening it arrives through, not from behind the wall.
- **Rooms echo by their size and materials.** The reverb is measured with rays around the listener and replaces
  the level's EFX presets while it's on. The first echoes come from the side of the nearest walls.
- **Windows are closed.** The level's portals lead through glass, but a sound behind it only comes through the pane
  or around it. Window materials are found by the surface type `glass`, or by `glass` in the name.
- Sounds whose shader says `no_occlusion` or `global` (radio, announcements, some story lines) are played as before.
- Doors, lifts and other solid models count while they move. Creatures don't block sound. Grates, liquids and
  decals let it pass, the sky swallows it.

It works in Doom 3 and in Quake 4, which share the sound code.

## Where the work happens

| File | Job |
| --- | --- |
| `neo/sound/snd_acoustics.*` | the simulation: triangle tree, rays, wall loss, edge diffraction, room echo. No engine calls |
| `neo/sound/snd_raytrace.*` | copies the level for it, runs it on its own thread, hands the results to the mixer |
| `neo/sound/snd_world.cpp` | applies them to OpenAL: volume, direction, low pass filters and the EAX reverb |

It runs on the CPU and not on the graphics card's ray tracing hardware on purpose: the renderer's ray tracing
scene only holds what is visible or casts visible shadows, so a room would sound different depending on where the
player looks, and answers would arrive a frame or two late.

OpenAL Soft still plays the sound. EFX is needed for the muffling and the echoes; without it blocked sounds only
get quieter. The echoes also need `s_useEAXReverb 1`.

## Cost

Measured with a 290000 triangle test level on one core of a cloud machine: about 4.5 ms per update with 24
sounds, 20 times per second, on its own thread (9% of one core). A sound that starts costs about 0.02 ms on the
main thread for a first estimate. Building the tree for that level took 0.15 s, also on the thread, once per
level. Nothing runs on the GPU.

## Settings

| CVar | Default | |
| --- | --- | --- |
| `s_rayTracing` | 1 | everything below on or off |
| `s_rtOcclusion` | 1 | walls, doors and corners |
| `s_rtReverb` | 1 | room echo |
| `s_rtReverbTime` | 1 | scales how long rooms echo |
| `s_rtRays` | 256 | rays from the listener per update |
| `s_rtBounces` | 8 | reflections per ray |
| `s_rtMaxSources` | 24 | sounds traced per update, the others take turns |
| `s_rtUpdateHz` | 20 | updates per second |

`s_alReverbGain` sets how loud the echo is. The console command `soundTraceInfo` prints the traced level, the room
and every sound's way to the listener, with how loud it is heard compared to one in plain sight.
