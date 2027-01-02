<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Shallow water, cloth and procedural animation

Three optional features. Each one is off by default, or only affects maps that use it,
so the original game looks and plays exactly as before.

## Shallow water height field (`.liquid` models)

| CVar | Default | Meaning |
|---|---|---|
| `r_liquidSim` | `0` | `0` = original id liquid solver, `1` = shallow water height field solver |
| `r_liquidSimImage` | `1` | with `r_liquidSim 1`, update the 2D height field image of liquid models that declare one |

With `r_liquidSim 1`, every grid vertex of a `.liquid` model is a water column. Waves
propagate with the shallow water (wave) equation, reflect at the borders, and the random
drops of the original model still work as rain. `idLiquid` entities (`spawnclass idLiquid`)
pass the two biggest moving entities touching the surface to the model, which pushes the
water down under them, so players, monsters and moveables leave wakes.

New optional keys for `.liquid` files (old files work unchanged):

```
wave_speed         200      // world units per second (clamped for stability)
damping            0.6      // velocity damping per second
disturb_strength   30       // how strongly entities push the surface
flat_mesh          0        // 1 = keep the mesh flat and only put the waves into the image
heightfield_image  _myPool  // 2D image the solver writes every step (name must start with '_')
heightfield_size   64       // power of two, 8 - 1024
```

The height field image holds a tangent space normal map in the engine's normal map layout
(so a material can use it directly, e.g. `bumpmap _myPool`) and the height in the free red
channel (0.5 = rest level) for custom shaders. Use it with `flat_mesh 1`: a displaced mesh
already gets its normals from the geometry, and the image would add the slope twice.
The image is updated on the CPU and uploaded once per simulation step.

## Cloth (`idCloth`)

| CVar | Default | Meaning |
|---|---|---|
| `g_cloth` | `1` | simulate cloth entities; `0` = they hang still in their rest pose |
| `g_clothCollision` | `1` | cloth lies against bodies, furniture, doors and the world; `0` = it hangs through everything |
| `g_mapCloth` | `1` | old torn cloth in the original levels |
| `g_clothMaxSteps` | `4` | maximum 16 ms simulation steps per game frame |

The original map files contain no cloth. Place an entity with
`"spawnclass" "idCloth"`; it hangs down from its origin, its width along the entity's left
axis, facing the entity's forward axis. Keys: `material`, `width`, `height`, `segments_x`,
`segments_y`, `pin` (`top`, `topcorners`, `left`, `corners`, `hook` = a coat, `none` = a loose
sheet), `gravity`, `damping`, `stiffness`, `wind` (world space velocity), `wind_scale`,
`turbulence`, `collide`, `friction`, `twosided`, `torn` (0 to 1, how much of its edges is
missing), `seed` (other rips), `texture_rect` (part of the material to use). Bind it to a mover and the pinned edge follows.

`testCloth [curtain|sheet|coat] [material]` hangs one up where the player looks (a cheat).

Alpha Labs 1 has blankets over four of its dead and four torn curtains, from the list in
`neo/game_shared/MapCloth.cpp`. No map file is changed. `g_mapCloth 0` leaves them out from the
next level start, and so does Original Doom 3 mode.

What it touches comes from `idTouchShapes` (`neo/game_shared/TouchShapes.h`): living actors limb
by limb through their ragdoll's shapes, bodies, props, doors and the world. Anything else made
of points can use the same class. Only the cloth gives way: it has no clip model, blocks nobody
and isn't networked, clients simulate their own.

- It sleeps once it hangs still for half a second, until something near it moves. Outside
  every player's PVS it isn't simulated.
- Savegames keep its folds (block `cloth`). Older ones load, their cloth starts at rest.
- Cloth that is pulled to both sides of a limb slips through it (`idCloth::FindCaught`), and one
  that is pulled further than it is long slides off (`idCloth::HoldTethers`).
- A new cloth moves unseen for up to ten seconds, so that nobody sees it fall into place.

## Procedural animation (monsters)

| CVar | Default | Meaning |
|---|---|---|
| `g_livingMonsters` | `1` | procedural layer for monsters, `0` = original animations only |
| `g_procAnimFlinch` | `1` | scale of the hit flinch |
| `g_procAnimBreath` | `1` | scale of the breathing sway |
| `g_procAnimLean` | `1` | scale of leaning into turns |
| `g_procAnimStagger` | `1` | scale of the step a monster is knocked away from a shot |
| `g_strideWarp` | `1` | walking feet keep up with how fast the monster really moves, instead of sliding |
| `g_ragdollTension` | `1` | a dying body holds itself for a moment and its joints give way softly; `0` = limp at once, hard limits |

Adds a damped spring flinch along the direction of each hit, a slow breathing sway and
a lean into turns to the chest/spine and neck joints, on top of the authored animation.
Joints are found by common names; `proc_spine_joint` / `proc_head_joint` in an entityDef
override them. It only applies to monsters (idAI), never to players, so multiplayer is not
affected. Nothing is written to savegames.

### Smooth animations (`neo/game_shared/PoseInertia.h`)

`g_smoothAnims 1` (default) changes how the original animations are shown, not when they play: attacks, damage,
footsteps and movement keep their timing. `0` is the original.

- **From one animation into the next** (monsters and people that use `idAI`): scripts ask for blends of 0 to 4 frames, and
  an interrupted blend jumped to another mix of poses. Now the body arrives in the new animation with the pose and the
  speed it had, and the difference dies out in about a fifth of a second (`idPoseInertia`, called by
  `idAnimator::SmoothPose`). Left alone: ragdolls, cutscenes, the position of the origin joint (monsters walk by it), and
  jumps of more than 48 units. Not saved.
- **Between key frames** (everything with an md5anim): the animations have 24 keys a second. `idMD5Anim::SmoothKeys` draws
  a curve through them instead of straight lines. The poses at the keys don't change, and the curve never swings past one.

### Wounds (`neo/game/WoundReact.h`)

| CVar | Default | Meaning |
|---|---|---|
| `g_woundReact` | `1` | monsters hold wounds, stumps and spilling guts, limp, and crawl; `0` = original animations, losing a leg kills |
| `g_crawl` | `1` | losing a leg leaves a monster crawling until it is shot or bleeds to death; `0` = it dies at once |
| `g_crawlHalf` | `0.5` | how many monsters cut in two crawl on with the half that has the head (`0` none, `1` all) |
| `g_crawlSpeed` | `45` | units per second with both arms |
| `g_woundLimp` | `1` | how much a hurt leg gives way |

`idWoundReact` poses the arms with two bone inverse kinematics on top of the running animation. A hand lets go of the
wound to attack and goes back afterwards; a hand that carries a gun never lets go. Crawling is a pose too: scripts,
animations and savegames are the original ones, and a loaded monster finds out from its missing parts that it has to
crawl. How long a crawler lives is up to `g_bleedTime`.

A body cut in two lives on only in the half with the head, and only if that has a whole arm; `idTearManager::Split` asks
`SurvivesCut()`. If both legs went, its guts hang out and drag behind it.

### Slow deaths (`neo/game/DeathThroes.h`)

| cvar | default | |
|---|---|---|
| `g_slowDeath` | `0.5` | how many enemies take a few seconds to die on the floor: hands twitch, some reach for the player; `0` = none |
| `g_slowDeathTime` | `7` | about how many seconds that takes |
| `g_corpseTwitch` | `0.05` | how many bodies have one spasm as the player walks past, once per body; `0` = none |
| `g_corpseScare` | `60` | about every how many minutes of play a dead body jerks up at the player with a scream; `0` = never |

All of it pulls bodies of the ragdoll for a few frames, so it needs no animations. A single push does nothing you can see:
joints and floor swallow it. The scare does no damage, waits for a calm moment, and needs a whole body at rest, in view,
75 to 135 units away on the same floor. Its clock is a cvar, not part of the savegame, so loading doesn't bring it back.
Other code can choose the moment: `deathThroes.SetDirected( true )`, then `Lurch( player )` or `ScareNow( body )`.
Test with `corpseTest die|twitch|scare`; a fresh body needs several seconds until it is at rest.

A def opts out with `"wound_react" "0"` or `"crawl" "0"`, and changes its ragdoll with `ragdoll_tension` and
`ragdoll_tensionTime` (seconds). Monsters on more than two legs and the final bosses don't react.

`tearTest <amount> <entity> <joint>` tries it out: from 5 on it is real damage, `2` blows that limb off, e.g.
`tearTest 2 monster_zombie_maint_1 Lupleg`.

Cost: nothing measurable for a monster nobody hurt, about 0.015 ms per tic for a crawler and 0.03 ms for one that holds
a wound.
