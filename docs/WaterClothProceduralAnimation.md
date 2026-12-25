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
| `g_clothCollision` | `1` | collide cloth with the world and with moving entities |
| `g_clothMaxSteps` | `4` | maximum 16 ms simulation steps per game frame |

Original maps contain no cloth, so `g_cloth 1` changes nothing there. Place an entity with
`"spawnclass" "idCloth"`; it hangs down from its origin, its width along the entity's left
axis, facing the entity's forward axis. Keys: `material`, `width`, `height`, `segments_x`,
`segments_y`, `pin` (`top`, `topcorners`, `left`, `corners`, `none`), `gravity`, `damping`,
`stiffness`, `wind` (world space velocity), `wind_scale`, `turbulence`, `collide_world`,
`collide_actors`, `twosided`. Bind it to a mover and the pinned edge follows.
Cloth is visual only: no clip model, not networked, restarts at rest after loading a save.
It is not simulated while it is outside every player's PVS.

## Procedural animation (monsters)

| CVar | Default | Meaning |
|---|---|---|
| `g_livingMonsters` | `0` | procedural layer for monsters, `0` = original animations only |
| `g_procAnimFlinch` | `1` | scale of the hit flinch |
| `g_procAnimBreath` | `1` | scale of the breathing sway |
| `g_procAnimLean` | `1` | scale of leaning into turns |

Adds a damped spring flinch along the direction of each hit, a slow breathing sway and
a lean into turns to the chest/spine and neck joints, on top of the authored animation.
Joints are found by common names; `proc_spine_joint` / `proc_head_joint` in an entityDef
override them. It only applies to monsters (idAI), never to players, so multiplayer is not
affected. Nothing is written to savegames.
