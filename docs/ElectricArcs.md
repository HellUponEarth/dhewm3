# Electric arcs and sparks that fork

Written by Claude (AI). Picture and light only: an arc hurts nobody, makes no sound and is not saved.

## What you see

* **Sparking panels and cables of the levels.** Their spark bursts were already thrown by the graphics card
  (`r_vkSparks`). Now three in four bursts begin with a forked arc that jumps from the emitter to the nearest surface,
  and about a third of the sparks split into finer ones in flight.
* **Plasma hits.** The ball bursts into small forks that run over the surface it hit, and throws a few blue-white sparks
  (none on flesh).
* **Lamps and screens that break.** For almost two seconds the broken thing arcs to what is next to it and throws sparks.
* **Lightning beams.** A `func_beam` with `"lightning" "1"` is an arc that strikes now and then, `"2"` one that never
  stops. With a target it runs to the target. Without one it jumps to the surfaces within `"width"` units the way it
  faces, like the end of a broken cable. `_color` tints it.

Every arc lights the room with a blue-white flash that casts ray traced shadows. A discharge is a row of strokes of
0.045 seconds; the light is only there while a stroke strikes, so the room is as dark as before between them.

## Where the code is

| File | |
|---|---|
| `neo/renderer/Vulkan/vk_arcs.cpp` | paths, ribbons, the flash lights, the limits |
| `neo/renderer/Model_lightning.cpp` | id's `idRenderModelLightning`, model `_LIGHTNING`: hands a beam entity to the arcs |
| `neo/renderer/Vulkan/vk_sparks.cpp`, `shaders/spark_sim.comp` | sparks that fork, cold sparks, single bursts |
| `neo/game_shared/ElectricArcs` | where the game asks for arcs: `PlasmaHit()`, `Broken()` |
| `idRenderWorld::AddArcBurst()` | the call the game uses (`arcBurst_t` in `renderer/RenderWorld.h`) |

An arc has no state. Its shape comes from a seed and the number of the stroke, so nothing is stored between frames and
nothing is saved. To give another thing arcs, call `idElectricArcs::Broken()` where it breaks. A projectile other than
plasma gets them with `"arcs" "1"` in its def, `"arcs_color"` tints them.

## Settings

| Setting | Default | |
|---|---|---|
| `r_vkArcs` | 1 | 0 = no arcs anywhere, nothing is collected or drawn for them |
| `g_arcs` | 1 | 0 = no arcs or extra sparks at plasma hits, broken lamps and screens |
| `r_vkArcSparks` | 0.75 | share of the spark bursts of the levels that begin with an arc |
| `r_vkArcReach` | 56 | how far such an arc jumps to a surface (units) |
| `r_vkArcWidth` | 0.5 | half width of the core (units) |
| `r_vkArcBrightness` | 8 | brightness of the arc itself |
| `r_vkArcFlash` / `r_vkArcFlashRadius` | 1.6 / 260 | brightness and reach of the flash, 0 = arcs light nothing |
| `r_vkArcLights` | 6 | most flashes in one picture, the nearest first |
| `r_vkArcMax` | 24 | most discharges drawn in one picture, the nearest first |
| `r_vkSparkForks` | 2 | finer sparks a spark splits into, 0 = none |

## Cost

Arcs past 2000 units are not drawn, past 700 units they lose their twigs. Plasma hits closer than 24 units to one that
still arcs are merged with it, so a long burst of the plasma gun costs a few discharges, not one for every ball. The
lights are the same kind the sparks and muzzle flashes use, each with one shadow ray per pixel it reaches, and there are
never more than `r_vkArcLights` of them. Not measured on a real graphics card yet.
