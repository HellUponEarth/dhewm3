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

## Doppler effect

Things that come closer sound higher, things that fly away sound lower. The game never says how fast something
moves, so the speed is taken from the positions of the sound and of the listener. The pitch follows the way the
sound takes and not the straight line: a sound that arrives through a doorway is shifted by its speed towards that
doorway. The echo of something faster than 5 m/s plays on a voice of its own with a pitch of its own, so a rocket
that flies away from you towards a wall sounds lower while its echo sounds higher. That needs the traced reverb and
a sound that is not streamed; up to eight sounds have it at once, further echoes keep the pitch of their sound.

`s_doppler 0` is the original sound. The player's own sounds, music and radio voices are never shifted. It also
works with `s_rayTracing 0`, along the level's portals.

## Baked sound waves

Rays are right for high sounds, but the waves of low sounds are as long as doors and corridors are wide. They bend
around corners and fill rooms. `bakeSoundWaves` simulates that once per level, and the game then plays the low
part of every blocked sound by it. Levels without a baked file sound as before.

1. Load the level and type `bakeSoundWaves` in the console. It works in the background, with low priority, on all
   processor cores but two (`s_wavesBakeThreads`). You can play on. Leaving the level or loading a save stops it.
2. It writes `maps/<map>.waves` into the mod's folder. The game loads it whenever the level starts.
3. `soundTraceInfo` shows what was baked and how much the waves add to every sound.

Mars City Underground took 10 minutes on four slow cores, with an 80 MB file and 102 MB of memory while playing. The
file is read in the background after the level has started. While playing the waves cost no measurable time.

Closed doors: the bake leaves doors out, and the game drops the waves of a sound when a door is shut on its way.
Things that move are not in it either. A file that belongs to another version of the level is ignored.

How it works: the level's air is filled with points a quarter of a meter apart, and the wave equation is solved
for a short pulse between 35 and 175 Hz (finite differences, see the sources named in `snd_waves.cpp`). The pulse
starts at a listening point, because sound takes the same way back. There is one such point every four meters
wherever a player can stand. For every cubic meter within 30 m the file holds how loud the pulse arrived compared to
a place in plain sight, how long its way was and where it came from.

On headphones and two speakers the waves play equally loud in both ears, as waves that long do in reality. The rest
of the sound tells the direction.

`s_showWaves 1` shows it: every sound spreads through the level as a cloud of dots, in slow motion
(`s_showWavesSpeed`, meters per second; 343 is real). Red is loud, then yellow, green and blue, 10 dB apart.
`s_showWaves 2` also draws lines along the way of every sound you hear.

## Blur over distance

The farther a sound travels, the less of it is left. First it loses its crisp highs, then its sharp attacks and its
words, and in the end it is a low rumble nobody could name. What counts is the way the sound really takes, around
corners and through doorways, not the straight line.

- Up to 6 m nothing changes, for voices up to 10 m. From there on it blurs more and more, until at 40 m only the
  rumble is left.
- Single sounds (shots, screams, explosions, doors) carry twice as far as the original lets them, quietly and blurred.
  Originally they end at their maximum distance, most of them at 15 to 30 m. Loops and voices end where they always did.
- Radio, music, menus and everything the player makes stay clear, like all sounds marked `global` or `no_occlusion`.
- It needs no baking and works in every level. Where a level has baked waves, their low sounds blur along.

`s_distanceBlur` sets how soon: 2 blurs at half the distance, 0 is off and sounds exactly as before. It needs
`s_rayTracing` and EFX. The blurred part plays through one reverb that all far sounds share (`SendBlur`).

## Where the work happens

| File | Job |
| --- | --- |
| `neo/sound/snd_acoustics.*` | the simulation: triangle tree, rays, wall loss, edge diffraction, room echo. No engine calls |
| `neo/sound/snd_raytrace.*` | copies the level for it, runs it on its own thread, hands the results to the mixer |
| `neo/sound/snd_waves.*` | the wave simulation, its result and the file format. No engine calls |
| `neo/sound/snd_wavebake.*` | copies the level for the simulation, runs it in the background, loads and saves the files, debug view |
| `neo/sound/snd_doppler.*` | speeds and pitch |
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
| `s_waves` | 1 | low sounds by the baked waves, in levels that have them |
| `s_distanceBlur` | 1 | how soon far sounds blur, 0 = off |
| `s_doppler` | 1 | strength of the Doppler effect, 0 = off, 1 = real |
| `s_showWaves` | 0 | debug view |
| `s_showWavesSpeed` | 8 | debug view: meters per second |
| `s_wavesBakeThreads` | 0 | processor cores for baking, 0 = all but two |

`s_alReverbGain` sets how loud the echo is. The console command `soundTraceInfo` prints the traced level, the room
and every sound's way to the listener, with how loud it is heard compared to one in plain sight.
