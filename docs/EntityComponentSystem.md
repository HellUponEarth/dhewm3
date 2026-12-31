<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Entity Component System

The game code keeps everything an entity knows in one large object, and every object updates itself, one after the
other. Work that is the same for many entities is now moved out of those objects, step by step. Entity classes, AI
scripts, maps and savegames stay as they are.

- **Entity**: still its number in `gameLocal.entities`.
- **Component**: a small plain struct. All components of a kind are packed in one array, `idEcsPool<type>`
  (`neo/game_shared/ecs/Ecs.h`). They are working data and never saved: `idAI::AddComponents` adds them when a monster spawns or
  is restored, `UnregisterEntity` removes them.
- **System**: a function that goes over the components once per game tick, before the entities think
  (`idEcs::RunFrame`). `idEcs::ForEach` splits it over the processor cores. The rules of `framework/JobSystem.h` apply: a
  job only reads the game and writes only to the component it was called for.

The world runs at 120 steps a second (`g_gameHz`). A tick in this text is one of 60 a second: monsters only decide in every
second step, while movement and physics go on in all of them (`game_shared/GameSteps.cpp`).

`ecs_info` prints the components, what each system costs per tick, and why monsters got their turn.

The files are in `neo/game_shared`, so both games compile the same ones.

## What runs on it

**Thinking in turns** (`g_aiThinkRate`, default 15). Looking for the enemy, the decisions of the AI script and choosing
where to go happen 15 times a second per monster instead of 60, a quarter of the monsters per tick. Movement, turning,
animation, damage and physics still run in every tick. A monster decides in every tick while it attacks, was just hurt or
is within `g_aiThinkFullDistance` (192) units of its enemy. It gets its turn at once when it is hurt, pushed, triggered,
arrives somewhere or hears something. Bosses and cutscenes never wait. `0` is the original behaviour, and the "Original
Doom 3" option of the launcher sets it.

**Steering** (`g_aiBatchSteering`, default 1). Monsters write down where they want to go. Before the next tick the ways
around other monsters are worked out for all of them together, on several cores. A way is therefore one tick old when it is
used, and a monster with a new goal heads straight for it for one tick. `0` is the original way, `2` also checks every
result against the original function (`ecs_info` prints the differences).

`idAASLocal::SortWallEdges` was the most costly part of steering, because it began again after every two edges it joined.
It now goes on where it is, with the same result.

## Adding a component

1. Declare the struct and an `extern idEcsPool<type>`.
2. `Add( entityNumber )` it in the entity's `Spawn` and `Restore`. Removal is automatic.
3. Write the system and register it with `ecs.AddSystem` in `AISystems_Init`.

Pointers and indices into a pool are only good until the next `Add` or `Remove`.

## Measured

60 imps in Alpha Labs 1, game tick on the main thread, on a slow cloud machine with 4 cores and with
`r_fastModelTrace` on in both columns. Expect the same pattern on a PC, not the same times.

| | before | now |
|---|---|---|
| fighting the player, average of 3 places | 6.3 ms | 4.6 ms |
| hunting the player without seeing them | 3.4 to 3.9 ms | 2.3 ms |

The gain in the fight was between 22% and 35%, depending on where the player stood (8% to 39% in an earlier round). At 4 places the monsters stayed as close
to the player and attacked as often as before.

Not worth it so far: working out sight checks for all monsters on several cores. They are about 3% of the tick. The attack
check of the AI scripts (`canHitEnemyFromAnim`) is the largest single cost that is left, about 27%, but the collision code it
calls can't run on several cores yet.
